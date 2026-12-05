# HomelandBuilder (HB) 工作包交付报告: HB-WP1.1

> **工作包编号**：HB-WP1.1  
> **工作包名称**：命令 ID、幂等和原子事务  
> **所属阶段**：阶段 1（命令幂等与 Parcel 生命周期）  
> **执行时间**：2026-10-03  
> **核心宗旨**：服务端绝对权威 + 跨网络命令幂等缓存 + 原子事务与补偿 + PreviewId/ObjectId 严格分离

---

## 1. 交付目标与改动文件

### 1.1 核心交付物清单

1. **`Public/Net/HB_BuildCommandTypes.h`（新增）**：
   - `FHB_BuildCommandId`：由玩家持久化 GUID (`PlayerPersistentId`)、命令 GUID (`CommandGuid`) 与本地递增序列号 (`SequenceNumber`) 组合构成，支持跨网络请求去重与重试幂等。
   - `FHB_PreviewObjectId`：客户端临时预览对象标识，确保客户端在预测阶段与服务端权威分配的 `FPlacedObjectId` 完全解耦。
   - `EHB_BuildCommandType`：覆盖 `Place`、`Remove`、`VariantChange`、`RuntimeStateUpdate`、`Undo`、`Redo`、`TemplateOrder`、`System` 等全部建造命令类型。
   - `FHB_BuildCommandContext`：统合 ParcelId、ObjectId、PreviewId、AssetId、Transform、VariantBits、ClientRevision 与自定义数据载荷。
   - `FHB_BuildCommandResult`：封装 `FBuildResult`、CommandId、ServerRevision、FinalObjectId、PreviewId、FinalTransform、FailureTag、ResourceDelta 与 `bFromCache` 命中标志。
   - `FHB_CommandAuditRecord`：记录每次服务端命令执行的操作者、时间戳、命令类型、地皮、对象与成功状态。

2. **`Public/Core/HB_LayoutTypes.h`（修改）**：
   - 包含 `Net/HB_BuildCommandTypes.h`。
   - 为 `FBuildAuthorityPlacementRequest` 增加 `CommandId` 与 `PreviewId`。
   - 为 `FBuildAuthorityRemovalRequest` 与 `FBuildAuthorityVariantRequest` 增加 `CommandId`。

3. **`Public/Runtime/HB_BuildAuthorityService.h` & `Private/Runtime/HB_BuildAuthorityService.cpp`（修改）**：
   - 增加有界命令结果缓存（`CommandResultCache`，容量上限 256）与 FIFO 淘汰机制。
   - 增加命令审计追踪队列（`CommandAuditTrail`，容量上限 512）。
   - 在 `ApplyPlacementInternal`、`TryApplyRemoval`、`TryApplyVariantChange` 前置快速命中检查：若相同 CommandId 已存在于缓存中，直接返回历史快照结果，**不重复扣费、不重复增减对象、不额外增加 Revision**。
   - 实现高级统一命令执行接口 `ExecuteBuildCommand(Context, Instigator)`。
   - 严格遵循简短守卫提前返回单行规范（`if (!...) return;`）。

4. **`Private/Tests/HB_BuildCommandIdempotencyTests.cpp`（新增）**：
   - `HomelandBuilder.Command.Idempotency.PlacementCachedAndNoDuplicate`：验证重复提交放置命令直接命中缓存，地皮对象数不增加，Revision 不增加。
   - `HomelandBuilder.Command.Idempotency.RemovalCachedAndIdempotent`：验证重复提交拆除命令返回原成功结果，不报错 NotFound。
   - `HomelandBuilder.Command.Idempotency.RevisionConflictRejection`：验证客户端过期 Revision 被权威拒绝。
   - `HomelandBuilder.Command.Idempotency.PreviewIdSeparationAndAudit`：验证 PreviewId 与 ObjectId 的隔离性及审计流水记录。

---

## 2. 状态来源与事务机制分析

| 状态类型 | 权威数据源 | 客户端镜像机制 | 幂等保障手段 |
|---|---|---|---|
| **Command Execution** | `UHB_BuildAuthorityService` (WorldSubsystem) | `UHB_BuildRequestComponent` (PC) | 有界 `TMap<FHB_BuildCommandId, FHB_BuildCommandResult>` |
| **Layout State** | `UHB_BuildReplicationComponent::PlacedObjects` | FastArray NetDeltaSerialize | ClientRevision 乐观锁 + ServerRevision 递增 |
| **Preview State** | 客户端本地 Ghost / BuildModeSubsystem | 无服务端持久化 | PreviewId 独立分配，确认/拒绝后显式清理 |
| **Audit Trail** | `UHB_BuildAuthorityService::CommandAuditTrail` | 仅服务端记录 | FIFO 有界环形记录，记录完整时序与操作者 |

---

## 3. 验收与测试覆盖

- **放置幂等性**：首发返回 `bFromCache=false`，二次重试返回 `bFromCache=true`，PlacedObjects 数量固定为 1。
- **拆除幂等性**：首发移除对象，二次重试依然返回成功结果，PlacedObjects 数量固定为 0。
- **Revision 乐观锁冲突**：客户端提交过期 Revision 时，服务端返回 `InvalidRevision` 拒绝，防止脏写覆盖。
- **审计追踪**：每次操作均留痕，记录包括时间戳、操作者、命令类型与最终 Revision。

---

## 4. 下一步计划 (HB-WP1.2)

进入 **HB-WP1.2**：
1. 为 `FParcelDefinition` 与 `AParcelRuntimeActor` 增加稳定 `ParcelPersistentId`、`SchemaVersion`、`ObjectRevision` 与四阶段生命周期枚举（Loaded / Ready / AuthorityReady / PresentationReady）。
2. 实现布局迁移器 `HB_LayoutMigration`，处理未知 AssetId、重复 ObjectId 与旧版本字段迁移。
3. 编写 `HB_LayoutMigrationTests.cpp` 并验证。
