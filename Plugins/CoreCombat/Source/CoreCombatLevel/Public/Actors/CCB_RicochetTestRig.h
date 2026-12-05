// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Ports/CCB_PortB_Damage.h"
#include "CCB_RicochetTestRig.generated.h"

/**
 * 材质穿透与临界角跳弹实验仪 (工位 2-4)
 */
UCLASS(Blueprintable)
class CORECOMBATLEVEL_API ACCB_RicochetTestRig : public AActor, public ICCB_DamageReceiver
{
	GENERATED_BODY()

public:
	ACCB_RicochetTestRig();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Rig")
	TObjectPtr<USceneComponent> RootScene;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Rig")
	TObjectPtr<UStaticMeshComponent> TiltPlateMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Rig")
	TObjectPtr<UTextRenderComponent> InfoText;

	/** 临界跳弹角 (度) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rig")
	float CriticalRicochetAngleDegrees = 25.0f;

	virtual FCCB_DamageResult ReceiveDamage(const FCCB_DamagePacket& Packet) override;
	virtual float TakeDamage(float DamageAmount, struct FDamageEvent const& DamageEvent, class AController* EventInstigator, AActor* DamageCauser) override;

	UFUNCTION(BlueprintCallable, Category = "Rig")
	void CycleAngle();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UPROPERTY(ReplicatedUsing=OnRep_CurrentAngleIndex, BlueprintReadOnly, Category = "Rig")
	int32 CurrentAngleIndex = 0;

	UFUNCTION()
	void OnRep_CurrentAngleIndex();

	UFUNCTION(NetMulticast, Unreliable)
	void MulticastDrawRicochetTrajectory(FVector Start, FVector Impact, FVector End, bool bRicocheted, float MeasuredGrazingAngle, int32 SyncedAngleIndex);

protected:
	virtual void BeginPlay() override;

private:
	TArray<float> PresetAngles = { 5.0f, 12.0f, 20.0f, 30.0f, 45.0f };

	void UpdatePlateTransform();
};
