// Copyright Epic Games, Inc. All Rights Reserved.

#include "Components/HB_ActorLayoutRendererComponent.h"

#include "Components/StaticMeshComponent.h"
#include "Data/HB_AssetDefinitions.h"
#include "Engine/AssetManager.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "Subsystems/HBF_FarmingSubsystem.h"
#include "Data/HBF_PlantAssetDefinition.h"
#include "HomelandBuilderLog.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Components/HB_BuildReplicationComponent.h"
#include "Types/HB_ReplicationTypes.h"
#include "Modules/HB_Rule_RequireSnap.h"
#include "Subsystems/HB_SnapRegistry.h"
#include "Components/HB_SnapProviderComponent.h"
#include "Actors/HB_PlacedActorBase.h"
#include "Ports/HB_PlacedActorInterface.h"
#include "Actors/HB_ParcelRuntimeActor.h"
#include "Actors/HBF_SoilActor.h"
#include "Subsystems/HB_BuildAssetRegistry.h"
#include "Subsystems/HB_LayoutPresentationSubsystem.h"
#include "UObject/UnrealType.h"

namespace
{
	FTransform MakeActorTransform(const FPlacedObjectItem& Item)
	{
		const FVector SafeScale = Item.Scale3D.IsNearlyZero() ? FVector::OneVector : FVector(Item.Scale3D);
		return FTransform(Item.Rotation, Item.Location, SafeScale);
	}

	void SyncPlantDataFromRenderedItem(
		UWorld* World,
		UHB_BuildReplicationComponent* RepComp,
		const FPlacedObjectItem& Item,
		const UHBF_PlantAssetDefinition* PlantDefinition)
	{
		if (!World || !PlantDefinition)
		{
			return;
		}

		UHBF_FarmingSubsystem* FarmSubsystem = World->GetSubsystem<UHBF_FarmingSubsystem>();
		if (!FarmSubsystem)
		{
			return;
		}

		FHBF_PlantInstanceData PlantData;
		FarmSubsystem->GetPlantData(Item.GetObjectId(), PlantData);
		PlantData.OwningObjectId = Item.GetObjectId();
		PlantData.AssetId = Item.AssetId;

		// ------------------------------------------------------------------
		// VariantBits 是作物状态的**唯一网络通道**：FarmingSubsystem 的 PlantInstances 只在
		// 权威端演算，客户端靠这里从复制下来的 VariantBits 反推出足够驱动 UI 的本地镜像。
		// ------------------------------------------------------------------
		const int32 VariantBits = static_cast<int32>(Item.VariantBits);
		const bool bHasAuthority = World->GetNetMode() != NM_Client;
		if (!bHasAuthority) FarmSubsystem->SyncClientSeasonFromVariantBits(VariantBits);

		const bool bIsDeadByFlag = HBF_CropVariantFlags::IsDead(VariantBits);
		const bool bIsDeadByDef = (PlantDefinition->DeadVariantBits >= 0 && VariantBits == PlantDefinition->DeadVariantBits);
		if (bIsDeadByFlag || bIsDeadByDef)
		{
			PlantData.bIsDead = true;
			PlantData.bIsReadyToHarvest = false;
		}
		else
		{
			const int32 GrowthDays = FMath::Max(1, PlantDefinition->GrowthDaysPerStage);
			const int32 NumStages = FMath::Max(1, PlantDefinition->NumGrowthStages);
			const int32 Stage = FMath::Clamp(HBF_CropVariantFlags::GetStage(VariantBits), 0, NumStages - 1);
			PlantData.bIsReadyToHarvest = HBF_CropVariantFlags::IsReady(VariantBits);

			if (bHasAuthority)
			{
				// 权威端 DaysGrown 才是真值（阶段内的零头不能被反推值抹掉）。
				PlantData.DaysGrown = FMath::Max(PlantData.DaysGrown, Stage * GrowthDays);
			}
			else
			{
				// 客户端直接对齐到阶段值 —— 不能用 Max：再生作物收获后阶段会**回退**，
				// 用 Max 会让客户端永远停在「已成熟」，收获提示再也消不掉。
				PlantData.DaysGrown = Stage * GrowthDays;
				PlantData.bIsDead = false;
				if (!PlantData.bIsReadyToHarvest && PlantDefinition->CropCategory == EHBF_CropCategory::Basic && Stage >= NumStages - 1)
				{
					PlantData.bIsReadyToHarvest = true;
				}
			}
		}

		if (RepComp)
		{
			if (const AParcelRuntimeActor* Parcel = RepComp->GetOwningParcel())
			{
				PlantData.OwningParcel = Parcel->GetParcelDefinition().ParcelId;
			}
		}

		if (!PlantData.OwningProviderId.IsValid())
		{
			// 客户端反向解析 Provider：用资产上的第一个 RequireSnap rule 找匹配 socket，
			// 匹配命中则把 ProviderId 写到 PlantData（与 server 端的 HandleAuthorityPlacementCommitted 保持一致）。
			if (UHB_SnapRegistry* SnapRegistry = World->GetSubsystem<UHB_SnapRegistry>())
			{
				if (Item.AttachedSocketHandle.IsValid())
				{
					PlantData.OwningProviderId = Item.AttachedSocketHandle.ProviderId;
					if (!SnapRegistry->OccupySocket(Item.AttachedSocketHandle, Item.GetObjectId()))
					{
						// 客户端 FastArray 乱序到达时，子植物可能先于父土壤注册；排队等待父 Provider 注册时自动重放 (P0-02)
						SnapRegistry->RegisterPendingOccupancy(Item.AttachedSocketHandle, Item.GetObjectId());
					}
				}
				else if (UBuildingAssetDefinition* AnyDef = const_cast<UHBF_PlantAssetDefinition*>(PlantDefinition))
				{
					for (UBuildPlacementRuleBase* Rule : AnyDef->PlacementRules)
					{
						if (UHB_Rule_RequireSnap* RequireSnap = Cast<UHB_Rule_RequireSnap>(Rule))
						{
							FHB_SnapSocketHandle Handle;
							FTransform Unused;
							if (SnapRegistry->FindCompatibleSocket(
								Item.Location,
								RequireSnap->AttachDirection,
								RequireSnap->RequiredSocketCategoryTag,
								RequireSnap->SearchDistance,
								Handle, Unused))
							{
								PlantData.OwningProviderId = Handle.ProviderId;
								// 客户端也尝试 OccupySocket（同 attacher 幂等；与 server 端一致）。
								SnapRegistry->OccupySocket(Handle, Item.GetObjectId());
								break;
							}
						}
					}
				}
			}
		}
		FarmSubsystem->SetPlantData(Item.GetObjectId(), PlantData);
	}
}

