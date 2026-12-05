#include "Workbench/SDQ_AssetEditorToolkit.h"

#include "Workbench/SDQ_EditorGraph.h"
#include "Workbench/SDQ_EditorGraphProjection.h"
#include "Workbench/Graph/SDQ_GraphAutoLayout.h"
#include "Workbench/SDQ_GraphEditorCommands.h"
#include "Workbench/Widgets/SSDQ_DialoguePreview.h"
#include "Workbench/Widgets/SSDQ_FindPanel.h"
#include "Workbench/Widgets/SSDQ_ValidationPanel.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Commands/UICommandInfo.h"

#include "Data/SDQ_DialogueAsset.h"
#include "Data/SDQ_QuestAsset.h"
#include "EdGraphNode_Comment.h"
#include "EdGraphUtilities.h"
#include "Framework/Commands/GenericCommands.h"
#include "Framework/Docking/TabManager.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Framework/Notifications/NotificationManager.h"
#include "GameplayTagsManager.h"
#include "GraphEditAction.h"
#include "GraphEditor.h"
#include "GraphEditorActions.h"
#include "HAL/PlatformApplicationMisc.h"
#include "IDetailsView.h"
#include "Localization/SDQ_EditorLoc.h"
#include "Misc/DataValidation.h"
#include "Misc/MessageDialog.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorDelegates.h"
#include "PropertyEditorModule.h"
#include "ScopedTransaction.h"
#include "Styling/AppStyle.h"
#include "Templates/UnrealTemplate.h"
#include "ToolMenus.h"
#include "UObject/UnrealType.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SDQAssetEditor"

namespace SDQAssetEditorTabs
{
	const FName Graph(TEXT("SDQAssetEditor_Graph"));
	const FName Details(TEXT("SDQAssetEditor_Details"));
	const FName Validation(TEXT("SDQAssetEditor_Validation"));
	const FName Find(TEXT("SDQAssetEditor_Find"));
	const FName Preview(TEXT("SDQAssetEditor_Preview"));
}

TArray<TWeakPtr<FSDQ_AssetEditorToolkit>> FSDQ_AssetEditorToolkit::ActiveToolkits;
bool FSDQ_AssetEditorToolkit::bToolbarMenusRegistered = false;

FSDQ_AssetEditorToolkit::~FSDQ_AssetEditorToolkit()
{
	CancelDeferredProjection();

	ActiveToolkits.RemoveAll([this](const TWeakPtr<FSDQ_AssetEditorToolkit>& Item)
	{
		return !Item.IsValid() || Item.Pin().Get() == this;
	});

	if (Projection.IsValid() && Projection->GetGraph() && GraphChangedHandle.IsValid())
	{
		Projection->GetGraph()->RemoveOnGraphChangedHandler(GraphChangedHandle);
	}
	if (DetailsView.IsValid() && DetailsChangedHandle.IsValid())
	{
		DetailsView->OnFinishedChangingProperties().Remove(DetailsChangedHandle);
	}
	if (LocChangedHandle.IsValid())
	{
		FSDQ_EditorLoc::OnLanguageChanged.Remove(LocChangedHandle);
	}
}

void FSDQ_AssetEditorToolkit::PostUndo(bool bSuccess)
{
	if (!bSuccess || !GraphEditor.IsValid() || !Projection.IsValid()) return;
	USDQ_EditorGraph* Graph = Projection->GetGraph();
	if (!Graph) return;

	// Undo/redo restores graph & asset state via the transaction buffer: refresh Slate widgets and initial sets without dirtying the package.
	CancelDeferredProjection();
	bNodePositionChangePending = false;
	GraphEditor->ClearSelectionSet();
	CacheNodeLayouts();
	Projection->SyncInitialStateFromAsset();

	{
		TGuardValue<bool> SuppressGuard(bSuppressGraphChangedProjection, true);
		GraphEditor->NotifyGraphChanged();
	}

	if (DetailsView.IsValid()) DetailsView->SetObject(Projection->GetAsset(), true);
	RefreshValidation();
}

void FSDQ_AssetEditorToolkit::Init(const EToolkitMode::Type Mode, const TSharedPtr<IToolkitHost>& InitToolkitHost, UObject* InAsset)
{
	check(InAsset);
	CreateInternalWidgets(InAsset);

	const TSharedRef<FTabManager::FLayout> Layout = FTabManager::NewLayout(TEXT("SimpleDialogueQuestAssetEditor_Layout_v3"))
		->AddArea
		(
			FTabManager::NewPrimaryArea()
			->SetOrientation(Orient_Horizontal)
			->Split
			(
				FTabManager::NewSplitter()
				->SetOrientation(Orient_Vertical)
				->SetSizeCoefficient(0.75f)
				->Split
				(
					FTabManager::NewStack()
					->SetSizeCoefficient(0.72f)
					->SetHideTabWell(true)
					->AddTab(SDQAssetEditorTabs::Graph, ETabState::OpenedTab)
				)
				->Split
				(
					FTabManager::NewStack()
					->SetSizeCoefficient(0.28f)
					->AddTab(SDQAssetEditorTabs::Validation, ETabState::OpenedTab)
					->AddTab(SDQAssetEditorTabs::Find, ETabState::OpenedTab)
					->AddTab(SDQAssetEditorTabs::Preview, ETabState::OpenedTab)
					->SetForegroundTab(SDQAssetEditorTabs::Validation)
				)
			)
			->Split
			(
				FTabManager::NewStack()
				->SetSizeCoefficient(0.25f)
				->AddTab(SDQAssetEditorTabs::Details, ETabState::OpenedTab)
			)
		);
	InitAssetEditor(Mode, InitToolkitHost, GetToolkitFName(), Layout, true, true, InAsset);
	ActiveToolkits.Add(SharedThis(this));
	BindCustomCommands();

	LocChangedHandle = FSDQ_EditorLoc::OnLanguageChanged.AddSP(this, &FSDQ_AssetEditorToolkit::HandleLocalizationChanged);

	RegisterToolbarMenus();
	RegenerateMenusAndToolbars();
}

FName FSDQ_AssetEditorToolkit::GetToolMenuOwner()
{
	return FName(TEXT("SimpleDialogue_QuestEditor"));
}

FName FSDQ_AssetEditorToolkit::GetToolbarMenuName()
{
	return FName(TEXT("AssetEditor.SimpleDialogueQuestAssetEditor.ToolBar"));
}

void FSDQ_AssetEditorToolkit::RegisterToolbarMenus()
{
	if (bToolbarMenusRegistered) return;
	UToolMenus* ToolMenus = UToolMenus::Get();
	if (!ToolMenus) return;

	FToolMenuOwnerScoped OwnerScoped(GetToolMenuOwner());
	UToolMenu* ExtendedToolbar = ToolMenus->ExtendMenu(GetToolbarMenuName());
	if (!ExtendedToolbar) return;

	const FSDQ_GraphEditorCommands& Cmds = FSDQ_GraphEditorCommands::Get();
	FToolMenuSection& ToolsSection = ExtendedToolbar->FindOrAddSection(TEXT("SDQTools"));
	auto AddToolButton = [&ToolsSection](const TSharedPtr<FUICommandInfo>& Command, const TCHAR* IconName)
	{
		ToolsSection.AddEntry(FToolMenuEntry::InitToolBarButton(
			Command,
			TAttribute<FText>(),
			TAttribute<FText>(),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), IconName)));
	};
	AddToolButton(Cmds.AutoLayout, TEXT("Icons.Layout"));
	AddToolButton(Cmds.FindInGraph, TEXT("Icons.Search"));
	AddToolButton(Cmds.JumpToEntry, TEXT("Icons.ChevronRight"));
	AddToolButton(Cmds.FrameAll, TEXT("Icons.Visible"));
	AddToolButton(Cmds.ValidateNow, TEXT("Icons.Check"));
	AddToolButton(Cmds.StartPreview, TEXT("Icons.Play"));
	AddToolButton(Cmds.CollapseAllNodes, TEXT("Icons.ChevronRight"));
	AddToolButton(Cmds.ExpandAllNodes, TEXT("Icons.ChevronDown"));

	// Stateless combo button: each editor window instantiates its own Slate widget and binds only static callbacks.
	FToolMenuSection& LocSection = ExtendedToolbar->FindOrAddSection(TEXT("SDQLocalization"));
	LocSection.AddEntry(FToolMenuEntry::InitComboButton(
		TEXT("SDQEditorLanguageSelector"),
		FUIAction(),
		FOnGetContent::CreateStatic(&FSDQ_AssetEditorToolkit::MakeLanguageMenuWidget),
		TAttribute<FText>::CreateStatic(&FSDQ_AssetEditorToolkit::GetLanguageSwitcherLabel),
		TAttribute<FText>::CreateStatic(&FSDQ_AssetEditorToolkit::GetLanguageSwitcherTooltip),
		FSlateIcon(FAppStyle::GetAppStyleSetName(), TEXT("Icons.Globe"))));

	bToolbarMenusRegistered = true;
}

