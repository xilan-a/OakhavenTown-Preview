// Copyright Cooker. All Rights Reserved.

#include "Subsystems/SGAS_SocialGraphSubsystem.h"

#include "CoreGAS.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Settings/CGAS_DeveloperSettings.h"
#include "Subsystems/SGAS_SimulationSubsystem.h"

const FName USGAS_SocialGraphSubsystem::ThresholdId_HostileGrudge(TEXT("HostileGrudge"));
const FName USGAS_SocialGraphSubsystem::ThresholdId_CloseAlly(TEXT("CloseAlly"));
const FName USGAS_SocialGraphSubsystem::ThresholdId_Intimidated(TEXT("Intimidated"));
const FName USGAS_SocialGraphSubsystem::ThresholdId_HighDebt(TEXT("HighDebt"));
const FName USGAS_SocialGraphSubsystem::ThresholdId_TrustBroken(TEXT("TrustBroken"));

bool USGAS_SocialGraphSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	if (!Super::ShouldCreateSubsystem(Outer)) return false;
	if (const UWorld* World = Cast<UWorld>(Outer)) return World->IsGameWorld();
	return false;
}

void USGAS_SocialGraphSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	EdgesBySource.Reset();
	SecondsPerSimDay = FSGAS_SocialEdge::DefaultSecondsPerSimDay;

#if WITH_DEV_AUTOMATION_TESTS
	AuthorityOverrideForTests.Reset();
#endif
}

void USGAS_SocialGraphSubsystem::Deinitialize()
{
	EdgesBySource.Reset();
	OnSocialEdgeChangedNative.Clear();
	OnSocialThresholdCrossedNative.Clear();

#if WITH_DEV_AUTOMATION_TESTS
	AuthorityOverrideForTests.Reset();
#endif

	Super::Deinitialize();
}

USGAS_SocialGraphSubsystem* USGAS_SocialGraphSubsystem::Get(const UObject* WorldContextObject)
{
	if (!WorldContextObject) return nullptr;
	if (const UWorld* DirectWorld = Cast<UWorld>(WorldContextObject)) return DirectWorld->GetSubsystem<USGAS_SocialGraphSubsystem>();
	if (const UWorld* ObjectWorld = WorldContextObject->GetWorld()) return ObjectWorld->GetSubsystem<USGAS_SocialGraphSubsystem>();
	if (!GEngine) return nullptr;

	const UWorld* World = GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull);
	return World ? World->GetSubsystem<USGAS_SocialGraphSubsystem>() : nullptr;
}

bool USGAS_SocialGraphSubsystem::HasSocialGraphAuthority() const
{
#if WITH_DEV_AUTOMATION_TESTS
	if (AuthorityOverrideForTests.IsSet()) return AuthorityOverrideForTests.GetValue();
#endif

	const UWorld* World = GetWorld();
	if (!World) return false;
	return World->GetNetMode() != NM_Client;
}

#if WITH_DEV_AUTOMATION_TESTS
void USGAS_SocialGraphSubsystem::SetAuthorityOverrideForTests(TOptional<bool> bInHasAuthorityOverride)
{
	AuthorityOverrideForTests = bInHasAuthorityOverride;
}
#endif

double USGAS_SocialGraphSubsystem::ResolveCurrentSimTime() const
{
	const UWorld* World = GetWorld();
	if (!World) return 0.0;
	if (const USGAS_SimulationSubsystem* SimSub = World->GetSubsystem<USGAS_SimulationSubsystem>()) return SimSub->GetCurrentSimTime();
	return World->GetTimeSeconds();
}

float USGAS_SocialGraphSubsystem::ResolveEffectiveDecayScale() const
{
	const FCGAS_FeatureConfig& ActiveConfig = UCGAS_DeveloperSettings::GetActiveConfig();
	if (!ActiveConfig.bEnableSimGASSimulation) return 0.0f;
	return FMath::Max(0.0f, ActiveConfig.GlobalSimDecayRateScale);
}

