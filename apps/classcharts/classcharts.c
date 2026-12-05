/* LiteKern Go: Class Charts. Not a client of our own (docs/FEATURES-PLAN.md says why): an icon that
 * opens the school's student website in the Browser, where the pupil signs in as on any computer.
 * It asks the shell to open Browser with the address, and closes. */
#include "sdk/kern86.h"
#include "kernel/text.h"
#include "kernel/theme.h"

#define SITE "https://www.classcharts.com/student/login"

static struct k86_window win;

static void draw(const char *line)
{
    const struct theme *t = theme_get();
    struct gfx_surface c = { win.canvas, win.w, win.h, win.stride };
    gfx_fill_rect(&c, 0, 0, c.w, c.h, t->window_bg);
    if (line)
        text_draw(&c, (c.w - text_width(line, TEXT_BOLD)) / 2, c.h / 2, line, TEXT_BOLD, t->fg);
    k86_present(0, 0, c.w, c.h);
}

int main(void)
{
    if (k86_window_open(&win))
        return 1;
    draw(0);
    if (!k86_open_with("Browser", 0, "web:", SITE)) {
        k86_log("classcharts: handed to Browser");
        return 0;
    }
    k86_log("classcharts: no Browser to open it in");
    for (;;) {
        struct k86_event ev;
        draw("The Browser app isn't here");
        if (k86_wait_event(&ev) || ev.type == K86_EVENT_CLOSE)
            return 0;
        if (ev.type == K86_EVENT_RESIZE) {
            win.w = ev.x;
            win.h = ev.y;
        }
    }
}
