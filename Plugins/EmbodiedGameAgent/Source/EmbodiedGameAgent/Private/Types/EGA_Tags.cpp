// Copyright Cooker Project. All Rights Reserved.

#include "Types/EGA_Tags.h"

namespace EGA_Tags
{
	// StateTreeEvent.EGA.*
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(StateTreeEvent_Root, "StateTreeEvent.EGA", "Root namespace for all EmbodiedGameAgent StateTree events");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(StateTreeEvent_Intent_Trade, "StateTreeEvent.EGA.Intent.Trade", "NPC intent event: open trade/barter workflow");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(StateTreeEvent_Intent_GiftItem, "StateTreeEvent.EGA.Intent.GiftItem", "NPC intent event: transfer/gift an owned item to target");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(StateTreeEvent_Intent_LeadWay, "StateTreeEvent.EGA.Intent.LeadWay", "NPC intent event: guide/lead player to a known location");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(StateTreeEvent_Intent_HostileCombat, "StateTreeEvent.EGA.Intent.HostileCombat", "NPC intent event: draw weapon and enter hostile combat");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(StateTreeEvent_Intent_Flee, "StateTreeEvent.EGA.Intent.Flee", "NPC intent event: flee scene in panic");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(StateTreeEvent_Intent_AlertGuard, "StateTreeEvent.EGA.Intent.AlertGuard", "NPC intent event: summon or report crime to nearby guards");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(StateTreeEvent_Intent_Dismiss, "StateTreeEvent.EGA.Intent.Dismiss", "NPC intent event: refuse conversation and dismiss player");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(StateTreeEvent_Intent_MoveTo, "StateTreeEvent.EGA.Intent.MoveTo", "NPC intent event: walk, run, or sneak to a named actor, prop, or location");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(StateTreeEvent_Intent_UseSmartObject, "StateTreeEvent.EGA.Intent.UseSmartObject", "NPC intent event: claim and operate a nearby SmartObject (sit, sleep, open, close, lock, unlock, work, cook, warm_up, read, stand_up)");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(StateTreeEvent_Intent_SetPosture, "StateTreeEvent.EGA.Intent.SetPosture", "NPC intent event: change embodied physical posture or play an upper-body emote");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(StateTreeEvent_Intent_TalkToNPC, "StateTreeEvent.EGA.Intent.TalkToNPC", "NPC intent event: walk to a peer NPC and initiate real multi-turn conversation or invite follow");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(StateTreeEvent_Intent_ManipulateItem, "StateTreeEvent.EGA.Intent.ManipulateItem", "NPC intent event: pickup, drop, equip, stow, consume, or give an item");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(StateTreeEvent_Intent_ObserveOrWait, "StateTreeEvent.EGA.Intent.ObserveOrWait", "NPC intent event: inspect, patrol, wait, or eavesdrop to gather fresh perception atoms");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(StateTreeEvent_Intent_Commerce, "StateTreeEvent.EGA.Intent.Commerce", "NPC intent event: contextual commerce transaction (buy, sell, haggle, borrow, hire)");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(StateTreeEvent_Intent_CrisisAction, "StateTreeEvent.EGA.Intent.CrisisAction", "NPC intent event: contextual crisis response (flee, hide, threaten, attack, restrain, alert_guard)");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(StateTreeEvent_Intent_Surrender, "StateTreeEvent.EGA.Intent.Surrender", "NPC intent event: settle active conflict after player surrender plea");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(StateTreeEvent_Intent_CollectDebt, "StateTreeEvent.EGA.Intent.CollectDebt", "NPC intent event: confront debtor over overdue tab or IOU");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(StateTreeEvent_Intent_FulfillCommitment, "StateTreeEvent.EGA.Intent.FulfillCommitment", "NPC intent event: prioritize and fulfill an active cross-day commitment");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(StateTreeEvent_Intent_RestockSupply, "StateTreeEvent.EGA.Intent.RestockSupply", "NPC intent event: walk to market or supplier to restock depleted raw materials");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(StateTreeEvent_System_IgnorePlayer, "StateTreeEvent.EGA.System.IgnorePlayer", "System enforcement event: enter temporary ignore-player cooldown");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(StateTreeEvent_ActionPlan_Execute, "StateTreeEvent.EGA.ActionPlan.Execute", "Unified thin-spine event: execute active data-driven action plan queue");

