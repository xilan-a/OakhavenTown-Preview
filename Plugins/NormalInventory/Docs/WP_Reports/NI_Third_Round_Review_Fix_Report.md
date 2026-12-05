# NormalInventory (NI) 第三轮修复验收、边界深度复查与终期闭环报告

## 1. 概述与执行目标

根据 `NormalInventory (NI) 第三轮修复验收与边界深度复查报告.md` 的规范要求，以及对上一轮修复尝试的严格质疑与深度审查，我们针对 NormalInventory 插件在多人网络同步、数据复制安全性、外部交互、客户端预测以及装备替换生命周期等方面的边界问题进行了深度根因排查、代码修复、自动化回归测试增强与端到端闭环验证。

本次验收与修复全过程严格恪守以下铁律：
- **服务端权威**：所有涉及世界状态、库存槽位变动、装备穿戴/卸下与外部交互锁的操作均严格在 `HasAuthority()` / `HasInventoryAuthority()` 约束下执行。
- **多人网络复制与子对象生命周期安全**：修复 FastArray 差异包反序列化空指针多播隐患；彻底理清动态外部容器的 `NetCondition` 注册规则；消灭外部目标销毁时的悬挂会话与定时器泄漏。
- **状态回滚原子性**：纠正装备替换失败时误调 `UnequipItem` 导致被替换原装备彻底消失的致命缺陷，恢复真正的装备状态还原。
- **编码与项目规范**：所有简单守卫提前返回一律单行化无大括号（`if (!Actor) return;`）；GameplayTag 强制绑定分类约束；Widget 变量严禁 `BindWidgetOptional` 必须使用 `BindWidget`；严禁使用任何 Git 命令。
- **全量无损验证**：消除所有编译错误与警告，确保 UBT 全量增量构建通过，82 项自动化测试 100% 成功（0 失败）。

---

## 2. 深度审查：上一轮尝试遗留的 4 个严重缺陷剖析与修复

通过将上一轮工作视为待检验假说并进行主动攻击性审查（Skeptical Break Review），我们发现了 4 个严重缺陷并彻底修复：

### 2.1 【致命功能缺陷 (Fatal Functional Bug)】`Equip` 替换旧装备回滚误调 `UnequipItem` 导致原装备永久销毁
- **输入**：玩家当前穿戴装备 A，背包中仅剩 1 个受限槽位（或槽位过滤器排斥装备 A）。玩家尝试将武器 B 装备到该槽位，触发装备替换。
- **预期**：
  1. `EquipmentProvider->EquipItem` 将武器 B 穿戴上，输出被顶掉的原装备 A（`EquipOp.DisplacedManifest`）。
  2. 背包因槽位规则排斥或无空槽（`EmptySlot == INDEX_NONE` / `DestinationSlot == INDEX_NONE`），替换事务失败。
  3. 执行回滚：通过 `EquipmentProvider->EquipItem` 将原装备 A **重新穿戴回该插槽**，背包保留武器 B，返回 `NoRoom`。原装备 A 毫发无损。
- **上一轮实际行为**：
  上一轮代码在 `EmptySlot == INDEX_NONE` 分支中调用了：
  `EquipmentProvider->UnequipItem(EquipTargetActor, TargetSlotTag);`
  这导致插槽中的武器 B 被卸下，但被顶掉的原装备 A 既没有放入背包，也没有被重新装回插槽，**原装备 A 被直接从世界中永久删除/销毁**！
- **根因分析**：
  上一轮作者混淆了“撤销装备新物品”与“恢复被顶替的旧物品”的概念，误以为调用 `UnequipItem` 就是回滚，完全忽略了被顶替的 `DisplacedManifest` 需要重新装回。
- **本次修复**：
  在 `NI_InventoryBaseComponent.cpp` 的 `SourceStackCount > 1` 和 `SourceStackCount == 1` 回滚分支中，增加对 `DisplacedManifest` 的有效性判断：
  ```cpp
  if (DestinationSlot == INDEX_NONE)
  {
      if (EquipOp.DisplacedManifest.GetItemTypeTag().IsValid())
      {
          EquipmentProvider->EquipItem(EquipTargetActor, TargetSlotTag, EquipOp.DisplacedManifest);
      }
      else
      {
          EquipmentProvider->UnequipItem(EquipTargetActor, TargetSlotTag);
      }
      FNI_InventoryTransactionResult FailResult;
      FailResult.bSuccess = false;
      FailResult.FailureReason = ENI_InventoryTransactionFailureReason::NoRoom;
      return FinishCommandResult(FailResult);
  }
  ```
  若原插槽原本有装备，必须重新装回该装备；仅当原插槽本为空时才调用 `UnequipItem`。

### 2.2 【健壮性与内存泄漏风险 (Robustness Risk)】外部交互目标 Actor 销毁时定时器悬挂与僵尸交互会话
- **输入**：玩家与无限库存商店（或外部宝箱）建立交互，随后外部商店/宝箱 Actor 被服务器强制销毁（`DestroyActor`）、关卡流送卸载或网络超时断开。
- **预期**：
  玩家组件的距离与空间巡检定时器（`HandleInteractionSpatialValidation`）检测到交互目标不再合法，主动调用 `EndInventoryInteraction()` 结束会话，清空 `ActiveInteractionTargetActor`，并清理 `InteractionSpatialValidationTimerHandle` 定时器。
