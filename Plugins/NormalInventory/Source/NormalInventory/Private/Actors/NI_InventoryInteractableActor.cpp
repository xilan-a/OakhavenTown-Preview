// Copyright @Xilan

#include "Actors/NI_InventoryInteractableActor.h"

#include "Components/BoxComponent.h"
#include "Components/NI_InventoryBaseComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Ports/NI_InventoryInteractionAdapter.h"

static TWeakObjectPtr<UClass> GDefaultInventoryInteractionComponentClass;

void ANI_InventoryInteractableActor::SetDefaultInventoryInteractionComponentClass(TSubclassOf<UActorComponent> InClass)
{
	GDefaultInventoryInteractionComponentClass = InClass.Get();
}

TSubclassOf<UActorComponent> ANI_InventoryInteractableActor::GetDefaultInventoryInteractionComponentClass()
{
	UClass* LoadedClass = GDefaultInventoryInteractionComponentClass.Get();
	return (IsValid(LoadedClass) && LoadedClass->IsChildOf(UActorComponent::StaticClass()))
		? TSubclassOf<UActorComponent>(LoadedClass)
		: TSubclassOf<UActorComponent>();
}

ANI_InventoryInteractableActor::ANI_InventoryInteractableActor(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryActorTick.bCanEverTick = false;
	SetReplicates(true);

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	DisplayMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("DisplayMesh"));
	DisplayMesh->SetupAttachment(Root);
	DisplayMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	DisplayMesh->SetGenerateOverlapEvents(false);

	InteractionBox = CreateDefaultSubobject<UBoxComponent>(TEXT("InteractionBox"));
	InteractionBox->SetupAttachment(Root);
	InteractionBox->InitBoxExtent(FVector(60.f, 60.f, 60.f));
	InteractionBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	InteractionBox->SetCollisionObjectType(ECC_WorldDynamic);
	InteractionBox->SetCollisionResponseToAllChannels(ECR_Ignore);
	InteractionBox->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	InteractionBox->SetCollisionResponseToChannel(ECC_Camera, ECR_Block);
	InteractionBox->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Overlap);
	InteractionBox->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	InteractionBox->SetGenerateOverlapEvents(true);

	InventoryComponent =
		CreateDefaultSubobject<UNI_InventoryBaseComponent>(TEXT("InventoryComponent"));
	InventoryComponent->SetAllowExternalInteraction(true);

	// 解耦：通过注册的默认组件类创建交互组件，避免 Core 模块对具体交互系统（如 EI）的直接硬依赖
	if (TSubclassOf<UActorComponent> CompClass = GetDefaultInventoryInteractionComponentClass())
	{
		InventoryInteractionComponent = Cast<UActorComponent>(
			CreateDefaultSubobject(
				TEXT("InventoryInteractionComponent"),
				UActorComponent::StaticClass(),
				CompClass,
				/*bIsRequired =*/ false,
				/*bIsTransient =*/ false));
		if (USceneComponent* SceneComp = Cast<USceneComponent>(InventoryInteractionComponent))
		{
			SceneComp->SetupAttachment(Root);
		}
	}
}

void ANI_InventoryInteractableActor::PostInitializeComponents()
{
	Super::PostInitializeComponents();

	if (!ShouldCreateInteractionComponent())
	{
		if (IsValid(InventoryInteractionComponent))
		{
			InventoryInteractionComponent->UnregisterComponent();
			InventoryInteractionComponent->DestroyComponent();
			InventoryInteractionComponent = nullptr;
		}
		return;
	}

	if (!InventoryInteractionComponent)
	{
		if (TSubclassOf<UActorComponent> CompClass = GetDefaultInventoryInteractionComponentClass())
		{
			InventoryInteractionComponent = Cast<UActorComponent>(
				StaticFindObjectFast(UActorComponent::StaticClass(), this, TEXT("InventoryInteractionComponent")));
			if (!InventoryInteractionComponent)
			{
				InventoryInteractionComponent = NewObject<UActorComponent>(this, CompClass, TEXT("InventoryInteractionComponent"));
			}
			if (InventoryInteractionComponent)
			{
				// 动态补建的交互组件必须标记 SetNetAddressable，使客户端交互目标引用与 InteractableData 复制绑定到同一实例。
				InventoryInteractionComponent->SetNetAddressable();
				if (USceneComponent* SceneComp = Cast<USceneComponent>(InventoryInteractionComponent))
				{
					SceneComp->SetupAttachment(Root);
				}
				if (!InventoryInteractionComponent->IsRegistered())
				{
					InventoryInteractionComponent->RegisterComponent();
				}
			}
		}
	}
}

void ANI_InventoryInteractableActor::BeginPlay()
{
	Super::BeginPlay();

	if (HasAuthority() && IsValid(InventoryComponent))
	{
		InventoryComponent->SetAllowExternalInteraction(
			bEnableExternalInventoryInteraction);
	}
}

void ANI_InventoryInteractableActor::OnInventoryFocused_Implementation(
	bool bFocused, const AActor* Interactor)
{
}

void ANI_InventoryInteractableActor::OnInventoryInteracted_Implementation(
	AActor* Interactor)
{
}
