// Copyright Epic Games, Inc. All Rights Reserved.

#include "Actors/HB_PlacedBuildingElements.h"

#include "Components/StaticMeshComponent.h"
#include "Types/HB_Tags.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "Subsystems/HB_SnapRegistry.h"
#include "Subsystems/HB_LayoutPresentationSubsystem.h"

namespace
{
	void ApplyCutawayToActorPrimitives(
		AActor* TargetActor,
		bool bInCutawayHidden,
		TMap<TWeakObjectPtr<UPrimitiveComponent>, ECollisionResponse>& SavedResponses)
	{
		if (!IsValid(TargetActor)) return;

		TInlineComponentArray<UPrimitiveComponent*> PrimComponents(TargetActor);
		for (UPrimitiveComponent* PrimComp : PrimComponents)
		{
			if (!IsValid(PrimComp)) continue;

			if (bInCutawayHidden)
			{
				if (!SavedResponses.Contains(PrimComp))
				{
					SavedResponses.Add(PrimComp, PrimComp->GetCollisionResponseToChannel(ECC_Visibility));
				}
				PrimComp->SetHiddenInGame(true);
				PrimComp->SetCastHiddenShadow(true);
				PrimComp->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);
			}
			else
			{
				PrimComp->SetHiddenInGame(false);
				PrimComp->SetCastHiddenShadow(false);
				ECollisionResponse SavedResp = ECR_Block;
				if (SavedResponses.RemoveAndCopyValue(PrimComp, SavedResp))
				{
					PrimComp->SetCollisionResponseToChannel(ECC_Visibility, SavedResp);
				}
			}
		}
	}

	void RestoreAllSavedCutawayPrimitives(TMap<TWeakObjectPtr<UPrimitiveComponent>, ECollisionResponse>& SavedResponses)
	{
		for (const TPair<TWeakObjectPtr<UPrimitiveComponent>, ECollisionResponse>& Pair : SavedResponses)
		{
			if (UPrimitiveComponent* PrimComp = Pair.Key.Get())
			{
				PrimComp->SetHiddenInGame(false);
				PrimComp->SetCastHiddenShadow(false);
				PrimComp->SetCollisionResponseToChannel(ECC_Visibility, Pair.Value);
			}
		}
		SavedResponses.Reset();
	}

	void CascadeCutawayToDecorAttachments(
		const UWorld* World,
		const FGuid& ProviderId,
		bool bInCutawayHidden,
		TMap<TWeakObjectPtr<UPrimitiveComponent>, ECollisionResponse>& SavedResponses)
	{
		if (!World || !ProviderId.IsValid()) return;
		const UHB_SnapRegistry* SnapReg = World->GetSubsystem<UHB_SnapRegistry>();
		if (!SnapReg) return;

		// 仅级联直接依附在 Surface.Wall / Surface.Ceiling 上的装饰槽，绝不递归隐藏 Socket.Wall / Socket.Ceiling 结构邻居 (P1-19)
		FGameplayTagContainer DecorSurfaceTags;
		DecorSurfaceTags.AddTag(HB_Tags::Surface::Wall);
		DecorSurfaceTags.AddTag(HB_Tags::Surface::Ceiling);

		TArray<FPlacedObjectId> DirectDecorIds;
		SnapReg->GetDirectAttachmentsByCategoryTags(ProviderId, DecorSurfaceTags, DirectDecorIds);
		if (DirectDecorIds.IsEmpty()) return;

		const UHB_LayoutPresentationSubsystem* PresSub = World->GetSubsystem<UHB_LayoutPresentationSubsystem>();
		for (const FPlacedObjectId& ChildId : DirectDecorIds)
		{
			AActor* ChildActor = nullptr;
			if (PresSub)
			{
				const FHB_PresentationHandle Handle = PresSub->FindHandle(ChildId);
				if (Handle.SpawnedActor.IsValid()) ChildActor = Handle.SpawnedActor.Get();
			}
			if (!ChildActor)
			{
				ChildActor = SnapReg->GetProviderOwnerActor(ChildId.Value);
			}
			if (!IsValid(ChildActor)) continue;

			// 双重防护：绝不级联剖切相邻结构件（墙、天花板、地板）
			if (ChildActor->IsA<AHB_PlacedWall>() || ChildActor->IsA<AHB_PlacedCeiling>() || ChildActor->IsA<AHB_PlacedFloor>()) continue;

			ApplyCutawayToActorPrimitives(ChildActor, bInCutawayHidden, SavedResponses);
		}
	}
}

