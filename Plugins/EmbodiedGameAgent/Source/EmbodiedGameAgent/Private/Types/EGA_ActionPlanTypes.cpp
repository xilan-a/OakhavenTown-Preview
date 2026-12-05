// Copyright Cooker Project. All Rights Reserved.

#include "Types/EGA_ActionPlanTypes.h"

#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Solvers/EGA_SovereigntyGateSolver.h"
#include "Types/EGA_Tags.h"

namespace EGA_ActionPlanParseInternal
{
	static TSharedPtr<FJsonObject> ParseOptionalJson(const FString& RawJson)
	{
		const FString Trimmed = RawJson.TrimStartAndEnd();
		if (Trimmed.IsEmpty()) return nullptr;

		TSharedPtr<FJsonObject> RootObj;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Trimmed);
		if (!FJsonSerializer::Deserialize(Reader, RootObj) || !RootObj.IsValid()) return nullptr;
		return RootObj;
	}

	static FString ReadFirstJsonString(const TSharedPtr<FJsonObject>& Obj, std::initializer_list<const TCHAR*> Keys)
	{
		if (!Obj.IsValid()) return FString();
		for (const TCHAR* Key : Keys)
		{
			FString Value;
			if (Obj->TryGetStringField(Key, Value))
			{
				const FString Clean = Value.TrimStartAndEnd();
				if (!Clean.IsEmpty()) return Clean;
			}
		}
		return FString();
	}

	static EEGA_MovementGait ParseGaitFromString(const FString& RawGait)
	{
		const FString Lower = RawGait.TrimStartAndEnd().ToLower();
		if (Lower == TEXT("run") || Lower == TEXT("sprint") || Lower == TEXT("fast") || Lower.Contains(TEXT("跑")))
		{
			return EEGA_MovementGait::Run;
		}
		if (Lower == TEXT("sneak") || Lower == TEXT("stealth") || Lower == TEXT("creep") || Lower.Contains(TEXT("潜")) || Lower.Contains(TEXT("蹑")))
		{
			return EEGA_MovementGait::Sneak;
		}
		return EEGA_MovementGait::Walk;
	}

	static EEGA_NPCPosture ParsePostureFromString(const FString& RawPosture)
	{
		const FString Lower = RawPosture.TrimStartAndEnd().ToLower();
		if (Lower.Contains(TEXT("sit")) || Lower.Contains(TEXT("坐"))) return EEGA_NPCPosture::Sitting;
		if (Lower.Contains(TEXT("sleep")) || Lower.Contains(TEXT("lie")) || Lower.Contains(TEXT("睡")) || Lower.Contains(TEXT("躺"))) return EEGA_NPCPosture::Sleeping;
		if (Lower.Contains(TEXT("crouch")) || Lower.Contains(TEXT("sneak")) || Lower.Contains(TEXT("蹲"))) return EEGA_NPCPosture::Crouching;
		if (Lower.Contains(TEXT("work")) || Lower.Contains(TEXT("craft")) || Lower.Contains(TEXT("工"))) return EEGA_NPCPosture::Working;
		if (Lower.Contains(TEXT("lean")) || Lower.Contains(TEXT("倚")) || Lower.Contains(TEXT("靠"))) return EEGA_NPCPosture::Leaning;
		return EEGA_NPCPosture::Standing;
	}

	static EEGA_FaceEmotion ParseEmotionFromString(const FString& RawEmotion)
	{
		const FString Lower = RawEmotion.TrimStartAndEnd().ToLower();
		if (Lower == TEXT("joy") || Lower == TEXT("happy")) return EEGA_FaceEmotion::Joy;
		if (Lower == TEXT("anger") || Lower == TEXT("angry")) return EEGA_FaceEmotion::Anger;
		if (Lower == TEXT("sadness") || Lower == TEXT("sad")) return EEGA_FaceEmotion::Sadness;
		if (Lower == TEXT("fear") || Lower == TEXT("afraid")) return EEGA_FaceEmotion::Fear;
		if (Lower == TEXT("disgust")) return EEGA_FaceEmotion::Disgust;
		if (Lower == TEXT("surprise") || Lower == TEXT("surprised")) return EEGA_FaceEmotion::Surprise;
		if (Lower == TEXT("contempt")) return EEGA_FaceEmotion::Contempt;
		if (Lower == TEXT("suspicion") || Lower == TEXT("suspicious")) return EEGA_FaceEmotion::Suspicion;
		if (Lower == TEXT("guilt") || Lower == TEXT("guilty")) return EEGA_FaceEmotion::Guilt;
		if (Lower == TEXT("respect")) return EEGA_FaceEmotion::Respect;
		if (Lower == TEXT("amusement") || Lower == TEXT("amused")) return EEGA_FaceEmotion::Amusement;
		return EEGA_FaceEmotion::Neutral;
	}

	static EEGA_GestureIntent ParseGestureFromString(const FString& RawGesture)
	{
		const FString Lower = RawGesture.TrimStartAndEnd().ToLower();
		if (Lower.Contains(TEXT("point"))) return EEGA_GestureIntent::PointFinger;
		if (Lower.Contains(TEXT("shrug"))) return EEGA_GestureIntent::Shrug;
		if (Lower.Contains(TEXT("slam"))) return EEGA_GestureIntent::SlamTable;
		if (Lower.Contains(TEXT("cross"))) return EEGA_GestureIntent::CrossArms;
		if (Lower.Contains(TEXT("wave")) || Lower.Contains(TEXT("greet"))) return EEGA_GestureIntent::WaveHand;
		if (Lower.Contains(TEXT("step")) || Lower.Contains(TEXT("back"))) return EEGA_GestureIntent::StepBack;
		if (Lower.Contains(TEXT("wipe"))) return EEGA_GestureIntent::WipeCounter;
		if (Lower.Contains(TEXT("weapon"))) return EEGA_GestureIntent::ReachWeapon;
		return EEGA_GestureIntent::None;
	}

	static FGameplayTag InferSmartObjectPortTag(FName ObjectId, FName RequestedAction)
	{
		const FString IdLower = ObjectId.ToString().ToLower();
		const FString ActLower = RequestedAction.ToString().ToLower();
		if (IdLower.Contains(TEXT("chair")) || IdLower.Contains(TEXT("bench")) || IdLower.Contains(TEXT("stool")) || ActLower == TEXT("sit"))
		{
			return EGA_Tags::Interactable_Chair;
		}
		if (IdLower.Contains(TEXT("bed")) || IdLower.Contains(TEXT("cot")) || ActLower == TEXT("sleep"))
		{
			return EGA_Tags::Interactable_Bed;
		}
		if (IdLower.Contains(TEXT("stove")) || IdLower.Contains(TEXT("hearth")) || IdLower.Contains(TEXT("oven")) || ActLower == TEXT("cook") || ActLower == TEXT("warm_up"))
		{
			return EGA_Tags::Interactable_Stove;
		}
		if (IdLower.Contains(TEXT("dining")) || IdLower.Contains(TEXT("table")))
		{
			return EGA_Tags::Interactable_DiningTable;
		}
		if (IdLower.Contains(TEXT("stall")) || IdLower.Contains(TEXT("market")))
		{
			return EGA_Tags::Interactable_MarketStall;
		}
		if (IdLower.Contains(TEXT("well")) || IdLower.Contains(TEXT("fountain")))
		{
			return EGA_Tags::Interactable_Well;
		}
		if (IdLower.Contains(TEXT("food")) || IdLower.Contains(TEXT("bread")) || IdLower.Contains(TEXT("apple")) || IdLower.Contains(TEXT("mug")))
		{
			return EGA_Tags::Interactable_FoodPickup;
		}
		if (IdLower.Contains(TEXT("cellar")))
		{
			return EGA_Tags::Interactable_CellarDoor;
		}
		if (IdLower.Contains(TEXT("door")) || IdLower.Contains(TEXT("gate")) || ActLower == TEXT("open") || ActLower == TEXT("close") || ActLower == TEXT("lock") || ActLower == TEXT("unlock"))
		{
			return EGA_Tags::Interactable_Door;
		}
		if (IdLower.Contains(TEXT("workbench")) || IdLower.Contains(TEXT("craft")) || ActLower == TEXT("work") || ActLower == TEXT("craft"))
		{
			return EGA_Tags::Interactable_Workbench;
		}
		if (IdLower.Contains(TEXT("anvil")))
		{
			return EGA_Tags::Interactable_Anvil;
		}
		return EGA_Tags::Interactable_Root;
	}

	static bool IsStandUpOrReleaseAction(FName ActionName)
	{
		const FString Lower = ActionName.ToString().TrimStartAndEnd().ToLower();
		return Lower == TEXT("stand")
			|| Lower == TEXT("stand_up")
			|| Lower == TEXT("standup")
			|| Lower == TEXT("leave")
			|| Lower == TEXT("release")
			|| Lower == TEXT("get_up");
	}
}

