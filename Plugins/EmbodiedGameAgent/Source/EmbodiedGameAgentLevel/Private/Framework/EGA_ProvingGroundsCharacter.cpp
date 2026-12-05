// Copyright Cooker Project. All Rights Reserved.

#include "Framework/EGA_ProvingGroundsCharacter.h"

#include "Actors/EGA_TavernSandboxActors.h"
#include "Animation/Skeleton.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/EGA_PlayerDialogueComponent.h"
#include "Components/EGA_SensoryTranscriberComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/EGA_SandboxArenaManager.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/SpringArmComponent.h"
#include "Misc/PackageName.h"
#include "Net/UnrealNetwork.h"
#include "Perception/AIPerceptionStimuliSourceComponent.h"
#include "Perception/AISense_Hearing.h"
#include "Perception/AISense_Sight.h"
#include "TimerManager.h"
#include "Types/EGA_Tags.h"
#include "UObject/ConstructorHelpers.h"
#include "Utils/EGA_LevelVisualUtils.h"

AEGA_ProvingGroundsCharacter::AEGA_ProvingGroundsCharacter()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	SetReplicateMovement(true);

	GetCapsuleComponent()->InitCapsuleSize(42.0f, 92.0f);
	GetCapsuleComponent()->SetCollisionProfileName(TEXT("Pawn"));

	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = true;
	bUseControllerRotationRoll = false;

	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->bOrientRotationToMovement = false;
		MoveComp->RotationRate = FRotator(0.0f, 540.0f, 0.0f);
		MoveComp->MaxWalkSpeed = 560.0f;
		MoveComp->JumpZVelocity = 520.0f;
		MoveComp->AirControl = 0.35f;
	}

	if (USkeletalMeshComponent* SkelMesh = GetMesh())
	{
		SkelMesh->SetRelativeLocation(FVector(0.0f, 0.0f, -92.0f));
		SkelMesh->SetRelativeRotation(FRotator(0.0f, -90.0f, 0.0f));
	}

	CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
	CameraBoom->SetupAttachment(RootComponent);
	CameraBoom->TargetArmLength = 290.0f;
	CameraBoom->SocketOffset = FVector(0.0f, 48.0f, 52.0f);
	CameraBoom->bUsePawnControlRotation = true;
	CameraBoom->bEnableCameraLag = true;
	CameraBoom->CameraLagSpeed = 15.0f;

	FollowCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FollowCamera"));
	FollowCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
	FollowCamera->bUsePawnControlRotation = false;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereFinder(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> ConeFinder(TEXT("/Engine/BasicShapes/Cone.Cone"));

	PlayerTorsoMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PlayerTorsoMesh"));
	PlayerTorsoMesh->SetupAttachment(RootComponent);
	PlayerTorsoMesh->SetRelativeLocation(FVector(0.0f, 0.0f, -18.0f));
	PlayerTorsoMesh->SetRelativeScale3D(FVector(0.58f, 0.44f, 0.98f));
	PlayerTorsoMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (CylinderFinder.Succeeded()) PlayerTorsoMesh->SetStaticMesh(CylinderFinder.Object);

	PlayerHeadMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PlayerHeadMesh"));
	PlayerHeadMesh->SetupAttachment(RootComponent);
	PlayerHeadMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 54.0f));
	PlayerHeadMesh->SetRelativeScale3D(FVector(0.42f, 0.42f, 0.44f));
	PlayerHeadMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (SphereFinder.Succeeded()) PlayerHeadMesh->SetStaticMesh(SphereFinder.Object);

	RedCloakMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("RedCloakMesh"));
	RedCloakMesh->SetupAttachment(RootComponent);
	RedCloakMesh->SetRelativeLocation(FVector(-12.0f, 0.0f, -10.0f));
	RedCloakMesh->SetRelativeScale3D(FVector(0.76f, 0.68f, 1.18f));
	RedCloakMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	RedCloakMesh->SetVisibility(false);
	if (ConeFinder.Succeeded()) RedCloakMesh->SetStaticMesh(ConeFinder.Object);

	MaskHoodMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("MaskHoodMesh"));
	MaskHoodMesh->SetupAttachment(RootComponent);
	MaskHoodMesh->SetRelativeLocation(FVector(2.0f, 0.0f, 56.0f));
	MaskHoodMesh->SetRelativeScale3D(FVector(0.50f, 0.50f, 0.52f));
	MaskHoodMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	MaskHoodMesh->SetVisibility(false);
	if (SphereFinder.Succeeded()) MaskHoodMesh->SetStaticMesh(SphereFinder.Object);

	BloodyDaggerMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BloodyDaggerMesh"));
	BloodyDaggerMesh->SetupAttachment(RootComponent);
	BloodyDaggerMesh->SetRelativeLocation(FVector(46.0f, 28.0f, 12.0f));
	BloodyDaggerMesh->SetRelativeRotation(FRotator(-65.0f, 0.0f, 0.0f));
	BloodyDaggerMesh->SetRelativeScale3D(FVector(0.11f, 0.11f, 0.52f));
	BloodyDaggerMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	BloodyDaggerMesh->SetVisibility(false);
	if (ConeFinder.Succeeded()) BloodyDaggerMesh->SetStaticMesh(ConeFinder.Object);

	PerceptionStimuliSource = CreateDefaultSubobject<UAIPerceptionStimuliSourceComponent>(TEXT("PerceptionStimuliSource"));
	Tags.AddUnique(TEXT("Player"));
}

