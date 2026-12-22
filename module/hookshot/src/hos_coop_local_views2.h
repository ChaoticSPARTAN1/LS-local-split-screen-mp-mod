/* SPDX-License-Identifier: GPL-3.0-or-later
   (oot-remake-multiplayer, split screen; plan Coop/plans/fsr4-split/03-plan-final.md sections 5 and 6; the one
   contract Coop/plans/SPLIT-CONTRACT.md, version 4.1, section 2 "Shared header" and section 3.)
   Credit: ChaoticSPARTAN1.
   Equal copies (as hos_coop_local_views.h is kept): <renderer>/host/hos_coop_local_views2.h (the private split
   renderer tree, Coop-v3/renderer/) and the module's hookshot/src/hos_coop_local_views2.h (Coop-v3/work/fsr4split/).
   The layout does not depend on the Longshot base.

   Split screen, view slots: what the module and the renderer tell each other. Plain C, fixed-size structs with their
   SIZE first (set by the caller), then the version, so either side may be older than the other: a callee that sees
   a size smaller than it knows fills only that many bytes, a larger one fills what it knows; another version: the
   export counts as missing (today's behaviour on both sides). All exports are OPTIONAL: with none of them the game
   runs as today (whole picture, or the squeezed POC split).

   This file is THE single shared header of the two plans (fsr4-split and split-architecture). It is fsr4-split's
   file (CONTRACT.md section 1); the split-architecture folder has no copy of it any more, only the list of fields it
   asked for (Coop/plans/split-architecture/stubs/host/hos_coop_local_views2.fields.md = amendment A1), all of which
   are in here: size first, version 2, split_view, twin, vram_used_mb, vram_budget_mb, whole_game.
   Contract version 4 (2026-11-19) adds rss_mb to the report, in two of the three bytes that were reserved: the
   struct's size and the version number (2) are unchanged; nothing was ever built with the older layout.

   Two channels:
   - SLOW (this header): configuration and status, a few frames early or late without harm. Polled by the renderer
     once per present; reported by the renderer at most once per present.
   - FRAME-EXACT (not an export): the view code and the jitter travel inside the camera block's projection, element
     [1][2] (view_slots.h ViewCode, coop_local_viewtag.h), because the game fills uniform buffers frames before the
     renderer replays them. */
#ifndef HOS_COOP_LOCAL_VIEWS2_H
#define HOS_COOP_LOCAL_VIEWS2_H
#include <stdint.h>

#define HOS_COOP_VIEW_STATE_VERSION 2 /* 1: the first draft (version first, no size) */
#define HOS_COOP_VIEWS_MOST 2

/* The screen the module decided (one writer, the calc thread). */
enum {
    HOS_COOP_SCREEN_WHOLE = 0, /* one full-screen view: single player, online co-op, menus, pause, cutscenes, talks */
    HOS_COOP_SCREEN_SPLIT = 1  /* one view per player */
};
/* How a split frame is produced. */
enum {
    HOS_COOP_ROUTE_NONE = 0,
    HOS_COOP_ROUTE_NATIVE = 1, /* both views every frame (split-architecture; not in this plan's version 1) */
    HOS_COOP_ROUTE_ALT = 2,    /* alternate frames, unsqueezed, each build carrying a view code (the slot path) */
    HOS_COOP_ROUTE_POC = 3     /* alternate frames, squeezed and shifted (RX_VK_SPLIT_POC keep): "Smooth" */
};
/* The player's row "Upscaler in split". */
enum {
    HOS_COOP_VIEW_UPSCALER_FSR4 = 0,  /* AMD FSR 4 per view on unsqueezed views */
    HOS_COOP_VIEW_UPSCALER_SMOOTH = 1 /* squeezed views stretched by the renderer (today's picture) */
};
/* What draws a view now (renderer -> module). */
enum {
    HOS_COOP_VIEW_ENGINE_NONE = 0,   /* no picture of that view yet */
    HOS_COOP_VIEW_ENGINE_FSR4 = 1,   /* its FSR 4 context */
    HOS_COOP_VIEW_ENGINE_LINEAR = 2, /* unsqueezed view, linear stretch (a failed frame, or the bring-up switch) */
    HOS_COOP_VIEW_ENGINE_KEEP = 3    /* squeezed view, the POC keep path */
};
/* Why the slot path is not ready (renderer -> module; the module shows the text of it on the row). */
enum {
    HOS_COOP_VIEW_WHY_READY = 0,
    HOS_COOP_VIEW_WHY_OFF = 1,           /* RX_VK_SPLIT_SLOTS=0, or a renderer build without it */
    HOS_COOP_VIEW_WHY_NO_FSR4 = 2,       /* the FSR 4 library is missing, not built in, or failed to start */
    HOS_COOP_VIEW_WHY_WARMING = 3,       /* contexts not made yet: made at the next save load, pause or menu */
    HOS_COOP_VIEW_WHY_STACKED = 4,       /* "Top and bottom" is not supported by the slot path yet */
    HOS_COOP_VIEW_WHY_VRAM = 5,          /* not enough video memory for two more contexts */
    HOS_COOP_VIEW_WHY_OUTPUT = 6,        /* output size or HDR changed: contexts are remade at the next pause */
    HOS_COOP_VIEW_WHY_FAILED = 7,        /* a view's context failed this session (3 frames in a row) */
    HOS_COOP_VIEW_WHY_UNKNOWN_OUTPUT = 8 /* no gameplay upscale seen yet: the output size is not known */
};

