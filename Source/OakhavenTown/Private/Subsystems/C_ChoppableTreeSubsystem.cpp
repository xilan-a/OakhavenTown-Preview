// Copyright @Cooker Dev

#include "Subsystems/C_ChoppableTreeSubsystem.h"

#include "Actors/C_ChoppableTreeActor.h"
#include "Components/EGA_AgentComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "InstancedFoliageActor.h"
#include "OakhavenTownModule.h"
#include "Subsystems/UDSC_ControlSubsystem.h"
#include "TimerManager.h"

UC_ChoppableTreeSubsystem* UC_ChoppableTreeSubsystem::Get(const UObject* WorldContextObject)
{
	if (!WorldContextObject || !GEngine) return nullptr;
	UWorld* World = GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull);
	return World ? World->GetSubsystem<UC_ChoppableTreeSubsystem>() : nullptr;
}

bool UC_ChoppableTreeSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	if (!World) return false;
	return World->IsGameWorld();
}

uint32 UC_ChoppableTreeSubsystem::ComputeStableTreeHash(const FVector& WorldLocation)
{
	const int32 QX = FMath::RoundToInt(WorldLocation.X * 0.1f);
	const int32 QY = FMath::RoundToInt(WorldLocation.Y * 0.1f);
	const int32 QZ = FMath::RoundToInt(WorldLocation.Z * 0.05f);
	uint32 H = HashCombine(GetTypeHash(QX), GetTypeHash(QY));
	H = HashCombine(H, GetTypeHash(QZ));
	return (H == 0) ? 1u : H;
}

EC_TreeSpecies UC_ChoppableTreeSubsystem::ResolveSpeciesFromMesh(const UStaticMesh* Mesh)
{
	if (!IsValid(Mesh)) return EC_TreeSpecies::Oak;
	const FString Name = Mesh->GetName();

	if (Name.Contains(TEXT("Apple"), ESearchCase::IgnoreCase)
		|| Name.Contains(TEXT("Pink"), ESearchCase::IgnoreCase)
		|| Name.Contains(TEXT("Tree_Medium_Red"), ESearchCase::IgnoreCase))
	{
		return EC_TreeSpecies::AppleFruit;
	}
	if (Name.Contains(TEXT("Orange"), ESearchCase::IgnoreCase)
		|| Name.Contains(TEXT("Birch_Thin_Red"), ESearchCase::IgnoreCase)
		|| Name.Contains(TEXT("Twisted_Red"), ESearchCase::IgnoreCase)
		|| Name.Contains(TEXT("Tree_Medium_Yellow"), ESearchCase::IgnoreCase))
	{
		return EC_TreeSpecies::OrangeFruit;
	}
	if (Name.Contains(TEXT("Willow"), ESearchCase::IgnoreCase)
		|| Name.StartsWith(TEXT("B_Tree_"), ESearchCase::IgnoreCase)
		|| Name.Contains(TEXT("Magic"), ESearchCase::IgnoreCase))
	{
		return EC_TreeSpecies::MagicWillow;
	}
	if (Name.Contains(TEXT("Spruce"), ESearchCase::IgnoreCase)
		|| Name.Contains(TEXT("Pine"), ESearchCase::IgnoreCase))
	{
		return EC_TreeSpecies::Pine;
	}
	return EC_TreeSpecies::Oak;
}

void UC_ChoppableTreeSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);

	BuildForestIndexFromWorld(InWorld);

	if (InWorld.GetNetMode() == NM_Client) return;

	if (UUDSC_ControlSubsystem* UDSCSub = UUDSC_ControlSubsystem::Get(&InWorld))
	{
		DayAdvancedHandle = UDSCSub->OnDayAdvancedNative.AddUObject(
			this, &UC_ChoppableTreeSubsystem::HandleGlobalDayAdvanced);
	}

	if (!ForestTrees.IsEmpty())
	{
		InWorld.GetTimerManager().SetTimer(
			PromotionTimerHandle,
			this,
			&UC_ChoppableTreeSubsystem::TickProximityPromotion,
			FMath::Max(0.15f, PromotionPollIntervalSeconds),
			true,
			0.5f);
	}
}

