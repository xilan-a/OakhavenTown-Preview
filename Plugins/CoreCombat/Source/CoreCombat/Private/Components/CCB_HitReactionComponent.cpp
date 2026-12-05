// Copyright Epic Games, Inc. All Rights Reserved.

#include "Components/CCB_HitReactionComponent.h"
#include "Settings/CCB_DeveloperSettings.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/CCB_CombatComponent.h"
#include "Components/CCB_StateTagsComponent.h"
#include "Types/CCB_Tags.h"
#include "Engine/Engine.h"
#include "Engine/StreamableManager.h"
#include "Engine/AssetManager.h"
#include "GameFramework/Character.h"
#include "Data/CCB_HitReactionProfile.h"
#include "Types/CCB_DirectionalHitReactionTypes.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

namespace
{
	UAnimMontage* LoadReactionMontage(const TSoftObjectPtr<UAnimMontage>& MontageSoftPtr)
	{
		if (MontageSoftPtr.IsNull()) return nullptr;
		if (MontageSoftPtr.IsValid()) return MontageSoftPtr.Get();
		return MontageSoftPtr.LoadSynchronous();
	}
}

UCCB_HitReactionComponent::UCCB_HitReactionComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UCCB_HitReactionComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UCCB_HitReactionComponent, CurrentPoise);
	DOREPLIFETIME(UCCB_HitReactionComponent, MaxPoise);
}

void UCCB_HitReactionComponent::BeginPlay()
{
	Super::BeginPlay();
	if (!GetOwner() || GetOwner()->HasAuthority())
	{
		CurrentPoise = MaxPoise;
	}
	PreloadReactionMontages();
}

void UCCB_HitReactionComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopPoiseRecovery();
	if (MontagePreloadHandle.IsValid())
	{
		MontagePreloadHandle->ReleaseHandle();
		MontagePreloadHandle.Reset();
	}
	Super::EndPlay(EndPlayReason);
}

float UCCB_HitReactionComponent::GetCurrentFlinch() const
{
	const UWorld* World = GetWorld();
	const double CurrentTime = World ? World->GetTimeSeconds() : LastFlinchUpdateTime;
	return ComputeDecayedFlinch(CurrentTime);
}

float UCCB_HitReactionComponent::ComputeDecayedFlinch(double CurrentTimeSeconds) const
{
	if (CurrentFlinch <= 0.0f || !HitReactionProfile || LastFlinchUpdateTime < 0.0) return FMath::Max(CurrentFlinch, 0.0f);
	const double Elapsed = FMath::Max(CurrentTimeSeconds - LastFlinchUpdateTime, 0.0);
	const float DecayRate = FMath::Max(HitReactionProfile->FlinchDecayRate, 0.0f);
	return FMath::Max(0.0f, CurrentFlinch - static_cast<float>(Elapsed) * DecayRate);
}

bool UCCB_HitReactionComponent::RequestHitReaction(const FCCB_HitReactionRequest& Request)
{
	if (!UCCB_DeveloperSettings::GetActiveConfigForWorld(GetWorld()).PresentationAndFeel.bEnableHitReactionsAndPoise) return false;
	if (!GetOwner() || !GetOwner()->HasAuthority()) return false;

	UAnimMontage* SelectedMontage = nullptr;
	if (HitReactionProfile)
	{
		switch (Request.Type)
		{
		case ECCB_HitReactionType::Stagger:
		case ECCB_HitReactionType::Knockdown:
			SelectedMontage = LoadReactionMontage(HitReactionProfile->StaggerMontage);
			break;
		case ECCB_HitReactionType::Knockback:
			SelectedMontage = LoadReactionMontage(HitReactionProfile->HeavyHitMontage);
			break;
		case ECCB_HitReactionType::Flinch:
		default:
			SelectedMontage = LoadReactionMontage(HitReactionProfile->LightHitMontage);
			break;
		}
	}

	if (SelectedMontage)
	{
		MulticastPlayHitReaction(SelectedMontage);
	}

	return true;
}

bool UCCB_HitReactionComponent::RequestKnockback(const FVector& Direction, float Magnitude, TWeakObjectPtr<UObject> Instigator)
{
	(void)Instigator;
	if (!UCCB_DeveloperSettings::GetActiveConfigForWorld(GetWorld()).PresentationAndFeel.bEnableHitReactionsAndPoise) return false;
	if (!GetOwner() || !GetOwner()->HasAuthority()) return false;
	if (Direction.ContainsNaN() || Direction.IsNearlyZero() || !FMath::IsFinite(Magnitude) || Magnitude <= 0.0f) return false;

	if (ACharacter* CharOwner = Cast<ACharacter>(GetOwner()))
	{
		CharOwner->LaunchCharacter(Direction.GetSafeNormal() * Magnitude, true, true);
		return true;
	}
	return false;
}

