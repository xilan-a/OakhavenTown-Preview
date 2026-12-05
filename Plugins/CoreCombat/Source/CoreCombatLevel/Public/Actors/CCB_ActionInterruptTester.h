// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Ports/CCB_PortB_Damage.h"
#include "CCB_ActionInterruptTester.generated.h"

/**
 * 动作打断与定时电击地板测试台 (工位 4-2)
 */
UCLASS(Blueprintable)
class CORECOMBATLEVEL_API ACCB_ActionInterruptTester : public AActor, public ICCB_DamageReceiver
{
	GENERATED_BODY()

public:
	ACCB_ActionInterruptTester();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Tester")
	TObjectPtr<USceneComponent> RootScene;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Tester")
	TObjectPtr<UBoxComponent> ShockZone;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Tester")
	TObjectPtr<UStaticMeshComponent> ConsoleMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Tester")
	TObjectPtr<UTextRenderComponent> StatusText;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tester")
	float ShockIntervalSeconds = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tester")
	float ShockDamage = 6.0f;

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UPROPERTY(ReplicatedUsing=OnRep_IsShockActive, EditAnywhere, BlueprintReadWrite, Category = "Tester")
	bool bIsShockActive = true;

	UFUNCTION()
	void OnRep_IsShockActive();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual FCCB_DamageResult ReceiveDamage(const FCCB_DamagePacket& Packet) override;

	UFUNCTION(BlueprintCallable, Category = "Tester")
	void ToggleShock();

private:
	FTimerHandle ShockTimerHandle;

	void ExecutePeriodicShock();
	void UpdateStatusDisplay();
};
