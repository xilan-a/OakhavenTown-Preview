// Copyright Cooker Project. All Rights Reserved.

#include "AI/EGA_StateTreeTasks.h"

#include "AIController.h"
#include "Components/ActorComponent.h"
#include "Components/EGA_AgentComponent.h"
#include "Components/EGA_SensoryTranscriberComponent.h"
#include "Components/EGA_SmartObjectAffordanceComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Data/EGA_CharacterCardDataAsset.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PawnMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameplayTagAssetInterface.h"
#include "Navigation/PathFollowingComponent.h"
#include "NavigationSystem.h"
#include "Ports/EGA_CorePorts.h"
#include "Solvers/EGA_PromptAssembler.h"
#include "Solvers/EGA_SovereigntyGateSolver.h"
#include "StateTreeExecutionContext.h"
#include "Subsystems/EGA_HarnessWorldSubsystem.h"
#include "Subsystems/EGA_LiveTelemetryWorldSubsystem.h"
#include "Subsystems/EGA_MCPBridgeSubsystem.h"
#include "Subsystems/EGA_MemorySubsystem.h"
#include "Types/EGA_ActionPlanTypes.h"
#include "Types/EGA_Tags.h"

namespace EGA_StateTreeTaskInternal
{
	static AActor* UnwrapControllerToPawn(AActor* CandidateActor)
	{
		if (!IsValid(CandidateActor)) return nullptr;
		if (const AController* Controller = Cast<AController>(CandidateActor))
		{
			return Controller->GetPawn();
		}
		return CandidateActor;
	}

	static AActor* ResolveOwnerOrContextActor(const FStateTreeExecutionContext& Context, AActor* ExplicitContextActor)
	{
		if (AActor* UnwrappedExplicit = UnwrapControllerToPawn(ExplicitContextActor)) return UnwrappedExplicit;

		UObject* RawOwner = Context.GetOwner();
		if (AActor* OwnerActor = Cast<AActor>(RawOwner))
		{
			if (AActor* UnwrappedOwner = UnwrapControllerToPawn(OwnerActor)) return UnwrappedOwner;
			return OwnerActor;
		}
		if (const UActorComponent* OwnerComp = Cast<UActorComponent>(RawOwner))
		{
			if (AActor* CompOwner = OwnerComp->GetOwner())
			{
				if (AActor* UnwrappedCompOwner = UnwrapControllerToPawn(CompOwner)) return UnwrappedCompOwner;
				return CompOwner;
			}
		}

		return nullptr;
	}

	static AAIController* ResolveAIControllerFromContextOrActor(const FStateTreeExecutionContext& Context, AActor* ResolvedPawn)
	{
		if (AAIController* OwnerAIC = Cast<AAIController>(Context.GetOwner())) return OwnerAIC;
		if (const UActorComponent* OwnerComp = Cast<UActorComponent>(Context.GetOwner()))
		{
			if (AAIController* CompOwnerAIC = Cast<AAIController>(OwnerComp->GetOwner())) return CompOwnerAIC;
		}
		if (APawn* Pawn = Cast<APawn>(ResolvedPawn))
		{
			return Cast<AAIController>(Pawn->GetController());
		}
		return nullptr;
	}

	static IEGA_WorldInteractablePort* FindWorldInteractablePort(AActor* Actor)
	{
		if (!IsValid(Actor)) return nullptr;
		if (IEGA_WorldInteractablePort* DirectPort = Cast<IEGA_WorldInteractablePort>(Actor)) return DirectPort;
		UActorComponent* Comp = Actor->FindComponentByInterface(UEGA_WorldInteractablePort::StaticClass());
		return Comp ? Cast<IEGA_WorldInteractablePort>(Comp) : nullptr;
	}

	static float QueryWorldHourOfDay(const UObject* WorldContextObject)
	{
		if (!IsValid(WorldContextObject)) return 12.0f;
		if (const UEGA_MCPBridgeSubsystem* MCPBridge = UEGA_MCPBridgeSubsystem::Get(WorldContextObject))
		{
			const TScriptInterface<IEGA_TimeWeatherPort> TimePort = MCPBridge->GetTimeWeatherPort();
			if (const IEGA_TimeWeatherPort* TimeInterface = TimePort.GetInterface())
			{
				return TimeInterface->GetTimeWeatherSnapshot().HourOfDay;
			}
		}
		return 12.0f;
	}

	static bool IsLateNightRestHour(float HourOfDay)
	{
		return HourOfDay >= 23.0f || HourOfDay < 6.0f;
	}

	static void StopActorMovementImmediately(AActor* PawnActor)
	{
		if (!IsValid(PawnActor)) return;
		if (APawn* Pawn = Cast<APawn>(PawnActor))
		{
			Pawn->ConsumeMovementInputVector();
			if (AAIController* AIC = Cast<AAIController>(Pawn->GetController()))
			{
				AIC->StopMovement();
			}
			if (UCharacterMovementComponent* CharMove = Pawn->FindComponentByClass<UCharacterMovementComponent>())
			{
				CharMove->StopActiveMovement();
				CharMove->StopMovementImmediately();
				CharMove->Velocity = FVector::ZeroVector;
			}
			else if (UPawnMovementComponent* MoveComp = Pawn->GetMovementComponent())
			{
				MoveComp->StopMovementImmediately();
				MoveComp->Velocity = FVector::ZeroVector;
			}
		}
	}

	static FString ResolvePersonalHomeTableIdForNPC(FName NPCId)
	{
		const FString Raw = NPCId.ToString();
		if (Raw.Contains(TEXT("Tom"), ESearchCase::IgnoreCase)) return TEXT("Table_Home_Tom");
		if (Raw.Contains(TEXT("Bram"), ESearchCase::IgnoreCase)) return TEXT("Table_Home_Bram");
		if (Raw.Contains(TEXT("Nora"), ESearchCase::IgnoreCase)) return TEXT("Table_Home_Nora");
		if (Raw.Contains(TEXT("Garrick"), ESearchCase::IgnoreCase)) return TEXT("Table_Home_Garrick");
		if (Raw.Contains(TEXT("Roderick"), ESearchCase::IgnoreCase)) return TEXT("Table_Home_Roderick");
		if (Raw.Contains(TEXT("Orin"), ESearchCase::IgnoreCase)) return TEXT("Table_Home_Orin");
		return FString();
	}

	static bool IsLikelyIndoorTargetId(const FString& TargetIdStr)
	{
		return TargetIdStr.Contains(TEXT("Bed_"), ESearchCase::IgnoreCase)
			|| TargetIdStr.Contains(TEXT("Table_Home_"), ESearchCase::IgnoreCase)
			|| TargetIdStr.Contains(TEXT("Chair_Home_"), ESearchCase::IgnoreCase)
			|| TargetIdStr.Contains(TEXT("Door_"), ESearchCase::IgnoreCase)
			|| TargetIdStr.Contains(TEXT("Loom_"), ESearchCase::IgnoreCase)
			|| TargetIdStr.Contains(TEXT("Table_Tavern"), ESearchCase::IgnoreCase)
			|| TargetIdStr.Contains(TEXT("Chair_Tavern"), ESearchCase::IgnoreCase)
			|| TargetIdStr.Contains(TEXT("Stove_Tavern"), ESearchCase::IgnoreCase);
	}

	static FString ResolveMoveTargetLabel(const FEGA_QueuedActionPlan& Plan, const FEGA_ActionStep& Step)
	{
		if (const AActor* TargetActor = Plan.ResolvedTargetActor.Get())
		{
			if (const UEGA_SmartObjectAffordanceComponent* SO = TargetActor->FindComponentByClass<UEGA_SmartObjectAffordanceComponent>())
			{
				const FName SOId = SO->GetInteractablePortId();
				if (!SOId.IsNone()) return SOId.ToString();
			}
			return TargetActor->GetName();
		}
		if (!Step.TargetActorId.IsNone()) return Step.TargetActorId.ToString();
		if (!Plan.ItemOrTargetId.IsNone()) return Plan.ItemOrTargetId.ToString();
		return Plan.ActionName;
	}

	static double QueryAuthoritativeWorldSeconds(const AActor* Actor)
	{
		if (!IsValid(Actor)) return 0.0;
		if (const UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(Actor))
		{
			return Harness->ResolveWorldTimeSeconds();
		}
		const UWorld* World = Actor->GetWorld();
		return World ? World->GetTimeSeconds() : 0.0;
	}

	static AActor* FindBestWorldInteractableByPortTag(
		UWorld* World,
		const AActor* OriginActor,
		const FGameplayTag& PortTag,
		FName OptionalActorOrPortId,
		float MaxSearchRadiusCm,
		FVector& OutApproachLocation)
	{
		OutApproachLocation = FVector::ZeroVector;
		if (!World || !IsValid(OriginActor)) return nullptr;

		const float MaxDistSq = FMath::Square(FMath::Max(100.0f, MaxSearchRadiusCm));
		const FVector OriginLoc = OriginActor->GetActorLocation();
		AActor* BestActor = nullptr;
		float BestDistSq = MaxDistSq;

		for (TActorIterator<AActor> It(World); It; ++It)
		{
			AActor* Candidate = *It;
			if (!IsValid(Candidate) || Candidate == OriginActor) continue;

			const IEGA_WorldInteractablePort* Port = FindWorldInteractablePort(Candidate);
			if (!Port) continue;

			if (PortTag.IsValid() && !Port->GetInteractablePortTag().MatchesTag(PortTag)) continue;

			if (!OptionalActorOrPortId.IsNone())
			{
				const FName PortId = Port->GetInteractablePortId();
				const bool bMatchesId = (PortId == OptionalActorOrPortId)
					|| Candidate->Tags.Contains(OptionalActorOrPortId)
					|| Candidate->GetName().Contains(OptionalActorOrPortId.ToString(), ESearchCase::IgnoreCase);
				if (!bMatchesId) continue;
			}

			const float DistSq = FVector::DistSquared(OriginLoc, Candidate->GetActorLocation());
			if (DistSq <= BestDistSq)
			{
				BestDistSq = DistSq;
				BestActor = Candidate;
				const FVector Approach = Port->GetInteractionApproachLocation(OriginActor);
				OutApproachLocation = !Approach.IsNearlyZero() ? Approach : Candidate->GetActorLocation();
			}
		}

		return BestActor;
	}

	static AActor* FindBestGossipPeerActor(
		UWorld* World,
		const AActor* OriginActor,
		const UEGA_AgentComponent* OriginAgent,
		float MinImportance,
		float MaxSearchRadiusCm)
	{
		if (!World || !IsValid(OriginActor) || !IsValid(OriginAgent)) return nullptr;
		if (!OriginAgent->IsAutonomousGossipWalkAllowed()) return nullptr;
		const UEGA_MemorySubsystem* MemorySub = UEGA_MemorySubsystem::Get(World);
		if (!IsValid(MemorySub) || !MemorySub->IsMemorySystemEnabled()) return nullptr;

		const FName SelfNPCId = OriginAgent->ResolveEffectiveNPCId();
		if (SelfNPCId.IsNone()) return nullptr;

		TArray<FEGA_EpisodicMemorySlot> SelfMemories;
		if (!MemorySub->GetEpisodicMemories(SelfNPCId, SelfMemories)) return nullptr;

		TArray<FString> ShareableEventIds;
		for (const FEGA_EpisodicMemorySlot& Slot : SelfMemories)
		{
			if (Slot.InitialImportance >= MinImportance && !Slot.EventId.IsEmpty())
			{
				ShareableEventIds.AddUnique(Slot.EventId);
			}
		}
		if (ShareableEventIds.IsEmpty()) return nullptr;

		const float HomeRadiusCm = OriginAgent->GetAutonomousGossipHomeRadiusCm();
		const bool bHasHomeTether = HomeRadiusCm > 0.0f;
		const FVector HomeAnchorLoc = bHasHomeTether ? OriginAgent->GetAutonomousHomeLocation() : OriginActor->GetActorLocation();
		const float HomeRadiusSq = bHasHomeTether ? FMath::Square(HomeRadiusCm) : 0.0f;
		const bool bSameLocationOnly = OriginAgent->ShouldRestrictGossipPeersToSameLocationTag()
			&& OriginAgent->CurrentLocationTag.IsValid();

		const float EffectiveSearchRadius = bHasHomeTether
			? FMath::Min(FMath::Max(100.0f, MaxSearchRadiusCm), HomeRadiusCm)
			: FMath::Max(100.0f, MaxSearchRadiusCm);
		const float MaxDistSq = FMath::Square(EffectiveSearchRadius);
		const FVector OriginLoc = OriginActor->GetActorLocation();
		AActor* BestPeer = nullptr;
		float BestDistSq = MaxDistSq;

		for (TActorIterator<AActor> It(World); It; ++It)
		{
			AActor* Candidate = *It;
			if (!IsValid(Candidate) || Candidate == OriginActor) continue;

			const UEGA_AgentComponent* PeerAgent = Candidate->FindComponentByClass<UEGA_AgentComponent>();
			if (!IsValid(PeerAgent) || PeerAgent->IsInActiveDialogue()) continue;
			if (PeerAgent->GetReplicatedPosture() == EEGA_NPCPosture::Sleeping
				|| PeerAgent->GetReplicatedPosture() == EEGA_NPCPosture::Working)
			{
				continue;
			}

			// Anti-dogpile guard: never walk into a cluster where 2+ other NPCs are already gathered around this peer.
			int32 NearbyOtherPeers = 0;
			const FVector CandidateLoc = Candidate->GetActorLocation();
			for (TActorIterator<AActor> CrowdIt(World); CrowdIt; ++CrowdIt)
			{
				const AActor* OtherActor = *CrowdIt;
				if (!IsValid(OtherActor) || OtherActor == OriginActor || OtherActor == Candidate) continue;
				if (!OtherActor->FindComponentByClass<UEGA_AgentComponent>()) continue;
				if (FVector::DistSquared2D(CandidateLoc, OtherActor->GetActorLocation()) <= FMath::Square(400.0f))
				{
					if (++NearbyOtherPeers >= 2) break;
				}
			}
			if (NearbyOtherPeers >= 2) continue;

			if (bSameLocationOnly && PeerAgent->CurrentLocationTag != OriginAgent->CurrentLocationTag) continue;
			if (bHasHomeTether && FVector::DistSquared2D(HomeAnchorLoc, Candidate->GetActorLocation()) > HomeRadiusSq) continue;

			const FName PeerNPCId = PeerAgent->ResolveEffectiveNPCId();
			if (PeerNPCId.IsNone() || PeerNPCId == SelfNPCId) continue;

			const float DistSq = FVector::DistSquared(OriginLoc, Candidate->GetActorLocation());
			if (DistSq > BestDistSq) continue;

			// Only pick a peer who is actually missing at least one high-importance rumor!
			TArray<FEGA_EpisodicMemorySlot> PeerMemories;
			MemorySub->GetEpisodicMemories(PeerNPCId, PeerMemories);
			bool bPeerMissingRumor = false;
			for (const FString& EventId : ShareableEventIds)
			{
				const bool bPeerHas = PeerMemories.ContainsByPredicate(
					[&EventId](const FEGA_EpisodicMemorySlot& PeerSlot) { return PeerSlot.EventId == EventId; });
				if (!bPeerHas)
				{
					bPeerMissingRumor = true;
					break;
				}
			}
			if (!bPeerMissingRumor) continue;

			BestDistSq = DistSq;
			BestPeer = Candidate;
		}

		return BestPeer;
	}

	static IEGA_SmartObjectStationPort* FindStationPort(AActor* Actor)
	{
		if (!IsValid(Actor)) return nullptr;
		if (IEGA_SmartObjectStationPort* DirectPort = Cast<IEGA_SmartObjectStationPort>(Actor)) return DirectPort;
		UActorComponent* Comp = Actor->FindComponentByInterface(UEGA_SmartObjectStationPort::StaticClass());
		return Comp ? Cast<IEGA_SmartObjectStationPort>(Comp) : nullptr;
	}

	static bool DoesActorMatchTagOrKey(const AActor* Candidate, const FGameplayTag& TagFilter, FName KeyFilter)
	{
		if (!IsValid(Candidate)) return false;

		if (TagFilter.IsValid())
		{
			if (const IGameplayTagAssetInterface* TagAsset = Cast<IGameplayTagAssetInterface>(Candidate))
			{
				if (TagAsset->HasMatchingGameplayTag(TagFilter)) return true;
			}
			if (Candidate->Tags.Contains(TagFilter.GetTagName())) return true;

			const FString TagStr = TagFilter.ToString();
			FString LeafStr;
			if (TagStr.Split(TEXT("."), nullptr, &LeafStr, ESearchCase::IgnoreCase, ESearchDir::FromEnd))
			{
				if (Candidate->Tags.Contains(FName(*LeafStr))) return true;
				if (Candidate->GetName().Contains(LeafStr, ESearchCase::IgnoreCase)) return true;
			}
		}

		if (!KeyFilter.IsNone())
		{
			if (Candidate->Tags.Contains(KeyFilter)) return true;
			const FString KeyStr = KeyFilter.ToString();
			for (const FName& ActorTag : Candidate->Tags)
			{
				if (ActorTag.ToString().Contains(KeyStr, ESearchCase::IgnoreCase)) return true;
			}
			if (Candidate->GetName().Contains(KeyStr, ESearchCase::IgnoreCase)) return true;
		}

		return false;
	}

	static FVector ProjectLocationOntoNavMesh(UWorld* World, const FVector& DesiredLocation)
	{
		if (!World) return DesiredLocation;
		if (UNavigationSystemV1* NavSys = UNavigationSystemV1::GetCurrent(World))
		{
			FNavLocation ProjectedLoc;
			if (NavSys->ProjectPointToNavigation(DesiredLocation, ProjectedLoc, FVector(350.0f, 350.0f, 500.0f)))
			{
				return ProjectedLoc.Location;
			}
		}
		return DesiredLocation;
	}

	static bool IsGuardCandidateActor(const AActor* Candidate)
	{
		if (!IsValid(Candidate)) return false;
		if (const UEGA_AgentComponent* CandidateAgent = Candidate->FindComponentByClass<UEGA_AgentComponent>())
		{
			const FString NPCIdStr = CandidateAgent->ResolveEffectiveNPCId().ToString();
			if (NPCIdStr.Contains(TEXT("Guard"), ESearchCase::IgnoreCase)) return true;
			if (CandidateAgent->CurrentLocationTag == EGA_Tags::Location_GuardPost) return true;
		}
		return DoesActorMatchTagOrKey(Candidate, EGA_Tags::Location_GuardPost, FName(TEXT("Guard")));
	}

	static AActor* ResolveBestGuardActor(
		UWorld* World,
		const AActor* OriginActor,
		AActor* OptionalExplicitGuard,
		FName OptionalTargetGuardId,
		float MaxSearchRadiusCm,
		bool bAllowStaticFallback)
	{
		if (IsValid(OptionalExplicitGuard) && OptionalExplicitGuard != OriginActor)
		{
			if (const UEGA_AgentComponent* ExplicitAgent = OptionalExplicitGuard->FindComponentByClass<UEGA_AgentComponent>())
			{
				if (IsGuardCandidateActor(OptionalExplicitGuard)) return OptionalExplicitGuard;
				if (!OptionalTargetGuardId.IsNone() && ExplicitAgent->ResolveEffectiveNPCId() == OptionalTargetGuardId) return OptionalExplicitGuard;
			}
		}

		if (!World || !IsValid(OriginActor)) return nullptr;

		const float MaxDistSq = (MaxSearchRadiusCm > 0.0f) ? FMath::Square(MaxSearchRadiusCm) : MAX_flt;
		const FVector OriginLoc = OriginActor->GetActorLocation();
		const FString TargetIdStr = OptionalTargetGuardId.IsNone() ? FString() : OptionalTargetGuardId.ToString();

		AActor* ExactMatchGuardNPC = nullptr;
		float ExactBestDistSq = MaxDistSq;

		AActor* BestGuardNPC = nullptr;
		float GuardNPCBestDistSq = MaxDistSq;

		AActor* BestStaticGuardProp = nullptr;
		float StaticPropBestDistSq = MaxDistSq;

		for (TActorIterator<AActor> It(World); It; ++It)
		{
			AActor* Candidate = *It;
			if (!IsValid(Candidate) || Candidate == OriginActor) continue;

			const float DistSq = FVector::DistSquared(OriginLoc, Candidate->GetActorLocation());
			if (DistSq > MaxDistSq) continue;

			if (const UEGA_AgentComponent* CandidateAgent = Candidate->FindComponentByClass<UEGA_AgentComponent>())
			{
				const FName CandidateNPCId = CandidateAgent->ResolveEffectiveNPCId();
				if (!TargetIdStr.IsEmpty() && (CandidateNPCId == OptionalTargetGuardId
					|| CandidateNPCId.ToString().Contains(TargetIdStr, ESearchCase::IgnoreCase)
					|| (!CandidateNPCId.IsNone() && TargetIdStr.Contains(CandidateNPCId.ToString(), ESearchCase::IgnoreCase))
					|| Candidate->GetName().Contains(TargetIdStr, ESearchCase::IgnoreCase)))
				{
					if (DistSq < ExactBestDistSq)
					{
						ExactBestDistSq = DistSq;
						ExactMatchGuardNPC = Candidate;
					}
				}

				if (IsGuardCandidateActor(Candidate) && DistSq < GuardNPCBestDistSq)
				{
					GuardNPCBestDistSq = DistSq;
					BestGuardNPC = Candidate;
				}
			}
			else if (bAllowStaticFallback && IsGuardCandidateActor(Candidate) && DistSq < StaticPropBestDistSq)
			{
				StaticPropBestDistSq = DistSq;
				BestStaticGuardProp = Candidate;
			}
		}

		if (IsValid(ExactMatchGuardNPC)) return ExactMatchGuardNPC;
		if (IsValid(BestGuardNPC)) return BestGuardNPC;
		return bAllowStaticFallback ? BestStaticGuardProp : nullptr;
	}

