#include "../state.hpp"
#include "../jit_decl.h"
#include "packed_cp.h"

#ifdef PARALLEL_INTEGRATION
#include "../Zilmar_Rsp.h"
namespace RSP
{
extern RSP_INFO rsp;
extern short MFC0_count[32];
extern short semaphore_count[32];
extern int SP_STATUS_TIMEOUT;
extern int SP_SEMAPHORE_TIMEOUT;
extern bool graphics_hle;
extern uint32_t RdramSize;
extern void *Rdram;
} // namespace RSP
extern uint32_t m64p_rsp_yielded_on_semaphore;
extern bool rsp_yield_aware;
#endif

using namespace RSP;

namespace CP
{

#ifdef INTENSE_DEBUG
	void log_rsp_mem_parallel(void);
#endif

	int JIT_DECL RSP_MFC0(RSP::CPUState *rsp, unsigned rt, unsigned rd)
	{
	    rd &= 15;
	    uint32_t res = *rsp->cp0.cr[rd];
	    if (rt)
		    rsp->sr[rt] = res;

#ifdef PARALLEL_INTEGRATION
	    if (rd == CP0_REGISTER_SP_STATUS)
	    {
		    // Might be waiting for the CPU to set a signal bit on the STATUS register. Increment timeout
		    RSP::MFC0_count[rt] += 1;
		    if (RSP::MFC0_count[rt] >= RSP::SP_STATUS_TIMEOUT)
		    {
			    *RSP::rsp.SP_STATUS_REG |= SP_STATUS_HALT;
			    return MODE_CHECK_FLAGS;
		    }
	    }
#endif

	    if (rd == CP0_REGISTER_SP_SEMAPHORE)
	    {
		    if (*rsp->cp0.cr[CP0_REGISTER_SP_SEMAPHORE])
		    {
#ifdef PARALLEL_INTEGRATION
			    if (rsp_yield_aware && (++RSP::semaphore_count[rt] >= RSP::SP_SEMAPHORE_TIMEOUT))
			    {
				    m64p_rsp_yielded_on_semaphore = 1;
				    return MODE_CHECK_FLAGS;
			    }
#endif
		    }
		    else
			    *rsp->cp0.cr[CP0_REGISTER_SP_SEMAPHORE] = 1;
	    }

	    //if (rd == 4) // SP_STATUS_REG
	    //   fprintf(stderr, "READING STATUS REG!\n");

	    return MODE_CONTINUE;
	}

