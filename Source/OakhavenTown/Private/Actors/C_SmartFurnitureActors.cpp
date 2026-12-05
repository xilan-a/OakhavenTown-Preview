// Copyright @Cooker Dev

#include "Actors/C_SmartFurnitureActors.h"

#include "Actors/CB_EGATownNPCCharacter.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/PoseSnapshot.h"
#include "Curves/CurveFloat.h"
#include "Data/EGA_CharacterCardDataAsset.h"
#include "DrawDebugHelpers.h"
#include "EmbodiedGameAgent/CB_EGADomainToolsets.h"
#include "Engine/EngineTypes.h"
#include "GameFramework/Pawn.h"
#include "Actors/GASPCharacter.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/EGA_AgentComponent.h"
#include "Components/EGA_SmartObjectAffordanceComponent.h"
#include "Animation/AnimMontage.h"
#include "Components/EI_InteractableComponent.h"
#include "Components/EI_InteractorComponent.h"
#include "Components/GASPTraversalComponent.h"
#include "Components/NI_HeldItemVisualComponent.h"
#include "Components/NI_InventoryBaseComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/UDSC_HeatSourceComponent.h"
#include "Components/UDSC_TimeWeatherComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshSocket.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Interaction/CB_InteractionMotionComponent.h"
#include "MovementMode.h"
#include "MovementSet/GASPMoverComponent.h"
#include "MoverSimulationTypes.h"
#include "Net/UnrealNetwork.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "NormalInventory/CB_NIContainerInteractableComponent.h"
#include "OakhavenTownModule.h"
#include "Ports/CB_PlayerBridgeInterface.h"
#include "SmartObjectComponent.h"
#include "Solvers/NI_InventoryStatics.h"
#include "Subsystems/CB_EGATownDirectorWorldSubsystem.h"
#include "Subsystems/EGA_LiveTelemetryWorldSubsystem.h"
#include "Subsystems/UDSC_ControlSubsystem.h"
#include "TimerManager.h"
#include "Types/C_OakhavenTags.h"
#include "Types/EGA_Tags.h"
#include "Types/NI_GameplayTags.h"
#include "Types/TagTypes.h"
#include "UObject/ConstructorHelpers.h"
#include "UObject/UnrealType.h"

#define LOCTEXT_NAMESPACE "OakhavenSmartFurniture"

namespace OakhavenSmartPropInternal
{
	static APlayerController* ResolvePlayerController(AActor* Actor)
	{
		if (!IsValid(Actor)) return nullptr;
		if (APlayerController* PC = Cast<APlayerController>(Actor)) return PC;
		if (const APawn* Pawn = Cast<APawn>(Actor)) return Cast<APlayerController>(Pawn->GetController());
		if (const APlayerState* PS = Cast<APlayerState>(Actor)) return Cast<APlayerController>(PS->GetOwningController());
		return nullptr;
	}

	static UNI_InventoryBaseComponent* ResolveInventoryComponent(const AActor* Actor)
	{
		if (!IsValid(Actor)) return nullptr;
		if (UNI_InventoryBaseComponent* Direct = Actor->FindComponentByClass<UNI_InventoryBaseComponent>()) return Direct;
		if (const APawn* Pawn = Cast<APawn>(Actor))
		{
			if (const AController* Ctrl = Pawn->GetController())
			{
				if (UNI_InventoryBaseComponent* CtrlInv = Ctrl->FindComponentByClass<UNI_InventoryBaseComponent>()) return CtrlInv;
			}
			if (const APlayerState* PS = Pawn->GetPlayerState())
			{
				if (UNI_InventoryBaseComponent* PSInv = PS->FindComponentByClass<UNI_InventoryBaseComponent>()) return PSInv;
			}
		}
		if (const APlayerController* PC = Cast<APlayerController>(Actor))
		{
			if (const APlayerState* PS = PC->PlayerState)
			{
				if (UNI_InventoryBaseComponent* PSInv = PS->FindComponentByClass<UNI_InventoryBaseComponent>()) return PSInv;
			}
		}
		return nullptr;
	}

	static void SendInfoToast(AActor* Actor, const FText& Message)
	{
		APlayerController* PC = ResolvePlayerController(Actor);
		if (!IsValid(PC)) return;
		if (ICB_PlayerBridgeInterface* BridgePC = Cast<ICB_PlayerBridgeInterface>(PC))
		{
			BridgePC->ReceiveBridgeInfoMessage(Message);
		}
	}

	static FName ResolveAgentResidentId(const AActor* Actor)
	{
		if (!IsValid(Actor)) return NAME_None;
		if (const UEGA_AgentComponent* AgentComp = Actor->FindComponentByClass<UEGA_AgentComponent>())
		{
			return AgentComp->ResolveEffectiveNPCId();
		}
		return NAME_None;
	}

	static UUDSC_TimeWeatherComponent* ResolveTimeWeatherComponent(const UObject* WorldContext)
	{
		if (!IsValid(WorldContext)) return nullptr;
		if (UUDSC_ControlSubsystem* ControlSub = UUDSC_ControlSubsystem::Get(WorldContext))
		{
			if (UUDSC_TimeWeatherComponent* Comp = ControlSub->GetTimeWeatherComponent()) return Comp;
		}
		UWorld* World = WorldContext->GetWorld();
		AGameStateBase* GS = World ? World->GetGameState() : nullptr;
		return IsValid(GS) ? GS->FindComponentByClass<UUDSC_TimeWeatherComponent>() : nullptr;
	}

	static void SetInstigatorHeldVisualSuppressed(AActor* InstigatorActor, FName Reason, bool bSuppressed)
	{
		if (!IsValid(InstigatorActor)) return;
		AActor* PawnActor = InstigatorActor;
		if (AController* Ctrl = Cast<AController>(InstigatorActor)) PawnActor = Ctrl->GetPawn();
		else if (APlayerState* PS = Cast<APlayerState>(InstigatorActor)) PawnActor = PS->GetPawn();
		if (!IsValid(PawnActor)) return;
		if (UNI_HeldItemVisualComponent* HeldVisual = PawnActor->FindComponentByClass<UNI_HeldItemVisualComponent>())
		{
			HeldVisual->SetHeldItemVisualSuppressedAuthoritative(Reason, bSuppressed);
		}
	}

	static float ResolveSmartPropMontageSuppressDuration(const TSoftObjectPtr<UAnimMontage>& MontageSoft, float FallbackSeconds = 1.2f)
	{
		if (MontageSoft.ToSoftObjectPath().IsValid())
		{
			if (const UAnimMontage* Loaded = MontageSoft.LoadSynchronous())
			{
				const float PlayLen = Loaded->GetPlayLength();
				if (PlayLen > KINDA_SMALL_NUMBER) return FMath::Clamp(PlayLen, 0.55f, 2.8f);
			}
		}
		return FMath::Clamp(FallbackSeconds, 0.55f, 2.8f);
	}

	/** 隐藏并禁碰周边 BP_House_* 中与本 SmartObject 重叠的原始静态家具网格，杜绝重影与双碰撞 */
	static void SuppressOverlappingHouseStaticMeshes(const AActor* SmartActor, const TArray<FString>& MatchSubstrings, float MaxDistanceCm = 75.0f)
	{
		if (!IsValid(SmartActor)) return;
		UWorld* World = SmartActor->GetWorld();
		if (!IsValid(World)) return;

		const FVector TargetLoc = SmartActor->GetActorLocation();
		const float MaxDistSq = FMath::Square(MaxDistanceCm);

		for (TActorIterator<AActor> It(World); It; ++It)
		{
			AActor* Candidate = *It;
			if (!IsValid(Candidate) || Candidate == SmartActor) continue;
			const FString CandidateName = Candidate->GetName();
			if (!CandidateName.Contains(TEXT("House"), ESearchCase::IgnoreCase)
				&& !CandidateName.Contains(TEXT("Wardobre"), ESearchCase::IgnoreCase)
				&& !CandidateName.Contains(TEXT("Wardrobe"), ESearchCase::IgnoreCase))
			{
				continue;
			}
			if (FVector::DistSquared(Candidate->GetActorLocation(), TargetLoc) > FMath::Square(3200.0f)) continue;

			TInlineComponentArray<UStaticMeshComponent*> Meshes(Candidate);
			for (UStaticMeshComponent* MeshComp : Meshes)
			{
				if (!IsValid(MeshComp)) continue;
				const UStaticMesh* StaticMesh = MeshComp->GetStaticMesh();
				if (!IsValid(StaticMesh)) continue;
				const FString MeshName = StaticMesh->GetName();

				bool bMatches = false;
				for (const FString& Pattern : MatchSubstrings)
				{
					if (MeshName.Contains(Pattern, ESearchCase::IgnoreCase))
					{
						bMatches = true;
						break;
					}
				}
				if (!bMatches) continue;

				if (FVector::DistSquared(MeshComp->GetComponentLocation(), TargetLoc) <= MaxDistSq)
				{
					MeshComp->SetVisibility(false, true);
					MeshComp->SetHiddenInGame(true);
					MeshComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				}
			}
		}
	}
}

// =================================================================================================
// 1. AC_SmartDoorActor
// =================================================================================================

AC_SmartDoorActor::AC_SmartDoorActor()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;
	bReplicates = true;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	DoorPivot = CreateDefaultSubobject<USceneComponent>(TEXT("DoorPivot"));
	DoorPivot->SetupAttachment(SceneRoot);

	DoorMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("DoorMesh"));
	DoorMesh->SetupAttachment(DoorPivot);
	DoorMesh->SetCollisionProfileName(TEXT("BlockAllDynamic"));
	DoorMesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	DoorMesh->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);
	DoorMesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	DoorMesh->SetCanEverAffectNavigation(false);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> DefaultDoorMesh(
		TEXT("/Game/StylizedIsland/Mesh/Modular_Pieces/SM_Door_01.SM_Door_01"));
	if (DefaultDoorMesh.Succeeded())
	{
		DoorMesh->SetStaticMesh(DefaultDoorMesh.Object);
	}

	InteractionBox = CreateDefaultSubobject<UBoxComponent>(TEXT("InteractionBox"));
	InteractionBox->SetupAttachment(DoorPivot);
	InteractionBox->InitBoxExtent(FVector(55.0f, 70.0f, 110.0f));
	InteractionBox->SetRelativeLocation(FVector(0.0f, 0.0f, 110.0f));
	InteractionBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	InteractionBox->SetCollisionResponseToAllChannels(ECR_Ignore);
	InteractionBox->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	InteractionBox->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);
	InteractionBox->SetCanEverAffectNavigation(false);

	DoorInteractable = CreateDefaultSubobject<UEI_InteractableComponent>(TEXT("DoorInteractable"));
	DoorInteractable->SetupAttachment(DoorPivot);
	DoorInteractable->SetRelativeLocation(FVector(0.0f, 0.0f, 125.0f));
	DoorInteractable->InteractableData.DisplayText = LOCTEXT("DoorOpenPrompt", "开门");
	DoorInteractable->InteractableData.TooltipText = LOCTEXT("DoorTooltip", "打开或关闭房门");
	DoorInteractable->InteractableData.InteractionType = EEI_InteractionType::EIT_Press;
	DoorInteractable->ActionTag = OakhavenTags::Action_Door;

	SmartObjectComponent = CreateDefaultSubobject<USmartObjectComponent>(TEXT("SmartObjectComponent"));
	SmartObjectComponent->SetupAttachment(SceneRoot);

	SmartObjectAffordance = CreateDefaultSubobject<UEGA_SmartObjectAffordanceComponent>(TEXT("SmartObjectAffordance"));
	SmartObjectAffordance->ObjectId = TEXT("SmartDoor");
	SmartObjectAffordance->DisplayName = LOCTEXT("DoorSOName", "房门");
	SmartObjectAffordance->InteractableTag = EGA_Tags::Interactable_Door;
	SmartObjectAffordance->SupportedActions = { TEXT("open"), TEXT("close"), TEXT("unlock"), TEXT("use") };
	SmartObjectAffordance->TargetPosture = EEGA_NPCPosture::Standing;
	SmartObjectAffordance->bRequireSmartObjectSlotClaim = false;
	SmartObjectAffordance->bAutoRegisterSmartObjectOnBeginPlay = true;
	SmartObjectAffordance->SlotApproachOffset = FVector(105.0f, 0.0f, 0.0f);
	SmartObjectAffordance->SlotApproachRotation = FRotator(0.0f, 180.0f, 0.0f);

	AutoNPCDoorSensorBox = CreateDefaultSubobject<UBoxComponent>(TEXT("AutoNPCDoorSensorBox"));
	AutoNPCDoorSensorBox->SetupAttachment(SceneRoot);
	AutoNPCDoorSensorBox->InitBoxExtent(FVector(175.0f, 175.0f, 115.0f));
	AutoNPCDoorSensorBox->SetRelativeLocation(FVector(0.0f, 0.0f, 100.0f));
	AutoNPCDoorSensorBox->SetCollisionProfileName(TEXT("OverlapOnlyPawn"));
	AutoNPCDoorSensorBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	AutoNPCDoorSensorBox->SetGenerateOverlapEvents(true);
	AutoNPCDoorSensorBox->SetCanEverAffectNavigation(false);

	MasterKeyItemTag = OakhavenTags::Item_Key_Master;
	DoorInteractMontage = TSoftObjectPtr<UAnimMontage>(FSoftObjectPath(
		TEXT("/Game/0_Cooker/Animations/Montages/Interaction/AM_C_Interact_DoorSync.AM_C_Interact_DoorSync")));
}

void AC_SmartDoorActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AC_SmartDoorActor, bIsOpen);
	DOREPLIFETIME(AC_SmartDoorActor, bIsLocked);
	DOREPLIFETIME(AC_SmartDoorActor, ActiveOpenYawDeg);
}

void AC_SmartDoorActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	RefreshHingeGeometry();
}

void AC_SmartDoorActor::BeginPlay()
{
	if (IsValid(SmartObjectAffordance))
	{
		SmartObjectAffordance->OwnershipNorm = (Ownership == EC_SmartPropOwnership::Public)
			? EEGA_OwnershipNorm::PublicFree
			: EEGA_OwnershipNorm::PrivateOwned;
		if (Ownership == EC_SmartPropOwnership::NPC && !OwnerResidentId.IsNone())
		{
			SmartObjectAffordance->OwnerEntityId = OwnerResidentId;
		}
		else if (Ownership == EC_SmartPropOwnership::Player)
		{
			SmartObjectAffordance->OwnerEntityId = FName(TEXT("Player"));
		}
		if (SmartObjectAffordance->SemanticVerbs.IsEmpty())
		{
			FEGA_AffordanceVerbSpec OpenVerb;
			OpenVerb.VerbName = FName(TEXT("open"));
			OpenVerb.OutcomeSummary = TEXT("开启房门通行；若门已上锁需持有对应钥匙");
			OpenVerb.bCountsAsCrimeIfNonOwner = (Ownership != EC_SmartPropOwnership::Public && bIsLocked);
			SmartObjectAffordance->SemanticVerbs.Add(OpenVerb);

			FEGA_AffordanceVerbSpec CloseVerb;
			CloseVerb.VerbName = FName(TEXT("close"));
			CloseVerb.OutcomeSummary = TEXT("关闭房门保持室内私密");
			SmartObjectAffordance->SemanticVerbs.Add(CloseVerb);

			FEGA_AffordanceVerbSpec UnlockVerb;
			UnlockVerb.VerbName = FName(TEXT("unlock"));
			UnlockVerb.OutcomeSummary = TEXT("使用对应房屋钥匙解锁房门");
			UnlockVerb.bCountsAsCrimeIfNonOwner = (Ownership != EC_SmartPropOwnership::Public);
			SmartObjectAffordance->SemanticVerbs.Add(UnlockVerb);
		}
	}

	Super::BeginPlay();

	RefreshHingeGeometry();
	if (IsValid(DoorMesh))
	{
		DoorMesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
		DoorMesh->SetCanEverAffectNavigation(false);
	}

	if (bSuppressOverlappingHouseMesh)
	{
		OakhavenSmartPropInternal::SuppressOverlappingHouseStaticMeshes(this, { TEXT("SM_Door_01"), TEXT("SM_Door_02") }, 75.0f);
	}

	if (!bIsOpen || FMath::IsNearlyZero(ActiveOpenYawDeg)) ActiveOpenYawDeg = OpenYawAngle;
	CurrentYawDeg = bIsOpen ? ActiveOpenYawDeg : 0.0f;
	if (IsValid(DoorPivot))
	{
		DoorPivot->SetRelativeRotation(FRotator(0.0f, CurrentYawDeg, 0.0f));
	}
	if (bIsOpen)
	{
		SetDoorLeafPawnCollisionSuppressed(true);
	}

	if (IsValid(DoorInteractable))
	{
		DoorInteractable->OnInteract.AddUniqueDynamic(this, &AC_SmartDoorActor::HandleDoorInteracted);
		RefreshDoorPromptText();
	}

	if (HasAuthority())
	{
		SyncAffordanceState();
		if (IsValid(AutoNPCDoorSensorBox))
		{
			AutoNPCDoorSensorBox->SetCollisionProfileName(TEXT("OverlapOnlyPawn"));
			AutoNPCDoorSensorBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
			AutoNPCDoorSensorBox->SetGenerateOverlapEvents(true);
			AutoNPCDoorSensorBox->SetCanEverAffectNavigation(false);
			AutoNPCDoorSensorBox->OnComponentBeginOverlap.AddUniqueDynamic(this, &AC_SmartDoorActor::HandleAutoNPCDoorBeginOverlap);
			AutoNPCDoorSensorBox->OnComponentEndOverlap.AddUniqueDynamic(this, &AC_SmartDoorActor::HandleAutoNPCDoorEndOverlap);
		}
		if (UUDSC_TimeWeatherComponent* TimeComp = OakhavenSmartPropInternal::ResolveTimeWeatherComponent(this))
		{
			BoundTimeWeatherComponent = TimeComp;
			TimeHourChangedHandle = TimeComp->OnHourChangedNative.AddUObject(
				this, &AC_SmartDoorActor::HandleObservedHourChanged);
		}
	}
}

void AC_SmartDoorActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ClearDoorSyncPrerequisite();
	bDoorCurveSyncActive = false;
	bDoorSyncObservedMontagePlaying = false;
	ActiveDoorSyncMontage.Reset();

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(DoorSuppressRestoreTimerHandle);
		World->GetTimerManager().ClearTimer(DoorContactActionTimerHandle);
		World->GetTimerManager().ClearTimer(AutoCloseDoorTimerHandle);
	}
	if (IsValid(AutoNPCDoorSensorBox))
	{
		AutoNPCDoorSensorBox->OnComponentBeginOverlap.RemoveDynamic(this, &AC_SmartDoorActor::HandleAutoNPCDoorBeginOverlap);
		AutoNPCDoorSensorBox->OnComponentEndOverlap.RemoveDynamic(this, &AC_SmartDoorActor::HandleAutoNPCDoorEndOverlap);
	}
	if (HasAuthority()) OakhavenSmartPropInternal::SetInstigatorHeldVisualSuppressed(PendingDoorSuppressedActor.Get(), TEXT("SmartDoor"), false);
	PendingDoorSuppressedActor.Reset();
	if (IsValid(DoorInteractable))
	{
		DoorInteractable->OnInteract.RemoveDynamic(this, &AC_SmartDoorActor::HandleDoorInteracted);
	}
	if (BoundTimeWeatherComponent.IsValid() && TimeHourChangedHandle.IsValid())
	{
		BoundTimeWeatherComponent->OnHourChangedNative.Remove(TimeHourChangedHandle);
	}
	TimeHourChangedHandle.Reset();
	BoundTimeWeatherComponent.Reset();
	Super::EndPlay(EndPlayReason);
}

void AC_SmartDoorActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!IsValid(DoorPivot))
	{
		SetActorTickEnabled(false);
		return;
	}

	if (RattleTimeRemaining > 0.0f)
	{
		RattleTimeRemaining = FMath::Max(0.0f, RattleTimeRemaining - DeltaSeconds);
		const float RattleAngle = (RattleTimeRemaining > 0.0f)
			? FMath::Sin(RattleTimeRemaining * 55.0f) * 3.5f * (RattleTimeRemaining / 0.35f)
			: 0.0f;
		DoorPivot->SetRelativeRotation(FRotator(0.0f, CurrentYawDeg + RattleAngle, 0.0f));
		if (RattleTimeRemaining <= 0.0f) SetActorTickEnabled(false);
		return;
	}

	if (bDoorCurveSyncActive)
	{
		DoorSyncElapsedSec += DeltaSeconds;
		SetDoorLeafPawnCollisionSuppressed(true);

		float CurveAlpha = 0.0f;
		const bool bHasLiveMontage = SampleDoorSyncCurveAlpha(CurveAlpha);
		if (bHasLiveMontage)
		{
			bDoorSyncObservedMontagePlaying = true;
			DoorSyncHighestAlpha = FMath::Max(DoorSyncHighestAlpha, FMath::Clamp(CurveAlpha, 0.0f, 1.0f));
			CurrentYawDeg = FMath::Lerp(DoorSyncStartYawDeg, DoorSyncTargetYawDeg, DoorSyncHighestAlpha);
			DoorPivot->SetRelativeRotation(FRotator(0.0f, CurrentYawDeg, 0.0f));
			if (DoorSyncHighestAlpha >= 0.995f)
			{
				CurrentYawDeg = DoorSyncTargetYawDeg;
				DoorPivot->SetRelativeRotation(FRotator(0.0f, CurrentYawDeg, 0.0f));
				bDoorCurveSyncActive = false;
				ClearDoorSyncPrerequisite();
			}
			return;
		}

		// 等待远程客户端 Montage 多播起播（最多 0.25s），期间保持静止绝不提前隔空开门
		if (!bDoorSyncObservedMontagePlaying && DoorSyncElapsedSec < 0.25f) return;

		// Montage 已播完/被打断/无视觉网格（专用服务器）：无缝切回平滑收尾
		bDoorCurveSyncActive = false;
		ClearDoorSyncPrerequisite();
	}

	const float EffectiveOpenYaw = FMath::IsNearlyZero(ActiveOpenYawDeg) ? OpenYawAngle : ActiveOpenYawDeg;
	const float TargetYaw = bIsOpen ? EffectiveOpenYaw : 0.0f;
	if (!FMath::IsNearlyEqual(CurrentYawDeg, TargetYaw, 0.15f))
	{
		// 门扇旋转期间对 Pawn 临时让行，彻底杜绝开关门扫撞把角色顶飞浮空
		SetDoorLeafPawnCollisionSuppressed(true);
		CurrentYawDeg = FMath::FInterpConstantTo(CurrentYawDeg, TargetYaw, DeltaSeconds, FMath::Max(30.0f, SwingSpeedDegPerSec));
		DoorPivot->SetRelativeRotation(FRotator(0.0f, CurrentYawDeg, 0.0f));

		if (FMath::IsNearlyEqual(CurrentYawDeg, TargetYaw, 0.15f))
		{
			CurrentYawDeg = TargetYaw;
			DoorPivot->SetRelativeRotation(FRotator(0.0f, CurrentYawDeg, 0.0f));
		}
		return;
	}

	if (bDoorPawnCollisionSuppressed)
	{
		// Keep open door leaves non-blocking to Pawns so double doors (e.g. Door_GuardWatchpost_02) never snag passing NPCs;
		// restore solid Pawn blocking once the door has swung shut and no pawn overlaps the leaf.
		if (bIsOpen)
		{
			SetActorTickEnabled(false);
			return;
		}
		if (IsAnyPawnOverlappingDoorLeaf()) return;
		SetDoorLeafPawnCollisionSuppressed(false);
	}

	SetActorTickEnabled(false);
}

void AC_SmartDoorActor::GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const
{
	TagContainer.AddTag(EGA_Tags::Interactable_Door);
}

bool AC_SmartDoorActor::OccupyStation(AActor* WorkerActor)
{
	if (!IsValid(WorkerActor)) return false;
	CurrentOccupant = WorkerActor;
	return true;
}

void AC_SmartDoorActor::VacateStation(AActor* WorkerActor)
{
	if (!IsValid(WorkerActor) || CurrentOccupant.Get() == WorkerActor) CurrentOccupant.Reset();
}

bool AC_SmartDoorActor::BeginWorkPostureAtStation(AActor* WorkerActor)
{
	return OccupyStation(WorkerActor);
}

void AC_SmartDoorActor::EndWorkPostureAtStation(AActor* WorkerActor)
{
	VacateStation(WorkerActor);
}

FTransform AC_SmartDoorActor::GetStationWorkTransform() const
{
	const FVector LocalOffset = IsValid(SmartObjectAffordance) ? SmartObjectAffordance->SlotApproachOffset : FVector(105.0f, 0.0f, 0.0f);
	const FVector WorldPos = GetActorTransform().TransformPosition(LocalOffset);
	const FRotator FacingRot = (GetActorLocation() - WorldPos).Rotation();
	return FTransform(FRotator(0.0f, FacingRot.Yaw, 0.0f), WorldPos);
}

FName AC_SmartDoorActor::GetStationAnchorId() const
{
	if (IsValid(SmartObjectAffordance) && !SmartObjectAffordance->ObjectId.IsNone()) return SmartObjectAffordance->ObjectId;
	return HouseId.IsNone() ? FName(TEXT("SmartDoor")) : FName(*FString::Printf(TEXT("Door_%s"), *HouseId.ToString()));
}

FGameplayTag AC_SmartDoorActor::GetInteractablePortTag() const
{
	return EGA_Tags::Interactable_Door;
}

FName AC_SmartDoorActor::GetInteractablePortId() const
{
	return GetStationAnchorId();
}

FVector AC_SmartDoorActor::GetInteractionApproachLocation(const AActor* RequestingActor) const
{
	if (IsValid(RequestingActor))
	{
		FVector StandLoc;
		FRotator FaceRot;
		ComputeDoorHandleApproachTransform(RequestingActor, StandLoc, FaceRot);
		return StandLoc;
	}
	return GetStationWorkTransform().GetLocation();
}

bool AC_SmartDoorActor::CanInteractWithPort(const AActor* RequestingActor, FName ItemOrParamId, FString& OutBlockedReason) const
{
	if (bIsLocked)
	{
		const FName AgentId = OakhavenSmartPropInternal::ResolveAgentResidentId(RequestingActor);
		const bool bOwnerNPC = bAllowOwnerNPCAutoUnlock && !OwnerResidentId.IsNone() && AgentId == OwnerResidentId;
		if (!bOwnerNPC && !DoesActorHaveRequiredKey(RequestingActor))
		{
			OutBlockedReason = TEXT("Door_Locked_NeedKey");
			return false;
		}
	}
	OutBlockedReason.Reset();
	return true;
}

bool AC_SmartDoorActor::ExecutePortInteraction(AActor* RequestingActor, FName ItemOrParamId, const FString& ExtraArgsJson, FString& OutFailureReason)
{
	if (!HasAuthority())
	{
		OutFailureReason = TEXT("NoAuthority");
		return false;
	}

	const FString ActionLower = ItemOrParamId.ToString().ToLower();
	if (ActionLower == TEXT("close"))
	{
		SetDoorOpenAuthoritative(false);
		OutFailureReason.Reset();
		return true;
	}

	if (!TryToggleOrUnlockDoor(RequestingActor, true))
	{
		OutFailureReason = TEXT("Door_Locked_NeedKey");
		return false;
	}
	OutFailureReason.Reset();
	return true;
}

bool AC_SmartDoorActor::DoesActorHaveRequiredKey(const AActor* Actor) const
{
	if (!IsValid(Actor)) return false;
	const UNI_InventoryBaseComponent* InvComp = OakhavenSmartPropInternal::ResolveInventoryComponent(Actor);
	if (!IsValid(InvComp)) return false;

	if (RequiredKeyItemTag.IsValid() && InvComp->HasItemByTag(RequiredKeyItemTag, 1, ENI_InventoryTagMatch::Exact)) return true;
	if (MasterKeyItemTag.IsValid() && InvComp->HasItemByTag(MasterKeyItemTag, 1, ENI_InventoryTagMatch::Exact)) return true;
	return false;
}

void AC_SmartDoorActor::ConfigureHouseDoor(FName InHouseId, EC_SmartPropOwnership InOwnership, FName InOwnerResidentId, bool bInLocked, FGameplayTag InKeyTag)
{
	HouseId = InHouseId;
	Ownership = InOwnership;
	OwnerResidentId = InOwnerResidentId;
	bIsLocked = bInLocked;
	bIsOpen = false;
	RequiredKeyItemTag = InKeyTag.IsValid() ? InKeyTag : OakhavenTags::ResolveHouseKeyTag(InHouseId);

	if (IsValid(SmartObjectAffordance))
	{
		SmartObjectAffordance->ObjectId = FName(*FString::Printf(TEXT("Door_%s"), *InHouseId.ToString()));
		SmartObjectAffordance->DisplayName = FText::Format(LOCTEXT("HouseDoorSOName", "{0} 房门"), FText::FromName(InHouseId));
		SmartObjectAffordance->bIsLocked = bIsLocked;
		SmartObjectAffordance->bIsOpen = bIsOpen;
		SmartObjectAffordance->OwnershipNorm = (Ownership == EC_SmartPropOwnership::Public)
			? EEGA_OwnershipNorm::PublicFree
			: EEGA_OwnershipNorm::PrivateOwned;
		SmartObjectAffordance->OwnerEntityId = (Ownership == EC_SmartPropOwnership::NPC)
			? OwnerResidentId
			: ((Ownership == EC_SmartPropOwnership::Player) ? FName(TEXT("Player")) : NAME_None);
	}

	RefreshDoorPromptText();
}

