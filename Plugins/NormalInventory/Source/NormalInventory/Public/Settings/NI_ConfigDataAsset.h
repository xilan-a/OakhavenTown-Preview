// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "UObject/SoftObjectPtr.h"
#include "NI_ConfigDataAsset.generated.h"

class UFont;
class UMaterialInterface;
class UUserWidget;

/**
 * 01. 库存存储、容量、堆叠与整理特性配置
 */
USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_StorageAndOrganizationFeatureConfig
{
	GENERATED_BODY()

	/** 是否启用背包一键自动整理（按标签、堆叠合并重排槽位） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "01_StorageAndOrganization",
		meta = (ToolTip = "是否启用背包一键整理（Sort）。关闭后 ExecuteSortInventory 与 RequestSortInventory 将直接忽略。"))
	bool bEnableInventorySorting = true;

	/** 是否启用容器间快速转移（Shift+点击 / QuickTransfer 命令） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "01_StorageAndOrganization",
		meta = (ToolTip = "是否启用容器间快速转移（QuickTransfer）。关闭后快速转移请求将被拒绝。"))
	bool bEnableQuickTransfer = true;

	/** 是否启用容器级与槽位级标签准入过滤规则 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "01_StorageAndOrganization",
		meta = (ToolTip = "是否启用容器与槽位标签准入过滤（ContainerAllowedItemTags / SlotFilterRules / ItemAdmissionFilter）。关闭后除防自嵌套外跳过标签过滤。"))
	bool bEnableSlotAndContainerFiltering = true;

	/** 全局最大堆叠数量倍率（对可堆叠物品生效，默认 1.0） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "01_StorageAndOrganization",
		meta = (ClampMin = "0.1", ClampMax = "10.0", ToolTip = "全局最大堆叠上限倍率（对 MaxStackSize > 1 的可堆叠物品生效，默认 1.0）。"))
	float GlobalMaxStackSizeScale = 1.0f;

	/** 全局单容器最大槽位数量硬上限 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "01_StorageAndOrganization",
		meta = (ClampMin = "1", ClampMax = "1000", ToolTip = "全局单容器最大槽位数量硬上限（默认 200）。"))
	int32 GlobalMaxSlotCountLimit = 200;
};

/**
 * 02. 外部容器交互、距离校验与交互锁特性配置
 */
USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_InteractionAndContainerFeatureConfig
{
	GENERATED_BODY()

	/** 是否允许外部容器交互（箱子、工作台、商店等外部库存打开与操作） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "02_InteractionAndContainer",
		meta = (ToolTip = "是否允许外部容器交互。关闭后所有外部容器交互请求将被拒绝。"))
	bool bEnableExternalContainerInteraction = true;

	/** 全局容器交互最大距离倍率（默认 1.0） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "02_InteractionAndContainer",
		meta = (ClampMin = "0.1", ClampMax = "5.0", ToolTip = "全局外部容器交互最大距离缩放倍率（乘在组件 MaxInteractionDistance 上，默认 1.0）。"))
	float GlobalInteractionDistanceScale = 1.0f;

	/** 是否启用外部容器交互视线遮挡检测（Line of Sight） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "02_InteractionAndContainer",
		meta = (ToolTip = "是否启用外部容器交互视线遮挡检测。关闭后全局跳过容器交互射线遮挡检查。"))
	bool bEnableInteractionLineOfSightCheck = true;

	/** 是否启用外部容器独占交互锁超时释放保护 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "02_InteractionAndContainer",
		meta = (ToolTip = "是否启用外部容器独占交互锁超时自动释放。"))
	bool bEnableInteractionLockTimeout = true;

	/** 全局交互锁超时时间缩放倍率（默认 1.0） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "02_InteractionAndContainer",
		meta = (ClampMin = "0.1", ClampMax = "10.0", ToolTip = "全局外部容器交互锁超时时间缩放倍率（默认 1.0）。"))
	float GlobalInteractionLockTimeoutScale = 1.0f;
};

/**
 * 03. 商店交易与经济倍率特性配置
 */
USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_ShopAndEconomyFeatureConfig
{
	GENERATED_BODY()

	/** 是否启用商店买卖交易功能 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "03_ShopAndEconomy",
		meta = (ToolTip = "是否启用商店买卖交易。关闭后购买与出售请求均被拒绝。"))
	bool bEnableShopTransactions = true;

	/** 全局向商店购买物品的单价倍率（默认 1.0） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "03_ShopAndEconomy",
		meta = (ClampMin = "0.0", ClampMax = "10.0", ToolTip = "全局玩家从商店购买物品的价格倍率（默认 1.0）。"))
	float GlobalShopBuyPriceScale = 1.0f;

	/** 全局向商店出售物品的回收单价倍率（默认 1.0） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "03_ShopAndEconomy",
		meta = (ClampMin = "0.0", ClampMax = "10.0", ToolTip = "全局玩家向商店出售物品的回收价格倍率（默认 1.0）。"))
	float GlobalShopSellPriceScale = 1.0f;
};

/**
 * 04. 物品消耗、穿戴装备、耐久磨损、弹匣与手持表现特性配置
 */
USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_ItemStateAndEquipmentFeatureConfig
{
	GENERATED_BODY()

	/** 是否启用物品使用/消耗（Consumable）逻辑 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "04_ItemStateAndEquipment",
		meta = (ToolTip = "是否启用物品消耗功能。关闭后 Consume 命令与消耗请求将不扣减物品。"))
	bool bEnableItemConsumption = true;

	/** 是否启用物品穿戴与卸下装备（Equip / Unequip）逻辑 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "04_ItemStateAndEquipment",
		meta = (ToolTip = "是否启用装备穿戴与卸下功能。关闭后 Equip / Unequip 命令将被拒绝。"))
	bool bEnableEquipmentOperations = true;

	/** 是否启用物品耐久度损耗 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "04_ItemStateAndEquipment",
		meta = (ToolTip = "是否启用物品耐久度损耗。关闭后工具/武器使用及持续磨损不再扣减耐久度。"))
	bool bEnableDurabilityConsumption = true;

	/** 全局物品耐久度损耗倍率（默认 1.0） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "04_ItemStateAndEquipment",
		meta = (ClampMin = "0.0", ClampMax = "10.0", ToolTip = "全局耐久度损耗倍率（乘在每次使用磨损和按秒磨损量上，默认 1.0）。"))
	float GlobalDurabilityLossScale = 1.0f;

	/** 是否启用弹匣弹药消耗（关闭时射击/使用不扣减弹匣内子弹） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "04_ItemStateAndEquipment",
		meta = (ToolTip = "是否启用弹匣弹药消耗。关闭后 CommitItemUse / CommitEquippedItemUse 不消耗弹匣余弹。"))
	bool bEnableMagazineAmmoConsumption = true;

	/** 是否启用角色手持物品 3D 视觉组件表现（UNI_HeldItemVisualComponent） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "04_ItemStateAndEquipment",
		meta = (ToolTip = "是否启用手持物品 3D 视觉挂载表现。关闭后自动清理并跳过手持模型/Actor 生成。"))
	bool bEnableHeldItemVisuals = true;
};

/**
 * 05. 世界丢弃、预加载与拾取持久化特性配置
 */
USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_WorldDropAndPickupFeatureConfig
{
	GENERATED_BODY()

	/** 是否允许将库存物品丢弃到世界中生成拾取物 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "05_WorldDropAndPickup",
		meta = (ToolTip = "是否允许将物品丢弃到世界中。关闭后 Drop 命令与丢弃请求将被拒绝。"))
	bool bEnableWorldItemDrop = true;

	/** 全局丢弃物品生成距离缩放倍率（默认 1.0） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "05_WorldDropAndPickup",
		meta = (ClampMin = "0.1", ClampMax = "5.0", ToolTip = "全局世界丢弃物品生成距离缩放倍率（默认 1.0）。"))
	float GlobalDropDistanceScale = 1.0f;

	/** 是否启用物品定义与拾取 Actor 类的流式异步预加载 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "05_WorldDropAndPickup",
		meta = (ToolTip = "是否启用 UNI_ItemRegistrySubsystem 的异步流式预加载功能。"))
	bool bEnablePickupActorPreloading = true;

	/** 是否启用世界摆放拾取物的跨存档拾取状态持久化记录 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "05_WorldDropAndPickup",
		meta = (ToolTip = "是否启用 UNI_PickupPersistenceSubsystem 记录并清理已拾取的世界静态 Actor。"))
	bool bEnablePickupPersistence = true;
};

/**
 * 06. 网络乐观预测、幂等缓存与存档失物招领特性配置
 */
USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_NetworkAndPersistenceFeatureConfig
{
	GENERATED_BODY()

	/** 是否启用客户端库存命令乐观预测（Optimistic Prediction） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "06_NetworkAndPersistence",
		meta = (ToolTip = "是否启用客户端库存命令乐观预测。关闭后客户端命令直接发送服务端 RPC 并等待权威复制回包。"))
	bool bEnableClientOptimisticPrediction = true;

	/** 客户端乐观预测命令超时回滚时间（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "06_NetworkAndPersistence",
		meta = (ClampMin = "0.5", ClampMax = "30.0", ToolTip = "客户端乐观预测命令等待服务端确认的最大超时秒数（默认 3.0 秒）。"))
	float ClientPredictionTimeoutSeconds = 3.0f;

	/** 是否启用服务端库存命令幂等去重缓存（防止网络重传导致重复执行） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "06_NetworkAndPersistence",
		meta = (ToolTip = "是否启用服务端命令 CommandId 幂等缓存。"))
	bool bEnableCommandIdempotencyCache = true;

	/** 服务端允许的客户端命令版本落后最大容忍跨度（超过该跨度判定为 StaleRevision） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "06_NetworkAndPersistence",
		meta = (ClampMin = "1", ClampMax = "1000", ToolTip = "服务端允许客户端 BaseClientRevision 落后于 ServerRevision 的最大容忍阈值（默认 10）。"))
	int32 StaleRevisionToleranceThreshold = 10;

	/** 是否启用存档恢复异常物品自动转入失物招领箱（Lost & Found）与补偿领取 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "06_NetworkAndPersistence",
		meta = (ToolTip = "是否启用失物招领（Lost & Found）自动兜底记录与补偿领取功能。"))
	bool bEnableLostAndFoundRecovery = true;
};

/**
 * NormalInventory 全局功能开关与核心参数配置总表
 */
USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_FeatureConfig
{
	GENERATED_BODY()

	FNI_FeatureConfig();

	/** 01. 库存存储、容量、堆叠与整理 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "01_StorageAndOrganization")
	FNI_StorageAndOrganizationFeatureConfig StorageAndOrganization;

	/** 02. 外部容器交互、距离校验与交互锁 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "02_InteractionAndContainer")
	FNI_InteractionAndContainerFeatureConfig InteractionAndContainer;

	/** 03. 商店交易与经济倍率 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "03_ShopAndEconomy")
	FNI_ShopAndEconomyFeatureConfig ShopAndEconomy;

	/** 04. 物品消耗、穿戴装备、耐久磨损、弹匣与手持表现 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "04_ItemStateAndEquipment")
	FNI_ItemStateAndEquipmentFeatureConfig ItemStateAndEquipment;

	/** 05. 世界丢弃、预加载与拾取持久化 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "05_WorldDropAndPickup")
	FNI_WorldDropAndPickupFeatureConfig WorldDropAndPickup;

	/** 06. 网络乐观预测、幂等缓存与存档失物招领 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "06_NetworkAndPersistence")
	FNI_NetworkAndPersistenceFeatureConfig NetworkAndPersistence;

	/** 默认玩家空间背包主菜单 Widget 蓝图类 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "07_DefaultAssetsAndUI",
		meta = (ToolTip = "组件未显式配置 InventoryMenuClass 时，玩家背包默认使用的空间背包菜单 Widget 类。"))
	TSoftClassPtr<UUserWidget> DefaultSpatialInventoryMenuClass;

	/** 默认箱子/外部容器菜单 Widget 蓝图类 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "07_DefaultAssetsAndUI",
		meta = (ToolTip = "外部容器组件未显式配置 InventoryMenuClass 时默认使用的箱子菜单 Widget 类。"))
	TSoftClassPtr<UUserWidget> DefaultChestInventoryMenuClass;

	/** 默认商店菜单 Widget 蓝图类 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "07_DefaultAssetsAndUI",
		meta = (ToolTip = "商店组件未显式配置 InventoryMenuClass 时默认使用的商店菜单 Widget 类。"))
	TSoftClassPtr<UUserWidget> DefaultShopInventoryMenuClass;

	/** 默认背包/快捷栏格子 Widget 蓝图类 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "07_DefaultAssetsAndUI",
		meta = (ToolTip = "网格或快捷栏未显式配置 GridSlotClass 时默认使用的格子 Widget 类。"))
	TSoftClassPtr<UUserWidget> DefaultInventorySlotClass;

	/** 默认已入格物品 Widget 蓝图类 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "07_DefaultAssetsAndUI",
		meta = (ToolTip = "网格或快捷栏未显式配置 SlottedItemClass 时默认使用的物品格 Widget 类。"))
	TSoftClassPtr<UUserWidget> DefaultSlottedItemClass;

	/** 默认拖拽悬浮物品 Widget 蓝图类 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "07_DefaultAssetsAndUI",
		meta = (ToolTip = "网格未显式配置 HoverItemClass 时默认使用的拖拽悬浮物品 Widget 类。"))
	TSoftClassPtr<UUserWidget> DefaultHoverItemClass;

	/** 默认物品右键弹窗 Widget 蓝图类 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "07_DefaultAssetsAndUI",
		meta = (ToolTip = "网格未显式配置 ItemPopUpClass 时默认使用的物品右键弹窗 Widget 类。"))
	TSoftClassPtr<UUserWidget> DefaultItemPopUpClass;

	/** 默认物品悬浮描述面板 Widget 蓝图类 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "07_DefaultAssetsAndUI",
		meta = (ToolTip = "空间背包未显式配置 ItemDescriptionClass 时默认使用的物品描述面板 Widget 类。"))
	TSoftClassPtr<UUserWidget> DefaultItemDescriptionClass;

	/** 默认世界掉落物基础染色材质 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "07_DefaultAssetsAndUI",
		meta = (ToolTip = "掉落物使用基础几何体且缺少自定义材质时回退使用的染色材质。"))
	TSoftObjectPtr<UMaterialInterface> DefaultDropSurfaceMaterial;

	/** 默认拾取物高亮描边基础材质 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "07_DefaultAssetsAndUI",
		meta = (ToolTip = "UNI_HighLightStaticMesh 未单独配置高亮材质时回退使用的默认高亮材质。"))
	TSoftObjectPtr<UMaterialInterface> DefaultHighlightMaterial;

	/** 可选的外部中文/CJK 回退字体资产（严格只读，置空时使用引擎内置 DroidSansFallback） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "07_DefaultAssetsAndUI",
		meta = (ToolTip = "可选的外部中文字体资产（运行时严格只读不修改）；置空时回退到引擎内置 DroidSansFallback。"))
	TSoftObjectPtr<UFont> FallbackChineseFont;

	/** 槽位过滤标签的短显示名覆盖表（数据驱动本地化，未命中时回退至 Tag 末段） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UI",
		meta = (Categories = "GameItems,FragmentTags",
			ToolTip = "槽位/容器过滤标签的本地化短显示名映射表；未配置时自动回退显示 Tag 最后一段。"))
	TMap<FGameplayTag, FText> FilterTagDisplayNameOverrides;
};

/**
 * NormalInventory 可复用配置预设资产（DataAsset 核）
 * 支持在 Content Browser 中创建多份预设（如硬核生存、街机爽快、轻量性能模式），
 * 并在 Project Settings -> Plugins -> Normal Inventory 中一键切换或运行时动态覆盖。
 */
UCLASS(BlueprintType, Const)
class NORMALINVENTORY_API UNI_ConfigDataAsset : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	static const FPrimaryAssetType PrimaryAssetType;

	/** 预设配置内容 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "NormalInventory", meta = (ShowOnlyInnerProperties))
	FNI_FeatureConfig Config;

	virtual FPrimaryAssetId GetPrimaryAssetId() const override;

	/** 构建硬核生存预设（高耐久磨损、严格视线与距离限制、高买低卖商店税率） */
	UFUNCTION(BlueprintPure, Category = "NormalInventory|Settings")
	static FNI_FeatureConfig MakeRealisticPreset();

	/** 构建街机爽快预设（无限耐久与弹匣、双倍堆叠容量、超远交互距离、高价回收） */
	UFUNCTION(BlueprintPure, Category = "NormalInventory|Settings")
	static FNI_FeatureConfig MakeArcadePreset();

	/** 构建极简性能预设（关闭手持 3D 模型、关闭乐观预测、关闭预加载与多余检测） */
	UFUNCTION(BlueprintPure, Category = "NormalInventory|Settings")
	static FNI_FeatureConfig MakeMinimalPerformancePreset();
};
