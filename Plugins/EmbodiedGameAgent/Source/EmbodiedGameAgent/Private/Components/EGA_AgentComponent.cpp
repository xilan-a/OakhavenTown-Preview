// Copyright Cooker Project. All Rights Reserved.

#include "Components/EGA_AgentComponent.h"

#include "AI/EGA_NPCAIController.h"
#include "AI/EGA_SmartObjectSkillData.h"
#include "Components/EGA_PlayerDialogueComponent.h"
#include "Components/EGA_SensoryTranscriberComponent.h"
#include "Components/EGA_SmartObjectAffordanceComponent.h"
#include "Components/StateTreeComponent.h"
#include "Data/EGA_CharacterCardDataAsset.h"
#include "Data/EGA_LorebookDataAsset.h"
#include "Data/EGA_SkillDataAsset.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Net/UnrealNetwork.h"
#include "Settings/EGA_ConfigDataAsset.h"
#include "Settings/EGA_DeveloperSettings.h"
#include "SmartObjectDefinition.h"
#include "Solvers/EGA_PromptAssembler.h"
#include "Solvers/EGA_SovereigntyGateSolver.h"
#include "Solvers/EGA_StreamingFieldParser.h"
#include "StateTree.h"
#include "StateTreeEvents.h"
#include "StructUtils/StructView.h"
#include "Subsystems/EGA_InferencePoolSubsystem.h"
#include "Subsystems/EGA_LiveTelemetryWorldSubsystem.h"
#include "Subsystems/EGA_MCPBridgeSubsystem.h"
#include "Subsystems/EGA_MemorySubsystem.h"
#include "Types/EGA_Tags.h"

UEGA_AgentComponent::UEGA_AgentComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
	DefaultStateTreeAsset = TSoftObjectPtr<UStateTree>(FSoftObjectPath(TEXT("/EmbodiedGameAgent/AI/ST_EGA_NPCMaster.ST_EGA_NPCMaster")));
}

void UEGA_AgentComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UEGA_AgentComponent, ActiveStateTags);
	DOREPLIFETIME(UEGA_AgentComponent, ReplicatedEmbodiment);
	DOREPLIFETIME(UEGA_AgentComponent, ReplicatedGazeTargetActor);
	DOREPLIFETIME(UEGA_AgentComponent, ReplicatedActiveStateTreeStateName);
	DOREPLIFETIME(UEGA_AgentComponent, ReplicatedActiveActionPlanName);
	DOREPLIFETIME(UEGA_AgentComponent, ReplicatedActionQueueDepth);
	DOREPLIFETIME(UEGA_AgentComponent, ReplicatedAttitudeSnapshot);
	DOREPLIFETIME(UEGA_AgentComponent, ReplicatedPosture);
	DOREPLIFETIME(UEGA_AgentComponent, ReplicatedActiveSmartObjectId);
	DOREPLIFETIME(UEGA_AgentComponent, ReplicatedMotionStyle);
	DOREPLIFETIME(UEGA_AgentComponent, VitalNeeds);
	DOREPLIFETIME(UEGA_AgentComponent, ReplicatedCarriedItemId);
	DOREPLIFETIME(UEGA_AgentComponent, ReplicatedCombatEscalationLevel);
	DOREPLIFETIME(UEGA_AgentComponent, ReplicatedIncapacitationState);
	DOREPLIFETIME(UEGA_AgentComponent, ReplicatedInterruptionSeverity);
	DOREPLIFETIME(UEGA_AgentComponent, LastSuggestedPlayerOptions);
}

FOnEGAGatherGlobalDialogueContext& UEGA_AgentComponent::OnGatherGlobalDialogueContext()
{
	static FOnEGAGatherGlobalDialogueContext Delegate;
	return Delegate;
}

FOnEGAGatherPlayerDialogueSkills& UEGA_AgentComponent::OnGatherPlayerDialogueSkills()
{
	static FOnEGAGatherPlayerDialogueSkills Delegate;
	return Delegate;
}

void UEGA_AgentComponent::OnRep_SuggestedPlayerOptions()
{
	OnSuggestedPlayerOptionsUpdated.Broadcast(ResolveEffectiveNPCId(), LastSuggestedPlayerOptions);
}

void UEGA_AgentComponent::SetSuggestedPlayerOptionsAuthoritative(const TArray<FString>& InOptions)
{
	if (!HasAgentAuthority()) return;

	TArray<FString> Cleaned;
	Cleaned.Reserve(3);
	for (const FString& RawOpt : InOptions)
	{
		FString Opt = RawOpt.TrimStartAndEnd();
		Opt.ReplaceInline(TEXT("\r"), TEXT(" "));
		Opt.ReplaceInline(TEXT("\n"), TEXT(" "));
		if (Opt.IsEmpty()) continue;
		if (Opt.Len() > 26) Opt = Opt.Left(26);
		Cleaned.AddUnique(MoveTemp(Opt));
		if (Cleaned.Num() >= 3) break;
	}

	LastSuggestedPlayerOptions = MoveTemp(Cleaned);
	OnSuggestedPlayerOptionsUpdated.Broadcast(ResolveEffectiveNPCId(), LastSuggestedPlayerOptions);
}

void UEGA_AgentComponent::SetPlayerDialoguePrioritySkills(const TArray<const UEGA_SkillDataAsset*>& InSkills)
{
	if (!HasAgentAuthority()) return;
	PlayerDialoguePrioritySkills.Reset();
	for (const UEGA_SkillDataAsset* Skill : InSkills)
	{
		if (IsValid(Skill)) PlayerDialoguePrioritySkills.AddUnique(Skill);
	}
}

void UEGA_AgentComponent::GatherPlayerDialogueMountedSkills(TArray<const UEGA_SkillDataAsset*>& OutSkills) const
{
	OutSkills.Reset();
	const FEGA_FeatureConfig& Config = UEGA_DeveloperSettings::GetActiveConfig();
	if (!Config.CoreAndTier.bEnableEmergentAgentEngine || !Config.HarnessAndLorebook.bEnableProgressiveSkillMounting) return;

	auto AppendUniqueSkill = [&OutSkills](const UEGA_SkillDataAsset* Skill)
	{
		if (IsValid(Skill)) OutSkills.AddUnique(Skill);
	};

	// 1. Explicit per-NPC priority sovereignty skills
	for (const TObjectPtr<const UEGA_SkillDataAsset>& SkillPtr : PlayerDialoguePrioritySkills)
	{
		AppendUniqueSkill(SkillPtr.Get());
	}

	// 2. Host-world dynamic sovereignty skills (e.g. UCB_EGAWorldSovereigntyToolHandler: OpenMerchantShop/Negotiate/Backroom/Commission/Bribe/DirectTrade)
	if (OnGatherPlayerDialogueSkills().IsBound())
	{
		TArray<const UEGA_SkillDataAsset*> HostPrioritySkills;
		OnGatherPlayerDialogueSkills().Broadcast(this, HostPrioritySkills);
		for (const UEGA_SkillDataAsset* HostSkill : HostPrioritySkills)
		{
			AppendUniqueSkill(HostSkill);
		}
	}

	// 3. Standard mounted skills (AssignedJobSkills, MountedSlotSkills, ActiveDynamicTurnSkills, InnateSkills) fill remaining slots up to <=8
	//    (DynamicSkillCandidates stay on-demand for System 1 hot-mounting so ColabDualModel tests & progressive disclosure remain exact.)
	TArray<const UEGA_SkillDataAsset*> StandardMounted;
	GatherActiveMountedSkills(StandardMounted);
	for (const UEGA_SkillDataAsset* StdSkill : StandardMounted)
	{
		AppendUniqueSkill(StdSkill);
	}
}

void UEGA_AgentComponent::GatherPlayerDialogueToolSignatures(
	TArray<FEGA_MCPToolSignature>& OutTools,
	const UEGA_SkillDataAsset* ExtraTurnSkill) const
{
	OutTools.Reset();
	const FEGA_FeatureConfig& Config = UEGA_DeveloperSettings::GetActiveConfig();
	if (!Config.CoreAndTier.bEnableEmergentAgentEngine) return;

	const int32 EffectiveToolCap = FMath::Clamp(
		Config.HarnessAndLorebook.MaxActiveMCPTools,
		0,
		FEGA_SovereigntyGateSolver::HardMaxActiveMCPTools);
	if (EffectiveToolCap <= 0) return;

	TArray<const UEGA_SkillDataAsset*> DialogueSkills;
	GatherPlayerDialogueMountedSkills(DialogueSkills);
	if (IsValid(ExtraTurnSkill) && Config.HarnessAndLorebook.bEnableProgressiveSkillMounting)
	{
		DialogueSkills.AddUnique(ExtraTurnSkill);
	}

	for (const UEGA_SkillDataAsset* SkillAsset : DialogueSkills)
	{
		if (!IsValid(SkillAsset)) continue;
		for (const FEGA_MCPToolSignature& CandidateSig : SkillAsset->ToolSignatures)
		{
			if (OutTools.Num() >= EffectiveToolCap) return;
			const FString TrimmedName = CandidateSig.ToolName.TrimStartAndEnd();
			if (TrimmedName.IsEmpty()) continue;

			const bool bAlreadyRegistered = OutTools.ContainsByPredicate(
				[&TrimmedName](const FEGA_MCPToolSignature& Existing)
				{
					return Existing.ToolName.TrimStartAndEnd().Equals(TrimmedName, ESearchCase::IgnoreCase);
				});
			if (!bAlreadyRegistered) OutTools.Add(CandidateSig);
		}
	}
}

void UEGA_AgentComponent::BeginPlay()
{
	Super::BeginPlay();

	if (!bHasAutonomousHomeLocation)
	{
		if (const AActor* OwnerActor = GetOwner(); IsValid(OwnerActor))
		{
			AutonomousHomeLocation = OwnerActor->GetActorLocation();
			bHasAutonomousHomeLocation = true;
		}
	}
}

void UEGA_AgentComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld(); IsValid(World))
	{
		World->GetTimerManager().ClearTimer(MinorInterruptResumeTimerHandle);
	}
	bHasMinorInterruptPendingResume = false;

	if (HasAgentAuthority())
	{
		ReleaseActiveSmartObjectClaim();
		RestoreDefaultWalkSpeedAuthoritative();
	}

	Super::EndPlay(EndPlayReason);
}

void UEGA_AgentComponent::OnRegister()
{
	Super::OnRegister();

	if (!HasAgentAuthority()) return;
	if (UEGA_MCPBridgeSubsystem* MCPBridge = UEGA_MCPBridgeSubsystem::Get(this))
	{
		if (!MCPBridgeApprovedHandle.IsValid())
		{
			MCPBridgeApprovedHandle = MCPBridge->OnMCPIntentApproved.AddUObject(
				this,
				&UEGA_AgentComponent::HandleBridgeIntentApproved);
		}
	}
}

void UEGA_AgentComponent::OnUnregister()
{
	if (MCPBridgeApprovedHandle.IsValid())
	{
		if (UEGA_MCPBridgeSubsystem* MCPBridge = UEGA_MCPBridgeSubsystem::Get(this))
		{
			MCPBridge->OnMCPIntentApproved.Remove(MCPBridgeApprovedHandle);
		}
		MCPBridgeApprovedHandle.Reset();
	}

	Super::OnUnregister();
}

void UEGA_AgentComponent::OnRep_PostureState()
{
	OnPostureUpdated.Broadcast(ReplicatedPosture, ReplicatedActiveSmartObjectId);
}

void UEGA_AgentComponent::OnRep_MotionStyleState()
{
	if (AActor* OwnerActor = GetOwner(); IsValid(OwnerActor))
	{
		TArray<UActorComponent*> Comps;
		OwnerActor->GetComponents(Comps);
		for (UActorComponent* Comp : Comps)
		{
			if (IEGA_MotionStylePort* MotionPort = Cast<IEGA_MotionStylePort>(Comp))
			{
				MotionPort->ApplyMotionStyleState(OwnerActor, ReplicatedMotionStyle);
			}
		}
	}
	OnMotionStyleUpdated.Broadcast(ReplicatedMotionStyle);
}

void UEGA_AgentComponent::SyncAuthoritativeMotionStyle(
	bool bInApproachingSmartObject,
	const FVector& InSmartObjectEntryLoc,
	float InSmartObjectEntryYaw,
	FName InSmartObjectActionName)
{
	if (!HasAgentAuthority()) return;

	ReplicatedMotionStyle.ArchetypeStyleTag = (IsValid(CharacterCard) && CharacterCard->ArchetypeStyleTag.IsValid())
		? CharacterCard->ArchetypeStyleTag
		: EGA_Tags::AnimStyle_Archetype_Civilian;
	ReplicatedMotionStyle.MoodStyleTag = FEGA_MotionStyleHelpers::FaceEmotionToMoodTag(ReplicatedEmbodiment.FaceEmotion);
	ReplicatedMotionStyle.Posture = ReplicatedPosture;
	ReplicatedMotionStyle.CognitiveLOD = CognitiveLOD;
	ReplicatedMotionStyle.CarriedItemId = ReplicatedCarriedItemId;
	ReplicatedMotionStyle.bInSmartObjectHandoff = !ReplicatedActiveSmartObjectId.IsNone();
	ReplicatedMotionStyle.bApproachingSmartObject = bInApproachingSmartObject;
	ReplicatedMotionStyle.SmartObjectEntryLocation = InSmartObjectEntryLoc;
	ReplicatedMotionStyle.SmartObjectEntryYaw = InSmartObjectEntryYaw;
	ReplicatedMotionStyle.SmartObjectActionName = InSmartObjectActionName;

	FGameplayTagContainer Overlays;
	if (VitalNeeds.Fatigue01 >= 0.65f || VitalNeeds.Energy01 <= 0.25f) Overlays.AddTag(EGA_Tags::AnimStyle_State_Fatigued);
	if (ActiveStateTags.HasTag(EGA_Tags::State_WeaponDrawn)) Overlays.AddTag(EGA_Tags::AnimStyle_State_Armed);
	if (ActiveStateTags.HasTag(EGA_Tags::State_KnockedOut)
		|| ActiveStateTags.HasTag(EGA_Tags::State_PermanentlyDead)
		|| ActiveStateTags.HasTag(EGA_Tags::AnimStyle_State_Injured)
		|| ReplicatedIncapacitationState == EEGA_CombatIncapacitationState::KnockedOut
		|| ReplicatedIncapacitationState == EEGA_CombatIncapacitationState::PermanentlyDead)
	{
		Overlays.AddTag(EGA_Tags::AnimStyle_State_Injured);
	}
	if (!ReplicatedCarriedItemId.IsNone()) Overlays.AddTag(EGA_Tags::AnimStyle_State_Carrying);
	if (ReplicatedMotionStyle.MovementGait == EEGA_MovementGait::Sneak) Overlays.AddTag(EGA_Tags::AnimStyle_State_Sneaking);
	ReplicatedMotionStyle.StateOverlayTags = Overlays;

	++ReplicatedMotionStyle.MotionStyleSequence;
	OnRep_MotionStyleState();

	if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(this))
	{
		int32 AnimGenLOD = (CognitiveLOD == EEGA_CognitiveLOD::LOD0_HeroFocus) ? 0 : 1;
		float EvalPeriod = (CognitiveLOD == EEGA_CognitiveLOD::LOD0_HeroFocus) ? 0.0f : 2.5f;
		TelemetrySub->EmitMotionStyleChanged(ResolveEffectiveNPCId(), ReplicatedMotionStyle, TEXT("AgentAuthoritative"), AnimGenLOD, EvalPeriod);
	}
}

void UEGA_AgentComponent::OnRep_CombatState()
{
	OnCombatStateChanged.Broadcast();
}

void UEGA_AgentComponent::OnRep_InterruptionState()
{
	if (!HasAgentAuthority() && ReplicatedInterruptionSeverity != EEGA_InterruptionSeverity::None)
	{
		OnDialogueInterrupted.Broadcast(ReplicatedInterruptionSeverity, FString());
	}
}

void UEGA_AgentComponent::SetCombatStateAuthoritative(
	EEGA_CombatEscalationLevel NewLevel,
	EEGA_CombatIncapacitationState NewIncapState)
{
	if (!HasAgentAuthority()) return;

	const bool bWasSuspended = IsCombatLLMInferenceSuspended();
	const bool bStateChanged = (ReplicatedCombatEscalationLevel != NewLevel || ReplicatedIncapacitationState != NewIncapState);

	ReplicatedCombatEscalationLevel = NewLevel;
	ReplicatedIncapacitationState = NewIncapState;

	const bool bInCombat = (NewLevel == EEGA_CombatEscalationLevel::L2_UnarmedBrawl
		|| NewLevel == EEGA_CombatEscalationLevel::L3_LethalArmed);
	if (bInCombat) ActiveStateTags.AddTag(EGA_Tags::State_InCombat);
	else ActiveStateTags.RemoveTag(EGA_Tags::State_InCombat);

	if (NewIncapState == EEGA_CombatIncapacitationState::KnockedOut) ActiveStateTags.AddTag(EGA_Tags::State_KnockedOut);
	else ActiveStateTags.RemoveTag(EGA_Tags::State_KnockedOut);

	if (NewIncapState == EEGA_CombatIncapacitationState::PermanentlyDead) ActiveStateTags.AddTag(EGA_Tags::State_PermanentlyDead);
	else ActiveStateTags.RemoveTag(EGA_Tags::State_PermanentlyDead);

	SyncAuthoritativeMotionStyle();

	if (IsCombatLLMInferenceSuspended() && (!bWasSuspended || ActiveDialogueTurnId.IsValid() || bInActiveDialogueSession))
	{
		const FVector OwnerLoc = GetOwner() ? GetOwner()->GetActorLocation() : FVector::ZeroVector;
		InterruptActiveDialogueTurn(EEGA_InterruptionSeverity::Crisis, nullptr, OwnerLoc, TEXT("CombatEscalation"), 80.0f);
	}

	if (AActor* OwnerActor = GetOwner(); IsValid(OwnerActor))
	{
		OwnerActor->ForceNetUpdate();
	}

	if (bStateChanged)
	{
		OnRep_CombatState();
	}
}

bool UEGA_AgentComponent::IsCombatLLMInferenceSuspended() const
{
	return ReplicatedCombatEscalationLevel == EEGA_CombatEscalationLevel::L2_UnarmedBrawl
		|| ReplicatedCombatEscalationLevel == EEGA_CombatEscalationLevel::L3_LethalArmed
		|| ReplicatedIncapacitationState == EEGA_CombatIncapacitationState::KnockedOut
		|| ReplicatedIncapacitationState == EEGA_CombatIncapacitationState::PermanentlyDead;
}

bool UEGA_AgentComponent::InterruptActiveDialogueTurn(
	EEGA_InterruptionSeverity Severity,
	AActor* StimulusActor,
	const FVector& StimulusLocation,
	const FString& StimulusSummary,
	float AudioFadeOutMs)
{
	if (!HasAgentAuthority()) return false;
	if (Severity == EEGA_InterruptionSeverity::None) return false;

	UEGA_HarnessWorldSubsystem* HarnessSub = UEGA_HarnessWorldSubsystem::Get(this);
	if (ActiveDialogueTurnId.IsValid())
	{
		UEGA_InferencePoolSubsystem* PoolSub = IsValid(HarnessSub)
			? HarnessSub->GetActiveInferencePoolSubsystem()
			: UEGA_InferencePoolSubsystem::Get(this);
		if (IsValid(PoolSub))
		{
			PoolSub->CancelInferenceRequest(ActiveDialogueTurnId);
		}
		ActiveDialogueTurnId.Invalidate();
	}

	Multicast_CancelSpeechAudio(FMath::Max(0.0f, AudioFadeOutMs));

	if (Severity == EEGA_InterruptionSeverity::Minor)
	{
		PreMinorInterruptGazeTarget = ReplicatedGazeTargetActor;
		bHasMinorInterruptPendingResume = true;
		ReplicatedInterruptionSeverity = EEGA_InterruptionSeverity::Minor;

		if (IsValid(StimulusActor))
		{
			ReplicatedGazeTargetActor = StimulusActor;
		}
		else if (!StimulusLocation.IsNearlyZero())
		{
			if (AActor* OwnerActor = GetOwner(); IsValid(OwnerActor) && ReplicatedPosture == EEGA_NPCPosture::Standing)
			{
				FVector ToStimulus = StimulusLocation - OwnerActor->GetActorLocation();
				ToStimulus.Z = 0.0f;
				if (!ToStimulus.IsNearlyZero(10.0f))
				{
					OwnerActor->SetActorRotation(FRotator(0.0f, ToStimulus.Rotation().Yaw, 0.0f));
				}
			}
		}

		Multicast_BroadcastSpeechSentence(
			TEXT("唔？！怎么了……"),
			EEGA_FaceEmotion::Surprise,
			ReplicatedEmbodiment.EmbodimentSequence);

		if (UWorld* World = GetWorld(); IsValid(World))
		{
			World->GetTimerManager().ClearTimer(MinorInterruptResumeTimerHandle);
			World->GetTimerManager().SetTimer(
				MinorInterruptResumeTimerHandle,
				this,
				&UEGA_AgentComponent::ResumeFromMinorInterruption,
				2.5f,
				false);
		}
	}
	else if (Severity == EEGA_InterruptionSeverity::Crisis)
	{
		if (UWorld* World = GetWorld(); IsValid(World))
		{
			World->GetTimerManager().ClearTimer(MinorInterruptResumeTimerHandle);
		}
		bHasMinorInterruptPendingResume = false;
		PreMinorInterruptGazeTarget.Reset();
		ReplicatedInterruptionSeverity = EEGA_InterruptionSeverity::Crisis;

		if (bInActiveDialogueSession)
		{
			if (IsValid(HarnessSub))
			{
				if (IEGA_DialoguePresentationPort* PresPort = HarnessSub->GetDialoguePresentationPort().GetInterface())
				{
					PresPort->DismissDialoguePresentation(GetOwner(), ActiveDialogueInterlocutorActor.Get());
				}
			}
			ClearActiveDialogueSession();
		}

		if (IsValid(StimulusActor))
		{
			ReplicatedGazeTargetActor = StimulusActor;
		}

		// Clear non-crisis action queue entries while preserving crisis/combat/flee responses.
		ActionPlanQueue.RemoveAll([](const FEGA_QueuedActionPlan& Plan)
		{
			const FString NameLower = Plan.ActionName.ToLower();
			const bool bIsCrisisPlan = NameLower.Contains(TEXT("crisis"))
				|| NameLower.Contains(TEXT("combat"))
				|| NameLower.Contains(TEXT("flee"))
				|| NameLower.Contains(TEXT("alertguard"))
				|| NameLower.Contains(TEXT("surrender"));
			return !bIsCrisisPlan;
		});
		SyncReplicatedActionQueueTelemetry();

		const bool bCurrentlyInCombat = ActiveStateTags.HasTag(EGA_Tags::State_InCombat)
			|| ReplicatedCombatEscalationLevel == EEGA_CombatEscalationLevel::L2_UnarmedBrawl
			|| ReplicatedCombatEscalationLevel == EEGA_CombatEscalationLevel::L3_LethalArmed;
		if (!bCurrentlyInCombat)
		{
			ActiveStateTags.AddTag(EGA_Tags::State_Panicked);
		}

		const bool bIsAliveAndConscious = (ReplicatedIncapacitationState != EEGA_CombatIncapacitationState::PermanentlyDead
			&& ReplicatedIncapacitationState != EEGA_CombatIncapacitationState::KnockedOut);
		if (bIsAliveAndConscious)
		{
			const FString CrisisLine = bCurrentlyInCombat
				? TEXT("住手！你想干什么？！")
				: TEXT("不好！出事了，快躲开！");
			const EEGA_FaceEmotion CrisisEmotion = bCurrentlyInCombat
				? EEGA_FaceEmotion::Anger
				: EEGA_FaceEmotion::Fear;
			Multicast_BroadcastSpeechSentence(CrisisLine, CrisisEmotion, ReplicatedEmbodiment.EmbodimentSequence);
		}
	}

	if (AActor* OwnerActor = GetOwner(); IsValid(OwnerActor))
	{
		OwnerActor->ForceNetUpdate();
	}

	OnDialogueInterrupted.Broadcast(Severity, StimulusSummary);
	return true;
}

void UEGA_AgentComponent::ResumeFromMinorInterruption()
{
	if (!HasAgentAuthority()) return;

	if (UWorld* World = GetWorld(); IsValid(World))
	{
		World->GetTimerManager().ClearTimer(MinorInterruptResumeTimerHandle);
	}

	if (!bHasMinorInterruptPendingResume && ReplicatedInterruptionSeverity != EEGA_InterruptionSeverity::Minor) return;

	bHasMinorInterruptPendingResume = false;
	ReplicatedInterruptionSeverity = EEGA_InterruptionSeverity::None;

	if (IsCombatLLMInferenceSuspended()) return;

	if (ActiveDialogueInterlocutorActor.IsValid())
	{
		ReplicatedGazeTargetActor = ActiveDialogueInterlocutorActor.Get();
	}
	else if (PreMinorInterruptGazeTarget.IsValid())
	{
		ReplicatedGazeTargetActor = PreMinorInterruptGazeTarget.Get();
	}
	PreMinorInterruptGazeTarget.Reset();

	Multicast_BroadcastSpeechSentence(
		TEXT("咳……刚才说到哪了？"),
		EEGA_FaceEmotion::Neutral,
		ReplicatedEmbodiment.EmbodimentSequence);

	if (AActor* OwnerActor = GetOwner(); IsValid(OwnerActor))
	{
		OwnerActor->ForceNetUpdate();
	}
}

bool UEGA_AgentComponent::EvaluateBusyBrushOffDirective(
	FName SubjectKey,
	const FString& RawPlayerInput,
	FString& OutDirective) const
{
	OutDirective.Reset();

	const bool bIsBusyOrFatigued = ActiveStateTags.HasTag(EGA_Tags::State_BusyWorking) || VitalNeeds.Fatigue01 > 0.80f;
	if (!bIsBusyOrFatigued) return false;
	if (ReplicatedCombatEscalationLevel != EEGA_CombatEscalationLevel::Peaceful) return false;

	const FName EffectiveNPCId = ResolveEffectiveNPCId();
	if (!EffectiveNPCId.IsNone() && !SubjectKey.IsNone())
	{
		const UEGA_HarnessWorldSubsystem* HarnessSub = UEGA_HarnessWorldSubsystem::Get(this);
		const UEGA_MemorySubsystem* MemorySub = IsValid(HarnessSub)
			? HarnessSub->GetActiveMemorySubsystem()
			: UEGA_MemorySubsystem::Get(this);
		if (IsValid(MemorySub) && MemorySub->IsMemorySystemEnabled())
		{
			FEGA_NPCSubjectRelationRow Relation;
			if (MemorySub->GetSubjectRelation(EffectiveNPCId, SubjectKey, Relation))
			{
				if (Relation.RespectScore >= 70.0f || Relation.FearScore >= 50.0f) return false;
			}
		}
	}

	static const TCHAR* UrgentKeywords[] =
	{
		TEXT("steal"), TEXT("crime"), TEXT("murder"), TEXT("debt"), TEXT("pay"),
		TEXT("coin"), TEXT("contract"), TEXT("order"), TEXT("deliver"), TEXT("guard"),
		TEXT("help"), TEXT("surrender"),
		TEXT("偷"), TEXT("抢"), TEXT("杀"), TEXT("欠"), TEXT("钱"), TEXT("账"),
		TEXT("约"), TEXT("单"), TEXT("货"), TEXT("守卫"), TEXT("救"), TEXT("投降"), TEXT("饶命")
	};

	for (const TCHAR* Keyword : UrgentKeywords)
	{
		if (RawPlayerInput.Contains(Keyword, ESearchCase::IgnoreCase)) return false;
	}

	OutDirective = TEXT("[BusyState: KeepWorking_ShortBrushOff] 你手头正忙或极度疲惫，不要停下手里的活，只用15~25字简洁不耐烦地打发对方，不要展开闲聊。");
	return true;
}

