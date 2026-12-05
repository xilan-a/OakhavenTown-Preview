// Copyright @Xilan

#include "Actors/NI_ItemBaseActor.h"

#include "Components/BoxComponent.h"
#include "Components/NI_ItemComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/StaticMesh.h"
#include "Ports/NI_InventoryInteractionAdapter.h"
#include "Data/NI_ItemDefinition.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Settings/NI_DeveloperSettings.h"
#include "Types/NI_GridType.h"
#include "Types/NI_ItemFragment.h"

namespace
{
	void ApplyRuntimeDropPresentation(ANI_ItemBaseActor* OwnerActor, UNI_HighLightStaticMesh* ItemMesh, UStaticMesh* Mesh, const FNI_ItemManifest& Manifest)
	{
		if (!IsValid(OwnerActor) || !IsValid(ItemMesh) || !IsValid(Mesh)) return;
		ItemMesh->SetStaticMesh(Mesh);

		if (GIsAutomationTesting || OwnerActor->GetClass() != ANI_ItemBaseActor::StaticClass()) return;

		if (Mesh->GetPathName().StartsWith(TEXT("/Engine/BasicShapes/")) &&
			ItemMesh->GetRelativeScale3D().Equals(FVector::OneVector, 0.01f))
		{
			ItemMesh->SetRelativeScale3D(FVector(0.35f));
			if (FMath::IsNearlyZero(ItemMesh->GetRelativeLocation().Z, 0.5f))
			{
				ItemMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 17.5f));
			}
		}

		UMaterialInterface* CurrentMat = ItemMesh->GetMaterial(0);
		const FString CurrentMatName = GetNameSafe(CurrentMat);
		const bool bNeedsFallbackTint = !IsValid(CurrentMat) ||
			CurrentMatName.Contains(TEXT("BasicShapeMaterial")) ||
			CurrentMatName.Contains(TEXT("WorldGridMaterial"));
		if (bNeedsFallbackTint)
		{
			const TSoftObjectPtr<UMaterialInterface>& DropSurfaceRef =
				UNI_DeveloperSettings::GetActiveConfig().DefaultDropSurfaceMaterial;
			UMaterialInterface* BaseColorMat = DropSurfaceRef.Get();
			if (!IsValid(BaseColorMat) && !DropSurfaceRef.IsNull())
			{
				BaseColorMat = DropSurfaceRef.LoadSynchronous();
			}
			if (IsValid(BaseColorMat))
			{
				if (UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(BaseColorMat, ItemMesh))
				{
					FLinearColor Tint(0.20f, 0.62f, 0.92f, 1.0f);
					const UNI_ItemDefinition* LoadedDef = Manifest.GetItemDefinition().Get();
					const bool bHasHeldOrEquipVisual = IsValid(LoadedDef) &&
						(!LoadedDef->GetHandStaticMesh().IsNull() || !LoadedDef->GetHandSkeletalMesh().IsNull() || !LoadedDef->GetEquippedActorClass().IsNull());
					if (Manifest.GetItemCategory() == ENI_ItemCategory::Consumable || Manifest.GetFragment<FNI_ConsumableFragment>() != nullptr)
					{
						Tint = FLinearColor(0.88f, 0.16f, 0.22f, 1.0f);
					}
					else if (bHasHeldOrEquipVisual || Manifest.GetFragment<FNI_MagazineFragment>() != nullptr || Manifest.GetFragment<FNI_DurabilityFragment>() != nullptr)
					{
						Tint = FLinearColor(0.92f, 0.66f, 0.14f, 1.0f);
					}
					else if (Manifest.GetItemCategory() == ENI_ItemCategory::Craftable)
					{
						Tint = FLinearColor(0.22f, 0.78f, 0.36f, 1.0f);
					}
					MID->SetVectorParameterValue(TEXT("Color"), Tint);
					MID->SetVectorParameterValue(TEXT("BaseColor"), Tint);
					ItemMesh->SetMaterial(0, MID);
				}
			}
		}
	}
}

static TWeakObjectPtr<UClass> GDefaultPickupInteractionComponentClass;

void ANI_ItemBaseActor::SetDefaultPickupInteractionComponentClass(TSubclassOf<UActorComponent> InClass)
{
	GDefaultPickupInteractionComponentClass = InClass.Get();
}

TSubclassOf<UActorComponent> ANI_ItemBaseActor::GetDefaultPickupInteractionComponentClass()
{
	UClass* LoadedClass = GDefaultPickupInteractionComponentClass.Get();
	return (IsValid(LoadedClass) && LoadedClass->IsChildOf(UActorComponent::StaticClass()))
		? TSubclassOf<UActorComponent>(LoadedClass)
		: TSubclassOf<UActorComponent>();
}

