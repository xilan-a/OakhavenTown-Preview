// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "Workbench/NI_ItemEditorSectionProvider.h"
#include "Modules/ModuleManager.h"

DECLARE_MULTICAST_DELEGATE(FNI_OnItemEditorSectionsChanged);
DECLARE_MULTICAST_DELEGATE(FNI_OnItemWorkbenchLanguageChanged);

/** Host module for the modular Item Definition editor. */
class NORMALINVENTORYEDITOR_API INormalInventoryEditorModule
	: public IModuleInterface
{
public:
	static INormalInventoryEditorModule& Get()
	{
		return FModuleManager::LoadModuleChecked<INormalInventoryEditorModule>(
			TEXT("NormalInventoryEditor"));
	}

	static bool IsAvailable()
	{
		return FModuleManager::Get().IsModuleLoaded(
			TEXT("NormalInventoryEditor"));
	}

	virtual void RegisterItemEditorSection(
		const TSharedRef<INI_ItemEditorSectionProvider>& Provider) = 0;
	virtual void UnregisterItemEditorSection(FName SectionId) = 0;
	virtual TArray<TSharedRef<INI_ItemEditorSectionProvider>>
		GetItemEditorSections() const = 0;
	virtual FNI_OnItemEditorSectionsChanged& OnItemEditorSectionsChanged() = 0;

	/** Event broadcast when user changes workbench language preference. */
	virtual FNI_OnItemWorkbenchLanguageChanged& OnItemWorkbenchLanguageChanged() = 0;
	/** Triggers global workbench language synchronization across all registered feature modules. */
	virtual void BroadcastItemWorkbenchLanguageChanged() = 0;

	/** Runs all registered section providers' ValidateSection hooks against InItemDef. */
	virtual EDataValidationResult ValidateItemDefinition(
		const UNI_ItemDefinition* InItemDef,
		FDataValidationContext& ValidationContext) const = 0;

	/** Creates a standalone SNI_ItemDefinitionEditor widget for embedding or automated crash/section verification. */
	virtual TSharedRef<SWidget> CreateItemWorkbenchWidget(UNI_ItemDefinition* Asset) = 0;
	virtual TArray<FName> GetWorkbenchAvailableSectionIds(const TSharedRef<SWidget>& WorkbenchWidget) const = 0;
	virtual void ActivateWorkbenchSection(const TSharedRef<SWidget>& WorkbenchWidget, FName SectionId) const = 0;
	virtual FName GetWorkbenchSelectedSectionId(const TSharedRef<SWidget>& WorkbenchWidget) const = 0;
	virtual TSharedPtr<SWidget> GetWorkbenchActiveSectionContent(const TSharedRef<SWidget>& WorkbenchWidget) const = 0;
	virtual void TriggerWorkbenchContextRefresh(const TSharedRef<SWidget>& WorkbenchWidget) const = 0;
};
