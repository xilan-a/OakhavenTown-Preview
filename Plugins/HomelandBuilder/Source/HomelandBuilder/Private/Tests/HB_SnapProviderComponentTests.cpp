// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Types/HB_Tags.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Components/HB_SnapProviderComponent.h"
#include "Subsystems/HB_SnapRegistry.h"
#include "Components/HB_SnapSocketMarkerComponent.h"
#include "Types/HB_SnapTypes.h"

namespace HB_SnapProviderComponentTestUtils
{
	static UWorld* CreateTestWorld()
	{
		return UWorld::CreateWorld(EWorldType::Game, /*bInformEngineOfWorld*/ false);
	}

	static AActor* SpawnSimpleActor(UWorld* World, const FTransform& T = FTransform::Identity)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AActor* Actor = World->SpawnActor<AActor>(AActor::StaticClass(), T, Params);
		if (Actor)
		{
			USceneComponent* Root = NewObject<USceneComponent>(Actor, TEXT("Root"));
			Actor->SetRootComponent(Root);
			Root->RegisterComponent();
		}
		return Actor;
	}

	static UHB_SnapProviderComponent* AttachProvider(AActor* Owner)
	{
		UHB_SnapProviderComponent* Comp = NewObject<UHB_SnapProviderComponent>(Owner, TEXT("Snap"));
		if (Comp)
		{
			Comp->RegisterComponent();
			Owner->AddInstanceComponent(Comp);
		}
		return Comp;
	}

	static UHB_SnapSocketMarkerComponent* AttachMarker(
		AActor* Owner,
		const FName ComponentName,
		const int32 SocketOrder,
		const FVector& RelativeLocation,
		const FGameplayTag& CategoryTag)
	{
		UHB_SnapSocketMarkerComponent* Marker =
			NewObject<UHB_SnapSocketMarkerComponent>(Owner, ComponentName);
		if (Marker)
		{
			Marker->SetupAttachment(Owner->GetRootComponent());
			Marker->SocketOrder = SocketOrder;
			Marker->CategoryTag = CategoryTag;
			Marker->SetRelativeLocation(RelativeLocation);
			Marker->RegisterComponent();
			Owner->AddInstanceComponent(Marker);
		}
		return Marker;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_SnapProvider_RefreshRegistrationRegisters,
	"HomelandBuilder.Snap.Provider.RefreshRegistrationRegisters",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_SnapProvider_RefreshRegistrationRegisters::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = HB_SnapProviderComponentTestUtils::CreateTestWorld();
	UHB_SnapRegistry* Registry = World ? World->GetSubsystem<UHB_SnapRegistry>() : nullptr;
	if (!TestNotNull(TEXT("Registry"), Registry))
	{
		if (World) World->DestroyWorld(false);
		return false;
	}

	AActor* Owner = HB_SnapProviderComponentTestUtils::SpawnSimpleActor(World);
	UHB_SnapProviderComponent* Provider = HB_SnapProviderComponentTestUtils::AttachProvider(Owner);
	if (!TestNotNull(TEXT("Provider"), Provider))
	{
		World->DestroyWorld(false);
		return false;
	}

	FHB_SnapSocket S;
	S.LocalOffset = FVector(0, 0, 50);
	S.LocalRotation = FRotator::ZeroRotator;
	S.CategoryTag = HB_Tags::Socket::Floor;
	Provider->Sockets.Add(S);

	// 直接触发注册（绕过 BeginPlay；BeginPlay 在动态 spawn 测试 World 中不会自动跑）。
	Provider->RefreshRegistration();

	TestTrue(TEXT("ProviderId valid"), Provider->GetProviderId().IsValid());
	TestTrue(TEXT("registered"), Registry->IsProviderRegistered(Provider->GetProviderId()));

	// FindCompatibleSocket 应能命中
	FHB_SnapSocketHandle Handle;
	FTransform OutT;
	const bool bHit = Registry->FindCompatibleSocket(FVector(0, 0, 60), EHB_AttachDirection::Down, HB_Tags::Socket::Floor, 200.f, Handle, OutT);
	TestTrue(TEXT("FindCompatibleSocket hit"), bHit);

	// 清理（手动 unregister 模拟 EndPlay 行为；Destroy 不一定触发 EndPlay 在动态 World）。
	const FGuid OldId = Provider->GetProviderId();
	Registry->UnregisterProvider(OldId);
	TestFalse(TEXT("not registered after unregister"), Registry->IsProviderRegistered(OldId));

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_SnapProvider_MarkersOverrideLegacyArray,
	"HomelandBuilder.Snap.Provider.MarkersOverrideLegacyArray",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_SnapProvider_MarkersOverrideLegacyArray::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = HB_SnapProviderComponentTestUtils::CreateTestWorld();
	UHB_SnapRegistry* Registry = World ? World->GetSubsystem<UHB_SnapRegistry>() : nullptr;
	if (!TestNotNull(TEXT("Registry"), Registry))
	{
		if (World) World->DestroyWorld(false);
		return false;
	}

	AActor* Owner = HB_SnapProviderComponentTestUtils::SpawnSimpleActor(World);
	UHB_SnapProviderComponent* Provider = HB_SnapProviderComponentTestUtils::AttachProvider(Owner);
	if (!TestNotNull(TEXT("Provider"), Provider))
	{
		World->DestroyWorld(false);
		return false;
	}

	FHB_SnapSocket Legacy;
	Legacy.LocalOffset = FVector(999.f, 0.f, 50.f);
	Legacy.CategoryTag = HB_Tags::Socket::Wall;
	Provider->Sockets.Add(Legacy);

	TestNotNull(TEXT("Marker 10"), HB_SnapProviderComponentTestUtils::AttachMarker(
		Owner, TEXT("Seat_10"), 10, FVector(100.f, 0.f, 50.f), HB_Tags::Socket::Floor));
	TestNotNull(TEXT("Marker 00"), HB_SnapProviderComponentTestUtils::AttachMarker(
		Owner, TEXT("Seat_00"), 0, FVector(0.f, 0.f, 50.f), HB_Tags::Socket::Floor));

	const TArray<FHB_SnapSocket> Resolved = Provider->GetResolvedSockets();
	TestEqual(TEXT("Markers replace legacy socket list"), Resolved.Num(), 2);
	if (Resolved.Num() == 2)
	{
		TestEqual(TEXT("SocketOrder determines first marker"), Resolved[0].LocalOffset.X, 0.0, 1e-3);
		TestEqual(TEXT("Second marker preserved"), Resolved[1].LocalOffset.X, 100.0, 1e-3);
	}

	Provider->RefreshRegistration();

	FHB_SnapSocketHandle SeatHandle;
	FTransform SeatTransform;
	TestTrue(TEXT("Resolved marker can be queried"), Registry->FindCompatibleSocket(
		FVector(0.f, 0.f, 60.f), EHB_AttachDirection::Down, HB_Tags::Socket::Floor,
		200.f, SeatHandle, SeatTransform));
	TestEqual(TEXT("Sorted marker uses stable socket index"), SeatHandle.SocketIndex, 0);

	FHB_SnapSocketHandle LegacyHandle;
	FTransform LegacyTransform;
	TestFalse(TEXT("Legacy sockets are ignored while markers exist"), Registry->FindCompatibleSocket(
		FVector(999.f, 0.f, 60.f), EHB_AttachDirection::Down, HB_Tags::Socket::Wall,
		200.f, LegacyHandle, LegacyTransform));

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_SnapProvider_RefreshTransformUpdatesSocketWorldPos,
	"HomelandBuilder.Snap.Provider.RefreshTransformUpdatesSocketWorldPos",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_SnapProvider_RefreshTransformUpdatesSocketWorldPos::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = HB_SnapProviderComponentTestUtils::CreateTestWorld();
	UHB_SnapRegistry* Registry = World ? World->GetSubsystem<UHB_SnapRegistry>() : nullptr;
	if (!TestNotNull(TEXT("Registry"), Registry))
	{
		if (World) World->DestroyWorld(false);
		return false;
	}

	AActor* Owner = HB_SnapProviderComponentTestUtils::SpawnSimpleActor(World);
	UHB_SnapProviderComponent* Provider = HB_SnapProviderComponentTestUtils::AttachProvider(Owner);

	FHB_SnapSocket S;
	S.LocalOffset = FVector(0, 0, 50);
	S.CategoryTag = HB_Tags::Socket::Floor;
	Provider->Sockets.Add(S);

	Provider->RefreshRegistration();

	// Move owner.
	const FVector NewOwnerPos(500, 0, 0);
	Owner->SetActorLocation(NewOwnerPos);
	Provider->RefreshTransform();

	FHB_SnapSocketHandle Handle;
	FTransform OutT;
	const bool bHit = Registry->FindCompatibleSocket(FVector(500, 0, 60), EHB_AttachDirection::Down, HB_Tags::Socket::Floor, 200.f, Handle, OutT);
	TestTrue(TEXT("Hit at new owner pos"), bHit);
	TestEqual(TEXT("Socket world X = 500"), OutT.GetLocation().X, 500.0, 1e-3);

	// 旧位置不应再命中
	FHB_SnapSocketHandle Handle2;
	const bool bOldHit = Registry->FindCompatibleSocket(FVector(0, 0, 60), EHB_AttachDirection::Down, HB_Tags::Socket::Floor, 200.f, Handle2, OutT);
	TestFalse(TEXT("Old pos no longer hit"), bOldHit);

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_SnapProvider_DestroyComponentUnregisters,
	"HomelandBuilder.Snap.Provider.DestroyComponentUnregisters",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_SnapProvider_DestroyComponentUnregisters::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = HB_SnapProviderComponentTestUtils::CreateTestWorld();
	UHB_SnapRegistry* Registry = World ? World->GetSubsystem<UHB_SnapRegistry>() : nullptr;
	if (!TestNotNull(TEXT("Registry"), Registry))
	{
		if (World) World->DestroyWorld(false);
		return false;
	}

	AActor* Owner = HB_SnapProviderComponentTestUtils::SpawnSimpleActor(World);
	UHB_SnapProviderComponent* Provider = HB_SnapProviderComponentTestUtils::AttachProvider(Owner);

	FHB_SnapSocket S;
	S.LocalOffset = FVector(0, 0, 50);
	S.CategoryTag = HB_Tags::Socket::Floor;
	Provider->Sockets.Add(S);

	Provider->RefreshRegistration();
	const FGuid Id = Provider->GetProviderId();
	TestTrue(TEXT("registered"), Registry->IsProviderRegistered(Id));

	// DestroyComponent 触发 OnComponentDestroyed → Unregister
	Provider->DestroyComponent();
	TestFalse(TEXT("unregistered after DestroyComponent"), Registry->IsProviderRegistered(Id));

	World->DestroyWorld(false);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
