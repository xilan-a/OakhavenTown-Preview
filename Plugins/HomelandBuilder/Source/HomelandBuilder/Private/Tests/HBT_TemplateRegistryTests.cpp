// Copyright @Xilan

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Types/HB_ParcelTypes.h"
#include "Data/HBT_TemplateAssetDefinition.h"
#include "Subsystems/HBT_TemplateRegistry.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"

namespace HBT_TestUtils
{
	UHBT_TemplateAssetDefinition* MakeTemplateDef(UObject* Outer, FName Name, int32 PriceMoney, int32 DaysToBuild,
		const FGameplayTagContainer& TemplateTags = FGameplayTagContainer())
	{
		UHBT_TemplateAssetDefinition* Def = NewObject<UHBT_TemplateAssetDefinition>(Outer, Name);
		Def->PriceMoney = PriceMoney;
		Def->DaysToBuild = DaysToBuild;
		Def->TemplateTags = TemplateTags;
		return Def;
	}
}

/**
 * 直接灌字典验证 GetCandidatesForParcel 的过滤语义（不依赖 AssetManager 扫描，
 * 把已构造好的 Definition 通过 friend 写进 AssetIdToDefinition 即可）。
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHBT_TemplateRegistryParcelFilterTest,
	"HomelandBuilder.Template.Registry.ParcelFilter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHBT_TemplateRegistryParcelFilterTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// UGameInstanceSubsystem 需要 UGameInstance 作 outer。
	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	if (!TestNotNull(TEXT("GameInstance"), GameInstance))
	{
		return false;
	}

	UHBT_TemplateRegistry* Registry = NewObject<UHBT_TemplateRegistry>(GameInstance);
	TestNotNull(TEXT("Registry"), Registry);

	UHBT_TemplateAssetDefinition* DefA = HBT_TestUtils::MakeTemplateDef(Registry, TEXT("DA_TemplateA"), 100, 2);
	UHBT_TemplateAssetDefinition* DefB = HBT_TestUtils::MakeTemplateDef(Registry, TEXT("DA_TemplateB"), 200, 3);

	const FPrimaryAssetId AId(FName(TEXT("HBT_TemplateAssetDefinition")), FName(TEXT("DA_TemplateA")));
	const FPrimaryAssetId BId(FName(TEXT("HBT_TemplateAssetDefinition")), FName(TEXT("DA_TemplateB")));

	Registry->AssetIdToDefinition.Add(AId, DefA);
	Registry->AssetIdToDefinition.Add(BId, DefB);

	// 无过滤 -> 两条全返回
	{
		FParcelDefinition ParcelDef;
		const TArray<UHBT_TemplateAssetDefinition*> Cands = Registry->GetCandidatesForParcel(ParcelDef);
		TestEqual(TEXT("Unfiltered count"), Cands.Num(), 2);
	}

	// FindByAssetId
	{
		TestEqual(TEXT("FindByAssetId A"), Registry->FindByAssetId(AId), DefA);
		TestEqual(TEXT("FindByAssetId B"), Registry->FindByAssetId(BId), DefB);
	}

	TestEqual(TEXT("Indexed count"), Registry->GetIndexedEntryCount(), 2);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