typedef struct HosCoopViewRect {
    float x, y, w, h; /* fractions of the picture, x right, y down */
} HosCoopViewRect;

/* Module -> renderer. Filled on any thread from the module's last published plan (seqlock read).
   - size: sizeof(HosCoopViewState), set by the CALLER (the renderer).
   - version: HOS_COOP_VIEW_STATE_VERSION; another version: the renderer behaves as with no export.
   - generation: grows by one each time anything below changes.
   - screen, route, stacked, views, rect[]: the plan of the calc frame most recently stepped. NOT frame-exact.
   - upscaler (fsr4-split): the row's value now (HOS_COOP_VIEW_UPSCALER_*).
   - seated (fsr4-split): 1 while a second local player is seated (also during whole-picture moments). The rule
     "a half view is never shown whole" and the arming of part-sized scenes key on this, not on classified frames.
   - split_view (split-architecture, A1): 1 while the row "View" is Split screen (0: One screen). The frame
     generation gate is `seated && split_view` (CONTRACT.md A2). One screen is deferred by ChaoticSPARTAN1 (2026-11-17), so
     until that row exists the module always writes 1.
   - twin (split-architecture, A1): 1 while the twin-camera test is on (view 1 answers player 1's pose): diag only.
   - may_split: 1 once a split could start in this session: Local co-op is On and a save is loading or loaded, or
     player 2 is joining. With upscaler FSR4 the renderer makes the views' contexts while this is 1 and no split
     frame is being drawn.
   - unsqueezed (fsr4-split): 1 while the module stamps view builds with a view code and leaves them unsqueezed.
     Only ever 1 after a report with ready == 1 for the same output and layout (the handshake).
   - code_q (fsr4-split): the quantum of the view code in clip units (0: this module never writes a code). The
     renderer decodes with exactly this value, and decodes WHENEVER it is > 0, also just after `unsqueezed` fell to
     0: stamped builds are still in the pipeline for a few frames after every switch to squeezed (rereview-2 m8).
     The module therefore publishes it all the time, also while it squeezes.
   - stamped[p] (fsr4-split): the serial of player p's newest stamped build (0: none). */
typedef struct HosCoopViewState {
    uint32_t size;
    uint32_t version;
    uint32_t generation;
    uint8_t screen, route, stacked, views;
    uint8_t upscaler, may_split, seated, unsqueezed;
    uint8_t split_view;
    uint8_t twin;
    uint8_t reserved[2];
    HosCoopViewRect rect[HOS_COOP_VIEWS_MOST];
    float code_q;
    uint32_t stamped[HOS_COOP_VIEWS_MOST];
} HosCoopViewState;

