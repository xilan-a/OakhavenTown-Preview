// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayTagContainer.h"
#include "CCB_DeployableIntegrity.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnCCBDeployableDamaged, float, CurrentHealth, float, MaxHealth, AActor*, Instigator);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnCCBDeployableDestroyed, AActor*, Instigator);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnCCBDeployableDisabledStateChanged, bool, bIsDisabled);

/**
 * 部署物轻量结构完整度组件 (WP5.6)
 * 管理部署物的耐久、受损、EMP 禁用及破损回调
 */
UCLASS(ClassGroup = (CoreCombat), meta = (BlueprintSpawnableComponent))
class CORECOMBAT_API UCCB_DeployableIntegrity : public UActorComponent
{
	GENERATED_BODY()

public:
	UCCB_DeployableIntegrity();

	/** 最大生命值/耐久度 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Replicated, Category = "CCB|Deployable|Integrity")
	float MaxHealth = 100.0f;

	/** 当前生命值 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, ReplicatedUsing = OnRep_CurrentHealth, Category = "CCB|Deployable|Integrity")
	float CurrentHealth = 100.0f;

	/** 是否已被彻底摧毁 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, ReplicatedUsing = OnRep_IsDestroyed, Category = "CCB|Deployable|Integrity")
	bool bIsDestroyed = false;

	/** 是否受 EMP 等干扰处于瘫痪/禁用状态 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, ReplicatedUsing = OnRep_IsDisabled, Category = "CCB|Deployable|Integrity")
	bool bIsDisabled = false;

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION()
	virtual void OnRep_CurrentHealth();

	UFUNCTION()
	virtual void OnRep_IsDestroyed();

	UFUNCTION()
	virtual void OnRep_IsDisabled();

	/** 受击扣损 */
	UFUNCTION(BlueprintCallable, Category = "CCB|Deployable|Integrity")
	virtual float TakeDamage(float DamageAmount, const FGameplayTag& DamageTypeTag, AActor* Instigator);

	/** 修理恢复 */
	UFUNCTION(BlueprintCallable, Category = "CCB|Deployable|Integrity")
	virtual void Repair(float RepairAmount);

	/** 切换 EMP 禁用状态 */
	UFUNCTION(BlueprintCallable, Category = "CCB|Deployable|Integrity")
	virtual void SetDisabled(bool bInDisabled);

	/** 重置耐久至初始值 */
	UFUNCTION(BlueprintCallable, Category = "CCB|Deployable|Integrity")
	virtual void ResetIntegrity();

public:
	UPROPERTY(BlueprintAssignable, Category = "CCB|Deployable|Integrity")
	FOnCCBDeployableDamaged OnDeployableDamaged;

	UPROPERTY(BlueprintAssignable, Category = "CCB|Deployable|Integrity")
	FOnCCBDeployableDestroyed OnDeployableDestroyed;

	UPROPERTY(BlueprintAssignable, Category = "CCB|Deployable|Integrity")
	FOnCCBDeployableDisabledStateChanged OnDisabledStateChanged;

protected:
	virtual void BeginPlay() override;
};
