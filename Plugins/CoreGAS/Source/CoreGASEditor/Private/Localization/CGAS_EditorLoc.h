// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Localization/CGAS_EditorLocTypes.h"

/**
 * Localization manager for CoreGAS Character Workbench.
 * Provides English and Simplified Chinese bilingual support, with persistence and DetailsView LiveTable injection.
 */
class FCGAS_EditorLoc
{
public:
	DECLARE_MULTICAST_DELEGATE(FOnLanguageChanged);

	/** Broadcasts when the editor localization language preference is modified. */
	static FOnLanguageChanged OnLanguageChanged;

	/** Get current editor language preference. */
	static ECGAS_EditorLanguage GetCurrentLanguage();

	/** Set editor language preference and broadcast change event. */
	static void SetLanguage(ECGAS_EditorLanguage NewLanguage);

	/** Check if Simplified Chinese should be used for display. */
	static bool ShouldUseChinese();

	/** Retrieve localized text for given key. */
	static FText GetText(const FName& Key, const FText& FallbackEn = FText::GetEmpty());

	/** Retrieve localized tooltip for given key. */
	static FText GetTooltip(const FName& Key, const FText& FallbackEn = FText::GetEmpty());

	/** Format a localized text template with arguments. */
	template <typename... ArgsType>
	static FText Format(const FName& Key, const FText& FallbackEn, ArgsType&&... Args)
	{
		const FText Template = GetText(Key, FallbackEn);
		return FText::Format(Template, Forward<ArgsType>(Args)...);
	}

	/** Apply localized property names and tooltips to Unreal Engine LiveTable for Details panels. */
	static void ApplyDetailsLocalization();

	/** Initialize localization state and persistence if not yet called. */
	static void InitializeIfNeeded();

private:
	static bool bInitialized;
	static ECGAS_EditorLanguage CurrentLanguage;

	static const FCGAS_EditorLocRow* FindRow(const FName& Key);

#if WITH_DEV_AUTOMATION_TESTS
	friend class FCGAS_EditorLocSchemaV3Test;
#endif
};

#define CGAS_ED_LOC(Key, FallbackEn) FCGAS_EditorLoc::GetText(FName(TEXT(Key)), INVTEXT(FallbackEn))
#define CGAS_ED_TIP(Key, FallbackEnTip) FCGAS_EditorLoc::GetTooltip(FName(TEXT(Key)), INVTEXT(FallbackEnTip))
