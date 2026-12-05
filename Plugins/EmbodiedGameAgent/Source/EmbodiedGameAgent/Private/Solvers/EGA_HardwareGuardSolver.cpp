// Copyright Cooker Project. All Rights Reserved.

#include "Solvers/EGA_HardwareGuardSolver.h"

#include "DynamicRHI.h"
#include "HAL/PlatformMisc.h"
#include "HAL/RunnableThread.h"
#include "Math/UnrealMathUtility.h"
#include "RHIStats.h"
#include "Settings/EGA_ConfigDataAsset.h"
#include "Settings/EGA_DeveloperSettings.h"

FEGA_VRAMSnapshot FEGA_VRAMSnapshot::MakeSimulated(
	int64 InDedicatedVideoMemoryMB,
	int64 InAllocatedStreamingAndPoolMB,
	bool bInRHIStatsValid)
{
	FEGA_VRAMSnapshot Snapshot;
	Snapshot.DedicatedVideoMemoryMB = FMath::Max<int64>(0LL, InDedicatedVideoMemoryMB);
	Snapshot.AllocatedStreamingAndPoolMB = FMath::Max<int64>(0LL, InAllocatedStreamingAndPoolMB);
	Snapshot.EstimatedAvailableHeadroomMB = FMath::Max<int64>(
		0LL,
		Snapshot.DedicatedVideoMemoryMB - Snapshot.AllocatedStreamingAndPoolMB);
	Snapshot.bRHIStatsValid = bInRHIStatsValid;
	return Snapshot;
}

FEGA_VRAMSnapshot FEGA_HardwareGuardSolver::QueryLiveVRAMSnapshot()
{
	if (GDynamicRHI == nullptr) return FEGA_VRAMSnapshot();

	FTextureMemoryStats TextureStats;
	RHIGetTextureMemoryStats(TextureStats);

	const int64 WorkingDeviceBytes = TextureStats.GetTotalDeviceWorkingMemory();
	if (WorkingDeviceBytes <= 0) return FEGA_VRAMSnapshot();

	constexpr int64 BytesPerMB = 1024LL * 1024LL;
	const int64 StreamingOrPoolBytes = (TextureStats.TexturePoolSize > 0)
		? FMath::Max<int64>(TextureStats.TexturePoolSize, static_cast<int64>(TextureStats.StreamingMemorySize))
		: static_cast<int64>(TextureStats.StreamingMemorySize);
	int64 AllocatedBytes = FMath::Max<int64>(
		0LL,
		StreamingOrPoolBytes + static_cast<int64>(TextureStats.NonStreamingMemorySize));

	FRHIMemoryStats MemoryStats;
	RHIGetMemoryStats(MemoryStats);
	if (MemoryStats.UsedLocal > 0)
	{
		AllocatedBytes = FMath::Max<int64>(AllocatedBytes, static_cast<int64>(MemoryStats.UsedLocal));
	}

	FEGA_VRAMSnapshot Snapshot;
	Snapshot.DedicatedVideoMemoryMB = WorkingDeviceBytes / BytesPerMB;
	Snapshot.AllocatedStreamingAndPoolMB = FMath::Clamp<int64>(
		AllocatedBytes / BytesPerMB,
		0LL,
		Snapshot.DedicatedVideoMemoryMB);
	Snapshot.EstimatedAvailableHeadroomMB = FMath::Max<int64>(
		0LL,
		Snapshot.DedicatedVideoMemoryMB - Snapshot.AllocatedStreamingAndPoolMB);
	Snapshot.bRHIStatsValid = true;
	return Snapshot;
}

EEGA_HardwareTier FEGA_HardwareGuardSolver::EvaluateSafeHardwareTier(const FEGA_VRAMSnapshot& Snapshot)
{
	return EvaluateSafeHardwareTier(Snapshot, UEGA_DeveloperSettings::GetActiveConfig());
}

