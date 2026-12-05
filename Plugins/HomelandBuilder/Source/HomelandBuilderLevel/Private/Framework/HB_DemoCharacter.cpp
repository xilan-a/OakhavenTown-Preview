// Copyright Epic Games, Inc. All Rights Reserved.

#include "Framework/HB_DemoCharacter.h"
#include "Framework/HB_DemoPlayerController.h"
#include "UI/HB_DemoControlCenterWidget.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/InputSettings.h"
#include "GameFramework/PlayerController.h"
#include "Components/CapsuleComponent.h"
#include "Components/InputComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"
#include "InputCoreTypes.h"
#include "Ports/IHB_InteractionAdapter.h"
#include "Actors/HBF_PlantActor.h"
#include "Actors/HBF_SoilActor.h"
#include "Subsystems/HB_BridgeSubsystem.h"
#include "Subsystems/HB_BuildModeSubsystem.h"
#include "Actors/HB_ParcelRuntimeActor.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Text/STextBlock.h"
#include "Styling/CoreStyle.h"
#include "Framework/Application/SlateApplication.h"
#include "Net/UnrealNetwork.h"

AHB_DemoCharacter::AHB_DemoCharacter()
{
	PrimaryActorTick.bCanEverTick = true;

	if (GetCapsuleComponent())
	{
		GetCapsuleComponent()->InitCapsuleSize(42.0f, 96.0f);
	}

	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = false;
	bUseControllerRotationRoll = false;

	if (UCharacterMovementComponent* CMC = GetCharacterMovement())
	{
		CMC->bOrientRotationToMovement = true;
		CMC->RotationRate = FRotator(0.0f, 720.0f, 0.0f);
		CMC->MaxWalkSpeed = DefaultWalkSpeed;
		CMC->MaxAcceleration = 3000.0f;
		CMC->BrakingDecelerationWalking = 2400.0f;
	}

	CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
	CameraBoom->SetupAttachment(RootComponent);
	CameraBoom->TargetArmLength = 380.0f;
	CameraBoom->SocketOffset = FVector(0.0f, 0.0f, 95.0f);
	CameraBoom->bUsePawnControlRotation = true;

	FollowCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FollowCamera"));
	FollowCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
	FollowCamera->bUsePawnControlRotation = false;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> ConeFinder(TEXT("/Engine/BasicShapes/Cone.Cone"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> BodyMatFinder(TEXT("/HomelandBuilder/Art/Materials/MI_HB_Solid_Blue.MI_HB_Solid_Blue"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> FallbackMatFinder(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));

	BodyVisualMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BodyVisualMesh"));
	BodyVisualMesh->SetupAttachment(RootComponent);
	BodyVisualMesh->SetRelativeLocation(FVector(0.0f, 0.0f, -10.0f));
	BodyVisualMesh->SetRelativeScale3D(FVector(0.65f, 0.65f, 1.5f));
	BodyVisualMesh->SetCollisionProfileName(TEXT("NoCollision"));
	if (CylFinder.Succeeded()) BodyVisualMesh->SetStaticMesh(CylFinder.Object);
	if (BodyMatFinder.Succeeded()) BodyVisualMesh->SetMaterial(0, BodyMatFinder.Object);
	else if (FallbackMatFinder.Succeeded()) BodyVisualMesh->SetMaterial(0, FallbackMatFinder.Object);

	DirectionConeMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("DirectionConeMesh"));
	DirectionConeMesh->SetupAttachment(RootComponent);
	DirectionConeMesh->SetRelativeLocation(FVector(32.0f, 0.0f, 35.0f));
	DirectionConeMesh->SetRelativeRotation(FRotator(90.0f, 0.0f, 0.0f));
	DirectionConeMesh->SetRelativeScale3D(FVector(0.28f, 0.28f, 0.35f));
	DirectionConeMesh->SetCollisionProfileName(TEXT("NoCollision"));
	if (ConeFinder.Succeeded()) DirectionConeMesh->SetStaticMesh(ConeFinder.Object);
	if (FallbackMatFinder.Succeeded()) DirectionConeMesh->SetMaterial(0, FallbackMatFinder.Object);
}

AHB_DemoCharacter::~AHB_DemoCharacter() = default;

void AHB_DemoCharacter::UpdateDemoTickEnabled()
{
	// Disable Tick on non-authority SimulatedProxies; only locally controlled pawns (hover trace) or authority (void-fall safety) need Tick.
	const bool bShouldTick = IsLocallyControlled() || HasAuthority();
	SetActorTickEnabled(bShouldTick);
}

void AHB_DemoCharacter::BeginPlay()
{
	Super::BeginPlay();
	ApplyMovementSpeed();
	UpdateDemoTickEnabled();

	if (IsLocallyControlled() && !IsRunningDedicatedServer() && FSlateApplication::IsInitialized())
	{
		CreatePromptWidget();
	}
}

void AHB_DemoCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (!IsEngineExitRequested() && UObjectInitialized())
	{
		ClearInteractionTarget(Cast<APlayerController>(GetController()));
		DestroyPromptWidget();
	}
	else
	{
		PromptWidget.Reset();
		BoundViewportClient.Reset();
		CurrentTarget = nullptr;
	}
	Super::EndPlay(EndPlayReason);
}

void AHB_DemoCharacter::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);
	ApplyMovementSpeed();
	UpdateDemoTickEnabled();
	if (APlayerController* PC = Cast<APlayerController>(NewController))
	{
		FRotator InitRot = PC->GetControlRotation();
		if (FMath::IsNearlyZero(InitRot.Pitch))
		{
			InitRot.Pitch = -12.0f;
			PC->SetControlRotation(InitRot);
		}
	}
	if (IsLocallyControlled() && !IsRunningDedicatedServer() && FSlateApplication::IsInitialized())
	{
		CreatePromptWidget();
	}
}

