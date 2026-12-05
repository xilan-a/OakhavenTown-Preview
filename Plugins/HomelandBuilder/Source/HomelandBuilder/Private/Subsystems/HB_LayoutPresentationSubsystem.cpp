// Copyright Epic Games, Inc. All Rights Reserved.

#include "Subsystems/HB_LayoutPresentationSubsystem.h"

#include "Actors/HB_ParcelRuntimeActor.h"
#include "Components/HB_ActorLayoutRendererComponent.h"
#include "Components/HB_BuildReplicationComponent.h"
#include "Components/HB_InstancedLayoutRendererComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/World.h"
#include "Subsystems/HB_BuildAssetRegistry.h"

namespace
{
	const UBuildingAssetDefinition* ResolveAssetDefForPresentation(const UObject* WorldContext, const FPrimaryAssetId& AssetId)
	{
		if (!AssetId.IsValid()) return nullptr;
		if (const UHB_BuildAssetRegistry* AssetReg = UHB_BuildAssetRegistry::Get(WorldContext))
		{
			if (const UBuildingAssetDefinition* Cached = AssetReg->FindAssetDefinition(AssetId)) return Cached;
		}
		const FSoftObjectPath AssetPath = UAssetManager::Get().GetPrimaryAssetPath(AssetId);
		if (!AssetPath.IsValid()) return nullptr;
		return Cast<UBuildingAssetDefinition>(AssetPath.TryLoad());
	}
}

UHB_LayoutPresentationSubsystem* UHB_LayoutPresentationSubsystem::Get(const UObject* WorldContextObject)
{
	if (!WorldContextObject) return nullptr;
	const UWorld* World = WorldContextObject->GetWorld();
	if (!World) return nullptr;
	return World->GetSubsystem<UHB_LayoutPresentationSubsystem>();
}

void UHB_LayoutPresentationSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	RegisteredParcels.Empty();
	TrackedHandles.Empty();
}

void UHB_LayoutPresentationSubsystem::Deinitialize()
{
	ResetAllPresentation();
	RegisteredParcels.Empty();
	Super::Deinitialize();
}

void UHB_LayoutPresentationSubsystem::RegisterParcelActor(const FParcelId& ParcelId, AParcelRuntimeActor* ParcelActor)
{
	if (!ParcelId.IsValid() || !ParcelActor) return;
	RegisteredParcels.Add(ParcelId.Value, ParcelActor);
}

void UHB_LayoutPresentationSubsystem::UnregisterParcelActor(const FParcelId& ParcelId)
{
	if (!ParcelId.IsValid()) return;
	RegisteredParcels.Remove(ParcelId.Value);
}

AParcelRuntimeActor* UHB_LayoutPresentationSubsystem::GetParcelActor(const FParcelId& ParcelId) const
{
	if (!ParcelId.IsValid()) return nullptr;
	const TWeakObjectPtr<AParcelRuntimeActor>* Found = RegisteredParcels.Find(ParcelId.Value);
	if (!Found || !Found->IsValid()) return nullptr;
	return Found->Get();
}

EHB_PresentationType UHB_LayoutPresentationSubsystem::DeterminePresentationType(const UBuildingAssetDefinition* AssetDef) const
{
	if (!AssetDef) return EHB_PresentationType::InstancedMesh;
	// 与 ActorLayoutRenderer / InstancedLayoutRenderer 规则严格对齐：仅非专服且 RenderMode == Actor 走 Actor 模式 (P1-14)
	const UWorld* World = GetWorld();
	const bool bIsDedicatedServer = World && World->GetNetMode() == NM_DedicatedServer;
	if (!bIsDedicatedServer && AssetDef->RenderMode == EHB_RenderMode::Actor)
	{
		return EHB_PresentationType::Actor;
	}
	return EHB_PresentationType::InstancedMesh;
}