float AC_SmartDoorActor::ResolveAwayOpenYawForActor(const AActor* InstigatorActor) const
{
	const float OpenMag = FMath::Clamp(FMath::Abs(OpenYawAngle), 45.0f, 160.0f);
	if (!IsValid(InstigatorActor)) return OpenYawAngle;

	FVector LeafCenterLocal(60.0f, 0.0f, 0.0f);
	if (IsValid(DoorMesh))
	{
		if (const UStaticMesh* StaticMesh = DoorMesh->GetStaticMesh())
		{
			const FBox LocalBox = StaticMesh->GetBoundingBox();
			const FVector MeshRelLoc = DoorMesh->GetRelativeLocation();
			const FVector MeshScale = DoorMesh->GetRelativeScale3D().GetAbs();
			const FVector BoxCenter = 0.5f * ((LocalBox.Min + LocalBox.Max) * MeshScale) + MeshRelLoc;
			LeafCenterLocal = FVector(BoxCenter.X, BoxCenter.Y, 0.0f);
		}
	}
	if (LeafCenterLocal.IsNearlyZero()) LeafCenterLocal = FVector(60.0f, 0.0f, 0.0f);

	// 以关门基准位（Yaw=0）对比 ±OpenMag 两种开门终态的门板中心距角色距离，永远朝背离角色一侧推开
	const FVector PivotWorldLoc = IsValid(DoorPivot)
		? GetActorTransform().TransformPosition(DoorPivot->GetRelativeLocation())
		: GetActorLocation();
	const FTransform ClosedPivotTM(GetActorQuat(), PivotWorldLoc);
	const FVector PosOpenCenter = ClosedPivotTM.TransformPosition(FRotator(0.0f, OpenMag, 0.0f).RotateVector(LeafCenterLocal));
	const FVector NegOpenCenter = ClosedPivotTM.TransformPosition(FRotator(0.0f, -OpenMag, 0.0f).RotateVector(LeafCenterLocal));

	const FVector ActorLoc = InstigatorActor->GetActorLocation();
	const float DistPosSq = FVector::DistSquared2D(PosOpenCenter, ActorLoc);
	const float DistNegSq = FVector::DistSquared2D(NegOpenCenter, ActorLoc);
	return (DistPosSq >= DistNegSq) ? OpenMag : -OpenMag;
}

bool AC_SmartDoorActor::IsAnyPawnOverlappingDoorLeaf() const
{
	UWorld* World = GetWorld();
	if (!IsValid(World) || !IsValid(DoorMesh)) return false;

	const UStaticMesh* StaticMesh = DoorMesh->GetStaticMesh();
	if (!IsValid(StaticMesh)) return false;

	const FBox LocalBox = StaticMesh->GetBoundingBox();
	const FVector Scale = DoorMesh->GetComponentScale().GetAbs();
	const FVector HalfExtent = (LocalBox.GetExtent() * Scale) + FVector(12.0f, 12.0f, 4.0f);
	const FVector WorldCenter = DoorMesh->GetComponentTransform().TransformPosition(LocalBox.GetCenter());

	FCollisionObjectQueryParams ObjParams(ECC_Pawn);
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(SmartDoorLeafPawnClear), false, this);
	return World->OverlapAnyTestByObjectType(
		WorldCenter,
		DoorMesh->GetComponentQuat(),
		ObjParams,
		FCollisionShape::MakeBox(HalfExtent),
		QueryParams);
}

void AC_SmartDoorActor::SetDoorLeafPawnCollisionSuppressed(bool bSuppressed)
{
	if (bDoorPawnCollisionSuppressed == bSuppressed) return;
	bDoorPawnCollisionSuppressed = bSuppressed;
	if (IsValid(DoorMesh)) DoorMesh->SetCollisionResponseToChannel(ECC_Pawn, bSuppressed ? ECR_Ignore : ECR_Block);
}

void AC_SmartDoorActor::ComputeDoorHandleApproachTransform(const AActor* InstigatorActor, FVector& OutStandLoc, FRotator& OutFaceRot) const
{
	const FTransform PivotTM = IsValid(DoorPivot) ? DoorPivot->GetComponentTransform() : GetActorTransform();
	FVector HandleLocalInPivot(0.0f, 70.0f, 0.0f);
	FVector LeafNormalLocal(1.0f, 0.0f, 0.0f);
	float HalfThickness = 6.0f;

	if (IsValid(DoorMesh))
	{
		if (const UStaticMesh* StaticMesh = DoorMesh->GetStaticMesh())
		{
			const FBox LocalBox = StaticMesh->GetBoundingBox();
			const FVector MeshRelLoc = DoorMesh->GetRelativeLocation();
			const FVector MeshScale = DoorMesh->GetRelativeScale3D().GetAbs();
			const FVector BoxMin = LocalBox.Min * MeshScale + MeshRelLoc;
			const FVector BoxMax = LocalBox.Max * MeshScale + MeshRelLoc;
			const FVector BoxCenter = 0.5f * (BoxMin + BoxMax);
			const FVector BoxSize = BoxMax - BoxMin;

			if (BoxSize.Y >= BoxSize.X)
			{
				const bool bLatchAtMax = FMath::Abs(BoxMax.Y) >= FMath::Abs(BoxMin.Y);
				const float HingeY = bLatchAtMax ? BoxMin.Y : BoxMax.Y;
				const float LatchY = bLatchAtMax ? BoxMax.Y : BoxMin.Y;
				// 实测 SM_Door_01 铁环把手位于门板宽度 ~88–90% 处（100.7/112cm），直接对正铁环中心线！
				HandleLocalInPivot = FVector(BoxCenter.X, FMath::Lerp(HingeY, LatchY, 0.88f), 0.0f);
				LeafNormalLocal = FVector(1.0f, 0.0f, 0.0f);
				HalfThickness = FMath::Clamp(BoxSize.X * 0.5f, 3.0f, 18.0f);
			}
			else
			{
				const bool bLatchAtMax = FMath::Abs(BoxMax.X) >= FMath::Abs(BoxMin.X);
				const float HingeX = bLatchAtMax ? BoxMin.X : BoxMax.X;
				const float LatchX = bLatchAtMax ? BoxMax.X : BoxMin.X;
				HandleLocalInPivot = FVector(FMath::Lerp(HingeX, LatchX, 0.88f), BoxCenter.Y, 0.0f);
				LeafNormalLocal = FVector(0.0f, 1.0f, 0.0f);
				HalfThickness = FMath::Clamp(BoxSize.Y * 0.5f, 3.0f, 18.0f);
			}
		}
	}

	float SideSign = 1.0f;
	if (IsValid(InstigatorActor))
	{
		const FVector PlayerLocal = PivotTM.InverseTransformPosition(InstigatorActor->GetActorLocation());
		const float SignedDist = FVector::DotProduct(PlayerLocal - HandleLocalInPivot, LeafNormalLocal);
		SideSign = (SignedDist >= 0.0f) ? 1.0f : -1.0f;
	}

	const FVector HandleWorld = PivotTM.TransformPosition(HandleLocalInPivot);
	FVector OutwardNormal = PivotTM.TransformVectorNoScale(LeafNormalLocal * SideSign).GetSafeNormal2D();
	if (OutwardNormal.IsNearlyZero()) OutwardNormal = GetActorForwardVector().GetSafeNormal2D();
	const FVector FaceDir = -OutwardNormal;
	const FVector CharRight = FVector::CrossProduct(FVector::UpVector, FaceDir).GetSafeNormal2D();

	// AS_FS_Door_Interact 左手位于角色中心偏左 10cm（HandX=+10cm, HandY=39..42cm, Z=95cm）：站位相对铁环右偏 10cm、距门面 41cm，双侧均 0cm 侧偏正顶铁环！
	FVector CandidateStand = HandleWorld + OutwardNormal * (HalfThickness + 41.0f) + CharRight * 10.0f;
	// 房屋窄门框防护：若门框侧墙紧贴拉环外侧阻挡胶囊，自动向门心内收 12cm 防穿墙
	if (UWorld* World = GetWorld())
	{
		FCollisionQueryParams JambParams(SCENE_QUERY_STAT(SmartDoorJambClear), false, this);
		if (IsValid(InstigatorActor)) JambParams.AddIgnoredActor(InstigatorActor);
		const FVector TestCenter(CandidateStand.X, CandidateStand.Y, GetActorLocation().Z + 88.0f);
		if (World->OverlapBlockingTestByChannel(TestCenter, FQuat::Identity, ECC_Pawn, FCollisionShape::MakeCapsule(28.0f, 65.0f), JambParams))
		{
			const FVector HingeWorld = PivotTM.GetLocation();
			const FVector TowardHinge = (HingeWorld - HandleWorld).GetSafeNormal2D();
			if (!TowardHinge.IsNearlyZero()) CandidateStand += TowardHinge * 14.0f;
		}
	}

	OutStandLoc = CandidateStand;
	OutStandLoc.Z = GetActorLocation().Z;
	OutFaceRot = FRotator(0.0f, FaceDir.Rotation().Yaw, 0.0f);
}

bool AC_SmartDoorActor::CommitDoorToggleOrUnlockAuthoritative(AActor* InstigatorActor, bool bForceUnlockAttempt)
{
	if (!HasAuthority()) return false;

	if (bIsLocked)
	{
		const FName AgentId = OakhavenSmartPropInternal::ResolveAgentResidentId(InstigatorActor);
		const bool bOwnerNPC = bAllowOwnerNPCAutoUnlock && !OwnerResidentId.IsNone() && AgentId == OwnerResidentId;
		const bool bHasKey = DoesActorHaveRequiredKey(InstigatorActor);

		if (bForceUnlockAttempt && (bOwnerNPC || bHasKey))
		{
			if (bConsumeKeyOnUnlock && bHasKey && RequiredKeyItemTag.IsValid())
			{
				if (UNI_InventoryBaseComponent* InvComp = OakhavenSmartPropInternal::ResolveInventoryComponent(InstigatorActor))
				{
					InvComp->TryRemoveItemByTag(RequiredKeyItemTag, 1, ENI_InventoryTagMatch::Exact);
				}
			}

			bIsLocked = false;
			bUnlockedForActiveVisit = true;
			ActiveOpenYawDeg = ResolveAwayOpenYawForActor(InstigatorActor);
			bIsOpen = true;
			OnRep_DoorState();
			SyncAffordanceState();
			ForceNetUpdate();
			if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(this))
			{
				const FString DoorId = (IsValid(SmartObjectAffordance) && !SmartObjectAffordance->ObjectId.IsNone())
					? SmartObjectAffordance->ObjectId.ToString()
					: (!HouseId.IsNone() ? FString::Printf(TEXT("Door_%s"), *HouseId.ToString()) : GetName());
				const FName ActorId = !AgentId.IsNone()
					? AgentId
					: (IsValid(InstigatorActor) ? InstigatorActor->GetFName() : FName(TEXT("Player")));
				TelemetrySub->EmitGameplayDoorEvent(DoorId, ActorId, TEXT("player_toggle"), true, GetActorLocation());
			}
			OakhavenSmartPropInternal::SendInfoToast(InstigatorActor, LOCTEXT("DoorUnlockedToast", "已使用钥匙解锁并打开房门。"));
			return true;
		}

		Multicast_PlayLockedRattle();
		const FText KeyHint = RequiredKeyItemTag.IsValid()
			? FText::Format(LOCTEXT("DoorLockedWithKeyHint", "房门已上锁，需要钥匙：{0}"), FText::FromName(RequiredKeyItemTag.GetTagName()))
			: LOCTEXT("DoorLockedGeneric", "房门已上锁，需要对应钥匙。");
		OakhavenSmartPropInternal::SendInfoToast(InstigatorActor, KeyHint);
		return false;
	}

	const bool bTargetOpen = !bIsOpen;
	if (bTargetOpen) ActiveOpenYawDeg = ResolveAwayOpenYawForActor(InstigatorActor);
	SetDoorOpenAuthoritative(bTargetOpen);
	if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(this))
	{
		const FString DoorId = (IsValid(SmartObjectAffordance) && !SmartObjectAffordance->ObjectId.IsNone())
			? SmartObjectAffordance->ObjectId.ToString()
			: (!HouseId.IsNone() ? FString::Printf(TEXT("Door_%s"), *HouseId.ToString()) : GetName());
		const FName AgentId = OakhavenSmartPropInternal::ResolveAgentResidentId(InstigatorActor);
		const FName ActorId = !AgentId.IsNone()
			? AgentId
			: (IsValid(InstigatorActor) ? InstigatorActor->GetFName() : FName(TEXT("Player")));
		TelemetrySub->EmitGameplayDoorEvent(DoorId, ActorId, TEXT("player_toggle"), bIsOpen, GetActorLocation());
	}
	return true;
}

UAnimMontage* AC_SmartDoorActor::ResolveEffectiveDoorMontage() const
{
	static const TCHAR* SyncDoorMontagePath = TEXT("/Game/0_Cooker/Animations/Montages/Interaction/AM_C_Interact_DoorSync.AM_C_Interact_DoorSync");
	static const TCHAR* LegacyDoorMontagePath = TEXT("/Game/0_Cooker/Animations/Montages/Interaction/AM_C_Interact_DoorOpen.AM_C_Interact_DoorOpen");

	if (DoorInteractMontage.ToSoftObjectPath().IsValid())
	{
		if (UAnimMontage* Loaded = DoorInteractMontage.LoadSynchronous())
		{
			// 自动优先升级旧关卡序列化的 AM_C_Interact_DoorOpen -> 带 PropOpenAlpha 曲线的 AM_C_Interact_DoorSync
			if (Loaded->GetName() == TEXT("AM_C_Interact_DoorOpen"))
			{
				if (UAnimMontage* SyncLoaded = LoadObject<UAnimMontage>(nullptr, SyncDoorMontagePath)) return SyncLoaded;
			}
			return Loaded;
		}
	}
	if (UAnimMontage* SyncLoaded = LoadObject<UAnimMontage>(nullptr, SyncDoorMontagePath)) return SyncLoaded;
	return LoadObject<UAnimMontage>(nullptr, LegacyDoorMontagePath);
}

void AC_SmartDoorActor::ClearDoorSyncPrerequisite()
{
	if (USkeletalMeshComponent* PrevMesh = DoorSyncVisualMesh.Get(); IsValid(PrevMesh))
	{
		RemoveTickPrerequisiteComponent(PrevMesh);
	}
	DoorSyncVisualMesh.Reset();
}

bool AC_SmartDoorActor::SampleDoorSyncCurveAlpha(float& OutAlpha) const
{
	OutAlpha = 0.0f;
	USkeletalMeshComponent* VisualMesh = DoorSyncVisualMesh.Get();
	if (!IsValid(VisualMesh)) return false;
	UAnimInstance* AnimInst = VisualMesh->GetAnimInstance();
	if (!IsValid(AnimInst)) return false;

	UAnimMontage* SyncMtg = ActiveDoorSyncMontage.Get();
	const bool bPlayingTarget = IsValid(SyncMtg) ? AnimInst->Montage_IsPlaying(SyncMtg) : AnimInst->IsAnyMontagePlaying();
	if (!bPlayingTarget) return false;

	float Val = 0.0f;
	if (AnimInst->GetCurveValue(FName(TEXT("PropOpenAlpha")), Val))
	{
		OutAlpha = FMath::Clamp(Val, 0.0f, 1.0f);
		return true;
	}

	if (IsValid(SyncMtg))
	{
		const float Pos = AnimInst->Montage_GetPosition(SyncMtg);
		const float Len = FMath::Max(0.20f, SyncMtg->GetPlayLength());
		const float U = FMath::Clamp((Pos / Len - 0.354f) / 0.462f, 0.0f, 1.0f);
		const float Smooth = U * U * (3.0f - 2.0f * U);
		OutAlpha = FMath::Pow(Smooth, 1.65f);
		return true;
	}
	return false;
}

void AC_SmartDoorActor::Multicast_BeginDoorPropSync_Implementation(AActor* InstigatorActor, bool bTargetOpen, float TargetOpenYawDeg)
{
	ClearDoorSyncPrerequisite();
	bDoorCurveSyncActive = false;
	bDoorSyncObservedMontagePlaying = false;
	DoorSyncElapsedSec = 0.0f;
	DoorSyncHighestAlpha = 0.0f;
	DoorSyncStartYawDeg = CurrentYawDeg;
	DoorSyncTargetYawDeg = bTargetOpen ? TargetOpenYawDeg : 0.0f;
	ActiveDoorSyncMontage = ResolveEffectiveDoorMontage();

	if (GetNetMode() != NM_DedicatedServer && IsValid(InstigatorActor))
	{
		if (USkeletalMeshComponent* VisualMesh = UCB_InteractionMotionComponent::ResolveVisualMeshForActor(InstigatorActor))
		{
			DoorSyncVisualMesh = VisualMesh;
			AddTickPrerequisiteComponent(VisualMesh);
			bDoorCurveSyncActive = true;
		}
	}

	SetDoorLeafPawnCollisionSuppressed(true);
	SetActorTickEnabled(true);
}

void AC_SmartDoorActor::BeginDoorInteractWithWalk(AActor* InstigatorActor)
{
	if (!HasAuthority() || !IsValid(InstigatorActor)) return;

	UCB_InteractionMotionComponent* MotionComp = UCB_InteractionMotionComponent::ResolveForActor(InstigatorActor);
	if (!IsValid(MotionComp) || !IsValid(DoorInteractable))
	{
		TryToggleOrUnlockDoor(InstigatorActor, true);
		return;
	}

	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(DoorContactActionTimerHandle);

	FVector StandLoc;
	FRotator FaceRot;
	ComputeDoorHandleApproachTransform(InstigatorActor, StandLoc, FaceRot);

	UAnimMontage* EffectiveMontage = ResolveEffectiveDoorMontage();
	const TSoftObjectPtr<UAnimMontage> EffectiveMontageSoft(EffectiveMontage);

	FCB_InteractionWalkApproachParams WalkParams;
	WalkParams.TargetLocation = StandLoc;
	WalkParams.TargetRotation = FaceRot;
	WalkParams.TargetActor = this;
	WalkParams.WatchMontage = EffectiveMontageSoft.ToSoftObjectPath().IsValid() ? EffectiveMontageSoft : DoorInteractMontage;
	WalkParams.ActionLockDuration = 1.30f;
	WalkParams.ArrivalPosToleranceCm = 6.0f;
	WalkParams.ArrivalYawToleranceDeg = 6.0f;
	WalkParams.MaxApproachSeconds = 2.6f;
	WalkParams.bAllowPlayerCancel = true;
	WalkParams.LockReason = TEXT("SmartDoor");

	TWeakObjectPtr<AActor> WeakInstigator(InstigatorActor);
	MotionComp->BeginNaturalWalkAndLock(WalkParams, FCB_OnWalkApproachFinished::CreateWeakLambda(this, [this, WeakInstigator](bool bArrived)
	{
		if (!bArrived || !HasAuthority()) return;
		AActor* Actor = WeakInstigator.Get();
		if (!IsValid(Actor) || !IsValid(DoorInteractable)) return;

		UAnimMontage* SyncMontage = ResolveEffectiveDoorMontage();
		const TSoftObjectPtr<UAnimMontage> SyncMontageSoft(SyncMontage);
		const TSoftObjectPtr<UAnimMontage>& PlaySoft = SyncMontageSoft.ToSoftObjectPath().IsValid() ? SyncMontageSoft : DoorInteractMontage;

		OakhavenSmartPropInternal::SetInstigatorHeldVisualSuppressed(PendingDoorSuppressedActor.Get(), TEXT("SmartDoor"), false);
		PendingDoorSuppressedActor = Actor;
		OakhavenSmartPropInternal::SetInstigatorHeldVisualSuppressed(Actor, TEXT("SmartDoor"), true);
		DoorInteractable->TriggerOneShotInteractionMontage(Actor, PlaySoft);

		if (UWorld* World = GetWorld())
		{
			const float SuppressDelay = OakhavenSmartPropInternal::ResolveSmartPropMontageSuppressDuration(PlaySoft, 1.15f);
			World->GetTimerManager().ClearTimer(DoorSuppressRestoreTimerHandle);
			World->GetTimerManager().SetTimer(DoorSuppressRestoreTimerHandle, FTimerDelegate::CreateWeakLambda(this, [this]()
			{
				OakhavenSmartPropInternal::SetInstigatorHeldVisualSuppressed(PendingDoorSuppressedActor.Get(), TEXT("SmartDoor"), false);
				PendingDoorSuppressedActor.Reset();
			}), SuppressDelay, false);
		}

		// 帧锁人+物同步：先启动全端 PropOpenAlpha 曲线帧锁同步（手触门环前曲线为 0，门扇严丝合缝静止，随手推拉实时旋转），再提交权威开关状态！
		const bool bCanOpenOrToggle = !bIsLocked || DoesActorHaveRequiredKey(Actor)
			|| (bAllowOwnerNPCAutoUnlock && !OwnerResidentId.IsNone() && OakhavenSmartPropInternal::ResolveAgentResidentId(Actor) == OwnerResidentId);
		if (bCanOpenOrToggle)
		{
			const bool bTargetOpen = bIsLocked ? true : !bIsOpen;
			const float TargetYaw = bTargetOpen ? ResolveAwayOpenYawForActor(Actor) : 0.0f;
			Multicast_BeginDoorPropSync(Actor, bTargetOpen, TargetYaw);
			CommitDoorToggleOrUnlockAuthoritative(Actor, true);
			return;
		}

		// 上锁缺钥匙时在手触门把瞬间触发门锁抖动
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().ClearTimer(DoorContactActionTimerHandle);
			World->GetTimerManager().SetTimer(DoorContactActionTimerHandle, FTimerDelegate::CreateWeakLambda(this, [this, WeakInstigator]()
			{
				if (HasAuthority()) CommitDoorToggleOrUnlockAuthoritative(WeakInstigator.Get(), true);
			}), 0.28f, false);
		}
		else
		{
			CommitDoorToggleOrUnlockAuthoritative(Actor, true);
		}
	}));
}

bool AC_SmartDoorActor::TryToggleOrUnlockDoor(AActor* InstigatorActor, bool bForceUnlockAttempt)
{
	if (!HasAuthority()) return false;
	const bool bSuccess = CommitDoorToggleOrUnlockAuthoritative(InstigatorActor, bForceUnlockAttempt);
	if (bSuccess && IsValid(DoorInteractable) && IsValid(InstigatorActor))
	{
		OakhavenSmartPropInternal::SetInstigatorHeldVisualSuppressed(PendingDoorSuppressedActor.Get(), TEXT("SmartDoor"), false);
		PendingDoorSuppressedActor = InstigatorActor;
		OakhavenSmartPropInternal::SetInstigatorHeldVisualSuppressed(InstigatorActor, TEXT("SmartDoor"), true);
		DoorInteractable->TriggerOneShotInteractionMontage(InstigatorActor, DoorInteractMontage);
		if (UWorld* World = GetWorld())
		{
			const float Delay = OakhavenSmartPropInternal::ResolveSmartPropMontageSuppressDuration(DoorInteractMontage, 1.15f);
			World->GetTimerManager().ClearTimer(DoorSuppressRestoreTimerHandle);
			World->GetTimerManager().SetTimer(DoorSuppressRestoreTimerHandle, FTimerDelegate::CreateWeakLambda(this, [this]()
			{
				OakhavenSmartPropInternal::SetInstigatorHeldVisualSuppressed(PendingDoorSuppressedActor.Get(), TEXT("SmartDoor"), false);
				PendingDoorSuppressedActor.Reset();
			}), Delay, false);
		}
	}
	return bSuccess;
}

void AC_SmartDoorActor::SetDoorLockedAuthoritative(bool bNewLocked)
{
	if (!HasAuthority()) return;
	if (bIsLocked == bNewLocked)
	{
		SyncAffordanceState();
		return;
	}
	bIsLocked = bNewLocked;
	if (bIsLocked) bIsOpen = false;
	OnRep_DoorState();
	SyncAffordanceState();
	ForceNetUpdate();
}

void AC_SmartDoorActor::SetDoorOpenAuthoritative(bool bNewOpen)
{
	if (!HasAuthority()) return;
	if (bIsOpen == bNewOpen)
	{
		SyncAffordanceState();
		return;
	}
	if (bNewOpen && FMath::IsNearlyZero(ActiveOpenYawDeg)) ActiveOpenYawDeg = OpenYawAngle;
	bIsOpen = bNewOpen;
	OnRep_DoorState();
	SyncAffordanceState();
	ForceNetUpdate();
}

bool AC_SmartDoorActor::ExecuteAuthoritativeDoorOperation(
	AActor* CallerActor,
	FName CallerEntityId,
	FName Operation,
	FCB_EGADoorOperationResult& InOutResult)
{
	if (!HasAuthority()) return false;

	const FString OpLower = Operation.ToString().TrimStartAndEnd().ToLower();
	const FName DoorObjId = (IsValid(SmartObjectAffordance) && !SmartObjectAffordance->ObjectId.IsNone())
		? SmartObjectAffordance->ObjectId
		: (!HouseId.IsNone() ? FName(*FString::Printf(TEXT("Door_%s"), *HouseId.ToString())) : GetFName());
	const bool bCurrentlyLocked = bIsLocked || (IsValid(SmartObjectAffordance) && SmartObjectAffordance->bIsLocked);

	bool bIsAuthorized = false;
	if (!OwnerResidentId.IsNone() && !CallerEntityId.IsNone() && CallerEntityId == OwnerResidentId) bIsAuthorized = true;
	if (!bIsAuthorized && IsValid(CallerActor))
	{
		if (const APawn* CallerPawn = Cast<APawn>(CallerActor); IsValid(CallerPawn) && CallerPawn->IsPlayerControlled())
		{
			bIsAuthorized = true;
		}
		else if (DoesActorHaveRequiredKey(CallerActor))
		{
			bIsAuthorized = true;
		}
		else if (const UEGA_AgentComponent* CallerAgent = CallerActor->FindComponentByClass<UEGA_AgentComponent>())
		{
			const bool bIsTownGuard = CallerAgent->AuthorizedKnowledgeTags.HasTag(EGA_Tags::Knowledge_TownGuard)
				|| (IsValid(CallerAgent->CharacterCard) && CallerAgent->CharacterCard->KnowledgePermissionTags.HasTag(EGA_Tags::Knowledge_TownGuard));
			if ((!OwnerResidentId.IsNone() && CallerAgent->ResolveEffectiveNPCId() == OwnerResidentId) || bIsTownGuard)
			{
				bIsAuthorized = true;
			}
		}
	}

	const FName EffectiveCallerId = !CallerEntityId.IsNone()
		? CallerEntityId
		: OakhavenSmartPropInternal::ResolveAgentResidentId(CallerActor);

	InOutResult.bHandled = true;

	if (OpLower == TEXT("open") || OpLower.IsEmpty())
	{
		if (bCurrentlyLocked && !bIsAuthorized)
		{
			Multicast_PlayLockedRattle();
			InOutResult.bSucceeded = false;
			InOutResult.bIsOpen = false;
			InOutResult.bIsLocked = true;
			InOutResult.ErrorCode = TEXT("DoorLocked");
			InOutResult.Detail = FString::Printf(
				TEXT("Door '%s' is locked (owner=%s); unauthorized caller cannot open it."),
				*DoorObjId.ToString(),
				*OwnerResidentId.ToString());
			return false;
		}

		if (bCurrentlyLocked)
		{
			bUnlockedForActiveVisit = true;
			SetDoorLockedAuthoritative(false);
		}
		ActiveOpenYawDeg = ResolveAwayOpenYawForActor(CallerActor);
		SetDoorOpenAuthoritative(true);

		if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(this))
		{
			TelemetrySub->EmitGameplayDoorEvent(DoorObjId.ToString(), EffectiveCallerId, TEXT("tool_open"), true, GetActorLocation());
		}

		InOutResult.bSucceeded = true;
		InOutResult.bIsOpen = bIsOpen;
		InOutResult.bIsLocked = bIsLocked;
		InOutResult.Detail = FString::Printf(TEXT("Opened door '%s'."), *DoorObjId.ToString());
		return true;
	}

	if (OpLower == TEXT("close"))
	{
		SetDoorOpenAuthoritative(false);

		if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(this))
		{
			TelemetrySub->EmitGameplayDoorEvent(DoorObjId.ToString(), EffectiveCallerId, TEXT("tool_close"), false, GetActorLocation());
		}

		InOutResult.bSucceeded = true;
		InOutResult.bIsOpen = bIsOpen;
		InOutResult.bIsLocked = bIsLocked;
		InOutResult.Detail = FString::Printf(TEXT("Closed door '%s'."), *DoorObjId.ToString());
		return true;
	}

	if (OpLower == TEXT("unlock") || OpLower == TEXT("lock"))
	{
		const bool bShouldLock = (OpLower == TEXT("lock"));
		if (!bIsAuthorized)
		{
			InOutResult.bSucceeded = false;
			InOutResult.bIsOpen = bIsOpen;
			InOutResult.bIsLocked = bCurrentlyLocked;
			InOutResult.ErrorCode = TEXT("DoorLocked");
			InOutResult.Detail = FString::Printf(
				TEXT("Caller lacks key/authority to %s door '%s'."),
				bShouldLock ? TEXT("lock") : TEXT("unlock"),
				*DoorObjId.ToString());
			return false;
		}

		bUnlockedForActiveVisit = !bShouldLock;
		SetDoorLockedAuthoritative(bShouldLock);

		if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(this))
		{
			TelemetrySub->EmitGameplayDoorEvent(
				DoorObjId.ToString(),
				EffectiveCallerId,
				bShouldLock ? TEXT("tool_lock") : TEXT("tool_unlock"),
				bIsOpen,
				GetActorLocation());
		}

		InOutResult.bSucceeded = true;
		InOutResult.bIsOpen = bIsOpen;
		InOutResult.bIsLocked = bIsLocked;
		InOutResult.Detail = FString::Printf(
			TEXT("%s door '%s'."),
			bShouldLock ? TEXT("Locked") : TEXT("Unlocked"),
			*DoorObjId.ToString());
		return true;
	}

	InOutResult.bSucceeded = false;
	InOutResult.bIsOpen = bIsOpen;
	InOutResult.bIsLocked = bCurrentlyLocked;
	InOutResult.ErrorCode = TEXT("UnsupportedDoorOperation");
	InOutResult.Detail = FString::Printf(TEXT("Unsupported door operation '%s'."), *Operation.ToString());
	return false;
}

