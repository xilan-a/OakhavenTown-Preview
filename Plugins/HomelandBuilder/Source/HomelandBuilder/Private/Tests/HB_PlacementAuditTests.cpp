// Copyright Cooker Game. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Actors/HB_BuildStationActor.h"
#include "Actors/HBT_TemplateParcelActor.h"
#include "Engine/World.h"
#include "Components/StaticMeshComponent.h"
#include "Components/BoxComponent.h"
#include "UObject/Package.h"
#include "Solvers/HB_PlacementValidation.h"
#include "Actors/HB_ParcelRuntimeActor.h"
#include "EngineUtils.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Data/HB_AssetDefinitions.h"
#include "HomelandBuilderLog.h"
#include "Modules/HB_Rule_RequireSnap.h"
#include "Types/HB_Tags.h"
#include "Actors/HB_PlacedBuildingElements.h"
#include "Subsystems/HB_SnapRegistry.h"
#include "Subsystems/HB_LayoutPresentationSubsystem.h"
#include "Subsystems/HB_BuildAuthorityService.h"
#include "Types/HB_BuildCommandTypes.h"
#include "Components/HB_BuildReplicationComponent.h"
#include "Tests/HB_TestScaffolding.h"

// -----------------------------------------------------------------------------
// 测试 1：验证所有可交互物碰撞通道响应与接口实现 (EI & Interactable Channel Responses)
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_InteractableCollisionChannelsTest,
	"HomelandBuilder.Audit.CollisionChannelsVerification",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_InteractableCollisionChannelsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. 验证建造台 AHB_BuildStationActor 碰撞设置与原生接口
	const AHB_BuildStationActor* BuildStationCDO = GetDefault<AHB_BuildStationActor>();
	TestNotNull(TEXT("AHB_BuildStationActor CDO 必须有效"), BuildStationCDO);
	if (BuildStationCDO)
	{
		const UStaticMeshComponent* SMC = BuildStationCDO->FindComponentByClass<UStaticMeshComponent>();
		TestNotNull(TEXT("BuildStation CDO 必须包含 StaticMeshComponent"), SMC);
		if (SMC)
		{
			TestEqual(TEXT("BuildStation StaticMesh 必须对官方标准 ECC_Visibility 通道产生 Block 响应"),
				SMC->GetCollisionResponseToChannel(ECC_Visibility), ECR_Block);
		}
		const IHB_InteractableTarget* Target = Cast<IHB_InteractableTarget>(BuildStationCDO);
		TestNotNull(TEXT("AHB_BuildStationActor 必须原生实现 IHB_InteractableTarget 接口"), Target);
	}

	// 2. 验证模板地皮 AHBT_TemplateParcelActor 碰撞设置与原生接口
	const AHBT_TemplateParcelActor* TemplateParcelCDO = GetDefault<AHBT_TemplateParcelActor>();
	TestNotNull(TEXT("AHBT_TemplateParcelActor CDO 必须有效"), TemplateParcelCDO);
	if (TemplateParcelCDO)
	{
		const UBoxComponent* Box = TemplateParcelCDO->GetParcelBoxComponent();
		TestNotNull(TEXT("TemplateParcel CDO 必须包含 ParcelBoxComponent"), Box);
		if (Box)
		{
			TestEqual(TEXT("TemplateParcel Box 必须对官方标准 ECC_Visibility 通道产生 Block 响应"),
				Box->GetCollisionResponseToChannel(ECC_Visibility), ECR_Block);
		}
		const IHB_InteractableTarget* Target = Cast<IHB_InteractableTarget>(TemplateParcelCDO);
		TestNotNull(TEXT("AHBT_TemplateParcelActor 必须原生实现 IHB_InteractableTarget 接口"), Target);
	}

	return true;
}

// -----------------------------------------------------------------------------
// 测试 2：验证建造面板与 Coarse 阶段粗筛校验 (Build Panel & Coarse Stage Audit)
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_BuildPlacementCoarseValidationTest,
	"HomelandBuilder.Audit.CoarseValidationAndUIAudit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_BuildPlacementCoarseValidationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. 验证 WBP_HB_BuildPanel 不存在全屏遮罩 IMG_Backdrop
	UClass* PanelClass = LoadClass<UUserWidget>(nullptr, TEXT("/HomelandBuilder/UI/WBP_HB_BuildPanel.WBP_HB_BuildPanel_C"));
	if (PanelClass)
	{
		UUserWidget* DummyWidget = NewObject<UUserWidget>(GetTransientPackage(), PanelClass);
		if (DummyWidget && DummyWidget->WidgetTree)
		{
			UWidget* BackdropWidget = DummyWidget->WidgetTree->FindWidget(FName(TEXT("IMG_Backdrop")));
			TestNull(TEXT("WBP_HB_BuildPanel 绝不能存在全屏遮罩 IMG_Backdrop"), BackdropWidget);
		}
	}

	// 2. 验证 Coarse 校验在无 Parcel 或边界未定义时的安全阻断
	{
		FBuildPlacementQuery Query;
		Query.AssetDefinition = NewObject<UBuildingAssetDefinition>();
		Query.PreviewTransform = FTransform::Identity;

		// 2.1 请求指定地皮但上下文未绑定地皮阻断
		Query.PlacementRequest.ParcelId = FParcelId(FGuid::NewGuid());
		FBuildValidationStageResult CoarseNoParcel = UHB_PlacementValidationLibrary::ValidateCoarsePlacement(Query);
		TestFalse(TEXT("上下文未绑定地皮时 Coarse 校验必须拒绝"), CoarseNoParcel.bPassed);
		TestEqual(TEXT("上下文未绑定地皮时结果必须为 UnknownParcel"), CoarseNoParcel.Result, EBuildValidationResult::UnknownParcel);

		// 2.2 边界点 < 3 阻断
		Query.PlacementContext.ParcelDefinition.ParcelId = FParcelId(FGuid::NewGuid());
		Query.PlacementRequest.ParcelId = Query.PlacementContext.ParcelDefinition.ParcelId;
		FBuildValidationStageResult CoarseNoBoundary = UHB_PlacementValidationLibrary::ValidateCoarsePlacement(Query);
		TestFalse(TEXT("边界点 < 3 时 Coarse 校验必须拒绝"), CoarseNoBoundary.bPassed);
		TestEqual(TEXT("边界未闭合/点数不足时结果必须为 OutOfBounds"), CoarseNoBoundary.Result, EBuildValidationResult::OutOfBounds);

		// 2.3 闭合四角边界：边界外变红（OutOfBounds），边界内变绿（Valid）
		FParcelBoundaryPolygon Poly;
		Poly.bClosed = true;
		Poly.Points.Add(FParcelBoundaryPoint(FVector2D(-600.f, -600.f), 0.f));
		Poly.Points.Add(FParcelBoundaryPoint(FVector2D(600.f, -600.f), 0.f));
		Poly.Points.Add(FParcelBoundaryPoint(FVector2D(600.f, 600.f), 0.f));
		Poly.Points.Add(FParcelBoundaryPoint(FVector2D(-600.f, 600.f), 0.f));
		Query.PlacementContext.ParcelDefinition.Boundary = Poly;

		// 测试边界内点 (0, 0)
		Query.PreviewTransform = FTransform(FRotator::ZeroRotator, FVector(0.f, 0.f, 20.f), FVector::OneVector);
		Query.PlacementRequest.RequestedTransform.Location = Query.PreviewTransform.GetLocation();
		Query.PlacementRequest.RequestedTransform.Rotation = Query.PreviewTransform.Rotator();
		Query.PlacementRequest.RequestedTransform.Scale3D = Query.PreviewTransform.GetScale3D();
		FBuildValidationStageResult CoarseInside = UHB_PlacementValidationLibrary::ValidateCoarsePlacement(Query);
		TestTrue(TEXT("地皮范围中心点 Coarse 校验必须通过"), CoarseInside.bPassed);

		// 测试边界外点 (2000, 2000)
		Query.PreviewTransform = FTransform(FRotator::ZeroRotator, FVector(2000.f, 2000.f, 20.f), FVector::OneVector);
		Query.PlacementRequest.RequestedTransform.Location = Query.PreviewTransform.GetLocation();
		Query.PlacementRequest.RequestedTransform.Rotation = Query.PreviewTransform.Rotator();
		Query.PlacementRequest.RequestedTransform.Scale3D = Query.PreviewTransform.GetScale3D();
		FBuildValidationStageResult CoarseOutside = UHB_PlacementValidationLibrary::ValidateCoarsePlacement(Query);
		TestFalse(TEXT("地皮范围外 Coarse 校验必须拒绝"), CoarseOutside.bPassed);
		TestEqual(TEXT("地皮范围外结果必须为 OutOfBounds"), CoarseOutside.Result, EBuildValidationResult::OutOfBounds);
	}

	return true;
}

