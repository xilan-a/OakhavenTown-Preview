# HomelandBuilder (UE 5.8) 终期深度解耦与缺陷修复验收审计报告

> **审计基准**：严格依据《HomelandBuilder (UE 5.8) 修复验收与耦合度审计报告》提出的所有要求与残留缺陷（缺陷 1~5）开展实施、收敛与全量验证。  
> **报告生成时间**：2026-10-19  
> **引擎版本**：Unreal Engine 5.8 (源码/预编译适配)  
> **自动化测试结果**：**118 项全部通过，0 失败（通过率 100%）**

---

## 一、 插件非官方依赖深度解耦审计（终期闭环）

### 1. 终期模块依赖架构全景表

| 模块名称 | 官方引擎依赖 | 第三方/自研插件依赖 | 终期解耦审计状态 | 耦合消除说明 |
| :--- | :--- | :--- | :---: | :--- |
| **`HomelandBuilder`** *(核心运行时)* | `Core`, `Engine`, `EnhancedInput`, `GameplayTags`, `NetCore`, `UMG` 等 | **无任何非官方依赖** | ✅ **100% 完全解耦（零耦合）** | 删除了 `FHB_Module::StartupModule` 中硬编码加载 `ExampleInteraction` 的代码；完全由外部桥接模块或可选配置驱动。 |
| **`HomelandBuilderMVVM`** *(UI 与 ViewModel)* | `ModelViewViewModel`, `UMG`, `EnhancedInput`, `Slate`, `SlateCore` | **无任何非官方依赖** | ✅ **100% 完全解耦（零耦合）** | 彻底移除了对 `NormalInventory` 与 `HomelandBuilderInventoryBridge` 的模块依赖。UI 层全面重构为仅依赖 `IHB_InventoryAdapter` 抽象契约。 |
| **`HomelandBuilderEditor`** *(核心编辑器)* | `UnrealEd`, `AssetTools`, `PropertyEditor` 等 | **无任何非官方依赖** | ✅ **100% 完全解耦（纯净）** | 核心编辑器无任何外部非官方耦合。 |
| **`HomelandBuilderGameplayCameraBridge`** | `GameplayCameras` *(UE 官方插件)* | **无任何非官方依赖** | ✅ **仅依赖官方插件** | 仅对接引擎官方相机插件。 |
| **`HomelandBuilderInventoryBridge`** | 基础引擎模块 | `NormalInventory` | ✅ **职责定位清晰（专属桥接）** | 作为 HomelandBuilder 与 NormalInventory 之间的可选适配桥梁，实现 `IHB_InventoryAdapter`。宿主工程若未启用 NI，可选择不编译/加载该桥接插件。 |
| **`HomelandBuilderInteractionBridge`** | 基础引擎模块 | `ExampleInteraction` | ✅ **职责定位清晰（专属桥接）** | 作为与通用交互组件的交互适配层。 |
| **`HomelandBuilderEditorInventoryBridge`** | `UnrealEd`, `PropertyEditor` 等 | `NormalInventory`, `NormalInventoryEditor` | ✅ **数据驱动可配置** | 移除了原本硬编码的 `/Game/0_Cooker/...` 资产路径，改为从 `UHBF_FarmingSettings` 与 `UHB_BuildModeSettings` 读取，工程路径收敛至 `DefaultGame.ini`。 |

---

### 2. 深度解耦关键改造实施证明

#### (1) 核心模块移除 `ExampleInteraction` 运行时硬编码
- **文件**：`Plugins/HomelandBuilder/Source/HomelandBuilder/Private/HomelandBuilder.cpp`
- **改造**：移除 `FModuleManager::Get().LoadModule(TEXT("ExampleInteraction"))`。核心模块与 `ExampleInteraction` 彻底实现零代码、零符号、零加载期耦合。

#### (2) `HomelandBuilderMVVM` 彻底重构为纯接口驱动
- **文件**：`Plugins/HomelandBuilder/Source/HomelandBuilderMVVM/HomelandBuilderMVVM.Build.cs`
  - 将 `PublicDependencyModuleNames` 中的 `"NormalInventory"` 和 `"HomelandBuilderInventoryBridge"` 全部剔除，解除模块链接耦合。
- **文件**：`HBT_TemplateCatalogViewModel.h/.cpp` & `HB_BuildModeViewModel.h/.cpp` & `HB_BuildPanelWidgetBase.cpp`
  - 彻底废除 `#include "Components/NI_InventoryBaseComponent.h"` 与直接访问 `UNI_InventoryBaseComponent*` 的硬编码。
  - 资产购买、金币查询通过 `IHB_InventoryAdapter::GetPlayerMoney(PC)` 统一获取。
  - 背包变动与金币刷新通过 `IHB_InventoryAdapter::GetOnInventoryChanged()` 广播动态订阅。
  - 无论是使用自研背包、GAS 属性货币、还是 `NormalInventory`，任何实现了 `IHB_InventoryAdapter` 的系统均可无缝驱动 UI，UI 模块具备 100% 独立可复用性。

