// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Types/CGAS_Tags.h"
#include "SGAS_TagTypes.generated.h"

/** 便捷别名：SimGAS 社会关系原生标签 (Sim.Relation.*) */
namespace SGAS_RelationTags = CGAS_Tags::Sim::Relation;

class USGAS_TagRegistry;

/**
 * 互斥组处理策略
 */
UENUM(BlueprintType)
enum class ESGAS_ExclusiveGroupPolicy : uint8
{
	/** 覆盖：移除同组内其他已激活标签的所有来源并加入新标签 */
	Override UMETA(DisplayName = "覆盖 (Override)"),

	/** 拒绝：若同组已存在已激活标签，则拒绝新标签加入 */
	Reject   UMETA(DisplayName = "拒绝 (Reject)")
};

/**
 * 标签来源标识符：支持 UObject* 弱引用、FName 语义标识或缺省全局来源
 */
USTRUCT(BlueprintType)
struct COREGAS_API FSGAS_TagSource
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "SimGAS|TagSource")
	TWeakObjectPtr<const UObject> ObjectSource = nullptr;

	UPROPERTY(BlueprintReadWrite, Category = "SimGAS|TagSource")
	FName NameSource = NAME_None;

	FSGAS_TagSource() = default;
	FSGAS_TagSource(const UObject* InObject) : ObjectSource(InObject), NameSource(NAME_None) {}
	FSGAS_TagSource(FName InName) : ObjectSource(nullptr), NameSource(InName) {}

	static const FSGAS_TagSource DefaultSource;

	FORCEINLINE bool operator==(const FSGAS_TagSource& Other) const
	{
		return ObjectSource == Other.ObjectSource && NameSource == Other.NameSource;
	}
	FORCEINLINE bool operator!=(const FSGAS_TagSource& Other) const
	{
		return !(*this == Other);
	}

	friend uint32 GetTypeHash(const FSGAS_TagSource& Source)
	{
		return HashCombine(GetTypeHash(Source.ObjectSource), GetTypeHash(Source.NameSource));
	}
};

/**
 * 服务端单一标签的多来源引用计数表 (仅服务端存在，不网络复制)
 */
struct COREGAS_API FSGAS_TagSources
{
	TMap<FSGAS_TagSource, int32> SourceCounts;
	int32 TotalCount = 0;

	int32 AddSource(const FSGAS_TagSource& Source)
	{
		int32& Count = SourceCounts.FindOrAdd(Source, 0);
		Count++;
		TotalCount++;
		return TotalCount;
	}

	int32 RemoveSource(const FSGAS_TagSource& Source)
	{
		if (int32* Found = SourceCounts.Find(Source))
		{
			(*Found)--;
			TotalCount = FMath::Max(0, TotalCount - 1);
			if (*Found <= 0) SourceCounts.Remove(Source);
		}
		return TotalCount;
	}

	int32 ClearSource(const FSGAS_TagSource& Source)
	{
		if (int32* Found = SourceCounts.Find(Source))
		{
			const int32 Removed = *Found;
			TotalCount = FMath::Max(0, TotalCount - Removed);
			SourceCounts.Remove(Source);
			return Removed;
		}
		return 0;
	}

	void Reset()
	{
		SourceCounts.Reset();
		TotalCount = 0;
	}
};

/**
 * 显式标签绑定结构：将特定 GameplayTag 映射到 0..63 的固定位索引，
 * 支持配置互斥组 (ExclusiveGroup) 与废弃标记 (bDeprecated)。
 */
USTRUCT(BlueprintType)
struct COREGAS_API FSGAS_TagBinding
{
	GENERATED_BODY()

