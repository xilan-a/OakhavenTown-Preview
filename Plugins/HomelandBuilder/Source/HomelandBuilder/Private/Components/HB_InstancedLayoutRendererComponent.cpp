// Copyright Epic Games, Inc. All Rights Reserved.

#include "Components/HB_InstancedLayoutRendererComponent.h"

#include "Actors/HB_ParcelRuntimeActor.h"
#include "Actors/HB_PlacedActorBase.h"
#include "Components/HB_BuildReplicationComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Data/HB_AssetDefinitions.h"
#include "Engine/AssetManager.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/SCS_Node.h"
#include "Engine/SimpleConstructionScript.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HomelandBuilderLog.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Subsystems/HB_BuildAssetRegistry.h"
#include "Subsystems/HB_LayoutPresentationSubsystem.h"
#include "Types/HB_ReplicationTypes.h"

namespace
{
	FString DescribeKey(const FHB_AssetVariantKey& Key)
	{
		return FString::Printf(TEXT("%s|VariantBits=%d"), *Key.AssetId.ToString(), Key.VariantBits);
	}

	const UStaticMeshComponent* FindStaticMeshComponentTemplateOnActorClass(UClass* ActorClass)
	{
		if (!ActorClass) return nullptr;

		if (const AActor* CDO = ActorClass->GetDefaultObject<AActor>())
		{
			if (const AHB_PlacedActorBase* PlacedBaseCDO = Cast<AHB_PlacedActorBase>(CDO))
			{
				if (const UStaticMeshComponent* RootMesh = PlacedBaseCDO->GetRootMeshComponent()) return RootMesh;
			}
			if (const UStaticMeshComponent* CDOMeshComp = CDO->FindComponentByClass<UStaticMeshComponent>()) return CDOMeshComp;
		}

		// 支持蓝图 SimpleConstructionScript 中的 StaticMeshComponent 模板 (P1-15)
		UBlueprintGeneratedClass* LeafBPGC = Cast<UBlueprintGeneratedClass>(ActorClass);
		for (UClass* CurClass = ActorClass; CurClass; CurClass = CurClass->GetSuperClass())
		{
			const UBlueprintGeneratedClass* BPGC = Cast<UBlueprintGeneratedClass>(CurClass);
			if (!BPGC || !BPGC->SimpleConstructionScript) continue;

			for (const USCS_Node* Node : BPGC->SimpleConstructionScript->GetAllNodes())
			{
				if (!Node) continue;
				const UActorComponent* CompTemplate = LeafBPGC ? Node->GetActualComponentTemplate(LeafBPGC) : Node->ComponentTemplate.Get();
				if (!CompTemplate) CompTemplate = Node->ComponentTemplate.Get();
				if (const UStaticMeshComponent* MeshTemplate = Cast<UStaticMeshComponent>(CompTemplate))
				{
					return MeshTemplate;
				}
			}
		}

		return nullptr;
	}

	FTransform ApplyCDORelativeTransform(const FTransform& BaseTransform, const UBuildingAssetDefinition* Definition, bool bIsDedicatedServer)
	{
		if (bIsDedicatedServer && Definition && Definition->RenderMode == EHB_RenderMode::Actor && !Definition->ActorClass.IsNull())
		{
			UClass* ActorClass = Definition->ActorClass.Get();
			if (!ActorClass) ActorClass = Definition->ActorClass.LoadSynchronous();
			if (const UStaticMeshComponent* CDOMeshComp = FindStaticMeshComponentTemplateOnActorClass(ActorClass))
			{
				const FTransform CDORelativeTransform(CDOMeshComp->GetRelativeRotation(), CDOMeshComp->GetRelativeLocation(), CDOMeshComp->GetRelativeScale3D());
				return CDORelativeTransform * BaseTransform;
			}
		}
		return BaseTransform;
	}