void AHB_DemoCharacter::UnPossessed()
{
	ClearInteractionTarget(Cast<APlayerController>(GetController()));
	bIsSprinting = false;
	ApplyMovementSpeed();
	DestroyPromptWidget();
	Super::UnPossessed();
	UpdateDemoTickEnabled();
}

void AHB_DemoCharacter::PawnClientRestart()
{
	Super::PawnClientRestart();
	ApplyMovementSpeed();
	UpdateDemoTickEnabled();
	if (IsLocallyControlled() && !IsRunningDedicatedServer() && FSlateApplication::IsInitialized())
	{
		CreatePromptWidget();
	}
}

void AHB_DemoCharacter::OnRep_Controller()
{
	Super::OnRep_Controller();
	UpdateDemoTickEnabled();
	if (IsLocallyControlled() && !IsRunningDedicatedServer() && FSlateApplication::IsInitialized())
	{
		CreatePromptWidget();
	}
	else if (!IsLocallyControlled())
	{
		ClearInteractionTarget(nullptr);
		DestroyPromptWidget();
	}
}

void AHB_DemoCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AHB_DemoCharacter, bIsSprinting);
}

void AHB_DemoCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// Server-authoritative void-fall safety respawn
	if (HasAuthority() && GetActorLocation().Z < -300.0f)
	{
		if (UCharacterMovementComponent* CMC = GetCharacterMovement())
		{
			CMC->StopMovementImmediately();
		}
		SetActorLocation(FVector(0.0f, -250.0f, 100.0f), false, nullptr, ETeleportType::ResetPhysics);
	}

	if (IsLocallyControlled())
	{
		InteractionTraceAccumulator += DeltaSeconds;
		const FVector CurLoc = GetActorLocation();
		const float CurYaw = GetActorRotation().Yaw;
		const bool bMovedSignificantly = !bHasCompletedInitialTrace
			|| FVector::DistSquared(CurLoc, LastTraceActorLocation) > FMath::Square(25.0f)
			|| FMath::Abs(FMath::FindDeltaAngleDegrees(CurYaw, LastTraceActorYaw)) > 10.0f;

		if (InteractionTraceAccumulator >= InteractionTraceInterval || bMovedSignificantly)
		{
			InteractionTraceAccumulator = 0.0f;
			LastTraceActorLocation = CurLoc;
			LastTraceActorYaw = CurYaw;
			bHasCompletedInitialTrace = true;
			PerformInteractionTrace();
		}
	}
}

