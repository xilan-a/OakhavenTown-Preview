// Copyright Cooker Project. All Rights Reserved.

#include "Actors/EGA_TavernSandboxActors.h"

#include "AI/EGA_NPCAIController.h"
#include "AI/EGA_SmartObjectSkillData.h"
#include "Animation/EGA_NPCAnimInstance.h"
#include "Animation/Skeleton.h"
#include "Components/CapsuleComponent.h"
#include "Components/EGA_AgentComponent.h"
#include "Components/EGA_SensoryTranscriberComponent.h"
#include "Components/EGA_SmartObjectAffordanceComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Data/EGA_CharacterCardDataAsset.h"
#include "Data/EGA_SkillDataAsset.h"
#include "Engine/AssetManager.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "HAL/PlatformTime.h"
#include "Misc/PackageName.h"
#include "NavAreas/NavArea_Default.h"
#include "NavAreas/NavArea_Null.h"
#include "NavModifierComponent.h"
#include "NavigationSystem.h"
#include "Net/UnrealNetwork.h"
#include "Perception/AIPerceptionStimuliSourceComponent.h"
#include "Perception/AISense_Sight.h"
#include "SmartObjectComponent.h"
#include "StateTree.h"
#include "Subsystems/EGA_HarnessWorldSubsystem.h"
#include "TimerManager.h"
#include "Types/EGA_Tags.h"
#include "UObject/ConstructorHelpers.h"
#include "Utils/EGA_LevelVisualUtils.h"

namespace EGA_SandboxActorsInternal
{
	static FSoftObjectPath ResolveAvailableSkeletalMeshPath(const TSoftObjectPtr<USkeletalMesh>& PreferredMesh)
	{
		if (!PreferredMesh.IsNull())
		{
			const FSoftObjectPath PreferredPath = PreferredMesh.ToSoftObjectPath();
			if (FPackageName::DoesPackageExist(PreferredPath.GetLongPackageName())) return PreferredPath;
		}

		static const TCHAR* CandidateMannyPaths[] =
		{
			TEXT("/GASP/GASP/Characters/UE5_Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple"),
			TEXT("/GASP/GASP/Characters/UE5_Mannequins/Meshes/SKM_Manny.SKM_Manny"),
			TEXT("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple")
		};

		for (const TCHAR* CandidateStr : CandidateMannyPaths)
		{
			const FSoftObjectPath CandidatePath(CandidateStr);
			if (FPackageName::DoesPackageExist(CandidatePath.GetLongPackageName())) return CandidatePath;
		}
		return FSoftObjectPath();
	}

	static FSoftObjectPath ResolveAvailableStateTreePath(const TSoftObjectPtr<UStateTree>& PreferredTree)
	{
		if (!PreferredTree.IsNull())
		{
			const FSoftObjectPath TreePath = PreferredTree.ToSoftObjectPath();
			if (FPackageName::DoesPackageExist(TreePath.GetLongPackageName())) return TreePath;
		}

		const FSoftObjectPath DefaultPath(TEXT("/EmbodiedGameAgent/AI/ST_EGA_NPCMaster.ST_EGA_NPCMaster"));
		return FPackageName::DoesPackageExist(DefaultPath.GetLongPackageName()) ? DefaultPath : FSoftObjectPath();
	}
}

// ================================================================================================
// Subobject Port Bridges
// ================================================================================================

FGameplayTag UEGA_InteractableDoorPortBridgeComponent::GetInteractablePortTag() const
{
	return EGA_Tags::Interactable_CellarDoor;
}

FName UEGA_InteractableDoorPortBridgeComponent::GetInteractablePortId() const
{
	const AEGA_SandboxLockableCellarDoor* Door = Cast<AEGA_SandboxLockableCellarDoor>(GetOwner());
	return IsValid(Door) ? Door->DoorPortId : FName(TEXT("CellarDoor"));
}

FVector UEGA_InteractableDoorPortBridgeComponent::GetInteractionApproachLocation(const AActor* RequestingActor) const
{
	const AEGA_SandboxLockableCellarDoor* Door = Cast<AEGA_SandboxLockableCellarDoor>(GetOwner());
	return IsValid(Door) ? Door->ComputeDoorApproachLocation(RequestingActor) : FVector::ZeroVector;
}

bool UEGA_InteractableDoorPortBridgeComponent::CanInteractWithPort(
	const AActor* /*RequestingActor*/,
	FName /*ItemOrParamId*/,
	FString& OutBlockedReason) const
{
	const AEGA_SandboxLockableCellarDoor* Door = Cast<AEGA_SandboxLockableCellarDoor>(GetOwner());
	if (!IsValid(Door))
	{
		OutBlockedReason = TEXT("Missing_Interactable_Door");
		return false;
	}
	if (Door->IsCellarLocked())
	{
		OutBlockedReason = Door->LockedFailureReason.IsEmpty() ? TEXT("Cellar_Door_Locked") : Door->LockedFailureReason;
		return false;
	}
	OutBlockedReason.Reset();
	return true;
}

bool UEGA_InteractableDoorPortBridgeComponent::ExecutePortInteraction(
	AActor* RequestingActor,
	FName ItemOrParamId,
	const FString& /*ExtraArgsJson*/,
	FString& OutFailureReason)
{
	AEGA_SandboxLockableCellarDoor* Door = Cast<AEGA_SandboxLockableCellarDoor>(GetOwner());
	if (!IsValid(Door))
	{
		OutFailureReason = TEXT("Missing_Interactable_Door");
		return false;
	}
	return Door->HandleDoorTraversalForPort(RequestingActor, ItemOrParamId, OutFailureReason);
}

bool UEGA_SmartObjectStationPortBridgeComponent::OccupyStation(AActor* WorkerActor)
{
	AEGA_SandboxSmartObjectStation* Station = Cast<AEGA_SandboxSmartObjectStation>(GetOwner());
	return IsValid(Station) && Station->OccupyStation(WorkerActor);
}

void UEGA_SmartObjectStationPortBridgeComponent::VacateStation(AActor* WorkerActor)
{
	if (AEGA_SandboxSmartObjectStation* Station = Cast<AEGA_SandboxSmartObjectStation>(GetOwner()))
	{
		Station->VacateStation(WorkerActor);
	}
}

bool UEGA_SmartObjectStationPortBridgeComponent::BeginWorkPostureAtStation(AActor* WorkerActor)
{
	AEGA_SandboxSmartObjectStation* Station = Cast<AEGA_SandboxSmartObjectStation>(GetOwner());
	return IsValid(Station) && Station->BeginWorkPosture(WorkerActor);
}

void UEGA_SmartObjectStationPortBridgeComponent::EndWorkPostureAtStation(AActor* WorkerActor)
{
	if (AEGA_SandboxSmartObjectStation* Station = Cast<AEGA_SandboxSmartObjectStation>(GetOwner()))
	{
		Station->EndWorkPosture(WorkerActor);
	}
}

bool UEGA_SmartObjectStationPortBridgeComponent::IsStationOccupied() const
{
	const AEGA_SandboxSmartObjectStation* Station = Cast<AEGA_SandboxSmartObjectStation>(GetOwner());
	return IsValid(Station) && Station->IsOccupied();
}

AActor* UEGA_SmartObjectStationPortBridgeComponent::GetStationOccupantActor() const
{
	const AEGA_SandboxSmartObjectStation* Station = Cast<AEGA_SandboxSmartObjectStation>(GetOwner());
	return IsValid(Station) ? Station->GetCurrentOccupant() : nullptr;
}

FGameplayTag UEGA_SmartObjectStationPortBridgeComponent::GetStationSkillTag() const
{
	const AEGA_SandboxSmartObjectStation* Station = Cast<AEGA_SandboxSmartObjectStation>(GetOwner());
	return IsValid(Station) ? Station->ResolvePrimarySkillTag() : FGameplayTag();
}

FTransform UEGA_SmartObjectStationPortBridgeComponent::GetStationWorkTransform() const
{
	const AEGA_SandboxSmartObjectStation* Station = Cast<AEGA_SandboxSmartObjectStation>(GetOwner());
	return IsValid(Station) ? Station->GetStationWorkTransform() : FTransform::Identity;
}

FName UEGA_SmartObjectStationPortBridgeComponent::GetStationAnchorId() const
{
	const AEGA_SandboxSmartObjectStation* Station = Cast<AEGA_SandboxSmartObjectStation>(GetOwner());
	return IsValid(Station) ? Station->StationAnchorId : NAME_None;
}

// ================================================================================================
// AEGA_TavernNPCCharacter
// ================================================================================================

AEGA_TavernNPCCharacter::AEGA_TavernNPCCharacter()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	bUseControllerRotationYaw = false;

	AIControllerClass = AEGA_NPCAIController::StaticClass();
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;

	DefaultStateTreeAsset = TSoftObjectPtr<UStateTree>(
		FSoftObjectPath(TEXT("/EmbodiedGameAgent/AI/ST_EGA_NPCMaster.ST_EGA_NPCMaster")));
	CharacterSkeletalMesh = TSoftObjectPtr<USkeletalMesh>(
		FSoftObjectPath(TEXT("/GASP/GASP/Characters/UE5_Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple")));

	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		// Avoid enabling bOrientRotationToMovement alongside bUseControllerDesiredRotation:
		// PhysicsRotation checks bOrientRotationToMovement first, which blocks smooth SetFocus turns while stationary.
		MoveComp->bOrientRotationToMovement = false;
		MoveComp->bUseControllerDesiredRotation = true;
		MoveComp->RotationRate = FRotator(0.0f, 360.0f, 0.0f);
		MoveComp->MaxWalkSpeed = 320.0f;
		MoveComp->GetNavAgentPropertiesRef().bCanWalk = true;
	}

	if (USkeletalMeshComponent* SkelMesh = GetMesh())
	{
		SkelMesh->SetRelativeLocation(FVector(0.0f, 0.0f, -88.0f));
		SkelMesh->SetRelativeRotation(FRotator(0.0f, -90.0f, 0.0f));
		SkelMesh->SetAnimInstanceClass(UEGA_NPCAnimInstance::StaticClass());
	}

	AgentComponent = CreateDefaultSubobject<UEGA_AgentComponent>(TEXT("AgentComponent"));
	SensoryTranscriberComponent = CreateDefaultSubobject<UEGA_SensoryTranscriberComponent>(TEXT("SensoryTranscriberComponent"));
	PerceptionStimuliSource = CreateDefaultSubobject<UAIPerceptionStimuliSourceComponent>(TEXT("PerceptionStimuliSource"));

	if (AgentComponent)
	{
		AgentComponent->CurrentLocationTag = EGA_Tags::Location_Tavern;
		AgentComponent->SetDefaultStateTreeAsset(DefaultStateTreeAsset);
	}
	if (SensoryTranscriberComponent) SensoryTranscriberComponent->DefaultLocationTag = EGA_Tags::Location_Tavern;

	USceneComponent* AttachParent = GetRootComponent();

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereFinder(TEXT("/Engine/BasicShapes/Sphere.Sphere"));

	TorsoMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("TorsoMesh"));
	TorsoMesh->SetupAttachment(AttachParent);
	TorsoMesh->SetRelativeLocation(FVector(0.0f, 0.0f, -20.0f));
	TorsoMesh->SetRelativeScale3D(FVector(0.56f, 0.42f, 0.92f));
	TorsoMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (CylinderFinder.Succeeded()) TorsoMesh->SetStaticMesh(CylinderFinder.Object);

	HeadMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("HeadMesh"));
	HeadMesh->SetupAttachment(AttachParent);
	HeadMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 48.0f));
	HeadMesh->SetRelativeScale3D(FVector(0.40f, 0.40f, 0.40f));
	HeadMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (SphereFinder.Succeeded()) HeadMesh->SetStaticMesh(SphereFinder.Object);

	GestureArmMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("GestureArmMesh"));
	GestureArmMesh->SetupAttachment(AttachParent);
	GestureArmMesh->SetRelativeLocation(FVector(18.0f, 26.0f, 2.0f));
	GestureArmMesh->SetRelativeRotation(FRotator(-25.0f, 0.0f, -18.0f));
	GestureArmMesh->SetRelativeScale3D(FVector(0.16f, 0.16f, 0.54f));
	GestureArmMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (CylinderFinder.Succeeded()) GestureArmMesh->SetStaticMesh(CylinderFinder.Object);

	StatusHaloMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("StatusHaloMesh"));
	StatusHaloMesh->SetupAttachment(AttachParent);
	StatusHaloMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 84.0f));
	StatusHaloMesh->SetRelativeScale3D(FVector(0.62f, 0.62f, 0.045f));
	StatusHaloMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (CylinderFinder.Succeeded()) StatusHaloMesh->SetStaticMesh(CylinderFinder.Object);

	OverheadTitleText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("OverheadTitleText"));
	OverheadTitleText->SetupAttachment(AttachParent);
	OverheadTitleText->SetRelativeLocation(FVector(0.0f, 0.0f, 114.0f));
	OverheadTitleText->SetWorldSize(24.0f);
	OverheadTitleText->SetTextRenderColor(FColor(255, 240, 175));
	OverheadTitleText->SetHorizontalAlignment(EHorizTextAligment::EHTA_Center);
	OverheadTitleText->SetVerticalAlignment(EVerticalTextAligment::EVRTA_TextCenter);
	OverheadTitleText->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

