// The picture under the base's Timewarp page (U18 T-3; MultiCore T256 D11, Alex's answer A of 2026-11-24): the ring library owns it. While the page shows,
// the library holds a surface of the still element's size, paints into it the frame the machine drew last (api->overlay->frame, SDK 0.4.3) and Timewarp's
// bar over it (twbar.cc), and shows it as the overlay's still; after each scrub step it paints both again and asks for the redraw (ringops.cc calls
// tw_still_scrubbed); when the page goes the element goes, and the surface is freed. The base takes its own still again from the frame drawn last
// where the machine stands on (api.md 4.17.10.3: the menu stays open, or it closes into Pause); while the library's still shows, the base holds none of
// its own (SDK 0.4.5, MultiCore T256 D14). The page's coming and going is the trx64u library's core hook menu_video, through the export "ringstill" (ring_still.h).
// One owner (U47, issue #58): the base charges api->mem and api->overlay to the image that holds the caller's return address, else to the account the
// calling task runs on (MultiCore 2fa7d7f0 libload.cc:156-165, libsvc.cc:452-466); a linked library has no image (libload.cc:1518-1523), so a call
// goes on the task's account: the trx64u library's inside its hook (hookhost.cc:130-137, hooklib.cc:14-22), the ring library's inside its own
// operations (ops.cc:419-423 brackets every handler with its library's slot, libload.cc:137-142). The export's page() therefore takes nothing itself:
// it stages the palette and calls the operation ring.still, which opens and closes the page, as tw.step paints it, on the ring library's account; so the
// surface counts against ring's heap peak, and show(), update() and remove() name one owner (overlay.cc:601, 627, 642 refuse another).
// Tasks: api->ops->call runs the handler on the calling task, without the executor and without a lock of the registry (libload.cc:296-308,
// ops.cc:407-456), so ring.still from page() runs on the task that draws the menu, without the core lock (a call of remove() from there does not wait
// for that task: overlay.cc:482-499); a scrub step runs where its operation runs, the executor with the core lock, for the menu's keys and for REST
// alike, so a REST call can meet a page that comes or goes: one mutex orders the two. frame() may wait for the base's grab lock inside it; nothing here
// holds that lock or waits for anything under it.
#include "ringsys.h"
#include "ring_still.h"
#include "ringops.h"
#include "trx_ring.h"
#include "twbar.h"

// The still element is the base's (its UI TOML's row "still": 960 x 540 at the top left, base_ui.toml); base/menu.toml has no [[element]] that replaces
// it. An element keeps its size on every canvas and is cut at the canvas (overlay.cc ovl_place_on), so the part of the surface a mode shows is its top
// left, the canvas cut to 960 x 540: 640 x 480 at 480p, 720 x 540 of 576p's 720 x 576, 800 x 540 of 800 x 600, all of it above (api.md 4.17.16, 6.16.4).
// The bar lies at the bottom of that part. A base without canvas() (before SDK 0.4.5) has the canvas of 960 x 540.
#define STILL_W 960
#define STILL_H 540
#define STILL_BYTES (STILL_W * STILL_H * 2)     // 1,036,800 bytes while the page shows, taken in ring.still: against ring's heap_peak (app/toml_b.toml)

static SvcMutex *g_mu;                          // made by ring.init (tw_still_init) or the first ring.still, on the library's account, until its end
static SvcSurface g_sf;                         // the surface while the page shows; px null otherwise
static int g_el;                                // the handle show() gave; 0: not shown
static int g_vw, g_vh;                          // the part of the surface the canvas showed at the last paint; 0 before the first paint of a surface
static uint16_t g_pal[16];                      // the bar's colours (RGB565): the person's palette as the page came, as the firmware's tw_begin took it
static uint16_t g_pal_in[16];                   // the palette page() staged for the next ring.still with 1 (g_pal_new), under g_mu
static bool g_pal_new;

// The overlay group with frame() (SDK 0.4.3, a member after `error`), else null.
static const SvcOverlay *overlay(void)
{
    const SvcOverlay *o = LIB_API_COVERS(g_ring_api, overlay) ? g_ring_api->overlay : 0;
    return SVC_HAS(SvcOverlay, o, frame) ? o : 0;
}

// The part of the surface the canvas shows now (the comment above STILL_W): asked at every paint, as the canvas follows a change of the video mode.
static void shown_part(const SvcOverlay *o, int *w, int *h)
{
    int cw = STILL_W, ch = STILL_H;
    if (!SVC_HAS(SvcOverlay, o, canvas) || o->canvas(&cw, &ch) != 0) {
        cw = STILL_W;
        ch = STILL_H;
    }
    *w = cw < STILL_W ? cw : STILL_W;
    *h = ch < STILL_H ? ch : STILL_H;
}

