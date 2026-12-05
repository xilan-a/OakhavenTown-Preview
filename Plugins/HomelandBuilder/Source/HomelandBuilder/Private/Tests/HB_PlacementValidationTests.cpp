// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Actors/HB_PlacedBuildingElements.h"
#include "Components/BoxComponent.h"
#include "Components/HB_SnapProviderComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Data/HB_AssetDefinitions.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "Modules/HB_Rule_RequireSnap.h"
#include "Modules/HB_Rule_TerrainSlope.h"
#include "Solvers/HB_PlacementValidation.h"
#include "Subsystems/HB_SnapRegistry.h"
#include "Types/HB_Tags.h"

namespace HB_PlacementValidationTestUtils
{
	static AActor* CreateGroundActor(UWorld* World, bool bWithCourtyardTallWall)
	{
		if (!World) return nullptr;

		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AActor* GroundActor = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, SpawnParams);
		if (!GroundActor) return nullptr;

		UBoxComponent* FloorBox = NewObject<UBoxComponent>(GroundActor, TEXT("GroundBox"));
		GroundActor->SetRootComponent(FloorBox);
		FloorBox->SetBoxExtent(FVector(5000.f, 5000.f, 50.f));
		FloorBox->SetWorldLocation(FVector(0.f, 0.f, -50.f));
		FloorBox->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		FloorBox->SetCollisionObjectType(ECC_WorldStatic);
		FloorBox->SetCollisionResponseToAllChannels(ECR_Block);
		FloorBox->RegisterComponent();
		FloorBox->RecreatePhysicsState();
		FloorBox->UpdateBounds();

		if (bWithCourtyardTallWall)
		{
			UBoxComponent* TallWallBox = NewObject<UBoxComponent>(GroundActor, TEXT("CourtyardTallWallBox"));
			TallWallBox->SetupAttachment(FloorBox);
			TallWallBox->SetBoxExtent(FVector(5000.f, 20.f, 150.f));
			TallWallBox->SetWorldLocation(FVector(0.f, 2500.f, 150.f));
			TallWallBox->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			TallWallBox->SetCollisionObjectType(ECC_WorldStatic);
			TallWallBox->SetCollisionResponseToAllChannels(ECR_Block);
			TallWallBox->RegisterComponent();
			TallWallBox->RecreatePhysicsState();
			TallWallBox->UpdateBounds();
		}

