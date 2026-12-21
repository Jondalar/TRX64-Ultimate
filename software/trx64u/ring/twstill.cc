// The picture under the base's Timewarp page (U18 T-3; MultiCore T256 D11, Alex's answer A of 2026-11-24): the ring library owns it, and since SDK 0.7.0
// (base 4.5, MultiCore T335) the whole pixel layer with it, as trx64g's Timewarp owns its layer (trx64g trx_video.cc trx_video_tw_begin, _tw_bar
// :791-822). While the page shows, the library holds the picture (api->screen->take; the base draws nothing on the layer then, ui.cc suspends LVGL),
// paints the frame the machine drew last (api->screen->grab) and Timewarp's bar over it (twbar.cc) into the one of its two buffers that is not shown,
// and has the base flip the layer to it at the next frame start (show, wait_flip): the picture is never half drawn, and nothing of the base's menu is
// drawn over it. After each scrub step it paints the other buffer (ringops.cc calls tw_still_scrubbed). When the page goes the picture goes back
// (give_back) and the buffers are freed. U47 part 3, issue #58.
// The place (twgeom.h, from tools/hdmi_modes.py): the window vic_scaler.v shows the live picture in, for the HDMI row and the scale mode_req.v reads
// back (TOML A block trx_mode: row, scale), laid out as trx64g's trx_hdmi_plan; a bitstream without mode_req (magic not 0x48: ue2emu) takes 1080p Fit
// in the still's family, as trx64g's read_mode. The base's own picture rectangle (SvcScreenInfo pic_*) is its model, not our scaler's.
// The menu key while the library holds the picture belongs to the base: it takes the picture back and calls `lost` (T335 D6, run.cc). trx64g's menu
// button leaves Timewarp in one press, so `lost` asks for the person's close (api->overlay->menu_hide). The base calls `lost` also when the menu closes
// for another reason (screensvc.cc take_back from close_menu): then the menu is closed when the main loop takes the request, and a hide while the menu
// is closed does nothing (svc_overlay.h, overlay.cc ovl_menu_request). give_back() and the end of the library call no `lost` (take_back(false)).
// One owner (U47, issue #58): the base charges api->mem and api->screen to the image that holds the caller's return address, else to the account the
// calling task runs on (libload.cc, libsvc.cc owner_at); a linked library has no image, so a call goes on the task's account: the trx64u library's
// inside its hook (hookhost.cc), the ring library's inside its own operations (ops.cc brackets every handler with its library's slot). The export's
// page() therefore takes nothing itself: it stages the palette and calls the operation ring.still, which takes and gives back the picture, as tw.step
// paints it, on the ring library's account; so the buffers count against ring's heap peak, and the screen calls name one owner.
// Tasks: api->ops->call runs the handler on the calling task, so ring.still from page() runs on the base's main loop, the UI task (take() hands the
// layer over inline there); a scrub step runs where its operation runs, the executor, for the menu's keys and for REST alike, so a REST call can meet a
// page that comes or goes: one mutex orders the two. `lost` runs on the main loop and takes no lock (it must not block, svc_screen.h).
#include "ringsys.h"
#include "ring_still.h"
#include "ringops.h"
#include "trx_ring.h"
#include "twbar.h"
#include "twgeom.h"

static SvcMutex *g_mu;                          // made by ring.init (tw_still_init) or the first ring.still, on the library's account, until its end
static void *g_raw[2];                          // the two allocations, 15 bytes more than a buffer (the base needs 16-byte aligned pixels)
static uint32_t g_cap;                          // the bytes each buffer can hold (0: none allocated)
static SvcSurface g_buf[2];                     // the buffers, aligned, of the plan's wb x h
static int g_back;                              // the buffer drawn next; the other one is shown (or was, before the first show)
static bool g_held;                             // take() answered SCR_OK at the page's coming; cleared when it goes
static volatile bool g_lost;                    // the base took the picture back (lost): nothing is shown any more until the page comes again
static TwGeom g_geo;                            // the plan of the page's mode
static int g_row, g_scale;                      // its row and scale
static bool g_hw;                               // read from mode_req.v (true) or the fallback 1080p Fit
static uint16_t g_pal[16];                      // the bar's colours (RGB565): the person's palette as the page came, as the firmware's tw_begin took it
static uint16_t g_pal_in[16];                   // the palette page() staged for the next ring.still with 1 (g_pal_new), under g_mu
static bool g_pal_new;

