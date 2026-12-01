// The fatal path's watchdog (issue #19): plat_fatal_notice() shows its dialog modally on the crashing thread, and where
// that dialog cannot be dismissed (an aarch64 Linux handheld) the dead process stayed frozen until it was killed. Armed
// before the dialog, the OS ends the process anyway. No SDL and nothing else from the runtime: it links alone
// (tools/test_fatal_timeout.c).
#include <stdint.h>
#include <stdlib.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN  // (the runtime's build sets it; a standalone test build does not)
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

#ifdef _WIN32
static DWORD WINAPI fatal_timeout_thread(LPVOID after_ms) {
    Sleep((DWORD)(uintptr_t)after_ms);
    TerminateProcess(GetCurrentProcess(), 3);
    return 0;
}
#endif

// secs: the timeout, unless LARECOMP_FATAL_DIALOG_SECS (read once) overrides it so a test run can shorten the wait.
void rt_fatal_timeout_arm(int secs) {
    static int from_env = -1;  // (read once: the crash handler may be the first caller, from signal context)
    if (from_env < 0) {
        const char *e = getenv("LARECOMP_FATAL_DIALOG_SECS");
        from_env = e ? atoi(e) : 0;
    }
    if (from_env > 0) secs = from_env;
    if (secs <= 0) return;
#ifdef _WIN32
    // (a failed CreateThread is not worth reporting: the abort() after the dialog ends the process)
    HANDLE t = CreateThread(NULL, 0, fatal_timeout_thread, (LPVOID)(uintptr_t)((DWORD)secs * 1000), 0, NULL);
    if (t) CloseHandle(t);
#else
    alarm((unsigned)secs);  // (alarm() is async-signal-safe; SIGALRM's default action ends the process)
#endif
}