void AEGA_ProvingGroundsCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AEGA_ProvingGroundsCharacter, bIsDisguiseEquipped);
	DOREPLIFETIME(AEGA_ProvingGroundsCharacter, bIsBloodyDaggerPresented);
}

void AEGA_ProvingGroundsCharacter::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	RebuildGameplayTagContainers();
	RefreshPlayerVisualMeshes();
}

void AEGA_ProvingGroundsCharacter::BeginPlay()
{
	Super::BeginPlay();

	if (IsValid(PerceptionStimuliSource))
	{
		PerceptionStimuliSource->RegisterForSense(UAISense_Sight::StaticClass());
		PerceptionStimuliSource->RegisterForSense(UAISense_Hearing::StaticClass());
	}

	if (USkeletalMeshComponent* SkelMesh = GetMesh(); IsValid(SkelMesh) && !SkelMesh->GetSkeletalMeshAsset())
	{
		static const TCHAR* CandidateMannyPaths[] =
		{
			TEXT("/GASP/GASP/Characters/UE5_Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple"),
			TEXT("/GASP/GASP/Characters/UE5_Mannequins/Meshes/SKM_Manny.SKM_Manny"),
			TEXT("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple")
		};

		for (const TCHAR* CandidatePathStr : CandidateMannyPaths)
		{
			const FSoftObjectPath CandidatePath(CandidatePathStr);
			if (!FPackageName::DoesPackageExist(CandidatePath.GetLongPackageName())) continue;

			if (USkeletalMesh* AlreadyLoaded = Cast<USkeletalMesh>(CandidatePath.ResolveObject());
				IsValid(AlreadyLoaded) && IsValid(AlreadyLoaded->GetSkeleton()))
			{
				SkelMesh->SetSkeletalMeshAsset(AlreadyLoaded);
				if (IsValid(PlayerTorsoMesh)) PlayerTorsoMesh->SetVisibility(false);
				if (IsValid(PlayerHeadMesh)) PlayerHeadMesh->SetVisibility(false);
				break;
			}

			if (UAssetManager::IsInitialized() && !IsRunningCommandlet())
			{
				TWeakObjectPtr<AEGA_ProvingGroundsCharacter> WeakThis(this);
				MannyMeshLoadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(
					CandidatePath,
					FStreamableDelegate::CreateLambda([WeakThis, CandidatePath]()
					{
						AEGA_ProvingGroundsCharacter* StrongThis = WeakThis.Get();
						if (!IsValid(StrongThis)) return;
						USkeletalMeshComponent* TargetMesh = StrongThis->GetMesh();
						if (!IsValid(TargetMesh) || TargetMesh->GetSkeletalMeshAsset()) return;
						if (USkeletalMesh* LoadedManny = Cast<USkeletalMesh>(CandidatePath.ResolveObject());
							IsValid(LoadedManny) && IsValid(LoadedManny->GetSkeleton()))
						{
							TargetMesh->SetSkeletalMeshAsset(LoadedManny);
							StrongThis->RefreshPlayerVisualMeshes();
						}
					}));
			}
			break;
		}
	}

	RebuildGameplayTagContainers();
	RefreshPlayerVisualMeshes();
	ScanNearestInteractable();
}

