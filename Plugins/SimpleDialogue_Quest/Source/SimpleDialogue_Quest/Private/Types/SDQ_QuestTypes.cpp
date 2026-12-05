// Copyright @Xilan

#include "Types/SDQ_QuestTypes.h"
#include "Types/SDQ_DialogueCondition.h"
#include "Solvers/SDQ_DialogueResolverHelpers.h"
#include "Components/SDQ_WorldQuestComponent.h"
#include "Components/SDQ_PlayerQuestComponent.h"
#include "Subsystems/SDQ_NarrativeSubsystem.h"
#include "Data/SDQ_QuestAsset.h"
#include "Engine/AssetManager.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "UObject/UObjectIterator.h"

namespace SDQQuestTypesPrivate
{
	USDQ_NarrativeSubsystem* GetNarrativeSubsystem(const UWorld* World)
	{
		if (!World) return nullptr;
		UGameInstance* GameInstance = World->GetGameInstance();
		return GameInstance ? GameInstance->GetSubsystem<USDQ_NarrativeSubsystem>() : nullptr;
	}

	USDQ_QuestAsset* TryResolveLoadedAsset(
		const TSoftObjectPtr<USDQ_QuestAsset>& SoftAsset,
		const FGuid& QuestGuid,
		const TObjectPtr<USDQ_QuestAsset>& CachedAsset,
		const UWorld* World)
	{
		if (IsValid(CachedAsset)) return CachedAsset.Get();
		if (USDQ_QuestAsset* Loaded = SoftAsset.Get()) return Loaded;

		if (QuestGuid.IsValid())
		{
			if (USDQ_NarrativeSubsystem* Subsystem = GetNarrativeSubsystem(World))
			{
				if (USDQ_QuestAsset* CachedByGuid = Subsystem->FindCachedQuestAssetByGuid(QuestGuid)) return CachedByGuid;
			}
		}

		return nullptr;
	}

	void RegisterLoadedQuestAsset(USDQ_QuestAsset* Asset, const UWorld* World)
	{
		if (!IsValid(Asset)) return;
		if (USDQ_NarrativeSubsystem* Subsystem = GetNarrativeSubsystem(World))
		{
			Subsystem->RegisterQuestAssetGuid(Asset);
		}
	}

	void DispatchReplicatedQuestAddOrChange(
		FSDQ_QuestStateEntry& Entry,
		const FSDQ_QuestStateArray& InArraySerializer)
	{
		USDQ_WorldQuestComponent* WorldComp = InArraySerializer.OwningComponent;
		USDQ_PlayerQuestComponent* PlayerComp = InArraySerializer.OwningPlayerComponent;
		if (!WorldComp && !PlayerComp) return;

		const UWorld* World = WorldComp ? WorldComp->GetWorld() : PlayerComp->GetWorld();
		if (USDQ_QuestAsset* Loaded = Entry.TryGetLoadedQuestAsset(World))
		{
			Entry.CachedQuestAsset = Loaded;
			RegisterLoadedQuestAsset(Loaded, World);
			if (WorldComp)
			{
				WorldComp->SyncClientObjectives(&Entry);
				WorldComp->OnQuestUpdated.Broadcast(Loaded);
			}
			else if (PlayerComp)
			{
				PlayerComp->HandleReplicatedQuestAddOrChange(Entry);
			}
			return;
		}

		if (Entry.QuestAsset.IsNull()) return;

		const TSoftObjectPtr<USDQ_QuestAsset> AssetRef = Entry.QuestAsset;
		const FGuid EntryGuid = Entry.QuestGuid;
		const TWeakObjectPtr<USDQ_WorldQuestComponent> WeakWorldComp = WorldComp;
		const TWeakObjectPtr<USDQ_PlayerQuestComponent> WeakPlayerComp = PlayerComp;

		FStreamableManager& Manager = UAssetManager::GetStreamableManager();
		Manager.RequestAsyncLoad(
			Entry.QuestAsset.ToSoftObjectPath(),
			FStreamableDelegate::CreateLambda([WeakWorldComp, WeakPlayerComp, AssetRef, EntryGuid]()
			{
				USDQ_QuestAsset* LoadedAsset = AssetRef.Get();
				if (!IsValid(LoadedAsset)) return;

				if (USDQ_WorldQuestComponent* WQC = WeakWorldComp.Get())
				{
					RegisterLoadedQuestAsset(LoadedAsset, WQC->GetWorld());
					for (FSDQ_QuestStateEntry& ActiveEntry : WQC->ActiveQuests.Items)
					{
						if ((EntryGuid.IsValid() && ActiveEntry.QuestGuid == EntryGuid) || ActiveEntry.QuestAsset == AssetRef)
						{
							ActiveEntry.CachedQuestAsset = LoadedAsset;
							WQC->SyncClientObjectives(&ActiveEntry);
							break;
						}
					}
					WQC->OnQuestUpdated.Broadcast(LoadedAsset);
				}
				else if (USDQ_PlayerQuestComponent* PQC = WeakPlayerComp.Get())
				{
					RegisterLoadedQuestAsset(LoadedAsset, PQC->GetWorld());
					for (FSDQ_QuestStateEntry& ActiveEntry : PQC->ActivePersonalQuests.Items)
					{
						if ((EntryGuid.IsValid() && ActiveEntry.QuestGuid == EntryGuid) || ActiveEntry.QuestAsset == AssetRef)
						{
							ActiveEntry.CachedQuestAsset = LoadedAsset;
							PQC->HandleReplicatedQuestAddOrChange(ActiveEntry);
							break;
						}
					}
				}
			}));
	}
}

