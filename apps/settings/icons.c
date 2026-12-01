/* LiteKern Go — Settings: the main list's icons, a white symbol on a coloured rounded
 * square, drawn in code (ui.h). */
#include "apps/settings/ui.h"

/* A ring (or, with r0 = 0, a disc) about cx, cy, anti-aliased with 4x4 samples a pixel.
 * up_only: just the quarter above the centre, for the Wi-Fi arcs. */
static void ring(struct gfx_surface *s, int cx, int cy, int r0, int r1, int up_only, uint32_t colour)
{
    for (int y = cy - r1; y <= cy + r1; y++) {
        if (y < 0 || y >= s->h)
            continue;
        for (int x = cx - r1; x <= cx + r1; x++) {
            if (x < 0 || x >= s->w)
                continue;
            int n = 0;
            for (int j = 0; j < 4; j++)
                for (int i = 0; i < 4; i++) {
                    int dx = (x - cx) * 8 + i * 2 - 3, dy = (y - cy) * 8 + j * 2 - 3, d = dx * dx + dy * dy;
                    n += d <= r1 * r1 * 64 && d >= r0 * r0 * 64 && (!up_only || (dy < 0 && dx <= -dy && dx >= dy));
                }
            if (n) {
                uint32_t *px = &s->px[y * s->stride + x];
                *px = gfx_mix(colour, *px, (uint32_t)(n * 255 / 16));
            }
        }
    }
}

void ui_icon_draw(struct gfx_surface *s, enum ui_icon icon, int x, int y)
{
    static const uint32_t colours[] = { 0, 0x3584e4, 0xe5a50a, 0x9141ac, 0x3a944a, 0xed5b00, 0x5e5c64,
                                        0x2190a4 };
    const uint32_t white = 0xffffff;
    if (icon == UI_ICON_NONE)
        return;
    uint32_t back = colours[icon];
    int cx = x + UI_ICON_SIZE / 2, cy = y + UI_ICON_SIZE / 2;
    gfx_fill_round_rect(s, x, y, UI_ICON_SIZE, UI_ICON_SIZE, 16, back);
    switch (icon) {
    case UI_ICON_WIFI:
        ring(s, cx, cy + 12, 22, 26, 1, white);
        ring(s, cx, cy + 12, 12, 16, 1, white);
        ring(s, cx, cy + 10, 0, 4, 0, white);
        break;
    case UI_ICON_DISPLAY: {             /* a sun */
        static const int ray[8][2] = { { 10, 0 }, { 7, 7 }, { 0, 10 }, { -7, 7 },
                                       { -10, 0 }, { -7, -7 }, { 0, -10 }, { 7, -7 } };
        ring(s, cx, cy, 0, 9, 0, white);
        for (int i = 0; i < 8; i++)
            gfx_thick_line(s, cx + ray[i][0] * 15 / 10, cy + ray[i][1] * 15 / 10, cx + ray[i][0] * 19 / 10,
                           cy + ray[i][1] * 19 / 10, 4, white);
        break;
    }
    case UI_ICON_LOCK:
        ring(s, cx, cy - 6, 7, 11, 0, white);               /* the shackle: its lower half is covered */
        gfx_fill_rect(s, cx - 12, cy - 6, 25, 13, back);
        gfx_thick_line(s, cx - 9, cy - 6, cx - 9, cy, 4, white);
        gfx_thick_line(s, cx + 9, cy - 6, cx + 9, cy, 4, white);
        gfx_fill_round_rect(s, cx - 15, cy - 1, 30, 20, 5, white);
        break;
    case UI_ICON_BATTERY:
        gfx_fill_round_rect(s, cx - 11, cy - 15, 22, 33, 5, white);
        gfx_fill_round_rect(s, cx - 5, cy - 20, 10, 7, 2, white);
        break;
    case UI_ICON_CLOCK:
        ring(s, cx, cy, 15, 19, 0, white);
        gfx_thick_line(s, cx, cy - 9, cx, cy, 4, white);
        gfx_thick_line(s, cx, cy, cx + 8, cy + 4, 4, white);
        break;
    case UI_ICON_PHONE:
        gfx_fill_round_rect(s, cx - 12, cy - 19, 24, 38, 6, white);
        gfx_fill_round_rect(s, cx - 8, cy - 13, 16, 24, 2, back);
        break;
    case UI_ICON_PICTURE:               /* a frame with a sun and a hill */
        gfx_fill_round_rect(s, cx - 19, cy - 15, 38, 30, 5, white);
        ring(s, cx - 8, cy - 5, 0, 4, 0, back);
        gfx_thick_line(s, cx - 13, cy + 9, cx + 1, cy - 1, 4, back);
        gfx_thick_line(s, cx + 1, cy - 1, cx + 13, cy + 9, 4, back);
        break;
    case UI_ICON_NONE:
        break;
    }
}
