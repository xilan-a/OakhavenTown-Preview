// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Types/HB_CoreTypes.h"
#include "Types/HB_Tags.h"
#include "Engine/World.h"
#include "Subsystems/HB_SnapRegistry.h"
#include "Types/HB_SnapTypes.h"
#include "Tests/HB_TestScaffolding.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_SnapCandidateSortingTest,
	"HomelandBuilder.Snap.Stability.CandidateSortingDeterminism",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_SnapCandidateSortingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = FHB_TestScaffolding::CreateTestWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;

	UHB_SnapRegistry* Registry = World->GetSubsystem<UHB_SnapRegistry>();
	if (!TestNotNull(TEXT("Registry"), Registry))
	{
		FHB_TestScaffolding::DestroyTestWorld(World);
		return false;
	}

	const FGuid ProviderId = FGuid::NewGuid();
	TArray<FHB_SnapSocket> Sockets;

	// Socket 0: 基础槽位，距离 100，Priority 0
	FHB_SnapSocket SockA = FHB_TestScaffolding::MakeSocket(FVector(100.f, 0.f, 0.f));
	SockA.SocketId = FName(TEXT("Socket_A"));
	SockA.Priority = 0;
	Sockets.Add(SockA);

	// Socket 1: 高优先级槽位，距离 120，Priority 10 -> 即使略远，也应排在首位
	FHB_SnapSocket SockB = FHB_TestScaffolding::MakeSocket(FVector(120.f, 0.f, 0.f));
	SockB.SocketId = FName(TEXT("Socket_B"));
	SockB.Priority = 10;
	Sockets.Add(SockB);

	// Socket 2: 近距离槽位，距离 50，Priority 0 -> 应排在 Socket A 之前
	FHB_SnapSocket SockC = FHB_TestScaffolding::MakeSocket(FVector(50.f, 0.f, 0.f));
	SockC.SocketId = FName(TEXT("Socket_C"));
	SockC.Priority = 0;
	Sockets.Add(SockC);

	Registry->RegisterProvider(ProviderId, FTransform::Identity, Sockets);

	FHB_SnapQuery Query;
	Query.QueryLocation = FVector::ZeroVector;
	Query.RequiredDirection = EHB_AttachDirection::Down;
	Query.RequiredCategoryTag = HB_Tags::Socket::Floor;
	Query.MaxSearchDistance = 500.f;

	TArray<FHB_SnapCandidate> Candidates;
	Registry->QuerySnapCandidates(Query, Candidates);

	TestEqual(TEXT("Candidate count"), Candidates.Num(), 3);
	if (Candidates.Num() == 3)
	{
		// 验证第一名必须是高优先级 SockB
		TestEqual(TEXT("Top candidate should be high priority SockB"), Candidates[0].SocketId, FName(TEXT("Socket_B")));
		// 验证第二名必须是较近的 SockC
		TestEqual(TEXT("Second candidate should be closer SockC"), Candidates[1].SocketId, FName(TEXT("Socket_C")));
		// 验证第三名是 SockA
		TestEqual(TEXT("Third candidate should be SockA"), Candidates[2].SocketId, FName(TEXT("Socket_A")));
	}

	FHB_TestScaffolding::DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_SnapShortTransactionLockTest,
	"HomelandBuilder.Snap.Stability.ShortTransactionLock",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_SnapShortTransactionLockTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = FHB_TestScaffolding::CreateTestWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;

	UHB_SnapRegistry* Registry = World->GetSubsystem<UHB_SnapRegistry>();
	if (!TestNotNull(TEXT("Registry"), Registry))
	{
		FHB_TestScaffolding::DestroyTestWorld(World);
		return false;
	}

	const FGuid ProviderId = FGuid::NewGuid();
	TArray<FHB_SnapSocket> Sockets = { FHB_TestScaffolding::MakeSocket() };
	Registry->RegisterProvider(ProviderId, FTransform::Identity, Sockets);

	FHB_SnapSocketHandle Handle;
	Handle.ProviderId = ProviderId;
	Handle.SocketIndex = 0;

	const FGuid ClientA = FGuid::NewGuid();
	const FGuid ClientB = FGuid::NewGuid();

	// Client A 尝试锁定该插槽
	TestTrue(TEXT("Client A should acquire lock"), Registry->TryAcquireSocketLock(Handle, ClientA, 5.0f));
	TestTrue(TEXT("Socket should be locked"), Registry->IsSocketLocked(Handle));

	// Client B 尝试争抢该插槽 -> 必须被拒绝
	TestFalse(TEXT("Client B contention must fail while locked"), Registry->TryAcquireSocketLock(Handle, ClientB, 5.0f));

	// Client A 显式释放锁
	TestTrue(TEXT("Client A can release lock"), Registry->ReleaseSocketLock(Handle, ClientA));
	TestFalse(TEXT("Socket should no longer be locked"), Registry->IsSocketLocked(Handle));

	// Client B 再次获取 -> 成功
	TestTrue(TEXT("Client B can acquire lock after release"), Registry->TryAcquireSocketLock(Handle, ClientB, 5.0f));

	FHB_TestScaffolding::DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_SnapChainDepthConstraintTest,
	"HomelandBuilder.Snap.Stability.ChainDepthConstraint",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_SnapChainDepthConstraintTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = FHB_TestScaffolding::CreateTestWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;

	UHB_SnapRegistry* Registry = World->GetSubsystem<UHB_SnapRegistry>();
	if (!TestNotNull(TEXT("Registry"), Registry))
	{
		FHB_TestScaffolding::DestroyTestWorld(World);
		return false;
	}

	const FGuid ProviderId = FGuid::NewGuid();
	FHB_SnapSocket Socket = FHB_TestScaffolding::MakeSocket();
	Socket.MaxChainDepth = 2; // 限制最大链深度为 2
	Registry->RegisterProvider(ProviderId, FTransform::Identity, { Socket });

	// 链深度为 1 时查询 -> 合法
	FHB_SnapQuery ValidQuery;
	ValidQuery.RequiredCategoryTag = HB_Tags::Socket::Floor;
	ValidQuery.CurrentChainDepth = 1;
	TArray<FHB_SnapCandidate> ValidCandidates;
	Registry->QuerySnapCandidates(ValidQuery, ValidCandidates);
	TestEqual(TEXT("Candidate count"), ValidCandidates.Num(), 1);
	if (ValidCandidates.Num() > 0)
	{
		TestTrue(TEXT("Chain depth 1 should be valid"), ValidCandidates[0].bIsValid);
	}

	// 链深度为 2 时查询（达到或超过上限） -> 被拒绝
	FHB_SnapQuery OverDepthQuery;
	OverDepthQuery.RequiredCategoryTag = HB_Tags::Socket::Floor;
	OverDepthQuery.CurrentChainDepth = 2;
	TArray<FHB_SnapCandidate> OverDepthCandidates;
	Registry->QuerySnapCandidates(OverDepthQuery, OverDepthCandidates);
	TestEqual(TEXT("Candidate count"), OverDepthCandidates.Num(), 1);
	if (OverDepthCandidates.Num() > 0)
	{
		TestFalse(TEXT("Chain depth 2 must be rejected"), OverDepthCandidates[0].bIsValid);
	}

	FHB_TestScaffolding::DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_SnapProviderUnregisterCleansOccupancyTest,
	"HomelandBuilder.Snap.Stability.ProviderUnregisterCleansOccupancy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_SnapProviderUnregisterCleansOccupancyTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = FHB_TestScaffolding::CreateTestWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;

	UHB_SnapRegistry* Registry = World->GetSubsystem<UHB_SnapRegistry>();
	if (!TestNotNull(TEXT("Registry"), Registry))
	{
		FHB_TestScaffolding::DestroyTestWorld(World);
		return false;
	}

	const FGuid ProviderId = FGuid::NewGuid();
	Registry->RegisterProvider(ProviderId, FTransform::Identity, { FHB_TestScaffolding::MakeSocket() });

	FHB_SnapSocketHandle Handle;
	Handle.ProviderId = ProviderId;
	Handle.SocketIndex = 0;

	const FPlacedObjectId Attacher(FGuid::NewGuid());
	TestTrue(TEXT("Occupy socket"), Registry->OccupySocket(Handle, Attacher));
	TestTrue(TEXT("Socket should be occupied"), Registry->IsSocketOccupied(Handle));

	// 注销 Provider
	TestTrue(TEXT("Unregister provider"), Registry->UnregisterProvider(ProviderId));
	TestFalse(TEXT("Provider is no longer registered"), Registry->IsProviderRegistered(ProviderId));
	TestFalse(TEXT("Handle query returns false for unallocated"), Registry->IsSocketOccupied(Handle));

	FHB_TestScaffolding::DestroyTestWorld(World);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
