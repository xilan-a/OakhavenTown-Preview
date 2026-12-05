// Copyright Epic Games, Inc. All Rights Reserved.

#include "Framework/EI_LevelPlayerController.h"
#include "UI/EI_LevelControlCenterWidget.h"
#include "UI/EI_LevelTelemetryHUDWidget.h"
#include "Components/EI_InteractorComponent.h"
#include "Components/EI_InteractableComponent.h"
#include "Subsystems/EI_InteractionWorldSubsystem.h"
#include "Framework/EI_LevelCharacter.h"
#include "Actors/EI_LevelArenaBuilder.h"
#include "Actors/EI_LevelRivalBotPawn.h"
#include "Actors/EI_LevelInteractableActor.h"
#include "Utils/EI_LevelTags.h"
#include "EnhancedInputSubsystems.h"
#include "InputMappingContext.h"
#include "Engine/LocalPlayer.h"
#include "Kismet/GameplayStatics.h"
#include "GameFramework/Pawn.h"

AEI_LevelPlayerController::AEI_LevelPlayerController()
{
}

void AEI_LevelPlayerController::BeginPlay()
{
	Super::BeginPlay();

	if (!IsLocalController()) return;

	TelemetryHUDWidget = CreateWidget<UEI_LevelTelemetryHUDWidget>(this, UEI_LevelTelemetryHUDWidget::StaticClass());
	if (TelemetryHUDWidget) TelemetryHUDWidget->AddToViewport(10);

	ControlCenterWidget = CreateWidget<UEI_LevelControlCenterWidget>(this, UEI_LevelControlCenterWidget::StaticClass());
	if (ControlCenterWidget)
	{
		ControlCenterWidget->AddToViewport(20);
		ControlCenterWidget->SetVisibility(ESlateVisibility::Collapsed);
	}

	BindPawnInteractorDelegates(GetPawn());
}

void AEI_LevelPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	UnbindPawnInteractorDelegates();
	RemoveLevelInputMappingContext();
	Super::EndPlay(EndPlayReason);
}

void AEI_LevelPlayerController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);
	BindPawnInteractorDelegates(InPawn);
}

void AEI_LevelPlayerController::OnUnPossess()
{
	UnbindPawnInteractorDelegates();
	RemoveLevelInputMappingContext();
	Super::OnUnPossess();
}

void AEI_LevelPlayerController::AcknowledgePossession(APawn* P)
{
	Super::AcknowledgePossession(P);
	BindPawnInteractorDelegates(P);
}

void AEI_LevelPlayerController::UnbindPawnInteractorDelegates()
{
	if (UEI_InteractorComponent* OldInteractor = BoundInteractorComponent.Get())
	{
		OldInteractor->OnInteractionValidatedWithReason.RemoveDynamic(this, &AEI_LevelPlayerController::HandleInteractionValidatedWithReason);
	}
	BoundInteractorComponent.Reset();
}

void AEI_LevelPlayerController::EnsureLevelInputMappingContextRegistered(APawn* InPawn)
{
	if (!IsLocalController() || !IsValid(InPawn)) return;
	const ULocalPlayer* LP = GetLocalPlayer();
	if (!IsValid(LP)) return;

	UEnhancedInputLocalPlayerSubsystem* Subsystem = LP->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
	if (!IsValid(Subsystem)) return;

	AEI_LevelCharacter* LevelChar = Cast<AEI_LevelCharacter>(InPawn);
	if (!IsValid(LevelChar)) return;

	UInputMappingContext* DesiredIMC = LevelChar->GetOrCreateDefaultInputMappingContext();
	if (!IsValid(DesiredIMC)) return;

	if (RegisteredLevelIMC.IsValid() && RegisteredLevelIMC.Get() != DesiredIMC)
	{
		RemoveLevelInputMappingContext();
	}

	if (!Subsystem->HasMappingContext(DesiredIMC))
	{
		FModifyContextOptions ModifyOptions;
		ModifyOptions.bForceImmediately = true;
		Subsystem->AddMappingContext(DesiredIMC, 0, ModifyOptions);
	}

	RegisteredLevelIMC = DesiredIMC;
	RegisteredIMCSubsystem = Subsystem;
}