UHB_ActorLayoutRendererComponent::UHB_ActorLayoutRendererComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(false);
}

void UHB_ActorLayoutRendererComponent::BeginPlay()
{
	Super::BeginPlay();
}

void UHB_ActorLayoutRendererComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	UnbindReplicationComponent();
	ResetRendering();
	Super::EndPlay(EndPlayReason);
}

bool UHB_ActorLayoutRendererComponent::ShouldSkipDueToNetMode() const
{
	if (!bSkipOnDedicatedServer)
	{
		return false;
	}

	const UWorld* World = GetWorld();
	return World && World->GetNetMode() == NM_DedicatedServer;
}

void UHB_ActorLayoutRendererComponent::BindToReplicationComponent(UHB_BuildReplicationComponent* InReplicationComponent)
{
	if (CachedReplicationComponent.Get() == InReplicationComponent)
	{
		return;
	}

	UnbindReplicationComponent();
	ResetRendering();

	if (!InReplicationComponent)
	{
		return;
	}

	if (ShouldSkipDueToNetMode())
	{
		UE_LOG(LogHomelandBuilder, Verbose, TEXT("ActorLayoutRenderer: skipping bind on dedicated server."));
		return;
	}

	CachedReplicationComponent = InReplicationComponent;
	AddedHandle = InReplicationComponent->OnItemAdded.AddUObject(this, &UHB_ActorLayoutRendererComponent::HandleItemAdded);
	ChangedHandle = InReplicationComponent->OnItemChanged.AddUObject(this, &UHB_ActorLayoutRendererComponent::HandleItemChanged);
	RemovedHandle = InReplicationComponent->OnItemRemoved.AddUObject(this, &UHB_ActorLayoutRendererComponent::HandleItemRemoved);

	// Initial sync: replay the current FastArray contents through the standard add path.
	const int32 InitialCount = InReplicationComponent->GetItemCount();
	if (InitialCount > 0)
	{
		const FBuildLayoutState Initial = InReplicationComponent->BuildLayoutSnapshot();
		for (const FPlacedObjectRecord& Record : Initial.PlacedObjects)
		{
			FPlacedObjectItem Item;
			HB_ReplicationConv::ToItem(Record, Item);
			SpawnActorForItem(Item);
		}
	}

	UE_LOG(LogHomelandBuilder, Verbose,
		TEXT("ActorLayoutRenderer: bound to replication component '%s' (initial=%d)."),
		*GetNameSafe(InReplicationComponent),
		InitialCount);
}

void UHB_ActorLayoutRendererComponent::UnbindReplicationComponent()
{
	if (UHB_BuildReplicationComponent* Component = CachedReplicationComponent.Get())
	{
		if (AddedHandle.IsValid())
		{
			Component->OnItemAdded.Remove(AddedHandle);
		}
		if (ChangedHandle.IsValid())
		{
			Component->OnItemChanged.Remove(ChangedHandle);
		}
		if (RemovedHandle.IsValid())
		{
			Component->OnItemRemoved.Remove(RemovedHandle);
		}
	}

	AddedHandle.Reset();
	ChangedHandle.Reset();
	RemovedHandle.Reset();
	CachedReplicationComponent.Reset();
}

void UHB_ActorLayoutRendererComponent::ResetRendering()
{
	UHB_LayoutPresentationSubsystem* PresentationSub = GetWorld() ? GetWorld()->GetSubsystem<UHB_LayoutPresentationSubsystem>() : nullptr;
	for (TPair<FGuid, TWeakObjectPtr<AActor>>& Pair : SpawnedActors)
	{
		if (AActor* Actor = Pair.Value.Get())
		{
			NotifyOnRemovedFromLayout(Actor);
			Actor->Destroy();
		}
		if (PresentationSub)
		{
			PresentationSub->ApplyObjectRemoved(FPlacedObjectId(Pair.Key));
		}
	}
	SpawnedActors.Reset();
	CachedItemStates.Reset();
	UnclaimedLevelActors.Reset();
	bLevelActorIndexBuilt = false;
}

void UHB_ActorLayoutRendererComponent::EnsureLevelActorIndex(UWorld* World)
{
	if (bLevelActorIndexBuilt || !World) return;
	bLevelActorIndexBuilt = true;
	UnclaimedLevelActors.Reset();
	for (TActorIterator<AHB_PlacedActorBase> It(World); It; ++It)
	{
		AHB_PlacedActorBase* ExistingPlaced = *It;
		if (!IsValid(ExistingPlaced)) continue;
		const FGuid PlacedId = ExistingPlaced->GetPlacedObjectId();
		if (PlacedId.IsValid() && !SpawnedActors.Contains(PlacedId))
		{
			UnclaimedLevelActors.Add(PlacedId, ExistingPlaced);
		}
	}
}

AActor* UHB_ActorLayoutRendererComponent::FindSpawnedActor(const FGuid& PlacedObjectId) const
{
	if (const TWeakObjectPtr<AActor>* Found = SpawnedActors.Find(PlacedObjectId))
	{
		return Found->Get();
	}
	return nullptr;
}

