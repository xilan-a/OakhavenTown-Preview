// Copyright @Cooker Dev

#include "Library/UDSC_ClimateDataImporter.h"
#include "UDSControllerEditor.h"
#include "Solvers/UDSC_WeatherProbabilityEngine.h"
#include "Dom/JsonObject.h"
#include "Engine/DataTable.h"
#include "HAL/FileManager.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#if WITH_EDITOR
#include "ScopedTransaction.h"
#endif

namespace
{
	constexpr int64 GMaxClimateJsonFileBytes = 32 * 1024 * 1024; // 32 MB

	struct FParsedClimatePayload
	{
		FUDSC_SolarSimulationSettings Geography;
		EUDSC_WeatherGranularity Granularity = EUDSC_WeatherGranularity::Hourly;
		FUDSC_WeatherContinuityRules ContinuityRules;
		TArray<FUDSC_WeatherPaletteEntry> WeatherPalette;
		TArray<FUDSC_CompiledClimateDayEntry> CompiledEntries;
	};

	struct FParisPresetDef
	{
		const TCHAR* Id;
		EUDSC_WeatherFamily Family;
		bool bRain;
		const TCHAR* Display;
	};

	const TConstArrayView<FParisPresetDef> GetParisPresetDefs()
	{
		static const FParisPresetDef ParisDefs[] =
		{
			{ TEXT("Clear_Skies"),       EUDSC_WeatherFamily::Clear,  false, TEXT("晴天 / Clear") },
			{ TEXT("Partly_Cloudy"),     EUDSC_WeatherFamily::Cloudy, false, TEXT("少云 / Partly Cloudy") },
			{ TEXT("Cloudy"),            EUDSC_WeatherFamily::Cloudy, false, TEXT("多云 / Cloudy") },
			{ TEXT("Overcast"),          EUDSC_WeatherFamily::Cloudy, false, TEXT("阴天 / Overcast") },
			{ TEXT("Foggy"),             EUDSC_WeatherFamily::Fog,    false, TEXT("大雾 / Fog") },
			{ TEXT("Rain_Light"),        EUDSC_WeatherFamily::Rain,   true,  TEXT("小雨 / Light Rain") },
			{ TEXT("Rain"),              EUDSC_WeatherFamily::Rain,   true,  TEXT("中雨 / Rain") },
			{ TEXT("Rain_Thunderstorm"), EUDSC_WeatherFamily::Storm,  true,  TEXT("雷阵雨 / Thunderstorm") },
			{ TEXT("Snow_Light"),        EUDSC_WeatherFamily::Snow,   false, TEXT("小雪 / Light Snow") },
			{ TEXT("Snow"),              EUDSC_WeatherFamily::Snow,   false, TEXT("中雪 / Snow") },
			{ TEXT("Snow_Blizzard"),     EUDSC_WeatherFamily::Snow,   false, TEXT("暴风雪 / Blizzard") },
			{ TEXT("Sand_Dust_Calm"),    EUDSC_WeatherFamily::Dust,   false, TEXT("扬沙 / Dust Calm") },
			{ TEXT("Sand_Dust_Storm"),   EUDSC_WeatherFamily::Dust,   false, TEXT("沙尘暴 / Dust Storm") }
		};
		return MakeArrayView(ParisDefs);
	}

	const FParisPresetDef* FindParisPresetDef(FName WeatherPresetId)
	{
		if (WeatherPresetId.IsNone()) return nullptr;
		for (const FParisPresetDef& Def : GetParisPresetDefs())
		{
			if (WeatherPresetId == FName(Def.Id)) return &Def;
		}
		return nullptr;
	}

	int32 FindPaletteIndexInArray(const TArray<FUDSC_WeatherPaletteEntry>& Palette, FName WeatherPresetId)
	{
		if (WeatherPresetId.IsNone()) return INDEX_NONE;
		for (int32 Index = 0; Index < Palette.Num(); ++Index)
		{
			if (Palette[Index].WeatherPresetId == WeatherPresetId) return Index;
		}
		return INDEX_NONE;
	}

	int32 ExpectedSlotsForGranularity(EUDSC_WeatherGranularity Granularity)
	{
		switch (Granularity)
		{
		case EUDSC_WeatherGranularity::Daily:  return 1;
		case EUDSC_WeatherGranularity::Period: return 4;
		default:                               return 24;
		}
	}

	bool TryInferGranularityFromSlotCount(int32 SlotCount, EUDSC_WeatherGranularity& OutGranularity)
	{
		if (SlotCount == 1) { OutGranularity = EUDSC_WeatherGranularity::Daily; return true; }
		if (SlotCount == 4) { OutGranularity = EUDSC_WeatherGranularity::Period; return true; }
		if (SlotCount == 24) { OutGranularity = EUDSC_WeatherGranularity::Hourly; return true; }
		return false;
	}

	FUDSC_WeatherPaletteEntry MakeDefaultPaletteEntry(FName WeatherPresetId, bool bUseParisDefaults)
	{
		FUDSC_WeatherPaletteEntry Entry;
		Entry.WeatherPresetId = WeatherPresetId;

		if (bUseParisDefaults)
		{
			if (const FParisPresetDef* ParisDef = FindParisPresetDef(WeatherPresetId))
			{
				Entry.Family = ParisDef->Family;
				Entry.bCountsAsRainForGameplay = ParisDef->bRain;
				Entry.DisplayName = FText::FromString(ParisDef->Display);
				return Entry;
			}
		}

		Entry.DisplayName = FText::FromName(WeatherPresetId);

		// 关键字分类优先级：Dust/Sand、Snow/Blizzard > Storm/Thunder > Rain > Fog/Mist > Cloud/Overcast > Clear
		// 确保 Sand_Dust_Storm -> Dust (不计雨)、Snow_Blizzard -> Snow、Rain_Thunderstorm -> Storm。
		const FString IdStr = WeatherPresetId.ToString();
		if (IdStr.Contains(TEXT("Dust")) || IdStr.Contains(TEXT("Sand"))) Entry.Family = EUDSC_WeatherFamily::Dust;
		else if (IdStr.Contains(TEXT("Snow")) || IdStr.Contains(TEXT("Blizzard"))) Entry.Family = EUDSC_WeatherFamily::Snow;
		else if (IdStr.Contains(TEXT("Storm")) || IdStr.Contains(TEXT("Thunder"))) Entry.Family = EUDSC_WeatherFamily::Storm;
		else if (IdStr.Contains(TEXT("Rain"))) Entry.Family = EUDSC_WeatherFamily::Rain;
		else if (IdStr.Contains(TEXT("Fog")) || IdStr.Contains(TEXT("Mist"))) Entry.Family = EUDSC_WeatherFamily::Fog;
		else if (IdStr.Contains(TEXT("Cloud")) || IdStr.Contains(TEXT("Overcast"))) Entry.Family = EUDSC_WeatherFamily::Cloudy;
		else Entry.Family = EUDSC_WeatherFamily::Clear;

		Entry.bCountsAsRainForGameplay = (Entry.Family == EUDSC_WeatherFamily::Rain || Entry.Family == EUDSC_WeatherFamily::Storm);
		return Entry;
	}

	void RebuildPaletteForWeatherIds(
		TArray<FUDSC_WeatherPaletteEntry>& OutPalette,
		const TArray<FName>& WeatherIds,
		const TArray<FUDSC_WeatherPaletteEntry>& ExistingPalette,
		bool bUseParisDefaults)
	{
		OutPalette.Reset(WeatherIds.Num());
		for (const FName& Id : WeatherIds)
		{
			if (Id.IsNone()) continue;
			if (FindPaletteIndexInArray(OutPalette, Id) != INDEX_NONE) continue;

			FUDSC_WeatherPaletteEntry Entry = MakeDefaultPaletteEntry(Id, bUseParisDefaults);
			const int32 ExistingIdx = FindPaletteIndexInArray(ExistingPalette, Id);
			if (ExistingIdx != INDEX_NONE)
			{
				const FUDSC_WeatherPaletteEntry& Existing = ExistingPalette[ExistingIdx];
				Entry.UDWWeatherPreset = Existing.UDWWeatherPreset;
				if (!Existing.DisplayName.IsEmpty() && !Existing.DisplayName.ToString().Equals(Id.ToString(), ESearchCase::CaseSensitive))
				{
					Entry.DisplayName = Existing.DisplayName;
				}
			}
			OutPalette.Add(MoveTemp(Entry));
		}
	}

	void AppendMissingWeatherIdsToPalette(TArray<FUDSC_WeatherPaletteEntry>& InOutPalette, const TArray<FName>& WeatherIds)
	{
		for (const FName& Id : WeatherIds)
		{
			if (Id.IsNone()) continue;
			if (FindPaletteIndexInArray(InOutPalette, Id) != INDEX_NONE) continue;
			InOutPalette.Add(MakeDefaultPaletteEntry(Id, /*bUseParisDefaults*/ false));
		}
	}

	bool TryGetStrictObject(const TSharedPtr<FJsonValue>& Val, const TSharedPtr<FJsonObject>*& OutObj)
	{
		OutObj = nullptr;
		if (!Val.IsValid() || Val->Type != EJson::Object) return false;
		return Val->TryGetObject(OutObj) && OutObj && (*OutObj).IsValid();
	}

	bool TryGetStrictArray(const TSharedPtr<FJsonValue>& Val, const TArray<TSharedPtr<FJsonValue>>*& OutArray)
	{
		OutArray = nullptr;
		if (!Val.IsValid() || Val->Type != EJson::Array) return false;
		return Val->TryGetArray(OutArray) && OutArray != nullptr;
	}

	bool TryReadOptionalObjectField(
		const TSharedPtr<FJsonObject>& Obj,
		const TCHAR* Key,
		const TSharedPtr<FJsonObject>*& OutObj,
		bool& bOutFound,
		FString& OutError,
		const TCHAR* Context)
	{
		OutObj = nullptr;
		bOutFound = false;
		const TSharedPtr<FJsonValue> Val = Obj->TryGetField(Key);
		if (!Val.IsValid() || Val->IsNull()) return true;
		if (!TryGetStrictObject(Val, OutObj))
		{
			OutError = FString::Printf(TEXT("%s: Field '%s' must be a JSON object or null."), Context, Key);
			return false;
		}
		bOutFound = true;
		return true;
	}

	bool TryReadOptionalFiniteNumber(
		const TSharedPtr<FJsonObject>& Obj,
		const TCHAR* Key,
		double& OutNumber,
		bool& bOutFound,
		FString& OutError,
		const TCHAR* Context)
	{
		bOutFound = false;
		const TSharedPtr<FJsonValue> Val = Obj->TryGetField(Key);
		if (!Val.IsValid() || Val->IsNull()) return true;
		double Raw = 0.0;
		if (Val->Type != EJson::Number || !Val->TryGetNumber(Raw) || !FMath::IsFinite(Raw))
		{
			OutError = FString::Printf(TEXT("%s: Field '%s' must be a finite number."), Context, Key);
			return false;
		}
		OutNumber = Raw;
		bOutFound = true;
		return true;
	}

	bool TryReadOptionalInt(
		const TSharedPtr<FJsonObject>& Obj,
		const TCHAR* Key,
		int32& OutInt,
		bool& bOutFound,
		FString& OutError,
		const TCHAR* Context)
	{
		bOutFound = false;
		const TSharedPtr<FJsonValue> Val = Obj->TryGetField(Key);
		if (!Val.IsValid() || Val->IsNull()) return true;
		double Raw = 0.0;
		if (Val->Type != EJson::Number || !Val->TryGetNumber(Raw) || !FMath::IsFinite(Raw)
			|| FMath::FloorToDouble(Raw) != Raw
			|| Raw < static_cast<double>(MIN_int32) || Raw > static_cast<double>(MAX_int32))
		{
			OutError = FString::Printf(TEXT("%s: Field '%s' must be an integer."), Context, Key);
			return false;
		}
		OutInt = static_cast<int32>(Raw);
		bOutFound = true;
		return true;
	}

	bool TryReadOptionalBool(
		const TSharedPtr<FJsonObject>& Obj,
		const TCHAR* Key,
		bool& OutBool,
		bool& bOutFound,
		FString& OutError,
		const TCHAR* Context)
	{
		bOutFound = false;
		const TSharedPtr<FJsonValue> Val = Obj->TryGetField(Key);
		if (!Val.IsValid() || Val->IsNull()) return true;
		if (Val->Type != EJson::Boolean || !Val->TryGetBool(OutBool))
		{
			OutError = FString::Printf(TEXT("%s: Field '%s' must be a boolean."), Context, Key);
			return false;
		}
		bOutFound = true;
		return true;
	}

