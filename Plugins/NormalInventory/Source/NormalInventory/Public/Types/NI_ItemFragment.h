// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Engine/Texture2D.h"
#include "GameplayTagContainer.h"
#include "Types/NI_ItemStateTypes.h"
#include "StructUtils/InstancedStruct.h"
#include "NI_ItemFragment.generated.h"

class APlayerController;
class UAnimMontage;
class UNI_CompositeBase;
class USoundBase;

//----------------------------------------------------------------------------------------------------------------
USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_ItemFragment
{
	GENERATED_BODY()

	FNI_ItemFragment() {}
	FNI_ItemFragment(const FNI_ItemFragment&) = default;
	FNI_ItemFragment& operator=(const FNI_ItemFragment&) = default;
	FNI_ItemFragment(FNI_ItemFragment&&) = default;
	FNI_ItemFragment& operator=(FNI_ItemFragment&&) = default;
	virtual ~FNI_ItemFragment() {};

	FGameplayTag GetFragmentTag() const { return FragmentTag; }
	void SetFragmentTag(const FGameplayTag& InTag) { FragmentTag = InTag; }

	virtual void Manifest() {}

	/** 片段的数据 Schema 版本号，派生类字段发生结构变动时递增 */
	virtual int32 GetFragmentSchemaVersion() const { return 1; }

	/** 该片段是否包含可变实例状态（若为 true 则参与合堆相容性裁决） */
	virtual bool HasMutableInstanceState() const { return false; }

	/** 该片段是否强制要求物品作为单件独立实例存在（不可堆叠，如耐久、弹匣） */
	virtual bool RequiresSingleInstanceStack() const { return false; }

	bool IsRuntimeMutation() const { return bIsRuntimeMutation; }
	void SetRuntimeMutation(bool bInMutation) { bIsRuntimeMutation = bInMutation; }
	void SetIsRuntimeMutation(bool bInMutation) { bIsRuntimeMutation = bInMutation; }

	/** 该片段是否应从存档覆盖 Definition 构建的静态数据（默认复用 HasMutableInstanceState 或运行时动态修改标记） */
	virtual bool ShouldPersistInSaveGame() const { return HasMutableInstanceState() || bIsRuntimeMutation; }

	/**
	 * 比较两个同类型片段的实例状态是否相容。
	 * 仅当两者的运行时关键状态一致时才允许合堆。
	 */
	virtual bool IsStackCompatible(const FNI_ItemFragment* Other) const { return true; }

	/** 计算影响合堆的状态哈希聚合值 */
	virtual uint32 ComputeStackStateHash() const { return 0; }

	/** 该片段是否参与基于内存结构的合堆相容性对比（默认 true；UI展示片段如图片/文本/买卖价格可设为 false） */
	virtual bool ShouldParticipateInStackCompatibility() const { return true; }

protected:
	UPROPERTY(SaveGame)
	bool bIsRuntimeMutation = false;

private:
	UPROPERTY(EditAnywhere, SaveGame, Category = "Inventory",
		meta = (Categories = "FragmentTags",
			ToolTip = "片段标签。用于把该 Fragment 映射到 UI 描述面板中的对应 Leaf，必须和目标 Leaf 的标签一致。"))
	FGameplayTag FragmentTag = FGameplayTag::EmptyTag;
};

//----------------------------------------------------------------------------------------------------------------
USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_InventoryItemFragment : public FNI_ItemFragment
{
	GENERATED_BODY()

	virtual void Assimilate(UNI_CompositeBase* Composite) const;
protected:
	bool MatchedWidgetTag(const UNI_CompositeBase* Composite) const;
};

//----------------------------------------------------------------------------------------------------------------
USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_TextFragment : public FNI_InventoryItemFragment
{
	GENERATED_BODY()

	FText GetText() const { return FragmentText; }
	void SetText(const FText& NewText) { FragmentText = NewText; }

	virtual void Assimilate(UNI_CompositeBase* Composite) const override;
	virtual bool ShouldParticipateInStackCompatibility() const override { return false; }
	virtual bool ShouldPersistInSaveGame() const override { return bIsRuntimeMutation; }
private:
	UPROPERTY(EditAnywhere, SaveGame, Category = "Inventory",
		meta = (ToolTip = "文本内容。用于物品描述、说明、名称补充或其他文本型 UI Leaf。"))
	FText FragmentText;
};

