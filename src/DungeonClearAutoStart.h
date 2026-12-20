/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#ifndef _DUNGEONCLEAR_AUTOSTART_H
#define _DUNGEONCLEAR_AUTOSTART_H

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
// Returns true once the elected tank's run is enabled. World-thread only.
namespace DungeonClearControl
{
    bool StartAutonomousClear(Player* anyGroupMember);

    // True while a clear is running (enabled, paused included) for the group
    // `anyGroupMember` belongs to — dead tank or not (resolved through
    // DcLeaderSignal::FindRunOwner). False once the run ended by any path:
    // all bosses cleared, wipe, timeout, `dc off`. The supported replacement
    // for polling the old standalone "dungeon clear enabled" value, which no
    // longer exists (the flag lives in DcRunState). World-thread only.
    bool IsClearActive(Player* anyGroupMember);
}

namespace DcAutoStart
{
    // Internal: true only DURING a StartAutonomousClear call, for the tank it
    // elected. DcOnAction's IsAuthorized consults this so a bot issuer is
    // accepted for exactly that call and never otherwise (no standing loophole
    // for bot-to-bot chat).
    bool IsGrantedTo(Player* owner, Player* bot);
}

#endif
