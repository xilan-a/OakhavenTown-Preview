// Copyright Cooker. All Rights Reserved.

#include "Subsystems/SGAS_SimulationSubsystem.h"

#include "Actors/SGAS_NPCPawn.h"
#include "Components/SGAS_NPCComponent.h"
#include "Data/SGAS_StatRegistry.h"
#include "Data/SGAS_StatThresholdRuleSet.h"
#include "Data/SGAS_TagRegistry.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Settings/CGAS_DeveloperSettings.h"
#include "UObject/ObjectKey.h"
#include "UObject/UObjectGlobals.h"
#if WITH_EDITOR
#include "UObject/UnrealType.h"
#endif

USGAS_SimulationSubsystem::FScopedIterationGuard::FScopedIterationGuard(USGAS_SimulationSubsystem& InOwner)
	: Owner(InOwner)
{
	++Owner.IterationDepth;
	Owner.bIsIterating = true;
}

USGAS_SimulationSubsystem::FScopedIterationGuard::~FScopedIterationGuard()
{
	Owner.IterationDepth = FMath::Max(0, Owner.IterationDepth - 1);
	if (Owner.IterationDepth == 0)
	{
		Owner.bIsIterating = false;
		Owner.FlushPendingContainerOps();
	}
}

bool USGAS_SimulationSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	if (!Super::ShouldCreateSubsystem(Outer)) return false;

	if (const UWorld* World = Cast<UWorld>(Outer)) return World->IsGameWorld();
	return false;
}

void USGAS_SimulationSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	const FCGAS_FeatureConfig& ActiveConfig = UCGAS_DeveloperSettings::GetActiveConfig();
	const int32 ConfiguredBuckets = FMath::Clamp(ActiveConfig.SimNumBuckets, 1, 64);
	SlicedBuckets.SetNum(ConfiguredBuckets);
	LOD0_MaxDistance = FMath::Max(100.0f, ActiveConfig.SimLOD0MaxDistance);
	LOD1_MaxDistance = FMath::Max(LOD0_MaxDistance + 100.0f, ActiveConfig.SimLOD1MaxDistance);
	bHasExplicitLODDistanceOverride = false;
	bLastEnableSimLOD = ActiveConfig.bEnableSimLOD;
	bLastEnableSimGAS = ActiveConfig.bEnableSimGASSimulation;
	LastGlobalDecayScale = ActiveConfig.GlobalSimDecayRateScale;
	LODCheckInterval = FMath::Max(0.1f, ActiveConfig.SimLODCheckInterval);
	LODCheckTimer = 0.0f;
	LOD1CycleCounter = 0;
	CurrentBucketIndex = 0;
	CurrentSimTime = 0.0;
	TimeDilation = 1.0f;
	bIsPaused = false;
	SlicedAccumulator = 0.0f;
	IterationDepth = 0;
	bIsIterating = false;

#if WITH_EDITOR
	ObjectPropertyChangedHandle = FCoreUObjectDelegates::OnObjectPropertyChanged.AddUObject(
		this, &USGAS_SimulationSubsystem::HandleEditorObjectPropertyChanged);
#endif
}

void USGAS_SimulationSubsystem::Deinitialize()
{
#if WITH_EDITOR
	if (ObjectPropertyChangedHandle.IsValid())
	{
		FCoreUObjectDelegates::OnObjectPropertyChanged.Remove(ObjectPropertyChangedHandle);
		ObjectPropertyChangedHandle.Reset();
	}
#endif

	SlicedBuckets.Reset();
	PendingRegisters.Reset();
	PendingUnregisters.Reset();
	ScheduledEvents.Reset();
	GlobalFactors.Reset();
	OnGlobalFactorChanged.Clear();
	OnGlobalFactorChangedNative.Clear();
	CustomTimeProvider = nullptr;
	RuleCacheMap.Reset();
	SpawnedBenchmarkCrowd.Reset();
	CachedRegisteredCount = 0;
	IterationDepth = 0;
	bIsIterating = false;

	Super::Deinitialize();
}

#if WITH_EDITOR
void USGAS_SimulationSubsystem::HandleEditorObjectPropertyChanged(UObject* Object, FPropertyChangedEvent& /*PropertyChangedEvent*/)
{
	if (!Object) return;
	if (Object->IsA<USGAS_StatThresholdRuleSet>() || Object->IsA<USGAS_StatRegistry>())
	{
		InvalidateAllRuleCaches();
	}
}
#endif

void USGAS_SimulationSubsystem::RegisterComponent(USGAS_NPCComponent* Component)
{
	if (!IsValid(Component)) return;

	// 若该组件正排在延迟注销队列中，重新注册应取消其延迟注销
	PendingUnregisters.RemoveAllSwap([Component](const TWeakObjectPtr<USGAS_NPCComponent>& Weak)
	{
		return Weak.Get() == Component;
	});

	if (Component->RegisteredBucketIndex != INDEX_NONE && SlicedBuckets.IsValidIndex(Component->RegisteredBucketIndex))
	{
		return;
	}

	if (IsIteratingBuckets())
	{
		PendingRegisters.AddUnique(Component);
		return;
	}

	RegisterComponentInternal(Component);
}

void USGAS_SimulationSubsystem::RegisterComponentInternal(USGAS_NPCComponent* Component)
{
	if (!IsValid(Component)) return;
	if (Component->RegisteredBucketIndex != INDEX_NONE && SlicedBuckets.IsValidIndex(Component->RegisteredBucketIndex))
	{
		return;
	}

	if (SlicedBuckets.IsEmpty())
	{
		const int32 ConfiguredBuckets = FMath::Clamp(UCGAS_DeveloperSettings::GetActiveConfig().SimNumBuckets, 1, 64);
		SlicedBuckets.SetNum(ConfiguredBuckets);
	}

	// 选择当前元素最少的最短桶，自动保持大批量销毁后的桶负载平衡
	int32 TargetBucket = 0;
	int32 MinBucketSize = SlicedBuckets[0].Num();
	for (int32 i = 1; i < SlicedBuckets.Num(); ++i)
	{
		if (SlicedBuckets[i].Num() < MinBucketSize)
		{
			MinBucketSize = SlicedBuckets[i].Num();
			TargetBucket = i;
		}
	}

	Component->RegisteredBucketIndex = TargetBucket;
	SlicedBuckets[TargetBucket].Add(Component);
	++CachedRegisteredCount;

	if (Component->GetLastSimTime() < 0.0)
	{
		Component->SetLastSimTime(CurrentSimTime);
	}

	if (IsServer())
	{
		Component->SetReplicatedSimTimeScale(bIsPaused ? 0.0f : TimeDilation);
		ScheduleThresholdEvent(Component);
	}
}

void USGAS_SimulationSubsystem::UnregisterComponent(USGAS_NPCComponent* Component)
{
	if (!Component) return;

	// 无论立即还是延迟注销，均立刻惰性失效最小堆事件
	Component->InvalidateScheduledEvents();

	// 若组件仍在延迟注册队列中，直接移除即可
	PendingRegisters.RemoveAllSwap([Component](const TWeakObjectPtr<USGAS_NPCComponent>& Weak)
	{
		return Weak.Get() == Component;
	});

	if (IsIteratingBuckets())
	{
		PendingUnregisters.AddUnique(Component);
		return;
	}

	const int32 BucketIdx = Component->RegisteredBucketIndex;
	if (SlicedBuckets.IsValidIndex(BucketIdx))
	{
		const int32 Removed = SlicedBuckets[BucketIdx].RemoveAllSwap([Component](const TWeakObjectPtr<USGAS_NPCComponent>& Weak)
		{
			return Weak.Get() == Component;
		});
		CachedRegisteredCount = FMath::Max(0, CachedRegisteredCount - Removed);
	}
	else
	{
		for (TArray<TWeakObjectPtr<USGAS_NPCComponent>>& Bucket : SlicedBuckets)
		{
			const int32 Removed = Bucket.RemoveAllSwap([Component](const TWeakObjectPtr<USGAS_NPCComponent>& Weak)
			{
				return Weak.Get() == Component;
			});
			CachedRegisteredCount = FMath::Max(0, CachedRegisteredCount - Removed);
		}
	}

	Component->RegisteredBucketIndex = INDEX_NONE;
}