	bool TryReadOptionalString(
		const TSharedPtr<FJsonObject>& Obj,
		const TCHAR* Key,
		FString& OutStr,
		bool& bOutFound,
		FString& OutError,
		const TCHAR* Context)
	{
		bOutFound = false;
		const TSharedPtr<FJsonValue> Val = Obj->TryGetField(Key);
		if (!Val.IsValid() || Val->IsNull()) return true;
		if (Val->Type != EJson::String || !Val->TryGetString(OutStr))
		{
			OutError = FString::Printf(TEXT("%s: Field '%s' must be a string."), Context, Key);
			return false;
		}
		bOutFound = true;
		return true;
	}

	bool HasRelativeTraversalSegment(const FString& RelativePath)
	{
		FString Normalized = RelativePath;
		Normalized.ReplaceInline(TEXT("\\"), TEXT("/"));
		TArray<FString> Segments;
		Normalized.ParseIntoArray(Segments, TEXT("/"), false);
		for (const FString& Seg : Segments)
		{
			if (Seg == TEXT("..")) return true;
		}
		return false;
	}

	void CommitParsedPayloadToAsset(UUDSC_ClimateProfileAsset* TargetAsset, FParsedClimatePayload&& Payload, const FText& TransactionLabel)
	{
#if WITH_EDITOR
		const bool bShouldTransact = TargetAsset->HasAnyFlags(RF_Transactional);
		const FScopedTransaction Transaction(TransactionLabel, bShouldTransact);
		if (bShouldTransact) TargetAsset->Modify();
		TargetAsset->PreEditChange(nullptr);
#else
		(void)TransactionLabel;
#endif
		TargetAsset->Geography = MoveTemp(Payload.Geography);
		TargetAsset->Granularity = Payload.Granularity;
		TargetAsset->ContinuityRules = MoveTemp(Payload.ContinuityRules);
		TargetAsset->WeatherPalette = MoveTemp(Payload.WeatherPalette);
		TargetAsset->CompiledEntries = MoveTemp(Payload.CompiledEntries);
		TargetAsset->SourceType = EUDSC_ClimateSourceType::BakedAssetData;
#if WITH_EDITOR
		TargetAsset->PostEditChange();
#endif
		TargetAsset->MarkPackageDirty();
	}

