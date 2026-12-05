// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Logging/LogMacros.h"
#include "Modules/ModuleManager.h"
#include "UObject/StrongObjectPtr.h"

class UDataTable;

SIMPLEDIALOGUE_QUEST_API DECLARE_LOG_CATEGORY_EXTERN(LogSDQ, Log, All);

class FSimpleDialogue_QuestModule : public IModuleInterface
{
public:
	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	/** Returns the module-owned fallback RichText style table if created and valid. */
	static SIMPLEDIALOGUE_QUEST_API UDataTable* GetCachedFallbackRichTextStyleSet();

	/** Stores a transient fallback RichText style table managed until module shutdown / engine pre-exit. */
	static SIMPLEDIALOGUE_QUEST_API void SetCachedFallbackRichTextStyleSet(UDataTable* InStyleSet);

	/** Releases the module-owned fallback RichText style table. */
	static SIMPLEDIALOGUE_QUEST_API void ResetCachedFallbackRichTextStyleSet();

private:
	static TStrongObjectPtr<UDataTable>& GetFallbackRichTextStyleSetStorage();
	FDelegateHandle PreExitDelegateHandle;
};
