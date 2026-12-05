// Copyright @Xilan

#include "Solvers/NI_InventoryStatics.h"
#include "Components/NI_InventoryBaseComponent.h"
#include "Components/NI_ItemComponent.h"
#include "Data/NI_InventoryItem.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Ports/NI_EquipmentProviderInterface.h"
#include "UI/NI_InventoryBaseWidget.h"
#include "UObject/Package.h"

UNI_InventoryBaseComponent* UNI_InventoryStatics::GetInventoryComponent(const APlayerController* PlayerController)
{
	return ResolveAutoResolveTargetFor(const_cast<APlayerController*>(PlayerController));
}

UNI_InventoryBaseComponent* UNI_InventoryStatics::ResolveAutoResolveTargetFor(AActor* Owner)
{
	auto FindOnActor = [](const AActor* Actor) -> UNI_InventoryBaseComponent*
	{
		if (!IsValid(Actor)) return nullptr;
		TArray<UNI_InventoryBaseComponent*> Components;
		Actor->GetComponents<UNI_InventoryBaseComponent>(Components);
		for (UNI_InventoryBaseComponent* Comp : Components)
		{
			if (IsValid(Comp) && Comp->IsAutoResolveTarget()) return Comp;
		}
		return nullptr;
	};

	if (!IsValid(Owner)) return nullptr;

	// 1) Owner 自身
	if (UNI_InventoryBaseComponent* Direct = FindOnActor(Owner)) return Direct;

	// 2) Owner 是 Pawn -> 上溯到 Controller
	if (const APawn* OwnerPawn = Cast<APawn>(Owner))
	{
		if (AController* C = OwnerPawn->GetController())
		{
			if (UNI_InventoryBaseComponent* OnCtl = FindOnActor(C)) return OnCtl;
		}
	}

	// 3) Owner 是 Controller -> 下溯到 Pawn
	if (AController* OwnerCtl = Cast<AController>(Owner))
	{
		if (APawn* OwnerPawn2 = OwnerCtl->GetPawn())
		{
			if (UNI_InventoryBaseComponent* OnPawn = FindOnActor(OwnerPawn2)) return OnPawn;
		}
	}

	return nullptr;
}

ENI_ItemCategory UNI_InventoryStatics::GetItemCategoryFromItemComponent(UNI_ItemComponent* ItemComponent)
{
	if (IsValid(ItemComponent)) return ItemComponent->GetItemManifest().GetItemCategory();
	return ENI_ItemCategory::None;
}

void UNI_InventoryStatics::ItemHovered(APlayerController* PlayerController, UNI_InventoryItem* Item)
{
	if (!IsValid(Item)) return;

	UNI_InventoryBaseComponent* IC = GetInventoryComponent(PlayerController);
	if (!IsValid(IC)) return;

	UNI_InventoryBaseWidget* IB = IC->GetInventoryMenu();
	if (!IsValid(IB)) return;

	if (IB->HasHoverItem()) return;

	IB->OnItemHovered(Item);
}

void UNI_InventoryStatics::ItemUnhovered(APlayerController* PlayerController)
{
	UNI_InventoryBaseComponent* IC = GetInventoryComponent(PlayerController);
	if (!IsValid(IC)) return;

	UNI_InventoryBaseWidget* IB = IC->GetInventoryMenu();
	if (!IsValid(IB)) return;

	IB->OnItemUnHovered();
}

UNI_InventoryBaseWidget* UNI_InventoryStatics::GetInventoryWidget(APlayerController* PC)
{
	UNI_InventoryBaseComponent* IC = GetInventoryComponent(PC);
	if (!IsValid(IC)) return nullptr;
	return IC->GetInventoryMenu();
}

FString UNI_InventoryStatics::NormalizePieObjectPath(const UObject* Object)
{
	if (!IsValid(Object)) return FString();
	return NormalizePieObjectPath(Object->GetPathName());
}