FSGAS_SocialEdge USGAS_SocialGraphSubsystem::MakeNeutralEdge(FName SourceEntityId, FName TargetEntityId, double CurrentSimTime) const
{
	FSGAS_SocialEdge Edge;
	Edge.SourceEntityId = SourceEntityId;
	Edge.TargetEntityId = TargetEntityId;
	Edge.LastUpdatedSimTime = FMath::IsFinite(CurrentSimTime) ? FMath::Max(0.0, CurrentSimTime) : 0.0;
	return Edge;
}

FSGAS_SocialEdge USGAS_SocialGraphSubsystem::GetEdge(FName SourceEntityId, FName TargetEntityId) const
{
	const double CurrentSimTime = ResolveCurrentSimTime();
	if (SourceEntityId.IsNone() || TargetEntityId.IsNone() || SourceEntityId == TargetEntityId)
	{
		return MakeNeutralEdge(SourceEntityId, TargetEntityId, CurrentSimTime);
	}

	if (const TMap<FName, FSGAS_SocialEdge>* TargetMap = EdgesBySource.Find(SourceEntityId))
	{
		if (const FSGAS_SocialEdge* Stored = TargetMap->Find(TargetEntityId))
		{
			return Stored->EvaluateAtSimTime(CurrentSimTime, SecondsPerSimDay, ResolveEffectiveDecayScale());
		}
	}

	return MakeNeutralEdge(SourceEntityId, TargetEntityId, CurrentSimTime);
}

bool USGAS_SocialGraphSubsystem::HasEdge(FName SourceEntityId, FName TargetEntityId) const
{
	if (SourceEntityId.IsNone() || TargetEntityId.IsNone() || SourceEntityId == TargetEntityId) return false;
	const TMap<FName, FSGAS_SocialEdge>* TargetMap = EdgesBySource.Find(SourceEntityId);
	if (!TargetMap) return false;
	return TargetMap->Contains(TargetEntityId);
}

bool USGAS_SocialGraphSubsystem::HasAnyRelations(FName SourceEntityId) const
{
	if (SourceEntityId.IsNone()) return false;
	const TMap<FName, FSGAS_SocialEdge>* TargetMap = EdgesBySource.Find(SourceEntityId);
	return TargetMap != nullptr && TargetMap->Num() > 0;
}

TArray<FSGAS_SocialEdge> USGAS_SocialGraphSubsystem::GetRelationsForEntity(FName SourceEntityId, int32 MaxCount, bool bSortByTension) const
{
	TArray<FSGAS_SocialEdge> OutEdges;
	if (SourceEntityId.IsNone() || MaxCount <= 0) return OutEdges;

	const TMap<FName, FSGAS_SocialEdge>* TargetMap = EdgesBySource.Find(SourceEntityId);
	if (!TargetMap || TargetMap->IsEmpty()) return OutEdges;

	const double CurrentSimTime = ResolveCurrentSimTime();
	const float DecayScale = ResolveEffectiveDecayScale();

	OutEdges.Reserve(TargetMap->Num());
	for (const TPair<FName, FSGAS_SocialEdge>& Pair : *TargetMap)
	{
		OutEdges.Add(Pair.Value.EvaluateAtSimTime(CurrentSimTime, SecondsPerSimDay, DecayScale));
	}

	if (bSortByTension)
	{
		OutEdges.Sort([](const FSGAS_SocialEdge& A, const FSGAS_SocialEdge& B)
		{
			const float TensionA = A.ComputeTensionScore();
			const float TensionB = B.ComputeTensionScore();
			if (!FMath::IsNearlyEqual(TensionA, TensionB, KINDA_SMALL_NUMBER)) return TensionA > TensionB;
			return A.TargetEntityId.LexicalLess(B.TargetEntityId);
		});
	}
	else
	{
		OutEdges.Sort([](const FSGAS_SocialEdge& A, const FSGAS_SocialEdge& B)
		{
			return A.TargetEntityId.LexicalLess(B.TargetEntityId);
		});
	}

	if (OutEdges.Num() > MaxCount)
	{
		OutEdges.SetNum(MaxCount);
	}

	return OutEdges;
}

