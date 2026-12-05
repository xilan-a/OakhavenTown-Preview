// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Localization/CCB_EditorLocTypes.h"

class UDataTable;

#define CCB_ED_LOC(Key, FallbackEn) FCCB_EditorLoc::GetText(TEXT(Key), INVTEXT(FallbackEn))
#define CCB_ED_TIP(Key, FallbackEnTip) FCCB_EditorLoc::GetTooltip(TEXT(Key), INVTEXT(FallbackEnTip))

class CORECOMBATEDITOR_API FCCB_EditorLoc
{
public:
	DECLARE_MULTICAST_DELEGATE(FOnLanguageChanged);
	static FOnLanguageChanged OnLanguageChanged;

	static ECCB_EditorLanguage GetCurrentLanguage();
	static void SetLanguage(ECCB_EditorLanguage NewLanguage);

	static FText GetText(const FName& Key, const FText& FallbackEn = FText::GetEmpty());
	static FText GetTooltip(const FName& Key, const FText& FallbackEn = FText::GetEmpty());

	template <typename... ArgsType>
	static FText Format(const FName& Key, const FText& FallbackEn, ArgsType&&... Args)
	{
		const FText Template = GetText(Key, FallbackEn);
		return FText::Format(Template, Forward<ArgsType>(Args)...);
	}

	static UDataTable* EnsureLocalizationDataTable();
	static void ApplyDetailsLocalization();
	static void InitializeIfNeeded();
	static void Shutdown();
	static bool ShouldUseChinese();
	static FString GetDefaultAssetPath();
	static void OnGlobalLanguageChanged();

private:
	static TMap<FName, FCCB_EditorLocRow> BuiltinLocEntries;
	static FDelegateHandle CultureChangedHandle;
	static void PopulateBuiltinEntries();
	static bool bInitialized;
};
