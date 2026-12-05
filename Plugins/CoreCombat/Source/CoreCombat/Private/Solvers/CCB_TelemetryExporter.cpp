// Copyright Cooker Game. All Rights Reserved.

#include "Solvers/CCB_TelemetryExporter.h"

namespace
{
	FString EscapeTelemetryJsonString(const FString& Raw)
	{
		FString Out;
		Out.Reserve(Raw.Len() + 8);
		for (TCHAR Ch : Raw)
		{
			switch (Ch)
			{
			case TEXT('"'):  Out += TEXT("\\\""); break;
			case TEXT('\\'): Out += TEXT("\\\\"); break;
			case TEXT('\b'): Out += TEXT("\\b"); break;
			case TEXT('\f'): Out += TEXT("\\f"); break;
			case TEXT('\n'): Out += TEXT("\\n"); break;
			case TEXT('\r'): Out += TEXT("\\r"); break;
			case TEXT('\t'): Out += TEXT("\\t"); break;
			default:
				if (static_cast<uint32>(Ch) < 0x20u)
				{
					Out += FString::Printf(TEXT("\\u%04x"), static_cast<uint32>(Ch));
				}
				else
				{
					Out.AppendChar(Ch);
				}
				break;
			}
		}
		return Out;
	}

	float SanitizeFiniteFloat(float Value)
	{
		return FMath::IsFinite(Value) ? Value : 0.0f;
	}
}

FString UCCB_TelemetryExporter::FormatRecordToJsonLine(const FCCB_MatchTelemetryRecord& Record)
{
	const FString EscapedWeaponId = EscapeTelemetryJsonString(Record.WeaponId);
	const float Accuracy = SanitizeFiniteFloat(CalculateHitAccuracy(Record));
	const float FirstShotMs = SanitizeFiniteFloat(Record.FirstShotTimeToHitMs);
	const float RewindMs = SanitizeFiniteFloat(Record.AverageRewindDistanceMs);

	return FString::Printf(
		TEXT("{\"weapon_id\":\"%s\",\"shots\":%d,\"hits\":%d,\"accuracy\":%.4f,\"kills\":%d,\"tt_hit_ms\":%.2f,\"rewind_ms\":%.2f}"),
		*EscapedWeaponId,
		Record.TotalShotsFired,
		Record.TotalHitsConfirmed,
		Accuracy,
		Record.Kills,
		FirstShotMs,
		RewindMs);
}

float UCCB_TelemetryExporter::CalculateHitAccuracy(const FCCB_MatchTelemetryRecord& Record)
{
	if (Record.TotalShotsFired <= 0) return 0.0f;
	return FMath::Clamp(static_cast<float>(Record.TotalHitsConfirmed) / static_cast<float>(Record.TotalShotsFired), 0.0f, 1.0f);
}