void UCCB_HitReactionComponent::HandleCombatImpact(
	const FHitResult& HitResult,
	const float HealthDamage,
	const float PoiseDamage)
{
	if (!UCCB_DeveloperSettings::GetActiveConfigForWorld(GetWorld()).PresentationAndFeel.bEnableHitReactionsAndPoise) return;
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;
	if (!FMath::IsFinite(HealthDamage) || !FMath::IsFinite(PoiseDamage)) return;

	MaintainPoiseAfterImpact(PoiseDamage);
	PresentAuthoritativeImpact(HitResult, HealthDamage);
}

void UCCB_HitReactionComponent::HandleDirectionalCombatImpact(
	const FHitResult& HitResult,
	float HealthDamage,
	float PoiseDamage,
	const FVector& IncomingDirection,
	ECCB_HitRegionGroup RegionGroup)
{
	if (!UCCB_DeveloperSettings::GetActiveConfigForWorld(GetWorld()).PresentationAndFeel.bEnableHitReactionsAndPoise) return;
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;
	if (!FMath::IsFinite(HealthDamage) || !FMath::IsFinite(PoiseDamage)) return;

	MaintainPoiseAfterImpact(PoiseDamage);

	if (!HitReactionProfile)
	{
		PresentAuthoritativeImpact(HitResult, HealthDamage);
		return;
	}

	float RelativeAngle = 0.0f;
	const ECCB_HitDirectionSector Sector = FCCB_HitDirectionSolver::ComputeHitDirection4Way(
		GetOwner()->GetActorForwardVector(), IncomingDirection, RelativeAngle);

	ECCB_HitReactionType ReactionType = ECCB_HitReactionType::Flinch;
	const double CurrentTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;

	if (CurrentPoise <= 0.0f)
	{
		ReactionType = ECCB_HitReactionType::Stagger;
	}
	else
	{
		CurrentFlinch = ComputeDecayedFlinch(CurrentTime) + FMath::Max(HealthDamage, 0.0f);
		LastFlinchUpdateTime = CurrentTime;
		if (CurrentFlinch >= HitReactionProfile->FlinchTriggerThreshold)
		{
			if (LastFlinchTriggerTime < 0.0 || (CurrentTime - LastFlinchTriggerTime) >= HitReactionProfile->FlinchCooldownSeconds)
			{
				ReactionType = ECCB_HitReactionType::Flinch;
				CurrentFlinch = 0.0f;
				LastFlinchTriggerTime = CurrentTime;
			}
			else
			{
				return;
			}
		}
		else
		{
			return;
		}
	}

	const FCCB_DirectionalHitReactionEntry* Entry = HitReactionProfile->FindReactionEntry(ReactionType, Sector, RegionGroup);
	if (!Entry)
	{
		PresentAuthoritativeImpact(HitResult, HealthDamage);
		return;
	}

	if (CurrentTime < ReactionEndTime && Entry->Priority < CurrentActivePriority) return;

	CurrentActivePriority = Entry->Priority;
	ReactionEndTime = CurrentTime + Entry->DurationSeconds;

	UAnimMontage* Montage = LoadReactionMontage(Entry->Montage);
	if (Montage)
	{
		MulticastPlayHitReaction(Montage);
	}
	else
	{
		PresentAuthoritativeImpact(HitResult, HealthDamage);
	}
}

void UCCB_HitReactionComponent::PresentAuthoritativeImpact(
	const FHitResult& HitResult,
	const float HealthDamage)
{
	(void)HitResult;
	const bool bPoiseBroken = (CurrentPoise <= 0.0f);
	const bool bHeavyHit = HitReactionProfile
		&& HealthDamage >= FMath::Max(HitReactionProfile->HeavyDamageThreshold, 0.0f);

	UAnimMontage* ReactionMontage = nullptr;
	if (bPoiseBroken)
	{
		ReactionMontage = HitReactionProfile ? LoadReactionMontage(HitReactionProfile->StaggerMontage) : nullptr;
	}
	else if (bHeavyHit)
	{
		ReactionMontage = HitReactionProfile ? LoadReactionMontage(HitReactionProfile->HeavyHitMontage) : nullptr;
	}
	else
	{
		ReactionMontage = HitReactionProfile ? LoadReactionMontage(HitReactionProfile->LightHitMontage) : nullptr;
	}

	if (ReactionMontage)
	{
		MulticastPlayHitReaction(ReactionMontage);
	}
}

void UCCB_HitReactionComponent::MaintainPoiseAfterImpact(float PoiseDamage)
{
	if (!FMath::IsFinite(PoiseDamage)) return;
	const float GlobalPoiseScale = FMath::Max(UCCB_DeveloperSettings::GetActiveConfigForWorld(GetWorld()).DamageAndDefense.GlobalPoiseDamageScale, 0.0f);
	CurrentPoise = FMath::Max(0.0f, CurrentPoise - FMath::Max(0.0f, PoiseDamage * GlobalPoiseScale));
	const bool bBroken = (CurrentPoise <= 0.0f);
	UpdatePoiseBrokenTag(bBroken);
	BeginPoiseRecovery();
	if (AActor* Owner = GetOwner()) Owner->ForceNetUpdate();
}