void AEI_LevelPlayerController::RemoveLevelInputMappingContext()
{
	if (UInputMappingContext* ActiveIMC = RegisteredLevelIMC.Get())
	{
		UEnhancedInputLocalPlayerSubsystem* Subsystem = RegisteredIMCSubsystem.Get();
		if (!IsValid(Subsystem))
		{
			if (const ULocalPlayer* LP = GetLocalPlayer()) Subsystem = LP->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
		}
		if (IsValid(Subsystem) && Subsystem->HasMappingContext(ActiveIMC))
		{
			Subsystem->RemoveMappingContext(ActiveIMC);
		}
	}
	RegisteredLevelIMC.Reset();
	RegisteredIMCSubsystem.Reset();
}

void AEI_LevelPlayerController::BindPawnInteractorDelegates(APawn* InPawn)
{
	UnbindPawnInteractorDelegates();
	if (!IsValid(InPawn)) return;

	if (UEI_InteractorComponent* Interactor = InPawn->FindComponentByClass<UEI_InteractorComponent>())
	{
		Interactor->OnInteractionValidatedWithReason.RemoveDynamic(this, &AEI_LevelPlayerController::HandleInteractionValidatedWithReason);
		Interactor->OnInteractionValidatedWithReason.AddDynamic(this, &AEI_LevelPlayerController::HandleInteractionValidatedWithReason);
		BoundInteractorComponent = Interactor;
		if (IsLocalController())
		{
			EnsureLevelInputMappingContextRegistered(InPawn);
			Interactor->SetDetectionActive(true);
			Interactor->TryBindInteractionInput();
		}
	}
}

void AEI_LevelPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	if (!InputComponent) return;

	InputComponent->BindKey(EKeys::Tab, IE_Pressed, this, &AEI_LevelPlayerController::ToggleControlCenterUI);
}

void AEI_LevelPlayerController::ToggleControlCenterUI()
{
	if (ControlCenterWidget) ControlCenterWidget->ToggleVisibilityCustom();
}

void AEI_LevelPlayerController::LogTelemetry(const FString& Category, const FString& Message)
{
	if (TelemetryHUDWidget) TelemetryHUDWidget->AddLogEntry(Category, Message);
}

void AEI_LevelPlayerController::HandleInteractionValidatedWithReason(AActor* Target, bool bAccepted, const FString& FailureReason)
{
	FString TargetName = IsValid(Target) ? Target->GetName() : TEXT("Unknown");
	if (IsValid(Target))
	{
		if (const UEI_InteractableComponent* Comp = Target->FindComponentByClass<UEI_InteractableComponent>())
		{
			const FText DispText = Comp->GetEffectiveDisplayText();
			if (!DispText.IsEmpty()) TargetName = FString::Printf(TEXT("%s (%s)"), *DispText.ToString(), *Target->GetName());
		}
	}
	const FString Message = bAccepted
		? FString::Printf(TEXT("VALIDATED: %s accepted"), *TargetName)
		: FString::Printf(TEXT("REJECTED: %s reason: %s"), *TargetName, *FailureReason);

	if (IsLocalController())
	{
		LogTelemetry(TEXT("AntiCheat"), Message);
	}
	else if (HasAuthority())
	{
		Client_ReceiveTelemetryLog(TEXT("AntiCheat"), Message);
	}
}

void AEI_LevelPlayerController::Client_ReceiveTelemetryLog_Implementation(const FString& Category, const FString& Message)
{
	LogTelemetry(Category, Message);
}

bool AEI_LevelPlayerController::Server_SyncInteractorPerception_Validate(bool bCheckLoS, uint8 LoSChannel)
{
	(void)bCheckLoS;
	if (LoSChannel >= static_cast<uint8>(ECC_MAX)) return false;
	return LoSChannel == static_cast<uint8>(ECC_Visibility) || LoSChannel == static_cast<uint8>(ECC_Camera);
}

void AEI_LevelPlayerController::Server_SyncInteractorPerception_Implementation(bool bCheckLoS, uint8 LoSChannel)
{
#if UE_BUILD_SHIPPING
	return;
#endif
	if (LoSChannel >= static_cast<uint8>(ECC_MAX)) return;
	if (LoSChannel != static_cast<uint8>(ECC_Visibility) && LoSChannel != static_cast<uint8>(ECC_Camera)) return;

	if (APawn* P = GetPawn())
	{
		if (UEI_InteractorComponent* Interactor = P->FindComponentByClass<UEI_InteractorComponent>())
		{
			Interactor->bCheckLineOfSight = bCheckLoS;
			Interactor->LineOfSightChannel = static_cast<ECollisionChannel>(LoSChannel);
		}
	}
}

