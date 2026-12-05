#include "Actors/HB_PickupActor.h"

#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SphereComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HomelandBuilderLog.h"
#include "Net/UnrealNetwork.h"
#include "Components/HB_BuildRequestComponent.h"
#include "Subsystems/HB_BridgeSubsystem.h"
#include "Subsystems/HBF_FarmingSubsystem.h"

void AHB_PickupActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AHB_PickupActor, ItemDisplayName);
	DOREPLIFETIME(AHB_PickupActor, ItemTag);
	DOREPLIFETIME(AHB_PickupActor, Quantity);
	DOREPLIFETIME(AHB_PickupActor, bIsSeed);
}

AHB_PickupActor::AHB_PickupActor()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	SetReplicateMovement(true);

	// 使用中性 SceneRoot，避免 Mesh 0.4 视觉缩放连带压缩 60cm 交互触发球半径 (P1-20)
	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);
	SceneRoot->SetMobility(EComponentMobility::Movable);

	MeshComponent = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("MeshComponent"));
	MeshComponent->SetupAttachment(SceneRoot);
	MeshComponent->SetMobility(EComponentMobility::Movable);
	MeshComponent->SetCollisionProfileName(TEXT("BlockAllDynamic"));
	MeshComponent->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	MeshComponent->SetRelativeScale3D(FVector(0.4f, 0.4f, 0.4f));

	InteractionSphere = CreateDefaultSubobject<USphereComponent>(TEXT("InteractionSphere"));
	InteractionSphere->SetupAttachment(SceneRoot);
	InteractionSphere->SetMobility(EComponentMobility::Movable);
	InteractionSphere->InitSphereRadius(60.0f);
	InteractionSphere->SetCollisionProfileName(TEXT("Trigger"));
	InteractionSphere->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);

	ItemDisplayName = NSLOCTEXT("HomelandBuilder", "DefaultPickupItem", "农产品道具");
}

void AHB_PickupActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	if (MeshComponent && !MeshComponent->GetStaticMesh())
	{
		if (UStaticMesh* BoxMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/HomelandBuilder/Art/Meshes/SM_HB_Box.SM_HB_Box")))
		{
			MeshComponent->SetStaticMesh(BoxMesh);
		}
	}
}

bool AHB_PickupActor::ShouldTreatAsSeed() const
{
	if (bIsSeed) return true;
	if (!ItemTag.IsValid()) return false;

	if (const UWorld* World = GetWorld())
	{
		if (const UHBF_FarmingSubsystem* FarmSub = World->GetSubsystem<UHBF_FarmingSubsystem>())
		{
			return FarmSub->GetPlantDefinitionBySeedTag(ItemTag) != nullptr;
		}
	}
	return false;
}

bool AHB_PickupActor::CanInteractWithTarget(APlayerController* PC, const FGameplayTag& HeldItemTag, FText& OutPromptText) const
{
	(void)HeldItemTag;
	if (!IsValid(PC) || !ItemTag.IsValid() || Quantity <= 0 || bIsBeingPickedUp || IsActorBeingDestroyed()) return false;

	const FText ActionText = ShouldTreatAsSeed()
		? NSLOCTEXT("HomelandBuilder", "PickupSeedAction", "拾取并装备")
		: NSLOCTEXT("HomelandBuilder", "PickupDefaultAction", "拾取");
	OutPromptText = FText::Format(NSLOCTEXT("HomelandBuilder", "PickupPromptFormat", "{0} {1}"), ActionText, ItemDisplayName);
	return true;
}

void AHB_PickupActor::ExecuteInteraction(APlayerController* PC, const FGameplayTag& HeldItemTag)
{
	(void)HeldItemTag;
	if (!IsValid(PC) || !ItemTag.IsValid() || Quantity <= 0 || bIsBeingPickedUp || IsActorBeingDestroyed()) return;

	if (!HasAuthority())
	{
		if (UHB_BuildRequestComponent* ReqComp = UHB_BuildRequestComponent::GetOrCreate(PC))
		{
			ReqComp->SubmitPickup(this);
		}
		return;
	}

	ServerExecutePickup(PC);
}

