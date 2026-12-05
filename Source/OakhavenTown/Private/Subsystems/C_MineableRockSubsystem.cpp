// Copyright @Cooker Dev

#include "Subsystems/C_MineableRockSubsystem.h"

#include "Actors/C_ChoppableTreeActor.h"
#include "Actors/C_MineableRockActor.h"
#include "Actors/C_SurvivalWorldActors.h"
#include "Actors/C_TownSurvivalActors.h"
#include "Components/EGA_AgentComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/Level.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInterface.h"
#include "OakhavenTownModule.h"
#include "Subsystems/UDSC_ControlSubsystem.h"
#include "TimerManager.h"

UC_MineableRockSubsystem* UC_MineableRockSubsystem::Get(const UObject* WorldContextObject)
{
	if (!WorldContextObject || !GEngine) return nullptr;
	UWorld* World = GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull);
	return World ? World->GetSubsystem<UC_MineableRockSubsystem>() : nullptr;
}

bool UC_MineableRockSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	if (!World) return false;
	return World->IsGameWorld();
}

EC_RockResourceType UC_MineableRockSubsystem::ResolveResourceTypeFromMesh(const UStaticMesh* Mesh)
{
	if (!IsValid(Mesh)) return EC_RockResourceType::Stone;

	const FString MeshName = Mesh->GetName();
	if (MeshName.Contains(TEXT("Crystal"), ESearchCase::IgnoreCase)) return EC_RockResourceType::MagicCrystal;
	if (MeshName.Contains(TEXT("Copper"), ESearchCase::IgnoreCase)) return EC_RockResourceType::CopperOre;
	if (MeshName.Contains(TEXT("Iron"), ESearchCase::IgnoreCase)) return EC_RockResourceType::IronOre;
	if (MeshName.Contains(TEXT("Coal"), ESearchCase::IgnoreCase)) return EC_RockResourceType::Coal;
	return EC_RockResourceType::Stone;
}

uint32 UC_MineableRockSubsystem::ComputeStableRockHash(const FVector& WorldLocation)
{
	const int32 QX = FMath::RoundToInt(WorldLocation.X * 0.1f);
	const int32 QY = FMath::RoundToInt(WorldLocation.Y * 0.1f);
	const int32 QZ = FMath::RoundToInt(WorldLocation.Z * 0.05f);
	uint32 H = HashCombine(GetTypeHash(QX), GetTypeHash(QY));
	H = HashCombine(H, GetTypeHash(QZ));
	return (H == 0) ? 1u : H;
}

uint32 UC_MineableRockSubsystem::ComputeStableComponentRockHash(
	const FVector& WorldLocation,
	FName ComponentName,
	FName MeshName)
{
	uint32 H = ComputeStableRockHash(WorldLocation);
	H = HashCombine(H, GetTypeHash(ComponentName));
	H = HashCombine(H, GetTypeHash(MeshName));
	return (H == 0) ? 1u : H;
}

void UC_MineableRockSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);

	BuildRockIndexFromWorld(InWorld);

	LevelAddedHandle = FWorldDelegates::LevelAddedToWorld.AddUObject(
		this, &UC_MineableRockSubsystem::HandleLevelAddedToWorld);

	if (InWorld.GetNetMode() == NM_Client) return;

	if (UUDSC_ControlSubsystem* UDSCSub = UUDSC_ControlSubsystem::Get(&InWorld))
	{
		DayAdvancedHandle = UDSCSub->OnDayAdvancedNative.AddUObject(
			this, &UC_MineableRockSubsystem::HandleGlobalDayAdvanced);
	}

	EnsurePromotionTimerStarted(InWorld);
}

void UC_MineableRockSubsystem::Deinitialize()
{
	if (LevelAddedHandle.IsValid())
	{
		FWorldDelegates::LevelAddedToWorld.Remove(LevelAddedHandle);
		LevelAddedHandle.Reset();
	}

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
	ActiveRockActorsByHash.Reset();
	IndexedMeshComponents.Reset();
	IndexedISMComponents.Reset();
	HashToEntryIndex.Reset();
	WorldRocks.Reset();

	Super::Deinitialize();
}