FEGA_ActionStep FEGA_ActionPlanBuilder::MakeResolveStep(
	EEGA_ActionTargetSelector Selector,
	FGameplayTag PortTag,
	FGameplayTag LocationTag,
	FName TargetActorId,
	float SearchRadiusCm,
	float FleeDistanceCm,
	bool bOptional)
{
	FEGA_ActionStep Step;
	Step.StepType = EEGA_ActionStepType::ResolveTarget;
	Step.TargetSelector = Selector;
	Step.TargetPortTag = PortTag;
	Step.TargetLocationTag = LocationTag;
	Step.TargetActorId = TargetActorId;
	Step.SearchRadiusCm = FMath::Max(100.0f, SearchRadiusCm);
	Step.FleeDistanceCm = FMath::Max(100.0f, FleeDistanceCm);
	Step.bOptionalStep = bOptional;
	return Step;
}

FEGA_ActionStep FEGA_ActionPlanBuilder::MakeMoveToStep(
	float AcceptableRadiusCm,
	bool bAllowPartialPath,
	bool bTrackMovingGoal,
	bool bOptional)
{
	FEGA_ActionStep Step;
	Step.StepType = EEGA_ActionStepType::MoveTo;
	Step.AcceptableRadiusCm = FMath::Max(10.0f, AcceptableRadiusCm);
	Step.bAllowPartialPath = bAllowPartialPath;
	Step.bTrackMovingGoal = bTrackMovingGoal;
	Step.bOptionalStep = bOptional;
	Step.FallbackFailureReason = TEXT("TargetUnreachableOrBlocked");
	return Step;
}

FEGA_ActionStep FEGA_ActionPlanBuilder::MakeInteractPortStep(
	FGameplayTag PortTag,
	float MaxInteractDistanceCm,
	bool bProactiveSpeakOnFailure,
	const FString& FallbackReason)
{
	FEGA_ActionStep Step;
	Step.StepType = EEGA_ActionStepType::InteractPort;
	Step.TargetSelector = EEGA_ActionTargetSelector::InteractablePortTag;
	Step.TargetPortTag = PortTag;
	Step.MaxInteractDistanceCm = FMath::Max(0.0f, MaxInteractDistanceCm);
	Step.bProactiveSpeakOnFailure = bProactiveSpeakOnFailure;
	Step.FallbackFailureReason = FallbackReason;
	return Step;
}

FEGA_ActionStep FEGA_ActionPlanBuilder::MakeEmoteStep(
	EEGA_FaceEmotion Emotion,
	EEGA_MicroLeakEmotion Leak,
	EEGA_GestureIntent Gesture,
	bool bPanickedTag)
{
	FEGA_ActionStep Step;
	Step.StepType = EEGA_ActionStepType::PlayEmoteOrMontage;
	Step.FaceEmotion = Emotion;
	Step.LeakEmotion = Leak;
	Step.Gesture = Gesture;
	Step.bApplyPanickedStateTag = bPanickedTag;
	return Step;
}

FEGA_ActionStep FEGA_ActionPlanBuilder::MakeCommitInventoryStep(bool bProactiveSpeakOnFailure)
{
	FEGA_ActionStep Step;
	Step.StepType = EEGA_ActionStepType::CommitInventoryOrTrade;
	Step.bProactiveSpeakOnFailure = bProactiveSpeakOnFailure;
	Step.FallbackFailureReason = TEXT("Item_Not_In_NPC_Inventory");
	return Step;
}

FEGA_ActionStep FEGA_ActionPlanBuilder::MakePropagateGossipStep(bool bAlertGuardMartialLaw)
{
	FEGA_ActionStep Step;
	Step.StepType = EEGA_ActionStepType::PropagateGossipOrAlert;
	Step.bAlertGuardMartialLaw = bAlertGuardMartialLaw;
	return Step;
}

FEGA_ActionStep FEGA_ActionPlanBuilder::MakeWaitStep(float DurationSeconds)
{
	FEGA_ActionStep Step;
	Step.StepType = EEGA_ActionStepType::WaitOrHold;
	Step.DurationSeconds = FMath::Max(0.0f, DurationSeconds);
	return Step;
}

