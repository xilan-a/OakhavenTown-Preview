# HomelandBuilder (HB) 架构与代码深度审计报告 (HB-WP0.1)

> **文档版本**：v1.0  
> **所属工作包**：HB-WP0.1（代码审计与状态来源表）  
> **关联引擎**：Unreal Engine 5.8  
> **核心宗旨**：服务端绝对权威 + FastArray 布局增量同步 + 稳定 Snap 占位 + 表现层单向驱动 + 领域解耦

---

## 1. 核心系统类图与分层拓扑

HomelandBuilder 的主体结构严格遵循分层解耦拓扑：

```mermaid
classDiagram
    direction TB

    %% Core Models
    class FParcelId {
        +FGuid Value
        +IsValid() bool
    }
    class FPlacedObjectId {
        +FGuid Value
        +IsValid() bool
    }
    class FPlacedObjectRecord {
        +FParcelId ParcelId
        +FPlacedObjectId ObjectId
        +FPrimaryAssetId AssetId
        +FBuildTransform Transform
        +int32 VariantBits
        +int32 Revision
        +TArray~uint8~ RuntimeState
    }

    %% Network & Authority
    class UHB_BuildAuthorityService {
        <<WorldSubsystem>>
        +TryApplyPlacement()
        +TryApplySystemPlacement()
        +TryApplyRemoval()
        +TryApplyVariantChange()
        +TryApplyRuntimeStateUpdate()
        +TryRemovePlacedObject()
        +CanPlayerModifyParcel()
        -ValidatePlacementCommon()
    }

    class UHB_BuildReplicationComponent {
        <<ActorComponent>>
        -FPlacedObjectArray PlacedObjects
        -int32 LayoutRevision
        +ServerAddItem()
        +ServerRemoveItem()
        +ServerUpdateVariant()
        +ServerUpdateRuntimeState()
        +BuildLayoutSnapshot()
    }

    class AParcelRuntimeActor {
        <<Actor>>
        -FParcelDefinition Definition
        -FParcelRuntimeState RuntimeState
        -UHB_BuildReplicationComponent* RepComp
        -UHB_ActorLayoutRendererComponent* ActorRenderer
        -UHB_InstancedLayoutRendererComponent* ISMRenderer
    }

    class UHB_BuildRequestComponent {
        <<ActorComponent (on PC)>>
        +SubmitPlacement()
        +SubmitRemoval()
        +SubmitVariantChange()
        +SubmitRuntimeStateUpdate()
        -Server_RequestPlaceObject()
        -Server_RequestRemoveObject()
        -Client_NotifyPlacementResult()
    }

    %% Snap Graph
    class UHB_SnapRegistry {
        <<WorldSubsystem>>
        -TMap~FGuid, FHB_SnapProviderEntry~ ProviderEntries
        +RegisterProvider()
        +UnregisterProvider()
        +FindCompatibleSocket()
        +FindCompatibleFreeSocket()
        +OccupySocket()
        +ReleaseSocket()
        +GetAttachmentsOfProvider()
    }

    %% Subsystems / Domains
    class UHBF_FarmingSubsystem {
        <<WorldSubsystem>>
        -TMap~FGuid, FHBF_PlantInstanceData~ PlantInstances
        -TMap~FGuid, FHBF_SoilData~ SoilStates
        +AdvanceDayWithSeason()
        +TryHarvestPlant()
        +TryClearDeadPlant()
    }

    class UHBT_TemplateAuthorityService {
        <<WorldSubsystem>>
        +TryPlaceOrder()
        +TryCancelOrder()
    }

    class UHBT_OrderReplicationComponent {
        <<ActorComponent>>
        -FHBT_TemplateOrder CurrentOrder
        +ServerSetOrder()
        +ServerAdvanceDays()
        +ServerClearOrder()
    }

    %% Relationships
    UHB_BuildRequestComponent ..> UHB_BuildAuthorityService : Reliable Server RPC
    UHB_BuildAuthorityService --> AParcelRuntimeActor : Resolves & Mutates
    AParcelRuntimeActor *-- UHB_BuildReplicationComponent : Replicates Layout
    UHB_BuildAuthorityService --> UHB_SnapRegistry : Occupies / Queries Attachments
    UHBF_FarmingSubsystem ..> UHB_BuildAuthorityService : Subscribes Removal / Places System Crops
    UHBF_FarmingSubsystem ..> UHB_SnapRegistry : Queries Soil Sockets
    UHBT_TemplateAuthorityService --> UHBT_OrderReplicationComponent : Writes Order
```

---

## 2. 关键业务路径与完整服务端调用链

### 2.1 放置路径（Placement Workflow）

