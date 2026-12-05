// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"
#include "Workbench/CGAS_CharacterEditorSectionProvider.h"

DECLARE_MULTICAST_DELEGATE(FCGAS_OnCharacterEditorSectionsChanged);
DECLARE_MULTICAST_DELEGATE(FCGAS_OnCharacterWorkbenchLanguageChanged);

class COREGASEDITOR_API ICoreGASEditorModule : public IModuleInterface
{
public:
	static ICoreGASEditorModule& Get()
	{
		return FModuleManager::LoadModuleChecked<ICoreGASEditorModule>(TEXT("CoreGASEditor"));
	}

	static bool IsAvailable()
	{
		return FModuleManager::Get().IsModuleLoaded(TEXT("CoreGASEditor"));
	}

	virtual void RegisterCharacterEditorSection(const TSharedRef<ICGAS_CharacterEditorSectionProvider>& Provider) = 0;
	virtual void UnregisterCharacterEditorSection(FName SectionId) = 0;
	virtual TArray<TSharedRef<ICGAS_CharacterEditorSectionProvider>> GetCharacterEditorSections() const = 0;

	virtual FCGAS_OnCharacterEditorSectionsChanged& OnCharacterEditorSectionsChanged() = 0;
	virtual FCGAS_OnCharacterWorkbenchLanguageChanged& OnCharacterWorkbenchLanguageChanged() = 0;
	virtual void BroadcastWorkbenchLanguageChanged() = 0;
	virtual void OpenCharacterWorkbench(UCGAS_CharacterClassInfo* Asset, FName InitialSectionId = NAME_None) = 0;

	/** Creates a standalone SCGAS_CharacterWorkbench widget for embedding or automated crash/section verification. */
	virtual TSharedRef<SWidget> CreateCharacterWorkbenchWidget(UCGAS_CharacterClassInfo* Asset) = 0;
	virtual TArray<FName> GetWorkbenchAvailableSectionIds(const TSharedRef<SWidget>& WorkbenchWidget) const = 0;
	virtual void ActivateWorkbenchSection(const TSharedRef<SWidget>& WorkbenchWidget, FName SectionId) const = 0;
	virtual FName GetWorkbenchSelectedSectionId(const TSharedRef<SWidget>& WorkbenchWidget) const = 0;
	virtual TSharedPtr<SWidget> GetWorkbenchActiveSectionContent(const TSharedRef<SWidget>& WorkbenchWidget) const = 0;
	virtual void TriggerWorkbenchContextRefresh(const TSharedRef<SWidget>& WorkbenchWidget) const = 0;
	virtual void TriggerWorkbenchContextValidation(const TSharedRef<SWidget>& WorkbenchWidget) const = 0;
};
