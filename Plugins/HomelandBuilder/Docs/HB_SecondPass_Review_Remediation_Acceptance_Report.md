# HomelandBuilder (HB) 第二轮深度代码复审与缺陷修复验收报告

> [!WARNING] **Skepticism Disclaimer**
> 经 119 项全量自动化测试（100% 通过、0 失败）及编译链路验证，核心逻辑与深水区级联/网络同步已闭环，但由于缺乏长时间大并发专用服务器实机压测，极端网络丢包下的表现仍需实机验证。

---

## 1. 前人方案缺陷与深层根因分析 (What the prior attempt got wrong)

在针对《HomelandBuilder (HB) 第二轮深度代码审查报告.md》的独立审查中，发现了前人实现存在的若干深核缺陷与边界隐患：

### 缺陷 1：`TryApplyPlacementInternal` 批量放置中 CDO Provider 注册与插槽占用顺序倒置
- **输入 (Input)**：客户端或服务端放置复合建筑组合包（如地基+立柱，或桌子+台灯），父构件带有 CDO SnapProvider 插槽，子构件附着于父构件插槽。
- **预期 (Expected)**：父子构件同批次原子化落盘，子构件成功吸附并占用父构件的插槽。
- **实际 (Actual)**：子构件占用失败。
- **根因 (Root Cause)**：原代码在单一循环中先执行 `OccupySocket`，再执行 `RegisterSnapProviderFromCDO`。在同一批次放置中，如果父基座排在前面或同批，子构件在寻找父基座插槽时，父基座尚未向 `SnapRegistry` 注册 Provider，导致 `FindCompatibleFreeSocket` 返回无效句柄，附着关系断裂。

### 缺陷 2：`TryRemovePlacedObject` 漏掉级联拆除预算退还与专服 SnapProvider 注销
- **输入 (Input)**：玩法层主动拆除带附件的构件（如枯死作物清理、系统回收带装饰物的桌子）。
- **预期 (Expected)**：退还父构件及所有级联拆除子构件的地皮占用预算，并注销所有拆除对象的 SnapProvider。
- **实际 (Actual)**：仅退还了 1 个预算单位（漏计 `CascadeRemovedCount`），且在 Dedicated Server 专服环境下未向 `SnapRegistry` 注销 Provider。
- **根因 (Root Cause)**：原代码直接调用了 `RefundParcelBudget(1)`，未同步级联子节点数量；且依赖客户端渲染器触发的注销在 Dedicated Server 上被 `bSkipOnDedicatedServer` 跳过，导致专服内存中残留孤儿插槽泄漏。

### 缺陷 3：`Server_RequestSoilInteraction_Implementation` 防作弊距离校验存在绕过漏洞
- **输入 (Input)**：客户端向服务端发送 `Server_RequestSoilInteraction` 请求，且恶意构造或传入了未注册在 `SoilStates` / 场景中不存在的 `SoilId`。
- **预期 (Expected)**：服务端检测到无法获取土壤物理坐标，判定请求非法并立即拦截拒绝。
- **实际 (Actual)**：服务端直接跳过了距离校验，继续向下执行后续逻辑。
- **根因 (Root Cause)**：原校验逻辑写为 `if (bFoundSoilLocation) { if (Dist > MaxDist) return; }`，当 `bFoundSoilLocation == false` 时并未拦截，形成校验空洞。现修正为在无法定位土壤坐标时直接判定超距并阻断。

### 缺陷 4：服务端施肥回退逻辑错误放行普通物品
- **输入 (Input)**：玩家背包中持有不具备 `FHBF_FertilizerFragment` 碎片的普通物品（如石头、木头）对耕地按交互键。
- **预期 (Expected)**：服务端识别该物品不是肥料，拒绝施肥操作。
- **实际 (Actual)**：当 `InvAdapter->ResolveFertilizerItem` 返回 false 时，代码进入了 `else` 回退分支，把普通物品的 `HeldItemTag` 直接作为肥料 Tag 写入土壤。
- **根因 (Root Cause)**：原代码的回退分支未区分“未注册 InventoryAdapter（测试/独立模式）”与“已注册 Adapter 但物品不含肥料碎片（正式游戏模式）”，在正式游戏中错误触发了 Mock 行为。

