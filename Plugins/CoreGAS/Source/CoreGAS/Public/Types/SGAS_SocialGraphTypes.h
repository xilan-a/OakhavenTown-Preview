// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Types/CGAS_Tags.h"
#include "SGAS_SocialGraphTypes.generated.h"

/**
 * SimGAS 统一有向社会关系图的量化维度轴。
 */
UENUM(BlueprintType)
enum class ESGAS_SocialAxis : uint8
{
	/** 好感度 [-100, +100]，惰性向 0 衰减 */
	Affinity  UMETA(DisplayName = "好感度 (Affinity)"),

	/** 信任度 [0, 100] */
	Trust     UMETA(DisplayName = "信任度 (Trust)"),

	/** 畏惧度 [0, 100]，惰性向 0 衰减 */
	Fear      UMETA(DisplayName = "畏惧度 (Fear)"),

	/** 有符号债务金币（>0 表示目标欠源方钱，<0 表示源方欠目标钱） */
	DebtCoins UMETA(DisplayName = "债务金币 (DebtCoins)")
};

/**
 * SimGAS 统一有向社会关系边（SourceEntityId -> TargetEntityId）。
 * 玩家与 NPC 均以统一 FName EntityId 参与图结构，100% 平权；
 * 支持按 SimTime 惰性衰减，避免每帧全图 Tick。
 */
USTRUCT(BlueprintType)
struct COREGAS_API FSGAS_SocialEdge
{
	GENERATED_BODY()

	/** 标准 1 个模拟日对应的 SimTime 秒数（默认 86400s） */
	static constexpr double DefaultSecondsPerSimDay = 86400.0;