void AEGA_ProvingGroundsCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (MannyMeshLoadHandle.IsValid())
	{
		MannyMeshLoadHandle->CancelHandle();
		MannyMeshLoadHandle.Reset();
	}
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(VerbStimulusTimerHandle);
	}
	Super::EndPlay(EndPlayReason);
}

void AEGA_ProvingGroundsCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (IsValid(CameraBoom))
	{
		const float TargetArm = bDialogueCloseUpView ? 155.0f : 290.0f;
		const FVector TargetOffset = bDialogueCloseUpView ? FVector(0.0f, 58.0f, 62.0f) : FVector(0.0f, 48.0f, 52.0f);
		CameraBoom->TargetArmLength = FMath::FInterpTo(CameraBoom->TargetArmLength, TargetArm, DeltaSeconds, 9.0f);
		CameraBoom->SocketOffset = FMath::VInterpTo(CameraBoom->SocketOffset, TargetOffset, DeltaSeconds, 9.0f);
	}

	ScanNearestInteractable();
}

void AEGA_ProvingGroundsCharacter::SetDisguiseEquipped(bool bEquip)
{
	if (!HasAuthority())
	{
		Server_SetDisguiseEquipped(bEquip);
		return;
	}

	bIsDisguiseEquipped = bEquip;
	RebuildGameplayTagContainers();
	RefreshPlayerVisualMeshes();

	if (AEGA_SandboxArenaManager* Arena = AEGA_SandboxArenaManager::Get(this))
	{
		Arena->SyncPlayerShowcaseState(bIsDisguiseEquipped, bIsBloodyDaggerPresented, this);
	}

	ForceNetUpdate();
}

void AEGA_ProvingGroundsCharacter::Server_SetDisguiseEquipped_Implementation(bool bEquip)
{
	SetDisguiseEquipped(bEquip);
}

void AEGA_ProvingGroundsCharacter::SetBloodyDaggerPresented(bool bPresent)
{
	if (!HasAuthority())
	{
		Server_SetBloodyDaggerPresented(bPresent);
		return;
	}

	bIsBloodyDaggerPresented = bPresent;
	RebuildGameplayTagContainers();
	RefreshPlayerVisualMeshes();

	if (AEGA_SandboxArenaManager* Arena = AEGA_SandboxArenaManager::Get(this))
	{
		Arena->SyncPlayerShowcaseState(bIsDisguiseEquipped, bIsBloodyDaggerPresented, this);
	}

	ForceNetUpdate();
}

void AEGA_ProvingGroundsCharacter::Server_SetBloodyDaggerPresented_Implementation(bool bPresent)
{
	SetBloodyDaggerPresented(bPresent);
}

void AEGA_ProvingGroundsCharacter::OnRep_DisguiseEquipped()
{
	RebuildGameplayTagContainers();
	RefreshPlayerVisualMeshes();
}

void AEGA_ProvingGroundsCharacter::OnRep_BloodyDaggerPresented()
{
	RebuildGameplayTagContainers();
	RefreshPlayerVisualMeshes();
}

void AEGA_ProvingGroundsCharacter::RebuildGameplayTagContainers()
{
	const FName DisguisedTagName = EGA_Tags::State_Disguised.GetTag().GetTagName();
	const FName HoodTagName = EGA_Tags::Appearance_MaskHood.GetTag().GetTagName();
	const FName CloakTagName = EGA_Tags::Appearance_RedCloak.GetTag().GetTagName();

	ActiveAppearanceTags.Reset();
	ActiveStateTags.Reset();
	Tags.Remove(DisguisedTagName);
	Tags.Remove(HoodTagName);
	Tags.Remove(CloakTagName);

	if (bIsDisguiseEquipped)
	{
		ActiveAppearanceTags.AddTag(EGA_Tags::Appearance_MaskHood);
		ActiveAppearanceTags.AddTag(EGA_Tags::Appearance_RedCloak);
		ActiveStateTags.AddTag(EGA_Tags::State_Disguised);
		Tags.AddUnique(DisguisedTagName);
		Tags.AddUnique(HoodTagName);
		Tags.AddUnique(CloakTagName);
	}

	if (bIsBloodyDaggerPresented)
	{
		ActiveStateTags.AddTag(EGA_Tags::State_Bloodstained);
	}

	if (bHasActiveWitnessableVerb && ActiveWitnessableVerbTag.IsValid())
	{
		ActiveStateTags.AddTag(ActiveWitnessableVerbTag);
	}
}