void AC_SmartDoorActor::OnRep_DoorState()
{
	RefreshDoorPromptText();
	SetDoorLeafPawnCollisionSuppressed(true);
	SetActorTickEnabled(true);
}

void AC_SmartDoorActor::HandleDoorInteracted(UEI_InteractorComponent* Interactor, UEI_InteractableComponent* Interactable, bool bIsLocal)
{
	if (!HasAuthority() || !IsValid(Interactor)) return;
	BeginDoorInteractWithWalk(Interactor->GetOwner());
}

void AC_SmartDoorActor::HandleAutoNPCDoorBeginOverlap(
	UPrimitiveComponent* OverlappedComponent,
	AActor* OtherActor,
	UPrimitiveComponent* OtherComp,
	int32 OtherBodyIndex,
	bool bFromSweep,
	const FHitResult& SweepResult)
{
	if (!HasAuthority() || !IsValid(OtherActor)) return;

	const ACharacter* EnteringChar = Cast<ACharacter>(OtherActor);
	if (!IsValid(EnteringChar) || EnteringChar->IsPlayerControlled()) return;

	const UEGA_AgentComponent* AgentComp = OtherActor->FindComponentByClass<UEGA_AgentComponent>();
	if (!IsValid(AgentComp)) return;

	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(AutoCloseDoorTimerHandle);

	const FName EnteringNPCId = AgentComp->ResolveEffectiveNPCId();
	LastAutoDoorNPCId = EnteringNPCId;

	if (bIsOpen)
	{
		SetDoorLeafPawnCollisionSuppressed(true);
		return;
	}

	bool bAutoOpenedNow = false;
	if (!bIsLocked)
	{
		ActiveOpenYawDeg = ResolveAwayOpenYawForActor(OtherActor);
		SetDoorOpenAuthoritative(true);
		bAutoOpenedNow = bIsOpen;
	}
	else if (bAllowOwnerNPCAutoUnlock && !OwnerResidentId.IsNone() && EnteringNPCId == OwnerResidentId)
	{
		SetDoorLockedAuthoritative(false);
		ActiveOpenYawDeg = ResolveAwayOpenYawForActor(OtherActor);
		SetDoorOpenAuthoritative(true);
		bAutoOpenedNow = bIsOpen;
	}
	else
	{
		// Interior thumb-turn exit latch: allow any non-player NPC trapped inside a locked house to temporarily
		// unlatch and exit without permanently unlocking exterior entry (bIsLocked remains true after auto_close).
		if (UWorld* World = GetWorld())
		{
			FHitResult RoofHit;
			FCollisionQueryParams RoofParams(SCENE_QUERY_STAT(SmartDoorInteriorExitCheck), false, this);
			RoofParams.AddIgnoredActor(OtherActor);
			const FVector NPCOrigin = OtherActor->GetActorLocation();
			const bool bInsideBuildingUnderRoof = World->LineTraceSingleByChannel(
				RoofHit,
				NPCOrigin + FVector(0.0f, 0.0f, 80.0f),
				NPCOrigin + FVector(0.0f, 0.0f, 520.0f),
				ECC_WorldStatic,
				RoofParams);
			if (bInsideBuildingUnderRoof)
			{
				ActiveOpenYawDeg = ResolveAwayOpenYawForActor(OtherActor);
				SetDoorOpenAuthoritative(true);
				bAutoOpenedNow = bIsOpen;
			}
		}
	}

	if (bAutoOpenedNow)
	{
		if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(this))
		{
			const FString DoorId = (IsValid(SmartObjectAffordance) && !SmartObjectAffordance->ObjectId.IsNone())
				? SmartObjectAffordance->ObjectId.ToString()
				: (!HouseId.IsNone() ? FString::Printf(TEXT("Door_%s"), *HouseId.ToString()) : GetName());
			TelemetrySub->EmitGameplayDoorEvent(DoorId, EnteringNPCId, TEXT("auto_open"), true, GetActorLocation());
		}
	}
}

void AC_SmartDoorActor::HandleAutoNPCDoorEndOverlap(
	UPrimitiveComponent* OverlappedComponent,
	AActor* OtherActor,
	UPrimitiveComponent* OtherComp,
	int32 OtherBodyIndex)
{
	if (!HasAuthority() || !IsValid(OtherActor)) return;

	const ACharacter* ExitingChar = Cast<ACharacter>(OtherActor);
	if (!IsValid(ExitingChar) || ExitingChar->IsPlayerControlled()) return;

	const UEGA_AgentComponent* AgentComp = OtherActor->FindComponentByClass<UEGA_AgentComponent>();
	if (!IsValid(AgentComp)) return;

	LastAutoDoorNPCId = AgentComp->ResolveEffectiveNPCId();

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(AutoCloseDoorTimerHandle);
		World->GetTimerManager().SetTimer(
			AutoCloseDoorTimerHandle,
			this,
			&AC_SmartDoorActor::TryAutoCloseDoorAfterNPCExit,
			2.2f,
			false);
	}
}

void AC_SmartDoorActor::TryAutoCloseDoorAfterNPCExit()
{
	if (!HasAuthority() || !bIsOpen || !IsValid(AutoNPCDoorSensorBox)) return;

	TSet<AActor*> OverlappingPawns;
	AutoNPCDoorSensorBox->GetOverlappingActors(OverlappingPawns, APawn::StaticClass());
	for (const AActor* OverlappingActor : OverlappingPawns)
	{
		if (IsValid(OverlappingActor)) return;
	}

	SetDoorOpenAuthoritative(false);
	if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(this))
	{
		const FString DoorId = (IsValid(SmartObjectAffordance) && !SmartObjectAffordance->ObjectId.IsNone())
			? SmartObjectAffordance->ObjectId.ToString()
			: (!HouseId.IsNone() ? FString::Printf(TEXT("Door_%s"), *HouseId.ToString()) : GetName());
		TelemetrySub->EmitGameplayDoorEvent(DoorId, LastAutoDoorNPCId, TEXT("auto_close"), false, GetActorLocation());
	}

	bool bNearbyActiveErrandVisitor = false;
	if (UWorld* World = GetWorld())
	{
		const FVector DoorLoc = GetActorLocation();
		for (TActorIterator<ACB_EGATownNPCCharacter> It(World); It; ++It)
		{
			const ACB_EGATownNPCCharacter* NearbyNPC = *It;
			if (!IsValid(NearbyNPC) || NearbyNPC->IsPermanentlyDeceased()) continue;
			const UEGA_AgentComponent* NearbyAgent = NearbyNPC->GetAgentComponent();
			if (!IsValid(NearbyAgent) || NearbyAgent->ResolveEffectiveNPCId() == OwnerResidentId) continue;
			if (NearbyAgent->HasOpenAgentTasks() && FVector::DistSquared(NearbyNPC->GetActorLocation(), DoorLoc) <= FMath::Square(450.0f))
			{
				bNearbyActiveErrandVisitor = true;
				break;
			}
		}
		if (!bNearbyActiveErrandVisitor)
		{
			for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
			{
				const APlayerController* PC = It->Get();
				const APawn* PlayerPawn = IsValid(PC) ? PC->GetPawn() : nullptr;
				if (IsValid(PlayerPawn) && FVector::DistSquared(PlayerPawn->GetActorLocation(), DoorLoc) <= FMath::Square(450.0f))
				{
					bNearbyActiveErrandVisitor = true;
					break;
				}
			}
		}
	}

	if (!OwnerResidentId.IsNone()
		&& LastAutoDoorNPCId == OwnerResidentId
		&& !bUnlockedForActiveVisit
		&& !bNearbyActiveErrandVisitor)
	{
		if (const UUDSC_TimeWeatherComponent* TimeComp = OakhavenSmartPropInternal::ResolveTimeWeatherComponent(this))
		{
			const float HourOfDay = FMath::Fmod(
				static_cast<float>(UUDSC_TimeWeatherComponent::TimeOfDayToMinutes(TimeComp->GetTimeOfDay())) / 60.0f,
				24.0f);
			if (HourOfDay >= 20.5f || HourOfDay < 6.0f)
			{
				SetDoorLockedAuthoritative(true);
			}
		}
	}
}

void AC_SmartDoorActor::HandleObservedHourChanged(int32 NewHour, const FUDSC_TimeWeatherState& /*State*/)
{
	if (!HasAuthority()) return;
	if (NewHour >= 6 && NewHour < 22)
	{
		bUnlockedForActiveVisit = false;
		if (bIsLocked || (IsValid(SmartObjectAffordance) && SmartObjectAffordance->bIsLocked))
		{
			SetDoorLockedAuthoritative(false);
		}
	}
}

void AC_SmartDoorActor::Multicast_PlayLockedRattle_Implementation()
{
	RattleTimeRemaining = 0.35f;
	SetActorTickEnabled(true);
}

void AC_SmartDoorActor::RefreshHingeGeometry()
{
	if (!IsValid(DoorPivot) || !IsValid(DoorMesh)) return;

	FVector HingeOffset = ManualHingeOffset;
	FVector DoorCenterLocal = FVector(55.0f, 0.0f, 110.0f);
	if (const UStaticMesh* StaticMesh = DoorMesh->GetStaticMesh())
	{
		const FBox LocalBox = StaticMesh->GetBoundingBox();
		DoorCenterLocal = LocalBox.GetCenter();

		if (bAutoDetectHingeFromBounds)
		{
			const FVector Size = LocalBox.GetSize();
			// 判断门板宽度在 X 还是 Y 轴，仅在枢轴大致居中时平移到合页边
			if (Size.Y >= Size.X)
			{
				const bool bAlreadyEdgePivoted = FMath::Abs(LocalBox.Min.Y) < 8.0f || FMath::Abs(LocalBox.Max.Y) < 8.0f;
				HingeOffset = bAlreadyEdgePivoted ? FVector::ZeroVector : FVector(0.0f, LocalBox.Min.Y, 0.0f);
			}
			else
			{
				const bool bAlreadyEdgePivoted = FMath::Abs(LocalBox.Min.X) < 8.0f || FMath::Abs(LocalBox.Max.X) < 8.0f;
				HingeOffset = bAlreadyEdgePivoted ? FVector::ZeroVector : FVector(LocalBox.Min.X, 0.0f, 0.0f);
			}
		}
	}

	DoorPivot->SetRelativeLocation(HingeOffset);
	DoorMesh->SetRelativeLocation(-HingeOffset);
	if (IsValid(InteractionBox))
	{
		InteractionBox->SetRelativeLocation(DoorCenterLocal - HingeOffset);
	}
	if (IsValid(DoorInteractable))
	{
		DoorInteractable->SetRelativeLocation(DoorCenterLocal - HingeOffset + FVector(0.0f, 0.0f, 15.0f));
	}
	if (IsValid(AutoNPCDoorSensorBox))
	{
		AutoNPCDoorSensorBox->SetRelativeLocation(FVector(DoorCenterLocal.X, DoorCenterLocal.Y, 100.0f));
	}
}

void AC_SmartDoorActor::RefreshDoorPromptText()
{
	if (!IsValid(DoorInteractable)) return;

	FText Display;
	FText Tooltip;
	if (bIsLocked)
	{
		Display = LOCTEXT("DoorPromptLocked", "解锁房门（已上锁）");
		Tooltip = RequiredKeyItemTag.IsValid()
			? FText::Format(LOCTEXT("DoorTipLockedKey", "需要钥匙：{0}"), FText::FromName(RequiredKeyItemTag.GetTagName()))
			: LOCTEXT("DoorTipLocked", "需要对应房门钥匙");
	}
	else if (bIsOpen)
	{
		Display = LOCTEXT("DoorPromptClose", "关门");
		Tooltip = LOCTEXT("DoorTipClose", "关闭房门");
	}
	else
	{
		Display = LOCTEXT("DoorPromptOpen", "开门");
		Tooltip = LOCTEXT("DoorTipOpen", "推开房门");
	}

	if (HasAuthority())
	{
		DoorInteractable->SetDisplayText(Display);
		DoorInteractable->SetTooltipText(Tooltip);
	}
	else
	{
		DoorInteractable->InteractableData.DisplayText = Display;
		DoorInteractable->InteractableData.TooltipText = Tooltip;
		DoorInteractable->RefreshInteractableData();
	}
}

void AC_SmartDoorActor::SyncAffordanceState()
{
	if (!HasAuthority() || !IsValid(SmartObjectAffordance)) return;
	SmartObjectAffordance->SetLockedAuthoritative(bIsLocked);
	SmartObjectAffordance->SetOpenAuthoritative(bIsOpen);
}

// =================================================================================================
// 2. AC_SmartBedActor
// =================================================================================================

AC_SmartBedActor::AC_SmartBedActor()
{
	bReplicates = true;
	SetReplicateMovement(false);

	// SM_Bed 沿局部 Y 轴为床长（-Y 床头 / +Y 床尾），局部 +X 侧面向室内开阔地板；X=124 紧贴床沿外侧且稳过胶囊清障
	WakeLocOffset = FVector(124.0f, 12.0f, 96.0f);
	WakeRotOffset = FRotator::ZeroRotator;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> DefaultBedMesh(
		TEXT("/Game/StylizedIsland/Mesh/Props/SM_Bed/SM_Bed/SM_Bed.SM_Bed"));
	if (DefaultBedMesh.Succeeded() && IsValid(RootMeshComponent))
	{
		RootMeshComponent->SetStaticMesh(DefaultBedMesh.Object);
		RootMeshComponent->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
		RootMeshComponent->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);
	}

	SmartObjectComponent = CreateDefaultSubobject<USmartObjectComponent>(TEXT("SmartObjectComponent"));
	SmartObjectComponent->SetupAttachment(SceneRoot);

	SmartObjectAffordance = CreateDefaultSubobject<UEGA_SmartObjectAffordanceComponent>(TEXT("SmartObjectAffordance"));
	SmartObjectAffordance->ObjectId = TEXT("SmartBed");
	SmartObjectAffordance->DisplayName = LOCTEXT("BedSOName", "床铺");
	SmartObjectAffordance->InteractableTag = EGA_Tags::Interactable_Bed;
	SmartObjectAffordance->SupportedActions = { TEXT("sleep"), TEXT("rest"), TEXT("use") };
	SmartObjectAffordance->TargetPosture = EEGA_NPCPosture::Sleeping;
	SmartObjectAffordance->bRequireSmartObjectSlotClaim = true;
	SmartObjectAffordance->bAutoRegisterSmartObjectOnBeginPlay = true;
	SmartObjectAffordance->SlotApproachOffset = FVector(124.0f, 12.0f, 0.0f);
	SmartObjectAffordance->SlotApproachRotation = FRotator(0.0f, 0.0f, 0.0f);
	SmartObjectAffordance->DefaultUseDurationSeconds = 12.0f;

	SleepMontage = TSoftObjectPtr<UAnimMontage>(FSoftObjectPath(
		TEXT("/Game/0_Cooker/Animations/Montages/Interaction/AM_C_Interact_Sleep.AM_C_Interact_Sleep")));
	BedWakeMontage = TSoftObjectPtr<UAnimMontage>(FSoftObjectPath(
		TEXT("/Game/0_Cooker/Animations/Montages/Interaction/AM_C_Interact_BedWake.AM_C_Interact_BedWake")));
}

void AC_SmartBedActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AC_SmartBedActor, HouseId);
	DOREPLIFETIME(AC_SmartBedActor, Ownership);
	DOREPLIFETIME(AC_SmartBedActor, OwnerResidentId);
	DOREPLIFETIME(AC_SmartBedActor, OwnerDisplayName);
}

void AC_SmartBedActor::BeginPlay()
{
	// 自动迁移旧版地图已序列化的床边偏移与下床蒙太奇路径，确保 L_AnimQA_Studio 与全镇旧床铺立即可用物理多段上下床！
	if (WakeLocOffset.Equals(FVector(150.0f, 0.0f, 96.0f), 1.5f)
		|| WakeLocOffset.Equals(FVector(132.0f, 12.0f, 96.0f), 1.5f))
	{
		WakeLocOffset = FVector(BedsideStandOffsetX, 12.0f, 96.0f);
	}
	else if (WakeLocOffset.Equals(FVector(-150.0f, 0.0f, 96.0f), 1.5f)
		|| WakeLocOffset.Equals(FVector(-132.0f, 12.0f, 96.0f), 1.5f))
	{
		WakeLocOffset = FVector(-BedsideStandOffsetX, 12.0f, 96.0f);
	}
	if (!BedWakeMontage.ToSoftObjectPath().IsValid())
	{
		BedWakeMontage = TSoftObjectPtr<UAnimMontage>(FSoftObjectPath(
			TEXT("/Game/0_Cooker/Animations/Montages/Interaction/AM_C_Interact_BedWake.AM_C_Interact_BedWake")));
	}
	if (IsValid(SmartObjectAffordance))
	{
		SmartObjectAffordance->SlotApproachOffset = FVector(WakeLocOffset.X, WakeLocOffset.Y, 0.0f);
		SmartObjectAffordance->SlotApproachRotation = FRotator(0.0f, WakeLocOffset.X >= 0.0f ? 0.0f : 180.0f, 0.0f);
		SmartObjectAffordance->SatisfiesNeedTags.AddTag(EGA_Tags::Goal_SleepRest);
		SmartObjectAffordance->OwnershipNorm = (Ownership == EC_SmartPropOwnership::Public)
			? EEGA_OwnershipNorm::PublicFree
			: EEGA_OwnershipNorm::PrivateOwned;
		if (Ownership == EC_SmartPropOwnership::NPC && !OwnerResidentId.IsNone())
		{
			SmartObjectAffordance->OwnerEntityId = OwnerResidentId;
		}
		else if (Ownership == EC_SmartPropOwnership::Player)
		{
			SmartObjectAffordance->OwnerEntityId = FName(TEXT("Player"));
		}
		if (SmartObjectAffordance->SemanticVerbs.IsEmpty())
		{
			FEGA_AffordanceVerbSpec SleepVerb;
			SleepVerb.VerbName = FName(TEXT("sleep"));
			SleepVerb.OutcomeSummary = TEXT("卧床睡眠恢复精力与体力");
			SleepVerb.bCountsAsCrimeIfNonOwner = (Ownership != EC_SmartPropOwnership::Public);
			SmartObjectAffordance->SemanticVerbs.Add(SleepVerb);

			FEGA_AffordanceVerbSpec RestVerb;
			RestVerb.VerbName = FName(TEXT("rest"));
			RestVerb.OutcomeSummary = TEXT("在床铺上短暂休息恢复精神");
			RestVerb.bCountsAsCrimeIfNonOwner = (Ownership != EC_SmartPropOwnership::Public);
			SmartObjectAffordance->SemanticVerbs.Add(RestVerb);
		}
	}
	if (SleepLieLocOffset.Equals(FVector(0.0f, 0.0f, 136.0f), 1.5f)
		|| SleepLieLocOffset.Equals(FVector(0.0f, 18.0f, 148.0f), 1.5f)
		|| SleepLieLocOffset.Equals(FVector(0.0f, 22.0f, 164.0f), 1.5f)
		|| SleepLieLocOffset.Equals(FVector(0.0f, 38.0f, 150.0f), 1.5f)
		|| SleepLieLocOffset.Equals(FVector(0.0f, -10.0f, 158.0f), 1.5f))
	{
		SleepLieLocOffset = FVector(0.0f, -10.0f, 152.0f);
	}

	Super::BeginPlay();

	if (bSuppressOverlappingHouseMesh)
	{
		OakhavenSmartPropInternal::SuppressOverlappingHouseStaticMeshes(this, { TEXT("SM_Bed") }, 75.0f);
	}

	if (IsValid(RootMeshComponent))
	{
		RootMeshComponent->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
		RootMeshComponent->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);
	}

	// 用带 NPC 私人归属校验的 HandleSmartBedInteract 替换基类直通回调
	if (IsValid(BedInteractableComponent))
	{
		FScriptDelegate BaseDel;
		BaseDel.BindUFunction(this, TEXT("HandleInteract"));
		if (FMulticastDelegateProperty* InteractProp = FindFProperty<FMulticastDelegateProperty>(BedInteractableComponent->GetClass(), TEXT("OnInteract")))
		{
			InteractProp->RemoveDelegate(BaseDel, BedInteractableComponent);
		}
		if (FMulticastDelegateProperty* PredProp = FindFProperty<FMulticastDelegateProperty>(BedInteractableComponent->GetClass(), TEXT("OnPredictedInteract")))
		{
			PredProp->RemoveDelegate(BaseDel, BedInteractableComponent);
		}

		const TCHAR* BindDelegateName = HasAuthority() ? TEXT("OnInteract") : TEXT("OnPredictedInteract");
		if (FMulticastDelegateProperty* TargetProp = FindFProperty<FMulticastDelegateProperty>(BedInteractableComponent->GetClass(), BindDelegateName))
		{
			FScriptDelegate SmartDel;
			SmartDel.BindUFunction(this, TEXT("HandleSmartBedInteract"));
			TargetProp->AddDelegate(MoveTemp(SmartDel), BedInteractableComponent);
		}

		if (UEI_InteractableComponent* EI = Cast<UEI_InteractableComponent>(BedInteractableComponent))
		{
			EI->ActionTag = OakhavenTags::Action_Sleep;
		}
	}

	if (HasAuthority())
	{
		UUDSC_TimeWeatherComponent* TimeComp = nullptr;
		if (UUDSC_ControlSubsystem* ControlSub = UUDSC_ControlSubsystem::Get(this))
		{
			TimeComp = ControlSub->GetTimeWeatherComponent();
		}
		if (!IsValid(TimeComp))
		{
			if (AGameStateBase* GS = GetWorld() ? GetWorld()->GetGameState() : nullptr)
			{
				TimeComp = GS->FindComponentByClass<UUDSC_TimeWeatherComponent>();
			}
		}
		if (IsValid(TimeComp))
		{
			BoundTimeWeatherComponent = TimeComp;
			SleepCycleResolvedHandle = TimeComp->OnSleepCycleResolvedNative.AddUObject(
				this, &AC_SmartBedActor::HandleSleepCycleResolved);
		}
	}

	RefreshBedPromptText();
}

void AC_SmartBedActor::UnbindBedMotionDelegates()
{
	if (UCB_InteractionMotionComponent* BoundComp = BoundBedMotionComponent.Get(); IsValid(BoundComp))
	{
		if (BedTransitionFinishedHandle.IsValid()) BoundComp->OnFurnitureTransitionFinished.Remove(BedTransitionFinishedHandle);
		if (BedTransitionCanceledHandle.IsValid()) BoundComp->OnFurnitureTransitionCanceled.Remove(BedTransitionCanceledHandle);
	}
	BedTransitionFinishedHandle.Reset();
	BedTransitionCanceledHandle.Reset();
	BoundBedMotionComponent.Reset();
}

void AC_SmartBedActor::CommitSinglePlayerSleepDayAdvance(
	TWeakObjectPtr<APlayerController> WeakPC,
	TWeakObjectPtr<UUDSC_TimeWeatherComponent> WeakTime,
	FGuid ResolvedBedId)
{
	PendingSleepPC.Reset();
	UnbindBedMotionDelegates();
	APlayerController* TargetPC = WeakPC.Get();
	UUDSC_TimeWeatherComponent* TargetTime = WeakTime.Get();
	if (!IsValid(TargetPC)) return;
	// MicroTown uses consecutive daily progression (Day 1 -> Day 2), never sparse restaurant festival-calendar day skips (Day 1 -> Day 9).
	if (IsValid(TargetTime)
		&& UCB_EGATownDirectorWorldSubsystem::IsMicroTownWorld(GetWorld())
		&& TargetTime->GetCalendarConfig() != nullptr)
	{
		TargetTime->ServerSetCalendarConfig(nullptr, /*bRebuildScheduleNow=*/true);
	}
	if (IsValid(TargetTime) && TargetTime->ServerSetPlayerWantsToSleepAtBed(TargetPC, true, ResolvedBedId, this))
	{
		if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(this))
		{
			const FName BedId = (IsValid(SmartObjectAffordance) && !SmartObjectAffordance->ObjectId.IsNone())
				? SmartObjectAffordance->ObjectId
				: GetFName();
			const float HourOfDay = FMath::Fmod(
				static_cast<float>(UUDSC_TimeWeatherComponent::TimeOfDayToMinutes(TargetTime->GetTimeOfDay())) / 60.0f,
				24.0f);
			const FString PhaseName = UCB_EGATownDirectorWorldSubsystem::DescribeDailyPhaseForHour(HourOfDay);
			TelemetrySub->EmitEvent(
				TEXT("player_time_skip_sleep"),
				BedId,
				FString::Printf(TEXT("Day=%d Hour=%.2f Phase=%s"), TargetTime->GetTimeState().Day, HourOfDay, *PhaseName));
			TelemetrySub->EmitGameplayPhaseEvent(
				TargetTime->GetTimeState().Day,
				HourOfDay,
				PhaseName,
				FString::Printf(TEXT("player_time_skip_sleep bed=%s"), *BedId.ToString()));
		}
		OakhavenSmartPropInternal::SendInfoToast(TargetPC, LOCTEXT("BedSleepSuccess", "美美睡了一觉，已推进至次日清晨。"));
	}
}

void AC_SmartBedActor::ArmSinglePlayerSleepAdvanceTimer(
	TWeakObjectPtr<APlayerController> WeakPC,
	TWeakObjectPtr<UUDSC_TimeWeatherComponent> WeakTime,
	FGuid ResolvedBedId,
	float ShowSeconds)
{
	UWorld* CurWorld = GetWorld();
	if (!IsValid(CurWorld)) return;
	CurWorld->GetTimerManager().ClearTimer(PendingSleepAdvanceTimerHandle);
	CurWorld->GetTimerManager().SetTimer(
		PendingSleepAdvanceTimerHandle,
		FTimerDelegate::CreateWeakLambda(this, [this, WeakPC, WeakTime, ResolvedBedId]()
		{
			APlayerController* TargetPC = WeakPC.Get();
			if (!IsValid(TargetPC))
			{
				PendingSleepPC.Reset();
				UnbindBedMotionDelegates();
				return;
			}

			APawn* SleeperPawn = TargetPC->GetPawn();
			UCB_InteractionMotionComponent* MotionComp = IsValid(SleeperPawn)
				? UCB_InteractionMotionComponent::ResolveForActor(SleeperPawn)
				: nullptr;

			if (IsValid(SleeperPawn)) ReleaseSleepingPawnOnAuthority(SleeperPawn, true);

			// 等待平滑下床过渡真正站稳床边后再通知 UDSC 推进至次日，彻底消除 UDSC TeleportTo 打断滑出造成的瞬移！
			if (IsValid(MotionComp) && MotionComp->IsInFurnitureTransition())
			{
				UnbindBedMotionDelegates();
				BoundBedMotionComponent = MotionComp;
				BedTransitionFinishedHandle = MotionComp->OnFurnitureTransitionFinished.AddWeakLambda(
					this, [this, WeakPC, WeakTime, ResolvedBedId](bool bEntered, FName LockReason)
					{
						if (bEntered || LockReason != TEXT("BedWake")) return;
						// Copy captures to stack before CommitSinglePlayerSleepDayAdvance unbinds this executing delegate!
						AC_SmartBedActor* Self = this;
						const TWeakObjectPtr<APlayerController> LocalPC = WeakPC;
						const TWeakObjectPtr<UUDSC_TimeWeatherComponent> LocalTime = WeakTime;
						const FGuid LocalBedId = ResolvedBedId;
						Self->CommitSinglePlayerSleepDayAdvance(LocalPC, LocalTime, LocalBedId);
					});
				return;
			}

			CommitSinglePlayerSleepDayAdvance(WeakPC, WeakTime, ResolvedBedId);
		}),
		ShowSeconds,
		false);
}

