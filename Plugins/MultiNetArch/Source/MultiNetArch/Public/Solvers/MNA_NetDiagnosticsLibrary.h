// Copyright Cooker Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Settings/MNA_ConfigDataAsset.h"
#include "Types/MNA_SessionTypes.h"
#include "MNA_NetDiagnosticsLibrary.generated.h"

class APlayerController;

/**
 * Pure C++ Network Health Diagnostics & One-Click Weak-Network Simulation Library.
 * Evaluates Ping, RTT Jitter, and UNetConnection Packet Loss against FMNA_FeatureConfig thresholds,
 * and applies FPacketSimulationSettings presets to UNetDriver (guarded safely by DO_ENABLE_NET_TEST for Shipping).
 */
UCLASS()
class MULTINETARCH_API UMNA_NetDiagnosticsLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Pure threshold classifier for Ping (ms), Jitter (ms), and Packet Loss (0..100%) */
	UFUNCTION(BlueprintPure, Category = "MNA|Diagnostics")
	static EMNA_NetHealthLevel EvaluateNetHealthThresholds(
		int32 PingMs,
		float JitterMs,
		float PacketLossPercent,
		const FMNA_FeatureConfig& Config);

	/** Sample live network metrics for a local PlayerController (incorporating active weak-net simulation on Listen Server preview) */
	static FMNA_NetHealthSnapshot SampleControllerNetHealth(
		const APlayerController* PC,
		float PreviousPingMs,
		float& InOutSmoothedJitterMs);

	/** Apply one of the 4 weak-network emulation presets to the World's UNetDriver */
	UFUNCTION(BlueprintCallable, Category = "MNA|Diagnostics", meta = (WorldContext = "WorldContextObject"))
	static bool ApplyNetSimulationPreset(const UObject* WorldContextObject, EMNA_NetSimPreset Preset);

	/** Query the currently active weak-network emulation preset for the World */
	UFUNCTION(BlueprintPure, Category = "MNA|Diagnostics", meta = (WorldContext = "WorldContextObject"))
	static EMNA_NetSimPreset GetActiveNetSimulationPreset(const UObject* WorldContextObject);

	/** Localized display badge for EMNA_NetSimPreset */
	UFUNCTION(BlueprintPure, Category = "MNA|Diagnostics")
	static FString GetNetSimulationPresetDisplayName(EMNA_NetSimPreset Preset);

	/** Parse slash-command token (off / mild / high / severe / 0..3) into EMNA_NetSimPreset */
	static bool TryParseNetSimPresetToken(const FString& Token, EMNA_NetSimPreset& OutPreset);

	/** Resolve one-way lag (ms), lag variance (ms), and packet loss (%) parameters for a preset */
	static void GetPresetSimulationParameters(EMNA_NetSimPreset Preset, int32& OutOneWayLagMs, int32& OutLagVarianceMs, int32& OutLossPercent);
};
