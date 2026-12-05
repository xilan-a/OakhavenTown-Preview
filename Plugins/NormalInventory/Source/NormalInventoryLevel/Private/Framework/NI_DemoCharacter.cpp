// Copyright @Cooker Dev / NormalInventory

#include "Framework/NI_DemoCharacter.h"
#include "Framework/NI_DemoPlayerController.h"
#include "Components/NI_HeldItemVisualComponent.h"
#include "Components/NI_InventoryBaseComponent.h"
#include "Components/ActorComponent.h"
#include "Components/ChildActorComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "UObject/UnrealType.h"
#include "GameFramework/SpringArmComponent.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "UObject/ConstructorHelpers.h"
#include "Types/NI_GameplayTags.h"
#include "Types/NI_ItemFragment.h"
#include "Data/NI_InventoryItem.h"
#include "Data/NI_ItemDefinition.h"
#include "Subsystems/NI_ItemRegistrySubsystem.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Net/UnrealNetwork.h"
#include "GameFramework/PlayerController.h"
#include "AbilitySystemComponent.h"
#include "Abilities/GameplayAbilityTypes.h"
#include "Animation/AnimInstance.h"
#include "Engine/Engine.h"
#include "NativeGameplayTags.h"

namespace
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GameplayEvent_Root, "GameplayEvent")
}

ANI_DemoCharacter::ANI_DemoCharacter()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;

	GetCapsuleComponent()->InitCapsuleSize(42.f, 96.0f);

	if (USkeletalMeshComponent* CharMesh = GetMesh())
	{
		static ConstructorHelpers::FObjectFinder<USkeletalMesh> MannequinMesh(
			TEXT("/NormalInventory/Art/Mannequin/Character/Mesh/SK_Mannequin.SK_Mannequin"));
		if (MannequinMesh.Succeeded())
		{
			CharMesh->SetSkeletalMeshAsset(MannequinMesh.Object);
		}
		static ConstructorHelpers::FClassFinder<UAnimInstance> AnimBPFinder(
			TEXT("/NormalInventory/Art/Mannequin/Animations/ThirdPerson_AnimBP"));
		if (AnimBPFinder.Succeeded())
		{
			CharMesh->SetAnimInstanceClass(AnimBPFinder.Class);
		}
		CharMesh->SetRelativeLocation(FVector(0.0f, 0.0f, -96.0f));
		CharMesh->SetRelativeRotation(FRotator(0.0f, -90.0f, 0.0f));
		CharMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}

	SpringArmComponent = CreateDefaultSubobject<USpringArmComponent>(TEXT("SpringArmComponent"));
	SpringArmComponent->SetupAttachment(RootComponent);
	SpringArmComponent->TargetArmLength = 320.0f;
	SpringArmComponent->SocketOffset = FVector(0.0f, 45.0f, 65.0f);
	SpringArmComponent->bUsePawnControlRotation = true;

	CameraComponent = CreateDefaultSubobject<UCameraComponent>(TEXT("CameraComponent"));
	CameraComponent->SetupAttachment(SpringArmComponent, USpringArmComponent::SocketName);
	CameraComponent->bUsePawnControlRotation = false;

	if (UClass* InteractorClass = FindObject<UClass>(nullptr, TEXT("/Script/ExampleInteraction.EI_InteractorComponent")))
	{
		InteractorComponent = Cast<UActorComponent>(
			CreateDefaultSubobject(
				TEXT("InteractorComponent"),
				UActorComponent::StaticClass(),
				InteractorClass,
				/*bIsRequired=*/false,
				/*bIsTransient=*/false));
		if (InteractorComponent)
		{
			if (FFloatProperty* OffsetProp = FindFProperty<FFloatProperty>(InteractorClass, TEXT("DetectionBoxForwardOffset"))) OffsetProp->SetPropertyValue_InContainer(InteractorComponent, 130.0f);
			if (FStructProperty* ExtentProp = FindFProperty<FStructProperty>(InteractorClass, TEXT("DetectionBoxHalfExtent"))) *ExtentProp->ContainerPtrToValuePtr<FVector>(InteractorComponent) = FVector(110.0f, 110.0f, 120.0f);
			if (FBoolProperty* LosProp = FindFProperty<FBoolProperty>(InteractorClass, TEXT("bCheckLineOfSight"))) LosProp->SetPropertyValue_InContainer(InteractorComponent, true);
		}
	}

	HeldItemVisualComponent = CreateDefaultSubobject<UNI_HeldItemVisualComponent>(TEXT("HeldItemVisualComponent"));
	if (FProperty* Prop = UNI_HeldItemVisualComponent::StaticClass()->FindPropertyByName(TEXT("bAutoSyncHeldItemWithHotbar")))
	{
		*Prop->ContainerPtrToValuePtr<bool>(HeldItemVisualComponent) = true;
	}

	OffHandMeshComponent = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("OffHandMeshComponent"));
	if (OffHandMeshComponent && GetMesh())
	{
		const FName LeftAttachSocket = GetMesh()->DoesSocketExist(TEXT("hand_lSocket")) ? FName(TEXT("hand_lSocket")) : FName(TEXT("hand_l"));
		OffHandMeshComponent->SetupAttachment(GetMesh(), LeftAttachSocket);
		OffHandMeshComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		OffHandMeshComponent->SetRelativeScale3D(FVector(0.32f));
		OffHandMeshComponent->SetVisibility(false);
	}

	OffHandColorSurfaceMaterial = TSoftObjectPtr<UMaterialInterface>(
		FSoftObjectPath(TEXT("/NormalInventory/Art/Materials/M_NI_ColorSurface.M_NI_ColorSurface")));
	OffHandFallbackMesh = TSoftObjectPtr<UStaticMesh>(
		FSoftObjectPath(TEXT("/Engine/BasicShapes/Sphere.Sphere")));

	AbilitySystemComponent = CreateDefaultSubobject<UAbilitySystemComponent>(TEXT("AbilitySystemComponent"));
	AbilitySystemComponent->SetIsReplicated(true);

	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = false;
	bUseControllerRotationRoll = false;

	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->bOrientRotationToMovement = true;
		MoveComp->RotationRate = FRotator(0.0f, 540.0f, 0.0f);
		MoveComp->JumpZVelocity = 600.f;
		MoveComp->AirControl = 0.2f;
	}
}

