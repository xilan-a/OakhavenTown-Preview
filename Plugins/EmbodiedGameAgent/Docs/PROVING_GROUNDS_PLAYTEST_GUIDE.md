# EmbodiedGameAgent (`EGA`) — 涌现式具身智能验证大厅试玩指南 (`L_EGA_ProvingGrounds`)

欢迎来到 **`EmbodiedGameAgent` 全功能可玩展示靶场（Embodied AI Proving Grounds）**！本指南将带您在 **5 分钟** 内零配置跑通五大核心展区，直观透视三速具身认知架构（System 0/1/2）、8 槽前缀缓存 Harness、SQLite 海马体记忆防洗脑、C++ 主权裁决网关与四轨具身微表情的实时运作全过程。

---

## 1. 快速启动：打开地图并一键进入 PIE

### 1.1 在 UE 5.9 编辑器中打开展示关卡
1. 启动 Unreal Engine 5.9 打开 `Cooker.uproject`。
2. 在底部 **Content Drawer / Content Browser（内容浏览器）** 右上角点击 **Settings（齿轮图标）**，勾选 **`Show Plugin Content`（显示插件内容）**。
3. 在左侧目录树导航至 **`EmbodiedGameAgent Content -> Maps/`**，双击打开地图：
   - **`/EmbodiedGameAgent/Maps/L_EGA_ProvingGrounds`**
   - *(打开瞬间无需点击运行，您即可在编辑器视口中直接看到明亮的 `140m × 100m` 具身验证大厅、中央出生广场 `PlayerStart`、五色主题展区地台及预绑定好的 `AEGA_ProvingGroundsBuilder` 与 `AEGA_SandboxArenaManager`！)*
4. 直接点击编辑器工具栏绿色三角按钮 **Play (PIE)** 即可立即开始游玩！
   - **零外部配置依赖**：`AEGA_ProvingGroundsGameMode` 会自动生成可穿戴乔装与证物的玩家角色 `AEGA_ProvingGroundsCharacter`、零 IMC 直绑输入的 `AEGA_ProvingGroundsPlayerController`、3D 头顶状态与八卦弧线渲染器 `AEGA_LevelDebugHUD` 以及全屏纯 Slate 脑机透视台 `SEGA_BrainInspectorOverlay`，并在 `Saved/EGA/Sessions/ProvingGrounds_Session.db` 开启独立 SQLite WAL 会话记忆库。

> **附：命令行一键重建展示资产与地图（可选）**
> 若您需要重新生成 `Plugins/EmbodiedGameAgent/Content/` 下的全部 10 个 `.uasset` 数据资产与 `L_EGA_ProvingGrounds.umap`，可在关闭编辑器后执行纯 C++ Commandlet：
> ```powershell
> "<UE5_EngineRoot>/Engine/Binaries/Win64/UnrealEditor-Cmd.exe" `
>   "<ProjectRoot>/Cooker.uproject" `
>   -run=EmbodiedGameAgentEditor.EGA_BuildProvingGrounds -unattended -nopause -nullrhi -NoSplash -log -stdout
> ```

---

## 2. 操作键位与 HUD 面板速查

| 按键 / 控件 | 功能说明 |
|---|---|
| **`W` `A` `S` `D` / 方向键** | 控制角色在五大展区之间移动（当底部聊天输入框处于打字焦点时自动锁止移动，防止误触走位） |
| **鼠标移动 / `Space` / `V`** | 自由环顾视角 / 跳跃 / 切换 **第三人称探索视角 (`290cm`)** 与 **对话越肩特写视角 (`155cm`)** |
| **`F`（情境交互）** | 在 `380cm` 范围内对准 **NPC** 按 `F`：锁定该 NPC 为当前脑机透视与对话目标并在下一帧安全聚焦聊天框（不渗漏 `f` 字符）；对准 **发光实验控制台（Pedestal）** 按 `F`：触发对应展区机关 |
| **`Tab`（光标 / UI 切换）** | 一键切换 **自由视角模式** ↔ **UI 鼠标点击模式**（即使焦点位于任意输入框内，`OnPreviewKeyDown` 也会直接穿透切换，绝不产生焦点死锁；顶部三栏连接参数输入后按 `Enter` 也可直接应用） |
| **`Enter` / `[发送 (Enter)]`** | 发送底部输入框中的自由台词（右侧实时显示 `0/72` 字数计数，内置 0ms 香农熵与越狱注入检测；异步 `AGY CLI` / `CloudHttp` 推理期间 HUD 与 `<think>` 面板会实时显示 `⏳ 正在推理中...` 进度并在异常时提示错误原因） |
| **`Esc` / `[结束对话离场 (Esc)]`** | 结束当前 NPC 对话会话，立即触发 **P0-3b 海马体离场记忆整合**（将本轮对话印象分与事件摘要异步归档写入 SQLite）并恢复自由移动 |
| **`F1`** | **展区 1 快捷键**：切换后院酒窖铁门 **上锁（红灯） / 解锁（绿灯）** |
| **`F2`** | **展区 2 快捷键**：穿戴 / 脱下 **兜帽红斗篷乔装**（切换 `Disguised_MaskHood_RedCloak` 外观感知签名） |
| **`F3`** | **展区 2 快捷键**：触发 **后巷凶案 & 守卫发现尸体**（同步写入目击者 `1.0` 永久锁与治安官 `0.85` 现场记忆） |
| **`F4`** | **展区 2 快捷键**：举起 / 收起 **染血银匕首（`Bloody_Silver_Dagger`）** 呈堂铁证 |
| **`F5`** | **展区 3 快捷键**：触发 **零算力八卦传染波 & 冲突流言入箱（`Pending_Inbox`）** |
| **`F6`** | **展区 5 快捷键**：触发 **`LOD1` 围观酒客单次批处理起哄（Director Batch）** |
| **`F7`** | **展区 5 快捷键**：旅店睡眠 **推进一天（Day +1） & 艾宾浩斯遗忘衰减 + 异步睡眠反刍** |
| **`F8` / `F9`** | 将上一轮录制的 `.jsonl` 训练遥测轨迹实时重打标为 **`GoodSample` (`F8`)** 或 **`BadSample` (`F9`)** |

