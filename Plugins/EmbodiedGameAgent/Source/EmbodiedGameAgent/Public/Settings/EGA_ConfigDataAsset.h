// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Types/EGA_CoreTypes.h"
#include "EGA_ConfigDataAsset.generated.h"

/**
 * System 1 (`Laya` / Fast Decision Classifier) runtime dispatch mode.
 */
UENUM(BlueprintType)
enum class EEGA_System1BackendMode : uint8
{
	AutoColabOrLocalRule	UMETA(DisplayName = "Auto (Colab HTTP -> Local Heuristic Fallback)"),
	ColabRemoteHttp			UMETA(DisplayName = "Colab Remote HTTP Classifier"),
	LocalHeuristicRule		UMETA(DisplayName = "Local Heuristic Rule (<1ms)"),
	LocalNNEOnnxReserved	UMETA(DisplayName = "Local NNE ONNX Runtime (Reserved)")
};

/**
 * 01. 核心总开关、硬件商业分发档位、KV 并发槽与渲染显存/线程物理隔离配置
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_CoreAndTierFeatureConfig
{
	GENERATED_BODY()

	/** 涌现式深层记忆与具身 Agent 引擎总开关（关闭时全链路 0ms 短路降级为纯 StateTree + IEGA_QuestGuardPort 预设对话树） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "01_CoreAndTier")
	bool bEnableEmergentAgentEngine = true;

	/** 是否对后台推理/TTS 工作线程设置 CPU 亲和性掩码，物理避开 GameThread / RenderThread / RHIThread */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "01_CoreAndTier", meta = (EditCondition = "bEnableEmergentAgentEngine"))
	bool bIsolateWorkerThreadAffinity = true;

	/** 当前激活的推理硬件/商业分发档位（默认 Tier3_CloudEndpoint 供第一阶段零样本验证与 BYOK 使用） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "01_CoreAndTier", meta = (EditCondition = "bEnableEmergentAgentEngine"))
	EEGA_HardwareTier ActiveTier = EEGA_HardwareTier::Tier3_CloudEndpoint;

	/** 全游戏唯一推理池允许分配的最大并发 KV Cache / 请求槽位数（硬上限 1..8，默认 3） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "01_CoreAndTier", meta = (EditCondition = "bEnableEmergentAgentEngine", ClampMin = "1", ClampMax = "8"))
	int32 MaxConcurrentKVSlots = 3;

	/** 为 UE5 纹流池、Nanite 与 Lumen 强制预留的最低显存安全垫（MB，默认 1536MB） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "01_CoreAndTier", meta = (EditCondition = "bEnableEmergentAgentEngine", ClampMin = "256", ClampMax = "16384"))
	int32 MinVRAMHeadroomMB = 1536;
};

/**
 * 02. 符号化感官输入、按需多模态唤醒与防刷屏/防注入/防复读安全门禁配置
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_SensoryAndAntiAbuseFeatureConfig
{
	GENERATED_BODY()

	/** 是否启用 UAIPerception -> FEGA_PhysicalEventAtom 符号化感官转写（占比 95% 零渲染开销） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_SensoryAndAntiAbuse")
	bool bEnableSymbolicPerception = true;

	/** 是否允许按键原生麦克风音频流直通模型音频编码器 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_SensoryAndAntiAbuse")
	bool bEnableMultimodalAudioInput = true;

	/** 是否允许离散检视事件触发 384x384 单帧低清视觉快照 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_SensoryAndAntiAbuse")
	bool bEnableOnDemandVisionSnapshot = true;

	/** 是否启用 0ms 玩家输入字数截断、单字符重复率与香农字符熵防刷屏/防注入门禁 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_SensoryAndAntiAbuse")
	bool bEnableInputEntropyAndLengthGate = true;

	/** 玩家单轮对话输入允许的最大字符数（默认 72） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_SensoryAndAntiAbuse", meta = (ClampMin = "16", ClampMax = "256"))
	int32 MaxPlayerInputChars = 72;

	/** 触发低熵刷屏拦截的单字符最大占比阈值（默认 0.50） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_SensoryAndAntiAbuse", meta = (EditCondition = "bEnableInputEntropyAndLengthGate", ClampMin = "0.1", ClampMax = "1.0"))
	float MaxSingleCharRepeatRatio = 0.5f;

	/** 触发乱码/复读刷屏拦截的最低香农字符熵阈值（Bits，默认 1.2） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_SensoryAndAntiAbuse", meta = (EditCondition = "bEnableInputEntropyAndLengthGate", ClampMin = "0.0", ClampMax = "5.0"))
	float MinShannonEntropyBits = 1.2f;

	/** System 1 快思考安全门禁判定提示词越狱/出戏胡话的概率拦截阈值（默认 0.85） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_SensoryAndAntiAbuse", meta = (ClampMin = "0.1", ClampMax = "1.0"))
	float System1JailbreakThreshold = 0.85f;

	/** 是否启用 System 1 快思考分类与直觉抢跑门禁（独立于 System 0 字符熵截断开关） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_SensoryAndAntiAbuse")
	bool bEnableSystem1Classifier = true;

	/** System 1 推理后端模式（默认 AutoColabOrLocalRule：优先远端 Colab HTTP，异常自动降级本地启发式规则） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_SensoryAndAntiAbuse", meta = (EditCondition = "bEnableSystem1Classifier"))
	EEGA_System1BackendMode System1BackendMode = EEGA_System1BackendMode::AutoColabOrLocalRule;

	/** 可选的 System 1 独立端点 URL 覆盖（留空时自动剥离 CloudEndpoint.ApiBaseUrl 末尾 /v1 派生为 /system1/evaluate） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_SensoryAndAntiAbuse", meta = (EditCondition = "bEnableSystem1Classifier"))
	FString System1EndpointUrlOverride;

	/** System 1 远端 HTTP 分类请求硬超时毫秒数（默认 2500ms 以适配跨区 Colab 公网 RTT，超时自动降级本地启发式规则） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_SensoryAndAntiAbuse", meta = (EditCondition = "bEnableSystem1Classifier", ClampMin = "50.0", ClampMax = "10000.0", Units = "ms"))
	float System1HttpTimeoutMs = 2500.0f;

	/** 是否允许 System 1 在 System 2 首字吐字前（Pre-TTFT）先行触发投机微表情与起手式抢跑 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_SensoryAndAntiAbuse", meta = (EditCondition = "bEnableSystem1Classifier"))
	bool bEnablePreTTFTReflexEmbodiment = true;

	/** 是否允许依据 System 1 识别的 SkillIntentTag 动态热挂载 Slot 4 渐进式技能资产 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_SensoryAndAntiAbuse", meta = (EditCondition = "bEnableSystem1Classifier"))
	bool bEnableSystem1DynamicSkillMount = true;

	/** 高级开关：是否允许 Gate 0 放行后并行派发 System 1 与 System 2（默认关闭以保证严密前置门禁与 Slot 4 热挂载） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_SensoryAndAntiAbuse", meta = (EditCondition = "bEnableSystem1Classifier"))
	bool bAllowSpeculativeParallelDispatch = false;

	/** 触发零算力剥夺对话权并进入 State_IgnorePlayer 的恶意重复次数阈值（默认第 3 次） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_SensoryAndAntiAbuse", meta = (ClampMin = "1", ClampMax = "10"))
	int32 RepeatIgnoreCount = 3;

	/** 恶意复读触发拉黑冷却后的拒绝交谈持续秒数（默认 180 秒） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_SensoryAndAntiAbuse", meta = (ClampMin = "1.0", ClampMax = "3600.0", Units = "s"))
	float IgnoreCooldownSeconds = 180.0f;
};

/**
 * 03. SillyTavern 式 Harness 拼装、权限掩码世界书、渐进式 Skill 与遥测/调试端口配置
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_HarnessAndLorebookFeatureConfig
{
	GENERATED_BODY()

	/** 是否启用四层动态角色卡拼装（关闭时仅注入第一层静态底色人设） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_HarnessAndLorebook")
	bool bEnableDynamicCharacterCard = true;

	/** 是否启用绿灯关键词 + 蓝灯区域 + EGA.Knowledge 权限掩码防穿帮世界书检索 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_HarnessAndLorebook")
	bool bEnablePermissionMaskedLorebook = true;

	/** 是否启用渐进式披露 Skill 动态挂载（System 1 / SmartObject 槽位热插拔） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_HarnessAndLorebook")
	bool bEnableProgressiveSkillMounting = true;

	/** 是否启用训练轨迹遥测录制器（将完整交互与好坏样本打标落盘为 .jsonl） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_HarnessAndLorebook")
	bool bEnableTelemetryJsonlLogger = true;

	/** 是否在编辑器 PIE 开发期开启本地 HTTP/SSE MCP 调试映射端口（默认必须关闭！） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_HarnessAndLorebook")
	bool bEnablePIEDebugMCPHttpPort = false;

	/** 短期滑动对话历史保留的有效轮数上限（默认 4 轮） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_HarnessAndLorebook", meta = (ClampMin = "1", ClampMax = "16"))
	int32 MaxSlidingContextTurns = 4;

	/** 单次推理允许同时向模型暴露的高层 MCP 工具数硬上限（默认且不超 8 个） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_HarnessAndLorebook", meta = (ClampMin = "1", ClampMax = "8"))
	int32 MaxActiveMCPTools = 8;

	/** 进入对话瞬间采集周围重要实体与呈堂证物的感知快照半径（厘米，默认 1500cm = 15m） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_HarnessAndLorebook", meta = (ClampMin = "100.0", ClampMax = "10000.0", Units = "cm"))
	float LocalSurroundingsRadiusCm = 1500.0f;

	/** PIE 调试 MCP 映射端口号（默认 18080，严格避开 VibeUE 占用的 8000 端口） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_HarnessAndLorebook", meta = (EditCondition = "bEnablePIEDebugMCPHttpPort", ClampMin = "1024", ClampMax = "65535"))
	int32 PIEDebugMCPPort = 18080;
};

/**
 * 04. SQLite 会话工作记忆库、定长 8 槽位衰减、溯源防洗脑与零算力八卦传染配置
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_MemoryAndGossipFeatureConfig
{
	GENERATED_BODY()

	/** 是否启用 SQLite WAL 会话工作记忆库读写（关闭时退化为无持久跨轮记忆模式） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_MemoryAndGossip")
	bool bEnableSQLiteWorkingMemory = true;

	/** 是否启用 NPC 偶遇时的零算力八卦复制与冲突收件箱分流 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_MemoryAndGossip", meta = (EditCondition = "bEnableSQLiteWorkingMemory"))
	bool bEnableZeroComputeGossip = true;

	/** 是否启用按需唤醒海马体执行 Pending_Inbox 懒合并覆盖升级（OVERWRITE / LIE_DETECTED） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_MemoryAndGossip", meta = (EditCondition = "bEnableSQLiteWorkingMemory"))
	bool bEnableLazyMemoryConsolidation = true;

	/** 是否启用跨日/睡眠异步反刍孵化次日 Tomorrow_Autonomous_Goal */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_MemoryAndGossip", meta = (EditCondition = "bEnableSQLiteWorkingMemory"))
	bool bEnableSleepRumination = true;

	/** 每名 NPC 的核心事件记忆槽位硬上限（TDD §6.2 锁定默认 8 槽位） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_MemoryAndGossip", meta = (ClampMin = "1", ClampMax = "8"))
	int32 MaxEpisodicSlotsPerNPC = 8;

	/** 触发永久核心记忆锁（每日衰减率强制归零）的初始重要度阈值（默认 90.0） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_MemoryAndGossip", meta = (ClampMin = "50.0", ClampMax = "100.0"))
	float PermanentLockImportance = 90.0f;

	/** 普通事件记忆跨过每个游戏日的艾宾浩斯留存分衰减系数（默认 5.0） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_MemoryAndGossip", meta = (ClampMin = "0.0", ClampMax = "50.0"))
	float DailyDecayRate = 5.0f;

	/** 留存分低于该阈值时自动清空槽位释放空间（默认 15.0） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_MemoryAndGossip", meta = (ClampMin = "0.0", ClampMax = "90.0"))
	float RetentionPurgeThreshold = 15.0f;

	/** 允许参与后台 NPC 偶遇八卦传播的最低记忆重要度阈值（默认 60.0） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_MemoryAndGossip", meta = (ClampMin = "0.0", ClampMax = "100.0"))
	float GossipMinImportance = 60.0f;

	/** 单次跨日/睡眠反刍队列最多挑选的重点 NPC 数量上限（默认 3 名） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_MemoryAndGossip", meta = (ClampMin = "1", ClampMax = "8"))
	int32 MaxSleepRuminationNPCs = 3;
};

/**
 * 05. 同进程内存级 MCP 路由与引擎主权数值裁决网关配置
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_MCPAndSovereigntyFeatureConfig
{
	GENERATED_BODY()

	/** 是否启用同进程零拷贝 MCP 工具调用路由（关闭时忽略模型产出的 McpToolCall） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_MCPAndSovereignty")
	bool bEnableInMemoryMCPRouter = true;

	/** 是否启用 C++ 主权裁决网关（核查真实库存与价格底线，仅限受控内部测试可关闭） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_MCPAndSovereignty")
	bool bEnableSovereigntyGate = true;

	/** 是否强制拦截任何涉及主线保护关键物品的销毁或异常转移 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_MCPAndSovereignty", meta = (EditCondition = "bEnableSovereigntyGate"))
	bool bEnforceQuestItemProtection = true;

	/** 讨价还价允许的最低成交折扣底线比例（默认 0.80 = 最低 8 折，严防话术骗空商店） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_MCPAndSovereignty", meta = (EditCondition = "bEnableSovereigntyGate", ClampMin = "0.1", ClampMax = "1.0"))
	float MinTradePriceFloorRatio = 0.80f;

	/** 单次赠送意图允许交付的物品堆叠数量硬上限（默认 10） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_MCPAndSovereignty", meta = (EditCondition = "bEnableSovereigntyGate", ClampMin = "1", ClampMax = "999"))
	int32 MaxSingleGiftQuantity = 10;
};

/**
 * 06. MetaHuman 四轨具身驱动与五级认知 LOD 调度距离/频率配置
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_EmbodimentAndLODFeatureConfig
{
	GENERATED_BODY()

	/** 第一轨：是否启用按标点切片的流式语音合成（Streaming Chunked TTS） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "06_EmbodimentAndLOD")
	bool bEnableStreamingChunkedTTS = true;

	/** 第二轨：是否启用下半张脸 60FPS 实时音频口型驱动（Audio-to-Viseme） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "06_EmbodimentAndLOD")
	bool bEnableAudioToVisemeLipSync = true;

	/** 第三轨：是否启用上半张脸微表情泄露闪现与程序化眼神注视 IK */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "06_EmbodimentAndLOD")
	bool bEnableUpperFaceMicroExpression = true;

	/** 第四轨：是否启用基于 Chooser Table 的上半身情境手势分层混合 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "06_EmbodimentAndLOD")
	bool bEnableChooserGestureBlend = true;

	/** 是否启用 LOD 1 近场围观群演单次打包批处理（Director Batch，节省 75% 请求开销） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "06_EmbodimentAndLOD")
	bool bEnableDirectorBatchLOD1 = true;

	/** 心口不一潜意识微表情（LeakEmotion）过渡至主表情前的闪现时长（默认 0.35 秒） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "06_EmbodimentAndLOD", meta = (ClampMin = "0.05", ClampMax = "2.0", Units = "s"))
	float LeakEmotionDurationSeconds = 0.35f;

	/** LOD 0（聚光灯满血交互焦点）最大判定距离（厘米，默认 500cm = 5m） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "06_EmbodimentAndLOD", meta = (ClampMin = "100.0", ClampMax = "5000.0", Units = "cm"))
	float LOD0MaxDistanceCm = 500.0f;

	/** LOD 1（近场围观/随行同伴）最大判定距离（厘米，默认 1500cm = 15m） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "06_EmbodimentAndLOD", meta = (ClampMin = "200.0", ClampMax = "10000.0", Units = "cm"))
	float LOD1MaxDistanceCm = 1500.0f;

	/** LOD 2（中景可见零算力生态）最大判定距离（厘米，默认 6000cm = 60m） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "06_EmbodimentAndLOD", meta = (ClampMin = "500.0", ClampMax = "50000.0", Units = "cm"))
	float LOD2MaxDistanceCm = 6000.0f;

	/** LOD 1 群演调度更新周期（秒，默认 0.15s） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "06_EmbodimentAndLOD", meta = (ClampMin = "0.016", ClampMax = "2.0", Units = "s"))
	float LOD1TickInterval = 0.15f;

	/** LOD 2 中景背景市民更新周期（秒，默认 0.75s） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "06_EmbodimentAndLOD", meta = (ClampMin = "0.05", ClampMax = "5.0", Units = "s"))
	float LOD2TickInterval = 0.75f;
};

/**
 * 07. Tier 3 云端 / Colab 31B / BYOK OpenAI 兼容接口配置（严禁存储明文 API Key！）
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_CloudEndpointFeatureConfig
{
	GENERATED_BODY()

	/** 是否为云端请求注入虚构奇幻世界角色扮演免责声明包装，防止正常中世纪战斗/悬赏台词误触安全拦截 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "07_CloudEndpoint")
	bool bEnableFictionalRoleplayFraming = true;

	/** 是否在云端 HTTP 请求中附带 OpenAI Structured Outputs (response_format: json_schema) 约束（遇到不支持或与 <think> 冲突的后端可关闭并改走 Slot 1 提示词约束） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "07_CloudEndpoint")
	bool bUseStructuredOutputsJsonSchema = true;

	/** 是否允许无 API Key 访问非本机隧道或局域网推理端点（默认 true，直通 Colab cloudflared / ngrok 免鉴权试用隧道） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "07_CloudEndpoint")
	bool bAllowEmptyApiKey = true;

	/** 当目标 URL 包含 ngrok 时是否自动注入 ngrok-skip-browser-warning: true 请求头以绕过拦截页（默认 true） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "07_CloudEndpoint")
	bool bInjectNgrokSkipWarningHeader = true;

	/** OpenAI 兼容推理接口 Base URL（如 Colab 试玩端、本地副机 Ollama/vLLM 或商业云端端点，留空时回退离线模拟器） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "07_CloudEndpoint")
	FString ApiBaseUrl = TEXT("");

	/** 请求的目标模型标识符（2026-11 默认主力开源 MoE 模型 Qwen/Qwen3.6-35B-A3B，支持 vLLM --served-model-name 跨显卡档位零配置兼容） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "07_CloudEndpoint")
	FString ModelName = TEXT("Qwen/Qwen3.6-35B-A3B");

	/** 读取 API Key 的操作系统环境变量名（安全红线：严禁在此填写明文密钥本身！默认 "EGA_LLM_API_KEY"） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "07_CloudEndpoint")
	FString ApiKeyEnvVarName = TEXT("EGA_LLM_API_KEY");

	/** 网络流式请求超时降级保护秒数（默认 45.0 秒，容纳 Colab 隧道首轮预填充与思考链生成） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "07_CloudEndpoint", meta = (ClampMin = "1.0", ClampMax = "180.0", Units = "s"))
	float RequestTimeoutSeconds = 45.0f;

	/** 台前外化表演模式（Actor）采样温度（默认 0.7） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "07_CloudEndpoint", meta = (ClampMin = "0.0", ClampMax = "2.0"))
	float ActorTemperature = 0.7f;

	/** 幕后海马体记忆消化模式（Memory Consolidation）采样温度（默认 0.1） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "07_CloudEndpoint", meta = (ClampMin = "0.0", ClampMax = "2.0"))
	float MemoryTemperature = 0.1f;

	/** 系统 2 单次生成的最大 Completion Token 数（默认 2048，兼顾思考链 <think> 与完整结构化 JSON 输出） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "07_CloudEndpoint", meta = (ClampMin = "64", ClampMax = "16384"))
	int32 MaxCompletionTokens = 2048;

	/** 是否优先使用本机 Antigravity CLI (`agy.exe`) 订阅后端（隔离项目 + 自动清理临时会话；启用时优先生效于 ApiBaseUrl） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "07_CloudEndpoint|AgyCLI")
	bool bPreferLocalAgyCliBackend = false;

	/** `agy.exe` 隔离项目标识（传给 `--project`，防止临时 NPC 推理污染主项目会话列表） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "07_CloudEndpoint|AgyCLI", meta = (EditCondition = "bPreferLocalAgyCliBackend"))
	FString AgyCliIsolatedProjectId = TEXT("EGA_Ephemeral_Runtime");

	/** `agy.exe` 推理思考强度（`low` / `medium` / `high`，实时小镇 NPC 建议 `low` 以降低延迟） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "07_CloudEndpoint|AgyCLI", meta = (EditCondition = "bPreferLocalAgyCliBackend"))
	FString AgyCliEffortLevel = TEXT("low");

	/** `agy.exe` 可选 `--model` 覆盖名（留空则沿用本机 agy CLI 订阅默认模型） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "07_CloudEndpoint|AgyCLI", meta = (EditCondition = "bPreferLocalAgyCliBackend"))
	FString AgyCliOptionalModel;

	/** 每次 `agy.exe` 推理回合结束后是否自动清理临时会话（优先官方 DeleteConversation API，离线自动安全清理 UUID 文件并记台账） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "07_CloudEndpoint|AgyCLI", meta = (EditCondition = "bPreferLocalAgyCliBackend"))
	bool bAgyCliAutoCleanupEphemeralConversations = true;

	/** 是否使用常驻 `agy.exe acp --stdio` 多会话守护进程（开启后仅首次预热，后续每次 NPC 推理开独立 Session 仅约 22ms，零冷启动且自动拒绝工具/MCP调用） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "07_CloudEndpoint|AgyCLI", meta = (EditCondition = "bPreferLocalAgyCliBackend"))
	bool bUsePersistentAgyAcpServer = true;

	/** 常驻 ACP 后端使用的隔离 `--app-data-dir` 目录名（位于 `~/.gemini/` 下，与主 CLI 的 `antigravity-cli` 物理隔离，同时自动复用本机登录态） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "07_CloudEndpoint|AgyCLI", meta = (EditCondition = "bPreferLocalAgyCliBackend && bUsePersistentAgyAcpServer"))
	FString AgyAcpIsolatedAppDataDirName = TEXT("antigravity-ega-ephemeral");
};

/**
 * EmbodiedGameAgent 七大分域全局功能开关与调节参数总结构体（由 UEGA_DeveloperSettings 与 UEGA_ConfigDataAsset 共享）
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_FeatureConfig
{
	GENERATED_BODY()

	/** 01. 核心总开关、硬件分发档位与显存/线程隔离 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "01_CoreAndTier")
	FEGA_CoreAndTierFeatureConfig CoreAndTier;

	/** 02. 符号化感官输入、按需多模态与防滥用安全门禁 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_SensoryAndAntiAbuse")
	FEGA_SensoryAndAntiAbuseFeatureConfig SensoryAndAntiAbuse;

	/** 03. Harness 拼装、权限掩码世界书、Skill 与遥测录制 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_HarnessAndLorebook")
	FEGA_HarnessAndLorebookFeatureConfig HarnessAndLorebook;

	/** 04. SQLite 会话工作记忆、衰减与零算力八卦传染 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_MemoryAndGossip")
	FEGA_MemoryAndGossipFeatureConfig MemoryAndGossip;

	/** 05. 内存级 MCP 路由与引擎主权裁决网关 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_MCPAndSovereignty")
	FEGA_MCPAndSovereigntyFeatureConfig MCPAndSovereignty;

	/** 06. 四轨具身驱动与五级认知 LOD 调度 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "06_EmbodimentAndLOD")
	FEGA_EmbodimentAndLODFeatureConfig EmbodimentAndLOD;

	/** 07. 云端 / BYOK 端点与温度配置（零明文密钥） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "07_CloudEndpoint")
	FEGA_CloudEndpointFeatureConfig CloudEndpoint;

	/** 08. 高频小镇自驱动反思、真实多轮 NPC 互聊、注意力动态配额与实时 PIE 观测开关 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "08_AutonomousWorld")
	bool bEnableAutonomousReflectionLoop = true;

	/** 周期反思与重规划的游戏分钟间隔（默认 20 游戏分钟，对应 15~30 游戏分钟蓝图决策） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "08_AutonomousWorld", meta = (EditCondition = "bEnableAutonomousReflectionLoop", ClampMin = "5.0", ClampMax = "120.0"))
	float AutonomousReflectionIntervalGameMinutes = 20.0f;

	/** 现实秒数保底反思节拍（用于快速 PIE 验证小镇自主涌现，默认 18s + 错峰抖动） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "08_AutonomousWorld", meta = (EditCondition = "bEnableAutonomousReflectionLoop", ClampMin = "3.0", ClampMax = "300.0", Units = "s"))
	float AutonomousReflectionRealSeconds = 18.0f;

	/** 错峰错帧随机抖动上限（秒，防止多名 NPC 同帧扎堆触发反思） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "08_AutonomousWorld", meta = (EditCondition = "bEnableAutonomousReflectionLoop", ClampMin = "0.0", ClampMax = "30.0", Units = "s"))
	float ReflectionStaggerJitterSeconds = 4.0f;

	/** 是否启用真实 2~6 轮 NPC-to-NPC 多轮互聊协调器（带收敛字段与防客套复读护栏） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "08_AutonomousWorld")
	bool bEnableMultiTurnNPCDialogue = true;

	/** NPC 间互聊单次会话允许的最大轮数上限（默认 4，范围 2..6） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "08_AutonomousWorld", meta = (EditCondition = "bEnableMultiTurnNPCDialogue", ClampMin = "2", ClampMax = "6"))
	int32 MaxNPCDialogueTurns = 4;

	/** 同一对 NPC 之间触发真实多轮互聊后的共享冷却秒数（防刚说完又循环打招呼，默认 45s） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "08_AutonomousWorld", meta = (EditCondition = "bEnableMultiTurnNPCDialogue", ClampMin = "5.0", ClampMax = "600.0", Units = "s"))
	float PairConversationCooldownSeconds = 45.0f;

	/** 是否启用玩家注意力驱动的动态 KV/TTS 配额调度（旁观倾斜小镇自治，玩家对话立即挂起后台） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "08_AutonomousWorld")
	bool bEnableAttentionDrivenQuotaScheduling = true;

	/** 玩家结束对话后恢复 AmbientWorldFocus 后台反思出队的冷却延迟秒数（默认 2.0s） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "08_AutonomousWorld", meta = (EditCondition = "bEnableAttentionDrivenQuotaScheduling", ClampMin = "0.1", ClampMax = "15.0", Units = "s"))
	float PlayerDialogueFocusReleaseDelaySeconds = 2.0f;

	/** NPC 间互聊触发 TTS 语音流的最大玩家可听半径（cm，超出半径仅做文本推理与 SQLite 记忆，零音频算力浪费） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "08_AutonomousWorld", meta = (ClampMin = "300.0", ClampMax = "5000.0", Units = "cm"))
	float NPCAudibleTTSRadiusCm = 1600.0f;

	/** 是否开启实时 PIE 遥测监听流（输出 Saved/EGA/LivePIE/pie_live_latest.jsonl 与 1Hz 全镇快照） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "08_AutonomousWorld")
	bool bEnableLivePIETelemetry = true;

	/** 是否启用 EGA v3 多步 ReAct 二脑执行引擎（先验真后发言 + 轻量自主规划脑） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "08_AutonomousWorld")
	bool bEnableMultiStepReActEngine = true;

	/** 交互脑（玩家对话 + NPC 互聊统一）单回合最大 ReAct 步数上限（默认 5） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "08_AutonomousWorld", meta = (EditCondition = "bEnableMultiStepReActEngine", ClampMin = "1", ClampMax = "8"))
	int32 MaxInteractiveReActSteps = 5;

	/** 轻量自主规划脑单次唤醒最大 ReAct 步数上限（默认 3，零对话废话） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "08_AutonomousWorld", meta = (EditCondition = "bEnableMultiStepReActEngine", ClampMin = "1", ClampMax = "5"))
	int32 MaxAutonomousReActSteps = 3;

	/** 预算化注意力调度池同时允许运行的自主规划思考并发上限（默认 2，防百级 NPC 撑爆配额） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "08_AutonomousWorld", meta = (ClampMin = "1", ClampMax = "8"))
	int32 MaxConcurrentAutonomousDeliberations = 2;

	/** 单名 NPC 两次 Bottom-Up 自主唤醒之间的最小冷却秒数（防阈值抖动高频刷屏，默认 30s） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "08_AutonomousWorld", meta = (ClampMin = "1.0", ClampMax = "300.0", Units = "s"))
	float AutonomousDeliberationCooldownSeconds = 30.0f;

	/** 构建旗舰写实预设配置结构（全涌现链路开启、严密反洗脑与主权底线、完整四轨具身表现） */
	static FEGA_FeatureConfig MakeRealisticPreset();

	/** 构建街机快节奏预设配置结构（放宽输入上限与复读容忍度、缩短拉黑冷却与请求超时、关闭重型多模态） */
	static FEGA_FeatureConfig MakeArcadePreset();

	/** 构建极简性能兜底预设配置结构（单槽并发、收紧感知与 LOD 半径、关闭睡眠反刍/遥测与重表现轨道） */
	static FEGA_FeatureConfig MakeMinimalPerformancePreset();
};

