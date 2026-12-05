// Copyright Cooker Game. All Rights Reserved.

#include "Components/CCB_DeployableIntegrity.h"
#include "Settings/CCB_DeveloperSettings.h"
#include "Net/UnrealNetwork.h"

UCCB_DeployableIntegrity::UCCB_DeployableIntegrity()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UCCB_DeployableIntegrity::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(UCCB_DeployableIntegrity, MaxHealth);
	DOREPLIFETIME(UCCB_DeployableIntegrity, CurrentHealth);
	DOREPLIFETIME(UCCB_DeployableIntegrity, bIsDestroyed);
	DOREPLIFETIME(UCCB_DeployableIntegrity, bIsDisabled);
}

void UCCB_DeployableIntegrity::OnRep_CurrentHealth()
{
	OnDeployableDamaged.Broadcast(CurrentHealth, MaxHealth, nullptr);
}

void UCCB_DeployableIntegrity::OnRep_IsDestroyed()
{
	if (bIsDestroyed) OnDeployableDestroyed.Broadcast(nullptr);
}

void UCCB_DeployableIntegrity::OnRep_IsDisabled()
{
	OnDisabledStateChanged.Broadcast(bIsDisabled);
}

void UCCB_DeployableIntegrity::BeginPlay()
{
	Super::BeginPlay();
	if (!GetOwner() || GetOwner()->HasAuthority())
	{
		CurrentHealth = MaxHealth;
		bIsDestroyed = false;
		bIsDisabled = false;
	}
}

float UCCB_DeployableIntegrity::TakeDamage(float DamageAmount, const FGameplayTag& DamageTypeTag, AActor* Instigator)
{
	(void)DamageTypeTag;
	AActor* Owner = GetOwner();
	if (Owner && !Owner->HasAuthority()) return 0.0f;
	if (!UCCB_DeveloperSettings::GetActiveConfigForWorld(GetWorld()).TacticalMechanics.bEnableDeployables) return 0.0f;
	if (bIsDestroyed || !FMath::IsFinite(DamageAmount) || DamageAmount <= 0.0f) return 0.0f;

	const float ActualDamage = FMath::Min(CurrentHealth, DamageAmount);
	CurrentHealth -= ActualDamage;

	OnDeployableDamaged.Broadcast(CurrentHealth, MaxHealth, Instigator);

	if (CurrentHealth <= 0.0f)
	{
		CurrentHealth = 0.0f;
		bIsDestroyed = true;
		OnDeployableDestroyed.Broadcast(Instigator);
	}

	if (Owner) Owner->ForceNetUpdate();
	return ActualDamage;
}

void UCCB_DeployableIntegrity::Repair(float RepairAmount)
{
	AActor* Owner = GetOwner();
	if (Owner && !Owner->HasAuthority()) return;
	if (bIsDestroyed || !FMath::IsFinite(RepairAmount) || RepairAmount <= 0.0f) return;

	const float NewHealth = FMath::Min(MaxHealth, CurrentHealth + RepairAmount);
	if (FMath::IsNearlyEqual(NewHealth, CurrentHealth)) return;

	CurrentHealth = NewHealth;
	if (Owner) Owner->ForceNetUpdate();
}

void UCCB_DeployableIntegrity::SetDisabled(bool bInDisabled)
{
	AActor* Owner = GetOwner();
	if (Owner && !Owner->HasAuthority()) return;
	if (bIsDisabled == bInDisabled) return;

	bIsDisabled = bInDisabled;
	OnDisabledStateChanged.Broadcast(bIsDisabled);
	if (Owner) Owner->ForceNetUpdate();
}

void UCCB_DeployableIntegrity::ResetIntegrity()
{
	AActor* Owner = GetOwner();
	if (Owner && !Owner->HasAuthority()) return;

	CurrentHealth = MaxHealth;
	bIsDestroyed = false;
	bIsDisabled = false;
	if (Owner) Owner->ForceNetUpdate();
}
