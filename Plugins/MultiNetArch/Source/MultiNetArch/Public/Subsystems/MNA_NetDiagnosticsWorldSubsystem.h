// Copyright Cooker Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Types/MNA_SessionTypes.h"
#include "MNA_NetDiagnosticsWorldSubsystem.generated.h"

/**
 * World-isolated weak-network simulation state manager.
 * Replaces process-global static preset maps so Multi-PIE worlds never cross-contaminate,
 * and automatically resets UNetDriver packet simulation settings during Deinitialize (including SeamlessTravel).
 */
UCLASS()
class MULTINETARCH_API UMNA_NetDiagnosticsWorldSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintPure, Category = "MNA|Diagnostics", meta = (WorldContext = "WorldContextObject"))
	static UMNA_NetDiagnosticsWorldSubsystem* Get(const UObject* WorldContextObject);

	virtual void Deinitialize() override;

	/** Apply a weak-network preset to this world's UNetDriver (requires DO_ENABLE_NET_TEST and valid NetDriver) */
	UFUNCTION(BlueprintCallable, Category = "MNA|Diagnostics")
	bool ApplyNetSimulationPreset(EMNA_NetSimPreset Preset);

	/** Query the currently active weak-network preset for this world (always Off when DO_ENABLE_NET_TEST == 0) */
	UFUNCTION(BlueprintPure, Category = "MNA|Diagnostics")
	EMNA_NetSimPreset GetActiveNetSimulationPreset() const;

	/** Immediately clear packet simulation settings on this world's UNetDriver and reset preset to Off */
	UFUNCTION(BlueprintCallable, Category = "MNA|Diagnostics")
	void ResetNetSimulation();

private:
	EMNA_NetSimPreset ActiveSimPreset = EMNA_NetSimPreset::Off;
	bool bAppliedToNetDriver = false;
};
