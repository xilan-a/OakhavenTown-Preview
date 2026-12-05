// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "GameplayTagContainer.h"
#include "Types/NI_ItemManifest.h"
#include "Types/NI_GridType.h"
#include "NI_ItemDefinition.generated.h"

class UTexture2D;

#if WITH_EDITOR
/**
 * Editor-only defaults used by content authoring tools when creating an
 * ItemDefinition. Keeping this in NormalInventory lets project editor modules
 * configure private definition fields without reflection hacks.
 */
struct NORMALINVENTORY_API FNI_ItemDefinitionEditorDefaults
{
  FGameplayTag ItemTag;
  ENI_ItemCategory ItemCategory = ENI_ItemCategory::None;
  int32 MaxStackSize = 1;
  int32 BuyPrice = 0;
  int32 SellPrice = 0;
  TSoftObjectPtr<UTexture2D> Icon;
  TSoftObjectPtr<UStaticMesh> WorldStaticMesh;
  TSoftObjectPtr<UStaticMesh> HandStaticMesh;
  TSoftObjectPtr<USkeletalMesh> HandSkeletalMesh;
  FName AttachSocket = TEXT("hand_rSocket");
  FTransform HeldRelativeTransform = FTransform::Identity;
  TSoftClassPtr<ANI_ItemBaseActor> PickupActorClass;
  TSoftClassPtr<AActor> EquippedActorClass;
};
#endif

UCLASS(BlueprintType)
class NORMALINVENTORY_API UNI_ItemDefinition : public UPrimaryDataAsset {
  GENERATED_BODY()

#if WITH_DEV_AUTOMATION_TESTS || WITH_AUTOMATION_TESTS
  // 自动化测试需要直接构造带定价的 mock Definition 而不走 DataAsset 序列化路径。
  friend class FNI_InventoryTestAccess;
  friend class FNI_ItemStackFragmentCompatibilityTest;
  friend class FNI_AdvancedFeaturesTestAccess;
#endif

public:
#if WITH_DEV_AUTOMATION_TESTS || WITH_AUTOMATION_TESTS
  static UNI_ItemDefinition* CreateMockDefinition(
      UObject* Outer, FName Name, FGameplayTag InItemTag, int32 InMaxStackSize = 1,
      int32 InBuyPrice = 0, int32 InSellPrice = 0, ENI_ItemCategory InCategory = ENI_ItemCategory::None);
#endif
  static const FPrimaryAssetType PrimaryAssetType;

  virtual FPrimaryAssetId GetPrimaryAssetId() const override;

  // 将 ItemTag 暴露到 AssetRegistry，使 UNI_ItemRegistrySubsystem 不需要同步
  // TryLoad() 整个 ItemDefinition 即可建立 Tag -> PrimaryAssetId 的元数据索引。
  virtual void GetAssetRegistryTags(FAssetRegistryTagsContext Context) const override;

  /** AssetRegistry 上用于承载 ItemTag 的 Tag 名。 */
  static const FName ItemTagAssetRegistryTag;

  UFUNCTION(BlueprintPure, Category = "Inventory|Definition")
  FGameplayTag GetItemTag() const { return ItemTag; }

  UFUNCTION(BlueprintPure, Category = "Inventory|Definition")
  ENI_ItemCategory GetItemCategory() const { return ItemCategory; }

  UFUNCTION(BlueprintPure, Category = "Inventory|Definition")
  int32 GetMaxStackSize() const;

  int32 GetBaseMaxStackSize() const { return FMath::Max(1, MaxStackSize); }

  UFUNCTION(BlueprintPure, Category = "Inventory|Definition")
  int32 GetBuyPrice() const { return BuyPrice; }

  UFUNCTION(BlueprintPure, Category = "Inventory|Definition")
  int32 GetSellPrice() const { return SellPrice; }

  UFUNCTION(BlueprintPure, Category = "Inventory|Definition")
  TSoftObjectPtr<UTexture2D> GetIcon() const { return Icon; }

