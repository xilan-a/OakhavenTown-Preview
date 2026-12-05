// Copyright @Xilan

#include "Localization/GWM_EditorLoc.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "Misc/ConfigCacheIni.h"

namespace GWM_EditorLocInternal
{
	static const TCHAR* ConfigSection = TEXT("/Script/GeneralWorldMapEditor.GWM_EditorLoc");
	static const TCHAR* ConfigKey = TEXT("EditorLanguage");

	static EGWM_EditorLanguage CurrentLang = EGWM_EditorLanguage::FollowEditor;
	static bool bLoadedFromConfig = false;

	static void EnsureLoaded()
	{
		if (bLoadedFromConfig) return;
		bLoadedFromConfig = true;

		if (!GConfig) return;

		int32 SavedValue = static_cast<int32>(EGWM_EditorLanguage::FollowEditor);
		if (GConfig->GetInt(ConfigSection, ConfigKey, SavedValue, GEditorPerProjectIni))
		{
			const int32 Clamped = FMath::Clamp(SavedValue, static_cast<int32>(EGWM_EditorLanguage::FollowEditor), static_cast<int32>(EGWM_EditorLanguage::Chinese));
			CurrentLang = static_cast<EGWM_EditorLanguage>(Clamped);
		}
	}
}

FSimpleMulticastDelegate FGWM_EditorLoc::OnLanguageChanged;

EGWM_EditorLanguage FGWM_EditorLoc::GetCurrentLanguage()
{
	GWM_EditorLocInternal::EnsureLoaded();
	return GWM_EditorLocInternal::CurrentLang;
}

void FGWM_EditorLoc::SetLanguage(EGWM_EditorLanguage InLang)
{
	GWM_EditorLocInternal::EnsureLoaded();
	if (GWM_EditorLocInternal::CurrentLang == InLang) return;

	GWM_EditorLocInternal::CurrentLang = InLang;
	if (GConfig)
	{
		GConfig->SetInt(GWM_EditorLocInternal::ConfigSection, GWM_EditorLocInternal::ConfigKey, static_cast<int32>(InLang), GEditorPerProjectIni);
		GConfig->Flush(false, GEditorPerProjectIni);
	}
	OnLanguageChanged.Broadcast();
}

bool FGWM_EditorLoc::IsChinese()
{
	const EGWM_EditorLanguage Lang = GetCurrentLanguage();
	if (Lang == EGWM_EditorLanguage::Chinese) return true;
	if (Lang == EGWM_EditorLanguage::English) return false;

	const FString CultureName = FInternationalization::Get().GetCurrentLanguage()->GetName();
	return CultureName.StartsWith(TEXT("zh"));
}

FText FGWM_EditorLoc::Loc(const TCHAR* Key, const TCHAR* En, const TCHAR* Zh)
{
	(void)Key;
	return FText::FromString(IsChinese() ? Zh : En);
}