UBuildingAssetDefinition* UHB_ActorLayoutRendererComponent::ResolveDefinition(const FPrimaryAssetId& AssetId) const
{
	if (!AssetId.IsValid()) return nullptr;
	if (UHB_BuildAssetRegistry* Registry = UHB_BuildAssetRegistry::Get(this))
	{
		if (UBuildingAssetDefinition* Cached = const_cast<UBuildingAssetDefinition*>(Registry->FindAssetDefinition(AssetId))) return Cached;
	}
	const FSoftObjectPath AssetPath = UAssetManager::Get().GetPrimaryAssetPath(AssetId);
	if (!AssetPath.IsValid()) return nullptr;
	return Cast<UBuildingAssetDefinition>(AssetPath.TryLoad());
}

UClass* UHB_ActorLayoutRendererComponent::ResolveActorClass(const UBuildingAssetDefinition& Definition) const
{
	if (Definition.RenderMode != EHB_RenderMode::Actor)
	{
		return nullptr;
	}
	if (Definition.ActorClass.IsNull())
	{
		return nullptr;
	}
	return Definition.ActorClass.LoadSynchronous();
}

void UHB_ActorLayoutRendererComponent::HandleItemAdded(UHB_BuildReplicationComponent* InComponent, const FPlacedObjectItem& Item)
{
	(void)InComponent;
	SpawnActorForItem(Item);
}

void UHB_ActorLayoutRendererComponent::HandleItemChanged(UHB_BuildReplicationComponent* InComponent, const FPlacedObjectItem& Item)
{
	(void)InComponent;
	if (ShouldSkipDueToNetMode())
	{
		return;
	}

	if (TWeakObjectPtr<AActor>* Existing = SpawnedActors.Find(Item.InstanceId))
	{
		if (AActor* SpawnedActor = Existing->Get())
		{
			const FHB_CachedRenderedItemState* PrevState = CachedItemStates.Find(Item.InstanceId);
			const bool bVariantChanged = !PrevState || !PrevState->bValid || PrevState->VariantBits != Item.VariantBits;
			const bool bRuntimeStateChanged = !PrevState || !PrevState->bValid || PrevState->RuntimeState != Item.RuntimeState;
			UpdateActorForItem(Item, SpawnedActor, bVariantChanged, bRuntimeStateChanged);
			return;
		}
		// Stale entry: fall through and re-spawn.
		SpawnedActors.Remove(Item.InstanceId);
		CachedItemStates.Remove(Item.InstanceId);
	}

	SpawnActorForItem(Item);
}

void UHB_ActorLayoutRendererComponent::HandleItemRemoved(UHB_BuildReplicationComponent* InComponent, const FPlacedObjectItem& Item)
{
	(void)InComponent;
	if (UBuildingAssetDefinition* Definition = ResolveDefinition(Item.AssetId))
	{
		if (Cast<UHBF_PlantAssetDefinition>(Definition))
		{
			if (UWorld* RemovedWorld = GetWorld())
			{
				if (UHBF_FarmingSubsystem* FarmSubsystem = RemovedWorld->GetSubsystem<UHBF_FarmingSubsystem>())
				{
					FHBF_PlantInstanceData PlantData;
					if (FarmSubsystem->GetPlantData(Item.GetObjectId(), PlantData))
					{
						if (UHB_SnapRegistry* SnapRegistry = RemovedWorld->GetSubsystem<UHB_SnapRegistry>())
						{
							SnapRegistry->ReleaseSocketByAttachment(PlantData.OwningProviderId, Item.GetObjectId());
						}
						FarmSubsystem->RemovePlantData(Item.GetObjectId());
					}
				}
			}
		}
		else
		{
			if (UWorld* RemovedWorld = GetWorld())
			{
				if (UHB_SnapRegistry* SnapRegistry = RemovedWorld->GetSubsystem<UHB_SnapRegistry>())
				{
					SnapRegistry->ReleaseAttachment(Item.GetObjectId());
					if (Item.AttachedSocketHandle.IsValid())
					{
						SnapRegistry->ReleaseSocket(Item.AttachedSocketHandle, Item.GetObjectId());
					}
				}
			}
		}
	}
	DespawnActorForGuid(Item.InstanceId);
}