int32 USGAS_SocialGraphSubsystem::GetTotalEdgeCount() const
{
	int32 Total = 0;
	for (const TPair<FName, TMap<FName, FSGAS_SocialEdge>>& Pair : EdgesBySource)
	{
		Total += Pair.Value.Num();
	}
	return Total;
}

bool USGAS_SocialGraphSubsystem::SetEdgeAuthoritative(const FSGAS_SocialEdge& Edge, FName Reason)
{
	if (!HasSocialGraphAuthority())
	{
		UE_LOG(LogCoreGAS, Verbose, TEXT("[SGAS_SocialGraph] Rejected SetEdgeAuthoritative (%s -> %s): no authority."),
			*Edge.SourceEntityId.ToString(), *Edge.TargetEntityId.ToString());
		return false;
	}
	if (!Edge.IsValidEdge()) return false;

	const double CurrentSimTime = ResolveCurrentSimTime();
	const float DecayScale = ResolveEffectiveDecayScale();

	FSGAS_SocialEdge OldEdge = MakeNeutralEdge(Edge.SourceEntityId, Edge.TargetEntityId, CurrentSimTime);
	if (const TMap<FName, FSGAS_SocialEdge>* ExistingMap = EdgesBySource.Find(Edge.SourceEntityId))
	{
		if (const FSGAS_SocialEdge* ExistingEdge = ExistingMap->Find(Edge.TargetEntityId))
		{
			OldEdge = ExistingEdge->EvaluateAtSimTime(CurrentSimTime, SecondsPerSimDay, DecayScale);
		}
	}

	FSGAS_SocialEdge NewEdge = Edge;
	NewEdge.SanitizeInPlace();
	if (NewEdge.LastUpdatedSimTime <= 0.0 && CurrentSimTime > 0.0)
	{
		NewEdge.LastUpdatedSimTime = CurrentSimTime;
	}

	EdgesBySource.FindOrAdd(NewEdge.SourceEntityId).Add(NewEdge.TargetEntityId, NewEdge);

	OnSocialEdgeChangedNative.Broadcast(NewEdge.SourceEntityId, NewEdge.TargetEntityId, OldEdge, NewEdge, Reason);
	BroadcastThresholdCrossings(OldEdge, NewEdge);
	return true;
}

