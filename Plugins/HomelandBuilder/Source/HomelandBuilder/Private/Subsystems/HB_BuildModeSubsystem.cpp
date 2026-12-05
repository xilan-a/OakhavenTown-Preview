// Copyright Epic Games, Inc. All Rights Reserved.

#include "Subsystems/HB_BuildModeSubsystem.h"

#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Modules/HB_Rule_RequireSnap.h"
#include "Subsystems/HB_SnapRegistry.h"
#include "HomelandBuilderLog.h"
#include "Types/HB_InfoMessageTags.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "Components/HB_BuildReplicationComponent.h"
#include "Types/HB_ReplicationTypes.h"
#include "Components/HB_ActorLayoutRendererComponent.h"
#include "Components/HB_InstancedLayoutRendererComponent.h"
#include "Subsystems/HB_BuildAssetRegistry.h"
#include "Subsystems/HB_BuildAuthorityService.h"
#include "Camera/HB_BuildCameraActor.h"
#include "Settings/HB_BuildModeSettings.h"
#include "Settings/HB_DeveloperSettings.h"
#include "Components/HB_BuildRequestComponent.h"
#include "Subsystems/HB_BridgeSubsystem.h"
#include "Actors/HB_GhostPreviewActor.h"
#include "Subsystems/HB_LayoutPresentationSubsystem.h"
#include "Subsystems/HB_ParcelRegistry.h"
#include "Actors/HB_ParcelRuntimeActor.h"
#include "Actors/HB_PlacedActorBase.h"
#include "Ports/HB_PlacedActorInterface.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Pawn.h"
#include "InputActionValue.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "TimerManager.h"
#include "EngineUtils.h"
#include "Types/HB_Tags.h"
#include "Actors/HB_PlacedBuildingElements.h"

namespace
{
	bool FindBestFreeSocketForCursorAndRay(
		UHB_SnapRegistry* SnapRegistry,
		const FVector& TargetLocation,
		const FVector& RayStart,
		const FVector& RayEnd,
		EHB_AttachDirection RequiredDirection,
		const FGameplayTag& RequiredCategoryTag,
		float SearchRadius,
		const FPlacedObjectId& AllowedAttacher,
		FHB_SnapSocketHandle& OutHandle,
		FTransform& OutSocketWorld)
	{
		if (!SnapRegistry || SearchRadius <= 0.f || !RequiredCategoryTag.IsValid()) return false;

		TArray<FHB_SnapSocketHandle> FreeHandles;
		SnapRegistry->QueryFreeSockets(RequiredCategoryTag, RequiredDirection, FVector::ZeroVector, 0.f, FreeHandles);

		if (AllowedAttacher.IsValid())
		{
			FHB_SnapSocketHandle SelfHandle;
			FTransform SelfTransform;
			if (SnapRegistry->FindCompatibleFreeSocket(
				TargetLocation,
				RequiredDirection,
				RequiredCategoryTag,
				SearchRadius * 2.f + 250.f,
				AllowedAttacher,
				SelfHandle,
				SelfTransform))
			{
				FreeHandles.AddUnique(SelfHandle);
			}
		}

		const double MaxDistSq = FMath::Square(static_cast<double>(SearchRadius));
		double BestDistSq = MaxDistSq;
		bool bFound = false;

		for (const FHB_SnapSocketHandle& Handle : FreeHandles)
		{
			FTransform SocketWorld;
			if (!SnapRegistry->GetSocketWorldTransform(Handle, SocketWorld)) continue;

			const FVector SocketLoc = SocketWorld.GetLocation();
			const double DistToTargetSq = FVector::DistSquared(SocketLoc, TargetLocation);
			const double DistToRaySq = FMath::PointDistToSegmentSquared(SocketLoc, RayStart, RayEnd);
			const double EffectiveDistSq = FMath::Min(DistToTargetSq, DistToRaySq);
			if (EffectiveDistSq <= BestDistSq)
			{
				BestDistSq = EffectiveDistSq;
				OutHandle = Handle;
				OutSocketWorld = SocketWorld;
				bFound = true;
			}
		}

		return bFound;
	}

	template <typename T>
	T* ResolveCachedSoftObject(
		const TSoftObjectPtr<T>& SoftPtr,
		TObjectPtr<T>& CachedPtr,
		FSoftObjectPath& CachedPath)
	{
		const FSoftObjectPath& TargetPath = SoftPtr.ToSoftObjectPath();
		if (TargetPath.IsNull())
		{
			CachedPtr = nullptr;
			CachedPath.Reset();
			return nullptr;
		}

		if (CachedPath == TargetPath)
		{
			return CachedPtr.Get();
		}

		CachedPath = TargetPath;
		CachedPtr = SoftPtr.Get();
		if (!CachedPtr)
		{
			CachedPtr = SoftPtr.LoadSynchronous();
		}
		return CachedPtr.Get();
	}

	template <typename T>
	TSubclassOf<T> ResolveCachedSoftClass(
		const TSoftClassPtr<T>& SoftClassPtr,
		TObjectPtr<UClass>& CachedClass,
		FSoftObjectPath& CachedPath)
	{
		const FSoftObjectPath& TargetPath = SoftClassPtr.ToSoftObjectPath();
		if (TargetPath.IsNull())
		{
			CachedClass = nullptr;
			CachedPath.Reset();
			return nullptr;
		}

		if (CachedPath == TargetPath)
		{
			return CachedClass.Get();
		}

		CachedPath = TargetPath;
		CachedClass = SoftClassPtr.Get();
		if (!CachedClass)
		{
			CachedClass = SoftClassPtr.LoadSynchronous();
		}
		return CachedClass.Get();
	}

	bool DoesPredictedLayoutMatchReplication(const FBuildLayoutState& Predicted, const UHB_BuildReplicationComponent* RepComp)
	{
		if (!RepComp) return true;

		const TArray<FPlacedObjectItem>& RepItems = RepComp->GetItems();
		if (Predicted.PlacedObjects.Num() != RepItems.Num()) return false;

		TMap<FPlacedObjectId, const FPlacedObjectItem*> RepById;
		RepById.Reserve(RepItems.Num());
		for (const FPlacedObjectItem& RepItem : RepItems)
		{
			RepById.Add(RepItem.GetObjectId(), &RepItem);
		}
		if (RepById.Num() != Predicted.PlacedObjects.Num()) return false;

		for (const FPlacedObjectRecord& Record : Predicted.PlacedObjects)
		{
			const FPlacedObjectItem* const* FoundPtr = RepById.Find(Record.ObjectId);
			if (!FoundPtr || !(*FoundPtr)) return false;

			const FPlacedObjectItem& RepItem = *(*FoundPtr);
			if (Record.AssetId != RepItem.AssetId) return false;
			if (Record.AttachedSocketHandle.ProviderId != RepItem.AttachedSocketHandle.ProviderId) return false;
			if (FVector::DistSquared(Record.Transform.Location, FVector(RepItem.Location)) > 1.0) return false;
			if (!Record.Transform.Rotation.Equals(RepItem.Rotation, 0.5)) return false;
		}

		return true;
	}
}

UHB_BuildModeSubsystem::UHB_BuildModeSubsystem()
{
	GhostPreviewActorClass = AHB_GhostPreviewActor::StaticClass();
}

void UHB_BuildModeSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	const UHB_BuildModeSettings* Settings = GetDefault<UHB_BuildModeSettings>();
	if (Settings)
	{
		BuildModeMappingContext = Settings->BuildModeMappingContext;
		BuildModeMappingPriority = Settings->BuildModeMappingPriority;
		ConfirmBuildAction = Settings->ConfirmBuildAction;
		CancelBuildAction = Settings->CancelBuildAction;
		RotatePreviewAction = Settings->RotatePreviewAction;
		CycleVariantAction = Settings->CycleVariantAction;
		UndoAction = Settings->UndoAction;
		RedoAction = Settings->RedoAction;
		DemolishAction = Settings->DemolishAction;
		ToggleCutawayAction = Settings->ToggleCutawayAction;
		PreviewTraceDistance = Settings->PreviewTraceDistance;
		PreviewYawStepDegrees = Settings->PreviewYawStepDegrees;
		bEnableGridSnapping = Settings->bEnableGridSnapping;
		GridSnapSize = Settings->GridSnapSize;
		DemolishMaxDistance = Settings->DemolishMaxDistance;
		DemolishHighlightOverlayMaterial = Settings->DemolishHighlightOverlayMaterial.LoadSynchronous();
		DemolishHighlightColor = Settings->DemolishHighlightColor;
		DemolishHighlightColorParameterName = Settings->DemolishHighlightColorParameterName;
		// Edit 高亮：未配置时回落到 Demolish 同款材质（同一描边材质，颜色不同）
		EditHighlightOverlayMaterial = Settings->EditHighlightOverlayMaterial.LoadSynchronous();
		if (!EditHighlightOverlayMaterial)
		{
			EditHighlightOverlayMaterial = DemolishHighlightOverlayMaterial;
		}
		EditHighlightColor = Settings->EditHighlightColor;
		EditHoverMaxDistance = Settings->EditHoverMaxDistance;
		if (UClass* PreviewClass = Settings->GhostPreviewActorClass.LoadSynchronous())
		{
			GhostPreviewActorClass = PreviewClass;
		}

		// Build Session（俯视相机会话）配置
		BuildSessionMappingContext = Settings->BuildSessionMappingContext;
		BuildSessionMappingPriority = Settings->BuildSessionMappingPriority;
		MoveCameraAction = Settings->MoveCameraAction;
		RotateCameraCWAction = Settings->RotateCameraCWAction;
		RotateCameraCCWAction = Settings->RotateCameraCCWAction;
		BeginDragRotateCameraAction = Settings->BeginDragRotateCameraAction;
		DragRotateAxisAction = Settings->DragRotateAxisAction;
		ZoomCameraAction = Settings->ZoomCameraAction;
		ExitBuildSessionAction = Settings->ExitBuildSessionAction;
		BuildCameraActorClass = Settings->BuildCameraActorClass;
		CameraMoveSpeed = Settings->CameraMoveSpeed;
		CameraDragRotateSensitivity = Settings->CameraDragRotateSensitivity;
		CameraSnapInterpSpeedDegPerSec = Settings->CameraSnapInterpSpeedDegPerSec;
		CameraArmLengthDefault = Settings->CameraArmLengthDefault;
		CameraArmLengthMin = Settings->CameraArmLengthMin;
		CameraArmLengthMax = Settings->CameraArmLengthMax;
		CameraZoomStep = Settings->CameraZoomStep;
		CameraPitchDegrees = Settings->CameraPitchDegrees;
		CameraXYPadding = Settings->CameraXYPadding;
		CameraZMin = Settings->CameraZMin;
		CameraZMax = Settings->CameraZMax;
		CameraInitialZ = Settings->CameraInitialZ;
		ViewTargetBlendTime = Settings->ViewTargetBlendTime;

		SessionArmLength = CameraArmLengthDefault;
	}

	CacheConfiguredInputAssets();
}

void UHB_BuildModeSubsystem::Deinitialize()
{
	ForceEndBuildSessionImmediate();
	UnbindBuildModeInput();
	UnbindReplicationComponentEvents();
	UnbindRequestComponentEvents();
	Super::Deinitialize();
}

void UHB_BuildModeSubsystem::Tick(float DeltaTime)
{
	if (IsValid(ParcelActorContext) && PendingCommands.Num() == 0)
	{
		if (UHB_BuildReplicationComponent* RepComp = ParcelActorContext->GetBuildReplicationComponent())
		{
			const int32 AuthRevision = RepComp->GetLayoutRevision();
			if (AuthRevision != LastObservedAuthorityRevision)
			{
				ResyncPredictedLayoutFromAuthority();
			}
			else if (AuthRevision > 0 &&
				AuthRevision == PredictedLayoutState.Revision &&
				!bEditPickupActive &&
				PredictedLayoutState.PlacedObjects.Num() != RepComp->GetItemCount())
			{
				ResyncPredictedLayoutFromAuthority();
			}
		}
	}

	if (bBuildSessionActive)
	{
		TickBuildCamera(DeltaTime);
	}

	if (bDemolishModeActive)
	{
		UpdateDemolishHoverFromCursor();
	}
	else if (bBuildModeActive)
	{
		UpdatePreviewFromCursor();
	}
	else if (bBuildSessionActive)
	{
		// 会话激活但无 Active Asset、也未处于拆除模式：跑“拾起式编辑”悬停。
		// 注意：bEditPickupActive=true 时 ActiveAssetDefinition 已被填回（Ghost 跟随），走的是
		// 上面 bBuildModeActive 的 UpdatePreviewFromCursor 分支，不会再进编辑悬停。
		UpdateEditHoverFromCursor();
	}

	// 待决命令超时保护：超过 5.0 秒未收到服务端回执时自动触发回滚，防止网络丢包锁死建造模式
	if (PendingCommands.Num() > 0)
	{
		const double CurrentTime = FPlatformTime::Seconds();
		for (int32 i = PendingCommands.Num() - 1; i >= 0; --i)
		{
			if (CurrentTime - PendingCommands[i].SubmissionTime > 5.0)
			{
				FPendingCommandEntry ExpiredEntry = PendingCommands[i];
				UE_LOG(LogHomelandBuilder, Warning,
					TEXT("Pending command for object %s timed out after 5s without authority response. Rolling back."),
					*ExpiredEntry.ObjectId.Value.ToString(EGuidFormats::DigitsWithHyphensInBraces));
				PendingCommands.RemoveAt(i);
				PendingPredictedCommandRefs.Remove(ExpiredEntry.Command.Get());
				RollbackPredictedCommand(ExpiredEntry);
			}
		}
	}
}

TStatId UHB_BuildModeSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UHB_BuildModeSubsystem, STATGROUP_Tickables);
}

bool UHB_BuildModeSubsystem::IsTickable() const
{
	// 会话激活时即使没有 Active Asset 也要 Tick，以驱动 Edit Hover 悬停高亮；在途命令超时判定亦需 Tick 驱动。
	return (bBuildModeActive || bBuildSessionActive || bDemolishModeActive || PendingCommands.Num() > 0) && !IsTemplate();
}

void UHB_BuildModeSubsystem::StartBuildMode(UBuildingAssetDefinition* InAssetDefinition)
{
	bBuildModeActive = true;
	SetActiveAssetDefinition(InAssetDefinition);
	ApplyBuildModeMappingContext(true);
	ForcePreviewUpdate();
	UE_LOG(LogHomelandBuilder, Log, TEXT("Build mode started with asset %s."), InAssetDefinition ? *InAssetDefinition->GetName() : TEXT("None"));
}

void UHB_BuildModeSubsystem::StopBuildMode()
{
	if (bEditPickupActive) CancelEditPickup();

	ApplyBuildModeMappingContext(false);
	SetDemolishModeActive(false);

	if (GhostPreviewActor)
	{
		GhostPreviewActor->ClearAttachedChildrenPreview();
		GhostPreviewActor->Destroy();
		GhostPreviewActor = nullptr;
	}

	if (DemolishHighlightComponent)
	{
		DemolishHighlightComponent->DestroyComponent();
		DemolishHighlightComponent = nullptr;
		DemolishHighlightMID = nullptr;
	}

	if (EditHighlightComponent)
	{
		EditHighlightComponent->DestroyComponent();
		EditHighlightComponent = nullptr;
		EditHighlightMID = nullptr;
	}
	EditHoveredObjectId = FPlacedObjectId();
	DemolishHoveredObjectId = FPlacedObjectId();
	bEditPickupActive = false;
	PickupOriginalRecord = FPlacedObjectRecord();
	PickupAttachedChildren.Reset();

	bBuildModeActive = false;
	ActiveAssetDefinition = nullptr;
	bActiveAssetIsCeiling = false;
	bActiveAssetIsWall = false;
	bActiveAssetIsFloor = false;
	CurrentValidation = FBuildPlacementValidationResult();
	if (!bBuildSessionActive) RestoreCutawayForCurrentParcel();
	UE_LOG(LogHomelandBuilder, Log, TEXT("Build mode stopped."));

	// 若处于会话中，同时退出会话（保留 back-compat：StopBuildMode 视为完整退出）。
	if (bBuildSessionActive)
	{
		EndBuildSession();
	}
}

void UHB_BuildModeSubsystem::SetParcelContext(const FParcelDefinition& InParcelDefinition, const FParcelRuntimeState& InRuntimeState)
{
	if (UHB_ParcelRegistry* Registry = UHB_ParcelRegistry::Get(this))
	{
		if (AParcelRuntimeActor* ResolvedParcelActor = Registry->FindParcel(InParcelDefinition.ParcelId))
		{
			ParcelDefinition = InParcelDefinition;
			ParcelRuntimeState = InRuntimeState;
			CurrentPlacementRequest.ParcelId = InParcelDefinition.ParcelId;
			SetParcelActorContext(ResolvedParcelActor);
			return;
		}
	}

	if (bEditPickupActive) CancelEditPickup();
	if (ParcelActorContext != nullptr || PredictedLayoutState.ParcelId != InParcelDefinition.ParcelId)
	{
		RestoreCutawayForCurrentParcel();
	}

	ParcelDefinition = InParcelDefinition;
	ParcelRuntimeState = InRuntimeState;
	CurrentPlacementRequest.ParcelId = InParcelDefinition.ParcelId;

	UnbindReplicationComponentEvents();
	ParcelActorContext = nullptr;
	CurrentPlacementContext.ParcelDefinition = InParcelDefinition;
	CurrentPlacementContext.RuntimeState = InRuntimeState;
	CurrentPlacementContext.ParcelWorldTransform = FTransform::Identity;
	PredictedLayoutState.ParcelId = InParcelDefinition.ParcelId;
	LastObservedAuthorityRevision = PredictedLayoutState.Revision;

	if (bBuildModeActive) ForcePreviewUpdate();
	if (bBuildSessionActive) UpdateCeilingCutaway();
}

void UHB_BuildModeSubsystem::SetParcelActorContext(AParcelRuntimeActor* InParcelActor)
{
	if (bEditPickupActive) CancelEditPickup();

	const bool bParcelChanged = (ParcelActorContext.Get() != InParcelActor);
	if (bParcelChanged)
	{
		RestoreCutawayForCurrentParcel();
		ClearEditHover();
		ClearDemolishHover();
		if (DemolishHighlightComponent && DemolishHighlightComponent->GetOwner() != InParcelActor)
		{
			DemolishHighlightComponent->DestroyComponent();
			DemolishHighlightComponent = nullptr;
			DemolishHighlightMID = nullptr;
		}
		if (EditHighlightComponent && EditHighlightComponent->GetOwner() != InParcelActor)
		{
			EditHighlightComponent->DestroyComponent();
			EditHighlightComponent = nullptr;
			EditHighlightMID = nullptr;
		}
	}

	UnbindReplicationComponentEvents();

	ParcelActorContext = InParcelActor;
	if (!ParcelActorContext) return;

	ParcelDefinition = ParcelActorContext->GetParcelDefinition();
	ParcelRuntimeState = ParcelActorContext->GetRuntimeState();
	CurrentPlacementContext = ParcelActorContext->MakePlacementContext();
	CurrentPlacementRequest.ParcelId = ParcelDefinition.ParcelId;
	PredictedLayoutState = ParcelActorContext->GetLayoutState();
	LastObservedAuthorityRevision = PredictedLayoutState.Revision;

	BindReplicationComponentEvents(ParcelActorContext->GetBuildReplicationComponent());

	if (bBuildModeActive) ForcePreviewUpdate();
	if (bBuildSessionActive) UpdateCeilingCutaway();
}

const FParcelDefinition& UHB_BuildModeSubsystem::GetParcelDefinition() const
{
	if (IsValid(ParcelActorContext))
	{
		const_cast<UHB_BuildModeSubsystem*>(this)->ParcelDefinition = ParcelActorContext->GetParcelDefinition();
	}
	return ParcelDefinition;
}

const FParcelRuntimeState& UHB_BuildModeSubsystem::GetParcelRuntimeState() const
{
	if (IsValid(ParcelActorContext))
	{
		const_cast<UHB_BuildModeSubsystem*>(this)->ParcelRuntimeState = ParcelActorContext->GetRuntimeState();
	}
	return ParcelRuntimeState;
}

void UHB_BuildModeSubsystem::ResyncPredictedLayoutFromAuthority()
{
	if (!IsValid(ParcelActorContext)) return;

	if (bEditPickupActive)
	{
		RestorePickedUpObjectsVisibility();
		bEditPickupActive = false;
		PickupOriginalRecord = FPlacedObjectRecord();
		PickupAttachedChildren.Reset();
		SetActiveAssetDefinition(nullptr);
		if (GhostPreviewActor)
		{
			GhostPreviewActor->ClearAttachedChildrenPreview();
			GhostPreviewActor->SetActorHiddenInGame(true);
		}
		bBuildModeActive = false;
		CurrentValidation = FBuildPlacementValidationResult();
	}

	ParcelDefinition = ParcelActorContext->GetParcelDefinition();
	ParcelRuntimeState = ParcelActorContext->GetRuntimeState();
	CurrentPlacementContext = ParcelActorContext->MakePlacementContext();
	PredictedLayoutState = ParcelActorContext->GetLayoutState();
	if (UHB_BuildReplicationComponent* RepComp = ParcelActorContext->GetBuildReplicationComponent())
	{
		PredictedLayoutState.Revision = RepComp->GetLayoutRevision();
	}
	LastObservedAuthorityRevision = PredictedLayoutState.Revision;
	ClearEditHover();
	ClearDemolishHover();
	InvalidateCutawayCache();
}

void UHB_BuildModeSubsystem::SetActiveAssetDefinition(UBuildingAssetDefinition* InAssetDefinition)
{
	if (bEditPickupActive && (!InAssetDefinition || InAssetDefinition->GetPrimaryAssetId() != PickupOriginalRecord.AssetId))
	{
		CancelEditPickup();
	}

	const bool bAssetChanged = (ActiveAssetDefinition != InAssetDefinition);
	ActiveAssetDefinition = InAssetDefinition;
	if (!bEditPickupActive && bAssetChanged)
	{
		CurrentPlacementRequest.VariantBits = (ActiveAssetDefinition && ActiveAssetDefinition->Variants.Num() > 0)
			? ActiveAssetDefinition->Variants[0].VariantBits
			: 0;
	}

	bActiveAssetIsCeiling = false;
	bActiveAssetIsWall = false;
	bActiveAssetIsFloor = false;
	if (ActiveAssetDefinition)
	{
		ClearEditHover();

		if (ActiveAssetDefinition->AllowedSocketTags.HasTag(HB_Tags::Socket::Ceiling) ||
			ActiveAssetDefinition->AllowedSocketTags.HasTag(HB_Tags::Surface::Ceiling) ||
			ActiveAssetDefinition->AssetTags.HasTag(HB_Tags::Socket::Ceiling) ||
			ActiveAssetDefinition->AssetTags.HasTag(HB_Tags::Surface::Ceiling))
		{
			bActiveAssetIsCeiling = true;
		}
		else if (ActiveAssetDefinition->AllowedSocketTags.HasTag(HB_Tags::Socket::Wall) ||
			ActiveAssetDefinition->AllowedSocketTags.HasTag(HB_Tags::Surface::Wall) ||
			ActiveAssetDefinition->AssetTags.HasTag(HB_Tags::Socket::Wall) ||
			ActiveAssetDefinition->AssetTags.HasTag(HB_Tags::Surface::Wall))
		{
			bActiveAssetIsWall = true;
		}
		if (ActiveAssetDefinition->AllowedSocketTags.HasTag(HB_Tags::Socket::Floor) ||
			ActiveAssetDefinition->AssetTags.HasTag(HB_Tags::Socket::Floor))
		{
			bActiveAssetIsFloor = true;
		}

		UClass* ResolvedClass = ActiveAssetDefinition->ActorClass.Get();
		if (!ResolvedClass && !ActiveAssetDefinition->ActorClass.IsNull())
		{
			ResolvedClass = ActiveAssetDefinition->ActorClass.LoadSynchronous();
		}
		if (ResolvedClass)
		{
			if (ResolvedClass->IsChildOf(AHB_PlacedCeiling::StaticClass()) || ResolvedClass->IsChildOf(AHB_PlacedCeilingDecor::StaticClass()))
			{
				bActiveAssetIsCeiling = true;
			}
			else if (ResolvedClass->IsChildOf(AHB_PlacedWall::StaticClass()) || ResolvedClass->IsChildOf(AHB_PlacedWallDecor::StaticClass()))
			{
				bActiveAssetIsWall = true;
			}
			else if (ResolvedClass->IsChildOf(AHB_PlacedFloor::StaticClass()))
			{
				bActiveAssetIsFloor = true;
			}
		}
	}

	CurrentPlacementRequest.AssetId = ActiveAssetDefinition ? ActiveAssetDefinition->GetPrimaryAssetId() : FPrimaryAssetId();

	if (GhostPreviewActor)
	{
		GhostPreviewActor->SetPreviewAsset(ActiveAssetDefinition);
		GhostPreviewActor->SetPreviewVariantBits(CurrentPlacementRequest.VariantBits);
	}

	if (bBuildModeActive) ForcePreviewUpdate();

	UpdateCeilingCutaway();
}

void UHB_BuildModeSubsystem::SetPreviewVariantBits(int32 InVariantBits)
{
	CurrentPlacementRequest.VariantBits = InVariantBits;
	if (GhostPreviewActor)
	{
		GhostPreviewActor->SetPreviewVariantBits(InVariantBits);
	}

	if (bBuildModeActive)
	{
		ForcePreviewUpdate();
	}
}

bool UHB_BuildModeSubsystem::IsBuildModeActive() const
{
	return bBuildModeActive;
}

FBuildPlacementValidationResult UHB_BuildModeSubsystem::GetCurrentValidation() const
{
	return CurrentValidation;
}

FTransform UHB_BuildModeSubsystem::GetCurrentPreviewTransform() const
{
	return FTransform(
		CurrentPlacementRequest.RequestedTransform.Rotation,
		CurrentPlacementRequest.RequestedTransform.Location,
		CurrentPlacementRequest.RequestedTransform.Scale3D);
}

FBuildLayoutState UHB_BuildModeSubsystem::GetPredictedLayoutState() const
{
	return PredictedLayoutState;
}

FBuildAuthorityPlacementRequest UHB_BuildModeSubsystem::GetLastAuthorityPlacementRequest() const
{
	return LastAuthorityPlacementRequest;
}

void UHB_BuildModeSubsystem::UnbindBuildModeInput()
{
	if (UEnhancedInputComponent* PrevInput = BoundInputComponent.Get())
	{
		for (const uint32 Handle : BoundInputActionHandles)
		{
			if (Handle != 0) PrevInput->RemoveBindingByHandle(Handle);
		}
	}
	BoundInputActionHandles.Reset();
	BoundInputComponent.Reset();
}

