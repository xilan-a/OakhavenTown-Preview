// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Actors/MGC_GameModeBase.h"
#include "Types/MGC_JPTypes.h"
#include "MGC_JPGameMode.generated.h"

class AMGC_JPTable;
class UMGC_JPSettingSection;

/**
 * 《小丑扑克 JokerPoker》GameMode：4 席位打盲注，1 人即可开局（MinPlayersToStart=1）。
 * 规则在 FMGC_JPRules（纯 C++，牌桌 Tick 驱动）；一局一结算：
 * TotalScore 排名分组走框架 FMGC_MatchResult（Rank=分组序，同分组并列均为胜方）。
 */
UCLASS()
class MINIGAMECOLLECTION_API AMGC_JPGameMode : public AMGC_GameModeBase
{
	GENERATED_BODY()

public:
	AMGC_JPGameMode();

	virtual void Tick(float DeltaSeconds) override;
	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
	virtual void PostLogin(APlayerController* NewPlayer) override;
	virtual void HandleMatchHasStarted() override;

	// 框架断线契约（BUG-1）：断线=弃权，防断线玩家 bFinishedBlind 永假卡死全场
	virtual void HandleSeatDisconnected(int32 SeatIndex) override;
	virtual void HandleSeatReleased(int32 SeatIndex) override;

	UFUNCTION(BlueprintPure, Category = "MGC|JP")
	AMGC_JPTable* GetTable() const;

protected:
	virtual bool CanAutoStartMatch() const override;
	void SpawnTable();

	UFUNCTION()
	void HandleTableMatchFinished(const TArray<FMGC_JPRankGroup>& Ranking);

	const UMGC_JPSettingSection* Section = nullptr;
	TWeakObjectPtr<AMGC_JPTable> TablePtr;
};