		return GroundActor;
	}

	template <typename TActor>
	static TActor* SpawnAndRegisterPlacedActor(UWorld* World, const FTransform& Transform)
	{
		if (!World) return nullptr;

		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		TActor* Actor = World->SpawnActor<TActor>(TActor::StaticClass(), Transform, SpawnParams);
		if (!Actor) return nullptr;

		Actor->SetPlacedObjectId(FGuid::NewGuid());
		if (UStaticMeshComponent* MeshComp = Actor->GetRootMeshComponent())
		{
			MeshComp->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			MeshComp->SetCollisionResponseToAllChannels(ECR_Block);
			MeshComp->RecreatePhysicsState();
			MeshComp->UpdateBounds();

			if (Actor->template IsA<AHB_PlacedTable>())
			{
				FHitResult ProbeHit;
				const FVector ProbeStart = Transform.GetLocation() + FVector(0.f, 0.f, 100.f);
				const FVector ProbeEnd = Transform.GetLocation() - FVector(0.f, 0.f, 10.f);
				if (!World->LineTraceSingleByChannel(ProbeHit, ProbeStart, ProbeEnd, ECC_WorldStatic) || ProbeHit.GetActor() != Actor)
				{
					if (UStaticMesh* CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")))
					{
						MeshComp->SetStaticMesh(CubeMesh);
						MeshComp->SetRelativeScale3D(FVector(1.0f, 1.0f, 0.484f));
						MeshComp->SetRelativeLocation(FVector(0.0f, 0.0f, 24.2f));
						MeshComp->RecreatePhysicsState();
						MeshComp->UpdateBounds();
					}
				}
			}
		}

		if (UHB_SnapProviderComponent* SnapComp = Actor->template FindComponentByClass<UHB_SnapProviderComponent>())
		{
			SnapComp->RefreshRegistration();
		}

		return Actor;
	}

	static UBuildingAssetDefinition* MakeAssetDef(
		UObject* Outer,
		UClass* ActorClass,
		const FVector& FootprintSize,
		const FGameplayTag& AssetTag = FGameplayTag(),
		UHB_Rule_RequireSnap* SnapRule = nullptr)
	{
		UBuildingAssetDefinition* Def = NewObject<UBuildingAssetDefinition>(Outer);
		Def->ActorClass = ActorClass;
		Def->FootprintSize = FootprintSize;
		if (AssetTag.IsValid()) Def->AssetTags.AddTag(AssetTag);
		if (SnapRule) Def->PlacementRules.Add(SnapRule);
		return Def;
	}

	static FBuildPlacementQuery MakeParcelQuery(
		UWorld* World,
		const FParcelId& ParcelId,
		UBuildingAssetDefinition* Def,
		const FTransform& Transform)
	{
		FParcelBoundaryPolygon Poly;
		Poly.bClosed = true;
		Poly.Points.Add(FParcelBoundaryPoint(FVector2D(-4000.f, -4000.f), 0.f));
		Poly.Points.Add(FParcelBoundaryPoint(FVector2D(4000.f, -4000.f), 0.f));
		Poly.Points.Add(FParcelBoundaryPoint(FVector2D(4000.f, 4000.f), 0.f));
		Poly.Points.Add(FParcelBoundaryPoint(FVector2D(-4000.f, 4000.f), 0.f));

		FBuildPlacementQuery Query;
		Query.World = World;
		Query.AssetDefinition = Def;
		Query.PreviewTransform = Transform;
		Query.PlacementContext.World = World;
		Query.PlacementContext.ParcelWorldTransform = FTransform::Identity;
		Query.PlacementContext.ParcelDefinition.ParcelId = ParcelId;
		Query.PlacementContext.ParcelDefinition.Boundary = Poly;
		Query.PlacementContext.RuntimeState.ParcelId = ParcelId;
		Query.PlacementContext.RuntimeState.bEditable = true;
		Query.PlacementRequest.ParcelId = ParcelId;
		Query.PlacementRequest.ObjectId = FPlacedObjectId(FGuid::NewGuid());
		Query.PlacementRequest.AssetId = Def ? Def->GetPrimaryAssetId() : FPrimaryAssetId();
		Query.PlacementRequest.RequestedTransform.Location = Transform.GetLocation();
		Query.PlacementRequest.RequestedTransform.Rotation = Transform.Rotator();
		Query.PlacementRequest.RequestedTransform.Scale3D = Transform.GetScale3D();
		return Query;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_PlacementValidationMediumFreePlacementTest, "HomelandBuilder.Placement.Validation.MediumAllowsFreePlacementWhenNoSocketRequested", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_PlacementValidationMediumFreePlacementTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UBuildingAssetDefinition* AssetDefinition = NewObject<UBuildingAssetDefinition>();
	TestNotNull(TEXT("AssetDefinition"), AssetDefinition);
	AssetDefinition->AllowedSocketTags.AddTag(HB_Tags::Socket::Floor);

	FParcelDefinition ParcelDefinition;
	ParcelDefinition.ParcelId = FParcelId(FGuid::NewGuid());

	FParcelSocketDefinition SocketDefinition;
	SocketDefinition.SocketName = TEXT("FloorSocket");
	SocketDefinition.SocketTag = HB_Tags::Socket::Floor;
	SocketDefinition.LocalTransform.Location = FVector(1000.f, 1000.f, 0.f);
	ParcelDefinition.Sockets.Add(SocketDefinition);

	FBuildPlacementQuery Query;
	Query.AssetDefinition = AssetDefinition;
	Query.PlacementContext.ParcelDefinition = ParcelDefinition;
	Query.PlacementContext.ParcelWorldTransform = FTransform::Identity;
	Query.PlacementRequest.ParcelId = ParcelDefinition.ParcelId;
	Query.PlacementRequest.SocketSnapTolerance = 100.f;
	Query.PreviewTransform = FTransform::Identity;

	const FBuildValidationStageResult Result = UHB_PlacementValidationLibrary::ValidateMediumPlacement(Query);
	TestTrue(TEXT("Medium validation should allow free placement when no socket is requested"), Result.bPassed);
	TestTrue(TEXT("Medium validation result should be valid"), Result.Result == EBuildValidationResult::Valid);
	return true;
}

// -----------------------------------------------------------------------------
// (a) 四面墙闭合 400x400 房间 + 居中天花板 (0, 0, 320) + 多高度庭院地面支持
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_PlacementValidationClosedRoomAndCeilingTest,
	"HomelandBuilder.Placement.Validation.ClosedFourWallRoomAndCenteredCeiling",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_PlacementValidationClosedRoomAndCeilingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. 校验 AHB_PlacedFloor CDO 四向墙槽 Local -Y 全部严格朝向房间中心 (0,0) 且 bConstrainYaw = true
	const AHB_PlacedFloor* FloorCDO = GetDefault<AHB_PlacedFloor>();
	if (!TestNotNull(TEXT("FloorCDO"), FloorCDO)) return false;
	const UHB_SnapProviderComponent* FloorSnapCDO = FloorCDO->FindComponentByClass<UHB_SnapProviderComponent>();
	if (!TestNotNull(TEXT("FloorSnapCDO"), FloorSnapCDO)) return false;

	const FName WallSlotNames[4] = {
		FName(TEXT("Slot_Wall_North")),
		FName(TEXT("Slot_Wall_South")),
		FName(TEXT("Slot_Wall_East")),
		FName(TEXT("Slot_Wall_West"))
	};
	for (const FName& SlotName : WallSlotNames)
	{
		const FHB_SnapSocket* Found = FloorSnapCDO->Sockets.FindByPredicate([&](const FHB_SnapSocket& S) { return S.SocketId == SlotName; });
		if (!TestNotNull(FString::Printf(TEXT("Floor socket %s exists"), *SlotName.ToString()), Found)) continue;
		TestTrue(FString::Printf(TEXT("Floor socket %s constrains yaw"), *SlotName.ToString()), Found->bConstrainYaw);
		const FVector LocalMinusYInFloor = Found->LocalRotation.Quaternion().RotateVector(FVector(0.f, -1.f, 0.f));
		const FVector ToFloorCenter = (-FVector(Found->LocalOffset.X, Found->LocalOffset.Y, 0.f)).GetSafeNormal();
		TestTrue(FString::Printf(TEXT("Floor socket %s Local -Y points strictly inward"), *SlotName.ToString()),
			FVector::DotProduct(LocalMinusYInFloor, ToFloorCenter) > 0.999f);
	}

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;
	UHB_SnapRegistry* SnapReg = World->GetSubsystem<UHB_SnapRegistry>();
	if (!TestNotNull(TEXT("SnapReg"), SnapReg))
	{
		World->DestroyWorld(false);
		return false;
	}

	AActor* CourtyardGround = HB_PlacementValidationTestUtils::CreateGroundActor(World, /*bWithCourtyardTallWall=*/true);
	TestNotNull(TEXT("CourtyardGround"), CourtyardGround);
	if (CourtyardGround)
	{
		TestTrue(TEXT("Multi-height courtyard ground actor bounds exceed Z=250cm"),
			CourtyardGround->GetComponentsBoundingBox(true).Max.Z >= 250.f);
	}

	const FParcelId ParcelId(FGuid::NewGuid());
	UBuildingAssetDefinition* FloorDef = HB_PlacementValidationTestUtils::MakeAssetDef(
		World, AHB_PlacedFloor::StaticClass(), FVector(400.f, 400.f, 20.f), HB_Tags::Socket::Floor);
	UBuildingAssetDefinition* WallDef = HB_PlacementValidationTestUtils::MakeAssetDef(
		World, AHB_PlacedWall::StaticClass(), FVector(400.f, 20.f, 300.f), HB_Tags::Socket::Wall);

	UHB_Rule_RequireSnap* CeilingSnapRule = NewObject<UHB_Rule_RequireSnap>(World);
	CeilingSnapRule->RequiredSocketCategoryTag = HB_Tags::Socket::Ceiling;
	CeilingSnapRule->AttachDirection = EHB_AttachDirection::Down;
	CeilingSnapRule->SearchDistance = 120.f; // 验证对 Ceiling 自动放宽至 >=350cm
	UBuildingAssetDefinition* CeilingDef = HB_PlacementValidationTestUtils::MakeAssetDef(
		World, AHB_PlacedCeiling::StaticClass(), FVector(400.f, 400.f, 20.f), HB_Tags::Socket::Ceiling, CeilingSnapRule);

	// 2. 多高度庭院平地面 Z=0 允许放地板；高台 Z=50 (Platform_50cm) 仍返回 HeightOutOfBounds
	const FBuildPlacementValidationResult FloorGroundRes = UHB_PlacementValidationLibrary::ValidatePlacement(
		HB_PlacementValidationTestUtils::MakeParcelQuery(World, ParcelId, FloorDef, FTransform::Identity));
	TestTrue(TEXT("Floor at Z=0 on multi-height courtyard ground passes validation"), FloorGroundRes.bCanPlace);

	const FBuildPlacementValidationResult FloorElevatedRes = UHB_PlacementValidationLibrary::ValidatePlacement(
		HB_PlacementValidationTestUtils::MakeParcelQuery(World, ParcelId, FloorDef, FTransform(FRotator::ZeroRotator, FVector(0.f, 0.f, 50.f))));
	TestFalse(TEXT("Floor on Z=50cm elevated platform is rejected"), FloorElevatedRes.bCanPlace);
	TestEqual(TEXT("Floor at Z=50cm returns HeightOutOfBounds"), FloorElevatedRes.FinalResult, EBuildValidationResult::HeightOutOfBounds);

	AHB_PlacedFloor* FloorActor = HB_PlacementValidationTestUtils::SpawnAndRegisterPlacedActor<AHB_PlacedFloor>(World, FTransform::Identity);
	if (!TestNotNull(TEXT("FloorActor"), FloorActor))
	{
		World->DestroyWorld(false);
		return false;
	}

	// 3. 验证西侧墙槽 bConstrainYaw=true：即便玩家输入 Yaw=45°，吸附后严格锁定为 +90°
	{
		UHB_Rule_RequireSnap* WallSnapProbe = NewObject<UHB_Rule_RequireSnap>(World);
		WallSnapProbe->RequiredSocketCategoryTag = HB_Tags::Socket::Wall;
		WallSnapProbe->AttachDirection = EHB_AttachDirection::Down;
		WallSnapProbe->SearchDistance = 150.f;

		FBuildPlacementContext Ctx;
		Ctx.World = World;
		FBuildPlacementRequest Req;
		Req.RequestedTransform.Location = FVector(-190.f, 0.f, 20.f);
		Req.RequestedTransform.Rotation = FRotator(0.f, 45.f, 0.f);
		const FBuildResult SnapProbeRes = WallSnapProbe->Evaluate(Ctx, Req, WallDef);
		TestTrue(TEXT("Slot_Wall_West snap succeeds"), SnapProbeRes.bSuccess);
		TestEqual(TEXT("Slot_Wall_West enforces Yaw = +90 deg without compounding"), SnapProbeRes.ResolvedSnapTransform.Rotator().Yaw, 90.0, 1e-2);
	}

	// 4. 依次闭合四面 400cm 围墙（90° 转角豁免通过，同边重影墙拦截）
	const FTransform WallTransforms[4] = {
		FTransform(FRotator(0.f,   0.f, 0.f), FVector(  0.f,  190.f, 20.f)),
		FTransform(FRotator(0.f, -90.f, 0.f), FVector( 190.f,   0.f, 20.f)),
		FTransform(FRotator(0.f, 180.f, 0.f), FVector(  0.f, -190.f, 20.f)),
		FTransform(FRotator(0.f,  90.f, 0.f), FVector(-190.f,   0.f, 20.f))
	};
	for (int32 WallIdx = 0; WallIdx < 4; ++WallIdx)
	{
		const FBuildPlacementValidationResult WallRes = UHB_PlacementValidationLibrary::ValidatePlacement(
			HB_PlacementValidationTestUtils::MakeParcelQuery(World, ParcelId, WallDef, WallTransforms[WallIdx]));
		TestTrue(FString::Printf(TEXT("Perimeter wall %d passes validation"), WallIdx), WallRes.bCanPlace);
		AHB_PlacedWall* SpawnedWall = HB_PlacementValidationTestUtils::SpawnAndRegisterPlacedActor<AHB_PlacedWall>(World, WallTransforms[WallIdx]);
		TestNotNull(FString::Printf(TEXT("Perimeter wall %d spawned"), WallIdx), SpawnedWall);

		if (WallIdx == 0)
		{
			const FBuildPlacementValidationResult DupWallRes = UHB_PlacementValidationLibrary::ValidatePlacement(
				HB_PlacementValidationTestUtils::MakeParcelQuery(World, ParcelId, WallDef, WallTransforms[0]));
			TestFalse(TEXT("Duplicate coincident wall on North edge is blocked"), DupWallRes.bCanPlace);
			TestEqual(TEXT("Duplicate wall returns CollisionBlocked"), DupWallRes.FinalResult, EBuildValidationResult::CollisionBlocked);
		}
	}

	// 5. 在距房间中心 180cm 的墙顶附近请求放置天花板 -> 自动汇聚至 (0, 0, 320)，与四面墙零阻挡通过
	const FBuildPlacementValidationResult CeilingRes = UHB_PlacementValidationLibrary::ValidatePlacement(
		HB_PlacementValidationTestUtils::MakeParcelQuery(World, ParcelId, CeilingDef, FTransform(FRotator::ZeroRotator, FVector(0.f, 180.f, 320.f))));
	TestTrue(TEXT("Ceiling on closed 4-wall room passes validation"), CeilingRes.bCanPlace);
	TestTrue(TEXT("Ceiling resolves snap transform"), CeilingRes.bResolvedSnapTransformValid);
	TestEqual(TEXT("Ceiling X centered at 0"), CeilingRes.ResolvedSnapTransform.GetLocation().X, 0.0, 1e-2);
	TestEqual(TEXT("Ceiling Y centered at 0 (0cm overhang)"), CeilingRes.ResolvedSnapTransform.GetLocation().Y, 0.0, 1e-2);
	TestEqual(TEXT("Ceiling Z at 320"), CeilingRes.ResolvedSnapTransform.GetLocation().Z, 320.0, 1e-2);

	AHB_PlacedCeiling* CeilingActor = HB_PlacementValidationTestUtils::SpawnAndRegisterPlacedActor<AHB_PlacedCeiling>(World, CeilingRes.ResolvedSnapTransform);
	TestNotNull(TEXT("CeilingActor"), CeilingActor);
	if (CeilingActor && CeilingRes.ResolvedSnapHandle.IsValid())
	{
		SnapReg->OccupySocket(CeilingRes.ResolvedSnapHandle, FPlacedObjectId(CeilingActor->GetPlacedObjectId()));
	}

	// 同一房间再次叠放第二块天花板（命中其余空闲墙顶槽至同一中心 (0,0,320)）必须被 Fine 碰撞拦截
	const FBuildPlacementValidationResult DupCeilingRes = UHB_PlacementValidationLibrary::ValidatePlacement(
		HB_PlacementValidationTestUtils::MakeParcelQuery(World, ParcelId, CeilingDef, FTransform(FRotator::ZeroRotator, FVector(180.f, 0.f, 320.f))));
	TestFalse(TEXT("Second overlapping ceiling on same room is blocked"), DupCeilingRes.bCanPlace);
	TestEqual(TEXT("Second overlapping ceiling returns CollisionBlocked"), DupCeilingRes.FinalResult, EBuildValidationResult::CollisionBlocked);

	// 6. 反向顺序校验：已存在天花板 (1200, 0, 320) 时，在其下方补齐围墙在 Z=320 接缝处不被误拦
	HB_PlacementValidationTestUtils::SpawnAndRegisterPlacedActor<AHB_PlacedFloor>(World, FTransform(FRotator::ZeroRotator, FVector(1200.f, 0.f, 0.f)));
	HB_PlacementValidationTestUtils::SpawnAndRegisterPlacedActor<AHB_PlacedWall>(World, FTransform(FRotator::ZeroRotator, FVector(1200.f, 190.f, 20.f)));
	HB_PlacementValidationTestUtils::SpawnAndRegisterPlacedActor<AHB_PlacedCeiling>(World, FTransform(FRotator::ZeroRotator, FVector(1200.f, 0.f, 320.f)));
	const FBuildPlacementValidationResult WallUnderCeilingRes = UHB_PlacementValidationLibrary::ValidatePlacement(
		HB_PlacementValidationTestUtils::MakeParcelQuery(World, ParcelId, WallDef, FTransform(FRotator(0.f, 180.f, 0.f), FVector(1200.f, -190.f, 20.f))));
	TestTrue(TEXT("Wall placed beneath existing room ceiling at Z=320 seam passes validation"), WallUnderCeilingRes.bCanPlace);

	World->DestroyWorld(false);
	return true;
}