void AHB_DemoCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);
	if (!PlayerInputComponent) return;

	PlayerInputComponent->BindAxis(TEXT("MoveForward"), this, &AHB_DemoCharacter::MoveForward);
	PlayerInputComponent->BindAxis(TEXT("MoveRight"), this, &AHB_DemoCharacter::MoveRight);
	PlayerInputComponent->BindAxis(TEXT("Turn"), this, &APawn::AddControllerYawInput);
	PlayerInputComponent->BindAxis(TEXT("LookUp"), this, &APawn::AddControllerPitchInput);

	PlayerInputComponent->BindAction(TEXT("Jump"), IE_Pressed, this, &ACharacter::Jump);
	PlayerInputComponent->BindAction(TEXT("Jump"), IE_Released, this, &ACharacter::StopJumping);
	PlayerInputComponent->BindAction(TEXT("Interact"), IE_Pressed, this, &AHB_DemoCharacter::OnInteractPressed);
	PlayerInputComponent->BindKey(EKeys::B, IE_Pressed, this, &AHB_DemoCharacter::OnToggleBuildModePressed);
	PlayerInputComponent->BindKey(EKeys::LeftShift, IE_Pressed, this, &AHB_DemoCharacter::OnSprintStarted);
	PlayerInputComponent->BindKey(EKeys::LeftShift, IE_Released, this, &AHB_DemoCharacter::OnSprintStopped);
	PlayerInputComponent->BindKey(EKeys::RightShift, IE_Pressed, this, &AHB_DemoCharacter::OnSprintStarted);
	PlayerInputComponent->BindKey(EKeys::RightShift, IE_Released, this, &AHB_DemoCharacter::OnSprintStopped);

	// Only bind direct fallback keys when DefaultInput.ini lacks the corresponding ActionMappings
	const UInputSettings* InputSettings = UInputSettings::GetInputSettings();
	TArray<FInputActionKeyMapping> JumpMappings;
	TArray<FInputActionKeyMapping> InteractMappings;
	if (InputSettings)
	{
		InputSettings->GetActionMappingByName(FName(TEXT("Jump")), JumpMappings);
		InputSettings->GetActionMappingByName(FName(TEXT("Interact")), InteractMappings);
	}

	auto HasMappedKey = [](const TArray<FInputActionKeyMapping>& Mappings, const FKey& Key) -> bool
	{
		for (const FInputActionKeyMapping& Mapping : Mappings)
		{
			if (Mapping.Key == Key) return true;
		}
		return false;
	};

	if (!HasMappedKey(InteractMappings, EKeys::F))
	{
		PlayerInputComponent->BindKey(EKeys::F, IE_Pressed, this, &AHB_DemoCharacter::OnInteractPressed);
	}
	if (!HasMappedKey(InteractMappings, EKeys::E))
	{
		PlayerInputComponent->BindKey(EKeys::E, IE_Pressed, this, &AHB_DemoCharacter::OnInteractPressed);
	}
	if (!HasMappedKey(JumpMappings, EKeys::SpaceBar))
	{
		PlayerInputComponent->BindKey(EKeys::SpaceBar, IE_Pressed, this, &ACharacter::Jump);
		PlayerInputComponent->BindKey(EKeys::SpaceBar, IE_Released, this, &ACharacter::StopJumping);
	}
}

void AHB_DemoCharacter::MoveForward(float Value)
{
	if (!Controller || Value == 0.0f) return;

	const FRotator Rotation = Controller->GetControlRotation();
	const FRotator YawRotation(0, Rotation.Yaw, 0);
	const FVector Direction = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::X);
	AddMovementInput(Direction, Value);
}

void AHB_DemoCharacter::MoveRight(float Value)
{
	if (!Controller || Value == 0.0f) return;

	const FRotator Rotation = Controller->GetControlRotation();
	const FRotator YawRotation(0, Rotation.Yaw, 0);
	const FVector Direction = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::Y);
	AddMovementInput(Direction, Value);
}

