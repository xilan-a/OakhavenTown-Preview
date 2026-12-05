// Copyright Epic Games, Inc. All Rights Reserved.

#include "Components/Submodules/CCB_PredictionLedger.h"
#include "Data/CCB_AttackDefinition.h"
#include "Modules/CCB_BuiltinModules.h"
#include "Solvers/CCB_NetworkHardeningSolver.h"
#include "GameFramework/Actor.h"

FCCB_PredictionLedger::FCCB_PredictionLedger()
{
}

void FCCB_PredictionLedger::RecordPredictedCommand(const FCCB_PredictedShotCommand& Command)
{
	for (FCCB_PredictedShotCommand& ExistingCmd : PendingCommands)
	{
		if (ExistingCmd.Request.ClientSequence == Command.Request.ClientSequence)
		{
			if (AActor* OldCosmetic = ExistingCmd.CosmeticActor.Get())
			{
				if (OldCosmetic != Command.CosmeticActor.Get()) OldCosmetic->Destroy();
			}
			ExistingCmd = Command;
			return;
		}
	}

	if (PendingCommands.Num() >= MaxTrackedCommands)
	{
		if (AActor* OldestCosmetic = PendingCommands[0].CosmeticActor.Get()) OldestCosmetic->Destroy();
		PendingCommands.RemoveAt(0);
	}
	PendingCommands.Add(Command);
}

void FCCB_PredictionLedger::RecordPredictedShot(uint32 Sequence, float TimestampSeconds, int32 AmmoCost)
{
	FCCB_PredictedShotCommand Cmd;
	Cmd.Request.ClientSequence = Sequence;
	Cmd.Request.ClientWorldTimeSeconds = static_cast<double>(TimestampSeconds);
	Cmd.PredictedAmmoCost = AmmoCost;
	RecordPredictedCommand(Cmd);
}

void FCCB_PredictionLedger::Clear()
{
	for (FCCB_PredictedShotCommand& Cmd : PendingCommands)
	{
		if (AActor* Cosmetic = Cmd.CosmeticActor.Get()) Cosmetic->Destroy();
	}
	PendingCommands.Empty();
	bHasAuthoritativeBaseline = false;
}

const FCCB_PredictedShotCommand* FCCB_PredictionLedger::FindCommandBySequence(uint32 Sequence) const
{
	for (const FCCB_PredictedShotCommand& Cmd : PendingCommands)
	{
		if (Cmd.Request.ClientSequence == Sequence) return &Cmd;
	}
	return nullptr;
}

FCCB_PredictedShotCommand* FCCB_PredictionLedger::FindCommandBySequence(uint32 Sequence)
{
	for (FCCB_PredictedShotCommand& Cmd : PendingCommands)
	{
		if (Cmd.Request.ClientSequence == Sequence) return &Cmd;
	}
	return nullptr;
}

const FCCB_PredictedShotCommand* FCCB_PredictionLedger::FindCommand(uint32 FireSessionId, uint32 ShotIndexInSession) const
{
	for (const FCCB_PredictedShotCommand& Cmd : PendingCommands)
	{
		if (Cmd.Request.FireSessionId == FireSessionId && Cmd.Request.ShotIndexInSession == ShotIndexInSession) return &Cmd;
	}
	return nullptr;
}

FCCB_PredictedShotCommand* FCCB_PredictionLedger::FindCommand(uint32 FireSessionId, uint32 ShotIndexInSession)
{
	for (FCCB_PredictedShotCommand& Cmd : PendingCommands)
	{
		if (Cmd.Request.FireSessionId == FireSessionId && Cmd.Request.ShotIndexInSession == ShotIndexInSession) return &Cmd;
	}
	return nullptr;
}

FCCB_PredictedShotCommand* FCCB_PredictionLedger::FindCommandBySessionIndex16(uint16 FireSessionId16, uint16 ShotIndex16)
{
	for (FCCB_PredictedShotCommand& Cmd : PendingCommands)
	{
		if (static_cast<uint16>(Cmd.Request.FireSessionId & 0xFFFF) == FireSessionId16
			&& static_cast<uint16>(Cmd.Request.ShotIndexInSession & 0xFFFF) == ShotIndex16)
		{
			return &Cmd;
		}
	}
	return nullptr;
}

