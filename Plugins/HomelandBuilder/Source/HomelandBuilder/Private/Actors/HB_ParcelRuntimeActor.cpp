// Copyright Epic Games, Inc. All Rights Reserved.

#include "Actors/HB_ParcelRuntimeActor.h"

#include "Components/BoxComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/StaticMesh.h"
#include "HomelandBuilderLog.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Components/HB_BuildReplicationComponent.h"
#include "Net/UnrealNetwork.h"
#include "Components/HB_ActorLayoutRendererComponent.h"
#include "Components/HB_InstancedLayoutRendererComponent.h"
#include "Subsystems/HB_BuildAuthorityService.h"
#include "Subsystems/HB_LayoutPresentationSubsystem.h"
#include "Subsystems/HB_ParcelRegistry.h"
#include "Subsystems/HB_SnapRegistry.h"

namespace
{
	FBox2D ComputeBoundary2D(const FParcelBoundaryPolygon& Boundary)
	{
		bool bHasPoint = false;
		FVector2D Min(0.f, 0.f);
		FVector2D Max(0.f, 0.f);

		for (const FParcelBoundaryPoint& Point : Boundary.Points)
		{
			if (!bHasPoint)
			{
				Min = Max = Point.Position;
				bHasPoint = true;
				continue;
			}

			Min.X = FMath::Min(Min.X, Point.Position.X);
			Min.Y = FMath::Min(Min.Y, Point.Position.Y);
			Max.X = FMath::Max(Max.X, Point.Position.X);
			Max.Y = FMath::Max(Max.Y, Point.Position.Y);
		}

		return bHasPoint ? FBox2D(Min, Max) : FBox2D();
	}

	bool IsAxisAlignedRectangleBoundary(const FParcelBoundaryPolygon& Boundary, const FBox2D& Boundary2D)
	{
		if (!Boundary.bClosed || Boundary.Points.Num() != 4 || !Boundary2D.bIsValid) return false;

		const FVector2D Extent = Boundary2D.GetExtent();
		if (Extent.X <= 1.0f || Extent.Y <= 1.0f) return false;

		constexpr double CornerTol = 1.0;
		auto MatchesMinOrMax = [CornerTol](double Val, double MinVal, double MaxVal) -> bool
		{
			return FMath::Abs(Val - MinVal) <= CornerTol || FMath::Abs(Val - MaxVal) <= CornerTol;
		};

		for (int32 Index = 0; Index < 4; ++Index)
		{
			const FVector2D& Point = Boundary.Points[Index].Position;
			if (!MatchesMinOrMax(Point.X, Boundary2D.Min.X, Boundary2D.Max.X) ||
				!MatchesMinOrMax(Point.Y, Boundary2D.Min.Y, Boundary2D.Max.Y))
			{
				return false;
			}

			const FVector2D& NextPoint = Boundary.Points[(Index + 1) % 4].Position;
			const double DeltaX = FMath::Abs(NextPoint.X - Point.X);
			const double DeltaY = FMath::Abs(NextPoint.Y - Point.Y);
			const bool bHorizontal = (DeltaY <= CornerTol) && (DeltaX > CornerTol);
			const bool bVertical = (DeltaX <= CornerTol) && (DeltaY > CornerTol);
			if (bHorizontal == bVertical) return false;

			const FVector2D& PrevPoint = Boundary.Points[(Index + 3) % 4].Position;
			const bool bPrevHorizontal = FMath::Abs(Point.X - PrevPoint.X) > CornerTol;
			if (bHorizontal == bPrevHorizontal) return false;
		}

		return true;
	}
}

