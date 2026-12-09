// SKY-28: what NVIDIA's static NGX loader (nvsdk_ngx_s.lib, built with Microsoft's compiler against its static C
// runtime) asks of that runtime and MinGW does not have: the /GS stack cookie, the float marker and the range-check
// report. Only built with NGX (LARECOMP_NGX_SDK). Longshot's mingw_msvc_shims.c (the owner's code, MIT here).
#if defined(__MINGW32__) && defined(LARECOMP_NGX)
#include <windows.h>

#include <stdint.h>
#include <stdlib.h>

int _fltused = 0x9875;  // (the value MSVC's runtime gives it: only its presence matters)

// /GS: a cookie in each guarded frame, checked on return.
uintptr_t __security_cookie = (uintptr_t)0x00002B992DDFA232ull;

__attribute__((constructor)) static void security_cookie_init(void)
{
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    uintptr_t c = (uintptr_t)t.QuadPart ^ (uintptr_t)GetCurrentProcessId() ^ ((uintptr_t)GetCurrentThreadId() << 32);
    c &= 0x0000FFFFFFFFFFFFull;  // (MSVC keeps the top 16 bits clear)
    if (c) __security_cookie = c;
}

void __security_check_cookie(uintptr_t cookie)
{
    if (cookie != __security_cookie) __fastfail(2);  // FAST_FAIL_STACK_COOKIE_CHECK_FAILURE
}

void __report_rangecheckfailure(void) { __fastfail(8); }  // FAST_FAIL_RANGE_CHECK_FAILURE

// MSVC's stack probe for frames over a page (same contract as MinGW's ___chkstk_ms on x64).
__asm__(".text\n.globl __chkstk\n__chkstk:\n    jmp ___chkstk_ms\n");

// The unwind handler of /GS frames: it checks the frame's cookie, then lets the search go on.
EXCEPTION_DISPOSITION __GSHandlerCheck(PEXCEPTION_RECORD record, void *frame, PCONTEXT context, void *dispatcher)
{
    (void)record, (void)frame, (void)context, (void)dispatcher;
    return ExceptionContinueSearch;
}

// Control Flow Guard: NVIDIA's loader is built /guard:cf, so before every indirect call it runs
// `call *__guard_check_icall_fptr` with the target in rcx (and `call *__guard_dispatch_icall_fptr` with it in rax).
// mingw-w64's libmingwex defines both (mingw_cfguard_support.o), but keeps the no-op `ret` / `jmp *%rax` stubs they
// point at in a `.00cfg` DATA section (no execute flag): lld keeps it that way, so the first indirect call inside NGX's
// init faulted at the start of .00cfg (the player's "host pc" was a data address of the exe, its "lr" inside the NGX
// loader). Defining the pointers here keeps that object out of the link and puts the stubs in .text.
static void ngx_cfg_check_nop(void *target) { (void)target; }
void (*__guard_check_icall_fptr)(void *) = ngx_cfg_check_nop;

#ifdef __x86_64__
__asm__(".text\n.p2align 4\nngx_cfg_dispatch_nop:\n    jmp *%rax\n");
extern void ngx_cfg_dispatch_nop(void);
void (*__guard_dispatch_icall_fptr)(void) = ngx_cfg_dispatch_nop;
#endif
#endif
