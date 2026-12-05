// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "UObject/Interface.h"
#include "Ports/CCB_PortVersions.h"
#include "Ports/CCB_PortB_Damage.h"
#include "CCB_PortE_Events.generated.h"

DECLARE_MULTICAST_DELEGATE_ThreeParams(FCCB_OnShotFired, int32 /*ShotId*/, const FGameplayTag& /*ArchetypeTag*/, UObject* /*Causer*/);
DECLARE_MULTICAST_DELEGATE_ThreeParams(FCCB_OnHitConfirmed, int32 /*ShotId*/, const FCCB_DamagePacket& /*Packet*/, const FCCB_DamageResult& /*Result*/);
DECLARE_MULTICAST_DELEGATE_ThreeParams(FCCB_OnKill, UObject* /*Killer*/, UObject* /*Victim*/, const FGameplayTagContainer& /*Tags*/);
DECLARE_MULTICAST_DELEGATE_TwoParams(FCCB_OnReloadCompleted, int32 /*SlotIndex*/, int32 /*NewAmmoCount*/);
DECLARE_MULTICAST_DELEGATE_TwoParams(FCCB_OnWeaponEquipped, int32 /*SlotIndex*/, const FGameplayTag& /*WeaponTag*/);
DECLARE_MULTICAST_DELEGATE_ThreeParams(FCCB_OnWeaponStateChanged, int32 /*SlotIndex*/, const FGameplayTag& /*NewStateTag*/, bool /*bActive*/);
DECLARE_MULTICAST_DELEGATE_TwoParams(FCCB_OnSuspectedCheat, UObject* /*Suspect*/, const FString& /*Reason*/);

UINTERFACE(BlueprintType, meta=(CannotImplementInterfaceInBlueprint))
class CORECOMBAT_API UCCB_CombatEventListener : public UInterface
{
	GENERATED_BODY()
};

class CORECOMBAT_API ICCB_CombatEventListener
{
	GENERATED_BODY()

public:
	virtual int32 GetPortVersion() const { return CCB_Ports::PortE_Events_Version; }
	virtual void OnCombatEvent(const FGameplayTag& EventTag, const FGameplayTagContainer& PayloadTags) {}
};