void ANI_DemoCharacter::PostInitializeComponents()
{
	Super::PostInitializeComponents();
	if (!InteractorComponent)
	{
		if (UClass* InteractorClass = FindObject<UClass>(nullptr, TEXT("/Script/ExampleInteraction.EI_InteractorComponent")))
		{
			InteractorComponent = NewObject<UActorComponent>(this, InteractorClass, TEXT("InteractorComponent"));
			if (InteractorComponent)
			{
				InteractorComponent->SetNetAddressable();
				if (FFloatProperty* OffsetProp = FindFProperty<FFloatProperty>(InteractorClass, TEXT("DetectionBoxForwardOffset"))) OffsetProp->SetPropertyValue_InContainer(InteractorComponent, 130.0f);
				if (FStructProperty* ExtentProp = FindFProperty<FStructProperty>(InteractorClass, TEXT("DetectionBoxHalfExtent"))) *ExtentProp->ContainerPtrToValuePtr<FVector>(InteractorComponent) = FVector(110.0f, 110.0f, 120.0f);
				if (FBoolProperty* LosProp = FindFProperty<FBoolProperty>(InteractorClass, TEXT("bCheckLineOfSight"))) LosProp->SetPropertyValue_InContainer(InteractorComponent, true);
				InteractorComponent->RegisterComponent();
			}
		}
	}
}

void ANI_DemoCharacter::MoveForward(float Value)
{
	if (!Controller || FMath::IsNearlyZero(Value)) return;
	const FRotator YawRotation(0.f, Controller->GetControlRotation().Yaw, 0.f);
	const FVector Direction = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::X);
	AddMovementInput(Direction, Value);
}

void ANI_DemoCharacter::MoveRight(float Value)
{
	if (!Controller || FMath::IsNearlyZero(Value)) return;
	const FRotator YawRotation(0.f, Controller->GetControlRotation().Yaw, 0.f);
	const FVector Direction = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::Y);
	AddMovementInput(Direction, Value);
}

void ANI_DemoCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ANI_DemoCharacter, ReplicatedEquippedEntries);
	DOREPLIFETIME(ANI_DemoCharacter, bIsTorchLit);
}

void ANI_DemoCharacter::BeginPlay()
{
	Super::BeginPlay();

	if (AbilitySystemComponent)
	{
		AbilitySystemComponent->InitAbilityActorInfo(this, this);
		AbilitySystemComponent->AddGameplayEventTagContainerDelegate(
			FGameplayTagContainer(TAG_GameplayEvent_Root.GetTag()),
			FGameplayEventTagMulticastDelegate::FDelegate::CreateUObject(this, &ANI_DemoCharacter::HandleGameplayEventReceived));
	}

	if (HeldItemVisualComponent)
	{
		if (!HeldItemVisualComponent->OnHeldItemVisualApplied.IsBoundToObject(this))
		{
			HeldItemVisualComponent->OnHeldItemVisualApplied.AddUObject(this, &ANI_DemoCharacter::SyncTorchVisualState);
		}
		HeldItemVisualComponent->OnHeldItemTagChanged.AddUniqueDynamic(this, &ANI_DemoCharacter::HandleHeldItemTagChanged);
	}

	SyncOffHandVisual();
	SyncEquipmentGameplayEffects();
	SyncTorchVisualState();
}

