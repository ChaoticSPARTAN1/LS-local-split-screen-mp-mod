// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <string_view>

namespace CoopLocalItemEvent {

// Obj_TBox placements can override the generic opening event with GetEventName.
// Keep the shipped names verbatim (including ForesetTemple and Shdawo).
inline constexpr std::string_view kChestAwards[] = {
    "BottomOfTheWell_GetCompass",
    "BottomOfTheWell_GetGlassTruth",
    "DodongoCavern_GetCompass",
    "DodongoCavern_GetMap",
    "FireTemple_GetCompass",
    "FireTemple_GetHammer",
    "FireTemple_GetMap",
    "ForesetTemple_GetBossKey",
    "ForesetTemple_GetCompass",
    "ForesetTemple_GetMap",
    "ForestTemple_GetBow",
    "Get_StoneOfFire_GetBombBag",
    "Get_StoneOfForest_GetSword",
    "InsideGanonCastle_Get_Gauntlet_Gold",
    "InsideJabuJabuBelly_TreasureBoxWithRuto09",
    "InsideJabuJabuBelly_TreasureBoxWithRuto12",
    "InsideTheDekuTree_GetCompass",
    "InsideTheDekuTree_GetMap",
    "InsideTheDekuTree_GetSlingShot",
    "MiniGame_DampeRace_OpenGoalTBox",
    "SageOfShdawo_GetHoverBoots",
    "SageOfSpirit_GetShield",
    "SageOfSpirit_NaboorIsTakenAway",
    "SageOfWater_MelodyGet_Water",
    "ShadowTemple_GetCompass",
    "ShadowTemple_GetMap",
    "SpiritTemple_GetCompass",
    "SubEvent_GetIceArrow_OpenTBox",
    "WaterTemple_GetCompass",
    "WaterTemple_GetMap",
    "WaterTemple_Room07_LongHook_FocusOnGimmick",
};

inline bool Chest(std::string_view name) {
    return name == "Dm_SY_Treasurebox" || name == "Dm_SY_TreasureboxSmall" ||
           name == "TreasureBox_Open" || name.ends_with("_TreasureBox_NaviChatOff") ||
           name.ends_with("_OpenTreasureBox") || std::ranges::binary_search(kChestAwards, name);
}
static_assert(std::ranges::is_sorted(kChestAwards));
// The shopkeeper's greeting, browse screen, purchase, item presentation and equip lesson
// all use this one request. Keep ordinary NPC and shop conversations private.
inline bool Shop(std::string_view name) {
    return name == "Npc_Kokiri_001_Shop_Child_DC0_TT" || name == "Dm_SY_ShopGet";
}
inline bool Cinematic(std::string_view name) {
    return name == "Dm_SY_Get" || name == "Dm_SY_GetInEvent" || Chest(name) || Shop(name);
}
// An award without a player has no collector to follow and no pad to transfer.
inline bool RetainsPlayers(std::string_view name) {
    return Cinematic(name) || name == "Dm_SY_Get_WithoutPlayer";
}
// These world EventRequestActor entries launch a named story demo. The
// accepted parent carries the starter, which a nested demo may no longer
// identify. Source: Banc placements joined to GameAnalyzedEventInfo's
// ChildEventList, excluding personal/system demos and ordinary NPC talks.
struct StoryDemo {
    std::string_view parent;
    std::string_view child;
};
inline constexpr StoryDemo kStoryDemos[] = {
    {"DoorOfTime_DiscoverySword", "Dm_TimeTemple_0020"},
    {"Entry_LonLonRanch", "Dm_LonLon_0010"},
    {"EscapeFromCrumblingGanonCastle_1F_BreakRoom", "Dm_InsideGanonCastle_0180"},
    {"EscapeFromCrumblingGanonCastle_2F_FallDown", "Dm_InsideGanonCastle_0160"},
    {"EscapeFromCrumblingGanonCastle_3F_Fookshot", "Dm_InsideGanonCastle_0150"},
    {"ForestTemple_Room11_RoomSpin", "Dm_ForestTemple_0005"},
    {"ForestTemple_Room22_RoomSpin", "Dm_ForestTemple_0007"},
    {"ForestTemple_SageOfForest_EscapeFromTemple", "Dm_ForestTemple_0020"},
    {"ForestTemple_SageOfForest_MelodyGet", "Dm_MelodyGet_Forest"},
    {"ForestTemple_SageOfForest_PhantomGanonAppearance", "Dm_ForestTemple_BossIn"},
    {"ForestTemple_SageOfForest_StartingElevator", "Dm_ForestTemple_0016"},
    {"GanonCastle_Adult_Field_Rainbow", "Dm_InsideGanonCastle_0000"},
    {"GetFireArrow_FireArrowAppear", "Dm_LakeHrl_0030"},
    {"Get_StoneOfFire_AppearBoss", "Dm_DodongoCave_BossIn"},
    {"Get_StoneOfFire_DodongoCavernOpne", "Dm_DeathMtTrail_0010"},
    {"Get_StoneOfFire_EmitLight", "Dm_DodongoCave_0020"},
    {"Get_StoneOfFire_EscapeDungeon", "Dm_DodongoCave_0030"},
    {"Get_StoneOfFire_MeetDarnia", "Dm_Goron_0020"},
    {"Get_StoneOfWater_JabuJabuEat", "Dm_ZoraFountain_0010"},
    {"Get_StoneOfWater_MeetRuto", "Dm_InsideJabu_Jabu_0010"},
    {"Get_StoneOfWater_RutoGetStone", "Dm_InsideJabu_Jabu_0030"},
    {"Get_StoneOfWater_TalkKaepora_ZoraRiver", "Dm_ZoraRiver_0000"},
    {"Getout_JabJab", "Dm_InsideJabu_Jabu_0050"},
    {"Getout_JabJab", "Dm_InsideJabu_Jabu_0060"},
    {"GoronCity_LargePot", "Dm_Goron_0010"},
    {"GoronCity_LargePotRoulette", "Dm_Goron_0040"},
    {"Goto_LakeHylia", "Dm_LakeHrl_0000"},
    {"HyruleCastle_Goto_HyruleCastle_MeetZelda", "Dm_HrlCastle_0030"},
    {"HyruleCastle_Goto_HyruleCastle_MeetZelda", "Dm_HrlCastle_0035"},
    {"HyruleCastle_Goto_HyruleCastle_MeetZelda", "Dm_HrlCastle_0045"},
    {"HyruleCastle_Goto_HyruleCastle_MeetZelda", "Dm_HrlCastle_0050"},
    {"HyruleCastle_Goto_HyruleCastle_MeetZelda", "Dm_HrlCastle_0060"},
    {"HyruleField_DoorOfTime_Escape", "Dm_HrlField_0060"},
    {"HyruleField_DoorOfTime_GetOcarinaOfTime", "Dm_MelodyGet_Time"},
    {"HyruleField_Goto_HyruleCastle_Kaepora", "Dm_HrlField_0000"},
    {"HyruleField_Goto_HyruleCastle_Kaepora", "Dm_HrlField_0005"},
    {"HyruleField_Goto_HyruleCastle_Kaepora", "Dm_HrlField_0010"},
    {"InsideGanonCastle_Dungeon_BarrierRemove_Fire", "Dm_InsideGanonCastle_0050"},
    {"InsideGanonCastle_Dungeon_BarrierRemove_Fire", "Dm_InsideGanonCastle_0055"},
    {"InsideGanonCastle_Dungeon_BarrierRemove_Fire", "Dm_InsideGanonCastle_0090"},
    {"InsideGanonCastle_Dungeon_BarrierRemove_Forest", "Dm_InsideGanonCastle_0020"},
    {"InsideGanonCastle_Dungeon_BarrierRemove_Forest", "Dm_InsideGanonCastle_0025"},
    {"InsideGanonCastle_Dungeon_BarrierRemove_Forest", "Dm_InsideGanonCastle_0090"},
    {"InsideGanonCastle_Dungeon_BarrierRemove_Light", "Dm_InsideGanonCastle_0070"},
    {"InsideGanonCastle_Dungeon_BarrierRemove_Light", "Dm_InsideGanonCastle_0075"},
    {"InsideGanonCastle_Dungeon_BarrierRemove_Light", "Dm_InsideGanonCastle_0090"},
    {"InsideGanonCastle_Dungeon_BarrierRemove_Shadow", "Dm_InsideGanonCastle_0010"},
    {"InsideGanonCastle_Dungeon_BarrierRemove_Shadow", "Dm_InsideGanonCastle_0015"},
    {"InsideGanonCastle_Dungeon_BarrierRemove_Shadow", "Dm_InsideGanonCastle_0090"},
    {"InsideGanonCastle_Dungeon_BarrierRemove_Spirit", "Dm_InsideGanonCastle_0080"},
    {"InsideGanonCastle_Dungeon_BarrierRemove_Spirit", "Dm_InsideGanonCastle_0085"},
    {"InsideGanonCastle_Dungeon_BarrierRemove_Spirit", "Dm_InsideGanonCastle_0090"},
    {"InsideGanonCastle_Dungeon_BarrierRemove_Water", "Dm_InsideGanonCastle_0030"},
    {"InsideGanonCastle_Dungeon_BarrierRemove_Water", "Dm_InsideGanonCastle_0032"},
    {"InsideGanonCastle_Dungeon_BarrierRemove_Water", "Dm_InsideGanonCastle_0090"},
    {"InsideGanonCastle_Dungeon_BossAppear_2", "Dm_FinalBattle_BossIn"},
    {"InsideTheDekuTree_BossArea_ShutIn", "Dm_Deku_0003"},
    {"InsideTheDekuTree_BossArea_Warp", "Dm_Deku_0010"},
    {"KokiriForest_ArriveLostWood", "Dm_Kokiri_0150"},
    {"KokiriForest_ArriveLostWood", "Dm_Kokiri_0155"},
    {"KokiriForest_Get_StoneOfForest_Completed_Event", "Dm_Kokiri_0145"},
    {"KokiriForest_Meet_DekuTree_MeetDekuTree_01", "Dm_Kokiri_0070"},
    {"KokiriForest_Meet_DekuTree_MeetDekuTree_01", "Dm_Kokiri_0075"},
    {"KokiriForest_StopInFrontOfLinkHouse", "Dm_Kokiri_0060"},
    {"LostWood_HitTargetOfDekuScrub_ClearDemo", "Dm_LostWood_0040"},
    {"Market_Adult_Field_AdultToChild", "Dm_TimeTemple_0070"},
    {"Market_Adult_Field_GetArrowLight", "Dm_TimeTemple_0090"},
    {"Market_Adult_Field_GetArrowLight", "Dm_TimeTemple_0095"},
    {"Market_Adult_Field_GetArrowLight", "Dm_TimeTemple_0110"},
    {"Market_Adult_Field_GetArrowLight", "Dm_TimeTemple_0115"},
    {"Market_Adult_Field_GetArrowLight", "Dm_TimeTemple_0125"},
    {"Market_Adult_Field_GetArrowLight", "Dm_TimeTemple_0130"},
    {"Market_Adult_Field_GetArrowLight", "Dm_TimeTemple_0135"},
    {"Market_Adult_Field_GetLightPrelude", "Dm_MelodyGet_Shine"},
    {"Market_Child_DoorOfTime_Draw", "Dm_TimeTemple_0030"},
    {"Market_Child_DoorOfTime_Draw", "Dm_TimeTemple_0080"},
    {"Market_Child_Field_ChildToAdult", "Dm_TimeTemple_0080"},
    {"PlayStormSong_fromBancLogic", "Dm_Kakariko_0050"},
    {"SacredForestMeadow_Field_MelodyGet_Saria", "Dm_MelodyGet_Saria"},
    {"SacredForestMeadow_Field_Moblin_Club", "Dm_SacredForest_0000"},
    {"SageOfFire_BossAppear", "Dm_FireTemple_BossIn"},
    {"SageOfFire_MelodyGetFire", "Dm_MelodyGet_Fire"},
    {"SageOfSpirit_BossStart", "Dm_SpiritTemple_BossIn"},
    {"SageOfSpirit_Clear", "Dm_SpiritTemple_0040"},
    {"SageOfSpirit_FaceIsBroken", "Dm_SpiritTemple_0000"},
    {"SageOfSpirit_MeetNabooru", "Dm_DesertColossus_0020"},
    {"SageOfSpirit_MeetNabooru", "Dm_DesertColossus_0025"},
    {"SageOfSpirit_WalkBackTimeTemple", "Dm_TimeTemple_0086"},
    {"ShadowTemple_BossAppear", "Dm_ShadowTemple_BossIn"},
    {"ShadowTemple_BossArea_Warp", "Dm_ShadowTemple_0020"},
    {"ShadowTemple_Gimmick_Departure", "Dm_ShadowTemple_0010"},
    {"Sub_Get_Epona_GambleRace_End", "Dm_LonLon_0020"},
    {"Sub_Get_Epona_GambleRace_End", "Dm_LonLon_0030"},
    {"Sub_Get_Epona_GambleRace_End", "Dm_LonLon_0040"},
};
static_assert(std::ranges::is_sorted(kStoryDemos, {}, &StoryDemo::parent));
inline bool StoryTrigger(std::string_view name) {
    return std::ranges::binary_search(kStoryDemos, name, {}, &StoryDemo::parent);
}
inline bool ChildOf(std::string_view parent, std::string_view name) {
    const auto children = std::ranges::equal_range(kStoryDemos, parent, {}, &StoryDemo::parent);
    return std::ranges::find(children, name, &StoryDemo::child) != children.end();
}

inline bool Auxiliary(std::string_view name) {
    return name.ends_with("_Effect") || name.ends_with("_Env");
}
// Custom shutter, arena and field entrance requests whose native names do not
// contain OpenDoor, OpenShutter or BancChange. A restricted-door prompt or a
// conversation after a warp is not an accepted passage.
inline constexpr std::string_view kPassages[] = {
    "Common_Dungeon_OpenDungeonDoorSingleChainLockMove",
    "Common_Dungeon_OpenDungeonDoorSingleChainLockMoveToPlusZ",
    "Common_Dungeon_OpenDungeonDoorSingleMove",
    "Common_Dungeon_OpenDungeonDoorSingleMoveToPlusZ",
    "Common_Dungeon_WarpFromBossArea",
    "DeathMountainCrater_ToGoronCity",
    "DeathMountainTrail_ToGoronCity",
    "EscapeFromCrumblingGanonCastle_EscapeComplete",
    "Get_StoneOfWater_BossAppear",
    "Get_StoneOfWater_DiscoveryStone",
    "InsideGanonCaslte_Dungeon_Escape",
    "InsideGanonCastle_Dungeon_BossAppear_2",
    "InsideTheDekuTree_BossArea_Warp",
    "SageOfFire_BossAppear",
    "SageOfSpirit_BossStart",
    "SageOfSpirit_MiddleBossStart",
    "SageOfWater_Arrival_IceCavern",
    "SageOfWater_Arrival_WaterTemple",
    "ShadowTemple_BossAppear",
    "ShadowTemple_BossArea_Warp",
    "ShadowTemple_BossRoomIn_AfterBossWin",
    // A reflected shot and a hit trigger a scripted heart drop and both shutters.
    "Talk_Deku_01_Attacked",
    "WaterTemple_DarkLink_DoorMovement",
};
static_assert(std::ranges::is_sorted(kPassages));

inline bool DungeonPassage(std::string_view name) {
    return std::ranges::binary_search(kPassages, name);
}

}  // namespace CoopLocalItemEvent