void FSDQ_AssetEditorToolkit::UnregisterToolbarMenus()
{
	bToolbarMenusRegistered = false;
	UToolMenus::UnregisterOwner(GetToolMenuOwner());
}

TArray<FName> FSDQ_AssetEditorToolkit::GetActiveEditorNodeIDsForAsset(const USDQ_DialogueAsset* DialogueAsset)
{
	TArray<FName> Result;
	if (!DialogueAsset) return Result;

	for (int32 Index = ActiveToolkits.Num() - 1; Index >= 0; --Index)
	{
		if (!ActiveToolkits[Index].IsValid())
		{
			ActiveToolkits.RemoveAt(Index);
			continue;
		}

		TSharedPtr<FSDQ_AssetEditorToolkit> Toolkit = ActiveToolkits[Index].Pin();
		if (Toolkit.IsValid() && Toolkit->Projection.IsValid() && Toolkit->Projection->GetAsset() == DialogueAsset)
		{
			if (USDQ_EditorGraph* Graph = Toolkit->Projection->GetGraph())
			{
				for (UEdGraphNode* Node : Graph->Nodes)
				{
					if (const USDQ_EditorGraphNode* EditorNode = Cast<USDQ_EditorGraphNode>(Node))
					{
						if (EditorNode->GraphKind == ESDQ_EditorGraphKind::Dialogue && !EditorNode->DialogueNodeID.IsNone())
						{
							Result.AddUnique(EditorNode->DialogueNodeID);
						}
					}
				}
				Result.Sort([](const FName& A, const FName& B) { return A.ToString() < B.ToString(); });
				return Result;
			}
		}
	}

	return Result;
}

FName FSDQ_AssetEditorToolkit::GetToolkitFName() const
{
	return TEXT("SimpleDialogueQuestAssetEditor");
}

FText FSDQ_AssetEditorToolkit::GetBaseToolkitName() const
{
	return LOCTEXT("BaseToolkitName", "Dialogue & Quest Editor");
}

FString FSDQ_AssetEditorToolkit::GetWorldCentricTabPrefix() const
{
	return TEXT("Dialogue & Quest");
}

FLinearColor FSDQ_AssetEditorToolkit::GetWorldCentricTabColorScale() const
{
	return FLinearColor(0.20f, 0.56f, 0.93f);
}

void FSDQ_AssetEditorToolkit::RegisterTabSpawners(const TSharedRef<FTabManager>& InTabManager)
{
	WorkspaceMenuCategory = InTabManager->AddLocalWorkspaceMenuCategory(LOCTEXT("WorkspaceMenu", "Dialogue & Quest Editor"));
	const TSharedRef<FWorkspaceItem> WorkspaceMenuCategoryRef = WorkspaceMenuCategory.ToSharedRef();

	FAssetEditorToolkit::RegisterTabSpawners(InTabManager);
	InTabManager->RegisterTabSpawner(SDQAssetEditorTabs::Graph, FOnSpawnTab::CreateSP(this, &FSDQ_AssetEditorToolkit::SpawnGraphTab))
		.SetDisplayName(LOCTEXT("GraphTab", "Graph"))
		.SetGroup(WorkspaceMenuCategoryRef)
		.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), TEXT("GraphEditor.EventGraph_16x")));
	InTabManager->RegisterTabSpawner(SDQAssetEditorTabs::Details, FOnSpawnTab::CreateSP(this, &FSDQ_AssetEditorToolkit::SpawnDetailsTab))
		.SetDisplayName(LOCTEXT("DetailsTab", "Details"))
		.SetGroup(WorkspaceMenuCategoryRef)
		.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), TEXT("LevelEditor.Tabs.Details")));
	InTabManager->RegisterTabSpawner(SDQAssetEditorTabs::Validation, FOnSpawnTab::CreateSP(this, &FSDQ_AssetEditorToolkit::SpawnValidationTab))
		.SetDisplayName(LOCTEXT("ValidationTab", "Validation"))
		.SetGroup(WorkspaceMenuCategoryRef)
		.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), TEXT("Icons.Check")));
	InTabManager->RegisterTabSpawner(SDQAssetEditorTabs::Find, FOnSpawnTab::CreateSP(this, &FSDQ_AssetEditorToolkit::SpawnFindTab))
		.SetDisplayName(LOCTEXT("FindTab", "Find"))
		.SetGroup(WorkspaceMenuCategoryRef)
		.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), TEXT("Icons.Search")));
	InTabManager->RegisterTabSpawner(SDQAssetEditorTabs::Preview, FOnSpawnTab::CreateSP(this, &FSDQ_AssetEditorToolkit::SpawnPreviewTab))
		.SetDisplayName(LOCTEXT("PreviewTab", "Preview"))
		.SetGroup(WorkspaceMenuCategoryRef)
		.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), TEXT("Icons.Play")));
}

void FSDQ_AssetEditorToolkit::UnregisterTabSpawners(const TSharedRef<FTabManager>& InTabManager)
{
	FAssetEditorToolkit::UnregisterTabSpawners(InTabManager);
	InTabManager->UnregisterTabSpawner(SDQAssetEditorTabs::Graph);
	InTabManager->UnregisterTabSpawner(SDQAssetEditorTabs::Details);
	InTabManager->UnregisterTabSpawner(SDQAssetEditorTabs::Validation);
	InTabManager->UnregisterTabSpawner(SDQAssetEditorTabs::Find);
	InTabManager->UnregisterTabSpawner(SDQAssetEditorTabs::Preview);
}

void FSDQ_AssetEditorToolkit::SaveAsset_Execute()
{
	if (ApplyProjectionForSave())
	{
		FAssetEditorToolkit::SaveAsset_Execute();
	}
}

void FSDQ_AssetEditorToolkit::SaveAssetAs_Execute()
{
	if (ApplyProjectionForSave())
	{
		FAssetEditorToolkit::SaveAssetAs_Execute();
	}
}

bool FSDQ_AssetEditorToolkit::OnRequestClose(EAssetEditorCloseReason InCloseReason)
{
	// Non-user-initiated close (editor shutdown, asset unload/delete, close-all) must never be blocked.
	if (InCloseReason != EAssetEditorCloseReason::AssetEditorHostClosed)
	{
		CancelDeferredProjection();
		return FAssetEditorToolkit::OnRequestClose(InCloseReason);
	}

	if (Projection.IsValid() && Projection->GetAsset())
	{
		const TMap<FGuid, FNodeLayoutSnapshot> CurrentLayouts = BuildNodeLayoutSnapshot();
		if (!AreNodeLayoutsCurrent(CurrentLayouts))
		{
			CachedNodeLayouts = CurrentLayouts;
			bNodePositionChangePending = false;
			bProjectionHasUnappliedChanges = true;
		}
	}

	// No unapplied modifications (e.g. untouched newly created empty asset or read-only inspection): close cleanly without dirtying.
	if (!bProjectionHasUnappliedChanges && !bDeferredProjectionPending) return FAssetEditorToolkit::OnRequestClose(InCloseReason);

	CancelDeferredProjection();
	if (ApplyProjectionForSave()) return FAssetEditorToolkit::OnRequestClose(InCloseReason);

	const EAppReturnType::Type Choice = FMessageDialog::Open(
		EAppMsgCategory::Warning,
		EAppMsgType::YesNo,
		EAppReturnType::Yes,
		LOCTEXT("CloseWithInvalidGraphMessage",
			"当前图表存在校验错误，未应用的修改无法同步到资产。\n\n选择“是 (Yes)”放弃未应用的图修改并关闭窗口；\n选择“否 (No)”返回编辑器继续修复。"),
		LOCTEXT("CloseWithInvalidGraphTitle", "存在未应用的图表校验错误"));

	if (Choice == EAppReturnType::Yes)
	{
		bProjectionHasUnappliedChanges = false;
		return FAssetEditorToolkit::OnRequestClose(InCloseReason);
	}

	return false;
}