void USGAS_SimulationSubsystem::FlushPendingContainerOps()
{
	if (IsIteratingBuckets()) return;

	if (!PendingUnregisters.IsEmpty())
	{
		TArray<TWeakObjectPtr<USGAS_NPCComponent>> LocalUnregisters = MoveTemp(PendingUnregisters);
		PendingUnregisters.Reset();

		bool bNeedSweepInvalid = false;
		for (const TWeakObjectPtr<USGAS_NPCComponent>& Weak : LocalUnregisters)
		{
			if (USGAS_NPCComponent* Comp = Weak.Get())
			{
				const int32 BIdx = Comp->RegisteredBucketIndex;
				if (SlicedBuckets.IsValidIndex(BIdx))
				{
					const int32 Removed = SlicedBuckets[BIdx].RemoveAllSwap([Comp](const TWeakObjectPtr<USGAS_NPCComponent>& P)
					{
						return P.Get() == Comp;
					});
					CachedRegisteredCount = FMath::Max(0, CachedRegisteredCount - Removed);
				}
				else
				{
					for (TArray<TWeakObjectPtr<USGAS_NPCComponent>>& B : SlicedBuckets)
					{
						const int32 Removed = B.RemoveAllSwap([Comp](const TWeakObjectPtr<USGAS_NPCComponent>& P)
						{
							return P.Get() == Comp;
						});
						CachedRegisteredCount = FMath::Max(0, CachedRegisteredCount - Removed);
					}
				}
				Comp->RegisteredBucketIndex = INDEX_NONE;
				Comp->InvalidateScheduledEvents();
			}
			else
			{
				bNeedSweepInvalid = true;
			}
		}

		if (bNeedSweepInvalid)
		{
			for (TArray<TWeakObjectPtr<USGAS_NPCComponent>>& B : SlicedBuckets)
			{
				const int32 Removed = B.RemoveAllSwap([](const TWeakObjectPtr<USGAS_NPCComponent>& P)
				{
					return !P.IsValid();
				});
				CachedRegisteredCount = FMath::Max(0, CachedRegisteredCount - Removed);
			}
		}
	}

	if (!PendingRegisters.IsEmpty())
	{
		TArray<TWeakObjectPtr<USGAS_NPCComponent>> LocalRegisters = MoveTemp(PendingRegisters);
		PendingRegisters.Reset();

		for (const TWeakObjectPtr<USGAS_NPCComponent>& Weak : LocalRegisters)
		{
			if (USGAS_NPCComponent* Comp = Weak.Get())
			{
				RegisterComponentInternal(Comp);
			}
		}
	}
}

void USGAS_SimulationSubsystem::RebalanceBuckets(int32 NewBucketCount)
{
	if (IsIteratingBuckets()) return;
	const int32 ClampedCount = FMath::Clamp(NewBucketCount, 1, 64);
	if (SlicedBuckets.Num() == ClampedCount) return;

	TArray<TWeakObjectPtr<USGAS_NPCComponent>> AllValid;
	AllValid.Reserve(CachedRegisteredCount);
	for (const TArray<TWeakObjectPtr<USGAS_NPCComponent>>& Bucket : SlicedBuckets)
	{
		for (const TWeakObjectPtr<USGAS_NPCComponent>& Weak : Bucket)
		{
			if (Weak.IsValid()) AllValid.Add(Weak);
		}
	}

	SlicedBuckets.Reset();
	SlicedBuckets.SetNum(ClampedCount);
	CachedRegisteredCount = 0;

	for (int32 i = 0; i < AllValid.Num(); ++i)
	{
		if (USGAS_NPCComponent* Comp = AllValid[i].Get())
		{
			const int32 TargetBucket = i % ClampedCount;
			Comp->RegisteredBucketIndex = TargetBucket;
			SlicedBuckets[TargetBucket].Add(Comp);
			++CachedRegisteredCount;
		}
	}

	CurrentBucketIndex = CurrentBucketIndex % ClampedCount;
}

int32 USGAS_SimulationSubsystem::GetRegisteredComponentCount() const
{
	return CachedRegisteredCount;
}

void USGAS_SimulationSubsystem::SetCurrentSimTime(double InSimTime)
{
	if (!FMath::IsFinite(InSimTime)) return;
	if (InSimTime < CurrentSimTime)
	{
		HandleClockRewind(InSimTime);
		return;
	}
	CurrentSimTime = InSimTime;
}

void USGAS_SimulationSubsystem::SyncClientClockState(double ServerSimTime, float InReplicatedTimeScale)
{
	if (IsServer()) return;

	if (FMath::IsFinite(InReplicatedTimeScale))
	{
		if (InReplicatedTimeScale <= 0.0f)
		{
			bIsPaused = true;
		}
		else
		{
			bIsPaused = false;
			TimeDilation = InReplicatedTimeScale;
		}
	}

	// 允许基于服务端最新时间戳双向对齐（纠正服务端暂停/变速引发的客户端超前漂移）
	if (FMath::IsFinite(ServerSimTime) && ServerSimTime >= 0.0)
	{
		if (!FMath::IsNearlyEqual(CurrentSimTime, ServerSimTime, 0.05))
		{
			CurrentSimTime = ServerSimTime;
		}
	}
}

void USGAS_SimulationSubsystem::HandleClockRewind(double NewSimTime)
{
	CurrentSimTime = NewSimTime;
	ScheduledEvents.Reset();

	FScopedIterationGuard IterGuard(*this);
	for (const TArray<TWeakObjectPtr<USGAS_NPCComponent>>& Bucket : SlicedBuckets)
	{
		for (const TWeakObjectPtr<USGAS_NPCComponent>& Weak : Bucket)
		{
			if (PendingUnregisters.Contains(Weak)) continue;
			if (USGAS_NPCComponent* Comp = Weak.Get())
			{
				Comp->ResetSimulationClock(NewSimTime);
				if (IsServer() && Weak.IsValid() && Comp->RegisteredBucketIndex != INDEX_NONE && !PendingUnregisters.Contains(Weak))
				{
					ScheduleThresholdEvent(Comp);
				}
			}
		}
	}
}

void USGAS_SimulationSubsystem::SyncSimTimeScaleToComponents()
{
	if (!IsServer()) return;
	const float EffectiveScale = bIsPaused ? 0.0f : TimeDilation;

	FScopedIterationGuard IterGuard(*this);
	for (const TArray<TWeakObjectPtr<USGAS_NPCComponent>>& Bucket : SlicedBuckets)
	{
		for (const TWeakObjectPtr<USGAS_NPCComponent>& Weak : Bucket)
		{
			if (PendingUnregisters.Contains(Weak)) continue;
			if (USGAS_NPCComponent* Comp = Weak.Get())
			{
				Comp->SetReplicatedSimTimeScale(EffectiveScale);
				Comp->SyncExtrapolatedStats(CurrentSimTime);
			}
		}
	}
}

void USGAS_SimulationSubsystem::SetTimeDilation(float InDilation)
{
	if (!FMath::IsFinite(InDilation)) return;
	const float NewDilation = FMath::Max(0.0f, InDilation);
	if (FMath::IsNearlyEqual(TimeDilation, NewDilation, 0.0001f)) return;

	TimeDilation = NewDilation;
	SyncSimTimeScaleToComponents();
}

void USGAS_SimulationSubsystem::SetPaused(bool bInPaused)
{
	if (bIsPaused == bInPaused) return;
	bIsPaused = bInPaused;
	SyncSimTimeScaleToComponents();
}

