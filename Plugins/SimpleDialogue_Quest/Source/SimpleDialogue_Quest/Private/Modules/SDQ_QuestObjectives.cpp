// Copyright @Xilan

#include "Modules/SDQ_QuestObjectives.h"
#include "Settings/SDQ_DeveloperSettings.h"
#include "Solvers/SDQ_ItemAssetHelpers.h"
#include "Data/SDQ_NPCDefinition.h"
#include "Solvers/SDQ_DialogueResolverHelpers.h"
#include "Interfaces/SDQ_NarrativeInventoryInterface.h"
#include "Subsystems/SDQ_NarrativeSubsystem.h"
#include "Actors/SDQ_QuestLocationVolume.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Components/SDQ_PlayerQuestComponent.h"
#include "Components/SDQ_WorldQuestComponent.h"

namespace
{
/** Resolve an Instigator AActor* to the underlying Pawn, handling Pawn/Controller/PlayerState inputs. */
APawn* ResolveInstigatorPawn(AActor* Instigator)
{
	if (!Instigator) return nullptr;
	if (APawn* Pawn = Cast<APawn>(Instigator)) return Pawn;
	if (AController* Controller = Cast<AController>(Instigator)) return Controller->GetPawn();
	if (APlayerState* PS = Cast<APlayerState>(Instigator)) return PS->GetPawn();
	return nullptr;
}

void AddUniqueCandidate(TArray<UObject*>& Candidates, UObject* Candidate)
{
	if (Candidate) Candidates.AddUnique(Candidate);
}

TArray<UObject*> BuildInventoryCandidates(AActor* Instigator)
{
	TArray<UObject*> Candidates;
	AddUniqueCandidate(Candidates, Instigator);

	if (APawn* Pawn = Cast<APawn>(Instigator))
	{
		AddUniqueCandidate(Candidates, Pawn->GetController());
		AddUniqueCandidate(Candidates, Pawn->GetPlayerState());
	}
	else if (AController* Controller = Cast<AController>(Instigator))
	{
		AddUniqueCandidate(Candidates, Controller->GetPawn());
		AddUniqueCandidate(Candidates, Controller->PlayerState);
	}
	else if (APlayerState* PS = Cast<APlayerState>(Instigator))
	{
		AddUniqueCandidate(Candidates, PS->GetPlayerController());
		AddUniqueCandidate(Candidates, PS->GetPawn());
	}

	if (APawn* InstigatorPawn = Instigator ? Instigator->GetInstigator() : nullptr)
	{
		AddUniqueCandidate(Candidates, InstigatorPawn);
		AddUniqueCandidate(Candidates, InstigatorPawn->GetController());
		AddUniqueCandidate(Candidates, InstigatorPawn->GetPlayerState());
	}

	return Candidates;
}

void AppendWorldInventoryCandidates(const UWorld* World, TArray<UObject*>& Candidates)
{
	if (!World) return;
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		APlayerController* PC = It->Get();
		if (!PC) continue;
		AddUniqueCandidate(Candidates, PC);
		if (APawn* Pawn = PC->GetPawn())
		{
			for (UObject* C : BuildInventoryCandidates(Pawn))
			{
				AddUniqueCandidate(Candidates, C);
			}
		}
		if (APlayerState* PS = PC->PlayerState)
		{
			for (UObject* C : BuildInventoryCandidates(PS))
			{
				AddUniqueCandidate(Candidates, C);
			}
		}
	}
}

bool TryGetInventoryItemCount(const TArray<UObject*>& Candidates, FGameplayTag ItemTag, int32& OutItemCount)
{
	TSet<UObject*> VisitedInventories;
	OutItemCount = 0;
	for (UObject* Candidate : Candidates)
	{
		if (!Candidate) continue;
		if (UObject* InvTarget = SDQ_DialogueResolvers::ResolveNarrativeInventoryFromObject(Candidate))
		{
			if (!VisitedInventories.Contains(InvTarget))
			{
				VisitedInventories.Add(InvTarget);
				OutItemCount += ISDQ_NarrativeInventoryInterface::SafeGetItemCount(InvTarget, ItemTag);
			}
		}
	}
	return VisitedInventories.Num() > 0;
}

bool HasItemViaNarrativeInterface(const TArray<UObject*>& Candidates, FGameplayTag ItemTag, int32 Quantity)
{
	for (UObject* Candidate : Candidates)
	{
		if (!Candidate) continue;
		if (UObject* InvTarget = SDQ_DialogueResolvers::ResolveNarrativeInventoryFromObject(Candidate))
		{
			if (ISDQ_NarrativeInventoryInterface::SafeHasItem(InvTarget, ItemTag, Quantity)) return true;
		}
	}
	return false;
}

