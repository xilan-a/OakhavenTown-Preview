#include "SimpleDialogue_QuestEditor.h"

#include "Data/SDQ_NPCDefinition.h"
#include "Modules/ModuleManager.h"
#include "Data/SDQ_QuestAsset.h"
#include "Data/SDQ_DialogueAsset.h"
#include "Utils/SDQ_TagEditorUtilities.h"
#include "Workbench/SDQ_AssetEditorToolkit.h"
#include "Workbench/SDQ_DataAssetThumbnailRenderer.h"
#include "Workbench/SDQ_GraphNodeFactory.h"
#include "Workbench/SDQ_GraphEditorCommands.h"
#include "Workbench/Style/SDQ_EditorStyle.h"
#include "ThumbnailRendering/ThumbnailManager.h"
#include "Localization/SDQ_EditorLoc.h"
#include "CoreGlobals.h"
#include "ToolMenus.h"
#include "UObject/UObjectGlobals.h"

class FSimpleDialogue_QuestEditorModule final : public ISimpleDialogue_QuestEditorModule
{
public:
	virtual void StartupModule() override
	{
		FSDQ_EditorStyle::Initialize();
		FSDQ_GraphEditorCommands::Register();
		ToolMenusStartupHandle = UToolMenus::RegisterStartupCallback(
			FSimpleMulticastDelegate::FDelegate::CreateStatic(&FSDQ_AssetEditorToolkit::RegisterToolbarMenus));

		GraphNodeFactory = MakeShared<FSDQ_GraphNodeFactory>();
		FEdGraphUtilities::RegisterVisualNodeFactory(GraphNodeFactory);

		if (UThumbnailManager::TryGet())
		{
			UThumbnailManager::Get().RegisterCustomRenderer(USDQ_NPCDefinition::StaticClass(), USDQ_DataAssetThumbnailRenderer::StaticClass());
			UThumbnailManager::Get().RegisterCustomRenderer(USDQ_QuestAsset::StaticClass(), USDQ_DataAssetThumbnailRenderer::StaticClass());
		}

		USDQ_QuestAsset::OnSyncQuestTagsDelegate.BindStatic(&FSDQ_TagEditorUtilities::SyncQuestAssetTags, true);
		USDQ_DialogueAsset::OnSyncDialogueTagsDelegate.BindStatic(&FSDQ_TagEditorUtilities::SyncDialogueAssetTags, true);
		USDQ_DialogueAsset::OnGetEditorDialogueNodeIDsDelegate.BindStatic(&FSDQ_AssetEditorToolkit::GetActiveEditorNodeIDsForAsset);

		FSDQ_EditorLoc::InitializeIfNeeded();
	}

	virtual void ShutdownModule() override
	{
		USDQ_QuestAsset::OnSyncQuestTagsDelegate.Unbind();
		USDQ_DialogueAsset::OnSyncDialogueTagsDelegate.Unbind();
		USDQ_DialogueAsset::OnGetEditorDialogueNodeIDsDelegate.Unbind();

		if (ToolMenusStartupHandle.IsValid())
		{
			UToolMenus::UnRegisterStartupCallback(ToolMenusStartupHandle);
			ToolMenusStartupHandle.Reset();
		}

		// 仅在 UObject 系统未提前销毁且非引擎退出清理阶段注销菜单扩展与缩略图渲染器，避免访问已析构对象
		if (UObjectInitialized() && !IsEngineExitRequested())
		{
			FSDQ_AssetEditorToolkit::UnregisterToolbarMenus();
			if (UThumbnailManager::TryGet())
			{
				UThumbnailManager::Get().UnregisterCustomRenderer(USDQ_NPCDefinition::StaticClass());
				UThumbnailManager::Get().UnregisterCustomRenderer(USDQ_QuestAsset::StaticClass());
			}
		}

		if (GraphNodeFactory.IsValid())
		{
			FEdGraphUtilities::UnregisterVisualNodeFactory(GraphNodeFactory);
			GraphNodeFactory.Reset();
		}

		FSDQ_GraphEditorCommands::Unregister();
		FSDQ_EditorStyle::Shutdown();
	}

private:
	TSharedPtr<FSDQ_GraphNodeFactory> GraphNodeFactory;
	FDelegateHandle ToolMenusStartupHandle;
};

IMPLEMENT_MODULE(FSimpleDialogue_QuestEditorModule, SimpleDialogue_QuestEditor)