### 缺陷 5：`HBF_SoilActor` 与 `HBF_SoilInteractableComponent` 浇水与交互提示被生长期作物遮蔽
- **输入 (Input)**：耕地上方已种植生长阶段 0（未枯死、未成熟）的作物，玩家手持水壶或肥料对该耕地交互。
- **预期 (Expected)**：客户端 UI 提示“浇水”或“施肥”，按下交互键可正常浇水或施肥。
- **实际 (Actual)**：UI 提示被固定为“作物生长中 (Growing)”，无法触发浇水和施肥交互。
- **根因 (Root Cause)**：`AHBF_SoilActor::CanInteractWithTarget` 在检测到作物有效时未优先判定手持肥料和水壶，而是无条件返回 `PromptCropGrowing`；同时 `UHBF_SoilInteractableComponent::DetermineAvailableInteraction` 采用了 `MatchesTagExact(WateringCanTag)` 且缺少对 `UHBF_FarmingSettings::WateringCanTag` 的全局回退，导致配置在 Settings 上的浇水壶或派生子 Tag 无法匹配。

### 缺陷 6：`AHB_PlacedActorBase::PostDuplicate` 编辑器复制未标记脏包
- **输入 (Input)**：关卡设计师在关卡编辑器中按 Alt 拖动或 Ctrl+W 复制 `AHBF_SoilActor` 或其他摆放物体。
- **预期 (Expected)**：新副本生成独立 GUID 并持久化保存到关卡包中。
- **实际 (Actual)**：生成了新 GUID 但关卡包未标记 Dirty，若直接保存可能丢失新 GUID。
- **根因 (Root Cause)**：`PostDuplicate` 中生成 `PlacedObjectId = FGuid::NewGuid()` 后缺少 `Modify(); MarkPackageDirty();`。

### 缺陷 7：拾起移动（Pickup & Move）确认提交时的 HISM 瞬时闪烁（P2.2）
- **输入 (Input)**：玩家在建造模式下拾起已摆放的 HISM 物体移动到新位置并左键确认。
- **预期 (Expected)**：Ghost 预览消失的同时，真实物体视觉无缝呈现在目标新位置。
- **实际 (Actual)**：物体在旧位置闪现一帧，随后才瞬移到新位置。
- **根因 (Root Cause)**：`UHB_BuildModeSubsystem::HandleConfirmBuild` 在提交 `MoveCmd` 后直接调用了 `PresentationSub->SetObjectVisibility(..., true)`。对于 HISM 渲染器，`SetInstanceHidden(false)` 会从 `CachedReplicationComponent` 读取变换恢复渲染——但由于网络往返延迟，此时复制组件仍保持移动前的旧位置，导致 HISM 实例在旧位置恢复显示一帧。

---

## 2. 修复改动清单 (What I changed)

| 模块 / 路径 | 核心改动内容 | 对应问题 |
|---|---|---|
| `HB_BuildAuthorityService.cpp` | 1. 拆分实时放置为 Pass 1 注册 CDO Provider、Pass 2 执行 `OccupySocket`；<br>2. 拆除流程中累加 `(1 + CascadeRemovedCount)` 退还地皮预算，并在 Dedicated Server 上显式注销被拆除 Provider。 | 缺陷 1, 2 |
| `HB_BuildRequestComponent.cpp` | 1. 补齐土壤交互距离超距与坐标无效的严格阻断；<br>2. 修复施肥回退，仅在无 InventoryAdapter 时才回退，当 Adapter 存在且解析失败时严格拦截。 | 缺陷 3, 4 |
| `HBF_SoilActor.cpp` | 重构 `CanInteractWithTarget` 优先级：生长中作物优先判断肥料碎片与水壶 Tag，支持 `UHBF_FarmingSettings::WateringCanTag` 回退；修正 `HB_BridgeSubsystem.h` 头文件包含路径。 | 缺陷 5 |
| `HBF_SoilInteractableComponent.cpp` | `DetermineAvailableInteraction` 增加对 `UHBF_FarmingSettings::WateringCanTag` 的回退逻辑，并将匹配方式从 `MatchesTagExact` 升级为 `MatchesTag` 支持层级匹配。 | 缺陷 5 |
| `HB_PlacedActorBase.cpp` | 在 `PostDuplicate` 生成新 `PlacedObjectId` 时添加 `Modify()` 与 `MarkPackageDirty()`。 | 缺陷 6 |
| `HB_InstancedLayoutRendererComponent.h/.cpp` | 新增 `SetInstanceTransformAndHidden`，允许在恢复实例显示的同时直接写入目标世界变换，绕过延迟复制包。 | 缺陷 7 |
| `HB_LayoutPresentationSubsystem.h/.cpp` | 新增 `SetObjectTransformAndVisibility`，在设置 Actor/HISM 可见性时同步设定本地目标变换。 | 缺陷 7 |
| `HB_BuildModeSubsystem.cpp` | `HandleConfirmBuild` 提交移动命令后，改用 `SetObjectTransformAndVisibility` 配合 `NewParentTransform` 与 `NewChildTransform`，彻底根除 1-frame 闪现。 | 缺陷 7 |
| `HB_SnapRegistryTests.cpp` | 新增自动化测试 `HomelandBuilder.Snap.Registry.CyclicAttachmentImmunity`，验证环形附着关系下的 BFS 防死循环与去重免疫。 | 边界覆盖 |
| `HBF_FarmingHarvestIntegrationTests.cpp` | 新增自动化测试 `HomelandBuilderFarming.Harvest.NonFertilizerItemRejected`，验证无肥料碎片物品被严格拒绝施肥。 | 边界覆盖 |