	FTransform MakeInstanceTransform(const FPlacedObjectItem& Item, const UBuildingAssetDefinition* Definition = nullptr, bool bIsDedicatedServer = false)
	{
		const FVector SafeScale = Item.Scale3D.IsNearlyZero() ? FVector::OneVector : FVector(Item.Scale3D);
		const FTransform BaseTransform(Item.Rotation, Item.Location, SafeScale);
		return ApplyCDORelativeTransform(BaseTransform, Definition, bIsDedicatedServer);
	}

	void ApplyVariantTintToMID(UMaterialInstanceDynamic* MID, const FLinearColor& Tint)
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
	}
}

UHB_InstancedLayoutRendererComponent::UHB_InstancedLayoutRendererComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(false);
}

void UHB_InstancedLayoutRendererComponent::BeginPlay()
{
	Super::BeginPlay();
}

void UHB_InstancedLayoutRendererComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	UnbindReplicationComponent();
	ResetRendering();
	Super::EndPlay(EndPlayReason);
}

bool UHB_InstancedLayoutRendererComponent::ShouldSkipDueToNetMode() const
{
	if (!bSkipOnDedicatedServer)
	{
		return false;
	}

	const UWorld* World = GetWorld();
	return World && World->GetNetMode() == NM_DedicatedServer;
}

void UHB_InstancedLayoutRendererComponent::BindToReplicationComponent(UHB_BuildReplicationComponent* InReplicationComponent)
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
		UE_LOG(LogHomelandBuilder, Verbose, TEXT("InstancedLayoutRenderer: skipping bind on dedicated server."));
		return;
	}

	CachedReplicationComponent = InReplicationComponent;
	AddedHandle = InReplicationComponent->OnItemAdded.AddUObject(this, &UHB_InstancedLayoutRendererComponent::HandleItemAdded);
	ChangedHandle = InReplicationComponent->OnItemChanged.AddUObject(this, &UHB_InstancedLayoutRendererComponent::HandleItemChanged);
	RemovedHandle = InReplicationComponent->OnItemRemoved.AddUObject(this, &UHB_InstancedLayoutRendererComponent::HandleItemRemoved);

	// Initial sync: replay the current FastArray contents through the standard add path.
	const int32 InitialCount = InReplicationComponent->GetItemCount();
	if (InitialCount > 0)
	{
		const FBuildLayoutState Initial = InReplicationComponent->BuildLayoutSnapshot();
		for (const FPlacedObjectRecord& Record : Initial.PlacedObjects)
		{
			FPlacedObjectItem Item;
			HB_ReplicationConv::ToItem(Record, Item);
			AddInstanceForItem(Item);
		}
	}

	UE_LOG(LogHomelandBuilder, Verbose,
		TEXT("InstancedLayoutRenderer: bound to replication component '%s' (initial=%d)."),
		*GetNameSafe(InReplicationComponent),
		InitialCount);
}

void UHB_InstancedLayoutRendererComponent::UnbindReplicationComponent()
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

void UHB_InstancedLayoutRendererComponent::ResetRendering()
{
	if (UHB_LayoutPresentationSubsystem* PresentationSub = GetWorld() ? GetWorld()->GetSubsystem<UHB_LayoutPresentationSubsystem>() : nullptr)
	{
		for (const TPair<FGuid, FHB_InstanceHandle>& Pair : InstanceHandles)
		{
			PresentationSub->ApplyObjectRemoved(FPlacedObjectId(Pair.Key));
		}
	}

	for (TPair<FHB_AssetVariantKey, TObjectPtr<UHierarchicalInstancedStaticMeshComponent>>& Pair : BucketHISMs)
	{
		if (Pair.Value)
		{
			Pair.Value->ClearInstances();
			Pair.Value->DestroyComponent();
		}
	}
	BucketHISMs.Reset();
	InstanceHandles.Reset();
	BucketInstanceToGuidMap.Reset();
}

UBuildingAssetDefinition* UHB_InstancedLayoutRendererComponent::ResolveDefinition(const FPrimaryAssetId& AssetId) const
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

