// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Data/HB_AssetDefinitions.h"
#include "Types/HB_Tags.h"
#include "Engine/World.h"
#include "Modules/HB_PlacementRule.h"
#include "Modules/HB_Rule_RequireSnap.h"
#include "Subsystems/HB_SnapRegistry.h"

namespace HB_RequireSnapTestUtils
{
	static UWorld* CreateTestWorld()
	{
		return UWorld::CreateWorld(EWorldType::Game, /*bInformEngineOfWorld*/ false);
	}

	static UHB_SnapRegistry* RegisterFloorProvider(UWorld* World, const FGuid& ProviderId, const FVector& OwnerLocation, const FGameplayTag& Tag)
	{
		UHB_SnapRegistry* Registry = World->GetSubsystem<UHB_SnapRegistry>();
		if (!Registry)
		{
			return nullptr;
		}
		FHB_SnapSocket S;
		S.LocalOffset = FVector(0, 0, 50);
		S.LocalRotation = FRotator::ZeroRotator;
		S.CategoryTag = Tag;
		Registry->RegisterProvider(ProviderId, FTransform(FRotator::ZeroRotator, OwnerLocation), { S });
		return Registry;
	}

	static FBuildPlacementRequest MakeRequest(const FVector& WorldLocation)
	{
		FBuildPlacementRequest R;
		R.RequestedTransform.Location = WorldLocation;
		return R;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_Rule_RequireSnap_HitOutputsTransform,
	"HomelandBuilder.Snap.Rule.RequireSnap.HitOutputsTransform",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_Rule_RequireSnap_HitOutputsTransform::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = HB_RequireSnapTestUtils::CreateTestWorld();
	const FGuid ProviderId = FGuid::NewGuid();
	UHB_SnapRegistry* Registry = HB_RequireSnapTestUtils::RegisterFloorProvider(World, ProviderId, FVector::ZeroVector, HB_Tags::Socket::Floor);
	if (!TestNotNull(TEXT("Registry"), Registry))
	{
		if (World) World->DestroyWorld(false);
		return false;
	}

	UHB_Rule_RequireSnap* Rule = NewObject<UHB_Rule_RequireSnap>(World);
	Rule->RequiredSocketCategoryTag = HB_Tags::Socket::Floor;
	Rule->AttachDirection = EHB_AttachDirection::Down;
	Rule->SearchDistance = 200.f;

	FBuildPlacementContext Context;
	Context.World = World;

	const FBuildPlacementRequest Request = HB_RequireSnapTestUtils::MakeRequest(FVector(0, 0, 60));
	const FBuildResult Result = Rule->Evaluate(Context, Request, /*AssetDefinition*/ nullptr);

	TestTrue(TEXT("bSuccess"), Result.bSuccess);
	TestTrue(TEXT("ResolvedSnapTransformValid"), Result.bResolvedSnapTransformValid);
	TestEqual(TEXT("Resolved location Z"), Result.ResolvedSnapTransform.GetLocation().Z, 50.0, 1e-3);

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_Rule_RequireSnap_MissNoProvider,
	"HomelandBuilder.Snap.Rule.RequireSnap.MissNoProvider",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_Rule_RequireSnap_MissNoProvider::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = HB_RequireSnapTestUtils::CreateTestWorld();
	UHB_Rule_RequireSnap* Rule = NewObject<UHB_Rule_RequireSnap>(World);
	Rule->RequiredSocketCategoryTag = HB_Tags::Socket::Floor;

	FBuildPlacementContext Context;
	Context.World = World;
	const FBuildPlacementRequest Request = HB_RequireSnapTestUtils::MakeRequest(FVector(0, 0, 60));
	const FBuildResult Result = Rule->Evaluate(Context, Request, /*AssetDefinition*/ nullptr);

	TestFalse(TEXT("bSuccess"), Result.bSuccess);
	TestFalse(TEXT("ResolvedSnapTransformValid"), Result.bResolvedSnapTransformValid);
	TestEqual(TEXT("ValidationResult"), (uint8)Result.ValidationResult, (uint8)EBuildValidationResult::RuleRejected);

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_Rule_RequireSnap_MissTagMismatch,
	"HomelandBuilder.Snap.Rule.RequireSnap.MissTagMismatch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_Rule_RequireSnap_MissTagMismatch::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = HB_RequireSnapTestUtils::CreateTestWorld();
	const FGuid ProviderId = FGuid::NewGuid();
	HB_RequireSnapTestUtils::RegisterFloorProvider(World, ProviderId, FVector::ZeroVector, HB_Tags::Socket::Wall);

	UHB_Rule_RequireSnap* Rule = NewObject<UHB_Rule_RequireSnap>(World);
	Rule->RequiredSocketCategoryTag = HB_Tags::Socket::Floor;

	FBuildPlacementContext Context;
	Context.World = World;
	const FBuildPlacementRequest Request = HB_RequireSnapTestUtils::MakeRequest(FVector(0, 0, 60));
	const FBuildResult Result = Rule->Evaluate(Context, Request, /*AssetDefinition*/ nullptr);

	TestFalse(TEXT("bSuccess"), Result.bSuccess);

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_Rule_RequireSnap_OccupiedByOtherRejects,
	"HomelandBuilder.Snap.Rule.RequireSnap.OccupiedByOtherRejects",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_Rule_RequireSnap_OccupiedByOtherRejects::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = HB_RequireSnapTestUtils::CreateTestWorld();
	const FGuid ProviderId = FGuid::NewGuid();
	UHB_SnapRegistry* Registry = HB_RequireSnapTestUtils::RegisterFloorProvider(World, ProviderId, FVector::ZeroVector, HB_Tags::Socket::Floor);

	// 占用 socket index 0
	const FPlacedObjectId Other(FGuid::NewGuid());
	Registry->OccupySocket({ ProviderId, 0 }, Other);

	UHB_Rule_RequireSnap* Rule = NewObject<UHB_Rule_RequireSnap>(World);
	Rule->RequiredSocketCategoryTag = HB_Tags::Socket::Floor;

	FBuildPlacementContext Context;
	Context.World = World;
	FBuildPlacementRequest Request = HB_RequireSnapTestUtils::MakeRequest(FVector(0, 0, 60));
	Request.ObjectId = FPlacedObjectId(FGuid::NewGuid()); // 不同 attacher

	const FBuildResult Result = Rule->Evaluate(Context, Request, /*AssetDefinition*/ nullptr);
	TestFalse(TEXT("rejected by occupied"), Result.bSuccess);

	// 自己复放置 (ObjectId == Other) 应允许
	Request.ObjectId = Other;
	const FBuildResult Result2 = Rule->Evaluate(Context, Request, /*AssetDefinition*/ nullptr);
	TestTrue(TEXT("self-rePlacement allowed"), Result2.bSuccess);

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_Rule_RequireSnap_UnconstrainedYawPreservesRequestedWorldYaw,
	"HomelandBuilder.Snap.Rule.RequireSnap.UnconstrainedYawPreservesRequestedWorldYaw",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_Rule_RequireSnap_UnconstrainedYawPreservesRequestedWorldYaw::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = HB_RequireSnapTestUtils::CreateTestWorld();
	const FGuid ProviderId = FGuid::NewGuid();
	UHB_SnapRegistry* Registry = World->GetSubsystem<UHB_SnapRegistry>();
	if (!TestNotNull(TEXT("Registry"), Registry))
	{
		if (World) World->DestroyWorld(false);
		return false;
	}

	// Provider socket 朝向 Yaw = 90°，允许自由旋转 (!bConstrainYaw)
	FHB_SnapSocket S;
	S.LocalOffset = FVector(0, 0, 50);
	S.LocalRotation = FRotator(0, 90, 0);
	S.CategoryTag = HB_Tags::Socket::Floor;
	S.bConstrainYaw = false;
	Registry->RegisterProvider(ProviderId, FTransform::Identity, { S });

	UHB_Rule_RequireSnap* Rule = NewObject<UHB_Rule_RequireSnap>(World);
	Rule->RequiredSocketCategoryTag = HB_Tags::Socket::Floor;
	Rule->AttachDirection = EHB_AttachDirection::Down;
	Rule->SearchDistance = 200.f;

	FBuildPlacementContext Context;
	Context.World = World;

	// 玩家在客户端旋转后 RequestedTransform.Rotation.Yaw = 135°
	FBuildPlacementRequest Request;
	Request.RequestedTransform.Location = FVector(0, 0, 60);
	Request.RequestedTransform.Rotation = FRotator(0, 135, 0);

	const FBuildResult Result = Rule->Evaluate(Context, Request, nullptr);
	TestTrue(TEXT("bSuccess"), Result.bSuccess);
	TestTrue(TEXT("ResolvedSnapTransformValid"), Result.bResolvedSnapTransformValid);

	// 核心断言：ResolvedSnapTransform 的 Yaw 必须严格等于 RequestedTransform.Rotation.Yaw (135°)，
	// 绝对不能变成 SocketRot.Yaw + RequestedYaw = 90° + 135° = 225° (缺陷 1 复核防退化断言)
	const float ResolvedYaw = Result.ResolvedSnapTransform.Rotator().Yaw;
	TestEqual(TEXT("Resolved Yaw matches player requested world yaw exactly (not compounded)"), ResolvedYaw, 135.f);

	// 校验 bConstrainYaw = true 时的强制对齐行为
	FHB_SnapSocket ConstrainedSocket;
	ConstrainedSocket.LocalOffset = FVector(100, 0, 50);
	ConstrainedSocket.LocalRotation = FRotator(0, 90, 0);
	ConstrainedSocket.CategoryTag = HB_Tags::Socket::Floor;
	ConstrainedSocket.bConstrainYaw = true;
	Registry->RegisterProvider(ProviderId, FTransform::Identity, { S, ConstrainedSocket });

	Request.RequestedTransform.Location = FVector(100, 0, 60);
	Request.RequestedTransform.Rotation = FRotator(0, 135, 0);
	const FBuildResult ResultConstrained = Rule->Evaluate(Context, Request, nullptr);
	TestTrue(TEXT("bSuccess constrained"), ResultConstrained.bSuccess);
	const float ConstrainedYaw = ResultConstrained.ResolvedSnapTransform.Rotator().Yaw;
	TestEqual(TEXT("Constrained socket strictly enforces socket yaw (90°)"), ConstrainedYaw, 90.f);

	World->DestroyWorld(false);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