	static bool PropagateCrimeGossipToGuardActor(
		AActor* SenderPawn,
		UEGA_AgentComponent* SenderAgent,
		AActor* OptionalExplicitGuard,
		FName OptionalTargetGuardId,
		int32& OutTransferredCount,
		int32& OutConflictCount)
	{
		OutTransferredCount = 0;
		OutConflictCount = 0;
		if (!IsValid(SenderPawn) || !IsValid(SenderAgent)) return false;

		AActor* GuardActor = ResolveBestGuardActor(
			SenderPawn->GetWorld(),
			SenderPawn,
			OptionalExplicitGuard,
			OptionalTargetGuardId,
			0.0f,
			/*bAllowStaticFallback=*/false);
		if (!IsValid(GuardActor)) return false;

		UEGA_AgentComponent* GuardAgent = GuardActor->FindComponentByClass<UEGA_AgentComponent>();
		if (!IsValid(GuardAgent)) return false;

		GuardAgent->ActiveStateTags.AddTag(EGA_Tags::World_MartialLaw);
		if (AActor* SenderThreat = SenderAgent->GetThreatActor(); IsValid(SenderThreat) && !IsValid(GuardAgent->GetThreatActor()))
		{
			GuardAgent->SetLastPerceivedThreatActor(SenderThreat, /*bVisible=*/false);
		}

		if (UEGA_MemorySubsystem* MemorySub = UEGA_MemorySubsystem::Get(SenderPawn); IsValid(MemorySub) && MemorySub->IsMemorySystemEnabled())
		{
			const int32 CurrentDay = FMath::Max(1, MemorySub->GetCurrentDayIndex());
			MemorySub->PropagateEncounterGossip(
				SenderAgent->ResolveEffectiveNPCId(),
				GuardAgent->ResolveEffectiveNPCId(),
				CurrentDay,
				&OutTransferredCount,
				&OutConflictCount);
		}
		return true;
	}

	static void SyncActiveStateNameToAgent(const FStateTreeExecutionContext& Context, AActor* ResolvedPawn)
	{
		if (!Context.IsValid() || !IsValid(ResolvedPawn)) return;
		UEGA_AgentComponent* AgentComp = ResolvedPawn->FindComponentByClass<UEGA_AgentComponent>();
		if (!IsValid(AgentComp) || !AgentComp->HasAgentAuthority()) return;

		const TArray<FName> ActiveStates = Context.GetActiveStateNames();
		FName LeafStateName = NAME_None;
		for (int32 Index = ActiveStates.Num() - 1; Index >= 0; --Index)
		{
			if (!ActiveStates[Index].IsNone())
			{
				LeafStateName = ActiveStates[Index];
				break;
			}
		}

		if (!LeafStateName.IsNone()) AgentComp->SetReplicatedActiveStateTreeStateName(LeafStateName);
	}
}

// ================================================================================================
// 1. Evaluators
// ================================================================================================

bool FEGA_StateTreeEvaluator_AgentBrainBridge::EvaluateForActor(
	const AActor* TargetActor,
	FName DefaultSubjectKey,
	FEGA_StateTreeEvaluator_AgentBrainBridgeInstanceData& InOutData,
	bool bUseThrottledCache)
{
	InOutData.bIsInActiveDialogue = false;
	InOutData.DialogueInterlocutorActor = nullptr;
	InOutData.bIsSubjectIgnored = false;
	InOutData.bHasVisibleThreat = false;
	InOutData.FearScore = 0.0f;
	InOutData.RespectScore = 0.0f;
	InOutData.DisgustScore = 0.0f;
	InOutData.AutonomousGoalTag = EGA_Tags::Goal_Idle;
	InOutData.ThreatActor = nullptr;
	InOutData.SubjectTargetActor = nullptr;
	InOutData.AssignedWorkStationActor = nullptr;
	InOutData.LastFailureActionName.Reset();
	InOutData.LastFailureReason.Reset();
	InOutData.bHasExecutableActionPlan = false;
	InOutData.bHasRunningHighPriorityActionPlan = false;
	InOutData.bHasAssignedWorkStation = false;
	InOutData.bIsInCombat = false;
	InOutData.bIsTownGuard = false;
	InOutData.bIsIncapacitated = false;
	InOutData.bIsLateNightRestHours = false;
	InOutData.CurrentHourOfDay = 12.0f;
	InOutData.bIsInActiveConversation = false;
	InOutData.bIsInPlayerDialogue = false;
	InOutData.bIsInPeerDialogue = false;
	InOutData.bShouldYieldDialogueForTask = false;
	InOutData.bIsAwaitingDeliberation = false;
	InOutData.bHasPendingActionPlan = false;
	InOutData.bHasOpenAgentTask = false;

	if (!IsValid(TargetActor)) return false;

	const UEGA_AgentComponent* AgentComp = TargetActor->FindComponentByClass<UEGA_AgentComponent>();
	if (!IsValid(AgentComp)) return false;

	const bool bRawPlayerDialogue = AgentComp->IsInActiveDialogue();
	const bool bPeerDialogue = AgentComp->IsInPeerDialogueSession();
	const bool bYieldForTask = AgentComp->ShouldYieldDialogueForTask();

	InOutData.bIsInActiveDialogue = bRawPlayerDialogue;
	InOutData.bIsInPlayerDialogue = bRawPlayerDialogue && !bYieldForTask;
	InOutData.bIsInPeerDialogue = bPeerDialogue && !bYieldForTask;
	InOutData.bShouldYieldDialogueForTask = bYieldForTask;
	InOutData.bIsInActiveConversation = (bRawPlayerDialogue || bPeerDialogue) && !bYieldForTask;
	InOutData.bIsAwaitingDeliberation = AgentComp->IsAwaitingDeliberation();
	InOutData.bHasOpenAgentTask = AgentComp->HasOpenAgentTasks();

	InOutData.DialogueInterlocutorActor = AgentComp->GetDialogueInterlocutorActor();
	if (!IsValid(InOutData.DialogueInterlocutorActor) && InOutData.bIsInPeerDialogue)
	{
		if (const UEGA_HarnessWorldSubsystem* HarnessSub = UEGA_HarnessWorldSubsystem::Get(TargetActor); IsValid(HarnessSub))
		{
			InOutData.DialogueInterlocutorActor = HarnessSub->GetActivePeerDialoguePartner(AgentComp->ResolveEffectiveNPCId());
		}
	}
	InOutData.bHasVisibleThreat = AgentComp->IsThreatVisible();
	InOutData.ThreatActor = AgentComp->GetThreatActor();
	InOutData.SubjectTargetActor = AgentComp->GetCurrentSubjectTargetActor();
	if (!IsValid(InOutData.SubjectTargetActor) && IsValid(InOutData.DialogueInterlocutorActor))
	{
		InOutData.SubjectTargetActor = InOutData.DialogueInterlocutorActor;
	}
	InOutData.AssignedWorkStationActor = AgentComp->GetAssignedWorkStationActor();
	InOutData.AutonomousGoalTag = AgentComp->QueryAutonomousGoalTag();
	InOutData.LastFailureActionName = AgentComp->GetLastPhysicalFailureActionName();
	InOutData.LastFailureReason = AgentComp->GetLastPhysicalFailureReason();
	InOutData.bHasExecutableActionPlan = AgentComp->HasExecutableActionPlan();
	InOutData.bHasPendingActionPlan = InOutData.bHasExecutableActionPlan;
	InOutData.bHasRunningHighPriorityActionPlan = AgentComp->HasRunningHighPriorityActionPlan();
	InOutData.bHasAssignedWorkStation = IsValid(InOutData.AssignedWorkStationActor);
	const EEGA_CombatEscalationLevel EscalationLevel = AgentComp->GetCombatEscalationLevel();
	const EEGA_CombatIncapacitationState IncapState = AgentComp->GetIncapacitationState();
	InOutData.bIsInCombat = (EscalationLevel == EEGA_CombatEscalationLevel::L2_UnarmedBrawl
		|| EscalationLevel == EEGA_CombatEscalationLevel::L3_LethalArmed
		|| AgentComp->ActiveStateTags.HasTag(EGA_Tags::State_InCombat));
	InOutData.bIsIncapacitated = (IncapState != EEGA_CombatIncapacitationState::Active
		|| AgentComp->ActiveStateTags.HasTag(EGA_Tags::State_KnockedOut)
		|| AgentComp->ActiveStateTags.HasTag(EGA_Tags::State_PermanentlyDead));
	InOutData.bIsTownGuard = AgentComp->AuthorizedKnowledgeTags.HasTag(EGA_Tags::Knowledge_TownGuard)
		|| (IsValid(AgentComp->CharacterCard) && AgentComp->CharacterCard->KnowledgePermissionTags.HasTag(EGA_Tags::Knowledge_TownGuard));
	InOutData.CurrentHourOfDay = EGA_StateTreeTaskInternal::QueryWorldHourOfDay(TargetActor);
	InOutData.bIsLateNightRestHours = EGA_StateTreeTaskInternal::IsLateNightRestHour(InOutData.CurrentHourOfDay);

	const FName QuerySubjectKey =
		((AgentComp->IsThreatVisible() && !AgentComp->GetLastPerceivedThreatSubjectKey().IsNone())
			|| !AgentComp->GetActiveDialogueSubjectKey().IsNone())
		? NAME_None
		: DefaultSubjectKey;

	FEGA_NPCSubjectRelationRow Relation;
	bool bIgnored = false;
	AgentComp->QueryCachedSubjectAttitude(QuerySubjectKey, Relation, bIgnored, bUseThrottledCache);

	InOutData.bIsSubjectIgnored = bIgnored;
	InOutData.FearScore = Relation.FearScore;
	InOutData.RespectScore = Relation.RespectScore;
	InOutData.DisgustScore = Relation.DisgustScore;

	return true;
}

void FEGA_StateTreeEvaluator_AgentBrainBridge::TreeStart(FStateTreeExecutionContext& Context) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	AActor* TargetActor = EGA_StateTreeTaskInternal::ResolveOwnerOrContextActor(Context, InstanceData.Actor);
	if (UEGA_AgentComponent* AgentComp = IsValid(TargetActor) ? TargetActor->FindComponentByClass<UEGA_AgentComponent>() : nullptr)
	{
		const FName QuerySubjectKey =
			((AgentComp->IsThreatVisible() && !AgentComp->GetLastPerceivedThreatSubjectKey().IsNone())
				|| !AgentComp->GetActiveDialogueSubjectKey().IsNone())
			? NAME_None
			: InstanceData.DefaultSubjectKey;
		AgentComp->RefreshCachedAttitudeSnapshot(QuerySubjectKey, /*bForceRefresh=*/true);
	}
	EvaluateForActor(TargetActor, InstanceData.DefaultSubjectKey, InstanceData, /*bUseThrottledCache=*/true);
	EGA_StateTreeTaskInternal::SyncActiveStateNameToAgent(Context, TargetActor);
}

void FEGA_StateTreeEvaluator_AgentBrainBridge::Tick(FStateTreeExecutionContext& Context, const float /*DeltaTime*/) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	AActor* TargetActor = EGA_StateTreeTaskInternal::ResolveOwnerOrContextActor(Context, InstanceData.Actor);
	if (UEGA_AgentComponent* AgentComp = IsValid(TargetActor) ? TargetActor->FindComponentByClass<UEGA_AgentComponent>() : nullptr)
	{
		const FName QuerySubjectKey =
			((AgentComp->IsThreatVisible() && !AgentComp->GetLastPerceivedThreatSubjectKey().IsNone())
				|| !AgentComp->GetActiveDialogueSubjectKey().IsNone())
			? NAME_None
			: InstanceData.DefaultSubjectKey;
		AgentComp->RefreshCachedAttitudeSnapshot(QuerySubjectKey, /*bForceRefresh=*/false);
	}
	EvaluateForActor(TargetActor, InstanceData.DefaultSubjectKey, InstanceData, /*bUseThrottledCache=*/true);
	EGA_StateTreeTaskInternal::SyncActiveStateNameToAgent(Context, TargetActor);
}

// ================================================================================================
// 2. Conditions
// ================================================================================================

bool FEGA_StateTreeCondition_CheckBrainFloat::EvaluateForActor(
	const AActor* TargetActor,
	EEGA_BrainFloatMetric Metric,
	float LeftValue,
	EEGA_FloatCompareOperator Operator,
	float Threshold,
	FName SubjectKey,
	bool bInvert)
{
	float EvaluatedValue = LeftValue;
	if (Metric != EEGA_BrainFloatMetric::ParameterValue)
	{
		if (!IsValid(TargetActor)) return bInvert;
		const UEGA_AgentComponent* AgentComp = TargetActor->FindComponentByClass<UEGA_AgentComponent>();
		if (!IsValid(AgentComp)) return bInvert;

		FEGA_NPCSubjectRelationRow Relation;
		bool bIgnored = false;
		AgentComp->QueryCachedSubjectAttitude(SubjectKey, Relation, bIgnored, /*bUseThrottledCache=*/true);

		switch (Metric)
		{
		case EEGA_BrainFloatMetric::FearScore: EvaluatedValue = Relation.FearScore; break;
		case EEGA_BrainFloatMetric::RespectScore: EvaluatedValue = Relation.RespectScore; break;
		case EEGA_BrainFloatMetric::DisgustScore: EvaluatedValue = Relation.DisgustScore; break;
		default: break;
		}
	}

	bool bPassed = false;
	switch (Operator)
	{
	case EEGA_FloatCompareOperator::Greater: bPassed = EvaluatedValue > Threshold; break;
	case EEGA_FloatCompareOperator::GreaterOrEqual: bPassed = EvaluatedValue >= Threshold; break;
	case EEGA_FloatCompareOperator::Less: bPassed = EvaluatedValue < Threshold; break;
	case EEGA_FloatCompareOperator::LessOrEqual: bPassed = EvaluatedValue <= Threshold; break;
	}

	return bInvert ? !bPassed : bPassed;
}

bool FEGA_StateTreeCondition_CheckBrainFloat::TestCondition(FStateTreeExecutionContext& Context) const
{
	const FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	const AActor* TargetActor = EGA_StateTreeTaskInternal::ResolveOwnerOrContextActor(Context, InstanceData.Actor);
	return EvaluateForActor(
		TargetActor,
		InstanceData.Metric,
		InstanceData.LeftValue,
		InstanceData.Operator,
		InstanceData.Threshold,
		InstanceData.SubjectKey,
		InstanceData.bInvert);
}

bool FEGA_StateTreeCondition_HasAutonomousGoal::EvaluateForActor(
	const AActor* TargetActor,
	FGameplayTag ExpectedGoalTag,
	FGameplayTag BoundGoalTag,
	bool bInvert)
{
	FGameplayTag EffectiveGoal = BoundGoalTag;
	if (!EffectiveGoal.IsValid() && IsValid(TargetActor))
	{
		if (const UEGA_AgentComponent* AgentComp = TargetActor->FindComponentByClass<UEGA_AgentComponent>())
		{
			EffectiveGoal = AgentComp->QueryAutonomousGoalTag();
		}
	}

	bool bMatched = false;
	if (ExpectedGoalTag.IsValid())
	{
		bMatched = EffectiveGoal.MatchesTag(ExpectedGoalTag);
	}
	else
	{
		bMatched = EffectiveGoal.IsValid() && EffectiveGoal != EGA_Tags::Goal_Idle.GetTag();
	}

	return bInvert ? !bMatched : bMatched;
}

bool FEGA_StateTreeCondition_HasAutonomousGoal::TestCondition(FStateTreeExecutionContext& Context) const
{
	const FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	const AActor* TargetActor = EGA_StateTreeTaskInternal::ResolveOwnerOrContextActor(Context, InstanceData.Actor);
	return EvaluateForActor(TargetActor, InstanceData.ExpectedGoalTag, InstanceData.BoundGoalTag, InstanceData.bInvert);
}

// ================================================================================================
// 3. Tasks (Thin-Spine Flee/WorkStation Target Resolver, WorkSmartObjectStation, Panic/Quarantine Stance)
// ================================================================================================

FEGA_StateTreeTask_ResolveIntentTarget::FEGA_StateTreeTask_ResolveIntentTarget()
{
	bShouldCallTick = false;
}

EStateTreeRunStatus FEGA_StateTreeTask_ResolveIntentTarget::ResolveForActor(
	AActor* PawnActor,
	FEGA_StateTreeTask_ResolveIntentTargetInstanceData& InOutData)
{
	InOutData.ResolvedTargetActor = nullptr;
	InOutData.ResolvedTargetLocation = FVector::ZeroVector;
	InOutData.bFoundTarget = false;

	if (!IsValid(PawnActor)) return EStateTreeRunStatus::Failed;
	UWorld* World = PawnActor->GetWorld();
	if (!World) return EStateTreeRunStatus::Failed;

	UEGA_AgentComponent* AgentComp = PawnActor->FindComponentByClass<UEGA_AgentComponent>();
	const FVector PawnLocation = PawnActor->GetActorLocation();
	const FString KeyLower = InOutData.TargetLookupKey.IsNone() ? FString() : InOutData.TargetLookupKey.ToString().ToLower();

	// 1. Safe Retreat Vector Away From Threat (`Flee`)
	if (KeyLower.Contains(TEXT("flee")))
	{
		if (IsValid(AgentComp))
		{
			AgentComp->ReleaseActiveSmartObjectClaim();
			if (AgentComp->GetReplicatedPosture() != EEGA_NPCPosture::Standing) AgentComp->SetAuthoritativePosture(EEGA_NPCPosture::Standing);
		}
		AActor* Threat = IsValid(AgentComp) ? AgentComp->GetThreatActor() : nullptr;
		FVector AwayDir = IsValid(Threat)
			? (PawnLocation - Threat->GetActorLocation()).GetSafeNormal2D()
			: -PawnActor->GetActorForwardVector().GetSafeNormal2D();
		if (AwayDir.IsNearlyZero()) AwayDir = FVector::ForwardVector;

		const float FleeDist = FMath::Max(200.0f, InOutData.FleeDistanceCm);
		FVector RetreatLoc = PawnLocation + AwayDir * FleeDist;
		if (UNavigationSystemV1* NavSys = UNavigationSystemV1::GetCurrent(World))
		{
			FNavLocation NavLoc;
			if (NavSys->ProjectPointToNavigation(RetreatLoc, NavLoc, FVector(450.0f, 450.0f, 500.0f)))
			{
				RetreatLoc = NavLoc.Location;
			}
			else if (NavSys->GetRandomReachablePointInRadius(PawnLocation + AwayDir * (FleeDist * 0.5f), FleeDist * 0.5f, NavLoc))
			{
				RetreatLoc = NavLoc.Location;
			}
		}

		InOutData.ResolvedTargetActor = nullptr;
		InOutData.ResolvedTargetLocation = RetreatLoc;
		InOutData.bFoundTarget = true;
		return EStateTreeRunStatus::Succeeded;
	}

	// 2. Assigned SmartObject Workstation Lookup (`WorkStation`)
	if (KeyLower.Contains(TEXT("station")) || KeyLower.Contains(TEXT("work")))
	{
		if (IsValid(AgentComp))
		{
			if (AActor* AssignedStation = AgentComp->GetAssignedWorkStationActor(); IsValid(AssignedStation))
			{
				// Release any residual SmartObject claim / non-Standing posture before StateTree MoveTo accelerates!
				AgentComp->ReleaseActiveSmartObjectClaim();
				if (AgentComp->GetReplicatedPosture() != EEGA_NPCPosture::Standing)
				{
					AgentComp->SetAuthoritativePosture(EEGA_NPCPosture::Standing);
				}

				FVector StationLoc = AssignedStation->GetActorLocation();
				if (const IEGA_SmartObjectStationPort* StationPort = EGA_StateTreeTaskInternal::FindStationPort(AssignedStation))
				{
					const FTransform WorkTx = StationPort->GetStationWorkTransform();
					if (!WorkTx.GetLocation().IsNearlyZero()) StationLoc = WorkTx.GetLocation();
				}
				else if (const UEGA_SmartObjectAffordanceComponent* Affordance = AssignedStation->FindComponentByClass<UEGA_SmartObjectAffordanceComponent>())
				{
					const FVector ApproachLoc = Affordance->GetInteractionApproachLocation(PawnActor);
					if (!ApproachLoc.IsNearlyZero()) StationLoc = ApproachLoc;
				}
				InOutData.ResolvedTargetActor = AssignedStation;
				InOutData.ResolvedTargetLocation = EGA_StateTreeTaskInternal::ProjectLocationOntoNavMesh(World, StationLoc);
				InOutData.bFoundTarget = true;
				return EStateTreeRunStatus::Succeeded;
			}
		}
		return EStateTreeRunStatus::Failed;
	}

	return EStateTreeRunStatus::Failed;
}

EStateTreeRunStatus FEGA_StateTreeTask_ResolveIntentTarget::EnterState(
	FStateTreeExecutionContext& Context,
	const FStateTreeTransitionResult& /*Transition*/) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	AActor* PawnActor = EGA_StateTreeTaskInternal::ResolveOwnerOrContextActor(Context, InstanceData.Actor);
	EGA_StateTreeTaskInternal::SyncActiveStateNameToAgent(Context, PawnActor);
	return ResolveForActor(PawnActor, InstanceData);
}

FEGA_StateTreeTask_WorkSmartObjectStation::FEGA_StateTreeTask_WorkSmartObjectStation()
{
	bShouldCallTick = true;
}

