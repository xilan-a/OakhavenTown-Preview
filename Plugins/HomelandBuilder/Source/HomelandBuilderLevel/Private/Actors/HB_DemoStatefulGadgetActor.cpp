// Copyright Epic Games, Inc. All Rights Reserved.

#include "Actors/HB_DemoStatefulGadgetActor.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "GameFramework/PlayerController.h"
#include "Components/HB_BuildRequestComponent.h"
#include "Subsystems/HB_ParcelRegistry.h"
#include "Actors/HB_ParcelRuntimeActor.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"

AHB_DemoStatefulGadgetActor::AHB_DemoStatefulGadgetActor()
{
	if (RootMeshComponent)
	{
		RootMeshComponent->SetRelativeScale3D(FVector(0.6f, 0.6f, 1.2f));
		RootMeshComponent->SetRelativeLocation(FVector(0.0f, 0.0f, 60.0f));
		RootMeshComponent->SetCollisionProfileName(TEXT("BlockAllDynamic"));
		RootMeshComponent->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	}

	BeaconLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("BeaconLight"));
	BeaconLight->SetupAttachment(RootComponent);
	BeaconLight->SetRelativeLocation(FVector(0.0f, 0.0f, 140.0f));
	BeaconLight->SetLightColor(FLinearColor(0.1f, 0.8f, 1.0f));
	BeaconLight->SetIntensity(20.0f);
	BeaconLight->SetAttenuationRadius(350.0f);

	StateText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("StateText"));
	StateText->SetupAttachment(RootComponent);
	StateText->SetRelativeLocation(FVector(0.0f, 0.0f, 160.0f));
	StateText->SetRelativeRotation(FRotator(0.0f, 180.0f, 0.0f));
	StateText->SetHorizontalAlignment(EHorizTextAligment::EHTA_Center);
	StateText->SetVerticalAlignment(EVerticalTextAligment::EVRTA_TextCenter);
	StateText->SetWorldSize(22.0f);
	StateText->SetTextRenderColor(FColor(100, 220, 255));
}