FEGA_ActionStep FEGA_ActionPlanBuilder::MakeEngageCombatStep()
{
	FEGA_ActionStep Step;
	Step.StepType = EEGA_ActionStepType::EngageCombat;
	return Step;
}

FEGA_ActionStep FEGA_ActionPlanBuilder::MakeCompleteTomorrowGoalStep()
{
	FEGA_ActionStep Step;
	Step.StepType = EEGA_ActionStepType::CompleteTomorrowGoal;
	return Step;
}

FEGA_ActionStep FEGA_ActionPlanBuilder::MakeClaimAndUseSmartObjectStep(
	FName RequestedAction,
	FGameplayTag PortTag,
	FName TargetObjectId,
	float MaxInteractDistanceCm,
	float DurationSeconds,
	bool bProactiveSpeakOnFailure)
{
	FEGA_ActionStep Step;
	Step.StepType = EEGA_ActionStepType::ClaimAndUseSmartObject;
	Step.TargetSelector = EEGA_ActionTargetSelector::SmartObjectByIdOrTag;
	Step.TargetPortTag = PortTag;
	Step.TargetActorId = TargetObjectId;
	Step.RequestedSmartObjectAction = RequestedAction;
	Step.MaxInteractDistanceCm = FMath::Max(0.0f, MaxInteractDistanceCm);
	Step.DurationSeconds = FMath::Max(0.0f, DurationSeconds);
	Step.bProactiveSpeakOnFailure = bProactiveSpeakOnFailure;
	Step.FallbackFailureReason = TEXT("SmartObject_Interaction_Failed");
	return Step;
}

FEGA_ActionStep FEGA_ActionPlanBuilder::MakeReleaseSmartObjectStep()
{
	FEGA_ActionStep Step;
	Step.StepType = EEGA_ActionStepType::ReleaseSmartObject;
	Step.bOptionalStep = true;
	return Step;
}

FEGA_ActionStep FEGA_ActionPlanBuilder::MakeSetPostureStep(
	EEGA_NPCPosture TargetPosture,
	EEGA_FaceEmotion Emotion,
	EEGA_GestureIntent Gesture)
{
	FEGA_ActionStep Step;
	Step.StepType = EEGA_ActionStepType::SetPosture;
	Step.TargetPosture = TargetPosture;
	Step.FaceEmotion = Emotion;
	Step.Gesture = Gesture;
	return Step;
}

FEGA_ActionStep FEGA_ActionPlanBuilder::MakeSpeakToPeerNPCStep(
	const FString& TopicOrLine,
	FName TalkMode,
	int32 MaxDialogueTurns)
{
	FEGA_ActionStep Step;
	Step.StepType = EEGA_ActionStepType::SpeakToPeerNPC;
	Step.SpokenMessageOrTopic = TopicOrLine.TrimStartAndEnd();
	Step.TalkMode = TalkMode.IsNone() ? FName(TEXT("chat")) : TalkMode;
	Step.MaxDialogueTurns = FMath::Clamp(MaxDialogueTurns, 1, 6);
	Step.bProactiveSpeakOnFailure = true;
	Step.FallbackFailureReason = TEXT("Peer_NPC_Not_Found");
	return Step;
}

FEGA_ActionStep FEGA_ActionPlanBuilder::MakeManipulateItemStep(
	FName ItemActionVerb,
	FName ItemId,
	FName OptionalTargetActorId)
{
	FEGA_ActionStep Step;
	Step.StepType = EEGA_ActionStepType::ManipulateItem;
	Step.ItemActionVerb = ItemActionVerb.IsNone() ? FName(TEXT("consume")) : ItemActionVerb;
	Step.ItemId = ItemId;
	Step.TargetActorId = OptionalTargetActorId;
	Step.bProactiveSpeakOnFailure = true;
	Step.FallbackFailureReason = TEXT("Item_Manipulation_Failed");
	return Step;
}

FEGA_ActionStep FEGA_ActionPlanBuilder::MakeObserveOrWaitStep(
	FName ObserveMode,
	FName OptionalTargetId,
	float DurationSeconds)
{
	FEGA_ActionStep Step;
	Step.StepType = EEGA_ActionStepType::ObserveOrWait;
	Step.ObserveMode = ObserveMode.IsNone() ? FName(TEXT("wait")) : ObserveMode;
	Step.TargetActorId = OptionalTargetId;
	Step.DurationSeconds = FMath::Clamp(DurationSeconds, 0.5f, 30.0f);
	return Step;
}

TArray<FEGA_ActionStep> FEGA_ActionPlanBuilder::BuildUniversalMoveToSteps(
	FName TargetId,
	FGameplayTag TargetLocationTag,
	EEGA_MovementGait Gait,
	FGameplayTag OptionalStyleHintTag)
{
	FEGA_ActionStep MoveStep = MakeMoveToStep(135.0f, /*bAllowPartialPath=*/true, /*bTrackMovingGoal=*/false);
	MoveStep.bOverrideMovementGait = true;
	MoveStep.MovementGait = Gait;
	MoveStep.StyleHintTag = OptionalStyleHintTag;

	return {
		MakeReleaseSmartObjectStep(),
		MakeSetPostureStep(Gait == EEGA_MovementGait::Sneak ? EEGA_NPCPosture::Crouching : EEGA_NPCPosture::Standing),
		MakeResolveStep(
			EEGA_ActionTargetSelector::NamedActorOrLocation,
			FGameplayTag(),
			TargetLocationTag,
			TargetId,
			5500.0f),
		MoveStep
	};
}

TArray<FEGA_ActionStep> FEGA_ActionPlanBuilder::BuildUniversalSmartObjectSteps(
	FName ObjectId,
	FGameplayTag PortTag,
	FName RequestedAction,
	EEGA_MovementGait Gait,
	float DurationSeconds)
{
	if (EGA_ActionPlanParseInternal::IsStandUpOrReleaseAction(RequestedAction))
	{
		return {
			MakeReleaseSmartObjectStep(),
			MakeSetPostureStep(EEGA_NPCPosture::Standing)
		};
	}

	const FGameplayTag EffectivePortTag = PortTag.IsValid()
		? PortTag
		: EGA_ActionPlanParseInternal::InferSmartObjectPortTag(ObjectId, RequestedAction);

	FEGA_ActionStep MoveStep = MakeMoveToStep(130.0f, /*bAllowPartialPath=*/true, /*bTrackMovingGoal=*/false);
	MoveStep.bOverrideMovementGait = true;
	MoveStep.MovementGait = Gait;

	return {
		MakeResolveStep(
			EEGA_ActionTargetSelector::SmartObjectByIdOrTag,
			EffectivePortTag,
			FGameplayTag(),
			ObjectId,
			4500.0f),
		MoveStep,
		MakeClaimAndUseSmartObjectStep(
			RequestedAction,
			EffectivePortTag,
			ObjectId,
			380.0f,
			DurationSeconds,
			/*bProactiveSpeakOnFailure=*/true)
	};
}

