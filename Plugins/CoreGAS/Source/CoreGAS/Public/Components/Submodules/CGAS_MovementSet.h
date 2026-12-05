// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "AttributeSet.h"
#include "AbilitySystemComponent.h"
#include "Types/CGAS_AttributeMacros.h"
#include "CGAS_MovementSet.generated.h"

class UCharacterMovementComponent;

/** 移动速度变动委托 */
DECLARE_MULTICAST_DELEGATE_FourParams(
	FCGAS_OnMovementSpeedChanged,
	AActor* /* Instigator */,
	float /* Delta */,
	float /* OldValue */,
	float /* NewValue */);

/**
 * 移动属性集 (Movement Set)
 * 包含移动速度 (MoveSpeed)，并在服务端与客户端双向驱动绑定的 UCharacterMovementComponent::MaxWalkSpeed。
 */
UCLASS()
class COREGAS_API UCGAS_MovementSet : public UAttributeSet
{
	GENERATED_BODY()

public:
	UCGAS_MovementSet();

	virtual void PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue) override;
	virtual void PreAttributeBaseChange(const FGameplayAttribute& Attribute, float& NewValue) const override;
	virtual void PostAttributeChange(const FGameplayAttribute& Attribute, float OldValue, float NewValue) override;

	/** 将当前 MoveSpeed 同步到当前绑定的 Avatar 角色移动组件 (用于重生/换 Pawn 补偿) [P0-6 Fix] */
	void SyncMovementSpeedToAvatar();

	// ---------- 移动属性 (Replicated) ----------

	UPROPERTY(BlueprintReadOnly, Category = "属性|移动", ReplicatedUsing = OnRep_MoveSpeed)
	FGameplayAttributeData MoveSpeed;
	ATTRIBUTE_ACCESSORS(UCGAS_MovementSet, MoveSpeed)

	FCGAS_OnMovementSpeedChanged OnMoveSpeedChanged;

protected:
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION()
	virtual void OnRep_MoveSpeed(const FGameplayAttributeData& OldMoveSpeed);

private:
	void UpdateCharacterMovementSpeed(float NewSpeed);
	UCharacterMovementComponent* ResolveCharacterMovement() const;
};
