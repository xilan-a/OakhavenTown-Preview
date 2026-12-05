// Copyright Cooker Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "Types/MNA_SessionTypes.h"
#include "MNA_ConfigDataAsset.generated.h"

/**
 * MultiNetArch 全局功能开关与调节参数结构体 (FMNA_FeatureConfig)。
 * 由 UMNA_DeveloperSettings (UDeveloperSettings) 与 UMNA_ConfigDataAsset (UPrimaryDataAsset) 共享，
 * 按功能域划分为 7 大子分类，所有开关与倍率 100% 接入底层 Subsystem、Component、Solver、Moderation 与 UI 执行链路。
 */
USTRUCT(BlueprintType)
struct MULTINETARCH_API FMNA_FeatureConfig
{
	GENERATED_BODY()

	FMNA_FeatureConfig();

	/** 构建标准全功能默认预设 */
	static FMNA_FeatureConfig MakeDefaultPreset();

	/** 构建极简局域网预设（仅保留核心大厅与基础聊天，关闭重连保留/标记/投票/限流/敏感词） */
	static FMNA_FeatureConfig MakeMinimalPreset();

	/** 构建严格竞技预设（开启名单锁、重连令牌校验、严格限流与敏感词过滤、关闭投票踢人防恶意踢人） */
	static FMNA_FeatureConfig MakeCompetitivePreset();

	/** 构建休闲合作预设（允许中途加入、长宽限期保留、全员准备自动倒计时、高频 3D 标记） */
	static FMNA_FeatureConfig MakeCoopCasualPreset();

	/** 构建指定 EMNA_PingType 的内置默认 3D/2D 标点样式 */
	static FMNA_WorldPingTypeStyle MakeBuiltInDefaultPingStyle(EMNA_PingType InPingType);

	/** 从当前配置（优先匹配 WorldPingTypeStyles，未配置时回退内置默认）解析指定类型的完整标点样式 */
	FMNA_WorldPingTypeStyle ResolveWorldPingStyle(EMNA_PingType InPingType) const;

	// ============================================================================
	// 01_Identity: 持久身份鉴权、多开隔离与昵称净化
	// ============================================================================

	/** 全局持久身份系统总开关（关闭后跳过客户端持久 GUID 握手上报与 URL 身份附加） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "01_Identity")
	bool bEnablePersistentIdentity = true;

	/** 自动为同一台机器上的副 PIE 客户端实例派生隔离的 StablePlayerId 与昵称后缀 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "01_Identity", meta = (EditCondition = "bEnablePersistentIdentity"))
	bool bEnablePIEInstanceIdentityIsolation = true;

	/** 在 PreLogin 阶段校验 URL 传入的 ?MNAToken= 防伪签名令牌 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "01_Identity", meta = (EditCondition = "bEnablePersistentIdentity"))
	bool bEnableReconnectTokenVerification = true;

	/** 是否对玩家昵称执行控制字符剔除、URL 分隔符过滤与长度截断 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "01_Identity")
	bool bEnableNicknameSanitization = true;

	/** 玩家昵称最大允许字符长度 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "01_Identity", meta = (ClampMin = "3", ClampMax = "64", EditCondition = "bEnableNicknameSanitization"))
	int32 MaxNicknameLength = 24;

	/** 首次自动生成本地默认昵称时的前缀（如 Player_） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "01_Identity")
	FString DefaultNicknamePrefix = TEXT("Player_");

	// ============================================================================
	// 02_SessionAndLobby: 会话管理、PreLogin 准入与准备大厅
	// ============================================================================

	/** 主持大厅但未显式传入地图路径时使用的默认准备大厅地图路径 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_SessionAndLobby")
	FString DefaultLobbyMapPath;

	/** 从大厅出发进入游戏或直接开房时使用的默认玩法地图路径 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_SessionAndLobby")
	FString DefaultGameMapPath;

	/** 附加到 ?listen?game= 的可选 GameMode 类路径 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_SessionAndLobby")
	FString PlayGameModeClassPath;

	/** 创建会话时的默认最大玩家数 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_SessionAndLobby", meta = (ClampMin = "1", ClampMax = "64"))
	int32 DefaultLobbyMaxPlayers = 4;

	/** 默认大厅玩法模式 Tag */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_SessionAndLobby", meta = (Categories = "MNA.Lobby.Mode"))
	FGameplayTag DefaultLobbyModeTag;

