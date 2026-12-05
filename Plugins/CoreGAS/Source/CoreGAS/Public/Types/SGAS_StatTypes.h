// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "SGAS_StatTypes.generated.h"

COREGAS_API DECLARE_LOG_CATEGORY_EXTERN(LogSimGAS, Log, All);

/**
 * SimGAS lightweight stat identifier (Legacy Enum, Deprecated for new authoring).
 * Retained for packed contiguous byte storage inside FSGAS_RuntimeStats (slots 0..12).
 * Use FSGAS_StatId for new configuration, ClassInfo, and Profiles.
 */
UENUM(BlueprintType)
enum class ESGAS_Stat : uint8
{
	Hunger              UMETA(DisplayName = "饥饿"),
	Thirst              UMETA(DisplayName = "口渴"),
	Fatigue             UMETA(DisplayName = "疲劳"),
	Mood                UMETA(DisplayName = "心情"),
	Hygiene             UMETA(DisplayName = "卫生"),
	Energy              UMETA(DisplayName = "精力"),
	Sociability         UMETA(DisplayName = "社交"),
	Money               UMETA(DisplayName = "金钱"),
	RelationshipPlayer1 UMETA(DisplayName = "好感.玩家1"),
	RelationshipPlayer2 UMETA(DisplayName = "好感.玩家2"),
	RelationshipPlayer3 UMETA(DisplayName = "好感.玩家3"),
	RelationshipPlayer4 UMETA(DisplayName = "好感.玩家4"),
	Health              UMETA(DisplayName = "生命"),

	// Sentinel — must always be the last entry. Used as compile-time array
	// length and runtime out-of-range guard. Hidden from BP dropdowns.
	MAX_STATS           UMETA(Hidden)
};

/**
 * SimGAS 模拟 LOD 分级 (WP5.3)
 */
UENUM(BlueprintType)
enum class ESGAS_SimLOD : uint8
{
	LOD0_Near    UMETA(DisplayName = "近距 (高精全量)"),
	LOD1_Mid     UMETA(DisplayName = "中距 (降频切片)"),
	LOD2_Far     UMETA(DisplayName = "远距 (纯惰性/事件唤醒)")
};

/**
 * SimGAS 属性惰性求值锚点 (WP5.2)
 */
USTRUCT(BlueprintType)
struct COREGAS_API FSGAS_StatAnchor
{
	GENERATED_BODY()

	/** 锚点时刻的基础属性值 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SimGAS|Anchor")
	float BaseValue = 0.0f;

	/** 记录锚点的模拟时钟 (SimTime) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SimGAS|Anchor")
	double AnchorSimTime = -1.0;

	/** 每分钟衰减/变化速率 (负值为衰减，正值为自然增长) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SimGAS|Anchor")
	float RatePerMinute = 0.0f;

	/** 属性上限与下限钳制 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SimGAS|Anchor")
	uint8 MinValue = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SimGAS|Anchor")
	uint8 MaxValue = 255;

	/** 基于当前 SimTime 进行瞬时惰性求值 (O(1)) */
	float Evaluate(double CurrentSimTime) const
	{
		if (!FMath::IsFinite(BaseValue)) return 0.0f;
		if (RatePerMinute == 0.0f || AnchorSimTime < 0.0 || !FMath::IsFinite(CurrentSimTime) || !FMath::IsFinite(RatePerMinute)) return BaseValue;
		const double ElapsedMinutes = (CurrentSimTime - AnchorSimTime) / 60.0;
		const double Projected = static_cast<double>(BaseValue) + static_cast<double>(RatePerMinute) * ElapsedMinutes;
		if (!FMath::IsFinite(Projected)) return BaseValue;
		return static_cast<float>(FMath::Clamp(Projected, static_cast<double>(MinValue), static_cast<double>(MaxValue)));
	}
};

/**
 * SimGAS 属性标识符结构体，封装 FGameplayTag (命名空间: Sim.Stat.*)，
 * 用于在 ClassInfo、Profile 和规则中替代旧的硬编码 ESGAS_Stat 枚举。
 */
USTRUCT(BlueprintType)
struct COREGAS_API FSGAS_StatId
{
	GENERATED_BODY()