bool FEGA_StateTreeTask_WorkSmartObjectStation::EnterStationForActor(
	AActor* PawnActor,
	FEGA_StateTreeTask_WorkSmartObjectStationInstanceData& InOutData)
{
	InOutData.OccupiedStationActor = nullptr;
	InOutData.bIsOccupyingStation = false;
	InOutData.ElapsedWorkSeconds = 0.0f;

	if (!IsValid(PawnActor)) return false;
	UWorld* World = PawnActor->GetWorld();
	if (!World) return false;

	UEGA_AgentComponent* AgentComp = PawnActor->FindComponentByClass<UEGA_AgentComponent>();
	if (IsValid(AgentComp) && !AgentComp->HasAgentAuthority()) return false;

	AActor* ChosenStation = InOutData.StationActor;
	if (!IsValid(ChosenStation) && IsValid(AgentComp))
	{
		ChosenStation = AgentComp->GetAssignedWorkStationActor();
	}
	if (!IsValid(ChosenStation))
	{
		float BestDistSq = MAX_flt;
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			AActor* Candidate = *It;
			if (!IsValid(Candidate) || Candidate == PawnActor) continue;

			const IEGA_SmartObjectStationPort* StationPort = EGA_StateTreeTaskInternal::FindStationPort(Candidate);
			if (!StationPort || StationPort->IsStationOccupied()) continue;
			if (!InOutData.PreferredStationId.IsNone() && StationPort->GetStationAnchorId() != InOutData.PreferredStationId) continue;

			const float DistSq = FVector::DistSquared(PawnActor->GetActorLocation(), Candidate->GetActorLocation());
			if (DistSq < BestDistSq)
			{
				BestDistSq = DistSq;
				ChosenStation = Candidate;
			}
		}
	}

	if (!IsValid(ChosenStation)) return false;

	IEGA_SmartObjectStationPort* StationPort = EGA_StateTreeTaskInternal::FindStationPort(ChosenStation);
	if (StationPort)
	{
		const FTransform WorkTx = StationPort->GetStationWorkTransform();
		const FVector WorkLoc = !WorkTx.GetLocation().IsNearlyZero() ? WorkTx.GetLocation() : ChosenStation->GetActorLocation();
		if (InOutData.MaxOccupyDistanceCm > 0.0f)
		{
			const float DistToWork = FVector::Dist2D(PawnActor->GetActorLocation(), WorkLoc);
			const float DistToStation = FVector::Dist2D(PawnActor->GetActorLocation(), ChosenStation->GetActorLocation());
			if (FMath::Min(DistToWork, DistToStation) > InOutData.MaxOccupyDistanceCm) return false;
		}

		// Zero residual velocity BEFORE entering stationary work posture so zero posture_while_moving frames fire!
		EGA_StateTreeTaskInternal::StopActorMovementImmediately(PawnActor);

		// Refactor 2: Enter transient physical work posture (decoupled from permanent Job/Shift release)
		if (!StationPort->BeginWorkPostureAtStation(PawnActor)) return false;

		InOutData.OccupiedStationActor = ChosenStation;
		InOutData.bIsOccupyingStation = true;

		if (FVector::DistSquared(PawnActor->GetActorLocation(), WorkLoc) <= FMath::Square(300.0f))
		{
			FRotator FacingRot = WorkTx.Rotator();
			FacingRot.Pitch = 0.0f;
			FacingRot.Roll = 0.0f;
			PawnActor->SetActorRotation(FacingRot);
		}

		if (IsValid(AgentComp))
		{
			const FGameplayTag StationSkill = StationPort->GetStationSkillTag();
			if (StationSkill == EGA_Tags::Skill_Bartender)
			{
				AgentComp->ApplyAuthoritativeEmbodimentState(
					EEGA_FaceEmotion::Neutral,
					EEGA_MicroLeakEmotion::None,
					EEGA_GestureIntent::WipeCounter,
					NAME_None);
			}
		}
		return true;
	}

	// MicroTown SmartProp fallback: support assigned workstations backed by UEGA_SmartObjectAffordanceComponent.
	UEGA_SmartObjectAffordanceComponent* Affordance = ChosenStation->FindComponentByClass<UEGA_SmartObjectAffordanceComponent>();
	if (!IsValid(Affordance) || !IsValid(AgentComp)) return false;

	const FVector ApproachLoc = Affordance->GetInteractionApproachLocation(PawnActor);
	if (InOutData.MaxOccupyDistanceCm > 0.0f)
	{
		const float DistToApproach = FVector::Dist2D(PawnActor->GetActorLocation(), ApproachLoc);
		const float DistToStation = FVector::Dist2D(PawnActor->GetActorLocation(), ChosenStation->GetActorLocation());
		if (FMath::Min(DistToApproach, DistToStation) > InOutData.MaxOccupyDistanceCm) return false;
	}

	FName PreferredAction = FName(TEXT("work"));
	if (!Affordance->SupportedActions.Contains(PreferredAction))
	{
		if (Affordance->SupportedActions.Contains(FName(TEXT("cook")))) PreferredAction = FName(TEXT("cook"));
		else if (Affordance->SupportedActions.Contains(FName(TEXT("sit")))) PreferredAction = FName(TEXT("sit"));
		else if (Affordance->SupportedActions.Contains(FName(TEXT("use")))) PreferredAction = FName(TEXT("use"));
		else if (!Affordance->SupportedActions.IsEmpty()) PreferredAction = Affordance->SupportedActions[0];
	}

	FSmartObjectClaimHandle ClaimHandle;
	FTransform SlotTransform = FTransform::Identity;
	FString FailureReason;
	if (!Affordance->TryClaimAndOccupySlot(PawnActor, PreferredAction, ClaimHandle, SlotTransform, FailureReason)) return false;

	// Halt AI pathing and residual horizontal velocity BEFORE teleport-aligning and locking stationary posture!
	EGA_StateTreeTaskInternal::StopActorMovementImmediately(PawnActor);

	if (Affordance->bRequireSmartObjectSlotClaim)
	{
		FVector AlignLoc = SlotTransform.GetLocation();
		AlignLoc.Z = PawnActor->GetActorLocation().Z;
		const FRotator AlignRot(0.0f, SlotTransform.GetRotation().Rotator().Yaw, 0.0f);
		PawnActor->SetActorLocationAndRotation(AlignLoc, AlignRot, false, nullptr, ETeleportType::TeleportPhysics);
		EGA_StateTreeTaskInternal::StopActorMovementImmediately(PawnActor);
		AgentComp->BindActiveSmartObjectClaim(Affordance, ClaimHandle, Affordance->TargetPosture);
	}
	else
	{
		AgentComp->SetAuthoritativePosture(Affordance->TargetPosture);
	}

	InOutData.OccupiedStationActor = ChosenStation;
	InOutData.bIsOccupyingStation = true;
	if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(PawnActor))
	{
		TelemetrySub->EmitGameplayDecisionEvent(
			AgentComp->ResolveEffectiveNPCId(),
			TEXT("workstation_enter"),
			PreferredAction.ToString(),
			Affordance->GetInteractablePortId().ToString(),
			TEXT("StateTree_WorkAtAssignedStation_Affordance"));
	}
	return true;
}

void FEGA_StateTreeTask_WorkSmartObjectStation::ExitStationForActor(
	AActor* PawnActor,
	FEGA_StateTreeTask_WorkSmartObjectStationInstanceData& InOutData)
{
	if (IsValid(InOutData.OccupiedStationActor))
	{
		if (IEGA_SmartObjectStationPort* StationPort = EGA_StateTreeTaskInternal::FindStationPort(InOutData.OccupiedStationActor))
		{
			// Refactor 2: Release physical counter posture ONLY — never unmount Job/Shift skills on transient interrupt!
			StationPort->EndWorkPostureAtStation(PawnActor);
		}
		else if (UEGA_AgentComponent* AgentComp = IsValid(PawnActor) ? PawnActor->FindComponentByClass<UEGA_AgentComponent>() : nullptr)
		{
			AgentComp->ReleaseActiveSmartObjectClaim();
		}
	}
	InOutData.OccupiedStationActor = nullptr;
	InOutData.bIsOccupyingStation = false;
	InOutData.ElapsedWorkSeconds = 0.0f;
}

EStateTreeRunStatus FEGA_StateTreeTask_WorkSmartObjectStation::EnterState(
	FStateTreeExecutionContext& Context,
	const FStateTreeTransitionResult& /*Transition*/) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	AActor* PawnActor = EGA_StateTreeTaskInternal::ResolveOwnerOrContextActor(Context, InstanceData.Actor);
	EGA_StateTreeTaskInternal::SyncActiveStateNameToAgent(Context, PawnActor);

	if (!EnterStationForActor(PawnActor, InstanceData)) return EStateTreeRunStatus::Failed;
	return InstanceData.bCompleteImmediately ? EStateTreeRunStatus::Succeeded : EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FEGA_StateTreeTask_WorkSmartObjectStation::Tick(
	FStateTreeExecutionContext& Context,
	const float DeltaTime) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	if (!InstanceData.bIsOccupyingStation) return EStateTreeRunStatus::Failed;

	if (InstanceData.WorkDurationSeconds > 0.0f)
	{
		InstanceData.ElapsedWorkSeconds += FMath::Max(0.0f, DeltaTime);
		if (InstanceData.ElapsedWorkSeconds >= InstanceData.WorkDurationSeconds) return EStateTreeRunStatus::Succeeded;
	}
	return EStateTreeRunStatus::Running;
}

void FEGA_StateTreeTask_WorkSmartObjectStation::ExitState(
	FStateTreeExecutionContext& Context,
	const FStateTreeTransitionResult& /*Transition*/) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	AActor* PawnActor = EGA_StateTreeTaskInternal::ResolveOwnerOrContextActor(Context, InstanceData.Actor);
	ExitStationForActor(PawnActor, InstanceData);
}

FEGA_StateTreeTask_ExecuteSocialOrCombatAction::FEGA_StateTreeTask_ExecuteSocialOrCombatAction()
{
	bShouldCallTick = false;
}

EStateTreeRunStatus FEGA_StateTreeTask_ExecuteSocialOrCombatAction::ExecuteForActor(
	AActor* PawnActor,
	FEGA_StateTreeTask_ExecuteSocialOrCombatActionInstanceData& InOutData)
{
	InOutData.ExecutedActionSummary.Reset();
	InOutData.bActionSucceeded = false;

	if (!IsValid(PawnActor)) return EStateTreeRunStatus::Failed;

	UEGA_AgentComponent* AgentComp = PawnActor->FindComponentByClass<UEGA_AgentComponent>();
	if (!IsValid(AgentComp) || !AgentComp->HasAgentAuthority()) return EStateTreeRunStatus::Failed;

	const FName TargetSubjectKey = !AgentComp->GetActiveDialogueSubjectKey().IsNone()
		? AgentComp->GetActiveDialogueSubjectKey()
		: (!AgentComp->GetLastPerceivedThreatSubjectKey().IsNone()
			? AgentComp->GetLastPerceivedThreatSubjectKey()
			: AgentComp->GetReplicatedEmbodiment().ActiveTargetSubjectKey);

	switch (InOutData.ActionMode)
	{
	case EEGA_SocialOrCombatActionMode::FleeFromThreat:
		AgentComp->ActiveStateTags.AddTag(EGA_Tags::State_Panicked);
		AgentComp->ApplyAuthoritativeEmbodimentState(
			EEGA_FaceEmotion::Fear,
			EEGA_MicroLeakEmotion::Panic,
			EEGA_GestureIntent::StepBack,
			TargetSubjectKey);
		InOutData.ExecutedActionSummary = TEXT("FleeFromThreat");
		break;

	case EEGA_SocialOrCombatActionMode::IgnorePlayerColdShoulder:
		AgentComp->ApplyAuthoritativeEmbodimentState(
			EEGA_FaceEmotion::Contempt,
			EEGA_MicroLeakEmotion::Contempt,
			EEGA_GestureIntent::CrossArms,
			TargetSubjectKey);
		InOutData.ExecutedActionSummary = TEXT("IgnorePlayerColdShoulder");
		break;
	}

	InOutData.bActionSucceeded = true;
	return EStateTreeRunStatus::Succeeded;
}

EStateTreeRunStatus FEGA_StateTreeTask_ExecuteSocialOrCombatAction::EnterState(
	FStateTreeExecutionContext& Context,
	const FStateTreeTransitionResult& /*Transition*/) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	AActor* PawnActor = EGA_StateTreeTaskInternal::ResolveOwnerOrContextActor(Context, InstanceData.Actor);
	EGA_StateTreeTaskInternal::SyncActiveStateNameToAgent(Context, PawnActor);
	return ExecuteForActor(PawnActor, InstanceData);
}

void FEGA_StateTreeTask_ExecuteSocialOrCombatAction::ExitState(
	FStateTreeExecutionContext& Context,
	const FStateTreeTransitionResult& /*Transition*/) const
{
	const FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	if (InstanceData.ActionMode != EEGA_SocialOrCombatActionMode::FleeFromThreat) return;

	AActor* PawnActor = EGA_StateTreeTaskInternal::ResolveOwnerOrContextActor(Context, InstanceData.Actor);
	if (UEGA_AgentComponent* AgentComp = IsValid(PawnActor) ? PawnActor->FindComponentByClass<UEGA_AgentComponent>() : nullptr)
	{
		AgentComp->ClearPanickedStateIfCalm();
	}
}

FEGA_StateTreeTask_SetFocusAndStop::FEGA_StateTreeTask_SetFocusAndStop()
{
	bShouldCallTick = false;
}

EStateTreeRunStatus FEGA_StateTreeTask_SetFocusAndStop::EnterState(
	FStateTreeExecutionContext& Context,
	const FStateTreeTransitionResult& /*Transition*/) const
{
	const FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	AActor* PawnActor = EGA_StateTreeTaskInternal::ResolveOwnerOrContextActor(Context, InstanceData.Actor);
	EGA_StateTreeTaskInternal::SyncActiveStateNameToAgent(Context, PawnActor);
	AAIController* AIC = EGA_StateTreeTaskInternal::ResolveAIControllerFromContextOrActor(Context, PawnActor);

	if (IsValid(AIC) && InstanceData.bStopMovement)
	{
		AIC->StopMovement();
	}

	AActor* ResolvedFocus = InstanceData.FocusTargetActor;
	UEGA_AgentComponent* AgentComp = IsValid(PawnActor) ? PawnActor->FindComponentByClass<UEGA_AgentComponent>() : nullptr;
	if (!IsValid(ResolvedFocus) && InstanceData.bAutoResolveFocusTarget && IsValid(AgentComp))
	{
		ResolvedFocus = AgentComp->GetCurrentSubjectTargetActor();
		if (!IsValid(ResolvedFocus) && AgentComp->IsInPeerDialogueSession())
		{
			if (const UEGA_HarnessWorldSubsystem* HarnessSub = UEGA_HarnessWorldSubsystem::Get(PawnActor); IsValid(HarnessSub))
			{
				ResolvedFocus = HarnessSub->GetActivePeerDialoguePartner(AgentComp->ResolveEffectiveNPCId());
			}
		}
	}

	if (IsValid(ResolvedFocus))
	{
		if (IsValid(AIC))
		{
			AIC->SetFocus(ResolvedFocus, EAIFocusPriority::Gameplay);
		}
		if (IsValid(AgentComp) && AgentComp->HasAgentAuthority())
		{
			AgentComp->SetCurrentSubjectTargetActor(ResolvedFocus);
		}
	}

	return InstanceData.bFinishImmediately ? EStateTreeRunStatus::Succeeded : EStateTreeRunStatus::Running;
}

void FEGA_StateTreeTask_SetFocusAndStop::ExitState(
	FStateTreeExecutionContext& Context,
	const FStateTreeTransitionResult& /*Transition*/) const
{
	const FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	if (!InstanceData.bClearFocusOnExit) return;

	AActor* PawnActor = EGA_StateTreeTaskInternal::ResolveOwnerOrContextActor(Context, InstanceData.Actor);
	if (AAIController* AIC = EGA_StateTreeTaskInternal::ResolveAIControllerFromContextOrActor(Context, PawnActor))
	{
		AIC->ClearFocus(EAIFocusPriority::Gameplay);
	}
}

FEGA_StateTreeTask_WaitDuration::FEGA_StateTreeTask_WaitDuration()
{
	bShouldCallTick = true;
}

EStateTreeRunStatus FEGA_StateTreeTask_WaitDuration::EnterState(
	FStateTreeExecutionContext& Context,
	const FStateTreeTransitionResult& /*Transition*/) const
{
	AActor* PawnActor = EGA_StateTreeTaskInternal::ResolveOwnerOrContextActor(Context, nullptr);
	EGA_StateTreeTaskInternal::SyncActiveStateNameToAgent(Context, PawnActor);
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	const float Jitter = (InstanceData.RandomDeviationSeconds > 0.0f)
		? FMath::FRandRange(-InstanceData.RandomDeviationSeconds, InstanceData.RandomDeviationSeconds)
		: 0.0f;
	InstanceData.RemainingSeconds = FMath::Max(0.0f, InstanceData.DurationSeconds + Jitter);
	return (InstanceData.RemainingSeconds <= 0.0f) ? EStateTreeRunStatus::Succeeded : EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FEGA_StateTreeTask_WaitDuration::Tick(
	FStateTreeExecutionContext& Context,
	const float DeltaTime) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	InstanceData.RemainingSeconds -= FMath::Max(0.0f, DeltaTime);
	return (InstanceData.RemainingSeconds <= 0.0f) ? EStateTreeRunStatus::Succeeded : EStateTreeRunStatus::Running;
}

// ================================================================================================
// 4. Thin-Spine HTN-lite Action Queue Tasks & Native UE 5.9 Utility Considerations (Refactors 1, 3, 4)
// ================================================================================================

namespace EGA_ActionQueueExecInternal
{
	static AActor* FindSmartObjectAffordanceActor(
		UWorld* World,
		const AActor* RequestingActor,
		FGameplayTag PortTag,
		FName ObjectId,
		float SearchRadiusCm,
		FVector& OutApproachLoc)
	{
		OutApproachLoc = FVector::ZeroVector;
		if (!World || !IsValid(RequestingActor)) return nullptr;

		const FVector OriginLoc = RequestingActor->GetActorLocation();
		const float MaxDistSq = FMath::Square(FMath::Max(100.0f, SearchRadiusCm));
		const FString WantedLower = ObjectId.IsNone() ? FString() : ObjectId.ToString().TrimStartAndEnd().ToLower();

		AActor* BestActor = nullptr;
		float BestScore = -1.0f;

		for (TActorIterator<AActor> It(World); It; ++It)
		{
			AActor* Candidate = *It;
			if (!IsValid(Candidate) || Candidate == RequestingActor) continue;

			const UEGA_SmartObjectAffordanceComponent* Affordance =
				Candidate->FindComponentByClass<UEGA_SmartObjectAffordanceComponent>();
			if (!IsValid(Affordance)) continue;

			const float DistSq = FVector::DistSquared(OriginLoc, Candidate->GetActorLocation());
			if (DistSq > MaxDistSq) continue;

			const FString PortIdLower = Affordance->GetInteractablePortId().ToString().ToLower();
			const FString DisplayLower = Affordance->DisplayName.ToString().ToLower();
			const FString ActorLower = Candidate->GetName().ToLower();

			float MatchBonus = 0.0f;
			if (!WantedLower.IsEmpty())
			{
				if (PortIdLower == WantedLower || DisplayLower == WantedLower || ActorLower == WantedLower)
				{
					MatchBonus = 10000.0f;
				}
				else if (PortIdLower.Contains(WantedLower) || WantedLower.Contains(PortIdLower)
					|| (!DisplayLower.IsEmpty() && (DisplayLower.Contains(WantedLower) || WantedLower.Contains(DisplayLower))))
				{
					MatchBonus = 5000.0f;
				}
				else
				{
					continue;
				}
			}
			else if (PortTag.IsValid() && PortTag != EGA_Tags::Interactable_Root)
			{
				if (!Affordance->InteractableTag.MatchesTag(PortTag)) continue;
				MatchBonus = 2000.0f;
			}
			else
			{
				MatchBonus = 1000.0f;
			}

			// When searching by category tag (no explicit ObjectId), softly prefer objects usable right now.
			FString DummyReason;
			if (WantedLower.IsEmpty() && Affordance->CanActorUseSmartObject(RequestingActor, NAME_None, DummyReason))
			{
				MatchBonus += 500.0f;
			}

			const float DistMeters = FMath::Sqrt(DistSq) / 100.0f;
			const float Score = MatchBonus - DistMeters;
			if (Score > BestScore)
			{
				BestScore = Score;
				BestActor = Candidate;
				OutApproachLoc = Affordance->GetInteractionApproachLocation(RequestingActor);
			}
		}

		return BestActor;
	}

	static AActor* FindNamedPeerNPCActor(
		UWorld* World,
		const AActor* SelfActor,
		FName WantedPeerId,
		float SearchRadiusCm)
	{
		if (!World || !IsValid(SelfActor) || WantedPeerId.IsNone()) return nullptr;

		const FVector OriginLoc = SelfActor->GetActorLocation();
		const float MaxDistSq = FMath::Square(FMath::Max(100.0f, SearchRadiusCm));
		const FString WantedLower = WantedPeerId.ToString().TrimStartAndEnd().ToLower();

		AActor* BestActor = nullptr;
		float BestScore = -1.0f;

		for (TActorIterator<AActor> It(World); It; ++It)
		{
			AActor* Candidate = *It;
			if (!IsValid(Candidate) || Candidate == SelfActor) continue;

			const UEGA_AgentComponent* PeerAgent = Candidate->FindComponentByClass<UEGA_AgentComponent>();
			if (!IsValid(PeerAgent)) continue;

			const float DistSq = FVector::DistSquared(OriginLoc, Candidate->GetActorLocation());
			if (DistSq > MaxDistSq) continue;

			const FString PeerIdLower = PeerAgent->ResolveEffectiveNPCId().ToString().ToLower();
			const FString CardDisplayLower = IsValid(PeerAgent->CharacterCard)
				? PeerAgent->CharacterCard->DisplayName.ToString().ToLower()
				: FString();
			const FString ActorNameLower = Candidate->GetName().ToLower();

			float Bonus = 0.0f;
			if (PeerIdLower == WantedLower || (!CardDisplayLower.IsEmpty() && CardDisplayLower == WantedLower) || ActorNameLower == WantedLower)
			{
				Bonus = 10000.0f;
			}
			else if (PeerIdLower.Contains(WantedLower) || WantedLower.Contains(PeerIdLower)
				|| (!CardDisplayLower.IsEmpty() && (CardDisplayLower.Contains(WantedLower) || WantedLower.Contains(CardDisplayLower))))
			{
				Bonus = 5000.0f;
			}
			else
			{
				continue;
			}

			const float Score = Bonus - (FMath::Sqrt(DistSq) / 100.0f);
			if (Score > BestScore)
			{
				BestScore = Score;
				BestActor = Candidate;
			}
		}

		return BestActor;
	}