UStaticMesh* UHB_InstancedLayoutRendererComponent::ResolveStaticMesh(const FPrimaryAssetId& AssetId, int32 VariantBits, UBuildingAssetDefinition*& OutDefinition) const
{
	OutDefinition = nullptr;
	if (!AssetId.IsValid()) return nullptr;

	UBuildingAssetDefinition* Definition = ResolveDefinition(AssetId);
	if (!Definition) return nullptr;

	OutDefinition = Definition;

	// First try variant override (automatically unpacks stage/dead crop variants if applicable).
	if (const FBuildVariantDefinition* Variant = Definition->FindMatchingVariant(VariantBits))
	{
		UStaticMesh* OverrideMesh = Variant->MeshOverride.Get();
		if (!OverrideMesh && !Variant->MeshOverride.IsNull()) OverrideMesh = Variant->MeshOverride.LoadSynchronous();
		if (OverrideMesh) return OverrideMesh;
	}

	// Fallback to the asset preview mesh.
	if (UStaticMesh* CachedPreview = Definition->PreviewMesh.Get()) return CachedPreview;
	if (!Definition->PreviewMesh.IsNull())
	{
		if (UStaticMesh* LoadedPreview = Definition->PreviewMesh.LoadSynchronous()) return LoadedPreview;
	}

	// DedicatedServer（或无 PreviewMesh 的 Actor 模式资产）回退读取 ActorClass CDO / SCS StaticMesh，确保 DS 碰撞有效 (P1-15)
	if (Definition->RenderMode == EHB_RenderMode::Actor && !Definition->ActorClass.IsNull())
	{
		UClass* ActorClass = Definition->ActorClass.Get();
		if (!ActorClass) ActorClass = Definition->ActorClass.LoadSynchronous();
		if (const UStaticMeshComponent* CDOMeshComp = FindStaticMeshComponentTemplateOnActorClass(ActorClass))
		{
			if (UStaticMesh* CDOMesh = CDOMeshComp->GetStaticMesh()) return CDOMesh;
		}
	}

	return nullptr;
}