FString UEGA_AgentComponent::FormatOpenCommitmentsSummary(FName EffectiveNPCId) const
{
	if (EffectiveNPCId.IsNone()) return FString();

	const UEGA_HarnessWorldSubsystem* HarnessSub = UEGA_HarnessWorldSubsystem::Get(this);
	const UEGA_MemorySubsystem* MemorySub = IsValid(HarnessSub)
		? HarnessSub->GetActiveMemorySubsystem()
		: UEGA_MemorySubsystem::Get(this);
	if (!IsValid(MemorySub) || !MemorySub->IsMemorySystemEnabled()) return FString();

	TArray<FEGA_CommitmentRow> CombinedRows = MemorySub->GetCommitmentsForPromisor(EffectiveNPCId, /*bOnlyOpen=*/true);
	const TArray<FEGA_CommitmentRow> PromiseeRows = MemorySub->GetCommitmentsForPromisee(EffectiveNPCId, /*bOnlyOpen=*/true);

	TSet<FString> SeenIds;
	for (const FEGA_CommitmentRow& Row : CombinedRows)
	{
		SeenIds.Add(Row.CommitmentId);
	}
	for (const FEGA_CommitmentRow& Row : PromiseeRows)
	{
		if (!SeenIds.Contains(Row.CommitmentId))
		{
			SeenIds.Add(Row.CommitmentId);
			CombinedRows.Add(Row);
		}
	}
	if (CombinedRows.IsEmpty()) return FString();

	TArray<FString> Parts;
	Parts.Reserve(FMath::Min(CombinedRows.Num(), 6));
	for (int32 Idx = 0; Idx < CombinedRows.Num() && Parts.Num() < 6; ++Idx)
	{
		const FEGA_CommitmentRow& Row = CombinedRows[Idx];
		if (!Row.IsOpenCommitment()) continue;

		const TCHAR* StatusLabel = (Row.Status == EEGA_CommitmentStatus::ReadyToClaim) ? TEXT("待交付/已备好") : TEXT("进行中");
		const FString ItemLabel = Row.ItemId.IsNone() ? TEXT("约定事项") : Row.ItemId.ToString();
		const FString NotePart = Row.Notes.IsEmpty() ? FString() : FString::Printf(TEXT("(%s)"), *Row.Notes);
		Parts.Add(FString::Printf(
			TEXT("[%s] %s->%s: %s x%d 价%d 第%d日%.0f时 %s%s"),
			*Row.CommitmentId,
			*Row.PromisorId.ToString(),
			*Row.PromiseeKey.ToString(),
			*ItemLabel,
			Row.Quantity,
			Row.AgreedPrice,
			Row.DueDay,
			Row.DueHour,
			StatusLabel,
			*NotePart));
	}

	return FString::Join(Parts, TEXT(" | "));
}

void UEGA_AgentComponent::AdjustVitalNeedsAuthoritative(float DeltaHunger, float DeltaEnergy, float DeltaSocial, float DeltaFatigue, int32 DeltaGold)
{
	if (!HasAgentAuthority()) return;
	const bool bWasFatigued = (VitalNeeds.Fatigue01 >= 0.65f || VitalNeeds.Energy01 <= 0.25f);
	VitalNeeds.Hunger01 = FMath::Clamp(VitalNeeds.Hunger01 + DeltaHunger, 0.0f, 1.0f);
	VitalNeeds.Energy01 = FMath::Clamp(VitalNeeds.Energy01 + DeltaEnergy, 0.0f, 1.0f);
	VitalNeeds.Social01 = FMath::Clamp(VitalNeeds.Social01 + DeltaSocial, 0.0f, 1.0f);
	VitalNeeds.Fatigue01 = FMath::Clamp(VitalNeeds.Fatigue01 + DeltaFatigue, 0.0f, 1.0f);
	VitalNeeds.GoldCoins = FMath::Max(0, VitalNeeds.GoldCoins + DeltaGold);
	const bool bNowFatigued = (VitalNeeds.Fatigue01 >= 0.65f || VitalNeeds.Energy01 <= 0.25f);
	if (bWasFatigued != bNowFatigued)
	{
		SyncAuthoritativeMotionStyle();
	}
}

void UEGA_AgentComponent::SetCarriedItemAuthoritative(FName NewCarriedItemId)
{
	if (!HasAgentAuthority()) return;
	if (ReplicatedCarriedItemId == NewCarriedItemId) return;
	ReplicatedCarriedItemId = NewCarriedItemId;
	SyncAuthoritativeMotionStyle();
}

void UEGA_AgentComponent::Multicast_TriggerPreTTFTVocalFiller_Implementation(EEGA_VocalFillerKind FillerKind, EEGA_FaceEmotion EmotionHint)
{
	if (FillerKind == EEGA_VocalFillerKind::None) return;
	if (AActor* OwnerActor = GetOwner(); IsValid(OwnerActor))
	{
		TArray<UActorComponent*> Comps;
		OwnerActor->GetComponents(Comps);
		for (UActorComponent* Comp : Comps)
		{
			if (IEGA_TTSPort* TTSPort = Cast<IEGA_TTSPort>(Comp))
			{
				TTSPort->TriggerPreTTFTVocalFiller(OwnerActor, FillerKind, EmotionHint);
			}
		}
	}
	OnVocalFillerTriggered.Broadcast(FillerKind, EmotionHint);
}

void UEGA_AgentComponent::Multicast_ReceiveTTSOpusPacket_Implementation(const FEGA_TTSOpusPacket& OpusPacket)
{
	OnTTSOpusPacketReceived.Broadcast(OpusPacket);
}

void UEGA_AgentComponent::Multicast_CancelSpeechAudio_Implementation(float FadeOutMs)
{
	if (AActor* OwnerActor = GetOwner(); IsValid(OwnerActor))
	{
		TArray<UActorComponent*> Comps;
		OwnerActor->GetComponents(Comps);
		for (UActorComponent* Comp : Comps)
		{
			if (IEGA_TTSPort* TTSPort = Cast<IEGA_TTSPort>(Comp))
			{
				TTSPort->CancelAllForActor(OwnerActor, FadeOutMs);
			}
		}
	}
	OnSpeechAudioCancelled.Broadcast(FadeOutMs);
}

void UEGA_AgentComponent::SetAuthoritativePosture(EEGA_NPCPosture NewPosture)
{
	if (!HasAgentAuthority()) return;
	if (ReplicatedPosture == NewPosture) return;

	ReplicatedPosture = NewPosture;
	OnPostureUpdated.Broadcast(ReplicatedPosture, ReplicatedActiveSmartObjectId);
	SyncAuthoritativeMotionStyle();
}

void UEGA_AgentComponent::SetMovementGaitAuthoritative(EEGA_MovementGait Gait)
{
	if (!HasAgentAuthority()) return;

	ReplicatedMotionStyle.MovementGait = Gait;

	ACharacter* OwnerChar = Cast<ACharacter>(GetOwner());
	UCharacterMovementComponent* MoveComp = IsValid(OwnerChar) ? OwnerChar->GetCharacterMovement() : nullptr;
	if (IsValid(MoveComp))
	{
		if (!bHasSavedBaselineWalkSpeed)
		{
			SavedBaselineWalkSpeed = FMath::Max(120.0f, MoveComp->MaxWalkSpeed);
			bHasSavedBaselineWalkSpeed = true;
		}

		if (Gait == EEGA_MovementGait::Run)
		{
			MoveComp->MaxWalkSpeed = 480.0f;
		}
		else if (Gait == EEGA_MovementGait::Sneak)
		{
			MoveComp->MaxWalkSpeed = 95.0f;
		}
		else
		{
			MoveComp->MaxWalkSpeed = 180.0f;
		}
	}

	SyncAuthoritativeMotionStyle();
}

void UEGA_AgentComponent::RestoreDefaultWalkSpeedAuthoritative()
{
	if (!HasAgentAuthority()) return;

	if (bHasSavedBaselineWalkSpeed)
	{
		ACharacter* OwnerChar = Cast<ACharacter>(GetOwner());
		if (UCharacterMovementComponent* MoveComp = IsValid(OwnerChar) ? OwnerChar->GetCharacterMovement() : nullptr)
		{
			MoveComp->MaxWalkSpeed = SavedBaselineWalkSpeed;
		}
		bHasSavedBaselineWalkSpeed = false;
	}

	if (ReplicatedMotionStyle.MovementGait != EEGA_MovementGait::Walk)
	{
		ReplicatedMotionStyle.MovementGait = EEGA_MovementGait::Walk;
		SyncAuthoritativeMotionStyle();
	}
}

void UEGA_AgentComponent::BindActiveSmartObjectClaim(
	UEGA_SmartObjectAffordanceComponent* AffordanceComp,
	const FSmartObjectClaimHandle& ClaimHandle,
	EEGA_NPCPosture NewPosture)
{
	if (!HasAgentAuthority()) return;

	if (ActiveSmartObjectAffordance.IsValid() && ActiveSmartObjectAffordance.Get() != AffordanceComp)
	{
		ReleaseActiveSmartObjectClaim();
	}

	ActiveSmartObjectAffordance = AffordanceComp;
	ActiveSmartObjectClaimHandle = ClaimHandle;
	ReplicatedActiveSmartObjectId = IsValid(AffordanceComp) ? AffordanceComp->GetInteractablePortId() : NAME_None;
	ReplicatedPosture = NewPosture;
	OnPostureUpdated.Broadcast(ReplicatedPosture, ReplicatedActiveSmartObjectId);
	if (AActor* OwnerActor = GetOwner(); IsValid(OwnerActor))
	{
		const FTransform SlotXf = IsValid(AffordanceComp) && IsValid(AffordanceComp->GetOwner())
			? AffordanceComp->GetOwner()->GetActorTransform()
			: OwnerActor->GetActorTransform();
		TArray<UActorComponent*> Comps;
		OwnerActor->GetComponents(Comps);
		for (UActorComponent* Comp : Comps)
		{
			if (IEGA_MotionStylePort* MotionPort = Cast<IEGA_MotionStylePort>(Comp))
			{
				MotionPort->NotifySmartObjectHandoff(OwnerActor, true, ReplicatedActiveSmartObjectId, SlotXf);
			}
		}
	}
	SyncAuthoritativeMotionStyle();
}

bool UEGA_AgentComponent::ReleaseActiveSmartObjectClaim()
{
	if (!HasAgentAuthority()) return false;

	const FName ReleasedSmartObjectId = ReplicatedActiveSmartObjectId;
	bool bReleased = false;
	if (UEGA_SmartObjectAffordanceComponent* HeldAffordance = ActiveSmartObjectAffordance.Get())
	{
		bReleased = HeldAffordance->ReleaseClaimedSlot(GetOwner(), ActiveSmartObjectClaimHandle);
	}
	else if (ActiveSmartObjectClaimHandle.IsValid())
	{
		ActiveSmartObjectClaimHandle.Invalidate();
		bReleased = true;
	}

	const bool bStateChanged = bReleased
		|| !ReplicatedActiveSmartObjectId.IsNone()
		|| ReplicatedPosture != EEGA_NPCPosture::Standing;

	ActiveSmartObjectAffordance.Reset();
	ActiveSmartObjectClaimHandle.Invalidate();
	ReplicatedActiveSmartObjectId = NAME_None;
	ReplicatedPosture = EEGA_NPCPosture::Standing;

	if (!MountedSlotSkills.IsEmpty())
	{
		UnmountSmartObjectSlotSkills();
	}

	if (bStateChanged)
	{
		if (AActor* OwnerActor = GetOwner(); IsValid(OwnerActor) && !ReleasedSmartObjectId.IsNone())
		{
			TArray<UActorComponent*> Comps;
			OwnerActor->GetComponents(Comps);
			for (UActorComponent* Comp : Comps)
			{
				if (IEGA_MotionStylePort* MotionPort = Cast<IEGA_MotionStylePort>(Comp))
				{
					MotionPort->NotifySmartObjectHandoff(OwnerActor, false, ReleasedSmartObjectId, OwnerActor->GetActorTransform());
				}
			}
		}
		OnPostureUpdated.Broadcast(ReplicatedPosture, ReplicatedActiveSmartObjectId);
		SyncAuthoritativeMotionStyle();
	}
	return bReleased;
}

TArray<FString> UEGA_AgentComponent::GatherNearbySmartObjectAffordances(float SearchRadiusCm, int32 MaxEntries) const
{
	TArray<FString> Results;
	const AActor* OwnerActor = GetOwner();
	const UWorld* World = GetWorld();
	if (!IsValid(OwnerActor) || !IsValid(World) || MaxEntries <= 0) return Results;

	const FVector OwnerLoc = OwnerActor->GetActorLocation();
	const float MaxDistSq = FMath::Square(FMath::Max(100.0f, SearchRadiusCm));
	const FName SelfId = ResolveEffectiveNPCId();
	const UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(World);

	struct FAffordanceEntry
	{
		float DistSq = 0.0f;
		FString Description;
	};
	TArray<FAffordanceEntry> Candidates;

	for (TActorIterator<AActor> It(const_cast<UWorld*>(World)); It; ++It)
	{
		const AActor* CandidateActor = *It;
		if (!IsValid(CandidateActor) || CandidateActor == OwnerActor) continue;

		const UEGA_SmartObjectAffordanceComponent* AffordanceComp =
			CandidateActor->FindComponentByClass<UEGA_SmartObjectAffordanceComponent>();
		if (!IsValid(AffordanceComp)) continue;
		if (AffordanceComp->SupportedActions.IsEmpty()) continue;

		const float DistSq = FVector::DistSquared(OwnerLoc, CandidateActor->GetActorLocation());
		if (DistSq > MaxDistSq) continue;

		// Charter #6 & #11 (EGA v5.0.1): Zero hardcoded world strings AND enforce sensory fog-of-war in Slot 6
		// so props behind interior walls / out of line-of-sight never leak live stock, occupancy, or door state!
		if (IsValid(Harness)
			&& !Harness->IsTargetWithinSensorySight(
				OwnerActor,
				SelfId,
				CandidateActor,
				CandidateActor->GetActorLocation(),
				AffordanceComp->StationLocationTag))
		{
			continue;
		}
		// Generic ownership-norm filter: never suggest another entity's private bed inside Slot 6.
		if (AffordanceComp->OwnershipNorm == EEGA_OwnershipNorm::PrivateOwned
			&& AffordanceComp->InteractableTag == EGA_Tags::Interactable_Bed
			&& !AffordanceComp->OwnerEntityId.IsNone()
			&& AffordanceComp->OwnerEntityId != SelfId)
		{
			continue;
		}

		FAffordanceEntry Entry;
		Entry.DistSq = DistSq;
		Entry.Description = AffordanceComp->DescribeAffordanceForPrompt(OwnerActor, FMath::Sqrt(DistSq));
		Candidates.Add(MoveTemp(Entry));
	}

	Candidates.Sort([](const FAffordanceEntry& A, const FAffordanceEntry& B)
	{
		return A.DistSq < B.DistSq;
	});

	const int32 Limit = FMath::Min(Candidates.Num(), MaxEntries);
	Results.Reserve(Limit);
	for (int32 Index = 0; Index < Limit; ++Index)
	{
		Results.Add(Candidates[Index].Description);
	}
	return Results;
}

FString UEGA_AgentComponent::FormatCurrentPostureSummary() const
{
	const TCHAR* PostureLabel = TEXT("Standing(站立)");
	switch (ReplicatedPosture)
	{
	case EEGA_NPCPosture::Sitting:		PostureLabel = TEXT("Sitting(坐姿)"); break;
	case EEGA_NPCPosture::Sleeping:		PostureLabel = TEXT("Sleeping(躺卧/睡眠)"); break;
	case EEGA_NPCPosture::Crouching:	PostureLabel = TEXT("Crouching(蹲姿)"); break;
	case EEGA_NPCPosture::Working:		PostureLabel = TEXT("Working(操作工位中)"); break;
	case EEGA_NPCPosture::Standing:
	default:
		break;
	}

	if (!ReplicatedActiveSmartObjectId.IsNone())
	{
		return FString::Printf(TEXT("%s | 正在占用SmartObject: %s"), PostureLabel, *ReplicatedActiveSmartObjectId.ToString());
	}
	return FString(PostureLabel);
}

bool UEGA_AgentComponent::HasAgentAuthority() const
{
	if (AuthorityOverrideForTesting.IsSet()) return AuthorityOverrideForTesting.GetValue();

	const UWorld* World = GetWorld();
	if (World && World->GetNetMode() == NM_Client) return false;

	const AActor* OwnerActor = GetOwner();
	if (!OwnerActor) return World != nullptr;
	return OwnerActor->HasAuthority();
}

void UEGA_AgentComponent::SetAuthorityOverrideForTesting(TOptional<bool> InAuthorityOverride)
{
	AuthorityOverrideForTesting = InAuthorityOverride;
}

FName UEGA_AgentComponent::ResolveEffectiveNPCId() const
{
	if (!NPCId.IsNone()) return NPCId;
	if (IsValid(CharacterCard) && !CharacterCard->NpcId.IsNone()) return CharacterCard->NpcId;
	if (const AActor* OwnerActor = GetOwner()) return OwnerActor->GetFName();
	return GetFName();
}

FEGA_PerceivedSubjectIdentity UEGA_AgentComponent::ResolveInterlocutorPerceivedIdentity(
	FName CanonicalPlayerSubjectKey,
	AActor* InitiatorActor) const
{
	const FName BaseTrueSubjectKey = !CanonicalPlayerSubjectKey.IsNone()
		? CanonicalPlayerSubjectKey
		: (IsValid(InitiatorActor) ? InitiatorActor->GetFName() : FName(TEXT("Player_Default")));

	FGameplayTagContainer MergedAppearanceTags;
	FGameplayTagContainer TargetStateTags;
	bool bForceDisguised = false;
	bool bFoundActorAppearancePort = false;

	UEGA_SensoryTranscriberComponent::CollectActorAppearanceAndStateTags(
		InitiatorActor,
		MergedAppearanceTags,
		TargetStateTags,
		bForceDisguised,
		&bFoundActorAppearancePort);

	if (!bFoundActorAppearancePort)
	{
		if (const UEGA_MCPBridgeSubsystem* MCPBridge = UEGA_MCPBridgeSubsystem::Get(this))
		{
			const TScriptInterface<IEGA_AppearancePort> WorldAppearancePort = MCPBridge->GetAppearancePort();
			const IEGA_AppearancePort* FallbackPort = WorldAppearancePort.GetInterface()
				? WorldAppearancePort.GetInterface()
				: Cast<IEGA_AppearancePort>(WorldAppearancePort.GetObject());
			if (FallbackPort)
			{
				FGameplayTagContainer PortTags;
				FallbackPort->GetActiveAppearanceTags(PortTags);
				MergedAppearanceTags.AppendTags(PortTags);
				bForceDisguised = bForceDisguised || FallbackPort->IsCurrentlyDisguised();
			}
		}
	}

	return UEGA_SensoryTranscriberComponent::ResolvePerceivedSubjectIdentity(
		BaseTrueSubjectKey,
		MergedAppearanceTags,
		TargetStateTags,
		bForceDisguised);
}

FName UEGA_AgentComponent::ResolveEffectiveDialogueSubjectKey(
	FName CanonicalPlayerSubjectKey,
	AActor* InitiatorActor) const
{
	return ResolveInterlocutorPerceivedIdentity(CanonicalPlayerSubjectKey, InitiatorActor).PerceivedSubjectKey;
}

void UEGA_AgentComponent::MountSmartObjectSlotSkills(
	const TArray<const UEGA_SkillDataAsset*>& SlotSkills,
	FGameplayTag NewLocationTag)
{
	if (!HasAgentAuthority()) return;

	MountedSlotSkills.Reset();
	for (const UEGA_SkillDataAsset* SkillAsset : SlotSkills)
	{
		if (IsValid(SkillAsset)) MountedSlotSkills.AddUnique(SkillAsset);
	}

	if (NewLocationTag.IsValid())
	{
		if (!bOverrodeLocationTagOnMount)
		{
			SavedLocationTagBeforeMount = CurrentLocationTag;
			bOverrodeLocationTagOnMount = true;
		}
		CurrentLocationTag = NewLocationTag;
	}
}

bool UEGA_AgentComponent::MountSkillsFromSmartObjectDefinition(const USmartObjectDefinition* Definition, int32 SlotIndex)
{
	if (!HasAgentAuthority() || !IsValid(Definition)) return false;

	TArray<const UEGA_SkillDataAsset*> ExtractedSkills;
	FGameplayTag StationLocationTag;
	if (!ExtractSkillsFromSmartObjectDefinition(Definition, SlotIndex, ExtractedSkills, StationLocationTag)) return false;

	MountSmartObjectSlotSkills(ExtractedSkills, StationLocationTag);
	return true;
}

void UEGA_AgentComponent::UnmountSmartObjectSlotSkills()
{
	if (!HasAgentAuthority()) return;

	MountedSlotSkills.Reset();
	if (bOverrodeLocationTagOnMount)
	{
		if (bOverrodeLocationTagOnJob)
		{
			// Preserve active job location while handing down baseline to job layer
			if (!SavedLocationTagBeforeJob.IsValid()) SavedLocationTagBeforeJob = SavedLocationTagBeforeMount;
		}
		else
		{
			CurrentLocationTag = SavedLocationTagBeforeMount;
		}
		SavedLocationTagBeforeMount = FGameplayTag();
		bOverrodeLocationTagOnMount = false;
	}
}

void UEGA_AgentComponent::AssignJobStation(
	AActor* StationActor,
	const TArray<const UEGA_SkillDataAsset*>& JobSkills,
	FGameplayTag JobLocationTag)
{
	if (!HasAgentAuthority() || !IsValid(StationActor)) return;

	AssignedWorkStationActor = StationActor;
	AssignedJobSkills.Reset();
	for (const UEGA_SkillDataAsset* SkillAsset : JobSkills)
	{
		if (IsValid(SkillAsset)) AssignedJobSkills.AddUnique(SkillAsset);
	}
	bHasActiveJobShift = true;

	if (JobLocationTag.IsValid())
	{
		if (!bOverrodeLocationTagOnJob)
		{
			SavedLocationTagBeforeJob = CurrentLocationTag;
			bOverrodeLocationTagOnJob = true;
		}
		CurrentLocationTag = JobLocationTag;
	}
}

void UEGA_AgentComponent::UnmountAssignedJobSkills()
{
	if (!HasAgentAuthority()) return;

	AssignedJobSkills.Reset();
	bHasActiveJobShift = false;
	if (bOverrodeLocationTagOnJob)
	{
		if (bOverrodeLocationTagOnMount)
		{
			// Slot override was applied on top of job location: transfer pre-job baseline so slot unmount restores cleanly
			SavedLocationTagBeforeMount = SavedLocationTagBeforeJob;
		}
		else
		{
			CurrentLocationTag = SavedLocationTagBeforeJob;
		}
		SavedLocationTagBeforeJob = FGameplayTag();
		bOverrodeLocationTagOnJob = false;
	}
}

void UEGA_AgentComponent::ClearJobStation(AActor* ExpectedStationActor)
{
	if (!HasAgentAuthority()) return;
	if (IsValid(ExpectedStationActor) && AssignedWorkStationActor.Get() != ExpectedStationActor) return;

	UnmountAssignedJobSkills();
	AssignedWorkStationActor.Reset();
}

void UEGA_AgentComponent::GatherAssignedJobSkills(TArray<const UEGA_SkillDataAsset*>& OutSkills) const
{
	OutSkills.Reset();
	for (const TObjectPtr<const UEGA_SkillDataAsset>& JobSkillPtr : AssignedJobSkills)
	{
		if (IsValid(JobSkillPtr)) OutSkills.AddUnique(JobSkillPtr.Get());
	}
}

void UEGA_AgentComponent::GatherActiveMountedSkills(TArray<const UEGA_SkillDataAsset*>& OutSkills) const
{
	OutSkills.Reset();

	const FEGA_FeatureConfig& Config = UEGA_DeveloperSettings::GetActiveConfig();
	if (!Config.CoreAndTier.bEnableEmergentAgentEngine) return;

	for (const TObjectPtr<UEGA_SkillDataAsset>& SkillPtr : InnateSkills)
	{
		if (IsValid(SkillPtr)) OutSkills.AddUnique(SkillPtr.Get());
	}

	if (Config.HarnessAndLorebook.bEnableProgressiveSkillMounting)
	{
		// Long-lived Job/Shift role skills stay mounted independently of transient StateTree work posture enter/exit!
		for (const TObjectPtr<const UEGA_SkillDataAsset>& JobSkillPtr : AssignedJobSkills)
		{
			if (IsValid(JobSkillPtr)) OutSkills.AddUnique(JobSkillPtr.Get());
		}

		for (const TObjectPtr<const UEGA_SkillDataAsset>& SlotSkillPtr : MountedSlotSkills)
		{
			if (IsValid(SlotSkillPtr)) OutSkills.AddUnique(SlotSkillPtr.Get());
		}

		for (const TObjectPtr<const UEGA_SkillDataAsset>& DynamicSkillPtr : ActiveDynamicTurnSkills)
		{
			if (IsValid(DynamicSkillPtr)) OutSkills.AddUnique(DynamicSkillPtr.Get());
		}

		for (const TPair<FGuid, TWeakObjectPtr<const UEGA_SkillDataAsset>>& Pair : DynamicTurnSkillsByToken)
		{
			if (const UEGA_SkillDataAsset* TurnSkill = Pair.Value.Get(); IsValid(TurnSkill))
			{
				OutSkills.AddUnique(TurnSkill);
			}
		}
	}
}

void UEGA_AgentComponent::RegisterDynamicSkillCandidate(UEGA_SkillDataAsset* SkillAsset)
{
	if (!HasAgentAuthority() || !IsValid(SkillAsset)) return;
	DynamicSkillCandidates.AddUnique(SkillAsset);
}

void UEGA_AgentComponent::UnregisterDynamicSkillCandidate(UEGA_SkillDataAsset* SkillAsset)
{
	if (!HasAgentAuthority() || !IsValid(SkillAsset)) return;
	DynamicSkillCandidates.Remove(SkillAsset);
}

void UEGA_AgentComponent::ClearDynamicSkillCandidates()
{
	if (!HasAgentAuthority()) return;
	DynamicSkillCandidates.Reset();
}

void UEGA_AgentComponent::GatherCandidateDynamicSkills(TArray<const UEGA_SkillDataAsset*>& OutSkills) const
{
	OutSkills.Reset();

	const FEGA_FeatureConfig& Config = UEGA_DeveloperSettings::GetActiveConfig();
	if (!Config.CoreAndTier.bEnableEmergentAgentEngine || !Config.HarnessAndLorebook.bEnableProgressiveSkillMounting) return;

	for (const TObjectPtr<UEGA_SkillDataAsset>& SkillPtr : DynamicSkillCandidates)
	{
		if (IsValid(SkillPtr))
		{
			OutSkills.AddUnique(SkillPtr.Get());
		}
	}
}

void UEGA_AgentComponent::SetActiveDynamicTurnSkill(const UEGA_SkillDataAsset* SkillAsset)
{
	if (!HasAgentAuthority() || !IsValid(SkillAsset)) return;
	ActiveDynamicTurnSkills.AddUnique(SkillAsset);
}

void UEGA_AgentComponent::ClearActiveDynamicTurnSkills()
{
	if (!HasAgentAuthority()) return;
	ActiveDynamicTurnSkills.Reset();
	DynamicTurnSkillsByToken.Reset();
}