  UFUNCTION(BlueprintPure, Category = "Inventory|Definition")
  TSoftObjectPtr<UStaticMesh> GetWorldStaticMesh() const {
    return WorldStaticMesh;
  }

  UFUNCTION(BlueprintPure, Category = "Inventory|Definition")
  TSoftObjectPtr<UStaticMesh> GetHandStaticMesh() const {
    return HandStaticMesh;
  }

  UFUNCTION(BlueprintPure, Category = "Inventory|Definition")
  TSoftObjectPtr<USkeletalMesh> GetHandSkeletalMesh() const {
    return HandSkeletalMesh;
  }

  UFUNCTION(BlueprintPure, Category = "Inventory|Definition")
  FName GetAttachSocket() const {
    return AttachSocket;
  }

  UFUNCTION(BlueprintPure, Category = "Inventory|Definition")
  FTransform GetHeldRelativeTransform() const {
    return HeldRelativeTransform;
  }

  UFUNCTION(BlueprintPure, Category = "Inventory|Definition")
  TSoftClassPtr<ANI_ItemBaseActor> GetPickupActorClass() const {
    return PickupActorClass;
  }

  UFUNCTION(BlueprintPure, Category = "Inventory|Definition")
  TSoftClassPtr<AActor> GetEquippedActorClass() const {
    return EquippedActorClass;
  }

  const TArray<TInstancedStruct<FNI_ItemFragment>>& GetDefaultFragments() const { return DefaultFragments; }
#if WITH_EDITOR
  TArray<TInstancedStruct<FNI_ItemFragment>>& GetDefaultFragments() { return DefaultFragments; }
#endif

#if WITH_EDITOR
  /** Applies a complete set of defaults to a newly-created definition. */
  void ApplyEditorDefaults(const FNI_ItemDefinitionEditorDefaults& Defaults);

  /** Changes only whether/which Actor is used when this item is dropped. */
  void SetPickupActorClassForEditor(
      TSoftClassPtr<ANI_ItemBaseActor> NewPickupActorClass);

  /** Sets the unique ItemTag for editor authoring tools. */
  void SetItemTagForEditor(const FGameplayTag& NewTag) { ItemTag = NewTag; }

  /** Sets the ItemCategory for editor authoring tools based on Tag category. */
  void SetItemCategoryForEditor(ENI_ItemCategory NewCategory) { ItemCategory = NewCategory; }

  /**
   * Finds a default fragment by the exact (script-struct, FragmentTag) key.
   * Duplicate keys are treated as ambiguous and return nullptr instead of
   * silently choosing one. These non-template overloads are used by modular
   * editor providers that discover fragment types at runtime.
   */
  const FNI_ItemFragment* FindDefaultFragmentForEditor(
      const UScriptStruct* FragmentStruct,
      FGameplayTag FragmentTag = FGameplayTag::EmptyTag) const;

  FNI_ItemFragment* FindMutableDefaultFragmentForEditor(
      const UScriptStruct* FragmentStruct,
      FGameplayTag FragmentTag = FGameplayTag::EmptyTag);

  /**
   * Returns the unique matching fragment or appends a default-constructed one.
   * A valid FragmentTag already owned by another struct is a conflict and
   * returns nullptr. Callers own the surrounding transaction and PostEditChange
   * notification so several related edits remain atomic.
   */
  FNI_ItemFragment* FindOrAddMutableDefaultFragmentForEditor(
      const UScriptStruct* FragmentStruct,
      FGameplayTag FragmentTag = FGameplayTag::EmptyTag);

  /** Removes one unique exact-key match; ambiguity leaves the asset untouched. */
  int32 RemoveDefaultFragmentsForEditor(
      const UScriptStruct* FragmentStruct,
      FGameplayTag FragmentTag = FGameplayTag::EmptyTag);