	static bool ResolveStepTarget(
		UWorld* World,
		AActor* PawnActor,
		UEGA_AgentComponent* AgentComp,
		const FEGA_ActionStep& Step,
		FEGA_QueuedActionPlan& InOutPlan)
	{
		if (!World || !IsValid(PawnActor) || !IsValid(AgentComp)) return false;

		const FVector PawnLoc = PawnActor->GetActorLocation();
		AActor* FoundActor = nullptr;
		FVector FoundLocation = FVector::ZeroVector;
		bool bResolved = false;

		switch (Step.TargetSelector)
		{
		case EEGA_ActionTargetSelector::InteractablePortTag:
			{
				FVector ApproachLoc = FVector::ZeroVector;
				FoundActor = EGA_StateTreeTaskInternal::FindBestWorldInteractableByPortTag(
					World,
					PawnActor,
					Step.TargetPortTag,
					Step.TargetActorId,
					Step.SearchRadiusCm,
					ApproachLoc);
				if (IsValid(FoundActor))
				{
					FoundLocation = EGA_StateTreeTaskInternal::ProjectLocationOntoNavMesh(World, ApproachLoc);
					bResolved = true;
				}
				break;
			}

		case EEGA_ActionTargetSelector::AssignedWorkStation:
			{
				FoundActor = AgentComp->GetAssignedWorkStationActor();
				if (IsValid(FoundActor))
				{
					FVector StationLoc = FoundActor->GetActorLocation();
					if (const IEGA_SmartObjectStationPort* StationPort = EGA_StateTreeTaskInternal::FindStationPort(FoundActor))
					{
						const FTransform WorkTx = StationPort->GetStationWorkTransform();
						if (!WorkTx.GetLocation().IsNearlyZero()) StationLoc = WorkTx.GetLocation();
					}
					FoundLocation = EGA_StateTreeTaskInternal::ProjectLocationOntoNavMesh(World, StationLoc);
					bResolved = true;
				}
				break;
			}

		case EEGA_ActionTargetSelector::InterlocutorOrSubject:
			{
				FoundActor = AgentComp->GetCurrentSubjectTargetActor();
				if (IsValid(FoundActor))
				{
					FoundLocation = EGA_StateTreeTaskInternal::ProjectLocationOntoNavMesh(World, FoundActor->GetActorLocation());
					bResolved = true;
				}
				break;
			}

		case EEGA_ActionTargetSelector::NearestGuard:
			{
				const FName PreferredId = !Step.TargetActorId.IsNone() ? Step.TargetActorId : InOutPlan.ItemOrTargetId;
				FoundActor = EGA_StateTreeTaskInternal::ResolveBestGuardActor(
					World,
					PawnActor,
					nullptr,
					PreferredId,
					Step.SearchRadiusCm,
					/*bAllowStaticFallback=*/true);
				if (IsValid(FoundActor))
				{
					FoundLocation = EGA_StateTreeTaskInternal::ProjectLocationOntoNavMesh(World, FoundActor->GetActorLocation());
					bResolved = true;
				}
				break;
			}

		case EEGA_ActionTargetSelector::ThreatActor:
			{
				FoundActor = AgentComp->GetThreatActor();
				if (IsValid(FoundActor))
				{
					FoundLocation = EGA_StateTreeTaskInternal::ProjectLocationOntoNavMesh(World, FoundActor->GetActorLocation());
					bResolved = true;
				}
				break;
			}

		case EEGA_ActionTargetSelector::FleeAwayFromThreat:
			{
				AActor* Threat = AgentComp->GetThreatActor();
				FVector AwayDir = IsValid(Threat)
					? (PawnLoc - Threat->GetActorLocation()).GetSafeNormal2D()
					: -PawnActor->GetActorForwardVector().GetSafeNormal2D();
				if (AwayDir.IsNearlyZero()) AwayDir = FVector::ForwardVector;

				const float FleeDist = FMath::Max(200.0f, Step.FleeDistanceCm);
				FVector RetreatLoc = PawnLoc + AwayDir * FleeDist;
				if (UNavigationSystemV1* NavSys = UNavigationSystemV1::GetCurrent(World))
				{
					FNavLocation NavLoc;
					if (NavSys->ProjectPointToNavigation(RetreatLoc, NavLoc, FVector(450.0f, 450.0f, 500.0f)))
					{
						RetreatLoc = NavLoc.Location;
					}
					else if (NavSys->GetRandomReachablePointInRadius(PawnLoc + AwayDir * (FleeDist * 0.5f), FleeDist * 0.5f, NavLoc))
					{
						RetreatLoc = NavLoc.Location;
					}
				}
				FoundLocation = RetreatLoc;
				bResolved = true;
				break;
			}

		case EEGA_ActionTargetSelector::LocationAnchorTag:
			{
				const float MaxDistSq = FMath::Square(FMath::Max(100.0f, Step.SearchRadiusCm));
				float BestDistSq = MaxDistSq;
				const FName KeyFilter = !Step.TargetActorId.IsNone() ? Step.TargetActorId : InOutPlan.ItemOrTargetId;

				for (TActorIterator<AActor> It(World); It; ++It)
				{
					AActor* Candidate = *It;
					if (!IsValid(Candidate) || Candidate == PawnActor) continue;
					if (!EGA_StateTreeTaskInternal::DoesActorMatchTagOrKey(Candidate, Step.TargetLocationTag, KeyFilter)) continue;

					const float DistSq = FVector::DistSquared(PawnLoc, Candidate->GetActorLocation());
					if (DistSq < BestDistSq)
					{
						BestDistSq = DistSq;
						FoundActor = Candidate;
					}
				}
				if (IsValid(FoundActor))
				{
					FoundLocation = EGA_StateTreeTaskInternal::ProjectLocationOntoNavMesh(World, FoundActor->GetActorLocation());
					bResolved = true;
				}
				break;
			}

		case EEGA_ActionTargetSelector::GossipPeerNPC:
			{
				FoundActor = EGA_StateTreeTaskInternal::FindBestGossipPeerActor(
					World,
					PawnActor,
					AgentComp,
					60.0f,
					Step.SearchRadiusCm);
				if (IsValid(FoundActor))
				{
					FoundLocation = EGA_StateTreeTaskInternal::ProjectLocationOntoNavMesh(World, FoundActor->GetActorLocation());
					bResolved = true;
				}
				break;
			}

		case EEGA_ActionTargetSelector::SmartObjectByIdOrTag:
			{
				const FName WantedId = !Step.TargetActorId.IsNone() ? Step.TargetActorId : InOutPlan.ItemOrTargetId;
				FVector ApproachLoc = FVector::ZeroVector;
				FoundActor = FindSmartObjectAffordanceActor(
					World,
					PawnActor,
					Step.TargetPortTag,
					WantedId,
					Step.SearchRadiusCm,
					ApproachLoc);
				if (!IsValid(FoundActor) && Step.TargetPortTag.IsValid())
				{
					FoundActor = EGA_StateTreeTaskInternal::FindBestWorldInteractableByPortTag(
						World,
						PawnActor,
						Step.TargetPortTag,
						WantedId,
						Step.SearchRadiusCm,
						ApproachLoc);
				}
				if (IsValid(FoundActor))
				{
					FoundLocation = EGA_StateTreeTaskInternal::ProjectLocationOntoNavMesh(
						World,
						!ApproachLoc.IsNearlyZero() ? ApproachLoc : FoundActor->GetActorLocation());
					bResolved = true;
				}
				break;
			}

		case EEGA_ActionTargetSelector::NamedActorOrLocation:
			{
				const FName KeyFilter = !Step.TargetActorId.IsNone() ? Step.TargetActorId : InOutPlan.ItemOrTargetId;
				const FString KeyLower = KeyFilter.IsNone() ? FString() : KeyFilter.ToString().TrimStartAndEnd().ToLower();

				if (KeyLower == TEXT("player")
					|| KeyLower.StartsWith(TEXT("player_"))
					|| KeyLower.Contains(TEXT("playerstate"))
					|| KeyLower.Contains(TEXT("玩家"))
					|| KeyLower == TEXT("interlocutor"))
				{
					// First try matching exact player pawn by PlayerState name for multiplayer accuracy.
					for (TActorIterator<APawn> It(World); It; ++It)
					{
						APawn* CandidatePawn = *It;
						if (!IsValid(CandidatePawn) || !CandidatePawn->IsPlayerControlled()) continue;
						if (const APlayerState* PS = CandidatePawn->GetPlayerState();
							IsValid(PS) && PS->GetName().Equals(KeyLower, ESearchCase::IgnoreCase))
						{
							FoundActor = CandidatePawn;
							break;
						}
					}
					if (!IsValid(FoundActor))
					{
						FoundActor = AgentComp->GetCurrentSubjectTargetActor();
					}
					if (!IsValid(FoundActor))
					{
						if (const APlayerController* PC = World->GetFirstPlayerController())
						{
							FoundActor = PC->GetPawn();
						}
					}
					if (!IsValid(FoundActor))
					{
						for (TActorIterator<APawn> It(World); It; ++It)
						{
							if (APawn* CandidatePawn = *It; IsValid(CandidatePawn) && CandidatePawn->IsPlayerControlled())
							{
								FoundActor = CandidatePawn;
								break;
							}
						}
					}
					if (IsValid(FoundActor))
					{
						FoundLocation = EGA_StateTreeTaskInternal::ProjectLocationOntoNavMesh(World, FoundActor->GetActorLocation());
						bResolved = true;
						break;
					}
				}

				if (!KeyFilter.IsNone())
				{
					FVector ApproachLoc = FVector::ZeroVector;
					FoundActor = FindSmartObjectAffordanceActor(
						World,
						PawnActor,
						FGameplayTag(),
						KeyFilter,
						Step.SearchRadiusCm,
						ApproachLoc);
					if (IsValid(FoundActor))
					{
						FoundLocation = EGA_StateTreeTaskInternal::ProjectLocationOntoNavMesh(
							World,
							!ApproachLoc.IsNearlyZero() ? ApproachLoc : FoundActor->GetActorLocation());
						bResolved = true;
						break;
					}

					FoundActor = FindNamedPeerNPCActor(World, PawnActor, KeyFilter, Step.SearchRadiusCm);
					if (IsValid(FoundActor))
					{
						FoundLocation = EGA_StateTreeTaskInternal::ProjectLocationOntoNavMesh(World, FoundActor->GetActorLocation());
						bResolved = true;
						break;
					}
				}

				// Fallback to LocationAnchorTag or generic Actor name/tag search.
				const float MaxDistSq = FMath::Square(FMath::Max(100.0f, Step.SearchRadiusCm));
				float BestDistSq = MaxDistSq;
				for (TActorIterator<AActor> It(World); It; ++It)
				{
					AActor* Candidate = *It;
					if (!IsValid(Candidate) || Candidate == PawnActor) continue;
					if (!EGA_StateTreeTaskInternal::DoesActorMatchTagOrKey(Candidate, Step.TargetLocationTag, KeyFilter)) continue;

					const float DistSq = FVector::DistSquared(PawnLoc, Candidate->GetActorLocation());
					if (DistSq < BestDistSq)
					{
						BestDistSq = DistSq;
						FoundActor = Candidate;
					}
				}
				if (IsValid(FoundActor))
				{
					FoundLocation = EGA_StateTreeTaskInternal::ProjectLocationOntoNavMesh(World, FoundActor->GetActorLocation());
					bResolved = true;
				}
				break;
			}

		case EEGA_ActionTargetSelector::None:
		default:
			break;
		}

		if (bResolved)
		{
			InOutPlan.ResolvedTargetActor = FoundActor;
			InOutPlan.ResolvedTargetLocation = FoundLocation;
			InOutPlan.bHasResolvedTargetLocation = true;
		}
		return bResolved;
	}

	static void AddMutualMoveIgnore(
		AActor* PawnActor,
		AActor* Blocker,
		FEGA_StateTreeTask_ExecuteActionQueueInstanceData& InstanceData)
	{
		if (!IsValid(PawnActor) || !IsValid(Blocker) || PawnActor == Blocker) return;

		if (APawn* SelfPawn = Cast<APawn>(PawnActor))
		{
			SelfPawn->MoveIgnoreActorAdd(Blocker);
		}
		else if (UPrimitiveComponent* SelfRootPrim = Cast<UPrimitiveComponent>(PawnActor->GetRootComponent()))
		{
			SelfRootPrim->IgnoreActorWhenMoving(Blocker, true);
		}

		if (APawn* BlockerPawn = Cast<APawn>(Blocker))
		{
			BlockerPawn->MoveIgnoreActorAdd(PawnActor);
		}
		else if (UPrimitiveComponent* BlockerRootPrim = Cast<UPrimitiveComponent>(Blocker->GetRootComponent()))
		{
			BlockerRootPrim->IgnoreActorWhenMoving(PawnActor, true);
		}

		const TWeakObjectPtr<AActor> WeakBlocker(Blocker);
		if (!InstanceData.TempIgnoredBlockingPawns.Contains(WeakBlocker))
		{
			InstanceData.TempIgnoredBlockingPawns.Add(WeakBlocker);
		}
	}

	static bool HasNearbyBlockingPawn(UWorld* World, const AActor* PawnActor, float RadiusCm)
	{
		if (!IsValid(World) || !IsValid(PawnActor)) return false;
		const FVector PawnLoc = PawnActor->GetActorLocation();
		const float SafeRadiusCm = FMath::Max(10.0f, RadiusCm);
		for (TActorIterator<APawn> It(World); It; ++It)
		{
			const APawn* Candidate = *It;
			if (!IsValid(Candidate) || Candidate == PawnActor) continue;
			const FVector CandLoc = Candidate->GetActorLocation();
			if (FMath::Abs(PawnLoc.Z - CandLoc.Z) > 180.0f) continue;
			if (FVector::Dist2D(PawnLoc, CandLoc) <= SafeRadiusCm) return true;
		}
		return false;
	}

	static int32 CollectAndIgnoreNearbyBlockingPawns(
		UWorld* World,
		AActor* PawnActor,
		float RadiusCm,
		FEGA_StateTreeTask_ExecuteActionQueueInstanceData& InstanceData)
	{
		if (!IsValid(World) || !IsValid(PawnActor)) return 0;
		const FVector PawnLoc = PawnActor->GetActorLocation();
		const float SafeRadiusCm = FMath::Max(10.0f, RadiusCm);
		int32 IgnoredCount = 0;
		for (TActorIterator<APawn> It(World); It; ++It)
		{
			APawn* Candidate = *It;
			if (!IsValid(Candidate) || Candidate == PawnActor) continue;
			const FVector CandLoc = Candidate->GetActorLocation();
			if (FMath::Abs(PawnLoc.Z - CandLoc.Z) > 180.0f) continue;
			if (FVector::Dist2D(PawnLoc, CandLoc) <= SafeRadiusCm)
			{
				AddMutualMoveIgnore(PawnActor, Candidate, InstanceData);
				++IgnoredCount;
			}
		}
		return IgnoredCount;
	}

	static void UpdateMoveStallTracker(
		const AActor* PawnActor,
		float DeltaTime,
		FEGA_StateTreeTask_ExecuteActionQueueInstanceData& InstanceData)
	{
		if (!IsValid(PawnActor)) return;
		const FVector CurLoc = PawnActor->GetActorLocation();
		if (InstanceData.MoveStallAnchorLoc.IsNearlyZero())
		{
			InstanceData.MoveStallAnchorLoc = CurLoc;
			InstanceData.MoveStallAccumSeconds = 0.0f;
			return;
		}
		if (FVector::Dist2D(CurLoc, InstanceData.MoveStallAnchorLoc) >= 25.0f)
		{
			InstanceData.MoveStallAnchorLoc = CurLoc;
			InstanceData.MoveStallAccumSeconds = 0.0f;
			return;
		}
		InstanceData.MoveStallAccumSeconds += FMath::Max(0.0f, DeltaTime);
	}

	static bool TryTriggerPawnBlockerMoveRetry(
		UWorld* World,
		AActor* PawnActor,
		AAIController* AIC,
		FEGA_StateTreeTask_ExecuteActionQueueInstanceData& InstanceData)
	{
		if (InstanceData.MoveBlockRetryCount >= 2 || !IsValid(PawnActor)) return false;
		CollectAndIgnoreNearbyBlockingPawns(World, PawnActor, 140.0f, InstanceData);
		if (IsValid(AIC)) AIC->StopMovement();
		++InstanceData.MoveBlockRetryCount;
		InstanceData.bStepMoveIssued = false;
		InstanceData.MoveStallAccumSeconds = 0.0f;
		InstanceData.MoveStallAnchorLoc = PawnActor->GetActorLocation();
		InstanceData.ActiveMoveElapsedSeconds = 0.0f;
		return true;
	}

	static bool TryLateralNavSidestepFallback(
		UWorld* World,
		AActor* PawnActor,
		AAIController* AIC,
		const FVector& GoalLoc,
		int32 RetryIndex)
	{
		if (!IsValid(World) || !IsValid(PawnActor) || !IsValid(AIC)) return false;
		UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
		if (!IsValid(NavSys)) return false;

		const FVector PawnLoc = PawnActor->GetActorLocation();
		FVector Forward2D = (GoalLoc - PawnLoc).GetSafeNormal2D();
		if (Forward2D.IsNearlyZero()) Forward2D = PawnActor->GetActorForwardVector().GetSafeNormal2D();
		if (Forward2D.IsNearlyZero()) Forward2D = FVector::ForwardVector;
		const FVector Side2D = FVector::CrossProduct(FVector::UpVector, Forward2D).GetSafeNormal2D();
		const float SideSign = (RetryIndex % 2 == 0) ? 1.0f : -1.0f;

		FNavLocation ProjectedNudge;
		bool bHaveNudge = NavSys->ProjectPointToNavigation(PawnLoc + Side2D * (115.0f * SideSign), ProjectedNudge, FVector(120.0f, 120.0f, 160.0f));
		if (!bHaveNudge)
		{
			bHaveNudge = NavSys->GetRandomReachablePointInRadius(PawnLoc, 160.0f, ProjectedNudge);
		}
		if (!bHaveNudge) return false;

		FAIMoveRequest NudgeReq;
		NudgeReq.SetGoalLocation(ProjectedNudge.Location);
		NudgeReq.SetAcceptanceRadius(35.0f);
		NudgeReq.SetAllowPartialPath(true);
		NudgeReq.SetUsePathfinding(true);
		NudgeReq.SetProjectGoalLocation(true);
		const FPathFollowingRequestResult NudgeRes = AIC->MoveTo(NudgeReq);
		return NudgeRes.Code == EPathFollowingRequestResult::RequestSuccessful;
	}

	static EStateTreeRunStatus HandlePlanStepFailure(
		AActor* PawnActor,
		AAIController* AIC,
		UEGA_AgentComponent* AgentComp,
		FEGA_QueuedActionPlan& FailedPlan,
		const FEGA_ActionStep& FailedStep,
		const FString& RawReason,
		FEGA_StateTreeTask_ExecuteActionQueueInstanceData& InstanceData)
	{
		FEGA_StateTreeTask_ExecuteActionQueue::ClearTemporaryIgnoredBlockingPawns(PawnActor, InstanceData);

		const FString EffectiveReason = !RawReason.TrimStartAndEnd().IsEmpty()
			? RawReason.TrimStartAndEnd()
			: (!FailedStep.FallbackFailureReason.TrimStartAndEnd().IsEmpty()
				? FailedStep.FallbackFailureReason.TrimStartAndEnd()
				: TEXT("ActionStepFailed"));
		const FString EffectiveAction = !FailedPlan.ActionName.TrimStartAndEnd().IsEmpty()
			? FailedPlan.ActionName.TrimStartAndEnd()
			: TEXT("ActionPlan");
		const bool bProactiveSpeak = FailedStep.bProactiveSpeakOnFailure || FailedPlan.bProactiveSpeakOnFailure;
		const bool bReturnToStation = FailedPlan.bReturnToWorkStationOnFailure;
		const bool bWasTomorrowGoal = (FailedPlan.Priority == EEGA_ActionPlanPriority::Normal_TomorrowGoal)
			|| FailedPlan.SourceGoalTag.IsValid();

		InstanceData.LastFailureReason = EffectiveReason;
		InstanceData.bPlanSucceeded = false;
		InstanceData.bStepMoveIssued = false;
		InstanceData.bStepWaitStarted = false;

		if (IsValid(AIC)) AIC->StopMovement();

		if (IsValid(AgentComp) && AgentComp->HasAgentAuthority())
		{
			AgentComp->SetLastPhysicalFailureDetails(EffectiveAction, EffectiveReason);
			const bool bShouldReportToDialogueDepthZero =
				bProactiveSpeak || FailedPlan.Priority == EEGA_ActionPlanPriority::High_MCP_Command;
			if (bProactiveSpeak)
			{
				AgentComp->TriggerProactiveActionFailureSpeak(EffectiveAction, EffectiveReason);
			}
			else if (bShouldReportToDialogueDepthZero)
			{
				AgentComp->ReportActionFailure(EffectiveAction, EffectiveReason);
			}
			if (bWasTomorrowGoal)
			{
				AgentComp->MarkTomorrowGoalRetryCooldown(
					EGA_StateTreeTaskInternal::QueryAuthoritativeWorldSeconds(PawnActor),
					5.0f);
			}
			if (!FailedPlan.LinkedTaskId.IsEmpty())
			{
				AgentComp->AdvanceOrFailTaskSubStep(FailedPlan.LinkedTaskId, FailedPlan.LinkedSubStepId, /*bSucceeded=*/false, EffectiveReason);
			}
			AgentComp->FailActiveActionPlan(EffectiveReason);
		}

		if (bReturnToStation && IsValid(PawnActor) && IsValid(AgentComp))
		{
			if (AActor* AssignedStation = AgentComp->GetAssignedWorkStationActor(); IsValid(AssignedStation))
			{
				// Enqueue a High_MCP_Command 2-step ReturnToStation plan so active dialogue does not
				// prematurely interrupt the physical walk back to the workstation before completing!
				FEGA_QueuedActionPlan ReturnPlan;
				ReturnPlan.PlanId = FGuid::NewGuid();
				ReturnPlan.Priority = EEGA_ActionPlanPriority::High_MCP_Command;
				ReturnPlan.ActionName = TEXT("ReturnToWorkStation");
				ReturnPlan.InventoryCommitTiming = EEGA_InventoryCommitTiming::None;
				ReturnPlan.bReturnToWorkStationOnFailure = false;
				ReturnPlan.bProactiveSpeakOnFailure = false;
				ReturnPlan.Steps = {
					FEGA_ActionPlanBuilder::MakeResolveStep(
						EEGA_ActionTargetSelector::AssignedWorkStation,
						FGameplayTag(),
						FGameplayTag(),
						NAME_None,
						6000.0f,
						1100.0f,
						/*bOptional=*/true),
					FEGA_ActionPlanBuilder::MakeMoveToStep(
						125.0f,
						/*bAllowPartialPath=*/true,
						/*bTrackMovingGoal=*/false,
						/*bOptional=*/true)
				};
				if (AgentComp->EnqueueActionPlan(ReturnPlan, /*bSendStateTreeEvent=*/false))
				{
					return EStateTreeRunStatus::Running;
				}
			}
		}

		// EGA v4.1.1: if an open AgentTask still exists when a physical step fails, trigger 0ms replanning instead of stalling idle!
		if (IsValid(AgentComp)
			&& AgentComp->HasAgentAuthority()
			&& AgentComp->HasOpenAgentTasks()
			&& !AgentComp->IsInActiveDialogue()
			&& !AgentComp->IsAwaitingDeliberation()
			&& AgentComp->GetIncapacitationState() == EEGA_CombatIncapacitationState::Active)
		{
			if (UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(PawnActor))
			{
				Harness->NotifyTaskCheckpointImmediate(
					AgentComp->ResolveEffectiveNPCId(),
					FName(TEXT("TaskActionStepFailed")),
					FString::Printf(TEXT("Action step %s failed (%s); replan immediately."), *EffectiveAction, *EffectiveReason),
					0.96f);
			}
		}

		return EStateTreeRunStatus::Failed;
	}

