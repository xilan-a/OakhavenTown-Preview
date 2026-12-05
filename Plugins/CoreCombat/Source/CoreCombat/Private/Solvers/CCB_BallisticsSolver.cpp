// Copyright Cooker Game. All Rights Reserved.

#include "Solvers/CCB_BallisticsSolver.h"
#include "Settings/CCB_DeveloperSettings.h"

void UCCB_BallisticsSolver::StepBullet(
	FVector& InOutPosition,
	FVector& InOutVelocity,
	const FCCB_BallisticBulletConfig& Config,
	float DeltaTime)
{
	if (!FMath::IsFinite(DeltaTime) || DeltaTime <= 0.0f) return;

	const FCCB_BallisticsAndPenetrationFeatureConfig& BalCfg = UCCB_DeveloperSettings::GetActiveConfig().BallisticsAndPenetration;
	if (!BalCfg.bEnableBallisticGravityAndDrag)
	{
		InOutPosition += InOutVelocity * DeltaTime;
		return;
	}

	const float EffectiveGravityScale = Config.GravityScale * FMath::Max(BalCfg.GlobalBulletGravityScale, 0.0f);
	const FVector GravityAccel(0.0, 0.0, -980.0 * static_cast<double>(EffectiveGravityScale));
	const double DragHalfCoeff = 0.5 * static_cast<double>(FMath::Max(Config.DragCoefficient, 0.0f));

	// Substep large DeltaTime internally and apply unconditionally stable Strang splitting
	// with analytical implicit quadratic drag: v(dt) = v / (1 + k * |v| * dt) (DATA-09).
	constexpr float MaxInternalStep = 0.02f;
	constexpr int32 MaxSubsteps = 64;
	const int32 NumSubsteps = FMath::Clamp(FMath::CeilToInt(DeltaTime / MaxInternalStep), 1, MaxSubsteps);
	const double SubDt = static_cast<double>(DeltaTime) / static_cast<double>(NumSubsteps);
	const double HalfDt = SubDt * 0.5;

	for (int32 Step = 0; Step < NumSubsteps; ++Step)
	{
		// First half-step: gravity + analytical quadratic drag
		FVector MidVel = InOutVelocity + GravityAccel * HalfDt;
		if (DragHalfCoeff > 0.0)
		{
			const double Speed = MidVel.Size();
			if (Speed > KINDA_SMALL_NUMBER)
			{
				MidVel /= (1.0 + DragHalfCoeff * Speed * HalfDt);
			}
		}

		// Drift position using midpoint velocity (exact parabola when drag == 0)
		InOutPosition += MidVel * SubDt;

		// Second half-step: analytical quadratic drag + gravity
		FVector EndVel = MidVel;
		if (DragHalfCoeff > 0.0)
		{
			const double Speed = EndVel.Size();
			if (Speed > KINDA_SMALL_NUMBER)
			{
				EndVel /= (1.0 + DragHalfCoeff * Speed * HalfDt);
			}
		}
		InOutVelocity = EndVel + GravityAccel * HalfDt;
	}
}

void UCCB_BallisticsSolver::SimulateCatchUp(
	FVector& InOutPosition,
	FVector& InOutVelocity,
	float& InOutAge,
	const FCCB_BallisticBulletConfig& Config,
	float CatchUpDurationSeconds,
	float MaxSubstepDeltaTime)
{
	if (!FMath::IsFinite(CatchUpDurationSeconds) || CatchUpDurationSeconds <= 0.0f) return;

	// 追赶上限钳制
	const float EffectiveCatchUp = FMath::Min(CatchUpDurationSeconds, Config.ProjectileCatchUpMaxSeconds);
	const float SafeSubstep = FMath::Max(0.001f, MaxSubstepDeltaTime);

	float RemainingTime = EffectiveCatchUp;
	while (RemainingTime > KINDA_SMALL_NUMBER)
	{
		const float StepDt = FMath::Min(RemainingTime, SafeSubstep);
		StepBullet(InOutPosition, InOutVelocity, Config, StepDt);
		InOutAge += StepDt;
		RemainingTime -= StepDt;
	}
}