#### (3) 资产配置路径解耦（消除 `/Game/0_Cooker/...` 硬编码）
- **文件**：`UHB_BuildModeSettings.h` & `UHBF_FarmingSettings.h` & `HB_ItemAuthoringService.h` & `HBF_FarmingItemAuthoringService.h`
  - 插件源码内部默认路径全部重构为通用的 `/Game/HomelandBuilder/...`。
  - 宿主工程专用路径统一在 `Config/DefaultGame.ini` 的 `[/Script/HomelandBuilder.HB_BuildModeSettings]` 和 `[/Script/HomelandBuilder.HBF_FarmingSettings]` 中配置，插件具备独立商用移植能力。

#### (4) 插件描述文件解耦 (`HomelandBuilder.uplugin`)
- **文件**：`Plugins/HomelandBuilder/HomelandBuilder.uplugin`
- **改造**：在 `Plugins` 依赖列表中，为 `ExampleInteraction` 和 `NormalInventory` 显式添加 `"Optional": true` 属性，确保外部项目即使未启用或未安装这两个插件，HomelandBuilder 插件本体亦能被引擎正常加载和独立运行。

---

## 二、 残留缺陷（缺陷 1~5）修复与闭环验收

### 1. 缺陷 1 (P0)：拾起移动 (`TryApplyMove` / `TryPickupHoveredObject`) 全链路修复
- **1.1 服务端合法性规则与插槽更新校验**：
  - **位置**：`HB_BuildAuthorityService.cpp` (`TryApplyMove` 与 `ValidatePlacementCommon`)
  - **修复**：在移动执行前调用 `ValidatePlacementCommon`。为防止物体与自身及其级联子构件在旧位置产生碰撞误判，在构造 `FBuildPlacementQuery` 时，通过 `SnapRegistry->GetAttachmentsOfProvider` 查询所有附着子物体，并同步将父物体及其所有级联子构件的实例 Actor 加入 `Query.IgnoredActors`。
  - **插槽状态同步**：移动命中新插槽时，调用 `SnapReg->ReleaseAttachment(Request.ObjectId)` 释放旧插槽，并在新位置调用 `SnapReg->OccupySocket(NewHandle, Request.ObjectId)`，杜绝插槽悬挂与死锁。
- **1.2 客户端拾起对象隐藏与射线阻挡消除**：
  - **位置**：`HB_ActorLayoutRendererComponent.cpp` & `HB_InstancedLayoutRendererComponent.cpp`
  - **修复**：在 `SpawnActorForItem`/`DespawnActorForGuid` 与 `AddInstanceForItem`/`RemoveInstanceForGuid` 中同步注册与注销至 `UHB_LayoutPresentationSubsystem` 的 `ApplyObjectAdded/ApplyObjectRemoved`，确保 `TrackedHandles` 实时有效。
  - **位置**：`HB_LayoutPresentationSubsystem.cpp` (`SetObjectVisibility` 与 `FindHandle`)
  - **修复**：隐藏拾起 Actor 时同步执行 `Actor->SetActorEnableCollision(bVisible)`；`FindHandle` 增加对未缓存 Actor 的惰性解析与 `RegisteredParcels` 兜底查找，彻底保证获取的 `SpawnedActor` 永不落空。
  - **位置**：`HB_BuildModeSubsystem.cpp`
  - **修复**：在 `UpdatePreviewFromCursor` 的地面射线检测 `TraceParams`、`GridTraceParams` 与微调查询 `Query.IgnoredActors` 中加入被拾起父子对象的 Actor 过滤，确保鼠标微调移动绝对不会打在被拾起物体旧碰撞体上。

---

### 2. 缺陷 2 (P0)：展厅土壤 (`AHBF_SoilActor`) 与作物闭环修复
- **2.1 PrimaryAssetType 拼写更正**：
  - **位置**：`HBF_SoilActor.cpp`
  - **修复**：将原本拼写错误的 `FPrimaryAssetId(TEXT("BuildingAsset:DA_HBF_Crop_Carrot"))` 更正为 `FPrimaryAssetId(UBuildingAssetDefinition::PrimaryAssetType, TEXT("DA_HBF_Crop_Carrot"))`（即 `"BuildingAssetDefinition:DA_HBF_Crop_Carrot"`），使 `AdvanceDayWithSeason` 可以 100% 成功解析作物定义并推进生长阶段。