int32 FCCB_PredictionLedger::GetTotalUnackedAmmoCost() const
{
	int32 TotalAmmo = 0;
	for (const FCCB_PredictedShotCommand& Cmd : PendingCommands)
	{
		if (!Cmd.bAckedByServer) TotalAmmo += Cmd.PredictedAmmoCost;
	}
	return TotalAmmo;
}

void FCCB_PredictionLedger::GetUnacknowledgedRequests(uint32 FireSessionId, TArray<FCCB_AttackRequest>& OutRequests, int32 MaxCount) const
{
	OutRequests.Reset();
	if (FireSessionId == 0) return;

	TArray<FCCB_AttackRequest> Candidates;
	for (const FCCB_PredictedShotCommand& Cmd : PendingCommands)
	{
		if (Cmd.Request.FireSessionId == FireSessionId && !Cmd.bAckedByServer)
		{
			Candidates.Add(Cmd.Request);
		}
	}

	const int32 Count = (MaxCount > 0) ? FMath::Min(Candidates.Num(), MaxCount) : Candidates.Num();
	const int32 StartIdx = Candidates.Num() - Count;
	OutRequests.Reserve(Count);
	for (int32 i = StartIdx; i < Candidates.Num(); ++i)
	{
		OutRequests.Add(Candidates[i]);
	}
}

FCCB_ShotBatch FCCB_PredictionLedger::BuildUnackedShotBatch(uint32 FireSessionId, int32 MaxShots) const
{
	FCCB_ShotBatch Batch;
	Batch.FireSessionId = FireSessionId;
	GetUnacknowledgedRequests(FireSessionId, Batch.Shots, MaxShots);
	return Batch;
}

void FCCB_PredictionLedger::SetAuthoritativeState(const FCCB_AuthoritativeCombatState& NewState)
{
	LastAuthoritativeState = NewState;
	ReconciledPredictedState = NewState;
	bHasAuthoritativeBaseline = (NewState.LastProcessedClientSequence != 0);
}

void FCCB_PredictionLedger::StepShotCombatState(
	const UCCB_AttackDefinition* AttackDef,
	const UCCB_HitscanTargetingModule* AccuracyModule,
	double ShotServerTimeSeconds,
	int32 AmmoCost,
	int32& InOutMagazineRounds,
	int32& InOutConsecutiveShotIndex,
	float& InOutBloomDegrees,
	double& InOutLastShotTimeSeconds,
	float& OutShotBloomUsed)
{
	// 1. Ammunition deduction
	InOutMagazineRounds = FMath::Max(0, InOutMagazineRounds - FMath::Max(0, AmmoCost));

	// 2. Consecutive shot index progression (Unified ResetSeconds thresholding)
	const float ResetSeconds = AttackDef ? FMath::Max(AttackDef->ConsecutiveShotResetSeconds, 0.0f) : 0.4f;
	const bool bContinues = (InOutLastShotTimeSeconds >= 0.0)
		&& (ShotServerTimeSeconds >= InOutLastShotTimeSeconds)
		&& ((ShotServerTimeSeconds - InOutLastShotTimeSeconds) <= ResetSeconds);
	InOutConsecutiveShotIndex = bContinues ? FMath::Max(InOutConsecutiveShotIndex + 1, 0) : 0;

	// 3. Bloom recovery & advance via AccuracyModule
	if (AccuracyModule)
	{
		if (InOutLastShotTimeSeconds >= 0.0)
		{
			const double DeltaTime = FMath::Max(ShotServerTimeSeconds - InOutLastShotTimeSeconds, 0.0);
			InOutBloomDegrees = AccuracyModule->RecoverBloom(InOutBloomDegrees, DeltaTime);
		}
		OutShotBloomUsed = InOutBloomDegrees;
		InOutBloomDegrees = AccuracyModule->AdvanceBloom(InOutBloomDegrees);
	}
	else
	{
		OutShotBloomUsed = InOutBloomDegrees;
	}

	// 4. Update shot timestamp
	InOutLastShotTimeSeconds = ShotServerTimeSeconds;
}

