// Copyright Cooker. All Rights Reserved.
// [Physical Isolation Showcase Module]

#pragma once

#include "CoreMinimal.h"
#include "Actors/CGAS_PlayerCharacter.h"
#include "CGAS_ShowcaseCharacter.generated.h"

class USpringArmComponent;
class UCameraComponent;

UCLASS()
class COREGASLEVEL_API ACGAS_ShowcaseCharacter : public ACGAS_PlayerCharacter
{
	GENERATED_BODY()

public:
	ACGAS_ShowcaseCharacter(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	virtual void PossessedBy(AController* NewController) override;

	/** 执行激光射线交互/射击 (由 PlayerController LMB 或 E 键调用) */
	void PerformLaserInteraction();

	/** 执行范围冲击波次要技能 (由 RMB 键调用) */
	void PerformSecondarySkill();

	/** 执行自我治疗 (由 Q 键调用) */
	void PerformSelfHeal();

	/** 执行疾跑/冲刺 (由 Shift 键调用) */
	void PerformDash();

	/** 跳跃起跳与终止 */
	void StartJumping();
	void StopJumping();

protected:
	virtual void BeginPlay() override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Showcase|Camera")
	TObjectPtr<USpringArmComponent> CameraBoom;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Showcase|Camera")
	TObjectPtr<UCameraComponent> FollowCamera;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Showcase|Visuals")
	TObjectPtr<UStaticMeshComponent> FallbackVisualMesh;

private:
	void GrantShowcaseDefaultAbilities();
	bool bDefaultAbilitiesGranted = false;
};
