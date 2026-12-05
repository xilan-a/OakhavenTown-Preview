#pragma once

#include "CoreMinimal.h"
#include "GameplayCueNotify_Static.h"
#include "CGAS_GameplayCueNotify_Static.generated.h"

/**
 * Project-wide base class for all "burst / one-shot" gameplay cue notifies.
 *
 * Blueprint child assets should live under /Game/GameplayCues/Bursts/ and inherit from this.
 * The only reason this exists is to provide a single asset-filter root so designers can
 * "Create Blueprint Class" from CGAS_GameplayCueNotify_Static without remembering the
 * exact Epic base class name, and so that asset searches can be scoped.
 */
UCLASS(Abstract, Blueprintable, meta = (DisplayName = "CoreGAS Cue Notify (Static / Burst)"))
class COREGAS_API UCGAS_GameplayCueNotify_Static : public UGameplayCueNotify_Static
{
	GENERATED_BODY()
};
