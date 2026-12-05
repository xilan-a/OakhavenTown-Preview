// Copyright Cooker Team. All Rights Reserved.

#include "UI/MNA_ScoreboardWidget.h"
#include "Components/MNA_LobbyStateComponent.h"
#include "Components/MNA_LobbyPlayerComponent.h"
#include "Solvers/MNA_IdentityLibrary.h"
#include "Components/MNA_PlayerIdentityComponent.h"
#include "Subsystems/MNA_SessionSubsystem.h"
#include "Settings/MNA_DeveloperSettings.h"
#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Border.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "Styling/CoreStyle.h"
#include "Brushes/SlateRoundedBoxBrush.h"

#define LOCTEXT_NAMESPACE "MNA_ScoreboardWidget"

namespace
{
	constexpr float ColWeightIndex = 0.07f;
	constexpr float ColWeightRole = 0.15f;
	constexpr float ColWeightName = 0.42f;
	constexpr float ColWeightScore = 0.14f;
	constexpr float ColWeightPing = 0.22f;

	const FMargin ColPadIndex(0.f, 0.f, 4.f, 0.f);
	const FMargin ColPadRole(0.f, 0.f, 6.f, 0.f);
	const FMargin ColPadName(0.f, 0.f, 8.f, 0.f);
	const FMargin ColPadScore(4.f, 0.f, 4.f, 0.f);
	const FMargin ColPadPing(4.f, 0.f, 0.f, 0.f);

	FLinearColor ResolveLatencyColor(bool bIsServerRole, int32 PingMs, bool bIsDisconnectedGrace)
	{
		if (bIsDisconnectedGrace) return FLinearColor(0.95f, 0.58f, 0.28f, 1.0f);
		if (bIsServerRole) return FLinearColor(0.35f, 0.90f, 1.0f, 1.0f);
		const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
		if (PingMs < Config.ScoreboardGoodPingThresholdMs) return FLinearColor(0.30f, 0.95f, 0.45f, 1.0f);
		if (PingMs <= Config.ScoreboardFairPingThresholdMs) return FLinearColor(1.0f, 0.80f, 0.25f, 1.0f);
		return FLinearColor(1.0f, 0.35f, 0.35f, 1.0f);
	}

	FLinearColor ResolveScoreColor(float Score, bool bIsDisconnectedGrace)
	{
		const bool bNonZero = !FMath::IsNearlyZero(Score, 0.005f);
		if (bIsDisconnectedGrace) return bNonZero ? FLinearColor(0.95f, 0.74f, 0.34f, 1.0f) : FLinearColor(0.76f, 0.78f, 0.84f, 1.0f);
		if (Score > 0.005f) return FLinearColor(1.0f, 0.84f, 0.24f, 1.0f);
		if (Score < -0.005f) return FLinearColor(1.0f, 0.48f, 0.42f, 1.0f);
		return FLinearColor(0.78f, 0.84f, 0.92f, 1.0f);
	}
}

