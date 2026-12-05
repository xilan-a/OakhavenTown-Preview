// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/NoExportTypes.h"
#include "GameplayTagContainer.h"
#include "GameplayEffect.h"
#include "Modules/CGAS_PlayMontageAndWaitForEvent.h"
#include "CGAS_TestDelegateTarget.generated.h"

class ACGAS_CharacterBase;
class UCGAS_AbilitySystemComponent;

UCLASS(Transient, NotBlueprintable, Hidden)
class UCGAS_TestDelegateTarget : public UObject
{
	GENERATED_BODY()

public:
	int32 DamageBroadcastCount = 0;
	int32 TagBroadcastCount = 0;
	int32 MontageTaskBroadcastCount = 0;
	int32 CharacterReadyBroadcastCount = 0;

	UPROPERTY()
	TObjectPtr<UCGAS_AbilitySystemComponent> LastSourceASC = nullptr;

	UPROPERTY()
	TObjectPtr<ACGAS_CharacterBase> LastReadyCharacter = nullptr;

	float LastUnmitigatedDamage = 0.f;
	float LastMitigatedDamage = 0.f;

	FGameplayTag LastBroadcastTag;
	int32 LastBroadcastCount = -1;

	UFUNCTION()
	void OnCharacterReady(ACGAS_CharacterBase* Character)
	{
		CharacterReadyBroadcastCount++;
		LastReadyCharacter = Character;
	}

	UFUNCTION()
	void OnDamageReceived(UCGAS_AbilitySystemComponent* SourceASC, float UnmitigatedDamage, float MitigatedDamage)
	{
		DamageBroadcastCount++;
		LastSourceASC = SourceASC;
		LastUnmitigatedDamage = UnmitigatedDamage;
		LastMitigatedDamage = MitigatedDamage;
	}

	UFUNCTION()
	void OnTagUpdated(const FGameplayTag& Tag, int32 NewCount)
	{
		TagBroadcastCount++;
		LastBroadcastTag = Tag;
		LastBroadcastCount = NewCount;
	}

	UFUNCTION()
	void OnMontageTaskEvent(FGameplayTag EventTag, FGameplayEventData EventData)
	{
		(void)EventTag;
		(void)EventData;
		MontageTaskBroadcastCount++;
	}

	int32 CooldownBeginCount = 0;
	int32 CooldownEndCount = 0;
	FGameplayTag LastCooldownTag;
	float LastCooldownTimeRemaining = 0.f;

	UFUNCTION()
	void OnCooldownBegin(FGameplayTag CooldownTag, float TimeRemaining)
	{
		CooldownBeginCount++;
		LastCooldownTag = CooldownTag;
		LastCooldownTimeRemaining = TimeRemaining;
	}

	UFUNCTION()
	void OnCooldownEnd(FGameplayTag CooldownTag)
	{
		CooldownEndCount++;
		LastCooldownTag = CooldownTag;
	}

	int32 AsyncCooldownBeginCount = 0;
	int32 AsyncCooldownEndCount = 0;
	float LastAsyncDuration = 0.f;

	UFUNCTION()
	void OnAsyncCooldownBegin(FGameplayTag CooldownTag, float TimeRemaining, float Duration)
	{
		AsyncCooldownBeginCount++;
		LastCooldownTag = CooldownTag;
		LastCooldownTimeRemaining = TimeRemaining;
		LastAsyncDuration = Duration;
	}

	UFUNCTION()
	void OnAsyncCooldownEnd(FGameplayTag CooldownTag, float TimeRemaining, float Duration)
	{
		AsyncCooldownEndCount++;
		LastCooldownTag = CooldownTag;
	}
};

/**
 * 仅供自动化测试使用的非 Instant 持久化 GameplayEffect 子类，
 * 用于验证 UCGAS_SaveGame 对真实 UClass 持久 GE 的等级与堆叠恢复。
 */
UCLASS(Transient, NotBlueprintable, Hidden)
class UCGAS_TestPersistentGameplayEffect : public UGameplayEffect
{
	GENERATED_BODY()

public:
	UCGAS_TestPersistentGameplayEffect()
	{
		DurationPolicy = EGameplayEffectDurationType::Infinite;
		PRAGMA_DISABLE_DEPRECATION_WARNINGS
		StackingType = EGameplayEffectStackingType::AggregateByTarget;
		StackLimitCount = 5;
		PRAGMA_ENABLE_DEPRECATION_WARNINGS
	}
};
