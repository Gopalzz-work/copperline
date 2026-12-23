#include "platform.h"

typedef struct {
    CpInterruptCheck check;
    void *context;
    bool set;
} Interrupt;

/* One process runs one operation at a time, in one thread. */
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
static Interrupt active;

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