void UHB_LayoutPresentationSubsystem::RebuildLayoutPresentation(const FParcelId& ParcelId, const FBuildLayoutState& LayoutState)
{
	if (!ParcelId.IsValid()) return;

	// 清理本地皮已有的表现句柄
	TArray<FGuid> KeysToRemove;
	for (const auto& Pair : TrackedHandles)
	{
		if (Pair.Value.ParcelId.Value == ParcelId.Value)
		{
			KeysToRemove.Add(Pair.Key);
		}
	}
	for (const FGuid& Key : KeysToRemove)
	{
		ApplyObjectRemoved(FPlacedObjectId(Key));
	}

	// 驱动双模渲染器执行真实重建（解除重绑以完整清空旧桶/旧 Actor 并按最新 FastArray 布局重放，P0-11 / P1-14）
	if (AParcelRuntimeActor* ParcelActor = GetParcelActor(ParcelId))
	{
		if (UHB_BuildReplicationComponent* RepComp = ParcelActor->GetBuildReplicationComponent())
		{
			if (UHB_InstancedLayoutRendererComponent* InstRenderer = ParcelActor->GetInstancedLayoutRenderer())
			{
				InstRenderer->BindToReplicationComponent(nullptr);
				InstRenderer->BindToReplicationComponent(RepComp);
			}
			if (UHB_ActorLayoutRendererComponent* ActorRenderer = ParcelActor->GetActorLayoutRenderer())
			{
				ActorRenderer->BindToReplicationComponent(nullptr);
				ActorRenderer->BindToReplicationComponent(RepComp);
			}
		}
	}

	// 对快照中尚未由渲染器登记的条目（例如无渲染器或纯离线快照测试），经由 BuildAssetRegistry 解析真实 AssetDef 后补齐追踪句柄 (P0-11 / P1-14)
	for (const FPlacedObjectRecord& Record : LayoutState.PlacedObjects)
	{
		if (!Record.ObjectId.IsValid()) continue;
		if (TrackedHandles.Contains(Record.ObjectId.Value)) continue;
		const UBuildingAssetDefinition* ResolvedDef = ResolveAssetDefForPresentation(this, Record.AssetId);
		ApplyObjectAdded(Record, ResolvedDef);
	}
}

FHB_PresentationHandle UHB_LayoutPresentationSubsystem::ApplyObjectAdded(const FPlacedObjectRecord& Record, const UBuildingAssetDefinition* AssetDef)
{
	const UBuildingAssetDefinition* EffectiveAssetDef = AssetDef ? AssetDef : ResolveAssetDefForPresentation(this, Record.AssetId);

	FHB_PresentationHandle Handle;
	Handle.ObjectId = Record.ObjectId;
	Handle.ParcelId = Record.ParcelId;
	Handle.Revision = Record.Revision;
	Handle.PresentationType = DeterminePresentationType(EffectiveAssetDef);
	Handle.bIsVisible = true;

	if (AParcelRuntimeActor* ParcelActor = GetParcelActor(Record.ParcelId))
	{
		if (Handle.PresentationType == EHB_PresentationType::Actor)
		{
			if (UHB_ActorLayoutRendererComponent* ActorRenderer = ParcelActor->GetActorLayoutRenderer())
			{
				Handle.SpawnedActor = ActorRenderer->FindSpawnedActor(Record.ObjectId.Value);
			}
		}
		else if (Handle.PresentationType == EHB_PresentationType::InstancedMesh)
		{
			if (UHB_InstancedLayoutRendererComponent* InstancedRenderer = ParcelActor->GetInstancedLayoutRenderer())
			{
				Handle.InstanceIndex = InstancedRenderer->FindInstanceIndex(Record.ObjectId.Value);
			}
		}
	}

	TrackedHandles.Add(Record.ObjectId.Value, Handle);
	OnObjectSpawned.Broadcast(Record.ObjectId, Handle.SpawnedActor.Get());

	return Handle;
}

bool UHB_LayoutPresentationSubsystem::ApplyObjectUpdated(const FPlacedObjectRecord& Record)
{
	FHB_PresentationHandle* Handle = TrackedHandles.Find(Record.ObjectId.Value);
	if (!Handle) return false;

	Handle->Revision = Record.Revision;
	if (Handle->PresentationType == EHB_PresentationType::InstancedMesh)
	{
		if (AParcelRuntimeActor* ParcelActor = GetParcelActor(Handle->ParcelId))
		{
			if (UHB_InstancedLayoutRendererComponent* InstancedRenderer = ParcelActor->GetInstancedLayoutRenderer())
			{
				Handle->InstanceIndex = InstancedRenderer->FindInstanceIndex(Record.ObjectId.Value);
			}
		}
	}
	return true;
}

bool UHB_LayoutPresentationSubsystem::ApplyObjectRemoved(const FPlacedObjectId& ObjectId)
{
	if (!ObjectId.IsValid()) return false;

	if (TrackedHandles.Remove(ObjectId.Value) > 0)
	{
		OnObjectDespawned.Broadcast(ObjectId);
		return true;
	}
	return false;
}

void UHB_LayoutPresentationSubsystem::NotifyInstanceIndexChanged(const FPlacedObjectId& ObjectId, int32 NewInstanceIndex)
{
	if (!ObjectId.IsValid()) return;
	if (FHB_PresentationHandle* Handle = TrackedHandles.Find(ObjectId.Value))
	{
		Handle->InstanceIndex = NewInstanceIndex;
	}
}