UHierarchicalInstancedStaticMeshComponent* UHB_InstancedLayoutRendererComponent::EnsureBucket(
	const FHB_AssetVariantKey& Key,
	UStaticMesh* Mesh,
	const UBuildingAssetDefinition* Definition)
{
	if (!Mesh) return nullptr;

	if (TObjectPtr<UHierarchicalInstancedStaticMeshComponent>* Existing = BucketHISMs.Find(Key))
	{
		if (IsValid(Existing->Get())) return Existing->Get();
		BucketHISMs.Remove(Key);
	}

	AActor* OwnerActor = GetOwner();
	if (!OwnerActor) return nullptr;

	// 使用 MakeUniqueObjectName 避免 ResetRendering() 销毁组件后 GC 前重建引发 PendingKill 同名冲突 (P1-15)
	const FName BaseName(*FString::Printf(TEXT("HISM_%s_V%d"), *Key.AssetId.PrimaryAssetName.ToString(), Key.VariantBits));
	const FName UniqueName = MakeUniqueObjectName(OwnerActor, UHierarchicalInstancedStaticMeshComponent::StaticClass(), BaseName);
	UHierarchicalInstancedStaticMeshComponent* HISM = NewObject<UHierarchicalInstancedStaticMeshComponent>(
		OwnerActor,
		UHierarchicalInstancedStaticMeshComponent::StaticClass(),
		UniqueName);

	if (!HISM) return nullptr;

	const FName EffectiveCollisionProfile = (Definition && !Definition->CollisionProfileName.IsNone())
		? Definition->CollisionProfileName
		: HISMCollisionProfile;

	HISM->SetupAttachment(OwnerActor->GetRootComponent());
	HISM->SetMobility(EComponentMobility::Movable);
	HISM->SetCollisionProfileName(EffectiveCollisionProfile);
	HISM->SetStaticMesh(Mesh);

	// 按桶应用变体 MaterialOverride 与 Tint 染色（专服跳过纯视觉材质创建，P1-15）
	const bool bIsDedicatedServer = IsRunningDedicatedServer() || (GetWorld() && GetWorld()->GetNetMode() == NM_DedicatedServer);
	if (!bIsDedicatedServer && Definition)
	{
		if (const FBuildVariantDefinition* Variant = Definition->FindMatchingVariant(Key.VariantBits))
		{
			UMaterialInterface* OverrideMaterial = Variant->MaterialOverride.Get();
			if (!OverrideMaterial && !Variant->MaterialOverride.IsNull()) OverrideMaterial = Variant->MaterialOverride.LoadSynchronous();
			const bool bHasTint = !Variant->Tint.Equals(FLinearColor::White, 1e-3f);

			const int32 NumSlots = FMath::Max(1, HISM->GetNumMaterials());
			for (int32 SlotIdx = 0; SlotIdx < NumSlots; ++SlotIdx)
			{
				if (OverrideMaterial && !bHasTint)
				{
					HISM->SetMaterial(SlotIdx, OverrideMaterial);
				}
				else if (bHasTint)
				{
					UMaterialInterface* TintParent = OverrideMaterial ? OverrideMaterial : HISM->GetMaterial(SlotIdx);
					if (!TintParent) TintParent = Mesh->GetMaterial(SlotIdx);
					if (TintParent)
					{
						if (UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(TintParent, HISM))
						{
							ApplyVariantTintToMID(MID, Variant->Tint);
							HISM->SetMaterial(SlotIdx, MID);
						}
					}
				}
			}
		}
	}

	HISM->RegisterComponent();
	HISM->SetCullDistances(0, 0);
	HISM->SetCanEverAffectNavigation(false);

	// RemoveInstanceForGuid 假定 RemoveInstance 走 swap-with-last 语义（仅修补 LastIndex 这一个 handle）。
	HISM->SetRemoveSwap();

	BucketHISMs.Add(Key, HISM);

	UE_LOG(LogHomelandBuilder, Verbose,
		TEXT("InstancedLayoutRenderer: created bucket %s mesh=%s profile=%s."),
		*DescribeKey(Key),
		*GetNameSafe(Mesh),
		*EffectiveCollisionProfile.ToString());

	return HISM;
}

