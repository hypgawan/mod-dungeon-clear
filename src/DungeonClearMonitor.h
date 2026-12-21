/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#ifndef _DUNGEONCLEAR_MONITOR_H
#define _DUNGEONCLEAR_MONITOR_H

#include <cstdint>
#include <string>

class Player;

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
    };

    // Fills `out` for the group `anyGroupMember` belongs to. Returns out.found.
    // World-thread only (reads live AI state, like the addon status push does).
    bool DescribeClear(Player* anyGroupMember, ClearSnapshot& out);
}

#endif
