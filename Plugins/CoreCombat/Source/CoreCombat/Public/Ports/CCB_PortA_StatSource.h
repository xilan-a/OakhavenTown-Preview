// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "Types/CCB_StatTypes.h"
#include "Ports/CCB_PortVersions.h"
#include "CCB_PortA_StatSource.generated.h"

UINTERFACE(BlueprintType, meta=(CannotImplementInterfaceInBlueprint))
class CORECOMBAT_API UCCB_StatModifierSource : public UInterface
{
	GENERATED_BODY()
};

class CORECOMBAT_API ICCB_StatModifierSource
{
	GENERATED_BODY()

public:
	virtual int32 GetPortVersion() const { return CCB_Ports::PortA_StatSource_Version; }
	virtual int32 GetRevision() const { return 0; }
	virtual void GatherModifiers(const FCCB_StatQuery& Query, TArray<FCCB_StatModifier>& OutModifiers) = 0;
};