// =====================================================================================================
// 地板 (Floor)
// =====================================================================================================

AHB_PlacedFloor::AHB_PlacedFloor()
{
	PrimaryActorTick.bCanEverTick = false;

	if (RootMeshComponent)
	{
		RootMeshComponent->SetRelativeScale3D(FVector(4.0f, 4.0f, 0.2f));
		RootMeshComponent->SetRelativeLocation(FVector(0.0f, 0.0f, 10.0f));
	}

	SnapProvider = CreateDefaultSubobject<UHB_SnapProviderComponent>(TEXT("SnapProvider"));
	if (SnapProvider)
	{
		// 1. 地面中心槽位（供桌子、花盆等放置）
		FHB_SnapSocket CenterSocket;
		CenterSocket.SocketId = FName(TEXT("Floor_Center"));
		CenterSocket.LocalOffset = FVector(0.0f, 0.0f, 20.0f);
		CenterSocket.CategoryTag = HB_Tags::Surface::Floor;
		CenterSocket.OccupancyPolicy = EHB_SnapOccupancyPolicy::SharedMultiple;
		SnapProvider->Sockets.Add(CenterSocket);

		// 2. 四向墙体插槽（Local -Y 严格指向地板中心 (0,0)，锁定偏航角防叠加旋转）
		auto AddWallSlot = [this](FName Name, const FVector& Offset, const FRotator& Rot)
		{
			FHB_SnapSocket S;
			S.SocketId = Name;
			S.LocalOffset = Offset;
			S.LocalRotation = Rot;
			S.CategoryTag = HB_Tags::Socket::Wall;
			S.OccupancyPolicy = EHB_SnapOccupancyPolicy::SingleExclusive;
			S.bConstrainYaw = true;
			SnapProvider->Sockets.Add(S);
		};

		AddWallSlot(FName(TEXT("Slot_Wall_North")), FVector(0.0f, 190.0f, 20.0f), FRotator(0.0f, 0.0f, 0.0f));
		AddWallSlot(FName(TEXT("Slot_Wall_South")), FVector(0.0f, -190.0f, 20.0f), FRotator(0.0f, 180.0f, 0.0f));
		AddWallSlot(FName(TEXT("Slot_Wall_East")),  FVector(190.0f, 0.0f, 20.0f),  FRotator(0.0f, -90.0f, 0.0f));
		AddWallSlot(FName(TEXT("Slot_Wall_West")),  FVector(-190.0f, 0.0f, 20.0f), FRotator(0.0f, 90.0f, 0.0f));

		// 3. 四边地板无缝平铺插槽
		auto AddFloorEdgeSlot = [this](FName Name, const FVector& Offset)
		{
			FHB_SnapSocket S;
			S.SocketId = Name;
			S.LocalOffset = Offset;
			S.LocalRotation = FRotator::ZeroRotator;
			S.CategoryTag = HB_Tags::Socket::Floor;
			S.OccupancyPolicy = EHB_SnapOccupancyPolicy::SingleExclusive;
			S.bConstrainYaw = true;
			SnapProvider->Sockets.Add(S);
		};

		AddFloorEdgeSlot(FName(TEXT("Slot_Floor_North")), FVector(0.0f, 400.0f, 0.0f));
		AddFloorEdgeSlot(FName(TEXT("Slot_Floor_South")), FVector(0.0f, -400.0f, 0.0f));
		AddFloorEdgeSlot(FName(TEXT("Slot_Floor_East")),  FVector(400.0f, 0.0f, 0.0f));
		AddFloorEdgeSlot(FName(TEXT("Slot_Floor_West")),  FVector(-400.0f, 0.0f, 0.0f));
	}
}

