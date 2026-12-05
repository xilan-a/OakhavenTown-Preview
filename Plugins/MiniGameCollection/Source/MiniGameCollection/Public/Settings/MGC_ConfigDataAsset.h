// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "UObject/SoftObjectPtr.h"
#include "MGC_ConfigDataAsset.generated.h"

class UMGC_MinigameSettings;

/**
 * MiniGameCollection 全局配置与功能开关核心结构体。
 * 同时供 UMGC_DeveloperSettings (Project Settings INI) 与 UMGC_ConfigDataAsset (Preset DataAsset) 复用，
 * 严禁出现任何仅声明不接线的“假开关”，所有开关与倍率均 100% 接入框架及 8 款内置小游戏执行链路。
 */
USTRUCT(BlueprintType)
struct MINIGAMECOLLECTION_API FMGC_FeatureConfig
{
	GENERATED_BODY()

	// ============================================================================
	// 01_Framework — 房间、街机入口、断线重连、观战、回放与世界飘字反馈
	// ============================================================================

	/** 默认小游戏合集设置资产（当 URL 未传 ?MGCSettings= 且 GameMode 未指定 DefaultSettings 时兜底加载） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "01_Framework")
	TSoftObjectPtr<UMGC_MinigameSettings> DefaultMinigameSettings = TSoftObjectPtr<UMGC_MinigameSettings>(FSoftObjectPath(TEXT("/MiniGameCollection/Settings/DA_MGC_Settings.DA_MGC_Settings")));

	/** 全局返回大厅默认 Travel URL（当 GameMode 与 UMGC_MinigameSettings 均未显式指定时使用） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "01_Framework")
	FString DefaultLobbyTravelURL;

	/** 是否启用街机柜（AMGC_Arcade）入口传送能力（关闭后交互与感应区均不再触发 ServerTravel） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "01_Framework")
	bool bEnableArcadeEntry = true;

	/** 是否启用街机柜靠近感应区自动倒计时开局（关闭后仅允许显式交互开机） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "01_Framework")
	bool bEnableArcadeAutoEnterZone = true;

	/** 街机柜感应区自动开机延迟全局倍率 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "01_Framework", meta = (ClampMin = "0.05", ClampMax = "10.0", EditCondition = "bEnableArcadeEntry && bEnableArcadeAutoEnterZone"))
	float ArcadeAutoEnterDelayScale = 1.0f;

	/** 是否启用断线重连快照恢复（关闭后玩家断线重进不再恢复原席位，且断线时立即释放席位） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "01_Framework")
	bool bEnableReconnectRestore = true;

	/** 断线重连宽限时长全局倍率（作用于 AMGC_GameModeBase::ReconnectGraceSeconds） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "01_Framework", meta = (ClampMin = "0.0", ClampMax = "10.0", EditCondition = "bEnableReconnectRestore"))
	float GlobalReconnectGraceScale = 1.0f;

	/** 自动开局等待超时全局倍率（作用于 AMGC_GameModeBase::AutoStartWaitSeconds） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "01_Framework", meta = (ClampMin = "0.1", ClampMax = "10.0"))
	float GlobalAutoStartWaitScale = 1.0f;

	/** 赛局结算后自动关闭房间延迟全局倍率（作用于 AMGC_GameModeBase::SettleToCloseDelaySeconds） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "01_Framework", meta = (ClampMin = "0.1", ClampMax = "10.0"))
	float GlobalSettleToCloseDelayScale = 1.0f;

	/** 是否允许观战者与淘汰席位切换观战视角（关闭后 Server_SpectateSeat / Server_SpectateNext 拒绝切换） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "01_Framework")
	bool bEnableSpectating = true;

	/** 是否在正常完赛结算时触发奖励发放委托 OnRewardsRequested（关闭后跳过奖励广播） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "01_Framework")
	bool bEnableMatchRewards = true;

	/** 是否允许录制赛局 DemoNetDriver 回放（关闭后 StartReplayRecording 与自动录制全部短路） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "01_Framework")
	bool bEnableReplayRecording = true;

	/** 是否强制所有小游戏在开局时自动开启回放录制（开启后无需逐个设置 GameMode.bAutoRecordReplay） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "01_Framework", meta = (EditCondition = "bEnableReplayRecording"))
	bool bForceAutoRecordReplay = false;

	/** 是否启用世界空间 3D 漂浮文字反馈（AMGC_FloatingTextActor，关闭后不生成漂浮字 Actor） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "01_Framework")
	bool bEnableFloatingTextFeedback = true;

	/** 3D 漂浮文字存活时长全局倍率 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "01_Framework", meta = (ClampMin = "0.1", ClampMax = "10.0", EditCondition = "bEnableFloatingTextFeedback"))
	float FloatingTextDurationScale = 1.0f;

	// ============================================================================
	// 02_CameraAndTable — 桌面俯视相机 Pawn (AMGC_TablePawn) 控制开关与灵敏度倍率
	// ============================================================================

	/** 是否允许桌面俯视 Pawn（AMGC_TablePawn）滚轮缩放镜头臂长 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_CameraAndTable")
	bool bEnableTableCameraZoom = true;

	/** 桌面俯视相机缩放步长全局倍率 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_CameraAndTable", meta = (ClampMin = "0.1", ClampMax = "5.0", EditCondition = "bEnableTableCameraZoom"))
	float TableCameraZoomStepScale = 1.0f;

	/** 是否允许桌面俯视 Pawn（AMGC_TablePawn）按住右键环绕旋转镜头 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_CameraAndTable")
	bool bEnableTableCameraOrbit = true;

	/** 桌面俯视相机环绕旋转灵敏度全局倍率 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_CameraAndTable", meta = (ClampMin = "0.1", ClampMax = "5.0", EditCondition = "bEnableTableCameraOrbit"))
	float TableCameraLookSensitivityScale = 1.0f;

	// ============================================================================
	// 03_ActionGames — 地板消失 / 射击对决 / 躲猫猫 / 社交推理
	// ============================================================================

	/** [FloorDisappear] 是否允许启用突然死亡缩圈机制（关闭后强制禁用地板外圈自动坍塌） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_ActionGames|FloorDisappear")
	bool bEnableFloorSuddenDeath = true;

	/** [FloorDisappear] 地砖踩踏后消失延迟全局倍率 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_ActionGames|FloorDisappear", meta = (ClampMin = "0.1", ClampMax = "10.0"))
	float FloorTileVanishDelayScale = 1.0f;

	/** [FloorDisappear] 角色移动速度全局倍率 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_ActionGames|FloorDisappear", meta = (ClampMin = "0.1", ClampMax = "5.0"))
	float FloorMoveSpeedScale = 1.0f;

	/** [Shooter] 是否启用服务端 250ms 延迟补偿回溯求交（关闭后 Hitscan RewindSeconds 恒为 0） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_ActionGames|Shooter")
	bool bEnableShooterLagCompensation = true;

	/** [Shooter] 是否启用毒圈/缩圈界外持续伤害判定（关闭后不再标记玩家出圈扣血） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_ActionGames|Shooter")
	bool bEnableShooterShrinkRing = true;

	/** [Shooter] 全局伤害倍率（作用于 FMGC_ShooterRules::ApplyDamage） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_ActionGames|Shooter", meta = (ClampMin = "0.1", ClampMax = "10.0"))
	float ShooterGlobalDamageScale = 1.0f;

	/** [Shooter] 角色基础移动速度全局倍率 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_ActionGames|Shooter", meta = (ClampMin = "0.1", ClampMax = "5.0"))
	float ShooterMoveSpeedScale = 1.0f;

	/** [PropHunt] 是否启用猎杀期定时口哨暴露伪装者机制 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_ActionGames|PropHunt")
	bool bEnablePropHuntWhistle = true;

	/** [PropHunt] 是否启用猎人误射非伪装目标的自损扣血惩罚 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_ActionGames|PropHunt")
	bool bEnablePropHuntMissPenalty = true;

	/** [PropHunt] 是否允许伪装者锁定姿态原地定身（SubmitPropLocked） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_ActionGames|PropHunt")
	bool bEnablePropHuntMorphLock = true;

	/** [PropHunt] 猎人与伪装者移动速度全局倍率 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_ActionGames|PropHunt", meta = (ClampMin = "0.1", ClampMax = "5.0"))
	float PropHuntMoveSpeedScale = 1.0f;

	/** [SocialDeduction] 是否允许内鬼触发反应堆破坏（TriggerSabotage） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_ActionGames|SocialDeduction")
	bool bEnableSDSabotage = true;

	/** [SocialDeduction] 是否允许玩家按下紧急会议按钮召开会议（SubmitEmergency） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_ActionGames|SocialDeduction")
	bool bEnableSDEmergencyMeetings = true;

	/** [SocialDeduction] 内鬼击杀冷却时间全局倍率 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_ActionGames|SocialDeduction", meta = (ClampMin = "0.1", ClampMax = "10.0"))
	float SDKillCooldownScale = 1.0f;

	/** [SocialDeduction] 角色移动速度全局倍率 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_ActionGames|SocialDeduction", meta = (ClampMin = "0.1", ClampMax = "5.0"))
	float SDMoveSpeedScale = 1.0f;

	// ============================================================================
	// 04_BoardAndCardGames — 国际象棋 / 斗地主 / 21点 / 小丑牌
	// ============================================================================

	/** [Chess] 是否启用空缺席位与断线席位的 AI 自动博弈代下（FMGC_ChessAI） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_BoardAndCardGames|Chess")
	bool bEnableChessSinglePlayerAI = true;

	/** [Chess] 国际象棋 AI Alpha-Beta 搜索深度（默认 3 层） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_BoardAndCardGames|Chess", meta = (ClampMin = "1", ClampMax = "5", EditCondition = "bEnableChessSinglePlayerAI"))
	int32 ChessAISearchDepth = 3;

	/** [Chess] 是否启用巫师棋 3D 走子滑行与吃子碎裂演出 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_BoardAndCardGames|Chess")
	bool bEnableChessWizard3DVisuals = true;

	/** [DouDiZhu] 是否启用断线席位自动代打（超时自动不叫/过牌/出最小单牌，防牌局死锁） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_BoardAndCardGames|DouDiZhu")
	bool bEnableDDZDisconnectAutoPlay = true;

	/** [DouDiZhu] 终局结算净分全局倍率 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_BoardAndCardGames|DouDiZhu", meta = (ClampMin = "0.1", ClampMax = "100.0"))
	float DDZBaseScoreScale = 1.0f;

	/** [Blackjack] 是否允许玩家执行双倍下注（Double Down） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_BoardAndCardGames|Blackjack")
	bool bEnableBlackjackDoubleDown = true;

	/** [Blackjack] 牌桌最低底注全局倍率 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_BoardAndCardGames|Blackjack", meta = (ClampMin = "0.1", ClampMax = "100.0"))
	float BlackjackMinBetScale = 1.0f;

	/** [JokerPoker] 是否允许玩家在盲注间歇商店购买小丑卡与星球卡 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_BoardAndCardGames|JokerPoker")
	bool bEnableJokerPokerShop = true;

	/** [JokerPoker] 各级盲注目标分数全局倍率 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_BoardAndCardGames|JokerPoker", meta = (ClampMin = "0.1", ClampMax = "100.0"))
	float JokerPokerBlindTargetScale = 1.0f;
};

/**
 * MiniGameCollection 独立配置数据资产（供不同模式/关卡一键切换全局配置预设）。
 * 可在 Project Settings -> Plugins -> MiniGameCollection 的 OverrideConfigAsset 中挂载覆写。
 */
UCLASS(BlueprintType, Const)
class MINIGAMECOLLECTION_API UMGC_ConfigDataAsset : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** 预设配置内容 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Config", meta = (ShowOnlyInnerProperties))
	FMGC_FeatureConfig Config;

	virtual FPrimaryAssetId GetPrimaryAssetId() const override;
};