	// EGA.Interactable.*
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Interactable_Root, "EGA.Interactable", "Root namespace for unified IEGA_WorldInteractablePort semantic targets");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Interactable_CellarDoor, "EGA.Interactable.CellarDoor", "World interactable port: lockable tavern cellar door");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Interactable_WorkStation, "EGA.Interactable.WorkStation", "World interactable port: SmartObject job workstation");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Interactable_Anvil, "EGA.Interactable.Anvil", "World interactable port: blacksmith forge anvil");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Interactable_Chest, "EGA.Interactable.Chest", "World interactable port: storage chest or lockbox");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Interactable_Bed, "EGA.Interactable.Bed", "World interactable port: rest bed or cot");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Interactable_Chair, "EGA.Interactable.Chair", "World interactable port: sittable chair or bench SmartObject");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Interactable_Door, "EGA.Interactable.Door", "World interactable port: openable/closable/lockable door SmartObject");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Interactable_Workbench, "EGA.Interactable.Workbench", "World interactable port: profession-restricted craft workbench SmartObject");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Interactable_Prop, "EGA.Interactable.Prop", "World interactable port: generic SmartObject prop");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Interactable_DiningTable, "EGA.Interactable.DiningTable", "World interactable port: dining table SmartObject");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Interactable_Stove, "EGA.Interactable.Stove", "World interactable port: hearth or kitchen stove SmartObject");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Interactable_MarketStall, "EGA.Interactable.MarketStall", "World interactable port: market merchant stall SmartObject");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Interactable_FoodPickup, "EGA.Interactable.FoodPickup", "World interactable port: edible food or drink item pickup");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Interactable_Well, "EGA.Interactable.Well", "World interactable port: village square well or gathering point");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Interactable_NoticeBoard, "EGA.Interactable.NoticeBoard", "World interactable port: public town notice and bounty board");

	// EGA.Verb.*
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Verb_LethalAttack, "EGA.Verb.LethalAttack", "Observed physical verb: lethal violence/murder");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Verb_NonLethalAttack, "EGA.Verb.NonLethalAttack", "Observed physical verb: non-lethal assault/brawl");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Verb_Steal, "EGA.Verb.Steal", "Observed physical verb: pickpocketing or theft");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Verb_DrawWeapon, "EGA.Verb.DrawWeapon", "Observed physical verb: brandishing or drawing a weapon");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Verb_Gift, "EGA.Verb.Gift", "Observed physical verb: gifting an item or coin");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Verb_Sneak, "EGA.Verb.Sneak", "Observed physical verb: crouching/sneaking suspiciously");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Verb_Lockpick, "EGA.Verb.Lockpick", "Observed physical verb: picking a lock or trespassing");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Verb_PresentEvidence, "EGA.Verb.PresentEvidence", "Observed physical verb: holding up physical evidence for inspection");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Verb_BreachCommitment, "EGA.Verb.BreachCommitment", "Observed social verb: broke a cross-day commitment or contract");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Verb_FulfillCommitment, "EGA.Verb.FulfillCommitment", "Observed social verb: fulfilled a cross-day commitment or delivery");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Verb_RudeWalkAway, "EGA.Verb.RudeWalkAway", "Observed social verb: walked away rudely mid-warning or debt confrontation");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Verb_UnpaidDebt, "EGA.Verb.UnpaidDebt", "Observed economic verb: failed to repay overdue tavern tab or debt");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Verb_SurrenderPlea, "EGA.Verb.SurrenderPlea", "Observed conflict verb: surrendered and paid fine during conflict");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Verb_Murder, "EGA.Verb.Murder", "Observed capital verb: permanently killed a named villager");

	// EGA.State.* & EGA.World.*
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_CorpseViolent, "EGA.State.CorpseViolent", "Entity state: violently slain corpse");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_WeaponDrawn, "EGA.State.WeaponDrawn", "Entity state: weapon currently drawn");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Bloodstained, "EGA.State.Bloodstained", "Entity state: clothing or weapon stained with blood");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Panicked, "EGA.State.Panicked", "Entity state: visibly panicked or terrified");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Disguised, "EGA.State.Disguised", "Entity state: wearing active disguise");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Bankrupt, "EGA.State.Bankrupt", "Persona evolution state: NPC suffered bankruptcy");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Bereaved, "EGA.State.Bereaved", "Persona evolution state: NPC lost a close relative or ally");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_KnockedOut, "EGA.State.KnockedOut", "Combat state: temporarily knocked unconscious after non-lethal L2 brawl");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_PermanentlyDead, "EGA.State.PermanentlyDead", "Combat state: permanently killed after lethal L3 combat");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_InCombat, "EGA.State.InCombat", "Combat state: actively engaged in combat (LLM inference suspended)");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_BusyWorking, "EGA.State.BusyWorking", "Activity state: actively focused on crafting, cooking, or stall service");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_ShopClosed, "EGA.State.ShopClosed", "Economy state: shop or workstation permanently halted");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(World_MartialLaw, "EGA.World.MartialLaw", "World situation broadcast: town under martial law lockdown");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(World_Festival, "EGA.World.Festival", "World situation broadcast: town celebrating festival");

	// EGA.Appearance.*
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Appearance_ScarLeftFace, "EGA.Appearance.ScarLeftFace", "Observable appearance trait: prominent scar on left cheek");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Appearance_RedCloak, "EGA.Appearance.RedCloak", "Observable appearance trait: crimson cloak");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Appearance_MaskHood, "EGA.Appearance.MaskHood", "Observable appearance trait: face-concealing mask and hood");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Appearance_BloodyArmor, "EGA.Appearance.BloodyArmor", "Observable appearance trait: blood-soaked armor");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Appearance_NobleAttire, "EGA.Appearance.NobleAttire", "Observable appearance trait: fine noble attire");

	// EGA.Location.*
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Location_Tavern, "EGA.Location.Tavern", "Geographic location: tavern interior");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Location_AlleyBack, "EGA.Location.AlleyBack", "Geographic location: secluded back alley");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Location_Blacksmith, "EGA.Location.Blacksmith", "Geographic location: blacksmith forge");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Location_TownSquare, "EGA.Location.TownSquare", "Geographic location: central town square");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Location_GuardPost, "EGA.Location.GuardPost", "Geographic location: town guard post/barracks");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Location_SmartObjectCourtyard, "EGA.Location.SmartObjectCourtyard", "Geographic location: Zone 6 SmartObject embodied courtyard");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Location_Market, "EGA.Location.Market", "Geographic location: village market stalls");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Location_HomeCottage, "EGA.Location.HomeCottage", "Geographic location: residential cottage and beds");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Location_Bakery, "EGA.Location.Bakery", "Geographic location: hearth kitchen and bakery");

	// EGA.Knowledge.*
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Knowledge_Public, "EGA.Knowledge.Public", "Knowledge permission: common public town knowledge");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Knowledge_TavernStaff, "EGA.Knowledge.TavernStaff", "Knowledge permission: private tavern staff operations and cellar info");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Knowledge_TownGuard, "EGA.Knowledge.TownGuard", "Knowledge permission: confidential guard patrol and case files");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Knowledge_Underworld, "EGA.Knowledge.Underworld", "Knowledge permission: criminal underworld and smuggling routes");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Knowledge_MurderClue, "EGA.Knowledge.MurderClue", "Knowledge permission: insider murder investigation clue");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Knowledge_MasterCraftsman, "EGA.Knowledge.MasterCraftsman", "Knowledge/profession permission: certified master craftsman authorized to operate specialized workbenches");

	// EGA.Skill.*
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Skill_Bartender, "EGA.Skill.Bartender", "Mountable progressive skill: tavern bartending and drink trade");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Skill_Blacksmith, "EGA.Skill.Blacksmith", "Mountable progressive skill: forging and weapon repair");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Skill_GuardInterrogation, "EGA.Skill.GuardInterrogation", "Mountable progressive skill: checkpoint inspection and suspect interrogation");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Skill_MerchantHaggle, "EGA.Skill.MerchantHaggle", "Mountable progressive skill: merchant price haggling");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Skill_UniversalEmbodied, "EGA.Skill.UniversalEmbodied", "Universal human embodied MCP skill: core 6 permanent primitives (MoveTo, UseSmartObject, SetPostureOrEmote, TalkToNPC, ManipulateItem, ObserveOrWait)");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Skill_Commerce, "EGA.Skill.Commerce", "Contextual hot-mounted skill: TradeOrTransact (buy, sell, haggle, borrow, hire)");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Skill_CrisisResponse, "EGA.Skill.CrisisResponse", "Contextual hot-mounted skill: CrisisAction (flee, hide, threaten, attack, restrain, alert_guard)");

	// EGA.Goal.*
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Goal_Idle, "EGA.Goal.Idle", "Autonomous tomorrow goal: normal daily routine");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Goal_ReportCrime, "EGA.Goal.ReportCrime", "Autonomous tomorrow goal: report witnessed crime to authorities");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Goal_SeekRevenge, "EGA.Goal.SeekRevenge", "Autonomous tomorrow goal: ambush or seek retaliation against offender");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Goal_HideEvidence, "EGA.Goal.HideEvidence", "Autonomous tomorrow goal: conceal or dispose of incriminating evidence");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Goal_RestockGoods, "EGA.Goal.RestockGoods", "Autonomous tomorrow goal: restock depleted shop inventory");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Goal_EatFood, "EGA.Goal.EatFood", "Autonomous life goal: acquire and eat food to restore hunger");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Goal_SleepRest, "EGA.Goal.SleepRest", "Autonomous life goal: find a bed or seat to recover energy");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Goal_Socialize, "EGA.Goal.Socialize", "Autonomous life goal: seek a peer villager for multi-turn conversation");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Goal_WorkShift, "EGA.Goal.WorkShift", "Autonomous life goal: tend assigned trade workstation");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Goal_CollectDebt, "EGA.Goal.CollectDebt", "Autonomous life goal: confront debtor over overdue tab");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Goal_FulfillCommitment, "EGA.Goal.FulfillCommitment", "Autonomous life goal: complete active cross-day commitment before due deadline");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Goal_BuySupplies, "EGA.Goal.BuySupplies", "Autonomous life goal: travel to market to purchase depleted raw supplies");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Goal_ReportMurder, "EGA.Goal.ReportMurder", "Autonomous life goal: report lethal attack or murder to town guard");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Goal_NoticeBoard, "EGA.Goal.NoticeBoard", "Autonomous life goal: inspect or post commissions/bounties at a public notice board");

	// EGA.AnimStyle.*
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(AnimStyle_Archetype_Root, "EGA.AnimStyle.Archetype", "Static character archetype locomotion style axis");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(AnimStyle_Archetype_Civilian, "EGA.AnimStyle.Archetype.Civilian", "Archetype style: everyday townsfolk civilian");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(AnimStyle_Archetype_Drunkard, "EGA.AnimStyle.Archetype.Drunkard", "Archetype style: swaying tipsy drunkard");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(AnimStyle_Archetype_Noble, "EGA.AnimStyle.Archetype.Noble", "Archetype style: upright poised noble");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(AnimStyle_Archetype_Elder, "EGA.AnimStyle.Archetype.Elder", "Archetype style: measured stooped elder");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(AnimStyle_Archetype_TownGuard, "EGA.AnimStyle.Archetype.TownGuard", "Archetype style: disciplined armored town guard");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(AnimStyle_Archetype_Blacksmith, "EGA.AnimStyle.Archetype.Blacksmith", "Archetype style: heavy-shouldered craftsman blacksmith");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(AnimStyle_Archetype_Merchant, "EGA.AnimStyle.Archetype.Merchant", "Archetype style: brisk gesturing merchant");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(AnimStyle_Archetype_Innkeeper, "EGA.AnimStyle.Archetype.Innkeeper", "Archetype style: welcoming bustling innkeeper");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(AnimStyle_Mood_Root, "EGA.AnimStyle.Mood", "Dynamic 12-emotion locomotion and posture style axis");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(AnimStyle_Mood_Neutral, "EGA.AnimStyle.Mood.Neutral", "Mood style: Neutral");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(AnimStyle_Mood_Joy, "EGA.AnimStyle.Mood.Joy", "Mood style: Joy");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(AnimStyle_Mood_Anger, "EGA.AnimStyle.Mood.Anger", "Mood style: Anger");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(AnimStyle_Mood_Sadness, "EGA.AnimStyle.Mood.Sadness", "Mood style: Sadness");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(AnimStyle_Mood_Fear, "EGA.AnimStyle.Mood.Fear", "Mood style: Fear");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(AnimStyle_Mood_Disgust, "EGA.AnimStyle.Mood.Disgust", "Mood style: Disgust");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(AnimStyle_Mood_Surprise, "EGA.AnimStyle.Mood.Surprise", "Mood style: Surprise");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(AnimStyle_Mood_Contempt, "EGA.AnimStyle.Mood.Contempt", "Mood style: Contempt");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(AnimStyle_Mood_Suspicion, "EGA.AnimStyle.Mood.Suspicion", "Mood style: Suspicion");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(AnimStyle_Mood_Guilt, "EGA.AnimStyle.Mood.Guilt", "Mood style: Guilt");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(AnimStyle_Mood_Respect, "EGA.AnimStyle.Mood.Respect", "Mood style: Respect");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(AnimStyle_Mood_Amusement, "EGA.AnimStyle.Mood.Amusement", "Mood style: Amusement");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(AnimStyle_State_Root, "EGA.AnimStyle.State", "Physical & carrying state overlays for locomotion style");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(AnimStyle_State_Fatigued, "EGA.AnimStyle.State.Fatigued", "State overlay: physically fatigued");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(AnimStyle_State_Injured, "EGA.AnimStyle.State.Injured", "State overlay: limping or injured");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(AnimStyle_State_Armed, "EGA.AnimStyle.State.Armed", "State overlay: holding/brandishing weapon");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(AnimStyle_State_Carrying, "EGA.AnimStyle.State.Carrying", "State overlay: carrying item or prop");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(AnimStyle_State_Sneaking, "EGA.AnimStyle.State.Sneaking", "State overlay: cautious stealth sneak gait");
}
