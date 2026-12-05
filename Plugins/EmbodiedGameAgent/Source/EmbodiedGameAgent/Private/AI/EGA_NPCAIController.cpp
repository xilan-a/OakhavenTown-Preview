// Copyright Cooker Project. All Rights Reserved.

#include "AI/EGA_NPCAIController.h"

#include "GameFramework/PlayerState.h"

#include "Components/EGA_AgentComponent.h"
#include "Components/EGA_SensoryTranscriberComponent.h"
#include "Components/StateTreeAIComponent.h"
#include "Data/EGA_CharacterCardDataAsset.h"
#include "EmbodiedGameAgent.h"
#include "GameFramework/Pawn.h"
#include "GameplayTagAssetInterface.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AISenseConfig_Hearing.h"
#include "Perception/AISenseConfig_Sight.h"
#include "Perception/AISense_Hearing.h"
#include "Perception/AISense_Sight.h"
#include "Ports/EGA_CorePorts.h"
#include "StateTree.h"
#include "Subsystems/EGA_MemorySubsystem.h"
#include "Types/EGA_Tags.h"

namespace EGA_AIControllerInternal
{
	static void CollectTagNamesFromActor(const AActor* Actor, FGameplayTagContainer& OutTags)
	{
		if (!IsValid(Actor)) return;

		if (const IGameplayTagAssetInterface* TagAsset = Cast<IGameplayTagAssetInterface>(Actor))
		{
			TagAsset->GetOwnedGameplayTags(OutTags);
		}

		for (UActorComponent* Comp : Actor->GetComponents())
		{
			if (const IGameplayTagAssetInterface* CompTagAsset = Cast<IGameplayTagAssetInterface>(Comp))
			{
				FGameplayTagContainer CompTags;
				CompTagAsset->GetOwnedGameplayTags(CompTags);
				OutTags.AppendTags(CompTags);
			}
		}
	}

	static bool HasNativeTagOrActorTag(const AActor* Actor, const FGameplayTagContainer& OwnedTags, const FGameplayTag& NativeTag)
	{
		if (!NativeTag.IsValid()) return false;
		if (OwnedTags.HasTag(NativeTag)) return true;
		if (!IsValid(Actor)) return false;

		const FName TagFName = NativeTag.GetTagName();
		if (Actor->Tags.Contains(TagFName)) return true;

		const FString TagString = NativeTag.ToString();
		FString LeafName;
		if (TagString.Split(TEXT("."), nullptr, &LeafName, ESearchCase::IgnoreCase, ESearchDir::FromEnd))
		{
			if (Actor->Tags.Contains(FName(*LeafName))) return true;
		}
		return false;
	}

	static FName ResolveVictimIdFromCorpseActor(const AActor* CorpseActor)
	{
		if (!IsValid(CorpseActor)) return NAME_None;

		for (const FName& TagName : CorpseActor->Tags)
		{
			const FString TagStr = TagName.ToString();
			if (TagStr.StartsWith(TEXT("Victim:"), ESearchCase::IgnoreCase))
			{
				return FName(*TagStr.Mid(7));
			}
			if (TagStr.StartsWith(TEXT("VictimId:"), ESearchCase::IgnoreCase))
			{
				return FName(*TagStr.Mid(9));
			}
		}

		if (const UEGA_AgentComponent* CorpseAgent = CorpseActor->FindComponentByClass<UEGA_AgentComponent>())
		{
			const FName CorpseNPCId = CorpseAgent->ResolveEffectiveNPCId();
			if (!CorpseNPCId.IsNone()) return CorpseNPCId;
		}

		return CorpseActor->GetFName();
	}

	static IEGA_SensoryEventSourcePort* FindSensoryEventSourcePort(AActor* PerceivedActor)
	{
		if (!IsValid(PerceivedActor)) return nullptr;
		if (IEGA_SensoryEventSourcePort* DirectPort = Cast<IEGA_SensoryEventSourcePort>(PerceivedActor)) return DirectPort;

		UActorComponent* Comp = PerceivedActor->FindComponentByInterface(UEGA_SensoryEventSourcePort::StaticClass());
		return Comp ? Cast<IEGA_SensoryEventSourcePort>(Comp) : nullptr;
	}