AParcelRuntimeActor::AParcelRuntimeActor()
{
	bReplicates = true;
	bAlwaysRelevant = true;
	SetNetUpdateFrequency(5.f);
	SetMinNetUpdateFrequency(1.f);

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	BoundaryComponent = CreateDefaultSubobject<UBoxComponent>(TEXT("BoundaryComponent"));
	BoundaryComponent->SetupAttachment(SceneRoot);
	BoundaryComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	BoundaryComponent->SetHiddenInGame(false);

	MarkerComponent = CreateDefaultSubobject<UTextRenderComponent>(TEXT("MarkerComponent"));
	MarkerComponent->SetupAttachment(SceneRoot);
	MarkerComponent->SetHorizontalAlignment(EHorizTextAligment::EHTA_Center);
	MarkerComponent->SetVerticalAlignment(EVerticalTextAligment::EVRTA_TextCenter);
	MarkerComponent->SetWorldSize(32.f);
	MarkerComponent->SetText(FText::FromString(TEXT("Parcel")));
	MarkerComponent->SetHiddenInGame(false);

	BuildReplicationComponent = CreateDefaultSubobject<UHB_BuildReplicationComponent>(TEXT("BuildReplicationComponent"));
	InstancedLayoutRenderer = CreateDefaultSubobject<UHB_InstancedLayoutRendererComponent>(TEXT("InstancedLayoutRenderer"));
	ActorLayoutRenderer = CreateDefaultSubobject<UHB_ActorLayoutRendererComponent>(TEXT("ActorLayoutRenderer"));
}

void AParcelRuntimeActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

#if WITH_EDITOR
	// 编辑器兜底：ParcelId 默认空 GUID 时自动生成并标脏（随关卡保存）。
	// 运行时不动，避免多人不同步 — 关卡 .umap 序列化保证服务端 / 客户端一致。
	if (GIsEditor && !FApp::IsGame() && !ParcelDefinition.ParcelId.Value.IsValid())
	{
		ParcelDefinition.ParcelId.Value = FGuid::NewGuid();
		Modify();
		MarkPackageDirty();
	}
#endif

	RefreshParcelVisualization();
}

void AParcelRuntimeActor::BeginPlay()
{
	Super::BeginPlay();

	if (!ParcelDefinition.ParcelId.Value.IsValid())
	{
		UE_LOG(LogHomelandBuilder, Warning,
			TEXT("HB_ParcelRuntimeActor: '%s' has invalid ParcelId (zero GUID). 在编辑器中重新打开关卡或手动给 ParcelDefinition.ParcelId 生成 GUID 后保存关卡，否则建造系统对该地皮的所有写操作都会失败。"),
			*GetName());
	}

	if (HasAuthority() && ParcelDefinition.BudgetLimit > 0 && RuntimeState.BudgetTotal <= 0)
	{
		RuntimeState.BudgetTotal = ParcelDefinition.BudgetLimit;
		RuntimeState.BudgetRemaining = ParcelDefinition.BudgetLimit;
	}

	RefreshParcelVisualization();

	if (UHB_ParcelRegistry* Registry = UHB_ParcelRegistry::Get(this))
	{
		Registry->RegisterParcel(this);
	}
	else
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("AParcelRuntimeActor '%s' could not access UHB_ParcelRegistry on BeginPlay."), *GetName());
	}

	if (UHB_LayoutPresentationSubsystem* PresentationSub = UHB_LayoutPresentationSubsystem::Get(this))
	{
		PresentationSub->RegisterParcelActor(ParcelDefinition.ParcelId, this);
	}
	LastRegisteredParcelId = ParcelDefinition.ParcelId;

	if (InstancedLayoutRenderer && BuildReplicationComponent)
	{
		InstancedLayoutRenderer->BindToReplicationComponent(BuildReplicationComponent);
	}

	if (ActorLayoutRenderer && BuildReplicationComponent)
	{
		ActorLayoutRenderer->BindToReplicationComponent(BuildReplicationComponent);
	}

	if (HasAuthority() && BuildReplicationComponent)
	{
		const FBuildLayoutState LayoutSnapshot = BuildReplicationComponent->BuildLayoutSnapshot();
		UHB_BuildAuthorityService::RestoreSocketsAndOccupancyForLayout(GetWorld(), LayoutSnapshot.PlacedObjects);
	}
}

void AParcelRuntimeActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// 专服/客户端销毁地皮时统一注销本块地皮内所有对象的 SnapProvider 与占用关系，防止游离幽灵插槽泄漏 (P0-02)
	if (BuildReplicationComponent)
	{
		if (UHB_SnapRegistry* SnapRegistry = UHB_SnapRegistry::Get(this))
		{
			const TArray<FPlacedObjectItem>& Items = BuildReplicationComponent->GetItems();
			if (Items.Num() > 0)
			{
				TArray<FPlacedObjectId> ObjectIds;
				ObjectIds.Reserve(Items.Num());
				for (const FPlacedObjectItem& Item : Items)
				{
					if (Item.InstanceId.IsValid()) ObjectIds.Add(Item.GetObjectId());
				}
				SnapRegistry->UnregisterParcelObjects(ObjectIds);
			}
		}
	}

	if (UHB_ParcelRegistry* Registry = UHB_ParcelRegistry::Get(this))
	{
		Registry->UnregisterParcel(this);
	}

	if (UHB_LayoutPresentationSubsystem* PresentationSub = UHB_LayoutPresentationSubsystem::Get(this))
	{
		if (LastRegisteredParcelId.IsValid())
		{
			PresentationSub->UnregisterParcelActor(LastRegisteredParcelId);
		}
		if (ParcelDefinition.ParcelId.IsValid() && ParcelDefinition.ParcelId != LastRegisteredParcelId)
		{
			PresentationSub->UnregisterParcelActor(ParcelDefinition.ParcelId);
		}
	}
	LastRegisteredParcelId = FParcelId();

	Super::EndPlay(EndPlayReason);
}

#if WITH_EDITOR
void AParcelRuntimeActor::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	RefreshParcelVisualization();
}

void AParcelRuntimeActor::PostDuplicate(EDuplicateMode::Type DuplicateMode)
{
	Super::PostDuplicate(DuplicateMode);

	// 在编辑器中复制粘贴 actor 时，原 ParcelId 会被序列化复制 → 多个实例共享同一个 GUID，多人会出严重 bug。
	// 只对 EDuplicateMode::Normal（用户复制）做处理；World/PIE 等其它模式不动。
	if (DuplicateMode == EDuplicateMode::Normal && GIsEditor && !FApp::IsGame())
	{
		ParcelDefinition.ParcelId.Value = FGuid::NewGuid();
		Modify();
		MarkPackageDirty();
	}
}
#endif

void AParcelRuntimeActor::SetParcelDefinition(const FParcelDefinition& InParcelDefinition)
{
	if (!HasAuthority())
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("SetParcelDefinition: Cannot call on client. Must be called on server."));
		return;
	}

	const FGuid PreviousParcelGuid = ParcelDefinition.ParcelId.Value;
	const int32 PreviousBudgetLimit = ParcelDefinition.BudgetLimit;
	ParcelDefinition = InParcelDefinition;
	if (ParcelDefinition.BudgetLimit != PreviousBudgetLimit)
	{
		if (ParcelDefinition.BudgetLimit <= 0)
		{
			RuntimeState.BudgetTotal = 0;
			RuntimeState.BudgetRemaining = 0;
		}
		else
		{
			const int32 UsedBudget = (RuntimeState.BudgetTotal > 0)
				? FMath::Max(0, RuntimeState.BudgetTotal - RuntimeState.BudgetRemaining)
				: 0;
			RuntimeState.BudgetTotal = ParcelDefinition.BudgetLimit;
			RuntimeState.BudgetRemaining = FMath::Max(0, ParcelDefinition.BudgetLimit - UsedBudget);
		}
	}
	else if (ParcelDefinition.BudgetLimit > 0 && RuntimeState.BudgetTotal <= 0)
	{
		RuntimeState.BudgetTotal = ParcelDefinition.BudgetLimit;
		RuntimeState.BudgetRemaining = ParcelDefinition.BudgetLimit;
	}

	RefreshParcelVisualization();

	if (HasActorBegunPlay() && ParcelDefinition.ParcelId.Value != PreviousParcelGuid)
	{
		if (UHB_ParcelRegistry* Registry = UHB_ParcelRegistry::Get(this))
		{
			// The registry uses ParcelId as key, so re-registering is required when the id changes.
			Registry->UnregisterParcel(this);
			Registry->RegisterParcel(this);
		}

		if (UHB_LayoutPresentationSubsystem* PresentationSub = UHB_LayoutPresentationSubsystem::Get(this))
		{
			if (PreviousParcelGuid.IsValid())
			{
				PresentationSub->UnregisterParcelActor(FParcelId(PreviousParcelGuid));
			}
			if (LastRegisteredParcelId.IsValid() && LastRegisteredParcelId.Value != PreviousParcelGuid)
			{
				PresentationSub->UnregisterParcelActor(LastRegisteredParcelId);
			}
			PresentationSub->RegisterParcelActor(ParcelDefinition.ParcelId, this);
		}
		LastRegisteredParcelId = ParcelDefinition.ParcelId;
	}

	if (HasAuthority()) ForceNetUpdate();
}

