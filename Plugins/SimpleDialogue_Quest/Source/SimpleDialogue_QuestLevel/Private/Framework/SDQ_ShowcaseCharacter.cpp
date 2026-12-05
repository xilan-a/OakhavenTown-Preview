// Copyright @Xilan

#include "Framework/SDQ_ShowcaseCharacter.h"
#include "Framework/SDQ_ShowcasePlayerController.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/StaticMesh.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "InputAction.h"
#include "InputActionValue.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "Interfaces/SDQ_DialogueInteractableInterface.h"
#include "Net/UnrealNetwork.h"
#include "SimpleDialogue_Quest.h"
#include "Subsystems/SDQ_NarrativeSubsystem.h"
#include "UObject/ConstructorHelpers.h"

ASDQ_ShowcaseCharacter::ASDQ_ShowcaseCharacter()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	SpawnCollisionHandlingMethod = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;

	GetCapsuleComponent()->SetCapsuleSize(42.f, 96.f);
	bUseControllerRotationYaw = false;

	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->bOrientRotationToMovement = true;
		MoveComp->RotationRate = FRotator(0.f, 540.f, 0.f);
		MoveComp->MaxWalkSpeed = 850.f;
		MoveComp->JumpZVelocity = 550.f;
		MoveComp->AirControl = 0.5f;
	}

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereFinder(TEXT("/Engine/BasicShapes/Sphere.Sphere"));

	VisualBody = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("VisualBody"));
	VisualBody->SetupAttachment(GetCapsuleComponent());
	if (CylinderFinder.Succeeded()) VisualBody->SetStaticMesh(CylinderFinder.Object);
	VisualBody->SetRelativeLocation(FVector(0.f, 0.f, 0.f));
	VisualBody->SetWorldScale3D(FVector(0.8f, 0.8f, 1.8f));
	VisualBody->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	VisualHead = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("VisualHead"));
	VisualHead->SetupAttachment(GetCapsuleComponent());
	if (SphereFinder.Succeeded()) VisualHead->SetStaticMesh(SphereFinder.Object);
	VisualHead->SetRelativeLocation(FVector(0.f, 0.f, 85.f));
	VisualHead->SetWorldScale3D(FVector(0.35f));
	VisualHead->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
	CameraBoom->SetupAttachment(GetCapsuleComponent());
	CameraBoom->TargetArmLength = 360.f;
	CameraBoom->SocketOffset = FVector(0.f, 40.f, 65.f);
	CameraBoom->bUsePawnControlRotation = true;
	CameraBoom->bEnableCameraLag = true;
	CameraBoom->CameraLagSpeed = 12.f;

	FollowCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FollowCamera"));
	FollowCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
	FollowCamera->bUsePawnControlRotation = false;

	FollowCamera->PostProcessSettings.bOverride_AutoExposureMethod = true;
	FollowCamera->PostProcessSettings.AutoExposureMethod = EAutoExposureMethod::AEM_Histogram;
	FollowCamera->PostProcessSettings.bOverride_AutoExposureBias = false;
	FollowCamera->PostProcessSettings.bOverride_BloomIntensity = true;
	FollowCamera->PostProcessSettings.BloomIntensity = 0.35f;
	FollowCamera->PostProcessSettings.bOverride_VignetteIntensity = true;
	FollowCamera->PostProcessSettings.VignetteIntensity = 0.25f;
}

void ASDQ_ShowcaseCharacter::BeginPlay()
{
	Super::BeginPlay();
	if (GetNetMode() == NM_DedicatedServer) SetActorTickEnabled(false);
}

void ASDQ_ShowcaseCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	UnregisterShowcaseInputContext();
	Super::EndPlay(EndPlayReason);
}

void ASDQ_ShowcaseCharacter::UnPossessed()
{
	UnregisterShowcaseInputContext();
	Super::UnPossessed();
}

void ASDQ_ShowcaseCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!IsLocallyControlled()) return;

	UpdateInteractableTrace();
}

void ASDQ_ShowcaseCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ASDQ_ShowcaseCharacter, InventoryItems);
	DOREPLIFETIME(ASDQ_ShowcaseCharacter, PlayerMoney);
	DOREPLIFETIME(ASDQ_ShowcaseCharacter, bSimulateInventoryFull);
}

