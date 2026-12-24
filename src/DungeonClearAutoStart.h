/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#ifndef _DUNGEONCLEAR_AUTOSTART_H
#define _DUNGEONCLEAR_AUTOSTART_H

// Internal to mod-dungeon-clear. Other modules use DungeonClearControl.h.

class Player;

namespace DcAutoStart
{
    // Internal: true only DURING a StartAutonomousClear call, for the tank it
    // elected. DcOnAction's IsAuthorized consults this so a bot issuer is
    // accepted for exactly that call and never otherwise (no standing loophole
    // for bot-to-bot chat).
    bool IsGrantedTo(Player* owner, Player* bot);
}

#endif