void AC_SmartBedActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(PendingSleepAdvanceTimerHandle);
	}
	UnbindBedMotionDelegates();
	PendingSleepPC.Reset();

	if (BoundTimeWeatherComponent.IsValid() && SleepCycleResolvedHandle.IsValid())
	{
		BoundTimeWeatherComponent->OnSleepCycleResolvedNative.Remove(SleepCycleResolvedHandle);
	}
	SleepCycleResolvedHandle.Reset();
	BoundTimeWeatherComponent.Reset();

	if (HasAuthority())
	{
		TArray<TWeakObjectPtr<APawn>> Snapshot = MoveTemp(ActiveSleepingPawns);
		for (const TWeakObjectPtr<APawn>& WeakPawn : Snapshot)
		{
			if (APawn* Pawn = WeakPawn.Get()) ReleaseSleepingPawnOnAuthority(Pawn, true);
		}
	}
	ActiveSleepingPawns.Reset();
	ActiveSleeperSideSignMap.Reset();

	if (IsValid(BedInteractableComponent))
	{
		FScriptDelegate SmartDel;
		SmartDel.BindUFunction(this, TEXT("HandleSmartBedInteract"));
		if (FMulticastDelegateProperty* InteractProp = FindFProperty<FMulticastDelegateProperty>(BedInteractableComponent->GetClass(), TEXT("OnInteract")))
		{
			InteractProp->RemoveDelegate(SmartDel, BedInteractableComponent);
		}
		if (FMulticastDelegateProperty* PredProp = FindFProperty<FMulticastDelegateProperty>(BedInteractableComponent->GetClass(), TEXT("OnPredictedInteract")))
		{
			PredProp->RemoveDelegate(SmartDel, BedInteractableComponent);
		}
	}
	Super::EndPlay(EndPlayReason);
}

void AC_SmartBedActor::GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const
{
	TagContainer.AddTag(EGA_Tags::Interactable_Bed);
}

bool AC_SmartBedActor::OccupyStation(AActor* WorkerActor)
{
	if (!IsValid(WorkerActor)) return false;
	if (CurrentOccupant.IsValid() && CurrentOccupant.Get() != WorkerActor) return false;
	CurrentOccupant = WorkerActor;
	return true;
}

void AC_SmartBedActor::VacateStation(AActor* WorkerActor)
{
	if (!IsValid(WorkerActor) || CurrentOccupant.Get() == WorkerActor) CurrentOccupant.Reset();
}

bool AC_SmartBedActor::BeginWorkPostureAtStation(AActor* WorkerActor)
{
	return OccupyStation(WorkerActor);
}

void AC_SmartBedActor::EndWorkPostureAtStation(AActor* WorkerActor)
{
	VacateStation(WorkerActor);
}

FTransform AC_SmartBedActor::GetStationWorkTransform() const
{
	return GetWakeUpWorldTransform();
}

FName AC_SmartBedActor::GetStationAnchorId() const
{
	if (IsValid(SmartObjectAffordance) && !SmartObjectAffordance->ObjectId.IsNone()) return SmartObjectAffordance->ObjectId;
	return HouseId.IsNone() ? FName(TEXT("SmartBed")) : FName(*FString::Printf(TEXT("Bed_%s"), *HouseId.ToString()));
}

FGameplayTag AC_SmartBedActor::GetInteractablePortTag() const
{
	return EGA_Tags::Interactable_Bed;
}

FName AC_SmartBedActor::GetInteractablePortId() const
{
	return GetStationAnchorId();
}

FVector AC_SmartBedActor::GetInteractionApproachLocation(const AActor* RequestingActor) const
{
	return GetWakeUpWorldTransform().GetLocation();
}

bool AC_SmartBedActor::CanInteractWithPort(const AActor* RequestingActor, FName ItemOrParamId, FString& OutBlockedReason) const
{
	if (CurrentOccupant.IsValid() && CurrentOccupant.Get() != RequestingActor)
	{
		OutBlockedReason = TEXT("Bed_Already_Occupied");
		return false;
	}

	const FName AgentId = OakhavenSmartPropInternal::ResolveAgentResidentId(RequestingActor);
	if (Ownership == EC_SmartPropOwnership::Player && !AgentId.IsNone())
	{
		OutBlockedReason = TEXT("Bed_Owned_By_Player");
		return false;
	}
	if (Ownership == EC_SmartPropOwnership::NPC && !OwnerResidentId.IsNone() && !AgentId.IsNone() && AgentId != OwnerResidentId)
	{
		OutBlockedReason = TEXT("Bed_Owned_By_Another_Resident");
		return false;
	}

	OutBlockedReason.Reset();
	return true;
}

bool AC_SmartBedActor::ExecutePortInteraction(AActor* RequestingActor, FName ItemOrParamId, const FString& ExtraArgsJson, FString& OutFailureReason)
{
	if (!HasAuthority())
	{
		OutFailureReason = TEXT("NoAuthority");
		return false;
	}
	if (!CanInteractWithPort(RequestingActor, ItemOrParamId, OutFailureReason)) return false;
	return OccupyStation(RequestingActor);
}

bool AC_SmartBedActor::CanPlayerSleepInBed(const APlayerController* PlayerController, FText& OutDeniedReason) const
{
	if (!IsValid(PlayerController))
	{
		OutDeniedReason = LOCTEXT("BedInvalidPlayer", "无法识别玩家身份。");
		return false;
	}

	if (Ownership == EC_SmartPropOwnership::NPC)
	{
		const FText OwnerLabel = !OwnerDisplayName.IsEmpty()
			? OwnerDisplayName
			: (!OwnerResidentId.IsNone() ? FText::FromName(OwnerResidentId) : LOCTEXT("BedUnknownNPC", "镇民"));
		OutDeniedReason = FText::Format(LOCTEXT("BedOwnedByNPCDenied", "这是 {0} 的私人床铺，无法在此睡觉！"), OwnerLabel);
		return false;
	}

	return true;
}

void AC_SmartBedActor::ConfigureHouseBed(FName InHouseId, EC_SmartPropOwnership InOwnership, FName InOwnerResidentId, const FText& InOwnerDisplayName)
{
	HouseId = InHouseId;
	Ownership = InOwnership;
	OwnerResidentId = InOwnerResidentId;
	OwnerDisplayName = InOwnerDisplayName;

	if (IsValid(SmartObjectAffordance))
	{
		SmartObjectAffordance->ObjectId = FName(*FString::Printf(TEXT("Bed_%s"), *InHouseId.ToString()));
		SmartObjectAffordance->DisplayName = (InOwnership == EC_SmartPropOwnership::Player)
			? LOCTEXT("PlayerBedSO", "玩家床铺")
			: FText::Format(LOCTEXT("NPCBedSO", "{0} 居民床铺"), FText::FromName(InHouseId));
		SmartObjectAffordance->SlotApproachOffset = FVector(WakeLocOffset.X, WakeLocOffset.Y, 0.0f);
		SmartObjectAffordance->SlotApproachRotation = FRotator(0.0f, WakeLocOffset.X >= 0.0f ? 180.0f : 0.0f, 0.0f);
		SmartObjectAffordance->SatisfiesNeedTags.AddTag(EGA_Tags::Goal_SleepRest);
		SmartObjectAffordance->OwnershipNorm = (Ownership == EC_SmartPropOwnership::Public)
			? EEGA_OwnershipNorm::PublicFree
			: EEGA_OwnershipNorm::PrivateOwned;
		SmartObjectAffordance->OwnerEntityId = (Ownership == EC_SmartPropOwnership::NPC)
			? OwnerResidentId
			: ((Ownership == EC_SmartPropOwnership::Player) ? FName(TEXT("Player")) : NAME_None);
	}

	RefreshBedPromptText();
}

FTransform AC_SmartBedActor::GetBedSleepWorldTransform() const
{
	const FVector WorldLoc = GetActorTransform().TransformPosition(SleepLieLocOffset);
	const FRotator WorldRot = (GetActorQuat() * SleepLieRotOffset.Quaternion()).Rotator();
	return FTransform(WorldRot, WorldLoc, FVector::OneVector);
}

void AC_SmartBedActor::Multicast_ApplyBedLiePosture_Implementation(APawn* TargetPawn, bool bLying, FTransform LieTransform)
{
	if (!IsValid(TargetPawn)) return;

	if (UNI_HeldItemVisualComponent* HeldVisual = TargetPawn->FindComponentByClass<UNI_HeldItemVisualComponent>())
	{
		HeldVisual->SetHeldItemVisualSuppressed(FName(TEXT("BedSleep")), bLying);
	}

	if (!bLying && !LieTransform.GetLocation().IsNearlyZero())
	{
		// 起床先瞬移至床边安全点，再恢复站立与碰撞，彻底避免在床垫内直立一拍穿模
		TargetPawn->TeleportTo(LieTransform.GetLocation(), LieTransform.Rotator(), false, true);
	}

	if (bLying) TargetPawn->MoveIgnoreActorAdd(this);
	else TargetPawn->MoveIgnoreActorRemove(this);

	if (UPrimitiveComponent* RootPrim = Cast<UPrimitiveComponent>(TargetPawn->GetRootComponent()))
	{
		RootPrim->IgnoreActorWhenMoving(this, bLying);
	}

	if (UCapsuleComponent* Capsule = TargetPawn->FindComponentByClass<UCapsuleComponent>())
	{
		Capsule->SetCollisionEnabled(bLying ? ECollisionEnabled::NoCollision : ECollisionEnabled::QueryAndPhysics);
	}

	if (AGASPCharacter* GASPChar = Cast<AGASPCharacter>(TargetPawn))
	{
		if (UGASPMoverComponent* MoverComp = GASPChar->GetMoverComponent())
		{
			MoverComp->QueueNextMode(bLying ? UNullMovementMode::NullModeName : DefaultModeNames::Walking, true);
		}
	}

	if (ACharacter* Char = Cast<ACharacter>(TargetPawn))
	{
		if (UCharacterMovementComponent* MoveComp = Char->GetCharacterMovement())
		{
			if (bLying)
			{
				MoveComp->StopMovementImmediately();
				MoveComp->DisableMovement();
			}
			else if (MoveComp->MovementMode == MOVE_None)
			{
				MoveComp->SetMovementMode(MOVE_Walking);
			}
		}
	}

	if (bLying)
	{
		TargetPawn->TeleportTo(LieTransform.GetLocation(), LieTransform.Rotator(), false, true);
	}
}

void AC_SmartBedActor::ResolveBedSideWaypoints(
	const APawn* TargetPawn,
	float PreferredSideSign,
	FTransform& OutStandTx,
	FTransform& OutBedEdgeSitTx,
	float& OutChosenSideSign) const
{
	const FTransform BedTM = GetActorTransform();
	const FTransform RawSafeWake = IsValid(TargetPawn)
		? ResolveSafeWakeUpWorldTransform(TargetPawn)
		: GetWakeUpWorldTransform();

	const FVector SafeLocal = BedTM.InverseTransformPosition(RawSafeWake.GetLocation());
	float ChosenSideSign = (SafeLocal.X >= 0.0f) ? 1.0f : -1.0f;
	if (!FMath::IsNearlyZero(PreferredSideSign))
	{
		const float PrefSign = (PreferredSideSign >= 0.0f) ? 1.0f : -1.0f;
		// 若期望侧与安全探查同侧则优先沿用，防止墙壁遮挡时硬挤进墙内
		if (FMath::Abs(SafeLocal.X) < 35.0f || FMath::Sign(SafeLocal.X) == PrefSign)
		{
			ChosenSideSign = PrefSign;
		}
	}

	float CapsuleHalfHeight = 88.0f;
	if (IsValid(TargetPawn))
	{
		if (const UCapsuleComponent* Cap = TargetPawn->FindComponentByClass<UCapsuleComponent>())
		{
			CapsuleHalfHeight = FMath::Clamp(Cap->GetScaledCapsuleHalfHeight(), 60.0f, 110.0f);
		}
	}

	// 床侧站立与坐稳床沿统一采用经安全探测的地面高度（双脚精准贴地，绝不悬浮或陷地）
	const float StandWorldZ = FMath::Max(RawSafeWake.GetLocation().Z, GetActorLocation().Z + CapsuleHalfHeight);
	const float SafeStandX = FMath::Clamp(BedsideStandOffsetX, 108.0f, 155.0f);
	const float SafeEdgeX = FMath::Clamp(BedEdgeSitOffsetX, 74.0f, 105.0f);
	const float SideY = 12.0f;

	FVector StandWorld = BedTM.TransformPosition(FVector(ChosenSideSign * SafeStandX, SideY, 0.0f));
	FVector EdgeSitWorld = BedTM.TransformPosition(FVector(ChosenSideSign * SafeEdgeX, SideY, 0.0f));
	StandWorld.Z = StandWorldZ;
	EdgeSitWorld.Z = StandWorldZ;

	// 背向床铺（面朝床外）作为坐床沿与起立朝向，直接零旋转衔接 GASP Bench 坐下与站起！
	FVector OutwardDir = BedTM.TransformVectorNoScale(FVector(ChosenSideSign, 0.0f, 0.0f)).GetSafeNormal2D();
	if (OutwardDir.IsNearlyZero()) OutwardDir = (StandWorld - GetActorLocation()).GetSafeNormal2D();
	const FRotator OutwardRot(0.0f, OutwardDir.IsNearlyZero() ? 0.0f : OutwardDir.Rotation().Yaw, 0.0f);

	OutStandTx = FTransform(OutwardRot, StandWorld, FVector::OneVector);
	OutBedEdgeSitTx = FTransform(OutwardRot, EdgeSitWorld, FVector::OneVector);
	OutChosenSideSign = ChosenSideSign;
}

void AC_SmartBedActor::ReleaseSleepingPawnOnAuthority(APawn* TargetPawn, bool bStopSleepMontage)
{
	if (!HasAuthority() || !IsValid(TargetPawn)) return;

	if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(this))
	{
		const FName BedId = (IsValid(SmartObjectAffordance) && !SmartObjectAffordance->ObjectId.IsNone())
			? SmartObjectAffordance->ObjectId
			: GetFName();
		const FName AgentId = OakhavenSmartPropInternal::ResolveAgentResidentId(TargetPawn);
		const FName ActorId = !AgentId.IsNone() ? AgentId : FName(TEXT("Player"));
		TelemetrySub->EmitEvent(
			TEXT("bed_sleep_wake"),
			ActorId,
			FString::Printf(TEXT("Bed=%s StopMontage=%d"), *BedId.ToString(), bStopSleepMontage ? 1 : 0));
		TelemetrySub->EmitGameplayDecisionEvent(
			ActorId,
			TEXT("bed_sleep_wake"),
			TEXT("WakeFromBed"),
			BedId.ToString(),
			TEXT("Released sleeping pawn from smart bed"));
	}

	ActiveSleepingPawns.RemoveAll([TargetPawn](const TWeakObjectPtr<APawn>& Entry)
	{
		return !Entry.IsValid() || Entry.Get() == TargetPawn;
	});

	float PreferredSide = 0.0f;
	if (const float* SavedSide = ActiveSleeperSideSignMap.Find(TargetPawn))
	{
		PreferredSide = *SavedSide;
		ActiveSleeperSideSignMap.Remove(TargetPawn);
	}

	FTransform StandTx;
	FTransform BedEdgeSitTx;
	float ExitSideSign = 1.0f;
	ResolveBedSideWaypoints(TargetPawn, PreferredSide, StandTx, BedEdgeSitTx, ExitSideSign);

	// 真实物理多段下床（彻底根治 Anim-5.mp4 平躺水平浮空滑出！）：
	// Segment A：卧转坐（LieToSitRight/Left：先在床上抬上半身坐起再甩腿跨过床沿踏地）；
	// Segment B：床沿站立（BedStandUp：双脚稳踏地面自然站直并交还 GASP Mover，0 条 LogMover 告警！）
	if (UCB_InteractionMotionComponent* MotionComp = UCB_InteractionMotionComponent::ResolveForActor(TargetPawn))
	{
		const TSoftObjectPtr<UAnimMontage> WakeMtg = BedWakeMontage.ToSoftObjectPath().IsValid()
			? BedWakeMontage
			: TSoftObjectPtr<UAnimMontage>(FSoftObjectPath(
				TEXT("/Game/0_Cooker/Animations/Montages/Interaction/AM_C_Interact_BedWake.AM_C_Interact_BedWake")));

		FCB_FurnitureTransitionParams BedExit;
		BedExit.EntryTransform = StandTx;
		BedExit.MidWaypointTransform = BedEdgeSitTx;
		BedExit.bHasMidWaypoint = true;
		BedExit.MidPhaseSplitAlpha = BedExitMidPhaseSplit;
		BedExit.SeatTransform = TargetPawn->GetActorTransform();
		BedExit.ApproachDuration = 0.0f;
		BedExit.SettleDuration = BedExitSettleDuration;
		BedExit.FurnitureActor = this;
		BedExit.TransitionMontage = WakeMtg;
		BedExit.TransitionMontageStartSection = (ExitSideSign >= 0.0f) ? FName(TEXT("LieToSitRight")) : FName(TEXT("LieToSitLeft"));
		BedExit.TransitionMontageBlendIn = 0.06f;
		if (bStopSleepMontage) BedExit.StopMontageOnExit = SleepMontage;
		BedExit.HeldItemSuppressReason = TEXT("BedSleep");
		BedExit.LockReason = TEXT("BedWake");
		BedExit.bSyncControlRotation = false;
		BedExit.bPlayTransitionMontage = true;
		BedExit.GlideCurveMode = ECB_FurnitureGlideMode::BedLieToSitAndStandExit;
		MotionComp->BeginSmoothFurnitureExit(BedExit);
		return;
	}

	Multicast_ApplyBedLiePosture(TargetPawn, false, StandTx);

	if (bStopSleepMontage)
	{
		if (UEI_InteractableComponent* EI = Cast<UEI_InteractableComponent>(BedInteractableComponent))
		{
			EI->Multicast_StopInteractionMontage(TargetPawn, SleepMontage, 0.1f);
		}
	}
}

void AC_SmartBedActor::HandleSleepCycleResolved(bool bEndedBySleep, bool bRestoreSleepingPlayers, bool bPenalizeAwakePlayers)
{
	(void)bRestoreSleepingPlayers;
	(void)bPenalizeAwakePlayers;
	if (!HasAuthority()) return;

	TArray<TWeakObjectPtr<APawn>> Snapshot = MoveTemp(ActiveSleepingPawns);
	ActiveSleepingPawns.Reset();
	if (bEndedBySleep || Snapshot.Num() > 0)
	{
		if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(this))
		{
			const FName BedId = (IsValid(SmartObjectAffordance) && !SmartObjectAffordance->ObjectId.IsNone())
				? SmartObjectAffordance->ObjectId
				: GetFName();
			TelemetrySub->EmitEvent(
				TEXT("bed_sleep_cycle_resolved"),
				BedId,
				FString::Printf(TEXT("EndedBySleep=%d ReleasedPawns=%d"), bEndedBySleep ? 1 : 0, Snapshot.Num()));
		}
	}
	for (const TWeakObjectPtr<APawn>& WeakPawn : Snapshot)
	{
		if (APawn* Pawn = WeakPawn.Get()) ReleaseSleepingPawnOnAuthority(Pawn, true);
	}
}

void AC_SmartBedActor::HandleSmartBedInteract(UActorComponent* Interactor, USceneComponent* Interactable, bool bIsLocal)
{
	if (!IsValid(Interactor)) return;

	APlayerController* PC = OakhavenSmartPropInternal::ResolvePlayerController(Interactor->GetOwner());
	if (!IsValid(PC)) return;

	FText DeniedReason;
	if (!CanPlayerSleepInBed(PC, DeniedReason))
	{
		if (HasAuthority() || (bIsLocal && PC->IsLocalController()))
		{
			OakhavenSmartPropInternal::SendInfoToast(PC, DeniedReason);
		}
		return;
	}

	if (!HasAuthority()) return;

	UUDSC_TimeWeatherComponent* TimeComp = nullptr;
	if (UUDSC_ControlSubsystem* ControlSub = UUDSC_ControlSubsystem::Get(this))
	{
		TimeComp = ControlSub->GetTimeWeatherComponent();
	}
	if (!IsValid(TimeComp))
	{
		if (AGameStateBase* GS = GetWorld() ? GetWorld()->GetGameState() : nullptr)
		{
			TimeComp = GS->FindComponentByClass<UUDSC_TimeWeatherComponent>();
		}
	}

	OnBedInteracted.Broadcast(this, PC);

	if (!IsValid(TimeComp))
	{
		OakhavenSmartPropInternal::SendInfoToast(PC, LOCTEXT("BedMissingTimeSystem", "当前关卡未初始化 UDSC 时间系统。"));
		return;
	}

	APawn* PlayerPawn = PC->GetPawn();
	const FGuid ResolvedBedId = ResolvePlacedObjectId();
	const bool bAlreadySleeping = TimeComp->IsPlayerWaitingForSleep(PC->PlayerState);

	if (bAlreadySleeping)
	{
		if (IsValid(PlayerPawn))
		{
			ReleaseSleepingPawnOnAuthority(PlayerPawn, true);
		}
		TimeComp->ServerSetPlayerWantsToSleepAtBed(PC, false, ResolvedBedId, this);
		return;
	}

	if (TimeComp->IsSleepBlocked())
	{
		OakhavenSmartPropInternal::SendInfoToast(PC, LOCTEXT("BedSleepBlocked", "当前阶段无法使用床铺休息。"));
		return;
	}

	// 正在单人入睡演出中时不重复触发
	if (PendingSleepPC.IsValid()) return;

	const int32 ActivePlayers = TimeComp->GetActivePlayerCount();
	const int32 WaitingPlayers = TimeComp->GetPlayersWaitingForSleepCount();
	const bool bWillAdvanceDayImmediately = (ActivePlayers > 0) && (WaitingPlayers + 1 >= ActivePlayers);
	UWorld* World = GetWorld();

	auto BeginSmoothOrFallbackBedLie = [this](APawn* TargetPawn) -> UCB_InteractionMotionComponent*
	{
		if (!IsValid(TargetPawn)) return nullptr;
		if (UCB_InteractionMotionComponent* MotionComp = UCB_InteractionMotionComponent::ResolveForActor(TargetPawn))
		{
			// 依据玩家当前所在侧优先决定上床侧，再经安全探查防贴墙
			const FVector PawnLocal = GetActorTransform().InverseTransformPosition(TargetPawn->GetActorLocation());
			const float PreferredSide = (PawnLocal.X >= 0.0f) ? 1.0f : -1.0f;

			FTransform StandTx;
			FTransform BedEdgeSitTx;
			float ChosenSideSign = 1.0f;
			ResolveBedSideWaypoints(TargetPawn, PreferredSide, StandTx, BedEdgeSitTx, ChosenSideSign);
			ActiveSleeperSideSignMap.Add(TargetPawn, ChosenSideSign);

			// 真实物理多段上床：自然走到床侧背对床沿 -> 屈膝坐上床沿（双脚踏地） -> 收腿转身坐转卧躺稳枕面 -> SleepLoop！
			FCB_FurnitureTransitionParams BedEnter;
			BedEnter.EntryTransform = StandTx;
			BedEnter.MidWaypointTransform = BedEdgeSitTx;
			BedEnter.bHasMidWaypoint = true;
			BedEnter.MidPhaseSplitAlpha = BedEnterMidPhaseSplit;
			BedEnter.SeatTransform = GetBedSleepWorldTransform();
			BedEnter.ApproachDuration = 2.2f;
			BedEnter.SettleDuration = BedEnterSettleDuration;
			BedEnter.FurnitureActor = this;
			BedEnter.TransitionMontage = SleepMontage;
			BedEnter.TransitionMontageStartSection = (ChosenSideSign >= 0.0f) ? FName(TEXT("SitEnterRight")) : FName(TEXT("SitEnterLeft"));
			BedEnter.TransitionMontageBlendIn = 0.18f;
			BedEnter.HeldItemSuppressReason = TEXT("BedSleep");
			BedEnter.LockReason = TEXT("BedSleep");
			BedEnter.bSyncControlRotation = false;
			BedEnter.bPlayTransitionMontage = true;
			BedEnter.GlideCurveMode = ECB_FurnitureGlideMode::BedSitAndLieEnter;
			MotionComp->BeginSmoothFurnitureEnter(BedEnter);
			return MotionComp;
		}

		Multicast_ApplyBedLiePosture(TargetPawn, true, GetBedSleepWorldTransform());
		if (UEI_InteractableComponent* EI = Cast<UEI_InteractableComponent>(BedInteractableComponent))
		{
			EI->TriggerOneShotInteractionMontage(TargetPawn, SleepMontage);
		}
		return nullptr;
	};

	if (bWillAdvanceDayImmediately && SinglePlayerSleepTransitionSeconds > 0.0f && IsValid(World) && World->IsGameWorld() && IsValid(PlayerPawn))
	{
		// 阶段 1 自然步行至床沿 -> 阶段 2 平滑弧线上床躺枕 -> 睡稳展示 -> 阶段 3 先平滑下床站稳床边 -> 再由 UDSC 推进次日（零瞬移、零床内站起！）
		PendingSleepPC = PC;
		ActiveSleepingPawns.AddUnique(PlayerPawn);
		if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(this))
		{
			const FName BedId = (IsValid(SmartObjectAffordance) && !SmartObjectAffordance->ObjectId.IsNone())
				? SmartObjectAffordance->ObjectId
				: GetFName();
			TelemetrySub->EmitEvent(TEXT("bed_sleep_start"), BedId, TEXT("Player started single-player smart bed sleep transition"));
			TelemetrySub->EmitGameplayDecisionEvent(
				FName(TEXT("Player")),
				TEXT("bed_sleep_start"),
				TEXT("SleepInBed"),
				BedId.ToString(),
				TEXT("Single-player bed sleep transition started"));
		}
		UnbindBedMotionDelegates();
		World->GetTimerManager().ClearTimer(PendingSleepAdvanceTimerHandle);

		TWeakObjectPtr<APlayerController> WeakPC(PC);
		TWeakObjectPtr<APawn> WeakPawn(PlayerPawn);
		TWeakObjectPtr<UUDSC_TimeWeatherComponent> WeakTime(TimeComp);

		if (UCB_InteractionMotionComponent* MotionComp = BeginSmoothOrFallbackBedLie(PlayerPawn))
		{
			if (MotionComp->GetLockMode() == ECB_MotionLockMode::FurnitureSeated)
			{
				ArmSinglePlayerSleepAdvanceTimer(WeakPC, WeakTime, ResolvedBedId, FMath::Max(SinglePlayerSleepTransitionSeconds, 1.15f));
			}
			else
			{
				BoundBedMotionComponent = MotionComp;
				BedTransitionFinishedHandle = MotionComp->OnFurnitureTransitionFinished.AddWeakLambda(
					this, [this, WeakPC, WeakTime, ResolvedBedId](bool bEntered, FName LockReason)
					{
						if (!bEntered || LockReason != TEXT("BedSleep")) return;
						// Copy captures to local stack before unbinding destroys this executing delegate closure!
						AC_SmartBedActor* Self = this;
						const TWeakObjectPtr<APlayerController> LocalPC = WeakPC;
						const TWeakObjectPtr<UUDSC_TimeWeatherComponent> LocalTime = WeakTime;
						const FGuid LocalBedId = ResolvedBedId;
						const float ShowSeconds = FMath::Max(Self->SinglePlayerSleepTransitionSeconds, 1.15f);
						Self->UnbindBedMotionDelegates();
						Self->ArmSinglePlayerSleepAdvanceTimer(LocalPC, LocalTime, LocalBedId, ShowSeconds);
					});
				BedTransitionCanceledHandle = MotionComp->OnFurnitureTransitionCanceled.AddWeakLambda(
					this, [this, WeakPawn](FName LockReason)
					{
						if (LockReason != TEXT("BedSleep")) return;
						AC_SmartBedActor* Self = this;
						const TWeakObjectPtr<APawn> LocalPawn = WeakPawn;
						Self->UnbindBedMotionDelegates();
						Self->PendingSleepPC.Reset();
						if (UWorld* CurWorld = Self->GetWorld()) CurWorld->GetTimerManager().ClearTimer(Self->PendingSleepAdvanceTimerHandle);
						Self->ActiveSleepingPawns.RemoveAll([LocalPawn](const TWeakObjectPtr<APawn>& Entry)
						{
							return !Entry.IsValid() || Entry == LocalPawn;
						});
					});
			}
		}
		else
		{
			ArmSinglePlayerSleepAdvanceTimer(WeakPC, WeakTime, ResolvedBedId, FMath::Max(SinglePlayerSleepTransitionSeconds, 1.25f));
		}
		return;
	}

	const bool bToggled = TimeComp->ServerSetPlayerWantsToSleepAtBed(PC, true, ResolvedBedId, this);
	if (bToggled)
	{
		if (TimeComp->IsPlayerWaitingForSleep(PC->PlayerState))
		{
			if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(this))
			{
				const FName BedId = (IsValid(SmartObjectAffordance) && !SmartObjectAffordance->ObjectId.IsNone())
					? SmartObjectAffordance->ObjectId
					: GetFName();
				TelemetrySub->EmitEvent(TEXT("bed_sleep_start"), BedId, TEXT("Player entered multiplayer bed sleep wait"));
				TelemetrySub->EmitGameplayDecisionEvent(
					FName(TEXT("Player")),
					TEXT("bed_sleep_start"),
					TEXT("SleepInBed"),
					BedId.ToString(),
					TEXT("Player waiting for sleep in bed"));
			}
			// 多人等待队友入睡期间：自然步行至床侧并平滑躺上床垫，若步行途中被玩家取消则回滚等待状态
			if (IsValid(PlayerPawn))
			{
				ActiveSleepingPawns.AddUnique(PlayerPawn);
				if (UCB_InteractionMotionComponent* MotionComp = BeginSmoothOrFallbackBedLie(PlayerPawn))
				{
					UnbindBedMotionDelegates();
					BoundBedMotionComponent = MotionComp;
					TWeakObjectPtr<APlayerController> WeakPC(PC);
					TWeakObjectPtr<APawn> WeakPawn(PlayerPawn);
					TWeakObjectPtr<UUDSC_TimeWeatherComponent> WeakTime(TimeComp);
					BedTransitionCanceledHandle = MotionComp->OnFurnitureTransitionCanceled.AddWeakLambda(
						this, [this, WeakPC, WeakPawn, WeakTime, ResolvedBedId](FName LockReason)
						{
							if (LockReason != TEXT("BedSleep")) return;
							AC_SmartBedActor* Self = this;
							const TWeakObjectPtr<APlayerController> LocalPC = WeakPC;
							const TWeakObjectPtr<APawn> LocalPawn = WeakPawn;
							const TWeakObjectPtr<UUDSC_TimeWeatherComponent> LocalTime = WeakTime;
							const FGuid LocalBedId = ResolvedBedId;
							Self->UnbindBedMotionDelegates();
							Self->ActiveSleepingPawns.RemoveAll([LocalPawn](const TWeakObjectPtr<APawn>& Entry)
							{
								return !Entry.IsValid() || Entry == LocalPawn;
							});
							if (IsValid(LocalTime.Get()) && IsValid(LocalPC.Get()))
							{
								LocalTime->ServerSetPlayerWantsToSleepAtBed(LocalPC.Get(), false, LocalBedId, Self);
							}
						});
				}
			}
		}
		else
		{
			if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(this))
			{
				const FName BedId = (IsValid(SmartObjectAffordance) && !SmartObjectAffordance->ObjectId.IsNone())
					? SmartObjectAffordance->ObjectId
					: GetFName();
				const float HourOfDay = FMath::Fmod(
					static_cast<float>(UUDSC_TimeWeatherComponent::TimeOfDayToMinutes(TimeComp->GetTimeOfDay())) / 60.0f,
					24.0f);
				const FString PhaseName = UCB_EGATownDirectorWorldSubsystem::DescribeDailyPhaseForHour(HourOfDay);
				TelemetrySub->EmitEvent(
					TEXT("player_time_skip_sleep"),
					BedId,
					FString::Printf(TEXT("Day=%d Hour=%.2f Phase=%s"), TimeComp->GetTimeState().Day, HourOfDay, *PhaseName));
				TelemetrySub->EmitGameplayPhaseEvent(
					TimeComp->GetTimeState().Day,
					HourOfDay,
					PhaseName,
					FString::Printf(TEXT("player_time_skip_sleep bed=%s"), *BedId.ToString()));
			}
			OakhavenSmartPropInternal::SendInfoToast(PC, LOCTEXT("BedSleepSuccess", "美美睡了一觉，已推进至次日清晨。"));
		}
	}
}