FParcelDefinition AParcelRuntimeActor::GetParcelDefinition() const
{
	return ParcelDefinition;
}

void AParcelRuntimeActor::SetRuntimeState(const FParcelRuntimeState& InRuntimeState)
{
	if (!HasAuthority())
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("SetRuntimeState: Cannot call on client. Must be called on server."));
		return;
	}

	RuntimeState = InRuntimeState;
	RefreshParcelVisualization();
	if (HasAuthority()) ForceNetUpdate();
}

FParcelRuntimeState AParcelRuntimeActor::GetRuntimeState() const
{
	return RuntimeState;
}

void AParcelRuntimeActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	// RuntimeState 是地皮的"建造许可 / 预算 / 修订号"等共享状态，所有客户端都需要它做 UI、可编辑判断、Marker 显示。
	DOREPLIFETIME(AParcelRuntimeActor, RuntimeState);
	DOREPLIFETIME(AParcelRuntimeActor, ParcelDefinition);
}

void AParcelRuntimeActor::OnRep_ParcelDefinition()
{
	RefreshParcelVisualization();

	if (HasActorBegunPlay())
	{
		if (UHB_ParcelRegistry* Registry = UHB_ParcelRegistry::Get(this))
		{
			Registry->UnregisterParcel(this);
			Registry->RegisterParcel(this);
		}

		if (UHB_LayoutPresentationSubsystem* PresentationSub = UHB_LayoutPresentationSubsystem::Get(this))
		{
			if (LastRegisteredParcelId.IsValid() && LastRegisteredParcelId != ParcelDefinition.ParcelId)
			{
				PresentationSub->UnregisterParcelActor(LastRegisteredParcelId);
			}
			PresentationSub->RegisterParcelActor(ParcelDefinition.ParcelId, this);
		}

		LastRegisteredParcelId = ParcelDefinition.ParcelId;
	}
}

void AParcelRuntimeActor::OnRep_RuntimeState()
{
	// Marker / Boundary 的可见性和 BudgetTotal、bEditable 都相关，复制到客户端后立刻刷新一次。
	RefreshParcelVisualization();
}

void AParcelRuntimeActor::SetLayoutState(const FBuildLayoutState& InLayoutState)
{
	if (!HasAuthority())
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("AParcelRuntimeActor::SetLayoutState called without authority on '%s'."), *GetName());
		return;
	}

	if (!BuildReplicationComponent)
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("AParcelRuntimeActor '%s' has no BuildReplicationComponent."), *GetName());
		return;
	}

	BuildReplicationComponent->ServerReplaceLayout(InLayoutState);
}

FBuildLayoutState AParcelRuntimeActor::GetLayoutState() const
{
	if (BuildReplicationComponent)
	{
		FBuildLayoutState Snapshot = BuildReplicationComponent->BuildLayoutSnapshot();
		if (!Snapshot.ParcelId.IsValid())
		{
			Snapshot.ParcelId = ParcelDefinition.ParcelId;
		}
		return Snapshot;
	}

	FBuildLayoutState Empty;
	Empty.ParcelId = ParcelDefinition.ParcelId;
	return Empty;
}

FBuildPlacementContext AParcelRuntimeActor::MakePlacementContext() const
{
	FBuildPlacementContext Context;
	Context.ParcelDefinition = ParcelDefinition;
	Context.RuntimeState = RuntimeState;
	Context.ParcelWorldTransform = GetActorTransform();
	return Context;
}

bool AParcelRuntimeActor::IsParcelEditable() const
{
	if (!RuntimeState.bEditable) return false;
	if (ParcelDefinition.bLocked)
	{
		if (ParcelDefinition.LockExpiresAt.GetTicks() <= 0 || FDateTime::UtcNow() < ParcelDefinition.LockExpiresAt)
		{
			return false;
		}
	}
	return true;
}