// -----------------------------------------------------------------------------
// 测试 3：验证 7 大建筑构件 DataAsset 定义完备性与层级吸附规则
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_BuildingAssetDefinitionsAuditTest,
	"HomelandBuilder.Audit.BuildingAssetDefinitionsAudit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_BuildingAssetDefinitionsAuditTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const struct FAssetAuditSpec
	{
		const TCHAR* Path;
		const TCHAR* ExpectedName;
		bool bRequireSnap;
		FGameplayTag ExpectedRequiredTag;
		EHB_AttachDirection ExpectedDirection;
	} Specs[] = {
		{ TEXT("/HomelandBuilder/Data/Buildings/DA_HB_Floor.DA_HB_Floor"),               TEXT("DA_HB_Floor"),        false, FGameplayTag(), EHB_AttachDirection::Down },
		{ TEXT("/HomelandBuilder/Data/Buildings/DA_HB_Wall.DA_HB_Wall"),                 TEXT("DA_HB_Wall"),         false, FGameplayTag(), EHB_AttachDirection::Down },
		{ TEXT("/HomelandBuilder/Data/Buildings/DA_HB_WallDecor.DA_HB_WallDecor"),       TEXT("DA_HB_WallDecor"),    true,  HB_Tags::Surface::Wall, EHB_AttachDirection::AnyHorizontal },
		{ TEXT("/HomelandBuilder/Data/Buildings/DA_HB_Table.DA_HB_Table"),               TEXT("DA_HB_Table"),        false, FGameplayTag(), EHB_AttachDirection::Down },
		{ TEXT("/HomelandBuilder/Data/Buildings/DA_HB_TableDecor.DA_HB_TableDecor"),     TEXT("DA_HB_TableDecor"),  true,  HB_Tags::Surface::Table, EHB_AttachDirection::Down },
		{ TEXT("/HomelandBuilder/Data/Buildings/DA_HB_Ceiling.DA_HB_Ceiling"),           TEXT("DA_HB_Ceiling"),      true,  HB_Tags::Socket::Ceiling, EHB_AttachDirection::Down },
		{ TEXT("/HomelandBuilder/Data/Buildings/DA_HB_CeilingDecor.DA_HB_CeilingDecor"), TEXT("DA_HB_CeilingDecor"),  true,  HB_Tags::Surface::Ceiling, EHB_AttachDirection::Up }
	};

	for (const FAssetAuditSpec& Spec : Specs)
	{
		UBuildingAssetDefinition* Def = LoadObject<UBuildingAssetDefinition>(nullptr, Spec.Path);
		TestNotNull(FString::Printf(TEXT("构件资产 [%s] 必须存在且有效加载"), Spec.ExpectedName), Def);
		if (!Def) continue;

		TestFalse(FString::Printf(TEXT("构件 [%s] PreviewMesh 不能为空"), Spec.ExpectedName), Def->PreviewMesh.IsNull());
		TestFalse(FString::Printf(TEXT("构件 [%s] ActorClass 不能为空"), Spec.ExpectedName), Def->ActorClass.IsNull());

		if (Spec.bRequireSnap)
		{
			bool bHasRequireSnap = false;
			for (UBuildPlacementRuleBase* Rule : Def->PlacementRules)
			{
				if (UHB_Rule_RequireSnap* SnapRule = Cast<UHB_Rule_RequireSnap>(Rule))
				{
					bHasRequireSnap = true;
				}
			}
			TestTrue(FString::Printf(TEXT("构件 [%s] 必须挂载 UHB_Rule_RequireSnap 规则"), Spec.ExpectedName), bHasRequireSnap);
		}
	}

	return true;
}

// -----------------------------------------------------------------------------
// 测试 4：验证地面放置与层级吸附拦截规则 (Placement & Snap Rejection Rules)
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_PlacementRuleRejectionAuditTest,
	"HomelandBuilder.Audit.PlacementRuleRejection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_PlacementRuleRejectionAuditTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = FHB_TestScaffolding::CreateStandaloneTestWorld();
	if (!TestNotNull(TEXT("必须存在可用独立测试 World 上下文"), World)) return false;

	UBuildingAssetDefinition* FloorDef = LoadObject<UBuildingAssetDefinition>(nullptr, TEXT("/HomelandBuilder/Data/Buildings/DA_HB_Floor.DA_HB_Floor"));
	if (!TestNotNull(TEXT("DA_HB_Floor 必须有效"), FloorDef))
	{
		FHB_TestScaffolding::DestroyTestWorld(World);
		return false;
	}

	FBuildPlacementQuery FloorQuery;
	FParcelBoundaryPolygon SafePoly;
	SafePoly.bClosed = true;
	SafePoly.Points.Add(FParcelBoundaryPoint(FVector2D(-2000.f, -2000.f), 0.f));
	SafePoly.Points.Add(FParcelBoundaryPoint(FVector2D(2000.f, -2000.f), 0.f));
	SafePoly.Points.Add(FParcelBoundaryPoint(FVector2D(2000.f, 2000.f), 0.f));
	SafePoly.Points.Add(FParcelBoundaryPoint(FVector2D(-2000.f, 2000.f), 0.f));
	FloorQuery.PlacementContext.ParcelDefinition.Boundary = SafePoly;
	FloorQuery.PlacementContext.ParcelDefinition.ParcelId = FParcelId(FGuid::NewGuid());
	FloorQuery.PlacementContext.RuntimeState.bEditable = true;
	FloorQuery.PlacementContext.World = World;
	FloorQuery.PlacementRequest.ParcelId = FloorQuery.PlacementContext.ParcelDefinition.ParcelId;
	FloorQuery.PlacementRequest.AssetId = FloorDef->GetPrimaryAssetId();
	FloorQuery.PlacementRequest.RequestedTransform.Scale3D = FVector::OneVector;
	FloorQuery.AssetDefinition = FloorDef;
	FloorQuery.World = World;

	const FVector GroundLocation(0.f, 0.f, 0.f);
	FloorQuery.PlacementRequest.RequestedTransform.Location = GroundLocation;
	FloorQuery.PreviewTransform = FTransform(FRotator::ZeroRotator, GroundLocation, FVector::OneVector);

	FBuildPlacementValidationResult FloorResult = UHB_PlacementValidationLibrary::ValidatePlacement(FloorQuery);
	TestTrue(TEXT("地板在开阔地面处放置必须通过粗筛与规则校验"), FloorResult.Coarse.bPassed);

	// 测试地板在过高位置（如 Z=80）放置时被粗筛高度限制拦截（HeightOutOfBounds）
	FBuildPlacementQuery HighFloorQuery = FloorQuery;
	const FVector HighLocation = GroundLocation + FVector(0.f, 0.f, 80.f);
	HighFloorQuery.PlacementRequest.RequestedTransform.Location = HighLocation;
	HighFloorQuery.PreviewTransform = FTransform(FRotator::ZeroRotator, HighLocation, FVector::OneVector);
	FBuildPlacementValidationResult HighFloorResult = UHB_PlacementValidationLibrary::ValidatePlacement(HighFloorQuery);
	TestFalse(TEXT("地板在高处悬空放置必须被高度限制拦截"), HighFloorResult.bCanPlace);
	TestEqual(TEXT("地板高处放置结果必须为 HeightOutOfBounds"), HighFloorResult.FinalResult, EBuildValidationResult::HeightOutOfBounds);

	// 测试天花板在地面无 Socket 支撑放置被拦截（RuleRejected）
	if (UBuildingAssetDefinition* CeilingDef = LoadObject<UBuildingAssetDefinition>(nullptr, TEXT("/HomelandBuilder/Data/Buildings/DA_HB_Ceiling.DA_HB_Ceiling")))
	{
		FBuildPlacementQuery CeilingQuery = FloorQuery;
		CeilingQuery.AssetDefinition = CeilingDef;
		CeilingQuery.PlacementRequest.AssetId = CeilingDef->GetPrimaryAssetId();
		FBuildPlacementValidationResult CeilingResult = UHB_PlacementValidationLibrary::ValidatePlacement(CeilingQuery);
		TestFalse(TEXT("天花板在开阔地面无 Socket 支撑必须被拦截拒绝"), CeilingResult.bCanPlace);
		TestEqual(TEXT("天花板无 Socket 支撑结果必须为 RuleRejected"), CeilingResult.FinalResult, EBuildValidationResult::RuleRejected);
	}

	// 测试桌饰在地面无桌面 Socket 支撑放置被拦截（RuleRejected）
	if (UBuildingAssetDefinition* TableDecorDef = LoadObject<UBuildingAssetDefinition>(nullptr, TEXT("/HomelandBuilder/Data/Buildings/DA_HB_TableDecor.DA_HB_TableDecor")))
	{
		FBuildPlacementQuery TableDecorQuery = FloorQuery;
		TableDecorQuery.AssetDefinition = TableDecorDef;
		TableDecorQuery.PlacementRequest.AssetId = TableDecorDef->GetPrimaryAssetId();
		FBuildPlacementValidationResult TableDecorResult = UHB_PlacementValidationLibrary::ValidatePlacement(TableDecorQuery);
		TestFalse(TEXT("桌饰在地面无桌面 Socket 支撑必须被拦截拒绝"), TableDecorResult.bCanPlace);
		TestEqual(TEXT("桌饰无 Socket 支撑结果必须为 RuleRejected"), TableDecorResult.FinalResult, EBuildValidationResult::RuleRejected);
	}

	// 测试墙饰在地面无墙面 Socket 支撑放置被拦截（RuleRejected）
	if (UBuildingAssetDefinition* WallDecorDef = LoadObject<UBuildingAssetDefinition>(nullptr, TEXT("/HomelandBuilder/Data/Buildings/DA_HB_WallDecor.DA_HB_WallDecor")))
	{
		FBuildPlacementQuery WallDecorQuery = FloorQuery;
		WallDecorQuery.AssetDefinition = WallDecorDef;
		WallDecorQuery.PlacementRequest.AssetId = WallDecorDef->GetPrimaryAssetId();
		FBuildPlacementValidationResult WallDecorResult = UHB_PlacementValidationLibrary::ValidatePlacement(WallDecorQuery);
		TestFalse(TEXT("墙饰在地面无墙面 Socket 支撑必须被拦截拒绝"), WallDecorResult.bCanPlace);
		TestEqual(TEXT("墙饰无 Socket 支撑结果必须为 RuleRejected"), WallDecorResult.FinalResult, EBuildValidationResult::RuleRejected);
	}

	// 测试吊顶在地面无天花板底面 Socket 支撑放置被拦截（RuleRejected）
	if (UBuildingAssetDefinition* CeilingDecorDef = LoadObject<UBuildingAssetDefinition>(nullptr, TEXT("/HomelandBuilder/Data/Buildings/DA_HB_CeilingDecor.DA_HB_CeilingDecor")))
	{
		FBuildPlacementQuery CeilingDecorQuery = FloorQuery;
		CeilingDecorQuery.AssetDefinition = CeilingDecorDef;
		CeilingDecorQuery.PlacementRequest.AssetId = CeilingDecorDef->GetPrimaryAssetId();
		FBuildPlacementValidationResult CeilingDecorResult = UHB_PlacementValidationLibrary::ValidatePlacement(CeilingDecorQuery);
		TestFalse(TEXT("吊顶在地面无天花板底面 Socket 支撑必须被拦截拒绝"), CeilingDecorResult.bCanPlace);
		TestEqual(TEXT("吊顶无 Socket 支撑结果必须为 RuleRejected"), CeilingDecorResult.FinalResult, EBuildValidationResult::RuleRejected);
	}

	FHB_TestScaffolding::DestroyTestWorld(World);
	return true;
}

