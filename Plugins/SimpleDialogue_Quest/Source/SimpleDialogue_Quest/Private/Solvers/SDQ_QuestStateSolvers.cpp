// Copyright @Xilan

#include "Solvers/SDQ_QuestStateSolvers.h"
#include "Settings/SDQ_DeveloperSettings.h"
#include "Subsystems/SDQ_NarrativeSubsystem.h"
#include "Components/ActorComponent.h"
#include "Data/SDQ_QuestAsset.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/GameStateBase.h"
#include "UObject/UObjectIterator.h"

namespace SDQ::QuestStateSolvers
{
	namespace Private
	{
		USDQ_NarrativeSubsystem* GetNarrativeSubsystem(const UWorld* World)
		{
			if (!World) return nullptr;
			UGameInstance* GameInstance = World->GetGameInstance();
			return GameInstance ? GameInstance->GetSubsystem<USDQ_NarrativeSubsystem>() : nullptr;
		}
	}

	bool AreQuestAssetsEquivalent(
		const USDQ_QuestAsset* A,
		const USDQ_QuestAsset* B,
		const FGuid& FallbackGuid)
	{
		if (A && B && A == B) return true;

		const FGuid GuidA = IsValid(A) ? A->GetStableQuestGuid() : FGuid();
		const FGuid GuidB = IsValid(B) ? B->GetStableQuestGuid() : FGuid();

		if (GuidA.IsValid() && GuidB.IsValid()) return GuidA == GuidB;

		if (FallbackGuid.IsValid())
		{
			if (GuidA.IsValid() && !GuidB.IsValid()) return GuidA == FallbackGuid;
			if (GuidB.IsValid() && !GuidA.IsValid()) return GuidB == FallbackGuid;
		}

		return false;
	}

	USDQ_QuestAsset* ResolveQuestAssetByGuid(const FGuid& InQuestGuid, const UWorld* World)
	{
		if (!InQuestGuid.IsValid()) return nullptr;

		USDQ_NarrativeSubsystem* Subsystem = Private::GetNarrativeSubsystem(World);
		if (Subsystem)
		{
			if (USDQ_QuestAsset* Cached = Subsystem->FindCachedQuestAssetByGuid(InQuestGuid)) return Cached;
		}

		for (TObjectIterator<USDQ_QuestAsset> It; It; ++It)
		{
			if (IsValid(*It) && (It->QuestGuid == InQuestGuid || It->GetStableQuestGuid() == InQuestGuid))
			{
				if (Subsystem) Subsystem->RegisterQuestAssetGuid(*It);
				return *It;
			}
		}
		return nullptr;
	}

	USDQ_QuestAsset* ResolveQuestAssetFromSaveEntry(
		const TSoftObjectPtr<USDQ_QuestAsset>& SoftAsset,
		const FGuid& QuestGuid,
		const UWorld* World)
	{
		USDQ_NarrativeSubsystem* Subsystem = Private::GetNarrativeSubsystem(World);

		if (USDQ_QuestAsset* Loaded = SoftAsset.Get())
		{
			if (Subsystem) Subsystem->RegisterQuestAssetGuid(Loaded);
			return Loaded;
		}
		if (!SoftAsset.IsNull())
		{
			if (USDQ_QuestAsset* SyncLoaded = SoftAsset.LoadSynchronous())
			{
				if (Subsystem) Subsystem->RegisterQuestAssetGuid(SyncLoaded);
				return SyncLoaded;
			}
		}
		if (QuestGuid.IsValid()) return ResolveQuestAssetByGuid(QuestGuid, World);
		return nullptr;
	}

	void NormalizeQuestEntryIdentity(
		FSDQ_QuestStateEntry& Entry,
		USDQ_QuestAsset* QuestAsset)
	{
		if (!QuestAsset) return;

		Entry.QuestAsset = QuestAsset;
		Entry.CachedQuestAsset = QuestAsset;
		Entry.QuestGuid = QuestAsset->GetStableQuestGuid();

		if (Entry.CurrentStageGuid.IsValid())
		{
			const FGameplayTag ResolvedTag = QuestAsset->ResolveStageTag(Entry.CurrentStageGuid);
			if (ResolvedTag.IsValid()) Entry.CurrentStageTag = ResolvedTag;
		}
		if (!Entry.CurrentStageGuid.IsValid() && Entry.CurrentStageTag.IsValid())
		{
			Entry.CurrentStageGuid = QuestAsset->ResolveStageGuid(Entry.CurrentStageTag);
		}

		TArray<FGameplayTag> NormalizedTags;
		TArray<FGuid> NormalizedGuids;
		const int32 StageCount = FMath::Max(
			Entry.CompletedStages.Num(),
			Entry.CompletedStageGuids.Num());
		for (int32 Index = 0; Index < StageCount; ++Index)
		{
			FGameplayTag StageTag = Entry.CompletedStages.IsValidIndex(Index)
				? Entry.CompletedStages[Index]
				: FGameplayTag();
			FGuid StageGuid = Entry.CompletedStageGuids.IsValidIndex(Index)
				? Entry.CompletedStageGuids[Index]
				: FGuid();

			if (StageGuid.IsValid())
			{
				const FGameplayTag ResolvedTag = QuestAsset->ResolveStageTag(StageGuid);
				if (ResolvedTag.IsValid()) StageTag = ResolvedTag;
			}
			if (!StageGuid.IsValid() && StageTag.IsValid())
			{
				StageGuid = QuestAsset->ResolveStageGuid(StageTag);
			}

			if (StageTag.IsValid() && StageGuid.IsValid() && !NormalizedGuids.Contains(StageGuid))
			{
				NormalizedTags.Add(StageTag);
				NormalizedGuids.Add(StageGuid);
			}
		}
		Entry.CompletedStages = MoveTemp(NormalizedTags);
		Entry.CompletedStageGuids = MoveTemp(NormalizedGuids);
	}