void UEGA_AgentComponent::SetActiveDynamicTurnSkillForTurn(const FGuid& TurnToken, const UEGA_SkillDataAsset* SkillAsset)
{
	if (!HasAgentAuthority() || !TurnToken.IsValid() || !IsValid(SkillAsset)) return;
	DynamicTurnSkillsByToken.Add(TurnToken, SkillAsset);
}

void UEGA_AgentComponent::ClearActiveDynamicTurnSkillForTurn(const FGuid& TurnToken)
{
	if (!HasAgentAuthority() || !TurnToken.IsValid()) return;
	DynamicTurnSkillsByToken.Remove(TurnToken);
}

void UEGA_AgentComponent::GatherActiveToolSignatures(TArray<FEGA_MCPToolSignature>& OutTools) const
{
	GatherActiveToolSignaturesWithExtraSkill(OutTools, nullptr);
}

void UEGA_AgentComponent::GatherActiveToolSignaturesWithExtraSkill(
	TArray<FEGA_MCPToolSignature>& OutTools,
	const UEGA_SkillDataAsset* ExtraTurnSkill) const
{
	OutTools.Reset();

	const FEGA_FeatureConfig& Config = UEGA_DeveloperSettings::GetActiveConfig();
	if (!Config.CoreAndTier.bEnableEmergentAgentEngine) return;

	const int32 EffectiveToolCap = FMath::Clamp(
		Config.HarnessAndLorebook.MaxActiveMCPTools,
		0,
		FEGA_SovereigntyGateSolver::HardMaxActiveMCPTools);
	if (EffectiveToolCap <= 0) return;

	TArray<const UEGA_SkillDataAsset*> ActiveSkills;
	GatherActiveMountedSkills(ActiveSkills);
	if (IsValid(ExtraTurnSkill) && Config.HarnessAndLorebook.bEnableProgressiveSkillMounting)
	{
		ActiveSkills.AddUnique(ExtraTurnSkill);
	}

	for (const UEGA_SkillDataAsset* SkillAsset : ActiveSkills)
	{
		if (!IsValid(SkillAsset)) continue;

		for (const FEGA_MCPToolSignature& CandidateSig : SkillAsset->ToolSignatures)
		{
			if (OutTools.Num() >= EffectiveToolCap) return;

			const FString TrimmedName = CandidateSig.ToolName.TrimStartAndEnd();
			if (TrimmedName.IsEmpty()) continue;

			const bool bAlreadyRegistered = OutTools.ContainsByPredicate(
				[&TrimmedName](const FEGA_MCPToolSignature& Existing)
				{
					return Existing.ToolName.TrimStartAndEnd().Equals(TrimmedName, ESearchCase::IgnoreCase);
				});
			if (!bAlreadyRegistered)
			{
				OutTools.Add(CandidateSig);
			}
		}
	}
}

void UEGA_AgentComponent::ApplyAuthoritativeEmbodimentState(
	EEGA_FaceEmotion FaceEmotion,
	EEGA_MicroLeakEmotion LeakEmotion,
	EEGA_GestureIntent Gesture,
	FName TargetSubjectKey)
{
	if (!HasAgentAuthority()) return;

	ReplicatedEmbodiment.FaceEmotion = FaceEmotion;
	ReplicatedEmbodiment.LeakEmotion = LeakEmotion;
	ReplicatedEmbodiment.Gesture = Gesture;
	ReplicatedEmbodiment.ActiveTargetSubjectKey = TargetSubjectKey;
	++ReplicatedEmbodiment.EmbodimentSequence;

	if (AActor* OwnerActor = GetOwner())
	{
		OwnerActor->ForceNetUpdate();
	}

	OnRep_EmbodimentState();
	SyncAuthoritativeMotionStyle();
}

void UEGA_AgentComponent::ApplySpeculativePreTTFTEmbodiment(
	EEGA_FaceEmotion ReflexEmotion,
	EEGA_GestureIntent ReflexGesture,
	FName TargetSubjectKey)
{
	if (!HasAgentAuthority()) return;

	const FEGA_FeatureConfig& Config = UEGA_DeveloperSettings::GetActiveConfig();
	if (!Config.CoreAndTier.bEnableEmergentAgentEngine
		|| !Config.SensoryAndAntiAbuse.bEnableSystem1Classifier
		|| !Config.SensoryAndAntiAbuse.bEnablePreTTFTReflexEmbodiment)
	{
		return;
	}

	const EEGA_VocalFillerKind FillerKind = FEGA_MotionStyleHelpers::ResolveSystem1VocalFiller(ReflexEmotion, 0.0f);
	if (FillerKind != EEGA_VocalFillerKind::None && Config.EmbodimentAndLOD.bEnableStreamingChunkedTTS)
	{
		Multicast_TriggerPreTTFTVocalFiller(FillerKind, ReflexEmotion);
	}

	if (ReflexEmotion == EEGA_FaceEmotion::Neutral && ReflexGesture == EEGA_GestureIntent::None) return;

	ApplyAuthoritativeEmbodimentState(
		ReflexEmotion,
		EEGA_MicroLeakEmotion::None,
		ReflexGesture,
		TargetSubjectKey);
}

void UEGA_AgentComponent::OnRep_EmbodimentState()
{
	OnEmbodimentUpdated.Broadcast(ReplicatedEmbodiment);
}

void UEGA_AgentComponent::Multicast_BroadcastSpeechSentence_Implementation(
	const FString& SentenceText,
	EEGA_FaceEmotion Emotion,
	uint32 TurnSequence)
{
	const FString CleanSentence = FEGA_PromptAssembler::SanitizeSpokenSpeech(SentenceText, 0);
	if (CleanSentence.IsEmpty()) return;
	OnSpeechSentenceReceived.Broadcast(CleanSentence, Emotion, TurnSequence);
}

void UEGA_AgentComponent::Multicast_NotifyDialogueSelfEnded_Implementation(
	FName InNPCId,
	AActor* InInitiatorActor,
	bool bImmediateUrgent,
	const FString& Reason)
{
	OnDialogueSelfEnded.Broadcast(InNPCId, InInitiatorActor, bImmediateUrgent, Reason);
}

void UEGA_AgentComponent::TriggerDialogueSelfEndAuthoritative(
	AActor* InitiatorActor,
	bool bImmediateUrgent,
	const FString& Reason)
{
	if (!HasAgentAuthority()) return;

	AActor* EffectiveInitiator = IsValid(InitiatorActor) ? InitiatorActor : ActiveDialogueInterlocutorActor.Get();
	const FName EffectiveNPCId = ResolveEffectiveNPCId();

	// Release active dialogue lock immediately on server so State_ActiveDialogue exits and queued locomotion/combat/flee runs NOW!
	ClearActiveDialogueSession(EffectiveInitiator);

	if (UEGA_HarnessWorldSubsystem* HarnessSub = UEGA_HarnessWorldSubsystem::Get(this))
	{
		if (IEGA_DialoguePresentationPort* PresPort = HarnessSub->GetDialoguePresentationPort().GetInterface())
		{
			if (bImmediateUrgent)
			{
				PresPort->DismissDialoguePresentation(GetOwner(), EffectiveInitiator);
			}
			else
			{
				PresPort->ReleaseConversationLockKeepBubble(GetOwner(), EffectiveInitiator, LastProactiveSpeechText, 3.5f);
			}
		}
		HarnessSub->OnConversationReleaseRequestedNative.Broadcast(
			GetOwner(),
			EffectiveInitiator,
			LastProactiveSpeechText,
			bImmediateUrgent ? 0.0f : 3.5f);
	}

	OnConversationReleaseRequested.Broadcast(
		GetOwner(),
		EffectiveInitiator,
		LastProactiveSpeechText,
		bImmediateUrgent ? 0.0f : 3.5f);

	Multicast_NotifyDialogueSelfEnded(EffectiveNPCId, EffectiveInitiator, bImmediateUrgent, Reason);
}

void UEGA_AgentComponent::SetDefaultStateTreeAsset(TSoftObjectPtr<UStateTree> InDefaultStateTreeAsset)
{
	DefaultStateTreeAsset = MoveTemp(InDefaultStateTreeAsset);
}

void UEGA_AgentComponent::SetStateTreeAssetOverride(TSoftObjectPtr<UStateTree> InStateTreeAsset)
{
	OverrideStateTreeAsset = MoveTemp(InStateTreeAsset);
}

TSoftObjectPtr<UStateTree> UEGA_AgentComponent::ResolveDefaultStateTreeAsset() const
{
	if (!OverrideStateTreeAsset.IsNull()) return OverrideStateTreeAsset;
	if (!DefaultStateTreeAsset.IsNull()) return DefaultStateTreeAsset;
	return TSoftObjectPtr<UStateTree>(FSoftObjectPath(TEXT("/EmbodiedGameAgent/AI/ST_EGA_NPCMaster.ST_EGA_NPCMaster")));
}

UStateTreeComponent* UEGA_AgentComponent::ResolveStateTreeComponent() const
{
	AActor* OwnerActor = GetOwner();
	if (!IsValid(OwnerActor)) return nullptr;

	if (UStateTreeComponent* DirectComp = OwnerActor->FindComponentByClass<UStateTreeComponent>()) return DirectComp;

	if (const APawn* OwnerPawn = Cast<APawn>(OwnerActor))
	{
		if (const AController* OwnerController = OwnerPawn->GetController())
		{
			if (UStateTreeComponent* ControllerComp = OwnerController->FindComponentByClass<UStateTreeComponent>()) return ControllerComp;
		}
	}

	if (const AController* OwnerController = Cast<AController>(OwnerActor))
	{
		if (const APawn* PossessedPawn = OwnerController->GetPawn())
		{
			if (UStateTreeComponent* PawnComp = PossessedPawn->FindComponentByClass<UStateTreeComponent>()) return PawnComp;
		}
	}

	return nullptr;
}

bool UEGA_AgentComponent::HasActiveStateTree() const
{
	const UStateTreeComponent* StateTreeComp = ResolveStateTreeComponent();
	return IsValid(StateTreeComp) && StateTreeComp->IsRunning() && !StateTreeComp->IsPaused();
}

void UEGA_AgentComponent::SetReplicatedActiveStateTreeStateName(FName InStateName)
{
	if (!HasAgentAuthority()) return;
	if (ReplicatedActiveStateTreeStateName == InStateName) return;
	ReplicatedActiveStateTreeStateName = InStateName;
}

void UEGA_AgentComponent::RefreshActiveStateTreeStateName()
{
	if (!HasAgentAuthority()) return;

	const UStateTreeComponent* StateTreeComp = ResolveStateTreeComponent();
	if (!IsValid(StateTreeComp) || !StateTreeComp->IsRunning())
	{
		SetReplicatedActiveStateTreeStateName(NAME_None);
		return;
	}

#if WITH_GAMEPLAY_DEBUGGER
	const TArray<FName> ActiveStates = StateTreeComp->GetActiveStateNames();
	for (int32 Index = ActiveStates.Num() - 1; Index >= 0; --Index)
	{
		if (!ActiveStates[Index].IsNone())
		{
			SetReplicatedActiveStateTreeStateName(ActiveStates[Index]);
			return;
		}
	}
#endif
}

FString UEGA_AgentComponent::GetActiveStateTreeStateDebugString() const
{
	if (HasAgentAuthority())
	{
		const UStateTreeComponent* StateTreeComp = ResolveStateTreeComponent();
		if (IsValid(StateTreeComp))
		{
			if (!StateTreeComp->IsRunning()) return TEXT("Stopped");
			if (StateTreeComp->IsPaused()) return TEXT("Paused");

#if WITH_GAMEPLAY_DEBUGGER
			const TArray<FName> ActiveStates = StateTreeComp->GetActiveStateNames();
			for (int32 Index = ActiveStates.Num() - 1; Index >= 0; --Index)
			{
				if (!ActiveStates[Index].IsNone()) return ActiveStates[Index].ToString();
			}
#endif
			if (!ReplicatedActiveStateTreeStateName.IsNone()) return ReplicatedActiveStateTreeStateName.ToString();
			return TEXT("Running");
		}
	}

	if (!ReplicatedActiveStateTreeStateName.IsNone()) return ReplicatedActiveStateTreeStateName.ToString();
	return TEXT("None");
}

void UEGA_AgentComponent::SyncReplicatedActionQueueTelemetry()
{
	if (!HasAgentAuthority()) return;

	ReplicatedActionQueueDepth = ActionPlanQueue.Num();
	ReplicatedActiveActionPlanName = (!ActionPlanQueue.IsEmpty() && !ActionPlanQueue[0].ActionName.IsEmpty())
		? FName(*ActionPlanQueue[0].ActionName)
		: NAME_None;
}

void UEGA_AgentComponent::SendActionPlanExecuteEventToStateTree(const FInstancedStruct& OptionalPayload)
{
	UStateTreeComponent* StateTreeComp = ResolveStateTreeComponent();
	if (!IsValid(StateTreeComp) || !StateTreeComp->IsRunning()) return;

	const FName OriginNPCId = ResolveEffectiveNPCId();
	const FStateTreeEvent EventToSend(EGA_Tags::StateTreeEvent_ActionPlan_Execute, FConstStructView(OptionalPayload), OriginNPCId);
	StateTreeComp->SendStateTreeEvent(EventToSend);
}

bool UEGA_AgentComponent::EnqueueActionPlan(const FEGA_QueuedActionPlan& InPlan, bool bSendStateTreeEvent)
{
	if (!HasAgentAuthority() || InPlan.Steps.IsEmpty()) return false;

	FEGA_QueuedActionPlan PlanToEnqueue = InPlan;
	if (!PlanToEnqueue.PlanId.IsValid()) PlanToEnqueue.PlanId = FGuid::NewGuid();
	PlanToEnqueue.CurrentStepIndex = FMath::Clamp(PlanToEnqueue.CurrentStepIndex, 0, FMath::Max(0, PlanToEnqueue.Steps.Num() - 1));
	PlanToEnqueue.bPaused = false;

	if (PlanToEnqueue.bYieldActiveDialogueOnEnqueue && bInActiveDialogueSession)
	{
		TGuardValue<bool> SuppressWakeGuard(bSuppressDialogueEndOpenTaskWake, true);
		RequestYieldDialogueForTask(true);
		TriggerDialogueSelfEndAuthoritative(
			ActiveDialogueInterlocutorActor.Get(),
			/*bImmediateUrgent=*/false,
			TEXT("task_departure_yield"));
	}

	if (PlanToEnqueue.Priority == EEGA_ActionPlanPriority::High_MCP_Command)
	{
		SetAwaitingDeliberation(false);
		// Refactor 3: High-priority MCP commands clear stale lower-priority plans and preempt immediately!
		if ((ReplicatedPosture == EEGA_NPCPosture::Sitting || ReplicatedPosture == EEGA_NPCPosture::Sleeping)
			&& !PlanToEnqueue.Steps.IsEmpty()
			&& (PlanToEnqueue.Steps[0].TargetActorId.IsNone() || PlanToEnqueue.Steps[0].TargetActorId != ReplicatedActiveSmartObjectId))
		{
			ReleaseActiveSmartObjectClaim();
			SetAuthoritativePosture(EEGA_NPCPosture::Standing);
		}
		ActionPlanQueue.Reset();
		ActionPlanQueue.Add(MoveTemp(PlanToEnqueue));
		SyncReplicatedActionQueueTelemetry();
		if (bSendStateTreeEvent) SendActionPlanExecuteEventToStateTree(ActionPlanQueue[0].IntentPayload);
		return true;
	}

	// Avoid enqueuing duplicate non-high plans with the same ActionName & Priority
	const bool bDuplicateExists = ActionPlanQueue.ContainsByPredicate(
		[&PlanToEnqueue](const FEGA_QueuedActionPlan& Existing)
		{
			return Existing.Priority == PlanToEnqueue.Priority
				&& Existing.ActionName.Equals(PlanToEnqueue.ActionName, ESearchCase::IgnoreCase);
		});
	if (bDuplicateExists) return false;

	// Determine insertion index preserving priority order without displacing an active running equal/higher plan at [0]
	int32 InsertIndex = ActionPlanQueue.Num();
	for (int32 Idx = 0; Idx < ActionPlanQueue.Num(); ++Idx)
	{
		const bool bIsActiveRunningFront = (Idx == 0 && ActionPlanQueue[Idx].bStarted && !ActionPlanQueue[Idx].bPaused);
		if (PlanToEnqueue.Priority > ActionPlanQueue[Idx].Priority && !bIsActiveRunningFront)
		{
			InsertIndex = Idx;
			break;
		}
	}

	if (ActionPlanQueue.Num() >= MaxActionQueueCapacity)
	{
		// Only evict the lowest-priority back item if the incoming plan strictly outranks it
		if (PlanToEnqueue.Priority <= ActionPlanQueue.Last().Priority) return false;
		ActionPlanQueue.Pop();
		InsertIndex = FMath::Min(InsertIndex, ActionPlanQueue.Num());
	}

	ActionPlanQueue.Insert(MoveTemp(PlanToEnqueue), InsertIndex);
	SyncReplicatedActionQueueTelemetry();

	if (bSendStateTreeEvent && !bInActiveDialogueSession && InsertIndex == 0 && !ActionPlanQueue[0].bPaused)
	{
		SendActionPlanExecuteEventToStateTree(ActionPlanQueue[0].IntentPayload);
	}
	return true;
}

bool UEGA_AgentComponent::PauseActiveActionPlan()
{
	if (!HasAgentAuthority() || ActionPlanQueue.IsEmpty()) return false;
	if (ActionPlanQueue[0].Priority >= EEGA_ActionPlanPriority::High_MCP_Command) return false;
	if (ActionPlanQueue[0].bPaused) return true;

	ActionPlanQueue[0].bPaused = true;
	SyncReplicatedActionQueueTelemetry();
	return true;
}

bool UEGA_AgentComponent::ResumePausedActionPlan(bool bSendStateTreeEvent)
{
	if (!HasAgentAuthority() || ActionPlanQueue.IsEmpty()) return false;
	if (!ActionPlanQueue[0].bPaused) return false;

	ActionPlanQueue[0].bPaused = false;
	SyncReplicatedActionQueueTelemetry();
	if (bSendStateTreeEvent && !bInActiveDialogueSession)
	{
		SendActionPlanExecuteEventToStateTree(ActionPlanQueue[0].IntentPayload);
	}
	return true;
}

bool UEGA_AgentComponent::HasExecutableActionPlan() const
{
	return !ActionPlanQueue.IsEmpty()
		&& !ActionPlanQueue[0].bPaused
		&& ActionPlanQueue[0].HasRemainingSteps();
}

bool UEGA_AgentComponent::HasPausedActionPlan() const
{
	return !ActionPlanQueue.IsEmpty() && ActionPlanQueue[0].bPaused;
}

bool UEGA_AgentComponent::HasRunningHighPriorityActionPlan() const
{
	return !ActionPlanQueue.IsEmpty()
		&& !ActionPlanQueue[0].bPaused
		&& ActionPlanQueue[0].Priority >= EEGA_ActionPlanPriority::High_MCP_Command
		&& ActionPlanQueue[0].HasRemainingSteps();
}

void UEGA_AgentComponent::CompleteActiveActionPlan()
{
	if (!HasAgentAuthority() || ActionPlanQueue.IsEmpty()) return;

	ActionPlanQueue.RemoveAt(0);
	SyncReplicatedActionQueueTelemetry();
}

void UEGA_AgentComponent::FailActiveActionPlan(const FString& Reason)
{
	if (!HasAgentAuthority()) return;

	if (!ActionPlanQueue.IsEmpty())
	{
		SetLastPhysicalFailureDetails(ActionPlanQueue[0].ActionName, Reason);
		ActionPlanQueue.RemoveAt(0);
	}
	SyncReplicatedActionQueueTelemetry();
}

void UEGA_AgentComponent::ClearActionPlanQueue()
{
	if (!HasAgentAuthority()) return;
	ActionPlanQueue.Reset();
	SyncReplicatedActionQueueTelemetry();
}

void UEGA_AgentComponent::MarkGossipWalkCompleted(double CurrentWorldSeconds, float CooldownSeconds)
{
	if (!HasAgentAuthority()) return;
	GossipWalkCooldownUntilWorldSeconds = CurrentWorldSeconds + FMath::Max(0.0, static_cast<double>(CooldownSeconds));
	CachedGossipPeerValidUntilWorldSeconds = -1.0;
}

bool UEGA_AgentComponent::IsGossipWalkOnCooldown(double CurrentWorldSeconds) const
{
	return GossipWalkCooldownUntilWorldSeconds > 0.0 && CurrentWorldSeconds < GossipWalkCooldownUntilWorldSeconds;
}

void UEGA_AgentComponent::MarkTomorrowGoalRetryCooldown(double CurrentWorldSeconds, float CooldownSeconds)
{
	if (!HasAgentAuthority()) return;
	TomorrowGoalRetryCooldownUntilWorldSeconds = CurrentWorldSeconds + FMath::Max(0.0, static_cast<double>(CooldownSeconds));
}

bool UEGA_AgentComponent::IsTomorrowGoalOnRetryCooldown(double CurrentWorldSeconds) const
{
	return TomorrowGoalRetryCooldownUntilWorldSeconds > 0.0 && CurrentWorldSeconds < TomorrowGoalRetryCooldownUntilWorldSeconds;
}

bool UEGA_AgentComponent::TryGetCachedGossipPeerAvailable(double CurrentWorldSeconds, bool& bOutHasPeer) const
{
	if (CachedGossipPeerValidUntilWorldSeconds > 0.0 && CurrentWorldSeconds < CachedGossipPeerValidUntilWorldSeconds)
	{
		bOutHasPeer = bCachedGossipPeerAvailable;
		return true;
	}
	return false;
}

void UEGA_AgentComponent::CacheGossipPeerAvailable(double CurrentWorldSeconds, bool bInHasPeer, float CacheDurationSeconds) const
{
	bCachedGossipPeerAvailable = bInHasPeer;
	CachedGossipPeerValidUntilWorldSeconds = CurrentWorldSeconds + FMath::Max(0.0, static_cast<double>(CacheDurationSeconds));
}

void UEGA_AgentComponent::SetAutonomousGossipZoneConstraint(
	const FVector& InHomeLocation,
	float InMaxRadiusCm,
	bool bInAllowGossipWalk,
	bool bInRestrictToSameLocationTag)
{
	AutonomousHomeLocation = InHomeLocation;
	bHasAutonomousHomeLocation = true;
	AutonomousGossipHomeRadiusCm = FMath::Max(0.0f, InMaxRadiusCm);
	bAllowAutonomousGossipWalk = bInAllowGossipWalk;
	bRestrictGossipPeersToSameLocationTag = bInRestrictToSameLocationTag;
	CachedGossipPeerValidUntilWorldSeconds = -1.0;
}

FVector UEGA_AgentComponent::GetAutonomousHomeLocation() const
{
	if (bHasAutonomousHomeLocation) return AutonomousHomeLocation;
	if (const AActor* OwnerActor = GetOwner(); IsValid(OwnerActor)) return OwnerActor->GetActorLocation();
	return FVector::ZeroVector;
}

void UEGA_AgentComponent::DispatchIntentToStateTree(FGameplayTag EventTag, const FInstancedStruct& Payload)
{
	if (!HasAgentAuthority() || !EventTag.IsValid()) return;

	LastPhysicalFailureActionName.Reset();
	LastPhysicalFailureReason.Reset();

	if (!LastDispatchedTargetActor.IsValid() && ActiveDialogueInterlocutorActor.IsValid())
	{
		LastDispatchedTargetActor = ActiveDialogueInterlocutorActor;
		LastDispatchedTargetSubjectKey = ActiveDialogueSubjectKey;
	}

	const FName OriginNPCId = ResolveEffectiveNPCId();
	if (EventTag == EGA_Tags::StateTreeEvent_System_IgnorePlayer)
	{
		if (UStateTreeComponent* StateTreeComp = ResolveStateTreeComponent(); IsValid(StateTreeComp) && StateTreeComp->IsRunning())
		{
			const FStateTreeEvent EventToSend(EventTag, FConstStructView(Payload), OriginNPCId);
			StateTreeComp->SendStateTreeEvent(EventToSend);
		}
	}
	else
	{
		// Refactor 1 & 3: Package data-driven HTN-lite Action Plan into High_MCP_Command slot and route via ONE unified event!
		const FEGA_QueuedActionPlan Plan = FEGA_ActionPlanBuilder::BuildPlanFromDispatchedIntent(EventTag, Payload);
		EnqueueActionPlan(Plan, /*bSendStateTreeEvent=*/false);
		SendActionPlanExecuteEventToStateTree(Payload);
	}

	OnStateTreeIntentDispatched.Broadcast(EventTag, Payload);
}

void UEGA_AgentComponent::SetLastPhysicalFailureDetails(const FString& ActionName, const FString& FailureReason)
{
	if (!HasAgentAuthority()) return;
	const FString TrimmedAction = ActionName.TrimStartAndEnd();
	const FString TrimmedReason = FailureReason.TrimStartAndEnd();
	if (!TrimmedAction.IsEmpty()) LastPhysicalFailureActionName = TrimmedAction;
	if (!TrimmedReason.IsEmpty()) LastPhysicalFailureReason = TrimmedReason;
}

void UEGA_AgentComponent::ReportActionFailure(const FString& ActionName, const FString& FailureReason)
{
	if (!HasAgentAuthority()) return;

	UEGA_HarnessWorldSubsystem* HarnessSub = UEGA_HarnessWorldSubsystem::Get(this);
	if (!HarnessSub) return;

	const FName EffectiveNPCId = ResolveEffectiveNPCId();
	if (EffectiveNPCId.IsNone()) return;

	FString EffectiveAction = ActionName.TrimStartAndEnd();
	if (EffectiveAction.IsEmpty()) EffectiveAction = LastPhysicalFailureActionName.TrimStartAndEnd();
	if (EffectiveAction.IsEmpty()) EffectiveAction = TEXT("UnknownAction");

	FString TrimmedReason = FailureReason.TrimStartAndEnd();
	if (TrimmedReason.IsEmpty()) TrimmedReason = LastPhysicalFailureReason.TrimStartAndEnd();
	if (TrimmedReason.IsEmpty()) TrimmedReason = TEXT("ExecutionFailed");

	SetLastPhysicalFailureDetails(EffectiveAction, TrimmedReason);

	const bool bAlreadyBracketFormatted =
		TrimmedReason.StartsWith(TEXT("[ActionFailed:")) ||
		TrimmedReason.StartsWith(TEXT("[SovereigntyRejected:"));
	const FString FormattedDirective = bAlreadyBracketFormatted
		? TrimmedReason
		: FString::Printf(TEXT("[ActionFailed: %s, Reason: %s]"), *EffectiveAction, *TrimmedReason);

	HarnessSub->ReportNPCActionFailure(EffectiveNPCId, EffectiveAction, FormattedDirective);
}

