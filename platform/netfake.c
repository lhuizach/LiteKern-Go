/* LiteKern Go: pretend Wi-Fi for the PC (netfake.h). */
#include "platform/netfake.h"
#include "kernel/errno.h"
#include "kernel/printk.h"
#include "kernel/timing.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GOOD_PASSWORD "password123"

static struct {
    const char *ssid;
    int signal, secure, known;
} nets[] = {                            /* strongest first, as a scan gives them */
    { "HomeNet", 92, 1, 1 },
    { "Kitchen Speaker", 68, 1, 1 },
    { "BT-7XK2", 61, 1, 0 },
    { "SKY4F1A9", 38, 1, 0 },
    { "Cafe Guest", 18, 0, 0 },
};
#define NNETS ((int)(sizeof(nets) / sizeof(nets[0])))

static int on = 1, joined = 0, refused = -1;   /* indexes into nets; -1: none */

static int pending = -1, pending_ok;    /* being joined, and how it'll end */
static uint32_t pending_due;

/* The join under way, once its time is up. */
static void finish(void)
{
    if (pending < 0 || (int32_t)(uptime_ms() - pending_due) < 0)
        return;
    if (pending_ok) {
        refused = -1;
        joined = pending;
        nets[pending].known = 1;
        kprintf("net: Wi-Fi connected to %s\n", nets[pending].ssid);
    } else {
        refused = pending;
        joined = -1;
        kprintf("net: Wi-Fi: the password for %s was refused\n", nets[pending].ssid);
    }
    pending = -1;
}

static int find(const char *ssid)
{
    for (int i = 0; i < NNETS; i++)
        if (!strcmp(nets[i].ssid, ssid))
            return i;
    return -1;
}

void netfake_status(struct k86_net *out)
{
    memset(out, 0, sizeof(*out));
    finish();
    if (on && pending >= 0) {
        out->wifi = K86_NET_CONNECTING;
        snprintf(out->ssid, sizeof(out->ssid), "%s", nets[pending].ssid);
        return;
    }
    int named = refused >= 0 ? refused : joined;
    out->wifi = !on ? K86_NET_OFF : refused >= 0 ? K86_NET_WRONG_KEY : joined >= 0 ? K86_NET_UP : K86_NET_DOWN;
    if (on && named >= 0)
        snprintf(out->ssid, sizeof(out->ssid), "%s", nets[named].ssid);
    if (out->wifi == K86_NET_UP) {
        out->signal = (uint8_t)nets[joined].signal;
        snprintf(out->address, sizeof(out->address), "192.168.1.24");
    }
}

int netfake_scan(struct k86_wifi *out, int max)
{
    finish();
    if (!on)
        return 0;
    for (int i = 0; i < NNETS && i < max; i++) {
        memset(&out[i], 0, sizeof(out[i]));
        snprintf(out[i].ssid, sizeof(out[i].ssid), "%s", nets[i].ssid);
        out[i].signal = (uint8_t)nets[i].signal;
        out[i].secure = (uint8_t)nets[i].secure;
        out[i].known = (uint8_t)nets[i].known;
        out[i].connected = joined == i;
    }
    return NNETS;
}

int netfake_join(const char *ssid, const char *password)
{
    int i = find(ssid);
    if (!on || i < 0)
        return -ENODEV;
    size_t n = strlen(password);
    if (n && (n < 8 || n > 63))
        return -EINVAL;
    kprintf("net: Wi-Fi: joining %s\n", ssid);
    pending_ok = !nets[i].secure || (n ? !strcmp(password, GOOD_PASSWORD) : nets[i].known);
    const char *wait = getenv("LKX_FAKE_WIFI");
    int ms = wait ? atoi(wait) : 0;
    pending = i;
    pending_due = uptime_ms() + (ms >= 100 ? (uint32_t)ms : 0);
    refused = joined = -1;
    finish();
    return 0;
}

int netfake_forget(const char *ssid)
{
    int i = find(ssid);
    if (i < 0 || !nets[i].known)
        return -ENOENT;
    nets[i].known = 0;
    if (joined == i)
        joined = -1;
    kprintf("net: Wi-Fi: forgot %s\n", ssid);
    return 0;
}

int netfake_wifi_set(int want)
{
    on = want != 0;
    refused = pending = -1;
    if (on && joined < 0)                   /* as wpa_supplicant does: back to one it knows */
        for (int i = 0; i < NNETS && joined < 0; i++)
            if (nets[i].known)
                joined = i;
    kprintf("net: Wi-Fi %s\n", on ? "on" : "off");
    return 0;
}