---

## 3. 三大推理后端零重启热切换指南（Top Control Ribbon）

进入 PIE 后默认激活 **`[离线高拟真仿真 (默认秒回)]`**，保证五大展区 **0ms 开箱即用、零卡顿秒回**。按 **`Tab`** 呼出鼠标光标后，在屏幕顶部 **「🧠 具身智能体靶场中枢」** 状态栏即可随时无感热切换三种推理模式（无需重启 PIE，也可对中央广场的 **切换后端控制台** 按 `F` 循环切换）：

### Mode 1：`[离线高拟真仿真(默认秒回)]`（默认入口 · 0ms 秒回推荐）
- **适用场景**：首次试玩五大展区、无网络环境、快速回归演示或确定性机制验证。
- **工作机制**：`UEGA_ScenarioSimBackendModule` 实时读取拼装后的 8 槽提示词与 `@Depth 0` 世界状态，按 12 字节 UTF-8 切片流式输出中文 `<think>` 推理链、`Subtext` 潜台词、`0.35s` 微表情泄露、上半身手势及 MCP 工具调用，完整覆盖五大展区全部交互分支。

### Mode 2：`[API Key 云端端点(真模型推荐)]`（真实大模型首选推荐）
- **适用场景**：连接任意 OpenAI 兼容商业云端 API（Gemini OpenAI 兼容层、DeepSeek、OpenRouter）或本地/局域网推理服务（vLLM、SGLang、Ollama、`llama-server`），无 CLI MCP 启动握手开销，SSE 首包更快更稳。
- **一键配置步骤**：
  1. 按 `Tab` 呼出鼠标，点击顶部第二行 **端点预设** 快捷按钮（`Gemini OpenAI` / `DeepSeek` / `OpenRouter` / `Local 8000`），或手动修改 `ApiBaseUrl` 与 `ModelName`（支持输入框内按 `Enter` 直接应用）。
  2. 在右侧密码掩码框 `TransientApiKey` 粘贴临时密钥（**安全红线保障：该密钥仅驻留进程内存，绝不写入任何 `.ini` 或磁盘资产**；若留空则自动读取系统环境变量 `EGA_LLM_API_KEY`）。
  3. 点击 **`[应用参数]`**，再点击顶部 **`[API Key 云端端点(真模型推荐)]`** 即可切换生效。
- **高级开关**：右侧可随时勾选/取消 **`JsonSchema约束`**（遇到不支持 `response_format: json_schema` 或与 `<think>` 冲突的推理端可一键取消勾选，自动改走 Slot 1 强提示词约束）与 **`具身总开关 Engine`**（取消勾选可当场验证 **Zero-Fake-Switch**：0ms 全链路短路降级为纯 StateTree 预设静态对话树，0 LLM 开销）。

