/* LiteKern Go: the auto-lock (see kernel/autolock.h). */
#include "kernel/autolock.h"
#include "kernel/desktop.h"
#include "kernel/machine.h"
#include "kernel/printk.h"
#include "kernel/setup.h"
#include "kernel/timing.h"
#include "defaults.h"

static uint32_t idle_since;                         /* uptime_ms() of the last input */
static uint32_t idle_s = DEFAULT_SCREENSAVER_S;     /* Settings can change it (0: never) */

void autolock_input(void)
{
    idle_since = uptime_ms();
}

uint32_t autolock_timeout(void)
{
    return idle_s;
}

void autolock_set_timeout(uint32_t seconds)
{
    idle_s = seconds;
    idle_since = uptime_ms();           /* counting starts again from now */
}

void autolock_poll(void)
{
    /* Dark already, or the first-run setup (Power does nothing there either): nothing to count.
     * So a screen that comes on without any input (the charger) gets the whole time again. */
    if (!machine_screen_on() || setup_active()) {
        idle_since = uptime_ms();
        return;
    }
    if (!idle_s || !desktop_started() || uptime_ms() - idle_since < idle_s * 1000)
        return;
    kprintf("autolock: idle %u s\n", (uptime_ms() - idle_since) / 1000);
    idle_since = uptime_ms();
    desktop_lock_screen_off();
}