	static EStateTreeRunStatus AdvanceActionQueueSteps(
		const FStateTreeExecutionContext& Context,
		AActor* PawnActor,
		AAIController* AIC,
		UEGA_AgentComponent* AgentComp,
		FEGA_StateTreeTask_ExecuteActionQueueInstanceData& InstanceData,
		const float DeltaTime)
	{
		if (!IsValid(PawnActor) || !IsValid(AgentComp) || !AgentComp->HasAgentAuthority()) return EStateTreeRunStatus::Failed;
		UWorld* World = PawnActor->GetWorld();
		if (!World) return EStateTreeRunStatus::Failed;

		constexpr int32 MaxInstantStepsPerTick = 16;
		for (int32 GuardIter = 0; GuardIter < MaxInstantStepsPerTick; ++GuardIter)
		{
			FEGA_QueuedActionPlan* ActivePlan = AgentComp->GetMutableActiveActionPlan();
			if (!ActivePlan || ActivePlan->bPaused || !ActivePlan->HasRemainingSteps()) return EStateTreeRunStatus::Succeeded;

			if (ActivePlan->PlanId != InstanceData.TrackedPlanId)
			{
				if (IsValid(AIC)) AIC->StopMovement();
				FEGA_StateTreeTask_ExecuteActionQueue::ClearTemporaryIgnoredBlockingPawns(PawnActor, InstanceData);
				InstanceData.TrackedPlanId = ActivePlan->PlanId;
				InstanceData.bStepMoveIssued = false;
				InstanceData.bStepWaitStarted = false;
				InstanceData.ActiveWaitRemainingSeconds = 0.0f;
				InstanceData.ActiveMoveElapsedSeconds = 0.0f;
				ActivePlan->bStarted = true;
			}

			const FEGA_ActionStep Step = ActivePlan->Steps[ActivePlan->CurrentStepIndex];
			const FName SubjectKey = !AgentComp->GetActiveDialogueSubjectKey().IsNone()
				? AgentComp->GetActiveDialogueSubjectKey()
				: AgentComp->GetReplicatedEmbodiment().ActiveTargetSubjectKey;
			bool bSuppressedArrivalWakeAfterPlayerReport = false;

			switch (Step.StepType)
			{
			case EEGA_ActionStepType::ResolveTarget:
				{
					const bool bResolved = ResolveStepTarget(World, PawnActor, AgentComp, Step, *ActivePlan);
					if (!bResolved && !Step.bOptionalStep)
					{
						return HandlePlanStepFailure(PawnActor, AIC, AgentComp, *ActivePlan, Step, TEXT("Target_Not_Found"), InstanceData);
					}
					++ActivePlan->CurrentStepIndex;
					break;
				}

			case EEGA_ActionStepType::MoveTo:
				{
					const bool bHasGoal = ActivePlan->bHasResolvedTargetLocation || ActivePlan->ResolvedTargetActor.IsValid();
					if (!bHasGoal)
					{
						if (Step.bOptionalStep)
						{
							++ActivePlan->CurrentStepIndex;
							break;
						}
						return HandlePlanStepFailure(PawnActor, AIC, AgentComp, *ActivePlan, Step, TEXT("Missing_Move_Destination"), InstanceData);
					}

					const FVector GoalLoc = (Step.bTrackMovingGoal && ActivePlan->ResolvedTargetActor.IsValid())
						? ActivePlan->ResolvedTargetActor->GetActorLocation()
						: (ActivePlan->bHasResolvedTargetLocation
							? ActivePlan->ResolvedTargetLocation
							: ActivePlan->ResolvedTargetActor->GetActorLocation());
					const float Dist2D = FVector::Dist2D(PawnActor->GetActorLocation(), GoalLoc);
					const FString TargetLabel = EGA_StateTreeTaskInternal::ResolveMoveTargetLabel(*ActivePlan, Step);
					const bool bIsIndoorTarget = EGA_StateTreeTaskInternal::IsLikelyIndoorTargetId(TargetLabel);

					if (!InstanceData.bStepMoveIssued)
					{
						if (Dist2D <= Step.AcceptableRadiusCm + 20.0f)
						{
							FEGA_StateTreeTask_ExecuteActionQueue::ClearTemporaryIgnoredBlockingPawns(PawnActor, InstanceData);
							if (Step.bOverrideMovementGait) AgentComp->RestoreDefaultWalkSpeedAuthoritative();
							if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(PawnActor))
							{
								TelemetrySub->EmitGameplayNavEvent(AgentComp->ResolveEffectiveNPCId(), TEXT("move_succeeded"), TargetLabel, bIsIndoorTarget, Dist2D, TEXT("AlreadyWithinRadius"));
							}
							++ActivePlan->CurrentStepIndex;
							break;
						}

						if (!IsValid(AIC))
						{
							if (Step.bOptionalStep)
							{
								FEGA_StateTreeTask_ExecuteActionQueue::ClearTemporaryIgnoredBlockingPawns(PawnActor, InstanceData);
								++ActivePlan->CurrentStepIndex;
								break;
							}
							return HandlePlanStepFailure(PawnActor, AIC, AgentComp, *ActivePlan, Step, TEXT("Missing_AIController"), InstanceData);
						}

						// Release any currently claimed SmartObject seat/bed and reset to Standing before walking!
						AgentComp->ReleaseActiveSmartObjectClaim();
						if (AgentComp->GetReplicatedPosture() != EEGA_NPCPosture::Standing)
						{
							AgentComp->SetAuthoritativePosture(EEGA_NPCPosture::Standing);
						}
						if (Step.bOverrideMovementGait)
						{
							AgentComp->SetMovementGaitAuthoritative(Step.MovementGait);
						}

						const bool bAllowPartialThisAttempt = Step.bAllowPartialPath || (InstanceData.MoveBlockRetryCount >= 1);
						FAIMoveRequest MoveReq;
						if (Step.bTrackMovingGoal && ActivePlan->ResolvedTargetActor.IsValid())
						{
							MoveReq.SetGoalActor(ActivePlan->ResolvedTargetActor.Get());
						}
						else
						{
							MoveReq.SetGoalLocation(GoalLoc);
						}
						MoveReq.SetAcceptanceRadius(Step.AcceptableRadiusCm);
						MoveReq.SetAllowPartialPath(bAllowPartialThisAttempt);
						MoveReq.SetUsePathfinding(true);
						MoveReq.SetProjectGoalLocation(true);

						if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(PawnActor))
						{
							TelemetrySub->EmitGameplayNavEvent(AgentComp->ResolveEffectiveNPCId(), TEXT("move_start"), TargetLabel, bIsIndoorTarget, Dist2D, ActivePlan->ActionName);
						}

						const FPathFollowingRequestResult MoveResult = AIC->MoveTo(MoveReq);
						if (MoveResult.Code == EPathFollowingRequestResult::AlreadyAtGoal)
						{
							FEGA_StateTreeTask_ExecuteActionQueue::ClearTemporaryIgnoredBlockingPawns(PawnActor, InstanceData);
							if (Step.bOverrideMovementGait) AgentComp->RestoreDefaultWalkSpeedAuthoritative();
							if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(PawnActor))
							{
								TelemetrySub->EmitGameplayNavEvent(AgentComp->ResolveEffectiveNPCId(), TEXT("move_succeeded"), TargetLabel, bIsIndoorTarget, Dist2D, TEXT("AlreadyAtGoal"));
							}
							++ActivePlan->CurrentStepIndex;
							break;
						}
						if (MoveResult.Code == EPathFollowingRequestResult::Failed)
						{
							if (InstanceData.MoveBlockRetryCount < 2)
							{
								const int32 IgnoredNow = CollectAndIgnoreNearbyBlockingPawns(World, PawnActor, 140.0f, InstanceData);
								const int32 RetryIndex = InstanceData.MoveBlockRetryCount;
								++InstanceData.MoveBlockRetryCount;
								if (IgnoredNow > 0 || RetryIndex >= 1)
								{
									if (TryLateralNavSidestepFallback(World, PawnActor, AIC, GoalLoc, RetryIndex))
									{
										InstanceData.bStepMoveIssued = true;
										InstanceData.ActiveMoveElapsedSeconds = 0.0f;
										InstanceData.MoveStallAccumSeconds = 0.0f;
										InstanceData.MoveStallAnchorLoc = PawnActor->GetActorLocation();
										return EStateTreeRunStatus::Running;
									}
								}
								if (InstanceData.MoveBlockRetryCount < 2)
								{
									InstanceData.bStepMoveIssued = false;
									InstanceData.MoveStallAccumSeconds = 0.0f;
									InstanceData.MoveStallAnchorLoc = PawnActor->GetActorLocation();
									return EStateTreeRunStatus::Running;
								}
							}
							FEGA_StateTreeTask_ExecuteActionQueue::ClearTemporaryIgnoredBlockingPawns(PawnActor, InstanceData);
							if (Step.bOverrideMovementGait) AgentComp->RestoreDefaultWalkSpeedAuthoritative();
							if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(PawnActor))
							{
								TelemetrySub->EmitGameplayNavEvent(AgentComp->ResolveEffectiveNPCId(), TEXT("move_failed"), TargetLabel, bIsIndoorTarget, Dist2D, TEXT("MoveToRequestFailed"));
							}
							if (Step.bOptionalStep)
							{
								++ActivePlan->CurrentStepIndex;
								break;
							}
							return HandlePlanStepFailure(PawnActor, AIC, AgentComp, *ActivePlan, Step, TEXT("TargetUnreachableOrBlocked"), InstanceData);
						}

						InstanceData.bStepMoveIssued = true;
						InstanceData.ActiveMoveElapsedSeconds = 0.0f;
						InstanceData.MoveStallAccumSeconds = 0.0f;
						InstanceData.MoveStallAnchorLoc = PawnActor->GetActorLocation();
						return EStateTreeRunStatus::Running;
					}