/**
 * Validates whether the given Instigator is appropriate for this objective's owner context.
 * - Personal quest (PQC outer): only the owning player's pawn qualifies.
 * - World quest (WQC outer): any player-controlled pawn qualifies.
 * Returns false if neither context matches (defensive).
 */
bool IsObjectiveInstigatorValidForOuter(UObject* Outer, APawn* InstigatorPawn, AActor* RawInstigator)
{
	if (!InstigatorPawn) return false;

	if (USDQ_PlayerQuestComponent* PQC = Cast<USDQ_PlayerQuestComponent>(Outer))
	{
		AActor* OwnerActor = PQC->GetOwner();
		if (APlayerState* PS = Cast<APlayerState>(OwnerActor)) return PS->GetPawn() == InstigatorPawn;
		if (AController* PC = Cast<AController>(OwnerActor)) return PC->GetPawn() == InstigatorPawn;
		return OwnerActor == InstigatorPawn || OwnerActor == RawInstigator;
	}

	if (Cast<USDQ_WorldQuestComponent>(Outer)) return InstigatorPawn->IsPlayerControlled();

	return false;
}

void CollectCandidatePawnsForOverlapScan(UObject* ContextObject, UObject* Outer, TArray<APawn*>& OutPawns)
{
	UObject* EffectiveContext = ContextObject ? ContextObject : Outer;
	if (USDQ_PlayerQuestComponent* PQC = Cast<USDQ_PlayerQuestComponent>(EffectiveContext))
	{
		if (AActor* OwnerActor = PQC->GetOwner())
		{
			if (!OwnerActor->HasAuthority()) return;
			if (APawn* Pawn = ResolveInstigatorPawn(OwnerActor)) OutPawns.AddUnique(Pawn);
		}
		return;
	}

	if (USDQ_WorldQuestComponent* WQC = Cast<USDQ_WorldQuestComponent>(EffectiveContext))
	{
		if (!WQC->GetOwner() || !WQC->GetOwner()->HasAuthority()) return;
		if (UWorld* World = WQC->GetWorld())
		{
			for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
			{
				APlayerController* PC = It->Get();
				if (PC && PC->GetPawn()) OutPawns.AddUnique(PC->GetPawn());
			}
		}
	}
}
}

// --------------------------------------------------------------------------------------------------
// Reach Location
// --------------------------------------------------------------------------------------------------

void UQuestObjective_ReachLocation::ActivateObjective(UObject* ContextObject)
{
	Super::ActivateObjective(ContextObject);
	if (!ContextObject) return;

	USDQ_PlayerQuestComponent* PQC = Cast<USDQ_PlayerQuestComponent>(ContextObject);
	if (!PQC) PQC = Cast<USDQ_PlayerQuestComponent>(GetOuter());

	// PQC already subscribes to Subsystem::OnReachLocation for all owned personal quest objectives;
	// avoid double subscription while keeping standalone/WQC objectives subscribed directly.
	const bool bHandledByPQC = PQC && PQC->OwnsActiveObjective(this);
	if (bHandledByPQC)
	{
		PQC->EnsureSubsystemBindings();
	}
	else if (UWorld* World = ContextObject->GetWorld())
	{
		if (UGameInstance* GI = World->GetGameInstance())
		{
			if (USDQ_NarrativeSubsystem* Subsystem = GI->GetSubsystem<USDQ_NarrativeSubsystem>())
			{
				BoundSubsystem = Subsystem;
				Subsystem->OnReachLocation.RemoveDynamic(this, &UQuestObjective_ReachLocation::OnReachLocationFired);
				Subsystem->OnReachLocation.AddDynamic(this, &UQuestObjective_ReachLocation::OnReachLocationFired);
			}
		}
	}

	// Pre-scan any location volume the relevant player pawn is already overlapping on activation.
	if (!bIsCompleted && TargetLocationTag.IsValid() && USDQ_DeveloperSettings::GetActiveConfig().bEnableLocationVolumes)
	{
		TArray<APawn*> CandidatePawns;
		CollectCandidatePawnsForOverlapScan(ContextObject, GetOuter(), CandidatePawns);

		USDQ_WorldQuestComponent* WQC = Cast<USDQ_WorldQuestComponent>(ContextObject);
		if (!WQC) WQC = Cast<USDQ_WorldQuestComponent>(GetOuter());
		const FGuid OwningWorldQuestGuid = WQC ? WQC->FindQuestGuidForObjective(this) : FGuid();

		for (APawn* Pawn : CandidatePawns)
		{
			if (!IsValid(Pawn)) continue;
			TArray<AActor*> OverlappingActors;
			Pawn->GetOverlappingActors(OverlappingActors, ASDQ_QuestLocationVolume::StaticClass());
			for (AActor* OverlapActor : OverlappingActors)
			{
				ASDQ_QuestLocationVolume* QuestVol = Cast<ASDQ_QuestLocationVolume>(OverlapActor);
				if (!IsValid(QuestVol) || !QuestVol->GetLocationTag().IsValid()) continue;
				if (!QuestVol->GetLocationTag().MatchesTag(TargetLocationTag)) continue;
				if (WQC && QuestVol->IsConsumedForQuest(OwningWorldQuestGuid)) continue;

				SetProgress(1);
				SetCompleted(true);
				if (WQC) QuestVol->ConsumeVolumeForQuest(OwningWorldQuestGuid);
				return;
			}
		}
	}
}

