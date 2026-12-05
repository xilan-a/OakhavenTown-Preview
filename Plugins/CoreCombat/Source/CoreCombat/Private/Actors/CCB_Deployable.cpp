// Copyright Cooker Game. All Rights Reserved.

#include "Actors/CCB_Deployable.h"
#include "Components/CCB_StateTagsComponent.h"
#include "Types/CCB_Tags.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "Net/UnrealNetwork.h"

namespace
{
	TMap<TWeakObjectPtr<UWorld>, TArray<TWeakObjectPtr<ACCB_Deployable>>> GDeployablesByWorld;

	FGenericTeamId ResolveActorTeamId(const AActor* Candidate)
	{
		if (!IsValid(Candidate)) return FGenericTeamId::NoTeam;
		if (const IGenericTeamAgentInterface* DirectAgent = Cast<IGenericTeamAgentInterface>(Candidate))
		{
			return DirectAgent->GetGenericTeamId();
		}
		if (const APawn* Pawn = Cast<APawn>(Candidate))
		{
			if (const IGenericTeamAgentInterface* ControllerAgent = Cast<IGenericTeamAgentInterface>(Pawn->GetController()))
			{
				return ControllerAgent->GetGenericTeamId();
			}
		}
		return FGenericTeamId::NoTeam;
	}
}

ACCB_Deployable::ACCB_Deployable()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	SetReplicateMovement(false);

	IntegrityComponent = CreateDefaultSubobject<UCCB_DeployableIntegrity>(TEXT("IntegrityComponent"));
}

void ACCB_Deployable::BeginPlay()
{
	Super::BeginPlay();

	if (IntegrityComponent)
	{
		IntegrityComponent->OnDeployableDestroyed.AddUniqueDynamic(this, &ACCB_Deployable::HandleIntegrityDestroyed);
	}

	if (!HasAuthority())
	{
		SetActorTickEnabled(false);
		return;
	}

	if (!OwnerActor.IsValid())
	{
		if (AActor* SpawnOwner = GetOwner()) OwnerActor = SpawnOwner;
		else if (AActor* SpawnInstigator = GetInstigator()) OwnerActor = SpawnInstigator;
	}

	if (TeamId == FGenericTeamId::NoTeam)
	{
		TeamId = ResolveActorTeamId(OwnerActor.Get());
	}

	if (AActor* CurrentOwner = OwnerActor.Get())
	{
		CachedOwnerStateTags = CurrentOwner->FindComponentByClass<UCCB_StateTagsComponent>();
	}

	if (UWorld* World = GetWorld())
	{
		for (auto It = GDeployablesByWorld.CreateIterator(); It; ++It)
		{
			if (!It.Key().IsValid()) It.RemoveCurrent();
		}
		GDeployablesByWorld.FindOrAdd(World).AddUnique(this);
	}
	EnforceMaxAllowedPerOwner();

	if (!bIsArmed && ArmingTimeSeconds <= 0.0f)
	{
		bIsArmed = true;
		OnDeployableArmed.Broadcast();
		ForceNetUpdate();
	}

	if (bIsArmed && LifespanSeconds <= 0.0f && !bDestroyOnOwnerDeath)
	{
		SetActorTickEnabled(false);
	}
}

void ACCB_Deployable::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (IntegrityComponent)
	{
		IntegrityComponent->OnDeployableDestroyed.RemoveDynamic(this, &ACCB_Deployable::HandleIntegrityDestroyed);
	}
	if (UWorld* World = GetWorld())
	{
		if (TArray<TWeakObjectPtr<ACCB_Deployable>>* List = GDeployablesByWorld.Find(World))
		{
			List->RemoveAll([this](const TWeakObjectPtr<ACCB_Deployable>& Entry)
			{
				return !Entry.IsValid() || Entry.Get() == this;
			});
			if (List->IsEmpty()) GDeployablesByWorld.Remove(World);
		}
	}
	Super::EndPlay(EndPlayReason);
}