					// Monitor in-progress MoveTo
					InstanceData.ActiveMoveElapsedSeconds += FMath::Max(0.0f, DeltaTime);
					UpdateMoveStallTracker(PawnActor, DeltaTime, InstanceData);
					const UPathFollowingComponent* PF = IsValid(AIC) ? AIC->GetPathFollowingComponent() : nullptr;
					const bool bPFIdle = !IsValid(PF) || PF->GetStatus() == EPathFollowingStatus::Idle;
					if (Dist2D <= Step.AcceptableRadiusCm + 25.0f && bPFIdle)
					{
						FEGA_StateTreeTask_ExecuteActionQueue::ClearTemporaryIgnoredBlockingPawns(PawnActor, InstanceData);
						if (Step.bOverrideMovementGait) AgentComp->RestoreDefaultWalkSpeedAuthoritative();
						if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(PawnActor))
						{
							TelemetrySub->EmitGameplayNavEvent(AgentComp->ResolveEffectiveNPCId(), TEXT("move_succeeded"), TargetLabel, bIsIndoorTarget, Dist2D, TEXT("ArrivedAtGoal"));
						}
						InstanceData.bStepMoveIssued = false;
						++ActivePlan->CurrentStepIndex;
						break;
					}

					const bool bTimedOut = InstanceData.ActiveMoveElapsedSeconds >= 25.0f;
					const bool bReachedGoal = (!bTimedOut && IsValid(PF) && PF->DidMoveReachGoal())
						|| Dist2D <= (Step.AcceptableRadiusCm + 75.0f);
					const bool bStalledByNearbyPawn = (InstanceData.MoveStallAccumSeconds >= 2.0f)
						&& HasNearbyBlockingPawn(World, PawnActor, 140.0f);

					if (((bPFIdle && !bReachedGoal && !bTimedOut) || bStalledByNearbyPawn)
						&& TryTriggerPawnBlockerMoveRetry(World, PawnActor, AIC, InstanceData))
					{
						return EStateTreeRunStatus::Running;
					}

					if (bPFIdle || bTimedOut)
					{
						if (bTimedOut && IsValid(AIC)) AIC->StopMovement();
						FEGA_StateTreeTask_ExecuteActionQueue::ClearTemporaryIgnoredBlockingPawns(PawnActor, InstanceData);
						if (Step.bOverrideMovementGait) AgentComp->RestoreDefaultWalkSpeedAuthoritative();
						InstanceData.bStepMoveIssued = false;
						if (bReachedGoal || Step.bOptionalStep)
						{
							if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(PawnActor))
							{
								TelemetrySub->EmitGameplayNavEvent(AgentComp->ResolveEffectiveNPCId(), bReachedGoal ? TEXT("move_succeeded") : TEXT("move_failed"), TargetLabel, bIsIndoorTarget, Dist2D, bReachedGoal ? TEXT("ReachedGoal") : TEXT("OptionalStepSkipped"));
							}
							++ActivePlan->CurrentStepIndex;
							break;
						}
						if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(PawnActor))
						{
							TelemetrySub->EmitGameplayNavEvent(AgentComp->ResolveEffectiveNPCId(), bTimedOut ? TEXT("move_stuck") : TEXT("move_failed"), TargetLabel, bIsIndoorTarget, Dist2D, bTimedOut ? TEXT("MoveTimedOut_25s") : TEXT("PathEndedShort"));
						}
						return HandlePlanStepFailure(PawnActor, AIC, AgentComp, *ActivePlan, Step, TEXT("TargetUnreachableOrBlocked"), InstanceData);
					}

					return EStateTreeRunStatus::Running;
				}

			case EEGA_ActionStepType::InteractPort:
				{
					AActor* PortOwner = ActivePlan->ResolvedTargetActor.Get();
					if (!IsValid(PortOwner) && Step.TargetPortTag.IsValid())
					{
						FVector DummyApproach = FVector::ZeroVector;
						PortOwner = EGA_StateTreeTaskInternal::FindBestWorldInteractableByPortTag(
							World,
							PawnActor,
							Step.TargetPortTag,
							Step.TargetActorId,
							Step.SearchRadiusCm,
							DummyApproach);
						ActivePlan->ResolvedTargetActor = PortOwner;
					}

					IEGA_WorldInteractablePort* Port = EGA_StateTreeTaskInternal::FindWorldInteractablePort(PortOwner);
					if (!IsValid(PortOwner) || !Port)
					{
						if (Step.bOptionalStep)
						{
							++ActivePlan->CurrentStepIndex;
							break;
						}
						return HandlePlanStepFailure(PawnActor, AIC, AgentComp, *ActivePlan, Step, TEXT("Missing_Interactable_Port"), InstanceData);
					}

					if (Step.MaxInteractDistanceCm > 0.0f)
					{
						const FVector ApproachLoc = Port->GetInteractionApproachLocation(PawnActor);
						const float DistToActor = FVector::Dist(PawnActor->GetActorLocation(), PortOwner->GetActorLocation());
						const float DistToApproach = !ApproachLoc.IsNearlyZero()
							? FVector::Dist(PawnActor->GetActorLocation(), ApproachLoc)
							: DistToActor;
						if (FMath::Min(DistToActor, DistToApproach) > Step.MaxInteractDistanceCm)
						{
							return HandlePlanStepFailure(PawnActor, AIC, AgentComp, *ActivePlan, Step, TEXT("Target_Out_Of_Reach"), InstanceData);
						}
					}

					FString FailureReason;
					if (!Port->ExecutePortInteraction(PawnActor, ActivePlan->ItemOrTargetId, ActivePlan->ExtraArgsJson, FailureReason))
					{
						return HandlePlanStepFailure(PawnActor, AIC, AgentComp, *ActivePlan, Step, FailureReason, InstanceData);
					}

					++ActivePlan->CurrentStepIndex;
					break;
				}

			case EEGA_ActionStepType::PlayEmoteOrMontage:
				{
					if (Step.bApplyPanickedStateTag) AgentComp->ActiveStateTags.AddTag(EGA_Tags::State_Panicked);
					AgentComp->ApplyAuthoritativeEmbodimentState(
						Step.FaceEmotion,
						Step.LeakEmotion,
						Step.Gesture,
						SubjectKey);
					++ActivePlan->CurrentStepIndex;
					break;
				}

			case EEGA_ActionStepType::CommitInventoryOrTrade:
				{
					const bool bShouldCommit = (ActivePlan->InventoryCommitTiming == EEGA_InventoryCommitTiming::DeferredToActionPlanStep)
						&& !ActivePlan->ItemOrTargetId.IsNone()
						&& ActivePlan->Quantity > 0;
					if (bShouldCommit)
					{
						UEGA_MCPBridgeSubsystem* MCPBridge = UEGA_MCPBridgeSubsystem::Get(World);
						if (!IsValid(MCPBridge) || !MCPBridge->CommitDeferredTradeTransferAuthoritative(
							AgentComp->ResolveEffectiveNPCId(),
							AgentComp->GetCurrentSubjectTargetActor(),
							ActivePlan->ItemOrTargetId,
							FMath::Max(1, ActivePlan->Quantity),
							PawnActor))
						{
							return HandlePlanStepFailure(PawnActor, AIC, AgentComp, *ActivePlan, Step, TEXT("Item_Not_In_NPC_Inventory"), InstanceData);
						}
					}
					++ActivePlan->CurrentStepIndex;
					break;
				}

			case EEGA_ActionStepType::PropagateGossipOrAlert:
				{
					int32 TransferredCount = 0;
					int32 ConflictCount = 0;
					if (Step.bAlertGuardMartialLaw)
					{
						EGA_StateTreeTaskInternal::PropagateCrimeGossipToGuardActor(
							PawnActor,
							AgentComp,
							ActivePlan->ResolvedTargetActor.Get(),
							ActivePlan->ItemOrTargetId,
							TransferredCount,
							ConflictCount);
					}
					else if (AActor* PeerActor = ActivePlan->ResolvedTargetActor.Get(); IsValid(PeerActor))
					{
						if (UEGA_AgentComponent* PeerAgent = PeerActor->FindComponentByClass<UEGA_AgentComponent>())
						{
							if (UEGA_MemorySubsystem* MemorySub = UEGA_MemorySubsystem::Get(World); IsValid(MemorySub) && MemorySub->IsMemorySystemEnabled())
							{
								const int32 CurrentDay = FMath::Max(1, MemorySub->GetCurrentDayIndex());
								MemorySub->PropagateEncounterGossip(
									AgentComp->ResolveEffectiveNPCId(),
									PeerAgent->ResolveEffectiveNPCId(),
									CurrentDay,
									&TransferredCount,
									&ConflictCount);
							}
						}
					}
					++ActivePlan->CurrentStepIndex;
					break;
				}

			case EEGA_ActionStepType::WaitOrHold:
				{
					if (!InstanceData.bStepWaitStarted)
					{
						InstanceData.ActiveWaitRemainingSeconds = FMath::Max(0.0f, Step.DurationSeconds);
						if (InstanceData.ActiveWaitRemainingSeconds <= 0.0f)
						{
							++ActivePlan->CurrentStepIndex;
							break;
						}
						InstanceData.bStepWaitStarted = true;
						return EStateTreeRunStatus::Running;
					}

					InstanceData.ActiveWaitRemainingSeconds -= FMath::Max(0.0f, DeltaTime);
					if (InstanceData.ActiveWaitRemainingSeconds <= 0.0f)
					{
						InstanceData.bStepWaitStarted = false;
						++ActivePlan->CurrentStepIndex;
						break;
					}
					return EStateTreeRunStatus::Running;
				}

			case EEGA_ActionStepType::EngageCombat:
				{
					AActor* Threat = ActivePlan->ResolvedTargetActor.IsValid()
						? ActivePlan->ResolvedTargetActor.Get()
						: (IsValid(AgentComp->GetThreatActor()) ? AgentComp->GetThreatActor() : AgentComp->GetCurrentSubjectTargetActor());
					if (IsValid(Threat))
					{
						AgentComp->SetLastPerceivedThreatActor(Threat, /*bVisible=*/true);
						if (IsValid(AIC)) AIC->SetFocus(Threat, EAIFocusPriority::Gameplay);
					}
					AgentComp->ApplyAuthoritativeEmbodimentState(
						EEGA_FaceEmotion::Anger,
						EEGA_MicroLeakEmotion::None,
						EEGA_GestureIntent::ReachWeapon,
						SubjectKey);
					++ActivePlan->CurrentStepIndex;
					break;
				}

			case EEGA_ActionStepType::CompleteTomorrowGoal:
				{
					FGameplayTag CompletedGoal;
					AgentComp->CompleteAutonomousTomorrowGoal(CompletedGoal);
					++ActivePlan->CurrentStepIndex;
					break;
				}

			case EEGA_ActionStepType::ClaimAndUseSmartObject:
				{
					AActor* TargetObjActor = ActivePlan->ResolvedTargetActor.Get();
					if (!IsValid(TargetObjActor))
					{
						const FName WantedId = !Step.TargetActorId.IsNone() ? Step.TargetActorId : ActivePlan->ItemOrTargetId;
						FVector DummyApproach = FVector::ZeroVector;
						TargetObjActor = FindSmartObjectAffordanceActor(
							World,
							PawnActor,
							Step.TargetPortTag,
							WantedId,
							Step.SearchRadiusCm,
							DummyApproach);
						ActivePlan->ResolvedTargetActor = TargetObjActor;
					}

					if (!IsValid(TargetObjActor))
					{
						return HandlePlanStepFailure(PawnActor, AIC, AgentComp, *ActivePlan, Step, TEXT("SmartObject_Not_Found"), InstanceData);
					}

					UEGA_SmartObjectAffordanceComponent* Affordance =
						TargetObjActor->FindComponentByClass<UEGA_SmartObjectAffordanceComponent>();
					if (IsValid(Affordance))
					{
						if (Step.MaxInteractDistanceCm > 0.0f)
						{
							const FVector ApproachLoc = Affordance->GetInteractionApproachLocation(PawnActor);
							const float DistToActor = FVector::Dist(PawnActor->GetActorLocation(), TargetObjActor->GetActorLocation());
							const float DistToApproach = FVector::Dist(PawnActor->GetActorLocation(), ApproachLoc);
							if (FMath::Min(DistToActor, DistToApproach) > Step.MaxInteractDistanceCm)
							{
								return HandlePlanStepFailure(PawnActor, AIC, AgentComp, *ActivePlan, Step, TEXT("SmartObject_Out_Of_Reach"), InstanceData);
							}
						}

						FSmartObjectClaimHandle ClaimHandle;
						FTransform SlotTransform = FTransform::Identity;
						FString FailureReason;
						if (!Affordance->TryClaimAndOccupySlot(
							PawnActor,
							Step.RequestedSmartObjectAction,
							ClaimHandle,
							SlotTransform,
							FailureReason))
						{
							return HandlePlanStepFailure(PawnActor, AIC, AgentComp, *ActivePlan, Step, FailureReason, InstanceData);
						}

						if (Affordance->bRequireSmartObjectSlotClaim)
						{
							// Halt AI pathing and zero residual momentum BEFORE teleport-aligning and locking posture!
							EGA_StateTreeTaskInternal::StopActorMovementImmediately(PawnActor);

							FVector AlignLoc = SlotTransform.GetLocation();
							AlignLoc.Z = PawnActor->GetActorLocation().Z;
							const FRotator AlignRot(0.0f, SlotTransform.GetRotation().Rotator().Yaw, 0.0f);
							PawnActor->SetActorLocationAndRotation(AlignLoc, AlignRot, false, nullptr, ETeleportType::TeleportPhysics);
							EGA_StateTreeTaskInternal::StopActorMovementImmediately(PawnActor);

							AgentComp->BindActiveSmartObjectClaim(Affordance, ClaimHandle, Affordance->TargetPosture);
							if (!Affordance->StationProgressiveSkills.IsEmpty())
							{
								TArray<const UEGA_SkillDataAsset*> ConstSkills;
								for (const TObjectPtr<UEGA_SkillDataAsset>& SkillPtr : Affordance->StationProgressiveSkills)
								{
									if (IsValid(SkillPtr)) ConstSkills.Add(SkillPtr.Get());
								}
								if (!ConstSkills.IsEmpty())
								{
									AgentComp->MountSmartObjectSlotSkills(ConstSkills, Affordance->StationLocationTag);
								}
							}
						}

						bool bHandledAuthoritativeBuy = false;
						if (Step.RequestedSmartObjectAction == FName(TEXT("buy")))
						{
							if (UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(PawnActor); IsValid(Harness))
							{
								FString BuySummary;
								const int32 BuyQty = FMath::Max(1, ActivePlan->Quantity);
								bHandledAuthoritativeBuy = Harness->TryDispatchSmartObjectBuyRequest(PawnActor, TargetObjActor, BuyQty, BuySummary);
								if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(PawnActor))
								{
									TelemetrySub->EmitGameplayDecisionEvent(
										AgentComp->ResolveEffectiveNPCId(),
										TEXT("smart_object_buy"),
										bHandledAuthoritativeBuy ? TEXT("buy_ok") : TEXT("buy_unhandled"),
										Affordance->GetInteractablePortId().ToString(),
										BuySummary);
								}
							}
						}

						// EGA v5 Seam 3: Parameterized Station Protocol parity for HTN ClaimAndUseSmartObject!
						// ZERO DOUBLE-RECEIPT RULE: StationPort::ExecuteStationRecipeAuthoritative exclusively emits CraftOutput receipt.
						bool bExecutedStationRecipe = false;
						if (!bHandledAuthoritativeBuy)
						{
							if (IEGA_ParameterizedStationPort* StationPort = Affordance->FindParameterizedStationPort())
							{
								FName ResolvedRecipeId = Step.RecipeOrItemArg;
								if (ResolvedRecipeId.IsNone() && !Step.RequestedSmartObjectAction.IsNone())
								{
									TArray<FEGA_StationRecipeSpec> StationRecipes;
									StationPort->GetStationRecipes(StationRecipes);
									for (const FEGA_StationRecipeSpec& Spec : StationRecipes)
									{
										if (Spec.RequiredVerb == Step.RequestedSmartObjectAction || Spec.RecipeId == Step.RequestedSmartObjectAction)
										{
											ResolvedRecipeId = Spec.RecipeId;
											break;
										}
									}
								}
								if (!ResolvedRecipeId.IsNone())
								{
									const FName ActorEntityId = AgentComp->ResolveEffectiveNPCId();
									const int32 BatchCount = FMath::Max(1, ActivePlan->Quantity);
									const FEGA_StationExecutionResult ExecRes = StationPort->ExecuteStationRecipeAuthoritative(
										PawnActor,
										ActorEntityId,
										ResolvedRecipeId,
										BatchCount);
									if (!ExecRes.bSucceeded)
									{
										// EGA v5.0.2 [P1-8]: Release the SmartObject slot claim acquired by this step before aborting the plan!
										AgentComp->ReleaseActiveSmartObjectClaim();
										const FString FailCode = !ExecRes.ErrorCode.IsEmpty() ? ExecRes.ErrorCode : TEXT("Station_Recipe_Failed");
										return HandlePlanStepFailure(PawnActor, AIC, AgentComp, *ActivePlan, Step, FailCode, InstanceData);
									}
									bExecutedStationRecipe = true;
									// Do NOT re-emit CraftOutput receipt when ExecRes.EmittedReceiptId.IsValid()!
								}
							}
						}

						if (!bExecutedStationRecipe)
						{
							if (UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(PawnActor); IsValid(Harness))
							{
								const FName ActorEntityId = AgentComp->ResolveEffectiveNPCId();
								// Emit VisitLocation receipt cleanly if caller has an open VisitLocation predicate targeting this station.
								const TArray<FEGA_AgentTask> OpenTasks = AgentComp->GetActiveAgentTasks(/*bIncludeTerminal=*/false);
								const FName StationId = Affordance->GetInteractablePortId();
								for (const FEGA_AgentTask& OpenTask : OpenTasks)
								{
									if (OpenTask.CompletionPredicate.Kind == EEGA_CompletionPredicateKind::VisitLocation
										&& !OpenTask.CompletionPredicate.IsSatisfied()
										&& (OpenTask.CompletionPredicate.SubjectItemOrTag.IsNone()
											|| OpenTask.CompletionPredicate.SubjectItemOrTag == StationId
											|| OpenTask.CompletionPredicate.TargetEntityId == StationId))
									{
										FEGA_WorldActionReceipt VisitReceipt;
										VisitReceipt.ReceiptId = FGuid::NewGuid();
										VisitReceipt.Kind = EEGA_WorldReceiptKind::VisitLocation;
										VisitReceipt.ActorEntityId = ActorEntityId;
										VisitReceipt.CounterpartyEntityId = Affordance->OwnerEntityId;
										VisitReceipt.ObjectOrItemId = StationId;
										VisitReceipt.Quantity = 1;
										VisitReceipt.SimTimeHours = Harness->GetCurrentAuthoritativeSimTimeHours();
										VisitReceipt.Summary = FString::Printf(TEXT("Visited %s"), *StationId.ToString());
										Harness->EmitWorldActionReceipt(VisitReceipt);
										break;
									}
								}
							}
						}

						if (!bHandledAuthoritativeBuy && Affordance->InteractableTag == EGA_Tags::Interactable_FoodPickup)
						{
							// Using a food prop directly (e.g. Bread_Loaf / Apple_Basket) restores hunger and slight energy.
							AgentComp->AdjustVitalNeedsAuthoritative(-0.45f, +0.12f, 0.0f, -0.05f, 0);
						}
						else if (Affordance->InteractableTag == EGA_Tags::Interactable_DiningTable)
						{
							// Sitting down at a home dining table or tavern table for a meal restores hunger & energy.
							const float HungerBefore = AgentComp->VitalNeeds.Hunger01;
							AgentComp->AdjustVitalNeedsAuthoritative(-0.38f, +0.12f, 0.0f, -0.06f, 0);
							const float HungerAfter = AgentComp->VitalNeeds.Hunger01;
							if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(PawnActor))
							{
								const FName EffNPCId = AgentComp->ResolveEffectiveNPCId();
								const FString TableIdStr = Affordance->GetInteractablePortId().ToString();
								const FString VenueType = TableIdStr.Contains(TEXT("Table_Home_"), ESearchCase::IgnoreCase)
									? TEXT("home")
									: (TableIdStr.Contains(TEXT("Tavern"), ESearchCase::IgnoreCase) ? TEXT("tavern") : TEXT("other"));
								const FString ResolvedHomeTableId = (VenueType == TEXT("home"))
									? TableIdStr
									: EGA_StateTreeTaskInternal::ResolvePersonalHomeTableIdForNPC(EffNPCId);
								const float CurHour = EGA_StateTreeTaskInternal::QueryWorldHourOfDay(PawnActor);
								const FString PhaseStr = (CurHour >= 6.0f && CurHour < 8.5f)
									? TEXT("EarlyMorning")
									: ((CurHour >= 12.0f && CurHour < 13.5f)
										? TEXT("MiddayLunch")
										: ((CurHour >= 17.5f && CurHour < 20.5f) ? TEXT("EveningDinnerSocial") : TEXT("OtherHour")));
								TelemetrySub->EmitGameplayDiningEvent(
									EffNPCId,
									VenueType,
									TableIdStr,
									ResolvedHomeTableId,
									VenueType == TEXT("tavern") ? TableIdStr : TEXT("Table_Tavern_01"),
									HungerBefore,
									HungerAfter,
									PhaseStr);
							}
						}
						else if (Affordance->InteractableTag == EGA_Tags::Interactable_Bed)
						{
							if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(PawnActor))
							{
								TelemetrySub->EmitGameplayDecisionEvent(
									AgentComp->ResolveEffectiveNPCId(),
									TEXT("smart_object_claim"),
									TEXT("sleep"),
									Affordance->GetInteractablePortId().ToString(),
									TEXT("ClaimAndUseSmartObject_Bed"));
							}
						}

						++ActivePlan->CurrentStepIndex;
						break;
					}

					// Fallback for actors implementing IEGA_WorldInteractablePort without UEGA_SmartObjectAffordanceComponent
					if (IEGA_WorldInteractablePort* Port = EGA_StateTreeTaskInternal::FindWorldInteractablePort(TargetObjActor))
					{
						FString FailureReason;
						if (!Port->ExecutePortInteraction(PawnActor, ActivePlan->ItemOrTargetId, ActivePlan->ExtraArgsJson, FailureReason))
						{
							return HandlePlanStepFailure(PawnActor, AIC, AgentComp, *ActivePlan, Step, FailureReason, InstanceData);
						}
						++ActivePlan->CurrentStepIndex;
						break;
					}

					return HandlePlanStepFailure(PawnActor, AIC, AgentComp, *ActivePlan, Step, TEXT("Missing_SmartObject_Affordance"), InstanceData);
				}

			case EEGA_ActionStepType::ReleaseSmartObject:
				{
					AgentComp->ReleaseActiveSmartObjectClaim();
					++ActivePlan->CurrentStepIndex;
					break;
				}

			case EEGA_ActionStepType::SetPosture:
				{
					if (Step.TargetPosture == EEGA_NPCPosture::Standing)
					{
						AgentComp->ReleaseActiveSmartObjectClaim();
					}
					else if (Step.TargetPosture != EEGA_NPCPosture::Crouching)
					{
						EGA_StateTreeTaskInternal::StopActorMovementImmediately(PawnActor);
					}
					AgentComp->SetAuthoritativePosture(Step.TargetPosture);
					if (Step.FaceEmotion != EEGA_FaceEmotion::Neutral || Step.Gesture != EEGA_GestureIntent::None)
					{
						AgentComp->ApplyAuthoritativeEmbodimentState(
							Step.FaceEmotion,
							Step.LeakEmotion,
							Step.Gesture,
							SubjectKey);
					}
					++ActivePlan->CurrentStepIndex;
					break;
				}

			case EEGA_ActionStepType::SpeakToPeerNPC:
				{
					AActor* PeerActor = ActivePlan->ResolvedTargetActor.Get();
					UEGA_AgentComponent* PeerAgent = IsValid(PeerActor)
						? PeerActor->FindComponentByClass<UEGA_AgentComponent>()
						: nullptr;
					if (!IsValid(PeerActor) || !IsValid(PeerAgent))
					{
						ActivePlan->bPeerDialogueStepLaunched = false;
						ActivePlan->ActivePeerDialogueSessionId.Invalidate();
						InstanceData.bWaitingForPeerDialogueCompletion = false;
						return HandlePlanStepFailure(PawnActor, AIC, AgentComp, *ActivePlan, Step, TEXT("Peer_NPC_Not_Found"), InstanceData);
					}

					UEGA_HarnessWorldSubsystem* HarnessSub = UEGA_HarnessWorldSubsystem::Get(World);
					const FName SelfNPCId = AgentComp->ResolveEffectiveNPCId();

					// EGA v4 persistent wait guard on FEGA_QueuedActionPlan (prevents State #3/#5 preemption infinite restart loop!):
					if (ActivePlan->bPeerDialogueStepLaunched)
					{
						const bool bStillInPeerChat = IsValid(HarnessSub)
							&& (HarnessSub->IsPeerDialogueSessionActive(ActivePlan->ActivePeerDialogueSessionId)
								|| HarnessSub->IsNPCInPeerDialogue(SelfNPCId));
						InstanceData.PeerDialogueWaitElapsedSeconds += FMath::Max(0.0f, DeltaTime);
						if (bStillInPeerChat && InstanceData.PeerDialogueWaitElapsedSeconds < 45.0f)
						{
							if (IsValid(AIC))
							{
								AIC->StopMovement();
								AIC->SetFocus(PeerActor, EAIFocusPriority::Gameplay);
							}
							return EStateTreeRunStatus::Running;
						}

						ActivePlan->bPeerDialogueStepLaunched = false;
						ActivePlan->ActivePeerDialogueSessionId.Invalidate();
						InstanceData.bWaitingForPeerDialogueCompletion = false;
						InstanceData.PendingPeerDialogueSessionId.Invalidate();
						InstanceData.PeerDialogueWaitElapsedSeconds = 0.0f;
						++ActivePlan->CurrentStepIndex;
						break;
					}

					if (AgentComp->GetReplicatedPosture() == EEGA_NPCPosture::Sleeping
						|| PeerAgent->GetReplicatedPosture() == EEGA_NPCPosture::Sleeping)
					{
						++ActivePlan->CurrentStepIndex;
						break;
					}

					const FVector ToPeer = (PeerActor->GetActorLocation() - PawnActor->GetActorLocation()).GetSafeNormal2D();
					if (!ToPeer.IsNearlyZero())
					{
						PawnActor->SetActorRotation(FRotator(0.0f, ToPeer.Rotation().Yaw, 0.0f));
					}

					const FName PeerId = PeerAgent->ResolveEffectiveNPCId();
					const FString PeerDisplayName = (IsValid(PeerAgent->CharacterCard) && !PeerAgent->CharacterCard->DisplayName.IsEmpty())
						? PeerAgent->CharacterCard->DisplayName.ToString()
						: PeerId.ToString();
					FString SpokenLine = !Step.SpokenMessageOrTopic.TrimStartAndEnd().IsEmpty()
						? Step.SpokenMessageOrTopic.TrimStartAndEnd()
						: FString::Printf(TEXT("%s，忙着呢？"), *PeerDisplayName);
					if (SpokenLine.Len() > 36) SpokenLine = SpokenLine.Left(36);

					AgentComp->ReplicatedGazeTargetActor = PeerActor;
					if (IsValid(AIC))
					{
						AIC->StopMovement();
						AIC->SetFocus(PeerActor, EAIFocusPriority::Gameplay);
					}

					FGuid StartedSessionId;
					if (IsValid(HarnessSub))
					{
						StartedSessionId = HarnessSub->StartMultiTurnNPCDialogue(
							PawnActor,
							PeerActor,
							SpokenLine,
							Step.TalkMode,
							Step.MaxDialogueTurns);
					}
					const bool bStartedMultiTurnSession = StartedSessionId.IsValid();

					if (!bStartedMultiTurnSession)
					{
						AgentComp->ApplyAuthoritativeEmbodimentState(
							EEGA_FaceEmotion::Joy,
							EEGA_MicroLeakEmotion::None,
							EEGA_GestureIntent::WaveHand,
							PeerId);
						AgentComp->Multicast_BroadcastSpeechSentence(
							SpokenLine,
							EEGA_FaceEmotion::Joy,
							AgentComp->GetReplicatedEmbodiment().EmbodimentSequence);
					}

					if (UEGA_MemorySubsystem* MemorySub = UEGA_MemorySubsystem::Get(World);
						IsValid(MemorySub) && MemorySub->IsMemorySystemEnabled())
					{
						const int32 CurrentDay = FMath::Max(1, MemorySub->GetCurrentDayIndex());
						int32 TransferredCount = 0;
						int32 ConflictCount = 0;
						MemorySub->PropagateEncounterGossip(
							SelfNPCId,
							PeerId,
							CurrentDay,
							&TransferredCount,
							&ConflictCount);

						FEGA_EpisodicMemorySlot PeerNote;
						PeerNote.EventId = FString::Printf(
							TEXT("PeerTalk_%s_%s_%d"),
							*SelfNPCId.ToString(),
							*PeerId.ToString(),
							CurrentDay);
						PeerNote.NPCId = PeerId;
						PeerNote.SubjectKey = SelfNPCId;
						PeerNote.SourceNPCId = SelfNPCId;
						PeerNote.SourceType = EEGA_EpistemicSourceType::SecondHandGossip;
						PeerNote.SourceCredibilityWeight = FEGA_EpistemicWeights::GetSourceWeight(EEGA_EpistemicSourceType::SecondHandGossip);
						PeerNote.InitialImportance = 55.0f;
						PeerNote.CurrentRetentionScore = 55.0f;
						PeerNote.CreatedDay = CurrentDay;
						PeerNote.LastReinforcedDay = CurrentDay;
						PeerNote.SummaryText = FString::Printf(
							TEXT("听%s当面说起：%s"),
							*SelfNPCId.ToString(),
							*SpokenLine.Left(80));
						MemorySub->RecordEpisodicMemory(PeerId, PeerNote);
					}

					if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(World))
					{
						TelemetrySub->EmitActionEvent(
							SelfNPCId,
							TEXT("talk_to_npc"),
							ActivePlan->ActionName,
							FString::Printf(TEXT("mode=%s peer=%s topic=%s"), *Step.TalkMode.ToString(), *PeerId.ToString(), *SpokenLine.Left(64)));
					}

					// If a multi-turn PeerDialogue session is still actively running, stay Running on this step so the NPC waits cleanly!
					if (bStartedMultiTurnSession && IsValid(HarnessSub)
						&& (HarnessSub->IsPeerDialogueSessionActive(StartedSessionId) || HarnessSub->IsNPCInPeerDialogue(SelfNPCId)))
					{
						ActivePlan->bPeerDialogueStepLaunched = true;
						ActivePlan->ActivePeerDialogueSessionId = StartedSessionId;
						InstanceData.PendingPeerDialogueSessionId = StartedSessionId;
						InstanceData.bWaitingForPeerDialogueCompletion = true;
						InstanceData.PeerDialogueWaitElapsedSeconds = 0.0f;
						return EStateTreeRunStatus::Running;
					}

					++ActivePlan->CurrentStepIndex;
					break;
				}

			case EEGA_ActionStepType::ManipulateItem:
				{
					const FName EffectiveNPCId = AgentComp->ResolveEffectiveNPCId();
					const FString VerbLower = Step.ItemActionVerb.ToString().TrimStartAndEnd().ToLower();
					const FName ItemId = !Step.ItemId.IsNone() ? Step.ItemId : ActivePlan->ItemOrTargetId;

					if (VerbLower == TEXT("pickup") || VerbLower == TEXT("equip"))
					{
						if (ItemId.IsNone())
						{
							return HandlePlanStepFailure(PawnActor, AIC, AgentComp, *ActivePlan, Step, TEXT("Missing_Item_Id"), InstanceData);
						}
						AgentComp->SetCarriedItemAuthoritative(ItemId);
					}
					else if (VerbLower == TEXT("drop") || VerbLower == TEXT("stow"))
					{
						AgentComp->SetCarriedItemAuthoritative(NAME_None);
					}
					else if (VerbLower == TEXT("consume")
						|| VerbLower.Contains(TEXT("eat"))
						|| VerbLower.Contains(TEXT("drink"))
						|| VerbLower.Contains(TEXT("taste"))
						|| VerbLower.Contains(TEXT("meal"))
						|| VerbLower.Contains(TEXT("snack")))
					{
						// Eating/drinking restores hunger & energy immediately and clears carried consumable if matched.
						AgentComp->AdjustVitalNeedsAuthoritative(-0.45f, +0.20f, 0.0f, -0.10f, 0);
						if (AgentComp->ReplicatedCarriedItemId == ItemId)
						{
							AgentComp->SetCarriedItemAuthoritative(NAME_None);
						}
						AgentComp->ApplyAuthoritativeEmbodimentState(
							EEGA_FaceEmotion::Joy,
							EEGA_MicroLeakEmotion::None,
							EEGA_GestureIntent::WaveHand,
							SubjectKey);
					}
					else if (VerbLower == TEXT("give"))
					{
						AActor* RecipientActor = ActivePlan->ResolvedTargetActor.Get();
						if (UEGA_MCPBridgeSubsystem* MCPBridge = UEGA_MCPBridgeSubsystem::Get(World);
							IsValid(MCPBridge) && IsValid(RecipientActor) && !ItemId.IsNone())
						{
							if (IEGA_InventoryPort* InvPort = MCPBridge->GetInventoryPort().GetInterface())
							{
								InvPort->TransferOrGiftItem(RecipientActor, ItemId, FMath::Max(1, ActivePlan->Quantity));
							}
						}
						if (AgentComp->ReplicatedCarriedItemId == ItemId)
						{
							AgentComp->SetCarriedItemAuthoritative(NAME_None);
						}
					}

					if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(World))
					{
						TelemetrySub->EmitActionEvent(
							EffectiveNPCId,
							TEXT("manipulate_item"),
							ActivePlan->ActionName,
							FString::Printf(TEXT("verb=%s item=%s needs=%s"), *VerbLower, *ItemId.ToString(), *AgentComp->VitalNeeds.FormatNeedsCompact()));
					}

					++ActivePlan->CurrentStepIndex;
					break;
				}

			case EEGA_ActionStepType::ObserveOrWait:
				{
					if (!InstanceData.bStepWaitStarted)
					{
						const FName EffectiveNPCId = AgentComp->ResolveEffectiveNPCId();
						const FString ModeLower = Step.ObserveMode.ToString().TrimStartAndEnd().ToLower();
						const FVector SelfLoc = PawnActor->GetActorLocation();

						// Only transcribe a sensory atom for deliberate eavesdropping on another agent;
						// routine idle observation/patrol MUST NOT fabricate fake PresentEvidence crime atoms on furniture/props!
						if (ModeLower == TEXT("eavesdrop") && !Step.TargetActorId.IsNone())
						{
							if (UEGA_SensoryTranscriberComponent* SensoryComp = PawnActor->FindComponentByClass<UEGA_SensoryTranscriberComponent>())
							{
								const FGameplayTag LocTag = AgentComp->CurrentLocationTag.IsValid() ? AgentComp->CurrentLocationTag : EGA_Tags::Location_TownSquare;
								int32 CurrentDay = 1;
								if (const UEGA_MemorySubsystem* MemSub = UEGA_MemorySubsystem::Get(World))
								{
									CurrentDay = FMath::Max(1, MemSub->GetCurrentDayIndex());
								}

								FEGA_PhysicalEventAtom TranscribedAtom;
								SensoryComp->TranscribeWitnessedEvent(
									EffectiveNPCId,
									FGameplayTagContainer(),
									FGameplayTagContainer(),
									EGA_Tags::Verb_Sneak,
									Step.TargetActorId,
									FGameplayTag(),
									LocTag,
									CurrentDay,
									FString(),
									35.0f,
									&TranscribedAtom);

								if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(World))
								{
									TelemetrySub->EmitSensoryAtom(EffectiveNPCId, TranscribedAtom);
								}
							}
						}

						if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(World))
						{
							TelemetrySub->EmitActionEvent(
								EffectiveNPCId,
								TEXT("observe_or_wait"),
								ActivePlan->ActionName,
								FString::Printf(TEXT("mode=%s target=%s duration=%.1fs"), *ModeLower, *Step.TargetActorId.ToString(), Step.DurationSeconds));
						}

						InstanceData.ActiveWaitRemainingSeconds = FMath::Clamp(Step.DurationSeconds, 0.5f, 30.0f);
						InstanceData.bStepWaitStarted = true;
						return EStateTreeRunStatus::Running;
					}

					InstanceData.ActiveWaitRemainingSeconds -= FMath::Max(0.0f, DeltaTime);
					if (InstanceData.ActiveWaitRemainingSeconds <= 0.0f)
					{
						InstanceData.bStepWaitStarted = false;
						++ActivePlan->CurrentStepIndex;
						break;
					}
					return EStateTreeRunStatus::Running;
				}

			case EEGA_ActionStepType::FollowEntity:
				{
					AActor* FollowTarget = ActivePlan->ResolvedTargetActor.Get();
					if (!IsValid(FollowTarget))
					{
						FEGA_StateTreeTask_ExecuteActionQueue::ClearTemporaryIgnoredBlockingPawns(PawnActor, InstanceData);
						if (Step.bOptionalStep) { ++ActivePlan->CurrentStepIndex; break; }
						return HandlePlanStepFailure(PawnActor, AIC, AgentComp, *ActivePlan, Step, TEXT("Follow_Target_Not_Found"), InstanceData);
					}

					const float AcceptableDist = FMath::Max(Step.AcceptableRadiusCm, 180.0f);
					const float Dist2D = FVector::Dist2D(PawnActor->GetActorLocation(), FollowTarget->GetActorLocation());
					if (Dist2D <= AcceptableDist + 25.0f)
					{
						FEGA_StateTreeTask_ExecuteActionQueue::ClearTemporaryIgnoredBlockingPawns(PawnActor, InstanceData);
						if (Step.bOverrideMovementGait) AgentComp->RestoreDefaultWalkSpeedAuthoritative();
						InstanceData.bStepMoveIssued = false;
						InstanceData.ActiveMoveElapsedSeconds = 0.0f;
						++ActivePlan->CurrentStepIndex;
						break;
					}

					if (!InstanceData.bStepMoveIssued)
					{
						if (!IsValid(AIC))
						{
							FEGA_StateTreeTask_ExecuteActionQueue::ClearTemporaryIgnoredBlockingPawns(PawnActor, InstanceData);
							if (Step.bOptionalStep) { ++ActivePlan->CurrentStepIndex; break; }
							return HandlePlanStepFailure(PawnActor, AIC, AgentComp, *ActivePlan, Step, TEXT("Missing_AIController"), InstanceData);
						}
						AgentComp->ReleaseActiveSmartObjectClaim();
						if (AgentComp->GetReplicatedPosture() != EEGA_NPCPosture::Standing) AgentComp->SetAuthoritativePosture(EEGA_NPCPosture::Standing);
						if (Step.bOverrideMovementGait) AgentComp->SetMovementGaitAuthoritative(Step.MovementGait);

						FAIMoveRequest MoveReq;
						MoveReq.SetGoalActor(FollowTarget);
						MoveReq.SetAcceptanceRadius(AcceptableDist);
						MoveReq.SetAllowPartialPath(true);
						MoveReq.SetUsePathfinding(true);
						MoveReq.SetProjectGoalLocation(true);
						const FPathFollowingRequestResult MoveRes = AIC->MoveTo(MoveReq);
						if (MoveRes.Code == EPathFollowingRequestResult::AlreadyAtGoal)
						{
							FEGA_StateTreeTask_ExecuteActionQueue::ClearTemporaryIgnoredBlockingPawns(PawnActor, InstanceData);
							if (Step.bOverrideMovementGait) AgentComp->RestoreDefaultWalkSpeedAuthoritative();
							++ActivePlan->CurrentStepIndex;
							break;
						}
						if (MoveRes.Code == EPathFollowingRequestResult::Failed)
						{
							if (TryTriggerPawnBlockerMoveRetry(World, PawnActor, AIC, InstanceData))
							{
								return EStateTreeRunStatus::Running;
							}
							FEGA_StateTreeTask_ExecuteActionQueue::ClearTemporaryIgnoredBlockingPawns(PawnActor, InstanceData);
							if (Step.bOverrideMovementGait) AgentComp->RestoreDefaultWalkSpeedAuthoritative();
							if (Step.bOptionalStep) { ++ActivePlan->CurrentStepIndex; break; }
							return HandlePlanStepFailure(PawnActor, AIC, AgentComp, *ActivePlan, Step, TEXT("FollowTargetUnreachable"), InstanceData);
						}
						InstanceData.bStepMoveIssued = true;
						InstanceData.ActiveMoveElapsedSeconds = 0.0f;
						InstanceData.MoveStallAccumSeconds = 0.0f;
						InstanceData.MoveStallAnchorLoc = PawnActor->GetActorLocation();
						return EStateTreeRunStatus::Running;
					}

					InstanceData.ActiveMoveElapsedSeconds += FMath::Max(0.0f, DeltaTime);
					UpdateMoveStallTracker(PawnActor, DeltaTime, InstanceData);
					const UPathFollowingComponent* FollowPF = IsValid(AIC) ? AIC->GetPathFollowingComponent() : nullptr;
					const bool bFollowPFIdle = !IsValid(FollowPF) || FollowPF->GetStatus() == EPathFollowingStatus::Idle;
					const bool bFollowStalledByPawn = (InstanceData.MoveStallAccumSeconds >= 2.0f)
						&& HasNearbyBlockingPawn(World, PawnActor, 140.0f);
					if ((bFollowPFIdle || bFollowStalledByPawn)
						&& TryTriggerPawnBlockerMoveRetry(World, PawnActor, AIC, InstanceData))
					{
						return EStateTreeRunStatus::Running;
					}

					if (InstanceData.ActiveMoveElapsedSeconds >= FMath::Clamp(Step.DurationSeconds > 0.0f ? Step.DurationSeconds : 22.0f, 4.0f, 45.0f))
					{
						if (IsValid(AIC)) AIC->StopMovement();
						FEGA_StateTreeTask_ExecuteActionQueue::ClearTemporaryIgnoredBlockingPawns(PawnActor, InstanceData);
						if (Step.bOverrideMovementGait) AgentComp->RestoreDefaultWalkSpeedAuthoritative();
						InstanceData.bStepMoveIssued = false;
						InstanceData.ActiveMoveElapsedSeconds = 0.0f;
						++ActivePlan->CurrentStepIndex;
						break;
					}
					return EStateTreeRunStatus::Running;
				}

			case EEGA_ActionStepType::ReportToEntity:
				{
					AActor* ReportTarget = ActivePlan->ResolvedTargetActor.Get();
					if (!IsValid(ReportTarget))
					{
						FEGA_StateTreeTask_ExecuteActionQueue::ClearTemporaryIgnoredBlockingPawns(PawnActor, InstanceData);
						if (Step.bOptionalStep) { ++ActivePlan->CurrentStepIndex; break; }
						return HandlePlanStepFailure(PawnActor, AIC, AgentComp, *ActivePlan, Step, TEXT("Report_Target_Not_Found"), InstanceData);
					}

					const float ReportRadius = FMath::Max(Step.AcceptableRadiusCm, 220.0f);
					const float Dist2D = FVector::Dist2D(PawnActor->GetActorLocation(), ReportTarget->GetActorLocation());
					if (Dist2D > ReportRadius + 30.0f)
					{
						if (!InstanceData.bStepMoveIssued)
						{
							if (!IsValid(AIC))
							{
								FEGA_StateTreeTask_ExecuteActionQueue::ClearTemporaryIgnoredBlockingPawns(PawnActor, InstanceData);
								if (Step.bOptionalStep) { ++ActivePlan->CurrentStepIndex; break; }
								return HandlePlanStepFailure(PawnActor, AIC, AgentComp, *ActivePlan, Step, TEXT("Missing_AIController"), InstanceData);
							}
							AgentComp->ReleaseActiveSmartObjectClaim();
							if (AgentComp->GetReplicatedPosture() != EEGA_NPCPosture::Standing) AgentComp->SetAuthoritativePosture(EEGA_NPCPosture::Standing);
							if (Step.bOverrideMovementGait) AgentComp->SetMovementGaitAuthoritative(Step.MovementGait);

							FAIMoveRequest MoveReq;
							MoveReq.SetGoalActor(ReportTarget);
							MoveReq.SetAcceptanceRadius(ReportRadius);
							MoveReq.SetAllowPartialPath(true);
							MoveReq.SetUsePathfinding(true);
							MoveReq.SetProjectGoalLocation(true);
							const FPathFollowingRequestResult MoveRes = AIC->MoveTo(MoveReq);
							if (MoveRes.Code == EPathFollowingRequestResult::Failed)
							{
								if (TryTriggerPawnBlockerMoveRetry(World, PawnActor, AIC, InstanceData))
								{
									return EStateTreeRunStatus::Running;
								}
								FEGA_StateTreeTask_ExecuteActionQueue::ClearTemporaryIgnoredBlockingPawns(PawnActor, InstanceData);
								if (Step.bOverrideMovementGait) AgentComp->RestoreDefaultWalkSpeedAuthoritative();
								if (Step.bOptionalStep) { ++ActivePlan->CurrentStepIndex; break; }
								return HandlePlanStepFailure(PawnActor, AIC, AgentComp, *ActivePlan, Step, TEXT("ReportTargetUnreachable"), InstanceData);
							}
							if (MoveRes.Code != EPathFollowingRequestResult::AlreadyAtGoal)
							{
								InstanceData.bStepMoveIssued = true;
								InstanceData.ActiveMoveElapsedSeconds = 0.0f;
								InstanceData.MoveStallAccumSeconds = 0.0f;
								InstanceData.MoveStallAnchorLoc = PawnActor->GetActorLocation();
								return EStateTreeRunStatus::Running;
							}
						}
						else
						{
							InstanceData.ActiveMoveElapsedSeconds += FMath::Max(0.0f, DeltaTime);
							UpdateMoveStallTracker(PawnActor, DeltaTime, InstanceData);
							const bool bMoveIdle = !IsValid(AIC) || AIC->GetMoveStatus() == EPathFollowingStatus::Idle;
							const bool bReportStalledByPawn = (InstanceData.MoveStallAccumSeconds >= 2.0f)
								&& HasNearbyBlockingPawn(World, PawnActor, 140.0f);
							if ((bMoveIdle || bReportStalledByPawn)
								&& InstanceData.ActiveMoveElapsedSeconds < 24.0f
								&& TryTriggerPawnBlockerMoveRetry(World, PawnActor, AIC, InstanceData))
							{
								return EStateTreeRunStatus::Running;
							}
							if (!bMoveIdle && InstanceData.ActiveMoveElapsedSeconds < 24.0f)
							{
								return EStateTreeRunStatus::Running;
							}
						}
					}

					if (IsValid(AIC)) AIC->StopMovement();
					FEGA_StateTreeTask_ExecuteActionQueue::ClearTemporaryIgnoredBlockingPawns(PawnActor, InstanceData);
					if (Step.bOverrideMovementGait) AgentComp->RestoreDefaultWalkSpeedAuthoritative();
					InstanceData.bStepMoveIssued = false;
					InstanceData.ActiveMoveElapsedSeconds = 0.0f;

					const FVector ToTarget = (ReportTarget->GetActorLocation() - PawnActor->GetActorLocation()).GetSafeNormal2D();
					if (!ToTarget.IsNearlyZero())
					{
						PawnActor->SetActorRotation(FRotator(0.0f, ToTarget.Rotation().Yaw, 0.0f));
					}
					AgentComp->ReplicatedGazeTargetActor = ReportTarget;

					FString ReportLine = FEGA_PromptAssembler::SanitizeSpokenSpeech(Step.SpokenMessageOrTopic, 64);
					auto LooksLikeRawIdentifier = [](const FString& Text) -> bool
					{
						if (Text.IsEmpty() || Text.Contains(TEXT(" "))) return false;
						bool bHasUnderscore = false;
						for (const TCHAR Ch : Text)
						{
							if (Ch == TEXT('_')) { bHasUnderscore = true; continue; }
							if (!FChar::IsAlnum(Ch) || Ch >= 128) return false;
						}
						return bHasUnderscore;
					};
					if (ReportLine.IsEmpty() || LooksLikeRawIdentifier(ReportLine))
					{
						ReportLine = TEXT("我回来了，有件事想当面跟你说一声。");
					}

					AgentComp->ApplyAuthoritativeEmbodimentState(
						Step.FaceEmotion != EEGA_FaceEmotion::Neutral ? Step.FaceEmotion : EEGA_FaceEmotion::Neutral,
						Step.LeakEmotion,
						Step.Gesture != EEGA_GestureIntent::None ? Step.Gesture : EEGA_GestureIntent::WaveHand,
						SubjectKey);

					const FName ReportTargetId = !Step.TargetActorId.IsNone()
						? Step.TargetActorId
						: (!ActivePlan->ItemOrTargetId.IsNone() ? ActivePlan->ItemOrTargetId : FName(TEXT("Player_Local")));
					const APawn* ReportTargetPawn = Cast<APawn>(ReportTarget);
					const bool bReportTargetIsPlayer = IsValid(ReportTargetPawn) && ReportTargetPawn->IsPlayerControlled();

					bool bDeliveredViaHarness = false;
					if (UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(PawnActor); IsValid(Harness))
					{
						FString ErrCode, ErrMsg;
						float DistCm = 0.0f;
						bDeliveredViaHarness = Harness->TriggerProactiveReportToEntity(
							PawnActor,
							ReportTargetId,
							ReportLine,
							ErrCode,
							ErrMsg,
							DistCm);
					}
					if (!bDeliveredViaHarness)
					{
						AgentComp->Multicast_BroadcastSpeechSentence(
							ReportLine.Left(64),
							AgentComp->GetReplicatedEmbodiment().FaceEmotion,
							AgentComp->GetReplicatedEmbodiment().EmbodimentSequence);
					}

					// When proactively opening friendly dialogue with the Player on arrival, let the NPC wait politely for the Player's reply
					// rather than immediately triggering another Autonomous ReAct loop that could walk away!
					bSuppressedArrivalWakeAfterPlayerReport = (bDeliveredViaHarness && bReportTargetIsPlayer);
					ActivePlan->bContinueReasoningOnArrival = !bSuppressedArrivalWakeAfterPlayerReport;
					++ActivePlan->CurrentStepIndex;
					break;
				}
			}

			// Plan completed cleanly -> pop from queue, advance linked TaskSubStep, & trigger 0ms Wake-On-Arrival!
			if (!ActivePlan->HasRemainingSteps())
			{
				FEGA_StateTreeTask_ExecuteActionQueue::ClearTemporaryIgnoredBlockingPawns(PawnActor, InstanceData);
				const FEGA_QueuedActionPlan CompletedPlanSnapshot = *ActivePlan;
				InstanceData.LastCompletedActionName = CompletedPlanSnapshot.ActionName;
				InstanceData.bPlanSucceeded = true;
				InstanceData.TrackedPlanId.Invalidate();
				InstanceData.bStepMoveIssued = false;
				InstanceData.bStepWaitStarted = false;
				InstanceData.bWaitingForPeerDialogueCompletion = false;
				InstanceData.PendingPeerDialogueSessionId.Invalidate();
				AgentComp->CompleteActiveActionPlan();

				if (AgentComp->HasAgentAuthority() && !CompletedPlanSnapshot.LinkedTaskId.IsEmpty())
				{
					AgentComp->AdvanceOrFailTaskSubStep(
						CompletedPlanSnapshot.LinkedTaskId,
						CompletedPlanSnapshot.LinkedSubStepId,
						/*bSucceeded=*/true);
				}

				if (AgentComp->HasAgentAuthority()
					&& FEGA_ActionPlanBuilder::ShouldProactivelySpeakOnCompletion(CompletedPlanSnapshot))
				{
					TArray<FString> OutcomeParts;
					if (!CompletedPlanSnapshot.ItemOrTargetId.IsNone())
					{
						OutcomeParts.Add(FString::Printf(TEXT("Target=%s"), *CompletedPlanSnapshot.ItemOrTargetId.ToString()));
					}
					if (const AActor* TargetActor = CompletedPlanSnapshot.ResolvedTargetActor.Get(); IsValid(TargetActor))
					{
						if (const UEGA_SmartObjectAffordanceComponent* Affordance =
							TargetActor->FindComponentByClass<UEGA_SmartObjectAffordanceComponent>())
						{
							OutcomeParts.Add(Affordance->DescribeAffordanceForPrompt(PawnActor, 0.0f));
						}
					}
					OutcomeParts.Add(FString::Printf(TEXT("Posture=%s"), *AgentComp->FormatCurrentPostureSummary()));

					const FString OutcomeSummary = FString::Join(OutcomeParts, TEXT(" | "));
					AgentComp->TriggerProactiveActionCompletionSpeak(CompletedPlanSnapshot.ActionName, OutcomeSummary);
				}

				// EGA v4 0ms Wake-On-Arrival: enter AwaitingDeliberation hold-in-place BEFORE triggering Harness immediate wake
				// so State_ExecuteActionPlan transitions straight to State_AwaitingDeliberation (zero chair-yank!).
				if (AgentComp->HasAgentAuthority()
					&& !bSuppressedArrivalWakeAfterPlayerReport
					&& (CompletedPlanSnapshot.bContinueReasoningOnArrival || AgentComp->HasOpenAgentTasks())
					&& !AgentComp->IsInActiveDialogue()
					&& !AgentComp->IsInPeerDialogueSession()
					&& AgentComp->GetIncapacitationState() == EEGA_CombatIncapacitationState::Active)
				{
					bool bHadPhysicalStage = false;
					FName LastStepTargetId = CompletedPlanSnapshot.ItemOrTargetId;
					for (const FEGA_ActionStep& FinishedStep : CompletedPlanSnapshot.Steps)
					{
						if (FinishedStep.StepType == EEGA_ActionStepType::ResolveTarget && !FinishedStep.TargetActorId.IsNone())
						{
							LastStepTargetId = FinishedStep.TargetActorId;
						}
						if (FinishedStep.StepType == EEGA_ActionStepType::MoveTo
							|| FinishedStep.StepType == EEGA_ActionStepType::ClaimAndUseSmartObject
							|| FinishedStep.StepType == EEGA_ActionStepType::SpeakToPeerNPC
							|| FinishedStep.StepType == EEGA_ActionStepType::FollowEntity
							|| FinishedStep.StepType == EEGA_ActionStepType::ReportToEntity)
						{
							bHadPhysicalStage = true;
							if (!FinishedStep.TargetActorId.IsNone()) LastStepTargetId = FinishedStep.TargetActorId;
						}
					}
					if (bHadPhysicalStage)
					{
						if (UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(PawnActor); IsValid(Harness))
						{
							const FString TargetLabel = !LastStepTargetId.IsNone()
								? LastStepTargetId.ToString()
								: CompletedPlanSnapshot.ActionName;
							if (!Harness->NotifyTaskCheckpointImmediate(
								AgentComp->ResolveEffectiveNPCId(),
								FName(TEXT("GoalArrivalCheckpoint")),
								FString::Printf(TEXT("Arrived at %s; continue active task"), *TargetLabel),
								0.96f))
							{
								AgentComp->SetAwaitingDeliberation(false);
							}
						}
					}
				}

				if (!AgentComp->HasExecutableActionPlan())
				{
					// Yield 1 tick if async deliberation is now active so BrainBridge Evaluator latches bIsAwaitingDeliberation=true
					// before OnStateCompleted evaluates transitions (eliminating any 1-frame fallback to DailyAutonomousLife!).
					if (AgentComp->IsAwaitingDeliberation()) return EStateTreeRunStatus::Running;
					return EStateTreeRunStatus::Succeeded;
				}
			}
		}

		return EStateTreeRunStatus::Running;
	}
}

