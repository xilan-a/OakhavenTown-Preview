// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Engine/TimerHandle.h"
#include "Types/MGC_FloorTypes.h"
#include "MGC_FloorArena.generated.h"

class AMGC_FloorTile;
class AMGC_PlayerStart;
struct FMGC_TileTriggerNet;

/**
 * 《地板消失》竞技场：两端（服务器与各客户端）各自本地生成同一布局的地砖，
 * 因此地砖无需复制，网络层只同步触发三元组。
 * 复制本 Actor 以让所有端都存在；Config 为唯一参数源（服务器值复制到客户端）。
 * 同时按外圈生成席位出生点（SeatIndex + MGCSeat<N> 标签），供框架对号入座。
 */
UCLASS(Blueprintable)
class MINIGAMECOLLECTION_API AMGC_FloorArena : public AActor
{
	GENERATED_BODY()

public:
	AMGC_FloorArena();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** 规则与表现共用的参数（服务器值复制到客户端） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, ReplicatedUsing = OnRep_Config, Category = "MGC|Floor")
	FMGC_FloorConfig Config;

	/** 席位出生点数量（沿外圈均布；与房间 MaxSeats 对齐） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Floor")
	int32 NumSeatStarts = 8;

	/** 按当前配置（重）建地砖网格与席位出生点；幂等 */
	UFUNCTION(BlueprintCallable, Category = "MGC|Floor")
	void BuildArena();

	UFUNCTION(BlueprintPure, Category = "MGC|Floor")
	int32 GetTileCount() const { return Tiles.Num(); }

	/** 按 TileId 取本地地砖 */
	UFUNCTION(BlueprintPure, Category = "MGC|Floor")
	AMGC_FloorTile* GetTileById(int32 TileId) const;

	/** 应用一条触发三元组（GameState 桥接调用，含服务器本端与客户端 OnRep 两条路径） */
	void ApplyTriggerNet(int32 TileId, float TriggerTime, float Delay);

	/** 世界内查找竞技场（单场一池，取第一个） */
	static AMGC_FloorArena* Get(const UObject* WorldContextObject);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UFUNCTION()
	void OnRep_Config();

	void HandleNetTileTriggered(const FMGC_TileTriggerNet& Trigger);
	void BindToGameState();

	/** BindToGameState 的定时重试入口（0.5s 一次，最多 MaxGameStateBindRetries 次） */
	void RetryBindToGameState();

	/** 已建标记（两端 BeginPlay / 客户端 OnRep_Config 触发，幂等） */
	void BuildArenaIfNeeded();

	// ---------------- 本地播报（纯表现：两端同构消费 GS 复制委托，专服跳过） ----------------

	/** 倒计时 3-2-1 大数字 + 猝死预警（比赛时钟整秒回调；服务端本端每帧、客户端 OnRep） */
	UFUNCTION()
	void HandleMatchClockUpdated(int32 SyncedMatchSeconds);

	/** GO! 播报（仅本地亲历 Countdown → Playing 转换时） */
	UFUNCTION()
	void HandleFloorPhaseChanged(EMGC_FloorPhase NewPhase);

	/** OUT! / LEFT: N / ELIMINATED 播报（淘汰集合变化；参数为全量席位号数组） */
	UFUNCTION()
	void HandleEliminatedSeatsChanged(const TArray<int32>& EliminatedSeats);

	/** 场地中心播报（HeightBonus 抬升锚点，供与短驻留文字错层） */
	void AnnounceCenter(const FText& Text, const FLinearColor& Color, float LifeSeconds, float RiseSpeed, float WorldSize, float HeightBonus = 0.f) const;

	/** 任意位置播报（纯本地表现；专服无观众直接跳过） */
	void AnnounceAt(const FVector& Location, const FText& Text, const FLinearColor& Color, float LifeSeconds, float RiseSpeed, float WorldSize) const;

	/** 剩余存活席位号（非空席位且不在淘汰集合中，与规则层存活集合同构；Room 不可用返回 INDEX_NONE） */
	int32 ComputeAliveCount(const TArray<int32>& EliminatedSeats) const;

	/** 场地中心播报锚点高度（砖盘顶面上方） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Floor|Announcer", meta = (ClampMin = "0.0"))
	float CenterAnnounceHeight = 260.f;

	/** 播报文字统一字号倍率 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Floor|Announcer", meta = (ClampMin = "0.1", ClampMax = "10.0"))
	float AnnounceTextScale = 1.f;

	/** 播报去重：最近一次播报的阶段（绑定时对齐 GS 当前值） */
	EMGC_FloorPhase LastAnnouncedPhase = EMGC_FloorPhase::Countdown;

	/** 播报去重：已播报的淘汰条数（绑定时对齐 GS 已有历史，晚加入/重连不重播） */
	int32 AnnouncedEliminatedCount = 0;

	/** 播报去重：上一只倒计时数字（每秒一跳） */
	int32 LastCountdownNumber = 0;

	/** 猝死预警一次性门 */
	bool bSuddenDeathAnnounced = false;

	UPROPERTY()
	TArray<TObjectPtr<AMGC_FloorTile>> Tiles;

	UPROPERTY()
	TArray<TObjectPtr<AMGC_PlayerStart>> SeatStarts;

	bool bBuilt = false;
	bool bBoundToGameState = false;

	/** 附注 A 加固：GameState 绑定失败重试定时器与计数（防无限重试） */
	FTimerHandle GameStateBindRetryTimer;
	int32 GameStateBindRetryCount = 0;
	static constexpr int32 MaxGameStateBindRetries = 10;
};
