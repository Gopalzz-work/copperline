#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "stop.h"

/* The system calls the handler in another thread. */
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
static volatile LONG stop_asked;

// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
static bool watching;

/* TRUE: no other handler runs, so the process does not end. The end of the
 * console, of the session or of the system is not handled, because the system
 * then permits only a few seconds. */
static BOOL WINAPI ask_to_stop(DWORD event)
{
    if (event != CTRL_C_EVENT && event != CTRL_BREAK_EVENT) {
        return FALSE;
    }
    (void)InterlockedExchange(&stop_asked, 1L);
    return TRUE;
}

/* If the caller ignores Ctrl+C, the system calls no handler for it. */
void cp_platform_stop_watch(void)
{
    (void)InterlockedExchange(&stop_asked, 0L);
    watching = (bool)(SetConsoleCtrlHandler(ask_to_stop, TRUE) != 0);
}

bool cp_platform_stop_asked(void)
{
    return (bool)(InterlockedCompareExchange(&stop_asked, 0L, 0L) != 0L);
}

void cp_platform_stop_end(void)
{
    if (watching) {
        (void)SetConsoleCtrlHandler(ask_to_stop, FALSE);
        watching = false;
    }
}

#ifdef COPPERLINE_TEST_FAULTS
/* A real console event goes to each process of the console, also to the test
 * program. So the test calls the handler, if the watch is on. */
void cp_platform_stop_test(void)
{
    if (watching) {
        (void)ask_to_stop(CTRL_C_EVENT);
    }
}
#endif