void FSDQ_AssetEditorToolkit::CreateInternalWidgets(UObject* InAsset)
{
	Projection = MakeShared<FSDQ_EditorGraphProjection>(InAsset);
	BindGraphCommands();

	SGraphEditor::FGraphEditorEvents Events;
	Events.OnSelectionChanged = SGraphEditor::FOnSelectionChanged::CreateSP(this, &FSDQ_AssetEditorToolkit::HandleSelectionChanged);
	Events.OnTextCommitted = FOnNodeTextCommitted::CreateSP(this, &FSDQ_AssetEditorToolkit::OnNodeTitleCommitted);
	GraphEditor = SNew(SGraphEditor)
		.AdditionalCommands(GraphCommands)
		.GraphEvents(Events)
		.GraphToEdit(Projection->GetGraph())
		.OnTick(FOnGraphEditorTickDelegate::CreateSP(this, &FSDQ_AssetEditorToolkit::HandleGraphTick))
		.IsEditable(true)
		.DisplayAsReadOnly(false);
	CacheNodeLayouts();

	FDetailsViewArgs DetailsViewArgs;
	DetailsViewArgs.NameAreaSettings = FDetailsViewArgs::HideNameArea;
	DetailsViewArgs.bAllowSearch = true;
	DetailsView = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor")).CreateDetailView(DetailsViewArgs);
	DetailsView->SetIsPropertyVisibleDelegate(FIsPropertyVisible::CreateSP(this, &FSDQ_AssetEditorToolkit::IsPropertyVisible));
	DetailsView->SetIsPropertyReadOnlyDelegate(FIsPropertyReadOnly::CreateSP(this, &FSDQ_AssetEditorToolkit::IsPropertyReadOnly));
	DetailsChangedHandle = DetailsView->OnFinishedChangingProperties().AddSP(this, &FSDQ_AssetEditorToolkit::HandleDetailsChanged);
	DetailsView->SetObject(InAsset);

	ValidationPanel = SNew(SSDQ_ValidationPanel)
		.OnIssueActivated(SSDQ_ValidationPanel::FOnIssueActivated::CreateSP(this, &FSDQ_AssetEditorToolkit::JumpToNodeByGuid));
	FindPanel = SNew(SSDQ_FindPanel, Projection->GetGraph())
		.OnResultActivated(SSDQ_FindPanel::FOnResultActivated::CreateSP(this, &FSDQ_AssetEditorToolkit::JumpToNodeByGuid));
	PreviewPanel = SNew(SSDQ_DialoguePreview, Projection->GetGraph())
		.OnNodeVisited(SSDQ_DialoguePreview::FOnNodeVisited::CreateSP(this, &FSDQ_AssetEditorToolkit::JumpToNodeByGuid))
		.GetSelectedNode(SSDQ_DialoguePreview::FGetSelectedNode::CreateSP(this, &FSDQ_AssetEditorToolkit::GetSelectedNodeGuid));
	GraphChangedHandle = Projection->GetGraph()->AddOnGraphChangedHandler(
		FOnGraphChanged::FDelegate::CreateSP(this, &FSDQ_AssetEditorToolkit::HandleGraphChanged));
}

void FSDQ_AssetEditorToolkit::BindGraphCommands()
{
	GraphCommands = MakeShared<FUICommandList>();
	GraphCommands->MapAction(
		FGenericCommands::Get().Delete,
		FExecuteAction::CreateSP(this, &FSDQ_AssetEditorToolkit::DeleteSelectedNodes),
		FCanExecuteAction::CreateSP(this, &FSDQ_AssetEditorToolkit::CanDeleteSelectedNodes));

	GraphCommands->MapAction(
		FGraphEditorCommands::Get().CreateComment,
		FExecuteAction::CreateSP(this, &FSDQ_AssetEditorToolkit::OnCreateComment),
		FCanExecuteAction::CreateSP(this, &FSDQ_AssetEditorToolkit::CanCreateComment));

	GraphCommands->MapAction(
		FGenericCommands::Get().Copy,
		FExecuteAction::CreateSP(this, &FSDQ_AssetEditorToolkit::CopySelectedNodes),
		FCanExecuteAction::CreateSP(this, &FSDQ_AssetEditorToolkit::CanCopySelectedNodes));

	GraphCommands->MapAction(
		FGenericCommands::Get().Cut,
		FExecuteAction::CreateSP(this, &FSDQ_AssetEditorToolkit::CutSelectedNodes),
		FCanExecuteAction::CreateSP(this, &FSDQ_AssetEditorToolkit::CanCutSelectedNodes));

	GraphCommands->MapAction(
		FGenericCommands::Get().Paste,
		FExecuteAction::CreateSP(this, &FSDQ_AssetEditorToolkit::PasteNodes),
		FCanExecuteAction::CreateSP(this, &FSDQ_AssetEditorToolkit::CanPasteNodes));

	GraphCommands->MapAction(
		FGenericCommands::Get().Duplicate,
		FExecuteAction::CreateSP(this, &FSDQ_AssetEditorToolkit::DuplicateSelectedNodes),
		FCanExecuteAction::CreateSP(this, &FSDQ_AssetEditorToolkit::CanDuplicateSelectedNodes));

	GraphCommands->MapAction(
		FGenericCommands::Get().SelectAll,
		FExecuteAction::CreateSP(this, &FSDQ_AssetEditorToolkit::SelectAllNodes),
		FCanExecuteAction::CreateLambda([]() { return true; }));
}

void FSDQ_AssetEditorToolkit::CopySelectedNodes()
{
	if (!GraphEditor.IsValid()) return;

	FGraphPanelSelectionSet ToCopy;
	for (UObject* SelectedObject : GraphEditor->GetSelectedNodes())
	{
		UEdGraphNode* Node = Cast<UEdGraphNode>(SelectedObject);
		if (!Node || !Node->CanDuplicateNode()) continue;
		Node->PrepareForCopying();
		ToCopy.Add(Node);
	}
	if (ToCopy.IsEmpty()) return;

	FString ExportedText;
	FEdGraphUtilities::ExportNodesToText(ToCopy, ExportedText);
	FPlatformApplicationMisc::ClipboardCopy(*ExportedText);
}

bool FSDQ_AssetEditorToolkit::CanCopySelectedNodes() const
{
	if (!GraphEditor.IsValid()) return false;
	for (UObject* SelectedObject : GraphEditor->GetSelectedNodes())
	{
		if (const UEdGraphNode* Node = Cast<UEdGraphNode>(SelectedObject); Node && Node->CanDuplicateNode()) return true;
	}
	return false;
}

void FSDQ_AssetEditorToolkit::CutSelectedNodes()
{
	CopySelectedNodes();
	DeleteSelectedNodes();
}

bool FSDQ_AssetEditorToolkit::CanCutSelectedNodes() const
{
	return CanCopySelectedNodes() && CanDeleteSelectedNodes();
}

void FSDQ_AssetEditorToolkit::PasteNodes()
{
	if (!GraphEditor.IsValid()) return;
	PasteNodesHere(GraphEditor->GetPasteLocation2f());
}

void FSDQ_AssetEditorToolkit::PasteNodesHere(const FVector2f& Location)
{
	FString ClipboardText;
	FPlatformApplicationMisc::ClipboardPaste(ClipboardText);
	PasteNodesFromText(ClipboardText, Location, LOCTEXT("PasteNodes", "Paste Narrative Nodes"));
}

