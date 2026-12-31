/* easyui_icons.h - the line icons of easyui.h (toolbar buttons, start pages,
 * drawicon()). Included by easyui.h's implementation; not on its own.
 *
 * Each icon is a list of strokes on a 24 x 24 grid: a line (x1, y1, x2, y2)
 * or a circle (EUI_O, centre x, centre y, radius). They are drawn at any
 * size, anti-aliased, two grid units thick with round ends. */

#define EUI_O (-1)
typedef struct { int8_t a, b, c, d; } eui_stroke_t;

#define EUI_ICON(name, ...) static const eui_stroke_t eui_ic_##name[] = { __VA_ARGS__ }
EUI_ICON(new, {5,3,14,3}, {14,3,19,8}, {19,8,19,21}, {19,21,5,21}, {5,21,5,3}, {14,3,14,8}, {14,8,19,8});
EUI_ICON(open, {3,5,9,5}, {9,5,12,8}, {12,8,21,8}, {21,8,21,19}, {21,19,3,19}, {3,19,3,5});
EUI_ICON(save, {4,4,16,4}, {16,4,20,8}, {20,8,20,20}, {20,20,4,20}, {4,20,4,4}, {8,4,8,8}, {8,8,14,8}, {14,8,14,4}, {8,20,8,14}, {8,14,16,14}, {16,14,16,20});
EUI_ICON(undo, {4,9,9,4}, {4,9,9,14}, {4,9,15,9}, {15,9,19,11}, {19,11,20,14}, {20,14,19,18}, {19,18,15,20}, {15,20,11,20});
EUI_ICON(redo, {20,9,15,4}, {20,9,15,14}, {20,9,9,9}, {9,9,5,11}, {5,11,4,14}, {4,14,5,18}, {5,18,9,20}, {9,20,13,20});
EUI_ICON(cut, {EUI_O,6,6,3}, {EUI_O,6,18,3}, {20,4,8,16}, {8,8,20,20});
EUI_ICON(copy, {9,9,20,9}, {20,9,20,20}, {20,20,9,20}, {9,20,9,9}, {5,15,4,15}, {4,15,4,4}, {4,4,15,4}, {15,4,15,5});
EUI_ICON(paste, {9,5,5,5}, {5,5,5,21}, {5,21,19,21}, {19,21,19,5}, {19,5,15,5}, {9,3,15,3}, {15,3,15,7}, {15,7,9,7}, {9,7,9,3});
EUI_ICON(trash, {4,6,20,6}, {9,6,9,3}, {9,3,15,3}, {15,3,15,6}, {6,6,7,21}, {7,21,17,21}, {17,21,18,6}, {10,11,10,17}, {14,11,14,17});
EUI_ICON(search, {EUI_O,11,11,7}, {16,16,21,21});
EUI_ICON(zoomin, {EUI_O,11,11,7}, {16,16,21,21}, {11,8,11,14}, {8,11,14,11});
EUI_ICON(zoomout, {EUI_O,11,11,7}, {16,16,21,21}, {8,11,14,11});
EUI_ICON(fit, {3,8,3,3}, {3,3,8,3}, {16,3,21,3}, {21,3,21,8}, {21,16,21,21}, {21,21,16,21}, {8,21,3,21}, {3,21,3,16});
EUI_ICON(plus, {12,5,12,19}, {5,12,19,12});
EUI_ICON(minus, {5,12,19,12});
EUI_ICON(close, {6,6,18,18}, {18,6,6,18});
EUI_ICON(check, {4,12,9,17}, {9,17,20,6});
EUI_ICON(back, {15,5,8,12}, {8,12,15,19});
EUI_ICON(forward, {9,5,16,12}, {16,12,9,19});
EUI_ICON(down, {5,9,12,16}, {12,16,19,9});
EUI_ICON(refresh, {20,4,20,10}, {20,10,14,10}, {20,10,17,6}, {17,6,12,4}, {12,4,7,6}, {7,6,4,12}, {4,12,7,18}, {7,18,12,20}, {12,20,17,18}, {17,18,19,15});
EUI_ICON(play, {7,4,19,12}, {19,12,7,20}, {7,20,7,4});
EUI_ICON(pause, {8,5,8,19}, {16,5,16,19});
EUI_ICON(stop, {6,6,18,6}, {18,6,18,18}, {18,18,6,18}, {6,18,6,6});
EUI_ICON(previous, {19,5,9,12}, {9,12,19,19}, {19,19,19,5}, {5,5,5,19});
EUI_ICON(next, {5,5,15,12}, {15,12,5,19}, {5,19,5,5}, {19,5,19,19});
EUI_ICON(volume, {11,5,6,9}, {6,9,3,9}, {3,9,3,15}, {3,15,6,15}, {6,15,11,19}, {11,19,11,5}, {15,9,16,12}, {16,12,15,15}, {18,6,20,12}, {20,12,18,18});
EUI_ICON(brush, {4,20,5,15}, {5,15,16,4}, {16,4,20,8}, {20,8,9,19}, {9,19,4,20}, {13,7,17,11});
EUI_ICON(eraser, {4,14,13,5}, {13,5,20,12}, {20,12,12,20}, {12,20,8,20}, {8,20,4,16}, {4,16,4,14}, {9,9,16,16}, {8,20,21,20});
EUI_ICON(fill, {12,3,6,11}, {6,11,5,15}, {5,15,8,20}, {8,20,12,21}, {12,21,16,20}, {16,20,19,15}, {19,15,18,11}, {18,11,12,3});
EUI_ICON(image, {3,4,21,4}, {21,4,21,20}, {21,20,3,20}, {3,20,3,4}, {EUI_O,9,9,2}, {4,19,10,13}, {10,13,13,16}, {13,16,16,13}, {16,13,20,17});
EUI_ICON(film, {3,4,21,4}, {21,4,21,20}, {21,20,3,20}, {3,20,3,4}, {8,4,8,20}, {16,4,16,20}, {3,9,8,9}, {3,15,8,15}, {16,9,21,9}, {16,15,21,15});
EUI_ICON(music, {EUI_O,7,18,3}, {EUI_O,17,16,3}, {10,18,10,6}, {10,6,20,4}, {20,4,20,16});
EUI_ICON(text, {5,3,14,3}, {14,3,19,8}, {19,8,19,21}, {19,21,5,21}, {5,21,5,3}, {9,12,15,12}, {9,16,15,16});
EUI_ICON(code, {8,6,2,12}, {2,12,8,18}, {16,6,22,12}, {22,12,16,18});
EUI_ICON(settings, {4,7,9,7}, {15,7,20,7}, {EUI_O,12,7,3}, {4,17,6,17}, {12,17,20,17}, {EUI_O,9,17,3});
EUI_ICON(info, {EUI_O,12,12,9}, {12,11,12,16}, {12,8,12,8});
EUI_ICON(clock, {EUI_O,12,12,9}, {12,7,12,12}, {12,12,15,14});