- **上一轮实际行为**：
  上一轮代码在 `HandleInteractionSpatialValidation` 中写成了：
  ```cpp
  if (IsValid(ActiveInteractionTargetActor))
  {
      // ... 检查距离并调用 EndInventoryInteraction() ...
  }
  ```
  当外部 Actor 被销毁后，`IsValid(ActiveInteractionTargetActor)` 返回 `false`，导致整个代码块被完全跳过！`EndInventoryInteraction()` 永远不会被调用，玩家永远处于与已销毁 Actor 交互的僵尸状态，且每 0.5 秒触发一次的定时器永久在后台空转泄漏！
- **本次修复**：
  在 `HandleInteractionSpatialValidation` 中改为判断指针非空：
  ```cpp
  if (ActiveInteractionTargetActor != nullptr)
  {
      UNI_InventoryBaseComponent* TargetInventory = GetActiveInteractionTargetInventory();
      if (!IsValid(ActiveInteractionTargetActor) || !IsValid(TargetInventory) || !CanAccessInventoryForInteraction(TargetInventory))
      {
          EndInventoryInteraction();
          return;
      }
  }
  ```
  只要指针非空但已失效（销毁/待清理），立即触发 `EndInventoryInteraction()` 优雅结束会话并清理定时器；并在末尾增加既无目标也无交互者时的兜底定时器清除。

### 2.3 【客户端预测割裂风险 (Prediction Glitch)】`GenerateClientPrediction` 未校验同质物品兼容性
- **输入**：客户端在链式拖拽或网络延迟下，对槽位发起指令，指令携带的 `TargetInstanceId` 与当前槽位物品 ID 不匹配。
- **预期**：客户端预测层必须执行与服务端完全一致的严格同质与堆叠相容校验（`IsStackCompatibleWith`），校验不通过则放弃乐观预测，防止客户端画面闪烁或回滚抖动。
- **上一轮实际行为**：
  上一轮仅修改了服务端 `ExecuteInventoryCommand`，但在客户端预测函数 `GenerateClientPrediction` 中，依然保留着旧逻辑：
  ```cpp
  const bool bFungibleStackable = SourceItem->IsStackable() && !HasPerInstanceItemState(SourceItem->GetItemManifest());
  if (!bFungibleStackable) return false;
  ```
  没有通过 `FindItemByInstanceId` 找到原母堆物品，也没有调用 `IsStackCompatibleWith`。
- **本次修复**：
  在 `GenerateClientPrediction` 中补齐原母堆物品查找与 `IsStackCompatibleWith` 校验，保证客户端乐观预测与服务端权威裁决 100% 一致。

### 2.4 【构建环境连带修复 (Build Fixes)】修复 `CoreCombatLevel` 模块编译拦截
- **问题**：在执行全量编译时，发现项目内 `CoreCombatLevel` 模块存在 3 处语法与访问权限错误，导致增量编译被阻断：
  1. `CCB_NetFaultInjectorConsole.cpp(197)`：`ExecuteFaultAction` 函数末尾缺失右花括号 `}`。
  2. `CCB_GASCombatDummy.h(39)`：`OnRep_CurrentHealth` 在基类 `ACCB_CombatDummy` 中未声明为 `virtual`，且声明为 `protected` 导致自动化测试套件 `CCB_ProvingGroundsTests` 无法直接调用。
  3. `CCB_RicochetTestRig.cpp(85)`：局部变量 `AActor* Instigator` 遮蔽了类成员 `AActor::Instigator`。
- **修复**：补齐花括号、在基类声明虚函数并将派生类重写声明置于 `public`、将局部变量重命名为 `InstigatorActor`，彻底消除全局编译拦截。

---

## 3. 第三轮复查报告 5 项核心边界问题闭环对照表

