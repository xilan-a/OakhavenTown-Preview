// Copyright Cooker Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "UI/MNA_ChatMessageEntryWidget.h"
#include "UI/MNA_ChatWidget.h"
#include "MNA_LevelRuntimeWidgets.generated.h"

class AMNA_LevelArenaBuilder;
class UMNA_LobbyStateComponent;
class UTextBlock;
class UBorder;
class UButton;

/**
 * Concrete pure-C++ chat message row widget for MultiNetArchLevel (requires zero Blueprint assets).
 */
UCLASS()
class MULTINETARCHLEVEL_API UMNA_LevelChatMessageEntryWidget : public UMNA_ChatMessageEntryWidget
{
	GENERATED_BODY()

public:
	virtual TSharedRef<SWidget> RebuildWidget() override;

protected:
	virtual void InitializeNativeClassData() override;

private:
	void EnsureEntryWidgetTreeBuilt();
};

/**
 * Concrete pure-C++ multi-channel chat widget for MultiNetArchLevel (requires zero Blueprint assets).
 * Includes a [世界] <-> [队伍] channel toggle button alongside input and send controls,
 * and preserves UMNA_ChatWidget's idle message auto-fade behavior when unfocused.
 */
UCLASS()
class MULTINETARCHLEVEL_API UMNA_LevelChatWidget : public UMNA_ChatWidget
{
	GENERATED_BODY()

public:
	using Super::NativeTick;

	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

protected:
	virtual void InitializeNativeClassData() override;
	virtual void NativeOnInitialized() override;
	virtual void OnChatInputOpenChanged(bool bInIsOpen) override;

private:
	void EnsureLevelChatWidgetTreeBuilt();

	UFUNCTION()
	void HandleChannelToggleClicked();

	void RefreshChannelButtonLabel();

	UPROPERTY()
	TObjectPtr<UButton> ChannelToggleButton;

	UPROPERTY()
	TObjectPtr<UTextBlock> ChannelToggleLabel;
};

/**
 * Intuitive Real-Window Guided Playtest HUD for L_MNA_Showcase (10 Bidirectional Stations 0..9).
 * Uses HitTestInvisible non-interactive layout safe for 720p/multi-PIE viewports and full dirty-checking:
 * - Top-Left 【当前站点实操指引卡】 (adapts to ViewTarget when spectating)
 * - Top-Right Compact Hotkey Quick Bar (below UMNA_NetHealthWidget)
 * - Top-Center High-Contrast Disconnected Window Banner (`按 [F6] 一键重连`)
 * - Upper-Center Standard Timed Vote Banner (hidden during Mandatory Blocking Votes)
 * - Bottom-Right Console Interaction Prompt / Spectator Prompt + Latest Action Feedback (non-overlapping with bottom-left Chat)
 */
UCLASS()
class MULTINETARCHLEVEL_API UMNA_LevelHUDWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	UFUNCTION(BlueprintCallable, Category = "MNA|Showcase|UI")
	void RefreshHUDTelemetry();

	UFUNCTION(BlueprintPure, Category = "MNA|Showcase|UI")
	FString GetCurrentStationTitleText() const;

	UFUNCTION(BlueprintPure, Category = "MNA|Showcase|UI")
	FString GetCurrentStationGuideText() const;

	UFUNCTION(BlueprintPure, Category = "MNA|Showcase|UI")
	FString GetDisplayedWindowStatusText() const;

	UFUNCTION(BlueprintPure, Category = "MNA|Showcase|UI")
	bool IsDisconnectedBannerVisible() const;

protected:
	virtual void InitializeNativeClassData() override;

private:
	void EnsureHUDWidgetTreeBuilt();
	void ApplyStaticHotkeyGuideText();
	static FString GetFallbackStationTitle(int32 StationIndex);
	static FString GetFallbackStationGuide(int32 StationIndex);

	UPROPERTY()
	TObjectPtr<UBorder> GuideCardBorder;

	UPROPERTY()
	TObjectPtr<UTextBlock> StationGuideTitleText;

	UPROPERTY()
	TObjectPtr<UTextBlock> StationGuideBodyText;

	UPROPERTY()
	TObjectPtr<UTextBlock> WindowStatusText;

	UPROPERTY()
	TObjectPtr<UTextBlock> HotkeyGuideText;

	UPROPERTY()
	TObjectPtr<UBorder> DisconnectedBannerBorder;

	UPROPERTY()
	TObjectPtr<UTextBlock> DisconnectedBannerText;

	UPROPERTY()
	TObjectPtr<UBorder> VoteBannerBorder;

	UPROPERTY()
	TObjectPtr<UTextBlock> VoteBannerText;

	UPROPERTY()
	TObjectPtr<UBorder> InteractPromptBorder;

	UPROPERTY()
	TObjectPtr<UTextBlock> InteractPromptText;

	UPROPERTY()
	TObjectPtr<UTextBlock> LastReportText;

	TWeakObjectPtr<AMNA_LevelArenaBuilder> CachedArenaBuilder;
	TWeakObjectPtr<UMNA_LobbyStateComponent> CachedLobbyState;

	FString LastRenderedStationTitle;
	FString LastRenderedStationGuide;
	FLinearColor LastRenderedStationAccent = FLinearColor(-1.0f, -1.0f, -1.0f, -1.0f);
	FString LastRenderedWindowStatus;
	FLinearColor LastRenderedWindowStatusColor = FLinearColor(-1.0f, -1.0f, -1.0f, -1.0f);
	FString LastRenderedDisconnectedText;
	FString LastRenderedVoteText;
	FString LastRenderedInteractPrompt;
	FString LastRenderedReportText;
	float RefreshAccumulator = 0.0f;
};
