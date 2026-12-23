#include <signal.h>
#include <stddef.h>
#include "stop.h"

enum { STOP_SIGNALS = 3 };
static const int stop_signals[STOP_SIGNALS] = {SIGHUP, SIGINT, SIGTERM};

/* Only the handler and the start of a watch set it. */
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
static volatile sig_atomic_t stop_asked;

typedef struct {
    struct sigaction before[STOP_SIGNALS];
    bool changed[STOP_SIGNALS];
} Watch;

// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
static Watch watch;

static void ask_to_stop(int number)
{
    (void)number;
    stop_asked = 1;
}

/* sigaction keeps the handler after a signal. signal() does not on each system,
 * and then the second of two signals ends the program. The earlier action is
 * read first, so an ignored signal is never caught. */
void cp_platform_stop_watch(void)
{
    stop_asked = 0;
    for (size_t i = 0U; i < (size_t)STOP_SIGNALS; ++i) {
        struct sigaction action = {0};
        action.sa_handler = ask_to_stop;
        action.sa_flags = SA_RESTART;
        watch.changed[i] = (bool)(
            sigemptyset(&action.sa_mask) == 0
            && sigaction(stop_signals[i], NULL, &watch.before[i]) == 0
            && watch.before[i].sa_handler != SIG_IGN
            && sigaction(stop_signals[i], &action, NULL) == 0);
    }
}

bool cp_platform_stop_asked(void)
{
    return (bool)(stop_asked != 0);
}

void cp_platform_stop_end(void)
{
    for (size_t i = 0U; i < (size_t)STOP_SIGNALS; ++i) {
        if (watch.changed[i]) {
            (void)sigaction(stop_signals[i], &watch.before[i], NULL);
            watch.changed[i] = false;
        }
    }
}

#ifdef COPPERLINE_TEST_FAULTS
void cp_platform_stop_test(void)
{
    (void)raise(SIGTERM);
}
#endif