void UHB_InstancedLayoutRendererComponent::AddInstanceForItem(const FPlacedObjectItem& Item)
{
	if (ShouldSkipDueToNetMode())
	{
		return;
	}

	if (InstanceHandles.Contains(Item.InstanceId))
	{
		// Already tracked (defensive): treat as transform/variant update.
		UpdateInstanceTransformForItem(Item, InstanceHandles.FindChecked(Item.InstanceId));
		return;
	}

	UBuildingAssetDefinition* Definition = nullptr;
	UStaticMesh* Mesh = ResolveStaticMesh(Item.AssetId, static_cast<int32>(Item.VariantBits), Definition);

	// Actor-mode assets are handled by UHB_ActorLayoutRendererComponent; ISM renderer must skip them
	// on client/listen-server, but dedicated server needs HISM collision since ActorLayoutRenderer skips.
	const bool bIsDedicatedServer = GetWorld() && GetWorld()->GetNetMode() == NM_DedicatedServer;
	if (!bIsDedicatedServer && Definition && Definition->RenderMode == EHB_RenderMode::Actor) return;

	if (!Mesh)
	{
		UE_LOG(LogHomelandBuilder, Warning,
			TEXT("InstancedLayoutRenderer: failed to resolve mesh for asset=%s variantBits=%u; instance %s skipped."),
			*Item.AssetId.ToString(),
			Item.VariantBits,
			*Item.InstanceId.ToString(EGuidFormats::DigitsWithHyphensInBraces));
		return;
	}

	const FHB_AssetVariantKey Key(Item.AssetId, static_cast<int32>(Item.VariantBits));
	UHierarchicalInstancedStaticMeshComponent* HISM = EnsureBucket(Key, Mesh, Definition);
	if (!HISM) return;

	const FTransform InstanceTransform = MakeInstanceTransform(Item, Definition, bIsDedicatedServer);
	const int32 NewIndex = HISM->AddInstance(InstanceTransform, /*bWorldSpace*/ true);
	if (NewIndex == INDEX_NONE)
	{
		UE_LOG(LogHomelandBuilder, Warning,
			TEXT("InstancedLayoutRenderer: AddInstance failed for asset=%s instance=%s."),
			*Item.AssetId.ToString(),
			*Item.InstanceId.ToString(EGuidFormats::DigitsWithHyphensInBraces));
		return;
	}

	FHB_InstanceHandle Handle;
	Handle.BucketKey = Key;
	Handle.InstanceIndex = NewIndex;
	InstanceHandles.Add(Item.InstanceId, Handle);

	TArray<FGuid>& GuidArray = BucketInstanceToGuidMap.FindOrAdd(Key);
	if (GuidArray.IsValidIndex(NewIndex))
	{
		GuidArray[NewIndex] = Item.InstanceId;
	}
	else
	{
		if (NewIndex == GuidArray.Num())
		{
			GuidArray.Add(Item.InstanceId);
		}
		else
		{
			GuidArray.SetNum(NewIndex + 1);
			GuidArray[NewIndex] = Item.InstanceId;
		}
	}

	if (UWorld* World = GetWorld())
	{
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
	}

	UE_LOG(LogHomelandBuilder, Verbose,
		TEXT("InstancedLayoutRenderer: added instance %s to bucket %s at index=%d (count=%d)."),
		*Item.InstanceId.ToString(EGuidFormats::DigitsWithHyphensInBraces),
		*DescribeKey(Key),
		NewIndex,
		HISM->GetInstanceCount());
}

void UHB_InstancedLayoutRendererComponent::RemoveInstanceForGuid(const FGuid& InstanceId)
{
	const FHB_InstanceHandle* ExistingHandle = InstanceHandles.Find(InstanceId);
	if (!ExistingHandle) return;
	const FHB_InstanceHandle Handle = *ExistingHandle;

	TObjectPtr<UHierarchicalInstancedStaticMeshComponent>* HISMPtr = BucketHISMs.Find(Handle.BucketKey);
	if (!HISMPtr || !IsValid(HISMPtr->Get()))
	{
		InstanceHandles.Remove(InstanceId);
		if (UHB_LayoutPresentationSubsystem* PresentationSub = GetWorld() ? GetWorld()->GetSubsystem<UHB_LayoutPresentationSubsystem>() : nullptr)
		{
			PresentationSub->ApplyObjectRemoved(FPlacedObjectId(InstanceId));
		}
		return;
	}

	UHierarchicalInstancedStaticMeshComponent* HISM = HISMPtr->Get();
	const int32 RemovedIndex = Handle.InstanceIndex;
	const int32 LastIndex = HISM->GetInstanceCount() - 1;

	// 先验证 RemoveInstance 成功再修改反向映射表，防止失败时索引永久漂移 (P1-15)
	if (!HISM->RemoveInstance(RemovedIndex))
	{
		UE_LOG(LogHomelandBuilder, Warning,
			TEXT("InstancedLayoutRenderer: RemoveInstance failed for index=%d in bucket %s."),
			RemovedIndex,
			*DescribeKey(Handle.BucketKey));
		return;
	}

	InstanceHandles.Remove(InstanceId);

	UHB_LayoutPresentationSubsystem* PresentationSub = GetWorld() ? GetWorld()->GetSubsystem<UHB_LayoutPresentationSubsystem>() : nullptr;

	// HISM swaps the removed slot with the last instance; patch any handle that pointed to LastIndex in O(1).
	if (TArray<FGuid>* GuidArray = BucketInstanceToGuidMap.Find(Handle.BucketKey))
	{
		if (GuidArray->IsValidIndex(RemovedIndex))
		{
			if (RemovedIndex != LastIndex && GuidArray->IsValidIndex(LastIndex))
			{
				const FGuid SwappedGuid = (*GuidArray)[LastIndex];
				if (FHB_InstanceHandle* SwappedHandle = InstanceHandles.Find(SwappedGuid))
				{
					SwappedHandle->InstanceIndex = RemovedIndex;
				}
				if (PresentationSub)
				{
					PresentationSub->NotifyInstanceIndexChanged(FPlacedObjectId(SwappedGuid), RemovedIndex);
				}
			}
			GuidArray->RemoveAtSwap(RemovedIndex, EAllowShrinking::No);
		}
	}

	if (PresentationSub)
	{
		PresentationSub->ApplyObjectRemoved(FPlacedObjectId(InstanceId));
	}

	UE_LOG(LogHomelandBuilder, Verbose,
		TEXT("InstancedLayoutRenderer: removed instance %s from bucket %s (newCount=%d)."),
		*InstanceId.ToString(EGuidFormats::DigitsWithHyphensInBraces),
		*DescribeKey(Handle.BucketKey),
		HISM->GetInstanceCount());
}

