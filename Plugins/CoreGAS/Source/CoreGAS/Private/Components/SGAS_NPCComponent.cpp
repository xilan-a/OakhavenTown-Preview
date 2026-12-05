// Copyright Cooker. All Rights Reserved.

#include "Components/SGAS_NPCComponent.h"

#include "Components/CGAS_AbilitySystemComponent.h"
#include "Data/CGAS_CharacterClassInfo.h"
#include "Data/SGAS_StatRegistry.h"
#include "Data/SGAS_StatThresholdRuleSet.h"
#include "Data/SGAS_TagRegistry.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Modules/CGAS_CharacterInitializer.h"
#include "Net/Core/PushModel/PushModel.h"
#include "Net/UnrealNetwork.h"
#include "Settings/CGAS_DeveloperSettings.h"
#include "Solvers/CGAS_CharacterAssetLoader.h"
#include "Subsystems/SGAS_SimulationSubsystem.h"
#include "Types/CGAS_Tags.h"

namespace SGAS_NPCCompPriv
{
	static constexpr float ExtrapolationSyncDeviationThreshold = 1.5f;
	static constexpr float ExtrapolationRateEpsilon = 0.01f;
	static const FName InitialTagsSourceName(TEXT("InitialTags"));
	static const FName ThresholdRulesSourceName(TEXT("ThresholdRules"));
	static const FName SaveGameSourceName(TEXT("SaveGame"));
}

USGAS_NPCComponent::USGAS_NPCComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	SetIsReplicatedByDefault(true);
}

void USGAS_NPCComponent::OnRegister()
{
	Super::OnRegister();
	UpdateDebugStats();
}

void USGAS_NPCComponent::BeginPlay()
{
	Super::BeginPlay();

	if (GetOwnerRole() == ROLE_Authority)
	{
		ResolveDesignerConfiguration();
	}

	UE_LOG(LogSimGAS, Verbose,
		TEXT("[SGAS] %s BeginPlay: OwnerRole=%d (Authority=%d), StatRegistry=%s"),
		*GetNameSafe(GetOwner()), static_cast<int32>(GetOwnerRole()),
		GetOwnerRole() == ROLE_Authority ? 1 : 0,
		StatRegistry ? *StatRegistry->GetName() : TEXT("NULL"));

	if (GetOwnerRole() == ROLE_Authority)
	{
		bool bInitializedFromClassInfo = false;
		if (CharacterClassInfo && ReplicatedInitData.ClassInfo.IsNull() && !bIsInitializingFromClassInfo)
		{
			if (AActor* Owner = GetOwner())
			{
				TGuardValue<bool> InitGuard(bIsInitializingFromClassInfo, true);
				const ECGAS_InitResult InitRes = UCGAS_CharacterInitializer::InitializeCharacterWithSeed(
					Owner, CharacterClassInfo.Get(), 0, true);
				bInitializedFromClassInfo = (InitRes == ECGAS_InitResult::Success || InitRes == ECGAS_InitResult::AlreadyInitialized);
				if (bInitializedFromClassInfo && ReplicatedInitData.ClassInfo.IsNull())
				{
					SetReplicatedPawnInitData(CharacterClassInfo.Get(), 0);
				}
			}
		}

		if (!bInitializedFromClassInfo)
		{
			InitializeFromRegistry();

			if (TagRegistry)
			{
				if (TagRegistry->GetMappedTagCount() == 0) TagRegistry->RebuildBitMap();
				static const FSGAS_TagSource InitialTagSource(SGAS_NPCCompPriv::InitialTagsSourceName);
				for (const FGameplayTag& Tag : InitialTags)
				{
					AddSimTag(Tag, InitialTagSource);
				}
			}

			BuildThresholdIndex();
			EvaluateAllThresholds();
		}
	}

	if (UWorld* World = GetWorld())
	{
		if (USGAS_SimulationSubsystem* Sim = World->GetSubsystem<USGAS_SimulationSubsystem>())
		{
			Sim->RegisterComponent(this);
			LastSimTime = Sim->GetCurrentSimTime();
			if (GetOwnerRole() == ROLE_Authority)
			{
				SetReplicatedSimTimeScale(Sim->IsPaused() ? 0.0f : Sim->GetTimeDilation());
			}
		}
	}

	if (GetOwnerRole() == ROLE_Authority)
	{
		MARK_PROPERTY_DIRTY_FROM_NAME(USGAS_NPCComponent, StatRegistry, this);
		MARK_PROPERTY_DIRTY_FROM_NAME(USGAS_NPCComponent, TagRegistry, this);
		MARK_PROPERTY_DIRTY_FROM_NAME(USGAS_NPCComponent, ThresholdRuleSets, this);
		const double InitSimTime = LastSimTime >= 0.0 ? LastSimTime : 0.0;
		RefreshAllAnchors(InitSimTime);
		SyncExtrapolatedStatsInternal(InitSimTime, /*bForceSync=*/true);
	}
}

void USGAS_NPCComponent::ResolveDesignerConfiguration()
{
	if (GetOwnerRole() != ROLE_Authority) return;

	const UCGAS_DeveloperSettings* Settings = GetDefault<UCGAS_DeveloperSettings>();
	if (!Settings) return;

	if (!StatRegistry) StatRegistry = Settings->LoadDefaultSimStatRegistry();
	if (!TagRegistry) TagRegistry = Settings->LoadDefaultSimTagRegistry();
}

void USGAS_NPCComponent::InitializeFromSimProfileData(
	USGAS_StatRegistry* InStatRegistry,
	const TMap<FSGAS_StatId, uint8>& InInitialStats,
	const FGameplayTagContainer& InInitialTags,
	const TArray<USGAS_StatThresholdRuleSet*>& InThresholdRuleSets,
	bool bInAutoSimulate)
{
	if (GetOwnerRole() != ROLE_Authority) return;

	if (InStatRegistry) StatRegistry = InStatRegistry;
	ResolveDesignerConfiguration();

	bAutoSimulate = bInAutoSimulate;

	// 先清理旧职业/旧初始化遗留的 InitialTagSource、ThresholdRules 来源标签、InitialTags 与 ThresholdRuleSets
	{
		FScopedBatchUpdate BatchUpdate(bIsBatchUpdating);

		static const FSGAS_TagSource InitialTagSource(SGAS_NPCCompPriv::InitialTagsSourceName);
		static const FSGAS_TagSource ThresholdSource(SGAS_NPCCompPriv::ThresholdRulesSourceName);
		RemoveAllTagsFromSource(InitialTagSource);
		RemoveAllTagsFromSource(ThresholdSource);

		InitialTags = InInitialTags;
		ThresholdRuleSets.Reset();
		for (USGAS_StatThresholdRuleSet* RuleSet : InThresholdRuleSets)
		{
			if (RuleSet) ThresholdRuleSets.AddUnique(RuleSet);
		}

		MARK_PROPERTY_DIRTY_FROM_NAME(USGAS_NPCComponent, StatRegistry, this);
		MARK_PROPERTY_DIRTY_FROM_NAME(USGAS_NPCComponent, TagRegistry, this);
		MARK_PROPERTY_DIRTY_FROM_NAME(USGAS_NPCComponent, ThresholdRuleSets, this);

		// 1. 重置基础默认数值（统一 0..31 单通道，清余量且钳制至 MaxValue）
		InitializeFromRegistry();

		// 2. 应用 StatId 初始数值覆盖（统一 0..31 单通道写入器，含自定义槽位广播与钳制）
		for (const TPair<FSGAS_StatId, uint8>& Pair : InInitialStats)
		{
			const uint8 SlotIndex = ResolveSlotForStatId(Pair.Key);
			if (SlotIndex < FSGAS_RuntimeStats::NumStats)
			{
				CommitSlotStatChange(SlotIndex, Pair.Value, /*bResetAccumulator=*/true);
			}
		}

		// 3. 写入新的初始标签（每条标签引用计数严格为 1）
		if (TagRegistry)
		{
			if (TagRegistry->GetMappedTagCount() == 0) TagRegistry->RebuildBitMap();
			for (const FGameplayTag& Tag : InitialTags)
			{
				AddSimTag(Tag, InitialTagSource);
			}
		}

		// 4. 构建并评估新规则集
		BuildThresholdIndex();
		EvaluateAllThresholds();
	}

	double CurrentSimTime = LastSimTime >= 0.0 ? LastSimTime : 0.0;
	if (const UWorld* World = GetWorld())
	{
		if (const USGAS_SimulationSubsystem* Sub = World->GetSubsystem<USGAS_SimulationSubsystem>())
		{
			CurrentSimTime = Sub->GetCurrentSimTime();
		}
	}
	LastSimTime = CurrentSimTime;
	RefreshAllAnchors(CurrentSimTime);
	SyncExtrapolatedStatsInternal(CurrentSimTime, /*bForceSync=*/true);
	InvalidateScheduledEvents();

	if (UWorld* World = GetWorld())
	{
		if (USGAS_SimulationSubsystem* Sub = World->GetSubsystem<USGAS_SimulationSubsystem>())
		{
			Sub->ScheduleThresholdEvent(this);
		}
	}
	UpdateDebugStats();
}

void USGAS_NPCComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (PawnInitLoadHandle.IsValid())
	{
		PawnInitLoadHandle->CancelHandle();
		PawnInitLoadHandle.Reset();
	}

	if (CachedPromotedSource.IsValid())
	{
		if (ICGAS_AttributeSource* PromotedSource = Cast<ICGAS_AttributeSource>(CachedPromotedSource.Get()))
		{
			PromotedSource->GetOnAttributeChangedNative().Remove(PromotedAttributeChangedHandle);
			PromotedSource->GetOnStateTagChangedNative().Remove(PromotedStateTagChangedHandle);
		}
	}
	PromotedAttributeChangedHandle.Reset();
	PromotedStateTagChangedHandle.Reset();
	CachedPromotedSource.Reset();

	if (UWorld* World = GetWorld())
	{
		if (USGAS_SimulationSubsystem* Sim = World->GetSubsystem<USGAS_SimulationSubsystem>())
		{
			Sim->UnregisterComponent(this);
		}
	}

	Super::EndPlay(EndPlayReason);
}

void USGAS_NPCComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	FDoRepLifetimeParams Params;
	Params.bIsPushBased = true;
	Params.Condition = COND_None;

	DOREPLIFETIME_WITH_PARAMS_FAST(USGAS_NPCComponent, RuntimeStats, Params);
	DOREPLIFETIME_WITH_PARAMS_FAST(USGAS_NPCComponent, TagMask, Params);
	DOREPLIFETIME_WITH_PARAMS_FAST(USGAS_NPCComponent, ExtrapolatedStats, Params);
	DOREPLIFETIME_WITH_PARAMS_FAST(USGAS_NPCComponent, ReplicatedSimTimeScale, Params);
	DOREPLIFETIME_WITH_PARAMS_FAST(USGAS_NPCComponent, bIsPromotedToFullGAS, Params);

	FDoRepLifetimeParams RegistryParams;
	RegistryParams.bIsPushBased = true;
	RegistryParams.Condition = COND_None;

	DOREPLIFETIME_WITH_PARAMS_FAST(USGAS_NPCComponent, StatRegistry, RegistryParams);
	DOREPLIFETIME_WITH_PARAMS_FAST(USGAS_NPCComponent, TagRegistry, RegistryParams);
	DOREPLIFETIME_WITH_PARAMS_FAST(USGAS_NPCComponent, ThresholdRuleSets, RegistryParams);
	DOREPLIFETIME_WITH_PARAMS_FAST(USGAS_NPCComponent, ReplicatedInitData, RegistryParams);
}

