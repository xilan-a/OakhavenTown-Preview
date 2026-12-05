#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Logging/TokenizedMessage.h"
#include "UObject/StrongObjectPtr.h"

class USDQ_EditorGraph;
class USDQ_EditorGraphNode;

/** One validation finding. NodeModelGuid is set when the finding can be attributed to a single graph node. */
struct FSDQ_GraphValidationIssue
{
	EMessageSeverity::Type Severity = EMessageSeverity::Error;
	FText Message;
	FGuid NodeModelGuid;
};

/**
 * Editor-only bridge between current Runtime data assets and graph tooling.
 * The authoring graph remains transient; only projection- and Runtime-valid candidates
 * are committed atomically to the edited asset.
 */
class FSDQ_EditorGraphProjection final
{
public:
	explicit FSDQ_EditorGraphProjection(UObject* InAsset);

	USDQ_EditorGraph* GetGraph() const;
	UObject* GetAsset() const;
	bool ApplyToAsset(TArray<FText>& OutErrors);
	bool ApplyToAsset(TArray<FSDQ_GraphValidationIssue>& OutIssues);
	bool ValidateProjection(TArray<FText>& OutErrors) const;
	bool ValidateProjection(TArray<FSDQ_GraphValidationIssue>& OutIssues) const;
	TArray<FText> BuildValidationMessages() const;

	/** Projection errors + authoring lint (reachability, empty texts, ignored Next...) + runtime IsDataValid findings. */
	TArray<FSDQ_GraphValidationIssue> BuildValidationIssues() const;
	FText BuildValidationText() const;
	void AutoAssignQuestStageTags();

	/** Re-synchronizes initial asset identity sets after Undo/Redo without mutating or dirtying the asset. */
	void SyncInitialStateFromAsset();

#if WITH_DEV_AUTOMATION_TESTS
	friend class FSDQ_AutoAssignQuestStageTagsIdentifierUpdateTest;
#endif

private:
	void BuildDialogueProjection();
	void BuildQuestProjection();
	void BuildDialogueLinks();
	void BuildQuestLinks();
	TArray<USDQ_EditorGraphNode*> GetModelNodes() const;

	TWeakObjectPtr<UObject> Asset;
	TStrongObjectPtr<USDQ_EditorGraph> Graph;
	TSet<FGuid> InitialModelGuids;
	TSet<FName> InitialDialogueNodeIDs;
	TSet<FGameplayTag> InitialQuestStageTags;
};
