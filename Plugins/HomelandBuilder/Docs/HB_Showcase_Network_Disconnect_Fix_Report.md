# HomelandBuilder 演示关卡放置建筑触发网络断开/切回大厅问题排查与修复报告

## 1. 问题现象与直接表现
- **玩家操作**：在演示关卡 `/HomelandBuilder/Maps/L_HB_Showcase` 的 Zone A 展区，进入建造模式并选择建筑物进行放置。
- **异常现象**：左键点击确认放置瞬间，游戏画面黑屏/淡出，直接切换跳转到了大厅关卡 `/Game/0_Cooker/Maps/L_Lobby`。

---

## 2. 根本原因定位（Root Cause Analysis）

通过对 `Saved/Logs/Cooker.log` 日志的深入追踪分析（行 4000–4035），截获引擎网络层的关键报错轨迹：

```text
[2026.10.06-08.58.26:421][530]LogHomelandBuilder: Command applied. Predicted revision=1 objects=1.
[2026.10.06-08.58.26:430][530]LogNetPackageMap: Warning: UPackageMapClient::InternalLoadObject: Unable to resolve default guid from client: ObjectName: HB_BuildRequestComponent, ObjOuter: ...:PersistentLevel.BP_HB_DemoPC_C_0 
[2026.10.06-08.58.26:430][530]LogNetTraffic: Error: ReadContentBlockHeader: Client attempted to create sub-object. Actor: BP_HB_DemoPC_C_0
[2026.10.06-08.58.26:430][530]LogNet: Error: UActorChannel::ReadContentBlockPayload: ReadContentBlockHeader FAILED. Bunch.IsError() == TRUE. Closing connection.
[2026.10.06-08.58.26:430][530]LogNet: UNetConnection::Close: ... Result=ContentBlockHeaderInvalidCreate
[2026.10.06-08.58.26:430][530]LogNet: Connection failed; returning to Entry
[2026.10.06-08.58.26:442][530]LogLoad: LoadMap: /Game/0_Cooker/Maps/L_Lobby?closed
```

### 根因机制拆解：
1. **客户端动态创建子对象**：在客户端确认放置建筑物时，`UHB_BuildModeSubsystem::DispatchAuthorityRequest` 调用 `UHB_BuildRequestComponent::GetOrCreate(PC)`。
2. **PC 缺失默认组件**：演示关卡专用的 `AHB_DemoPC`（`BP_HB_DemoPC`）未在 C++ 构造函数中使用 `CreateDefaultSubobject` 声明并创建该组件。
3. **客户端私自实例化并发送 RPC**：`GetOrCreate` 在客户端检测到组件缺失，便通过 `NewObject<UHB_BuildRequestComponent>(PC)` 在本地动态生成并调用 `Server_RequestPlaceObject` RPC。
4. **引擎网络安全违规拦截**：UE 网络安全机制禁止客户端向服务端发送未在服务端同步或预设的动态子对象调用，抛出致命错误 `Client attempted to create sub-object`（`ContentBlockHeaderInvalidCreate`）。
5. **踢出并重定向 Entry**：服务端立刻切断客户端连接（Closing connection），客户端网络连接失败后执行引擎默认的回退策略，被强行送回 Entry 地图（`/Game/0_Cooker/Maps/L_Lobby?closed`）。

---

## 3. 修复措施与架构强化

遵循《Cooker 多人游戏架构铁律》与 Unreal Engine 规范，实施以下修复与双端对齐：

### 3.1 `AHB_DemoPC` 补齐双端 DefaultSubobject
在 `AHB_DemoPC.h` 与 `AHB_DemoPC.cpp` 中引入并创建建造请求组件与模板建造请求组件，保证客户端与服务端 CDO 天然具备一致的静态 Subobject：
- `BuildRequestComponent = CreateDefaultSubobject<UHB_BuildRequestComponent>(TEXT("HBBuildRequestComponent"));`
- `TemplateRequestComponent = CreateDefaultSubobject<UHBT_TemplateRequestComponent>(TEXT("HBTTemplateRequestComponent"));`

### 3.2 增加组件 `GetOrCreate` 客户端安全守卫
在 `UHB_BuildRequestComponent::GetOrCreate` 与 `UHBT_TemplateRequestComponent::GetOrCreate` 中增加防空与权限校验守卫：
- 当非权威端（纯客户端）缺少组件时，严禁使用 `NewObject` 动态创建发送 RPC，而是打印明确警告并安全返回 `nullptr`，杜绝任何因未配置组件而直接导致网络踢线的隐患。

---

## 4. 验证与测试结果

1. **UBT 全量编译验证**：
   - 目标：`CookerEditor Win64 Development`
   - 结果：`Result: Succeeded`（所有 14 个构建 Action 耗时 17.71 秒全部通过）。
2. **自动化测试套件验证**：
   - `HomelandBuilder.Showcase`：6/6 全部通过（`Result={Success}`，Exit Code: 0）。
   - `HomelandBuilder.BuildMode`：7/7 全部通过（`Result={Success}`，Exit Code: 0）。
   - 合计 13 项自动化测试全绿。

---

## 5. 验收建议与后续说明
- 现在可以正常启动 Unreal Editor 并进入 `/HomelandBuilder/Maps/L_HB_Showcase` 关卡。
- 在 Zone A 中进入建造模式，点击构件即可在地皮内正常落地放置，不会再发生任何网络断开或切回大厅的异常情况。