void USGAS_SimulationSubsystem::SetCustomTimeProvider(const TScriptInterface<ISGAS_TimeProvider>& InProvider)
{
	CustomTimeProvider = InProvider;
}

void USGAS_SimulationSubsystem::ClearCustomTimeProvider()
{
	CustomTimeProvider = nullptr;
}

void USGAS_SimulationSubsystem::AdvanceSimTime(float DeltaSeconds)
{
	if (CustomTimeProvider.GetObject())
	{
		const double ProviderTime = ISGAS_TimeProvider::Execute_GetSimTimeSeconds(CustomTimeProvider.GetObject());
		if (!FMath::IsFinite(ProviderTime)) return;
		if (ProviderTime < CurrentSimTime)
		{
			HandleClockRewind(ProviderTime);
		}
		else
		{
			CurrentSimTime = ProviderTime;
		}
	}
	else if (!bIsPaused)
	{
		if (!FMath::IsFinite(DeltaSeconds) || DeltaSeconds < 0.0f) return;
		if (!FMath::IsFinite(TimeDilation)) return;
		const double DeltaSim = static_cast<double>(DeltaSeconds) * static_cast<double>(TimeDilation);
		if (FMath::IsFinite(DeltaSim)) CurrentSimTime += DeltaSim;
	}
}

void USGAS_SimulationSubsystem::RefreshComponentsForConfigChange(const FCGAS_FeatureConfig& ActiveConfig)
{
	const bool bEnableChanged = (bLastEnableSimGAS != ActiveConfig.bEnableSimGASSimulation);
	const bool bScaleChanged = !FMath::IsNearlyEqual(LastGlobalDecayScale, ActiveConfig.GlobalSimDecayRateScale, 0.001f);

	if (!bEnableChanged && !bScaleChanged) return;

	bLastEnableSimGAS = ActiveConfig.bEnableSimGASSimulation;
	LastGlobalDecayScale = ActiveConfig.GlobalSimDecayRateScale;

	if (!IsServer()) return;

	FScopedIterationGuard IterGuard(*this);
	for (const TArray<TWeakObjectPtr<USGAS_NPCComponent>>& Bucket : SlicedBuckets)
	{
		for (const TWeakObjectPtr<USGAS_NPCComponent>& Weak : Bucket)
		{
			if (PendingUnregisters.Contains(Weak)) continue;
			if (USGAS_NPCComponent* Comp = Weak.Get())
			{
				if (bScaleChanged && ActiveConfig.bEnableSimGASSimulation)
				{
					Comp->RefreshAllAnchors(CurrentSimTime);
					if (Weak.IsValid() && Comp->RegisteredBucketIndex != INDEX_NONE && !PendingUnregisters.Contains(Weak))
					{
						ScheduleThresholdEvent(Comp);
					}
				}
				else
				{
					// bEnableSimGASSimulation 开关变化时立即同步外推快照（关闭时清空客户端旧速率）
					Comp->RefreshAllAnchors(CurrentSimTime);
				}
			}
		}
	}
}

void USGAS_SimulationSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	if (!FMath::IsFinite(DeltaTime) || DeltaTime < 0.0f) return;

	const FCGAS_FeatureConfig& ActiveConfig = UCGAS_DeveloperSettings::GetActiveConfig();
	RefreshComponentsForConfigChange(ActiveConfig);
	if (!ActiveConfig.bEnableSimGASSimulation) return;

	UWorld* World = GetWorld();
	if (!World || World->IsPaused()) return;
	if (!IsServer())
	{
		AdvanceSimTime(DeltaTime);
		return;
	}

	const int32 DesiredBuckets = FMath::Clamp(ActiveConfig.SimNumBuckets, 1, 64);
	if (SlicedBuckets.Num() != DesiredBuckets) RebalanceBuckets(DesiredBuckets);

	const int32 BucketCount = FMath::Max(1, SlicedBuckets.Num());
	const float EffectiveInterval = FMath::Max(0.05f, ActiveConfig.SimSimulationInterval);
	const float SlicedInterval = EffectiveInterval / static_cast<float>(BucketCount);

	// 限制累加器与单帧追帧切片上限，彻底防止大卡顿后陷入卡顿螺旋
	const float MaxAccumulator = SlicedInterval * static_cast<float>(MaxSlicesPerFrame);
	SlicedAccumulator = FMath::Min(SlicedAccumulator + DeltaTime, MaxAccumulator);
	if (SlicedAccumulator < SlicedInterval) return;

	float FrameSimTimeMs = 0.0f;
	int32 FrameProcessedCount = 0;
	int32 SlicesThisFrame = 0;
	while (SlicedAccumulator >= SlicedInterval && SlicesThisFrame < MaxSlicesPerFrame)
	{
		SlicedAccumulator -= SlicedInterval;
		TickSimulationSliced(SlicedInterval);
		FrameSimTimeMs += LastFrameSimulationTimeMs;
		FrameProcessedCount += LastFrameProcessedCount;
		++SlicesThisFrame;
	}
	LastFrameSimulationTimeMs = FrameSimTimeMs;
	LastFrameProcessedCount = FrameProcessedCount;
}

TStatId USGAS_SimulationSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(USGAS_SimulationSubsystem, STATGROUP_Tickables);
}

void USGAS_SimulationSubsystem::TickSimulationSliced(float DeltaSeconds)
{
	const FCGAS_FeatureConfig& ActiveConfig = UCGAS_DeveloperSettings::GetActiveConfig();
	RefreshComponentsForConfigChange(ActiveConfig);
	if (!ActiveConfig.bEnableSimGASSimulation) return;

	const double StartTime = FPlatformTime::Seconds();
	TRACE_CPUPROFILER_EVENT_SCOPE(SGAS_TickSimulationSliced);

	const int32 DesiredBuckets = FMath::Clamp(ActiveConfig.SimNumBuckets, 1, 64);
	if (!IsIteratingBuckets() && SlicedBuckets.Num() != DesiredBuckets) RebalanceBuckets(DesiredBuckets);

	AdvanceSimTime(DeltaSeconds);

	// 定期计算并分发各 NPC 的视距 LOD (WP5.3)；若 bEnableSimLOD 从 true->false 跳变则主动全员复位 LOD0_Near
	if (ActiveConfig.bEnableSimLOD)
	{
		bLastEnableSimLOD = true;
		LODCheckInterval = FMath::Max(0.1f, ActiveConfig.SimLODCheckInterval);
		LODCheckTimer += FMath::IsFinite(DeltaSeconds) ? FMath::Max(0.0f, DeltaSeconds) : 0.0f;
		if (LODCheckTimer >= LODCheckInterval)
		{
			LODCheckTimer = 0.0f;
			UpdateSimulationLODs();
		}
	}
	else if (bLastEnableSimLOD)
	{
		bLastEnableSimLOD = false;
		LODCheckTimer = 0.0f;
		UpdateSimulationLODs();
	}

	// 处理最小堆中到期的事件 (WP5.1)
	ProcessScheduledEvents();

	if (SlicedBuckets.IsEmpty()) return;

	int32 ProcessedCount = 0;
	CurrentBucketIndex = CurrentBucketIndex % SlicedBuckets.Num();

	{
		FScopedIterationGuard IterGuard(*this);
		TArray<TWeakObjectPtr<USGAS_NPCComponent>>& Bucket = SlicedBuckets[CurrentBucketIndex];

		for (auto It = Bucket.CreateIterator(); It; ++It)
		{
			const TWeakObjectPtr<USGAS_NPCComponent> WeakComp = *It;
			USGAS_NPCComponent* Comp = WeakComp.Get();
			if (!IsValid(Comp))
			{
				It.RemoveCurrent();
				CachedRegisteredCount = FMath::Max(0, CachedRegisteredCount - 1);
				continue;
			}
			if (PendingUnregisters.Contains(WeakComp)) continue;

			if (bIsPaused) continue;

			const ESGAS_SimLOD LOD = Comp->GetSimLOD();
			const bool bShouldProcess =
				(LOD == ESGAS_SimLOD::LOD0_Near) ||
				(LOD == ESGAS_SimLOD::LOD1_Mid && (((LOD1CycleCounter + CurrentBucketIndex) % 3) == 0));

			if (bShouldProcess)
			{
				Comp->AdvanceSimulation(CurrentSimTime);
				if (WeakComp.IsValid() && IsValid(Comp) &&
					Comp->RegisteredBucketIndex != INDEX_NONE &&
					!PendingUnregisters.Contains(WeakComp))
				{
					ScheduleThresholdEvent(Comp);
				}
				++ProcessedCount;
			}
			// LOD2_Far: 不进入切片轮询，纯靠最小堆事件唤醒与惰性求值
		}
	}

	CurrentBucketIndex = (CurrentBucketIndex + 1) % SlicedBuckets.Num();
	if (CurrentBucketIndex == 0) ++LOD1CycleCounter;

	LastFrameSimulationTimeMs = static_cast<float>((FPlatformTime::Seconds() - StartTime) * 1000.0);
	LastFrameProcessedCount = ProcessedCount;
}

