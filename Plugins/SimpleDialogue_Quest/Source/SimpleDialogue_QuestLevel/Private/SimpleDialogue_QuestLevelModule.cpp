// Copyright @Xilan. All Rights Reserved.

#include "SimpleDialogue_QuestLevelModule.h"
#include "Utils/SDQ_ShowcaseFontUtils.h"
#include "Engine/DataTable.h"

void FSimpleDialogue_QuestLevelModule::StartupModule()
{
}

void FSimpleDialogue_QuestLevelModule::ShutdownModule()
{
	ChineseRichTextStyleSet.Reset();
	FSDQ_ShowcaseFontUtils::ClearCachedResources();
}

FSimpleDialogue_QuestLevelModule* FSimpleDialogue_QuestLevelModule::TryGet()
{
	return FModuleManager::Get().GetModulePtr<FSimpleDialogue_QuestLevelModule>(TEXT("SimpleDialogue_QuestLevel"));
}

IMPLEMENT_MODULE(FSimpleDialogue_QuestLevelModule, SimpleDialogue_QuestLevel)
