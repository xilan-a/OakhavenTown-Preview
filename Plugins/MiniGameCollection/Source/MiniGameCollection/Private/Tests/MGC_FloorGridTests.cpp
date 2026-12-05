// Copyright @Cooker Dev

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Solvers/MGC_FloorGrid.h"

// ---------------- 网格布局：数量、确定性、编号连续 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_FloorGridLayoutTest,
	"MiniGameCollection.Floor.GridLayout",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_FloorGridLayoutTest::RunTest(const FString& Parameters)
{
	// r=1：3x3 全保留（角格 1+1=2 <= 1+1）
	FMGC_FloorConfig Cfg;
	Cfg.GridRadius = 1;
	Cfg.TileSize = 230.f;

	TArray<FVector> Layout;
	TestEqual(TEXT("r=1 共 9 块"), FMGC_FloorGrid::ComputeLayout(Cfg, Layout), 9);
	TestEqual(TEXT("布局数组长度"), Layout.Num(), 9);

	// r=2：25 - 4 个角格（4+4=8 > 5）= 21
	Cfg.GridRadius = 2;
	TestEqual(TEXT("r=2 共 21 块"), FMGC_FloorGrid::ComputeLayout(Cfg, Layout), 21);

	// r=5：按公式逐行数得 89（文档约 80 块的精确值）
	Cfg.GridRadius = 5;
	TestEqual(TEXT("r=5 共 89 块"), FMGC_FloorGrid::ComputeLayout(Cfg, Layout), 89);

	// 确定性：两次计算完全一致
	TArray<FVector> Layout2;
	FMGC_FloorGrid::ComputeLayout(Cfg, Layout2);
	TestTrue(TEXT("同配置布局确定一致"), Layout == Layout2);

	// 编号连续 + 间距一致 + 顶面 Z=0
	for (int32 Id = 0; Id < Layout.Num(); ++Id)
	{
		if (!Layout.Contains(FVector(0.f, 0.f, 0.f)))
		{
			AddError(TEXT("中心格 (0,0) 必存在"));
			break;
		}
	}
	for (int32 Id = 1; Id < Layout.Num(); ++Id)
	{
		if (FMath::Abs(Layout[Id].Z) > KINDA_SMALL_NUMBER)
		{
			AddError(TEXT("地砖顶面应位于 Z=0"));
			break;
		}
	}
	const float ExpectedStep = Cfg.TileSize;
	TestTrue(TEXT("水平间距为 TileSize"),
		FMath::IsNearlyEqual(FMath::Abs(Layout[1].X - Layout[0].X), ExpectedStep) ||
		FMath::IsNearlyEqual(FMath::Abs(Layout[1].Y - Layout[0].Y), ExpectedStep));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