void USGAS_NPCComponent::SetReplicatedPawnInitData(UCGAS_CharacterClassInfo* InClassInfo, int32 InSeed)
{
	if (const AActor* OwnerActor = GetOwner())
	{
		if (OwnerActor->GetWorld() && !OwnerActor->HasAuthority()) return;
	}
	ReplicatedInitData.ClassInfo = InClassInfo;
	ReplicatedInitData.RandomSeed = InSeed;
	CachedPersona.bValid = false;

	if (GetOwner() && GetOwner()->GetWorld() && GetOwnerRole() == ROLE_Authority)
	{
		MARK_PROPERTY_DIRTY_FROM_NAME(USGAS_NPCComponent, ReplicatedInitData, this);
	}
}

void USGAS_NPCComponent::ApplyPawnInitClassInfo(UCGAS_CharacterClassInfo* LoadedClassInfo)
{
	if (!LoadedClassInfo) return;
	APawn* OwnerPawn = Cast<APawn>(GetOwner());
	if (!OwnerPawn) return;

	FCGAS_ResolvedCharacterData ResolvedData;
	if (UCGAS_CharacterInitializer::EvaluateCharacterTemplate(LoadedClassInfo, ReplicatedInitData.RandomSeed, ResolvedData))
	{
		UCGAS_CharacterInitializer::ApplyPawnPresentationAndMovement(OwnerPawn, LoadedClassInfo, ResolvedData, false);
	}
}

void USGAS_NPCComponent::OnRep_PawnInitData()
{
	CachedPersona.bValid = false;

	if (PawnInitLoadHandle.IsValid())
	{
		PawnInitLoadHandle->CancelHandle();
		PawnInitLoadHandle.Reset();
	}

	if (ReplicatedInitData.ClassInfo.IsNull()) return;

	// 若资产已驻留内存（如热缓存或单元测试），直接同步应用；否则客户端走异步流式加载避免大批量入视野卡顿
	if (UCGAS_CharacterClassInfo* LoadedClassInfo = ReplicatedInitData.ClassInfo.Get())
	{
		ApplyPawnInitClassInfo(LoadedClassInfo);
		return;
	}

	const TArray<FName> ClientBundles = { FName(TEXT("Client")), FName(TEXT("Sim")) };
	const int32 ExpectedSeed = ReplicatedInitData.RandomSeed;
	const TSoftObjectPtr<UCGAS_CharacterClassInfo> ExpectedClassInfo = ReplicatedInitData.ClassInfo;
	TWeakObjectPtr<USGAS_NPCComponent> WeakThis(this);

	PawnInitLoadHandle = FCGAS_CharacterAssetLoader::LoadClassInfoAsync(
		ReplicatedInitData.ClassInfo,
		ClientBundles,
		[WeakThis, ExpectedClassInfo, ExpectedSeed](UCGAS_CharacterClassInfo* LoadedInfo)
		{
			USGAS_NPCComponent* StrongThis = WeakThis.Get();
			if (!StrongThis || !IsValid(StrongThis) || !LoadedInfo) return;
			if (StrongThis->ReplicatedInitData.ClassInfo != ExpectedClassInfo ||
				StrongThis->ReplicatedInitData.RandomSeed != ExpectedSeed)
			{
				return;
			}
			StrongThis->CachedPersona.bValid = false;
			StrongThis->ApplyPawnInitClassInfo(LoadedInfo);
		});
}

const USGAS_NPCComponent::FSGAS_CachedPersonaData& USGAS_NPCComponent::GetOrResolvePersonaCache() const
{
	if (CachedPersona.bValid &&
		CachedPersona.SourceClassInfo == ReplicatedInitData.ClassInfo &&
		CachedPersona.SourceSeed == ReplicatedInitData.RandomSeed)
	{
		return CachedPersona;
	}

	CachedPersona = FSGAS_CachedPersonaData();
	CachedPersona.SourceClassInfo = ReplicatedInitData.ClassInfo;
	CachedPersona.SourceSeed = ReplicatedInitData.RandomSeed;

	if (!ReplicatedInitData.ClassInfo.IsNull())
	{
		const UCGAS_CharacterClassInfo* LoadedClassInfo = ReplicatedInitData.ClassInfo.Get();
		if (!LoadedClassInfo) LoadedClassInfo = ReplicatedInitData.ClassInfo.LoadSynchronous();
		if (LoadedClassInfo)
		{
			FCGAS_ResolvedCharacterData ResolvedData;
			if (UCGAS_CharacterInitializer::EvaluateCharacterTemplate(LoadedClassInfo, ReplicatedInitData.RandomSeed, ResolvedData))
			{
				CachedPersona.DisplayName = ResolvedData.ResolvedDisplayName;
				CachedPersona.Age = ResolvedData.ResolvedAge;
				CachedPersona.HeightCm = ResolvedData.ResolvedHeightCm;
				CachedPersona.WeightKg = ResolvedData.ResolvedWeightKg;
				CachedPersona.PersonalityTags = ResolvedData.ResolvedPersonalityTags;
			}
		}
	}

	CachedPersona.bValid = true;
	return CachedPersona;
}

FText USGAS_NPCComponent::GetResolvedCharacterName() const
{
	return GetOrResolvePersonaCache().DisplayName;
}

int32 USGAS_NPCComponent::GetResolvedAge() const
{
	return GetOrResolvePersonaCache().Age;
}

float USGAS_NPCComponent::GetResolvedHeightCm() const
{
	return GetOrResolvePersonaCache().HeightCm;
}

float USGAS_NPCComponent::GetResolvedWeightKg() const
{
	return GetOrResolvePersonaCache().WeightKg;
}

FGameplayTagContainer USGAS_NPCComponent::GetResolvedPersonalityTags() const
{
	return GetOrResolvePersonaCache().PersonalityTags;
}

float USGAS_NPCComponent::GetStatNormalized(ESGAS_Stat Stat) const
{
	const uint8 Raw = RuntimeStats.GetStat(Stat);
	const uint8 Max = ResolveMaxValue(Stat);
	if (Max == 0) return 0.f;
	return static_cast<float>(Raw) / static_cast<float>(Max);
}

uint8 USGAS_NPCComponent::ResolveMaxValue(FSGAS_StatId StatId) const
{
	const ESGAS_Stat Stat = StatId.ToLegacyEnum();
	if (Stat != ESGAS_Stat::MAX_STATS) return ResolveMaxValue(Stat);
	return StatRegistry ? StatRegistry->GetMaxValueById(StatId) : static_cast<uint8>(255);
}

uint8 USGAS_NPCComponent::ResolveSlotForStatId(const FSGAS_StatId& StatId) const
{
	if (!StatId.IsValid()) return static_cast<uint8>(INDEX_NONE);
	const ESGAS_Stat Legacy = StatId.ToLegacyEnum();
	if (Legacy != ESGAS_Stat::MAX_STATS) return static_cast<uint8>(Legacy);
	uint8 SlotIndex = static_cast<uint8>(INDEX_NONE);
	if (StatRegistry && StatRegistry->TryGetSlotIndex(StatId, SlotIndex) && SlotIndex < FSGAS_RuntimeStats::NumStats)
	{
		return SlotIndex;
	}
	return static_cast<uint8>(INDEX_NONE);
}

uint8 USGAS_NPCComponent::GetStat(FSGAS_StatId StatId) const
{
	const uint8 SlotIndex = ResolveSlotForStatId(StatId);
	return SlotIndex < FSGAS_RuntimeStats::NumStats ? RuntimeStats.Stats[SlotIndex] : 0;
}

float USGAS_NPCComponent::GetStatNormalized(FSGAS_StatId StatId) const
{
	const uint8 MaxVal = ResolveMaxValue(StatId);
	if (MaxVal == 0) return 0.f;
	return static_cast<float>(GetStat(StatId)) / static_cast<float>(MaxVal);
}

void USGAS_NPCComponent::SettlePendingDecayBeforeExternalChange()
{
	if (bIsBatchUpdating || GetOwnerRole() != ROLE_Authority) return;

	double CurrentSimTime = LastSimTime;
	if (const UWorld* World = GetWorld())
	{
		if (const USGAS_SimulationSubsystem* Sub = World->GetSubsystem<USGAS_SimulationSubsystem>())
		{
			CurrentSimTime = Sub->GetCurrentSimTime();
		}
	}
	if (LastSimTime < 0.0)
	{
		if (CurrentSimTime >= 0.0) LastSimTime = CurrentSimTime;
	}
	else if (CurrentSimTime > LastSimTime)
	{
		AdvanceSimulation(CurrentSimTime);
	}
}

void USGAS_NPCComponent::BroadcastAttributeChanged(const FGameplayTag& StatTag, float NewValue)
{
	if (!StatTag.IsValid()) return;
	AttributeChangedNative.Broadcast(StatTag, NewValue);
	if (StatTag == CGAS_Tags::Sim::Stat::Health)
	{
		AttributeChangedNative.Broadcast(CGAS_Tags::Attribute::Vital::Health, NewValue);
	}
	else if (StatTag == CGAS_Tags::Sim::Stat::Energy)
	{
		AttributeChangedNative.Broadcast(CGAS_Tags::Attribute::Resource::Stamina, NewValue);
	}
}

void USGAS_NPCComponent::UpdateSingleStatAnchor(uint8 SlotIndex, double CurrentSimTime)
{
	if (SlotIndex >= FSGAS_RuntimeStats::NumStats) return;

	FSGAS_StatAnchor& Anchor = StatAnchors[SlotIndex];
	Anchor.MinValue = 0;

	const FSGAS_StatConfig* Cfg = StatRegistry ? StatRegistry->GetConfigBySlot(SlotIndex) : nullptr;
	const uint8 MaxVal = Cfg
		? Cfg->MaxValue
		: (SlotIndex < FSGAS_RuntimeStats::NumLegacyStats ? ResolveMaxValue(static_cast<ESGAS_Stat>(SlotIndex)) : static_cast<uint8>(255));
	Anchor.MaxValue = MaxVal;

	const float Acc = FMath::IsFinite(DecayAccumulator[SlotIndex]) ? DecayAccumulator[SlotIndex] : 0.0f;
	Anchor.BaseValue = FMath::Clamp(
		static_cast<float>(RuntimeStats.Stats[SlotIndex]) + Acc,
		0.0f,
		static_cast<float>(MaxVal));
	Anchor.AnchorSimTime = CurrentSimTime >= 0.0 ? CurrentSimTime : 0.0;

	float Rate = 0.0f;
	if (Cfg && FMath::IsFinite(Cfg->DecayPerMinute) && Cfg->DecayPerMinute != 0.0f)
	{
		Rate = Cfg->DecayPerMinute;
		if (Cfg->StatId.IsValid())
		{
			Rate *= ComputeRateMultiplier(Cfg->StatId);
		}
		else if (SlotIndex < FSGAS_RuntimeStats::NumLegacyStats)
		{
			Rate *= ComputeRateMultiplier(static_cast<ESGAS_Stat>(SlotIndex));
		}
	}
	else if (SlotIndex < FSGAS_RuntimeStats::NumLegacyStats && StatRegistry)
	{
		const ESGAS_Stat Stat = static_cast<ESGAS_Stat>(SlotIndex);
		const float LegacyRate = StatRegistry->GetConfig(Stat).DecayPerMinute;
		if (FMath::IsFinite(LegacyRate) && LegacyRate != 0.0f)
		{
			Rate = LegacyRate * ComputeRateMultiplier(Stat);
		}
	}
	Anchor.RatePerMinute = FMath::IsFinite(Rate) ? Rate : 0.0f;
}