void UHB_BuildModeSubsystem::BindBuildModeInput(UEnhancedInputComponent* InputComponent)
{
	if (!InputComponent) return;
	if (BoundInputComponent == InputComponent) return;

	UnbindBuildModeInput();
	BoundInputComponent = InputComponent;

	if (UInputAction* ConfirmAction = GetConfirmBuildInputAction())
	{
		BoundInputActionHandles.Add(InputComponent->BindAction(ConfirmAction, ETriggerEvent::Started, this, &UHB_BuildModeSubsystem::HandleConfirmBuild).GetHandle());
	}
	else
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("ConfirmBuildAction is not configured."));
	}

	if (UInputAction* CancelAction = GetCancelBuildInputAction())
	{
		BoundInputActionHandles.Add(InputComponent->BindAction(CancelAction, ETriggerEvent::Started, this, &UHB_BuildModeSubsystem::HandleCancelBuild).GetHandle());
	}
	else
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("CancelBuildAction is not configured."));
	}

	if (UInputAction* RotateAction = GetRotatePreviewInputAction())
	{
		BoundInputActionHandles.Add(InputComponent->BindAction(RotateAction, ETriggerEvent::Started, this, &UHB_BuildModeSubsystem::HandleRotatePreview).GetHandle());
	}
	else
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("RotatePreviewAction is not configured."));
	}

	if (UInputAction* CycleAction = GetCycleVariantInputAction())
	{
		BoundInputActionHandles.Add(InputComponent->BindAction(CycleAction, ETriggerEvent::Started, this, &UHB_BuildModeSubsystem::HandleCycleVariant).GetHandle());
	}
	else
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("CycleVariantAction is not configured."));
	}

	if (UInputAction* UndoActionAsset = GetUndoInputAction())
	{
		BoundInputActionHandles.Add(InputComponent->BindAction(UndoActionAsset, ETriggerEvent::Started, this, &UHB_BuildModeSubsystem::HandleUndoInput).GetHandle());
	}
	else
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("UndoAction is not configured."));
	}

	if (UInputAction* RedoActionAsset = GetRedoInputAction())
	{
		BoundInputActionHandles.Add(InputComponent->BindAction(RedoActionAsset, ETriggerEvent::Started, this, &UHB_BuildModeSubsystem::HandleRedoInput).GetHandle());
	}
	else
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("RedoAction is not configured."));
	}

	if (UInputAction* DemolishActionAsset = GetDemolishInputAction())
	{
		BoundInputActionHandles.Add(InputComponent->BindAction(DemolishActionAsset, ETriggerEvent::Started, this, &UHB_BuildModeSubsystem::HandleDemolishInput).GetHandle());
	}
	else
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("DemolishAction is not configured."));
	}

	if (UInputAction* ToggleCutawayActionAsset = EnsureToggleCutawayAction())
	{
		BoundInputActionHandles.Add(InputComponent->BindAction(ToggleCutawayActionAsset, ETriggerEvent::Started, this, &UHB_BuildModeSubsystem::ToggleCutaway).GetHandle());
	}

	// ======== Build Session 相机控制 ========
	// 全部为可选——没配置不报错只 Warning，便于 Output Log 定位缺哪些 IA 资产。
	if (UInputAction* MoveAction = GetMoveCameraInputAction())
	{
		BoundInputActionHandles.Add(InputComponent->BindAction(MoveAction, ETriggerEvent::Triggered, this, &UHB_BuildModeSubsystem::HandleMoveCamera).GetHandle());
		BoundInputActionHandles.Add(InputComponent->BindAction(MoveAction, ETriggerEvent::Completed, this, &UHB_BuildModeSubsystem::HandleMoveCamera).GetHandle());
	}
	else
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("MoveCameraAction is not configured (WASD move disabled in build session)."));
	}

	if (UInputAction* RotCWAction = GetRotateCameraCWInputAction())
	{
		BoundInputActionHandles.Add(InputComponent->BindAction(RotCWAction, ETriggerEvent::Started, this, &UHB_BuildModeSubsystem::HandleRotateCameraCW).GetHandle());
	}
	else
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("RotateCameraCWAction is not configured (E rotation disabled in build session)."));
	}

	if (UInputAction* RotCCWAction = GetRotateCameraCCWInputAction())
	{
		BoundInputActionHandles.Add(InputComponent->BindAction(RotCCWAction, ETriggerEvent::Started, this, &UHB_BuildModeSubsystem::HandleRotateCameraCCW).GetHandle());
	}
	else
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("RotateCameraCCWAction is not configured (Q rotation disabled in build session)."));
	}

	if (UInputAction* DragAction = GetBeginDragRotateCameraInputAction())
	{
		BoundInputActionHandles.Add(InputComponent->BindAction(DragAction, ETriggerEvent::Started, this, &UHB_BuildModeSubsystem::HandleBeginDragRotate).GetHandle());
		BoundInputActionHandles.Add(InputComponent->BindAction(DragAction, ETriggerEvent::Completed, this, &UHB_BuildModeSubsystem::HandleEndDragRotate).GetHandle());
		BoundInputActionHandles.Add(InputComponent->BindAction(DragAction, ETriggerEvent::Canceled, this, &UHB_BuildModeSubsystem::HandleEndDragRotate).GetHandle());
	}
	else
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("BeginDragRotateCameraAction is not configured (middle-mouse drag-rotate disabled)."));
	}

	if (UInputAction* DragAxisAction = GetDragRotateAxisInputAction())
	{
		BoundInputActionHandles.Add(InputComponent->BindAction(DragAxisAction, ETriggerEvent::Triggered, this, &UHB_BuildModeSubsystem::HandleDragRotateAxis).GetHandle());
	}
	else
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("DragRotateAxisAction is not configured (middle-mouse drag axis disabled). 需要 Vector2D IA 绑 Mouse XY 2D-Axis."));
	}

	if (UInputAction* ZoomAction = GetZoomCameraInputAction())
	{
		BoundInputActionHandles.Add(InputComponent->BindAction(ZoomAction, ETriggerEvent::Triggered, this, &UHB_BuildModeSubsystem::HandleZoomCamera).GetHandle());
	}
	else
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("ZoomCameraAction is not configured (mouse-wheel zoom disabled)."));
	}

	if (UInputAction* ExitAction = GetExitBuildSessionInputAction())
	{
		BoundInputActionHandles.Add(InputComponent->BindAction(ExitAction, ETriggerEvent::Started, this, &UHB_BuildModeSubsystem::HandleExitBuildSessionInput).GetHandle());
	}
	else
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("ExitBuildSessionAction is not configured (no input-driven exit; only via UI close button)."));
	}
}

void UHB_BuildModeSubsystem::RefreshBuildModeMappingContext()
{
	// BuildMode IMC（含 Undo/Redo/Demolish/Confirm/Cancel/Rotate/Cycle）现在挂到"会话级别"：
	// 只要会话激活就常驻，无论是否选中某个 ActiveAsset；离开会话后回退到旧 bBuildModeActive 行为。
	// 这样玩家在会话里随时可以撤销/重做/切到拆除模式，与是否在 Ghost-跟鼠状态无关。
	ApplyBuildModeMappingContext(bBuildModeActive || bBuildSessionActive);
	ApplyBuildSessionMappingContext(bBuildSessionActive);
}

void UHB_BuildModeSubsystem::ForcePreviewUpdate()
{
	UpdatePreviewFromCursor();
}

UPlaceObjectBuildCommand* UHB_BuildModeSubsystem::CreatePlaceObjectCommand() const
{
	if (!ActiveAssetDefinition)
	{
		return nullptr;
	}

	APlayerController* PC = GetOwningPlayerController();
	if (!CanAffordActiveAssetPlacement(PC))
	{
		return nullptr;
	}

	UPlaceObjectBuildCommand* Command = NewObject<UPlaceObjectBuildCommand>(const_cast<UHB_BuildModeSubsystem*>(this));
	if (!Command)
	{
		return nullptr;
	}

	Command->Command.ParcelId = CurrentPlacementRequest.ParcelId;
	Command->Command.ObjectId = CurrentPlacementRequest.ObjectId.IsValid()
		? CurrentPlacementRequest.ObjectId
		: FPlacedObjectId(FGuid::NewGuid());
	Command->Command.AssetId = CurrentPlacementRequest.AssetId;
	Command->Command.RequestedTransform = CurrentPlacementRequest.RequestedTransform;
	Command->Command.VariantBits = CurrentPlacementRequest.VariantBits;
	Command->Command.Validation = CurrentValidation;
	Command->Command.AttachedSocketHandle = CurrentValidation.ResolvedSnapHandle;
	return Command;
}

URemoveObjectBuildCommand* UHB_BuildModeSubsystem::CreateRemoveObjectCommand(
	const FPlacedObjectId& InObjectId,
	const FPrimaryAssetId& InAssetId,
	const FBuildTransform& InPreviousTransform,
	int32 InPreviousVariantBits) const
{
	URemoveObjectBuildCommand* Command = NewObject<URemoveObjectBuildCommand>(const_cast<UHB_BuildModeSubsystem*>(this));
	if (!Command)
	{
		return nullptr;
	}

	Command->Command.ParcelId = CurrentPlacementRequest.ParcelId.IsValid()
		? CurrentPlacementRequest.ParcelId
		: (PredictedLayoutState.ParcelId.IsValid() ? PredictedLayoutState.ParcelId : ParcelDefinition.ParcelId);
	Command->Command.ObjectId = InObjectId;
	Command->Command.AssetId = InAssetId;
	Command->Command.PreviousTransform = InPreviousTransform;
	Command->Command.PreviousVariantBits = InPreviousVariantBits;
	return Command;
}

UChangeVariantBuildCommand* UHB_BuildModeSubsystem::CreateChangeVariantCommand(
	const FPlacedObjectId& InObjectId,
	const FPrimaryAssetId& InAssetId,
	const FBuildTransform& InObjectTransform,
	int32 InPreviousVariantBits,
	int32 InNewVariantBits) const
{
	UChangeVariantBuildCommand* Command = NewObject<UChangeVariantBuildCommand>(const_cast<UHB_BuildModeSubsystem*>(this));
	if (!Command)
	{
		return nullptr;
	}

	Command->Command.ParcelId = CurrentPlacementRequest.ParcelId.IsValid()
		? CurrentPlacementRequest.ParcelId
		: (PredictedLayoutState.ParcelId.IsValid() ? PredictedLayoutState.ParcelId : GetParcelDefinition().ParcelId);
	Command->Command.ObjectId = InObjectId;
	Command->Command.AssetId = InAssetId;
	Command->Command.ObjectTransform = InObjectTransform;
	Command->Command.PreviousVariantBits = InPreviousVariantBits;
	Command->Command.NewVariantBits = InNewVariantBits;
	return Command;
}

bool UHB_BuildModeSubsystem::SubmitCommand(UBuildCommandBase* Command)
{
	if (!Command) return false;

	if (PendingCommands.Num() > 0)
	{
		UE_LOG(LogHomelandBuilder, Log,
			TEXT("SubmitCommand: Blocked command because there are %d pending in-flight commands."),
			PendingCommands.Num());
		return false;
	}

	const int32 ClientRevisionBeforeApply = PredictedLayoutState.Revision;

	const bool bApplied = ApplyCommand(Command, true);
	if (!bApplied) return false;

	if (UPlaceObjectBuildCommand* PlaceCommand = Cast<UPlaceObjectBuildCommand>(Command))
	{
		LastAuthorityPlacementRequest = PlaceCommand->CreateAuthorityRequest(ClientRevisionBeforeApply);
		TrackPendingCommand(PlaceCommand->Command.ObjectId, PlaceCommand, ClientRevisionBeforeApply,
			EPendingCommandKind::NewSubmission, nullptr);
	}
	else if (URemoveObjectBuildCommand* RemoveCommand = Cast<URemoveObjectBuildCommand>(Command))
	{
		TrackPendingCommand(RemoveCommand->Command.ObjectId, RemoveCommand, ClientRevisionBeforeApply,
			EPendingCommandKind::NewSubmission, nullptr);
	}
	else if (UChangeVariantBuildCommand* VariantCommand = Cast<UChangeVariantBuildCommand>(Command))
	{
		TrackPendingCommand(VariantCommand->Command.ObjectId, VariantCommand, ClientRevisionBeforeApply,
			EPendingCommandKind::NewSubmission, nullptr);
	}
	else if (UMoveObjectBuildCommand* MoveCommand = Cast<UMoveObjectBuildCommand>(Command))
	{
		TrackPendingCommand(MoveCommand->Command.ObjectId, MoveCommand, ClientRevisionBeforeApply,
			EPendingCommandKind::NewSubmission, nullptr);
	}

	const uint64 DispatchSeq = ++AuthorityDispatchSequence;
	bLastAuthorityDispatchRejected = false;
	const bool bDispatched = DispatchAuthorityRequest(Command, ClientRevisionBeforeApply);
	if (!bDispatched || !Command->HasExecuted() || (AuthorityDispatchSequence == DispatchSeq && bLastAuthorityDispatchRejected))
	{
		return false;
	}
	return true;
}

int32 UHB_BuildModeSubsystem::GetPendingCommandCount() const
{
	return PendingCommands.Num();
}

bool UHB_BuildModeSubsystem::CanUndo() const
{
	if (!UHB_DeveloperSettings::GetActiveConfig(this).BuildEditing.bEnableUndoRedo) return false;
	return CommandHistory.Num() > 0;
}

bool UHB_BuildModeSubsystem::CanRedo() const
{
	if (!UHB_DeveloperSettings::GetActiveConfig(this).BuildEditing.bEnableUndoRedo) return false;
	return RedoHistory.Num() > 0;
}

bool UHB_BuildModeSubsystem::UndoLastCommand()
{
	if (!UHB_DeveloperSettings::GetActiveConfig(this).BuildEditing.bEnableUndoRedo) return false;
	if (bEditPickupActive) CancelEditPickup();

	if (CommandHistory.Num() == 0) return false;

	// 与 SubmitCommand 相同的闸门：有命令在途时不允许再发。
	// 权威回执只带 ObjectId，而「放置 X」的撤销正是「移除 X」—— 两条命令 ObjectId 相同。
	// 若同时在途，HandleAuthorityResult 无法区分回执属于哪一条，回滚会作用到错误的命令上。
	if (PendingCommands.Num() > 0)
	{
		UE_LOG(LogHomelandBuilder, Log,
			TEXT("UndoLastCommand: blocked because there are %d pending in-flight commands."),
			PendingCommands.Num());
		return false;
	}

	UBuildCommandBase* Original = CommandHistory.Last();
	if (!Original)
	{
		CommandHistory.Pop();
		return false;
	}

	UBuildCommandBase* Inverse = MakeInverseCommand(Original);
	if (!Inverse)
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("UndoLastCommand: failed to build inverse for command class '%s'."), *Original->GetClass()->GetName());
		return false;
	}

	const int32 ClientRevisionBeforeApply = PredictedLayoutState.Revision;

	if (!ApplyCommand(Inverse, false))
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("Undo failed: inverse apply rejected by predicted layout."));
		return false;
	}

	CommandHistory.Pop();
	RedoHistory.Add(Original);

	FPlacedObjectId DispatchedObjectId;
	if (UPlaceObjectBuildCommand* InversePlace = Cast<UPlaceObjectBuildCommand>(Inverse))
	{
		DispatchedObjectId = InversePlace->Command.ObjectId;
		LastAuthorityPlacementRequest = InversePlace->CreateAuthorityRequest(ClientRevisionBeforeApply);
	}
	else if (URemoveObjectBuildCommand* InverseRemove = Cast<URemoveObjectBuildCommand>(Inverse))
	{
		DispatchedObjectId = InverseRemove->Command.ObjectId;
	}
	else if (UChangeVariantBuildCommand* InverseVariant = Cast<UChangeVariantBuildCommand>(Inverse))
	{
		DispatchedObjectId = InverseVariant->Command.ObjectId;
	}
	else if (UMoveObjectBuildCommand* InverseMove = Cast<UMoveObjectBuildCommand>(Inverse))
	{
		DispatchedObjectId = InverseMove->Command.ObjectId;
	}

	TrackPendingCommand(DispatchedObjectId, Inverse, ClientRevisionBeforeApply,
		EPendingCommandKind::UndoSubmission, Original);

	const uint64 DispatchSeq = ++AuthorityDispatchSequence;
	bLastAuthorityDispatchRejected = false;
	const bool bDispatched = DispatchAuthorityRequest(Inverse, ClientRevisionBeforeApply);
	if (!bDispatched || !Inverse->HasExecuted() || (AuthorityDispatchSequence == DispatchSeq && bLastAuthorityDispatchRejected))
	{
		return false;
	}

	UE_LOG(LogHomelandBuilder, Log,
		TEXT("Undo dispatched. Predicted revision=%d objects=%d (inverse class=%s)."),
		PredictedLayoutState.Revision,
		PredictedLayoutState.PlacedObjects.Num(),
		*Inverse->GetClass()->GetName());
	return true;
}

bool UHB_BuildModeSubsystem::RedoLastCommand()
{
	if (!UHB_DeveloperSettings::GetActiveConfig(this).BuildEditing.bEnableUndoRedo) return false;
	if (bEditPickupActive) CancelEditPickup();

	if (RedoHistory.Num() == 0) return false;

	// 同 UndoLastCommand：回执按 ObjectId 匹配，命令在途时不能再发同一对象的命令。
	if (PendingCommands.Num() > 0)
	{
		UE_LOG(LogHomelandBuilder, Log,
			TEXT("RedoLastCommand: blocked because there are %d pending in-flight commands."),
			PendingCommands.Num());
		return false;
	}

	UBuildCommandBase* Original = RedoHistory.Last();
	if (!Original)
	{
		RedoHistory.Pop();
		return false;
	}

	const int32 ClientRevisionBeforeApply = PredictedLayoutState.Revision;

	if (!ApplyCommand(Original, false))
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("Redo failed: command apply rejected by predicted layout."));
		return false;
	}

	RedoHistory.Pop();
	CommandHistory.Add(Original);

	FPlacedObjectId DispatchedObjectId;
	if (UPlaceObjectBuildCommand* PlaceCommand = Cast<UPlaceObjectBuildCommand>(Original))
	{
		DispatchedObjectId = PlaceCommand->Command.ObjectId;
		LastAuthorityPlacementRequest = PlaceCommand->CreateAuthorityRequest(ClientRevisionBeforeApply);
	}
	else if (URemoveObjectBuildCommand* RemoveCommand = Cast<URemoveObjectBuildCommand>(Original))
	{
		DispatchedObjectId = RemoveCommand->Command.ObjectId;
	}
	else if (UChangeVariantBuildCommand* VariantCommand = Cast<UChangeVariantBuildCommand>(Original))
	{
		DispatchedObjectId = VariantCommand->Command.ObjectId;
	}
	else if (UMoveObjectBuildCommand* MoveCommand = Cast<UMoveObjectBuildCommand>(Original))
	{
		DispatchedObjectId = MoveCommand->Command.ObjectId;
	}

	TrackPendingCommand(DispatchedObjectId, Original, ClientRevisionBeforeApply,
		EPendingCommandKind::RedoSubmission, nullptr);

	const uint64 DispatchSeq = ++AuthorityDispatchSequence;
	bLastAuthorityDispatchRejected = false;
	const bool bDispatched = DispatchAuthorityRequest(Original, ClientRevisionBeforeApply);
	if (!bDispatched || !Original->HasExecuted() || (AuthorityDispatchSequence == DispatchSeq && bLastAuthorityDispatchRejected))
	{
		return false;
	}

	UE_LOG(LogHomelandBuilder, Log,
		TEXT("Redo dispatched. Predicted revision=%d objects=%d (class=%s)."),
		PredictedLayoutState.Revision,
		PredictedLayoutState.PlacedObjects.Num(),
		*Original->GetClass()->GetName());
	return true;
}

void UHB_BuildModeSubsystem::ToggleDemolishMode()
{
	SetDemolishModeActive(!bDemolishModeActive);
}

void UHB_BuildModeSubsystem::SetDemolishModeActive(bool bInActive)
{
	if (bInActive && !UHB_DeveloperSettings::GetActiveConfig(this).BuildEditing.bEnableDemolish) return;
	if (bDemolishModeActive == bInActive) return;

	if (bInActive)
	{
		if (bEditPickupActive) CancelEditPickup();
		SetActiveAssetDefinition(nullptr);
		bBuildModeActive = false;
	}

	bDemolishModeActive = bInActive;
	if (bDemolishModeActive)
	{
		ClearEditHover();
		if (GhostPreviewActor) GhostPreviewActor->SetActorHiddenInGame(true);
		UpdateDemolishHoverFromCursor();
	}
	else
	{
		ClearDemolishHover();
		ForcePreviewUpdate();
	}

	UpdateCeilingCutaway();
}

UBuildCommandBase* UHB_BuildModeSubsystem::MakeInverseCommand(UBuildCommandBase* Original) const
{
	if (!Original) return nullptr;

	UHB_BuildModeSubsystem* MutableThis = const_cast<UHB_BuildModeSubsystem*>(this);

	if (UPlaceObjectBuildCommand* PlaceCommand = Cast<UPlaceObjectBuildCommand>(Original))
	{
		URemoveObjectBuildCommand* Inverse = NewObject<URemoveObjectBuildCommand>(MutableThis);
		if (!Inverse) return nullptr;
		Inverse->Command.ParcelId = PlaceCommand->Command.ParcelId;
		Inverse->Command.ObjectId = PlaceCommand->Command.ObjectId;
		Inverse->Command.AssetId = PlaceCommand->Command.AssetId;
		Inverse->Command.PreviousTransform = PlaceCommand->Command.RequestedTransform;
		Inverse->Command.PreviousVariantBits = PlaceCommand->Command.VariantBits;
		Inverse->Command.PreviousAttachedSocketHandle = PlaceCommand->Command.AttachedSocketHandle;
		Inverse->Command.PreviousRuntimeState = PlaceCommand->Command.RuntimeState;
		Inverse->Command.PreviousFlags = PlaceCommand->Command.Flags;
		Inverse->CascadeRemovedChildren = PlaceCommand->CascadePlacedChildren;
		return Inverse;
	}

	if (URemoveObjectBuildCommand* RemoveCommand = Cast<URemoveObjectBuildCommand>(Original))
	{
		UPlaceObjectBuildCommand* Inverse = NewObject<UPlaceObjectBuildCommand>(MutableThis);
		if (!Inverse) return nullptr;
		Inverse->Command.ParcelId = RemoveCommand->Command.ParcelId;
		Inverse->Command.ObjectId = RemoveCommand->Command.ObjectId;
		Inverse->Command.AssetId = RemoveCommand->Command.AssetId;
		Inverse->Command.RequestedTransform = RemoveCommand->Command.PreviousTransform;
		Inverse->Command.VariantBits = RemoveCommand->Command.PreviousVariantBits;
		Inverse->Command.AttachedSocketHandle = RemoveCommand->Command.PreviousAttachedSocketHandle;
		Inverse->Command.RuntimeState = RemoveCommand->Command.PreviousRuntimeState;
		Inverse->Command.Flags = RemoveCommand->Command.PreviousFlags;
		Inverse->CascadePlacedChildren = RemoveCommand->CascadeRemovedChildren;
		return Inverse;
	}

	if (UChangeVariantBuildCommand* VariantCommand = Cast<UChangeVariantBuildCommand>(Original))
	{
		UChangeVariantBuildCommand* Inverse = NewObject<UChangeVariantBuildCommand>(MutableThis);
		if (!Inverse) return nullptr;
		Inverse->Command.ParcelId = VariantCommand->Command.ParcelId;
		Inverse->Command.ObjectId = VariantCommand->Command.ObjectId;
		Inverse->Command.AssetId = VariantCommand->Command.AssetId;
		Inverse->Command.ObjectTransform = VariantCommand->Command.ObjectTransform;
		Inverse->Command.PreviousVariantBits = VariantCommand->Command.NewVariantBits;
		Inverse->Command.NewVariantBits = VariantCommand->Command.PreviousVariantBits;
		return Inverse;
	}

	if (UMoveObjectBuildCommand* MoveCommand = Cast<UMoveObjectBuildCommand>(Original))
	{
		UMoveObjectBuildCommand* Inverse = NewObject<UMoveObjectBuildCommand>(MutableThis);
		if (!Inverse) return nullptr;
		Inverse->Command.ParcelId = MoveCommand->Command.ParcelId;
		Inverse->Command.ObjectId = MoveCommand->Command.ObjectId;
		Inverse->Command.AssetId = MoveCommand->Command.AssetId;
		Inverse->Command.PreviousTransform = MoveCommand->Command.NewTransform;
		Inverse->Command.NewTransform = MoveCommand->Command.PreviousTransform;
		Inverse->CascadeMovedChildren = MoveCommand->CascadePreviousChildren;
		Inverse->CascadePreviousChildren = MoveCommand->CascadeMovedChildren;
		return Inverse;
	}

	return nullptr;
}

APlayerController* UHB_BuildModeSubsystem::GetOwningPlayerController() const
{
	const ULocalPlayer* LocalPlayer = GetLocalPlayer();
	return LocalPlayer ? LocalPlayer->GetPlayerController(GetWorld()) : nullptr;
}

bool UHB_BuildModeSubsystem::IsAuthorityContext() const
{
	if (ParcelActorContext)
	{
		return ParcelActorContext->HasAuthority();
	}

	const APlayerController* PlayerController = GetOwningPlayerController();
	return PlayerController ? PlayerController->HasAuthority() : false;
}

UHB_BuildRequestComponent* UHB_BuildModeSubsystem::EnsureBuildRequestComponent()
{
	if (UHB_BuildRequestComponent* Cached = CachedRequestComponent.Get())
	{
		return Cached;
	}

	APlayerController* PC = GetOwningPlayerController();
	if (!PC)
	{
		return nullptr;
	}

	UHB_BuildRequestComponent* Component = UHB_BuildRequestComponent::GetOrCreate(PC, /*bAddIfMissing*/ true);
	if (!Component)
	{
		return nullptr;
	}

	CachedRequestComponent = Component;
	BindRequestComponentEvents();
	return Component;
}

void UHB_BuildModeSubsystem::BindRequestComponentEvents()
{
	UHB_BuildRequestComponent* Component = CachedRequestComponent.Get();
	if (!Component)
	{
		return;
	}

	if (!Component->OnPlacementResult.IsAlreadyBound(this, &UHB_BuildModeSubsystem::HandleAuthorityResult))
	{
		Component->OnPlacementResult.AddDynamic(this, &UHB_BuildModeSubsystem::HandleAuthorityResult);
	}
}

void UHB_BuildModeSubsystem::UnbindRequestComponentEvents()
{
	if (UHB_BuildRequestComponent* Component = CachedRequestComponent.Get())
	{
		Component->OnPlacementResult.RemoveDynamic(this, &UHB_BuildModeSubsystem::HandleAuthorityResult);
	}
	CachedRequestComponent.Reset();
}

void UHB_BuildModeSubsystem::BindReplicationComponentEvents(UHB_BuildReplicationComponent* InComponent)
{
	if (!InComponent)
	{
		return;
	}

	CachedReplicationComponent = InComponent;
	ReplicationAddedHandle = InComponent->OnItemAdded.AddUObject(this, &UHB_BuildModeSubsystem::HandleReplicatedItemAdded);
	ReplicationChangedHandle = InComponent->OnItemChanged.AddUObject(this, &UHB_BuildModeSubsystem::HandleReplicatedItemChanged);
	ReplicationRemovedHandle = InComponent->OnItemRemoved.AddUObject(this, &UHB_BuildModeSubsystem::HandleReplicatedItemRemoved);
}

void UHB_BuildModeSubsystem::UnbindReplicationComponentEvents()
{
	if (UHB_BuildReplicationComponent* Component = CachedReplicationComponent.Get())
	{
		if (ReplicationAddedHandle.IsValid())
		{
			Component->OnItemAdded.Remove(ReplicationAddedHandle);
		}
		if (ReplicationChangedHandle.IsValid())
		{
			Component->OnItemChanged.Remove(ReplicationChangedHandle);
		}
		if (ReplicationRemovedHandle.IsValid())
		{
			Component->OnItemRemoved.Remove(ReplicationRemovedHandle);
		}
	}

	ReplicationAddedHandle.Reset();
	ReplicationChangedHandle.Reset();
	ReplicationRemovedHandle.Reset();
	CachedReplicationComponent.Reset();
}