bool UHB_LayoutPresentationSubsystem::SetObjectVisibility(const FPlacedObjectId& ObjectId, bool bVisible)
{
	FHB_PresentationHandle* Handle = TrackedHandles.Find(ObjectId.Value);
	if (Handle)
	{
		Handle->bIsVisible = bVisible;
		if (Handle->PresentationType == EHB_PresentationType::Actor)
		{
			if (Handle->SpawnedActor.IsValid())
			{
				Handle->SpawnedActor->SetActorHiddenInGame(!bVisible);
				Handle->SpawnedActor->SetActorEnableCollision(bVisible);
				return true;
			}

			if (AParcelRuntimeActor* ParcelActor = GetParcelActor(Handle->ParcelId))
			{
				if (UHB_ActorLayoutRendererComponent* ActorRenderer = ParcelActor->GetActorLayoutRenderer())
				{
					if (AActor* SpawnedActor = ActorRenderer->FindSpawnedActor(ObjectId.Value))
					{
						Handle->SpawnedActor = SpawnedActor;
						SpawnedActor->SetActorHiddenInGame(!bVisible);
						SpawnedActor->SetActorEnableCollision(bVisible);
						return true;
					}
				}
			}
		}
		else if (Handle->PresentationType == EHB_PresentationType::InstancedMesh)
		{
			if (AParcelRuntimeActor* ParcelActor = GetParcelActor(Handle->ParcelId))
			{
				if (UHB_InstancedLayoutRendererComponent* InstancedRenderer = ParcelActor->GetInstancedLayoutRenderer())
				{
					if (InstancedRenderer->SetInstanceHidden(ObjectId.Value, !bVisible))
					{
						Handle->InstanceIndex = InstancedRenderer->FindInstanceIndex(ObjectId.Value);
						return true;
					}
				}
			}
		}
	}

	// 兜底：若句柄尚未追踪或句柄类型/归属陈旧，遍历已注册地皮查找真实表现实体并透传真实结果 (P1-14)
	for (const auto& Pair : RegisteredParcels)
	{
		if (AParcelRuntimeActor* ParcelActor = Pair.Value.Get())
		{
			if (UHB_ActorLayoutRendererComponent* ActorRenderer = ParcelActor->GetActorLayoutRenderer())
			{
				if (AActor* SpawnedActor = ActorRenderer->FindSpawnedActor(ObjectId.Value))
				{
					if (Handle) Handle->SpawnedActor = SpawnedActor;
					SpawnedActor->SetActorHiddenInGame(!bVisible);
					SpawnedActor->SetActorEnableCollision(bVisible);
					return true;
				}
			}
			if (UHB_InstancedLayoutRendererComponent* InstancedRenderer = ParcelActor->GetInstancedLayoutRenderer())
			{
				if (InstancedRenderer->SetInstanceHidden(ObjectId.Value, !bVisible))
				{
					if (Handle) Handle->InstanceIndex = InstancedRenderer->FindInstanceIndex(ObjectId.Value);
					return true;
				}
			}
		}
	}

	return false;
}

bool UHB_LayoutPresentationSubsystem::SetObjectTransformAndVisibility(const FPlacedObjectId& ObjectId, const FTransform& NewWorldTransform, bool bVisible)
{
	FHB_PresentationHandle* Handle = TrackedHandles.Find(ObjectId.Value);
	if (Handle)
	{
		Handle->bIsVisible = bVisible;
		if (Handle->PresentationType == EHB_PresentationType::Actor)
		{
			if (Handle->SpawnedActor.IsValid())
			{
				Handle->SpawnedActor->SetActorHiddenInGame(!bVisible);
				Handle->SpawnedActor->SetActorEnableCollision(bVisible);
				if (bVisible)
				{
					Handle->SpawnedActor->SetActorTransform(NewWorldTransform, false, nullptr, ETeleportType::TeleportPhysics);
				}
				return true;
			}

			if (AParcelRuntimeActor* ParcelActor = GetParcelActor(Handle->ParcelId))
			{
				if (UHB_ActorLayoutRendererComponent* ActorRenderer = ParcelActor->GetActorLayoutRenderer())
				{
					if (AActor* SpawnedActor = ActorRenderer->FindSpawnedActor(ObjectId.Value))
					{
						Handle->SpawnedActor = SpawnedActor;
						SpawnedActor->SetActorHiddenInGame(!bVisible);
						SpawnedActor->SetActorEnableCollision(bVisible);
						if (bVisible)
						{
							SpawnedActor->SetActorTransform(NewWorldTransform, false, nullptr, ETeleportType::TeleportPhysics);
						}
						return true;
					}
				}
			}
		}
		else if (Handle->PresentationType == EHB_PresentationType::InstancedMesh)
		{
			if (AParcelRuntimeActor* ParcelActor = GetParcelActor(Handle->ParcelId))
			{
				if (UHB_InstancedLayoutRendererComponent* InstancedRenderer = ParcelActor->GetInstancedLayoutRenderer())
				{
					if (InstancedRenderer->SetInstanceTransformAndHidden(ObjectId.Value, NewWorldTransform, !bVisible))
					{
						Handle->InstanceIndex = InstancedRenderer->FindInstanceIndex(ObjectId.Value);
						return true;
					}
				}
			}
		}
	}

	for (const auto& Pair : RegisteredParcels)
	{
		if (AParcelRuntimeActor* ParcelActor = Pair.Value.Get())
		{
			if (UHB_ActorLayoutRendererComponent* ActorRenderer = ParcelActor->GetActorLayoutRenderer())
			{
				if (AActor* SpawnedActor = ActorRenderer->FindSpawnedActor(ObjectId.Value))
				{
					if (Handle) Handle->SpawnedActor = SpawnedActor;
					SpawnedActor->SetActorHiddenInGame(!bVisible);
					SpawnedActor->SetActorEnableCollision(bVisible);
					if (bVisible)
					{
						SpawnedActor->SetActorTransform(NewWorldTransform, false, nullptr, ETeleportType::TeleportPhysics);
					}
					return true;
				}
			}
			if (UHB_InstancedLayoutRendererComponent* InstancedRenderer = ParcelActor->GetInstancedLayoutRenderer())
			{
				if (InstancedRenderer->SetInstanceTransformAndHidden(ObjectId.Value, NewWorldTransform, !bVisible))
				{
					if (Handle) Handle->InstanceIndex = InstancedRenderer->FindInstanceIndex(ObjectId.Value);
					return true;
				}
			}
		}
	}

	return false;
}