void USGAS_NPCComponent::CommitSlotStatChange(uint8 SlotIndex, uint8 NewValue, bool bResetAccumulator)
{
	if (GetOwnerRole() != ROLE_Authority) return;
	if (SlotIndex >= FSGAS_RuntimeStats::NumStats) return;

	FSGAS_StatId StatId;
	uint8 MaxVal = 255;
	if (SlotIndex < FSGAS_RuntimeStats::NumLegacyStats)
	{
		const ESGAS_Stat LegacyStat = static_cast<ESGAS_Stat>(SlotIndex);
		StatId = FSGAS_StatId::FromLegacyEnum(LegacyStat);
		MaxVal = ResolveMaxValue(LegacyStat);
	}
	else if (StatRegistry)
	{
		if (const FSGAS_StatConfig* Cfg = StatRegistry->GetConfigBySlot(SlotIndex))
		{
			StatId = Cfg->StatId;
			MaxVal = Cfg->MaxValue;
		}
	}

	const uint8 Clamped = static_cast<uint8>(FMath::Clamp<int32>(NewValue, 0, MaxVal));
	if (bResetAccumulator) DecayAccumulator[SlotIndex] = 0.0f;

	const uint8 OldValue = RuntimeStats.Stats[SlotIndex];
	if (OldValue != Clamped)
	{
		RuntimeStats.Stats[SlotIndex] = Clamped;

		// Mark the whole 32-byte struct dirty — client computes diffs in OnRep_RuntimeStats.
		MARK_PROPERTY_DIRTY_FROM_NAME(USGAS_NPCComponent, RuntimeStats, this);

		if (SlotIndex < FSGAS_RuntimeStats::NumLegacyStats)
		{
			const ESGAS_Stat LegacyStat = static_cast<ESGAS_Stat>(SlotIndex);
			OnStatChanged.Broadcast(LegacyStat, OldValue, Clamped);
			OnStatChangedNative.Broadcast(LegacyStat, OldValue, Clamped);
		}
		if (StatId.IsValid())
		{
			OnSimStatChanged.Broadcast(StatId, Clamped);
			OnSimStatChangedNative.Broadcast(StatId, Clamped);
			BroadcastAttributeChanged(StatId.Tag, static_cast<float>(Clamped));
		}

		EvaluateThresholdsForSlot(SlotIndex);
	}

	if (!bIsBatchUpdating)
	{
		double CurrentSimTime = LastSimTime;
		USGAS_SimulationSubsystem* Sub = nullptr;
		if (UWorld* World = GetWorld())
		{
			Sub = World->GetSubsystem<USGAS_SimulationSubsystem>();
			if (Sub) CurrentSimTime = Sub->GetCurrentSimTime();
		}

		const double SafeTime = CurrentSimTime >= 0.0 ? CurrentSimTime : 0.0;
		UpdateSingleStatAnchor(SlotIndex, SafeTime);
		SyncExtrapolatedStatsInternal(SafeTime, /*bForceSync=*/false);

		if (Sub) Sub->ScheduleThresholdEvent(this);
		UpdateDebugStats();
	}
}

void USGAS_NPCComponent::SetStat(ESGAS_Stat Stat, uint8 NewValue)
{
	if (GetOwnerRole() != ROLE_Authority) return;
	const uint8 SlotIndex = static_cast<uint8>(Stat);
	if (SlotIndex >= FSGAS_RuntimeStats::NumLegacyStats) return;

	SettlePendingDecayBeforeExternalChange();
	CommitSlotStatChange(SlotIndex, NewValue, /*bResetAccumulator=*/true);
}

void USGAS_NPCComponent::SetStat(FSGAS_StatId StatId, uint8 NewValue)
{
	if (GetOwnerRole() != ROLE_Authority) return;
	const uint8 SlotIndex = ResolveSlotForStatId(StatId);
	if (SlotIndex >= FSGAS_RuntimeStats::NumStats) return;

	SettlePendingDecayBeforeExternalChange();
	CommitSlotStatChange(SlotIndex, NewValue, /*bResetAccumulator=*/true);
}

uint8 USGAS_NPCComponent::AddStat(ESGAS_Stat Stat, int32 Delta)
{
	const uint8 SlotIndex = static_cast<uint8>(Stat);
	if (SlotIndex >= FSGAS_RuntimeStats::NumLegacyStats) return 0;
	if (GetOwnerRole() != ROLE_Authority) return RuntimeStats.Stats[SlotIndex];

	SettlePendingDecayBeforeExternalChange();

	const uint8 Old = RuntimeStats.Stats[SlotIndex];
	const uint8 Max = ResolveMaxValue(Stat);
	const int64 NewSigned = FMath::Clamp<int64>(static_cast<int64>(Old) + static_cast<int64>(Delta), 0, static_cast<int64>(Max));
	const uint8 NewValue = static_cast<uint8>(NewSigned);
	const bool bHitBoundary = (NewValue == 0 && Delta < 0) || (NewValue == Max && Delta > 0);

	CommitSlotStatChange(SlotIndex, NewValue, bHitBoundary);
	return NewValue;
}

uint8 USGAS_NPCComponent::AddStat(FSGAS_StatId StatId, int32 Delta)
{
	const uint8 SlotIndex = ResolveSlotForStatId(StatId);
	if (SlotIndex >= FSGAS_RuntimeStats::NumStats) return 0;
	if (GetOwnerRole() != ROLE_Authority) return RuntimeStats.Stats[SlotIndex];

	SettlePendingDecayBeforeExternalChange();

	const uint8 Old = RuntimeStats.Stats[SlotIndex];
	const uint8 Max = ResolveMaxValue(StatId);
	const int64 NewSigned = FMath::Clamp<int64>(static_cast<int64>(Old) + static_cast<int64>(Delta), 0, static_cast<int64>(Max));
	const uint8 NewValue = static_cast<uint8>(NewSigned);
	const bool bHitBoundary = (NewValue == 0 && Delta < 0) || (NewValue == Max && Delta > 0);

	CommitSlotStatChange(SlotIndex, NewValue, bHitBoundary);
	return NewValue;
}

uint8 USGAS_NPCComponent::ApplySimImpulse(FSGAS_StatId StatId, int32 Delta, const FSGAS_TagSource& Source)
{
	const uint8 SlotIndex = ResolveSlotForStatId(StatId);
	if (SlotIndex >= FSGAS_RuntimeStats::NumStats) return 0;
	if (GetOwnerRole() != ROLE_Authority) return RuntimeStats.Stats[SlotIndex];

	SettlePendingDecayBeforeExternalChange();

	const uint8 OldValue = RuntimeStats.Stats[SlotIndex];
	const uint8 Max = ResolveMaxValue(StatId);
	const int64 NewSigned = FMath::Clamp<int64>(static_cast<int64>(OldValue) + static_cast<int64>(Delta), 0, static_cast<int64>(Max));
	const uint8 NewValue = static_cast<uint8>(NewSigned);
	const bool bHitBoundary = (NewValue == 0 && Delta < 0) || (NewValue == Max && Delta > 0);

	CommitSlotStatChange(SlotIndex, NewValue, bHitBoundary);

	const FGameplayTag StatTag = StatId.GetTag();
	const FName EffectiveSource = Source.NameSource.IsNone() ? FSGAS_TagSource::DefaultSource.NameSource : Source.NameSource;
	OnSimImpulseApplied.Broadcast(StatTag, Delta, NewValue, EffectiveSource);
	OnSimImpulseAppliedNative.Broadcast(StatTag, Delta, NewValue, EffectiveSource);

	return NewValue;
}

uint8 USGAS_NPCComponent::ApplySimImpulseByTag(FGameplayTag StatTag, int32 Delta, FName SourceName)
{
	const FSGAS_StatId StatId(StatTag);
	const FSGAS_TagSource Source(SourceName != NAME_None ? SourceName : FName(TEXT("Impulse")));
	return ApplySimImpulse(StatId, Delta, Source);
}

uint8 USGAS_NPCComponent::ApplySimImpulseByEnum(ESGAS_Stat Stat, int32 Delta, FName SourceName)
{
	const FSGAS_StatId StatId = FSGAS_StatId::FromLegacyEnum(Stat);
	const FSGAS_TagSource Source(SourceName != NAME_None ? SourceName : FName(TEXT("Impulse")));
	return ApplySimImpulse(StatId, Delta, Source);
}

float USGAS_NPCComponent::ComputeRateMultiplier(FSGAS_StatId StatId) const
{
	const FCGAS_FeatureConfig& ActiveConfig = UCGAS_DeveloperSettings::GetActiveConfig();
	if (!ActiveConfig.bEnableSimGASSimulation) return 0.0f;

	const float GlobalScale = FMath::IsFinite(ActiveConfig.GlobalSimDecayRateScale)
		? FMath::Max(0.0f, ActiveConfig.GlobalSimDecayRateScale)
		: 1.0f;
	float Multiplier = GlobalScale;

	if (!CompiledRules || CompiledRules->FlattenedRateModifierRules.IsEmpty()) return Multiplier;

	const TArray<int32>* IndexedRules = nullptr;
	const uint8 SlotIndex = ResolveSlotForStatId(StatId);
	if (SlotIndex < FSGAS_RuntimeStats::NumStats)
	{
		IndexedRules = CompiledRules->SlotToRateRuleIndices.Find(SlotIndex);
	}
	if (!IndexedRules && StatId.IsValid())
	{
		IndexedRules = CompiledRules->StatIdToRateRuleIndices.Find(StatId);
	}
	if (!IndexedRules || IndexedRules->IsEmpty()) return Multiplier;

	const UWorld* World = GetWorld();
	const USGAS_SimulationSubsystem* Subsystem = World ? World->GetSubsystem<USGAS_SimulationSubsystem>() : nullptr;

	for (int32 RuleIdx : *IndexedRules)
	{
		if (!CompiledRules->FlattenedRateModifierRules.IsValidIndex(RuleIdx)) continue;
		const FSGAS_RateModifierRule& Rule = CompiledRules->FlattenedRateModifierRules[RuleIdx];

		// 统一空 ConditionTag 语义为“无条件恒生效”；有效标签走 O(1) 层级父标签匹配
		if (Rule.ConditionTag.IsValid() && !HasTag(Rule.ConditionTag)) continue;

		float Factor = FMath::IsFinite(Rule.RateMultiplier) ? FMath::Max(0.0f, Rule.RateMultiplier) : 1.0f;
		if (Rule.GlobalFactorTag.IsValid() && Subsystem)
		{
			const float GlobalFactor = Subsystem->GetGlobalFactor(Rule.GlobalFactorTag, 1.0f);
			Factor *= FMath::IsFinite(GlobalFactor) ? FMath::Max(0.0f, GlobalFactor) : 1.0f;
		}
		Multiplier *= Factor;
	}

	return FMath::IsFinite(Multiplier) ? FMath::Max(0.0f, Multiplier) : 0.0f;
}

float USGAS_NPCComponent::ComputeRateMultiplierByEnum(ESGAS_Stat Stat) const
{
	return ComputeRateMultiplier(FSGAS_StatId::FromLegacyEnum(Stat));
}

float USGAS_NPCComponent::ComputeRateMultiplier(ESGAS_Stat Stat) const
{
	return ComputeRateMultiplier(FSGAS_StatId::FromLegacyEnum(Stat));
}