TArray<FEGA_ActionStep> FEGA_ActionPlanBuilder::BuildSetPostureSteps(
	EEGA_NPCPosture TargetPosture,
	EEGA_FaceEmotion Emotion,
	EEGA_GestureIntent Gesture,
	float HoldDurationSeconds)
{
	TArray<FEGA_ActionStep> Steps;
	if (TargetPosture == EEGA_NPCPosture::Standing || TargetPosture == EEGA_NPCPosture::Crouching)
	{
		Steps.Add(MakeReleaseSmartObjectStep());
	}
	Steps.Add(MakeSetPostureStep(TargetPosture, Emotion, Gesture));
	if (HoldDurationSeconds > 0.1f)
	{
		Steps.Add(MakeWaitStep(FMath::Clamp(HoldDurationSeconds, 0.2f, 20.0f)));
	}
	return Steps;
}

TArray<FEGA_ActionStep> FEGA_ActionPlanBuilder::BuildTalkToNPCSteps(
	FName PeerNPCId,
	const FString& TopicOrLine,
	EEGA_MovementGait Gait,
	FName TalkMode,
	int32 MaxDialogueTurns)
{
	FEGA_ActionStep MoveStep = MakeMoveToStep(180.0f, /*bAllowPartialPath=*/true, /*bTrackMovingGoal=*/true);
	MoveStep.bOverrideMovementGait = true;
	MoveStep.MovementGait = Gait;

	return {
		MakeReleaseSmartObjectStep(),
		MakeSetPostureStep(EEGA_NPCPosture::Standing),
		MakeResolveStep(
			PeerNPCId.IsNone() ? EEGA_ActionTargetSelector::GossipPeerNPC : EEGA_ActionTargetSelector::NamedActorOrLocation,
			FGameplayTag(),
			FGameplayTag(),
			PeerNPCId,
			4500.0f),
		MoveStep,
		MakeSpeakToPeerNPCStep(TopicOrLine, TalkMode, MaxDialogueTurns)
	};
}

TArray<FEGA_ActionStep> FEGA_ActionPlanBuilder::BuildManipulateItemSteps(
	FName ItemActionVerb,
	FName ItemId,
	FName OptionalTargetId,
	EEGA_MovementGait Gait)
{
	const FString VerbLower = ItemActionVerb.ToString().TrimStartAndEnd().ToLower();
	TArray<FEGA_ActionStep> Steps;
	if (VerbLower == TEXT("pickup") || VerbLower == TEXT("give"))
	{
		const FName ResolveName = !OptionalTargetId.IsNone() ? OptionalTargetId : ItemId;
		if (!ResolveName.IsNone())
		{
			Steps.Add(MakeResolveStep(
				VerbLower == TEXT("pickup") ? EEGA_ActionTargetSelector::SmartObjectByIdOrTag : EEGA_ActionTargetSelector::NamedActorOrLocation,
				VerbLower == TEXT("pickup") ? EGA_Tags::Interactable_FoodPickup : FGameplayTag(),
				FGameplayTag(),
				ResolveName,
				3500.0f,
				1100.0f,
				/*bOptional=*/true));
			FEGA_ActionStep MoveStep = MakeMoveToStep(150.0f, true, false, /*bOptional=*/true);
			MoveStep.bOverrideMovementGait = true;
			MoveStep.MovementGait = Gait;
			Steps.Add(MoveStep);
		}
	}
	Steps.Add(MakeManipulateItemStep(ItemActionVerb, ItemId, OptionalTargetId));
	return Steps;
}

TArray<FEGA_ActionStep> FEGA_ActionPlanBuilder::BuildObserveOrWaitSteps(
	FName ObserveMode,
	FName OptionalTargetId,
	float DurationSeconds,
	EEGA_MovementGait Gait)
{
	TArray<FEGA_ActionStep> Steps;
	if (!OptionalTargetId.IsNone())
	{
		Steps.Add(MakeResolveStep(
			EEGA_ActionTargetSelector::NamedActorOrLocation,
			FGameplayTag(),
			FGameplayTag(),
			OptionalTargetId,
			4500.0f,
			1100.0f,
			/*bOptional=*/true));
		const FString ModeLower = ObserveMode.ToString().ToLower();
		const float AcceptRadius = (ModeLower == TEXT("eavesdrop")) ? 320.0f : 180.0f;
		FEGA_ActionStep MoveStep = MakeMoveToStep(AcceptRadius, true, false, /*bOptional=*/true);
		MoveStep.bOverrideMovementGait = true;
		MoveStep.MovementGait = (ModeLower == TEXT("eavesdrop")) ? EEGA_MovementGait::Sneak : Gait;
		Steps.Add(MoveStep);
	}
	Steps.Add(MakeObserveOrWaitStep(ObserveMode, OptionalTargetId, DurationSeconds));
	return Steps;
}

TArray<FEGA_ActionStep> FEGA_ActionPlanBuilder::BuildCommerceSteps(
	FName CommerceAction,
	FName TargetId,
	int32 Quantity)
{
	TArray<FEGA_ActionStep> Steps;
	if (!TargetId.IsNone())
	{
		Steps.Add(MakeResolveStep(
			EEGA_ActionTargetSelector::NamedActorOrLocation,
			EGA_Tags::Interactable_MarketStall,
			FGameplayTag(),
			TargetId,
			4500.0f,
			1100.0f,
			/*bOptional=*/true));
		Steps.Add(MakeMoveToStep(180.0f, true, false, /*bOptional=*/true));
	}
	Steps.Add(MakeEmoteStep(EEGA_FaceEmotion::Joy, EEGA_MicroLeakEmotion::None, EEGA_GestureIntent::WaveHand));
	Steps.Add(MakeCommitInventoryStep(/*bProactiveSpeakOnFailure=*/true));
	return Steps;
}

