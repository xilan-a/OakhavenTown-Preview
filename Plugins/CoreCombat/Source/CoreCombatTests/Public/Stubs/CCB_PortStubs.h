// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Ports/CCB_PortVersions.h"
#include "Ports/CCB_PortA_StatSource.h"
#include "Ports/CCB_PortB_Damage.h"
#include "Ports/CCB_PortC_Resource.h"
#include "Ports/CCB_PortD_Gating.h"
#include "Ports/CCB_PortE_Events.h"
#include "CCB_PortStubs.generated.h"

/**
 * Stub implementation of Port A (StatModifierSource) for testing and dev sandbox.
 */
UCLASS(ClassGroup=(CCBDev), meta=(BlueprintSpawnableComponent))
class CORECOMBATTESTS_API UCCB_StubModifierSource : public UActorComponent, public ICCB_StatModifierSource
{
	GENERATED_BODY()

public:
	int32 PortVersionOverride = CCB_Ports::PortA_StatSource_Version;
	int32 CurrentRevision = 1;
	TArray<FCCB_StatModifier> ProgrammableModifiers;

	virtual int32 GetPortVersion() const override { return PortVersionOverride; }
	virtual int32 GetRevision() const override { return CurrentRevision; }
	virtual void GatherModifiers(const FCCB_StatQuery& Query, TArray<FCCB_StatModifier>& OutModifiers) override
	{
		OutModifiers.Append(ProgrammableModifiers);
	}
};

/**
 * Stub implementation of Port B (DamageReceiver) for testing health, armor and fatal events.
 */
UCLASS(ClassGroup=(CCBDev), meta=(BlueprintSpawnableComponent))
class CORECOMBATTESTS_API UCCB_StubHealthComponent : public UActorComponent, public ICCB_DamageReceiver
{
	GENERATED_BODY()

public:
	int32 PortVersionOverride = CCB_Ports::PortB_Damage_Version;
	float MaxHealth = 100.0f;
	float CurrentHealth = 100.0f;
	float ArmorMultiplier = 1.0f; // 1.0 = normal damage, 0.5 = 50% damage reduction
	bool bLastHitHeadshot = false;
	FCCB_DamagePacket LastReceivedPacket;

	virtual int32 GetPortVersion() const override { return PortVersionOverride; }
	virtual FCCB_DamageResult ReceiveDamage(const FCCB_DamagePacket& Packet) override
	{
		FCCB_DamageResult Result;
		LastReceivedPacket = Packet;
		bLastHitHeadshot = Packet.bHeadshotAny;

		const float EffectiveDamage = Packet.Amount * ArmorMultiplier;
		CurrentHealth = FMath::Max(0.0f, CurrentHealth - EffectiveDamage);

		Result.bApplied = true;
		Result.ActualDamage = EffectiveDamage;
		Result.bKilled = (CurrentHealth <= 0.0f);
		Result.bArmorHit = (ArmorMultiplier < 1.0f);
		Result.bCritical = Packet.bHeadshotAny;
		Result.ResultTags = Packet.PayloadTags;

		return Result;
	}
};

/**
 * Stub implementation of Port C (ResourceProvider) for testing stamina/energy costs and rollbacks.
 */
UCLASS(ClassGroup=(CCBDev), meta=(BlueprintSpawnableComponent))
class CORECOMBATTESTS_API UCCB_StubResourceProvider : public UActorComponent, public ICCB_CombatResourceProvider
{
	GENERATED_BODY()

public:
	int32 PortVersionOverride = CCB_Ports::PortC_Resource_Version;
	float CurrentResource = 100.0f;
	bool bForceFailCommit = false;
	TMap<FGuid, float> ActiveReceipts;

	virtual int32 GetPortVersion() const override { return PortVersionOverride; }

	virtual float GetResourceAmount(const FGameplayTag& ResourceTag) const override { return CurrentResource; }

	virtual bool CanAfford(const FGameplayTag& ResourceTag, float CostAmount) const override
	{
		return CurrentResource >= CostAmount;
	}

	virtual FCCB_ResourceReceipt CommitCost(const FGameplayTag& ResourceTag, float CostAmount) override
	{
		FCCB_ResourceReceipt Receipt;
		if (bForceFailCommit || CurrentResource < CostAmount) return Receipt;

		CurrentResource -= CostAmount;
		Receipt.ReceiptId = FGuid::NewGuid();
		Receipt.ResourceTag = ResourceTag;
		Receipt.AmountCommitted = CostAmount;
		Receipt.TimestampSec = 1.0;
		Receipt.bValid = true;

		ActiveReceipts.Add(Receipt.ReceiptId, CostAmount);
		return Receipt;
	}

	virtual bool RollbackCost(const FCCB_ResourceReceipt& Receipt) override
	{
		if (!Receipt.bValid) return false;
		float* FoundAmount = ActiveReceipts.Find(Receipt.ReceiptId);
		if (!FoundAmount) return false;

		CurrentResource += *FoundAmount;
		ActiveReceipts.Remove(Receipt.ReceiptId);
		return true;
	}
};

/**
 * Stub implementation of Port D (HitReactionReceiver).
 */
UCLASS(ClassGroup=(CCBDev), meta=(BlueprintSpawnableComponent))
class CORECOMBATTESTS_API UCCB_StubHitReactionReceiver : public UActorComponent, public ICCB_HitReactionReceiver
{
	GENERATED_BODY()

public:
	int32 PortVersionOverride = CCB_Ports::PortD_Gating_Version;
	TArray<FCCB_HitReactionRequest> ReceivedRequests;

	virtual int32 GetPortVersion() const override { return PortVersionOverride; }
	virtual bool RequestHitReaction(const FCCB_HitReactionRequest& Request) override
	{
		ReceivedRequests.Add(Request);
		return true;
	}
};

/**
 * Stub implementation of Port E (CombatEventListener).
 */
UCLASS(ClassGroup=(CCBDev), meta=(BlueprintSpawnableComponent))
class CORECOMBATTESTS_API UCCB_StubCombatEventListener : public UActorComponent, public ICCB_CombatEventListener
{
	GENERATED_BODY()

public:
	int32 PortVersionOverride = CCB_Ports::PortE_Events_Version;
	struct FEventRecord
	{
		FGameplayTag EventTag;
		FGameplayTagContainer Payload;
	};
	TArray<FEventRecord> RecordedEvents;

	virtual int32 GetPortVersion() const override { return PortVersionOverride; }
	virtual void OnCombatEvent(const FGameplayTag& EventTag, const FGameplayTagContainer& PayloadTags) override
	{
		RecordedEvents.Add({ EventTag, PayloadTags });
	}
};