	/** 属性对应的 GameplayTag (例如 Sim.Stat.Hunger) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SimGAS|Stat", meta = (Categories = "Sim.Stat"))
	FGameplayTag Tag;

	FSGAS_StatId() = default;
	FSGAS_StatId(const FGameplayTag& InTag) : Tag(InTag) {}

	bool IsValid() const { return Tag.IsValid(); }
	bool operator==(const FSGAS_StatId& Other) const { return Tag == Other.Tag; }
	bool operator!=(const FSGAS_StatId& Other) const { return Tag != Other.Tag; }

	friend uint32 GetTypeHash(const FSGAS_StatId& InStatId)
	{
		return GetTypeHash(InStatId.Tag);
	}

	FString ToString() const { return Tag.ToString(); }
	FName GetTagName() const { return Tag.GetTagName(); }
	const FGameplayTag& GetTag() const { return Tag; }
	operator FGameplayTag() const { return Tag; }

	/** 从旧版枚举创建映射 Tag */
	static FSGAS_StatId FromLegacyEnum(ESGAS_Stat InStat);

	/** 尝试转换为旧版枚举 (若无匹配返回 ESGAS_Stat::MAX_STATS) */
	ESGAS_Stat ToLegacyEnum() const;

	/** 尝试转换为旧版枚举并返回是否有效 */
	bool ToStatEnum(ESGAS_Stat& OutStat) const
	{
		OutStat = ToLegacyEnum();
		return OutStat != ESGAS_Stat::MAX_STATS;
	}
};

/**
 * 客户端外推属性快照 (WP5.6)
 */
USTRUCT(BlueprintType)
struct COREGAS_API FSGAS_ExtrapolatedStat
{
	GENERATED_BODY()

	/** 属性标识符 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SimGAS|Extrapolation")
	FSGAS_StatId StatId;

	/** 锚点基准值 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SimGAS|Extrapolation")
	float BaseValue = 0.0f;

	/** 每分钟变化速率 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SimGAS|Extrapolation")
	float RatePerMinute = 0.0f;

	/** 服务端时间戳 (SimTime) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SimGAS|Extrapolation")
	double ServerSimTime = 0.0;

	/** 属性上限 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SimGAS|Extrapolation")
	uint8 MaxValue = 255;

	/** 客户端本地外推求值 */
	float Evaluate(double ClientSimTime) const
	{
		if (!FMath::IsFinite(BaseValue)) return 0.0f;
		if (RatePerMinute == 0.0f || ServerSimTime < 0.0 || !FMath::IsFinite(ClientSimTime) || !FMath::IsFinite(RatePerMinute)) return BaseValue;
		const double ElapsedMinutes = (ClientSimTime - ServerSimTime) / 60.0;
		const double Projected = static_cast<double>(BaseValue) + static_cast<double>(RatePerMinute) * ElapsedMinutes;
		if (!FMath::IsFinite(Projected)) return BaseValue;
		return static_cast<float>(FMath::Clamp(Projected, 0.0, static_cast<double>(MaxValue)));
	}
};

/**
 * Compact per-NPC simulation block. Exactly NumStats (32) bytes:
 * slots 0..12 are fixed to ESGAS_Stat for legacy compatibility, and slots 13..31
 * hold designer-authored custom FSGAS_StatId entries persisted via FixedSlotIndex.
 *
 * Designers configure default / max / decay values through USGAS_StatRegistry,
 * not on this struct.
 *
 * Memory budget for 200 NPCs at 32 bytes: 200 * 32 = 6400 bytes total.
 */
USTRUCT(BlueprintType)
struct COREGAS_API FSGAS_RuntimeStats
{
	GENERATED_BODY()

public:
	/** Number of legacy enum stat slots (ESGAS_Stat::MAX_STATS = 13). */
	static constexpr uint8 NumLegacyStats = static_cast<uint8>(ESGAS_Stat::MAX_STATS);

	/** Number of stat slots backed by this struct. Compile-time constant (32 bytes). */
	static constexpr uint8 NumStats = 32;

	/**
	 * Packed contiguous 32-byte block. Intentionally NOT flagged UPROPERTY to avoid
	 * per-element reflection overhead; network replication uses a custom
	 * NetSerialize that writes the whole array as one chunk.
	 */
	uint8 Stats[NumStats];

	FSGAS_RuntimeStats()
	{
		FMemory::Memzero(Stats, NumStats);
	}

	/** Read a stat byte. Returns 0 if Stat is out of range (defensive). */
	FORCEINLINE uint8 GetStat(ESGAS_Stat Stat) const
	{
		const uint8 Index = static_cast<uint8>(Stat);
		return Index < NumLegacyStats ? Stats[Index] : 0;
	}