TArray<FEGA_ActionStep> FEGA_ActionPlanBuilder::BuildCrisisActionSteps(
	FName CrisisAction,
	FName TargetId)
{
	const FString ActionLower = CrisisAction.ToString().TrimStartAndEnd().ToLower();
	if (ActionLower == TEXT("flee") || ActionLower == TEXT("hide"))
	{
		return BuildFleeSteps();
	}
	if (ActionLower == TEXT("alert_guard"))
	{
		return BuildAlertGuardSteps();
	}
	if (ActionLower == TEXT("attack") || ActionLower == TEXT("restrain"))
	{
		return BuildCombatSteps();
	}
	return {
		MakeEmoteStep(EEGA_FaceEmotion::Anger, EEGA_MicroLeakEmotion::None, EEGA_GestureIntent::ReachWeapon),
		MakeWaitStep(2.0f)
	};
}

TArray<FEGA_ActionStep> FEGA_ActionPlanBuilder::BuildFetchCellarAleSteps()
{
	return {
		MakeResolveStep(
			EEGA_ActionTargetSelector::InteractablePortTag,
			EGA_Tags::Interactable_CellarDoor,
			FGameplayTag(),
			NAME_None,
			3500.0f),
		MakeMoveToStep(115.0f, /*bAllowPartialPath=*/false, /*bTrackMovingGoal=*/false),
		MakeInteractPortStep(
			EGA_Tags::Interactable_CellarDoor,
			360.0f,
			/*bProactiveSpeakOnFailure=*/true,
			TEXT("Cellar_Door_Locked")),
		MakeResolveStep(
			EEGA_ActionTargetSelector::AssignedWorkStation,
			FGameplayTag(),
			FGameplayTag(),
			NAME_None,
			6000.0f,
			1100.0f,
			/*bOptional=*/true),
		MakeMoveToStep(125.0f, /*bAllowPartialPath=*/true, /*bTrackMovingGoal=*/false, /*bOptional=*/true),
		MakeEmoteStep(EEGA_FaceEmotion::Joy, EEGA_MicroLeakEmotion::None, EEGA_GestureIntent::WaveHand)
	};
}

TArray<FEGA_ActionStep> FEGA_ActionPlanBuilder::BuildServeDrinkSteps()
{
	return {
		MakeEmoteStep(EEGA_FaceEmotion::Joy, EEGA_MicroLeakEmotion::None, EEGA_GestureIntent::WaveHand),
		MakeCommitInventoryStep(/*bProactiveSpeakOnFailure=*/true)
	};
}

TArray<FEGA_ActionStep> FEGA_ActionPlanBuilder::BuildSocialTradeOrGiftSteps()
{
	return {
		MakeEmoteStep(EEGA_FaceEmotion::Joy, EEGA_MicroLeakEmotion::None, EEGA_GestureIntent::WaveHand)
	};
}

TArray<FEGA_ActionStep> FEGA_ActionPlanBuilder::BuildAlertGuardSteps()
{
	return {
		MakeResolveStep(EEGA_ActionTargetSelector::NearestGuard, FGameplayTag(), FGameplayTag(), NAME_None, 4000.0f),
		MakeMoveToStep(150.0f, /*bAllowPartialPath=*/true, /*bTrackMovingGoal=*/true),
		MakeEmoteStep(EEGA_FaceEmotion::Surprise, EEGA_MicroLeakEmotion::FearFlash, EEGA_GestureIntent::PointFinger),
		MakePropagateGossipStep(/*bAlertGuardMartialLaw=*/true)
	};
}

TArray<FEGA_ActionStep> FEGA_ActionPlanBuilder::BuildFleeSteps()
{
	return {
		MakeResolveStep(EEGA_ActionTargetSelector::FleeAwayFromThreat, FGameplayTag(), FGameplayTag(), NAME_None, 2400.0f, 1100.0f),
		MakeMoveToStep(120.0f, /*bAllowPartialPath=*/true, /*bTrackMovingGoal=*/false, /*bOptional=*/true),
		MakeEmoteStep(EEGA_FaceEmotion::Fear, EEGA_MicroLeakEmotion::Panic, EEGA_GestureIntent::StepBack, /*bPanickedTag=*/true),
		MakeWaitStep(3.0f)
	};
}

TArray<FEGA_ActionStep> FEGA_ActionPlanBuilder::BuildCombatSteps()
{
	return {
		MakeEngageCombatStep(),
		MakeWaitStep(2.0f)
	};
}

TArray<FEGA_ActionStep> FEGA_ActionPlanBuilder::BuildDismissSteps()
{
	return {
		MakeEmoteStep(EEGA_FaceEmotion::Contempt, EEGA_MicroLeakEmotion::Contempt, EEGA_GestureIntent::CrossArms),
		MakeWaitStep(1.5f)
	};
}

FEGA_QueuedActionPlan FEGA_ActionPlanBuilder::BuildTomorrowGoalPlan(FGameplayTag GoalTag)
{
	FEGA_QueuedActionPlan Plan;
	Plan.PlanId = FGuid::NewGuid();
	Plan.Priority = EEGA_ActionPlanPriority::Normal_TomorrowGoal;
	Plan.SourceGoalTag = GoalTag;
	Plan.ActionName = GoalTag.IsValid() ? GoalTag.ToString() : TEXT("AutonomousTomorrowGoal");
	Plan.InventoryCommitTiming = EEGA_InventoryCommitTiming::None;

	if (GoalTag == EGA_Tags::Goal_ReportCrime)
	{
		Plan.Steps = {
			MakeResolveStep(EEGA_ActionTargetSelector::NearestGuard, FGameplayTag(), FGameplayTag(), NAME_None, 6000.0f, 1100.0f, /*bOptional=*/true),
			MakeMoveToStep(160.0f, /*bAllowPartialPath=*/true, /*bTrackMovingGoal=*/false, /*bOptional=*/true),
			MakeEmoteStep(EEGA_FaceEmotion::Surprise, EEGA_MicroLeakEmotion::FearFlash, EEGA_GestureIntent::PointFinger),
			MakePropagateGossipStep(/*bAlertGuardMartialLaw=*/true),
			MakeCompleteTomorrowGoalStep()
		};
	}
	else if (GoalTag == EGA_Tags::Goal_RestockGoods)
	{
		Plan.Steps = {
			MakeResolveStep(EEGA_ActionTargetSelector::AssignedWorkStation, FGameplayTag(), FGameplayTag(), NAME_None, 6000.0f, 1100.0f, /*bOptional=*/true),
			MakeMoveToStep(140.0f, /*bAllowPartialPath=*/true, /*bTrackMovingGoal=*/false, /*bOptional=*/true),
			MakeEmoteStep(EEGA_FaceEmotion::Neutral, EEGA_MicroLeakEmotion::None, EEGA_GestureIntent::WipeCounter),
			MakeCompleteTomorrowGoalStep()
		};
	}
	else if (GoalTag == EGA_Tags::Goal_SeekRevenge)
	{
		Plan.Steps = {
			MakeResolveStep(EEGA_ActionTargetSelector::InterlocutorOrSubject, FGameplayTag(), FGameplayTag(), NAME_None, 6000.0f, 1100.0f, /*bOptional=*/true),
			MakeMoveToStep(160.0f, /*bAllowPartialPath=*/true, /*bTrackMovingGoal=*/false, /*bOptional=*/true),
			MakeEmoteStep(EEGA_FaceEmotion::Anger, EEGA_MicroLeakEmotion::None, EEGA_GestureIntent::ReachWeapon),
			MakeCompleteTomorrowGoalStep()
		};
	}
	else if (GoalTag == EGA_Tags::Goal_HideEvidence)
	{
		Plan.Steps = {
			MakeResolveStep(EEGA_ActionTargetSelector::LocationAnchorTag, FGameplayTag(), EGA_Tags::Location_AlleyBack, NAME_None, 6000.0f, 1100.0f, /*bOptional=*/true),
			MakeMoveToStep(160.0f, /*bAllowPartialPath=*/true, /*bTrackMovingGoal=*/false, /*bOptional=*/true),
			MakeEmoteStep(EEGA_FaceEmotion::Guilt, EEGA_MicroLeakEmotion::GuiltTwitch, EEGA_GestureIntent::StepBack),
			MakeCompleteTomorrowGoalStep()
		};
	}
	else
	{
		Plan.Steps = { MakeCompleteTomorrowGoalStep() };
	}

	return Plan;
}

