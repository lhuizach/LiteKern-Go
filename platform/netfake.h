/* LiteKern Go: pretend Wi-Fi for the PC, which leaves the PC's network alone. With
 * LKX_FAKE_WIFI set (and not on the phone), net.c answers from here, so the Wi-Fi screens
 * can be looked at and tested. The networks are made up; a new secured one takes the
 * password "password123" and refuses any other. LKX_FAKE_WIFI=2000 (any number from 100)
 * makes a join take that many ms, as a real one does; otherwise it's at once. */
#ifndef LKX_NETFAKE_H
#define LKX_NETFAKE_H

#include "kernel/net.h"

void netfake_status(struct k86_net *out);
int netfake_scan(struct k86_wifi *out, int max);
int netfake_join(const char *ssid, const char *password);
int netfake_forget(const char *ssid);
int netfake_wifi_set(int on);

#endif
