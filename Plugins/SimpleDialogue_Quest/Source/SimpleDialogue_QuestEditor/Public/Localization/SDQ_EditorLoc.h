#pragma once

#include "CoreMinimal.h"
#include "Localization/SDQ_EditorLocTypes.h"

class UDataTable;
class FPackageReloadedEvent;
enum class EPackageReloadPhase : uint8;

/**
 * Localization helper and manager for SimpleDialogue_Quest editor tools.
 * Reads optional override entries from /SimpleDialogue_Quest/Editor/Localization/DT_SDQ_EditorLoc.
 * Provides C++ built-in English/Chinese entries and safe fallback without mutating or dirtying assets at startup.
 */
class SIMPLEDIALOGUE_QUESTEDITOR_API FSDQ_EditorLoc
{
public:
	DECLARE_MULTICAST_DELEGATE(FOnLanguageChanged);

	/** Broadcasts when the editor localization language preference or backing table changes. */
	static FOnLanguageChanged OnLanguageChanged;

	/** Get current editor language preference. */
	static ESDQ_EditorLanguage GetCurrentLanguage();

	/** Set editor language preference and broadcast change event. */
	static void SetLanguage(ESDQ_EditorLanguage NewLanguage);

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

	/** Read-only load of optional override DataTable asset; never creates, mutates, or dirties disk assets. */
	static UDataTable* EnsureLocalizationDataTable();

	/** Explicit editor tool action: creates or backfills the localization DataTable asset from built-in entries. */
	static UDataTable* RebuildLocalizationDataTableAsset();

	/** Invalidates cached DataTable reference so the next lookup reloads it if present. */
	static void InvalidateDataTableCache();

	/** Apply localized property names, tooltips, and scoped category metadata for SDQ Details panels. */
	static void ApplyDetailsLocalization();

	/** Initialize localization state, culture/reload hooks, and persistence if not yet called. */
	static void InitializeIfNeeded();

	/** Unbind delegates, restore SDQ property categories, and release cached state on module shutdown. */
	static void Shutdown();

	/** Check if Simplified Chinese should be used for display (O(1) cached lookup). */
	static bool ShouldUseChinese();

	/** Get the asset path of internal localization DataTable. */
	static FString GetDefaultAssetPath();

private:
	static TWeakObjectPtr<UDataTable> CachedDataTable;
	static bool bInitialized;
	static bool bHasAttemptedTableLoad;
	static bool bCachedUseChinese;
	static ESDQ_EditorLanguage CurrentLanguage;
	static FString CachedCultureName;
	static FString CachedTwoLetterLanguage;
	static FDelegateHandle CultureChangedHandle;
	static FDelegateHandle PackageReloadedHandle;
	static FDelegateHandle DataTableChangedHandle;

	static void RefreshCachedLanguageState();
	static void BindDataTableChanged(UDataTable* Table);
	static void UnbindDataTableChanged();
	static void HandleCultureChanged();
	static void HandleDataTableChanged();
	static void HandlePackageReloaded(EPackageReloadPhase ReloadPhase, FPackageReloadedEvent* Event);

	static const FSDQ_EditorLocRow* FindOverrideRow(const FName& Key);
	static const FSDQ_EditorLocRow* FindRow(const FName& Key);
	static FText ResolveTextFromRows(const FSDQ_EditorLocRow* OverrideRow, const FSDQ_EditorLocRow* BuiltinRow, const FText& FallbackEn, bool bTooltip);
};

#define SDQ_ED_LOC(Key, FallbackEn) FSDQ_EditorLoc::GetText(FName(TEXT(Key)), INVTEXT(FallbackEn))
#define SDQ_ED_TIP(Key, FallbackEnTip) FSDQ_EditorLoc::GetTooltip(FName(TEXT(Key)), INVTEXT(FallbackEnTip))
