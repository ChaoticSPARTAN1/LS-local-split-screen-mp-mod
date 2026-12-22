// SPDX-License-Identifier: GPL-3.0-or-later
// The stall watch (rc2-freeze, 2026-11-21): when the game freezes (its presents stop for 10 s, or the runtime keeps
// running threads without a virtual core: coop_stall_detect.h), the module writes ONE diagnosis folder for that sign
// into the round's folder: every thread's state, kernel wait and fault counts (twice, 2 s apart), the machine's and the
// game unit's memory and pressure, and the runtime's own guest thread dump (hos_thread_dump, into the game's log). None
// of that stops a thread. Only when the presents are still stopped 20 s after the last one, and only when asked for
// (LICHII_COOP_STALL_STACKS), the native stacks of all threads follow (eu-stack, else gdb), from a scope of their own.
//
// Its own thread, about once a second: reads the module's present count and the new lines of the game's log (the file
// the process's stdout or stderr goes to). It never touches the game's threads or memory, except the runtime's dump call
// (LICHII_COOP_STALL_HOS_DUMP=0: not called) and the stacks step.
//
// LICHII_COOP_STALL_WATCH=0: off (nothing started). LICHII_COOP_STALL_DIR=<folder>: where the dumps go (else the folder of
// LICHII_COOP_LOCAL_LIVE_FILE, i.e. a test round's folder, else the log's folder, else the game's). LICHII_COOP_STALL_STACKS=
// off (the default: a test round's driver takes the stacks, freeze rule) | auto (eu-stack, else gdb) | eu-stack | gdb:
// run as `systemd-run --user --scope -p MemoryMax=768M -p MemorySwapMax=0 -- nice timeout 45 <tracer>`, never inside the
// game's unit; stacks.lock / stacks.done in the folder tell a driver (tools/stall-stacks-wait.sh). LICHII_COOP_STALL_LOG=
// <file>: the log to read (else stdout's file). Linux only (elsewhere: nothing). Credit: ChaoticSPARTAN1.
#ifndef COOP_STALL_WATCH_H
#define COOP_STALL_WATCH_H

namespace CoopStallWatch {

void Start(const char* game_dir);   // hos_coop_start, once co-op is on
void NotePresent();                 // hos_coop_frame at HOS_COOP_SITE_PRESENT (any thread, lock-free)
void Stop();                        // hos_coop_stop: no step starts after it, a running tracer is ended

} // namespace CoopStallWatch

#endif
