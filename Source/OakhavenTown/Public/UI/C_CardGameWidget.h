// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Components/Button.h"
#include "Types/C_CardGameTypes.h"
#include "C_CardGameWidget.generated.h"

class AC_CardGameTableActor;
class UBorder;
class UC_CardGameSessionComponent;
class UHorizontalBox;
class UNI_InventoryBaseComponent;
class UTextBlock;
class UVerticalBox;
class UWidgetSwitcher;

DECLARE_DELEGATE_OneParam(FC_OnDDZHandCardClicked, int32 /*CardId*/);

/** 斗地主底部手牌栏单张扑克按钮（纯 C++ UButton 子类，承载 CardId 与选中浮起态） */
UCLASS()
class OAKHAVENTOWN_API UC_DDZHandCardButton : public UButton
{
	GENERATED_BODY()

public:
	void InitCardId(int32 InCardId);
	int32 GetCardId() const { return CardId; }

	FC_OnDDZHandCardClicked OnCardClickedNative;

protected:
	UFUNCTION()
	void HandleInternalClicked();

	int32 CardId = INDEX_NONE;
};

/**
 * 仿《天国拯救2》酒馆羊皮纸/深橡木风格多玩法共享牌桌 HUD 控件（21点 + 斗地主）。
 * - 严格遵循全量 BindWidget 绑定（严禁 BindWidgetOptional）；
 * - 顶部紧凑承载玩法切换（21点 / 斗地主）、3 人桌 21 点自由选对手按钮与战绩；
 * - 左右两侧仅在斗地主或 3 人齐席时展示左右牌友身份/余牌/叫分徽章，中央桌面全无遮挡；
 * - 底部由 UWidgetSwitcher 切换 21 点操作台与斗地主叫分/出牌/17~20 张实体 Fab 手牌条。
 */