TSharedRef<SWidget> UMNA_ScoreboardWidget::RebuildWidget()
{
	if (!WidgetTree) WidgetTree = NewObject<UWidgetTree>(this, TEXT("MNA_ScoreboardWidgetTree"));

	if (!WidgetTree->RootWidget)
	{
		PooledRowWidgets.Reset();

		UCanvasPanel* RootCanvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("RootCanvas"));
		WidgetTree->RootWidget = RootCanvas;

		UBorder* MainCard = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("MainCard"));
		MainCard->SetBrush(FSlateRoundedBoxBrush(
			FLinearColor(0.038f, 0.043f, 0.052f, 0.96f),
			10.0f,
			FLinearColor(0.76f, 0.59f, 0.28f, 0.86f),
			1.6f));
		MainCard->SetPadding(FMargin(28.f, 22.f));

		if (UCanvasPanelSlot* CardSlot = RootCanvas->AddChildToCanvas(MainCard))
		{
			CardSlot->SetAnchors(FAnchors(0.5f, 0.10f, 0.5f, 0.10f));
			CardSlot->SetAlignment(FVector2D(0.5f, 0.0f));
			CardSlot->SetPosition(FVector2D(0.f, 0.f));
			CardSlot->SetSize(FVector2D(940.f, 480.f));
			CardSlot->SetAutoSize(true);
		}

		USizeBox* TableSizeBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("TableSizeBox"));
		TableSizeBox->SetMinDesiredWidth(884.f);
		MainCard->SetContent(TableSizeBox);

		UVerticalBox* CardVBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("CardVBox"));
		TableSizeBox->SetContent(CardVBox);

		TitleText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("TitleText"));
		TitleText->SetText(LOCTEXT("DefaultTitle", "多人联机计分板 — 在线玩家、积分与网络状态"));
		TitleText->SetColorAndOpacity(FSlateColor(FLinearColor(0.94f, 0.80f, 0.46f, 1.0f)));
		TitleText->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 20));
		if (UVerticalBoxSlot* TitleSlot = CardVBox->AddChildToVerticalBox(TitleText))
		{
			TitleSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 6.f));
		}

		SummaryText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("SummaryText"));
		SummaryText->SetText(LOCTEXT("SyncingSummary", "正在同步房间成员、积分与延迟信息..."));
		SummaryText->SetColorAndOpacity(FSlateColor(FLinearColor(0.78f, 0.77f, 0.74f, 1.0f)));
		SummaryText->SetFont(FCoreStyle::GetDefaultFontStyle("Regular", 14));
		SummaryText->SetAutoWrapText(true);
		if (UVerticalBoxSlot* SummarySlot = CardVBox->AddChildToVerticalBox(SummaryText))
		{
			SummarySlot->SetPadding(FMargin(0.f, 0.f, 0.f, 14.f));
		}

		UBorder* HeaderBar = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("HeaderBar"));
		HeaderBar->SetBrush(FSlateRoundedBoxBrush(
			FLinearColor(0.064f, 0.070f, 0.084f, 0.96f),
			6.0f,
			FLinearColor(0.76f, 0.59f, 0.28f, 0.36f),
			1.0f));
		HeaderBar->SetPadding(FMargin(16.f, 10.f));
		if (UVerticalBoxSlot* HeaderSlot = CardVBox->AddChildToVerticalBox(HeaderBar))
		{
			HeaderSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 8.f));
		}

		UHorizontalBox* HeaderHBox = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("HeaderHBox"));
		HeaderBar->SetContent(HeaderHBox);

		auto AddHeaderColumn = [this, HeaderHBox](const FText& Label, float FillWeight, EHorizontalAlignment Align, const FMargin& CellPadding)
		{
			UTextBlock* ColText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
			ColText->SetText(Label);
			ColText->SetColorAndOpacity(FSlateColor(FLinearColor(0.86f, 0.92f, 1.0f, 1.0f)));
			ColText->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 14));
			if (UHorizontalBoxSlot* ColSlot = HeaderHBox->AddChildToHorizontalBox(ColText))
			{
				ColSlot->SetHorizontalAlignment(Align);
				ColSlot->SetVerticalAlignment(VAlign_Center);
				ColSlot->SetPadding(CellPadding);
				FSlateChildSize Rule(ESlateSizeRule::Fill);
				Rule.Value = FillWeight;
				ColSlot->SetSize(Rule);
			}
		};

		AddHeaderColumn(LOCTEXT("ColIndex", "#"), ColWeightIndex, HAlign_Left, ColPadIndex);
		AddHeaderColumn(LOCTEXT("ColRole", "网络角色"), ColWeightRole, HAlign_Left, ColPadRole);
		AddHeaderColumn(LOCTEXT("ColName", "玩家名称 (持久身份)"), ColWeightName, HAlign_Left, ColPadName);
		AddHeaderColumn(LOCTEXT("ColScore", "积分"), ColWeightScore, HAlign_Center, ColPadScore);
		AddHeaderColumn(LOCTEXT("ColPing", "延迟情况 (Ping)"), ColWeightPing, HAlign_Right, ColPadPing);

		USizeBox* RowsScrollSizeBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("RowsScrollSizeBox"));
		RowsScrollSizeBox->SetMaxDesiredHeight(420.f);
		if (UVerticalBoxSlot* RowsSlot = CardVBox->AddChildToVerticalBox(RowsScrollSizeBox))
		{
			RowsSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 14.f));
		}

		PlayerRowsScrollBox = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("PlayerRowsScrollBox"));
		RowsScrollSizeBox->SetContent(PlayerRowsScrollBox);

		PlayerRowsBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("PlayerRowsBox"));
		PlayerRowsScrollBox->AddChild(PlayerRowsBox);

		FooterText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("FooterText"));
		FooterText->SetColorAndOpacity(FSlateColor(FLinearColor(0.76f, 0.83f, 0.92f, 1.0f)));
		FooterText->SetFont(FCoreStyle::GetDefaultFontStyle("Regular", 13));
		RefreshFooterHintText();
		if (UVerticalBoxSlot* FooterSlot = CardVBox->AddChildToVerticalBox(FooterText))
		{
			FooterSlot->SetHorizontalAlignment(HAlign_Center);
		}
	}

	return Super::RebuildWidget();
}

