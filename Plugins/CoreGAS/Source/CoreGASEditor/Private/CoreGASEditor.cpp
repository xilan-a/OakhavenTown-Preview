#include "CoreGASEditor.h"
#include "Editor.h"
#include "Framework/Application/SlateApplication.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Workbench/CGAS_CharacterClassInfoEditorToolkit.h"
#include "Workbench/CGAS_CharacterEditorSectionProvider.h"
#include "Workbench/SCGAS_CharacterWorkbench.h"
#include "Localization/CGAS_EditorLoc.h"
#include "Workbench/CGAS_EditorStyle.h"
#include "PropertyEditorModule.h"
#include "Workbench/SGAS_TagRegistryDetailsCustomization.h"
#include "Data/SGAS_TagRegistry.h"

DEFINE_LOG_CATEGORY_STATIC(LogCoreGASEditor, Log, All);

class FCoreGASEditorModule : public ICoreGASEditorModule
{
public:
	virtual void StartupModule() override
	{
		FCGAS_EditorLoc::InitializeIfNeeded();
		FCGAS_EditorStyle::Initialize();

		RegisteredTagRegistryLayoutName = USGAS_TagRegistry::StaticClass()->GetFName();
		FPropertyEditorModule& PropertyModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
		PropertyModule.RegisterCustomClassLayout(
			RegisteredTagRegistryLayoutName,
			FOnGetDetailCustomizationInstance::CreateStatic(&FSGAS_TagRegistryDetailsCustomization::MakeInstance)
		);
		PropertyModule.NotifyCustomizationModuleChanged();
	}

	virtual void ShutdownModule() override
	{
		RegisteredSections.Empty();
		OnSectionsChangedDelegate.Clear();
		OnLanguageChangedDelegate.Clear();
		FCGAS_EditorLoc::OnLanguageChanged.Clear();

		if (UObjectInitialized() && !RegisteredTagRegistryLayoutName.IsNone() && FModuleManager::Get().IsModuleLoaded("PropertyEditor"))
		{
			FPropertyEditorModule& PropertyModule = FModuleManager::GetModuleChecked<FPropertyEditorModule>("PropertyEditor");
			PropertyModule.UnregisterCustomClassLayout(RegisteredTagRegistryLayoutName);
			PropertyModule.NotifyCustomizationModuleChanged();
		}

		FCGAS_EditorStyle::Shutdown();
	}

	virtual void RegisterCharacterEditorSection(const TSharedRef<ICGAS_CharacterEditorSectionProvider>& Provider) override
	{
		const FName SectionId = Provider->GetSectionId();
		RegisteredSections.RemoveAll([SectionId](const TSharedRef<ICGAS_CharacterEditorSectionProvider>& Existing)
		{
			return Existing->GetSectionId() == SectionId;
		});
		RegisteredSections.Add(Provider);
		OnSectionsChangedDelegate.Broadcast();
	}

	virtual void UnregisterCharacterEditorSection(FName SectionId) override
	{
		const int32 Removed = RegisteredSections.RemoveAll([SectionId](const TSharedRef<ICGAS_CharacterEditorSectionProvider>& Existing)
		{
			return Existing->GetSectionId() == SectionId;
		});
		if (Removed > 0) OnSectionsChangedDelegate.Broadcast();
	}

	virtual TArray<TSharedRef<ICGAS_CharacterEditorSectionProvider>> GetCharacterEditorSections() const override
	{
		return RegisteredSections;
	}

	virtual FCGAS_OnCharacterEditorSectionsChanged& OnCharacterEditorSectionsChanged() override
	{
		return OnSectionsChangedDelegate;
	}

	virtual FCGAS_OnCharacterWorkbenchLanguageChanged& OnCharacterWorkbenchLanguageChanged() override
	{
		return OnLanguageChangedDelegate;
	}

	virtual void BroadcastWorkbenchLanguageChanged() override
	{
		OnLanguageChangedDelegate.Broadcast();
	}

	virtual void OpenCharacterWorkbench(UCGAS_CharacterClassInfo* Asset, FName InitialSectionId) override
	{
		if (!Asset || !GEditor || IsRunningCommandlet() || !FSlateApplication::IsInitialized()) return;
		UAssetEditorSubsystem* AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
		if (!AssetEditorSubsystem) return;
		AssetEditorSubsystem->OpenEditorForAsset(Asset);
		if (InitialSectionId.IsNone()) return;
		IAssetEditorInstance* EditorInstance = AssetEditorSubsystem->FindEditorForAsset(Asset, true);
		if (EditorInstance && FCGAS_CharacterClassInfoEditorToolkit::IsLiveToolkitInstance(EditorInstance))
		{
			static_cast<FCGAS_CharacterClassInfoEditorToolkit*>(EditorInstance)->ActivateSection(InitialSectionId);
		}
	}

