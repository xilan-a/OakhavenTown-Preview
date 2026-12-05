// Copyright Vinipi Studios 2024. All rights reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "GameplayTagContainer.h"
#include "EI_InteractableData.generated.h"

class UEI_InteractionKey;
class UUserWidget;
class UAnimMontage;
class USkeletalMeshComponent;

// 修正：移除遗留的 ScriptName="Damage_Type" 错误元数据，确保在蓝图/Python 反射命名正确
UENUM(BlueprintType)
enum class EEI_InteractionType : uint8
{
	EIT_Press UMETA(DisplayName="Press", ToolTip="Trigger immediately when the interaction key is pressed."),
	EIT_Hold UMETA(DisplayName="Hold", ToolTip="Trigger after holding the interaction key for InteractionDuration seconds."),
	EIT_PressAndHold UMETA(DisplayName="Press And Hold", ToolTip="Release before PressInteractionThreshold to trigger Press. Hold until InteractionDuration to trigger Hold. Releasing between the two thresholds triggers nothing."),
	EIT_HoldWithDecay UMETA(DisplayName="Hold With Decay", ToolTip="3A 工业级演进：松开按键后进度按 DecayRate 缓慢回退，支持阀门/拉杆/救援类持续交互。"),
	EIT_Mash UMETA(DisplayName="Mash", ToolTip="QTE 高频连打模式：每次按键增加 MashIncrement，进度随时间按 DecayRate 衰减，达到 1.0 成功，归 0 失败。"),
	EIT_TimedWindow UMETA(DisplayName="Timed Window", ToolTip="QTE 时机判定校准模式：在指定时间窗口内按键，支持完美区间判定。")
};

UENUM(BlueprintType)
enum class EEI_InteractionTriggerType : uint8
{
	EITT_Press UMETA(DisplayName="Press"),
	EITT_Hold UMETA(DisplayName="Hold"),
	// 3A 工业级演进：细分 QTE 与时机判定触发类型
	EITT_MashSuccess UMETA(DisplayName="Mash Success"),
	EITT_MashFail UMETA(DisplayName="Mash Fail"),
	EITT_TimedSuccess UMETA(DisplayName="Timed Success"),
	EITT_TimedSweetSpot UMETA(DisplayName="Timed Sweet Spot"),
	EITT_TimedFail UMETA(DisplayName="Timed Fail")
};

UENUM(BlueprintType)
enum class EEI_InteractionPhase : uint8
{
	Idle UMETA(DisplayName="Idle"),
	Aligning UMETA(DisplayName="Aligning", ToolTip="阶段1：通过 Motion Warping / 对位点平滑吸附与转向交互目标"),
	Starting UMETA(DisplayName="Starting", ToolTip="阶段2：播放进场动画/切入交互镜头"),
	ActiveLoop UMETA(DisplayName="Active Loop", ToolTip="阶段3：长按读条 / 连打 QTE / 时机校准循环"),
	Completing UMETA(DisplayName="Completing", ToolTip="阶段4：交互成功收尾动画/播片"),
	Aborting UMETA(DisplayName="Aborting", ToolTip="阶段5：中途松手或失败的退场还原动画"),
	Cooldown UMETA(DisplayName="Cooldown", ToolTip="阶段6：交互完成后的冷却锁定阶段")
};

UENUM(BlueprintType)
enum class EEI_DetectionMode : uint8
{
	DM_CameraProximity UMETA(DisplayName="Camera Proximity", ToolTip="基于相机的检测：以玩家相机前向为中心做 Trace，适合第一人称或需要“准星对准”的玩法。"),
	DM_CharacterProximity UMETA(DisplayName="Character Proximity", ToolTip="基于角色的检测：以 Pawn/Character 前方做 Trace，适合第三人称。")
};

UENUM(BlueprintType)
enum class EEI_MontagePlayMode : uint8
{
	None UMETA(DisplayName="None"),
	OnPressOrComplete UMETA(DisplayName="On Press Or Complete"),
	DuringActiveLoop UMETA(DisplayName="During Active Loop"),
	ScrubByProgress UMETA(DisplayName="Scrub By Progress")
};