```mermaid
sequenceDiagram
    autonumber
    participant ClientPC as 客户端 PC (BuildRequestComp)
    participant ServerPC as 服务端 PC (BuildRequestComp)
    participant Auth as UHB_BuildAuthorityService
    participant Reg as UHB_ParcelRegistry
    participant Parcel as AParcelRuntimeActor
    participant Rep as UHB_BuildReplicationComponent
    participant Snap as UHB_SnapRegistry
    participant Bridge as FHB_BridgeRegistry (Inventory)

    ClientPC->>ServerPC: Server_RequestPlaceObject(Request)
    ServerPC->>ServerPC: ConsumeServerRequestBudget (限流拦截)
    ServerPC->>Auth: TryApplyPlacement(Request, Instigator)
    Auth->>Reg: FindParcel(Request.ParcelId)
    Reg-->>Auth: ParcelActor
    Auth->>Auth: ValidatePlacementCommon (Owner/可编辑/Revision/PlacementRules)
    alt Snap规则修正坐标 (bResolvedSnapTransformValid)
        Auth->>Auth: Request.RequestedTransform = ResolvedSnapTransform
    end
    Auth->>Bridge: CanAffordBuildingPlacement(Instigator, AssetId, Tag)
    Auth->>Parcel: 校验地皮剩余预算 BudgetRemaining >= BudgetCost
    Auth->>Rep: ServerAddItem(Record)
    Note over Rep: FastArray.Add + MarkItemDirty + ++LayoutRevision
    Auth->>Parcel: 扣减地皮预算 BudgetRemaining -= BudgetCost
    Auth->>Bridge: ConsumeBuildingItem(Instigator, AssetId, Tag)
    alt 吸附在 Provider Socket 上
        Auth->>Snap: OccupySocket(Handle, ObjectId)
    end
    Auth->>Auth: OnPlacementCommitted.Broadcast(...)
    Auth-->>ServerPC: FBuildResult (Success)
    ServerPC->>ClientPC: Client_NotifyPlacementResult(ObjectId, Result, ServerRevision)
    Note over ClientPC: 客户端根据 ServerRevision 消除/提交本地预测 Ghost
```

### 2.2 拆除与级联清理路径（Removal & Cascade Workflow）

```mermaid
sequenceDiagram
    autonumber
    participant ClientPC as 客户端
    participant ServerPC as 服务端
    participant Auth as UHB_BuildAuthorityService
    participant Rep as UHB_BuildReplicationComponent
    participant Snap as UHB_SnapRegistry
    participant Renderer as UHB_ActorLayoutRendererComponent
    participant Farm as UHBF_FarmingSubsystem
    participant Bridge as FHB_BridgeRegistry (Inventory)

    ClientPC->>ServerPC: Server_RequestRemoveObject(Request)
    ServerPC->>Auth: TryApplyRemoval(Request, Instigator)
    Auth->>Auth: ValidatePlacementCommon (Owner/Revision/Editable)
    
    rect rgb(240, 248, 255)
        Note over Auth,Snap: 关键原子操作：必须在 ServerRemoveItem 前快照 attachments
        Auth->>Snap: GetAttachmentsOfProvider(ObjectId, RemovedAttachments)
    end

    Auth->>Rep: ServerRemoveItem(ObjectId, &RemovedRecord)
    Note over Rep: FastArray.Remove + MarkArrayDirty + ++LayoutRevision
    
    par 局部同步与表现销毁
        Rep->>Renderer: OnItemRemoved.Broadcast(RemovedRecord)
        Renderer->>Renderer: DespawnActor(ObjectId) -> EndPlay
        Renderer->>Snap: SnapProviderComponent::EndPlay -> UnregisterProvider
    and 事务广播与退款
        Auth->>Parcel: 返还地皮预算 BudgetRemaining += BudgetCost
        Auth->>Bridge: OnBuildingRemovalCommitted (退还建筑背包物品)
        Auth->>Auth: OnRemovalCommitted.Broadcast(Instigator, Parcel, Record, Rev, RemovedAttachments)
    end

    Note over Farm: 订阅者响应级联（Cascade）
    Farm->>Farm: 接收 RemovedAttachments 中的作物 ObjectId
    loop 对每个附件作物
        Farm->>Auth: TryRemovePlacedObject(ParcelId, PlantObjectId, bRefundToBackpack=false)
    end

    ServerPC->>ClientPC: Client_NotifyPlacementResult(ObjectId, Success, ServerRevision)
```

### 2.3 变体切换路径（Variant Change Workflow）

1. `Server_RequestChangeVariant(Request)` 经过限流检查。
2. `ValidatePlacementCommon` 校验 Owner、Revision 乐观锁、地皮可编辑状态。
3. 校验变体合法性：
   - 作物资产检查 `NewVariantBits < NumGrowthStages`；
   - 建筑资产比对 `Variants` 掩码列表。