void UMNA_ScoreboardWidget::NativeConstruct()
{
	Super::NativeConstruct();
	RefreshFooterHintText();
	TryBindLobbyStateDelegates();
	if (bScoreboardVisible)
	{
		RefreshScoreboard();
	}
	else
	{
		SetVisibility(ESlateVisibility::Collapsed);
	}
}

void UMNA_ScoreboardWidget::NativeDestruct()
{
	bScoreboardVisible = false;
	UnbindLobbyStateDelegates();
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(PingRefreshTimerHandle);
	}
	Super::NativeDestruct();
}

void UMNA_ScoreboardWidget::SetToggleKeyDisplayName(const FText& InKeyName)
{
	ToggleKeyDisplayName = InKeyName;
	RefreshFooterHintText();
}

void UMNA_ScoreboardWidget::RefreshFooterHintText()
{
	if (!FooterText) return;
	const FText KeyText = ToggleKeyDisplayName.IsEmpty() ? LOCTEXT("DefaultToggleKey", "Tab") : ToggleKeyDisplayName;
	FooterText->SetText(FText::Format(
		LOCTEXT("FooterHintFormat", "按住 [{0}] 键查看实时玩家列表、积分与延迟 · 松开 [{0}] 自动关闭"),
		KeyText));
}

void UMNA_ScoreboardWidget::ShowScoreboard()
{
	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	if (!Config.bEnableScoreboardUI)
	{
		HideScoreboard();
		return;
	}

	bScoreboardVisible = true;
	SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	TryBindLobbyStateDelegates();
	RefreshScoreboard();

	if (UWorld* World = GetWorld())
	{
		if (!World->GetTimerManager().IsTimerActive(PingRefreshTimerHandle))
		{
			World->GetTimerManager().SetTimer(
				PingRefreshTimerHandle,
				this,
				&ThisClass::RefreshScoreboard,
				FMath::Max(0.1f, Config.ScoreboardPingRefreshIntervalSeconds),
				true);
		}
	}
}

void UMNA_ScoreboardWidget::HideScoreboard()
{
	bScoreboardVisible = false;
	SetVisibility(ESlateVisibility::Collapsed);

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(PingRefreshTimerHandle);
	}
}

FString UMNA_ScoreboardWidget::FormatScoreText(float InScore)
{
	if (!FMath::IsFinite(InScore)) return TEXT("0");

	const double DoubleScore = static_cast<double>(InScore);
	const double NearestInt = FMath::RoundToDouble(DoubleScore);
	if (FMath::Abs(DoubleScore - NearestInt) <= 0.0005)
	{
		const int64 IntVal = static_cast<int64>(NearestInt);
		return FString::Printf(TEXT("%lld"), IntVal == 0 ? 0LL : IntVal);
	}

	FString Formatted = FString::Printf(TEXT("%.2f"), DoubleScore);
	while (Formatted.EndsWith(TEXT("0")))
	{
		Formatted.LeftChopInline(1, EAllowShrinking::No);
	}
	if (Formatted.EndsWith(TEXT(".")))
	{
		Formatted.LeftChopInline(1, EAllowShrinking::No);
	}
	if (Formatted == TEXT("-0")) return TEXT("0");
	return Formatted;
}

FString UMNA_ScoreboardWidget::FormatLatencyStatus(bool bIsServerRole, int32 PingMs)
{
	if (bIsServerRole) return LOCTEXT("LatencyServerHost", "0 ms (Host)").ToString();

	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	const int32 ClampedPing = FMath::Max(0, PingMs);
	const FNumberFormattingOptions NoGroupFmt = FNumberFormattingOptions::DefaultNoGrouping();
	if (ClampedPing < Config.ScoreboardGoodPingThresholdMs)
	{
		return FText::Format(LOCTEXT("LatencyGoodFormat", "{0} ms (极佳)"), FText::AsNumber(ClampedPing, &NoGroupFmt)).ToString();
	}
	if (ClampedPing <= Config.ScoreboardFairPingThresholdMs)
	{
		return FText::Format(LOCTEXT("LatencyFairFormat", "{0} ms (良好)"), FText::AsNumber(ClampedPing, &NoGroupFmt)).ToString();
	}
	return FText::Format(LOCTEXT("LatencyHighFormat", "{0} ms (高延迟)"), FText::AsNumber(ClampedPing, &NoGroupFmt)).ToString();
}

