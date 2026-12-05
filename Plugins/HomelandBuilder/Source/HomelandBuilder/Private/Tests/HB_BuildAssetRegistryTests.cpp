// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "GameplayTagContainer.h"
#include "Subsystems/HB_BuildAssetRegistry.h"
#include "Types/HB_Tags.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_BuildAssetRegistryRoundTripTest,
	"HomelandBuilder.Backpack.AssetRegistryRoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_BuildAssetRegistryRoundTripTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// UHB_BuildAssetRegistry 是 UGameInstanceSubsystem，ClassWithin = UGameInstance，
	// 必须以 GameInstance 作 Outer（用 GEngine 会触发 LogUObjectGlobals Error）。
	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	if (!TestNotNull(TEXT("GameInstance allocation"), GameInstance)) return false;

	UHB_BuildAssetRegistry* Registry = NewObject<UHB_BuildAssetRegistry>(GameInstance);
	if (!TestNotNull(TEXT("Registry allocation"), Registry)) return false;

	// 1) 初始状态：未填充时所有查询返回 invalid。
	TestEqual(TEXT("Initial entry count"), Registry->GetIndexedEntryCount(), 0);

	// 使用 HB 原生注册的 HB_Tags::Asset::* 标签作为测试键（禁止硬编码 RequestGameplayTag）
	const FGameplayTag UnknownTag = HB_Tags::Asset::Decoration;
	const FPrimaryAssetId UnknownId(FName(TEXT("BuildingAssetDefinition")), FName(TEXT("DA_Unknown")));
	TestFalse(TEXT("Unknown tag yields invalid AssetId"), Registry->FindAssetIdByItemTag(UnknownTag).IsValid());
	TestFalse(TEXT("Unknown AssetId yields invalid tag"), Registry->FindItemTagByAssetId(UnknownId).IsValid());
	TestNull(TEXT("Unknown tag yields null definition"), Registry->FindDefinitionByItemTag(UnknownTag));

	// 2) 测试期手工注入两条映射（绕过 AssetManager 扫描），验证两个方向的查询都能命中。
	const FGameplayTag ChairTag = HB_Tags::Asset::Furniture;
	const FPrimaryAssetId ChairId(FName(TEXT("BuildingAssetDefinition")), FName(TEXT("DA_WoodChair")));
	const FGameplayTag LampTag = HB_Tags::Asset::Building;
	const FPrimaryAssetId LampId(FName(TEXT("BuildingAssetDefinition")), FName(TEXT("DA_Lamp")));

	// 守卫：所有测试 Tag 必须互不相同且都有效，否则 TMap 会合并键
	if (!TestTrue(TEXT("Test tags are valid"), ChairTag.IsValid() && LampTag.IsValid() && UnknownTag.IsValid())) return false;
	if (!TestTrue(TEXT("Test tags are unique"), ChairTag != LampTag && ChairTag != UnknownTag && LampTag != UnknownTag)) return false;

	Registry->ItemTagToAssetId.Add(ChairTag, ChairId);
	Registry->AssetIdToItemTag.Add(ChairId, ChairTag);
	Registry->ItemTagToAssetId.Add(LampTag, LampId);
	Registry->AssetIdToItemTag.Add(LampId, LampTag);

	TestEqual(TEXT("Entry count after injection"), Registry->GetIndexedEntryCount(), 2);

	// Tag -> Id
	const FPrimaryAssetId ChairLookup = Registry->FindAssetIdByItemTag(ChairTag);
	TestTrue(TEXT("Chair lookup matches"), ChairLookup == ChairId);

	const FPrimaryAssetId LampLookup = Registry->FindAssetIdByItemTag(LampTag);
	TestTrue(TEXT("Lamp lookup matches"), LampLookup == LampId);

	// Id -> Tag
	const FGameplayTag ChairTagLookup = Registry->FindItemTagByAssetId(ChairId);
	TestTrue(TEXT("Chair reverse lookup matches"), ChairTagLookup == ChairTag);

	// 3) 未注入的 Tag/Id 仍然返回 invalid（不应误命中）。
	TestFalse(TEXT("Unrelated tag still invalid"), Registry->FindAssetIdByItemTag(UnknownTag).IsValid());

	// 4) 空 Tag 守卫
	TestFalse(TEXT("Empty tag returns invalid AssetId"),
		Registry->FindAssetIdByItemTag(FGameplayTag::EmptyTag).IsValid());

	// 5) RebuildIndex 不崩溃（测试环境 AssetManager 重新加载后，之前手工注入的 ChairTag 和 LampTag 被清除）。
	Registry->RebuildIndex();
	TestFalse(TEXT("Chair tag is no longer valid after rebuild"), Registry->FindAssetIdByItemTag(ChairTag).IsValid());
	TestFalse(TEXT("Lamp tag is no longer valid after rebuild"), Registry->FindAssetIdByItemTag(LampTag).IsValid());

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
