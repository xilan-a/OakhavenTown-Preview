// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Types/HB_LayoutTypes.h"
#include "Types/HB_Tags.h"
#include "Modules/HB_Rule_TerrainSlope.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_LayoutDeltaUndoRedoPreservesObjectIdentityTest,
	"HomelandBuilder.Layout.Delta.UndoRedoPreservesObjectIdentity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_LayoutDeltaUndoRedoPreservesObjectIdentityTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FGuid ParcelGuid = FGuid::NewGuid();
	FBuildLayoutState InitialState;
	InitialState.ParcelId = FParcelId(ParcelGuid);

	const FPlacedObjectId ObjAId(FGuid::NewGuid());
	const FPlacedObjectId ObjBId(FGuid::NewGuid());
	const FPlacedObjectId ObjCId(FGuid::NewGuid());

	FPlacedObjectRecord RecA;
	RecA.ParcelId = InitialState.ParcelId;
	RecA.ObjectId = ObjAId;
	RecA.AssetId = FPrimaryAssetId(FName(TEXT("BuildingAssetDefinition")), FName(TEXT("DA_ItemA")));
	RecA.Transform.Location = FVector(100.f, 0.f, 0.f);
	RecA.VariantBits = 1;
	InitialState.AddPlacedObject(RecA);

	FPlacedObjectRecord RecB;
	RecB.ParcelId = InitialState.ParcelId;
	RecB.ObjectId = ObjBId;
	RecB.AssetId = FPrimaryAssetId(FName(TEXT("BuildingAssetDefinition")), FName(TEXT("DA_ItemB")));
	RecB.Transform.Location = FVector(200.f, 0.f, 0.f);
	RecB.VariantBits = 0;
	InitialState.AddPlacedObject(RecB);

	const FBuildLayoutState BeforeState = InitialState;
	FBuildLayoutState MutatedState = InitialState;

	// 执行变更：A 修改变体，B 被移除，C 新增
	MutatedState.ChangeVariant(ObjAId, 2);
	MutatedState.RemovePlacedObject(ObjBId);

	FPlacedObjectRecord RecC;
	RecC.ParcelId = InitialState.ParcelId;
	RecC.ObjectId = ObjCId;
	RecC.AssetId = FPrimaryAssetId(FName(TEXT("BuildingAssetDefinition")), FName(TEXT("DA_ItemC")));
	RecC.Transform.Location = FVector(300.f, 0.f, 0.f);
	RecC.VariantBits = 0;
	MutatedState.AddPlacedObject(RecC);

	const FBuildLayoutState AfterState = MutatedState;

	// 计算 Delta
	const FHB_BuildCommandId CmdId = FHB_BuildCommandId::NewCommandId(FGuid::NewGuid(), 10);
	const FHB_LayoutDelta Delta = FHB_LayoutDelta::ComputeDelta(BeforeState, AfterState, CmdId);

	TestEqual(TEXT("Added objects count"), Delta.AddedObjects.Num(), 1);
	TestEqual(TEXT("Removed objects count"), Delta.RemovedObjects.Num(), 1);
	TestEqual(TEXT("Modified objects count"), Delta.ModifiedPreviousObjects.Num(), 1);

	// 执行 Undo
	FBuildLayoutState WorkingState = AfterState;
	const bool bUndoSuccess = Delta.ApplyUndo(WorkingState);
	TestTrue(TEXT("Undo should succeed"), bUndoSuccess);
	TestEqual(TEXT("Revision after undo"), WorkingState.Revision, BeforeState.Revision);
	TestNull(TEXT("Object C must be removed after undo"), WorkingState.Find(ObjCId));
	TestNotNull(TEXT("Object B must be restored after undo"), WorkingState.Find(ObjBId));
	TestEqual(TEXT("Object B ID must match perfectly"), WorkingState.Find(ObjBId)->ObjectId.Value, ObjBId.Value);
	TestNotNull(TEXT("Object A must be present after undo"), WorkingState.Find(ObjAId));
	TestEqual(TEXT("Object A variant must be restored"), WorkingState.Find(ObjAId)->VariantBits, 1);

	// 执行 Redo
	const bool bRedoSuccess = Delta.ApplyRedo(WorkingState);
	TestTrue(TEXT("Redo should succeed"), bRedoSuccess);
	TestEqual(TEXT("Revision after redo"), WorkingState.Revision, AfterState.Revision);
	TestNotNull(TEXT("Object C must be present after redo"), WorkingState.Find(ObjCId));
	TestNull(TEXT("Object B must be absent after redo"), WorkingState.Find(ObjBId));
	TestNotNull(TEXT("Object A must be present after redo"), WorkingState.Find(ObjAId));
	TestEqual(TEXT("Object A variant must be updated after redo"), WorkingState.Find(ObjAId)->VariantBits, 2);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_RuleTerrainSlopeEvaluationTest,
	"HomelandBuilder.Rules.TerrainSlope.AngleThresholdAndDetails",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_RuleTerrainSlopeEvaluationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UHB_Rule_TerrainSlope* Rule = NewObject<UHB_Rule_TerrainSlope>();
	Rule->MaxSlopeDegrees = 30.0f;
	Rule->bCheckSlope = true;
	Rule->MinSpacingDistance = 0.0f;

	FBuildPlacementRequest Request;
	Request.RequestedTransform.Location = FVector(0.f, 0.f, 0.f);

	// 1. 平地法线 (0, 0, 1) -> 应当通过
	const FVector FlatNormal = FVector::UpVector;
	const FBuildResult FlatResult = Rule->EvaluateWithNormalAndNeighbors(Request, FlatNormal, {});
	TestTrue(TEXT("Flat terrain should pass"), FlatResult.bSuccess);
	TestEqual(TEXT("Flat result should be Valid"), FlatResult.ValidationResult, EBuildValidationResult::Valid);
	TestEqual(TEXT("ResultTag should be Success"), FlatResult.ResultTag, HB_Tags::RuleResult::Success.GetTag());

	// 2. 陡坡法线 (倾斜约 45 度) -> 应当被拒绝
	const FVector SteepNormal = FVector(1.f, 0.f, 1.f).GetSafeNormal();
	const FBuildResult SteepResult = Rule->EvaluateWithNormalAndNeighbors(Request, SteepNormal, {});
	TestFalse(TEXT("Steep terrain should be rejected"), SteepResult.bSuccess);
	TestEqual(TEXT("Steep result should be RuleRejected"), SteepResult.ValidationResult, EBuildValidationResult::RuleRejected);
	TestEqual(TEXT("ResultTag should be SlopeExceeded"), SteepResult.ResultTag, HB_Tags::RuleResult::SlopeExceeded.GetTag());
	TestNearlyEqual(TEXT("Slope angle degrees in details"), SteepResult.FailureDetails.SlopeAngleDegrees, 45.0f, 1.0f);
	TestEqual(TEXT("Max allowed slope degrees in details"), SteepResult.FailureDetails.MaxAllowedSlopeDegrees, 30.0f);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_RuleTerrainSpacingEvaluationTest,
	"HomelandBuilder.Rules.TerrainSlope.MinimumSpacingAndConflictingObject",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_RuleTerrainSpacingEvaluationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UHB_Rule_TerrainSlope* Rule = NewObject<UHB_Rule_TerrainSlope>();
	Rule->bCheckSlope = false;
	Rule->MinSpacingDistance = 150.0f;

	FBuildPlacementRequest Request;
	Request.RequestedTransform.Location = FVector(0.f, 0.f, 0.f);

	const FPlacedObjectId NeighborId(FGuid::NewGuid());
	TArray<FVector> Neighbors;
	TArray<FPlacedObjectId> NeighborIds;

	// 1. 相邻物体距离 200 厘米 (大于 150) -> 应当通过
	Neighbors.Add(FVector(200.f, 0.f, 0.f));
	NeighborIds.Add(NeighborId);

	const FBuildResult SufficientResult = Rule->EvaluateWithNormalAndNeighbors(Request, FVector::UpVector, Neighbors, NeighborIds);
	TestTrue(TEXT("Sufficient spacing should pass"), SufficientResult.bSuccess);
	TestEqual(TEXT("ResultTag should be Success"), SufficientResult.ResultTag, HB_Tags::RuleResult::Success.GetTag());

	// 2. 相邻物体距离 80 厘米 (小于 150) -> 应当被拒绝
	Neighbors[0] = FVector(80.f, 0.f, 0.f);
	const FBuildResult TooCloseResult = Rule->EvaluateWithNormalAndNeighbors(Request, FVector::UpVector, Neighbors, NeighborIds);
	TestFalse(TEXT("Too close spacing should be rejected"), TooCloseResult.bSuccess);
	TestEqual(TEXT("ValidationResult should be RuleRejected"), TooCloseResult.ValidationResult, EBuildValidationResult::RuleRejected);
	TestEqual(TEXT("ResultTag should be SpacingTooClose"), TooCloseResult.ResultTag, HB_Tags::RuleResult::SpacingTooClose.GetTag());
	TestNearlyEqual(TEXT("Current spacing distance"), TooCloseResult.FailureDetails.CurrentSpacingDistance, 80.0f, 0.1f);
	TestEqual(TEXT("Min required spacing"), TooCloseResult.FailureDetails.MinRequiredSpacing, 150.0f);
	TestEqual(TEXT("Conflicting object ID recorded"), TooCloseResult.FailureDetails.ConflictingObjectId.Value, NeighborId.Value);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