USTRUCT(BlueprintType)
struct EXAMPLEINTERACTION_API FEI_RuntimeQTEParams
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "QTE")
	EEI_InteractionType InteractionType = EEI_InteractionType::EIT_TimedWindow;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "QTE")
	float TotalDuration = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "QTE")
	float TimedWindowStart = 0.4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "QTE")
	float TimedWindowEnd = 0.85f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "QTE")
	float TimedSweetSpotStart = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "QTE")
	float TimedSweetSpotEnd = 0.7f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "QTE")
	TObjectPtr<UEI_InteractionKey> OverrideKey = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "QTE")
	FText OverridePromptText;

	UPROPERTY(Transient)
	TWeakObjectPtr<USkeletalMeshComponent> MeshComp = nullptr;

	UPROPERTY(Transient)
	TWeakObjectPtr<UAnimMontage> Montage = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "QTE")
	FName SuccessSectionName = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "QTE")
	FName FailSectionName = NAME_None;

	void GetSanitizedTimedWindowBounds(float& OutWindowStart, float& OutWindowEnd, float& OutSweetSpotStart, float& OutSweetSpotEnd) const;
};

USTRUCT(BlueprintType)
struct EXAMPLEINTERACTION_API FEI_InteractionOption
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Interaction|Option",
		meta = (Categories = "Interaction.Action", ToolTip = "GameplayTag identifying this action option (e.g. Interaction.Action.Open, Interaction.Action.Lockpick)."))
	FGameplayTag OptionTag;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Interaction|Option")
	FText DisplayText = FText::GetEmpty();

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Interaction|Option")
	TSoftObjectPtr<UEI_InteractionKey> InteractionKey;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Interaction|Option")
	EEI_InteractionType InteractionType = EEI_InteractionType::EIT_Press;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Interaction|Option",
		meta = (ClampMin = "0.0", ToolTip = "独立长按时长（秒）。当 InteractionType 为 Hold 时生效；若为 0 则回退至主 InteractableData.InteractionDuration。"))
	float InteractionDuration = 0.0f;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Interaction|Option",
		meta = (ClampMin = "0.0", ToolTip = "独立连打步进量。若为 0 则回退至主 InteractableData.MashIncrement。"))
	float MashIncrement = 0.0f;

	bool operator==(const FEI_InteractionOption& Other) const;
	bool operator!=(const FEI_InteractionOption& Other) const { return !(*this == Other); }
};

USTRUCT(BlueprintType)
struct EXAMPLEINTERACTION_API FEI_InteractionQueryResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Interaction")
	bool bCanInteract = true;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Interaction",
		meta = (ToolTip = "不可交互时是否仍显示灰色/带锁提示"))
	bool bShowPromptWhenLocked = true;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Interaction",
		meta = (ToolTip = "拒绝原因文本，如'需要生锈的钥匙'或'冷却中'"))
	FText DenyReasonText = FText::GetEmpty();
};

enum EEI_KeyOverrideFlag : uint8
{
	EI_KEYFLAG_None       = 0,
	EI_KEYFLAG_Override   = 1 << 0,
	EI_KEYFLAG_AutoChain  = 1 << 1,
	EI_KEYFLAG_Repeat     = 1 << 2,
	EI_KEYFLAG_Consume    = 1 << 3
};