void AEGA_TavernNPCCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AEGA_TavernNPCCharacter, RoleTitleText);
	DOREPLIFETIME(AEGA_TavernNPCCharacter, BaseRoleTintColor);
}

void AEGA_TavernNPCCharacter::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	EnsureAgentDelegatesBound();
	if (IsValid(AgentComponent) && !DefaultStateTreeAsset.IsNull() && AgentComponent->DefaultStateTreeAsset.IsNull())
	{
		AgentComponent->SetDefaultStateTreeAsset(DefaultStateTreeAsset);
	}
	RefreshEmbodimentVisuals();
}

void AEGA_TavernNPCCharacter::EnsureAgentDelegatesBound()
{
	if (HasAnyFlags(RF_ClassDefaultObject) || !IsValid(AgentComponent)) return;

	if (!EmbodimentUpdatedHandle.IsValid())
	{
		EmbodimentUpdatedHandle = AgentComponent->OnEmbodimentUpdated.AddUObject(
			this,
			&AEGA_TavernNPCCharacter::HandleEmbodimentUpdated);
	}
	if (!SpeechSentenceHandle.IsValid())
	{
		SpeechSentenceHandle = AgentComponent->OnSpeechSentenceReceived.AddUObject(
			this,
			&AEGA_TavernNPCCharacter::HandleSpeechSentenceReceived);
	}
	if (!PostureUpdatedHandle.IsValid())
	{
		PostureUpdatedHandle = AgentComponent->OnPostureUpdated.AddUObject(
			this,
			&AEGA_TavernNPCCharacter::HandlePostureUpdated);
	}
}

void AEGA_TavernNPCCharacter::BeginPlay()
{
	Super::BeginPlay();

	EnsureAgentDelegatesBound();
	if (IsValid(AgentComponent))
	{
		ActiveVisualEmotion = AgentComponent->ReplicatedEmbodiment.FaceEmotion;
		ActiveMicroLeak = AgentComponent->ReplicatedEmbodiment.LeakEmotion;
		ActiveVisualGesture = AgentComponent->ReplicatedEmbodiment.Gesture;
	}

	if (IsValid(PerceptionStimuliSource))
	{
		PerceptionStimuliSource->RegisterForSense(UAISense_Sight::StaticClass());
	}

	RequestLoadAndApplySkeletalMesh();
	EnsureDefaultStateTreeLoadedAndBound();
	RefreshEmbodimentVisuals();

	const UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_Client || !HasAuthority()) return;

	SyncSpatialStateToHarness(false);
}

void AEGA_TavernNPCCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (StateTreeLoadHandle.IsValid())
	{
		StateTreeLoadHandle->CancelHandle();
		StateTreeLoadHandle.Reset();
	}
	if (SkeletalMeshLoadHandle.IsValid())
	{
		SkeletalMeshLoadHandle->CancelHandle();
		SkeletalMeshLoadHandle.Reset();
	}

	UWorld* World = GetWorld();
	if (World)
	{
		World->GetTimerManager().ClearTimer(MicroLeakTimerHandle);
		World->GetTimerManager().ClearTimer(OverheadBarkExpireTimerHandle);
	}

	if (IsValid(AgentComponent))
	{
		if (EmbodimentUpdatedHandle.IsValid())
		{
			AgentComponent->OnEmbodimentUpdated.Remove(EmbodimentUpdatedHandle);
			EmbodimentUpdatedHandle.Reset();
		}
		if (PostureUpdatedHandle.IsValid())
		{
			AgentComponent->OnPostureUpdated.Remove(PostureUpdatedHandle);
			PostureUpdatedHandle.Reset();
		}
		if (SpeechSentenceHandle.IsValid())
		{
			AgentComponent->OnSpeechSentenceReceived.Remove(SpeechSentenceHandle);
			SpeechSentenceHandle.Reset();
		}
	}

	if (World && World->GetNetMode() != NM_Client && HasAuthority() && IsValid(AgentComponent))
	{
		if (UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(World))
		{
			const FName ResolvedId = AgentComponent->ResolveEffectiveNPCId();
			if (!ResolvedId.IsNone()) Harness->UnregisterNPC(ResolvedId);
		}
	}

	Super::EndPlay(EndPlayReason);
}

void AEGA_TavernNPCCharacter::GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const
{
	if (!IsValid(AgentComponent)) return;
	if (AgentComponent->CurrentLocationTag.IsValid()) TagContainer.AddTag(AgentComponent->CurrentLocationTag);
	TagContainer.AppendTags(AgentComponent->ActiveStateTags);
}

bool AEGA_TavernNPCCharacter::HasActiveStateTree() const
{
	return IsValid(AgentComponent) && AgentComponent->HasActiveStateTree();
}

void AEGA_TavernNPCCharacter::EnsureDefaultStateTreeLoadedAndBound()
{
	if (IsValid(AgentComponent) && !DefaultStateTreeAsset.IsNull() && AgentComponent->DefaultStateTreeAsset.IsNull())
	{
		AgentComponent->SetDefaultStateTreeAsset(DefaultStateTreeAsset);
	}

	const TSoftObjectPtr<UStateTree> EffectiveTree = IsValid(AgentComponent)
		? AgentComponent->ResolveDefaultStateTreeAsset()
		: DefaultStateTreeAsset;
	const FSoftObjectPath TreePath = EGA_SandboxActorsInternal::ResolveAvailableStateTreePath(EffectiveTree);
	if (!TreePath.IsValid()) return;

	if (UObject* ResolvedObj = TreePath.ResolveObject(); Cast<UStateTree>(ResolvedObj))
	{
		if (HasAuthority())
		{
			if (AEGA_NPCAIController* NPCCtrl = Cast<AEGA_NPCAIController>(GetController()); IsValid(NPCCtrl) && !NPCCtrl->IsStateTreeRunning())
			{
				NPCCtrl->StartOrResumeStateTree();
			}
		}
		return;
	}

	if (!UAssetManager::IsInitialized()) return;

	TWeakObjectPtr<AEGA_TavernNPCCharacter> WeakSelf(this);
	StateTreeLoadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(
		TreePath,
		FStreamableDelegate::CreateLambda([WeakSelf, TreePath]()
		{
			AEGA_TavernNPCCharacter* Self = WeakSelf.Get();
			if (!IsValid(Self)) return;

			if (UStateTree* LoadedTree = Cast<UStateTree>(TreePath.ResolveObject()))
			{
				if (IsValid(Self->AgentComponent) && Self->AgentComponent->DefaultStateTreeAsset.IsNull())
				{
					Self->AgentComponent->SetDefaultStateTreeAsset(LoadedTree);
				}
				if (Self->HasAuthority())
				{
					if (AEGA_NPCAIController* NPCCtrl = Cast<AEGA_NPCAIController>(Self->GetController()); IsValid(NPCCtrl) && !NPCCtrl->IsStateTreeRunning())
					{
						NPCCtrl->StartOrResumeStateTree();
					}
				}
			}
		}));
}

void AEGA_TavernNPCCharacter::ApplyCognitiveLODSettings(EEGA_CognitiveLOD NewLOD, bool bEnableFacialCurves)
{
	bFacialCurvesEnabled = bEnableFacialCurves;

	if (IsValid(AgentComponent)) AgentComponent->CognitiveLOD = NewLOD;

	if (HasAuthority())
	{
		if (AEGA_NPCAIController* NPCCtrl = Cast<AEGA_NPCAIController>(GetController()))
		{
			float TickInterval = 0.0f;
			switch (NewLOD)
			{
			case EEGA_CognitiveLOD::LOD1_DirectorBystander:
				TickInterval = 0.15f;
				break;
			case EEGA_CognitiveLOD::LOD2_SymbolicBackground:
				TickInterval = 0.75f;
				break;
			case EEGA_CognitiveLOD::LOD0_HeroFocus:
			default:
				TickInterval = 0.0f;
				break;
			}
			if (NewLOD != EEGA_CognitiveLOD::LOD3_MassCrowd && NewLOD != EEGA_CognitiveLOD::LOD_SleepIdleQueue)
			{
				NPCCtrl->SetStateTreeTickInterval(TickInterval);
			}
		}
	}

	if (USkeletalMeshComponent* SkelMesh = GetMesh())
	{
		const bool bIsLOD2OrHigher = (NewLOD == EEGA_CognitiveLOD::LOD2_SymbolicBackground
			|| NewLOD == EEGA_CognitiveLOD::LOD3_MassCrowd
			|| NewLOD == EEGA_CognitiveLOD::LOD_SleepIdleQueue);
		SkelMesh->SetComponentTickInterval(NewLOD == EEGA_CognitiveLOD::LOD2_SymbolicBackground ? 0.10f : 0.0f);
		SkelMesh->bDisableClothSimulation = bIsLOD2OrHigher;
	}
}

void AEGA_TavernNPCCharacter::RequestLoadAndApplySkeletalMesh()
{
	USkeletalMeshComponent* SkelMesh = GetMesh();
	if (!IsValid(SkelMesh)) return;

	if (SkelMesh->GetSkeletalMeshAsset())
	{
		ApplyLoadedSkeletalMesh(SkelMesh->GetSkeletalMeshAsset());
		return;
	}

	const FSoftObjectPath MeshPath = EGA_SandboxActorsInternal::ResolveAvailableSkeletalMeshPath(CharacterSkeletalMesh);
	if (!MeshPath.IsValid()) return;

	if (USkeletalMesh* AlreadyLoaded = Cast<USkeletalMesh>(MeshPath.ResolveObject()))
	{
		ApplyLoadedSkeletalMesh(AlreadyLoaded);
		return;
	}

	if (!UAssetManager::IsInitialized())
	{
		if (USkeletalMesh* LoadedNow = Cast<USkeletalMesh>(MeshPath.TryLoad()))
		{
			ApplyLoadedSkeletalMesh(LoadedNow);
		}
		return;
	}

	TWeakObjectPtr<AEGA_TavernNPCCharacter> WeakSelf(this);
	SkeletalMeshLoadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(
		MeshPath,
		FStreamableDelegate::CreateLambda([WeakSelf, MeshPath]()
		{
			AEGA_TavernNPCCharacter* Self = WeakSelf.Get();
			if (!IsValid(Self)) return;
			if (USkeletalMesh* LoadedMesh = Cast<USkeletalMesh>(MeshPath.ResolveObject()))
			{
				Self->ApplyLoadedSkeletalMesh(LoadedMesh);
			}
		}));
}

void AEGA_TavernNPCCharacter::ApplyLoadedSkeletalMesh(USkeletalMesh* LoadedMesh)
{
	USkeletalMeshComponent* SkelMesh = GetMesh();
	if (!IsValid(SkelMesh) || !IsValid(LoadedMesh) || !IsValid(LoadedMesh->GetSkeleton())) return;

	SkelMesh->SetSkeletalMeshAsset(LoadedMesh);
	if (SkelMesh->GetAnimClass() != UEGA_NPCAnimInstance::StaticClass())
	{
		SkelMesh->SetAnimInstanceClass(UEGA_NPCAnimInstance::StaticClass());
	}
	SkelMesh->InitAnim(true);

	if (IsValid(TorsoMesh)) TorsoMesh->SetVisibility(false);
	if (IsValid(HeadMesh)) HeadMesh->SetVisibility(false);
	if (IsValid(GestureArmMesh)) GestureArmMesh->SetVisibility(false);
}

void AEGA_TavernNPCCharacter::ConfigureSandboxPersona(
	FName InNPCId,
	UEGA_CharacterCardDataAsset* InCharacterCard,
	FGameplayTag InLocationTag,
	const FGameplayTagContainer& InKnowledgeTags)
{
	const UWorld* World = GetWorld();
	if (World && World->GetNetMode() == NM_Client) return;
	if (!HasAuthority()) return;

	if (IsValid(AgentComponent))
	{
		AgentComponent->NPCId = InNPCId;
		AgentComponent->CharacterCard = InCharacterCard;
		if (InLocationTag.IsValid()) AgentComponent->CurrentLocationTag = InLocationTag;
		AgentComponent->AuthorizedKnowledgeTags = InKnowledgeTags;
	}

	if (IsValid(SensoryTranscriberComponent))
	{
		SensoryTranscriberComponent->ObserverNPCId = InNPCId;
		if (InLocationTag.IsValid()) SensoryTranscriberComponent->DefaultLocationTag = InLocationTag;
	}

	if (!InNPCId.IsNone()) Tags.AddUnique(InNPCId);
	if (InLocationTag.IsValid()) Tags.AddUnique(InLocationTag.GetTagName());
	if (InNPCId.ToString().Contains(TEXT("Guard"), ESearchCase::IgnoreCase) || InLocationTag == EGA_Tags::Location_GuardPost)
	{
		Tags.AddUnique(TEXT("Guard"));
		Tags.AddUnique(EGA_Tags::Location_GuardPost.GetTag().GetTagName());
	}

	if (RoleTitleText.IsEmpty() && IsValid(InCharacterCard) && !InCharacterCard->DisplayName.IsEmpty())
	{
		RoleTitleText = InCharacterCard->DisplayName;
	}

	EnsureAgentDelegatesBound();
	RefreshEmbodimentVisuals();
	SyncSpatialStateToHarness(false);
}