void ACCB_Deployable::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!HasAuthority())
	{
		SetActorTickEnabled(false);
		return;
	}

	// 布防计时
	if (!bIsArmed)
	{
		ElapsedArmingSeconds += DeltaSeconds;
		if (ElapsedArmingSeconds >= ArmingTimeSeconds)
		{
			bIsArmed = true;
			OnDeployableArmed.Broadcast();
			ForceNetUpdate();
		}
	}

	// 生命周期计时
	if (LifespanSeconds > 0.0f)
	{
		ElapsedLifespanSeconds += DeltaSeconds;
		if (ElapsedLifespanSeconds >= LifespanSeconds)
		{
			Destroy();
			return;
		}
	}

	// 所有者阵亡/无效性清理
	if (bDestroyOnOwnerDeath)
	{
		if (OwnerActor.IsStale())
		{
			Destroy();
			return;
		}
		if (AActor* CurrentOwner = OwnerActor.Get())
		{
			if (!CachedOwnerStateTags.IsValid())
			{
				CachedOwnerStateTags = CurrentOwner->FindComponentByClass<UCCB_StateTagsComponent>();
			}
			if (const UCCB_StateTagsComponent* StateTags = CachedOwnerStateTags.Get())
			{
				if (StateTags->HasTag(CCB_Tags::State_Dead))
				{
					Destroy();
					return;
				}
			}
		}
	}

	if (bIsArmed && LifespanSeconds <= 0.0f && !bDestroyOnOwnerDeath)
	{
		SetActorTickEnabled(false);
	}
}

FCCB_DamageResult ACCB_Deployable::ReceiveDamage(const FCCB_DamagePacket& Packet)
{
	FCCB_DamageResult Result;
	if (!HasAuthority() || !IntegrityComponent) return Result;

	AActor* InstigatorActor = Cast<AActor>(Packet.Instigator.Get());
	const float Dealt = IntegrityComponent->TakeDamage(Packet.Amount, Packet.DamageTypeTag, InstigatorActor);

	Result.bApplied = (Dealt > 0.0f);
	Result.ActualDamage = Dealt;
	Result.bKilled = IntegrityComponent->bIsDestroyed;
	return Result;
}

float ACCB_Deployable::TakeDamage(float DamageAmount, struct FDamageEvent const& DamageEvent, class AController* EventInstigator, AActor* DamageCauser)
{
	(void)DamageEvent;
	if (!HasAuthority() || !IntegrityComponent) return 0.0f;
	AActor* InstigatorActor = EventInstigator ? EventInstigator->GetPawn() : DamageCauser;
	return IntegrityComponent->TakeDamage(DamageAmount, FGameplayTag::EmptyTag, InstigatorActor);
}

void ACCB_Deployable::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(ACCB_Deployable, bIsArmed);
	DOREPLIFETIME(ACCB_Deployable, TeamId);
}

void ACCB_Deployable::OnRep_IsArmed()
{
	if (bIsArmed) OnDeployableArmed.Broadcast();
}

void ACCB_Deployable::HandleIntegrityDestroyed(AActor* InInstigator)
{
	if (!HasAuthority()) return;
	TriggerDetonation(InInstigator);
}

bool ACCB_Deployable::IsOperationalForInteraction() const
{
	if (bHasDetonated) return false;
	if (IntegrityComponent && (IntegrityComponent->bIsDestroyed || IntegrityComponent->bIsDisabled)) return false;
	return true;
}

bool ACCB_Deployable::IsActorOwnerOrAlly(const AActor* Candidate) const
{
	if (!IsValid(Candidate)) return false;
	if (OwnerActor.IsValid() && Candidate == OwnerActor.Get()) return true;
	if (TeamId != FGenericTeamId::NoTeam)
	{
		const FGenericTeamId CandidateTeam = ResolveActorTeamId(Candidate);
		if (CandidateTeam == TeamId) return true;
	}
	return false;
}

bool ACCB_Deployable::IsActorWithinInteractionRange(const AActor* Candidate) const
{
	if (!IsValid(Candidate)) return false;
	if (MaxInteractionDistance <= 0.0f) return true;
	return FVector::DistSquared(GetActorLocation(), Candidate->GetActorLocation()) <= FMath::Square(MaxInteractionDistance);
}