void AHB_DemoCharacter::OnSprintStarted()
{
	if (bIsSprinting) return;
	bIsSprinting = true;
	ApplyMovementSpeed();
	if (!HasAuthority()) Server_SetSprinting(true);
}

void AHB_DemoCharacter::OnSprintStopped()
{
	if (!bIsSprinting) return;
	bIsSprinting = false;
	ApplyMovementSpeed();
	if (!HasAuthority()) Server_SetSprinting(false);
}

void AHB_DemoCharacter::OnRep_IsSprinting()
{
	ApplyMovementSpeed();
}

bool AHB_DemoCharacter::Server_SetSprinting_Validate(bool bNewSprinting)
{
	(void)bNewSprinting;
	return true;
}

void AHB_DemoCharacter::Server_SetSprinting_Implementation(bool bNewSprinting)
{
	bIsSprinting = bNewSprinting;
	ApplyMovementSpeed();
}

void AHB_DemoCharacter::ApplyMovementSpeed()
{
	UCharacterMovementComponent* CMC = GetCharacterMovement();
	if (!CMC) return;
	CMC->MaxWalkSpeed = bIsSprinting ? SprintWalkSpeed : DefaultWalkSpeed;
}

void AHB_DemoCharacter::OnInteractPressed()
{
	if (LastInteractFrame == GFrameCounter) return;
	LastInteractFrame = GFrameCounter;

	UObject* TargetObj = CurrentTarget.GetObject();
	if (!IsValid(TargetObj))
	{
		CurrentTarget = nullptr;
		return;
	}

	APlayerController* PC = Cast<APlayerController>(GetController());
	if (!IsValid(PC)) return;

	if (ULocalPlayer* LP = PC->GetLocalPlayer())
	{
		if (UHB_BuildModeSubsystem* BMS = LP->GetSubsystem<UHB_BuildModeSubsystem>())
		{
			if (BMS->IsBuildSessionActive()) return;
		}
	}

	FGameplayTag HeldItemTag;
	if (TSharedPtr<IHB_InteractionAdapter> Adapter = FHB_BridgeRegistry::GetInteractionAdapter(PC))
	{
		HeldItemTag = Adapter->GetPlayerHeldItemTag(PC);
	}

	IHB_InteractableTarget* Target = Cast<IHB_InteractableTarget>(TargetObj);
	if (!Target) return;

	Target->ExecuteInteraction(PC, HeldItemTag);
	LastHoverPromptText = FText::GetEmpty();
}

void AHB_DemoCharacter::OnToggleBuildModePressed()
{
	APlayerController* PC = Cast<APlayerController>(GetController());
	if (!IsValid(PC)) return;

	if (const AHB_DemoPlayerController* DemoPC = Cast<AHB_DemoPlayerController>(PC))
	{
		if (DemoPC->GetControlCenterWidget() && DemoPC->GetControlCenterWidget()->IsInViewport()) return;
	}

	ULocalPlayer* LP = PC->GetLocalPlayer();
	UHB_BuildModeSubsystem* BMS = LP ? LP->GetSubsystem<UHB_BuildModeSubsystem>() : nullptr;
	if (!BMS) return;

	if (BMS->IsBuildSessionActive())
	{
		BMS->EndBuildSession();
		return;
	}

	UWorld* World = GetWorld();
	if (!World) return;

	AParcelRuntimeActor* BestParcel = nullptr;
	float ClosestDistSq = FMath::Square(3500.0f);
	const FVector MyLoc = GetActorLocation();

	for (TActorIterator<AParcelRuntimeActor> It(World); It; ++It)
	{
		AParcelRuntimeActor* Parcel = *It;
		if (!IsValid(Parcel)) continue;
		if (Parcel->GetParcelWorldBounds().ExpandBy(FVector(50.f, 50.f, 300.f)).IsInside(MyLoc))
		{
			BestParcel = Parcel;
			break;
		}
		const float DistSq = FVector::DistSquaredXY(MyLoc, Parcel->GetActorLocation());
		if (DistSq < ClosestDistSq)
		{
			ClosestDistSq = DistSq;
			BestParcel = Parcel;
		}
	}

	if (BestParcel)
	{
		BMS->StartBuildSession(BestParcel);
	}
}

