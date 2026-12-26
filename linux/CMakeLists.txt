cmake_minimum_required(VERSION 3.24)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(CMAKE_C_COMPILER "clang" CACHE STRING "C compiler" FORCE)
set(CMAKE_CXX_COMPILER "clang++" CACHE STRING "C++ compiler" FORCE)

# set (CMAKE_C_FLAGS "" CACHE STRING "C flags" FORCE)
# set (CMAKE_CXX_FLAGS "" CACHE STRING "C++ flags" FORCE)

project(ParallelRsp LANGUAGES C CXX)

set(CMAKE_C_STANDARD 99)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})

set(CMAKE_BUILD_RPATH_USE_ORIGIN ON)
set(CMAKE_INSTALL_RPATH "$ORIGIN/../../rt")
set(CMAKE_BUILD_RPATH "$ORIGIN/../../rt")
set(CMAKE_BUILD_WITH_INSTALL_RPATH TRUE)

# Optional: keep the source tree clean by using an out-of-source build.
if("${CMAKE_SOURCE_DIR}" STREQUAL "${CMAKE_BINARY_DIR}")
    message(WARNING "In-source build detected. It is recommended to build in a separate directory.")
endif()

# Root of the parallel-rsp source tree (one level up from linux/).
get_filename_component(PARALLEL_RSP_ROOT ${CMAKE_SOURCE_DIR}/.. ABSOLUTE)

set(DOWS ${CMAKE_SOURCE_DIR}/dows-release)

add_compile_options(
    -mssse3
    -fms-extensions
    -ivfsoverlay ${DOWS}/win.yaml
    -Wall -Wextra
    -Wno-missing-field-initializers
    -Wno-empty-body
    -Wno-unused-parameter
    -ffast-math
    -ggdb
#    -fsanitize=address
)
#add_link_options(-fsanitize=address)

include_directories(
    ${PARALLEL_RSP_ROOT}
    ${PARALLEL_RSP_ROOT}/arch/simd/rsp
)

# TODO: enable LTO for Release when ready.
# add_compile_options($<$<CONFIG:Release>:-flto=thin>)

option(PARALLEL_RSP_DEBUG_JIT "Enable the debug JIT." OFF)

add_library(parallel-rsp SHARED
    ${PARALLEL_RSP_ROOT}/parallel.cpp
    ${PARALLEL_RSP_ROOT}/jit_allocator.cpp
    ${PARALLEL_RSP_ROOT}/jit_allocator.hpp
    ${PARALLEL_RSP_ROOT}/jit_decl.h
    ${PARALLEL_RSP_ROOT}/rsp/vfunctions.cpp
    ${PARALLEL_RSP_ROOT}/rsp_jit.cpp
    ${PARALLEL_RSP_ROOT}/rsp_jit.hpp
    ${PARALLEL_RSP_ROOT}/rsp_disasm.cpp
    ${PARALLEL_RSP_ROOT}/rsp_disasm.hpp
    ${PARALLEL_RSP_ROOT}/rsp/ls.cpp
    ${PARALLEL_RSP_ROOT}/rsp/pipeline.h
    ${PARALLEL_RSP_ROOT}/rsp/reciprocal.cpp
    ${PARALLEL_RSP_ROOT}/rsp/reciprocal.h
    ${PARALLEL_RSP_ROOT}/Zilmar_Rsp.h
    ${PARALLEL_RSP_ROOT}/rsp/cp0.cpp
    ${PARALLEL_RSP_ROOT}/rsp/cp2.cpp
    ${PARALLEL_RSP_ROOT}/arch/simd/rsp/rsp_core.cpp
    ${PARALLEL_RSP_ROOT}/arch/simd/rsp/clamp.h
    ${PARALLEL_RSP_ROOT}/arch/simd/rsp/rsp_common.h
    ${PARALLEL_RSP_ROOT}/arch/simd/rsp/SSE2NEON.h
    ${PARALLEL_RSP_ROOT}/arch/simd/rsp/rsp_impl.h
    ${PARALLEL_RSP_ROOT}/arch/simd/rsp/vcr.h
    ${PARALLEL_RSP_ROOT}/arch/simd/rsp/vabs.h
    ${PARALLEL_RSP_ROOT}/arch/simd/rsp/vadd.h
    ${PARALLEL_RSP_ROOT}/arch/simd/rsp/vaddc.h
    ${PARALLEL_RSP_ROOT}/arch/simd/rsp/vand.h
    ${PARALLEL_RSP_ROOT}/arch/simd/rsp/vch.h
    ${PARALLEL_RSP_ROOT}/arch/simd/rsp/vcl.h
    ${PARALLEL_RSP_ROOT}/arch/simd/rsp/vcmp.h
    ${PARALLEL_RSP_ROOT}/arch/simd/rsp/vdivh.h
    ${PARALLEL_RSP_ROOT}/arch/simd/rsp/vmac.h
    ${PARALLEL_RSP_ROOT}/arch/simd/rsp/vmrg.h
    ${PARALLEL_RSP_ROOT}/arch/simd/rsp/vmudh.h
    ${PARALLEL_RSP_ROOT}/arch/simd/rsp/vmul.h
    ${PARALLEL_RSP_ROOT}/arch/simd/rsp/vmull.h
    ${PARALLEL_RSP_ROOT}/arch/simd/rsp/vmulh.h
    ${PARALLEL_RSP_ROOT}/arch/simd/rsp/vmuln.h
    ${PARALLEL_RSP_ROOT}/arch/simd/rsp/vor.h
    ${PARALLEL_RSP_ROOT}/arch/simd/rsp/vrcpsq.h
    ${PARALLEL_RSP_ROOT}/arch/simd/rsp/vrsq.h
    ${PARALLEL_RSP_ROOT}/arch/simd/rsp/vsub.h
    ${PARALLEL_RSP_ROOT}/arch/simd/rsp/vsubc.h
    ${PARALLEL_RSP_ROOT}/arch/simd/rsp/vxor.h
    ${PARALLEL_RSP_ROOT}/arch/simd/rsp/vmulm.h
)