//----------------------------------------------------------------------------------------------------------------
USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_ImageFragment : public FNI_InventoryItemFragment
{
	GENERATED_BODY()

	FNI_ImageFragment();

	UTexture2D* GetIcon() const { return Icon.Get(); }
	TSoftObjectPtr<UTexture2D> GetIconSoft() const { return Icon; }
	void SetIcon(const TSoftObjectPtr<UTexture2D>& NewIcon) { Icon = NewIcon; }
	void SetIconDimensions(const FVector2D& NewDimensions) { IconDemensions = NewDimensions; }

	virtual void Assimilate(UNI_CompositeBase* Composite) const override;
	virtual bool ShouldParticipateInStackCompatibility() const override { return false; }
	virtual bool ShouldPersistInSaveGame() const override { return bIsRuntimeMutation; }
private:
	UPROPERTY(EditAnywhere, SaveGame, Category = "Inventory",
		meta = (AssetBundles = "UI",
			ToolTip = "图片资源。用于物品描述面板中的图片 Leaf，例如图标、稀有度图标或效果图标。"))
	TSoftObjectPtr<UTexture2D> Icon;

	UPROPERTY(EditAnywhere, SaveGame, Category = "Inventory",
		meta = (ToolTip = "图片显示尺寸。控制该 Image Fragment 映射到 UI Leaf 后的期望宽高。"))
	FVector2D IconDemensions{ 64.0f, 64.0f };
};

//----------------------------------------------------------------------------------------------------------------
USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_LabeledNumberFragment : public FNI_InventoryItemFragment
{
	GENERATED_BODY()

	virtual void Assimilate(UNI_CompositeBase* Composite) const override;
	virtual void Manifest() override;
	virtual bool HasMutableInstanceState() const override { return bHasInstanceValue || bRandomizeOnManifest; }
	virtual bool ShouldPersistInSaveGame() const override { return bIsRuntimeMutation || bHasInstanceValue; }
	virtual bool IsStackCompatible(const FNI_ItemFragment* Other) const override;
	virtual uint32 ComputeStackStateHash() const override;

	int32 GetMinFractionalDigits() const { return FMath::Max(0, MinFractionalDigits); }
	int32 GetMaxFractionalDigits() const { return FMath::Max(0, MaxFractionalDigits); }
	int32 GetEffectiveFractionalDigits() const { return FMath::Clamp(FMath::Max(MinFractionalDigits, MaxFractionalDigits), 0, 6); }
	int64 GetQuantizedScaledValue(int32 FractionalDigits) const;
	float QuantizeValueToDisplayPrecision(float InValue) const;

	float GetValue() const { return Value; }
	void SetValue(float InValue) { Value = InValue; }
	FText GetLabelText() const { return LabelText; }
	void SetLabelText(const FText& InText) { LabelText = InText; }
	void SetValueAndLabel(float InValue, const FText& InText) { Value = InValue; LabelText = InText; }
	void SetCollapseLabel(bool bCollapse) { bCollapseLabel = bCollapse; }
	void SetCollapseValue(bool bCollapse) { bCollapseValue = bCollapse; }
	void SetHasInstanceValue(bool bInVal) { bHasInstanceValue = bInVal; }
	bool HasInstanceValue() const { return bHasInstanceValue; }
	void SetRandomizeOnManifest(bool bInRandomize) { bRandomizeOnManifest = bInRandomize; }
	bool GetRandomizeOnManifest() const { return bRandomizeOnManifest; }
	void SetRange(float InMin, float InMax) { Min = InMin; Max = InMax; }
protected:
	UPROPERTY(EditAnywhere, SaveGame, Category = "Inventory",
		meta = (ToolTip = "数值内容。用于显示伤害、重量、耐久、恢复量等带标签的数值。"))
	float Value = 0.0f;

	UPROPERTY(EditAnywhere, SaveGame, Category = "Inventory",
		meta = (ToolTip = "是否具备独立的实例随机值。"))
	bool bHasInstanceValue = false;

private:
	UPROPERTY(EditAnywhere, SaveGame, Category = "Inventory",
		meta = (ToolTip = "数值标签文本。例如“伤害”“重量”“恢复量”。"))
	FText LabelText;

	UPROPERTY(EditAnywhere, SaveGame, Category = "Inventory",
		meta = (ToolTip = "随机数值下限。仅在启用随机化时参与生成。"))
	float Min = 0.0f;

	UPROPERTY(EditAnywhere, SaveGame, Category = "Inventory",
		meta = (ToolTip = "随机数值上限。仅在启用随机化时参与生成。"))
	float Max = 0.0f;

	UPROPERTY(EditAnywhere, SaveGame, Category = "Inventory",
		meta = (ToolTip = "是否在 Manifest 生成时随机 Value。启用后会在 Min 到 Max 之间生成该实例的数值。"))
	bool bRandomizeOnManifest = false;

	UPROPERTY(EditAnywhere, SaveGame, Category = "Inventory",
		meta = (ToolTip = "是否隐藏标签文本。用于只显示数值、不显示“伤害/重量”等名称的 UI。"))
	bool bCollapseLabel{ false };

	UPROPERTY(EditAnywhere, SaveGame, Category = "Inventory",
		meta = (ToolTip = "是否隐藏数值文本。用于只显示标签、不显示具体数值的 UI。"))
	bool bCollapseValue{ false };

	UPROPERTY(EditAnywhere, SaveGame, Category = "Inventory",
		meta = (ClampMin = "0",
			ToolTip = "最小小数位数。控制数值显示时至少保留几位小数。"))
	int32 MinFractionalDigits = 0;

	UPROPERTY(EditAnywhere, SaveGame, Category = "Inventory",
		meta = (ClampMin = "0",
			ToolTip = "最大小数位数。控制数值显示时最多保留几位小数。"))
	int32 MaxFractionalDigits = 0;
};