// -----------------------------------------------------------------------------
// 测试 5：验证墙体半墙剖切与天花板遮挡剔除 (Wall & Ceiling Cutaway Verification)
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_WallAndCeilingCutawayTest,
	"HomelandBuilder.Audit.WallAndCeilingCutawayVerification",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_WallAndCeilingCutawayTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	TestNotNull(TEXT("World 必须有效"), World);
	if (!World) return false;

	FActorSpawnParameters SpawnParams;
	AHB_PlacedWall* Wall = World->SpawnActor<AHB_PlacedWall>(SpawnParams);
	TestNotNull(TEXT("Spawned AHB_PlacedWall 必须有效"), Wall);
	if (Wall)
	{
		TestFalse(TEXT("默认状态下 Wall 不应处于 CutawayHidden"), Wall->IsCutawayHidden());

		Wall->SetCutawayHidden(true);
		TestTrue(TEXT("设置后 Wall 必须处于 CutawayHidden"), Wall->IsCutawayHidden());
		if (UStaticMeshComponent* SMC = Wall->FindComponentByClass<UStaticMeshComponent>())
		{
			TestTrue(TEXT("CutawayHidden 时 Mesh 必须在游戏内隐藏"), SMC->bHiddenInGame);
			TestEqual(TEXT("CutawayHidden 时 Visibility 碰撞必须为 Ignore"), SMC->GetCollisionResponseToChannel(ECC_Visibility), ECR_Ignore);
		}

		Wall->SetCutawayHidden(false);
		TestFalse(TEXT("恢复后 Wall 不再处于 CutawayHidden"), Wall->IsCutawayHidden());
		if (UStaticMeshComponent* SMC = Wall->FindComponentByClass<UStaticMeshComponent>())
		{
			TestFalse(TEXT("恢复后 Mesh 在游戏内必须可见"), SMC->bHiddenInGame);
			TestEqual(TEXT("恢复后 Visibility 碰撞必须恢复为 Block"), SMC->GetCollisionResponseToChannel(ECC_Visibility), ECR_Block);
		}
	}

	AHB_PlacedCeiling* Ceiling = World->SpawnActor<AHB_PlacedCeiling>(SpawnParams);
	TestNotNull(TEXT("Spawned AHB_PlacedCeiling 必须有效"), Ceiling);
	if (Ceiling)
	{
		TestFalse(TEXT("默认状态下 Ceiling 不应处于 CutawayHidden"), Ceiling->IsCutawayHidden());

		Ceiling->SetCutawayHidden(true);
		TestTrue(TEXT("设置后 Ceiling 必须处于 CutawayHidden"), Ceiling->IsCutawayHidden());
		if (UStaticMeshComponent* SMC = Ceiling->FindComponentByClass<UStaticMeshComponent>())
		{
			TestTrue(TEXT("CutawayHidden 时 Mesh 必须在游戏内隐藏"), SMC->bHiddenInGame);
			TestEqual(TEXT("CutawayHidden 时 Visibility 碰撞必须为 Ignore"), SMC->GetCollisionResponseToChannel(ECC_Visibility), ECR_Ignore);
		}

		Ceiling->SetCutawayHidden(false);
		TestFalse(TEXT("恢复后 Ceiling 不再处于 CutawayHidden"), Ceiling->IsCutawayHidden());
		if (UStaticMeshComponent* SMC = Ceiling->FindComponentByClass<UStaticMeshComponent>())
		{
			TestFalse(TEXT("恢复后 Mesh 在游戏内必须可见"), SMC->bHiddenInGame);
			TestEqual(TEXT("恢复后 Visibility 碰撞必须恢复为 Block"), SMC->GetCollisionResponseToChannel(ECC_Visibility), ECR_Block);
		}
	}

	// 验证挂载物（WallDecor 与 CeilingDecor）级联剖切隐藏
	UHB_SnapRegistry* SnapReg = World->GetSubsystem<UHB_SnapRegistry>();
	UHB_LayoutPresentationSubsystem* PresSub = World->GetSubsystem<UHB_LayoutPresentationSubsystem>();
	if (SnapReg && PresSub && Wall && Ceiling)
	{
		const FGuid WallId = FGuid::NewGuid();
		Wall->SetPlacedObjectId(WallId);

		AHB_PlacedWallDecor* WallDecor = World->SpawnActor<AHB_PlacedWallDecor>(SpawnParams);
		if (WallDecor)
		{
			const FGuid DecorId = FGuid::NewGuid();
			WallDecor->SetPlacedObjectId(DecorId);

			TArray<FHB_SnapSocket> WallSockets;
			FHB_SnapSocket S;
			S.CategoryTag = HB_Tags::Surface::Wall;
			WallSockets.Add(S);
			SnapReg->RegisterProvider(WallId, Wall->GetActorTransform(), WallSockets, Wall);
			FHB_SnapSocketHandle SHandle(WallId, 0);
			SnapReg->OccupySocket(SHandle, FPlacedObjectId(DecorId));

			TArray<FHB_SnapSocket> DecorSockets;
			SnapReg->RegisterProvider(DecorId, WallDecor->GetActorTransform(), DecorSockets, WallDecor);

			Wall->SetCutawayHidden(true);
			if (UStaticMeshComponent* DecorSMC = WallDecor->FindComponentByClass<UStaticMeshComponent>())
			{
				TestTrue(TEXT("墙体剖切时挂载的 WallDecor 也必须级联隐藏"), DecorSMC->bHiddenInGame);
				TestEqual(TEXT("墙体剖切时挂载的 WallDecor 碰撞通道必须为 Ignore"), DecorSMC->GetCollisionResponseToChannel(ECC_Visibility), ECR_Ignore);
			}

			Wall->SetCutawayHidden(false);
			if (UStaticMeshComponent* DecorSMC = WallDecor->FindComponentByClass<UStaticMeshComponent>())
			{
				TestFalse(TEXT("墙体恢复时挂载的 WallDecor 必须恢复可见"), DecorSMC->bHiddenInGame);
				TestEqual(TEXT("墙体恢复时挂载的 WallDecor 碰撞通道必须恢复为 Block"), DecorSMC->GetCollisionResponseToChannel(ECC_Visibility), ECR_Block);
			}
		}

		const FGuid CeilingId = FGuid::NewGuid();
		Ceiling->SetPlacedObjectId(CeilingId);

		AHB_PlacedCeilingDecor* CeilingDecor = World->SpawnActor<AHB_PlacedCeilingDecor>(SpawnParams);
		if (CeilingDecor)
		{
			const FGuid LampId = FGuid::NewGuid();
			CeilingDecor->SetPlacedObjectId(LampId);

			TArray<FHB_SnapSocket> CeilingSockets;
			FHB_SnapSocket CS;
			CS.CategoryTag = HB_Tags::Surface::Ceiling;
			CeilingSockets.Add(CS);
			SnapReg->RegisterProvider(CeilingId, Ceiling->GetActorTransform(), CeilingSockets, Ceiling);
			FHB_SnapSocketHandle CSHandle(CeilingId, 0);
			SnapReg->OccupySocket(CSHandle, FPlacedObjectId(LampId));

			TArray<FHB_SnapSocket> LampSockets;
			SnapReg->RegisterProvider(LampId, CeilingDecor->GetActorTransform(), LampSockets, CeilingDecor);

			Ceiling->SetCutawayHidden(true);
			if (UStaticMeshComponent* LampSMC = CeilingDecor->FindComponentByClass<UStaticMeshComponent>())
			{
				TestTrue(TEXT("天花板剖切时挂载的 CeilingDecor 也必须级联隐藏"), LampSMC->bHiddenInGame);
				TestEqual(TEXT("天花板剖切时挂载的 CeilingDecor 碰撞通道必须为 Ignore"), LampSMC->GetCollisionResponseToChannel(ECC_Visibility), ECR_Ignore);
			}

			Ceiling->SetCutawayHidden(false);
			if (UStaticMeshComponent* LampSMC = CeilingDecor->FindComponentByClass<UStaticMeshComponent>())
			{
				TestFalse(TEXT("天花板恢复时挂载的 CeilingDecor 必须恢复可见"), LampSMC->bHiddenInGame);
				TestEqual(TEXT("天花板恢复时挂载的 CeilingDecor 碰撞通道必须恢复为 Block"), LampSMC->GetCollisionResponseToChannel(ECC_Visibility), ECR_Block);
			}
		}
	}

	World->DestroyWorld(false);
	return true;
}

