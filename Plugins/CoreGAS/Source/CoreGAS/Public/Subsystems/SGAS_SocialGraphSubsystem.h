// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Types/SGAS_SocialGraphTypes.h"
#include "SGAS_SocialGraphSubsystem.generated.h"

/** 原生委托：任意有向社会关系边发生权威变更时触发 */
DECLARE_MULTICAST_DELEGATE_FiveParams(
	FSGAS_OnSocialEdgeChangedNative,
	FName /*SourceId*/,
	FName /*TargetId*/,
	const FSGAS_SocialEdge& /*OldEdge*/,
	const FSGAS_SocialEdge& /*NewEdge*/,
	FName /*Reason*/);

/** 原生委托：任意关系边跨越关键情绪/债务阈值时触发（事件驱动唤醒下游，零轮询） */
DECLARE_MULTICAST_DELEGATE_FiveParams(
	FSGAS_OnSocialThresholdCrossedNative,
	FName /*SourceId*/,
	FName /*TargetId*/,
	ESGAS_SocialAxis /*Axis*/,
	float /*NewValue*/,
	FName /*ThresholdId*/);

/**
 * CoreGAS/SimGAS 一等公民统一有向社会关系图子系统（Single Source of Truth）。
 *
 * 设计契约：
 * - 玩家与 NPC 统一以 FName EntityId 参与（100% 平权）；
 * - 所有变更严格服务端权威（NM_Client 拒绝写入，支持测试注入权威覆写）；
 * - 零每帧全图 Tick，基于 USGAS_SimulationSubsystem::GetCurrentSimTime() 惰性求值衰减；
 * - 实时响应 UCGAS_DeveloperSettings::GetActiveConfig()（bEnableSimGASSimulation / GlobalSimDecayRateScale / bEnablePersistence）。
 */
UCLASS()
class COREGAS_API USGAS_SocialGraphSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	// ---- 内置阈值常量与标识 ----
	static constexpr float Threshold_HostileGrudge_Affinity = -45.0f;
	static constexpr float Threshold_CloseAlly_Affinity = 60.0f;
	static constexpr float Threshold_Intimidated_Fear = 65.0f;
	static constexpr int32 Threshold_HighDebt_Coins = 40;
	static constexpr float Threshold_TrustBroken_Trust = 20.0f;

	static const FName ThresholdId_HostileGrudge;
	static const FName ThresholdId_CloseAlly;
	static const FName ThresholdId_Intimidated;
	static const FName ThresholdId_HighDebt;
	static const FName ThresholdId_TrustBroken;

	// ---- UWorldSubsystem lifecycle ----
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** 快速获取当前世界对应的社会关系图子系统 */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|SocialGraph",
		meta = (WorldContext = "WorldContextObject"))
	static USGAS_SocialGraphSubsystem* Get(const UObject* WorldContextObject);

	/** 校验当前世界是否拥有社会关系图写权限（NM_Client 返回 false） */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|SocialGraph")
	bool HasSocialGraphAuthority() const;

#if WITH_DEV_AUTOMATION_TESTS
	/** 自动化测试专用：覆写权限判定（例如模拟 NM_Client 拒绝写入） */
	void SetAuthorityOverrideForTests(TOptional<bool> bInHasAuthorityOverride);
