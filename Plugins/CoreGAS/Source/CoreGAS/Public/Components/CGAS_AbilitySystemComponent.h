#pragma once

#include "CoreMinimal.h"
#include "AbilitySystemComponent.h"
#include "Abilities/GameplayAbilityTargetTypes.h"
#include "Ports/CGAS_AttributeSourceInterface.h"
#include "CGAS_AbilitySystemComponent.generated.h"

class UCGAS_AbilitySystemComponent;

/** Complete server-side result of one resolved damage application. */
USTRUCT(BlueprintType)
struct COREGAS_API FCGAS_DamageResolvedData
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "CoreGAS|Damage")
	TObjectPtr<UCGAS_AbilitySystemComponent> SourceASC = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CoreGAS|Damage")
	TObjectPtr<UCGAS_AbilitySystemComponent> TargetASC = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "CoreGAS|Damage")
	float UnmitigatedDamage = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "CoreGAS|Damage")
	float MitigatedDamage = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "CoreGAS|Damage")
	float ShieldAbsorbed = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "CoreGAS|Damage")
	bool bIsCriticalHit = false;

	UPROPERTY(BlueprintReadOnly, Category = "CoreGAS|Damage")
	float OldHealth = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "CoreGAS|Damage")
	float NewHealth = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "CoreGAS|Damage")
	FGameplayEffectContextHandle EffectContext;

	UPROPERTY(BlueprintReadOnly, Category = "CoreGAS|Damage")
	FGameplayAbilityTargetDataHandle TargetData;

	UPROPERTY(BlueprintReadOnly, Category = "CoreGAS|Damage")
	bool bHasHitResult = false;

	UPROPERTY(BlueprintReadOnly, Category = "CoreGAS|Damage")
	FHitResult HitResult;

	const FHitResult* GetHitResult() const
	{
		return bHasHitResult ? &HitResult : nullptr;
	}
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FCGAS_OnDamageReceivedDelegate, UCGAS_AbilitySystemComponent*, SourceASC, float, UnmitigatedDamage, float, MitigatedDamage);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_FiveParams(FCGAS_OnDamageReceivedExtendedDelegate, UCGAS_AbilitySystemComponent*, SourceASC, float, UnmitigatedDamage, float, MitigatedDamage, float, ShieldAbsorbed, bool, bIsCriticalHit);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FCGAS_OnGameplayTagEventDelegate, const FGameplayTag&, Tag, int32, NewCount);
DECLARE_MULTICAST_DELEGATE_OneParam(FCGAS_OnDamageResolvedNative, const FCGAS_DamageResolvedData&);

/**
 * Custom Base Ability System Component for CoreGAS
 */
UCLASS(ClassGroup=(Custom), meta=(BlueprintSpawnableComponent))
class COREGAS_API UCGAS_AbilitySystemComponent : public UAbilitySystemComponent, public ICGAS_AttributeSource
{
	GENERATED_BODY()

public:
	UCGAS_AbilitySystemComponent();

	// ---- ICGAS_AttributeSource 接口实现 (WP2.3) ----
	virtual bool GetAttributeValue(FGameplayTag AttrId, float& OutValue) const override;
	virtual bool GetAttributeNormalized(FGameplayTag AttrId, float& OutNormalized) const override;
	virtual bool HasStateTag(FGameplayTag Tag) const override;
	virtual FCGAS_OnAttributeChangedNative& GetOnAttributeChangedNative() override;
	virtual FCGAS_OnStateTagChangedNative& GetOnStateTagChangedNative() override { return StateTagChangedNative; }

	/** 根据 Tag 解析对应的 GameplayAttribute 与可选的 MaxAttribute */
	bool ResolveAttributeByTag(FGameplayTag AttrId, FGameplayAttribute& OutAttribute, FGameplayAttribute& OutMaxAttribute) const;

	virtual void BeginPlay() override;
	virtual void PostNetReceive() override;
	virtual void InitAbilityActorInfo(AActor* InOwnerActor, AActor* InAvatarActor) override;
	virtual FGameplayEffectContextHandle MakeEffectContext() const override;
	virtual void NotifyAbilityFailed(const FGameplayAbilitySpecHandle Handle, UGameplayAbility* Ability, const FGameplayTagContainer& FailureReason) override;