void UC_ChoppableTreeSubsystem::Deinitialize()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(PromotionTimerHandle);
		if (DayAdvancedHandle.IsValid())
		{
			if (UUDSC_ControlSubsystem* UDSCSub = UUDSC_ControlSubsystem::Get(World))
			{
				UDSCSub->OnDayAdvancedNative.Remove(DayAdvancedHandle);
			}
		}
	}

	DayAdvancedHandle.Reset();
	ActiveTreeActorsByHash.Reset();
	HashToEntryIndex.Reset();
	ForestTrees.Reset();

	Super::Deinitialize();
}

bool UC_ChoppableTreeSubsystem::IsChoppableTreeMesh(const UStaticMesh* Mesh) const
{
	if (!IsValid(Mesh)) return false;
	const FString MeshName = Mesh->GetName();
	if (MeshName.Contains(TEXT("Stump"), ESearchCase::IgnoreCase)
		|| MeshName.Contains(TEXT("Trunk"), ESearchCase::IgnoreCase)
		|| MeshName.Contains(TEXT("Bush"), ESearchCase::IgnoreCase))
	{
		return false;
	}

	return MeshName.StartsWith(TEXT("Tree_"), ESearchCase::IgnoreCase)
		|| MeshName.StartsWith(TEXT("B_Tree_"), ESearchCase::IgnoreCase)
		|| MeshName.StartsWith(TEXT("SM_Env_Tree_"), ESearchCase::IgnoreCase)
		|| MeshName.StartsWith(TEXT("SM_TreeOak"), ESearchCase::IgnoreCase)
		|| MeshName.Contains(TEXT("Spruce"), ESearchCase::IgnoreCase)
		|| MeshName.Contains(TEXT("Pine"), ESearchCase::IgnoreCase)
		|| MeshName.Contains(TEXT("Willow"), ESearchCase::IgnoreCase)
		|| MeshName.Contains(TEXT("AppleTree"), ESearchCase::IgnoreCase)
		|| MeshName.Contains(TEXT("OrangeTree"), ESearchCase::IgnoreCase)
		|| MeshName.Contains(TEXT("Oak"), ESearchCase::IgnoreCase)
		|| MeshName.Contains(TEXT("Maple"), ESearchCase::IgnoreCase)
		|| MeshName.Contains(TEXT("Beech"), ESearchCase::IgnoreCase)
		|| MeshName.Contains(TEXT("Common_Tree"), ESearchCase::IgnoreCase);
}

void UC_ChoppableTreeSubsystem::BuildForestIndexFromWorld(UWorld& InWorld)
{
	ForestTrees.Reset();
	HashToEntryIndex.Reset();

	int32 CountOak = 0, CountPine = 0, CountApple = 0, CountOrange = 0, CountWillow = 0;

	for (TActorIterator<AInstancedFoliageActor> It(&InWorld); It; ++It)
	{
		AInstancedFoliageActor* FoliageActor = *It;
		if (!IsValid(FoliageActor)) continue;

		TInlineComponentArray<UInstancedStaticMeshComponent*> ISMComps;
		FoliageActor->GetComponents<UInstancedStaticMeshComponent>(ISMComps);

		for (UInstancedStaticMeshComponent* ISMComp : ISMComps)
		{
			if (!IsValid(ISMComp)) continue;
			UStaticMesh* Mesh = ISMComp->GetStaticMesh();
			if (!IsChoppableTreeMesh(Mesh)) continue;

			const EC_TreeSpecies MeshSpecies = ResolveSpeciesFromMesh(Mesh);
			const int32 NumInstances = ISMComp->GetInstanceCount();
			ForestTrees.Reserve(ForestTrees.Num() + NumInstances);

			for (int32 Idx = 0; Idx < NumInstances; ++Idx)
			{
				FTransform WorldXform;
				if (!ISMComp->GetInstanceTransform(Idx, WorldXform, true)) continue;
				if (WorldXform.GetScale3D().IsNearlyZero()) continue;

				uint32 TreeHash = ComputeStableTreeHash(WorldXform.GetLocation());
				while (HashToEntryIndex.Contains(TreeHash))
				{
					TreeHash = (TreeHash + 1u == 0u) ? 1u : (TreeHash + 1u);
				}

				const int32 EntryIdx = ForestTrees.Num();
				FC_ForestTreeEntry& Entry = ForestTrees.AddDefaulted_GetRef();
				Entry.TreeStableHash = TreeHash;
				Entry.ISMComponent = ISMComp;
				Entry.TreeMesh = Mesh;
				Entry.Species = MeshSpecies;
				Entry.InstanceIndex = Idx;
				Entry.OriginalWorldTransform = WorldXform;
				Entry.bLocallyHidden = false;
				Entry.bChopped = false;
				Entry.DaysSinceChopped = 0;

				HashToEntryIndex.Add(TreeHash, EntryIdx);

				switch (MeshSpecies)
				{
				case EC_TreeSpecies::Pine:        ++CountPine; break;
				case EC_TreeSpecies::AppleFruit:  ++CountApple; break;
				case EC_TreeSpecies::OrangeFruit: ++CountOrange; break;
				case EC_TreeSpecies::MagicWillow: ++CountWillow; break;
				default:                          ++CountOak; break;
				}
			}
		}
	}

	UE_LOG(LogOakhavenTown, Log,
		TEXT("[ChoppableTree] Indexed %d trees in '%s' (Oak=%d, Pine=%d, Apple=%d, Orange=%d, MagicWillow=%d)."),
		ForestTrees.Num(), *InWorld.GetMapName(), CountOak, CountPine, CountApple, CountOrange, CountWillow);
}