	bool ParseAndApplySchemaV2(
		UUDSC_ClimateProfileAsset* TargetAsset,
		const TSharedPtr<FJsonObject>& RootObject,
		FString& OutErrorMessage)
	{
		if (!IsValid(TargetAsset) || !RootObject.IsValid())
		{
			OutErrorMessage = TEXT("Schema v2: TargetAsset or RootObject is invalid.");
			return false;
		}

		// Stage into local payload first so any validation failure leaves TargetAsset completely untouched.
		FParsedClimatePayload Payload;
		Payload.Geography = TargetAsset->Geography;
		Payload.Granularity = TargetAsset->Granularity;
		Payload.ContinuityRules = TargetAsset->ContinuityRules;

		// 1. Geography
		const TSharedPtr<FJsonObject>* LocObjPtr = nullptr;
		bool bHasLocation = false;
		if (!TryReadOptionalObjectField(RootObject, TEXT("location"), LocObjPtr, bHasLocation, OutErrorMessage, TEXT("Schema v2"))) return false;
		if (!bHasLocation)
		{
			if (!TryReadOptionalObjectField(RootObject, TEXT("geography"), LocObjPtr, bHasLocation, OutErrorMessage, TEXT("Schema v2"))) return false;
		}
		if (bHasLocation && LocObjPtr && (*LocObjPtr).IsValid())
		{
			const TSharedPtr<FJsonObject>& LocObj = *LocObjPtr;
			double NumVal = 0.0;
			int32 IntVal = 0;
			bool BoolVal = false;
			bool bFound = false;

			if (!TryReadOptionalFiniteNumber(LocObj, TEXT("latitude"), NumVal, bFound, OutErrorMessage, TEXT("Schema v2 location"))) return false;
			if (!bFound && !TryReadOptionalFiniteNumber(LocObj, TEXT("lat"), NumVal, bFound, OutErrorMessage, TEXT("Schema v2 location"))) return false;
			if (bFound)
			{
				if (NumVal < -90.0 || NumVal > 90.0)
				{
					OutErrorMessage = FString::Printf(TEXT("Schema v2: Latitude %.4f out of range [-90, 90]."), NumVal);
					return false;
				}
				Payload.Geography.Latitude = static_cast<float>(NumVal);
			}

			bFound = false;
			if (!TryReadOptionalFiniteNumber(LocObj, TEXT("longitude"), NumVal, bFound, OutErrorMessage, TEXT("Schema v2 location"))) return false;
			if (!bFound && !TryReadOptionalFiniteNumber(LocObj, TEXT("lon"), NumVal, bFound, OutErrorMessage, TEXT("Schema v2 location"))) return false;
			if (!bFound && !TryReadOptionalFiniteNumber(LocObj, TEXT("lng"), NumVal, bFound, OutErrorMessage, TEXT("Schema v2 location"))) return false;
			if (bFound)
			{
				if (NumVal < -180.0 || NumVal > 180.0)
				{
					OutErrorMessage = FString::Printf(TEXT("Schema v2: Longitude %.4f out of range [-180, 180]."), NumVal);
					return false;
				}
				Payload.Geography.Longitude = static_cast<float>(NumVal);
			}

			bFound = false;
			if (!TryReadOptionalFiniteNumber(LocObj, TEXT("time_zone"), NumVal, bFound, OutErrorMessage, TEXT("Schema v2 location"))) return false;
			if (!bFound && !TryReadOptionalFiniteNumber(LocObj, TEXT("timezone"), NumVal, bFound, OutErrorMessage, TEXT("Schema v2 location"))) return false;
			if (bFound)
			{
				if (NumVal < -12.0 || NumVal > 14.0)
				{
					OutErrorMessage = FString::Printf(TEXT("Schema v2: TimeZone %.4f out of range [-12, 14]."), NumVal);
					return false;
				}
				Payload.Geography.TimeZone = static_cast<float>(NumVal);
			}

			bFound = false;
			if (!TryReadOptionalBool(LocObj, TEXT("use_dst"), BoolVal, bFound, OutErrorMessage, TEXT("Schema v2 location"))) return false;
			if (!bFound && !TryReadOptionalBool(LocObj, TEXT("apply_dst"), BoolVal, bFound, OutErrorMessage, TEXT("Schema v2 location"))) return false;
			if (bFound) Payload.Geography.bApplyDaylightSavingTime = BoolVal;

			if (!TryReadOptionalInt(LocObj, TEXT("dst_start_month"), IntVal, bFound, OutErrorMessage, TEXT("Schema v2 location"))) return false;
			if (bFound)
			{
				if (IntVal < 1 || IntVal > 12) { OutErrorMessage = TEXT("Schema v2: dst_start_month out of range [1, 12]."); return false; }
				Payload.Geography.DaylightSavingStartMonth = IntVal;
			}
			if (!TryReadOptionalInt(LocObj, TEXT("dst_start_day_of_week"), IntVal, bFound, OutErrorMessage, TEXT("Schema v2 location"))) return false;
			if (bFound)
			{
				if (IntVal < 0 || IntVal > 6) { OutErrorMessage = TEXT("Schema v2: dst_start_day_of_week out of range [0, 6]."); return false; }
				Payload.Geography.DaylightSavingStartDayOfWeek = IntVal;
			}
			if (!TryReadOptionalInt(LocObj, TEXT("dst_start_hour"), IntVal, bFound, OutErrorMessage, TEXT("Schema v2 location"))) return false;
			if (bFound)
			{
				if (IntVal < 0 || IntVal > 23) { OutErrorMessage = TEXT("Schema v2: dst_start_hour out of range [0, 23]."); return false; }
				Payload.Geography.DaylightSavingStartHour = IntVal;
			}
			if (!TryReadOptionalInt(LocObj, TEXT("dst_end_month"), IntVal, bFound, OutErrorMessage, TEXT("Schema v2 location"))) return false;
			if (bFound)
			{
				if (IntVal < 1 || IntVal > 12) { OutErrorMessage = TEXT("Schema v2: dst_end_month out of range [1, 12]."); return false; }
				Payload.Geography.DaylightSavingEndMonth = IntVal;
			}
			if (!TryReadOptionalInt(LocObj, TEXT("dst_end_day_of_week"), IntVal, bFound, OutErrorMessage, TEXT("Schema v2 location"))) return false;
			if (bFound)
			{
				if (IntVal < 0 || IntVal > 6) { OutErrorMessage = TEXT("Schema v2: dst_end_day_of_week out of range [0, 6]."); return false; }
				Payload.Geography.DaylightSavingEndDayOfWeek = IntVal;
			}
			if (!TryReadOptionalInt(LocObj, TEXT("dst_end_hour"), IntVal, bFound, OutErrorMessage, TEXT("Schema v2 location"))) return false;
			if (bFound)
			{
				if (IntVal < 0 || IntVal > 23) { OutErrorMessage = TEXT("Schema v2: dst_end_hour out of range [0, 23]."); return false; }
				Payload.Geography.DaylightSavingEndHour = IntVal;
			}
		}

		// 2. Granularity
		bool bHasExplicitGranularity = false;
		{
			FString GranStr;
			bool bFoundGran = false;
			if (!TryReadOptionalString(RootObject, TEXT("granularity"), GranStr, bFoundGran, OutErrorMessage, TEXT("Schema v2"))) return false;
			if (bFoundGran)
			{
				GranStr.TrimStartAndEndInline();
				if (GranStr.Equals(TEXT("Daily"), ESearchCase::IgnoreCase)) Payload.Granularity = EUDSC_WeatherGranularity::Daily;
				else if (GranStr.Equals(TEXT("Period"), ESearchCase::IgnoreCase)) Payload.Granularity = EUDSC_WeatherGranularity::Period;
				else if (GranStr.Equals(TEXT("Hourly"), ESearchCase::IgnoreCase)) Payload.Granularity = EUDSC_WeatherGranularity::Hourly;
				else
				{
					OutErrorMessage = FString::Printf(TEXT("Schema v2: Unsupported granularity '%s' (expected Daily, Period, or Hourly)."), *GranStr);
					return false;
				}
				bHasExplicitGranularity = true;
			}
		}

		// 3. Continuity rules
		const TSharedPtr<FJsonObject>* RulesObjPtr = nullptr;
		bool bHasRules = false;
		if (!TryReadOptionalObjectField(RootObject, TEXT("continuity_rules"), RulesObjPtr, bHasRules, OutErrorMessage, TEXT("Schema v2"))) return false;
		if (bHasRules && RulesObjPtr && (*RulesObjPtr).IsValid())
		{
			const TSharedPtr<FJsonObject>& RulesObj = *RulesObjPtr;
			double NumVal = 0.0;
			int32 IntVal = 0;
			bool BoolVal = false;
			bool bFound = false;

			if (!TryReadOptionalBool(RulesObj, TEXT("enable_continuity"), BoolVal, bFound, OutErrorMessage, TEXT("Schema v2 continuity_rules"))) return false;
			if (bFound) Payload.ContinuityRules.bEnableWeatherContinuity = BoolVal;

			if (!TryReadOptionalInt(RulesObj, TEXT("dry_min_slots"), IntVal, bFound, OutErrorMessage, TEXT("Schema v2 continuity_rules"))) return false;
			if (bFound)
			{
				if (IntVal < 1) { OutErrorMessage = TEXT("Schema v2: dry_min_slots must be >= 1."); return false; }
				Payload.ContinuityRules.DryMinSlots = IntVal;
			}

			if (!TryReadOptionalInt(RulesObj, TEXT("precipitation_min_slots"), IntVal, bFound, OutErrorMessage, TEXT("Schema v2 continuity_rules"))) return false;
			if (bFound)
			{
				if (IntVal < 1) { OutErrorMessage = TEXT("Schema v2: precipitation_min_slots must be >= 1."); return false; }
				Payload.ContinuityRules.PrecipitationMinSlots = IntVal;
			}

			if (!TryReadOptionalInt(RulesObj, TEXT("soft_max_slots"), IntVal, bFound, OutErrorMessage, TEXT("Schema v2 continuity_rules"))) return false;
			if (bFound)
			{
				if (IntVal < 1) { OutErrorMessage = TEXT("Schema v2: soft_max_slots must be >= 1."); return false; }
				Payload.ContinuityRules.SoftMaxSlots = IntVal;
			}

			if (!TryReadOptionalFiniteNumber(RulesObj, TEXT("stay_weight_multiplier"), NumVal, bFound, OutErrorMessage, TEXT("Schema v2 continuity_rules"))) return false;
			if (bFound)
			{
				if (NumVal < 1.0) { OutErrorMessage = TEXT("Schema v2: stay_weight_multiplier must be >= 1.0."); return false; }
				Payload.ContinuityRules.StayWeightMultiplier = static_cast<float>(NumVal);
			}

			if (!TryReadOptionalFiniteNumber(RulesObj, TEXT("precipitation_stay_weight_multiplier"), NumVal, bFound, OutErrorMessage, TEXT("Schema v2 continuity_rules"))) return false;
			if (bFound)
			{
				if (NumVal < 1.0) { OutErrorMessage = TEXT("Schema v2: precipitation_stay_weight_multiplier must be >= 1.0."); return false; }
				Payload.ContinuityRules.PrecipitationStayWeightMultiplier = static_cast<float>(NumVal);
			}

			if (!TryReadOptionalFiniteNumber(RulesObj, TEXT("family_weight_multiplier"), NumVal, bFound, OutErrorMessage, TEXT("Schema v2 continuity_rules"))) return false;
			if (bFound)
			{
				if (NumVal < 1.0) { OutErrorMessage = TEXT("Schema v2: family_weight_multiplier must be >= 1.0."); return false; }
				Payload.ContinuityRules.FamilyWeightMultiplier = static_cast<float>(NumVal);
			}

			if (!TryReadOptionalFiniteNumber(RulesObj, TEXT("abrupt_change_chance"), NumVal, bFound, OutErrorMessage, TEXT("Schema v2 continuity_rules"))) return false;
			if (bFound)
			{
				if (NumVal < 0.0 || NumVal > 1.0) { OutErrorMessage = TEXT("Schema v2: abrupt_change_chance must be in [0.0, 1.0]."); return false; }
				Payload.ContinuityRules.AbruptChangeChance = static_cast<float>(NumVal);
			}

			if (!TryReadOptionalBool(RulesObj, TEXT("require_cloud_transition"), BoolVal, bFound, OutErrorMessage, TEXT("Schema v2 continuity_rules"))) return false;
			if (bFound) Payload.ContinuityRules.bRequireCloudTransitionForPrecipitation = BoolVal;

			if (!TryReadOptionalFiniteNumber(RulesObj, TEXT("cloud_bridge_multiplier"), NumVal, bFound, OutErrorMessage, TEXT("Schema v2 continuity_rules"))) return false;
			if (bFound)
			{
				if (NumVal < 1.0) { OutErrorMessage = TEXT("Schema v2: cloud_bridge_multiplier must be >= 1.0."); return false; }
				Payload.ContinuityRules.CloudBridgeWeightMultiplier = static_cast<float>(NumVal);
			}
		}

		// 4. Palette and WeatherIds (validate non-empty, duplicate-free, and rebuild palette without zombie entries)
		TArray<FName> WeatherIds;
		TSet<FName> SeenWeatherIds;
		const TSharedPtr<FJsonValue> PaletteField = RootObject->TryGetField(TEXT("weather_palette"));
		const TSharedPtr<FJsonValue> IdsField = RootObject->TryGetField(TEXT("weather_ids"));

		if (PaletteField.IsValid() && !PaletteField->IsNull())
		{
			const TArray<TSharedPtr<FJsonValue>>* PaletteArray = nullptr;
			if (!TryGetStrictArray(PaletteField, PaletteArray) || PaletteArray->IsEmpty())
			{
				OutErrorMessage = TEXT("Schema v2: 'weather_palette' must be a non-empty JSON array.");
				return false;
			}

			Payload.WeatherPalette.Reset(PaletteArray->Num());
			for (int32 PalIdx = 0; PalIdx < PaletteArray->Num(); ++PalIdx)
			{
				const TSharedPtr<FJsonObject>* PalObjPtr = nullptr;
				if (!TryGetStrictObject((*PaletteArray)[PalIdx], PalObjPtr))
				{
					OutErrorMessage = FString::Printf(TEXT("Schema v2: Invalid non-object entry at index %d in 'weather_palette'."), PalIdx);
					return false;
				}
				const TSharedPtr<FJsonObject>& PalObj = *PalObjPtr;

				FString PresetNameStr;
				bool bFoundName = false;
				if (!TryReadOptionalString(PalObj, TEXT("preset_name"), PresetNameStr, bFoundName, OutErrorMessage, TEXT("Schema v2 weather_palette"))) return false;
				if (!bFoundName && !TryReadOptionalString(PalObj, TEXT("preset_id"), PresetNameStr, bFoundName, OutErrorMessage, TEXT("Schema v2 weather_palette"))) return false;
				if (!bFoundName && !TryReadOptionalString(PalObj, TEXT("id"), PresetNameStr, bFoundName, OutErrorMessage, TEXT("Schema v2 weather_palette"))) return false;
				PresetNameStr.TrimStartAndEndInline();

				if (PresetNameStr.IsEmpty())
				{
					OutErrorMessage = FString::Printf(TEXT("Schema v2: Empty weather preset ID at index %d in 'weather_palette'."), PalIdx);
					return false;
				}

				const FName PresetId(*PresetNameStr);
				if (PresetId.IsNone())
				{
					OutErrorMessage = FString::Printf(TEXT("Schema v2: Invalid 'None' weather preset ID at index %d in 'weather_palette'."), PalIdx);
					return false;
				}
				if (SeenWeatherIds.Contains(PresetId))
				{
					OutErrorMessage = FString::Printf(TEXT("Schema v2: Duplicate weather preset ID '%s' in 'weather_palette'."), *PresetId.ToString());
					return false;
				}
				SeenWeatherIds.Add(PresetId);

				FUDSC_WeatherPaletteEntry Entry;
				Entry.WeatherPresetId = PresetId;
				WeatherIds.Add(Entry.WeatherPresetId);

				FString DisplayNameStr;
				bool bFoundDisplay = false;
				if (!TryReadOptionalString(PalObj, TEXT("display_name"), DisplayNameStr, bFoundDisplay, OutErrorMessage, TEXT("Schema v2 weather_palette"))) return false;
				if (!bFoundDisplay && !TryReadOptionalString(PalObj, TEXT("name"), DisplayNameStr, bFoundDisplay, OutErrorMessage, TEXT("Schema v2 weather_palette"))) return false;
				Entry.DisplayName = bFoundDisplay ? FText::FromString(DisplayNameStr) : FText::FromName(Entry.WeatherPresetId);

				FString FamilyStr;
				bool bFoundFamily = false;
				if (!TryReadOptionalString(PalObj, TEXT("family"), FamilyStr, bFoundFamily, OutErrorMessage, TEXT("Schema v2 weather_palette"))) return false;
				if (!bFoundFamily && !TryReadOptionalString(PalObj, TEXT("weather_family"), FamilyStr, bFoundFamily, OutErrorMessage, TEXT("Schema v2 weather_palette"))) return false;
				FamilyStr.TrimStartAndEndInline();

				if (FamilyStr.Equals(TEXT("Clear"), ESearchCase::IgnoreCase)) Entry.Family = EUDSC_WeatherFamily::Clear;
				else if (FamilyStr.Equals(TEXT("Cloudy"), ESearchCase::IgnoreCase)) Entry.Family = EUDSC_WeatherFamily::Cloudy;
				else if (FamilyStr.Equals(TEXT("Fog"), ESearchCase::IgnoreCase)) Entry.Family = EUDSC_WeatherFamily::Fog;
				else if (FamilyStr.Equals(TEXT("Rain"), ESearchCase::IgnoreCase)) Entry.Family = EUDSC_WeatherFamily::Rain;
				else if (FamilyStr.Equals(TEXT("Snow"), ESearchCase::IgnoreCase)) Entry.Family = EUDSC_WeatherFamily::Snow;
				else if (FamilyStr.Equals(TEXT("Storm"), ESearchCase::IgnoreCase)) Entry.Family = EUDSC_WeatherFamily::Storm;
				else if (FamilyStr.Equals(TEXT("Dust"), ESearchCase::IgnoreCase)) Entry.Family = EUDSC_WeatherFamily::Dust;
				else Entry.Family = EUDSC_WeatherFamily::Custom;

				double RainIntensity = 0.0;
				bool bFoundRainNum = false;
				bool bRainBool = false;
				bool bFoundRainBool = false;
				if (!TryReadOptionalFiniteNumber(PalObj, TEXT("rain_intensity"), RainIntensity, bFoundRainNum, OutErrorMessage, TEXT("Schema v2 weather_palette"))) return false;
				if (!bFoundRainNum && !TryReadOptionalFiniteNumber(PalObj, TEXT("rain"), RainIntensity, bFoundRainNum, OutErrorMessage, TEXT("Schema v2 weather_palette"))) return false;
				if (bFoundRainNum)
				{
					Entry.bCountsAsRainForGameplay = (RainIntensity > 0.0);
				}
				else
				{
					if (!TryReadOptionalBool(PalObj, TEXT("bCountsAsRain"), bRainBool, bFoundRainBool, OutErrorMessage, TEXT("Schema v2 weather_palette"))) return false;
					Entry.bCountsAsRainForGameplay = bFoundRainBool ? bRainBool : (Entry.Family == EUDSC_WeatherFamily::Rain || Entry.Family == EUDSC_WeatherFamily::Storm);
				}

				FString UdwPathStr;
				bool bFoundUdwPath = false;
				if (!TryReadOptionalString(PalObj, TEXT("udw_preset_path"), UdwPathStr, bFoundUdwPath, OutErrorMessage, TEXT("Schema v2 weather_palette"))) return false;
				if (!bFoundUdwPath && !TryReadOptionalString(PalObj, TEXT("preset_asset"), UdwPathStr, bFoundUdwPath, OutErrorMessage, TEXT("Schema v2 weather_palette"))) return false;
				if (bFoundUdwPath && !UdwPathStr.IsEmpty())
				{
					Entry.UDWWeatherPreset = TSoftObjectPtr<UObject>(FSoftObjectPath(UdwPathStr));
				}
				else
				{
					const int32 ExistingIdx = FindPaletteIndexInArray(TargetAsset->WeatherPalette, PresetId);
					if (ExistingIdx != INDEX_NONE) Entry.UDWWeatherPreset = TargetAsset->WeatherPalette[ExistingIdx].UDWWeatherPreset;
				}

				Payload.WeatherPalette.Add(MoveTemp(Entry));
			}
		}
		else if (IdsField.IsValid() && !IdsField->IsNull())
		{
			const TArray<TSharedPtr<FJsonValue>>* IdsArray = nullptr;
			if (!TryGetStrictArray(IdsField, IdsArray) || IdsArray->IsEmpty())
			{
				OutErrorMessage = TEXT("Schema v2: 'weather_ids' must be a non-empty JSON array.");
				return false;
			}

			for (int32 IdIdx = 0; IdIdx < IdsArray->Num(); ++IdIdx)
			{
				const TSharedPtr<FJsonValue>& Val = (*IdsArray)[IdIdx];
				FString IdStr;
				if (!Val.IsValid() || Val->Type != EJson::String || !Val->TryGetString(IdStr))
				{
					OutErrorMessage = FString::Printf(TEXT("Schema v2: Non-string weather ID at index %d in 'weather_ids'."), IdIdx);
					return false;
				}
				IdStr.TrimStartAndEndInline();
				if (IdStr.IsEmpty())
				{
					OutErrorMessage = FString::Printf(TEXT("Schema v2: Empty weather ID at index %d in 'weather_ids'."), IdIdx);
					return false;
				}
				const FName WeatherId(*IdStr);
				if (WeatherId.IsNone())
				{
					OutErrorMessage = FString::Printf(TEXT("Schema v2: Invalid 'None' weather ID at index %d in 'weather_ids'."), IdIdx);
					return false;
				}
				if (SeenWeatherIds.Contains(WeatherId))
				{
					OutErrorMessage = FString::Printf(TEXT("Schema v2: Duplicate weather ID '%s' in 'weather_ids'."), *WeatherId.ToString());
					return false;
				}
				SeenWeatherIds.Add(WeatherId);
				WeatherIds.Add(WeatherId);
			}
			// 按当前 JSON WeatherIds 重建调色板，复用匹配 ID 的 UDW 预设/自定义显示名，清除旧僵尸条目。
			RebuildPaletteForWeatherIds(Payload.WeatherPalette, WeatherIds, TargetAsset->WeatherPalette, /*bUseParisDefaults*/ false);
		}
		else
		{
			OutErrorMessage = TEXT("Schema v2: Missing required 'weather_palette' or 'weather_ids' field.");
			return false;
		}

		// 5. Entries (validate non-empty, Month 1..12, Day 1..DaysInMonth, no duplicate (m,d), valid slots & granularity match)
		const TArray<TSharedPtr<FJsonValue>>* EntriesArray = nullptr;
		const TSharedPtr<FJsonValue> EntriesField = RootObject->TryGetField(TEXT("entries"));
		const TSharedPtr<FJsonValue> DaysField = RootObject->TryGetField(TEXT("days"));
		if (EntriesField.IsValid() && !EntriesField->IsNull())
		{
			if (!TryGetStrictArray(EntriesField, EntriesArray))
			{
				OutErrorMessage = TEXT("Schema v2: 'entries' field must be a JSON array.");
				return false;
			}
		}
		else if (DaysField.IsValid() && !DaysField->IsNull())
		{
			if (!TryGetStrictArray(DaysField, EntriesArray))
			{
				OutErrorMessage = TEXT("Schema v2: 'days' field must be a JSON array.");
				return false;
			}
		}
		else
		{
			OutErrorMessage = TEXT("Schema v2: Missing required 'entries' (or 'days') array.");
			return false;
		}

		if (!EntriesArray || EntriesArray->IsEmpty())
		{
			OutErrorMessage = TEXT("Schema v2: 'entries' array must not be empty.");
			return false;
		}

		int32 TopSampleYears = 30;
		bool bHasTopSampleYears = false;
		if (!TryReadOptionalInt(RootObject, TEXT("sample_years"), TopSampleYears, bHasTopSampleYears, OutErrorMessage, TEXT("Schema v2"))) return false;
		if (bHasTopSampleYears && TopSampleYears < 0)
		{
			OutErrorMessage = TEXT("Schema v2: 'sample_years' must be >= 0.");
			return false;
		}

		int32 ExpectedSlots = bHasExplicitGranularity ? ExpectedSlotsForGranularity(Payload.Granularity) : 0;
		TSet<int32> SeenMonthDays;
		Payload.CompiledEntries.Reserve(EntriesArray->Num());

		for (int32 EntryIdx = 0; EntryIdx < EntriesArray->Num(); ++EntryIdx)
		{
			const TSharedPtr<FJsonObject>* EntryObjPtr = nullptr;
			if (!TryGetStrictObject((*EntriesArray)[EntryIdx], EntryObjPtr))
			{
				OutErrorMessage = FString::Printf(TEXT("Schema v2: Entry at index %d in 'entries' is not a JSON object."), EntryIdx);
				return false;
			}
			const TSharedPtr<FJsonObject>& EntryObj = *EntryObjPtr;

			int32 Month = 0;
			bool bFoundMonth = false;
			if (!TryReadOptionalInt(EntryObj, TEXT("m"), Month, bFoundMonth, OutErrorMessage, TEXT("Schema v2 entry"))) return false;
			if (!bFoundMonth && !TryReadOptionalInt(EntryObj, TEXT("month"), Month, bFoundMonth, OutErrorMessage, TEXT("Schema v2 entry"))) return false;
			if (!bFoundMonth)
			{
				OutErrorMessage = FString::Printf(TEXT("Schema v2: Entry at index %d is missing numeric 'm' / 'month' field."), EntryIdx);
				return false;
			}

			int32 Day = 0;
			bool bFoundDay = false;
			if (!TryReadOptionalInt(EntryObj, TEXT("d"), Day, bFoundDay, OutErrorMessage, TEXT("Schema v2 entry"))) return false;
			if (!bFoundDay && !TryReadOptionalInt(EntryObj, TEXT("day"), Day, bFoundDay, OutErrorMessage, TEXT("Schema v2 entry"))) return false;
			if (!bFoundDay)
			{
				OutErrorMessage = FString::Printf(TEXT("Schema v2: Entry at index %d is missing numeric 'd' / 'day' field."), EntryIdx);
				return false;
			}

			if (Month < 1 || Month > 12)
			{
				OutErrorMessage = FString::Printf(TEXT("Schema v2: Invalid Month %d at entry index %d (must be 1..12)."), Month, EntryIdx);
				return false;
			}
			const int32 MaxDayInMonth = FDateTime::DaysInMonth(2024, Month);
			if (Day < 1 || Day > MaxDayInMonth)
			{
				OutErrorMessage = FString::Printf(TEXT("Schema v2: Invalid Day %d for Month %d at entry index %d (must be 1..%d)."), Day, Month, EntryIdx, MaxDayInMonth);
				return false;
			}

			const int32 MonthDayKey = Month * 100 + Day;
			if (SeenMonthDays.Contains(MonthDayKey))
			{
				OutErrorMessage = FString::Printf(TEXT("Schema v2: Duplicate entry for Month=%d Day=%d at index %d."), Month, Day, EntryIdx);
				return false;
			}
			SeenMonthDays.Add(MonthDayKey);

			int32 EntrySampleYears = TopSampleYears;
			bool bHasEntrySampleYears = false;
			if (!TryReadOptionalInt(EntryObj, TEXT("sample_years"), EntrySampleYears, bHasEntrySampleYears, OutErrorMessage, TEXT("Schema v2 entry"))) return false;
			if (bHasEntrySampleYears && EntrySampleYears < 0)
			{
				OutErrorMessage = FString::Printf(TEXT("Schema v2: Negative 'sample_years' at M=%d D=%d."), Month, Day);
				return false;
			}

			double TempMinD = 10.0, TempMaxD = 22.0, HumMinD = 50.0, HumMaxD = 75.0;
			bool bFoundVal = false;
			if (!TryReadOptionalFiniteNumber(EntryObj, TEXT("temp_min"), TempMinD, bFoundVal, OutErrorMessage, TEXT("Schema v2 entry"))) return false;
			if (!bFoundVal && !TryReadOptionalFiniteNumber(EntryObj, TEXT("temperature_min"), TempMinD, bFoundVal, OutErrorMessage, TEXT("Schema v2 entry"))) return false;

			bFoundVal = false;
			if (!TryReadOptionalFiniteNumber(EntryObj, TEXT("temp_max"), TempMaxD, bFoundVal, OutErrorMessage, TEXT("Schema v2 entry"))) return false;
			if (!bFoundVal && !TryReadOptionalFiniteNumber(EntryObj, TEXT("temperature_max"), TempMaxD, bFoundVal, OutErrorMessage, TEXT("Schema v2 entry"))) return false;

			if (!TryReadOptionalFiniteNumber(EntryObj, TEXT("humidity_min"), HumMinD, bFoundVal, OutErrorMessage, TEXT("Schema v2 entry"))) return false;
			if (!TryReadOptionalFiniteNumber(EntryObj, TEXT("humidity_max"), HumMaxD, bFoundVal, OutErrorMessage, TEXT("Schema v2 entry"))) return false;

			float TempMin = static_cast<float>(TempMinD);
			float TempMax = static_cast<float>(TempMaxD);
			float HumMin = FMath::Clamp(static_cast<float>(HumMinD), 0.0f, 100.0f);
			float HumMax = FMath::Clamp(static_cast<float>(HumMaxD), 0.0f, 100.0f);
			if (TempMin > TempMax) Swap(TempMin, TempMax);
			if (HumMin > HumMax) Swap(HumMin, HumMax);

			FUDSC_CompiledClimateDayEntry DayEntry;
			DayEntry.Month = Month;
			DayEntry.Day = Day;
			DayEntry.SampleYears = EntrySampleYears;
			DayEntry.TemperatureRangeCelsius = FVector2D(TempMin, TempMax);
			DayEntry.HumidityRangePercent = FVector2D(HumMin, HumMax);

			const TArray<TSharedPtr<FJsonValue>>* SlotsArray = nullptr;
			const TSharedPtr<FJsonValue> SlotsField = EntryObj->TryGetField(TEXT("slots"));
			const TSharedPtr<FJsonValue> SlotDataField = EntryObj->TryGetField(TEXT("slot_data"));
			if (SlotsField.IsValid() && !SlotsField->IsNull())
			{
				if (!TryGetStrictArray(SlotsField, SlotsArray))
				{
					OutErrorMessage = FString::Printf(TEXT("Schema v2: 'slots' at M=%d D=%d must be an array."), Month, Day);
					return false;
				}
			}
			else if (SlotDataField.IsValid() && !SlotDataField->IsNull())
			{
				if (!TryGetStrictArray(SlotDataField, SlotsArray))
				{
					OutErrorMessage = FString::Printf(TEXT("Schema v2: 'slot_data' at M=%d D=%d must be an array."), Month, Day);
					return false;
				}
			}

			if (!SlotsArray || SlotsArray->IsEmpty())
			{
				OutErrorMessage = FString::Printf(TEXT("Schema v2: Entry at M=%d D=%d has missing or empty 'slots' array."), Month, Day);
				return false;
			}

			if (ExpectedSlots == 0)
			{
				EUDSC_WeatherGranularity InferredGran = EUDSC_WeatherGranularity::Hourly;
				if (!TryInferGranularityFromSlotCount(SlotsArray->Num(), InferredGran))
				{
					OutErrorMessage = FString::Printf(TEXT("Schema v2: Entry at M=%d D=%d has invalid slot count %d (expected 1, 4, or 24)."), Month, Day, SlotsArray->Num());
					return false;
				}
				Payload.Granularity = InferredGran;
				ExpectedSlots = SlotsArray->Num();
			}
			else if (SlotsArray->Num() != ExpectedSlots)
			{
				OutErrorMessage = FString::Printf(TEXT("Schema v2: Entry at M=%d D=%d has %d slot(s), expected %d for configured granularity."),
					Month, Day, SlotsArray->Num(), ExpectedSlots);
				return false;
			}

			DayEntry.Slots.Reserve(SlotsArray->Num());
			for (int32 SlotIdx = 0; SlotIdx < SlotsArray->Num(); ++SlotIdx)
			{
				const TSharedPtr<FJsonValue>& SlotVal = (*SlotsArray)[SlotIdx];
				const TArray<TSharedPtr<FJsonValue>>* WeightsArray = nullptr;
				if (!TryGetStrictArray(SlotVal, WeightsArray))
				{
					const TSharedPtr<FJsonObject>* SlotObjPtr = nullptr;
					if (TryGetStrictObject(SlotVal, SlotObjPtr))
					{
						const TSharedPtr<FJsonValue> ProbField = (*SlotObjPtr)->TryGetField(TEXT("probabilities"));
						TryGetStrictArray(ProbField, WeightsArray);
					}
				}

				if (!WeightsArray)
				{
					OutErrorMessage = FString::Printf(TEXT("Schema v2: Invalid slot format at M=%d D=%d Slot=%d."), Month, Day, SlotIdx);
					return false;
				}

				if (WeightsArray->Num() != WeatherIds.Num())
				{
					OutErrorMessage = FString::Printf(TEXT("Schema v2: Slot weight count %d does not match weather ID count %d."),
						WeightsArray->Num(), WeatherIds.Num());
					return false;
				}

				FUDSC_CompiledClimateSlot Slot;
				Slot.SlotIndex = SlotIdx;
				Slot.TemperatureRangeCelsius = DayEntry.TemperatureRangeCelsius;
				Slot.HumidityRangePercent = DayEntry.HumidityRangePercent;
				Slot.NormalizedWeights.SetNumZeroed(Payload.WeatherPalette.Num());

				float TotalWeight = 0.0f;
				for (int32 Idx = 0; Idx < WeatherIds.Num(); ++Idx)
				{
					const TSharedPtr<FJsonValue>& WeightVal = (*WeightsArray)[Idx];
					double RawDouble = 0.0;
					if (!WeightVal.IsValid() || WeightVal->Type != EJson::Number || !WeightVal->TryGetNumber(RawDouble) || !FMath::IsFinite(RawDouble))
					{
						OutErrorMessage = FString::Printf(TEXT("Schema v2: Non-numeric or non-finite weight at M=%d D=%d Slot=%d Index=%d."), Month, Day, SlotIdx, Idx);
						return false;
					}

					const int32 PalIdx = FindPaletteIndexInArray(Payload.WeatherPalette, WeatherIds[Idx]);
					const float W = FMath::Max(0.0f, static_cast<float>(RawDouble));
					if (PalIdx != INDEX_NONE && PalIdx < Slot.NormalizedWeights.Num())
					{
						Slot.NormalizedWeights[PalIdx] = W;
					}
					TotalWeight += W;
				}

				if (TotalWeight > KINDA_SMALL_NUMBER)
				{
					for (float& W : Slot.NormalizedWeights) W /= TotalWeight;
				}
				else if (!Slot.NormalizedWeights.IsEmpty())
				{
					const float EqualW = 1.0f / static_cast<float>(Slot.NormalizedWeights.Num());
					for (float& W : Slot.NormalizedWeights) W = EqualW;
				}

				DayEntry.Slots.Add(MoveTemp(Slot));
			}

			Payload.CompiledEntries.Add(MoveTemp(DayEntry));
		}

		Payload.CompiledEntries.Sort([](const FUDSC_CompiledClimateDayEntry& A, const FUDSC_CompiledClimateDayEntry& B)
		{
			if (A.Month != B.Month) return A.Month < B.Month;
			return A.Day < B.Day;
		});

		CommitParsedPayloadToAsset(TargetAsset, MoveTemp(Payload), NSLOCTEXT("UDSC_ClimateDataImporter", "ImportSchemaV2", "导入气候 JSON (Schema v2)"));
		return true;
	}