void AEGA_TavernNPCCharacter::SetRoleVisualIdentity(const FText& InRoleTitleText, const FLinearColor& InRoleColor)
{
	RoleTitleText = InRoleTitleText;
	BaseRoleTintColor = InRoleColor;
	RefreshEmbodimentVisuals();
	if (HasAuthority()) ForceNetUpdate();
}

bool AEGA_TavernNPCCharacter::SyncSpatialStateToHarness(bool bInActiveDialogue)
{
	const UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_Client || !HasAuthority()) return false;
	if (!IsValid(AgentComponent)) return false;

	UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(World);
	if (!IsValid(Harness)) return false;

	const FName EffectiveNPCId = AgentComponent->ResolveEffectiveNPCId();
	if (EffectiveNPCId.IsNone()) return false;

	const bool bRegistered = Harness->RegisterNPCSpatialState(EffectiveNPCId, GetActorLocation(), bInActiveDialogue);
	const FString ShortSummary = IsValid(AgentComponent->CharacterCard)
		? AgentComponent->CharacterCard->CorePersona
		: EffectiveNPCId.ToString();
	Harness->SetNPCSpatialPersonaMetadata(
		EffectiveNPCId,
		AgentComponent->CharacterCard,
		ShortSummary,
		AgentComponent->CurrentLocationTag);
	return bRegistered;
}

void AEGA_TavernNPCCharacter::ApplyDirectEmbodimentVisualPose(
	EEGA_FaceEmotion Emotion,
	EEGA_GestureIntent Gesture,
	const FString& OptionalBarkText)
{
	ActiveVisualEmotion = Emotion;
	ActiveVisualGesture = Gesture;
	if (!OptionalBarkText.IsEmpty())
	{
		LastSpokenBubbleText = OptionalBarkText;
		if (UWorld* World = GetWorld())
		{
			LastBubbleTimestamp = World->GetTimeSeconds();
			World->GetTimerManager().SetTimer(
				OverheadBarkExpireTimerHandle,
				this,
				&AEGA_TavernNPCCharacter::HandleOverheadBarkExpired,
				static_cast<float>(OverheadBarkDisplaySeconds) + 0.1f,
				false);
		}
		else
		{
			LastBubbleTimestamp = FPlatformTime::Seconds();
		}
	}
	RefreshEmbodimentVisuals();
}

void AEGA_TavernNPCCharacter::PerformDirectorBatchEmbodiedReaction(
	const FVector& FocusWorldLocation,
	EEGA_FaceEmotion Emotion,
	EEGA_GestureIntent Gesture,
	const FString& ShortBark)
{
	if (!HasAuthority()) return;

	// 1) Capture home anchor on first crowd reaction (stored externally to keep UCLASS layout Live-Coding safe)
	static TMap<TWeakObjectPtr<AEGA_TavernNPCCharacter>, FVector> ReactionHomeAnchors;
	if (ReactionHomeAnchors.Num() > 64)
	{
		for (auto It = ReactionHomeAnchors.CreateIterator(); It; ++It)
		{
			if (!It.Key().IsValid()) It.RemoveCurrent();
		}
	}
	const FVector& ReactionHomeLocation = ReactionHomeAnchors.FindOrAdd(this, GetActorLocation());

	// 2) Turn toward the triggering event / player immediately so the crowd visibly reacts to the scene
	FVector DirToFocus = FocusWorldLocation - GetActorLocation();
	DirToFocus.Z = 0.0f;
	if (!DirToFocus.IsNearlyZero(10.0f))
	{
		DirToFocus.Normalize();
		SetActorRotation(FRotator(0.0f, DirToFocus.Rotation().Yaw, 0.0f));
	}
	else
	{
		DirToFocus = GetActorForwardVector().GetSafeNormal2D();
	}

	// 3) Execute a clearly observable, anchor-tethered physical gesture impulse (replicated via CMC)
	if (GetCharacterMovement())
	{
		FVector AnchorDelta = ReactionHomeLocation - GetActorLocation();
		AnchorDelta.Z = 0.0f;
		const float DriftDistCm = AnchorDelta.Size();

		FVector HorizDir = FVector::ZeroVector;
		float HopZ = 215.0f;
		if (DriftDistCm > 140.0f)
		{
			// Gently spring back toward spawn anchor if player triggers the batch multiple times
			HorizDir = AnchorDelta.GetSafeNormal() * 100.0f;
			HopZ = 225.0f;
		}
		else if (Gesture == EEGA_GestureIntent::StepBack || Emotion == EEGA_FaceEmotion::Fear || Emotion == EEGA_FaceEmotion::Surprise)
		{
			HorizDir = -DirToFocus * 105.0f;
			HopZ = 185.0f;
		}
		else if (Gesture == EEGA_GestureIntent::WaveHand || Emotion == EEGA_FaceEmotion::Joy || Emotion == EEGA_FaceEmotion::Amusement)
		{
			HorizDir = DirToFocus * 85.0f;
			HopZ = 255.0f;
		}
		else if (Gesture == EEGA_GestureIntent::SlamTable || Gesture == EEGA_GestureIntent::PointFinger || Gesture == EEGA_GestureIntent::ReachWeapon || Emotion == EEGA_FaceEmotion::Anger)
		{
			HorizDir = DirToFocus * 100.0f;
			HopZ = 210.0f;
		}
		else
		{
			HorizDir = DirToFocus * 55.0f;
			HopZ = 195.0f;
		}
		LaunchCharacter(HorizDir + FVector(0.0f, 0.0f, HopZ), true, true);
	}

	// 3) Replicate emotion/gesture state and broadcast speech sentence to all clients
	if (IsValid(AgentComponent))
	{
		AgentComponent->ApplyAuthoritativeEmbodimentState(
			Emotion,
			EEGA_MicroLeakEmotion::None,
			Gesture,
			NAME_None);
		if (!ShortBark.IsEmpty())
		{
			AgentComponent->Multicast_BroadcastSpeechSentence(ShortBark, Emotion, 0u);
		}
	}
	else
	{
		ApplyDirectEmbodimentVisualPose(Emotion, Gesture, ShortBark);
	}
}

FText AEGA_TavernNPCCharacter::GetEffectiveRoleTitleText() const
{
	if (!RoleTitleText.IsEmpty()) return RoleTitleText;
	if (IsValid(AgentComponent))
	{
		const UEGA_CharacterCardDataAsset* Card = AgentComponent->CharacterCard;
		if (IsValid(Card) && !Card->DisplayName.IsEmpty()) return Card->DisplayName;
		const FName ResolvedId = AgentComponent->ResolveEffectiveNPCId();
		if (!ResolvedId.IsNone()) return FText::FromName(ResolvedId);
	}
	return FText::FromString(GetName());
}

void AEGA_TavernNPCCharacter::OnRep_RoleVisuals()
{
	RefreshEmbodimentVisuals();
}

void AEGA_TavernNPCCharacter::HandleEmbodimentUpdated(const FEGA_ReplicatedEmbodimentState& EmbodimentState)
{
	ActiveVisualEmotion = EmbodimentState.FaceEmotion;
	ActiveMicroLeak = EmbodimentState.LeakEmotion;
	ActiveVisualGesture = EmbodimentState.Gesture;

	UWorld* World = GetWorld();
	if (World) World->GetTimerManager().ClearTimer(MicroLeakTimerHandle);

	if (ActiveMicroLeak != EEGA_MicroLeakEmotion::None && World)
	{
		bMicroLeakFlashActive = true;
		RefreshEmbodimentVisuals();
		World->GetTimerManager().SetTimer(
			MicroLeakTimerHandle,
			this,
			&AEGA_TavernNPCCharacter::FinishMicroLeakFlash,
			0.35f,
			false);
		return;
	}

	bMicroLeakFlashActive = false;
	RefreshEmbodimentVisuals();
}

void AEGA_TavernNPCCharacter::FinishMicroLeakFlash()
{
	bMicroLeakFlashActive = false;
	RefreshEmbodimentVisuals();
}

void AEGA_TavernNPCCharacter::HandleOverheadBarkExpired()
{
	RefreshEmbodimentVisuals();
}

void AEGA_TavernNPCCharacter::HandlePostureUpdated(EEGA_NPCPosture /*NewPosture*/, FName /*ActiveSmartObjectId*/)
{
	RefreshEmbodimentVisuals();
}

void AEGA_TavernNPCCharacter::ApplyPostureVisualTransform(EEGA_NPCPosture Posture)
{
	const float BaseCapsuleHalfHeight = GetCapsuleComponent()
		? GetCapsuleComponent()->GetScaledCapsuleHalfHeight()
		: 88.0f;

	const UWorld* World = GetWorld();
	const double NowSec = World ? World->GetTimeSeconds() : FPlatformTime::Seconds();
	const bool bApplyTemporaryGestureLean = !LastSpokenBubbleText.IsEmpty()
		&& ((NowSec - LastBubbleTimestamp) <= OverheadBarkDisplaySeconds);

	if (USkeletalMeshComponent* SkelMesh = GetMesh(); IsValid(SkelMesh))
	{
		switch (Posture)
		{
		case EEGA_NPCPosture::Sitting:
			SkelMesh->SetRelativeLocation(FVector(0.0f, 0.0f, -BaseCapsuleHalfHeight - 24.0f));
			SkelMesh->SetRelativeRotation(FRotator(0.0f, -90.0f, 0.0f));
			break;
		case EEGA_NPCPosture::Sleeping:
			SkelMesh->SetRelativeLocation(FVector(-30.0f, 0.0f, -BaseCapsuleHalfHeight + 36.0f));
			SkelMesh->SetRelativeRotation(FRotator(0.0f, -90.0f, 84.0f));
			break;
		case EEGA_NPCPosture::Crouching:
			SkelMesh->SetRelativeLocation(FVector(0.0f, 0.0f, -BaseCapsuleHalfHeight - 18.0f));
			SkelMesh->SetRelativeRotation(FRotator(0.0f, -90.0f, 12.0f));
			break;
		case EEGA_NPCPosture::Working:
			SkelMesh->SetRelativeLocation(FVector(8.0f, 0.0f, -BaseCapsuleHalfHeight));
			SkelMesh->SetRelativeRotation(FRotator(0.0f, -90.0f, -10.0f));
			break;
		case EEGA_NPCPosture::Standing:
		default:
		{
			FVector MeshLoc(0.0f, 0.0f, -BaseCapsuleHalfHeight);
			FRotator MeshRot(0.0f, -90.0f, 0.0f);
			if (bApplyTemporaryGestureLean)
			{
				switch (ActiveVisualGesture)
				{
				case EEGA_GestureIntent::StepBack:
					MeshLoc.X = -10.0f;
					MeshRot.Roll = 12.0f;
					break;
				case EEGA_GestureIntent::SlamTable:
				case EEGA_GestureIntent::PointFinger:
					MeshLoc.X = 10.0f;
					MeshRot.Roll = -11.0f;
					break;
				case EEGA_GestureIntent::WaveHand:
					MeshRot.Pitch = 7.0f;
					MeshRot.Roll = -5.0f;
					break;
				case EEGA_GestureIntent::Shrug:
					MeshRot.Pitch = -8.0f;
					break;
				default:
					break;
				}
			}
			SkelMesh->SetRelativeLocation(MeshLoc);
			SkelMesh->SetRelativeRotation(MeshRot);
			break;
		}
		}
	}

	if (IsValid(TorsoMesh))
	{
		switch (Posture)
		{
		case EEGA_NPCPosture::Sitting:
			TorsoMesh->SetRelativeLocation(FVector(0.0f, 0.0f, -44.0f));
			break;
		case EEGA_NPCPosture::Sleeping:
			TorsoMesh->SetRelativeLocation(FVector(0.0f, 0.0f, -52.0f));
			TorsoMesh->SetRelativeRotation(FRotator(84.0f, 0.0f, 0.0f));
			break;
		case EEGA_NPCPosture::Crouching:
			TorsoMesh->SetRelativeLocation(FVector(0.0f, 0.0f, -38.0f));
			break;
		case EEGA_NPCPosture::Working:
			TorsoMesh->SetRelativeRotation(FRotator(-10.0f, 0.0f, 0.0f));
			break;
		case EEGA_NPCPosture::Standing:
		default:
			break;
		}
	}
}