void USGAS_NPCComponent::InitializeFromRegistry()
{
	if (GetOwnerRole() != ROLE_Authority) return;

	if (!StatRegistry)
	{
		UE_LOG(LogSimGAS, Verbose,
			TEXT("[SGAS] %s InitializeFromRegistry: StatRegistry is NULL — skipping"),
			*GetNameSafe(GetOwner()));
		return;
	}

	UE_LOG(LogSimGAS, Verbose,
		TEXT("[SGAS] %s InitializeFromRegistry: IdStatConfigs=%d, StatConfigs=%d"),
		*GetNameSafe(GetOwner()), StatRegistry->IdStatConfigs.Num(), StatRegistry->StatConfigs.Num());

	{
		FScopedBatchUpdate BatchUpdate(bIsBatchUpdating);

		// 按 0..31 确定性物理槽位初始化全部已配置属性（统一清余量、钳制 MaxValue 并广播）
		for (uint8 SlotIndex = 0; SlotIndex < FSGAS_RuntimeStats::NumStats; ++SlotIndex)
		{
			const FSGAS_StatConfig* Cfg = StatRegistry->GetConfigBySlot(SlotIndex);
			if (!Cfg) continue;

			UE_LOG(LogSimGAS, Verbose, TEXT("[SGAS]   -> Slot=%d DefaultValue=%d (Max=%d)"),
				static_cast<int32>(SlotIndex), Cfg->DefaultValue, Cfg->MaxValue);
			CommitSlotStatChange(SlotIndex, Cfg->DefaultValue, /*bResetAccumulator=*/true);
		}

		EvaluateAllThresholds();
	}

	if (!bIsBatchUpdating)
	{
		double CurrentSimTime = LastSimTime >= 0.0 ? LastSimTime : 0.0;
		if (const UWorld* World = GetWorld())
		{
			if (const USGAS_SimulationSubsystem* Sub = World->GetSubsystem<USGAS_SimulationSubsystem>())
			{
				CurrentSimTime = Sub->GetCurrentSimTime();
			}
		}
		RefreshAllAnchors(CurrentSimTime);
		if (UWorld* World = GetWorld())
		{
			if (USGAS_SimulationSubsystem* Sub = World->GetSubsystem<USGAS_SimulationSubsystem>())
			{
				Sub->ScheduleThresholdEvent(this);
			}
		}

		UpdateDebugStats();
	}

	UE_LOG(LogSimGAS, Verbose,
		TEXT("[SGAS] %s InitializeFromRegistry done. Hunger=%d, Mood=%d"),
		*GetNameSafe(GetOwner()), RuntimeStats.GetStat(ESGAS_Stat::Hunger),
		RuntimeStats.GetStat(ESGAS_Stat::Mood));
}

uint8 USGAS_NPCComponent::ResolveMaxValue(ESGAS_Stat Stat) const
{
	return StatRegistry ? StatRegistry->GetMaxValue(Stat) : static_cast<uint8>(255);
}

void USGAS_NPCComponent::ApplyStatChange(ESGAS_Stat Stat, uint8 NewValue)
{
	if (GetOwnerRole() != ROLE_Authority) return;
	const uint8 SlotIndex = static_cast<uint8>(Stat);
	if (SlotIndex >= FSGAS_RuntimeStats::NumLegacyStats) return;
	CommitSlotStatChange(SlotIndex, NewValue, /*bResetAccumulator=*/false);
}

void USGAS_NPCComponent::ApplyDecay(float DeltaSeconds)
{
	if (GetOwnerRole() != ROLE_Authority) return;
	if (!UCGAS_DeveloperSettings::GetActiveConfig().bEnableSimGASSimulation) return;
	if (!bAutoSimulate || bIsPromotedToFullGAS || !StatRegistry) return;
	if (!FMath::IsFinite(DeltaSeconds) || DeltaSeconds <= 0.f) return;

	// 按物理槽位 0..31 确定性顺序推进衰减（避免 TMap 迭代序依赖与重复双循环）
	for (uint8 SlotIndex = 0; SlotIndex < FSGAS_RuntimeStats::NumStats; ++SlotIndex)
	{
		const FSGAS_StatConfig* Cfg = StatRegistry->GetConfigBySlot(SlotIndex);
		if (!Cfg || !FMath::IsFinite(Cfg->DecayPerMinute) || Cfg->DecayPerMinute == 0.f) continue;

		FSGAS_StatId StatId = Cfg->StatId;
		if (!StatId.IsValid() && SlotIndex < FSGAS_RuntimeStats::NumLegacyStats)
		{
			StatId = FSGAS_StatId::FromLegacyEnum(static_cast<ESGAS_Stat>(SlotIndex));
		}

		const float RateMultiplier = ComputeRateMultiplier(StatId);
		const float Rate = Cfg->DecayPerMinute * RateMultiplier;
		if (!FMath::IsFinite(Rate) || Rate == 0.f) continue;

		if (!FMath::IsFinite(DecayAccumulator[SlotIndex])) DecayAccumulator[SlotIndex] = 0.f;
		DecayAccumulator[SlotIndex] += (Rate / 60.f) * DeltaSeconds;
		if (!FMath::IsFinite(DecayAccumulator[SlotIndex]))
		{
			DecayAccumulator[SlotIndex] = 0.f;
			continue;
		}

		if (DecayAccumulator[SlotIndex] >= 1.f || DecayAccumulator[SlotIndex] <= -1.f)
		{
			const int32 Step = FMath::TruncToInt(DecayAccumulator[SlotIndex]);
			DecayAccumulator[SlotIndex] -= static_cast<float>(Step);

			const uint8 OldVal = RuntimeStats.Stats[SlotIndex];
			const uint8 MaxVal = Cfg->MaxValue;
			const int64 NewSigned = FMath::Clamp<int64>(
				static_cast<int64>(OldVal) + static_cast<int64>(Step), 0, static_cast<int64>(MaxVal));
			const uint8 NewVal = static_cast<uint8>(NewSigned);
			const bool bHitBoundary = (NewVal == 0 && Step < 0) || (NewVal == MaxVal && Step > 0);

			CommitSlotStatChange(SlotIndex, NewVal, bHitBoundary);
		}
	}
}

void USGAS_NPCComponent::AdvanceSimulation(double CurrentSimTime)
{
	if (GetOwnerRole() != ROLE_Authority) return;
	if (!UCGAS_DeveloperSettings::GetActiveConfig().bEnableSimGASSimulation) return;
	if (!bAutoSimulate || bIsPromotedToFullGAS || !StatRegistry) return;
	if (!FMath::IsFinite(CurrentSimTime)) return;

	if (LastSimTime < 0.0)
	{
		LastSimTime = CurrentSimTime;
		if (bThresholdEvaluationDirty || HasPendingThresholdMismatch()) EvaluateAllThresholds();
		RefreshAllAnchors(CurrentSimTime);
		return;
	}

	const double ElapsedSeconds = CurrentSimTime - LastSimTime;
	if (ElapsedSeconds < 0.0)
	{
		// 防御时钟回退导致组件永久冻结：对齐新时钟、清空旧余量并安全补评
		ResetSimulationClock(CurrentSimTime);
		if (bThresholdEvaluationDirty || HasPendingThresholdMismatch()) EvaluateAllThresholds();
		return;
	}

	if (ElapsedSeconds == 0.0)
	{
		// 即使未产生时间推进，若存在脏规则或未评估状态仍安全补评，彻底消除 ProcessScheduledEvents 无进展死循环
		if (bThresholdEvaluationDirty || HasPendingThresholdMismatch())
		{
			EvaluateAllThresholds();
			RefreshAllAnchors(CurrentSimTime);
		}
		return;
	}

	LastSimTime = CurrentSimTime;
	{
		FScopedBatchUpdate BatchUpdate(bIsBatchUpdating);
		ApplyDecay(static_cast<float>(ElapsedSeconds));
		if (bThresholdEvaluationDirty) EvaluateAllThresholds();
	}
	RefreshAllAnchors(CurrentSimTime);
	UpdateDebugStats();
}

void USGAS_NPCComponent::ResetSimulationClock(double NewSimTime)
{
	const double SafeTime = FMath::IsFinite(NewSimTime) ? NewSimTime : 0.0;
	LastSimTime = SafeTime;
	FMemory::Memzero(DecayAccumulator, sizeof(DecayAccumulator));
	InvalidateScheduledEvents();
	if (GetOwnerRole() == ROLE_Authority)
	{
		RefreshAllAnchors(SafeTime);
		SyncExtrapolatedStatsInternal(SafeTime, /*bForceSync=*/true);
	}
}

void USGAS_NPCComponent::SetReplicatedSimTimeScale(float InTimeScale)
{
	if (GetOwnerRole() != ROLE_Authority) return;
	const float SafeScale = FMath::IsFinite(InTimeScale) ? FMath::Max(0.0f, InTimeScale) : 1.0f;
	if (FMath::IsNearlyEqual(ReplicatedSimTimeScale, SafeScale, 0.001f)) return;
	ReplicatedSimTimeScale = SafeScale;
	MARK_PROPERTY_DIRTY_FROM_NAME(USGAS_NPCComponent, ReplicatedSimTimeScale, this);
}

void USGAS_NPCComponent::OnRep_SimTimeScale()
{
	if (GetOwnerRole() == ROLE_Authority) return;
	if (const UWorld* World = GetWorld())
	{
		if (USGAS_SimulationSubsystem* Sub = World->GetSubsystem<USGAS_SimulationSubsystem>())
		{
			Sub->SyncClientClockState(/*ServerSimTime=*/-1.0, ReplicatedSimTimeScale);
		}
	}
}

void USGAS_NPCComponent::OnRep_RuntimeStats(const FSGAS_RuntimeStats& OldRuntimeStats)
{
	BroadcastStatDiffs(OldRuntimeStats);

	// 客户端禁止用本地 0 衰减覆写服务端权威 ExtrapolatedStats 锚点；仅更新无活跃外推速率的静态槽位
	for (uint8 i = 0; i < FSGAS_RuntimeStats::NumStats; ++i)
	{
		if (StatAnchors[i].RatePerMinute == 0.0f)
		{
			StatAnchors[i].BaseValue = static_cast<float>(RuntimeStats.Stats[i]);
			const FSGAS_StatConfig* Cfg = StatRegistry ? StatRegistry->GetConfigBySlot(i) : nullptr;
			StatAnchors[i].MaxValue = Cfg
				? Cfg->MaxValue
				: (i < FSGAS_RuntimeStats::NumLegacyStats ? ResolveMaxValue(static_cast<ESGAS_Stat>(i)) : static_cast<uint8>(255));
		}
	}
}

void USGAS_NPCComponent::BroadcastStatDiffs(const FSGAS_RuntimeStats& OldStats)
{
	for (uint8 i = 0; i < FSGAS_RuntimeStats::NumStats; ++i)
	{
		const uint8 OldByte = OldStats.Stats[i];
		const uint8 NewByte = RuntimeStats.Stats[i];
		if (OldByte == NewByte) continue;

		if (i < FSGAS_RuntimeStats::NumLegacyStats)
		{
			const ESGAS_Stat Stat = static_cast<ESGAS_Stat>(i);
			OnStatChanged.Broadcast(Stat, OldByte, NewByte);
			OnStatChangedNative.Broadcast(Stat, OldByte, NewByte);
			const FSGAS_StatId StatId = FSGAS_StatId::FromLegacyEnum(Stat);
			OnSimStatChanged.Broadcast(StatId, NewByte);
			OnSimStatChangedNative.Broadcast(StatId, NewByte);
			BroadcastAttributeChanged(StatId.GetTag(), static_cast<float>(NewByte));
		}
		else if (StatRegistry)
		{
			if (const FSGAS_StatConfig* Cfg = StatRegistry->GetConfigBySlot(i))
			{
				OnSimStatChanged.Broadcast(Cfg->StatId, NewByte);
				OnSimStatChangedNative.Broadcast(Cfg->StatId, NewByte);
				BroadcastAttributeChanged(Cfg->StatId.Tag, static_cast<float>(NewByte));
			}
		}
	}
}