	/** 绑定的 GameplayTag，必须归属于 Sim.* 命名空间 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "SimGAS|TagRegistry",
		meta = (DisplayName = "标签 (Tag)", Categories = "Sim"))
	FGameplayTag Tag;

	/** 显式分配的位索引 (0..63) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "SimGAS|TagRegistry",
		meta = (DisplayName = "位索引 (Bit)", ClampMin = "0", ClampMax = "63"))
	uint8 Bit = 0;

	/** 可选的互斥组名称（同组内标签互斥存在） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "SimGAS|TagRegistry",
		meta = (DisplayName = "互斥组 (Exclusive Group)"))
	FName ExclusiveGroup = NAME_None;

	/** 若为 true，表示该标签已废弃，新角色或新规则应避免引用 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "SimGAS|TagRegistry",
		meta = (DisplayName = "已废弃 (Deprecated)"))
	bool bDeprecated = false;

	FORCEINLINE bool operator==(const FSGAS_TagBinding& Other) const
	{
		return Tag == Other.Tag && Bit == Other.Bit && ExclusiveGroup == Other.ExclusiveGroup && bDeprecated == Other.bDeprecated;
	}
	FORCEINLINE bool operator!=(const FSGAS_TagBinding& Other) const
	{
		return !(*this == Other);
	}
};

/**
 * 64 位 SimGAS 标签位掩码封装。
 * 底层基于 uint64，对外暴露高级查询、集合运算及与 TagRegistry 的双向映射接口。
 */
USTRUCT(BlueprintType)
struct COREGAS_API FSGAS_TagMask
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category = "SimGAS",
		meta = (DisplayName = "位掩码 (Bits)"))
	uint64 Bits = 0;

	/** 当前掩码可编码的最大标签位数 */
	static constexpr uint8 MaxBits = 64;

	// ---------- 基础位操作 (保持内联与向后兼容) ----------

	FORCEINLINE void Set(uint8 BitIndex)
	{
		if (BitIndex >= MaxBits) return;
		Bits |= (uint64(1) << BitIndex);
	}

	FORCEINLINE void Clear(uint8 BitIndex)
	{
		if (BitIndex >= MaxBits) return;
		Bits &= ~(uint64(1) << BitIndex);
	}

	FORCEINLINE bool Test(uint8 BitIndex) const
	{
		if (BitIndex >= MaxBits) return false;
		return ((Bits >> BitIndex) & 1ULL) != 0;
	}

	FORCEINLINE void Reset() { Bits = 0; }

	// ---------- 高级集合操作 ----------

	FORCEINLINE bool Has(uint8 BitIndex) const { return Test(BitIndex); }
	FORCEINLINE void Add(uint8 BitIndex) { Set(BitIndex); }
	FORCEINLINE void Remove(uint8 BitIndex) { Clear(BitIndex); }

	FORCEINLINE bool HasAny(const FSGAS_TagMask& Other) const { return (Bits & Other.Bits) != 0; }
	FORCEINLINE bool HasAll(const FSGAS_TagMask& Other) const { return (Bits & Other.Bits) == Other.Bits; }

	FORCEINLINE void Combine(const FSGAS_TagMask& Other) { Bits |= Other.Bits; }
	FORCEINLINE void Intersect(const FSGAS_TagMask& Other) { Bits &= Other.Bits; }
	FORCEINLINE void Difference(const FSGAS_TagMask& Other) { Bits &= ~Other.Bits; }

	FORCEINLINE bool IsEmpty() const { return Bits == 0; }
	FORCEINLINE int32 Count() const { return FMath::CountBits64(Bits); }

	// ---------- 注册表关联操作 (在 SGAS_TagRegistry.cpp 中实现以解耦头文件) ----------

	/** 层级父标签匹配 (O(1))：若掩码包含 Tag 自身或其任一已注册子孙标签返回 true */
	bool HasTag(FGameplayTag Tag, const USGAS_TagRegistry* Registry) const;

	/** 精确叶子位匹配 (O(1))：仅当 Tag 本身对应的位为 1 时返回 true */
	bool HasTagExact(FGameplayTag Tag, const USGAS_TagRegistry* Registry) const;

	void AddTag(FGameplayTag Tag, const USGAS_TagRegistry* Registry);
	void RemoveTag(FGameplayTag Tag, const USGAS_TagRegistry* Registry);

	FGameplayTagContainer ToTagContainer(const USGAS_TagRegistry* Registry) const;
	static FSGAS_TagMask FromTagContainer(const FGameplayTagContainer& Container, const USGAS_TagRegistry* Registry);

	FORCEINLINE bool operator==(const FSGAS_TagMask& Other) const { return Bits == Other.Bits; }
	FORCEINLINE bool operator!=(const FSGAS_TagMask& Other) const { return Bits != Other.Bits; }

	/** 网络序列化：以 8 字节压缩块传输 */
	bool NetSerialize(FArchive& Ar, class UPackageMap* /*Map*/, bool& bOutSuccess)
	{
		Ar << Bits;
		bOutSuccess = !Ar.IsError();
		return bOutSuccess;
	}

	/** 存档序列化 */
	bool Serialize(FArchive& Ar)
	{
		Ar << Bits;
		return !Ar.IsError();
	}
};

template<>
struct TStructOpsTypeTraits<FSGAS_TagMask> : public TStructOpsTypeTraitsBase2<FSGAS_TagMask>
{
	enum
	{
		WithNetSerializer        = true,
		WithIdenticalViaEquality = true,
		WithSerializer           = true,
	};
};