	bool ParseAndApplyLegacyV1(
		UUDSC_ClimateProfileAsset* TargetAsset,
		const TSharedPtr<FJsonObject>& RootObject,
		FString& OutErrorMessage)
	{
		if (!IsValid(TargetAsset) || !RootObject.IsValid())
		{
			OutErrorMessage = TEXT("Legacy v1: TargetAsset or RootObject is invalid.");
			return false;
		}

		// Stage into local payload first so any validation failure leaves TargetAsset completely untouched.
		FParsedClimatePayload Payload;
		Payload.Geography = TargetAsset->Geography;
		Payload.Granularity = TargetAsset->Granularity;
		Payload.ContinuityRules = TargetAsset->ContinuityRules;

		// 1. Paris baseline geography
		Payload.Geography.Latitude = 48.8566f;
		Payload.Geography.Longitude = 2.3522f;
		Payload.Geography.TimeZone = 1.0f;
		Payload.Geography.bApplyDaylightSavingTime = true;
		Payload.Geography.DaylightSavingStartMonth = 3;
		Payload.Geography.DaylightSavingStartDayOfWeek = 6; // Sunday
		Payload.Geography.DaylightSavingStartHour = 2;
		Payload.Geography.DaylightSavingEndMonth = 10;
		Payload.Geography.DaylightSavingEndDayOfWeek = 6;
		Payload.Geography.DaylightSavingEndHour = 3;

		// 2. Weather IDs (rebuild palette strictly from current WeatherIds, dropping obsolete zombie entries)
		TArray<FName> WeatherIds;
		TSet<FName> SeenWeatherIds;
		const TSharedPtr<FJsonValue> IdsField = RootObject->TryGetField(TEXT("weather_ids"));
		if (IdsField.IsValid() && !IdsField->IsNull())
		{
			const TArray<TSharedPtr<FJsonValue>>* IdValues = nullptr;
			if (!TryGetStrictArray(IdsField, IdValues) || IdValues->IsEmpty())
			{
				OutErrorMessage = TEXT("Legacy v1: 'weather_ids' must be a non-empty JSON array.");
				return false;
			}
			for (int32 IdIdx = 0; IdIdx < IdValues->Num(); ++IdIdx)
			{
				const TSharedPtr<FJsonValue>& Val = (*IdValues)[IdIdx];
				FString IdStr;
				if (!Val.IsValid() || Val->Type != EJson::String || !Val->TryGetString(IdStr))
				{
					OutErrorMessage = FString::Printf(TEXT("Legacy v1: Non-string weather ID at index %d in 'weather_ids'."), IdIdx);
					return false;
				}
				IdStr.TrimStartAndEndInline();
				if (IdStr.IsEmpty())
				{
					OutErrorMessage = FString::Printf(TEXT("Legacy v1: Empty weather ID at index %d in 'weather_ids'."), IdIdx);
					return false;
				}
				const FName WeatherId(*IdStr);
				if (WeatherId.IsNone())
				{
					OutErrorMessage = FString::Printf(TEXT("Legacy v1: Invalid 'None' weather ID at index %d in 'weather_ids'."), IdIdx);
					return false;
				}
				if (SeenWeatherIds.Contains(WeatherId))
				{
					OutErrorMessage = FString::Printf(TEXT("Legacy v1: Duplicate weather ID '%s' in 'weather_ids'."), *WeatherId.ToString());
					return false;
				}
				SeenWeatherIds.Add(WeatherId);
				WeatherIds.Add(WeatherId);
			}
		}
		else
		{
			for (const FParisPresetDef& Def : GetParisPresetDefs())
			{
				WeatherIds.Add(FName(Def.Id));
			}
		}

		RebuildPaletteForWeatherIds(Payload.WeatherPalette, WeatherIds, TargetAsset->WeatherPalette, /*bUseParisDefaults*/ true);

		// 3. Days (must be non-empty)
		const TArray<TSharedPtr<FJsonValue>>* DaysArray = nullptr;
		const TSharedPtr<FJsonValue> DaysField = RootObject->TryGetField(TEXT("days"));
		if (!DaysField.IsValid() || !TryGetStrictArray(DaysField, DaysArray) || DaysArray->IsEmpty())
		{
			OutErrorMessage = TEXT("Legacy v1: Missing or empty 'days' array.");
			return false;
		}

		int32 DefaultSampleYears = 30;
		const TSharedPtr<FJsonValue> SourceYearsField = RootObject->TryGetField(TEXT("source_years"));
		if (SourceYearsField.IsValid() && !SourceYearsField->IsNull())
		{
			const TArray<TSharedPtr<FJsonValue>>* SourceYears = nullptr;
			if (!TryGetStrictArray(SourceYearsField, SourceYears) || SourceYears->Num() < 2)
			{
				OutErrorMessage = TEXT("Legacy v1: 'source_years' must be an array of at least 2 years.");
				return false;
			}
			double YearStart = 0.0, YearEnd = 0.0;
			if (!(*SourceYears)[0].IsValid() || (*SourceYears)[0]->Type != EJson::Number || !(*SourceYears)[0]->TryGetNumber(YearStart) || !FMath::IsFinite(YearStart)
				|| !(*SourceYears)[1].IsValid() || (*SourceYears)[1]->Type != EJson::Number || !(*SourceYears)[1]->TryGetNumber(YearEnd) || !FMath::IsFinite(YearEnd))
			{
				OutErrorMessage = TEXT("Legacy v1: 'source_years' must contain finite numbers.");
				return false;
			}
			DefaultSampleYears = FMath::Max(1, FMath::RoundToInt(YearEnd - YearStart + 1.0));
		}

		Payload.CompiledEntries.Reserve(DaysArray->Num());
		TSet<int32> SeenMonthDays;
		bool bFoundHours = false;
		bool bFoundPeriods = false;

		for (int32 DayIdx = 0; DayIdx < DaysArray->Num(); ++DayIdx)
		{
			const TSharedPtr<FJsonObject>* DayObjPtr = nullptr;
			if (!TryGetStrictObject((*DaysArray)[DayIdx], DayObjPtr))
			{
				OutErrorMessage = FString::Printf(TEXT("Legacy v1: Entry at index %d in 'days' is not a JSON object."), DayIdx);
				return false;
			}
			const TSharedPtr<FJsonObject>& DayObj = *DayObjPtr;

			int32 Month = 0;
			int32 Day = 0;
			bool bFoundM = false;
			bool bFoundD = false;
			if (!TryReadOptionalInt(DayObj, TEXT("m"), Month, bFoundM, OutErrorMessage, TEXT("Legacy v1 day"))) return false;
			if (!TryReadOptionalInt(DayObj, TEXT("d"), Day, bFoundD, OutErrorMessage, TEXT("Legacy v1 day"))) return false;
			if (!bFoundM || !bFoundD)
			{
				OutErrorMessage = FString::Printf(TEXT("Legacy v1: Entry at index %d is missing numeric 'm' or 'd' field."), DayIdx);
				return false;
			}
			if (Month < 1 || Month > 12)
			{
				OutErrorMessage = FString::Printf(TEXT("Legacy v1: Invalid Month %d at entry index %d (must be 1..12)."), Month, DayIdx);
				return false;
			}
			const int32 MaxDayInMonth = FDateTime::DaysInMonth(2024, Month);
			if (Day < 1 || Day > MaxDayInMonth)
			{
				OutErrorMessage = FString::Printf(TEXT("Legacy v1: Invalid Day %d for Month %d at entry index %d (must be 1..%d)."), Day, Month, DayIdx, MaxDayInMonth);
				return false;
			}

			const int32 MonthDayKey = Month * 100 + Day;
			if (SeenMonthDays.Contains(MonthDayKey))
			{
				OutErrorMessage = FString::Printf(TEXT("Legacy v1: Duplicate entry for Month=%d Day=%d at index %d."), Month, Day, DayIdx);
				return false;
			}
			SeenMonthDays.Add(MonthDayKey);

			int32 DaySampleYears = DefaultSampleYears;
			bool bHasDaySampleYears = false;
			if (!TryReadOptionalInt(DayObj, TEXT("sample_years"), DaySampleYears, bHasDaySampleYears, OutErrorMessage, TEXT("Legacy v1 day"))) return false;
			if (bHasDaySampleYears && DaySampleYears < 0)
			{
				OutErrorMessage = FString::Printf(TEXT("Legacy v1: Negative 'sample_years' at M=%d D=%d."), Month, Day);
				return false;
			}

			FUDSC_CompiledClimateDayEntry DayEntry;
			DayEntry.Month = Month;
			DayEntry.Day = Day;
			DayEntry.SampleYears = DaySampleYears;

			// Seasonal temperature and humidity defaults
			if (DayEntry.Month == 12 || DayEntry.Month <= 2)
			{
				DayEntry.TemperatureRangeCelsius = FVector2D(1.0f, 7.0f);
				DayEntry.HumidityRangePercent = FVector2D(75.0f, 92.0f);
			}
			else if (DayEntry.Month >= 3 && DayEntry.Month <= 5)
			{
				DayEntry.TemperatureRangeCelsius = FVector2D(8.0f, 18.0f);
				DayEntry.HumidityRangePercent = FVector2D(55.0f, 75.0f);
			}
			else if (DayEntry.Month >= 6 && DayEntry.Month <= 8)
			{
				DayEntry.TemperatureRangeCelsius = FVector2D(16.0f, 28.0f);
				DayEntry.HumidityRangePercent = FVector2D(45.0f, 65.0f);
			}
			else
			{
				DayEntry.TemperatureRangeCelsius = FVector2D(9.0f, 19.0f);
				DayEntry.HumidityRangePercent = FVector2D(65.0f, 85.0f);
			}

			const TArray<TSharedPtr<FJsonValue>>* SlotsArray = nullptr;
			const TSharedPtr<FJsonValue> HoursField = DayObj->TryGetField(TEXT("hours"));
			const TSharedPtr<FJsonValue> PeriodsField = DayObj->TryGetField(TEXT("periods"));
			int32 ExpectedSlots = 0;

			if (HoursField.IsValid() && !HoursField->IsNull())
			{
				if (!TryGetStrictArray(HoursField, SlotsArray))
				{
					OutErrorMessage = FString::Printf(TEXT("Legacy v1: 'hours' at M=%d D=%d must be an array."), Month, Day);
					return false;
				}
				bFoundHours = true;
				ExpectedSlots = 24;
			}
			else if (PeriodsField.IsValid() && !PeriodsField->IsNull())
			{
				if (!TryGetStrictArray(PeriodsField, SlotsArray))
				{
					OutErrorMessage = FString::Printf(TEXT("Legacy v1: 'periods' at M=%d D=%d must be an array."), Month, Day);
					return false;
				}
				bFoundPeriods = true;
				ExpectedSlots = 4;
			}

			if (!SlotsArray || SlotsArray->IsEmpty())
			{
				OutErrorMessage = FString::Printf(TEXT("Legacy v1: Entry at M=%d D=%d is missing 'hours'/'periods' slots."), Month, Day);
				return false;
			}
			if (bFoundHours && bFoundPeriods)
			{
				OutErrorMessage = FString::Printf(TEXT("Legacy v1: Inconsistent mix of 'hours' and 'periods' across days (at M=%d D=%d)."), Month, Day);
				return false;
			}
			if (SlotsArray->Num() != ExpectedSlots)
			{
				OutErrorMessage = FString::Printf(TEXT("Legacy v1: Entry at M=%d D=%d has %d slot(s), expected %d."), Month, Day, SlotsArray->Num(), ExpectedSlots);
				return false;
			}

			DayEntry.Slots.Reserve(SlotsArray->Num());
			for (int32 SlotIdx = 0; SlotIdx < SlotsArray->Num(); ++SlotIdx)
			{
				const TArray<TSharedPtr<FJsonValue>>* WeightValues = nullptr;
				if (!TryGetStrictArray((*SlotsArray)[SlotIdx], WeightValues))
				{
					OutErrorMessage = FString::Printf(TEXT("Legacy v1: Invalid slot weights array at M=%d D=%d Slot=%d."), Month, Day, SlotIdx);
					return false;
				}
				if (WeightValues->Num() != WeatherIds.Num())
				{
					OutErrorMessage = FString::Printf(TEXT("Legacy v1: Slot weight count %d does not match weather ID count %d at M=%d D=%d Slot=%d."),
						WeightValues->Num(), WeatherIds.Num(), Month, Day, SlotIdx);
					return false;
				}

				FUDSC_CompiledClimateSlot Slot;
				Slot.SlotIndex = SlotIdx;
				Slot.TemperatureRangeCelsius = DayEntry.TemperatureRangeCelsius;
				Slot.HumidityRangePercent = DayEntry.HumidityRangePercent;
				Slot.NormalizedWeights.SetNumZeroed(Payload.WeatherPalette.Num());

				float TotalWeight = 0.0f;
				for (int32 WIdx = 0; WIdx < WeatherIds.Num(); ++WIdx)
				{
					const TSharedPtr<FJsonValue>& WeightVal = (*WeightValues)[WIdx];
					double RawDouble = 0.0;
					if (!WeightVal.IsValid() || WeightVal->Type != EJson::Number || !WeightVal->TryGetNumber(RawDouble) || !FMath::IsFinite(RawDouble))
					{
						OutErrorMessage = FString::Printf(TEXT("Legacy v1: Non-numeric or non-finite weight at M=%d D=%d Slot=%d Index=%d."), Month, Day, SlotIdx, WIdx);
						return false;
					}

					const int32 PalIdx = FindPaletteIndexInArray(Payload.WeatherPalette, WeatherIds[WIdx]);
					const float W = FMath::Max(0.0f, static_cast<float>(RawDouble));
					if (PalIdx != INDEX_NONE && PalIdx < Slot.NormalizedWeights.Num())
					{
						Slot.NormalizedWeights[PalIdx] = W;
					}
					TotalWeight += W;
				}

				if (TotalWeight > KINDA_SMALL_NUMBER)
				{
					for (float& W : Slot.NormalizedWeights) W /= TotalWeight;
				}
				else if (!Slot.NormalizedWeights.IsEmpty())
				{
					const float EqualW = 1.0f / static_cast<float>(Slot.NormalizedWeights.Num());
					for (float& W : Slot.NormalizedWeights) W = EqualW;
				}

				DayEntry.Slots.Add(MoveTemp(Slot));
			}

			Payload.CompiledEntries.Add(MoveTemp(DayEntry));
		}

		Payload.Granularity = bFoundHours ? EUDSC_WeatherGranularity::Hourly : EUDSC_WeatherGranularity::Period;

		Payload.CompiledEntries.Sort([](const FUDSC_CompiledClimateDayEntry& A, const FUDSC_CompiledClimateDayEntry& B)
		{
			if (A.Month != B.Month) return A.Month < B.Month;
			return A.Day < B.Day;
		});

		CommitParsedPayloadToAsset(TargetAsset, MoveTemp(Payload), NSLOCTEXT("UDSC_ClimateDataImporter", "ImportLegacyV1", "导入气候 JSON (Legacy v1)"));
		return true;
	}
}

