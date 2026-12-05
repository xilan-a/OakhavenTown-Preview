// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Localization/HB_EditorLocTypes.h"

#define HB_ED_LOC(Key, FallbackEn) FHB_EditorLoc::GetText(TEXT(Key), INVTEXT(FallbackEn))
#define HB_ED_TIP(Key, FallbackEnTip) FHB_EditorLoc::GetTooltip(TEXT(Key), INVTEXT(FallbackEnTip))

class HOMELANDBUILDEREDITOR_API FHB_EditorLoc
{
public:
	DECLARE_MULTICAST_DELEGATE(FOnLanguageChanged);
	static FOnLanguageChanged OnLanguageChanged;

	static EHB_EditorLanguage GetCurrentLanguage();
	static void SetLanguage(EHB_EditorLanguage NewLanguage);

	static FText GetText(const FName& Key, const FText& FallbackEn = FText::GetEmpty());
	static FText GetTooltip(const FName& Key, const FText& FallbackEn = FText::GetEmpty());

	template <typename... ArgsType>
	static FText Format(const FName& Key, const FText& FallbackEn, ArgsType&&... Args)
	{
		const FText Template = GetText(Key, FallbackEn);
		return FText::Format(Template, Forward<ArgsType>(Args)...);
	}

	static void ApplyDetailsLocalization();
	static void InitializeIfNeeded();
	static void Shutdown();
	static bool ShouldUseChinese();
	static void OnGlobalLanguageChanged();

private:
	static TMap<FName, FHB_EditorLocRow> BuiltinLocEntries;
	static void PopulateBuiltinEntries();
	static const FHB_EditorLocRow* FindLocRow(const FName& Key);
	static FDelegateHandle CultureChangedHandle;
	static bool bInitialized;
};
