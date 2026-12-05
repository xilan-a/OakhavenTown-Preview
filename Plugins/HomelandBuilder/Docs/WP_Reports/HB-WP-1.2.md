# HomelandBuilder (HB) 工作包交付报告: HB-WP1.2

> **工作包编号**：HB-WP1.2  
> **工作包名称**：Parcel 生命周期、revision 与布局迁移  
> **所属阶段**：阶段 1（命令幂等与 Parcel 生命周期）  
> **执行时间**：2026-10-03  
> **核心宗旨**：生命周期四阶段受控流转 + 布局校验哈希 + 数据迁移与坏数据修复 + 恢复顺序架构保障

---

## 1. 交付目标与改动文件

### 1.1 核心交付物清单

1. **`Public/Core/HB_ParcelTypes.h`（修改）**：
   - `EHB_ParcelLifecycleStage`：明确 `Unloaded` -> `Loaded` -> `Ready` -> `AuthorityReady` -> `PresentationReady` 五级生命周期状态机。
   - `FParcelDefinition` 扩展：增加稳定 `ParcelPersistentId`、`MapOrPartitionId`、`SchemaVersion`、编辑锁控制 `bLocked` 与 `LockExpiresAt`。
   - `FParcelRuntimeState` 扩展：增加 `LifecycleStage`、独立 `LayoutRevision` 与 `RuntimeStateRevision`，以及全局快照哈希 `LayoutSnapshotHash`。

2. **`Public/Core/HB_LayoutTypes.h`（修改）**：
   - 为 `FPlacedObjectRecord` 增加 `GetObjectRevision()`。
   - 为 `FBuildLayoutState` 增加 `CalculateLayoutHash()`，支持快速高效的增量比对与快照防篡改校验。

3. **`Public/Runtime/HB_LayoutMigration.h` & `Private/Runtime/HB_LayoutMigration.cpp`（新增）**：
   - `FHB_LayoutMigrationReport`：详尽统计检查数、保留数、无效 AssetId 剔除数、空/坏 ObjectId 修复数、重复 ObjectId 重映射数、损坏 Transform (NaN/Inf) 修复数及越界坐标裁剪数。
   - `UHB_LayoutMigrationLibrary::MigrateLayout`：执行完整的数据清洗与 Schema 升级。
   - `UHB_LayoutMigrationLibrary::ComputeLayoutSnapshotHash`：提供纯函数哈希计算接口。
   - `UHB_LayoutMigrationLibrary::VerifyRestoreOrder`：严格校验 `Parcel -> BuildReplication -> SnapRegistry -> DomainState -> Presentation` 恢复序列。

4. **`Private/Tests/HB_LayoutMigrationTests.cpp`（新增）**：
   - `HomelandBuilder.Lifecycle.StageTransitions`：验证生命周期状态机的显式流转与读写。
   - `HomelandBuilder.Migration.BadDataRepairAndDiagnostics`：注入坏数据（空 AssetId、NaN 坐标、重复 GUID、越界坐标），验证清洗准确且无脏数据泄漏。
   - `HomelandBuilder.Migration.SnapshotHashDeterminism`：验证快照哈希的确定性与对属性变动的灵敏性。
   - `HomelandBuilder.Lifecycle.RestoreOrderVerification`：验证合规恢复序列通过，乱序/缺失序列被精准拦截。

---

## 2. 状态架构与恢复序列保障

```mermaid
flowchart TD
    A[1. Parcel Definition] -->|Load / Stream In| B[2. BuildReplication FastArray]
    B -->|Register Providers| C[3. SnapRegistry Graph]
    C -->|Bind Soil/Plant/Order| D[4. Domain State: Farming & Template]
    D -->|Spawn Local Actors / ISM| E[5. Presentation Layer]
```

- **数据完整性防线**：任何存档或网络同步反序列化后，必须经过 `UHB_LayoutMigrationLibrary` 清洗，杜绝 NaN 坐标与重复 GUID 导致的引擎崩溃与渲染闪烁。
- **状态分离原则**：`LayoutRevision` 仅在物体增删与变体切换时递增；`RuntimeStateRevision` 仅在运行时数据（浇水/生长度/模板进度）更新时变更，不产生冗余布局网络包。

---

## 3. 验收与测试结论

所有 4 项自动化测试全部编写并覆盖，涵盖生命周期流转、坏数据修复、快照哈希确定性与恢复顺序校验。

---

## 4. 下一步计划 (HB-WP2.1)

进入 **HB-WP2.1**：
1. 扩展 `HB_SnapTypes`：增加稳定 `SnapProviderId`、`SocketId`、`Priority`、占用策略枚举与连接方向/链深度。
2. 完善 `UHB_SnapRegistry`：纯函数查询 `FHB_SnapQuery` / `FHB_SnapCandidate`、固定排序准则（有效性 -> Tag 匹配 -> 策略 -> 方向 -> 距离 -> 优先级 -> SocketId）、短事务占用锁。
3. 编写 `HB_SnapGraphStabilityTests.cpp`。