void UQuestObjective_ReachLocation::DeactivateObjective(UObject* ContextObject)
{
	if (BoundSubsystem.IsValid())
	{
		BoundSubsystem->OnReachLocation.RemoveDynamic(this, &UQuestObjective_ReachLocation::OnReachLocationFired);
	}
	Super::DeactivateObjective(ContextObject);
}

void UQuestObjective_ReachLocation::OnReachLocationFired(AActor* Instigator, AActor* Volume, FGameplayTag LocationTag)
{
	if (bIsCompleted || !Instigator) return;
	if (!TargetLocationTag.IsValid() || !LocationTag.MatchesTag(TargetLocationTag)) return;

	APawn* InstigatorPawn = ResolveInstigatorPawn(Instigator);
	if (!IsObjectiveInstigatorValidForOuter(GetOuter(), InstigatorPawn, Instigator)) return;

	USDQ_WorldQuestComponent* WQC = Cast<USDQ_WorldQuestComponent>(GetOuter());
	ASDQ_QuestLocationVolume* QuestVol = Cast<ASDQ_QuestLocationVolume>(Volume);
	const FGuid OwningWorldQuestGuid = WQC ? WQC->FindQuestGuidForObjective(this) : FGuid();
	if (WQC && QuestVol && QuestVol->IsConsumedForQuest(OwningWorldQuestGuid)) return;

	SetProgress(1);
	SetCompleted(true);
	// Do not consume the volume for personal quests, so subsequent players can also trigger it.
	if (WQC && QuestVol)
	{
		QuestVol->ConsumeVolumeForQuest(OwningWorldQuestGuid);
	}
}

// --------------------------------------------------------------------------------------------------
// Talk To NPC
// --------------------------------------------------------------------------------------------------

void UQuestObjective_TalkToNPC::ActivateObjective(UObject* ContextObject)
{
	Super::ActivateObjective(ContextObject);
	if (!ContextObject) return;

	if (UWorld* World = ContextObject->GetWorld())
	{
		if (UGameInstance* GI = World->GetGameInstance())
		{
			if (USDQ_NarrativeSubsystem* Subsystem = GI->GetSubsystem<USDQ_NarrativeSubsystem>())
			{
				BoundSubsystem = Subsystem;
				Subsystem->OnInteractNPC.RemoveDynamic(this, &UQuestObjective_TalkToNPC::OnNPCInteracted);
				Subsystem->OnInteractNPC.AddDynamic(this, &UQuestObjective_TalkToNPC::OnNPCInteracted);
			}
		}
	}
}

void UQuestObjective_TalkToNPC::DeactivateObjective(UObject* ContextObject)
{
	if (BoundSubsystem.IsValid())
	{
		BoundSubsystem->OnInteractNPC.RemoveDynamic(this, &UQuestObjective_TalkToNPC::OnNPCInteracted);
	}
	Super::DeactivateObjective(ContextObject);
}

FGameplayTag UQuestObjective_TalkToNPC::GetResolvedTargetNPCTag() const
{
	return TargetNPCDef ? TargetNPCDef->NPCTag : FGameplayTag();
}

