// Copyright Cooker Team. All Rights Reserved.

#include "Solvers/MNA_NetDiagnosticsLibrary.h"
#include "Subsystems/MNA_NetDiagnosticsWorldSubsystem.h"
#include "Settings/MNA_DeveloperSettings.h"
#include "Engine/NetConnection.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"

void UMNA_NetDiagnosticsLibrary::GetPresetSimulationParameters(
	EMNA_NetSimPreset Preset,
	int32& OutOneWayLagMs,
	int32& OutLagVarianceMs,
	int32& OutLossPercent)
{
	switch (Preset)
	{
	case EMNA_NetSimPreset::MildJitter:
		OutOneWayLagMs = 40;
		OutLagVarianceMs = 20;
		OutLossPercent = 1;
		break;
	case EMNA_NetSimPreset::HighLatency:
		OutOneWayLagMs = 90;
		OutLagVarianceMs = 38;
		OutLossPercent = 3;
		break;
	case EMNA_NetSimPreset::SeverePacketLoss:
		OutOneWayLagMs = 150;
		OutLagVarianceMs = 70;
		OutLossPercent = 12;
		break;
	case EMNA_NetSimPreset::Off:
	default:
		OutOneWayLagMs = 0;
		OutLagVarianceMs = 0;
		OutLossPercent = 0;
		break;
	}
}

EMNA_NetHealthLevel UMNA_NetDiagnosticsLibrary::EvaluateNetHealthThresholds(
	int32 PingMs,
	float JitterMs,
	float PacketLossPercent,
	const FMNA_FeatureConfig& Config)
{
	const float CriticalJitterMs = FMath::Max(10.0f, Config.NetWarningJitterMs * 2.0f);
	if (PingMs >= Config.NetCriticalPingMs ||
		PacketLossPercent >= Config.NetCriticalPacketLossPercent ||
		JitterMs >= CriticalJitterMs)
	{
		return EMNA_NetHealthLevel::Critical;
	}

	if (PingMs >= Config.NetWarningPingMs ||
		PacketLossPercent >= Config.NetWarningPacketLossPercent ||
		JitterMs >= Config.NetWarningJitterMs)
	{
		return EMNA_NetHealthLevel::Warning;
	}

	return EMNA_NetHealthLevel::Good;
}

FMNA_NetHealthSnapshot UMNA_NetDiagnosticsLibrary::SampleControllerNetHealth(
	const APlayerController* PC,
	float PreviousPingMs,
	float& InOutSmoothedJitterMs)
{
	FMNA_NetHealthSnapshot Snapshot;
	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	Snapshot.ActiveSimPreset = GetActiveNetSimulationPreset(PC);

	int32 MeasuredPingMs = 0;
	float MeasuredJitterMs = 0.0f;
	float MeasuredLossPercent = 0.0f;
	const UNetConnection* ActiveConn = nullptr;

	if (PC)
	{
		if (const APlayerState* PS = PC->PlayerState)
		{
			MeasuredPingMs = FMath::RoundToInt(PS->GetPingInMilliseconds());
		}

		ActiveConn = PC->GetNetConnection();
		if (!ActiveConn && PC->GetWorld() && PC->GetWorld()->GetNetDriver())
		{
			ActiveConn = PC->GetWorld()->GetNetDriver()->ServerConnection;
		}

		if (ActiveConn)
		{
			if (MeasuredPingMs <= 0 && ActiveConn->AvgLag > 0.0f)
			{
				MeasuredPingMs = FMath::RoundToInt(ActiveConn->AvgLag * 1000.0f);
			}
			MeasuredJitterMs = FMath::Max(0.0f, ActiveConn->GetAverageJitterInMS());
			const float InLossFraction = ActiveConn->GetInLossPercentage().GetAvgLossPercentage();
			const float OutLossFraction = ActiveConn->GetOutLossPercentage().GetAvgLossPercentage();
			MeasuredLossPercent = FMath::Clamp(FMath::Max(InLossFraction, OutLossFraction) * 100.0f, 0.0f, 100.0f);
		}
	}

	// Only reflect simulation preview metrics when no real UNetConnection exists (e.g. Listen Server host local preview),
	// never overriding genuine low-latency LAN client measurements.
	if (Snapshot.ActiveSimPreset != EMNA_NetSimPreset::Off && ActiveConn == nullptr)
	{
		int32 SimOneWayLag = 0;
		int32 SimLagVar = 0;
		int32 SimLossPct = 0;
		GetPresetSimulationParameters(Snapshot.ActiveSimPreset, SimOneWayLag, SimLagVar, SimLossPct);
		MeasuredPingMs = FMath::Max(MeasuredPingMs, SimOneWayLag * 2);
		MeasuredJitterMs = FMath::Max(MeasuredJitterMs, static_cast<float>(SimLagVar));
		MeasuredLossPercent = FMath::Max(MeasuredLossPercent, static_cast<float>(SimLossPct));
	}

	if (PreviousPingMs >= 0.0f)
	{
		const float InstantDelta = FMath::Abs(static_cast<float>(MeasuredPingMs) - PreviousPingMs);
		InOutSmoothedJitterMs = FMath::Lerp(InOutSmoothedJitterMs, InstantDelta, 0.35f);
	}
	MeasuredJitterMs = FMath::Max(MeasuredJitterMs, InOutSmoothedJitterMs);

	Snapshot.PingMs = FMath::Max(0, MeasuredPingMs);
	Snapshot.JitterMs = FMath::Max(0.0f, MeasuredJitterMs);
	Snapshot.PacketLossPercent = FMath::Clamp(MeasuredLossPercent, 0.0f, 100.0f);
	Snapshot.HealthLevel = EvaluateNetHealthThresholds(Snapshot.PingMs, Snapshot.JitterMs, Snapshot.PacketLossPercent, Config);
	if (Snapshot.ActiveSimPreset != EMNA_NetSimPreset::Off && Snapshot.HealthLevel == EMNA_NetHealthLevel::Good)
	{
		Snapshot.HealthLevel = EMNA_NetHealthLevel::Warning;
	}
	return Snapshot;
}