void AC_SmartBedActor::RefreshBedPromptText()
{
	if (Ownership == EC_SmartPropOwnership::NPC)
	{
		const FText OwnerLabel = !OwnerDisplayName.IsEmpty()
			? OwnerDisplayName
			: (!OwnerResidentId.IsNone() ? FText::FromName(OwnerResidentId) : LOCTEXT("BedOtherResident", "其他居民"));
		InteractionDisplayText = FText::Format(LOCTEXT("BedNPCDisplay", "{0}的床铺（私人）"), OwnerLabel);
		InteractionTooltipText = LOCTEXT("BedNPCTip", "不可睡其他 NPC 的私人床铺");
	}
	else if (Ownership == EC_SmartPropOwnership::Player)
	{
		InteractionDisplayText = LOCTEXT("BedPlayerDisplay", "上床睡觉");
		InteractionTooltipText = LOCTEXT("BedPlayerTip", "睡到第二天清晨（接入 UDSC 时间系统）");
	}
	else
	{
		InteractionDisplayText = LOCTEXT("BedPublicDisplay", "借宿睡觉");
		InteractionTooltipText = LOCTEXT("BedPublicTip", "休息并跳过时间到第二天清晨");
	}

	if (UEI_InteractableComponent* EI = Cast<UEI_InteractableComponent>(BedInteractableComponent))
	{
		if (HasAuthority())
		{
			EI->SetDisplayText(InteractionDisplayText);
			EI->SetTooltipText(InteractionTooltipText);
		}
		else
		{
			EI->InteractableData.DisplayText = InteractionDisplayText;
			EI->InteractableData.TooltipText = InteractionTooltipText;
			EI->RefreshInteractableData();
		}
	}
}

// =================================================================================================
// 3. AC_SmartChestActor
// =================================================================================================

namespace SmartChestInternal
{
	static const AActor* ResolvePawnForApproach(const AActor* Actor)
	{
		if (!IsValid(Actor)) return nullptr;
		if (const AController* Ctrl = Cast<AController>(Actor))
		{
			if (const APawn* Pawn = Ctrl->GetPawn(); IsValid(Pawn)) return Pawn;
		}
		if (const APlayerState* PS = Cast<APlayerState>(Actor))
		{
			if (const APawn* Pawn = PS->GetPawn(); IsValid(Pawn)) return Pawn;
		}
		return Actor;
	}

	static const APlayerController* ResolvePlayerControllerConst(const AActor* Actor)
	{
		if (!IsValid(Actor)) return nullptr;
		if (const APlayerController* PC = Cast<APlayerController>(Actor)) return PC;
		if (const APawn* Pawn = Cast<APawn>(Actor)) return Cast<APlayerController>(Pawn->GetController());
		if (const APlayerState* PS = Cast<APlayerState>(Actor)) return Cast<APlayerController>(PS->GetOwningController());
		return nullptr;
	}

	static bool IsContainerLockedByOtherInteractor(const UNI_InventoryBaseComponent* ContainerInv, const AActor* Candidate)
	{
		if (!IsValid(ContainerInv)) return false;
		const AActor* ActiveHolder = ContainerInv->GetActiveInteractorActor();
		if (!IsValid(ActiveHolder)) return false;
		if (!IsValid(Candidate)) return true;
		if (ActiveHolder == Candidate) return false;

		const APlayerController* HolderPC = ResolvePlayerControllerConst(ActiveHolder);
		const APlayerController* CandidatePC = ResolvePlayerControllerConst(Candidate);
		if (IsValid(HolderPC) && HolderPC == CandidatePC) return false;
		return true;
	}
}

AC_SmartChestActor::AC_SmartChestActor(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;

	ContainerDisplayText = LOCTEXT("ChestDisplay", "打开储物箱");
	ContainerTooltipText = LOCTEXT("ChestTooltip", "查看并存取箱内物品（NormalInventory）");

	if (IsValid(DisplayMesh))
	{
		static ConstructorHelpers::FObjectFinder<UStaticMesh> DefaultChestMesh(
			TEXT("/Game/StylizedIsland/Mesh/Props/SM_Chest/SM_Stylized_Chest_Mesh/SM_Stylized_Chest.SM_Stylized_Chest"));
		if (DefaultChestMesh.Succeeded())
		{
			DisplayMesh->SetStaticMesh(DefaultChestMesh.Object);
		}
		DisplayMesh->SetCollisionProfileName(TEXT("BlockAllDynamic"));
		DisplayMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		DisplayMesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
		DisplayMesh->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);
	}

	ChestLidPivot = CreateDefaultSubobject<USceneComponent>(TEXT("ChestLidPivot"));
	if (IsValid(DisplayMesh)) ChestLidPivot->SetupAttachment(DisplayMesh);
	else ChestLidPivot->SetupAttachment(Root);

	ChestLidMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ChestLidMesh"));
	ChestLidMesh->SetupAttachment(ChestLidPivot);
	ChestLidMesh->SetVisibility(false);
	ChestLidMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ChestLidMesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	ChestLidMesh->SetCanEverAffectNavigation(false);

	if (IsValid(InteractionBox))
	{
		InteractionBox->InitBoxExtent(FVector(65.0f, 65.0f, 55.0f));
		InteractionBox->SetRelativeLocation(FVector(0.0f, 0.0f, 45.0f));
		InteractionBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		InteractionBox->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
		InteractionBox->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);
	}

	SmartObjectComponent = CreateDefaultSubobject<USmartObjectComponent>(TEXT("SmartObjectComponent"));
	SmartObjectComponent->SetupAttachment(Root);

	SmartObjectAffordance = CreateDefaultSubobject<UEGA_SmartObjectAffordanceComponent>(TEXT("SmartObjectAffordance"));
	SmartObjectAffordance->ObjectId = TEXT("SmartChest");
	SmartObjectAffordance->DisplayName = LOCTEXT("ChestSOName", "储物箱");
	SmartObjectAffordance->InteractableTag = EGA_Tags::Interactable_Chest;
	SmartObjectAffordance->SupportedActions = { TEXT("open"), TEXT("inspect"), TEXT("store"), TEXT("take"), TEXT("use") };
	SmartObjectAffordance->TargetPosture = EEGA_NPCPosture::Standing;
	SmartObjectAffordance->bRequireSmartObjectSlotClaim = true;
	SmartObjectAffordance->bAutoRegisterSmartObjectOnBeginPlay = true;
	SmartObjectAffordance->SlotApproachOffset = FVector(95.0f, 0.0f, 0.0f);
	SmartObjectAffordance->SlotApproachRotation = FRotator(0.0f, 180.0f, 0.0f);

	OpenContainerMontage = TSoftObjectPtr<UAnimMontage>(FSoftObjectPath(
		TEXT("/Game/0_Cooker/Animations/Montages/Interaction/AM_C_Interact_ChestSync.AM_C_Interact_ChestSync")));
}

void AC_SmartChestActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AC_SmartChestActor, bIsChestLidOpen);
}

void AC_SmartChestActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ClearChestSyncPrerequisite();
	bChestCurveSyncActive = false;
	bChestSyncObservedMontagePlaying = false;
	ActiveChestSyncMontage.Reset();

	if (IsValid(InventoryComponent))
	{
		InventoryComponent->OnInteractionLockChanged.RemoveDynamic(this, &AC_SmartChestActor::HandleChestInventoryLockChanged);
	}
	Super::EndPlay(EndPlayReason);
}

UAnimMontage* AC_SmartChestActor::ResolveEffectiveChestOpenMontage() const
{
	if (!IsA<AC_SmartWardrobeActor>())
	{
		static const TCHAR* SyncChestPath = TEXT("/Game/0_Cooker/Animations/Montages/Interaction/AM_C_Interact_ChestSync.AM_C_Interact_ChestSync");
		if (OpenContainerMontage.ToSoftObjectPath().IsValid())
		{
			if (UAnimMontage* Loaded = OpenContainerMontage.LoadSynchronous())
			{
				if (Loaded->GetName() == TEXT("AM_C_Interact_ChestOpen"))
				{
					if (UAnimMontage* SyncLoaded = LoadObject<UAnimMontage>(nullptr, SyncChestPath)) return SyncLoaded;
				}
				return Loaded;
			}
		}
		if (UAnimMontage* SyncLoaded = LoadObject<UAnimMontage>(nullptr, SyncChestPath)) return SyncLoaded;
	}
	return OpenContainerMontage.ToSoftObjectPath().IsValid() ? OpenContainerMontage.LoadSynchronous() : nullptr;
}

void AC_SmartChestActor::InitializeSplitChestLidVisuals()
{
	bHasSplitChestLid = false;
	if (IsA<AC_SmartWardrobeActor>() || !IsValid(DisplayMesh) || !IsValid(ChestLidPivot) || !IsValid(ChestLidMesh)) return;

	const UStaticMesh* CurMesh = DisplayMesh->GetStaticMesh();
	if (!IsValid(CurMesh)) return;
	const FString MeshName = CurMesh->GetName();
	if (!MeshName.Contains(TEXT("Stylized_Chest"), ESearchCase::IgnoreCase)
		&& !MeshName.Contains(TEXT("SmartChest_Base"), ESearchCase::IgnoreCase))
	{
		return;
	}

	UStaticMesh* BaseMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/0_Cooker/Art/Meshes/Props/SM_C_SmartChest_Base.SM_C_SmartChest_Base"));
	UStaticMesh* LidMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/0_Cooker/Art/Meshes/Props/SM_C_SmartChest_Lid.SM_C_SmartChest_Lid"));
	if (!IsValid(BaseMesh) || !IsValid(LidMesh)) return;

	DisplayMesh->SetStaticMesh(BaseMesh);
	FVector HingeLoc(0.0f, -33.16f, 38.0f);
	if (const UStaticMeshSocket* HingeSock = BaseMesh->FindSocket(FName(TEXT("LidHinge"))))
	{
		HingeLoc = HingeSock->RelativeLocation;
	}
	ChestLidPivot->SetRelativeLocation(HingeLoc);
	ChestLidMesh->SetStaticMesh(LidMesh);
	ChestLidMesh->SetRelativeLocation(FVector::ZeroVector);
	ChestLidMesh->SetRelativeRotation(FRotator::ZeroRotator);
	ChestLidMesh->SetVisibility(true);
	ChestLidMesh->SetHiddenInGame(false);

	// 自动判定绕局部 X 轴让箱盖前缘（+Y）向上掀开的正确正负号，彻底免疫方向反转！
	const FQuat ProbeQ(FVector::XAxisVector, FMath::DegreesToRadians(12.0f));
	ChestLidLiftSign = (ProbeQ.RotateVector(FVector::YAxisVector).Z >= 0.0f) ? 1.0f : -1.0f;
	bHasSplitChestLid = true;

	CurrentLidAngleDeg = bIsChestLidOpen ? LidOpenAngleDeg : 0.0f;
	ApplyChestLidRotation(CurrentLidAngleDeg);
}

void AC_SmartChestActor::ApplyChestLidRotation(float AngleDeg)
{
	if (!bHasSplitChestLid || !IsValid(ChestLidPivot)) return;
	const float Clamped = FMath::Clamp(AngleDeg, 0.0f, 120.0f);
	ChestLidPivot->SetRelativeRotation(FQuat(FVector::XAxisVector, FMath::DegreesToRadians(ChestLidLiftSign * Clamped)));
}

void AC_SmartChestActor::ClearChestSyncPrerequisite()
{
	if (USkeletalMeshComponent* PrevMesh = ChestSyncVisualMesh.Get(); IsValid(PrevMesh))
	{
		RemoveTickPrerequisiteComponent(PrevMesh);
	}
	ChestSyncVisualMesh.Reset();
}

bool AC_SmartChestActor::SampleChestSyncCurveAlpha(float& OutAlpha) const
{
	OutAlpha = 0.0f;
	USkeletalMeshComponent* VisualMesh = ChestSyncVisualMesh.Get();
	if (!IsValid(VisualMesh)) return false;
	UAnimInstance* AnimInst = VisualMesh->GetAnimInstance();
	if (!IsValid(AnimInst)) return false;

	UAnimMontage* SyncMtg = ActiveChestSyncMontage.Get();
	const bool bPlayingTarget = IsValid(SyncMtg) ? AnimInst->Montage_IsPlaying(SyncMtg) : AnimInst->IsAnyMontagePlaying();
	if (!bPlayingTarget) return false;

	float Val = 0.0f;
	if (AnimInst->GetCurveValue(FName(TEXT("PropOpenAlpha")), Val))
	{
		OutAlpha = FMath::Clamp(Val, 0.0f, 1.0f);
		return true;
	}
	return false;
}

void AC_SmartChestActor::OnRep_ChestLidOpen()
{
	if (!bHasSplitChestLid) return;
	if (!bIsChestLidOpen)
	{
		ClearChestSyncPrerequisite();
		bChestCurveSyncActive = false;
	}
	SetActorTickEnabled(true);
}

void AC_SmartChestActor::HandleChestInventoryLockChanged(AActor* Interactor, bool bLocked)
{
	(void)Interactor;
	if (!HasAuthority()) return;
	if (!bLocked && bIsChestLidOpen)
	{
		bIsChestLidOpen = false;
		OnRep_ChestLidOpen();
		ForceNetUpdate();
	}
}

void AC_SmartChestActor::Multicast_BeginChestLidSync_Implementation(AActor* InstigatorActor, bool bTargetOpen)
{
	if (!bHasSplitChestLid) return;
	ClearChestSyncPrerequisite();
	bChestCurveSyncActive = false;
	bChestSyncObservedMontagePlaying = false;
	ChestSyncElapsedSec = 0.0f;
	ChestSyncHighestAlpha = 0.0f;
	ChestSyncStartAngleDeg = CurrentLidAngleDeg;
	ChestSyncTargetAngleDeg = bTargetOpen ? LidOpenAngleDeg : 0.0f;
	ActiveChestSyncMontage = ResolveEffectiveChestOpenMontage();

	if (GetNetMode() != NM_DedicatedServer && IsValid(InstigatorActor))
	{
		if (USkeletalMeshComponent* VisualMesh = UCB_InteractionMotionComponent::ResolveVisualMeshForActor(InstigatorActor))
		{
			ChestSyncVisualMesh = VisualMesh;
			AddTickPrerequisiteComponent(VisualMesh);
			bChestCurveSyncActive = true;
		}
	}
	SetActorTickEnabled(true);
}

void AC_SmartChestActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bHasSplitChestLid || !IsValid(ChestLidPivot))
	{
		SetActorTickEnabled(false);
		return;
	}

	if (bChestCurveSyncActive)
	{
		ChestSyncElapsedSec += DeltaSeconds;
		float CurveAlpha = 0.0f;
		if (SampleChestSyncCurveAlpha(CurveAlpha))
		{
			bChestSyncObservedMontagePlaying = true;
			ChestSyncHighestAlpha = FMath::Max(ChestSyncHighestAlpha, FMath::Clamp(CurveAlpha, 0.0f, 1.0f));
			CurrentLidAngleDeg = FMath::Lerp(ChestSyncStartAngleDeg, ChestSyncTargetAngleDeg, ChestSyncHighestAlpha);
			ApplyChestLidRotation(CurrentLidAngleDeg);
			if (ChestSyncHighestAlpha >= 0.995f)
			{
				CurrentLidAngleDeg = ChestSyncTargetAngleDeg;
				ApplyChestLidRotation(CurrentLidAngleDeg);
				bChestCurveSyncActive = false;
				ClearChestSyncPrerequisite();
				SetActorTickEnabled(false);
			}
			return;
		}

		if (!bChestSyncObservedMontagePlaying && ChestSyncElapsedSec < 0.25f) return;

		bChestCurveSyncActive = false;
		ClearChestSyncPrerequisite();
	}

	const float TargetDeg = bIsChestLidOpen ? LidOpenAngleDeg : 0.0f;
	CurrentLidAngleDeg = FMath::FInterpConstantTo(CurrentLidAngleDeg, TargetDeg, DeltaSeconds, FMath::Max(45.0f, LidSwingSpeedDegPerSec));
	ApplyChestLidRotation(CurrentLidAngleDeg);
	if (FMath::IsNearlyEqual(CurrentLidAngleDeg, TargetDeg, 0.15f))
	{
		CurrentLidAngleDeg = TargetDeg;
		ApplyChestLidRotation(CurrentLidAngleDeg);
		SetActorTickEnabled(false);
	}
}

void AC_SmartChestActor::ComputeContainerApproachTransform(const AActor* InstigatorActor, FVector& OutStandLoc, FRotator& OutFaceRot) const
{
	const FVector ActorLoc = GetActorLocation();
	const float TraceHeightZ = IsA<AC_SmartWardrobeActor>() ? 85.0f : 45.0f;

	auto MeasureSurfaceExtentAlongDir = [this, &ActorLoc, TraceHeightZ](const FVector& OutwardDir2D) -> float
	{
		float MeasuredExtent = 34.0f;
		if (!IsValid(DisplayMesh)) return MeasuredExtent;

		if (const UStaticMesh* StaticMesh = DisplayMesh->GetStaticMesh())
		{
			const FBox LocalBox = StaticMesh->GetBoundingBox();
			const FVector Scale = DisplayMesh->GetRelativeScale3D().GetAbs();
			const FVector LocalDir = DisplayMesh->GetComponentTransform().InverseTransformVectorNoScale(OutwardDir2D).GetSafeNormal2D();
			if (!LocalDir.IsNearlyZero())
			{
				const float ExtX = (LocalDir.X >= 0.0f ? FMath::Abs(LocalBox.Max.X) : FMath::Abs(LocalBox.Min.X)) * Scale.X;
				const float ExtY = (LocalDir.Y >= 0.0f ? FMath::Abs(LocalBox.Max.Y) : FMath::Abs(LocalBox.Min.Y)) * Scale.Y;
				MeasuredExtent = FMath::Clamp(FMath::Abs(LocalDir.X) * ExtX + FMath::Abs(LocalDir.Y) * ExtY, 20.0f, 80.0f);
			}
		}

		const FVector TraceEnd = ActorLoc + FVector(0.0f, 0.0f, TraceHeightZ);
		const FVector TraceStart = TraceEnd + OutwardDir2D * 220.0f;
		FCollisionQueryParams TraceParams(SCENE_QUERY_STAT(SmartChestSurfaceTrace), true);
		FHitResult Hit;
		if (DisplayMesh->LineTraceComponent(Hit, TraceStart, TraceEnd, TraceParams) && Hit.bBlockingHit)
		{
			const float DotDist = FVector::DotProduct(Hit.ImpactPoint - ActorLoc, OutwardDir2D);
			if (DotDist > 12.0f && DotDist < 120.0f) MeasuredExtent = DotDist;
		}
		return MeasuredExtent;
	};

	FVector PreferredDir = GetActorForwardVector().GetSafeNormal2D();
	// SM_Stylized_Chest / SM_C_SmartChest_Base 的铁扣正脸在局部 +Y（RightVector），优先站到箱盖铁扣正前方！
	if (bHasSplitChestLid && IsValid(DisplayMesh))
	{
		const FVector ClaspForward = DisplayMesh->GetRightVector().GetSafeNormal2D();
		if (!ClaspForward.IsNearlyZero()) PreferredDir = ClaspForward;
	}
	if (PreferredDir.IsNearlyZero()) PreferredDir = FVector::ForwardVector;

	const float ReachClearance = bHasSplitChestLid ? 40.0f : 46.0f;
	float StandDist = FMath::Clamp(MeasureSurfaceExtentAlongDir(PreferredDir) + ReachClearance, 62.0f, 115.0f);
	// 默认优先站到箱盖锁扣/柜门正前方；若正前方被墙壁或邻近家具遮挡，自动回退玩家当前一侧并重新测量表面距离
	FVector CandidateLoc = ActorLoc + PreferredDir * StandDist;

	const AActor* PawnActor = SmartChestInternal::ResolvePawnForApproach(InstigatorActor);
	if (IsValid(PawnActor))
	{
		if (UWorld* World = GetWorld())
		{
			FCollisionQueryParams Params(SCENE_QUERY_STAT(SmartChestFrontCheck), false, this);
			Params.AddIgnoredActor(PawnActor);
			if (InstigatorActor != PawnActor) Params.AddIgnoredActor(InstigatorActor);

			const FVector TestCenter(CandidateLoc.X, CandidateLoc.Y, ActorLoc.Z + 88.0f);
			if (World->OverlapBlockingTestByChannel(TestCenter, FQuat::Identity, ECC_Pawn, FCollisionShape::MakeCapsule(28.0f, 55.0f), Params))
			{
				const FVector ToPlayer = (PawnActor->GetActorLocation() - ActorLoc).GetSafeNormal2D();
				if (!ToPlayer.IsNearlyZero())
				{
					PreferredDir = ToPlayer;
					StandDist = FMath::Clamp(MeasureSurfaceExtentAlongDir(PreferredDir) + 46.0f, 68.0f, 118.0f);
					CandidateLoc = ActorLoc + PreferredDir * StandDist;

					const FVector FallbackCenter(CandidateLoc.X, CandidateLoc.Y, ActorLoc.Z + 88.0f);
					if (World->OverlapBlockingTestByChannel(FallbackCenter, FQuat::Identity, ECC_Pawn, FCollisionShape::MakeCapsule(28.0f, 55.0f), Params))
					{
						CandidateLoc = PawnActor->GetActorLocation();
					}
				}
			}
		}
	}

	OutStandLoc = CandidateLoc;
	OutStandLoc.Z = ActorLoc.Z;
	OutFaceRot = FRotator(0.0f, (-PreferredDir).Rotation().Yaw, 0.0f);
}

void AC_SmartChestActor::OnInventoryInteracted_Implementation(AActor* Interactor)
{
	Super::OnInventoryInteracted_Implementation(Interactor);
	if (!HasAuthority() || !IsValid(Interactor)) return;

	if (const UCB_NIContainerInteractableComponent* ContainerEI = Cast<UCB_NIContainerInteractableComponent>(InventoryInteractionComponent))
	{
		if (ContainerEI->IsOpeningFromIntercept()) return;
	}

	UAnimMontage* SyncMtg = ResolveEffectiveChestOpenMontage();
	const TSoftObjectPtr<UAnimMontage> SyncSoft(SyncMtg);
	const TSoftObjectPtr<UAnimMontage>& PlaySoft = SyncSoft.ToSoftObjectPath().IsValid() ? SyncSoft : OpenContainerMontage;

	if (UCB_InteractionMotionComponent* MotionComp = UCB_InteractionMotionComponent::ResolveForActor(Interactor))
	{
		FVector StandLoc;
		FRotator FaceRot;
		ComputeContainerApproachTransform(Interactor, StandLoc, FaceRot);

		FCB_InteractionWalkApproachParams WalkParams;
		WalkParams.TargetLocation = StandLoc;
		WalkParams.TargetRotation = FaceRot;
		WalkParams.TargetActor = this;
		WalkParams.WatchMontage = PlaySoft;
		WalkParams.ActionLockDuration = 0.75f;
		WalkParams.ArrivalPosToleranceCm = 14.0f;
		WalkParams.ArrivalYawToleranceDeg = 16.0f;
		WalkParams.MaxApproachSeconds = 1.8f;
		WalkParams.bAllowPlayerCancel = true;
		WalkParams.LockReason = IsA<AC_SmartWardrobeActor>() ? TEXT("SmartWardrobe") : TEXT("SmartChest");

		TWeakObjectPtr<AActor> WeakInteractor(Interactor);
		MotionComp->BeginNaturalWalkAndLock(WalkParams, FCB_OnWalkApproachFinished::CreateWeakLambda(this, [this, WeakInteractor, PlaySoft](bool bArrived)
		{
			if (!bArrived || !HasAuthority()) return;
			AActor* Actor = WeakInteractor.Get();
			if (!IsValid(Actor)) return;
			if (UEI_InteractableComponent* EI = Cast<UEI_InteractableComponent>(InventoryInteractionComponent))
			{
				EI->TriggerOneShotInteractionMontage(Actor, PlaySoft);
			}
			if (bHasSplitChestLid)
			{
				bIsChestLidOpen = true;
				Multicast_BeginChestLidSync(Actor, true);
				ForceNetUpdate();
			}
		}));
		return;
	}

	if (UEI_InteractableComponent* EI = Cast<UEI_InteractableComponent>(InventoryInteractionComponent))
	{
		EI->TriggerOneShotInteractionMontage(Interactor, PlaySoft);
	}
	if (bHasSplitChestLid)
	{
		bIsChestLidOpen = true;
		Multicast_BeginChestLidSync(Interactor, true);
		ForceNetUpdate();
	}
}