void UQuestObjective_TalkToNPC::OnNPCInteracted(AActor* Instigator, FGameplayTag NPCTag)
{
	if (IsCompleted() || !Instigator) return;

	const FGameplayTag ResolvedTag = GetResolvedTargetNPCTag();
	if (!ResolvedTag.IsValid() || !NPCTag.MatchesTagExact(ResolvedTag)) return;

	APawn* InstigatorPawn = ResolveInstigatorPawn(Instigator);
	if (!IsObjectiveInstigatorValidForOuter(GetOuter(), InstigatorPawn, Instigator)) return;

	SetProgress(1);
	SetCompleted(true);
}

// --------------------------------------------------------------------------------------------------
// Collect Item
// --------------------------------------------------------------------------------------------------

void UQuestObjective_CollectItem::ActivateObjective(UObject* ContextObject)
{
	Super::ActivateObjective(ContextObject);

	if (ContextObject)
	{
		if (UWorld* World = ContextObject->GetWorld())
		{
			if (UGameInstance* GI = World->GetGameInstance())
			{
				if (USDQ_NarrativeSubsystem* Subsystem = GI->GetSubsystem<USDQ_NarrativeSubsystem>())
				{
					BoundSubsystem = Subsystem;
					Subsystem->OnCollectItem.RemoveDynamic(this, &UQuestObjective_CollectItem::OnItemCollected);
					Subsystem->OnCollectItem.AddDynamic(this, &UQuestObjective_CollectItem::OnItemCollected);
				}
			}
		}
	}

	if (CollectPolicy != ESDQ_CollectItemPolicy::CurrentInventoryCount) return;
	if (!USDQ_DeveloperSettings::GetActiveConfig().bEnableCollectItemInventoryPreScan) return;

	// Scan pre-existing items in player inventory
	TArray<UObject*> Candidates;
	UObject* EffectiveContext = ContextObject ? ContextObject : GetOuter();
	if (USDQ_PlayerQuestComponent* PQC = Cast<USDQ_PlayerQuestComponent>(EffectiveContext))
	{
		if (AActor* OwnerActor = PQC->GetOwner())
		{
			for (UObject* C : BuildInventoryCandidates(OwnerActor))
			{
				AddUniqueCandidate(Candidates, C);
			}
		}
	}
	else if (AActor* ContextActor = Cast<AActor>(EffectiveContext))
	{
		for (UObject* C : BuildInventoryCandidates(ContextActor))
		{
			AddUniqueCandidate(Candidates, C);
		}
	}

	if (USDQ_PlayerQuestComponent* OuterPQC = Cast<USDQ_PlayerQuestComponent>(GetOuter()))
	{
		if (AActor* OwnerActor = OuterPQC->GetOwner())
		{
			for (UObject* C : BuildInventoryCandidates(OwnerActor))
			{
				AddUniqueCandidate(Candidates, C);
			}
		}
	}

	USDQ_WorldQuestComponent* WQC = Cast<USDQ_WorldQuestComponent>(EffectiveContext);
	if (!WQC) WQC = Cast<USDQ_WorldQuestComponent>(GetOuter());
	if (WQC) AppendWorldInventoryCandidates(WQC->GetWorld(), Candidates);

	const FGameplayTag ResolvedTag = GetResolvedTargetItemTag();
	if (!ResolvedTag.IsValid() || Candidates.IsEmpty()) return;

	int32 InventoryItemCount = 0;
	if (TryGetInventoryItemCount(Candidates, ResolvedTag, InventoryItemCount))
	{
		const int32 ClampedCount = FMath::Clamp(InventoryItemCount, 0, TargetQuantity);
		SetProgress(FMath::Max(CurrentProgress, ClampedCount));
		if (CurrentProgress >= TargetQuantity) SetCompleted(true);
	}
	else if (HasItemViaNarrativeInterface(Candidates, ResolvedTag, TargetQuantity))
	{
		SetProgress(TargetQuantity);
		SetCompleted(true);
	}
}

void UQuestObjective_CollectItem::DeactivateObjective(UObject* ContextObject)
{
	if (BoundSubsystem.IsValid())
	{
		BoundSubsystem->OnCollectItem.RemoveDynamic(this, &UQuestObjective_CollectItem::OnItemCollected);
	}
	Super::DeactivateObjective(ContextObject);
}

FGameplayTag UQuestObjective_CollectItem::GetResolvedTargetItemTag() const
{
	return SDQ::ItemAssetHelpers::ResolveItemTag(TargetItemDef);
}