bool AEI_LevelPlayerController::Server_InjectExploit_Validate(int32 ExploitIndex)
{
	return ExploitIndex >= 1 && ExploitIndex <= 8;
}

void AEI_LevelPlayerController::Server_InjectExploit_Implementation(int32 ExploitIndex)
{
#if UE_BUILD_SHIPPING
	return;
#endif
	UWorld* World = GetWorld();
	if (!World) return;
	AEI_LevelArenaBuilder* Builder = Cast<AEI_LevelArenaBuilder>(UGameplayStatics::GetActorOfClass(World, AEI_LevelArenaBuilder::StaticClass()));
	if (!Builder) return;
	AEI_LevelRivalBotPawn* Bot = Builder->EnsureRivalBotSpawned();
	if (!IsValid(Bot) || !IsValid(Bot->InteractorComponent)) return;

	// 将 Bot 校验回调精准定向至本次发起请求的 PlayerController，杜绝重复绑定 2x 日志与多人串台
	Bot->SetTelemetryRecipientPC(this);
	Bot->BindValidationDelegate();

	auto FindStationFallback = [World](const FString& Pattern) -> AEI_LevelInteractableActor*
	{
		TArray<AActor*> Found;
		UGameplayStatics::GetAllActorsOfClass(World, AEI_LevelInteractableActor::StaticClass(), Found);
		for (AActor* Act : Found)
		{
			if (Act && Act->GetName().Contains(Pattern)) return Cast<AEI_LevelInteractableActor>(Act);
			if (AEI_LevelInteractableActor* IA = Cast<AEI_LevelInteractableActor>(Act))
			{
				if (IA->InteractableComponent && IA->InteractableComponent->GetInteractableData().DisplayText.ToString().Contains(Pattern))
				{
					return IA;
				}
			}
		}
		return nullptr;
	};

	AActor* BotOwner = Bot;
	const FVector SavedLoc = BotOwner->GetActorLocation();

	switch (ExploitIndex)
	{
	case 1:
	{
		AActor* TargetActor = Builder->StationA1_Press ? Builder->StationA1_Press.Get() : FindStationFallback(TEXT("A1"));
		AActor* MismatchedActor = Builder->StationF1_Exclusive ? Builder->StationF1_Exclusive.Get() : FindStationFallback(TEXT("F1"));
		if (TargetActor && MismatchedActor)
		{
			if (UEI_InteractableComponent* Comp = MismatchedActor->FindComponentByClass<UEI_InteractableComponent>())
			{
				Bot->InteractorComponent->Server_InteractTarget(TargetActor, Comp, EEI_InteractionTriggerType::EITT_Hold, FGameplayTag());
			}
		}
		break;
	}
	case 2:
	{
		AActor* FarTarget = Builder->StationA1_Press ? Builder->StationA1_Press.Get() : FindStationFallback(TEXT("A1"));
		if (FarTarget)
		{
			if (UEI_InteractableComponent* Comp = FarTarget->FindComponentByClass<UEI_InteractableComponent>())
			{
				BotOwner->SetActorLocation(FarTarget->GetActorLocation() + FVector(3500.0f, 0.0f, 0.0f));
				Bot->InteractorComponent->Server_InteractTarget(FarTarget, Comp, EEI_InteractionTriggerType::EITT_Press, FGameplayTag());
				BotOwner->SetActorLocation(SavedLoc);
			}
		}
		break;
	}
	case 3:
	{
		AActor* WallTarget = Builder->StationD2_SolidWallStation ? Builder->StationD2_SolidWallStation.Get() : FindStationFallback(TEXT("D2"));
		if (WallTarget)
		{
			if (UEI_InteractableComponent* Comp = WallTarget->FindComponentByClass<UEI_InteractableComponent>())
			{
				// 相对展台坐标定位在实心红墙外侧（红墙位于展台正前方 200cm 处），避免硬编码世界绝对坐标
				const FVector BehindWallPos = WallTarget->GetActorLocation() + WallTarget->GetActorForwardVector() * 330.0f + FVector(0.0f, 0.0f, 45.0f);
				BotOwner->SetActorLocation(BehindWallPos);
				Bot->InteractorComponent->Server_InteractTarget(WallTarget, Comp, EEI_InteractionTriggerType::EITT_Hold, FGameplayTag());
				BotOwner->SetActorLocation(SavedLoc);
			}
		}
		break;
	}
	case 4:
	{
		AEI_LevelInteractableActor* SafeBox = Builder->StationF2_SafeBox ? Builder->StationF2_SafeBox.Get() : FindStationFallback(TEXT("F2"));
		if (SafeBox && SafeBox->InteractableComponent)
		{
			// 相对保险箱定位在正背面 150cm 处（180° > MaxInteractionAngle 60°），避免硬编码世界绝对坐标
			const FVector BehindSafePos = SafeBox->GetActorLocation() - SafeBox->GetActorForwardVector() * 150.0f + FVector(0.0f, 0.0f, 45.0f);
			BotOwner->SetActorLocation(BehindSafePos);
			Bot->InteractorComponent->Server_InteractTarget(SafeBox, SafeBox->InteractableComponent, EEI_InteractionTriggerType::EITT_Hold, FGameplayTag());
			BotOwner->SetActorLocation(SavedLoc);
		}
		break;
	}
	case 5:
	{
		AEI_LevelInteractableActor* SafeBox = Builder->StationF2_SafeBox ? Builder->StationF2_SafeBox.Get() : FindStationFallback(TEXT("F2"));
		if (SafeBox && SafeBox->InteractableComponent)
		{
			UEI_InteractableComponent* Target = SafeBox->InteractableComponent;
			BotOwner->SetActorLocation(Target->GetComponentLocation() + Target->GetForwardVector() * 120.0f);
			Bot->InteractorComponent->Server_CancelInteractTarget(Target->GetOwner(), Target, FGameplayTag());
			Bot->InteractorComponent->Server_InteractTarget(Target->GetOwner(), Target, EEI_InteractionTriggerType::EITT_Hold, FGameplayTag());
			BotOwner->SetActorLocation(SavedLoc);
		}
		break;
	}
	case 6:
	{
		AEI_LevelInteractableActor* SafeBox = Builder->StationF2_SafeBox ? Builder->StationF2_SafeBox.Get() : FindStationFallback(TEXT("F2"));
		if (SafeBox && SafeBox->InteractableComponent)
		{
			UEI_InteractableComponent* Target = SafeBox->InteractableComponent;
			BotOwner->SetActorLocation(Target->GetComponentLocation() + Target->GetForwardVector() * 120.0f);
			Bot->InteractorComponent->Server_BeginInteractTarget(Target->GetOwner(), Target, FGameplayTag());
			Bot->InteractorComponent->Server_InteractTarget(Target->GetOwner(), Target, EEI_InteractionTriggerType::EITT_Hold, FGameplayTag());
			BotOwner->SetActorLocation(SavedLoc);
		}
		break;
	}
	case 7:
	{
		AEI_LevelInteractableActor* TimedStation = Builder->StationB2_TimedWindow ? Builder->StationB2_TimedWindow.Get() : FindStationFallback(TEXT("B2"));
		if (TimedStation && TimedStation->InteractableComponent)
		{
			UEI_InteractableComponent* Comp = TimedStation->InteractableComponent;
			BotOwner->SetActorLocation(Comp->GetComponentLocation() + TimedStation->GetActorForwardVector() * 100.f);
			Bot->InteractorComponent->Server_BeginInteractTarget(Comp->GetOwner(), Comp, FGameplayTag());
			Bot->InteractorComponent->Server_InteractTarget(Comp->GetOwner(), Comp, EEI_InteractionTriggerType::EITT_TimedSweetSpot, FGameplayTag());
			BotOwner->SetActorLocation(SavedLoc);
		}
		break;
	}
	case 8:
	{
		// 使用支持 EITT_TimedFail 的独占定时窗口展台，校验 ReserveInteractable 返回值后发送真实的 EITT_TimedFail 恶意失败包
		AEI_LevelInteractableActor* TimedStation = Builder->StationB2_TimedWindow ? Builder->StationB2_TimedWindow.Get() : FindStationFallback(TEXT("B2"));
		if (TimedStation && TimedStation->InteractableComponent)
		{
			UEI_InteractableComponent* Target = TimedStation->InteractableComponent;
			if (APawn* PlayerPawn = GetPawn())
			{
				if (UEI_InteractorComponent* PlayerInteractor = PlayerPawn->FindComponentByClass<UEI_InteractorComponent>())
				{
					const bool bReserved = Target->ReserveInteractable(PlayerInteractor);
					if (bReserved)
					{
						BotOwner->SetActorLocation(Target->GetComponentLocation() + TimedStation->GetActorForwardVector() * 100.f);
						Bot->InteractorComponent->Server_InteractTarget(Target->GetOwner(), Target, EEI_InteractionTriggerType::EITT_TimedFail, FGameplayTag());
						BotOwner->SetActorLocation(SavedLoc);
						Target->ReleaseReservation(PlayerInteractor);
					}
					else
					{
						const FString BusyMsg = TEXT("[Bot代理] Case 8 跳过: 目标当前已被他人占用，无法由发起者预占");
						if (IsLocalController()) LogTelemetry(TEXT("AntiCheat"), BusyMsg);
						else Client_ReceiveTelemetryLog(TEXT("AntiCheat"), BusyMsg);
					}
				}
			}
		}
		break;
	}
	default:
		break;
	}
}