	static FName ResolveCanonicalSubjectKeyForActor(AActor* Actor, FName ExplicitCueSubjectId)
	{
		if (!ExplicitCueSubjectId.IsNone()) return ExplicitCueSubjectId;
		if (!IsValid(Actor)) return NAME_None;

		if (const UEGA_AgentComponent* ActorAgent = Actor->FindComponentByClass<UEGA_AgentComponent>())
		{
			const FName EffectiveNPCId = ActorAgent->ResolveEffectiveNPCId();
			if (!EffectiveNPCId.IsNone()) return EffectiveNPCId;
		}
		if (const APawn* ActorPawn = Cast<APawn>(Actor))
		{
			if (const APlayerState* PS = ActorPawn->GetPlayerState())
			{
				const int32 PlayerId = PS->GetPlayerId();
				if (PlayerId != 0) return FName(*FString::Printf(TEXT("Player_%d"), PlayerId));
			}
			if (ActorPawn->IsPlayerControlled()) return FName(TEXT("Player_Local"));
		}
		return Actor->GetFName();
	}

	static void ComputeFearDisgustDeltaForVerb(
		const FGameplayTag& VerbTag,
		float SeverityScale01,
		float& OutFearDelta,
		float& OutDisgustDelta)
	{
		OutFearDelta = 0.0f;
		OutDisgustDelta = 0.0f;
		const float EffectiveScale = (SeverityScale01 > 0.0f) ? FMath::Clamp(SeverityScale01, 0.25f, 1.5f) : 1.0f;

		if (VerbTag == EGA_Tags::Verb_LethalAttack)
		{
			OutFearDelta = 85.0f * EffectiveScale;
			OutDisgustDelta = 50.0f * EffectiveScale;
		}
		else if (VerbTag == EGA_Tags::Verb_NonLethalAttack)
		{
			OutFearDelta = 65.0f * EffectiveScale;
			OutDisgustDelta = 30.0f * EffectiveScale;
		}
		else if (VerbTag == EGA_Tags::Verb_DrawWeapon)
		{
			OutFearDelta = 45.0f * EffectiveScale;
		}
		else if (VerbTag == EGA_Tags::Verb_Steal || VerbTag == EGA_Tags::Verb_Lockpick)
		{
			OutFearDelta = 25.0f * EffectiveScale;
			OutDisgustDelta = 35.0f * EffectiveScale;
		}
	}
}

AEGA_NPCAIController::AEGA_NPCAIController(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bStartAILogicOnPossess = false;
	bAttachToPawn = true;
	FallbackStateTreeAsset = TSoftObjectPtr<UStateTree>(FSoftObjectPath(TEXT("/EmbodiedGameAgent/AI/ST_EGA_NPCMaster.ST_EGA_NPCMaster")));

	StateTreeAIComponent = CreateDefaultSubobject<UStateTreeAIComponent>(TEXT("StateTreeAIComponent"));
	if (StateTreeAIComponent)
	{
		StateTreeAIComponent->SetStartLogicAutomatically(false);
		BrainComponent = StateTreeAIComponent;
	}

	AIPerceptionComponent = CreateDefaultSubobject<UAIPerceptionComponent>(TEXT("AIPerceptionComponent"));
	SightSenseConfig = CreateDefaultSubobject<UAISenseConfig_Sight>(TEXT("SightSenseConfig"));
	HearingSenseConfig = CreateDefaultSubobject<UAISenseConfig_Hearing>(TEXT("HearingSenseConfig"));

	ConfigurePerceptionDefaults();
}