void AC_SmartChestActor::BeginPlay()
{
	Super::BeginPlay();

	if (IsValid(DisplayMesh))
	{
		DisplayMesh->SetCollisionProfileName(TEXT("BlockAllDynamic"));
		DisplayMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		DisplayMesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
		DisplayMesh->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);
	}

	if (IsValid(InteractionBox))
	{
		InteractionBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		InteractionBox->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
		InteractionBox->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);
	}

	if (bSuppressOverlappingHouseMesh)
	{
		OakhavenSmartPropInternal::SuppressOverlappingHouseStaticMeshes(this, { TEXT("SM_Stylized_Chest") }, 75.0f);
	}

	InitializeSplitChestLidVisuals();

	if (HasAuthority() && IsValid(InventoryComponent))
	{
		InventoryComponent->OnInteractionLockChanged.AddUniqueDynamic(this, &AC_SmartChestActor::HandleChestInventoryLockChanged);
	}

	if (UCB_NIContainerInteractableComponent* ContainerEI = Cast<UCB_NIContainerInteractableComponent>(InventoryInteractionComponent))
	{
		ContainerEI->OnContainerInteractIntercept.BindWeakLambda(
			this,
			[this](AActor* Interactor, UCB_NIContainerInteractableComponent* InteractableComp) -> bool
			{
				if (!HasAuthority() || !IsValid(Interactor) || !IsValid(InteractableComp)) return false;
				if (!IsValid(InventoryComponent) || !InventoryComponent->SupportsExternalInteraction()) return false;

				UNI_InventoryBaseComponent* PlayerInv = UNI_InventoryStatics::ResolveAutoResolveTargetFor(Interactor);
				if (!IsValid(PlayerInv)) return false;
				if (PlayerInv->GetActiveInteractionTargetActor() == this) return false;
				if (SmartChestInternal::IsContainerLockedByOtherInteractor(InventoryComponent, Interactor)) return false;

				const FName LockReason = IsA<AC_SmartWardrobeActor>() ? TEXT("SmartWardrobe") : TEXT("SmartChest");
				UAnimMontage* SyncChestMtg = ResolveEffectiveChestOpenMontage();
				const TSoftObjectPtr<UAnimMontage> SyncChestSoft(SyncChestMtg);
				const TSoftObjectPtr<UAnimMontage>& PlaySoft = SyncChestSoft.ToSoftObjectPath().IsValid() ? SyncChestSoft : OpenContainerMontage;

				auto TriggerChestOpenSync = [this, PlaySoft](AActor* TargetActor, UCB_NIContainerInteractableComponent* LiveEI)
				{
					LiveEI->TriggerOneShotInteractionMontage(TargetActor, PlaySoft);
					if (bHasSplitChestLid)
					{
						bIsChestLidOpen = true;
						Multicast_BeginChestLidSync(TargetActor, true);
						ForceNetUpdate();
					}
					LiveEI->TryOpenContainerFromIntercept(TargetActor);
				};

				UCB_InteractionMotionComponent* MotionComp = UCB_InteractionMotionComponent::ResolveForActor(Interactor);
				if (!IsValid(MotionComp))
				{
					TriggerChestOpenSync(Interactor, InteractableComp);
					return true;
				}
				if (MotionComp->IsInFurnitureMode()) return true;
				if (MotionComp->IsWalkingApproachActive() && MotionComp->GetActiveLockReason() == LockReason) return true;

				FVector StandLoc;
				FRotator FaceRot;
				ComputeContainerApproachTransform(Interactor, StandLoc, FaceRot);

				const AActor* PawnActor = SmartChestInternal::ResolvePawnForApproach(Interactor);
				const FVector PawnLoc = IsValid(PawnActor) ? PawnActor->GetActorLocation() : Interactor->GetActorLocation();
				const float PawnYaw = IsValid(PawnActor) ? PawnActor->GetActorRotation().Yaw : Interactor->GetActorRotation().Yaw;
				const float DistToStand2D = FVector::Dist2D(PawnLoc, StandLoc);
				const float DistToBox2D = FVector::Dist2D(PawnLoc, GetActorLocation());
				const FVector FrontDir = (StandLoc - GetActorLocation()).GetSafeNormal2D();
				const FVector FromBoxToPawn = (PawnLoc - GetActorLocation()).GetSafeNormal2D();
				const float SideDot = (!FrontDir.IsNearlyZero() && !FromBoxToPawn.IsNearlyZero())
					? FVector::DotProduct(FromBoxToPawn, FrontDir)
					: 1.0f;
				const float ToBoxYaw = !FromBoxToPawn.IsNearlyZero() ? (-FromBoxToPawn).Rotation().Yaw : FaceRot.Yaw;
				const float YawErrToBox = FMath::Abs(FMath::FindDeltaAngleDegrees(PawnYaw, ToBoxYaw));
				const bool bCanOpenFromCurrentSpot = InventoryComponent->CanActorInteract(Interactor);
				const bool bAlreadyInReachFront = bCanOpenFromCurrentSpot
					&& ((DistToStand2D <= 30.0f) || (DistToBox2D <= 130.0f && SideDot >= 0.45f && YawErrToBox <= 60.0f));

				if (bAlreadyInReachFront)
				{
					FCB_InteractionAlignParams AlignParams;
					AlignParams.TargetLocation = GetActorLocation();
					AlignParams.TargetRotation = FRotator(0.0f, ToBoxYaw, 0.0f);
					AlignParams.bUseTargetRotation = true;
					AlignParams.bAdjustPosition = false;
					AlignParams.AlignDuration = 0.14f;
					AlignParams.LockDuration = 0.70f;
					AlignParams.WatchMontage = PlaySoft;
					AlignParams.TargetActor = this;
					AlignParams.LockReason = LockReason;
					MotionComp->BeginInteractionAlignAndLock(AlignParams);
					TriggerChestOpenSync(Interactor, InteractableComp);
					return true;
				}

				FCB_InteractionWalkApproachParams WalkParams;
				WalkParams.TargetLocation = StandLoc;
				WalkParams.TargetRotation = FaceRot;
				WalkParams.TargetActor = this;
				WalkParams.WatchMontage = PlaySoft;
				WalkParams.ActionLockDuration = 0.75f;
				WalkParams.ArrivalPosToleranceCm = 14.0f;
				WalkParams.ArrivalYawToleranceDeg = 16.0f;
				WalkParams.MaxApproachSeconds = 1.8f;
				WalkParams.bAllowPlayerCancel = true;
				WalkParams.LockReason = LockReason;

				TWeakObjectPtr<AActor> WeakInteractor(Interactor);
				TWeakObjectPtr<UCB_NIContainerInteractableComponent> WeakEI(InteractableComp);
				MotionComp->BeginNaturalWalkAndLock(WalkParams, FCB_OnWalkApproachFinished::CreateWeakLambda(
					this,
					[this, WeakInteractor, WeakEI, PlaySoft](bool bArrived)
					{
						if (!bArrived || !HasAuthority()) return;
						AActor* Actor = WeakInteractor.Get();
						UCB_NIContainerInteractableComponent* LiveEI = WeakEI.Get();
						if (!IsValid(Actor) || !IsValid(LiveEI)) return;
						LiveEI->TriggerOneShotInteractionMontage(Actor, PlaySoft);
						if (bHasSplitChestLid)
						{
							bIsChestLidOpen = true;
							Multicast_BeginChestLidSync(Actor, true);
							ForceNetUpdate();
						}
						LiveEI->TryOpenContainerFromIntercept(Actor);
					}));
				return true;
			});
	}

	ApplyContainerPromptAndFilter();

	if (HasAuthority() && IsValid(InventoryComponent) && !InitialStockItems.IsEmpty())
	{
		bool bAnyStarterAlreadyPresent = false;
		for (const FC_ChestStarterItem& Entry : InitialStockItems)
		{
			if (Entry.ItemTag.IsValid() && InventoryComponent->HasItemByTag(Entry.ItemTag, 1, ENI_InventoryTagMatch::Exact))
			{
				bAnyStarterAlreadyPresent = true;
				break;
			}
		}

		if (!bAnyStarterAlreadyPresent)
		{
			for (const FC_ChestStarterItem& Entry : InitialStockItems)
			{
				if (Entry.ItemTag.IsValid() && Entry.Count > 0)
				{
					InventoryComponent->TryAddItemByTag(Entry.ItemTag, Entry.Count);
				}
			}
		}
	}
}

void AC_SmartChestActor::GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const
{
	TagContainer.AddTag(IsValid(SmartObjectAffordance) && SmartObjectAffordance->InteractableTag.IsValid()
		? SmartObjectAffordance->InteractableTag
		: EGA_Tags::Interactable_Chest);
}

bool AC_SmartChestActor::OccupyStation(AActor* WorkerActor)
{
	if (!IsValid(WorkerActor)) return false;
	if (CurrentOccupant.IsValid() && CurrentOccupant.Get() != WorkerActor) return false;
	CurrentOccupant = WorkerActor;
	return true;
}

void AC_SmartChestActor::VacateStation(AActor* WorkerActor)
{
	if (!IsValid(WorkerActor) || CurrentOccupant.Get() == WorkerActor) CurrentOccupant.Reset();
}

bool AC_SmartChestActor::BeginWorkPostureAtStation(AActor* WorkerActor)
{
	return OccupyStation(WorkerActor);
}

void AC_SmartChestActor::EndWorkPostureAtStation(AActor* WorkerActor)
{
	VacateStation(WorkerActor);
}

FTransform AC_SmartChestActor::GetStationWorkTransform() const
{
	const FVector LocalOffset = IsValid(SmartObjectAffordance) ? SmartObjectAffordance->SlotApproachOffset : FVector(95.0f, 0.0f, 0.0f);
	const FVector WorldPos = GetActorTransform().TransformPosition(LocalOffset);
	const FRotator FacingRot = (GetActorLocation() - WorldPos).Rotation();
	return FTransform(FRotator(0.0f, FacingRot.Yaw, 0.0f), WorldPos);
}

FName AC_SmartChestActor::GetStationAnchorId() const
{
	if (IsValid(SmartObjectAffordance) && !SmartObjectAffordance->ObjectId.IsNone()) return SmartObjectAffordance->ObjectId;
	return HouseId.IsNone() ? FName(TEXT("SmartChest")) : FName(*FString::Printf(TEXT("Chest_%s"), *HouseId.ToString()));
}

FGameplayTag AC_SmartChestActor::GetInteractablePortTag() const
{
	return IsValid(SmartObjectAffordance) && SmartObjectAffordance->InteractableTag.IsValid()
		? SmartObjectAffordance->InteractableTag
		: EGA_Tags::Interactable_Chest;
}

FName AC_SmartChestActor::GetInteractablePortId() const
{
	return GetStationAnchorId();
}

FVector AC_SmartChestActor::GetInteractionApproachLocation(const AActor* RequestingActor) const
{
	return GetStationWorkTransform().GetLocation();
}

bool AC_SmartChestActor::CanInteractWithPort(const AActor* RequestingActor, FName ItemOrParamId, FString& OutBlockedReason) const
{
	if (CurrentOccupant.IsValid() && CurrentOccupant.Get() != RequestingActor)
	{
		OutBlockedReason = TEXT("Container_Occupied");
		return false;
	}
	OutBlockedReason.Reset();
	return true;
}

bool AC_SmartChestActor::ExecutePortInteraction(AActor* RequestingActor, FName ItemOrParamId, const FString& ExtraArgsJson, FString& OutFailureReason)
{
	if (!HasAuthority())
	{
		OutFailureReason = TEXT("NoAuthority");
		return false;
	}
	if (!CanInteractWithPort(RequestingActor, ItemOrParamId, OutFailureReason)) return false;
	return OccupyStation(RequestingActor);
}

void AC_SmartChestActor::ConfigureHouseContainer(FName InHouseId, EC_SmartPropOwnership InOwnership, FName InOwnerResidentId)
{
	HouseId = InHouseId;
	Ownership = InOwnership;
	OwnerResidentId = InOwnerResidentId;

	if (IsValid(SmartObjectAffordance))
	{
		SmartObjectAffordance->ObjectId = FName(*FString::Printf(TEXT("%s_%s"),
			IsA<AC_SmartWardrobeActor>() ? TEXT("Wardrobe") : TEXT("Chest"),
			*InHouseId.ToString()));
	}
}

void AC_SmartChestActor::ApplyContainerPromptAndFilter()
{
	if (HasAuthority() && IsValid(InventoryComponent))
	{
		InventoryComponent->SetAllowExternalInteraction(true);
		if (ContainerSlotCount > InventoryComponent->GetMaxInventorySlotCount())
		{
			InventoryComponent->SetMaxInventorySlotCount(ContainerSlotCount);
		}
		InventoryComponent->SetInventorySlotCount(ContainerSlotCount);
	}

	if (UEI_InteractableComponent* EI = Cast<UEI_InteractableComponent>(InventoryInteractionComponent))
	{
		if (UCB_NIContainerInteractableComponent* ContainerEI = Cast<UCB_NIContainerInteractableComponent>(EI))
		{
			ContainerEI->SanitizeLegacyInteractionDefaults();
		}
		EI->ActionTag = OakhavenTags::Action_OpenContainer;
		EI->SetRelativeLocation(FVector(0.0f, 0.0f, 75.0f));
		if (HasAuthority())
		{
			EI->SetDisplayText(ContainerDisplayText);
			EI->SetTooltipText(ContainerTooltipText);
		}
		else
		{
			EI->InteractableData.DisplayText = ContainerDisplayText;
			EI->InteractableData.TooltipText = ContainerTooltipText;
			EI->RefreshInteractableData();
		}
	}
}

// =================================================================================================
// 4. AC_SmartWardrobeActor
// =================================================================================================

AC_SmartWardrobeActor::AC_SmartWardrobeActor(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	ContainerSlotCount = 12;
	ContainerDisplayText = LOCTEXT("WardrobeDisplay", "打开衣柜（存放装备）");
	ContainerTooltipText = LOCTEXT("WardrobeTooltip", "专用装备储物柜：仅允许存放装备、武器与工具");

	if (IsValid(DisplayMesh))
	{
		static ConstructorHelpers::FObjectFinder<UStaticMesh> DefaultWardrobeMesh(
			TEXT("/Game/StylizedIsland/Mesh/Props/SM_Wardrobe/SM_Wardrobe/SM_Wardrobe.SM_Wardrobe"));
		if (DefaultWardrobeMesh.Succeeded())
		{
			DisplayMesh->SetStaticMesh(DefaultWardrobeMesh.Object);
		}
	}

	if (IsValid(InteractionBox))
	{
		InteractionBox->InitBoxExtent(FVector(65.0f, 75.0f, 110.0f));
		InteractionBox->SetRelativeLocation(FVector(0.0f, 0.0f, 100.0f));
	}

	if (IsValid(SmartObjectAffordance))
	{
		SmartObjectAffordance->ObjectId = TEXT("SmartWardrobe");
		SmartObjectAffordance->DisplayName = LOCTEXT("WardrobeSOName", "装备衣柜");
		SmartObjectAffordance->InteractableTag = OakhavenTags::Interactable_Wardrobe;
		SmartObjectAffordance->SupportedActions = { TEXT("open"), TEXT("store"), TEXT("equip"), TEXT("change_clothes"), TEXT("use") };
	}

	AllowedEquipmentTags.AddTag(OakhavenTags::Item_Equipment_Root);
	AllowedEquipmentTags.AddTag(GameItems::Weapons::Category);
	AllowedEquipmentTags.AddTag(GameItems::Tools::Category);

	OpenContainerMontage = TSoftObjectPtr<UAnimMontage>(FSoftObjectPath(
		TEXT("/Game/0_Cooker/Animations/Montages/Interaction/AM_C_Interact_LockerOpen.AM_C_Interact_LockerOpen")));
}

void AC_SmartWardrobeActor::ApplyContainerPromptAndFilter()
{
	if (bSuppressOverlappingHouseMesh)
	{
		OakhavenSmartPropInternal::SuppressOverlappingHouseStaticMeshes(this, { TEXT("SM_Wardrobe") }, 85.0f);
	}

	Super::ApplyContainerPromptAndFilter();

	if (HasAuthority() && IsValid(InventoryComponent) && !AllowedEquipmentTags.IsEmpty())
	{
		InventoryComponent->SetContainerAllowedItemTags(AllowedEquipmentTags);
	}

	if (UEI_InteractableComponent* EI = Cast<UEI_InteractableComponent>(InventoryInteractionComponent))
	{
		EI->ActionTag = OakhavenTags::Action_OpenWardrobe;
		EI->SetRelativeLocation(FVector(0.0f, 0.0f, 130.0f));
	}
}

// =================================================================================================
// 5. AC_SmartFireplaceActor
// =================================================================================================

AC_SmartFireplaceActor::AC_SmartFireplaceActor()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	bReplicates = true;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	FireplaceMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("FireplaceMesh"));
	FireplaceMesh->SetupAttachment(SceneRoot);
	FireplaceMesh->SetCollisionProfileName(TEXT("BlockAllDynamic"));
	FireplaceMesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	FireplaceMesh->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> DefaultFireplaceMesh(
		TEXT("/Game/StylizedIsland/Mesh/Props/SM_Fireplace/SM_Fireplace/SM_Fireplace.SM_Fireplace"));
	if (DefaultFireplaceMesh.Succeeded())
	{
		FireplaceMesh->SetStaticMesh(DefaultFireplaceMesh.Object);
	}

	FireVFXComponent = CreateDefaultSubobject<UNiagaraComponent>(TEXT("FireVFXComponent"));
	FireVFXComponent->SetupAttachment(SceneRoot);
	FireVFXComponent->SetRelativeLocation(FVector(15.0f, 0.0f, 45.0f));
	FireVFXComponent->bAutoActivate = false;

	FireNiagaraAsset = TSoftObjectPtr<UNiagaraSystem>(
		FSoftObjectPath(TEXT("/Game/StylizedIsland/StylizedVFX/FirePlace/NS_FirePlace.NS_FirePlace")));

	FireLightComponent = CreateDefaultSubobject<UPointLightComponent>(TEXT("FireLightComponent"));
	FireLightComponent->SetupAttachment(SceneRoot);
	FireLightComponent->SetRelativeLocation(FVector(55.0f, 0.0f, 85.0f));
	FireLightComponent->SetLightColor(FLinearColor(1.0f, 0.56f, 0.22f));
	FireLightComponent->SetIntensity(BaseLightIntensity);
	FireLightComponent->SetAttenuationRadius(LightAttenuationRadius);
	FireLightComponent->SetCastShadows(false);
	FireLightComponent->SetVisibility(false);

	HeatSourceComponent = CreateDefaultSubobject<UUDSC_HeatSourceComponent>(TEXT("HeatSourceComponent"));
	HeatSourceComponent->SetupAttachment(SceneRoot);
	HeatSourceComponent->SetRelativeLocation(FVector(35.0f, 0.0f, 65.0f));

	InteractionBox = CreateDefaultSubobject<UBoxComponent>(TEXT("InteractionBox"));
	InteractionBox->SetupAttachment(SceneRoot);
	InteractionBox->InitBoxExtent(FVector(85.0f, 85.0f, 95.0f));
	InteractionBox->SetRelativeLocation(FVector(25.0f, 0.0f, 85.0f));
	InteractionBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	InteractionBox->SetCollisionResponseToAllChannels(ECR_Ignore);
	InteractionBox->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	InteractionBox->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);
	InteractionBox->SetCanEverAffectNavigation(false);

	FireplaceInteractable = CreateDefaultSubobject<UEI_InteractableComponent>(TEXT("FireplaceInteractable"));
	FireplaceInteractable->SetupAttachment(SceneRoot);
	FireplaceInteractable->SetRelativeLocation(FVector(35.0f, 0.0f, 115.0f));
	FireplaceInteractable->InteractableData.DisplayText = LOCTEXT("FireplaceIgnitePrompt", "点燃壁炉");
	FireplaceInteractable->InteractableData.TooltipText = LOCTEXT("FireplaceIgniteTip", "点火取暖并照亮室内（接入 UDSC 热源系统）");
	FireplaceInteractable->InteractableData.InteractionType = EEI_InteractionType::EIT_Press;
	FireplaceInteractable->ActionTag = OakhavenTags::Action_Fireplace;

	SmartObjectComponent = CreateDefaultSubobject<USmartObjectComponent>(TEXT("SmartObjectComponent"));
	SmartObjectComponent->SetupAttachment(SceneRoot);

	SmartObjectAffordance = CreateDefaultSubobject<UEGA_SmartObjectAffordanceComponent>(TEXT("SmartObjectAffordance"));
	SmartObjectAffordance->ObjectId = TEXT("SmartFireplace");
	SmartObjectAffordance->DisplayName = LOCTEXT("FireplaceSOName", "取暖壁炉");
	SmartObjectAffordance->InteractableTag = OakhavenTags::Interactable_Fireplace;
	SmartObjectAffordance->SupportedActions = { TEXT("ignite"), TEXT("extinguish"), TEXT("warm_up"), TEXT("use") };
	SmartObjectAffordance->TargetPosture = EEGA_NPCPosture::Standing;
	SmartObjectAffordance->bRequireSmartObjectSlotClaim = true;
	SmartObjectAffordance->bAutoRegisterSmartObjectOnBeginPlay = true;
	// SM_Fireplace 火膛拱口实测朝向局部 +Y 轴（右侧向量），石台底座前缘延伸至 ~72cm
	SmartObjectAffordance->SlotApproachOffset = FVector(0.0f, 118.0f, 0.0f);
	SmartObjectAffordance->SlotApproachRotation = FRotator(0.0f, -90.0f, 0.0f);

	IgniteMontage = TSoftObjectPtr<UAnimMontage>(FSoftObjectPath(
		TEXT("/Game/0_Cooker/Animations/Montages/Interaction/AM_C_Interact_IgniteFire.AM_C_Interact_IgniteFire")));
}

void AC_SmartFireplaceActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AC_SmartFireplaceActor, bIsLit);
}

void AC_SmartFireplaceActor::BeginPlay()
{
	// 在 HeatSourceComponent::BeginPlay 注册前同步初始开关状态
	if (HasAuthority() && IsValid(HeatSourceComponent))
	{
		HeatSourceComponent->SetHeatSourceEnabled(bIsLit);
	}

	Super::BeginPlay();

	if (bSuppressOverlappingHouseMesh)
	{
		OakhavenSmartPropInternal::SuppressOverlappingHouseStaticMeshes(this, { TEXT("SM_Fireplace") }, 85.0f);
	}

	if (IsValid(FireVFXComponent) && !FireVFXComponent->GetAsset())
	{
		if (UNiagaraSystem* LoadedVFX = FireNiagaraAsset.LoadSynchronous())
		{
			FireVFXComponent->SetAsset(LoadedVFX);
		}
	}

	if (IsValid(FireplaceInteractable))
	{
		FireplaceInteractable->OnInteract.AddUniqueDynamic(this, &AC_SmartFireplaceActor::HandleFireplaceInteracted);
	}

	ApplyLitVisualsAndHeat();
}

void AC_SmartFireplaceActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(IgniteSuppressRestoreTimerHandle);
		World->GetTimerManager().ClearTimer(FireplaceContactTimerHandle);
	}
	if (HasAuthority()) OakhavenSmartPropInternal::SetInstigatorHeldVisualSuppressed(PendingIgniteSuppressedActor.Get(), TEXT("SmartFireplace"), false);
	PendingIgniteSuppressedActor.Reset();
	if (IsValid(FireplaceInteractable))
	{
		FireplaceInteractable->OnInteract.RemoveDynamic(this, &AC_SmartFireplaceActor::HandleFireplaceInteracted);
	}
	Super::EndPlay(EndPlayReason);
}

void AC_SmartFireplaceActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!bIsLit || !IsValid(FireLightComponent))
	{
		SetActorTickEnabled(false);
		return;
	}

	FlickerPhase += DeltaSeconds * 7.5f;
	const float Wave = 0.6f * FMath::Sin(FlickerPhase) + 0.4f * FMath::Sin(FlickerPhase * 2.37f + 1.1f);
	const float Intensity = BaseLightIntensity * (1.0f + Wave * FlickerAmplitude);
	FireLightComponent->SetIntensity(FMath::Max(0.0f, Intensity));
}

void AC_SmartFireplaceActor::GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const
{
	TagContainer.AddTag(OakhavenTags::Interactable_Fireplace);
}

bool AC_SmartFireplaceActor::OccupyStation(AActor* WorkerActor)
{
	if (!IsValid(WorkerActor)) return false;
	if (CurrentOccupant.IsValid() && CurrentOccupant.Get() != WorkerActor) return false;
	CurrentOccupant = WorkerActor;
	return true;
}

void AC_SmartFireplaceActor::VacateStation(AActor* WorkerActor)
{
	if (!IsValid(WorkerActor) || CurrentOccupant.Get() == WorkerActor) CurrentOccupant.Reset();
}

bool AC_SmartFireplaceActor::BeginWorkPostureAtStation(AActor* WorkerActor)
{
	return OccupyStation(WorkerActor);
}

void AC_SmartFireplaceActor::EndWorkPostureAtStation(AActor* WorkerActor)
{
	VacateStation(WorkerActor);
}

FTransform AC_SmartFireplaceActor::GetStationWorkTransform() const
{
	FVector StandLoc;
	FRotator FaceRot;
	ComputeFireplaceApproachTransform(nullptr, StandLoc, FaceRot);
	return FTransform(FaceRot, StandLoc);
}

FName AC_SmartFireplaceActor::GetStationAnchorId() const
{
	if (IsValid(SmartObjectAffordance) && !SmartObjectAffordance->ObjectId.IsNone()) return SmartObjectAffordance->ObjectId;
	return HouseId.IsNone() ? FName(TEXT("SmartFireplace")) : FName(*FString::Printf(TEXT("Fireplace_%s"), *HouseId.ToString()));
}

FGameplayTag AC_SmartFireplaceActor::GetInteractablePortTag() const
{
	return OakhavenTags::Interactable_Fireplace;
}

FName AC_SmartFireplaceActor::GetInteractablePortId() const
{
	return GetStationAnchorId();
}

FVector AC_SmartFireplaceActor::GetInteractionApproachLocation(const AActor* RequestingActor) const
{
	return GetStationWorkTransform().GetLocation();
}

bool AC_SmartFireplaceActor::CanInteractWithPort(const AActor* RequestingActor, FName ItemOrParamId, FString& OutBlockedReason) const
{
	OutBlockedReason.Reset();
	return true;
}

bool AC_SmartFireplaceActor::ExecutePortInteraction(AActor* RequestingActor, FName ItemOrParamId, const FString& ExtraArgsJson, FString& OutFailureReason)
{
	if (!HasAuthority())
	{
		OutFailureReason = TEXT("NoAuthority");
		return false;
	}

	const FString ActionLower = ItemOrParamId.ToString().ToLower();
	if (ActionLower == TEXT("ignite"))
	{
		SetFireplaceLitAuthoritative(true);
	}
	else if (ActionLower == TEXT("extinguish"))
	{
		SetFireplaceLitAuthoritative(false);
	}
	else if (ActionLower == TEXT("warm_up"))
	{
		if (!bIsLit) SetFireplaceLitAuthoritative(true);
		OccupyStation(RequestingActor);
	}
	else
	{
		ToggleFireplaceAuthoritative(RequestingActor);
	}

	OutFailureReason.Reset();
	return true;
}

void AC_SmartFireplaceActor::SetFireplaceLitAuthoritative(bool bNewLit)
{
	if (!HasAuthority() || bIsLit == bNewLit) return;
	bIsLit = bNewLit;
	ApplyLitVisualsAndHeat();
	ForceNetUpdate();
}

void AC_SmartFireplaceActor::ComputeFireplaceApproachTransform(const AActor* InstigatorActor, FVector& OutStandLoc, FRotator& OutFaceRot) const
{
	// SM_Fireplace 火膛拱口实测正朝局部 +Y（+GetActorRightVector()），绝不可走局部 +X 实心砖侧墙！
	const FVector HearthOutwardDir = GetActorRightVector().GetSafeNormal2D();
	const FVector SafeOutward = HearthOutwardDir.IsNearlyZero() ? FVector::RightVector : HearthOutwardDir;

	float PlinthFrontY = 72.0f;
	if (IsValid(FireplaceMesh))
	{
		if (const UStaticMesh* StaticMesh = FireplaceMesh->GetStaticMesh())
		{
			const FBox LocalBox = StaticMesh->GetBoundingBox();
			const FVector Scale = FireplaceMesh->GetRelativeScale3D().GetAbs();
			PlinthFrontY = FMath::Clamp(LocalBox.Max.Y * Scale.Y + FireplaceMesh->GetRelativeLocation().Y, 45.0f, 105.0f);
		}

		// 在底层石台高度（BaseZ + 14cm）沿火膛法线向内射线精测石台最前缘，避免踩上石台或头胸穿入上方砖墙
		const FVector TraceEnd = GetActorLocation() + FVector(0.0f, 0.0f, 14.0f);
		const FVector TraceStart = TraceEnd + SafeOutward * 220.0f;
		FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(FireplacePlinthFrontTrace), true, InstigatorActor);
		FHitResult Hit;
		if (FireplaceMesh->LineTraceComponent(Hit, TraceStart, TraceEnd, QueryParams) && Hit.bBlockingHit)
		{
			const float MeasuredFront = FVector::DotProduct(Hit.ImpactPoint - GetActorLocation(), SafeOutward);
			if (MeasuredFront > 30.0f && MeasuredFront < 130.0f) PlinthFrontY = MeasuredFront;
		}
	}

	// 距石台最前缘外留 44cm（距拱门炉口约 84–90cm），蹲下伸手正对火焰且零砖墙穿模、100% 自由解锁
	const float StandDist = FMath::Clamp(PlinthFrontY + 44.0f, 95.0f, 136.0f);
	OutStandLoc = GetActorLocation() + SafeOutward * StandDist;
	OutStandLoc.Z = GetActorLocation().Z;
	OutFaceRot = FRotator(0.0f, (-SafeOutward).Rotation().Yaw, 0.0f);
}