void FSDQ_AssetEditorToolkit::PasteNodesFromText(const FString& ExportedText, const FVector2f& Location, const FText& TransactionLabel)
{
	if (!GraphEditor.IsValid() || !Projection.IsValid()) return;
	USDQ_EditorGraph* Graph = Projection->GetGraph();
	if (!Graph) return;
	if (!FEdGraphUtilities::CanImportNodesFromText(Graph, ExportedText)) return;

	const FScopedTransaction Transaction(TransactionLabel);
	Graph->Modify();
	GraphEditor->ClearSelectionSet();

	TSet<UEdGraphNode*> PastedNodes;
	FEdGraphUtilities::ImportNodesFromText(Graph, ExportedText, PastedNodes);
	if (PastedNodes.IsEmpty()) return;

	// Intercept and destroy cross-GraphKind SDQ nodes (e.g. Dialogue node pasted into Quest graph or vice versa).
	TArray<UEdGraphNode*> ValidPastedNodes;
	ValidPastedNodes.Reserve(PastedNodes.Num());
	int32 RejectedCount = 0;
	for (UEdGraphNode* Node : PastedNodes)
	{
		if (!Node) continue;
		if (USDQ_EditorGraphNode* SDQNode = Cast<USDQ_EditorGraphNode>(Node); SDQNode && SDQNode->GraphKind != Graph->GraphKind)
		{
			SDQNode->DestroyNode();
			++RejectedCount;
			continue;
		}
		ValidPastedNodes.Add(Node);
	}

	if (RejectedCount > 0)
	{
		const FText ErrorMsg = Graph->GraphKind == ESDQ_EditorGraphKind::Dialogue
			? LOCTEXT("CrossGraphPasteDialogue", "无法将任务阶段节点粘贴到对话图中，已自动拦截并忽略。")
			: LOCTEXT("CrossGraphPasteQuest", "无法将对话节点粘贴到任务图中，已自动拦截并忽略。");
		FNotificationInfo Notification(ErrorMsg);
		Notification.ExpireDuration = 4.0f;
		Notification.bUseSuccessFailIcons = true;
		if (TSharedPtr<SNotificationItem> Item = FSlateNotificationManager::Get().AddNotification(Notification))
		{
			Item->SetCompletionState(SNotificationItem::CS_Fail);
		}
	}

	if (ValidPastedNodes.IsEmpty()) return;

	// Re-centre the pasted block on the paste location.
	FVector2f Center = FVector2f::ZeroVector;
	for (const UEdGraphNode* Node : ValidPastedNodes) Center += FVector2f(static_cast<float>(Node->NodePosX), static_cast<float>(Node->NodePosY));
	Center /= static_cast<float>(ValidPastedNodes.Num());

	for (UEdGraphNode* Node : ValidPastedNodes)
	{
		Node->Modify();
		Node->NodePosX = FMath::RoundToInt(Node->NodePosX - Center.X + Location.X);
		Node->NodePosY = FMath::RoundToInt(Node->NodePosY - Center.Y + Location.Y);
		Node->SnapToGrid(16);
		// ImportNodesFromText does not call PostPasteNode: this is where pasted SDQ nodes receive their own identity.
		Node->PostPasteNode();
		GraphEditor->SetNodeSelection(Node, true);
	}

	Graph->NotifyGraphChanged();
}

bool FSDQ_AssetEditorToolkit::CanPasteNodes() const
{
	if (!GraphEditor.IsValid() || !Projection.IsValid() || !Projection->GetGraph()) return false;
	FString ClipboardText;
	FPlatformApplicationMisc::ClipboardPaste(ClipboardText);
	return FEdGraphUtilities::CanImportNodesFromText(Projection->GetGraph(), ClipboardText);
}

void FSDQ_AssetEditorToolkit::DuplicateSelectedNodes()
{
	if (!GraphEditor.IsValid()) return;

	// Export directly into an in-memory buffer so Duplicate never overwrites the system clipboard.
	FGraphPanelSelectionSet ToDuplicate;
	for (UObject* SelectedObject : GraphEditor->GetSelectedNodes())
	{
		UEdGraphNode* Node = Cast<UEdGraphNode>(SelectedObject);
		if (!Node || !Node->CanDuplicateNode()) continue;
		Node->PrepareForCopying();
		ToDuplicate.Add(Node);
	}
	if (ToDuplicate.IsEmpty()) return;

	FString ExportedText;
	FEdGraphUtilities::ExportNodesToText(ToDuplicate, ExportedText);

	// Offset the duplicate by one grid-ish step from the top-left of the current selection.
	FSlateRect Bounds;
	FVector2f PasteLocation = GraphEditor->GetPasteLocation2f();
	if (GraphEditor->GetBoundsForSelectedNodes(Bounds, 0.0f))
	{
		PasteLocation = FVector2f(Bounds.Left + 48.0f, Bounds.Top + 48.0f);
	}
	PasteNodesFromText(ExportedText, PasteLocation, LOCTEXT("DuplicateNodes", "Duplicate Narrative Nodes"));
}

bool FSDQ_AssetEditorToolkit::CanDuplicateSelectedNodes() const
{
	return CanCopySelectedNodes();
}

void FSDQ_AssetEditorToolkit::SelectAllNodes()
{
	if (GraphEditor.IsValid()) GraphEditor->SelectAllNodes();
}

void FSDQ_AssetEditorToolkit::DeleteSelectedNodes()
{
	if (!GraphEditor.IsValid() || !Projection.IsValid()) return;
	USDQ_EditorGraph* Graph = Projection->GetGraph();
	if (!Graph) return;

	const FScopedTransaction Transaction(LOCTEXT("DeleteNodes", "Delete Narrative Node"));
	Graph->Modify();
	const FGraphPanelSelectionSet SelectedNodes = GraphEditor->GetSelectedNodes();
	GraphEditor->ClearSelectionSet();
	for (UObject* SelectedObject : SelectedNodes)
	{
		if (UEdGraphNode* Node = Cast<UEdGraphNode>(SelectedObject); Node && Node->CanUserDeleteNode())
		{
			Node->Modify();
			Node->DestroyNode();
		}
	}
	Graph->NotifyGraphChanged();
}

bool FSDQ_AssetEditorToolkit::CanDeleteSelectedNodes() const
{
	if (!GraphEditor.IsValid()) return false;

	for (UObject* SelectedObject : GraphEditor->GetSelectedNodes())
	{
		if (const UEdGraphNode* Node = Cast<UEdGraphNode>(SelectedObject); Node && Node->CanUserDeleteNode()) return true;
	}
	return false;
}

bool FSDQ_AssetEditorToolkit::CanCreateComment() const
{
	return GraphEditor.IsValid();
}

void FSDQ_AssetEditorToolkit::OnCreateComment()
{
	if (!GraphEditor.IsValid() || !Projection.IsValid()) return;
	USDQ_EditorGraph* Graph = Projection->GetGraph();
	if (!Graph) return;

	TSharedPtr<FEdGraphSchemaAction> Action = Graph->GetSchema()->GetCreateCommentAction();
	if (Action.IsValid())
	{
		Action->PerformAction(Graph, nullptr, GraphEditor->GetPasteLocation2f());
	}
}

void FSDQ_AssetEditorToolkit::OnNodeTitleCommitted(const FText& NewText, ETextCommit::Type CommitInfo, UEdGraphNode* NodeBeingChanged)
{
	if (!NodeBeingChanged || CommitInfo == ETextCommit::OnCleared) return;

	USDQ_EditorGraph* Graph = Projection.IsValid() ? Projection->GetGraph() : nullptr;

	auto NotifyInvalidRename = [](const FText& Msg)
	{
		FNotificationInfo Info(Msg);
		Info.ExpireDuration = 4.0f;
		Info.bUseSuccessFailIcons = true;
		if (TSharedPtr<SNotificationItem> Item = FSlateNotificationManager::Get().AddNotification(Info))
		{
			Item->SetCompletionState(SNotificationItem::CS_Fail);
		}
	};

	const FString RawStr = NewText.ToString();
	if (USDQ_EditorGraphNode* SDQNode = Cast<USDQ_EditorGraphNode>(NodeBeingChanged))
	{
		const FString Trimmed = RawStr.TrimStartAndEnd();
		if (Trimmed.IsEmpty()) return;

		if (SDQNode->GraphKind == ESDQ_EditorGraphKind::Dialogue)
		{
			const FName CandidateID(*Trimmed);
			if (Graph)
			{
				for (const UEdGraphNode* OtherObj : Graph->Nodes)
				{
					const USDQ_EditorGraphNode* Other = Cast<USDQ_EditorGraphNode>(OtherObj);
					if (Other && Other != SDQNode && Other->GraphKind == ESDQ_EditorGraphKind::Dialogue && Other->DialogueNodeID == CandidateID)
					{
						NotifyInvalidRename(FText::Format(
							LOCTEXT("DuplicateDialogueNodeRename", "重命名失败：对话节点 ID [{0}] 已存在。"),
							FText::FromName(CandidateID)));
						return;
					}
				}
			}
		}
		else
		{
			FText TagError;
			const FString ProbeTag = FString::Printf(TEXT("Quest.Stage.%s"), *Trimmed);
			if (Trimmed.Contains(TEXT(".")) || !UGameplayTagsManager::Get().IsValidGameplayTagString(ProbeTag, &TagError))
			{
				NotifyInvalidRename(FText::Format(
					LOCTEXT("InvalidStageIdentifierRename", "重命名失败：阶段别名 [{0}] 含有非法 GameplayTag 字符（不允许空格、点号或特殊符号）。"),
					FText::FromString(Trimmed)));
				return;
			}

			const FName CandidateId(*Trimmed);
			if (Graph)
			{
				for (const UEdGraphNode* OtherObj : Graph->Nodes)
				{
					const USDQ_EditorGraphNode* Other = Cast<USDQ_EditorGraphNode>(OtherObj);
					if (Other && Other != SDQNode && Other->GraphKind == ESDQ_EditorGraphKind::Quest && Other->StageIdentifier == CandidateId)
					{
						NotifyInvalidRename(FText::Format(
							LOCTEXT("DuplicateStageIdentifierRename", "重命名失败：阶段别名 [{0}] 已被其他节点占用。"),
							FText::FromName(CandidateId)));
						return;
					}
				}
			}
		}
	}

	const FScopedTransaction Transaction(LOCTEXT("RenameNode", "Rename Node"));
	NodeBeingChanged->Modify();

	if (UEdGraphNode_Comment* CommentNode = Cast<UEdGraphNode_Comment>(NodeBeingChanged))
	{
		CommentNode->NodeComment = RawStr;
	}
	NodeBeingChanged->OnRenameNode(RawStr);

	if (Graph)
	{
		Graph->NotifyNodeChanged(NodeBeingChanged);
	}
}

