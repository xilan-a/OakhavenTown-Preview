// Copyright Vinipi Studios 2024. All rights reserved.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "Types/EI_InteractableData.h"
#include "EI_AnimNotifyState_QTEWindow.generated.h"

class UEI_InteractableComponent;
class UEI_InteractorComponent;
class UEI_InteractionKey;

/**
 * 3A 工业级 QTE 时机判定窗口动画通知状态 (AnimNotifyState)。
 * 可在 Montage 或 Sequence 中精准配置 QTE 窗口区间，驱动 UI 与动画帧同步；
 * 运行期每网格状态与单机时间膨胀栈全部下沉至 UEI_InteractionWorldSubsystem，杜绝资产级共享状态污染。
 */
UCLASS(meta = (DisplayName = "EI QTE Timed Window"))
class EXAMPLEINTERACTION_API UEI_AnimNotifyState_QTEWindow : public UAnimNotifyState
{
	GENERATED_BODY()

public:
	UEI_AnimNotifyState_QTEWindow();

#if WITH_EDITOR
	virtual bool ShouldFireInEditor() override { return false; }
#endif

	virtual void NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration, const FAnimNotifyEventReference& EventReference) override;
	virtual void NotifyTick(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float FrameDeltaTime, const FAnimNotifyEventReference& EventReference) override;
	virtual void NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "QTE|Window", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float TimedWindowStart = 0.4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "QTE|Window", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float TimedWindowEnd = 0.85f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "QTE|Window", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float TimedSweetSpotStart = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "QTE|Window", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float TimedSweetSpotEnd = 0.7f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "QTE|TimeDilation")
	bool bEnableTimeDilation = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "QTE|TimeDilation", meta = (EditCondition = "bEnableTimeDilation", ClampMin = "0.05", ClampMax = "1.0"))
	float CustomTimeDilation = 0.25f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "QTE|MontageBranching")
	FName SuccessSectionName = TEXT("QTE_Success");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "QTE|MontageBranching")
	FName FailSectionName = TEXT("QTE_Fail");

	// 3A 工业级演进：支持在播片/Notify 中自由指定交互模式、专属按键与提示文本
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "QTE|Mode")
	EEI_InteractionType OverrideInteractionType = EEI_InteractionType::EIT_TimedWindow;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "QTE|Key")
	TObjectPtr<UEI_InteractionKey> OverrideKey = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "QTE|UI")
	FText OverridePromptText;

	float GetCurrentProgress(const USkeletalMeshComponent* MeshComp = nullptr) const;
	bool IsQTECompleted(const USkeletalMeshComponent* MeshComp = nullptr) const;
};
