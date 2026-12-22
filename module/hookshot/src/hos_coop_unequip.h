/* SPDX-License-Identifier: GPL-3.0-or-later
   Local split's own sword and shield take-off on Hookshot (the module's lichii/hook/coop_unequip.h).
   Credit: ChaoticSPARTAN1. The pause-menu take-off idea and this hook point were first shown in Playable Saria Mod
   1.0 by Kurosu169; no file of that mod is used.

   One wrapped game function more in the one wrap table (patch 0005's wraps; the ids are in the one wrap space of
   hos_coop_world.h). Patch 0117 adds its row in nx2/coop_unequip_wraps.py and this file (Hookshot's
   host/hos_coop_unequip.h is the same file). The module's hos_coop_wrap gets it; Hookshot announces it in
   HOS_COOP_WORLD_HELLO's bits. The row:
     (25, 0xa7acd0, (0xd503237f, 0xd10603ff, 0xa9127bfd, 0xa9136ffc)),  # pacibsp; sub sp, #0x180; stp x29, x30; stp x28, x27
   and it goes in only while main+0x33ba7b8 still holds the pause page's call of it (0x975b0146).
   Phase 0 only reads (never skips, never writes a register): x0 the pouch manager, x1 a cell with the piece's name
   (char*), x30 the return address. Plain C. */
#ifndef HOS_COOP_UNEQUIP_H
#define HOS_COOP_UNEQUIP_H

/* main+0xa7acd0, the pouch's equip by name: the pause menu's Equipment page calls it from main+0x33ba7b8 when A is
   pressed on a sword or a shield. */
#define HOS_COOP_WRAP_EQUIP_BY_NAME 67u

#endif