/**
 * EmbodiedGameAgent 预设配置数据资产 (UPrimaryDataAsset)
 * 支持保存多套具身智能体运行预设（写实预设、街机预设、极简性能预设）并在编译期或运行时一键切换。
 */
UCLASS(BlueprintType, meta = (DisplayName = "Embodied Game Agent Config Data Asset"))
class EMBODIEDGAMEAGENT_API UEGA_ConfigDataAsset : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** 预设展示名称 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Preset")
	FText PresetDisplayName;

	/** 完整七大分域功能开关与全局倍率配置 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", meta = (ShowOnlyInnerProperties))
	FEGA_FeatureConfig Config;

	virtual FPrimaryAssetId GetPrimaryAssetId() const override
	{
		return FPrimaryAssetId(TEXT("EGA_ConfigDataAsset"), GetFName());
	}

	/** 构建旗舰写实预设资产 */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Settings")
	static UEGA_ConfigDataAsset* MakeRealisticPreset(UObject* Outer = nullptr);

	/** 构建街机快节奏预设资产 */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Settings")
	static UEGA_ConfigDataAsset* MakeArcadePreset(UObject* Outer = nullptr);

	/** 构建极简性能兜底预设资产 */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Settings")
	static UEGA_ConfigDataAsset* MakeMinimalPerformancePreset(UObject* Outer = nullptr);
};
