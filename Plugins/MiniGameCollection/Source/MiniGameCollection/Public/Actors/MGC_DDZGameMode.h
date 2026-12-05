// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Actors/MGC_GameModeBase.h"
#include "MGC_DDZGameMode.generated.h"

class AMGC_DDZTable;
class UMGC_DDZSettingSection;

/**
 * 《斗地主》GameMode：3 席位（0-2），凑齐 3 人自动开局（大厅入口流程同 Floor/Shooter/Chess）。
 * 规则在 FMGC_DDZState（纯 C++）；本类只做编排：开局生成牌桌 → 终局按席位净分框架结算。
 */
UCLASS()
class MINIGAMECOLLECTION_API AMGC_DDZGameMode : public AMGC_GameModeBase
{
	GENERATED_BODY()

public:
	AMGC_DDZGameMode();

	virtual void Tick(float DeltaSeconds) override;
	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
	virtual void PostLogin(APlayerController* NewPlayer) override;
	virtual void HandleMatchHasStarted() override;

	UFUNCTION(BlueprintPure, Category = "MGC|DDZ")
	AMGC_DDZTable* GetTable() const;

protected:
	virtual bool CanAutoStartMatch() const override;
	void SpawnTable();

	// ---------------- 断线兜底（BUG-1） ----------------

	/** 框架断线契约：玩家断线当下（比赛中）调用。记入断线集合，Tick 里轮到该席位时延迟代打 */
	virtual void HandleSeatDisconnected(int32 SeatIndex) override;

	/** 框架断线契约：断线宽限到期座位释放时调用。默认实现（全员断线则中止比赛）由框架提供，
	 *  DDZ 保留断线席位继续代打直到本局结束 */
	virtual void HandleSeatReleased(int32 SeatIndex) override;

	/** Tick 驱动：当前行动席位断线时延迟 ProxyActDelaySeconds 自动代打（Bidding 代不叫 / Playing 代过，过不了代最小单张） */
	void TickProxyPlayForDisconnectedSeats(float DeltaSeconds);

	/** 断线席位代打延迟秒数 */
	UPROPERTY(EditDefaultsOnly, Category = "MGC|DDZ|Disconnect", meta = (ClampMin = "0.1"))
	float ProxyActDelaySeconds = 2.f;

	/** 断线席位集合（宽限到期释放后仍保留，代打直到本局终局） */
	TArray<int32> DisconnectedSeats;

	/** 代打倒计时（<0 表示未在倒数；当前行动席位不在断线集合时复位） */
	float ProxyActCountdown = -1.f;

	UFUNCTION()
	void HandleTableGameOver(const TArray<int32>& Scores, int32 WinnerPlayer);

	const UMGC_DDZSettingSection* Section = nullptr;
	TWeakObjectPtr<AMGC_DDZTable> TablePtr;
};
