/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#include "DungeonClearControl.h"
#include "DungeonClearAutoStart.h"

#include <string>
#include <unordered_set>
#include <vector>

#include "DcModuleEnable.h"
#include "Group.h"
#include "Log.h"
#include "Map.h"
#include "ObjectGuid.h"
#include "Player.h"
#include "Ai/Dungeon/DungeonClear/Data/DungeonWingRegistry.h"
#include "Ai/Dungeon/DungeonClear/DcValueKeys.h"
#include "Ai/Dungeon/DungeonClear/Settings/DcSettings.h"
#include "Ai/Dungeon/DungeonClear/Util/DcLeaderSignal.h"
#include "Ai/Dungeon/DungeonClear/Util/DcPlayerbotCompat.h"
#include "Ai/Dungeon/DungeonClear/Util/DcRezRecovery.h"
#include "Ai/Dungeon/DungeonClear/Util/DcRun.h"
#include "Ai/Dungeon/DungeonClear/Util/DcRunWing.h"
#include "Ai/Dungeon/DungeonClear/Util/DcTargeting.h"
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
    return StartAutonomousClear(anyGroupMember, std::string());
}

bool DungeonClearControl::StartAutonomousClear(Player* anyGroupMember, std::string const& wing)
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

    // A named wing must be one of this map's wings: `dc on <wing>` would refuse it anyway,
    // but only after the followers were set up.
    if (!wing.empty())
    {
        DungeonWingLayout const* layout = DungeonWingRegistry::Get(map->GetId());
        if (!layout || !DungeonWingRegistry::FindWing(*layout, wing))
        {
            LOG_WARN("playerbots.dungeonclear",
                     "StartAutonomousClear refused: '{}' is not a wing of map {}", wing, map->GetId());
            return false;
        }
    }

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

    // A named wing goes to the tank's `dc on <wing>`, which latches it (Explicit) before the run
    // reads its boss list; the followers do not pick the wing.
    tankAI->DoSpecificAction("dc on", Event("dc", wing, tank), true);

    bool const enabled = DcRun::Of(tankAI).enabled;

    // One wing per autonomous run: its caller counts the bosses of the wing it started.
    // An explicit wing keeps Blackrock Depths from going on into the Upper City.
    if (enabled)
        if (DungeonWing const* wing = DcRunWing::Resolve(tank))
            DcRunWing::Set(tank, *wing, DcRunWing::Source::Explicit);

    if (enabled)
        LOG_INFO("playerbots.dungeonclear", "Autonomous clear started on tank {} ({} followers{}).",
                 tank->GetName(), followers.size(), wing.empty() ? std::string() : ", wing " + wing);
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

bool DungeonClearControl::ResumeAfterWipe(Player* anyGroupMember)
{
    if (!anyGroupMember || !anyGroupMember->IsInWorld())
        return false;
    Group* group = anyGroupMember->GetGroup();
    Map* map = anyGroupMember->GetMap();
    if (!group || !map || !map->IsDungeon() || GroupHasHuman(group))
        return false;
    if (IsClearActive(anyGroupMember))
        return false;   // nothing to resume

    // What `dc on` resets but the stopped run had already earned in THIS instance:
    // its wing latch (a bare `dc on` re-reads the wing from where the party stands,
    // and on Blackrock Spire that can pick the other wing) and the module-side
    // completion latches (objectives / events done; boss kills live in the
    // instance's encounter mask and survive on their own). Only contexts stamped
    // for this instance are read: a follower may still carry another instance's.
    uint32 const instanceId = map->GetInstanceId();
    DcRunWing::Latch wing;
    std::unordered_set<uint32> cleared;
    std::unordered_set<uint32> seenEvents;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* m = ref->GetSource();
        PlayerbotAI* ai = m && m->IsInWorld() && m->GetMap() == map ? GET_PLAYERBOT_AI(m) : nullptr;
        AiObjectContext* ctx = ai ? ai->GetAiObjectContext() : nullptr;
        if (!ctx)
            continue;
        DcRunWing::Latch const& latch = DcRun::Of(ai).runWing;
        if (DcRunWing::Holds(latch, instanceId) && latch.source >= wing.source)
            wing = latch;
        if (ctx->GetValue<uint32>(DcKey::RunInstance)->Get() != instanceId)
            continue;
        auto const& c = ctx->GetValue<std::unordered_set<uint32>&>(DcKey::ClearedAnchors)->Get();
        cleared.insert(c.begin(), c.end());
        auto const& e = ctx->GetValue<std::unordered_set<uint32>&>(DcKey::SeenDueEvents)->Get();
        seenEvents.insert(e.begin(), e.end());
    }

    if (!StartAutonomousClear(anyGroupMember))
        return false;
    Player* owner = DcLeaderSignal::FindRunOwner(anyGroupMember);
    PlayerbotAI* ownerAI = owner ? GET_PLAYERBOT_AI(owner) : nullptr;
    AiObjectContext* ctx = ownerAI ? ownerAI->GetAiObjectContext() : nullptr;
    if (!ctx)
        return true;   // started; nothing to restore on

    // Wing first: Set refreshes the party's boss lists, and the entrance regroup
    // below picks its entrance row by the active wing.
    if (DcRunWing::Holds(wing, instanceId))
        if (DungeonWingLayout const* layout = DungeonWingRegistry::Get(map->GetId()))
            if (DungeonWing const* w = DungeonWingRegistry::FindWing(*layout, wing.token))
                DcRunWing::Set(owner, *w, DcRunWing::Source::Explicit);   // as latched by the restart above

    // Stamp the owner for this instance before restoring, or its next completion
    // read would treat the instance as new and wipe what is restored here.
    DcTargeting::ResetCompletionLatchesForNewInstance(owner, ctx);
    ctx->GetValue<std::unordered_set<uint32>&>(DcKey::ClearedAnchors)->Get().insert(cleared.begin(), cleared.end());
    ctx->GetValue<std::unordered_set<uint32>&>(DcKey::SeenDueEvents)->Get().insert(seenEvents.begin(), seenEvents.end());

    DcRezRecovery::RegroupAtEntrance(owner);   // no entrance known: the clear goes on where they stand
    LOG_INFO("playerbots.dungeonclear", "Autonomous clear resumed on {} after the party lost its rezzers.",
             owner->GetName());
    return true;
}