void USGAS_NPCComponent::RestoreState(const FSGAS_RuntimeStats& NewStats, const FSGAS_TagMask& NewTagMask)
{
	if (GetOwnerRole() != ROLE_Authority) return;

	const FSGAS_RuntimeStats OldStats = RuntimeStats;
	const FSGAS_TagMask OldMask = TagMask;

	// 1. 清零历史亚整数余量并对齐 LastSimTime 至当前子系统 SimTime，避免读档后下一帧扣减历史陈旧衰减
	FMemory::Memzero(DecayAccumulator, sizeof(DecayAccumulator));
	double CurrentSimTime = LastSimTime >= 0.0 ? LastSimTime : 0.0;
	USGAS_SimulationSubsystem* Sub = nullptr;
	if (UWorld* World = GetWorld())
	{
		Sub = World->GetSubsystem<USGAS_SimulationSubsystem>();
		if (Sub) CurrentSimTime = Sub->GetCurrentSimTime();
	}
	LastSimTime = CurrentSimTime;

	// 2. 写入新数值（暂不广播，待全部状态恢复一致后再统一原子广播）
	const bool bStatsChanged = (RuntimeStats != NewStats);
	if (bStatsChanged)
	{
		RuntimeStats = NewStats;
		MARK_PROPERTY_DIRTY_FROM_NAME(USGAS_NPCComponent, RuntimeStats, this);
	}

	// 3. 恢复 TagMask、重构 TagSourceMap 与迟滞 RuleStates
	{
		TGuardValue<bool> RestoreGuard(bIsRestoringState, true);
		TagMask = NewTagMask;
		TagSourceMap.Reset();

		if (TagRegistry)
		{
			if (!CompiledRules && ThresholdRuleSets.Num() > 0) BuildThresholdIndex();
			static const FSGAS_TagSource SaveGameSource(SGAS_NPCCompPriv::SaveGameSourceName);
			for (uint8 BitIndex = 0; BitIndex < FSGAS_TagMask::MaxBits; ++BitIndex)
			{
				if (!TagMask.Test(BitIndex)) continue;
				const FGameplayTag Tag = TagRegistry->GetTagByBit(BitIndex);
				if (!Tag.IsValid()) continue;

				if (CompiledRules && CompiledRules->TagToRuleIndices.Contains(Tag))
				{
					// 先清除位图中的规则托管位，交由下方 EvaluateAllThresholds 通过 AddSimTag 规范重建
					TagMask.Clear(BitIndex);
					continue;
				}
				TagSourceMap.FindOrAdd(Tag).AddSource(SaveGameSource);
			}
		}

		FScopedBatchUpdate BatchUpdate(bIsBatchUpdating);
		if (!CompiledRules && ThresholdRuleSets.Num() > 0) BuildThresholdIndex();
		const int32 RuleCount = CompiledRules ? CompiledRules->FlattenedRules.Num() : 0;
		RuleStates.Init(false, RuleCount);

		if (CompiledRules && TagRegistry)
		{
			static const FSGAS_TagSource ThresholdSource(SGAS_NPCCompPriv::ThresholdRulesSourceName);
			for (int32 RuleIdx = 0; RuleIdx < RuleCount; ++RuleIdx)
			{
				const FSGAS_StatThreshold& Rule = CompiledRules->FlattenedRules[RuleIdx];
				const int32 Bit = TagRegistry->GetBitIndex(Rule.TagToApply);
				const bool bWasSavedOn = (Bit >= 0) && NewTagMask.Test(static_cast<uint8>(Bit));
				if (bWasSavedOn && ComputeRuleState(GetStat(Rule.GetResolvedStatId()), Rule, true))
				{
					RuleStates[RuleIdx] = true;
					if (GetSimTagSourceCountFor(Rule.TagToApply, ThresholdSource) == 0)
					{
						AddSimTag(Rule.TagToApply, ThresholdSource);
					}
				}
			}
		}
		EvaluateAllThresholds();
	}

	const bool bTagsChanged = (TagMask != OldMask);
	if (bTagsChanged)
	{
		MARK_PROPERTY_DIRTY_FROM_NAME(USGAS_NPCComponent, TagMask, this);
	}

	// 4. 刷新锚点、强制同步外推并重建事件堆排期
	RefreshAllAnchors(LastSimTime);
	SyncExtrapolatedStatsInternal(LastSimTime, /*bForceSync=*/true);
	InvalidateScheduledEvents();
	if (Sub) Sub->ScheduleThresholdEvent(this);
	UpdateDebugStats();

	// 5. 全部状态原子还原一致后统一派发差分广播
	if (bStatsChanged) BroadcastStatDiffs(OldStats);
	if (bTagsChanged) BroadcastTagDiffs(OldMask);
}

bool USGAS_NPCComponent::HasTagExact(FGameplayTag Tag) const
{
	if (!TagRegistry || !Tag.IsValid()) return false;
	const int32 Bit = TagRegistry->GetBitIndex(Tag);
	return Bit >= 0 && TagMask.Test(static_cast<uint8>(Bit));
}

bool USGAS_NPCComponent::HasTag(FGameplayTag Tag) const
{
	if (!TagRegistry || !Tag.IsValid()) return false;
	const FSGAS_TagMask MatchMask = TagRegistry->GetMaskForTagOrParent(Tag);
	if (!MatchMask.IsEmpty()) return TagMask.HasAny(MatchMask);
	return HasTagExact(Tag);
}

bool USGAS_NPCComponent::AddSimTag(FGameplayTag Tag, const FSGAS_TagSource& Source)
{
	if (GetOwnerRole() != ROLE_Authority) return false;
	if (!TagRegistry || !Tag.IsValid()) return false;

	uint8 Bit = 0;
	if (!TagRegistry->TryGetBitIndex(Tag, Bit))
	{
		if (TagRegistry->GetMappedTagCount() == 0) TagRegistry->RebuildBitMap();
		if (!TagRegistry->TryGetBitIndex(Tag, Bit)) return false;
	}

	// 互斥组检查与冲突处理
	if (const FSGAS_TagBinding* Binding = TagRegistry->FindBinding(Tag))
	{
		if (Binding->ExclusiveGroup != NAME_None)
		{
			const FSGAS_TagMask GroupMask = TagRegistry->GetExclusiveGroupMask(Binding->ExclusiveGroup);
			FSGAS_TagMask ConflictMask = TagMask;
			ConflictMask.Intersect(GroupMask);
			ConflictMask.Clear(Bit);

			if (!ConflictMask.IsEmpty())
			{
				if (ExclusiveGroupPolicy == ESGAS_ExclusiveGroupPolicy::Reject) return false;

				uint64 ConflictBits = ConflictMask.Bits;
				while (ConflictBits != 0)
				{
					const uint8 ConflictBit = static_cast<uint8>(FMath::CountTrailingZeros64(ConflictBits));
					const FGameplayTag ConflictTag = TagRegistry->GetTagByBit(ConflictBit);
					if (ConflictTag.IsValid()) ClearSimTagAllSources(ConflictTag);
					ConflictBits &= ~(uint64(1) << ConflictBit);
				}
			}
		}
	}

	FSGAS_TagSources& Sources = TagSourceMap.FindOrAdd(Tag);
	const int32 NewTotal = Sources.AddSource(Source);
	if (NewTotal == 1)
	{
		ApplyTagBitChange(Bit, true);
		return true;
	}
	return false;
}

bool USGAS_NPCComponent::RemoveSimTag(FGameplayTag Tag, const FSGAS_TagSource& Source)
{
	if (GetOwnerRole() != ROLE_Authority) return false;
	if (!TagRegistry || !Tag.IsValid()) return false;

	uint8 Bit = 0;
	if (!TagRegistry->TryGetBitIndex(Tag, Bit)) return false;

	FSGAS_TagSources* Sources = TagSourceMap.Find(Tag);
	if (!Sources) return false;

	const int32 Remaining = Sources->RemoveSource(Source);
	if (Remaining <= 0)
	{
		TagSourceMap.Remove(Tag);
		ApplyTagBitChange(Bit, false);
		return true;
	}
	return false;
}

int32 USGAS_NPCComponent::GetSimTagSourceCount(FGameplayTag Tag) const
{
	if (const FSGAS_TagSources* Found = TagSourceMap.Find(Tag)) return Found->TotalCount;
	return 0;
}

int32 USGAS_NPCComponent::GetSimTagSourceCountFor(FGameplayTag Tag, const FSGAS_TagSource& Source) const
{
	if (const FSGAS_TagSources* Found = TagSourceMap.Find(Tag))
	{
		if (const int32* Count = Found->SourceCounts.Find(Source)) return *Count;
	}
	return 0;
}

void USGAS_NPCComponent::ClearSimTagAllSources(FGameplayTag Tag)
{
	if (GetOwnerRole() != ROLE_Authority) return;
	if (!TagRegistry || !Tag.IsValid()) return;

	TagSourceMap.Remove(Tag);
	uint8 Bit = 0;
	if (TagRegistry->TryGetBitIndex(Tag, Bit)) ApplyTagBitChange(Bit, false);
}

void USGAS_NPCComponent::RemoveAllTagsFromSource(const FSGAS_TagSource& Source)
{
	if (GetOwnerRole() != ROLE_Authority) return;
	if (!TagRegistry) return;

	TArray<FGameplayTag> TagsToClear;
	for (auto It = TagSourceMap.CreateIterator(); It; ++It)
	{
		FSGAS_TagSources& Sources = It.Value();
		Sources.ClearSource(Source);
		if (Sources.TotalCount <= 0)
		{
			TagsToClear.Add(It.Key());
			It.RemoveCurrent();
		}
	}

	for (const FGameplayTag& Tag : TagsToClear)
	{
		uint8 Bit = 0;
		if (TagRegistry->TryGetBitIndex(Tag, Bit)) ApplyTagBitChange(Bit, false);
	}
}

void USGAS_NPCComponent::AddTag(FGameplayTag Tag)
{
	AddSimTag(Tag, FSGAS_TagSource::DefaultSource);
}

void USGAS_NPCComponent::RemoveTag(FGameplayTag Tag)
{
	RemoveSimTag(Tag, FSGAS_TagSource::DefaultSource);
}

void USGAS_NPCComponent::GetOwnedTagsContainer(FGameplayTagContainer& Out) const
{
	Out.Reset();
	if (!TagRegistry) return;
	for (uint8 BitIndex = 0; BitIndex < FSGAS_TagMask::MaxBits; ++BitIndex)
	{
		if (!TagMask.Test(BitIndex)) continue;
		const FGameplayTag Tag = TagRegistry->GetTagByBit(BitIndex);
		if (Tag.IsValid()) Out.AddTag(Tag);
	}
}

void USGAS_NPCComponent::ApplyTagBitChange(uint8 BitIndex, bool bSet)
{
	if (GetOwnerRole() != ROLE_Authority) return;

	const bool bWasSet = TagMask.Test(BitIndex);
	if (bWasSet == bSet) return;

	// 在变更 Tag 前，先将旧 Tag 速率下的累积衰减结清并推进 LastSimTime
	SettlePendingDecayBeforeExternalChange();

	// 重入防护：若衰减结清过程中已通过阈值规则翻转当前 Tag 位，则直接返回
	if (TagMask.Test(BitIndex) == bSet) return;

	if (bSet) TagMask.Set(BitIndex);
	else TagMask.Clear(BitIndex);

	MARK_PROPERTY_DIRTY_FROM_NAME(USGAS_NPCComponent, TagMask, this);

	if (!bIsRestoringState && TagRegistry)
	{
		const FGameplayTag Tag = TagRegistry->GetTagByBit(BitIndex);
		if (Tag.IsValid())
		{
			OnSimTagChanged.Broadcast(Tag, bSet);
			OnSimTagChangedNative.Broadcast(Tag, bSet);
			OnTagChanged.Broadcast(Tag, bSet);
			OnTagChangedNative.Broadcast(Tag, bSet);
			StateTagChangedNative.Broadcast(Tag, bSet);
		}
	}

	if (!bIsBatchUpdating)
	{
		double CurrentSimTime = LastSimTime;
		USGAS_SimulationSubsystem* Sub = nullptr;
		if (UWorld* World = GetWorld())
		{
			Sub = World->GetSubsystem<USGAS_SimulationSubsystem>();
			if (Sub) CurrentSimTime = Sub->GetCurrentSimTime();
		}
		RefreshAllAnchors(CurrentSimTime >= 0.0 ? CurrentSimTime : 0.0);
		if (Sub) Sub->ScheduleThresholdEvent(this);
	}
}