//----------------------------------------------------------------------------------------------------------------
// Price fragment. Auto-generated from UNI_ItemDefinition::BuildManifest when
// BuyPrice or SellPrice is configured. Backpack-side description widgets should
// contain a leaf tagged FragmentTags.SellPriceFragment; shop-side description
// widgets should contain a leaf tagged FragmentTags.BuyPriceFragment.
USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_PriceFragment : public FNI_LabeledNumberFragment
{
	GENERATED_BODY()

	int32 GetPrice() const { return FMath::RoundToInt(GetValue()); }
	void SetPrice(int32 InPrice) { SetValue(static_cast<float>(InPrice)); }

	virtual bool HasMutableInstanceState() const override { return false; }
	virtual bool ShouldParticipateInStackCompatibility() const override { return false; }
	virtual bool ShouldPersistInSaveGame() const override { return bIsRuntimeMutation; }
};

//----------------------------------------------------------------------------------------------------------------
USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_StackableFragment : public FNI_ItemFragment
{
	GENERATED_BODY()

	FNI_StackableFragment();

	int32 GetMaxStackSize() const;
	int32 GetBaseMaxStackSize() const { return MaxStackSize; }
	int32 GetStackCount() const { return StackCount; }
	void SetMaxStackSize(const int32 Count) { MaxStackSize = FMath::Max(1, Count); }
	void SetStackCount(const int32 Count) { StackCount = Count; }
	virtual bool ShouldPersistInSaveGame() const override { return false; }

private:
	UPROPERTY(EditAnywhere, SaveGame, Category = "Inventory",
		meta = (ClampMin = "1",
			ToolTip = "该实例允许的最大堆叠数量。通常由 ItemDefinition 的 MaxStackSize 自动写入，不需要手动配置。"))
	int32 MaxStackSize = 1;

	UPROPERTY(EditAnywhere, SaveGame, Category = "Inventory",
		meta = (ClampMin = "1",
			ToolTip = "该实例当前堆叠数量。拾取、拆分、保存和恢复时会使用这个值。"))
	int32 StackCount = 1;
};

