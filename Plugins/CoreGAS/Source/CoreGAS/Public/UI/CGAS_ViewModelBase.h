#pragma once

#include "CoreMinimal.h"
#include "MVVMViewModelBase.h"
#include "AttributeSet.h"
#include "GameplayTagContainer.h"
#include "UObject/WeakInterfacePtr.h"
#include "CGAS_ViewModelBase.generated.h"

class UCGAS_AbilitySystemComponent;
class UCGAS_AttributeSet;

/**
 * Base View Model for synchronizing CoreGAS attributes to UI
 */
UCLASS(Blueprintable)
class COREGAS_API UCGAS_ViewModelBase : public UMVVMViewModelBase
{
	GENERATED_BODY()

public:
	UCGAS_ViewModelBase();

	/** Initializes the view model with an ASC */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|UI")
	virtual void InitializeViewModel(UCGAS_AbilitySystemComponent* InASC);

	/** Expose Health to UI */
	UFUNCTION(BlueprintPure, Category = "CoreGAS|UI")
	float GetHealth() const
	{
		return Health;
	}

	/** Expose Max Health to UI */
	UFUNCTION(BlueprintPure, Category = "CoreGAS|UI")
	float GetMaxHealth() const
	{
		return MaxHealth;
	}

	/** Expose Health Percent (0-1) to UI */
	UFUNCTION(BlueprintPure, FieldNotify, Category = "CoreGAS|UI")
	float GetHealthPercent() const
	{
		return MaxHealth > 0.f ? FMath::Clamp(Health / MaxHealth, 0.f, 1.f) : 0.f;
	}

	/** Expose Stamina to UI */
	UFUNCTION(BlueprintPure, Category = "CoreGAS|UI")
	float GetStamina() const
	{
		return Stamina;
	}

	/** Expose Max Stamina to UI */
	UFUNCTION(BlueprintPure, Category = "CoreGAS|UI")
	float GetMaxStamina() const
	{
		return MaxStamina;
	}

	/** Expose Stamina Percent (0-1) to UI */
	UFUNCTION(BlueprintPure, FieldNotify, Category = "CoreGAS|UI")
	float GetStaminaPercent() const
	{
		return MaxStamina > 0.f ? FMath::Clamp(Stamina / MaxStamina, 0.f, 1.f) : 0.f;
	}

	/** Expose Shield to UI */
	UFUNCTION(BlueprintPure, Category = "CoreGAS|UI")
	float GetShield() const
	{
		return Shield;
	}

	/** Expose Max Shield to UI */
	UFUNCTION(BlueprintPure, Category = "CoreGAS|UI")
	float GetMaxShield() const
	{
		return MaxShield;
	}

	/** Expose Shield Percent (0-1) to UI */
	UFUNCTION(BlueprintPure, FieldNotify, Category = "CoreGAS|UI")
	float GetShieldPercent() const
	{
		return MaxShield > 0.f ? FMath::Clamp(Shield / MaxShield, 0.f, 1.f) : 0.f;
	}

	/** Initializes the view model from an ICGAS_AttributeSource facade (supports both FullGAS and SimGAS) */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|UI")
	virtual void InitializeFromAttributeSource(TScriptInterface<class ICGAS_AttributeSource> InSource);

	/** Initializes the view model from an Actor by finding its attribute source */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|UI")
	virtual void InitializeFromActor(AActor* InActor);

protected:
	UPROPERTY(BlueprintReadOnly, FieldNotify, Setter, Getter, Category = "CoreGAS|UI")
	float Health;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Setter, Getter, Category = "CoreGAS|UI")
	float MaxHealth;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Setter, Getter, Category = "CoreGAS|UI")
	float Stamina;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Setter, Getter, Category = "CoreGAS|UI")
	float MaxStamina;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Setter, Getter, Category = "CoreGAS|UI")
	float Shield;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Setter, Getter, Category = "CoreGAS|UI")
	float MaxShield;

	void SetHealth(float InHealth);
	void SetMaxHealth(float InMaxHealth);
	void SetStamina(float InStamina);
	void SetMaxStamina(float InMaxStamina);
	void SetShield(float InShield);
	void SetMaxShield(float InMaxShield);

	TWeakObjectPtr<UCGAS_AbilitySystemComponent> WeakASC;
	TWeakObjectPtr<const UCGAS_AttributeSet> WeakAttributeSet;
	/** [CGAS-P0-11] 使用弱接口指针替代裸 TScriptInterface，杜绝目标对象被 GC 回收后 DeinitializeViewModel 解绑 UAF */
	TWeakInterfacePtr<class ICGAS_AttributeSource> WeakAttributeSource;

	virtual void BeginDestroy() override;

	/** Unbind all attribute change delegates from the current ASC / AttributeSource. */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|UI")
	void DeinitializeViewModel();

	// Internal callbacks for GAS events
	void OnHealthChanged(const struct FOnAttributeChangeData& Data);
	void OnMaxHealthChanged(const struct FOnAttributeChangeData& Data);
	void OnStaminaChanged(const struct FOnAttributeChangeData& Data);
	void OnMaxStaminaChanged(const struct FOnAttributeChangeData& Data);
	void OnShieldChanged(const struct FOnAttributeChangeData& Data);
	void OnMaxShieldChanged(const struct FOnAttributeChangeData& Data);

	// Internal callback for ICGAS_AttributeSource
	void OnSourceAttributeChanged(FGameplayTag AttributeTag, float NewValue);

	FDelegateHandle HealthChangedHandle;
	FDelegateHandle MaxHealthChangedHandle;
	FDelegateHandle StaminaChangedHandle;
	FDelegateHandle MaxStaminaChangedHandle;
	FDelegateHandle ShieldChangedHandle;
	FDelegateHandle MaxShieldChangedHandle;
	FDelegateHandle SourceAttributeChangedHandle;

	FGameplayAttribute BoundHealthAttr;
	FGameplayAttribute BoundMaxHealthAttr;
	FGameplayAttribute BoundStaminaAttr;
	FGameplayAttribute BoundMaxStaminaAttr;
	FGameplayAttribute BoundShieldAttr;
	FGameplayAttribute BoundMaxShieldAttr;
};
