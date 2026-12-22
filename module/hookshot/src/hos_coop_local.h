/* SPDX-License-Identifier: GPL-3.0-or-later
   Local co-op's own pads (oot-remake-multiplayer, docs/local-coop.md; our patch 0024): each local player's Link reads
   its own controller, and player 2's buttons reach the game's menus.

   nx2/coop_local_pad.py puts C after a few of the game's loads of controller 0 (getController inlined as
   `ldr xT, [xM, #0xb0]`, xM the controller manager): the Player's pad read (its buttons and its sticks, x19 the
   Player's input component) and the "UI" reads. The C asks host/coop_bridge.c, which asks the module's optional
   export hos_coop_local_ctl on the game's thread that runs that read: the controller to read instead, or the one it
   was given (0 also means that). The answer must be one of the manager's controllers. A module without the export:
   controller 0 everywhere, the game as shipped. Generic: no further Hookshot build for other choices.
   The same file is in Hookshot's host/ through our patch and in our repository (hookshot/src): keep them equal. Plain C. */
#ifndef HOS_COOP_LOCAL_H
#define HOS_COOP_LOCAL_H
#include <stdint.h>

#define HOS_COOP_LOCAL_VERSION 1

/* Where a read is (the `site` argument) */
#define HOS_COOP_LOCAL_SITE_LINK_BUTTONS 0   /* main+0x574b44: the Player's buttons (x19 its input component) */
#define HOS_COOP_LOCAL_SITE_LINK_STICKS 1    /* main+0x574f20: the Player's sticks (x19 its input component) */
#define HOS_COOP_LOCAL_SITE_MENU 2           /* main+0x3303d18: "UI", the pause and map buttons (component 0) */
#define HOS_COOP_LOCAL_SITE_MENU_MORE1 3     /* main+0x570d78: "UI" (component 0) */
#define HOS_COOP_LOCAL_SITE_MENU_MORE2 4     /* main+0x57273c: "UI" (component 0) */
#define HOS_COOP_LOCAL_SITE_MENU_MORE3 5     /* main+0x287fe30: "UI" (component 0) */

/* The controller the read at `site` takes; `controller` (or 0) to leave it. Called on any of the game's threads. */
typedef uint64_t (*hos_coop_local_ctl_fn)(int site, uint64_t component, uint64_t manager, uint64_t controller);

/* (split screen) The Player's two sticks as its pad read just loaded them (a = +0x120, b = +0x128, x then y), x19 its
   input component: the module's optional export hos_coop_local_turn may change them in place (an extra player's Link
   then walks relative to its own camera). Any game thread. */
typedef void (*hos_coop_local_turn_fn)(uint64_t component, float a[2], float b[2]);

/* (split screen) The HUD canvas's projection rows 0 and 1 (after nx2/oot_wide.py's squeeze), x0 the canvas: the module's
   optional export hos_coop_local_hud_fit may change them in place (the HUD into player 1's view). The game's thread
   that sets the canvas up. */
typedef void (*hos_coop_local_hud_fit_fn)(uint64_t canvas, float r0[4], float r1[4]);

#endif