void ASDQ_ShowcaseCharacter::BuildInputContext()
{
	if (InputContext && IA_Move && IA_Look && IA_Jump && IA_Interact && IA_CheatInteract) return;

	InputContext = NewObject<UInputMappingContext>(this, TEXT("IMC_SDQShowcase"));

	IA_Move = NewObject<UInputAction>(this, TEXT("IA_SDQShowcaseMove"));
	IA_Move->ValueType = EInputActionValueType::Axis2D;

	IA_Look = NewObject<UInputAction>(this, TEXT("IA_SDQShowcaseLook"));
	IA_Look->ValueType = EInputActionValueType::Axis2D;

	IA_Jump = NewObject<UInputAction>(this, TEXT("IA_SDQShowcaseJump"));
	IA_Jump->ValueType = EInputActionValueType::Boolean;

	IA_Interact = NewObject<UInputAction>(this, TEXT("IA_SDQShowcaseInteract"));
	IA_Interact->ValueType = EInputActionValueType::Boolean;

	IA_CheatInteract = NewObject<UInputAction>(this, TEXT("IA_SDQShowcaseCheatInteract"));
	IA_CheatInteract->ValueType = EInputActionValueType::Boolean;

	// W/S
	{
		InputContext->MapKey(IA_Move, EKeys::W);
		FEnhancedActionKeyMapping& MapS = InputContext->MapKey(IA_Move, EKeys::S);
		UInputModifierNegate* NegateS = NewObject<UInputModifierNegate>(InputContext);
		NegateS->bX = true;
		MapS.Modifiers.Add(NegateS);
	}

	// D/A
	{
		FEnhancedActionKeyMapping& MapD = InputContext->MapKey(IA_Move, EKeys::D);
		UInputModifierSwizzleAxis* SwizzleD = NewObject<UInputModifierSwizzleAxis>(InputContext);
		SwizzleD->Order = EInputAxisSwizzle::YXZ;
		MapD.Modifiers.Add(SwizzleD);

		FEnhancedActionKeyMapping& MapA = InputContext->MapKey(IA_Move, EKeys::A);
		UInputModifierNegate* NegateA = NewObject<UInputModifierNegate>(InputContext);
		NegateA->bX = true;
		MapA.Modifiers.Add(NegateA);
		UInputModifierSwizzleAxis* SwizzleA = NewObject<UInputModifierSwizzleAxis>(InputContext);
		SwizzleA->Order = EInputAxisSwizzle::YXZ;
		MapA.Modifiers.Add(SwizzleA);
	}

	// 鼠标视角
	{
		FEnhancedActionKeyMapping& MapLook = InputContext->MapKey(IA_Look, EKeys::Mouse2D);
		UInputModifierNegate* NegateY = NewObject<UInputModifierNegate>(InputContext);
		NegateY->bX = false;
		NegateY->bY = true;
		MapLook.Modifiers.Add(NegateY);
	}

	InputContext->MapKey(IA_Jump, EKeys::SpaceBar);
	InputContext->MapKey(IA_Interact, EKeys::E);
	InputContext->MapKey(IA_CheatInteract, EKeys::G);
}

void ASDQ_ShowcaseCharacter::RegisterShowcaseInputContext(APlayerController* PC)
{
	if (!InputContext || !PC || !PC->IsLocalController()) return;

	ULocalPlayer* LocalPlayer = PC->GetLocalPlayer();
	if (!LocalPlayer) return;

	if (RegisteredInputLocalPlayer.IsValid() && RegisteredInputLocalPlayer.Get() != LocalPlayer)
	{
		UnregisterShowcaseInputContext();
	}

	if (UEnhancedInputLocalPlayerSubsystem* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(LocalPlayer))
	{
		Subsystem->AddMappingContext(InputContext, 0);
		RegisteredInputLocalPlayer = LocalPlayer;
	}
}

void ASDQ_ShowcaseCharacter::UnregisterShowcaseInputContext()
{
	if (!InputContext || !RegisteredInputLocalPlayer.IsValid())
	{
		RegisteredInputLocalPlayer.Reset();
		return;
	}

	if (UEnhancedInputLocalPlayerSubsystem* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(RegisteredInputLocalPlayer.Get()))
	{
		Subsystem->RemoveMappingContext(InputContext);
	}
	RegisteredInputLocalPlayer.Reset();
}