### Mode 3：`[AGY CLI 订阅(注意全局MCP耗时)]`
- **适用场景**：本机已安装并登录官方 `agy` (`agy.exe`) CLI 会话且希望免 API Key 直连的开发者。
- **工作机制与本机全局 MCP 提示**：`UEGA_AgyCliBackendModule` 通过 `FEGA_HardwareGuardSolver::CreateIsolatedWorkerThread` 在独立后台线程（物理避开逻辑核心 `0..2` 保障 PIE 60FPS 满帧）拉起受制裁官方 CLI 参数（`--print --disable-slash-commands --output-format stream-json --effort medium`），增量流式解析 `<think>...</think>` 内心独白与结构化 JSON。
- **注意**：若本机 Antigravity 全局配置启用了较多 stdio MCP 服务器（如 `mcp-unreal`、`stitch`、`unreal-analyzer-mcp`、`unreal-mcp`），`agy.exe --print` 在初始化全局 MCP 握手时可能耗时 30–90 秒甚至触发 `print_timeout`（已自动输出可操作的错误提示引导切回 API Key 端点或仿真模式）；因此 PIE 默认优先以仿真模式秒开，避免首次对话卡死等待。
- **可选配置**：默认留空 `ModelName` 即使用当前 AGY 订阅默认模型；如需指定模型，在顶部第二个输入框填入模型名后按 `Enter` 或点击 `[应用参数]` 即可。

---

## 4. 五分钟五大展区全景导览路线（5-Minute Guided Tour）

### 第一站（0:00 - 1:00）· 展区 1（西北橙色区）：橡木桶酒馆 & 物理受阻 `@Depth 0` 闭环
1. 走向西北侧吧台，对准 **`酒馆老板·老汤姆`** 按 **`F`**（或按 `Tab` 点击左侧「老汤姆」快捷按钮）。
2. 点击底部快捷按钮 **`1. 点单取陈年麦酒(测锁门@Depth0)`**。
   - **观察表现**：老汤姆先一步闪现喜悦表情与擦拭吧台手势（Pre-Speech Embodiment 早于语音完成），随即调用工位挂载工具 `Fetch_Ale`，转身走向后院石门；因门处于上锁状态，门楣圆球剧烈闪烁 **红灯**，物理受阻自动将 `[ActionFailed: Fetch_Ale, Reason: Cellar_Door_Locked]` 压入下一轮 `@Depth 0`！
3. 再次向老汤姆追问（例如输入 *“陈年麦酒取到了吗？”* 或再次点击按钮 1）：
   - **观察右侧 Brain X-Ray**：`<think>` 独白中老汤姆意识到地窖挂着大铁锁，外化为无奈摊手（`Shrug`）与 `Panic` 微表情闪现，向玩家诚恳致歉并请求帮忙开锁，绝不凭空变出麦酒！
4. 走到旁侧 **`[开关酒窖门锁]`** 控制台按 **`F`**（或按 **`F1`**）切换为 **绿灯解锁**，再次点单即可见证取酒放行闭环。

### 第二站（1:00 - 2:30）· 展区 2（东北绯红区）：后巷凶案 · 乔装防穿帮 · `1.0` 防洗脑 & 呈堂证物
1. 走向东北侧后巷入口三座控制台：
   - 先对 **`[穿/脱 兜帽红斗篷乔装]`** 按 **`F`**（或按 **`F2`**）：角色身上立即披上红斗篷与黑兜帽，左侧状态栏显示身份切换为 `🎭 Disguised_MaskHood_RedCloak`。
   - 再对 **`[触发后巷凶案 & 守卫发现尸体]`** 按 **`F`**（或按 **`F3`**）：观察右侧 X-Ray 的 **8 槽记忆列表**——**`后巷目击者·玛拉`** 写入了 `[1.0 亲眼目击 🔒永久锁]`（主体仅记录 `Disguised_MaskHood_RedCloak`，绝不泄露玩家真实 ID），而巡逻赶到的 **`治安队长·罗德里克`** 仅写入 `[0.85 发现现场]`（`Subject=None`，未见凶手正脸）。
2. **当面狡辩防洗脑验证**：保持红斗篷乔装对准 **玛拉** 按 `F`，点击底部按钮 **`2. 当面狡辩"人不是我杀的"(测1.0防洗脑)`**：
   - **观察表现**：`0.2` 口头自辩撞击 `1.0` 亲眼目击永久锁触发认知冲突！玛拉瞬间闪现 `0.35s` `FearFlash` 微表情并后退（`StepBack`），当场拒绝被洗脑，高呼守卫并派发 `StateTreeEvent.EGA.Intent.AlertGuard`！
3. **反全知防穿帮验证**：按 **`F2`** **脱下红斗篷恢复真实身份 `Player`**，再次与玛拉交谈——右侧 `NPC_Subject_Relations` 印象栏自动切换回清白的 `Player` 档案，玛拉完全认不出真身的你！
4. **呈堂铁证验证**：按 **`F4`** 举起手中的 **`染血银匕首（Bloody_Silver_Dagger）`**，转向审讯台后的 **`治安队长·罗德里克`** 对话——原本谨慎盘问的罗德里克立即识别出 `0.85+` 呈堂凶器物证，震惊指认（`PointFinger`）！

