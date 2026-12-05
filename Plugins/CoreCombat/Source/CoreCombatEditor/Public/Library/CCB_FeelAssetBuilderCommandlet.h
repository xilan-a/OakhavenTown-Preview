// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "CCB_FeelAssetBuilderCommandlet.generated.h"

/**
 * UCCB_FeelAssetBuilderCommandlet
 *
 * Headless asset generator (-run=CCB_FeelAssetBuilder) that materializes 100% plugin-self-contained
 * COD Game-Feel .uasset packages under /CoreCombat/Content/.
 */
UCLASS()
class CORECOMBATEDITOR_API UCCB_FeelAssetBuilderCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UCCB_FeelAssetBuilderCommandlet();

	virtual int32 Main(const FString& Params) override;
};