FHB_PresentationHandle UHB_LayoutPresentationSubsystem::FindHandle(const FPlacedObjectId& ObjectId) const
{
	if (!ObjectId.IsValid()) return FHB_PresentationHandle();
	const FHB_PresentationHandle* Found = TrackedHandles.Find(ObjectId.Value);
	if (Found)
	{
		FHB_PresentationHandle Result = *Found;
		if (Result.PresentationType == EHB_PresentationType::Actor && !Result.SpawnedActor.IsValid())
		{
			if (AParcelRuntimeActor* ParcelActor = GetParcelActor(Result.ParcelId))
			{
				if (UHB_ActorLayoutRendererComponent* ActorRenderer = ParcelActor->GetActorLayoutRenderer())
				{
					Result.SpawnedActor = ActorRenderer->FindSpawnedActor(ObjectId.Value);
				}
			}
		}
		else if (Result.PresentationType == EHB_PresentationType::InstancedMesh && Result.InstanceIndex == INDEX_NONE)
		{
			if (AParcelRuntimeActor* ParcelActor = GetParcelActor(Result.ParcelId))
			{
				if (UHB_InstancedLayoutRendererComponent* InstancedRenderer = ParcelActor->GetInstancedLayoutRenderer())
				{
					Result.InstanceIndex = InstancedRenderer->FindInstanceIndex(ObjectId.Value);
				}
			}
		}
		return Result;
	}

	for (const auto& Pair : RegisteredParcels)
	{
		if (AParcelRuntimeActor* ParcelActor = Pair.Value.Get())
		{
			if (UHB_ActorLayoutRendererComponent* ActorRenderer = ParcelActor->GetActorLayoutRenderer())
			{
				if (AActor* SpawnedActor = ActorRenderer->FindSpawnedActor(ObjectId.Value))
				{
					FHB_PresentationHandle Handle;
					Handle.ObjectId = ObjectId;
					Handle.ParcelId = FParcelId(Pair.Key);
					Handle.PresentationType = EHB_PresentationType::Actor;
					Handle.SpawnedActor = SpawnedActor;
					Handle.bIsVisible = !SpawnedActor->IsHidden();
					return Handle;
				}
			}
			if (UHB_InstancedLayoutRendererComponent* InstancedRenderer = ParcelActor->GetInstancedLayoutRenderer())
			{
				const int32 FoundInstanceIdx = InstancedRenderer->FindInstanceIndex(ObjectId.Value);
				if (FoundInstanceIdx != INDEX_NONE)
				{
					FHB_PresentationHandle Handle;
					Handle.ObjectId = ObjectId;
					Handle.ParcelId = FParcelId(Pair.Key);
					Handle.PresentationType = EHB_PresentationType::InstancedMesh;
					Handle.InstanceIndex = FoundInstanceIdx;
					Handle.bIsVisible = true;
					return Handle;
				}
			}
		}
	}

	return FHB_PresentationHandle();
}

void UHB_LayoutPresentationSubsystem::ResetAllPresentation()
{
	for (const auto& Pair : TrackedHandles)
	{
		OnObjectDespawned.Broadcast(FPlacedObjectId(Pair.Key));
	}
	TrackedHandles.Empty();
}