void ANI_DemoCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (HeldItemVisualComponent)
	{
		HeldItemVisualComponent->OnHeldItemVisualApplied.RemoveAll(this);
		HeldItemVisualComponent->OnHeldItemTagChanged.RemoveDynamic(this, &ANI_DemoCharacter::HandleHeldItemTagChanged);
	}
	Super::EndPlay(EndPlayReason);
}

void ANI_DemoCharacter::HandleGameplayEventReceived(FGameplayTag EventTag, const FGameplayEventData* Payload)
{
	const float Magnitude = Payload ? Payload->EventMagnitude : 0.0f;
	const FString EventMsg = FString::Printf(TEXT("Received GAS Event [%s] Magnitude=%.1f on %s"),
		*EventTag.ToString(), Magnitude, *GetNameSafe(this));

	if (ANI_DemoPlayerController* DemoPC = Cast<ANI_DemoPlayerController>(GetController()))
	{
		DemoPC->Client_AppendAuditLog(TEXT("GAS"), EventMsg, FLinearColor(0.25f, 0.95f, 0.55f));
	}
	if (IsLocallyControlled() && !GIsAutomationTesting && GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 3.5f, FColor::Emerald, FString::Printf(TEXT("[GAS] %s (+%.1f)"), *EventTag.ToString(), Magnitude));
	}
}

bool ANI_DemoCharacter::HasActiveTorchInHand() const
{
	if (HeldItemVisualComponent && HeldItemVisualComponent->GetHeldItemTag().MatchesTag(GameItems::Tools::Torch.GetTag())) return true;
	if (const FNI_ItemManifest* MainFound = EquippedItems.Find(Equipment::Slot::MainHand.GetTag()))
	{
		if (MainFound->GetItemTypeTag().MatchesTag(GameItems::Tools::Torch.GetTag())) return true;
	}
	if (const FNI_ItemManifest* OffFound = EquippedItems.Find(Equipment::Slot::OffHand.GetTag()))
	{
		if (OffFound->GetItemTypeTag().MatchesTag(GameItems::Tools::Torch.GetTag())) return true;
	}
	return false;
}

void ANI_DemoCharacter::HandleHeldItemTagChanged(FGameplayTag OldHeldItemTag, FGameplayTag NewHeldItemTag)
{
	(void)OldHeldItemTag;
	(void)NewHeldItemTag;

	if (HasAuthority() && bIsTorchLit && !HasActiveTorchInHand())
	{
		bIsTorchLit = false;
		ForceNetUpdate();
	}
	SyncTorchVisualState();
}

