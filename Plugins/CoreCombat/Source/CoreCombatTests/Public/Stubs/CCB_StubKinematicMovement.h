// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/NoExportTypes.h"
#include "Ports/CCB_MovementPort.h"
#include "CCB_StubKinematicMovement.generated.h"

/**
 * 运动学桩对象：实现端口 F-1 与 F-2，用于 CI 单测、射击场靶标及 AI 确定性测试
 * 无网络预测与物理复杂依赖，行为 100% 确定
 */
UCLASS(BlueprintType)
class CORECOMBATTESTS_API UCCB_StubKinematicMovement : public UObject, public ICCB_MovementFactsInterface, public ICCB_MovementActuatorInterface
{
	GENERATED_BODY()

public:
	// ========================================================================
	// ICCB_MovementFactsInterface 接口实现
	// ========================================================================
	virtual FCCB_MovementFacts GetFacts() const override;
	virtual FCCB_MovementFacts GetFactsAtTime(float ServerTimeMs) const override;
	virtual bool IsResimulating() const override;

	// ========================================================================
	// ICCB_MovementActuatorInterface 接口实现
	// ========================================================================
	virtual bool ApplyCombatProfile(const FCCB_MovementCombatProfile& Profile, int32 Revision) override;
	virtual int64 RequestMovementEffect(const FCCB_MovementEffectRequest& Request) override;
	virtual void CancelMovementEffect(int64 EffectId) override;

	// ========================================================================
	// 测试桩驱动与状态核验辅助
	// ========================================================================
	void SetMockFacts(const FCCB_MovementFacts& InFacts);
	void SetResimulating(bool bInResim) { bIsResimulating = bInResim; }
	void AdvanceSimulationStep(float DeltaSeconds, const FVector& NewVelocity);

	/** R16 幂等性测试辅助：尝试消费带帧号的事件，已处理过的帧号返回 false */
	bool TryConsumeSimEvent(int64 SimFrame);

	const FCCB_MovementCombatProfile& GetAppliedProfile() const { return AppliedProfile; }
	int32 GetAppliedRevision() const { return AppliedRevision; }
	int32 GetActiveEffectCount() const { return ActiveEffects.Num(); }

private:
	UPROPERTY()
	FCCB_MovementFacts CurrentFacts;

	UPROPERTY()
	FCCB_MovementCombatProfile AppliedProfile;

	int32 AppliedRevision = 0;
	bool bIsResimulating = false;
	float CurrentServerTimeMs = 0.0f;

	struct FFactHistoryEntry
	{
		float TimeMs;
		FCCB_MovementFacts Facts;
	};
	TArray<FFactHistoryEntry> HistoryBuffer;

	TMap<int64, FCCB_MovementEffectRequest> ActiveEffects;
	int64 NextEffectId = 1;
	TSet<int64> ConsumedSimFrames;
};