	/** 开局后是否锁定参赛白名单（开启时仅允许开局前在场玩家断线重连，关闭后允许陌生人中途加入） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_SessionAndLobby")
	bool bEnableMatchRosterLock = true;

	/** 是否启用会话级踢出/封禁黑名单拦截 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_SessionAndLobby")
	bool bEnableSessionBanEnforcement = true;

	/** 开局前是否强制要求大厅内所有玩家处于 Ready 状态 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_SessionAndLobby")
	bool bEnableLobbyReadyCheckGate = true;

	/** 房主在大厅中是否隐式视为已准备（防止房主未点准备导致死锁） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_SessionAndLobby")
	bool bHostImplicitlyReady = true;

	/** 大厅全员准备后进入游戏的倒计时基准秒数（0 表示立即跳转） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_SessionAndLobby", meta = (ClampMin = "0", ClampMax = "30"))
	int32 LobbyReadyCountdownSeconds = 3;

	/** 大厅准备倒计时全局缩放倍率 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_SessionAndLobby", meta = (ClampMin = "0.0", ClampMax = "5.0"))
	float LobbyCountdownDurationScale = 1.0f;

	/** 当大厅内全部连接玩家（2人及以上）准备就绪时是否自动开始倒计时 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_SessionAndLobby")
	bool bAutoStartCountdownWhenAllReady = false;

	/** 是否允许玩家切换暂离 (AFK) 状态并广播系统通知 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_SessionAndLobby")
	bool bEnableAFKStatusToggle = true;

	/** 是否启用多人观战与队友视角轮换系统（支持主动观战、队友视角前后切换与房主一键部署） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_SessionAndLobby", meta = (DisplayName = "启用多人观战与队友视角切换系统"))
	bool bEnableSpectatorSystem = true;

	/** 对局进行中 (InGame) 中途新加入的非重连玩家是否先进入观战席等待房主部署上场 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_SessionAndLobby", meta = (DisplayName = "对局中途加入先进入观战席等待部署", EditCondition = "bEnableSpectatorSystem"))
	bool bHoldLateJoinersInSpectator = false;

	// ============================================================================
	// 03_ReconnectGrace: 断线宽限期角色保留与原地重连
	// ============================================================================

	/** 断线宽限期角色保留总开关（开启后客户端断线时冻结保留其 Pawn 等待重连原地接管） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_ReconnectGrace")
	bool bEnableReconnectGracePeriod = true;

	/** 断线角色在世界中保留等待重连的基准秒数（0 表示不保留） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_ReconnectGrace", meta = (ClampMin = "0.0", ClampMax = "600.0", EditCondition = "bEnableReconnectGracePeriod"))
	float ReconnectGracePeriodSeconds = 60.0f;

	/** 断线宽限期保留时长全局缩放倍率 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_ReconnectGrace", meta = (ClampMin = "0.1", ClampMax = "5.0", EditCondition = "bEnableReconnectGracePeriod"))
	float ReconnectGraceDurationScale = 1.0f;

	/** 同一房间内允许同时保留的断线角色最大数量上限 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_ReconnectGrace", meta = (ClampMin = "1", ClampMax = "64", EditCondition = "bEnableReconnectGracePeriod"))
	int32 MaxConcurrentDisconnectedPawns = 16;

	/** 断线重连期间是否捕获并移交玩家游戏状态快照（Score、自定义键值、二进制载荷与接口钩子） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_ReconnectGrace", meta = (DisplayName = "启用断线重连游戏状态快照移交", EditCondition = "bEnableReconnectGracePeriod"))
	bool bEnableReconnectGameplaySnapshot = true;

	/** 断线时是否自动序列化 PlayerState 上带 UPROPERTY(SaveGame) 标记的属性并在重连新 PlayerState 上自动恢复 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_ReconnectGrace", meta = (DisplayName = "自动序列化恢复 PlayerState(SaveGame) 属性", EditCondition = "bEnableReconnectGracePeriod && bEnableReconnectGameplaySnapshot"))
	bool bAutoSerializePlayerStateOnReconnect = true;

	// ============================================================================
	// 04_WorldPingAndVote: 3D 战术世界标记与多人集体投票
	// ============================================================================

	/** 3D 战术世界标记系统总开关 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_WorldPingAndVote")
	bool bEnableWorldPingSystem = true;

	/** 是否由核心插件自动在场景中生成 3D 战术世界信标 Actor (AMNA_WorldPingActor) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_WorldPingAndVote", meta = (DisplayName = "核心自动生成 3D 世界标点信标 Actor", EditCondition = "bEnableWorldPingSystem"))
	bool bAutoSpawnWorldPingActors = true;

	/** 是否启用屏幕边缘 2D 离屏方向引导箭头与实时距离浮标 (UMNA_WorldPingOverlayWidget) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_WorldPingAndVote", meta = (DisplayName = "启用屏幕边缘 2D 离屏标点方向引导", EditCondition = "bEnableWorldPingSystem"))
	bool bEnableWorldPingOffScreenIndicator = true;

	/** 是否启用零蓝图 5 扇区战术标点轮盘菜单 (UMNA_PingRadialWheelWidget) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_WorldPingAndVote", meta = (DisplayName = "启用 5 扇区战术标点快捷轮盘", EditCondition = "bEnableWorldPingSystem"))
	bool bEnableWorldPingRadialWheel = true;

	/** 离屏标点引导图标距离视口四周的安全边距（像素） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_WorldPingAndVote", meta = (ClampMin = "24.0", ClampMax = "240.0", DisplayName = "离屏标点视口边缘安全边距 (px)", EditCondition = "bEnableWorldPingSystem && bEnableWorldPingOffScreenIndicator"))
	float WorldPingEdgeMarginPx = 64.0f;

	/** 战术标点轮盘中心取消死区半径（像素，光标在此半径内松开则取消标点） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_WorldPingAndVote", meta = (ClampMin = "12.0", ClampMax = "160.0", DisplayName = "标点轮盘中心取消死区半径 (px)", EditCondition = "bEnableWorldPingSystem && bEnableWorldPingRadialWheel"))
	float WorldPingRadialDeadzonePx = 38.0f;

	/** 5 类 3D 战术世界标点的视觉样式表（支持配置名称、主题色、内置几何轮廓或自定义网格/材质，内置完整默认配置） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_WorldPingAndVote", meta = (DisplayName = "3D 战术标点分类视觉样式表", EditCondition = "bEnableWorldPingSystem"))
	TArray<FMNA_WorldPingTypeStyle> WorldPingTypeStyles;

	/** 3D 战术标记默认持续秒数 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_WorldPingAndVote", meta = (ClampMin = "1.0", ClampMax = "60.0", EditCondition = "bEnableWorldPingSystem"))
	float DefaultWorldPingDurationSeconds = 10.0f;

	/** 3D 战术标记持续时长全局缩放倍率 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_WorldPingAndVote", meta = (ClampMin = "0.1", ClampMax = "5.0", EditCondition = "bEnableWorldPingSystem"))
	float WorldPingDurationScale = 1.0f;

	/** 视口射线放置 3D 标记的最大检测距离（厘米） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_WorldPingAndVote", meta = (ClampMin = "500.0", ClampMax = "50000.0", EditCondition = "bEnableWorldPingSystem"))
	float WorldPingMaxTraceDistance = 10000.0f;

	/** 场景中允许同时激活的最大 3D 标记总数 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_WorldPingAndVote", meta = (ClampMin = "1", ClampMax = "32", EditCondition = "bEnableWorldPingSystem"))
	int32 MaxActiveWorldPings = 8;

	/** 多人集体投票与全员就绪确认系统总开关 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_WorldPingAndVote")
	bool bEnableCollectiveVoteSystem = true;

	/** 是否允许发起投票踢人 (KickPlayer / /votekick) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_WorldPingAndVote", meta = (EditCondition = "bEnableCollectiveVoteSystem"))
	bool bEnableVoteKick = true;

	/** 集体投票默认持续秒数 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_WorldPingAndVote", meta = (ClampMin = "5", ClampMax = "180", EditCondition = "bEnableCollectiveVoteSystem"))
	int32 DefaultVoteDurationSeconds = 30;

	/** 集体投票持续时长全局缩放倍率 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_WorldPingAndVote", meta = (ClampMin = "0.1", ClampMax = "5.0", EditCondition = "bEnableCollectiveVoteSystem"))
	float VoteDurationScale = 1.0f;

	/** 是否允许发起强制锁屏暂停投票 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_WorldPingAndVote", meta = (DisplayName = "启用强制锁屏暂停投票", EditCondition = "bEnableCollectiveVoteSystem"))
	bool bEnableMandatoryBlockingVote = true;

	/** 强制锁屏投票激活期间是否立即暂停世界时间 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_WorldPingAndVote", meta = (DisplayName = "强制投票期间暂停世界时间", EditCondition = "bEnableCollectiveVoteSystem && bEnableMandatoryBlockingVote"))
	bool bPauseWorldDuringMandatoryVote = true;

	// ============================================================================
	// 05_ChatAndModeration: 环形高频聊天、商业级敏感词、字符白名单、防外链与反刷屏
	// ============================================================================

	/** 全局聊天广播与收发系统总开关 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_ChatAndModeration")
	bool bEnableChatSystem = true;

	/** 是否启用聊天斜杠指令解析（/help, /w, /roll, /kick, /host, /afk, /readycheck, /votekick, /yes, /no） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_ChatAndModeration", meta = (EditCondition = "bEnableChatSystem"))
	bool bEnableSlashCommands = true;

	/** 是否启用私聊密语指令 (/w) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_ChatAndModeration", meta = (EditCondition = "bEnableChatSystem && bEnableSlashCommands"))
	bool bEnableWhisperCommand = true;

	/** 是否启用随机掷骰指令 (/roll) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_ChatAndModeration", meta = (EditCondition = "bEnableChatSystem && bEnableSlashCommands"))
	bool bEnableRollCommand = true;

	/** 环形同步聊天缓冲区保留的最大消息数量 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_ChatAndModeration", meta = (ClampMin = "10", ClampMax = "500"))
	int32 MaxChatHistoryCapacity = 100;

	/** 单条聊天消息允许的最大 UTF-16 字符长度 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_ChatAndModeration", meta = (ClampMin = "16", ClampMax = "1024"))
	int32 MaxChatMessageLength = 200;

	/** 单条聊天消息允许的最大行数（防止多行刷屏） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_ChatAndModeration", meta = (ClampMin = "1", ClampMax = "32", DisplayName = "单条聊天允许最大行数"))
	int32 MaxChatMessageLines = 4;

	/** 未显式指定频道时使用的默认聊天频道 Tag */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_ChatAndModeration", meta = (Categories = "MNA.Chat.Channel"))
	FGameplayTag DefaultChatChannelTag;