//----------------------------------------------------------------------------------------------------------------
/** Per-instance durability state. CurrentDurability == -1 means "initialize on first Manifest". */
USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_DurabilityFragment : public FNI_InventoryItemFragment
{
	GENERATED_BODY()

	FNI_DurabilityFragment();

	virtual void Manifest() override;
	virtual bool HasMutableInstanceState() const override { return true; }
	virtual bool RequiresSingleInstanceStack() const override { return true; }
	virtual bool ShouldPersistInSaveGame() const override { return true; }
	virtual bool IsStackCompatible(const FNI_ItemFragment* Other) const override
	{
		const FNI_DurabilityFragment* OtherDur = static_cast<const FNI_DurabilityFragment*>(Other);
		if (!OtherDur) return false;
		return FMath::RoundToInt(GetCurrentDurability() * 100.f) == FMath::RoundToInt(OtherDur->GetCurrentDurability() * 100.f)
			&& FMath::RoundToInt(GetMaxDurability() * 100.f) == FMath::RoundToInt(OtherDur->GetMaxDurability() * 100.f);
	}
	virtual uint32 ComputeStackStateHash() const override
	{
		return HashCombine(GetTypeHash(FMath::RoundToInt(GetCurrentDurability() * 100.f)),
			GetTypeHash(FMath::RoundToInt(GetMaxDurability() * 100.f)));
	}

	float GetMaxDurability() const { return FMath::Max(0.0f, MaxDurability); }
	float GetCurrentDurability() const { return FMath::Max(0.0f, CurrentDurability); }
	float GetDurabilityPerUse() const { return FMath::Max(0.0f, DurabilityPerUse); }
	float GetDurabilityPerSecond() const { return FMath::Max(0.0f, DurabilityPerSecond); }
	ENI_DurabilityConsumptionMode GetConsumptionMode() const { return ConsumptionMode; }
	bool ShouldRemoveWhenDepleted() const { return bRemoveWhenDepleted; }
	bool IsDepleted() const { return GetCurrentDurability() <= KINDA_SMALL_NUMBER; }

	void SetMaxDurability(float InValue);
	void SetCurrentDurability(float InValue);
	void SetDurabilityPerUse(float InValue) { DurabilityPerUse = FMath::Max(0.0f, InValue); }
	void SetDurabilityPerSecond(float InValue) { DurabilityPerSecond = FMath::Max(0.0f, InValue); }
	void SetConsumptionMode(ENI_DurabilityConsumptionMode InMode) { ConsumptionMode = InMode; }
	void SetRemoveWhenDepleted(bool bInRemove) { bRemoveWhenDepleted = bInRemove; }

private:
	UPROPERTY(EditAnywhere, SaveGame, Category = "Inventory|Durability",
		meta = (ClampMin = "0.0", ToolTip = "该物品实例的最大耐久度。"))
	float MaxDurability = 100.0f;

	UPROPERTY(EditAnywhere, SaveGame, Category = "Inventory|Durability",
		meta = (ClampMin = "-1.0", ToolTip = "当前耐久度。-1 仅用于默认片段，首次生成实例时会初始化为最大耐久。"))
	float CurrentDurability = -1.0f;

	UPROPERTY(EditAnywhere, SaveGame, Category = "Inventory|Durability",
		meta = (ToolTip = "耐久消耗方式：显式调用、每次成功使用或随时间消耗。"))
	ENI_DurabilityConsumptionMode ConsumptionMode = ENI_DurabilityConsumptionMode::Manual;

	UPROPERTY(EditAnywhere, SaveGame, Category = "Inventory|Durability",
		meta = (ClampMin = "0.0", EditCondition = "ConsumptionMode == ENI_DurabilityConsumptionMode::PerUse", ToolTip = "每次成功使用消耗的耐久度。"))
	float DurabilityPerUse = 1.0f;

	UPROPERTY(EditAnywhere, SaveGame, Category = "Inventory|Durability",
		meta = (ClampMin = "0.0", EditCondition = "ConsumptionMode == ENI_DurabilityConsumptionMode::OverTime", ToolTip = "启用状态下每秒消耗的耐久度。"))
	float DurabilityPerSecond = 1.0f;

	UPROPERTY(EditAnywhere, SaveGame, Category = "Inventory|Durability",
		meta = (ToolTip = "耐久归零时是否从库存移除该实例。"))
	bool bRemoveWhenDepleted = true;
};

