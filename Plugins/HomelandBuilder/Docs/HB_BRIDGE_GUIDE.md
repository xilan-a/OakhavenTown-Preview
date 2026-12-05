# HomelandBuilder (HB) — 外部系统桥接指南 (External Bridging Guide)

## 概述 (Overview)

`HomelandBuilder` (`Source/HomelandBuilder`) 通过 `Public/Ports/` 下的**六边形契约端口（Hexagonal Ports）**与 `Public/Subsystems/HB_BridgeSubsystem.h` 中的 `FHB_BridgeRegistry` 隔离外部背包、交互与相机系统的具体实现：

1. **背包与经济端口 (`IHB_InventoryAdapter`)**：定义在 `Public/Ports/IHB_InventoryAdapter.h`，负责主背包物品读写、建造背包 (`BuildingBackpack`) 数量扣除与返还、模板建造金币与多材料原子扣除及按比例退款、肥料参数提取与手持物品查询。
2. **交互系统端口 (`IHB_InteractionAdapter`)**：定义在 `Public/Ports/IHB_InteractionAdapter.h`，负责查询交互发起者当前手持物品 `FGameplayTag`，以及在建造预览或特殊状态下抑制外部交互 UI 提示 (`SetPromptSuppression`)。
3. **俯视相机端口 (`IHB_CameraProvider`)**：定义在 `Public/Ports/IHB_CameraProvider.h`，负责建造会话期间俯视相机的激活、平移动画、旋转、缩放与焦点边界约束。

在 Cooker 项目中，`FHB_Module::StartupModule()` 默认注册了基于 `NormalInventory` 的 `FHB_NormalInventoryAdapter` 与基于 `ExampleInteraction` 的 `FHB_ExampleInteractionAdapter`。若将 `HomelandBuilder` 迁移至不使用 `NormalInventory` / `ExampleInteraction` 或需要对接 `GameplayCameras` 的其他项目，可按以下指南实现并注入自定义适配器。

---

## 1. 对接自定义背包与货币系统 (`IHB_InventoryAdapter`)

实现 `IHB_InventoryAdapter`（参考 `Public/Components/Submodules/HB_NormalInventoryAdapter.h` 或无外部依赖的内存参考实现 `HomelandBuilderLevel/Public/Framework/HB_DemoStatefulAdapter.h`）：

```cpp
#include "Ports/IHB_InventoryAdapter.h"
#include "Subsystems/HB_BridgeSubsystem.h"

class FMyProjectInventoryAdapter final : public IHB_InventoryAdapter
{
public:
	virtual bool HasItem(APlayerController* PC, const FGameplayTag& ItemTag, int32 Quantity) const override
	{
		if (!PC || !ItemTag.IsValid() || Quantity <= 0) return false;
		// 查询项目主背包是否包含至少 Quantity 个 ItemTag
		return true;
	}

	virtual bool ConsumeItem(APlayerController* PC, const FGameplayTag& ItemTag, int32 Quantity) override
	{
		if (!PC || !PC->HasAuthority() || !ItemTag.IsValid() || Quantity <= 0) return false;
		// 服务端权威扣除主背包物品（如种子、肥料）
		return true;
	}

	virtual int32 GrantItemCount(APlayerController* PC, const FGameplayTag& ItemTag, int32 Quantity) override
	{
		if (!PC || !ItemTag.IsValid() || Quantity <= 0) return 0;
		// 农作物收获时向玩家发放物品，返回实际成功入库数量
		return Quantity;
	}

	// ... 实现其余建造背包与模板资源扣费/退款接口 ...
};
```

在游戏模块启动或 `AGameModeBase::InitGame` 时注册：

```cpp
FHB_BridgeRegistry::RegisterInventoryAdapter(MakeShared<FMyProjectInventoryAdapter>());
```

---

## 2. 对接自定义交互系统 (`IHB_InteractionAdapter`)

若项目使用自定义射线交互系统而非 `ExampleInteraction`：

```cpp
#include "Ports/IHB_InteractionAdapter.h"
#include "Subsystems/HB_BridgeSubsystem.h"

class FMyProjectInteractionAdapter final : public IHB_InteractionAdapter
{
public:
	virtual FGameplayTag GetPlayerHeldItemTag(APlayerController* PC) const override
	{
		if (!PC) return FGameplayTag();
		// 返回玩家当前快捷栏选中的物品 Tag（如水壶、种子、肥料）
		return FGameplayTag();
	}

	virtual void SetPromptSuppression(APlayerController* PC, FName SourceName, bool bSuppressed) override
	{
		if (!PC) return;
		// 当 SourceName 激活抑制时隐藏交互浮窗，避免与播种/建造 Ghost 预览重叠
	}
};

// 注册：
FHB_BridgeRegistry::RegisterInteractionAdapter(MakeShared<FMyProjectInteractionAdapter>());
```

---

## 3. 对接 `GameplayCameras` 或自定义相机 (`IHB_CameraProvider`)

`UHB_BuildModeSubsystem` 通过 `IHB_CameraProvider`（`#include "Ports/IHB_CameraProvider.h"`）驱动建造相机，默认实现为 `AHB_BuildCameraActor`（`#include "Actors/HB_BuildCameraActor.h"`）。

若项目需要在建造模式中接入 UE 5 `GameplayCameras` 插件（如 `UGameplayCameraComponent`）：

1. 在项目模块中派生 `AHB_BuildCameraActor`（或新建实现 `IHB_CameraProvider` 的 `AActor` 子类）。
2. 在构造函数中挂载 `UGameplayCameraComponent`：
   ```cpp
   #include "Actors/HB_BuildCameraActor.h"
   #include "GameFramework/GameplayCameraComponent.h"

   AMyGameplayBuildCameraActor::AMyGameplayBuildCameraActor()
   {
       GameplayCameraComponent = CreateDefaultSubobject<UGameplayCameraComponent>(TEXT("GameplayCameraComponent"));
       GameplayCameraComponent->SetupAttachment(GetCameraArm());
   }
   ```
3. 在 `Project Settings -> HomelandBuilder -> Build Mode Settings`（`UHB_BuildModeSettings::BuildCameraActorClass`）中将相机类指向你的派生类即可，无需修改 `HomelandBuilder` 源码。