bool UC_ChoppableTreeSubsystem::SetLocalHISMInstanceHidden(uint32 TreeStableHash, bool bHide)
{
	const int32* EntryIdxPtr = HashToEntryIndex.Find(TreeStableHash);
	if (!EntryIdxPtr || !ForestTrees.IsValidIndex(*EntryIdxPtr)) return false;

	FC_ForestTreeEntry& Entry = ForestTrees[*EntryIdxPtr];
	if (Entry.bLocallyHidden == bHide) return true;

	UInstancedStaticMeshComponent* ISMComp = Entry.ISMComponent.Get();
	if (!IsValid(ISMComp) || Entry.InstanceIndex < 0 || Entry.InstanceIndex >= ISMComp->GetInstanceCount()) return false;

	FTransform TargetTransform = Entry.OriginalWorldTransform;
	if (bHide)
	{
		TargetTransform.SetLocation(FVector(Entry.OriginalWorldTransform.GetLocation().X, Entry.OriginalWorldTransform.GetLocation().Y, -50000.0f));
		TargetTransform.SetScale3D(FVector::ZeroVector);
	}

	const bool bUpdated = ISMComp->UpdateInstanceTransform(Entry.InstanceIndex, TargetTransform, true, true, true);
	if (bUpdated)
	{
		Entry.bLocallyHidden = bHide;
	}
	return bUpdated;
}

AC_ChoppableTreeActor* UC_ChoppableTreeSubsystem::PromoteTreeByHash(uint32 TreeStableHash, bool bStartAsStump)
{
	UWorld* World = GetWorld();
	if (!IsValid(World) || World->GetNetMode() == NM_Client) return nullptr;

	if (TWeakObjectPtr<AC_ChoppableTreeActor>* ExistingPtr = ActiveTreeActorsByHash.Find(TreeStableHash))
	{
		if (AC_ChoppableTreeActor* Existing = ExistingPtr->Get()) return Existing;
		ActiveTreeActorsByHash.Remove(TreeStableHash);
	}

	const int32* EntryIdxPtr = HashToEntryIndex.Find(TreeStableHash);
	if (!EntryIdxPtr || !ForestTrees.IsValidIndex(*EntryIdxPtr)) return nullptr;

	FC_ForestTreeEntry& Entry = ForestTrees[*EntryIdxPtr];
	if (Entry.bChopped && !bStartAsStump) return nullptr;

	FTransform SpawnXform(Entry.OriginalWorldTransform.GetRotation(), Entry.OriginalWorldTransform.GetLocation(), FVector::OneVector);
	AC_ChoppableTreeActor* TreeActor = World->SpawnActorDeferred<AC_ChoppableTreeActor>(
		AC_ChoppableTreeActor::StaticClass(),
		SpawnXform,
		nullptr,
		nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);

	if (!IsValid(TreeActor)) return nullptr;

	TreeActor->InitializeFromForestEntry(
		Entry.TreeStableHash,
		Entry.TreeMesh.Get(),
		Entry.OriginalWorldTransform.GetScale3D(),
		Entry.Species,
		bStartAsStump);
	TreeActor->FinishSpawning(SpawnXform);

	ActiveTreeActorsByHash.Add(TreeStableHash, TreeActor);
	return TreeActor;
}

