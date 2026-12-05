// Copyright @Xilan. All Rights Reserved.

#pragma once

#include "Modules/ModuleManager.h"
#include "UObject/StrongObjectPtr.h"

class UDataTable;

class FSimpleDialogue_QuestLevelModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	static FSimpleDialogue_QuestLevelModule* TryGet();

	UDataTable* GetChineseRichTextStyleSet() const { return ChineseRichTextStyleSet.Get(); }
	void SetChineseRichTextStyleSet(UDataTable* InStyleSet) { ChineseRichTextStyleSet.Reset(InStyleSet); }

private:
	TStrongObjectPtr<UDataTable> ChineseRichTextStyleSet;
};