void USGAS_NPCComponent::OnRep_TagMask(const FSGAS_TagMask& OldTagMask)
{
	// 客户端仅广播标签差分，不再以本地空规则/0 速率覆写服务端权威外推锚点
	BroadcastTagDiffs(OldTagMask);
}

void USGAS_NPCComponent::BroadcastTagDiffs(const FSGAS_TagMask& OldMask)
{
	if (!TagRegistry) return;

	uint64 Diff = TagMask.Bits ^ OldMask.Bits;
	while (Diff != 0)
	{
		const uint8 BitIndex = static_cast<uint8>(FMath::CountTrailingZeros64(Diff));
		const bool bAdded = TagMask.Test(BitIndex);
		const FGameplayTag Tag = TagRegistry->GetTagByBit(BitIndex);
		if (Tag.IsValid())
		{
			OnSimTagChanged.Broadcast(Tag, bAdded);
			OnSimTagChangedNative.Broadcast(Tag, bAdded);
			OnTagChanged.Broadcast(Tag, bAdded);
			OnTagChangedNative.Broadcast(Tag, bAdded);
			StateTagChangedNative.Broadcast(Tag, bAdded);
		}
		Diff &= ~(uint64(1) << BitIndex);
	}
}

void USGAS_NPCComponent::UpdateDebugStats()
{
#if !UE_BUILD_SHIPPING
	DebugStatsDisplay.Reset();
	for (uint8 i = 0; i < FSGAS_RuntimeStats::NumStats; ++i)
	{
		const FSGAS_StatConfig* Cfg = StatRegistry ? StatRegistry->GetConfigBySlot(i) : nullptr;
		if (i >= FSGAS_RuntimeStats::NumLegacyStats && !Cfg) continue;

		const ESGAS_Stat Stat = i < FSGAS_RuntimeStats::NumLegacyStats ? static_cast<ESGAS_Stat>(i) : ESGAS_Stat::MAX_STATS;
		const uint8 Value = RuntimeStats.Stats[i];
		const uint8 Max = Cfg ? Cfg->MaxValue : (Stat != ESGAS_Stat::MAX_STATS ? ResolveMaxValue(Stat) : static_cast<uint8>(255));

		FString StatName;
		if (Cfg && !Cfg->DisplayName.IsEmpty())
		{
			StatName = Cfg->DisplayName.ToString();
		}
		else if (Stat != ESGAS_Stat::MAX_STATS && StatRegistry)
		{
			const FSGAS_StatConfig& LegacyCfg = StatRegistry->GetConfig(Stat);
			StatName = LegacyCfg.DisplayName.IsEmpty() ? FString::Printf(TEXT("Stat_%d"), i) : LegacyCfg.DisplayName.ToString();
		}
		else
		{
			StatName = FString::Printf(TEXT("Stat_%d"), i);
		}

		if (!DebugStatsDisplay.IsEmpty()) DebugStatsDisplay += TEXT("\n");
		DebugStatsDisplay += FString::Printf(TEXT("%s = %d / %d"), *StatName, static_cast<int32>(Value), static_cast<int32>(Max));
	}
#endif
}

void USGAS_NPCComponent::ForceUpdateDebugStats()
{
	UpdateDebugStats();
}

// =============================================================================
// Threshold rule evaluation
// =============================================================================

const TArray<FSGAS_StatThreshold>& USGAS_NPCComponent::GetFlattenedRules() const
{
	static const TArray<FSGAS_StatThreshold> EmptyRules;
	return CompiledRules ? CompiledRules->FlattenedRules : EmptyRules;
}

const TArray<FSGAS_RateModifierRule>& USGAS_NPCComponent::GetFlattenedRateModifierRules() const
{
	static const TArray<FSGAS_RateModifierRule> EmptyRateRules;
	return CompiledRules ? CompiledRules->FlattenedRateModifierRules : EmptyRateRules;
}

void USGAS_NPCComponent::BuildThresholdIndex()
{
	CompiledRules.Reset();
	if (const UWorld* World = GetWorld())
	{
		if (USGAS_SimulationSubsystem* Subsystem = World->GetSubsystem<USGAS_SimulationSubsystem>())
		{
			CompiledRules = Subsystem->GetOrCompileRuleCache(ThresholdRuleSets, StatRegistry.Get());
		}
	}

	if (!CompiledRules)
	{
		CompiledRules = USGAS_SimulationSubsystem::CompileRuleCache(ThresholdRuleSets, StatRegistry.Get());
	}

	const int32 RuleCount = CompiledRules ? CompiledRules->FlattenedRules.Num() : 0;
	RuleStates.Init(false, RuleCount);
	bThresholdEvaluationDirty = (RuleCount > 0);
}

bool USGAS_NPCComponent::ComputeRuleState(uint8 StatValue, const FSGAS_StatThreshold& Rule, bool bCurrentlyOn)
{
	const uint8 Threshold = bCurrentlyOn ? Rule.GetExitThreshold() : Rule.GetEnterThreshold();

	switch (Rule.Comparison)
	{
	case ESGAS_ThresholdComparison::GreaterOrEqual: return StatValue >= Threshold;
	case ESGAS_ThresholdComparison::LessOrEqual:    return StatValue <= Threshold;
	case ESGAS_ThresholdComparison::Greater:        return StatValue > Threshold;
	case ESGAS_ThresholdComparison::Less:           return StatValue < Threshold;
	}
	return false;
}

bool USGAS_NPCComponent::HasPendingThresholdMismatch() const
{
	if (!CompiledRules || CompiledRules->FlattenedRules.IsEmpty()) return false;
	for (int32 RuleIdx = 0; RuleIdx < CompiledRules->FlattenedRules.Num(); ++RuleIdx)
	{
		const FSGAS_StatThreshold& Rule = CompiledRules->FlattenedRules[RuleIdx];
		const uint8 SlotIndex = ResolveSlotForStatId(Rule.GetResolvedStatId());
		if (SlotIndex >= FSGAS_RuntimeStats::NumStats) continue;

		const bool bWasOn = RuleStates.IsValidIndex(RuleIdx) ? RuleStates[RuleIdx] : false;
		if (ComputeRuleState(RuntimeStats.Stats[SlotIndex], Rule, bWasOn) != bWasOn) return true;
	}
	return false;
}

void USGAS_NPCComponent::EvaluateThresholdsForSlot(uint8 SlotIndex)
{
	if (GetOwnerRole() != ROLE_Authority) return;
	if (!CompiledRules || CompiledRules->FlattenedRules.IsEmpty()) return;
	if (SlotIndex >= FSGAS_RuntimeStats::NumStats)
	{
		UE_LOG(LogSimGAS, Warning, TEXT("[SGAS] EvaluateThresholdsForSlot: SlotIndex %d is out of range (NumStats: %d)."),
			SlotIndex, FSGAS_RuntimeStats::NumStats);
		return;
	}

	TArray<int32> MatchedIndices;
	if (const TArray<int32>* Ptr = CompiledRules->SlotToRuleIndices.Find(SlotIndex))
	{
		MatchedIndices.Append(*Ptr);
	}
	if (SlotIndex < FSGAS_RuntimeStats::NumLegacyStats)
	{
		const ESGAS_Stat Stat = static_cast<ESGAS_Stat>(SlotIndex);
		if (const TArray<int32>* Ptr = CompiledRules->StatToRuleIndices.Find(Stat))
		{
			for (int32 Idx : *Ptr) MatchedIndices.AddUnique(Idx);
		}
	}
	else if (StatRegistry)
	{
		if (const FSGAS_StatConfig* Cfg = StatRegistry->GetConfigBySlot(SlotIndex))
		{
			if (const TArray<int32>* Ptr = CompiledRules->StatIdToRuleIndices.Find(Cfg->StatId))
			{
				for (int32 Idx : *Ptr) MatchedIndices.AddUnique(Idx);
			}
		}
	}

	if (MatchedIndices.IsEmpty()) return;

	TSet<FGameplayTag> AffectedTags;
	const uint8 StatValue = RuntimeStats.Stats[SlotIndex];
	for (int32 RuleIdx : MatchedIndices)
	{
		if (!CompiledRules->FlattenedRules.IsValidIndex(RuleIdx) || !RuleStates.IsValidIndex(RuleIdx)) continue;
		const FSGAS_StatThreshold& Rule = CompiledRules->FlattenedRules[RuleIdx];
		const bool bWasOn = RuleStates[RuleIdx];
		const bool bShouldBeOn = ComputeRuleState(StatValue, Rule, bWasOn);
		if (bShouldBeOn != bWasOn)
		{
			RuleStates[RuleIdx] = bShouldBeOn;
			AffectedTags.Add(Rule.TagToApply);
		}
	}

	static const FSGAS_TagSource ThresholdSource(SGAS_NPCCompPriv::ThresholdRulesSourceName);
	for (const FGameplayTag& Tag : AffectedTags)
	{
		bool bAnyRuleActive = false;
		if (const TArray<int32>* TagRules = CompiledRules->TagToRuleIndices.Find(Tag))
		{
			for (int32 RuleIdx : *TagRules)
			{
				if (CompiledRules->FlattenedRules.IsValidIndex(RuleIdx) && RuleStates.IsValidIndex(RuleIdx) && RuleStates[RuleIdx])
				{
					bAnyRuleActive = true;
					break;
				}
			}
		}
		if (bAnyRuleActive)
		{
			if (GetSimTagSourceCountFor(Tag, ThresholdSource) == 0) AddSimTag(Tag, ThresholdSource);
		}
		else
		{
			if (GetSimTagSourceCountFor(Tag, ThresholdSource) > 0) RemoveSimTag(Tag, ThresholdSource);
		}
	}
}

void USGAS_NPCComponent::EvaluateThresholdsForStat(ESGAS_Stat Stat)
{
	const uint8 Slot = static_cast<uint8>(Stat);
	if (Slot < FSGAS_RuntimeStats::NumLegacyStats) EvaluateThresholdsForSlot(Slot);
}

void USGAS_NPCComponent::EvaluateThresholdsForStat(FSGAS_StatId StatId)
{
	const uint8 SlotIndex = ResolveSlotForStatId(StatId);
	if (SlotIndex < FSGAS_RuntimeStats::NumStats) EvaluateThresholdsForSlot(SlotIndex);
}

void USGAS_NPCComponent::EvaluateAllThresholds()
{
	if (GetOwnerRole() != ROLE_Authority) return;
	bThresholdEvaluationDirty = false;
	if (!CompiledRules || CompiledRules->FlattenedRules.IsEmpty()) return;

	if (RuleStates.Num() != CompiledRules->FlattenedRules.Num())
	{
		RuleStates.Init(false, CompiledRules->FlattenedRules.Num());
	}

	TSet<FGameplayTag> AffectedTags;

	for (int32 RuleIdx = 0; RuleIdx < CompiledRules->FlattenedRules.Num(); ++RuleIdx)
	{
		const FSGAS_StatThreshold& Rule = CompiledRules->FlattenedRules[RuleIdx];
		const uint8 SlotIndex = ResolveSlotForStatId(Rule.GetResolvedStatId());
		if (SlotIndex >= FSGAS_RuntimeStats::NumStats) continue;

		const uint8 StatValue = RuntimeStats.Stats[SlotIndex];
		const bool bWasOn = RuleStates[RuleIdx];
		const bool bShouldBeOn = ComputeRuleState(StatValue, Rule, bWasOn);
		if (bShouldBeOn != bWasOn)
		{
			RuleStates[RuleIdx] = bShouldBeOn;
			AffectedTags.Add(Rule.TagToApply);
		}
	}

	static const FSGAS_TagSource ThresholdSource(SGAS_NPCCompPriv::ThresholdRulesSourceName);
	for (const FGameplayTag& Tag : AffectedTags)
	{
		bool bAnyRuleActive = false;
		if (const TArray<int32>* TagRules = CompiledRules->TagToRuleIndices.Find(Tag))
		{
			for (int32 RuleIdx : *TagRules)
			{
				if (CompiledRules->FlattenedRules.IsValidIndex(RuleIdx) && RuleStates[RuleIdx])
				{
					bAnyRuleActive = true;
					break;
				}
			}
		}
		if (bAnyRuleActive)
		{
			if (GetSimTagSourceCountFor(Tag, ThresholdSource) == 0) AddSimTag(Tag, ThresholdSource);
		}
		else
		{
			if (GetSimTagSourceCountFor(Tag, ThresholdSource) > 0) RemoveSimTag(Tag, ThresholdSource);
		}
	}
}

