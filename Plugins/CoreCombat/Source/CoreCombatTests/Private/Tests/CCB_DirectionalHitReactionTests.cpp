// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Types/CCB_DirectionalHitReactionTypes.h"
#include "Data/CCB_HitReactionProfile.h"

/**
 * 1. 四向受击扇区划分与边界严密性测试
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_HitReactionFourWayBoundariesTest, "CoreCombat.HitReaction.FourWaySectorBoundaries",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_HitReactionFourWayBoundariesTest::RunTest(const FString& Parameters)
{
	const FVector Facing(1.0f, 0.0f, 0.0f); // 角色朝向 +X
	float Angle = 0.0f;

	// 基础正向测试
	TestEqual(TEXT("0 deg is Front"), FCCB_HitDirectionSolver::ComputeHitDirection4Way(Facing, FVector(1.0f, 0.0f, 0.0f), Angle), ECCB_HitDirectionSector::Front);
	TestNearlyEqual(TEXT("Angle for 0 deg is 0"), Angle, 0.0f, 1e-3f);

	TestEqual(TEXT("90 deg is Right"), FCCB_HitDirectionSolver::ComputeHitDirection4Way(Facing, FVector(0.0f, 1.0f, 0.0f), Angle), ECCB_HitDirectionSector::Right);
	TestNearlyEqual(TEXT("Angle for 90 deg is 90"), Angle, 90.0f, 1e-3f);

	TestEqual(TEXT("-90 deg is Left"), FCCB_HitDirectionSolver::ComputeHitDirection4Way(Facing, FVector(0.0f, -1.0f, 0.0f), Angle), ECCB_HitDirectionSector::Left);
	TestNearlyEqual(TEXT("Angle for -90 deg is -90"), Angle, -90.0f, 1e-3f);

	TestEqual(TEXT("180 deg is Back"), FCCB_HitDirectionSolver::ComputeHitDirection4Way(Facing, FVector(-1.0f, 0.0f, 0.0f), Angle), ECCB_HitDirectionSector::Back);

	// 临界边界单侧闭区间测试 (避免浮点临界抖动)
	// Front: [-45, 45)
	FCCB_HitDirectionSolver::ComputeHitDirection4Way(Facing, FVector(FMath::Cos(FMath::DegreesToRadians(44.9f)), FMath::Sin(FMath::DegreesToRadians(44.9f)), 0.0f), Angle);
	TestEqual(TEXT("44.9 deg is Front"), FCCB_HitDirectionSolver::ComputeHitDirection4Way(Facing, FVector(FMath::Cos(FMath::DegreesToRadians(44.9f)), FMath::Sin(FMath::DegreesToRadians(44.9f)), 0.0f), Angle), ECCB_HitDirectionSector::Front);

	TestEqual(TEXT("45.0 deg is Right"), FCCB_HitDirectionSolver::ComputeHitDirection4Way(Facing, FVector(FMath::Cos(FMath::DegreesToRadians(45.0f)), FMath::Sin(FMath::DegreesToRadians(45.0f)), 0.0f), Angle), ECCB_HitDirectionSector::Right);

	TestEqual(TEXT("-45.0 deg is Front"), FCCB_HitDirectionSolver::ComputeHitDirection4Way(Facing, FVector(FMath::Cos(FMath::DegreesToRadians(-45.0f)), FMath::Sin(FMath::DegreesToRadians(-45.0f)), 0.0f), Angle), ECCB_HitDirectionSector::Front);

	TestEqual(TEXT("-45.1 deg is Left"), FCCB_HitDirectionSolver::ComputeHitDirection4Way(Facing, FVector(FMath::Cos(FMath::DegreesToRadians(-45.1f)), FMath::Sin(FMath::DegreesToRadians(-45.1f)), 0.0f), Angle), ECCB_HitDirectionSector::Left);

	return true;
}

/**
 * 2. 八向受击扇区划分测试
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_HitReactionEightWayBoundariesTest, "CoreCombat.HitReaction.EightWaySectorBoundaries",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_HitReactionEightWayBoundariesTest::RunTest(const FString& Parameters)
{
	const FVector Facing(1.0f, 0.0f, 0.0f);
	float Angle = 0.0f;

	TestEqual(TEXT("0 deg is Front"), FCCB_HitDirectionSolver::ComputeHitDirection8Way(Facing, FVector(1.0f, 0.0f, 0.0f), Angle), ECCB_HitDirectionSector::Front);
	TestEqual(TEXT("45 deg is FrontRight"), FCCB_HitDirectionSolver::ComputeHitDirection8Way(Facing, FVector(1.0f, 1.0f, 0.0f), Angle), ECCB_HitDirectionSector::FrontRight);
	TestEqual(TEXT("90 deg is Right"), FCCB_HitDirectionSolver::ComputeHitDirection8Way(Facing, FVector(0.0f, 1.0f, 0.0f), Angle), ECCB_HitDirectionSector::Right);
	TestEqual(TEXT("135 deg is BackRight"), FCCB_HitDirectionSolver::ComputeHitDirection8Way(Facing, FVector(-1.0f, 1.0f, 0.0f), Angle), ECCB_HitDirectionSector::BackRight);
	TestEqual(TEXT("180 deg is Back"), FCCB_HitDirectionSolver::ComputeHitDirection8Way(Facing, FVector(-1.0f, 0.0f, 0.0f), Angle), ECCB_HitDirectionSector::Back);
	TestEqual(TEXT("-135 deg is BackLeft"), FCCB_HitDirectionSolver::ComputeHitDirection8Way(Facing, FVector(-1.0f, -1.0f, 0.0f), Angle), ECCB_HitDirectionSector::BackLeft);
	TestEqual(TEXT("-90 deg is Left"), FCCB_HitDirectionSolver::ComputeHitDirection8Way(Facing, FVector(0.0f, -1.0f, 0.0f), Angle), ECCB_HitDirectionSector::Left);
	TestEqual(TEXT("-45 deg is FrontLeft"), FCCB_HitDirectionSolver::ComputeHitDirection8Way(Facing, FVector(1.0f, -1.0f, 0.0f), Angle), ECCB_HitDirectionSector::FrontLeft);

	return true;
}

/**
 * 3. 受击配置多级优雅查表与缺格回退测试
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_HitReactionFallbackLookupTest, "CoreCombat.HitReaction.HierarchicalTableFallback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_HitReactionFallbackLookupTest::RunTest(const FString& Parameters)
{
	UCCB_HitReactionProfile* Profile = NewObject<UCCB_HitReactionProfile>();

	// 配置一个默认 Flinch 条目 (Front, UpperBody)
	FCCB_DirectionalHitReactionEntry E1;
	E1.ReactionType = ECCB_HitReactionType::Flinch;
	E1.Sector = ECCB_HitDirectionSector::Front;
	E1.RegionGroup = ECCB_HitRegionGroup::UpperBody;
	E1.Priority = 1;
	Profile->DirectionalReactions.Add(E1);

	// 配置一个精确 Stagger 条目 (Back, Head)
	FCCB_DirectionalHitReactionEntry E2;
	E2.ReactionType = ECCB_HitReactionType::Stagger;
	E2.Sector = ECCB_HitDirectionSector::Back;
	E2.RegionGroup = ECCB_HitRegionGroup::Head;
	E2.Priority = 5;
	Profile->DirectionalReactions.Add(E2);

	// 1. 精确匹配查询
	const FCCB_DirectionalHitReactionEntry* FoundExact = Profile->FindReactionEntry(
		ECCB_HitReactionType::Stagger, ECCB_HitDirectionSector::Back, ECCB_HitRegionGroup::Head);
	TestNotNull(TEXT("Exact match found"), FoundExact);
	if (FoundExact) TestEqual(TEXT("Priority matches"), FoundExact->Priority, 5);

	// 2. 缺部位回退查询 (Stagger, Back, LowerBody -> 回退到同扇区同类型的 E2)
	const FCCB_DirectionalHitReactionEntry* FoundSectorFallback = Profile->FindReactionEntry(
		ECCB_HitReactionType::Stagger, ECCB_HitDirectionSector::Back, ECCB_HitRegionGroup::LowerBody);
	TestNotNull(TEXT("Sector fallback found"), FoundSectorFallback);
	if (FoundSectorFallback) TestEqual(TEXT("Fallback to sector entry"), FoundSectorFallback->Priority, 5);

	// 3. 缺扇区回退查询 (Flinch, Left, Head -> 回退到同类型默认 E1)
	const FCCB_DirectionalHitReactionEntry* FoundTypeFallback = Profile->FindReactionEntry(
		ECCB_HitReactionType::Flinch, ECCB_HitDirectionSector::Left, ECCB_HitRegionGroup::Head);
	TestNotNull(TEXT("Type fallback found"), FoundTypeFallback);
	if (FoundTypeFallback) TestEqual(TEXT("Fallback to type entry"), FoundTypeFallback->Priority, 1);

	// 4. 类型完全不存在 (Knockdown) -> 返回 nullptr
	const FCCB_DirectionalHitReactionEntry* NotFound = Profile->FindReactionEntry(
		ECCB_HitReactionType::Knockdown, ECCB_HitDirectionSector::Front, ECCB_HitRegionGroup::UpperBody);
	TestNull(TEXT("Non-existent type returns null"), NotFound);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