	virtual TSharedRef<SWidget> CreateCharacterWorkbenchWidget(UCGAS_CharacterClassInfo* Asset) override
	{
		return SNew(SCGAS_CharacterWorkbench)
			.ClassInfo(Asset);
	}

	virtual TArray<FName> GetWorkbenchAvailableSectionIds(const TSharedRef<SWidget>& WorkbenchWidget) const override
	{
		const TSharedPtr<SCGAS_CharacterWorkbench> Workbench = ResolveWorkbenchWidget(WorkbenchWidget, TEXT("GetWorkbenchAvailableSectionIds"));
		if (!Workbench.IsValid()) return TArray<FName>();
		return Workbench->GetAllAvailableSectionIds();
	}

	virtual void ActivateWorkbenchSection(const TSharedRef<SWidget>& WorkbenchWidget, FName SectionId) const override
	{
		const TSharedPtr<SCGAS_CharacterWorkbench> Workbench = ResolveWorkbenchWidget(WorkbenchWidget, TEXT("ActivateWorkbenchSection"));
		if (!Workbench.IsValid()) return;
		Workbench->ActivateSection(SectionId);
	}

	virtual FName GetWorkbenchSelectedSectionId(const TSharedRef<SWidget>& WorkbenchWidget) const override
	{
		const TSharedPtr<SCGAS_CharacterWorkbench> Workbench = ResolveWorkbenchWidget(WorkbenchWidget, TEXT("GetWorkbenchSelectedSectionId"));
		if (!Workbench.IsValid()) return NAME_None;
		return Workbench->GetSelectedSectionId();
	}

	virtual TSharedPtr<SWidget> GetWorkbenchActiveSectionContent(const TSharedRef<SWidget>& WorkbenchWidget) const override
	{
		const TSharedPtr<SCGAS_CharacterWorkbench> Workbench = ResolveWorkbenchWidget(WorkbenchWidget, TEXT("GetWorkbenchActiveSectionContent"));
		if (!Workbench.IsValid()) return nullptr;
		return Workbench->GetActiveSectionContent();
	}

	virtual void TriggerWorkbenchContextRefresh(const TSharedRef<SWidget>& WorkbenchWidget) const override
	{
		const TSharedPtr<SCGAS_CharacterWorkbench> Workbench = ResolveWorkbenchWidget(WorkbenchWidget, TEXT("TriggerWorkbenchContextRefresh"));
		if (!Workbench.IsValid()) return;
		Workbench->TriggerSectionContextRefresh();
	}

	virtual void TriggerWorkbenchContextValidation(const TSharedRef<SWidget>& WorkbenchWidget) const override
	{
		const TSharedPtr<SCGAS_CharacterWorkbench> Workbench = ResolveWorkbenchWidget(WorkbenchWidget, TEXT("TriggerWorkbenchContextValidation"));
		if (!Workbench.IsValid()) return;
		Workbench->TriggerSectionContextValidation();
	}

private:
	TSharedPtr<SCGAS_CharacterWorkbench> ResolveWorkbenchWidget(const TSharedRef<SWidget>& Widget, const TCHAR* CallerName) const
	{
		static const FName WorkbenchTypeName(TEXT("SCGAS_CharacterWorkbench"));
		if (Widget->GetType() != WorkbenchTypeName)
		{
			UE_LOG(LogCoreGASEditor, Warning,
				TEXT("FCoreGASEditorModule::%s received invalid widget type '%s' (expected 'SCGAS_CharacterWorkbench')."),
				CallerName, *Widget->GetType().ToString());
			return nullptr;
		}
		return StaticCastSharedRef<SCGAS_CharacterWorkbench>(Widget);
	}

	FName RegisteredTagRegistryLayoutName = NAME_None;
	TArray<TSharedRef<ICGAS_CharacterEditorSectionProvider>> RegisteredSections;
	FCGAS_OnCharacterEditorSectionsChanged OnSectionsChangedDelegate;
	FCGAS_OnCharacterWorkbenchLanguageChanged OnLanguageChangedDelegate;
};

IMPLEMENT_MODULE(FCoreGASEditorModule, CoreGASEditor)