void AEGA_TavernNPCCharacter::HandleSpeechSentenceReceived(
	const FString& SentenceText,
	EEGA_FaceEmotion Emotion,
	uint32 TurnSequence)
{
	const FString Trimmed = SentenceText.TrimStartAndEnd();
	if (Trimmed.IsEmpty()) return;

	if (TurnSequence != 0 && TurnSequence == LastBubbleTurnSequence && !LastSpokenBubbleText.IsEmpty())
	{
		LastSpokenBubbleText += Trimmed;
	}
	else
	{
		LastSpokenBubbleText = Trimmed;
		LastBubbleTurnSequence = TurnSequence;
	}

	if (LastSpokenBubbleText.Len() > 160)
	{
		LastSpokenBubbleText = LastSpokenBubbleText.Right(160);
	}

	if (UWorld* World = GetWorld())
	{
		LastBubbleTimestamp = World->GetTimeSeconds();
		World->GetTimerManager().SetTimer(
			OverheadBarkExpireTimerHandle,
			this,
			&AEGA_TavernNPCCharacter::HandleOverheadBarkExpired,
			static_cast<float>(OverheadBarkDisplaySeconds) + 0.1f,
			false);
	}
	else
	{
		LastBubbleTimestamp = FPlatformTime::Seconds();
	}
	ActiveVisualEmotion = Emotion;
	RefreshEmbodimentVisuals();
}

void AEGA_TavernNPCCharacter::ApplyGesturePoseTransform(EEGA_GestureIntent Gesture)
{
	if (!IsValid(GestureArmMesh) || !IsValid(TorsoMesh)) return;

	TorsoMesh->SetRelativeLocation(FVector(0.0f, 0.0f, -20.0f));
	TorsoMesh->SetRelativeRotation(FRotator::ZeroRotator);

	switch (Gesture)
	{
	case EEGA_GestureIntent::CrossArms:
		GestureArmMesh->SetRelativeLocation(FVector(28.0f, 0.0f, 8.0f));
		GestureArmMesh->SetRelativeRotation(FRotator(0.0f, 0.0f, 90.0f));
		GestureArmMesh->SetRelativeScale3D(FVector(0.18f, 0.18f, 0.56f));
		break;
	case EEGA_GestureIntent::StepBack:
		TorsoMesh->SetRelativeLocation(FVector(-12.0f, 0.0f, -20.0f));
		TorsoMesh->SetRelativeRotation(FRotator(10.0f, 0.0f, 0.0f));
		GestureArmMesh->SetRelativeLocation(FVector(24.0f, 22.0f, 18.0f));
		GestureArmMesh->SetRelativeRotation(FRotator(-55.0f, 0.0f, -25.0f));
		GestureArmMesh->SetRelativeScale3D(FVector(0.16f, 0.16f, 0.54f));
		break;
	case EEGA_GestureIntent::PointFinger:
		GestureArmMesh->SetRelativeLocation(FVector(42.0f, 18.0f, 22.0f));
		GestureArmMesh->SetRelativeRotation(FRotator(-85.0f, 0.0f, 0.0f));
		GestureArmMesh->SetRelativeScale3D(FVector(0.14f, 0.14f, 0.64f));
		break;
	case EEGA_GestureIntent::WipeCounter:
		GestureArmMesh->SetRelativeLocation(FVector(34.0f, 14.0f, -4.0f));
		GestureArmMesh->SetRelativeRotation(FRotator(-70.0f, 25.0f, 35.0f));
		GestureArmMesh->SetRelativeScale3D(FVector(0.16f, 0.16f, 0.52f));
		break;
	case EEGA_GestureIntent::Shrug:
		GestureArmMesh->SetRelativeLocation(FVector(16.0f, 34.0f, 20.0f));
		GestureArmMesh->SetRelativeRotation(FRotator(-15.0f, 0.0f, -58.0f));
		GestureArmMesh->SetRelativeScale3D(FVector(0.16f, 0.16f, 0.52f));
		break;
	case EEGA_GestureIntent::SlamTable:
		TorsoMesh->SetRelativeRotation(FRotator(-12.0f, 0.0f, 0.0f));
		GestureArmMesh->SetRelativeLocation(FVector(38.0f, 16.0f, -8.0f));
		GestureArmMesh->SetRelativeRotation(FRotator(-60.0f, 0.0f, 0.0f));
		GestureArmMesh->SetRelativeScale3D(FVector(0.18f, 0.18f, 0.58f));
		break;
	case EEGA_GestureIntent::WaveHand:
		GestureArmMesh->SetRelativeLocation(FVector(20.0f, 30.0f, 38.0f));
		GestureArmMesh->SetRelativeRotation(FRotator(-20.0f, 0.0f, -35.0f));
		GestureArmMesh->SetRelativeScale3D(FVector(0.16f, 0.16f, 0.54f));
		break;
	case EEGA_GestureIntent::ReachWeapon:
		GestureArmMesh->SetRelativeLocation(FVector(-6.0f, 28.0f, -10.0f));
		GestureArmMesh->SetRelativeRotation(FRotator(25.0f, 0.0f, -30.0f));
		GestureArmMesh->SetRelativeScale3D(FVector(0.17f, 0.17f, 0.54f));
		break;
	case EEGA_GestureIntent::None:
	default:
		GestureArmMesh->SetRelativeLocation(FVector(18.0f, 26.0f, 2.0f));
		GestureArmMesh->SetRelativeRotation(FRotator(-25.0f, 0.0f, -18.0f));
		GestureArmMesh->SetRelativeScale3D(FVector(0.16f, 0.16f, 0.54f));
		break;
	}
}

void AEGA_TavernNPCCharacter::RefreshEmbodimentVisuals()
{
	const FLinearColor EmotionColor = bMicroLeakFlashActive
		? FEGA_LevelVisualUtils::MicroLeakToTintColor(ActiveMicroLeak)
		: FEGA_LevelVisualUtils::EmotionToTintColor(ActiveVisualEmotion);

	const UWorld* World = GetWorld();
	const double NowSec = World ? World->GetTimeSeconds() : FPlatformTime::Seconds();
	const bool bFreshSpeechBubble = !LastSpokenBubbleText.IsEmpty() && ((NowSec - LastBubbleTimestamp) <= OverheadBarkDisplaySeconds);

	const FLinearColor BlendedBodyColor = FMath::Lerp(BaseRoleTintColor, EmotionColor, 0.28f);
	const FLinearColor HeadSkinTint = FMath::Lerp(FLinearColor(0.88f, 0.74f, 0.62f, 1.0f), EmotionColor, 0.22f);
	const float HaloEmissive = bMicroLeakFlashActive ? 1.85f : (bFreshSpeechBubble ? 1.65f : 0.85f);

	FEGA_LevelVisualUtils::ApplyDynamicTintMaterial(TorsoMesh, BlendedBodyColor, 0.62f, 0.08f);
	FEGA_LevelVisualUtils::ApplyDynamicTintMaterial(HeadMesh, HeadSkinTint, 0.55f, 0.10f);
	FEGA_LevelVisualUtils::ApplyDynamicTintMaterial(GestureArmMesh, EmotionColor, 0.48f, 0.30f);
	FEGA_LevelVisualUtils::ApplyDynamicTintMaterial(StatusHaloMesh, EmotionColor, 0.25f, HaloEmissive);
	if (IsValid(StatusHaloMesh))
	{
		StatusHaloMesh->SetRelativeScale3D(bFreshSpeechBubble
			? FVector(0.96f, 0.96f, 0.075f)
			: FVector(0.62f, 0.62f, 0.045f));
	}

	ApplyGesturePoseTransform(ActiveVisualGesture);

	const EEGA_NPCPosture CurrentPosture = IsValid(AgentComponent)
		? AgentComponent->GetReplicatedPosture()
		: EEGA_NPCPosture::Standing;
	const FName ActiveSOId = IsValid(AgentComponent)
		? AgentComponent->GetReplicatedActiveSmartObjectId()
		: NAME_None;
	ApplyPostureVisualTransform(CurrentPosture);

	if (IsValid(OverheadTitleText))
	{
		OverheadTitleText->SetRelativeLocation(FVector(0.0f, 0.0f, bFreshSpeechBubble ? 122.0f : 114.0f));
		FString TitleStr = GetEffectiveRoleTitleText().ToString();
		if (CurrentPosture != EEGA_NPCPosture::Standing)
		{
			const TCHAR* PostureBadge = TEXT("动作中");
			switch (CurrentPosture)
			{
			case EEGA_NPCPosture::Sitting:		PostureBadge = TEXT("坐姿"); break;
			case EEGA_NPCPosture::Sleeping:		PostureBadge = TEXT("睡眠 Zzz"); break;
			case EEGA_NPCPosture::Crouching:	PostureBadge = TEXT("蹲姿"); break;
			case EEGA_NPCPosture::Working:		PostureBadge = TEXT("专职工位作业中"); break;
			default: break;
			}
			TitleStr += ActiveSOId.IsNone()
				? FString::Printf(TEXT("\n[%s]"), PostureBadge)
				: FString::Printf(TEXT("\n[%s: %s]"), PostureBadge, *ActiveSOId.ToString());
		}

		if (bFreshSpeechBubble)
		{
			const FString EmotionLabel = FEGA_LevelVisualUtils::EmotionToDisplayString(ActiveVisualEmotion);
			const FString GestureLabel = (ActiveVisualGesture != EEGA_GestureIntent::None)
				? FEGA_LevelVisualUtils::GestureToDisplayString(ActiveVisualGesture)
				: FString();
			FString ShortSpeech = LastSpokenBubbleText.TrimStartAndEnd();
			if (ShortSpeech.Len() > 26) ShortSpeech = ShortSpeech.Left(25) + TEXT("…");
			if (!GestureLabel.IsEmpty())
			{
				TitleStr += FString::Printf(TEXT("\n[%s·%s] 「%s」"), *EmotionLabel, *GestureLabel, *ShortSpeech);
			}
			else
			{
				TitleStr += FString::Printf(TEXT("\n[%s] 「%s」"), *EmotionLabel, *ShortSpeech);
			}
		}

		OverheadTitleText->SetText(FText::FromString(TitleStr));
		FEGA_LevelVisualUtils::ApplyChinese3DText(
			OverheadTitleText,
			24.0f,
			EHorizTextAligment::EHTA_Center,
			EVerticalTextAligment::EVRTA_TextCenter);
	}
}

// ================================================================================================
// AEGA_SandboxSmartObjectStation
// ================================================================================================

AEGA_SandboxSmartObjectStation::AEGA_SandboxSmartObjectStation()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	SmartObjectComponent = CreateDefaultSubobject<USmartObjectComponent>(TEXT("SmartObjectComponent"));
	SmartObjectComponent->SetupAttachment(SceneRoot);

	PerceptionStimuliSource = CreateDefaultSubobject<UAIPerceptionStimuliSourceComponent>(TEXT("PerceptionStimuliSource"));
	StationPortBridge = CreateDefaultSubobject<UEGA_SmartObjectStationPortBridgeComponent>(TEXT("StationPortBridge"));

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));

	CounterBaseMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("CounterBaseMesh"));
	CounterBaseMesh->SetupAttachment(SceneRoot);
	CounterBaseMesh->SetRelativeLocation(FVector(78.0f, 0.0f, 46.0f));
	CounterBaseMesh->SetRelativeScale3D(FVector(0.66f, 2.50f, 0.92f));
	CounterBaseMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	CounterBaseMesh->SetCollisionObjectType(ECC_WorldStatic);
	CounterBaseMesh->SetCollisionResponseToAllChannels(ECR_Block);
	CounterBaseMesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	if (CubeFinder.Succeeded()) CounterBaseMesh->SetStaticMesh(CubeFinder.Object);

	CounterTopMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("CounterTopMesh"));
	CounterTopMesh->SetupAttachment(SceneRoot);
	CounterTopMesh->SetRelativeLocation(FVector(78.0f, 0.0f, 96.0f));
	CounterTopMesh->SetRelativeScale3D(FVector(0.80f, 2.66f, 0.10f));
	CounterTopMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	CounterTopMesh->SetCollisionObjectType(ECC_WorldStatic);
	CounterTopMesh->SetCollisionResponseToAllChannels(ECR_Block);
	CounterTopMesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	if (CubeFinder.Succeeded()) CounterTopMesh->SetStaticMesh(CubeFinder.Object);

	StationSignText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("StationSignText"));
	StationSignText->SetupAttachment(SceneRoot);
	StationSignText->SetRelativeLocation(FVector(78.0f, 0.0f, 152.0f));
	StationSignText->SetWorldSize(24.0f);
	StationSignText->SetTextRenderColor(FColor(255, 226, 150));
	StationSignText->SetHorizontalAlignment(EHorizTextAligment::EHTA_Center);
	StationSignText->SetVerticalAlignment(EVerticalTextAligment::EVRTA_TextCenter);
	StationSignText->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	StationLocationTag = EGA_Tags::Location_Tavern;
	StationTitleText = FText::FromString(TEXT("技能工位"));
}