AC_ChoppableTreeActor* UC_ChoppableTreeSubsystem::PromoteNearestTreeForNPC(const FVector& SearchOrigin, float MaxSearchRadius)
{
	UWorld* World = GetWorld();
	if (!IsValid(World) || World->GetNetMode() == NM_Client) return nullptr;

	const float MaxDistSq = FMath::Square(FMath::Max(100.0f, MaxSearchRadius));
	float BestDistSq = MaxDistSq;
	uint32 BestHash = 0;

	for (const FC_ForestTreeEntry& Entry : ForestTrees)
	{
		if (Entry.bChopped) continue;

		if (const TWeakObjectPtr<AC_ChoppableTreeActor>* ActivePtr = ActiveTreeActorsByHash.Find(Entry.TreeStableHash))
		{
			if (const AC_ChoppableTreeActor* ActiveActor = ActivePtr->Get())
			{
				if (ActiveActor->GetTreeState() != EC_ChoppableTreeState::Standing || ActiveActor->IsStationOccupied()) continue;
			}
		}

		const float DistSq = FVector::DistSquared2D(SearchOrigin, Entry.OriginalWorldTransform.GetLocation());
		if (DistSq < BestDistSq)
		{
			BestDistSq = DistSq;
			BestHash = Entry.TreeStableHash;
		}
	}

	return (BestHash != 0) ? PromoteTreeByHash(BestHash, false) : nullptr;
}

void UC_ChoppableTreeSubsystem::NotifyTreeFelled(uint32 TreeStableHash)
{
	const int32* EntryIdxPtr = HashToEntryIndex.Find(TreeStableHash);
	if (!EntryIdxPtr || !ForestTrees.IsValidIndex(*EntryIdxPtr)) return;

	FC_ForestTreeEntry& Entry = ForestTrees[*EntryIdxPtr];
	Entry.bChopped = true;
	Entry.DaysSinceChopped = 0;
}

void UC_ChoppableTreeSubsystem::GatherFocalLocations(TArray<FVector>& OutFocalPoints) const
{
	OutFocalPoints.Reset();
	UWorld* World = GetWorld();
	if (!IsValid(World)) return;

	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* PC = It->Get();
		if (IsValid(PC) && IsValid(PC->GetPawn()))
		{
			OutFocalPoints.Add(PC->GetPawn()->GetActorLocation());
		}
	}

	for (TActorIterator<APawn> It(World); It; ++It)
	{
		const APawn* Pawn = *It;
		if (!IsValid(Pawn) || Pawn->IsPlayerControlled()) continue;
		if (Pawn->FindComponentByClass<UEGA_AgentComponent>())
		{
			OutFocalPoints.Add(Pawn->GetActorLocation());
		}
	}
}

void UC_ChoppableTreeSubsystem::TickProximityPromotion()
{
	UWorld* World = GetWorld();
	if (!IsValid(World) || World->GetNetMode() == NM_Client || ForestTrees.IsEmpty()) return;

	TArray<FVector> FocalPoints;
	GatherFocalLocations(FocalPoints);

	const float PromoteRadiusSq = FMath::Square(PromoteRadius);
	const float DemoteRadiusSq = FMath::Square(DemoteRadius);

	int32 StandingActiveCount = 0;
	TArray<uint32> HashesToRemove;
	for (const TPair<uint32, TWeakObjectPtr<AC_ChoppableTreeActor>>& Pair : ActiveTreeActorsByHash)
	{
		AC_ChoppableTreeActor* TreeActor = Pair.Value.Get();
		if (!IsValid(TreeActor))
		{
			HashesToRemove.Add(Pair.Key);
			continue;
		}

		if (TreeActor->GetTreeState() != EC_ChoppableTreeState::Standing) continue;

		++StandingActiveCount;
		if (!TreeActor->IsIntactUntouched() || TreeActor->IsStationOccupied()) continue;

		const FVector TreeLoc = TreeActor->GetActorLocation();
		bool bWithinDemote = false;
		for (const FVector& Focal : FocalPoints)
		{
			if (FVector::DistSquared2D(TreeLoc, Focal) <= DemoteRadiusSq)
			{
				bWithinDemote = true;
				break;
			}
		}

		if (!bWithinDemote)
		{
			TreeActor->SetRestoreHISMOnDestroy(true);
			TreeActor->Destroy();
			HashesToRemove.Add(Pair.Key);
			--StandingActiveCount;
		}
	}

	for (uint32 DeadHash : HashesToRemove)
	{
		ActiveTreeActorsByHash.Remove(DeadHash);
	}

	if (FocalPoints.IsEmpty() || StandingActiveCount >= MaxActiveStandingTrees) return;

	struct FCandidateTree
	{
		uint32 Hash = 0;
		float BestDistSq = FLT_MAX;
	};
	TArray<FCandidateTree> Candidates;

	for (const FC_ForestTreeEntry& Entry : ForestTrees)
	{
		if (Entry.bChopped || ActiveTreeActorsByHash.Contains(Entry.TreeStableHash)) continue;

		const FVector TreeLoc = Entry.OriginalWorldTransform.GetLocation();
		float MinDistSq = PromoteRadiusSq + 1.0f;
		for (const FVector& Focal : FocalPoints)
		{
			const float DistSq = FVector::DistSquared2D(TreeLoc, Focal);
			if (DistSq < MinDistSq) MinDistSq = DistSq;
		}

		if (MinDistSq <= PromoteRadiusSq)
		{
			Candidates.Add({ Entry.TreeStableHash, MinDistSq });
		}
	}

	Candidates.Sort([](const FCandidateTree& A, const FCandidateTree& B)
	{
		return A.BestDistSq < B.BestDistSq;
	});

	for (const FCandidateTree& Cand : Candidates)
	{
		if (StandingActiveCount >= MaxActiveStandingTrees) break;
		if (PromoteTreeByHash(Cand.Hash, false))
		{
			++StandingActiveCount;
		}
	}
}

