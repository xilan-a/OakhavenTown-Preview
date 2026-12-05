// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Framework/EGA_SandboxArenaManager.h"
#include "Widgets/SCompoundWidget.h"

class AEGA_ProvingGroundsCharacter;
class AEGA_ProvingGroundsPlayerController;
class AEGA_TavernNPCCharacter;
class SBorder;
class SBox;
class SCheckBox;
class SEditableTextBox;
class SProgressBar;
class STextBlock;
class SVerticalBox;
struct FEGA_EpisodicMemorySlot;

/**
 * Pure C++ Slate Brain X-Ray Inspector, 3-Mode LLM Backend Switcher & Experiment Console Overlay
 * mounted onto `GEngine->GameViewport` by `AEGA_ProvingGroundsPlayerController`.
 * Visual language is shared through `FEGA_UIStyle` (glass panels, cards, pills, semantic palette).
 *
 * Layout:
 * 1. **Top Bar** (single row): brand, segmented 3-mode backend selector (`Colab/本地` / `离线仿真` / `AGY CLI`),
 *    backend KV/queue pill, endpoint health pill, ellipsized active model summary, and toggles
 *    (`连接设置` drawer, cursor mode `Tab`, side panels `F10`).
 *    **Connection Drawer** (collapsed by default): endpoint presets, `ApiBaseUrl`, `ModelName`, masked in-memory
 *    `TransientApiKey`, S1 timeout/mode, AllowEmptyKey / JsonSchema / Master engine switches, probe/apply/save.
 * 2. **Left Experiment Console**: player identity/evidence/world clock rows, `F1..F7` experiment rows,
 *    quick NPC focus chips (highlighting the inspected NPC) and `GoodSample (F8)` / `BadSample (F9)`.
 * 3. **Bottom Dialogue Bar**: NPC banner with emotion/leak/gesture pills, streaming speech box,
 *    6 quick test utterance chips, char-counted input, `发送` and `结束对话 (Esc)`.
 * 4. **Right Brain X-Ray Panel**: NPC header card (StateTree state chip, ActionPlan + queue depth, TTFT/Total),
 *    inner monologue (subtext + think trace), S1 vs S2 metrics, 4-track embodiment rows, sovereignty verdict log,
 *    non-empty episodic memory slots, pending inbox / tomorrow goal and subject relations (Fear / Respect / Disgust).
 */
class EMBODIEDGAMEAGENTLEVEL_API SEGA_BrainInspectorOverlay : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SEGA_BrainInspectorOverlay) {}
		SLATE_ARGUMENT(TWeakObjectPtr<AEGA_ProvingGroundsPlayerController>, OwningController)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	/** Moves Slate keyboard focus directly into the bottom dialogue `SEditableTextBox`. */
	void FocusChatInputBox();

	/** Returns true while the player is actively typing inside any `SEditableTextBox` on this overlay. */
	bool HasChatInputKeyboardFocus() const;

	/** Pre-populates the bottom dialogue input text box and updates the `0/72` counter. */
	void SetChatInputText(const FString& InText);

	/** Toggles side X-Ray & Experiment panels so the user can inspect full-screen 3D visuals when desired. */
	void SetSidePanelsCollapsed(bool bCollapsed);
	bool AreSidePanelsCollapsed() const { return bSidePanelsCollapsed; }

	/** Expands/collapses the connection settings drawer under the top bar. */
	void SetConnectionDrawerExpanded(bool bExpanded);
	bool IsConnectionDrawerExpanded() const { return bConnectionDrawerExpanded; }

	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnPreviewKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;
	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