EUI_ICON(divide, {5,12,19,12}, {12,6,12,6}, {12,18,12,18});
EUI_ICON(equals, {5,9,19,9}, {5,15,19,15});
EUI_ICON(backspace, {8,5,21,5}, {21,5,21,19}, {21,19,8,19}, {8,19,2,12}, {2,12,8,5}, {11,9,17,15}, {17,9,11,15});
EUI_ICON(replace, {4,8,19,8}, {19,8,15,4}, {19,8,15,12}, {20,16,5,16}, {5,16,9,12}, {5,16,9,20});
EUI_ICON(list, {9,6,20,6}, {9,12,20,12}, {9,18,20,18}, {4,6,5,6}, {4,12,5,12}, {4,18,5,18});

#define EUI_ICON_ROW(name) { eui_ic_##name, (int)(sizeof eui_ic_##name / sizeof eui_ic_##name[0]) }
/* In the order of the EASYUI_ICON_* numbers. */
static const struct { const eui_stroke_t* strokes; int count; } eui_icons[] = {
    { 0, 0 },
    EUI_ICON_ROW(new), EUI_ICON_ROW(open), EUI_ICON_ROW(save), EUI_ICON_ROW(undo), EUI_ICON_ROW(redo),
    EUI_ICON_ROW(cut), EUI_ICON_ROW(copy), EUI_ICON_ROW(paste), EUI_ICON_ROW(trash), EUI_ICON_ROW(search),
    EUI_ICON_ROW(zoomin), EUI_ICON_ROW(zoomout), EUI_ICON_ROW(fit), EUI_ICON_ROW(plus), EUI_ICON_ROW(minus),
    EUI_ICON_ROW(close), EUI_ICON_ROW(check), EUI_ICON_ROW(back), EUI_ICON_ROW(forward), EUI_ICON_ROW(down),
    EUI_ICON_ROW(refresh), EUI_ICON_ROW(play), EUI_ICON_ROW(pause), EUI_ICON_ROW(stop), EUI_ICON_ROW(previous),
    EUI_ICON_ROW(next), EUI_ICON_ROW(volume), EUI_ICON_ROW(brush), EUI_ICON_ROW(eraser), EUI_ICON_ROW(fill),
    EUI_ICON_ROW(image), EUI_ICON_ROW(film), EUI_ICON_ROW(music), EUI_ICON_ROW(text), EUI_ICON_ROW(code),
    EUI_ICON_ROW(settings), EUI_ICON_ROW(info), EUI_ICON_ROW(clock), EUI_ICON_ROW(divide), EUI_ICON_ROW(equals),
    EUI_ICON_ROW(backspace), EUI_ICON_ROW(replace), EUI_ICON_ROW(list),
};
#ifdef __cplusplus
static_assert(
#else
_Static_assert(
#endif
    sizeof eui_icons / sizeof eui_icons[0] == EASYUI_ICON_COUNT, "one entry per EASYUI_ICON_*");

static int32_t eui_isqrt64(int64_t v) {
    int64_t r = 0, bit = (int64_t)1 << 30;
    while (bit > v) bit >>= 2;
    for (; bit; bit >>= 2) {
        if (v >= r + bit) { v -= r + bit; r = (r >> 1) + bit; }
        else r >>= 1;
    }
    return (int32_t)r;
}

/* `icon` in a square of `size` pixels at (x, y). Works in 1/64 grid units:
 * each pixel takes its distance to the nearest stroke. */
static void eui_drawicon(int icon, int x, int y, int size, uint32_t color) {
    if (icon <= 0 || icon >= EASYUI_ICON_COUNT || size < 4 || size > 512) return;
    const eui_stroke_t* strokes = eui_icons[icon].strokes;
    const int count = eui_icons[icon].count;
    const int32_t pixel = 24 * 64 / size;              /* one pixel, in 1/64 units */
    int32_t half = 62;                                 /* half the stroke's width */
    if (size > 40) half = 48;                          /* big icons: finer lines */
    if (half * 10 < pixel * 7) half = pixel * 7 / 10;
    for (int32_t py = 0; py < size; py++) {
        const int32_t gy = (2 * py + 1) * 12 * 64 / size;
        for (int32_t px = 0; px < size; px++) {
            const int32_t gx = (2 * px + 1) * 12 * 64 / size;
            int32_t best = 1 << 20;
            for (int i = 0; i < count; i++) {
                const eui_stroke_t s = strokes[i];
                int32_t d;
                if (s.a == EUI_O) {
                    const int64_t dx = gx - s.b * 64, dy = gy - s.c * 64;
                    d = eui_isqrt64(dx * dx + dy * dy) - s.d * 64;
                    if (d < 0) d = -d;
                } else {
                    const int64_t ax = gx - s.a * 64, ay = gy - s.b * 64;
                    const int64_t bx = (s.c - s.a) * 64, by = (s.d - s.b) * 64;
                    const int64_t len2 = bx * bx + by * by;
                    int64_t t = ax * bx + ay * by;
                    if (t < 0) t = 0;
                    if (t > len2) t = len2;
                    const int64_t ex = len2 ? ax - bx * t / len2 : ax, ey = len2 ? ay - by * t / len2 : ay;
                    d = eui_isqrt64(ex * ex + ey * ey);
                }
                if (d < best) best = d;
            }
            const int32_t cover = (half - best) * 255 / pixel + 128;
            if (cover > 0) eui_aa_pixel(x + px, y + py, color, cover > 255 ? 255u : (uint32_t)cover);
        }
    }
}