// -----------------------------------------------------------------------------
// 测试 5：剖切手动切换 (ToggleCutaway) 与完整显隐回归测试 (HB-WP5)
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_CutawayToggleAndFullViewTest,
	"HomelandBuilder.Audit.CutawayToggleAndFullView",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_CutawayToggleAndFullViewTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World 必须有效"), World)) return false;

	FActorSpawnParameters SpawnParams;
	AHB_PlacedCeiling* Ceiling = World->SpawnActor<AHB_PlacedCeiling>(SpawnParams);
	AHB_PlacedWall* Wall = World->SpawnActor<AHB_PlacedWall>(SpawnParams);
	if (!TestNotNull(TEXT("Ceiling 必须有效"), Ceiling) || !TestNotNull(TEXT("Wall 必须有效"), Wall))
	{
		World->DestroyWorld(false);
		return false;
	}

	Ceiling->SetCutawayHidden(true);
	Wall->SetCutawayHidden(true);
	TestTrue(TEXT("Ceiling 剖切隐藏激活"), Ceiling->IsCutawayHidden());
	TestTrue(TEXT("Wall 剖切隐藏激活"), Wall->IsCutawayHidden());

	// 模拟关闭剖切（如按下 H 键或通过 ViewModel/UI 切换完整视图）
	Ceiling->SetCutawayHidden(false);
	Wall->SetCutawayHidden(false);
	TestFalse(TEXT("关闭剖切后 Ceiling 不再处于隐藏状态"), Ceiling->IsCutawayHidden());
	TestFalse(TEXT("关闭剖切后 Wall 不再处于隐藏状态"), Wall->IsCutawayHidden());

	if (UStaticMeshComponent* CeilingSMC = Ceiling->FindComponentByClass<UStaticMeshComponent>())
	{
		TestFalse(TEXT("Ceiling SMC 在游戏中必须可见"), CeilingSMC->bHiddenInGame);
		TestEqual(TEXT("Ceiling SMC 碰撞通道必须为 Block 允许拆除与拾起"), CeilingSMC->GetCollisionResponseToChannel(ECC_Visibility), ECR_Block);
	}
	if (UStaticMeshComponent* WallSMC = Wall->FindComponentByClass<UStaticMeshComponent>())
	{
		TestFalse(TEXT("Wall SMC 在游戏中必须可见"), WallSMC->bHiddenInGame);
		TestEqual(TEXT("Wall SMC 碰撞通道必须为 Block 允许拆除与拾起"), WallSMC->GetCollisionResponseToChannel(ECC_Visibility), ECR_Block);
	}

	World->DestroyWorld(false);
	return true;
}

// -----------------------------------------------------------------------------
// 测试 6：级联子物体放置与父物体 SnapProvider 预注册及回滚验证 (HB-WP2)
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_PlacementAudit_CascadeChildSnapPreRegistration,
	"HomelandBuilder.Audit.CascadeChildSnapPreRegistration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_PlacementAudit_CascadeChildSnapPreRegistration::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = FHB_TestScaffolding::CreateTestWorld(NM_ListenServer);
	if (!TestNotNull(TEXT("World"), World)) return false;

	const FGuid ParcelGuid = FGuid::NewGuid();
	AParcelRuntimeActor* Parcel = FHB_TestScaffolding::CreateTestParcel(World, ParcelGuid, 1000);
	if (!TestNotNull(TEXT("Parcel"), Parcel))
	{
		FHB_TestScaffolding::DestroyTestWorld(World);
		return false;
	}

	FParcelDefinition ParcelDef = Parcel->GetParcelDefinition();
	ParcelDef.Boundary.bClosed = true;
	ParcelDef.Boundary.Points.Add(FParcelBoundaryPoint(FVector2D(-20000.f, -20000.f), 0.f));
	ParcelDef.Boundary.Points.Add(FParcelBoundaryPoint(FVector2D(20000.f, -20000.f), 0.f));
	ParcelDef.Boundary.Points.Add(FParcelBoundaryPoint(FVector2D(20000.f, 20000.f), 0.f));
	ParcelDef.Boundary.Points.Add(FParcelBoundaryPoint(FVector2D(-20000.f, 20000.f), 0.f));
	Parcel->SetParcelDefinition(ParcelDef);

	UHB_BuildAuthorityService* Authority = World->GetSubsystem<UHB_BuildAuthorityService>();
	UHB_SnapRegistry* SnapReg = World->GetSubsystem<UHB_SnapRegistry>();
	if (!TestNotNull(TEXT("Authority"), Authority) || !TestNotNull(TEXT("SnapReg"), SnapReg))
	{
		FHB_TestScaffolding::DestroyTestWorld(World);
		return false;
	}

	UBuildingAssetDefinition* TableDef = LoadObject<UBuildingAssetDefinition>(nullptr, TEXT("/HomelandBuilder/Data/Buildings/DA_HB_Table.DA_HB_Table"));
	UBuildingAssetDefinition* TableDecorDef = LoadObject<UBuildingAssetDefinition>(nullptr, TEXT("/HomelandBuilder/Data/Buildings/DA_HB_TableDecor.DA_HB_TableDecor"));
	if (!TestNotNull(TEXT("DA_HB_Table"), TableDef) || !TestNotNull(TEXT("DA_HB_TableDecor"), TableDecorDef))
	{
		FHB_TestScaffolding::DestroyTestWorld(World);
		return false;
	}

	// 1. 成功路径：父物体（桌子）放置带有级联子物体（桌饰），预注册使子物体校验通过
	const FPlacedObjectId TableId(FGuid::NewGuid());
	const FPlacedObjectId DecorId(FGuid::NewGuid());

	FBuildAuthorityPlacementRequest Req;
	Req.ParcelId = FParcelId(ParcelGuid);
	Req.ObjectId = TableId;
	Req.AssetId = TableDef->GetPrimaryAssetId();
	Req.RequestedTransform.Location = FVector(0.f, 0.f, 0.f);
	Req.RequestedTransform.Rotation = FRotator::ZeroRotator;
	Req.RequestedTransform.Scale3D = FVector::OneVector;
	Req.ClientRevision = 0;

	FPlacedObjectRecord ChildRecord;
	ChildRecord.ParcelId = FParcelId(ParcelGuid);
	ChildRecord.ObjectId = DecorId;
	ChildRecord.AssetId = TableDecorDef->GetPrimaryAssetId();
	ChildRecord.Transform.Location = FVector(0.f, 0.f, 49.f); // 匹配 Table_Top_Center socket
	ChildRecord.Transform.Rotation = FRotator::ZeroRotator;
	ChildRecord.Transform.Scale3D = FVector::OneVector;
	Req.CascadeChildren.Add(ChildRecord);

	TestFalse(TEXT("放置前 Table 不应在 SnapRegistry 中注册"), SnapReg->IsProviderRegistered(TableId.Value));

	int32 OutServerRevision = 0;
	FBuildResult Result = Authority->TryApplySystemPlacement(Req, OutServerRevision);
	TestTrue(TEXT("带有级联桌饰的桌子放置必须成功"), Result.bSuccess);
	TestTrue(TEXT("放置成功后 Table 必须已在 SnapRegistry 注册"), SnapReg->IsProviderRegistered(TableId.Value));

	const UHB_BuildReplicationComponent* RepComp = Parcel->GetBuildReplicationComponent();
	if (TestNotNull(TEXT("RepComp"), RepComp))
	{
		FPlacedObjectRecord FoundParent, FoundChild;
		TestTrue(TEXT("RepComp 中必须存在 Table"), RepComp->FindRecord(TableId, FoundParent));
		TestTrue(TEXT("RepComp 中必须存在 TableDecor"), RepComp->FindRecord(DecorId, FoundChild));
	}

	// 2. 失败回滚路径：子物体位置非法时，父物体预注册必须被安全清理回滚
	const FPlacedObjectId Table2Id(FGuid::NewGuid());
	const FPlacedObjectId Decor2Id(FGuid::NewGuid());

	FBuildAuthorityPlacementRequest ReqFail;
	ReqFail.ParcelId = FParcelId(ParcelGuid);
	ReqFail.ObjectId = Table2Id;
	ReqFail.AssetId = TableDef->GetPrimaryAssetId();
	ReqFail.RequestedTransform.Location = FVector(1000.f, 0.f, 0.f);
	ReqFail.RequestedTransform.Rotation = FRotator::ZeroRotator;
	ReqFail.RequestedTransform.Scale3D = FVector::OneVector;
	ReqFail.ClientRevision = RepComp ? RepComp->GetLayoutRevision() : 0;

	FPlacedObjectRecord ChildRecordFail;
	ChildRecordFail.ParcelId = FParcelId(ParcelGuid);
	ChildRecordFail.ObjectId = Decor2Id;
	ChildRecordFail.AssetId = TableDecorDef->GetPrimaryAssetId();
	ChildRecordFail.Transform.Location = FVector(8000.f, 8000.f, 8000.f); // 极其偏离插槽，必然被 RequireSnap 拒绝
	ChildRecordFail.Transform.Rotation = FRotator::ZeroRotator;
	ChildRecordFail.Transform.Scale3D = FVector::OneVector;
	ReqFail.CascadeChildren.Add(ChildRecordFail);

	int32 OutServerRevision2 = 0;
	FBuildResult ResultFail = Authority->TryApplySystemPlacement(ReqFail, OutServerRevision2);
	TestFalse(TEXT("非法子物体位置必须导致整体放置失败"), ResultFail.bSuccess);
	TestFalse(TEXT("放置失败后 Table2 必须已从 SnapRegistry 中安全注销回滚"), SnapReg->IsProviderRegistered(Table2Id.Value));

	FHB_TestScaffolding::DestroyTestWorld(World);
	return true;
}

