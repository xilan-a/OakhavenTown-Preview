# HomelandBuilder 外部依赖审计与解耦规划文档

> 本文档为 HB-WP-0 解耦实施包的核心交付物，依据《HB_HomelandBuilder_后续完善与执行草案.md》编制。
> 目标：将 HomelandBuilderCore 打造为零外部业务耦合的地皮建造平台核心，所有对 NormalInventory、ExampleInteraction、GameplayCameras、ModelViewViewModel 的依赖全部下沉或剥离至对应的 Bridge 模块。

---

## 1. 外部依赖现状总览

当前 `HomelandBuilder.Build.cs` 与 `HomelandBuilder.uplugin` 声明了以下外部插件/模块依赖：
1. **NormalInventory**（项目私有背包插件）
2. **ExampleInteraction**（通用交互插件）
3. **GameplayCameras**（Epic 官方现代相机插件）
4. **ModelViewViewModel**（Epic 官方 MVVM 插件）
5. **NormalInventoryEditor**（`HomelandBuilderEditor` 中的外部工作台依赖）

---

## 2. 逐项依赖调用点与类型审计

### 2.1 NormalInventory (NI)

| 文件路径 | 引用外部类型 | 业务用途 | 拟替代方案 / 抽象接口 | 迁移风险与回退 |
|---|---|---|---|---|
| `Public/Runtime/HB_BuildBackpackBridge.h/.cpp` | `UNI_InventoryBaseComponent`, `FNI_InventoryItemHandle` | 建造背包寻址、放置扣费、拆除退款、资产拥有列表查询 | 抽取 `IHB_InventoryAdapter` 接口，原逻辑移入 `HomelandBuilderInventoryBridge` | 低；Cooker 原调用方切换到 Bridge 注册的适配器 |
| `FarmSystem/Public/HBF_PlantAssetDefinition.h/.cpp` | `UNI_ItemDefinition`, `UNI_ItemFragment` | 种子资产软引用、产出物品软引用、数据校验 | Core 中仅保存 `FGameplayTag` 与 `FPrimaryAssetId`；DA 校验与资产引用移入 Editor/Bridge | 中；需确保存档与资产反序列化时兼容旧 Tag 映射 |
| `FarmSystem/Public/HBF_FertilizerFragment.h` | 继承 `UNI_ItemFragment` | 肥料物品的 NI Fragment 扩展 | 移入 `HomelandBuilderInventoryBridge` 模块 | 低；纯扩展结构，运行时由 Tag 识别效果 |
| `FarmSystem/Public/HBF_SoilInteractableComponent.cpp` | `UNI_InventoryBaseComponent`, `UNI_ItemDefinition` | 手持肥料/水壶时交互消耗背包物品 | 通过 `IHB_InventoryAdapter` 进行玩家物品查询与扣除 | 低；接口提供 `HasItem` 与 `ConsumeItem` |
| `FarmSystem/Private/HBF_FarmingSubsystem.cpp` | `UNI_InventoryBaseComponent` | 收获时将产物加入玩家主背包 | 通过 `IHB_InventoryAdapter::GrantItems` 发放收获奖励 | 低；标准发放接口 |
| `TemplateSystem/Public/Data/HBT_TemplateTypes.h` | 注释及材料扣除约定 | 模板订单所需资源扣除 | 统一使用 `FGameplayTag` + `Count` 抽象资源凭证 | 无风险 |
| `TemplateSystem/Private/Runtime/HBT_TemplateAuthorityService.cpp` | `UNI_InventoryBaseComponent` | 下单扣除 Money 与资源、取消退款 | 通过 `IHB_InventoryAdapter::ConsumeResources` 与 `RefundResources` 执行 | 低；统一原子事务 |
| `Public/UI/HB_BuildModeViewModel.h/.cpp` | `UNI_InventoryBaseComponent` | 建造模式 UI 实时监听背包物品变动 | 移入 `HomelandBuilderMVVM` 模块或通过 Core 的原生代理中转 | 低 |
| `HomelandBuilderEditor/Private/Authoring/*` | `NormalInventoryEditor` 类型 | 在 NI 工作台中嵌入建筑/农场属性页 | 整体移入 `HomelandBuilderEditorInventoryBridge` | 低；Core Editor 不再硬依赖 NI Editor |

### 2.2 ExampleInteraction (EI)

| 文件路径 | 引用外部类型 | 业务用途 | 拟替代方案 / 抽象接口 | 迁移风险与回退 |
|---|---|---|---|---|
| `Public/Runtime/HB_PlacedActorBase.h` | 包含 `EI_InteractableComponent.h` | 基础放置物对交互组件的默认集成 | 移除头文件包含；通过接口 `IHB_InteractableTarget` 或由 Bridge 动态挂载 | 低；蓝图可直接挂组件或通过 Bridge 绑定 |
| `Public/Runtime/HB_BuildStationInteractableComponent.h/.cpp` | 继承 `UEI_InteractableComponent` | 建造工作台的交互触发与进入建造模式 | 移入 `HomelandBuilderInteractionBridge` 模块，或派生自通用交互基类 | 低 |
| `FarmSystem/Public/HBF_SoilInteractableComponent.h/.cpp` | 继承 `UEI_InteractableComponent` | 耕地浇水、施肥交互 | 移入 `HomelandBuilderInteractionBridge` | 低；保持组件类名一致以兼容现有关卡资产 |
| `FarmSystem/Public/HBF_PlantInteractableComponent.h/.cpp` | 继承 `UEI_InteractableComponent` | 作物成熟收获、枯萎拔除交互 | 移入 `HomelandBuilderInteractionBridge` | 低 |
| `TemplateSystem/Public/Runtime/HBT_TemplateInteractableComponent.h/.cpp` | 继承 `UEI_InteractableComponent` | 模板地皮交互打开订单面板 | 移入 `HomelandBuilderInteractionBridge` | 低 |