void AEGA_SandboxSmartObjectStation::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AEGA_SandboxSmartObjectStation, StationTitleText);
	DOREPLIFETIME(AEGA_SandboxSmartObjectStation, CounterBodyColor);
	DOREPLIFETIME(AEGA_SandboxSmartObjectStation, CounterTopColor);
	DOREPLIFETIME(AEGA_SandboxSmartObjectStation, CurrentOccupant);
	DOREPLIFETIME(AEGA_SandboxSmartObjectStation, AssignedJobWorker);
}

void AEGA_SandboxSmartObjectStation::OnRep_StationVisuals()
{
	RefreshStationVisuals();
}

void AEGA_SandboxSmartObjectStation::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	RefreshStationVisuals();
}

void AEGA_SandboxSmartObjectStation::BeginPlay()
{
	Super::BeginPlay();
	if (IsValid(PerceptionStimuliSource))
	{
		PerceptionStimuliSource->RegisterForSense(UAISense_Sight::StaticClass());
	}
	RefreshStationVisuals();
}

void AEGA_SandboxSmartObjectStation::ConfigureStationVisuals(
	const FText& InTitleText,
	const FLinearColor& InBodyColor,
	const FLinearColor& InTopColor)
{
	StationTitleText = InTitleText;
	CounterBodyColor = InBodyColor;
	CounterTopColor = InTopColor;
	RefreshStationVisuals();
	if (HasStationAuthority()) ForceNetUpdate();
}

void AEGA_SandboxSmartObjectStation::RefreshStationVisuals()
{
	FEGA_LevelVisualUtils::ApplyDynamicTintMaterial(CounterBaseMesh, CounterBodyColor, 0.72f, 0.04f);
	FEGA_LevelVisualUtils::ApplyDynamicTintMaterial(CounterTopMesh, CounterTopColor, 0.45f, 0.08f);

	if (IsValid(StationSignText))
	{
		StationSignText->SetText(StationTitleText);
		FEGA_LevelVisualUtils::ApplyChinese3DText(
			StationSignText,
			24.0f,
			EHorizTextAligment::EHTA_Center,
			EVerticalTextAligment::EVRTA_TextCenter);
	}
}

FGameplayTag AEGA_SandboxSmartObjectStation::ResolvePrimarySkillTag() const
{
	for (const TObjectPtr<UEGA_SkillDataAsset>& SkillAsset : StationSkills)
	{
		if (IsValid(SkillAsset) && SkillAsset->SkillTag.IsValid()) return SkillAsset->SkillTag;
	}
	return StationLocationTag;
}

FTransform AEGA_SandboxSmartObjectStation::GetStationWorkTransform() const
{
	const FVector WorkWorldLocation = GetActorTransform().TransformPosition(FVector(-58.0f, 0.0f, 90.0f));
	return FTransform(GetActorQuat(), WorkWorldLocation, FVector::OneVector);
}

bool AEGA_SandboxSmartObjectStation::HasStationAuthority() const
{
	if (AuthorityOverrideForTesting.IsSet()) return AuthorityOverrideForTesting.GetValue();
	const UWorld* World = GetWorld();
	if (World && World->GetNetMode() == NM_Client) return false;
	return HasAuthority();
}

void AEGA_SandboxSmartObjectStation::SetAuthorityOverrideForTesting(TOptional<bool> InAuthorityOverride)
{
	AuthorityOverrideForTesting = InAuthorityOverride;
}

bool AEGA_SandboxSmartObjectStation::OccupyStation(AActor* OccupantNPC)
{
	if (!HasStationAuthority()) return false;
	if (!IsValid(OccupantNPC)) return false;
	if (AssignedJobWorker.IsValid() && AssignedJobWorker.Get() != OccupantNPC) return false;
	if (CurrentOccupant.IsValid() && CurrentOccupant.Get() != OccupantNPC) return false;

	UEGA_AgentComponent* AgentComp = OccupantNPC->FindComponentByClass<UEGA_AgentComponent>();
	if (!IsValid(AgentComp)) return false;

	TArray<const UEGA_SkillDataAsset*> SkillsToMount;
	for (const TObjectPtr<UEGA_SkillDataAsset>& SkillAsset : StationSkills)
	{
		if (IsValid(SkillAsset)) SkillsToMount.AddUnique(SkillAsset.Get());
	}

	FGameplayTag EffectiveLocationTag = StationLocationTag;
	if (SkillsToMount.IsEmpty() && IsValid(SmartObjectComponent) && IsValid(SmartObjectComponent->GetDefinition()))
	{
		FGameplayTag ExtractedLocationTag;
		ExtractSkillsFromSmartObjectDefinition(
			SmartObjectComponent->GetDefinition(),
			DefaultSmartObjectSlotIndex,
			SkillsToMount,
			ExtractedLocationTag);
		if (!EffectiveLocationTag.IsValid() && ExtractedLocationTag.IsValid()) EffectiveLocationTag = ExtractedLocationTag;
	}

	AgentComp->AssignJobStation(this, SkillsToMount, EffectiveLocationTag);
	AssignedJobWorker = OccupantNPC;
	CurrentOccupant = OccupantNPC;
	ForceNetUpdate();

	if (UEGA_SensoryTranscriberComponent* SensoryComp = OccupantNPC->FindComponentByClass<UEGA_SensoryTranscriberComponent>())
	{
		if (EffectiveLocationTag.IsValid()) SensoryComp->DefaultLocationTag = EffectiveLocationTag;
	}

	if (UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(this))
	{
		const FName EffectiveId = AgentComp->ResolveEffectiveNPCId();
		if (!EffectiveId.IsNone())
		{
			Harness->RegisterNPCSpatialState(EffectiveId, OccupantNPC->GetActorLocation(), AgentComp->IsInActiveDialogue());
			Harness->SetNPCSpatialPersonaMetadata(
				EffectiveId,
				AgentComp->CharacterCard,
				IsValid(AgentComp->CharacterCard) ? AgentComp->CharacterCard->CorePersona : EffectiveId.ToString(),
				AgentComp->CurrentLocationTag);
		}
	}

	return true;
}

bool AEGA_SandboxSmartObjectStation::VacateStation(AActor* OccupantNPC)
{
	if (!HasStationAuthority()) return false;

	AActor* TargetActor = IsValid(OccupantNPC)
		? OccupantNPC
		: (CurrentOccupant.IsValid() ? CurrentOccupant.Get() : AssignedJobWorker.Get());
	if (!IsValid(TargetActor)) return false;
	if (CurrentOccupant.IsValid() && CurrentOccupant.Get() != TargetActor) return false;
	if (AssignedJobWorker.IsValid() && AssignedJobWorker.Get() != TargetActor) return false;

	UEGA_AgentComponent* AgentComp = TargetActor->FindComponentByClass<UEGA_AgentComponent>();
	if (!IsValid(AgentComp)) return false;

	AgentComp->ClearJobStation(this);
	AgentComp->UnmountSmartObjectSlotSkills();
	if (CurrentOccupant.Get() == TargetActor) CurrentOccupant.Reset();
	if (AssignedJobWorker.Get() == TargetActor) AssignedJobWorker.Reset();
	ForceNetUpdate();
	return true;
}

bool AEGA_SandboxSmartObjectStation::BeginWorkPosture(AActor* WorkerNPC)
{
	if (!HasStationAuthority() || !IsValid(WorkerNPC)) return false;
	if (AssignedJobWorker.IsValid() && AssignedJobWorker.Get() != WorkerNPC) return false;
	if (CurrentOccupant.IsValid() && CurrentOccupant.Get() != WorkerNPC) return false;

	UEGA_AgentComponent* AgentComp = WorkerNPC->FindComponentByClass<UEGA_AgentComponent>();
	if (!IsValid(AgentComp)) return false;

	// If this worker already holds the active Job/Shift for this station, re-enter physical posture cleanly
	// without re-mounting skills or clobbering pre-shift location tags.
	if (AssignedJobWorker.Get() == WorkerNPC
		&& AgentComp->HasActiveJobShift()
		&& AgentComp->GetAssignedWorkStationActor() == this)
	{
		CurrentOccupant = WorkerNPC;
		ForceNetUpdate();
		return true;
	}

	return OccupyStation(WorkerNPC);
}

bool AEGA_SandboxSmartObjectStation::EndWorkPosture(AActor* WorkerNPC)
{
	if (!HasStationAuthority()) return false;

	AActor* TargetActor = IsValid(WorkerNPC) ? WorkerNPC : CurrentOccupant.Get();
	if (!IsValid(TargetActor)) return false;
	if (CurrentOccupant.IsValid() && CurrentOccupant.Get() != TargetActor) return false;

	// Refactor 2: Transient exit from StateTree Work_OccupyStation releases physical counter presence ONLY.
	// AssignedJobWorker & AssignedJobSkills stay intact until explicit off-shift VacateStation/ClearJobStation!
	if (CurrentOccupant.Get() == TargetActor)
	{
		CurrentOccupant.Reset();
		ForceNetUpdate();
	}
	return true;
}

// ================================================================================================
// AEGA_SandboxLockableCellarDoor
// ================================================================================================

AEGA_SandboxLockableCellarDoor::AEGA_SandboxLockableCellarDoor()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	bAlwaysRelevant = true;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereFinder(TEXT("/Engine/BasicShapes/Sphere.Sphere"));

	LeftFrameMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("LeftFrameMesh"));
	LeftFrameMesh->SetupAttachment(SceneRoot);
	LeftFrameMesh->SetRelativeLocation(FVector(0.0f, -72.0f, 115.0f));
	LeftFrameMesh->SetRelativeScale3D(FVector(0.26f, 0.24f, 2.30f));
	LeftFrameMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	LeftFrameMesh->SetCollisionResponseToAllChannels(ECR_Block);
	LeftFrameMesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	if (CubeFinder.Succeeded()) LeftFrameMesh->SetStaticMesh(CubeFinder.Object);

	RightFrameMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("RightFrameMesh"));
	RightFrameMesh->SetupAttachment(SceneRoot);
	RightFrameMesh->SetRelativeLocation(FVector(0.0f, 72.0f, 115.0f));
	RightFrameMesh->SetRelativeScale3D(FVector(0.26f, 0.24f, 2.30f));
	RightFrameMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	RightFrameMesh->SetCollisionResponseToAllChannels(ECR_Block);
	RightFrameMesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	if (CubeFinder.Succeeded()) RightFrameMesh->SetStaticMesh(CubeFinder.Object);

	TopLintelMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("TopLintelMesh"));
	TopLintelMesh->SetupAttachment(SceneRoot);
	TopLintelMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 238.0f));
	TopLintelMesh->SetRelativeScale3D(FVector(0.32f, 1.76f, 0.24f));
	TopLintelMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	TopLintelMesh->SetCollisionResponseToAllChannels(ECR_Block);
	TopLintelMesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	if (CubeFinder.Succeeded()) TopLintelMesh->SetStaticMesh(CubeFinder.Object);

	DoorLeafMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("DoorLeafMesh"));
	DoorLeafMesh->SetupAttachment(SceneRoot);
	DoorLeafMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 112.0f));
	DoorLeafMesh->SetRelativeScale3D(FVector(0.12f, 1.22f, 2.20f));
	DoorLeafMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	DoorLeafMesh->SetCollisionResponseToAllChannels(ECR_Block);
	DoorLeafMesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	DoorLeafMesh->SetCanEverAffectNavigation(true);
	if (CubeFinder.Succeeded()) DoorLeafMesh->SetStaticMesh(CubeFinder.Object);

	LockStatusOrbMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("LockStatusOrbMesh"));
	LockStatusOrbMesh->SetupAttachment(SceneRoot);
	LockStatusOrbMesh->SetRelativeLocation(FVector(18.0f, 0.0f, 276.0f));
	LockStatusOrbMesh->SetRelativeScale3D(FVector(0.38f, 0.38f, 0.38f));
	LockStatusOrbMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (SphereFinder.Succeeded()) LockStatusOrbMesh->SetStaticMesh(SphereFinder.Object);

	DoorStatusText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("DoorStatusText"));
	DoorStatusText->SetupAttachment(SceneRoot);
	DoorStatusText->SetRelativeLocation(FVector(22.0f, 0.0f, 322.0f));
	DoorStatusText->SetWorldSize(26.0f);
	DoorStatusText->SetTextRenderColor(FColor(255, 110, 110));
	DoorStatusText->SetHorizontalAlignment(EHorizTextAligment::EHTA_Center);
	DoorStatusText->SetVerticalAlignment(EVerticalTextAligment::EVRTA_TextCenter);
	DoorStatusText->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	NavModifierComponent = CreateDefaultSubobject<UNavModifierComponent>(TEXT("NavModifierComponent"));
	NavModifierComponent->FailsafeExtent = FVector(45.0f, 70.0f, 120.0f);
	NavModifierComponent->SetAreaClass(bIsCellarLocked ? UNavArea_Null::StaticClass() : UNavArea_Default::StaticClass());

	PerceptionStimuliSource = CreateDefaultSubobject<UAIPerceptionStimuliSourceComponent>(TEXT("PerceptionStimuliSource"));
	DoorPortBridge = CreateDefaultSubobject<UEGA_InteractableDoorPortBridgeComponent>(TEXT("DoorPortBridge"));

	Tags.AddUnique(TEXT("CellarDoor"));
	Tags.AddUnique(TEXT("EGA.Target.CellarDoor"));
}