void AHB_DemoStatefulGadgetActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	if (RootMeshComponent && !RootMeshComponent->GetStaticMesh())
	{
		if (UStaticMesh* CylMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder")))
		{
			RootMeshComponent->SetStaticMesh(CylMesh);
		}
	}
	if (RootMeshComponent && !RootMeshComponent->GetMaterial(0))
	{
		if (UMaterialInterface* BlueMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/HomelandBuilder/Art/Materials/MI_HB_Solid_Blue.MI_HB_Solid_Blue")))
		{
			RootMeshComponent->SetMaterial(0, BlueMat);
		}
	}
	RefreshVisualState();
}

void AHB_DemoStatefulGadgetActor::BeginPlay()
{
	Super::BeginPlay();
	RefreshVisualState();
}

void AHB_DemoStatefulGadgetActor::OnPlacedFromLayout_Implementation(const FGuid& InObjectId, int32 InVariantBits, const TArray<uint8>& InRuntimeState)
{
	Super::OnPlacedFromLayout_Implementation(InObjectId, InVariantBits, InRuntimeState);
	UnpackRuntimeState(InRuntimeState);
}

void AHB_DemoStatefulGadgetActor::OnRuntimeStateChanged_Implementation(const TArray<uint8>& InRuntimeState)
{
	Super::OnRuntimeStateChanged_Implementation(InRuntimeState);
	UnpackRuntimeState(InRuntimeState);
}

TArray<uint8> AHB_DemoStatefulGadgetActor::CaptureRuntimeStateForSave_Implementation() const
{
	return PackRuntimeState();
}

bool AHB_DemoStatefulGadgetActor::CanInteractWithTarget(APlayerController* PC, const FGameplayTag& HeldItemTag, FText& OutPromptText) const
{
	OutPromptText = FText::Format(NSLOCTEXT("HB_Demo", "BeaconPromptFmt", "激活能量灯塔 (计数 +1, 当前: {0})"), FText::AsNumber(Counter));
	return true;
}

void AHB_DemoStatefulGadgetActor::ExecuteInteraction(APlayerController* PC, const FGameplayTag& HeldItemTag)
{
	if (!PC) return;

	UHB_BuildRequestComponent* ReqComp = PC->FindComponentByClass<UHB_BuildRequestComponent>();
	if (!ReqComp) return;

	const uint8 NextCounter = Counter + 1;
	TArray<uint8> NewBytes;
	FMemoryWriter Writer(NewBytes);
	Writer << const_cast<uint8&>(NextCounter);

	const FParcelId ParcelId = ResolveOwningParcelId();
	ReqComp->SubmitRuntimeStateUpdate(ParcelId, FPlacedObjectId(GetPlacedObjectId()), NewBytes);
}

void AHB_DemoStatefulGadgetActor::NotifyHoverStateChanged(APlayerController* PC, bool bIsHovering, const FGameplayTag& HeldItemTag)
{
	if (BeaconLight)
	{
		BeaconLight->SetIntensity(bIsHovering ? 50.0f : (20.0f + (Counter * 15.0f)));
	}
}

void AHB_DemoStatefulGadgetActor::SetCounter(uint8 InCounter)
{
	Counter = InCounter;
	RefreshVisualState();
}

FParcelId AHB_DemoStatefulGadgetActor::ResolveOwningParcelId() const
{
	if (ExplicitParcelId.IsValid()) return ExplicitParcelId;

	if (AParcelRuntimeActor* OwnerParcel = Cast<AParcelRuntimeActor>(GetOwner()))
	{
		return OwnerParcel->GetParcelDefinition().ParcelId;
	}

	if (UHB_ParcelRegistry* Registry = UHB_ParcelRegistry::Get(this))
	{
		const FVector MyLoc = GetActorLocation();
		for (AParcelRuntimeActor* Parcel : Registry->GetAllParcels())
		{
			if (Parcel && Parcel->GetParcelWorldBounds().ExpandBy(FVector(25.f, 25.f, 250.f)).IsInside(MyLoc))
			{
				return Parcel->GetParcelDefinition().ParcelId;
			}
		}
	}

	return FParcelId();
}

void AHB_DemoStatefulGadgetActor::RefreshVisualState()
{
	if (StateText)
	{
		StateText->SetText(FText::FromString(FString::Printf(TEXT("[ENERGY BEACON] Counter: %d"), (int32)Counter)));
	}

	if (BeaconLight)
	{
		static const FLinearColor Colors[] = {
			FLinearColor(0.1f, 0.8f, 1.0f),
			FLinearColor(1.0f, 0.9f, 0.1f),
			FLinearColor(1.0f, 0.4f, 0.1f),
			FLinearColor(0.8f, 0.1f, 1.0f),
			FLinearColor(0.2f, 1.0f, 0.3f),
			FLinearColor(1.0f, 0.2f, 0.6f)
		};
		const int32 ColorIndex = Counter % UE_ARRAY_COUNT(Colors);
		BeaconLight->SetLightColor(Colors[ColorIndex]);
		BeaconLight->SetIntensity(20.0f + (Counter * 15.0f));
	}
}

void AHB_DemoStatefulGadgetActor::UnpackRuntimeState(const TArray<uint8>& InStateBytes)
{
	if (InStateBytes.Num() >= (int32)sizeof(uint8))
	{
		FMemoryReader Reader(const_cast<TArray<uint8>&>(InStateBytes));
		Reader << Counter;
	}
	RefreshVisualState();
}

TArray<uint8> AHB_DemoStatefulGadgetActor::PackRuntimeState() const
{
	TArray<uint8> OutBytes;
	FMemoryWriter Writer(OutBytes);
	Writer << const_cast<uint8&>(Counter);
	return OutBytes;
}