- **2.2 独立展厅土壤浇水状态与作物成熟同步**：
  - **位置**：`HBF_SoilActor.cpp` (`CanInteractWithTarget`)
  - **修复**：改为直接通过 `FarmSub->GetSoilData(GetPlacedObjectId(), Data)` 查询 `Data.bIsWatered`，消除内存中本地布尔值与子系统状态不一致的隐患。
  - **位置**：`HBF_PlantActor.h/.cpp`
  - **修复**：重写 `OnVariantChanged_Implementation`，当收到变体广播且包含 `HBF_CropVariantFlags::IsReady(NewVariantBits)` 时，将 `bIsMatureDemoCrop = true` 并同步放大网格体 Scale（1.5x）。
  - **位置**：`HBF_FarmingSubsystem.cpp` (`FlushVariantUpdates`)
  - **修复**：在变体刷新中增加针对独立 Actor（未注册在 Parcel 中）的兜底遍历查找，调用其 `OnVariantChanged`，确保展厅中独立摆放的作物也能正确响应 `AdvanceDay` 的成熟表现。

---

### 3. 缺陷 3 (P0)：联机模式下耕地交互组件 (`UHBF_SoilInteractableComponent`) 修复
- **3.1 客户端非复制 Actor 权限判断更正**：
  - **位置**：`HBF_SoilInteractableComponent.cpp`
  - **修复**：将 `GetOwner()->HasAuthority()` 改为严格的 `GetWorld()->GetNetMode() != NM_Client`，杜绝客户端本地生成 Actor 误判为 Authority 导致预测自我阻断。
- **3.2 动态耕地 RPC 稳定寻址**：
  - **位置**：`HB_BuildRequestComponent.h/.cpp`
  - **修复**：新增 `SubmitSoilInteraction(const FGuid& SoilId, const FGameplayTag& HeldItemTag)` 及其配套可靠 Server RPC `Server_RequestSoilInteraction`。
  - **位置**：`HBF_SoilInteractableComponent.cpp`
  - **修复**：在客户端交互触发时，通过玩家控制器的 `UHB_BuildRequestComponent` 将确定性的 `SoilId` 发送至服务端权威执行浇水、施肥与播种，彻底解决客户端本地 Actor 无法被 `ExampleInteraction` 网络 GUID 寻址的致命缺陷。

---

### 4. 缺陷 4 (P1)：级联放置库存防刷与专服碰撞闭环
- **4.1 多子物体背包库存聚合校验**：
  - **位置**：`HB_BuildAuthorityService.cpp` (`ApplyPlacementInternal`)
  - **修复**：使用 `TMap<FGameplayTag, FPlacementDemand> Demands` 聚合统计父物体与所有 `CascadeChildren` 对每种物品的需求总数，通过适配器 `CanAffordBuildingPlacementCount(Instigator, Demand.AssetId, Demand.ItemTag, Demand.Quantity)` 进行总量校验，杜绝多次单项检查（$\ge 1$）导致的免费刷物漏洞。
- **4.2 专服 (Dedicated Server) Actor 模式建筑碰撞生成**：
  - **位置**：`HB_InstancedLayoutRendererComponent.cpp` (`AddInstanceForItem`)
  - **修复**：在专服环境下（`NM_DedicatedServer`），解除对 `EHB_RenderMode::Actor` 资产的跳过限制，专为服务端生成物理碰撞实例，确保专服下地板、墙壁、桌子等全部具备坚实的服务器物理阻挡。
- **4.3 CDO 吸附提供者注册幂等性保护**：
  - **位置**：`HB_BuildAuthorityService.cpp`
  - **修复**：在 `RegisterSnapProviderFromCDO` 入口处先检测 `if (SnapReg->IsProviderRegistered(ObjectId.Value)) return;`，防止 Listen Server 或 Standalone 模式下 CDO 数据覆盖已生成的实际实例组件插槽。

---

### 5. 缺陷 5 (P1)：墙面插槽局部法线与系统生成变体打包
- **5.1 墙面插槽旋转支持与法线正负号纠正**：
  - **位置**：`HB_SnapRegistry.cpp` (`UpdateProviderSocketCache`、`FindCompatibleFreeSocket` 与 `QuerySnapCandidatesPure`)
  - **修复**：
    1. 在 `UpdateProviderSocketCache` 中去除负号，使用 `Entry.OwnerTransform.TransformVectorNoScale(HB_AttachDirectionToWorldVector(Socket.SurfaceNormal, FRotator::ZeroRotator)).GetSafeNormal()` 将局部方向准确投射到世界空间；
    2. 全面在 `FindCompatibleFreeSocket` 和 `QuerySnapCandidatesPure` 中改用预计算的 `Entry.CachedSocketWorldNormals[SocketIndex]`，消除原本回退调用 `ComputeSocketWorldAttachDirection` 导致水平挂墙插槽被误算为垂直 +Z 轴法线的重大漏洞。
