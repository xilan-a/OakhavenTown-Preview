# HomelandBuilder (HB) 状态归属与权威来源表 (HB-WP0.1)

> **文档版本**：v1.0  
> **所属工作包**：HB-WP0.1（代码审计与状态来源表）  
> **关联引擎**：Unreal Engine 5.8  
> **核心铁律**：所有世界状态写入必须经由服务端权威裁决；明确唯一权威来源（Single Source of Truth），坚决杜绝状态双权威与恢复竞态。

---

## 1. 状态分类模型（Five-State Domain Model）

在 HomelandBuilder 体系中，所有数据严格划分到以下五个状态层级：

```mermaid
graph TD
    subgraph S1["1. Layout State（布局权威）"]
        L1["FastArray PlacedObjects"]
        L2["ObjectId / AssetId / Transform"]
        L3["VariantBits (外观/变体)"]
        L4["LayoutRevision (乐观锁)"]
    end

    subgraph S2["2. Runtime State（运行时不透明状态）"]
        R1["FPlacedObjectItem::RuntimeState (4KB)"]
        R2["设备状态 / 交互开关 / 容器计数"]
        R3["不影响 LayoutRevision"]
    end

    subgraph S3["3. Snap State（吸附与图拓扑）"]
        SN1["UHB_SnapRegistry::ProviderEntries"]
        SN2["SocketLocalDefs (局部定义)"]
        SN3["OccupiedBy (稳定占用映射)"]
        SN4["Attachments 反向依赖树"]
    end

    subgraph S4["4. Domain State（业务领域权威）"]
        D1["HBF: PlantInstances (DaysGrown, Dead)"]
        D2["HBF: SoilStates (Watered, Fertilizer)"]
        D3["HBT: FHBT_TemplateOrder (State, Days)"]
    end

    subgraph S5["5. Presentation State（表现层，非权威/可丢弃）"]
        P1["UHB_ActorLayoutRenderer: SpawnedActors"]
        P2["UHB_InstancedLayoutRenderer: ISM Instances"]
        P3["GhostPreviewActor / 材质动态参数"]
        P4["本地 MVVM ViewModel 缓存"]
    end

    S1 -->|Replication| S5
    S2 -->|Forward to Actor| S5
    S1 -->|Determines Providers| S3
    S4 -->|Triggers Layout Mutate| S1
    S4 -->|Queries Occupancy| S3
```

---

## 2. 字段级权威归属主表（Field Ownership Master Table）

| 字段名称 | 所在类 / 结构体 | 权威归属类别 | 唯一写入源（Source of Truth） | 网络同步机制 | 持久化策略 |
|---|---|---|---|---|---|
| `ParcelId` | `FParcelDefinition` / `FPlacedObjectRecord` | **Layout** | 关卡设计 / 放置时分配 | Replicated / Property | SaveGame (Key) |
| `ObjectId` | `FPlacedObjectItem::InstanceId` | **Layout** | 客户端预申请，服务端最终裁决 | FastArray Replicated | SaveGame |
| `AssetId` | `FPlacedObjectItem::AssetId` | **Layout** | 服务端权威 `ServerAddItem` | FastArray Replicated | SaveGame |
| `Location / Rotation / Scale3D` | `FPlacedObjectItem` | **Layout** | 服务端权威 (经 Snap 矫正) | NetQuantize FastArray | SaveGame |
| `VariantBits` | `FPlacedObjectItem::VariantBits` | **Layout** | 服务端权威 `ServerUpdateVariant` | FastArray Replicated | SaveGame |
| `LayoutRevision` | `UHB_BuildReplicationComponent` | **Layout** | 服务端权威 (布局变动自增) | Replicated `int32` | SaveGame |
| `RuntimeState` (bytes) | `FPlacedObjectItem::RuntimeState` | **Runtime** | 服务端权威 `ServerUpdateRuntimeState` | FastArray Replicated (不增 Revision) | SaveGame |
| `ProviderEntries` | `UHB_SnapRegistry` | **Snap** | Provider Actor 注册 / 服务端权威 | **不直接网络同步** (由各端基于 Layout 本地构建) | 运行时按 Layout 纯函数重建 |
| `OccupiedBy` | `FHB_SnapProviderEntry` | **Snap** | 服务端 SnapRegistry 权威裁决 | 服务端权威管理；客户端本地预测 | 运行时按 Layout/Attach 纯函数重建 |
| `DaysGrown / bIsDead` | `FHBF_PlantInstanceData` | **Domain (Farm)** | 服务端 `UHBF_FarmingSubsystem` | 权威端演算；客户端通过 `VariantBits` 镜像 | `HBF_SaveGame` (PlantTable) |
| `bIsWatered / Fertilizer` | `FHBF_SoilData` | **Domain (Farm)** | 服务端 `UHBF_FarmingSubsystem` | 权威端演算；外观通过 Soil `VariantBits` 同步 | `HBF_SaveGame` (SoilTable) |
| `CurrentOrder` | `UHBT_OrderReplicationComponent` | **Domain (Template)** | 服务端 `UHBT_TemplateAuthorityService` | `ReplicatedUsing=OnRep_Order` | `HBT_SaveGame` (OrderTable) |
| `BudgetRemaining` | `FParcelRuntimeState` | **Layout (Budget)** | 服务端 `UHB_BuildAuthorityService` | Replicated / RPC | SaveGame |
| `SpawnedActors` | `UHB_ActorLayoutRendererComponent` | **Presentation** | 本地 Renderer 组件 | **不同步** (Dedicated Server 完全跳过) | **不存档** (按 Layout 动态生成) |
| `GhostPreview` | `AHB_GhostPreviewActor` | **Presentation** | 本地 `UHB_BuildModeSubsystem` | **不同步** (纯本地视觉对象) | **不存档** |