private:
	/** Pre-built widgets for one episodic memory slot row (collapsed while the slot is empty). */
	struct FMemorySlotRowWidgets
	{
		TSharedPtr<SWidget> Row;
		TSharedPtr<SBorder> SourcePillBorder;
		TSharedPtr<STextBlock> SourcePillText;
		TSharedPtr<STextBlock> IndexText;
		TSharedPtr<STextBlock> SubjectText;
		TSharedPtr<STextBlock> RetentionText;
		TSharedPtr<STextBlock> SummaryText;
	};

	TSharedRef<SWidget> BuildTopControlRibbon();
	TSharedRef<SWidget> BuildConnectionDrawer();
	TSharedRef<SWidget> BuildLeftExperimentConsole();
	TSharedRef<SWidget> BuildRightBrainXRayPanel();
	TSharedRef<SWidget> BuildBottomDialogueBar();

	void RefreshLiveInspectorState(double CurrentTimeSeconds);

	FReply HandleSelectBackendMode(EEGA_ShowcaseBackendMode Mode);
	FReply HandleApplyColabPreset();
	FReply HandleApplyEndpointPreset(FString PresetUrl, FString PresetModel);
	FReply HandleApplyConnectionFields();
	FReply HandleSaveDefaultSettingsClicked();
	FReply HandleProbeEndpointHealthClicked();
	FReply HandleCycleSystem1ModeClicked();
	FReply HandleToggleCursorModeClicked();
	FReply HandleToggleConnectionDrawerClicked();
	void HandleConnectionFieldCommitted(const FText& Text, ETextCommit::Type CommitMethod);
	void HandleAllowEmptyApiKeyCheckChanged(ECheckBoxState NewState);
	void HandleMasterEngineCheckChanged(ECheckBoxState NewState);
	void HandleStructuredSchemaCheckChanged(ECheckBoxState NewState);

	void ReadConnectionFieldsFromUI(
		FString& OutUrl,
		FString& OutModel,
		FString& OutKey,
		bool& bOutAllowEmptyKey,
		float& OutSystem1TimeoutMs) const;

	void HandlePlayerInputChanged(const FText& NewText);
	void HandlePlayerInputCommitted(const FText& Text, ETextCommit::Type CommitMethod);
	FReply HandleSendClicked();
	FReply HandleEndSessionClicked();
	FReply HandleQuickUtteranceClicked(int32 QuickIndex);

	void EnsureEpisodicSlotWidgetsInitialized();
	AEGA_SandboxArenaManager* ResolveArenaManager() const;
	AEGA_ProvingGroundsCharacter* ResolvePlayerCharacter() const;
	AEGA_TavernNPCCharacter* ResolveInspectedNPC() const;
	AEGA_TavernNPCCharacter* ResolveZoneNPCByRoleIndex(int32 RoleIndex) const;