void ANI_DemoCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if ((!bSimulateOverTimeDurabilityDrain && !bIsTorchLit) || !HasAuthority())
	{
		OverTimeDrainAccumulator = 0.0f;
		return;
	}

	if (bIsTorchLit && !HasActiveTorchInHand())
	{
		bIsTorchLit = false;
		SyncTorchVisualState();
		ForceNetUpdate();
		OverTimeDrainAccumulator = 0.0f;
		return;
	}

	OverTimeDrainAccumulator += DeltaSeconds;
	if (OverTimeDrainAccumulator < 0.5f) return;

	const float DrainStepSeconds = OverTimeDrainAccumulator;
	OverTimeDrainAccumulator = 0.0f;

	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetController()))
	{
		if (UNI_InventoryBaseComponent* Inv = PC->GetMainInventory())
		{
			if (bSimulateOverTimeDurabilityDrain)
			{
				Inv->ConsumeEquippedItemDurabilityOverTime(this, Equipment::Slot::MainHand.GetTag(), DrainStepSeconds);

				const TArray<UNI_InventoryItem*> AllItems = Inv->GetAllInventoryItems();
				for (UNI_InventoryItem* Item : AllItems)
				{
					if (!IsValid(Item)) continue;
					if (const FNI_DurabilityFragment* DurFrag = Item->GetItemManifest().GetFragment<FNI_DurabilityFragment>())
					{
						if (DurFrag->GetConsumptionMode() == ENI_DurabilityConsumptionMode::OverTime)
						{
							Inv->ConsumeItemDurabilityOverTime(Item, DrainStepSeconds);
						}
					}
				}
			}
			else if (bIsTorchLit)
			{
				bool bDepletedNow = false;
				if (const FNI_ItemManifest* MainFound = EquippedItems.Find(Equipment::Slot::MainHand.GetTag());
					MainFound && MainFound->GetItemTypeTag().MatchesTag(GameItems::Tools::Torch.GetTag()))
				{
					const FNI_ItemUseResult Res = Inv->ConsumeEquippedItemDurabilityOverTime(this, Equipment::Slot::MainHand.GetTag(), DrainStepSeconds);
					bDepletedNow = !Res.bSuccess || Res.RemainingDurability <= KINDA_SMALL_NUMBER;
				}
				else if (const FNI_ItemManifest* OffFound = EquippedItems.Find(Equipment::Slot::OffHand.GetTag());
					OffFound && OffFound->GetItemTypeTag().MatchesTag(GameItems::Tools::Torch.GetTag()))
				{
					const FNI_ItemUseResult Res = Inv->ConsumeEquippedItemDurabilityOverTime(this, Equipment::Slot::OffHand.GetTag(), DrainStepSeconds);
					bDepletedNow = !Res.bSuccess || Res.RemainingDurability <= KINDA_SMALL_NUMBER;
				}
				else if (UNI_InventoryItem* HotbarItem = Inv->GetSelectedHotbarItem();
					IsValid(HotbarItem) && HotbarItem->GetItemTypeTag().MatchesTag(GameItems::Tools::Torch.GetTag()))
				{
					const FNI_ItemUseResult Res = Inv->ConsumeItemDurabilityOverTime(HotbarItem, DrainStepSeconds);
					bDepletedNow = !Res.bSuccess || Res.RemainingDurability <= KINDA_SMALL_NUMBER;
				}

				if (bDepletedNow)
				{
					bIsTorchLit = false;
					SyncTorchVisualState();
					ForceNetUpdate();
					PC->Client_AppendAuditLog(TEXT("Torch"), TEXT("永恒火把耐久已耗尽 (0/60)，火焰自动熄灭"), FLinearColor::Yellow);
				}
			}
		}
	}
}

void ANI_DemoCharacter::OnRep_EquippedEntries()
{
	EquippedItems.Empty();
	for (const FNI_DemoEquippedSlotEntry& Entry : ReplicatedEquippedEntries)
	{
		EquippedItems.Add(Entry.SlotTag, Entry.Manifest);
	}

	if (HeldItemVisualComponent)
	{
		if (!HeldItemVisualComponent->OnHeldItemVisualApplied.IsBoundToObject(this))
		{
			HeldItemVisualComponent->OnHeldItemVisualApplied.AddUObject(this, &ANI_DemoCharacter::SyncTorchVisualState);
		}
		HeldItemVisualComponent->OnHeldItemTagChanged.AddUniqueDynamic(this, &ANI_DemoCharacter::HandleHeldItemTagChanged);
	}

	SyncOffHandVisual();
	SyncEquipmentGameplayEffects();
	SyncTorchVisualState();

	// 通知本地客户端主背包刷新视图，驱动 UNI_EquipmentSlotWidget 立即更新主副手图标
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetController()))
	{
		if (UNI_InventoryBaseComponent* Inv = PC->GetMainInventory())
		{
			Inv->OnInventoryViewChanged.Broadcast();
		}
	}
}

void ANI_DemoCharacter::OnRep_TorchLit()
{
	SyncTorchVisualState();
}

