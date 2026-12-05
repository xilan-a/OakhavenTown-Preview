// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Types/NI_GridType.h"
#include "NI_InventoryStatics.generated.h"

class AActor;
class APlayerController;
class INI_EquipmentProviderInterface;
class UNI_InventoryBaseComponent;
class UNI_InventoryBase;
class UNI_InventoryBaseWidget;
class UNI_InventoryItem;
class UNI_ItemComponent;

UCLASS()
class NORMALINVENTORY_API UNI_InventoryStatics : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
	
public:
	UFUNCTION(BlueprintPure, Category = "Inventory")
	static UNI_InventoryBaseComponent* GetInventoryComponent(const APlayerController* PlayerController);

	/**
	 * 在指定 Actor（及其 Pawn / Controller 上下游）上查找一个"可参与自动发现的" UNI_InventoryBaseComponent。
	 * 跳过 IsAutoResolveTarget()=false 的组件（典型：建造背包），返回第一个符合条件的。
	 * 通用替代 FindComponentByClass<UNI_InventoryBaseComponent> —— 后者按注册顺序返回，
	 * 在 PC 同时挂多个 NI Inventory 时不可靠。
	 */
	static UNI_InventoryBaseComponent* ResolveAutoResolveTargetFor(AActor* Owner);
	
	UFUNCTION(BlueprintCallable, Category = "Inventory")
	static ENI_ItemCategory GetItemCategoryFromItemComponent(UNI_ItemComponent* ItemComponent);

	UFUNCTION(BlueprintCallable, Category = "Inventory")
	static void ItemHovered(APlayerController* PlayerController, UNI_InventoryItem* Item);

	UFUNCTION(BlueprintCallable, Category = "Inventory")
	static void ItemUnhovered(APlayerController* PlayerController);

	static UNI_InventoryBaseWidget* GetInventoryWidget(APlayerController* PC);

	static FString NormalizePieObjectPath(const UObject* Object);
	static FString NormalizePieObjectPath(const FString& ObjectPath);
	static FName NormalizePieLevelPackageName(const UObject* WorldContextObject);
	static INI_EquipmentProviderInterface* ResolveEquipmentProvider(const AActor* ContextActor, AActor** OutProviderActor = nullptr);
};
