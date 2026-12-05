// Copyright Cooker. All Rights Reserved.

#include "Actors/SGAS_NPCPawn.h"

#include "AbilitySystemComponent.h"
#include "Components/SphereComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SGAS_NPCComponent.h"
#include "GameFramework/FloatingPawnMovement.h"

ASGAS_NPCPawn::ASGAS_NPCPawn(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// Root — sphere collision. Profile is set so NPCs *do not* push each other:
	// they overlap with other Pawn channels and rely on navigation avoidance
	// (e.g., DetourCrowd) rather than per-frame physics resolution.
	CollisionComponent = CreateDefaultSubobject<USphereComponent>(TEXT("CollisionComponent"));
	CollisionComponent->InitSphereRadius(40.f);
	CollisionComponent->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	CollisionComponent->SetCollisionObjectType(ECC_Pawn);
	CollisionComponent->SetCollisionResponseToAllChannels(ECR_Overlap);
	CollisionComponent->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
	// Pawn-vs-Pawn explicitly Overlap to prevent the classic "NPC pile" issue.
	CollisionComponent->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	CollisionComponent->CanCharacterStepUpOn = ECB_No;
	SetRootComponent(CollisionComponent);

	// Visual mesh attached to the collision root. No sim needed.
	MeshComponent = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("MeshComponent"));
	MeshComponent->SetupAttachment(CollisionComponent);
	MeshComponent->SetCollisionProfileName(TEXT("NoCollision"));
	MeshComponent->SetGenerateOverlapEvents(false);
	MeshComponent->SetReceivesDecals(false);

	// FloatingPawnMovement — UPawnMovementComponent that pairs with AAIController
	// MoveTo and applies plain math motion. Zero CMC overhead.
	MovementComponent = CreateDefaultSubobject<UFloatingPawnMovement>(TEXT("MovementComponent"));
	MovementComponent->UpdatedComponent = CollisionComponent;

	// SimGAS state — stats + tag bitmap.
	SGASComponent = CreateDefaultSubobject<USGAS_NPCComponent>(TEXT("SGASComponent"));

	// Networking — replicate but at a slow cadence so we can support 200 NPCs.
	bReplicates = true;
	SetReplicateMovement(true);
	SetNetUpdateFrequency(2.f);          // Hz — plenty for stat decay UI.
	SetMinNetUpdateFrequency(1.f);
	SetNetCullDistanceSquared(1.0e8f);   // ~10 km^2; tune per level.

	PrimaryActorTick.bCanEverTick = false;
}

void ASGAS_NPCPawn::GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const
{
	TagContainer.Reset();
	if (SGASComponent)
	{
		FGameplayTagContainer BitmapTags;
		SGASComponent->GetOwnedTagsContainer(BitmapTags);
		TagContainer.AppendTags(BitmapTags);
	}
	if (const UAbilitySystemComponent* ASC = GetAbilitySystemComponent())
	{
		FGameplayTagContainer ASCTags;
		ASC->GetOwnedGameplayTags(ASCTags);
		TagContainer.AppendTags(ASCTags);
	}
}

bool ASGAS_NPCPawn::HasMatchingGameplayTag(FGameplayTag TagToCheck) const
{
	if (!TagToCheck.IsValid()) return false;

	// O(1) hierarchical parent-tag matching via USGAS_TagRegistry::GetMaskForTagOrParent,
	// falling through to dynamically attached ASC (e.g. after PromoteSimToFull).
	if (SGASComponent && SGASComponent->HasTag(TagToCheck)) return true;

	if (const UAbilitySystemComponent* ASC = GetAbilitySystemComponent())
	{
		return ASC->HasMatchingGameplayTag(TagToCheck);
	}

	return false;
}

bool ASGAS_NPCPawn::HasAllMatchingGameplayTags(const FGameplayTagContainer& TagContainer) const
{
	for (const FGameplayTag& Tag : TagContainer)
	{
		if (!HasMatchingGameplayTag(Tag)) return false;
	}
	return true;
}

bool ASGAS_NPCPawn::HasAnyMatchingGameplayTags(const FGameplayTagContainer& TagContainer) const
{
	for (const FGameplayTag& Tag : TagContainer)
	{
		if (HasMatchingGameplayTag(Tag)) return true;
	}
	return false;
}

UAbilitySystemComponent* ASGAS_NPCPawn::GetAbilitySystemComponent() const
{
	return FindComponentByClass<UAbilitySystemComponent>();
}

void ASGAS_NPCPawn::SetReplicatedPawnInitData(UCGAS_CharacterClassInfo* InClassInfo, int32 InSeed)
{
	if (GetWorld() && !HasAuthority()) return;
	if (SGASComponent) SGASComponent->SetReplicatedPawnInitData(InClassInfo, InSeed);
	if (GetWorld() && HasAuthority()) ForceNetUpdate();
}

int32 ASGAS_NPCPawn::GetRandomSeed() const
{
	return SGASComponent ? SGASComponent->GetRandomSeed() : 0;
}