bool SDQ_AreQuestConditionsSatisfied(
	const TArray<FInstancedStruct>& Conditions,
	UObject* ContextObject)
{
	const FSDQ_NarrativeExecutionContext Context = SDQ_DialogueResolvers::BuildExecutionContextFromObject(ContextObject);
	for (const FInstancedStruct& ConditionStruct : Conditions)
	{
		if (!ConditionStruct.IsValid()) return false;

		const FSDQ_DialogueConditionBase* Condition =
			ConditionStruct.GetPtr<FSDQ_DialogueConditionBase>();
		if (!Condition || !Condition->IsSatisfied(Context)) return false;
	}

	return true;
}

float SDQ_ComputeQuestRemainingTimeSeconds(
	double DeadlineServerTime,
	double CurrentServerTime)
{
	if (DeadlineServerTime <= 0.0) return 0.0f;
	return static_cast<float>(FMath::Max(0.0, DeadlineServerTime - CurrentServerTime));
}

USDQ_QuestAsset* FSDQ_CompletedQuest::TryGetLoadedQuestAsset(const UWorld* World) const
{
	USDQ_QuestAsset* Resolved = SDQQuestTypesPrivate::TryResolveLoadedAsset(QuestAsset, QuestGuid, CachedQuestAsset, World);
	if (Resolved) const_cast<FSDQ_CompletedQuest*>(this)->CachedQuestAsset = Resolved;
	return Resolved;
}

USDQ_QuestAsset* FSDQ_CompletedQuest::GetQuestAsset() const
{
	if (USDQ_QuestAsset* Loaded = TryGetLoadedQuestAsset(nullptr)) return Loaded;

	if (QuestGuid.IsValid())
	{
		for (TObjectIterator<USDQ_QuestAsset> It; It; ++It)
		{
			if (IsValid(*It) && (It->QuestGuid == QuestGuid || It->GetStableQuestGuid() == QuestGuid))
			{
				const_cast<FSDQ_CompletedQuest*>(this)->CachedQuestAsset = *It;
				return *It;
			}
		}
	}
	if (!QuestAsset.IsNull())
	{
		if (USDQ_QuestAsset* SyncLoaded = QuestAsset.LoadSynchronous())
		{
			const_cast<FSDQ_CompletedQuest*>(this)->CachedQuestAsset = SyncLoaded;
			return SyncLoaded;
		}
	}
	return nullptr;
}

USDQ_QuestAsset* FSDQ_QuestStateEntry::TryGetLoadedQuestAsset(const UWorld* World) const
{
	USDQ_QuestAsset* Resolved = SDQQuestTypesPrivate::TryResolveLoadedAsset(QuestAsset, QuestGuid, CachedQuestAsset, World);
	if (Resolved) const_cast<FSDQ_QuestStateEntry*>(this)->CachedQuestAsset = Resolved;
	return Resolved;
}

USDQ_QuestAsset* FSDQ_QuestStateEntry::GetQuestAsset() const
{
	if (USDQ_QuestAsset* Loaded = TryGetLoadedQuestAsset(nullptr)) return Loaded;

	if (QuestGuid.IsValid())
	{
		for (TObjectIterator<USDQ_QuestAsset> It; It; ++It)
		{
			if (IsValid(*It) && (It->QuestGuid == QuestGuid || It->GetStableQuestGuid() == QuestGuid))
			{
				const_cast<FSDQ_QuestStateEntry*>(this)->CachedQuestAsset = *It;
				return *It;
			}
		}
	}
	if (!QuestAsset.IsNull())
	{
		if (USDQ_QuestAsset* SyncLoaded = QuestAsset.LoadSynchronous())
		{
			const_cast<FSDQ_QuestStateEntry*>(this)->CachedQuestAsset = SyncLoaded;
			return SyncLoaded;
		}
	}
	return nullptr;
}

void FSDQ_QuestStateEntry::PreReplicatedRemove(const struct FSDQ_QuestStateArray& InArraySerializer)
{
	if (InArraySerializer.OwningComponent)
	{
		InArraySerializer.OwningComponent->HandleReplicatedQuestRemove(*this);
	}
	else if (InArraySerializer.OwningPlayerComponent)
	{
		InArraySerializer.OwningPlayerComponent->HandleReplicatedQuestRemove(*this);
	}
}

void FSDQ_QuestStateEntry::PostReplicatedAdd(const struct FSDQ_QuestStateArray& InArraySerializer)
{
	SDQQuestTypesPrivate::DispatchReplicatedQuestAddOrChange(*this, InArraySerializer);
}

void FSDQ_QuestStateEntry::PostReplicatedChange(const struct FSDQ_QuestStateArray& InArraySerializer)
{
	SDQQuestTypesPrivate::DispatchReplicatedQuestAddOrChange(*this, InArraySerializer);
}