	/** 关系源实体 ID（玩家或 NPC 逻辑 ID） */
	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "SimGAS|SocialGraph",
		meta = (DisplayName = "源实体 ID"))
	FName SourceEntityId = NAME_None;

	/** 关系目标实体 ID（玩家或 NPC 逻辑 ID） */
	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "SimGAS|SocialGraph",
		meta = (DisplayName = "目标实体 ID"))
	FName TargetEntityId = NAME_None;

	/** 好感度 [-100, +100]，随时间惰性向 0 衰减 */
	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "SimGAS|SocialGraph",
		meta = (DisplayName = "好感度 (Affinity)", ClampMin = "-100.0", ClampMax = "100.0"))
	float Affinity = 0.0f;

	/** 信任度 [0, 100] */
	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "SimGAS|SocialGraph",
		meta = (DisplayName = "信任度 (Trust)", ClampMin = "0.0", ClampMax = "100.0"))
	float Trust = 50.0f;

	/** 畏惧度 [0, 100]，随时间惰性向 0 衰减 */
	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "SimGAS|SocialGraph",
		meta = (DisplayName = "畏惧度 (Fear)", ClampMin = "0.0", ClampMax = "100.0"))
	float Fear = 0.0f;

	/** 有符号债务金币（>0 表示目标欠源方，<0 表示源方欠目标） */
	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "SimGAS|SocialGraph",
		meta = (DisplayName = "债务金币 (DebtCoins)"))
	int32 DebtCoins = 0;

	/** 关系标签集合（仅限 Sim.Relation.*） */
	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "SimGAS|SocialGraph",
		meta = (Categories = "Sim.Relation", DisplayName = "关系标签"))
	FGameplayTagContainer RelationTags;

	/** 上次权威写入或惰性结清时的 SimTime（秒） */
	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "SimGAS|SocialGraph",
		meta = (DisplayName = "上次更新 SimTime (s)"))
	double LastUpdatedSimTime = 0.0;

	/** 好感度每模拟日向 0 衰减的幅度 */
	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "SimGAS|SocialGraph",
		meta = (DisplayName = "好感日衰减速率", ClampMin = "0.0", ClampMax = "100.0"))
	float AffinityDecayPerSimDay = 2.0f;

	/** 畏惧度每模拟日向 0 衰减的幅度 */
	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "SimGAS|SocialGraph",
		meta = (DisplayName = "畏惧日衰减速率", ClampMin = "0.0", ClampMax = "100.0"))
	float FearDecayPerSimDay = 4.0f;

	/** 有效边校验：源与目标均不可为空且不能构成自环 */
	FORCEINLINE bool IsValidEdge() const
	{
		return !SourceEntityId.IsNone() && !TargetEntityId.IsNone() && SourceEntityId != TargetEntityId;
	}

	/** 原地清洗非法浮点与越界数值 */
	void SanitizeInPlace()
	{
		Affinity = FMath::IsFinite(Affinity) ? FMath::Clamp(Affinity, -100.0f, 100.0f) : 0.0f;
		Trust = FMath::IsFinite(Trust) ? FMath::Clamp(Trust, 0.0f, 100.0f) : 50.0f;
		Fear = FMath::IsFinite(Fear) ? FMath::Clamp(Fear, 0.0f, 100.0f) : 0.0f;
		LastUpdatedSimTime = FMath::IsFinite(LastUpdatedSimTime) ? FMath::Max(0.0, LastUpdatedSimTime) : 0.0;
		AffinityDecayPerSimDay = FMath::IsFinite(AffinityDecayPerSimDay) ? FMath::Clamp(AffinityDecayPerSimDay, 0.0f, 100.0f) : 2.0f;
		FearDecayPerSimDay = FMath::IsFinite(FearDecayPerSimDay) ? FMath::Clamp(FearDecayPerSimDay, 0.0f, 100.0f) : 4.0f;
	}

	/**
	 * 基于目标 SimTime 执行 O(1) 惰性衰减求值：
	 * - Affinity 双向朝 0.0 收敛（不越过 0.0）；
	 * - Fear 单向朝 0.0 收敛；
	 * - Trust 与 DebtCoins 保持不变。
	 */
	FSGAS_SocialEdge EvaluateAtSimTime(
		double CurrentSimTime,
		double SecondsPerSimDay = DefaultSecondsPerSimDay,
		float DecayScale = 1.0f) const
	{
		FSGAS_SocialEdge Result = *this;
		Result.SanitizeInPlace();

		if (!FMath::IsFinite(CurrentSimTime) || CurrentSimTime <= Result.LastUpdatedSimTime) return Result;
		if (!FMath::IsFinite(SecondsPerSimDay) || SecondsPerSimDay <= 0.0) return Result;
		if (!FMath::IsFinite(DecayScale) || DecayScale <= 0.0f) return Result;

		const double ElapsedSimDays = (CurrentSimTime - Result.LastUpdatedSimTime) / SecondsPerSimDay;
		if (ElapsedSimDays <= 0.0) return Result;

		const double RawAffinityStep = ElapsedSimDays * static_cast<double>(Result.AffinityDecayPerSimDay) * static_cast<double>(DecayScale);
		const float AffinityStep = static_cast<float>(FMath::Clamp(RawAffinityStep, 0.0, 200.0));
		if (Result.Affinity > 0.0f)
		{
			Result.Affinity = FMath::Max(0.0f, Result.Affinity - AffinityStep);
		}
		else if (Result.Affinity < 0.0f)
		{
			Result.Affinity = FMath::Min(0.0f, Result.Affinity + AffinityStep);
		}

		const double RawFearStep = ElapsedSimDays * static_cast<double>(Result.FearDecayPerSimDay) * static_cast<double>(DecayScale);
		const float FearStep = static_cast<float>(FMath::Clamp(RawFearStep, 0.0, 100.0));
		if (Result.Fear > 0.0f)
		{
			Result.Fear = FMath::Max(0.0f, Result.Fear - FearStep);
		}

		Result.LastUpdatedSimTime = CurrentSimTime;
		Result.SanitizeInPlace();
		return Result;
	}

	/**
	 * 计算关系恩怨张力 / 显著度得分（用于自主规划脑与检索排序）。
	 * 敌意、高畏惧、信任破裂、大额债务与冲突标签权重更高，中性默契关系返回 0。
	 */
	float ComputeTensionScore() const
	{
		const float SafeAffinity = FMath::IsFinite(Affinity) ? FMath::Clamp(Affinity, -100.0f, 100.0f) : 0.0f;
		const float SafeTrust = FMath::IsFinite(Trust) ? FMath::Clamp(Trust, 0.0f, 100.0f) : 50.0f;
		const float SafeFear = FMath::IsFinite(Fear) ? FMath::Clamp(Fear, 0.0f, 100.0f) : 0.0f;

		float Score = 0.0f;
		Score += (SafeAffinity < 0.0f) ? (-SafeAffinity * 1.25f) : (SafeAffinity * 0.75f);
		Score += SafeFear;
		Score += (SafeTrust < 50.0f) ? ((50.0f - SafeTrust) * 0.6f) : ((SafeTrust - 50.0f) * 0.2f);
		Score += FMath::Min(100.0f, static_cast<float>(FMath::Abs(static_cast<int64>(DebtCoins))) * 0.75f);

		if (RelationTags.HasTagExact(CGAS_Tags::Sim::Relation::Enemy.GetTag()) ||
			RelationTags.HasTagExact(CGAS_Tags::Sim::Relation::WantedCriminal.GetTag()))
		{
			Score += 25.0f;
		}
		if (RelationTags.HasTagExact(CGAS_Tags::Sim::Relation::Rival.GetTag()) ||
			RelationTags.HasTagExact(CGAS_Tags::Sim::Relation::Debtor.GetTag()))
		{
			Score += 15.0f;
		}
		if (RelationTags.HasTagExact(CGAS_Tags::Sim::Relation::TrustedAlly.GetTag()) ||
			RelationTags.HasTagExact(CGAS_Tags::Sim::Relation::Family.GetTag()) ||
			RelationTags.HasTagExact(CGAS_Tags::Sim::Relation::Employer.GetTag()))
		{
			Score += 10.0f;
		}
		if (RelationTags.HasTagExact(CGAS_Tags::Sim::Relation::Friend.GetTag()))
		{
			Score += 5.0f;
		}

		return Score;
	}

	/** 比较核心关系状态是否一致（忽略 LastUpdatedSimTime 时间戳差异） */
	bool HasSameSocialState(const FSGAS_SocialEdge& Other) const
	{
		return SourceEntityId == Other.SourceEntityId
			&& TargetEntityId == Other.TargetEntityId
			&& FMath::IsNearlyEqual(Affinity, Other.Affinity, KINDA_SMALL_NUMBER)
			&& FMath::IsNearlyEqual(Trust, Other.Trust, KINDA_SMALL_NUMBER)
			&& FMath::IsNearlyEqual(Fear, Other.Fear, KINDA_SMALL_NUMBER)
			&& DebtCoins == Other.DebtCoins
			&& RelationTags == Other.RelationTags;
	}
};