bool UMNA_NetDiagnosticsLibrary::ApplyNetSimulationPreset(const UObject* WorldContextObject, EMNA_NetSimPreset Preset)
{
#if DO_ENABLE_NET_TEST
	UMNA_NetDiagnosticsWorldSubsystem* WorldSub = UMNA_NetDiagnosticsWorldSubsystem::Get(WorldContextObject);
	if (!WorldSub) return false;
	return WorldSub->ApplyNetSimulationPreset(Preset);
#else
	return false;
#endif
}

EMNA_NetSimPreset UMNA_NetDiagnosticsLibrary::GetActiveNetSimulationPreset(const UObject* WorldContextObject)
{
#if DO_ENABLE_NET_TEST
	const UMNA_NetDiagnosticsWorldSubsystem* WorldSub = UMNA_NetDiagnosticsWorldSubsystem::Get(WorldContextObject);
	return WorldSub ? WorldSub->GetActiveNetSimulationPreset() : EMNA_NetSimPreset::Off;
#else
	return EMNA_NetSimPreset::Off;
#endif
}

FString UMNA_NetDiagnosticsLibrary::GetNetSimulationPresetDisplayName(EMNA_NetSimPreset Preset)
{
	switch (Preset)
	{
	case EMNA_NetSimPreset::MildJitter:       return TEXT("轻度波动 (80ms / ±20ms / 1%丢包)");
	case EMNA_NetSimPreset::HighLatency:      return TEXT("高延迟跨区 (180ms / ±38ms / 3%丢包)");
	case EMNA_NetSimPreset::SeverePacketLoss: return TEXT("恶劣弱网 (300ms / ±70ms / 12%丢包)");
	case EMNA_NetSimPreset::Off:
	default:                                  return TEXT("正常网络 (0ms / 0%丢包)");
	}
}

bool UMNA_NetDiagnosticsLibrary::TryParseNetSimPresetToken(const FString& Token, EMNA_NetSimPreset& OutPreset)
{
	const FString Clean = Token.TrimStartAndEnd().ToLower();
	if (Clean.IsEmpty()) return false;

	if (Clean == TEXT("0") || Clean == TEXT("off") || Clean == TEXT("none") || Clean == TEXT("normal") || Clean == TEXT("reset"))
	{
		OutPreset = EMNA_NetSimPreset::Off;
		return true;
	}
	if (Clean == TEXT("1") || Clean == TEXT("mild") || Clean == TEXT("jitter") || Clean == TEXT("low"))
	{
		OutPreset = EMNA_NetSimPreset::MildJitter;
		return true;
	}
	if (Clean == TEXT("2") || Clean == TEXT("high") || Clean == TEXT("lag"))
	{
		OutPreset = EMNA_NetSimPreset::HighLatency;
		return true;
	}
	if (Clean == TEXT("3") || Clean == TEXT("severe") || Clean == TEXT("bad") || Clean == TEXT("loss") || Clean == TEXT("extreme"))
	{
		OutPreset = EMNA_NetSimPreset::SeverePacketLoss;
		return true;
	}
	return false;
}