### 2.3 GameplayCameras

| 文件路径 | 引用外部类型 | 业务用途 | 拟替代方案 / 抽象接口 | 迁移风险与回退 |
|---|---|---|---|---|
| `Public/Runtime/HB_BuildCameraActor.h/.cpp` | `UGameplayCameraComponent`, `UCameraAsset` | 建造俯视相机的 SpringArm 与 FOV 驱动 | 抽象 `IHB_CameraProvider` 接口；Core 提供基于原生 `UCameraComponent` 的轻量默认相机；GameplayCamera 实现移至 `HomelandBuilderGameplayCameraBridge` | 低；避免无插件环境下 ensure 与编译阻断 |
| `Public/Runtime/HB_BuildModeSubsystem.h/.cpp` | `AHB_BuildCameraActor` | 建造模式下激活/切换 ViewTarget | 通过抽象的 CameraActor 基类或 `IHB_CameraProvider` 操作 | 低 |

### 2.4 ModelViewViewModel (MVVM)

| 文件路径 | 引用外部类型 | 业务用途 | 拟替代方案 / 抽象接口 | 迁移风险与回退 |
|---|---|---|---|---|
| `Public/UI/HB_AssetCatalogEntryViewModel.h/.cpp` | 继承 `UMVVMViewModelBase` | 资产目录项 MVVM 绑定 | 移入 `HomelandBuilderMVVM` 模块；Core 保留纯数据快照 `FHB_AssetCatalogEntryData` | 低；UI 与核心解耦 |
| `Public/UI/HB_BuildModeViewModel.h/.cpp` | 继承 `UMVVMViewModelBase` | 建造面板主 ViewModel | 移入 `HomelandBuilderMVVM` 模块 | 低 |
| `TemplateSystem/Public/UI/HBT_Template*.h/.cpp` | 继承 `UMVVMViewModelBase` | 模板建造目录与条目 ViewModel | 移入 `HomelandBuilderMVVM` 模块 | 低 |

---

## 3. 目标模块架构图

```text
HomelandBuilderCore (必选 Runtime)
  ├─ Core: ParcelId, PlacedObjectId, LayoutTypes, AssetDefinitions
  ├─ Authority: BuildAuthorityService, SnapRegistry, Rules
  ├─ Net: BuildReplicationComponent (FastArray)
  ├─ Subsystem: BuildModeSubsystem (Session / Prediction / Undo)
  ├─ Domain: FarmSystem Core, TemplateSystem Core
  └─ Interfaces:
       ├─ IHB_InventoryAdapter (抽象库存/背包交易接口)
       ├─ IHB_InteractionAdapter (抽象交互提示与事件接口)
       ├─ IHB_CameraProvider (抽象相机适配接口)
       └─ IHB_BuildViewModelAdapter (抽象 UI 状态快照接口)

HomelandBuilderInventoryBridge (可选 Runtime)
  ├─ 依赖: HomelandBuilderCore + NormalInventory
  └─ 实现: NI_InventoryAdapter (建造背包、种子种植、作物收获、模板资源扣除)

HomelandBuilderInteractionBridge (可选 Runtime)
  ├─ 依赖: HomelandBuilderCore + ExampleInteraction
  └─ 实现: EI_InteractionAdapter (BuildStation / Soil / Plant / Template 地皮交互)

HomelandBuilderGameplayCameraBridge (可选 Runtime)
  ├─ 依赖: HomelandBuilderCore + GameplayCameras
  └─ 实现: HB_GameplayCameraActor / CameraProvider

HomelandBuilderMVVM (可选 Runtime/UI)
  ├─ 依赖: HomelandBuilderCore + ModelViewViewModel + UMG
  └─ 实现: 各类 UMVVMViewModelBase 派生类与 Widget 动态绑定

HomelandBuilderEditor (必选 Editor)
  ├─ 依赖: HomelandBuilderCore + UnrealEd + Slate
  └─ 资产工厂、Viewport 放置预览、Snap 辅助可视化

HomelandBuilderEditorInventoryBridge (可选 Editor)
  ├─ 依赖: HomelandBuilderEditor + NormalInventoryEditor
  └─ Item Workbench Sections (Building & Farming Sections)
```

---

## 4. 实施策略与依赖门禁 (Dependency Gate)

1. **零外部类型泄漏门禁**：
   - HomelandBuilderCore 源代码目录下严禁出现 `#include "*NI_*"`、`#include "*EI_*"`、`#include "*GameplayCamera*"`、`#include "*MVVM*"`.
2. **多配置编译矩阵验证**：
   - Matrix 1: `HomelandBuilderCore` 独立编译（关闭 NI/EI/MVVM/GameplayCameras 依赖）；
   - Matrix 2: `HomelandBuilderCore` + `InventoryBridge`；
   - Matrix 3: `HomelandBuilderCore` + `InteractionBridge`；
   - Matrix 4: 全量工程（所有 Bridge 启用）编译与 84+ 项单元测试全部通过。