void AHB_PlacedFloor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	if (RootMeshComponent && !RootMeshComponent->GetStaticMesh())
	{
		if (UStaticMesh* CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")))
		{
			RootMeshComponent->SetStaticMesh(CubeMesh);
		}
	}
	if (RootMeshComponent && !RootMeshComponent->GetMaterial(0))
	{
		if (UMaterialInterface* FloorMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/HomelandBuilder/Art/Materials/MI_HB_Bathroom_Floor_Tiles.MI_HB_Bathroom_Floor_Tiles")))
		{
			RootMeshComponent->SetMaterial(0, FloorMat);
		}
	}
}

// =====================================================================================================
// 墙壁 (Wall)
// =====================================================================================================

AHB_PlacedWall::AHB_PlacedWall()
{
	PrimaryActorTick.bCanEverTick = false;

	if (RootMeshComponent)
	{
		RootMeshComponent->SetRelativeScale3D(FVector(4.0f, 0.2f, 3.0f));
		RootMeshComponent->SetRelativeLocation(FVector(0.0f, 0.0f, 150.0f));
	}

	SnapProvider = CreateDefaultSubobject<UHB_SnapProviderComponent>(TEXT("SnapProvider"));
	if (SnapProvider)
	{
		// 1. 前墙面挂载点（法线朝 +Y）
		FHB_SnapSocket FrontSocket;
		FrontSocket.SocketId = FName(TEXT("Wall_Front"));
		FrontSocket.LocalOffset = FVector(0.0f, 15.0f, 150.0f);
		FrontSocket.LocalRotation = FRotator(0.0f, 90.0f, 0.0f);
		FrontSocket.SurfaceNormal = EHB_AttachDirection::East;
		FrontSocket.CategoryTag = HB_Tags::Surface::Wall;
		FrontSocket.OccupancyPolicy = EHB_SnapOccupancyPolicy::SharedMultiple;
		SnapProvider->Sockets.Add(FrontSocket);

		// 2. 后墙面挂载点（法线朝 -Y）
		FHB_SnapSocket BackSocket;
		BackSocket.SocketId = FName(TEXT("Wall_Back"));
		BackSocket.LocalOffset = FVector(0.0f, -15.0f, 150.0f);
		BackSocket.LocalRotation = FRotator(0.0f, -90.0f, 0.0f);
		BackSocket.SurfaceNormal = EHB_AttachDirection::West;
		BackSocket.CategoryTag = HB_Tags::Surface::Wall;
		BackSocket.OccupancyPolicy = EHB_SnapOccupancyPolicy::SharedMultiple;
		SnapProvider->Sockets.Add(BackSocket);

		// 3. 墙顶天花板槽位（向室内 Local -Y 偏移 190cm 使四向墙顶汇聚于房间正中心，0cm 外悬）
		FHB_SnapSocket CeilingSlot;
		CeilingSlot.SocketId = FName(TEXT("Wall_Top_Ceiling"));
		CeilingSlot.LocalOffset = FVector(0.0f, -190.0f, 300.0f);
		CeilingSlot.CategoryTag = HB_Tags::Socket::Ceiling;
		CeilingSlot.OccupancyPolicy = EHB_SnapOccupancyPolicy::SingleExclusive;
		CeilingSlot.bConstrainYaw = true;
		SnapProvider->Sockets.Add(CeilingSlot);

		// 4. 墙体左右端共线拼接槽位
		auto AddWallEndSlot = [this](FName Name, const FVector& Offset)
		{
			FHB_SnapSocket S;
			S.SocketId = Name;
			S.LocalOffset = Offset;
			S.LocalRotation = FRotator::ZeroRotator;
			S.CategoryTag = HB_Tags::Socket::Wall;
			S.OccupancyPolicy = EHB_SnapOccupancyPolicy::SingleExclusive;
			S.bConstrainYaw = true;
			SnapProvider->Sockets.Add(S);
		};

		AddWallEndSlot(FName(TEXT("Wall_End_Left")),  FVector(-400.0f, 0.0f, 0.0f));
		AddWallEndSlot(FName(TEXT("Wall_End_Right")), FVector(400.0f, 0.0f, 0.0f));
	}
}

void AHB_PlacedWall::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	if (RootMeshComponent && !RootMeshComponent->GetStaticMesh())
	{
		if (UStaticMesh* CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")))
		{
			RootMeshComponent->SetStaticMesh(CubeMesh);
		}
	}
	if (RootMeshComponent && !RootMeshComponent->GetMaterial(0))
	{
		if (UMaterialInterface* WallMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/HomelandBuilder/Art/Materials/MI_HB_Solid_Blue.MI_HB_Solid_Blue")))
		{
			RootMeshComponent->SetMaterial(0, WallMat);
		}
	}
}

void AHB_PlacedWall::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (!SavedCutawayVisibilityResponses.IsEmpty())
	{
		RestoreAllSavedCutawayPrimitives(SavedCutawayVisibilityResponses);
	}
	bCutawayHidden = false;
	Super::EndPlay(EndPlayReason);
}

void AHB_PlacedWall::SetCutawayHidden(bool bInCutawayHidden)
{
	bCutawayHidden = bInCutawayHidden;
	if (!bInCutawayHidden)
	{
		RestoreAllSavedCutawayPrimitives(SavedCutawayVisibilityResponses);
	}
	ApplyCutawayToActorPrimitives(this, bInCutawayHidden, SavedCutawayVisibilityResponses);
	CascadeCutawayToDecorAttachments(GetWorld(), GetPlacedObjectId(), bInCutawayHidden, SavedCutawayVisibilityResponses);
}

// =====================================================================================================
// 墙面装饰 (Wall Decor)
// =====================================================================================================

AHB_PlacedWallDecor::AHB_PlacedWallDecor()
{
	PrimaryActorTick.bCanEverTick = false;
	if (RootMeshComponent)
	{
		RootMeshComponent->SetRelativeScale3D(FVector(0.6f, 0.15f, 0.6f));
	}
}

void AHB_PlacedWallDecor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	if (RootMeshComponent && !RootMeshComponent->GetStaticMesh())
	{
		if (UStaticMesh* BoxMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/HomelandBuilder/Art/Meshes/SM_HB_Box.SM_HB_Box")))
		{
			RootMeshComponent->SetStaticMesh(BoxMesh);
		}
	}
}

// =====================================================================================================
// 桌子 (Table)
// =====================================================================================================

AHB_PlacedTable::AHB_PlacedTable()
{
	PrimaryActorTick.bCanEverTick = false;
	if (RootMeshComponent)
	{
		RootMeshComponent->SetRelativeScale3D(FVector(1.0f, 1.0f, 1.0f));
	}

	SnapProvider = CreateDefaultSubobject<UHB_SnapProviderComponent>(TEXT("SnapProvider"));
	if (SnapProvider)
	{
		// 1. 桌面中心摆件槽位 (SM_HB_TableMin 顶面物理高度 Z = 48.4cm，插槽设为 49.0cm 紧贴桌面)
		FHB_SnapSocket TableCenter;
		TableCenter.SocketId = FName(TEXT("Table_Top_Center"));
		TableCenter.LocalOffset = FVector(0.0f, 0.0f, 49.0f);
		TableCenter.CategoryTag = HB_Tags::Surface::Table;
		TableCenter.OccupancyPolicy = EHB_SnapOccupancyPolicy::SingleExclusive;
		SnapProvider->Sockets.Add(TableCenter);

		// 2. 桌面两侧摆件槽位
		FHB_SnapSocket TableLeft;
		TableLeft.SocketId = FName(TEXT("Table_Top_Left"));
		TableLeft.LocalOffset = FVector(-30.0f, 0.0f, 49.0f);
		TableLeft.CategoryTag = HB_Tags::Surface::Table;
		TableLeft.OccupancyPolicy = EHB_SnapOccupancyPolicy::SingleExclusive;
		SnapProvider->Sockets.Add(TableLeft);

		FHB_SnapSocket TableRight;
		TableRight.SocketId = FName(TEXT("Table_Top_Right"));
		TableRight.LocalOffset = FVector(30.0f, 0.0f, 49.0f);
		TableRight.CategoryTag = HB_Tags::Surface::Table;
		TableRight.OccupancyPolicy = EHB_SnapOccupancyPolicy::SingleExclusive;
		SnapProvider->Sockets.Add(TableRight);

		// 3. 座位槽位
		FHB_SnapSocket SeatFront;
		SeatFront.SocketId = FName(TEXT("Table_Seat_Front"));
		SeatFront.LocalOffset = FVector(0.0f, 60.0f, 0.0f);
		SeatFront.LocalRotation = FRotator(0.0f, -90.0f, 0.0f);
		SeatFront.CategoryTag = HB_Tags::Surface::Seat;
		SeatFront.OccupancyPolicy = EHB_SnapOccupancyPolicy::SingleExclusive;
		SnapProvider->Sockets.Add(SeatFront);

		FHB_SnapSocket SeatBack;
		SeatBack.SocketId = FName(TEXT("Table_Seat_Back"));
		SeatBack.LocalOffset = FVector(0.0f, -60.0f, 0.0f);
		SeatBack.LocalRotation = FRotator(0.0f, 90.0f, 0.0f);
		SeatBack.CategoryTag = HB_Tags::Surface::Seat;
		SeatBack.OccupancyPolicy = EHB_SnapOccupancyPolicy::SingleExclusive;
		SnapProvider->Sockets.Add(SeatBack);
	}
}

void AHB_PlacedTable::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	if (RootMeshComponent && !RootMeshComponent->GetStaticMesh())
	{
		if (UStaticMesh* TableMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/HomelandBuilder/Art/Meshes/SM_HB_TableMin.SM_HB_TableMin")))
		{
			RootMeshComponent->SetStaticMesh(TableMesh);
		}
	}
}

// =====================================================================================================
// 桌面装饰 (Table Decor)
// =====================================================================================================

AHB_PlacedTableDecor::AHB_PlacedTableDecor()
{
	PrimaryActorTick.bCanEverTick = false;
	if (RootMeshComponent)
	{
		RootMeshComponent->SetRelativeScale3D(FVector(0.8f, 0.8f, 0.8f));
	}
}

void AHB_PlacedTableDecor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	if (RootMeshComponent && !RootMeshComponent->GetStaticMesh())
	{
		if (UStaticMesh* PotMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/HomelandBuilder/Art/Meshes/SM_HB_FlowerPot_01.SM_HB_FlowerPot_01")))
		{
			RootMeshComponent->SetStaticMesh(PotMesh);
		}
	}
}

// =====================================================================================================
// 天花板 (Ceiling)
// =====================================================================================================

AHB_PlacedCeiling::AHB_PlacedCeiling()
{
	PrimaryActorTick.bCanEverTick = false;

	if (RootMeshComponent)
	{
		RootMeshComponent->SetRelativeScale3D(FVector(4.0f, 4.0f, 0.2f));
		RootMeshComponent->SetRelativeLocation(FVector(0.0f, 0.0f, 10.0f));
	}

	SnapProvider = CreateDefaultSubobject<UHB_SnapProviderComponent>(TEXT("SnapProvider"));
	if (SnapProvider)
	{
		// 1. 底面中央吊灯/吸顶饰品槽位（法线显式朝下 -Z，与 LocalRotation 解耦，P1-11）
		FHB_SnapSocket LampSocket;
		LampSocket.SocketId = FName(TEXT("Ceiling_Lamp_Center"));
		LampSocket.LocalOffset = FVector(0.0f, 0.0f, -10.0f);
		LampSocket.LocalRotation = FRotator(180.0f, 0.0f, 0.0f);
		LampSocket.SurfaceNormal = EHB_AttachDirection::Down;
		LampSocket.CategoryTag = HB_Tags::Surface::Ceiling;
		LampSocket.OccupancyPolicy = EHB_SnapOccupancyPolicy::SingleExclusive;
		SnapProvider->Sockets.Add(LampSocket);

		// 2. 四边天花板拼接扩展槽位（供相邻天花板吸附）
		auto AddCeilingEdgeSlot = [this](FName Name, const FVector& Offset)
		{
			FHB_SnapSocket S;
			S.SocketId = Name;
			S.LocalOffset = Offset;
			S.LocalRotation = FRotator::ZeroRotator;
			S.CategoryTag = HB_Tags::Socket::Ceiling;
			S.OccupancyPolicy = EHB_SnapOccupancyPolicy::SingleExclusive;
			S.bConstrainYaw = true;
			SnapProvider->Sockets.Add(S);
		};

		AddCeilingEdgeSlot(FName(TEXT("Ceiling_Edge_North")), FVector(0.0f, 400.0f, 0.0f));
		AddCeilingEdgeSlot(FName(TEXT("Ceiling_Edge_South")), FVector(0.0f, -400.0f, 0.0f));
		AddCeilingEdgeSlot(FName(TEXT("Ceiling_Edge_East")),  FVector(400.0f, 0.0f, 0.0f));
		AddCeilingEdgeSlot(FName(TEXT("Ceiling_Edge_West")),  FVector(-400.0f, 0.0f, 0.0f));
	}
}

void AHB_PlacedCeiling::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	if (RootMeshComponent && !RootMeshComponent->GetStaticMesh())
	{
		if (UStaticMesh* CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")))
		{
			RootMeshComponent->SetStaticMesh(CubeMesh);
		}
	}
	if (RootMeshComponent && !RootMeshComponent->GetMaterial(0))
	{
		if (UMaterialInterface* CeilingMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/HomelandBuilder/Art/Materials/MI_HB_Grid_WorldAligned.MI_HB_Grid_WorldAligned")))
		{
			RootMeshComponent->SetMaterial(0, CeilingMat);
		}
	}
}

void AHB_PlacedCeiling::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (!SavedCutawayVisibilityResponses.IsEmpty())
	{
		RestoreAllSavedCutawayPrimitives(SavedCutawayVisibilityResponses);
	}
	bCutawayHidden = false;
	Super::EndPlay(EndPlayReason);
}

void AHB_PlacedCeiling::SetCutawayHidden(bool bInCutawayHidden)
{
	bCutawayHidden = bInCutawayHidden;
	if (!bInCutawayHidden)
	{
		RestoreAllSavedCutawayPrimitives(SavedCutawayVisibilityResponses);
	}
	ApplyCutawayToActorPrimitives(this, bInCutawayHidden, SavedCutawayVisibilityResponses);
	CascadeCutawayToDecorAttachments(GetWorld(), GetPlacedObjectId(), bInCutawayHidden, SavedCutawayVisibilityResponses);
}

// =====================================================================================================
// 天花板装饰 (Ceiling Decor)
// =====================================================================================================

AHB_PlacedCeilingDecor::AHB_PlacedCeilingDecor()
{
	PrimaryActorTick.bCanEverTick = false;

	if (RootMeshComponent)
	{
		RootMeshComponent->SetRelativeScale3D(FVector(0.5f, 0.5f, 0.5f));
		RootMeshComponent->SetRelativeRotation(FRotator(180.0f, 0.0f, 0.0f));
	}
}

void AHB_PlacedCeilingDecor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	if (RootMeshComponent && !RootMeshComponent->GetStaticMesh())
	{
		if (UStaticMesh* ConeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cone.Cone")))
		{
			RootMeshComponent->SetStaticMesh(ConeMesh);
		}
	}
}