void UHB_InstancedLayoutRendererComponent::UpdateInstanceTransformForItem(const FPlacedObjectItem& Item, const FHB_InstanceHandle& Handle)
{
	if (TObjectPtr<UHierarchicalInstancedStaticMeshComponent>* HISMPtr = BucketHISMs.Find(Handle.BucketKey))
	{
		if (UHierarchicalInstancedStaticMeshComponent* HISM = HISMPtr->Get())
		{
			const bool bIsDedicatedServer = GetWorld() && GetWorld()->GetNetMode() == NM_DedicatedServer;
			UBuildingAssetDefinition* Definition = bIsDedicatedServer ? ResolveDefinition(Item.AssetId) : nullptr;
			HISM->UpdateInstanceTransform(Handle.InstanceIndex, MakeInstanceTransform(Item, Definition, bIsDedicatedServer), /*bWorldSpace*/ true, /*bMarkRenderStateDirty*/ true, /*bTeleport*/ true);
		}
	}
}

void UHB_InstancedLayoutRendererComponent::HandleItemAdded(UHB_BuildReplicationComponent* InComponent, const FPlacedObjectItem& Item)
{
	(void)InComponent;
	AddInstanceForItem(Item);
}

void UHB_InstancedLayoutRendererComponent::HandleItemChanged(UHB_BuildReplicationComponent* InComponent, const FPlacedObjectItem& Item)
{
	(void)InComponent;
	if (ShouldSkipDueToNetMode())
	{
		return;
	}

	const FHB_AssetVariantKey NewKey(Item.AssetId, static_cast<int32>(Item.VariantBits));

	if (FHB_InstanceHandle* Existing = InstanceHandles.Find(Item.InstanceId))
	{
		if (Existing->BucketKey == NewKey)
		{
			UpdateInstanceTransformForItem(Item, *Existing);
			return;
		}

		// Variant or asset bucket changed -> remove from old bucket, add to new.
		RemoveInstanceForGuid(Item.InstanceId);
	}

	AddInstanceForItem(Item);
}

void UHB_InstancedLayoutRendererComponent::HandleItemRemoved(UHB_BuildReplicationComponent* InComponent, const FPlacedObjectItem& Item)
{
	(void)InComponent;
	RemoveInstanceForGuid(Item.InstanceId);
}