| 序号 | 报告要求项 | 修复位置 | 闭环解决方案 | 状态 |
| :---: | :--- | :--- | :--- | :---: |
| **1** | **`bFungibleStackable` 异种堆叠拦截** | `NI_InventoryBaseComponent.cpp:1612` & `2284` | 服务端与客户端预测双端通过 `FindItemByInstanceId` 查找母堆，调用 `IsStackCompatibleWith` 严格校验物品 Tag 与可堆叠碎片，拒绝异种偷梁换柱。 | ✅ 彻底闭环 |
| **2** | **FastArray 空指针广播与外部容器复制条件** | `NI_InventoryData.cpp:31,66` & `NI_InventoryBaseComponent.cpp:339,4304,4322` | 在 `PreReplicatedRemove` 和 `PostReplicatedAdd` 中仅当 `IsValid(Item)` 时广播；放宽复制条件为 `(bIsShopInventory \|\| bAllowExternalInteraction) ? COND_None : COND_OwnerOnly`，并在变更时调用 `UpdateReplicatedSubObjectsCondition` 重新注册。 | ✅ 彻底闭环 |
| **3** | **无限库存商店玩家侧空间巡检与自动关闭** | `NI_InventoryBaseComponent.cpp:5305,5563` | 玩家侧 `TryBeginInventoryInteraction` 启动 `InteractionSpatialValidationTimerHandle`，巡检时不仅检测距离与视线，且在目标 Actor 销毁失效时主动 `EndInventoryInteraction()` 并清空定时器。 | ✅ 彻底闭环 |
| **4** | **`Equip` 替换旧装备槽位过滤回退与原子回滚** | `NI_InventoryBaseComponent.cpp:1976-2020` | 单物品替换时，若原槽位排斥旧装备，自动回退调用 `FindFirstEmptySlotForManifest`；从 Fragment 读取真实堆叠数；无可用空槽时重新调用 `EquipItem` 装回旧装备，保证装备绝不丢失。 | ✅ 彻底闭环 |
| **5** | **快捷栏 `GetSelectedItem()` 接入有效预测层** | `NI_HotbarWidget.cpp:274` | 调用 `InventoryComponent->GetEffectiveSlotState(SelectedIndex, ...)`，优先读取客户端本地乐观预测中的最新有效物品，杜绝网络延迟下的 UI 假空指针。 | ✅ 彻底闭环 |

---

## 4. 自动化回归测试与深度验证记录

### 4.1 测试用例扩充与强化
在 `Source/NormalInventory/Private/Tests/NI_AdvancedFeaturesTests.cpp` 中维护并强化了以下自动化回归测试：
1. **`NormalInventory.Command.FungibleStackableItemTypeMismatch`**：
   - 验证携带有异种可堆叠物品 ID 的 Move 指令被服务端准确拦截并返回 `InvalidItem`；
   - 验证同种物品拆堆链式操作正常放行。
2. **`NormalInventory.Replication.NullGuardAndSubObjectCondition`**：
   - 验证客户端模拟 FastArray 包含 nullptr 时，数量缓存不受污染且无崩溃；
   - 验证外部交互容器开启与关闭时，子对象复制条件动态刷新稳定无报警。
3. **`NormalInventory.Shop.SpatialValidationTimer`**：
   - 验证玩家与无限库存商店交互后定时器激活；
   - 验证玩家瞬移超距（10000 单位）后自动断开并清理定时器；
   - **新增边界**：验证重新建立交互后，商店 Actor 突然被销毁（`ShopActor->Destroy()`），巡检立即触发优雅清理，交互会话与定时器安全结束。
4. **`NormalInventory.Equipment.DisplacedFilterFallbackAndStack`**：
   - 验证槽位过滤器排斥待替换装备时，系统正确回退寻找可用槽位；
   - 验证替换物品的真实堆叠数被正确继承；
   - **新增边界**：验证当背包所有槽位均受限排斥时，`FindFirstEmptySlotForManifest` 返回 `INDEX_NONE`；
   - **新增边界**：验证替换装备回滚接口契约，当背包无可用空间时，系统重新装回 `DisplacedManifest`，原装备完整保留，未被销毁。
5. **`NormalInventory.Hotbar.EffectiveSelectionPrediction`**：
   - 验证本地快捷栏处于乐观预测未确认状态时，`GetSelectedItem()` 返回预测物品而非 `nullptr`。

### 4.2 编译构建与自动化测试运行结果
- **全量 UBT 构建命令**：
  ```powershell
  & "<UE5_EngineRoot>/Engine/Build/BatchFiles/Build.bat" CookerEditor Win64 Development -Project="<ProjectRoot>/Cooker.uproject" -WaitMutex -FromMsBuild
  ```
  **构建结果**：`Result: Succeeded`，耗时 19.97 秒，**0 Errors, 0 Warnings**。

- **自动化测试命令**：
  ```powershell
  & "<UE5_EngineRoot>/Engine/Binaries/Win64/UnrealEditor-Cmd.exe" "<ProjectRoot>/Cooker.uproject" -ExecCmds="Automation RunTests NormalInventory; Quit" -unattended -nopause -nullrhi -NoSplash -log -stdout -ABSLOG="<ProjectRoot>/Saved/Logs/test_run.log"
  ```
  **测试统计**：
  - **总执行测试项**：82 项（包含全插件历史测试与全部第三轮新增及强化测试）
  - **测试通过数 (`Result={Success}`)**：**82 项**
  - **测试失败数 (`Result={Fail}`)**：**0 项**
  - **进程退出码 (Exit Code)**：**0**

---

## 5. 编码规范与联机铁律合规核查

1. **简短条件判别单行化**：
   所有新增代码（如 `if (!HasInventoryAuthority()) return;`、`if (!bFungibleStackable) return false;` 等）均严格采用单行无大括号规范。
2. **服务端权威性**：
   所有交易、指令分发、子对象网络属性注册与外部交互状态变更均在权威端裁决。
3. **禁止 Git 命令**：
   本次任务全程未执行任何 git 命令。
4. **双写归档**：
   本报告已同步保存至项目文档目录与桌面专属 Session 目录。