FMNA_ScoreboardRowData UMNA_ScoreboardWidget::MakeRowDataForPlayer(
	const APlayerState* PlayerState,
	bool bIsServerRole,
	bool bIsLocalPlayer,
	int32 RowNumber,
	bool bIsLobbyHost)
{
	FMNA_ScoreboardRowData Row;
	Row.RowNumber = RowNumber;
	Row.bIsServerRole = bIsServerRole;
	Row.bIsLobbyHost = bIsLobbyHost;
	Row.RoleBadgeText = (bIsServerRole ? LOCTEXT("RoleServer", "[Server]") : LOCTEXT("RoleClient", "[Client]")).ToString();
	Row.bIsLocalPlayer = bIsLocalPlayer;

	if (IsValid(PlayerState))
	{
		const UMNA_PlayerIdentityComponent* IdComp = UMNA_PlayerIdentityComponent::FindPlayerIdentityComponent(PlayerState);
		Row.PlayerName = (IdComp && !IdComp->GetVerifiedNickname().IsEmpty())
			? IdComp->GetVerifiedNickname()
			: PlayerState->GetPlayerName();
		if (Row.PlayerName.IsEmpty()) Row.PlayerName = TEXT("Player");

		Row.StablePlayerId = UMNA_IdentityLibrary::ResolvePlayerStableId(PlayerState);
		Row.ShortStableId = UMNA_IdentityLibrary::FormatShortStableId(Row.StablePlayerId);

		Row.Score = PlayerState->GetScore();
		Row.PingMs = bIsServerRole ? 0 : FMath::Max(0, FMath::RoundToInt(PlayerState->GetPingInMilliseconds()));

		const UMNA_LobbyPlayerComponent* LobbyComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(PlayerState);
		const bool bLobbySpectating = LobbyComp && LobbyComp->IsSpectating();
		const bool bEngineSpectating = PlayerState->IsOnlyASpectator();
		Row.bIsAFK = LobbyComp && LobbyComp->IsPlayerAFK();

		if (bLobbySpectating || bEngineSpectating)
		{
			Row.OnlineStatusText = ((LobbyComp && LobbyComp->IsWaitingForLateJoinDeploy())
				? LOCTEXT("StatusSpectatorWaitDeploy", "[观战待部署]")
				: LOCTEXT("StatusSpectating", "[观战中]")).ToString();
		}
		else if (Row.bIsAFK)
		{
			Row.OnlineStatusText = LOCTEXT("StatusAFK", "[AFK]").ToString();
		}
		else if (LobbyComp && LobbyComp->IsLobbyReady())
		{
			Row.OnlineStatusText = LOCTEXT("StatusReady", "[已准备]").ToString();
		}

		if (bIsLobbyHost && !bIsServerRole)
		{
			const FText HostTag = LOCTEXT("HostBadge", "[房主]");
			Row.OnlineStatusText = Row.OnlineStatusText.IsEmpty()
				? HostTag.ToString()
				: FText::Format(LOCTEXT("HostWithStatusFormat", "{0} {1}"), HostTag, FText::FromString(Row.OnlineStatusText)).ToString();
		}
	}
	else
	{
		Row.PlayerName = TEXT("Unknown");
		Row.Score = 0.0f;
		Row.PingMs = 0;
	}

	Row.ScoreText = FormatScoreText(Row.Score);
	Row.LatencyStatusText = FormatLatencyStatus(Row.bIsServerRole, Row.PingMs);
	return Row;
}