FString UNI_InventoryStatics::NormalizePieObjectPath(const FString& ObjectPath)
{
	FString Result = UWorld::RemovePIEPrefix(ObjectPath);
	const FString PIEPrefix(TEXT("UEDPIE_"));
	int32 PrefixIndex = Result.Find(PIEPrefix, ESearchCase::CaseSensitive);
	while (PrefixIndex != INDEX_NONE)
	{
		int32 EndIndex = PrefixIndex + PIEPrefix.Len();
		while (EndIndex < Result.Len() && FChar::IsDigit(Result[EndIndex]))
		{
			++EndIndex;
		}

		if (EndIndex < Result.Len() && Result[EndIndex] == TCHAR('_'))
		{
			++EndIndex;
			Result.RemoveAt(PrefixIndex, EndIndex - PrefixIndex, EAllowShrinking::No);
			PrefixIndex = Result.Find(PIEPrefix, ESearchCase::CaseSensitive);
			continue;
		}

		PrefixIndex = Result.Find(PIEPrefix, ESearchCase::CaseSensitive, ESearchDir::FromStart, PrefixIndex + PIEPrefix.Len());
	}
	return Result;
}

FName UNI_InventoryStatics::NormalizePieLevelPackageName(const UObject* WorldContextObject)
{
	if (!IsValid(WorldContextObject)) return NAME_None;

	FString LevelPackageName;
	if (const AActor* Actor = Cast<AActor>(WorldContextObject))
	{
		if (const ULevel* Level = Actor->GetLevel())
		{
			if (const UPackage* Package = Level->GetOutermost())
			{
				LevelPackageName = UWorld::RemovePIEPrefix(Package->GetName());
			}
		}
	}
	else if (const ULevel* DirectLevel = Cast<ULevel>(WorldContextObject))
	{
		if (const UPackage* Package = DirectLevel->GetOutermost())
		{
			LevelPackageName = UWorld::RemovePIEPrefix(Package->GetName());
		}
	}

	if (LevelPackageName.IsEmpty())
	{
		if (const UWorld* World = WorldContextObject->GetWorld())
		{
			if (const UPackage* Package = World->GetOutermost())
			{
				LevelPackageName = UWorld::RemovePIEPrefix(Package->GetName());
			}
		}
	}

	return LevelPackageName.IsEmpty() ? NAME_None : FName(*LevelPackageName);
}

INI_EquipmentProviderInterface* UNI_InventoryStatics::ResolveEquipmentProvider(
	const AActor* ContextActor,
	AActor** OutProviderActor)
{
	if (OutProviderActor) *OutProviderActor = nullptr;
	if (!IsValid(ContextActor)) return nullptr;

	AActor* MutableContext = const_cast<AActor*>(ContextActor);
	AController* Controller = Cast<AController>(MutableContext);
	if (!Controller)
	{
		if (const APawn* Pawn = Cast<APawn>(MutableContext)) Controller = Pawn->GetController();
		if (!Controller && MutableContext->GetInstigatorController()) Controller = MutableContext->GetInstigatorController();
	}

	auto TryGetProvider = [OutProviderActor](AActor* Candidate, AActor* TargetActorOverride = nullptr) -> INI_EquipmentProviderInterface*
	{
		if (!IsValid(Candidate)) return nullptr;
		AActor* EffectiveTarget = TargetActorOverride ? TargetActorOverride : Candidate;
		if (INI_EquipmentProviderInterface* Provider = Cast<INI_EquipmentProviderInterface>(Candidate))
		{
			if (OutProviderActor) *OutProviderActor = EffectiveTarget;
			return Provider;
		}
		for (UActorComponent* Comp : Candidate->GetComponents())
		{
			if (INI_EquipmentProviderInterface* Provider = Cast<INI_EquipmentProviderInterface>(Comp))
			{
				if (OutProviderActor) *OutProviderActor = EffectiveTarget;
				return Provider;
			}
		}
		return nullptr;
	};

	if (Controller)
	{
		APawn* Pawn = Controller->GetPawn();
		if (INI_EquipmentProviderInterface* Provider = TryGetProvider(Pawn)) return Provider;
		if (INI_EquipmentProviderInterface* Provider = TryGetProvider(Controller, Cast<APawn>(MutableContext) ? MutableContext : Cast<AActor>(Controller))) return Provider;
	}
	return TryGetProvider(MutableContext);
}