void USGAS_SimulationSubsystem::TickSimulation(float DeltaSeconds)
{
	const FCGAS_FeatureConfig& ActiveConfig = UCGAS_DeveloperSettings::GetActiveConfig();
	RefreshComponentsForConfigChange(ActiveConfig);
	if (!ActiveConfig.bEnableSimGASSimulation) return;

	const double StartTime = FPlatformTime::Seconds();
	TRACE_CPUPROFILER_EVENT_SCOPE(SGAS_TickSimulation);

	AdvanceSimTime(DeltaSeconds);
	ProcessScheduledEvents();

	int32 ProcessedCount = 0;
	{
		FScopedIterationGuard IterGuard(*this);
		for (TArray<TWeakObjectPtr<USGAS_NPCComponent>>& Bucket : SlicedBuckets)
		{
			for (auto It = Bucket.CreateIterator(); It; ++It)
			{
				const TWeakObjectPtr<USGAS_NPCComponent> WeakComp = *It;
				USGAS_NPCComponent* Comp = WeakComp.Get();
				if (!IsValid(Comp))
				{
					It.RemoveCurrent();
					CachedRegisteredCount = FMath::Max(0, CachedRegisteredCount - 1);
					continue;
				}
				if (PendingUnregisters.Contains(WeakComp)) continue;

				if (!bIsPaused)
				{
					Comp->AdvanceSimulation(CurrentSimTime);
					if (WeakComp.IsValid() && IsValid(Comp) &&
						Comp->RegisteredBucketIndex != INDEX_NONE &&
						!PendingUnregisters.Contains(WeakComp))
					{
						ScheduleThresholdEvent(Comp);
					}
					++ProcessedCount;
				}
			}
		}
	}

	LastFrameSimulationTimeMs = static_cast<float>((FPlatformTime::Seconds() - StartTime) * 1000.0);
	LastFrameProcessedCount = ProcessedCount;
}

bool USGAS_SimulationSubsystem::IsServer() const
{
	const UWorld* World = GetWorld();
	if (!World) return false;
	return World->GetNetMode() != NM_Client;
}

// -----------------------------------------------------------------------------
// 事件驱动调度 (WP5.1) 与 模拟 LOD (WP5.3)
// -----------------------------------------------------------------------------

void USGAS_SimulationSubsystem::ScheduleThresholdEvent(USGAS_NPCComponent* Component)
{
	if (!IsValid(Component)) return;
	if (!Component->bAutoSimulate || Component->IsPromotedToFullGAS() || PendingUnregisters.Contains(Component))
	{
		Component->InvalidateScheduledEvents();
		return;
	}

	ESGAS_Stat Stat = ESGAS_Stat::MAX_STATS;
	const double WakeSimTime = Component->ComputeNextThresholdEventTime(CurrentSimTime, Stat);
	if (!FMath::IsFinite(WakeSimTime) || WakeSimTime < 0.0)
	{
		if (Component->ScheduledWakeSimTime >= 0.0) ++Component->ScheduleGeneration;
		Component->ScheduledWakeSimTime = -1.0;
		return;
	}

	ScheduleThresholdEventWithTime(Component, WakeSimTime, Stat);
}

void USGAS_SimulationSubsystem::ScheduleThresholdEventWithTime(USGAS_NPCComponent* Component, double WakeSimTime, ESGAS_Stat Stat)
{
	if (!IsValid(Component) || !FMath::IsFinite(WakeSimTime) || WakeSimTime < 0.0) return;

	// 若预测唤醒时间未变化 (容差 0.05s)，跳过入堆与代数递增，杜绝僵尸节点膨胀
	if (Component->ScheduledWakeSimTime >= 0.0 && FMath::IsNearlyEqual(WakeSimTime, Component->ScheduledWakeSimTime, 0.05))
	{
		return;
	}

	Component->ScheduledWakeSimTime = WakeSimTime;
	const uint32 NextGen = ++Component->ScheduleGeneration;

	FSGAS_ScheduledThresholdEvent NewEvent;
	NewEvent.Component = Component;
	NewEvent.WakeSimTime = WakeSimTime;
	NewEvent.Stat = Stat;
	NewEvent.Generation = NextGen;

	ScheduledEvents.HeapPush(NewEvent);

	// 定期惰性压缩堆中过期代数与悬空条目
	const int32 RegCount = GetRegisteredComponentCount();
	if (ScheduledEvents.Num() > 64 && ScheduledEvents.Num() > RegCount * 4)
	{
		ScheduledEvents.RemoveAllSwap([](const FSGAS_ScheduledThresholdEvent& Ev)
		{
			USGAS_NPCComponent* Comp = Ev.Component.Get();
			return !IsValid(Comp) || Ev.Generation != Comp->ScheduleGeneration;
		});
		ScheduledEvents.Heapify();
	}
}

void USGAS_SimulationSubsystem::ProcessScheduledEvents()
{
	if (bIsPaused) return;
	if (!UCGAS_DeveloperSettings::GetActiveConfig().bEnableSimGASSimulation) return;

	FScopedIterationGuard IterGuard(*this);

	TSet<FObjectKey> ProcessedThisPass;
	const int32 MaxPopsThisPass = FMath::Max(1024, ScheduledEvents.Num() * 2 + CachedRegisteredCount * 4 + 64);
	int32 PopCount = 0;

	while (ScheduledEvents.Num() > 0 && ScheduledEvents[0].WakeSimTime <= CurrentSimTime)
	{
		if (++PopCount > MaxPopsThisPass)
		{
			ensureMsgf(false, TEXT("[SGAS] ProcessScheduledEvents hit safety pop limit (%d) at SimTime=%.3f — aborting pass."),
				MaxPopsThisPass, CurrentSimTime);
			break;
		}

		FSGAS_ScheduledThresholdEvent Top;
		ScheduledEvents.HeapPop(Top);

		USGAS_NPCComponent* Comp = Top.Component.Get();
		if (!IsValid(Comp)) continue;

		// 惰性失效检查
		if (Top.Generation != Comp->ScheduleGeneration) continue;

		// 跳过停用自动模拟、已晋升 FullGAS 或正在注销的组件，且绝不重新入堆
		if (!Comp->bAutoSimulate || Comp->IsPromotedToFullGAS() ||
			Comp->RegisteredBucketIndex == INDEX_NONE || PendingUnregisters.Contains(Top.Component))
		{
			Comp->ScheduledWakeSimTime = -1.0;
			continue;
		}

		// 防同帧无进展死循环：单组件本轮最多唤醒一次
		const FObjectKey CompKey(Comp);
		if (ProcessedThisPass.Contains(CompKey))
		{
			ensureMsgf(false, TEXT("[SGAS] Component '%s' re-entered ProcessScheduledEvents in same pass at SimTime=%.3f."),
				*GetNameSafe(Comp->GetOwner()), CurrentSimTime);
			Comp->ScheduledWakeSimTime = -1.0;
			continue;
		}
		ProcessedThisPass.Add(CompKey);

		Comp->ScheduledWakeSimTime = -1.0;
		Comp->AdvanceSimulation(CurrentSimTime);

		// 回调返回后通过弱指针、有效性与注销态全面复检再决定是否重排期
		if (!Top.Component.IsValid() || !IsValid(Comp) ||
			Comp->RegisteredBucketIndex == INDEX_NONE ||
			PendingUnregisters.Contains(Top.Component) ||
			!Comp->bAutoSimulate || Comp->IsPromotedToFullGAS())
		{
			continue;
		}

		ESGAS_Stat NextStat = ESGAS_Stat::MAX_STATS;
		const double NextWakeTime = Comp->ComputeNextThresholdEventTime(CurrentSimTime, NextStat);
		if (FMath::IsFinite(NextWakeTime) && NextWakeTime > CurrentSimTime)
		{
			ScheduleThresholdEventWithTime(Comp, NextWakeTime, NextStat);
		}
		else if (NextWakeTime >= 0.0)
		{
			UE_LOG(LogSimGAS, Warning,
				TEXT("[SGAS] Component '%s' computed non-advancing WakeTime %.3f <= CurrentSimTime %.3f after AdvanceSimulation; deferring."),
				*GetNameSafe(Comp->GetOwner()), NextWakeTime, CurrentSimTime);
			Comp->ScheduledWakeSimTime = -1.0;
		}
	}
}

