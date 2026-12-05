#pragma once

#include "CoreMinimal.h"
#include "SGraphNode.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/SoftObjectPath.h"

class SBox;
class SImage;
class SVerticalBox;
class USDQ_EditorGraphNode;
class USDQ_NPCDefinition;
class UScriptStruct;
class UTexture2D;
class SWidget;
struct FSlateBrush;
enum class ECheckBoxState : uint8;

/** What a FInstancedStruct list on a node edits. Drives colours and the add-menu struct filter. */
enum class ESDQ_StructListKind : uint8
{
	Action,
	Condition,
	FailureCondition
};

/**
 * Re-resolves the target array on every call (never cache the raw pointer across widget callbacks:
 * option arrays can reallocate or be restored by undo while the widget is still alive).
 * Returns nullptr when the node / option no longer exists.
 */
using FSDQ_StructArrayGetter = TFunction<TArray<FInstancedStruct>*()>;

/**
 * Custom Slate visual node for SDQ Dialogue and Quest graph nodes.
 *
 * Layout: title bar (accent colour, avatar, ID, badges, collapse button) -> body cards. Every output pin
 * (Next / Option / Transition / Timeout) is embedded in the row it belongs to, so wires start next to the
 * text they represent. When zoomed out (or when the node is collapsed) the editable parts are hidden and a
 * compact read-only summary is shown; the pin slots always stay visible so wires never move.
 */
class SGraphNode_SDQ : public SGraphNode
{
public:
	SLATE_BEGIN_ARGS(SGraphNode_SDQ) {}
	SLATE_END_ARGS()

	virtual ~SGraphNode_SDQ() override;

	void Construct(const FArguments& InArgs, USDQ_EditorGraphNode* InNode);

	virtual void CreatePinWidgets() override;
	virtual void AddPin(const TSharedRef<SGraphPin>& PinToAdd) override;
	virtual void CreateBelowPinControls(TSharedPtr<SVerticalBox> MainBox) override;
	virtual TSharedRef<SWidget> CreateTitleWidget(TSharedPtr<SNodeTitle> NodeTitle) override;
	virtual TSharedRef<SWidget> CreateTitleRightWidget() override;
	virtual FSlateColor GetNodeBodyColor() const override;

	/** Short human-readable summary of an action / condition (shared by node chips, find results and the preview). */
	static FText GetStructDisplayName(const FInstancedStruct& Item);

	/** Releases cached reflected struct lists (called during editor style / module shutdown). */
	static void ClearStructCaches();

private:
	using FSectionKey = TPair<FGuid, FName>;

	struct FOwnedIconBrush
	{
		TWeakObjectPtr<UTexture2D> Texture;
		TSharedPtr<FSlateBrush> Brush;
	};

	/** Validated accessor for the backing SDQ graph node. */
	USDQ_EditorGraphNode* GetSDQNode() const;

	/** True when the node is collapsed by the user or the graph is zoomed out far enough. */
	bool IsCompact() const;

	// ---- Per-node icon & title caching (no global static FGCObject, no per-frame synchronous loading) ----
	void RefreshCachedTitleVisuals(USDQ_EditorGraphNode* Node);
	UTexture2D* ResolveNPCIconOnce(const USDQ_NPCDefinition* Def);
	const FSlateBrush* GetCachedAvatarBrush() const;
	int32 RegisterOwnedIconBrush(UTexture2D* Texture, const FVector2D& Size);
	const FSlateBrush* GetOwnedIconBrushOrFallback(int32 BrushIndex, ESDQ_StructListKind ListKind) const;
	FSlateColor GetOwnedIconTintOrFallback(int32 BrushIndex, FName FallbackTintKey) const;

	// ---- Shared building blocks ----
	TSharedRef<SWidget> MakePinSlot(FName PinName);
	TSharedRef<SWidget> MakeSectionToggle(const FSectionKey& SectionKey, const TSharedRef<SWidget>& ControlledContent);
	FReply OnSectionToggleClicked(FSectionKey SectionKey, TWeakPtr<SWidget> ControlledContentWeak, TWeakPtr<SImage> ChevronImageWeak);
	EVisibility GetFullVisibility() const;
	EVisibility GetCompactVisibility() const;

	// ---- Bodies ----
	TSharedRef<SWidget> CreateDialogueBodyWidget(USDQ_EditorGraphNode* Node);
	TSharedRef<SWidget> CreateDialogueOptionRow(USDQ_EditorGraphNode* Node, int32 OptionIndex);
	TSharedRef<SWidget> CreateQuestBodyWidget(USDQ_EditorGraphNode* Node);
	TSharedRef<SWidget> CreateQuestTransitionRow(USDQ_EditorGraphNode* Node, int32 TransitionIndex);

	TSharedRef<SWidget> CreateInstancedStructListWidget(
		const FText& HeaderTitle,
		FSDQ_StructArrayGetter ArrayGetter,
		ESDQ_StructListKind ListKind,
		const FText& AddButtonText,
		FName SectionId
	);

	FReply OnAddStructButtonClicked(FSDQ_StructArrayGetter ArrayGetter, ESDQ_StructListKind ListKind, FSectionKey SectionKey);
	void OnSelectStructType(FSDQ_StructArrayGetter ArrayGetter, TWeakObjectPtr<UScriptStruct> SelectedStructWeak, FSectionKey SectionKey);
	FReply OnRemoveStructItemClicked(FSDQ_StructArrayGetter ArrayGetter, int32 Index);

	FReply OnToggleNodeCollapsed();
	FReply OnAddOptionClicked();
	FReply OnRemoveOptionClicked(FGuid OptionGuid);
	FReply OnAddTransitionClicked();
	FReply OnRemoveTransitionClicked(FGuid TransitionGuid);

	void OnDialogueTextCommitted(const FText& NewText, ETextCommit::Type CommitInfo);
	void OnOptionTextCommitted(const FText& NewText, ETextCommit::Type CommitInfo, FGuid OptionGuid);
	void OnOptionLockedReasonCommitted(const FText& NewText, ETextCommit::Type CommitInfo, FGuid OptionGuid);
	void OnOptionTrackReadToggled(ECheckBoxState NewState, FGuid OptionGuid);
	void OnDirectiveTextCommitted(const FText& NewText, ETextCommit::Type CommitInfo);
	void OnAutoSkipToggled(ECheckBoxState NewState);
	void OnTimeLimitValueCommitted(float NewValue, ETextCommit::Type CommitInfo);

	/** Common tail of in-place data edits: rebuild this node widget and notify the graph node change. */
	void CommitNodeEdit();

	static const FSlateBrush* GetListKindFallbackIcon(ESDQ_StructListKind ListKind);
	static TArray<UScriptStruct*> GetAvailableActionStructs();
	static TArray<UScriptStruct*> GetAvailableConditionStructs();

	/** Output-pin placeholders registered while the body is built; CreatePinWidgets fills them via AddPin. */
	TMap<FName, TSharedPtr<SBox>> OutputPinSlots;
	TSharedPtr<SWidget> BuiltBody;

	/** Per-instance brushes owned by this widget (weakly tracking UTexture2D so assets stay deletable/GC-able). */
	TArray<FOwnedIconBrush> OwnedIconBrushes;
	TWeakObjectPtr<UTexture2D> CachedAvatarTexture;
	TSharedPtr<FSlateBrush> CachedAvatarBrush;
	FName CachedFallbackAvatarBrushKey = TEXT("SDQ.Icon.NPC");
	TSet<FSoftObjectPath> FailedIconPaths;
	FText CachedSubtitleText;
};
