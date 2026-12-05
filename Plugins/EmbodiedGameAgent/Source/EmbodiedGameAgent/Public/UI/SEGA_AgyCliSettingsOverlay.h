// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Modules/EGA_AgyCliBackendModule.h"
#include "Widgets/SCompoundWidget.h"

class SButton;
class SCheckBox;
class SEditableTextBox;
class STextBlock;
class SWidget;
class SWidgetSwitcher;
class SWrapBox;
class UEGA_InferencePoolSubsystem;

template <typename NumericType>
class SSpinBox;

DECLARE_DELEGATE(FEGA_OnAgySettingsOverlayClosed);
DECLARE_DELEGATE_RetVal_ThreeParams(
	bool,
	FEGA_OnLLMLaunchConfigApplied,
	const FEGA_PlayerLLMBackendPreferences& /*Preferences*/,
	const FString& /*TransientApiKey*/,
	FString& /*OutFeedbackMessage*/);
DECLARE_DELEGATE_RetVal(UEGA_AgyCliBackendModule*, FEGA_OnEnsureAgyBackendForAction);

/**
 * Unified pure C++ Slate PIE Startup & Runtime 4-Mode LLM Backend Config, Parameter & Ping Overlay.
 *
 * Modes:
 *  1) 无 LLM (离线仿真 / Offline ScenarioSim)
 *  2) 本地 agy cli (常驻 `agy acp --stdio` 或 `--print`，动态模型与思考强度)
 *  3) 远端 Colab (OpenAI 兼容 + System 1 模式 + 温度/Tokens/超时)
 *  4) APIKey (商用/自建 OpenAI 兼容，密码掩码瞬态内存绑定，严禁落盘)
 */
class EMBODIEDGAMEAGENT_API SEGA_AgyCliSettingsOverlay : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SEGA_AgyCliSettingsOverlay)
		: _IsStartupLaunchMode(false)
		, _CanModifyServerBackend(true)
	{}
		SLATE_ARGUMENT(TWeakObjectPtr<UEGA_AgyCliBackendModule>, BackendModule)
		SLATE_ARGUMENT(TWeakObjectPtr<UEGA_InferencePoolSubsystem>, InferencePool)
		SLATE_ARGUMENT(TOptional<FEGA_PlayerLLMBackendPreferences>, InitialPreferences)
		SLATE_ARGUMENT(bool, IsStartupLaunchMode)
		SLATE_ARGUMENT(bool, CanModifyServerBackend)
		SLATE_ARGUMENT(FString, ActiveBackendSummary)
		SLATE_EVENT(FEGA_OnLLMLaunchConfigApplied, OnApplyConfiguration)
		SLATE_EVENT(FEGA_OnEnsureAgyBackendForAction, OnEnsureAgyBackend)
		SLATE_EVENT(FEGA_OnAgySettingsOverlayClosed, OnRequestClose)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

	/** Programmatically selects one of the 4 backend modes and updates the active switcher tab. */
	void SelectLaunchMode(EEGA_LLMBackendLaunchMode NewMode);

	/** Returns the currently selected 4-mode enum in the overlay. */
	EEGA_LLMBackendLaunchMode GetSelectedLaunchMode() const { return Prefs.SelectedMode; }

	/** Returns a non-secret snapshot of the current UI preference values. */
	const FEGA_PlayerLLMBackendPreferences& GetCurrentPreferencesSnapshot() const { return Prefs; }

	/** Returns whether the overlay was launched as the PIE startup gate. */
	bool IsStartupLaunchMode() const { return bIsStartupLaunchMode; }

	/** Returns the latest rendered Ping status summary string. */
	const FString& GetLastPingStatusText() const { return LastPingSummary; }

private:
	TSharedRef<SWidget> BuildModeTabBar();
	TSharedRef<SWidget> BuildMode0OfflinePanel();
	TSharedRef<SWidget> BuildMode1AgyCliPanel();
	TSharedRef<SWidget> BuildMode2ColabPanel();
	TSharedRef<SWidget> BuildMode3ApiKeyPanel();

	void PullLatestEditableFieldsIntoPrefs();
	void RefreshModeTabVisuals();
	void RefreshFromBackend(bool bForceRebuildCatalog);
	void RefreshEnvVarIndicator();
	void RebuildAgyModelChips(const TArray<FEGA_AgyCliModelOption>& Models);
	void RebuildAgyEffortChips(const TArray<FString>& EffortLevels);
	void RebuildColabSystem1Chips();
	void RebuildCloudDiscoveredModelChips(bool bForColabTab, const TArray<FString>& ModelIds);
	void SetPingBanner(const FString& InMessage, const FLinearColor& InColor);
	void SetFeedbackBanner(const FString& InMessage, const FLinearColor& InColor);

	FReply HandleSelectModeTab(EEGA_LLMBackendLaunchMode TargetMode);
	FReply HandleSelectAgyModelChip(FString ModelId);
	FReply HandleSelectAgyEffortChip(FString EffortId);
	FReply HandleSelectColabSystem1Chip(EEGA_System1BackendMode NewMode);
	FReply HandleSelectDiscoveredCloudModel(bool bForColabTab, FString ModelId);
	FReply HandleToggleShowApiKeyClicked();
	FReply HandlePingClicked();
	FReply HandleApplyAndSaveClicked();
	FReply HandleWarmupClicked();
	FReply HandleRefreshAccountClicked();
	FReply HandleCleanupClicked();
	FReply HandleOpenPromptLogsClicked();
	FReply HandleCloseClicked();

	void HandleAgyModelTextCommitted(const FText& NewText, ETextCommit::Type CommitType);
	void HandlePersistentAcpCheckChanged(ECheckBoxState NewState);

