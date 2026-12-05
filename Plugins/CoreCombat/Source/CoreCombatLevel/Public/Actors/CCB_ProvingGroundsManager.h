// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CCB_ProvingGroundsManager.generated.h"

class ACCB_ExhibitionZoneActor;
class ACCB_CombatDummy;

/**
 * 演示与 QA 验证关卡总控管理器 (完全封装在 CoreCombatLevel 中)
 */
UCLASS(Blueprintable)
class CORECOMBATLEVEL_API ACCB_ProvingGroundsManager : public AActor
{
	GENERATED_BODY()

public:
	ACCB_ProvingGroundsManager();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Manager")
	TArray<TObjectPtr<ACCB_ExhibitionZoneActor>> RegisteredZones;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Manager")
	TObjectPtr<ACCB_ExhibitionZoneActor> CurrentActiveZone;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Manager")
	bool bPvPEnabled = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Manager")
	bool bFriendlyFireEnabled = false;

	UFUNCTION(BlueprintCallable, Category = "Manager")
	void RegisterZone(ACCB_ExhibitionZoneActor* Zone);

	UFUNCTION(BlueprintCallable, Category = "Manager")
	void UnregisterZone(ACCB_ExhibitionZoneActor* Zone);

	UFUNCTION(BlueprintCallable, Category = "Manager")
	void ResetAllZoneDummies();

	UFUNCTION(BlueprintCallable, Category = "Manager")
	void SetActiveZone(ACCB_ExhibitionZoneActor* Zone, APlayerController* PC = nullptr);

protected:
	UFUNCTION()
	void HandleZonePlayerEnter(ACCB_ExhibitionZoneActor* Zone, APlayerController* PC);

	UFUNCTION()
	void HandleZonePlayerExit(ACCB_ExhibitionZoneActor* Zone, APlayerController* PC);
};