	void NormalizeCompletedQuestIdentity(
		FSDQ_CompletedQuest& CompletedQuest,
		USDQ_QuestAsset* QuestAsset)
	{
		if (!QuestAsset) return;

		CompletedQuest.QuestAsset = QuestAsset;
		CompletedQuest.CachedQuestAsset = QuestAsset;
		CompletedQuest.QuestGuid = QuestAsset->GetStableQuestGuid();

		FSDQ_QuestStateEntry IdentitySource;
		IdentitySource.CompletedStages = CompletedQuest.CompletedStages;
		IdentitySource.CompletedStageGuids = CompletedQuest.CompletedStageGuids;
		NormalizeQuestEntryIdentity(IdentitySource, QuestAsset);
		CompletedQuest.CompletedStages = MoveTemp(IdentitySource.CompletedStages);
		CompletedQuest.CompletedStageGuids = MoveTemp(IdentitySource.CompletedStageGuids);
	}

	double GetServerQuestTimeSeconds(const UWorld* World)
	{
		if (!World) return 0.0;
		if (const AGameStateBase* GameState = World->GetGameState()) return static_cast<double>(GameState->GetServerWorldTimeSeconds());
		return static_cast<double>(World->GetTimeSeconds());
	}

	void InitializeStageDeadline(
		FSDQ_QuestStateEntry* Entry,
		const UActorComponent* OwningComponent,
		bool bRestoringFromSave)
	{
		if (!Entry || !OwningComponent || !OwningComponent->GetOwner() || !OwningComponent->GetOwner()->HasAuthority()) return;

		USDQ_QuestAsset* QuestAsset = Entry->TryGetLoadedQuestAsset(OwningComponent->GetWorld());
		const FSDQ_QuestStageDef* StageDef = QuestAsset
			? QuestAsset->Stages.Find(Entry->CurrentStageTag)
			: nullptr;
		const FSDQ_FeatureConfig& Config = USDQ_DeveloperSettings::GetActiveConfig();
		if (!Config.bEnableStageTimeLimits || !StageDef || StageDef->TimeLimit <= 0.0f)
		{
			Entry->StageDeadlineServerTime = 0.0;
			Entry->SavedRemainingTimeSeconds = 0.0f;
			Entry->bHasSavedDeadline = false;
			return;
		}

		const float ScaledTimeLimit = FMath::Max(0.01f, StageDef->TimeLimit * FMath::Max(0.1f, Config.GlobalStageTimeLimitScale));
		const bool bHasPriorSavedDeadline = bRestoringFromSave && (Entry->bHasSavedDeadline || Entry->SavedRemainingTimeSeconds > 0.0f);
		const float Duration = bHasPriorSavedDeadline
			? FMath::Clamp(Entry->SavedRemainingTimeSeconds, 0.0f, ScaledTimeLimit)
			: ScaledTimeLimit;
		const double CurrentTime = GetServerQuestTimeSeconds(OwningComponent->GetWorld());
		Entry->StageDeadlineServerTime = FMath::Max(
			UE_DOUBLE_SMALL_NUMBER,
			CurrentTime + static_cast<double>(Duration));
		Entry->SavedRemainingTimeSeconds = Duration;
		Entry->bHasSavedDeadline = true;
	}

	void CaptureQuestSaveData(
		const TArray<FSDQ_QuestStateEntry>& SourceActiveQuests,
		const TArray<FSDQ_CompletedQuest>& SourceCompletedQuests,
		const UWorld* World,
		TArray<FSDQ_QuestStateEntry>& OutActiveQuests,
		TArray<FSDQ_CompletedQuest>& OutCompletedQuests)
	{
		OutActiveQuests = SourceActiveQuests;
		OutCompletedQuests = SourceCompletedQuests;
		const double CurrentTime = GetServerQuestTimeSeconds(World);
		USDQ_NarrativeSubsystem* Subsystem = Private::GetNarrativeSubsystem(World);

		for (FSDQ_QuestStateEntry& Entry : OutActiveQuests)
		{
			if (USDQ_QuestAsset* QuestAsset = Entry.TryGetLoadedQuestAsset(World))
			{
				NormalizeQuestEntryIdentity(Entry, QuestAsset);
				if (Subsystem) Subsystem->RegisterQuestAssetGuid(QuestAsset);
			}
			Entry.bHasSavedDeadline = (Entry.StageDeadlineServerTime > 0.0);
			Entry.SavedRemainingTimeSeconds = SDQ_ComputeQuestRemainingTimeSeconds(
				Entry.StageDeadlineServerTime,
				CurrentTime);
			Entry.StageDeadlineServerTime = 0.0;
			Entry.ActiveObjectives.Reset();
			Entry.CachedQuestAsset = nullptr;
			Entry.LastSyncedStageTag = FGameplayTag();
		}

		for (FSDQ_CompletedQuest& CompletedQuest : OutCompletedQuests)
		{
			if (USDQ_QuestAsset* QuestAsset = CompletedQuest.TryGetLoadedQuestAsset(World))
			{
				NormalizeCompletedQuestIdentity(CompletedQuest, QuestAsset);
				if (Subsystem) Subsystem->RegisterQuestAssetGuid(QuestAsset);
			}
			CompletedQuest.CachedQuestAsset = nullptr;
		}
	}
}