void UC_ChoppableTreeSubsystem::HandleGlobalDayAdvanced(int32 NewDay, FName Reason, bool bIsNaturalRollover)
{
	UWorld* World = GetWorld();
	if (!IsValid(World) || World->GetNetMode() == NM_Client) return;

	int32 RegrownCount = 0;
	for (FC_ForestTreeEntry& Entry : ForestTrees)
	{
		if (!Entry.bChopped) continue;

		++Entry.DaysSinceChopped;
		if (Entry.DaysSinceChopped < FMath::Max(1, RegrowAfterDays)) continue;

		Entry.bChopped = false;
		Entry.DaysSinceChopped = 0;

		if (TWeakObjectPtr<AC_ChoppableTreeActor>* ActivePtr = ActiveTreeActorsByHash.Find(Entry.TreeStableHash))
		{
			if (AC_ChoppableTreeActor* StumpActor = ActivePtr->Get())
			{
				StumpActor->SetRestoreHISMOnDestroy(true);
				StumpActor->Destroy();
			}
			ActiveTreeActorsByHash.Remove(Entry.TreeStableHash);
		}
		else
		{
			SetLocalHISMInstanceHidden(Entry.TreeStableHash, false);
		}

		++RegrownCount;
	}

	if (RegrownCount > 0)
	{
		UE_LOG(LogOakhavenTown, Log, TEXT("[ChoppableTree] Day %d advanced: regrew %d chopped tree(s) back into HISM forest."),
			NewDay, RegrownCount);
	}
}

void UC_ChoppableTreeSubsystem::ExportChoppedTreeRecords(TArray<FC_ChoppedTreeSaveRecord>& OutRecords) const
{
	OutRecords.Reset();
	for (const FC_ForestTreeEntry& Entry : ForestTrees)
	{
		if (!Entry.bChopped) continue;
		FC_ChoppedTreeSaveRecord Rec;
		Rec.TreeHashSigned = static_cast<int32>(Entry.TreeStableHash);
		Rec.DaysSinceChopped = Entry.DaysSinceChopped;
		OutRecords.Add(Rec);
	}
}

void UC_ChoppableTreeSubsystem::ImportChoppedTreeRecords(const TArray<FC_ChoppedTreeSaveRecord>& InRecords)
{
	UWorld* World = GetWorld();
	if (!IsValid(World) || World->GetNetMode() == NM_Client) return;

	for (const FC_ChoppedTreeSaveRecord& Rec : InRecords)
	{
		const uint32 Hash = static_cast<uint32>(Rec.TreeHashSigned);
		const int32* EntryIdxPtr = HashToEntryIndex.Find(Hash);
		if (!EntryIdxPtr || !ForestTrees.IsValidIndex(*EntryIdxPtr)) continue;

		FC_ForestTreeEntry& Entry = ForestTrees[*EntryIdxPtr];
		Entry.bChopped = true;
		Entry.DaysSinceChopped = FMath::Max(0, Rec.DaysSinceChopped);
		PromoteTreeByHash(Hash, true);
	}
}