void ANI_DemoCharacter::SyncOffHandVisual()
{
	if (!OffHandMeshComponent || GetNetMode() == NM_DedicatedServer) return;

	if (GetMesh())
	{
		const FName LeftAttachSocket = GetMesh()->DoesSocketExist(TEXT("hand_lSocket")) ? FName(TEXT("hand_lSocket")) : FName(TEXT("hand_l"));
		if (OffHandMeshComponent->GetAttachSocketName() != LeftAttachSocket)
		{
			OffHandMeshComponent->AttachToComponent(GetMesh(), FAttachmentTransformRules::SnapToTargetNotIncludingScale, LeftAttachSocket);
		}
	}

	const FNI_ItemManifest* OffFound = EquippedItems.Find(Equipment::Slot::OffHand.GetTag());
	if (!OffFound || !OffFound->GetItemTypeTag().IsValid())
	{
		OffHandMeshComponent->SetStaticMesh(nullptr);
		OffHandMeshComponent->SetVisibility(false);
		return;
	}

	UStaticMesh* MeshToUse = nullptr;
	if (UNI_ItemDefinition* Def = UNI_ItemRegistrySubsystem::FindDefinition(this, OffFound->GetItemTypeTag()))
	{
		if (!Def->GetHandStaticMesh().IsNull()) MeshToUse = Def->GetHandStaticMesh().LoadSynchronous();
		if (!MeshToUse && !Def->GetWorldStaticMesh().IsNull()) MeshToUse = Def->GetWorldStaticMesh().LoadSynchronous();
	}
	if (!MeshToUse)
	{
		if (!IsValid(CachedOffHandFallbackMesh) && !OffHandFallbackMesh.IsNull())
		{
			CachedOffHandFallbackMesh = OffHandFallbackMesh.LoadSynchronous();
		}
		MeshToUse = CachedOffHandFallbackMesh;
	}

	OffHandMeshComponent->SetStaticMesh(MeshToUse);
	OffHandMeshComponent->SetVisibility(MeshToUse != nullptr);

	if (MeshToUse && MeshToUse->GetPathName().StartsWith(TEXT("/Engine/BasicShapes/")))
	{
		if (!IsValid(OffHandMID))
		{
			if (!IsValid(CachedOffHandBaseMaterial) && !bOffHandMaterialLoadAttempted)
			{
				bOffHandMaterialLoadAttempted = true;
				if (!OffHandColorSurfaceMaterial.IsNull())
				{
					CachedOffHandBaseMaterial = OffHandColorSurfaceMaterial.LoadSynchronous();
				}
				if (!IsValid(CachedOffHandBaseMaterial))
				{
					CachedOffHandBaseMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
				}
			}
			if (IsValid(CachedOffHandBaseMaterial))
			{
				OffHandMID = UMaterialInstanceDynamic::Create(CachedOffHandBaseMaterial, this);
			}
		}
		if (IsValid(OffHandMID))
		{
			const FGameplayTag OffTag = OffFound->GetItemTypeTag();
			const bool bIsRedPotion = OffTag.MatchesTag(GameItems::Consumables::Potions::Red::Small.GetTag())
				|| OffTag.MatchesTag(GameItems::Consumables::Potions::Red::Large.GetTag());
			const bool bIsBluePotion = OffTag.MatchesTag(GameItems::Consumables::Potions::Blue::Small.GetTag())
				|| OffTag.MatchesTag(GameItems::Consumables::Potions::Blue::Large.GetTag());
			const FLinearColor Tint = bIsRedPotion
				? FLinearColor(0.92f, 0.16f, 0.22f, 1.0f)
				: (bIsBluePotion ? FLinearColor(0.16f, 0.45f, 0.96f, 1.0f) : FLinearColor(0.88f, 0.65f, 0.18f, 1.0f));
			OffHandMID->SetVectorParameterValue(TEXT("BaseColor"), Tint);
			OffHandMID->SetVectorParameterValue(TEXT("Color"), Tint);
			OffHandMeshComponent->SetMaterial(0, OffHandMID);
		}
	}
}

void ANI_DemoCharacter::SyncEquipmentGameplayEffects()
{
	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->MaxWalkSpeed = EquippedItems.Contains(Equipment::Slot::MainHand.GetTag()) ? 650.0f : 500.0f;
	}
}

void ANI_DemoCharacter::SyncTorchVisualState()
{
	TInlineComponentArray<UPointLightComponent*> DirectLights(this);
	for (UPointLightComponent* PtLight : DirectLights)
	{
		if (IsValid(PtLight) && PtLight->IsVisible() != bIsTorchLit)
		{
			PtLight->SetVisibility(bIsTorchLit, true);
		}
	}

	TInlineComponentArray<UChildActorComponent*> ChildActorComps(this);
	for (UChildActorComponent* ChildComp : ChildActorComps)
	{
		if (!IsValid(ChildComp)) continue;
		AActor* ChildActor = ChildComp->GetChildActor();
		if (!IsValid(ChildActor)) continue;
		TInlineComponentArray<UPointLightComponent*> ChildLights(ChildActor);
		for (UPointLightComponent* PtLight : ChildLights)
		{
			if (IsValid(PtLight) && PtLight->IsVisible() != bIsTorchLit)
			{
				PtLight->SetVisibility(bIsTorchLit, true);
			}
		}
	}
}