	/** Read a stat byte by raw slot index (0..31). */
	FORCEINLINE uint8 GetStatBySlot(uint8 SlotIndex) const
	{
		return SlotIndex < NumStats ? Stats[SlotIndex] : 0;
	}

	/** Set a stat byte. No-op if Stat is out of range. */
	FORCEINLINE void SetStat(ESGAS_Stat Stat, uint8 NewValue)
	{
		const uint8 Index = static_cast<uint8>(Stat);
		if (Index < NumLegacyStats) Stats[Index] = NewValue;
	}

	/** Set a stat byte by raw slot index (0..31). */
	FORCEINLINE void SetStatBySlot(uint8 SlotIndex, uint8 NewValue)
	{
		if (SlotIndex < NumStats) Stats[SlotIndex] = NewValue;
	}

	/**
	 * Add a signed delta to a stat, clamped to [0, MaxValue] using int64 intermediate arithmetic.
	 * Returns the resulting clamped value (0 if out of range).
	 */
	FORCEINLINE uint8 AddStat(ESGAS_Stat Stat, int32 Delta, uint8 MaxValue = 255)
	{
		const uint8 Index = static_cast<uint8>(Stat);
		if (Index >= NumLegacyStats) return 0;
		const int64 Sum = static_cast<int64>(Stats[Index]) + static_cast<int64>(Delta);
		const int64 Result = FMath::Clamp<int64>(Sum, 0, static_cast<int64>(MaxValue));
		Stats[Index] = static_cast<uint8>(Result);
		return Stats[Index];
	}

	/** Add a signed delta to a slot, clamped to [0, MaxValue] using int64 intermediate arithmetic. */
	FORCEINLINE uint8 AddStatBySlot(uint8 SlotIndex, int32 Delta, uint8 MaxValue = 255)
	{
		if (SlotIndex >= NumStats) return 0;
		const int64 Sum = static_cast<int64>(Stats[SlotIndex]) + static_cast<int64>(Delta);
		const int64 Result = FMath::Clamp<int64>(Sum, 0, static_cast<int64>(MaxValue));
		Stats[SlotIndex] = static_cast<uint8>(Result);
		return Stats[SlotIndex];
	}

	/** Resets every stat to zero. */
	FORCEINLINE void ResetAll()
	{
		FMemory::Memzero(Stats, NumStats);
	}

	/** Bytewise equality — used by OnRep diff path. */
	FORCEINLINE bool operator==(const FSGAS_RuntimeStats& Other) const
	{
		return FMemory::Memcmp(Stats, Other.Stats, NumStats) == 0;
	}

	FORCEINLINE bool operator!=(const FSGAS_RuntimeStats& Other) const
	{
		return !(*this == Other);
	}

	/**
	 * Custom replication: writes the whole 32-byte block as one chunk. We
	 * skip the standard UPROPERTY-based per-element reflection path entirely,
	 * which keeps the on-wire payload compact and the CPU cost minimal even
	 * at 200 NPCs.
	 */
	bool NetSerialize(FArchive& Ar, class UPackageMap* /*Map*/, bool& bOutSuccess)
	{
		Ar.Serialize(Stats, NumStats);
		bOutSuccess = !Ar.IsError();
		return bOutSuccess;
	}

	/**
	 * Custom on-disk serializer for SaveGame archives. Stats[] is intentionally
	 * NOT a UPROPERTY (see comment above), so the reflection-based SaveGame
	 * path would skip it entirely. This explicit Serialize + WithSerializer
	 * trait lets SaveGame round-trip the 32-byte runtime block intact.
	 */
	bool Serialize(FArchive& Ar)
	{
		Ar.Serialize(Stats, NumStats);
		return !Ar.IsError();
	}
};

template<>
struct TStructOpsTypeTraits<FSGAS_RuntimeStats> : public TStructOpsTypeTraitsBase2<FSGAS_RuntimeStats>
{
	enum
	{
		WithNetSerializer        = true,
		WithIdenticalViaEquality = true,
		WithSerializer           = true, // SaveGame round-trip
	};
};

// Compile-time guarantees: legacy slots fit inside NumStats, and NumStats stays compact (<= 32 bytes).
static_assert(FSGAS_RuntimeStats::NumLegacyStats <= FSGAS_RuntimeStats::NumStats,
	"ESGAS_Stat::MAX_STATS must not exceed FSGAS_RuntimeStats::NumStats.");
static_assert(FSGAS_RuntimeStats::NumStats <= 32,
	"FSGAS_RuntimeStats::NumStats must be <= 32 to keep the runtime stat block compact.");