// The screen group (base 4.5) with every call up to error(), else null.
static const SvcScreen *screen(void)
{
    const SvcScreen *sc = LIB_API_COVERS(g_ring_api, screen) ? g_ring_api->screen : 0;
    return SVC_HAS(SvcScreen, sc, error) ? sc : 0;
}

// The row and scale the picture runs in (trx64g read_mode): mode_req.v's read-back, else 1080p Fit of the still's family; a pair twgeom.h does not have
// (it cannot come from mode_req.v) is 1080p Fit too (trx64g set_geometry).
static void read_mode(int *row, int *scale, bool *hw)
{
    const bool hz60 = (HW_RD(trx_pixel_still_status) & DRV_trx_pixel_still_status_hz60_MASK) != 0;
    *hw = (HW_RD(trx_mode_magic) & 0xFF) == 0x48;
    *row = *hw ? int(HW_RD(trx_mode_row) & 15) : (hz60 ? 8 : 2);
    *scale = *hw ? int(HW_RD(trx_mode_scale) & 3) : 1;
    if (*row >= TW_GEOM_ROWS || *scale >= TW_GEOM_SCALES || !tw_geom[*row][*scale].s) {
        *row = hz60 ? 8 : 2;
        *scale = 1;
    }
}

static void free_buffers(void)
{
    for (int i = 0; i < 2; i++) {
        r_free(g_raw[i]);
        g_raw[i] = 0;
        g_buf[i].px = 0;
    }
    g_cap = 0;
}

// The two buffers of the plan g (wb x h each, black), allocated for that plan; with g_mu held. false without memory (nothing kept then).
static bool make_buffers(const TwGeom &g, char *msg, int msglen)
{
    const uint32_t bytes = uint32_t(g.wb) * g.h * 2u;
    if (bytes > g_cap) {
        free_buffers();
        for (int i = 0; i < 2; i++) {
            g_raw[i] = r_malloc(bytes + 15u);
            if (!g_raw[i]) {
                free_buffers();
                r_snprintf(msg, msglen, "no memory for its two buffers of %u bytes; the page keeps the base's picture", (unsigned)bytes);
                return false;
            }
        }
        g_cap = bytes;
    }
    for (int i = 0; i < 2; i++) {
        g_buf[i].px = (uint16_t *)((uintptr_t(g_raw[i]) + 15u) & ~uintptr_t(15));
        g_buf[i].bytes = bytes;
        g_buf[i].w = g.wb;
        g_buf[i].h = g.h;
        memset(g_buf[i].px, 0, bytes);
    }
    return true;
}

// The paint into buffer b, with g_mu held: the frame the machine drew last fitted to gw x gh (the base's grab), columns gw .. w - 1 a copy of column
// gw - 1 (twgeom.h), the bar over it. The columns w .. wb - 1 stay black (make_buffers); no frame (SCR_E_NOFRAME): the picture black. Returns grab()'s
// answer; ms[0] the time of grab(), ms[1] the rest.
static int paint(const SvcScreen *sc, SvcSurface *b, uint16_t ms[2])
{
    const uint16_t t0 = r_ms_timer();
    const int rc = sc->grab(b, 0, 0, g_geo.gw, g_geo.gh);
    const uint16_t t1 = r_ms_timer();
    if (rc != SCR_OK) {
        memset(b->px, 0, b->bytes);
    } else if (g_geo.gw < g_geo.w) {
        for (int y = 0; y < g_geo.h; y++) {
            uint16_t *row = b->px + y * b->w;
            for (int x = g_geo.gw; x < g_geo.w; x++) {
                row[x] = row[g_geo.gw - 1];
            }
        }
    }
    char pos[24], info[64];
    TwBar bar;
    ringops_bar(&bar, pos, sizeof(pos), info, sizeof(info));
    tw_bar_paint(b->px, b->w, b->h, g_geo.w, g_geo.h, g_pal, &bar);
    ms[0] = uint16_t(t1 - t0);
    ms[1] = uint16_t(r_ms_timer() - t1);
    return rc;
}