bool AEI_LevelPlayerController::Server_TeleportPlayer_Validate(FVector TargetLocation, FRotator TargetRotation)
{
	return !TargetLocation.ContainsNaN() && TargetLocation.GetAbsMax() <= 100000.0 && !TargetRotation.ContainsNaN();
}

void AEI_LevelPlayerController::Server_TeleportPlayer_Implementation(FVector TargetLocation, FRotator TargetRotation)
{
#if UE_BUILD_SHIPPING
	return;
#endif
	if (APawn* P = GetPawn()) P->TeleportTo(TargetLocation, TargetRotation);
}

bool AEI_LevelPlayerController::Server_TogglePlayerTag_Validate(const FGameplayTag& InTag)
{
	return InTag == EI_LevelTags::Ability_Clearance_Level3
		|| InTag == EI_LevelTags::State_Equipped_Tool
		|| InTag == EI_LevelTags::Status_Debuff_Stunned;
}

void AEI_LevelPlayerController::Server_TogglePlayerTag_Implementation(const FGameplayTag& InTag)
{
#if UE_BUILD_SHIPPING
	return;
#endif
	if (AEI_LevelCharacter* Char = Cast<AEI_LevelCharacter>(GetPawn())) Char->ToggleGameplayTag(InTag);
}

bool AEI_LevelPlayerController::Server_CommandBotOccupyF1_Validate()
{
	return true;
}