	/** Called when input tag is pressed */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|Input")
	virtual void AbilityInputTagPressed(UPARAM(meta = (Categories = "Input")) const FGameplayTag& InputTag);

	/** Called when input tag is held */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|Input")
	virtual void AbilityInputTagHeld(UPARAM(meta = (Categories = "Input")) const FGameplayTag& InputTag);

	/** Called when input tag is released */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|Input")
	virtual void AbilityInputTagReleased(UPARAM(meta = (Categories = "Input")) const FGameplayTag& InputTag);

	/**
	 * 根据 FullProfile 动态配置网络复制模式 (Mixed/Minimal/Full)。
	 * 移除硬编码，实现数据驱动的复制策略。
	 */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|Replication")
	void ApplyProfileReplicationMode(const class UCGAS_FullProfile* FullProfile);

	virtual void AbilitySpecInputPressed(FGameplayAbilitySpec& Spec) override;
	virtual void AbilitySpecInputReleased(FGameplayAbilitySpec& Spec) override;

	/**
	 * Event dispatcher for receiving damage. Broadcast on every connection (server + all clients)
	 * via a multicast RPC, so UI (damage numbers, hit feedback) can bind regardless of net role.
	 */
	UPROPERTY(BlueprintAssignable, Category = "CoreGAS|Events")
	FCGAS_OnDamageReceivedDelegate OnDamageReceived;

	UPROPERTY(BlueprintAssignable, Category = "CoreGAS|Events")
	FCGAS_OnDamageReceivedExtendedDelegate OnDamageReceivedExtended;

	/** Native server-side event with health, effect context, hit result, and target data. */
	FCGAS_OnDamageResolvedNative OnDamageResolvedNative;

	/** Event dispatcher for gameplay tag count changes */
	UPROPERTY(BlueprintAssignable, Category = "CoreGAS|Events")
	FCGAS_OnGameplayTagEventDelegate OnGameplayTagEvent;

	/**
	 * Server-authoritative entry point. Called from AttributeSet::PostGameplayEffectExecute
	 * after damage has been resolved. Internally forwards the payload to all clients via
	 * Multicast_OnDamageReceived so the BlueprintAssignable event fires on every connection.
	 */
	virtual void ReceiveDamage(UCGAS_AbilitySystemComponent* SourceASC, float UnmitigatedDamage, float MitigatedDamage);

	/** Server-authoritative structured overload. Also forwards to the legacy multicast API. */
	virtual void ReceiveDamage(const FCGAS_DamageResolvedData& DamageData);

	/** Helper to set loose tag count that replicates to simulated proxies (TagOnly replication state) */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|Tags")
	void SetReplicatedLooseTagCount(UPARAM(meta = (Categories = "State,CoreGAS,Sim,Status")) const FGameplayTag& Tag, int32 Count);

	/** [BUG-07 Fix] 绑定已挂载属性集的数值变动委托并转发至 AttributeChangedNative 门面 */
	void BindAttributeSourceDelegates();

	/** 若 SpawnedAttributes 集合发生变化，自动刷新属性门面委托绑定 (CGAS-P1-12) */
	void RefreshAttributeSourceDelegatesIfNeeded();

protected:
	/**
	 * Note: Invoked by UAbilitySystemComponent only when a tag transitions between count 0 and >0
	 * (new presence or full removal), not on intermediate stack count increments/decrements.
	 */
	virtual void OnTagUpdated(const FGameplayTag& Tag, bool bTagExists) override;

	/** Multicast payload that broadcasts OnDamageReceived and OnDamageReceivedExtended on every connection. */
	UFUNCTION(NetMulticast, Unreliable)
	void Multicast_OnDamageReceived(UCGAS_AbilitySystemComponent* SourceASC, float UnmitigatedDamage, float MitigatedDamage, float ShieldAbsorbed = 0.f, bool bIsCriticalHit = false);

	void HandleDamageGameplayEvent(const FGameplayEventData* Payload);

	FCGAS_OnAttributeChangedNative AttributeChangedNative;
	FCGAS_OnStateTagChangedNative StateTagChangedNative;

private:
	bool bDamageEventBound = false;
	TArray<TPair<FGameplayAttribute, FDelegateHandle>> AttributeSourceDelegateHandles;
	TArray<TWeakObjectPtr<const UAttributeSet>> LastBoundAttributeSets;
};
