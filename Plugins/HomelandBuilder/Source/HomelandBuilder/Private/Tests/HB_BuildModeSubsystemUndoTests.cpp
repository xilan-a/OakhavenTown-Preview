// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Modules/HB_BuildCommands.h"
#include "Types/HB_LayoutTypes.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Subsystems/HB_BuildModeSubsystem.h"
#include "Components/HB_BuildRequestComponent.h"

namespace
{
	FBuildTransform MakeUndoTestTransform(const FVector& Location, float YawDegrees)
	{
		FBuildTransform Transform;
		Transform.Location = Location;
		Transform.Rotation = FRotator(0.f, YawDegrees, 0.f);
		Transform.Scale3D = FVector::OneVector;
		return Transform;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_BuildModeSubsystemUndoSendsInverseAndRollsBackWithoutAuthorityTest,
	"HomelandBuilder.BuildMode.UndoSendsInverseAndRollsBackWithoutAuthority",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_BuildModeSubsystemUndoSendsInverseAndRollsBackWithoutAuthorityTest::RunTest(const FString& Parameters)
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

	const FParcelId ParcelId(FGuid::NewGuid());
	const FPlacedObjectId ObjectId(FGuid::NewGuid());
	const FPrimaryAssetId AssetId(FName(TEXT("BuildingAssetDefinition")), FName(TEXT("DA_Test")));
	const FBuildTransform Transform = MakeUndoTestTransform(FVector(120.f, 240.f, 30.f), 90.f);
	const int32 VariantBits = 5;
	const int32 InitialRevision = 1;

	UPlaceObjectBuildCommand* PlaceCommand = NewObject<UPlaceObjectBuildCommand>(Subsystem);
	if (!TestNotNull(TEXT("Place command allocation"), PlaceCommand))
	{
		return false;
	}

	PlaceCommand->Command.ParcelId = ParcelId;
	PlaceCommand->Command.ObjectId = ObjectId;
	PlaceCommand->Command.AssetId = AssetId;
	PlaceCommand->Command.RequestedTransform = Transform;
	PlaceCommand->Command.VariantBits = VariantBits;
	TestTrue(TEXT("Place command execute"), PlaceCommand->Execute());

	FPlacedObjectRecord Record;
	Record.ParcelId = ParcelId;
	Record.ObjectId = ObjectId;
	Record.AssetId = AssetId;
	Record.Transform = Transform;
	Record.VariantBits = VariantBits;
	Record.Revision = InitialRevision;

	Subsystem->PredictedLayoutState.ParcelId = ParcelId;
	Subsystem->PredictedLayoutState.Revision = InitialRevision;
	Subsystem->PredictedLayoutState.PlacedObjects.Add(Record);
	Subsystem->CommandHistory.Add(PlaceCommand);

	UBuildCommandBase* InverseCommand = Subsystem->MakeInverseCommand(PlaceCommand);
	URemoveObjectBuildCommand* RemoveInverse = Cast<URemoveObjectBuildCommand>(InverseCommand);
	TestNotNull(TEXT("Inverse of Place command"), RemoveInverse);
	if (RemoveInverse)
	{
		TestTrue(TEXT("Inverse ObjectId"), RemoveInverse->Command.ObjectId.Value == ObjectId.Value);
		TestTrue(TEXT("Inverse AssetId"), RemoveInverse->Command.AssetId == AssetId);
		TestTrue(TEXT("Inverse Transform Location"),
			RemoveInverse->Command.PreviousTransform.Location.Equals(Transform.Location, KINDA_SMALL_NUMBER));
		TestEqual(TEXT("Inverse VariantBits"), RemoveInverse->Command.PreviousVariantBits, VariantBits);
	}

	const bool bUndoResult = Subsystem->UndoLastCommand();
	TestFalse(TEXT("UndoLastCommand returns false when authority dispatch is unavailable"), bUndoResult);
	TestEqual(TEXT("Predicted revision restored after failed authority dispatch"),
		Subsystem->PredictedLayoutState.Revision, InitialRevision);
	TestEqual(TEXT("Placed object restored after failed authority dispatch"),
		Subsystem->PredictedLayoutState.PlacedObjects.Num(), 1);

	const FPlacedObjectRecord* RestoredRecord = Subsystem->PredictedLayoutState.Find(ObjectId);
	TestNotNull(TEXT("Restored object record"), RestoredRecord);
	if (RestoredRecord)
	{
		TestTrue(TEXT("Restored object asset"), RestoredRecord->AssetId == AssetId);
		TestTrue(TEXT("Restored object transform"),
			RestoredRecord->Transform.Location.Equals(Transform.Location, KINDA_SMALL_NUMBER));
		TestEqual(TEXT("Restored object variant"), RestoredRecord->VariantBits, VariantBits);
	}

	TestEqual(TEXT("Undo stack restored after failed authority dispatch"), Subsystem->CommandHistory.Num(), 1);
	TestEqual(TEXT("Redo stack cleared after failed authority dispatch"), Subsystem->RedoHistory.Num(), 0);
	TestEqual(TEXT("Pending commands cleared after failed authority dispatch"), Subsystem->PendingCommands.Num(), 0);
	TestEqual(TEXT("Pending refs cleared after failed authority dispatch"), Subsystem->PendingPredictedCommandRefs.Num(), 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_BuildModeSubsystemEndSessionClearsCommandHistoryTest,
	"HomelandBuilder.BuildMode.EndSessionClearsCommandHistory",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_BuildModeSubsystemEndSessionClearsCommandHistoryTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 准备一个 Subsystem 实例（参考同文件 Undo 测试的构造方式：直接以 GEngine 当 LocalPlayer 的 Outer）。
	// EndBuildSession 在 PC=null 时会跳过 PC 相关分支但仍执行命令栈清理，正符合本测试预期。
	ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
	if (!TestNotNull(TEXT("LocalPlayer"), LocalPlayer))
	{
		return false;
	}

	UHB_BuildModeSubsystem* Subsystem = NewObject<UHB_BuildModeSubsystem>(LocalPlayer);
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}

	UPlaceObjectBuildCommand* DummyA = NewObject<UPlaceObjectBuildCommand>(Subsystem);
	UPlaceObjectBuildCommand* DummyB = NewObject<UPlaceObjectBuildCommand>(Subsystem);
	UPlaceObjectBuildCommand* DummyC = NewObject<UPlaceObjectBuildCommand>(Subsystem);
	Subsystem->CommandHistory.Add(DummyA);
	Subsystem->CommandHistory.Add(DummyB);
	Subsystem->RedoHistory.Add(DummyC);

	// 模拟"会话曾经激活"：直接置 flag 即可走到清栈分支，避免依赖真正的 ViewTarget / 相机生成。
	Subsystem->bBuildSessionActive = true;

	Subsystem->EndBuildSession();

	TestEqual(TEXT("EndBuildSession 后 CommandHistory 应清空"), Subsystem->CommandHistory.Num(), 0);
	TestEqual(TEXT("EndBuildSession 后 RedoHistory 应清空"), Subsystem->RedoHistory.Num(), 0);
	TestEqual(TEXT("EndBuildSession 后 PendingCommands 应清空"), Subsystem->PendingCommands.Num(), 0);
	TestEqual(TEXT("EndBuildSession 后 PendingPredictedCommandRefs 应清空"), Subsystem->PendingPredictedCommandRefs.Num(), 0);
	TestFalse(TEXT("EndBuildSession 后 bBuildSessionActive 应为 false"), Subsystem->IsBuildSessionActive());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_BuildModeSubsystemUndoRedoMoveCommandTest,
	"HomelandBuilder.BuildMode.UndoRedoMoveCommand",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_BuildModeSubsystemUndoRedoMoveCommandTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
	if (!TestNotNull(TEXT("LocalPlayer allocation"), LocalPlayer)) return false;

	UHB_BuildModeSubsystem* Subsystem = NewObject<UHB_BuildModeSubsystem>(LocalPlayer);
	if (!TestNotNull(TEXT("Subsystem allocation"), Subsystem)) return false;

	UHB_BuildRequestComponent* DummyReq = NewObject<UHB_BuildRequestComponent>(GetTransientPackage());
	Subsystem->CachedRequestComponent = DummyReq;

	const FParcelId ParcelId(FGuid::NewGuid());
	const FPlacedObjectId TableId(FGuid::NewGuid());
	const FPlacedObjectId DecorId(FGuid::NewGuid());
	const FPrimaryAssetId TableAssetId(FName(TEXT("BuildingAssetDefinition")), FName(TEXT("DA_HB_Table")));
	const FPrimaryAssetId DecorAssetId(FName(TEXT("BuildingAssetDefinition")), FName(TEXT("DA_HB_TableDecor")));

	const FVector TableLoc0(100.f, 200.f, 20.f);
	const FVector TableLoc1(400.f, 350.f, 20.f);
	const FVector DecorOffset(0.f, 0.f, 75.f);

	FPlacedObjectRecord TableRecord;
	TableRecord.ParcelId = ParcelId;
	TableRecord.ObjectId = TableId;
	TableRecord.AssetId = TableAssetId;
	TableRecord.Transform.Location = TableLoc0;
	TableRecord.Transform.Rotation = FRotator::ZeroRotator;
	TableRecord.Transform.Scale3D = FVector::OneVector;

	FPlacedObjectRecord DecorRecord;
	DecorRecord.ParcelId = ParcelId;
	DecorRecord.ObjectId = DecorId;
	DecorRecord.AssetId = DecorAssetId;
	DecorRecord.Transform.Location = TableLoc0 + DecorOffset;
	DecorRecord.Transform.Rotation = FRotator::ZeroRotator;
	DecorRecord.Transform.Scale3D = FVector::OneVector;

	Subsystem->PredictedLayoutState.ParcelId = ParcelId;
	Subsystem->PredictedLayoutState.AddPlacedObject(TableRecord);
	Subsystem->PredictedLayoutState.AddPlacedObject(DecorRecord);

	// 1. 构建并应用 MoveCommand (TableLoc0 -> TableLoc1)
	UMoveObjectBuildCommand* MoveCmd = NewObject<UMoveObjectBuildCommand>(Subsystem);
	MoveCmd->Command.ParcelId = ParcelId;
	MoveCmd->Command.ObjectId = TableId;
	MoveCmd->Command.AssetId = TableAssetId;
	MoveCmd->Command.PreviousTransform.Location = TableLoc0;
	MoveCmd->Command.PreviousTransform.Rotation = FRotator::ZeroRotator;
	MoveCmd->Command.PreviousTransform.Scale3D = FVector::OneVector;
	MoveCmd->Command.NewTransform.Location = TableLoc1;
	MoveCmd->Command.NewTransform.Rotation = FRotator::ZeroRotator;
	MoveCmd->Command.NewTransform.Scale3D = FVector::OneVector;

	MoveCmd->CascadePreviousChildren.Add(DecorRecord);
	FPlacedObjectRecord DecorMovedRecord = DecorRecord;
	DecorMovedRecord.Transform.Location = TableLoc1 + DecorOffset;
	MoveCmd->CascadeMovedChildren.Add(DecorMovedRecord);

	const bool bApplied = Subsystem->ApplyCommand(MoveCmd, true);
	TestTrue(TEXT("Move command applied"), bApplied);
	TestEqual(TEXT("CommandHistory has 1 item"), Subsystem->CommandHistory.Num(), 1);

	const FPlacedObjectRecord* TableAtNew = Subsystem->PredictedLayoutState.Find(TableId);
	TestNotNull(TEXT("Table in predicted layout"), TableAtNew);
	if (TableAtNew) TestEqual(TEXT("Table at TableLoc1"), TableAtNew->Transform.Location, TableLoc1);

	// 2. 执行撤销 (UndoLastCommand)：本地预测还原至 TableLoc0，逆命令进入 PendingCommands
	const bool bUndoOk = Subsystem->UndoLastCommand();
	TestTrue(TEXT("UndoLastCommand returns true"), bUndoOk);
	TestEqual(TEXT("CommandHistory empty after Undo"), Subsystem->CommandHistory.Num(), 0);
	TestEqual(TEXT("RedoHistory has 1 item after Undo"), Subsystem->RedoHistory.Num(), 1);
	TestEqual(TEXT("PendingCommands has 1 item"), Subsystem->PendingCommands.Num(), 1);

	const FPlacedObjectRecord* TableUndoLocal = Subsystem->PredictedLayoutState.Find(TableId);
	TestNotNull(TEXT("Table restored after Undo"), TableUndoLocal);
	if (TableUndoLocal) TestEqual(TEXT("Table restored to TableLoc0"), TableUndoLocal->Transform.Location, TableLoc0);

	// 3. 模拟服务端拒绝 Undo 请求 (如网络冲突) -> RollbackPredictedCommand(UndoSubmission) 回滚撤销，保持在 TableLoc1
	FBuildResult RejectionResult;
	RejectionResult.bSuccess = false;
	RejectionResult.ValidationResult = EBuildValidationResult::CollisionBlocked;
	Subsystem->HandleAuthorityResult(TableId, RejectionResult, 1);

	TestEqual(TEXT("PendingCommands cleared after rejection"), Subsystem->PendingCommands.Num(), 0);
	TestEqual(TEXT("CommandHistory restored after Undo rejection"), Subsystem->CommandHistory.Num(), 1);
	TestEqual(TEXT("RedoHistory cleared after Undo rejection"), Subsystem->RedoHistory.Num(), 0);

	const FPlacedObjectRecord* TableAfterUndoRejection = Subsystem->PredictedLayoutState.Find(TableId);
	TestNotNull(TEXT("Table exists after Undo rejection"), TableAfterUndoRejection);
	if (TableAfterUndoRejection) TestEqual(TEXT("Table rolled back to TableLoc1 after Undo rejection"), TableAfterUndoRejection->Transform.Location, TableLoc1);

	// 4. 再次执行 Undo 并模拟服务端确认 (Success)
	Subsystem->UndoLastCommand();
	FBuildResult SuccessResult;
	SuccessResult.bSuccess = true;
	SuccessResult.ValidationResult = EBuildValidationResult::Valid;
	Subsystem->HandleAuthorityResult(TableId, SuccessResult, 2);

	TestEqual(TEXT("CommandHistory empty"), Subsystem->CommandHistory.Num(), 0);
	TestEqual(TEXT("RedoHistory has 1 item"), Subsystem->RedoHistory.Num(), 1);

	// 5. 执行重做 (RedoLastCommand)：本地预测再次移至 TableLoc1
	const bool bRedoOk = Subsystem->RedoLastCommand();
	TestTrue(TEXT("RedoLastCommand returns true"), bRedoOk);
	TestEqual(TEXT("RedoHistory empty after Redo"), Subsystem->RedoHistory.Num(), 0);
	TestEqual(TEXT("PendingCommands has 1 item"), Subsystem->PendingCommands.Num(), 1);

	const FPlacedObjectRecord* TableRedoLocal = Subsystem->PredictedLayoutState.Find(TableId);
	TestNotNull(TEXT("Table at TableLoc1 after Redo"), TableRedoLocal);
	if (TableRedoLocal) TestEqual(TEXT("Table moved to TableLoc1"), TableRedoLocal->Transform.Location, TableLoc1);

	// 6. 模拟服务端拒绝 Redo 请求 -> RollbackPredictedCommand(RedoSubmission) 回滚重做，还原回 TableLoc0
	Subsystem->HandleAuthorityResult(TableId, RejectionResult, 2);
	TestEqual(TEXT("PendingCommands cleared after Redo rejection"), Subsystem->PendingCommands.Num(), 0);
	TestEqual(TEXT("CommandHistory empty after Redo rejection"), Subsystem->CommandHistory.Num(), 0);

	const FPlacedObjectRecord* TableAfterRedoRejection = Subsystem->PredictedLayoutState.Find(TableId);
	TestNotNull(TEXT("Table exists after Redo rejection"), TableAfterRedoRejection);
	if (TableAfterRedoRejection) TestEqual(TEXT("Table rolled back to TableLoc0 after Redo rejection"), TableAfterRedoRejection->Transform.Location, TableLoc0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_BuildModeSubsystemCascadePlaceUndoAndRevisionHealTest,
	"HomelandBuilder.BuildMode.CascadePlaceInverseAndInvalidRevisionSelfHeal",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_BuildModeSubsystemCascadePlaceUndoAndRevisionHealTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
	if (!TestNotNull(TEXT("LocalPlayer allocation"), LocalPlayer)) return false;

	UHB_BuildModeSubsystem* Subsystem = NewObject<UHB_BuildModeSubsystem>(LocalPlayer);
	if (!TestNotNull(TEXT("Subsystem allocation"), Subsystem)) return false;

	UHB_BuildRequestComponent* DummyReq = NewObject<UHB_BuildRequestComponent>(GetTransientPackage());
	Subsystem->CachedRequestComponent = DummyReq;

	const FParcelId ParcelId(FGuid::NewGuid());
	const FPlacedObjectId TableId(FGuid::NewGuid());
	const FPlacedObjectId ChildAId(FGuid::NewGuid());
	const FPlacedObjectId ChildBId(FGuid::NewGuid());
	const FPrimaryAssetId TableAssetId(FName(TEXT("BuildingAssetDefinition")), FName(TEXT("DA_HB_Table")));
	const FPrimaryAssetId DecorAssetId(FName(TEXT("BuildingAssetDefinition")), FName(TEXT("DA_HB_TableDecor")));

	UPlaceObjectBuildCommand* PlaceCmd = NewObject<UPlaceObjectBuildCommand>(Subsystem);
	PlaceCmd->Command.ParcelId = ParcelId;
	PlaceCmd->Command.ObjectId = TableId;
	PlaceCmd->Command.AssetId = TableAssetId;
	PlaceCmd->Command.RequestedTransform.Location = FVector(100.f, 100.f, 0.f);
	PlaceCmd->Command.RequestedTransform.Scale3D = FVector::OneVector;

	FPlacedObjectRecord ChildA;
	ChildA.ParcelId = ParcelId;
	ChildA.ObjectId = ChildAId;
	ChildA.AssetId = DecorAssetId;
	ChildA.Transform.Location = FVector(100.f, 100.f, 75.f);
	ChildA.Transform.Scale3D = FVector::OneVector;

	FPlacedObjectRecord ChildB = ChildA;
	ChildB.ObjectId = ChildBId;
	ChildB.Transform.Location = FVector(130.f, 100.f, 75.f);

	PlaceCmd->CascadePlacedChildren.Add(ChildA);
	PlaceCmd->CascadePlacedChildren.Add(ChildB);

	Subsystem->PredictedLayoutState.ParcelId = ParcelId;
	Subsystem->PredictedLayoutState.Revision = 3;
	TestTrue(TEXT("Cascade PlaceCommand applies"), Subsystem->ApplyCommand(PlaceCmd, true));
	TestEqual(TEXT("Parent + 2 cascade children added"), Subsystem->PredictedLayoutState.PlacedObjects.Num(), 3);

	URemoveObjectBuildCommand* InverseRemove = Cast<URemoveObjectBuildCommand>(Subsystem->MakeInverseCommand(PlaceCmd));
	TestNotNull(TEXT("MakeInverseCommand produces URemoveObjectBuildCommand"), InverseRemove);
	if (InverseRemove)
	{
		TestEqual(TEXT("CascadeRemovedChildren copied from CascadePlacedChildren"), InverseRemove->CascadeRemovedChildren.Num(), 2);
	}

	TestTrue(TEXT("UndoLastCommand succeeds"), Subsystem->UndoLastCommand());
	TestEqual(TEXT("Undoing cascade placement removes parent and all cascade children"), Subsystem->PredictedLayoutState.PlacedObjects.Num(), 0);

	FBuildResult InvalidRevResult;
	InvalidRevResult.bSuccess = false;
	InvalidRevResult.ValidationResult = EBuildValidationResult::InvalidRevision;
	Subsystem->HandleAuthorityResult(TableId, InvalidRevResult, 99);

	TestEqual(TEXT("PredictedLayoutState.Revision self-heals to ServerRevision on InvalidRevision"), Subsystem->PredictedLayoutState.Revision, 99);
	TestEqual(TEXT("Rolled back Undo restores parent + 2 cascade children"), Subsystem->PredictedLayoutState.PlacedObjects.Num(), 3);

	return true;
}

#endif