#endif

	// ---- 只读查询 API ----

	/** 查询 Source -> Target 有向关系边（自动按当前 SimTime 执行惰性衰减；不存在时返回中性默认边） */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|SocialGraph")
	FSGAS_SocialEdge GetEdge(FName SourceEntityId, FName TargetEntityId) const;

	/** 检查是否已持久化记录 Source -> Target 关系边 */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|SocialGraph")
	bool HasEdge(FName SourceEntityId, FName TargetEntityId) const;

	/** 检查指定源实体是否存在任意外发关系边 */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|SocialGraph")
	bool HasAnyRelations(FName SourceEntityId) const;

	/** 获取某实体按恩怨张力或目标字典序排列的外发关系边列表（均经 SimTime 惰性求值） */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|SocialGraph")
	TArray<FSGAS_SocialEdge> GetRelationsForEntity(FName SourceEntityId, int32 MaxCount = 8, bool bSortByTension = true) const;

	/** 获取当前图中已记录的有向关系边总数 */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|SocialGraph")
	int32 GetTotalEdgeCount() const;

	// ---- 服务端权威写入 API ----

	/** 服务端权威：直接覆写指定有向关系边并按需广播变更与阈值跨越事件 */
	UFUNCTION(BlueprintCallable, Category = "SimGAS|SocialGraph")
	bool SetEdgeAuthoritative(const FSGAS_SocialEdge& Edge, FName Reason = NAME_None);

	/** 服务端权威：先按当前 SimTime 结清惰性衰减，再原子叠加增量并广播变更与阈值跨越事件 */
	UFUNCTION(BlueprintCallable, Category = "SimGAS|SocialGraph")
	FSGAS_SocialEdge ModifyEdgeAuthoritative(
		FName SourceEntityId,
		FName TargetEntityId,
		const FSGAS_SocialEdgeDelta& Delta,
		FName Reason = NAME_None);

	/** 服务端权威：移除指定有向关系边 */
	UFUNCTION(BlueprintCallable, Category = "SimGAS|SocialGraph")
	bool RemoveEdgeAuthoritative(FName SourceEntityId, FName TargetEntityId, FName Reason = NAME_None);

	// ---- 存档序列化与清理 API ----

	/** 导出全图关系边（经当前 SimTime 惰性结清并按确定性键排序，供 SaveGame 持久化） */
	UFUNCTION(BlueprintCallable, Category = "SimGAS|SocialGraph")
	void ExportEdgesForSave(TArray<FSGAS_SocialEdge>& OutEdges) const;

	/** 服务端权威：从存档快照导入全图关系边（替换现有表，不触发误报阈值唤醒） */
	UFUNCTION(BlueprintCallable, Category = "SimGAS|SocialGraph")
	void ImportEdgesFromSave(const TArray<FSGAS_SocialEdge>& InEdges);

	/** 服务端权威：清空全部社会关系边 */
	UFUNCTION(BlueprintCallable, Category = "SimGAS|SocialGraph")
	void ClearAllEdges();

	/** 配置 1 个模拟日对应的 SimTime 秒数（默认 86400s） */
	UFUNCTION(BlueprintCallable, Category = "SimGAS|SocialGraph")
	void SetSecondsPerSimDay(double InSecondsPerSimDay);

	/** 获取 1 个模拟日对应的 SimTime 秒数 */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|SocialGraph")
	double GetSecondsPerSimDay() const { return SecondsPerSimDay; }

	// ---- 原生 C++ 事件委托 ----

	/** 边变更原生委托 */
	FSGAS_OnSocialEdgeChangedNative OnSocialEdgeChangedNative;

	/** 阈值跨越原生委托（HostileGrudge / CloseAlly / Intimidated / HighDebt / TrustBroken） */
	FSGAS_OnSocialThresholdCrossedNative OnSocialThresholdCrossedNative;

private:
	double ResolveCurrentSimTime() const;
	float ResolveEffectiveDecayScale() const;
	FSGAS_SocialEdge MakeNeutralEdge(FName SourceEntityId, FName TargetEntityId, double CurrentSimTime) const;
	void BroadcastThresholdCrossings(const FSGAS_SocialEdge& OldEdge, const FSGAS_SocialEdge& NewEdge);

	/** 按 SourceEntityId 索引的邻接映射表：SourceEntityId -> (TargetEntityId -> Edge) */
	TMap<FName, TMap<FName, FSGAS_SocialEdge>> EdgesBySource;

	/** 1 个模拟日对应的 SimTime 秒数 */
	double SecondsPerSimDay = FSGAS_SocialEdge::DefaultSecondsPerSimDay;

#if WITH_DEV_AUTOMATION_TESTS
	TOptional<bool> AuthorityOverrideForTests;
#endif
};