bool UUDSC_ClimateDataImporter::ImportClimateFromJsonFile(
	UUDSC_ClimateProfileAsset* TargetAsset,
	const FString& AbsoluteJsonFilePath,
	FString& OutErrorMessage)
{
	OutErrorMessage.Reset();

	if (!IsValid(TargetAsset))
	{
		OutErrorMessage = TEXT("ImportClimateFromJsonFile: TargetAsset is null.");
		UE_LOG(LogUDSControllerEditor, Warning, TEXT("%s"), *OutErrorMessage);
		return false;
	}

	const FString TrimmedInput = AbsoluteJsonFilePath.TrimStartAndEnd();
	if (TrimmedInput.IsEmpty())
	{
		OutErrorMessage = TEXT("ImportClimateFromJsonFile: File path is empty.");
		UE_LOG(LogUDSControllerEditor, Warning, TEXT("%s"), *OutErrorMessage);
		return false;
	}

	FString NormalizedPath = TrimmedInput;
	FPaths::NormalizeFilename(NormalizedPath);
	FPaths::RemoveDuplicateSlashes(NormalizedPath);
	if (FPaths::IsRelative(NormalizedPath))
	{
		// UE 的 FPaths::ProjectContentDir() / ProjectSavedDir() 等在编辑器下常返回相对 Engine/Binaries/Win64 的 "../../../../..." 前缀；
		// 命中受信任的 UE 目录前缀时仅检查其后缀子路径，并校验展开后的规范路径不越出对应根目录。
		auto NormalizeDirPrefix = [](FString Dir)
		{
			FPaths::NormalizeFilename(Dir);
			FPaths::RemoveDuplicateSlashes(Dir);
			if (!Dir.IsEmpty() && !Dir.EndsWith(TEXT("/"))) Dir += TEXT("/");
			return Dir;
		};

		const FString TrustedRelDirs[] = {
			NormalizeDirPrefix(FPaths::ProjectContentDir()),
			NormalizeDirPrefix(FPaths::ProjectSavedDir()),
			NormalizeDirPrefix(FPaths::ProjectIntermediateDir()),
			NormalizeDirPrefix(FPaths::ProjectPluginsDir()),
			NormalizeDirPrefix(FPaths::EngineContentDir()),
			NormalizeDirPrefix(FPaths::EnginePluginsDir())
		};

		bool bMatchedTrustedPrefix = false;
		for (const FString& RelPrefix : TrustedRelDirs)
		{
			if (RelPrefix.IsEmpty() || !NormalizedPath.StartsWith(RelPrefix, ESearchCase::IgnoreCase)) continue;
			const FString Suffix = NormalizedPath.RightChop(RelPrefix.Len());
			if (HasRelativeTraversalSegment(Suffix))
			{
				OutErrorMessage = FString::Printf(TEXT("ImportClimateFromJsonFile: Relative path must not contain '..' traversal segments: %s"), *TrimmedInput);
				UE_LOG(LogUDSControllerEditor, Warning, TEXT("%s"), *OutErrorMessage);
				return false;
			}
			const FString CanonicalRoot = NormalizeDirPrefix(FPaths::ConvertRelativePathToFull(RelPrefix));
			NormalizedPath = FPaths::ConvertRelativePathToFull(NormalizedPath);
			FPaths::NormalizeFilename(NormalizedPath);
			FPaths::RemoveDuplicateSlashes(NormalizedPath);
			if (!NormalizedPath.StartsWith(CanonicalRoot, ESearchCase::IgnoreCase))
			{
				OutErrorMessage = FString::Printf(TEXT("ImportClimateFromJsonFile: Relative path escapes root directory: %s"), *TrimmedInput);
				UE_LOG(LogUDSControllerEditor, Warning, TEXT("%s"), *OutErrorMessage);
				return false;
			}
			bMatchedTrustedPrefix = true;
			break;
		}

		if (!bMatchedTrustedPrefix)
		{
			if (HasRelativeTraversalSegment(NormalizedPath))
			{
				OutErrorMessage = FString::Printf(TEXT("ImportClimateFromJsonFile: Relative path must not contain '..' traversal segments: %s"), *TrimmedInput);
				UE_LOG(LogUDSControllerEditor, Warning, TEXT("%s"), *OutErrorMessage);
				return false;
			}
			const FString ContentRoot = NormalizeDirPrefix(FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir()));
			NormalizedPath = FPaths::ConvertRelativePathToFull(FPaths::Combine(ContentRoot, NormalizedPath));
			FPaths::NormalizeFilename(NormalizedPath);
			FPaths::RemoveDuplicateSlashes(NormalizedPath);
			if (!NormalizedPath.StartsWith(ContentRoot, ESearchCase::IgnoreCase))
			{
				OutErrorMessage = FString::Printf(TEXT("ImportClimateFromJsonFile: Relative path escapes Content directory: %s"), *TrimmedInput);
				UE_LOG(LogUDSControllerEditor, Warning, TEXT("%s"), *OutErrorMessage);
				return false;
			}
		}
	}
	else
	{
		NormalizedPath = FPaths::ConvertRelativePathToFull(NormalizedPath);
	}

	if (!FPaths::FileExists(NormalizedPath))
	{
		OutErrorMessage = FString::Printf(TEXT("ImportClimateFromJsonFile: File does not exist: %s"), *NormalizedPath);
		UE_LOG(LogUDSControllerEditor, Warning, TEXT("%s"), *OutErrorMessage);
		return false;
	}

	const int64 FileSize = IFileManager::Get().FileSize(*NormalizedPath);
	if (FileSize < 0)
	{
		OutErrorMessage = FString::Printf(TEXT("ImportClimateFromJsonFile: Unable to determine file size: %s"), *NormalizedPath);
		UE_LOG(LogUDSControllerEditor, Warning, TEXT("%s"), *OutErrorMessage);
		return false;
	}
	if (FileSize > GMaxClimateJsonFileBytes)
	{
		OutErrorMessage = FString::Printf(TEXT("ImportClimateFromJsonFile: File size (%lld bytes) exceeds maximum limit (%lld bytes): %s"),
			FileSize, GMaxClimateJsonFileBytes, *NormalizedPath);
		UE_LOG(LogUDSControllerEditor, Warning, TEXT("%s"), *OutErrorMessage);
		return false;
	}

	FString JsonContent;
	if (!FFileHelper::LoadFileToString(JsonContent, *NormalizedPath))
	{
		OutErrorMessage = FString::Printf(TEXT("ImportClimateFromJsonFile: Failed to read file content: %s"), *NormalizedPath);
		UE_LOG(LogUDSControllerEditor, Warning, TEXT("%s"), *OutErrorMessage);
		return false;
	}

	return ImportClimateFromJsonString(TargetAsset, JsonContent, OutErrorMessage);
}