ANI_ItemBaseActor::ANI_ItemBaseActor()
{
	PrimaryActorTick.bCanEverTick = false;
	SetReplicates(true);
	SetReplicateMovement(true);

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	ItemMesh = CreateDefaultSubobject<UNI_HighLightStaticMesh>(TEXT("ItemMesh"));
	ItemMesh->SetupAttachment(Root);
	ItemMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ItemMesh->SetGenerateOverlapEvents(false);

	InteractionBox = CreateDefaultSubobject<UBoxComponent>(TEXT("InteractionBox"));
	InteractionBox->SetupAttachment(Root);
	InteractionBox->InitBoxExtent(FVector(20.f, 20.f, 28.f));
	InteractionBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	InteractionBox->SetCollisionObjectType(ECC_WorldDynamic);
	InteractionBox->SetCollisionResponseToAllChannels(ECR_Ignore);
	InteractionBox->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	InteractionBox->SetCollisionResponseToChannel(ECC_Camera, ECR_Block);
	InteractionBox->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Overlap);
	InteractionBox->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	InteractionBox->SetGenerateOverlapEvents(true);

	ItemComponent = CreateDefaultSubobject<UNI_ItemComponent>(TEXT("ItemComponent"));

	// 解耦：通过注册的默认组件类创建交互组件，避免 Core 模块对具体交互系统（如 EI）的直接硬依赖
	if (TSubclassOf<UActorComponent> CompClass = GetDefaultPickupInteractionComponentClass())
	{
		PickupInteractionComponent = Cast<UActorComponent>(
			CreateDefaultSubobject(
				TEXT("PickupInteractionComponent"),
				UActorComponent::StaticClass(),
				CompClass,
				/*bIsRequired =*/ false,
				/*bIsTransient =*/ false));
		if (USceneComponent* SceneComp = Cast<USceneComponent>(PickupInteractionComponent))
		{
			SceneComp->SetupAttachment(Root);
		}
	}
}

void ANI_ItemBaseActor::PostInitializeComponents()
{
	Super::PostInitializeComponents();

	if (!PickupInteractionComponent)
	{
		if (TSubclassOf<UActorComponent> CompClass = GetDefaultPickupInteractionComponentClass())
		{
			PickupInteractionComponent = Cast<UActorComponent>(
				StaticFindObjectFast(UActorComponent::StaticClass(), this, TEXT("PickupInteractionComponent")));
			if (!PickupInteractionComponent)
			{
				PickupInteractionComponent = NewObject<UActorComponent>(this, CompClass, TEXT("PickupInteractionComponent"));
			}
			if (PickupInteractionComponent)
			{
				// 动态补建的组件必须标记 SetNetAddressable，使双端通过名称绑定同一子对象，避免客户端生成重复 Placeholder 组件。
				PickupInteractionComponent->SetNetAddressable();
				if (USceneComponent* SceneComp = Cast<USceneComponent>(PickupInteractionComponent))
				{
					SceneComp->SetupAttachment(Root);
				}
				if (!PickupInteractionComponent->IsRegistered())
				{
					PickupInteractionComponent->RegisterComponent();
				}
			}
		}
	}

	if (IsValid(ItemComponent) && !ItemComponent->OnItemManifestChanged().IsBoundToObject(this))
	{
		ItemComponent->OnItemManifestChanged().AddUObject(
			this, &ThisClass::RefreshItemVisualFromDefinition);
	}
}

void ANI_ItemBaseActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	RefreshItemVisualFromDefinition();
}

void ANI_ItemBaseActor::BeginPlay()
{
	Super::BeginPlay();

	if (IsValid(ItemComponent) && !ItemComponent->OnItemManifestChanged().IsBoundToObject(this))
	{
		ItemComponent->OnItemManifestChanged().AddUObject(
			this, &ThisClass::RefreshItemVisualFromDefinition);
	}

	RefreshItemVisualFromDefinition();
}

void ANI_ItemBaseActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	CancelPendingVisualLoad();

	if (IsValid(ItemComponent))
	{
		ItemComponent->OnItemManifestChanged().RemoveAll(this);
	}

	Super::EndPlay(EndPlayReason);
}

void ANI_ItemBaseActor::CancelPendingVisualLoad()
{
	++VisualGeneration;
	if (!VisualLoadHandle.IsValid()) return;
	VisualLoadHandle->CancelHandle();
	VisualLoadHandle.Reset();
}