bool UC_MineableRockSubsystem::IsExcludedSourceActor(const AActor* Actor) const
{
	if (!IsValid(Actor)) return true;
	if (Actor->IsA<AC_MineableRockActor>()) return true;
	if (Actor->IsA<AC_MineableOreNodeActor>()) return true;
	if (Actor->IsA<AC_ForageableNodeActor>()) return true;
	if (Actor->IsA<AC_ForageBushActor>()) return true;
	if (Actor->IsA<AC_SurvivalCraftingStationActor>()) return true;
	if (Actor->IsA<AC_WaterWellActor>()) return true;
	if (Actor->IsA<AC_FishingSpotActor>()) return true;
	if (Actor->IsA<AC_ChoppableTreeActor>()) return true;
	if (Actor->IsA<AC_TownArmorySupplyActor>()) return true;
	if (Actor->IsA<APawn>()) return true;
	return false;
}

bool UC_MineableRockSubsystem::IsMineableRockMesh(const UStaticMesh* Mesh) const
{
	if (!IsValid(Mesh)) return false;

	const FString MeshName = Mesh->GetName();

	// 严禁误采地形峭壁、建筑石墙/石地板、桥梁、树木与植被
	static const TCHAR* ExcludedTokens[] = {
		TEXT("Cliff"), TEXT("Wall"), TEXT("Floor"), TEXT("Ceiling"), TEXT("Roof"),
		TEXT("Stair"), TEXT("Bridge"), TEXT("Road"), TEXT("Arch"), TEXT("Pillar"),
		TEXT("Column"), TEXT("Fence"), TEXT("Gate"), TEXT("Door"), TEXT("Window"),
		TEXT("House"), TEXT("Building"), TEXT("Mill"), TEXT("Dock"), TEXT("Pier"),
		TEXT("Modular"), TEXT("Well"), TEXT("Statue"), TEXT("Fountain"), TEXT("Tree"),
		TEXT("Stump"), TEXT("Bush"), TEXT("Grass"), TEXT("Flower"), TEXT("Mushroom"),
		TEXT("Wheat"), TEXT("Crop"), TEXT("Boat"), TEXT("Ship")
	};
	for (const TCHAR* Token : ExcludedTokens)
	{
		if (MeshName.Contains(Token, ESearchCase::IgnoreCase)) return false;
	}

	return MeshName.StartsWith(TEXT("SM_Rock_"), ESearchCase::IgnoreCase)
		|| MeshName.StartsWith(TEXT("SM_S_Rock_"), ESearchCase::IgnoreCase)
		|| MeshName.StartsWith(TEXT("SM_R_Rock_"), ESearchCase::IgnoreCase)
		|| MeshName.StartsWith(TEXT("SM_Stylized_Crystal_"), ESearchCase::IgnoreCase)
		|| MeshName.StartsWith(TEXT("SM_Crystal"), ESearchCase::IgnoreCase)
		|| MeshName.StartsWith(TEXT("SM_Boulder"), ESearchCase::IgnoreCase)
		|| MeshName.StartsWith(TEXT("SM_Ore"), ESearchCase::IgnoreCase)
		|| MeshName.Contains(TEXT("DEMOStone"), ESearchCase::IgnoreCase);
}

bool UC_MineableRockSubsystem::EvaluateRockSizeAndBounds(
	const UStaticMesh* Mesh,
	const FTransform& WorldTransform,
	const UStaticMeshComponent* OptionalComp,
	FVector& OutBoundsCenterWorld,
	float& OutBoundsRadiusXY) const
{
	if (!IsValid(Mesh)) return false;

	const FVector AbsScale = WorldTransform.GetScale3D().GetAbs();
	if (AbsScale.IsNearlyZero()) return false;
	if (WorldTransform.GetLocation().Z < -300.0f) return false;

	FVector BoxExtent = FVector::ZeroVector;
	if (IsValid(OptionalComp) && !OptionalComp->Bounds.BoxExtent.IsNearlyZero())
	{
		OutBoundsCenterWorld = OptionalComp->Bounds.Origin;
		BoxExtent = OptionalComp->Bounds.BoxExtent;
	}
	else
	{
		const FBoxSphereBounds LocalBounds = Mesh->GetBounds();
		OutBoundsCenterWorld = WorldTransform.TransformPosition(LocalBounds.Origin);
		BoxExtent = LocalBounds.BoxExtent * AbsScale;
	}

	// 按真实世界包围盒尺寸过滤（排除 2431~5310 cm 巨型外海礁石与 <35 cm 过小碎石；
	// 不按裸 Scale 上限拦截，避免误杀 BP_Rock_Cluster 内原始尺寸仅 ~18 cm、世界缩放 15~33× 的水晶子组件）
	const float MaxDim = (BoxExtent * 2.0f).GetMax();
	if (MaxDim < 35.0f || MaxDim > 1800.0f) return false;

	OutBoundsRadiusXY = FMath::Max(BoxExtent.X, BoxExtent.Y);
	return true;
}