bool ANI_DemoCharacter::ToggleOrUseSecondaryHandAction(ANI_DemoPlayerController* RequestingPC)
{
	if (!HasAuthority()) return false;

	ANI_DemoPlayerController* DemoPC = RequestingPC ? RequestingPC : Cast<ANI_DemoPlayerController>(GetController());
	UNI_InventoryBaseComponent* MainInv = DemoPC ? DemoPC->GetMainInventory() : nullptr;

	// 1. 若当前手持（主手/副手/快捷栏选中）为火把，则右键切换点亮/熄灭
	const FNI_ItemManifest* TorchManifest = nullptr;
	if (const FNI_ItemManifest* MainFound = EquippedItems.Find(Equipment::Slot::MainHand.GetTag());
		MainFound && MainFound->GetItemTypeTag().MatchesTag(GameItems::Tools::Torch.GetTag()))
	{
		TorchManifest = MainFound;
	}
	else if (const FNI_ItemManifest* OffFound = EquippedItems.Find(Equipment::Slot::OffHand.GetTag());
		OffFound && OffFound->GetItemTypeTag().MatchesTag(GameItems::Tools::Torch.GetTag()))
	{
		TorchManifest = OffFound;
	}
	else if (MainInv)
	{
		if (UNI_InventoryItem* HotbarItem = MainInv->GetSelectedHotbarItem();
			IsValid(HotbarItem) && HotbarItem->GetItemTypeTag().MatchesTag(GameItems::Tools::Torch.GetTag()))
		{
			TorchManifest = &HotbarItem->GetItemManifest();
		}
	}

	if (TorchManifest)
	{
		const FNI_DurabilityFragment* DurFrag = TorchManifest->GetFragment<FNI_DurabilityFragment>();
		if (!bIsTorchLit && DurFrag && DurFrag->IsDepleted())
		{
			if (DemoPC)
			{
				DemoPC->Client_AppendAuditLog(TEXT("Torch"), TEXT("永恒火把耐久已耗尽 (0/60)，无法点亮"), FLinearColor::Yellow);
			}
			return false;
		}

		bIsTorchLit = !bIsTorchLit;
		SyncTorchVisualState();
		ForceNetUpdate();
		if (DemoPC)
		{
			DemoPC->Client_AppendAuditLog(
				TEXT("Torch"),
				bIsTorchLit ? TEXT("永恒火把已点亮（持续消耗耐久）") : TEXT("永恒火把已熄灭（停止消耗耐久）"),
				bIsTorchLit ? FLinearColor(1.0f, 0.72f, 0.18f) : FLinearColor(0.65f, 0.75f, 0.85f));
		}
		return true;
	}

	// 2. 否则若副手装备了消耗品（如药水），右键快捷饮用
	if (FNI_ItemManifest* OffFound = EquippedItems.Find(Equipment::Slot::OffHand.GetTag()))
	{
		if (OffFound->GetFragment<FNI_ConsumableFragment>() != nullptr)
		{
			const FNI_ItemManifest OffManifestCopy = *OffFound;
			FGameplayTag FailureTag;
			const bool bConsumed = UseItem(this, OffManifestCopy, FailureTag);
			if (bConsumed)
			{
				FNI_StackableFragment* StackFrag = OffFound->GetMutableFragment<FNI_StackableFragment>();
				if (StackFrag && StackFrag->GetStackCount() > 1)
				{
					StackFrag->SetStackCount(StackFrag->GetStackCount() - 1);
				}
				else
				{
					EquippedItems.Remove(Equipment::Slot::OffHand.GetTag());
				}
				SyncReplicatedEquippedEntries();
				SyncOffHandVisual();
				SyncEquipmentGameplayEffects();
				ForceNetUpdate();
				if (DemoPC)
				{
					DemoPC->Client_AppendAuditLog(
						TEXT("OffHand"),
						FString::Printf(TEXT("副手快捷使用消耗品 [%s]"), *OffManifestCopy.GetItemTypeTag().ToString()),
						FLinearColor(0.35f, 0.95f, 0.45f));
				}
				return true;
			}
		}
	}

	// 3. 若当前快捷栏选中的是携带容器物品（如空间折叠袋），右键直接切换打开/关闭
	if (MainInv)
	{
		if (UNI_InventoryItem* HotbarItem = MainInv->GetSelectedHotbarItem();
			IsValid(HotbarItem) && HotbarItem->GetItemManifest().GetFragment<FNI_ContainerFragment>() != nullptr)
		{
			if (MainInv->HasActiveInventoryInteraction())
			{
				MainInv->EndInventoryInteraction();
			}
			else
			{
				MainInv->RequestOpenItemContainer(MainInv, HotbarItem->GetItemInstanceId());
			}
			if (DemoPC)
			{
				DemoPC->Client_AppendAuditLog(
					TEXT("Container"),
					FString::Printf(TEXT("快捷栏右键切换空间折叠袋 [%s]"), *HotbarItem->GetItemTypeTag().ToString()),
					FLinearColor(0.35f, 0.85f, 1.0f));
			}
			return true;
		}
	}

	return false;
}