bool UHB_BuildModeSubsystem::IsObjectPending(const FPlacedObjectId& ObjectId) const
{
	for (const FPendingCommandEntry& Entry : PendingCommands)
	{
		if (Entry.ObjectId.Value == ObjectId.Value) return true;

		if (const UPlaceObjectBuildCommand* PlaceCmd = Cast<UPlaceObjectBuildCommand>(Entry.Command.Get()))
		{
			for (const FPlacedObjectRecord& Child : PlaceCmd->CascadePlacedChildren)
			{
				if (Child.ObjectId.Value == ObjectId.Value) return true;
			}
		}
		else if (const URemoveObjectBuildCommand* RemoveCmd = Cast<URemoveObjectBuildCommand>(Entry.Command.Get()))
		{
			for (const FPlacedObjectRecord& Child : RemoveCmd->CascadeRemovedChildren)
			{
				if (Child.ObjectId.Value == ObjectId.Value) return true;
			}
		}
		else if (const UMoveObjectBuildCommand* MoveCmd = Cast<UMoveObjectBuildCommand>(Entry.Command.Get()))
		{
			for (const FPlacedObjectRecord& Child : MoveCmd->CascadeMovedChildren)
			{
				if (Child.ObjectId.Value == ObjectId.Value) return true;
			}
		}
	}
	return false;
}

void UHB_BuildModeSubsystem::HandleReplicatedItemAdded(UHB_BuildReplicationComponent* InComponent, const FPlacedObjectItem& Item)
{
	const int32 EffectiveAuthRevision = InComponent
		? FMath::Max(InComponent->GetLayoutRevision(), Item.Revision)
		: Item.Revision;
	LastObservedAuthorityRevision = FMath::Max(LastObservedAuthorityRevision, EffectiveAuthRevision);
	const FPlacedObjectId ObjectId(Item.InstanceId);

	const FParcelId EffectiveParcelId = PredictedLayoutState.ParcelId.IsValid()
		? PredictedLayoutState.ParcelId
		: GetParcelDefinition().ParcelId;

	FPlacedObjectRecord ServerRecord;
	HB_ReplicationConv::ToRecord(Item, EffectiveParcelId, ServerRecord);

	if (IsObjectPending(ObjectId))
	{
		// Self-originated placement; predicted state already contains the entry. Sync full record and revision.
		if (FPlacedObjectRecord* Existing = PredictedLayoutState.FindMutable(ObjectId))
		{
			*Existing = ServerRecord;
		}
		if (PredictedLayoutState.Revision < EffectiveAuthRevision) PredictedLayoutState.Revision = EffectiveAuthRevision;
		return;
	}

	if (FPlacedObjectRecord* Existing = PredictedLayoutState.FindMutable(ObjectId))
	{
		// Always merge full authoritative record (quantized transform, AttachedSocketHandle, RuntimeState, Flags)
		// even when Client_NotifyPlacementResult already cleared PendingCommands before FastArray arrived (P1-02).
		*Existing = ServerRecord;
	}
	else
	{
		PredictedLayoutState.PlacedObjects.Add(ServerRecord);
	}

	if (PendingCommands.Num() == 0)
	{
		PredictedLayoutState.Revision = EffectiveAuthRevision;
	}
	else
	{
		PredictedLayoutState.Revision = FMath::Max(PredictedLayoutState.Revision, EffectiveAuthRevision);
	}

	UE_LOG(LogHomelandBuilder, Verbose,
		TEXT("BuildModeSubsystem: replicated add merged into predicted state object=%s revision=%d."),
		*Item.InstanceId.ToString(EGuidFormats::DigitsWithHyphensInBraces),
		EffectiveAuthRevision);
}

void UHB_BuildModeSubsystem::HandleReplicatedItemChanged(UHB_BuildReplicationComponent* InComponent, const FPlacedObjectItem& Item)
{
	const int32 EffectiveAuthRevision = InComponent
		? FMath::Max(InComponent->GetLayoutRevision(), Item.Revision)
		: Item.Revision;
	LastObservedAuthorityRevision = FMath::Max(LastObservedAuthorityRevision, EffectiveAuthRevision);
	const FPlacedObjectId ObjectId(Item.InstanceId);

	const FParcelId EffectiveParcelId = PredictedLayoutState.ParcelId.IsValid()
		? PredictedLayoutState.ParcelId
		: GetParcelDefinition().ParcelId;

	FPlacedObjectRecord ServerRecord;
	HB_ReplicationConv::ToRecord(Item, EffectiveParcelId, ServerRecord);

	if (IsObjectPending(ObjectId))
	{
		if (FPlacedObjectRecord* Existing = PredictedLayoutState.FindMutable(ObjectId))
		{
			*Existing = ServerRecord;
		}
		PredictedLayoutState.Revision = FMath::Max(PredictedLayoutState.Revision, EffectiveAuthRevision);
		return;
	}

	if (FPlacedObjectRecord* Existing = PredictedLayoutState.FindMutable(ObjectId))
	{
		*Existing = ServerRecord;
	}
	else if (bEditPickupActive)
	{
		if (PickupOriginalRecord.ObjectId == ObjectId)
		{
			PickupOriginalRecord = ServerRecord;
		}
		else
		{
			for (FHB_PickupChildRecord& Child : PickupAttachedChildren)
			{
				if (Child.Record.ObjectId == ObjectId)
				{
					Child.Record = ServerRecord;
					break;
				}
			}
		}
	}

	if (PendingCommands.Num() == 0)
	{
		PredictedLayoutState.Revision = EffectiveAuthRevision;
	}
	else
	{
		PredictedLayoutState.Revision = FMath::Max(PredictedLayoutState.Revision, EffectiveAuthRevision);
	}
}

void UHB_BuildModeSubsystem::HandleReplicatedItemRemoved(UHB_BuildReplicationComponent* InComponent, const FPlacedObjectItem& Item)
{
	const int32 EffectiveAuthRevision = InComponent
		? FMath::Max(InComponent->GetLayoutRevision(), Item.Revision)
		: Item.Revision;
	LastObservedAuthorityRevision = FMath::Max(LastObservedAuthorityRevision, EffectiveAuthRevision);
	const FPlacedObjectId ObjectId(Item.InstanceId);

	if (IsObjectPending(ObjectId)) return;

	const bool bMatchesPickupParent = bEditPickupActive && PickupOriginalRecord.ObjectId == ObjectId;
	const bool bMatchesPickupChild = bEditPickupActive && PickupAttachedChildren.ContainsByPredicate(
		[&ObjectId](const FHB_PickupChildRecord& Child) { return Child.Record.ObjectId == ObjectId; });
	if (bMatchesPickupParent || bMatchesPickupChild)
	{
		RestorePickedUpObjectsVisibility();
		const int32 PreservedRev = PredictedLayoutState.Revision;
		if (PickupOriginalRecord.ObjectId.IsValid() && PickupOriginalRecord.ObjectId != ObjectId)
		{
			PredictedLayoutState.AddPlacedObject(PickupOriginalRecord);
		}
		for (const FHB_PickupChildRecord& Child : PickupAttachedChildren)
		{
			if (Child.Record.ObjectId.IsValid() && Child.Record.ObjectId != ObjectId)
			{
				PredictedLayoutState.AddPlacedObject(Child.Record);
			}
		}
		PredictedLayoutState.Revision = PreservedRev;

		bEditPickupActive = false;
		PickupOriginalRecord = FPlacedObjectRecord();
		PickupAttachedChildren.Reset();
		SetActiveAssetDefinition(nullptr);
		if (GhostPreviewActor)
		{
			GhostPreviewActor->ClearAttachedChildrenPreview();
			GhostPreviewActor->SetActorHiddenInGame(true);
		}
		bBuildModeActive = false;
		CurrentValidation = FBuildPlacementValidationResult();
	}

	const int32 SavedRevision = PredictedLayoutState.Revision;
	FPlacedObjectRecord Removed;
	if (!PredictedLayoutState.RemovePlacedObject(ObjectId, &Removed))
	{
		if (PendingCommands.Num() == 0 && InComponent) PredictedLayoutState.Revision = EffectiveAuthRevision;
		return;
	}

	PredictedLayoutState.Revision = (PendingCommands.Num() == 0 && InComponent) ? EffectiveAuthRevision : SavedRevision;

	UE_LOG(LogHomelandBuilder, Verbose,
		TEXT("BuildModeSubsystem: replicated remove cleared predicted state object=%s revision=%d."),
		*Item.InstanceId.ToString(EGuidFormats::DigitsWithHyphensInBraces),
		PredictedLayoutState.Revision);
}

bool UHB_BuildModeSubsystem::DispatchAuthorityRequest(UBuildCommandBase* Command, int32 InClientRevision)
{
	if (!Command)
	{
		return false;
	}

	UHB_BuildRequestComponent* RequestComponent = EnsureBuildRequestComponent();
	if (!RequestComponent)
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("DispatchAuthorityRequest: no UHB_BuildRequestComponent available; rolling back predicted command."));
		const int32 PendingIndex = PendingCommands.IndexOfByPredicate(
			[Command](const FPendingCommandEntry& Entry) { return Entry.Command.Get() == Command; });
		if (PendingIndex != INDEX_NONE)
		{
			FPendingCommandEntry Entry = PendingCommands[PendingIndex];
			PendingCommands.RemoveAt(PendingIndex);
			PendingPredictedCommandRefs.Remove(Command);
			RollbackPredictedCommand(Entry);
		}
		return false;
	}

	if (UPlaceObjectBuildCommand* PlaceCommand = Cast<UPlaceObjectBuildCommand>(Command))
	{
		FBuildAuthorityPlacementRequest Request = PlaceCommand->CreateAuthorityRequest(InClientRevision);
		RequestComponent->SubmitPlacement(Request);
		return true;
	}

	if (URemoveObjectBuildCommand* RemoveCommand = Cast<URemoveObjectBuildCommand>(Command))
	{
		FBuildAuthorityRemovalRequest Request;
		Request.CommandId = FHB_BuildCommandId::NewCommandId();
		Request.ParcelId = RemoveCommand->Command.ParcelId;
		Request.ObjectId = RemoveCommand->Command.ObjectId;
		Request.AssetId = RemoveCommand->Command.AssetId;
		Request.PreviousTransform = RemoveCommand->Command.PreviousTransform;
		Request.PreviousVariantBits = RemoveCommand->Command.PreviousVariantBits;
		Request.ClientRevision = InClientRevision;
		RequestComponent->SubmitRemoval(Request);
		return true;
	}

	if (UChangeVariantBuildCommand* VariantCommand = Cast<UChangeVariantBuildCommand>(Command))
	{
		FBuildAuthorityVariantRequest Request;
		Request.CommandId = FHB_BuildCommandId::NewCommandId();
		Request.ParcelId = VariantCommand->Command.ParcelId;
		Request.ObjectId = VariantCommand->Command.ObjectId;
		Request.AssetId = VariantCommand->Command.AssetId;
		Request.ObjectTransform = VariantCommand->Command.ObjectTransform;
		Request.PreviousVariantBits = VariantCommand->Command.PreviousVariantBits;
		Request.NewVariantBits = VariantCommand->Command.NewVariantBits;
		Request.ClientRevision = InClientRevision;
		RequestComponent->SubmitVariantChange(Request);
		return true;
	}

	if (UMoveObjectBuildCommand* MoveCommand = Cast<UMoveObjectBuildCommand>(Command))
	{
		FBuildAuthorityMoveRequest Request = MoveCommand->CreateAuthorityRequest(InClientRevision);
		RequestComponent->SubmitMove(Request);
		return true;
	}

	UE_LOG(LogHomelandBuilder, Warning, TEXT("DispatchAuthorityRequest: unknown command class '%s'."), *Command->GetClass()->GetName());
	return false;
}

void UHB_BuildModeSubsystem::TrackPendingCommand(
	const FPlacedObjectId& ObjectId,
	UBuildCommandBase* Command,
	int32 RevisionBeforeApply,
	EPendingCommandKind Kind,
	UBuildCommandBase* OriginalCommand)
{
	if (!Command || !ObjectId.IsValid()) return;

	FPendingCommandEntry Entry;
	Entry.ObjectId = ObjectId;
	Entry.Command = Command;
	Entry.OriginalCommand = OriginalCommand;
	Entry.RevisionBeforeApply = RevisionBeforeApply;
	Entry.Kind = Kind;
	Entry.SubmissionTime = FPlatformTime::Seconds();
	PendingCommands.Add(Entry);
	PendingPredictedCommandRefs.AddUnique(Command);
}

void UHB_BuildModeSubsystem::HandleAuthorityResult(const FPlacedObjectId& ObjectId, const FBuildResult& Result, int32 ServerRevision)
{
	const int32 Index = PendingCommands.IndexOfByPredicate(
		[ObjectId](const FPendingCommandEntry& Entry)
		{
			return Entry.ObjectId.Value == ObjectId.Value;
		});

	if (Index == INDEX_NONE)
	{
		UE_LOG(LogHomelandBuilder, Verbose, TEXT("HandleAuthorityResult: no pending command for object %s (server=%d)."),
			*ObjectId.Value.ToString(EGuidFormats::DigitsWithHyphensInBraces), ServerRevision);
		return;
	}

	FPendingCommandEntry Entry = PendingCommands[Index];
	PendingCommands.RemoveAt(Index);

	UBuildCommandBase* Command = Entry.Command.Get();
	PendingPredictedCommandRefs.Remove(Command);

	if (!Result.bSuccess)
	{
		bLastAuthorityDispatchRejected = true;

		UE_LOG(LogHomelandBuilder, Log,
			TEXT("Authority rejected command for object %s (Result=%d, Msg=%s, ServerRevision=%d). Rolling back predicted state."),
			*ObjectId.Value.ToString(EGuidFormats::DigitsWithHyphensInBraces),
			static_cast<int32>(Result.ValidationResult),
			*Result.Message.ToString(),
			ServerRevision);

		RollbackPredictedCommand(Entry);

		if (Result.ValidationResult == EBuildValidationResult::InvalidRevision ||
			(ServerRevision > 0 && PredictedLayoutState.Revision != ServerRevision))
		{
			if (IsValid(ParcelActorContext))
			{
				ResyncPredictedLayoutFromAuthority();
				if (ServerRevision > 0)
				{
					PredictedLayoutState.Revision = ServerRevision;
					LastObservedAuthorityRevision = ServerRevision;
				}
			}
			else if (ServerRevision > 0)
			{
				PredictedLayoutState.Revision = ServerRevision;
				LastObservedAuthorityRevision = ServerRevision;
			}
		}
		else if (PendingCommands.Num() == 0 && !bEditPickupActive && IsValid(ParcelActorContext))
		{
			if (const UHB_BuildReplicationComponent* RepComp = ParcelActorContext->GetBuildReplicationComponent())
			{
				const int32 AuthRevision = RepComp->GetLayoutRevision();
				if ((ServerRevision <= 0 || AuthRevision == ServerRevision) && !DoesPredictedLayoutMatchReplication(PredictedLayoutState, RepComp))
				{
					ResyncPredictedLayoutFromAuthority();
				}
			}
		}

		// 确保拾起对象在权威拒绝路径下不会残留隐身 (P1-01)
		if (bEditPickupActive)
		{
			RestorePickedUpObjectsVisibility();
		}

		// 把失败原因映射到 HB_InfoMessageTags 并广播给 HUDWidget。
		// HUDWidget 自行从 InfoMessageConfig DataAsset 取本地化 FText 后展示。
		const FGameplayTag InfoTag = MapValidationResultToInfoMessageTag(Result.ValidationResult);
		if (InfoTag.IsValid())
		{
			RequestInfoMessage(InfoTag);
		}
	}
	else
	{
		PredictedLayoutState.Revision = ServerRevision;
		LastObservedAuthorityRevision = ServerRevision;
		UE_LOG(LogHomelandBuilder, Verbose,
			TEXT("Authority accepted command for object %s (ServerRevision=%d)."),
			*ObjectId.Value.ToString(EGuidFormats::DigitsWithHyphensInBraces),
			ServerRevision);

		if (Entry.Kind == EPendingCommandKind::NewSubmission && Cast<UPlaceObjectBuildCommand>(Command) != nullptr)
		{
			RequestInfoMessage(HB_InfoMessageTags::Build_Success_Placed);
		}

		if (bEditPickupActive && Entry.ObjectId == PickupOriginalRecord.ObjectId)
		{
			RestorePickedUpObjectsVisibility();
		}

		if (PendingCommands.Num() == 0 && !bEditPickupActive && IsValid(ParcelActorContext))
		{
			if (const UHB_BuildReplicationComponent* RepComp = ParcelActorContext->GetBuildReplicationComponent())
			{
				if (RepComp->GetLayoutRevision() == ServerRevision && !DoesPredictedLayoutMatchReplication(PredictedLayoutState, RepComp))
				{
					UE_LOG(LogHomelandBuilder, Warning,
						TEXT("HandleAuthorityResult detected predicted/authority layout parity mismatch at Revision=%d (Predicted=%d, Replicated=%d). Resyncing from authority."),
						ServerRevision,
						PredictedLayoutState.PlacedObjects.Num(),
						RepComp->GetItemCount());
					ResyncPredictedLayoutFromAuthority();
				}
			}
		}
	}
}

namespace
{
	FText GetPlayerFacingKeyDisplayName(const FKey& Key)
	{
		if (Key == EKeys::MouseWheelAxis || Key == EKeys::MouseScrollUp || Key == EKeys::MouseScrollDown)
		{
			return NSLOCTEXT("HB_BuildPanel", "MouseWheelKeyDisplayName", "鼠标滚轮");
		}
		if (Key == EKeys::LeftMouseButton)
		{
			return NSLOCTEXT("HB_BuildPanel", "LeftMouseButtonKeyDisplayName", "鼠标左键");
		}
		if (Key == EKeys::RightMouseButton)
		{
			return NSLOCTEXT("HB_BuildPanel", "RightMouseButtonKeyDisplayName", "鼠标右键");
		}
		if (Key == EKeys::MiddleMouseButton)
		{
			return NSLOCTEXT("HB_BuildPanel", "MiddleMouseButtonKeyDisplayName", "鼠标中键");
		}
		return Key.GetDisplayName();
	}

	bool RemoveKeyIfPresent(TArray<FKey>& Keys, const FKey& Key)
	{
		const int32 Index = Keys.Find(Key);
		if (Index == INDEX_NONE)
		{
			return false;
		}

		Keys.RemoveAt(Index);
		return true;
	}
}

void UHB_BuildModeSubsystem::CacheConfiguredInputAssets()
{
	GetCachedBuildModeMappingContext();
	GetCachedBuildSessionMappingContext();
	GetConfirmBuildInputAction();
	GetCancelBuildInputAction();
	GetRotatePreviewInputAction();
	GetCycleVariantInputAction();
	GetUndoInputAction();
	GetRedoInputAction();
	GetDemolishInputAction();
	GetToggleCutawayInputAction();
	GetMoveCameraInputAction();
	GetRotateCameraCWInputAction();
	GetRotateCameraCCWInputAction();
	GetBeginDragRotateCameraInputAction();
	GetDragRotateAxisInputAction();
	GetZoomCameraInputAction();
	GetExitBuildSessionInputAction();
	GetCachedBuildCameraActorClass();
}

UInputMappingContext* UHB_BuildModeSubsystem::GetCachedBuildModeMappingContext() const
{
	return ResolveCachedSoftObject(BuildModeMappingContext, CachedBuildModeMappingContext, CachedInputAssetPaths[static_cast<int32>(ECachedInputAssetSlot::BuildModeIMC)]);
}

UInputMappingContext* UHB_BuildModeSubsystem::GetCachedBuildSessionMappingContext() const
{
	return ResolveCachedSoftObject(BuildSessionMappingContext, CachedBuildSessionMappingContext, CachedInputAssetPaths[static_cast<int32>(ECachedInputAssetSlot::BuildSessionIMC)]);
}

UInputAction* UHB_BuildModeSubsystem::GetToggleCutawayInputAction() const
{
	return ResolveCachedSoftObject(ToggleCutawayAction, CachedToggleCutawayAction, CachedInputAssetPaths[static_cast<int32>(ECachedInputAssetSlot::ToggleCutaway)]);
}

UInputAction* UHB_BuildModeSubsystem::GetDragRotateAxisInputAction() const
{
	return ResolveCachedSoftObject(DragRotateAxisAction, CachedDragRotateAxisAction, CachedInputAssetPaths[static_cast<int32>(ECachedInputAssetSlot::DragRotateAxis)]);
}

TSubclassOf<AHB_BuildCameraActor> UHB_BuildModeSubsystem::GetCachedBuildCameraActorClass() const
{
	return ResolveCachedSoftClass(BuildCameraActorClass, CachedBuildCameraActorClass, CachedInputAssetPaths[static_cast<int32>(ECachedInputAssetSlot::BuildCameraClass)]);
}

UInputAction* UHB_BuildModeSubsystem::GetConfirmBuildInputAction() const
{
	return ResolveCachedSoftObject(ConfirmBuildAction, CachedConfirmBuildAction, CachedInputAssetPaths[static_cast<int32>(ECachedInputAssetSlot::ConfirmBuild)]);
}

UInputAction* UHB_BuildModeSubsystem::GetCancelBuildInputAction() const
{
	return ResolveCachedSoftObject(CancelBuildAction, CachedCancelBuildAction, CachedInputAssetPaths[static_cast<int32>(ECachedInputAssetSlot::CancelBuild)]);
}

UInputAction* UHB_BuildModeSubsystem::GetUndoInputAction() const
{
	return ResolveCachedSoftObject(UndoAction, CachedUndoAction, CachedInputAssetPaths[static_cast<int32>(ECachedInputAssetSlot::Undo)]);
}

UInputAction* UHB_BuildModeSubsystem::GetRedoInputAction() const
{
	return ResolveCachedSoftObject(RedoAction, CachedRedoAction, CachedInputAssetPaths[static_cast<int32>(ECachedInputAssetSlot::Redo)]);
}

UInputAction* UHB_BuildModeSubsystem::GetRotatePreviewInputAction() const
{
	return ResolveCachedSoftObject(RotatePreviewAction, CachedRotatePreviewAction, CachedInputAssetPaths[static_cast<int32>(ECachedInputAssetSlot::RotatePreview)]);
}

UInputAction* UHB_BuildModeSubsystem::GetExitBuildSessionInputAction() const
{
	return ResolveCachedSoftObject(ExitBuildSessionAction, CachedExitBuildSessionAction, CachedInputAssetPaths[static_cast<int32>(ECachedInputAssetSlot::ExitBuildSession)]);
}

UInputAction* UHB_BuildModeSubsystem::GetDemolishInputAction() const
{
	return ResolveCachedSoftObject(DemolishAction, CachedDemolishAction, CachedInputAssetPaths[static_cast<int32>(ECachedInputAssetSlot::Demolish)]);
}

UInputAction* UHB_BuildModeSubsystem::GetCycleVariantInputAction() const
{
	return ResolveCachedSoftObject(CycleVariantAction, CachedCycleVariantAction, CachedInputAssetPaths[static_cast<int32>(ECachedInputAssetSlot::CycleVariant)]);
}

UInputAction* UHB_BuildModeSubsystem::GetMoveCameraInputAction() const
{
	return ResolveCachedSoftObject(MoveCameraAction, CachedMoveCameraAction, CachedInputAssetPaths[static_cast<int32>(ECachedInputAssetSlot::MoveCamera)]);
}

UInputAction* UHB_BuildModeSubsystem::GetRotateCameraCWInputAction() const
{
	return ResolveCachedSoftObject(RotateCameraCWAction, CachedRotateCameraCWAction, CachedInputAssetPaths[static_cast<int32>(ECachedInputAssetSlot::RotateCameraCW)]);
}

UInputAction* UHB_BuildModeSubsystem::GetRotateCameraCCWInputAction() const
{
	return ResolveCachedSoftObject(RotateCameraCCWAction, CachedRotateCameraCCWAction, CachedInputAssetPaths[static_cast<int32>(ECachedInputAssetSlot::RotateCameraCCW)]);
}

UInputAction* UHB_BuildModeSubsystem::GetBeginDragRotateCameraInputAction() const
{
	return ResolveCachedSoftObject(BeginDragRotateCameraAction, CachedBeginDragRotateCameraAction, CachedInputAssetPaths[static_cast<int32>(ECachedInputAssetSlot::BeginDragRotateCamera)]);
}

UInputAction* UHB_BuildModeSubsystem::GetZoomCameraInputAction() const
{
	return ResolveCachedSoftObject(ZoomCameraAction, CachedZoomCameraAction, CachedInputAssetPaths[static_cast<int32>(ECachedInputAssetSlot::ZoomCamera)]);
}

FText UHB_BuildModeSubsystem::QueryActionFirstKeyDisplayName(APlayerController* PC, const UInputAction* Action)
{
	if (!PC || !Action)
	{
		return FText::GetEmpty();
	}

	const ULocalPlayer* LocalPlayer = PC->GetLocalPlayer();
	if (!LocalPlayer)
	{
		return FText::GetEmpty();
	}

	UEnhancedInputLocalPlayerSubsystem* InputSub = LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
	if (!InputSub)
	{
		return FText::GetEmpty();
	}

	const TArray<FKey> Keys = InputSub->QueryKeysMappedToAction(Action);
	if (Keys.Num() == 0)
	{
		return FText::GetEmpty();
	}

	// 按钮下方仍只展示第一个键，但会经过玩家可读名称清洗。
	return FormatActionKeysDisplayNameForHint({ Keys[0] });
}

FText UHB_BuildModeSubsystem::QueryActionKeysDisplayName(APlayerController* PC, const UInputAction* Action)
{
	if (!PC || !Action)
	{
		return FText::GetEmpty();
	}

	const ULocalPlayer* LocalPlayer = PC->GetLocalPlayer();
	if (!LocalPlayer)
	{
		return FText::GetEmpty();
	}

	UEnhancedInputLocalPlayerSubsystem* InputSub = LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
	if (!InputSub)
	{
		return FText::GetEmpty();
	}

	return FormatActionKeysDisplayNameForHint(InputSub->QueryKeysMappedToAction(Action));
}

