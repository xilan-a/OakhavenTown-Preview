// Copyright Vinipi Studios 2024. All rights reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "UObject/SoftObjectPtr.h"
#include "EI_ConfigDataAsset.generated.h"

class UEI_InteractionKey;
class UFont;
class UUserWidget;

/**
 * ExampleInteraction 全局功能开关与调节参数结构体 (FEI_FeatureConfig)。
 * 由 UEI_InteractionSettings (UDeveloperSettings) 与 UEI_ConfigDataAsset (UPrimaryDataAsset) 共享，
 * 按功能域划分为 6 大子分类，所有开关与倍率 100% 接入底层组件与子系统执行链路。
 */
USTRUCT(BlueprintType)
struct EXAMPLEINTERACTION_API FEI_FeatureConfig
{
	GENERATED_BODY()

	FEI_FeatureConfig();

	// ============================================================================
	// 01_Defaults: 全局默认资产与按键回退
	// ============================================================================

	/** 默认交互按键资产（当可交互物未显式指定按键时回退使用） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "01_Defaults",
		meta = (ToolTip = "Fallback interaction key used when an interactable has no explicit key configured."))
	TSoftObjectPtr<UEI_InteractionKey> DefaultInteractionKey;

	/** 默认交互提示浮窗控件类（当可交互物或 AutoBridge 未显式指定 WidgetClass 时回退使用） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "01_Defaults",
		meta = (ToolTip = "Fallback prompt widget class used when an interactable or AutoBridge has no explicit widget class configured."))
	TSoftClassPtr<UUserWidget> DefaultPromptWidgetClass;

	/** 当本地 EnhancedInput 子系统未映射交互 InputAction 时，是否自动动态映射默认回退按键（E 键） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "01_Defaults",
		meta = (ToolTip = "Automatically map fallback key 'E' when the interaction InputAction has no active key mapping in EnhancedInputLocalPlayerSubsystem."))
	bool bEnableDynamicDefaultKeyMapping = true;

	// ============================================================================
	// 02_Detection: 空间感知、视线遮挡与扇区过滤
	// ============================================================================

	/** 全局交互感知检测总开关（关闭后所有 Interactor 停止扫描并清空当前悬停与浮窗） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_Detection",
		meta = (ToolTip = "Master switch for interaction detection. When false, interactors clear current hover/overlap states and skip detection queries."))
	bool bEnableInteractionDetection = true;

	/** 全局检测距离与感知盒尺寸缩放倍率 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_Detection",
		meta = (ClampMin = "0.1", ClampMax = "5.0", UIMin = "0.1", UIMax = "5.0",
			ToolTip = "Global multiplier applied to DetectionBoxForwardOffset and DetectionBoxHalfExtent."))
	float DetectionRangeScale = 1.0f;

	/** 全局检测间隔缩放倍率（>1 降低检测频率节省 CPU，<1 提高检测采样率） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_Detection",
		meta = (ClampMin = "0.1", ClampMax = "10.0", UIMin = "0.1", UIMax = "10.0",
			ToolTip = "Global multiplier applied to DetectionFrequency interval."))
	float DetectionFrequencyScale = 1.0f;

	/** 全局视线遮挡射线检测开关（关闭后忽略墙体遮挡射线测试） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_Detection",
		meta = (ToolTip = "Global switch for line-of-sight occlusion traces between interactor and target."))
	bool bEnableLineOfSightCheck = true;

	/** 全局交互方位角扇区过滤开关（关闭后忽略 MaxInteractionAngle / MaxPromptVisibleAngle 限制，允许 360 度交互） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_Detection",
		meta = (ToolTip = "Global switch for directional interaction cone and prompt visibility cone checks."))
	bool bEnableDirectionalConeCheck = true;

	/** 全局纯接口 Actor (IEI_InteractableInterface) 动态生成瞬态 AutoBridge 组件开关 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_Detection",
		meta = (ToolTip = "Enable automatic transient UEI_InteractableComponent bridging for pure IEI_InteractableInterface actors."))
	bool bEnableAutoBridgeForPureInterfaceActors = true;

	// ============================================================================
	// 03_Interaction: 交互执行、时长/冷却/衰减倍率与多阶段生命周期
	// ============================================================================

	/** 全局长按/读条交互所需时长缩放倍率 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_Interaction",
		meta = (ClampMin = "0.05", ClampMax = "10.0", UIMin = "0.05", UIMax = "10.0",
			ToolTip = "Global multiplier applied to InteractionDuration for Hold, PressAndHold, HoldWithDecay, Mash, and TimedWindow."))
	float GlobalDurationScale = 1.0f;

	/** 全局交互冷却时长 (DelayBetweenInteraction) 缩放倍率（0 表示零冷却） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_Interaction",
		meta = (ClampMin = "0.0", ClampMax = "10.0", UIMin = "0.0", UIMax = "10.0",
			ToolTip = "Global multiplier applied to DelayBetweenInteraction cooldowns."))
	float GlobalCooldownScale = 1.0f;

	/** 全局 HoldWithDecay 与 Mash 进度衰减速率缩放倍率 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_Interaction",
		meta = (ClampMin = "0.0", ClampMax = "10.0", UIMin = "0.0", UIMax = "10.0",
			ToolTip = "Global multiplier applied to DecayRate in HoldWithDecay and Mash modes."))
	float GlobalDecayRateScale = 1.0f;

	/** 全局 RequiredInteractorTags / BlockedInteractorTags 标签准入过滤开关 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_Interaction",
		meta = (ToolTip = "Enable GameplayTag requirement and block filtering on interactors."))
	bool bEnableGameplayTagFiltering = true;

	/** 全局单目标多动作子选项 (InteractionOptions) 开关 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_Interaction",
		meta = (ToolTip = "Enable multi-action contextual options (InteractionOptions cycling and per-option overrides)."))
	bool bEnableMultiActionOptions = true;

	/** 全局多阶段表现延时（Aligning / Starting / Completing / Aborting 阶段计时器）开关 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_Interaction",
		meta = (ToolTip = "Enable Aligning, Starting, Completing, and Aborting phase duration timers. When false, transitions advance immediately."))
	bool bEnablePhaseLifecycleDelays = true;

	// ============================================================================
	// 04_QTEAndAnimation: QTE 判定、子弹时间与蒙太奇动画擦除
	// ============================================================================

	/** 全局蒙太奇进度擦除 (Animation Scrubbing) 开关 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_QTEAndAnimation",
		meta = (ToolTip = "Enable montage animation scrubbing driven by interaction progress."))
	bool bEnableAnimationScrubbing = true;

	/** 全局动画通知 QTE 窗口 (UEI_AnimNotifyState_QTEWindow) 开关 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_QTEAndAnimation",
		meta = (ToolTip = "Enable montage-driven QTE windows via UEI_AnimNotifyState_QTEWindow."))
	bool bEnableAnimNotifyQTE = true;

	/** 全局 QTE 动画通知时间膨胀（子弹时间）开关 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_QTEAndAnimation",
		meta = (ToolTip = "Allow UEI_AnimNotifyState_QTEWindow to apply global time dilation when bEnableTimeDilation is set on the notify."))
	bool bEnableQTETimeDilation = true;

	/** 全局 QTE 连打 (EIT_Mash) 单次按压进度步进缩放倍率 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_QTEAndAnimation",
		meta = (ClampMin = "0.1", ClampMax = "10.0", UIMin = "0.1", UIMax = "10.0",
			ToolTip = "Global multiplier applied to MashIncrement per press in EIT_Mash mode."))
	float GlobalMashIncrementScale = 1.0f;

	// ============================================================================
	// 05_NetworkAndAntiCheat: 多人同步、客户端预测与服务端权威反作弊
	// ============================================================================

	/** 全局客户端即时表现预测 (OnPredictedInteract / PredictInteract) 开关 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_NetworkAndAntiCheat",
		meta = (ToolTip = "Enable client-side immediate prediction callbacks before server RPC confirmation."))
	bool bEnableClientPrediction = true;

	/** 全局服务端并发占用互斥锁开关（关闭后允许多人同时交互同一目标） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_NetworkAndAntiCheat",
		meta = (ToolTip = "Enable server-authoritative exclusive occupancy locking on interactables and pure interface actors."))
	bool bEnableServerOccupancyLock = true;

	/** 全局服务端远端客户端长按/连打/时机窗口防作弊时长校验开关 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_NetworkAndAntiCheat",
		meta = (ToolTip = "Enable server-side hold duration, mash frequency, and timed window anti-cheat validation for remote clients."))
	bool bEnableServerHoldDurationValidation = true;

	/** 服务端距离反作弊容差 (ServerValidationSlack) 全局缩放倍率 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_NetworkAndAntiCheat",
		meta = (ClampMin = "0.0", ClampMax = "5.0", UIMin = "0.0", UIMax = "5.0",
			ToolTip = "Global multiplier applied to ServerValidationSlack during server reachability verification."))
	float ServerValidationSlackScale = 1.0f;

	/** 世界子系统过期冷却记录自动清理阈值（秒） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_NetworkAndAntiCheat",
		meta = (ClampMin = "5.0", ClampMax = "3600.0", UIMin = "5.0", UIMax = "3600.0",
			ToolTip = "Maximum age in seconds before stale interaction cooldown records are purged in UEI_InteractionWorldSubsystem."))
	float StaleRecordCleanMaxAgeSeconds = 60.0f;

	// ============================================================================
	// 06_UIAndDebug: 交互浮窗 Presenter 与调试可视化
	// ============================================================================

	/** 全局交互提示浮窗 Presenter 总开关 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "06_UIAndDebug",
		meta = (ToolTip = "Master switch for presenting the floating interaction prompt widget."))
	bool bEnableInteractionPromptUI = true;

	/** 全局提示浮窗弹出延迟与淡入淡出时长缩放倍率（0 表示立即弹出/隐藏无渐变） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "06_UIAndDebug",
		meta = (ClampMin = "0.0", ClampMax = "5.0", UIMin = "0.0", UIMax = "5.0",
			ToolTip = "Global multiplier applied to InteractionPromptShowDelay, FadeInDuration, and FadeOutDuration."))
	float PromptFadeDurationScale = 1.0f;

	/** 全局强制开启交互检测调试线绘制（无需逐个修改组件上的 bShowDebugTraces） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "06_UIAndDebug",
		meta = (ToolTip = "Force-enable detection debug box and hover sphere drawing across all interactors."))
	bool bForceShowDebugTraces = false;

	/** 可选的交互提示中文字体兜底资产（仅当 TextBlock 未配置有效字体时回退，严禁运行期篡改磁盘字体资产） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "UI",
		meta = (ToolTip = "Optional fallback Chinese UFont used by UEI_PromptUserWidget when a TextBlock has no valid font configured."))
	TSoftObjectPtr<UFont> FallbackChineseFont;

	static const TCHAR* GetDefaultInteractionKeyPath();
	static const TCHAR* GetDefaultPromptWidgetClassPath();
	static const TCHAR* GetDefaultFallbackChineseFontPath();
};

/**
 * ExampleInteraction 全局配置预设数据资产 (UPrimaryDataAsset)。
 * 支持在项目中保存多套交互预设（如写实拟真预设、街机快节奏预设、极简性能预设）并在 Project Settings 或运行时动态切换。
 */
UCLASS(BlueprintType, meta = (DisplayName = "EI Config Data Asset"))
class EXAMPLEINTERACTION_API UEI_ConfigDataAsset : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UEI_ConfigDataAsset();

	/** 预设包含的完整功能开关与全局调节参数 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Config", meta = (ShowOnlyInnerProperties))
	FEI_FeatureConfig Config;

	virtual FPrimaryAssetId GetPrimaryAssetId() const override;
};
