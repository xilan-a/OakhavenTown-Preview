// Copyright Cooker Game. All Rights Reserved.

#include "Solvers/CCB_NetworkHardeningSolver.h"

bool UCCB_NetworkHardeningSolver::IsSequenceNewerU16(int32 NewSeq, int32 OldSeq)
{
	const uint16 UNew = static_cast<uint16>(NewSeq);
	const uint16 UOld = static_cast<uint16>(OldSeq);
	if (UNew == UOld) return false;
	// 无符号半区间差值判定: 差值小于 0x8000 (32768) 视为递进新序号
	return static_cast<uint16>(UNew - UOld) < 0x8000u;
}

int32 UCCB_NetworkHardeningSolver::ComputeClockDeltaU32(int64 CurrentMs, int64 PreviousMs)
{
	const uint32 UCurr = static_cast<uint32>(CurrentMs);
	const uint32 UPrev = static_cast<uint32>(PreviousMs);
	// 无符号减法模 2^32 后转有符号 int32，安全处理回绕与乱序负差值
	return static_cast<int32>(UCurr - UPrev);
}

bool UCCB_NetworkHardeningSolver::ShouldBypassPredictionRpc(bool bHasAuthority, bool bIsLocallyControlled)
{
	// 监听服务器 Host: 既有服务端权威，又属于本地受控玩家，必须旁路网络 RPC 避免自身冗余预测
	return bHasAuthority && bIsLocallyControlled;
}

bool UCCB_NetworkHardeningSolver::VerifyReconnectionBlobParity(
	const FCCB_WeaponPublicState& SourceState,
	const FCCB_WeaponPublicState& RestoredState)
{
	if (SourceState.DefinitionId != RestoredState.DefinitionId) return false;
	if (SourceState.SlotTag != RestoredState.SlotTag) return false;
	if (SourceState.CurrentFireModeTag != RestoredState.CurrentFireModeTag) return false;
	if (SourceState.bJammed != RestoredState.bJammed) return false;
	if (SourceState.bNeedsCock != RestoredState.bNeedsCock) return false;
	if (!FMath::IsNearlyEqual(SourceState.Durability, RestoredState.Durability, 1e-4f)) return false;
	if (SourceState.Revision != RestoredState.Revision) return false;
	if (SourceState.OpaqueExternalId != RestoredState.OpaqueExternalId) return false;
	if (SourceState.Attachments != RestoredState.Attachments) return false;
	return true;
}