FText UHB_BuildModeSubsystem::FormatActionKeysDisplayNameForHint(const TArray<FKey>& Keys)
{
	TArray<FKey> PendingKeys;
	PendingKeys.Reserve(Keys.Num());
	for (const FKey& Key : Keys)
	{
		if (Key.IsValid() && !PendingKeys.Contains(Key))
		{
			PendingKeys.Add(Key);
		}
	}

	TArray<FText> DisplayNames;
	DisplayNames.Reserve(PendingKeys.Num());

	const bool bHasWASD =
		PendingKeys.Contains(EKeys::W) &&
		PendingKeys.Contains(EKeys::A) &&
		PendingKeys.Contains(EKeys::S) &&
		PendingKeys.Contains(EKeys::D);
	if (bHasWASD)
	{
		DisplayNames.Add(NSLOCTEXT("HB_BuildPanel", "WASDKeyDisplayName", "WASD"));
		RemoveKeyIfPresent(PendingKeys, EKeys::W);
		RemoveKeyIfPresent(PendingKeys, EKeys::A);
		RemoveKeyIfPresent(PendingKeys, EKeys::S);
		RemoveKeyIfPresent(PendingKeys, EKeys::D);
	}

	const bool bHasMouseWheel =
		PendingKeys.Contains(EKeys::MouseWheelAxis) ||
		PendingKeys.Contains(EKeys::MouseScrollUp) ||
		PendingKeys.Contains(EKeys::MouseScrollDown);
	if (bHasMouseWheel)
	{
		DisplayNames.Add(NSLOCTEXT("HB_BuildPanel", "MouseWheelKeyDisplayName", "鼠标滚轮"));
		RemoveKeyIfPresent(PendingKeys, EKeys::MouseWheelAxis);
		RemoveKeyIfPresent(PendingKeys, EKeys::MouseScrollUp);
		RemoveKeyIfPresent(PendingKeys, EKeys::MouseScrollDown);
	}

	for (const FKey& Key : PendingKeys)
	{
		DisplayNames.Add(GetPlayerFacingKeyDisplayName(Key));
	}

	if (DisplayNames.Num() == 0)
	{
		return FText::GetEmpty();
	}

	return FText::Join(NSLOCTEXT("HB_BuildPanel", "KeyHintDelimiter", " / "), DisplayNames);
}

FGameplayTag UHB_BuildModeSubsystem::MapValidationResultToInfoMessageTag(EBuildValidationResult Result)
{
	switch (Result)
	{
	case EBuildValidationResult::Valid:
		return FGameplayTag::EmptyTag;
	case EBuildValidationResult::OutOfBounds:
	case EBuildValidationResult::HeightOutOfBounds:
		return HB_InfoMessageTags::Build_Failure_OutOfBounds;
	case EBuildValidationResult::CollisionBlocked:
		return HB_InfoMessageTags::Build_Failure_CollisionBlocked;
	case EBuildValidationResult::SocketMismatch:
		return HB_InfoMessageTags::Build_Failure_SocketMismatch;
	case EBuildValidationResult::BudgetExceeded:
		return HB_InfoMessageTags::Build_Failure_BudgetExceeded;
	case EBuildValidationResult::OwnershipDenied:
		return HB_InfoMessageTags::Build_Failure_OwnershipDenied;
	case EBuildValidationResult::RuleRejected:
		return HB_InfoMessageTags::Build_Failure_RuleRejected;
	case EBuildValidationResult::AssetMissing:
		return HB_InfoMessageTags::Build_Failure_AssetMissing;
	case EBuildValidationResult::InvalidRevision:
		return HB_InfoMessageTags::Build_Failure_InvalidRevision;
	case EBuildValidationResult::UnknownParcel:
		return HB_InfoMessageTags::Build_Failure_UnknownParcel;
	case EBuildValidationResult::NotFound:
		return HB_InfoMessageTags::Build_Failure_NotFound;
	case EBuildValidationResult::Invalid:
	default:
		return HB_InfoMessageTags::Build_Failure_Generic;
	}
}

void UHB_BuildModeSubsystem::RequestInfoMessage(FGameplayTag MessageTag)
{
	if (!MessageTag.IsValid()) return;
	OnInfoMessageRequested.Broadcast(MessageTag);
}

void UHB_BuildModeSubsystem::BroadcastBuildFeedbackText(const FText& Message)
{
	if (Message.IsEmpty()) return;
	OnBuildFeedbackMessage.Broadcast(Message);
}

void UHB_BuildModeSubsystem::RollbackPredictedCommand(const FPendingCommandEntry& Entry)
{
	UBuildCommandBase* Command = Entry.Command.Get();
	if (!Command) return;

	auto RollbackSnapAndPresentation = [this](UBuildCommandBase* InCmd)
	{
		if (UMoveObjectBuildCommand* MoveCmd = Cast<UMoveObjectBuildCommand>(InCmd))
		{
			const FTransform PrevParentT(MoveCmd->Command.PreviousTransform.Rotation, MoveCmd->Command.PreviousTransform.Location, MoveCmd->Command.PreviousTransform.Scale3D);
			if (UHB_LayoutPresentationSubsystem* PresSub = UHB_LayoutPresentationSubsystem::Get(this))
			{
				PresSub->SetObjectTransformAndVisibility(MoveCmd->Command.ObjectId, PrevParentT, true);
				for (const FPlacedObjectRecord& PrevChild : MoveCmd->CascadePreviousChildren)
				{
					const FTransform PrevChildT(PrevChild.Transform.Rotation, PrevChild.Transform.Location, PrevChild.Transform.Scale3D);
					PresSub->SetObjectTransformAndVisibility(PrevChild.ObjectId, PrevChildT, true);
				}
			}
		}

		// 权威端/单机模式共享同一个 World SnapRegistry，由 BuildAuthorityService 独占维护；
		// 预测与回滚不得提前或重复改写，避免并发释放吸附后权威级联拆除/撤销漏掉子物体。
		if (IsAuthorityContext()) return;

		UWorld* World = GetWorld();
		UHB_SnapRegistry* SnapReg = World ? World->GetSubsystem<UHB_SnapRegistry>() : nullptr;
		if (!SnapReg) return;

		if (UPlaceObjectBuildCommand* PlaceCmd = Cast<UPlaceObjectBuildCommand>(InCmd))
		{
			SnapReg->ReleaseAttachment(PlaceCmd->Command.ObjectId);
			for (const FPlacedObjectRecord& Child : PlaceCmd->CascadePlacedChildren)
			{
				SnapReg->ReleaseAttachment(Child.ObjectId);
			}
		}
		else if (URemoveObjectBuildCommand* RemoveCmd = Cast<URemoveObjectBuildCommand>(InCmd))
		{
			const FTransform PrevParentT(RemoveCmd->Command.PreviousTransform.Rotation, RemoveCmd->Command.PreviousTransform.Location, RemoveCmd->Command.PreviousTransform.Scale3D);
			UpdateSnapAttachmentForMovedObject(SnapReg, RemoveCmd->Command.ObjectId, RemoveCmd->Command.AssetId, PrevParentT);
			for (const FPlacedObjectRecord& Child : RemoveCmd->CascadeRemovedChildren)
			{
				const FTransform ChildT(Child.Transform.Rotation, Child.Transform.Location, Child.Transform.Scale3D);
				UpdateSnapAttachmentForMovedObject(SnapReg, Child.ObjectId, Child.AssetId, ChildT);
			}
		}
		else if (UMoveObjectBuildCommand* MoveCmd = Cast<UMoveObjectBuildCommand>(InCmd))
		{
			const FTransform PrevParentT(MoveCmd->Command.PreviousTransform.Rotation, MoveCmd->Command.PreviousTransform.Location, MoveCmd->Command.PreviousTransform.Scale3D);
			UpdateSnapAttachmentForMovedObject(SnapReg, MoveCmd->Command.ObjectId, MoveCmd->Command.AssetId, PrevParentT);
			SnapReg->RefreshProviderTransform(MoveCmd->Command.ObjectId.Value, PrevParentT);
			for (const FPlacedObjectRecord& PrevChild : MoveCmd->CascadePreviousChildren)
			{
				const FTransform PrevChildT(PrevChild.Transform.Rotation, PrevChild.Transform.Location, PrevChild.Transform.Scale3D);
				SnapReg->RefreshProviderTransform(PrevChild.ObjectId.Value, PrevChildT);
			}
		}
	};

	switch (Entry.Kind)
	{
	case EPendingCommandKind::NewSubmission:
	{
		const int32 HistoryIndex = CommandHistory.IndexOfByKey(Command);
		if (HistoryIndex == INDEX_NONE) return;

		if (!Command->UndoFromLayout(PredictedLayoutState))
		{
			UE_LOG(LogHomelandBuilder, Warning, TEXT("RollbackPredictedCommand: UndoFromLayout failed for '%s'."), *Command->GetClass()->GetName());
			return;
		}

		RollbackSnapAndPresentation(Command);
		PredictedLayoutState.Revision = Entry.RevisionBeforeApply;

		CommandHistory.RemoveAt(HistoryIndex);
		RedoHistory.Reset();
		break;
	}

	case EPendingCommandKind::UndoSubmission:
	{
		if (!Command->UndoFromLayout(PredictedLayoutState))
		{
			UE_LOG(LogHomelandBuilder, Warning, TEXT("RollbackPredictedCommand(Undo): UndoFromLayout failed for inverse '%s'."), *Command->GetClass()->GetName());
			return;
		}

		RollbackSnapAndPresentation(Command);
		PredictedLayoutState.Revision = Entry.RevisionBeforeApply;

		UBuildCommandBase* Original = Entry.OriginalCommand.Get();
		if (Original)
		{
			const int32 RedoIndex = RedoHistory.IndexOfByKey(Original);
			if (RedoIndex != INDEX_NONE) RedoHistory.RemoveAt(RedoIndex);
			CommandHistory.Add(Original);
		}
		break;
	}

	case EPendingCommandKind::RedoSubmission:
	{
		if (!Command->UndoFromLayout(PredictedLayoutState))
		{
			UE_LOG(LogHomelandBuilder, Warning, TEXT("RollbackPredictedCommand(Redo): UndoFromLayout failed for '%s'."), *Command->GetClass()->GetName());
			return;
		}

		RollbackSnapAndPresentation(Command);
		PredictedLayoutState.Revision = Entry.RevisionBeforeApply;

		const int32 HistoryIndex = CommandHistory.IndexOfByKey(Command);
		if (HistoryIndex != INDEX_NONE) CommandHistory.RemoveAt(HistoryIndex);
		RedoHistory.Add(Command);
		break;
	}
	}
}

bool UHB_BuildModeSubsystem::CanAffordActiveAssetPlacement(APlayerController* PC) const
{
	if (!ActiveAssetDefinition) return false;

	const FPrimaryAssetId ActiveAssetId = ActiveAssetDefinition->GetPrimaryAssetId();
	if (bEditPickupActive && PickupOriginalRecord.AssetId == ActiveAssetId) return true;

	const UHB_BuildAssetRegistry* AssetRegistry = UHB_BuildAssetRegistry::Get(PC ? static_cast<const UObject*>(PC) : static_cast<const UObject*>(this));
	const FGameplayTag ItemTag = AssetRegistry ? AssetRegistry->FindItemTagByAssetId(ActiveAssetId) : FGameplayTag();
	return FHB_BridgeRegistry::GetInventoryAdapter(this)->CanAffordBuildingPlacement(PC, ActiveAssetId, ItemTag);
}

void UHB_BuildModeSubsystem::ApplyBuildModeMappingContext(bool bEnable)
{
	ULocalPlayer* LocalPlayer = GetLocalPlayer();
	if (!LocalPlayer) return;

	UEnhancedInputLocalPlayerSubsystem* InputSubsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(LocalPlayer);
	if (!InputSubsystem) return;

	UInputMappingContext* MappingContext = GetCachedBuildModeMappingContext();
	if (!MappingContext)
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("BuildModeMappingContext is not configured, creating transient fallback."));
		MappingContext = NewObject<UInputMappingContext>(this, TEXT("IMC_TransientBuildModeFallback"));
		BuildModeMappingContext = MappingContext;
		CachedBuildModeMappingContext = MappingContext;
		CachedInputAssetPaths[static_cast<int32>(ECachedInputAssetSlot::BuildModeIMC)] = BuildModeMappingContext.ToSoftObjectPath();
	}

	EnsureBuildModeMappingContextDefaults(MappingContext);

	FModifyContextOptions Options;
	Options.bForceImmediately = true;

	if (bEnable)
	{
		// 每次都强制同步，防止 PlayerController::ApplyInputMappingContexts 用 bForceImmediately
		// 重建 IMC 栈后，BuildIMC 的实际状态与 bMappingContextApplied 标志脱节。
		InputSubsystem->AddMappingContext(MappingContext, BuildModeMappingPriority, Options);
		RebuildRuntimeFallbackMappingContext(MappingContext);
		if (RuntimeFallbackMappingContext && RuntimeFallbackMappingContext->GetMappings().Num() > 0)
		{
			InputSubsystem->AddMappingContext(RuntimeFallbackMappingContext, BuildModeMappingPriority, Options);
		}
		bMappingContextApplied = true;
		UE_LOG(LogHomelandBuilder, Log, TEXT("BuildModeMappingContext applied (Priority=%d)."), BuildModeMappingPriority);
	}
	else
	{
		InputSubsystem->RemoveMappingContext(MappingContext, Options);
		if (RuntimeFallbackMappingContext) InputSubsystem->RemoveMappingContext(RuntimeFallbackMappingContext, Options);
		bMappingContextApplied = false;
		UE_LOG(LogHomelandBuilder, Log, TEXT("BuildModeMappingContext removed."));
	}
}

void UHB_BuildModeSubsystem::RebuildRuntimeFallbackMappingContext(const UInputMappingContext* PrimaryContext)
{
	if (!RuntimeFallbackMappingContext)
	{
		RuntimeFallbackMappingContext = NewObject<UInputMappingContext>(this, TEXT("IMC_TransientBuildModePerActionFallback"));
	}
	if (!RuntimeFallbackMappingContext) return;
	RuntimeFallbackMappingContext->UnmapAll();

	auto HasActionMapped = [](const UInputMappingContext* Ctx, const UInputAction* Action) -> bool
	{
		if (!Ctx || !Action) return false;
		for (const FEnhancedActionKeyMapping& Mapping : Ctx->GetMappings())
		{
			if (Mapping.Action == Action) return true;
		}
		return false;
	};

	auto EnsureMapped = [&](UInputAction* Action, const FKey& DefaultKey)
	{
		if (!Action) return;
		if (!HasActionMapped(PrimaryContext, Action))
		{
			RuntimeFallbackMappingContext->MapKey(Action, DefaultKey);
		}
	};

	EnsureMapped(GetConfirmBuildInputAction(), EKeys::LeftMouseButton);
	EnsureMapped(GetCancelBuildInputAction(), EKeys::RightMouseButton);
	EnsureMapped(GetRotatePreviewInputAction(), EKeys::R);
	EnsureMapped(GetCycleVariantInputAction(), EKeys::V);
	EnsureMapped(GetUndoInputAction(), EKeys::Z);
	EnsureMapped(GetRedoInputAction(), EKeys::Y);
	EnsureMapped(GetDemolishInputAction(), EKeys::X);
	EnsureMapped(EnsureToggleCutawayAction(), EKeys::H);
}

UInputAction* UHB_BuildModeSubsystem::EnsureToggleCutawayAction()
{
	if (UInputAction* Configured = GetToggleCutawayInputAction()) return Configured;
	if (!RuntimeToggleCutawayAction)
	{
		RuntimeToggleCutawayAction = NewObject<UInputAction>(this, TEXT("IA_HB_RuntimeToggleCutaway"));
		RuntimeToggleCutawayAction->ValueType = EInputActionValueType::Boolean;
	}
	return RuntimeToggleCutawayAction;
}

void UHB_BuildModeSubsystem::EnsureBuildModeMappingContextDefaults(UInputMappingContext* MappingContext)
{
	if (!MappingContext) return;
	if (MappingContext->GetMappings().Num() > 0) return;

	if (UInputAction* ConfirmAction = GetConfirmBuildInputAction())
	{
		MappingContext->MapKey(ConfirmAction, EKeys::LeftMouseButton);
	}
	if (UInputAction* CancelAction = GetCancelBuildInputAction())
	{
		MappingContext->MapKey(CancelAction, EKeys::RightMouseButton);
	}
	if (UInputAction* RotateAction = GetRotatePreviewInputAction())
	{
		MappingContext->MapKey(RotateAction, EKeys::R);
	}
	if (UInputAction* CycleAction = GetCycleVariantInputAction())
	{
		MappingContext->MapKey(CycleAction, EKeys::V);
	}
	if (UInputAction* UndoActionAsset = GetUndoInputAction())
	{
		MappingContext->MapKey(UndoActionAsset, EKeys::Z);
	}
	if (UInputAction* RedoActionAsset = GetRedoInputAction())
	{
		MappingContext->MapKey(RedoActionAsset, EKeys::Y);
	}
	if (UInputAction* DemolishActionAsset = GetDemolishInputAction())
	{
		MappingContext->MapKey(DemolishActionAsset, EKeys::X);
	}
	if (UInputAction* CutawayActionAsset = GetToggleCutawayInputAction())
	{
		MappingContext->MapKey(CutawayActionAsset, EKeys::H);
	}
}

AHB_GhostPreviewActor* UHB_BuildModeSubsystem::EnsurePreviewActor()
{
	if (GhostPreviewActor)
	{
		return GhostPreviewActor;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return nullptr;
	}

	FActorSpawnParameters SpawnParameters;
	SpawnParameters.Owner = GetOwningPlayerController();
	SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	TSubclassOf<AHB_GhostPreviewActor> PreviewClass = GhostPreviewActorClass;
	if (!PreviewClass)
	{
		PreviewClass = AHB_GhostPreviewActor::StaticClass();
	}

	GhostPreviewActor = World->SpawnActor<AHB_GhostPreviewActor>(PreviewClass, FTransform::Identity, SpawnParameters);
	if (GhostPreviewActor)
	{
		GhostPreviewActor->SetPreviewAsset(ActiveAssetDefinition);
		GhostPreviewActor->SetPreviewVariantBits(CurrentPlacementRequest.VariantBits);
	}

	return GhostPreviewActor;
}

bool UHB_BuildModeSubsystem::UpdatePreviewFromCursor()
{
	if (bDemolishModeActive)
	{
		if (GhostPreviewActor)
		{
			GhostPreviewActor->SetActorHiddenInGame(true);
		}
		return false;
	}

	if (!bBuildModeActive || !ActiveAssetDefinition)
	{
		if (GhostPreviewActor)
		{
			GhostPreviewActor->SetActorHiddenInGame(true);
		}

		return false;
	}

	APlayerController* PlayerController = GetOwningPlayerController();
	UWorld* World = GetWorld();
	if (!PlayerController || !World)
	{
		return false;
	}

	AHB_GhostPreviewActor* PreviewActor = EnsurePreviewActor();
	if (!PreviewActor)
	{
		return false;
	}

	FVector MouseWorldOrigin = FVector::ZeroVector;
	FVector MouseWorldDirection = FVector::ForwardVector;
	if (!PlayerController->DeprojectMousePositionToWorld(MouseWorldOrigin, MouseWorldDirection))
	{
		PreviewActor->SetActorHiddenInGame(true);
		return false;
	}

	const FHB_FeatureConfig& ActiveConfig = UHB_DeveloperSettings::GetActiveConfig(this);
	const float EffectiveTraceDistance = PreviewTraceDistance * FMath::Max(0.1f, ActiveConfig.SessionAndPresentation.GlobalPreviewTraceDistanceScale);
	const FVector TraceStart = MouseWorldOrigin;
	const FVector TraceEnd = TraceStart + (MouseWorldDirection * EffectiveTraceDistance);
	FCollisionQueryParams TraceParams(TEXT("HomelandBuilderBuildModeTrace"), false);
	TraceParams.AddIgnoredActor(PreviewActor);
	if (PlayerController->GetPawn()) TraceParams.AddIgnoredActor(PlayerController->GetPawn());
	if (bEditPickupActive)
	{
		if (UHB_LayoutPresentationSubsystem* PresSub = World->GetSubsystem<UHB_LayoutPresentationSubsystem>())
		{
			if (PickupOriginalRecord.ObjectId.IsValid())
			{
				if (AActor* OrigActor = PresSub->FindHandle(PickupOriginalRecord.ObjectId).SpawnedActor.Get()) TraceParams.AddIgnoredActor(OrigActor);
			}
			for (const FHB_PickupChildRecord& Child : PickupAttachedChildren)
			{
				if (Child.Record.ObjectId.IsValid())
				{
					if (AActor* ChildActor = PresSub->FindHandle(Child.Record.ObjectId).SpawnedActor.Get()) TraceParams.AddIgnoredActor(ChildActor);
				}
			}
		}
	}

	FHitResult HitResult;
	bool bHit = false;
	const int32 MaxTracePasses = bActiveAssetIsFloor ? 8 : 1;
	for (int32 Pass = 0; Pass < MaxTracePasses; ++Pass)
	{
		bHit = World->LineTraceSingleByChannel(HitResult, TraceStart, TraceEnd, ECC_Visibility, TraceParams);
		if (!bHit || !bActiveAssetIsFloor) break;

		AActor* HitActor = HitResult.GetActor();
		if (HitActor && (HitActor->IsA<AHB_PlacedFloor>() || HitActor->IsA<AHB_PlacedWall>() || HitActor->IsA<APawn>()))
		{
			TraceParams.AddIgnoredActor(HitActor);
			bHit = false;
			continue;
		}
		break;
	}
	if (!bHit)
	{
		PreviewActor->SetActorHiddenInGame(true);
		return false;
	}

	FVector TargetLocation = HitResult.ImpactPoint;
	FRotator PreviewRotation(0.f, static_cast<float>(PreviewYawDegrees), 0.f);

	// 判断当前资产是否为依附型构件（带有 RequireSnap 规则）
	bool bHasRequireSnapRule = false;
	if (ActiveAssetDefinition)
	{
		for (UBuildPlacementRuleBase* Rule : ActiveAssetDefinition->PlacementRules)
		{
			if (Rule && Rule->IsA<UHB_Rule_RequireSnap>())
			{
				bHasRequireSnapRule = true;
				break;
			}
		}
	}

	// 仅对非附着型自由摆放构件（如地面地板）执行水平网格对齐与向下地面高度校准（转入地皮局部空间计算，避免地皮旋转或偏移时错位）
	const bool bEffectiveGridSnapping = ActiveConfig.SessionAndPresentation.bEnableGridSnapping && (bEnableGridSnapping || ActiveConfig.SessionAndPresentation.bForceGridSnapping);
	if (!bHasRequireSnapRule && bEffectiveGridSnapping && GridSnapSize > 0.f)
	{
		const FTransform ParcelT = ParcelActorContext
			? ParcelActorContext->GetActorTransform()
			: (CurrentPlacementContext.ParcelWorldTransform.IsValid() ? CurrentPlacementContext.ParcelWorldTransform : FTransform::Identity);

		FVector LocalPoint = ParcelT.InverseTransformPosition(TargetLocation);
		LocalPoint.X = FMath::GridSnap(LocalPoint.X, GridSnapSize);
		LocalPoint.Y = FMath::GridSnap(LocalPoint.Y, GridSnapSize);
		TargetLocation = ParcelT.TransformPosition(LocalPoint);
		PreviewRotation = FRotator(0.f, ParcelT.Rotator().Yaw + static_cast<float>(PreviewYawDegrees), 0.f);

		// 向下射线校准网格吸附点的真实地面高度 Z，保证贴地构件对齐地面
		FHitResult GridGroundHit;
		FCollisionQueryParams GridTraceParams(TEXT("HomelandBuilderGridGroundTrace"), false);
		GridTraceParams.AddIgnoredActor(PreviewActor);
		if (PlayerController->GetPawn()) GridTraceParams.AddIgnoredActor(PlayerController->GetPawn());
		if (bEditPickupActive)
		{
			if (UHB_LayoutPresentationSubsystem* PresSub = World->GetSubsystem<UHB_LayoutPresentationSubsystem>())
			{
				if (PickupOriginalRecord.ObjectId.IsValid())
				{
					if (AActor* OrigActor = PresSub->FindHandle(PickupOriginalRecord.ObjectId).SpawnedActor.Get()) GridTraceParams.AddIgnoredActor(OrigActor);
				}
				for (const FHB_PickupChildRecord& Child : PickupAttachedChildren)
				{
					if (Child.Record.ObjectId.IsValid())
					{
						if (AActor* ChildActor = PresSub->FindHandle(Child.Record.ObjectId).SpawnedActor.Get()) GridTraceParams.AddIgnoredActor(ChildActor);
					}
				}
			}
		}
		const FVector DownStart = TargetLocation + FVector(0.f, 0.f, 100.f);
		const FVector DownEnd = TargetLocation - FVector(0.f, 0.f, 200.f);
		const int32 MaxGridTracePasses = bActiveAssetIsFloor ? 8 : 1;
		for (int32 Pass = 0; Pass < MaxGridTracePasses; ++Pass)
		{
			if (!World->LineTraceSingleByChannel(GridGroundHit, DownStart, DownEnd, ECC_Visibility, GridTraceParams)) break;
			AActor* GridHitActor = GridGroundHit.GetActor();
			if (bActiveAssetIsFloor && GridHitActor && (GridHitActor->IsA<AHB_PlacedFloor>() || GridHitActor->IsA<AHB_PlacedWall>() || GridHitActor->IsA<APawn>()))
			{
				GridTraceParams.AddIgnoredActor(GridHitActor);
				continue;
			}
			TargetLocation.Z = GridGroundHit.ImpactPoint.Z;
			break;
		}
	}

	// Ghost preview 吸附：同时评估光标落点与相机射线线段距离（消除高处天花板/边缘插槽视差），并对地板边缘支持磁吸拼接
	FHB_SnapSocketHandle FoundSocketHandle;
	if (ActiveAssetDefinition && ActiveConfig.BuildPlacement.bEnableSnapSockets)
	{
		if (UHB_SnapRegistry* SnapRegistry = World->GetSubsystem<UHB_SnapRegistry>())
		{
			const float SnapDistScale = FMath::Max(0.1f, ActiveConfig.BuildPlacement.GlobalSnapSearchDistanceScale);
			const double HitDistance = FVector::Distance(TraceStart, HitResult.ImpactPoint);
			const FPlacedObjectId AllowedAttacher = bEditPickupActive && PickupOriginalRecord.ObjectId.IsValid()
				? PickupOriginalRecord.ObjectId
				: FPlacedObjectId();

			auto ApplySnappedSocket = [&](const FHB_SnapSocketHandle& InSocketHandle, const FTransform& InSocketWorld)
			{
				TargetLocation = InSocketWorld.GetLocation();
				FoundSocketHandle = InSocketHandle;
				FHB_SnapSocket SocketDef;
				if (SnapRegistry->GetSocketDefinition(InSocketHandle, SocketDef) && !SocketDef.bConstrainYaw)
				{
					PreviewRotation = FRotator(InSocketWorld.Rotator().Pitch, static_cast<float>(PreviewYawDegrees), InSocketWorld.Rotator().Roll);
				}
				else
				{
					PreviewRotation = InSocketWorld.Rotator();
				}
			};

			if (bHasRequireSnapRule)
			{
				for (UBuildPlacementRuleBase* Rule : ActiveAssetDefinition->PlacementRules)
				{
					if (UHB_Rule_RequireSnap* RequireSnap = Cast<UHB_Rule_RequireSnap>(Rule))
					{
						const bool bIsCeilingSnap = bActiveAssetIsCeiling || RequireSnap->RequiredSocketCategoryTag.MatchesTagExact(HB_Tags::Socket::Ceiling);
						const float BaseRadius = bIsCeilingSnap ? FMath::Max(RequireSnap->SearchDistance, 350.f) : RequireSnap->SearchDistance;
						const float EffectiveRadius = BaseRadius * SnapDistScale;
						const FVector RaySegmentEnd = TraceStart + MouseWorldDirection * (HitDistance + EffectiveRadius + 250.f);

						FHB_SnapSocketHandle SocketHandle;
						FTransform SocketWorld;
						if (FindBestFreeSocketForCursorAndRay(
							SnapRegistry,
							TargetLocation,
							TraceStart,
							RaySegmentEnd,
							RequireSnap->AttachDirection,
							RequireSnap->RequiredSocketCategoryTag,
							EffectiveRadius,
							AllowedAttacher,
							SocketHandle,
							SocketWorld))
						{
							ApplySnappedSocket(SocketHandle, SocketWorld);
							break;
						}
					}
				}
			}
			else if (bActiveAssetIsFloor)
			{
				const float FloorSnapRadius = 220.f * SnapDistScale;
				const FVector RaySegmentEnd = TraceStart + MouseWorldDirection * (HitDistance + FloorSnapRadius + 200.f);
				FHB_SnapSocketHandle FloorSocketHandle;
				FTransform FloorSocketWorld;
				if (FindBestFreeSocketForCursorAndRay(
					SnapRegistry,
					TargetLocation,
					TraceStart,
					RaySegmentEnd,
					EHB_AttachDirection::Down,
					HB_Tags::Socket::Floor,
					FloorSnapRadius,
					AllowedAttacher,
					FloorSocketHandle,
					FloorSocketWorld))
				{
					ApplySnappedSocket(FloorSocketHandle, FloorSocketWorld);
				}
			}
		}
	}
	const FTransform PreviewTransform(PreviewRotation, TargetLocation, FVector::OneVector);

	CurrentPlacementRequest.RequestedTransform.Location = TargetLocation;
	CurrentPlacementRequest.RequestedTransform.Rotation = PreviewRotation;
	CurrentPlacementRequest.RequestedTransform.Scale3D = FVector::OneVector;
	CurrentPlacementRequest.AssetId = ActiveAssetDefinition->GetPrimaryAssetId();
	CurrentPlacementRequest.ParcelId = GetParcelDefinition().ParcelId;
	CurrentPlacementRequest.ObjectId = bEditPickupActive && PickupOriginalRecord.ObjectId.IsValid()
		? PickupOriginalRecord.ObjectId
		: FPlacedObjectId();

	FBuildPlacementQuery Query;
	if (ParcelActorContext)
	{
		ParcelDefinition = ParcelActorContext->GetParcelDefinition();
		ParcelRuntimeState = ParcelActorContext->GetRuntimeState();
		CurrentPlacementContext = ParcelActorContext->MakePlacementContext();
	}
	Query.PlacementContext = CurrentPlacementContext;
	Query.PlacementContext.World = World;
	Query.PlacementRequest = CurrentPlacementRequest;
	Query.AssetDefinition = ActiveAssetDefinition;
	Query.World = World;
	Query.IgnoredActor = PreviewActor;
	Query.CachedSnapHandle = FoundSocketHandle;
	if (PlayerController->GetPawn()) Query.IgnoredActors.Add(PlayerController->GetPawn());
	if (bEditPickupActive)
	{
		if (UHB_LayoutPresentationSubsystem* PresSub = World->GetSubsystem<UHB_LayoutPresentationSubsystem>())
		{
			if (PickupOriginalRecord.ObjectId.IsValid())
			{
				if (AActor* OrigActor = PresSub->FindHandle(PickupOriginalRecord.ObjectId).SpawnedActor.Get()) Query.IgnoredActors.Add(OrigActor);
			}
			for (const FHB_PickupChildRecord& Child : PickupAttachedChildren)
			{
				if (Child.Record.ObjectId.IsValid())
				{
					if (AActor* ChildActor = PresSub->FindHandle(Child.Record.ObjectId).SpawnedActor.Get()) Query.IgnoredActors.Add(ChildActor);
				}
			}
		}
	}
	Query.PreviewTransform = PreviewTransform;

	CurrentValidation = UHB_PlacementValidationLibrary::ValidatePlacement(Query);
	if (CurrentValidation.bCanPlace && !bEditPickupActive)
	{
		const UHB_BuildModeSettings* Settings = GetDefault<UHB_BuildModeSettings>();
		const int32 RawBudgetCost = (Settings && ActiveConfig.BuildPlacement.bEnablePlacementBudget) ? Settings->PlacementBudgetCost : 0;
		const int32 BudgetCost = FMath::Max(0, FMath::RoundToInt(static_cast<float>(RawBudgetCost) * FMath::Max(0.0f, ActiveConfig.BuildPlacement.GlobalPlacementBudgetCostScale)));
		const int32 EffectiveBudgetLimit = CurrentPlacementContext.ParcelDefinition.BudgetLimit > 0
			? CurrentPlacementContext.ParcelDefinition.BudgetLimit
			: CurrentPlacementContext.RuntimeState.BudgetTotal;
		if (BudgetCost > 0 && EffectiveBudgetLimit > 0 && CurrentPlacementContext.RuntimeState.BudgetRemaining < BudgetCost)
		{
			CurrentValidation.bCanPlace = false;
			CurrentValidation.FinalResult = EBuildValidationResult::BudgetExceeded;
			CurrentValidation.FinalMessage = NSLOCTEXT("HomelandBuilder", "PreviewBudgetExceeded", "地皮建造容量不足。");
		}
	}
	if (CurrentValidation.bResolvedSnapTransformValid)
	{
		CurrentPlacementRequest.RequestedTransform.Location = CurrentValidation.ResolvedSnapTransform.GetLocation();
		CurrentPlacementRequest.RequestedTransform.Rotation = CurrentValidation.ResolvedSnapTransform.Rotator();
		CurrentPlacementRequest.RequestedTransform.Scale3D = CurrentValidation.ResolvedSnapTransform.GetScale3D();
		PreviewActor->SetPreviewTransform(CurrentValidation.ResolvedSnapTransform);
	}
	else
	{
		PreviewActor->SetPreviewTransform(PreviewTransform);
	}

	PreviewActor->SetActorHiddenInGame(false);
	PreviewActor->SetPreviewAsset(ActiveAssetDefinition);
	PreviewActor->SetPreviewVariantBits(CurrentPlacementRequest.VariantBits);
	PreviewActor->ApplyValidationState(CurrentValidation);

	if (bEditPickupActive && PickupAttachedChildren.Num() > 0)
	{
		if (PreviewActor->GetAttachedChildCount() != PickupAttachedChildren.Num())
		{
			TArray<FHB_GhostChildPreviewEntry> ChildEntries;
			ChildEntries.Reserve(PickupAttachedChildren.Num());
			for (const FHB_PickupChildRecord& Child : PickupAttachedChildren)
			{
				FHB_GhostChildPreviewEntry Entry;
				Entry.AssetDefinition = ResolveAssetDefinitionFromId(Child.Record.AssetId);
				Entry.RelativeTransform = Child.RelativeTransform;
				Entry.VariantBits = Child.Record.VariantBits;
				ChildEntries.Add(Entry);
			}
			PreviewActor->SetAttachedChildrenPreview(ChildEntries);
		}
	}
	else if (PreviewActor->GetAttachedChildCount() > 0)
	{
		PreviewActor->ClearAttachedChildrenPreview();
	}

	return true;
}