// Buffer b onto the layer at the plan's place, S x S per pixel, from the next frame start; waits for the flip (100 ms at most, then the next show
// replaces it: the buffer drawn next is the one not named last). With g_mu held. Returns show()'s or wait_flip()'s answer.
static int flip(const SvcScreen *sc, SvcSurface *b)
{
    int rc = sc->show(b, g_geo.x, g_geo.y, g_geo.s * b->w, g_geo.s * b->h);
    if (rc == SCR_OK) {
        g_back ^= 1;
        rc = sc->wait_flip(100);
    }
    return rc;
}

// The base took the picture back: the menu key (T335 D6), or the menu closes for another reason. Runs on the base's main loop and must not block or call
// the screen group (svc_screen.h): it marks the picture lost and asks for the person's close, which trx64g's menu button is on its Timewarp bar (the head
// of this file). The buffers stay until the page goes (ring.still 0): the base switched the layer off, it reads them no more after the next frame start.
static void lost(void *)
{
    g_lost = true;
    const SvcOverlay *o = LIB_API_COVERS(g_ring_api, overlay) ? g_ring_api->overlay : 0;
    if (SVC_HAS(SvcOverlay, o, menu_hide)) {
        o->menu_hide();
    }
}

// The picture back to the base, then the buffers, with g_mu held. A picture the base took back already answers SCR_E_NOTHELD. The base switches the layer
// off with the give-back (screensvc.cc take_back), from the next frame start (pix_layer.v): two frames of the layer pass (trx_pixel.status frames, 100 ms
// at most) before the buffers are freed.
static void close_page(const SvcScreen *sc)
{
    if (g_held) {
        const int rc = sc->give_back();
        if (rc != SCR_OK && rc != SCR_E_NOTHELD) {
            r_log("[RING] Timewarp still: give_back: %s", sc->error(rc));
        }
        g_held = false;
    }
    if (g_cap) {
        const uint32_t f0 = (HW_RD(trx_pixel_status) & DRV_trx_pixel_status_frames_MASK) >> DRV_trx_pixel_status_frames_SHIFT;
        const uint16_t t0 = r_ms_timer();
        while (((((HW_RD(trx_pixel_status) & DRV_trx_pixel_status_frames_MASK) >> DRV_trx_pixel_status_frames_SHIFT) - f0) & 0xFFFF) < 2 &&
               uint16_t(r_ms_timer() - t0) < 100) {
            g_ring_api->sys->sleep_ms(5);
        }
        free_buffers();
    }
    g_lost = false;
}

