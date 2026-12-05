// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "CCB_AnimNotifyState_AttackWindow.generated.h"

/**
 * 蒙太奇攻击判定窗口通知状态：
 * 在动画播放期间于权威端驱动 UCCB_CombatComponent 的 Open / Tick / Close 攻击窗口，
 * 支持近战逐帧增量扫掠判定与多段窗口索引。
 */
UCLASS(meta=(DisplayName="CCB Attack Window"))
class CORECOMBAT_API UAnimNotifyState_CCB_AttackWindow : public UAnimNotifyState
{
	GENERATED_BODY()

public:
	/** 对应近战配置中的窗口索引（从 0 开始） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Attack Window", meta=(ClampMin="0"))
	int32 WindowIndex = 0;

	virtual void NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
		float TotalDuration, const FAnimNotifyEventReference& EventReference) override;
	virtual void NotifyTick(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
		float FrameDeltaTime, const FAnimNotifyEventReference& EventReference) override;
	virtual void NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
		const FAnimNotifyEventReference& EventReference) override;
	virtual FString GetNotifyName_Implementation() const override;
};