void UC_MineableRockSubsystem::EnsurePromotionTimerStarted(UWorld& InWorld)
{
	if (InWorld.GetNetMode() == NM_Client || WorldRocks.IsEmpty()) return;
	if (InWorld.GetTimerManager().IsTimerActive(PromotionTimerHandle)) return;

	InWorld.GetTimerManager().SetTimer(
		PromotionTimerHandle,
		this,
		&UC_MineableRockSubsystem::TickProximityPromotion,
		FMath::Max(0.2f, PromotionPollIntervalSeconds),
		true,
		0.75f);
}

int32 UC_MineableRockSubsystem::IndexActorsForRocks(
	const TArray<AActor*>& Actors,
	const TArray<FVector>& PlacedMineableLocations)
{
	int32 AddedCount = 0;

	auto IsTooCloseToPlacedMineable = [&PlacedMineableLocations](const FVector& Loc) -> bool
	{
		for (const FVector& PlacedLoc : PlacedMineableLocations)
		{
			if (FVector::DistSquared(Loc, PlacedLoc) < FMath::Square(180.0f)) return true;
		}
		return false;
	};

	for (AActor* Actor : Actors)
	{
		if (IsExcludedSourceActor(Actor)) continue;

		// 1. 先检查 InstancedStaticMeshComponent / HISM 岩石实例
		TInlineComponentArray<UInstancedStaticMeshComponent*> ISMComps;
		Actor->GetComponents<UInstancedStaticMeshComponent>(ISMComps);
		for (UInstancedStaticMeshComponent* ISMComp : ISMComps)
		{
			if (!IsValid(ISMComp) || IndexedISMComponents.Contains(ISMComp)) continue;
			if (ISMComp->bHiddenInGame || !ISMComp->GetVisibleFlag()) continue;

			UStaticMesh* Mesh = ISMComp->GetStaticMesh();
			if (!IsMineableRockMesh(Mesh)) continue;

			IndexedISMComponents.Add(ISMComp);
			const EC_RockResourceType ResourceType = ResolveResourceTypeFromMesh(Mesh);
			const int32 NumInstances = ISMComp->GetInstanceCount();

			TArray<TWeakObjectPtr<UMaterialInterface>> OverrideMats;
			const int32 NumOverrideMats = ISMComp->GetNumOverrideMaterials();
			OverrideMats.Reserve(NumOverrideMats);
			for (int32 MatIdx = 0; MatIdx < NumOverrideMats; ++MatIdx)
			{
				OverrideMats.Add(ISMComp->OverrideMaterials.IsValidIndex(MatIdx) ? ISMComp->OverrideMaterials[MatIdx].Get() : nullptr);
			}

			for (int32 Idx = 0; Idx < NumInstances; ++Idx)
			{
				FTransform InstWorldXform;
				if (!ISMComp->GetInstanceTransform(Idx, InstWorldXform, true)) continue;

				FVector BoundsCenter = InstWorldXform.GetLocation();
				float BoundsRadiusXY = 0.0f;
				if (!EvaluateRockSizeAndBounds(Mesh, InstWorldXform, nullptr, BoundsCenter, BoundsRadiusXY)) continue;
				if (IsTooCloseToPlacedMineable(BoundsCenter)) continue;

				uint32 RockHash = ComputeStableComponentRockHash(InstWorldXform.GetLocation(), ISMComp->GetFName(), Mesh->GetFName());
				while (HashToEntryIndex.Contains(RockHash))
				{
					RockHash = (RockHash + 1u == 0u) ? 1u : (RockHash + 1u);
				}

				const int32 EntryIdx = WorldRocks.Num();
				FC_WorldRockEntry& Entry = WorldRocks.AddDefaulted_GetRef();
				Entry.RockStableHash = RockHash;
				Entry.SourceKind = EC_WorldRockSourceKind::InstancedMesh;
				Entry.SourceISMComponent = ISMComp;
				Entry.InstanceIndex = Idx;
				Entry.RockMesh = Mesh;
				Entry.OverrideMaterials = OverrideMats;
				Entry.OriginalWorldTransform = InstWorldXform;
				Entry.BoundsCenterWorld = BoundsCenter;
				Entry.BoundsRadiusXY = BoundsRadiusXY;
				Entry.ResourceType = ResourceType;
				HashToEntryIndex.Add(RockHash, EntryIdx);
				++AddedCount;
			}
		}

		// 2. 再检查普通 UStaticMeshComponent（覆盖独立 AStaticMeshActor 及 BP_Rock_Cluster_* 内的全部独立岩基与水晶子组件）
		TInlineComponentArray<UStaticMeshComponent*> MeshComps;
		Actor->GetComponents<UStaticMeshComponent>(MeshComps);
		const bool bIsStandaloneSMA = Actor->IsA<AStaticMeshActor>();

		for (UStaticMeshComponent* MeshComp : MeshComps)
		{
			if (!IsValid(MeshComp) || MeshComp->IsA<UInstancedStaticMeshComponent>()) continue;
			if (IndexedMeshComponents.Contains(MeshComp)) continue;
			if (MeshComp->bHiddenInGame || !MeshComp->GetVisibleFlag()) continue;

			UStaticMesh* Mesh = MeshComp->GetStaticMesh();
			if (!IsMineableRockMesh(Mesh)) continue;

			const FTransform CompWorldXform = MeshComp->GetComponentTransform();
			FVector BoundsCenter = CompWorldXform.GetLocation();
			float BoundsRadiusXY = 0.0f;
			if (!EvaluateRockSizeAndBounds(Mesh, CompWorldXform, MeshComp, BoundsCenter, BoundsRadiusXY)) continue;
			if (IsTooCloseToPlacedMineable(CompWorldXform.GetLocation())) continue;

			IndexedMeshComponents.Add(MeshComp);

			uint32 RockHash = bIsStandaloneSMA
				? ComputeStableRockHash(CompWorldXform.GetLocation())
				: ComputeStableComponentRockHash(CompWorldXform.GetLocation(), MeshComp->GetFName(), Mesh->GetFName());
			while (HashToEntryIndex.Contains(RockHash))
			{
				RockHash = (RockHash + 1u == 0u) ? 1u : (RockHash + 1u);
			}

			const int32 EntryIdx = WorldRocks.Num();
			FC_WorldRockEntry& Entry = WorldRocks.AddDefaulted_GetRef();
			Entry.RockStableHash = RockHash;
			Entry.SourceKind = EC_WorldRockSourceKind::StaticMeshComponent;
			Entry.SourceMeshComponent = MeshComp;
			Entry.RockMesh = Mesh;
			const int32 NumOverrideMats = MeshComp->GetNumOverrideMaterials();
			Entry.OverrideMaterials.Reserve(NumOverrideMats);
			for (int32 MatIdx = 0; MatIdx < NumOverrideMats; ++MatIdx)
			{
				Entry.OverrideMaterials.Add(MeshComp->OverrideMaterials.IsValidIndex(MatIdx) ? MeshComp->OverrideMaterials[MatIdx].Get() : nullptr);
			}
			Entry.OriginalWorldTransform = CompWorldXform;
			Entry.BoundsCenterWorld = BoundsCenter;
			Entry.BoundsRadiusXY = BoundsRadiusXY;
			Entry.ResourceType = ResolveResourceTypeFromMesh(Mesh);
			Entry.OriginalCollisionEnabled = MeshComp->GetCollisionEnabled();
			Entry.bOriginalHiddenInGame = MeshComp->bHiddenInGame;
			Entry.bOriginalVisible = MeshComp->GetVisibleFlag();
			HashToEntryIndex.Add(RockHash, EntryIdx);
			++AddedCount;
		}
	}

	return AddedCount;
}