void FCCB_PredictionLedger::StepShotCombatState(
	const UCCB_AttackDefinition* AttackDef,
	const UCCB_HitscanTargetingModule* AccuracyModule,
	const FCCB_PredictedShotCommand& Command,
	FCCB_AuthoritativeCombatState& InOutState,
	float& OutShotBloomUsed)
{
	StepShotCombatState(
		AttackDef,
		AccuracyModule,
		Command.Request.ClientWorldTimeSeconds,
		Command.PredictedAmmoCost,
		InOutState.AuthoritativeMagazineRounds,
		InOutState.ConsecutiveShotIndex,
		InOutState.AccuracyBloomDegrees,
		InOutState.LastShotServerTimeSeconds,
		OutShotBloomUsed);

	if (Command.PredictedHeatDelta != 0.0f)
	{
		InOutState.WeaponHeat = FMath::Max(0.0f, InOutState.WeaponHeat + Command.PredictedHeatDelta);
		if (InOutState.WeaponHeat >= 1.0f) InOutState.bIsOverheated = true;
	}

	InOutState.LastProcessedClientSequence = Command.Request.ClientSequence;
	InOutState.ActiveFireSessionId = Command.Request.FireSessionId;
	InOutState.HighestProcessedShotIndex = Command.Request.ShotIndexInSession;
}

void FCCB_PredictionLedger::ReconcileWithServerState(
	const FCCB_AuthoritativeCombatState& NewAuthoritativeState,
	FAttackDefinitionResolver AttackResolver,
	FAccuracyModuleResolver AccuracyResolver)
{
	// Reject stale out-of-order sequence updates using 16-bit circular sequence math (preserving 65535 -> 0 wraparound)
	const bool bIsStaleSequence = bHasAuthoritativeBaseline
		&& UCCB_NetworkHardeningSolver::IsSequenceNewerU16(
			LastAuthoritativeState.LastProcessedClientSequence,
			NewAuthoritativeState.LastProcessedClientSequence);
	if (bIsStaleSequence) return;

	bHasAuthoritativeBaseline = true;
	LastAckedSequence = NewAuthoritativeState.LastProcessedClientSequence;

	// 1. Prune acknowledged commands
	PendingCommands.RemoveAll([&NewAuthoritativeState](const FCCB_PredictedShotCommand& Cmd)
	{
		const bool bAcked = !UCCB_NetworkHardeningSolver::IsSequenceNewerU16(
			Cmd.Request.ClientSequence, NewAuthoritativeState.LastProcessedClientSequence);
		if (bAcked)
		{
			if (AActor* Cosmetic = Cmd.CosmeticActor.Get()) Cosmetic->Destroy();
		}
		return bAcked;
	});

	// 2. Reset baseline to authoritative state
	LastAuthoritativeState = NewAuthoritativeState;
	ReconciledPredictedState = NewAuthoritativeState;

	// 3. Replay unacknowledged commands
	ReplayPendingCommands(AttackResolver, AccuracyResolver);
}

void FCCB_PredictionLedger::AcknowledgeSequence(uint32 ServerAckedSequence)
{
	if (LastAckedSequence == 0 || UCCB_NetworkHardeningSolver::IsSequenceNewerU16(ServerAckedSequence, LastAckedSequence))
	{
		LastAckedSequence = ServerAckedSequence;
	}
	PendingCommands.RemoveAll([ServerAckedSequence](const FCCB_PredictedShotCommand& Cmd)
	{
		const bool bAcked = !UCCB_NetworkHardeningSolver::IsSequenceNewerU16(
			Cmd.Request.ClientSequence, ServerAckedSequence);
		if (bAcked)
		{
			if (AActor* Cosmetic = Cmd.CosmeticActor.Get()) Cosmetic->Destroy();
		}
		return bAcked;
	});
}