  /** Returns a default fragment for targeted inspection. */
  template <typename TFragment>
  const TFragment* FindDefaultFragment() const {
    for (const TInstancedStruct<FNI_ItemFragment>& Fragment : DefaultFragments) {
      if (Fragment.GetScriptStruct() != TFragment::StaticStruct()) {
        continue;
      }

      if (const TFragment* ConstFragment = Fragment.GetPtr<TFragment>()) {
        return ConstFragment;
      }
    }

    return nullptr;
  }

  /** Returns an owned default fragment for a targeted editor-only mutation. */
  template <typename TFragment>
  TFragment* FindMutableDefaultFragment() {
    for (TInstancedStruct<FNI_ItemFragment>& Fragment : DefaultFragments) {
      if (Fragment.GetScriptStruct() != TFragment::StaticStruct()) {
        continue;
      }

      if (TFragment* MutableFragment = Fragment.GetMutablePtr<TFragment>()) {
        return MutableFragment;
      }
    }

    return nullptr;
  }

  /** Returns an existing fragment or creates one without disturbing others. */
  template <typename TFragment>
  TFragment* FindOrAddMutableDefaultFragment() {
    if (TFragment* Existing = FindMutableDefaultFragment<TFragment>()) {
      return Existing;
    }

    DefaultFragments.Add(
        TInstancedStruct<FNI_ItemFragment>::Make<TFragment>(TFragment{}));
    return DefaultFragments.Last().GetMutablePtr<TFragment>();
  }
#endif

