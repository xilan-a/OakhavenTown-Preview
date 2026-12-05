// Copyright Cooker Team. All Rights Reserved.

#include "Subsystems/MNA_NetDiagnosticsWorldSubsystem.h"
#include "Solvers/MNA_NetDiagnosticsLibrary.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"

UMNA_NetDiagnosticsWorldSubsystem* UMNA_NetDiagnosticsWorldSubsystem::Get(const UObject* WorldContextObject)
{
	if (!IsValid(WorldContextObject)) return nullptr;
	const UWorld* World = WorldContextObject->GetWorld();
	if (!World) return nullptr;
	return World->GetSubsystem<UMNA_NetDiagnosticsWorldSubsystem>();
}

void UMNA_NetDiagnosticsWorldSubsystem::Deinitialize()
{
	ResetNetSimulation();
	Super::Deinitialize();
}

bool UMNA_NetDiagnosticsWorldSubsystem::ApplyNetSimulationPreset(EMNA_NetSimPreset Preset)
{
#if DO_ENABLE_NET_TEST
	UWorld* World = GetWorld();
	if (!World) return false;

	UNetDriver* NetDriver = World->GetNetDriver();
	if (!NetDriver || NetDriver->bNeverApplyNetworkEmulationSettings)
	{
		if (Preset == EMNA_NetSimPreset::Off)
		{
			ActiveSimPreset = EMNA_NetSimPreset::Off;
			bAppliedToNetDriver = false;
		}
		return false;
	}

	int32 OneWayLagMs = 0;
	int32 LagVarianceMs = 0;
	int32 LossPercent = 0;
	UMNA_NetDiagnosticsLibrary::GetPresetSimulationParameters(Preset, OneWayLagMs, LagVarianceMs, LossPercent);

	FPacketSimulationSettings SimSettings;
	SimSettings.ResetSettings();
	SimSettings.PktLag = OneWayLagMs;
	SimSettings.PktLagVariance = LagVarianceMs;
	SimSettings.PktLoss = LossPercent;
	NetDriver->SetPacketSimulationSettings(SimSettings);

	ActiveSimPreset = Preset;
	bAppliedToNetDriver = (Preset != EMNA_NetSimPreset::Off);
	return true;
#else
	return false;
#endif
}

EMNA_NetSimPreset UMNA_NetDiagnosticsWorldSubsystem::GetActiveNetSimulationPreset() const
{
#if DO_ENABLE_NET_TEST
	return ActiveSimPreset;
#else
	return EMNA_NetSimPreset::Off;
#endif
}

void UMNA_NetDiagnosticsWorldSubsystem::ResetNetSimulation()
{
#if DO_ENABLE_NET_TEST
	if (ActiveSimPreset != EMNA_NetSimPreset::Off || bAppliedToNetDriver)
	{
		if (UWorld* World = GetWorld())
		{
			if (UNetDriver* NetDriver = World->GetNetDriver())
			{
				FPacketSimulationSettings ResetSettings;
				ResetSettings.ResetSettings();
				NetDriver->SetPacketSimulationSettings(ResetSettings);
			}
		}
	}
#endif
	ActiveSimPreset = EMNA_NetSimPreset::Off;
	bAppliedToNetDriver = false;
}