void FSDQ_AssetEditorToolkit::HandleSelectionChanged(const TSet<UObject*>& NewSelection)
{
	if (!DetailsView.IsValid() || !Projection.IsValid()) return;

	if (NewSelection.IsEmpty())
	{
		DetailsView->SetObject(Projection->GetAsset());
		return;
	}

	TArray<UObject*> SelectedObjects;
	SelectedObjects.Reserve(NewSelection.Num());
	for (UObject* SelectedObject : NewSelection)
	{
		if (SelectedObject) SelectedObjects.Add(SelectedObject);
	}
	DetailsView->SetObjects(SelectedObjects);
}

void FSDQ_AssetEditorToolkit::HandleGraphChanged(const FEdGraphEditAction& Action)
{
	if (Action.Action == GRAPHACTION_SelectNode || bSuppressGraphChangedProjection) return;

	CacheNodeLayouts();
	bNodePositionChangePending = false;
	ScheduleDeferredProjection();
}

void FSDQ_AssetEditorToolkit::HandleGraphTick(const FGeometry& AllottedGeometry, double CurrentTime, float DeltaTime)
{
	(void)AllottedGeometry;
	(void)DeltaTime;
	if (HasAnyNodeLayoutChanged())
	{
		CachedNodeLayouts = BuildNodeLayoutSnapshot();
		LastNodePositionChangeTime = CurrentTime;
		bNodePositionChangePending = true;
		bProjectionHasUnappliedChanges = true;
		return;
	}

	constexpr double PositionCommitDelaySeconds = 0.15;
	if (!bNodePositionChangePending || CurrentTime - LastNodePositionChangeTime < PositionCommitDelaySeconds) return;

	bNodePositionChangePending = false;
	CancelDeferredProjection();
	CommitPendingProjection(LOCTEXT("MoveGraphNodesTx", "Move Narrative Graph Nodes"));
}

void FSDQ_AssetEditorToolkit::HandleDetailsChanged(const FPropertyChangedEvent& PropertyChangedEvent)
{
	if (PropertyChangedEvent.ChangeType == EPropertyChangeType::Interactive) return;
	ScheduleDeferredProjection();
}

void FSDQ_AssetEditorToolkit::ScheduleDeferredProjection()
{
	if (!Projection.IsValid()) return;
	bProjectionHasUnappliedChanges = true;
	if (bDeferredProjectionPending) return;

	bDeferredProjectionPending = true;
	DeferredProjectionHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateSP(this, &FSDQ_AssetEditorToolkit::FlushDeferredProjection),
		0.0f);
}

void FSDQ_AssetEditorToolkit::CancelDeferredProjection()
{
	if (DeferredProjectionHandle.IsValid())
	{
		FTSTicker::RemoveTicker(DeferredProjectionHandle);
		DeferredProjectionHandle.Reset();
	}
	bDeferredProjectionPending = false;
}

bool FSDQ_AssetEditorToolkit::FlushDeferredProjection(float DeltaTime)
{
	(void)DeltaTime;
	bDeferredProjectionPending = false;
	DeferredProjectionHandle.Reset();
	CommitPendingProjection(LOCTEXT("ApplyGraphChangesTx", "Apply Narrative Graph Changes"));
	return false;
}

bool FSDQ_AssetEditorToolkit::CommitPendingProjection(const FText& TransactionLabel)
{
	if (!Projection.IsValid()) return false;

	PendingApplyErrors.Reset();
	const FScopedTransaction Transaction(TransactionLabel);
	const bool bApplied = Projection->ApplyToAsset(PendingApplyErrors);
	if (bApplied)
	{
		bProjectionHasUnappliedChanges = false;
		PendingApplyErrors.Reset();
	}
	else
	{
		bProjectionHasUnappliedChanges = true;
	}
	RefreshValidation();
	return bApplied;
}

bool FSDQ_AssetEditorToolkit::IsPropertyVisible(const FPropertyAndParent& PropertyAndParent) const
{
	if (!PropertyAndParent.ParentProperties.IsEmpty()) return true;

	bool bDialogueAsset = false;
	bool bQuestAsset = false;
	for (const TWeakObjectPtr<UObject>& Object : PropertyAndParent.Objects)
	{
		bDialogueAsset |= Object.IsValid() && Object->IsA<USDQ_DialogueAsset>();
		bQuestAsset |= Object.IsValid() && Object->IsA<USDQ_QuestAsset>();
	}

	const FName PropertyName = PropertyAndParent.Property.GetFName();
	if (bDialogueAsset)
	{
		return PropertyName != GET_MEMBER_NAME_CHECKED(USDQ_DialogueAsset, GraphNodes) &&
			PropertyName != GET_MEMBER_NAME_CHECKED(USDQ_DialogueAsset, StartNodeID);
	}
	if (bQuestAsset)
	{
		return PropertyName != GET_MEMBER_NAME_CHECKED(USDQ_QuestAsset, Stages) &&
			PropertyName != GET_MEMBER_NAME_CHECKED(USDQ_QuestAsset, InitialStageTag) &&
			PropertyName != GET_MEMBER_NAME_CHECKED(USDQ_QuestAsset, InitialStageGuid);
	}
	return true;
}

bool FSDQ_AssetEditorToolkit::IsPropertyReadOnly(const FPropertyAndParent& PropertyAndParent) const
{
	bool bEditingGraphNode = false;
	for (const TWeakObjectPtr<UObject>& Object : PropertyAndParent.Objects)
	{
		if (Object.IsValid() && Object->IsA<USDQ_EditorGraphNode>())
		{
			bEditingGraphNode = true;
			break;
		}
	}
	if (!bEditingGraphNode) return false;

	// Graph pins are the single source of truth for per-node Option.NextNodeID and Transition.TargetStageTag.
	const UStruct* OwnerStruct = PropertyAndParent.Property.GetOwnerStruct();
	const FName PropertyName = PropertyAndParent.Property.GetFName();
	if (OwnerStruct == FSDQ_DialogueOption::StaticStruct() && PropertyName == GET_MEMBER_NAME_CHECKED(FSDQ_DialogueOption, NextNodeID)) return true;
	if (OwnerStruct == FSDQ_QuestTransition::StaticStruct() && PropertyName == GET_MEMBER_NAME_CHECKED(FSDQ_QuestTransition, TargetStageTag)) return true;
	return false;
}

TMap<FGuid, FSDQ_AssetEditorToolkit::FNodeLayoutSnapshot> FSDQ_AssetEditorToolkit::BuildNodeLayoutSnapshot() const
{
	TMap<FGuid, FNodeLayoutSnapshot> Snapshot;
	if (!Projection.IsValid() || !Projection->GetGraph()) return Snapshot;

	for (const UEdGraphNode* NodeObject : Projection->GetGraph()->Nodes)
	{
		if (const USDQ_EditorGraphNode* Node = Cast<USDQ_EditorGraphNode>(NodeObject))
		{
			Snapshot.Add(Node->ModelGuid, FNodeLayoutSnapshot{ Node->NodePosX, Node->NodePosY, 0, 0 });
		}
		else if (const UEdGraphNode_Comment* CommentNode = Cast<UEdGraphNode_Comment>(NodeObject))
		{
			if (CommentNode->NodeGuid.IsValid())
			{
				Snapshot.Add(CommentNode->NodeGuid, FNodeLayoutSnapshot{ CommentNode->NodePosX, CommentNode->NodePosY, CommentNode->NodeWidth, CommentNode->NodeHeight });
			}
		}
	}
	return Snapshot;
}

