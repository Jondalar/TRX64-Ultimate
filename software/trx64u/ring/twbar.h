// Timewarp's bar, painted into the picture under the Timewarp page (U18 T-3; MultiCore T256 D3, D11: the bar is the ring library's). The firmware's
// tw_draw_bar (TREX/1541ultimate:software/io/c64/trx_video.cc; trx64g's tw_layout) on the buffer the ring library shows through the base's screen group
// (twstill.cc, U47 part 3): its box, glyph, texts and track, laid out on the still's plan (twgeom.h). twbar.cc calls nothing of the base, so a test on
// the build host compiles it alone. C and C++.
#ifndef RING_TWBAR_H
#define RING_TWBAR_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

// What the bar shows: the state values tw.glyph, tw.pos, tw.info and tw.track of ringops.cc (ringops_bar) and the page's hint.
typedef struct TwBar {
    int glyph;                    // 0 pause, 1 back, 2 forward, 3 oldest, 4 newest; any other value is pause
    const char *pos;              // the position, in the large text
    const char *info;             // after the position, small
    const char *hint;             // small, ending at the bar's right inner edge; null: none
    bool warn;                    // info in colour 10, else 15
    int track_pos, track_len;     // the entry shown and the entries of the timeline; track_len 0: no track
} TwBar;

typedef struct TwRect {
    int x, y, w, h;
} TwRect;

// The bar on a plan of pw x ph pixels, as trx64g's tw_layout: x 16 pw / 800, as wide as the plan less twice that, 48 high (32 on a plan narrower
// than 720), its top 16 ph / 540 above the plan's bottom less its height; on the plan of 800 x 540 (1080p Integer and Fit) x 16, y 476, 768 x 48.
TwRect tw_bar_rect(int pw, int ph);

// Paints the bar into px, a buffer of w x h RGB565 pixels (stride w) whose top left pw x ph pixels hold the plan's picture. Under the bar's rectangle each
// pixel becomes 1/4 itself and 3/4 the bar's colour 0x101018, per channel in RGB565 (the firmware's barmix); over that the glyph (colour 14), the
// position (colour 1; both twice the size on a plan of 720 or wider), info (10 or 15), the hint (15) and the track (12 up to the entry, 11 after it,
// the marker 1), in the colours pal[] (RGB565), at trx64g's places. Nothing outside the buffer is written.
void tw_bar_paint(uint16_t *px, int w, int h, int pw, int ph, const uint16_t pal[16], const TwBar *b);

#ifdef __cplusplus
}
#endif

#endif