void UC_MineableRockSubsystem::BuildRockIndexFromWorld(UWorld& InWorld)
{
	WorldRocks.Reset();
	HashToEntryIndex.Reset();
	IndexedMeshComponents.Reset();
	IndexedISMComponents.Reset();

	TArray<FVector> PlacedMineableLocations;
	TArray<AActor*> CandidateActors;
	for (TActorIterator<AActor> It(&InWorld); It; ++It)
	{
		AActor* Actor = *It;
		if (!IsValid(Actor)) continue;
		if (Actor->IsA<AC_MineableRockActor>())
		{
			PlacedMineableLocations.Add(Actor->GetActorLocation());
			continue;
		}
		CandidateActors.Add(Actor);
	}

	IndexActorsForRocks(CandidateActors, PlacedMineableLocations);

	int32 StoneCount = 0;
	int32 CrystalCount = 0;
	int32 OtherOreCount = 0;
	for (const FC_WorldRockEntry& Entry : WorldRocks)
	{
		if (Entry.ResourceType == EC_RockResourceType::MagicCrystal) ++CrystalCount;
		else if (Entry.ResourceType == EC_RockResourceType::Stone) ++StoneCount;
		else ++OtherOreCount;
	}

	UE_LOG(LogOakhavenTown, Log,
		TEXT("[MineableRockSubsystem] Indexed %d native mineable world rocks/crystals (Stone=%d, Crystal=%d, Ore=%d; skipped near %d placed mineables)."),
		WorldRocks.Num(), StoneCount, CrystalCount, OtherOreCount, PlacedMineableLocations.Num());
}

