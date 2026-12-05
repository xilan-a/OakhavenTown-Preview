// Copyright Epic Games, Inc. All Rights Reserved.

#include "Camera/HB_BuildCameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/SceneComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"

AHB_BuildCameraActor::AHB_BuildCameraActor()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = false;
	SetReplicatingMovement(false);

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	SpringArm = CreateDefaultSubobject<USpringArmComponent>(TEXT("SpringArm"));
	SpringArm->SetupAttachment(SceneRoot);
	SpringArm->TargetArmLength = 1500.f;
	SpringArm->bDoCollisionTest = false;
	SpringArm->bUsePawnControlRotation = false;
	SpringArm->bInheritPitch = false;
	SpringArm->bInheritYaw = true;
	SpringArm->bInheritRoll = false;
	SpringArm->SetRelativeRotation(FRotator(-60.f, 0.f, 0.f));

	CameraComponent = CreateDefaultSubobject<UCameraComponent>(TEXT("CameraComponent"));
	CameraComponent->SetupAttachment(SpringArm, USpringArmComponent::SocketName);
	CameraComponent->bAutoActivate = true;
}

void AHB_BuildCameraActor::ActivateForPlayer(APlayerController* PC, float BlendTime, EViewTargetBlendFunction BlendFunction)
{
	if (!PC) return;

	FViewTargetTransitionParams TransitionParams;
	TransitionParams.BlendTime = FMath::Max(0.f, BlendTime);
	TransitionParams.BlendFunction = BlendFunction;
	PC->SetViewTarget(this, TransitionParams);
}

void AHB_BuildCameraActor::DeactivateForPlayer(APlayerController* PC)
{
}

void AHB_BuildCameraActor::ApplyDefaults(float InArmLength, float InPitchDegrees)
{
	if (SpringArm)
	{
		SpringArm->TargetArmLength = InArmLength;
		FRotator Rot = SpringArm->GetRelativeRotation();
		Rot.Pitch = InPitchDegrees;
		Rot.Roll = 0.f;
		SpringArm->SetRelativeRotation(Rot);
	}
}

void AHB_BuildCameraActor::SetPivotLocation(const FVector& InWorldLocation)
{
	SetActorLocation(InWorldLocation);
}

void AHB_BuildCameraActor::SetPivotYaw(float InYawDegrees)
{
	FRotator Rot = GetActorRotation();
	Rot.Pitch = 0.f;
	Rot.Roll = 0.f;
	Rot.Yaw = InYawDegrees;
	SetActorRotation(Rot);
}

void AHB_BuildCameraActor::SetArmLength(float InArmLength)
{
	if (SpringArm)
	{
		SpringArm->TargetArmLength = InArmLength;
	}
}

FVector AHB_BuildCameraActor::GetPivotLocation() const
{
	return GetActorLocation();
}

float AHB_BuildCameraActor::GetPivotYaw() const
{
	return GetActorRotation().Yaw;
}

float AHB_BuildCameraActor::GetArmLength() const
{
	return SpringArm ? SpringArm->TargetArmLength : 0.f;
}