void AEGA_ProvingGroundsCharacter::RefreshPlayerVisualMeshes()
{
	const bool bHasSkeletalBody = (IsValid(GetMesh()) && GetMesh()->GetSkeletalMeshAsset() != nullptr);

	if (IsValid(PlayerTorsoMesh))
	{
		PlayerTorsoMesh->SetVisibility(!bHasSkeletalBody);
		FEGA_LevelVisualUtils::ApplyDynamicTintMaterial(
			PlayerTorsoMesh,
			bIsDisguiseEquipped
				? FLinearColor(0.55f, 0.08f, 0.14f, 1.0f)
				: FLinearColor(0.16f, 0.44f, 0.78f, 1.0f),
			0.55f,
			0.05f);
	}

	if (IsValid(PlayerHeadMesh))
	{
		PlayerHeadMesh->SetVisibility(!bHasSkeletalBody);
		FEGA_LevelVisualUtils::ApplyDynamicTintMaterial(
			PlayerHeadMesh,
			FLinearColor(0.86f, 0.72f, 0.60f, 1.0f),
			0.65f,
			0.0f);
	}

	if (IsValid(RedCloakMesh))
	{
		RedCloakMesh->SetVisibility(bIsDisguiseEquipped);
		FEGA_LevelVisualUtils::ApplyDynamicTintMaterial(
			RedCloakMesh,
			FLinearColor(0.78f, 0.06f, 0.12f, 1.0f),
			0.48f,
			0.35f);
	}

	if (IsValid(MaskHoodMesh))
	{
		MaskHoodMesh->SetVisibility(bIsDisguiseEquipped);
		FEGA_LevelVisualUtils::ApplyDynamicTintMaterial(
			MaskHoodMesh,
			FLinearColor(0.14f, 0.05f, 0.08f, 1.0f),
			0.42f,
			0.18f);
	}

	if (IsValid(BloodyDaggerMesh))
	{
		BloodyDaggerMesh->SetVisibility(bIsBloodyDaggerPresented);
		FEGA_LevelVisualUtils::ApplyDynamicTintMaterial(
			BloodyDaggerMesh,
			FLinearColor(0.92f, 0.14f, 0.22f, 1.0f),
			0.22f,
			1.15f);
	}
}

FName AEGA_ProvingGroundsCharacter::ResolvePerceivedIdentityKey(FName BaseSubjectKey) const
{
	const FName EffectiveBase = BaseSubjectKey.IsNone() ? FName(TEXT("Player")) : BaseSubjectKey;
	return UEGA_SensoryTranscriberComponent::ResolvePerceivedSubjectIdentity(
		EffectiveBase,
		ActiveAppearanceTags,
		ActiveStateTags,
		bIsDisguiseEquipped).PerceivedSubjectKey;
}

void AEGA_ProvingGroundsCharacter::SetDialogueCloseUpView(bool bEnableCloseUp)
{
	bDialogueCloseUpView = bEnableCloseUp;
}

void AEGA_ProvingGroundsCharacter::ToggleCameraView()
{
	bDialogueCloseUpView = !bDialogueCloseUpView;
}

AActor* AEGA_ProvingGroundsCharacter::ScanNearestInteractable()
{
	UWorld* WorldPtr = GetWorld();
	if (!WorldPtr)
	{
		FocusedInteractableActor.Reset();
		return nullptr;
	}

	const FVector Origin = GetActorLocation();
	const FRotator ViewRot = IsValid(Controller) ? Controller->GetControlRotation() : GetActorRotation();
	const FVector ViewForward = ViewRot.Vector().GetSafeNormal2D();
	const float MaxDistCm = FMath::Max(80.0f, InteractionScanRadiusCm);
	const float MaxDistSq = FMath::Square(MaxDistCm);

	AActor* BestCandidate = nullptr;
	float BestScore = -1.0e9f;

	auto EvaluateCandidate = [&](AActor* Candidate)
	{
		if (!IsValid(Candidate) || Candidate == this) return;
		const FVector Delta = Candidate->GetActorLocation() - Origin;
		const float DistSq = Delta.SizeSquared2D();
		if (DistSq > MaxDistSq) return;

		const float Dist = FMath::Sqrt(DistSq);
		const FVector Dir2D = Delta.GetSafeNormal2D();
		const float FacingDot = ViewForward.IsNearlyZero() ? 1.0f : FVector::DotProduct(ViewForward, Dir2D);
		if (FacingDot < -0.25f && Dist > 165.0f) return;

		const float Proximity01 = 1.0f - FMath::Clamp(Dist / MaxDistCm, 0.0f, 1.0f);
		const float Score = FacingDot * 1.35f + Proximity01 * 1.15f;
		if (Score > BestScore)
		{
			BestScore = Score;
			BestCandidate = Candidate;
		}
	};

	for (TActorIterator<AEGA_TavernNPCCharacter> It(WorldPtr); It; ++It)
	{
		EvaluateCandidate(*It);
	}
	for (TActorIterator<AEGA_InteractivePedestalActor> It(WorldPtr); It; ++It)
	{
		EvaluateCandidate(*It);
	}

	FocusedInteractableActor = BestCandidate;
	return BestCandidate;
}

