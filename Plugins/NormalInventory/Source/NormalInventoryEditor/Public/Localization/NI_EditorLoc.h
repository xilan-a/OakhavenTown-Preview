#pragma once

#include "CoreMinimal.h"
#include "Localization/NI_EditorLocTypes.h"
#include "UObject/StrongObjectPtr.h"

class FProperty;
class UDataTable;
class UStruct;

/**
 * Localization manager for NormalInventory editor and Item Workbench.
 * Reads entries from internal plugin asset /NormalInventory/Editor/Localization/DT_NI_EditorLoc.
 * Provides C++ pure English fallback, ensuring robust operation without hardcoded asset dependencies.
 */
class NORMALINVENTORYEDITOR_API FNI_EditorLoc
{
public:
	DECLARE_MULTICAST_DELEGATE(FOnLanguageChanged);

	/** Broadcasts when the editor localization language preference is modified. */
	static FOnLanguageChanged OnLanguageChanged;

	/** Get current editor language preference. */
	static ENI_EditorLanguage GetCurrentLanguage();

	/** Set editor language preference and broadcast change event. */
	static void SetLanguage(ENI_EditorLanguage NewLanguage);

	/**
	 * Retrieve localized text for given key.
	 * If key is not found or translation is empty, safely returns FallbackEn.
	 */
	static FText GetText(const FName& Key, const FText& FallbackEn = FText::GetEmpty());

	/**
	 * Retrieve localized tooltip for given key.
	 * If key is not found or translation is empty, safely returns FallbackEn.
	 */
	static FText GetTooltip(const FName& Key, const FText& FallbackEn = FText::GetEmpty());

	/** Format a localized text template with arguments. */
	template <typename... ArgsType>
	static FText Format(const FName& Key, const FText& FallbackEn, ArgsType&&... Args)
	{
		const FText Template = GetText(Key, FallbackEn);
		return FText::Format(Template, Forward<ArgsType>(Args)...);
	}

	/** Load and cache the optional internal localization DataTable asset if present; returns nullptr when absent. */
	static UDataTable* EnsureLocalizationDataTable();

	/** Apply localized property names and tooltips to Unreal Engine LiveTable for Details panels without mutating FProperty metadata. */
	static void ApplyDetailsLocalization();

	/** Initialize localization state and persistence if not yet called. */
	static void InitializeIfNeeded();

	/** Release cached UObjects, delegate handles and static state on module shutdown. */
	static void Shutdown();

	/** Check if localization loading and LiveTable mutation are permitted in the given runtime environment. */
	static bool IsLocalizationAllowedForEnvironment(bool bInIsRunningCommandlet, bool bInIsEditor);

	/** Resolve a localized category display name scoped to the Item Workbench DetailsView. */
	static FText GetCategoryDisplayName(FName CategoryName);

	/** Resolve the localization row for a property, preferring StructName_PropName over legacy Prop_PropName. */
	static const FNI_EditorLocRow* FindPropertyRow(const UStruct* Struct, const FProperty* Property);

	/** Check if Simplified Chinese should be used for display. */
	static bool ShouldUseChinese();

	/** Get the asset path of internal localization DataTable. */
	static FString GetDefaultAssetPath();

private:
	static void HandleEditorCultureChanged();
	static const FNI_EditorLocRow* FindRow(const FName& Key);

	static TStrongObjectPtr<UDataTable> CachedDataTable;
	static bool bInitialized;
	static bool bAttemptedDataTableLoad;
	static ENI_EditorLanguage CurrentLanguage;
	static TOptional<bool> LastAppliedDetailsUseChinese;
	static FDelegateHandle CultureChangedHandle;
};

#define NI_ED_LOC(Key, FallbackEn) FNI_EditorLoc::GetText(FName(TEXT(Key)), INVTEXT(FallbackEn))
#define NI_ED_TIP(Key, FallbackEnTip) FNI_EditorLoc::GetTooltip(FName(TEXT(Key)), INVTEXT(FallbackEnTip))