void USGAS_SimulationSubsystem::SetLODDistances(float InLOD0MaxDistance, float InLOD1MaxDistance)
{
	if (!FMath::IsFinite(InLOD0MaxDistance) || !FMath::IsFinite(InLOD1MaxDistance)) return;
	LOD0_MaxDistance = FMath::Max(100.0f, InLOD0MaxDistance);
	LOD1_MaxDistance = FMath::Max(LOD0_MaxDistance + 100.0f, InLOD1MaxDistance);
	bHasExplicitLODDistanceOverride = true;
}

float USGAS_SimulationSubsystem::GetLOD0MaxDistance() const
{
	if (bHasExplicitLODDistanceOverride) return LOD0_MaxDistance;
	return FMath::Max(100.0f, UCGAS_DeveloperSettings::GetActiveConfig().SimLOD0MaxDistance);
}

float USGAS_SimulationSubsystem::GetLOD1MaxDistance() const
{
	if (bHasExplicitLODDistanceOverride) return LOD1_MaxDistance;
	const float EffLOD0 = GetLOD0MaxDistance();
	return FMath::Max(EffLOD0 + 100.0f, UCGAS_DeveloperSettings::GetActiveConfig().SimLOD1MaxDistance);
}

void USGAS_SimulationSubsystem::UpdateSimulationLODs()
{
	const FCGAS_FeatureConfig& ActiveConfig = UCGAS_DeveloperSettings::GetActiveConfig();
	if (!ActiveConfig.bEnableSimLOD)
	{
		FScopedIterationGuard IterGuard(*this);
		for (TArray<TWeakObjectPtr<USGAS_NPCComponent>>& Bucket : SlicedBuckets)
		{
			for (const TWeakObjectPtr<USGAS_NPCComponent>& Weak : Bucket)
			{
				if (PendingUnregisters.Contains(Weak)) continue;
				if (USGAS_NPCComponent* Comp = Weak.Get()) Comp->SetSimLOD(ESGAS_SimLOD::LOD0_Near);
			}
		}
		return;
	}

	const UWorld* World = GetWorld();
	if (!World) return;

	TArray<FVector> PlayerLocations;
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		if (const APlayerController* PC = It->Get())
		{
			if (const APawn* Pawn = PC->GetPawn())
			{
				PlayerLocations.Add(Pawn->GetActorLocation());
			}
			else
			{
				FVector ViewLoc = FVector::ZeroVector;
				FRotator ViewRot = FRotator::ZeroRotator;
				PC->GetPlayerViewPoint(ViewLoc, ViewRot);
				PlayerLocations.Add(ViewLoc);
			}
		}
	}

	if (PlayerLocations.IsEmpty()) return;

	// 实时读取有效 LOD 距离（保留 SetLODDistances 显式覆盖兼容），全程采用 UE 5.9 LWC double 精度
	const double EffLOD0 = static_cast<double>(GetLOD0MaxDistance());
	const double EffLOD1 = static_cast<double>(GetLOD1MaxDistance());
	if (!bHasExplicitLODDistanceOverride)
	{
		LOD0_MaxDistance = static_cast<float>(EffLOD0);
		LOD1_MaxDistance = static_cast<float>(EffLOD1);
	}

	const double LOD0_DegradeDistSq = EffLOD0 * EffLOD0;
	const double LOD1_DegradeDistSq = EffLOD1 * EffLOD1;
	const double LOD0_UpgradeDist = FMath::Max(0.0, EffLOD0 - LODHysteresisBandCm);
	const double LOD1_UpgradeDist = FMath::Max(LOD0_UpgradeDist, EffLOD1 - LODHysteresisBandCm);
	const double LOD0_UpgradeDistSq = LOD0_UpgradeDist * LOD0_UpgradeDist;
	const double LOD1_UpgradeDistSq = LOD1_UpgradeDist * LOD1_UpgradeDist;

	FScopedIterationGuard IterGuard(*this);
	for (TArray<TWeakObjectPtr<USGAS_NPCComponent>>& Bucket : SlicedBuckets)
	{
		for (const TWeakObjectPtr<USGAS_NPCComponent>& Weak : Bucket)
		{
			if (PendingUnregisters.Contains(Weak)) continue;
			USGAS_NPCComponent* Comp = Weak.Get();
			if (!IsValid(Comp)) continue;

			const AActor* Owner = Comp->GetOwner();
			if (!Owner) continue;

			const FVector NPCLoc = Owner->GetActorLocation();
			double MinDistSq = TNumericLimits<double>::Max();
			for (const FVector& PLoc : PlayerLocations)
			{
				const double DistSq = FVector::DistSquared(NPCLoc, PLoc);
				if (DistSq < MinDistSq) MinDistSq = DistSq;
			}

			// 带 200cm 滞回带的 LOD 判定：降级严格在配置距离边界触发，回升需向内越过滞回带防边界抖动
			const ESGAS_SimLOD CurrentLOD = Comp->GetSimLOD();
			ESGAS_SimLOD TargetLOD = CurrentLOD;

			switch (CurrentLOD)
			{
			case ESGAS_SimLOD::LOD0_Near:
				if (MinDistSq > LOD1_DegradeDistSq) TargetLOD = ESGAS_SimLOD::LOD2_Far;
				else if (MinDistSq > LOD0_DegradeDistSq) TargetLOD = ESGAS_SimLOD::LOD1_Mid;
				break;
			case ESGAS_SimLOD::LOD1_Mid:
				if (MinDistSq <= LOD0_UpgradeDistSq) TargetLOD = ESGAS_SimLOD::LOD0_Near;
				else if (MinDistSq > LOD1_DegradeDistSq) TargetLOD = ESGAS_SimLOD::LOD2_Far;
				break;
			case ESGAS_SimLOD::LOD2_Far:
				if (MinDistSq <= LOD0_UpgradeDistSq) TargetLOD = ESGAS_SimLOD::LOD0_Near;
				else if (MinDistSq <= LOD1_UpgradeDistSq) TargetLOD = ESGAS_SimLOD::LOD1_Mid;
				break;
			}

			Comp->SetSimLOD(TargetLOD);
		}
	}
}

// -----------------------------------------------------------------------------
// 环境因素输入 (Global Environmental Factors - WP3.4)
// -----------------------------------------------------------------------------