void AEGA_SandboxLockableCellarDoor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AEGA_SandboxLockableCellarDoor, bIsCellarLocked);
}

void AEGA_SandboxLockableCellarDoor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	RefreshDoorVisuals();
	RefreshDoorNavigationState();
}

void AEGA_SandboxLockableCellarDoor::BeginPlay()
{
	Super::BeginPlay();
	if (IsValid(PerceptionStimuliSource))
	{
		PerceptionStimuliSource->RegisterForSense(UAISense_Sight::StaticClass());
	}
	RefreshDoorVisuals();
	RefreshDoorNavigationState();
}

void AEGA_SandboxLockableCellarDoor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(AttemptFlashTimerHandle);
	}
	Super::EndPlay(EndPlayReason);
}

void AEGA_SandboxLockableCellarDoor::OnRep_IsCellarLocked()
{
	RefreshDoorVisuals();
	RefreshDoorNavigationState();
}

bool AEGA_SandboxLockableCellarDoor::HasDoorAuthority() const
{
	if (AuthorityOverrideForTesting.IsSet()) return AuthorityOverrideForTesting.GetValue();
	const UWorld* World = GetWorld();
	if (World && World->GetNetMode() == NM_Client) return false;
	return HasAuthority();
}

void AEGA_SandboxLockableCellarDoor::SetAuthorityOverrideForTesting(TOptional<bool> InAuthorityOverride)
{
	AuthorityOverrideForTesting = InAuthorityOverride;
}

void AEGA_SandboxLockableCellarDoor::SetCellarLocked(bool bInLocked)
{
	if (!HasDoorAuthority()) return;
	if (bIsCellarLocked == bInLocked) return;

	bIsCellarLocked = bInLocked;
	RefreshDoorVisuals();
	RefreshDoorNavigationState();
	ForceNetUpdate();
}

bool AEGA_SandboxLockableCellarDoor::HandleDoorTraversalForPort(
	AActor* RequestingActor,
	FName /*RequestedItemId*/,
	FString& OutFailureReason)
{
	OutFailureReason.Reset();
	if (!HasDoorAuthority())
	{
		OutFailureReason = TEXT("NoAuthority");
		return false;
	}
	if (!IsValid(RequestingActor))
	{
		OutFailureReason = TEXT("InvalidRequestor");
		return false;
	}

	if (bIsCellarLocked)
	{
		OutFailureReason = LockedFailureReason.IsEmpty() ? TEXT("Cellar_Door_Locked") : LockedFailureReason;
		++RejectedTraversalCount;
		TriggerDoorAttemptFlash(false);
		return false;
	}

	++ApprovedTraversalCount;
	TriggerDoorAttemptFlash(true);
	return true;
}

FVector AEGA_SandboxLockableCellarDoor::ComputeDoorApproachLocation(const AActor* RequestingActor) const
{
	const FVector DoorLoc = GetActorLocation();
	FVector Forward2D = GetActorForwardVector().GetSafeNormal2D();
	if (Forward2D.IsNearlyZero()) Forward2D = FVector::ForwardVector;

	float SideSign = 1.0f;
	if (IsValid(RequestingActor))
	{
		const FVector ToRequestor2D = (RequestingActor->GetActorLocation() - DoorLoc).GetSafeNormal2D();
		if (!ToRequestor2D.IsNearlyZero())
		{
			SideSign = (FVector::DotProduct(ToRequestor2D, Forward2D) >= 0.0f) ? 1.0f : -1.0f;
		}
	}

	return DoorLoc + Forward2D * (SideSign * 160.0f);
}

void AEGA_SandboxLockableCellarDoor::RefreshDoorNavigationState()
{
	if (IsValid(DoorLeafMesh))
	{
		DoorLeafMesh->SetCanEverAffectNavigation(bIsCellarLocked);
		DoorLeafMesh->SetCollisionEnabled(bIsCellarLocked ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::QueryOnly);
	}

	if (IsValid(NavModifierComponent))
	{
		TSubclassOf<UNavArea> TargetArea = bIsCellarLocked
			? TSubclassOf<UNavArea>(UNavArea_Null::StaticClass())
			: TSubclassOf<UNavArea>(UNavArea_Default::StaticClass());
		if (NavModifierComponent->AreaClass != TargetArea)
		{
			NavModifierComponent->SetAreaClass(TargetArea);
		}
		else
		{
			NavModifierComponent->RefreshNavigationModifiers();
		}
	}

	if (UWorld* World = GetWorld(); World && UNavigationSystemV1::GetCurrent(World))
	{
		UNavigationSystemV1::UpdateActorAndComponentsInNavOctree(*this);
	}
}

void AEGA_SandboxLockableCellarDoor::TriggerDoorAttemptFlash(bool bApproved)
{
	if (HasDoorAuthority())
	{
		Multicast_TriggerDoorAttemptFlash(bApproved);
		return;
	}
	Multicast_TriggerDoorAttemptFlash_Implementation(bApproved);
}

void AEGA_SandboxLockableCellarDoor::Multicast_TriggerDoorAttemptFlash_Implementation(bool /*bApproved*/)
{
	bAttemptFlashActive = true;
	RefreshDoorVisuals();

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(AttemptFlashTimerHandle);
		World->GetTimerManager().SetTimer(
			AttemptFlashTimerHandle,
			this,
			&AEGA_SandboxLockableCellarDoor::EndAttemptFlash,
			0.55f,
			false);
	}
}

void AEGA_SandboxLockableCellarDoor::EndAttemptFlash()
{
	bAttemptFlashActive = false;
	RefreshDoorVisuals();
}

void AEGA_SandboxLockableCellarDoor::RefreshDoorVisuals()
{
	const FLinearColor StoneColor(0.24f, 0.25f, 0.28f, 1.0f);
	const FLinearColor DoorWoodColor = bIsCellarLocked
		? FLinearColor(0.28f, 0.16f, 0.09f, 1.0f)
		: FLinearColor(0.38f, 0.24f, 0.12f, 1.0f);
	const FLinearColor OrbColor = bIsCellarLocked
		? FLinearColor(0.96f, 0.14f, 0.16f, 1.0f)
		: FLinearColor(0.12f, 0.92f, 0.42f, 1.0f);
	const float OrbEmissive = bAttemptFlashActive ? 2.40f : 1.15f;

	FEGA_LevelVisualUtils::ApplyDynamicTintMaterial(LeftFrameMesh, StoneColor, 0.82f, 0.0f);
	FEGA_LevelVisualUtils::ApplyDynamicTintMaterial(RightFrameMesh, StoneColor, 0.82f, 0.0f);
	FEGA_LevelVisualUtils::ApplyDynamicTintMaterial(TopLintelMesh, StoneColor, 0.80f, 0.0f);
	FEGA_LevelVisualUtils::ApplyDynamicTintMaterial(DoorLeafMesh, DoorWoodColor, 0.68f, 0.04f);
	FEGA_LevelVisualUtils::ApplyDynamicTintMaterial(LockStatusOrbMesh, OrbColor, 0.20f, OrbEmissive);

	if (IsValid(DoorLeafMesh))
	{
		if (bIsCellarLocked)
		{
			DoorLeafMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 112.0f));
			DoorLeafMesh->SetRelativeRotation(FRotator::ZeroRotator);
		}
		else
		{
			DoorLeafMesh->SetRelativeLocation(FVector(-32.0f, -52.0f, 112.0f));
			DoorLeafMesh->SetRelativeRotation(FRotator(0.0f, -82.0f, 0.0f));
		}
	}

	if (IsValid(LockStatusOrbMesh))
	{
		const float Scale = bAttemptFlashActive ? 0.52f : 0.38f;
		LockStatusOrbMesh->SetRelativeScale3D(FVector(Scale, Scale, Scale));
	}

	if (IsValid(DoorStatusText))
	{
		DoorStatusText->SetTextRenderColor(bIsCellarLocked ? FColor(255, 95, 95) : FColor(95, 255, 145));
		DoorStatusText->SetText(FText::FromString(
			bIsCellarLocked
				? TEXT("酒窖铁门 · 已上锁\n取酒动作将失败并回流 @Depth 0")
				: TEXT("酒窖铁门 · 已解锁\n可进入地窖取陈年麦酒")));
		FEGA_LevelVisualUtils::ApplyChinese3DText(
			DoorStatusText,
			25.0f,
			EHorizTextAligment::EHTA_Center,
			EVerticalTextAligment::EVRTA_TextCenter);
	}
}

// ================================================================================================
// AEGA_InteractivePedestalActor
// ================================================================================================

AEGA_InteractivePedestalActor::AEGA_InteractivePedestalActor()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereFinder(TEXT("/Engine/BasicShapes/Sphere.Sphere"));

	BasePlinthMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BasePlinthMesh"));
	BasePlinthMesh->SetupAttachment(SceneRoot);
	BasePlinthMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 10.0f));
	BasePlinthMesh->SetRelativeScale3D(FVector(0.95f, 0.95f, 0.20f));
	BasePlinthMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	BasePlinthMesh->SetCollisionResponseToAllChannels(ECR_Block);
	BasePlinthMesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	if (CylinderFinder.Succeeded()) BasePlinthMesh->SetStaticMesh(CylinderFinder.Object);

	PillarColumnMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PillarColumnMesh"));
	PillarColumnMesh->SetupAttachment(SceneRoot);
	PillarColumnMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 62.0f));
	PillarColumnMesh->SetRelativeScale3D(FVector(0.36f, 0.36f, 0.92f));
	PillarColumnMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	PillarColumnMesh->SetCollisionResponseToAllChannels(ECR_Block);
	PillarColumnMesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	if (CylinderFinder.Succeeded()) PillarColumnMesh->SetStaticMesh(CylinderFinder.Object);

	ConsoleDeckMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ConsoleDeckMesh"));
	ConsoleDeckMesh->SetupAttachment(SceneRoot);
	ConsoleDeckMesh->SetRelativeLocation(FVector(6.0f, 0.0f, 112.0f));
	ConsoleDeckMesh->SetRelativeRotation(FRotator(-22.0f, 0.0f, 0.0f));
	ConsoleDeckMesh->SetRelativeScale3D(FVector(0.52f, 0.68f, 0.10f));
	ConsoleDeckMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	ConsoleDeckMesh->SetCollisionResponseToAllChannels(ECR_Block);
	ConsoleDeckMesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	if (CubeFinder.Succeeded()) ConsoleDeckMesh->SetStaticMesh(CubeFinder.Object);

	StatusBeaconMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("StatusBeaconMesh"));
	StatusBeaconMesh->SetupAttachment(SceneRoot);
	StatusBeaconMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 142.0f));
	StatusBeaconMesh->SetRelativeScale3D(FVector(0.28f, 0.28f, 0.28f));
	StatusBeaconMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (SphereFinder.Succeeded()) StatusBeaconMesh->SetStaticMesh(SphereFinder.Object);

	TitleSignText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("TitleSignText"));
	TitleSignText->SetupAttachment(SceneRoot);
	TitleSignText->SetRelativeLocation(FVector(0.0f, 0.0f, 192.0f));
	TitleSignText->SetWorldSize(23.0f);
	TitleSignText->SetTextRenderColor(FColor(175, 245, 255));
	TitleSignText->SetHorizontalAlignment(EHorizTextAligment::EHTA_Center);
	TitleSignText->SetVerticalAlignment(EVerticalTextAligment::EVRTA_TextCenter);
	TitleSignText->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

void AEGA_InteractivePedestalActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AEGA_InteractivePedestalActor, ActionType);
	DOREPLIFETIME(AEGA_InteractivePedestalActor, PedestalTitle);
	DOREPLIFETIME(AEGA_InteractivePedestalActor, PromptHint);
	DOREPLIFETIME(AEGA_InteractivePedestalActor, CurrentStatusText);
	DOREPLIFETIME(AEGA_InteractivePedestalActor, AccentColor);
	DOREPLIFETIME(AEGA_InteractivePedestalActor, bIsActiveToggleState);
}

void AEGA_InteractivePedestalActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	RefreshPedestalVisuals();
}

void AEGA_InteractivePedestalActor::BeginPlay()
{
	Super::BeginPlay();
	RefreshPedestalVisuals();
}

