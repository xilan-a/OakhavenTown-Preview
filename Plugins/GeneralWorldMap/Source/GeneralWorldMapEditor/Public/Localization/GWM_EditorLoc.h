// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"

enum class EGWM_EditorLanguage : uint8
{
	FollowEditor = 0,
	English,
	Chinese
};

class GENERALWORLDMAPEDITOR_API FGWM_EditorLoc
{
public:
	static FSimpleMulticastDelegate OnLanguageChanged;

	static EGWM_EditorLanguage GetCurrentLanguage();
	static void SetLanguage(EGWM_EditorLanguage InLang);
	static bool IsChinese();
	static FText Loc(const TCHAR* Key, const TCHAR* En, const TCHAR* Zh);
};

#define GWM_ED_LOC(Key, En, Zh) FGWM_EditorLoc::Loc(TEXT(Key), TEXT(En), TEXT(Zh))
