// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Types/CCB_CombatTypes.h"
#include "Types/CCB_MeleeTypes.h"

/**
 * 近战窗口式执行器 (纯 C++ 执行器，服务于管线 Targeting 阶段多次调度)
 * 职责：
 * 1. 窗口起止判定
 * 2. 烘焙轨迹插值与微步长子步进防穿透 (Anti-Tunneling)
 * 3. 静态世界阻挡 (Static World Obstruction)
 * 4. 每次挥击去重 (Per-Swing Deduplication)
 */
class CORECOMBAT_API FCCB_MeleeWindowExecutor
{
public:
	FCCB_MeleeWindowExecutor();

	void BeginSwing(const FCCB_MeleeAttackProfile& InProfile, const FTransform& AttackerRootTransform);
	void AdvanceToTimeWithoutHits(float TargetTimeSeconds, const FTransform& AttackerRootTransform);
	void EndSwing();

	bool IsActive() const { return bIsActive; }
	float GetCurrentTime() const { return ElapsedTimeSeconds; }
	const FCCB_MeleeAttackProfile& GetProfile() const { return Profile; }
	const FCCB_MeleeSwingRegistry& GetRegistry() const { return SwingRegistry; }

	/**
	 * 纯数学步进测试：给定一段挥击轨迹中的移动，验证是否命中候选位置点列表，抗高速穿透并执行去重
	 * @param StartTrace 采样起点 (世界坐标)
	 * @param EndTrace 采样终点 (世界坐标)
	 * @param Radius 探测形状半径
	 * @param CandidatePoints 候选目标点列表 (例如角色中心/部位)
	 * @param OutHitIndices 命中的候选点索引
	 * @return 命中的有效数量
	 */
	static int32 SweepSubsteppedSegmentPoints(
		const FVector& StartTrace,
		const FVector& EndTrace,
		float Radius,
		const TArray<FVector>& CandidatePoints,
		TArray<int32>& OutHitIndices);

	/**
	 * 执行单步窗口推进 (Tick)
	 * @param DeltaSeconds 步进时间
	 * @param AttackerRootTransform 当前攻击者世界变换
	 * @param World 上下文世界
	 * @param AttackerActor 攻击者 Actor
	 * @param CandidateTargets 候选目标列表
	 * @param OutHits 当帧新产生的增量命中结果列表
	 * @return 当帧是否有新命中
	 */
	bool StepWindow(
		float DeltaSeconds,
		const FTransform& AttackerRootTransform,
		UWorld* World,
		AActor* AttackerActor,
		const TArray<AActor*>& CandidateTargets,
		TArray<FCCB_ValidatedHit>& OutHits);

private:
	FCCB_MeleeAttackProfile Profile;
	FCCB_MeleeSwingRegistry SwingRegistry;

	FVector PreviousTraceLocation = FVector::ZeroVector;
	bool bHasPreviousLocation = false;
	float ElapsedTimeSeconds = 0.0f;
	bool bIsActive = false;
};