void AC_SmartFireplaceActor::CommitFireplaceToggleAuthoritative(AActor* InstigatorActor)
{
	if (!HasAuthority()) return;
	SetFireplaceLitAuthoritative(!bIsLit);
	OakhavenSmartPropInternal::SendInfoToast(InstigatorActor, bIsLit
		? LOCTEXT("FireplaceLitToast", "壁炉已点燃：室内开始升温并照亮。")
		: LOCTEXT("FireplaceExtinguishedToast", "壁炉火焰已熄灭。"));
}

void AC_SmartFireplaceActor::BeginFireplaceInteractWithWalk(AActor* InstigatorActor)
{
	if (!HasAuthority() || !IsValid(InstigatorActor)) return;

	UCB_InteractionMotionComponent* MotionComp = UCB_InteractionMotionComponent::ResolveForActor(InstigatorActor);
	if (!IsValid(MotionComp) || !IsValid(FireplaceInteractable))
	{
		ToggleFireplaceAuthoritative(InstigatorActor);
		return;
	}

	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(FireplaceContactTimerHandle);

	FVector StandLoc;
	FRotator FaceRot;
	ComputeFireplaceApproachTransform(InstigatorActor, StandLoc, FaceRot);

	FCB_InteractionWalkApproachParams WalkParams;
	WalkParams.TargetLocation = StandLoc;
	WalkParams.TargetRotation = FaceRot;
	WalkParams.TargetActor = this;
	WalkParams.WatchMontage = IgniteMontage;
	WalkParams.ActionLockDuration = 1.65f;
	WalkParams.ArrivalPosToleranceCm = 8.0f;
	WalkParams.ArrivalYawToleranceDeg = 10.0f;
	WalkParams.MaxApproachSeconds = 2.0f;
	WalkParams.bAllowPlayerCancel = true;
	WalkParams.LockReason = TEXT("SmartFireplace");

	TWeakObjectPtr<AActor> WeakInstigator(InstigatorActor);
	MotionComp->BeginNaturalWalkAndLock(WalkParams, FCB_OnWalkApproachFinished::CreateWeakLambda(this, [this, WeakInstigator](bool bArrived)
	{
		if (!bArrived || !HasAuthority()) return;
		AActor* Actor = WeakInstigator.Get();
		if (!IsValid(Actor) || !IsValid(FireplaceInteractable)) return;

		OakhavenSmartPropInternal::SetInstigatorHeldVisualSuppressed(PendingIgniteSuppressedActor.Get(), TEXT("SmartFireplace"), false);
		PendingIgniteSuppressedActor = Actor;
		OakhavenSmartPropInternal::SetInstigatorHeldVisualSuppressed(Actor, TEXT("SmartFireplace"), true);
		FireplaceInteractable->TriggerOneShotInteractionMontage(Actor, IgniteMontage);

		if (UWorld* World = GetWorld())
		{
			const float Delay = OakhavenSmartPropInternal::ResolveSmartPropMontageSuppressDuration(IgniteMontage, 1.5f);
			World->GetTimerManager().ClearTimer(IgniteSuppressRestoreTimerHandle);
			World->GetTimerManager().SetTimer(IgniteSuppressRestoreTimerHandle, FTimerDelegate::CreateWeakLambda(this, [this]()
			{
				OakhavenSmartPropInternal::SetInstigatorHeldVisualSuppressed(PendingIgniteSuppressedActor.Get(), TEXT("SmartFireplace"), false);
				PendingIgniteSuppressedActor.Reset();
			}), Delay, false);

			// 精确对齐 AM_C_Interact_IgniteFire 蹲下伸手接近火膛帧（~0.46s）再点燃/熄灭火焰与热源
			World->GetTimerManager().ClearTimer(FireplaceContactTimerHandle);
			World->GetTimerManager().SetTimer(FireplaceContactTimerHandle, FTimerDelegate::CreateWeakLambda(this, [this, WeakInstigator]()
			{
				if (HasAuthority()) CommitFireplaceToggleAuthoritative(WeakInstigator.Get());
			}), 0.46f, false);
		}
		else
		{
			CommitFireplaceToggleAuthoritative(Actor);
		}
	}));
}

void AC_SmartFireplaceActor::ToggleFireplaceAuthoritative(AActor* InstigatorActor)
{
	if (!HasAuthority()) return;
	CommitFireplaceToggleAuthoritative(InstigatorActor);
	if (IsValid(FireplaceInteractable) && IsValid(InstigatorActor))
	{
		OakhavenSmartPropInternal::SetInstigatorHeldVisualSuppressed(PendingIgniteSuppressedActor.Get(), TEXT("SmartFireplace"), false);
		PendingIgniteSuppressedActor = InstigatorActor;
		OakhavenSmartPropInternal::SetInstigatorHeldVisualSuppressed(InstigatorActor, TEXT("SmartFireplace"), true);
		FireplaceInteractable->TriggerOneShotInteractionMontage(InstigatorActor, IgniteMontage);
		if (UWorld* World = GetWorld())
		{
			const float Delay = OakhavenSmartPropInternal::ResolveSmartPropMontageSuppressDuration(IgniteMontage, 1.5f);
			World->GetTimerManager().ClearTimer(IgniteSuppressRestoreTimerHandle);
			World->GetTimerManager().SetTimer(IgniteSuppressRestoreTimerHandle, FTimerDelegate::CreateWeakLambda(this, [this]()
			{
				OakhavenSmartPropInternal::SetInstigatorHeldVisualSuppressed(PendingIgniteSuppressedActor.Get(), TEXT("SmartFireplace"), false);
				PendingIgniteSuppressedActor.Reset();
			}), Delay, false);
		}
	}
}

void AC_SmartFireplaceActor::ConfigureHouseFireplace(FName InHouseId, bool bInStartLit)
{
	HouseId = InHouseId;
	bIsLit = bInStartLit;
	if (IsValid(SmartObjectAffordance))
	{
		SmartObjectAffordance->ObjectId = FName(*FString::Printf(TEXT("Fireplace_%s"), *InHouseId.ToString()));
		SmartObjectAffordance->DisplayName = FText::Format(LOCTEXT("HouseFireplaceSO", "{0} 壁炉"), FText::FromName(InHouseId));
	}
}

void AC_SmartFireplaceActor::OnRep_IsLit()
{
	ApplyLitVisualsAndHeat();
}

void AC_SmartFireplaceActor::HandleFireplaceInteracted(UEI_InteractorComponent* Interactor, UEI_InteractableComponent* Interactable, bool bIsLocal)
{
	if (!HasAuthority() || !IsValid(Interactor)) return;
	BeginFireplaceInteractWithWalk(Interactor->GetOwner());
}

void AC_SmartFireplaceActor::ApplyLitVisualsAndHeat()
{
	if (HasAuthority() && IsValid(HeatSourceComponent))
	{
		HeatSourceComponent->SetHeatSourceEnabled(bIsLit);
	}

	if (IsValid(FireLightComponent))
	{
		FireLightComponent->SetAttenuationRadius(LightAttenuationRadius);
		FireLightComponent->SetIntensity(BaseLightIntensity);
		FireLightComponent->SetVisibility(bIsLit);
	}

	if (IsValid(FireVFXComponent))
	{
		if (bIsLit)
		{
			FireVFXComponent->SetVisibility(true, true);
			FireVFXComponent->Activate(true);
		}
		else
		{
			FireVFXComponent->DeactivateImmediate();
			FireVFXComponent->SetVisibility(false, true);
		}
	}

	if (HasAuthority() && IsValid(SmartObjectAffordance))
	{
		SmartObjectAffordance->SetOpenAuthoritative(bIsLit);
	}

	SetActorTickEnabled(bIsLit);
	RefreshFireplacePromptText();
}

void AC_SmartFireplaceActor::RefreshFireplacePromptText()
{
	if (!IsValid(FireplaceInteractable)) return;

	const FText Display = bIsLit
		? LOCTEXT("FireplaceExtinguishPrompt", "熄灭壁炉")
		: LOCTEXT("FireplaceIgnitePrompt2", "点燃壁炉（取暖/照明）");
	const FText Tooltip = bIsLit
		? LOCTEXT("FireplaceExtinguishTip", "熄灭炉火并停止热源与照明")
		: LOCTEXT("FireplaceIgniteTip2", "点亮火焰以取暖并照亮周边");

	if (HasAuthority())
	{
		FireplaceInteractable->SetDisplayText(Display);
		FireplaceInteractable->SetTooltipText(Tooltip);
	}
	else
	{
		FireplaceInteractable->InteractableData.DisplayText = Display;
		FireplaceInteractable->InteractableData.TooltipText = Tooltip;
		FireplaceInteractable->RefreshInteractableData();
	}
}

// =================================================================================================
// 6. AC_SmartWindowActor
// =================================================================================================

namespace
{
	const FName NAME_SmartWindowGASPTraversalTag(TEXT("GASP_WindowTraversal"));
	const FName NAME_SmartWindowGASPBannedTag(TEXT("Banned"));
	const FName NAME_SmartWindowEIThroughBarrierTag(TEXT("EI_BlocksThroughInteraction"));
}

AC_SmartWindowActor::AC_SmartWindowActor()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;
	bReplicates = true;
	SetReplicateMovement(false);

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	LeftShutterPivot = CreateDefaultSubobject<USceneComponent>(TEXT("LeftShutterPivot"));
	LeftShutterPivot->SetupAttachment(SceneRoot);
	LeftShutterPivot->SetRelativeLocation(FVector(-HalfOpeningWidth, ShutterHingeOffsetY, 0.0f));

	LeftShutterMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("LeftShutterMesh"));
	LeftShutterMesh->SetupAttachment(LeftShutterPivot);
	LeftShutterMesh->SetCollisionProfileName(TEXT("BlockAllDynamic"));
	LeftShutterMesh->SetCollisionResponseToChannel(ECC_GameTraceChannel1, ECR_Ignore);
	LeftShutterMesh->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);

	RightShutterPivot = CreateDefaultSubobject<USceneComponent>(TEXT("RightShutterPivot"));
	RightShutterPivot->SetupAttachment(SceneRoot);
	RightShutterPivot->SetRelativeLocation(FVector(HalfOpeningWidth, ShutterHingeOffsetY, 0.0f));

	RightShutterMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("RightShutterMesh"));
	RightShutterMesh->SetupAttachment(RightShutterPivot);
	RightShutterMesh->SetRelativeScale3D(FVector(-1.0f, 1.0f, 1.0f));
	RightShutterMesh->SetCollisionProfileName(TEXT("BlockAllDynamic"));
	RightShutterMesh->SetCollisionResponseToChannel(ECC_GameTraceChannel1, ECR_Ignore);
	RightShutterMesh->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> DefaultWindowShutterMesh(
		TEXT("/Game/StylizedIsland/Mesh/Modular_Pieces/SM_Window_02.SM_Window_02"));
	if (DefaultWindowShutterMesh.Succeeded())
	{
		LeftShutterMesh->SetStaticMesh(DefaultWindowShutterMesh.Object);
		RightShutterMesh->SetStaticMesh(DefaultWindowShutterMesh.Object);
	}

	// GASP 翻越注册碰撞盒：顶面精确对齐窗台 Z=0，宽度 84cm、厚度 40cm，仅响应 ECC_GameTraceChannel1 (TraversalBlock)
	WindowSillTraversalBox = CreateDefaultSubobject<UBoxComponent>(TEXT("WindowSillTraversalBox"));
	WindowSillTraversalBox->SetupAttachment(SceneRoot);
	WindowSillTraversalBox->SetRelativeLocation(FVector(0.0f, 0.0f, -45.0f));
	WindowSillTraversalBox->SetBoxExtent(FVector(42.0f, SillTraversalDepth * 0.5f, 45.0f));
	WindowSillTraversalBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	WindowSillTraversalBox->SetCollisionObjectType(ECC_WorldStatic);
	WindowSillTraversalBox->SetCollisionResponseToAllChannels(ECR_Ignore);
	WindowSillTraversalBox->SetCollisionResponseToChannel(ECC_GameTraceChannel1, ECR_Ignore);
	WindowSillTraversalBox->SetGenerateOverlapEvents(false);
	WindowSillTraversalBox->SetCanEverAffectNavigation(false);
	WindowSillTraversalBox->ComponentTags.AddUnique(NAME_SmartWindowGASPTraversalTag);
	WindowSillTraversalBox->ComponentTags.AddUnique(NAME_SmartWindowGASPBannedTag);

	// 窗台防站立人字陡坡（55° 不可行走屋脊）：彻底消灭窗台平面落脚点，跳上即顺坡滑落屋内或屋外
	auto InitAntiStandSlope = [this](const TCHAR* Name, float SideSign) -> UBoxComponent*
	{
		UBoxComponent* Slope = CreateDefaultSubobject<UBoxComponent>(Name);
		Slope->SetupAttachment(SceneRoot);
		const FVector SlopeNormal = FVector(0.0f, SideSign * 0.82f, 0.57f).GetSafeNormal();
		Slope->SetRelativeRotation(FQuat::FindBetweenNormals(FVector::UpVector, SlopeNormal).Rotator());
		Slope->SetRelativeLocation(FVector(0.0f, SideSign * 11.0f, 5.0f));
		Slope->SetBoxExtent(FVector(HalfOpeningWidth + 2.0f, 17.0f, 3.0f));
		Slope->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		Slope->SetCollisionObjectType(ECC_WorldStatic);
		Slope->SetCollisionResponseToAllChannels(ECR_Ignore);
		Slope->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
		Slope->SetWalkableSlopeOverride(FWalkableSlopeOverride(WalkableSlope_Unwalkable, 0.0f));
		Slope->CanCharacterStepUpOn = ECB_No;
		Slope->SetGenerateOverlapEvents(false);
		Slope->SetCanEverAffectNavigation(false);
		return Slope;
	};
	SillAntiStandSlopeOuter = InitAntiStandSlope(TEXT("SillAntiStandSlopeOuter"), 1.0f);
	SillAntiStandSlopeInner = InitAntiStandSlope(TEXT("SillAntiStandSlopeInner"), -1.0f);

	// 窗框交互盒：无论开关窗、屋内屋外均可稳定命中 EI 交互射线（ECC_GameTraceChannel2），并标记禁止透过窗洞交互屋内床/家具
	InteractionBox = CreateDefaultSubobject<UBoxComponent>(TEXT("InteractionBox"));
	InteractionBox->SetupAttachment(SceneRoot);
	InteractionBox->SetRelativeLocation(FVector(0.0f, 0.0f, OpeningHeight * 0.5f));
	InteractionBox->SetBoxExtent(FVector(HalfOpeningWidth + 2.0f, 22.0f, OpeningHeight * 0.5f));
	InteractionBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	InteractionBox->SetCollisionResponseToAllChannels(ECR_Ignore);
	InteractionBox->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);
	InteractionBox->SetGenerateOverlapEvents(false);
	InteractionBox->SetCanEverAffectNavigation(false);
	InteractionBox->ComponentTags.AddUnique(NAME_SmartWindowEIThroughBarrierTag);

	WindowInteractable = CreateDefaultSubobject<UEI_InteractableComponent>(TEXT("WindowInteractable"));
	WindowInteractable->SetupAttachment(SceneRoot);
	WindowInteractable->SetRelativeLocation(FVector(0.0f, 0.0f, OpeningHeight * 0.5f));
	WindowInteractable->SetInteractionPriority(15);
	WindowInteractable->InteractableData.DisplayText = LOCTEXT("WindowPromptOpenDefault", "打开窗户");
	WindowInteractable->InteractableData.TooltipText = LOCTEXT("WindowTipOpenDefault", "推开窗扇（打开后可滚轮切换交互翻越）");
	WindowInteractable->InteractableData.InteractionType = EEI_InteractionType::EIT_Press;
	WindowInteractable->ActionTag = OakhavenTags::Action_Window;

	SmartObjectComponent = CreateDefaultSubobject<USmartObjectComponent>(TEXT("SmartObjectComponent"));
	SmartObjectComponent->SetupAttachment(SceneRoot);

	SmartObjectAffordance = CreateDefaultSubobject<UEGA_SmartObjectAffordanceComponent>(TEXT("SmartObjectAffordance"));
	SmartObjectAffordance->ObjectId = TEXT("SmartWindow");
	SmartObjectAffordance->DisplayName = LOCTEXT("WindowSOName", "窗户");
	SmartObjectAffordance->InteractableTag = OakhavenTags::Interactable_Window;
	SmartObjectAffordance->SupportedActions = { TEXT("open"), TEXT("close"), TEXT("vault"), TEXT("use") };
	SmartObjectAffordance->TargetPosture = EEGA_NPCPosture::Standing;
	SmartObjectAffordance->bRequireSmartObjectSlotClaim = false;
	SmartObjectAffordance->bAutoRegisterSmartObjectOnBeginPlay = true;
	SmartObjectAffordance->SlotApproachOffset = FVector(0.0f, -95.0f, -87.0f);
	SmartObjectAffordance->SlotApproachRotation = FRotator(0.0f, 90.0f, 0.0f);

	WindowInteractMontage = TSoftObjectPtr<UAnimMontage>(FSoftObjectPath(
		TEXT("/Game/0_Cooker/Animations/Montages/Interaction/AM_C_Interact_WindowSync.AM_C_Interact_WindowSync")));
}

void AC_SmartWindowActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AC_SmartWindowActor, HouseId);
	DOREPLIFETIME(AC_SmartWindowActor, Ownership);
	DOREPLIFETIME(AC_SmartWindowActor, OwnerResidentId);
	DOREPLIFETIME(AC_SmartWindowActor, bIsOpen);
}

void AC_SmartWindowActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	RefreshWindowGeometry();
	CurrentSwingDeg = bIsOpen ? OpenSwingAngle : 0.0f;
	if (IsValid(LeftShutterPivot)) LeftShutterPivot->SetRelativeRotation(FRotator(0.0f, CurrentSwingDeg, 0.0f));
	if (IsValid(RightShutterPivot)) RightShutterPivot->SetRelativeRotation(FRotator(0.0f, -CurrentSwingDeg, 0.0f));
	ApplyWindowCollisionAndTraversalState();
}

void AC_SmartWindowActor::BeginPlay()
{
	Super::BeginPlay();

	RefreshWindowGeometry();

	if (bSuppressOverlappingHouseMesh)
	{
		OakhavenSmartPropInternal::SuppressOverlappingHouseStaticMeshes(
			this,
			{ TEXT("SM_Window_01"), TEXT("SM_Window_02"), TEXT("SM_Window_03"), TEXT("SM_Window_04") },
			95.0f);
	}

	CurrentSwingDeg = bIsOpen ? OpenSwingAngle : 0.0f;
	if (IsValid(LeftShutterPivot)) LeftShutterPivot->SetRelativeRotation(FRotator(0.0f, CurrentSwingDeg, 0.0f));
	if (IsValid(RightShutterPivot)) RightShutterPivot->SetRelativeRotation(FRotator(0.0f, -CurrentSwingDeg, 0.0f));

	ApplyWindowCollisionAndTraversalState();

	if (IsValid(WindowInteractable))
	{
		WindowInteractable->SetInteractionPriority(15);
		WindowInteractable->OnInteract.RemoveDynamic(this, &AC_SmartWindowActor::HandleWindowInteracted);
		WindowInteractable->OnInteractWithTriggerNative.RemoveAll(this);
		WindowInteractable->OnInteractWithTriggerNative.AddWeakLambda(
			this,
			[this](
				UEI_InteractorComponent* Interactor,
				UEI_InteractableComponent* Interactable,
				bool bIsLocal,
				EEI_InteractionTriggerType TriggerType,
				FGameplayTag ActionOptionTag)
			{
				if (!HasAuthority() || !IsValid(Interactor)) return;
				if (TriggerType == EEI_InteractionTriggerType::EITT_TimedFail ||
					TriggerType == EEI_InteractionTriggerType::EITT_MashFail)
				{
					return;
				}

				if (ActionOptionTag == OakhavenTags::Action_WindowVault)
				{
					TryVaultWindowAuthoritative(Interactor->GetOwner());
					return;
				}

				BeginWindowInteractWithWalk(Interactor->GetOwner(), Interactor);
			});
		RefreshWindowPromptText();
	}

	if (HasAuthority())
	{
		SyncAffordanceState();
	}
}

void AC_SmartWindowActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ClearWindowSyncPrerequisite();
	bWindowCurveSyncActive = false;
	bWindowSyncObservedMontagePlaying = false;
	ActiveWindowSyncMontage.Reset();

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(WindowSuppressRestoreTimerHandle);
		World->GetTimerManager().ClearTimer(WindowContactTimerHandle);
	}
	if (HasAuthority()) OakhavenSmartPropInternal::SetInstigatorHeldVisualSuppressed(PendingWindowSuppressedActor.Get(), TEXT("SmartWindow"), false);
	PendingWindowSuppressedActor.Reset();
	if (IsValid(WindowInteractable))
	{
		WindowInteractable->OnInteract.RemoveDynamic(this, &AC_SmartWindowActor::HandleWindowInteracted);
		WindowInteractable->OnInteractWithTriggerNative.RemoveAll(this);
	}
	Super::EndPlay(EndPlayReason);
}

void AC_SmartWindowActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (bWindowCurveSyncActive)
	{
		WindowSyncElapsedSec += DeltaSeconds;
		float CurveAlpha = 0.0f;
		if (SampleWindowSyncCurveAlpha(CurveAlpha))
		{
			bWindowSyncObservedMontagePlaying = true;
			WindowSyncHighestAlpha = FMath::Max(WindowSyncHighestAlpha, FMath::Clamp(CurveAlpha, 0.0f, 1.0f));
			CurrentSwingDeg = FMath::Lerp(WindowSyncStartDeg, WindowSyncTargetDeg, WindowSyncHighestAlpha);
			if (IsValid(LeftShutterPivot)) LeftShutterPivot->SetRelativeRotation(FRotator(0.0f, CurrentSwingDeg, 0.0f));
			if (IsValid(RightShutterPivot)) RightShutterPivot->SetRelativeRotation(FRotator(0.0f, -CurrentSwingDeg, 0.0f));
			if (WindowSyncHighestAlpha >= 0.995f)
			{
				CurrentSwingDeg = WindowSyncTargetDeg;
				if (IsValid(LeftShutterPivot)) LeftShutterPivot->SetRelativeRotation(FRotator(0.0f, CurrentSwingDeg, 0.0f));
				if (IsValid(RightShutterPivot)) RightShutterPivot->SetRelativeRotation(FRotator(0.0f, -CurrentSwingDeg, 0.0f));
				bWindowCurveSyncActive = false;
				ClearWindowSyncPrerequisite();
				SetActorTickEnabled(false);
			}
			return;
		}

		if (!bWindowSyncObservedMontagePlaying && WindowSyncElapsedSec < 0.25f) return;

		bWindowCurveSyncActive = false;
		ClearWindowSyncPrerequisite();
	}

	const float TargetDeg = bIsOpen ? OpenSwingAngle : 0.0f;
	CurrentSwingDeg = FMath::FInterpConstantTo(CurrentSwingDeg, TargetDeg, DeltaSeconds, FMath::Max(45.0f, SwingSpeedDegPerSec));

	if (IsValid(LeftShutterPivot)) LeftShutterPivot->SetRelativeRotation(FRotator(0.0f, CurrentSwingDeg, 0.0f));
	if (IsValid(RightShutterPivot)) RightShutterPivot->SetRelativeRotation(FRotator(0.0f, -CurrentSwingDeg, 0.0f));

	if (FMath::IsNearlyEqual(CurrentSwingDeg, TargetDeg, 0.15f))
	{
		CurrentSwingDeg = TargetDeg;
		if (IsValid(LeftShutterPivot)) LeftShutterPivot->SetRelativeRotation(FRotator(0.0f, CurrentSwingDeg, 0.0f));
		if (IsValid(RightShutterPivot)) RightShutterPivot->SetRelativeRotation(FRotator(0.0f, -CurrentSwingDeg, 0.0f));
		SetActorTickEnabled(false);
	}
}

void AC_SmartWindowActor::GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const
{
	TagContainer.AddTag(OakhavenTags::Interactable_Window);
}

bool AC_SmartWindowActor::OccupyStation(AActor* WorkerActor)
{
	if (!IsValid(WorkerActor)) return false;
	CurrentOccupant = WorkerActor;
	return true;
}

void AC_SmartWindowActor::VacateStation(AActor* WorkerActor)
{
	if (!IsValid(WorkerActor) || CurrentOccupant.Get() == WorkerActor) CurrentOccupant.Reset();
}

bool AC_SmartWindowActor::BeginWorkPostureAtStation(AActor* WorkerActor)
{
	return OccupyStation(WorkerActor);
}

void AC_SmartWindowActor::EndWorkPostureAtStation(AActor* WorkerActor)
{
	VacateStation(WorkerActor);
}

FTransform AC_SmartWindowActor::GetStationWorkTransform() const
{
	const FVector LocalOffset = IsValid(SmartObjectAffordance) ? SmartObjectAffordance->SlotApproachOffset : FVector(0.0f, -95.0f, -87.0f);
	const FVector WorldPos = GetActorTransform().TransformPosition(LocalOffset);
	const FRotator FacingRot = (GetActorLocation() - WorldPos).Rotation();
	return FTransform(FRotator(0.0f, FacingRot.Yaw, 0.0f), WorldPos);
}

FName AC_SmartWindowActor::GetStationAnchorId() const
{
	if (IsValid(SmartObjectAffordance) && !SmartObjectAffordance->ObjectId.IsNone()) return SmartObjectAffordance->ObjectId;
	return HouseId.IsNone() ? FName(TEXT("SmartWindow")) : FName(*FString::Printf(TEXT("Window_%s"), *HouseId.ToString()));
}

FGameplayTag AC_SmartWindowActor::GetInteractablePortTag() const
{
	return OakhavenTags::Interactable_Window;
}

FName AC_SmartWindowActor::GetInteractablePortId() const
{
	return GetStationAnchorId();
}

FVector AC_SmartWindowActor::GetInteractionApproachLocation(const AActor* RequestingActor) const
{
	if (IsValid(RequestingActor))
	{
		const FVector LocalPos = GetActorTransform().InverseTransformPosition(RequestingActor->GetActorLocation());
		const float SideSign = (LocalPos.Y >= 0.0f) ? 1.0f : -1.0f;
		return GetActorTransform().TransformPosition(FVector(0.0f, SideSign * 95.0f, -87.0f));
	}
	return GetStationWorkTransform().GetLocation();
}

bool AC_SmartWindowActor::CanInteractWithPort(const AActor* RequestingActor, FName ItemOrParamId, FString& OutBlockedReason) const
{
	OutBlockedReason.Reset();
	return true;
}

bool AC_SmartWindowActor::ExecutePortInteraction(AActor* RequestingActor, FName ItemOrParamId, const FString& ExtraArgsJson, FString& OutFailureReason)
{
	if (!HasAuthority())
	{
		OutFailureReason = TEXT("NoAuthority");
		return false;
	}
	if (ItemOrParamId == TEXT("open"))
	{
		SetWindowOpenAuthoritative(true);
		return true;
	}
	if (ItemOrParamId == TEXT("close"))
	{
		SetWindowOpenAuthoritative(false);
		return true;
	}
	if (ItemOrParamId == TEXT("vault"))
	{
		if (!TryVaultWindowAuthoritative(RequestingActor))
		{
			OutFailureReason = bIsOpen ? TEXT("VaultLandingBlocked") : TEXT("WindowClosed");
			return false;
		}
		return true;
	}
	return ToggleWindowAuthoritative(RequestingActor);
}

