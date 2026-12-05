// Copyright @Xilan

#include "Actors/SDQ_QuestLocationVolume.h"
#include "Components/BoxComponent.h"
#include "Components/SDQ_WorldQuestComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "Modules/SDQ_QuestObjectives.h"
#include "Settings/SDQ_DeveloperSettings.h"
#include "Subsystems/SDQ_NarrativeSubsystem.h"

ASDQ_QuestLocationVolume::ASDQ_QuestLocationVolume()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = false;

	CollisionBox = CreateDefaultSubobject<UBoxComponent>(TEXT("CollisionBox"));
	RootComponent = CollisionBox;
	CollisionBox->SetCollisionProfileName(TEXT("Trigger"));
	CollisionBox->SetGenerateOverlapEvents(true);
}

void ASDQ_QuestLocationVolume::BeginPlay()
{
	Super::BeginPlay();

	if (HasAuthority() && CollisionBox)
	{
		CollisionBox->OnComponentBeginOverlap.AddDynamic(this, &ASDQ_QuestLocationVolume::OnOverlapBegin);
		CollisionBox->OnComponentEndOverlap.AddDynamic(this, &ASDQ_QuestLocationVolume::OnOverlapEnd);
	}
}

bool ASDQ_QuestLocationVolume::IsConsumedForQuest(const FGuid& QuestGuid) const
{
	if (bConsumed) return true;
	return QuestGuid.IsValid() && ConsumedQuestGuids.Contains(QuestGuid);
}

bool ASDQ_QuestLocationVolume::IsPawnCurrentlyOverlapping(const APawn* Pawn) const
{
	if (bConsumed || !IsValid(Pawn) || !CollisionBox) return false;
	return CollisionBox->IsOverlappingActor(Pawn);
}

void ASDQ_QuestLocationVolume::OnOverlapBegin(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
	UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
	if (!USDQ_DeveloperSettings::GetActiveConfig().bEnableLocationVolumes) return;
	if (!HasAuthority() || bConsumed || !IsValid(OtherActor)) return;

	APawn* Pawn = Cast<APawn>(OtherActor);
	if (!Pawn || !Pawn->IsPlayerControlled()) return;

	// Prune stale weak entries and deduplicate multi-component overlaps from the same Pawn.
	for (auto It = OverlappingPawns.CreateIterator(); It; ++It)
	{
		if (!It->IsValid()) It.RemoveCurrent();
	}
	if (OverlappingPawns.Contains(Pawn)) return;
	OverlappingPawns.Add(Pawn);

	if (UGameInstance* GI = GetGameInstance())
	{
		if (USDQ_NarrativeSubsystem* Subsystem = GI->GetSubsystem<USDQ_NarrativeSubsystem>())
		{
			Subsystem->BroadcastReachLocation(Pawn, this, LocationTag);
		}
	}
}

void ASDQ_QuestLocationVolume::OnOverlapEnd(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
	UPrimitiveComponent* OtherComp, int32 OtherBodyIndex)
{
	if (!HasAuthority() || !OtherActor) return;

	APawn* Pawn = Cast<APawn>(OtherActor);
	if (!Pawn) return;

	if (!CollisionBox || !CollisionBox->IsOverlappingActor(Pawn))
	{
		OverlappingPawns.Remove(Pawn);
	}
}

void ASDQ_QuestLocationVolume::ConsumeVolume()
{
	if (!HasAuthority() || !bDestroyOnOverlap) return;

	bConsumed = true;
	if (CollisionBox) CollisionBox->SetGenerateOverlapEvents(false);
	Destroy();
}

void ASDQ_QuestLocationVolume::ConsumeVolumeForQuest(const FGuid& QuestGuid)
{
	if (!HasAuthority() || !bDestroyOnOverlap) return;

	if (QuestGuid.IsValid())
	{
		ConsumedQuestGuids.Add(QuestGuid);
	}

	if (QuestGuid.IsValid() && LocationTag.IsValid())
	{
		if (const UWorld* World = GetWorld())
		{
			if (const AGameStateBase* GS = World->GetGameState())
			{
				if (const USDQ_WorldQuestComponent* WQC = GS->FindComponentByClass<USDQ_WorldQuestComponent>())
				{
					for (const FSDQ_QuestStateEntry& Entry : WQC->ActiveQuests.Items)
					{
						if (Entry.QuestGuid == QuestGuid || ConsumedQuestGuids.Contains(Entry.QuestGuid)) continue;
						for (const USDQ_QuestObjective* Obj : Entry.ActiveObjectives)
						{
							const UQuestObjective_ReachLocation* ReachObj = Cast<UQuestObjective_ReachLocation>(Obj);
							if (ReachObj && !ReachObj->IsCompleted() &&
								ReachObj->GetTargetLocationTag().IsValid() &&
								LocationTag.MatchesTag(ReachObj->GetTargetLocationTag()))
							{
								return;
							}
						}
					}
				}
			}
		}
	}

	bConsumed = true;
	if (CollisionBox) CollisionBox->SetGenerateOverlapEvents(false);
	Destroy();
}