bool UUDSC_ClimateDataImporter::ImportClimateFromJsonString(
	UUDSC_ClimateProfileAsset* TargetAsset,
	const FString& JsonContent,
	FString& OutErrorMessage)
{
	OutErrorMessage.Reset();

	if (!IsValid(TargetAsset))
	{
		OutErrorMessage = TEXT("ImportClimateFromJsonString: TargetAsset is null.");
		UE_LOG(LogUDSControllerEditor, Warning, TEXT("%s"), *OutErrorMessage);
		return false;
	}

	if (JsonContent.IsEmpty())
	{
		OutErrorMessage = TEXT("ImportClimateFromJsonString: JsonContent is empty.");
		UE_LOG(LogUDSControllerEditor, Warning, TEXT("%s"), *OutErrorMessage);
		return false;
	}

	TSharedPtr<FJsonObject> RootObject;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonContent);
	if (!FJsonSerializer::Deserialize(Reader, RootObject) || !RootObject.IsValid())
	{
		OutErrorMessage = FString::Printf(TEXT("ImportClimateFromJsonString: Malformed JSON syntax: %s"), *Reader->GetErrorMessage());
		UE_LOG(LogUDSControllerEditor, Warning, TEXT("%s"), *OutErrorMessage);
		return false;
	}

	bool bSuccess = false;
	int32 Version = 0;
	bool bFoundVersion = false;
	if (!TryReadOptionalInt(RootObject, TEXT("schema_version"), Version, bFoundVersion, OutErrorMessage, TEXT("ImportClimateFromJsonString"))) return false;
	if (!bFoundVersion && !TryReadOptionalInt(RootObject, TEXT("version"), Version, bFoundVersion, OutErrorMessage, TEXT("ImportClimateFromJsonString"))) return false;

	if (bFoundVersion)
	{
		if (Version == 2)
		{
			bSuccess = ParseAndApplySchemaV2(TargetAsset, RootObject, OutErrorMessage);
		}
		else if (Version == 1)
		{
			bSuccess = ParseAndApplyLegacyV1(TargetAsset, RootObject, OutErrorMessage);
		}
		else
		{
			OutErrorMessage = FString::Printf(TEXT("ImportClimateFromJsonString: Unsupported schema_version %d. Expected schema_version 1 or 2."), Version);
			UE_LOG(LogUDSControllerEditor, Warning, TEXT("%s"), *OutErrorMessage);
			return false;
		}
	}
	else if (RootObject->HasField(TEXT("schema")) || RootObject->HasField(TEXT("days")) || RootObject->HasField(TEXT("periods")))
	{
		bSuccess = ParseAndApplyLegacyV1(TargetAsset, RootObject, OutErrorMessage);
	}
	else
	{
		OutErrorMessage = TEXT("ImportClimateFromJsonString: Unrecognized JSON format. Missing schema_version 2 or legacy v1 indicators.");
		UE_LOG(LogUDSControllerEditor, Warning, TEXT("%s"), *OutErrorMessage);
		return false;
	}

	if (bSuccess)
	{
		UE_LOG(LogUDSControllerEditor, Log, TEXT("ImportClimateFromJson: Successfully baked %d compiled days into asset '%s'."),
			TargetAsset->CompiledEntries.Num(), *TargetAsset->GetName());
	}
	else
	{
		UE_LOG(LogUDSControllerEditor, Warning, TEXT("ImportClimateFromJson failed for '%s': %s"),
			*TargetAsset->GetName(), *OutErrorMessage);
	}

	return bSuccess;
}