bool FSDQ_AssetEditorToolkit::AreNodeLayoutsCurrent(const TMap<FGuid, FNodeLayoutSnapshot>& CurrentLayouts) const
{
	if (CurrentLayouts.Num() != CachedNodeLayouts.Num()) return false;

	for (const TPair<FGuid, FNodeLayoutSnapshot>& Pair : CurrentLayouts)
	{
		const FNodeLayoutSnapshot* Cached = CachedNodeLayouts.Find(Pair.Key);
		if (!Cached || *Cached != Pair.Value) return false;
	}
	return true;
}

bool FSDQ_AssetEditorToolkit::HasAnyNodeLayoutChanged() const
{
	if (!Projection.IsValid() || !Projection->GetGraph()) return false;

	int32 TrackedNodeCount = 0;
	for (const UEdGraphNode* NodeObject : Projection->GetGraph()->Nodes)
	{
		if (const USDQ_EditorGraphNode* Node = Cast<USDQ_EditorGraphNode>(NodeObject))
		{
			++TrackedNodeCount;
			const FNodeLayoutSnapshot* Cached = CachedNodeLayouts.Find(Node->ModelGuid);
			if (!Cached || Cached->PosX != Node->NodePosX || Cached->PosY != Node->NodePosY) return true;
		}
		else if (const UEdGraphNode_Comment* CommentNode = Cast<UEdGraphNode_Comment>(NodeObject))
		{
			if (!CommentNode->NodeGuid.IsValid()) continue;
			++TrackedNodeCount;
			const FNodeLayoutSnapshot* Cached = CachedNodeLayouts.Find(CommentNode->NodeGuid);
			if (!Cached || Cached->PosX != CommentNode->NodePosX || Cached->PosY != CommentNode->NodePosY ||
				Cached->Width != CommentNode->NodeWidth || Cached->Height != CommentNode->NodeHeight)
			{
				return true;
			}
		}
	}
	return TrackedNodeCount != CachedNodeLayouts.Num();
}

void FSDQ_AssetEditorToolkit::CacheNodeLayouts()
{
	CachedNodeLayouts = BuildNodeLayoutSnapshot();
}

void FSDQ_AssetEditorToolkit::RefreshValidation()
{
	if (!Projection.IsValid()) return;

	// Pending apply errors first, then projection / lint / runtime findings; identical findings are shown once.
	TArray<FSDQ_GraphValidationIssue> Issues;
	TSet<FString> Seen;
	auto AddUnique = [&Issues, &Seen](const FSDQ_GraphValidationIssue& Issue)
	{
		const FString Message = Issue.Message.ToString();
		if (Message.IsEmpty()) return;
		bool bAlreadySeen = false;
		Seen.Add(Message + Issue.NodeModelGuid.ToString(), &bAlreadySeen);
		if (!bAlreadySeen) Issues.Add(Issue);
	};
	for (const FSDQ_GraphValidationIssue& Issue : PendingApplyErrors) AddUnique(Issue);
	for (const FSDQ_GraphValidationIssue& Issue : Projection->BuildValidationIssues()) AddUnique(Issue);

	if (ValidationPanel.IsValid()) ValidationPanel->SetIssues(Issues);
	ApplyNodeErrorBubbles(Issues);
	if (FindPanel.IsValid()) FindPanel->Refresh();
	if (PreviewPanel.IsValid()) PreviewPanel->Refresh();
}

void FSDQ_AssetEditorToolkit::ApplyNodeErrorBubbles(const TArray<FSDQ_GraphValidationIssue>& Issues)
{
	USDQ_EditorGraph* Graph = Projection.IsValid() ? Projection->GetGraph() : nullptr;
	if (!Graph) return;

	TMap<FGuid, FString> NewBubbles;
	TMap<FGuid, int32> WorstSeverity;
	for (const FSDQ_GraphValidationIssue& Issue : Issues)
	{
		if (!Issue.NodeModelGuid.IsValid()) continue;
		FString& Text = NewBubbles.FindOrAdd(Issue.NodeModelGuid);
		if (!Text.IsEmpty()) Text += LINE_TERMINATOR;
		Text += Issue.Message.ToString();
		int32& Worst = WorstSeverity.FindOrAdd(Issue.NodeModelGuid, static_cast<int32>(EMessageSeverity::Info));
		Worst = FMath::Min(Worst, static_cast<int32>(Issue.Severity));
	}

	for (UEdGraphNode* NodeObject : Graph->Nodes)
	{
		USDQ_EditorGraphNode* Node = Cast<USDQ_EditorGraphNode>(NodeObject);
		if (!Node) continue;

		const FString* NewText = NewBubbles.Find(Node->ModelGuid);
		const FString* OldText = AppliedNodeBubbles.Find(Node->ModelGuid);
		const bool bChanged = (NewText ? *NewText : FString()) != (OldText ? *OldText : FString());
		if (!bChanged) continue;

		Node->bHasCompilerMessage = NewText != nullptr;
		Node->ErrorType = NewText ? WorstSeverity.FindRef(Node->ModelGuid) : static_cast<int32>(EMessageSeverity::Info);
		Node->ErrorMsg = NewText ? *NewText : FString();
		if (GraphEditor.IsValid()) GraphEditor->RefreshNode(*Node);
	}
	AppliedNodeBubbles = MoveTemp(NewBubbles);
}

bool FSDQ_AssetEditorToolkit::ApplyProjectionForSave()
{
	CancelDeferredProjection();

	TArray<FSDQ_GraphValidationIssue> Errors;
	auto AddSaveError = [&Errors](const FText& Msg)
	{
		FSDQ_GraphValidationIssue Issue;
		Issue.Severity = EMessageSeverity::Error;
		Issue.Message = Msg;
		Errors.Add(MoveTemp(Issue));
	};

	if (!Projection.IsValid() || !Projection->GetAsset())
	{
		AddSaveError(LOCTEXT("MissingProjection", "Unable to save: the graph projection or edited asset is no longer valid."));
	}
	else
	{
		const TMap<FGuid, FNodeLayoutSnapshot> CurrentLayouts = BuildNodeLayoutSnapshot();
		if (!AreNodeLayoutsCurrent(CurrentLayouts))
		{
			CachedNodeLayouts = CurrentLayouts;
			bNodePositionChangePending = false;
			bProjectionHasUnappliedChanges = true;
		}
		if (bProjectionHasUnappliedChanges)
		{
			const FScopedTransaction Transaction(LOCTEXT("ApplyProjectionForSaveTx", "Apply Narrative Graph Before Save"));
			if (Projection->ApplyToAsset(Errors))
			{
				bProjectionHasUnappliedChanges = false;
				bNodePositionChangePending = false;
				PendingApplyErrors.Reset();
			}
		}

		if (Errors.IsEmpty())
		{
			FDataValidationContext ValidationContext;
			const EDataValidationResult ValidationResult = Projection->GetAsset()->IsDataValid(ValidationContext);
			if (ValidationResult == EDataValidationResult::Invalid || ValidationContext.GetNumErrors() > 0)
			{
				TArray<FText> Warnings;
				TArray<FText> ValidationErrors;
				ValidationContext.SplitIssues(Warnings, ValidationErrors);
				for (const FText& Err : ValidationErrors) AddSaveError(Err);
				if (ValidationErrors.IsEmpty())
				{
					AddSaveError(LOCTEXT("RuntimeValidationFailed", "Unable to save: Runtime IsDataValid reported an invalid asset."));
				}
			}
		}
	}

	if (Errors.IsEmpty())
	{
		PendingApplyErrors.Reset();
		RefreshValidation();
		return true;
	}
	PendingApplyErrors = Errors;

	FString ErrorText;
	for (const FSDQ_GraphValidationIssue& Error : Errors)
	{
		if (!ErrorText.IsEmpty()) ErrorText += LINE_TERMINATOR;
		ErrorText += Error.Message.ToString();
	}
	FNotificationInfo Notification(FText::FromString(ErrorText.IsEmpty() ? TEXT("Unable to apply graph projection.") : ErrorText));
	Notification.ExpireDuration = 8.0f;
	Notification.bUseSuccessFailIcons = true;
	if (TSharedPtr<SNotificationItem> Item = FSlateNotificationManager::Get().AddNotification(Notification))
	{
		Item->SetCompletionState(SNotificationItem::CS_Fail);
	}
	RefreshValidation();
	return false;
}