void UHB_BuildModeSubsystem::HandleConfirmBuild()
{
	if (bDemolishModeActive)
	{
		DemolishUnderCursor();
		return;
	}

	// 会话激活但没有 Active Asset 时：尝试拾起鼠标悬停的物体进入 Pickup 状态。
	if (bBuildSessionActive && !ActiveAssetDefinition && !bEditPickupActive)
	{
		TryPickupHoveredObject();
		return;
	}

	if (!CurrentValidation.IsAllowed())
	{
		const FGameplayTag InfoTag = MapValidationResultToInfoMessageTag(CurrentValidation.FinalResult);
		if (InfoTag.IsValid())
		{
			RequestInfoMessage(InfoTag);
		}
		return;
	}

	APlayerController* PC = GetOwningPlayerController();
	if (!bEditPickupActive && ActiveAssetDefinition && !CanAffordActiveAssetPlacement(PC))
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("HandleConfirmBuild: Not enough items in backpack for %s."), *ActiveAssetDefinition->GetPrimaryAssetId().ToString());
		RequestInfoMessage(HB_InfoMessageTags::Build_Failure_InsufficientResources);

		// If inventory is zero, we should stop building this asset.
		SetActiveAssetDefinition(nullptr);
		if (GhostPreviewActor)
		{
			GhostPreviewActor->SetActorHiddenInGame(true);
		}
		bBuildModeActive = false;
		return;
	}

	if (bEditPickupActive)
	{
		if (PendingCommands.Num() > 0) return;

		UMoveObjectBuildCommand* MoveCmd = NewObject<UMoveObjectBuildCommand>(this);
		if (!MoveCmd) return;

		MoveCmd->Command.ParcelId = CurrentPlacementRequest.ParcelId.IsValid()
			? CurrentPlacementRequest.ParcelId
			: (PredictedLayoutState.ParcelId.IsValid() ? PredictedLayoutState.ParcelId : GetParcelDefinition().ParcelId);
		MoveCmd->Command.ObjectId = PickupOriginalRecord.ObjectId;
		MoveCmd->Command.AssetId = PickupOriginalRecord.AssetId;
		MoveCmd->Command.PreviousTransform = PickupOriginalRecord.Transform;
		MoveCmd->Command.NewTransform = CurrentPlacementRequest.RequestedTransform;

		const FTransform NewParentTransform(
			CurrentPlacementRequest.RequestedTransform.Rotation,
			CurrentPlacementRequest.RequestedTransform.Location,
			CurrentPlacementRequest.RequestedTransform.Scale3D);

		for (const FHB_PickupChildRecord& Child : PickupAttachedChildren)
		{
			const FTransform NewChildTransform = Child.RelativeTransform * NewParentTransform;
			FPlacedObjectRecord ChildRecord = Child.Record;
			ChildRecord.Transform.Location = NewChildTransform.GetLocation();
			ChildRecord.Transform.Rotation = NewChildTransform.Rotator();
			ChildRecord.Transform.Scale3D = NewChildTransform.GetScale3D();
			MoveCmd->CascadeMovedChildren.Add(ChildRecord);
		}

		// 临时将拾起对象放回本地预测布局（保持本地 Revision 不漂移），以便 ApplyToLayout 寻址与记录 PreviousTransform
		const int32 SavedRevision = PredictedLayoutState.Revision;
		PredictedLayoutState.AddPlacedObject(PickupOriginalRecord);
		for (const FHB_PickupChildRecord& Child : PickupAttachedChildren)
		{
			PredictedLayoutState.AddPlacedObject(Child.Record);
		}
		PredictedLayoutState.Revision = SavedRevision;

		const bool bHasRequestEndpoint = EnsureBuildRequestComponent() != nullptr;
		const bool bSubmitted = SubmitCommand(MoveCmd);
		if (bSubmitted || !bHasRequestEndpoint)
		{
			bEditPickupActive = false;
			PickupOriginalRecord = FPlacedObjectRecord();
			PickupAttachedChildren.Reset();
			SetActiveAssetDefinition(nullptr);
			if (GhostPreviewActor)
			{
				GhostPreviewActor->ClearAttachedChildrenPreview();
				GhostPreviewActor->SetActorHiddenInGame(true);
			}
			bBuildModeActive = false;
		}
		else if (bEditPickupActive)
		{
			// 若在 ApplyToLayout 或 ListenServer 同步权威校验阶段失败（且未被 Resync 取消拾取），
			// 保持拾起悬浮状态、还原 Revision 并重新隐藏实体避免 Ghost 与原模型重影 (P1-01 / P1-09)
			PredictedLayoutState.RemovePlacedObject(PickupOriginalRecord.ObjectId);
			for (const FHB_PickupChildRecord& Child : PickupAttachedChildren)
			{
				PredictedLayoutState.RemovePlacedObject(Child.Record.ObjectId);
			}
			PredictedLayoutState.Revision = SavedRevision;

			if (UHB_LayoutPresentationSubsystem* PresentationSub = UHB_LayoutPresentationSubsystem::Get(this))
			{
				PresentationSub->SetObjectVisibility(PickupOriginalRecord.ObjectId, false);
				for (const FHB_PickupChildRecord& Child : PickupAttachedChildren)
				{
					PresentationSub->SetObjectVisibility(Child.Record.ObjectId, false);
				}
			}
		}
		return;
	}

	if (UPlaceObjectBuildCommand* Command = CreatePlaceObjectCommand())
	{
		SubmitCommand(Command);
	}
}

void UHB_BuildModeSubsystem::HandleCancelBuild()
{
	// 分层取消语义：
	// 1) Pickup 中：通过 Undo 还原最近一次 Remove，回到 Edit Hover 模式
	// 2) 普通 Ghost 中（手动选了资产）：清空 ActiveAsset，回到 Edit Hover 模式
	// 3) 都不在但仍在会话中：交由 ExitBuildSessionAction 处理，这里不做完整退出（避免误触）
	// 4) 不在会话中：保留旧行为=完整退出
	if (bEditPickupActive)
	{
		CancelEditPickup();
		return;
	}

	if (bBuildSessionActive && ActiveAssetDefinition)
	{
		SetActiveAssetDefinition(nullptr);
		if (GhostPreviewActor)
		{
			GhostPreviewActor->SetActorHiddenInGame(true);
		}
		bBuildModeActive = false;
		CurrentValidation = FBuildPlacementValidationResult();
		return;
	}

	if (!bBuildSessionActive)
	{
		// 旧版兼容：会话之外按 Cancel 等价于完整 StopBuildMode。
		StopBuildMode();
	}
	// 在会话内但已无 ActiveAsset 也不在 Pickup：什么也不做，让玩家用 ExitBuildSession 显式退出。
}

void UHB_BuildModeSubsystem::HandleRotatePreview()
{
	RotatePreviewYaw(PreviewYawStepDegrees);
}

void UHB_BuildModeSubsystem::HandleCycleVariant()
{
	if (!UHB_DeveloperSettings::GetActiveConfig(this).BuildEditing.bEnableVariantCycling) return;

	if (bEditPickupActive)
	{
		BroadcastBuildFeedbackText(NSLOCTEXT("HomelandBuilder", "VariantDisabledDuringPickup", "拾起移动期间不可切换外观变体，请先放下构件。"));
		return;
	}

	auto ResolveVariantLabel = [](const FBuildVariantDefinition& VariantDef, int32 Index) -> FText
	{
		if (!VariantDef.DisplayName.IsEmpty()) return VariantDef.DisplayName;
		if (!VariantDef.VariantId.IsNone()) return FText::FromName(VariantDef.VariantId);
		return FText::Format(NSLOCTEXT("HomelandBuilder", "VariantFallbackIndexFmt", "变体 {0}"), FText::AsNumber(Index + 1));
	};

	if (ActiveAssetDefinition)
	{
		if (ActiveAssetDefinition->Variants.Num() <= 1)
		{
			BroadcastBuildFeedbackText(NSLOCTEXT("HomelandBuilder", "VariantSingleNotice", "当前构件仅有一种外观变体。"));
			return;
		}

		int32 CurrentIndex = -1;
		for (int32 i = 0; i < ActiveAssetDefinition->Variants.Num(); ++i)
		{
			if (ActiveAssetDefinition->Variants[i].VariantBits == CurrentPlacementRequest.VariantBits)
			{
				CurrentIndex = i;
				break;
			}
		}

		const int32 NextIndex = (CurrentIndex + 1) % ActiveAssetDefinition->Variants.Num();
		const FBuildVariantDefinition& NextVariant = ActiveAssetDefinition->Variants[NextIndex];
		SetPreviewVariantBits(NextVariant.VariantBits);
		BroadcastBuildFeedbackText(FText::Format(
			NSLOCTEXT("HomelandBuilder", "VariantSwitchedPreviewFmt", "已切换预览变体：{0} ({1}/{2})"),
			ResolveVariantLabel(NextVariant, NextIndex),
			FText::AsNumber(NextIndex + 1),
			FText::AsNumber(ActiveAssetDefinition->Variants.Num())));
		return;
	}

	if (bBuildSessionActive && !bDemolishModeActive)
	{
		if (!EditHoveredObjectId.IsValid()) UpdateEditHoverFromCursor();
		if (!EditHoveredObjectId.IsValid()) return;

		const FPlacedObjectRecord* TargetRecord = PredictedLayoutState.Find(EditHoveredObjectId);
		if (!TargetRecord) return;

		UBuildingAssetDefinition* TargetDef = ResolveAssetDefinitionFromId(TargetRecord->AssetId);
		if (!TargetDef) return;

		if (TargetDef->Variants.Num() <= 1)
		{
			BroadcastBuildFeedbackText(NSLOCTEXT("HomelandBuilder", "VariantHoveredSingleNotice", "悬停构件无其他可切换变体。"));
			return;
		}

		int32 CurrentIndex = -1;
		for (int32 i = 0; i < TargetDef->Variants.Num(); ++i)
		{
			if (TargetDef->Variants[i].VariantBits == TargetRecord->VariantBits)
			{
				CurrentIndex = i;
				break;
			}
		}

		const int32 NextIndex = (CurrentIndex + 1) % TargetDef->Variants.Num();
		const FBuildVariantDefinition& NextVariant = TargetDef->Variants[NextIndex];
		UChangeVariantBuildCommand* VariantCmd = CreateChangeVariantCommand(
			TargetRecord->ObjectId,
			TargetRecord->AssetId,
			TargetRecord->Transform,
			TargetRecord->VariantBits,
			NextVariant.VariantBits);
		if (VariantCmd && SubmitCommand(VariantCmd))
		{
			if (const FPlacedObjectRecord* UpdatedRecord = PredictedLayoutState.Find(EditHoveredObjectId))
			{
				RefreshEditHighlight(UpdatedRecord);
			}
			BroadcastBuildFeedbackText(FText::Format(
				NSLOCTEXT("HomelandBuilder", "VariantSwitchedPlacedFmt", "已切换构件变体：{0} ({1}/{2})"),
				ResolveVariantLabel(NextVariant, NextIndex),
				FText::AsNumber(NextIndex + 1),
				FText::AsNumber(TargetDef->Variants.Num())));
		}
	}
}

void UHB_BuildModeSubsystem::RotatePreviewYaw(float DeltaYawDegrees)
{
	PreviewYawDegrees = FMath::Fmod(PreviewYawDegrees + DeltaYawDegrees, 360.f);
	if (PreviewYawDegrees < 0.f)
	{
		PreviewYawDegrees += 360.f;
	}
	ForcePreviewUpdate();
}

void UHB_BuildModeSubsystem::HandleUndoInput()
{
	UE_LOG(LogHomelandBuilder, Verbose, TEXT("HandleUndoInput triggered."));
	UndoLastCommand();
}

void UHB_BuildModeSubsystem::HandleRedoInput()
{
	UE_LOG(LogHomelandBuilder, Verbose, TEXT("HandleRedoInput triggered."));
	RedoLastCommand();
}

void UHB_BuildModeSubsystem::HandleDemolishInput()
{
	UE_LOG(LogHomelandBuilder, Verbose, TEXT("HandleDemolishInput triggered."));
	ToggleDemolishMode();
}

void UHB_BuildModeSubsystem::ClearDemolishHover()
{
	DemolishHoveredObjectId = FPlacedObjectId();
	if (DemolishHighlightComponent)
	{
		DemolishHighlightComponent->SetOverlayMaterial(nullptr);
		DemolishHighlightComponent->SetStaticMesh(nullptr);
		DemolishHighlightComponent->SetHiddenInGame(true);
		DemolishHighlightComponent->SetVisibility(false, true);
	}
}

bool UHB_BuildModeSubsystem::UpdateDemolishHoverFromCursor()
{
	if (!bDemolishModeActive || PredictedLayoutState.PlacedObjects.Num() == 0)
	{
		ClearDemolishHover();
		return false;
	}

	if (GhostPreviewActor)
	{
		GhostPreviewActor->SetActorHiddenInGame(true);
	}

	APlayerController* PlayerController = GetOwningPlayerController();
	UWorld* World = GetWorld();
	if (!PlayerController || !World)
	{
		ClearDemolishHover();
		return false;
	}

	FVector MouseWorldOrigin = FVector::ZeroVector;
	FVector MouseWorldDirection = FVector::ForwardVector;
	if (!PlayerController->DeprojectMousePositionToWorld(MouseWorldOrigin, MouseWorldDirection))
	{
		ClearDemolishHover();
		return false;
	}

	const FHB_FeatureConfig& ActiveConfig = UHB_DeveloperSettings::GetActiveConfig(this);
	const float EffectiveTraceDistance = PreviewTraceDistance * FMath::Max(0.1f, ActiveConfig.SessionAndPresentation.GlobalPreviewTraceDistanceScale);
	const FVector TraceStart = MouseWorldOrigin;
	const FVector TraceEnd = TraceStart + (MouseWorldDirection * EffectiveTraceDistance);
	FCollisionQueryParams TraceParams(TEXT("HomelandBuilderDemolishHoverTrace"), false);
	if (GhostPreviewActor) TraceParams.AddIgnoredActor(GhostPreviewActor);
	if (PlayerController->GetPawn()) TraceParams.AddIgnoredActor(PlayerController->GetPawn());
	if (IsValid(DemolishHighlightComponent)) TraceParams.AddIgnoredComponent(static_cast<const UPrimitiveComponent*>(DemolishHighlightComponent.Get()));

	FHitResult HitResult;
	if (!World->LineTraceSingleByChannel(HitResult, TraceStart, TraceEnd, ECC_Visibility, TraceParams))
	{
		ClearDemolishHover();
		return false;
	}

	FPlacedObjectId TargetObjectId;
	bool bFoundTarget = false;
	if (AHB_PlacedActorBase* HitActor = Cast<AHB_PlacedActorBase>(HitResult.GetActor()))
	{
		TargetObjectId = FPlacedObjectId(HitActor->GetPlacedObjectId());
		bFoundTarget = TargetObjectId.IsValid();
	}
	else if (AParcelRuntimeActor* Parcel = Cast<AParcelRuntimeActor>(HitResult.GetActor()))
	{
		if (UHB_InstancedLayoutRendererComponent* InstRenderer = Parcel->GetInstancedLayoutRenderer())
		{
			FGuid FoundGuid;
			if (InstRenderer->FindGuidByInstance(HitResult.GetComponent(), HitResult.Item, FoundGuid))
			{
				TargetObjectId = FPlacedObjectId(FoundGuid);
				bFoundTarget = TargetObjectId.IsValid();
			}
		}
	}

	if (!bFoundTarget && !FindClosestPlacedObjectAtLocation(HitResult.ImpactPoint, TargetObjectId))
	{
		ClearDemolishHover();
		return false;
	}

	const FPlacedObjectRecord* TargetRecord = PredictedLayoutState.Find(TargetObjectId);
	if (!TargetRecord)
	{
		ClearDemolishHover();
		return false;
	}

	const bool bTargetChanged = DemolishHoveredObjectId.Value != TargetObjectId.Value;
	DemolishHoveredObjectId = TargetObjectId;
	if (bTargetChanged || !DemolishHighlightComponent || !DemolishHighlightComponent->GetStaticMesh())
	{
		RefreshDemolishHighlight(TargetRecord);
	}
	else
	{
		const FTransform VisualTransform = GetPlacedObjectVisualTransform(*TargetRecord);
		DemolishHighlightComponent->SetWorldTransform(VisualTransform, false, nullptr, ETeleportType::TeleportPhysics);
		DemolishHighlightComponent->SetHiddenInGame(false);
		DemolishHighlightComponent->SetVisibility(true, true);
	}

	return true;
}

void UHB_BuildModeSubsystem::FindAttachmentsForObject(const FPlacedObjectRecord& ParentRecord, TArray<FPlacedObjectId>& OutAttachedChildren) const
{
	OutAttachedChildren.Reset();
	if (!ParentRecord.ObjectId.IsValid()) return;

	TSet<FPlacedObjectId> FoundSet;
	TArray<FPlacedObjectId> TraversalQueue;
	TraversalQueue.Add(ParentRecord.ObjectId);

	UWorld* World = GetWorld();
	UHB_SnapRegistry* SnapRegistry = World ? World->GetSubsystem<UHB_SnapRegistry>() : nullptr;

	// 1) 递归 BFS 收集所有层级的直接与间接附着物（如 桌子 -> 种植盆 -> 植物）：
	//    同时联合查询 SnapRegistry 与 PredictedLayoutState::AttachedSocketHandle.ProviderId，防止任意一端遗漏。
	for (int32 QueueIdx = 0; QueueIdx < TraversalQueue.Num(); ++QueueIdx)
	{
		const FPlacedObjectId CurrentParentId = TraversalQueue[QueueIdx];
		if (!CurrentParentId.IsValid()) continue;

		if (SnapRegistry)
		{
			TArray<FPlacedObjectId> SocketsAttached;
			SnapRegistry->GetAttachmentsOfProvider(CurrentParentId.Value, SocketsAttached);
			for (const FPlacedObjectId& Id : SocketsAttached)
			{
				if (Id.IsValid() && Id != ParentRecord.ObjectId && !FoundSet.Contains(Id))
				{
					FoundSet.Add(Id);
					OutAttachedChildren.Add(Id);
					TraversalQueue.Add(Id);
				}
			}
		}

		for (const FPlacedObjectRecord& Candidate : PredictedLayoutState.PlacedObjects)
		{
			if (!Candidate.IsValid() || Candidate.ObjectId == ParentRecord.ObjectId || FoundSet.Contains(Candidate.ObjectId)) continue;
			if (Candidate.AttachedSocketHandle.IsValid() && Candidate.AttachedSocketHandle.ProviderId == CurrentParentId.Value)
			{
				FoundSet.Add(Candidate.ObjectId);
				OutAttachedChildren.Add(Candidate.ObjectId);
				TraversalQueue.Add(Candidate.ObjectId);
			}
		}
	}

	if (SnapRegistry) return;

	// 2) 仅在无 SnapRegistry 的极端无 World 离线单测环境下，基于 PredictedLayoutState 与 RequireSnap 规则回退识别
	{
		const FVector ParentLoc = ParentRecord.Transform.Location;
		for (const FPlacedObjectRecord& Candidate : PredictedLayoutState.PlacedObjects)
		{
			if (!Candidate.IsValid() || Candidate.ObjectId == ParentRecord.ObjectId || FoundSet.Contains(Candidate.ObjectId)) continue;

			const UBuildingAssetDefinition* CandidateDef = ResolveAssetDefinitionFromId(Candidate.AssetId);
			if (!CandidateDef) continue;

			bool bHasRequireSnapRule = false;
			float SearchDist = 100.0f;
			for (const UBuildPlacementRuleBase* Rule : CandidateDef->PlacementRules)
			{
				if (const UHB_Rule_RequireSnap* SnapRule = Cast<UHB_Rule_RequireSnap>(Rule))
				{
					bHasRequireSnapRule = true;
					SearchDist = FMath::Max(SearchDist, SnapRule->SearchDistance);
				}
			}
			if (!bHasRequireSnapRule) continue;

			const FVector ChildLoc = Candidate.Transform.Location;
			const double Dist2D = FVector::Dist2D(ParentLoc, ChildLoc);
			const double ZDiff = ChildLoc.Z - ParentLoc.Z;

			if (Dist2D <= static_cast<double>(SearchDist) + 50.0 && ZDiff >= -10.0 && ZDiff <= static_cast<double>(SearchDist) + 50.0)
			{
				FoundSet.Add(Candidate.ObjectId);
				OutAttachedChildren.Add(Candidate.ObjectId);
			}
		}
	}
}