FEGA_StateTreeTask_ExecuteActionQueue::FEGA_StateTreeTask_ExecuteActionQueue()
{
	bShouldCallTick = true;
}

void FEGA_StateTreeTask_ExecuteActionQueue::ClearTemporaryIgnoredBlockingPawns(
	AActor* PawnActor,
	FEGA_StateTreeTask_ExecuteActionQueueInstanceData& InstanceData)
{
	APawn* SelfPawn = IsValid(PawnActor) ? Cast<APawn>(PawnActor) : nullptr;
	UPrimitiveComponent* SelfRootPrim = IsValid(PawnActor) ? Cast<UPrimitiveComponent>(PawnActor->GetRootComponent()) : nullptr;

	for (const TWeakObjectPtr<AActor>& WeakBlocker : InstanceData.TempIgnoredBlockingPawns)
	{
		AActor* Blocker = WeakBlocker.Get();
		if (!IsValid(Blocker)) continue;

		if (IsValid(SelfPawn))
		{
			SelfPawn->MoveIgnoreActorRemove(Blocker);
		}
		else if (IsValid(SelfRootPrim))
		{
			SelfRootPrim->IgnoreActorWhenMoving(Blocker, false);
		}

		if (IsValid(PawnActor))
		{
			if (APawn* BlockerPawn = Cast<APawn>(Blocker))
			{
				BlockerPawn->MoveIgnoreActorRemove(PawnActor);
			}
			else if (UPrimitiveComponent* BlockerRootPrim = Cast<UPrimitiveComponent>(Blocker->GetRootComponent()))
			{
				BlockerRootPrim->IgnoreActorWhenMoving(PawnActor, false);
			}
		}
	}

	InstanceData.TempIgnoredBlockingPawns.Reset();
	InstanceData.MoveBlockRetryCount = 0;
	InstanceData.MoveStallAccumSeconds = 0.0f;
	InstanceData.MoveStallAnchorLoc = FVector::ZeroVector;
}