TSharedRef<SDockTab> FSDQ_AssetEditorToolkit::SpawnGraphTab(const FSpawnTabArgs& Args)
{
	check(GraphEditor.IsValid());
	return SNew(SDockTab)
		.Label(LOCTEXT("GraphTabLabel", "Graph"))
		.TabRole(ETabRole::PanelTab)
		[
			GraphEditor.ToSharedRef()
		];
}

TSharedRef<SDockTab> FSDQ_AssetEditorToolkit::SpawnDetailsTab(const FSpawnTabArgs& Args)
{
	check(DetailsView.IsValid());
	return SNew(SDockTab)
		.Label(LOCTEXT("DetailsTabLabel", "Details"))
		.TabRole(ETabRole::PanelTab)
		[
			DetailsView.ToSharedRef()
		];
}

TSharedRef<SDockTab> FSDQ_AssetEditorToolkit::SpawnValidationTab(const FSpawnTabArgs& Args)
{
	check(ValidationPanel.IsValid());
	RefreshValidation();
	return SNew(SDockTab)
		.Label(LOCTEXT("ValidationTabLabel", "Validation"))
		.TabRole(ETabRole::PanelTab)
		[
			ValidationPanel.ToSharedRef()
		];
}

TSharedRef<SDockTab> FSDQ_AssetEditorToolkit::SpawnFindTab(const FSpawnTabArgs& Args)
{
	check(FindPanel.IsValid());
	return SNew(SDockTab)
		.Label(LOCTEXT("FindTabLabel", "Find"))
		.TabRole(ETabRole::PanelTab)
		[
			FindPanel.ToSharedRef()
		];
}

TSharedRef<SDockTab> FSDQ_AssetEditorToolkit::SpawnPreviewTab(const FSpawnTabArgs& Args)
{
	check(PreviewPanel.IsValid());
	return SNew(SDockTab)
		.Label(LOCTEXT("PreviewTabLabel", "Preview"))
		.TabRole(ETabRole::PanelTab)
		[
			PreviewPanel.ToSharedRef()
		];
}

void FSDQ_AssetEditorToolkit::BindCustomCommands()
{
	const FSDQ_GraphEditorCommands& Cmds = FSDQ_GraphEditorCommands::Get();

	// Mapped on both lists: toolbar buttons resolve through the toolkit list, shortcuts through the focused graph editor.
	auto Map = [this](const TSharedPtr<FUICommandInfo>& Command, const FExecuteAction& Execute)
	{
		ToolkitCommands->MapAction(Command, Execute);
		if (GraphCommands.IsValid()) GraphCommands->MapAction(Command, Execute);
	};

	Map(Cmds.AutoLayout, FExecuteAction::CreateSP(this, &FSDQ_AssetEditorToolkit::AutoLayoutNodes));
	Map(Cmds.FindInGraph, FExecuteAction::CreateSP(this, &FSDQ_AssetEditorToolkit::FocusFind));
	Map(Cmds.JumpToEntry, FExecuteAction::CreateSP(this, &FSDQ_AssetEditorToolkit::JumpToEntryNode));
	Map(Cmds.FrameAll, FExecuteAction::CreateSP(this, &FSDQ_AssetEditorToolkit::FrameAllNodes));
	Map(Cmds.ValidateNow, FExecuteAction::CreateSP(this, &FSDQ_AssetEditorToolkit::ValidateNow));
	Map(Cmds.StartPreview, FExecuteAction::CreateSP(this, &FSDQ_AssetEditorToolkit::StartPreview));
	Map(Cmds.CollapseAllNodes, FExecuteAction::CreateSP(this, &FSDQ_AssetEditorToolkit::SetAllNodesCollapsed, true));
	Map(Cmds.ExpandAllNodes, FExecuteAction::CreateSP(this, &FSDQ_AssetEditorToolkit::SetAllNodesCollapsed, false));
	Map(Cmds.ToggleNodeCollapse, FExecuteAction::CreateSP(this, &FSDQ_AssetEditorToolkit::ToggleSelectedNodesCollapsed));
}

USDQ_EditorGraphNode* FSDQ_AssetEditorToolkit::FindNodeByGuid(const FGuid& NodeModelGuid) const
{
	if (!NodeModelGuid.IsValid() || !Projection.IsValid() || !Projection->GetGraph()) return nullptr;
	for (UEdGraphNode* NodeObject : Projection->GetGraph()->Nodes)
	{
		if (USDQ_EditorGraphNode* Node = Cast<USDQ_EditorGraphNode>(NodeObject); Node && Node->ModelGuid == NodeModelGuid) return Node;
	}
	return nullptr;
}

UEdGraphNode* FSDQ_AssetEditorToolkit::FindAnyGraphNodeByGuid(const FGuid& NodeGuid) const
{
	if (!NodeGuid.IsValid() || !Projection.IsValid() || !Projection->GetGraph()) return nullptr;
	if (USDQ_EditorGraphNode* SDQNode = FindNodeByGuid(NodeGuid)) return SDQNode;
	for (UEdGraphNode* NodeObject : Projection->GetGraph()->Nodes)
	{
		if (NodeObject && NodeObject->NodeGuid == NodeGuid) return NodeObject;
	}
	return nullptr;
}

void FSDQ_AssetEditorToolkit::JumpToNodeByGuid(const FGuid& NodeModelGuid)
{
	UEdGraphNode* Node = FindAnyGraphNodeByGuid(NodeModelGuid);
	if (Node && GraphEditor.IsValid()) GraphEditor->JumpToNode(Node, false, true);
}

FGuid FSDQ_AssetEditorToolkit::GetSelectedNodeGuid() const
{
	if (!GraphEditor.IsValid()) return FGuid();
	for (UObject* SelectedObject : GraphEditor->GetSelectedNodes())
	{
		if (const USDQ_EditorGraphNode* Node = Cast<USDQ_EditorGraphNode>(SelectedObject)) return Node->ModelGuid;
	}
	return FGuid();
}

void FSDQ_AssetEditorToolkit::AutoLayoutNodes()
{
	if (!GraphEditor.IsValid() || !Projection.IsValid()) return;
	USDQ_EditorGraph* Graph = Projection->GetGraph();
	if (!Graph) return;

	// 2+ selected nodes: arrange only those; otherwise the whole graph.
	TArray<USDQ_EditorGraphNode*> Targets;
	for (UObject* SelectedObject : GraphEditor->GetSelectedNodes())
	{
		if (USDQ_EditorGraphNode* Node = Cast<USDQ_EditorGraphNode>(SelectedObject)) Targets.Add(Node);
	}
	if (Targets.Num() < 2)
	{
		Targets.Reset();
		for (UEdGraphNode* NodeObject : Graph->Nodes)
		{
			if (USDQ_EditorGraphNode* Node = Cast<USDQ_EditorGraphNode>(NodeObject)) Targets.Add(Node);
		}
	}
	if (Targets.IsEmpty()) return;

	const TSet<const USDQ_EditorGraphNode*> TargetSet(Targets);
	TArray<SDQ::GraphLayout::FNodeInput> Inputs;
	TArray<SDQ::GraphLayout::FEdgeInput> Edges;
	FVector2f Anchor(TNumericLimits<float>::Max(), TNumericLimits<float>::Max());

	for (const USDQ_EditorGraphNode* Node : Targets)
	{
		SDQ::GraphLayout::FNodeInput Input;
		Input.Id = Node->ModelGuid;
		Input.bIsRoot = Node->bDefaultEntry;
		FSlateRect Bounds;
		if (GraphEditor->GetBoundsForNode(Node, Bounds, 0.0f) && Bounds.Right - Bounds.Left > 1.0f && Bounds.Bottom - Bounds.Top > 1.0f)
		{
			Input.Size = FVector2f(Bounds.Right - Bounds.Left, Bounds.Bottom - Bounds.Top);
		}
		Inputs.Add(Input);
		Anchor.X = FMath::Min(Anchor.X, static_cast<float>(Node->NodePosX));
		Anchor.Y = FMath::Min(Anchor.Y, static_cast<float>(Node->NodePosY));

		int32 PinOrder = 0;
		for (const UEdGraphPin* Pin : Node->Pins)
		{
			if (!Pin || Pin->Direction != EGPD_Output) continue;
			for (const UEdGraphPin* Linked : Pin->LinkedTo)
			{
				const USDQ_EditorGraphNode* Target = Linked ? Cast<USDQ_EditorGraphNode>(Linked->GetOwningNode()) : nullptr;
				if (Target && TargetSet.Contains(Target)) Edges.Add({ Node->ModelGuid, Target->ModelGuid, PinOrder });
			}
			++PinOrder;
		}
	}

	const TMap<FGuid, FVector2f> Positions = SDQ::GraphLayout::Compute(Inputs, Edges);

	const FScopedTransaction Transaction(LOCTEXT("AutoLayout", "Auto Layout Nodes"));
	Graph->Modify();
	for (USDQ_EditorGraphNode* Node : Targets)
	{
		const FVector2f* Position = Positions.Find(Node->ModelGuid);
		if (!Position) continue;
		Node->Modify();
		Node->NodePosX = FMath::RoundToInt(Anchor.X + Position->X);
		Node->NodePosY = FMath::RoundToInt(Anchor.Y + Position->Y);
	}
	Graph->NotifyGraphChanged();
	GraphEditor->ZoomToFit(false);
}

