/* SPDX-License-Identifier: GPL-3.0-or-later
   Credit: ChaoticSPARTAN1.
   Split screen, the native route (Coop/plans/split-architecture/03-plan-final.md sections 4.2, 12): what the HOST
   knows about the boot-time lift sites. The module cannot see whether a lift site was built in or ran, and it cannot
   find an object's record count in memory. So each site counts itself in the host, and the module shows slot 1 only
   when the counters say every site ran (coop_local_native.h TakeProbe).

   This is the module's copy of the host header. The host side (hos_coop_split_facts in host/coop_bridge.c and the
   lift sites of the scene-slot patch v2) exists only in the split-architecture stream's private game build; with any
   other game program the export is missing and the probe answers "no_facts" (alternate frames, as today).
   Plain C. */
#ifndef HOS_COOP_SPLIT_FACTS_H
#define HOS_COOP_SPLIT_FACTS_H
#include <stdint.h>

enum {
    HOS_COOP_SPLIT_SITE_ENTRY = 0,    /* 0038 v2: the count raised at f_80c7bd00's entry (main+0xc5bd30) */
    HOS_COOP_SPLIT_SITE_POOL = 1,     /* 0038 v2 `pool` variant: only the view pool's size (main+0xc5cc84) */
    HOS_COOP_SPLIT_SITE_SLOTS = 2,    /* 0038 v1's site (main+0xc5d12c), used with `pool` */
    HOS_COOP_SPLIT_SITE_RECORDS = 3,  /* 0039: an object's per-view record count */
    HOS_COOP_SPLIT_SITES = 4
};

typedef struct HosCoopSplitFacts {
    uint32_t size;                              /* sizeof(HosCoopSplitFacts), set by the caller */
    uint32_t views;                             /* hos_coop_split_views(): 0 (flag unset) or 2..4 */
    uint32_t site_mode;                         /* 0 entry, 1 pool (HOS_COOP_SPLIT_SITE) */
    uint32_t runs[HOS_COOP_SPLIT_SITES];        /* times each site ran and raised a count */
    uint32_t seen[HOS_COOP_SPLIT_SITES];        /* times each site ran at all (raised or not) */
    uint32_t raised_renderers;                  /* scene renderers whose count was raised from 1 */
    uint32_t call_mark[4];                      /* which f_80c7aa20 call site (1: main+0xe35b68, 2: main+0xe35ce4,
                                                   0: unknown) each of the first four raises came through */
    uint64_t renderer[4];                       /* the renderer object (guest address) of each of those raises */
} HosCoopSplitFacts;

/* Host export (resolved by the module with dlsym, as its other host calls). Fills *out; returns 1. Any thread. */
int hos_coop_split_facts(HosCoopSplitFacts *out);

/* Called by the lift sites (nx2/coop_local_slots.py; nx2/coop_local_object_views.py = patch 0039, site 3). One
   thread at boot; atomics all the same. `renderer` 0 when the site has none in reach. Logs one line per raise through hos_log. */
void hos_coop_split_note(int site, int raised, uint64_t renderer);
/* Called just before each of f_80c7aa20's two call sites: which one is running (1, 2), and with 0 at the
   instruction after each call. Returns at once when the flag is unset (the flag-unset program makes no store). */
void hos_coop_split_call_mark(int mark);
/* HOS_COOP_SPLIT_CALL=both|1|2 (default both): whether a raise is allowed under the current mark. */
int hos_coop_split_call_allowed(void);
/* HOS_COOP_SPLIT_SITE=entry|pool (default entry): 1 when the pool site set is chosen. Read once at boot. */
int hos_coop_split_mode_pool(void);

#endif