// The paint, with g_mu held: the bar's rectangle black, the frame the machine drew last over the surface, the bar over the frame. frame() leaves what the
// picture does not cover as it was (api.md 4.17.14.2): under the bar that is black then, not the bar of the paint before, which would be mixed again. A
// canvas that changed since the last paint (a mode change while the page shows) clears the whole surface first, so no bar of the old place stays.
// Returns frame()'s answer; ms[0] the time of frame(), ms[1] the rest (the clears and the bar).
static int paint(const SvcOverlay *o, uint16_t ms[2])
{
    const uint16_t t0 = r_ms_timer();
    int vw, vh;
    shown_part(o, &vw, &vh);
    if (g_vw && (vw != g_vw || vh != g_vh)) {
        memset(g_sf.px, 0, STILL_BYTES);
    }
    g_vw = vw;
    g_vh = vh;
    const TwRect r = tw_bar_rect(vw, vh);
    for (int y = r.y; y < r.y + r.h; y++) {
        memset(g_sf.px + y * STILL_W + r.x, 0, size_t(r.w) * 2);
    }
    const uint16_t t1 = r_ms_timer();
    const int rc = o->frame("still", &g_sf);
    const uint16_t t2 = r_ms_timer();
    char pos[24], info[64];
    TwBar b;
    ringops_bar(&b, pos, sizeof(pos), info, sizeof(info));
    tw_bar_paint(g_sf.px, STILL_W, STILL_H, vw, vh, g_pal, &b);
    ms[0] = uint16_t(t2 - t1);
    ms[1] = uint16_t(r_ms_timer() - t2 + t1 - t0);
    return rc;
}

// The element goes (the surface is the library's again when remove() returns), then the surface. With g_mu held.
static void close_page(const SvcOverlay *o)
{
    if (g_el > 0) {
        const int rc = o->remove(g_el);
        if (rc) {
            r_log("[RING] Timewarp still: remove: %s", o->error(rc));
        }
        g_el = 0;
    }
    if (g_sf.px) {
        r_free(g_sf.px);
        g_sf.px = NULL;
    }
    g_vw = g_vh = 0;
}

// The surface (cleared once: black where the picture does not reach), the paint, the element. A page that comes while one is shown (menu_video says each
// change once, so it should not) is painted again. With g_mu held. Without memory, or when the base refuses the element, the page keeps the base's still:
// the answer is OPE_FAILED with the reason in msg, and the same line goes to the log.
static int open_page(const SvcOverlay *o, char *msg, int msglen)
{
    if (!g_sf.px) {
        uint16_t *px = (uint16_t *)r_malloc(STILL_BYTES);
        if (!px) {
            r_snprintf(msg, msglen, "no memory for its %u bytes; the page keeps the base's still", (unsigned)STILL_BYTES);
            r_log("[RING] Timewarp still: %s", msg);
            return OPE_FAILED;
        }
        memset(px, 0, STILL_BYTES);
        g_sf.px = px;
        g_sf.bytes = STILL_BYTES;
        g_sf.w = STILL_W;
        g_sf.h = STILL_H;
    }
    uint16_t ms[2];
    const int rc = paint(o, ms);
    if (g_el > 0) {
        const int urc = o->update(g_el);
        if (urc) {
            r_snprintf(msg, msglen, "update: %s", o->error(urc));
            r_log("[RING] Timewarp still: %s", msg);
            return OPE_FAILED;
        }
    } else {
        const int el = o->show("still", &g_sf);
        if (el <= 0) {
            r_snprintf(msg, msglen, "show: %s; the page keeps the base's still", o->error(el));
            r_log("[RING] Timewarp still: %s", msg);
            close_page(o);
            return OPE_FAILED;
        }
        g_el = el;
    }
    r_log("[RING] Timewarp still shown (frame: %s), frame() %u ms, the bar %u ms", o->error(rc), (unsigned)ms[0], (unsigned)ms[1]);
    return OPE_OK;
}

void tw_still_init(void)
{
    const SvcSync *s = g_ring_api->sync;
    if (!g_mu && s) {
        g_mu = s->mutex_new();
    }
}