// -----------------------------------------------------------------------------
// 测试 7：级联子物体移动与父物体 Socket 坐标实时刷新及回滚验证 (HB-WP2)
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_PlacementAudit_CascadeMoveSnapTransformUpdate,
	"HomelandBuilder.Audit.CascadeMoveSnapTransformUpdate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_PlacementAudit_CascadeMoveSnapTransformUpdate::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = FHB_TestScaffolding::CreateTestWorld(NM_ListenServer);
	if (!TestNotNull(TEXT("World"), World)) return false;

	const FGuid ParcelGuid = FGuid::NewGuid();
	AParcelRuntimeActor* Parcel = FHB_TestScaffolding::CreateTestParcel(World, ParcelGuid, 1000);
	if (!TestNotNull(TEXT("Parcel"), Parcel))
	{
		FHB_TestScaffolding::DestroyTestWorld(World);
		return false;
	}

	FParcelDefinition ParcelDef = Parcel->GetParcelDefinition();
	ParcelDef.Boundary.bClosed = true;
	ParcelDef.Boundary.Points.Add(FParcelBoundaryPoint(FVector2D(-20000.f, -20000.f), 0.f));
	ParcelDef.Boundary.Points.Add(FParcelBoundaryPoint(FVector2D(20000.f, -20000.f), 0.f));
	ParcelDef.Boundary.Points.Add(FParcelBoundaryPoint(FVector2D(20000.f, 20000.f), 0.f));
	ParcelDef.Boundary.Points.Add(FParcelBoundaryPoint(FVector2D(-20000.f, 20000.f), 0.f));
	Parcel->SetParcelDefinition(ParcelDef);

	UHB_BuildAuthorityService* Authority = World->GetSubsystem<UHB_BuildAuthorityService>();
	UHB_SnapRegistry* SnapReg = World->GetSubsystem<UHB_SnapRegistry>();
	UHB_BuildReplicationComponent* RepComp = Parcel->GetBuildReplicationComponent();
	if (!TestNotNull(TEXT("Authority"), Authority) || !TestNotNull(TEXT("SnapReg"), SnapReg) || !TestNotNull(TEXT("RepComp"), RepComp))
	{
		FHB_TestScaffolding::DestroyTestWorld(World);
		return false;
	}

	UBuildingAssetDefinition* TableDef = LoadObject<UBuildingAssetDefinition>(nullptr, TEXT("/HomelandBuilder/Data/Buildings/DA_HB_Table.DA_HB_Table"));
	UBuildingAssetDefinition* TableDecorDef = LoadObject<UBuildingAssetDefinition>(nullptr, TEXT("/HomelandBuilder/Data/Buildings/DA_HB_TableDecor.DA_HB_TableDecor"));
	if (!TestNotNull(TEXT("DA_HB_Table"), TableDef) || !TestNotNull(TEXT("DA_HB_TableDecor"), TableDecorDef))
	{
		FHB_TestScaffolding::DestroyTestWorld(World);
		return false;
	}

	// 1. 初始放置桌子与桌饰
	const FPlacedObjectId TableId(FGuid::NewGuid());
	const FPlacedObjectId DecorId(FGuid::NewGuid());

	FBuildAuthorityPlacementRequest Req;
	Req.ParcelId = FParcelId(ParcelGuid);
	Req.ObjectId = TableId;
	Req.AssetId = TableDef->GetPrimaryAssetId();
	Req.RequestedTransform.Location = FVector(100.f, 200.f, 0.f);
	Req.RequestedTransform.Rotation = FRotator::ZeroRotator;
	Req.RequestedTransform.Scale3D = FVector::OneVector;
	Req.ClientRevision = 0;

	FPlacedObjectRecord ChildRecord;
	ChildRecord.ParcelId = FParcelId(ParcelGuid);
	ChildRecord.ObjectId = DecorId;
	ChildRecord.AssetId = TableDecorDef->GetPrimaryAssetId();
	ChildRecord.Transform.Location = FVector(100.f, 200.f, 49.f);
	ChildRecord.Transform.Rotation = FRotator::ZeroRotator;
	ChildRecord.Transform.Scale3D = FVector::OneVector;
	Req.CascadeChildren.Add(ChildRecord);

	int32 OutPlaceRev = 0;
	FBuildResult PlaceResult = Authority->TryApplySystemPlacement(Req, OutPlaceRev);
	TestTrue(TEXT("初始桌子与桌饰放置成功"), PlaceResult.bSuccess);

	// 2. 正常移动：将桌子从 (100, 200, 0) 移至 (600, 200, 0)，桌饰随动移至 (600, 200, 49)
	FBuildAuthorityMoveRequest MoveReq;
	MoveReq.ParcelId = FParcelId(ParcelGuid);
	MoveReq.ObjectId = TableId;
	MoveReq.NewTransform.Location = FVector(600.f, 200.f, 0.f);
	MoveReq.NewTransform.Rotation = FRotator::ZeroRotator;
	MoveReq.NewTransform.Scale3D = FVector::OneVector;
	MoveReq.ClientRevision = RepComp->GetLayoutRevision();

	FPlacedObjectRecord MovedDecor = ChildRecord;
	MovedDecor.Transform.Location = FVector(600.f, 200.f, 49.f);
	MoveReq.CascadeMovedChildren.Add(MovedDecor);

	int32 OutMoveRev = 0;
	FBuildResult MoveResult = Authority->TryApplyMove(MoveReq, nullptr, OutMoveRev);
	TestTrue(TEXT("带有级联附着物的移动必须成功"), MoveResult.bSuccess);

	FPlacedObjectRecord TableRec, DecorRec;
	TestTrue(TEXT("获取 Table 新 Record"), RepComp->FindRecord(TableId, TableRec));
	TestTrue(TEXT("获取 Decor 新 Record"), RepComp->FindRecord(DecorId, DecorRec));
	TestEqual(TEXT("Table 新坐标 X 必须为 600"), TableRec.Transform.Location.X, 600.0, 1e-2);
	TestEqual(TEXT("Decor 新坐标 X 必须为 600"), DecorRec.Transform.Location.X, 600.0, 1e-2);

	// 3. 失败移动与 SnapTransform 回滚：尝试将桌子移至 (1200, 200, 0)，但桌饰指定了脱离插槽的非法坐标
	FBuildAuthorityMoveRequest FailMoveReq;
	FailMoveReq.ParcelId = FParcelId(ParcelGuid);
	FailMoveReq.ObjectId = TableId;
	FailMoveReq.NewTransform.Location = FVector(1200.f, 200.f, 0.f);
	FailMoveReq.NewTransform.Rotation = FRotator::ZeroRotator;
	FailMoveReq.NewTransform.Scale3D = FVector::OneVector;
	FailMoveReq.ClientRevision = RepComp->GetLayoutRevision();

	FPlacedObjectRecord IllegalMovedDecor = DecorRec;
	IllegalMovedDecor.Transform.Location = FVector(9999.f, 9999.f, 9999.f);
	FailMoveReq.CascadeMovedChildren.Add(IllegalMovedDecor);

	int32 OutFailRev = 0;
	FBuildResult FailMoveResult = Authority->TryApplyMove(FailMoveReq, nullptr, OutFailRev);
	TestFalse(TEXT("子物体脱离基座插槽时移动必须失败"), FailMoveResult.bSuccess);

	// 校验 SnapRegistry 中父物体的 Socket Transform 已回滚至 (600, 200, 0)，绝不能遗留在 (1200, 200, 0)
	FHB_SnapSocketHandle TopSocketHandle(TableId.Value, 0);
	FTransform SocketWorldT;
	if (TestTrue(TEXT("Table SocketWorldTransform 应可查询"), SnapReg->GetSocketWorldTransform(TopSocketHandle, SocketWorldT)))
	{
		TestEqual(TEXT("回滚后 Table Socket X 坐标必须保持在 600.0"), SocketWorldT.GetLocation().X, 600.0, 1e-2);
	}

	FHB_TestScaffolding::DestroyTestWorld(World);
	return true;
}