//----------------------------------------------------------------------------------------------------------------
/** Per-instance loaded-ammunition state. Negative defaults initialize a new instance as empty. */
USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_MagazineFragment : public FNI_InventoryItemFragment
{
	GENERATED_BODY()

	FNI_MagazineFragment();

	virtual void Manifest() override;
	virtual bool HasMutableInstanceState() const override { return true; }
	virtual bool RequiresSingleInstanceStack() const override { return true; }
	virtual bool ShouldPersistInSaveGame() const override { return true; }
	virtual bool IsStackCompatible(const FNI_ItemFragment* Other) const override
	{
		const FNI_MagazineFragment* OtherMag = static_cast<const FNI_MagazineFragment*>(Other);
		if (!OtherMag) return false;
		return GetRoundsInMagazine() == OtherMag->GetRoundsInMagazine()
			&& GetMagazineCapacity() == OtherMag->GetMagazineCapacity()
			&& AmmoItemTag == OtherMag->AmmoItemTag;
	}
	virtual uint32 ComputeStackStateHash() const override
	{
		return HashCombine(GetTypeHash(GetRoundsInMagazine()),
			HashCombine(GetTypeHash(GetMagazineCapacity()), GetTypeHash(AmmoItemTag)));
	}

	FGameplayTag GetAmmoItemTag() const { return AmmoItemTag; }
	int32 GetMagazineCapacity() const { return FMath::Max(1, MagazineCapacity); }
	int32 GetRoundsInMagazine() const { return FMath::Max(0, RoundsInMagazine); }
	int32 GetRoundsPerUse() const { return FMath::Max(1, RoundsPerUse); }
	bool IsEmpty() const { return GetRoundsInMagazine() < GetRoundsPerUse(); }

	void SetAmmoItemTag(const FGameplayTag& InTag) { AmmoItemTag = InTag; }
	void SetMagazineCapacity(int32 InCapacity);
	void SetRoundsInMagazine(int32 InRounds);
	void SetRoundsPerUse(int32 InRounds);

private:
	UPROPERTY(EditAnywhere, SaveGame, Category = "Inventory|Magazine",
		meta = (Categories = "GameItems.Ammo", ToolTip = "装填该弹匣时从同一库存消耗的备弹物品 Tag。"))
	FGameplayTag AmmoItemTag;

	UPROPERTY(EditAnywhere, SaveGame, Category = "Inventory|Magazine",
		meta = (ClampMin = "1", ToolTip = "弹匣最大容量。"))
	int32 MagazineCapacity = 1;

	UPROPERTY(EditAnywhere, SaveGame, Category = "Inventory|Magazine",
		meta = (ClampMin = "-1", ToolTip = "弹匣当前弹量。负值仅用于默认片段，首次生成实例时会初始化为空仓；需要预装弹药时请显式填写数量。"))
	int32 RoundsInMagazine = -1;

	UPROPERTY(EditAnywhere, SaveGame, Category = "Inventory|Magazine",
		meta = (ClampMin = "1", ToolTip = "每次成功使用需要消耗的弹量。"))
	int32 RoundsPerUse = 1;
};

//----------------------------------------------------------------------------------------------------------------
USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_ConsumeModifier : public FNI_LabeledNumberFragment
{
	GENERATED_BODY()

	virtual bool CanConsume(APlayerController* PC) const { return true; }
	virtual bool OnConsume(APlayerController* PC) { return true; }
};

//----------------------------------------------------------------------------------------------------------------
USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_ConsumableFragment : public FNI_InventoryItemFragment
{
	GENERATED_BODY()

#if WITH_DEV_AUTOMATION_TESTS || WITH_AUTOMATION_TESTS
	friend class FNI_ConsumeModifierFailureRetainsItemTest;
#endif

	bool CanConsume(APlayerController* PC) const;
	virtual bool OnConsume(APlayerController* PC);
	virtual void Manifest() override;
	virtual void Assimilate(UNI_CompositeBase* Composite) const override;
	virtual bool HasMutableInstanceState() const override;
	virtual bool ShouldPersistInSaveGame() const override;
	virtual bool IsStackCompatible(const FNI_ItemFragment* Other) const override;
	virtual uint32 ComputeStackStateHash() const override;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Consumable|Presentation")
	TSoftObjectPtr<UAnimMontage> ConsumeMontage;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Consumable|Presentation", meta = (ClampMin = "0.0"))
	float ConsumeDuration = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Consumable|Presentation", meta = (Categories = "GameplayEvent"))
	FGameplayTag ConsumeCommitEventTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Consumable|Presentation")
	bool bAllowMovementWhileConsuming = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Consumable|Presentation")
	TSoftObjectPtr<USoundBase> ConsumeSound;

private:
	UPROPERTY(EditAnywhere, SaveGame, Category = "Inventory",
		meta = (ExcludeBaseStruct,
			ToolTip = "消耗效果列表。物品被 Consume 时会依次执行这些修改器，例如恢复生命、恢复法力或触发 Buff。"))
	TArray<TInstancedStruct<FNI_ConsumeModifier>> ConsumeModifiers;
};