// -----------------------------------------------------------------------------
// (b) 400cm 地板/天花板无缝平铺、共线拼接围墙及坡度射线忽略非地面构件
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_PlacementValidationSeamlessTilingTest,
	"HomelandBuilder.Placement.Validation.SeamlessFloorCeilingAndCollinearWallTiling",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_PlacementValidationSeamlessTilingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;
	UHB_SnapRegistry* SnapReg = World->GetSubsystem<UHB_SnapRegistry>();
	if (!TestNotNull(TEXT("SnapReg"), SnapReg))
	{
		World->DestroyWorld(false);
		return false;
	}

	HB_PlacementValidationTestUtils::CreateGroundActor(World, /*bWithCourtyardTallWall=*/false);

	const FParcelId ParcelId(FGuid::NewGuid());
	UBuildingAssetDefinition* FloorDef = HB_PlacementValidationTestUtils::MakeAssetDef(
		World, AHB_PlacedFloor::StaticClass(), FVector(400.f, 400.f, 20.f), HB_Tags::Socket::Floor);
	UBuildingAssetDefinition* WallDef = HB_PlacementValidationTestUtils::MakeAssetDef(
		World, AHB_PlacedWall::StaticClass(), FVector(400.f, 20.f, 300.f), HB_Tags::Socket::Wall);

	UHB_Rule_RequireSnap* CeilingSnapRule = NewObject<UHB_Rule_RequireSnap>(World);
	CeilingSnapRule->RequiredSocketCategoryTag = HB_Tags::Socket::Ceiling;
	CeilingSnapRule->AttachDirection = EHB_AttachDirection::Down;
	CeilingSnapRule->SearchDistance = 120.f;
	UBuildingAssetDefinition* CeilingDef = HB_PlacementValidationTestUtils::MakeAssetDef(
		World, AHB_PlacedCeiling::StaticClass(), FVector(400.f, 400.f, 20.f), HB_Tags::Socket::Ceiling, CeilingSnapRule);

	// 1. 地板 400cm 无缝平铺通过，300cm 重叠及 Z=20 垂直叠放被阻断
	HB_PlacementValidationTestUtils::SpawnAndRegisterPlacedActor<AHB_PlacedFloor>(World, FTransform::Identity);

	FHB_SnapSocketHandle EastFloorHandle;
	FTransform EastFloorTransform;
	const bool bFoundFloorEdge = SnapReg->FindCompatibleFreeSocket(
		FVector(390.f, 0.f, 0.f), EHB_AttachDirection::Down, HB_Tags::Socket::Floor, 150.f, FPlacedObjectId(), EastFloorHandle, EastFloorTransform);
	TestTrue(TEXT("Slot_Floor_East snap socket found"), bFoundFloorEdge);
	TestEqual(TEXT("Slot_Floor_East resolves X=400"), EastFloorTransform.GetLocation().X, 400.0, 1e-2);

	const FBuildPlacementValidationResult TiledFloorRes = UHB_PlacementValidationLibrary::ValidatePlacement(
		HB_PlacementValidationTestUtils::MakeParcelQuery(World, ParcelId, FloorDef, FTransform(FRotator::ZeroRotator, FVector(400.f, 0.f, 0.f))));
	TestTrue(TEXT("Seamless 400cm neighbor Floor passes validation"), TiledFloorRes.bCanPlace);

	const FBuildPlacementValidationResult OverlapFloorRes = UHB_PlacementValidationLibrary::ValidatePlacement(
		HB_PlacementValidationTestUtils::MakeParcelQuery(World, ParcelId, FloorDef, FTransform(FRotator::ZeroRotator, FVector(300.f, 0.f, 0.f))));
	TestFalse(TEXT("Overlapping Floor at 300cm is blocked"), OverlapFloorRes.bCanPlace);
	TestEqual(TEXT("Overlapping Floor returns CollisionBlocked"), OverlapFloorRes.FinalResult, EBuildValidationResult::CollisionBlocked);

	const FBuildPlacementValidationResult StackedFloorRes = UHB_PlacementValidationLibrary::ValidatePlacement(
		HB_PlacementValidationTestUtils::MakeParcelQuery(World, ParcelId, FloorDef, FTransform(FRotator::ZeroRotator, FVector(0.f, 0.f, 20.f))));
	TestFalse(TEXT("Vertically stacked Floor on Floor is blocked"), StackedFloorRes.bCanPlace);
	TestEqual(TEXT("Vertically stacked Floor returns CollisionBlocked"), StackedFloorRes.FinalResult, EBuildValidationResult::CollisionBlocked);

	// 2. 天花板 400cm 边靠边扩展通过，300cm 重叠被阻断
	HB_PlacementValidationTestUtils::SpawnAndRegisterPlacedActor<AHB_PlacedWall>(World, FTransform(FRotator::ZeroRotator, FVector(0.f, 190.f, 20.f)));
	HB_PlacementValidationTestUtils::SpawnAndRegisterPlacedActor<AHB_PlacedCeiling>(World, FTransform(FRotator::ZeroRotator, FVector(0.f, 0.f, 320.f)));

	const FBuildPlacementValidationResult TiledCeilingRes = UHB_PlacementValidationLibrary::ValidatePlacement(
		HB_PlacementValidationTestUtils::MakeParcelQuery(World, ParcelId, CeilingDef, FTransform(FRotator::ZeroRotator, FVector(395.f, 0.f, 320.f))));
	TestTrue(TEXT("Seamless 400cm neighbor Ceiling via Ceiling_Edge_East passes validation"), TiledCeilingRes.bCanPlace);
	TestEqual(TEXT("Tiled Ceiling resolves to X=400"), TiledCeilingRes.ResolvedSnapTransform.GetLocation().X, 400.0, 1e-2);

	const FBuildValidationStageResult OverlapCeilingFine = UHB_PlacementValidationLibrary::ValidateFinePlacement(
		HB_PlacementValidationTestUtils::MakeParcelQuery(World, ParcelId, CeilingDef, FTransform(FRotator::ZeroRotator, FVector(300.f, 0.f, 320.f))));
	TestFalse(TEXT("Overlapping Ceiling at 300cm fails Fine validation"), OverlapCeilingFine.bPassed);
	TestEqual(TEXT("Overlapping Ceiling returns CollisionBlocked"), OverlapCeilingFine.Result, EBuildValidationResult::CollisionBlocked);

	// 3. 独立围墙共线首尾拼接 (400cm) 通过，平行半重叠 (200cm) 被阻断
	HB_PlacementValidationTestUtils::SpawnAndRegisterPlacedActor<AHB_PlacedWall>(World, FTransform(FRotator::ZeroRotator, FVector(0.f, -800.f, 0.f)));

	FHB_SnapSocketHandle WallRightHandle;
	FTransform WallRightTransform;
	const bool bFoundWallEnd = SnapReg->FindCompatibleFreeSocket(
		FVector(390.f, -800.f, 0.f), EHB_AttachDirection::Down, HB_Tags::Socket::Wall, 150.f, FPlacedObjectId(), WallRightHandle, WallRightTransform);
	TestTrue(TEXT("Wall_End_Right snap socket found"), bFoundWallEnd);
	TestEqual(TEXT("Wall_End_Right resolves X=400"), WallRightTransform.GetLocation().X, 400.0, 1e-2);

	const FBuildPlacementValidationResult CollinearWallRes = UHB_PlacementValidationLibrary::ValidatePlacement(
		HB_PlacementValidationTestUtils::MakeParcelQuery(World, ParcelId, WallDef, FTransform(FRotator::ZeroRotator, FVector(400.f, -800.f, 0.f))));
	TestTrue(TEXT("Collinear end-to-end 400cm Wall passes validation"), CollinearWallRes.bCanPlace);

	const FBuildPlacementValidationResult OverlapWallRes = UHB_PlacementValidationLibrary::ValidatePlacement(
		HB_PlacementValidationTestUtils::MakeParcelQuery(World, ParcelId, WallDef, FTransform(FRotator::ZeroRotator, FVector(200.f, -800.f, 0.f))));
	TestFalse(TEXT("Overlapping parallel Wall at 200cm is blocked"), OverlapWallRes.bCanPlace);
	TestEqual(TEXT("Overlapping parallel Wall returns CollisionBlocked"), OverlapWallRes.FinalResult, EBuildValidationResult::CollisionBlocked);

	// 4. 坡度规则射线忽略 APawn 与非地板 AHB_PlacedWall，不再把墙面水平法线误判为 SlopeExceeded
	{
		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		APawn* BlockingPawn = World->SpawnActor<APawn>(APawn::StaticClass(), FTransform(FRotator::ZeroRotator, FVector(0.f, -800.f, 60.f)), SpawnParams);
		if (BlockingPawn)
		{
			UBoxComponent* PawnBox = NewObject<UBoxComponent>(BlockingPawn, TEXT("PawnBox"));
			BlockingPawn->SetRootComponent(PawnBox);
			PawnBox->SetBoxExtent(FVector(40.f, 40.f, 40.f));
			PawnBox->SetWorldLocation(FVector(0.f, -800.f, 60.f));
			PawnBox->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			PawnBox->SetCollisionObjectType(ECC_Pawn);
			PawnBox->SetCollisionResponseToAllChannels(ECR_Block);
			PawnBox->RegisterComponent();
			PawnBox->RecreatePhysicsState();
			PawnBox->UpdateBounds();
		}

		UHB_Rule_TerrainSlope* SlopeRule = NewObject<UHB_Rule_TerrainSlope>(World);
		SlopeRule->bCheckSlope = true;
		SlopeRule->MaxSlopeDegrees = 15.f;

		FBuildPlacementContext SlopeCtx;
		SlopeCtx.World = World;
		FBuildPlacementRequest SlopeReq;
		SlopeReq.RequestedTransform.Location = FVector(0.f, -800.f, 0.f);
		const FBuildResult SlopeRes = SlopeRule->Evaluate(SlopeCtx, SlopeReq, FloorDef);
		TestTrue(TEXT("TerrainSlope ignores Pawn and Wall in ray path and reads flat ground underneath"), SlopeRes.bSuccess);
	}

	World->DestroyWorld(false);
	return true;
}