// -----------------------------------------------------------------------------
// 测试 8：三层及以上级联放置递进预注册与失败回滚 (Multi-tier Cascade Snap Pre-registration)
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_PlacementAudit_MultiTierCascadeSnapPreRegistration,
	"HomelandBuilder.Audit.MultiTierCascadeSnapPreRegistration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_PlacementAudit_MultiTierCascadeSnapPreRegistration::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = FHB_TestScaffolding::CreateTestWorld(NM_ListenServer);
	if (!TestNotNull(TEXT("World"), World)) return false;

	const FGuid ParcelGuid = FGuid::NewGuid();
	AParcelRuntimeActor* Parcel = FHB_TestScaffolding::CreateTestParcel(World, ParcelGuid, 1000);
	if (!TestNotNull(TEXT("Parcel"), Parcel))
	{
		FHB_TestScaffolding::DestroyTestWorld(World);
		return false;
	}

	FParcelDefinition ParcelDef = Parcel->GetParcelDefinition();
	ParcelDef.Boundary.bClosed = true;
	ParcelDef.Boundary.Points.Add(FParcelBoundaryPoint(FVector2D(-20000.f, -20000.f), 0.f));
	ParcelDef.Boundary.Points.Add(FParcelBoundaryPoint(FVector2D(20000.f, -20000.f), 0.f));
	ParcelDef.Boundary.Points.Add(FParcelBoundaryPoint(FVector2D(20000.f, 20000.f), 0.f));
	ParcelDef.Boundary.Points.Add(FParcelBoundaryPoint(FVector2D(-20000.f, 20000.f), 0.f));
	Parcel->SetParcelDefinition(ParcelDef);

	UHB_BuildAuthorityService* Authority = World->GetSubsystem<UHB_BuildAuthorityService>();
	UHB_SnapRegistry* SnapReg = World->GetSubsystem<UHB_SnapRegistry>();
	if (!TestNotNull(TEXT("Authority"), Authority) || !TestNotNull(TEXT("SnapReg"), SnapReg))
	{
		FHB_TestScaffolding::DestroyTestWorld(World);
		return false;
	}

	UBuildingAssetDefinition* WallDef = LoadObject<UBuildingAssetDefinition>(nullptr, TEXT("/HomelandBuilder/Data/Buildings/DA_HB_Wall.DA_HB_Wall"));
	UBuildingAssetDefinition* CeilingDef = LoadObject<UBuildingAssetDefinition>(nullptr, TEXT("/HomelandBuilder/Data/Buildings/DA_HB_Ceiling.DA_HB_Ceiling"));
	UBuildingAssetDefinition* CeilingDecorDef = LoadObject<UBuildingAssetDefinition>(nullptr, TEXT("/HomelandBuilder/Data/Buildings/DA_HB_CeilingDecor.DA_HB_CeilingDecor"));
	if (!TestNotNull(TEXT("DA_HB_Wall"), WallDef) || !TestNotNull(TEXT("DA_HB_Ceiling"), CeilingDef) || !TestNotNull(TEXT("DA_HB_CeilingDecor"), CeilingDecorDef))
	{
		FHB_TestScaffolding::DestroyTestWorld(World);
		return false;
	}

	// 1. 三层级联成功放置：Wall (Level 1) -> Ceiling (Level 2) -> CeilingDecor (Level 3)
	const FPlacedObjectId WallId(FGuid::NewGuid());
	const FPlacedObjectId CeilingId(FGuid::NewGuid());
	const FPlacedObjectId DecorId(FGuid::NewGuid());

	FBuildAuthorityPlacementRequest Req;
	Req.ParcelId = FParcelId(ParcelGuid);
	Req.ObjectId = WallId;
	Req.AssetId = WallDef->GetPrimaryAssetId();
	Req.RequestedTransform.Location = FVector(100.f, 200.f, 0.f);
	Req.RequestedTransform.Rotation = FRotator::ZeroRotator;
	Req.RequestedTransform.Scale3D = FVector::OneVector;
	Req.ClientRevision = 0;

	// Child 1: Ceiling (位于 Wall 顶端向室内偏移 -190cm 插槽: Y=200-190=10, Z=300)
	FPlacedObjectRecord CeilingRecord;
	CeilingRecord.ParcelId = FParcelId(ParcelGuid);
	CeilingRecord.ObjectId = CeilingId;
	CeilingRecord.AssetId = CeilingDef->GetPrimaryAssetId();
	CeilingRecord.Transform.Location = FVector(100.f, 10.f, 300.f);
	CeilingRecord.Transform.Rotation = FRotator::ZeroRotator;
	CeilingRecord.Transform.Scale3D = FVector::OneVector;
	Req.CascadeChildren.Add(CeilingRecord);

	// Child 2: CeilingDecor (位于 Ceiling 底面插槽: Y=10, Z=290)
	FPlacedObjectRecord DecorRecord;
	DecorRecord.ParcelId = FParcelId(ParcelGuid);
	DecorRecord.ObjectId = DecorId;
	DecorRecord.AssetId = CeilingDecorDef->GetPrimaryAssetId();
	DecorRecord.Transform.Location = FVector(100.f, 10.f, 290.f);
	DecorRecord.Transform.Rotation = FRotator::ZeroRotator;
	DecorRecord.Transform.Scale3D = FVector::OneVector;
	Req.CascadeChildren.Add(DecorRecord);

	TestFalse(TEXT("放置前 Wall 不应在 SnapRegistry 注册"), SnapReg->IsProviderRegistered(WallId.Value));
	TestFalse(TEXT("放置前 Ceiling 不应在 SnapRegistry 注册"), SnapReg->IsProviderRegistered(CeilingId.Value));

	int32 OutServerRevision = 0;
	FBuildResult Result = Authority->TryApplySystemPlacement(Req, OutServerRevision);
	TestTrue(TEXT("三层级联放置必须成功"), Result.bSuccess);
	TestTrue(TEXT("放置成功后 Wall 必须已在 SnapRegistry 注册"), SnapReg->IsProviderRegistered(WallId.Value));
	TestTrue(TEXT("放置成功后 Ceiling 必须已在 SnapRegistry 注册"), SnapReg->IsProviderRegistered(CeilingId.Value));

	const UHB_BuildReplicationComponent* RepComp = Parcel->GetBuildReplicationComponent();
	if (TestNotNull(TEXT("RepComp"), RepComp))
	{
		FPlacedObjectRecord Rec1, Rec2, Rec3;
		TestTrue(TEXT("RepComp 中存在 Wall"), RepComp->FindRecord(WallId, Rec1));
		TestTrue(TEXT("RepComp 中存在 Ceiling"), RepComp->FindRecord(CeilingId, Rec2));
		TestTrue(TEXT("RepComp 中存在 CeilingDecor"), RepComp->FindRecord(DecorId, Rec3));
	}

	// 2. 失败回滚路径：第三层孙物体坐标非法时，所有祖先与父物体预注册均回滚注销
	const FPlacedObjectId Wall2Id(FGuid::NewGuid());
	const FPlacedObjectId Ceiling2Id(FGuid::NewGuid());
	const FPlacedObjectId Decor2Id(FGuid::NewGuid());

	FBuildAuthorityPlacementRequest ReqFail;
	ReqFail.ParcelId = FParcelId(ParcelGuid);
	ReqFail.ObjectId = Wall2Id;
	ReqFail.AssetId = WallDef->GetPrimaryAssetId();
	ReqFail.RequestedTransform.Location = FVector(1000.f, 0.f, 0.f);
	ReqFail.RequestedTransform.Rotation = FRotator::ZeroRotator;
	ReqFail.RequestedTransform.Scale3D = FVector::OneVector;
	ReqFail.ClientRevision = RepComp ? RepComp->GetLayoutRevision() : 0;

	FPlacedObjectRecord Ceiling2Record;
	Ceiling2Record.ParcelId = FParcelId(ParcelGuid);
	Ceiling2Record.ObjectId = Ceiling2Id;
	Ceiling2Record.AssetId = CeilingDef->GetPrimaryAssetId();
	Ceiling2Record.Transform.Location = FVector(1000.f, -190.f, 300.f);
	Ceiling2Record.Transform.Rotation = FRotator::ZeroRotator;
	Ceiling2Record.Transform.Scale3D = FVector::OneVector;
	ReqFail.CascadeChildren.Add(Ceiling2Record);

	FPlacedObjectRecord Decor2Record;
	Decor2Record.ParcelId = FParcelId(ParcelGuid);
	Decor2Record.ObjectId = Decor2Id;
	Decor2Record.AssetId = CeilingDecorDef->GetPrimaryAssetId();
	Decor2Record.Transform.Location = FVector(8888.f, 8888.f, 8888.f); // 非法位置
	Decor2Record.Transform.Rotation = FRotator::ZeroRotator;
	Decor2Record.Transform.Scale3D = FVector::OneVector;
	ReqFail.CascadeChildren.Add(Decor2Record);

	int32 OutServerRevision2 = 0;
	FBuildResult ResultFail = Authority->TryApplySystemPlacement(ReqFail, OutServerRevision2);
	TestFalse(TEXT("第三层物体非法时整体放置必须失败"), ResultFail.bSuccess);
	TestFalse(TEXT("放置失败后 Wall2 必须从 SnapRegistry 注销回滚"), SnapReg->IsProviderRegistered(Wall2Id.Value));
	TestFalse(TEXT("放置失败后 Ceiling2 必须从 SnapRegistry 注销回滚"), SnapReg->IsProviderRegistered(Ceiling2Id.Value));

	FHB_TestScaffolding::DestroyTestWorld(World);
	return true;
}

