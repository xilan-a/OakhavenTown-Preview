// Copyright Epic Games, Inc. All Rights Reserved.

#include "SimpleDialogue_Quest.h"
#include "Engine/DataTable.h"
#include "Misc/CoreDelegates.h"
#include "Settings/SDQ_DeveloperSettings.h"

DEFINE_LOG_CATEGORY(LogSDQ);

TStrongObjectPtr<UDataTable>& FSimpleDialogue_QuestModule::GetFallbackRichTextStyleSetStorage()
{
	static TStrongObjectPtr<UDataTable> CachedStyleSet;
	return CachedStyleSet;
}

UDataTable* FSimpleDialogue_QuestModule::GetCachedFallbackRichTextStyleSet()
{
	TStrongObjectPtr<UDataTable>& Storage = GetFallbackRichTextStyleSetStorage();
	UDataTable* Table = Storage.Get();
	if (!IsValid(Table))
	{
		Storage.Reset();
		return nullptr;
	}
	return Table;
}

void FSimpleDialogue_QuestModule::SetCachedFallbackRichTextStyleSet(UDataTable* InStyleSet)
{
	TStrongObjectPtr<UDataTable>& Storage = GetFallbackRichTextStyleSetStorage();
	if (!IsValid(InStyleSet))
	{
		Storage.Reset();
		return;
	}
	Storage.Reset(InStyleSet);
}

void FSimpleDialogue_QuestModule::ResetCachedFallbackRichTextStyleSet()
{
	GetFallbackRichTextStyleSetStorage().Reset();
}

void FSimpleDialogue_QuestModule::StartupModule()
{
	PreExitDelegateHandle = FCoreDelegates::OnPreExit.AddStatic(&FSimpleDialogue_QuestModule::ResetCachedFallbackRichTextStyleSet);
}

void FSimpleDialogue_QuestModule::ShutdownModule()
{
	if (PreExitDelegateHandle.IsValid())
	{
		FCoreDelegates::OnPreExit.Remove(PreExitDelegateHandle);
		PreExitDelegateHandle.Reset();
	}

	ResetCachedFallbackRichTextStyleSet();
	USDQ_DeveloperSettings::ShutdownRuntimeOverrides();
}

IMPLEMENT_MODULE(FSimpleDialogue_QuestModule, SimpleDialogue_Quest)