void FCCB_PredictionLedger::AcknowledgeSessionShot(uint32 FireSessionId, uint32 HighestProcessedShotIndex)
{
	bool bFound = false;
	uint32 HighestAckedSeq = 0;
	for (const FCCB_PredictedShotCommand& Cmd : PendingCommands)
	{
		const bool bShotProcessed = (Cmd.Request.FireSessionId == FireSessionId)
			&& !UCCB_NetworkHardeningSolver::IsSequenceNewerU16(Cmd.Request.ShotIndexInSession, HighestProcessedShotIndex);
		if (bShotProcessed)
		{
			if (!bFound || UCCB_NetworkHardeningSolver::IsSequenceNewerU16(Cmd.Request.ClientSequence, HighestAckedSeq))
			{
				HighestAckedSeq = Cmd.Request.ClientSequence;
				bFound = true;
			}
		}
	}
	if (bFound) AcknowledgeSequence(HighestAckedSeq);
}

void FCCB_PredictionLedger::AcknowledgeSessionShotIndex(uint32 FireSessionId, uint32 HighestProcessedShotIndex)
{
	AcknowledgeSessionShot(FireSessionId, HighestProcessedShotIndex);
}

int32 FCCB_PredictionLedger::RollbackRejectedCommand(
	uint32 RejectedSequence,
	FAttackDefinitionResolver AttackResolver,
	FAccuracyModuleResolver AccuracyResolver)
{
	int32 RestoredAmmo = 0;
	for (int32 i = PendingCommands.Num() - 1; i >= 0; --i)
	{
		if (PendingCommands[i].Request.ClientSequence == RejectedSequence)
		{
			RestoredAmmo += PendingCommands[i].PredictedAmmoCost;
			if (AActor* Cosmetic = PendingCommands[i].CosmeticActor.Get()) Cosmetic->Destroy();
			PendingCommands.RemoveAt(i);
		}
	}

	// Replay remaining commands from the authoritative baseline
	ReconciledPredictedState = LastAuthoritativeState;
	ReplayPendingCommands(AttackResolver, AccuracyResolver);
	return RestoredAmmo;
}

int32 FCCB_PredictionLedger::RollbackRejectedShot(uint32 RejectedSequence)
{
	return RollbackRejectedCommand(
		RejectedSequence,
		[](FGameplayTag) { return nullptr; },
		[](FGameplayTag) { return nullptr; });
}

void FCCB_PredictionLedger::NotifyCosmeticHandled(uint32 ClientSequence)
{
	for (FCCB_PredictedShotCommand& Cmd : PendingCommands)
	{
		if (Cmd.Request.ClientSequence == ClientSequence)
		{
			Cmd.bCosmeticHandled = true;
			if (AActor* Cosmetic = Cmd.CosmeticActor.Get())
			{
				Cosmetic->Destroy();
				Cmd.CosmeticActor.Reset();
			}
			break;
		}
	}
}

void FCCB_PredictionLedger::PruneCommand(uint32 ClientSequence)
{
	for (int32 i = 0; i < PendingCommands.Num(); ++i)
	{
		if (PendingCommands[i].Request.ClientSequence == ClientSequence)
		{
			if (!PendingCommands[i].bCosmeticHandled)
			{
				if (AActor* Cosmetic = PendingCommands[i].CosmeticActor.Get()) Cosmetic->Destroy();
			}
			PendingCommands.RemoveAt(i);
			break;
		}
	}
}

void FCCB_PredictionLedger::DiscardCommand(uint32 ClientSequence)
{
	for (int32 i = PendingCommands.Num() - 1; i >= 0; --i)
	{
		if (PendingCommands[i].Request.ClientSequence == ClientSequence)
		{
			if (AActor* Cosmetic = PendingCommands[i].CosmeticActor.Get()) Cosmetic->Destroy();
			PendingCommands.RemoveAt(i);
		}
	}
}

void FCCB_PredictionLedger::ReplayPendingCommands(
	FAttackDefinitionResolver AttackResolver,
	FAccuracyModuleResolver AccuracyResolver)
{
	for (FCCB_PredictedShotCommand& Cmd : PendingCommands)
	{
		const UCCB_AttackDefinition* AttackDef = AttackResolver(Cmd.Request.AttackTag);
		const UCCB_HitscanTargetingModule* AccuracyModule = AccuracyResolver(Cmd.Request.AttackTag);
		float UnusedBloom = 0.0f;
		StepShotCombatState(AttackDef, AccuracyModule, Cmd, ReconciledPredictedState, UnusedBloom);
	}
}