EEGA_HardwareTier FEGA_HardwareGuardSolver::EvaluateSafeHardwareTier(
	const FEGA_VRAMSnapshot& Snapshot,
	const FEGA_FeatureConfig& Config)
{
	if (!Config.CoreAndTier.bEnableEmergentAgentEngine) return EEGA_HardwareTier::Tier0_PureStateTree;

	const EEGA_HardwareTier RequestedTier = Config.CoreAndTier.ActiveTier;
	if (RequestedTier == EEGA_HardwareTier::Tier0_PureStateTree) return EEGA_HardwareTier::Tier0_PureStateTree;
	if (RequestedTier == EEGA_HardwareTier::Tier3_CloudEndpoint) return EEGA_HardwareTier::Tier3_CloudEndpoint;

	if (!Snapshot.bRHIStatsValid) return EEGA_HardwareTier::Tier0_PureStateTree;
	if (Snapshot.DedicatedVideoMemoryMB < MinDedicatedVRAMForLocalTierMB) return EEGA_HardwareTier::Tier0_PureStateTree;

	const int64 MinCushionMB = FMath::Max<int64>(
		256LL,
		static_cast<int64>(Config.CoreAndTier.MinVRAMHeadroomMB));
	const int64 CriticalHalfCushionMB = MinCushionMB / 2;

	if (Snapshot.EstimatedAvailableHeadroomMB < CriticalHalfCushionMB) return EEGA_HardwareTier::Tier0_PureStateTree;

	if (RequestedTier == EEGA_HardwareTier::Tier2_Local8GB && Snapshot.EstimatedAvailableHeadroomMB < MinCushionMB) return EEGA_HardwareTier::Tier1_Local4GB;

	return RequestedTier;
}

float FEGA_HardwareGuardSolver::ComputeSafeGPULayerOffloadRatio(
	const FEGA_VRAMSnapshot& Snapshot,
	int64 ModelWeightsSizeMB,
	const FEGA_FeatureConfig& Config)
{
	if (!Config.CoreAndTier.bEnableEmergentAgentEngine || !Snapshot.bRHIStatsValid || ModelWeightsSizeMB <= 0) return 0.0f;

	const int64 MinCushionMB = FMath::Max<int64>(
		256LL,
		static_cast<int64>(Config.CoreAndTier.MinVRAMHeadroomMB));
	const int64 UsableAboveCushionMB = Snapshot.EstimatedAvailableHeadroomMB - MinCushionMB;
	if (UsableAboveCushionMB <= 0) return 0.0f;

	const double Ratio = static_cast<double>(UsableAboveCushionMB) / static_cast<double>(ModelWeightsSizeMB);
	return FMath::Clamp(static_cast<float>(Ratio), 0.0f, 1.0f);
}

uint64 FEGA_HardwareGuardSolver::ComputeWorkerThreadAffinityMask(int32 LogicalCoreCount)
{
	return ComputeWorkerThreadAffinityMask(LogicalCoreCount, UEGA_DeveloperSettings::GetActiveConfig());
}

uint64 FEGA_HardwareGuardSolver::ComputeWorkerThreadAffinityMask(
	int32 LogicalCoreCount,
	const FEGA_FeatureConfig& Config)
{
	const int32 SafeCoreCount = FMath::Max(1, LogicalCoreCount);
	const uint64 FullCoreMask = (SafeCoreCount >= 64)
		? ~0ULL
		: ((1ULL << FMath::Clamp(SafeCoreCount, 1, 63)) - 1ULL);

	if (!Config.CoreAndTier.bIsolateWorkerThreadAffinity || SafeCoreCount <= 4) return FullCoreMask;

	return FullCoreMask & (~ReservedMainRenderRHICoreMask);
}

uint64 FEGA_HardwareGuardSolver::ComputeHostWorkerThreadAffinityMask(const FEGA_FeatureConfig& Config)
{
	const int32 HostLogicalCores = FMath::Max(1, FPlatformMisc::NumberOfCoresIncludingHyperthreads());
	return ComputeWorkerThreadAffinityMask(HostLogicalCores, Config);
}

FRunnableThread* FEGA_HardwareGuardSolver::CreateIsolatedWorkerThread(
	FRunnable* InRunnable,
	const TCHAR* ThreadName,
	const FEGA_FeatureConfig& Config,
	uint32 InStackSize,
	EThreadPriority InThreadPri)
{
	if (!InRunnable || !ThreadName) return nullptr;
	const uint64 AffinityMask = ComputeHostWorkerThreadAffinityMask(Config);
	return FRunnableThread::Create(InRunnable, ThreadName, InStackSize, InThreadPri, AffinityMask);
}
