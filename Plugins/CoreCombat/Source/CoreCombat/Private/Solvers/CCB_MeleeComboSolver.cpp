// Copyright Cooker Game. All Rights Reserved.

#include "Solvers/CCB_MeleeComboSolver.h"
#include "Settings/CCB_DeveloperSettings.h"

bool UCCB_MeleeComboSolver::TryBufferInput(
	FCCB_MeleeComboRuntimeState& InOutState,
	const FCCB_MeleeComboNode& CurrentNode,
	ECCB_MeleeInputType NewInput)
{
	if (!UCCB_DeveloperSettings::GetActiveConfig().TacticalMechanics.bEnableMeleeCombo) return false;
	if (!InOutState.bIsAttacking || NewInput == ECCB_MeleeInputType::None) return false;

	if (InOutState.ElapsedTime >= CurrentNode.ComboWindowStart && InOutState.ElapsedTime <= CurrentNode.ComboWindowEnd)
	{
		InOutState.BufferedInput = NewInput;
		return true;
	}

	return false;
}

void UCCB_MeleeComboSolver::StepCombo(
	FCCB_MeleeComboRuntimeState& InOutState,
	const TArray<FCCB_MeleeComboNode>& Nodes,
	const TArray<FCCB_MeleeComboEdge>& Edges,
	float DeltaTime,
	FName& OutNewNodeStarted)
{
	OutNewNodeStarted = NAME_None;
	if (!InOutState.bIsAttacking) return;
	if (!FMath::IsFinite(DeltaTime) || DeltaTime < 0.0f) return;
	if (!UCCB_DeveloperSettings::GetActiveConfig().TacticalMechanics.bEnableMeleeCombo)
	{
		InOutState.bIsAttacking = false;
		InOutState.CurrentNodeId = NAME_None;
		InOutState.BufferedInput = ECCB_MeleeInputType::None;
		return;
	}

	InOutState.ElapsedTime += DeltaTime;

	// 查找当前节点
	const FCCB_MeleeComboNode* CurrentNode = nullptr;
	for (const FCCB_MeleeComboNode& Node : Nodes)
	{
		if (Node.NodeId == InOutState.CurrentNodeId)
		{
			CurrentNode = &Node;
			break;
		}
	}

	if (!CurrentNode)
	{
		InOutState.bIsAttacking = false;
		InOutState.CurrentNodeId = NAME_None;
		return;
	}

	// 若处于输入窗口且有缓冲输入，尝试推进连招 (尊重后摇取消点 EarlyCancelTime；未配置时默认使用 ComboWindowEnd)
	const float DefaultTransitionTime = FMath::Clamp(CurrentNode->ComboWindowEnd, CurrentNode->ComboWindowStart, CurrentNode->DurationSeconds);
	const float TransitionTime = (CurrentNode->EarlyCancelTime > 0.0f) ? CurrentNode->EarlyCancelTime : DefaultTransitionTime;
	if (InOutState.BufferedInput != ECCB_MeleeInputType::None && InOutState.ElapsedTime >= TransitionTime)
	{
		for (const FCCB_MeleeComboEdge& Edge : Edges)
		{
			if (Edge.FromNodeId == InOutState.CurrentNodeId && Edge.RequiredInput == InOutState.BufferedInput)
			{
				InOutState.CurrentNodeId = Edge.ToNodeId;
				InOutState.ElapsedTime = 0.0f;
				InOutState.BufferedInput = ECCB_MeleeInputType::None;
				OutNewNodeStarted = Edge.ToNodeId;
				return;
			}
		}
	}

	// 超出总时长结束攻击
	if (InOutState.ElapsedTime >= CurrentNode->DurationSeconds)
	{
		InOutState.bIsAttacking = false;
		InOutState.CurrentNodeId = NAME_None;
		InOutState.BufferedInput = ECCB_MeleeInputType::None;
	}
}

bool UCCB_MeleeComboSolver::CheckBackstabEligibility(
	const FVector& AttackerLocation,
	const FVector& AttackerForward,
	const FVector& TargetLocation,
	const FVector& TargetForward,
	float MaxDistance,
	float BackAngleToleranceDeg)
{
	if (!FMath::IsFinite(MaxDistance) || MaxDistance <= 0.0f) return false;
	const float Dist = FVector::Dist(AttackerLocation, TargetLocation);
	if (Dist > MaxDistance) return false;

	// 使用水平 2D 向量判定背后扇区与面向角度，避免地形高差导致误判
	const FVector ToAttacker2D = (AttackerLocation - TargetLocation).GetSafeNormal2D();
	const FVector TargetBack2D = (-TargetForward).GetSafeNormal2D();
	const FVector AttackerFwd2D = AttackerForward.GetSafeNormal2D();
	if (ToAttacker2D.IsNearlyZero() || TargetBack2D.IsNearlyZero() || AttackerFwd2D.IsNearlyZero()) return false;

	// 攻击者是否位于目标背后扇区
	const float DotToBack = FVector::DotProduct(ToAttacker2D, TargetBack2D);
	const float MinCos = FMath::Cos(FMath::DegreesToRadians(FMath::Clamp(BackAngleToleranceDeg, 10.0f, 90.0f)));
	if (DotToBack < MinCos) return false;

	// 攻击者视线是否大致面向目标
	const float DotToTarget = FVector::DotProduct(AttackerFwd2D, -ToAttacker2D);
	if (DotToTarget < 0.5f) return false;

	return true;
}

float UCCB_MeleeComboSolver::ComputeHeavyChargeMultiplier(
	float HeldDuration,
	float MaxChargeDuration,
	float MaxMultiplier)
{
	const FCCB_TacticalMechanicsFeatureConfig& TacCfg = UCCB_DeveloperSettings::GetActiveConfig().TacticalMechanics;
	const float GlobalMeleeScale = FMath::Max(TacCfg.GlobalMeleeDamageScale, 0.0f);
	if (!TacCfg.bEnableMeleeCombo || MaxChargeDuration <= 0.0f || HeldDuration <= 0.0f) return GlobalMeleeScale;
	const float Clamped = FMath::Clamp(HeldDuration / MaxChargeDuration, 0.0f, 1.0f);
	return (1.0f + (MaxMultiplier - 1.0f) * Clamped) * GlobalMeleeScale;
}

void UCCB_MeleeComboSolver::StepDurability(
	FCCB_MeleeComboRuntimeState& InOutState,
	float Cost)
{
	if (InOutState.bIsBroken || Cost <= 0.0f) return;
	InOutState.CurrentDurability = FMath::Max(0.0f, InOutState.CurrentDurability - Cost);
	if (InOutState.CurrentDurability <= 0.0f)
	{
		InOutState.CurrentDurability = 0.0f;
		InOutState.bIsBroken = true;
	}
}