//----------------------------------------------------------------------------------------------------------------
USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_MoneyConsumeModifier : public FNI_ConsumeModifier
{
	GENERATED_BODY()

	virtual bool CanConsume(APlayerController* PC) const override;
	virtual bool OnConsume(APlayerController* PC) override;
};

//----------------------------------------------------------------------------------------------------------------
USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_InventorySlotConsumeModifier : public FNI_ConsumeModifier
{
	GENERATED_BODY()

	virtual bool CanConsume(APlayerController* PC) const override;
	virtual bool OnConsume(APlayerController* PC) override;
};

//----------------------------------------------------------------------------------------------------------------
USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_HotbarSlotConsumeModifier : public FNI_ConsumeModifier
{
	GENERATED_BODY()

	virtual bool CanConsume(APlayerController* PC) const override;
	virtual bool OnConsume(APlayerController* PC) override;
};

//----------------------------------------------------------------------------------------------------------------
/** 发送 GameplayEvent 的通用消耗修饰器（与 GAS 无缝对接） */
USTRUCT(BlueprintType, meta = (DisplayName = "GameplayEvent 消耗修饰器 (GAS Bridge)"))
struct NORMALINVENTORY_API FNI_GameplayEventConsumeModifier : public FNI_ConsumeModifier
{
	GENERATED_BODY()

	/** 触发的 GameplayEventTag */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inventory|Consume",
		meta = (Categories = "GameplayEvent", ToolTip = "触发的 GameplayEventTag。"))
	FGameplayTag EventTag;

	/** 附带的 Magnitude 数值（可映射到 FGameplayEventData::EventMagnitude） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inventory|Consume",
		meta = (ToolTip = "事件载荷数值。"))
	float EventMagnitude = 1.0f;

	virtual bool CanConsume(APlayerController* PC) const override;
	virtual bool OnConsume(APlayerController* PC) override;
	virtual bool IsStackCompatible(const FNI_ItemFragment* Other) const override;
	virtual uint32 ComputeStackStateHash() const override;
};

//----------------------------------------------------------------------------------------------------------------
/** 单个关联 DataAsset 条目配置 */
USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_AssociatedDataAssetEntry
{
	GENERATED_BODY()

	/** 关联的 DataAsset 类型 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AssociatedAsset")
	TSubclassOf<UDataAsset> AssetClass = nullptr;

	/** 关联的具体 DataAsset 实例 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AssociatedAsset")
	TSoftObjectPtr<UDataAsset> AssociatedAsset;

	/** 可选的语义用途标签 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AssociatedAsset", meta = (Categories = "AssociatedAsset"))
	FGameplayTag SlotTag;
};

//----------------------------------------------------------------------------------------------------------------
/** 自定义关联 DataAsset 集合片段 */
USTRUCT(BlueprintType, meta = (DisplayName = "关联数据资产 (Associated DataAssets)"))
struct NORMALINVENTORY_API FNI_AssociatedDataAssetsFragment : public FNI_ItemFragment
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AssociatedAssets")
	TArray<FNI_AssociatedDataAssetEntry> Entries;

	UDataAsset* FindAssetByClass(TSubclassOf<UDataAsset> InClass, bool bLoadIfNecessary = true) const
	{
		if (!InClass) return nullptr;
		for (const FNI_AssociatedDataAssetEntry& Entry : Entries)
		{
			if (Entry.AssetClass && Entry.AssetClass->IsChildOf(InClass))
			{
				if (Entry.AssociatedAsset.IsValid()) return Entry.AssociatedAsset.Get();
				if (bLoadIfNecessary) return Entry.AssociatedAsset.LoadSynchronous();
				return nullptr;
			}
		}
		return nullptr;
	}

	UDataAsset* FindAssetBySlotTag(FGameplayTag InSlotTag, bool bLoadIfNecessary = true) const
	{
		for (const FNI_AssociatedDataAssetEntry& Entry : Entries)
		{
			if (Entry.SlotTag.MatchesTagExact(InSlotTag))
			{
				if (Entry.AssociatedAsset.IsValid()) return Entry.AssociatedAsset.Get();
				if (bLoadIfNecessary) return Entry.AssociatedAsset.LoadSynchronous();
				return nullptr;
			}
		}
		return nullptr;
	}

	template <typename T>
	T* FindAsset(bool bLoadIfNecessary = true) const
	{
		return Cast<T>(FindAssetByClass(T::StaticClass(), bLoadIfNecessary));
	}
};