void AEGA_NPCAIController::ConfigurePerceptionDefaults()
{
	if (!AIPerceptionComponent) return;

	if (SightSenseConfig)
	{
		SightSenseConfig->SightRadius = SightRadiusCm;
		SightSenseConfig->LoseSightRadius = FMath::Max(LoseSightRadiusCm, SightRadiusCm + 100.0f);
		SightSenseConfig->PeripheralVisionAngleDegrees = SightPeripheralHalfAngleDeg;
		SightSenseConfig->DetectionByAffiliation.bDetectEnemies = true;
		SightSenseConfig->DetectionByAffiliation.bDetectNeutrals = true;
		SightSenseConfig->DetectionByAffiliation.bDetectFriendlies = true;
		AIPerceptionComponent->ConfigureSense(*SightSenseConfig);
	}

	if (HearingSenseConfig)
	{
		HearingSenseConfig->HearingRange = HearingRangeCm;
		HearingSenseConfig->DetectionByAffiliation.bDetectEnemies = true;
		HearingSenseConfig->DetectionByAffiliation.bDetectNeutrals = true;
		HearingSenseConfig->DetectionByAffiliation.bDetectFriendlies = true;
		AIPerceptionComponent->ConfigureSense(*HearingSenseConfig);
	}

	AIPerceptionComponent->SetDominantSense(UAISense_Sight::StaticClass());
	SetPerceptionComponent(*AIPerceptionComponent);
}

void AEGA_NPCAIController::BeginPlay()
{
	Super::BeginPlay();

	// Re-apply perception radii/FOV in BeginPlay so Blueprint/instance overrides take effect!
	ConfigurePerceptionDefaults();

	if (HasAuthority() && IsValid(AIPerceptionComponent))
	{
		AIPerceptionComponent->OnTargetPerceptionUpdated.AddUniqueDynamic(
			this,
			&AEGA_NPCAIController::HandleTargetPerceptionUpdated);
	}
}

void AEGA_NPCAIController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);

	if (!HasAuthority() || !IsValid(InPawn) || !IsValid(StateTreeAIComponent)) return;

	if (EnsureStateTreeAssetAssigned(InPawn))
	{
		StateTreeAIComponent->StartLogic();
	}
}

void AEGA_NPCAIController::OnUnPossess()
{
	if (HasAuthority() && IsValid(StateTreeAIComponent) && StateTreeAIComponent->IsRunning())
	{
		StateTreeAIComponent->StopLogic(TEXT("UnPossess"));
	}

	Super::OnUnPossess();
}

bool AEGA_NPCAIController::EnsureStateTreeAssetAssigned(APawn* TargetPawn)
{
	if (!IsValid(StateTreeAIComponent) || !IsValid(TargetPawn)) return false;

	TSoftObjectPtr<UStateTree> DesiredTree = FallbackStateTreeAsset;
	if (const UEGA_AgentComponent* AgentComp = TargetPawn->FindComponentByClass<UEGA_AgentComponent>())
	{
		const TSoftObjectPtr<UStateTree> AgentTree = AgentComp->ResolveDefaultStateTreeAsset();
		if (!AgentTree.IsNull()) DesiredTree = AgentTree;
	}

	if (UStateTree* LoadedTree = DesiredTree.LoadSynchronous())
	{
		StateTreeAIComponent->SetStateTree(LoadedTree);
		return true;
	}

	return StateTreeAIComponent->IsRunning();
}

bool AEGA_NPCAIController::IsStateTreeRunning() const
{
	return IsValid(StateTreeAIComponent) && StateTreeAIComponent->IsRunning() && !StateTreeAIComponent->IsPaused();
}

void AEGA_NPCAIController::StopStateTreeForLOD3(const FString& Reason)
{
	if (!HasAuthority() || !IsValid(StateTreeAIComponent)) return;

	if (StateTreeAIComponent->IsRunning())
	{
		StateTreeAIComponent->StopLogic(Reason);
	}
}

bool AEGA_NPCAIController::StartOrResumeStateTree()
{
	if (!HasAuthority() || !IsValid(StateTreeAIComponent)) return false;

	APawn* ControlledPawn = GetPawn();
	if (!IsValid(ControlledPawn)) return false;

	if (StateTreeAIComponent->IsPaused())
	{
		StateTreeAIComponent->ResumeLogic(TEXT("LODResume"));
		return IsStateTreeRunning();
	}

	if (StateTreeAIComponent->IsRunning()) return true;

	if (EnsureStateTreeAssetAssigned(ControlledPawn))
	{
		StateTreeAIComponent->StartLogic();
	}
	return IsStateTreeRunning();
}

void AEGA_NPCAIController::SetStateTreeTickInterval(float IntervalSeconds)
{
	if (!HasAuthority() || !IsValid(StateTreeAIComponent)) return;
	StateTreeAIComponent->SetComponentTickInterval(FMath::Max(0.0f, IntervalSeconds));
}