4. 调用 `RepComp->ServerUpdateVariant(ObjectId, NewVariantBits)`：
   - 变更 FastArray 中对应项 `VariantBits`；
   - 自增 `Revision` 并标记 `MarkItemDirty`；
   - 服务器触发 `OnItemChanged`，客户端接收 `PostReplicatedChange` 并更新 Actor 外观/材质。
5. 广播 `OnPlacementCommitted`，通过 `Client_NotifyPlacementResult` 回复客户端。

### 2.4 运行时状态更新路径（Runtime State Update Workflow）

1. 客户端 Actor 本地计算出 RuntimeState 字节流，通过 `SubmitRuntimeStateUpdate` 发送 Server RPC。
2. 权限校验：`CheckOwnership` 验证当前 PC 拥有该地皮；检查 `InRuntimeState.Num() <= 4096`（4KB 保护）。
3. 渲染模式过滤：ISM 模式对象严禁携带 RuntimeState。
4. 调用 `RepComp->ServerUpdateRuntimeState(ObjectId, InRuntimeState)`：
   - **核心特性**：**不增加 LayoutRevision**（避免破坏基于 Revision 的放置乐观锁）；
   - 调用 `MarkItemDirty`，使得 FastArray 触发增量网络同步；
   - 客户端收到 `PostReplicatedChange` 后由 `NotifyOnRuntimeStateChanged` 注入到本地 Actor。

### 2.5 农场跨日推进与收获（Farm AdvanceDay & Harvest）

1. **跨日推进 (`AdvanceDayWithSeason`)**：
   - 仅在服务端权威运行（`HasAuthority()` 守卫）；
   - 遍历 `SoilStates`：若未下雨且当天未浇水，`DaysWithoutWater++`；下雨则自动浇水；跨日末尾重置 `bIsWatered = false`，肥料天数递减；
   - 遍历 `PlantInstances`：
     - 若过季且配置为 `Die`，标记 `bIsDead = true`，切为枯死变体；
     - 若缺水达到 `MaxDaysWithoutWater`，标记枯死；
     - 若满足生长条件：累加 `DaysGrown` 和有效天数；如果成熟，更新 `VariantBits` 到最新生长阶段；
   - 蔓延作物产果：调用 `SnapRegistry->QueryFreeSockets` 寻找空闲 Soil，通过 `SystemSpawnPlantAtSocket` 触发系统放置；
   - 广播 `OnDayAdvancedNative`。
2. **收获 (`TryHarvestPlant`)**：
   - 校验作物是否 `IsPlantReadyToHarvest` 且玩家具有地皮权限；
   - 计算产物：查 `HarvestYields`，叠加肥料倍率与概率加成；
   - 产物注入背包：调 `InventoryAdapter->AddHarvestYields`；如果背包已满则中断并回滚；
   - 根据作物类型分支：
     - `Basic` 作物：标记 `HarvestRemovalGuard = PlantObjectId`，调用 `Auth->TryRemovePlacedObject(bRefundToBackpack=false)`，从世界移除；
     - `Regrowable` 作物：保留实体，重置 `DaysSinceLastHarvest = 0`，更新 `VariantBits` 回退到再生阶段。

### 2.6 模板下单、推进与取消（Template Order Lifecycle）

1. **下单 (`TryPlaceOrder`)**：
   - 检查地皮所有权及当前 `State == None`；
   - 校验模板标签是否满足 `Parcel.AllowedTemplateTags`；
   - 检查并扣除玩家金币与材料（通过 Inventory 适配器原子扣除）；
   - 写入 `UHBT_OrderReplicationComponent`：`State = Building`，`DaysRemaining = DaysToBuild`；若 `DaysToBuild == 0`，立即切入 `Completed`。
2. **工期推进 (`UHBT_TemplateSubsystem`)**：
   - 订阅 `UHBF_FarmingSubsystem::OnDayAdvancedNative`；
   - 遍历所有模板地皮订单：`DaysRemaining -= DaysAdvanced`；
   - 当 `DaysRemaining <= 0` 时，调用 `ServerSetOrder(Completed)`，由 `HBT_BuildAreaComponent` 在本地 Spawn/Stream 建筑实体。
3. **取消 (`TryCancelOrder`)**：
   - 仅 Owner 允许取消；
   - 计算退款比率（`RefundRatio`），返还金币与物品；
   - 若处于 `Completed` 状态，清理销毁 `CompletedActor`；
   - 清空订单为 `None`。

---

## 3. 网络 RPC 与生命周期清单

### 3.1 RPC 协议矩阵

