// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "Types/SGAS_StatTypes.h"
#include "SGAS_StatRegistry.generated.h"

class UTexture2D;
class UCGAS_AttributeDefinition;

/**
 * 策划配置的单条 Sim Stat 属性定义 (WP3.2)
 * 热数据 (0..255 字节值) 存储在 FSGAS_RuntimeStats 中；冷数据 (显示名、平衡数值、衰减速率、同步配置) 存储在此。
 */
USTRUCT(BlueprintType)
struct COREGAS_API FSGAS_StatConfig
{
	GENERATED_BODY()

	/** 属性标识符 (GameplayTag: Sim.Stat.*) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "SimGAS|属性配置",
		meta = (DisplayName = "属性标识 (StatId)", Categories = "Sim.Stat"))
	FSGAS_StatId StatId;

	/** 本地化展示名称 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "SimGAS|属性配置",
		meta = (DisplayName = "显示名称", ToolTip = "Details / HUD 上展示的属性名"))
	FText DisplayName;

	/** 属性图标 (HUD 或调试界面使用，可空) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "SimGAS|属性配置",
		meta = (DisplayName = "图标", ToolTip = "HUD / 调试界面用的属性图标 (可空)"))
	TObjectPtr<UTexture2D> Icon = nullptr;

	/** 属性钳位上限 (0-255) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "SimGAS|属性配置",
		meta = (DisplayName = "最大值", ToolTip = "属性钳位上限 (0-255)", ClampMin = "0", ClampMax = "255"))
	uint8 MaxValue = 255;

	/** 初始默认数值 (0-255) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "SimGAS|属性配置",
		meta = (DisplayName = "初始值", ToolTip = "初始化时写入的初始数值", ClampMin = "0", ClampMax = "255"))
	uint8 DefaultValue = 100;

	/**
	 * 每分钟净变化量 (正数=回升, 负数=衰减; 支持亚整数浮点速率)
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "SimGAS|属性配置",
		meta = (DisplayName = "每分钟衰减", ToolTip = "正数=回升, 负数=衰减; 支持亚整数速率 (如 -0.5/分钟)"))
	float DecayPerMinute = 0.f;

	/**
	 * 兼容关联标签 (Sim.Stat.* 命名空间下的 Tag)
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "SimGAS|属性配置",
		meta = (DisplayName = "绑定标签", ToolTip = "Sim.Stat.* 命名空间下的 Tag, 用于按 Tag 反查 Stat", Categories = "Sim.Stat"))
	FGameplayTag AssociatedTag;

	/** 是否将本属性的外推速率同步给客户端 (WP3.2/WP5.6; 为 false 时 SyncExtrapolatedStats 将跳过本属性) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "SimGAS|网络同步",
		meta = (DisplayName = "是否同步客户端外推", ToolTip = "若为 true，该属性的衰减外推锚点将同步至客户端；基础 RuntimeStats 32B 块仍保持整块低开销传输。"))
	bool bReplicateToClient = true;

	/** 预留元数据：客户端量化档位 (当前 FSGAS_RuntimeStats 固定按 32B 原始字节块高速传输，本字段仅作策划元信息预留，未启用位压缩) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "SimGAS|网络同步",
		meta = (DisplayName = "客户端量化档位 (预留)", ToolTip = "预留元信息 (0..8)：当前 FSGAS_RuntimeStats 以 32 字节定长块整块 NetSerialize 传输，运行时暂不执行按位量化。", ClampMin = "0", ClampMax = "8"))
	uint8 QuantizationBits = 0;

	/** 持久化的固化物理槽位索引 (INDEX_NONE 表示尚未固化，同步时自动分配 13..31 空闲槽并写回，防止新增/重命名破坏存量存档) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "SimGAS|属性配置",
		meta = (DisplayName = "固化槽位索引 (FixedSlotIndex)", ToolTip = "-1 (INDEX_NONE) 表示自动分配空闲槽位；0..12 为旧枚举保留，自定义属性固化在 13..31 以保证存档向后兼容。", ClampMin = "-1", ClampMax = "31"))
	int32 FixedSlotIndex = INDEX_NONE;

	/** 运行时解析后的物理槽位索引 (0..31, 0..12 为旧版枚举保留, 255 表示未分配) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "SimGAS|属性配置",
		meta = (DisplayName = "当前槽位索引 (SlotIndex)"))
	uint8 SlotIndex = 0;

	/** 关联的通用属性定义资产 (WP3.1/3.2 资产化联动，可空) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "SimGAS|属性配置",
		meta = (DisplayName = "关联属性定义", ToolTip = "可选关联的通用 AttributeDefinition 资产"))
	TSoftObjectPtr<UCGAS_AttributeDefinition> AttributeDefinition;
};

/**
 * SimGAS 属性注册表资产 (PrimaryDataAsset) (WP3.2)
 * 以 FSGAS_StatId 为键管理所有轻量级属性的定义、衰减与网络同步配置，
 * 同时向下完整兼容旧版基于 ESGAS_Stat 的直接访问。
 */
UCLASS(BlueprintType)
class COREGAS_API USGAS_StatRegistry : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	USGAS_StatRegistry();