bool UUDSC_ClimateDataImporter::ValidateDataTableForBaking(
	const UDataTable* SourceDataTable,
	const UUDSC_ClimateProfileAsset* TargetAsset,
	TArray<FUDSC_ClimateValidationIssue>& OutIssues,
	FString& OutSummaryMessage)
{
	OutIssues.Reset();
	OutSummaryMessage.Reset();

	if (!IsValid(SourceDataTable))
	{
		FUDSC_ClimateValidationIssue Issue;
		Issue.bIsError = true;
		Issue.Message = TEXT("SourceDataTable is null.");
		OutIssues.Add(Issue);
		OutSummaryMessage = Issue.Message;
		return false;
	}

	const UScriptStruct* RowStruct = SourceDataTable->GetRowStruct();
	if (!RowStruct || !RowStruct->IsChildOf(FUDSC_ClimateProbabilityRow::StaticStruct()))
	{
		FUDSC_ClimateValidationIssue Issue;
		Issue.bIsError = true;
		Issue.Message = FString::Printf(TEXT("SourceDataTable row struct is '%s', expected '%s'."),
			*GetNameSafe(RowStruct), *FUDSC_ClimateProbabilityRow::StaticStruct()->GetName());
		OutIssues.Add(Issue);
		OutSummaryMessage = Issue.Message;
		return false;
	}

	if (SourceDataTable->GetRowMap().IsEmpty())
	{
		FUDSC_ClimateValidationIssue Issue;
		Issue.bIsError = true;
		Issue.Message = TEXT("SourceDataTable contains no data rows.");
		OutIssues.Add(Issue);
		OutSummaryMessage = Issue.Message;
		return false;
	}

	if (!IsValid(TargetAsset))
	{
		FUDSC_ClimateValidationIssue Issue;
		Issue.bIsError = true;
		Issue.Message = TEXT("TargetAsset is null.");
		OutIssues.Add(Issue);
		OutSummaryMessage = Issue.Message;
		return false;
	}

	const bool bHasPalette = !TargetAsset->WeatherPalette.IsEmpty();
	int32 ErrorCount = 0;
	int32 WarningCount = 0;

	// Note: Runtime ResolveModeA_DataTable supports 6-tier matching:
	// (M, D, S) > (M, D, -1) > (M, 0, S) > (M, 0, -1) > (0, 0, S) > (0, 0, -1).
	for (const auto& Pair : SourceDataTable->GetRowMap())
	{
		const FName RowName = Pair.Key;
		const FUDSC_ClimateProbabilityRow* Row = reinterpret_cast<const FUDSC_ClimateProbabilityRow*>(Pair.Value);
		if (!Row) continue;

		if (Row->Month < 0 || Row->Month > 12)
		{
			FUDSC_ClimateValidationIssue Issue;
			Issue.RowName = RowName;
			Issue.bIsError = true;
			Issue.Message = FString::Printf(TEXT("Invalid Month '%d' (must be 0~12, where 0 is wildcard)."), Row->Month);
			OutIssues.Add(Issue);
			++ErrorCount;
		}

		if (Row->Month == 0 && Row->Day > 0)
		{
			FUDSC_ClimateValidationIssue Issue;
			Issue.RowName = RowName;
			Issue.bIsError = true;
			Issue.Message = FString::Printf(TEXT("Month 0 is global wildcard and must have Day 0 (got Day %d)."), Row->Day);
			OutIssues.Add(Issue);
			++ErrorCount;
		}

		if (Row->Day < 0 || Row->Day > 31)
		{
			FUDSC_ClimateValidationIssue Issue;
			Issue.RowName = RowName;
			Issue.bIsError = true;
			Issue.Message = FString::Printf(TEXT("Invalid Day '%d' (must be 0~31, where 0 is wildcard)."), Row->Day);
			OutIssues.Add(Issue);
			++ErrorCount;
		}
		else if (Row->Month >= 1 && Row->Month <= 12 && Row->Day > FDateTime::DaysInMonth(2024, Row->Month))
		{
			FUDSC_ClimateValidationIssue Issue;
			Issue.RowName = RowName;
			Issue.bIsError = true;
			Issue.Message = FString::Printf(TEXT("Day '%d' exceeds maximum days in month %d."), Row->Day, Row->Month);
			OutIssues.Add(Issue);
			++ErrorCount;
		}

		if (Row->TimeSlot < -1 || Row->TimeSlot > 23)
		{
			FUDSC_ClimateValidationIssue Issue;
			Issue.RowName = RowName;
			Issue.bIsError = true;
			Issue.Message = FString::Printf(TEXT("Invalid TimeSlot '%d' (must be -1~23, where -1 is full day wildcard)."), Row->TimeSlot);
			OutIssues.Add(Issue);
			++ErrorCount;
		}
		else if (TargetAsset->Granularity == EUDSC_WeatherGranularity::Daily && Row->TimeSlot > 0)
		{
			FUDSC_ClimateValidationIssue Issue;
			Issue.RowName = RowName;
			Issue.bIsError = false;
			Issue.Message = FString::Printf(TEXT("TimeSlot '%d' is unused/ignored in Daily granularity mode."), Row->TimeSlot);
			OutIssues.Add(Issue);
			++WarningCount;
		}
		else if (TargetAsset->Granularity == EUDSC_WeatherGranularity::Period && Row->TimeSlot > 3)
		{
			FUDSC_ClimateValidationIssue Issue;
			Issue.RowName = RowName;
			Issue.bIsError = false;
			Issue.Message = FString::Printf(TEXT("TimeSlot '%d' is invalid for 4-period mode."), Row->TimeSlot);
			OutIssues.Add(Issue);
			++WarningCount;
		}

		if (!FMath::IsFinite(Row->TemperatureRangeCelsius.X) || !FMath::IsFinite(Row->TemperatureRangeCelsius.Y))
		{
			FUDSC_ClimateValidationIssue Issue;
			Issue.RowName = RowName;
			Issue.bIsError = true;
			Issue.Message = TEXT("Temperature range contains non-finite (NaN/Inf) value.");
			OutIssues.Add(Issue);
			++ErrorCount;
		}
		else if (Row->TemperatureRangeCelsius.X > Row->TemperatureRangeCelsius.Y)
		{
			FUDSC_ClimateValidationIssue Issue;
			Issue.RowName = RowName;
			Issue.bIsError = true;
			Issue.Message = FString::Printf(TEXT("Temperature min (%0.1f°C) > max (%0.1f°C)."),
				Row->TemperatureRangeCelsius.X, Row->TemperatureRangeCelsius.Y);
			OutIssues.Add(Issue);
			++ErrorCount;
		}

		if (!FMath::IsFinite(Row->HumidityRangePercent.X) || !FMath::IsFinite(Row->HumidityRangePercent.Y))
		{
			FUDSC_ClimateValidationIssue Issue;
			Issue.RowName = RowName;
			Issue.bIsError = true;
			Issue.Message = TEXT("Humidity range contains non-finite (NaN/Inf) value.");
			OutIssues.Add(Issue);
			++ErrorCount;
		}
		else
		{
			if (Row->HumidityRangePercent.X > Row->HumidityRangePercent.Y)
			{
				FUDSC_ClimateValidationIssue Issue;
				Issue.RowName = RowName;
				Issue.bIsError = true;
				Issue.Message = FString::Printf(TEXT("Humidity min (%0.1f%%) > max (%0.1f%%)."),
					Row->HumidityRangePercent.X, Row->HumidityRangePercent.Y);
				OutIssues.Add(Issue);
				++ErrorCount;
			}

			if (Row->HumidityRangePercent.X < 0.0f || Row->HumidityRangePercent.Y > 100.0f)
			{
				FUDSC_ClimateValidationIssue Issue;
				Issue.RowName = RowName;
				Issue.bIsError = true;
				Issue.Message = FString::Printf(TEXT("Humidity range [%0.1f, %0.1f] out of valid [0, 100] percentage bounds."),
					Row->HumidityRangePercent.X, Row->HumidityRangePercent.Y);
				OutIssues.Add(Issue);
				++ErrorCount;
			}
		}

		if (Row->WeatherWeights.IsEmpty())
		{
			FUDSC_ClimateValidationIssue Issue;
			Issue.RowName = RowName;
			Issue.bIsError = true;
			Issue.Message = TEXT("WeatherWeights map is empty.");
			OutIssues.Add(Issue);
			++ErrorCount;
		}
		else
		{
			float PositiveWeightSum = 0.0f;
			float MatchedPositiveWeightSum = 0.0f;
			for (const auto& WeightPair : Row->WeatherWeights)
			{
				if (WeightPair.Key.IsNone())
				{
					FUDSC_ClimateValidationIssue Issue;
					Issue.RowName = RowName;
					Issue.bIsError = true;
					Issue.Message = TEXT("WeatherWeights map contains 'None' preset ID.");
					OutIssues.Add(Issue);
					++ErrorCount;
				}
				if (!FMath::IsFinite(WeightPair.Value))
				{
					FUDSC_ClimateValidationIssue Issue;
					Issue.RowName = RowName;
					Issue.bIsError = true;
					Issue.Message = FString::Printf(TEXT("Weather preset '%s' contains non-finite weight."), *WeightPair.Key.ToString());
					OutIssues.Add(Issue);
					++ErrorCount;
					continue;
				}

				const float PositiveW = FMath::Max(0.0f, WeightPair.Value);
				PositiveWeightSum += PositiveW;

				if (bHasPalette && !WeightPair.Key.IsNone())
				{
					if (TargetAsset->GetPaletteIndex(WeightPair.Key) == INDEX_NONE)
					{
						FUDSC_ClimateValidationIssue Issue;
						Issue.RowName = RowName;
						Issue.bIsError = false;
						Issue.Message = FString::Printf(TEXT("Weather preset '%s' is not present in TargetAsset WeatherPalette and will be ignored during baking."), *WeightPair.Key.ToString());
						OutIssues.Add(Issue);
						++WarningCount;
					}
					else
					{
						MatchedPositiveWeightSum += PositiveW;
					}
				}
			}

			if (PositiveWeightSum <= KINDA_SMALL_NUMBER)
			{
				FUDSC_ClimateValidationIssue Issue;
				Issue.RowName = RowName;
				Issue.bIsError = true;
				Issue.Message = TEXT("All weather weights are <= 0. At least one positive weight is required.");
				OutIssues.Add(Issue);
				++ErrorCount;
			}
			else if (bHasPalette && MatchedPositiveWeightSum <= KINDA_SMALL_NUMBER)
			{
				FUDSC_ClimateValidationIssue Issue;
				Issue.RowName = RowName;
				Issue.bIsError = true;
				Issue.Message = TEXT("No positive weather weights match any preset ID in TargetAsset WeatherPalette.");
				OutIssues.Add(Issue);
				++ErrorCount;
			}
		}
	}

	if (ErrorCount > 0)
	{
		OutSummaryMessage = FString::Printf(TEXT("Validation failed with %d error(s) and %d warning(s)."), ErrorCount, WarningCount);
		return false;
	}

	OutSummaryMessage = FString::Printf(TEXT("Validation succeeded with %d warning(s)."), WarningCount);
	return true;
}

bool UUDSC_ClimateDataImporter::BakeClimateFromDataTable(
	UUDSC_ClimateProfileAsset* TargetAsset,
	UDataTable* SourceDataTable,
	FString& OutErrorMessage)
{
	OutErrorMessage.Reset();

	// 1. Validate inputs and DataTable BEFORE mutating TargetAsset (single validation path)
	TArray<FUDSC_ClimateValidationIssue> ValidationIssues;
	FString SummaryMessage;
	if (!ValidateDataTableForBaking(SourceDataTable, TargetAsset, ValidationIssues, SummaryMessage))
	{
		OutErrorMessage = SummaryMessage;
		UE_LOG(LogUDSControllerEditor, Warning, TEXT("BakeClimateFromDataTable: %s"), *OutErrorMessage);
		return false;
	}

	// 2. Stage palette and compiled entries in temporary local arrays (deterministic palette sort when auto-generating)
	TArray<FUDSC_WeatherPaletteEntry> StagedPalette = TargetAsset->WeatherPalette;
	if (StagedPalette.IsEmpty())
	{
		TSet<FName> TableWeatherIds;
		for (const auto& Pair : SourceDataTable->GetRowMap())
		{
			const FUDSC_ClimateProbabilityRow* Row = reinterpret_cast<const FUDSC_ClimateProbabilityRow*>(Pair.Value);
			if (!Row) continue;
			for (const auto& WeightPair : Row->WeatherWeights)
			{
				if (!WeightPair.Key.IsNone()) TableWeatherIds.Add(WeightPair.Key);
			}
		}
		TArray<FName> SortedIds = TableWeatherIds.Array();
		SortedIds.Sort(FNameLexicalLess());
		AppendMissingWeatherIdsToPalette(StagedPalette, SortedIds);
	}

	TArray<FUDSC_CompiledClimateDayEntry> StagedEntries;
	if (!UUDSC_WeatherProbabilityEngine::CompileDataTableToCompiledEntries(
		SourceDataTable, StagedPalette, TargetAsset->Granularity, StagedEntries, OutErrorMessage))
	{
		UE_LOG(LogUDSControllerEditor, Warning, TEXT("BakeClimateFromDataTable compilation failed: %s"), *OutErrorMessage);
		return false;
	}

	// 3. Commit atomically under an Editor undo transaction (when transactional) with paired PreEditChange / PostEditChange
#if WITH_EDITOR
	const bool bShouldTransact = TargetAsset->HasAnyFlags(RF_Transactional);
	const FScopedTransaction Transaction(NSLOCTEXT("UDSC_ClimateDataImporter", "BakeDataTable", "烘焙气候概率数据表"), bShouldTransact);
	if (bShouldTransact) TargetAsset->Modify();
	TargetAsset->PreEditChange(nullptr);
#endif
	TargetAsset->WeatherPalette = MoveTemp(StagedPalette);
	TargetAsset->CompiledEntries = MoveTemp(StagedEntries);
	TargetAsset->ProbabilityDataTable = SourceDataTable;
	TargetAsset->SourceType = EUDSC_ClimateSourceType::BakedAssetData;
#if WITH_EDITOR
	TargetAsset->PostEditChange();
#endif
	TargetAsset->MarkPackageDirty();

	UE_LOG(LogUDSControllerEditor, Log, TEXT("BakeClimateFromDataTable: Successfully baked %d compiled days into asset '%s' from DataTable '%s'."),
		TargetAsset->CompiledEntries.Num(), *TargetAsset->GetName(), *SourceDataTable->GetName());

	return true;
}