AEGA_TavernNPCCharacter* AEGA_ProvingGroundsCharacter::GetFocusedNPC() const
{
	return Cast<AEGA_TavernNPCCharacter>(FocusedInteractableActor.Get());
}

AEGA_InteractivePedestalActor* AEGA_ProvingGroundsCharacter::GetFocusedPedestal() const
{
	return Cast<AEGA_InteractivePedestalActor>(FocusedInteractableActor.Get());
}

FText AEGA_ProvingGroundsCharacter::GetInteractionPromptText() const
{
	if (const AEGA_TavernNPCCharacter* NPC = GetFocusedNPC())
	{
		const FString Msg = FString::Printf(
			TEXT("[F] 与 %s 展开具身对话 (锁定右侧大脑 X-Ray 透视镜)"),
			*NPC->GetEffectiveRoleTitleText().ToString());
		return FText::FromString(Msg);
	}

	if (const AEGA_InteractivePedestalActor* Pedestal = GetFocusedPedestal())
	{
		const FString Msg = FString::Printf(
			TEXT("[F] 触发实验台 %s — %s"),
			*Pedestal->GetPedestalTitle().ToString(),
			*Pedestal->GetPromptHint().ToString());
		return FText::FromString(Msg);
	}

	return FText::GetEmpty();
}

void AEGA_ProvingGroundsCharacter::GetActiveAppearanceTags(FGameplayTagContainer& OutAppearanceTags) const
{
	OutAppearanceTags = ActiveAppearanceTags;
}

bool AEGA_ProvingGroundsCharacter::HasItem(FName ItemId, int32 MinQuantity) const
{
	if (ItemId.IsNone() || MinQuantity <= 0) return false;
	return GetItemQuantity(ItemId) >= MinQuantity;
}

int32 AEGA_ProvingGroundsCharacter::GetItemQuantity(FName ItemId) const
{
	if (ItemId == TEXT("Bloody_Silver_Dagger")) return bIsBloodyDaggerPresented ? 1 : 0;
	const int32* Found = ReceivedPlayerItems.Find(ItemId);
	return Found ? *Found : 0;
}

bool AEGA_ProvingGroundsCharacter::AddPlayerItemAuthoritative(FName ItemId, int32 Quantity)
{
	if (!HasAuthority() || ItemId.IsNone() || Quantity <= 0) return false;
	if (ItemId == TEXT("Bloody_Silver_Dagger"))
	{
		SetBloodyDaggerPresented(true);
		return true;
	}
	int32& CurrentQty = ReceivedPlayerItems.FindOrAdd(ItemId);
	CurrentQty += Quantity;
	return true;
}

bool AEGA_ProvingGroundsCharacter::TransferOrGiftItem(AActor* TargetRecipient, FName ItemId, int32 Quantity)
{
	if (!HasAuthority() || ItemId.IsNone() || Quantity <= 0) return false;

	if (ItemId == TEXT("Bloody_Silver_Dagger"))
	{
		if (!bIsBloodyDaggerPresented || Quantity != 1) return false;
		SetBloodyDaggerPresented(false);
		return true;
	}

	int32* CurrentQty = ReceivedPlayerItems.Find(ItemId);
	if (!CurrentQty || *CurrentQty < Quantity) return false;

	*CurrentQty -= Quantity;
	if (*CurrentQty <= 0) ReceivedPlayerItems.Remove(ItemId);

	if (AEGA_ProvingGroundsCharacter* RecipientChar = Cast<AEGA_ProvingGroundsCharacter>(TargetRecipient);
		IsValid(RecipientChar) && RecipientChar != this)
	{
		RecipientChar->AddPlayerItemAuthoritative(ItemId, Quantity);
	}
	return true;
}