FSGAS_SocialEdge USGAS_SocialGraphSubsystem::ModifyEdgeAuthoritative(
	FName SourceEntityId,
	FName TargetEntityId,
	const FSGAS_SocialEdgeDelta& Delta,
	FName Reason)
{
	const double CurrentSimTime = ResolveCurrentSimTime();
	if (SourceEntityId.IsNone() || TargetEntityId.IsNone() || SourceEntityId == TargetEntityId)
	{
		return MakeNeutralEdge(SourceEntityId, TargetEntityId, CurrentSimTime);
	}

	const float DecayScale = ResolveEffectiveDecayScale();

	bool bHadExistingEdge = false;
	FSGAS_SocialEdge OldEdge = MakeNeutralEdge(SourceEntityId, TargetEntityId, CurrentSimTime);
	if (const TMap<FName, FSGAS_SocialEdge>* ExistingMap = EdgesBySource.Find(SourceEntityId))
	{
		if (const FSGAS_SocialEdge* ExistingEdge = ExistingMap->Find(TargetEntityId))
		{
			bHadExistingEdge = true;
			OldEdge = ExistingEdge->EvaluateAtSimTime(CurrentSimTime, SecondsPerSimDay, DecayScale);
		}
	}

	if (!HasSocialGraphAuthority())
	{
		UE_LOG(LogCoreGAS, Verbose, TEXT("[SGAS_SocialGraph] Rejected ModifyEdgeAuthoritative (%s -> %s): no authority."),
			*SourceEntityId.ToString(), *TargetEntityId.ToString());
		return OldEdge;
	}

	FSGAS_SocialEdge NewEdge = OldEdge;
	if (FMath::IsFinite(Delta.AffinityDelta)) NewEdge.Affinity += Delta.AffinityDelta;
	if (FMath::IsFinite(Delta.TrustDelta)) NewEdge.Trust += Delta.TrustDelta;
	if (FMath::IsFinite(Delta.FearDelta)) NewEdge.Fear += Delta.FearDelta;

	const int64 SumDebt = static_cast<int64>(NewEdge.DebtCoins) + static_cast<int64>(Delta.DebtCoinsDelta);
	NewEdge.DebtCoins = static_cast<int32>(FMath::Clamp<int64>(SumDebt, MIN_int32, MAX_int32));

	if (!Delta.TagsToRemove.IsEmpty()) NewEdge.RelationTags.RemoveTags(Delta.TagsToRemove);
	if (!Delta.TagsToAdd.IsEmpty()) NewEdge.RelationTags.AppendTags(Delta.TagsToAdd);

	NewEdge.LastUpdatedSimTime = CurrentSimTime;
	NewEdge.SanitizeInPlace();

	EdgesBySource.FindOrAdd(SourceEntityId).Add(TargetEntityId, NewEdge);

	if (!bHadExistingEdge || !OldEdge.HasSameSocialState(NewEdge))
	{
		OnSocialEdgeChangedNative.Broadcast(SourceEntityId, TargetEntityId, OldEdge, NewEdge, Reason);
		BroadcastThresholdCrossings(OldEdge, NewEdge);
	}

	return NewEdge;
}

bool USGAS_SocialGraphSubsystem::RemoveEdgeAuthoritative(FName SourceEntityId, FName TargetEntityId, FName Reason)
{
	if (!HasSocialGraphAuthority()) return false;
	if (SourceEntityId.IsNone() || TargetEntityId.IsNone() || SourceEntityId == TargetEntityId) return false;

	TMap<FName, FSGAS_SocialEdge>* TargetMap = EdgesBySource.Find(SourceEntityId);
	if (!TargetMap) return false;

	const FSGAS_SocialEdge* Stored = TargetMap->Find(TargetEntityId);
	if (!Stored) return false;

	const double CurrentSimTime = ResolveCurrentSimTime();
	const FSGAS_SocialEdge OldEdge = Stored->EvaluateAtSimTime(CurrentSimTime, SecondsPerSimDay, ResolveEffectiveDecayScale());
	const FSGAS_SocialEdge NeutralEdge = MakeNeutralEdge(SourceEntityId, TargetEntityId, CurrentSimTime);

	TargetMap->Remove(TargetEntityId);
	if (TargetMap->IsEmpty())
	{
		EdgesBySource.Remove(SourceEntityId);
	}

	OnSocialEdgeChangedNative.Broadcast(SourceEntityId, TargetEntityId, OldEdge, NeutralEdge, Reason);
	return true;
}

void USGAS_SocialGraphSubsystem::ExportEdgesForSave(TArray<FSGAS_SocialEdge>& OutEdges) const
{
	OutEdges.Reset();
	if (!UCGAS_DeveloperSettings::GetActiveConfig().bEnablePersistence) return;

	const double CurrentSimTime = ResolveCurrentSimTime();
	const float DecayScale = ResolveEffectiveDecayScale();

	for (const TPair<FName, TMap<FName, FSGAS_SocialEdge>>& SourcePair : EdgesBySource)
	{
		for (const TPair<FName, FSGAS_SocialEdge>& TargetPair : SourcePair.Value)
		{
			FSGAS_SocialEdge Evaluated = TargetPair.Value.EvaluateAtSimTime(CurrentSimTime, SecondsPerSimDay, DecayScale);
			if (!Evaluated.IsValidEdge()) continue;
			OutEdges.Add(MoveTemp(Evaluated));
		}
	}

	OutEdges.Sort([](const FSGAS_SocialEdge& A, const FSGAS_SocialEdge& B)
	{
		if (A.SourceEntityId != B.SourceEntityId) return A.SourceEntityId.LexicalLess(B.SourceEntityId);
		return A.TargetEntityId.LexicalLess(B.TargetEntityId);
	});
}