void UQuestObjective_CollectItem::OnItemCollected(AActor* Instigator, FGameplayTag ItemTag, int32 Quantity)
{
	if (bIsCompleted || !Instigator) return;

	APawn* InstigatorPawn = ResolveInstigatorPawn(Instigator);
	if (!IsObjectiveInstigatorValidForOuter(GetOuter(), InstigatorPawn, Instigator)) return;

	const FGameplayTag ResolvedTag = GetResolvedTargetItemTag();
	if (!ResolvedTag.IsValid() || !ItemTag.IsValid() || !ItemTag.MatchesTag(ResolvedTag)) return;

	if (CollectPolicy == ESDQ_CollectItemPolicy::CumulativePickupCount)
	{
		const int32 NewProgress = FMath::Min(CurrentProgress + FMath::Max(0, Quantity), TargetQuantity);
		SetProgress(NewProgress);
		if (NewProgress >= TargetQuantity) SetCompleted(true);
		return;
	}

	TArray<UObject*> Candidates = BuildInventoryCandidates(Instigator);
	if (USDQ_WorldQuestComponent* WQC = Cast<USDQ_WorldQuestComponent>(GetOuter()))
	{
		AppendWorldInventoryCandidates(WQC->GetWorld(), Candidates);
	}

	int32 InventoryItemCount = 0;
	if (TryGetInventoryItemCount(Candidates, ResolvedTag, InventoryItemCount))
	{
		const int32 ClampedCount = FMath::Clamp(InventoryItemCount, 0, TargetQuantity);
		SetProgress(ClampedCount);
		if (ClampedCount >= TargetQuantity) SetCompleted(true);
		return;
	}

	if (HasItemViaNarrativeInterface(Candidates, ResolvedTag, TargetQuantity))
	{
		SetProgress(TargetQuantity);
		SetCompleted(true);
		return;
	}

	// Fallback for inventory systems without ISDQ_NarrativeInventoryInterface that only broadcast pickup events.
	const int32 NewProgress = FMath::Min(CurrentProgress + FMath::Max(0, Quantity), TargetQuantity);
	SetProgress(NewProgress);
	if (NewProgress >= TargetQuantity) SetCompleted(true);
}

// --------------------------------------------------------------------------------------------------
// UQuestObjective_GameplayEvent
// --------------------------------------------------------------------------------------------------

void UQuestObjective_GameplayEvent::ActivateObjective(UObject* ContextObject)
{
	Super::ActivateObjective(ContextObject);

	USDQ_PlayerQuestComponent* PQC = Cast<USDQ_PlayerQuestComponent>(ContextObject);
	if (!PQC) PQC = Cast<USDQ_PlayerQuestComponent>(GetOuter());

	// PQC already subscribes to Subsystem::OnNarrativeGameplayEvent for all owned personal quest objectives.
	if (PQC && PQC->OwnsActiveObjective(this))
	{
		PQC->EnsureSubsystemBindings();
		return;
	}

	if (UWorld* World = ContextObject ? ContextObject->GetWorld() : GetWorld())
	{
		if (UGameInstance* GI = World->GetGameInstance())
		{
			if (USDQ_NarrativeSubsystem* Subsystem = GI->GetSubsystem<USDQ_NarrativeSubsystem>())
			{
				BoundSubsystem = Subsystem;
				Subsystem->OnNarrativeGameplayEvent.RemoveDynamic(this, &UQuestObjective_GameplayEvent::OnGameplayEvent);
				Subsystem->OnNarrativeGameplayEvent.AddDynamic(this, &UQuestObjective_GameplayEvent::OnGameplayEvent);
			}
		}
	}
}

void UQuestObjective_GameplayEvent::DeactivateObjective(UObject* ContextObject)
{
	if (BoundSubsystem.IsValid())
	{
		BoundSubsystem->OnNarrativeGameplayEvent.RemoveDynamic(this, &UQuestObjective_GameplayEvent::OnGameplayEvent);
	}
	Super::DeactivateObjective(ContextObject);
}

void UQuestObjective_GameplayEvent::OnGameplayEvent(AActor* Instigator, FGameplayTag InEventTag, FGameplayTag InTargetTag, int32 Count)
{
	if (bIsCompleted || Count <= 0 || !InEventTag.IsValid() || !EventTag.IsValid()) return;
	if (!InEventTag.MatchesTag(EventTag)) return;
	if (TargetTag.IsValid() && !InTargetTag.MatchesTag(TargetTag)) return;

	APawn* InstigatorPawn = ResolveInstigatorPawn(Instigator);
	if (!IsObjectiveInstigatorValidForOuter(GetOuter(), InstigatorPawn, Instigator)) return;

	SetProgress(FMath::Min(CurrentProgress + Count, FMath::Max(1, RequiredCount)));
}