void ANI_DemoCharacter::SyncReplicatedEquippedEntries()
{
	ReplicatedEquippedEntries.Reset();
	for (const auto& KVP : EquippedItems)
	{
		ReplicatedEquippedEntries.Add(FNI_DemoEquippedSlotEntry{ KVP.Key, KVP.Value });
	}

	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetController()))
	{
		if (UNI_InventoryBaseComponent* Inv = PC->GetMainInventory())
		{
			Inv->OnInventoryViewChanged.Broadcast();
		}
	}
}

bool ANI_DemoCharacter::CanEquipItem(AActor* TargetActor, const FGameplayTag& SlotTag, const FNI_ItemManifest& Manifest, FGameplayTag& OutFailureTag) const
{
	if (TargetActor && TargetActor != this) return false;

	if (SlotTag.MatchesTagExact(Equipment::Slot::MainHand.GetTag()))
	{
		const FGameplayTag ItemTag = Manifest.GetItemTypeTag();
		const bool bValid = ItemTag.MatchesTag(GameItems::Tools::Category.GetTag()) ||
			ItemTag.MatchesTag(GameItems::Craftables::ScorchPetalBlossom.GetTag()) ||
			ItemTag.MatchesTag(GameItems::Weapons::Category.GetTag());
		if (!bValid)
		{
			OutFailureTag = NI::Equipment::Failure::SlotMismatch.GetTag();
			return false;
		}
		return true;
	}

	if (SlotTag.MatchesTagExact(Equipment::Slot::OffHand.GetTag()))
	{
		const FGameplayTag ItemTag = Manifest.GetItemTypeTag();
		const bool bValid = ItemTag.MatchesTag(GameItems::Consumables::Category.GetTag());
		if (!bValid)
		{
			OutFailureTag = NI::Equipment::Failure::SlotMismatch.GetTag();
			return false;
		}
		return true;
	}

	OutFailureTag = NI::Equipment::Failure::SlotMismatch.GetTag();
	return false;
}

FNI_EquipmentOperationResult ANI_DemoCharacter::EquipItem(AActor* TargetActor, const FGameplayTag& SlotTag, const FNI_ItemManifest& Manifest)
{
	if (!HasAuthority()) return FNI_EquipmentOperationResult{ false, SlotTag, NI::Equipment::Failure::SlotMismatch.GetTag(), FNI_ItemManifest() };

	FGameplayTag FailureTag;
	if (!CanEquipItem(TargetActor, SlotTag, Manifest, FailureTag)) return FNI_EquipmentOperationResult{ false, SlotTag, FailureTag, FNI_ItemManifest() };

	FNI_ItemManifest DisplacedManifest;
	if (const FNI_ItemManifest* Found = EquippedItems.Find(SlotTag))
	{
		DisplacedManifest = *Found;
	}

	EquippedItems.Add(SlotTag, Manifest);
	SyncReplicatedEquippedEntries();
	SyncOffHandVisual();
	SyncEquipmentGameplayEffects();

	if (SlotTag.MatchesTagExact(Equipment::Slot::MainHand.GetTag()) && HeldItemVisualComponent)
	{
		HeldItemVisualComponent->SetHeldItemTag(Manifest.GetItemTypeTag());
	}
	SyncTorchVisualState();

	return FNI_EquipmentOperationResult{ true, SlotTag, FGameplayTag::EmptyTag, DisplacedManifest };
}

FNI_EquipmentOperationResult ANI_DemoCharacter::UnequipItem(AActor* TargetActor, const FGameplayTag& SlotTag)
{
	if (!HasAuthority()) return FNI_EquipmentOperationResult{ false, SlotTag, NI::Equipment::Failure::SlotMismatch.GetTag(), FNI_ItemManifest() };

	if (TargetActor && TargetActor != this) return FNI_EquipmentOperationResult{ false, SlotTag, NI::Equipment::Failure::SlotMismatch.GetTag(), FNI_ItemManifest() };

	const FNI_ItemManifest* Found = EquippedItems.Find(SlotTag);
	if (!Found) return FNI_EquipmentOperationResult{ false, SlotTag, NI::Equipment::Failure::SlotMismatch.GetTag(), FNI_ItemManifest() };

	FNI_ItemManifest DisplacedManifest = *Found;
	EquippedItems.Remove(SlotTag);
	SyncReplicatedEquippedEntries();
	SyncOffHandVisual();
	SyncEquipmentGameplayEffects();

	if (SlotTag.MatchesTagExact(Equipment::Slot::MainHand.GetTag()) && HeldItemVisualComponent)
	{
		FGameplayTag FallbackHotbarTag = FGameplayTag::EmptyTag;
		if (const ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetController()))
		{
			if (const UNI_InventoryBaseComponent* Inv = PC->GetMainInventory())
			{
				if (const UNI_InventoryItem* HotbarItem = Inv->GetSelectedHotbarItem())
				{
					FallbackHotbarTag = HotbarItem->GetItemTypeTag();
				}
			}
		}
		HeldItemVisualComponent->SetHeldItemTag(FallbackHotbarTag);
	}
	if (DisplacedManifest.GetItemTypeTag().MatchesTag(GameItems::Tools::Torch.GetTag()))
	{
		bIsTorchLit = false;
	}
	SyncTorchVisualState();

	return FNI_EquipmentOperationResult{ true, SlotTag, FGameplayTag::EmptyTag, DisplacedManifest };
}