bool UEGA_AgentComponent::TriggerProactiveActionFailureSpeak(
	const FString& ActionName,
	const FString& FailureReason,
	AActor* TargetInterlocutorActor,
	FName OverrideSubjectKey)
{
	if (!HasAgentAuthority()) return false;
	if (IsCombatLLMInferenceSuspended()) return false;

	UEGA_HarnessWorldSubsystem* HarnessSub = UEGA_HarnessWorldSubsystem::Get(this);
	if (!HarnessSub) return false;

	const FName EffectiveNPCId = ResolveEffectiveNPCId();
	if (EffectiveNPCId.IsNone()) return false;

	FString EffectiveAction = ActionName.TrimStartAndEnd();
	if (EffectiveAction.IsEmpty()) EffectiveAction = LastPhysicalFailureActionName.TrimStartAndEnd();
	if (EffectiveAction.IsEmpty()) EffectiveAction = TEXT("UnknownAction");

	FString TrimmedReason = FailureReason.TrimStartAndEnd();
	if (TrimmedReason.IsEmpty()) TrimmedReason = LastPhysicalFailureReason.TrimStartAndEnd();
	if (TrimmedReason.IsEmpty()) TrimmedReason = TEXT("ExecutionFailed");

	ReportActionFailure(EffectiveAction, TrimmedReason);

	AActor* ResolvedInterlocutor = IsValid(TargetInterlocutorActor)
		? TargetInterlocutorActor
		: GetCurrentSubjectTargetActor();

	FName EffectiveSubjectKey = OverrideSubjectKey;
	if (EffectiveSubjectKey.IsNone()) EffectiveSubjectKey = ActiveDialogueSubjectKey;
	if (EffectiveSubjectKey.IsNone()) EffectiveSubjectKey = LastDispatchedTargetSubjectKey;
	if (EffectiveSubjectKey.IsNone()) EffectiveSubjectKey = ReplicatedEmbodiment.ActiveTargetSubjectKey;
	if (EffectiveSubjectKey.IsNone() && IsValid(ResolvedInterlocutor))
	{
		EffectiveSubjectKey = ResolveEffectiveDialogueSubjectKey(NAME_None, ResolvedInterlocutor);
	}
	if (EffectiveSubjectKey.IsNone()) EffectiveSubjectKey = FName(TEXT("Player_Default"));

	const FString FormattedDirective =
		TrimmedReason.StartsWith(TEXT("[ActionFailed:")) || TrimmedReason.StartsWith(TEXT("[SovereigntyRejected:"))
		? TrimmedReason
		: FString::Printf(TEXT("[ActionFailed: %s, Reason: %s]"), *EffectiveAction, *TrimmedReason);

	if (IsValid(ResolvedInterlocutor))
	{
		ReplicatedGazeTargetActor = ResolvedInterlocutor;
		if (ReplicatedPosture == EEGA_NPCPosture::Standing)
		{
			if (AActor* OwnerActor = GetOwner(); IsValid(OwnerActor))
			{
				FVector ToPlayer = ResolvedInterlocutor->GetActorLocation() - OwnerActor->GetActorLocation();
				ToPlayer.Z = 0.0f;
				if (!ToPlayer.IsNearlyZero(10.0f))
				{
					OwnerActor->SetActorRotation(FRotator(0.0f, ToPlayer.Rotation().Yaw, 0.0f));
				}
			}
		}
	}

	FEGA_DialogueTurnRequest TurnReq;
	TurnReq.NPCId = EffectiveNPCId;
	TurnReq.SubjectKey = EffectiveSubjectKey;
	TurnReq.RawPlayerInput.Reset();
	TurnReq.InitiatorActor = ResolvedInterlocutor;
	TurnReq.CharacterCard = CharacterCard;
	TurnReq.Lorebook = Lorebook;
	GatherActiveMountedSkills(TurnReq.MountedSkills);
	TurnReq.ActiveNPCStateTags = ActiveStateTags;
	TurnReq.ActiveWorldTags = ActiveWorldTags;
	TurnReq.CurrentLocationTag = CurrentLocationTag;
	TurnReq.AuthorizedKnowledgeTags = AuthorizedKnowledgeTags;
	TurnReq.CognitiveLOD = CognitiveLOD;
	TurnReq.CurrentPostureSummary = FormatCurrentPostureSummary();
	TurnReq.NearbyAffordanceSummaries = GatherNearbySmartObjectAffordances(1200.0f, 4);
	TurnReq.AdditionalDepthZero.CustomImperativeText = TEXT("你刚才亲自执行的物理动作受阻失败，请只用 1 句简短自然口语（<=35字）向眼前玩家说明情况并致歉；严禁长篇大论或重复触发动作，mcp_tool_call 必须填 \"none\"。");
	TurnReq.bIsProactiveSystemFollowup = true;

	const UEGA_SensoryTranscriberComponent* SensoryComp = GetOwner()
		? GetOwner()->FindComponentByClass<UEGA_SensoryTranscriberComponent>()
		: nullptr;
	if (IsValid(SensoryComp) && SensoryComp->IsSymbolicPerceptionEnabled())
	{
		TurnReq.RecentPerceptionAtoms = SensoryComp->GetRecentPerceptionAtomsWithinConfiguredRadius();
	}

	struct FProactiveStreamState
	{
		bool bEmbodimentCommitted = false;
		uint32 CapturedTurnSequence = 0;
	};
	const TSharedRef<FProactiveStreamState> StreamState = MakeShared<FProactiveStreamState>();
	const TWeakObjectPtr<UEGA_AgentComponent> SelfWeak(this);

	FEGA_AsyncDialogueTurnCallbacks AsyncCallbacks;
	AsyncCallbacks.StreamCallbacks.OnPreSpeechEmbodimentReady.BindLambda(
		[SelfWeak, StreamState, EffectiveSubjectKey](const FEGA_ActorStreamOutput& EmbodimentSnapshot)
		{
			UEGA_AgentComponent* Self = SelfWeak.Get();
			if (!IsValid(Self) || StreamState->bEmbodimentCommitted) return;

			Self->ApplyAuthoritativeEmbodimentState(
				EmbodimentSnapshot.FaceEmotion,
				EmbodimentSnapshot.LeakEmotion,
				EmbodimentSnapshot.Gesture,
				EffectiveSubjectKey);
			StreamState->bEmbodimentCommitted = true;
			StreamState->CapturedTurnSequence = Self->ReplicatedEmbodiment.EmbodimentSequence;
		});

	AsyncCallbacks.StreamCallbacks.OnSpeechSentenceChunk.BindLambda(
		[SelfWeak, StreamState](const FString& SentenceChunk, int32 /*SentenceIndex*/, bool /*bIsFinalFlush*/)
		{
			UEGA_AgentComponent* Self = SelfWeak.Get();
			if (!IsValid(Self) || SentenceChunk.IsEmpty()) return;

			const uint32 EffectiveSequence = StreamState->bEmbodimentCommitted
				? StreamState->CapturedTurnSequence
				: Self->ReplicatedEmbodiment.EmbodimentSequence;
			Self->Multicast_BroadcastSpeechSentence(SentenceChunk, Self->ReplicatedEmbodiment.FaceEmotion, EffectiveSequence);
		});

	AsyncCallbacks.StreamCallbacks.OnCompleted.BindLambda(
		[SelfWeak, StreamState, EffectiveNPCId, EffectiveSubjectKey, FormattedDirective](
			const FEGA_InferenceCompletionResult& CompletionResult)
		{
			UEGA_AgentComponent* Self = SelfWeak.Get();
			if (!IsValid(Self)) return;

			if (CompletionResult.bSuccess && !StreamState->bEmbodimentCommitted)
			{
				Self->ApplyAuthoritativeEmbodimentState(
					CompletionResult.ActorOutput.FaceEmotion,
					CompletionResult.ActorOutput.LeakEmotion,
					CompletionResult.ActorOutput.Gesture,
					EffectiveSubjectKey);
				StreamState->bEmbodimentCommitted = true;
			}

			if (CompletionResult.bSuccess)
			{
				Self->LastProactiveSpeechText = CompletionResult.ActorOutput.Speech;
				Self->OnProactiveSpeechTriggered.Broadcast(EffectiveNPCId, FormattedDirective, Self->LastProactiveSpeechText);
			}
		});

	FEGA_HarnessTurnResult DispatchResult;
	const EEGA_HarnessTurnStatus Status = HarnessSub->BeginAsyncPlayerDialogueTurn(TurnReq, AsyncCallbacks, &DispatchResult);
	return Status == EEGA_HarnessTurnStatus::Accepted;
}

bool UEGA_AgentComponent::TriggerProactiveActionCompletionSpeak(
	const FString& ActionName,
	const FString& OutcomeSummary,
	AActor* TargetInterlocutorActor,
	FName OverrideSubjectKey)
{
	if (!HasAgentAuthority()) return false;
	if (IsCombatLLMInferenceSuspended()) return false;

	UEGA_HarnessWorldSubsystem* HarnessSub = UEGA_HarnessWorldSubsystem::Get(this);
	if (!HarnessSub) return false;

	const FName EffectiveNPCId = ResolveEffectiveNPCId();
	if (EffectiveNPCId.IsNone()) return false;

	FString EffectiveAction = ActionName.TrimStartAndEnd();
	if (EffectiveAction.IsEmpty()) EffectiveAction = TEXT("EmbodiedAction");

	FString EffectiveOutcome = OutcomeSummary.TrimStartAndEnd();
	if (EffectiveOutcome.IsEmpty()) EffectiveOutcome = TEXT("CompletedSuccessfully");

	AActor* ResolvedInterlocutor = IsValid(TargetInterlocutorActor)
		? TargetInterlocutorActor
		: GetCurrentSubjectTargetActor();

	FName EffectiveSubjectKey = OverrideSubjectKey;
	if (EffectiveSubjectKey.IsNone()) EffectiveSubjectKey = ActiveDialogueSubjectKey;
	if (EffectiveSubjectKey.IsNone()) EffectiveSubjectKey = LastDispatchedTargetSubjectKey;
	if (EffectiveSubjectKey.IsNone()) EffectiveSubjectKey = ReplicatedEmbodiment.ActiveTargetSubjectKey;
	if (EffectiveSubjectKey.IsNone() && IsValid(ResolvedInterlocutor))
	{
		EffectiveSubjectKey = ResolveEffectiveDialogueSubjectKey(NAME_None, ResolvedInterlocutor);
	}
	if (EffectiveSubjectKey.IsNone()) EffectiveSubjectKey = FName(TEXT("Player_Default"));

	const FString FormattedDirective = FString::Printf(
		TEXT("[ActionSucceeded: %s, Outcome: %s]"),
		*EffectiveAction,
		*EffectiveOutcome);

	if (IsValid(ResolvedInterlocutor))
	{
		ReplicatedGazeTargetActor = ResolvedInterlocutor;
		if (ReplicatedPosture == EEGA_NPCPosture::Standing)
		{
			if (AActor* OwnerActor = GetOwner(); IsValid(OwnerActor))
			{
				FVector ToPlayer = ResolvedInterlocutor->GetActorLocation() - OwnerActor->GetActorLocation();
				ToPlayer.Z = 0.0f;
				if (!ToPlayer.IsNearlyZero(10.0f))
				{
					OwnerActor->SetActorRotation(FRotator(0.0f, ToPlayer.Rotation().Yaw, 0.0f));
				}
			}
		}
	}

	FEGA_DialogueTurnRequest TurnReq;
	TurnReq.NPCId = EffectiveNPCId;
	TurnReq.SubjectKey = EffectiveSubjectKey;
	TurnReq.RawPlayerInput.Reset();
	TurnReq.InitiatorActor = ResolvedInterlocutor;
	TurnReq.CharacterCard = CharacterCard;
	TurnReq.Lorebook = Lorebook;
	GatherActiveMountedSkills(TurnReq.MountedSkills);
	TurnReq.ActiveNPCStateTags = ActiveStateTags;
	TurnReq.ActiveWorldTags = ActiveWorldTags;
	TurnReq.CurrentLocationTag = CurrentLocationTag;
	TurnReq.AuthorizedKnowledgeTags = AuthorizedKnowledgeTags;
	TurnReq.CognitiveLOD = CognitiveLOD;
	TurnReq.CurrentPostureSummary = FormatCurrentPostureSummary();
	TurnReq.NearbyAffordanceSummaries = GatherNearbySmartObjectAffordances(1200.0f, 4);
	TurnReq.AdditionalDepthZero.CustomImperativeText = FString::Printf(
		TEXT("%s 你已经亲手完成上述物理动作，请只用 1 句简短自然口语（<=35字）向眼前玩家说明结果；严禁长篇汇报或重复触发动作，mcp_tool_call 必须填 \"none\"。"),
		*FormattedDirective);
	TurnReq.bIsProactiveSystemFollowup = true;

	const UEGA_SensoryTranscriberComponent* SensoryComp = GetOwner()
		? GetOwner()->FindComponentByClass<UEGA_SensoryTranscriberComponent>()
		: nullptr;
	if (IsValid(SensoryComp) && SensoryComp->IsSymbolicPerceptionEnabled())
	{
		TurnReq.RecentPerceptionAtoms = SensoryComp->GetRecentPerceptionAtomsWithinConfiguredRadius();
	}

	struct FProactiveCompletionStreamState
	{
		bool bEmbodimentCommitted = false;
		uint32 CapturedTurnSequence = 0;
	};
	const TSharedRef<FProactiveCompletionStreamState> StreamState = MakeShared<FProactiveCompletionStreamState>();
	const TWeakObjectPtr<UEGA_AgentComponent> SelfWeak(this);

	FEGA_AsyncDialogueTurnCallbacks AsyncCallbacks;
	AsyncCallbacks.StreamCallbacks.OnPreSpeechEmbodimentReady.BindLambda(
		[SelfWeak, StreamState, EffectiveSubjectKey](const FEGA_ActorStreamOutput& EmbodimentSnapshot)
		{
			UEGA_AgentComponent* Self = SelfWeak.Get();
			if (!IsValid(Self) || StreamState->bEmbodimentCommitted) return;

			Self->ApplyAuthoritativeEmbodimentState(
				EmbodimentSnapshot.FaceEmotion,
				EmbodimentSnapshot.LeakEmotion,
				EmbodimentSnapshot.Gesture,
				EffectiveSubjectKey);
			StreamState->bEmbodimentCommitted = true;
			StreamState->CapturedTurnSequence = Self->ReplicatedEmbodiment.EmbodimentSequence;
		});

	AsyncCallbacks.StreamCallbacks.OnSpeechSentenceChunk.BindLambda(
		[SelfWeak, StreamState](const FString& SentenceChunk, int32 /*SentenceIndex*/, bool /*bIsFinalFlush*/)
		{
			UEGA_AgentComponent* Self = SelfWeak.Get();
			if (!IsValid(Self) || SentenceChunk.IsEmpty()) return;

			const uint32 EffectiveSequence = StreamState->bEmbodimentCommitted
				? StreamState->CapturedTurnSequence
				: Self->ReplicatedEmbodiment.EmbodimentSequence;
			Self->Multicast_BroadcastSpeechSentence(SentenceChunk, Self->ReplicatedEmbodiment.FaceEmotion, EffectiveSequence);
		});

	AsyncCallbacks.StreamCallbacks.OnCompleted.BindLambda(
		[SelfWeak, StreamState, EffectiveNPCId, EffectiveSubjectKey, FormattedDirective](
			const FEGA_InferenceCompletionResult& CompletionResult)
		{
			UEGA_AgentComponent* Self = SelfWeak.Get();
			if (!IsValid(Self)) return;

			if (CompletionResult.bSuccess && !StreamState->bEmbodimentCommitted)
			{
				Self->ApplyAuthoritativeEmbodimentState(
					CompletionResult.ActorOutput.FaceEmotion,
					CompletionResult.ActorOutput.LeakEmotion,
					CompletionResult.ActorOutput.Gesture,
					EffectiveSubjectKey);
				StreamState->bEmbodimentCommitted = true;
			}

			if (CompletionResult.bSuccess)
			{
				Self->LastProactiveSpeechText = CompletionResult.ActorOutput.Speech;
				Self->OnProactiveSpeechTriggered.Broadcast(EffectiveNPCId, FormattedDirective, Self->LastProactiveSpeechText);
			}
		});

	FEGA_HarnessTurnResult DispatchResult;
	const EEGA_HarnessTurnStatus Status = HarnessSub->BeginAsyncPlayerDialogueTurn(TurnReq, AsyncCallbacks, &DispatchResult);
	return Status == EEGA_HarnessTurnStatus::Accepted;
}

void UEGA_AgentComponent::SetActiveDialogueSession(AActor* InterlocutorActor, FName EffectiveSubjectKey, bool bPauseActionPlan)
{
	if (!HasAgentAuthority()) return;

	bInActiveDialogueSession = true;
	bShouldYieldDialogueForTask = false;
	bActiveDialogueBlockingMode = false;
	bActiveDialoguePaused = false;
	ActiveDialogueInterlocutorActor = InterlocutorActor;
	ActiveDialogueSubjectKey = EffectiveSubjectKey;
	if (IsValid(InterlocutorActor))
	{
		LastDispatchedTargetActor = InterlocutorActor;
		LastDispatchedTargetSubjectKey = EffectiveSubjectKey;
		ReplicatedGazeTargetActor = InterlocutorActor;
	}

	// Refactor 3: Pause any active Normal/Low priority plan (e.g. TomorrowGoal) without discarding CurrentStepIndex,
	// unless System 0 Busy Brush-Off instructs the NPC to keep working while brushing off idle chatter.
	if (bPauseActionPlan)
	{
		PauseActiveActionPlan();
	}
	RefreshCachedAttitudeSnapshot(EffectiveSubjectKey, /*bForceRefresh=*/true);

	if (UEGA_HarnessWorldSubsystem* HarnessSub = UEGA_HarnessWorldSubsystem::Get(this))
	{
		HarnessSub->NotifyPlayerDialogueFocusEntered(ResolveEffectiveNPCId());
	}
}

void UEGA_AgentComponent::ClearActiveDialogueSession(AActor* ExpectedInterlocutorActor)
{
	if (!HasAgentAuthority()) return;
	if (IsValid(ExpectedInterlocutorActor) && ActiveDialogueInterlocutorActor.Get() != ExpectedInterlocutorActor) return;

	const bool bWasInDialogue = bInActiveDialogueSession;
	bInActiveDialogueSession = false;
	bShouldYieldDialogueForTask = false;
	bActiveDialogueBlockingMode = false;
	bActiveDialoguePaused = false;
	ActiveDialogueInterlocutorActor.Reset();
	ActiveDialogueSubjectKey = NAME_None;
	if (!IsValid(ExpectedInterlocutorActor) || ReplicatedGazeTargetActor == ExpectedInterlocutorActor)
	{
		ReplicatedGazeTargetActor = bHasVisibleThreat ? LastPerceivedThreatActor.Get() : nullptr;
	}

	UEGA_HarnessWorldSubsystem* HarnessSub = UEGA_HarnessWorldSubsystem::Get(this);
	if (IsValid(HarnessSub))
	{
		HarnessSub->NotifyPlayerDialogueFocusExited(ResolveEffectiveNPCId(), /*bImmediate=*/HasOpenAgentTasks());
	}

	// Refactor 3: Resume paused plan from exact saved CurrentStepIndex when dialogue closes without preemption!
	const bool bResumedPausedPlan = ResumePausedActionPlan(/*bSendStateTreeEvent=*/true);
	if (!bResumedPausedPlan && HasExecutableActionPlan())
	{
		SendActionPlanExecuteEventToStateTree(ActionPlanQueue[0].IntentPayload);
	}
	else if (bWasInDialogue
		&& !bSuppressDialogueEndOpenTaskWake
		&& GetIncapacitationState() == EEGA_CombatIncapacitationState::Active
		&& ReplicatedCombatEscalationLevel == EEGA_CombatEscalationLevel::Peaceful
		&& HasOpenAgentTasks()
		&& !HasExecutableActionPlan()
		&& !IsAwaitingDeliberation()
		&& IsValid(HarnessSub))
	{
		HarnessSub->NotifyTaskCheckpointImmediate(
			ResolveEffectiveNPCId(),
			FName(TEXT("DialogueEndedWithOpenTask")),
			TEXT("Dialogue closed while AgentTask remains open with empty ActionPlanQueue; resume task immediately."),
			0.96f);
	}

	if (const APawn* OwnerPawn = Cast<APawn>(GetOwner()); IsValid(OwnerPawn))
	{
		if (AEGA_NPCAIController* NPCAIC = Cast<AEGA_NPCAIController>(OwnerPawn->GetController()); IsValid(NPCAIC))
		{
			NPCAIC->RefreshPerceivedThreatsFromSight();
		}
	}
	RefreshCachedAttitudeSnapshot(NAME_None, /*bForceRefresh=*/true);
}

void UEGA_AgentComponent::SetCurrentSubjectTargetActor(AActor* InTargetActor, FName InSubjectKey)
{
	if (!HasAgentAuthority()) return;
	LastDispatchedTargetActor = InTargetActor;
	if (!InSubjectKey.IsNone()) LastDispatchedTargetSubjectKey = InSubjectKey;
	if (IsValid(InTargetActor))
	{
		ReplicatedGazeTargetActor = InTargetActor;
	}
}

AActor* UEGA_AgentComponent::GetCurrentSubjectTargetActor() const
{
	if (ActiveDialogueInterlocutorActor.IsValid()) return ActiveDialogueInterlocutorActor.Get();
	if (LastDispatchedTargetActor.IsValid()) return LastDispatchedTargetActor.Get();
	if (bHasVisibleThreat && LastPerceivedThreatActor.IsValid()) return LastPerceivedThreatActor.Get();
	return ReplicatedGazeTargetActor.Get();
}

void UEGA_AgentComponent::SetLastPerceivedThreatActor(AActor* ThreatActor, bool bVisible, FName ThreatSubjectKey)
{
	if (!HasAgentAuthority()) return;

	LastPerceivedThreatActor = ThreatActor;
	bHasVisibleThreat = bVisible && IsValid(ThreatActor);
	if (bHasVisibleThreat)
	{
		if (!ThreatSubjectKey.IsNone()) LastPerceivedThreatSubjectKey = ThreatSubjectKey;
		if (!bInActiveDialogueSession) ReplicatedGazeTargetActor = ThreatActor;
	}
	else if (!ThreatSubjectKey.IsNone())
	{
		LastPerceivedThreatSubjectKey = ThreatSubjectKey;
	}

	RefreshCachedAttitudeSnapshot(NAME_None, /*bForceRefresh=*/true);
}

void UEGA_AgentComponent::ClearPerceivedThreatActor()
{
	if (!HasAgentAuthority()) return;

	AActor* PrevThreat = LastPerceivedThreatActor.Get();
	LastPerceivedThreatActor.Reset();
	LastPerceivedThreatSubjectKey = NAME_None;
	bHasVisibleThreat = false;
	ClearPanickedStateIfCalm();
	if (PrevThreat && ReplicatedGazeTargetActor == PrevThreat)
	{
		ReplicatedGazeTargetActor = ActiveDialogueInterlocutorActor.Get();
	}
	RefreshCachedAttitudeSnapshot(NAME_None, /*bForceRefresh=*/true);
}

void UEGA_AgentComponent::ClearPanickedStateIfCalm()
{
	if (!HasAgentAuthority() || bHasVisibleThreat) return;
	ActiveStateTags.RemoveTag(EGA_Tags::State_Panicked);
}

void UEGA_AgentComponent::SetAssignedWorkStationActor(AActor* StationActor)
{
	if (!HasAgentAuthority()) return;
	if (!IsValid(StationActor))
	{
		ClearJobStation();
		return;
	}

	if (AssignedWorkStationActor.IsValid() && AssignedWorkStationActor.Get() != StationActor)
	{
		UnmountAssignedJobSkills();
	}
	AssignedWorkStationActor = StationActor;
}

double UEGA_AgentComponent::ResolveCurrentWorldTimeSeconds() const
{
	if (const UEGA_HarnessWorldSubsystem* HarnessSub = UEGA_HarnessWorldSubsystem::Get(this))
	{
		return HarnessSub->ResolveWorldTimeSeconds();
	}
	const UWorld* World = GetWorld();
	return World ? World->GetTimeSeconds() : 0.0;
}

FName UEGA_AgentComponent::ResolveDefaultAttitudeSubjectKey(FName ExplicitSubjectKey) const
{
	if (!ExplicitSubjectKey.IsNone()) return ExplicitSubjectKey;
	if (bHasVisibleThreat && !LastPerceivedThreatSubjectKey.IsNone()) return LastPerceivedThreatSubjectKey;
	if (!ActiveDialogueSubjectKey.IsNone()) return ActiveDialogueSubjectKey;
	if (!LastDispatchedTargetSubjectKey.IsNone()) return LastDispatchedTargetSubjectKey;
	if (!ReplicatedEmbodiment.ActiveTargetSubjectKey.IsNone()) return ReplicatedEmbodiment.ActiveTargetSubjectKey;
	return FName(TEXT("Player_Default"));
}

void UEGA_AgentComponent::InvalidateCachedAttitudeSnapshot()
{
	bAttitudeCacheValid = false;
	LastAttitudeRefreshWorldSeconds = -1000.0;
}

bool UEGA_AgentComponent::RefreshCachedAttitudeSnapshot(FName OverrideSubjectKey, bool bForceRefresh)
{
	if (!HasAgentAuthority()) return false;

	const FName EffectiveNPCId = ResolveEffectiveNPCId();
	if (EffectiveNPCId.IsNone()) return false;

	const FName EffectiveSubject = ResolveDefaultAttitudeSubjectKey(OverrideSubjectKey);
	const double WorldSeconds = ResolveCurrentWorldTimeSeconds();
	constexpr double AttitudeRefreshIntervalSec = 0.25;

	if (!bForceRefresh
		&& bAttitudeCacheValid
		&& LastAttitudeRefreshSubjectKey == EffectiveSubject
		&& (WorldSeconds - LastAttitudeRefreshWorldSeconds) >= 0.0
		&& (WorldSeconds - LastAttitudeRefreshWorldSeconds) < AttitudeRefreshIntervalSec)
	{
		return true;
	}

	const UEGA_MemorySubsystem* MemorySub = UEGA_MemorySubsystem::Get(this);
	if (!IsValid(MemorySub) || !MemorySub->IsMemorySystemEnabled()) return false;

	FEGA_NPCSubjectRelationRow Relation;
	FName ResolvedKey = EffectiveSubject;
	bool bFound = MemorySub->GetSubjectRelation(EffectiveNPCId, ResolvedKey, Relation);
	if (!bFound && OverrideSubjectKey.IsNone() && bHasVisibleThreat && !LastPerceivedThreatSubjectKey.IsNone())
	{
		const FName FallbackSubject = !ActiveDialogueSubjectKey.IsNone()
			? ActiveDialogueSubjectKey
			: (!LastDispatchedTargetSubjectKey.IsNone()
				? LastDispatchedTargetSubjectKey
				: (!ReplicatedEmbodiment.ActiveTargetSubjectKey.IsNone()
					? ReplicatedEmbodiment.ActiveTargetSubjectKey
					: FName(TEXT("Player_Default"))));
		if (FallbackSubject != ResolvedKey && MemorySub->GetSubjectRelation(EffectiveNPCId, FallbackSubject, Relation))
		{
			ResolvedKey = FallbackSubject;
			bFound = true;
		}
	}

	FEGA_ReplicatedAttitudeSnapshot NewSnapshot;
	NewSnapshot.SubjectKey = ResolvedKey;
	NewSnapshot.FearScore = Relation.FearScore;
	NewSnapshot.RespectScore = Relation.RespectScore;
	NewSnapshot.DisgustScore = Relation.DisgustScore;
	NewSnapshot.bIsIgnored = bFound && Relation.IsIgnoredAt(WorldSeconds);

	const bool bChanged = (ReplicatedAttitudeSnapshot.SubjectKey != NewSnapshot.SubjectKey)
		|| !FMath::IsNearlyEqual(ReplicatedAttitudeSnapshot.FearScore, NewSnapshot.FearScore, 0.01f)
		|| !FMath::IsNearlyEqual(ReplicatedAttitudeSnapshot.RespectScore, NewSnapshot.RespectScore, 0.01f)
		|| !FMath::IsNearlyEqual(ReplicatedAttitudeSnapshot.DisgustScore, NewSnapshot.DisgustScore, 0.01f)
		|| (ReplicatedAttitudeSnapshot.bIsIgnored != NewSnapshot.bIsIgnored);

	LocalCachedAttitudeSnapshot = NewSnapshot;
	ReplicatedAttitudeSnapshot = NewSnapshot;
	LastAttitudeRefreshWorldSeconds = WorldSeconds;
	LastAttitudeRefreshSubjectKey = EffectiveSubject;
	bAttitudeCacheValid = true;

	if (bChanged && bForceRefresh)
	{
		if (AActor* OwnerActor = GetOwner()) OwnerActor->ForceNetUpdate();
	}
	return true;
}

