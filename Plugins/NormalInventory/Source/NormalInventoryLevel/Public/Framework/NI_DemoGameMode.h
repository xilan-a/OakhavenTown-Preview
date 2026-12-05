// Copyright @Cooker Dev / NormalInventory

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "SaveGame/NI_InventorySaveData.h"
#include "Components/NI_HighLightStaticMesh.h"
#include "NI_DemoGameMode.generated.h"

class ANI_ItemBaseActor;
class ANI_DemoPlayerController;
class UNI_ItemDefinition;

USTRUCT()
struct FNI_DemoZoneHPickupSnapshot
{
	GENERATED_BODY()

	UPROPERTY()
	TSubclassOf<ANI_ItemBaseActor> ActorClass;

	UPROPERTY()
	FTransform InitialTransform;

	UPROPERTY()
	TSoftObjectPtr<UNI_ItemDefinition> ItemDefinition;

	UPROPERTY()
	FNI_ItemManifest InitialManifest;

	UPROPERTY()
	FName PersistentPickupId = NAME_None;

	UPROPERTY()
	int32 InitialQuantity = 1;

	UPROPERTY()
	ENI_ItemQuality HighlightQuality = ENI_ItemQuality::Common;

	UPROPERTY()
	bool bIsDriftTarget = false;
};

/**
 * NormalInventory 演示与 QA 边界测试关卡 GameMode。
 * 负责在服务端预热 18 个标准测试物品定义，并配置默认 PlayerController 与 Character。
 */
UCLASS()
class NORMALINVENTORYLEVEL_API ANI_DemoGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ANI_DemoGameMode();

	void ResetDemoWorldState(ANI_DemoPlayerController* RequestingPC);

protected:
	virtual void BeginPlay() override;

private:
	UPROPERTY(Transient)
	FNI_InventorySaveData InitialZoneHChestSaveData;

	UPROPERTY(Transient)
	bool bHasInitialZoneHChestSnapshot = false;

	UPROPERTY(Transient)
	TArray<FNI_DemoZoneHPickupSnapshot> InitialZoneHPickups;
};