---

## 3. 重复/镜像状态与去重清理规范

审计发现当前系统中存在以下 4 处重复或镜像状态，必须在后续阶段按既定策略收敛：

### 3.1 Soil ↔ Plant 占位关系（已部分收敛，需彻底去重）
- **现状**：
  - 过去在 Soil 私有数据与 Plant 私有数据中互相保留指针/GUID；
  - 现已重构将占位移入 `UHB_SnapRegistry::OccupiedBy`；
  - 但在 `UHBF_FarmingSubsystem` 中仍保留了 `FindPlantOnProvider` 等基于 Snap 查询的辅助，且在 `ActorLayoutRenderer` 中存在客户端调用 `SnapRegistry->OccupySocket` 的预测逻辑。
- **治理策略**：
  - **唯一权威**：`UHB_SnapRegistry` 是 Socket 占位的单一数据源。
  - `FHBF_SoilData` 和 `FHBF_PlantInstanceData` 严禁新增任何占用字段；所有查询统一经由 `SnapRegistry->GetSocketOccupant()`。

### 3.2 作物生长阶段与 `VariantBits` 镜像
- **现状**：
  - `DaysGrown` 是服务端权威时间刻度；
  - 客户端不直接复制 `PlantInstanceData`，而是依赖 `Item.VariantBits` 作为作物当前生长阶段的网络镜像；
  - 客户端 `ActorLayoutRenderer` 从 `VariantBits` 反推是否成熟与枯萎（`SyncPlantDataFromRenderedItem`）。
- **治理策略**：
  - 保持 `VariantBits` 驱动外观网格/材质不变；
  - 在阶段 3（HB-WP3.1/3.2）引入结构化的只读状态快照（`FHBF_PlantStatusSnapshot`），由 UI/交互系统直接向 Subsystem 查询，**禁止表现层反向修改领域数据**。

### 3.3 地皮预算定义与运行时状态
- **现状**：
  - `FParcelDefinition::BudgetLimit` 表达设计上限；
  - `FParcelRuntimeState::BudgetTotal` 与 `BudgetRemaining` 表达动态余量。
- **治理策略**：
  - 加载时必须以 `ParcelDefinition.BudgetLimit` 校验并同步 `BudgetTotal`；若存档中的 `BudgetTotal` 与配置不符，执行自动对齐迁移。

### 3.4 玩家所有权标识
- **现状**：
  - `FParcelDefinition::OwnerId` 与 `FHBT_TemplateOrder::OwnerPlayerId` 使用 `FName`。
- **治理策略**：
  - 阶段 4 引入 `FPlayerPersistentId`（基于 UniqueNetId / 账户 GUID），提供 `FName` 向稳定 ID 的无缝迁移映射。

---

## 4. 严格状态恢复与流送顺序（Strict Restoration Order）

在存档加载、世界分区加载（World Partition Streaming）以及客户端重连恢复时，各系统数据的解包与还原必须**严格按照单向依赖流水线**执行：

```mermaid
flowchart TD
    Step1["步骤 1: Parcel Identity & Boundaries<br/>(ParcelRegistry 解析并就绪 AParcelRuntimeActor)"]
    Step2["步骤 2: Build Replication & Layout State<br/>(解包 FastArray PlacedObjects，还原 ObjectId、Transform 与 VariantBits)"]
    Step3["步骤 3: Snap Graph Reconstruction<br/>(扫描 Layout 中注册了 SnapProvider 的对象，向 SnapRegistry 注册 Provider 与 Socket)"]
    Step4["步骤 4: Domain State Restoration<br/>(恢复 FarmSystem 作物/土地状态、Template 订单，关联 PlacedObjectId)"]
    Step5["步骤 5: Presentation Coordination<br/>(LayoutPresentationSubsystem 唤醒，批量 Spawn Actor / 更新 ISM)"]

    Step1 --> Step2
    Step2 --> Step3
    Step3 --> Step4
    Step4 --> Step5
```

### 为什么必须遵守此顺序？

1. **若 Step 2 在 Step 3 之后**：SnapProvider 根本无法从尚不存在的 PlacedObject 中获取世界坐标与 Transform，导致生成的 Socket 坐标错乱。
2. **若 Step 4 在 Step 3 之前**：FarmSystem 恢复作物的 `OwningProviderId` 时，底层 Provider 在 SnapRegistry 中尚未注册，导致附件关系断链或被误判为悬空丢弃。
3. **若 Step 5 在 Step 2/3/4 之前**：Actor 生成时会因底层 FastArray 或 Snap 状态未完成初始化而触发空指针崩溃，或在 `BeginPlay` 中注册错误的重复 Provider。

---

## 5. 验收标准与合规审计

- [x] **权威一致性**：明确了所有字段的唯一权威源，服务端掌握绝对仲裁权。
- [x] **无第二份占位表**：确认 Soil↔Plant 占位完全由 `UHB_SnapRegistry` 托管。
- [x] **恢复顺序明确**：确定了 `Parcel → Layout → Snap → Domain → Presentation` 黄金流向。
- [x] **为阶段 1 铺平道路**：为 CommandId 与事务回滚机制明确了作用的数据边界。