void USGAS_SimulationSubsystem::SetGlobalFactor(FGameplayTag FactorTag, float Value)
{
	if (!IsServer()) return;
	if (!FactorTag.IsValid() || !FMath::IsFinite(Value)) return;

	if (const float* Existing = GlobalFactors.Find(FactorTag))
	{
		if (FMath::IsNearlyEqual(*Existing, Value, 0.001f)) return;
	}

	{
		FScopedIterationGuard IterGuard(*this);

		// 先结清旧因子下的累积衰减并对齐 LastSimTime，仅唤醒引用该因子的 NPC
		for (const TArray<TWeakObjectPtr<USGAS_NPCComponent>>& Bucket : SlicedBuckets)
		{
			for (const TWeakObjectPtr<USGAS_NPCComponent>& WeakComp : Bucket)
			{
				if (PendingUnregisters.Contains(WeakComp)) continue;
				if (USGAS_NPCComponent* Comp = WeakComp.Get())
				{
					if (!Comp->CompiledRules || !Comp->CompiledRules->ReferencedGlobalFactors.Contains(FactorTag)) continue;
					Comp->AdvanceSimulation(CurrentSimTime);
				}
			}
		}

		GlobalFactors.Add(FactorTag, Value);
		OnGlobalFactorChanged.Broadcast(FactorTag, Value);
		OnGlobalFactorChangedNative.Broadcast(FactorTag, Value);

		// 刷新受影响 NPC 的锚点速率并重新调度唤醒事件
		for (const TArray<TWeakObjectPtr<USGAS_NPCComponent>>& Bucket : SlicedBuckets)
		{
			for (const TWeakObjectPtr<USGAS_NPCComponent>& WeakComp : Bucket)
			{
				USGAS_NPCComponent* Comp = WeakComp.Get();
				if (!IsValid(Comp) || Comp->RegisteredBucketIndex == INDEX_NONE || PendingUnregisters.Contains(WeakComp)) continue;
				if (!Comp->CompiledRules || !Comp->CompiledRules->ReferencedGlobalFactors.Contains(FactorTag)) continue;
				Comp->RefreshAllAnchors(CurrentSimTime);
				ScheduleThresholdEvent(Comp);
			}
		}
	}
}

float USGAS_SimulationSubsystem::GetGlobalFactor(FGameplayTag FactorTag, float DefaultValue) const
{
	if (const float* Found = GlobalFactors.Find(FactorTag)) return *Found;
	return DefaultValue;
}

void USGAS_SimulationSubsystem::ClearGlobalFactor(FGameplayTag FactorTag)
{
	if (!IsServer()) return;
	if (!FactorTag.IsValid() || !GlobalFactors.Contains(FactorTag)) return;

	{
		FScopedIterationGuard IterGuard(*this);

		for (const TArray<TWeakObjectPtr<USGAS_NPCComponent>>& Bucket : SlicedBuckets)
		{
			for (const TWeakObjectPtr<USGAS_NPCComponent>& WeakComp : Bucket)
			{
				if (PendingUnregisters.Contains(WeakComp)) continue;
				if (USGAS_NPCComponent* Comp = WeakComp.Get())
				{
					if (!Comp->CompiledRules || !Comp->CompiledRules->ReferencedGlobalFactors.Contains(FactorTag)) continue;
					Comp->AdvanceSimulation(CurrentSimTime);
				}
			}
		}

		if (GlobalFactors.Remove(FactorTag) > 0)
		{
			OnGlobalFactorChanged.Broadcast(FactorTag, 0.0f);
			OnGlobalFactorChangedNative.Broadcast(FactorTag, 0.0f);

			for (const TArray<TWeakObjectPtr<USGAS_NPCComponent>>& Bucket : SlicedBuckets)
			{
				for (const TWeakObjectPtr<USGAS_NPCComponent>& WeakComp : Bucket)
				{
					USGAS_NPCComponent* Comp = WeakComp.Get();
					if (!IsValid(Comp) || Comp->RegisteredBucketIndex == INDEX_NONE || PendingUnregisters.Contains(WeakComp)) continue;
					if (!Comp->CompiledRules || !Comp->CompiledRules->ReferencedGlobalFactors.Contains(FactorTag)) continue;
					Comp->RefreshAllAnchors(CurrentSimTime);
					ScheduleThresholdEvent(Comp);
				}
			}
		}
	}
}

// -----------------------------------------------------------------------------
// 规则编译与共享缓存 (WP5.7)
// -----------------------------------------------------------------------------

void USGAS_SimulationSubsystem::InvalidateAllRuleCaches()
{
	RuleCacheMap.Reset();
}

TSharedRef<FSGAS_CompiledRuleCache> USGAS_SimulationSubsystem::CompileRuleCache(
	const TArray<TObjectPtr<USGAS_StatThresholdRuleSet>>& RuleSets,
	const USGAS_StatRegistry* StatRegistry)
{
	TSharedRef<FSGAS_CompiledRuleCache> NewCache = MakeShared<FSGAS_CompiledRuleCache>();

	auto ResolveSlot = [StatRegistry](const FSGAS_StatId& StatId) -> uint8
	{
		if (!StatId.IsValid()) return static_cast<uint8>(INDEX_NONE);
		const ESGAS_Stat Legacy = StatId.ToLegacyEnum();
		if (Legacy != ESGAS_Stat::MAX_STATS) return static_cast<uint8>(Legacy);
		uint8 Slot = static_cast<uint8>(INDEX_NONE);
		if (StatRegistry && StatRegistry->TryGetSlotIndex(StatId, Slot) && Slot < FSGAS_RuntimeStats::NumStats)
		{
			return Slot;
		}
		return static_cast<uint8>(INDEX_NONE);
	};

	for (const TObjectPtr<USGAS_StatThresholdRuleSet>& RuleSet : RuleSets)
	{
		if (!RuleSet) continue;

		for (const FSGAS_StatThreshold& Rule : RuleSet->ThresholdRules)
		{
			if (!Rule.TagToApply.IsValid()) continue;

			// 统一优先通过 Rule.GetResolvedStatId() 解析属性与物理槽位（彻底杜绝默认 Stat=Hunger 劫持自定义槽位）
			const FSGAS_StatId ResolvedStatId = Rule.GetResolvedStatId();
			if (!ResolvedStatId.IsValid()) continue;

			bool bFoundDuplicate = false;
			if (TArray<int32>* ExistingIndices = NewCache->StatIdToRuleIndices.Find(ResolvedStatId))
			{
				for (int32 ExistingIdx : *ExistingIndices)
				{
					if (NewCache->FlattenedRules[ExistingIdx].TagToApply == Rule.TagToApply)
					{
						bFoundDuplicate = true;
						if (Rule.Priority >= NewCache->FlattenedRules[ExistingIdx].Priority)
						{
							NewCache->FlattenedRules[ExistingIdx] = Rule;
						}
						break;
					}
				}
			}

			if (!bFoundDuplicate)
			{
				const int32 NewIdx = NewCache->FlattenedRules.Add(Rule);
				const ESGAS_Stat LegacyStat = ResolvedStatId.ToLegacyEnum();
				if (LegacyStat != ESGAS_Stat::MAX_STATS)
				{
					NewCache->StatToRuleIndices.FindOrAdd(LegacyStat).Add(NewIdx);
				}
				NewCache->StatIdToRuleIndices.FindOrAdd(ResolvedStatId).Add(NewIdx);
				NewCache->TagToRuleIndices.FindOrAdd(Rule.TagToApply).Add(NewIdx);

				const uint8 Slot = ResolveSlot(ResolvedStatId);
				if (Slot < FSGAS_RuntimeStats::NumStats)
				{
					NewCache->SlotToRuleIndices.FindOrAdd(Slot).Add(NewIdx);
				}
			}
		}

		for (const FSGAS_RateModifierRule& RateRule : RuleSet->RateModifierRules)
		{
			const FSGAS_StatId TargetId = RateRule.GetResolvedTargetStat();
			if (!TargetId.IsValid()) continue;
			if (!FMath::IsFinite(RateRule.RateMultiplier) || RateRule.RateMultiplier < 0.0f) continue;

			// 允许空 ConditionTag（无条件恒生效）
			NewCache->FlattenedRateModifierRules.Add(RateRule);
			if (RateRule.GlobalFactorTag.IsValid())
			{
				NewCache->ReferencedGlobalFactors.Add(RateRule.GlobalFactorTag);
			}
		}
	}

	// 按 Priority 降序稳定排序速率修正规则并建立 O(1) 槽位与 StatId 索引
	NewCache->FlattenedRateModifierRules.StableSort([](const FSGAS_RateModifierRule& A, const FSGAS_RateModifierRule& B)
	{
		return A.Priority > B.Priority;
	});

	for (int32 RuleIdx = 0; RuleIdx < NewCache->FlattenedRateModifierRules.Num(); ++RuleIdx)
	{
		const FSGAS_StatId TargetId = NewCache->FlattenedRateModifierRules[RuleIdx].GetResolvedTargetStat();
		if (!TargetId.IsValid()) continue;
		NewCache->StatIdToRateRuleIndices.FindOrAdd(TargetId).Add(RuleIdx);
		const uint8 Slot = ResolveSlot(TargetId);
		if (Slot < FSGAS_RuntimeStats::NumStats)
		{
			NewCache->SlotToRateRuleIndices.FindOrAdd(Slot).Add(RuleIdx);
		}
	}

	return NewCache;
}