USTRUCT(BlueprintType)
struct EXAMPLEINTERACTION_API FEI_InteractableData : public FTableRowBase
{
	GENERATED_BODY()

public:
	FEI_InteractableData();

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Widget",
		meta = (ToolTip = "Main prompt text shown by the interaction widget."))
	FText DisplayText = FText::GetEmpty();

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Widget",
		meta = (ToolTip = "Secondary prompt text shown by the interaction widget."))
	FText TooltipText = FText::GetEmpty();

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Widget",
		meta = (ToolTip = "Optional widget class override for this interactable. If null, component's WidgetClass or global default is used."))
	TSoftClassPtr<UUserWidget> OverrideWidgetClass;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Interaction",
		meta = (ToolTip = "Interaction key asset used to resolve the input action shown by the prompt."))
	TSoftObjectPtr<UEI_InteractionKey> InteractionKey;

	/** 内部复制用按键行为覆盖位掩码（请通过 SetKeyOverride / ClearKeyOverride 访问） */
	UPROPERTY()
	uint8 ReplicatedKeyFlags = 0;

	FORCEINLINE bool HasKeyOverride() const { return (ReplicatedKeyFlags & EI_KEYFLAG_Override) != 0; }
	FORCEINLINE bool GetKeyAutoChain() const { return (ReplicatedKeyFlags & EI_KEYFLAG_AutoChain) != 0; }
	FORCEINLINE bool GetKeyRepeat() const { return (ReplicatedKeyFlags & EI_KEYFLAG_Repeat) != 0; }
	FORCEINLINE bool GetKeyConsume() const { return (ReplicatedKeyFlags & EI_KEYFLAG_Consume) != 0; }

	void SetKeyOverride(bool bAutoChain, bool bRepeat, bool bConsume)
	{
		ReplicatedKeyFlags = EI_KEYFLAG_Override;
		if (bAutoChain) ReplicatedKeyFlags |= EI_KEYFLAG_AutoChain;
		if (bRepeat) ReplicatedKeyFlags |= EI_KEYFLAG_Repeat;
		if (bConsume) ReplicatedKeyFlags |= EI_KEYFLAG_Consume;
	}

	void ClearKeyOverride()
	{
		ReplicatedKeyFlags = EI_KEYFLAG_None;
	}

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Interaction",
		meta = (ToolTip = "Press triggers immediately. Hold requires InteractionDuration seconds. PressAndHold distinguishes short release from completed hold."))
	EEI_InteractionType InteractionType = EEI_InteractionType::EIT_Hold;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Interaction",
		meta = (ClampMin = "0.0", ToolTip = "Required hold time in seconds. Ignored by Press interactions."))
	float InteractionDuration = 1.f;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Interaction",
		meta = (ClampMin = "0.0", ToolTip = "PressAndHold only: releasing before this many seconds triggers Press. Releasing after this threshold but before InteractionDuration triggers nothing."))
	float PressInteractionThreshold = 0.2f;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Interaction",
		meta = (ClampMin = "0.0", ToolTip = "Cooldown in seconds before this interactable can complete another interaction."))
	float DelayBetweenInteraction = 0.5f;

	// 3A 工业级生命周期表现持续时长
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Interaction|Phase",
		meta = (ClampMin = "0.0", ToolTip = "Aligning 对位阶段表现持续时长（秒）。> 0 时保持 Aligning 阶段并在到期后转入 Starting 或 ActiveLoop。"))
	float AligningPhaseDuration = 0.f;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Interaction|Phase",
		meta = (ClampMin = "0.0", ToolTip = "Starting 进场阶段表现持续时长（秒）。> 0 时保持 Starting 阶段并在到期后转入 ActiveLoop。"))
	float StartingPhaseDuration = 0.f;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Interaction|Phase",
		meta = (ClampMin = "0.0", ToolTip = "Completing 收尾阶段表现持续时长（秒）。> 0 时保持 Completing 阶段并在到期后自动提交冷却进入 Cooldown 或 Idle。"))
	float CompletionPhaseDuration = 0.f;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Interaction|Phase",
		meta = (ClampMin = "0.0", ToolTip = "Aborting 失败/退场阶段表现持续时长（秒）。> 0 时保持 Aborting 阶段并在到期后自动恢复 Idle。"))
	float AbortPhaseDuration = 0.f;

	// 3A 工业级动画蒙太奇配置
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Interaction|Animation",
		meta = (ToolTip = "交互发起者（角色）播放的动画蒙太奇"))
	TSoftObjectPtr<UAnimMontage> InteractorMontage;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation")
	EEI_MontagePlayMode MontagePlayMode = EEI_MontagePlayMode::OnPressOrComplete;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation")
	FName InteractorMontageSection = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation", meta = (ClampMin = "0.1"))
	float InteractorMontagePlayRate = 1.0f;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Interaction|Animation",
		meta = (ToolTip = "交互目标播放的动画蒙太奇"))
	TSoftObjectPtr<UAnimMontage> InteractableMontage;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Interaction|Animation",
		meta = (ToolTip = "是否由交互进度百分比驱动蒙太奇动画帧擦除 (Animation Scrubbing)"))
	bool bEnableAnimationScrubbing = false;

	FORCEINLINE EEI_MontagePlayMode GetEffectiveMontagePlayMode() const
	{
		return bEnableAnimationScrubbing ? EEI_MontagePlayMode::ScrubByProgress : MontagePlayMode;
	}

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Interaction|Animation",
		meta = (ClampMin = "0.0", ToolTip = "蒙太奇动画擦除起始位置（秒）"))
	float ScrubStartTime = 0.f;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Interaction|Animation",
		meta = (ClampMin = "0.0", ToolTip = "蒙太奇动画擦除结束位置（秒）。0 表示使用蒙太奇有效总长度。"))
	float ScrubEndTime = 0.f;

	// 3A 工业级 QTE 与阻尼回退配置
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Interaction|QTE",
		meta = (ClampMin = "0.0", ToolTip = "HoldWithDecay 与 Mash 模式下的每秒进度衰减速率 (例如 0.5/s)。"))
	float DecayRate = 0.5f;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Interaction|QTE",
		meta = (ClampMin = "0.0", ToolTip = "Mash 连打模式下每次有效按压增加的进度量 (例如 0.15)。"))
	float MashIncrement = 0.15f;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Interaction|QTE",
		meta = (ClampMin = "0.0", ToolTip = "Mash 连打允许的最大点击频率 (次/秒)，防宏/脚本作弊。0 为不限制。"))
	float MaxMashFrequency = 15.f;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Interaction|QTE",
		meta = (ClampMin = "0.0", ClampMax = "1.0", ToolTip = "TimedWindow 判定窗口起始比例 [0.0, 1.0]。"))
	float TimedWindowStart = 0.4f;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Interaction|QTE",
		meta = (ClampMin = "0.0", ClampMax = "1.0", ToolTip = "TimedWindow 判定窗口结束比例 [0.0, 1.0]。"))
	float TimedWindowEnd = 0.85f;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Interaction|QTE",
		meta = (ClampMin = "0.0", ClampMax = "1.0", ToolTip = "TimedWindow 完美判定 (Sweet Spot) 起始比例 [0.0, 1.0]。"))
	float TimedSweetSpotStart = 0.6f;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Interaction|QTE",
		meta = (ClampMin = "0.0", ClampMax = "1.0", ToolTip = "TimedWindow 完美判定 (Sweet Spot) 结束比例 [0.0, 1.0]。"))
	float TimedSweetSpotEnd = 0.7f;

	// 3A 工业级 GAS / GameplayTag 过滤规则（允许配置角色通用状态如 State, Status, GameplayTags 等，不锁死在 Interaction）
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Interaction|Tags",
		meta = (Categories = "Interaction,State,Status,Ability", ToolTip = "交互发起者必须具备的所有标签。若发起者缺少任意标签则禁止交互。"))
	FGameplayTagContainer RequiredInteractorTags;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Interaction|Tags",
		meta = (Categories = "Interaction,State,Status,Ability", ToolTip = "交互发起者禁止具备的标签。若发起者拥有任意阻止标签则禁止交互。"))
	FGameplayTagContainer BlockedInteractorTags;

	// 3A 工业级特性：单目标多动作交互选项列表 (Contextual Action List)
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Interaction|Options",
		meta = (ToolTip = "多动作交互选项列表，适用于单目标多交互动作（如按E开箱/长按R扛起/按F骇入）。"))
	TArray<FEI_InteractionOption> InteractionOptions;

	void GetSanitizedTimedWindowBounds(float& OutWindowStart, float& OutWindowEnd, float& OutSweetSpotStart, float& OutSweetSpotEnd) const;

	bool operator==(const FEI_InteractableData& Other) const;
	bool operator!=(const FEI_InteractableData& Other) const { return !(*this == Other); }

	const FEI_InteractionOption* FindOptionByTag(const FGameplayTag& InOptionTag) const
	{
		if (!InOptionTag.IsValid()) return nullptr;
		for (const FEI_InteractionOption& Opt : InteractionOptions)
		{
			if (Opt.OptionTag == InOptionTag) return &Opt;
		}
		return nullptr;
	}

	bool ApplyOptionOverrides(const FGameplayTag& InOptionTag)
	{
		const FEI_InteractionOption* Opt = FindOptionByTag(InOptionTag);
		if (!Opt) return false;
		InteractionType = Opt->InteractionType;
		if (!Opt->DisplayText.IsEmpty()) DisplayText = Opt->DisplayText;
		if (!Opt->InteractionKey.IsNull()) InteractionKey = Opt->InteractionKey;
		if (Opt->InteractionDuration > 0.f) InteractionDuration = Opt->InteractionDuration;
		if (Opt->MashIncrement > 0.f) MashIncrement = Opt->MashIncrement;
		return true;
	}
};