UCLASS(Abstract, Blueprintable)
class OAKHAVENTOWN_API UC_CardGameWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void BindSessionAndTable(UC_CardGameSessionComponent* InSession, AC_CardGameTableActor* InTable);
	void UnbindSessionAndTable();

	/** 展示临时错误/提示条，3.2 秒后自动恢复默认状态文案 */
	void ShowTransientNotice(const FText& NoticeText);

	/** 根据牌桌最新复制状态、私密手牌与玩家 NI 背包金币刷新全部 UI 元素 */
	void RefreshFromTableState();

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;

	// ── 通用与玩法/对手切换按钮 ──
	UFUNCTION() void HandleSelectBlackjackModeClicked();
	UFUNCTION() void HandleSelectDouDiZhuModeClicked();
	UFUNCTION() void HandleSelectLeftOpponentClicked();
	UFUNCTION() void HandleSelectRightOpponentClicked();
	UFUNCTION() void HandleCameraToggleClicked();
	UFUNCTION() void HandleLeaveTableClicked();

	// ── 21 点操作按钮 ──
	UFUNCTION() void HandleBetTier1Clicked();
	UFUNCTION() void HandleBetTier2Clicked();
	UFUNCTION() void HandleBetTier3Clicked();
	UFUNCTION() void HandleHitClicked();
	UFUNCTION() void HandleStandClicked();
	UFUNCTION() void HandleDoubleDownClicked();
	UFUNCTION() void HandlePlayAgainClicked();

	// ── 斗地主操作按钮 ──
	UFUNCTION() void HandleDDZStake1Clicked();
	UFUNCTION() void HandleDDZStake2Clicked();
	UFUNCTION() void HandleDDZStake3Clicked();
	UFUNCTION() void HandleDDZBidPassClicked();
	UFUNCTION() void HandleDDZBid1Clicked();
	UFUNCTION() void HandleDDZBid2Clicked();
	UFUNCTION() void HandleDDZBid3Clicked();
	UFUNCTION() void HandleDDZHintClicked();
	UFUNCTION() void HandleDDZPlayClicked();
	UFUNCTION() void HandleDDZPassClicked();
	UFUNCTION() void HandleDDZClearSelectionClicked();

	UFUNCTION() void HandlePlayerMoneyChanged(int32 OldMoney, int32 NewMoney);

	void HandleTableStateUpdated(AC_CardGameTableActor* UpdatedTable);
	void HandlePrivateDDZHandUpdated(const FC_DDZPrivateHandSnapshot& Snapshot);
	void HandleDDZHandCardToggled(int32 CardId);
	void ClearTransientNotice();
	int32 ResolveBetTierAmount(int32 TierIndex) const;
	int32 ResolveDDZStakeAmount(int32 TierIndex) const;
	int32 GetCurrentPlayerGold() const;
	int32 GetLocalSeatIndex() const;
	void RefreshCameraToggleLabel();
	void RefreshBlackjackView(AC_CardGameTableActor* Table, int32 PlayerGold);
	void RefreshDouDiZhuView(AC_CardGameTableActor* Table, int32 PlayerGold);
	void RebuildDDZHandCardButtons();
	void RefreshDDZHandCardSelectionVisuals();

	// ── 顶部玩法切换、对手状态与 3 人桌对手选择器（全部强绑定 BindWidget） ──
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UHorizontalBox> GameModeBar = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> BlackjackModeButton = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> BlackjackModeText = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> DouDiZhuModeButton = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> DouDiZhuModeText = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UHorizontalBox> OpponentSelectorBox = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> SelectLeftOpponentButton = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> SelectLeftOpponentText = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> SelectRightOpponentButton = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> SelectRightOpponentText = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> OpponentNameText = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> OpponentScoreText = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> SessionRecordText = nullptr;

	// ── 左右两侧牌友状态徽章（斗地主及 3 人同桌时显示） ──
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UBorder> LeftSeatPanel = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> LeftSeatNameText = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> LeftSeatStatusText = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UBorder> RightSeatPanel = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> RightSeatNameText = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> RightSeatStatusText = nullptr;

	// ── 右上钱包、桌面筹码与镜头/离桌按钮 ──
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> PlayerGoldText = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> CurrentPotText = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> CameraToggleButton = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> CameraToggleText = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> LeaveTableButton = nullptr;

	// ── 顶部居中悬浮状态 / 胜负结算横幅 ──
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UBorder> StatusBannerBorder = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> StatusBannerText = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> StatusSubText = nullptr;

	// ── 底部玩家操作台（含双玩法 UWidgetSwitcher） ──
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> PlayerScoreText = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UWidgetSwitcher> GameControlsSwitcher = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UVerticalBox> BlackjackDockBox = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UHorizontalBox> BettingControlsBox = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> BetTier1Button = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> BetTier1Text = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> BetTier2Button = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> BetTier2Text = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> BetTier3Button = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> BetTier3Text = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UHorizontalBox> PlayControlsBox = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> HitButton = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> StandButton = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> DoubleDownButton = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UHorizontalBox> RoundOverControlsBox = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> PlayAgainButton = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> RoundOverLeaveButton = nullptr;

	// ── 斗地主操作区与底部动态手牌条（Index 1） ──
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UVerticalBox> DDZDockBox = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UHorizontalBox> DDZStakeControlsBox = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> DDZStake1Button = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> DDZStake1Text = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> DDZStake2Button = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> DDZStake2Text = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> DDZStake3Button = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> DDZStake3Text = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UHorizontalBox> DDZBidControlsBox = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> DDZBidPassButton = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> DDZBid1Button = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> DDZBid2Button = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> DDZBid3Button = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UHorizontalBox> DDZPlayControlsBox = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> DDZHintButton = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> DDZPlayButton = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> DDZPassButton = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> DDZClearSelectionButton = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UHorizontalBox> DDZRoundOverControlsBox = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> DDZPlayAgainButton = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> DDZRoundOverLeaveButton = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UHorizontalBox> DDZHandCardsBox = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> ControlHintText = nullptr;

private:
	TWeakObjectPtr<UC_CardGameSessionComponent> BoundSession;
	TWeakObjectPtr<AC_CardGameTableActor> BoundTable;
	TWeakObjectPtr<UNI_InventoryBaseComponent> BoundInventory;
	FDelegateHandle TableUpdatedHandle;
	FDelegateHandle PrivateHandUpdatedHandle;
	FTimerHandle TransientNoticeTimerHandle;
	FText TransientNoticeText;
	bool bButtonsBound = false;

	TArray<int32> CachedRenderedDDZCardIds;
	TSet<int32> SelectedDDZCardIds;
	TArray<TWeakObjectPtr<UC_DDZHandCardButton>> SpawnedDDZCardButtons;
	int32 HintCycleIndex = 0;
};