bool UHB_BuildModeSubsystem::DemolishTargetObject(const FPlacedObjectId& TargetObjectId)
{
	if (!UHB_DeveloperSettings::GetActiveConfig(this).BuildEditing.bEnableDemolish) return false;

	const FPlacedObjectRecord* TargetRecord = PredictedLayoutState.Find(TargetObjectId);
	if (!TargetRecord) return false;

	// 1) 查询依附于该基座的所有子附着物
	TArray<FPlacedObjectId> AttachedChildren;
	FindAttachmentsForObject(*TargetRecord, AttachedChildren);

	// 2) 提交目标基座物体的移除命令，并在命令中打包所有子物体记录（服务端亦原子级联移除）
	URemoveObjectBuildCommand* Command = CreateRemoveObjectCommand(
		TargetRecord->ObjectId,
		TargetRecord->AssetId,
		TargetRecord->Transform,
		TargetRecord->VariantBits);
	if (!Command) return false;

	Command->Command.ParcelId = TargetRecord->ParcelId.IsValid() ? TargetRecord->ParcelId : PredictedLayoutState.ParcelId;
	Command->Command.PreviousAttachedSocketHandle = TargetRecord->AttachedSocketHandle;
	Command->Command.PreviousRuntimeState = TargetRecord->RuntimeState;
	Command->Command.PreviousFlags = TargetRecord->Flags;

	for (const FPlacedObjectId& ChildId : AttachedChildren)
	{
		if (const FPlacedObjectRecord* ChildRecord = PredictedLayoutState.Find(ChildId))
		{
			Command->CascadeRemovedChildren.Add(*ChildRecord);
		}
	}

	UE_LOG(LogHomelandBuilder, Log,
		TEXT("DemolishTargetObject: submitting remove for object %s asset %s parcel %s with %d cascade children."),
		*TargetRecord->ObjectId.Value.ToString(EGuidFormats::DigitsWithHyphensInBraces),
		*TargetRecord->AssetId.ToString(),
		*TargetRecord->ParcelId.Value.ToString(EGuidFormats::DigitsWithHyphensInBraces),
		Command->CascadeRemovedChildren.Num());

	const bool bSubmitted = SubmitCommand(Command);
	if (bSubmitted)
	{
		ClearDemolishHover();
	}
	return bSubmitted;
}

UStaticMeshComponent* UHB_BuildModeSubsystem::EnsureDemolishHighlightComponent()
{
	if (DemolishHighlightComponent)
	{
		return DemolishHighlightComponent;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return nullptr;
	}

	AActor* OwnerActor = ParcelActorContext.Get();
	if (!OwnerActor)
	{
		OwnerActor = GetOwningPlayerController();
	}
	if (!OwnerActor)
	{
		return nullptr;
	}

	DemolishHighlightComponent = NewObject<UStaticMeshComponent>(OwnerActor, TEXT("HB_DemolishHighlightComponent"));
	if (!DemolishHighlightComponent)
	{
		return nullptr;
	}

	if (USceneComponent* RootComponent = OwnerActor->GetRootComponent())
	{
		DemolishHighlightComponent->SetupAttachment(RootComponent);
	}
	DemolishHighlightComponent->SetMobility(EComponentMobility::Movable);
	DemolishHighlightComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	DemolishHighlightComponent->SetGenerateOverlapEvents(false);
	DemolishHighlightComponent->SetCanEverAffectNavigation(false);
	DemolishHighlightComponent->SetCastShadow(false);
	DemolishHighlightComponent->SetReceivesDecals(false);
	DemolishHighlightComponent->SetRenderInMainPass(true);
	DemolishHighlightComponent->SetHiddenInGame(true);
	DemolishHighlightComponent->SetVisibility(false);
	OwnerActor->AddInstanceComponent(DemolishHighlightComponent);
	DemolishHighlightComponent->RegisterComponent();
	return DemolishHighlightComponent;
}

void UHB_BuildModeSubsystem::RefreshDemolishHighlight(const FPlacedObjectRecord* TargetRecord)
{
	if (!TargetRecord || !DemolishHighlightOverlayMaterial)
	{
		if (DemolishHighlightComponent)
		{
			DemolishHighlightComponent->SetOverlayMaterial(nullptr);
			DemolishHighlightComponent->SetStaticMesh(nullptr);
			DemolishHighlightComponent->SetHiddenInGame(true);
			DemolishHighlightComponent->SetVisibility(false, true);
		}
		return;
	}

	UStaticMesh* TargetMesh = ResolvePlacedObjectStaticMesh(*TargetRecord);
	UStaticMeshComponent* HighlightComponent = EnsureDemolishHighlightComponent();
	if (!TargetMesh || !HighlightComponent)
	{
		if (DemolishHighlightComponent)
		{
			DemolishHighlightComponent->SetOverlayMaterial(nullptr);
			DemolishHighlightComponent->SetStaticMesh(nullptr);
			DemolishHighlightComponent->SetHiddenInGame(true);
			DemolishHighlightComponent->SetVisibility(false, true);
		}
		return;
	}

	if (!DemolishHighlightMID)
	{
		DemolishHighlightMID = UMaterialInstanceDynamic::Create(DemolishHighlightOverlayMaterial, this);
	}
	if (DemolishHighlightMID && !DemolishHighlightColorParameterName.IsNone())
	{
		DemolishHighlightMID->SetVectorParameterValue(DemolishHighlightColorParameterName, DemolishHighlightColor);
	}

	const FTransform VisualTransform = GetPlacedObjectVisualTransform(*TargetRecord);
	HighlightComponent->SetStaticMesh(TargetMesh);
	HighlightComponent->SetWorldTransform(VisualTransform, false, nullptr, ETeleportType::TeleportPhysics);
	HighlightComponent->SetOverlayMaterial(DemolishHighlightMID ? DemolishHighlightMID.Get() : DemolishHighlightOverlayMaterial.Get());
	HighlightComponent->SetHiddenInGame(false);
	HighlightComponent->SetVisibility(true, true);
}

UStaticMesh* UHB_BuildModeSubsystem::ResolvePlacedObjectStaticMesh(const FPlacedObjectRecord& TargetRecord) const
{
	if (!TargetRecord.AssetId.IsValid()) return nullptr;

	UBuildingAssetDefinition* Definition = ResolveAssetDefinitionFromId(TargetRecord.AssetId);
	if (!Definition) return nullptr;

	// Actor 模式：优先尝试从 Spawn 出来的 Actor 拿主 Mesh，让 Demolish 高亮与实际外观一致。
	if (Definition->RenderMode == EHB_RenderMode::Actor)
	{
		if (AParcelRuntimeActor* ParcelActor = ParcelActorContext.Get())
		{
			if (UHB_ActorLayoutRendererComponent* ActorRenderer = ParcelActor->GetActorLayoutRenderer())
			{
				if (AActor* SpawnedActor = ActorRenderer->FindSpawnedActor(TargetRecord.ObjectId.Value))
				{
					// Prefer direct C++ dispatch on AHB_PlacedActorBase to avoid Execute_* dispatch issues.
					if (AHB_PlacedActorBase* PlacedBase = Cast<AHB_PlacedActorBase>(SpawnedActor))
					{
						if (UStaticMesh* HighlightMesh = PlacedBase->GetHighlightStaticMesh_Implementation()) return HighlightMesh;
					}
					else if (SpawnedActor->Implements<UHB_PlacedActorInterface>())
					{
						if (UStaticMesh* HighlightMesh = IHB_PlacedActorInterface::Execute_GetHighlightStaticMesh(SpawnedActor)) return HighlightMesh;
					}
				}
			}
		}
		// 回退到资产 PreviewMesh（同 ISM 路径）。
	}

	if (const FBuildVariantDefinition* Variant = Definition->FindMatchingVariant(TargetRecord.VariantBits))
	{
		UStaticMesh* OverrideMesh = Variant->MeshOverride.Get();
		if (!OverrideMesh && !Variant->MeshOverride.IsNull()) OverrideMesh = Variant->MeshOverride.LoadSynchronous();
		if (OverrideMesh) return OverrideMesh;
	}

	UStaticMesh* PreviewMesh = Definition->PreviewMesh.Get();
	if (!PreviewMesh && !Definition->PreviewMesh.IsNull()) PreviewMesh = Definition->PreviewMesh.LoadSynchronous();
	return PreviewMesh;
}

bool UHB_BuildModeSubsystem::FindClosestPlacedObjectInLayout(const FBuildLayoutState& InLayout, const FVector& InQueryLocationWorld, float InMaxDistanceXY, FPlacedObjectId& OutObjectId)
{
	OutObjectId = FPlacedObjectId();
	if (InLayout.PlacedObjects.Num() == 0) return false;

	const FVector2D QueryXY(InQueryLocationWorld.X, InQueryLocationWorld.Y);
	double BestDistanceSq = TNumericLimits<double>::Max();
	const FPlacedObjectRecord* BestRecord = nullptr;

	for (const FPlacedObjectRecord& Record : InLayout.PlacedObjects)
	{
		const FVector& Center = Record.Transform.Location;
		const FVector2D CenterXY(Center.X, Center.Y);
		const double DistanceSq = FVector2D::DistSquared(CenterXY, QueryXY);
		if (DistanceSq < BestDistanceSq)
		{
			BestDistanceSq = DistanceSq;
			BestRecord = &Record;
		}
	}

	if (!BestRecord) return false;

	if (InMaxDistanceXY > 0.f)
	{
		const double MaxDistanceSq = FMath::Square(static_cast<double>(InMaxDistanceXY));
		if (BestDistanceSq > MaxDistanceSq) return false;
	}

	OutObjectId = BestRecord->ObjectId;
	return true;
}

bool UHB_BuildModeSubsystem::FindClosestPlacedObjectAtLocation(const FVector& InQueryLocationWorld, FPlacedObjectId& OutObjectId) const
{
	const float DistScale = FMath::Max(0.1f, UHB_DeveloperSettings::GetActiveConfig(this).BuildEditing.GlobalDemolishDistanceScale);
	const float EffectiveMaxDist = (DemolishMaxDistance > 0.f ? DemolishMaxDistance : 50.f) * DistScale;
	return FindClosestPlacedObjectInLayout(PredictedLayoutState, InQueryLocationWorld, EffectiveMaxDist, OutObjectId);
}

bool UHB_BuildModeSubsystem::DemolishUnderCursor()
{
	if (!UHB_DeveloperSettings::GetActiveConfig(this).BuildEditing.bEnableDemolish) return false;

	if (!bBuildModeActive && !bBuildSessionActive && !bDemolishModeActive)
	{
		UE_LOG(LogHomelandBuilder, Verbose, TEXT("DemolishUnderCursor ignored: build mode and session are not active."));
		return false;
	}

	if (PredictedLayoutState.PlacedObjects.Num() == 0)
	{
		UE_LOG(LogHomelandBuilder, Verbose, TEXT("DemolishUnderCursor ignored: predicted layout is empty."));
		return false;
	}

	if (bDemolishModeActive)
	{
		if (DemolishHoveredObjectId.IsValid() && PredictedLayoutState.Find(DemolishHoveredObjectId))
		{
			return DemolishTargetObject(DemolishHoveredObjectId);
		}

		if (UpdateDemolishHoverFromCursor() && DemolishHoveredObjectId.IsValid())
		{
			return DemolishTargetObject(DemolishHoveredObjectId);
		}

		return false;
	}

	APlayerController* PlayerController = GetOwningPlayerController();
	UWorld* World = GetWorld();
	if (!PlayerController || !World)
	{
		return false;
	}

	FVector MouseWorldOrigin = FVector::ZeroVector;
	FVector MouseWorldDirection = FVector::ForwardVector;
	if (!PlayerController->DeprojectMousePositionToWorld(MouseWorldOrigin, MouseWorldDirection))
	{
		UE_LOG(LogHomelandBuilder, Verbose, TEXT("DemolishUnderCursor: deproject mouse failed."));
		return false;
	}

	const FHB_FeatureConfig& ActiveConfig = UHB_DeveloperSettings::GetActiveConfig(this);
	const float EffectiveTraceDistance = PreviewTraceDistance * FMath::Max(0.1f, ActiveConfig.SessionAndPresentation.GlobalPreviewTraceDistanceScale);
	const FVector TraceStart = MouseWorldOrigin;
	const FVector TraceEnd = TraceStart + (MouseWorldDirection * EffectiveTraceDistance);
	FCollisionQueryParams TraceParams(TEXT("HomelandBuilderDemolishTrace"), false);
	if (GhostPreviewActor) TraceParams.AddIgnoredActor(GhostPreviewActor);
	if (PlayerController->GetPawn()) TraceParams.AddIgnoredActor(PlayerController->GetPawn());
	if (IsValid(DemolishHighlightComponent)) TraceParams.AddIgnoredComponent(static_cast<const UPrimitiveComponent*>(DemolishHighlightComponent.Get()));

	FHitResult HitResult;
	const bool bHit = World->LineTraceSingleByChannel(HitResult, TraceStart, TraceEnd, ECC_Visibility, TraceParams);
	if (!bHit)
	{
		UE_LOG(LogHomelandBuilder, Verbose, TEXT("DemolishUnderCursor: line trace missed."));
		return false;
	}

	FPlacedObjectId TargetObjectId;
	bool bFoundTarget = false;
	if (AHB_PlacedActorBase* HitActor = Cast<AHB_PlacedActorBase>(HitResult.GetActor()))
	{
		TargetObjectId = FPlacedObjectId(HitActor->GetPlacedObjectId());
		bFoundTarget = TargetObjectId.IsValid();
	}
	else if (AParcelRuntimeActor* Parcel = Cast<AParcelRuntimeActor>(HitResult.GetActor()))
	{
		if (UHB_InstancedLayoutRendererComponent* InstRenderer = Parcel->GetInstancedLayoutRenderer())
		{
			FGuid FoundGuid;
			if (InstRenderer->FindGuidByInstance(HitResult.GetComponent(), HitResult.Item, FoundGuid))
			{
				TargetObjectId = FPlacedObjectId(FoundGuid);
				bFoundTarget = TargetObjectId.IsValid();
			}
		}
	}

	if (!bFoundTarget && !FindClosestPlacedObjectAtLocation(HitResult.ImpactPoint, TargetObjectId))
	{
		UE_LOG(LogHomelandBuilder, Verbose, TEXT("DemolishUnderCursor: no placed object near %s (DemolishMaxDistance=%.1f)."),
			*HitResult.ImpactPoint.ToString(), DemolishMaxDistance);
		return false;
	}

	return DemolishTargetObject(TargetObjectId);
}

bool UHB_BuildModeSubsystem::ApplyCommand(UBuildCommandBase* Command, bool bAppendToHistory)
{
	if (!Command || !Command->ApplyToLayout(PredictedLayoutState))
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("Command layout application failed."));
		return false;
	}

	if (UMoveObjectBuildCommand* MoveCmdForPres = Cast<UMoveObjectBuildCommand>(Command))
	{
		if (UHB_LayoutPresentationSubsystem* PresentationSub = UHB_LayoutPresentationSubsystem::Get(this))
		{
			const FTransform NewParentT(MoveCmdForPres->Command.NewTransform.Rotation, MoveCmdForPres->Command.NewTransform.Location, MoveCmdForPres->Command.NewTransform.Scale3D);
			PresentationSub->SetObjectTransformAndVisibility(MoveCmdForPres->Command.ObjectId, NewParentT, true);
			for (const FPlacedObjectRecord& Child : MoveCmdForPres->CascadeMovedChildren)
			{
				const FTransform NewChildT(Child.Transform.Rotation, Child.Transform.Location, Child.Transform.Scale3D);
				PresentationSub->SetObjectTransformAndVisibility(Child.ObjectId, NewChildT, true);
			}
		}
	}

	// 同步客户端本地 SnapRegistry 状态，保证吸附占用与级联逻辑在预测期与权威端完全一致；
	// 权威端/单机模式下客户端与服务端共享同一个 World SnapRegistry，必须由 BuildAuthorityService 独占维护，
	// 否则预测阶段的 ApplyCommand 会先于 DispatchAuthorityRequest 释放吸附，导致级联拆除漏掉子物体。
	if (!IsAuthorityContext())
	{
		UWorld* World = GetWorld();
		UHB_SnapRegistry* SnapReg = World ? World->GetSubsystem<UHB_SnapRegistry>() : nullptr;
		if (SnapReg)
		{
			if (UPlaceObjectBuildCommand* PlaceCmd = Cast<UPlaceObjectBuildCommand>(Command))
			{
				const FTransform ParentT(PlaceCmd->Command.RequestedTransform.Rotation, PlaceCmd->Command.RequestedTransform.Location, PlaceCmd->Command.RequestedTransform.Scale3D);
				UpdateSnapAttachmentForMovedObject(SnapReg, PlaceCmd->Command.ObjectId, PlaceCmd->Command.AssetId, ParentT);
				if (const UBuildingAssetDefinition* AssetDef = ResolveAssetDefinitionFromId(PlaceCmd->Command.AssetId))
				{
					UClass* PlacedClass = AssetDef->ActorClass.Get();
					if (!PlacedClass && !AssetDef->ActorClass.IsNull()) PlacedClass = AssetDef->ActorClass.LoadSynchronous();
					if (PlacedClass && PlacedClass->IsChildOf(AHB_PlacedFloor::StaticClass()))
					{
						FHB_SnapSocketHandle FloorSnapHandle;
						FTransform UnusedFloorT;
						if (SnapReg->FindCompatibleFreeSocket(
							PlaceCmd->Command.RequestedTransform.Location,
							EHB_AttachDirection::Down,
							HB_Tags::Socket::Floor,
							25.0f,
							PlaceCmd->Command.ObjectId,
							FloorSnapHandle,
							UnusedFloorT))
						{
							SnapReg->OccupySocket(FloorSnapHandle, PlaceCmd->Command.ObjectId);
						}
					}
				}
				for (const FPlacedObjectRecord& Child : PlaceCmd->CascadePlacedChildren)
				{
					const FTransform ChildT(Child.Transform.Rotation, Child.Transform.Location, Child.Transform.Scale3D);
					UpdateSnapAttachmentForMovedObject(SnapReg, Child.ObjectId, Child.AssetId, ChildT);
				}
			}
			else if (URemoveObjectBuildCommand* RemoveCmd = Cast<URemoveObjectBuildCommand>(Command))
			{
				SnapReg->ReleaseAttachment(RemoveCmd->Command.ObjectId);
				for (const FPlacedObjectRecord& Child : RemoveCmd->CascadeRemovedChildren)
				{
					SnapReg->ReleaseAttachment(Child.ObjectId);
				}
			}
			else if (UMoveObjectBuildCommand* MoveCmd = Cast<UMoveObjectBuildCommand>(Command))
			{
				const FTransform NewParentT(MoveCmd->Command.NewTransform.Rotation, MoveCmd->Command.NewTransform.Location, MoveCmd->Command.NewTransform.Scale3D);
				UpdateSnapAttachmentForMovedObject(SnapReg, MoveCmd->Command.ObjectId, MoveCmd->Command.AssetId, NewParentT);
				SnapReg->RefreshProviderTransform(MoveCmd->Command.ObjectId.Value, NewParentT);
				for (const FPlacedObjectRecord& Child : MoveCmd->CascadeMovedChildren)
				{
					const FTransform NewChildT(Child.Transform.Rotation, Child.Transform.Location, Child.Transform.Scale3D);
					SnapReg->RefreshProviderTransform(Child.ObjectId.Value, NewChildT);
				}
			}
		}
	}

	if (bAppendToHistory)
	{
		CommandHistory.Add(Command);
		RedoHistory.Reset();
	}

	UE_LOG(LogHomelandBuilder, Log, TEXT("Command applied. Predicted revision=%d objects=%d."), PredictedLayoutState.Revision, PredictedLayoutState.PlacedObjects.Num());
	return true;
}

// =====================================================================================================
// Build Session（俯视相机会话）实现
// =====================================================================================================

void UHB_BuildModeSubsystem::StartBuildSession(AParcelRuntimeActor* InParcel)
{
	if (!UHB_DeveloperSettings::GetActiveConfig(this).SessionAndPresentation.bEnableTopDownBuildSession) return;
	if (IsBuildModeBlocked())
	{
		UE_LOG(LogHomelandBuilder, Log, TEXT("StartBuildSession blocked by external rule."));
		return;
	}

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(DeactivateCameraTimerHandle);
	}
	DeactivateCameraTimerHandle.Invalidate();

	if (bBuildSessionActive)
	{
		// 已经在会话中：仅刷新地皮上下文（如果传入新地皮）。
		if (InParcel && InParcel != ParcelActorContext)
		{
			SetParcelActorContext(InParcel);
		}
		return;
	}

	APlayerController* PC = GetOwningPlayerController();
	if (!PC || !PC->IsLocalController())
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("StartBuildSession aborted: missing local PlayerController."));
		return;
	}

	if (AHB_BuildCameraActor* EndingCamera = PendingEndingCameraActor.Get())
	{
		EndingCamera->DeactivateForPlayer(PC);
		EndingCamera->Destroy();
	}
	PendingEndingCameraActor.Reset();

	AParcelRuntimeActor* EffectiveParcel = InParcel;
	if (!EffectiveParcel && !ParcelActorContext)
	{
		// 自动寻找地皮：优先查 Registry，若无则遍历关卡中的 AParcelRuntimeActor
		if (UHB_ParcelRegistry* Registry = UHB_ParcelRegistry::Get(this))
		{
			TArray<AParcelRuntimeActor*> Parcels = Registry->GetAllParcels();
			if (Parcels.Num() == 1 && IsValid(Parcels[0]))
			{
				EffectiveParcel = Parcels[0];
			}
			else if (Parcels.Num() > 1)
			{
				const FVector SearchOrigin = (PC && PC->GetPawn()) ? PC->GetPawn()->GetActorLocation() : FVector::ZeroVector;
				double ClosestDistSq = TNumericLimits<double>::Max();
				for (AParcelRuntimeActor* P : Parcels)
				{
					if (!IsValid(P)) continue;
					const double DistSq = FVector::DistSquared(SearchOrigin, P->GetActorLocation());
					if (DistSq < ClosestDistSq)
					{
						ClosestDistSq = DistSq;
						EffectiveParcel = P;
					}
				}
			}
		}

		if (!EffectiveParcel)
		{
			if (UWorld* World = GetWorld())
			{
				const FVector SearchOrigin = (PC && PC->GetPawn()) ? PC->GetPawn()->GetActorLocation() : FVector::ZeroVector;
				double ClosestDistSq = TNumericLimits<double>::Max();
				for (TActorIterator<AParcelRuntimeActor> It(World); It; ++It)
				{
					AParcelRuntimeActor* P = *It;
					if (!IsValid(P)) continue;
					const double DistSq = FVector::DistSquared(SearchOrigin, P->GetActorLocation());
					if (DistSq < ClosestDistSq)
					{
						ClosestDistSq = DistSq;
						EffectiveParcel = P;
					}
				}
			}
		}
	}

	if (EffectiveParcel)
	{
		SetParcelActorContext(EffectiveParcel);
	}
	else if (ParcelActorContext)
	{
		SetParcelActorContext(ParcelActorContext);
	}

	// 1. Spawn / 复用相机 Actor
	AHB_BuildCameraActor* Camera = EnsureSessionCameraActor();
	if (!Camera)
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("StartBuildSession aborted: failed to ensure BuildCameraActor."));
		return;
	}

	// 2. 解析初始 Pivot 位置 + Yaw + ArmLength
	SessionPivotLocation = ResolveDefaultPivotLocation();
	SessionPivotLocation = ClampPivotToBounds(SessionPivotLocation);
	SessionCurrentYaw = 0.f;
	SessionTargetYaw = 0.f;
	SessionArmLength = FMath::Clamp(CameraArmLengthDefault, CameraArmLengthMin, CameraArmLengthMax);
	bDragRotateActive = false;
	bEnhancedInputDragRotateActive = false;
	bPollDragRotateActive = false;
	bEnhancedDragStartedWithMouseButton = false;
	bReceivedEnhancedDragAxisThisFrame = false;
	LastExitBuildSessionActionFrame = MAX_uint64;
	LastExitBuildSessionPollFrame = MAX_uint64;
	PendingMoveInput = FVector2D::ZeroVector;
	PendingDragDelta = FVector2D::ZeroVector;
	PendingZoomDelta = 0.f;

	Camera->ApplyDefaults(SessionArmLength, CameraPitchDegrees);
	Camera->SetPivotLocation(SessionPivotLocation);
	Camera->SetPivotYaw(SessionCurrentYaw);

	// 3. 保存进入前的 PC 状态以便退出时还原
	PreviousViewTarget = PC->GetViewTarget();
	bSavedShowMouseCursor = PC->bShowMouseCursor;
	bSavedIgnoreInputState = true;

	// 4. 平滑切入建造相机（直接传递混合参数，避免零秒 SetViewTarget 覆盖入场过渡，P2-07）+ 冻结角色 + 显示鼠标 + UI 输入模式
	Camera->ActivateForPlayer(PC, FMath::Max(0.f, ViewTargetBlendTime), VTBlend_Cubic);

	if (!bAppliedInputIgnoreLock)
	{
		PC->SetIgnoreMoveInput(true);
		PC->SetIgnoreLookInput(true);
		bAppliedInputIgnoreLock = true;
	}
	PC->SetShowMouseCursor(true);

	FInputModeGameAndUI InputMode;
	InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	InputMode.SetHideCursorDuringCapture(false);
	PC->SetInputMode(InputMode);

	// 5. 压入会话 + BuildMode IMC（后者覆盖 Undo/Redo/Demolish 等会话级动作）
	bBuildSessionActive = true;
	ApplyBuildSessionMappingContext(true);
	ApplyBuildModeMappingContext(true);

	// 自动绑定 PC 的 EnhancedInputComponent
	if (UEnhancedInputComponent* EIC = Cast<UEnhancedInputComponent>(PC->InputComponent))
	{
		BindBuildModeInput(EIC);
	}

	UE_LOG(LogHomelandBuilder, Log, TEXT("BuildSession started. Parcel=%s Pivot=(%s) Yaw=%.1f Arm=%.0f"),
		ParcelActorContext ? *ParcelActorContext->GetName() : TEXT("None"),
		*SessionPivotLocation.ToCompactString(), SessionCurrentYaw, SessionArmLength);

	// 通知游戏层（PC）刷新 IMC 栈，屏蔽 Gameplay + UI 输入。
	OnBuildSessionStateChanged.Broadcast(true);

	UpdateCeilingCutaway();
}