void ANI_ItemBaseActor::RefreshItemVisualFromDefinition()
{
	CancelPendingVisualLoad();

	const bool bUseDefinitionMesh = bUseDefinitionWorldMesh
		|| GetClass() == ANI_ItemBaseActor::StaticClass();
	if (!bUseDefinitionMesh || (GetNetMode() == NM_DedicatedServer && !GIsAutomationTesting)
		|| !IsValid(ItemComponent) || !IsValid(ItemMesh)) return;

	const FNI_ItemManifest Manifest = ItemComponent->GetItemManifest();
	const TSoftObjectPtr<UNI_ItemDefinition> DefinitionRef =
		Manifest.GetItemDefinition();
	if (DefinitionRef.IsNull()) return;

	if (GIsAutomationTesting)
	{
		const UNI_ItemDefinition* Definition = DefinitionRef.Get();
		if (!IsValid(Definition) && !DefinitionRef.IsNull())
		{
			Definition = DefinitionRef.LoadSynchronous();
		}
		if (!IsValid(Definition)) return;

		const TSoftObjectPtr<UStaticMesh> MeshRef = Definition->GetWorldStaticMesh();
		UStaticMesh* Mesh = MeshRef.Get();
		if (!IsValid(Mesh) && !MeshRef.IsNull())
		{
			Mesh = MeshRef.LoadSynchronous();
		}
		if (IsValid(Mesh))
		{
			ItemMesh->SetStaticMesh(Mesh);
		}
		return;
	}

	const TWeakObjectPtr<ANI_ItemBaseActor> WeakThis(this);
	const uint64 ExpectedGeneration = VisualGeneration;
	TSharedRef<bool> bOuterCompleted = MakeShared<bool>(false);
	TSharedPtr<FStreamableHandle> OuterHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(
		DefinitionRef.ToSoftObjectPath(),
		FStreamableDelegate::CreateLambda([WeakThis, DefinitionRef, Manifest, ExpectedGeneration, bOuterCompleted]()
		{
			*bOuterCompleted = true;
			ANI_ItemBaseActor* Self = WeakThis.Get();
			if (!IsValid(Self) || Self->VisualGeneration != ExpectedGeneration) return;
			Self->VisualLoadHandle.Reset();

			const UNI_ItemDefinition* Def = DefinitionRef.Get();
			if (!IsValid(Def) || Def->GetWorldStaticMesh().IsNull()) return;

			const TSoftObjectPtr<UStaticMesh> MeshRef = Def->GetWorldStaticMesh();
			TArray<FSoftObjectPath> VisualPaths;
			VisualPaths.Add(MeshRef.ToSoftObjectPath());
			const FSoftObjectPath FallbackMatPath =
				UNI_DeveloperSettings::GetActiveConfig().DefaultDropSurfaceMaterial.ToSoftObjectPath();
			if (FallbackMatPath.IsValid())
			{
				VisualPaths.AddUnique(FallbackMatPath);
			}

			TSharedRef<bool> bInnerCompleted = MakeShared<bool>(false);
			TSharedPtr<FStreamableHandle> InnerHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(
				VisualPaths,
				FStreamableDelegate::CreateLambda([WeakThis, MeshRef, Manifest, ExpectedGeneration, bInnerCompleted]()
				{
					*bInnerCompleted = true;
					ANI_ItemBaseActor* InnerSelf = WeakThis.Get();
					if (!IsValid(InnerSelf) || InnerSelf->VisualGeneration != ExpectedGeneration) return;
					InnerSelf->VisualLoadHandle.Reset();

					if (IsValid(InnerSelf->ItemMesh) && IsValid(MeshRef.Get()))
					{
						const FNI_ItemManifest EffectiveManifest = IsValid(InnerSelf->ItemComponent)
							? InnerSelf->ItemComponent->GetItemManifest()
							: Manifest;
						ApplyRuntimeDropPresentation(InnerSelf, InnerSelf->ItemMesh, MeshRef.Get(), EffectiveManifest);
					}
				}));
			if (!(*bInnerCompleted) && Self->VisualGeneration == ExpectedGeneration)
			{
				Self->VisualLoadHandle = MoveTemp(InnerHandle);
			}
		}));
	if (!(*bOuterCompleted) && VisualGeneration == ExpectedGeneration)
	{
		VisualLoadHandle = MoveTemp(OuterHandle);
	}
}

bool ANI_ItemBaseActor::CanPickup(const AActor* Interactor) const
{
	if (const INI_InventoryInteractionAdapter* Adapter = Cast<INI_InventoryInteractionAdapter>(PickupInteractionComponent)) return Adapter->IsInteractionActive();
	return IsValid(PickupInteractionComponent);
}

void ANI_ItemBaseActor::SetPickupActiveAuthority(bool bActive)
{
	if (!HasAuthority()) return;
	if (INI_InventoryInteractionAdapter* Adapter = Cast<INI_InventoryInteractionAdapter>(PickupInteractionComponent))
	{
		Adapter->SetInteractionActiveAuthority(bActive);
	}
}

float ANI_ItemBaseActor::GetPickupPriority(const AActor* Interactor) const
{
	if (const INI_InventoryInteractionAdapter* Adapter = Cast<INI_InventoryInteractionAdapter>(PickupInteractionComponent)) return Adapter->GetInteractionPriority();
	return InteractionPriority;
}

void ANI_ItemBaseActor::OnItemFocused_Implementation(bool bFocused, const AActor* Interactor)
{
}

void ANI_ItemBaseActor::OnItemInteracted_Implementation(AActor* Interactor)
{
}
