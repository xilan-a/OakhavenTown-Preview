// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Ports/CCB_PortVersions.h"
#include "Ports/CCB_PortA_StatSource.h"
#include "Ports/CCB_PortB_Damage.h"
#include "Ports/CCB_PortC_Resource.h"
#include "Ports/CCB_PortD_Gating.h"
#include "Ports/CCB_PortE_Events.h"

/**
 * Utility for resolving and validating CCB ports A-E with strict version handshakes.
 */
class CORECOMBAT_API FCCB_PortResolver
{
public:
	static ICCB_StatModifierSource* ResolveStatSource(UObject* Target, int32 ExpectedVersion = CCB_Ports::PortA_StatSource_Version);
	static ICCB_DamageReceiver* ResolveDamageReceiver(UObject* Target, int32 ExpectedVersion = CCB_Ports::PortB_Damage_Version);
	static ICCB_CombatResourceProvider* ResolveResourceProvider(UObject* Target, int32 ExpectedVersion = CCB_Ports::PortC_Resource_Version);
	static ICCB_HitReactionReceiver* ResolveHitReactionReceiver(UObject* Target, int32 ExpectedVersion = CCB_Ports::PortD_Gating_Version);
	static ICCB_CombatEventListener* ResolveCombatEventListener(UObject* Target, int32 ExpectedVersion = CCB_Ports::PortE_Events_Version);
};
