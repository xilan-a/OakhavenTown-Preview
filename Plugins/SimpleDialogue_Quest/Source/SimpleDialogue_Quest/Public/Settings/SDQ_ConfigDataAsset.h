// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "UObject/SoftObjectPtr.h"
#include "SDQ_ConfigDataAsset.generated.h"

class USDQ_DialogueWidget;
class UDataTable;

/**
 * SimpleDialogue_Quest 全局功能开关与调节参数结构体 (FSDQ_FeatureConfig)。
 * 由 USDQ_DeveloperSettings (UDeveloperSettings) 与 USDQ_ConfigDataAsset (UPrimaryDataAsset) 共享，
 * 按功能域划分为 6 大分类，所有开关与倍率 100% 接入底层组件、子系统、算子、体积与 UI 控件执行入口。
 */
USTRUCT(BlueprintType)
struct SIMPLEDIALOGUE_QUEST_API FSDQ_FeatureConfig
{
	GENERATED_BODY()

	// ============================================================================
	// 01_Defaults: 默认对话 UI 类、富文本样式表与交互提示
	// ============================================================================

	/** 默认阻塞式对话 Widget 蓝图类（当 USDQ_DialogueComponent::DialogueWidgetClass 未覆写时回退使用） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "01_Defaults",
		meta = (DisplayName = "默认阻塞式对话 UI 类"))
	TSoftClassPtr<USDQ_DialogueWidget> DefaultBlockingDialogueWidgetClass =
		TSoftClassPtr<USDQ_DialogueWidget>(FSoftClassPath(TEXT("/SimpleDialogue_Quest/UI/Dialogue/WBP_DialogueWidget.WBP_DialogueWidget_C")));

	/** 默认非阻塞随行对话 Widget 蓝图类（当 USDQ_DialogueComponent::NonBlockingDialogueWidgetClass 未覆写时回退使用） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "01_Defaults",
		meta = (DisplayName = "默认非阻塞随行对话 UI 类"))
	TSoftClassPtr<USDQ_DialogueWidget> DefaultNonBlockingDialogueWidgetClass =
		TSoftClassPtr<USDQ_DialogueWidget>(FSoftClassPath(TEXT("/SimpleDialogue_Quest/UI/Dialogue/WBP_NonBlockingDialogueWidget.WBP_NonBlockingDialogueWidget_C")));

	/** 默认对话富文本样式表（当 USDQ_DialogueWidget::RichTextStyleSet 为空时回退加载） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "01_Defaults",
		meta = (DisplayName = "默认对话富文本样式表"))
	TSoftObjectPtr<UDataTable> DefaultRichTextStyleSet =
		TSoftObjectPtr<UDataTable>(FSoftObjectPath(TEXT("/SimpleDialogue_Quest/UI/Dialogue/DT_DialogueTextStyles.DT_DialogueTextStyles")));

	/** 默认交互提示文本（当 USDQ_DialogueInteractionComponent 未自定义提示时回退使用） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "01_Defaults",
		meta = (DisplayName = "默认交互提示文本"))
	FText DefaultInteractionHintText = NSLOCTEXT("SDQ_Narrative", "DefaultTalkHint", "Talk");

	// ============================================================================
	// 02_DialogueAndNonBlocking: 对话系统、非阻塞随行距离、已读记忆与文本占位符
	// ============================================================================

	/** 是否启用对话系统总开关（关闭时拒绝发起任何新对话会话） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_DialogueAndNonBlocking",
		meta = (DisplayName = "启用对话系统"))
	bool bEnableDialogueSystem = true;

	/** 是否启用非阻塞随行对话模式（关闭时所有 Non-Blocking 对话自动降级为 Blocking 阻塞模式运行） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_DialogueAndNonBlocking",
		meta = (DisplayName = "启用非阻塞随行对话", EditCondition = "bEnableDialogueSystem"))
	bool bEnableNonBlockingDialogue = true;

	/** 非阻塞对话中断/恢复距离全局缩放倍率（缩放 NonBlockingBreakDistance 与 NonBlockingResumeDistance） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_DialogueAndNonBlocking",
		meta = (DisplayName = "非阻塞对话距离全局倍率", EditCondition = "bEnableDialogueSystem && bEnableNonBlockingDialogue", ClampMin = "0.1", ClampMax = "5.0", UIMin = "0.25", UIMax = "3.0"))
	float GlobalNonBlockingDistanceScale = 1.0f;

	/** 服务端非阻塞对话会话距离校验附加容差（厘米，用于补偿网络移动延迟，默认 100.0cm） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_DialogueAndNonBlocking",
		meta = (DisplayName = "服务端对话距离容差 (cm)", EditCondition = "bEnableDialogueSystem && bEnableNonBlockingDialogue", ClampMin = "0.0", ClampMax = "1000.0", Units = "cm"))
	float ServerDialogueRangeTolerance = 100.0f;

	/** 是否启用无选项非阻塞节点的自动推进（关闭时需玩家手动推进） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_DialogueAndNonBlocking",
		meta = (DisplayName = "启用非阻塞自动推进", EditCondition = "bEnableDialogueSystem && bEnableNonBlockingDialogue"))
	bool bEnableNonBlockingAutoAdvance = true;

	/** 非阻塞对话无选项节点自动推进等待时间全局倍率（缩放 NonBlockingAutoAdvanceDelay） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_DialogueAndNonBlocking",
		meta = (DisplayName = "非阻塞自动推进延迟倍率", EditCondition = "bEnableDialogueSystem && bEnableNonBlockingDialogue && bEnableNonBlockingAutoAdvance", ClampMin = "0.1", ClampMax = "10.0", UIMin = "0.25", UIMax = "4.0"))
	float GlobalNonBlockingAutoAdvanceDelayScale = 1.0f;

	/** 是否启用对话选项已读状态记录与 UI 变色标识（关闭时全局不记录已读且不显示[已读]） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_DialogueAndNonBlocking",
		meta = (DisplayName = "启用对话选项已读记忆", EditCondition = "bEnableDialogueSystem"))
	bool bEnableOptionReadMemory = true;

	/** 是否启用叙事文本动态占位符解析（{PlayerName}、{SpeakerName}、{Gold} 等） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_DialogueAndNonBlocking",
		meta = (DisplayName = "启用叙事文本占位符解析"))
	bool bEnableNarrativeTokenFormatting = true;

	// ============================================================================
	// 03_QuestAndObjectives: 个人/世界双轨任务、顺向跳步、阶段限时与奖励倍率
	// ============================================================================

	/** 是否允许开启与推进个人任务（USDQ_PlayerQuestComponent） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_QuestAndObjectives",
		meta = (DisplayName = "启用个人任务系统"))
	bool bEnablePersonalQuests = true;

	/** 是否允许开启与推进世界共享任务（USDQ_WorldQuestComponent） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_QuestAndObjectives",
		meta = (DisplayName = "启用世界任务系统"))
	bool bEnableWorldQuests = true;

	/** 是否允许任务跨阶段顺向跳步（TryOutOfOrderStageSkipForEvent，关闭时严格要求按阶段顺序完成） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_QuestAndObjectives",
		meta = (DisplayName = "启用任务跨阶段顺向跳步"))
	bool bEnableOutOfOrderStageSkip = true;

	/** 是否启用任务阶段限时与超时惩罚（关闭时所有阶段 TimeLimit 视为无限时） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_QuestAndObjectives",
		meta = (DisplayName = "启用任务阶段限时"))
	bool bEnableStageTimeLimits = true;

	/** 任务阶段限时全局缩放倍率（缩放 FSDQ_QuestStageDef::TimeLimit，>1.0 放宽时间，<1.0 压缩时间） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_QuestAndObjectives",
		meta = (DisplayName = "任务阶段限时全局倍率", EditCondition = "bEnableStageTimeLimits", ClampMin = "0.1", ClampMax = "10.0", UIMin = "0.25", UIMax = "5.0"))
	float GlobalStageTimeLimitScale = 1.0f;

	/** 激活收集物品目标（UQuestObjective_CollectItem）时是否自动扫描玩家背包内已有存量物品 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_QuestAndObjectives",
		meta = (DisplayName = "启用收集目标背包存量预扫描"))
	bool bEnableCollectItemInventoryPreScan = true;

	/** 是否在任务完成（Succeeded）时自动发放配置的物品奖励（ItemRewards） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_QuestAndObjectives",
		meta = (DisplayName = "启用任务完成物品奖励发放"))
	bool bEnableQuestItemRewards = true;

	/** 任务完成物品奖励数量全局缩放倍率（缩放 FSDQ_QuestItemReward::Quantity） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_QuestAndObjectives",
		meta = (DisplayName = "任务物品奖励数量倍率", EditCondition = "bEnableQuestItemRewards", ClampMin = "0.0", ClampMax = "10.0", UIMin = "0.5", UIMax = "5.0"))
	float GlobalQuestRewardQuantityScale = 1.0f;

	/** 接取新个人任务时是否强制自动切换为当前追踪任务（false 时仅在当前无追踪任务时自动追踪） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_QuestAndObjectives",
		meta = (DisplayName = "接取新任务自动切换追踪"))
	bool bAutoTrackNewPersonalQuest = true;

	/** 是否启用场景任务地点触发体积（ASDQ_QuestLocationVolume）重叠检测 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_QuestAndObjectives",
		meta = (DisplayName = "启用任务地点触发体积"))
	bool bEnableLocationVolumes = true;

	// ============================================================================
	// 04_RelationshipAndBlackboard: NPC 好感度倍率/上下限与叙事黑板
	// ============================================================================

	/** 是否启用 NPC 好感度关系系统（关闭时忽略所有 AddRelationship / SetRelationship 修改） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_RelationshipAndBlackboard",
		meta = (DisplayName = "启用 NPC 好感度系统"))
	bool bEnableRelationshipSystem = true;

	/** NPC 好感度正向增加全局倍率（当 AddRelationship Amount > 0 时乘以此倍率） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_RelationshipAndBlackboard",
		meta = (DisplayName = "好感度正向增加倍率", EditCondition = "bEnableRelationshipSystem", ClampMin = "0.0", ClampMax = "10.0", UIMin = "0.25", UIMax = "5.0"))
	float GlobalPositiveRelationshipGainScale = 1.0f;

	/** NPC 好感度负向扣减全局倍率（当 AddRelationship Amount < 0 时乘以此倍率） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_RelationshipAndBlackboard",
		meta = (DisplayName = "好感度负向扣减倍率", EditCondition = "bEnableRelationshipSystem", ClampMin = "0.0", ClampMax = "10.0", UIMin = "0.25", UIMax = "5.0"))
	float GlobalNegativeRelationshipLossScale = 1.0f;

	/** NPC 好感度全局下限钳制值 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_RelationshipAndBlackboard",
		meta = (DisplayName = "好感度全局最小值", EditCondition = "bEnableRelationshipSystem"))
	int32 MinRelationshipValue = -1000;

	/** NPC 好感度全局上限钳制值 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_RelationshipAndBlackboard",
		meta = (DisplayName = "好感度全局最大值", EditCondition = "bEnableRelationshipSystem"))
	int32 MaxRelationshipValue = 1000;

	/** 是否启用叙事黑板变量（NarrativeFlags / NarrativeInts）写入 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_RelationshipAndBlackboard",
		meta = (DisplayName = "启用叙事黑板写入"))
	bool bEnableNarrativeBlackboard = true;

	// ============================================================================
	// 05_UIAndPresentation: 打字机特效、选项弹出延迟、地图反射桥接与追踪刷新
	// ============================================================================

	/** 是否启用对话文本逐字打字机效果（关闭时瞬时显示整段对话文本） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_UIAndPresentation",
		meta = (DisplayName = "启用对话打字机效果"))
	bool bEnableTypewriterEffect = true;

	/** 对话打字机播放速度全局倍率（1.0 = 标准速度，2.0 = 双倍速打字） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_UIAndPresentation",
		meta = (DisplayName = "打字机速度全局倍率", EditCondition = "bEnableTypewriterEffect", ClampMin = "0.1", ClampMax = "10.0", UIMin = "0.25", UIMax = "5.0"))
	float GlobalTypewriterSpeedScale = 1.0f;

	/** 对话文本播完后选项弹出延迟全局倍率（缩放 OptionsDelay，0.0 = 零延迟立即显示选项） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_UIAndPresentation",
		meta = (DisplayName = "选项显示延迟全局倍率", ClampMin = "0.0", ClampMax = "10.0", UIMin = "0.0", UIMax = "3.0"))
	float GlobalOptionsDelayScale = 1.0f;

	/** 是否启用向 GeneralWorldMap 反射桥接查询任务追踪颜色与编号（SDQ_QuestMapBridge） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_UIAndPresentation",
		meta = (DisplayName = "启用世界地图任务追踪桥接"))
	bool bEnableQuestMapBridge = true;

	/** HUD 任务追踪面板（USDQ_QuestTrackerWidget）阶段倒计时刷新周期（秒，默认 1.0s） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_UIAndPresentation",
		meta = (DisplayName = "任务追踪倒计时刷新周期 (s)", ClampMin = "0.1", ClampMax = "10.0", Units = "s"))
	float QuestTrackerCountdownRefreshInterval = 1.0f;

	// ============================================================================
	// 06_PersistenceAndNetwork: 存档持久化、跨流式记忆与服务端安全校验
	// ============================================================================

	/** 是否启用叙事状态存档捕获与恢复（USDQ_NarrativeSubsystem::SaveNarrativeState / LoadNarrativeState） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "06_PersistenceAndNetwork",
		meta = (DisplayName = "启用叙事存档持久化"))
	bool bEnableNarrativePersistence = true;

	/** 是否启用跨 World Partition 流式卸载的 NPC 对话记忆缓存（CachedNPCStates） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "06_PersistenceAndNetwork",
		meta = (DisplayName = "启用跨流式 NPC 对话记忆缓存"))
	bool bEnableCrossStreamNPCMemoryCache = true;

	/** 是否强制客户端发起的任务/好感度 Server RPC 必须通过服务端当前权威对话上下文预批校验 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "06_PersistenceAndNetwork",
		meta = (DisplayName = "强制客户端 RPC 权威对话上下文校验"))
	bool bEnforceDialogueContextForClientRPCs = true;
};

/**
 * SimpleDialogue_Quest 全局配置预设数据资产 (UPrimaryDataAsset)。
 * 支持在项目中保存多套叙事与任务系统预设（如写实硬核预设、街机爽快预设、极简性能预设）并在编译期或运行时动态切换。
 */
UCLASS(BlueprintType, meta = (DisplayName = "SimpleDialogue_Quest Config Data Asset"))
class SIMPLEDIALOGUE_QUEST_API USDQ_ConfigDataAsset : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** 预设展示名称 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Preset")
	FText PresetDisplayName;