void AEGA_InteractivePedestalActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(BeaconPulseTimerHandle);
	}
	Super::EndPlay(EndPlayReason);
}

void AEGA_InteractivePedestalActor::ConfigurePedestal(
	EEGA_PedestalActionType InActionType,
	const FText& InTitle,
	const FText& InPromptHint,
	const FLinearColor& InAccentColor,
	const FText& InInitialStatusText)
{
	ActionType = InActionType;
	PedestalTitle = InTitle;
	PromptHint = InPromptHint;
	AccentColor = InAccentColor;
	CurrentStatusText = InInitialStatusText;
	RefreshPedestalVisuals();
	if (HasAuthority()) ForceNetUpdate();
}

bool AEGA_InteractivePedestalActor::InteractWithPedestal(AActor* Interactor)
{
	const UWorld* WorldCheck = GetWorld();
	if (!HasAuthority() || (WorldCheck && WorldCheck->GetNetMode() == NM_Client)) return false;

	++TriggerCount;
	Multicast_PulseBeacon();

	OnPedestalTriggered.Broadcast(this, ActionType, Interactor);
	OnPedestalTriggeredBP.Broadcast(this, ActionType, Interactor);
	return true;
}

void AEGA_InteractivePedestalActor::Multicast_PulseBeacon_Implementation()
{
	bPulseBeaconActive = true;
	RefreshPedestalVisuals();

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(BeaconPulseTimerHandle);
		World->GetTimerManager().SetTimer(
			BeaconPulseTimerHandle,
			this,
			&AEGA_InteractivePedestalActor::EndBeaconPulse,
			0.40f,
			false);
	}
}

void AEGA_InteractivePedestalActor::SetPedestalActiveState(bool bInActive, const FText& OptionalStatusText)
{
	bIsActiveToggleState = bInActive;
	if (!OptionalStatusText.IsEmpty()) CurrentStatusText = OptionalStatusText;
	RefreshPedestalVisuals();
	if (HasAuthority()) ForceNetUpdate();
}

void AEGA_InteractivePedestalActor::EndBeaconPulse()
{
	bPulseBeaconActive = false;
	RefreshPedestalVisuals();
}

void AEGA_InteractivePedestalActor::OnRep_PedestalVisualState()
{
	RefreshPedestalVisuals();
}

void AEGA_InteractivePedestalActor::RefreshPedestalVisuals()
{
	const FLinearColor PlinthColor(0.14f, 0.16f, 0.20f, 1.0f);
	const FLinearColor ColumnColor = FMath::Lerp(FLinearColor(0.20f, 0.24f, 0.30f, 1.0f), AccentColor, 0.35f);
	const FLinearColor ActiveBeaconColor = bIsActiveToggleState
		? FLinearColor(0.18f, 0.96f, 0.52f, 1.0f)
		: AccentColor;
	const float BeaconEmissive = bPulseBeaconActive ? 2.50f : (bIsActiveToggleState ? 1.45f : 0.95f);

	FEGA_LevelVisualUtils::ApplyDynamicTintMaterial(BasePlinthMesh, PlinthColor, 0.75f, 0.0f);
	FEGA_LevelVisualUtils::ApplyDynamicTintMaterial(PillarColumnMesh, ColumnColor, 0.52f, 0.18f);
	FEGA_LevelVisualUtils::ApplyDynamicTintMaterial(ConsoleDeckMesh, AccentColor, 0.36f, 0.45f);
	FEGA_LevelVisualUtils::ApplyDynamicTintMaterial(StatusBeaconMesh, ActiveBeaconColor, 0.20f, BeaconEmissive);

	if (IsValid(StatusBeaconMesh))
	{
		const float OrbScale = bPulseBeaconActive ? 0.38f : 0.28f;
		StatusBeaconMesh->SetRelativeScale3D(FVector(OrbScale, OrbScale, OrbScale));
	}

	if (IsValid(TitleSignText))
	{
		FString CombinedLabel = PedestalTitle.ToString();
		if (!PromptHint.IsEmpty())
		{
			if (!CombinedLabel.IsEmpty()) CombinedLabel += TEXT("\n");
			CombinedLabel += PromptHint.ToString();
		}
		if (!CurrentStatusText.IsEmpty())
		{
			if (!CombinedLabel.IsEmpty()) CombinedLabel += TEXT("\n");
			CombinedLabel += CurrentStatusText.ToString();
		}

		TitleSignText->SetText(FText::FromString(CombinedLabel));
		TitleSignText->SetTextRenderColor(AccentColor.ToFColor(true));
		FEGA_LevelVisualUtils::ApplyChinese3DText(
			TitleSignText,
			22.0f,
			EHorizTextAligment::EHTA_Center,
			EVerticalTextAligment::EVRTA_TextCenter);
	}
}

// ================================================================================================
// AEGA_SandboxLocationAnchorActor
// ================================================================================================

AEGA_SandboxLocationAnchorActor::AEGA_SandboxLocationAnchorActor()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);
}

void AEGA_SandboxLocationAnchorActor::GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const
{
	TagContainer.AppendTags(AnchorLocationTags);
}

void AEGA_SandboxLocationAnchorActor::ConfigureLocationAnchor(
	FName InAnchorId,
	const FGameplayTagContainer& InLocationTags,
	const FString& OptionalAdditionalTag)
{
	AnchorId = InAnchorId;
	AnchorLocationTags = InLocationTags;

	if (!AnchorId.IsNone()) Tags.AddUnique(AnchorId);
	for (const FGameplayTag& LocTag : AnchorLocationTags)
	{
		if (!LocTag.IsValid()) continue;
		Tags.AddUnique(LocTag.GetTagName());
		FString Leaf;
		if (LocTag.ToString().Split(TEXT("."), nullptr, &Leaf, ESearchCase::IgnoreCase, ESearchDir::FromEnd))
		{
			Tags.AddUnique(FName(*Leaf));
		}
	}
	if (!OptionalAdditionalTag.IsEmpty()) Tags.AddUnique(FName(*OptionalAdditionalTag));
}

// ================================================================================================
// AEGA_SandboxSensoryPropActor
// ================================================================================================

AEGA_SandboxSensoryPropActor::AEGA_SandboxSensoryPropActor()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereFinder(TEXT("/Engine/BasicShapes/Sphere.Sphere"));

	PropBodyMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PropBodyMesh"));
	PropBodyMesh->SetupAttachment(SceneRoot);
	PropBodyMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 18.0f));
	PropBodyMesh->SetRelativeRotation(FRotator(90.0f, 0.0f, 15.0f));
	PropBodyMesh->SetRelativeScale3D(FVector(0.42f, 0.42f, 1.35f));
	PropBodyMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (CylinderFinder.Succeeded()) PropBodyMesh->SetStaticMesh(CylinderFinder.Object);

	PropAccentMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PropAccentMesh"));
	PropAccentMesh->SetupAttachment(SceneRoot);
	PropAccentMesh->SetRelativeLocation(FVector(58.0f, 0.0f, 20.0f));
	PropAccentMesh->SetRelativeScale3D(FVector(0.36f, 0.36f, 0.36f));
	PropAccentMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (SphereFinder.Succeeded()) PropAccentMesh->SetStaticMesh(SphereFinder.Object);

	PropSignText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("PropSignText"));
	PropSignText->SetupAttachment(SceneRoot);
	PropSignText->SetRelativeLocation(FVector(0.0f, 0.0f, 92.0f));
	PropSignText->SetWorldSize(22.0f);
	PropSignText->SetTextRenderColor(FColor(255, 110, 110));
	PropSignText->SetHorizontalAlignment(EHorizTextAligment::EHTA_Center);
	PropSignText->SetVerticalAlignment(EVerticalTextAligment::EVRTA_TextCenter);
	PropSignText->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	PerceptionStimuliSource = CreateDefaultSubobject<UAIPerceptionStimuliSourceComponent>(TEXT("PerceptionStimuliSource"));
}

void AEGA_SandboxSensoryPropActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AEGA_SandboxSensoryPropActor, bSensoryCueActive);
	DOREPLIFETIME(AEGA_SandboxSensoryPropActor, PropTintColor);
	DOREPLIFETIME(AEGA_SandboxSensoryPropActor, PropSignLabelText);
}

void AEGA_SandboxSensoryPropActor::BeginPlay()
{
	Super::BeginPlay();
	RefreshPropVisualAndPerceptionState();
}

void AEGA_SandboxSensoryPropActor::GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const
{
	if (!bSensoryCueActive) return;
	if (CueTag.IsValid()) TagContainer.AddTag(CueTag);
	TagContainer.AppendTags(PropTags);
}

bool AEGA_SandboxSensoryPropActor::DescribePerceivedSensoryCue(const AActor* /*ObserverActor*/, FEGA_PerceivedSensoryCue& OutCue) const
{
	if (!bSensoryCueActive || !CueTag.IsValid()) return false;

	OutCue.CueTag = CueTag;
	OutCue.SubjectId = SubjectId;
	OutCue.VictimId = VictimId;
	OutCue.LocationId = LocationId;
	OutCue.BaseSeverity01 = FMath::Clamp(BaseSeverity01, 0.0f, 1.0f);
	OutCue.bIsCorpseOrCrimeScene = bIsCorpseOrCrimeScene;
	return true;
}

void AEGA_SandboxSensoryPropActor::ConfigureSensoryProp(
	FGameplayTag InCueTag,
	FName InVictimId,
	FName InLocationId,
	bool bInIsCorpseOrCrimeScene,
	float InSeverity01,
	const FText& InSignText,
	const FLinearColor& InTintColor,
	bool bStartActive)
{
	CueTag = InCueTag;
	VictimId = InVictimId;
	LocationId = InLocationId;
	bIsCorpseOrCrimeScene = bInIsCorpseOrCrimeScene;
	BaseSeverity01 = FMath::Clamp(InSeverity01, 0.0f, 1.0f);
	PropTintColor = InTintColor;
	PropSignLabelText = InSignText;
	bSensoryCueActive = bStartActive;

	if (CueTag.IsValid())
	{
		PropTags.AddTag(CueTag);
		Tags.AddUnique(CueTag.GetTagName());
	}
	if (!VictimId.IsNone()) Tags.AddUnique(VictimId);
	if (!LocationId.IsNone()) Tags.AddUnique(LocationId);

	RefreshPropVisualAndPerceptionState();
	if (HasAuthority()) ForceNetUpdate();
}

void AEGA_SandboxSensoryPropActor::SetSensoryCueActive(bool bInActive)
{
	if (!HasAuthority()) return;
	if (bSensoryCueActive == bInActive) return;

	bSensoryCueActive = bInActive;
	RefreshPropVisualAndPerceptionState();
	ForceNetUpdate();
}

void AEGA_SandboxSensoryPropActor::OnRep_SensoryCueActive()
{
	RefreshPropVisualAndPerceptionState();
}

void AEGA_SandboxSensoryPropActor::RefreshPropVisualAndPerceptionState()
{
	SetActorHiddenInGame(!bSensoryCueActive);

	FEGA_LevelVisualUtils::ApplyDynamicTintMaterial(PropBodyMesh, PropTintColor, 0.65f, 0.12f);
	FEGA_LevelVisualUtils::ApplyDynamicTintMaterial(PropAccentMesh, FLinearColor(0.86f, 0.10f, 0.12f, 1.0f), 0.35f, 0.45f);

	if (IsValid(PropSignText) && !PropSignLabelText.IsEmpty())
	{
		PropSignText->SetText(PropSignLabelText);
		FEGA_LevelVisualUtils::ApplyChinese3DText(
			PropSignText,
			22.0f,
			EHorizTextAligment::EHTA_Center,
			EVerticalTextAligment::EVRTA_TextCenter);
	}

	if (!IsValid(PerceptionStimuliSource)) return;
	if (bSensoryCueActive)
	{
		PerceptionStimuliSource->RegisterForSense(UAISense_Sight::StaticClass());
	}
	else
	{
		PerceptionStimuliSource->UnregisterFromSense(UAISense_Sight::StaticClass());
	}
}

// ================================================================================================
// AEGA_SandboxSmartObjectPropActor (Zone 6 Real UE 5.9 SmartObject Showcase Props)
// ================================================================================================

