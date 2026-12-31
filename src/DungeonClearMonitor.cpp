/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#include "DungeonClearControl.h"

#include <cstdlib>
#include <unordered_set>
#include <vector>

#include "Group.h"
#include "InstanceScript.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "PlayerbotAI.h"
#include "Playerbots.h"
#include "Ai/Dungeon/DungeonClear/Data/DungeonBossInfo.h"
#include "Ai/Dungeon/DungeonClear/Util/DcAnchorDone.h"
#include "Ai/Dungeon/DungeonClear/DcValueKeys.h"
#include "Ai/Dungeon/DungeonClear/Util/DcLeaderSignal.h"
#include "Ai/Dungeon/DungeonClear/Util/DcRun.h"
#include "Ai/Dungeon/DungeonClear/Util/DcStatusPublisher.h"
#include "Ai/Dungeon/DungeonClear/Util/DcTargeting.h"
#include "DungeonClearUtil.h"

namespace
{
    // Splits on '\t' keeping empty fields (the STATUS payload has several).
    std::vector<std::string> SplitTabs(std::string const& s)
    {
        std::vector<std::string> out;
        std::size_t pos = 0;
        while (true)
        {
            std::size_t const tab = s.find('\t', pos);
            if (tab == std::string::npos)
            {
                out.push_back(s.substr(pos));
                break;
            }
            out.push_back(s.substr(pos, tab - pos));
            pos = tab + 1;
        }
        return out;
    }
}

bool DungeonClearControl::DescribeClear(Player* anyGroupMember, ClearSnapshot& out)
{
    out = ClearSnapshot{};
    if (!anyGroupMember || !anyGroupMember->IsInWorld() || !anyGroupMember->GetGroup())
        return false;

    Player* owner = DcLeaderSignal::FindRunOwner(anyGroupMember);
    PlayerbotAI* ai = owner ? GET_PLAYERBOT_AI(owner) : nullptr;
    AiObjectContext* ctx = ai ? ai->GetAiObjectContext() : nullptr;
    if (!ctx)
        return false;

    out.found = true;
    out.ownerName = owner->GetName();
    // Boss progress, by dungeon-clear's own rule: a boss anchor is done when its
    // encounter bit is set in the instance mask, or (objectives / events) when its
    // entry is in the cleared-anchor set. Computed even when the run is already off:
    // the instance mask outlives it, so a finished run can still report its final count.
    std::vector<DungeonBossInfo> const& bosses =
        ctx->GetValue<std::vector<DungeonBossInfo>>(DcKey::DungeonBosses)->Get();
    auto const& cleared = ctx->GetValue<std::unordered_set<std::uint32_t>&>(DcKey::ClearedAnchors)->Get();
    InstanceScript* inst = DcTargeting::GetInstanceScript(owner);
    std::uint32_t const mask = inst ? inst->GetCompletedEncounterMask() : 0u;
    for (DungeonBossInfo const& b : bosses)
    {
        if (b.kind == DungeonAnchorKind::Objective)
        {
            // Same two rungs as the target picker (NextDungeonBossValue): the arrival latch,
            // or the instance script's own slot / data value for the encounter it runs.
            ++out.objectivesTotal;
            if (cleared.count(b.entry) || DcAnchorDoneByInstanceScript(b, inst))
                ++out.objectivesDone;
            continue;
        }
        if (b.kind != DungeonAnchorKind::Boss)
            continue;
        ++out.bossesTotal;
        bool const dead = (b.encounterIndex < 32 && (mask & (1u << b.encounterIndex))) || cleared.count(b.entry);
        if (dead)
            ++out.bossesKilled;
    }

    DcRunState const& run = DcRun::Of(ctx);
    out.enabled = run.enabled;
    out.paused = run.paused;
    if (!run.enabled)
    {
        out.state = "off";
        return true;
    }

    // Reuse the addon status payload so this view can never drift from what the
    // dungeon-clear addon shows. Layout (tab separated):
    //   0 "STATUS", 1 enabled, 2 next boss entry, 3 next boss name, 4 stall reason,
    //   5 skipped count, 6 state, 7 detail, 8 pull setting, 9 pull decision
    std::vector<std::string> const f = SplitTabs(DcStatusPublisher::BuildStatusPayload(ai));
    if (f.size() >= 8)
    {
        out.nextBossEntry = static_cast<std::uint32_t>(std::strtoul(f[2].c_str(), nullptr, 10));
        out.nextBossName = out.nextBossEntry ? f[3] : std::string();
        out.stallReason = f[4];
        out.skippedBosses = static_cast<std::uint32_t>(std::strtoul(f[5].c_str(), nullptr, 10));
        out.state = f[6];
        out.detail = f[7];
    }

    return true;
}