// The page came: the plan of the mode in use, its two buffers, the picture taken (a take the UI task could not hand over, SCR_E_LAYER, is tried three
// times), the first paint shown. A page that comes while it is shown (menu_video says each change once, so it should not) is painted again. With g_mu
// held. Without memory or the picture the page keeps the base's picture: the answer is OPE_FAILED with the reason in msg, and the same line goes to the log.
// The first buffer is painted before take(): grab() needs no hold (libsvc.cc scr_grab -> overlay.cc paint_picture), and from take() to the first
// show() the pixel layer is off (take -> layer_app -> overlay.cc layer_to_ui -> video.cc Video::hide writes PX_CTRL off), so only the core's own
// picture of the standing machine shows; painted first, that lasts one show() and not the grab and the bar as well.
static int open_page(const SvcScreen *sc, char *msg, int msglen)
{
    uint16_t ms[2];
    const uint16_t t0 = r_ms_timer();
    int grc;
    if (!g_held) {
        read_mode(&g_row, &g_scale, &g_hw);
        g_geo = tw_geom[g_row][g_scale];
        if (!make_buffers(g_geo, msg, msglen)) {
            r_log("[RING] Timewarp still: %s", msg);
            return OPE_FAILED;
        }
        g_back = 0;
        grc = paint(sc, &g_buf[g_back], ms);
        int rc = SCR_E_LAYER;
        for (int i = 0; i < 3 && rc == SCR_E_LAYER; i++) {
            rc = sc->take(lost, 0);
        }
        if (rc != SCR_OK) {
            r_snprintf(msg, msglen, "take: %s; the page keeps the base's picture", sc->error(rc));
            r_log("[RING] Timewarp still: %s", msg);
            free_buffers();
            return OPE_FAILED;
        }
        g_held = true;
        g_lost = false;
    } else {
        grc = paint(sc, &g_buf[g_back], ms);
    }
    const int frc = flip(sc, &g_buf[g_back]);
    if (frc != SCR_OK && frc != SCR_E_FLIP) {
        r_snprintf(msg, msglen, "show: %s", sc->error(frc));
        r_log("[RING] Timewarp still: %s", msg);
        close_page(sc);
        return OPE_FAILED;
    }
    r_log("[RING] Timewarp still shown (frame: %s), row %d scale %d (%s): %u x %u at %u, %u, factor %u, grab %u ms, the bar %u ms, %u ms in all%s",
          sc->error(grc), g_row, g_scale, g_hw ? "mode_req" : "no mode_req: 1080p Fit", (unsigned)(g_geo.s * g_geo.wb), (unsigned)(g_geo.s * g_geo.h),
          (unsigned)g_geo.x, (unsigned)g_geo.y, (unsigned)g_geo.s, (unsigned)ms[0], (unsigned)ms[1], (unsigned)uint16_t(r_ms_timer() - t0),
          frc == SCR_E_FLIP ? "; the flip did not come in 100 ms" : "");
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
// palette page() staged is taken first; a call that staged none (REST) keeps the one before (black before the first page). The timeline reaches the
// frozen frame already: the core hook freeze_start polls the ring at every freeze (lib_trx64u.cc), and nothing is logged while the machine stands.
int tw_still_op(CoreCtx *, const OpArgs &a, OpOut &out)
{
    const SvcScreen *sc = screen();
    const SvcSync *s = g_ring_api->sync;
    if (!sc || !s) {
        r_snprintf(out.msg, out.msglen, "%s", sc ? "the base has no sync group" : "the base has no screen group (SDK 0.7.0, base 4.5)");
        r_log("[RING] Timewarp still: %s", out.msg);
        return OPE_UNSUPPORTED;
    }
    tw_still_init();
    if (!g_mu) {
        r_snprintf(out.msg, out.msglen, "no memory for its mutex");
        r_log("[RING] Timewarp still: %s", out.msg);
        return OPE_FAILED;
    }
    s->mutex_lock(g_mu, SYNC_FOREVER);
    int rc = OPE_OK;
    if (a.i(0)) {
        if (g_pal_new) {
            memcpy(g_pal, g_pal_in, sizeof(g_pal));
            g_pal_new = false;
        }
        rc = open_page(sc, out.msg, out.msglen);
    } else {
        close_page(sc);
    }
    s->mutex_unlock(g_mu);
    return rc;
}

// The export's member (ring_still.h): the page came (behind 1) or went (0). It runs on the trx64u library's account (its hook), so it only stages the
// palette and hands the page to ring.still. g_mu is made by ring.init, which the core's start hook (lib_trx64u.cc hook_start) runs before the main loop
// that opens the menu; without it (no start hook: a bitstream that is not the core's) no ring.still has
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
    const SvcScreen *sc = screen();
    if (!m || !s || !sc) {
        return;                                 // neither ring.init nor ring.still has run: no page
    }
    s->mutex_lock(m, SYNC_FOREVER);
    if (g_held && !g_lost && g_cap) {
        uint16_t ms[2];
        const uint16_t t0 = r_ms_timer();
        const int grc = paint(sc, &g_buf[g_back], ms);
        const int frc = flip(sc, &g_buf[g_back]);
        if (frc == SCR_OK || frc == SCR_E_FLIP) {
            r_log("[RING] Timewarp still painted again (frame: %s), grab %u ms, the bar %u ms, %u ms in all%s", sc->error(grc), (unsigned)ms[0],
                  (unsigned)ms[1], (unsigned)uint16_t(r_ms_timer() - t0), frc == SCR_E_FLIP ? "; the flip did not come in 100 ms" : "");
        } else if (frc != SCR_E_NOTHELD) {
            r_log("[RING] Timewarp still: show: %s", sc->error(frc));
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
