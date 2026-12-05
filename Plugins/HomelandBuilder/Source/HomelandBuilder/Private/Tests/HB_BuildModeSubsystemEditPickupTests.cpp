// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Types/HB_Tags.h"
#include "GameFramework/PlayerController.h"
#include "Subsystems/HB_BridgeSubsystem.h"
#include "Subsystems/HB_BuildModeSubsystem.h"
#include "Components/HB_BuildRequestComponent.h"
#include "Tests/HB_TestScaffolding.h"

namespace
{
	FBuildTransform MakeEditPickupTestTransform(const FVector& Location, float YawDegrees)
	{
		FBuildTransform Transform;
		Transform.Location = Location;
		Transform.Rotation = FRotator(0.f, YawDegrees, 0.f);
		Transform.Scale3D = FVector::OneVector;
		return Transform;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_BuildModeSubsystemEditPickupDefaultsTest,
	"HomelandBuilder.BuildMode.EditPickupStateDefaultsAndCancelIsNoOp",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_BuildModeSubsystemEditPickupDefaultsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
	if (!TestNotNull(TEXT("LocalPlayer allocation"), LocalPlayer))
	{
		return false;
	}

	UHB_BuildModeSubsystem* Subsystem = NewObject<UHB_BuildModeSubsystem>(LocalPlayer);
	if (!TestNotNull(TEXT("Subsystem allocation"), Subsystem))
	{
		return false;
	}

	// 1) 默认状态：所有相关 flag 应为 false
	TestFalse(TEXT("Default not in build mode"), Subsystem->IsBuildModeActive());
	TestFalse(TEXT("Default not in build session"), Subsystem->IsBuildSessionActive());
	TestFalse(TEXT("Default not in edit pickup"), Subsystem->IsEditPickupActive());
	TestFalse(TEXT("Default not in demolish"), Subsystem->IsDemolishModeActive());
	TestNull(TEXT("Default no active asset"), Subsystem->GetActiveAssetDefinition());
	TestNull(TEXT("Default no camera actor"), Subsystem->GetBuildCameraActor());

	// 2) StopBuildMode（无前置 StartBuildMode）应是无副作用 + 不崩溃
	Subsystem->StopBuildMode();
	TestFalse(TEXT("After unconditional StopBuildMode: not active"), Subsystem->IsBuildModeActive());
	TestFalse(TEXT("After unconditional StopBuildMode: pickup still false"), Subsystem->IsEditPickupActive());

	// 3) EndBuildSession（无前置 StartBuildSession）应是无副作用 + 不崩溃
	Subsystem->EndBuildSession();
	TestFalse(TEXT("EndBuildSession on idle: still inactive"), Subsystem->IsBuildSessionActive());

	// 4) StartBuildMode → IsBuildModeActive 翻转；之后 StopBuildMode 还原
	Subsystem->StartBuildMode(nullptr);
	TestTrue(TEXT("StartBuildMode(nullptr) sets IsBuildModeActive"), Subsystem->IsBuildModeActive());
	TestFalse(TEXT("Pickup still false after StartBuildMode"), Subsystem->IsEditPickupActive());

	Subsystem->StopBuildMode();
	TestFalse(TEXT("StopBuildMode clears IsBuildModeActive"), Subsystem->IsBuildModeActive());
	TestFalse(TEXT("StopBuildMode clears pickup"), Subsystem->IsEditPickupActive());

	// 5) Demolish 切换不影响 Pickup
	Subsystem->StartBuildMode(nullptr);
	Subsystem->ToggleDemolishMode();
	TestTrue(TEXT("Demolish toggled on"), Subsystem->IsDemolishModeActive());
	TestFalse(TEXT("Pickup still false during demolish"), Subsystem->IsEditPickupActive());
	Subsystem->ToggleDemolishMode();
	TestFalse(TEXT("Demolish toggled off"), Subsystem->IsDemolishModeActive());
	Subsystem->StopBuildMode();

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_BuildModeSubsystemEditPickupAllowsPendingRefundPlacementTest,
	"HomelandBuilder.BuildMode.EditPickupAllowsPendingRefundPlacement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_BuildModeSubsystemEditPickupAllowsPendingRefundPlacementTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
	if (!TestNotNull(TEXT("LocalPlayer allocation"), LocalPlayer))
	{
		return false;
	}

	UHB_BuildModeSubsystem* Subsystem = NewObject<UHB_BuildModeSubsystem>(LocalPlayer);
	if (!TestNotNull(TEXT("Subsystem allocation"), Subsystem))
	{
		return false;
	}

	UBuildingAssetDefinition* Asset = NewObject<UBuildingAssetDefinition>(
		GetTransientPackage(),
		FName(TEXT("DA_EditPickupPendingRefund")));
	if (!TestNotNull(TEXT("Asset allocation"), Asset))
	{
		return false;
	}

	const FPrimaryAssetId AssetId = Asset->GetPrimaryAssetId();
	const FParcelId ParcelId(FGuid::NewGuid());
	const FPlacedObjectId ObjectId(FGuid::NewGuid());
	const FBuildTransform Transform = MakeEditPickupTestTransform(FVector(100.f, 200.f, 30.f), 90.f);
	const int32 VariantBits = 7;

	Subsystem->ActiveAssetDefinition = Asset;
	Subsystem->CurrentPlacementRequest.ParcelId = ParcelId;
	Subsystem->CurrentPlacementRequest.AssetId = AssetId;
	Subsystem->CurrentPlacementRequest.RequestedTransform = Transform;
	Subsystem->CurrentPlacementRequest.VariantBits = VariantBits;
	Subsystem->CurrentValidation.bCanPlace = true;
	Subsystem->CurrentValidation.FinalResult = EBuildValidationResult::Valid;

	TestFalse(TEXT("Normal placement without a PC/backpack is still not affordable"),
		Subsystem->CanAffordActiveAssetPlacement(nullptr));
	TestNull(TEXT("Normal placement without affordability should not create command"),
		Subsystem->CreatePlaceObjectCommand());

	FPlacedObjectRecord PickedRecord;
	PickedRecord.ParcelId = ParcelId;
	PickedRecord.ObjectId = ObjectId;
	PickedRecord.AssetId = AssetId;
	PickedRecord.Transform = Transform;
	PickedRecord.VariantBits = VariantBits;

	Subsystem->PickupOriginalRecord = PickedRecord;
	Subsystem->bEditPickupActive = true;

	TestTrue(TEXT("Pickup placement allows same asset while removal refund is pending"),
		Subsystem->CanAffordActiveAssetPlacement(nullptr));

	UPlaceObjectBuildCommand* PlaceCommand = Subsystem->CreatePlaceObjectCommand();
	TestNotNull(TEXT("Pickup placement can create command before inventory refund is locally visible"), PlaceCommand);
	if (PlaceCommand)
	{
		TestTrue(TEXT("Command asset matches picked asset"), PlaceCommand->Command.AssetId == AssetId);
		TestEqual(TEXT("Command variant matches picked record"), PlaceCommand->Command.VariantBits, VariantBits);
	}

	UBuildingAssetDefinition* OtherAsset = NewObject<UBuildingAssetDefinition>(
		GetTransientPackage(),
		FName(TEXT("DA_EditPickupOtherAsset")));
	if (!TestNotNull(TEXT("Other asset allocation"), OtherAsset))
	{
		return false;
	}

	Subsystem->ActiveAssetDefinition = OtherAsset;
	TestFalse(TEXT("Pickup affordability bypass only applies to the picked asset"),
		Subsystem->CanAffordActiveAssetPlacement(nullptr));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_BuildModeSubsystemSessionLifecycleSafetyTest,
	"HomelandBuilder.BuildMode.BuildSessionLifecycleNoCrashWithoutPC",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_BuildModeSubsystemSessionLifecycleSafetyTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
	UHB_BuildModeSubsystem* Subsystem = NewObject<UHB_BuildModeSubsystem>(LocalPlayer);
	if (!TestNotNull(TEXT("Subsystem allocation"), Subsystem))
	{
		return false;
	}

	// 没有 PlayerController + 没有 World 时调 StartBuildSession 应安全 early-out 不崩溃。
	Subsystem->StartBuildSession(nullptr);
	TestFalse(TEXT("StartBuildSession aborts when no PC available"), Subsystem->IsBuildSessionActive());

	// EndBuildSession 在没有进入会话时也是 no-op
	Subsystem->EndBuildSession();
	TestFalse(TEXT("EndBuildSession is safe when not in session"), Subsystem->IsBuildSessionActive());

	// 走完一遍 StartBuildMode + StopBuildMode 不应触发 EndBuildSession 副作用（因为从未进入会话）
	Subsystem->StartBuildMode(nullptr);
	Subsystem->StopBuildMode();
	TestFalse(TEXT("Session never opened: still inactive"), Subsystem->IsBuildSessionActive());
	TestFalse(TEXT("BuildMode cleared"), Subsystem->IsBuildModeActive());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_BuildModeSubsystemTableCascadeAttachmentsTest,
	"HomelandBuilder.BuildMode.TableAndDecorCascadeAttachmentFlow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_BuildModeSubsystemTableCascadeAttachmentsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
	UHB_BuildModeSubsystem* Subsystem = NewObject<UHB_BuildModeSubsystem>(LocalPlayer);
	if (!TestNotNull(TEXT("Subsystem 实例化"), Subsystem))
	{
		return false;
	}

	UHB_BuildRequestComponent* DummyReq = NewObject<UHB_BuildRequestComponent>(GetTransientPackage());
	Subsystem->CachedRequestComponent = DummyReq;

	UBuildingAssetDefinition* TableDef = LoadObject<UBuildingAssetDefinition>(nullptr, TEXT("/HomelandBuilder/Data/Buildings/DA_HB_Table.DA_HB_Table"));
	UBuildingAssetDefinition* DecorDef = LoadObject<UBuildingAssetDefinition>(nullptr, TEXT("/HomelandBuilder/Data/Buildings/DA_HB_TableDecor.DA_HB_TableDecor"));
	if (!TestNotNull(TEXT("Table 资产定义有效"), TableDef) || !TestNotNull(TEXT("TableDecor 资产定义有效"), DecorDef))
	{
		return false;
	}

	const FParcelId ParcelId(FGuid::NewGuid());
	const FPlacedObjectId TableId(FGuid::NewGuid());
	const FVector TableLoc(100.f, 200.f, 20.f);

	FPlacedObjectRecord TableRecord;
	TableRecord.ParcelId = ParcelId;
	TableRecord.ObjectId = TableId;
	TableRecord.AssetId = TableDef->GetPrimaryAssetId();
	TableRecord.Transform.Location = TableLoc;
	TableRecord.Transform.Rotation = FRotator::ZeroRotator;
	TableRecord.Transform.Scale3D = FVector::OneVector;

	Subsystem->PredictedLayoutState.ParcelId = ParcelId;
	Subsystem->PredictedLayoutState.AddPlacedObject(TableRecord);

	// 放置 3 个桌饰（分别在桌面中心、左侧、右侧，高度 Z=95）
	const FVector DecorOffsets[3] = { FVector(0.f, 0.f, 75.f), FVector(-40.f, 0.f, 75.f), FVector(40.f, 0.f, 75.f) };
	FPlacedObjectId DecorIds[3];
	for (int32 i = 0; i < 3; ++i)
	{
		DecorIds[i] = FPlacedObjectId(FGuid::NewGuid());
		FPlacedObjectRecord DecorRecord;
		DecorRecord.ParcelId = ParcelId;
		DecorRecord.ObjectId = DecorIds[i];
		DecorRecord.AssetId = DecorDef->GetPrimaryAssetId();
		DecorRecord.Transform.Location = TableLoc + DecorOffsets[i];
		DecorRecord.Transform.Rotation = FRotator::ZeroRotator;
		DecorRecord.Transform.Scale3D = FVector::OneVector;
		Subsystem->PredictedLayoutState.AddPlacedObject(DecorRecord);
	}

	TestEqual(TEXT("初始布局中包含 1 桌 + 3 装饰物共 4 个物体"), Subsystem->PredictedLayoutState.PlacedObjects.Num(), 4);

	// 1. 验证 FindAttachmentsForObject 成功识别桌上的 3 个装饰物
	TArray<FPlacedObjectId> FoundAttachments;
	Subsystem->FindAttachmentsForObject(TableRecord, FoundAttachments);
	TestEqual(TEXT("桌子必须正确识别到 3 个附着装饰物"), FoundAttachments.Num(), 3);
	for (int32 i = 0; i < 3; ++i)
	{
		TestTrue(FString::Printf(TEXT("附着物列表中必须包含装饰物 %d"), i), FoundAttachments.Contains(DecorIds[i]));
	}

	// 2. 验证 DemolishTargetObject 级联拆除桌子与 3 个装饰物
	const bool bDemolishOk = Subsystem->DemolishTargetObject(TableId);
	TestTrue(TEXT("DemolishTargetObject 提交成功"), bDemolishOk);
	TestEqual(TEXT("拆除桌子后布局中物体数量必须降为 0（桌子与 3 装饰物原子级联清除）"), Subsystem->PredictedLayoutState.PlacedObjects.Num(), 0);

	// 清理本地单测无网络回执的在途队列以允许后续命令提交
	Subsystem->PendingCommands.Reset();
	Subsystem->PendingPredictedCommandRefs.Reset();

	// 3. 验证 Undo 原子恢复桌子与 3 个装饰物
	TestTrue(TEXT("可撤销最近一次拆除"), Subsystem->CanUndo());
	Subsystem->UndoLastCommand();
	TestEqual(TEXT("撤销拆除后布局中必须恢复 4 个物体"), Subsystem->PredictedLayoutState.PlacedObjects.Num(), 4);

	Subsystem->PendingCommands.Reset();
	Subsystem->PendingPredictedCommandRefs.Reset();

	// 4. 验证 TryPickupHoveredObject 拾起桌子并随动携带 3 个装饰物
	Subsystem->bBuildSessionActive = true;
	Subsystem->EditHoveredObjectId = TableId;
	const bool bPickupOk = Subsystem->TryPickupHoveredObject();
	TestTrue(TEXT("TryPickupHoveredObject 拾起桌子成功"), bPickupOk);
	TestTrue(TEXT("进入拾起编辑状态"), Subsystem->bEditPickupActive);
	TestEqual(TEXT("拾起随动队列中携带 3 个装饰物"), Subsystem->PickupAttachedChildren.Num(), 3);
	TestEqual(TEXT("拾起移入 Ghost 状态后布局暂时清空（桌子与装饰物离地）"), Subsystem->PredictedLayoutState.PlacedObjects.Num(), 0);

	Subsystem->PendingCommands.Reset();
	Subsystem->PendingPredictedCommandRefs.Reset();

	// 5. 验证 CancelEditPickup 取消拾起完整还原
	Subsystem->CancelEditPickup();
	TestFalse(TEXT("取消拾起后退出拾起状态"), Subsystem->bEditPickupActive);
	TestEqual(TEXT("取消拾起后桌子与 3 装饰物完整回到原位"), Subsystem->PredictedLayoutState.PlacedObjects.Num(), 4);

	// 6. 验证拾起后放置（Move）的原子性与级联位置更新（P1-1 架构闭环）
	Subsystem->PendingCommands.Reset();
	Subsystem->PendingPredictedCommandRefs.Reset();
	Subsystem->EditHoveredObjectId = TableId;
	const bool bPickupAgainOk = Subsystem->TryPickupHoveredObject();
	TestTrue(TEXT("第二次拾起桌子成功"), bPickupAgainOk);
	TestTrue(TEXT("进入拾起编辑状态"), Subsystem->bEditPickupActive);

	const FVector MoveOffset(500.f, 0.f, 0.f);
	Subsystem->CurrentPlacementRequest.ParcelId = ParcelId;
	Subsystem->CurrentPlacementRequest.RequestedTransform.Location = TableLoc + MoveOffset;
	Subsystem->CurrentPlacementRequest.RequestedTransform.Rotation = FRotator::ZeroRotator;
	Subsystem->CurrentPlacementRequest.RequestedTransform.Scale3D = FVector::OneVector;
	Subsystem->CurrentValidation.bCanPlace = true;
	Subsystem->CurrentValidation.FinalResult = EBuildValidationResult::Valid;

	Subsystem->PendingCommands.Reset();
	Subsystem->PendingPredictedCommandRefs.Reset();

	Subsystem->HandleConfirmBuild();
	TestFalse(TEXT("放置确认后退出拾起状态"), Subsystem->bEditPickupActive);
	TestEqual(TEXT("移动后布局中保持 4 个物体"), Subsystem->PredictedLayoutState.PlacedObjects.Num(), 4);

	const FPlacedObjectRecord* MovedTable = Subsystem->PredictedLayoutState.Find(TableId);
	TestNotNull(TEXT("移动后原桌子 ObjectId 必须恒定保留"), MovedTable);
	if (MovedTable)
	{
		TestEqual(TEXT("桌子位置平移成功"), MovedTable->Transform.Location, TableLoc + MoveOffset);
	}

	for (int32 i = 0; i < 3; ++i)
	{
		const FPlacedObjectRecord* MovedDecor = Subsystem->PredictedLayoutState.Find(DecorIds[i]);
		TestNotNull(FString::Printf(TEXT("移动后装饰物 %d 的 ObjectId 必须恒定保留"), i), MovedDecor);
		if (MovedDecor)
		{
			TestEqual(FString::Printf(TEXT("装饰物 %d 级联相对位置精确保持"), i),
				MovedDecor->Transform.Location, TableLoc + MoveOffset + DecorOffsets[i]);
		}
	}

	// 7. 验证撤销移动（Undo Move）
	Subsystem->PendingCommands.Reset();
	Subsystem->PendingPredictedCommandRefs.Reset();
	TestTrue(TEXT("可撤销移动命令"), Subsystem->CanUndo());
	Subsystem->UndoLastCommand();

	const FPlacedObjectRecord* UndoneTable = Subsystem->PredictedLayoutState.Find(TableId);
	TestNotNull(TEXT("撤销后桌子存在"), UndoneTable);
	if (UndoneTable)
	{
		TestEqual(TEXT("桌子还原回原位置"), UndoneTable->Transform.Location, TableLoc);
	}
	for (int32 i = 0; i < 3; ++i)
	{
		const FPlacedObjectRecord* UndoneDecor = Subsystem->PredictedLayoutState.Find(DecorIds[i]);
		TestNotNull(FString::Printf(TEXT("撤销后装饰物 %d 存在"), i), UndoneDecor);
		if (UndoneDecor)
		{
			TestEqual(FString::Printf(TEXT("装饰物 %d 还原回原位置"), i),
				UndoneDecor->Transform.Location, TableLoc + DecorOffsets[i]);
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_BuildModeSubsystemMoveCommandRollbackRestoresTransformTest,
	"HomelandBuilder.BuildMode.MoveCommandRollbackRestoresTransform",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_BuildModeSubsystemMoveCommandRollbackRestoresTransformTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
	UHB_BuildModeSubsystem* Subsystem = NewObject<UHB_BuildModeSubsystem>(LocalPlayer);
	if (!TestNotNull(TEXT("Subsystem 实例化"), Subsystem)) return false;

	UHB_BuildRequestComponent* DummyReq = NewObject<UHB_BuildRequestComponent>(GetTransientPackage());
	Subsystem->CachedRequestComponent = DummyReq;

	UBuildingAssetDefinition* TableDef = LoadObject<UBuildingAssetDefinition>(nullptr, TEXT("/HomelandBuilder/Data/Buildings/DA_HB_Table.DA_HB_Table"));
	UBuildingAssetDefinition* DecorDef = LoadObject<UBuildingAssetDefinition>(nullptr, TEXT("/HomelandBuilder/Data/Buildings/DA_HB_TableDecor.DA_HB_TableDecor"));
	if (!TestNotNull(TEXT("Table 资产定义有效"), TableDef) || !TestNotNull(TEXT("TableDecor 资产定义有效"), DecorDef)) return false;

	const FParcelId ParcelId(FGuid::NewGuid());
	const FPlacedObjectId TableId(FGuid::NewGuid());
	const FVector TableLoc(100.f, 200.f, 20.f);

	FPlacedObjectRecord TableRecord;
	TableRecord.ParcelId = ParcelId;
	TableRecord.ObjectId = TableId;
	TableRecord.AssetId = TableDef->GetPrimaryAssetId();
	TableRecord.Transform.Location = TableLoc;
	TableRecord.Transform.Rotation = FRotator::ZeroRotator;
	TableRecord.Transform.Scale3D = FVector::OneVector;

	Subsystem->PredictedLayoutState.ParcelId = ParcelId;
	Subsystem->PredictedLayoutState.AddPlacedObject(TableRecord);

	const FVector DecorOffsets[2] = { FVector(0.f, 0.f, 75.f), FVector(40.f, 0.f, 75.f) };
	FPlacedObjectId DecorIds[2];
	for (int32 i = 0; i < 2; ++i)
	{
		DecorIds[i] = FPlacedObjectId(FGuid::NewGuid());
		FPlacedObjectRecord DecorRecord;
		DecorRecord.ParcelId = ParcelId;
		DecorRecord.ObjectId = DecorIds[i];
		DecorRecord.AssetId = DecorDef->GetPrimaryAssetId();
		DecorRecord.Transform.Location = TableLoc + DecorOffsets[i];
		DecorRecord.Transform.Rotation = FRotator::ZeroRotator;
		DecorRecord.Transform.Scale3D = FVector::OneVector;
		Subsystem->PredictedLayoutState.AddPlacedObject(DecorRecord);
	}

	Subsystem->PendingCommands.Reset();
	Subsystem->PendingPredictedCommandRefs.Reset();
	Subsystem->bBuildSessionActive = true;
	Subsystem->EditHoveredObjectId = TableId;
	const bool bPickupOk = Subsystem->TryPickupHoveredObject();
	TestTrue(TEXT("拾起桌子成功"), bPickupOk);

	const FVector MoveOffset(300.f, 150.f, 0.f);
	Subsystem->CurrentPlacementRequest.ParcelId = ParcelId;
	Subsystem->CurrentPlacementRequest.RequestedTransform.Location = TableLoc + MoveOffset;
	Subsystem->CurrentPlacementRequest.RequestedTransform.Rotation = FRotator::ZeroRotator;
	Subsystem->CurrentPlacementRequest.RequestedTransform.Scale3D = FVector::OneVector;
	Subsystem->CurrentValidation.bCanPlace = true;
	Subsystem->CurrentValidation.FinalResult = EBuildValidationResult::Valid;

	Subsystem->HandleConfirmBuild();
	TestFalse(TEXT("放置确认后退出拾起状态"), Subsystem->bEditPickupActive);
	TestEqual(TEXT("移动后有 1 个在途命令"), Subsystem->PendingCommands.Num(), 1);

	// 此时本地预测位置为新位置
	const FPlacedObjectRecord* MovedTable = Subsystem->PredictedLayoutState.Find(TableId);
	TestNotNull(TEXT("移动后桌子存在"), MovedTable);
	if (MovedTable)
	{
		TestEqual(TEXT("移动后桌子在新位置"), MovedTable->Transform.Location, TableLoc + MoveOffset);
	}

	// 模拟服务端拒绝该 Move 请求 (并发冲突/校验失败)
	FBuildResult RejectionResult;
	RejectionResult.bSuccess = false;
	RejectionResult.ValidationResult = EBuildValidationResult::CollisionBlocked;
	Subsystem->HandleAuthorityResult(TableId, RejectionResult, 0);

	// 验证回滚后，不仅桌子位置还原回 TableLoc，所有级联子物体也还原回原相对位置
	TestEqual(TEXT("回滚后在途命令队列已清空"), Subsystem->PendingCommands.Num(), 0);
	const FPlacedObjectRecord* RolledBackTable = Subsystem->PredictedLayoutState.Find(TableId);
	TestNotNull(TEXT("回滚后桌子存在"), RolledBackTable);
	if (RolledBackTable)
	{
		TestEqual(TEXT("回滚后桌子精确还原回原位置"), RolledBackTable->Transform.Location, TableLoc);
	}

	for (int32 i = 0; i < 2; ++i)
	{
		const FPlacedObjectRecord* RolledBackDecor = Subsystem->PredictedLayoutState.Find(DecorIds[i]);
		TestNotNull(FString::Printf(TEXT("回滚后装饰物 %d 存在"), i), RolledBackDecor);
		if (RolledBackDecor)
		{
			TestEqual(FString::Printf(TEXT("回滚后装饰物 %d 精确还原回原位置"), i),
				RolledBackDecor->Transform.Location, TableLoc + DecorOffsets[i]);
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_DefaultMockInventoryAdapterResolveFertilizerTest,
	"HomelandBuilder.Backpack.DefaultMockInventoryAdapterResolveFertilizer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_DefaultMockInventoryAdapterResolveFertilizerTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FHB_ScopedInventoryAdapter ScopedUnregisteredAdapter(nullptr);
	TSharedPtr<IHB_InventoryAdapter> MockAdapter = FHB_BridgeRegistry::GetInventoryAdapter();
	if (!TestNotNull(TEXT("Fallback InventoryAdapter is valid"), MockAdapter.Get())) return false;

	APlayerController* DummyPC = NewObject<APlayerController>(GetTransientPackage());
	if (!TestNotNull(TEXT("DummyPC"), DummyPC)) return false;

	const FGameplayTag FertilizerTag = HB_Tags::Surface::Soil;
	FGameplayTag OutFertTag;
	int32 OutDuration = 0;

	// 1. 正常有效 PC 与 Tag
	const bool bResolved = MockAdapter->ResolveFertilizerItem(DummyPC, FertilizerTag, OutFertTag, OutDuration);
	TestTrue(TEXT("Default mock adapter resolves valid tag"), bResolved);
	TestEqual(TEXT("Resolved tag matches input"), OutFertTag, FertilizerTag);
	TestEqual(TEXT("Default duration is 3 days"), OutDuration, 3);

	// 2. 空 PC 拒绝
	FGameplayTag OutFailTag;
	int32 OutFailDuration = 0;
	TestFalse(TEXT("Null PC rejected"), MockAdapter->ResolveFertilizerItem(nullptr, FertilizerTag, OutFailTag, OutFailDuration));

	// 3. 空 Tag 拒绝
	TestFalse(TEXT("Empty tag rejected"), MockAdapter->ResolveFertilizerItem(DummyPC, FGameplayTag::EmptyTag, OutFailTag, OutFailDuration));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_BuildModeSubsystemPickupPreservesRevisionTest,
	"HomelandBuilder.BuildMode.PickupCancelAndMovePreserveClientRevision",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_BuildModeSubsystemPickupPreservesRevisionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
	UHB_BuildModeSubsystem* Subsystem = NewObject<UHB_BuildModeSubsystem>(LocalPlayer);
	if (!TestNotNull(TEXT("Subsystem valid"), Subsystem)) return false;

	UHB_BuildRequestComponent* DummyReq = NewObject<UHB_BuildRequestComponent>(GetTransientPackage());
	Subsystem->CachedRequestComponent = DummyReq;

	UBuildingAssetDefinition* TableDef = LoadObject<UBuildingAssetDefinition>(nullptr, TEXT("/HomelandBuilder/Data/Buildings/DA_HB_Table.DA_HB_Table"));
	UBuildingAssetDefinition* DecorDef = LoadObject<UBuildingAssetDefinition>(nullptr, TEXT("/HomelandBuilder/Data/Buildings/DA_HB_TableDecor.DA_HB_TableDecor"));
	if (!TestNotNull(TEXT("TableDef loaded"), TableDef) || !TestNotNull(TEXT("DecorDef loaded"), DecorDef)) return false;

	const FParcelId ParcelId(FGuid::NewGuid());
	const FPlacedObjectId TableId(FGuid::NewGuid());
	const FVector TableLoc(200.f, 300.f, 20.f);

	FPlacedObjectRecord TableRecord;
	TableRecord.ParcelId = ParcelId;
	TableRecord.ObjectId = TableId;
	TableRecord.AssetId = TableDef->GetPrimaryAssetId();
	TableRecord.Transform = MakeEditPickupTestTransform(TableLoc, 0.f);

	Subsystem->PredictedLayoutState.ParcelId = ParcelId;
	Subsystem->PredictedLayoutState.AddPlacedObject(TableRecord);

	for (int32 i = 0; i < 2; ++i)
	{
		FPlacedObjectRecord DecorRecord;
		DecorRecord.ParcelId = ParcelId;
		DecorRecord.ObjectId = FPlacedObjectId(FGuid::NewGuid());
		DecorRecord.AssetId = DecorDef->GetPrimaryAssetId();
		DecorRecord.Transform = MakeEditPickupTestTransform(TableLoc + FVector(20.f * i, 0.f, 75.f), 0.f);
		Subsystem->PredictedLayoutState.AddPlacedObject(DecorRecord);
	}

	const int32 InitialRevision = 12;
	Subsystem->PredictedLayoutState.Revision = InitialRevision;
	Subsystem->bBuildSessionActive = true;
	Subsystem->EditHoveredObjectId = TableId;

	TestTrue(TEXT("First pickup succeeds"), Subsystem->TryPickupHoveredObject());
	TestEqual(TEXT("Pickup does not mutate PredictedLayoutState.Revision"), Subsystem->PredictedLayoutState.Revision, InitialRevision);

	Subsystem->CancelEditPickup();
	TestEqual(TEXT("CancelEditPickup preserves PredictedLayoutState.Revision"), Subsystem->PredictedLayoutState.Revision, InitialRevision);
	TestEqual(TEXT("All 3 objects restored after CancelEditPickup"), Subsystem->PredictedLayoutState.PlacedObjects.Num(), 3);

	Subsystem->EditHoveredObjectId = TableId;
	TestTrue(TEXT("Second pickup succeeds"), Subsystem->TryPickupHoveredObject());
	TestEqual(TEXT("Second pickup preserves PredictedLayoutState.Revision"), Subsystem->PredictedLayoutState.Revision, InitialRevision);

	Subsystem->CurrentPlacementRequest.ParcelId = ParcelId;
	Subsystem->CurrentPlacementRequest.RequestedTransform = MakeEditPickupTestTransform(TableLoc + FVector(400.f, 0.f, 0.f), 90.f);
	Subsystem->CurrentValidation.bCanPlace = true;
	Subsystem->CurrentValidation.FinalResult = EBuildValidationResult::Valid;

	Subsystem->HandleConfirmBuild();
	TestEqual(TEXT("One pending Move command submitted"), Subsystem->PendingCommands.Num(), 1);
	if (Subsystem->PendingCommands.Num() == 1)
	{
		TestEqual(TEXT("Move command ClientRevision matches exact InitialRevision"), Subsystem->PendingCommands[0].RevisionBeforeApply, InitialRevision);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_BuildModeSubsystemPickupAutoCancelOnAssetSwitchTest,
	"HomelandBuilder.BuildMode.SetActiveAssetDefinitionCancelsActivePickup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_BuildModeSubsystemPickupAutoCancelOnAssetSwitchTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
	UHB_BuildModeSubsystem* Subsystem = NewObject<UHB_BuildModeSubsystem>(LocalPlayer);
	if (!TestNotNull(TEXT("Subsystem valid"), Subsystem)) return false;

	UBuildingAssetDefinition* TableDef = LoadObject<UBuildingAssetDefinition>(nullptr, TEXT("/HomelandBuilder/Data/Buildings/DA_HB_Table.DA_HB_Table"));
	if (!TestNotNull(TEXT("TableDef loaded"), TableDef)) return false;

	UBuildingAssetDefinition* CatalogAsset = NewObject<UBuildingAssetDefinition>(GetTransientPackage(), FName(TEXT("DA_TestSwitchCatalogAsset")));
	FBuildVariantDefinition DefaultVar;
	DefaultVar.VariantId = FName(TEXT("DefaultStyle"));
	DefaultVar.VariantBits = 3;
	CatalogAsset->Variants.Add(DefaultVar);

	const FParcelId ParcelId(FGuid::NewGuid());
	const FPlacedObjectId TableId(FGuid::NewGuid());
	const FVector OriginalLoc(150.f, 250.f, 20.f);

	FPlacedObjectRecord TableRecord;
	TableRecord.ParcelId = ParcelId;
	TableRecord.ObjectId = TableId;
	TableRecord.AssetId = TableDef->GetPrimaryAssetId();
	TableRecord.Transform = MakeEditPickupTestTransform(OriginalLoc, 0.f);

	Subsystem->PredictedLayoutState.ParcelId = ParcelId;
	Subsystem->PredictedLayoutState.AddPlacedObject(TableRecord);
	Subsystem->PredictedLayoutState.Revision = 5;
	Subsystem->bBuildSessionActive = true;
	Subsystem->EditHoveredObjectId = TableId;

	TestTrue(TEXT("Pickup succeeds"), Subsystem->TryPickupHoveredObject());
	TestTrue(TEXT("Pickup active before catalog switch"), Subsystem->IsEditPickupActive());
	TestEqual(TEXT("Layout temporarily empty while floating"), Subsystem->PredictedLayoutState.PlacedObjects.Num(), 0);

	Subsystem->SetActiveAssetDefinition(CatalogAsset);
	TestFalse(TEXT("Switching catalog asset auto-cancels active pickup"), Subsystem->IsEditPickupActive());
	TestTrue(TEXT("Active asset switched to new catalog asset"), Subsystem->GetActiveAssetDefinition() == CatalogAsset);
	TestEqual(TEXT("Preview VariantBits initialized to first variant of new catalog asset"), Subsystem->GetPreviewVariantBits(), 3);
	TestEqual(TEXT("Revision preserved across auto-cancel"), Subsystem->PredictedLayoutState.Revision, 5);

	const FPlacedObjectRecord* Restored = Subsystem->PredictedLayoutState.Find(TableId);
	TestNotNull(TEXT("Original picked-up building restored to layout"), Restored);
	if (Restored)
	{
		TestEqual(TEXT("Original picked-up building restored at original location"), Restored->Transform.Location, OriginalLoc);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
