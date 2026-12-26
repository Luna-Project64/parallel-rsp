#pragma once

#ifdef DOWS

#define JIT_DECL
#define JIT_VECTORDECL
#define JIT_UA_DECL

#else

#ifndef __x86_64__
#define HAS_FASTCALL
#endif

#define JIT_DECL __fastcall

#if defined(_WIN32) && (defined(_MSC_VER) || (!defined(__x86_64__) && !defined(_M_X64)))
#define JIT_VECTORDECL __vectorcall
#else
#define JIT_VECTORDECL
#endif

#ifdef HAS_FASTCALL
#define JIT_UA_DECL __stdcall
#else
#define JIT_UA_DECL JIT_DECL
#endif

#endif