void UC_MineableRockSubsystem::RefreshRockIndexFromWorld()
{
	UWorld* World = GetWorld();
	if (!IsValid(World)) return;

	TArray<FVector> PlacedMineableLocations;
	TArray<AActor*> CandidateActors;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		AActor* Actor = *It;
		if (!IsValid(Actor)) continue;
		if (Actor->IsA<AC_MineableRockActor>())
		{
			PlacedMineableLocations.Add(Actor->GetActorLocation());
			continue;
		}
		CandidateActors.Add(Actor);
	}

	const int32 NewlyIndexed = IndexActorsForRocks(CandidateActors, PlacedMineableLocations);
	if (NewlyIndexed > 0)
	{
		UE_LOG(LogOakhavenTown, Log, TEXT("[MineableRockSubsystem] Refresh indexed %d additional rock/crystal entries (total=%d)."),
			NewlyIndexed, WorldRocks.Num());
	}
	EnsurePromotionTimerStarted(*World);
}

void UC_MineableRockSubsystem::HandleLevelAddedToWorld(ULevel* InLevel, UWorld* InWorld)
{
	if (!IsValid(InLevel) || InWorld != GetWorld()) return;

	TArray<FVector> PlacedMineableLocations;
	for (TActorIterator<AC_MineableRockActor> It(InWorld); It; ++It)
	{
		if (IsValid(*It)) PlacedMineableLocations.Add(It->GetActorLocation());
	}

	TArray<AActor*> LevelActors;
	LevelActors.Reserve(InLevel->Actors.Num());
	for (AActor* Actor : InLevel->Actors)
	{
		if (IsValid(Actor)) LevelActors.Add(Actor);
	}

	const int32 NewlyIndexed = IndexActorsForRocks(LevelActors, PlacedMineableLocations);
	if (NewlyIndexed > 0)
	{
		UE_LOG(LogOakhavenTown, Log, TEXT("[MineableRockSubsystem] Streamed level '%s' added %d native rock/crystal entries (total=%d)."),
			*GetNameSafe(InLevel->GetOuter()), NewlyIndexed, WorldRocks.Num());
	}
	EnsurePromotionTimerStarted(*InWorld);
}

void UC_MineableRockSubsystem::GetIndexedRockHashes(TArray<uint32>& OutHashes) const
{
	OutHashes.Reset(WorldRocks.Num());
	for (const FC_WorldRockEntry& Entry : WorldRocks)
	{
		OutHashes.Add(Entry.RockStableHash);
	}
}

