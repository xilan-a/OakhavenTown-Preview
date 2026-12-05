// Copyright Epic Games, Inc. All Rights Reserved.

#include "Actors/EI_LevelRivalBotPawn.h"
#include "Components/EI_InteractorComponent.h"
#include "Components/EI_InteractableComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Framework/EI_LevelPlayerController.h"
#include "GameFramework/Controller.h"
#include "Engine/World.h"
#include "Utils/EI_LevelFontUtils.h"
#include "UObject/ConstructorHelpers.h"

AEI_LevelRivalBotPawn::AEI_LevelRivalBotPawn()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;

	BotMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BotMesh"));
	RootComponent = BotMesh;
	BotMesh->SetCollisionProfileName(TEXT("Pawn"));
	BotMesh->SetRelativeScale3D(FVector(0.7f, 0.7f, 1.8f));

	InteractorComponent = CreateDefaultSubobject<UEI_InteractorComponent>(TEXT("InteractorComponent"));

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (CylinderFinder.Succeeded()) BotMesh->SetStaticMesh(CylinderFinder.Object);
}

void AEI_LevelRivalBotPawn::BindValidationDelegate()
{
	if (!IsValid(InteractorComponent)) return;
	InteractorComponent->OnInteractionValidatedWithReason.RemoveDynamic(this, &AEI_LevelRivalBotPawn::HandleBotValidationResult);
	InteractorComponent->OnInteractionValidatedWithReason.AddDynamic(this, &AEI_LevelRivalBotPawn::HandleBotValidationResult);
}

void AEI_LevelRivalBotPawn::SetTelemetryRecipientPC(AEI_LevelPlayerController* InPC)
{
	TelemetryRecipientPC = InPC;
}

void AEI_LevelRivalBotPawn::PostInitializeComponents()
{
	Super::PostInitializeComponents();
	BindValidationDelegate();
}

void AEI_LevelRivalBotPawn::BeginPlay()
{
	Super::BeginPlay();
	FEI_LevelFontUtils::ApplyColorToMesh(BotMesh, FLinearColor(1.0f, 0.35f, 0.05f));
	BindValidationDelegate();
}

void AEI_LevelRivalBotPawn::HandleBotValidationResult(AActor* Target, bool bAccepted, const FString& FailureReason)
{
	AEI_LevelPlayerController* TargetPC = TelemetryRecipientPC.Get();
	if (!IsValid(TargetPC)) return;

	FString TargetName = IsValid(Target) ? Target->GetName() : TEXT("Unknown");
	if (IsValid(Target))
	{
		if (const UEI_InteractableComponent* Comp = Target->FindComponentByClass<UEI_InteractableComponent>())
		{
			const FText DispText = Comp->GetEffectiveDisplayText();
			if (!DispText.IsEmpty()) TargetName = FString::Printf(TEXT("%s (%s)"), *DispText.ToString(), *Target->GetName());
		}
	}
	const FString Msg = bAccepted
		? FString::Printf(TEXT("[Bot代理] VALIDATED: %s 通过"), *TargetName)
		: FString::Printf(TEXT("[Bot代理拦截] REJECTED: %s 原因: %s"), *TargetName, *FailureReason);

	if (TargetPC->IsLocalController())
	{
		TargetPC->LogTelemetry(TEXT("AntiCheat"), Msg);
	}
	else if (HasAuthority())
	{
		TargetPC->Client_ReceiveTelemetryLog(TEXT("AntiCheat"), Msg);
	}
}

void AEI_LevelRivalBotPawn::ReleaseHeldTarget()
{
	if (!HasAuthority()) return;
	if (!CurrentHeldTarget.IsValid() || !IsValid(InteractorComponent)) return;
	CurrentHeldTarget->ReleaseReservation(InteractorComponent);
	CurrentHeldTarget->SetCurrentPhase(EEI_InteractionPhase::Idle);
	CurrentHeldTarget.Reset();
}

void AEI_LevelRivalBotPawn::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// 严禁在 EndPlay 中手动调用 ReleaseHeldTarget()，交由核心 UEI_InteractorComponent::EndPlay() 真实释锁以验证断线防死锁链路
	if (IsValid(InteractorComponent))
	{
		InteractorComponent->OnInteractionValidatedWithReason.RemoveDynamic(this, &AEI_LevelRivalBotPawn::HandleBotValidationResult);
	}
	if (AController* CurrentController = GetController())
	{
		CurrentController->UnPossess();
	}
	CurrentHeldTarget.Reset();
	TelemetryRecipientPC.Reset();
	Super::EndPlay(EndPlayReason);
}

void AEI_LevelRivalBotPawn::CommandStartHold(UEI_InteractableComponent* Target)
{
	if (!HasAuthority() || !IsValid(Target) || !IsValid(InteractorComponent)) return;
	CurrentHeldTarget = Target;
	Target->BeginInteractionPhase(InteractorComponent);
}

void AEI_LevelRivalBotPawn::CommandCancelHold()
{
	ReleaseHeldTarget();
}

void AEI_LevelRivalBotPawn::CommandSimulateDisconnectDestroy()
{
	// 仅执行权威 Destroy()，由核心 UEI_InteractorComponent::EndPlay() 自动回收独占锁并复位阶段
	if (!HasAuthority()) return;
	Destroy();
}