	/** 是否启用严格字符集白名单（仅允许中文、英文、数字、常用标点与 Emoji，拦截日韩俄阿泰及乱码字符） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_ChatAndModeration", meta = (DisplayName = "启用聊天字符集白名单（仅中英数与Emoji）"))
	bool bEnableCharsetWhitelist = true;

	/** 是否严格拦截任何网址、IP 链接与变形域名（如 baidu。com / xxx点com） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_ChatAndModeration", meta = (DisplayName = "拦截聊天网址与外部链接"))
	bool bBlockChatUrls = true;

	/** 是否启用服务端令牌桶发言频率限制 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_ChatAndModeration")
	bool bEnableChatRateLimiting = true;

	/** 玩家发言令牌桶突发容量上限 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_ChatAndModeration", meta = (ClampMin = "1", ClampMax = "30", EditCondition = "bEnableChatRateLimiting"))
	int32 ChatRateLimitBurstCapacity = 5;

	/** 玩家发言令牌桶每秒恢复速率 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_ChatAndModeration", meta = (ClampMin = "0.1", ClampMax = "20.0", EditCondition = "bEnableChatRateLimiting"))
	float ChatRateLimitRefillRatePerSecond = 1.5f;

	/** 是否启用敏感词审核与屏蔽过滤器总开关 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_ChatAndModeration")
	bool bEnableProfanityFilter = true;

	/** 是否启用内置商业级中英文/拼音/黑产敏感词库（自动加载插件内置 26,000+ 精校敏感词库与核心词表，支持拆字、全角与 Leet 变形识别） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_ChatAndModeration", meta = (DisplayName = "启用内置商业级敏感词库", EditCondition = "bEnableProfanityFilter"))
	bool bEnableBuiltInSensitiveLexicon = true;

	/** 命中敏感词时是否直接整条拒绝发送（false 则将原词跨度精确替换为 ProfanityMaskString） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_ChatAndModeration", meta = (DisplayName = "命中敏感词直接拒发", EditCondition = "bEnableProfanityFilter"))
	bool bRejectMessagesWithSensitiveWords = false;

	/** 项目额外追加的敏感词屏蔽词库 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_ChatAndModeration", meta = (EditCondition = "bEnableProfanityFilter"))
	TArray<FString> BlockedProfanityWords;

	/** 防误伤豁免白名单（如 class、assassin、pass 等 Scunthorpe 安全词） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_ChatAndModeration", meta = (DisplayName = "敏感词防误伤白名单", EditCondition = "bEnableProfanityFilter"))
	TArray<FString> AllowlistedWords;

	/** 可选外部 UTF-8 敏感词库文件路径（每行一个词，支持相对项目目录路径或绝对路径） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_ChatAndModeration", meta = (DisplayName = "外部敏感词库文件路径", EditCondition = "bEnableProfanityFilter"))
	FString ExternalSensitiveLexiconPath;

	/** 敏感词替换掩码字符串 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_ChatAndModeration", meta = (EditCondition = "bEnableProfanityFilter"))
	FString ProfanityMaskString = TEXT("***");

	/** 是否将字符集白名单与敏感词屏蔽同步应用于玩家显示昵称 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_ChatAndModeration", meta = (DisplayName = "对玩家昵称应用内容审核净化"))
	bool bApplyModerationToNicknames = true;

	/** 是否启用重复/复读消息刷屏检测 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_ChatAndModeration", meta = (DisplayName = "启用重复复读刷屏检测"))
	bool bEnableSpamDuplicateDetection = true;

	/** 复读检测滑动时间窗（秒） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_ChatAndModeration", meta = (ClampMin = "1.0", ClampMax = "300.0", DisplayName = "复读检测时间窗（秒）", EditCondition = "bEnableSpamDuplicateDetection"))
	float DuplicateMessageWindowSeconds = 15.0f;

	/** 时间窗内允许发送相同归一化消息的最大次数 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_ChatAndModeration", meta = (ClampMin = "1", ClampMax = "20", DisplayName = "时间窗内最大相同消息数", EditCondition = "bEnableSpamDuplicateDetection"))
	int32 MaxIdenticalMessagesInWindow = 2;

	/** 洪泛刷屏检测窗口内允许的最大消息条数 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_ChatAndModeration", meta = (ClampMin = "2", ClampMax = "60", DisplayName = "高频洪泛触发消息条数"))
	int32 FloodMessageCount = 6;

	/** 洪泛刷屏检测滑动时间窗（秒） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_ChatAndModeration", meta = (ClampMin = "1.0", ClampMax = "120.0", DisplayName = "高频洪泛检测时间窗（秒）"))
	float FloodWindowSeconds = 8.0f;

	/** 单个相同字符允许连续重复的最大长度（例如 aaaaaaaaa 超过阈值判定为刷屏） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_ChatAndModeration", meta = (ClampMin = "3", ClampMax = "128", DisplayName = "单字符最大连续重复长度"))
	int32 MaxRepeatedCharRun = 8;

	/** 是否启用刷屏累计违规升级自动禁言 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_ChatAndModeration", meta = (DisplayName = "启用刷屏违规自动禁言"))
	bool bEnableSpamAutoMute = true;

	/** 触发自动禁言所需的累计刷屏违规次数 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_ChatAndModeration", meta = (ClampMin = "1", ClampMax = "20", DisplayName = "触发自动禁言违规次数阈值", EditCondition = "bEnableSpamAutoMute"))
	int32 SpamStrikesBeforeAutoMute = 3;

	/** 自动禁言初始基准时长（秒，后续每次违规按 2^level 指数翻倍升级） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_ChatAndModeration", meta = (ClampMin = "5.0", ClampMax = "3600.0", DisplayName = "刷屏自动禁言基准时长（秒）", EditCondition = "bEnableSpamAutoMute"))
	float SpamAutoMuteBaseSeconds = 30.0f;

	// ============================================================================
	// 06_PersistenceAndUI: 双轨存档持久化与 UI 表现调节
	// ============================================================================

	/** 是否启用客户端本地偏好存档持久化（跨重启保存屏蔽玩家列表） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "06_PersistenceAndUI")
	bool bEnableClientProfilePersistence = true;

	/** 是否启用服务端会话名单与封禁列表存档导入导出 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "06_PersistenceAndUI")
	bool bEnableSessionSavePersistence = true;

	/** 是否启用准备大厅 HUD 面板显示 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "06_PersistenceAndUI")
	bool bEnableLobbyHUD = true;

	/** 是否启用按住 Tab 键的实时多人计分板显示 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "06_PersistenceAndUI")
	bool bEnableScoreboardUI = true;

	/** 计分板打开期间实时延迟刷新间隔（秒） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "06_PersistenceAndUI", meta = (ClampMin = "0.1", ClampMax = "5.0", EditCondition = "bEnableScoreboardUI"))
	float ScoreboardPingRefreshIntervalSeconds = 0.5f;

	/** 计分板延迟“极佳”品质上限阈值（毫秒） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "06_PersistenceAndUI", meta = (ClampMin = "10", ClampMax = "200", EditCondition = "bEnableScoreboardUI"))
	int32 ScoreboardGoodPingThresholdMs = 60;

	/** 计分板延迟“良好”品质上限阈值（毫秒，高于此值标记为高延迟） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "06_PersistenceAndUI", meta = (ClampMin = "30", ClampMax = "500", EditCondition = "bEnableScoreboardUI"))
	int32 ScoreboardFairPingThresholdMs = 140;

	/** 聊天面板闲置淡出延迟全局缩放倍率 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "06_PersistenceAndUI", meta = (ClampMin = "0.1", ClampMax = "5.0"))
	float ChatWidgetFadeDelayScale = 1.0f;

	/** 是否启用右上角自适应弱网/高延迟/丢包预警角标 (UMNA_NetHealthWidget) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "06_PersistenceAndUI", meta = (DisplayName = "启用右上角自适应弱网健康预警角标"))
	bool bEnableNetHealthIndicator = true;

	/** 网络健康良好时是否仍然常驻显示右上角网络指标（默认 false：平时零打扰隐藏，弱网自动弹出） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "06_PersistenceAndUI", meta = (DisplayName = "网络正常时也常驻显示右上角网络指标", EditCondition = "bEnableNetHealthIndicator"))
	bool bAlwaysShowNetHealthIndicator = false;

	/** 触发黄色弱网预警的延迟阈值（毫秒） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "06_PersistenceAndUI", meta = (ClampMin = "30", ClampMax = "1000", DisplayName = "弱网黄色预警延迟阈值 (ms)", EditCondition = "bEnableNetHealthIndicator"))
	int32 NetWarningPingMs = 120;

	/** 触发红色严重弱网警报的延迟阈值（毫秒） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "06_PersistenceAndUI", meta = (ClampMin = "60", ClampMax = "2000", DisplayName = "严重弱网红色延迟阈值 (ms)", EditCondition = "bEnableNetHealthIndicator"))
	int32 NetCriticalPingMs = 220;

	/** 触发弱网预警的延迟抖动阈值（毫秒） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "06_PersistenceAndUI", meta = (ClampMin = "5.0", ClampMax = "500.0", DisplayName = "弱网抖动预警阈值 (ms)", EditCondition = "bEnableNetHealthIndicator"))
	float NetWarningJitterMs = 35.0f;

	/** 触发黄色弱网预警的丢包率阈值（百分比 0..100） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "06_PersistenceAndUI", meta = (ClampMin = "0.5", ClampMax = "50.0", DisplayName = "弱网黄色预警丢包率阈值 (%)", EditCondition = "bEnableNetHealthIndicator"))
	float NetWarningPacketLossPercent = 2.0f;

	/** 触发红色严重弱网警报的丢包率阈值（百分比 0..100） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "06_PersistenceAndUI", meta = (ClampMin = "1.0", ClampMax = "80.0", DisplayName = "严重弱网红色丢包率阈值 (%)", EditCondition = "bEnableNetHealthIndicator"))
	float NetCriticalPacketLossPercent = 8.0f;

	// ============================================================================
	// 07_HostAuthority: 房主最高权限、协管员授权、精细权限管控与房间动态设置
	// ============================================================================

	/** 是否启用房主最高权限与房间管控系统总开关 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "07_HostAuthority", meta = (DisplayName = "启用房主最高权限系统"))
	bool bEnableHostAuthority = true;

	/** 是否允许房主任命协管员（Moderator）辅助管理禁言与踢人 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "07_HostAuthority", meta = (DisplayName = "允许任命协管员角色", EditCondition = "bEnableHostAuthority"))
	bool bAllowModeratorRole = true;

	/** 是否严格限制仅房主本人可修改房间基础设置（协管员不可改房间参数） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "07_HostAuthority", meta = (DisplayName = "仅允许房主修改房间基础设置", EditCondition = "bEnableHostAuthority"))
	bool bRestrictSettingsChangesToHost = true;

	/** 是否将房主拉黑封禁名单持久化至服务端会话存档 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "07_HostAuthority", meta = (DisplayName = "持久化保存房主封禁黑名单", EditCondition = "bEnableHostAuthority"))
	bool bPersistHostBans = true;

	/** 房主或协管员手动执行禁言指令但未指定秒数时的默认禁言时长（秒） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "07_HostAuthority", meta = (ClampMin = "5.0", ClampMax = "86400.0", DisplayName = "房主手动禁言默认秒数", EditCondition = "bEnableHostAuthority"))
	float DefaultHostMuteSeconds = 300.0f;
};

/**
 * MultiNetArch 全局配置预设数据资产 (UPrimaryDataAsset)。
 * 支持在项目中保存多套联机规则预设（如标准合作预设、严格竞技预设、局域网极简预设）并在 Project Settings 或运行时动态切换。
 */
UCLASS(BlueprintType, meta = (DisplayName = "MultiNetArch Config Data Asset"))
class MULTINETARCH_API UMNA_ConfigDataAsset : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UMNA_ConfigDataAsset();

	/** 预设包含的完整功能开关与全局调节参数 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Config", meta = (ShowOnlyInnerProperties))
	FMNA_FeatureConfig Config;

	virtual FPrimaryAssetId GetPrimaryAssetId() const override;
};