void ASDQ_ShowcaseCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);

	UEnhancedInputComponent* EnhancedInput = Cast<UEnhancedInputComponent>(PlayerInputComponent);
	if (!EnhancedInput) return;

	BuildInputContext();

	EnhancedInput->BindAction(IA_Move, ETriggerEvent::Triggered, this, &ASDQ_ShowcaseCharacter::Move);
	EnhancedInput->BindAction(IA_Look, ETriggerEvent::Triggered, this, &ASDQ_ShowcaseCharacter::Look);
	EnhancedInput->BindAction(IA_Jump, ETriggerEvent::Started, this, &ACharacter::Jump);
	EnhancedInput->BindAction(IA_Jump, ETriggerEvent::Completed, this, &ACharacter::StopJumping);
	EnhancedInput->BindAction(IA_Interact, ETriggerEvent::Started, this, &ASDQ_ShowcaseCharacter::TryInteract);
	EnhancedInput->BindAction(IA_CheatInteract, ETriggerEvent::Started, this, &ASDQ_ShowcaseCharacter::TryCheatLongDistanceInteract);

	RegisterShowcaseInputContext(Cast<APlayerController>(GetController()));
}

void ASDQ_ShowcaseCharacter::NotifyControllerChanged()
{
	Super::NotifyControllerChanged();

	APlayerController* PC = Cast<APlayerController>(GetController());
	if (!PC || !PC->IsLocalController())
	{
		UnregisterShowcaseInputContext();
		return;
	}
	RegisterShowcaseInputContext(PC);
}

void ASDQ_ShowcaseCharacter::PawnClientRestart()
{
	Super::PawnClientRestart();
	RegisterShowcaseInputContext(Cast<APlayerController>(GetController()));
}

void ASDQ_ShowcaseCharacter::Move(const FInputActionValue& Value)
{
	const FVector2D MovementVector = Value.Get<FVector2D>();
	if (!Controller) return;

	const FRotator Rotation = Controller->GetControlRotation();
	const FRotator YawRotation(0.f, Rotation.Yaw, 0.f);

	const FVector ForwardDirection = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::X);
	const FVector RightDirection = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::Y);

	AddMovementInput(ForwardDirection, MovementVector.X);
	AddMovementInput(RightDirection, MovementVector.Y);
}

void ASDQ_ShowcaseCharacter::Look(const FInputActionValue& Value)
{
	const FVector2D LookAxisVector = Value.Get<FVector2D>();
	AddControllerYawInput(LookAxisVector.X);
	AddControllerPitchInput(LookAxisVector.Y);
}

void ASDQ_ShowcaseCharacter::UpdateInteractableTrace()
{
	if (!FollowCamera || !GetWorld()) return;

	const float CamToPawnDist = FVector::Dist(FollowCamera->GetComponentLocation(), GetActorLocation());
	const FVector Start = FollowCamera->GetComponentLocation();
	const FVector End = Start + (FollowCamera->GetForwardVector() * (CamToPawnDist + 350.f));

	FHitResult HitResult;
	FCollisionQueryParams QueryParams;
	QueryParams.AddIgnoredActor(this);

	AActor* BestTarget = nullptr;
	FText BestHint;

	bool bHitFound = false;
	if (GetWorld()->LineTraceSingleByChannel(HitResult, Start, End, ECC_Visibility, QueryParams))
	{
		AActor* HitActor = HitResult.GetActor();
		if (IsValid(HitActor) && FVector::Dist2D(GetActorLocation(), HitActor->GetActorLocation()) <= 325.f && HitActor->GetClass()->ImplementsInterface(USDQ_DialogueInteractableInterface::StaticClass()))
		{
			BestTarget = HitActor;
			bHitFound = true;
		}
	}

	if (!bHitFound)
	{
		if (GetWorld()->SweepSingleByChannel(HitResult, Start, End, FQuat::Identity, ECC_Visibility, FCollisionShape::MakeSphere(36.f), QueryParams))
		{
			AActor* HitActor = HitResult.GetActor();
			if (IsValid(HitActor) && FVector::Dist2D(GetActorLocation(), HitActor->GetActorLocation()) <= 325.f && HitActor->GetClass()->ImplementsInterface(USDQ_DialogueInteractableInterface::StaticClass()))
			{
				BestTarget = HitActor;
			}
		}
	}

	if (BestTarget)
	{
		BestHint = ISDQ_DialogueInteractableInterface::Execute_SDQ_GetDialogueInteractionHint(BestTarget, this);
		if (BestHint.IsEmpty()) BestHint = FText::FromString(TEXT("按 [E] 交互"));
	}

	TargetInteractableActor = BestTarget;
	TargetInteractableHint = BestHint;
}