void USGAS_SocialGraphSubsystem::ImportEdgesFromSave(const TArray<FSGAS_SocialEdge>& InEdges)
{
	if (!UCGAS_DeveloperSettings::GetActiveConfig().bEnablePersistence) return;
	if (!HasSocialGraphAuthority())
	{
		UE_LOG(LogCoreGAS, Verbose, TEXT("[SGAS_SocialGraph] Rejected ImportEdgesFromSave: no authority."));
		return;
	}

	EdgesBySource.Reset();
	for (const FSGAS_SocialEdge& Incoming : InEdges)
	{
		if (!Incoming.IsValidEdge()) continue;
		FSGAS_SocialEdge Sanitized = Incoming;
		Sanitized.SanitizeInPlace();
		EdgesBySource.FindOrAdd(Sanitized.SourceEntityId).Add(Sanitized.TargetEntityId, MoveTemp(Sanitized));
	}
}

void USGAS_SocialGraphSubsystem::ClearAllEdges()
{
	if (!HasSocialGraphAuthority()) return;
	EdgesBySource.Reset();
}

void USGAS_SocialGraphSubsystem::SetSecondsPerSimDay(double InSecondsPerSimDay)
{
	if (!FMath::IsFinite(InSecondsPerSimDay) || InSecondsPerSimDay <= 0.0) return;
	SecondsPerSimDay = InSecondsPerSimDay;
}

void USGAS_SocialGraphSubsystem::BroadcastThresholdCrossings(const FSGAS_SocialEdge& OldEdge, const FSGAS_SocialEdge& NewEdge)
{
	if (!OnSocialThresholdCrossedNative.IsBound()) return;

	if (OldEdge.Affinity > Threshold_HostileGrudge_Affinity && NewEdge.Affinity <= Threshold_HostileGrudge_Affinity)
	{
		OnSocialThresholdCrossedNative.Broadcast(
			NewEdge.SourceEntityId, NewEdge.TargetEntityId, ESGAS_SocialAxis::Affinity, NewEdge.Affinity, ThresholdId_HostileGrudge);
	}

	if (OldEdge.Affinity < Threshold_CloseAlly_Affinity && NewEdge.Affinity >= Threshold_CloseAlly_Affinity)
	{
		OnSocialThresholdCrossedNative.Broadcast(
			NewEdge.SourceEntityId, NewEdge.TargetEntityId, ESGAS_SocialAxis::Affinity, NewEdge.Affinity, ThresholdId_CloseAlly);
	}

	if (OldEdge.Fear < Threshold_Intimidated_Fear && NewEdge.Fear >= Threshold_Intimidated_Fear)
	{
		OnSocialThresholdCrossedNative.Broadcast(
			NewEdge.SourceEntityId, NewEdge.TargetEntityId, ESGAS_SocialAxis::Fear, NewEdge.Fear, ThresholdId_Intimidated);
	}

	if (OldEdge.DebtCoins < Threshold_HighDebt_Coins && NewEdge.DebtCoins >= Threshold_HighDebt_Coins)
	{
		OnSocialThresholdCrossedNative.Broadcast(
			NewEdge.SourceEntityId, NewEdge.TargetEntityId, ESGAS_SocialAxis::DebtCoins, static_cast<float>(NewEdge.DebtCoins), ThresholdId_HighDebt);
	}

	if (OldEdge.Trust > Threshold_TrustBroken_Trust && NewEdge.Trust <= Threshold_TrustBroken_Trust)
	{
		OnSocialThresholdCrossedNative.Broadcast(
			NewEdge.SourceEntityId, NewEdge.TargetEntityId, ESGAS_SocialAxis::Trust, NewEdge.Trust, ThresholdId_TrustBroken);
	}
}