FMNA_ScoreboardRowData UMNA_ScoreboardWidget::MakeRowDataForDisconnectedRecord(
	const FMNA_DisconnectedPawnRecord& GraceRecord,
	int32 RowNumber,
	float SavedScore)
{
	const FNumberFormattingOptions NoGroupFmt = FNumberFormattingOptions::DefaultNoGrouping();
	const int32 DisplayGraceSec = FMath::Max(1, GraceRecord.RemainingGraceSeconds);

	FMNA_ScoreboardRowData Row;
	Row.RowNumber = RowNumber;
	Row.bIsServerRole = false;
	Row.RoleBadgeText = LOCTEXT("RoleOffline", "[Offline]").ToString();
	Row.PlayerName = GraceRecord.PlayerNickname.IsEmpty() ? TEXT("Player") : GraceRecord.PlayerNickname;
	Row.StablePlayerId = GraceRecord.StablePlayerId;
	Row.ShortStableId = UMNA_IdentityLibrary::FormatShortStableId(Row.StablePlayerId);
	Row.bIsLocalPlayer = false;
	Row.PingMs = 0;
	Row.Score = SavedScore;
	Row.ScoreText = FormatScoreText(SavedScore);
	Row.bIsDisconnectedGrace = true;
	Row.OnlineStatusText = FText::Format(
		LOCTEXT("StatusDisconnectedGraceFormat", "[断线保留 {0}s]"),
		FText::AsNumber(DisplayGraceSec, &NoGroupFmt)).ToString();
	Row.LatencyStatusText = FText::Format(
		LOCTEXT("LatencyWaitingReconnectFormat", "等待重连 ({0}s)"),
		FText::AsNumber(DisplayGraceSec, &NoGroupFmt)).ToString();
	return Row;
}

void UMNA_ScoreboardWidget::BuildScoreboardRows(const UObject* WorldContextObject, TArray<FMNA_ScoreboardRowData>& OutRows)
{
	OutRows.Reset();
	if (!IsValid(WorldContextObject)) return;

	const UWorld* World = WorldContextObject->GetWorld();
	if (!World) return;

	const AGameStateBase* GS = World->GetGameState();
	if (!GS) return;

	const UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(World);
	const UUserWidget* ContextWidget = Cast<UUserWidget>(WorldContextObject);
	const APlayerController* LocalPC = ContextWidget ? ContextWidget->GetOwningPlayer() : nullptr;
	if (!LocalPC) LocalPC = World->GetFirstPlayerController();
	const APlayerState* LocalPS = LocalPC ? LocalPC->PlayerState.Get() : nullptr;

	struct FSortableEntry
	{
		const APlayerState* PS = nullptr;
		bool bIsServer = false;
		bool bIsLobbyHost = false;
		bool bIsSpectator = false;
		int32 JoinOrder = 0;
	};

	TArray<FSortableEntry> Entries;
	for (const APlayerState* PS : GS->PlayerArray)
	{
		if (!IsValid(PS) || PS->IsActorBeingDestroyed() || PS->IsInactive()) continue;

		FSortableEntry Entry;
		Entry.PS = PS;
		Entry.bIsLobbyHost = LobbyState ? LobbyState->IsPlayerLobbyHost(PS) : false;
		Entry.bIsSpectator = PS->IsOnlyASpectator();
		if (const UMNA_LobbyPlayerComponent* LobbyComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(PS))
		{
			Entry.bIsServer = LobbyComp->IsNetworkServerHost();
			if (!Entry.bIsLobbyHost) Entry.bIsLobbyHost = LobbyComp->IsLobbyHost();
			if (!Entry.bIsSpectator) Entry.bIsSpectator = LobbyComp->IsSpectating();
			Entry.JoinOrder = LobbyComp->GetJoinOrderIndex();
		}
		if (!Entry.bIsServer && PS->HasAuthority())
		{
			if (const AController* OwningCtrl = PS->GetOwningController())
			{
				if (OwningCtrl->IsLocalController()) Entry.bIsServer = true;
			}
		}

		Entries.Add(Entry);
	}

	if (Entries.Num() == 1 && World->GetNetMode() == NM_Standalone)
	{
		Entries[0].bIsServer = true;
	}

	Entries.Sort([](const FSortableEntry& A, const FSortableEntry& B)
	{
		if (A.bIsServer != B.bIsServer) return A.bIsServer;
		if (A.bIsLobbyHost != B.bIsLobbyHost) return A.bIsLobbyHost;
		if (A.bIsSpectator != B.bIsSpectator) return !A.bIsSpectator;
		if (A.JoinOrder != B.JoinOrder) return A.JoinOrder < B.JoinOrder;
		return A.PS->GetPlayerId() < B.PS->GetPlayerId();
	});

	for (int32 idx = 0; idx < Entries.Num(); ++idx)
	{
		const FSortableEntry& Entry = Entries[idx];
		const bool bIsLocal = (Entry.PS == LocalPS);
		OutRows.Add(MakeRowDataForPlayer(Entry.PS, Entry.bIsServer, bIsLocal, idx + 1, Entry.bIsLobbyHost));
	}

	if (LobbyState)
	{
		const TArray<FMNA_DisconnectedPawnRecord>& GraceRecords = LobbyState->GetDisconnectedPawnRecords();
		for (const FMNA_DisconnectedPawnRecord& Record : GraceRecords)
		{
			if (Record.StablePlayerId.IsEmpty()) continue;
			float SavedScore = 0.0f;
			FMNA_ReconnectPlayerSnapshot PendingSnap;
			if (LobbyState->FindReconnectPlayerSnapshot(Record.StablePlayerId, PendingSnap))
			{
				SavedScore = PendingSnap.SavedScore;
			}
			FMNA_DisconnectedPawnRecord LiveRecord = Record;
			LiveRecord.RemainingGraceSeconds = LobbyState->GetRecordRemainingGraceSeconds(Record);
			OutRows.Add(MakeRowDataForDisconnectedRecord(LiveRecord, OutRows.Num() + 1, SavedScore));
		}
	}
}