void ACCB_Deployable::EnforceMaxAllowedPerOwner()
{
	if (!HasAuthority() || MaxAllowedPerOwner <= 0) return;
	AActor* CurrentOwner = OwnerActor.Get();
	UWorld* World = GetWorld();
	if (!CurrentOwner || !World) return;

	TArray<TWeakObjectPtr<ACCB_Deployable>>* List = GDeployablesByWorld.Find(World);
	if (!List) return;

	TArray<ACCB_Deployable*> MatchingDeployables;
	for (const TWeakObjectPtr<ACCB_Deployable>& Entry : *List)
	{
		ACCB_Deployable* Candidate = Entry.Get();
		if (!IsValid(Candidate) || Candidate->IsActorBeingDestroyed()) continue;
		if (Candidate->OwnerActor.Get() != CurrentOwner) continue;
		const bool bSameType = DeployableTypeTag.IsValid()
			? Candidate->DeployableTypeTag.MatchesTagExact(DeployableTypeTag)
			: (Candidate->GetClass() == GetClass());
		if (bSameType) MatchingDeployables.Add(Candidate);
	}

	const int32 ExcessCount = MatchingDeployables.Num() - MaxAllowedPerOwner;
	for (int32 i = 0; i < ExcessCount; ++i)
	{
		if (MatchingDeployables[i] != this) MatchingDeployables[i]->Destroy();
	}
}

bool ACCB_Deployable::RequestDisarm(AActor* InInstigator)
{
	if (!HasAuthority() || !bIsArmed || bHasDetonated) return false;
	if (IntegrityComponent && IntegrityComponent->bIsDestroyed) return false;
	if (!IsValid(InInstigator) || !IsActorWithinInteractionRange(InInstigator)) return false;

	OnDeployableInteraction.Broadcast(FName(TEXT("Disarmed")), InInstigator);
	Destroy();
	return true;
}

bool ACCB_Deployable::RequestRetrieve(AActor* InInstigator)
{
	if (!HasAuthority() || bHasDetonated) return false;
	if (IntegrityComponent && IntegrityComponent->bIsDestroyed) return false;
	if (!IsValid(InInstigator) || !IsActorOwnerOrAlly(InInstigator) || !IsActorWithinInteractionRange(InInstigator)) return false;

	OnDeployableInteraction.Broadcast(FName(TEXT("Retrieved")), InInstigator);
	Destroy();
	return true;
}

bool ACCB_Deployable::RequestHack(AActor* InInstigator, uint8 NewTeamId)
{
	if (!HasAuthority() || bHasDetonated) return false;
	if (IntegrityComponent && IntegrityComponent->bIsDestroyed) return false;
	if (!IsValid(InInstigator) || !IsActorWithinInteractionRange(InInstigator)) return false;

	const FGenericTeamId TargetTeam(NewTeamId);
	if (OwnerActor.Get() == InInstigator && TeamId == TargetTeam) return false;

	TeamId = TargetTeam;
	OwnerActor = InInstigator;
	CachedOwnerStateTags = InInstigator->FindComponentByClass<UCCB_StateTagsComponent>();
	ForceNetUpdate();
	OnDeployableInteraction.Broadcast(FName(TEXT("Hacked")), InInstigator);
	return true;
}

bool ACCB_Deployable::RequestRemoteDetonate(AActor* InInstigator)
{
	if (!HasAuthority() || !bIsArmed || !IsOperationalForInteraction()) return false;
	if (!IsValid(InInstigator)) return false;
	if (!OwnerActor.IsValid() || OwnerActor.Get() != InInstigator) return false;

	TriggerDetonation(InInstigator);
	return true;
}

void ACCB_Deployable::TriggerDetonation(AActor* InInstigator)
{
	if (!HasAuthority() || bHasDetonated) return;
	// EMP 禁用状态下阻止主动/遥控引爆，但被火力摧毁时仍允许触发销毁引爆
	if (IntegrityComponent && IntegrityComponent->bIsDisabled && !IntegrityComponent->bIsDestroyed) return;

	bHasDetonated = true;
	OnDeployableDetonated.Broadcast(InInstigator);
	Destroy();
}
