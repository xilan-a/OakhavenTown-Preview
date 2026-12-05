// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Actors/MGC_GameModeBase.h"
#include "MGC_BlackjackGameMode.generated.h"

class AMGC_BlackjackTable;
class UMGC_BlackjackSettingSection;

/**
 * 《21点》GameMode：最多 5 席位 vs 庄家，1 人即可开局（MinPlayersToStart=1）。
 * 规则在 FMGC_BlackjackState（纯 C++）；一局一结算：净分走框架 FMGC_MatchResult。
 */
UCLASS()
class MINIGAMECOLLECTION_API AMGC_BlackjackGameMode : public AMGC_GameModeBase
{
	GENERATED_BODY()

public:
	AMGC_BlackjackGameMode();

	virtual void Tick(float DeltaSeconds) override;
	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
	virtual void HandleMatchHasStarted() override;

	UFUNCTION(BlueprintPure, Category = "MGC|BJ")
	AMGC_BlackjackTable* GetTable() const;

protected:
	virtual bool CanAutoStartMatch() const override;
	void SpawnTable();

	/** 框架断线契约（BUG-1）：Betting 阶段跳过该席位下注 / PlayerTurns 阶段强制停牌，防止整局卡死 */
	virtual void HandleSeatDisconnected(int32 SeatIndex) override;

	UFUNCTION()
	void HandleRoundOver(const TArray<int32>& Net);

	const UMGC_BlackjackSettingSection* Section = nullptr;
	TWeakObjectPtr<AMGC_BlackjackTable> TablePtr;
};