// -----------------------------------------------------------------------------
// 测试 9：三层及以上级联移动递进坐标刷新与失败回滚 (Multi-tier Cascade Move Transform Update)
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_PlacementAudit_MultiTierCascadeMoveTransformUpdate,
	"HomelandBuilder.Audit.MultiTierCascadeMoveTransformUpdate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_PlacementAudit_MultiTierCascadeMoveTransformUpdate::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = FHB_TestScaffolding::CreateTestWorld(NM_ListenServer);
	if (!TestNotNull(TEXT("World"), World)) return false;

	const FGuid ParcelGuid = FGuid::NewGuid();
	AParcelRuntimeActor* Parcel = FHB_TestScaffolding::CreateTestParcel(World, ParcelGuid, 1000);
	if (!TestNotNull(TEXT("Parcel"), Parcel))
	{
		FHB_TestScaffolding::DestroyTestWorld(World);
		return false;
	}

	FParcelDefinition ParcelDef = Parcel->GetParcelDefinition();
	ParcelDef.Boundary.bClosed = true;
	ParcelDef.Boundary.Points.Add(FParcelBoundaryPoint(FVector2D(-20000.f, -20000.f), 0.f));
	ParcelDef.Boundary.Points.Add(FParcelBoundaryPoint(FVector2D(20000.f, -20000.f), 0.f));
	ParcelDef.Boundary.Points.Add(FParcelBoundaryPoint(FVector2D(20000.f, 20000.f), 0.f));
	ParcelDef.Boundary.Points.Add(FParcelBoundaryPoint(FVector2D(-20000.f, 20000.f), 0.f));
	Parcel->SetParcelDefinition(ParcelDef);

	UHB_BuildAuthorityService* Authority = World->GetSubsystem<UHB_BuildAuthorityService>();
	UHB_SnapRegistry* SnapReg = World->GetSubsystem<UHB_SnapRegistry>();
	UHB_BuildReplicationComponent* RepComp = Parcel->GetBuildReplicationComponent();
	if (!TestNotNull(TEXT("Authority"), Authority) || !TestNotNull(TEXT("SnapReg"), SnapReg) || !TestNotNull(TEXT("RepComp"), RepComp))
	{
		FHB_TestScaffolding::DestroyTestWorld(World);
		return false;
	}

	UBuildingAssetDefinition* WallDef = LoadObject<UBuildingAssetDefinition>(nullptr, TEXT("/HomelandBuilder/Data/Buildings/DA_HB_Wall.DA_HB_Wall"));
	UBuildingAssetDefinition* CeilingDef = LoadObject<UBuildingAssetDefinition>(nullptr, TEXT("/HomelandBuilder/Data/Buildings/DA_HB_Ceiling.DA_HB_Ceiling"));
	UBuildingAssetDefinition* CeilingDecorDef = LoadObject<UBuildingAssetDefinition>(nullptr, TEXT("/HomelandBuilder/Data/Buildings/DA_HB_CeilingDecor.DA_HB_CeilingDecor"));
	if (!TestNotNull(TEXT("DA_HB_Wall"), WallDef) || !TestNotNull(TEXT("DA_HB_Ceiling"), CeilingDef) || !TestNotNull(TEXT("DA_HB_CeilingDecor"), CeilingDecorDef))
	{
		FHB_TestScaffolding::DestroyTestWorld(World);
		return false;
	}

	// 1. 初始放置三层结构
	const FPlacedObjectId WallId(FGuid::NewGuid());
	const FPlacedObjectId CeilingId(FGuid::NewGuid());
	const FPlacedObjectId DecorId(FGuid::NewGuid());

	FBuildAuthorityPlacementRequest Req;
	Req.ParcelId = FParcelId(ParcelGuid);
	Req.ObjectId = WallId;
	Req.AssetId = WallDef->GetPrimaryAssetId();
	Req.RequestedTransform.Location = FVector(100.f, 200.f, 0.f);
	Req.RequestedTransform.Rotation = FRotator::ZeroRotator;
	Req.RequestedTransform.Scale3D = FVector::OneVector;
	Req.ClientRevision = 0;

	FPlacedObjectRecord CeilingRecord;
	CeilingRecord.ParcelId = FParcelId(ParcelGuid);
	CeilingRecord.ObjectId = CeilingId;
	CeilingRecord.AssetId = CeilingDef->GetPrimaryAssetId();
	CeilingRecord.Transform.Location = FVector(100.f, 10.f, 300.f);
	CeilingRecord.Transform.Rotation = FRotator::ZeroRotator;
	CeilingRecord.Transform.Scale3D = FVector::OneVector;
	Req.CascadeChildren.Add(CeilingRecord);

	FPlacedObjectRecord DecorRecord;
	DecorRecord.ParcelId = FParcelId(ParcelGuid);
	DecorRecord.ObjectId = DecorId;
	DecorRecord.AssetId = CeilingDecorDef->GetPrimaryAssetId();
	DecorRecord.Transform.Location = FVector(100.f, 10.f, 290.f);
	DecorRecord.Transform.Rotation = FRotator::ZeroRotator;
	DecorRecord.Transform.Scale3D = FVector::OneVector;
	Req.CascadeChildren.Add(DecorRecord);

	int32 OutPlaceRev = 0;
	FBuildResult PlaceResult = Authority->TryApplySystemPlacement(Req, OutPlaceRev);
	TestTrue(TEXT("初始三层放置成功"), PlaceResult.bSuccess);

	// 2. 正常移动：将 Wall 从 (100, 200, 0) 移至 (600, 200, 0)，Ceiling 随动至 (600, 10, 300)，Decor 随动至 (600, 10, 290)
	FBuildAuthorityMoveRequest MoveReq;
	MoveReq.ParcelId = FParcelId(ParcelGuid);
	MoveReq.ObjectId = WallId;
	MoveReq.NewTransform.Location = FVector(600.f, 200.f, 0.f);
	MoveReq.NewTransform.Rotation = FRotator::ZeroRotator;
	MoveReq.NewTransform.Scale3D = FVector::OneVector;
	MoveReq.ClientRevision = RepComp->GetLayoutRevision();

	FPlacedObjectRecord MovedCeiling = CeilingRecord;
	MovedCeiling.Transform.Location = FVector(600.f, 10.f, 300.f);
	MoveReq.CascadeMovedChildren.Add(MovedCeiling);

	FPlacedObjectRecord MovedDecor = DecorRecord;
	MovedDecor.Transform.Location = FVector(600.f, 10.f, 290.f);
	MoveReq.CascadeMovedChildren.Add(MovedDecor);

	int32 OutMoveRev = 0;
	FBuildResult MoveResult = Authority->TryApplyMove(MoveReq, nullptr, OutMoveRev);
	TestTrue(TEXT("三层级联移动必须成功"), MoveResult.bSuccess);

	FPlacedObjectRecord WallRec, CeilingRec, DecorRec;
	TestTrue(TEXT("获取 Wall 新 Record"), RepComp->FindRecord(WallId, WallRec));
	TestTrue(TEXT("获取 Ceiling 新 Record"), RepComp->FindRecord(CeilingId, CeilingRec));
	TestTrue(TEXT("获取 Decor 新 Record"), RepComp->FindRecord(DecorId, DecorRec));
	TestEqual(TEXT("Wall 新坐标 X 必须为 600"), WallRec.Transform.Location.X, 600.0, 1e-2);
	TestEqual(TEXT("Ceiling 新坐标 X 必须为 600"), CeilingRec.Transform.Location.X, 600.0, 1e-2);
	TestEqual(TEXT("Decor 新坐标 X 必须为 600"), DecorRec.Transform.Location.X, 600.0, 1e-2);

	// 3. 失败移动与 SnapTransform 回滚：尝试将 Wall 移至 (1200, 200, 0)，Ceiling 移至 (1200, 10, 300)，但 Decor 非法脱离
	FBuildAuthorityMoveRequest FailMoveReq;
	FailMoveReq.ParcelId = FParcelId(ParcelGuid);
	FailMoveReq.ObjectId = WallId;
	FailMoveReq.NewTransform.Location = FVector(1200.f, 200.f, 0.f);
	FailMoveReq.NewTransform.Rotation = FRotator::ZeroRotator;
	FailMoveReq.NewTransform.Scale3D = FVector::OneVector;
	FailMoveReq.ClientRevision = RepComp->GetLayoutRevision();

	FPlacedObjectRecord FailMovedCeiling = CeilingRec;
	FailMovedCeiling.Transform.Location = FVector(1200.f, 10.f, 300.f);
	FailMoveReq.CascadeMovedChildren.Add(FailMovedCeiling);

	FPlacedObjectRecord IllegalMovedDecor = DecorRec;
	IllegalMovedDecor.Transform.Location = FVector(9999.f, 9999.f, 9999.f);
	FailMoveReq.CascadeMovedChildren.Add(IllegalMovedDecor);

	int32 OutFailRev = 0;
	FBuildResult FailMoveResult = Authority->TryApplyMove(FailMoveReq, nullptr, OutFailRev);
	TestFalse(TEXT("第三层物体脱离插槽时移动必须失败"), FailMoveResult.bSuccess);

	// 校验 Wall 与 Ceiling 的 Socket Transform 均已回滚至 X=600，绝不遗留在 X=1200
	FHB_SnapSocketHandle WallSocketHandle(WallId.Value, 0);
	FTransform WallSocketWorldT;
	if (TestTrue(TEXT("Wall SocketWorldTransform 应可查询"), SnapReg->GetSocketWorldTransform(WallSocketHandle, WallSocketWorldT)))
	{
		TestEqual(TEXT("回滚后 Wall Socket X 坐标必须保持在 600.0"), WallSocketWorldT.GetLocation().X, 600.0, 1e-2);
	}

	FHB_SnapSocketHandle CeilingSocketHandle(CeilingId.Value, 0);
	FTransform CeilingSocketWorldT;
	if (TestTrue(TEXT("Ceiling SocketWorldTransform 应可查询"), SnapReg->GetSocketWorldTransform(CeilingSocketHandle, CeilingSocketWorldT)))
	{
		TestEqual(TEXT("回滚后 Ceiling Socket X 坐标必须保持在 600.0"), CeilingSocketWorldT.GetLocation().X, 600.0, 1e-2);
	}

	FHB_TestScaffolding::DestroyTestWorld(World);
	return true;
}