	/** 完整功能开关与全局倍率配置 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", meta = (ShowOnlyInnerProperties))
	FSDQ_FeatureConfig Config;

	virtual FPrimaryAssetId GetPrimaryAssetId() const override
	{
		return FPrimaryAssetId(TEXT("SDQ_ConfigDataAsset"), GetFName());
	}

	/** 构建硬核写实叙事预设（禁用顺向跳步与背包存量预扫描、收紧非阻塞距离与限时、强化负向好感度惩罚） */
	UFUNCTION(BlueprintCallable, Category = "SimpleDialogue_Quest|Settings")
	static USDQ_ConfigDataAsset* MakeRealisticPreset(UObject* Outer = nullptr);

	/** 构建街机爽快预设（双倍打字速度、零选项延迟、双倍好感度收益与任务奖励、宽松阶段限时） */
	UFUNCTION(BlueprintCallable, Category = "SimpleDialogue_Quest|Settings")
	static USDQ_ConfigDataAsset* MakeArcadePreset(UObject* Outer = nullptr);

	/** 构建极简性能预设（关闭打字机定时器直出文本、关闭地图反射桥接、拉长 UI 倒计时刷新周期） */
	UFUNCTION(BlueprintCallable, Category = "SimpleDialogue_Quest|Settings")
	static USDQ_ConfigDataAsset* MakeMinimalPerformancePreset(UObject* Outer = nullptr);
};