TSharedPtr<const FSGAS_CompiledRuleCache> USGAS_SimulationSubsystem::GetOrCompileRuleCache(
	const TArray<TObjectPtr<USGAS_StatThresholdRuleSet>>& RuleSets,
	const USGAS_StatRegistry* StatRegistry)
{
	FSGAS_RuleCacheKey Key;
	Key.StatRegistry = StatRegistry;
	Key.RuleSets.Reserve(RuleSets.Num());
	for (const TObjectPtr<USGAS_StatThresholdRuleSet>& Set : RuleSets)
	{
		if (Set) Key.RuleSets.Add(Set.Get());
	}

	if (const TSharedPtr<const FSGAS_CompiledRuleCache>* Found = RuleCacheMap.Find(Key)) return *Found;

	// 定期清理已失效弱指针键，防止长时间运行积累过期缓存
	if (RuleCacheMap.Num() > 32)
	{
		for (auto It = RuleCacheMap.CreateIterator(); It; ++It)
		{
			if (It.Key().HasStaleReferences()) It.RemoveCurrent();
		}
	}

	TSharedPtr<const FSGAS_CompiledRuleCache> Result = CompileRuleCache(RuleSets, StatRegistry);
	RuleCacheMap.Add(MoveTemp(Key), Result);
	return Result;
}

void USGAS_SimulationSubsystem::GetAllRegisteredComponents(TArray<USGAS_NPCComponent*>& OutComponents) const
{
	OutComponents.Reset();
	for (const TArray<TWeakObjectPtr<USGAS_NPCComponent>>& Bucket : SlicedBuckets)
	{
		for (const TWeakObjectPtr<USGAS_NPCComponent>& WeakComp : Bucket)
		{
			if (USGAS_NPCComponent* Comp = WeakComp.Get()) OutComponents.Add(Comp);
		}
	}
}

// -----------------------------------------------------------------------------
// Stress / dev console helpers (excluded from Shipping builds)
// -----------------------------------------------------------------------------
#if !UE_BUILD_SHIPPING

void USGAS_SimulationSubsystem::SpawnTestPack(const TArray<FString>& Args, UWorld* World)
{
	if (!World)
	{
		UE_LOG(LogSimGAS, Warning, TEXT("[SGAS] SpawnTestPack: no world."));
		return;
	}

	if (World->GetNetMode() == NM_Client)
	{
		UE_LOG(LogSimGAS, Warning,
			TEXT("[SGAS] SpawnTestPack: refused on client (need server / standalone PIE)."));
		return;
	}

	int32 Count = 200;
	if (Args.Num() >= 1)
	{
		Count = FCString::Atoi(*Args[0]);
		if (Count <= 0) Count = 200;
	}
	Count = FMath::Clamp(Count, 1, 2000);

	USGAS_StatRegistry* StatReg = nullptr;
	USGAS_TagRegistry* TagReg = nullptr;
	if (Args.Num() >= 2) StatReg = LoadObject<USGAS_StatRegistry>(nullptr, *Args[1]);
	if (Args.Num() >= 3) TagReg = LoadObject<USGAS_TagRegistry>(nullptr, *Args[2]);

	FVector Origin = FVector::ZeroVector;
	if (APlayerController* PC = World->GetFirstPlayerController())
	{
		if (APawn* Pawn = PC->GetPawn()) Origin = Pawn->GetActorLocation();
	}

	const int32 Side = FMath::CeilToInt(FMath::Sqrt(static_cast<float>(Count)));
	constexpr float Spacing = 200.f;

	int32 Spawned = 0;
	for (int32 Y = 0; Y < Side && Spawned < Count; ++Y)
	{
		for (int32 X = 0; X < Side && Spawned < Count; ++X)
		{
			const FVector Loc = Origin + FVector(
				(X - Side / 2) * Spacing,
				(Y - Side / 2) * Spacing,
				50.f);
			const FTransform SpawnTransform(FRotator::ZeroRotator, Loc);

			// 延迟生成：在 BeginPlay 前完成注册表赋值，确保首次 BeginPlay 自动标脏同步并初始化
			ASGAS_NPCPawn* NPC = World->SpawnActorDeferred<ASGAS_NPCPawn>(
				ASGAS_NPCPawn::StaticClass(),
				SpawnTransform,
				nullptr,
				nullptr,
				ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn);
			if (!NPC) continue;

			if (USGAS_NPCComponent* Comp = NPC->GetSGASComponent())
			{
				if (StatReg) Comp->StatRegistry = StatReg;
				if (TagReg) Comp->TagRegistry = TagReg;
			}
			NPC->FinishSpawning(SpawnTransform);
			++Spawned;
		}
	}

	UE_LOG(LogSimGAS, Display, TEXT("[SGAS] SpawnTestPack: spawned %d / %d ASGAS_NPCPawn at (%s)"),
		Spawned, Count, *Origin.ToString());
}

