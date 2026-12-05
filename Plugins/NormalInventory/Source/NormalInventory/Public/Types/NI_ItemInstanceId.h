// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Misc/Guid.h"
#include "NI_ItemInstanceId.generated.h"

/**
 * 物品实例唯一标识符。
 * 用于在多人网络同步、背包整理、掉落拾取和存档迁移中稳定跟踪具体的物品实例。
 */
USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_ItemInstanceId
{
	GENERATED_BODY()

public:
	FNI_ItemInstanceId() = default;

	explicit FNI_ItemInstanceId(const FGuid& InGuid)
		: Guid(InGuid)
	{
	}

	/** 生成全新的全局唯一物品实例 ID */
	static FNI_ItemInstanceId GenerateNew()
	{
		return FNI_ItemInstanceId(FGuid::NewGuid());
	}

	/** 判断该实例 ID 是否有效 */
	bool IsValid() const { return Guid.IsValid(); }

	/** 使该实例 ID 失效 */
	void Invalidate() { Guid.Invalidate(); }

	/** 获取底层 GUID */
	const FGuid& GetGuid() const { return Guid; }

	/** 转换为字符串格式 */
	FString ToString() const { return Guid.ToString(EGuidFormats::DigitsWithHyphens); }

	/** 从字符串还原实例 ID */
	static FNI_ItemInstanceId FromString(const FString& InStr)
	{
		FGuid OutGuid;
		if (!FGuid::Parse(InStr, OutGuid)) return FNI_ItemInstanceId();
		return FNI_ItemInstanceId(OutGuid);
	}

	bool operator==(const FNI_ItemInstanceId& Other) const { return Guid == Other.Guid; }
	bool operator!=(const FNI_ItemInstanceId& Other) const { return Guid != Other.Guid; }

	friend uint32 GetTypeHash(const FNI_ItemInstanceId& InstanceId)
	{
		return GetTypeHash(InstanceId.Guid);
	}

	/** 网络差量与结构体序列化支持 */
	bool NetSerialize(FArchive& Ar, class UPackageMap* Map, bool& bOutSuccess)
	{
		Ar << Guid;
		bOutSuccess = true;
		return true;
	}

private:
	UPROPERTY(SaveGame, VisibleAnywhere, Category="Inventory|Identity",
		meta=(ToolTip="全局唯一的物品实例 GUID。"))
	FGuid Guid;
};

template<>
struct TStructOpsTypeTraits<FNI_ItemInstanceId> : public TStructOpsTypeTraitsBase2<FNI_ItemInstanceId>
{
	enum
	{
		WithNetSerializer = true,
		WithIdenticalViaEquality = true,
	};
};

/**
 * 物品堆叠相容性键。
 * 用于裁决两个物品堆叠能否合并；只有当原型标签、版本和关键实例状态哈希完全匹配时才允许合堆。
 */
USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_StackCompatibilityKey
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Inventory|Stack",
		meta=(Categories="GameItems", ToolTip="物品原型标签。"))
	FGameplayTag ItemTag;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Inventory|Stack",
		meta=(ToolTip="定义资产版本。"))
	int32 DefinitionVersion = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Inventory|Stack",
		meta=(ToolTip="Manifest 结构版本。"))
	int32 SchemaVersion = 1;

	UPROPERTY(VisibleAnywhere, Category="Inventory|Stack",
		meta=(ToolTip="影响合堆的可变实例状态哈希（如耐久、词条、品质等聚合值）。"))
	uint32 StateHash = 0;

	bool operator==(const FNI_StackCompatibilityKey& Other) const
	{
		return ItemTag == Other.ItemTag
			&& DefinitionVersion == Other.DefinitionVersion
			&& SchemaVersion == Other.SchemaVersion
			&& StateHash == Other.StateHash;
	}

	bool operator!=(const FNI_StackCompatibilityKey& Other) const
	{
		return !(*this == Other);
	}

	friend uint32 GetTypeHash(const FNI_StackCompatibilityKey& Key)
	{
		return HashCombine(GetTypeHash(Key.ItemTag),
			HashCombine(GetTypeHash(Key.DefinitionVersion),
			HashCombine(GetTypeHash(Key.SchemaVersion), Key.StateHash)));
	}
};