float AEGA_ProvingGroundsCharacter::QueryItemBaseCost(FName ItemId) const
{
	if (ItemId == TEXT("Bloody_Silver_Dagger")) return 150.0f;
	return 0.0f;
}

bool AEGA_ProvingGroundsCharacter::GetHeldEvidenceDescriptor(FEGA_HeldEvidenceDescriptor& OutDescriptor) const
{
	if (!bIsBloodyDaggerPresented)
	{
		OutDescriptor = FEGA_HeldEvidenceDescriptor();
		return false;
	}

	OutDescriptor = UEGA_ShowcaseWorldPortProvider::MakeBloodySilverDaggerDescriptor();
	return true;
}

void AEGA_ProvingGroundsCharacter::GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const
{
	TagContainer.AppendTags(ActiveAppearanceTags);
	TagContainer.AppendTags(ActiveStateTags);
}

bool AEGA_ProvingGroundsCharacter::DescribePerceivedSensoryCue(const AActor* /*ObserverActor*/, FEGA_PerceivedSensoryCue& OutCue) const
{
	if (!bHasActiveWitnessableVerb || !ActiveWitnessableVerbTag.IsValid()) return false;

	FName CanonicalTrueSubjectId = TEXT("Player");
	if (const AController* OwningCtrl = GetController(); IsValid(OwningCtrl))
	{
		if (const UEGA_PlayerDialogueComponent* DialogueComp = OwningCtrl->FindComponentByClass<UEGA_PlayerDialogueComponent>();
			IsValid(DialogueComp))
		{
			const FName ControllerKey = DialogueComp->ResolveCanonicalServerSubjectKey();
			if (!ControllerKey.IsNone()) CanonicalTrueSubjectId = ControllerKey;
		}
	}

	OutCue.CueTag = ActiveWitnessableVerbTag;
	// Always supply the true subject key here so `UEGA_SensoryTranscriberComponent::ResolvePerceivedSubjectIdentityFromActor`
	// applies anti-omniscience disguise masking ONLY when the actor is actually disguised right now.
	OutCue.SubjectId = CanonicalTrueSubjectId;
	OutCue.VictimId = ActiveWitnessableVictimId;
	OutCue.LocationId = ActiveWitnessableLocationTag.IsValid() ? ActiveWitnessableLocationTag.GetTagName() : NAME_None;
	OutCue.BaseSeverity01 = (ActiveWitnessableVerbTag == EGA_Tags::Verb_LethalAttack) ? 0.92f : 0.72f;
	OutCue.bIsCorpseOrCrimeScene = false;
	return true;
}

void AEGA_ProvingGroundsCharacter::BroadcastWitnessableVerbStimulus(
	FGameplayTag VerbTag,
	float DurationSeconds,
	FName VictimId,
	float NoiseRangeCm,
	FGameplayTag OptionalLocationTag)
{
	if (!HasAuthority() || !VerbTag.IsValid()) return;

	ActiveWitnessableVerbTag = VerbTag;
	ActiveWitnessableVictimId = VictimId;
	ActiveWitnessableLocationTag = OptionalLocationTag;
	bHasActiveWitnessableVerb = true;
	RebuildGameplayTagContainers();

	if (UWorld* World = GetWorld())
	{
		if (NoiseRangeCm > 0.0f)
		{
			UAISense_Hearing::ReportNoiseEvent(World, GetActorLocation(), 1.0f, this, NoiseRangeCm, VerbTag.GetTagName());
		}

		World->GetTimerManager().ClearTimer(VerbStimulusTimerHandle);
		if (DurationSeconds > 0.0f)
		{
			World->GetTimerManager().SetTimer(
				VerbStimulusTimerHandle,
				this,
				&AEGA_ProvingGroundsCharacter::ClearActiveWitnessableVerbStimulus,
				DurationSeconds,
				false);
		}
	}
}

void AEGA_ProvingGroundsCharacter::ClearActiveWitnessableVerbStimulus()
{
	bHasActiveWitnessableVerb = false;
	ActiveWitnessableVerbTag = FGameplayTag();
	ActiveWitnessableLocationTag = FGameplayTag();
	ActiveWitnessableVictimId = NAME_None;
	RebuildGameplayTagContainers();
}