void USGAS_SimulationSubsystem::ConsoleCmd_Dump(const TArray<FString>& Args, UWorld* World)
{
	if (!World) return;
	USGAS_SimulationSubsystem* Subsystem = World->GetSubsystem<USGAS_SimulationSubsystem>();
	if (!Subsystem) return;

	TArray<USGAS_NPCComponent*> Components;
	Subsystem->GetAllRegisteredComponents(Components);

	const FString TargetFilter = Args.Num() > 0 ? Args[0] : FString();

	UE_LOG(LogSimGAS, Display, TEXT("==================== [CGAS.SIM.DUMP] (Total Registered: %d, SimTime: %.2fs, Scale: %.2f%s) ===================="),
		Components.Num(), Subsystem->GetCurrentSimTime(), Subsystem->GetTimeDilation(), Subsystem->IsPaused() ? TEXT(", PAUSED") : TEXT(""));

	int32 MatchCount = 0;
	for (USGAS_NPCComponent* Comp : Components)
	{
		if (!IsValid(Comp)) continue;
		const FString ActorName = GetNameSafe(Comp->GetOwner());

		if (!TargetFilter.IsEmpty() && !ActorName.Contains(TargetFilter)) continue;

		MatchCount++;
		UE_LOG(LogSimGAS, Display, TEXT("--- NPC [%d]: %s ---"), MatchCount, *ActorName);

		FString StatLine;
		for (uint8 i = 0; i < static_cast<uint8>(ESGAS_Stat::MAX_STATS); ++i)
		{
			const ESGAS_Stat Stat = static_cast<ESGAS_Stat>(i);
			const uint8 RawVal = Comp->GetStat(Stat);
			const float NormVal = Comp->GetStatNormalized(Stat);
			const FString StatName = UEnum::GetValueAsString(Stat);
			const FString ShortName = StatName.RightChop(StatName.Find(TEXT("::")) + 2);
			StatLine += FString::Printf(TEXT("%s=%d(%.0f%%) "), *ShortName, RawVal, NormVal * 100.0f);
		}
		UE_LOG(LogSimGAS, Display, TEXT("    Stats: %s"), *StatLine);

		const FSGAS_TagMask Mask = Comp->GetTagMask();
		FString TagLine;
		if (const USGAS_TagRegistry* TagReg = Comp->TagRegistry)
		{
			for (const FSGAS_TagBinding& Binding : TagReg->TagBindings)
			{
				if (Mask.Has(Binding.Bit))
				{
					TagLine += FString::Printf(TEXT("[%s(Bit %d)] "), *Binding.Tag.ToString(), Binding.Bit);
				}
			}
		}
		if (TagLine.IsEmpty()) TagLine = TEXT("[None]");
		UE_LOG(LogSimGAS, Display, TEXT("    Active Tags: %s"), *TagLine);
	}

	if (MatchCount == 0 && !TargetFilter.IsEmpty())
	{
		UE_LOG(LogSimGAS, Warning, TEXT("[CGAS.SIM.DUMP] No registered NPC found matching filter '%s'."), *TargetFilter);
	}
	UE_LOG(LogSimGAS, Display, TEXT("===================================================================================================="));
}

void USGAS_SimulationSubsystem::ConsoleCmd_SetStat(const TArray<FString>& Args, UWorld* World)
{
	if (!World) return;
	if (World->GetNetMode() == NM_Client)
	{
		UE_LOG(LogSimGAS, Warning, TEXT("[CGAS.SIM.SETSTAT] Refused on client (server authority required)."));
		return;
	}
	if (Args.Num() < 3)
	{
		UE_LOG(LogSimGAS, Warning, TEXT("[CGAS.SIM.SETSTAT] Usage: cgas.sim.setstat <ActorName> <StatName> <0..255>"));
		return;
	}

	USGAS_SimulationSubsystem* Subsystem = World->GetSubsystem<USGAS_SimulationSubsystem>();
	if (!Subsystem) return;

	const FString TargetActorName = Args[0];
	const FString StatNameInput = Args[1];
	const int32 NewValueInt = FCString::Atoi(*Args[2]);
	const uint8 ClampedVal = static_cast<uint8>(FMath::Clamp(NewValueInt, 0, 255));

	TArray<USGAS_NPCComponent*> Components;
	Subsystem->GetAllRegisteredComponents(Components);

	USGAS_NPCComponent* TargetComp = nullptr;
	for (USGAS_NPCComponent* Comp : Components)
	{
		if (!IsValid(Comp)) continue;
		if (GetNameSafe(Comp->GetOwner()).Contains(TargetActorName))
		{
			TargetComp = Comp;
			break;
		}
	}

	if (!TargetComp)
	{
		UE_LOG(LogSimGAS, Warning, TEXT("[CGAS.SIM.SETSTAT] Could not find registered NPC matching '%s'."), *TargetActorName);
		return;
	}

	ESGAS_Stat TargetStat = ESGAS_Stat::MAX_STATS;
	const UEnum* StatEnum = StaticEnum<ESGAS_Stat>();
	for (int32 i = 0; i < StatEnum->NumEnums() - 1; ++i)
	{
		const FString Name = StatEnum->GetNameStringByIndex(i);
		if (Name.Equals(StatNameInput, ESearchCase::IgnoreCase))
		{
			TargetStat = static_cast<ESGAS_Stat>(StatEnum->GetValueByIndex(i));
			break;
		}
	}

	if (TargetStat == ESGAS_Stat::MAX_STATS)
	{
		UE_LOG(LogSimGAS, Warning, TEXT("[CGAS.SIM.SETSTAT] Unknown Stat name '%s'."), *StatNameInput);
		return;
	}

	const uint8 OldVal = TargetComp->GetStat(TargetStat);
	TargetComp->SetStat(TargetStat, ClampedVal);

	UE_LOG(LogSimGAS, Display, TEXT("[CGAS.SIM.SETSTAT] Updated NPC '%s' Stat '%s': %d -> %d"),
		*GetNameSafe(TargetComp->GetOwner()), *StatNameInput, OldVal, TargetComp->GetStat(TargetStat));
}

void USGAS_SimulationSubsystem::ConsoleCmd_TimeScale(const TArray<FString>& Args, UWorld* World)
{
	if (!World) return;
	if (World->GetNetMode() == NM_Client)
	{
		UE_LOG(LogSimGAS, Warning, TEXT("[CGAS.SIM.TIMESCALE] Refused on client (server authority required)."));
		return;
	}

	USGAS_SimulationSubsystem* Subsystem = World->GetSubsystem<USGAS_SimulationSubsystem>();
	if (!Subsystem) return;

	if (Args.Num() == 0)
	{
		UE_LOG(LogSimGAS, Display, TEXT("[CGAS.SIM.TIMESCALE] Current SimTime: %.2fs, TimeDilation: %.2f, Paused: %s"),
			Subsystem->GetCurrentSimTime(), Subsystem->GetTimeDilation(), Subsystem->IsPaused() ? TEXT("true") : TEXT("false"));
		return;
	}

	const float NewScale = FCString::Atof(*Args[0]);
	if (!FMath::IsFinite(NewScale))
	{
		UE_LOG(LogSimGAS, Warning, TEXT("[CGAS.SIM.TIMESCALE] Invalid non-finite scale '%s'."), *Args[0]);
		return;
	}
	if (NewScale <= 0.0f)
	{
		Subsystem->SetPaused(true);
		UE_LOG(LogSimGAS, Display, TEXT("[CGAS.SIM.TIMESCALE] Simulation PAUSED (TimeScale <= 0)."));
	}
	else
	{
		Subsystem->SetPaused(false);
		Subsystem->SetTimeDilation(NewScale);
		UE_LOG(LogSimGAS, Display, TEXT("[CGAS.SIM.TIMESCALE] Simulation TimeDilation set to %.2f (Unpaused)."), NewScale);
	}
}

static FAutoConsoleCommandWithWorldAndArgs GSGAS_SpawnTestPackCmd(
	TEXT("SGAS.SpawnTestPack"),
	TEXT("Spawn N ASGAS_NPCPawn instances on a grid around the local player. ")
	TEXT("Usage: SGAS.SpawnTestPack <N> [/Game/...StatRegistry] [/Game/...TagRegistry]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&USGAS_SimulationSubsystem::SpawnTestPack)
);

static FAutoConsoleCommandWithWorldAndArgs GCGAS_SimDumpCmd(
	TEXT("cgas.sim.dump"),
	TEXT("Dump simulation snapshot and stats of registered NPCs. Usage: cgas.sim.dump [ActorNameFilter]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&USGAS_SimulationSubsystem::ConsoleCmd_Dump)
);

static FAutoConsoleCommandWithWorldAndArgs GCGAS_SimSetStatCmd(
	TEXT("cgas.sim.setstat"),
	TEXT("Dynamically set a stat value for a registered NPC. Usage: cgas.sim.setstat <ActorName> <StatName> <0..255>"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&USGAS_SimulationSubsystem::ConsoleCmd_SetStat)
);

static FAutoConsoleCommandWithWorldAndArgs GCGAS_SimTimeScaleCmd(
	TEXT("cgas.sim.timescale"),
	TEXT("Adjust global SimTime scale or pause simulation. Usage: cgas.sim.timescale <Scale> (0 pauses, >0 dilates)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&USGAS_SimulationSubsystem::ConsoleCmd_TimeScale)
);

#endif // !UE_BUILD_SHIPPING