void ASDQ_ShowcaseCharacter::TryInteract()
{
	if (!IsValid(TargetInteractableActor)) return;

	const double CurrentTime = FPlatformTime::Seconds();
	if (CurrentTime - LastInteractClientTime < 0.25) return;
	LastInteractClientTime = CurrentTime;

	Server_TryInteract(TargetInteractableActor);
}

void ASDQ_ShowcaseCharacter::TryCheatLongDistanceInteract()
{
	if (!FollowCamera || !GetWorld()) return;

	const double CurrentTime = FPlatformTime::Seconds();
	if (CurrentTime - LastInteractClientTime < 0.25) return;
	LastInteractClientTime = CurrentTime;

	const float CamToPawnDist = FVector::Dist(FollowCamera->GetComponentLocation(), GetActorLocation());
	const FVector Start = FollowCamera->GetComponentLocation();
	const FVector End = Start + (FollowCamera->GetForwardVector() * (CamToPawnDist + 1000.f));

	FHitResult HitResult;
	FCollisionQueryParams QueryParams;
	QueryParams.AddIgnoredActor(this);

	bool bHitFound = false;
	if (GetWorld()->LineTraceSingleByChannel(HitResult, Start, End, ECC_Visibility, QueryParams))
	{
		AActor* HitActor = HitResult.GetActor();
		if (IsValid(HitActor) && FVector::Dist2D(GetActorLocation(), HitActor->GetActorLocation()) <= 1000.f && HitActor->GetClass()->ImplementsInterface(USDQ_DialogueInteractableInterface::StaticClass()))
		{
			Server_TryInteract(HitActor);
			bHitFound = true;
		}
	}

	if (!bHitFound)
	{
		if (GetWorld()->SweepSingleByChannel(HitResult, Start, End, FQuat::Identity, ECC_Visibility, FCollisionShape::MakeSphere(36.f), QueryParams))
		{
			AActor* HitActor = HitResult.GetActor();
			if (IsValid(HitActor) && FVector::Dist2D(GetActorLocation(), HitActor->GetActorLocation()) <= 1000.f && HitActor->GetClass()->ImplementsInterface(USDQ_DialogueInteractableInterface::StaticClass()))
			{
				Server_TryInteract(HitActor);
			}
		}
	}
}

bool ASDQ_ShowcaseCharacter::Server_TryInteract_Validate(AActor* TargetActor)
{
	(void)TargetActor;
	return true;
}

void ASDQ_ShowcaseCharacter::Server_TryInteract_Implementation(AActor* TargetActor)
{
	if (!HasAuthority() || !IsValid(TargetActor)) return;

	const double CurrentServerTime = FPlatformTime::Seconds();
	if (CurrentServerTime - LastServerInteractTime < 0.20) return;
	LastServerInteractTime = CurrentServerTime;

	// 服务端权威防作弊 500cm 距离校验
	const float DistSq = FVector::DistSquared(GetActorLocation(), TargetActor->GetActorLocation());
	if (DistSq > FMath::Square(500.f))
	{
		const float ActualDist = FMath::Sqrt(DistSq);
		const FString RejectMsg = FString::Printf(
			TEXT("【服务端防作弊拦截】拒绝与 [%s] 交互！超出防作弊合法距离 (%.1f cm > 500 cm)"),
			*TargetActor->GetName(), ActualDist);
		UE_LOG(LogSDQ, Warning, TEXT("Server_TryInteract: %s"), *RejectMsg);
		ASDQ_ShowcasePlayerController::SendShowcaseMessage(this, RejectMsg, FColor::Red, 3.5f);
		return;
	}

	if (TargetActor->GetClass()->ImplementsInterface(USDQ_DialogueInteractableInterface::StaticClass()))
	{
		ISDQ_DialogueInteractableInterface::Execute_SDQ_StartDialogue(TargetActor, this);
	}
}

void ASDQ_ShowcaseCharacter::ToggleSimulateInventoryFull()
{
	if (!HasAuthority()) return;
	bSimulateInventoryFull = !bSimulateInventoryFull;
	ForceNetUpdate();
}