private:
	TWeakObjectPtr<AEGA_ProvingGroundsPlayerController> OwningPC;
	bool bSidePanelsCollapsed = false;
	bool bConnectionDrawerExpanded = false;
	double LastUIModelRefreshSeconds = -10.0;
	double LastMemorySQLiteRefreshSeconds = -10.0;
	FName LastMemorySQLiteNPCId = NAME_None;
	FName LastMemorySQLiteSubjectKey = NAME_None;
	FString CachedImpressionSummary80;
	int32 CachedConsecutiveRepeatCount = 0;
	double CachedIgnoreUntilWorldSeconds = 0.0;
	FString LastSyncedApiBaseUrl;
	FString LastSyncedModelName;
	FString LastActiveModeSummary;
	int32 CachedInspectedRoleIndex = INDEX_NONE;
	TWeakObjectPtr<AEGA_TavernNPCCharacter> CachedInspectedRoleNPC;

	// Top bar widgets
	TSharedPtr<SBorder> BackendStatusPillBorder;
	TSharedPtr<STextBlock> BackendStatusPillText;
	TSharedPtr<SBorder> EndpointHealthPillBorder;
	TSharedPtr<STextBlock> EndpointHealthPillText;
	TSharedPtr<STextBlock> ActiveModeSummaryText;
	TSharedPtr<STextBlock> CursorTogglePillText;
	TSharedPtr<STextBlock> SidePanelsToggleButtonText;
	TSharedPtr<STextBlock> ConnectionDrawerToggleText;

	// Connection drawer widgets
	TSharedPtr<SBox> ConnectionDrawerContainer;
	TSharedPtr<STextBlock> System1ModeButtonText;
	TSharedPtr<SEditableTextBox> ApiBaseUrlTextBox;
	TSharedPtr<SEditableTextBox> ModelNameTextBox;
	TSharedPtr<SEditableTextBox> TransientApiKeyTextBox;
	TSharedPtr<SEditableTextBox> System1TimeoutMsTextBox;
	TSharedPtr<SCheckBox> AllowEmptyApiKeyCheckBox;
	TSharedPtr<SCheckBox> StructuredSchemaCheckBox;
	TSharedPtr<SCheckBox> MasterEngineCheckBox;

	// Collapsible side containers
	TSharedPtr<SBox> LeftConsoleContainer;
	TSharedPtr<SBox> RightXRayContainer;

	// Left Experiment Console widgets
	TSharedPtr<STextBlock> PlayerIdentityBadgeText;
	TSharedPtr<STextBlock> PlayerEvidenceBadgeText;
	TSharedPtr<STextBlock> WorldClockBadgeText;
	TSharedPtr<STextBlock> CursorModeHintText;

	// Bottom Dialogue Bar widgets
	TSharedPtr<STextBlock> SelectedNPCTitleText;
	TSharedPtr<STextBlock> SelectedNPCMetaText;
	TSharedPtr<SBorder> EarlyEmotionPillBorder;
	TSharedPtr<STextBlock> EarlyEmotionPillText;
	TSharedPtr<SBorder> EarlyMicroLeakPillBorder;
	TSharedPtr<STextBlock> EarlyMicroLeakPillText;
	TSharedPtr<STextBlock> EarlyGesturePillText;
	TSharedPtr<STextBlock> StreamingSpeechBodyText;
	TSharedPtr<SEditableTextBox> PlayerChatInputBox;
	TSharedPtr<STextBlock> InputCharCounterText;

	// Right Brain X-Ray Panel: header card
	TSharedPtr<STextBlock> XRayNPCNameText;
	TSharedPtr<STextBlock> XRayLODText;
	TSharedPtr<STextBlock> XRayRoleMetaText;
	TSharedPtr<SBorder> XRayStateChipBorder;
	TSharedPtr<STextBlock> XRayStateChipText;
	TSharedPtr<STextBlock> XRayActionPlanText;
	TSharedPtr<STextBlock> XRayLatencyText;

	// Right Brain X-Ray Panel: inner monologue
	TSharedPtr<STextBlock> SubtextBadgeText;
	TSharedPtr<STextBlock> SubtextLengthHintText;
	TSharedPtr<STextBlock> ThinkTraceBodyText;

	// Right Brain X-Ray Panel: S1 vs S2
	TSharedPtr<STextBlock> System1SourceText;
	TSharedPtr<STextBlock> System1LatencyText;
	TSharedPtr<STextBlock> System1DetailText;
	TSharedPtr<STextBlock> System2SourceText;
	TSharedPtr<STextBlock> System2HealthText;
	TSharedPtr<STextBlock> System2DetailText;

	// Right Brain X-Ray Panel: embodiment tracks
	TSharedPtr<SProgressBar> LeakAlphaBar;
	TSharedPtr<STextBlock> LeakAlphaValueText;
	TSharedPtr<SProgressBar> EyeGazeBar;
	TSharedPtr<STextBlock> EyeGazeStatusText;
	TSharedPtr<SProgressBar> VisemeJawOpenBar;
	TSharedPtr<STextBlock> VisemeJawValueText;
	TSharedPtr<SProgressBar> GestureWeightBar;
	TSharedPtr<STextBlock> GestureWeightValueText;

	// Right Brain X-Ray Panel: sovereignty gate
	TSharedPtr<STextBlock> SovereigntyPendingText;
	TSharedPtr<STextBlock> SovereigntyJailbreakText;
	TSharedPtr<STextBlock> SovereigntyVerdictLogText;

	// Right Brain X-Ray Panel: episodic memory
	TSharedPtr<STextBlock> MemoryUsageSummaryText;
	TSharedPtr<STextBlock> MemoryEmptyHintText;
	TSharedPtr<SVerticalBox> EpisodicSlotsListBox;
	TArray<FMemorySlotRowWidgets> EpisodicSlotRows;

	// Right Brain X-Ray Panel: inbox / tomorrow goal
	TSharedPtr<STextBlock> PendingInboxSummaryText;
	TSharedPtr<STextBlock> TomorrowGoalText;
	TSharedPtr<STextBlock> InboxPreviewText;

	// Right Brain X-Ray Panel: subject relations
	TSharedPtr<STextBlock> RelationSubjectHintText;
	TSharedPtr<STextBlock> RelationIgnoredText;
	TSharedPtr<STextBlock> SubjectImpressionBodyText;
	TSharedPtr<STextBlock> RelationRepeatText;
	TSharedPtr<SProgressBar> FearScoreBar;
	TSharedPtr<STextBlock> FearScoreValueText;
	TSharedPtr<SProgressBar> RespectScoreBar;
	TSharedPtr<STextBlock> RespectScoreValueText;
	TSharedPtr<SProgressBar> DisgustScoreBar;
	TSharedPtr<STextBlock> DisgustScoreValueText;
};
