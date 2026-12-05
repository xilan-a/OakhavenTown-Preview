// Copyright Cooker Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Types/MNA_SessionTypes.h"
#include "MNA_ScoreboardWidget.generated.h"

class UBorder;
class UScrollBox;
class UVerticalBox;
class UTextBlock;
class UMNA_LobbyStateComponent;
class APlayerState;

/**
 * Snapshot of a single player's row in the MultiNetArch Scoreboard.
 */
USTRUCT(BlueprintType)
struct MULTINETARCH_API FMNA_ScoreboardRowData
{
	GENERATED_BODY()

	/** 1-based row number in the sorted scoreboard */
	UPROPERTY(BlueprintReadOnly, Category = "MNA|Scoreboard")
	int32 RowNumber = 1;

	/** True if this player is the authoritative [Server] host, false if a [Client] */
	UPROPERTY(BlueprintReadOnly, Category = "MNA|Scoreboard")
	bool bIsServerRole = false;

	/** True if this player currently holds logical Lobby Host privilege (may be a [Client] after host transfer) */
	UPROPERTY(BlueprintReadOnly, Category = "MNA|Scoreboard")
	bool bIsLobbyHost = false;

	/** Explicit role badge string: "[Server]" or "[Client]" */
	UPROPERTY(BlueprintReadOnly, Category = "MNA|Scoreboard")
	FString RoleBadgeText;

	/** Verified player nickname */
	UPROPERTY(BlueprintReadOnly, Category = "MNA|Scoreboard")
	FString PlayerName;

	/** Persistent cross-session StablePlayerId */
	UPROPERTY(BlueprintReadOnly, Category = "MNA|Scoreboard")
	FString StablePlayerId;

	/** Compact prefix of StablePlayerId formatted via UMNA_IdentityLibrary::FormatShortStableId */
	UPROPERTY(BlueprintReadOnly, Category = "MNA|Scoreboard")
	FString ShortStableId;

	/** True if this row corresponds to the local owning player */
	UPROPERTY(BlueprintReadOnly, Category = "MNA|Scoreboard")
	bool bIsLocalPlayer = false;

	/** Round-trip network latency in milliseconds (0 ms for [Server] host) */
	UPROPERTY(BlueprintReadOnly, Category = "MNA|Scoreboard")
	int32 PingMs = 0;

	/** Replicated player score from APlayerState::GetScore() */
	UPROPERTY(BlueprintReadOnly, Category = "MNA|Scoreboard")
	float Score = 0.0f;

	/** Formatted score text for UI display (integral values without trailing .0) */
	UPROPERTY(BlueprintReadOnly, Category = "MNA|Scoreboard")
	FString ScoreText;

	/** Formatted latency text including quality indicator */
	UPROPERTY(BlueprintReadOnly, Category = "MNA|Scoreboard")
	FString LatencyStatusText;

	/** True if this player is currently marked as AFK */
	UPROPERTY(BlueprintReadOnly, Category = "MNA|Scoreboard")
	bool bIsAFK = false;

	/** True if this player is disconnected and their Pawn is retained in ReconnectGracePeriod */
	UPROPERTY(BlueprintReadOnly, Category = "MNA|Scoreboard")
	bool bIsDisconnectedGrace = false;

	/** Formatted online presence badge (e.g. "[AFK]", "[已准备]", "[断线保留 45s]", or empty) */
	UPROPERTY(BlueprintReadOnly, Category = "MNA|Scoreboard")
	FString OnlineStatusText;
};

/**
 * Pooled UObject row widget references reused across RefreshScoreboard ticks to eliminate per-tick GC churn.
 */
USTRUCT()
struct FMNA_ScoreboardPooledRowWidgets
{
	GENERATED_BODY()

	UPROPERTY(Transient)
	TObjectPtr<UBorder> RowBorder = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> IndexText = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> RoleText = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> NameText = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ScoreText = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> PingText = nullptr;
};