void AHB_DemoCharacter::ClearInteractionTarget(APlayerController* PC)
{
	UObject* OldObj = CurrentTarget.GetObject();
	if (IsValid(OldObj))
	{
		FGameplayTag HeldItemTag;
		if (IsValid(PC))
		{
			if (TSharedPtr<IHB_InteractionAdapter> Adapter = FHB_BridgeRegistry::GetInteractionAdapter(PC))
			{
				HeldItemTag = Adapter->GetPlayerHeldItemTag(PC);
			}
		}
		if (IHB_InteractableTarget* OldTarget = Cast<IHB_InteractableTarget>(OldObj))
		{
			OldTarget->NotifyHoverStateChanged(PC, false, HeldItemTag);
		}
	}
	CurrentTarget = nullptr;
	CurrentPromptText = FText::GetEmpty();
	LastHoverHeldItemTag = FGameplayTag();
	LastHoverPromptText = FText::GetEmpty();
}

void AHB_DemoCharacter::PerformInteractionTrace()
{
	UWorld* World = GetWorld();
	if (!World) return;

	APlayerController* PC = Cast<APlayerController>(GetController());
	if (!PC) return;

	if (ULocalPlayer* LP = PC->GetLocalPlayer())
	{
		if (UHB_BuildModeSubsystem* BMS = LP->GetSubsystem<UHB_BuildModeSubsystem>())
		{
			if (BMS->IsBuildSessionActive())
			{
				ClearInteractionTarget(PC);
				return;
			}
		}
	}

	if (const AHB_DemoPlayerController* DemoPC = Cast<AHB_DemoPlayerController>(PC))
	{
		if (DemoPC->GetControlCenterWidget() && DemoPC->GetControlCenterWidget()->IsInViewport())
		{
			ClearInteractionTarget(PC);
			return;
		}
	}

	const FVector ActorLoc = GetActorLocation();
	FVector ActorFwd = GetActorForwardVector().GetSafeNormal2D();
	if (ActorFwd.IsNearlyZero()) ActorFwd = FVector::ForwardVector;

	const float TraceDist = FMath::Clamp(InteractionTraceDistance, 120.0f, 500.0f);
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(HB_InteractionTrace), false, this);

	bool bFoundTarget = false;
	AActor* TargetActor = nullptr;
	FText FoundPrompt;
	FGameplayTag HeldItemTag;

	if (TSharedPtr<IHB_InteractionAdapter> Adapter = FHB_BridgeRegistry::GetInteractionAdapter(PC))
	{
		HeldItemTag = Adapter->GetPlayerHeldItemTag(PC);
	}

	auto QueryInteractableTarget = [&](AActor* Candidate, FText& OutPrompt) -> bool
	{
		if (!IsValid(Candidate) || Candidate == this) return false;
		IHB_InteractableTarget* Target = Cast<IHB_InteractableTarget>(Candidate);
		if (!Target) return false;
		return Target->CanInteractWithTarget(PC, HeldItemTag, OutPrompt);
	};

	auto TryAcceptLineHit = [&](const FVector& Start, const FVector& End) -> bool
	{
		FCollisionQueryParams StepQueryParams = QueryParams;
		constexpr int32 MaxPlantPassThroughHops = 4;
		for (int32 Hop = 0; Hop < MaxPlantPassThroughHops; ++Hop)
		{
			TArray<FHitResult> Hits;
			if (!World->LineTraceMultiByChannel(Hits, Start, End, ECC_Visibility, StepQueryParams)) return false;

			bool bRetryIgnoringPlant = false;
			for (const FHitResult& HitResult : Hits)
			{
				AActor* HitActor = HitResult.GetActor();
				if (!IsValid(HitActor) || HitActor == this) continue;

				FText CandidatePrompt;
				if (QueryInteractableTarget(HitActor, CandidatePrompt))
				{
					bFoundTarget = true;
					TargetActor = HitActor;
					FoundPrompt = CandidatePrompt;
					return true;
				}

				if (HitResult.bBlockingHit && HitActor->IsA<AHBF_PlantActor>())
				{
					StepQueryParams.AddIgnoredActor(HitActor);
					bRetryIgnoringPlant = true;
					break;
				}
			}

			if (!bRetryIgnoringPlant) break;
		}
		return false;
	};

	// 1. Character waist/table-level forward trace (Z ~ 96cm: tabletop pickups, pedestals, stations, template signs)
	const FVector WaistStart = ActorLoc + ActorFwd * 25.0f;
	TryAcceptLineHit(WaistStart, WaistStart + ActorFwd * TraceDist);

	// 2. Character upper-chest/eye forward trace (Z ~ 141cm: tall signboards, walls, elevated structures)
	if (!bFoundTarget)
	{
		const FVector ChestStart = ActorLoc + ActorFwd * 25.0f + FVector(0.0f, 0.0f, 45.0f);
		TryAcceptLineHit(ChestStart, ChestStart + ActorFwd * TraceDist);
	}

	// 3. Character downward-forward trace (low ground targets directly ahead: soil tiles, planter boxes, ground pickups)
	if (!bFoundTarget)
	{
		const FVector GroundRayStart = ActorLoc + ActorFwd * 20.0f + FVector(0.0f, 0.0f, 15.0f);
		const FVector GroundRayEnd = ActorLoc + ActorFwd * FMath::Min(240.0f, TraceDist) + FVector(0.0f, 0.0f, -115.0f);
		TryAcceptLineHit(GroundRayStart, GroundRayEnd);
	}

	// 4. Character forward sphere sweep fallback (strictly restricted to the front hemisphere of the character)
	if (!bFoundTarget)
	{
		const FVector SweepStart = ActorLoc + ActorFwd * 45.0f + FVector(0.0f, 0.0f, -25.0f);
		const FVector SweepEnd = ActorLoc + ActorFwd * TraceDist + FVector(0.0f, 0.0f, -25.0f);
		const FVector FrontProbeOrigin = ActorLoc + ActorFwd * 110.0f;

		TArray<FHitResult> SweepHits;
		if (World->SweepMultiByChannel(SweepHits, SweepStart, SweepEnd, FQuat::Identity, ECC_Visibility, FCollisionShape::MakeSphere(75.0f), QueryParams))
		{
			float BestDistSq = MAX_flt;
			for (const FHitResult& SweepHit : SweepHits)
			{
				AActor* Candidate = SweepHit.GetActor();
				if (!IsValid(Candidate) || Candidate == this) continue;

				const FVector ToCandidate2D = (Candidate->GetActorLocation() - ActorLoc).GetSafeNormal2D();
				if (!ToCandidate2D.IsNearlyZero() && FVector::DotProduct(ToCandidate2D, ActorFwd) < 0.15f) continue;

				FText CandidatePrompt;
				if (!QueryInteractableTarget(Candidate, CandidatePrompt)) continue;

				const float DistSq = FVector::DistSquared(FrontProbeOrigin, Candidate->GetActorLocation());
				if (DistSq < BestDistSq)
				{
					BestDistSq = DistSq;
					bFoundTarget = true;
					TargetActor = Candidate;
					FoundPrompt = CandidatePrompt;
				}
			}
		}
	}

	if (bFoundTarget)
	{
		UObject* PrevTargetObj = IsValid(CurrentTarget.GetObject()) ? CurrentTarget.GetObject() : nullptr;
		if (PrevTargetObj != TargetActor)
		{
			if (IHB_InteractableTarget* OldTarget = Cast<IHB_InteractableTarget>(PrevTargetObj))
			{
				OldTarget->NotifyHoverStateChanged(PC, false, HeldItemTag);
			}

			CurrentTarget = TargetActor;
			LastHoverHeldItemTag = HeldItemTag;
			LastHoverPromptText = FoundPrompt;

			if (IHB_InteractableTarget* NewTarget = Cast<IHB_InteractableTarget>(TargetActor))
			{
				NewTarget->NotifyHoverStateChanged(PC, true, HeldItemTag);
			}
		}
		else
		{
			const bool bHeldChanged = !LastHoverHeldItemTag.MatchesTagExact(HeldItemTag);
			const bool bPromptChanged = !LastHoverPromptText.EqualTo(FoundPrompt);
			if (bHeldChanged || bPromptChanged)
			{
				if (IHB_InteractableTarget* SameTarget = Cast<IHB_InteractableTarget>(TargetActor))
				{
					SameTarget->NotifyHoverStateChanged(PC, true, HeldItemTag);
				}
				LastHoverHeldItemTag = HeldItemTag;
				LastHoverPromptText = FoundPrompt;
			}
		}
		CurrentPromptText = FoundPrompt;
	}
	else
	{
		ClearInteractionTarget(PC);
	}
}