FEGA_QueuedActionPlan FEGA_ActionPlanBuilder::BuildPlanFromDispatchedIntent(
	FGameplayTag EventTag,
	const FInstancedStruct& Payload)
{
	FEGA_QueuedActionPlan Plan;
	Plan.PlanId = FGuid::NewGuid();
	Plan.Priority = EEGA_ActionPlanPriority::High_MCP_Command;
	Plan.SourceEventTag = EventTag;
	Plan.IntentPayload = Payload;

	FGameplayTag DestinationLocationTag;
	if (const FEGA_IntentPayloadBase* BasePayload = Payload.GetPtr<FEGA_IntentPayloadBase>())
	{
		Plan.ActionName = BasePayload->ToolName.TrimStartAndEnd();
		Plan.ItemOrTargetId = BasePayload->ItemOrTargetId;
		Plan.Quantity = BasePayload->Quantity;
		Plan.InventoryCommitTiming = BasePayload->InventoryCommitTiming;
		Plan.ExtraArgsJson = BasePayload->ExtraPayloadJson;
		Plan.bReturnToWorkStationOnFailure = BasePayload->bReturnToWorkStationOnFailure;
		Plan.bProactiveSpeakOnFailure = BasePayload->bProactiveSpeakOnFailure;
		Plan.Steps = BasePayload->ActionPlanSteps;
	}

	if (const FEGA_NavigationOrActionIntentPayload* NavPayload = Payload.GetPtr<FEGA_NavigationOrActionIntentPayload>())
	{
		DestinationLocationTag = NavPayload->DestinationOrActionTag;
	}

	if (Plan.ActionName.IsEmpty())
	{
		Plan.ActionName = EventTag.IsValid() ? EventTag.ToString() : TEXT("MCP_Action");
	}

	// If the tool signature supplied explicit data-driven ActionPlanSteps, execute them verbatim!
	if (!Plan.Steps.IsEmpty()) return Plan;

	// Fallback synthesis strictly by registered GameplayTag (zero hardcoded Chinese/prop string guesses!)
	if (EventTag == EGA_Tags::StateTreeEvent_Intent_AlertGuard)
	{
		Plan.Steps = BuildAlertGuardSteps();
		Plan.bProactiveSpeakOnFailure = true;
	}
	else if (EventTag == EGA_Tags::StateTreeEvent_Intent_Flee)
	{
		Plan.Steps = BuildFleeSteps();
	}
	else if (EventTag == EGA_Tags::StateTreeEvent_Intent_HostileCombat)
	{
		Plan.Steps = BuildCombatSteps();
		Plan.bProactiveSpeakOnFailure = true;
	}
	else if (EventTag == EGA_Tags::StateTreeEvent_Intent_Dismiss)
	{
		Plan.Steps = BuildDismissSteps();
	}
	else if (EventTag == EGA_Tags::StateTreeEvent_Intent_MoveTo)
	{
		const TSharedPtr<FJsonObject> ArgsObj = EGA_ActionPlanParseInternal::ParseOptionalJson(Plan.ExtraArgsJson);
		const FString RawGait = EGA_ActionPlanParseInternal::ReadFirstJsonString(ArgsObj, { TEXT("gait"), TEXT("speed"), TEXT("mode") });
		const EEGA_MovementGait Gait = EGA_ActionPlanParseInternal::ParseGaitFromString(RawGait);

		FName TargetId = Plan.ItemOrTargetId;
		if (TargetId.IsNone())
		{
			const FString JsonTarget = EGA_ActionPlanParseInternal::ReadFirstJsonString(ArgsObj, { TEXT("target"), TEXT("target_id"), TEXT("destination"), TEXT("object_id"), TEXT("location") });
			if (!JsonTarget.IsEmpty()) TargetId = FName(*JsonTarget);
		}

		Plan.Steps = BuildUniversalMoveToSteps(TargetId, DestinationLocationTag, Gait);
		Plan.bProactiveSpeakOnFailure = true;
	}
	else if (EventTag == EGA_Tags::StateTreeEvent_Intent_UseSmartObject)
	{
		const TSharedPtr<FJsonObject> ArgsObj = EGA_ActionPlanParseInternal::ParseOptionalJson(Plan.ExtraArgsJson);
		const FString RawAction = EGA_ActionPlanParseInternal::ReadFirstJsonString(ArgsObj, { TEXT("action"), TEXT("verb"), TEXT("op") });
		const FString RawGait = EGA_ActionPlanParseInternal::ReadFirstJsonString(ArgsObj, { TEXT("gait"), TEXT("speed") });
		const EEGA_MovementGait Gait = EGA_ActionPlanParseInternal::ParseGaitFromString(RawGait);

		FName ObjectId = Plan.ItemOrTargetId;
		const FString JsonObjectId = EGA_ActionPlanParseInternal::ReadFirstJsonString(ArgsObj, { TEXT("object_id"), TEXT("target"), TEXT("target_id"), TEXT("smart_object") });
		if (ObjectId.IsNone() && !JsonObjectId.IsEmpty())
		{
			ObjectId = FName(*JsonObjectId);
		}

		float DurationSec = 4.0f;
		if (ArgsObj.IsValid())
		{
			double ParsedDuration = 0.0;
			if (ArgsObj->TryGetNumberField(TEXT("duration"), ParsedDuration) && ParsedDuration > 0.0)
			{
				DurationSec = static_cast<float>(FMath::Clamp(ParsedDuration, 0.5, 30.0));
			}
		}

		const FName RequestedAction = RawAction.IsEmpty() ? FName(TEXT("use")) : FName(*RawAction.ToLower());
		Plan.Steps = BuildUniversalSmartObjectSteps(ObjectId, DestinationLocationTag, RequestedAction, Gait, DurationSec);
		Plan.bProactiveSpeakOnFailure = true;
	}
	else if (EventTag == EGA_Tags::StateTreeEvent_Intent_SetPosture)
	{
		const TSharedPtr<FJsonObject> ArgsObj = EGA_ActionPlanParseInternal::ParseOptionalJson(Plan.ExtraArgsJson);
		FString RawPosture = EGA_ActionPlanParseInternal::ReadFirstJsonString(ArgsObj, { TEXT("posture"), TEXT("stance"), TEXT("state") });
		if (RawPosture.IsEmpty() && !Plan.ItemOrTargetId.IsNone())
		{
			RawPosture = Plan.ItemOrTargetId.ToString();
		}
		const FString RawEmotion = EGA_ActionPlanParseInternal::ReadFirstJsonString(ArgsObj, { TEXT("emotion"), TEXT("mood") });
		const FString RawGesture = EGA_ActionPlanParseInternal::ReadFirstJsonString(ArgsObj, { TEXT("gesture"), TEXT("emote") });
		float HoldDuration = 0.0f;
		if (ArgsObj.IsValid())
		{
			double ParsedDur = 0.0;
			if (ArgsObj->TryGetNumberField(TEXT("duration"), ParsedDur) && ParsedDur > 0.0)
			{
				HoldDuration = static_cast<float>(FMath::Clamp(ParsedDur, 0.5, 20.0));
			}
		}

		const EEGA_NPCPosture Posture = EGA_ActionPlanParseInternal::ParsePostureFromString(RawPosture);
		const EEGA_FaceEmotion Emotion = EGA_ActionPlanParseInternal::ParseEmotionFromString(RawEmotion);
		const EEGA_GestureIntent Gesture = EGA_ActionPlanParseInternal::ParseGestureFromString(RawGesture);
		Plan.Steps = BuildSetPostureSteps(Posture, Emotion, Gesture, HoldDuration);
		Plan.bProactiveSpeakOnFailure = true;
	}
	else if (EventTag == EGA_Tags::StateTreeEvent_Intent_TalkToNPC)
	{
		const TSharedPtr<FJsonObject> ArgsObj = EGA_ActionPlanParseInternal::ParseOptionalJson(Plan.ExtraArgsJson);
		const FString RawGait = EGA_ActionPlanParseInternal::ReadFirstJsonString(ArgsObj, { TEXT("gait"), TEXT("speed") });
		const EEGA_MovementGait Gait = EGA_ActionPlanParseInternal::ParseGaitFromString(RawGait);
		const FString Topic = EGA_ActionPlanParseInternal::ReadFirstJsonString(ArgsObj, { TEXT("topic"), TEXT("message"), TEXT("line"), TEXT("content") });
		const FString RawMode = EGA_ActionPlanParseInternal::ReadFirstJsonString(ArgsObj, { TEXT("mode"), TEXT("talk_mode") });
		const FName TalkMode = RawMode.IsEmpty() ? FName(TEXT("chat")) : FName(*RawMode.ToLower());
		int32 MaxTurns = 4;
		if (ArgsObj.IsValid())
		{
			double ParsedTurns = 4.0;
			if (ArgsObj->TryGetNumberField(TEXT("max_turns"), ParsedTurns))
			{
				MaxTurns = FMath::Clamp(FMath::RoundToInt(ParsedTurns), 1, 6);
			}
		}

		FName PeerId = Plan.ItemOrTargetId;
		if (PeerId.IsNone())
		{
			const FString JsonPeer = EGA_ActionPlanParseInternal::ReadFirstJsonString(ArgsObj, { TEXT("peer_id"), TEXT("npc_id"), TEXT("target"), TEXT("target_id") });
			if (!JsonPeer.IsEmpty()) PeerId = FName(*JsonPeer);
		}

		Plan.Steps = BuildTalkToNPCSteps(PeerId, Topic, Gait, TalkMode, MaxTurns);
		Plan.bProactiveSpeakOnFailure = true;
	}
	else if (EventTag == EGA_Tags::StateTreeEvent_Intent_ManipulateItem)
	{
		const TSharedPtr<FJsonObject> ArgsObj = EGA_ActionPlanParseInternal::ParseOptionalJson(Plan.ExtraArgsJson);
		const FString RawAction = EGA_ActionPlanParseInternal::ReadFirstJsonString(ArgsObj, { TEXT("action"), TEXT("verb"), TEXT("op") });
		const FString RawItem = EGA_ActionPlanParseInternal::ReadFirstJsonString(ArgsObj, { TEXT("item_id"), TEXT("item") });
		const FString RawTarget = EGA_ActionPlanParseInternal::ReadFirstJsonString(ArgsObj, { TEXT("target_id"), TEXT("target"), TEXT("recipient") });
		const FString RawGait = EGA_ActionPlanParseInternal::ReadFirstJsonString(ArgsObj, { TEXT("gait"), TEXT("speed") });

		const FName ActionVerb = RawAction.IsEmpty() ? FName(TEXT("consume")) : FName(*RawAction.ToLower());
		const FName ItemId = !RawItem.IsEmpty() ? FName(*RawItem) : Plan.ItemOrTargetId;
		const FName TargetId = !RawTarget.IsEmpty() ? FName(*RawTarget) : NAME_None;
		Plan.Steps = BuildManipulateItemSteps(ActionVerb, ItemId, TargetId, EGA_ActionPlanParseInternal::ParseGaitFromString(RawGait));
		Plan.bProactiveSpeakOnFailure = true;
	}
	else if (EventTag == EGA_Tags::StateTreeEvent_Intent_ObserveOrWait)
	{
		const TSharedPtr<FJsonObject> ArgsObj = EGA_ActionPlanParseInternal::ParseOptionalJson(Plan.ExtraArgsJson);
		const FString RawMode = EGA_ActionPlanParseInternal::ReadFirstJsonString(ArgsObj, { TEXT("mode"), TEXT("action") });
		const FString RawTarget = EGA_ActionPlanParseInternal::ReadFirstJsonString(ArgsObj, { TEXT("target_id"), TEXT("target") });
		const FString RawGait = EGA_ActionPlanParseInternal::ReadFirstJsonString(ArgsObj, { TEXT("gait"), TEXT("speed") });
		float DurationSec = 3.0f;
		if (ArgsObj.IsValid())
		{
			double ParsedDur = 3.0;
			if (ArgsObj->TryGetNumberField(TEXT("duration"), ParsedDur) && ParsedDur > 0.0)
			{
				DurationSec = static_cast<float>(FMath::Clamp(ParsedDur, 0.5, 30.0));
			}
		}
		const FName ModeName = RawMode.IsEmpty() ? FName(TEXT("wait")) : FName(*RawMode.ToLower());
		const FName TargetId = !RawTarget.IsEmpty() ? FName(*RawTarget) : Plan.ItemOrTargetId;
		Plan.Steps = BuildObserveOrWaitSteps(ModeName, TargetId, DurationSec, EGA_ActionPlanParseInternal::ParseGaitFromString(RawGait));
	}
	else if (EventTag == EGA_Tags::StateTreeEvent_Intent_Commerce)
	{
		const TSharedPtr<FJsonObject> ArgsObj = EGA_ActionPlanParseInternal::ParseOptionalJson(Plan.ExtraArgsJson);
		const FString RawAction = EGA_ActionPlanParseInternal::ReadFirstJsonString(ArgsObj, { TEXT("action"), TEXT("mode") });
		const FName CommerceAction = RawAction.IsEmpty() ? FName(TEXT("buy")) : FName(*RawAction.ToLower());
		Plan.Steps = BuildCommerceSteps(CommerceAction, Plan.ItemOrTargetId, FMath::Max(1, Plan.Quantity));
		Plan.bProactiveSpeakOnFailure = true;
	}
	else if (EventTag == EGA_Tags::StateTreeEvent_Intent_CrisisAction)
	{
		const TSharedPtr<FJsonObject> ArgsObj = EGA_ActionPlanParseInternal::ParseOptionalJson(Plan.ExtraArgsJson);
		const FString RawAction = EGA_ActionPlanParseInternal::ReadFirstJsonString(ArgsObj, { TEXT("action"), TEXT("mode") });
		const FName CrisisAction = RawAction.IsEmpty() ? FName(TEXT("flee")) : FName(*RawAction.ToLower());
		Plan.Steps = BuildCrisisActionSteps(CrisisAction, Plan.ItemOrTargetId);
	}
	else if (EventTag == EGA_Tags::StateTreeEvent_Intent_LeadWay)
	{
		if (DestinationLocationTag.IsValid() && DestinationLocationTag.ToString().StartsWith(TEXT("EGA.Location.")))
		{
			Plan.Steps = {
				MakeResolveStep(EEGA_ActionTargetSelector::LocationAnchorTag, FGameplayTag(), DestinationLocationTag, Plan.ItemOrTargetId, 4000.0f),
				MakeMoveToStep(140.0f, /*bAllowPartialPath=*/true, /*bTrackMovingGoal=*/false)
			};
			Plan.bProactiveSpeakOnFailure = true;
		}
		else if (DestinationLocationTag.IsValid() && DestinationLocationTag.MatchesTag(EGA_Tags::Interactable_Root))
		{
			Plan.Steps = {
				MakeResolveStep(EEGA_ActionTargetSelector::InteractablePortTag, DestinationLocationTag, FGameplayTag(), Plan.ItemOrTargetId, 3500.0f),
				MakeMoveToStep(115.0f, /*bAllowPartialPath=*/false, /*bTrackMovingGoal=*/false),
				MakeInteractPortStep(DestinationLocationTag, 360.0f, /*bProactiveSpeakOnFailure=*/true)
			};
			Plan.bReturnToWorkStationOnFailure = true;
			Plan.bProactiveSpeakOnFailure = true;
		}
		else
		{
			Plan.Steps = BuildFetchCellarAleSteps();
			Plan.bReturnToWorkStationOnFailure = true;
			Plan.bProactiveSpeakOnFailure = true;
		}
	}
	else if (EventTag == EGA_Tags::StateTreeEvent_Intent_Trade || EventTag == EGA_Tags::StateTreeEvent_Intent_GiftItem)
	{
		if (Plan.InventoryCommitTiming == EEGA_InventoryCommitTiming::DeferredToActionPlanStep)
		{
			Plan.Steps = BuildServeDrinkSteps();
			Plan.bProactiveSpeakOnFailure = true;
		}
		else
		{
			Plan.Steps = BuildSocialTradeOrGiftSteps();
		}
	}
	else
	{
		Plan.Steps = BuildSocialTradeOrGiftSteps();
	}

	return Plan;
}