bool UC_MineableRockSubsystem::SetLocalSourceRockHidden(uint32 RockStableHash, bool bHide)
{
	const int32* EntryIdxPtr = HashToEntryIndex.Find(RockStableHash);
	if (!EntryIdxPtr || !WorldRocks.IsValidIndex(*EntryIdxPtr)) return false;

	FC_WorldRockEntry& Entry = WorldRocks[*EntryIdxPtr];
	if (Entry.bLocallyHidden == bHide) return true;

	if (Entry.SourceKind == EC_WorldRockSourceKind::InstancedMesh)
	{
		UInstancedStaticMeshComponent* ISMComp = Entry.SourceISMComponent.Get();
		if (!IsValid(ISMComp) || Entry.InstanceIndex < 0 || Entry.InstanceIndex >= ISMComp->GetInstanceCount()) return false;

		FTransform TargetTransform = Entry.OriginalWorldTransform;
		if (bHide)
		{
			const FVector OrigLoc = Entry.OriginalWorldTransform.GetLocation();
			TargetTransform.SetLocation(FVector(OrigLoc.X, OrigLoc.Y, -50000.0f));
			TargetTransform.SetScale3D(FVector::ZeroVector);
		}
		const bool bUpdated = ISMComp->UpdateInstanceTransform(Entry.InstanceIndex, TargetTransform, true, true, true);
		if (bUpdated) Entry.bLocallyHidden = bHide;
		return bUpdated;
	}

	UStaticMeshComponent* MeshComp = Entry.SourceMeshComponent.Get();
	if (!IsValid(MeshComp)) return false;

	if (bHide)
	{
		// 仅隐藏单个子组件（bPropagateToChildren=false），绝不影响蓝图岩群内同级或挂载的其他组件
		MeshComp->SetVisibility(false, false);
		MeshComp->SetHiddenInGame(true, false);
		MeshComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
	else
	{
		MeshComp->SetVisibility(Entry.bOriginalVisible, false);
		MeshComp->SetHiddenInGame(Entry.bOriginalHiddenInGame, false);
		MeshComp->SetCollisionEnabled(Entry.OriginalCollisionEnabled);
	}

	Entry.bLocallyHidden = bHide;
	return true;
}

AC_MineableRockActor* UC_MineableRockSubsystem::PromoteRockByHash(uint32 RockStableHash, bool bStartDepleted)
{
	UWorld* World = GetWorld();
	if (!IsValid(World) || World->GetNetMode() == NM_Client) return nullptr;

	if (const TWeakObjectPtr<AC_MineableRockActor>* Existing = ActiveRockActorsByHash.Find(RockStableHash))
	{
		if (Existing->IsValid()) return Existing->Get();
		ActiveRockActorsByHash.Remove(RockStableHash);
	}

	const int32* EntryIdxPtr = HashToEntryIndex.Find(RockStableHash);
	if (!EntryIdxPtr || !WorldRocks.IsValidIndex(*EntryIdxPtr)) return nullptr;

	FC_WorldRockEntry& Entry = WorldRocks[*EntryIdxPtr];
	UStaticMesh* Mesh = Entry.RockMesh.Get();
	if (!IsValid(Mesh)) return nullptr;

	const FTransform SpawnXform(Entry.OriginalWorldTransform.GetRotation(), Entry.OriginalWorldTransform.GetLocation(), FVector::OneVector);
	AC_MineableRockActor* Spawned = World->SpawnActorDeferred<AC_MineableRockActor>(
		AC_MineableRockActor::StaticClass(),
		SpawnXform,
		nullptr,
		nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!IsValid(Spawned)) return nullptr;

	TArray<UMaterialInterface*> ResolvedOverrides;
	ResolvedOverrides.Reserve(Entry.OverrideMaterials.Num());
	for (const TWeakObjectPtr<UMaterialInterface>& MatPtr : Entry.OverrideMaterials)
	{
		ResolvedOverrides.Add(MatPtr.Get());
	}

	Spawned->InitializeFromWorldRockEntry(
		RockStableHash,
		Mesh,
		Entry.OriginalWorldTransform.GetScale3D(),
		Entry.ResourceType,
		bStartDepleted || Entry.bDepleted,
		ResolvedOverrides);
	Spawned->FinishSpawning(SpawnXform);

	ActiveRockActorsByHash.Add(RockStableHash, Spawned);
	return Spawned;
}

AC_MineableRockActor* UC_MineableRockSubsystem::PromoteNearestRockForNPC(const FVector& SearchOrigin, float MaxSearchRadius)
{
	const float SafeMaxDist = FMath::Max(100.0f, MaxSearchRadius);
	float BestDist = SafeMaxDist;
	uint32 BestHash = 0;

	for (const FC_WorldRockEntry& Entry : WorldRocks)
	{
		if (Entry.bDepleted) continue;
		const float EdgeDist = FMath::Max(0.0f, FVector::Dist(SearchOrigin, Entry.BoundsCenterWorld) - Entry.BoundsRadiusXY);
		if (EdgeDist < BestDist)
		{
			BestDist = EdgeDist;
			BestHash = Entry.RockStableHash;
		}
	}

	if (BestHash == 0) return nullptr;
	return PromoteRockByHash(BestHash, false);
}

void UC_MineableRockSubsystem::NotifyRockDepleted(uint32 RockStableHash)
{
	const int32* EntryIdxPtr = HashToEntryIndex.Find(RockStableHash);
	if (!EntryIdxPtr || !WorldRocks.IsValidIndex(*EntryIdxPtr)) return;

	FC_WorldRockEntry& Entry = WorldRocks[*EntryIdxPtr];
	Entry.bDepleted = true;
	Entry.DaysSinceDepleted = 0;
}

void UC_MineableRockSubsystem::ExportMinedRockRecords(TArray<FC_MinedRockSaveRecord>& OutRecords) const
{
	OutRecords.Reset();
	for (const FC_WorldRockEntry& Entry : WorldRocks)
	{
		if (!Entry.bDepleted) continue;
		FC_MinedRockSaveRecord Rec;
		Rec.RockHashSigned = static_cast<int32>(Entry.RockStableHash);
		Rec.DaysSinceMined = Entry.DaysSinceDepleted;
		OutRecords.Add(Rec);
	}
}

void UC_MineableRockSubsystem::ImportMinedRockRecords(const TArray<FC_MinedRockSaveRecord>& InRecords)
{
	UWorld* World = GetWorld();
	if (!IsValid(World) || World->GetNetMode() == NM_Client) return;

	for (const FC_MinedRockSaveRecord& Rec : InRecords)
	{
		const uint32 Hash = static_cast<uint32>(Rec.RockHashSigned);
		const int32* EntryIdxPtr = HashToEntryIndex.Find(Hash);
		if (!EntryIdxPtr || !WorldRocks.IsValidIndex(*EntryIdxPtr)) continue;

		FC_WorldRockEntry& Entry = WorldRocks[*EntryIdxPtr];
		Entry.bDepleted = true;
		Entry.DaysSinceDepleted = FMath::Max(0, Rec.DaysSinceMined);
		PromoteRockByHash(Hash, true);
	}
}

void UC_MineableRockSubsystem::GatherFocalLocations(TArray<FVector>& OutFocalPoints) const
{
	OutFocalPoints.Reset();
	const UWorld* World = GetWorld();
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

void UC_MineableRockSubsystem::TickProximityPromotion()
{
	UWorld* World = GetWorld();
	if (!IsValid(World) || World->GetNetMode() == NM_Client || WorldRocks.IsEmpty()) return;

	TArray<FVector> FocalPoints;
	GatherFocalLocations(FocalPoints);
	if (FocalPoints.IsEmpty()) return;

	int32 StandingActiveCount = 0;
	TArray<uint32> HashesToDemote;

	for (auto It = ActiveRockActorsByHash.CreateIterator(); It; ++It)
	{
		AC_MineableRockActor* RockActor = It.Value().Get();
		if (!IsValid(RockActor))
		{
			It.RemoveCurrent();
			continue;
		}
		if (RockActor->GetRockState() != EC_MineableRockState::Intact) continue;

		++StandingActiveCount;
		if (!RockActor->IsIntactUntouched() || RockActor->IsStationOccupied()) continue;

		FVector RefCenter = RockActor->GetActorLocation();
		float RefRadiusXY = 0.0f;
		if (const int32* EntryIdxPtr = HashToEntryIndex.Find(It.Key()))
		{
			if (WorldRocks.IsValidIndex(*EntryIdxPtr))
			{
				RefCenter = WorldRocks[*EntryIdxPtr].BoundsCenterWorld;
				RefRadiusXY = WorldRocks[*EntryIdxPtr].BoundsRadiusXY;
			}
		}

		float MinEdgeDist = TNumericLimits<float>::Max();
		for (const FVector& Focal : FocalPoints)
		{
			const float EdgeDist = FMath::Max(0.0f, FVector::Dist(RefCenter, Focal) - RefRadiusXY);
			MinEdgeDist = FMath::Min(MinEdgeDist, EdgeDist);
		}
		if (MinEdgeDist > DemoteRadius)
		{
			HashesToDemote.Add(It.Key());
		}
	}

	for (const uint32 Hash : HashesToDemote)
	{
		if (const TWeakObjectPtr<AC_MineableRockActor>* Found = ActiveRockActorsByHash.Find(Hash))
		{
			if (AC_MineableRockActor* Actor = Found->Get())
			{
				Actor->PrepareSourceRestoreForDestroy();
				Actor->Destroy();
			}
			ActiveRockActorsByHash.Remove(Hash);
			--StandingActiveCount;
		}
	}

	if (StandingActiveCount >= MaxActiveStandingRocks) return;

	struct FRockCandidate
	{
		uint32 Hash = 0;
		float EdgeDist = 0.0f;
	};
	TArray<FRockCandidate> Candidates;

	for (const FC_WorldRockEntry& Entry : WorldRocks)
	{
		if (Entry.bDepleted || ActiveRockActorsByHash.Contains(Entry.RockStableHash)) continue;

		float MinEdgeDist = TNumericLimits<float>::Max();
		for (const FVector& Focal : FocalPoints)
		{
			const float EdgeDist = FMath::Max(0.0f, FVector::Dist(Entry.BoundsCenterWorld, Focal) - Entry.BoundsRadiusXY);
			MinEdgeDist = FMath::Min(MinEdgeDist, EdgeDist);
		}
		if (MinEdgeDist <= PromoteRadius)
		{
			Candidates.Add({ Entry.RockStableHash, MinEdgeDist });
		}
	}

	Candidates.Sort([](const FRockCandidate& A, const FRockCandidate& B) { return A.EdgeDist < B.EdgeDist; });

	const int32 Budget = FMath::Max(0, MaxActiveStandingRocks - StandingActiveCount);
	const int32 Count = FMath::Min(Budget, Candidates.Num());
	for (int32 i = 0; i < Count; ++i)
	{
		PromoteRockByHash(Candidates[i].Hash, false);
	}
}

void UC_MineableRockSubsystem::HandleGlobalDayAdvanced(int32 NewDay, FName Reason, bool bIsNaturalRollover)
{
	UWorld* World = GetWorld();
	if (!IsValid(World) || World->GetNetMode() == NM_Client) return;

	int32 RegrownCount = 0;
	for (FC_WorldRockEntry& Entry : WorldRocks)
	{
		if (!Entry.bDepleted) continue;
		++Entry.DaysSinceDepleted;
		if (Entry.DaysSinceDepleted < FMath::Max(1, RegrowAfterDays)) continue;

		Entry.bDepleted = false;
		Entry.DaysSinceDepleted = 0;
		++RegrownCount;

		if (const TWeakObjectPtr<AC_MineableRockActor>* Found = ActiveRockActorsByHash.Find(Entry.RockStableHash))
		{
			if (AC_MineableRockActor* Actor = Found->Get())
			{
				Actor->PrepareSourceRestoreForDestroy();
				Actor->Destroy();
			}
			ActiveRockActorsByHash.Remove(Entry.RockStableHash);
		}
		else
		{
			SetLocalSourceRockHidden(Entry.RockStableHash, false);
		}
	}

	if (RegrownCount > 0)
	{
		UE_LOG(LogOakhavenTown, Log, TEXT("[MineableRockSubsystem] Day %d: regrew %d depleted world rocks."), NewDay, RegrownCount);
	}
}