/**
 * Hold-Tab Multiplayer Scoreboard Widget.
 * Displays all connected players in the current session, their explicit [Server] / [Client] role badge,
 * persistent identity short tag, replicated player score, live network ping / latency status,
 * spectators, and disconnected players in ReconnectGracePeriod.
 */
UCLASS()
class MULTINETARCH_API UMNA_ScoreboardWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	/** Show the scoreboard overlay and start live ping refresh while held */
	UFUNCTION(BlueprintCallable, Category = "MNA|Scoreboard")
	void ShowScoreboard();

	/** Hide the scoreboard overlay and stop live ping timer */
	UFUNCTION(BlueprintCallable, Category = "MNA|Scoreboard")
	void HideScoreboard();

	UFUNCTION(BlueprintPure, Category = "MNA|Scoreboard")
	bool IsScoreboardVisible() const { return bScoreboardVisible; }

	/** Update the displayed toggle hotkey label in the scoreboard footer (defaults to "Tab") */
	UFUNCTION(BlueprintCallable, Category = "MNA|Scoreboard")
	void SetToggleKeyDisplayName(const FText& InKeyName);

	/** Rebuild visual player rows and header summary using pooled row widgets */
	UFUNCTION(BlueprintCallable, Category = "MNA|Scoreboard")
	void RefreshScoreboard();

	/** Build sorted scoreboard row data from current GameState->PlayerArray and ReconnectGracePeriod records */
	UFUNCTION(BlueprintCallable, Category = "MNA|Scoreboard", meta = (WorldContext = "WorldContextObject"))
	static void BuildScoreboardRows(const UObject* WorldContextObject, TArray<FMNA_ScoreboardRowData>& OutRows);

	/** Build a single row data entry for a given PlayerState */
	static FMNA_ScoreboardRowData MakeRowDataForPlayer(
		const APlayerState* PlayerState,
		bool bIsServerRole,
		bool bIsLocalPlayer,
		int32 RowNumber,
		bool bIsLobbyHost = false);

	/** Build a single row data entry for a disconnected player in ReconnectGracePeriod */
	static FMNA_ScoreboardRowData MakeRowDataForDisconnectedRecord(
		const FMNA_DisconnectedPawnRecord& GraceRecord,
		int32 RowNumber,
		float SavedScore = 0.0f);

	/** Format player score cleanly without trailing .0 for whole numbers */
	UFUNCTION(BlueprintPure, Category = "MNA|Scoreboard")
	static FString FormatScoreText(float InScore);

	/** Format ping in ms with quality tier label */
	UFUNCTION(BlueprintPure, Category = "MNA|Scoreboard")
	static FString FormatLatencyStatus(bool bIsServerRole, int32 PingMs);

protected:
	/** Customizable key label displayed in the scoreboard footer hint */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MNA|Scoreboard")
	FText ToggleKeyDisplayName;

private:
	void TryBindLobbyStateDelegates();
	void UnbindLobbyStateDelegates();
	void RefreshFooterHintText();
	FMNA_ScoreboardPooledRowWidgets& AcquirePooledRowWidget(int32 RowIndex);

	UFUNCTION()
	void HandleLobbyRosterChanged();

	UFUNCTION()
	void HandleDisconnectedGraceChanged(const TArray<FMNA_DisconnectedPawnRecord>& ActiveGraceRecords);

	UPROPERTY()
	TObjectPtr<UTextBlock> TitleText;

	UPROPERTY()
	TObjectPtr<UTextBlock> SummaryText;

	UPROPERTY()
	TObjectPtr<UScrollBox> PlayerRowsScrollBox;

	UPROPERTY()
	TObjectPtr<UVerticalBox> PlayerRowsBox;

	UPROPERTY()
	TObjectPtr<UTextBlock> FooterText;

	UPROPERTY(Transient)
	TArray<FMNA_ScoreboardPooledRowWidgets> PooledRowWidgets;

	TWeakObjectPtr<UMNA_LobbyStateComponent> BoundLobbyState;
	FTimerHandle PingRefreshTimerHandle;
	bool bScoreboardVisible = false;
};
