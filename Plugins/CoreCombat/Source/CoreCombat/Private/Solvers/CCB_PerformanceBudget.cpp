// Copyright Cooker Game. All Rights Reserved.

#include "Solvers/CCB_PerformanceBudget.h"

bool UCCB_PerformanceBudget::ValidatePerformanceBudget(
	const FCCB_PerformanceSnapshot& Snapshot,
	FString& OutViolationReason)
{
	const float TotalServerTime = Snapshot.LagCompensationMs + Snapshot.FireControllerMs;
	if (TotalServerTime > MaxServerBudgetMs)
	{
		OutViolationReason = FString::Printf(TEXT("服务器总耗时 %.3fms 超过预算上限 %.3fms"), TotalServerTime, MaxServerBudgetMs);
		return false;
	}

	if (Snapshot.LagCompensationMs > MaxLagCompBudgetMs)
	{
		OutViolationReason = FString::Printf(TEXT("延迟补偿耗时 %.3fms 超过预算上限 %.3fms"), Snapshot.LagCompensationMs, MaxLagCompBudgetMs);
		return false;
	}

	if (Snapshot.PresentationMs > MaxClientPresentationMs)
	{
		OutViolationReason = FString::Printf(TEXT("客户端表现层耗时 %.3fms 超过预算上限 %.3fms"), Snapshot.PresentationMs, MaxClientPresentationMs);
		return false;
	}

	if (Snapshot.SteadyStateAllocationsPerShot > 0)
	{
		OutViolationReason = FString::Printf(TEXT("检测到稳态开火存在堆内存分配 (%d 次/发)，违反零分配预算"), Snapshot.SteadyStateAllocationsPerShot);
		return false;
	}

	return true;
}