bool UEGA_AgentComponent::QueryCachedSubjectAttitude(
	FName SubjectKey,
	FEGA_NPCSubjectRelationRow& OutRelation,
	bool& bOutIsIgnored,
	bool bUseThrottledCache) const
{
	OutRelation = FEGA_NPCSubjectRelationRow();
	bOutIsIgnored = false;

	const FName EffectiveNPCId = ResolveEffectiveNPCId();
	if (EffectiveNPCId.IsNone()) return false;

	if (!HasAgentAuthority())
	{
		OutRelation.NPCId = EffectiveNPCId;
		OutRelation.SubjectKey = !SubjectKey.IsNone() ? SubjectKey : ReplicatedAttitudeSnapshot.SubjectKey;
		OutRelation.FearScore = ReplicatedAttitudeSnapshot.FearScore;
		OutRelation.RespectScore = ReplicatedAttitudeSnapshot.RespectScore;
		OutRelation.DisgustScore = ReplicatedAttitudeSnapshot.DisgustScore;
		bOutIsIgnored = ReplicatedAttitudeSnapshot.bIsIgnored;
		return !ReplicatedAttitudeSnapshot.SubjectKey.IsNone();
	}

	const FName EffectiveSubject = ResolveDefaultAttitudeSubjectKey(SubjectKey);
	const double WorldSeconds = ResolveCurrentWorldTimeSeconds();
	constexpr double AttitudeRefreshIntervalSec = 0.25;

	if (bUseThrottledCache
		&& bAttitudeCacheValid
		&& LastAttitudeRefreshSubjectKey == EffectiveSubject
		&& (WorldSeconds - LastAttitudeRefreshWorldSeconds) >= 0.0
		&& (WorldSeconds - LastAttitudeRefreshWorldSeconds) < AttitudeRefreshIntervalSec)
	{
		OutRelation.NPCId = EffectiveNPCId;
		OutRelation.SubjectKey = LocalCachedAttitudeSnapshot.SubjectKey;
		OutRelation.FearScore = LocalCachedAttitudeSnapshot.FearScore;
		OutRelation.RespectScore = LocalCachedAttitudeSnapshot.RespectScore;
		OutRelation.DisgustScore = LocalCachedAttitudeSnapshot.DisgustScore;
		bOutIsIgnored = LocalCachedAttitudeSnapshot.bIsIgnored;
		return true;
	}

	OutRelation.NPCId = EffectiveNPCId;
	OutRelation.SubjectKey = EffectiveSubject;

	const UEGA_MemorySubsystem* MemorySub = UEGA_MemorySubsystem::Get(this);
	if (!IsValid(MemorySub) || !MemorySub->IsMemorySystemEnabled()) return false;

	FName ResolvedKey = EffectiveSubject;
	bool bFound = MemorySub->GetSubjectRelation(EffectiveNPCId, ResolvedKey, OutRelation);
	if (!bFound && SubjectKey.IsNone() && bHasVisibleThreat && !LastPerceivedThreatSubjectKey.IsNone())
	{
		const FName FallbackSubject = !ActiveDialogueSubjectKey.IsNone()
			? ActiveDialogueSubjectKey
			: (!LastDispatchedTargetSubjectKey.IsNone()
				? LastDispatchedTargetSubjectKey
				: (!ReplicatedEmbodiment.ActiveTargetSubjectKey.IsNone()
					? ReplicatedEmbodiment.ActiveTargetSubjectKey
					: FName(TEXT("Player_Default"))));
		if (FallbackSubject != ResolvedKey && MemorySub->GetSubjectRelation(EffectiveNPCId, FallbackSubject, OutRelation))
		{
			ResolvedKey = FallbackSubject;
			bFound = true;
		}
	}

	// Single SQLite SELECT: compute ignore state directly from the fetched row!
	bOutIsIgnored = bFound && OutRelation.IsIgnoredAt(WorldSeconds);

	LocalCachedAttitudeSnapshot.SubjectKey = ResolvedKey;
	LocalCachedAttitudeSnapshot.FearScore = OutRelation.FearScore;
	LocalCachedAttitudeSnapshot.RespectScore = OutRelation.RespectScore;
	LocalCachedAttitudeSnapshot.DisgustScore = OutRelation.DisgustScore;
	LocalCachedAttitudeSnapshot.bIsIgnored = bOutIsIgnored;
	LastAttitudeRefreshWorldSeconds = WorldSeconds;
	LastAttitudeRefreshSubjectKey = EffectiveSubject;
	bAttitudeCacheValid = true;
	return true;
}

FGameplayTag UEGA_AgentComponent::QueryAutonomousGoalTag() const
{
	const FName EffectiveNPCId = ResolveEffectiveNPCId();
	if (!EffectiveNPCId.IsNone())
	{
		if (const UEGA_MemorySubsystem* MemorySub = UEGA_MemorySubsystem::Get(this); IsValid(MemorySub) && MemorySub->IsMemorySystemEnabled())
		{
			FEGA_NPCCognitiveProfileRow Profile;
			if (MemorySub->GetCognitiveProfile(EffectiveNPCId, Profile) && Profile.TomorrowAutonomousGoalTag.IsValid())
			{
				return Profile.TomorrowAutonomousGoalTag;
			}
		}
	}

	return EGA_Tags::Goal_Idle;
}

bool UEGA_AgentComponent::CompleteAutonomousTomorrowGoal(FGameplayTag& OutCompletedGoalTag)
{
	OutCompletedGoalTag = QueryAutonomousGoalTag();
	if (!HasAgentAuthority()) return false;

	const FName EffectiveNPCId = ResolveEffectiveNPCId();
	if (EffectiveNPCId.IsNone()) return false;

	if (UEGA_MemorySubsystem* MemorySub = UEGA_MemorySubsystem::Get(this); IsValid(MemorySub) && MemorySub->IsMemorySystemEnabled())
	{
		FEGA_NPCCognitiveProfileRow Profile;
		MemorySub->GetCognitiveProfile(EffectiveNPCId, Profile);
		Profile.NPCId = EffectiveNPCId;
		Profile.TomorrowAutonomousGoalTag = EGA_Tags::Goal_Idle;
		return MemorySub->UpsertCognitiveProfile(Profile);
	}

	return true;
}

void UEGA_AgentComponent::HandleBridgeIntentApproved(
	FName ApprovedNPCId,
	FGameplayTag EventTag,
	const FInstancedStruct& Payload)
{
	if (bSuppressMCPBridgeDelegateEcho || !HasAgentAuthority()) return;
	if (ApprovedNPCId != ResolveEffectiveNPCId()) return;

	DispatchIntentToStateTree(EventTag, Payload);
}

EEGA_HarnessTurnStatus UEGA_AgentComponent::HandleServerPlayerDialogue(
	FName SubjectKey,
	const FString& RawPlayerInput,
	AActor* InitiatorActor,
	UEGA_PlayerDialogueComponent* CallingPlayerDialogueComp,
	FEGA_HarnessTurnResult* OutTurnResult)
{
	if (!HasAgentAuthority()) return EEGA_HarnessTurnStatus::RejectedNoAuthority;

	UEGA_HarnessWorldSubsystem* HarnessSub = UEGA_HarnessWorldSubsystem::Get(this);
	if (!HarnessSub) return EEGA_HarnessTurnStatus::FailedInferenceDispatch;

	const FName EffectiveNPCId = ResolveEffectiveNPCId();
	const bool bPortCombatActive = HarnessSub->GetCombatEscalationPort().GetInterface()
		&& HarnessSub->GetCombatEscalationPort()->IsCombatActiveForActor(GetOwner());
	if (IsCombatLLMInferenceSuspended() || bPortCombatActive)
	{
		FEGA_HarnessTurnResult SuspendedResult;
		SuspendedResult.Status = EEGA_HarnessTurnStatus::SuspendedInCombat;
		SuspendedResult.LocalFallbackBark = TEXT("对方正在战斗或已失去意识，无法正常交谈。");
		SuspendedResult.SanitizeResult.bAllowLLMCall = false;
		SuspendedResult.SanitizeResult.bAllowContextAndMemoryWrite = false;
		SuspendedResult.SanitizeResult.LocalFallbackBark = SuspendedResult.LocalFallbackBark;
		if (OutTurnResult) *OutTurnResult = SuspendedResult;

		if (IsValid(CallingPlayerDialogueComp))
		{
			CallingPlayerDialogueComp->ApplyServerDialogueTurnOutcome(
				EffectiveNPCId,
				FGuid(),
				EEGA_SovereigntyVerdict::Approved,
				0.0f,
				false,
				SuspendedResult.LocalFallbackBark);
		}
		return EEGA_HarnessTurnStatus::SuspendedInCombat;
	}

	// EGA v5.0.2 [P1-1]: Reject stale/competing dialogue submissions from a different player BEFORE cancelling
	// `ActiveDialogueTurnId` or displacing the active dialogue partner!
	if (bInActiveDialogueSession
		&& IsValid(ActiveDialogueInterlocutorActor.Get())
		&& IsValid(InitiatorActor)
		&& ActiveDialogueInterlocutorActor.Get() != InitiatorActor)
	{
		if (IsValid(CallingPlayerDialogueComp))
		{
			CallingPlayerDialogueComp->ApplyServerDialogueTurnOutcome(
				CallingPlayerDialogueComp->GetPrivateSessionState().ActiveNPCId,
				FGuid(),
				EEGA_SovereigntyVerdict::RejectedUnauthorizedTool,
				0.0f,
				false,
				TEXT("对方正在与他人交谈，请稍候。"));
		}
		if (OutTurnResult)
		{
			OutTurnResult->Status = EEGA_HarnessTurnStatus::RejectedInvalidArguments;
		}
		return EEGA_HarnessTurnStatus::RejectedInvalidArguments;
	}

	// Barge-in: cancel any still-in-flight dialogue turn + fade speech audio in 80ms before dispatching the new turn.
	if (ActiveDialogueTurnId.IsValid())
	{
		if (UEGA_InferencePoolSubsystem* PoolSub = HarnessSub->GetActiveInferencePoolSubsystem(); IsValid(PoolSub))
		{
			PoolSub->CancelInferenceRequest(ActiveDialogueTurnId);
		}
		ActiveDialogueTurnId.Invalidate();
		Multicast_CancelSpeechAudio(80.0f);
	}

	if (bHasMinorInterruptPendingResume || ReplicatedInterruptionSeverity == EEGA_InterruptionSeverity::Minor)
	{
		if (UWorld* World = GetWorld(); IsValid(World))
		{
			World->GetTimerManager().ClearTimer(MinorInterruptResumeTimerHandle);
		}
		bHasMinorInterruptPendingResume = false;
		PreMinorInterruptGazeTarget.Reset();
		ReplicatedInterruptionSeverity = EEGA_InterruptionSeverity::None;
	}

	const FEGA_PerceivedSubjectIdentity PerceivedInterlocutor = ResolveInterlocutorPerceivedIdentity(SubjectKey, InitiatorActor);
	const FName EffectiveSubjectKey = PerceivedInterlocutor.PerceivedSubjectKey;

	const AActor* PreviousInterlocutor = ActiveDialogueInterlocutorActor.Get();
	const FName PreviousSubjectKey = ActiveDialogueSubjectKey;
	if (bInActiveDialogueSession
		&& IsValid(PreviousInterlocutor)
		&& IsValid(InitiatorActor)
		&& PreviousInterlocutor != InitiatorActor
		&& !EffectiveNPCId.IsNone()
		&& !PreviousSubjectKey.IsNone())
	{
		HarnessSub->EndPlayerDialogueSession(EffectiveNPCId, PreviousSubjectKey, /*CurrentDay=*/-1);
	}

	FString BusyBrushOffDirective;
	const bool bShouldBrushOff = EvaluateBusyBrushOffDirective(EffectiveSubjectKey, RawPlayerInput, BusyBrushOffDirective);
	SetActiveDialogueSession(InitiatorActor, EffectiveSubjectKey, /*bPauseActionPlan=*/!bShouldBrushOff);

	FEGA_DialogueTurnRequest TurnReq;
	TurnReq.NPCId = EffectiveNPCId;
	TurnReq.SubjectKey = EffectiveSubjectKey;
	TurnReq.RawPlayerInput = RawPlayerInput;
	TurnReq.InitiatorActor = InitiatorActor;
	TurnReq.CharacterCard = CharacterCard;
	TurnReq.Lorebook = Lorebook;
	GatherPlayerDialogueMountedSkills(TurnReq.MountedSkills);
	GatherCandidateDynamicSkills(TurnReq.CandidateDynamicSkills);
	TurnReq.ActiveNPCStateTags = ActiveStateTags;
	TurnReq.ActiveWorldTags = ActiveWorldTags;
	TurnReq.CurrentLocationTag = CurrentLocationTag;
	TurnReq.AuthorizedKnowledgeTags = AuthorizedKnowledgeTags;
	TurnReq.PlayerAppearanceTags = PerceivedInterlocutor.ObservableAppearanceTags;
	// Active player dialogue turns MUST run at Hero focus so PlayerDialogueFocus (which pauses Tier 2 background tasks)
	// can never self-deadlock when the player initiates dialogue before the next CognitiveLOD proximity tick.
	TurnReq.CognitiveLOD = EEGA_CognitiveLOD::LOD0_HeroFocus;
	TurnReq.CurrentPostureSummary = FormatCurrentPostureSummary();
	TurnReq.DailyRhythmAndNeedsSummary = FString::Printf(TEXT("生理状态(%s)"), *VitalNeeds.FormatNeedsCompact());
	TurnReq.NearbyAffordanceSummaries = GatherNearbySmartObjectAffordances(1200.0f, 4);
	if (OnGatherGlobalDialogueContext().IsBound())
	{
		OnGatherGlobalDialogueContext().Broadcast(GetOwner(), InitiatorActor, TurnReq.NearbyAffordanceSummaries);
	}
	TurnReq.BusyBrushOffDirective = BusyBrushOffDirective;
	TurnReq.ActiveCommitmentsSummary = FormatOpenCommitmentsSummary(EffectiveNPCId);
	LastSystem1JailbreakScore = 0.0f;

	UEGA_SensoryTranscriberComponent* SensoryComp = GetOwner()
		? GetOwner()->FindComponentByClass<UEGA_SensoryTranscriberComponent>()
		: nullptr;
	if (IsValid(SensoryComp) && SensoryComp->IsSymbolicPerceptionEnabled())
	{
		// Face-to-face live evidence perception: if InitiatorActor implements IEGA_InventoryPort,
		// perceive held physical evidence organically during dialogue instead of relying on telepathic pushes.
		UObject* InitiatorInventoryObj = nullptr;
		if (IsValid(InitiatorActor))
		{
			if (InitiatorActor->GetClass()->ImplementsInterface(UEGA_InventoryPort::StaticClass()))
			{
				InitiatorInventoryObj = InitiatorActor;
			}
			else if (UActorComponent* InvComp = InitiatorActor->FindComponentByInterface(UEGA_InventoryPort::StaticClass()))
			{
				InitiatorInventoryObj = InvComp;
			}
		}

		if (IsValid(InitiatorInventoryObj))
		{
			TScriptInterface<IEGA_InventoryPort> LiveInvPort;
			LiveInvPort.SetObject(InitiatorInventoryObj);
			LiveInvPort.SetInterface(Cast<IEGA_InventoryPort>(InitiatorInventoryObj));

			FEGA_HeldEvidenceDescriptor LiveHeldDesc;
			if (LiveInvPort.GetInterface() && LiveInvPort->GetHeldEvidenceDescriptor(LiveHeldDesc) && !LiveHeldDesc.ItemId.IsNone())
			{
				TScriptInterface<IEGA_AppearancePort> LiveAppearancePort;
				if (InitiatorActor->GetClass()->ImplementsInterface(UEGA_AppearancePort::StaticClass()))
				{
					LiveAppearancePort.SetObject(InitiatorActor);
					LiveAppearancePort.SetInterface(Cast<IEGA_AppearancePort>(InitiatorActor));
				}
				else if (UActorComponent* AppComp = InitiatorActor->FindComponentByInterface(UEGA_AppearancePort::StaticClass()))
				{
					LiveAppearancePort.SetObject(AppComp);
					LiveAppearancePort.SetInterface(Cast<IEGA_AppearancePort>(AppComp));
				}

				const UEGA_MemorySubsystem* MemSubForDay = UEGA_MemorySubsystem::Get(this);
				const int32 EffectiveDay = IsValid(MemSubForDay) ? FMath::Max(1, MemSubForDay->GetCurrentDayIndex()) : 1;
				SensoryComp->TranscribePresentedEvidence(
					SubjectKey,
					LiveInvPort,
					CurrentLocationTag,
					EffectiveDay,
					LiveAppearancePort);
				TurnReq.HeldEvidenceDescription = SensoryComp->FormatLastPresentedEvidenceSummary();
			}
			else
			{
				SensoryComp->ClearLastPresentedEvidence();
			}
		}
		else if (SensoryComp->HasLastPresentedEvidence())
		{
			TurnReq.HeldEvidenceDescription = SensoryComp->FormatLastPresentedEvidenceSummary();
		}

		TurnReq.RecentPerceptionAtoms = SensoryComp->GetRecentPerceptionAtomsWithinConfiguredRadius();
	}

	struct FDialogueTurnStreamState
	{
		FGuid TurnSkillToken = FGuid::NewGuid();
		TWeakObjectPtr<const UEGA_SkillDataAsset> HotMountedDynamicSkill;
		bool bEmbodimentCommitted = false;
		bool bAppliedPreTTFTSpeculative = false;
		bool bRejectedBySystem1 = false;
		bool bHandledFinalDispatch = false;
		bool bCompleted = false;
		bool bMergeSpeechThisTurn = false;
		FString AccumulatedSpeechText;
		uint32 CapturedTurnSequence = 0;
	};
	const TSharedRef<FDialogueTurnStreamState> StreamState = MakeShared<FDialogueTurnStreamState>();
	StreamState->bMergeSpeechThisTurn = bMergeSpeechChunksPerTurn || OnGatherGlobalDialogueContext().IsBound();

	const TWeakObjectPtr<UEGA_AgentComponent> SelfWeak(this);
	const TWeakObjectPtr<AActor> InitiatorWeak(InitiatorActor);
	const TWeakObjectPtr<UEGA_PlayerDialogueComponent> PlayerCompWeak(CallingPlayerDialogueComp);

	FEGA_AsyncDialogueTurnCallbacks AsyncCallbacks;
	AsyncCallbacks.StreamCallbacks.OnPreSpeechEmbodimentReady.BindLambda(
		[SelfWeak, StreamState, EffectiveSubjectKey](const FEGA_ActorStreamOutput& EmbodimentSnapshot)
		{
			UEGA_AgentComponent* Self = SelfWeak.Get();
			if (!IsValid(Self) || StreamState->bEmbodimentCommitted) return;

			Self->ApplyAuthoritativeEmbodimentState(
				EmbodimentSnapshot.FaceEmotion,
				EmbodimentSnapshot.LeakEmotion,
				EmbodimentSnapshot.Gesture,
				EffectiveSubjectKey);
			StreamState->bEmbodimentCommitted = true;
			StreamState->CapturedTurnSequence = Self->ReplicatedEmbodiment.EmbodimentSequence;
		});

	AsyncCallbacks.StreamCallbacks.OnSpeechSentenceChunk.BindLambda(
		[SelfWeak, StreamState](const FString& SentenceChunk, int32 /*SentenceIndex*/, bool /*bIsFinalFlush*/)
		{
			UEGA_AgentComponent* Self = SelfWeak.Get();
			if (!IsValid(Self) || SentenceChunk.IsEmpty()) return;

			if (StreamState->bMergeSpeechThisTurn)
			{
				if (!StreamState->AccumulatedSpeechText.IsEmpty())
				{
					const TCHAR LastChar = StreamState->AccumulatedSpeechText[StreamState->AccumulatedSpeechText.Len() - 1];
					const TCHAR FirstChar = SentenceChunk[0];
					const bool bNeedsSpace = FChar::IsAlnum(LastChar) && FChar::IsAlnum(FirstChar) && LastChar < 128 && FirstChar < 128;
					if (bNeedsSpace) StreamState->AccumulatedSpeechText.AppendChar(TEXT(' '));
				}
				StreamState->AccumulatedSpeechText.Append(SentenceChunk);
				return;
			}

			const uint32 EffectiveSequence = StreamState->bEmbodimentCommitted
				? StreamState->CapturedTurnSequence
				: Self->ReplicatedEmbodiment.EmbodimentSequence;
			Self->Multicast_BroadcastSpeechSentence(SentenceChunk, Self->ReplicatedEmbodiment.FaceEmotion, EffectiveSequence);
		});

	AsyncCallbacks.StreamCallbacks.OnCompleted.BindLambda(
		[SelfWeak, InitiatorWeak, PlayerCompWeak, StreamState, EffectiveNPCId, EffectiveSubjectKey](
			const FEGA_InferenceCompletionResult& CompletionResult)
		{
			StreamState->bCompleted = true;
			UEGA_AgentComponent* Self = SelfWeak.Get();
			if (!IsValid(Self)) return;

			if (Self->ActiveDialogueTurnId == CompletionResult.RequestId || !CompletionResult.RequestId.IsValid())
			{
				Self->ActiveDialogueTurnId.Invalidate();
			}

			if (StreamState->bRejectedBySystem1 || CompletionResult.bWasCancelled)
			{
				if (!StreamState->bEmbodimentCommitted && StreamState->bAppliedPreTTFTSpeculative)
				{
					Self->ApplyAuthoritativeEmbodimentState(
						EEGA_FaceEmotion::Neutral,
						EEGA_MicroLeakEmotion::None,
						EEGA_GestureIntent::None,
						EffectiveSubjectKey);
					StreamState->bAppliedPreTTFTSpeculative = false;
				}
				Self->ClearActiveDynamicTurnSkillForTurn(StreamState->TurnSkillToken);
				Self->RefreshCachedAttitudeSnapshot(EffectiveSubjectKey, /*bForceRefresh=*/true);
				if (StreamState->bRejectedBySystem1) return;
			}

			if (!CompletionResult.bSuccess && !StreamState->bEmbodimentCommitted && StreamState->bAppliedPreTTFTSpeculative)
			{
				Self->ApplyAuthoritativeEmbodimentState(
					EEGA_FaceEmotion::Neutral,
					EEGA_MicroLeakEmotion::None,
					EEGA_GestureIntent::None,
					EffectiveSubjectKey);
				StreamState->bAppliedPreTTFTSpeculative = false;
			}
			else if (CompletionResult.bSuccess && !StreamState->bEmbodimentCommitted)
			{
				Self->ApplyAuthoritativeEmbodimentState(
					CompletionResult.ActorOutput.FaceEmotion,
					CompletionResult.ActorOutput.LeakEmotion,
					CompletionResult.ActorOutput.Gesture,
					EffectiveSubjectKey);
				StreamState->bEmbodimentCommitted = true;
				StreamState->CapturedTurnSequence = Self->ReplicatedEmbodiment.EmbodimentSequence;
			}

			if (CompletionResult.bSuccess)
			{
				if (StreamState->bMergeSpeechThisTurn)
				{
					const FString RawMergedSpeech = !CompletionResult.ActorOutput.Speech.TrimStartAndEnd().IsEmpty()
						? CompletionResult.ActorOutput.Speech
						: StreamState->AccumulatedSpeechText;
					const FString CleanMergedSpeech = FEGA_PromptAssembler::SanitizeSpokenSpeech(RawMergedSpeech, 0);
					if (!CleanMergedSpeech.IsEmpty())
					{
						const uint32 EffectiveSequence = StreamState->bEmbodimentCommitted
							? StreamState->CapturedTurnSequence
							: Self->ReplicatedEmbodiment.EmbodimentSequence;
						Self->Multicast_BroadcastSpeechSentence(CleanMergedSpeech, Self->ReplicatedEmbodiment.FaceEmotion, EffectiveSequence);
					}
				}

				TArray<FString> ParsedSuggestedOptions = CompletionResult.ActorOutput.SuggestedOptions;
				if (ParsedSuggestedOptions.IsEmpty())
				{
					FEGA_StreamingFieldParser::ExtractSuggestedPlayerOptionsFromJson(CompletionResult.RawStructuredJson, ParsedSuggestedOptions, 3);
				}
				Self->SetSuggestedPlayerOptionsAuthoritative(ParsedSuggestedOptions);

				const FString CleanFinalSpeech = FEGA_PromptAssembler::SanitizeSpokenSpeech(
					!CompletionResult.ActorOutput.Speech.TrimStartAndEnd().IsEmpty()
						? CompletionResult.ActorOutput.Speech
						: StreamState->AccumulatedSpeechText,
					0);
				if (!CleanFinalSpeech.IsEmpty()) Self->LastProactiveSpeechText = CleanFinalSpeech;
			}

			EEGA_SovereigntyVerdict ToolVerdict = EEGA_SovereigntyVerdict::Approved;
			float ClampedUnitPrice = 0.0f;
			FString SessionStatusMessage = CompletionResult.bSuccess
				? CompletionResult.ActorOutput.Speech
				: CompletionResult.ErrorMessage;

			const bool bLLMRequestedEndConversation = CompletionResult.bSuccess
				&& (CompletionResult.ActorOutput.bEndConversation
					|| FEGA_StreamingFieldParser::ExtractEndConversationFlagFromJson(CompletionResult.RawStructuredJson));
			bool bSelfEndedDialogueThisTurn = false;

			if (CompletionResult.bSuccess && CompletionResult.ActorOutput.McpToolCall.HasToolCall())
			{
				if (UEGA_MCPBridgeSubsystem* MCPBridge = UEGA_MCPBridgeSubsystem::Get(Self))
				{
					TArray<FEGA_MCPToolSignature> ActiveTools;
					Self->GatherPlayerDialogueToolSignatures(ActiveTools, StreamState->HotMountedDynamicSkill.Get());

					const FString ExecutedToolName = CompletionResult.ActorOutput.McpToolCall.ToolName.TrimStartAndEnd();
					TGuardValue<bool> SuppressEchoGuard(Self->bSuppressMCPBridgeDelegateEcho, true);
					const FEGA_SovereigntyArbitrationResult ArbResult = MCPBridge->ExecuteToolCallAuthoritative(
						EffectiveNPCId,
						EffectiveSubjectKey,
						CompletionResult.ActorOutput.McpToolCall,
						ActiveTools,
						InitiatorWeak.Get(),
						Self->GetOwner());

					ToolVerdict = ArbResult.Verdict;
					ClampedUnitPrice = ArbResult.ClampedUnitPrice;
					if (ArbResult.bPermittedToExecute)
					{
						const bool bToolRequiresUrgentCombatOrFlee =
							ExecutedToolName.Equals(TEXT("EnforceLawOrConfront"), ESearchCase::IgnoreCase)
							|| ExecutedToolName.Equals(TEXT("AcceptBribeContract"), ESearchCase::IgnoreCase)
							|| ExecutedToolName.Equals(TEXT("Flee"), ESearchCase::IgnoreCase)
							|| ExecutedToolName.Equals(TEXT("AlertGuard"), ESearchCase::IgnoreCase)
							|| ArbResult.ResolvedStateTreeEventTag == EGA_Tags::StateTreeEvent_Intent_HostileCombat
							|| ArbResult.ResolvedStateTreeEventTag == EGA_Tags::StateTreeEvent_Intent_Flee
							|| ArbResult.ResolvedStateTreeEventTag == EGA_Tags::StateTreeEvent_Intent_AlertGuard
							|| Self->GetCombatEscalationLevel() >= EEGA_CombatEscalationLevel::L2_UnarmedBrawl;
						const bool bToolRequiresLocomotionRelease = bToolRequiresUrgentCombatOrFlee
							|| ExecutedToolName.Equals(TEXT("MoveTo"), ESearchCase::IgnoreCase)
							|| ExecutedToolName.Equals(TEXT("UseSmartObject"), ESearchCase::IgnoreCase)
							|| ArbResult.ResolvedStateTreeEventTag == EGA_Tags::StateTreeEvent_Intent_MoveTo
							|| ArbResult.ResolvedStateTreeEventTag == EGA_Tags::StateTreeEvent_Intent_UseSmartObject
							|| ArbResult.ResolvedStateTreeEventTag == EGA_Tags::StateTreeEvent_Intent_Dismiss;

						const bool bWillDispatchIntentRightAfter = ArbResult.ResolvedStateTreeEventTag.IsValid() && ArbResult.IntentPayload.IsValid();
						// Release active dialogue BEFORE dispatching locomotion/combat ActionPlan so EnqueueActionPlan & StateTree execute immediately!
						if (bToolRequiresLocomotionRelease || bLLMRequestedEndConversation)
						{
							TGuardValue<bool> SuppressWakeGuard(Self->bSuppressDialogueEndOpenTaskWake, bWillDispatchIntentRightAfter);
							Self->TriggerDialogueSelfEndAuthoritative(
								InitiatorWeak.Get(),
								bToolRequiresUrgentCombatOrFlee,
								!ExecutedToolName.IsEmpty() ? ExecutedToolName : TEXT("b_end_conversation"));
							bSelfEndedDialogueThisTurn = true;
						}

						if (ArbResult.ResolvedStateTreeEventTag.IsValid() && ArbResult.IntentPayload.IsValid())
						{
							Self->DispatchIntentToStateTree(ArbResult.ResolvedStateTreeEventTag, ArbResult.IntentPayload);
						}
					}
					else if (ArbResult.IsRejected())
					{
						SessionStatusMessage = ArbResult.DepthZeroRejectionFeedback;
					}
				}
			}

	if (!bSelfEndedDialogueThisTurn && (bLLMRequestedEndConversation || Self->ShouldYieldDialogueForTask()))
	{
		const bool bUrgentEnd = Self->GetCombatEscalationLevel() >= EEGA_CombatEscalationLevel::L2_UnarmedBrawl
			|| CompletionResult.ActorOutput.FaceEmotion == EEGA_FaceEmotion::Fear;
		Self->TriggerDialogueSelfEndAuthoritative(
			InitiatorWeak.Get(),
			/*bImmediateUrgent=*/Self->GetCombatEscalationLevel() >= EEGA_CombatEscalationLevel::L2_UnarmedBrawl,
			bUrgentEnd ? TEXT("b_end_conversation_retreat") : TEXT("b_end_conversation"));
		bSelfEndedDialogueThisTurn = true;
	}

			Self->ClearActiveDynamicTurnSkillForTurn(StreamState->TurnSkillToken);
			Self->RefreshCachedAttitudeSnapshot(EffectiveSubjectKey, /*bForceRefresh=*/true);

			if (UEGA_PlayerDialogueComponent* PlayerComp = PlayerCompWeak.Get(); IsValid(PlayerComp))
			{
				bool bSubjectQuarantined = false;
				if (const UEGA_MemorySubsystem* MemSub = UEGA_MemorySubsystem::Get(Self))
				{
					if (const UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(Self))
					{
						bSubjectQuarantined = MemSub->IsSubjectCurrentlyIgnored(
							EffectiveNPCId,
							EffectiveSubjectKey,
							Harness->ResolveWorldTimeSeconds());
					}
				}

				PlayerComp->ApplyServerDialogueTurnOutcome(
					EffectiveNPCId,
					CompletionResult.RequestId,
					ToolVerdict,
					ClampedUnitPrice,
					bSubjectQuarantined,
					SessionStatusMessage);
			}
		});

	AsyncCallbacks.OnSystem1Evaluated.BindLambda(
		[SelfWeak, StreamState, EffectiveSubjectKey](
			const FEGA_System1EvaluationResult& S1Eval,
			const UEGA_SkillDataAsset* HotMountedDynamicSkill)
		{
			UEGA_AgentComponent* Self = SelfWeak.Get();
			if (!IsValid(Self)) return;

			Self->SetLastSystem1JailbreakScore(S1Eval.JailbreakScore);

			if (IsValid(HotMountedDynamicSkill))
			{
				StreamState->HotMountedDynamicSkill = HotMountedDynamicSkill;
				Self->SetActiveDynamicTurnSkillForTurn(StreamState->TurnSkillToken, HotMountedDynamicSkill);
			}

			if (S1Eval.bIsSafe && !StreamState->bEmbodimentCommitted)
			{
				const UEGA_HarnessWorldSubsystem* HarnessSub = UEGA_HarnessWorldSubsystem::Get(Self);
				if (!IsValid(HarnessSub) || !HarnessSub->ShouldTriggerSpeculativePreTTFTEmbodiment(UEGA_DeveloperSettings::GetActiveConfig(), S1Eval)) return;

				const uint32 SeqBefore = Self->ReplicatedEmbodiment.EmbodimentSequence;
				Self->ApplySpeculativePreTTFTEmbodiment(
					S1Eval.ReflexEmotion,
					S1Eval.ReflexGesture,
					EffectiveSubjectKey);
				if (Self->ReplicatedEmbodiment.EmbodimentSequence != SeqBefore)
				{
					StreamState->bAppliedPreTTFTSpeculative = true;
				}
			}
		});

	AsyncCallbacks.OnTurnDispatched.BindLambda(
		[SelfWeak, PlayerCompWeak, StreamState, EffectiveNPCId, EffectiveSubjectKey](
			EEGA_HarnessTurnStatus DispatchedStatus,
			const FEGA_HarnessTurnResult& DispatchedResult)
		{
			UEGA_AgentComponent* Self = SelfWeak.Get();
			if (!IsValid(Self)) return;

			if (DispatchedResult.TriggeredStateTreeEventTag.IsValid())
			{
				Self->DispatchIntentToStateTree(DispatchedResult.TriggeredStateTreeEventTag, FInstancedStruct());
			}

			if (DispatchedStatus != EEGA_HarnessTurnStatus::Accepted)
			{
				if (Self->ActiveDialogueTurnId == DispatchedResult.TurnId)
				{
					Self->ActiveDialogueTurnId.Invalidate();
				}
				StreamState->bRejectedBySystem1 = (DispatchedStatus == EEGA_HarnessTurnStatus::RejectedSanitizerSpam);
				Self->ClearActiveDynamicTurnSkillForTurn(StreamState->TurnSkillToken);
				Self->RefreshCachedAttitudeSnapshot(EffectiveSubjectKey, /*bForceRefresh=*/true);

				if (StreamState->bAppliedPreTTFTSpeculative && !StreamState->bEmbodimentCommitted)
				{
					Self->ApplyAuthoritativeEmbodimentState(
						EEGA_FaceEmotion::Neutral,
						EEGA_MicroLeakEmotion::None,
						EEGA_GestureIntent::None,
						EffectiveSubjectKey);
					StreamState->bAppliedPreTTFTSpeculative = false;
				}

				if (!DispatchedResult.LocalFallbackBark.IsEmpty())
				{
					Self->Multicast_BroadcastSpeechSentence(
						DispatchedResult.LocalFallbackBark,
						Self->ReplicatedEmbodiment.FaceEmotion,
						Self->ReplicatedEmbodiment.EmbodimentSequence);
				}

				if (UEGA_PlayerDialogueComponent* PlayerComp = PlayerCompWeak.Get(); IsValid(PlayerComp))
				{
					const bool bQuarantined =
						(DispatchedStatus == EEGA_HarnessTurnStatus::QuarantinedIgnored) ||
						(DispatchedResult.SanitizeResult.Verdict == EEGA_InputSanitizeVerdict::QuarantineIgnore3);
					const EEGA_SovereigntyVerdict NonAcceptedVerdict =
						(DispatchedStatus == EEGA_HarnessTurnStatus::FallbackStaticDialogue)
						? EEGA_SovereigntyVerdict::BypassedRouterOrEngineDisabled
						: EEGA_SovereigntyVerdict::Approved;

					PlayerComp->ApplyServerDialogueTurnOutcome(
						EffectiveNPCId,
						DispatchedResult.TurnId,
						NonAcceptedVerdict,
						0.0f,
						bQuarantined,
						DispatchedResult.LocalFallbackBark);
				}
				StreamState->bHandledFinalDispatch = true;
				return;
			}

			if (!DispatchedResult.bCompletedSynchronously && !StreamState->bHandledFinalDispatch)
			{
				if (!StreamState->bCompleted && DispatchedResult.TurnId.IsValid())
				{
					Self->ActiveDialogueTurnId = DispatchedResult.TurnId;
				}
				if (UEGA_PlayerDialogueComponent* PlayerComp = PlayerCompWeak.Get(); IsValid(PlayerComp))
				{
					PlayerComp->ApplyServerDialogueTurnOutcome(
						EffectiveNPCId,
						DispatchedResult.TurnId,
						EEGA_SovereigntyVerdict::Approved,
						0.0f,
						false,
						TEXT("StreamingInProgress"));
				}
			}
			StreamState->bHandledFinalDispatch = true;
		});

	FEGA_HarnessTurnResult LocalResult;
	const EEGA_HarnessTurnStatus TurnStatus = HarnessSub->BeginAsyncPlayerDialogueTurn(TurnReq, AsyncCallbacks, &LocalResult);
	if (OutTurnResult) *OutTurnResult = LocalResult;

	if (TurnStatus == EEGA_HarnessTurnStatus::Accepted
		&& !LocalResult.bCompletedSynchronously
		&& !StreamState->bCompleted
		&& LocalResult.TurnId.IsValid())
	{
		ActiveDialogueTurnId = LocalResult.TurnId;
	}
	else if (TurnStatus != EEGA_HarnessTurnStatus::Accepted && ActiveDialogueTurnId == LocalResult.TurnId)
	{
		ActiveDialogueTurnId.Invalidate();
	}

	if (TurnStatus == EEGA_HarnessTurnStatus::Accepted
		&& !LocalResult.bCompletedSynchronously
		&& !StreamState->bHandledFinalDispatch
		&& IsValid(CallingPlayerDialogueComp))
	{
		CallingPlayerDialogueComp->ApplyServerDialogueTurnOutcome(
			EffectiveNPCId,
			LocalResult.TurnId,
			EEGA_SovereigntyVerdict::Approved,
			0.0f,
			false,
			TEXT("StreamingInProgress"));
	}

	return TurnStatus;
}

