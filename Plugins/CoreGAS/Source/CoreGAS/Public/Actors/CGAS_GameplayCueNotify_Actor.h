#pragma once

#include "CoreMinimal.h"
#include "GameplayCueNotify_Actor.h"
#include "CGAS_GameplayCueNotify_Actor.generated.h"

/**
 * Project-wide base class for all actor-based (persistent / looping) gameplay cue notifies.
 *
 * Blueprint child assets should live under /Game/GameplayCues/Actors/ and inherit from this.
 * Acts as the organizational root for spawned cue actors (auras, buff VFX, hit FX attached
 * to actors, etc.) so the plugin does not need to know about specific project content.
 */
UCLASS(Abstract, Blueprintable, meta = (DisplayName = "CoreGAS Cue Notify (Actor / Persistent)"))
class COREGAS_API ACGAS_GameplayCueNotify_Actor : public AGameplayCueNotify_Actor
{
	GENERATED_BODY()
};
