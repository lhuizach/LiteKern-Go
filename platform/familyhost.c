/* LiteKern Go: the family controls' clocks (kernel/family.h), and their test hooks.
 *
 *   LKX_FAMILY_SPEED=N   the counting clock runs N times faster than real time (1 by default), so a
 *                        test sees minutes pass in seconds. The whole counting follows it, and so does
 *                        the scripted wall clock below.
 *   LKX_FAMILY_WALL=...  the wall clock, scripted: "T=YYYY-MM-DD HH:MM:SS;T=..." where T is seconds of
 *                        the counting clock since the count started. From each T on, the date runs on
 *                        from the date given, until the next entry. A later entry may be earlier than
 *                        what the clock showed: the clock going backwards. Without it, rtc0's.
 *
 * Neither is set on the phone. */
#include "kernel/driver.h"
#include "kernel/family.h"
#include "kernel/timing.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static uint32_t speed(void)
{
    static uint32_t v;
    if (!v) {
        const char *e = getenv("LKX_FAMILY_SPEED");
        long n = e ? atol(e) : 1;
        v = n >= 1 && n <= 10000 ? (uint32_t)n : 1;
    }
    return v;
}

uint32_t family_host_ms(void)
{
    static uint32_t base;
    uint32_t now = uptime_ms();
    if (!base)
        base = now | 1;
    return base + (now - base) * speed();
}

#define STEPS 16
static struct {
    uint32_t at_s;
    time_t t;
} step[STEPS];
static int nsteps = -1;

static void parse_script(const char *e)
{
    nsteps = 0;
    while (e && *e && nsteps < STEPS) {
        unsigned at;
        int y, mo, d, h, mi, s, used = 0;
        if (sscanf(e, "%u=%d-%d-%d %d:%d:%d%n", &at, &y, &mo, &d, &h, &mi, &s, &used) != 7)
            break;
        struct tm tm = { .tm_year = y - 1900, .tm_mon = mo - 1, .tm_mday = d, .tm_hour = h, .tm_min = mi, .tm_sec = s };
        step[nsteps].at_s = at;
        step[nsteps].t = timegm(&tm);
        nsteps++;
        e += used;
        while (*e == ';' || *e == ' ')
            e++;
    }
}

int family_host_wall(struct rtc_time *out)
{
    static uint32_t start;
    const char *e = getenv("LKX_FAMILY_WALL");
    if (e) {
        if (nsteps < 0)
            parse_script(e);
        uint32_t now = family_host_ms();
        if (!start)
            start = now | 1;
        uint32_t s = (now - start) / 1000;
        int pick = -1;
        for (int i = 0; i < nsteps; i++)
            if (step[i].at_s <= s)
                pick = i;
        if (pick < 0)
            return -1;
        time_t t = step[pick].t + (time_t)(s - step[pick].at_s);
        struct tm tm;
        gmtime_r(&t, &tm);
        *out = (struct rtc_time){ (uint16_t)(tm.tm_year + 1900), (uint8_t)(tm.tm_mon + 1), (uint8_t)tm.tm_mday,
                                  (uint8_t)tm.tm_hour, (uint8_t)tm.tm_min, (uint8_t)tm.tm_sec, (uint8_t)tm.tm_wday };
        return 0;
    }
    device_t *rtc = device_find("rtc0");
    if (!rtc || rtc->state != DEVICE_BOUND || dev_read(rtc, out, sizeof(*out)) != (int)sizeof(*out))
        return -1;
    return 0;
}