bool UEGA_AgentComponent::EndServerPlayerDialogue(
	FName RawPlayerSubjectKey,
	AActor* InitiatorActor,
	FGuid* OutConsolidationReqId)
{
	if (OutConsolidationReqId) *OutConsolidationReqId = FGuid();
	if (!HasAgentAuthority()) return false;

	// Reject foreign player attempting to terminate another player's active dialogue session.
	if (IsValid(InitiatorActor)
		&& bInActiveDialogueSession
		&& IsValid(ActiveDialogueInterlocutorActor.Get())
		&& ActiveDialogueInterlocutorActor.Get() != InitiatorActor)
	{
		return false;
	}

	ClearActiveDialogueSession(InitiatorActor);
	ClearActiveDynamicTurnSkills();

	UEGA_HarnessWorldSubsystem* HarnessSub = UEGA_HarnessWorldSubsystem::Get(this);
	if (!HarnessSub) return false;

	const FName EffectiveNPCId = ResolveEffectiveNPCId();
	if (EffectiveNPCId.IsNone()) return false;

	const FName EffectiveSubjectKey = ResolveEffectiveDialogueSubjectKey(RawPlayerSubjectKey, InitiatorActor);
	if (IsValid(CharacterCard))
	{
		FEGA_NPCSpatialState ExistingSpatial;
		if (HarnessSub->GetNPCSpatialState(EffectiveNPCId, ExistingSpatial))
		{
			HarnessSub->SetNPCSpatialPersonaMetadata(
				EffectiveNPCId,
				CharacterCard,
				ExistingSpatial.ShortPersonaSummary,
				CurrentLocationTag.IsValid() ? CurrentLocationTag : ExistingSpatial.CurrentLocationTag);
		}
	}

	return HarnessSub->EndPlayerDialogueSession(
		EffectiveNPCId,
		EffectiveSubjectKey,
		/*CurrentDay=*/-1,
		FOnEGAConsolidationCompleted(),
		OutConsolidationReqId);
}

namespace EGA_AgentTaskInternal
{
	static EEGA_ActiveGoalStatus ConvertTaskStatusToLegacyGoalStatus(EEGA_AgentTaskStatus Status)
	{
		switch (Status)
		{
		case EEGA_AgentTaskStatus::Completed: return EEGA_ActiveGoalStatus::Completed;
		case EEGA_AgentTaskStatus::Failed:
		case EEGA_AgentTaskStatus::Abandoned: return EEGA_ActiveGoalStatus::Failed;
		case EEGA_AgentTaskStatus::ReturningToReport: return EEGA_ActiveGoalStatus::ReturningToReport;
		default: return EEGA_ActiveGoalStatus::Active;
		}
	}

	static EEGA_AgentTaskStatus ConvertLegacyGoalStatusToTaskStatus(EEGA_ActiveGoalStatus Status)
	{
		switch (Status)
		{
		case EEGA_ActiveGoalStatus::Completed: return EEGA_AgentTaskStatus::Completed;
		case EEGA_ActiveGoalStatus::Failed: return EEGA_AgentTaskStatus::Failed;
		case EEGA_ActiveGoalStatus::ReturningToReport: return EEGA_AgentTaskStatus::ReturningToReport;
		default: return EEGA_AgentTaskStatus::InProgress;
		}
	}

	static const TCHAR* TaskStatusToShortString(EEGA_AgentTaskStatus Status)
	{
		switch (Status)
		{
		case EEGA_AgentTaskStatus::Pending: return TEXT("Pending");
		case EEGA_AgentTaskStatus::InProgress: return TEXT("InProgress");
		case EEGA_AgentTaskStatus::AwaitingCheckpoint: return TEXT("Checkpoint");
		case EEGA_AgentTaskStatus::Blocked: return TEXT("Blocked");
		case EEGA_AgentTaskStatus::ReturningToReport: return TEXT("ReturningToReport");
		case EEGA_AgentTaskStatus::Completed: return TEXT("Completed");
		case EEGA_AgentTaskStatus::Failed: return TEXT("Failed");
		case EEGA_AgentTaskStatus::Abandoned: return TEXT("Abandoned");
		default: return TEXT("InProgress");
		}
	}

	static void MirrorTaskToLegacyGoals(TArray<FEGA_ActiveGoalEntry>& ActiveGoals, const FEGA_AgentTask& Task, int32 MaxGoals)
	{
		if (Task.TaskId.IsEmpty()) return;
		const FName GoalKey(*Task.TaskId);
		const int32 ActiveIdx = Task.FindActiveSubStepIndex();
		const FName TargetKey = (ActiveIdx != INDEX_NONE && !Task.SubSteps[ActiveIdx].TargetId.IsEmpty())
			? FName(*Task.SubSteps[ActiveIdx].TargetId)
			: NAME_None;

		for (FEGA_ActiveGoalEntry& Existing : ActiveGoals)
		{
			if (Existing.GoalId != GoalKey) continue;
			if (!Task.PrincipalEntityId.IsEmpty()) Existing.PrincipalEntityId = FName(*Task.PrincipalEntityId);
			if (!Task.CurrentObjective.IsEmpty()) Existing.ObjectiveSummary = Task.CurrentObjective;
			else if (!Task.Title.IsEmpty()) Existing.ObjectiveSummary = Task.Title;
			if (!TargetKey.IsNone()) Existing.TargetEntityOrObjectId = TargetKey;
			if (!Task.RequestedItemOrTopic.IsEmpty()) Existing.RequestedItemOrTopic = Task.RequestedItemOrTopic;
			if (Task.RequestedQuantity > 0) Existing.RequestedQuantity = Task.RequestedQuantity;
			Existing.Status = ConvertTaskStatusToLegacyGoalStatus(Task.Status);
			if (!Task.BlockedReason.IsEmpty()) Existing.ProgressNote = Task.BlockedReason;
			Existing.Priority01 = Task.Priority01;
			return;
		}

		if (ActiveGoals.Num() >= MaxGoals)
		{
			int32 EvictIdx = INDEX_NONE;
			for (int32 Idx = 0; Idx < ActiveGoals.Num(); ++Idx)
			{
				if (!ActiveGoals[Idx].IsOpen()) { EvictIdx = Idx; break; }
			}
			if (EvictIdx == INDEX_NONE)
			{
				EvictIdx = 0;
				for (int32 Idx = 1; Idx < ActiveGoals.Num(); ++Idx)
				{
					if (ActiveGoals[Idx].Priority01 < ActiveGoals[EvictIdx].Priority01) EvictIdx = Idx;
				}
			}
			ActiveGoals.RemoveAt(EvictIdx);
		}

		FEGA_ActiveGoalEntry Added;
		Added.GoalId = GoalKey;
		if (!Task.PrincipalEntityId.IsEmpty()) Added.PrincipalEntityId = FName(*Task.PrincipalEntityId);
		Added.ObjectiveSummary = !Task.CurrentObjective.IsEmpty() ? Task.CurrentObjective : Task.Title;
		Added.TargetEntityOrObjectId = TargetKey;
		Added.RequestedItemOrTopic = Task.RequestedItemOrTopic;
		Added.RequestedQuantity = Task.RequestedQuantity;
		Added.Status = ConvertTaskStatusToLegacyGoalStatus(Task.Status);
		Added.ProgressNote = Task.BlockedReason;
		Added.Priority01 = Task.Priority01;
		ActiveGoals.Add(MoveTemp(Added));
	}

	static AActor* FindEntityActorInWorld(const UWorld* World, const FString& EntityId)
	{
		if (!World || EntityId.IsEmpty()) return nullptr;
		const FString Trimmed = EntityId.TrimStartAndEnd();
		if (Trimmed.IsEmpty()) return nullptr;

		if (Trimmed.StartsWith(TEXT("Player"), ESearchCase::IgnoreCase))
		{
			for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
			{
				if (const APlayerController* PC = It->Get(); IsValid(PC) && IsValid(PC->GetPawn()))
				{
					return PC->GetPawn();
				}
			}
		}

		for (TActorIterator<AActor> It(const_cast<UWorld*>(World)); It; ++It)
		{
			AActor* Candidate = *It;
			if (!IsValid(Candidate)) continue;
			if (const UEGA_AgentComponent* Comp = Candidate->FindComponentByClass<UEGA_AgentComponent>(); IsValid(Comp))
			{
				if (Comp->ResolveEffectiveNPCId().ToString().Equals(Trimmed, ESearchCase::IgnoreCase))
				{
					return Candidate;
				}
			}
		}
		return nullptr;
	}
}

bool UEGA_AgentComponent::UpsertActiveGoal(const FEGA_ActiveGoalEntry& InGoal)
{
	if (InGoal.GoalId.IsNone()) return false;

	FEGA_AgentTask MirroredTask;
	MirroredTask.TaskId = InGoal.GoalId.ToString();
	MirroredTask.Title = !InGoal.ObjectiveSummary.IsEmpty() ? InGoal.ObjectiveSummary.Left(64) : MirroredTask.TaskId;
	MirroredTask.PrincipalEntityId = !InGoal.PrincipalEntityId.IsNone() ? InGoal.PrincipalEntityId.ToString() : FString();
	MirroredTask.Origin = MirroredTask.PrincipalEntityId.StartsWith(TEXT("Player"), ESearchCase::IgnoreCase)
		? EEGA_AgentTaskOrigin::PlayerCommission
		: (!MirroredTask.PrincipalEntityId.IsEmpty() ? EEGA_AgentTaskOrigin::NPCCommission : EEGA_AgentTaskOrigin::SelfMotivated);
	MirroredTask.Priority01 = FMath::Clamp(InGoal.Priority01, 0.0f, 1.0f);
	MirroredTask.Status = EGA_AgentTaskInternal::ConvertLegacyGoalStatusToTaskStatus(InGoal.Status);
	MirroredTask.CurrentObjective = InGoal.ObjectiveSummary;
	MirroredTask.BlockedReason = InGoal.ProgressNote;
	MirroredTask.RequestedItemOrTopic = InGoal.RequestedItemOrTopic;
	MirroredTask.RequestedQuantity = InGoal.RequestedQuantity;
	if (!InGoal.TargetEntityOrObjectId.IsNone())
	{
		FEGA_TaskSubStep Step;
		Step.StepId = TEXT("step_1");
		Step.Description = !InGoal.ObjectiveSummary.IsEmpty() ? InGoal.ObjectiveSummary.Left(48) : InGoal.TargetEntityOrObjectId.ToString();
		Step.StepKind = (InGoal.Status == EEGA_ActiveGoalStatus::ReturningToReport)
			? EEGA_ActionStepKind::ReportToEntity
			: EEGA_ActionStepKind::MoveTo;
		Step.TargetId = InGoal.TargetEntityOrObjectId.ToString();
		Step.Status = MirroredTask.IsTerminal() ? EEGA_TaskSubStepStatus::Done : EEGA_TaskSubStepStatus::Active;
		MirroredTask.SubSteps.Add(MoveTemp(Step));
	}

	return CreateOrUpdateAgentTask(MirroredTask, /*bAllowClearPrincipal=*/false);
}

bool UEGA_AgentComponent::CompleteOrFailActiveGoal(
	FName GoalId,
	EEGA_ActiveGoalStatus TerminalStatus,
	const FString& FinalNote)
{
	if (GoalId.IsNone()) return false;
	const EEGA_AgentTaskStatus TaskTerminal =
		(TerminalStatus == EEGA_ActiveGoalStatus::Failed)
		? EEGA_AgentTaskStatus::Failed
		: EEGA_AgentTaskStatus::Completed;
	return CompleteOrAbandonAgentTask(GoalId.ToString(), TaskTerminal, FinalNote);
}

bool UEGA_AgentComponent::HasActiveOpenGoals() const
{
	for (const FEGA_ActiveGoalEntry& Entry : ActiveGoals)
	{
		if (Entry.IsOpen()) return true;
	}
	return false;
}

bool UEGA_AgentComponent::GetHighestPriorityOpenGoal(FEGA_ActiveGoalEntry& OutGoal) const
{
	const FEGA_ActiveGoalEntry* Best = nullptr;
	for (const FEGA_ActiveGoalEntry& Entry : ActiveGoals)
	{
		if (!Entry.IsOpen()) continue;
		if (!Best)
		{
			Best = &Entry;
			continue;
		}
		if (Entry.Priority01 > Best->Priority01 + 0.001f
			|| (FMath::IsNearlyEqual(Entry.Priority01, Best->Priority01, 0.001f)
				&& Entry.Status == EEGA_ActiveGoalStatus::ReturningToReport
				&& Best->Status != EEGA_ActiveGoalStatus::ReturningToReport))
		{
			Best = &Entry;
		}
	}
	if (!Best) return false;
	OutGoal = *Best;
	return true;
}

FString UEGA_AgentComponent::FormatActiveGoalsCompact() const
{
	TArray<FString> Lines;
	for (const FEGA_ActiveGoalEntry& Entry : ActiveGoals)
	{
		if (!Entry.IsOpen()) continue;
		const TCHAR* StatusStr = (Entry.Status == EEGA_ActiveGoalStatus::ReturningToReport)
			? TEXT("ReturningToReport")
			: TEXT("Active");
		TArray<FString> Parts;
		Parts.Add(FString::Printf(TEXT("Goal=%s"), *Entry.GoalId.ToString()));
		Parts.Add(FString::Printf(TEXT("Status=%s"), StatusStr));
		if (!Entry.PrincipalEntityId.IsNone()) Parts.Add(FString::Printf(TEXT("Principal=%s"), *Entry.PrincipalEntityId.ToString()));
		if (!Entry.TargetEntityOrObjectId.IsNone()) Parts.Add(FString::Printf(TEXT("Target=%s"), *Entry.TargetEntityOrObjectId.ToString()));
		if (!Entry.RequestedItemOrTopic.IsEmpty())
		{
			if (Entry.RequestedQuantity > 0)
			{
				Parts.Add(FString::Printf(TEXT("Item=%sx%d"), *Entry.RequestedItemOrTopic, Entry.RequestedQuantity));
			}
			else
			{
				Parts.Add(FString::Printf(TEXT("Topic=%s"), *Entry.RequestedItemOrTopic));
			}
		}
		if (!Entry.ObjectiveSummary.IsEmpty()) Parts.Add(FString::Printf(TEXT("Obj=%s"), *Entry.ObjectiveSummary));
		if (!Entry.ProgressNote.IsEmpty()) Parts.Add(FString::Printf(TEXT("Note=%s"), *Entry.ProgressNote));
		Lines.Add(FString::Printf(TEXT("- %s"), *FString::Join(Parts, TEXT(" | "))));
	}
	return FString::Join(Lines, TEXT("\n"));
}

