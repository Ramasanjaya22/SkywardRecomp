// SKY-28: the C++ parts NVIDIA's static NGX loader asks of the Microsoft runtime (its /MT builds): the C++ frame
// handler wrapper, thread-safe function-local statics and its operator new/delete. Only built with NGX
// (LARECOMP_NGX_SDK). Longshot's vk_ngx_msvc_rt.cpp (the owner's code, MIT here).
#if defined(__MINGW32__) && defined(LARECOMP_NGX)
#include <windows.h>

#include <climits>
#include <cstdio>
#include <cstdlib>

extern "C" {

// (/GS frames with C++ exception handling: the cookie check is skipped, then the system's frame handler runs)
EXCEPTION_DISPOSITION __CxxFrameHandler3(struct _EXCEPTION_RECORD *record, void *frame, struct _CONTEXT *context,
                                         void *dispatcher);
EXCEPTION_DISPOSITION __GSHandlerCheck_EH(struct _EXCEPTION_RECORD *record, void *frame, struct _CONTEXT *context,
                                          void *dispatcher)
{
    return __CxxFrameHandler3(record, frame, context, dispatcher);
}

// Thread-safe function-local statics, Microsoft's way (thread_safe_statics.cpp).
int _Init_global_epoch = INT_MIN;
thread_local int _Init_thread_epoch = INT_MIN;

static SRWLOCK init_lock = SRWLOCK_INIT;
static CONDITION_VARIABLE init_done = CONDITION_VARIABLE_INIT;

void _Init_thread_header(int *once)
{
    AcquireSRWLockExclusive(&init_lock);
    if (*once == 0) {
        *once = -1;  // (this thread initialises it)
    } else {
        while (*once == -1) {
            SleepConditionVariableSRW(&init_done, &init_lock, 100, 0);
            if (*once == 0) {  // (the other thread's initialiser threw: this one tries)
                *once = -1;
                ReleaseSRWLockExclusive(&init_lock);
                return;
            }
        }
        _Init_thread_epoch = _Init_global_epoch;
    }
    ReleaseSRWLockExclusive(&init_lock);
}

void _Init_thread_footer(int *once)
{
    AcquireSRWLockExclusive(&init_lock);
    ++_Init_global_epoch;
    *once = _Init_global_epoch;
    _Init_thread_epoch = _Init_global_epoch;
    ReleaseSRWLockExclusive(&init_lock);
    WakeAllConditionVariable(&init_done);
}

void _Init_thread_abort(int *once)  // (an initialiser that threw: the next thread tries again)
{
    AcquireSRWLockExclusive(&init_lock);
    *once = 0;
    ReleaseSRWLockExclusive(&init_lock);
    WakeAllConditionVariable(&init_done);
}

// Microsoft's operator new / delete (its decorated names). The C heap: only NVIDIA's code calls them and frees only
// what it allocated. Out of memory ends the process (libc++'s exception would not be caught by MSVC handlers).
[[noreturn]] static void msvc_fatal(const char *what)
{
    fprintf(stderr, "vk: NVIDIA DLSS: %s in NVIDIA's NGX code\n", what);
    fflush(stderr);
    abort();
}

void *msvc_operator_new(size_t size) __asm__("??2@YAPEAX_K@Z");
void *msvc_operator_new(size_t size)
{
    if (void *p = malloc(size ? size : 1)) return p;
    msvc_fatal("out of memory");
}

void msvc_operator_delete(void *p) __asm__("??3@YAXPEAX@Z");
void msvc_operator_delete(void *p) { free(p); }

[[noreturn]] void msvc_xbad_alloc() __asm__("?_Xbad_alloc@std@@YAXXZ");
void msvc_xbad_alloc() { msvc_fatal("out of memory (std::bad_alloc)"); }

[[noreturn]] void msvc_xlength_error(const char *what) __asm__("?_Xlength_error@std@@YAXPEBD@Z");
void msvc_xlength_error(const char *what) { msvc_fatal(what ? what : "std::length_error"); }

}  // extern "C"
#endif
