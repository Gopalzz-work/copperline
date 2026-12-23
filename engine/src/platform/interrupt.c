#include "platform.h"

typedef struct {
    CpInterruptCheck check;
    void *context;
    bool set;
} Interrupt;

/* One process runs one operation at a time, in one thread. */
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
static Interrupt active;
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
static unsigned long long processes;

void cp_platform_process_add(void)
{
    processes++;
}

unsigned long long cp_platform_process_count(void)
{
    return processes;
}

void cp_platform_set_interrupt(CpInterruptCheck check, void *context)
{
    active.check = check;
    active.context = context;
    active.set = false;
}

bool cp_platform_interrupted(void)
{
    if (active.check == NULL) {
        return false;
    }
    if (!active.set) {
        active.set = active.check(active.context);
    }
    return active.set;
}

typedef struct {
    CpEndCleanup run;
    void *context;
} Cleanup;

// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
static Cleanup at_end;

void cp_platform_set_cleanup(CpEndCleanup cleanup, void *context)
{
    at_end.run = cleanup;
    at_end.context = context;
}

void cp_platform_run_cleanup(void)
{
    const Cleanup last = at_end;
    at_end.run = NULL;
    at_end.context = NULL;
    if (last.run != NULL) {
        last.run(last.context);
    }
}