bool AC_SmartWindowActor::TryVaultWindowAuthoritative(AActor* VaulterActor)
{
	if (!HasAuthority() || !bIsOpen || !IsValid(VaulterActor)) return false;

	UWorld* World = GetWorld();
	if (!IsValid(World)) return false;

	const UCapsuleComponent* VaulterCapsule = VaulterActor->FindComponentByClass<UCapsuleComponent>();
	const float CapRadius = IsValid(VaulterCapsule) ? VaulterCapsule->GetScaledCapsuleRadius() : 30.0f;
	const float CapHalfHeight = IsValid(VaulterCapsule) ? VaulterCapsule->GetScaledCapsuleHalfHeight() : 88.0f;

	const FTransform WindowTM = GetActorTransform();
	const FVector LocalPos = WindowTM.InverseTransformPosition(VaulterActor->GetActorLocation());
	const float SideSign = (LocalPos.Y >= 0.0f) ? 1.0f : -1.0f;
	const float ClampedLocalX = FMath::Clamp(LocalPos.X, -8.0f, 8.0f);
	const float HalfDepth = FMath::Clamp(SillTraversalDepth * 0.5f, 12.0f, 28.0f);

	const FVector FrontLedgeLocation = WindowTM.TransformPosition(FVector(ClampedLocalX, SideSign * HalfDepth, 0.0f));
	const FVector BackLedgeLocation = WindowTM.TransformPosition(FVector(ClampedLocalX, -SideSign * HalfDepth, 0.0f));
	const FVector FrontLedgeNormal = WindowTM.TransformVectorNoScale(FVector(0.0f, SideSign, 0.0f)).GetSafeNormal2D();
	const FVector BackLedgeNormal = -FrontLedgeNormal;
	if (FrontLedgeNormal.IsNearlyZero()) return false;

	// 1. 校验穿窗走廊无家具/隔墙硬遮挡（忽略窗体自身与发起者，允许穿过真实窗洞开口）
	FCollisionQueryParams CorridorParams(SCENE_QUERY_STAT(SmartWindow_InteractiveVaultCorridor), false, VaulterActor);
	CorridorParams.AddIgnoredActor(this);
	const float CorridorRadius = FMath::Max(16.0f, CapRadius * 0.72f);
	const float CorridorHalfHeight = FMath::Min(CapHalfHeight * 0.42f, 34.0f);
	const FVector CorridorStart = FrontLedgeLocation + FrontLedgeNormal * 12.0f + FVector(0.0f, 0.0f, CorridorHalfHeight + 8.0f);
	const FVector CorridorEnd = BackLedgeLocation + BackLedgeNormal * 18.0f + FVector(0.0f, 0.0f, CorridorHalfHeight + 8.0f);

	FHitResult CorridorHit;
	const bool bCorridorBlocked = World->SweepSingleByChannel(
		CorridorHit,
		CorridorStart,
		CorridorEnd,
		FQuat::Identity,
		ECC_Pawn,
		FCollisionShape::MakeCapsule(CorridorRadius, CorridorHalfHeight),
		CorridorParams);
	if (bCorridorBlocked)
	{
		OakhavenSmartPropInternal::SendInfoToast(VaulterActor, LOCTEXT("WindowVaultCorridorBlocked", "窗洞通道被遮挡，无法翻越"));
		return false;
	}

	// 2. 校验对侧落脚地面、全身站立空间与脱困方向（依次尝试距后窗沿 78cm / 96cm / 112cm）
	FCollisionQueryParams FloorTraceParams(SCENE_QUERY_STAT(SmartWindow_InteractiveVaultFloor), false, VaulterActor);
	FloorTraceParams.AddIgnoredActor(this);

	FCollisionQueryParams StandCheckParams(SCENE_QUERY_STAT(SmartWindow_InteractiveVaultStand), false, VaulterActor);
	const FCollisionShape StandCapsule = FCollisionShape::MakeCapsule(CapRadius + 1.5f, FMath::Max(12.0f, CapHalfHeight - 4.0f));
	const FCollisionShape EscapeCapsule = FCollisionShape::MakeCapsule(CapRadius, FMath::Max(12.0f, CapHalfHeight - 8.0f));

	const float CandidateLandingDists[3] = { 78.0f, 96.0f, 112.0f };
	FVector VerifiedBackFloor = FVector::ZeroVector;
	float VerifiedDropFromSill = 0.0f;
	bool bFoundClearLanding = false;

	for (float LandingDist : CandidateLandingDists)
	{
		const FVector LandingXY = BackLedgeLocation + BackLedgeNormal * LandingDist;
		const FVector FloorStart(LandingXY.X, LandingXY.Y, BackLedgeLocation.Z + 18.0f);
		const FVector FloorEnd(LandingXY.X, LandingXY.Y, BackLedgeLocation.Z - 260.0f);

		FHitResult FloorHit;
		if (!World->LineTraceSingleByChannel(FloorHit, FloorStart, FloorEnd, ECC_Pawn, FloorTraceParams)) continue;
		if (!FloorHit.bBlockingHit || FloorHit.ImpactNormal.Z < 0.7f) continue;

		const float DropFromSill = BackLedgeLocation.Z - FloorHit.ImpactPoint.Z;
		if (DropFromSill < 42.0f) continue;

		if (const AActor* FloorActor = FloorHit.GetActor(); IsValid(FloorActor) && FloorActor->IsA<APawn>()) continue;

		const FVector StandCenter(LandingXY.X, LandingXY.Y, FloorHit.ImpactPoint.Z + CapHalfHeight + 4.0f);
		if (World->OverlapBlockingTestByChannel(StandCenter, FQuat::Identity, ECC_Pawn, StandCapsule, StandCheckParams)) continue;

		const FVector DropStart(LandingXY.X, LandingXY.Y, BackLedgeLocation.Z + CorridorHalfHeight + 8.0f);
		const FVector DropEnd(LandingXY.X, LandingXY.Y, FloorHit.ImpactPoint.Z + CorridorHalfHeight + 4.0f);
		FHitResult DropHit;
		if (DropStart.Z > DropEnd.Z && World->SweepSingleByChannel(
			DropHit,
			DropStart,
			DropEnd,
			FQuat::Identity,
			ECC_Pawn,
			FCollisionShape::MakeCapsule(CorridorRadius, CorridorHalfHeight),
			CorridorParams))
		{
			continue;
		}

		bool bHasClearExit = false;
		const float TestAngles[5] = { 0.0f, 45.0f, -45.0f, 90.0f, -90.0f };
		for (float Deg : TestAngles)
		{
			const FVector ExitDir = BackLedgeNormal.RotateAngleAxis(Deg, FVector::UpVector);
			FHitResult ExitHit;
			if (!World->SweepSingleByChannel(ExitHit, StandCenter, StandCenter + ExitDir * 42.0f, FQuat::Identity, ECC_Pawn, EscapeCapsule, StandCheckParams))
			{
				bHasClearExit = true;
				break;
			}
		}
		if (!bHasClearExit) continue;

		VerifiedBackFloor = FloorHit.ImpactPoint;
		VerifiedDropFromSill = DropFromSill;
		bFoundClearLanding = true;
		break;
	}

	if (!bFoundClearLanding)
	{
		OakhavenSmartPropInternal::SendInfoToast(VaulterActor, LOCTEXT("WindowVaultLandingBlocked", "对侧落脚空间被遮挡，无法翻越"));
		return false;
	}

	// 3. GASP 角色：强制播放静止翻越蒙太奇（stand），走 GASP 原生 MotionWarping + Mover RootMotion + 全端多播同步
	if (AGASPCharacter* GaspChar = Cast<AGASPCharacter>(VaulterActor))
	{
		UGASPTraversalComponent* TraversalComp = GaspChar->GetTraversalComponent();
		if (!IsValid(TraversalComp) || TraversalComp->IsDoingTraversal()) return false;

		static const TCHAR* StandingHurdlePaths[] = {
			TEXT("/GASP/GASP/Characters/UE5_Mannequins/Animations/Traversal/Hurdle/AM_M_Neutral_Traversal_Hurdle_1_0_stand_F_V2_Lfoot.AM_M_Neutral_Traversal_Hurdle_1_0_stand_F_V2_Lfoot"),
			TEXT("/GASP/GASP/Characters/UE5_Mannequins/Animations/Traversal/Hurdle/AM_M_Relaxed_Traversal_Hurdle_1_0_stand_F_V2_Lfoot.AM_M_Relaxed_Traversal_Hurdle_1_0_stand_F_V2_Lfoot")
		};
		UAnimMontage* StandingHurdleMontage = nullptr;
		for (const TCHAR* Path : StandingHurdlePaths)
		{
			if (UAnimMontage* Loaded = LoadObject<UAnimMontage>(nullptr, Path))
			{
				StandingHurdleMontage = Loaded;
				break;
			}
		}
		if (!IsValid(StandingHurdleMontage)) return false;

		const float FeetZ = GaspChar->GetActorLocation().Z - CapHalfHeight;
		FTraversalCheckResult VaultResult;
		VaultResult.ActionType = LocomotionActionTags::Hurdle;
		VaultResult.bHasFrontLedge = true;
		VaultResult.FrontLedgeLocation = FrontLedgeLocation;
		VaultResult.FrontLedgeNormal = FrontLedgeNormal;
		VaultResult.bHasBackLedge = true;
		VaultResult.BackLedgeLocation = BackLedgeLocation;
		VaultResult.BackLedgeNormal = BackLedgeNormal;
		VaultResult.bHasBackFloor = true;
		VaultResult.BackFloorLocation = VerifiedBackFloor;
		VaultResult.ObstacleHeight = FMath::Clamp(FrontLedgeLocation.Z - FeetZ, 50.0f, 150.0f);
		VaultResult.ObstacleDepth = HalfDepth * 2.0f;
		VaultResult.BackLedgeHeight = VerifiedDropFromSill;
		VaultResult.HitComponent = WindowSillTraversalBox;
		VaultResult.ChosenMontage = StandingHurdleMontage;
		VaultResult.StartTime = 0.0f;
		VaultResult.PlayRate = 1.0f;

		TraversalComp->Multicast_Traversal(VaultResult);
		return true;
	}

	// 4. 非 GASP 角色（如 NPC/EGA 代理）安全落位至对侧验证通过的地面点
	const FVector TargetLoc(VerifiedBackFloor.X, VerifiedBackFloor.Y, VerifiedBackFloor.Z + CapHalfHeight + 2.0f);
	const FRotator TargetRot(0.0f, BackLedgeNormal.Rotation().Yaw, 0.0f);
	return VaulterActor->TeleportTo(TargetLoc, TargetRot, false, true);
}

UAnimMontage* AC_SmartWindowActor::ResolveEffectiveWindowMontage() const
{
	static const TCHAR* SyncWinPath = TEXT("/Game/0_Cooker/Animations/Montages/Interaction/AM_C_Interact_WindowSync.AM_C_Interact_WindowSync");
	static const TCHAR* LegacyWinPath = TEXT("/Game/0_Cooker/Animations/Montages/Interaction/AM_C_Interact_WindowOpen.AM_C_Interact_WindowOpen");

	if (WindowInteractMontage.ToSoftObjectPath().IsValid())
	{
		if (UAnimMontage* Loaded = WindowInteractMontage.LoadSynchronous())
		{
			if (Loaded->GetName() == TEXT("AM_C_Interact_WindowOpen"))
			{
				if (UAnimMontage* SyncLoaded = LoadObject<UAnimMontage>(nullptr, SyncWinPath)) return SyncLoaded;
			}
			return Loaded;
		}
	}
	if (UAnimMontage* SyncLoaded = LoadObject<UAnimMontage>(nullptr, SyncWinPath)) return SyncLoaded;
	return LoadObject<UAnimMontage>(nullptr, LegacyWinPath);
}

void AC_SmartWindowActor::ClearWindowSyncPrerequisite()
{
	if (USkeletalMeshComponent* PrevMesh = WindowSyncVisualMesh.Get(); IsValid(PrevMesh))
	{
		RemoveTickPrerequisiteComponent(PrevMesh);
	}
	WindowSyncVisualMesh.Reset();
}

bool AC_SmartWindowActor::SampleWindowSyncCurveAlpha(float& OutAlpha) const
{
	OutAlpha = 0.0f;
	USkeletalMeshComponent* VisualMesh = WindowSyncVisualMesh.Get();
	if (!IsValid(VisualMesh)) return false;
	UAnimInstance* AnimInst = VisualMesh->GetAnimInstance();
	if (!IsValid(AnimInst)) return false;

	UAnimMontage* SyncMtg = ActiveWindowSyncMontage.Get();
	const bool bPlayingTarget = IsValid(SyncMtg) ? AnimInst->Montage_IsPlaying(SyncMtg) : AnimInst->IsAnyMontagePlaying();
	if (!bPlayingTarget) return false;

	float Val = 0.0f;
	if (AnimInst->GetCurveValue(FName(TEXT("PropOpenAlpha")), Val))
	{
		OutAlpha = FMath::Clamp(Val, 0.0f, 1.0f);
		return true;
	}
	if (IsValid(SyncMtg))
	{
		const float Pos = AnimInst->Montage_GetPosition(SyncMtg);
		const float Len = FMath::Max(0.20f, SyncMtg->GetPlayLength());
		const float U = FMath::Clamp((Pos / Len - 0.08f) / 0.487f, 0.0f, 1.0f);
		OutAlpha = U * U * (3.0f - 2.0f * U);
		return true;
	}
	return false;
}

void AC_SmartWindowActor::Multicast_BeginWindowPropSync_Implementation(AActor* InstigatorActor, bool bTargetOpen)
{
	ClearWindowSyncPrerequisite();
	bWindowCurveSyncActive = false;
	bWindowSyncObservedMontagePlaying = false;
	WindowSyncElapsedSec = 0.0f;
	WindowSyncHighestAlpha = 0.0f;
	WindowSyncStartDeg = CurrentSwingDeg;
	WindowSyncTargetDeg = bTargetOpen ? OpenSwingAngle : 0.0f;
	ActiveWindowSyncMontage = ResolveEffectiveWindowMontage();

	if (GetNetMode() != NM_DedicatedServer && IsValid(InstigatorActor))
	{
		if (USkeletalMeshComponent* VisualMesh = UCB_InteractionMotionComponent::ResolveVisualMeshForActor(InstigatorActor))
		{
			WindowSyncVisualMesh = VisualMesh;
			AddTickPrerequisiteComponent(VisualMesh);
			bWindowCurveSyncActive = true;
		}
	}
	SetActorTickEnabled(true);
}

void AC_SmartWindowActor::ComputeWindowApproachTransform(const AActor* InstigatorActor, FVector& OutStandLoc, FRotator& OutFaceRot) const
{
	float SideSign = -1.0f;
	if (IsValid(InstigatorActor))
	{
		const FVector LocalPos = GetActorTransform().InverseTransformPosition(InstigatorActor->GetActorLocation());
		SideSign = (LocalPos.Y >= 0.0f) ? 1.0f : -1.0f;
	}

	// 实测真实闭合窗扇表面 Y（综合铰链偏置与 SM_Window_02 网格局部包围盒），避免过近导致开窗前手掌穿刺闭合窗板！
	const float PivotY = IsValid(LeftShutterPivot) ? LeftShutterPivot->GetRelativeLocation().Y : ShutterHingeOffsetY;
	float ClosedMinY = PivotY - 4.0f;
	float ClosedMaxY = PivotY + 4.0f;
	if (IsValid(LeftShutterMesh))
	{
		if (const UStaticMesh* ShutterSM = LeftShutterMesh->GetStaticMesh())
		{
			const FBox Box = ShutterSM->GetBoundingBox();
			const FVector MeshRel = LeftShutterMesh->GetRelativeLocation();
			const FVector MeshScale = LeftShutterMesh->GetRelativeScale3D().GetAbs();
			ClosedMinY = PivotY + MeshRel.Y + Box.Min.Y * MeshScale.Y;
			ClosedMaxY = PivotY + MeshRel.Y + Box.Max.Y * MeshScale.Y;
		}
	}

	const float ActorScaleY = FMath::Max(0.25f, FMath::Abs(GetActorScale3D().Y));
	const float SurfaceY = (SideSign < 0.0f) ? ClosedMinY : ClosedMaxY;
	const float WorldClearDist = (SideSign < 0.0f) ? 94.0f : 84.0f;
	float StandOffsetY = SurfaceY + SideSign * (WorldClearDist / ActorScaleY);
	if (SideSign < 0.0f) StandOffsetY = FMath::Min(StandOffsetY, -86.0f / ActorScaleY);
	OutStandLoc = GetActorTransform().TransformPosition(FVector(0.0f, StandOffsetY, -87.0f));
	const FVector FaceDir = GetActorTransform().TransformVectorNoScale(FVector(0.0f, -SideSign, 0.0f)).GetSafeNormal2D();
	OutFaceRot = FRotator(0.0f, FaceDir.IsNearlyZero() ? 90.0f : FaceDir.Rotation().Yaw, 0.0f);
}

void AC_SmartWindowActor::BeginWindowInteractWithWalk(AActor* InteractorActor, UEI_InteractorComponent* InteractorComp)
{
	if (!HasAuthority() || !IsValid(InteractorActor)) return;

	UCB_InteractionMotionComponent* MotionComp = UCB_InteractionMotionComponent::ResolveForActor(InteractorActor);
	if (!IsValid(MotionComp) || !IsValid(WindowInteractable))
	{
		ToggleWindowAuthoritative(InteractorActor);
		if (!bIsOpen && IsValid(InteractorComp)) InteractorComp->SetSelectedOptionIndex(0);
		return;
	}

	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(WindowContactTimerHandle);

	FVector StandLoc;
	FRotator FaceRot;
	ComputeWindowApproachTransform(InteractorActor, StandLoc, FaceRot);

	UAnimMontage* SyncWinMtg = ResolveEffectiveWindowMontage();
	const TSoftObjectPtr<UAnimMontage> SyncWinSoft(SyncWinMtg);
	const TSoftObjectPtr<UAnimMontage>& WatchSoft = SyncWinSoft.ToSoftObjectPath().IsValid() ? SyncWinSoft : WindowInteractMontage;

	FCB_InteractionWalkApproachParams WalkParams;
	WalkParams.TargetLocation = StandLoc;
	WalkParams.TargetRotation = FaceRot;
	WalkParams.TargetActor = this;
	WalkParams.WatchMontage = WatchSoft;
	WalkParams.ActionLockDuration = 1.55f;
	WalkParams.ArrivalPosToleranceCm = 6.0f;
	WalkParams.ArrivalYawToleranceDeg = 8.0f;
	WalkParams.MaxApproachSeconds = 3.2f;
	WalkParams.bAllowPlayerCancel = true;
	WalkParams.LockReason = TEXT("SmartWindow");

	TWeakObjectPtr<AActor> WeakInteractor(InteractorActor);
	TWeakObjectPtr<UEI_InteractorComponent> WeakInteractorComp(InteractorComp);
	MotionComp->BeginNaturalWalkAndLock(WalkParams, FCB_OnWalkApproachFinished::CreateWeakLambda(this, [this, WeakInteractor, WeakInteractorComp](bool bArrived)
	{
		if (!bArrived || !HasAuthority()) return;
		AActor* Actor = WeakInteractor.Get();
		if (!IsValid(Actor) || !IsValid(WindowInteractable)) return;

		UAnimMontage* SyncMtg = ResolveEffectiveWindowMontage();
		const TSoftObjectPtr<UAnimMontage> SyncSoft(SyncMtg);
		const TSoftObjectPtr<UAnimMontage>& PlaySoft = SyncSoft.ToSoftObjectPath().IsValid() ? SyncSoft : WindowInteractMontage;

		OakhavenSmartPropInternal::SetInstigatorHeldVisualSuppressed(PendingWindowSuppressedActor.Get(), TEXT("SmartWindow"), false);
		PendingWindowSuppressedActor = Actor;
		OakhavenSmartPropInternal::SetInstigatorHeldVisualSuppressed(Actor, TEXT("SmartWindow"), true);
		WindowInteractable->TriggerOneShotInteractionMontage(Actor, PlaySoft);

		if (UWorld* World = GetWorld())
		{
			const float SuppressDelay = OakhavenSmartPropInternal::ResolveSmartPropMontageSuppressDuration(PlaySoft, 1.8f);
			World->GetTimerManager().ClearTimer(WindowSuppressRestoreTimerHandle);
			World->GetTimerManager().SetTimer(WindowSuppressRestoreTimerHandle, FTimerDelegate::CreateWeakLambda(this, [this]()
			{
				OakhavenSmartPropInternal::SetInstigatorHeldVisualSuppressed(PendingWindowSuppressedActor.Get(), TEXT("SmartWindow"), false);
				PendingWindowSuppressedActor.Reset();
			}), SuppressDelay, false);
		}

		// 帧锁人+物同步：双扇窗页严格跟随角色双手触窗推拉曲线 PropOpenAlpha 实时旋转，彻底废除固定 0.30s Timer！
		const bool bTargetOpen = !bIsOpen;
		Multicast_BeginWindowPropSync(Actor, bTargetOpen);
		SetWindowOpenAuthoritative(bTargetOpen);
		if (!bIsOpen && IsValid(WeakInteractorComp.Get())) WeakInteractorComp->SetSelectedOptionIndex(0);
	}));
}

bool AC_SmartWindowActor::ToggleWindowAuthoritative(AActor* InteractorActor)
{
	if (!HasAuthority()) return false;
	SetWindowOpenAuthoritative(!bIsOpen);
	if (IsValid(WindowInteractable) && IsValid(InteractorActor))
	{
		OakhavenSmartPropInternal::SetInstigatorHeldVisualSuppressed(PendingWindowSuppressedActor.Get(), TEXT("SmartWindow"), false);
		PendingWindowSuppressedActor = InteractorActor;
		OakhavenSmartPropInternal::SetInstigatorHeldVisualSuppressed(InteractorActor, TEXT("SmartWindow"), true);
		WindowInteractable->TriggerOneShotInteractionMontage(InteractorActor, WindowInteractMontage);
		if (UWorld* World = GetWorld())
		{
			const float Delay = OakhavenSmartPropInternal::ResolveSmartPropMontageSuppressDuration(WindowInteractMontage, 1.3f);
			World->GetTimerManager().ClearTimer(WindowSuppressRestoreTimerHandle);
			World->GetTimerManager().SetTimer(WindowSuppressRestoreTimerHandle, FTimerDelegate::CreateWeakLambda(this, [this]()
			{
				OakhavenSmartPropInternal::SetInstigatorHeldVisualSuppressed(PendingWindowSuppressedActor.Get(), TEXT("SmartWindow"), false);
				PendingWindowSuppressedActor.Reset();
			}), Delay, false);
		}
	}
	return true;
}

void AC_SmartWindowActor::SetWindowOpenAuthoritative(bool bNewOpen)
{
	if (!HasAuthority()) return;
	if (bIsOpen == bNewOpen) return;

	bIsOpen = bNewOpen;
	ApplyWindowCollisionAndTraversalState();
	RefreshWindowPromptText();
	SyncAffordanceState();
	SetActorTickEnabled(true);
	ForceNetUpdate();
}

void AC_SmartWindowActor::ConfigureHouseWindow(FName InHouseId, EC_SmartPropOwnership InOwnership, FName InOwnerResidentId, bool bInitialOpen)
{
	HouseId = InHouseId;
	Ownership = InOwnership;
	OwnerResidentId = InOwnerResidentId;
	bIsOpen = bInitialOpen;
	CurrentSwingDeg = bIsOpen ? OpenSwingAngle : 0.0f;

	if (IsValid(LeftShutterPivot)) LeftShutterPivot->SetRelativeRotation(FRotator(0.0f, CurrentSwingDeg, 0.0f));
	if (IsValid(RightShutterPivot)) RightShutterPivot->SetRelativeRotation(FRotator(0.0f, -CurrentSwingDeg, 0.0f));

	if (IsValid(SmartObjectAffordance))
	{
		SmartObjectAffordance->ObjectId = FName(*FString::Printf(TEXT("Window_%s"), *InHouseId.ToString()));
		SmartObjectAffordance->DisplayName = FText::Format(LOCTEXT("HouseWindowSO", "{0} 窗户"), FText::FromName(InHouseId));
	}

	RefreshWindowGeometry();
	ApplyWindowCollisionAndTraversalState();
	RefreshWindowPromptText();
}

void AC_SmartWindowActor::OnRep_IsOpen()
{
	ApplyWindowCollisionAndTraversalState();
	RefreshWindowPromptText();
	SetActorTickEnabled(true);
}

void AC_SmartWindowActor::HandleWindowInteracted(UEI_InteractorComponent* Interactor, UEI_InteractableComponent* Interactable, bool bIsLocal)
{
	if (!HasAuthority() || !IsValid(Interactor)) return;
	BeginWindowInteractWithWalk(Interactor->GetOwner(), Interactor);
}

void AC_SmartWindowActor::RefreshWindowGeometry()
{
	if (IsValid(LeftShutterPivot)) LeftShutterPivot->SetRelativeLocation(FVector(-HalfOpeningWidth, ShutterHingeOffsetY, 0.0f));
	if (IsValid(RightShutterPivot)) RightShutterPivot->SetRelativeLocation(FVector(HalfOpeningWidth, ShutterHingeOffsetY, 0.0f));

	if (IsValid(WindowSillTraversalBox))
	{
		const float BoxHalfWidth = FMath::Max(20.0f, HalfOpeningWidth - 2.0f);
		const float BoxHalfDepth = FMath::Clamp(SillTraversalDepth * 0.5f, 12.0f, 28.0f);
		WindowSillTraversalBox->SetRelativeLocation(FVector(0.0f, 0.0f, -45.0f));
		WindowSillTraversalBox->SetBoxExtent(FVector(BoxHalfWidth, BoxHalfDepth, 45.0f));
	}

	if (IsValid(SillAntiStandSlopeOuter))
	{
		SillAntiStandSlopeOuter->SetRelativeLocation(FVector(0.0f, 11.0f, 5.0f));
		SillAntiStandSlopeOuter->SetBoxExtent(FVector(HalfOpeningWidth + 2.0f, 17.0f, 3.0f));
	}
	if (IsValid(SillAntiStandSlopeInner))
	{
		SillAntiStandSlopeInner->SetRelativeLocation(FVector(0.0f, -11.0f, 5.0f));
		SillAntiStandSlopeInner->SetBoxExtent(FVector(HalfOpeningWidth + 2.0f, 17.0f, 3.0f));
	}

	if (IsValid(InteractionBox))
	{
		InteractionBox->SetRelativeLocation(FVector(0.0f, 0.0f, OpeningHeight * 0.5f));
		InteractionBox->SetBoxExtent(FVector(HalfOpeningWidth + 2.0f, 22.0f, OpeningHeight * 0.5f));
		InteractionBox->ComponentTags.AddUnique(NAME_SmartWindowEIThroughBarrierTag);
	}

	if (IsValid(WindowInteractable))
	{
		WindowInteractable->SetRelativeLocation(FVector(0.0f, 0.0f, OpeningHeight * 0.5f));
	}
}

void AC_SmartWindowActor::ApplyWindowCollisionAndTraversalState()
{
	// 交互式翻窗模式：始终禁用空格/跑动 GASP 自动翻越探测（保留 GASP_WindowTraversal 标签供交互翻窗识别墙体忽略）
	if (IsValid(WindowSillTraversalBox))
	{
		WindowSillTraversalBox->ComponentTags.AddUnique(NAME_SmartWindowGASPTraversalTag);
		WindowSillTraversalBox->ComponentTags.AddUnique(NAME_SmartWindowGASPBannedTag);
		WindowSillTraversalBox->SetCollisionResponseToChannel(ECC_GameTraceChannel1, ECR_Ignore);
	}

	auto ConfigureShutterCollision = [this](UStaticMeshComponent* ShutterMesh)
	{
		if (!IsValid(ShutterMesh)) return;
		if (bIsOpen)
		{
			// 开窗时仅保留 EI 交互命中，彻底忽略 Pawn 与 Visibility，防止敞开窗扇边缘干扰 GASP 翻窗净空检测
			ShutterMesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
			ShutterMesh->SetCollisionResponseToAllChannels(ECR_Ignore);
			ShutterMesh->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);
		}
		else
		{
			// 关窗时实体阻挡，彻底封死窗洞防止穿透或误翻越
			ShutterMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			ShutterMesh->SetCollisionProfileName(TEXT("BlockAllDynamic"));
			ShutterMesh->SetCollisionResponseToChannel(ECC_GameTraceChannel1, ECR_Ignore);
			ShutterMesh->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);
		}
	};

	ConfigureShutterCollision(LeftShutterMesh);
	ConfigureShutterCollision(RightShutterMesh);
}

void AC_SmartWindowActor::RefreshWindowPromptText()
{
	if (!IsValid(WindowInteractable)) return;

	FEI_InteractableData UpdatedData = WindowInteractable->GetInteractableData();
	UpdatedData.InteractionType = EEI_InteractionType::EIT_Press;
	UpdatedData.InteractionOptions.Reset();

	if (bIsOpen)
	{
		UpdatedData.DisplayText = LOCTEXT("WindowPromptClose", "关闭窗户");
		UpdatedData.TooltipText = LOCTEXT("WindowTipClose", "滚轮切换：关闭窗户 / 翻越窗户");

		FEI_InteractionOption VaultOption;
		VaultOption.OptionTag = OakhavenTags::Action_WindowVault;
		VaultOption.DisplayText = LOCTEXT("WindowPromptVault", "翻越窗户");
		VaultOption.InteractionType = EEI_InteractionType::EIT_Press;
		UpdatedData.InteractionOptions.Add(VaultOption);
	}
	else
	{
		UpdatedData.DisplayText = LOCTEXT("WindowPromptOpen", "打开窗户");
		UpdatedData.TooltipText = LOCTEXT("WindowTipOpen", "推开窗扇（打开后可滚轮切换交互翻越）");
		WindowInteractable->SetActiveInteractionOptionTag(FGameplayTag());
	}

	if (HasAuthority())
	{
		WindowInteractable->SetInteractableData(UpdatedData);
	}
	else
	{
		WindowInteractable->InteractableData = UpdatedData;
		WindowInteractable->RefreshInteractableData();
	}
}

void AC_SmartWindowActor::SyncAffordanceState()
{
	if (!HasAuthority() || !IsValid(SmartObjectAffordance)) return;
	SmartObjectAffordance->SetOpenAuthoritative(bIsOpen);
}

#undef LOCTEXT_NAMESPACE
