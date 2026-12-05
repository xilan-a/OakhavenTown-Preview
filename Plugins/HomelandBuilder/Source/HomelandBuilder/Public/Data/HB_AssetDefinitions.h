// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "Types/HB_CoreTypes.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "UObject/SoftObjectPtr.h"
#include "HB_AssetDefinitions.generated.h"

class AActor;
class UMaterialInterface;
class UStaticMesh;
class UTexture2D;
class UWorld;
class UBuildPlacementRuleBase;

UENUM(BlueprintType)
enum class EHB_RenderMode : uint8
{
	/** 走 HISM 实例化渲染（默认）。适合纯装饰、非交互的家具/建筑构件，性能最优。 */
	ISM,
	/** 客户端本地 SpawnActor 渲染。适合需要挂载交互组件、SmartObject、功能组件的家具。 */
	Actor,
};

USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FBuildVariantDefinition
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder", meta=(ToolTip="变体的唯一标识，例如 Red、Wooden。同一资产内不能重复，会写进运行时数据用于回查。"))
	FName VariantId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder", meta=(ToolTip="UI 中显示给玩家的变体名字。"))
	FText DisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder", meta=(ToolTip="此变体占用的变体位掩码（按位 OR 进 PlacedObject.VariantBits）。多个变体可以共存，不冲突的位组合即可。"))
	int32 VariantBits = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder", meta=(Categories="HomelandBuilder.Variant", ToolTip="变体分类 Tag，方便规则/UI 按 Tag 过滤变体。"))
	FGameplayTagContainer VariantTags;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder", meta=(AssetBundles="Game", ToolTip="可选：本变体使用的网格替换。留空则继承资产默认 PreviewMesh。"))
	TSoftObjectPtr<UStaticMesh> MeshOverride;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder", meta=(AssetBundles="Game", ToolTip="可选：本变体使用的材质替换。留空则使用网格自带材质。"))
	TSoftObjectPtr<UMaterialInterface> MaterialOverride;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder", meta=(ToolTip="本变体的染色色值，会传给材质参数（需要材质支持染色参数）。"))
	FLinearColor Tint = FLinearColor::White;
};

USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FBuildSocketDefinition
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder", meta=(ToolTip="插槽名（资产范围内唯一）。用于贴墙/桌面/天花板等挂载点的定位。"))
	FName SocketName = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder", meta=(Categories="HomelandBuilder.Socket", ToolTip="插槽分类 Tag，匹配资产 AllowedSocketTags 决定能否挂载。"))
	FGameplayTag SocketTag;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder", meta=(ToolTip="插槽相对资产原点的局部 Transform。"))
	FBuildTransform LocalTransform;
};

UCLASS(BlueprintType)
class HOMELANDBUILDER_API UBuildingAssetDefinition : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	static const FPrimaryAssetType PrimaryAssetType;
	/** Stable Asset Registry key used by the Item workbench without loading assets. */
	static const FName InventoryItemTagAssetRegistryTag;
	virtual void GetAssetRegistryTags(FAssetRegistryTagsContext Context) const override;
	virtual FPrimaryAssetId GetPrimaryAssetId() const override;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HomelandBuilder", meta=(ToolTip="UI 中显示给玩家的资产名字（如 木椅、油画）。"))
	FText DisplayName;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HomelandBuilder", meta=(ToolTip="详细描述，可在资产详情面板/Tooltip 中显示。"))
	FText Description;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HomelandBuilder", meta=(AssetBundles="UI", ToolTip="UI 列表/Hotbar 用的图标贴图。"))
	TSoftObjectPtr<UTexture2D> Icon;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HomelandBuilder", meta=(AssetBundles="Game", ToolTip="默认预览/放置使用的静态网格。变体 MeshOverride 优先级更高。Actor 模式下也用于 Ghost 与 Demolish 高亮回退。"))
	TSoftObjectPtr<UStaticMesh> PreviewMesh;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HomelandBuilder", meta=(ToolTip="渲染模式：ISM 走 HISM 桶（默认，纯装饰）；Actor 走客户端本地 SpawnActor（可挂交互/功能组件）。"))
	EHB_RenderMode RenderMode = EHB_RenderMode::ISM;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HomelandBuilder", meta=(EditCondition="RenderMode==EHB_RenderMode::Actor", AssetBundles="Game", ToolTip="Actor 模式下要 Spawn 的 Actor 类。建议继承 AHB_PlacedActorBase 以便接收 Layout 通知。ISM 模式下忽略。"))
	TSoftClassPtr<AActor> ActorClass;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HomelandBuilder", meta=(ToolTip="资产占地的包围盒尺寸（单位：厘米）。Coarse 阶段用于地皮边界判定。"))
	FVector FootprintSize = FVector::ZeroVector;

	/** 运行时缓存的足迹尺寸，避免每帧反复遍历 CDO 的 UBoxComponent。 */
	mutable FVector CachedFootprintSize = FVector::ZeroVector;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HomelandBuilder", meta=(ToolTip="放置后使用的碰撞预设名（NoCollision、BlockAll 等）。留空则使用网格自带碰撞。"))
	FName CollisionProfileName = NAME_None;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HomelandBuilder", meta=(Categories="HomelandBuilder.Asset", ToolTip="资产分类 Tag，用于规则匹配和 UI 过滤（如 家具、装饰、灯具）。"))
	FGameplayTagContainer AssetTags;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HomelandBuilder", meta=(Categories="HomelandBuilder.Socket", ToolTip="本资产允许挂载到的插槽 Tag 集合。空表示不限插槽。"))
	FGameplayTagContainer AllowedSocketTags;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HomelandBuilder", meta=(ToolTip="可选变体列表（颜色/材质/网格替换）。运行时通过 VariantBits 选取。"))
	TArray<FBuildVariantDefinition> Variants;

	UPROPERTY(EditDefaultsOnly, Instanced, BlueprintReadOnly, Category="HomelandBuilder|Rules", meta=(ToolTip="资产级放置规则。客户端预览与服务端权威提交流程都会重新执行这些规则。"))
	TArray<TObjectPtr<UBuildPlacementRuleBase>> PlacementRules;

	// ======== 建造背包 / 库存桥接 ========================================================
	// 建造资产与玩家"建造背包"通过 GameplayTag 双向绑定：
	//  - 玩家拥有建造背包库存中相同 ItemTag 的物品才能在建造面板看到对应卡片；
	//  - 放置成功 -> 建造背包数量 -1；拆除/取消拾起 -> +1（取决于 bRefundOnDemolish）。
	// 留空表示该资产不走背包（无限可用，便于调试或全局解锁项）。

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HomelandBuilder|Backpack",
		meta=(Categories="GameItems",
			ToolTip="与本资产对应的库存物品 Tag（建议与 IHB_ItemDefinition 资产的 ItemTag 完全一致）。空=该资产不消耗背包。"))
	FGameplayTag InventoryItemTag;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HomelandBuilder|Backpack",
		meta=(ToolTip="拆除已放置的本资产时，是否退还 1 件回建造背包。默认 true。"))
	bool bRefundOnDemolish = true;

	/** 在变体列表中按 VariantBits 查找匹配项；对作物等高位标志/Stage 变体支持重写解包匹配。 */
	virtual const FBuildVariantDefinition* FindMatchingVariant(int32 InVariantBits) const;

#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif
};