void UHB_BuildModeSubsystem::EndBuildSession()
{
	if (!bBuildSessionActive) return;

	if (bEditPickupActive) CancelEditPickup();
	SetDemolishModeActive(false);
	ClearEditHover();
	ClearDemolishHover();

	if (GhostPreviewActor)
	{
		GhostPreviewActor->ClearAttachedChildrenPreview();
		GhostPreviewActor->Destroy();
		GhostPreviewActor = nullptr;
	}
	if (DemolishHighlightComponent)
	{
		DemolishHighlightComponent->DestroyComponent();
		DemolishHighlightComponent = nullptr;
		DemolishHighlightMID = nullptr;
	}
	if (EditHighlightComponent)
	{
		EditHighlightComponent->DestroyComponent();
		EditHighlightComponent = nullptr;
		EditHighlightMID = nullptr;
	}

	bEditPickupActive = false;
	PickupOriginalRecord = FPlacedObjectRecord();
	PickupAttachedChildren.Reset();
	EditHoveredObjectId = FPlacedObjectId();
	DemolishHoveredObjectId = FPlacedObjectId();
	bBuildModeActive = false;
	ActiveAssetDefinition = nullptr;
	bActiveAssetIsCeiling = false;
	bActiveAssetIsWall = false;
	bActiveAssetIsFloor = false;
	CurrentValidation = FBuildPlacementValidationResult();

	// 退出会话前恢复所有被剖切隐藏的天花板与外墙，再解绑复制事件 (P2-08)
	bBuildSessionActive = false;
	RestoreCutawayForCurrentParcel();

	UnbindReplicationComponentEvents();

	APlayerController* PC = GetOwningPlayerController();

	// 1. 关闭会话 IMC 与 BuildMode IMC (P1-09)
	ApplyBuildSessionMappingContext(false);
	ApplyBuildModeMappingContext(false);
	bDragRotateActive = false;
	bEnhancedInputDragRotateActive = false;
	bPollDragRotateActive = false;
	bEnhancedDragStartedWithMouseButton = false;
	bReceivedEnhancedDragAxisThisFrame = false;
	LastExitBuildSessionActionFrame = MAX_uint64;
	LastExitBuildSessionPollFrame = MAX_uint64;
	PendingMoveInput = FVector2D::ZeroVector;
	PendingDragDelta = FVector2D::ZeroVector;
	PendingZoomDelta = 0.f;

	// 2. 还原 PC 状态
	if (PC)
	{
		// Keep the build camera alive until SetViewTarget captures it as the
		// outgoing view. Deactivating GameplayCameras first destroys its context
		// and makes the blend start from the camera actor pivot instead.
		AActor* RestoreTarget = PreviousViewTarget.IsValid() ? PreviousViewTarget.Get() : Cast<AActor>(PC->GetPawn());
		if (RestoreTarget && RestoreTarget->IsA<APlayerController>())
		{
			RestoreTarget = Cast<AActor>(PC->GetPawn());
		}

		if (RestoreTarget)
		{
			FViewTargetTransitionParams TransitionParams;
			TransitionParams.BlendTime = FMath::Max(0.f, ViewTargetBlendTime);
			TransitionParams.BlendFunction = VTBlend_Cubic;
			PC->SetViewTarget(RestoreTarget, TransitionParams);
		}

		if (SessionCameraActor)
		{
			PendingEndingCameraActor = SessionCameraActor;
			TWeakObjectPtr<AHB_BuildCameraActor> CameraToDeactivate = SessionCameraActor;
			TWeakObjectPtr<APlayerController> WeakPC = PC;
			const float DeactivateDelay = FMath::Max(0.0f, ViewTargetBlendTime) + 0.05f;
			if (UWorld* World = GetWorld())
			{
				World->GetTimerManager().ClearTimer(DeactivateCameraTimerHandle);
				World->GetTimerManager().SetTimer(
					DeactivateCameraTimerHandle,
					FTimerDelegate::CreateWeakLambda(this, [this, CameraToDeactivate, WeakPC]()
					{
						DeactivateCameraTimerHandle.Invalidate();
						if (AHB_BuildCameraActor* Camera = CameraToDeactivate.Get())
						{
							Camera->DeactivateForPlayer(WeakPC.Get());
							if (PendingEndingCameraActor.Get() == Camera)
							{
								PendingEndingCameraActor.Reset();
							}
						}
						else
						{
							PendingEndingCameraActor.Reset();
						}
					}),
					DeactivateDelay,
					false);
			}
		}

		// 严格配对引用计数：仅递减本会话递增的那一次 Move/Look 输入锁 (P1-04)
		if (bAppliedInputIgnoreLock)
		{
			PC->SetIgnoreMoveInput(false);
			PC->SetIgnoreLookInput(false);
		}
		if (bSavedIgnoreInputState)
		{
			PC->SetShowMouseCursor(bSavedShowMouseCursor);
			if (!bSavedShowMouseCursor)
			{
				FInputModeGameOnly GameOnlyMode;
				PC->SetInputMode(GameOnlyMode);
			}
		}
	}
	bAppliedInputIgnoreLock = false;
	bSavedIgnoreInputState = false;

	PreviousViewTarget.Reset();

	// 3. 销毁相机 Actor
	if (SessionCameraActor)
	{
		const float DestroyDelay = FMath::Max(0.0f, ViewTargetBlendTime) + 0.1f;
		if (DestroyDelay > KINDA_SMALL_NUMBER)
		{
			SessionCameraActor->SetLifeSpan(DestroyDelay);
		}
		else
		{
			SessionCameraActor->Destroy();
			PendingEndingCameraActor.Reset();
		}
		SessionCameraActor = nullptr;
	}

	// 4. 清空 Undo/Redo 命令栈：每一次会话作为独立的撤销作用域，
	// 退出后下一次进入不可继续 Undo/Redo 上一次会话的命令；同时减轻常驻 GC 压力。
	// 还在飞行中等待权威响应的 PendingCommands 一并丢弃（结果即便回来也找不到对应历史项，
	// HandleAuthorityResult 已自带 None 项防御）。
	CommandHistory.Reset();
	RedoHistory.Reset();
	PendingCommands.Reset();
	PendingPredictedCommandRefs.Reset();

	UE_LOG(LogHomelandBuilder, Log, TEXT("BuildSession ended; command history cleared."));

	// 通知游戏层恢复 Gameplay + UI IMC（在恢复默认 GameOnly 之后广播，若游戏层仍有其他 UI 打开可覆盖 InputMode）。
	OnBuildSessionStateChanged.Broadcast(false);
}

void UHB_BuildModeSubsystem::ForceEndBuildSessionImmediate()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(DeactivateCameraTimerHandle);
	}
	DeactivateCameraTimerHandle.Invalidate();

	APlayerController* PC = GetOwningPlayerController();

	if (AHB_BuildCameraActor* EndingCamera = PendingEndingCameraActor.Get())
	{
		if (PC) EndingCamera->DeactivateForPlayer(PC);
		EndingCamera->Destroy();
	}
	PendingEndingCameraActor.Reset();

	if (bEditPickupActive) CancelEditPickup();
	SetDemolishModeActive(false);

	if (GhostPreviewActor)
	{
		GhostPreviewActor->ClearAttachedChildrenPreview();
		GhostPreviewActor->Destroy();
		GhostPreviewActor = nullptr;
	}
	if (DemolishHighlightComponent)
	{
		DemolishHighlightComponent->DestroyComponent();
		DemolishHighlightComponent = nullptr;
		DemolishHighlightMID = nullptr;
	}
	if (EditHighlightComponent)
	{
		EditHighlightComponent->DestroyComponent();
		EditHighlightComponent = nullptr;
		EditHighlightMID = nullptr;
	}
	EditHoveredObjectId = FPlacedObjectId();
	DemolishHoveredObjectId = FPlacedObjectId();
	bEditPickupActive = false;
	PickupOriginalRecord = FPlacedObjectRecord();
	PickupAttachedChildren.Reset();
	bBuildModeActive = false;
	ActiveAssetDefinition = nullptr;
	bActiveAssetIsCeiling = false;
	bActiveAssetIsWall = false;
	bActiveAssetIsFloor = false;
	CurrentValidation = FBuildPlacementValidationResult();

	const bool bWasSessionActive = bBuildSessionActive;
	if (bWasSessionActive)
	{
		bBuildSessionActive = false;
		RestoreCutawayForCurrentParcel();

		UnbindReplicationComponentEvents();
		ApplyBuildSessionMappingContext(false);
		bDragRotateActive = false;
		bEnhancedInputDragRotateActive = false;
		bPollDragRotateActive = false;
		bEnhancedDragStartedWithMouseButton = false;
		bReceivedEnhancedDragAxisThisFrame = false;
		LastExitBuildSessionActionFrame = MAX_uint64;
		LastExitBuildSessionPollFrame = MAX_uint64;
		PendingMoveInput = FVector2D::ZeroVector;
		PendingDragDelta = FVector2D::ZeroVector;
		PendingZoomDelta = 0.f;

		if (PC)
		{
			AActor* RestoreTarget = PreviousViewTarget.IsValid() ? PreviousViewTarget.Get() : Cast<AActor>(PC->GetPawn());
			if (RestoreTarget && RestoreTarget->IsA<APlayerController>())
			{
				RestoreTarget = Cast<AActor>(PC->GetPawn());
			}
			if (RestoreTarget)
			{
				FViewTargetTransitionParams ImmediateParams;
				ImmediateParams.BlendTime = 0.0f;
				PC->SetViewTarget(RestoreTarget, ImmediateParams);
			}
			if (bAppliedInputIgnoreLock)
			{
				PC->SetIgnoreMoveInput(false);
				PC->SetIgnoreLookInput(false);
			}
			if (bSavedIgnoreInputState)
			{
				PC->SetShowMouseCursor(bSavedShowMouseCursor);
				if (!bSavedShowMouseCursor)
				{
					FInputModeGameOnly GameOnlyMode;
					PC->SetInputMode(GameOnlyMode);
				}
			}
		}
		bAppliedInputIgnoreLock = false;
		bSavedIgnoreInputState = false;

		PreviousViewTarget.Reset();
		CommandHistory.Reset();
		RedoHistory.Reset();
		PendingCommands.Reset();
		PendingPredictedCommandRefs.Reset();
	}

	ApplyBuildModeMappingContext(false);

	if (SessionCameraActor)
	{
		if (PC) SessionCameraActor->DeactivateForPlayer(PC);
		SessionCameraActor->Destroy();
		SessionCameraActor = nullptr;
	}

	if (bWasSessionActive)
	{
		UE_LOG(LogHomelandBuilder, Log, TEXT("BuildSession forcefully ended immediately; command history cleared."));
		OnBuildSessionStateChanged.Broadcast(false);
	}
}

void UHB_BuildModeSubsystem::SetBuildModeBlockedReason(FName Reason, bool bBlocked)
{
	const FName EffectiveReason = Reason.IsNone() ? FName(TEXT("ExternalBlock")) : Reason;
	if (bBlocked)
	{
		BuildModeBlockedReasons.Add(EffectiveReason);
	}
	else
	{
		BuildModeBlockedReasons.Remove(EffectiveReason);
	}
}

bool UHB_BuildModeSubsystem::IsBuildModeBlocked() const
{
	return BuildModeBlockedReasons.Num() > 0;
}

AHB_BuildCameraActor* UHB_BuildModeSubsystem::EnsureSessionCameraActor()
{
	if (IsValid(SessionCameraActor)) return SessionCameraActor;

	UWorld* World = GetWorld();
	if (!World) return nullptr;

	TSubclassOf<AHB_BuildCameraActor> CameraClass = GetCachedBuildCameraActorClass();
	if (!CameraClass) CameraClass = AHB_BuildCameraActor::StaticClass();

	FActorSpawnParameters Params;
	Params.Owner = GetOwningPlayerController();
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	SessionCameraActor = World->SpawnActor<AHB_BuildCameraActor>(CameraClass, FTransform::Identity, Params);
	return SessionCameraActor;
}

void UHB_BuildModeSubsystem::ApplyBuildSessionMappingContext(bool bEnable)
{
	ULocalPlayer* LocalPlayer = GetLocalPlayer();
	if (!LocalPlayer) return;

	UEnhancedInputLocalPlayerSubsystem* InputSubsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(LocalPlayer);
	if (!InputSubsystem) return;

	UInputMappingContext* MappingContext = GetCachedBuildSessionMappingContext();
	if (!MappingContext)
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("BuildSessionMappingContext is not configured, creating transient fallback."));
		MappingContext = NewObject<UInputMappingContext>(this, TEXT("IMC_TransientBuildSessionFallback"));
		BuildSessionMappingContext = MappingContext;
		CachedBuildSessionMappingContext = MappingContext;
		CachedInputAssetPaths[static_cast<int32>(ECachedInputAssetSlot::BuildSessionIMC)] = BuildSessionMappingContext.ToSoftObjectPath();
	}

	EnsureSessionMappingContextDefaults(MappingContext);

	FModifyContextOptions Options;
	Options.bForceImmediately = true;

	if (bEnable)
	{
		InputSubsystem->AddMappingContext(MappingContext, BuildSessionMappingPriority, Options);
		bSessionMappingContextApplied = true;
	}
	else
	{
		InputSubsystem->RemoveMappingContext(MappingContext, Options);
		bSessionMappingContextApplied = false;
	}
}

void UHB_BuildModeSubsystem::EnsureSessionMappingContextDefaults(UInputMappingContext* MappingContext)
{
	if (!MappingContext) return;
	if (MappingContext->GetMappings().Num() > 0) return;

	if (UInputAction* MoveAction = GetMoveCameraInputAction())
	{
		FEnhancedActionKeyMapping& MapW = MappingContext->MapKey(MoveAction, EKeys::W);
		UInputModifierSwizzleAxis* SwizzleW = NewObject<UInputModifierSwizzleAxis>(MappingContext);
		SwizzleW->Order = EInputAxisSwizzle::YXZ;
		MapW.Modifiers.Add(SwizzleW);

		FEnhancedActionKeyMapping& MapS = MappingContext->MapKey(MoveAction, EKeys::S);
		UInputModifierSwizzleAxis* SwizzleS = NewObject<UInputModifierSwizzleAxis>(MappingContext);
		SwizzleS->Order = EInputAxisSwizzle::YXZ;
		MapS.Modifiers.Add(SwizzleS);
		UInputModifierNegate* NegateS = NewObject<UInputModifierNegate>(MappingContext);
		NegateS->bX = false;
		NegateS->bY = true;
		MapS.Modifiers.Add(NegateS);

		MappingContext->MapKey(MoveAction, EKeys::D);

		FEnhancedActionKeyMapping& MapA = MappingContext->MapKey(MoveAction, EKeys::A);
		UInputModifierNegate* NegateA = NewObject<UInputModifierNegate>(MappingContext);
		NegateA->bX = true;
		NegateA->bY = false;
		MapA.Modifiers.Add(NegateA);
	}

	if (UInputAction* RotCWAction = GetRotateCameraCWInputAction())
	{
		MappingContext->MapKey(RotCWAction, EKeys::E);
	}
	if (UInputAction* RotCCWAction = GetRotateCameraCCWInputAction())
	{
		MappingContext->MapKey(RotCCWAction, EKeys::Q);
	}
	if (UInputAction* DragAction = GetBeginDragRotateCameraInputAction())
	{
		MappingContext->MapKey(DragAction, EKeys::MiddleMouseButton);
		MappingContext->MapKey(DragAction, EKeys::RightMouseButton);
	}
	if (UInputAction* DragAxisAction = GetDragRotateAxisInputAction())
	{
		MappingContext->MapKey(DragAxisAction, EKeys::Mouse2D);
	}
	if (UInputAction* ZoomAction = GetZoomCameraInputAction())
	{
		MappingContext->MapKey(ZoomAction, EKeys::MouseWheelAxis);
	}
	if (UInputAction* ExitAction = GetExitBuildSessionInputAction())
	{
		MappingContext->MapKey(ExitAction, EKeys::Escape);
	}
}

bool UHB_BuildModeSubsystem::ResolveBuildBounds(FBox& OutBounds) const
{
	if (!ParcelActorContext)
	{
		return false;
	}

	const FBox WorldBounds = ParcelActorContext->GetParcelWorldBounds();
	if (!WorldBounds.IsValid)
	{
		return false;
	}

	// XY 加 Padding，Z 用 Settings 的绝对范围（独立于 Parcel 高度）。
	const FVector PaddingXY(CameraXYPadding, CameraXYPadding, 0.f);
	OutBounds.Min = FVector(WorldBounds.Min.X - PaddingXY.X, WorldBounds.Min.Y - PaddingXY.Y, CameraZMin);
	OutBounds.Max = FVector(WorldBounds.Max.X + PaddingXY.X, WorldBounds.Max.Y + PaddingXY.Y, CameraZMax);
	OutBounds.IsValid = true;
	return true;
}

FVector UHB_BuildModeSubsystem::ClampPivotToBounds(const FVector& InLocation) const
{
	FBox Bounds(ForceInit);
	if (!ResolveBuildBounds(Bounds))
	{
		return InLocation;
	}

	return FVector(
		FMath::Clamp(InLocation.X, Bounds.Min.X, Bounds.Max.X),
		FMath::Clamp(InLocation.Y, Bounds.Min.Y, Bounds.Max.Y),
		FMath::Clamp(InLocation.Z, Bounds.Min.Z, Bounds.Max.Z));
}

FVector UHB_BuildModeSubsystem::ResolveDefaultPivotLocation() const
{
	if (ParcelActorContext)
	{
		const FBox WorldBounds = ParcelActorContext->GetParcelWorldBounds();
		if (WorldBounds.IsValid)
		{
			const FVector Center = WorldBounds.GetCenter();
			return FVector(Center.X, Center.Y, CameraInitialZ);
		}
		return FVector(ParcelActorContext->GetActorLocation().X, ParcelActorContext->GetActorLocation().Y, CameraInitialZ);
	}

	if (APlayerController* PC = GetOwningPlayerController())
	{
		if (APawn* Pawn = PC->GetPawn())
		{
			const FVector Loc = Pawn->GetActorLocation();
			return FVector(Loc.X, Loc.Y, CameraInitialZ);
		}
	}

	return FVector(0.f, 0.f, CameraInitialZ);
}

void UHB_BuildModeSubsystem::TickBuildCamera(float DeltaTime)
{
	if (!SessionCameraActor || DeltaTime <= 0.f) return;

	APlayerController* PC = GetOwningPlayerController();

	// 实时输入轮询兜底（在 EnhancedInput 尚未就绪或焦点脱离时，确保 WASD / 鼠标拖拽依然响应）
	if (PC)
	{
		if (PendingMoveInput.IsNearlyZero())
		{
			float MoveY = 0.f;
			float MoveX = 0.f;
			if (PC->IsInputKeyDown(EKeys::W)) MoveY += 1.f;
			if (PC->IsInputKeyDown(EKeys::S)) MoveY -= 1.f;
			if (PC->IsInputKeyDown(EKeys::D)) MoveX += 1.f;
			if (PC->IsInputKeyDown(EKeys::A)) MoveX -= 1.f;
			PendingMoveInput = FVector2D(MoveX, MoveY);
		}

		const bool bMiddleDown = PC->IsInputKeyDown(EKeys::MiddleMouseButton);
		const bool bRightDown = PC->IsInputKeyDown(EKeys::RightMouseButton) && !ActiveAssetDefinition && !bEditPickupActive;
		if (bMiddleDown || bRightDown)
		{
			if (!bEnhancedInputDragRotateActive)
			{
				bPollDragRotateActive = true;
			}
			// 避免与 EnhancedInput HandleDragRotateAxis 同帧双倍叠加旋转 (P1-04)
			if (!bReceivedEnhancedDragAxisThisFrame)
			{
				float MouseX = 0.f;
				float MouseY = 0.f;
				PC->GetInputMouseDelta(MouseX, MouseY);
				if (!FMath::IsNearlyZero(MouseX))
				{
					PendingDragDelta.X += MouseX;
				}
			}
		}
		else
		{
			const bool bMouseReleasedWhileMouseDrag = bEnhancedInputDragRotateActive
				&& bEnhancedDragStartedWithMouseButton
				&& !PC->IsInputKeyDown(EKeys::RightMouseButton);
			if (bPollDragRotateActive || bMouseReleasedWhileMouseDrag)
			{
				bPollDragRotateActive = false;
				if (bMouseReleasedWhileMouseDrag)
				{
					bEnhancedInputDragRotateActive = false;
					bEnhancedDragStartedWithMouseButton = false;
				}
				PendingDragDelta = FVector2D::ZeroVector;
				SessionTargetYaw = SessionCurrentYaw;
			}
		}
		bDragRotateActive = bEnhancedInputDragRotateActive || bPollDragRotateActive;
		bReceivedEnhancedDragAxisThisFrame = false;

		// 兜底轮询 Escape：若本帧 EnhancedInput ExitBuildSessionAction 已触发则跳过，防止单次按键双触发踢出会话 (P1-04)
		if (LastExitBuildSessionActionFrame != GFrameCounter && PC->WasInputKeyJustPressed(EKeys::Escape))
		{
			LastExitBuildSessionPollFrame = GFrameCounter;
			HandleExitBuildSession();
			if (!bBuildSessionActive || !SessionCameraActor) return;
		}
	}

	// 1. 旋转：拖拽优先于 Q/E 吸附插值。
	if (bDragRotateActive)
	{
		// 鼠标 X 方向 -> Yaw 增量。CCW 为负、CW 为正（取决于资产 Modifier 配置）。
		const float YawDelta = PendingDragDelta.X * CameraDragRotateSensitivity;
		SessionCurrentYaw += YawDelta;
		SessionTargetYaw = SessionCurrentYaw; // 同步，让下次 Q/E 从当前真实角度起算
		PendingDragDelta = FVector2D::ZeroVector;
	}
	else if (!FMath::IsNearlyEqual(SessionCurrentYaw, SessionTargetYaw, 0.05f))
	{
		const float Diff = FMath::UnwindDegrees(SessionTargetYaw - SessionCurrentYaw);
		const float MaxStep = CameraSnapInterpSpeedDegPerSec * DeltaTime;
		if (FMath::Abs(Diff) <= MaxStep || CameraSnapInterpSpeedDegPerSec <= 0.f)
		{
			SessionCurrentYaw = SessionTargetYaw;
		}
		else
		{
			SessionCurrentYaw += FMath::Sign(Diff) * MaxStep;
		}
	}

	const FHB_FeatureConfig& ActiveConfig = UHB_DeveloperSettings::GetActiveConfig(this);

	// 2. 平移：以当前 Yaw 为屏幕参考的 WASD 平移
	if (!PendingMoveInput.IsNearlyZero())
	{
		const FRotator YawRot(0.f, SessionCurrentYaw, 0.f);
		const FVector Forward = YawRot.RotateVector(FVector::ForwardVector);
		const FVector Right = YawRot.RotateVector(FVector::RightVector);
		const float EffectiveMoveSpeed = CameraMoveSpeed * FMath::Max(0.1f, ActiveConfig.SessionAndPresentation.GlobalCameraMoveSpeedScale);
		SessionPivotLocation += (Forward * PendingMoveInput.Y + Right * PendingMoveInput.X) * EffectiveMoveSpeed * DeltaTime;
	}
	PendingMoveInput = FVector2D::ZeroVector;

	// 3. 缩放
	if (!FMath::IsNearlyZero(PendingZoomDelta))
	{
		// 正值（滚轮上推）= 拉近 = 减少 ArmLength
		const float EffectiveZoomStep = CameraZoomStep * FMath::Max(0.1f, ActiveConfig.SessionAndPresentation.GlobalCameraZoomStepScale);
		SessionArmLength = FMath::Clamp(SessionArmLength - PendingZoomDelta * EffectiveZoomStep, CameraArmLengthMin, CameraArmLengthMax);
		PendingZoomDelta = 0.f;
	}

	// 4. Clamp + Apply 到相机
	SessionPivotLocation = ClampPivotToBounds(SessionPivotLocation);
	SessionCameraActor->SetPivotLocation(SessionPivotLocation);
	SessionCameraActor->SetPivotYaw(SessionCurrentYaw);
	SessionCameraActor->SetArmLength(SessionArmLength);

	UpdateCeilingCutaway();
}

// =====================================================================================================
// Build Session 输入处理
// =====================================================================================================

void UHB_BuildModeSubsystem::HandleMoveCamera(const FInputActionValue& Value)
{
	if (!bBuildSessionActive) return;
	PendingMoveInput = Value.Get<FVector2D>();
}

void UHB_BuildModeSubsystem::HandleRotateCameraCW()
{
	if (!bBuildSessionActive) return;
	const float Eps = 0.5f;
	SessionTargetYaw = FMath::CeilToFloat((SessionCurrentYaw + Eps) / 90.f) * 90.f;
}

void UHB_BuildModeSubsystem::HandleRotateCameraCCW()
{
	if (!bBuildSessionActive) return;
	const float Eps = 0.5f;
	SessionTargetYaw = FMath::FloorToFloat((SessionCurrentYaw - Eps) / 90.f) * 90.f;
}

void UHB_BuildModeSubsystem::HandleBeginDragRotate()
{
	if (!bBuildSessionActive) return;
	bEnhancedInputDragRotateActive = true;
	bDragRotateActive = true;
	if (APlayerController* PC = GetOwningPlayerController())
	{
		bEnhancedDragStartedWithMouseButton = PC->IsInputKeyDown(EKeys::MiddleMouseButton) || PC->IsInputKeyDown(EKeys::RightMouseButton);
	}
	else
	{
		bEnhancedDragStartedWithMouseButton = false;
	}
	PendingDragDelta = FVector2D::ZeroVector;
}

void UHB_BuildModeSubsystem::HandleEndDragRotate()
{
	bEnhancedInputDragRotateActive = false;
	bEnhancedDragStartedWithMouseButton = false;
	bDragRotateActive = bPollDragRotateActive;
	if (!bDragRotateActive)
	{
		PendingDragDelta = FVector2D::ZeroVector;
		// 拖拽结束后，把 Target 重置为当前真实角度，便于下次 Q/E 重新计算 90° 吸附目标。
		SessionTargetYaw = SessionCurrentYaw;
	}
}

void UHB_BuildModeSubsystem::HandleDragRotateAxis(const FInputActionValue& Value)
{
	if (!bBuildSessionActive || !bDragRotateActive) return;
	PendingDragDelta += Value.Get<FVector2D>();
	bReceivedEnhancedDragAxisThisFrame = true;
}

void UHB_BuildModeSubsystem::HandleZoomCamera(const FInputActionValue& Value)
{
	if (!bBuildSessionActive) return;
	PendingZoomDelta += Value.Get<float>();
}

void UHB_BuildModeSubsystem::HandleExitBuildSessionInput()
{
	if (!bBuildSessionActive) return;
	if (LastExitBuildSessionPollFrame == GFrameCounter) return;
	LastExitBuildSessionActionFrame = GFrameCounter;
	HandleExitBuildSession();
}

void UHB_BuildModeSubsystem::HandleExitBuildSession()
{
	if (!bBuildSessionActive) return;

	if (bEditPickupActive)
	{
		CancelEditPickup();
		return;
	}

	if (ActiveAssetDefinition)
	{
		SetActiveAssetDefinition(nullptr);
		if (GhostPreviewActor)
		{
			GhostPreviewActor->SetActorHiddenInGame(true);
		}
		bBuildModeActive = false;
		CurrentValidation = FBuildPlacementValidationResult();
		return;
	}

	StopBuildMode(); // 联动清空 ActiveAsset + EndBuildSession
}

// =====================================================================================================
// Edit Hover / Pickup（无资产空闲时的拾起式编辑）实现
// =====================================================================================================

void UHB_BuildModeSubsystem::ClearEditHover()
{
	EditHoveredObjectId = FPlacedObjectId();
	if (EditHighlightComponent)
	{
		EditHighlightComponent->SetOverlayMaterial(nullptr);
		EditHighlightComponent->SetStaticMesh(nullptr);
		EditHighlightComponent->SetHiddenInGame(true);
		EditHighlightComponent->SetVisibility(false, true);
	}
}

