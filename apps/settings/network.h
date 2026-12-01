/* LiteKern X — Settings: the Network page (network.c); LiteKern Go's Wi-Fi page. */
#ifndef SETTINGS_NETWORK_H
#define SETTINGS_NETWORK_H

#include "kernel/gfx.h"
#include "kernel/widget.h"
#include "apps/settings/ui.h"
#include "sdk/kern86.h"

int network_page_available(void);                   /* the machine has Ethernet or Wi-Fi */
int network_page_busy(void);                        /* the password dialog or a network's panel: Back closes it */
int network_page_typing(void);                      /* the password dialog: it wants the keyboard */
struct ui_list *network_page_ui(void);              /* the page's rows, to glide */
void network_page_open(struct gfx_surface *canvas);  /* read the state, draw */
void network_page_draw(void);
void network_page_layout(void);                     /* the window was resized */
void network_page_tick(void);                       /* every 2 s while it shows: refresh */
int network_page_spinning(void);                    /* a network is being joined: call network_page_frame often */
void network_page_frame(uint32_t now_ms);           /* turns the loading ring */
void network_page_pointer(const struct k86_event *ev);
void network_page_scroll(const struct k86_event *ev);
void network_page_key(const struct key_event *k);

#endif