void AParcelRuntimeActor::RefreshParcelVisualization()
{
	UpdateBoundaryComponent();
	UpdateMarkerComponent();
}

void AParcelRuntimeActor::SetParcelVisualFlags(bool bInShowBoundary, bool bInShowEditableMarker)
{
	bShowBoundary = bInShowBoundary;
	bShowEditableMarker = bInShowEditableMarker;
	RefreshParcelVisualization();
}

FBox AParcelRuntimeActor::GetParcelWorldBounds() const
{
	return BoundaryComponent ? BoundaryComponent->Bounds.GetBox() : FBox(EForceInit::ForceInit);
}

void AParcelRuntimeActor::UpdateBoundaryComponent()
{
	if (!BoundaryComponent) return;

	const FBox2D Boundary2D = ComputeBoundary2D(ParcelDefinition.Boundary);
	if (!Boundary2D.bIsValid)
	{
		BoundaryComponent->SetHiddenInGame(true);
		BoundaryComponent->SetVisibility(false, true);
		BoundaryComponent->SetBoxExtent(FVector::ZeroVector);
		BoundaryComponent->SetRelativeLocation(FVector::ZeroVector);
		UpdateBoundaryEdgeComponents(false);
		return;
	}

	const FVector2D Center = Boundary2D.GetCenter();
	const FVector2D Extent2D = Boundary2D.GetExtent();
	const float HalfHeight = FMath::Max(100.f, MaxBuildHeight * 0.5f);

	BoundaryComponent->SetBoxExtent(FVector(Extent2D.X, Extent2D.Y, HalfHeight));
	BoundaryComponent->SetRelativeLocation(FVector(Center.X, Center.Y, HalfHeight));

	// 非矩形/凹多边形（如 L 型）在运行时隐藏外包 AABB 线框，改用真实多边形边条显示边界，同时保留 BoundaryComponent 包围盒供 GetParcelWorldBounds() 使用。
	const bool bIsAxisAlignedRect = IsAxisAlignedRectangleBoundary(ParcelDefinition.Boundary, Boundary2D);
	const bool bShowBoxWireframe = bShowBoundary && bIsAxisAlignedRect;
	BoundaryComponent->SetHiddenInGame(!bShowBoxWireframe);
	BoundaryComponent->SetVisibility(bShowBoxWireframe, true);

	const bool bShowPolygonEdges = bShowBoundary && !bIsAxisAlignedRect && ParcelDefinition.Boundary.Points.Num() >= 3;
	UpdateBoundaryEdgeComponents(bShowPolygonEdges);
}