if(PARALLEL_RSP_DEBUG_JIT)
    target_sources(parallel-rsp PRIVATE
        ${PARALLEL_RSP_ROOT}/debug_rsp.cpp
        ${PARALLEL_RSP_ROOT}/debug_rsp.hpp
        ${PARALLEL_RSP_ROOT}/debug_jit.cpp
        ${PARALLEL_RSP_ROOT}/debug_jit.hpp
        ${PARALLEL_RSP_ROOT}/cpu_state.hpp
    )
    target_compile_definitions(parallel-rsp PRIVATE DEBUG_JIT)
endif()

target_compile_definitions(parallel-rsp PRIVATE
    PARALLEL_INTEGRATION
    PARALLEL_RSP_LIGHTNING
    DOWS __WINESRC__ WINE_UNICODE_NATIVE WINE_UNIX_LIB _M_X64
    _WCHAR_T_DEFINED _WCTYPE_T_DEFINED
)

target_include_directories(parallel-rsp PRIVATE
    /dows
    ${DOWS}/include
    ${DOWS}/idl
)

target_link_libraries(parallel-rsp PRIVATE ${DOWS}/lib/libdows.so)

target_compile_options(parallel-rsp PRIVATE -fvisibility=default)

option(PARALLEL_RSP_BAKED_LIGHTNING "Use built-in Lightning." ON)

if(PARALLEL_RSP_BAKED_LIGHTNING)
    add_library(lightning STATIC
        ${PARALLEL_RSP_ROOT}/lightning/lib/jit_disasm.c
        ${PARALLEL_RSP_ROOT}/lightning/lib/jit_memory.c
        ${PARALLEL_RSP_ROOT}/lightning/lib/jit_names.c
        ${PARALLEL_RSP_ROOT}/lightning/lib/jit_note.c
        ${PARALLEL_RSP_ROOT}/lightning/lib/jit_print.c
        ${PARALLEL_RSP_ROOT}/lightning/lib/jit_size.c
        ${PARALLEL_RSP_ROOT}/lightning/lib/lightning.c)
    target_include_directories(lightning PUBLIC
        ${PARALLEL_RSP_ROOT}/lightning/include)
    target_compile_options(lightning PRIVATE ${PARALLEL_RSP_CXX_FLAGS})
    target_link_libraries(parallel-rsp PRIVATE lightning)
endif()

target_link_options(parallel-rsp PRIVATE
    "-Wl,--version-script=${CMAKE_SOURCE_DIR}/parallel-rsp.sym")