bool ANI_DemoCharacter::GetEquippedItemManifest(AActor* TargetActor, const FGameplayTag& SlotTag, FNI_ItemManifest& OutManifest) const
{
	if (TargetActor && TargetActor != this) return false;
	if (const FNI_ItemManifest* Found = EquippedItems.Find(SlotTag))
	{
		OutManifest = *Found;
		return true;
	}
	return false;
}

void ANI_DemoCharacter::GetAllEquippedSlots(AActor* TargetActor, TArray<FGameplayTag>& OutSlots) const
{
	OutSlots.Reset();
	if (TargetActor && TargetActor != this) return;
	EquippedItems.GetKeys(OutSlots);
}

void ANI_DemoCharacter::GetSupportedEquipmentSlots(AActor* TargetActor, TArray<FGameplayTag>& OutSlots) const
{
	OutSlots.Reset();
	if (TargetActor && TargetActor != this) return;
	OutSlots.AddUnique(Equipment::Slot::MainHand.GetTag());
	OutSlots.AddUnique(Equipment::Slot::OffHand.GetTag());
}

APlayerController* ANI_DemoCharacter::ResolveUserPlayerController(AActor* User) const
{
	if (APlayerController* UserPC = Cast<APlayerController>(User)) return UserPC;
	if (const APawn* UserPawn = Cast<APawn>(User))
	{
		if (APlayerController* PawnPC = Cast<APlayerController>(UserPawn->GetController())) return PawnPC;
	}
	return Cast<APlayerController>(GetController());
}

bool ANI_DemoCharacter::CanUseItem(AActor* User, const FNI_ItemManifest& Manifest, FGameplayTag& OutFailureTag) const
{
	(void)OutFailureTag;
	const FNI_ConsumableFragment* Frag = Manifest.GetFragment<FNI_ConsumableFragment>();
	APlayerController* PC = ResolveUserPlayerController(User);
	if (!bEnableCustomItemUseHandlerOverride) return Frag != nullptr && Frag->CanConsume(PC);
	return !Frag || Frag->CanConsume(PC);
}

bool ANI_DemoCharacter::UseItem(AActor* User, const FNI_ItemManifest& Manifest, FGameplayTag& OutFailureTag)
{
	(void)OutFailureTag;
	if (!HasAuthority()) return false;

	APlayerController* PC = ResolveUserPlayerController(User);

	TInstancedStruct<FNI_ItemFragment> ConsumableCopy;
	for (const TInstancedStruct<FNI_ItemFragment>& FragInst : Manifest.GetFragments())
	{
		if (FragInst.GetPtr<FNI_ConsumableFragment>())
		{
			ConsumableCopy = FragInst;
			break;
		}
	}
	FNI_ConsumableFragment* Frag = ConsumableCopy.GetMutablePtr<FNI_ConsumableFragment>();

	if (!bEnableCustomItemUseHandlerOverride)
	{
		if (!Frag) return false;
		return Frag->OnConsume(PC);
	}

	if (Frag)
	{
		if (!Frag->OnConsume(PC)) return false;
		Frag->OnConsume(PC);
	}
	if (ANI_DemoPlayerController* DemoPC = Cast<ANI_DemoPlayerController>(PC))
	{
		DemoPC->Client_AppendAuditLog(
			TEXT("ItemUseHandler"),
			FString::Printf(TEXT("Custom INI_ItemUseHandlerInterface intercepted [%s] on %s (2x effect applied)"),
				*Manifest.GetItemTypeTag().ToString(), *GetNameSafe(this)),
			FLinearColor(0.2f, 1.0f, 0.4f));
	}
	return true;
}