ICGAS_AttributeSource* USGAS_NPCComponent::ResolvePromotedAttributeSource() const
{
	if (!bIsPromotedToFullGAS) return nullptr;
	if (CachedPromotedSource.IsValid()) return Cast<ICGAS_AttributeSource>(CachedPromotedSource.Get());

	if (const AActor* Owner = GetOwner())
	{
		if (Owner->GetClass()->ImplementsInterface(UCGAS_AttributeSource::StaticClass()))
		{
			CachedPromotedSource = const_cast<AActor*>(Owner);
			return Cast<ICGAS_AttributeSource>(CachedPromotedSource.Get());
		}

		TInlineComponentArray<UActorComponent*, 8> Comps;
		Owner->GetComponents(Comps);
		for (UActorComponent* Comp : Comps)
		{
			if (Comp && Comp != this && Comp->GetClass()->ImplementsInterface(UCGAS_AttributeSource::StaticClass()))
			{
				CachedPromotedSource = Comp;
				return Cast<ICGAS_AttributeSource>(Comp);
			}
		}
	}
	return nullptr;
}

bool USGAS_NPCComponent::GetAttributeValue(FGameplayTag AttrId, float& OutValue) const
{
	if (bIsPromotedToFullGAS)
	{
		if (ICGAS_AttributeSource* Source = ResolvePromotedAttributeSource())
		{
			return Source->GetAttributeValue(AttrId, OutValue);
		}
	}

	if (AttrId == CGAS_Tags::Attribute::Vital::MaxHealth)
	{
		OutValue = static_cast<float>(ResolveMaxValue(ESGAS_Stat::Health));
		return true;
	}
	if (AttrId == CGAS_Tags::Attribute::Resource::MaxStamina)
	{
		OutValue = static_cast<float>(ResolveMaxValue(ESGAS_Stat::Energy));
		return true;
	}

	FSGAS_StatId StatId(AttrId);
	if (AttrId == CGAS_Tags::Attribute::Vital::Health)
	{
		StatId = FSGAS_StatId::FromLegacyEnum(ESGAS_Stat::Health);
	}
	else if (AttrId == CGAS_Tags::Attribute::Resource::Stamina)
	{
		StatId = FSGAS_StatId::FromLegacyEnum(ESGAS_Stat::Energy);
	}

	const uint8 SlotIndex = ResolveSlotForStatId(StatId);
	if (SlotIndex >= FSGAS_RuntimeStats::NumStats) return false;

	const FSGAS_StatAnchor& Anchor = StatAnchors[SlotIndex];
	if (Anchor.RatePerMinute != 0.0f && Anchor.AnchorSimTime >= 0.0)
	{
		double SimTime = Anchor.AnchorSimTime;
		if (const UWorld* World = GetWorld())
		{
			if (const USGAS_SimulationSubsystem* Sub = World->GetSubsystem<USGAS_SimulationSubsystem>())
			{
				SimTime = Sub->GetCurrentSimTime();
			}
		}
		OutValue = Anchor.Evaluate(SimTime);
		return true;
	}

	OutValue = static_cast<float>(RuntimeStats.Stats[SlotIndex]);
	return true;
}

bool USGAS_NPCComponent::GetAttributeNormalized(FGameplayTag AttrId, float& OutNormalized) const
{
	if (bIsPromotedToFullGAS)
	{
		if (ICGAS_AttributeSource* Source = ResolvePromotedAttributeSource())
		{
			return Source->GetAttributeNormalized(AttrId, OutNormalized);
		}
	}

	// 统一基于 GetAttributeValue（惰性求值/外推连续值）计算归一化比例，杜绝与绝对值脱节
	float Value = 0.0f;
	if (!GetAttributeValue(AttrId, Value)) return false;

	uint8 MaxVal = 255;
	if (AttrId == CGAS_Tags::Attribute::Vital::Health || AttrId == CGAS_Tags::Sim::Stat::Health)
	{
		MaxVal = ResolveMaxValue(ESGAS_Stat::Health);
	}
	else if (AttrId == CGAS_Tags::Attribute::Resource::Stamina || AttrId == CGAS_Tags::Sim::Stat::Energy)
	{
		MaxVal = ResolveMaxValue(ESGAS_Stat::Energy);
	}
	else
	{
		MaxVal = ResolveMaxValue(FSGAS_StatId(AttrId));
	}

	OutNormalized = MaxVal > 0 ? FMath::Clamp(Value / static_cast<float>(MaxVal), 0.0f, 1.0f) : 0.0f;
	return true;
}

bool USGAS_NPCComponent::HasStateTag(FGameplayTag Tag) const
{
	if (bIsPromotedToFullGAS)
	{
		if (ICGAS_AttributeSource* Source = ResolvePromotedAttributeSource())
		{
			return Source->HasStateTag(Tag);
		}
	}
	return HasTag(Tag);
}

void USGAS_NPCComponent::SetSimLOD(ESGAS_SimLOD InLOD)
{
	if (GetOwnerRole() != ROLE_Authority) return;
	if (CurrentLOD == InLOD) return;

	const ESGAS_SimLOD OldLOD = CurrentLOD;
	CurrentLOD = InLOD;

	if (OldLOD == ESGAS_SimLOD::LOD2_Far && CurrentLOD != ESGAS_SimLOD::LOD2_Far)
	{
		if (const UWorld* World = GetWorld())
		{
			if (USGAS_SimulationSubsystem* Sim = World->GetSubsystem<USGAS_SimulationSubsystem>())
			{
				AdvanceSimulation(Sim->GetCurrentSimTime());
			}
		}
	}
}

void USGAS_NPCComponent::InvalidateScheduledEvents()
{
	++ScheduleGeneration;
	ScheduledWakeSimTime = -1.0;
}

void USGAS_NPCComponent::RebindPromotedAttributeSourceDelegates(UCGAS_AbilitySystemComponent* ExplicitASC)
{
	if (CachedPromotedSource.IsValid())
	{
		if (ICGAS_AttributeSource* OldSource = Cast<ICGAS_AttributeSource>(CachedPromotedSource.Get()))
		{
			OldSource->GetOnAttributeChangedNative().Remove(PromotedAttributeChangedHandle);
			OldSource->GetOnStateTagChangedNative().Remove(PromotedStateTagChangedHandle);
		}
	}
	PromotedAttributeChangedHandle.Reset();
	PromotedStateTagChangedHandle.Reset();
	CachedPromotedSource.Reset();

	if (!bIsPromotedToFullGAS) return;

	ICGAS_AttributeSource* PromotedSource = nullptr;
	if (IsValid(ExplicitASC))
	{
		CachedPromotedSource = ExplicitASC;
		PromotedSource = ExplicitASC;
	}
	else
	{
		PromotedSource = ResolvePromotedAttributeSource();
	}

	if (!PromotedSource) return;

	PromotedAttributeChangedHandle = PromotedSource->GetOnAttributeChangedNative().AddWeakLambda(this, [this](const FGameplayTag& Tag, float Val)
	{
		AttributeChangedNative.Broadcast(Tag, Val);
	});
	PromotedStateTagChangedHandle = PromotedSource->GetOnStateTagChangedNative().AddWeakLambda(this, [this](const FGameplayTag& Tag, bool bTagActive)
	{
		StateTagChangedNative.Broadcast(Tag, bTagActive);
	});
}

void USGAS_NPCComponent::SetPromotedToFullGAS(bool bInPromoted)
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;
	if (bIsPromotedToFullGAS == bInPromoted) return;

	bIsPromotedToFullGAS = bInPromoted;
	MARK_PROPERTY_DIRTY_FROM_NAME(USGAS_NPCComponent, bIsPromotedToFullGAS, this);

	if (bInPromoted)
	{
		InvalidateScheduledEvents();
		for (uint8 i = 0; i < FSGAS_RuntimeStats::NumStats; ++i)
		{
			StatAnchors[i].RatePerMinute = 0.0f;
		}
		if (!ExtrapolatedStats.IsEmpty())
		{
			ExtrapolatedStats.Reset();
			MARK_PROPERTY_DIRTY_FROM_NAME(USGAS_NPCComponent, ExtrapolatedStats, this);
		}
	}

	RebindPromotedAttributeSourceDelegates();
}

void USGAS_NPCComponent::OnRep_IsPromotedToFullGAS()
{
	if (bIsPromotedToFullGAS)
	{
		for (uint8 i = 0; i < FSGAS_RuntimeStats::NumStats; ++i)
		{
			StatAnchors[i].RatePerMinute = 0.0f;
		}

		if (AActor* Owner = GetOwner())
		{
			if (UCGAS_AbilitySystemComponent* PromotedASC = Owner->FindComponentByClass<UCGAS_AbilitySystemComponent>())
			{
				const bool bNeedsActorInfoInit = !PromotedASC->AbilityActorInfo.IsValid()
					|| !PromotedASC->AbilityActorInfo->OwnerActor.IsValid()
					|| !PromotedASC->AbilityActorInfo->AvatarActor.IsValid();
				if (bNeedsActorInfoInit)
				{
					PromotedASC->InitAbilityActorInfo(Owner, Owner);
					PromotedASC->BindAttributeSourceDelegates();
				}
				RebindPromotedAttributeSourceDelegates(PromotedASC);
				return;
			}
		}
	}

	RebindPromotedAttributeSourceDelegates();
}

void USGAS_NPCComponent::NotifyPromotedASCReady(UCGAS_AbilitySystemComponent* PromotedASC)
{
	if (!bIsPromotedToFullGAS || !IsValid(PromotedASC)) return;
	RebindPromotedAttributeSourceDelegates(PromotedASC);
}

const FSGAS_StatAnchor& USGAS_NPCComponent::GetStatAnchorBySlot(uint8 SlotIndex) const
{
	if (SlotIndex < FSGAS_RuntimeStats::NumStats) return StatAnchors[SlotIndex];
	static const FSGAS_StatAnchor EmptyAnchor;
	return EmptyAnchor;
}

const FSGAS_StatAnchor& USGAS_NPCComponent::GetStatAnchor(ESGAS_Stat Stat) const
{
	const uint8 Index = static_cast<uint8>(Stat);
	if (Index < FSGAS_RuntimeStats::NumLegacyStats) return StatAnchors[Index];
	static const FSGAS_StatAnchor EmptyAnchor;
	return EmptyAnchor;
}

const FSGAS_StatAnchor& USGAS_NPCComponent::GetStatAnchor(FSGAS_StatId StatId) const
{
	const uint8 SlotIndex = ResolveSlotForStatId(StatId);
	if (SlotIndex < FSGAS_RuntimeStats::NumStats) return StatAnchors[SlotIndex];
	static const FSGAS_StatAnchor EmptyAnchor;
	return EmptyAnchor;
}

