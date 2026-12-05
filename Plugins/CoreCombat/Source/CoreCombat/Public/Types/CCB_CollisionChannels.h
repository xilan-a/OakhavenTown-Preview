// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"

namespace CCB_Collision
{
	/** Project channel default configured as "CoreCombatTrace" in DefaultEngine.ini. */
	inline constexpr ECollisionChannel DefaultCombatTrace = ECC_GameTraceChannel3;
	inline constexpr ECollisionChannel CombatTrace = ECC_GameTraceChannel3;

	CORECOMBAT_API ECollisionChannel GetCombatTraceChannel();
	CORECOMBAT_API void SetCombatTraceChannelOverride(ECollisionChannel NewChannel);

	/** Dynamic channel resolution function. */
	inline ECollisionChannel GetCombatTrace() { return GetCombatTraceChannel(); }
}
