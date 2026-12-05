// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "NI_InventoryInteractionAdapter.generated.h"

UINTERFACE(MinimalAPI, BlueprintType, meta = (CannotImplementInterfaceInBlueprint))
class UNI_InventoryInteractionAdapter : public UInterface
{
	GENERATED_BODY()
};

class NORMALINVENTORY_API INI_InventoryInteractionAdapter
{
	GENERATED_BODY()

public:
	virtual bool IsInteractionActive() const = 0;
	virtual void SetInteractionActiveAuthority(bool bActive) = 0;
	virtual float GetInteractionPriority() const { return 0.0f; }
};