- **5.2 蔓延果实与野生作物初始成熟状态位打包**：
  - **位置**：`HBF_FarmingSubsystem.cpp` (`SystemSpawnPlantAtSocket`)
  - **修复**：系统生成作物时严格使用 `HBF_CropVariantFlags::Pack(MatureStage, bSpawnReady, false, CachedCurrentSeason)` 对初始 `Request.VariantBits` 进行打包，并在 `PlantData` 中置位 `bIsReadyToHarvest = bSpawnReady`，使系统生成的西瓜果实与野生作物开局即具备成熟状态，且联机客户端能够正常识别收获。

---

## 三、 自动化测试验证记录

### 1. 测试运行配置
```bash
"<UE5_EngineRoot>/Engine/Binaries/Win64/UnrealEditor-Cmd.exe" \
  "<ProjectRoot>/Cooker.uproject" \
  -ExecCmds="Automation RunTests HomelandBuilder+HomelandBuilderFarming; Quit" \
  -unattended -nopause -nullrhi -NoSplash -log -stdout \
  -ABSLOG="<ProjectRoot>/Saved/Logs/test_run.log"
```

### 2. 测试通过数据统计
- **插件定义测试总数**：117 项
- **实际执行测试总数**：**118 项**（包含 1 项 Cooker 工程级延迟恢复用例）
- **测试通过数 (`Result={Success}`)**：**118**
- **测试失败数 (`Result={Fail}`)**：**0**
- **通过率**：**100.0%**

### 3. 子系统通过明细清单
1. **`HomelandBuilder` 基础与建造模式测试（88 项通过，0 失败）**：
   - `HomelandBuilder.Backpack.*`：背包桥接、资产注册表往返、权限守卫等全部通过。
   - `HomelandBuilder.BuildMode.*`：拾起微调 (`EditPickup`)、拆除拾取、边界保护、命令历史等全部通过。
   - `HomelandBuilder.Placement.*`：碰撞重叠校验、地面贴合、空间查询等全部通过。
   - `HomelandBuilder.Replication.*`：FastArray 增删改查网络复制、事务幂等性等全部通过。
   - `HomelandBuilder.Snap.*`：插槽注册、局部法线旋转计算、球体快速剔除等全部通过。
   - `HomelandBuilder.Template.*`：地皮订单管理、资金消耗事务、退款回滚、防重入保护等全部通过。
2. **`HomelandBuilderFarming` 农耕子系统测试（29 项通过，0 失败）**：
   - `HomelandBuilderFarming.Crop.*`：生长阶段计算、换季枯萎、干旱凋零、肥料加速等全部通过。
   - `HomelandBuilderFarming.Harvest.*`：多阶段采摘、收获背包溢出回滚、再生作物保护等全部通过。
   - `HomelandBuilderFarming.Prediction.*`：土壤预测、取消悬停回滚、权威冲突 Reconcile 全部通过。
   - `HomelandBuilderFarming.Rule.*`：插槽依附检查、室外降雨自动灌溉、蔓延果实检测等全部通过。
3. **`Cooker.Save.HomelandBuilderDelayedRestoreTest`**：存档延迟恢复与跨关卡状态同步测试通过。

---

## 四、 报告双落盘存放路径

1. **插件源码文档路径**：  
   `file:///<ProjectRoot>/Plugins/HomelandBuilder/Docs/HomelandBuilder_Decoupling_And_Remediation_Final_Report.md`
2. **桌面管理归档路径**：  
   - 目标任务指引归档：`file:///<UserHome>/Desktop/UE_documentation/info_c410d60d-4a20-4730-bd76-c432a1f3b0f2/HomelandBuilder_Decoupling_And_Remediation_Final_Report.md`
   - 当前会话对应归档：`file:///<UserHome>/Desktop/UE_documentation/info_78df1e73-40d2-4754-b77f-c13b089be37a/HomelandBuilder_Decoupling_And_Remediation_Final_Report.md`

---
**审计人**：Antigravity Agent  
**结论**：HomelandBuilder 插件已完全实现对非官方依赖的接口解耦，所有历史遗留缺陷与潜在联机同步隐患均已彻底修复，自动化测试 100% 全绿，达到工业级生产验收标准。