void AParcelRuntimeActor::UpdateBoundaryEdgeComponents(bool bShouldShowPolygonEdges)
{
	if (HasAnyFlags(RF_ClassDefaultObject)) return;

	// 专用服务器无需生成纯可视化边界网格与动态材质实例 (P2-14)
	const UWorld* World = GetWorld();
	if (IsRunningDedicatedServer() || (World && World->GetNetMode() == NM_DedicatedServer)) return;

	auto ClearExcessEdges = [this](int32 KeepCount)
	{
		for (int32 Index = KeepCount; Index < BoundaryEdgeComponents.Num(); ++Index)
		{
			if (UStaticMeshComponent* EdgeComp = BoundaryEdgeComponents[Index])
			{
				EdgeComp->SetHiddenInGame(true);
				EdgeComp->SetVisibility(false, true);
				EdgeComp->DestroyComponent();
			}
		}
		if (BoundaryEdgeComponents.Num() > KeepCount)
		{
			BoundaryEdgeComponents.SetNum(KeepCount);
		}
	};

	const int32 PointCount = ParcelDefinition.Boundary.Points.Num();
	if (!bShouldShowPolygonEdges || PointCount < 2)
	{
		ClearExcessEdges(0);
		return;
	}

	UStaticMesh* CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (!CubeMesh)
	{
		ClearExcessEdges(0);
		return;
	}

	if (!BoundaryEdgeMaterial)
	{
		if (UMaterialInterface* BaseMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")))
		{
			BoundaryEdgeMaterial = UMaterialInstanceDynamic::Create(BaseMat, this);
			if (BoundaryEdgeMaterial)
			{
				BoundaryEdgeMaterial->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.95f, 0.22f, 0.06f, 1.0f));
			}
		}
	}

	const int32 EdgeCount = ParcelDefinition.Boundary.bClosed ? PointCount : (PointCount - 1);
	int32 UsedCount = 0;

	constexpr float BeamWidth = 12.0f;
	constexpr float BeamHeight = 30.0f;
	constexpr float BeamCenterZOffset = 20.0f; // 覆盖 Z+5..+35 高度区间，避免与 Z=0 地面 Z-Fight

	for (int32 EdgeIndex = 0; EdgeIndex < EdgeCount; ++EdgeIndex)
	{
		const FParcelBoundaryPoint& PtA = ParcelDefinition.Boundary.Points[EdgeIndex];
		const FParcelBoundaryPoint& PtB = ParcelDefinition.Boundary.Points[(EdgeIndex + 1) % PointCount];
		const FVector PosA(PtA.Position.X, PtA.Position.Y, PtA.Height);
		const FVector PosB(PtB.Position.X, PtB.Position.Y, PtB.Height);
		const FVector Delta = PosB - PosA;
		const float EdgeLength = Delta.Size();
		if (EdgeLength < 1.0f) continue;

		UStaticMeshComponent* EdgeComp = BoundaryEdgeComponents.IsValidIndex(UsedCount) ? BoundaryEdgeComponents[UsedCount].Get() : nullptr;
		if (!IsValid(EdgeComp))
		{
			const FName CompName = MakeUniqueObjectName(this, UStaticMeshComponent::StaticClass(), FName(*FString::Printf(TEXT("BoundaryEdge_%d"), UsedCount)));
			EdgeComp = NewObject<UStaticMeshComponent>(this, CompName, RF_Transient);
			if (!EdgeComp) continue;

			EdgeComp->SetupAttachment(SceneRoot);
			EdgeComp->SetMobility(EComponentMobility::Movable);
			EdgeComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			EdgeComp->SetCollisionProfileName(TEXT("NoCollision"));
			EdgeComp->SetCollisionResponseToAllChannels(ECR_Ignore);
			EdgeComp->SetGenerateOverlapEvents(false);
			EdgeComp->SetCanEverAffectNavigation(false);
			EdgeComp->SetCastShadow(false);
			EdgeComp->SetReceivesDecals(false);

			if (BoundaryEdgeComponents.IsValidIndex(UsedCount))
			{
				BoundaryEdgeComponents[UsedCount] = EdgeComp;
			}
			else
			{
				BoundaryEdgeComponents.Add(EdgeComp);
			}
		}

		const FVector MidPoint = (PosA + PosB) * 0.5f + FVector(0.0f, 0.0f, BeamCenterZOffset);
		EdgeComp->SetStaticMesh(CubeMesh);
		if (BoundaryEdgeMaterial) EdgeComp->SetMaterial(0, BoundaryEdgeMaterial);
		EdgeComp->SetRelativeLocation(MidPoint);
		EdgeComp->SetRelativeRotation(Delta.Rotation());
		EdgeComp->SetRelativeScale3D(FVector((EdgeLength + BeamWidth) / 100.0f, BeamWidth / 100.0f, BeamHeight / 100.0f));
		EdgeComp->SetHiddenInGame(false);
		EdgeComp->SetVisibility(true, true);

		if (GetWorld() && SceneRoot && SceneRoot->IsRegistered() && !EdgeComp->IsRegistered())
		{
			EdgeComp->RegisterComponent();
		}

		++UsedCount;
	}

	ClearExcessEdges(UsedCount);
}

void AParcelRuntimeActor::UpdateMarkerComponent()
{
	if (!MarkerComponent)
	{
		return;
	}

	const bool bShouldShowMarker = bShowEditableMarker && IsParcelEditable();
	MarkerComponent->SetHiddenInGame(!bShouldShowMarker);
	MarkerComponent->SetVisibility(bShouldShowMarker, true);
	MarkerComponent->SetText(
		bShouldShowMarker
			? FText::FromString(TEXT("Editable"))
			: (ParcelDefinition.DisplayName.IsEmpty() ? FText::FromString(TEXT("Parcel")) : ParcelDefinition.DisplayName));
}