void UHB_ActorLayoutRendererComponent::SpawnActorForItem(const FPlacedObjectItem& Item)
{
	if (ShouldSkipDueToNetMode())
	{
		return;
	}

	UBuildingAssetDefinition* Definition = ResolveDefinition(Item.AssetId);
	if (!Definition || Definition->RenderMode != EHB_RenderMode::Actor)
	{
		// ISM-mode assets are handled by UHB_InstancedLayoutRendererComponent.
		return;
	}

	if (SpawnedActors.Contains(Item.InstanceId))
	{
		// Defensive: treat as update.
		if (AActor* Existing = SpawnedActors.FindRef(Item.InstanceId).Get())
		{
			UpdateActorForItem(Item, Existing, /*bForceNotifyVariant*/ true, /*bForceNotifyRuntimeState*/ true);
			return;
		}
		SpawnedActors.Remove(Item.InstanceId);
	}

	UClass* ActorClass = ResolveActorClass(*Definition);
	if (!ActorClass)
	{
		UE_LOG(LogHomelandBuilder, Warning,
			TEXT("ActorLayoutRenderer: failed to resolve ActorClass for asset=%s (RenderMode=Actor); instance %s skipped."),
			*Item.AssetId.ToString(),
			*Item.InstanceId.ToString(EGuidFormats::DigitsWithHyphensInBraces));
		return;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	const FTransform SpawnTransform = MakeActorTransform(Item);
	EnsureLevelActorIndex(World);

	AActor* SpawnedActor = nullptr;
	TWeakObjectPtr<AActor> ClaimedWeak;
	if (UnclaimedLevelActors.RemoveAndCopyValue(Item.InstanceId, ClaimedWeak))
	{
		if (AActor* ExistingPlaced = ClaimedWeak.Get())
		{
			if (IsValid(ExistingPlaced))
			{
				SpawnedActor = ExistingPlaced;
				SpawnedActor->SetOwner(GetOwner());
				if (SpawnedActor->GetIsReplicated())
				{
					UE_LOG(LogHomelandBuilder, Error,
						TEXT("ActorLayoutRenderer: Adopted Actor class %s is configured as replicated! Forcing bReplicates = false."),
						*ActorClass->GetName());
					SpawnedActor->SetReplicates(false);
				}
			}
		}
	}

	if (!SpawnedActor)
	{
		// 使用 SpawnActorDeferred 在 FinishSpawning/BeginPlay 与网络注册之前先关闭 bReplicates，防止客户端产生重复复制 Actor (P1-18)
		SpawnedActor = World->SpawnActorDeferred<AActor>(
			ActorClass,
			SpawnTransform,
			GetOwner(),
			nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (SpawnedActor)
		{
			if (SpawnedActor->GetIsReplicated())
			{
				UE_LOG(LogHomelandBuilder, Error,
					TEXT("ActorLayoutRenderer: Spawned Actor class %s is configured as replicated! Placing replicated actors inside local FastArray renderer will cause duplicates. Forcing bReplicates = false before FinishSpawning."),
					*ActorClass->GetName());
				SpawnedActor->SetReplicates(false);
			}
			SpawnedActor->FinishSpawning(SpawnTransform);
		}
	}
	if (!SpawnedActor)
	{
		UE_LOG(LogHomelandBuilder, Warning,
			TEXT("ActorLayoutRenderer: SpawnActor failed for class=%s instance=%s."),
			*ActorClass->GetName(),
			*Item.InstanceId.ToString(EGuidFormats::DigitsWithHyphensInBraces));
		return;
	}

	SpawnedActors.Add(Item.InstanceId, SpawnedActor);
	FHB_CachedRenderedItemState& State = CachedItemStates.FindOrAdd(Item.InstanceId);
	State.Transform = SpawnTransform;
	State.AttachedSocketHandle = Item.AttachedSocketHandle;
	State.VariantBits = Item.VariantBits;
	State.RuntimeState = Item.RuntimeState;
	State.bValid = true;

	SpawnedActor->SetActorHiddenInGame(false);
	UStaticMeshComponent* BaselineMeshComp = nullptr;
	if (AHB_PlacedActorBase* PlacedBase = Cast<AHB_PlacedActorBase>(SpawnedActor))
	{
		BaselineMeshComp = PlacedBase->GetRootMeshComponent();
	}
	else
	{
		BaselineMeshComp = SpawnedActor->FindComponentByClass<UStaticMeshComponent>();
	}
	if (BaselineMeshComp)
	{
		BaselineMeshComp->SetVisibility(true);
		BaselineMeshComp->SetHiddenInGame(false);

		// 在首次施加变体覆盖前快照 Actor 的基线网格与 OnConstruction 默认覆盖材质，确保切回 VariantBits=0 时精确还原 (P1-18)
		if (!State.bBaselineCaptured)
		{
			State.BaselineMesh = BaselineMeshComp->GetStaticMesh();
			State.BaselineOverrideMaterials.Reset();
			const int32 NumBaselineOverrides = BaselineMeshComp->GetNumOverrideMaterials();
			State.BaselineOverrideMaterials.Reserve(NumBaselineOverrides);
			for (int32 SlotIdx = 0; SlotIdx < NumBaselineOverrides; ++SlotIdx)
			{
				State.BaselineOverrideMaterials.Add(BaselineMeshComp->GetMaterial(SlotIdx));
			}
			State.bBaselineCaptured = true;
		}
	}

	// 在 OnPlacedFromLayout 之前先应用变体的 MeshOverride / MaterialOverride，
	// 这样 BP 的 K2_OnPlacedFromLayout 看到的就是已经按变体替换好的 Mesh，
	// 设计师不需要在 BP 里再手动判断变体切 Mesh。
	ApplyVariantOverridesToActor(SpawnedActor, Definition, static_cast<int32>(Item.VariantBits), &State);

	NotifyOnPlacedFromLayout(SpawnedActor, Item);

	UE_LOG(LogHomelandBuilder, Log, TEXT("[HomelandBuilder] Spawned PlacedActor %s for asset=%s at Loc=%s Rot=%s Scale=%s"),
		*GetNameSafe(SpawnedActor), *Item.AssetId.ToString(), *Item.Location.ToString(), *Item.Rotation.ToString(), *SpawnTransform.GetScale3D().ToString());

	if (const UHBF_PlantAssetDefinition* PlantDefinition = Cast<UHBF_PlantAssetDefinition>(Definition))
	{
		SyncPlantDataFromRenderedItem(
			World,
			CachedReplicationComponent.Get(),
			Item,
			PlantDefinition);
	}
	else
	{
		if (UHB_SnapRegistry* SnapRegistry = World->GetSubsystem<UHB_SnapRegistry>())
		{
			if (Item.AttachedSocketHandle.IsValid())
			{
				if (!SnapRegistry->OccupySocket(Item.AttachedSocketHandle, Item.GetObjectId()))
				{
					// 客户端 FastArray 乱序到达时，子物体可能先于父 Provider 生成；入队待父 Provider 注册时自动重放 (P0-02)
					SnapRegistry->RegisterPendingOccupancy(Item.AttachedSocketHandle, Item.GetObjectId());
				}
			}
			else if (Definition)
			{
				for (UBuildPlacementRuleBase* Rule : Definition->PlacementRules)
				{
					if (UHB_Rule_RequireSnap* RequireSnap = Cast<UHB_Rule_RequireSnap>(Rule))
					{
						FHB_SnapSocketHandle Handle;
						FTransform UnusedT;
						if (SnapRegistry->FindCompatibleSocket(
							Item.Location,
							RequireSnap->AttachDirection,
							RequireSnap->RequiredSocketCategoryTag,
							RequireSnap->SearchDistance,
							Handle, UnusedT))
						{
							SnapRegistry->OccupySocket(Handle, Item.GetObjectId());
							break;
						}
					}
				}
			}
		}
	}

	if (UHB_LayoutPresentationSubsystem* PresentationSub = World->GetSubsystem<UHB_LayoutPresentationSubsystem>())
	{
		FPlacedObjectRecord Record;
		Record.ObjectId = Item.GetObjectId();
		if (CachedReplicationComponent.IsValid() && CachedReplicationComponent->GetOwningParcel())
		{
			Record.ParcelId = CachedReplicationComponent->GetOwningParcel()->GetParcelDefinition().ParcelId;
		}
		Record.AssetId = Item.AssetId;
		Record.Transform = Item.ToBuildTransform();
		Record.VariantBits = Item.VariantBits;
		Record.Revision = CachedReplicationComponent.IsValid() ? CachedReplicationComponent->GetLayoutRevision() : 0;
		PresentationSub->ApplyObjectAdded(Record, Definition);
	}

	UE_LOG(LogHomelandBuilder, Verbose,
		TEXT("ActorLayoutRenderer: spawned actor %s for asset=%s instance=%s (count=%d)."),
		*GetNameSafe(SpawnedActor),
		*Item.AssetId.ToString(),
		*Item.InstanceId.ToString(EGuidFormats::DigitsWithHyphensInBraces),
		SpawnedActors.Num());
}

void UHB_ActorLayoutRendererComponent::UpdateActorForItem(const FPlacedObjectItem& Item, AActor* SpawnedActor, bool bForceNotifyVariant, bool bForceNotifyRuntimeState)
{
	if (!SpawnedActor) return;

	const FTransform NewTransform = MakeActorTransform(Item);
	const FHB_CachedRenderedItemState* PrevState = CachedItemStates.Find(Item.InstanceId);
	const bool bTransformChanged = !PrevState || !PrevState->bValid || !PrevState->Transform.Equals(NewTransform, KINDA_SMALL_NUMBER);
	const bool bSocketHandleChanged = !PrevState || !PrevState->bValid || (PrevState->AttachedSocketHandle != Item.AttachedSocketHandle);

	if (bTransformChanged)
	{
		SpawnedActor->SetActorTransform(NewTransform, /*bSweep*/ false, nullptr, ETeleportType::TeleportPhysics);
		if (UHB_SnapProviderComponent* SnapProvider = SpawnedActor->FindComponentByClass<UHB_SnapProviderComponent>())
		{
			SnapProvider->RefreshTransform();
		}
	}

	// 仅在 Transform 或 AttachedSocketHandle 实际变化时刷新 Provider 变换并重绑 Snap 占用，避免纯状态/变体更新触发 O(P*S) 全表重绑 (P1-18)
	if (bTransformChanged || bSocketHandleChanged)
	{
		if (UWorld* World = GetWorld())
		{
			if (UHB_SnapRegistry* SnapReg = World->GetSubsystem<UHB_SnapRegistry>())
			{
				if (bTransformChanged)
				{
					SnapReg->RefreshProviderTransform(Item.InstanceId, NewTransform);
				}

				SnapReg->ReleaseAttachment(Item.GetObjectId());
				if (Item.AttachedSocketHandle.IsValid())
				{
					if (!SnapReg->OccupySocket(Item.AttachedSocketHandle, Item.GetObjectId()))
					{
						SnapReg->RegisterPendingOccupancy(Item.AttachedSocketHandle, Item.GetObjectId());
					}
				}
				else if (const UBuildingAssetDefinition* Def = ResolveDefinition(Item.AssetId))
				{
					for (UBuildPlacementRuleBase* Rule : Def->PlacementRules)
					{
						if (UHB_Rule_RequireSnap* RequireSnap = Cast<UHB_Rule_RequireSnap>(Rule))
						{
							FHB_SnapSocketHandle SnapHandle;
							FTransform UnusedT;
							if (SnapReg->FindCompatibleFreeSocket(
								NewTransform.GetLocation(),
								RequireSnap->AttachDirection,
								RequireSnap->RequiredSocketCategoryTag,
								RequireSnap->SearchDistance * 1.5f + 50.0f,
								Item.GetObjectId(),
								SnapHandle, UnusedT))
							{
								SnapReg->OccupySocket(SnapHandle, Item.GetObjectId());
								break;
							}
						}
					}
				}
			}
		}
	}

	{
		FHB_CachedRenderedItemState& State = CachedItemStates.FindOrAdd(Item.InstanceId);
		State.Transform = NewTransform;
		State.AttachedSocketHandle = Item.AttachedSocketHandle;
		State.VariantBits = Item.VariantBits;
		State.RuntimeState = Item.RuntimeState;
		State.bValid = true;
	}

	if (bForceNotifyVariant)
	{
		// 先应用变体 Mesh/Material override，再 BP 通知；这样 K2_OnVariantChanged 看到的 Mesh 已是新的。
		if (UBuildingAssetDefinition* Definition = ResolveDefinition(Item.AssetId))
		{
			const FHB_CachedRenderedItemState* BaselineState = CachedItemStates.Find(Item.InstanceId);
			ApplyVariantOverridesToActor(SpawnedActor, Definition, static_cast<int32>(Item.VariantBits), BaselineState);
			if (const UHBF_PlantAssetDefinition* PlantDefinition = Cast<UHBF_PlantAssetDefinition>(Definition))
			{
				SyncPlantDataFromRenderedItem(
					GetWorld(),
					CachedReplicationComponent.Get(),
					Item,
					PlantDefinition);
			}
		}
		NotifyOnVariantChanged(SpawnedActor, static_cast<int32>(Item.VariantBits));
	}
	if (bForceNotifyRuntimeState)
	{
		NotifyOnRuntimeStateChanged(SpawnedActor, Item.RuntimeState);
	}

	if (UWorld* World = GetWorld())
	{
		if (UHB_LayoutPresentationSubsystem* PresentationSub = World->GetSubsystem<UHB_LayoutPresentationSubsystem>())
		{
			FPlacedObjectRecord Record;
			FParcelId ParcelId;
			if (CachedReplicationComponent.IsValid() && CachedReplicationComponent->GetOwningParcel())
			{
				ParcelId = CachedReplicationComponent->GetOwningParcel()->GetParcelDefinition().ParcelId;
			}
			HB_ReplicationConv::ToRecord(Item, ParcelId, Record);
			PresentationSub->ApplyObjectUpdated(Record);
		}
	}
}

void UHB_ActorLayoutRendererComponent::DespawnActorForGuid(const FGuid& InstanceId)
{
	CachedItemStates.Remove(InstanceId);
	TWeakObjectPtr<AActor> WeakActor;
	if (!SpawnedActors.RemoveAndCopyValue(InstanceId, WeakActor)) return;

	if (AActor* SpawnedActor = WeakActor.Get())
	{
		NotifyOnRemovedFromLayout(SpawnedActor);
		SpawnedActor->Destroy();
	}

	if (UWorld* World = GetWorld())
	{
		if (UHB_SnapRegistry* SnapRegistry = World->GetSubsystem<UHB_SnapRegistry>())
		{
			SnapRegistry->ReleaseAttachment(FPlacedObjectId(InstanceId));
		}
		if (UHB_LayoutPresentationSubsystem* PresentationSub = World->GetSubsystem<UHB_LayoutPresentationSubsystem>())
		{
			PresentationSub->ApplyObjectRemoved(FPlacedObjectId(InstanceId));
		}
	}

	UE_LOG(LogHomelandBuilder, Verbose,
		TEXT("ActorLayoutRenderer: despawned instance %s (remaining=%d)."),
		*InstanceId.ToString(EGuidFormats::DigitsWithHyphensInBraces),
		SpawnedActors.Num());
}

#if WITH_DEV_AUTOMATION_TESTS
void UHB_ActorLayoutRendererComponent::TestSpawnActorForItemWithDefinition(UBuildingAssetDefinition* InDefinition, const FPlacedObjectItem& Item)
{
	if (!InDefinition)
	{
		return;
	}

	if (SpawnedActors.Contains(Item.InstanceId))
	{
		return;
	}

	UClass* ActorClass = ResolveActorClass(*InDefinition);
	if (!ActorClass)
	{
		return;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	const FTransform SpawnTransform(Item.Rotation, Item.Location, Item.Scale3D);
	FActorSpawnParameters SpawnParams;
	SpawnParams.Owner = GetOwner();
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	AActor* SpawnedActor = World->SpawnActor<AActor>(ActorClass, SpawnTransform, SpawnParams);
	if (!SpawnedActor)
	{
		return;
	}

	SpawnedActors.Add(Item.InstanceId, SpawnedActor);
	{
		FHB_CachedRenderedItemState& State = CachedItemStates.FindOrAdd(Item.InstanceId);
		State.Transform = SpawnTransform;
		State.AttachedSocketHandle = Item.AttachedSocketHandle;
		State.VariantBits = Item.VariantBits;
		State.RuntimeState = Item.RuntimeState;
		State.bValid = true;
	}

	NotifyOnPlacedFromLayout(SpawnedActor, Item);
}

void UHB_ActorLayoutRendererComponent::TestUpdateActorForItem(const FPlacedObjectItem& Item, bool bForceNotifyVariant, bool bForceNotifyRuntimeState)
{
	if (TWeakObjectPtr<AActor>* Existing = SpawnedActors.Find(Item.InstanceId))
	{
		if (AActor* SpawnedActor = Existing->Get())
		{
			UpdateActorForItem(Item, SpawnedActor, bForceNotifyVariant, bForceNotifyRuntimeState);
		}
	}
}

void UHB_ActorLayoutRendererComponent::TestDespawnActor(const FGuid& InstanceId)
{
	DespawnActorForGuid(InstanceId);
}
#endif

void UHB_ActorLayoutRendererComponent::NotifyOnPlacedFromLayout(AActor* Actor, const FPlacedObjectItem& Item)
{
	if (!Actor)
	{
		return;
	}

	// Prefer direct C++ dispatch on AHB_PlacedActorBase subclasses. The Execute_* path
	// can fail to invoke C++ overrides when the implementing class only declares the
	// `_Implementation` override (without a UFUNCTION redeclaration), which is the case
	// for our base. Pure-BP implementers fall through to Execute_*.
	if (AHB_PlacedActorBase* PlacedBase = Cast<AHB_PlacedActorBase>(Actor))
	{
		PlacedBase->OnPlacedFromLayout_Implementation(Item.InstanceId, static_cast<int32>(Item.VariantBits), Item.RuntimeState);
		return;
	}

	if (Actor->Implements<UHB_PlacedActorInterface>())
	{
		IHB_PlacedActorInterface::Execute_OnPlacedFromLayout(
			Actor, Item.InstanceId, static_cast<int32>(Item.VariantBits), Item.RuntimeState);
		return;
	}

	if (UFunction* SetIdFunc = Actor->FindFunction(TEXT("SetPlacedObjectId")))
	{
		if (SetIdFunc->NumParms == 1 && SetIdFunc->ParmsSize == sizeof(FGuid))
		{
			if (const FStructProperty* GuidProp = CastField<FStructProperty>(SetIdFunc->ChildProperties))
			{
				if (GuidProp->Struct == TBaseStructure<FGuid>::Get())
				{
					struct FSetPlacedObjectIdParms { FGuid InId; };
					FSetPlacedObjectIdParms Parms{ Item.InstanceId };
					Actor->ProcessEvent(SetIdFunc, &Parms);
				}
			}
		}
	}
}

void UHB_ActorLayoutRendererComponent::NotifyOnRuntimeStateChanged(AActor* Actor, const TArray<uint8>& RuntimeState)
{
	if (!Actor)
	{
		return;
	}

	if (AHB_PlacedActorBase* PlacedBase = Cast<AHB_PlacedActorBase>(Actor))
	{
		PlacedBase->OnRuntimeStateChanged_Implementation(RuntimeState);
		return;
	}

	if (Actor->Implements<UHB_PlacedActorInterface>())
	{
		IHB_PlacedActorInterface::Execute_OnRuntimeStateChanged(Actor, RuntimeState);
	}
}

void UHB_ActorLayoutRendererComponent::NotifyOnVariantChanged(AActor* Actor, int32 VariantBits)
{
	if (!Actor)
	{
		return;
	}

	if (AHB_PlacedActorBase* PlacedBase = Cast<AHB_PlacedActorBase>(Actor))
	{
		PlacedBase->OnVariantChanged_Implementation(VariantBits);
		return;
	}

	if (Actor->Implements<UHB_PlacedActorInterface>())
	{
		IHB_PlacedActorInterface::Execute_OnVariantChanged(Actor, VariantBits);
	}
}

void UHB_ActorLayoutRendererComponent::NotifyOnRemovedFromLayout(AActor* Actor)
{
	if (!Actor)
	{
		return;
	}

	if (AHB_PlacedActorBase* PlacedBase = Cast<AHB_PlacedActorBase>(Actor))
	{
		PlacedBase->OnRemovedFromLayout_Implementation();
		return;
	}

	if (Actor->Implements<UHB_PlacedActorInterface>())
	{
		IHB_PlacedActorInterface::Execute_OnRemovedFromLayout(Actor);
	}
}

void UHB_ActorLayoutRendererComponent::ApplyVariantOverridesToActor(
	AActor* Actor,
	const UBuildingAssetDefinition* Definition,
	int32 VariantBits,
	const FHB_CachedRenderedItemState* BaselineState)
{
	if (!Actor || !Definition) return;

	AHB_PlacedActorBase* PlacedBase = Cast<AHB_PlacedActorBase>(Actor);
	UStaticMeshComponent* MeshComp = PlacedBase
		? PlacedBase->GetRootMeshComponent()
		: Actor->FindComponentByClass<UStaticMeshComponent>();
	if (!MeshComp) return;

	const AActor* ActorCDO = Actor->GetClass()->GetDefaultObject<AActor>();
	const AHB_PlacedActorBase* PlacedBaseCDO = Cast<AHB_PlacedActorBase>(ActorCDO);
	const UStaticMeshComponent* CDOMeshComp = PlacedBaseCDO
		? PlacedBaseCDO->GetRootMeshComponent()
		: (ActorCDO ? ActorCDO->FindComponentByClass<UStaticMeshComponent>() : nullptr);

	// 在 Variants 里按 VariantBits 找到匹配的变体（作物自动解包 Dead 与 Stage），取它的 MeshOverride / MaterialOverride / Tint。
	const FBuildVariantDefinition* MatchedVariant = Definition->FindMatchingVariant(VariantBits);

	UStaticMesh* DesiredMesh = nullptr;
	if (MatchedVariant)
	{
		DesiredMesh = MatchedVariant->MeshOverride.Get();
		if (!DesiredMesh && !MatchedVariant->MeshOverride.IsNull()) DesiredMesh = MatchedVariant->MeshOverride.LoadSynchronous();
	}

	if (DesiredMesh)
	{
		if (MeshComp->GetStaticMesh() != DesiredMesh) MeshComp->SetStaticMesh(DesiredMesh);
	}
	else
	{
		// 回退至首次生成的基线网格（含 OnConstruction 默认网格）-> CDO -> PreviewMesh，防止从带 MeshOverride 的变体切回 VariantBits=0 时网格卡死 (P1-18)
		UStaticMesh* DefaultMesh = (BaselineState && BaselineState->bBaselineCaptured) ? BaselineState->BaselineMesh.Get() : nullptr;
		if (!DefaultMesh && CDOMeshComp) DefaultMesh = CDOMeshComp->GetStaticMesh();
		if (!DefaultMesh)
		{
			DefaultMesh = Definition->PreviewMesh.Get();
			if (!DefaultMesh && !Definition->PreviewMesh.IsNull()) DefaultMesh = Definition->PreviewMesh.LoadSynchronous();
		}
		if (DefaultMesh && MeshComp->GetStaticMesh() != DefaultMesh)
		{
			MeshComp->SetStaticMesh(DefaultMesh);
		}
	}

	// 仅 BasicShapes 占位盒模式的 AHBF_SoilActor 自行通过 BasicShapeMaterial MID 渲染；
	// 使用真实自定义耕地网格（如 SM_SoilBlock）时允许变体材质（Dry 默认 MI_Soil / Wet MI_Oakhaven_Soil_Wet）生效。
	if (Actor->IsA<AHBF_SoilActor>())
	{
		UStaticMesh* ActiveSoilMesh = MeshComp->GetStaticMesh();
		if (!IsValid(ActiveSoilMesh) || ActiveSoilMesh->GetPathName().StartsWith(TEXT("/Engine/BasicShapes/"))) return;
	}

	auto RestoreBaselineOverrideMaterials = [MeshComp, CDOMeshComp, BaselineState]()
	{
		MeshComp->EmptyOverrideMaterials();
		if (BaselineState && BaselineState->bBaselineCaptured)
		{
			for (int32 SlotIdx = 0; SlotIdx < BaselineState->BaselineOverrideMaterials.Num(); ++SlotIdx)
			{
				if (UMaterialInterface* BaseMat = BaselineState->BaselineOverrideMaterials[SlotIdx].Get())
				{
					MeshComp->SetMaterial(SlotIdx, BaseMat);
				}
			}
			return;
		}
		if (CDOMeshComp)
		{
			const int32 NumCDOMats = CDOMeshComp->GetNumOverrideMaterials();
			for (int32 SlotIdx = 0; SlotIdx < NumCDOMats; ++SlotIdx)
			{
				if (UMaterialInterface* CDOMat = CDOMeshComp->GetMaterial(SlotIdx))
				{
					MeshComp->SetMaterial(SlotIdx, CDOMat);
				}
			}
		}
	};

	if (!MatchedVariant)
	{
		// 切回无匹配变体（如 VariantBits=0）时清空所有变体覆盖材质并还原基线/CDO 材质槽（不破坏 OnConstruction 默认材质，P1-18）
		RestoreBaselineOverrideMaterials();
		return;
	}

	UMaterialInterface* OverrideMaterial = MatchedVariant->MaterialOverride.Get();
	if (!OverrideMaterial && !MatchedVariant->MaterialOverride.IsNull()) OverrideMaterial = MatchedVariant->MaterialOverride.LoadSynchronous();
	const bool bHasVariantTint = !MatchedVariant->Tint.Equals(FLinearColor::White, 1e-3f);

	auto HasAnyVectorParam = [](UMaterialInterface* Mat) -> bool
	{
		if (!Mat) return false;
		TArray<FMaterialParameterInfo> Params;
		TArray<FGuid> Ids;
		Mat->GetAllVectorParameterInfo(Params, Ids);
		return Params.Num() > 0;
	};

	auto ApplyTintToMID = [](UMaterialInstanceDynamic* MID, const FLinearColor& Tint)
	{
		if (!MID) return;
		TArray<FMaterialParameterInfo> VectorParams;
		TArray<FGuid> ParamIds;
		MID->GetAllVectorParameterInfo(VectorParams, ParamIds);
		for (const FMaterialParameterInfo& Info : VectorParams)
		{
			const FString ParamStr = Info.Name.ToString();
			if (VectorParams.Num() == 1 ||
				ParamStr.Contains(TEXT("Color"), ESearchCase::IgnoreCase) ||
				ParamStr.Contains(TEXT("Tint"), ESearchCase::IgnoreCase) ||
				ParamStr.Contains(TEXT("Albedo"), ESearchCase::IgnoreCase) ||
				ParamStr.Contains(TEXT("Diffuse"), ESearchCase::IgnoreCase))
			{
				MID->SetVectorParameterValueByInfo(Info, Tint);
			}
		}
		MID->SetVectorParameterValue(TEXT("Color"), Tint);
		MID->SetVectorParameterValue(TEXT("BaseColor"), Tint);
		MID->SetVectorParameterValue(TEXT("Tint"), Tint);
		MID->SetVectorParameterValue(TEXT("TintColor"), Tint);
		MID->SetVectorParameterValue(TEXT("PreviewTint"), Tint);
	};

	const bool bUsingDifferentMeshOverride = DesiredMesh != nullptr &&
		(!BaselineState || !BaselineState->bBaselineCaptured || DesiredMesh != BaselineState->BaselineMesh.Get());

	const int32 NumSlots = MeshComp->GetNumMaterials();
	for (int32 SlotIndex = 0; SlotIndex < NumSlots; ++SlotIndex)
	{
		UMaterialInterface* DefaultSlotMat = nullptr;
		if (!bUsingDifferentMeshOverride)
		{
			if (BaselineState && BaselineState->bBaselineCaptured && BaselineState->BaselineOverrideMaterials.IsValidIndex(SlotIndex))
			{
				DefaultSlotMat = BaselineState->BaselineOverrideMaterials[SlotIndex].Get();
			}
			if (!DefaultSlotMat && CDOMeshComp)
			{
				DefaultSlotMat = CDOMeshComp->GetMaterial(SlotIndex);
			}
		}
		if (!DefaultSlotMat && MeshComp->GetStaticMesh())
		{
			DefaultSlotMat = MeshComp->GetStaticMesh()->GetMaterial(SlotIndex);
		}

		if (OverrideMaterial && !bHasVariantTint)
		{
			MeshComp->SetMaterial(SlotIndex, OverrideMaterial);
		}
		else if (bHasVariantTint)
		{
			UMaterialInterface* TintParent = OverrideMaterial ? OverrideMaterial : DefaultSlotMat;
			if (!HasAnyVectorParam(TintParent))
			{
				if (UMaterialInterface* SolidBlue = LoadObject<UMaterialInterface>(nullptr, TEXT("/HomelandBuilder/Art/Materials/MI_HB_Solid_Blue.MI_HB_Solid_Blue")))
				{
					if (HasAnyVectorParam(SolidBlue)) TintParent = SolidBlue;
				}
			}
			if (!HasAnyVectorParam(TintParent))
			{
				if (UMaterialInterface* BasicShapeMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")))
				{
					TintParent = BasicShapeMat;
				}
			}
			if (TintParent)
			{
				// 复用同父级 MID，消除每次更新新建 MID 导致的 GC 与渲染状态抖动 (P1-18)
				UMaterialInstanceDynamic* TintedMID = Cast<UMaterialInstanceDynamic>(MeshComp->GetMaterial(SlotIndex));
				if (!TintedMID || TintedMID->Parent != TintParent)
				{
					TintedMID = UMaterialInstanceDynamic::Create(TintParent, MeshComp);
				}
				if (TintedMID)
				{
					ApplyTintToMID(TintedMID, MatchedVariant->Tint);
					if (MeshComp->GetMaterial(SlotIndex) != TintedMID)
					{
						MeshComp->SetMaterial(SlotIndex, TintedMID);
					}
				}
			}
		}
		else
		{
			MeshComp->SetMaterial(SlotIndex, DefaultSlotMat);
		}
	}
}
