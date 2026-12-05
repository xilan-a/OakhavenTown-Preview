// Copyright Cooker Project. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AssetCategoryPath.h"
#include "AssetDefinitionRegistry.h"
#include "Data/OC_CodexEntryData.h"
#include "Engine/DataTable.h"
#include "Internationalization/TextLocalizationManager.h"
#include "Localization/OC_EditorLoc.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/ScopeExit.h"
#include "Settings/OC_ConfigDataAsset.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"
#include "Workbench/AssetDefinition_OC_CodexEntryData.h"

namespace OC_EditorTestInternal
{
	struct FScopedEditorLocState
	{
		FString SavedGlobalLang;
		FString SavedPluginLang;
		bool bHadGlobalLang = false;
		bool bHadPluginLang = false;

		FScopedEditorLocState()
		{
			if (GConfig)
			{
				bHadGlobalLang = GConfig->GetString(TEXT("Editor.Localization"), TEXT("Language"), SavedGlobalLang, GEditorPerProjectIni);
				bHadPluginLang = GConfig->GetString(TEXT("OmniCodex.Localization"), TEXT("EditorLanguage"), SavedPluginLang, GEditorPerProjectIni);
			}
		}

		~FScopedEditorLocState()
		{
			FOC_EditorLoc::SetDataTableOverrideForTest(nullptr);
			FOC_EditorLoc::Shutdown();

			if (GConfig)
			{
				if (bHadGlobalLang) GConfig->SetString(TEXT("Editor.Localization"), TEXT("Language"), *SavedGlobalLang, GEditorPerProjectIni);
				else GConfig->RemoveKey(TEXT("Editor.Localization"), TEXT("Language"), GEditorPerProjectIni);

				if (bHadPluginLang) GConfig->SetString(TEXT("OmniCodex.Localization"), TEXT("EditorLanguage"), *SavedPluginLang, GEditorPerProjectIni);
				else GConfig->RemoveKey(TEXT("OmniCodex.Localization"), TEXT("EditorLanguage"), GEditorPerProjectIni);

				GConfig->Flush(false, GEditorPerProjectIni);
			}

			FOC_EditorLoc::InitializeIfNeeded();
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOC_AssetDefinitionsSelfContainedTest,
	"OmniCodex.Editor.AssetDefinitions.SelfContained",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FOC_AssetDefinitionsSelfContainedTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	OC_EditorTestInternal::FScopedEditorLocState ScopedLocState;

	const UAssetDefinition_OC_CodexEntryData* EntryDef = GetDefault<UAssetDefinition_OC_CodexEntryData>();
	const UAssetDefinition_OC_ConfigDataAsset* ConfigDef = GetDefault<UAssetDefinition_OC_ConfigDataAsset>();
	if (!TestNotNull(TEXT("CodexEntry AssetDefinition CDO"), EntryDef)) return false;
	if (!TestNotNull(TEXT("CodexConfig AssetDefinition CDO"), ConfigDef)) return false;

	// Verify public virtual overrides return exact asset classes, colors, and categories
	TestEqual(TEXT("EntryDef targets UOC_CodexEntryData"), EntryDef->GetAssetClass().Get(), static_cast<UClass*>(UOC_CodexEntryData::StaticClass()));
	TestEqual(TEXT("ConfigDef targets UOC_ConfigDataAsset"), ConfigDef->GetAssetClass().Get(), static_cast<UClass*>(UOC_ConfigDataAsset::StaticClass()));

	TestEqual(TEXT("EntryDef asset color matches expected palette"), EntryDef->GetAssetColor(), FLinearColor(FColor(92, 168, 214)));
	TestEqual(TEXT("ConfigDef asset color matches expected palette"), ConfigDef->GetAssetColor(), FLinearColor(FColor(74, 152, 168)));

	auto VerifyCategories = [this](const TCHAR* Label, const TConstArrayView<FAssetCategoryPath> Categories)
	{
		TestTrue(*FString::Printf(TEXT("%s has at least 2 categories"), Label), Categories.Num() >= 2);
		bool bHasMisc = false;
		bool bHasOmniCodex = false;
		for (const FAssetCategoryPath& Cat : Categories)
		{
			if (Cat.GetCategory() == EAssetCategoryPaths::Misc.GetCategory() && !Cat.HasSubCategory()) bHasMisc = true;
			if (Cat.GetCategory().ToString().Equals(TEXT("OmniCodex"))) bHasOmniCodex = true;
		}
		TestTrue(*FString::Printf(TEXT("%s includes EAssetCategoryPaths::Misc"), Label), bHasMisc);
		TestTrue(*FString::Printf(TEXT("%s includes OmniCodex category"), Label), bHasOmniCodex);
	};

	VerifyCategories(TEXT("EntryDef"), EntryDef->GetAssetCategories());
	VerifyCategories(TEXT("ConfigDef"), ConfigDef->GetAssetCategories());

	// Verify UAssetDefinitionRegistry resolves both classes to the exact AssetDefinition types
	UAssetDefinitionRegistry* Registry = UAssetDefinitionRegistry::Get();
	if (TestNotNull(TEXT("UAssetDefinitionRegistry singleton is available"), Registry))
	{
		const UAssetDefinition* ResolvedEntryDef = Registry->GetAssetDefinitionForClass(UOC_CodexEntryData::StaticClass());
		const UAssetDefinition* ResolvedConfigDef = Registry->GetAssetDefinitionForClass(UOC_ConfigDataAsset::StaticClass());
		TestNotNull(TEXT("Registry resolves UOC_CodexEntryData AssetDefinition"), ResolvedEntryDef);
		TestNotNull(TEXT("Registry resolves UOC_ConfigDataAsset AssetDefinition"), ResolvedConfigDef);
		if (ResolvedEntryDef) TestTrue(TEXT("Resolved EntryDef is UAssetDefinition_OC_CodexEntryData"), ResolvedEntryDef->IsA<UAssetDefinition_OC_CodexEntryData>());
		if (ResolvedConfigDef) TestTrue(TEXT("Resolved ConfigDef is UAssetDefinition_OC_ConfigDataAsset"), ResolvedConfigDef->IsA<UAssetDefinition_OC_ConfigDataAsset>());
	}

	// Verify AssetDefinition display names follow FOC_EditorLoc EN/ZH bilingual switching
	FOC_EditorLoc::SetLanguage(EOC_EditorLanguage::English);
	TestFalse(TEXT("EntryDef English display name is non-empty"), EntryDef->GetAssetDisplayName().IsEmpty());
	TestFalse(TEXT("ConfigDef English display name is non-empty"), ConfigDef->GetAssetDisplayName().IsEmpty());
	const FString EntryEnName = EntryDef->GetAssetDisplayName().ToString();
	const FString ConfigEnName = ConfigDef->GetAssetDisplayName().ToString();

	FOC_EditorLoc::SetLanguage(EOC_EditorLanguage::SimplifiedChinese);
	const FString EntryZhName = EntryDef->GetAssetDisplayName().ToString();
	const FString ConfigZhName = ConfigDef->GetAssetDisplayName().ToString();
	TestFalse(TEXT("EntryDef Chinese display name is non-empty"), EntryZhName.IsEmpty());
	TestFalse(TEXT("ConfigDef Chinese display name is non-empty"), ConfigZhName.IsEmpty());
	TestNotEqual(TEXT("EntryDef display name updates when switching EN -> ZH"), EntryZhName, EntryEnName);
	TestNotEqual(TEXT("ConfigDef display name updates when switching EN -> ZH"), ConfigZhName, ConfigEnName);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOC_EditorLocFallbackAndBilingualTest,
	"OmniCodex.Editor.Localization.BilingualAndFallbackChain",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FOC_EditorLocFallbackAndBilingualTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	OC_EditorTestInternal::FScopedEditorLocState ScopedLocState;

	// 1. Environment guard checks
	TestTrue(TEXT("Allowed in interactive Editor (not commandlet)"), FOC_EditorLoc::IsLocalizationAllowedForEnvironment(false, true));
	TestFalse(TEXT("Blocked in Commandlet"), FOC_EditorLoc::IsLocalizationAllowedForEnvironment(true, true));
	TestFalse(TEXT("Blocked when GIsEditor is false"), FOC_EditorLoc::IsLocalizationAllowedForEnvironment(false, false));

	// 2. RowStruct validation guard (H-15)
	TestFalse(TEXT("Null DataTable is invalid"), FOC_EditorLoc::IsValidLocalizationDataTable(nullptr));

	UDataTable* WrongStructTable = NewObject<UDataTable>(GetTransientPackage(), NAME_None, RF_Transient);
	WrongStructTable->RowStruct = FTableRowBase::StaticStruct();
	TestFalse(TEXT("DataTable with mismatched RowStruct is rejected"), FOC_EditorLoc::IsValidLocalizationDataTable(WrongStructTable));
	TestFalse(TEXT("SetDataTableOverrideForTest rejects mismatched RowStruct"), FOC_EditorLoc::SetDataTableOverrideForTest(WrongStructTable));

	UDataTable* ValidTestTable = NewObject<UDataTable>(GetTransientPackage(), NAME_None, RF_Transient);
	ValidTestTable->RowStruct = FOC_EditorLocRow::StaticStruct();

	FOC_EditorLocRow OverrideRow;
	OverrideRow.Text_En = INVTEXT("DT Override Entry Tag");
	OverrideRow.Tooltip_En = INVTEXT("DT Override Entry Tip");
	OverrideRow.Text_Zh = INVTEXT("数据表覆写条目标签");
	OverrideRow.Tooltip_Zh = INVTEXT("数据表覆写条目提示");
	ValidTestTable->AddRow(TEXT("Prop_EntryTag"), OverrideRow);

	FOC_EditorLocRow ZhEmptyRow;
	ZhEmptyRow.Text_En = INVTEXT("English Fallback Only");
	ZhEmptyRow.Tooltip_En = INVTEXT("English Tip Fallback Only");
	ZhEmptyRow.Text_Zh = FText::GetEmpty();
	ZhEmptyRow.Tooltip_Zh = FText::GetEmpty();
	ValidTestTable->AddRow(TEXT("Test_ZhEmptyKey"), ZhEmptyRow);

	TestTrue(TEXT("Valid FOC_EditorLocRow DataTable passes validation"), FOC_EditorLoc::IsValidLocalizationDataTable(ValidTestTable));
	TestTrue(TEXT("SetDataTableOverrideForTest accepts valid DataTable"), FOC_EditorLoc::SetDataTableOverrideForTest(ValidTestTable));

	// Verify FindRow prioritizes DataTable over Builtin entries
	const FOC_EditorLocRow* FoundOverrideRow = FOC_EditorLoc::FindRow(TEXT("Prop_EntryTag"));
	TestNotNull(TEXT("FindRow resolves overridden DataTable row"), FoundOverrideRow);
	if (FoundOverrideRow) TestEqual(TEXT("FindRow returns DataTable override row content"), FoundOverrideRow->Text_En.ToString(), FString(TEXT("DT Override Entry Tag")));

	// 3. Language switching + delegate notification
	int32 LanguageChangeCount = 0;
	const FDelegateHandle Handle = FOC_EditorLoc::OnLanguageChanged.AddLambda([&LanguageChangeCount]()
	{
		++LanguageChangeCount;
	});
	ON_SCOPE_EXIT
	{
		FOC_EditorLoc::OnLanguageChanged.Remove(Handle);
	};

	FOC_EditorLoc::SetLanguage(EOC_EditorLanguage::English);
	TestEqual(TEXT("Language set to English"), FOC_EditorLoc::GetCurrentLanguage(), EOC_EditorLanguage::English);
	TestFalse(TEXT("ShouldUseChinese is false in English"), FOC_EditorLoc::ShouldUseChinese());
	TestEqual(TEXT("Priority 1 (DataTable) resolves English text"),
		FOC_EditorLoc::GetText(TEXT("Prop_EntryTag"), INVTEXT("Fallback")).ToString(),
		FString(TEXT("DT Override Entry Tag")));
	TestEqual(TEXT("Priority 1 (DataTable) resolves English tooltip"),
		FOC_EditorLoc::GetTooltip(TEXT("Prop_EntryTag"), INVTEXT("FallbackTip")).ToString(),
		FString(TEXT("DT Override Entry Tip")));
	TestEqual(TEXT("Priority 2 (Builtin) resolves English when absent from test DataTable"),
		FOC_EditorLoc::GetText(TEXT("Prop_DisplayName"), INVTEXT("Fallback")).ToString(),
		FString(TEXT("Display Name")));
	TestEqual(TEXT("Priority 3 (FallbackEn) resolves when absent from both DataTable and Builtin"),
		FOC_EditorLoc::GetText(TEXT("Test_NonExistentKey_999"), INVTEXT("Explicit Fallback")).ToString(),
		FString(TEXT("Explicit Fallback")));

	FOC_EditorLoc::SetLanguage(EOC_EditorLanguage::SimplifiedChinese);
	TestEqual(TEXT("Language set to SimplifiedChinese"), FOC_EditorLoc::GetCurrentLanguage(), EOC_EditorLanguage::SimplifiedChinese);
	TestTrue(TEXT("ShouldUseChinese is true in SimplifiedChinese"), FOC_EditorLoc::ShouldUseChinese());
	TestEqual(TEXT("Priority 1 (DataTable) resolves Chinese text"),
		FOC_EditorLoc::GetText(TEXT("Prop_EntryTag"), INVTEXT("Fallback")).ToString(),
		FString(TEXT("数据表覆写条目标签")));
	TestEqual(TEXT("Priority 1 (DataTable) resolves Chinese tooltip"),
		FOC_EditorLoc::GetTooltip(TEXT("Prop_EntryTag"), INVTEXT("FallbackTip")).ToString(),
		FString(TEXT("数据表覆写条目提示")));
	TestEqual(TEXT("Empty Chinese text falls back to English text (L-08)"),
		FOC_EditorLoc::GetText(TEXT("Test_ZhEmptyKey"), INVTEXT("OuterFallback")).ToString(),
		FString(TEXT("English Fallback Only")));
	TestEqual(TEXT("Empty Chinese tooltip falls back to English tooltip (L-08)"),
		FOC_EditorLoc::GetTooltip(TEXT("Test_ZhEmptyKey"), INVTEXT("OuterTipFallback")).ToString(),
		FString(TEXT("English Tip Fallback Only")));
	TestEqual(TEXT("Priority 2 (Builtin) resolves Chinese"),
		FOC_EditorLoc::GetText(TEXT("Prop_DisplayName"), INVTEXT("Fallback")).ToString(),
		FString(TEXT("显示名称")));
	TestEqual(TEXT("OnLanguageChanged fired twice across EN and ZH switches"), LanguageChangeCount, 2);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOC_EditorLocDetailsAndShutdownTest,
	"OmniCodex.Editor.Localization.DetailsLiveTableAndShutdown",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FOC_EditorLocDetailsAndShutdownTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	OC_EditorTestInternal::FScopedEditorLocState ScopedLocState;

	// Prepare transient DataTable to prove ApplyDetailsLocalization consumes DataTable and falls back to EN when ZH is empty
	UDataTable* DetailsTestTable = NewObject<UDataTable>(GetTransientPackage(), NAME_None, RF_Transient);
	DetailsTestTable->RowStruct = FOC_EditorLocRow::StaticStruct();

	FOC_EditorLocRow EntryTagRow;
	EntryTagRow.Text_En = INVTEXT("Details Test Entry Tag");
	EntryTagRow.Text_Zh = INVTEXT("详情测试条目标签");
	DetailsTestTable->AddRow(TEXT("Prop_EntryTag"), EntryTagRow);

	FOC_EditorLocRow DisplayNameZhEmptyRow;
	DisplayNameZhEmptyRow.Text_En = INVTEXT("Details EN Fallback Name");
	DisplayNameZhEmptyRow.Text_Zh = FText::GetEmpty();
	DetailsTestTable->AddRow(TEXT("Prop_DisplayName"), DisplayNameZhEmptyRow);

	TestTrue(TEXT("Injected transient DataTable for Details LiveTable verification"), FOC_EditorLoc::SetDataTableOverrideForTest(DetailsTestTable));

	// Snapshot global "Codex" root category before applying Details localization (must never be polluted by OmniCodexEditor)
	const FString GlobalCodexRootKey(TEXT("Codex"));
	const FTextConstDisplayStringPtr BeforeGlobalCodex = FTextLocalizationManager::Get().FindDisplayString(TEXT("UObjectCategory"), GlobalCodexRootKey, &GlobalCodexRootKey);
	const FString BeforeGlobalCodexStr = BeforeGlobalCodex.IsValid() ? *BeforeGlobalCodex : FString();

	FOC_EditorLoc::SetLanguage(EOC_EditorLanguage::SimplifiedChinese);

	const FProperty* EntryTagProp = UOC_CodexEntryData::StaticClass()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(UOC_CodexEntryData, EntryTag));
	const FProperty* DisplayNameProp = UOC_CodexEntryData::StaticClass()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(UOC_CodexEntryData, DisplayName));
	if (!TestNotNull(TEXT("Found UOC_CodexEntryData::EntryTag property"), EntryTagProp)) return false;
	if (!TestNotNull(TEXT("Found UOC_CodexEntryData::DisplayName property"), DisplayNameProp)) return false;

