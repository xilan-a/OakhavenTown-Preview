// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/Engine.h"
#include "UI/HB_AssetCatalogEntryViewModel.h"
#include "UI/HBT_TemplateCatalogViewModel.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_AssetCatalogEntryViewModelQuantityTest,
	"HomelandBuilder.UI.AssetCatalogEntryViewModelQuantityClampsAndAvailability",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_AssetCatalogEntryViewModelQuantityTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UHB_AssetCatalogEntryViewModel* Entry = NewObject<UHB_AssetCatalogEntryViewModel>(GEngine);
	if (!TestNotNull(TEXT("Entry allocation"), Entry))
	{
		return false;
	}

	// 默认状态
	TestEqual(TEXT("Default Quantity"), Entry->GetQuantity(), 0);
	TestFalse(TEXT("Default not available (Quantity=0)"), Entry->IsAvailable());

	// 正常设值
	Entry->SetQuantity(5);
	TestEqual(TEXT("After Set 5: Quantity"), Entry->GetQuantity(), 5);
	TestTrue(TEXT("After Set 5: available"), Entry->IsAvailable());

	// 重复设同值（幂等，不应改变状态；这里用值检查替代 broadcast 计数）
	Entry->SetQuantity(5);
	TestEqual(TEXT("After Set 5 again: Quantity unchanged"), Entry->GetQuantity(), 5);

	// 负值应被 Clamp 到 0
	Entry->SetQuantity(-3);
	TestEqual(TEXT("Negative input clamped to 0"), Entry->GetQuantity(), 0);
	TestFalse(TEXT("After clamp: not available"), Entry->IsAvailable());

	// 0 → 1 边界
	Entry->SetQuantity(1);
	TestEqual(TEXT("Set to 1"), Entry->GetQuantity(), 1);
	TestTrue(TEXT("Set to 1: available"), Entry->IsAvailable());

	// 1 → 0 边界
	Entry->SetQuantity(0);
	TestEqual(TEXT("Set back to 0"), Entry->GetQuantity(), 0);
	TestFalse(TEXT("Set to 0: not available"), Entry->IsAvailable());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHBT_TemplateCatalogViewModelRepairStateTest,
	"HomelandBuilder.UI.TemplateCatalogViewModelRepairState",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHBT_TemplateCatalogViewModelRepairStateTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UHBT_TemplateCatalogViewModel* VM = NewObject<UHBT_TemplateCatalogViewModel>(GEngine);
	if (!TestNotNull(TEXT("VM allocation"), VM)) return false;

	// Initial None state
	TestEqual(TEXT("Default None state text"), VM->GetOrderStateDisplayName().ToString(), FString(TEXT("未开工")));
	TestEqual(TEXT("Catalog visible when None"), VM->GetCatalogVisibility(), ESlateVisibility::Visible);
	TestEqual(TEXT("Active order collapsed when None"), VM->GetActiveOrderVisibility(), ESlateVisibility::Collapsed);
	TestEqual(TEXT("Cancel collapsed when None"), VM->GetCancelButtonVisibility(), ESlateVisibility::Collapsed);
	TestEqual(TEXT("Repair collapsed when None"), VM->GetRepairButtonVisibility(), ESlateVisibility::Collapsed);

	// Building state
	VM->CurrentOrderState = EHBT_OrderState::Building;
	TestEqual(TEXT("Building state text"), VM->GetOrderStateDisplayName().ToString(), FString(TEXT("施工中")));
	TestEqual(TEXT("Catalog collapsed when Building"), VM->GetCatalogVisibility(), ESlateVisibility::Collapsed);
	TestEqual(TEXT("Active order visible when Building"), VM->GetActiveOrderVisibility(), ESlateVisibility::Visible);
	TestEqual(TEXT("Cancel visible when Building"), VM->GetCancelButtonVisibility(), ESlateVisibility::Visible);
	TestEqual(TEXT("Repair collapsed when Building"), VM->GetRepairButtonVisibility(), ESlateVisibility::Collapsed);

	// Completed state
	VM->CurrentOrderState = EHBT_OrderState::Completed;
	TestEqual(TEXT("Completed state text"), VM->GetOrderStateDisplayName().ToString(), FString(TEXT("已完工")));
	TestEqual(TEXT("Cancel visible when Completed"), VM->GetCancelButtonVisibility(), ESlateVisibility::Visible);
	TestEqual(TEXT("Repair collapsed when Completed"), VM->GetRepairButtonVisibility(), ESlateVisibility::Collapsed);

	// RepairNeeded state
	VM->CurrentOrderState = EHBT_OrderState::RepairNeeded;
	TestEqual(TEXT("RepairNeeded state text"), VM->GetOrderStateDisplayName().ToString(), FString(TEXT("需修复")));
	TestEqual(TEXT("Catalog collapsed when RepairNeeded"), VM->GetCatalogVisibility(), ESlateVisibility::Collapsed);
	TestEqual(TEXT("Active order visible when RepairNeeded"), VM->GetActiveOrderVisibility(), ESlateVisibility::Visible);
	TestEqual(TEXT("Cancel visible when RepairNeeded"), VM->GetCancelButtonVisibility(), ESlateVisibility::Visible);
	TestEqual(TEXT("Repair visible when RepairNeeded"), VM->GetRepairButtonVisibility(), ESlateVisibility::Visible);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