AEGA_SandboxSmartObjectPropActor::AEGA_SandboxSmartObjectPropActor()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	SmartObjectComponent = CreateDefaultSubobject<USmartObjectComponent>(TEXT("SmartObjectComponent"));
	SmartObjectComponent->SetupAttachment(SceneRoot);

	AffordanceComponent = CreateDefaultSubobject<UEGA_SmartObjectAffordanceComponent>(TEXT("AffordanceComponent"));

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereFinder(TEXT("/Engine/BasicShapes/Sphere.Sphere"));

	BasePropMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BasePropMesh"));
	BasePropMesh->SetupAttachment(SceneRoot);
	BasePropMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	BasePropMesh->SetCollisionObjectType(ECC_WorldStatic);
	BasePropMesh->SetCollisionResponseToAllChannels(ECR_Block);
	BasePropMesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	if (CubeFinder.Succeeded()) BasePropMesh->SetStaticMesh(CubeFinder.Object);

	AccentPropMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("AccentPropMesh"));
	AccentPropMesh->SetupAttachment(SceneRoot);
	AccentPropMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	AccentPropMesh->SetCollisionObjectType(ECC_WorldStatic);
	AccentPropMesh->SetCollisionResponseToAllChannels(ECR_Block);
	AccentPropMesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	if (CubeFinder.Succeeded()) AccentPropMesh->SetStaticMesh(CubeFinder.Object);

	StatusBeaconMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("StatusBeaconMesh"));
	StatusBeaconMesh->SetupAttachment(SceneRoot);
	StatusBeaconMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 165.0f));
	StatusBeaconMesh->SetRelativeScale3D(FVector(0.26f, 0.26f, 0.26f));
	StatusBeaconMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (SphereFinder.Succeeded()) StatusBeaconMesh->SetStaticMesh(SphereFinder.Object);

	StatusLabelText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("StatusLabelText"));
	StatusLabelText->SetupAttachment(SceneRoot);
	StatusLabelText->SetRelativeLocation(FVector(0.0f, 0.0f, 205.0f));
	StatusLabelText->SetTextRenderColor(FColor(240, 246, 255));
}

void AEGA_SandboxSmartObjectPropActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AEGA_SandboxSmartObjectPropActor, PropKind);
	DOREPLIFETIME(AEGA_SandboxSmartObjectPropActor, PropTintColor);
}

void AEGA_SandboxSmartObjectPropActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	RefreshPropVisuals();
}

void AEGA_SandboxSmartObjectPropActor::BeginPlay()
{
	Super::BeginPlay();

	if (IsValid(AffordanceComponent) && !AffordanceStateHandle.IsValid())
	{
		AffordanceStateHandle = AffordanceComponent->OnAffordanceStateChanged.AddUObject(
			this,
			&AEGA_SandboxSmartObjectPropActor::RefreshPropVisuals);
	}
	RefreshPropVisuals();
}

void AEGA_SandboxSmartObjectPropActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (IsValid(AffordanceComponent) && AffordanceStateHandle.IsValid())
	{
		AffordanceComponent->OnAffordanceStateChanged.Remove(AffordanceStateHandle);
		AffordanceStateHandle.Reset();
	}

	Super::EndPlay(EndPlayReason);
}

void AEGA_SandboxSmartObjectPropActor::ConfigureSmartObjectProp(
	EEGA_ShowcaseSmartObjectKind InKind,
	FName InObjectId,
	const FText& InDisplayName,
	FGameplayTag InInteractableTag,
	const TArray<FName>& InSupportedActions,
	EEGA_NPCPosture InTargetPosture,
	const FGameplayTagContainer& InRequiredKnowledgeTags,
	const FText& InRestrictedProfessionLabel,
	bool bInRequireSlotClaim,
	const FLinearColor& InTintColor)
{
	PropKind = InKind;
	PropTintColor = InTintColor;

	if (IsValid(AffordanceComponent))
	{
		AffordanceComponent->ObjectId = InObjectId;
		AffordanceComponent->DisplayName = InDisplayName;
		AffordanceComponent->InteractableTag = InInteractableTag;
		AffordanceComponent->SupportedActions = InSupportedActions;
		AffordanceComponent->TargetPosture = InTargetPosture;
		AffordanceComponent->RequiredKnowledgeTags = InRequiredKnowledgeTags;
		AffordanceComponent->RestrictedProfessionLabel = InRestrictedProfessionLabel;
		AffordanceComponent->bRequireSmartObjectSlotClaim = bInRequireSlotClaim;

		switch (PropKind)
		{
		case EEGA_ShowcaseSmartObjectKind::Chair:
			AffordanceComponent->SlotApproachOffset = FVector(45.0f, 0.0f, 0.0f);
			AffordanceComponent->SlotApproachRotation = FRotator(0.0f, 0.0f, 0.0f);
			break;
		case EEGA_ShowcaseSmartObjectKind::Bed:
			AffordanceComponent->SlotApproachOffset = FVector(0.0f, 85.0f, 0.0f);
			AffordanceComponent->SlotApproachRotation = FRotator(0.0f, -90.0f, 0.0f);
			break;
		case EEGA_ShowcaseSmartObjectKind::Door:
			AffordanceComponent->SlotApproachOffset = FVector(110.0f, 0.0f, 0.0f);
			AffordanceComponent->SlotApproachRotation = FRotator(0.0f, 180.0f, 0.0f);
			break;
		case EEGA_ShowcaseSmartObjectKind::Workbench:
		default:
			AffordanceComponent->SlotApproachOffset = FVector(105.0f, 0.0f, 0.0f);
			AffordanceComponent->SlotApproachRotation = FRotator(0.0f, 180.0f, 0.0f);
			break;
		}

		AffordanceComponent->EnsureRuntimeSmartObjectRegistered();
	}

	if (!InObjectId.IsNone()) Tags.AddUnique(InObjectId);
	if (InInteractableTag.IsValid()) Tags.AddUnique(InInteractableTag.GetTagName());

	RefreshPropVisuals();
	if (HasAuthority()) ForceNetUpdate();
}

void AEGA_SandboxSmartObjectPropActor::OnRep_PropConfig()
{
	RefreshPropVisuals();
}

void AEGA_SandboxSmartObjectPropActor::RefreshPropVisuals()
{
	const bool bIsLocked = IsValid(AffordanceComponent) && AffordanceComponent->bIsLocked;
	const bool bIsOpen = IsValid(AffordanceComponent) && AffordanceComponent->bIsOpen;
	const bool bIsOccupied = IsValid(AffordanceComponent) && AffordanceComponent->IsOccupied();
	const bool bIsRestricted = IsValid(AffordanceComponent) && !AffordanceComponent->RequiredKnowledgeTags.IsEmpty();

	FLinearColor AccentColor = PropTintColor * 1.25f;
	AccentColor.A = 1.0f;

	if (IsValid(BasePropMesh) && IsValid(AccentPropMesh))
	{
		switch (PropKind)
		{
		case EEGA_ShowcaseSmartObjectKind::Chair:
			BasePropMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 28.0f));
			BasePropMesh->SetRelativeRotation(FRotator::ZeroRotator);
			BasePropMesh->SetRelativeScale3D(FVector(0.68f, 1.50f, 0.14f));
			AccentPropMesh->SetRelativeLocation(FVector(-32.0f, 0.0f, 66.0f));
			AccentPropMesh->SetRelativeRotation(FRotator::ZeroRotator);
			AccentPropMesh->SetRelativeScale3D(FVector(0.14f, 1.50f, 0.72f));
			AccentPropMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			break;

		case EEGA_ShowcaseSmartObjectKind::Bed:
			BasePropMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 26.0f));
			BasePropMesh->SetRelativeRotation(FRotator::ZeroRotator);
			BasePropMesh->SetRelativeScale3D(FVector(2.10f, 1.15f, 0.44f));
			AccentPropMesh->SetRelativeLocation(FVector(-76.0f, 0.0f, 54.0f));
			AccentPropMesh->SetRelativeRotation(FRotator::ZeroRotator);
			AccentPropMesh->SetRelativeScale3D(FVector(0.42f, 0.96f, 0.18f));
			AccentColor = FLinearColor(0.88f, 0.88f, 0.94f, 1.0f);
			AccentPropMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			break;

		case EEGA_ShowcaseSmartObjectKind::Door:
			// Archway frame on base mesh; rotating wooden door leaf on AccentPropMesh
			BasePropMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 225.0f));
			BasePropMesh->SetRelativeRotation(FRotator::ZeroRotator);
			BasePropMesh->SetRelativeScale3D(FVector(0.32f, 1.75f, 0.24f));
			AccentPropMesh->SetRelativeLocation(bIsOpen ? FVector(75.0f, -68.0f, 110.0f) : FVector(0.0f, 0.0f, 110.0f));
			AccentPropMesh->SetRelativeRotation(FRotator(0.0f, bIsOpen ? 88.0f : 0.0f, 0.0f));
			AccentPropMesh->SetRelativeScale3D(FVector(0.16f, 1.48f, 2.10f));
			AccentPropMesh->SetCollisionEnabled(bIsOpen ? ECollisionEnabled::NoCollision : ECollisionEnabled::QueryAndPhysics);
			AccentColor = bIsLocked
				? FLinearColor(0.55f, 0.14f, 0.14f, 1.0f)
				: (bIsOpen ? FLinearColor(0.24f, 0.56f, 0.34f, 1.0f) : FLinearColor(0.46f, 0.30f, 0.16f, 1.0f));
			break;

		case EEGA_ShowcaseSmartObjectKind::Workbench:
		default:
			BasePropMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 44.0f));
			BasePropMesh->SetRelativeRotation(FRotator::ZeroRotator);
			BasePropMesh->SetRelativeScale3D(FVector(1.05f, 1.95f, 0.88f));
			AccentPropMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 102.0f));
			AccentPropMesh->SetRelativeRotation(FRotator::ZeroRotator);
			AccentPropMesh->SetRelativeScale3D(FVector(0.55f, 0.85f, 0.32f));
			AccentColor = FLinearColor(0.54f, 0.32f, 0.88f, 1.0f);
			AccentPropMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			break;
		}

		FEGA_LevelVisualUtils::ApplyDynamicTintMaterial(BasePropMesh, PropTintColor, 0.65f, 0.08f);
		FEGA_LevelVisualUtils::ApplyDynamicTintMaterial(AccentPropMesh, AccentColor, 0.45f, bIsRestricted ? 0.35f : 0.12f);
	}

	FLinearColor BeaconColor = FLinearColor(0.14f, 0.86f, 0.44f, 1.0f);
	if (bIsLocked)
	{
		BeaconColor = FLinearColor(0.95f, 0.18f, 0.22f, 1.0f);
	}
	else if (bIsOccupied)
	{
		BeaconColor = FLinearColor(0.96f, 0.68f, 0.14f, 1.0f);
	}
	else if (bIsRestricted)
	{
		BeaconColor = FLinearColor(0.68f, 0.36f, 0.98f, 1.0f);
	}
	else if (PropKind == EEGA_ShowcaseSmartObjectKind::Door && !bIsOpen)
	{
		BeaconColor = FLinearColor(0.20f, 0.66f, 0.96f, 1.0f);
	}

	if (IsValid(StatusBeaconMesh))
	{
		const float BeaconZ = (PropKind == EEGA_ShowcaseSmartObjectKind::Door) ? 268.0f : 165.0f;
		StatusBeaconMesh->SetRelativeLocation(FVector(0.0f, 0.0f, BeaconZ));
		FEGA_LevelVisualUtils::ApplyDynamicTintMaterial(StatusBeaconMesh, BeaconColor, 0.15f, 1.65f);
	}

	if (IsValid(StatusLabelText) && IsValid(AffordanceComponent))
	{
		const FString LabelTitle = !AffordanceComponent->DisplayName.IsEmpty()
			? AffordanceComponent->DisplayName.ToString()
			: AffordanceComponent->GetInteractablePortId().ToString();

		FString AccessBadge = TEXT("[通用]");
		if (bIsRestricted)
		{
			const FString ProfText = !AffordanceComponent->RestrictedProfessionLabel.IsEmpty()
				? AffordanceComponent->RestrictedProfessionLabel.ToString()
				: TEXT("专职认证");
			AccessBadge = FString::Printf(TEXT("[专职受限: 需%s]"), *ProfText);
		}

		FString StateLine;
		if (bIsLocked)
		{
			StateLine = TEXT("状态: 已上锁");
		}
		else if (PropKind == EEGA_ShowcaseSmartObjectKind::Door)
		{
			StateLine = bIsOpen ? TEXT("状态: 已开启") : TEXT("状态: 已关闭");
		}
		else if (bIsOccupied)
		{
			StateLine = FString::Printf(TEXT("状态: 占用中 (%s)"), *AffordanceComponent->CurrentOccupantId.ToString());
		}
		else
		{
			StateLine = TEXT("状态: 空闲 (UE SmartObject)");
		}

		const float LabelZ = (PropKind == EEGA_ShowcaseSmartObjectKind::Door) ? 310.0f : 210.0f;
		StatusLabelText->SetRelativeLocation(FVector(0.0f, 0.0f, LabelZ));
		StatusLabelText->SetText(FText::FromString(FString::Printf(TEXT("%s %s\n%s"), *LabelTitle, *AccessBadge, *StateLine)));
		FEGA_LevelVisualUtils::ApplyChinese3DText(
			StatusLabelText,
			22.0f,
			EHorizTextAligment::EHTA_Center,
			EVerticalTextAligment::EVRTA_TextCenter);
	}
}
