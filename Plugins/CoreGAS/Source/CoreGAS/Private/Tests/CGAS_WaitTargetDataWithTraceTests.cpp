// Copyright Cooker. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Abilities/GameplayAbilityTargetTypes.h"
#include "Components/BoxComponent.h"
#include "Modules/CGAS_WaitTargetDataWithTrace.h"
#include "Tests/CGAS_TestScaffold.h"
#include <limits>

namespace CGAS_WaitTargetDataTraceTests
{
	static AActor* SpawnBlockingBox(UWorld* World, const FVector& Location, const FVector& Extent)
	{
		if (!World) return nullptr;

		AActor* Actor = World->SpawnActor<AActor>();
		if (!Actor) return nullptr;

		UBoxComponent* Box = NewObject<UBoxComponent>(Actor);
		if (!Box) return nullptr;
		Actor->SetRootComponent(Box);
		Actor->AddInstanceComponent(Box);
		Box->SetBoxExtent(Extent);
		Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Box->SetCollisionResponseToAllChannels(ECR_Block);
		Box->RegisterComponent();
		Actor->SetActorLocation(Location);
		return Actor;
	}

	static FGameplayAbilityTargetDataHandle MakeTargetData(
		AActor* HitActor,
		const FVector& TraceStart,
		const FVector& HitLocation)
	{
		UPrimitiveComponent* HitComponent = HitActor ? Cast<UPrimitiveComponent>(HitActor->GetRootComponent()) : nullptr;
		FHitResult Hit(HitActor, HitComponent, HitLocation, FVector::BackwardVector);
		Hit.TraceStart = TraceStart;
		Hit.TraceEnd = HitLocation;
		Hit.Location = HitLocation;
		Hit.ImpactPoint = HitLocation;

		FGameplayAbilityTargetData_SingleTargetHit* TargetData = new FGameplayAbilityTargetData_SingleTargetHit();
		TargetData->HitResult = Hit;

		FGameplayAbilityTargetDataHandle Handle;
		Handle.Add(TargetData);
		return Handle;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_WaitTargetDataWithTraceServerValidationTest,
	"CoreGAS.Tasks.WaitTargetDataWithTrace.ServerValidationBoundaries",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_WaitTargetDataWithTraceServerValidationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace CGAS_WaitTargetDataTraceTests;

	FCGAS_TestWorldScope WorldScope(EWorldType::Game);
	UWorld* World = WorldScope.GetWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;

	AActor* Avatar = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("Avatar"), Avatar)) return false;
	Avatar->SetActorLocation(FVector::ZeroVector);

	AActor* Target = SpawnBlockingBox(World, FVector(500.f, 0.f, 0.f), FVector(25.f, 25.f, 25.f));
	if (!TestNotNull(TEXT("Target"), Target)) return false;

	const float MaxRange = 600.f;
	const FVector LegalStart = FVector::ZeroVector;

	FGameplayAbilityTargetDataHandle FarStartData = MakeTargetData(
		Target,
		FVector(1500.f, 0.f, 0.f),
		FVector(1550.f, 0.f, 0.f));
	TestFalse(TEXT("Server rejects trace start too far from avatar"),
		UCGAS_WaitTargetDataWithTrace::IsReplicatedTargetDataValidForServer(
			FarStartData, Avatar, MaxRange, NAME_None, ECC_Visibility));

	FGameplayAbilityTargetDataHandle OverRangeData = MakeTargetData(
		Target,
		LegalStart,
		FVector(900.f, 0.f, 0.f));
	TestFalse(TEXT("Server rejects target data beyond MaxRange"),
		UCGAS_WaitTargetDataWithTrace::IsReplicatedTargetDataValidForServer(
			OverRangeData, Avatar, MaxRange, NAME_None, ECC_Visibility));

	AActor* Blocker = SpawnBlockingBox(World, FVector(250.f, 0.f, 0.f), FVector(25.f, 25.f, 25.f));
	if (!TestNotNull(TEXT("Blocker"), Blocker)) return false;

	FGameplayAbilityTargetDataHandle BlockedData = MakeTargetData(
		Target,
		LegalStart,
		Target->GetActorLocation());
	TestFalse(TEXT("Server rejects target data blocked by another actor"),
		UCGAS_WaitTargetDataWithTrace::IsReplicatedTargetDataValidForServer(
			BlockedData, Avatar, MaxRange, NAME_None, ECC_Visibility));

	if (UPrimitiveComponent* BlockerRoot = Cast<UPrimitiveComponent>(Blocker->GetRootComponent()))
	{
		BlockerRoot->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}

	FGameplayAbilityTargetDataHandle ValidData = MakeTargetData(
		Target,
		LegalStart,
		Target->GetActorLocation());
	TestTrue(TEXT("Server accepts legal unobstructed target data"),
		UCGAS_WaitTargetDataWithTrace::IsReplicatedTargetDataValidForServer(
			ValidData, Avatar, MaxRange, NAME_None, ECC_Visibility));

	FGameplayAbilityTargetDataHandle ForgedActorData = MakeTargetData(
		Target,
		LegalStart,
		FVector(550.f, 200.f, 0.f));
	TestFalse(TEXT("Server rejects claimed actor when authoritative trace hits nothing"),
		UCGAS_WaitTargetDataWithTrace::IsReplicatedTargetDataValidForServer(
			ForgedActorData, Avatar, MaxRange, NAME_None, ECC_Visibility));

	return true;
}