UGameViewportClient* AHB_DemoCharacter::ResolveViewportClient() const
{
	if (APlayerController* PC = Cast<APlayerController>(GetController()))
	{
		if (ULocalPlayer* LP = PC->GetLocalPlayer())
		{
			if (LP->ViewportClient) return LP->ViewportClient.Get();
		}
	}
	if (UWorld* World = GetWorld())
	{
		if (APlayerController* FirstPC = World->GetFirstPlayerController())
		{
			if (ULocalPlayer* LP = FirstPC->GetLocalPlayer())
			{
				if (LP->ViewportClient) return LP->ViewportClient.Get();
			}
		}
		if (UGameViewportClient* WorldViewport = World->GetGameViewport()) return WorldViewport;
	}
	return GEngine ? GEngine->GameViewport : nullptr;
}

void AHB_DemoCharacter::CreatePromptWidget()
{
	if (PromptWidget.IsValid()) return;
	UGameViewportClient* ViewportClient = ResolveViewportClient();
	if (!ViewportClient) return;

	PromptWidget = SNew(SOverlay)
		+ SOverlay::Slot()
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		.Padding(FMargin(0.0f, 150.0f, 0.0f, 0.0f))
		[
			SNew(SBorder)
			.BorderImage(FCoreStyle::Get().GetBrush("ToolPanel.GroupBorder"))
			.BorderBackgroundColor(FLinearColor(0.0f, 0.0f, 0.0f, 0.82f))
			.Padding(FMargin(18.0f, 10.0f))
			.Visibility_Lambda([WeakThis = TWeakObjectPtr<AHB_DemoCharacter>(this)]()
			{
				if (!WeakThis.IsValid() || WeakThis->GetCurrentPromptText().IsEmpty()) return EVisibility::Collapsed;
				return EVisibility::HitTestInvisible;
			})
			[
				SNew(STextBlock)
				.Text_Lambda([WeakThis = TWeakObjectPtr<AHB_DemoCharacter>(this)]()
				{
					if (!WeakThis.IsValid()) return FText::GetEmpty();
					return FText::Format(NSLOCTEXT("HB_Demo", "PromptFmt", "[F] {0}"), WeakThis->GetCurrentPromptText());
				})
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 18))
				.ColorAndOpacity(FLinearColor(1.0f, 0.95f, 0.4f, 1.0f))
			]
		];

	ViewportClient->AddViewportWidgetContent(PromptWidget.ToSharedRef(), 50);
	BoundViewportClient = ViewportClient;
}

void AHB_DemoCharacter::DestroyPromptWidget()
{
	if (IsEngineExitRequested() || !UObjectInitialized())
	{
		PromptWidget.Reset();
		BoundViewportClient.Reset();
		return;
	}

	if (PromptWidget.IsValid())
	{
		if (BoundViewportClient.IsValid())
		{
			BoundViewportClient->RemoveViewportWidgetContent(PromptWidget.ToSharedRef());
		}
		else if (UGameViewportClient* FallbackViewport = ResolveViewportClient())
		{
			FallbackViewport->RemoveViewportWidgetContent(PromptWidget.ToSharedRef());
		}
		PromptWidget.Reset();
	}
	BoundViewportClient.Reset();
}

AActor* AHB_DemoCharacter::GetCurrentTargetActor() const
{
	UObject* TargetObj = CurrentTarget.GetObject();
	return IsValid(TargetObj) ? Cast<AActor>(TargetObj) : nullptr;
}