FMNA_ScoreboardPooledRowWidgets& UMNA_ScoreboardWidget::AcquirePooledRowWidget(int32 RowIndex)
{
	while (PooledRowWidgets.Num() <= RowIndex)
	{
		FMNA_ScoreboardPooledRowWidgets NewRow;
		NewRow.RowBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		NewRow.RowBorder->SetPadding(FMargin(16.f, 10.f));

		if (UVerticalBoxSlot* VSlot = PlayerRowsBox->AddChildToVerticalBox(NewRow.RowBorder))
		{
			VSlot->SetPadding(FMargin(0.f, 3.f));
		}

		UHorizontalBox* RowHBox = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		NewRow.RowBorder->SetContent(RowHBox);

		auto CreateCell = [this, RowHBox](float FillWeight, EHorizontalAlignment Align, const FMargin& CellPadding) -> UTextBlock*
		{
			UTextBlock* CellText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
			CellText->SetFont(FCoreStyle::GetDefaultFontStyle("Regular", 15));
			if (UHorizontalBoxSlot* HSlot = RowHBox->AddChildToHorizontalBox(CellText))
			{
				FSlateChildSize Rule(ESlateSizeRule::Fill);
				Rule.Value = FillWeight;
				HSlot->SetSize(Rule);
				HSlot->SetPadding(CellPadding);
				HSlot->SetHorizontalAlignment(Align);
				HSlot->SetVerticalAlignment(VAlign_Center);
			}
			return CellText;
		};

		NewRow.IndexText = CreateCell(ColWeightIndex, HAlign_Left, ColPadIndex);
		NewRow.RoleText = CreateCell(ColWeightRole, HAlign_Left, ColPadRole);
		NewRow.NameText = CreateCell(ColWeightName, HAlign_Left, ColPadName);
		NewRow.ScoreText = CreateCell(ColWeightScore, HAlign_Center, ColPadScore);
		NewRow.PingText = CreateCell(ColWeightPing, HAlign_Right, ColPadPing);

		PooledRowWidgets.Add(NewRow);
	}

	return PooledRowWidgets[RowIndex];
}