void FSDQ_AssetEditorToolkit::FocusFind()
{
	if (TabManager.IsValid()) TabManager->TryInvokeTab(SDQAssetEditorTabs::Find);
	if (!FindPanel.IsValid()) return;
	FindPanel->Refresh();
	FindPanel->FocusSearchBox();
}

void FSDQ_AssetEditorToolkit::JumpToEntryNode()
{
	if (!Projection.IsValid() || !Projection->GetGraph()) return;
	for (UEdGraphNode* NodeObject : Projection->GetGraph()->Nodes)
	{
		if (const USDQ_EditorGraphNode* Node = Cast<USDQ_EditorGraphNode>(NodeObject); Node && Node->bDefaultEntry)
		{
			if (GraphEditor.IsValid()) GraphEditor->JumpToNode(Node, false, true);
			return;
		}
	}
}

void FSDQ_AssetEditorToolkit::FrameAllNodes()
{
	if (GraphEditor.IsValid()) GraphEditor->ZoomToFit(false);
}

void FSDQ_AssetEditorToolkit::ValidateNow()
{
	if (TabManager.IsValid()) TabManager->TryInvokeTab(SDQAssetEditorTabs::Validation);
	RefreshValidation();
}

void FSDQ_AssetEditorToolkit::StartPreview()
{
	if (TabManager.IsValid()) TabManager->TryInvokeTab(SDQAssetEditorTabs::Preview);
	if (PreviewPanel.IsValid()) PreviewPanel->Restart();
}

void FSDQ_AssetEditorToolkit::SetAllNodesCollapsed(bool bCollapsed)
{
	if (!Projection.IsValid() || !Projection->GetGraph()) return;
	USDQ_EditorGraph* Graph = Projection->GetGraph();

	const FScopedTransaction Transaction(bCollapsed ? LOCTEXT("CollapseAll", "Collapse All Nodes") : LOCTEXT("ExpandAll", "Expand All Nodes"));
	Graph->Modify();
	for (UEdGraphNode* NodeObject : Graph->Nodes)
	{
		USDQ_EditorGraphNode* Node = Cast<USDQ_EditorGraphNode>(NodeObject);
		if (!Node || Node->bEditorCollapsed == bCollapsed) continue;
		Node->Modify();
		Node->bEditorCollapsed = bCollapsed;
	}
	Graph->NotifyGraphChanged();
}

void FSDQ_AssetEditorToolkit::ToggleSelectedNodesCollapsed()
{
	if (!GraphEditor.IsValid() || !Projection.IsValid() || !Projection->GetGraph()) return;

	TArray<USDQ_EditorGraphNode*> Selected;
	for (UObject* SelectedObject : GraphEditor->GetSelectedNodes())
	{
		if (USDQ_EditorGraphNode* Node = Cast<USDQ_EditorGraphNode>(SelectedObject)) Selected.Add(Node);
	}
	if (Selected.IsEmpty()) return;

	const FScopedTransaction Transaction(LOCTEXT("ToggleCollapseSelected", "Toggle Node Collapse"));
	Projection->GetGraph()->Modify();
	for (USDQ_EditorGraphNode* Node : Selected)
	{
		Node->Modify();
		Node->bEditorCollapsed = !Node->bEditorCollapsed;
	}
	Projection->GetGraph()->NotifyGraphChanged();
}

FText FSDQ_AssetEditorToolkit::GetLanguageSwitcherLabel()
{
	const ESDQ_EditorLanguage Lang = FSDQ_EditorLoc::GetCurrentLanguage();
	if (Lang == ESDQ_EditorLanguage::English) return FText::FromString(TEXT("EN"));
	if (Lang == ESDQ_EditorLanguage::Chinese) return FText::FromString(TEXT("中文"));
	return FText::FromString(TEXT("Auto"));
}

FText FSDQ_AssetEditorToolkit::GetLanguageSwitcherTooltip()
{
	return SDQ_ED_TIP("Toolbar_Language", "Select editor display language");
}

TSharedRef<SWidget> FSDQ_AssetEditorToolkit::MakeLanguageMenuWidget()
{
	FMenuBuilder MenuBuilder(true, nullptr);

	MenuBuilder.AddMenuEntry(
		SDQ_ED_LOC("Toolbar_LangFollow", "Follow Unreal Editor"),
		SDQ_ED_TIP("Toolbar_LangFollow", "Follow current Unreal Editor culture setting"),
		FSlateIcon(),
		FUIAction(
			FExecuteAction::CreateLambda([]() { FSDQ_EditorLoc::SetLanguage(ESDQ_EditorLanguage::FollowEditor); }),
			FCanExecuteAction(),
			FIsActionChecked::CreateLambda([]() { return FSDQ_EditorLoc::GetCurrentLanguage() == ESDQ_EditorLanguage::FollowEditor; })
		),
		NAME_None,
		EUserInterfaceActionType::RadioButton
	);

	MenuBuilder.AddMenuEntry(
		SDQ_ED_LOC("Toolbar_LangEn", "English (英文)"),
		SDQ_ED_TIP("Toolbar_LangEn", "Force English display"),
		FSlateIcon(),
		FUIAction(
			FExecuteAction::CreateLambda([]() { FSDQ_EditorLoc::SetLanguage(ESDQ_EditorLanguage::English); }),
			FCanExecuteAction(),
			FIsActionChecked::CreateLambda([]() { return FSDQ_EditorLoc::GetCurrentLanguage() == ESDQ_EditorLanguage::English; })
		),
		NAME_None,
		EUserInterfaceActionType::RadioButton
	);

	MenuBuilder.AddMenuEntry(
		SDQ_ED_LOC("Toolbar_LangZh", "简体中文 (Chinese)"),
		SDQ_ED_TIP("Toolbar_LangZh", "Force Simplified Chinese display"),
		FSlateIcon(),
		FUIAction(
			FExecuteAction::CreateLambda([]() { FSDQ_EditorLoc::SetLanguage(ESDQ_EditorLanguage::Chinese); }),
			FCanExecuteAction(),
			FIsActionChecked::CreateLambda([]() { return FSDQ_EditorLoc::GetCurrentLanguage() == ESDQ_EditorLanguage::Chinese; })
		),
		NAME_None,
		EUserInterfaceActionType::RadioButton
	);

	return MenuBuilder.MakeWidget();
}

void FSDQ_AssetEditorToolkit::HandleLocalizationChanged()
{
	if (!Projection.IsValid() || !GraphEditor.IsValid()) return;

	// Refresh Slate widgets and pin labels ONLY: never call ReconstructNode / NotifyGraphChanged / ApplyToAsset / MarkPackageDirty.
	if (USDQ_EditorGraph* Graph = Projection->GetGraph())
	{
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			if (USDQ_EditorGraphNode* SDQNode = Cast<USDQ_EditorGraphNode>(Node))
			{
				SDQNode->RefreshLocalizedPinNames();
				GraphEditor->RefreshNode(*SDQNode);
			}
		}
	}

	if (DetailsView.IsValid()) DetailsView->ForceRefresh();

	RefreshValidation();
	RegenerateMenusAndToolbars();
}

#undef LOCTEXT_NAMESPACE
