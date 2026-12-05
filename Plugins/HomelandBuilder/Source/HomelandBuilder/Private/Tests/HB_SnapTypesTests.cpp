// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Types/HB_SnapTypes.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"

namespace HB_SnapTypesTestUtils
{
	constexpr float Tolerance = KINDA_SMALL_NUMBER;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_SnapTypes_DirectionVectors,
	"HomelandBuilder.Snap.Types.AttachDirectionVectors",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_SnapTypes_DirectionVectors::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FRotator IdentityRot = FRotator::ZeroRotator;

	using HB_SnapTypesTestUtils::Tolerance;

	TestEqual(TEXT("Down")    , HB_AttachDirectionToWorldVector(EHB_AttachDirection::Down,    IdentityRot), FVector(0.f, 0.f, -1.f), Tolerance);
	TestEqual(TEXT("Up")      , HB_AttachDirectionToWorldVector(EHB_AttachDirection::Up,      IdentityRot), FVector(0.f, 0.f,  1.f), Tolerance);
	TestEqual(TEXT("North")   , HB_AttachDirectionToWorldVector(EHB_AttachDirection::North,   IdentityRot), FVector( 1.f, 0.f, 0.f), Tolerance);
	TestEqual(TEXT("South")   , HB_AttachDirectionToWorldVector(EHB_AttachDirection::South,   IdentityRot), FVector(-1.f, 0.f, 0.f), Tolerance);
	TestEqual(TEXT("East")    , HB_AttachDirectionToWorldVector(EHB_AttachDirection::East,    IdentityRot), FVector(0.f,  1.f, 0.f), Tolerance);
	TestEqual(TEXT("West")    , HB_AttachDirectionToWorldVector(EHB_AttachDirection::West,    IdentityRot), FVector(0.f, -1.f, 0.f), Tolerance);

	// Forward/Back 由 OwnerRotation.Vector() 决定。Identity 时 Forward=(1,0,0)。
	TestEqual(TEXT("Forward(Identity)"), HB_AttachDirectionToWorldVector(EHB_AttachDirection::Forward, IdentityRot), FVector(1.f, 0.f, 0.f), Tolerance);
	TestEqual(TEXT("Back(Identity)")   , HB_AttachDirectionToWorldVector(EHB_AttachDirection::Back,    IdentityRot), FVector(-1.f, 0.f, 0.f), Tolerance);

	// Yaw=90° 时 Forward 从 +X 转到 +Y。
	const FRotator Yaw90(0.f, 90.f, 0.f);
	const FVector ForwardYaw90 = HB_AttachDirectionToWorldVector(EHB_AttachDirection::Forward, Yaw90);
	TestTrue(TEXT("Forward(Yaw90) ~= (0,1,0)"),
		FMath::IsNearlyEqual(ForwardYaw90.X, 0.f, 1e-4f) &&
		FMath::IsNearlyEqual(ForwardYaw90.Y, 1.f, 1e-4f) &&
		FMath::IsNearlyEqual(ForwardYaw90.Z, 0.f, 1e-4f));

	const FVector BackYaw90 = HB_AttachDirectionToWorldVector(EHB_AttachDirection::Back, Yaw90);
	TestTrue(TEXT("Back(Yaw90) ~= (0,-1,0)"),
		FMath::IsNearlyEqual(BackYaw90.X, 0.f, 1e-4f) &&
		FMath::IsNearlyEqual(BackYaw90.Y, -1.f, 1e-4f) &&
		FMath::IsNearlyEqual(BackYaw90.Z, 0.f, 1e-4f));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_SnapTypes_SocketHandleEqualityAndHash,
	"HomelandBuilder.Snap.Types.SocketHandleEqualityAndHash",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_SnapTypes_SocketHandleEqualityAndHash::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FHB_SnapSocketHandle A;
	A.ProviderId = FGuid::NewGuid();
	A.SocketIndex = 0;

	FHB_SnapSocketHandle B = A;
	TestTrue(TEXT("A == B"), A == B);
	TestEqual(TEXT("Hash(A) == Hash(B)"), GetTypeHash(A), GetTypeHash(B));

	FHB_SnapSocketHandle C = A;
	C.SocketIndex = 1;
	TestTrue(TEXT("A != C"), A != C);

	FHB_SnapSocketHandle Invalid;
	TestFalse(TEXT("default invalid"), Invalid.IsValid());
	TestTrue(TEXT("A valid"), A.IsValid());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_SnapTypes_SocketSerializationRoundTrip,
	"HomelandBuilder.Snap.Types.SocketSerializationRoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_SnapTypes_SocketSerializationRoundTrip::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FHB_SnapSocket Original;
	Original.LocalOffset = FVector(10.f, -5.f, 25.f);
	Original.LocalRotation = FRotator(0.f, 90.f, 0.f);
	Original.CategoryTag = FGameplayTag(); // Empty tag is fine for serialization

	TArray<uint8> Buffer;
	{
		FMemoryWriter Writer(Buffer);
		FHB_SnapSocket::StaticStruct()->SerializeBin(Writer, &Original);
	}

	FHB_SnapSocket Restored;
	{
		FMemoryReader Reader(Buffer);
		FHB_SnapSocket::StaticStruct()->SerializeBin(Reader, &Restored);
	}

	TestEqual(TEXT("LocalOffset"), Restored.LocalOffset, Original.LocalOffset);
	TestTrue(TEXT("LocalRotation"), Restored.LocalRotation.Equals(Original.LocalRotation));
	TestTrue(TEXT("CategoryTag matches"), Restored.CategoryTag == Original.CategoryTag);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