bool UUDSC_ClimateDataImporter::ExportBlankClimateTemplate(
	const FString& SaveDirectory,
	FString& OutErrorMessage)
{
	FString JsonPath;
	FString CsvPath;
	return ExportBlankClimateTemplateEx(SaveDirectory, true, JsonPath, CsvPath, OutErrorMessage);
}

bool UUDSC_ClimateDataImporter::ExportBlankClimateTemplateEx(
	const FString& SaveDirectory,
	bool bOverwrite,
	FString& OutJsonPath,
	FString& OutCsvPath,
	FString& OutErrorMessage)
{
	OutJsonPath.Reset();
	OutCsvPath.Reset();
	OutErrorMessage.Reset();

	const FString TrimmedDir = SaveDirectory.TrimStartAndEnd();
	if (TrimmedDir.IsEmpty())
	{
		OutErrorMessage = TEXT("ExportBlankClimateTemplate: SaveDirectory is empty.");
		UE_LOG(LogUDSControllerEditor, Warning, TEXT("%s"), *OutErrorMessage);
		return false;
	}

	if (!IFileManager::Get().MakeDirectory(*TrimmedDir, true))
	{
		OutErrorMessage = FString::Printf(TEXT("ExportBlankClimateTemplate: Failed to create directory: %s"), *TrimmedDir);
		UE_LOG(LogUDSControllerEditor, Warning, TEXT("%s"), *OutErrorMessage);
		return false;
	}

	const FString TargetJsonPath = FPaths::Combine(TrimmedDir, TEXT("UDSC_ClimateTemplate_SchemaV2.json"));
	const FString TargetCsvPath = FPaths::Combine(TrimmedDir, TEXT("UDSC_ClimateTemplate_DataTable.csv"));

	// Pre-flight overwrite check on BOTH targets before writing any file to prevent partial export.
	if (!bOverwrite)
	{
		if (FPaths::FileExists(TargetJsonPath))
		{
			OutErrorMessage = FString::Printf(TEXT("ExportBlankClimateTemplate: File already exists: %s"), *TargetJsonPath);
			return false;
		}
		if (FPaths::FileExists(TargetCsvPath))
		{
			OutErrorMessage = FString::Printf(TEXT("ExportBlankClimateTemplate: File already exists: %s"), *TargetCsvPath);
			return false;
		}
	}

	// Stage both files into unique temp paths first, then move into final targets.
	const FString UniqueSuffix = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString TempJsonPath = TargetJsonPath + TEXT(".") + UniqueSuffix + TEXT(".tmp");
	const FString TempCsvPath = TargetCsvPath + TEXT(".") + UniqueSuffix + TEXT(".tmp");
	ON_SCOPE_EXIT
	{
		if (FPaths::FileExists(TempJsonPath)) IFileManager::Get().Delete(*TempJsonPath, false, true, true);
		if (FPaths::FileExists(TempCsvPath)) IFileManager::Get().Delete(*TempCsvPath, false, true, true);
	};

	const FString JsonContent = GenerateBlankJsonTemplateString();
	if (!FFileHelper::SaveStringToFile(JsonContent, *TempJsonPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		OutErrorMessage = FString::Printf(TEXT("ExportBlankClimateTemplate: Failed to write temporary JSON template: %s"), *TempJsonPath);
		UE_LOG(LogUDSControllerEditor, Warning, TEXT("%s"), *OutErrorMessage);
		return false;
	}

	const FString CsvContent = GenerateBlankCsvTemplateString();
	if (!FFileHelper::SaveStringToFile(CsvContent, *TempCsvPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		OutErrorMessage = FString::Printf(TEXT("ExportBlankClimateTemplate: Failed to write temporary CSV template: %s"), *TempCsvPath);
		UE_LOG(LogUDSControllerEditor, Warning, TEXT("%s"), *OutErrorMessage);
		return false;
	}

	if (!IFileManager::Get().Move(*TargetJsonPath, *TempJsonPath, /*bReplace*/ true, /*bEvenIfReadOnly*/ true))
	{
		OutErrorMessage = FString::Printf(TEXT("ExportBlankClimateTemplate: Failed to finalize JSON template: %s"), *TargetJsonPath);
		UE_LOG(LogUDSControllerEditor, Warning, TEXT("%s"), *OutErrorMessage);
		return false;
	}

	if (!IFileManager::Get().Move(*TargetCsvPath, *TempCsvPath, /*bReplace*/ true, /*bEvenIfReadOnly*/ true))
	{
		OutErrorMessage = FString::Printf(TEXT("ExportBlankClimateTemplate: Failed to finalize CSV template: %s"), *TargetCsvPath);
		UE_LOG(LogUDSControllerEditor, Warning, TEXT("%s"), *OutErrorMessage);
		return false;
	}

	OutJsonPath = TargetJsonPath;
	OutCsvPath = TargetCsvPath;
	UE_LOG(LogUDSControllerEditor, Log, TEXT("ExportBlankClimateTemplate: Successfully exported templates to: %s"), *TrimmedDir);
	return true;
}

FString UUDSC_ClimateDataImporter::GenerateBlankJsonTemplateString()
{
	return TEXT(R"json({
  "_comment": "UDSController Climate Data Profile — Schema Version 2 Template",
  "_instructions": "Configure region_name, location, granularity (Hourly=24 slots, Period=4 slots, Daily=1 slot), weather_ids palette, and daily entries.",
  "schema_version": 2,
  "region_name": "Temperate_Valley",
  "documentation": {
    "granularity_modes": [
      "Hourly (24 slots / day: 0~23)",
      "Period (4 slots / day: 0=Dawn, 1=Morning, 2=Afternoon, 3=Night)",
      "Daily (1 slot / day: 0)"
    ],
    "slot_weight_format": "Each slot array must have exactly the same number of floats as weather_ids. Values are normalized automatically."
  },
  "location": {
    "latitude": 48.8566,
    "longitude": 2.3522,
    "time_zone": 1.0,
    "use_dst": true
  },
  "granularity": "Period",
  "sample_years": 30,
  "weather_ids": [
    "Clear_Skies",
    "Partly_Cloudy",
    "Cloudy",
    "Foggy",
    "Rain_Light",
    "Rain_Heavy",
    "Snow",
    "Storm"
  ],
  "entries": [
    {
      "m": 1,
      "d": 1,
      "temp_min": 1.5,
      "temp_max": 7.2,
      "humidity_min": 70.0,
      "humidity_max": 92.0,
      "sample_years": 30,
      "slots": [
        [0.25, 0.25, 0.20, 0.15, 0.10, 0.05, 0.00, 0.00],
        [0.30, 0.30, 0.20, 0.10, 0.05, 0.05, 0.00, 0.00],
        [0.35, 0.25, 0.20, 0.05, 0.10, 0.05, 0.00, 0.00],
        [0.20, 0.20, 0.25, 0.15, 0.10, 0.10, 0.00, 0.00]
      ]
    },
    {
      "m": 7,
      "d": 15,
      "temp_min": 18.0,
      "temp_max": 32.5,
      "humidity_min": 40.0,
      "humidity_max": 65.0,
      "sample_years": 30,
      "slots": [
        [0.60, 0.25, 0.10, 0.00, 0.05, 0.00, 0.00, 0.00],
        [0.70, 0.20, 0.05, 0.00, 0.05, 0.00, 0.00, 0.00],
        [0.55, 0.25, 0.10, 0.00, 0.05, 0.05, 0.00, 0.00],
        [0.50, 0.30, 0.15, 0.00, 0.05, 0.00, 0.00, 0.00]
      ]
    }
  ]
})json");
}

FString UUDSC_ClimateDataImporter::GenerateBlankCsvTemplateString()
{
	UDataTable* TempTable = NewObject<UDataTable>(GetTransientPackage(), NAME_None, RF_Transient);
	TempTable->RowStruct = FUDSC_ClimateProbabilityRow::StaticStruct();

	// Row 1: Global Default (Tier 6: Month=0, Day=0, TimeSlot=-1)
	FUDSC_ClimateProbabilityRow RowGlobal;
	RowGlobal.Month = 0;
	RowGlobal.Day = 0;
	RowGlobal.TimeSlot = -1;
	RowGlobal.TemperatureRangeCelsius = FVector2D(10.0f, 22.0f);
	RowGlobal.HumidityRangePercent = FVector2D(50.0f, 75.0f);
	RowGlobal.WeatherWeights.Add(FName(TEXT("Clear_Skies")), 50.0f);
	RowGlobal.WeatherWeights.Add(FName(TEXT("Partly_Cloudy")), 30.0f);
	RowGlobal.WeatherWeights.Add(FName(TEXT("Rain_Light")), 20.0f);
	TempTable->AddRow(FName(TEXT("GlobalDefault")), RowGlobal);

	// Row 2: Seasonal / Month Wildcard (Tier 4: Month=7, Day=0, TimeSlot=-1)
	FUDSC_ClimateProbabilityRow RowSummer;
	RowSummer.Month = 7;
	RowSummer.Day = 0;
	RowSummer.TimeSlot = -1;
	RowSummer.TemperatureRangeCelsius = FVector2D(18.0f, 32.0f);
	RowSummer.HumidityRangePercent = FVector2D(35.0f, 60.0f);
	RowSummer.WeatherWeights.Add(FName(TEXT("Clear_Skies")), 70.0f);
	RowSummer.WeatherWeights.Add(FName(TEXT("Partly_Cloudy")), 20.0f);
	RowSummer.WeatherWeights.Add(FName(TEXT("Rain_Light")), 10.0f);
	TempTable->AddRow(FName(TEXT("JulyGeneral")), RowSummer);

	// Row 3: Specific Day (Tier 2: Month=1, Day=15, TimeSlot=-1)
	FUDSC_ClimateProbabilityRow RowWinterDay;
	RowWinterDay.Month = 1;
	RowWinterDay.Day = 15;
	RowWinterDay.TimeSlot = -1;
	RowWinterDay.TemperatureRangeCelsius = FVector2D(-2.0f, 5.0f);
	RowWinterDay.HumidityRangePercent = FVector2D(70.0f, 95.0f);
	RowWinterDay.WeatherWeights.Add(FName(TEXT("Overcast")), 40.0f);
	RowWinterDay.WeatherWeights.Add(FName(TEXT("Snow")), 50.0f);
	RowWinterDay.WeatherWeights.Add(FName(TEXT("Rain_Light")), 10.0f);
	TempTable->AddRow(FName(TEXT("Jan15ColdFront")), RowWinterDay);

	// Row 4: Exact Slot (Tier 1: Month=7, Day=15, TimeSlot=14)
	FUDSC_ClimateProbabilityRow RowStormSlot;
	RowStormSlot.Month = 7;
	RowStormSlot.Day = 15;
	RowStormSlot.TimeSlot = 14;
	RowStormSlot.TemperatureRangeCelsius = FVector2D(24.0f, 34.0f);
	RowStormSlot.HumidityRangePercent = FVector2D(60.0f, 90.0f);
	RowStormSlot.WeatherWeights.Add(FName(TEXT("Rain_Thunderstorm")), 60.0f);
	RowStormSlot.WeatherWeights.Add(FName(TEXT("Rain")), 30.0f);
	RowStormSlot.WeatherWeights.Add(FName(TEXT("Cloudy")), 10.0f);
	TempTable->AddRow(FName(TEXT("July15AfternoonThunder")), RowStormSlot);

	const FString Result = TempTable->GetTableAsCSV();
	TempTable->MarkAsGarbage();
	return Result;
}