bool FEGA_ActionPlanBuilder::DoesPlanContainPhysicalEmbodiedSteps(const TArray<FEGA_ActionStep>& Steps)
{
	for (const FEGA_ActionStep& Step : Steps)
	{
		switch (Step.StepType)
		{
		case EEGA_ActionStepType::MoveTo:
		case EEGA_ActionStepType::InteractPort:
		case EEGA_ActionStepType::ClaimAndUseSmartObject:
		case EEGA_ActionStepType::ReleaseSmartObject:
		case EEGA_ActionStepType::SetPosture:
		case EEGA_ActionStepType::SpeakToPeerNPC:
		case EEGA_ActionStepType::ManipulateItem:
		case EEGA_ActionStepType::ObserveOrWait:
			return true;
		default:
			break;
		}
	}
	return false;
}

bool FEGA_ActionPlanBuilder::ShouldProactivelySpeakOnCompletion(const FEGA_QueuedActionPlan& Plan)
{
	if (Plan.Priority != EEGA_ActionPlanPriority::High_MCP_Command) return false;
	if (!Plan.bProactiveSpeakOnFailure) return false;
	if (Plan.ActionName.Equals(TEXT("ReturnToWorkStation"), ESearchCase::IgnoreCase)) return false;
	if (Plan.SourceEventTag == EGA_Tags::StateTreeEvent_Intent_Flee
		|| Plan.SourceEventTag == EGA_Tags::StateTreeEvent_Intent_HostileCombat
		|| Plan.SourceEventTag == EGA_Tags::StateTreeEvent_Intent_Dismiss)
	{
		return false;
	}
	return DoesPlanContainPhysicalEmbodiedSteps(Plan.Steps);
}
