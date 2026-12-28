/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#include "DungeonClearControl.h"
#include "DungeonClearAutoStart.h"

#include <vector>

#include "DcModuleEnable.h"
#include "Group.h"
#include "Log.h"
#include "Map.h"
#include "ObjectGuid.h"
#include "Player.h"
#include "Ai/Dungeon/DungeonClear/Settings/DcSettings.h"
#include "Ai/Dungeon/DungeonClear/Util/DcLeaderSignal.h"
#include "Ai/Dungeon/DungeonClear/Util/DcPlayerbotCompat.h"
#include "Ai/Dungeon/DungeonClear/Util/DcRezRecovery.h"
#include "Ai/Dungeon/DungeonClear/Util/DcRun.h"
#include "Playerbots.h"

namespace
{
    // The tank a StartAutonomousClear call is currently issuing `dc on` as.
    // Empty outside such a call. World-thread only, so no locking.
    ObjectGuid s_grantOwner;

    struct GrantScope
    {
        explicit GrantScope(ObjectGuid g) { s_grantOwner = g; }
        ~GrantScope() { s_grantOwner = ObjectGuid::Empty; }
        GrantScope(GrantScope const&) = delete;
        GrantScope& operator=(GrantScope const&) = delete;
    };

    bool GroupHasHuman(Group* group)
    {
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
            if (Player* m = ref->GetSource())
                if (DcPlayerbotCompat::IsHumanControlled(m))
                    return true;
        return false;
    }
}

bool DcAutoStart::IsGrantedTo(Player* owner, Player* bot)
{
    if (!owner || !bot || s_grantOwner.IsEmpty() || owner->GetGUID() != s_grantOwner)
        return false;
    Group* group = bot->GetGroup();
    return group && group->IsMember(owner->GetGUID()) && !GroupHasHuman(group);
}

bool DungeonClearControl::StartAutonomousClear(Player* anyGroupMember)
{
    if (!DcModule::IsEnabled() || !anyGroupMember || !anyGroupMember->IsInWorld())
        return false;

    if (!DcSettings::GetBool(ObjectGuid::Empty, "AllowAutonomousBotRuns"))
    {
        LOG_WARN("playerbots.dungeonclear",
                 "StartAutonomousClear refused: DungeonClear.AllowAutonomousBotRuns = 0");
        return false;
    }

    Group* group = anyGroupMember->GetGroup();
    Map* map = anyGroupMember->GetMap();
    if (!group || !map || !map->IsDungeon())
        return false;

    if (GroupHasHuman(group))
        return false;   // player-led party: stock `dc on` path only

    Player* tank = DcLeaderSignal::FindLeaderTank(anyGroupMember);
    PlayerbotAI* tankAI = tank ? GET_PLAYERBOT_AI(tank) : nullptr;
    if (!tankAI)
        return false;

    // Nobody is there to resume a pre-boss hold (same as the `.dc test` harness).
    DcSettings::SetOverride(tank->GetGUID(), "WaitAtBoss", 0.0);

    GrantScope const scope(tank->GetGUID());

    // Followers first: their `dc on` only (re)asserts the follow-tank strategy.
    // The tank goes last and does the real work (enable + run-state reset).
    std::vector<Player*> followers;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* m = ref->GetSource();
        if (m && m != tank && m->IsInWorld() && m->GetMap() == map && GET_PLAYERBOT_AI(m))
            followers.push_back(m);
    }
    for (Player* m : followers)
        GET_PLAYERBOT_AI(m)->DoSpecificAction("dc on", Event("dc", "", tank), true);

    tankAI->DoSpecificAction("dc on", Event("dc", "", tank), true);

    bool const enabled = DcRun::Of(tankAI).enabled;
    if (enabled)
        LOG_INFO("playerbots.dungeonclear", "Autonomous clear started on tank {} ({} followers).",
                 tank->GetName(), followers.size());
    return enabled;
}

bool DungeonClearControl::IsClearActive(Player* anyGroupMember)
{
    if (!anyGroupMember || !anyGroupMember->IsInWorld() || !anyGroupMember->GetGroup())
        return false;

    Player* owner = DcLeaderSignal::FindRunOwner(anyGroupMember);
    PlayerbotAI* ownerAI = owner ? GET_PLAYERBOT_AI(owner) : nullptr;
    return ownerAI && ownerAI->GetAiObjectContext() && DcRun::Of(ownerAI).enabled;
}

bool DungeonClearControl::RegroupAtEntrance(Player* anyGroupMember)
{
    if (!anyGroupMember || !anyGroupMember->IsInWorld())
        return false;
    Group* group = anyGroupMember->GetGroup();
    if (!group || GroupHasHuman(group))
        return false;   // a player-led party keeps the stock release / rez path
    if (!IsClearActive(anyGroupMember))
        return false;
    Player* owner = DcLeaderSignal::FindRunOwner(anyGroupMember);
    return owner && DcRezRecovery::RegroupAtEntrance(owner);
}