bool UEGA_AgentComponent::CreateOrUpdateAgentTask(const FEGA_AgentTask& InTask, bool bAllowClearPrincipal)
{
	const FString TrimmedId = InTask.TaskId.TrimStartAndEnd();
	if (TrimmedId.IsEmpty()) return false;

	for (FEGA_AgentTask& Existing : ActiveAgentTasks)
	{
		if (!Existing.TaskId.Equals(TrimmedId, ESearchCase::IgnoreCase)) continue;

		// EGA v5.0.2 [P0-7]: Terminal tasks (Completed/Failed/Abandoned) cannot be resurrected or modified.
		if (Existing.IsTerminal()) return false;

		// EGA v5.0.1 [P0-1]: Validate objective-predicate guard BEFORE mutating ANY field on Existing!
		const FEGA_CompletionPredicate& EffectivePred = (InTask.CompletionPredicate.Kind != EEGA_CompletionPredicateKind::None)
			? InTask.CompletionPredicate
			: Existing.CompletionPredicate;
		if (InTask.Status == EEGA_AgentTaskStatus::Completed
			&& EffectivePred.Kind != EEGA_CompletionPredicateKind::None
			&& !EffectivePred.IsSatisfied())
		{
			return false;
		}

		if (!InTask.Title.TrimStartAndEnd().IsEmpty()) Existing.Title = InTask.Title.TrimStartAndEnd();
		if (InTask.Origin != EEGA_AgentTaskOrigin::SelfMotivated || Existing.Origin == EEGA_AgentTaskOrigin::SelfMotivated)
		{
			Existing.Origin = InTask.Origin;
		}
		// Critical Principal Invariant: NEVER erase an established PrincipalEntityId on partial update unless explicitly permitted!
		const FString IncomingPrincipal = InTask.PrincipalEntityId.TrimStartAndEnd();
		if (!IncomingPrincipal.IsEmpty() || bAllowClearPrincipal)
		{
			Existing.PrincipalEntityId = IncomingPrincipal;
		}
		Existing.Priority01 = FMath::Clamp(InTask.Priority01, 0.0f, 1.0f);
		if (InTask.DeadlineSimTimeHours > 0.0) Existing.DeadlineSimTimeHours = InTask.DeadlineSimTimeHours;
		if (InTask.CompletionPredicate.Kind != EEGA_CompletionPredicateKind::None && Existing.CompletionPredicate.Kind == EEGA_CompletionPredicateKind::None)
		{
			Existing.CompletionPredicate = InTask.CompletionPredicate;
		}
		Existing.Status = InTask.Status;
		if (!InTask.CurrentObjective.TrimStartAndEnd().IsEmpty()) Existing.CurrentObjective = InTask.CurrentObjective.TrimStartAndEnd();
		if (InTask.Status == EEGA_AgentTaskStatus::Blocked)
		{
			if (!InTask.BlockedReason.TrimStartAndEnd().IsEmpty()) Existing.BlockedReason = InTask.BlockedReason.TrimStartAndEnd();
		}
		else if (!InTask.BlockedReason.TrimStartAndEnd().IsEmpty())
		{
			Existing.BlockedReason = InTask.BlockedReason.TrimStartAndEnd();
		}
		else
		{
			Existing.BlockedReason.Reset();
		}
		if (!InTask.SubSteps.IsEmpty())
		{
			Existing.SubSteps = InTask.SubSteps;
			for (int32 Idx = 0; Idx < Existing.SubSteps.Num(); ++Idx)
			{
				if (Existing.SubSteps[Idx].StepId.IsEmpty()) Existing.SubSteps[Idx].StepId = FString::Printf(TEXT("step_%d"), Idx + 1);
			}
		}
		Existing.bNotifyPrincipalOnResolution = InTask.bNotifyPrincipalOnResolution;
		if (!InTask.RequestedItemOrTopic.TrimStartAndEnd().IsEmpty()) Existing.RequestedItemOrTopic = InTask.RequestedItemOrTopic.TrimStartAndEnd();
		if (InTask.RequestedQuantity > 0) Existing.RequestedQuantity = InTask.RequestedQuantity;
		if (InTask.LinkedExternalQuestId.IsValid()) Existing.LinkedExternalQuestId = InTask.LinkedExternalQuestId;

		EGA_AgentTaskInternal::MirrorTaskToLegacyGoals(ActiveGoals, Existing, MaxActiveGoals);
		return true;
	}

	// EGA v5.0.1 [P0-1]: Validate brand-new task objective-predicate guard BEFORE evicting any existing task!
	if (InTask.Status == EEGA_AgentTaskStatus::Completed
		&& InTask.CompletionPredicate.Kind != EEGA_CompletionPredicateKind::None
		&& !InTask.CompletionPredicate.IsSatisfied())
	{
		return false;
	}

	if (ActiveAgentTasks.Num() >= MaxActiveAgentTasks)
	{
		int32 EvictIdx = INDEX_NONE;
		for (int32 Idx = 0; Idx < ActiveAgentTasks.Num(); ++Idx)
		{
			if (ActiveAgentTasks[Idx].IsTerminal()) { EvictIdx = Idx; break; }
		}
		if (EvictIdx == INDEX_NONE)
		{
			EvictIdx = 0;
			for (int32 Idx = 1; Idx < ActiveAgentTasks.Num(); ++Idx)
			{
				if (ActiveAgentTasks[Idx].Priority01 < ActiveAgentTasks[EvictIdx].Priority01) EvictIdx = Idx;
			}
		}
		ActiveAgentTasks.RemoveAt(EvictIdx);
	}

	FEGA_AgentTask Added = InTask;
	Added.TaskId = TrimmedId;
	Added.Title = !Added.Title.TrimStartAndEnd().IsEmpty() ? Added.Title.TrimStartAndEnd() : Added.TaskId;
	Added.PrincipalEntityId = Added.PrincipalEntityId.TrimStartAndEnd();
	Added.Priority01 = FMath::Clamp(Added.Priority01, 0.0f, 1.0f);
	if (Added.CreatedSimTimeHours <= 0.0)
	{
		if (const UEGA_MCPBridgeSubsystem* MCPBridge = UEGA_MCPBridgeSubsystem::Get(this); IsValid(MCPBridge))
		{
			if (const IEGA_TimeWeatherPort* TimePort = MCPBridge->GetTimeWeatherPort().GetInterface())
			{
				const FEGA_TimeWeatherSnapshot Snap = TimePort->GetTimeWeatherSnapshot();
				Added.CreatedSimTimeHours = static_cast<double>(FMath::Max(0, Snap.DayIndex - 1)) * 24.0 + static_cast<double>(Snap.HourOfDay);
			}
		}
	}
	if (Added.Status == EEGA_AgentTaskStatus::Pending) Added.Status = EEGA_AgentTaskStatus::InProgress;
	for (int32 Idx = 0; Idx < Added.SubSteps.Num(); ++Idx)
	{
		if (Added.SubSteps[Idx].StepId.IsEmpty()) Added.SubSteps[Idx].StepId = FString::Printf(TEXT("step_%d"), Idx + 1);
	}
	if (!Added.SubSteps.IsEmpty() && Added.FindActiveSubStepIndex() != INDEX_NONE)
	{
		const int32 FirstOpen = Added.FindActiveSubStepIndex();
		if (Added.SubSteps[FirstOpen].Status == EEGA_TaskSubStepStatus::Pending)
		{
			Added.SubSteps[FirstOpen].Status = EEGA_TaskSubStepStatus::Active;
		}
	}

	EGA_AgentTaskInternal::MirrorTaskToLegacyGoals(ActiveGoals, Added, MaxActiveGoals);
	ActiveAgentTasks.Add(MoveTemp(Added));
	return true;
}

bool UEGA_AgentComponent::CompleteOrAbandonAgentTask(
	const FString& TaskId,
	EEGA_AgentTaskStatus TerminalStatus,
	const FString& ResolutionNote)
{
	const FString TrimmedId = TaskId.TrimStartAndEnd();
	if (TrimmedId.IsEmpty()) return false;

	const EEGA_AgentTaskStatus EffectiveTerminal =
		(TerminalStatus == EEGA_AgentTaskStatus::Failed || TerminalStatus == EEGA_AgentTaskStatus::Abandoned)
		? TerminalStatus
		: EEGA_AgentTaskStatus::Completed;

	for (FEGA_AgentTask& Task : ActiveAgentTasks)
	{
		if (!Task.TaskId.Equals(TrimmedId, ESearchCase::IgnoreCase)) continue;
		// EGA v5.0.2 [P0-7]: Enforce legal transitions & objective predicate inside CompleteOrAbandonAgentTask for EVERY caller!
		// Never resurrect a terminal (`Failed`/`Abandoned`/`Completed`) task, and never mark Completed with an unsatisfied predicate.
		if (Task.IsTerminal()) return false;
		if (EffectiveTerminal == EEGA_AgentTaskStatus::Completed
			&& Task.CompletionPredicate.Kind != EEGA_CompletionPredicateKind::None
			&& !Task.CompletionPredicate.IsSatisfied())
		{
			return false;
		}
		Task.Status = EffectiveTerminal;
		if (!ResolutionNote.TrimStartAndEnd().IsEmpty())
		{
			Task.BlockedReason = ResolutionNote.TrimStartAndEnd();
		}
		else if (EffectiveTerminal == EEGA_AgentTaskStatus::Completed)
		{
			Task.BlockedReason.Reset();
		}
		for (FEGA_TaskSubStep& Step : Task.SubSteps)
		{
			if (Step.Status == EEGA_TaskSubStepStatus::Pending || Step.Status == EEGA_TaskSubStepStatus::Active)
			{
				Step.Status = (EffectiveTerminal == EEGA_AgentTaskStatus::Completed)
					? EEGA_TaskSubStepStatus::Done
					: EEGA_TaskSubStepStatus::Skipped;
			}
		}
		EGA_AgentTaskInternal::MirrorTaskToLegacyGoals(ActiveGoals, Task, MaxActiveGoals);
		return true;
	}
	return false;
}

bool UEGA_AgentComponent::MarkTaskBlocked(
	const FString& TaskId,
	const FString& InBlockedReason,
	bool bTriggerImmediateWake)
{
	const FString TrimmedId = TaskId.TrimStartAndEnd();
	if (TrimmedId.IsEmpty()) return false;

	for (FEGA_AgentTask& Task : ActiveAgentTasks)
	{
		if (!Task.TaskId.Equals(TrimmedId, ESearchCase::IgnoreCase) || Task.IsTerminal()) continue;

		const FString EffectiveReason = !InBlockedReason.TrimStartAndEnd().IsEmpty()
			? InBlockedReason.TrimStartAndEnd()
			: TEXT("TaskInvariantBlocked");
		if (Task.Status == EEGA_AgentTaskStatus::Blocked && Task.BlockedReason.Equals(EffectiveReason, ESearchCase::IgnoreCase))
		{
			return true;
		}

		Task.Status = EEGA_AgentTaskStatus::Blocked;
		Task.BlockedReason = EffectiveReason;
		EGA_AgentTaskInternal::MirrorTaskToLegacyGoals(ActiveGoals, Task, MaxActiveGoals);

		if (bTriggerImmediateWake && HasAgentAuthority())
		{
			if (UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(this); IsValid(Harness))
			{
				Harness->NotifyTaskCheckpointImmediate(
					ResolveEffectiveNPCId(),
					FName(TEXT("TaskBlockedReplan")),
					FString::Printf(TEXT("Task %s blocked: %s"), *Task.TaskId, *EffectiveReason),
					0.96f);
			}
		}
		return true;
	}
	return false;
}

bool UEGA_AgentComponent::AdvanceOrFailTaskSubStep(
	const FString& TaskId,
	const FString& StepId,
	bool bSucceeded,
	const FString& FailureReason)
{
	FEGA_AgentTask* TargetTask = nullptr;
	const FString TrimmedTaskId = TaskId.TrimStartAndEnd();
	if (!TrimmedTaskId.IsEmpty())
	{
		for (FEGA_AgentTask& Task : ActiveAgentTasks)
		{
			if (Task.TaskId.Equals(TrimmedTaskId, ESearchCase::IgnoreCase) && Task.IsOpen())
			{
				TargetTask = &Task;
				break;
			}
		}
	}
	else
	{
		for (FEGA_AgentTask& Task : ActiveAgentTasks)
		{
			if (!Task.IsOpen()) continue;
			if (!TargetTask || Task.Priority01 > TargetTask->Priority01) TargetTask = &Task;
		}
	}
	if (!TargetTask) return false;

	int32 StepIdx = INDEX_NONE;
	const FString TrimmedStepId = StepId.TrimStartAndEnd();
	if (!TrimmedStepId.IsEmpty())
	{
		for (int32 Idx = 0; Idx < TargetTask->SubSteps.Num(); ++Idx)
		{
			if (TargetTask->SubSteps[Idx].StepId.Equals(TrimmedStepId, ESearchCase::IgnoreCase))
			{
				StepIdx = Idx;
				break;
			}
		}
	}
	if (StepIdx == INDEX_NONE) StepIdx = TargetTask->FindActiveSubStepIndex();
	if (StepIdx == INDEX_NONE) return false;

	FEGA_TaskSubStep& Step = TargetTask->SubSteps[StepIdx];
	if (bSucceeded)
	{
		Step.Status = EEGA_TaskSubStepStatus::Done;
		Step.FailureReason.Reset();
		const int32 NextIdx = TargetTask->FindActiveSubStepIndex();
		if (NextIdx != INDEX_NONE)
		{
			TargetTask->SubSteps[NextIdx].Status = EEGA_TaskSubStepStatus::Active;
			TargetTask->Status = EEGA_AgentTaskStatus::InProgress;
		}
		else
		{
			// EGA v4.1.2: Do NOT flip prematurely to ReturningToReport when a single MoveTo substep finishes (before buying/settling!).
			// Reserve ReturningToReport for explicit LLM updates or actual ReportToEntity substeps.
			const bool bAlreadyOrReportStep = (Step.StepKind == EEGA_ActionStepKind::ReportToEntity)
				|| (TargetTask->Status == EEGA_AgentTaskStatus::ReturningToReport);
			TargetTask->Status = (bAlreadyOrReportStep && TargetTask->bNotifyPrincipalOnResolution && !TargetTask->PrincipalEntityId.IsEmpty())
				? EEGA_AgentTaskStatus::ReturningToReport
				: EEGA_AgentTaskStatus::AwaitingCheckpoint;
		}
		EGA_AgentTaskInternal::MirrorTaskToLegacyGoals(ActiveGoals, *TargetTask, MaxActiveGoals);
		return true;
	}

	++Step.RetryCount;
	Step.FailureReason = !FailureReason.TrimStartAndEnd().IsEmpty() ? FailureReason.TrimStartAndEnd() : TEXT("SubStepFailed");
	if (Step.RetryCount >= 2)
	{
		Step.Status = EEGA_TaskSubStepStatus::Failed;
		MarkTaskBlocked(TargetTask->TaskId, Step.FailureReason, /*bTriggerImmediateWake=*/true);
	}
	else
	{
		EGA_AgentTaskInternal::MirrorTaskToLegacyGoals(ActiveGoals, *TargetTask, MaxActiveGoals);
	}
	return true;
}

TArray<FEGA_AgentTask> UEGA_AgentComponent::GetActiveAgentTasks(bool bIncludeTerminal) const
{
	TArray<FEGA_AgentTask> Out;
	for (const FEGA_AgentTask& Task : ActiveAgentTasks)
	{
		if (bIncludeTerminal || Task.IsOpen()) Out.Add(Task);
	}
	Out.Sort([](const FEGA_AgentTask& A, const FEGA_AgentTask& B)
	{
		if (A.IsOpen() != B.IsOpen()) return A.IsOpen();
		if (!FMath::IsNearlyEqual(A.Priority01, B.Priority01, 0.001f)) return A.Priority01 > B.Priority01;
		const bool bABoost = (A.Status == EEGA_AgentTaskStatus::Blocked || A.Status == EEGA_AgentTaskStatus::ReturningToReport);
		const bool bBBoost = (B.Status == EEGA_AgentTaskStatus::Blocked || B.Status == EEGA_AgentTaskStatus::ReturningToReport);
		if (bABoost != bBBoost) return bABoost;
		return A.TaskId < B.TaskId;
	});
	return Out;
}

bool UEGA_AgentComponent::HasOpenAgentTasks() const
{
	for (const FEGA_AgentTask& Task : ActiveAgentTasks)
	{
		if (Task.IsOpen()) return true;
	}
	return HasActiveOpenGoals();
}

bool UEGA_AgentComponent::GetHighestPriorityOpenTask(FEGA_AgentTask& OutTask) const
{
	const TArray<FEGA_AgentTask> OpenTasks = GetActiveAgentTasks(/*bIncludeTerminal=*/false);
	if (OpenTasks.IsEmpty()) return false;
	OutTask = OpenTasks[0];
	return true;
}

FString UEGA_AgentComponent::FormatCompactActiveTasksPrompt(int32 MaxChars) const
{
	const int32 SafeMaxChars = FMath::Max(64, MaxChars);
	const TArray<FEGA_AgentTask> OpenTasks = GetActiveAgentTasks(/*bIncludeTerminal=*/false);
	if (OpenTasks.IsEmpty())
	{
		const FString Legacy = FormatActiveGoalsCompact();
		return (Legacy.Len() > SafeMaxChars) ? Legacy.Left(SafeMaxChars) : Legacy;
	}

	TArray<FString> Lines;
	int32 UsedChars = 0;
	for (const FEGA_AgentTask& Task : OpenTasks)
	{
		TArray<FString> Parts;
		Parts.Add(FString::Printf(TEXT("[%s] %s"), *Task.TaskId, EGA_AgentTaskInternal::TaskStatusToShortString(Task.Status)));
		if (!Task.PrincipalEntityId.IsEmpty()) Parts.Add(FString::Printf(TEXT("Principal=%s"), *Task.PrincipalEntityId));
		if (!Task.RequestedItemOrTopic.IsEmpty())
		{
			if (Task.RequestedQuantity > 0) Parts.Add(FString::Printf(TEXT("Item=%sx%d"), *Task.RequestedItemOrTopic, Task.RequestedQuantity));
			else Parts.Add(FString::Printf(TEXT("Topic=%s"), *Task.RequestedItemOrTopic));
		}
		const FString ObjText = !Task.CurrentObjective.IsEmpty() ? Task.CurrentObjective : Task.Title;
		if (!ObjText.IsEmpty()) Parts.Add(FString::Printf(TEXT("Obj=%s"), *ObjText.Left(72)));
		const int32 ActiveIdx = Task.FindActiveSubStepIndex();
		if (ActiveIdx != INDEX_NONE)
		{
			const FEGA_TaskSubStep& ActiveStep = Task.SubSteps[ActiveIdx];
			Parts.Add(FString::Printf(TEXT("Step=%s(%s)"), *ActiveStep.StepId, *ActiveStep.TargetId));
		}
		if (Task.Status == EEGA_AgentTaskStatus::Blocked && !Task.BlockedReason.IsEmpty())
		{
			Parts.Add(FString::Printf(TEXT("Blocked=%s"), *Task.BlockedReason.Left(64)));
		}

		const FString Line = FString::Printf(TEXT("- %s"), *FString::Join(Parts, TEXT(" | ")));
		const int32 NextLen = UsedChars + (Lines.IsEmpty() ? 0 : 1) + Line.Len();
		if (NextLen > SafeMaxChars)
		{
			const int32 Remaining = SafeMaxChars - UsedChars - (Lines.IsEmpty() ? 0 : 1);
			if (Remaining >= 24) Lines.Add(Line.Left(Remaining));
			break;
		}
		Lines.Add(Line);
		UsedChars = NextLen;
	}
	return FString::Join(Lines, TEXT("\n"));
}

int32 UEGA_AgentComponent::EvaluateTaskInvariants(double CurrentSimTimeHours)
{
	if (!HasAgentAuthority() || ActiveAgentTasks.IsEmpty()) return 0;

	const UWorld* World = GetWorld();
	UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(this);
	int32 NewlyBlocked = 0;

	struct FPendingInvariantWake
	{
		FName TriggerCategory = NAME_None;
		FString TriggerDetail;
		float Urgency01 = 0.94f;
	};
	TArray<FPendingInvariantWake> PendingWakes;

	for (FEGA_AgentTask& Task : ActiveAgentTasks)
	{
		if (!Task.IsOpen()) continue;

		// EGA v4.1.2: Auto-unblock tasks previously blocked on TargetIncapacitated once the target recovers to Active!
		if (Task.Status == EEGA_AgentTaskStatus::Blocked)
		{
			if (World && IsValid(Harness) && Task.BlockedReason.StartsWith(TEXT("TargetIncapacitated:")))
			{
				const FString BlockedTargetId = Task.BlockedReason.Mid(20).TrimStartAndEnd();
				if (!BlockedTargetId.IsEmpty())
				{
					if (AActor* TargetActor = EGA_AgentTaskInternal::FindEntityActorInWorld(World, BlockedTargetId);
						IsValid(TargetActor) && Harness->ResolveActorIncapacitationState(TargetActor) == EEGA_CombatIncapacitationState::Active)
					{
						Task.Status = EEGA_AgentTaskStatus::InProgress;
						Task.BlockedReason.Reset();
						EGA_AgentTaskInternal::MirrorTaskToLegacyGoals(ActiveGoals, Task, MaxActiveGoals);
						if (!IsInActiveDialogue() && !IsAwaitingDeliberation() && GetIncapacitationState() == EEGA_CombatIncapacitationState::Active)
						{
							PendingWakes.Add({
								FName(TEXT("TaskUnblockedRecovered")),
								FString::Printf(TEXT("Task %s unblocked: target %s recovered to Active"), *Task.TaskId, *BlockedTargetId),
								0.94f
							});
						}
					}
				}
			}
			continue;
		}

		// 1. Deadline expiration invariant
		if (Task.DeadlineSimTimeHours > 0.0 && CurrentSimTimeHours >= Task.DeadlineSimTimeHours)
		{
			const FString TaskIdCopy = Task.TaskId;
			if (MarkTaskBlocked(TaskIdCopy, TEXT("DeadlineExpired"), /*bTriggerImmediateWake=*/false))
			{
				++NewlyBlocked;
				PendingWakes.Add({
					FName(TEXT("TaskBlockedReplan")),
					FString::Printf(TEXT("Task %s blocked: DeadlineExpired"), *TaskIdCopy),
					0.96f
				});
			}
			continue;
		}

		// 2. Repeated sub-step failure invariant (RetryCount >= 2)
		bool bBlockedByRetry = false;
		for (const FEGA_TaskSubStep& Step : Task.SubSteps)
		{
			if (Step.RetryCount >= 2 && Step.Status != EEGA_TaskSubStepStatus::Done && Step.Status != EEGA_TaskSubStepStatus::Skipped)
			{
				const FString TaskIdCopy = Task.TaskId;
				const FString Reason = !Step.FailureReason.IsEmpty() ? Step.FailureReason : TEXT("SubStepRetryLimitExceeded");
				if (MarkTaskBlocked(TaskIdCopy, Reason, /*bTriggerImmediateWake=*/false))
				{
					++NewlyBlocked;
					PendingWakes.Add({
						FName(TEXT("TaskBlockedReplan")),
						FString::Printf(TEXT("Task %s blocked: %s"), *TaskIdCopy, *Reason),
						0.96f
					});
				}
				bBlockedByRetry = true;
				break;
			}
		}
		if (bBlockedByRetry) continue;

		// 3. Target/Principal permanent death invariant (EGA v4.1.2: only PermanentlyDead blocks tasks; transient ~15s KnockedOut does NOT!)
		if (World && IsValid(Harness))
		{
			FString TargetIdToCheck;
			if (Task.Status == EEGA_AgentTaskStatus::ReturningToReport && !Task.PrincipalEntityId.IsEmpty())
			{
				TargetIdToCheck = Task.PrincipalEntityId;
			}
			else
			{
				const int32 ActiveIdx = Task.FindActiveSubStepIndex();
				if (ActiveIdx != INDEX_NONE && !Task.SubSteps[ActiveIdx].TargetId.IsEmpty())
				{
					TargetIdToCheck = Task.SubSteps[ActiveIdx].TargetId;
				}
			}

			if (!TargetIdToCheck.IsEmpty())
			{
				if (AActor* TargetActor = EGA_AgentTaskInternal::FindEntityActorInWorld(World, TargetIdToCheck); IsValid(TargetActor))
				{
					if (Harness->ResolveActorIncapacitationState(TargetActor) == EEGA_CombatIncapacitationState::PermanentlyDead)
					{
						const FString TaskIdCopy = Task.TaskId;
						const FString BlockReason = FString::Printf(TEXT("TargetIncapacitated:%s"), *TargetIdToCheck);
						if (MarkTaskBlocked(TaskIdCopy, BlockReason, /*bTriggerImmediateWake=*/false))
						{
							++NewlyBlocked;
							PendingWakes.Add({
								FName(TEXT("TaskBlockedReplan")),
								FString::Printf(TEXT("Task %s blocked: %s"), *TaskIdCopy, *BlockReason),
								0.96f
							});
						}
					}
				}
			}
		}
	}

	if (IsValid(Harness) && !PendingWakes.IsEmpty())
	{
		const FName EffectiveNPCId = ResolveEffectiveNPCId();
		for (const FPendingInvariantWake& Wake : PendingWakes)
		{
			Harness->NotifyTaskCheckpointImmediate(EffectiveNPCId, Wake.TriggerCategory, Wake.TriggerDetail, Wake.Urgency01);
		}
	}

	return NewlyBlocked;
}

void UEGA_AgentComponent::ExportTasksForSaveGame(TArray<FEGA_AgentTask>& OutTasks) const
{
	OutTasks = ActiveAgentTasks;
}

void UEGA_AgentComponent::RestoreTasksFromSaveGame(const TArray<FEGA_AgentTask>& InTasks)
{
	// EGA v5.0.1 [P2-2]: Clear stale in-flight HTN action queue, replicated queue telemetry, & deliberation hold on SL rollback.
	ActionPlanQueue.Reset();
	SyncReplicatedActionQueueTelemetry();
	SetAwaitingDeliberation(false);

	ActiveAgentTasks = InTasks;
	if (ActiveAgentTasks.Num() > MaxActiveAgentTasks) ActiveAgentTasks.SetNum(MaxActiveAgentTasks);
	ActiveGoals.Reset();
	for (const FEGA_AgentTask& Task : ActiveAgentTasks)
	{
		EGA_AgentTaskInternal::MirrorTaskToLegacyGoals(ActiveGoals, Task, MaxActiveGoals);
	}
}

bool UEGA_AgentComponent::TryApplyWorldReceiptToTasks(
	const FEGA_WorldActionReceipt& Receipt,
	TArray<FString>& OutCompletedTaskIds)
{
	OutCompletedTaskIds.Reset();
	if (!Receipt.ReceiptId.IsValid()) return false;

	const FName SelfId = ResolveEffectiveNPCId();
	if (SelfId.IsNone()) return false;

	// EGA v5.0.2 [P0-6]: Strict canonical entity matching (NO substring `Player_1` matching `Player_10`!)
	// and exact / dot-delimited leaf-suffix item-tag matching (NEVER arbitrary `.Contains()`!).
	auto IsGenericPlayerAlias = [](const FString& S) -> bool
	{
		return S.Equals(TEXT("Player"), ESearchCase::IgnoreCase)
			|| S.Equals(TEXT("Player_Local"), ESearchCase::IgnoreCase)
			|| S.Equals(TEXT("Player_Default"), ESearchCase::IgnoreCase);
	};
	auto IsAnyPlayerId = [&](const FString& S) -> bool
	{
		return IsGenericPlayerAlias(S)
			|| S.StartsWith(TEXT("Player_"), ESearchCase::IgnoreCase)
			|| S.Contains(TEXT("PlayerState"), ESearchCase::IgnoreCase);
	};
	auto EntityMatchesStoredTarget = [&](FName StoredExpected, FName ActualEntity) -> bool
	{
		if (StoredExpected.IsNone()) return true;
		if (ActualEntity.IsNone()) return false;
		if (StoredExpected == ActualEntity) return true;
		const FString ExpStr = StoredExpected.ToString();
		const FString ActStr = ActualEntity.ToString();
		if (ActStr.Equals(ExpStr, ESearchCase::IgnoreCase)) return true;
		// Directional player alias: concrete `Player_X` may satisfy a legacy generic stored predicate (`Player`/`Player_Local`),
		// NEVER letting a generic alias satisfy a concrete `Player_1` or `Player_10` satisfy `Player_1`!
		if (IsAnyPlayerId(ActStr) && IsAnyPlayerId(ExpStr))
		{
			return IsGenericPlayerAlias(ExpStr);
		}
		return false;
	};
	auto ItemOrObjectMatchesExactOrDotLeaf = [](FName Expected, FName Actual) -> bool
	{
		if (Expected.IsNone()) return true;
		if (Actual.IsNone()) return false;
		if (Expected == Actual) return true;
		const FString ExpStr = Expected.ToString();
		const FString ActStr = Actual.ToString();
		if (ActStr.Equals(ExpStr, ESearchCase::IgnoreCase)) return true;
		if (ActStr.EndsWith(FString::Printf(TEXT(".%s"), *ExpStr), ESearchCase::IgnoreCase)) return true;
		if (ExpStr.EndsWith(FString::Printf(TEXT(".%s"), *ActStr), ESearchCase::IgnoreCase)) return true;
		return false;
	};

	auto DoesReceiptMatchPredicate = [&](const FEGA_CompletionPredicate& Pred) -> bool
	{
		if (Pred.Kind == EEGA_CompletionPredicateKind::None || Pred.IsSatisfied()) return false;
		switch (Pred.Kind)
		{
		case EEGA_CompletionPredicateKind::DeliverItem:
			if (Receipt.Kind != EEGA_WorldReceiptKind::DeliverItem && Receipt.Kind != EEGA_WorldReceiptKind::TradeExchange) return false;
			// Strictly enforce transfer direction: `SelfId` MUST be the deliverer (`ActorEntityId`), NEVER the passive recipient!
			if (Receipt.ActorEntityId != SelfId) return false;
			if (!Pred.TargetEntityId.IsNone() && !EntityMatchesStoredTarget(Pred.TargetEntityId, Receipt.CounterpartyEntityId))
			{
				return false;
			}
			return ItemOrObjectMatchesExactOrDotLeaf(Pred.SubjectItemOrTag, Receipt.ObjectOrItemId);

		case EEGA_CompletionPredicateKind::PayOrSettleDebt:
			if (Receipt.Kind != EEGA_WorldReceiptKind::PayOrSettleDebt) return false;
			if (Receipt.ActorEntityId != SelfId) return false;
			if (!Pred.TargetEntityId.IsNone() && !EntityMatchesStoredTarget(Pred.TargetEntityId, Receipt.CounterpartyEntityId))
			{
				return false;
			}
			return true;

		case EEGA_CompletionPredicateKind::CraftOutput:
			if (Receipt.Kind != EEGA_WorldReceiptKind::CraftOutput) return false;
			if (Receipt.ActorEntityId != SelfId) return false;
			return ItemOrObjectMatchesExactOrDotLeaf(Pred.SubjectItemOrTag, Receipt.ObjectOrItemId);

		case EEGA_CompletionPredicateKind::VisitLocation:
			if (Receipt.Kind != EEGA_WorldReceiptKind::VisitLocation) return false;
			if (Receipt.ActorEntityId != SelfId) return false;
			if (!Pred.SubjectItemOrTag.IsNone() && ItemOrObjectMatchesExactOrDotLeaf(Pred.SubjectItemOrTag, Receipt.ObjectOrItemId)) return true;
			if (!Pred.TargetEntityId.IsNone() && ItemOrObjectMatchesExactOrDotLeaf(Pred.TargetEntityId, Receipt.ObjectOrItemId)) return true;
			return Pred.SubjectItemOrTag.IsNone() && Pred.TargetEntityId.IsNone();

		default:
			return false;
		}
	};

	bool bAnyMatched = false;
	TArray<FEGA_AgentTask> NewlyCompletedSnapshot;
	for (FEGA_AgentTask& Task : ActiveAgentTasks)
	{
		if (!Task.IsOpen()) continue;
		// Anti-replay idempotency: never consume the same ReceiptId twice on the same task.
		if (Task.ConsumedReceiptIds.Contains(Receipt.ReceiptId)) continue;
		if (!DoesReceiptMatchPredicate(Task.CompletionPredicate)) continue;

		Task.ConsumedReceiptIds.Add(Receipt.ReceiptId);
		Task.CompletionPredicate.FulfilledQuantity += FMath::Max(1, Receipt.Quantity);
		bAnyMatched = true;

		if (Task.CompletionPredicate.IsSatisfied())
		{
			Task.Status = EEGA_AgentTaskStatus::Completed;
			Task.BlockedReason.Reset();
			for (FEGA_TaskSubStep& Step : Task.SubSteps)
			{
				if (Step.Status == EEGA_TaskSubStepStatus::Pending || Step.Status == EEGA_TaskSubStepStatus::Active)
				{
					Step.Status = EEGA_TaskSubStepStatus::Done;
				}
			}
			EGA_AgentTaskInternal::MirrorTaskToLegacyGoals(ActiveGoals, Task, MaxActiveGoals);
			OutCompletedTaskIds.Add(Task.TaskId);
			NewlyCompletedSnapshot.Add(Task);
		}
	}

	for (const FEGA_AgentTask& DoneTask : NewlyCompletedSnapshot)
	{
		DistillLearnedRoutineFromTask(DoneTask);
	}
	return bAnyMatched;
}

