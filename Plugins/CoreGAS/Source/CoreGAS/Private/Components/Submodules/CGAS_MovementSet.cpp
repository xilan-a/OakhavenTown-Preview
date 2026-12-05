// Copyright Cooker. All Rights Reserved.

#include "Components/Submodules/CGAS_MovementSet.h"
#include "Settings/CGAS_DeveloperSettings.h"
#include "Net/UnrealNetwork.h"
#include "AbilitySystemComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"

UCGAS_MovementSet::UCGAS_MovementSet()
{
	InitMoveSpeed(600.f);
}

void UCGAS_MovementSet::PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue)
{
	Super::PreAttributeChange(Attribute, NewValue);

	if (Attribute == GetMoveSpeedAttribute())
	{
		NewValue = FMath::IsFinite(NewValue) ? FMath::Max(NewValue, 0.0f) : 0.0f;
	}
}

void UCGAS_MovementSet::PreAttributeBaseChange(const FGameplayAttribute& Attribute, float& NewValue) const
{
	Super::PreAttributeBaseChange(Attribute, NewValue);

	if (Attribute == GetMoveSpeedAttribute())
	{
		NewValue = FMath::IsFinite(NewValue) ? FMath::Max(NewValue, 0.0f) : 0.0f;
	}
}

void UCGAS_MovementSet::PostAttributeChange(const FGameplayAttribute& Attribute, float OldValue, float NewValue)
{
	Super::PostAttributeChange(Attribute, OldValue, NewValue);

	if (Attribute == GetMoveSpeedAttribute())
	{
		UpdateCharacterMovementSpeed(NewValue);
		OnMoveSpeedChanged.Broadcast(nullptr, NewValue - OldValue, OldValue, NewValue);
	}
}

UCharacterMovementComponent* UCGAS_MovementSet::ResolveCharacterMovement() const
{
	const UAbilitySystemComponent* ASC = GetOwningAbilitySystemComponent();
	if (!ASC) return nullptr;

	AActor* Avatar = ASC->GetAvatarActor();
	if (!Avatar)
	{
		Avatar = ASC->GetOwnerActor();
	}
	if (!Avatar) return nullptr;

	if (const ACharacter* Char = Cast<ACharacter>(Avatar))
	{
		return Char->GetCharacterMovement();
	}

	return Avatar->FindComponentByClass<UCharacterMovementComponent>();
}

void UCGAS_MovementSet::UpdateCharacterMovementSpeed(float NewSpeed)
{
	if (!UCGAS_DeveloperSettings::GetActiveConfig().bEnableMovementSpeedSync) return;
	UCharacterMovementComponent* MoveComp = ResolveCharacterMovement();
	if (!MoveComp) return;

	MoveComp->MaxWalkSpeed = FMath::Max(NewSpeed, 0.0f);
}

void UCGAS_MovementSet::SyncMovementSpeedToAvatar()
{
	UpdateCharacterMovementSpeed(GetMoveSpeed());
}

void UCGAS_MovementSet::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION_NOTIFY(UCGAS_MovementSet, MoveSpeed, COND_None, REPNOTIFY_Always);
}

void UCGAS_MovementSet::OnRep_MoveSpeed(const FGameplayAttributeData& OldMoveSpeed)
{
	CGAS_ATTRIBUTE_REPNOTIFY(UCGAS_MovementSet, MoveSpeed, OldMoveSpeed);
	UpdateCharacterMovementSpeed(MoveSpeed.GetCurrentValue());
}