bool UHB_InstancedLayoutRendererComponent::SetInstanceHidden(const FGuid& InstanceId, bool bHidden)
{
	const FHB_InstanceHandle* Handle = InstanceHandles.Find(InstanceId);
	if (!Handle) return false;

	TObjectPtr<UHierarchicalInstancedStaticMeshComponent>* HISMPtr = BucketHISMs.Find(Handle->BucketKey);
	if (!HISMPtr || !HISMPtr->Get()) return false;

	UHierarchicalInstancedStaticMeshComponent* HISM = HISMPtr->Get();
	if (bHidden)
	{
		FTransform CurrentTransform;
		if (HISM->GetInstanceTransform(Handle->InstanceIndex, CurrentTransform, true))
		{
			CurrentTransform.SetScale3D(FVector::ZeroVector);
			return HISM->UpdateInstanceTransform(Handle->InstanceIndex, CurrentTransform, true, true, true);
		}
		return false;
	}

	if (CachedReplicationComponent.IsValid())
	{
		FPlacedObjectRecord Record;
		if (CachedReplicationComponent->FindRecord(FPlacedObjectId(InstanceId), Record))
		{
			FPlacedObjectItem Item;
			HB_ReplicationConv::ToItem(Record, Item);
			const bool bIsDedicatedServer = GetWorld() && GetWorld()->GetNetMode() == NM_DedicatedServer;
			UBuildingAssetDefinition* Definition = bIsDedicatedServer ? ResolveDefinition(Item.AssetId) : nullptr;
			return HISM->UpdateInstanceTransform(Handle->InstanceIndex, MakeInstanceTransform(Item, Definition, bIsDedicatedServer), true, true, true);
		}
	}

	return false;
}

bool UHB_InstancedLayoutRendererComponent::SetInstanceTransformAndHidden(const FGuid& InstanceId, const FTransform& NewWorldTransform, bool bHidden)
{
	const FHB_InstanceHandle* Handle = InstanceHandles.Find(InstanceId);
	if (!Handle) return false;

	TObjectPtr<UHierarchicalInstancedStaticMeshComponent>* HISMPtr = BucketHISMs.Find(Handle->BucketKey);
	if (!HISMPtr || !HISMPtr->Get()) return false;

	UHierarchicalInstancedStaticMeshComponent* HISM = HISMPtr->Get();
	if (bHidden)
	{
		FTransform CurrentTransform;
		if (HISM->GetInstanceTransform(Handle->InstanceIndex, CurrentTransform, true))
		{
			CurrentTransform.SetScale3D(FVector::ZeroVector);
			return HISM->UpdateInstanceTransform(Handle->InstanceIndex, CurrentTransform, true, true, true);
		}
		return false;
	}

	const bool bIsDedicatedServer = GetWorld() && GetWorld()->GetNetMode() == NM_DedicatedServer;
	const UBuildingAssetDefinition* Definition = bIsDedicatedServer ? ResolveDefinition(Handle->BucketKey.AssetId) : nullptr;
	const FTransform FinalTransform = ApplyCDORelativeTransform(NewWorldTransform, Definition, bIsDedicatedServer);
	return HISM->UpdateInstanceTransform(Handle->InstanceIndex, FinalTransform, true, true, true);
}

bool UHB_InstancedLayoutRendererComponent::FindGuidByInstance(const UPrimitiveComponent* Comp, int32 InstanceIndex, FGuid& OutGuid) const
{
	OutGuid.Invalidate();
	if (!Comp || InstanceIndex == INDEX_NONE) return false;

	for (const auto& Pair : BucketHISMs)
	{
		if (Pair.Value == Comp)
		{
			if (const TArray<FGuid>* GuidArray = BucketInstanceToGuidMap.Find(Pair.Key))
			{
				if (GuidArray->IsValidIndex(InstanceIndex))
				{
					OutGuid = (*GuidArray)[InstanceIndex];
					return OutGuid.IsValid();
				}
			}
			break;
		}
	}
	return false;
}

int32 UHB_InstancedLayoutRendererComponent::FindInstanceIndex(const FGuid& InstanceId) const
{
	if (!InstanceId.IsValid()) return INDEX_NONE;
	if (const FHB_InstanceHandle* Handle = InstanceHandles.Find(InstanceId)) return Handle->InstanceIndex;
	return INDEX_NONE;
}