/* Renderer -> module, at most once per present, from the presentation (replay) thread.
   - size: sizeof(HosCoopViewReport), set by the renderer.
   - frame: the renderer's frame number of the report.
   - ready, why (fsr4-split): whether the slot path can take unsqueezed views NOW for out_w x out_h, `stacked`, with
     FSR 4 contexts made for both views. The module may only stamp while ready == 1.
   - acked[p] (fsr4-split): the serial of player p's newest build the renderer routed to its slot this session
     (0: none). It ONLY GROWS: it is a counter of its own, not the slot clock's serial, which a reset clears
     (rereview-2 m4). The module squeezes again at once when stamped[p] - acked[p] exceeds its limit
     (coop_local_viewtag.h AckWatch).
   - engine[p]: HOS_COOP_VIEW_ENGINE_* that drew player p's view last.
   - render_w / render_h / phases per view: what the module's jitter needs (phases 0: no jitter wanted).
   - stale[p]: frames since slot p last got a picture (saturates at 255).
   - unrouted, linear_frames (fsr4-split): counts since the start of view-shaped frames that could not be routed
     (held, never shown whole: a half-shaped camera without a code, or a view-shaped upscale with no camera of its
     frame) and of view frames drawn by the linear stretch after a failure. `unrouted` must stay 0 in steady play;
     holds within 16 presents of a stamped/squeezed switch are NOT in it (the status line prints them as "switch
     holds"). split-architecture's gates call these two "holds" and "fills".
   - views_seen: coded cameras taken in the frame (alternate frames 0 or 1; the native route 2).
   - vram_used_mb, vram_budget_mb (A1): the driver's memory budget numbers (0 0: not known).
   - whole_game (A1): 1 while whole frames use the game's network. Since contract version 4 that is the normal
     case whenever a second player is seated (the WHOLE slot's FSR 4 context is released at the first quiet moment
     after the seat is taken); 0 only with one player or with RX_VK_SPLIT_WHOLE=fsr4.
   - rss_mb (contract version 4): the game's resident memory in MB (0: not known), so the row can say why a
     session went back to Smooth when system memory, not video memory, is the limit (plan 9.2).
   - smooth_views (smooth-flicker, in the last byte that was reserved; size and version unchanged): 1 when this
     renderer also takes the module's stamped views while Smooth is chosen and stretches each (no FSR 4 context, no
     jitter; RX_VK_SPLIT_SMOOTH_ALT not 0). 0 (an older renderer, whose reserved byte is 0, or the switch =0): the
     module must not stamp while Smooth is chosen (Smooth stays the squeezed picture, as before).
   The module only stores it (atomics); it must not block or call into the game here. */
typedef struct HosCoopViewReport {
    uint32_t size;
    uint32_t version;
    uint32_t frame;
    uint8_t ready, why, stacked, views_seen;
    uint16_t out_w, out_h;
    uint32_t acked[HOS_COOP_VIEWS_MOST];
    uint8_t engine[HOS_COOP_VIEWS_MOST];
    uint8_t phases[HOS_COOP_VIEWS_MOST];
    uint8_t stale[HOS_COOP_VIEWS_MOST];
    uint16_t render_w[HOS_COOP_VIEWS_MOST], render_h[HOS_COOP_VIEWS_MOST];
    uint32_t unrouted, linear_frames;
    uint16_t vram_used_mb, vram_budget_mb;
    uint8_t whole_game;
    uint8_t smooth_views;
    uint16_t rss_mb;
} HosCoopViewReport;

/* Optional export `hos_coop_local_view_state`: fills *out (up to out->size bytes), returns 1; 0: no local co-op
   state (treat as WHOLE).
   Must be lock-free or seqlock (it is polled once per present in every game mode, online co-op included). */
typedef int (*hos_coop_local_view_state_fn)(HosCoopViewState *out);
/* Optional export `hos_coop_local_view_report`. */
typedef void (*hos_coop_local_view_report_fn)(const HosCoopViewReport *report);
/* Optional export `hos_coop_local_view_ring` (bring-up cross-check only, RX_VK_SPLIT_RING_CHECK=1): the player
   (0, 1) the module last wrote these exact projection elements for, or -1 when not among its last 64 builds. */
typedef int (*hos_coop_local_view_ring_fn)(float p02, float p12);

#endif