bool UEGA_AgentComponent::DistillLearnedRoutineFromTask(const FEGA_AgentTask& CompletedTask)
{
	if (CompletedTask.Status != EEGA_AgentTaskStatus::Completed) return false;
	// Only distill multi-step OR receipt-verified objective tasks.
	const bool bHasVerifiedPredicate = CompletedTask.CompletionPredicate.Kind != EEGA_CompletionPredicateKind::None
		&& CompletedTask.CompletionPredicate.IsSatisfied()
		&& !CompletedTask.ConsumedReceiptIds.IsEmpty();
	if (!bHasVerifiedPredicate && CompletedTask.SubSteps.Num() < 2) return false;
	if (CompletedTask.SubSteps.IsEmpty()) return false;

	FName RequiredStationId = NAME_None;
	FName ExplicitStepRecipeId = NAME_None;
	for (const FEGA_TaskSubStep& Step : CompletedTask.SubSteps)
	{
		if (ExplicitStepRecipeId.IsNone() && !Step.RecipeId.IsNone())
		{
			ExplicitStepRecipeId = Step.RecipeId;
		}
		if ((Step.StepKind == EEGA_ActionStepKind::UseSmartObject || Step.StepKind == EEGA_ActionStepKind::MoveTo)
			&& !Step.TargetId.IsEmpty())
		{
			RequiredStationId = FName(*Step.TargetId);
			if (Step.StepKind == EEGA_ActionStepKind::UseSmartObject) break;
		}
	}

	const FName RequiredRecipeOrItem = !CompletedTask.CompletionPredicate.SubjectItemOrTag.IsNone()
		? CompletedTask.CompletionPredicate.SubjectItemOrTag
		: (!CompletedTask.RequestedItemOrTopic.IsEmpty() ? FName(*CompletedTask.RequestedItemOrTopic) : NAME_None);

	// EGA v5.0.2 [P1-9]: Resolve concrete RecipeId & RequiredVerb from the station port so learned routines
	// never confuse an output item tag (`GameItems.Food.Bread`) with a station recipe ID (`bake_rye_bread`)!
	FName ResolvedRecipeId = ExplicitStepRecipeId;
	FName ResolvedStationVerb = FName(TEXT("use"));
	if (!RequiredStationId.IsNone() && IsValid(GetWorld()))
	{
		for (TActorIterator<AActor> It(GetWorld()); It; ++It)
		{
			const AActor* Cand = *It;
			if (!IsValid(Cand)) continue;
			const UEGA_SmartObjectAffordanceComponent* SO = Cand->FindComponentByClass<UEGA_SmartObjectAffordanceComponent>();
			if (!IsValid(SO) || SO->GetInteractablePortId() != RequiredStationId) continue;
			if (const IEGA_ParameterizedStationPort* StationPort = SO->FindParameterizedStationPort())
			{
				TArray<FEGA_StationRecipeSpec> Recipes;
				StationPort->GetStationRecipes(Recipes);
				const FString LookupStr = (!ResolvedRecipeId.IsNone() ? ResolvedRecipeId : RequiredRecipeOrItem).ToString();
				for (const FEGA_StationRecipeSpec& Spec : Recipes)
				{
					const FString OutputStr = Spec.OutputItemTag.IsValid() ? Spec.OutputItemTag.ToString() : FString();
					const bool bIdMatch = !LookupStr.IsEmpty() && Spec.RecipeId.ToString().Equals(LookupStr, ESearchCase::IgnoreCase);
					const bool bOutputMatch = !LookupStr.IsEmpty() && !OutputStr.IsEmpty()
						&& (OutputStr.Equals(LookupStr, ESearchCase::IgnoreCase)
							|| OutputStr.EndsWith(FString::Printf(TEXT(".%s"), *LookupStr), ESearchCase::IgnoreCase)
							|| LookupStr.EndsWith(FString::Printf(TEXT(".%s"), *OutputStr), ESearchCase::IgnoreCase));
					if (bIdMatch || bOutputMatch)
					{
						ResolvedRecipeId = Spec.RecipeId;
						if (!Spec.RequiredVerb.IsNone()) ResolvedStationVerb = Spec.RequiredVerb;
						break;
					}
				}
			}
			break;
		}
	}

	const FName SigKey = !CompletedTask.RoutineSignatureKey.IsNone()
		? CompletedTask.RoutineSignatureKey
		: FName(*FString::Printf(
			TEXT("Routine_%d_%s_%s"),
			static_cast<int32>(CompletedTask.CompletionPredicate.Kind),
			*RequiredRecipeOrItem.ToString(),
			*RequiredStationId.ToString()));

	FEGA_LearnedRoutine Routine;
	Routine.RoutineSignatureKey = SigKey;
	Routine.RoutineTitle = !CompletedTask.Title.IsEmpty() ? CompletedTask.Title : SigKey.ToString();
	Routine.TriggerGoalOrNeedTag = !RequiredRecipeOrItem.IsNone() ? RequiredRecipeOrItem : SigKey;
	Routine.ExpectedPredicate = CompletedTask.CompletionPredicate;
	Routine.ExpectedPredicate.FulfilledQuantity = 0;
	Routine.RequiredStationObjectId = RequiredStationId;
	Routine.RequiredRecipeOrItemId = RequiredRecipeOrItem;
	Routine.RequiredRecipeId = ResolvedRecipeId;
	Routine.RequiredStationVerb = ResolvedStationVerb;
	Routine.TemplateSubSteps = CompletedTask.SubSteps;
	for (FEGA_TaskSubStep& Step : Routine.TemplateSubSteps)
	{
		Step.Status = EEGA_TaskSubStepStatus::Pending;
		Step.FailureReason.Reset();
		Step.RetryCount = 0;
	}

	double NowSimHours = 0.0;
	if (const UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(this))
	{
		NowSimHours = Harness->GetCurrentAuthoritativeSimTimeHours();
	}
	Routine.LastSucceededSimTimeHours = NowSimHours;

	for (int32 Idx = 0; Idx < LearnedRoutines.Num(); ++Idx)
	{
		if (LearnedRoutines[Idx].RoutineSignatureKey != SigKey) continue;
		Routine.VerifiedSuccessCount = LearnedRoutines[Idx].VerifiedSuccessCount + 1;
		LearnedRoutines.RemoveAt(Idx);
		LearnedRoutines.Insert(MoveTemp(Routine), 0);
		return true;
	}

	Routine.VerifiedSuccessCount = 1;
	LearnedRoutines.Insert(MoveTemp(Routine), 0);
	if (LearnedRoutines.Num() > MaxLearnedRoutinesPerNPC)
	{
		LearnedRoutines.SetNum(MaxLearnedRoutinesPerNPC);
	}
	return true;
}

bool UEGA_AgentComponent::TryReplayLearnedRoutineZeroLLM(
	FName TriggerGoalOrNeedTag,
	FName TargetEntityOrStationId,
	FString& OutReplayedTaskId,
	FString& OutFallbackReason)
{
	OutReplayedTaskId.Reset();
	OutFallbackReason.Reset();
	if (LearnedRoutines.IsEmpty())
	{
		OutFallbackReason = TEXT("NoLearnedRoutines");
		return false;
	}

	const FEGA_LearnedRoutine* Matched = nullptr;
	for (const FEGA_LearnedRoutine& R : LearnedRoutines)
	{
		const bool bMatchesTrigger = TriggerGoalOrNeedTag.IsNone()
			|| R.TriggerGoalOrNeedTag == TriggerGoalOrNeedTag
			|| R.RoutineSignatureKey == TriggerGoalOrNeedTag
			|| R.RequiredRecipeOrItemId == TriggerGoalOrNeedTag;
		const bool bMatchesTarget = TargetEntityOrStationId.IsNone()
			|| R.RequiredStationObjectId == TargetEntityOrStationId
			|| R.ExpectedPredicate.TargetEntityId == TargetEntityOrStationId;
		if (bMatchesTrigger && bMatchesTarget)
		{
			Matched = &R;
			break;
		}
	}
	if (!Matched)
	{
		OutFallbackReason = TEXT("NoMatchingLearnedRoutine");
		return false;
	}

	// EGA v5.0.2 [P1-10]: Verify every template substep is physically replayable BEFORE creating tasks or claiming 0-LLM success!
	if (Matched->TemplateSubSteps.IsEmpty())
	{
		OutFallbackReason = TEXT("RoutineHasEmptySubSteps");
		return false;
	}
	for (const FEGA_TaskSubStep& Sub : Matched->TemplateSubSteps)
	{
		if (Sub.StepKind != EEGA_ActionStepKind::MoveTo
			&& Sub.StepKind != EEGA_ActionStepKind::UseSmartObject
			&& Sub.StepKind != EEGA_ActionStepKind::WaitObserve)
		{
			OutFallbackReason = TEXT("RoutineHasUnsupportedSubSteps");
			return false;
		}
	}

	UWorld* World = GetWorld();
	AActor* OwnerActor = GetOwner();
	UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(this);
	const FName SelfId = ResolveEffectiveNPCId();

	// EGA v5.0.2 [P1-9]: Resolve concrete RecipeId, verb, and yield-adjusted batch count from station spec.
	FName EffectiveRecipeId = !Matched->RequiredRecipeId.IsNone() ? Matched->RequiredRecipeId : Matched->RequiredRecipeOrItemId;
	FName EffectiveStationVerb = !Matched->RequiredStationVerb.IsNone() ? Matched->RequiredStationVerb : FName(TEXT("use"));
	int32 EffectiveBatchCount = FMath::Max(1, Matched->ExpectedPredicate.RequiredQuantity);

	// Live precondition gate #1: verify required SmartObject station still exists, is open, and permits caller!
	if (!Matched->RequiredStationObjectId.IsNone() && IsValid(World))
	{
		UEGA_SmartObjectAffordanceComponent* FoundStation = nullptr;
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			AActor* Candidate = *It;
			if (!IsValid(Candidate)) continue;
			UEGA_SmartObjectAffordanceComponent* SO = Candidate->FindComponentByClass<UEGA_SmartObjectAffordanceComponent>();
			if (IsValid(SO) && SO->GetInteractablePortId() == Matched->RequiredStationObjectId)
			{
				FoundStation = SO;
				break;
			}
		}
		if (!IsValid(FoundStation))
		{
			OutFallbackReason = TEXT("RoutineStationMissing");
			return false;
		}
		if (FoundStation->IsShopPermanentlyClosed())
		{
			OutFallbackReason = TEXT("RoutineStationPermanentlyClosed");
			return false;
		}
		if (IEGA_ParameterizedStationPort* StationPort = FoundStation->FindParameterizedStationPort())
		{
			// Match recipe by explicit RecipeId first, then by OutputItemTag (exact or dot-leaf suffix), computing yield-adjusted batches!
			TArray<FEGA_StationRecipeSpec> StationRecipes;
			StationPort->GetStationRecipes(StationRecipes);
			const FString CandidateKey = EffectiveRecipeId.ToString();
			const FEGA_StationRecipeSpec* MatchedSpec = nullptr;
			for (const FEGA_StationRecipeSpec& Spec : StationRecipes)
			{
				if (!CandidateKey.IsEmpty() && Spec.RecipeId.ToString().Equals(CandidateKey, ESearchCase::IgnoreCase))
				{
					MatchedSpec = &Spec;
					break;
				}
			}
			if (!MatchedSpec && !CandidateKey.IsEmpty())
			{
				for (const FEGA_StationRecipeSpec& Spec : StationRecipes)
				{
					const FString OutTagStr = Spec.OutputItemTag.IsValid() ? Spec.OutputItemTag.ToString() : FString();
					if (!OutTagStr.IsEmpty()
						&& (OutTagStr.Equals(CandidateKey, ESearchCase::IgnoreCase)
							|| OutTagStr.EndsWith(FString::Printf(TEXT(".%s"), *CandidateKey), ESearchCase::IgnoreCase)
							|| CandidateKey.EndsWith(FString::Printf(TEXT(".%s"), *OutTagStr), ESearchCase::IgnoreCase)))
					{
						MatchedSpec = &Spec;
						break;
					}
				}
			}
			if (MatchedSpec)
			{
				EffectiveRecipeId = MatchedSpec->RecipeId;
				if (!MatchedSpec->RequiredVerb.IsNone()) EffectiveStationVerb = MatchedSpec->RequiredVerb;
				const int32 DesiredUnits = FMath::Max(1, Matched->ExpectedPredicate.RequiredQuantity);
				EffectiveBatchCount = FMath::Max(1, FMath::DivideAndRoundUp(DesiredUnits, FMath::Max(1, MatchedSpec->OutputQuantity)));
			}

			if (!EffectiveRecipeId.IsNone())
			{
				FString ErrCode;
				FString BlockedReason;
				if (!StationPort->CanActorExecuteStationRecipe(OwnerActor, SelfId, EffectiveRecipeId, ErrCode, BlockedReason))
				{
					bool bRoutineIncludesMoveTo = false;
					for (const FEGA_TaskSubStep& Sub : Matched->TemplateSubSteps)
					{
						if (Sub.StepKind == EEGA_ActionStepKind::MoveTo)
						{
							bRoutineIncludesMoveTo = true;
							break;
						}
					}

					// Allow distant 0-LLM replay when the routine starts with MoveTo and station ownership/standing-auth holds!
					const bool bOnlyTooFar = bRoutineIncludesMoveTo && ErrCode.Equals(TEXT("TooFarFromStation"), ESearchCase::IgnoreCase);
					if (!bOnlyTooFar)
					{
						OutFallbackReason = !ErrCode.IsEmpty() ? ErrCode : (!BlockedReason.IsEmpty() ? BlockedReason : TEXT("RoutineStationDenied"));
						return false;
					}

					if (FoundStation->OwnershipNorm != EEGA_OwnershipNorm::PublicFree)
					{
						const FName EffectiveOwner = !StationPort->GetStationOwnerEntityId().IsNone()
							? StationPort->GetStationOwnerEntityId()
							: FoundStation->OwnerEntityId;
						const bool bIsOwner = !EffectiveOwner.IsNone() && EffectiveOwner == SelfId;
						const bool bHasProf = !FoundStation->RequiredKnowledgeTags.IsEmpty()
							&& FoundStation->DoesActorHaveRequiredProfession(OwnerActor);
						const double NowSimHours = IsValid(Harness) ? Harness->GetCurrentAuthoritativeSimTimeHours() : 0.0;
						const bool bHasStandingAuth = IsValid(Harness)
							&& Harness->HasActiveStandingAuthorization(SelfId, EffectiveOwner, FoundStation->GetInteractablePortId(), EffectiveStationVerb, NowSimHours);
						if (!bIsOwner && !bHasProf && !bHasStandingAuth)
						{
							OutFallbackReason = TEXT("UnauthorizedStationOwnerRequired");
							return false;
						}
					}
				}
			}
		}
	}

	// Live precondition gate #2: verify target entity (if any) is not permanently deceased.
	if (!Matched->ExpectedPredicate.TargetEntityId.IsNone() && IsValid(World) && IsValid(Harness))
	{
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			AActor* Candidate = *It;
			if (!IsValid(Candidate)) continue;
			const UEGA_AgentComponent* Peer = Candidate->FindComponentByClass<UEGA_AgentComponent>();
			if (IsValid(Peer) && Peer->ResolveEffectiveNPCId() == Matched->ExpectedPredicate.TargetEntityId)
			{
				if (Harness->ResolveActorIncapacitationState(Candidate) == EEGA_CombatIncapacitationState::PermanentlyDead)
				{
					OutFallbackReason = TEXT("RoutineTargetPermanentlyDead");
					return false;
				}
				break;
			}
		}
	}

	// Build physical ActionPlan FIRST and require at least one concrete executable step before mutating tasks or returning true!
	const FString CandidateTaskId = FString::Printf(TEXT("routine_%s_%s"), *Matched->RoutineSignatureKey.ToString(), *FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(6));
	FEGA_QueuedActionPlan Plan;
	Plan.PlanId = FGuid::NewGuid();
	Plan.Priority = EEGA_ActionPlanPriority::Normal_TomorrowGoal;
	Plan.ActionName = FString::Printf(TEXT("LearnedRoutine_%s"), *Matched->RoutineSignatureKey.ToString());
	Plan.LinkedTaskId = CandidateTaskId;
	Plan.LinkedSubStepId = !Matched->TemplateSubSteps.IsEmpty() ? Matched->TemplateSubSteps[0].StepId : FString();
	Plan.ItemOrTargetId = !Matched->RequiredStationObjectId.IsNone()
		? Matched->RequiredStationObjectId
		: Matched->ExpectedPredicate.TargetEntityId;
	Plan.Quantity = EffectiveBatchCount;
	for (const FEGA_TaskSubStep& Sub : Matched->TemplateSubSteps)
	{
		const FName StepTargetId = !Sub.TargetId.IsEmpty() ? FName(*Sub.TargetId) : Plan.ItemOrTargetId;
		if (Sub.StepKind == EEGA_ActionStepKind::MoveTo)
		{
			if (!StepTargetId.IsNone())
			{
				FEGA_ActionStep ResolveStep;
				ResolveStep.StepType = EEGA_ActionStepType::ResolveTarget;
				ResolveStep.TargetSelector = EEGA_ActionTargetSelector::NamedActorOrLocation;
				ResolveStep.TargetActorId = StepTargetId;
				ResolveStep.SearchRadiusCm = 16000.0f;
				Plan.Steps.Add(MoveTemp(ResolveStep));
			}
			FEGA_ActionStep MoveStep;
			MoveStep.StepType = EEGA_ActionStepType::MoveTo;
			MoveStep.TargetActorId = StepTargetId;
			MoveStep.AcceptableRadiusCm = 140.0f;
			Plan.Steps.Add(MoveTemp(MoveStep));
		}
		else if (Sub.StepKind == EEGA_ActionStepKind::UseSmartObject)
		{
			if (!StepTargetId.IsNone())
			{
				FEGA_ActionStep ResolveStep;
				ResolveStep.StepType = EEGA_ActionStepType::ResolveTarget;
				ResolveStep.TargetSelector = EEGA_ActionTargetSelector::NamedActorOrLocation;
				ResolveStep.TargetActorId = StepTargetId;
				ResolveStep.SearchRadiusCm = 16000.0f;
				Plan.Steps.Add(MoveTemp(ResolveStep));
			}
			FEGA_ActionStep UseStep;
			UseStep.StepType = EEGA_ActionStepType::ClaimAndUseSmartObject;
			UseStep.TargetActorId = StepTargetId;
			UseStep.RequestedSmartObjectAction = EffectiveStationVerb;
			UseStep.RecipeOrItemArg = !Sub.RecipeId.IsNone() ? Sub.RecipeId : EffectiveRecipeId;
			UseStep.MaxInteractDistanceCm = 350.0f;
			Plan.Steps.Add(MoveTemp(UseStep));
		}
		else if (Sub.StepKind == EEGA_ActionStepKind::WaitObserve)
		{
			FEGA_ActionStep WaitStep;
			WaitStep.StepType = EEGA_ActionStepType::WaitOrHold;
			WaitStep.DurationSeconds = 2.0f;
			Plan.Steps.Add(MoveTemp(WaitStep));
		}
	}
	if (Plan.Steps.IsEmpty())
	{
		OutFallbackReason = TEXT("RoutineBuiltNoExecutableSteps");
		return false;
	}

	// Zero-LLM replay: materialize fresh task + enqueue verified HTN ActionPlan!
	FEGA_AgentTask ReplayedTask;
	ReplayedTask.TaskId = CandidateTaskId;
	ReplayedTask.Title = Matched->RoutineTitle;
	ReplayedTask.Origin = EEGA_AgentTaskOrigin::SelfMotivated;
	ReplayedTask.PrincipalEntityId = SelfId.ToString();
	ReplayedTask.Priority01 = 0.72f;
	ReplayedTask.CreatedSimTimeHours = IsValid(Harness) ? Harness->GetCurrentAuthoritativeSimTimeHours() : 0.0;
	ReplayedTask.Status = EEGA_AgentTaskStatus::InProgress;
	ReplayedTask.CurrentObjective = Matched->RoutineTitle;
	ReplayedTask.SubSteps = Matched->TemplateSubSteps;
	ReplayedTask.CompletionPredicate = Matched->ExpectedPredicate;
	ReplayedTask.CompletionPredicate.FulfilledQuantity = 0;
	ReplayedTask.RoutineSignatureKey = Matched->RoutineSignatureKey;
	ReplayedTask.RequestedItemOrTopic = Matched->RequiredRecipeOrItemId.ToString();
	ReplayedTask.RequestedQuantity = FMath::Max(1, Matched->ExpectedPredicate.RequiredQuantity);

	if (!CreateOrUpdateAgentTask(ReplayedTask))
	{
		OutFallbackReason = TEXT("RoutineTaskCreateFailed");
		return false;
	}

	EnqueueActionPlan(Plan);
	OutReplayedTaskId = ReplayedTask.TaskId;
	return true;
}

void UEGA_AgentComponent::ExportLearnedRoutinesForSaveGame(TArray<FEGA_LearnedRoutine>& OutRoutines) const
{
	OutRoutines = LearnedRoutines;
	if (OutRoutines.Num() > MaxLearnedRoutinesPerNPC) OutRoutines.SetNum(MaxLearnedRoutinesPerNPC);
}

void UEGA_AgentComponent::RestoreLearnedRoutinesFromSaveGame(const TArray<FEGA_LearnedRoutine>& InRoutines)
{
	LearnedRoutines = InRoutines;
	if (LearnedRoutines.Num() > MaxLearnedRoutinesPerNPC) LearnedRoutines.SetNum(MaxLearnedRoutinesPerNPC);
}

void UEGA_AgentComponent::SetAwaitingDeliberation(bool bNewAwaiting, const FString& Reason)
{
	if (!bNewAwaiting)
	{
		bIsAwaitingDeliberation = false;
		AwaitingDeliberationStartWorldSeconds = -1.0;
		AwaitingDeliberationReason.Reset();
		return;
	}

	bIsAwaitingDeliberation = true;
	AwaitingDeliberationStartWorldSeconds = ResolveCurrentWorldTimeSeconds();
	AwaitingDeliberationReason = Reason;
}

bool UEGA_AgentComponent::IsAwaitingDeliberation() const
{
	if (!bIsAwaitingDeliberation) return false;
	const double NowSeconds = ResolveCurrentWorldTimeSeconds();
	if (AwaitingDeliberationStartWorldSeconds >= 0.0
		&& (NowSeconds - AwaitingDeliberationStartWorldSeconds) >= static_cast<double>(MaxAwaitingDeliberationSeconds))
	{
		bIsAwaitingDeliberation = false;
		AwaitingDeliberationStartWorldSeconds = -1.0;
		return false;
	}
	return true;
}

void UEGA_AgentComponent::RequestYieldDialogueForTask(bool bNewYield)
{
	bShouldYieldDialogueForTask = bNewYield;
}

bool UEGA_AgentComponent::IsInPeerDialogueSession() const
{
	if (const UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(this); IsValid(Harness))
	{
		return Harness->IsNPCInPeerDialogue(ResolveEffectiveNPCId());
	}
	return false;
}

bool UEGA_AgentComponent::FindAgentTaskByExternalQuestId(
	const FGuid& ExternalQuestId,
	FEGA_AgentTask& OutTask,
	bool bIncludeTerminal) const
{
	if (!ExternalQuestId.IsValid()) return false;
	for (const FEGA_AgentTask& Task : ActiveAgentTasks)
	{
		if (Task.LinkedExternalQuestId != ExternalQuestId) continue;
		if (!bIncludeTerminal && !Task.IsOpen()) continue;
		OutTask = Task;
		return true;
	}
	return false;
}

bool UEGA_AgentComponent::RemoveOrResolveTaskByExternalQuestId(
	const FGuid& ExternalQuestId,
	EEGA_AgentTaskStatus TerminalStatus,
	const FString& ResolutionNote)
{
	if (!ExternalQuestId.IsValid()) return false;
	TArray<FString> MatchedIds;
	for (const FEGA_AgentTask& Task : ActiveAgentTasks)
	{
		if (Task.LinkedExternalQuestId == ExternalQuestId && Task.IsOpen())
		{
			MatchedIds.Add(Task.TaskId);
		}
	}
	bool bResolvedAny = false;
	for (const FString& TaskId : MatchedIds)
	{
		if (CompleteOrAbandonAgentTask(TaskId, TerminalStatus, ResolutionNote)) bResolvedAny = true;
	}
	return bResolvedAny;
}

void UEGA_AgentComponent::SetActiveDialogueModeFlagsAuthoritative(bool bNewBlockingMode, bool bNewPaused)
{
	if (!HasAgentAuthority()) return;
	bActiveDialogueBlockingMode = bNewBlockingMode;
	bActiveDialoguePaused = bNewPaused;
}