void AHB_PickupActor::ServerExecutePickup(APlayerController* PC)
{
	if (!HasAuthority() || !IsValid(PC)) return;
	if (bIsBeingPickedUp || IsActorBeingDestroyed()) return;
	if (!ItemTag.IsValid() || Quantity <= 0) return;

	APawn* Pawn = PC->GetPawn();
	if (!IsValid(Pawn)) return;
	if (FVector::DistSquared(Pawn->GetActorLocation(), GetActorLocation()) > FMath::Square(500.0)) return;

	TSharedPtr<IHB_InventoryAdapter> InvAdapter = FHB_BridgeRegistry::GetInventoryAdapter(this);
	if (!InvAdapter)
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("[HomelandBuilder] GrantItem failed for %s x%d"), *ItemDisplayName.ToString(), Quantity);
		return;
	}

	bIsBeingPickedUp = true;

	const int32 Granted = FMath::Clamp(InvAdapter->GrantItemCount(PC, ItemTag, Quantity), 0, Quantity);
	if (Granted <= 0)
	{
		bIsBeingPickedUp = false;
		UE_LOG(LogHomelandBuilder, Warning, TEXT("[HomelandBuilder] GrantItem failed for %s x%d"), *ItemDisplayName.ToString(), Quantity);
		if (UHB_BuildRequestComponent* ReqComp = UHB_BuildRequestComponent::GetOrCreate(PC, false))
		{
			ReqComp->SendFarmingFeedback(
				NSLOCTEXT("HomelandBuilder", "PickupFailedTitle", "拾取失败"),
				FText::Format(NSLOCTEXT("HomelandBuilder", "PickupFailedBody", "背包空间不足，无法拾取 {0}。"), ItemDisplayName),
				true);
		}
		return;
	}

	Quantity = FMath::Max(0, Quantity - Granted);

	bool bAutoEquipped = false;
	const bool bSeedItem = ShouldTreatAsSeed();
	if (TSharedPtr<IHB_InteractionAdapter> InteractionAdapter = FHB_BridgeRegistry::GetInteractionAdapter(this))
	{
		const FGameplayTag PrevHeldTag = InteractionAdapter->GetPlayerHeldItemTag(PC);
		InteractionAdapter->NotifyItemPickedUp(PC, ItemTag);
		const FGameplayTag NewHeldTag = InteractionAdapter->GetPlayerHeldItemTag(PC);
		bAutoEquipped = NewHeldTag.IsValid()
			&& NewHeldTag.MatchesTagExact(ItemTag)
			&& (bSeedItem || PrevHeldTag != NewHeldTag);
	}

	if (UHB_BuildRequestComponent* ReqComp = UHB_BuildRequestComponent::GetOrCreate(PC, false))
	{
		if (bAutoEquipped)
		{
			ReqComp->SendFarmingFeedback(
				FText::Format(NSLOCTEXT("HomelandBuilder", "PickupEquippedTitle", "已拾取并装备：{0} x{1}"), ItemDisplayName, FText::AsNumber(Granted)),
				NSLOCTEXT("HomelandBuilder", "PickupEquippedBody", "已自动切到手持种子。对准耕地即可查看种植幽灵预览并按 [F] 播种（按 [Tab] 可打开物品栏切换）。"),
				false);
		}
		else
		{
			ReqComp->SendFarmingFeedback(
				FText::Format(NSLOCTEXT("HomelandBuilder", "PickupSuccessTitle", "已拾取：{0} x{1}"), ItemDisplayName, FText::AsNumber(Granted)),
				NSLOCTEXT("HomelandBuilder", "PickupSuccessBody", "已放入背包。"),
				false);
		}
	}

	if (Quantity > 0)
	{
		bIsBeingPickedUp = false;
		ForceNetUpdate();
		UE_LOG(LogHomelandBuilder, Log, TEXT("[HomelandBuilder] Partially picked up %s (%d granted, %d remaining)"), *ItemDisplayName.ToString(), Granted, Quantity);
		return;
	}

	// 保持 bIsBeingPickedUp = true 直至 Actor 销毁完成，杜绝同帧并发重复发放 (P1-20)
	UE_LOG(LogHomelandBuilder, Log, TEXT("[HomelandBuilder] Picked up %s x%d (autoEquipped=%d)"), *ItemDisplayName.ToString(), Granted, bAutoEquipped ? 1 : 0);
	Destroy();
}