  FNI_ItemManifest BuildManifest(int32 StackCount = 1) const;

private:
  UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Inventory",
            meta = (AllowPrivateAccess = "true", Categories = "GameItems",
                    ToolTip = "物品类型标签。每个物品定义应使用唯一标签，系统会用它查找物品定义、堆叠同类物品并恢复存档。"))
  FGameplayTag ItemTag;

  UPROPERTY(
      EditDefaultsOnly, BlueprintReadOnly, Category = "Inventory",
      meta =
          (AllowPrivateAccess = "true",
           ToolTip = "物品分类。用于背包格子过滤、UI 分类显示和规则判断；运行时 Manifest 会自动从这里同步。"))
  ENI_ItemCategory ItemCategory = ENI_ItemCategory::None;

  UPROPERTY(
      EditDefaultsOnly, BlueprintReadOnly, Category = "Inventory",
      meta =
          (AllowPrivateAccess = "true", ClampMin = "1",
           ToolTip = "最大堆叠数量。大于 1 时会自动生成堆叠 Fragment，不需要在 DefaultFragments 中手动添加 StackableFragment。"))
  int32 MaxStackSize = 1;

  UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Inventory|Economy",
            meta = (AllowPrivateAccess = "true", ClampMin = "0",
                    ToolTip = "商店购买价格。玩家从商人处购买该物品时，每个物品扣除的金额。0 表示免费或不计价。"))
  int32 BuyPrice = 0;

  UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Inventory|Economy",
            meta = (AllowPrivateAccess = "true", ClampMin = "0",
                    ToolTip = "商店出售价格。玩家把该物品卖给商人时，每个物品获得的金额。0 表示不可产生收益或不计价。"))
  int32 SellPrice = 0;

  UPROPERTY(EditDefaultsOnly, BlueprintReadOnly,
            Category = "Inventory|Fragments",
            meta = (AllowPrivateAccess = "true", ExcludeBaseStruct,
                    TitleProperty = "FragmentTag",
                    ToolTip = "默认实例片段。这里只配置描述、图标、消耗效果、随机数值等实例化数据；物品标签、分类、拾取 Actor 和堆叠数量由 ItemDefinition 顶层字段自动生成。"))
  TArray<TInstancedStruct<FNI_ItemFragment>> DefaultFragments;

  UPROPERTY(
      EditDefaultsOnly, BlueprintReadOnly, Category = "Inventory|Assets",
      meta = (AllowPrivateAccess = "true", AssetBundles = "UI",
              ToolTip = "物品 UI 图标。用于背包格子、描述面板、快捷栏等 UI 显示。"))
  TSoftObjectPtr<UTexture2D> Icon;

  UPROPERTY(
      EditDefaultsOnly, BlueprintReadOnly, Category = "Inventory|Assets",
      meta = (AllowPrivateAccess = "true", AssetBundles = "Game",
              EditCondition = "ItemCategory != ENI_ItemCategory::BuildAsset",
              EditConditionHides,
              ToolTip = "世界显示静态网格。用于掉落物或世界表现需要静态网格资源的场景。"))
  TSoftObjectPtr<UStaticMesh> WorldStaticMesh;

  UPROPERTY(
      EditDefaultsOnly, BlueprintReadOnly, Category = "Inventory|Assets",
      meta =
          (AllowPrivateAccess = "true", AssetBundles = "Game",
           EditCondition = "ItemCategory != ENI_ItemCategory::BuildAsset",
           EditConditionHides, DisplayName = "Held Item Static Mesh",
           ToolTip = "手持物品静态网格。用于该物品被玩家或 NPC 持有时的显示，会自动附着到持有者 Mesh 的指定 Socket。"))
  TSoftObjectPtr<UStaticMesh> HandStaticMesh;

  UPROPERTY(
      EditDefaultsOnly, BlueprintReadOnly, Category = "Inventory|Assets",
      meta = (AllowPrivateAccess = "true", AssetBundles = "Game",
              EditCondition = "ItemCategory != ENI_ItemCategory::BuildAsset",
              EditConditionHides, DisplayName = "Held Item Skeletal Mesh",
              ToolTip = "手持物品骨骼网格。仅当物品自身需要骨骼或动画时使用；这不是玩家或 NPC 的身体 Mesh。"))
  TSoftObjectPtr<USkeletalMesh> HandSkeletalMesh;

  UPROPERTY(
      EditDefaultsOnly, BlueprintReadOnly, Category = "Inventory|Assets",
      meta = (AllowPrivateAccess = "true",
              EditCondition = "ItemCategory != ENI_ItemCategory::BuildAsset",
              EditConditionHides, DisplayName = "Attach Socket",
              ToolTip = "手持物品或武器附着的骨骼插槽名称，默认为 hand_rSocket。"))
  FName AttachSocket = TEXT("hand_rSocket");

  UPROPERTY(
      EditDefaultsOnly, BlueprintReadOnly, Category = "Inventory|Assets",
      meta = (AllowPrivateAccess = "true",
              EditCondition = "ItemCategory != ENI_ItemCategory::BuildAsset",
              EditConditionHides, DisplayName = "Held Relative Transform",
              ToolTip = "手持物品相对于插槽的局部变换（位置、旋转、缩放）。"))
  FTransform HeldRelativeTransform = FTransform::Identity;

  UPROPERTY(
      EditDefaultsOnly, BlueprintReadOnly, Category = "Inventory|Assets",
      meta = (AllowPrivateAccess = "true", AssetBundles = "Game",
              EditCondition = "ItemCategory != ENI_ItemCategory::BuildAsset",
              EditConditionHides,
              ToolTip = "拾取物 Actor 类。只能选择 NI_ItemBaseActor 或其蓝图子类，用于物品被丢弃到世界中时生成实体。"))
  TSoftClassPtr<ANI_ItemBaseActor> PickupActorClass;

  UPROPERTY(
      EditDefaultsOnly, BlueprintReadOnly, Category = "Inventory|Assets",
      meta = (AllowPrivateAccess = "true", AssetBundles = "Game",
              EditCondition = "ItemCategory != ENI_ItemCategory::BuildAsset",
              EditConditionHides,
              ToolTip = "装备 Actor 类。预留给需要生成独立装备 Actor 的物品使用，例如武器、工具或可穿戴物。"))
  TSoftClassPtr<AActor> EquippedActorClass;
};