	if (FTextLocalizationManager::IsDisplayStringSupportEnabled())
	{
		TestEqual(TEXT("ApplyDetailsLocalization uses DataTable ZH override for EntryTag"),
			EntryTagProp->GetDisplayNameText().ToString(),
			FString(TEXT("详情测试条目标签")));
		TestEqual(TEXT("ApplyDetailsLocalization falls back to EN when ZH is empty for DisplayName"),
			DisplayNameProp->GetDisplayNameText().ToString(),
			FString(TEXT("Details EN Fallback Name")));
		TestEqual(TEXT("ApplyDetailsLocalization localizes UOC_CodexEntryData class display name"),
			UOC_CodexEntryData::StaticClass()->GetDisplayNameText().ToString(),
			FString(TEXT("图鉴条目数据")));

		// Plugin-scoped category "Codex|Item" is localized
		const FString ScopedCategoryKey(TEXT("Codex|Item"));
		const FTextConstDisplayStringPtr ScopedCategoryDisp = FTextLocalizationManager::Get().FindDisplayString(TEXT("UObjectCategory"), ScopedCategoryKey, &ScopedCategoryKey);
		TestTrue(TEXT("Plugin-scoped category 'Codex|Item' is registered in LiveTable"), ScopedCategoryDisp.IsValid());
		if (ScopedCategoryDisp.IsValid())
		{
			TestEqual(TEXT("Plugin-scoped category 'Codex|Item' localized to Chinese"), *ScopedCategoryDisp, FString(TEXT("图鉴与物品")));
		}

		// Global root category "Codex" must NOT be mutated/polluted
		const FTextConstDisplayStringPtr AfterGlobalCodex = FTextLocalizationManager::Get().FindDisplayString(TEXT("UObjectCategory"), GlobalCodexRootKey, &GlobalCodexRootKey);
		const FString AfterGlobalCodexStr = AfterGlobalCodex.IsValid() ? *AfterGlobalCodex : FString();
		TestEqual(TEXT("Global root category 'Codex' is untouched by ApplyDetailsLocalization"), AfterGlobalCodexStr, BeforeGlobalCodexStr);

		// Switching back to English must cleanly replace LiveTable display strings without source hash mismatch
		FOC_EditorLoc::SetLanguage(EOC_EditorLanguage::English);
		TestEqual(TEXT("Switching ZH -> EN updates EntryTag display name cleanly"),
			EntryTagProp->GetDisplayNameText().ToString(),
			FString(TEXT("Details Test Entry Tag")));
		TestEqual(TEXT("Switching ZH -> EN updates UOC_CodexEntryData class display name cleanly"),
			UOC_CodexEntryData::StaticClass()->GetDisplayNameText().ToString(),
			FString(TEXT("Codex Entry Data")));
	}

	// Verify Shutdown() clears delegates & initialized flag cleanly and supports clean re-initialization
	FOC_EditorLoc::OnLanguageChanged.AddLambda([]() {});
	TestTrue(TEXT("OnLanguageChanged is bound before Shutdown"), FOC_EditorLoc::OnLanguageChanged.IsBound());

	FOC_EditorLoc::Shutdown();
	TestFalse(TEXT("IsInitialized is false after Shutdown"), FOC_EditorLoc::IsInitialized());
	TestFalse(TEXT("OnLanguageChanged is cleared after Shutdown"), FOC_EditorLoc::OnLanguageChanged.IsBound());

	// Double shutdown must be idempotent and safe
	FOC_EditorLoc::Shutdown();
	TestFalse(TEXT("Double Shutdown remains uninitialized safely"), FOC_EditorLoc::IsInitialized());

	FOC_EditorLoc::InitializeIfNeeded();
	TestTrue(TEXT("InitializeIfNeeded cleanly re-initializes after Shutdown"), FOC_EditorLoc::IsInitialized());

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