EStateTreeRunStatus FEGA_StateTreeTask_ExecuteActionQueue::EnterState(
	FStateTreeExecutionContext& Context,
	const FStateTreeTransitionResult& /*Transition*/) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	AActor* PawnActor = EGA_StateTreeTaskInternal::ResolveOwnerOrContextActor(Context, InstanceData.Actor);
	ClearTemporaryIgnoredBlockingPawns(PawnActor, InstanceData);
	InstanceData.LastCompletedActionName.Reset();
	InstanceData.LastFailureReason.Reset();
	InstanceData.bPlanSucceeded = false;
	InstanceData.TrackedPlanId.Invalidate();
	InstanceData.bStepMoveIssued = false;
	InstanceData.bStepWaitStarted = false;
	InstanceData.ActiveWaitRemainingSeconds = 0.0f;
	InstanceData.ActiveMoveElapsedSeconds = 0.0f;

	EGA_StateTreeTaskInternal::SyncActiveStateNameToAgent(Context, PawnActor);
	AAIController* AIC = EGA_StateTreeTaskInternal::ResolveAIControllerFromContextOrActor(Context, PawnActor);
	UEGA_AgentComponent* AgentComp = IsValid(PawnActor) ? PawnActor->FindComponentByClass<UEGA_AgentComponent>() : nullptr;

	return EGA_ActionQueueExecInternal::AdvanceActionQueueSteps(Context, PawnActor, AIC, AgentComp, InstanceData, 0.0f);
}

EStateTreeRunStatus FEGA_StateTreeTask_ExecuteActionQueue::Tick(
	FStateTreeExecutionContext& Context,
	const float DeltaTime) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	AActor* PawnActor = EGA_StateTreeTaskInternal::ResolveOwnerOrContextActor(Context, InstanceData.Actor);
	AAIController* AIC = EGA_StateTreeTaskInternal::ResolveAIControllerFromContextOrActor(Context, PawnActor);
	UEGA_AgentComponent* AgentComp = IsValid(PawnActor) ? PawnActor->FindComponentByClass<UEGA_AgentComponent>() : nullptr;

	return EGA_ActionQueueExecInternal::AdvanceActionQueueSteps(Context, PawnActor, AIC, AgentComp, InstanceData, DeltaTime);
}

void FEGA_StateTreeTask_ExecuteActionQueue::ExitState(
	FStateTreeExecutionContext& Context,
	const FStateTreeTransitionResult& /*Transition*/) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	AActor* PawnActor = EGA_StateTreeTaskInternal::ResolveOwnerOrContextActor(Context, InstanceData.Actor);
	ClearTemporaryIgnoredBlockingPawns(PawnActor, InstanceData);
	if (AAIController* AIC = EGA_StateTreeTaskInternal::ResolveAIControllerFromContextOrActor(Context, PawnActor))
	{
		AIC->StopMovement();
	}

	// Refactor 3: If interrupted mid-plan by active dialogue on a Normal/Low plan, preserve CurrentStepIndex as Paused!
	if (UEGA_AgentComponent* AgentComp = IsValid(PawnActor) ? PawnActor->FindComponentByClass<UEGA_AgentComponent>() : nullptr)
	{
		AgentComp->RestoreDefaultWalkSpeedAuthoritative();
		if (AgentComp->IsInActiveDialogue())
		{
			AgentComp->PauseActiveActionPlan();
		}
	}

	InstanceData.bStepMoveIssued = false;
	InstanceData.bStepWaitStarted = false;
}

FEGA_StateTreeTask_AwaitDeliberation::FEGA_StateTreeTask_AwaitDeliberation()
{
	bShouldCallTick = true;
}

EStateTreeRunStatus FEGA_StateTreeTask_AwaitDeliberation::EnterState(
	FStateTreeExecutionContext& Context,
	const FStateTreeTransitionResult& /*Transition*/) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	InstanceData.ElapsedSeconds = 0.0f;

	AActor* PawnActor = EGA_StateTreeTaskInternal::ResolveOwnerOrContextActor(Context, InstanceData.Actor);
	EGA_StateTreeTaskInternal::SyncActiveStateNameToAgent(Context, PawnActor);
	if (AAIController* AIC = EGA_StateTreeTaskInternal::ResolveAIControllerFromContextOrActor(Context, PawnActor); IsValid(AIC))
	{
		AIC->StopMovement();
	}

	const UEGA_AgentComponent* AgentComp = IsValid(PawnActor) ? PawnActor->FindComponentByClass<UEGA_AgentComponent>() : nullptr;
	if (!IsValid(AgentComp) || !AgentComp->IsAwaitingDeliberation() || AgentComp->HasExecutableActionPlan())
	{
		return EStateTreeRunStatus::Succeeded;
	}
	return EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FEGA_StateTreeTask_AwaitDeliberation::Tick(
	FStateTreeExecutionContext& Context,
	const float DeltaTime) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	InstanceData.ElapsedSeconds += FMath::Max(0.0f, DeltaTime);

	AActor* PawnActor = EGA_StateTreeTaskInternal::ResolveOwnerOrContextActor(Context, InstanceData.Actor);
	UEGA_AgentComponent* AgentComp = IsValid(PawnActor) ? PawnActor->FindComponentByClass<UEGA_AgentComponent>() : nullptr;
	if (!IsValid(AgentComp) || !AgentComp->IsAwaitingDeliberation() || AgentComp->HasExecutableActionPlan())
	{
		return EStateTreeRunStatus::Succeeded;
	}

	const float WatchdogLimit = FMath::Clamp(InstanceData.MaxWatchdogSeconds, 1.0f, 60.0f);
	if (InstanceData.ElapsedSeconds >= WatchdogLimit)
	{
		AgentComp->SetAwaitingDeliberation(false, TEXT("StateTreeAwaitWatchdog"));
		return EStateTreeRunStatus::Succeeded;
	}

	return EStateTreeRunStatus::Running;
}

void FEGA_StateTreeTask_AwaitDeliberation::ExitState(
	FStateTreeExecutionContext& /*Context*/,
	const FStateTreeTransitionResult& /*Transition*/) const
{
}

FEGA_StateTreeTask_EnqueueTomorrowGoalPlan::FEGA_StateTreeTask_EnqueueTomorrowGoalPlan()
{
	bShouldCallTick = false;
}

EStateTreeRunStatus FEGA_StateTreeTask_EnqueueTomorrowGoalPlan::EnterState(
	FStateTreeExecutionContext& Context,
	const FStateTreeTransitionResult& /*Transition*/) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	InstanceData.EnqueuedGoalTag = FGameplayTag();

	AActor* PawnActor = EGA_StateTreeTaskInternal::ResolveOwnerOrContextActor(Context, InstanceData.Actor);
	EGA_StateTreeTaskInternal::SyncActiveStateNameToAgent(Context, PawnActor);
	UEGA_AgentComponent* AgentComp = IsValid(PawnActor) ? PawnActor->FindComponentByClass<UEGA_AgentComponent>() : nullptr;
	if (!IsValid(AgentComp) || !AgentComp->HasAgentAuthority()) return EStateTreeRunStatus::Failed;

	// If a resumable/queued plan is already waiting, hand off cleanly to State_ExecuteActionPlan
	if (AgentComp->HasExecutableActionPlan()) return EStateTreeRunStatus::Succeeded;

	const FGameplayTag GoalTag = AgentComp->QueryAutonomousGoalTag();
	if (!GoalTag.IsValid() || GoalTag == EGA_Tags::Goal_Idle.GetTag()) return EStateTreeRunStatus::Failed;

	const FEGA_QueuedActionPlan GoalPlan = FEGA_ActionPlanBuilder::BuildTomorrowGoalPlan(GoalTag);
	if (!AgentComp->EnqueueActionPlan(GoalPlan, /*bSendStateTreeEvent=*/false))
	{
		AgentComp->MarkTomorrowGoalRetryCooldown(
			EGA_StateTreeTaskInternal::QueryAuthoritativeWorldSeconds(PawnActor),
			5.0f);
		return EStateTreeRunStatus::Failed;
	}
	InstanceData.EnqueuedGoalTag = GoalTag;
	return EStateTreeRunStatus::Succeeded;
}

FEGA_StateTreeTask_SocialGossipWalk::FEGA_StateTreeTask_SocialGossipWalk()
{
	bShouldCallTick = true;
}

EStateTreeRunStatus FEGA_StateTreeTask_SocialGossipWalk::EnterState(
	FStateTreeExecutionContext& Context,
	const FStateTreeTransitionResult& /*Transition*/) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	InstanceData.TargetPeerActor = nullptr;
	InstanceData.TransferredMemoryCount = 0;
	InstanceData.bMoveIssued = false;
	InstanceData.ElapsedWalkSeconds = 0.0f;

	AActor* PawnActor = EGA_StateTreeTaskInternal::ResolveOwnerOrContextActor(Context, InstanceData.Actor);
	EGA_StateTreeTaskInternal::SyncActiveStateNameToAgent(Context, PawnActor);
	if (!IsValid(PawnActor)) return EStateTreeRunStatus::Failed;

	UEGA_AgentComponent* AgentComp = PawnActor->FindComponentByClass<UEGA_AgentComponent>();
	if (!IsValid(AgentComp) || !AgentComp->HasAgentAuthority()) return EStateTreeRunStatus::Failed;

	AActor* PeerActor = EGA_StateTreeTaskInternal::FindBestGossipPeerActor(
		PawnActor->GetWorld(),
		PawnActor,
		AgentComp,
		InstanceData.MinGossipImportance,
		InstanceData.PeerSearchRadiusCm);
	if (!IsValid(PeerActor)) return EStateTreeRunStatus::Failed;

	InstanceData.TargetPeerActor = PeerActor;

	auto CompleteGossipTransfer = [&]() -> EStateTreeRunStatus
	{
		if (UEGA_AgentComponent* PeerAgent = PeerActor->FindComponentByClass<UEGA_AgentComponent>())
		{
			if (PeerAgent->IsInActiveDialogue())
			{
				AgentComp->MarkGossipWalkCompleted(
					EGA_StateTreeTaskInternal::QueryAuthoritativeWorldSeconds(PawnActor),
					FMath::Min(InstanceData.CooldownSeconds, 4.0f));
				return EStateTreeRunStatus::Failed;
			}
			if (UEGA_MemorySubsystem* MemorySub = UEGA_MemorySubsystem::Get(PawnActor); IsValid(MemorySub) && MemorySub->IsMemorySystemEnabled())
			{
				int32 Conflicts = 0;
				MemorySub->PropagateEncounterGossip(
					AgentComp->ResolveEffectiveNPCId(),
					PeerAgent->ResolveEffectiveNPCId(),
					FMath::Max(1, MemorySub->GetCurrentDayIndex()),
					&InstanceData.TransferredMemoryCount,
					&Conflicts);
			}
			AgentComp->ApplyAuthoritativeEmbodimentState(
				EEGA_FaceEmotion::Suspicion,
				EEGA_MicroLeakEmotion::None,
				EEGA_GestureIntent::WaveHand,
				PeerAgent->ResolveEffectiveNPCId());
		}
		AgentComp->MarkGossipWalkCompleted(
			EGA_StateTreeTaskInternal::QueryAuthoritativeWorldSeconds(PawnActor),
			InstanceData.CooldownSeconds);
		return EStateTreeRunStatus::Succeeded;
	};

	const float Dist2D = FVector::Dist2D(PawnActor->GetActorLocation(), PeerActor->GetActorLocation());
	if (Dist2D <= InstanceData.AcceptableRadiusCm + 40.0f) return CompleteGossipTransfer();

	AAIController* AIC = EGA_StateTreeTaskInternal::ResolveAIControllerFromContextOrActor(Context, PawnActor);
	if (!IsValid(AIC)) return EStateTreeRunStatus::Failed;

	// Always release any claimed chair/bed/workstation and stand up before walking to a peer!
	AgentComp->ReleaseActiveSmartObjectClaim();
	if (AgentComp->GetReplicatedPosture() != EEGA_NPCPosture::Standing)
	{
		AgentComp->SetAuthoritativePosture(EEGA_NPCPosture::Standing);
	}

	FAIMoveRequest MoveReq(PeerActor);
	MoveReq.SetAcceptanceRadius(InstanceData.AcceptableRadiusCm);
	MoveReq.SetAllowPartialPath(true);
	MoveReq.SetUsePathfinding(true);
	const FPathFollowingRequestResult MoveResult = AIC->MoveTo(MoveReq);
	if (MoveResult.Code == EPathFollowingRequestResult::AlreadyAtGoal) return CompleteGossipTransfer();
	if (MoveResult.Code == EPathFollowingRequestResult::Failed)
	{
		AgentComp->MarkGossipWalkCompleted(
			EGA_StateTreeTaskInternal::QueryAuthoritativeWorldSeconds(PawnActor),
			FMath::Min(InstanceData.CooldownSeconds, 4.0f));
		return EStateTreeRunStatus::Failed;
	}

	InstanceData.bMoveIssued = true;
	return EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FEGA_StateTreeTask_SocialGossipWalk::Tick(
	FStateTreeExecutionContext& Context,
	const float DeltaTime) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	AActor* PawnActor = EGA_StateTreeTaskInternal::ResolveOwnerOrContextActor(Context, InstanceData.Actor);
	AActor* PeerActor = InstanceData.TargetPeerActor.Get();
	UEGA_AgentComponent* AgentComp = IsValid(PawnActor) ? PawnActor->FindComponentByClass<UEGA_AgentComponent>() : nullptr;
	if (!IsValid(PawnActor) || !IsValid(PeerActor) || !IsValid(AgentComp) || !AgentComp->HasAgentAuthority()) return EStateTreeRunStatus::Failed;

	if (const UEGA_AgentComponent* PeerAgentCheck = PeerActor->FindComponentByClass<UEGA_AgentComponent>(); IsValid(PeerAgentCheck) && PeerAgentCheck->IsInActiveDialogue())
	{
		AgentComp->MarkGossipWalkCompleted(
			EGA_StateTreeTaskInternal::QueryAuthoritativeWorldSeconds(PawnActor),
			FMath::Min(InstanceData.CooldownSeconds, 4.0f));
		return EStateTreeRunStatus::Failed;
	}

	InstanceData.ElapsedWalkSeconds += FMath::Max(0.0f, DeltaTime);
	const float Dist2D = FVector::Dist2D(PawnActor->GetActorLocation(), PeerActor->GetActorLocation());
	AAIController* AIC = EGA_StateTreeTaskInternal::ResolveAIControllerFromContextOrActor(Context, PawnActor);
	const UPathFollowingComponent* PF = IsValid(AIC) ? AIC->GetPathFollowingComponent() : nullptr;
	const bool bIdle = !IsValid(PF) || PF->GetStatus() == EPathFollowingStatus::Idle;

	if (Dist2D <= InstanceData.AcceptableRadiusCm + 65.0f || (bIdle && Dist2D <= InstanceData.AcceptableRadiusCm + 180.0f))
	{
		if (IsValid(AIC)) AIC->StopMovement();
		if (UEGA_AgentComponent* PeerAgent = PeerActor->FindComponentByClass<UEGA_AgentComponent>())
		{
			if (UEGA_MemorySubsystem* MemorySub = UEGA_MemorySubsystem::Get(PawnActor); IsValid(MemorySub) && MemorySub->IsMemorySystemEnabled())
			{
				int32 Conflicts = 0;
				MemorySub->PropagateEncounterGossip(
					AgentComp->ResolveEffectiveNPCId(),
					PeerAgent->ResolveEffectiveNPCId(),
					FMath::Max(1, MemorySub->GetCurrentDayIndex()),
					&InstanceData.TransferredMemoryCount,
					&Conflicts);
			}
			AgentComp->ApplyAuthoritativeEmbodimentState(
				EEGA_FaceEmotion::Suspicion,
				EEGA_MicroLeakEmotion::None,
				EEGA_GestureIntent::WaveHand,
				PeerAgent->ResolveEffectiveNPCId());
		}
		AgentComp->MarkGossipWalkCompleted(
			EGA_StateTreeTaskInternal::QueryAuthoritativeWorldSeconds(PawnActor),
			InstanceData.CooldownSeconds);
		return EStateTreeRunStatus::Succeeded;
	}

	if (bIdle || InstanceData.ElapsedWalkSeconds >= 20.0f)
	{
		AgentComp->MarkGossipWalkCompleted(
			EGA_StateTreeTaskInternal::QueryAuthoritativeWorldSeconds(PawnActor),
			FMath::Min(InstanceData.CooldownSeconds, 4.0f));
		return EStateTreeRunStatus::Failed;
	}

	return EStateTreeRunStatus::Running;
}

void FEGA_StateTreeTask_SocialGossipWalk::ExitState(
	FStateTreeExecutionContext& Context,
	const FStateTreeTransitionResult& /*Transition*/) const
{
	FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	AActor* PawnActor = EGA_StateTreeTaskInternal::ResolveOwnerOrContextActor(Context, InstanceData.Actor);
	if (AAIController* AIC = EGA_StateTreeTaskInternal::ResolveAIControllerFromContextOrActor(Context, PawnActor))
	{
		AIC->StopMovement();
	}
	InstanceData.bMoveIssued = false;
}

float FEGA_StateTreeConsideration_DailyLifeUtility::EvaluateScoreForActor(
	const AActor* TargetActor,
	EEGA_DailyUtilityAxis Axis,
	float MinGossipMemoryImportance,
	float GossipPeerSearchRadiusCm,
	bool bUseThrottleCache)
{
	if (!IsValid(TargetActor)) return (Axis == EEGA_DailyUtilityAxis::RestOrIdleWatch) ? 0.25f : 0.0f;

	const UEGA_AgentComponent* AgentComp = TargetActor->FindComponentByClass<UEGA_AgentComponent>();
	if (!IsValid(AgentComp)) return (Axis == EEGA_DailyUtilityAxis::RestOrIdleWatch) ? 0.25f : 0.0f;

	const float HourOfDay = EGA_StateTreeTaskInternal::QueryWorldHourOfDay(TargetActor);
	const bool bLateNight = EGA_StateTreeTaskInternal::IsLateNightRestHour(HourOfDay);
	const double WorldSeconds = EGA_StateTreeTaskInternal::QueryAuthoritativeWorldSeconds(TargetActor);

	switch (Axis)
	{
	case EEGA_DailyUtilityAxis::AutonomousTomorrowGoal:
		{
			if (AgentComp->IsTomorrowGoalOnRetryCooldown(WorldSeconds)) return 0.0f;
			const FGameplayTag GoalTag = AgentComp->QueryAutonomousGoalTag();
			const bool bHasGoal = GoalTag.IsValid() && GoalTag != EGA_Tags::Goal_Idle.GetTag();
			return bHasGoal ? 0.95f : 0.0f;
		}

	case EEGA_DailyUtilityAxis::WorkAtAssignedStation:
		{
			if (!IsValid(AgentComp->GetAssignedWorkStationActor())) return 0.0f;
			const EEGA_NPCPosture CurPosture = AgentComp->GetReplicatedPosture();
			if (CurPosture == EEGA_NPCPosture::Sleeping) return 0.0f;
			const bool bMealTime = (HourOfDay >= 12.0f && HourOfDay < 13.5f) || (HourOfDay >= 17.5f && HourOfDay < 20.5f);
			if (bMealTime && CurPosture == EEGA_NPCPosture::Sitting) return 0.10f;
			return bLateNight ? 0.15f : 0.80f;
		}

	case EEGA_DailyUtilityAxis::SocialGossipWalk:
		{
			if (bLateNight || HourOfDay >= 20.5f || HourOfDay < 6.0f) return 0.0f;
			if (!AgentComp->IsAutonomousGossipWalkAllowed()) return 0.0f;
			// Never yank sleeping, actively working, or seated dining NPCs into idle background gossip walks!
			if (AgentComp->GetReplicatedPosture() != EEGA_NPCPosture::Standing) return 0.0f;
			// Do not pull stationed workers off active bar/shop/guard duty for idle background gossip!
			if (IsValid(AgentComp->GetAssignedWorkStationActor())) return 0.0f;

			if (AgentComp->IsGossipWalkOnCooldown(WorldSeconds)) return 0.0f;

			bool bCachedPeer = false;
			if (bUseThrottleCache && AgentComp->TryGetCachedGossipPeerAvailable(WorldSeconds, bCachedPeer))
			{
				return bCachedPeer ? 0.85f : 0.0f;
			}

			AActor* Peer = EGA_StateTreeTaskInternal::FindBestGossipPeerActor(
				TargetActor->GetWorld(),
				TargetActor,
				AgentComp,
				MinGossipMemoryImportance,
				GossipPeerSearchRadiusCm);
			const bool bFoundPeer = IsValid(Peer);
			AgentComp->CacheGossipPeerAvailable(WorldSeconds, bFoundPeer, 1.0f);
			return bFoundPeer ? 0.85f : 0.0f;
		}

	case EEGA_DailyUtilityAxis::RestOrIdleWatch:
	default:
		return bLateNight ? 0.75f : 0.25f;
	}
}

float FEGA_StateTreeConsideration_DailyLifeUtility::GetScore(FStateTreeExecutionContext& Context) const
{
	const FInstanceDataType& InstanceData = Context.GetInstanceData(*this);
	const AActor* TargetActor = EGA_StateTreeTaskInternal::ResolveOwnerOrContextActor(Context, InstanceData.Actor);
	return EvaluateScoreForActor(
		TargetActor,
		InstanceData.Axis,
		InstanceData.MinGossipMemoryImportance,
		InstanceData.GossipPeerSearchRadiusCm,
		/*bUseThrottleCache=*/true);
}
