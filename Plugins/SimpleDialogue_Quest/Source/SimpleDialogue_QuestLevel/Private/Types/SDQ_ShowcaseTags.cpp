// Copyright @Xilan

#include "Types/SDQ_ShowcaseTags.h"

namespace SDQ_ShowcaseTags
{
	// ---- NPC 独立身份标签 ----
	UE_DEFINE_GAMEPLAY_TAG(NPC_DistanceGuard, "NPC.Showcase.DistanceGuard");
	UE_DEFINE_GAMEPLAY_TAG(NPC_Emily, "NPC.Showcase.Emily");
	UE_DEFINE_GAMEPLAY_TAG(NPC_BugCatcher, "NPC.Showcase.BugCatcher");
	UE_DEFINE_GAMEPLAY_TAG(NPC_AutoSkipMaster, "NPC.Showcase.AutoSkipMaster");
	UE_DEFINE_GAMEPLAY_TAG(NPC_BardRoland, "NPC.Showcase.BardRoland");
	UE_DEFINE_GAMEPLAY_TAG(NPC_MerchantMarco, "NPC.Showcase.MerchantMarco");
	UE_DEFINE_GAMEPLAY_TAG(NPC_RangerKael, "NPC.Showcase.RangerKael");
	UE_DEFINE_GAMEPLAY_TAG(NPC_BlacksmithGrom, "NPC.Showcase.BlacksmithGrom");
	UE_DEFINE_GAMEPLAY_TAG(NPC_ApprenticeLeo, "NPC.Showcase.ApprenticeLeo");
	UE_DEFINE_GAMEPLAY_TAG(NPC_HiddenObjectiveTarget, "NPC.Showcase.HiddenObjectiveTarget");
	UE_DEFINE_GAMEPLAY_TAG(NPC_TrialMasterVera, "NPC.Showcase.TrialMasterVera");
	UE_DEFINE_GAMEPLAY_TAG(NPC_WorldCommander, "NPC.Showcase.WorldCommander");
	UE_DEFINE_GAMEPLAY_TAG(NPC_ExclusiveVIP, "NPC.Showcase.ExclusiveVIP");
	UE_DEFINE_GAMEPLAY_TAG(NPC_StreamTester, "NPC.Showcase.StreamTester");
	UE_DEFINE_GAMEPLAY_TAG(NPC_Inspector, "NPC.Showcase.Inspector");
	UE_DEFINE_GAMEPLAY_TAG(NPC_Herald, "NPC.Showcase.Herald");
	UE_DEFINE_GAMEPLAY_TAG(NPC_Sentry, "NPC.Showcase.Sentry");

	// ---- 物品标签 ----
	UE_DEFINE_GAMEPLAY_TAG(Item_IronSword, "GameItems.Showcase.IronSword");
	UE_DEFINE_GAMEPLAY_TAG(Item_FakeVoid, "GameItems.Showcase.FakeVoid");
	UE_DEFINE_GAMEPLAY_TAG(Item_IronOre, "GameItems.Showcase.IronOre");
	UE_DEFINE_GAMEPLAY_TAG(Item_LegendarySword, "GameItems.Showcase.LegendarySword");
	UE_DEFINE_GAMEPLAY_TAG(Item_WorldHonorSword, "GameItems.Showcase.WorldHonorSword");

	// ---- 地点体积标签 ----
	UE_DEFINE_GAMEPLAY_TAG(Location_PersonalForge, "Quest.Location.Showcase.PersonalForge");
	UE_DEFINE_GAMEPLAY_TAG(Location_WorldBeacon, "Quest.Location.Showcase.WorldBeacon");

	// ---- 叙事事件与目标标签 ----
	UE_DEFINE_GAMEPLAY_TAG(Event_HammerAnvil, "Event.Showcase.HammerAnvil");
	UE_DEFINE_GAMEPLAY_TAG(Event_DefeatGoblin, "Event.Showcase.DefeatGoblin");
	UE_DEFINE_GAMEPLAY_TAG(Event_DefuseBomb, "Event.Showcase.DefuseBomb");
	UE_DEFINE_GAMEPLAY_TAG(Event_HackPasscode, "Event.Showcase.HackPasscode");
	UE_DEFINE_GAMEPLAY_TAG(Event_HackCore, "Event.Showcase.HackCore");