/**
 * 社会关系增量修改载荷（权威端原子叠加至目标有向边）。
 */
USTRUCT(BlueprintType)
struct COREGAS_API FSGAS_SocialEdgeDelta
{
	GENERATED_BODY()

	/** 好感度增量 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SimGAS|SocialGraph",
		meta = (DisplayName = "好感度增量"))
	float AffinityDelta = 0.0f;

	/** 信任度增量 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SimGAS|SocialGraph",
		meta = (DisplayName = "信任度增量"))
	float TrustDelta = 0.0f;

	/** 畏惧度增量 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SimGAS|SocialGraph",
		meta = (DisplayName = "畏惧度增量"))
	float FearDelta = 0.0f;

	/** 债务金币增量（>0 增加目标欠源方债务，<0 偿还或反向欠债） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SimGAS|SocialGraph",
		meta = (DisplayName = "债务金币增量"))
	int32 DebtCoinsDelta = 0;

	/** 新增的关系标签（仅限 Sim.Relation.*） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SimGAS|SocialGraph",
		meta = (Categories = "Sim.Relation", DisplayName = "新增关系标签"))
	FGameplayTagContainer TagsToAdd;

	/** 移除的关系标签（仅限 Sim.Relation.*） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SimGAS|SocialGraph",
		meta = (Categories = "Sim.Relation", DisplayName = "移除关系标签"))
	FGameplayTagContainer TagsToRemove;

	FORCEINLINE bool IsNoOp() const
	{
		return FMath::IsNearlyZero(AffinityDelta)
			&& FMath::IsNearlyZero(TrustDelta)
			&& FMath::IsNearlyZero(FearDelta)
			&& DebtCoinsDelta == 0
			&& TagsToAdd.IsEmpty()
			&& TagsToRemove.IsEmpty();
	}
};