| RPC 名称 | 协议类型 | 发起端 | 接收端 | 核心职责 | 当前潜在风险 |
|---|---|---|---|---|---|
| `Server_RequestPlaceObject` | Reliable | 客户端 PC | 服务端 PC | 提交放置请求 | 无 CommandId，丢包重发可能重复执行 |
| `Server_RequestRemoveObject` | Reliable | 客户端 PC | 服务端 PC | 提交拆除请求 | 依赖单一 Revision 乐观锁，并发易冲突 |
| `Server_RequestChangeVariant` | Reliable | 客户端 PC | 服务端 PC | 提交变体切换 | 缺乏防重试幂等缓存 |
| `Server_RequestRuntimeStateUpdate` | Reliable | 客户端 PC | 服务端 PC | 上报 Actor 自定义状态 | 4KB 虽有保护，但无状态序列号 |
| `Server_RequestPlantInteraction` | Reliable | 客户端 PC | 服务端 PC | 提交作物收获/拔除 | 依赖当前帧上下文，无事务隔离 |
| `Client_NotifyPlacementResult` | Reliable | 服务端 PC | 客户端 PC | 返回放置/拆除裁决结果 | 仅回传 ObjectId 与 Revision，无 CommandId |

### 3.2 生命周期阶段划分

当前 Parcel 与系统的生命周期处于隐式状态，建议规范为四个显式阶段：

```mermaid
stateDiagram-v2
    [*] --> Loaded : 关卡加载 / Actor Spawn
    Loaded --> Ready : ParcelActor 属性就绪，注册到 ParcelRegistry
    Ready --> AuthorityReady : 服务端完成 SaveGame 恢复，Snap Provider 注册就绪
    AuthorityReady --> PresentationReady : 客户端 FastArray 复制到达，Renderer 完成 Actor/ISM 生成
    PresentationReady --> [*] : 关卡卸载 / EndPlay 清理
```

---

## 4. 架构审计发现的关键风险与技术债务

经过全量代码审计，针对草案所列技术风险，现状如下：

1. **🚨 命令缺乏唯一标识（CommandId 缺失）**：
   - 目前客户端请求仅包含 `ClientRevision`，没有任何 `CommandId`。如果网络抖动导致客户端重发、或者用户快速双击，服务端可能将其作为两条独立命令处理，导致重复扣费、重复生成对象或返回无效 Revision 错误。
2. **🚨 Revision 乐观锁无法完全防止并发竞争**：
   - `ClientRevision` 是地皮级全局整数。当多个客户端同时在同一地皮操作时，前者的成功会导致后者的 Revision 直接失效，触发 `InvalidRevision` 拒绝，客户端必须重新拉取快照并丢弃操作，缺乏细粒度冲突解决。
3. **🚨 级联拆除与退款缺乏统一事务边界**：
   - 拆除 Soil 时，通过 `HarvestRemovalGuard` 成员变量作为守卫标志，容易在多线程或并发 RPC 时出现竞态条件。
   - 退款（返还建造材料/种子/金币）与 FastArray 写入分散在多个调用点，一旦后续某一步（如 Snap 清理或广播）异常，前面的扣款/退款无法自动回滚。
4. **🚨 Snap 查询仅偏向局部空间近邻，缺乏稳定性**：
   - `FindCompatibleSocket` 遍历所有 Provider 寻找距离最小的 Socket，没有统一排序准则（Tag 精确度 → 占用策略 → 方向误差 → 距离 → 稳定 SocketId），也没有服务端临时占用锁。
5. **🚨 表现层与领域层存在逆向同步耦合**：
   - `UHB_ActorLayoutRendererComponent.cpp` 中直接包含 `SyncPlantDataFromRenderedItem`，在表现层 Spawn Actor 时反向向 `UHBF_FarmingSubsystem` 填充数据，破坏了单向数据流。
6. **🚨 跨日推进随作物数量呈 O(N) 线性增长**：
   - `AdvanceDayWithSeason` 直接全量循环 `PlantInstances` 和 `SoilStates`，随着地图中作物数量达到数千级别，跨日会导致明显的帧率卡顿。
7. **🚨 模板订单所有者标识不稳定**：
   - `FHBT_TemplateOrder::OwnerPlayerId` 采用 `FName` 存储玩家名（`GetPlayerName()`），在玩家改名、网络重连或跨会话时无法稳定映射。

---

## 5. 审计结论与阶段 0 推进建议

1. **HB-WP0.1 审计通过**：系统整体架构分层清晰，Core 模块解耦成果显著，FastArray 同步机制符合 Epic 官方最佳实践。
2. **核心突破口**：
   - 必须在阶段 1 立即引入 `FHB_BuildCommandTypes` 与服务端幂等缓存；
   - 明确状态所有权与恢复顺序（见 `Docs/HB_StateOwnership.md`）；
   - 将表现层生成的逻辑统一收敛至规划中的 `HB_LayoutPresentationSubsystem`。