	int JIT_DECL RSP_MFC0(RSP::CPUState* rsp, uint32_t value)
	{
	    PackedCP packed;
	    packed.value = value;
	    return RSP_MFC0(rsp, packed.rt, packed.rd);
	}

#define RSP_HANDLE_STATUS_WRITE(flag) \
	switch (rt & (SP_SET_##flag | SP_CLR_##flag)) \
	{ \
		case SP_SET_##flag: status |= SP_STATUS_##flag; break; \
		case SP_CLR_##flag: status &= ~SP_STATUS_##flag; break; \
		default: break; \
	}

	static inline int rsp_status_write(RSP::CPUState *rsp, uint32_t rt)
	{
		//fprintf(stderr, "Writing 0x%x to status reg!\n", rt);

		uint32_t status = *rsp->cp0.cr[CP0_REGISTER_SP_STATUS];

		RSP_HANDLE_STATUS_WRITE(HALT)
		RSP_HANDLE_STATUS_WRITE(SSTEP)
		RSP_HANDLE_STATUS_WRITE(INTR_BREAK)
		RSP_HANDLE_STATUS_WRITE(SIG0)
		RSP_HANDLE_STATUS_WRITE(SIG1)
		RSP_HANDLE_STATUS_WRITE(SIG2)
		RSP_HANDLE_STATUS_WRITE(SIG3)
		RSP_HANDLE_STATUS_WRITE(SIG4)
		RSP_HANDLE_STATUS_WRITE(SIG5)
		RSP_HANDLE_STATUS_WRITE(SIG6)
		RSP_HANDLE_STATUS_WRITE(SIG7)

		switch (rt & (SP_SET_INTR | SP_CLR_INTR))
		{
			case SP_SET_INTR: *rsp->cp0.irq |= 1; break;
			case SP_CLR_INTR: *rsp->cp0.irq &= ~1; break;
			default: break;
		}

		if (rt & SP_CLR_BROKE)
			status &= ~SP_STATUS_BROKE;

		*rsp->cp0.cr[CP0_REGISTER_SP_STATUS] = status;
		return ((*rsp->cp0.irq & 1) || (status & SP_STATUS_HALT)) ? MODE_CHECK_FLAGS : MODE_CONTINUE;
	}

#ifdef PARALLEL_INTEGRATION
	static int rsp_dma_read(RSP::CPUState *rsp)
	{
		uint32_t length_reg = *rsp->cp0.cr[CP0_REGISTER_DMA_READ_LENGTH];
		uint32_t length = (length_reg & 0xFFF) + 1;
		uint32_t skip = (length_reg >> 20) & 0xFFF;
		unsigned count = (length_reg >> 12) & 0xFF;

		// Force alignment.
		length = (length + 0x7) & ~0x7;
		*rsp->cp0.cr[CP0_REGISTER_DMA_CACHE] &= ~0x7;
		*rsp->cp0.cr[CP0_REGISTER_DMA_DRAM] &= ~0x7;

		unsigned i = 0;
		uint32_t source = *rsp->cp0.cr[CP0_REGISTER_DMA_DRAM];
		uint32_t dest = *rsp->cp0.cr[CP0_REGISTER_DMA_CACHE];

#ifdef INTENSE_DEBUG
		fprintf(stderr, "DMA READ: (0x%x <- 0x%x) len %u, count %u, skip %u\n", dest & 0x1ffc, source & 0x7ffffc,
		        length, count + 1, skip);
#endif

		do
		{
			unsigned j = 0;
			do
			{
				uint32_t source_addr = (source + j) & 0x7FFFFC;
				uint32_t dest_addr = (dest & 0x1000) | ((dest + j) & 0xFFC);
				uint32_t word = rsp->rdram[source_addr >> 2];

				if (dest_addr & 0x1000)
				{
					// Invalidate IMEM.
					unsigned block = (dest_addr & 0xfff) / CODE_BLOCK_SIZE;
					rsp->dirty_blocks |= (0x3 << block) >> 1;
					//rsp->dirty_blocks = ~0u;
					rsp->imem[(dest_addr & 0xfff) >> 2] = word;
				}
				else
					rsp->dmem[dest_addr >> 2] = word;

				j += 4;
			} while (j < length);

			source += length + skip;
			dest = (dest & 0x1000) | ((dest + length) & 0xFFF);
		} while (++i <= count);

		*rsp->cp0.cr[CP0_REGISTER_DMA_DRAM] = source;
		*rsp->cp0.cr[CP0_REGISTER_DMA_CACHE] = dest;
		*rsp->cp0.cr[CP0_REGISTER_DMA_READ_LENGTH] = 0xff8;

#ifdef INTENSE_DEBUG
		log_rsp_mem_parallel();
#endif
		return rsp->dirty_blocks ? MODE_CHECK_FLAGS : MODE_CONTINUE;
	}

#include <windows.h>

#define PAGE_SIZE 4096
#define MAX_PAGES (8*1024*1024) / PAGE_SIZE
static uint16_t sUnprotectedPages[MAX_PAGES];
static uint16_t sUnprotectedPagesCount = 0;

static int32_t memoryFilter(uint32_t dwExptCode, void* lpExceptionPointer)
{
	LPEXCEPTION_POINTERS lpEP = (LPEXCEPTION_POINTERS)lpExceptionPointer;
	uint32_t MemAddress = (char*)lpEP->ExceptionRecord->ExceptionInformation[1] - (char*)RSP::Rdram;

	if (MemAddress >= RSP::RdramSize)
	{
		return EXCEPTION_EXECUTE_HANDLER;
    }

	uint32_t start = MemAddress;
    uint32_t end = MemAddress + 16; // assume SSE2 will not access more than 16 bytes at once

    uint16_t startPage = start / PAGE_SIZE;
    uint16_t endPage = end / PAGE_SIZE;

	for (int page = startPage; page <= endPage; page++)
	{
		void* addr = (void*)((uintptr_t)RSP::Rdram + page * PAGE_SIZE);
        DWORD oldProtect;
		BOOL ok = VirtualProtect(addr, PAGE_SIZE, PAGE_READWRITE, &oldProtect);
		if (ok)
		{
			if (oldProtect == PAGE_READONLY)
			{
				sUnprotectedPages[sUnprotectedPagesCount++] = page;
			}
			else
			{
				// this should never happen... something is up with protection
                VirtualProtect(addr, PAGE_SIZE, oldProtect, &oldProtect);
            }
		}
	}

	return EXCEPTION_CONTINUE_EXECUTION;
}

static void memoryProtectionInit()
{
	sUnprotectedPagesCount = 0;
}

static void memoryProtectionRollback()
{
	for (uint16_t i = 0; i < sUnprotectedPagesCount; i++)
	{
		uint16_t page = sUnprotectedPages[i];
		void* addr = (void*)((uintptr_t)RSP::Rdram + page * PAGE_SIZE);
		DWORD oldProtect;
		VirtualProtect(addr, PAGE_SIZE, PAGE_READONLY, &oldProtect);
	}
}

struct MemoryProtectionGuard
{
	MemoryProtectionGuard()
	{
		memoryProtectionInit();
	}
	~MemoryProtectionGuard()
	{
		memoryProtectionRollback();
	}
};

#ifdef DOWS
#include "wine/exception.h"
#define GLN_TRY __TRY
#define GLN_EXCEPT __EXCEPT(dows_filter)
#define GLN_ENDTRY __ENDTRY
static int dows_filter(struct _EXCEPTION_POINTERS* ptr)
{
	return memoryFilter(ptr->ExceptionRecord->ExceptionCode, ptr);
}
#else
#define GLN_TRY __try
#define GLN_EXCEPT __except (memoryFilter(_exception_code(), _exception_info()))
#define GLN_ENDTRY
#endif

	static void rsp_dma_write_impl(RSP::CPUState *rsp)
	{
		uint32_t length_reg = *rsp->cp0.cr[CP0_REGISTER_DMA_WRITE_LENGTH];
		uint32_t length = (length_reg & 0xFFF) + 1;
		uint32_t skip = (length_reg >> 20) & 0xFFF;
		unsigned count = (length_reg >> 12) & 0xFF;

		// Force alignment.
		length = (length + 0x7) & ~0x7;
		*rsp->cp0.cr[CP0_REGISTER_DMA_CACHE] &= ~0x3;
		*rsp->cp0.cr[CP0_REGISTER_DMA_DRAM] &= ~0x7;

		uint32_t dest = *rsp->cp0.cr[CP0_REGISTER_DMA_DRAM];
		uint32_t source = *rsp->cp0.cr[CP0_REGISTER_DMA_CACHE];

#ifdef INTENSE_DEBUG
		fprintf(stderr, "DMA WRITE: (0x%x <- 0x%x) len %u, count %u, skip %u\n", dest & 0x7ffffc, source & 0x1ffc,
		        length, count + 1, skip);
#endif

		unsigned i = 0;
		do
		{
			unsigned j = 0;

			do
			{
				uint32_t source_addr = (source & 0x1000) | ((source + j) & 0xFFC);
				uint32_t dest_addr = (dest + j) & 0x7FFFFC;

				rsp->rdram[dest_addr >> 2] =
				    (source_addr & 0x1000) ? rsp->imem[(source_addr & 0xfff) >> 2] : rsp->dmem[source_addr >> 2];

				j += 4;
			} while (j < length);

			source = (source & 0x1000) | ((source + length) & 0xFFF);
			dest += length + skip;
		} while (++i <= count);

		*rsp->cp0.cr[CP0_REGISTER_DMA_CACHE] = source;
		*rsp->cp0.cr[CP0_REGISTER_DMA_DRAM] = dest;
		*rsp->cp0.cr[CP0_REGISTER_DMA_WRITE_LENGTH] = 0xff8;
#ifdef INTENSE_DEBUG
		log_rsp_mem_parallel();
#endif
	}
	
	static void rsp_dma_write(RSP::CPUState *rsp)
	{
		MemoryProtectionGuard memGuard;
		GLN_TRY
		{
			rsp_dma_write_impl(rsp);
		}
		GLN_EXCEPT
		{
		}
		GLN_ENDTRY
	}
#endif

	int JIT_DECL RSP_MTC0(RSP::CPUState *rsp, unsigned rd, unsigned rt)
	{
		uint32_t val = rsp->sr[rt];

		switch (static_cast<CP0Registers>(rd & 15))
		{
		case CP0_REGISTER_DMA_CACHE:
			*rsp->cp0.cr[CP0_REGISTER_DMA_CACHE] = val & 0x1fff;
			break;

		case CP0_REGISTER_DMA_DRAM:
			*rsp->cp0.cr[CP0_REGISTER_DMA_DRAM] = val & 0xffffff;
			break;

		case CP0_REGISTER_DMA_READ_LENGTH:
			*rsp->cp0.cr[CP0_REGISTER_DMA_READ_LENGTH] = val;
#ifdef PARALLEL_INTEGRATION
			return rsp_dma_read(rsp);
#else
			return MODE_DMA_READ;
#endif

		case CP0_REGISTER_DMA_WRITE_LENGTH:
			*rsp->cp0.cr[CP0_REGISTER_DMA_WRITE_LENGTH] = val;
#ifdef PARALLEL_INTEGRATION
			rsp_dma_write(rsp);
#endif
			break;

		case CP0_REGISTER_SP_STATUS:
			return rsp_status_write(rsp, val);

		case CP0_REGISTER_SP_SEMAPHORE:
			// Any write to the semaphore register, regardless of value, sets it to 0 for the next read
			*rsp->cp0.cr[CP0_REGISTER_SP_SEMAPHORE] = 0;
			break;

		case CP0_REGISTER_CMD_START:
#ifdef INTENSE_DEBUG
			fprintf(stderr, "CMD_START 0x%x\n", val & 0xfffffff8u);
#endif
			*rsp->cp0.cr[CP0_REGISTER_CMD_START] = *rsp->cp0.cr[CP0_REGISTER_CMD_CURRENT] =
			    *rsp->cp0.cr[CP0_REGISTER_CMD_END] = val & 0xfffffff8u;
			break;

		case CP0_REGISTER_CMD_END:
#ifdef INTENSE_DEBUG
			fprintf(stderr, "CMD_END 0x%x\n", val & 0xfffffff8u);
#endif
			*rsp->cp0.cr[CP0_REGISTER_CMD_END] = val & 0xfffffff8u;

#ifdef PARALLEL_INTEGRATION
			RSP::rsp.ProcessRdpList();
#endif
			break;

		case CP0_REGISTER_CMD_CLOCK:
			*rsp->cp0.cr[CP0_REGISTER_CMD_CLOCK] = val;
			break;

		case CP0_REGISTER_CMD_STATUS:
			*rsp->cp0.cr[CP0_REGISTER_CMD_STATUS] &= ~(!!(val & 0x1) << 0);
			*rsp->cp0.cr[CP0_REGISTER_CMD_STATUS] |= (!!(val & 0x2) << 0);
			*rsp->cp0.cr[CP0_REGISTER_CMD_STATUS] &= ~(!!(val & 0x4) << 1);
			*rsp->cp0.cr[CP0_REGISTER_CMD_STATUS] |= (!!(val & 0x8) << 1);
			*rsp->cp0.cr[CP0_REGISTER_CMD_STATUS] &= ~(!!(val & 0x10) << 2);
			*rsp->cp0.cr[CP0_REGISTER_CMD_STATUS] |= (!!(val & 0x20) << 2);
			*rsp->cp0.cr[CP0_REGISTER_CMD_TMEM_BUSY] &= !(val & 0x40) * -1;
			*rsp->cp0.cr[CP0_REGISTER_CMD_CLOCK] &= !(val & 0x200) * -1;
			break;

		case CP0_REGISTER_CMD_CURRENT:
		case CP0_REGISTER_CMD_BUSY:
		case CP0_REGISTER_CMD_PIPE_BUSY:
		case CP0_REGISTER_CMD_TMEM_BUSY:
			break;

		default:
			*rsp->cp0.cr[rd & 15] = val;
			break;
		}

		return MODE_CONTINUE;
    }

    int JIT_DECL RSP_MTC0(RSP::CPUState *rsp, uint32_t value)
    {
	    PackedCP packed;
	    packed.value = value;
	    return RSP_MTC0(rsp, packed.rd, packed.rt);
    }
}