bool UHB_BuildModeSubsystem::UpdateEditHoverFromCursor()
{
	const FHB_FeatureConfig& ActiveConfig = UHB_DeveloperSettings::GetActiveConfig(this);
	if (!ActiveConfig.BuildEditing.bEnablePickupAndMove)
	{
		ClearEditHover();
		return false;
	}

	// 编辑悬停只在“会话激活 + 无 ActiveAsset + 非拆除模式 + 非拾起中”时运行。
	if (!bBuildSessionActive || ActiveAssetDefinition || bDemolishModeActive || bEditPickupActive)
	{
		ClearEditHover();
		return false;
	}

	if (PredictedLayoutState.PlacedObjects.Num() == 0)
	{
		ClearEditHover();
		return false;
	}

	APlayerController* PlayerController = GetOwningPlayerController();
	UWorld* World = GetWorld();
	if (!PlayerController || !World)
	{
		ClearEditHover();
		return false;
	}

	FVector MouseWorldOrigin = FVector::ZeroVector;
	FVector MouseWorldDirection = FVector::ForwardVector;
	if (!PlayerController->DeprojectMousePositionToWorld(MouseWorldOrigin, MouseWorldDirection))
	{
		ClearEditHover();
		return false;
	}

	const float EffectiveTraceDistance = PreviewTraceDistance * FMath::Max(0.1f, ActiveConfig.SessionAndPresentation.GlobalPreviewTraceDistanceScale);
	const FVector TraceStart = MouseWorldOrigin;
	const FVector TraceEnd = TraceStart + (MouseWorldDirection * EffectiveTraceDistance);
	FCollisionQueryParams TraceParams(TEXT("HomelandBuilderEditHoverTrace"), false);
	if (PlayerController->GetPawn()) TraceParams.AddIgnoredActor(PlayerController->GetPawn());
	if (IsValid(EditHighlightComponent)) TraceParams.AddIgnoredComponent(static_cast<const UPrimitiveComponent*>(EditHighlightComponent.Get()));

	FHitResult HitResult;
	if (!World->LineTraceSingleByChannel(HitResult, TraceStart, TraceEnd, ECC_Visibility, TraceParams))
	{
		ClearEditHover();
		return false;
	}

	FPlacedObjectId TargetObjectId;
	bool bFoundTarget = false;
	if (AHB_PlacedActorBase* HitActor = Cast<AHB_PlacedActorBase>(HitResult.GetActor()))
	{
		TargetObjectId = FPlacedObjectId(HitActor->GetPlacedObjectId());
		bFoundTarget = TargetObjectId.IsValid();
	}
	else if (AParcelRuntimeActor* Parcel = Cast<AParcelRuntimeActor>(HitResult.GetActor()))
	{
		if (UHB_InstancedLayoutRendererComponent* InstRenderer = Parcel->GetInstancedLayoutRenderer())
		{
			FGuid FoundGuid;
			if (InstRenderer->FindGuidByInstance(HitResult.GetComponent(), HitResult.Item, FoundGuid))
			{
				TargetObjectId = FPlacedObjectId(FoundGuid);
				bFoundTarget = TargetObjectId.IsValid();
			}
		}
	}

	const float EffectiveEditDist = (EditHoverMaxDistance > 0.f ? EditHoverMaxDistance : 50.f) * FMath::Max(0.1f, ActiveConfig.BuildEditing.GlobalDemolishDistanceScale);
	if (!bFoundTarget && !FindClosestPlacedObjectInLayout(PredictedLayoutState, HitResult.ImpactPoint, EffectiveEditDist, TargetObjectId))
	{
		ClearEditHover();
		return false;
	}

	const FPlacedObjectRecord* TargetRecord = PredictedLayoutState.Find(TargetObjectId);
	if (!TargetRecord)
	{
		ClearEditHover();
		return false;
	}

	const bool bTargetChanged = EditHoveredObjectId.Value != TargetObjectId.Value;
	EditHoveredObjectId = TargetObjectId;
	if (bTargetChanged || !EditHighlightComponent || !EditHighlightComponent->GetStaticMesh())
	{
		RefreshEditHighlight(TargetRecord);
	}
	else
	{
		const FTransform VisualTransform = GetPlacedObjectVisualTransform(*TargetRecord);
		EditHighlightComponent->SetWorldTransform(VisualTransform, false, nullptr, ETeleportType::TeleportPhysics);
		EditHighlightComponent->SetHiddenInGame(false);
		EditHighlightComponent->SetVisibility(true, true);
	}

	return true;
}

UStaticMeshComponent* UHB_BuildModeSubsystem::EnsureEditHighlightComponent()
{
	if (EditHighlightComponent)
	{
		return EditHighlightComponent;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return nullptr;
	}

	AActor* OwnerActor = ParcelActorContext.Get();
	if (!OwnerActor)
	{
		OwnerActor = GetOwningPlayerController();
	}
	if (!OwnerActor)
	{
		return nullptr;
	}

	EditHighlightComponent = NewObject<UStaticMeshComponent>(OwnerActor, TEXT("HB_EditHighlightComponent"));
	if (!EditHighlightComponent)
	{
		return nullptr;
	}

	if (USceneComponent* RootComponent = OwnerActor->GetRootComponent())
	{
		EditHighlightComponent->SetupAttachment(RootComponent);
	}
	EditHighlightComponent->SetMobility(EComponentMobility::Movable);
	EditHighlightComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	EditHighlightComponent->SetGenerateOverlapEvents(false);
	EditHighlightComponent->SetCanEverAffectNavigation(false);
	EditHighlightComponent->SetCastShadow(false);
	EditHighlightComponent->SetReceivesDecals(false);
	EditHighlightComponent->SetRenderInMainPass(true);
	EditHighlightComponent->SetHiddenInGame(true);
	EditHighlightComponent->SetVisibility(false);
	OwnerActor->AddInstanceComponent(EditHighlightComponent);
	EditHighlightComponent->RegisterComponent();
	return EditHighlightComponent;
}

void UHB_BuildModeSubsystem::RefreshEditHighlight(const FPlacedObjectRecord* TargetRecord)
{
	if (!TargetRecord || !EditHighlightOverlayMaterial)
	{
		if (EditHighlightComponent)
		{
			EditHighlightComponent->SetOverlayMaterial(nullptr);
			EditHighlightComponent->SetStaticMesh(nullptr);
			EditHighlightComponent->SetHiddenInGame(true);
			EditHighlightComponent->SetVisibility(false, true);
		}
		return;
	}

	UStaticMesh* TargetMesh = ResolvePlacedObjectStaticMesh(*TargetRecord);
	UStaticMeshComponent* HighlightComponent = EnsureEditHighlightComponent();
	if (!TargetMesh || !HighlightComponent)
	{
		if (EditHighlightComponent)
		{
			EditHighlightComponent->SetOverlayMaterial(nullptr);
			EditHighlightComponent->SetStaticMesh(nullptr);
			EditHighlightComponent->SetHiddenInGame(true);
			EditHighlightComponent->SetVisibility(false, true);
		}
		return;
	}

	if (!EditHighlightMID)
	{
		EditHighlightMID = UMaterialInstanceDynamic::Create(EditHighlightOverlayMaterial, this);
	}
	if (EditHighlightMID && !DemolishHighlightColorParameterName.IsNone())
	{
		// 复用 Demolish 同款描边材质 + 同名颜色参数（OutlineColor），仅颜色不同
		EditHighlightMID->SetVectorParameterValue(DemolishHighlightColorParameterName, EditHighlightColor);
	}

	const FTransform VisualTransform = GetPlacedObjectVisualTransform(*TargetRecord);
	HighlightComponent->SetStaticMesh(TargetMesh);
	HighlightComponent->SetWorldTransform(VisualTransform, false, nullptr, ETeleportType::TeleportPhysics);
	HighlightComponent->SetOverlayMaterial(EditHighlightMID ? EditHighlightMID.Get() : EditHighlightOverlayMaterial.Get());
	HighlightComponent->SetHiddenInGame(false);
	HighlightComponent->SetVisibility(true, true);
}

UBuildingAssetDefinition* UHB_BuildModeSubsystem::ResolveAssetDefinitionFromId(const FPrimaryAssetId& InAssetId) const
{
	if (!InAssetId.IsValid()) return nullptr;
	if (ActiveAssetDefinition && ActiveAssetDefinition->GetPrimaryAssetId() == InAssetId) return ActiveAssetDefinition.Get();

	UAssetManager& AssetManager = UAssetManager::Get();
	// 先尝试已加载实例或 AssetRegistry 内存缓存
	if (UObject* LoadedAsset = AssetManager.GetPrimaryAssetObject(InAssetId))
	{
		return Cast<UBuildingAssetDefinition>(LoadedAsset);
	}
	if (UHB_BuildAssetRegistry* Registry = UHB_BuildAssetRegistry::Get(this))
	{
		if (UBuildingAssetDefinition* Cached = const_cast<UBuildingAssetDefinition*>(Registry->FindAssetDefinition(InAssetId))) return Cached;
	}
	// 再走路径同步加载（与 ResolvePlacedObjectStaticMesh 一致）
	const FSoftObjectPath AssetPath = AssetManager.GetPrimaryAssetPath(InAssetId);
	if (!AssetPath.IsValid()) return nullptr;
	return Cast<UBuildingAssetDefinition>(AssetPath.TryLoad());
}

bool UHB_BuildModeSubsystem::TryPickupHoveredObject()
{
	if (!UHB_DeveloperSettings::GetActiveConfig(this).BuildEditing.bEnablePickupAndMove) return false;

	if (!bBuildSessionActive || ActiveAssetDefinition || bDemolishModeActive || bEditPickupActive)
	{
		return false;
	}
	if (!EditHoveredObjectId.Value.IsValid())
	{
		return false;
	}

	const FPlacedObjectRecord* RecordPtr = PredictedLayoutState.Find(EditHoveredObjectId);
	if (!RecordPtr)
	{
		ClearEditHover();
		return false;
	}
	const FPlacedObjectRecord PickedRecord = *RecordPtr;

	UBuildingAssetDefinition* PickedAsset = ResolveAssetDefinitionFromId(PickedRecord.AssetId);
	if (!PickedAsset)
	{
		UE_LOG(LogHomelandBuilder, Warning,
			TEXT("TryPickupHoveredObject: failed to resolve UBuildingAssetDefinition for AssetId=%s. Pickup aborted."),
			*PickedRecord.AssetId.ToString());
		return false;
	}

	// 1) 缓存原始记录并查询附着于该物体的所有子附着物（如桌上的装饰物）
	PickupOriginalRecord = PickedRecord;
	PickupAttachedChildren.Reset();
	bEditPickupActive = true;

	const FTransform ParentWorldTransform(PickedRecord.Transform.Rotation, PickedRecord.Transform.Location, PickedRecord.Transform.Scale3D);

	TArray<FPlacedObjectId> AttachedChildren;
	FindAttachmentsForObject(PickedRecord, AttachedChildren);
	for (const FPlacedObjectId& ChildId : AttachedChildren)
	{
		if (const FPlacedObjectRecord* ChildRecord = PredictedLayoutState.Find(ChildId))
		{
			FHB_PickupChildRecord ChildItem;
			ChildItem.Record = *ChildRecord;
			const FTransform ChildWorldTransform(ChildRecord->Transform.Rotation, ChildRecord->Transform.Location, ChildRecord->Transform.Scale3D);
			ChildItem.RelativeTransform = ChildWorldTransform.GetRelativeTransform(ParentWorldTransform);
			PickupAttachedChildren.Add(ChildItem);
		}
	}

	// 2) 拾起模式：本地从预测布局中移出并隐藏渲染，不向服务端提交任何网络移除命令（P1-1 原子化移动设计，严格保持 Revision 不漂移）
	const int32 SavedRevision = PredictedLayoutState.Revision;
	PredictedLayoutState.RemovePlacedObject(PickedRecord.ObjectId);
	for (const FHB_PickupChildRecord& Child : PickupAttachedChildren)
	{
		PredictedLayoutState.RemovePlacedObject(Child.Record.ObjectId);
	}
	PredictedLayoutState.Revision = SavedRevision;

	if (UHB_LayoutPresentationSubsystem* PresentationSub = UHB_LayoutPresentationSubsystem::Get(this))
	{
		PresentationSub->SetObjectVisibility(PickedRecord.ObjectId, false);
		for (const FHB_PickupChildRecord& Child : PickupAttachedChildren)
		{
			PresentationSub->SetObjectVisibility(Child.Record.ObjectId, false);
		}
	}

	// 3) 切到 Ghost 模式：把 ActiveAsset / VariantBits / Yaw 设到原物体值。
	bBuildModeActive = true;
	SetActiveAssetDefinition(PickedAsset);
	SetPreviewVariantBits(PickedRecord.VariantBits);
	PreviewYawDegrees = static_cast<float>(PickedRecord.Transform.Rotation.Yaw);
	ApplyBuildModeMappingContext(true);

	// 4) 清掉 Edit Hover 视觉残留，让 UpdatePreviewFromCursor 接管渲染，并注入子构件随动预览。
	ClearEditHover();
	if (GhostPreviewActor && PickupAttachedChildren.Num() > 0)
	{
		TArray<FHB_GhostChildPreviewEntry> GhostChildEntries;
		GhostChildEntries.Reserve(PickupAttachedChildren.Num());
		for (const FHB_PickupChildRecord& Child : PickupAttachedChildren)
		{
			FHB_GhostChildPreviewEntry Entry;
			Entry.AssetDefinition = ResolveAssetDefinitionFromId(Child.Record.AssetId);
			Entry.RelativeTransform = Child.RelativeTransform;
			Entry.VariantBits = Child.Record.VariantBits;
			GhostChildEntries.Add(Entry);
		}
		GhostPreviewActor->SetAttachedChildrenPreview(GhostChildEntries);
	}
	ForcePreviewUpdate();

	UE_LOG(LogHomelandBuilder, Log,
		TEXT("Pickup: object=%s asset=%s variantBits=%d yaw=%.1f (attachments=%d)."),
		*PickedRecord.ObjectId.Value.ToString(EGuidFormats::DigitsWithHyphensInBraces),
		*PickedRecord.AssetId.ToString(),
		PickedRecord.VariantBits,
		PreviewYawDegrees,
		PickupAttachedChildren.Num());
	return true;
}

void UHB_BuildModeSubsystem::RestorePickedUpObjectsVisibility()
{
	UHB_LayoutPresentationSubsystem* PresentationSub = UHB_LayoutPresentationSubsystem::Get(this);
	if (!PresentationSub) return;

	if (PickupOriginalRecord.ObjectId.IsValid())
	{
		PresentationSub->SetObjectVisibility(PickupOriginalRecord.ObjectId, true);
	}
	for (const FHB_PickupChildRecord& Child : PickupAttachedChildren)
	{
		if (Child.Record.ObjectId.IsValid())
		{
			PresentationSub->SetObjectVisibility(Child.Record.ObjectId, true);
		}
	}
}

void UHB_BuildModeSubsystem::CancelEditPickup()
{
	if (!bEditPickupActive) return;

	// 还原原物体及所有子附着物到本地预测布局并恢复可见性（P1-1 零 RPC 本地取消，严格保持 Revision 不漂移）
	if (PickupOriginalRecord.ObjectId.IsValid())
	{
		const int32 SavedRevision = PredictedLayoutState.Revision;
		PredictedLayoutState.AddPlacedObject(PickupOriginalRecord);
		for (const FHB_PickupChildRecord& Child : PickupAttachedChildren)
		{
			PredictedLayoutState.AddPlacedObject(Child.Record);
		}
		PredictedLayoutState.Revision = SavedRevision;
	}

	RestorePickedUpObjectsVisibility();

	PickupAttachedChildren.Reset();
	bEditPickupActive = false;
	PickupOriginalRecord = FPlacedObjectRecord();
	SetActiveAssetDefinition(nullptr);
	if (GhostPreviewActor)
	{
		GhostPreviewActor->ClearAttachedChildrenPreview();
		GhostPreviewActor->SetActorHiddenInGame(true);
	}
	bBuildModeActive = false;
	CurrentValidation = FBuildPlacementValidationResult();

	UE_LOG(LogHomelandBuilder, Log, TEXT("Pickup cancelled; restored parent and children locally with zero RPCs."));
}

void UHB_BuildModeSubsystem::ToggleCutaway()
{
	SetCutawayEnabled(!bCutawayEnabled);
}

void UHB_BuildModeSubsystem::SetCutawayEnabled(bool bInEnabled)
{
	if (bCutawayEnabled == bInEnabled) return;
	bCutawayEnabled = bInEnabled;
	UpdateCeilingCutaway();
}

void UHB_BuildModeSubsystem::InvalidateCutawayCache()
{
	LastCutawayPivot = FVector(TNumericLimits<float>::Lowest());
	LastCutawayYaw = -9999.0f;
	LastCutawayParcelId = FParcelId();
	LastCutawayLayoutRevision = INDEX_NONE;
	LastCutawayPlacedCount = INDEX_NONE;
}

void UHB_BuildModeSubsystem::RestoreCutawayForCurrentParcel()
{
	UHB_LayoutPresentationSubsystem* PresentationSub = UHB_LayoutPresentationSubsystem::Get(this);
	if (PresentationSub && IsValid(ParcelActorContext))
	{
		for (const FPlacedObjectRecord& Record : PredictedLayoutState.PlacedObjects)
		{
			AActor* PlacedActor = PresentationSub->FindHandle(Record.ObjectId).SpawnedActor.Get();
			if (!IsValid(PlacedActor)) continue;

			if (AHB_PlacedCeiling* CeilingActor = Cast<AHB_PlacedCeiling>(PlacedActor))
			{
				if (CeilingActor->IsCutawayHidden()) CeilingActor->SetCutawayHidden(false);
			}
			else if (AHB_PlacedWall* WallActor = Cast<AHB_PlacedWall>(PlacedActor))
			{
				if (WallActor->IsCutawayHidden()) WallActor->SetCutawayHidden(false);
			}
		}
	}
	else if (UWorld* World = GetWorld())
	{
		for (TActorIterator<AHB_PlacedCeiling> It(World); It; ++It)
		{
			AHB_PlacedCeiling* CeilingActor = *It;
			if (IsValid(CeilingActor) && CeilingActor->IsCutawayHidden()) CeilingActor->SetCutawayHidden(false);
		}
		for (TActorIterator<AHB_PlacedWall> It(World); It; ++It)
		{
			AHB_PlacedWall* WallActor = *It;
			if (IsValid(WallActor) && WallActor->IsCutawayHidden()) WallActor->SetCutawayHidden(false);
		}
	}

	InvalidateCutawayCache();
}

void UHB_BuildModeSubsystem::UpdateCeilingCutaway()
{
	UWorld* World = GetWorld();
	if (!World) return;

	const bool bEffectiveCutawayEnabled = bCutawayEnabled && UHB_DeveloperSettings::GetActiveConfig(this).SessionAndPresentation.bEnableCeilingCutaway;
	const FParcelId CurrentParcelId = IsValid(ParcelActorContext)
		? ParcelActorContext->GetParcelDefinition().ParcelId
		: PredictedLayoutState.ParcelId;
	const int32 CurrentLayoutRevision = PredictedLayoutState.Revision;
	const int32 CurrentPlacedCount = PredictedLayoutState.PlacedObjects.Num();

	// 若相机机位、朝向、会话/资产状态及地皮 ID/版本号未变，跳过全量遍历以保障高帧率运行 (P2-08)
	const bool bStateUnchanged = FVector::DistSquared(SessionPivotLocation, LastCutawayPivot) < 1.0
		&& FMath::IsNearlyEqual(SessionCurrentYaw, LastCutawayYaw, 0.1f)
		&& (bBuildSessionActive == bLastCutawaySessionActive)
		&& (bEffectiveCutawayEnabled == bLastCutawayEnabled)
		&& (bDemolishModeActive == bLastCutawayDemolishActive)
		&& (ActiveAssetDefinition.Get() == LastCutawayAssetDef.Get())
		&& (CurrentParcelId == LastCutawayParcelId)
		&& (CurrentLayoutRevision == LastCutawayLayoutRevision)
		&& (CurrentPlacedCount == LastCutawayPlacedCount);
	if (bStateUnchanged) return;

	LastCutawayPivot = SessionPivotLocation;
	LastCutawayYaw = SessionCurrentYaw;
	bLastCutawaySessionActive = bBuildSessionActive;
	bLastCutawayEnabled = bEffectiveCutawayEnabled;
	bLastCutawayDemolishActive = bDemolishModeActive;
	LastCutawayAssetDef = ActiveAssetDefinition.Get();
	LastCutawayParcelId = CurrentParcelId;
	LastCutawayLayoutRevision = CurrentLayoutRevision;
	LastCutawayPlacedCount = CurrentPlacedCount;

	const bool bShouldHideCeiling = bBuildSessionActive && bEffectiveCutawayEnabled && !bActiveAssetIsCeiling;
	const bool bShouldCutawayWalls = bBuildSessionActive && bEffectiveCutawayEnabled && !bActiveAssetIsWall;

	const FRotator CamRot(CameraPitchDegrees, SessionCurrentYaw, 0.f);
	const FVector CamForward = CamRot.Vector();
	const FVector CamForward2D = FVector(CamForward.X, CamForward.Y, 0.0).GetSafeNormal();

	// 优先只扫描当前地皮已注册的构件，避免全地图 TActorIterator (P2-4.2)
	UHB_LayoutPresentationSubsystem* PresentationSub = UHB_LayoutPresentationSubsystem::Get(this);
	if (PresentationSub && IsValid(ParcelActorContext))
	{
		for (const FPlacedObjectRecord& Record : PredictedLayoutState.PlacedObjects)
		{
			AActor* PlacedActor = PresentationSub->FindHandle(Record.ObjectId).SpawnedActor.Get();
			if (!PlacedActor) continue;

			if (AHB_PlacedCeiling* CeilingActor = Cast<AHB_PlacedCeiling>(PlacedActor))
			{
				if (CeilingActor->IsCutawayHidden() != bShouldHideCeiling)
				{
					CeilingActor->SetCutawayHidden(bShouldHideCeiling);
				}
			}
			else if (AHB_PlacedWall* WallActor = Cast<AHB_PlacedWall>(PlacedActor))
			{
				bool bHideThisWall = false;
				if (bShouldCutawayWalls)
				{
					const FVector ToWall = WallActor->GetActorLocation() - SessionPivotLocation;
					const double DistAlongView = FVector(ToWall.X, ToWall.Y, 0.0) | CamForward2D;
					const FVector WallNormal = WallActor->GetActorRightVector().GetSafeNormal2D();
					const double Dot = WallNormal | CamForward2D;

					if (DistAlongView < 0.0 && FMath::Abs(Dot) > 0.2)
					{
						bHideThisWall = true;
					}
				}

				if (WallActor->IsCutawayHidden() != bHideThisWall)
				{
					WallActor->SetCutawayHidden(bHideThisWall);
				}
			}
		}
		return;
	}

	// 外部无地皮上下文时的兜底遍历
	for (TActorIterator<AHB_PlacedCeiling> It(World); It; ++It)
	{
		AHB_PlacedCeiling* CeilingActor = *It;
		if (!IsValid(CeilingActor)) continue;
		if (CeilingActor->IsCutawayHidden() != bShouldHideCeiling)
		{
			CeilingActor->SetCutawayHidden(bShouldHideCeiling);
		}
	}

	for (TActorIterator<AHB_PlacedWall> It(World); It; ++It)
	{
		AHB_PlacedWall* WallActor = *It;
		if (!IsValid(WallActor)) continue;

		bool bHideThisWall = false;
		if (bShouldCutawayWalls)
		{
			const FVector ToWall = WallActor->GetActorLocation() - SessionPivotLocation;
			const double DistAlongView = FVector(ToWall.X, ToWall.Y, 0.0) | CamForward2D;
			const FVector WallNormal = WallActor->GetActorRightVector().GetSafeNormal2D();
			const double Dot = WallNormal | CamForward2D;

			if (DistAlongView < 0.0 && FMath::Abs(Dot) > 0.2)
			{
				bHideThisWall = true;
			}
		}

		if (WallActor->IsCutawayHidden() != bHideThisWall)
		{
			WallActor->SetCutawayHidden(bHideThisWall);
		}
	}
}

FTransform UHB_BuildModeSubsystem::GetPlacedObjectVisualTransform(const FPlacedObjectRecord& TargetRecord) const
{
	const FTransform BaseTransform(TargetRecord.Transform.Rotation, TargetRecord.Transform.Location, TargetRecord.Transform.Scale3D);

	if (AParcelRuntimeActor* ParcelActor = ParcelActorContext.Get())
	{
		if (UHB_ActorLayoutRendererComponent* ActorRenderer = ParcelActor->GetActorLayoutRenderer())
		{
			if (AActor* SpawnedActor = ActorRenderer->FindSpawnedActor(TargetRecord.ObjectId.Value))
			{
				if (AHB_PlacedActorBase* PlacedBase = Cast<AHB_PlacedActorBase>(SpawnedActor))
				{
					if (UStaticMeshComponent* RootMesh = PlacedBase->GetRootMeshComponent()) return RootMesh->GetComponentTransform();
				}
				else if (UStaticMeshComponent* SMC = SpawnedActor->FindComponentByClass<UStaticMeshComponent>())
				{
					return SMC->GetComponentTransform();
				}
				return SpawnedActor->GetActorTransform();
			}
		}
	}

	if (const UBuildingAssetDefinition* Def = ResolveAssetDefinitionFromId(TargetRecord.AssetId))
	{
		if (Def->RenderMode == EHB_RenderMode::Actor && !Def->ActorClass.IsNull())
		{
			UClass* ActorClass = Def->ActorClass.Get();
			if (!ActorClass) ActorClass = Def->ActorClass.LoadSynchronous();
			if (ActorClass)
			{
				if (const AActor* CDO = ActorClass->GetDefaultObject<AActor>())
				{
					if (const UStaticMeshComponent* CDOMeshComp = CDO->FindComponentByClass<UStaticMeshComponent>())
					{
						const FTransform CDORelativeTransform(CDOMeshComp->GetRelativeRotation(), CDOMeshComp->GetRelativeLocation(), CDOMeshComp->GetRelativeScale3D());
						return CDORelativeTransform * BaseTransform;
					}
				}
			}
		}
	}

	return BaseTransform;
}

void UHB_BuildModeSubsystem::UpdateSnapAttachmentForMovedObject(
	UHB_SnapRegistry* SnapReg,
	const FPlacedObjectId& ObjectId,
	const FPrimaryAssetId& AssetId,
	const FTransform& TargetTransform)
{
	if (!SnapReg || !ObjectId.IsValid()) return;
	SnapReg->ReleaseAttachment(ObjectId);
	if (const UBuildingAssetDefinition* AssetDef = ResolveAssetDefinitionFromId(AssetId))
	{
		for (UBuildPlacementRuleBase* Rule : AssetDef->PlacementRules)
		{
			if (UHB_Rule_RequireSnap* RequireSnap = Cast<UHB_Rule_RequireSnap>(Rule))
			{
				FHB_SnapSocketHandle SnapHandle;
				FTransform UnusedT;
				const float SnapDistScale = FMath::Max(0.1f, UHB_DeveloperSettings::GetActiveConfig(this).BuildPlacement.GlobalSnapSearchDistanceScale);
				if (SnapReg->FindCompatibleFreeSocket(
					TargetTransform.GetLocation(),
					RequireSnap->AttachDirection,
					RequireSnap->RequiredSocketCategoryTag,
					(RequireSnap->SearchDistance * 1.5f + 50.0f) * SnapDistScale,
					ObjectId,
					SnapHandle, UnusedT))
				{
					SnapReg->OccupySocket(SnapHandle, ObjectId);
					break;
				}
			}
		}
	}
}

