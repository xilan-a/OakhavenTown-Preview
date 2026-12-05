// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Localization/OC_EditorLocTypes.h"
#include "UObject/StrongObjectPtr.h"

class FProperty;
class UDataTable;
class UStruct;
enum class EReloadCompleteReason;

/**
 * Bilingual EN/ZH localization manager for OmniCodexEditor.
 * Performs strictly read-only optional loading of DT_OC_EditorLoc at startup,
 * falling back to built-in C++ entries and English text when Chinese is empty.
 */
class OMNICODEXEDITOR_API FOC_EditorLoc
{
public:
	DECLARE_MULTICAST_DELEGATE(FOnLanguageChanged);
	static FOnLanguageChanged OnLanguageChanged;

	static EOC_EditorLanguage GetCurrentLanguage();
	static void SetLanguage(EOC_EditorLanguage NewLanguage);

	/** Looks up the active localization row (DataTable first, falling back to BuiltinLocEntries). */
	static const FOC_EditorLocRow* FindRow(const FName& Key);

	static FText GetText(const FName& Key, const FText& FallbackEn = FText::GetEmpty());
	static FText GetTooltip(const FName& Key, const FText& FallbackEn = FText::GetEmpty());

	template <typename... ArgsType>
	static FText Format(const FName& Key, const FText& FallbackEn, ArgsType&&... Args)
	{
		const FText Template = GetText(Key, FallbackEn);
		return FText::Format(Template, Forward<ArgsType>(Args)...);
	}

	/** Read-only optional lookup/load of the localization DataTable asset; never creates packages at startup. */
	static UDataTable* EnsureLocalizationDataTable();

	/** Explicit opt-in authoring helper to create or backfill DT_OC_EditorLoc on disk; never called automatically. */
	static UDataTable* CreateOrUpdateLocalizationDataTableAsset();

	/** Clears cached DataTable state and re-attempts read-only load + Details localization refresh. */
	static void ReloadLocalizationDataTable();

	/** Verifies that a DataTable is valid and uses FOC_EditorLocRow as its RowStruct. */
	static bool IsValidLocalizationDataTable(const UDataTable* DataTable);

	/** Updates Unreal Engine's FTextLocalizationManager LiveTable for OmniCodex types, properties, and plugin-scoped categories. */
	static void ApplyDetailsLocalization();

	static void InitializeIfNeeded();
	static void Shutdown();
	static bool IsInitialized();
	static bool IsLocalizationAllowedForEnvironment(bool bInIsRunningCommandlet, bool bInIsEditor);
	static bool ShouldUseChinese();
	static FString GetDefaultAssetPath();
	static void OnGlobalLanguageChanged();

#if WITH_DEV_AUTOMATION_TESTS
	/** Injects or clears a transient DataTable override for deterministic automation tests. */
	static bool SetDataTableOverrideForTest(UDataTable* InTestTable);
#endif

private:
	static void PopulateBuiltinEntries();
	static void RefreshLanguageFromConfig();
	static void HandleEditorCultureChanged();
	static void HandleReloadComplete(EReloadCompleteReason Reason);
	static UDataTable* ResolveActiveDataTable();
	static FText ResolveLocalizedText(const FName& Key, bool bUseChinese, bool bIsTooltip, const FText& FallbackEn);
	static FText ResolvePropertyLocalizedText(const UStruct* Struct, const FProperty* Property, bool bUseChinese, bool bIsTooltip);

	static TMap<FName, FOC_EditorLocRow> BuiltinLocEntries;
	static TStrongObjectPtr<UDataTable> CachedDataTable;
#if WITH_DEV_AUTOMATION_TESTS
	static TStrongObjectPtr<UDataTable> TestOverrideDataTable;
#endif
	static EOC_EditorLanguage CurrentLanguage;
	static bool bInitialized;
	static bool bAttemptedLoadDataTable;
	static FDelegateHandle CultureChangedHandle;
	static FDelegateHandle ReloadCompleteHandle;
};
