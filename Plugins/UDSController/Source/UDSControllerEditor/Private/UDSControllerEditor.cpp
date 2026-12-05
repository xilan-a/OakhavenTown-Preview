// Copyright @Cooker Dev

#include "UDSControllerEditor.h"

#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "ToolMenus.h"
#include "Widgets/Docking/SDockTab.h"
#include "Workbench/SUDSC_Workbench.h"

DEFINE_LOG_CATEGORY(LogUDSControllerEditor);

#define LOCTEXT_NAMESPACE "FUDSControllerEditorModule"

namespace
{
	const FName GWorkbenchTabId(TEXT("UDSCWorkbench"));
	TWeakPtr<SUDSC_Workbench> GWorkbench;
	TMap<const SWidget*, TWeakPtr<SUDSC_Workbench>> GTrackedWorkbenches;

	void PruneTrackedWorkbenches()
	{
		for (auto It = GTrackedWorkbenches.CreateIterator(); It; ++It)
		{
			if (!It.Value().IsValid()) It.RemoveCurrent();
		}
	}

	void TrackWorkbench(const TSharedRef<SUDSC_Workbench>& Workbench)
	{
		PruneTrackedWorkbenches();
		GTrackedWorkbenches.Add(&Workbench.Get(), Workbench);
	}

	TSharedPtr<SUDSC_Workbench> ResolveTrackedWorkbench(const TSharedRef<SWidget>& Widget)
	{
		PruneTrackedWorkbenches();
		if (const TWeakPtr<SUDSC_Workbench>* Found = GTrackedWorkbenches.Find(&Widget.Get())) return Found->Pin();
		return nullptr;
	}

	TSharedRef<SDockTab> SpawnWorkbenchTab(const FSpawnTabArgs& Args)
	{
		(void)Args;
		TSharedRef<SUDSC_Workbench> Workbench = SNew(SUDSC_Workbench);
		GWorkbench = Workbench;
		TrackWorkbench(Workbench);
		return SNew(SDockTab)
			.TabRole(ETabRole::NomadTab)
			.Label(LOCTEXT("WorkbenchTabLabel", "UDSC 环境工作台"))
			[
				Workbench
			];
	}

	void EnsureTabSpawnerRegistered()
	{
		if (!FSlateApplication::IsInitialized()) return;
		if (FGlobalTabmanager::Get()->HasTabSpawner(GWorkbenchTabId)) return;
		FGlobalTabmanager::Get()->RegisterNomadTabSpawner(GWorkbenchTabId, FOnSpawnTab::CreateStatic(&SpawnWorkbenchTab))
			.SetDisplayName(LOCTEXT("WorkbenchTabName", "UDSC 环境工作台"))
			.SetTooltipText(LOCTEXT("WorkbenchTabTip", "可视化调整天空外观、天气、气候和日历。"))
			.SetMenuType(ETabSpawnerMenuType::Hidden);
	}
}

void FUDSControllerEditorModule::StartupModule()
{
	EnsureTabSpawnerRegistered();

	UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FUDSControllerEditorModule::RegisterMenus));

	UE_LOG(LogUDSControllerEditor, Log, TEXT("UDSController editor module started."));
}

void FUDSControllerEditorModule::RegisterMenus()
{
	FToolMenuOwnerScoped OwnerScoped(this);
	UToolMenu* Menu = UToolMenus::Get()->ExtendMenu("LevelEditor.MainMenu.Tools");
	if (!Menu) return;
	FToolMenuSection& Section = Menu->AddSection("UDSController", LOCTEXT("ToolsSection", "UDS Controller"));
	Section.AddMenuEntry(
		"OpenUDSCWorkbench",
		LOCTEXT("OpenWorkbench", "UDSC 环境工作台"),
		LOCTEXT("OpenWorkbenchTip", "打开可视化环境工作台：拖动参数，关卡里的天空和天气实时变化。"),
		FSlateIcon(),
		FUIAction(FExecuteAction::CreateLambda([]() { FUDSControllerEditorModule::OpenWorkbench(nullptr); })));
}

void FUDSControllerEditorModule::ShutdownModule()
{
	UToolMenus::UnRegisterStartupCallback(this);
	UToolMenus::UnregisterOwner(this);
	if (FSlateApplication::IsInitialized())
	{
		if (const TSharedPtr<SDockTab> LiveTab = FGlobalTabmanager::Get()->FindExistingLiveTab(GWorkbenchTabId))
		{
			LiveTab->RequestCloseTab();
		}
		FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(GWorkbenchTabId);
	}
	GWorkbench.Reset();
	GTrackedWorkbenches.Reset();
	UE_LOG(LogUDSControllerEditor, Log, TEXT("UDSController editor module shut down."));
}

void FUDSControllerEditorModule::OpenWorkbench(UObject* FocusAsset)
{
	if (!FSlateApplication::IsInitialized()) return;
	EnsureTabSpawnerRegistered();
	FGlobalTabmanager::Get()->TryInvokeTab(GWorkbenchTabId);
	if (const TSharedPtr<SUDSC_Workbench> Workbench = GWorkbench.Pin()) Workbench->FocusAsset(FocusAsset);
}

TSharedRef<SWidget> FUDSControllerEditorModule::CreateWorkbenchWidget()
{
	TSharedRef<SUDSC_Workbench> Workbench = SNew(SUDSC_Workbench);
	TrackWorkbench(Workbench);
	return Workbench;
}

void FUDSControllerEditorModule::FocusWorkbenchAsset(const TSharedRef<SWidget>& WorkbenchWidget, UObject* Asset)
{
	const TSharedPtr<SUDSC_Workbench> Workbench = ResolveTrackedWorkbench(WorkbenchWidget);
	if (!Workbench.IsValid())
	{
		UE_LOG(LogUDSControllerEditor, Warning, TEXT("FocusWorkbenchAsset: Provided widget is not a tracked SUDSC_Workbench instance."));
		return;
	}
	Workbench->FocusAsset(Asset);
}

void FUDSControllerEditorModule::SelectWorkbenchPage(const TSharedRef<SWidget>& WorkbenchWidget, int32 PageIndex)
{
	const TSharedPtr<SUDSC_Workbench> Workbench = ResolveTrackedWorkbench(WorkbenchWidget);
	if (!Workbench.IsValid())
	{
		UE_LOG(LogUDSControllerEditor, Warning, TEXT("SelectWorkbenchPage: Provided widget is not a tracked SUDSC_Workbench instance."));
		return;
	}
	Workbench->SelectPageForTests(PageIndex);
}

int32 FUDSControllerEditorModule::GetWorkbenchPageCount()
{
	return SUDSC_Workbench::GetPageCount();
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FUDSControllerEditorModule, UDSControllerEditor)
