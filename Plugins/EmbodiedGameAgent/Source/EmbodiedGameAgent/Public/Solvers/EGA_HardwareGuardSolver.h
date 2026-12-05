// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "HAL/PlatformAffinity.h"
#include "Types/EGA_CoreTypes.h"
#include "EGA_HardwareGuardSolver.generated.h"

class FRunnable;
class FRunnableThread;
struct FEGA_FeatureConfig;

/**
 * Live or simulated GPU VRAM snapshot used to enforce the 1.5GB UE5 rendering safety cushion
 * for Streaming Pool, Nanite, and Lumen before loading or running local LLM/ONNX tiers (Master TDD v3.0 §10.3).
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_VRAMSnapshot
{
	GENERATED_BODY()

	/** Total dedicated GPU working video memory in megabytes (0 when unknown or headless -nullrhi). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Hardware")
	int64 DedicatedVideoMemoryMB = 0;

	/** Currently allocated/reserved texture streaming pool and non-streaming GPU memory in megabytes. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Hardware")
	int64 AllocatedStreamingAndPoolMB = 0;

	/** Estimated free VRAM headroom available above active engine allocations in megabytes. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Hardware")
	int64 EstimatedAvailableHeadroomMB = 0;

	/** True when live RHI stats (or an explicit deterministic test snapshot) supplied valid GPU metrics. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Hardware")
	bool bRHIStatsValid = false;

	/** Convenience builder for deterministic hardware tier unit tests. */
	static FEGA_VRAMSnapshot MakeSimulated(
		int64 InDedicatedVideoMemoryMB,
		int64 InAllocatedStreamingAndPoolMB,
		bool bInRHIStatsValid = true);
};

/**
 * Stateless VRAM 1.5GB Safety Cushion & Worker Thread CPU Affinity Isolator (Master TDD v3.0 §1.2 & §10.3).
 *
 * Guarantees:
 * 1. Headless `-nullrhi` safety: `QueryLiveVRAMSnapshot()` checks `GDynamicRHI != nullptr` before calling UE 5.9 `RHIGetTextureMemoryStats`.
 * 2. Render VRAM protection: reserves `MinVRAMHeadroomMB` (default `1536MB`) for Nanite/Lumen/StreamingPool, smoothly downgrading
 *    `Tier2_Local8GB -> Tier1_Local4GB -> Tier0_PureStateTree` under memory pressure while letting `Tier3_CloudEndpoint` bypass local VRAM limits.
 * 3. Frame-pacing thread isolation: reserves logical cores `0, 1, 2` (`GameThread`, `RenderThread`, `RHIThread`) on `> 4` core CPUs
 *    when `bIsolateWorkerThreadAffinity` is enabled, with strict Zero-Fake-Switch passthrough when disabled.
 */
struct EMBODIEDGAMEAGENT_API FEGA_HardwareGuardSolver
{
	/** Default 1.5GB VRAM safety cushion reserved for UE5 rendering subsystems (Master TDD v3.0 §10.3). */
	static constexpr int64 DefaultMinVRAMHeadroomMB = 1536;

	/** Minimum total dedicated GPU VRAM (4GB) required to sustain any local GPU LLM tier. */
	static constexpr int64 MinDedicatedVRAMForLocalTierMB = 4096;

	/** Bitmask reserving logical cores 0, 1, and 2 exclusively for GameThread, RenderThread, and RHIThread. */
	static constexpr uint64 ReservedMainRenderRHICoreMask = 0x7ULL;

	/**
	 * Queries UE 5.9 `RHIGetTextureMemoryStats` safely.
	 * Returns a zeroed snapshot with `bRHIStatsValid = false` when `GDynamicRHI == nullptr` (e.g. `-nullrhi` automation tests).
	 */
	static FEGA_VRAMSnapshot QueryLiveVRAMSnapshot();

	/** Evaluates safe effective hardware tier using `UEGA_DeveloperSettings::GetActiveConfig()`. */
	static EEGA_HardwareTier EvaluateSafeHardwareTier(const FEGA_VRAMSnapshot& Snapshot);

	/**
	 * Evaluates safe effective hardware tier against `Config`:
	 * - `!bEnableEmergentAgentEngine` -> `Tier0_PureStateTree`.
	 * - `Tier3_CloudEndpoint` -> `Tier3_CloudEndpoint` (0 local inference VRAM usage).
	 * - `!bRHIStatsValid`, `DedicatedVideoMemoryMB < 4096`, or `EstimatedAvailableHeadroomMB < MinVRAMHeadroomMB / 2` -> `Tier0_PureStateTree`.
	 * - `ActiveTier == Tier2_Local8GB` and `EstimatedAvailableHeadroomMB < MinVRAMHeadroomMB` -> downgrades to `Tier1_Local4GB`.
	 */
	static EEGA_HardwareTier EvaluateSafeHardwareTier(
		const FEGA_VRAMSnapshot& Snapshot,
		const FEGA_FeatureConfig& Config);

	/**
	 * Computes the normalized [0.0 .. 1.0] fraction of `ModelWeightsSizeMB` that can safely offload to GPU layers
	 * while preserving the full `MinVRAMHeadroomMB` 1.5GB rendering cushion (excess layers spill cleanly to system RAM).
	 */
	static float ComputeSafeGPULayerOffloadRatio(
		const FEGA_VRAMSnapshot& Snapshot,
		int64 ModelWeightsSizeMB,
		const FEGA_FeatureConfig& Config);

	/** Computes worker thread CPU affinity mask using `UEGA_DeveloperSettings::GetActiveConfig()`. */
	static uint64 ComputeWorkerThreadAffinityMask(int32 LogicalCoreCount);

	/**
	 * Computes worker thread CPU affinity mask for background llama.cpp / ONNX NNE / CPU TTS worker threads:
	 * - Zero-Fake-Switch: when `!Config.CoreAndTier.bIsolateWorkerThreadAffinity` or `LogicalCoreCount <= 4`,
	 *   returns the full logical core mask (`(LogicalCoreCount >= 64) ? ~0ULL : ((1ULL << LogicalCoreCount) - 1ULL)`).
	 * - When `bIsolateWorkerThreadAffinity == true` and `LogicalCoreCount > 4`, masks OUT cores `0, 1, 2` (`~0x7ULL`).
	 */
	static uint64 ComputeWorkerThreadAffinityMask(
		int32 LogicalCoreCount,
		const FEGA_FeatureConfig& Config);

	/** Queries host `FPlatformMisc::NumberOfCoresIncludingHyperthreads()` and computes the isolated worker affinity mask. */
	static uint64 ComputeHostWorkerThreadAffinityMask(const FEGA_FeatureConfig& Config);

	/** Spawns an `FRunnableThread` pre-bound to `ComputeHostWorkerThreadAffinityMask(Config)`. */
	static FRunnableThread* CreateIsolatedWorkerThread(
		FRunnable* InRunnable,
		const TCHAR* ThreadName,
		const FEGA_FeatureConfig& Config,
		uint32 InStackSize = 0,
		EThreadPriority InThreadPri = TPri_BelowNormal);
};