//----------------------------------------------------------------------------------------------------------------
/** 便携容器物品片段：定义背包/口袋等可打开容器物品的容量、过滤规则与序列化内容快照。 */
USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_ContainerFragment : public FNI_InventoryItemFragment
{
	GENERATED_BODY()

	virtual void Assimilate(UNI_CompositeBase* Composite) const override;
	virtual bool HasMutableInstanceState() const override { return true; }
	virtual bool RequiresSingleInstanceStack() const override { return true; }
	virtual bool ShouldPersistInSaveGame() const override { return bHasStoredInventory || bIsRuntimeMutation; }
	virtual bool IsStackCompatible(const FNI_ItemFragment* Other) const override;
	virtual uint32 ComputeStackStateHash() const override;

	int32 GetSlotCount() const { return FMath::Max(1, SlotCount); }
	int32 GetGridColumns() const { return FMath::Max(1, GridColumns); }
	bool GetAllowNestedContainers() const { return bAllowNestedContainers; }
	const FGameplayTagContainer& GetAllowedItemTags() const { return AllowedItemTags; }
	const FGameplayTagContainer& GetBlockedItemTags() const { return BlockedItemTags; }
	const FString& GetStoredInventoryPayload() const { return StoredInventoryPayload; }
	bool HasStoredInventory() const { return bHasStoredInventory; }

	void SetSlotCount(int32 InSlotCount) { SlotCount = FMath::Max(1, InSlotCount); }
	void SetGridColumns(int32 InGridColumns) { GridColumns = FMath::Max(1, InGridColumns); }
	void SetAllowNestedContainers(bool bInAllow) { bAllowNestedContainers = bInAllow; }
	void SetAllowedItemTags(const FGameplayTagContainer& InTags) { AllowedItemTags = InTags; }
	void SetBlockedItemTags(const FGameplayTagContainer& InTags) { BlockedItemTags = InTags; }
	void SetStoredInventoryPayload(const FString& InPayload, bool bInHasData = true)
	{
		StoredInventoryPayload = InPayload;
		bHasStoredInventory = bInHasData;
		bIsRuntimeMutation = true;
	}

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "Container",
		meta = (ClampMin = "1", ToolTip = "容器物品内部包含的格子数量。"))
	int32 SlotCount = 6;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "Container",
		meta = (ClampMin = "1", ToolTip = "容器打开后网格显示的列数。"))
	int32 GridColumns = 3;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "Container",
		meta = (ToolTip = "是否允许在容器内部放入其他容器类物品。"))
	bool bAllowNestedContainers = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "Container",
		meta = (Categories = "GameItems", ToolTip = "允许放入容器的物品标签白名单；为空时不限制。"))
	FGameplayTagContainer AllowedItemTags;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "Container",
		meta = (Categories = "GameItems", ToolTip = "禁止放入容器的物品标签黑名单。"))
	FGameplayTagContainer BlockedItemTags;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, NotReplicated, Category = "Container",
		meta = (ToolTip = "容器内部物品序列化的文本载荷（FNI_InventorySaveData ExportText）。仅在服务端权威维护与存档持久化，不通过 ItemManifest 网络复制。"))
	FString StoredInventoryPayload;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "Container",
		meta = (ToolTip = "是否已记录运行时的容器内部数据快照。"))
	bool bHasStoredInventory = false;
};