	virtual FPrimaryAssetId GetPrimaryAssetId() const override;

	/** 新版基于 FSGAS_StatId 的属性定义配置表 (主数据源) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "SimGAS|属性表",
		meta = (DisplayName = "属性定义表 (StatId)"))
	TMap<FSGAS_StatId, FSGAS_StatConfig> IdStatConfigs;

	/** 旧版基于 ESGAS_Stat 枚举的属性映射表 (兼容层与同步缓存) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "SimGAS|属性表",
		meta = (DisplayName = "属性配置映射 (旧版枚举)"))
	TMap<ESGAS_Stat, FSGAS_StatConfig> StatConfigs;

	// ---------- 核心 FSGAS_StatId 查询接口 (WP3.2) ----------

	/** 根据 StatId 获取属性配置，若缺失返回默认兜底配置 */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|属性表")
	const FSGAS_StatConfig& GetConfigById(FSGAS_StatId StatId) const;

	/** 查询是否注册了指定 StatId */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|属性表")
	bool HasStat(FSGAS_StatId StatId) const;

	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|属性表")
	uint8 GetDefaultValueById(FSGAS_StatId StatId) const { return GetConfigById(StatId).DefaultValue; }

	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|属性表")
	uint8 GetMaxValueById(FSGAS_StatId StatId) const { return GetConfigById(StatId).MaxValue; }

	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|属性表")
	float GetDecayPerMinuteById(FSGAS_StatId StatId) const { return GetConfigById(StatId).DecayPerMinute; }

	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|属性表")
	bool ShouldReplicate(FSGAS_StatId StatId) const { return GetConfigById(StatId).bReplicateToClient; }

	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|属性表")
	uint8 GetQuantizationBits(FSGAS_StatId StatId) const { return GetConfigById(StatId).QuantizationBits; }

	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|属性表")
	void GetAllStatIds(TArray<FSGAS_StatId>& OutIds) const;

	// ---------- 兼容旧版 ESGAS_Stat 查询接口 ----------

	/** 获取指定旧版枚举的属性配置 */
	const FSGAS_StatConfig& GetConfig(ESGAS_Stat Stat) const;

	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|属性表")
	uint8 GetDefaultValue(ESGAS_Stat Stat) const { return GetConfig(Stat).DefaultValue; }

	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|属性表")
	uint8 GetMaxValue(ESGAS_Stat Stat) const { return GetConfig(Stat).MaxValue; }

	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|属性表")
	float GetDecayPerMinute(ESGAS_Stat Stat) const { return GetConfig(Stat).DecayPerMinute; }

	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|属性表")
	FGameplayTag GetAssociatedTag(ESGAS_Stat Stat) const { return GetConfig(Stat).AssociatedTag; }

	/** 反查标签对应的旧版枚举 (若无匹配返回 ESGAS_Stat::MAX_STATS) */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|属性表")
	ESGAS_Stat FindStatByTag(UPARAM(meta = (Categories = "Sim.Stat")) FGameplayTag Tag) const;

	/** 获取指定 StatId 对应的槽位索引 (0..31, 255 为无效) */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|属性表")
	uint8 GetSlotIndex(FSGAS_StatId StatId) const;

	bool TryGetSlotIndex(FSGAS_StatId StatId, uint8& OutSlot) const;

	/** 获取指定物理槽位索引对应的属性配置 (0..31)，若无效返回 nullptr */
	const FSGAS_StatConfig* GetConfigBySlot(uint8 SlotIndex) const;

	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|属性表")
	bool TryGetConfigBySlot(uint8 SlotIndex, FSGAS_StatConfig& OutConfig) const
	{
		if (const FSGAS_StatConfig* Cfg = GetConfigBySlot(SlotIndex))
		{
			OutConfig = *Cfg;
			return true;
		}
		return false;
	}

	/** 同步 IdStatConfigs 与 StatConfigs 并重建缓存（尊重已有 FixedSlotIndex 固化槽位） */
	UFUNCTION(BlueprintCallable, Category = "SimGAS|属性表")
	void SyncAndRebuildCache();

#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif
	virtual void PostLoad() override;
	virtual void PostInitProperties() override;

private:
	/** 成员级安全兜底默认配置（由 UObject 生命周期托管，规避局部 static 含 FText 退出析构风险） */
	UPROPERTY(Transient)
	FSGAS_StatConfig FallbackDefaultConfig;

	/** 运行时 StatId 到物理槽位索引的映射 */
	UPROPERTY(Transient)
	TMap<FSGAS_StatId, uint8> StatIdToSlotMap;

	/** 运行时物理槽位索引到 StatId 的映射 */
	UPROPERTY(Transient)
	TMap<uint8, FSGAS_StatId> SlotToStatIdMap;
};
