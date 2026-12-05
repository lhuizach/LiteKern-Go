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
 *   LKX_FAMILY_COUNTER=N the clock's counter (the phone's RTC, counting seconds): N when the count
 *                        starts, running on with the counting clock. With LKX_FAMILY_WALL and without
 *                        this, there is no counter.
 *
 *   LKX_FAMILY_RESET=PATH  the file that asks for the controls to be wiped, in place of the phone's
 *                        /run/lkx-family-reset.
 *
 *   LKX_WEB_RULES=PATH     where the website rules go for the browser engine, in place of the phone's
 *                        /dev/shm/lkx-web-rules.
 *   LKX_WEB_ENGINE=PATH    the engine's "I can filter" marker, in place of the phone's.
 *   LKX_RESOLV=PATH        the resolver's file for the DNS switch, in place of the phone's
 *                        /etc/resolv.conf. Away from the phone and without this, no resolver is touched.
 *
 * None is set on the phone. */
#include "kernel/driver.h"
#include "kernel/family.h"
#include "kernel/timing.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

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
        base = now ? now : 1;       /* not now | 1: a start after "now" would wrap round */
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

/* /run is the system's own, in RAM: outside the extras area and the data disk, so nothing the phone's
 * user can reach puts a file there. The owner: ssh ... touch /run/lkx-family-reset */
int family_host_reset(void)
{
    const char *path = getenv("LKX_FAMILY_RESET");
    return !unlink(path ? path : "/run/lkx-family-reset");
}

int family_host_counter(uint64_t *seconds)
{
    static uint32_t start;
    const char *e = getenv("LKX_FAMILY_COUNTER");
    if (e) {
        uint32_t now = family_host_ms();
        if (!start)
            start = now ? now : 1;
        *seconds = strtoull(e, 0, 10) + (now - start) / 1000;
        return 0;
    }
    if (getenv("LKX_FAMILY_WALL"))
        return -1;
    FILE *f = fopen("/sys/class/rtc/rtc0/since_epoch", "r");
    if (!f)
        return -1;
    unsigned long long v = 0;
    int ok = fscanf(f, "%llu", &v) == 1;
    fclose(f);
    *seconds = v;
    return ok ? 0 : -1;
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
            start = now ? now : 1;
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

/* --- the website rules --------------------------------------------------------------------------- */

#define WEB_RULES     "/dev/shm/lkx-web-rules"
#define WEB_ENGINE    "/extras/alpine/usr/local/share/lkx-webd.filter"
#define SANDBOX_DNS   "/extras/alpine/etc/resolv.conf"  /* the engine's copy, made when it started */
#define DNS_SAVED     ".lkx-network"                    /* beside the resolver's file */
#define DNS_MARK      "# LiteKern family DNS\n"
#define DNS_FAMILY    DNS_MARK "nameserver 1.1.1.3\nnameserver 1.0.0.3\n"   /* Cloudflare: malware, adult */

/* 1 on the phone (its chip, from the device tree): elsewhere only the hooks' paths are touched. */
static int on_phone(void)
{
    static int is = -1;
    if (is < 0) {
        char b[256];
        FILE *f = fopen("/proc/device-tree/compatible", "r");
        size_t n = f ? fread(b, 1, sizeof(b) - 1, f) : 0;
        if (f)
            fclose(f);
        is = 0;
        for (size_t i = 0; i + 12 <= n; i++)
            is |= !memcmp(b + i, "qcom,msm8916", 12);
    }
    return is;
}

/* The file's text, at most room - 1 bytes of it: its length, or -1. */
static int slurp(const char *path, char *b, int room)
{
    FILE *f = fopen(path, "r");
    if (!f)
        return -1;
    int n = (int)fread(b, 1, (size_t)room - 1, f);
    fclose(f);
    b[n] = '\0';
    return n;
}

static void spill(const char *path, const char *text)
{
    FILE *f = fopen(path, "w");
    if (!f)
        return;
    fputs(text, f);
    fclose(f);
}

void family_host_web(const char *text)
{
    const char *path = getenv("LKX_WEB_RULES");
    if (!path && !on_phone())
        return;
    if (!path)
        path = WEB_RULES;
    static char now[8192];
    if (slurp(path, now, sizeof(now)) >= 0 && !strcmp(now, text))
        return;
    char tmp[300];
    snprintf(tmp, sizeof(tmp), "%s.new", path);         /* the engine never reads half of it */
    spill(tmp, text);
    if (rename(tmp, path))
        unlink(tmp);
}

int family_host_filter(void)
{
    const char *path = getenv("LKX_WEB_ENGINE");
    return !access(path ? path : WEB_ENGINE, F_OK);
}

void family_host_dns(int on)
{
    const char *path = getenv("LKX_RESOLV");
    int phone = on_phone();
    if (!path && !phone)
        return;                                         /* never a PC's resolver */
    if (!path)
        path = "/etc/resolv.conf";
    char now[1024], saved[300];
    if (slurp(path, now, sizeof(now)) < 0)
        now[0] = '\0';
    snprintf(saved, sizeof(saved), "%s%s", path, DNS_SAVED);
    int ours = !strncmp(now, DNS_MARK, strlen(DNS_MARK));
    if (on && strcmp(now, DNS_FAMILY)) {
        if (!ours)
            spill(saved, now);                          /* the network's, to put back */
        spill(path, DNS_FAMILY);
    } else if (!on && ours) {
        if (slurp(saved, now, sizeof(now)) < 0)
            now[0] = '\0';
        spill(path, now);
    } else {
        return;
    }
    if (phone)
        spill(SANDBOX_DNS, on ? DNS_FAMILY : now);
}
