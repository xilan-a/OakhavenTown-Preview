// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Actors/CCB_Deployable.h"
#include "CCB_DeployableTestActor.generated.h"

class UStaticMeshComponent;
class UTextRenderComponent;

/**
 * 演示与 QA 验证关卡专用战术部署物测试 Actor (阔剑地雷/感应掩体)
 * 继承自纯 C++ 抽象基类 ACCB_Deployable，验证布防、队伍黑入、拆除与生命期
 */
UCLASS(Blueprintable)
class CORECOMBATLEVEL_API ACCB_DeployableTestActor : public ACCB_Deployable
{
	GENERATED_BODY()

public:
	ACCB_DeployableTestActor();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	// ACCB_Deployable 核心接口实现
	virtual bool RequestDisarm(AActor* InInstigator) override;
	virtual bool RequestRetrieve(AActor* InInstigator) override;
	virtual bool RequestHack(AActor* InInstigator, uint8 NewTeamId) override;
	virtual void TriggerDetonation(AActor* InInstigator) override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> DeployableVisualMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UTextRenderComponent> StatusText;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, ReplicatedUsing = OnRep_IsDetonated, Category = "State")
	bool bIsDetonated = false;

	UFUNCTION()
	void OnRep_IsDetonated();

	virtual void OnRep_IsArmed() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

private:
	float ConfiguredArmingTimeSeconds = 1.5f;
	bool bManuallyDisarmed = false;

	void RefreshStatusText();
};