// -----------------------------------------------------------------------------
// (c) 禁止桌子叠放桌子 (CollisionBlocked)，保持地板放桌子与桌面放摆件通过
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_PlacementValidationTableStackingTest,
	"HomelandBuilder.Placement.Validation.TableStackingBlockedWhileFloorAndDecorSucceed",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_PlacementValidationTableStackingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;

	HB_PlacementValidationTestUtils::CreateGroundActor(World, /*bWithCourtyardTallWall=*/false);

	const FParcelId ParcelId(FGuid::NewGuid());
	UBuildingAssetDefinition* TableDef = HB_PlacementValidationTestUtils::MakeAssetDef(
		World, AHB_PlacedTable::StaticClass(), FVector(100.f, 100.f, 48.4f));

	UHB_Rule_RequireSnap* DecorSnapRule = NewObject<UHB_Rule_RequireSnap>(World);
	DecorSnapRule->RequiredSocketCategoryTag = HB_Tags::Surface::Table;
	DecorSnapRule->AttachDirection = EHB_AttachDirection::Down;
	DecorSnapRule->SearchDistance = 120.f;
	UBuildingAssetDefinition* TableDecorDef = HB_PlacementValidationTestUtils::MakeAssetDef(
		World, AHB_PlacedTableDecor::StaticClass(), FVector(30.f, 30.f, 30.f), HB_Tags::Surface::Table, DecorSnapRule);

	// 1. 平地放置第一张桌子通过
	const FBuildPlacementValidationResult TableGroundRes = UHB_PlacementValidationLibrary::ValidatePlacement(
		HB_PlacementValidationTestUtils::MakeParcelQuery(World, ParcelId, TableDef, FTransform::Identity));
	TestTrue(TEXT("Table on flat ground passes validation"), TableGroundRes.bCanPlace);

	AHB_PlacedTable* Table1 = HB_PlacementValidationTestUtils::SpawnAndRegisterPlacedActor<AHB_PlacedTable>(World, FTransform::Identity);
	if (!TestNotNull(TEXT("Table1"), Table1))
	{
		World->DestroyWorld(false);
		return false;
	}

	// 2. 在 Table1 顶面垂直叠放第二张桌子被拦截 (CollisionBlocked)
	const FBuildPlacementValidationResult TableOnTableFlush = UHB_PlacementValidationLibrary::ValidatePlacement(
		HB_PlacementValidationTestUtils::MakeParcelQuery(World, ParcelId, TableDef, FTransform(FRotator::ZeroRotator, FVector(0.f, 0.f, 48.4f))));
	TestFalse(TEXT("Table stacked on Table at Z=48.4cm is rejected"), TableOnTableFlush.bCanPlace);
	TestEqual(TEXT("Table on Table at Z=48.4cm returns CollisionBlocked"), TableOnTableFlush.FinalResult, EBuildValidationResult::CollisionBlocked);

	const FBuildPlacementValidationResult TableOnTableSocketZ = UHB_PlacementValidationLibrary::ValidatePlacement(
		HB_PlacementValidationTestUtils::MakeParcelQuery(World, ParcelId, TableDef, FTransform(FRotator::ZeroRotator, FVector(0.f, 0.f, 49.0f))));
	TestFalse(TEXT("Table stacked on Table at Z=49.0cm is rejected"), TableOnTableSocketZ.bCanPlace);
	TestEqual(TEXT("Table on Table at Z=49.0cm returns CollisionBlocked"), TableOnTableSocketZ.FinalResult, EBuildValidationResult::CollisionBlocked);

	// 3. 在已放置的 AHB_PlacedFloor 上放置桌子正常通过
	HB_PlacementValidationTestUtils::SpawnAndRegisterPlacedActor<AHB_PlacedFloor>(World, FTransform(FRotator::ZeroRotator, FVector(600.f, 0.f, 0.f)));
	const FBuildPlacementValidationResult TableOnFloorRes = UHB_PlacementValidationLibrary::ValidatePlacement(
		HB_PlacementValidationTestUtils::MakeParcelQuery(World, ParcelId, TableDef, FTransform(FRotator::ZeroRotator, FVector(600.f, 0.f, 20.f))));
	TestTrue(TEXT("Table placed on AHB_PlacedFloor passes validation"), TableOnFloorRes.bCanPlace);

	// 4. 在 Table1 顶面放置 TableDecor 吸附至 Table_Top_Center (0, 0, 49) 正常通过
	const FBuildPlacementValidationResult DecorOnTableRes = UHB_PlacementValidationLibrary::ValidatePlacement(
		HB_PlacementValidationTestUtils::MakeParcelQuery(World, ParcelId, TableDecorDef, FTransform(FRotator::ZeroRotator, FVector(0.f, 0.f, 50.f))));
	TestTrue(TEXT("TableDecor snapped onto Table passes validation"), DecorOnTableRes.bCanPlace);
	TestTrue(TEXT("TableDecor resolves snap transform"), DecorOnTableRes.bResolvedSnapTransformValid);
	TestEqual(TEXT("TableDecor snapped Z is 49.0cm"), DecorOnTableRes.ResolvedSnapTransform.GetLocation().Z, 49.0, 1e-2);

	World->DestroyWorld(false);
	return true;
}