/**
 * [CGAS-P0-12 回归测试] 验证服务端目标校验对 NaN/Inf 坐标、自命中、零长度伪造射线及穿墙起点偏移的拦截
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_WaitTargetDataWithTraceAntiCheatRegressionTest,
	"CoreGAS.Tasks.WaitTargetDataWithTrace.AntiCheatRegression",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_WaitTargetDataWithTraceAntiCheatRegressionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace CGAS_WaitTargetDataTraceTests;

	FCGAS_TestWorldScope WorldScope(EWorldType::Game);
	UWorld* World = WorldScope.GetWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;

	AActor* Avatar = SpawnBlockingBox(World, FVector::ZeroVector, FVector(25.f, 25.f, 25.f));
	if (!TestNotNull(TEXT("Avatar"), Avatar)) return false;

	AActor* Target = SpawnBlockingBox(World, FVector(450.f, 0.f, 0.f), FVector(25.f, 25.f, 25.f));
	if (!TestNotNull(TEXT("Target"), Target)) return false;

	const float MaxRange = 800.f;
	const double NaNVal = std::numeric_limits<double>::quiet_NaN();
	const double InfVal = std::numeric_limits<double>::infinity();

	// 1. NaN / Inf 坐标注入 (含目标与无目标两种路径) -> 必须拦截
	FGameplayAbilityTargetDataHandle NaNStartData = MakeTargetData(
		Target,
		FVector(NaNVal, 0.0, 0.0),
		Target->GetActorLocation());
	TestFalse(TEXT("Server rejects NaN TraceStart"),
		UCGAS_WaitTargetDataWithTrace::IsReplicatedTargetDataValidForServer(
			NaNStartData, Avatar, MaxRange, NAME_None, ECC_Visibility));

	FGameplayAbilityTargetDataHandle InfLocationData = MakeTargetData(
		Target,
		FVector::ZeroVector,
		FVector(InfVal, 0.0, 0.0));
	TestFalse(TEXT("Server rejects Inf Hit.Location"),
		UCGAS_WaitTargetDataWithTrace::IsReplicatedTargetDataValidForServer(
			InfLocationData, Avatar, MaxRange, NAME_None, ECC_Visibility));

	FGameplayAbilityTargetDataHandle NaNMissData = MakeTargetData(
		nullptr,
		FVector::ZeroVector,
		FVector(NaNVal, NaNVal, 0.0));
	TestFalse(TEXT("Server rejects NaN Hit.Location with null HitActor"),
		UCGAS_WaitTargetDataWithTrace::IsReplicatedTargetDataValidForServer(
			NaNMissData, Avatar, MaxRange, NAME_None, ECC_Visibility));

	FGameplayAbilityTargetDataHandle NaNImpactPointData = MakeTargetData(
		Target,
		FVector::ZeroVector,
		Target->GetActorLocation());
	if (FHitResult* MutableHit = const_cast<FHitResult*>(NaNImpactPointData.Get(0)->GetHitResult()))
	{
		MutableHit->ImpactPoint = FVector(0.0, NaNVal, 0.0);
	}
	TestFalse(TEXT("Server rejects NaN ImpactPoint"),
		UCGAS_WaitTargetDataWithTrace::IsReplicatedTargetDataValidForServer(
			NaNImpactPointData, Avatar, MaxRange, NAME_None, ECC_Visibility));

	// 2. 自命中伪造 (HitActor == Avatar) -> 必须拦截
	FGameplayAbilityTargetDataHandle SelfHitData = MakeTargetData(
		Avatar,
		FVector(50.f, 0.f, 0.f),
		Avatar->GetActorLocation());
	TestFalse(TEXT("Server rejects self-hit TargetData"),
		UCGAS_WaitTargetDataWithTrace::IsReplicatedTargetDataValidForServer(
			SelfHitData, Avatar, MaxRange, NAME_None, ECC_Visibility));

	// 3. 零长度伪造射线 (TraceStart == Hit.Location) -> 必须拦截
	AActor* CloseTarget = SpawnBlockingBox(World, FVector(120.f, 0.f, 0.f), FVector(25.f, 25.f, 25.f));
	if (!TestNotNull(TEXT("CloseTarget"), CloseTarget)) return false;
	const FVector ZeroLenPoint = CloseTarget->GetActorLocation();
	FGameplayAbilityTargetDataHandle ZeroLenData = MakeTargetData(CloseTarget, ZeroLenPoint, ZeroLenPoint);
	TestFalse(TEXT("Server rejects zero-length forged ray"),
		UCGAS_WaitTargetDataWithTrace::IsReplicatedTargetDataValidForServer(
			ZeroLenData, Avatar, MaxRange, NAME_None, ECC_Visibility));
	CloseTarget->Destroy();

	// 4. 穿墙起点偏移作弊：Avatar(0,0,0) 与 ClientTraceStart(250,0,0) 之间存在实体墙(150,0,0) -> 必须拦截
	AActor* Wall = SpawnBlockingBox(World, FVector(150.f, 0.f, 0.f), FVector(20.f, 200.f, 200.f));
	if (!TestNotNull(TEXT("Wall"), Wall)) return false;

	const FVector BehindWallStart(250.f, 0.f, 0.f);
	FGameplayAbilityTargetDataHandle WallClipData = MakeTargetData(
		Target,
		BehindWallStart,
		Target->GetActorLocation());
	TestFalse(TEXT("Server rejects TraceStart offset behind solid blocking wall"),
		UCGAS_WaitTargetDataWithTrace::IsReplicatedTargetDataValidForServer(
			WallClipData, Avatar, MaxRange, NAME_None, ECC_Visibility));

	// 移除墙体碰撞后，相同偏移起点应恢复为合法可接受
	if (UPrimitiveComponent* WallRoot = Cast<UPrimitiveComponent>(Wall->GetRootComponent()))
	{
		WallRoot->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
	TestTrue(TEXT("Server accepts unobstructed offset TraceStart once wall is removed"),
		UCGAS_WaitTargetDataWithTrace::IsReplicatedTargetDataValidForServer(
			WallClipData, Avatar, MaxRange, NAME_None, ECC_Visibility));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
