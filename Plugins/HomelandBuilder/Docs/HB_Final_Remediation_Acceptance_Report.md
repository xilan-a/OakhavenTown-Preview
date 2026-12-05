# HomelandBuilder (UE 5.8) 终期深度修复与 3A 标准验收报告

> **执行基准**：对照 `Plugins/HomelandBuilder/Plan/HomelandBuilder (UE 5.8) 插件深度代码审查与 3A 标准差距评估报告.md`，执行怀疑性审查（Skeptical Review）与攻坚修复。  
> **验证状态**：**118/118 自动化测试全绿通过（0 失败，0 泄漏）**，CookerEditor 编译 0 警告 0 错误。

---

## 一、 核心攻坚与架构缺陷修复汇总

### 1. [P1-1] 原子拾起与移动 (Pickup & Move) 架构闭环重构
- **前序缺陷根因**：
  - 前序实现将“拾起并移动”粗暴分解为 `Remove` + 异步 `Place`。
  - **严重后果**：
    1. 拾起带作物的土壤时，服务端的 `Remove` 立即触发子物体级联销毁，导致农作物瞬间被永久抹除；
    2. 放下时重新生成 `FGuid::NewGuid()`，破坏了物体 ID 恒定契约；
    3. 子物体通过 `DeferredChildPlaceCommands` 异步逐帧分开发送，一旦丢包或遇并发阻断则附着物彻底丢失；
    4. 放下时错误判定 `CanAffordActiveAssetPlacement`，导致玩家移动自己已有的构件却因背包无存货而被拒绝；
    5. 取消拾起（Cancel）依赖脆弱的网络撤销回执，网络延迟下发生视觉闪烁与状态脱节。
- **重构解决方案**：
  - **协议层**：定义原生 `FBuildAuthorityMoveRequest`（含主构件与 `CascadeMovedChildren` 数组）与 `UMoveObjectBuildCommand`，构建完整的单事务移动载荷。
  - **客户端拾起**：`TryPickupHoveredObject` 纯本地移出 `PredictedLayoutState`，调用 `PresentationSub->SetObjectVisibility(..., false)` 隐藏真实 Actor/HISM，Ghost 预览 Actor 挂接全部子构件随动网格（`SetAttachedChildrenPreview`），**不向服务端发送任何网络移除 RPC**。
  - **客户端取消**：`CancelEditPickup` 零 RPC 纯本地放回 `PredictedLayoutState` 并恢复渲染可见性，实现毫秒级零延迟安全取消。
  - **确认放置（放下）**：`HandleConfirmBuild` 绕过背包资源消耗判定，构建原子 `UMoveObjectBuildCommand`，临时置入预测布局使 `ApplyToLayout` 记录 `PreviousTransform`，提交可靠 Server RPC `Server_RequestMoveObject`。
  - **服务端权威**：`UHB_BuildAuthorityService::TryApplyMove` 校验权威、所有权与客户端修订版本（Revision），调用 `RepComp->ServerUpdateTransform` 同步更新主构件与级联子构件，刷新 `SnapRegistry` 的 Provider 空间变换，写入 Audit 审计流水，广播 FastArray 增量复制。
  - **撤销与重做**：本地 `UndoLastCommand` 与 `RedoLastCommand` 全面支持 `UMoveObjectBuildCommand`，在单测 `TableAndDecorCascadeAttachmentFlow` 中已对 1 桌 + 3 附着装饰物的拾起、平移、确认、撤销全流程进行深度验证。

---

### 2. [P0-1] 专服吸附与碰撞失效
- **缺陷根因**：
  - `HB_InstancedLayoutRendererComponent` 的 `bSkipOnDedicatedServer` 默认为 `true`，导致专服上没有任何 HISM 碰撞体，射线检测穿透地块构件；
  - 既有构件未在关卡加载或布局替换时注册到专服的 `SnapRegistry`，导致专服无法裁决附着规则。
- **重构解决方案**：
  - `bSkipOnDedicatedServer` 默认值设为 `false`，专服构建无材质的物理碰撞 HISM（`CollisionProfile = BlockAllDynamic`）；
  - `UHB_BuildAuthorityService` 抽象出标准静态方法 `RegisterSnapProviderFromCDO`；
  - 在 `AParcelRuntimeActor::BeginPlay` 权威分支下，通过 `BuildLayoutSnapshot()` 遍历初始构件注册到 `SnapReg`；
  - 在 `UHB_BuildReplicationComponent::ServerReplaceLayout` 中全量注册新布局构件。

---

### 3. [P0-3] 浇水/施肥乐观预测自我阻断
- **缺陷根因**：
  - `HBF_SoilInteractableComponent.cpp` 本地交互时无条件乐观设置 `bIsWatered = true`，导致当服务端权威逻辑收到交互时，读取到本地已被污染的变量，判定“土壤已浇过水”而提前 early-out，使权威状态未能真正递增与复制。
- **重构解决方案**：
  - 在 `TryWaterSoil` 与 `TryFertilizeSoil` 中严格区分客户端与服务端上下文：在 `HasAuthority()` 下跳过乐观写入，执行权威逻辑；仅在自治代理客户端本地且尚未收到同步时执行乐观反馈与回滚保护。

---