void ASDQ_ShowcaseCharacter::SetSimulateInventoryFull(bool bFull)
{
	if (!HasAuthority()) return;
	bSimulateInventoryFull = bFull;
	ForceNetUpdate();
}

void ASDQ_ShowcaseCharacter::ClearInventory()
{
	if (!HasAuthority()) return;
	InventoryItems.Empty();
	ForceNetUpdate();
}

// ═══════════════════════════════════════════════════════════════════
// ISDQ_NarrativeInventoryInterface 实现
// ═══════════════════════════════════════════════════════════════════

bool ASDQ_ShowcaseCharacter::SDQ_HasItem_Implementation(FGameplayTag ItemTag, int32 Quantity) const
{
	if (!ItemTag.IsValid() || Quantity <= 0) return true;
	int32 Total = 0;
	for (const FSDQ_ShowcaseItemEntry& Entry : InventoryItems)
	{
		if (Entry.ItemTag.MatchesTag(ItemTag))
		{
			Total += Entry.Quantity;
			if (Total >= Quantity) return true;
		}
	}
	return false;
}

void ASDQ_ShowcaseCharacter::SDQ_AddItem_Implementation(FGameplayTag ItemTag, int32 Quantity)
{
	if (!HasAuthority() || !ItemTag.IsValid() || Quantity <= 0) return;

	bool bFound = false;
	for (FSDQ_ShowcaseItemEntry& Entry : InventoryItems)
	{
		if (Entry.ItemTag == ItemTag)
		{
			Entry.Quantity += Quantity;
			bFound = true;
			break;
		}
	}

	if (!bFound)
	{
		FSDQ_ShowcaseItemEntry NewEntry;
		NewEntry.ItemTag = ItemTag;
		NewEntry.Quantity = Quantity;
		InventoryItems.Add(NewEntry);
	}

	ForceNetUpdate();

	if (UGameInstance* GI = GetGameInstance())
	{
		if (USDQ_NarrativeSubsystem* Sub = GI->GetSubsystem<USDQ_NarrativeSubsystem>())
		{
			Sub->BroadcastCollectItem(this, ItemTag, Quantity);
		}
	}
}

void ASDQ_ShowcaseCharacter::SDQ_RemoveItem_Implementation(FGameplayTag ItemTag, int32 Quantity)
{
	if (!HasAuthority() || !ItemTag.IsValid() || Quantity <= 0) return;

	int32 RemainingToRemove = Quantity;
	for (int32 i = InventoryItems.Num() - 1; i >= 0 && RemainingToRemove > 0; --i)
	{
		if (InventoryItems[i].ItemTag.MatchesTag(ItemTag))
		{
			if (InventoryItems[i].Quantity <= RemainingToRemove)
			{
				RemainingToRemove -= InventoryItems[i].Quantity;
				InventoryItems.RemoveAt(i);
			}
			else
			{
				InventoryItems[i].Quantity -= RemainingToRemove;
				RemainingToRemove = 0;
			}
		}
	}
	ForceNetUpdate();
}

int32 ASDQ_ShowcaseCharacter::SDQ_GetItemCount_Implementation(FGameplayTag ItemTag) const
{
	if (!ItemTag.IsValid()) return 0;
	int32 Total = 0;
	for (const FSDQ_ShowcaseItemEntry& Entry : InventoryItems)
	{
		if (Entry.ItemTag.MatchesTag(ItemTag)) Total += Entry.Quantity;
	}
	return Total;
}

int64 ASDQ_ShowcaseCharacter::SDQ_GetMoney_Implementation() const
{
	return PlayerMoney;
}

bool ASDQ_ShowcaseCharacter::SDQ_HasMoney_Implementation(int64 Amount) const
{
	return PlayerMoney >= Amount;
}

bool ASDQ_ShowcaseCharacter::SDQ_ModifyMoney_Implementation(int64 Delta)
{
	if (!HasAuthority()) return false;
	if (PlayerMoney + Delta < 0) return false;
	PlayerMoney += Delta;
	ForceNetUpdate();
	return true;
}

bool ASDQ_ShowcaseCharacter::SDQ_CanAddItem_Implementation(FGameplayTag ItemTag, int32 Quantity) const
{
	(void)ItemTag;
	(void)Quantity;
	return !bSimulateInventoryFull;
}