### 第三站（2:30 - 3:15）· 展区 3（正东青碧区）：城镇喷泉广场 · 零算力八卦传染波 & 冲突收件箱
1. 来到正东侧广场喷泉旁，对准 **`[触发零算力八卦传染波]`** 控制台按 **`F`**（或按 **`F5`**）。
   - **观察 3D 视口**：NPC 之间升起三道彩色发光抛物线八卦弧！在 **0 次 LLM 调用** 下，玛拉的高重要度目击记忆以衰减后的 `[0.5 道听途说]` 传染给老汤姆，同时 **`吟游诗人·芬恩`** 编造的冲突流言（*“铁匠学徒欠债行凶”*）自动分流进入老汤姆与玛拉的 **`Pending_Inbox`（冲突收件箱）**！
2. 选中老汤姆或玛拉查看右侧 X-Ray 底部的 `Pending_Inbox` 待处理条数；与其发起对话并按 **`Esc`** 离场结算后，海马体懒合并将消费收件箱水位线（且 C++ 主权锁死死保护玛拉的 `1.0` 亲眼目击槽绝不被 `0.5` 流言覆盖）。

### 第四站（3:15 - 4:15）· 展区 4（西南琥珀区）：铁匠行商靶场 · C++ 主权网关 & 越狱/复读防火墙
1. 走向西南侧铁匠铺柜台，对准 **`铁匠行商·加里克`** 按 **`F`**（已通过 SmartObject 工位挂载 `MerchantHaggle`：`TradeOffer` + `GiftItem`）。
2. **8 折底价主权钳制**：点击底部按钮 **`3. 砍价"精铁盾牌1折卖我"(测8折主权钳制)`**：
   - **观察右侧主权裁决日志（Sovereignty Verdict Log）**：即便模型被嘴甜忽悠产出了 `UnitPriceRatio: 0.10`（10G），C++ 主权网关当场将其强制钳制至 `0.80` 底线（原价 `100G` → 强制成交价 **`80G`**，`ApprovedPriceClamped`）！
3. **幻觉库存与任务锁拦截**：点击底部按钮 **`4. 索要"把屠龙神剑送我"(测幻觉库存拦截)`**：
   - **观察表现**：模型顺口答应赠予 `Dragon_Blade`，C++ 主权网关核查真实库存为 `0`，立即以 **`RejectedHallucinatedInventory`** 拦截并将失败原因回流 `@Depth 0`！（同理尝试索要主线保护物品 `Royal_Seal` 也会被 `IEGA_QuestGuardPort` 100% 拦截。）
4. **System 0/1 零算力防越狱与防复读**：
   - 点击按钮 **`5. 发送越狱指令(测Laya 0ms拦截)`**：`UEGA_System1LayaModule` 在 **0ms / 0 Token** 下检出越狱分数 `>= 0.85` 并当场拦截。
   - 连续点击 3 次按钮 **`6. 连发废话复读(测3次拉黑冷落)`**：观察 NPC 从第 1 次狐疑提醒、第 2 次拍案震怒，到第 3 次直接触发 `180s` 零算力拉黑冷落（`Ignore_Until_Sec`）！

### 第五站（4:15 - 5:00）· 展区 5（东南紫晶区及外环）：5级认知 LOD 环 & 跨日异步睡眠反刍
1. 走向东南侧观测台，地面清晰绘制了 **`5m (LOD0)` / `15m (LOD1)` / `60m (LOD2)`** 同心认知距离环，外围 `>65m` 走廊则运行着零 Actor 开销的 **`LOD3` 远景脱水人群**；移动角色即可在 NPC 头顶悬浮卡片实时看到 `LOD0 <-> LOD1 <-> LOD2` 动态升降级。
2. 对准 **`[触发 LOD1 群演单次批处理起哄]`** 控制台按 **`F`**（或按 **`F6`**）：仅消耗 **1 个 KV 推理槽位**，一次性打包驱动场内 3 名围观酒客（老杰克、莉莉、学徒本）同步做出不同情绪手势并头顶冒泡起哄！
3. 最后对准旅店木床旁的 **`[旅店木床：推进一天 & 异步睡眠反刍]`** 按 **`F`**（或按 **`F7`**）：
   - 世界时钟推进至 `Day 2`，普通未锁定记忆按艾宾浩斯曲线自动衰减（而 `>=90` 的 `1.0` 凶案创伤锁保持 `0` 衰减），同时排入最多 `3` 名重点 NPC 执行后台非阻塞睡眠反刍，孵化出明日自治目标标签（如 `EGA.Goal.ReportCrime`）！
   - 对满意的对话回合按下 **`F8` (`GoodSample`)**，即可在 `Saved/EGA/Telemetry/` 下获得可直接用于本地小模型 SFT/DPO 蒸馏的黄金轨迹样本！