void AEI_LevelPlayerController::Server_CommandBotOccupyF1_Implementation()
{
#if UE_BUILD_SHIPPING
	return;
#endif
	UWorld* World = GetWorld();
	if (!World) return;
	if (AEI_LevelArenaBuilder* Builder = Cast<AEI_LevelArenaBuilder>(UGameplayStatics::GetActorOfClass(World, AEI_LevelArenaBuilder::StaticClass())))
	{
		if (AEI_LevelRivalBotPawn* Bot = Builder->EnsureRivalBotSpawned())
		{
			if (Builder->StationF1_Exclusive) Bot->CommandStartHold(Builder->StationF1_Exclusive->InteractableComponent);
		}
	}
}

bool AEI_LevelPlayerController::Server_CommandBotDisconnectDestroy_Validate()
{
	return true;
}

void AEI_LevelPlayerController::Server_CommandBotDisconnectDestroy_Implementation()
{
#if UE_BUILD_SHIPPING
	return;
#endif
	UWorld* World = GetWorld();
	if (!World) return;
	if (AEI_LevelArenaBuilder* Builder = Cast<AEI_LevelArenaBuilder>(UGameplayStatics::GetActorOfClass(World, AEI_LevelArenaBuilder::StaticClass())))
	{
		if (Builder->RivalBotInstance)
		{
			Builder->RivalBotInstance->CommandSimulateDisconnectDestroy();
			Builder->RivalBotInstance = nullptr;
		}
	}
}

bool AEI_LevelPlayerController::Server_ResetAllWorldStates_Validate()
{
	return true;
}

void AEI_LevelPlayerController::Server_ResetAllWorldStates_Implementation()
{
#if UE_BUILD_SHIPPING
	return;
#endif
	UWorld* World = GetWorld();
	if (!World) return;
	TArray<AActor*> FoundActors;
	UGameplayStatics::GetAllActorsOfClass(World, AEI_LevelInteractableActor::StaticClass(), FoundActors);
	for (AActor* Act : FoundActors)
	{
		if (AEI_LevelInteractableActor* Station = Cast<AEI_LevelInteractableActor>(Act))
		{
			Station->Multicast_StopSimulatedNotifyQTE();
			Station->ResetOrderViolationState();
			if (Station->InteractableComponent) Station->InteractableComponent->ResetInteractionCooldown();
		}
	}
	if (UEI_InteractionWorldSubsystem* Subsystem = UEI_InteractionWorldSubsystem::Get(World)) Subsystem->ResetAllStates();
}
