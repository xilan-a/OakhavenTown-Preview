#pragma once

#include "Containers/Ticker.h"
#include "EditorUndoClient.h"
#include "Toolkits/AssetEditorToolkit.h"
#include "Types/SlateEnums.h"
#include "Workbench/SDQ_EditorGraphProjection.h"

class IDetailsView;
class SDockTab;
class SGraphEditor;
class SSDQ_DialoguePreview;
class SSDQ_FindPanel;
class SSDQ_ValidationPanel;
class STextBlock;
class UEdGraphNode;
class USDQ_EditorGraphNode;
struct FEdGraphEditAction;
struct FGeometry;
struct FPropertyAndParent;
struct FPropertyChangedEvent;

class FSDQ_AssetEditorToolkit final : public FAssetEditorToolkit, public FSelfRegisteringEditorUndoClient
{
public:
	virtual ~FSDQ_AssetEditorToolkit() override;

	// FEditorUndoClient
	virtual void PostUndo(bool bSuccess) override;
	virtual void PostRedo(bool bSuccess) override { PostUndo(bSuccess); }

	void Init(const EToolkitMode::Type Mode, const TSharedPtr<IToolkitHost>& InitToolkitHost, UObject* InAsset);

	virtual FName GetToolkitFName() const override;
	virtual FText GetBaseToolkitName() const override;
	virtual FString GetWorldCentricTabPrefix() const override;
	virtual FLinearColor GetWorldCentricTabColorScale() const override;
	virtual void RegisterTabSpawners(const TSharedRef<FTabManager>& InTabManager) override;
	virtual void UnregisterTabSpawners(const TSharedRef<FTabManager>& InTabManager) override;
	virtual void SaveAsset_Execute() override;
	virtual void SaveAssetAs_Execute() override;
	virtual bool OnRequestClose(EAssetEditorCloseReason InCloseReason) override;

	static TArray<FName> GetActiveEditorNodeIDsForAsset(const class USDQ_DialogueAsset* DialogueAsset);
	static FName GetToolMenuOwner();
	static FName GetToolbarMenuName();
	static void RegisterToolbarMenus();
	static void UnregisterToolbarMenus();

private:
	struct FNodeLayoutSnapshot
	{
		int32 PosX = 0;
		int32 PosY = 0;
		int32 Width = 0;
		int32 Height = 0;

		bool operator==(const FNodeLayoutSnapshot& Other) const
		{
			return PosX == Other.PosX && PosY == Other.PosY && Width == Other.Width && Height == Other.Height;
		}

		bool operator!=(const FNodeLayoutSnapshot& Other) const { return !(*this == Other); }
	};

	static TArray<TWeakPtr<FSDQ_AssetEditorToolkit>> ActiveToolkits;
	static bool bToolbarMenusRegistered;

	static TSharedRef<SWidget> MakeLanguageMenuWidget();
	static FText GetLanguageSwitcherLabel();
	static FText GetLanguageSwitcherTooltip();

	void CreateInternalWidgets(UObject* InAsset);
	void BindGraphCommands();
	void DeleteSelectedNodes();
	bool CanDeleteSelectedNodes() const;
	void OnCreateComment();
	bool CanCreateComment() const;
	void CopySelectedNodes();
	bool CanCopySelectedNodes() const;
	void CutSelectedNodes();
	bool CanCutSelectedNodes() const;
	void PasteNodes();
	void PasteNodesHere(const FVector2f& Location);
	void PasteNodesFromText(const FString& ExportedText, const FVector2f& Location, const FText& TransactionLabel);
	bool CanPasteNodes() const;
	void DuplicateSelectedNodes();
	bool CanDuplicateSelectedNodes() const;
	void SelectAllNodes();
	void OnNodeTitleCommitted(const FText& NewText, ETextCommit::Type CommitInfo, UEdGraphNode* NodeBeingChanged);
	void HandleSelectionChanged(const TSet<UObject*>& NewSelection);
	void HandleGraphChanged(const FEdGraphEditAction& Action);
	void HandleGraphTick(const FGeometry& AllottedGeometry, double CurrentTime, float DeltaTime);
	void HandleDetailsChanged(const FPropertyChangedEvent& PropertyChangedEvent);
	bool IsPropertyVisible(const FPropertyAndParent& PropertyAndParent) const;
	bool IsPropertyReadOnly(const FPropertyAndParent& PropertyAndParent) const;
	TMap<FGuid, FNodeLayoutSnapshot> BuildNodeLayoutSnapshot() const;
	bool AreNodeLayoutsCurrent(const TMap<FGuid, FNodeLayoutSnapshot>& CurrentLayouts) const;
	bool HasAnyNodeLayoutChanged() const;
	void CacheNodeLayouts();
	void ScheduleDeferredProjection();
	void CancelDeferredProjection();
	bool FlushDeferredProjection(float DeltaTime);
	bool CommitPendingProjection(const FText& TransactionLabel);
	void RefreshValidation();
	bool ApplyProjectionForSave();
	TSharedRef<SDockTab> SpawnGraphTab(const FSpawnTabArgs& Args);
	TSharedRef<SDockTab> SpawnDetailsTab(const FSpawnTabArgs& Args);
	TSharedRef<SDockTab> SpawnValidationTab(const FSpawnTabArgs& Args);
	TSharedRef<SDockTab> SpawnFindTab(const FSpawnTabArgs& Args);
	TSharedRef<SDockTab> SpawnPreviewTab(const FSpawnTabArgs& Args);

	// Custom toolbar / shortcut commands
	void BindCustomCommands();
	void AutoLayoutNodes();
	void FocusFind();
	void JumpToEntryNode();
	void FrameAllNodes();
	void ValidateNow();
	void StartPreview();
	void SetAllNodesCollapsed(bool bCollapsed);
	void ToggleSelectedNodesCollapsed();
	void JumpToNodeByGuid(const FGuid& NodeModelGuid);
	FGuid GetSelectedNodeGuid() const;
	class USDQ_EditorGraphNode* FindNodeByGuid(const FGuid& NodeModelGuid) const;
	UEdGraphNode* FindAnyGraphNodeByGuid(const FGuid& NodeGuid) const;
	void ApplyNodeErrorBubbles(const TArray<FSDQ_GraphValidationIssue>& Issues);
	void HandleLocalizationChanged();

	TSharedPtr<FSDQ_EditorGraphProjection> Projection;
	TSharedPtr<SGraphEditor> GraphEditor;
	TSharedPtr<FUICommandList> GraphCommands;
	TSharedPtr<IDetailsView> DetailsView;
	TSharedPtr<SSDQ_ValidationPanel> ValidationPanel;
	TSharedPtr<SSDQ_FindPanel> FindPanel;
	TSharedPtr<SSDQ_DialoguePreview> PreviewPanel;
	/** Last error-bubble text applied per node, so only changed nodes are refreshed. */
	TMap<FGuid, FString> AppliedNodeBubbles;
	FDelegateHandle GraphChangedHandle;
	FDelegateHandle DetailsChangedHandle;
	FDelegateHandle LocChangedHandle;
	FTSTicker::FDelegateHandle DeferredProjectionHandle;
	TArray<FSDQ_GraphValidationIssue> PendingApplyErrors;
	TMap<FGuid, FNodeLayoutSnapshot> CachedNodeLayouts;
	double LastNodePositionChangeTime = 0.0;
	bool bNodePositionChangePending = false;
	bool bDeferredProjectionPending = false;
	bool bSuppressGraphChangedProjection = false;
	bool bProjectionHasUnappliedChanges = false;
};