void USGAS_NPCComponent::RefreshAllAnchors(double CurrentSimTime)
{
	const double SafeTime = FMath::IsFinite(CurrentSimTime) && CurrentSimTime >= 0.0 ? CurrentSimTime : 0.0;
	for (uint8 i = 0; i < FSGAS_RuntimeStats::NumStats; ++i)
	{
		UpdateSingleStatAnchor(i, SafeTime);
	}

	if (GetOwnerRole() == ROLE_Authority)
	{
		SyncExtrapolatedStatsInternal(SafeTime, /*bForceSync=*/false);
	}
}

void USGAS_NPCComponent::SyncExtrapolatedStats(double CurrentSimTime)
{
	SyncExtrapolatedStatsInternal(CurrentSimTime, /*bForceSync=*/false);
}

void USGAS_NPCComponent::SyncExtrapolatedStatsInternal(double CurrentSimTime, bool bForceSync)
{
	if (GetOwnerRole() != ROLE_Authority) return;

	bool bSubPaused = false;
	if (const UWorld* World = GetWorld())
	{
		if (const USGAS_SimulationSubsystem* Sub = World->GetSubsystem<USGAS_SimulationSubsystem>())
		{
			bSubPaused = Sub->IsPaused();
		}
	}

	const FCGAS_FeatureConfig& ActiveConfig = UCGAS_DeveloperSettings::GetActiveConfig();
	if (!ActiveConfig.bEnableSimClientExtrapolation || !ActiveConfig.bEnableSimGASSimulation ||
		bIsPromotedToFullGAS || !bAutoSimulate || bSubPaused)
	{
		if (!ExtrapolatedStats.IsEmpty())
		{
			ExtrapolatedStats.Reset();
			MARK_PROPERTY_DIRTY_FROM_NAME(USGAS_NPCComponent, ExtrapolatedStats, this);
		}
		return;
	}

	const double SafeSimTime = FMath::IsFinite(CurrentSimTime) && CurrentSimTime >= 0.0 ? CurrentSimTime : 0.0;
	TArray<FSGAS_ExtrapolatedStat> CandidateStats;
	CandidateStats.Reserve(8);

	for (uint8 i = 0; i < FSGAS_RuntimeStats::NumStats; ++i)
	{
		const FSGAS_StatAnchor& Anchor = StatAnchors[i];
		if (FMath::IsNearlyZero(Anchor.RatePerMinute)) continue;

		const FSGAS_StatConfig* Cfg = StatRegistry ? StatRegistry->GetConfigBySlot(i) : nullptr;
		if (Cfg && !Cfg->bReplicateToClient) continue;

		FSGAS_ExtrapolatedStat Item;
		if (Cfg && Cfg->StatId.IsValid())
		{
			Item.StatId = Cfg->StatId;
		}
		else if (i < FSGAS_RuntimeStats::NumLegacyStats)
		{
			Item.StatId = FSGAS_StatId::FromLegacyEnum(static_cast<ESGAS_Stat>(i));
		}
		if (!Item.StatId.IsValid()) continue;

		Item.BaseValue = Anchor.BaseValue;
		Item.RatePerMinute = Anchor.RatePerMinute;
		Item.ServerSimTime = SafeSimTime;
		Item.MaxValue = Anchor.MaxValue;
		CandidateStats.Add(Item);
	}

	bool bNeedsDirty = bForceSync || (CandidateStats.Num() != ExtrapolatedStats.Num());
	if (!bNeedsDirty)
	{
		for (int32 Idx = 0; Idx < CandidateStats.Num(); ++Idx)
		{
			const FSGAS_ExtrapolatedStat& NewItem = CandidateStats[Idx];
			const FSGAS_ExtrapolatedStat& OldItem = ExtrapolatedStats[Idx];

			if (NewItem.StatId != OldItem.StatId ||
				NewItem.MaxValue != OldItem.MaxValue ||
				!FMath::IsNearlyEqual(NewItem.RatePerMinute, OldItem.RatePerMinute, SGAS_NPCCompPriv::ExtrapolationRateEpsilon) ||
				NewItem.ServerSimTime < OldItem.ServerSimTime)
			{
				bNeedsDirty = true;
				break;
			}

			// 仅当客户端基于旧锚点外推值与当前权威值偏差超阈值时才推送，彻底消除稳态 1Hz 带宽风暴
			const float ClientPredicted = OldItem.Evaluate(SafeSimTime);
			if (FMath::Abs(NewItem.BaseValue - ClientPredicted) > SGAS_NPCCompPriv::ExtrapolationSyncDeviationThreshold)
			{
				bNeedsDirty = true;
				break;
			}
		}
	}

	if (bNeedsDirty)
	{
		ExtrapolatedStats = MoveTemp(CandidateStats);
		MARK_PROPERTY_DIRTY_FROM_NAME(USGAS_NPCComponent, ExtrapolatedStats, this);
	}
}

void USGAS_NPCComponent::OnRep_ExtrapolatedStats()
{
	// 1. 先清零全员 RatePerMinute（彻底解决关闭外推、暂停或速率归零时客户端无限沿旧速率外推问题）
	for (uint8 i = 0; i < FSGAS_RuntimeStats::NumStats; ++i)
	{
		FSGAS_StatAnchor& Anchor = StatAnchors[i];
		Anchor.RatePerMinute = 0.0f;
		Anchor.BaseValue = static_cast<float>(RuntimeStats.Stats[i]);
		const FSGAS_StatConfig* Cfg = StatRegistry ? StatRegistry->GetConfigBySlot(i) : nullptr;
		Anchor.MaxValue = Cfg
			? Cfg->MaxValue
			: (i < FSGAS_RuntimeStats::NumLegacyStats ? ResolveMaxValue(static_cast<ESGAS_Stat>(i)) : static_cast<uint8>(255));
	}

	// 2. 应用服务端权威外推锚点并提取最新服务端 SimTime
	double MaxServerSimTime = -1.0;
	for (const FSGAS_ExtrapolatedStat& Item : ExtrapolatedStats)
	{
		if (FMath::IsFinite(Item.ServerSimTime) && Item.ServerSimTime > MaxServerSimTime)
		{
			MaxServerSimTime = Item.ServerSimTime;
		}

		const uint8 SlotIndex = ResolveSlotForStatId(Item.StatId);
		if (SlotIndex < FSGAS_RuntimeStats::NumStats)
		{
			FSGAS_StatAnchor& Anchor = StatAnchors[SlotIndex];
			Anchor.BaseValue = Item.BaseValue;
			Anchor.AnchorSimTime = Item.ServerSimTime;
			Anchor.RatePerMinute = Item.RatePerMinute;
			Anchor.MaxValue = Item.MaxValue;
		}
	}

	// 3. 双向对齐客户端 SimTime 时钟（修复单向棘轮漂移）并同步暂停/倍速状态
	if (GetOwnerRole() != ROLE_Authority && MaxServerSimTime >= 0.0)
	{
		if (const UWorld* World = GetWorld())
		{
			if (USGAS_SimulationSubsystem* Sub = World->GetSubsystem<USGAS_SimulationSubsystem>())
			{
				Sub->SyncClientClockState(MaxServerSimTime, ReplicatedSimTimeScale);
			}
		}
	}
}

double USGAS_NPCComponent::ComputeNextThresholdEventTime(double InCurrentSimTime, ESGAS_Stat& OutStat) const
{
	OutStat = ESGAS_Stat::MAX_STATS;
	if (!CompiledRules || CompiledRules->FlattenedRules.IsEmpty() || !StatRegistry) return -1.0;
	if (!bAutoSimulate || bIsPromotedToFullGAS) return -1.0;

	double EarliestSimTime = -1.0;

	for (int32 RuleIdx = 0; RuleIdx < CompiledRules->FlattenedRules.Num(); ++RuleIdx)
	{
		const FSGAS_StatThreshold& Rule = CompiledRules->FlattenedRules[RuleIdx];
		const FSGAS_StatId ResolvedId = Rule.GetResolvedStatId();
		const uint8 StatIdx = ResolveSlotForStatId(ResolvedId);
		if (StatIdx >= FSGAS_RuntimeStats::NumStats) continue;

		const FSGAS_StatAnchor& Anchor = StatAnchors[StatIdx];
		if (!FMath::IsFinite(Anchor.RatePerMinute) || FMath::IsNearlyZero(Anchor.RatePerMinute)) continue;

		const uint8 CurrentByteVal = RuntimeStats.Stats[StatIdx];
		const bool bCurrentlyActive = RuleStates.IsValidIndex(RuleIdx) ? RuleStates[RuleIdx] : false;
		const bool bCurrentEval = ComputeRuleState(CurrentByteVal, Rule, bCurrentlyActive);

		// 若当前整数值已经满足翻转条件，立即在当前时间唤醒
		if (bCurrentEval != bCurrentlyActive)
		{
			OutStat = ResolvedId.ToLegacyEnum();
			return InCurrentSimTime;
		}

		const uint8 RawThreshold = bCurrentlyActive ? Rule.GetExitThreshold() : Rule.GetEnterThreshold();
		int32 TargetByte = static_cast<int32>(RawThreshold);
		bool bMovingTowardTarget = false;

		const bool bIsGreaterRule = (Rule.Comparison == ESGAS_ThresholdComparison::GreaterOrEqual ||
		                             Rule.Comparison == ESGAS_ThresholdComparison::Greater);

		if (!bCurrentlyActive)
		{
			if (bIsGreaterRule && Anchor.RatePerMinute > 0.0f)
			{
				TargetByte = (Rule.Comparison == ESGAS_ThresholdComparison::Greater) ? (RawThreshold + 1) : RawThreshold;
				bMovingTowardTarget = (CurrentByteVal < TargetByte);
			}
			else if (!bIsGreaterRule && Anchor.RatePerMinute < 0.0f)
			{
				TargetByte = (Rule.Comparison == ESGAS_ThresholdComparison::Less) ? (RawThreshold - 1) : RawThreshold;
				bMovingTowardTarget = (CurrentByteVal > TargetByte);
			}
		}
		else
		{
			if (bIsGreaterRule && Anchor.RatePerMinute < 0.0f)
			{
				TargetByte = (Rule.Comparison == ESGAS_ThresholdComparison::GreaterOrEqual) ? (RawThreshold - 1) : RawThreshold;
				bMovingTowardTarget = (CurrentByteVal > TargetByte);
			}
			else if (!bIsGreaterRule && Anchor.RatePerMinute > 0.0f)
			{
				TargetByte = (Rule.Comparison == ESGAS_ThresholdComparison::LessOrEqual) ? (RawThreshold + 1) : RawThreshold;
				bMovingTowardTarget = (CurrentByteVal < TargetByte);
			}
		}

		if (!bMovingTowardTarget || TargetByte < 0 || TargetByte > Anchor.MaxValue) continue;

		const float Acc = FMath::IsFinite(DecayAccumulator[StatIdx]) ? DecayAccumulator[StatIdx] : 0.0f;
		const float NeededDelta = static_cast<float>(TargetByte - static_cast<int32>(CurrentByteVal)) - Acc;
		const double MinutesNeeded = static_cast<double>(FMath::Abs(NeededDelta)) / static_cast<double>(FMath::Abs(Anchor.RatePerMinute));
		if (!FMath::IsFinite(MinutesNeeded)) continue;

		const double BaseSimTime = (LastSimTime >= 0.0) ? LastSimTime : InCurrentSimTime;
		const double WakeTime = BaseSimTime + MinutesNeeded * 60.0 + 0.01;

		if (EarliestSimTime < 0.0 || WakeTime < EarliestSimTime)
		{
			EarliestSimTime = WakeTime;
			OutStat = ResolvedId.ToLegacyEnum();
		}
	}

	return EarliestSimTime;
}