void UMNA_ScoreboardWidget::RefreshScoreboard()
{
	if (!UMNA_DeveloperSettings::GetActiveConfig().bEnableScoreboardUI)
	{
		SetVisibility(ESlateVisibility::Collapsed);
		return;
	}
	UWorld* World = GetWorld();
	if (!World || !WidgetTree || !PlayerRowsBox) return;

	if (!BoundLobbyState.IsValid()) TryBindLobbyStateDelegates();

	TArray<FMNA_ScoreboardRowData> Rows;
	BuildScoreboardRows(this, Rows);

	const APlayerController* LocalPC = GetOwningPlayer();
	const bool bLocalIsServer = LocalPC && LocalPC->HasAuthority();
	const UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(World);
	const UMNA_SessionSubsystem* SessionSub = UMNA_SessionSubsystem::Get(World);
	const FNumberFormattingOptions NoGroupFmt = FNumberFormattingOptions::DefaultNoGrouping();

	const FText RoomNameText = (LobbyState && !LobbyState->GetRoomDisplayName().IsEmpty())
		? FText::FromString(LobbyState->GetRoomDisplayName())
		: LOCTEXT("DefaultRoomName", "联机房间");
	const FText SubsystemDescText = SessionSub
		? FText::FromString(SessionSub->GetActiveOnlineSubsystemName())
		: LOCTEXT("DefaultSubsystemDesc", "Local / LAN");

	if (TitleText)
	{
		TitleText->SetText(FText::Format(LOCTEXT("ScoreboardTitleFormat", "计分板 — {0}"), RoomNameText));
	}

	if (SummaryText)
	{
		int32 ConnectedPlayerCount = 0;
		for (const FMNA_ScoreboardRowData& RowItem : Rows)
		{
			if (!RowItem.bIsDisconnectedGrace) ++ConnectedPlayerCount;
		}

		FString ExtraStatus;
		if (LobbyState)
		{
			if (LobbyState->GetActiveWorldPings().Num() > 0)
			{
				ExtraStatus += FText::Format(
					LOCTEXT("SummaryPingsFormat", "   |   3D标记: {0}"),
					FText::AsNumber(LobbyState->GetActiveWorldPings().Num(), &NoGroupFmt)).ToString();
			}
			if (LobbyState->GetDisconnectedPawnRecords().Num() > 0)
			{
				ExtraStatus += FText::Format(
					LOCTEXT("SummaryGraceFormat", "   |   断线保留: {0}"),
					FText::AsNumber(LobbyState->GetDisconnectedPawnRecords().Num(), &NoGroupFmt)).ToString();
			}
			if (LobbyState->IsVoteInProgress())
			{
				const FMNA_VoteSessionState& Vote = LobbyState->GetActiveVoteSession();
				const FText TimeText = (Vote.bIsMandatoryBlocking || Vote.bNoTimeLimit)
					? LOCTEXT("VoteNoTimeLimit", "无时限")
					: FText::Format(
						LOCTEXT("VoteRemainingSecondsFormat", "{0}s"),
						FText::AsNumber(LobbyState->GetVoteRemainingSeconds(), &NoGroupFmt));
				ExtraStatus += FText::Format(
					LOCTEXT("SummaryVoteFormat", "   |   [投票中] {0} (赞成{1}/反对{2}, {3})"),
					FText::FromString(Vote.TopicTitle),
					FText::AsNumber(Vote.YesVoterIds.Num(), &NoGroupFmt),
					FText::AsNumber(Vote.NoVoterIds.Num(), &NoGroupFmt),
					TimeText).ToString();
			}
		}

		SummaryText->SetText(FText::Format(
			LOCTEXT("SummaryMainFormat", "在线成员: {0} 人   |   本机角色: {1}   |   网络通道: {2}{3}"),
			FText::AsNumber(ConnectedPlayerCount, &NoGroupFmt),
			bLocalIsServer ? LOCTEXT("LocalRoleServer", "[Server] 服务端主机") : LOCTEXT("LocalRoleClient", "[Client] 远端客机"),
			SubsystemDescText,
			FText::FromString(ExtraStatus)));
	}

	const FSlateFontInfo RegularFont = FCoreStyle::GetDefaultFontStyle("Regular", 15);
	const FSlateFontInfo BoldFont = FCoreStyle::GetDefaultFontStyle("Bold", 15);

	for (int32 RowIdx = 0; RowIdx < Rows.Num(); ++RowIdx)
	{
		const FMNA_ScoreboardRowData& Row = Rows[RowIdx];
		FMNA_ScoreboardPooledRowWidgets& RowWidgets = AcquirePooledRowWidget(RowIdx);

		RowWidgets.RowBorder->SetVisibility(ESlateVisibility::Visible);
		RowWidgets.RowBorder->SetBrushColor(Row.bIsLocalPlayer
			? FLinearColor(0.12f, 0.22f, 0.36f, 0.85f)
			: FLinearColor(0.06f, 0.08f, 0.13f, 0.75f));

		RowWidgets.IndexText->SetText(FText::Format(LOCTEXT("RowIndexFormat", "#{0}"), FText::AsNumber(Row.RowNumber, &NoGroupFmt)));
		RowWidgets.IndexText->SetColorAndOpacity(FSlateColor(FLinearColor(0.80f, 0.85f, 0.93f, 1.0f)));

		const FLinearColor RoleColor = Row.bIsDisconnectedGrace
			? FLinearColor(0.95f, 0.58f, 0.28f, 1.0f)
			: (Row.bIsServerRole
				? FLinearColor(1.0f, 0.82f, 0.28f, 1.0f)
				: FLinearColor(0.45f, 0.84f, 1.0f, 1.0f));
		RowWidgets.RoleText->SetText(FText::FromString(Row.RoleBadgeText));
		RowWidgets.RoleText->SetColorAndOpacity(FSlateColor(RoleColor));

		const FString SelfSuffix = Row.bIsLocalPlayer ? LOCTEXT("SelfSuffix", " (我)").ToString() : FString();
		const FString StatusSuffix = Row.OnlineStatusText.IsEmpty() ? FString() : FString::Printf(TEXT(" %s"), *Row.OnlineStatusText);
		const FString IdSuffix = Row.ShortStableId.IsEmpty() ? FString() : FString::Printf(TEXT("  #%s"), *Row.ShortStableId);
		RowWidgets.NameText->SetText(FText::FromString(FString::Printf(TEXT("%s%s%s%s"), *Row.PlayerName, *SelfSuffix, *StatusSuffix, *IdSuffix)));
		RowWidgets.NameText->SetColorAndOpacity(FSlateColor(
			(Row.bIsAFK || Row.bIsDisconnectedGrace)
				? FLinearColor(0.76f, 0.80f, 0.86f, 1.0f)
				: (Row.bIsLocalPlayer ? FLinearColor(1.0f, 1.0f, 1.0f, 1.0f) : FLinearColor(0.90f, 0.94f, 0.98f, 1.0f))));

		const FString DisplayScore = Row.ScoreText.IsEmpty() ? FormatScoreText(Row.Score) : Row.ScoreText;
		const bool bHighlightScore = !FMath::IsNearlyZero(Row.Score, 0.005f);
		RowWidgets.ScoreText->SetText(FText::FromString(DisplayScore));
		RowWidgets.ScoreText->SetColorAndOpacity(FSlateColor(ResolveScoreColor(Row.Score, Row.bIsDisconnectedGrace)));
		RowWidgets.ScoreText->SetFont(bHighlightScore ? BoldFont : RegularFont);

		RowWidgets.PingText->SetText(FText::FromString(Row.LatencyStatusText));
		RowWidgets.PingText->SetColorAndOpacity(FSlateColor(ResolveLatencyColor(Row.bIsServerRole, Row.PingMs, Row.bIsDisconnectedGrace)));
	}

	for (int32 UnusedIdx = Rows.Num(); UnusedIdx < PooledRowWidgets.Num(); ++UnusedIdx)
	{
		if (PooledRowWidgets[UnusedIdx].RowBorder)
		{
			PooledRowWidgets[UnusedIdx].RowBorder->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
}

void UMNA_ScoreboardWidget::TryBindLobbyStateDelegates()
{
	UWorld* World = GetWorld();
	if (!World) return;

	if (UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(World))
	{
		if (BoundLobbyState.Get() != LobbyState)
		{
			UnbindLobbyStateDelegates();
			BoundLobbyState = LobbyState;
			LobbyState->OnLobbyRosterChanged.AddUniqueDynamic(this, &ThisClass::HandleLobbyRosterChanged);
			LobbyState->OnDisconnectedGraceChanged.AddUniqueDynamic(this, &ThisClass::HandleDisconnectedGraceChanged);
		}
	}
}

void UMNA_ScoreboardWidget::UnbindLobbyStateDelegates()
{
	if (UMNA_LobbyStateComponent* LobbyState = BoundLobbyState.Get())
	{
		LobbyState->OnLobbyRosterChanged.RemoveDynamic(this, &ThisClass::HandleLobbyRosterChanged);
		LobbyState->OnDisconnectedGraceChanged.RemoveDynamic(this, &ThisClass::HandleDisconnectedGraceChanged);
	}
	BoundLobbyState.Reset();
}

void UMNA_ScoreboardWidget::HandleLobbyRosterChanged()
{
	if (bScoreboardVisible) RefreshScoreboard();
}

void UMNA_ScoreboardWidget::HandleDisconnectedGraceChanged(const TArray<FMNA_DisconnectedPawnRecord>& ActiveGraceRecords)
{
	if (bScoreboardVisible) RefreshScoreboard();
}

#undef LOCTEXT_NAMESPACE