// -----------------------------------------------------------------------------
// (d) 过滤 Trigger / 非阻挡重叠体积，同时保留 QueryOnly/QueryAndPhysics 阻挡体积拦截
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_PlacementValidationTriggerFilterTest,
	"HomelandBuilder.Placement.Validation.IgnoresTriggerOverlapVolumesWhileSolidBlocks",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_PlacementValidationTriggerFilterTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;

	HB_PlacementValidationTestUtils::CreateGroundActor(World, /*bWithCourtyardTallWall=*/false);

	const FParcelId ParcelId(FGuid::NewGuid());
	UBuildingAssetDefinition* FloorDef = HB_PlacementValidationTestUtils::MakeAssetDef(
		World, AHB_PlacedFloor::StaticClass(), FVector(400.f, 400.f, 20.f), HB_Tags::Socket::Floor);
	UBuildingAssetDefinition* TableDef = HB_PlacementValidationTestUtils::MakeAssetDef(
		World, AHB_PlacedTable::StaticClass(), FVector(120.f, 120.f, 80.f));

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// 1. Trigger 球体（类似 Signboard ProximityTrigger）不应阻塞建造校验
	if (AActor* TriggerActor = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, SpawnParams))
	{
		USphereComponent* TriggerSphere = NewObject<USphereComponent>(TriggerActor, TEXT("ProximityTrigger"));
		TriggerActor->SetRootComponent(TriggerSphere);
		TriggerSphere->SetSphereRadius(500.f);
		TriggerSphere->SetWorldLocation(FVector(0.f, 0.f, 0.f));
		TriggerSphere->SetCollisionProfileName(TEXT("Trigger"));
		TriggerSphere->RegisterComponent();
		TriggerSphere->RecreatePhysicsState();
		TriggerSphere->UpdateBounds();
	}

	const FBuildPlacementValidationResult TriggerFloorRes = UHB_PlacementValidationLibrary::ValidatePlacement(
		HB_PlacementValidationTestUtils::MakeParcelQuery(World, ParcelId, FloorDef, FTransform::Identity));
	TestTrue(TEXT("Floor inside Trigger overlap sphere passes validation"), TriggerFloorRes.bCanPlace);

	// 2. QueryOnly 且仅阻挡 ECC_Visibility（WorldStatic/WorldDynamic/Pawn 全非 Block）的重叠体不应阻塞
	if (AActor* VisibilityOnlyTriggerActor = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform(FVector(1000.f, 0.f, 0.f)), SpawnParams))
	{
		USphereComponent* VisTrigger = NewObject<USphereComponent>(VisibilityOnlyTriggerActor, TEXT("VisibilityTrigger"));
		VisibilityOnlyTriggerActor->SetRootComponent(VisTrigger);
		VisTrigger->SetSphereRadius(120.f);
		VisTrigger->SetWorldLocation(FVector(1000.f, 0.f, 50.f));
		VisTrigger->SetCollisionProfileName(TEXT("Trigger"));
		VisTrigger->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
		VisTrigger->RegisterComponent();
		VisTrigger->RecreatePhysicsState();
		VisTrigger->UpdateBounds();
	}

	const FBuildPlacementValidationResult VisTriggerTableRes = UHB_PlacementValidationLibrary::ValidatePlacement(
		HB_PlacementValidationTestUtils::MakeParcelQuery(World, ParcelId, TableDef, FTransform(FRotator::ZeroRotator, FVector(1000.f, 0.f, 0.f))));
	TestTrue(TEXT("Table inside Visibility-only QueryOnly trigger passes validation"), VisTriggerTableRes.bCanPlace);

	// 3. QueryOnly 但带 ECR_Block（类似 TemplateParcel AirWall）必须继续阻塞
	if (AActor* BlockingQueryActor = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform(FVector(1600.f, 0.f, 0.f)), SpawnParams))
	{
		UBoxComponent* BlockingBox = NewObject<UBoxComponent>(BlockingQueryActor, TEXT("BlockingQueryBox"));
		BlockingQueryActor->SetRootComponent(BlockingBox);
		BlockingBox->SetBoxExtent(FVector(100.f, 100.f, 100.f));
		BlockingBox->SetWorldLocation(FVector(1600.f, 0.f, 100.f));
		BlockingBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		BlockingBox->SetCollisionObjectType(ECC_WorldStatic);
		BlockingBox->SetCollisionResponseToAllChannels(ECR_Block);
		BlockingBox->RegisterComponent();
		BlockingBox->RecreatePhysicsState();
		BlockingBox->UpdateBounds();
	}

	const FBuildPlacementValidationResult BlockingQueryRes = UHB_PlacementValidationLibrary::ValidatePlacement(
		HB_PlacementValidationTestUtils::MakeParcelQuery(World, ParcelId, TableDef, FTransform(FRotator::ZeroRotator, FVector(1600.f, 0.f, 0.f))));
	TestFalse(TEXT("QueryOnly box with ECR_Block blocks placement"), BlockingQueryRes.bCanPlace);
	TestEqual(TEXT("Blocking QueryOnly box returns CollisionBlocked"), BlockingQueryRes.FinalResult, EBuildValidationResult::CollisionBlocked);

	// 4. 实体 QueryAndPhysics + BlockAllDynamic 障碍物（类似 BuildStation）必须继续阻塞
	if (AActor* SolidActor = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform(FVector(2200.f, 0.f, 0.f)), SpawnParams))
	{
		UBoxComponent* SolidBox = NewObject<UBoxComponent>(SolidActor, TEXT("SolidStationBox"));
		SolidActor->SetRootComponent(SolidBox);
		SolidBox->SetBoxExtent(FVector(80.f, 80.f, 80.f));
		SolidBox->SetWorldLocation(FVector(2200.f, 0.f, 80.f));
		SolidBox->SetCollisionProfileName(TEXT("BlockAllDynamic"));
		SolidBox->RegisterComponent();
		SolidBox->RecreatePhysicsState();
		SolidBox->UpdateBounds();
	}

	const FBuildPlacementValidationResult SolidBlockedRes = UHB_PlacementValidationLibrary::ValidatePlacement(
		HB_PlacementValidationTestUtils::MakeParcelQuery(World, ParcelId, TableDef, FTransform(FRotator::ZeroRotator, FVector(2200.f, 0.f, 0.f))));
	TestFalse(TEXT("Solid BlockAllDynamic obstacle blocks placement"), SolidBlockedRes.bCanPlace);
	TestEqual(TEXT("Solid obstacle returns CollisionBlocked"), SolidBlockedRes.FinalResult, EBuildValidationResult::CollisionBlocked);

	World->DestroyWorld(false);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
