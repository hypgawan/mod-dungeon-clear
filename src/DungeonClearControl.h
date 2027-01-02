/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#ifndef _DUNGEONCLEAR_CONTROL_H
#define _DUNGEONCLEAR_CONTROL_H

// Public API of mod-dungeon-clear for OTHER modules. This is the only header
// outside code should include; everything else in this module is internal.
// It has no dependency on dungeon-clear internals (some of them clash with
// other modules' headers), so it is safe to include next to PlayerbotAI.h.

#include <cstdint>
#include <string>

class Player;

// Autonomous (human-free) dungeon clears.
//
// Stock `dc on` only accepts an issuer who is a REAL player in the bot's group
// (or a GM, for the `.dc test` harness). A party made only of bots — what
// mod-playerbot-dungeon-sim builds — has no such issuer. This is the one
// sanctioned way in: another module hands us any member of an all-bot group
// that is already inside a dungeon, and we start the clear on the elected tank.
//
// Refused (returns false) unless ALL of these hold:
//   * the module is enabled (DungeonClear.Enable) AND
//     DungeonClear.AllowAutonomousBotRuns = 1 (default 0);
//   * `anyGroupMember` is in a group, standing in a dungeon map, in world;
//   * the group has NO human-controlled member (real player or self-bot) —
//     a player-led party is never started this way, it keeps the stock path;
//   * a tank bot can be elected (DcLeaderSignal::FindLeaderTank).
//
// In Blackrock Depths and Blackrock Spire the run clears one wing and ends there:
// the one a bare `dc on` picks (by default the Detention Block and Lower
// Blackrock Spire).
//
// Returns true once the elected tank's run is enabled. World-thread only.
namespace DungeonClearControl
{
    bool StartAutonomousClear(Player* anyGroupMember);

    // The same, for the named wing of a split map (a DungeonWingRegistry token,
    // as `dc on <wing>` takes it: "ubrs" for Upper Blackrock Spire). The wing is
    // latched for the run (Explicit), so a later ResumeAfterWipe keeps it. Also
    // refused when `wing` is not a wing of the group's map. An empty `wing` is
    // the plain StartAutonomousClear above.
    bool StartAutonomousClear(Player* anyGroupMember, std::string const& wing);

    // True while a clear is running (enabled, paused included) for the group
    // `anyGroupMember` belongs to — dead tank or not (resolved through
    // DcLeaderSignal::FindRunOwner). False once the run ended by any path:
    // all bosses cleared, wipe, timeout, `dc off`. The supported replacement
    // for polling the old standalone "dungeon clear enabled" value, which no
    // longer exists (the flag lives in DcRunState). World-thread only.
    bool IsClearActive(Player* anyGroupMember);

    // Revives an all-bot party at the instance entrance and keeps its clear
    // running: the same regroup dungeon-clear itself does after a raid wipe
    // (DcRezRecovery::RegroupAtEntrance). For a caller that has seen the whole
    // party dead: a full corpse party runs the playerbots dead engine, which
    // never ticks the `dungeon clear` strategy, so the clear's own wipe handling
    // does not run and the clear stays enabled.
    //
    // Refused (returns false) unless the group has NO human-controlled member,
    // its clear is active (IsClearActive) and the map has a known entrance.
    // Only bots on the run's map are revived and moved. World-thread only.
    bool RegroupAtEntrance(Player* anyGroupMember);

    // Restarts the clear of an all-bot party that dungeon-clear itself stopped
    // with members dead (for example "no one left alive can resurrect"), then
    // regroups it at the instance entrance. Call it once the dead bots have been
    // revived, and not in the same server tick as a dead-tank lookup:
    // DcLeaderSignal caches "no living tank" for 250 ms, and the restart needs a
    // living tank to elect.
    //
    // Keeps what the stopped run had already earned in this instance and a bare
    // `dc on` would reset: the wing latch (Blackrock Spire) and the completed
    // objective / event latches. Boss kills live in the instance and are kept.
    //
    // Refused (returns false) unless the group has NO human-controlled member,
    // stands in a dungeon and its clear is NOT active; false too when the restart
    // itself is refused (StartAutonomousClear). World-thread only.
    bool ResumeAfterWipe(Player* anyGroupMember);
}

// Read-only monitoring view of a running clear, for other modules (for example the
// `.dngsim status <run>` command in mod-playerbot-dungeon-sim).
//
// It deliberately returns a plain struct: callers never need to include any
// dungeon-clear internals (some of them clash with other modules' headers).
namespace DungeonClearControl
{
    struct ClearSnapshot
    {
        // True when a run owner (the bot whose DcRunState holds the run) was found for the
        // caller's group. The other fields are only meaningful when this is set.
        bool        found = false;
        // The run's master switch. False after the run ended or before `dc on`.
        bool        enabled = false;
        bool        paused = false;
        std::string ownerName;       // the tank / run owner
        // Same vocabulary as the `STATUS` addon message: off, paused, pulling, fighting_boss,
        // fighting_trash, door_blocked, resting, looting, stalled, clearing_room, moving, ...
        std::string state;
        std::string detail;          // short human sentence ("Fighting X.", "Waiting on Y.")
        std::string stallReason;     // empty unless the run is stuck
        std::uint32_t nextBossEntry = 0;
        std::string nextBossName;    // empty when there is no next boss
        std::uint32_t skippedBosses = 0;
        std::uint32_t bossesKilled = 0;
        std::uint32_t bossesTotal = 0;   // boss anchors of the current instance (objectives excluded)
        // Objective anchors of the run's plan (scripted steps such as Sunken Temple's defenders
        // and statues, or bosses the roster turned into objectives). Done = in the cleared-anchor
        // set; a `dc on` restart clears that set, so the count can go back down.
        std::uint32_t objectivesDone = 0;
        std::uint32_t objectivesTotal = 0;
    };

    // Fills `out` for the group `anyGroupMember` belongs to. Returns out.found.
    // World-thread only (reads live AI state, like the addon status push does).
    bool DescribeClear(Player* anyGroupMember, ClearSnapshot& out);
}

#endif