// -----------------------------------------------------------------------------
// 测试 10：三层及以上级联放置与移动的 Snap 偏移精确修正与布局原子性
// (Multi-tier Cascade Snap Transform Offset Resolution & Layout Consistency)
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_PlacementAudit_MultiTierCascadeSnapWithOffsetAndResolution,
	"HomelandBuilder.Audit.MultiTierCascadeSnapWithOffsetAndResolution",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_PlacementAudit_MultiTierCascadeSnapWithOffsetAndResolution::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = FHB_TestScaffolding::CreateTestWorld(NM_ListenServer);
	if (!TestNotNull(TEXT("World"), World)) return false;

	const FGuid ParcelGuid = FGuid::NewGuid();
	AParcelRuntimeActor* Parcel = FHB_TestScaffolding::CreateTestParcel(World, ParcelGuid, 1000);
	if (!TestNotNull(TEXT("Parcel"), Parcel))
	{
		FHB_TestScaffolding::DestroyTestWorld(World);
		return false;
	}

	FParcelDefinition ParcelDef = Parcel->GetParcelDefinition();
	ParcelDef.Boundary.bClosed = true;
	ParcelDef.Boundary.Points.Add(FParcelBoundaryPoint(FVector2D(-20000.f, -20000.f), 0.f));
	ParcelDef.Boundary.Points.Add(FParcelBoundaryPoint(FVector2D(20000.f, -20000.f), 0.f));
	ParcelDef.Boundary.Points.Add(FParcelBoundaryPoint(FVector2D(20000.f, 20000.f), 0.f));
	ParcelDef.Boundary.Points.Add(FParcelBoundaryPoint(FVector2D(-20000.f, 20000.f), 0.f));
	Parcel->SetParcelDefinition(ParcelDef);

	UHB_BuildAuthorityService* Authority = World->GetSubsystem<UHB_BuildAuthorityService>();
	UHB_SnapRegistry* SnapReg = World->GetSubsystem<UHB_SnapRegistry>();
	UHB_BuildReplicationComponent* RepComp = Parcel->GetBuildReplicationComponent();
	if (!TestNotNull(TEXT("Authority"), Authority) || !TestNotNull(TEXT("SnapReg"), SnapReg) || !TestNotNull(TEXT("RepComp"), RepComp))
	{
		FHB_TestScaffolding::DestroyTestWorld(World);
		return false;
	}

	UBuildingAssetDefinition* WallDef = LoadObject<UBuildingAssetDefinition>(nullptr, TEXT("/HomelandBuilder/Data/Buildings/DA_HB_Wall.DA_HB_Wall"));
	UBuildingAssetDefinition* CeilingDef = LoadObject<UBuildingAssetDefinition>(nullptr, TEXT("/HomelandBuilder/Data/Buildings/DA_HB_Ceiling.DA_HB_Ceiling"));
	UBuildingAssetDefinition* CeilingDecorDef = LoadObject<UBuildingAssetDefinition>(nullptr, TEXT("/HomelandBuilder/Data/Buildings/DA_HB_CeilingDecor.DA_HB_CeilingDecor"));
	if (!TestNotNull(TEXT("DA_HB_Wall"), WallDef) || !TestNotNull(TEXT("DA_HB_Ceiling"), CeilingDef) || !TestNotNull(TEXT("DA_HB_CeilingDecor"), CeilingDecorDef))
	{
		FHB_TestScaffolding::DestroyTestWorld(World);
		return false;
	}

	const FPlacedObjectId WallId(FGuid::NewGuid());
	const FPlacedObjectId CeilingId(FGuid::NewGuid());
	const FPlacedObjectId DecorId(FGuid::NewGuid());

	// 1. 级联放置带有微小偏移的 Ceiling 与 Decor（在 SearchDistance 容差内）
	FBuildAuthorityPlacementRequest Req;
	Req.ParcelId = FParcelId(ParcelGuid);
	Req.ObjectId = WallId;
	Req.AssetId = WallDef->GetPrimaryAssetId();
	Req.RequestedTransform.Location = FVector(100.f, 200.f, 0.f);
	Req.RequestedTransform.Rotation = FRotator::ZeroRotator;
	Req.RequestedTransform.Scale3D = FVector::OneVector;
	Req.ClientRevision = 0;

	// Ceiling 传入带偏移的坐标 (105, 13, 304)，真实插槽在 (100, 10, 300)
	FPlacedObjectRecord OffsetCeilingRecord;
	OffsetCeilingRecord.ParcelId = FParcelId(ParcelGuid);
	OffsetCeilingRecord.ObjectId = CeilingId;
	OffsetCeilingRecord.AssetId = CeilingDef->GetPrimaryAssetId();
	OffsetCeilingRecord.Transform.Location = FVector(105.f, 13.f, 304.f);
	OffsetCeilingRecord.Transform.Rotation = FRotator::ZeroRotator;
	OffsetCeilingRecord.Transform.Scale3D = FVector::OneVector;
	Req.CascadeChildren.Add(OffsetCeilingRecord);

	// Decor 传入带偏移的坐标 (103, 8, 293)，真实插槽在 (100, 10, 290)
	FPlacedObjectRecord OffsetDecorRecord;
	OffsetDecorRecord.ParcelId = FParcelId(ParcelGuid);
	OffsetDecorRecord.ObjectId = DecorId;
	OffsetDecorRecord.AssetId = CeilingDecorDef->GetPrimaryAssetId();
	OffsetDecorRecord.Transform.Location = FVector(103.f, 8.f, 293.f);
	OffsetDecorRecord.Transform.Rotation = FRotator::ZeroRotator;
	OffsetDecorRecord.Transform.Scale3D = FVector::OneVector;
	Req.CascadeChildren.Add(OffsetDecorRecord);

	int32 OutPlaceRev = 0;
	FBuildResult PlaceResult = Authority->TryApplySystemPlacement(Req, OutPlaceRev);
	TestTrue(TEXT("带偏移的三层级联放置应成功并通过吸附修正"), PlaceResult.bSuccess);

	// 校验 RepComp 中保存的记录已精确修正为吸附槽位坐标
	FPlacedObjectRecord SavedCeiling, SavedDecor;
	TestTrue(TEXT("RepComp 找到 Ceiling 记录"), RepComp->FindRecord(CeilingId, SavedCeiling));
	TestTrue(TEXT("RepComp 找到 Decor 记录"), RepComp->FindRecord(DecorId, SavedDecor));
	TestEqual(TEXT("Ceiling X 坐标修正为 100.0"), SavedCeiling.Transform.Location.X, 100.0, 1e-2);
	TestEqual(TEXT("Ceiling Y 坐标修正为 10.0"), SavedCeiling.Transform.Location.Y, 10.0, 1e-2);
	TestEqual(TEXT("Ceiling Z 坐标修正为 300.0"), SavedCeiling.Transform.Location.Z, 300.0, 1e-2);
	TestEqual(TEXT("Decor X 坐标修正为 100.0"), SavedDecor.Transform.Location.X, 100.0, 1e-2);
	TestEqual(TEXT("Decor Y 坐标修正为 10.0"), SavedDecor.Transform.Location.Y, 10.0, 1e-2);
	TestEqual(TEXT("Decor Z 坐标修正为 290.0"), SavedDecor.Transform.Location.Z, 290.0, 1e-2);

	// 2. 级联移动：Wall 移动至 (800, 200, 0)，子构件携带微小浮点偏移
	FBuildAuthorityMoveRequest MoveReq;
	MoveReq.ParcelId = FParcelId(ParcelGuid);
	MoveReq.ObjectId = WallId;
	MoveReq.NewTransform.Location = FVector(800.f, 200.f, 0.f);
	MoveReq.NewTransform.Rotation = FRotator::ZeroRotator;
	MoveReq.NewTransform.Scale3D = FVector::OneVector;
	MoveReq.ClientRevision = RepComp->GetLayoutRevision();

	FPlacedObjectRecord MoveCeilingRecord = SavedCeiling;
	MoveCeilingRecord.Transform.Location = FVector(804.f, 12.f, 303.f);
	MoveReq.CascadeMovedChildren.Add(MoveCeilingRecord);

	FPlacedObjectRecord MoveDecorRecord = SavedDecor;
	MoveDecorRecord.Transform.Location = FVector(802.f, 8.f, 292.f);
	MoveReq.CascadeMovedChildren.Add(MoveDecorRecord);

	int32 OutMoveRev = 0;
	FBuildResult MoveResult = Authority->TryApplyMove(MoveReq, nullptr, OutMoveRev);
	TestTrue(TEXT("带偏移的三层级联移动应成功并通过吸附修正"), MoveResult.bSuccess);

	FPlacedObjectRecord MovedWall, MovedCeiling, MovedDecor;
	TestTrue(TEXT("获取移动后 Wall 记录"), RepComp->FindRecord(WallId, MovedWall));
	TestTrue(TEXT("获取移动后 Ceiling 记录"), RepComp->FindRecord(CeilingId, MovedCeiling));
	TestTrue(TEXT("获取移动后 Decor 记录"), RepComp->FindRecord(DecorId, MovedDecor));
	TestEqual(TEXT("移动后 Wall X 坐标必须为 800.0"), MovedWall.Transform.Location.X, 800.0, 1e-2);
	TestEqual(TEXT("移动后 Ceiling X 坐标修正为 800.0"), MovedCeiling.Transform.Location.X, 800.0, 1e-2);
	TestEqual(TEXT("移动后 Ceiling Y 坐标修正为 10.0"), MovedCeiling.Transform.Location.Y, 10.0, 1e-2);
	TestEqual(TEXT("移动后 Ceiling Z 坐标修正为 300.0"), MovedCeiling.Transform.Location.Z, 300.0, 1e-2);
	TestEqual(TEXT("移动后 Decor X 坐标修正为 800.0"), MovedDecor.Transform.Location.X, 800.0, 1e-2);
	TestEqual(TEXT("移动后 Decor Y 坐标修正为 10.0"), MovedDecor.Transform.Location.Y, 10.0, 1e-2);
	TestEqual(TEXT("移动后 Decor Z 坐标修正为 290.0"), MovedDecor.Transform.Location.Z, 290.0, 1e-2);

	FHB_TestScaffolding::DestroyTestWorld(World);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
