// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class SButton;
class SCheckBox;
class SComboButton;
class STextBlock;
class SVerticalBox;
class USDQ_EditorGraph;
class USDQ_EditorGraphNode;
class UEdGraphPin;
enum class ECheckBoxState : uint8;

/**
 * Walks a dialogue inside the editor, directly on the (possibly unsaved) authoring graph.
 * Actions and conditions are only listed, never executed / evaluated: the editor has no game state.
 */
class SSDQ_DialoguePreview : public SCompoundWidget
{
public:
	DECLARE_DELEGATE_OneParam(FOnNodeVisited, const FGuid& /*NodeModelGuid*/);
	DECLARE_DELEGATE_RetVal(FGuid, FGetSelectedNode);

	SLATE_BEGIN_ARGS(SSDQ_DialoguePreview) {}
		SLATE_EVENT(FOnNodeVisited, OnNodeVisited)
		SLATE_EVENT(FGetSelectedNode, GetSelectedNode)
	SLATE_END_ARGS()

	virtual ~SSDQ_DialoguePreview() override;

	void Construct(const FArguments& InArgs, USDQ_EditorGraph* InGraph);

	/** Graph changed: prune deleted history entries, reset if current vanished, and redraw. */
	void Refresh();

	/** Start from the currently selected entry point (defaulting to the default entry node). */
	void Restart();

private:
	static constexpr int32 MaxHistorySteps = 200;

	enum class EEntryKind : uint8
	{
		Default,
		Random,
		Conditional,
		FallbackFirst
	};

	struct FEntryChoice
	{
		EEntryKind Kind = EEntryKind::Default;
		int32 EntryIndex = INDEX_NONE;
		FGuid NodeModelGuid;
		FName NodeID;
	};

	struct FStep
	{
		FGuid NodeModelGuid;
		bool bAutoSkipped = false;
	};

	USDQ_EditorGraphNode* FindNode(const FGuid& NodeModelGuid) const;
	USDQ_EditorGraphNode* FindDefaultEntry() const;
	USDQ_EditorGraphNode* ResolveSelectedEntry() const;
	USDQ_EditorGraphNode* ResolveTarget(const UEdGraphPin* OutputPin) const;
	TArray<FEntryChoice> CollectEntryChoices() const;
	FText FormatEntryChoice(const FEntryChoice& Choice) const;

	void StartAt(USDQ_EditorGraphNode* Node);
	void Visit(USDQ_EditorGraphNode* Node);
	void Choose(const FGuid& OptionGuid);
	void Continue();
	void GoBack();
	void StartFromSelected();
	void RebuildContent();
	void RefreshToolbarLocalization();
	void RefreshEntryPickerLabel();
	void HandleLanguageChanged();

	FReply OnRestartClicked();
	FReply OnStartFromSelectedClicked();
	FReply OnGoBackClicked();
	bool IsBackEnabled() const;
	ECheckBoxState GetFollowGraphCheckState() const;
	void OnFollowGraphCheckStateChanged(ECheckBoxState NewState);
	ECheckBoxState GetHideConditionalCheckState() const;
	void OnHideConditionalCheckStateChanged(ECheckBoxState NewState);
	FReply OnChooseOptionClicked(FGuid OptionGuid);
	FReply OnContinueClicked();
	TSharedRef<SWidget> BuildEntryMenuContent();
	void OnSelectEntryPoint(FEntryChoice Choice);

	TWeakObjectPtr<USDQ_EditorGraph> Graph;
	TSharedPtr<SVerticalBox> ContentBox;
	TSharedPtr<SButton> RestartButton;
	TSharedPtr<STextBlock> RestartLabel;
	TSharedPtr<SComboButton> EntryPickerButton;
	TSharedPtr<STextBlock> EntryPickerLabel;
	TSharedPtr<SButton> FromSelectedButton;
	TSharedPtr<STextBlock> FromSelectedLabel;
	TSharedPtr<SButton> BackButton;
	TSharedPtr<STextBlock> BackLabel;
	TSharedPtr<STextBlock> FollowLabel;
	TSharedPtr<SCheckBox> HideConditionalCheckBox;
	TSharedPtr<STextBlock> HideConditionalLabel;

	TArray<FStep> History;
	FGuid CurrentGuid;
	FGuid CycleNodeGuid;
	FGuid SelectedEntryGuid;
	EEntryKind SelectedEntryKind = EEntryKind::Default;
	int32 SelectedEntryIndex = INDEX_NONE;
	bool bEnded = false;
	bool bCycleDetected = false;
	bool bHistoryTruncated = false;
	bool bFollowGraph = true;
	bool bHideConditional = false;

	FOnNodeVisited OnNodeVisited;
	FGetSelectedNode GetSelectedNode;
	FDelegateHandle LocChangedHandle;
};