void AEGA_NPCAIController::HandleTargetPerceptionUpdated(AActor* Actor, FAIStimulus Stimulus)
{
	ProcessPerceivedActorStimulus(Actor, Stimulus.WasSuccessfullySensed(), Stimulus.Tag, Stimulus.StimulusLocation);
}

bool AEGA_NPCAIController::ProcessPerceivedActorStimulus(
	AActor* PerceivedActor,
	bool bSuccessfullySensed,
	FName StimulusTagName,
	FVector /*StimulusLocation*/)
{
	if (!HasAuthority() || !IsValid(PerceivedActor)) return false;

	APawn* ControlledPawn = GetPawn();
	if (!IsValid(ControlledPawn) || PerceivedActor == ControlledPawn) return false;

	UEGA_AgentComponent* AgentComp = ControlledPawn->FindComponentByClass<UEGA_AgentComponent>();
	UEGA_SensoryTranscriberComponent* SensoryComp = ControlledPawn->FindComponentByClass<UEGA_SensoryTranscriberComponent>();

	if (!bSuccessfullySensed)
	{
		if (IsValid(AgentComp) && AgentComp->GetThreatActor() == PerceivedActor)
		{
			AgentComp->SetLastPerceivedThreatActor(PerceivedActor, /*bVisible=*/false, AgentComp->GetLastPerceivedThreatSubjectKey());
			AgentComp->ClearPanickedStateIfCalm();
		}
		return false;
	}

	// 1. Inspect structured port (`IEGA_SensoryEventSourcePort`) first, then gameplay tags / actor tags.
	FEGA_PerceivedSensoryCue Cue;
	bool bResolvedCue = false;
	if (IEGA_SensoryEventSourcePort* SensoryPort = EGA_AIControllerInternal::FindSensoryEventSourcePort(PerceivedActor))
	{
		bResolvedCue = SensoryPort->DescribePerceivedSensoryCue(ControlledPawn, Cue) && Cue.CueTag.IsValid();
	}

	if (!bResolvedCue)
	{
		FGameplayTagContainer OwnedTags;
		EGA_AIControllerInternal::CollectTagNamesFromActor(PerceivedActor, OwnedTags);

		if (EGA_AIControllerInternal::HasNativeTagOrActorTag(PerceivedActor, OwnedTags, EGA_Tags::State_CorpseViolent))
		{
			Cue.CueTag = EGA_Tags::State_CorpseViolent;
			Cue.bIsCorpseOrCrimeScene = true;
			Cue.VictimId = EGA_AIControllerInternal::ResolveVictimIdFromCorpseActor(PerceivedActor);
			Cue.BaseSeverity01 = 0.90f;
			bResolvedCue = true;
		}
		else
		{
			const FGameplayTag HostileOrCrimeVerbs[] = {
				EGA_Tags::Verb_LethalAttack,
				EGA_Tags::Verb_NonLethalAttack,
				EGA_Tags::Verb_Steal,
				EGA_Tags::Verb_DrawWeapon,
				EGA_Tags::Verb_Lockpick
			};

			for (const FGameplayTag& CandidateVerb : HostileOrCrimeVerbs)
			{
				const bool bMatchedStimulusTag = !StimulusTagName.IsNone() && StimulusTagName == CandidateVerb.GetTagName();
				if (bMatchedStimulusTag || EGA_AIControllerInternal::HasNativeTagOrActorTag(PerceivedActor, OwnedTags, CandidateVerb))
				{
					Cue.CueTag = CandidateVerb;
					Cue.bIsCorpseOrCrimeScene = false;
					Cue.BaseSeverity01 = 1.0f;
					bResolvedCue = true;
					break;
				}
			}
		}
	}

	if (!bResolvedCue || !Cue.CueTag.IsValid())
	{
		// Even without an active crime verb, seeing a subject already feared (>= 85, e.g. witnessed Red Cloak killer)
		// triggers System 0 visual threat recognition; shedding the disguise clears stale threat (anti-omniscience safe).
		if (IsValid(AgentComp))
		{
			if (UEGA_MemorySubsystem* MemSub = UEGA_MemorySubsystem::Get(this); IsValid(MemSub) && MemSub->IsMemorySystemEnabled())
			{
				const FName ObserverNPCId = AgentComp->ResolveEffectiveNPCId();
				const FEGA_PerceivedSubjectIdentity SeenIdentity =
					UEGA_SensoryTranscriberComponent::ResolvePerceivedSubjectIdentityFromActor(
						PerceivedActor,
						PerceivedActor->GetFName());
				if (!ObserverNPCId.IsNone() && !SeenIdentity.PerceivedSubjectKey.IsNone())
				{
					FEGA_NPCSubjectRelationRow SeenRel;
					if (MemSub->GetSubjectRelation(ObserverNPCId, SeenIdentity.PerceivedSubjectKey, SeenRel)
						&& SeenRel.FearScore >= 85.0f)
					{
						AgentComp->SetLastPerceivedThreatActor(PerceivedActor, /*bVisible=*/true, SeenIdentity.PerceivedSubjectKey);
						return true;
					}
					if (AgentComp->GetThreatActor() == PerceivedActor)
					{
						AgentComp->ClearPerceivedThreatActor();
					}
				}
			}
		}
		return false;
	}

	FGameplayTag LocationTag;
	if (!Cue.LocationId.IsNone())
	{
		const FString CueLocStr = Cue.LocationId.ToString();
		const FName FullLocTagName = CueLocStr.StartsWith(TEXT("EGA.Location."), ESearchCase::IgnoreCase)
			? FName(*CueLocStr)
			: FName(*FString::Printf(TEXT("EGA.Location.%s"), *CueLocStr));
		LocationTag = FGameplayTag::RequestGameplayTag(FullLocTagName, false);
	}
	if (!LocationTag.IsValid() && IsValid(AgentComp))
	{
		LocationTag = AgentComp->CurrentLocationTag;
	}
	int32 CurrentDay = 1;
	UEGA_MemorySubsystem* MemorySub = UEGA_MemorySubsystem::Get(this);
	if (IsValid(MemorySub) && MemorySub->IsMemorySystemEnabled())
	{
		CurrentDay = FMath::Max(1, MemorySub->GetCurrentDayIndex());
	}

	// 2. Aftermath / Corpse Scene Discovery (`CorpseOrSceneDiscovered`)
	if (Cue.bIsCorpseOrCrimeScene || Cue.CueTag == EGA_Tags::State_CorpseViolent)
	{
		const FName EffectiveVictimId = !Cue.VictimId.IsNone()
			? Cue.VictimId
			: EGA_AIControllerInternal::ResolveVictimIdFromCorpseActor(PerceivedActor);

		if (IsValid(SensoryComp))
		{
			SensoryComp->TranscribeDiscoveredCorpseOrScene(
				EffectiveVictimId,
				Cue.CueTag,
				LocationTag,
				CurrentDay);
		}

		if (IsValid(AgentComp))
		{
			const bool bIsTownGuard = AgentComp->AuthorizedKnowledgeTags.HasTag(EGA_Tags::Knowledge_TownGuard)
				|| (IsValid(AgentComp->CharacterCard) && AgentComp->CharacterCard->KnowledgePermissionTags.HasTag(EGA_Tags::Knowledge_TownGuard));
			if (!bIsTownGuard && !AgentComp->ActiveStateTags.HasTag(EGA_Tags::State_Panicked))
			{
				AgentComp->ActiveStateTags.AddTag(EGA_Tags::State_Panicked);
			}
			if (Cue.CueTag == EGA_Tags::State_CorpseViolent)
			{
				AgentComp->AuthorizedKnowledgeTags.AddTag(EGA_Tags::Knowledge_MurderClue);
			}
			AgentComp->RefreshCachedAttitudeSnapshot(NAME_None, /*bForceRefresh=*/true);
		}
		return true;
	}

	// 3. Witnessed Hostile / Crime Action (`FirstHandWitnessed`) + Anti-Omniscience Identity Resolution
	const FName TrueInstigatorId = EGA_AIControllerInternal::ResolveCanonicalSubjectKeyForActor(PerceivedActor, Cue.SubjectId);
	const FEGA_PerceivedSubjectIdentity PerceivedSubject =
		UEGA_SensoryTranscriberComponent::ResolvePerceivedSubjectIdentityFromActor(
			PerceivedActor,
			TrueInstigatorId);

	FGameplayTagContainer InstigatorStateTags;
	EGA_AIControllerInternal::CollectTagNamesFromActor(PerceivedActor, InstigatorStateTags);
	if (PerceivedSubject.bIsIdentityConcealed) InstigatorStateTags.AddTag(EGA_Tags::State_Disguised);

	const FGameplayTag DerivedTargetStateTag = (Cue.CueTag == EGA_Tags::Verb_LethalAttack)
		? EGA_Tags::State_CorpseViolent.GetTag()
		: FGameplayTag();

	const bool bIsEmptyTargetNonLethalNoise = (Cue.CueTag == EGA_Tags::Verb_NonLethalAttack && Cue.VictimId.IsNone());
	if (IsValid(SensoryComp) && !bIsEmptyTargetNonLethalNoise)
	{
		// Anti-omniscience guard (P1 #6): NEVER fall back to PerceivedActor->GetFName() when VictimId is None!
		const FName TargetId = Cue.VictimId;
		SensoryComp->TranscribeWitnessedEvent(
			TrueInstigatorId,
			PerceivedSubject.ObservableAppearanceTags,
			InstigatorStateTags,
			Cue.CueTag,
			TargetId,
			DerivedTargetStateTag,
			LocationTag,
			CurrentDay);
	}

	const bool bIsTownGuard = IsValid(AgentComp)
		&& (AgentComp->AuthorizedKnowledgeTags.HasTag(EGA_Tags::Knowledge_TownGuard)
			|| (IsValid(AgentComp->CharacterCard)
				&& AgentComp->CharacterCard->KnowledgePermissionTags.HasTag(EGA_Tags::Knowledge_TownGuard)));
	const bool bIsInActiveCombat = IsValid(AgentComp)
		&& (AgentComp->GetCombatEscalationLevel() == EEGA_CombatEscalationLevel::L2_UnarmedBrawl
			|| AgentComp->GetCombatEscalationLevel() == EEGA_CombatEscalationLevel::L3_LethalArmed
			|| AgentComp->ActiveStateTags.HasTag(EGA_Tags::State_InCombat));

	if (IsValid(AgentComp))
	{
		if (Cue.CueTag == EGA_Tags::Verb_LethalAttack)
		{
			if (!bIsTownGuard && !bIsInActiveCombat)
			{
				AgentComp->ActiveStateTags.AddTag(EGA_Tags::State_Panicked);
			}
			AgentComp->AuthorizedKnowledgeTags.AddTag(EGA_Tags::Knowledge_MurderClue);
		}
		AgentComp->SetLastPerceivedThreatActor(PerceivedActor, /*bVisible=*/true, PerceivedSubject.PerceivedSubjectKey);
	}

	// System 0 live emotional appraisal spike so StateTree Evaluator sees elevated Fear/Disgust immediately
	if (IsValid(MemorySub) && MemorySub->IsMemorySystemEnabled() && IsValid(AgentComp))
	{
		const FName ObserverNPCId = AgentComp->ResolveEffectiveNPCId();
		const FName PerceivedKey = PerceivedSubject.PerceivedSubjectKey;
		if (!ObserverNPCId.IsNone() && !PerceivedKey.IsNone())
		{
			float FearDelta = 0.0f;
			float DisgustDelta = 0.0f;
			EGA_AIControllerInternal::ComputeFearDisgustDeltaForVerb(Cue.CueTag, Cue.BaseSeverity01, FearDelta, DisgustDelta);

			// Town Guards & active fighters stand their ground instead of spiking Fear into PanicFlee!
			if (bIsTownGuard || bIsInActiveCombat)
			{
				FearDelta = 0.0f;
			}
			else if (bIsEmptyTargetNonLethalNoise)
			{
				FearDelta = FMath::Min(FearDelta, 20.0f);
			}

			if (FearDelta > 0.0f || DisgustDelta > 0.0f)
			{
				FEGA_NPCSubjectRelationRow Relation;
				MemorySub->GetSubjectRelation(ObserverNPCId, PerceivedKey, Relation);
				Relation.NPCId = ObserverNPCId;
				Relation.SubjectKey = PerceivedKey;
				Relation.FearScore = FMath::Clamp(Relation.FearScore + FearDelta, 0.0f, 100.0f);
				Relation.DisgustScore = FMath::Clamp(Relation.DisgustScore + DisgustDelta, 0.0f, 100.0f);
				// Severe witnessed violence/hostility breaks petty anti-spam cold-shoulder immediately.
				if (Relation.FearScore >= 45.0f || Cue.CueTag == EGA_Tags::Verb_LethalAttack || Cue.CueTag == EGA_Tags::Verb_NonLethalAttack)
				{
					Relation.IgnoreUntilWorldSeconds = 0.0;
					Relation.ConsecutiveRepeatCount = 0;
				}
				MemorySub->UpsertSubjectRelation(Relation);
				AgentComp->RefreshCachedAttitudeSnapshot(PerceivedKey, /*bForceRefresh=*/true);
			}
		}
	}

	return true;
}