	UE_DEFINE_GAMEPLAY_TAG(Target_Goblin, "Target.Showcase.Goblin");
	UE_DEFINE_GAMEPLAY_TAG(Target_Bomb, "Target.Showcase.Bomb");
	UE_DEFINE_GAMEPLAY_TAG(Target_PasscodePanel, "Target.Showcase.PasscodePanel");
	UE_DEFINE_GAMEPLAY_TAG(Target_ControlCore, "Target.Showcase.ControlCore");

	// ---- 任务与阶段独立标签 ----
	UE_DEFINE_GAMEPLAY_TAG(Quest_05_Prereq, "Quest.Main.Showcase.BlacksmithApproval");
	UE_DEFINE_GAMEPLAY_TAG(Quest_05_Master, "Quest.Main.Showcase.ForgeLegendarySword");
	UE_DEFINE_GAMEPLAY_TAG(Quest_05_Bug5, "Quest.Main.Showcase.Bug5TalkAgain");
	UE_DEFINE_GAMEPLAY_TAG(Quest_06_TimedTrial, "Quest.Main.Showcase.TimedBombTrial");
	UE_DEFINE_GAMEPLAY_TAG(Quest_06_Shortcut, "Quest.Main.Showcase.CoreHackShortcut");
	UE_DEFINE_GAMEPLAY_TAG(Quest_07_WorldBeacon, "Quest.Main.Showcase.WorldDefenseBeacon");

	UE_DEFINE_GAMEPLAY_TAG(Stage_05_TalkApprentice, "Quest.Stage.Showcase.TalkApprentice");
	UE_DEFINE_GAMEPLAY_TAG(Stage_05_PrepareForge, "Quest.Stage.Showcase.PrepareForge");
	UE_DEFINE_GAMEPLAY_TAG(Stage_05_HammerAnvil, "Quest.Stage.Showcase.HammerAnvil");
	UE_DEFINE_GAMEPLAY_TAG(Stage_05_DefeatGoblins, "Quest.Stage.Showcase.DefeatGoblins");
	UE_DEFINE_GAMEPLAY_TAG(Stage_05_TalkSmithAgain, "Quest.Stage.Showcase.TalkSmithAgain");
	UE_DEFINE_GAMEPLAY_TAG(Stage_06_DefuseBomb, "Quest.Stage.Showcase.DefuseBomb");
	UE_DEFINE_GAMEPLAY_TAG(Stage_06_FallbackEscape, "Quest.Stage.Showcase.FallbackEscape");
	UE_DEFINE_GAMEPLAY_TAG(Stage_06_ReachOutpost, "Quest.Stage.Showcase.ReachOutpost");
	UE_DEFINE_GAMEPLAY_TAG(Stage_06_CrackPasscode, "Quest.Stage.Showcase.CrackPasscode");
	UE_DEFINE_GAMEPLAY_TAG(Stage_06_HackCore, "Quest.Stage.Showcase.HackCore");
	UE_DEFINE_GAMEPLAY_TAG(Stage_07_ActivateBeacon, "Quest.Stage.Showcase.ActivateBeacon");

	// ---- 叙事黑板标签 ----
	UE_DEFINE_GAMEPLAY_TAG(Flag_KnowsSecret, "Narrative.Flag.KnowsSecret");
	UE_DEFINE_GAMEPLAY_TAG(Flag_AlarmTriggered, "Narrative.Flag.AlarmTriggered");
	UE_DEFINE_GAMEPLAY_TAG(Int_SecretClue, "Narrative.Int.SecretClue");
	UE_DEFINE_GAMEPLAY_TAG(Flag_WorldSaved, "Narrative.Flag.WorldSaved");
}