private:
	TWeakObjectPtr<UEGA_AgyCliBackendModule> BackendWeak;
	TWeakObjectPtr<UEGA_InferencePoolSubsystem> InferencePoolWeak;
	FEGA_OnLLMLaunchConfigApplied OnApplyConfiguration;
	FEGA_OnEnsureAgyBackendForAction OnEnsureAgyBackend;
	FEGA_OnAgySettingsOverlayClosed OnRequestClose;

	FEGA_PlayerLLMBackendPreferences Prefs;
	/** Transient in-memory API key entered by user — NEVER written to Prefs or INI. */
	FString TransientApiKeyInput;
	bool bShowApiKeyPlaintext = false;
	bool bIsStartupLaunchMode = false;
	bool bCanModifyServerBackend = true;
	FString ActiveBackendSummary;

	FString LastRenderedCatalogSignature;
	FString LastRenderedEffortSignature;
	FString LastPingSummary;
	double LastPollTimeSeconds = -10.0;
	uint64 PingGeneration = 0;
	bool bPingInFlight = false;

	TArray<FString> LastColabDiscoveredModels;
	TArray<FString> LastApiKeyDiscoveredModels;

	TSharedPtr<SWidgetSwitcher> ModeWidgetSwitcher;
	TSharedPtr<SButton> ModeTabButtons[4];
	TSharedPtr<STextBlock> ModeTabTexts[4];

	TSharedPtr<STextBlock> ActiveBackendBadgeText;
	TSharedPtr<STextBlock> PingStatusText;
	TSharedPtr<STextBlock> PingButtonText;
	TSharedPtr<STextBlock> FeedbackText;

	// Mode 1: Local agy cli widgets
	TSharedPtr<STextBlock> AgyAccountBadgeText;
	TSharedPtr<STextBlock> AgyStatusBadgeText;
	TSharedPtr<STextBlock> AgyMetricsText;
	TSharedPtr<SCheckBox> PersistentAcpCheckBox;
	TSharedPtr<SEditableTextBox> AgyCustomModelTextBox;
	TSharedPtr<SWrapBox> AgyModelChipsWrapBox;
	TSharedPtr<SWrapBox> AgyEffortChipsWrapBox;

	// Mode 2: Remote Colab widgets
	TSharedPtr<SEditableTextBox> ColabUrlTextBox;
	TSharedPtr<SEditableTextBox> ColabModelTextBox;
	TSharedPtr<SWrapBox> ColabDiscoveredModelsWrapBox;
	TSharedPtr<SCheckBox> ColabAllowEmptyKeyCheckBox;
	TSharedPtr<SCheckBox> ColabNgrokHeaderCheckBox;
	TSharedPtr<SCheckBox> ColabStructuredJsonCheckBox;
	TSharedPtr<SWrapBox> ColabSystem1ChipsWrapBox;
	TSharedPtr<SSpinBox<float>> ColabActorTempSpinBox;
	TSharedPtr<SSpinBox<float>> ColabMemoryTempSpinBox;
	TSharedPtr<SSpinBox<int32>> ColabMaxTokensSpinBox;
	TSharedPtr<SSpinBox<float>> ColabTimeoutSpinBox;

	// Mode 3: APIKey OpenAI-compatible widgets
	TSharedPtr<SEditableTextBox> ApiKeyUrlTextBox;
	TSharedPtr<SEditableTextBox> ApiKeyModelTextBox;
	TSharedPtr<SWrapBox> ApiKeyDiscoveredModelsWrapBox;
	TSharedPtr<SEditableTextBox> ApiKeySecretTextBox;
	TSharedPtr<STextBlock> ApiKeyVisibilityBtnText;
	TSharedPtr<SEditableTextBox> ApiKeyEnvVarTextBox;
	TSharedPtr<STextBlock> ApiKeyEnvVarStatusText;
	TSharedPtr<SCheckBox> ApiKeyStructuredJsonCheckBox;
	TSharedPtr<SSpinBox<float>> ApiKeyActorTempSpinBox;
	TSharedPtr<SSpinBox<float>> ApiKeyMemoryTempSpinBox;
	TSharedPtr<SSpinBox<int32>> ApiKeyMaxTokensSpinBox;
	TSharedPtr<SSpinBox<float>> ApiKeyTimeoutSpinBox;
};