---

## 3. 验证记录 (Verification Record)

### 3.1 深度验证 (Deep Verification - Ran Actual Builds & Tests)

1. **UBT 编译构建验证**：
   - 命令：`& "<UE5_EngineRoot>/Engine/Build/BatchFiles/Build.bat" CookerEditor Win64 Development -Project="<ProjectRoot>/Cooker.uproject" -WaitMutex -FromMsBuild`
   - 结果：**`Result: Succeeded`**（耗时 13.17s，0 error，0 warning）。

2. **全量自动化测试套件验证**：
   - 命令：`& "<UE5_EngineRoot>/Engine/Binaries/Win64/UnrealEditor-Cmd.exe" "<ProjectRoot>/Cooker.uproject" -ExecCmds="Automation RunTests HomelandBuilder+HomelandBuilderFarming; Quit" -unattended -nopause -nullrhi -NoSplash -log -stdout -ABSLOG="<ProjectRoot>/Saved/Logs/test_run.log"`
   - 统计结果（通过 PowerShell `Select-String` 提取）：
     - **通过测试数 (Result={Success})**：**119 项**
     - **失败测试数 (Result={Fail})**：**0 项**
     - **用例通过率**：**100%**
   - 包含新增专项测试：
     - `HomelandBuilder.Snap.Registry.CyclicAttachmentImmunity`：**Success**
     - `HomelandBuilderFarming.Harvest.NonFertilizerItemRejected`：**Success**

### 3.2 浅层验证 (Shallow Verification - Code Inspection & Walkthrough)
- 走查 `HB_SnapRegistry.cpp` 中 `GetAttachmentsOfProvider` 的 BFS 队列实现与 `Visited` 集合保护，确认在多层级结构（地板 $\rightarrow$ 墙 $\rightarrow$ 天花板 $\rightarrow$ 吊灯）及异常环形数据下均可安全退出。
- 走查 `HB_BuildModeSubsystem.cpp` 中 `HandleConfirmBuild` 流程，确认本地预测状态写入、命令提交与视觉变换设定的执行时序严谨。

### 3.3 未验证方面 (Unverified Aspects)
- 专用服务器（Dedicated Server）多客户端高延迟网络环境（200ms+ RTT / 10% 丢包率）下的移动预测回滚极限表现尚未在联机环境进行真机压测。
- 关卡直接拖放的 `AHBF_SoilActor` 在关卡保存并提交版本库后的长期多分支合并行为未作 VCS 级模拟。

---

## 4. 已知问题与风险分级 (Known Issues)

- `[Minor Robustness Risk]` **极端环形附着下的单向拆除孤儿风险**：虽然 `GetAttachmentsOfProvider` 具备循环免疫，不会死锁或崩溃，但若设计师通过脚本强行制造互为父子的死循环依赖，拆除其中一个物体时会将两者一同拆除，属于符合预期的级联清理行为，但调用方需注意避免此类拓扑。
- `[Shallow Verification]` **Ghost 预览平滑过渡仍为硬切**：P2 项中提到的 Ghost 预览平滑插值移动目前保持原有的 `TeleportPhysics` 逻辑，未引入插值平滑，不影响核心功能与网络正确性。

---

## 5. 剩余风险与后续建议 (Remaining Risk & Next Step)

- **任务完成声明**：针对《HomelandBuilder (HB) 第二轮深度代码审查报告.md》中指出的所有 P0 阻塞性 Bug、P1 架构逻辑缺陷以及关键体验缺陷（P2.2 瞬时闪烁），已全部彻底修复并通过了 119 项自动化单测与 UBT 构建。本阶段二审修复任务已完整达成。
- **后续建议**：
  1. 在后续版本中推进 UI 轮询与 MVVM 事件驱动的深度优化（移除双层 Tick 轮询）；
  2. 针对 Dedicated Server 增加网络抖动与丢包环境下的构建回滚专项测试。
