// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Types/HB_Tags.h"
#include "Engine/World.h"
#include "Subsystems/HB_SnapRegistry.h"
#include "Types/HB_SnapTypes.h"

namespace HB_SnapRegistryTestUtils
{
	static UWorld* CreateTestWorld()
	{
		return UWorld::CreateWorld(EWorldType::Game, /*bInformEngineOfWorld*/ false);
	}

	static FHB_SnapSocket MakeSocket(const FVector& LocalOffset, const FRotator& LocalRotation, const FGameplayTag& Tag)
	{
		FHB_SnapSocket Socket;
		Socket.LocalOffset = LocalOffset;
		Socket.LocalRotation = LocalRotation;
		Socket.CategoryTag = Tag;
		return Socket;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_SnapRegistry_RegisterAndUnregister,
	"HomelandBuilder.Snap.Registry.RegisterAndUnregister",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_SnapRegistry_RegisterAndUnregister::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = HB_SnapRegistryTestUtils::CreateTestWorld();
	UHB_SnapRegistry* Registry = World ? World->GetSubsystem<UHB_SnapRegistry>() : nullptr;
	if (!TestNotNull(TEXT("Registry"), Registry))
	{
		if (World) World->DestroyWorld(false);
		return false;
	}

	const FGuid PId = FGuid::NewGuid();
	TArray<FHB_SnapSocket> Sockets;
	Sockets.Add(HB_SnapRegistryTestUtils::MakeSocket(FVector(0, 0, 50), FRotator::ZeroRotator, HB_Tags::Socket::Floor));

	Registry->RegisterProvider(PId, FTransform::Identity, Sockets);
	TestTrue(TEXT("registered"), Registry->IsProviderRegistered(PId));
	TestEqual(TEXT("count=1"), Registry->GetProviderCount(), 1);

	const bool bUn = Registry->UnregisterProvider(PId);
	TestTrue(TEXT("unregister returns true"), bUn);
	TestFalse(TEXT("not registered after unregister"), Registry->IsProviderRegistered(PId));

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_SnapRegistry_FindCompatibleSocket_Hit,
	"HomelandBuilder.Snap.Registry.FindCompatibleSocketHit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_SnapRegistry_FindCompatibleSocket_Hit::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = HB_SnapRegistryTestUtils::CreateTestWorld();
	UHB_SnapRegistry* Registry = World ? World->GetSubsystem<UHB_SnapRegistry>() : nullptr;
	if (!TestNotNull(TEXT("Registry"), Registry))
	{
		if (World) World->DestroyWorld(false);
		return false;
	}

	// 注册 Provider：socket LocalOffset=(0,0,50) Identity rotation （朝 +Z 上方）
	// CategoryTag = HB_Tags::Socket::Floor
	const FGuid PId = FGuid::NewGuid();
	TArray<FHB_SnapSocket> Sockets;
	Sockets.Add(HB_SnapRegistryTestUtils::MakeSocket(FVector(0, 0, 50), FRotator::ZeroRotator, HB_Tags::Socket::Floor));
	Registry->RegisterProvider(PId, FTransform::Identity, Sockets);

	// 附件期望 Direction=Down (基座在下) + CategoryTag=Floor → 应命中
	FHB_SnapSocketHandle Handle;
	FTransform OutT;
	const bool bHit = Registry->FindCompatibleSocket(
		FVector(0, 0, 60), // 在 socket 上方 10cm（query point）
		EHB_AttachDirection::Down,
		HB_Tags::Socket::Floor,
		200.f,
		Handle, OutT);
	TestTrue(TEXT("Hit"), bHit);
	TestTrue(TEXT("Handle valid"), Handle.IsValid());
	TestEqual(TEXT("ProviderId"), Handle.ProviderId, PId);
	TestEqual(TEXT("SocketIndex"), Handle.SocketIndex, 0);
	TestEqual(TEXT("Socket world Z"), OutT.GetLocation().Z, 50.0, 1e-3);

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_SnapRegistry_FindCompatibleSocket_Miss,
	"HomelandBuilder.Snap.Registry.FindCompatibleSocketMiss",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_SnapRegistry_FindCompatibleSocket_Miss::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = HB_SnapRegistryTestUtils::CreateTestWorld();
	UHB_SnapRegistry* Registry = World ? World->GetSubsystem<UHB_SnapRegistry>() : nullptr;
	if (!TestNotNull(TEXT("Registry"), Registry))
	{
		if (World) World->DestroyWorld(false);
		return false;
	}

	const FGuid PId = FGuid::NewGuid();
	TArray<FHB_SnapSocket> Sockets;
	Sockets.Add(HB_SnapRegistryTestUtils::MakeSocket(FVector(0, 0, 50), FRotator::ZeroRotator, HB_Tags::Socket::Floor));
	Registry->RegisterProvider(PId, FTransform::Identity, Sockets);

	FHB_SnapSocketHandle Handle;
	FTransform OutT;

	// CategoryTag 不匹配 → 不命中
	const bool bWrongTag = Registry->FindCompatibleSocket(FVector(0, 0, 60), EHB_AttachDirection::Down, HB_Tags::Socket::Wall, 200.f, Handle, OutT);
	TestFalse(TEXT("WrongTag → miss"), bWrongTag);

	// Direction 反向 → 不命中（socket 朝 +Z，附件要求 Up→需要 socket 朝 -Z）
	const bool bWrongDir = Registry->FindCompatibleSocket(FVector(0, 0, 40), EHB_AttachDirection::Up, HB_Tags::Socket::Floor, 200.f, Handle, OutT);
	TestFalse(TEXT("WrongDir → miss"), bWrongDir);

	// 距离过远 → 不命中
	const bool bFar = Registry->FindCompatibleSocket(FVector(0, 0, 1000), EHB_AttachDirection::Down, HB_Tags::Socket::Floor, 200.f, Handle, OutT);
	TestFalse(TEXT("FarAway → miss"), bFar);

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_SnapRegistry_OccupyAndRelease,
	"HomelandBuilder.Snap.Registry.OccupyAndRelease",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_SnapRegistry_OccupyAndRelease::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = HB_SnapRegistryTestUtils::CreateTestWorld();
	UHB_SnapRegistry* Registry = World ? World->GetSubsystem<UHB_SnapRegistry>() : nullptr;
	if (!TestNotNull(TEXT("Registry"), Registry))
	{
		if (World) World->DestroyWorld(false);
		return false;
	}

	const FGuid PId = FGuid::NewGuid();
	TArray<FHB_SnapSocket> Sockets;
	Sockets.Add(HB_SnapRegistryTestUtils::MakeSocket(FVector(0, 0, 50), FRotator::ZeroRotator, HB_Tags::Socket::Floor));
	Registry->RegisterProvider(PId, FTransform::Identity, Sockets);

	FHB_SnapSocketHandle Handle{ PId, 0 };

	const FPlacedObjectId AttacherA(FGuid::NewGuid());
	const FPlacedObjectId AttacherB(FGuid::NewGuid());

	TestFalse(TEXT("initially empty"), Registry->IsSocketOccupied(Handle));

	TestTrue(TEXT("occupy by A"), Registry->OccupySocket(Handle, AttacherA));
	TestTrue(TEXT("occupied"), Registry->IsSocketOccupied(Handle));

	// 同 attacher 重新 occupy 视为成功
	TestTrue(TEXT("occupy by A again (idempotent)"), Registry->OccupySocket(Handle, AttacherA));

	// 不同 attacher → 拒绝
	TestFalse(TEXT("occupy by B blocked"), Registry->OccupySocket(Handle, AttacherB));

	// Release 必须用同 attacher
	TestFalse(TEXT("release by B mismatch"), Registry->ReleaseSocket(Handle, AttacherB));
	TestTrue(TEXT("release by A"), Registry->ReleaseSocket(Handle, AttacherA));
	TestFalse(TEXT("released"), Registry->IsSocketOccupied(Handle));

	// 再 occupy 成功
	TestTrue(TEXT("occupy by B after release"), Registry->OccupySocket(Handle, AttacherB));

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_SnapRegistry_MultiSocketSelectsByCategory,
	"HomelandBuilder.Snap.Registry.MultiSocketSelectsByCategory",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_SnapRegistry_MultiSocketSelectsByCategory::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = HB_SnapRegistryTestUtils::CreateTestWorld();
	UHB_SnapRegistry* Registry = World ? World->GetSubsystem<UHB_SnapRegistry>() : nullptr;
	if (!TestNotNull(TEXT("Registry"), Registry))
	{
		if (World) World->DestroyWorld(false);
		return false;
	}

	// 一 Provider 三 socket，仅第 2 个是 Floor，其余是 Wall
	const FGuid PId = FGuid::NewGuid();
	TArray<FHB_SnapSocket> Sockets;
	Sockets.Add(HB_SnapRegistryTestUtils::MakeSocket(FVector(100, 0, 50), FRotator::ZeroRotator, HB_Tags::Socket::Wall));
	Sockets.Add(HB_SnapRegistryTestUtils::MakeSocket(FVector(0, 0, 50), FRotator::ZeroRotator, HB_Tags::Socket::Floor));
	Sockets.Add(HB_SnapRegistryTestUtils::MakeSocket(FVector(-100, 0, 50), FRotator::ZeroRotator, HB_Tags::Socket::Wall));
	Registry->RegisterProvider(PId, FTransform::Identity, Sockets);

	FHB_SnapSocketHandle Handle;
	FTransform OutT;
	// query at 0,0,60，搜索半径足够大
	const bool bHit = Registry->FindCompatibleSocket(
		FVector(0, 0, 60),
		EHB_AttachDirection::Down,
		HB_Tags::Socket::Floor,
		500.f,
		Handle, OutT);
	TestTrue(TEXT("Hit"), bHit);
	TestEqual(TEXT("SocketIndex == 1"), Handle.SocketIndex, 1);

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_SnapRegistry_GetAttachmentsOfProvider,
	"HomelandBuilder.Snap.Registry.GetAttachmentsOfProvider",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_SnapRegistry_GetAttachmentsOfProvider::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = HB_SnapRegistryTestUtils::CreateTestWorld();
	UHB_SnapRegistry* Registry = World ? World->GetSubsystem<UHB_SnapRegistry>() : nullptr;
	if (!TestNotNull(TEXT("Registry"), Registry))
	{
		if (World) World->DestroyWorld(false);
		return false;
	}

	const FGuid PId = FGuid::NewGuid();
	TArray<FHB_SnapSocket> Sockets;
	Sockets.Add(HB_SnapRegistryTestUtils::MakeSocket(FVector(0, 0, 50), FRotator::ZeroRotator, HB_Tags::Socket::Floor));
	Sockets.Add(HB_SnapRegistryTestUtils::MakeSocket(FVector(100, 0, 50), FRotator::ZeroRotator, HB_Tags::Socket::Floor));
	Registry->RegisterProvider(PId, FTransform::Identity, Sockets);

	const FPlacedObjectId A(FGuid::NewGuid());
	const FPlacedObjectId B(FGuid::NewGuid());

	Registry->OccupySocket({ PId, 0 }, A);
	Registry->OccupySocket({ PId, 1 }, B);

	TArray<FPlacedObjectId> Attachments;
	Registry->GetAttachmentsOfProvider(PId, Attachments);
	TestEqual(TEXT("2 attached"), Attachments.Num(), 2);
	TestTrue(TEXT("contains A"), Attachments.ContainsByPredicate([&](const FPlacedObjectId& X){ return X.Value == A.Value; }));
	TestTrue(TEXT("contains B"), Attachments.ContainsByPredicate([&](const FPlacedObjectId& X){ return X.Value == B.Value; }));

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_SnapRegistry_MultiLevelCascadeAttachments,
	"HomelandBuilder.Snap.Registry.MultiLevelCascadeAttachments",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_SnapRegistry_MultiLevelCascadeAttachments::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = HB_SnapRegistryTestUtils::CreateTestWorld();
	UHB_SnapRegistry* Registry = World ? World->GetSubsystem<UHB_SnapRegistry>() : nullptr;
	if (!TestNotNull(TEXT("Registry"), Registry))
	{
		if (World) World->DestroyWorld(false);
		return false;
	}

	// Floor (Root provider)
	const FGuid FloorId = FGuid::NewGuid();
	TArray<FHB_SnapSocket> FloorSockets;
	FloorSockets.Add(HB_SnapRegistryTestUtils::MakeSocket(FVector(0, 0, 0), FRotator::ZeroRotator, HB_Tags::Socket::Floor));
	Registry->RegisterProvider(FloorId, FTransform::Identity, FloorSockets);

	// Wall (Child of Floor, and also a provider)
	const FPlacedObjectId WallId(FGuid::NewGuid());
	TArray<FHB_SnapSocket> WallSockets;
	WallSockets.Add(HB_SnapRegistryTestUtils::MakeSocket(FVector(0, 0, 200), FRotator::ZeroRotator, HB_Tags::Socket::Wall));
	Registry->RegisterProvider(WallId.Value, FTransform::Identity, WallSockets);
	Registry->OccupySocket({ FloorId, 0 }, WallId);

	// Ceiling (Child of Wall, and also a provider)
	const FPlacedObjectId CeilingId(FGuid::NewGuid());
	TArray<FHB_SnapSocket> CeilingSockets;
	CeilingSockets.Add(HB_SnapRegistryTestUtils::MakeSocket(FVector(0, 0, 200), FRotator::ZeroRotator, HB_Tags::Socket::Ceiling));
	Registry->RegisterProvider(CeilingId.Value, FTransform::Identity, CeilingSockets);
	Registry->OccupySocket({ WallId.Value, 0 }, CeilingId);

	// Light (Child of Ceiling, leaf object)
	const FPlacedObjectId LightId(FGuid::NewGuid());
	Registry->OccupySocket({ CeilingId.Value, 0 }, LightId);

	TArray<FPlacedObjectId> Attachments;
	Registry->GetAttachmentsOfProvider(FloorId, Attachments);
	TestEqual(TEXT("BFS collects all 3 nested levels"), Attachments.Num(), 3);
	TestTrue(TEXT("Contains WallId"), Attachments.ContainsByPredicate([&](const FPlacedObjectId& X) { return X.Value == WallId.Value; }));
	TestTrue(TEXT("Contains CeilingId"), Attachments.ContainsByPredicate([&](const FPlacedObjectId& X) { return X.Value == CeilingId.Value; }));
	TestTrue(TEXT("Contains LightId"), Attachments.ContainsByPredicate([&](const FPlacedObjectId& X) { return X.Value == LightId.Value; }));

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_SnapRegistry_CyclicAttachmentImmunity,
	"HomelandBuilder.Snap.Registry.CyclicAttachmentImmunity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_SnapRegistry_CyclicAttachmentImmunity::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	TestNotNull(TEXT("World"), World);
	if (!World) return false;

	UHB_SnapRegistry* Registry = World->GetSubsystem<UHB_SnapRegistry>();
	TestNotNull(TEXT("Registry"), Registry);
	if (!Registry)
	{
		World->DestroyWorld(false);
		return false;
	}

	const FGuid AId = FGuid::NewGuid();
	const FGuid BId = FGuid::NewGuid();

	TArray<FHB_SnapSocket> ASockets;
	ASockets.Add(HB_SnapRegistryTestUtils::MakeSocket(FVector::ZeroVector, FRotator::ZeroRotator, HB_Tags::Socket::Floor));
	Registry->RegisterProvider(AId, FTransform::Identity, ASockets);

	TArray<FHB_SnapSocket> BSockets;
	BSockets.Add(HB_SnapRegistryTestUtils::MakeSocket(FVector(0, 0, 50), FRotator::ZeroRotator, HB_Tags::Socket::Floor));
	Registry->RegisterProvider(BId, FTransform::Identity, BSockets);

	// Create artificial cycle: A occupies B, and B occupies A
	Registry->OccupySocket({ AId, 0 }, FPlacedObjectId(BId));
	Registry->OccupySocket({ BId, 0 }, FPlacedObjectId(AId));

	TArray<FPlacedObjectId> Attachments;
	Registry->GetAttachmentsOfProvider(AId, Attachments);
	TestEqual(TEXT("Cycle immunity prevents infinite loop and duplicates"), Attachments.Num(), 1);
	if (Attachments.Num() > 0)
	{
		TestEqual(TEXT("Only B is attached to A"), Attachments[0].Value, BId);
	}

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_SnapRegistry_SharedMultipleSocketAttachments,
	"HomelandBuilder.Snap.Registry.SharedMultipleSocketAttachments",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_SnapRegistry_SharedMultipleSocketAttachments::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = HB_SnapRegistryTestUtils::CreateTestWorld();
	UHB_SnapRegistry* Registry = World ? World->GetSubsystem<UHB_SnapRegistry>() : nullptr;
	if (!TestNotNull(TEXT("Registry"), Registry))
	{
		if (World) World->DestroyWorld(false);
		return false;
	}

	const FGuid ProviderId = FGuid::NewGuid();
	FHB_SnapSocket SharedSocket = HB_SnapRegistryTestUtils::MakeSocket(FVector(0, 0, 100), FRotator::ZeroRotator, HB_Tags::Socket::Wall);
	SharedSocket.OccupancyPolicy = EHB_SnapOccupancyPolicy::SharedMultiple;

	TArray<FHB_SnapSocket> Sockets;
	Sockets.Add(SharedSocket);
	Registry->RegisterProvider(ProviderId, FTransform::Identity, Sockets);

	const FPlacedObjectId Decor1(FGuid::NewGuid());
	const FPlacedObjectId Decor2(FGuid::NewGuid());

	// 1. Occupy with Decor1
	TestTrue(TEXT("Decor1 occupies shared socket"), Registry->OccupySocket({ ProviderId, 0 }, Decor1));

	// 2. Occupy with Decor2 (must succeed and NOT overwrite Decor1)
	TestTrue(TEXT("Decor2 occupies same shared socket"), Registry->OccupySocket({ ProviderId, 0 }, Decor2));

	// 3. Verify GetSocketOccupants returns both
	TArray<FPlacedObjectId> Occupants;
	TestTrue(TEXT("GetSocketOccupants succeeded"), Registry->GetSocketOccupants({ ProviderId, 0 }, Occupants));
	TestEqual(TEXT("Two occupants in slot 0"), Occupants.Num(), 2);
	TestTrue(TEXT("Occupants contains Decor1"), Occupants.Contains(Decor1));
	TestTrue(TEXT("Occupants contains Decor2"), Occupants.Contains(Decor2));

	// 4. Verify GetAttachmentsOfProvider returns both
	TArray<FPlacedObjectId> Attachments;
	Registry->GetAttachmentsOfProvider(ProviderId, Attachments);
	TestEqual(TEXT("Two attachments on Provider"), Attachments.Num(), 2);
	TestTrue(TEXT("Attachments contains Decor1"), Attachments.Contains(Decor1));
	TestTrue(TEXT("Attachments contains Decor2"), Attachments.Contains(Decor2));

	// 5. Release Decor1 individually
	TestTrue(TEXT("Release Decor1"), Registry->ReleaseSocket({ ProviderId, 0 }, Decor1));
	Attachments.Reset();
	Registry->GetAttachmentsOfProvider(ProviderId, Attachments);
	TestEqual(TEXT("One attachment remains"), Attachments.Num(), 1);
	TestEqual(TEXT("Decor2 remains attached"), Attachments[0], Decor2);

	// 6. Release Decor2
	TestTrue(TEXT("Release Decor2"), Registry->ReleaseSocket({ ProviderId, 0 }, Decor2));
	Attachments.Reset();
	Registry->GetAttachmentsOfProvider(ProviderId, Attachments);
	TestEqual(TEXT("No attachments remain"), Attachments.Num(), 0);

	World->DestroyWorld(false);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
