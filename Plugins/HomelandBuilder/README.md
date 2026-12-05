# HomelandBuilder — Snap System & Footprint Visualization

通用「吸附 + 占位 + Tag 匹配」系统。任意资产可以**做基座**（提供 socket）或**做附件**（要求基座），方向由 8 项枚举表达，footprint 大小可视化编辑。

> 本系统由 HomelandBuilder Core 提供，FarmSystem (HBF) Soil/Plant 是其第一个使用方。
> Soil 不再有特殊地位 —— 它就是一种「`Surface.Soil` 类型基座」；任何资产配上 `RequireSnap rule` 都能挂到 Soil 上。

---

## 目录

- [核心概念](#核心概念)
- [快速上手 — 给资产加 Snap 能力](#快速上手--给资产加-snap-能力)
- [配置示例](#配置示例)
- [Footprint 可视化（UBoxComponent）](#footprint-可视化uboxcomponent)
- [方向语义](#方向语义)
- [多 Socket / 嵌套 Provider](#多-socket--嵌套-provider)
- [服务端权威与客户端预测](#服务端权威与客户端预测)
- [调试 & 自动化测试](#调试--自动化测试)

---

## 核心概念

```
┌──────────────────────────────────────────────────────────────────────┐
│                       UHB_SnapRegistry (WorldSubsystem)              │
│                                                                      │
│  TMap<FGuid ProviderId, FHB_SnapProviderEntry>                       │
│    ├─ SocketLocalDefs[]  (设计师在 BP 配置)                          │
│    ├─ OwnerTransform     (运行时 Provider Owner Actor 的世界 transform)│
│    ├─ OccupiedBy[i]      (每个 socket 当前被哪个 PlacedObjectId 占用) │
│    └─ OwnerActor (weak)                                              │
└──────────────────────────────────────────────────────────────────────┘
        ▲                                          ▲
        │ RegisterProvider / OccupySocket ...      │ FindCompatibleSocket
        │                                          │
┌─────────────────────────┐               ┌─────────────────────────┐
│ UHB_SnapProviderComponent│              │ UHB_Rule_RequireSnap    │
│  (挂到「基座」Actor 上)   │              │ (挂到「附件」DataAsset.PlacementRules) │
│                         │               │                         │
│ Sockets:                │               │ RequiredSocketCategoryTag│
│   [{LocalOffset,        │               │ AttachDirection         │
│     LocalRotation,      │               │ SearchDistance          │
│     CategoryTag}, ...]  │               │                         │
└─────────────────────────┘               └─────────────────────────┘
        │                                          │
        ▼                                          ▼
   Soil / 桌子 / 花盆 / 墙          Plant / 装饰品 / 花盆（嵌套时既是 Provider 又是 Target）
```

**关键类型**（`Public/Runtime/HB_SnapTypes.h`）

| 类型 | 用途 |
|---|---|
| `EHB_AttachDirection` | 8 方向枚举：`Down/Up/North/South/East/West/Forward/Back` |
| `FHB_SnapSocket` | `LocalOffset` + `LocalRotation` + `CategoryTag` |
| `FHB_SnapSocketHandle` | `(ProviderId, SocketIndex)` 复合句柄 |

**Tag 命名约定**（`HB_Tags::Surface::*`）

| Tag | 含义 |
|---|---|
| `HomelandBuilder.Surface.Soil` | 土壤表面 — 适合种 Plant |
| `HomelandBuilder.Surface.Table` | 桌面 — 适合放花盆/装饰 |
| `HomelandBuilder.Surface.Wall` | 墙面 — 适合挂画/壁灯 |

需要新增类别时在 `HB_Tags.h/cpp` 的 `namespace Surface` 加 `UE_DECLARE/DEFINE_GAMEPLAY_TAG`，避免硬编码字符串。

---

## 快速上手 — 给资产加 Snap 能力

### 把一个 Actor 变成「基座」

1. 打开 Actor BP（例如 `BP_MyTable`）
2. **Add Component → HB Snap Provider Component**
3. 在 Details 面板设置 `Sockets[]` 数组：每个元素是 `LocalOffset` + `LocalRotation` + `CategoryTag`
   - 例：桌面 4 角 → 4 个 socket，LocalOffset 分别为 4 角坐标，CategoryTag = `HomelandBuilder.Surface.Table`
4. **可选**：如果 Actor 是 `AHB_PlacedActorBase` 子类，ProviderId 自动用其 `PlacedObjectId`，跨重连一致；否则首次 BeginPlay 分配本地 GUID（仅适用于关卡放置的非建造系统对象）

### 让一个资产「需要基座」

1. 打开 `UBuildingAssetDefinition` 派生的 DataAsset（例如 `DA_MyDecoration`）
2. 在 `PlacementRules` 数组**新增** `HB Rule Require Snap`
3. 配置：
   - `RequiredSocketCategoryTag` = `HomelandBuilder.Surface.Soil`（或 Table / Wall 等）
   - `AttachDirection` = `Down`（要求基座在我下方；其他方向见下文）
   - `SearchDistance` = `100`（cm，鼠标位置与 socket 距离阈值）

放置时 `Rule_RequireSnap.Evaluate` 会在 `UHB_SnapRegistry` 里查匹配 socket：
- 命中 → `bSuccess=true`，把 socket 世界 transform 写入 `FBuildResult.ResolvedSnapTransform`
- 未命中 → `RuleRejected`

`UHB_BuildAuthorityService::TryApplyPlacement` 在 ValidatePlacement 通过后，自动用 `ResolvedSnapTransform` 替换 `RequestedTransform`，玩家放下的位置精准吸附到 socket。

---

## 配置示例

### Soil → Plant（HBF 默认配置）

```
BP_HBF_TestSoilActor (基座)
├─ RootMeshComponent (StaticMesh = 土壤模型)
├─ HBF_SoilInteractableComponent (浇水 / 收获交互)
├─ HB_SnapProviderComponent
│    Sockets:
│      [0] LocalOffset=(0,0,SoilHeight)  LocalRotation=Identity  CategoryTag=Surface.Soil
└─ BoxComponent (ComponentTag="Footprint", BoxExtent=(50,50,10))   ← Footprint 可视化

DA_HBF_TestPlant (附件)
└─ PlacementRules:
     [0] HB_Rule_RequireSnap
           RequiredSocketCategoryTag = Surface.Soil
           AttachDirection           = Down
           SearchDistance            = 100
```

> 说明：`UHBF_PlantAssetDefinition` 构造器已经默认填了一条 RequireSnap rule（Surface.Soil/Down/100），通常不需要手动加。

### 多 Socket：桌面 4 格 + 花盆嵌套 Provider

```
BP_HB_TestTable (基座 - 4 socket)
└─ HB_SnapProviderComponent
     Sockets:
       [0] LocalOffset=( 30, 30, 75) CategoryTag=Surface.Table
       [1] LocalOffset=(-30, 30, 75) CategoryTag=Surface.Table
       [2] LocalOffset=( 30,-30, 75) CategoryTag=Surface.Table
       [3] LocalOffset=(-30,-30, 75) CategoryTag=Surface.Table

BP_HB_TestPottedPlant (既是附件又是基座)
├─ HB_SnapProviderComponent           ← 自己提供一个 Surface.Soil socket（让 Plant 能种在花盆里）
│    Sockets:
│      [0] LocalOffset=(0,0,SoilHeightInsidePot)  CategoryTag=Surface.Soil
└─ DataAsset PlacementRules:
     HB_Rule_RequireSnap (要求基座是 Surface.Soil 或 Surface.Table)
       RequiredSocketCategoryTag = Surface.Table   ← 或 Surface.Soil（两条 rule 任选其一即可）
       AttachDirection           = Down
       SearchDistance            = 80
```

完整放置链：把 4 个花盆放到桌子 4 角 → 每个花盆嵌套一个 Surface.Soil socket → 4 个 Plant 种到 4 个花盆里。

### 墙挂装饰

```
BP_MyWall (基座，墙面朝 +X 方向)
└─ HB_SnapProviderComponent
     Sockets:
       [0] LocalOffset=(0, 0, 150)
           LocalRotation=(Pitch=90°)         ← 让 socket Z 轴指向 +X（墙面法线）
           CategoryTag=Surface.Wall

DA_MyPainting (附件)
└─ PlacementRules:
     [0] HB_Rule_RequireSnap
           RequiredSocketCategoryTag = Surface.Wall
           AttachDirection           = North   ← 期望基座在我 +X 方向（即墙在我前方）
           SearchDistance            = 50
```

---

## Footprint 可视化（UBoxComponent）

「FootprintSize 在 DataAsset 里盲填很不直观」的解决方案。

**优先级**（`HB_FootprintHelper::ResolveFootprintSize`）：

| # | 来源 | 何时用 |
|---|---|---|
| 1 | Owner Actor CDO 上 `ComponentTag="Footprint"` 的 `UBoxComponent.UnscaledBoxExtent * 2` | Actor 模式 — **推荐**，可视化拖拽 |
| 2 | `UBuildingAssetDefinition.FootprintSize` | ISM-only 资产 / 想覆盖 BoxComponent |
| 3 | `PreviewMesh.Bounds.BoxExtent * 2` | 最后兜底 |
| 4 | `(100, 100, 100)` | 兜底兜底（带 Warning） |

**给资产加可视化 Footprint**：

1. 打开 Actor BP
2. **Add Component → Box**
3. Details → **Component Tags** → 添加一项 `Footprint`
4. 拖拽 Box gizmo 调整大小，所见即所得

`UBoxComponent` 不需要 collision —— 它仅作为「footprint 元数据载体」。设计师在 viewport 直接看到 footprint 边界。

---

## 方向语义

`EHB_AttachDirection` 表达「**附件期望基座在哪个方向**」（不是「socket 朝向」）。Socket 的朝向由其 `LocalRotation` 决定（默认 `Identity` → +Z 朝上 → 适合「附件在 socket 上方」场景）。

| 枚举 | 世界向量 | 典型场景 |
|---|---|---|
| `Down` | (0,0,-1) | Plant on Soil（基座在我下方） |
| `Up` | (0,0,+1) | 倒挂吊灯（基座在我上方） |
| `North` | (+1,0,0) | 朝 +X 墙挂画 |
| `South` | (-1,0,0) | 朝 -X 墙挂画 |
| `East` | (0,+1,0) | 朝 +Y 墙挂画 |
| `West` | (0,-1,0) | 朝 -Y 墙挂画 |
| `Forward` | `OwnerRotation.Vector()` | 跟随附件自身 Yaw（暂不常用） |
| `Back` | `-OwnerRotation.Vector()` | 同上反向 |

**匹配判定**（`UHB_SnapRegistry::FindCompatibleSocket`）：
1. socket `CategoryTag` **精确**匹配 `RequiredSocketCategoryTag`
2. socket 世界 +Z 轴方向（即 socket 法线）与 `-RequiredDirection` **同向**（点积 > 0.95）
3. socket 世界位置与 query 位置距离 ≤ `SearchDistance`
4. 多个候选取最近的

---

## 多 Socket / 嵌套 Provider

**多 socket** 直接在 `Sockets[]` 数组里加多条即可。`OccupiedBy[]` 数组按 SocketIndex 跟踪占用者，互不干扰。

**嵌套 Provider**（一个 Actor 同时 Provider + Target）：在同一 Actor BP 上既挂 `UHB_SnapProviderComponent` 又在它的 `UBuildingAssetDefinition.PlacementRules` 里加 `RequireSnap` 即可。运行时：
- 它放置时被 `RequireSnap` 解析到上层 socket（例如花盆吸附到桌面 socket）
- 它放置后，自身的 `SnapProviderComponent` 注册自己的 socket（例如花盆内部 Surface.Soil socket）
- 上层 socket 被 OccupySocket 标记为「被花盆占用」，下层（花盆内）socket 等待 Plant 占用

---

## 服务端权威与客户端预测

```
客户端（玩家点击放下） ── PlaceObjectBuildCommand ──> 服务端
                                                            │
                                                            ▼
                                              UHB_BuildAuthorityService.TryApplyPlacement
                                                            │
                                                            ▼
                                          ValidatePlacementCommon
                                            └─ ValidatePlacement
                                               └─ ValidateAssetPlacementRules
                                                  └─ Rule_RequireSnap.Evaluate
                                                     └─ SnapRegistry.FindCompatibleSocket
                                                        → ResolvedSnapTransform
                                                            │
                                                            ▼
                                          IsAllowed=true →
                                          EffectiveRequest.RequestedTransform = ResolvedSnapTransform
                                                            │
                                                            ▼
                                          RepComp.ServerAddItem(EffectiveRequest)
                                                            │
                                                            ▼
                                          OnPlacementCommitted broadcast
                                            └─ HBF.HandleAuthorityPlacementCommitted
                                               └─ Plant: 反查 Provider，OccupySocket，写 PlantData
```

客户端 Ghost preview 走相同 SnapRegistry 路径（`UHB_BuildModeSubsystem::UpdatePreviewFromCursor` 解析 `RequireSnap` rule），保证「玩家看到 ghost 在 socket 处，确认放下后 server 也定在 socket 处」。

`UHBF_FarmingSubsystem.HandleAuthorityRemovalCommitted` 在 Provider 被拆时通过 `SnapRegistry.GetAttachmentsOfProvider` 拿到所有附件，调用 `Authority->TryRemovePlacedObject` cascade 移除（同时退还到建造背包 + 给玩家主背包加种子）。

---

## 调试 & 自动化测试

### 自动化测试入口

| Prefix | 测试内容 |
|---|---|
| `HomelandBuilder.Snap.Types.*` | 方向→单位向量、SocketHandle 哈希、Socket 序列化 |
| `HomelandBuilder.Snap.Registry.*` | Register/Unregister、FindCompatibleSocket、Occupy/Release、Multi-socket、GetAttachments |
| `HomelandBuilder.Snap.Provider.*` | UHB_SnapProviderComponent 注册 / Refresh / Destroy |
| `HomelandBuilder.Snap.Rule.RequireSnap.*` | Rule Hit/Miss/Tag mismatch/OccupiedByOther |
| `HomelandBuilder.Footprint.*` | FootprintHelper Fallback 链 |
| `HomelandBuilderFarming.*` | Plant on Soil 端到端 + AdvanceDay |

跑测试：

```bash
"G:/UE_5.7/Engine/Binaries/Win64/UnrealEditor-Cmd.exe" \
  "<ProjectRoot>/Cooker.uproject" \
  -ExecCmds="Automation RunTests HomelandBuilder.Snap+HomelandBuilder.Footprint+HomelandBuilderFarming; Quit" \
  -unattended -nopause -nullrhi -NoSplash -log -stdout \
  -ABSLOG="<ProjectRoot>/Saved/Logs/test_snap.log"
```

### 运行时日志

主要 log channel：`LogHomelandBuilder`。关键事件：

```
[HBF] Plant placement registered: object=... provider=... socket=N parcel=... plantInstances=N
[HBF] HandleAuthorityRemovalCommitted Case2: provider=... plantsToRemove=N
[HBF] Refunded seed tag=... to main inventory of ... (Plant ... cascade-removed by Soil ...)
[HBF] BindAuthorityService: bound (placementHandle=1 removalHandle=1).
SnapRegistry: registered provider <guid> with N sockets.
```

### 常见问题

**Q: 把 Plant 放下，Authority log 显示 placement 通过了，但 Plant 没出现 / 没绑到 Soil**  
A: 检查 `UHB_SnapProviderComponent` 是否在 Soil Actor 上正确注册。看启动 log 有没有 `SnapRegistry: registered provider` 行；如果没有，可能 BeginPlay 被跳过（例如该 Actor 是关卡放置但没在 ParcelRuntimeActor 启动序列里 BeginPlay）。

**Q: 拆 Soil 时 Plant 没一起销毁**  
A: 检查 server log 是否有 `[HBF] HandleAuthorityRemovalCommitted Case2` 输出。如果没有，说明 FarmingSubsystem 没 bind 到 BuildAuthorityService（看 `BindAuthorityService` log）。

**Q: Plant 资产一加就报错说 RequireSoil 类不存在**  
A: 旧 DataAsset 序列化了 `UHBF_Rule_RequireSoil`（已删除）。打开该 DA，**清空 PlacementRules 数组**，让 `UHBF_PlantAssetDefinition` 构造器自动注入新的 `Rule_RequireSnap`，再保存。

**Q: 资产 footprint 大小不对，FootprintSize 字段填了也没生效**  
A: 检查 Actor BP 上是否有 `ComponentTag="Footprint"` 的 BoxComponent — 它的优先级**高于** `FootprintSize`。改 BoxComponent 的 BoxExtent 即可。