void AEGA_NPCAIController::RefreshPerceivedThreatsFromSight(AActor* OptionalSpecificActor)
{
	if (!HasAuthority()) return;

	APawn* ControlledPawn = GetPawn();
	if (!IsValid(ControlledPawn)) return;

	UEGA_AgentComponent* AgentComp = ControlledPawn->FindComponentByClass<UEGA_AgentComponent>();
	UEGA_MemorySubsystem* MemorySub = UEGA_MemorySubsystem::Get(this);
	if (!IsValid(AgentComp) || !IsValid(MemorySub) || !MemorySub->IsMemorySystemEnabled()) return;

	const FName ObserverNPCId = AgentComp->ResolveEffectiveNPCId();
	if (ObserverNPCId.IsNone()) return;

	TArray<AActor*> Candidates;
	if (IsValid(AIPerceptionComponent))
	{
		AIPerceptionComponent->GetCurrentlyPerceivedActors(UAISense_Sight::StaticClass(), Candidates);
	}
	if (IsValid(OptionalSpecificActor) && OptionalSpecificActor != ControlledPawn)
	{
		const float DistSq = FVector::DistSquared(ControlledPawn->GetActorLocation(), OptionalSpecificActor->GetActorLocation());
		if (DistSq <= FMath::Square(FMath::Max(SightRadiusCm, LoseSightRadiusCm)))
		{
			Candidates.AddUnique(OptionalSpecificActor);
		}
	}
	if (AActor* ExistingThreat = AgentComp->GetThreatActor(); IsValid(ExistingThreat) && ExistingThreat != ControlledPawn)
	{
		const float DistSq = FVector::DistSquared(ControlledPawn->GetActorLocation(), ExistingThreat->GetActorLocation());
		if (DistSq <= FMath::Square(FMath::Max(SightRadiusCm, LoseSightRadiusCm)))
		{
			Candidates.AddUnique(ExistingThreat);
		}
	}

	AActor* BestThreatActor = nullptr;
	FName BestThreatKey = NAME_None;
	float BestFearScore = 84.99f;

	for (AActor* Candidate : Candidates)
	{
		if (!IsValid(Candidate) || Candidate == ControlledPawn) continue;

		const FEGA_PerceivedSubjectIdentity SeenIdentity =
			UEGA_SensoryTranscriberComponent::ResolvePerceivedSubjectIdentityFromActor(
				Candidate,
				Candidate->GetFName());
		if (SeenIdentity.PerceivedSubjectKey.IsNone()) continue;

		FEGA_NPCSubjectRelationRow SeenRel;
		if (MemorySub->GetSubjectRelation(ObserverNPCId, SeenIdentity.PerceivedSubjectKey, SeenRel)
			&& SeenRel.FearScore > BestFearScore)
		{
			BestFearScore = SeenRel.FearScore;
			BestThreatActor = Candidate;
			BestThreatKey = SeenIdentity.PerceivedSubjectKey;
		}
	}

	if (IsValid(BestThreatActor))
	{
		AgentComp->SetLastPerceivedThreatActor(BestThreatActor, /*bVisible=*/true, BestThreatKey);
		return;
	}

	if (IsValid(OptionalSpecificActor) && AgentComp->GetThreatActor() == OptionalSpecificActor)
	{
		AgentComp->ClearPerceivedThreatActor();
	}
}