// ring.still (ringops.cc's table; one int `behind`): the page came (1) or went (0), on the ring library's account (the head of this file). With 1 the
// palette page() staged is taken first; a call that staged none (REST) keeps the one before (black before the first page).
int tw_still_op(CoreCtx *, const OpArgs &a, OpOut &out)
{
    const SvcOverlay *o = overlay();
    const SvcSync *s = g_ring_api->sync;
    if (!o || !s) {
        r_snprintf(out.msg, out.msglen, "%s", o ? "the base has no sync group" : "the base has no api->overlay->frame (SDK 0.4.3)");
        r_log("[RING] Timewarp still: %s", out.msg);
        return OPE_UNSUPPORTED;
    }
    tw_still_init();
    if (!g_mu) {
        r_snprintf(out.msg, out.msglen, "no memory for its mutex");
        r_log("[RING] Timewarp still: %s", out.msg);
        return OPE_FAILED;
    }
    if (a.i(0)) {
        // the timeline up to the frozen frame, as the firmware's timewarp_action does before its page (trx_timewarp_ui.cc:333): ring.poll does not run
        // while the menu is open (lib_ring.cc when_frozen false) and ran up to TRX_RING_POLL_MS before the freeze, so without it the page's newest
        // frame and every step from it would be that many frames old.
        trx_ring_poll();
    }
    s->mutex_lock(g_mu, SYNC_FOREVER);
    int rc = OPE_OK;
    if (a.i(0)) {
        if (g_pal_new) {
            memcpy(g_pal, g_pal_in, sizeof(g_pal));
            g_pal_new = false;
        }
        rc = open_page(o, out.msg, out.msglen);
    } else {
        close_page(o);
    }
    s->mutex_unlock(g_mu);
    return rc;
}

// The export's member (ring_still.h): the page came (behind 1) or went (0). It runs on the trx64u library's account (its hook), so it only stages the
// palette and hands the page to ring.still. g_mu is made by ring.init, which the core's start hook (lib_trx64u.cc hook_start) runs before the main loop
// that opens the menu (MultiCore 2fa7d7f0 run.cc:900-909, 1239-1268); without it (no start hook: a bitstream that is not the core's) no ring.still has
// run either, and the palette is staged unguarded. g_mu is not held across the call: it is not recursive (svc_sync.h), and the handler takes it on
// this same task.
static void page(int behind, const uint8_t rgb[16][3])
{
    const SvcSync *s = g_ring_api->sync;
    if (behind && rgb) {
        SvcMutex *m = s ? g_mu : 0;
        if (m) {
            s->mutex_lock(m, SYNC_FOREVER);
        }
        for (int i = 0; i < 16; i++) {
            g_pal_in[i] = uint16_t(((rgb[i][0] & 0xF8) << 8) | ((rgb[i][1] & 0xFC) << 3) | (rgb[i][2] >> 3));
        }
        g_pal_new = true;
        if (m) {
            s->mutex_unlock(m);
        }
    }
    const SvcOps *ops = g_ring_api->ops;
    if (!ops) {
        r_log("[RING] Timewarp still: the base has no ops group; the page keeps the base's still");
        return;
    }
    const OpIn in = in_int("behind", behind ? 1 : 0);
    OpResult r;
    memset(&r, 0, sizeof(r));
    const int rc = ops->call("ring.still", &in, 1, &r);
    if (rc != OPE_OK) {
        r_log("[RING] Timewarp still: ring.still(%d) answered %d: %s", behind ? 1 : 0, rc, r.msg);
    }
}

void tw_still_scrubbed(void)
{
    const SvcSync *s = g_ring_api->sync;
    SvcMutex *m = g_mu;
    if (!m || !s) {
        return;                                 // neither ring.init nor ring.still has run: no page
    }
    s->mutex_lock(m, SYNC_FOREVER);
    const SvcOverlay *o = overlay();
    if (o && g_sf.px && g_el > 0) {
        uint16_t ms[2];
        const int rc = paint(o, ms);
        const int urc = o->update(g_el);
        if (urc) {
            r_log("[RING] Timewarp still: update: %s", o->error(urc));
        } else {
            r_log("[RING] Timewarp still painted again (frame: %s), frame() %u ms, the bar %u ms", o->error(rc), (unsigned)ms[0], (unsigned)ms[1]);
        }
    }
    s->mutex_unlock(m);
}

// The export "ringstill" (lib_ring.cc).
static const RingStill s_still = { sizeof(RingStill), page };

const void *ring_still_table(uint32_t *size)
{
    *size = sizeof(s_still);
    return &s_still;
}