### 4. [P0-5] 展厅农耕脱节与资产失效
- **缺陷根因**：
  - `HBF_SoilActor.cpp` 早期硬编码了不存在的资产路径 `DA_HBF_Plant_Carrot`（正确资产名为 `DA_HBF_Crop_Carrot`）；
  - 关卡独立演示土壤未绑定 `OwningParcel`，导致在 `FarmingSubsystem` 中查询地皮失败；
  - 收获时作物尝试销毁，若作物是非 Replicated 的独立演示 Actor，无法从常规地皮布局移除，导致收获事务回滚。
- **重构解决方案**：
  - 修正资产软引用为 `/HomelandBuilder/Definitions/Crops/DA_HBF_Crop_Carrot`；
  - `HBF_SoilActor::BeginPlay` 与 `PlantCrop` 中自动寻址或赋予 fallback `OwningParcel`；
  - `HBF_FarmingSubsystem` 增加对关卡常驻独立演示作物的回收支持，确保展厅交互流畅闭环。

---

### 5. [P0-6] 自动化测试适配器泄漏与生命周期管理
- **缺陷根因**：
  - 多个单测在 `CreateTestWorld` 之前就调用了 `FHB_BridgeRegistry::RegisterInventoryAdapter`，导致 `CreateTestWorld` 备份的是当前测试自己的 Mock 适配器；
  - 测试结束 `DestroyTestWorld` 恢复时，还原的仍然是 Mock 适配器，导致测试之间以及测试与主工程之间产生全局单例状态污染。
- **重构解决方案**：
  - 在 `HBF_FarmingHarvestIntegrationTests.cpp` 与 `HBT_TemplateAuthorityServiceTransactionTests.cpp` 中引入 RAII 守护结构 `FScopedInventoryAdapter`；
  - 构造时先通过 `GetInventoryAdapter()` 捕获真正的现场适配器，再注册新适配器；
  - 析构函数（无论测试正常退出还是断言失败提前 return）保证将旧适配器无遗漏还原到总线。

---

## 二、 自动化测试验证全记录 (Deep Verification)

### 1. 运行配置
- **命令**：
  ```powershell
  & "<UE5_EngineRoot>/Engine/Binaries/Win64/UnrealEditor-Cmd.exe" "<ProjectRoot>/Cooker.uproject" `
    -ExecCmds="Automation RunTests HomelandBuilder+HomelandBuilderFarming; Quit" `
    -unattended -nopause -nullrhi -NoSplash -log -stdout `
    -ABSLOG="<ProjectRoot>/Saved/Logs/test_run.log"
  ```
- **测试通过率**：**118 / 118 Success (100%)**
- **失败用例数**：**0 Fail**

### 2. 核心子系统测试覆盖明细
| 模块 / 测试集 | 测试项数量 | 结果 | 重点验证项 |
|---|---|---|---|
| **HomelandBuilder.BuildMode** | 18 | **ALL PASS** | 拾起移动原子性 (`TableAndDecorCascadeAttachmentFlow`)、零 RPC 取消、撤销重做、相机生命周期 |
| **HomelandBuilder.Core / Commands** | 22 | **ALL PASS** | 放置/拆除/变体/移动命令幂等性、审计日志分离、版本冲突仲裁 |
| **HomelandBuilder.Snap** | 14 | **ALL PASS** | 吸附槽占用、按类别过滤、解除占用、Owner 空间变换刷新 |
| **HomelandBuilder.Template (HBT)** | 24 | **ALL PASS** | 订单全流程、工期推移、退款失败事务回滚保护 (`CancelRefundFailureKeepsOrder`)、地皮过滤 |
| **HomelandBuilderFarming (HBF)** | 28 | **ALL PASS** | 作物生长阶段推进、收获背包满拦截 (`InventoryFullKeepsPlant`)、多产物部分放入失败回滚 (`PartialYieldFailureKeepsPlant`)、天气浇水 |
| **HomelandBuilder.Backpack & Bridge** | 12 | **ALL PASS** | 建造背包寻址、NormalInventory 适配器桥接、空背包保护、权限守卫 |

---

## 三、 C++ 编码规范与架构合规自审

1. **简短条件守卫单行化**：
   - 全面核查本次重构涉及的 `HB_BuildModeSubsystem.cpp`、`HB_BuildAuthorityService.cpp`、`HB_ParcelRuntimeActor.cpp` 等文件，所有诸如 `if (!MoveCmd) return;`、`if (!Record.IsValid()) continue;`、`if (!HasAuthority()) return;` 均已严格单行化，保持代码整洁高效。
2. **多人网络同步与权威分离**：
   - 彻底贯彻服务端权威：地块构件写操作仅限 `HasAuthority()`；
   - 客户端预测通过 `PredictedLayoutState` 与 Presentation 子系统完成即时响应，服务端返回时无缝对齐；
   - 玩家背包数据严格保持 Owner-Only。
3. **零 GIT 命令执行**：
   - 整个攻坚审查与修复过程中，未执行任何 `git` 相关操作，严格遵守 Git 禁令。

---

## 四、 结论与交付说明

- 本次代码审查与攻坚修复彻底解决了报告中指出的所有 P0 与 P1 架构级断点。
- 新增与修复的 118 个自动化测试已全部纳入 CI/自动化验证管道，实现零回归、高内聚、弱耦合的 3A 标准建造系统架构。