bool UCCB_HitReactionComponent::UpdatePoiseBrokenTag(bool bBroken)
{
	UCCB_StateTagsComponent* StateTags = ResolveStateTagsComponent();
	if (!StateTags) return bBroken;

	StateTags->SetInternalStateTag(CCB_Tags::State_PoiseBroken, bBroken);
	return bBroken;
}

void UCCB_HitReactionComponent::BeginPoiseRecovery()
{
	UWorld* World = GetWorld();
	if (!World) return;

	World->GetTimerManager().ClearTimer(PoiseRecoveryDelayTimer);
	World->GetTimerManager().ClearTimer(PoiseRecoveryTickTimer);

	if (PoiseRecoveryRate <= KINDA_SMALL_NUMBER || CurrentPoise >= MaxPoise) return;

	World->GetTimerManager().SetTimer(
		PoiseRecoveryDelayTimer,
		this,
		&UCCB_HitReactionComponent::RecoverPoiseTick,
		FMath::Max(PoiseRecoveryDelay, 0.01f),
		false);
}

void UCCB_HitReactionComponent::RecoverPoiseTick()
{
	UWorld* World = GetWorld();
	if (!World) return;
	if (PoiseRecoveryRate <= KINDA_SMALL_NUMBER)
	{
		World->GetTimerManager().ClearTimer(PoiseRecoveryTickTimer);
		return;
	}

	const float SafeTickInterval = FMath::Max(PoiseRecoveryTickInterval, 0.01f);
	CurrentPoise = FMath::Min(MaxPoise, CurrentPoise + PoiseRecoveryRate * SafeTickInterval);

	if (CurrentPoise >= MaxPoise)
	{
		CurrentPoise = MaxPoise;
		UpdatePoiseBrokenTag(false);
		World->GetTimerManager().ClearTimer(PoiseRecoveryTickTimer);
	}
	else
	{
		World->GetTimerManager().SetTimer(
			PoiseRecoveryTickTimer,
			this,
			&UCCB_HitReactionComponent::RecoverPoiseTick,
			SafeTickInterval,
			false);
	}
	if (AActor* Owner = GetOwner()) Owner->ForceNetUpdate();
}

void UCCB_HitReactionComponent::StopPoiseRecovery()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(PoiseRecoveryDelayTimer);
		World->GetTimerManager().ClearTimer(PoiseRecoveryTickTimer);
	}
}

UCCB_StateTagsComponent* UCCB_HitReactionComponent::ResolveStateTagsComponent() const
{
	if (AActor* OwnerActor = GetOwner()) return OwnerActor->FindComponentByClass<UCCB_StateTagsComponent>();
	return nullptr;
}

void UCCB_HitReactionComponent::SetHitReactionProfile(UCCB_HitReactionProfile* NewProfile)
{
	HitReactionProfile = NewProfile;
	PreloadReactionMontages();
}

void UCCB_HitReactionComponent::PreloadReactionMontages()
{
	if (MontagePreloadHandle.IsValid())
	{
		MontagePreloadHandle->ReleaseHandle();
		MontagePreloadHandle.Reset();
	}
	if (IsRunningDedicatedServer() || !HitReactionProfile) return;

	TArray<FSoftObjectPath> AssetsToLoad;
	if (!HitReactionProfile->LightHitMontage.IsNull()) AssetsToLoad.Add(HitReactionProfile->LightHitMontage.ToSoftObjectPath());
	if (!HitReactionProfile->HeavyHitMontage.IsNull()) AssetsToLoad.Add(HitReactionProfile->HeavyHitMontage.ToSoftObjectPath());
	if (!HitReactionProfile->StaggerMontage.IsNull()) AssetsToLoad.Add(HitReactionProfile->StaggerMontage.ToSoftObjectPath());

	for (const FCCB_DirectionalHitReactionEntry& Entry : HitReactionProfile->DirectionalReactions)
	{
		if (!Entry.Montage.IsNull()) AssetsToLoad.Add(Entry.Montage.ToSoftObjectPath());
	}

	if (!AssetsToLoad.IsEmpty() && GEngine && GEngine->AssetManager)
	{
		MontagePreloadHandle = GEngine->AssetManager->GetStreamableManager().RequestAsyncLoad(AssetsToLoad);
	}
}

void UCCB_HitReactionComponent::MulticastPlayHitReaction_Implementation(UAnimMontage* Montage)
{
	if (IsRunningDedicatedServer() || !Montage) return;
	const AActor* OwnerActor = GetOwner();
	if (!IsValid(OwnerActor)) return;
	if (const UWorld* World = OwnerActor->GetWorld(); World && World->GetNetMode() == NM_DedicatedServer) return;

	USkeletalMeshComponent* MeshComp = CCB_ResolveVisualSkeletalMesh(OwnerActor);
	UAnimInstance* AnimInstance = MeshComp ? MeshComp->GetAnimInstance() : nullptr;
	if (AnimInstance && !AnimInstance->Montage_IsPlaying(Montage))
	{
		AnimInstance->Montage_Play(Montage);
	}
}
