// Copyright @Cooker Dev

#include "Components/UDSC_TimeWeatherComponent.h"
#include "Actors/UDSC_BedActor.h"
#include "Data/UDSC_CalendarConfigAsset.h"
#include "Data/UDSC_ClimateProfileAsset.h"
#include "Data/UDSC_SkyWeatherProfile.h"
#include "Settings/UDSC_DeveloperSettings.h"
#include "Solvers/UDSC_WeatherProbabilityEngine.h"
#include "Net/UnrealNetwork.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Controller.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PawnMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"

namespace
{
	FUDSC_CalendarDate ComputeEffectiveDateForTimeOfDay(const FUDSC_CalendarDate& BaseDate, float TimeOfDay)
	{
		FUDSC_CalendarDate EffectiveDate = BaseDate;
		if (TimeOfDay >= 2400.0f && EffectiveDate.IsValid())
		{
			const int32 DaysInMonth = FDateTime::DaysInMonth(EffectiveDate.Year, EffectiveDate.Month);
			EffectiveDate.Day += 1;
			if (EffectiveDate.Day > DaysInMonth)
			{
				EffectiveDate.Day = 1;
				EffectiveDate.Month += 1;
				if (EffectiveDate.Month > 12)
				{
					EffectiveDate.Month = 1;
					EffectiveDate.Year += 1;
				}
			}
		}
		return EffectiveDate;
	}

	bool InvokeSingleBoolParamFunc(UObject* Target, const TCHAR* FuncName, bool bValue)
	{
		if (!IsValid(Target)) return false;
		UFunction* Func = Target->FindFunction(FuncName);
		if (!Func) return false;

		FStructOnScope ParmsScope(Func);
		uint8* ParmsMem = ParmsScope.GetStructMemory();
		if (!ParmsMem) return false;

		bool bWrote = false;
		for (TFieldIterator<FProperty> PropIt(Func); PropIt && (PropIt->PropertyFlags & CPF_Parm); ++PropIt)
		{
			if (PropIt->PropertyFlags & CPF_ReturnParm) continue;
			if (FBoolProperty* BoolProp = CastField<FBoolProperty>(*PropIt))
			{
				BoolProp->SetPropertyValue_InContainer(ParmsMem, bValue);
				bWrote = true;
				break;
			}
		}

		if (bWrote) Target->ProcessEvent(Func, ParmsMem);
		return bWrote;
	}

	bool InvokeSingleObjectParamFunc(UObject* Target, const TCHAR* FuncName, UObject* ObjValue)
	{
		if (!IsValid(Target)) return false;
		UFunction* Func = Target->FindFunction(FuncName);
		if (!Func) return false;

		FStructOnScope ParmsScope(Func);
		uint8* ParmsMem = ParmsScope.GetStructMemory();
		if (!ParmsMem) return false;

		bool bWrote = false;
		for (TFieldIterator<FProperty> PropIt(Func); PropIt && (PropIt->PropertyFlags & CPF_Parm); ++PropIt)
		{
			if (PropIt->PropertyFlags & CPF_ReturnParm) continue;
			if (FObjectPropertyBase* ObjProp = CastField<FObjectPropertyBase>(*PropIt))
			{
				if (!ObjValue || (ObjProp->PropertyClass && ObjValue->IsA(ObjProp->PropertyClass)))
				{
					ObjProp->SetObjectPropertyValue_InContainer(ParmsMem, ObjValue);
					bWrote = true;
					break;
				}
			}
		}

		if (bWrote) Target->ProcessEvent(Func, ParmsMem);
		return bWrote;
	}

	bool InvokeBoolReturnFunc(const UObject* Target, const TCHAR* FuncName, bool& bOutResult)
	{
		if (!IsValid(Target)) return false;
		UFunction* Func = Target->FindFunction(FuncName);
		if (!Func) return false;

		FStructOnScope ParmsScope(Func);
		uint8* ParmsMem = ParmsScope.GetStructMemory();
		if (!ParmsMem) return false;

		const_cast<UObject*>(Target)->ProcessEvent(Func, ParmsMem);
		for (TFieldIterator<FProperty> PropIt(Func); PropIt && (PropIt->PropertyFlags & CPF_Parm); ++PropIt)
		{
			if (PropIt->PropertyFlags & CPF_ReturnParm)
			{
				if (FBoolProperty* BoolProp = CastField<FBoolProperty>(*PropIt))
				{
					bOutResult = BoolProp->GetPropertyValue_InContainer(ParmsMem);
					return true;
				}
			}
		}
		return false;
	}

	UObject* InvokeObjectReturnFunc(UObject* Target, const TCHAR* FuncName)
	{
		if (!IsValid(Target)) return nullptr;
		UFunction* Func = Target->FindFunction(FuncName);
		if (!Func) return nullptr;

		FStructOnScope ParmsScope(Func);
		uint8* ParmsMem = ParmsScope.GetStructMemory();
		if (!ParmsMem) return nullptr;

		Target->ProcessEvent(Func, ParmsMem);
		for (TFieldIterator<FProperty> PropIt(Func); PropIt && (PropIt->PropertyFlags & CPF_Parm); ++PropIt)
		{
			if (PropIt->PropertyFlags & CPF_ReturnParm)
			{
				if (FObjectPropertyBase* ObjProp = CastField<FObjectPropertyBase>(*PropIt)) return ObjProp->GetObjectPropertyValue_InContainer(ParmsMem);
			}
		}
		return nullptr;
	}
}

UUDSC_TimeWeatherComponent::UUDSC_TimeWeatherComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
	SetIsReplicatedByDefault(true);

	State.CurrentDate.Year = 2026;
	State.CurrentDate.Month = 1;
	State.CurrentDate.Day = 1;
	State.CurrentDate.MonthSequenceIndex = 0;
	State.CurrentDate.EventId = NAME_None;
	State.CurrentDate.bFixedEvent = false;

	State.TimeOfDay = 800.0f;
	State.CurrentTimeOfDay = 800.0f;
	State.ClockStartTime = 800.0f;
	State.StartTimeOfDay = 800.0f;
	State.ClockStopTime = 2400.0f;
	State.StopTimeOfDay = 2400.0f;
	State.FullDayRealSeconds = 240.0f;
	State.TimeSpeed = 1.0f;
	State.ClockUpdateGameMinutes = 10.0f;
	State.bClockPaused = false;
	State.bIsPaused = false;
	State.bClockStopReached = false;
	State.bClockAdvancementEnabled = bClockAdvancementEnabled;
	State.TimeJumpSerial = 0;

	State.WeatherPresetId = FName(TEXT("Clear_Skies"));
	State.WeatherFamily = EUDSC_WeatherFamily::Clear;
	State.WeatherTransitionSeconds = 20.0f;
	State.WeatherConsecutiveSlots = 0;
	State.WeatherPresetConsecutiveSlots = 0;
	State.bCountsAsRain = false;
	State.CurrentTemperatureCelsius = 15.0f;
	State.CurrentHumidityPercent = 60.0f;
	State.bVisualsActive = true;

	SyncDateFields();
	State.DayOfWeek = CalculateDayOfWeek(State.Year, State.Month, State.Day);
}

void UUDSC_TimeWeatherComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UUDSC_TimeWeatherComponent, State);
	DOREPLIFETIME(UUDSC_TimeWeatherComponent, CalendarConfig);
	DOREPLIFETIME(UUDSC_TimeWeatherComponent, ClimateProfile);
	DOREPLIFETIME(UUDSC_TimeWeatherComponent, VisualProfile);
	DOREPLIFETIME(UUDSC_TimeWeatherComponent, bSleepBlockedByExternalRule);
}

bool UUDSC_TimeWeatherComponent::HasAuthority() const
{
	const AActor* Owner = GetOwner();
	return Owner ? Owner->HasAuthority() : false;
}

void UUDSC_TimeWeatherComponent::OnRegister()
{
	Super::OnRegister();
	if (UUDSC_ControlSubsystem* Sub = UUDSC_ControlSubsystem::Get(this))
	{
		Sub->RegisterTimeWeatherComponent(this);
	}
}

void UUDSC_TimeWeatherComponent::OnUnregister()
{
	if (UUDSC_ControlSubsystem* Sub = UUDSC_ControlSubsystem::Get(this))
	{
		Sub->UnregisterTimeWeatherComponent(this);
	}
	Super::OnUnregister();
}

void UUDSC_TimeWeatherComponent::BeginPlay()
{
	Super::BeginPlay();
	if (HasAuthority())
	{
		State.bClockAdvancementEnabled = bClockAdvancementEnabled;
		if (UUDSC_ControlSubsystem* Sub = UUDSC_ControlSubsystem::Get(this))
		{
			if (ClimateProfile) Sub->ApplySolarSimulationSettings(ClimateProfile->Geography);
			if (VisualProfile) Sub->ApplySkyWeatherProfile(VisualProfile);
		}
		SynchronizeVisualsToControlSubsystem(true, false);
	}
	else
	{
		bClockAdvancementEnabled = State.bClockAdvancementEnabled;
		OnRep_ConfigAssets();
	}
}

void UUDSC_TimeWeatherComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (UUDSC_ControlSubsystem* Sub = UUDSC_ControlSubsystem::Get(this))
	{
		AActor* SkyActor = Sub->GetSkyActor();
		if (SkyActor && SkyActor->HasActorBegunPlay() && (!bPostBeginPlaySkySynced || LastPostBeginPlaySkyActor.Get() != SkyActor))
		{
			bPostBeginPlaySkySynced = true;
			LastPostBeginPlaySkyActor = SkyActor;
			if (ClimateProfile) Sub->ApplySolarSimulationSettings(ClimateProfile->Geography);
			if (VisualProfile) Sub->ApplySkyWeatherProfile(VisualProfile);
			const bool bAllowClientDriftTolerance = !HasAuthority() && bHasSyncedInitialClientTime;
			SynchronizeVisualsToControlSubsystem(true, bAllowClientDriftTolerance);
			if (!HasAuthority() && bHasReceivedInitialState) bHasSyncedInitialClientTime = true;
		}

		// Replay deferred client weather once UDW finishes streaming/spawning.
		if (!HasAuthority() && (bHasPendingClientWeatherSync || (!bHasAppliedClientWeather && ClimateProfile && !State.WeatherPresetId.IsNone())))
		{
			if (Sub->GetWeatherActor())
			{
				const float TransitionSec = bHasAppliedClientWeather ? PendingClientWeatherTransitionSeconds : 0.0f;
				TryApplyClientWeatherToControlSubsystem(TransitionSec);
			}
		}
	}

	if (!HasAuthority() || State.bClockPaused || !bClockAdvancementEnabled || !State.bClockAdvancementEnabled || State.TimeSpeed <= 0.0f) return;
	AdvanceClock(DeltaTime * State.TimeSpeed);
}

// ================================================================================================
// 1. Configuration & Calendar Initialization (Authority Only)
// ================================================================================================

void UUDSC_TimeWeatherComponent::ServerConfigureCalendarAndClimate(
	UUDSC_CalendarConfigAsset* InCalendarConfig,
	UUDSC_ClimateProfileAsset* InClimateProfile,
	UUDSC_SkyWeatherProfile* InVisualProfile)
{
	if (!HasAuthority()) return;

	ServerSetCalendarConfig(InCalendarConfig, true);
	ServerSetClimateProfile(InClimateProfile);
	if (InVisualProfile) ServerSetVisualProfile(InVisualProfile);
}

void UUDSC_TimeWeatherComponent::ServerSetCalendarConfig(UUDSC_CalendarConfigAsset* InConfig, bool bRebuildScheduleNow)
{
	if (!HasAuthority()) return;

	CalendarConfig = InConfig;
	if (bRebuildScheduleNow && State.CurrentDate.IsValid())
	{
		const TArray<FUDSC_CalendarDate> Schedule = GetMonthSchedule(State.CurrentDate.Year, State.CurrentDate.Month);
		State.MonthDayCount = Schedule.Num();
		OnTimeStateChanged.Broadcast(State);
		OnTimeStateChangedNative.Broadcast(State);
	}
}

void UUDSC_TimeWeatherComponent::ServerSetClimateProfile(UUDSC_ClimateProfileAsset* InProfile)
{
	if (!HasAuthority()) return;
	ClimateProfile = InProfile;
	if (ClimateProfile)
	{
		if (UUDSC_ControlSubsystem* Sub = UUDSC_ControlSubsystem::Get(this))
		{
			Sub->ApplySolarSimulationSettings(ClimateProfile->Geography);
		}
	}
}

void UUDSC_TimeWeatherComponent::ServerSetVisualProfile(UUDSC_SkyWeatherProfile* InProfile)
{
	if (!HasAuthority()) return;

	VisualProfile = InProfile;
	if (UUDSC_ControlSubsystem* Sub = UUDSC_ControlSubsystem::Get(this))
	{
		Sub->ApplySkyWeatherProfile(InProfile);
	}
}

void UUDSC_TimeWeatherComponent::ApplyClientFallbackConfigAssets(
	UUDSC_CalendarConfigAsset* InCalendarConfig,
	UUDSC_ClimateProfileAsset* InClimateProfile,
	UUDSC_SkyWeatherProfile* InVisualProfile)
{
	if (HasAuthority()) return;

	ClientFallbackCalendarConfig = InCalendarConfig;
	ClientFallbackClimateProfile = InClimateProfile;
	ClientFallbackVisualProfile = InVisualProfile;

	if (!CalendarConfig && ClientFallbackCalendarConfig) CalendarConfig = ClientFallbackCalendarConfig;
	if (!ClimateProfile && ClientFallbackClimateProfile) ClimateProfile = ClientFallbackClimateProfile;
	if (!VisualProfile && ClientFallbackVisualProfile) VisualProfile = ClientFallbackVisualProfile;

	if (CalendarConfig && State.CurrentDate.IsValid())
	{
		State.MonthDayCount = GetMonthSchedule(State.CurrentDate.Year, State.CurrentDate.Month).Num();
	}

	if (UUDSC_ControlSubsystem* Sub = UUDSC_ControlSubsystem::Get(this))
	{
		if (ClimateProfile) Sub->ApplySolarSimulationSettings(ClimateProfile->Geography);
		if (VisualProfile) Sub->ApplySkyWeatherProfile(VisualProfile);
		if (ClimateProfile && !State.WeatherPresetId.IsNone())
		{
			TryApplyClientWeatherToControlSubsystem(0.0f);
		}
	}

	if (bHasReceivedInitialState)
	{
		SynchronizeVisualsToControlSubsystem(!bHasSyncedInitialClientTime, false);
		if (UUDSC_ControlSubsystem* Sub = UUDSC_ControlSubsystem::Get(this); Sub && Sub->GetSkyActor())
		{
			bHasSyncedInitialClientTime = true;
		}
	}

	OnTimeStateChanged.Broadcast(State);
	OnTimeStateChangedNative.Broadcast(State);
}

void UUDSC_TimeWeatherComponent::NotifyWeatherActorChanged()
{
	if (HasAuthority()) return;
	if (bHasPendingClientWeatherSync || (!bHasAppliedClientWeather && ClimateProfile && !State.WeatherPresetId.IsNone()))
	{
		const float TransitionSec = bHasAppliedClientWeather ? PendingClientWeatherTransitionSeconds : 0.0f;
		TryApplyClientWeatherToControlSubsystem(TransitionSec);
	}
}

bool UUDSC_TimeWeatherComponent::ServerInitializeCalendar(int32 StartYear, int32 StartMonth)
{
	if (!HasAuthority()) return false;
	if (StartMonth < 1 || StartMonth > 12) return false;

	StartYear = FMath::Max(1, StartYear);
	const TArray<FUDSC_CalendarDate> Schedule = GetMonthSchedule(StartYear, StartMonth);
	if (!Schedule.IsEmpty())
	{
		State.CurrentDate = Schedule[0];
		State.MonthDayCount = Schedule.Num();
	}
	else
	{
		State.CurrentDate.Year = StartYear;
		State.CurrentDate.Month = StartMonth;
		State.CurrentDate.Day = 1;
		State.CurrentDate.MonthSequenceIndex = 0;
		State.CurrentDate.EventId = NAME_None;
		State.CurrentDate.bFixedEvent = false;
		State.MonthDayCount = FDateTime::DaysInMonth(StartYear, StartMonth);
	}

	SyncDateFields();
	State.CompletedDaysInMonth = 0;
	State.TotalDaysAdvanced = 0;
	State.DayOfWeek = CalculateDayOfWeek(State.Year, State.Month, State.Day);

	SetTimeOfDayInternal(State.ClockStartTime);
	State.bClockStopReached = false;
	++State.TimeJumpSerial;
	ClockUpdateAccumulatorSeconds = 0.0f;
	LastBroadcastHour = TimeOfDayToHour(State.TimeOfDay);

	RollWeatherForCurrentDateAndSlot(true);
	SynchronizeVisualsToControlSubsystem(true, false);
	OnTimeStateChanged.Broadcast(State);
	OnTimeStateChangedNative.Broadcast(State);
	return true;
}

bool UUDSC_TimeWeatherComponent::ServerAdvanceToNextDay()
{
	if (!HasAuthority()) return false;

	FUDSC_CalendarDate NextDate;
	bool bFoundNext = false;
	if (CalendarConfig)
	{
		bFoundNext = CalendarConfig->GetNextDate(State.CurrentDate, NextDate);
	}

	if (!bFoundNext)
	{
		// Default natural Gregorian advancement
		NextDate = State.CurrentDate;
		NextDate.Day += 1;
		const int32 DaysInMonth = FDateTime::DaysInMonth(NextDate.Year, NextDate.Month);
		if (NextDate.Day > DaysInMonth)
		{
			NextDate.Day = 1;
			NextDate.Month += 1;
			if (NextDate.Month > 12)
			{
				NextDate.Month = 1;
				NextDate.Year += 1;
			}
		}
		NextDate.MonthSequenceIndex = 0;
		NextDate.EventId = NAME_None;
		NextDate.bFixedEvent = false;
	}

	if (NextDate.Month != State.CurrentDate.Month || NextDate.Year != State.CurrentDate.Year)
	{
		State.CompletedDaysInMonth = 0;
		State.MonthDayCount = GetMonthSchedule(NextDate.Year, NextDate.Month).Num();
	}
	else
	{
		State.CompletedDaysInMonth = FMath::Clamp(State.CompletedDaysInMonth + 1, 0, State.MonthDayCount);
	}

	State.CurrentDate = NextDate;
	SyncDateFields();
	State.TotalDaysAdvanced += 1;
	State.DayOfWeek = CalculateDayOfWeek(State.Year, State.Month, State.Day);

	SetTimeOfDayInternal(State.ClockStartTime);
	State.bClockStopReached = false;
	++State.TimeJumpSerial;
	ClockUpdateAccumulatorSeconds = 0.0f;
	LastBroadcastHour = TimeOfDayToHour(State.TimeOfDay);

	RollWeatherForCurrentDateAndSlot(false);

	const bool bIsRainy = State.bCountsAsRain;
	const FName SeasonId = GetSeasonIdForMonth(State.CurrentDate.Month);

	SynchronizeVisualsToControlSubsystem(true, false);
	OnTimeStateChanged.Broadcast(State);
	OnTimeStateChangedNative.Broadcast(State);
	OnDayAdvanced.Broadcast(1, SeasonId, bIsRainy);
	OnDayAdvancedNative.Broadcast(1, SeasonId, bIsRainy);
	if (UUDSC_ControlSubsystem* Sub = UUDSC_ControlSubsystem::Get(this))
	{
		Sub->BroadcastDayAdvanced(1, SeasonId, bIsRainy);
	}
	return true;
}

// ================================================================================================
// 1b. Sleep & Bed Coordination (Authority Only)
// ================================================================================================

bool UUDSC_TimeWeatherComponent::ServerSetPlayerWantsToSleep(APlayerController* PlayerController, bool bWantsToSleep)
{
	if (!HasAuthority() || !PlayerController) return false;

	APlayerState* PS = PlayerController->PlayerState;
	if (!PS) return false;

	if (!bWantsToSleep)
	{
		SleepingPlayerStates.Remove(PS);
		BoundBedsByPlayer.Remove(PS);
		BoundWakeTransformsByPlayer.Remove(PS);
		PreSleepStandingTransformsByPlayer.Remove(PS);
		SetPlayerStateSleepFlag(PS, false, nullptr);
		SetControllerSleepModeActive(PlayerController, false);
		return true;
	}

	if (IsSleepBlocked()) return false;

	SleepingPlayerStates.Add(PS);
	if (const APawn* StandingPawn = PlayerController->GetPawn())
	{
		PreSleepStandingTransformsByPlayer.Add(PS, StandingPawn->GetActorTransform());
	}
	AUDSC_BedActor* BoundBed = BoundBedsByPlayer.FindRef(PS).Get();
	SetPlayerStateSleepFlag(PS, true, BoundBed);

	if (AreAllActivePlayersWaitingForSleep()) return ServerSleepAndAdvanceToNextDay(true, false);

	SetControllerSleepModeActive(PlayerController, true);
	return true;
}

bool UUDSC_TimeWeatherComponent::ServerSetPlayerWantsToSleepAtBed(
	APlayerController* PlayerController,
	bool bWantsToSleep,
	const FGuid& BedPlacedObjectId,
	AUDSC_BedActor* ExplicitBedActor)
{
	if (!HasAuthority() || !PlayerController) return false;

	if (!bWantsToSleep) return ServerSetPlayerWantsToSleep(PlayerController, false);

	if (IsSleepBlocked()) return false;

	AUDSC_BedActor* ResolvedBed = ResolveBedForSleepRequest(PlayerController, BedPlacedObjectId, ExplicitBedActor);
	if (!ResolvedBed) return false;

	if (APlayerState* PS = PlayerController->PlayerState)
	{
		BoundBedsByPlayer.Add(PS, ResolvedBed);
		BoundWakeTransformsByPlayer.Remove(PS);
	}

	return ServerSetPlayerWantsToSleep(PlayerController, true);
}

bool UUDSC_TimeWeatherComponent::ServerSetPlayerWantsToSleepByPlacedId(
	APlayerController* PlayerController,
	bool bWantsToSleep,
	const FGuid& BedPlacedObjectId,
	const FTransform& WakeTransform)
{
	if (!HasAuthority() || !PlayerController) return false;

	if (!bWantsToSleep) return ServerSetPlayerWantsToSleep(PlayerController, false);

	if (IsSleepBlocked() || !BedPlacedObjectId.IsValid()) return false;
	if (WakeTransform.ContainsNaN() || !WakeTransform.IsValid()) return false;

	AUDSC_BedActor* ResolvedBed = ResolveBedForSleepRequest(PlayerController, BedPlacedObjectId, nullptr);
	if (APlayerState* PS = PlayerController->PlayerState)
	{
		if (ResolvedBed)
		{
			BoundBedsByPlayer.Add(PS, ResolvedBed);
			BoundWakeTransformsByPlayer.Remove(PS);
		}
		else
		{
			const APawn* Pawn = PlayerController->GetPawn();
			if (!Pawn) return false;
			if (BedInteractionBindingMaxDistance > 0.0f)
			{
				const float MaxDistSq = FMath::Square(BedInteractionBindingMaxDistance + 200.0f);
				if (FVector::DistSquared(Pawn->GetActorLocation(), WakeTransform.GetLocation()) > MaxDistSq) return false;
			}
			BoundBedsByPlayer.Remove(PS);
			BoundWakeTransformsByPlayer.Add(PS, WakeTransform);
		}
	}

	return ServerSetPlayerWantsToSleep(PlayerController, true);
}

bool UUDSC_TimeWeatherComponent::ServerSleepAndAdvanceToNextDay(bool bRestoreSleepingPlayers, bool bPenalizeAwakePlayers)
{
	if (!HasAuthority() || IsSleepBlocked()) return false;

	if (!ServerAdvanceToNextDay()) return false;

	OnSleepCycleResolvedNative.Broadcast(true, bRestoreSleepingPlayers, bPenalizeAwakePlayers);
	WakePlayersAtSleepLocations();
	return true;
}

bool UUDSC_TimeWeatherComponent::ServerPassOutAndAdvanceToNextDay()
{
	if (!HasAuthority()) return false;

	if (!ServerAdvanceToNextDay()) return false;

	OnSleepCycleResolvedNative.Broadcast(false, true, true);
	WakePlayersAtSleepLocations();
	return true;
}

void UUDSC_TimeWeatherComponent::ServerHandlePlayerLogout(AController* ExitingController)
{
	if (!HasAuthority() || !ExitingController) return;

	APlayerState* ExitingPS = ExitingController->PlayerState;
	if (ExitingPS)
	{
		SleepingPlayerStates.Remove(ExitingPS);
		BoundBedsByPlayer.Remove(ExitingPS);
		BoundWakeTransformsByPlayer.Remove(ExitingPS);
		PreSleepStandingTransformsByPlayer.Remove(ExitingPS);
	}

	// Explicitly exclude ExitingPS because GameMode::Logout calls this before Super::Logout removes it from GameState->PlayerArray.
	if (!IsSleepBlocked() && GetPlayersWaitingForSleepCount(ExitingPS) > 0 && AreAllActivePlayersWaitingForSleep(ExitingPS))
	{
		ServerSleepAndAdvanceToNextDay(true, false);
	}
}

bool UUDSC_TimeWeatherComponent::IsEligiblePlayerForSleep(const APlayerState* PlayerState) const
{
	if (!IsValid(PlayerState) || PlayerState->IsActorBeingDestroyed() || PlayerState->IsOnlyASpectator()) return false;
	if (OnShouldExcludePlayerFromSleepNative.IsBound() && OnShouldExcludePlayerFromSleepNative.Execute(PlayerState)) return false;
	return true;
}

int32 UUDSC_TimeWeatherComponent::GetActivePlayerCount(const APlayerState* ExcludedPlayerState) const
{
	UWorld* World = GetWorld();
	AGameStateBase* GS = World ? World->GetGameState() : nullptr;
	if (!GS) return 0;

	int32 Count = 0;
	for (APlayerState* PS : GS->PlayerArray)
	{
		if (PS == ExcludedPlayerState) continue;
		if (IsEligiblePlayerForSleep(PS)) ++Count;
	}
	return Count;
}

int32 UUDSC_TimeWeatherComponent::GetPlayersWaitingForSleepCount(const APlayerState* ExcludedPlayerState) const
{
	UWorld* World = GetWorld();
	AGameStateBase* GS = World ? World->GetGameState() : nullptr;
	if (!GS) return 0;

	int32 Count = 0;
	for (APlayerState* PS : GS->PlayerArray)
	{
		if (PS == ExcludedPlayerState) continue;
		if (IsEligiblePlayerForSleep(PS) && IsPlayerWaitingForSleep(PS))
		{
			++Count;
		}
	}
	return Count;
}

bool UUDSC_TimeWeatherComponent::AreAllActivePlayersWaitingForSleep(const APlayerState* ExcludedPlayerState) const
{
	const int32 ActiveCount = GetActivePlayerCount(ExcludedPlayerState);
	if (ActiveCount <= 0) return false;
	return GetPlayersWaitingForSleepCount(ExcludedPlayerState) >= ActiveCount;
}

bool UUDSC_TimeWeatherComponent::IsPlayerWaitingForSleep(const APlayerState* PlayerState) const
{
	if (!IsValid(PlayerState)) return false;
	if (SleepingPlayerStates.Contains(PlayerState)) return true;

	bool bWantsToSleep = false;
	if (InvokeBoolReturnFunc(PlayerState, TEXT("IsWantsToSleep"), bWantsToSleep)) return bWantsToSleep;
	return false;
}

AUDSC_BedActor* UUDSC_TimeWeatherComponent::ResolveBedForSleepRequest(
	APlayerController* PlayerController,
	const FGuid& BedPlacedObjectId,
	AUDSC_BedActor* ExplicitBedActor) const
{
	UWorld* World = GetWorld();
	const APawn* Pawn = PlayerController ? PlayerController->GetPawn() : nullptr;
	if (!World || !Pawn) return nullptr;

	const FVector PawnLoc = Pawn->GetActorLocation();
	const float MaxDistSq = BedInteractionBindingMaxDistance > 0.0f
		? FMath::Square(BedInteractionBindingMaxDistance)
		: TNumericLimits<float>::Max();

	if (IsValid(ExplicitBedActor))
	{
		const float DistSq = FVector::DistSquared(PawnLoc, ExplicitBedActor->GetActorLocation());
		if (DistSq <= MaxDistSq)
		{
			if (!BedPlacedObjectId.IsValid() || ExplicitBedActor->GetPlacedObjectId() == BedPlacedObjectId) return ExplicitBedActor;
		}
	}

	AUDSC_BedActor* BestBed = nullptr;
	float BestDistSq = TNumericLimits<float>::Max();
	for (TActorIterator<AUDSC_BedActor> It(World); It; ++It)
	{
		AUDSC_BedActor* Bed = *It;
		if (!IsValid(Bed)) continue;

		const float DistSq = FVector::DistSquared(PawnLoc, Bed->GetActorLocation());
		if (DistSq > MaxDistSq) continue;

		if (BedPlacedObjectId.IsValid())
		{
			if (Bed->GetPlacedObjectId() == BedPlacedObjectId) return Bed;
			continue;
		}

		if (DistSq < BestDistSq)
		{
			BestBed = Bed;
			BestDistSq = DistSq;
		}
	}
	return BestBed;
}

void UUDSC_TimeWeatherComponent::WakePlayersAtSleepLocations()
{
	UWorld* World = GetWorld();
	if (!World) return;

	TSet<AUDSC_BedActor*> ClaimedBeds;
	for (const TPair<TWeakObjectPtr<APlayerState>, TWeakObjectPtr<AUDSC_BedActor>>& Pair : BoundBedsByPlayer)
	{
		if (Pair.Key.IsValid() && Pair.Value.IsValid())
		{
			ClaimedBeds.Add(Pair.Value.Get());
		}
	}

	AUDSC_BedActor* UnclaimedFallbackBed = nullptr;
	AUDSC_BedActor* FirstValidBed = nullptr;
	for (TActorIterator<AUDSC_BedActor> BedIt(World); BedIt; ++BedIt)
	{
		AUDSC_BedActor* Candidate = *BedIt;
		if (!IsValid(Candidate)) continue;
		if (!FirstValidBed) FirstValidBed = Candidate;
		if (!ClaimedBeds.Contains(Candidate))
		{
			UnclaimedFallbackBed = Candidate;
			break;
		}
	}

	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		APlayerController* PC = It->Get();
		if (!PC) continue;

		APawn* Pawn = PC->GetPawn();
		if (!Pawn) continue;

		APlayerState* PS = PC->PlayerState;
		const bool bPlayerRequestedBed = PS && (SleepingPlayerStates.Contains(PS) || IsPlayerWaitingForSleep(PS));

		AUDSC_BedActor* Bed = PS ? BoundBedsByPlayer.FindRef(PS).Get() : nullptr;
		if (!Bed && PS)
		{
			if (AUDSC_BedActor* ReflectedBed = Cast<AUDSC_BedActor>(InvokeObjectReturnFunc(PS, TEXT("GetBoundBedActor"))); IsValid(ReflectedBed))
			{
				Bed = ReflectedBed;
			}
		}

		const FTransform* PreSleepStandingTransform = PS ? PreSleepStandingTransformsByPlayer.Find(PS) : nullptr;
		FTransform WakeTransform;
		bool bHasWakeTransform = false;
		bool bAlreadyValidatedSafe = false;
		if (IsValid(Bed))
		{
			WakeTransform = Bed->ResolveSafeWakeUpWorldTransform(Pawn, PreSleepStandingTransform);
			bHasWakeTransform = true;
			bAlreadyValidatedSafe = true;
		}
		else if (PS)
		{
			if (const FTransform* StoredWakeTransform = BoundWakeTransformsByPlayer.Find(PS))
			{
				WakeTransform = *StoredWakeTransform;
				bHasWakeTransform = true;
			}
		}

		if (!bHasWakeTransform && bPlayerRequestedBed)
		{
			Bed = UnclaimedFallbackBed ? UnclaimedFallbackBed : FirstValidBed;
			if (IsValid(Bed))
			{
				WakeTransform = Bed->ResolveSafeWakeUpWorldTransform(Pawn, PreSleepStandingTransform);
				bHasWakeTransform = true;
				bAlreadyValidatedSafe = true;
			}
		}

		if (!bHasWakeTransform || WakeTransform.ContainsNaN() || !WakeTransform.IsValid()) continue;

		FVector WakeLoc = WakeTransform.GetLocation();
		FRotator WakeRot = WakeTransform.Rotator();
		bool bCanTeleport = true;
		if (!bAlreadyValidatedSafe)
		{
			if (!World->FindTeleportSpot(Pawn, WakeLoc, WakeRot))
			{
				if (PreSleepStandingTransform && PreSleepStandingTransform->IsValid() && !PreSleepStandingTransform->ContainsNaN())
				{
					WakeLoc = PreSleepStandingTransform->GetLocation();
					WakeRot = PreSleepStandingTransform->Rotator();
					bCanTeleport = World->FindTeleportSpot(Pawn, WakeLoc, WakeRot);
				}
				else
				{
					bCanTeleport = false;
				}
			}
		}

		if (!bCanTeleport) continue;

		if (!Pawn->TeleportTo(WakeLoc, WakeRot, false, true))
		{
			Pawn->SetActorLocationAndRotation(WakeLoc, WakeRot, false, nullptr, ETeleportType::TeleportPhysics);
		}
		if (UPawnMovementComponent* MoveComp = Pawn->GetMovementComponent())
		{
			MoveComp->StopMovementImmediately();
		}
		PC->SetControlRotation(WakeRot);
		PC->ClientSetRotation(WakeRot, true);
	}

	// ClearPlayerSleepStates clears sleep flags and sends SetControllerSleepModeActive(PC, false) once per controller.
	ClearPlayerSleepStates();
}

void UUDSC_TimeWeatherComponent::ClearPlayerSleepStates()
{
	SleepingPlayerStates.Empty();
	BoundBedsByPlayer.Empty();
	BoundWakeTransformsByPlayer.Empty();
	PreSleepStandingTransformsByPlayer.Empty();

	UWorld* World = GetWorld();
	if (!World) return;

	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		if (APlayerController* PC = It->Get(); IsValid(PC))
		{
			SetControllerSleepModeActive(PC, false);
		}
	}

	AGameStateBase* GS = World->GetGameState();
	if (!GS) return;

	for (APlayerState* PS : GS->PlayerArray)
	{
		if (IsValid(PS)) SetPlayerStateSleepFlag(PS, false, nullptr);
	}
}

void UUDSC_TimeWeatherComponent::SetSleepBlockedReason(FName Reason, bool bLocked)
{
	if (!HasAuthority()) return;

	const FName EffectiveReason = Reason.IsNone() ? FName(TEXT("ExternalRule")) : Reason;
	const bool bPrevBlocked = bSleepBlockedByExternalRule;
	if (bLocked)
	{
		SleepBlockedReasons.Add(EffectiveReason);
	}
	else
	{
		SleepBlockedReasons.Remove(EffectiveReason);
	}

	bSleepBlockedByExternalRule = SleepBlockedReasons.Num() > 0;
	if (bPrevBlocked != bSleepBlockedByExternalRule)
	{
		if (AActor* OwnerActor = GetOwner()) OwnerActor->ForceNetUpdate();
	}
}

bool UUDSC_TimeWeatherComponent::IsSleepBlocked() const
{
	return bSleepBlockedByExternalRule || SleepBlockedReasons.Num() > 0;
}

void UUDSC_TimeWeatherComponent::SetPlayerStateSleepFlag(APlayerState* PlayerState, bool bWantsToSleep, AUDSC_BedActor* BoundBed)
{
	if (!IsValid(PlayerState)) return;

	InvokeSingleBoolParamFunc(PlayerState, TEXT("SetWantsToSleep"), bWantsToSleep);

	if (FBoolProperty* SleepProp = FindFProperty<FBoolProperty>(PlayerState->GetClass(), TEXT("bWantsToSleep")))
	{
		const bool bCurrent = SleepProp->GetPropertyValue_InContainer(PlayerState);
		if (bCurrent != bWantsToSleep)
		{
			SleepProp->SetPropertyValue_InContainer(PlayerState, bWantsToSleep);
			if (UFunction* OnRepFunc = PlayerState->FindFunction(TEXT("OnRep_WantsToSleep")))
			{
				if (OnRepFunc->ParmsSize > 0)
				{
					FStructOnScope ParmsScope(OnRepFunc);
					if (uint8* ParmsMem = ParmsScope.GetStructMemory())
					{
						for (TFieldIterator<FProperty> PropIt(OnRepFunc); PropIt && (PropIt->PropertyFlags & CPF_Parm); ++PropIt)
						{
							if (PropIt->PropertyFlags & CPF_ReturnParm) continue;
							if (FBoolProperty* OldValProp = CastField<FBoolProperty>(*PropIt))
							{
								OldValProp->SetPropertyValue_InContainer(ParmsMem, bCurrent);
								break;
							}
						}
						PlayerState->ProcessEvent(OnRepFunc, ParmsMem);
					}
				}
				else
				{
					PlayerState->ProcessEvent(OnRepFunc, nullptr);
				}
			}
		}
	}

	AUDSC_BedActor* TargetBoundBed = (bWantsToSleep && IsValid(BoundBed)) ? BoundBed : nullptr;
	if (!InvokeSingleObjectParamFunc(PlayerState, TEXT("SetBoundBed"), TargetBoundBed))
	{
		InvokeSingleObjectParamFunc(PlayerState, TEXT("SetBoundBedActor"), TargetBoundBed);
	}
}

void UUDSC_TimeWeatherComponent::SetControllerSleepModeActive(APlayerController* PlayerController, bool bSleepModeActive) const
{
	if (!IsValid(PlayerController)) return;

	UWorld* World = PlayerController->GetWorld();
	if (World && World->GetNetMode() == NM_Standalone)
	{
		if (InvokeSingleBoolParamFunc(PlayerController, TEXT("ApplySleepModeInputActivePayload"), bSleepModeActive)) return;
	}

	InvokeSingleBoolParamFunc(PlayerController, TEXT("ClientSetSleepModeInputActive"), bSleepModeActive);
}

// ================================================================================================
// 2. Authoritative Clock Control & Windowing (Authority Only)
// ================================================================================================

void UUDSC_TimeWeatherComponent::ServerSetClockWindow(
	float StartTimeOfDay,
	float StopTimeOfDay,
	bool bPreserveCurrentTime,
	float FullDayRealSeconds,
	float MinuteStep)
{
	if (!HasAuthority()) return;

	const float NormalizedStart = MinutesToTimeOfDay(TimeOfDayToMinutes(FMath::Clamp(StartTimeOfDay, 0.0f, 2600.0f)));
	const float NormalizedStop = MinutesToTimeOfDay(TimeOfDayToMinutes(FMath::Clamp(StopTimeOfDay, 0.0f, 2600.0f)));

	State.ClockStartTime = NormalizedStart;
	State.StartTimeOfDay = NormalizedStart;
	State.ClockStopTime = FMath::Max(NormalizedStart, NormalizedStop);
	State.StopTimeOfDay = State.ClockStopTime;
	State.FullDayRealSeconds = FMath::Max(1.0f, FullDayRealSeconds);
	State.ClockUpdateGameMinutes = FMath::Max(1.0f, MinuteStep);
	State.bClockStopReached = false;

	const int32 CurMin = TimeOfDayToMinutes(State.TimeOfDay);
	const int32 StartMin = TimeOfDayToMinutes(NormalizedStart);
	const int32 StopMin = TimeOfDayToMinutes(State.ClockStopTime);

	bool bTimeReset = false;
	if (!bPreserveCurrentTime || CurMin < StartMin || CurMin > StopMin)
	{
		SetTimeOfDayInternal(NormalizedStart);
		ClockUpdateAccumulatorSeconds = 0.0f;
		++State.TimeJumpSerial;
		bTimeReset = true;
	}

	LastBroadcastHour = TimeOfDayToHour(State.TimeOfDay);
	SynchronizeVisualsToControlSubsystem(bTimeReset, false);
	OnTimeStateChanged.Broadcast(State);
	OnTimeStateChangedNative.Broadcast(State);
}

void UUDSC_TimeWeatherComponent::ServerSetClockPaused(FName PauseReason, bool bPaused)
{
	if (!HasAuthority()) return;
	if (PauseReason.IsNone()) PauseReason = FName(TEXT("Default"));

	if (bPaused) ActivePauseSources.Add(PauseReason);
	else ActivePauseSources.Remove(PauseReason);

	const bool bNewPaused = ActivePauseSources.Num() > 0;
	if (State.bClockPaused != bNewPaused)
	{
		State.bClockPaused = bNewPaused;
		State.bIsPaused = bNewPaused;
		SynchronizeVisualsToControlSubsystem(false, false);
		OnTimeStateChanged.Broadcast(State);
		OnTimeStateChangedNative.Broadcast(State);
	}
}

void UUDSC_TimeWeatherComponent::ServerClearAllPauseReasons()
{
	if (!HasAuthority()) return;

	ActivePauseSources.Empty();
	if (State.bClockPaused)
	{
		State.bClockPaused = false;
		State.bIsPaused = false;
		SynchronizeVisualsToControlSubsystem(false, false);
		OnTimeStateChanged.Broadcast(State);
		OnTimeStateChangedNative.Broadcast(State);
	}
}

bool UUDSC_TimeWeatherComponent::ServerSetTimeOfDay(float NewTimeOfDay, bool bForceSync)
{
	if (!HasAuthority()) return false;
	if (!FMath::IsFinite(NewTimeOfDay)) return false;

	const int32 PrevMin = TimeOfDayToMinutes(State.TimeOfDay);
	const int32 NewMin = TimeOfDayToMinutes(FMath::Clamp(NewTimeOfDay, 0.0f, 2600.0f));
	const float NormalizedNewTime = MinutesToTimeOfDay(NewMin);
	const int32 StopMin = TimeOfDayToMinutes(State.ClockStopTime);
	const bool bWasStopReached = State.bClockStopReached;

	SetTimeOfDayInternal(NormalizedNewTime);
	State.bClockStopReached = (NewMin >= StopMin);
	++State.TimeJumpSerial;
	ClockUpdateAccumulatorSeconds = 0.0f;

	if (NewMin > PrevMin)
	{
		CheckAndBroadcastHourChanges(PrevMin, NewMin);
	}
	else
	{
		LastBroadcastHour = TimeOfDayToHour(State.TimeOfDay);
	}

	SynchronizeVisualsToControlSubsystem(true, false);
	if (bForceSync)
	{
		if (AActor* Owner = GetOwner()) Owner->ForceNetUpdate();
	}

	OnTimeStateChanged.Broadcast(State);
	OnTimeStateChangedNative.Broadcast(State);

	if (!bWasStopReached && State.bClockStopReached)
	{
		OnClockStopTimeReached.Broadcast(State);
		OnClockStopTimeReachedNative.Broadcast(State);
	}
	return true;
}

void UUDSC_TimeWeatherComponent::ServerSetTimeSpeed(float NewSpeed)
{
	if (!HasAuthority()) return;
	State.TimeSpeed = FMath::IsFinite(NewSpeed) ? FMath::Max(0.0f, NewSpeed) : 0.0f;
	SynchronizeVisualsToControlSubsystem(false, false);
	OnTimeStateChanged.Broadcast(State);
	OnTimeStateChangedNative.Broadcast(State);
}

void UUDSC_TimeWeatherComponent::ServerSetClockAdvancementEnabled(bool bEnabled)
{
	if (!HasAuthority()) return;
	bClockAdvancementEnabled = bEnabled;
	const bool bStateChanged = (State.bClockAdvancementEnabled != bEnabled);
	State.bClockAdvancementEnabled = bEnabled;
	SynchronizeVisualsToControlSubsystem(false, false);
	if (bStateChanged)
	{
		OnTimeStateChanged.Broadcast(State);
		OnTimeStateChangedNative.Broadcast(State);
	}
}

// ================================================================================================
// 3. Weather Control & Visuals (Authority Only)
// ================================================================================================

bool UUDSC_TimeWeatherComponent::ServerSetWeatherByPresetId(FName WeatherPresetId, float TransitionSeconds)
{
	if (!HasAuthority()) return false;

	if (ClimateProfile)
	{
		if (!ClimateProfile->FindPaletteEntry(WeatherPresetId)) return false;
		State.WeatherFamily = ClimateProfile->FindFamily(WeatherPresetId);
		State.bCountsAsRain = ClimateProfile->IsRainyWeatherPreset(WeatherPresetId);
	}
	else
	{
		State.WeatherFamily = EUDSC_WeatherFamily::Clear;
		State.bCountsAsRain = false;
	}

	if (WeatherPresetId == State.WeatherPresetId) State.WeatherConsecutiveSlots++;
	else
	{
		State.WeatherPresetId = WeatherPresetId;
		State.WeatherConsecutiveSlots = 1;
	}
	State.WeatherPresetConsecutiveSlots = State.WeatherConsecutiveSlots;
	State.WeatherTransitionSeconds = FMath::IsFinite(TransitionSeconds) ? FMath::Max(0.0f, TransitionSeconds) : 0.0f;

	if (ClimateProfile)
	{
		if (UUDSC_ControlSubsystem* Sub = UUDSC_ControlSubsystem::Get(this))
		{
			Sub->SetWeatherPresetBySoftPath(ClimateProfile->GetUDWWeatherPreset(WeatherPresetId).ToSoftObjectPath(), State.WeatherTransitionSeconds);
		}
	}

	OnTimeStateChanged.Broadcast(State);
	OnTimeStateChangedNative.Broadcast(State);
	return true;
}

void UUDSC_TimeWeatherComponent::ServerSetVisualsActive(bool bActive)
{
	if (!HasAuthority()) return;
	State.bVisualsActive = bActive;
	SynchronizeVisualsToControlSubsystem(true);
	OnTimeStateChanged.Broadcast(State);
	OnTimeStateChangedNative.Broadcast(State);
}

// ================================================================================================
// 4. Forecast & Schedule Queries
// ================================================================================================

bool UUDSC_TimeWeatherComponent::BuildWeatherForecastForDate(
	const FUDSC_CalendarDate& Date,
	bool bUseCurrentLiveWeather,
	FUDSC_WeatherForecastSummary& OutForecast) const
{
	if (ClimateProfile)
	{
		const FUDSC_FeatureConfig& Config = UUDSC_DeveloperSettings::GetActiveConfigForWorld(this);
		const int32 SeedSalt = UUDSC_WeatherProbabilityEngine::BuildDateSeedSalt(Date, Config.WeatherProbabilitySeedSalt);
		const bool bOk = UUDSC_WeatherProbabilityEngine::CalculateForecastSummaryWithOptions(
			ClimateProfile,
			Date,
			bUseCurrentLiveWeather,
			State.WeatherPresetId,
			State.ClockStartTime,
			SeedSalt,
			OutForecast);
		OutForecast.bCurrentTownDate = (Date.Year == State.CurrentDate.Year && Date.Month == State.CurrentDate.Month && Date.Day == State.CurrentDate.Day);
		if (bOk && OutForecast.WeatherSummary.IsEmpty() && !OutForecast.PrimaryWeatherPresetId.IsNone())
		{
			OutForecast.WeatherSummary = GetChineseWeatherDisplayName(OutForecast.PrimaryWeatherPresetId);
		}
		return bOk;
	}

	// Safe fallback forecast when no ClimateProfile is assigned
	OutForecast.Date = Date;
	OutForecast.PrimaryWeatherPresetId = FName(TEXT("Clear_Skies"));
	OutForecast.WeatherSummary = GetChineseWeatherDisplayName(OutForecast.PrimaryWeatherPresetId);
	OutForecast.MinTemperatureCelsius = 15.0f;
	OutForecast.MaxTemperatureCelsius = 22.0f;
	OutForecast.MinHumidityPercent = 45;
	OutForecast.MaxHumidityPercent = 65;
	OutForecast.bCountsAsRain = false;
	OutForecast.PrecipitationTendency = 0.0f;
	OutForecast.HistoricalSampleYears = 30;
	OutForecast.bCurrentTownDate = (Date.Year == State.CurrentDate.Year && Date.Month == State.CurrentDate.Month && Date.Day == State.CurrentDate.Day);
	return true;
}

TArray<FUDSC_CalendarDate> UUDSC_TimeWeatherComponent::GetMonthSchedule(int32 InYear, int32 InMonth) const
{
	if (CalendarConfig) return CalendarConfig->BuildMonthSchedule(InYear, InMonth);

	// Default natural Gregorian month schedule
	TArray<FUDSC_CalendarDate> FallbackSchedule;
	if (InYear <= 0 || InMonth < 1 || InMonth > 12) return FallbackSchedule;

	const int32 Days = FDateTime::DaysInMonth(InYear, InMonth);
	FallbackSchedule.Reserve(Days);
	for (int32 Day = 1; Day <= Days; ++Day)
	{
		FUDSC_CalendarDate Date;
		Date.Year = InYear;
		Date.Month = InMonth;
		Date.Day = Day;
		Date.MonthSequenceIndex = Day - 1;
		Date.EventId = NAME_None;
		Date.bFixedEvent = false;
		FallbackSchedule.Add(Date);
	}
	return FallbackSchedule;
}

bool UUDSC_TimeWeatherComponent::GetNextScheduledDate(FUDSC_CalendarDate& OutNextDate) const
{
	if (CalendarConfig) return CalendarConfig->GetNextDate(State.CurrentDate, OutNextDate);

	// Natural Gregorian next day
	OutNextDate = State.CurrentDate;
	OutNextDate.Day += 1;
	const int32 DaysInMonth = FDateTime::DaysInMonth(OutNextDate.Year, OutNextDate.Month);
	if (OutNextDate.Day > DaysInMonth)
	{
		OutNextDate.Day = 1;
		OutNextDate.Month += 1;
		if (OutNextDate.Month > 12)
		{
			OutNextDate.Month = 1;
			OutNextDate.Year += 1;
		}
	}
	OutNextDate.MonthSequenceIndex = 0;
	OutNextDate.EventId = NAME_None;
	OutNextDate.bFixedEvent = false;
	return true;
}

TArray<FUDSC_CalendarDate> UUDSC_TimeWeatherComponent::GetTownDateSchedule(int32 InYear, int32 InMonth) const
{
	const UUDSC_CalendarConfigAsset* EffectiveConfig = CalendarConfig ? CalendarConfig.Get() : GetDefault<UUDSC_CalendarConfigAsset>();
	return EffectiveConfig ? EffectiveConfig->BuildMonthSchedule(InYear, InMonth) : GetMonthSchedule(InYear, InMonth);
}

bool UUDSC_TimeWeatherComponent::GetNextTownDate(FUDSC_CalendarDate& OutNextDate) const
{
	const UUDSC_CalendarConfigAsset* EffectiveConfig = CalendarConfig ? CalendarConfig.Get() : GetDefault<UUDSC_CalendarConfigAsset>();
	if (!EffectiveConfig) return GetNextScheduledDate(OutNextDate);

	FUDSC_CalendarDate QueryDate = State.CurrentDate;
	if (State.Year > 0 && (QueryDate.Year != State.Year || QueryDate.Month != State.Month || QueryDate.Day != State.Day))
	{
		QueryDate.Year = State.Year;
		QueryDate.Month = State.Month;
		QueryDate.Day = State.Day;
	}
	return EffectiveConfig->GetNextDate(QueryDate, OutNextDate);
}

FText UUDSC_TimeWeatherComponent::ResolveCalendarEventDisplayName(const FUDSC_CalendarDate& Date) const
{
	if (Date.EventId.IsNone() && !Date.bFixedEvent) return FText::GetEmpty();

	if (CalendarConfig)
	{
		if (const FUDSC_MonthCalendarRule* MonthRule = CalendarConfig->FindMonthRule(Date.Year, Date.Month))
		{
			for (const FUDSC_CalendarEventRule& EventRule : MonthRule->FixedEvents)
			{
				const bool bMatchesId = !Date.EventId.IsNone() && EventRule.EventId == Date.EventId;
				const bool bMatchesDay = Date.bFixedEvent && EventRule.Day == Date.Day && (Date.EventId.IsNone() || EventRule.EventId == Date.EventId);
				if (bMatchesId || bMatchesDay)
				{
					if (!EventRule.DisplayName.IsEmpty()) return EventRule.DisplayName;
					if (!EventRule.EventId.IsNone()) return FText::FromName(EventRule.EventId);
				}
			}
		}
	}

	if (Date.EventId.IsNone()) return FText::GetEmpty();
	const FString EventNameStr = Date.EventId.ToString();
	if (EventNameStr.Equals(TEXT("Spring_Opening"), ESearchCase::IgnoreCase)) return NSLOCTEXT("UDSC", "Event_Spring_Opening", "立春庆典");
	if (EventNameStr.Equals(TEXT("Summer_Solstice"), ESearchCase::IgnoreCase)) return NSLOCTEXT("UDSC", "Event_Summer_Solstice", "夏至庆典");
	if (EventNameStr.Equals(TEXT("Autumn_Equinox"), ESearchCase::IgnoreCase)) return NSLOCTEXT("UDSC", "Event_Autumn_Equinox", "秋分庆典");
	if (EventNameStr.Equals(TEXT("Winter_Feast"), ESearchCase::IgnoreCase)) return NSLOCTEXT("UDSC", "Event_Winter_Feast", "冬日盛宴");
	if (EventNameStr.Equals(TEXT("Leap_Day_Special"), ESearchCase::IgnoreCase)) return NSLOCTEXT("UDSC", "Event_Leap_Day_Special", "闰日奇观");
	if (EventNameStr.Equals(TEXT("Post_Leap_Dawn"), ESearchCase::IgnoreCase)) return NSLOCTEXT("UDSC", "Event_Post_Leap_Dawn", "闰后初晴");
	return FText::FromName(Date.EventId);
}

FText UUDSC_TimeWeatherComponent::GetChineseWeatherDisplayName(FName WeatherPresetId)
{
	return FUDSC_WeatherDisplayInfo::GetDefaultDisplayName(WeatherPresetId);
}

FName UUDSC_TimeWeatherComponent::GetSeasonIdForMonth(int32 InMonth) const
{
	if (const FName* Custom = CustomMonthToSeasonMap.Find(InMonth)) return *Custom;
	if (InMonth >= 3 && InMonth <= 5) return FName(TEXT("Spring"));
	if (InMonth >= 6 && InMonth <= 8) return FName(TEXT("Summer"));
	if (InMonth >= 9 && InMonth <= 11) return FName(TEXT("Autumn"));
	return FName(TEXT("Winter"));
}

// ================================================================================================
// 5. Save State Capture & Restoration
// ================================================================================================

void UUDSC_TimeWeatherComponent::CaptureSaveState(FUDSC_TimeWeatherSaveData& OutSaveData) const
{
	OutSaveData.State = State;
	OutSaveData.ActivePauseReasons = ActivePauseSources.Array();
	OutSaveData.ActivePauseTokens = OutSaveData.ActivePauseReasons;
	OutSaveData.CalendarConfig = CalendarConfig.Get();
	OutSaveData.CalendarConfigAsset = CalendarConfig.Get();
	OutSaveData.ClimateProfile = ClimateProfile.Get();
	OutSaveData.ClimateProfileAsset = ClimateProfile.Get();
	OutSaveData.VisualProfile = VisualProfile.Get();
	OutSaveData.VisualProfileAsset = VisualProfile.Get();

	if (ClimateProfile)
	{
		OutSaveData.WeatherPresetPath = ClimateProfile->GetUDWWeatherPreset(State.WeatherPresetId).ToSoftObjectPath();
	}

	if (const UUDSC_ControlSubsystem* Sub = UUDSC_ControlSubsystem::Get(this))
	{
		Sub->CaptureWeatherTransitionState(OutSaveData.WeatherTransition);
		OutSaveData.WeatherTransitionState = OutSaveData.WeatherTransition;
	}
}

bool UUDSC_TimeWeatherComponent::ApplySaveState(const FUDSC_TimeWeatherSaveData& InSaveData)
{
	if (!HasAuthority()) return false;
	if (!InSaveData.IsValid()) return false;

	if (!InSaveData.CalendarConfig.IsNull()) CalendarConfig = InSaveData.CalendarConfig.LoadSynchronous();
	else if (!InSaveData.CalendarConfigAsset.IsNull()) CalendarConfig = InSaveData.CalendarConfigAsset.LoadSynchronous();

	if (!InSaveData.ClimateProfile.IsNull()) ClimateProfile = InSaveData.ClimateProfile.LoadSynchronous();
	else if (!InSaveData.ClimateProfileAsset.IsNull()) ClimateProfile = InSaveData.ClimateProfileAsset.LoadSynchronous();

	if (!InSaveData.VisualProfile.IsNull()) VisualProfile = InSaveData.VisualProfile.LoadSynchronous();
	else if (!InSaveData.VisualProfileAsset.IsNull()) VisualProfile = InSaveData.VisualProfileAsset.LoadSynchronous();

	ActivePauseSources.Empty();
	for (const FName& R : InSaveData.ActivePauseReasons) ActivePauseSources.Add(R);
	for (const FName& T : InSaveData.ActivePauseTokens) ActivePauseSources.Add(T);

	const uint32 NextJumpSerial = State.TimeJumpSerial + 1;
	State = InSaveData.State;
	State.TimeJumpSerial = NextJumpSerial;
	State.bClockPaused = (ActivePauseSources.Num() > 0);
	State.bIsPaused = State.bClockPaused;
	bClockAdvancementEnabled = State.bClockAdvancementEnabled;
	SyncDateFields();

	ClockUpdateAccumulatorSeconds = 0.0f;
	LastBroadcastHour = TimeOfDayToHour(State.TimeOfDay);
	if (ClimateProfile)
	{
		LastWeatherSlotIndex = UUDSC_WeatherProbabilityEngine::GetSlotIndexForTimeOfDay(State.TimeOfDay, ClimateProfile->Granularity);
	}

	if (UUDSC_ControlSubsystem* Sub = UUDSC_ControlSubsystem::Get(this))
	{
		if (ClimateProfile) Sub->ApplySolarSimulationSettings(ClimateProfile->Geography);
		if (VisualProfile) Sub->ApplySkyWeatherProfile(VisualProfile);

		const FUDSC_WeatherTransitionSaveState& Trans = InSaveData.WeatherTransition.bTransitionActive ? InSaveData.WeatherTransition : InSaveData.WeatherTransitionState;
		if (Trans.bTransitionActive)
		{
			Sub->RestoreWeatherTransitionState(Trans);
		}
		else if (ClimateProfile)
		{
			Sub->SetWeatherPresetBySoftPath(ClimateProfile->GetUDWWeatherPreset(State.WeatherPresetId).ToSoftObjectPath(), 0.0f);
		}
		else if (!InSaveData.WeatherPresetPath.IsNull())
		{
			Sub->SetWeatherPresetBySoftPath(InSaveData.WeatherPresetPath, 0.0f);
		}
	}

	SynchronizeVisualsToControlSubsystem(true, false);

	OnTimeStateChanged.Broadcast(State);
	OnTimeStateChangedNative.Broadcast(State);
	return true;
}

// ================================================================================================
// 6. Internal Clock Progression & Weather Evaluation
// ================================================================================================

bool UUDSC_TimeWeatherComponent::ShouldAnimateUDSTimeOfDay() const
{
	if (!State.bVisualsActive || !State.bClockAdvancementEnabled || !bClockAdvancementEnabled) return false;
	if (State.bClockPaused || State.bClockStopReached) return false;
	if (State.TimeSpeed <= KINDA_SMALL_NUMBER || State.FullDayRealSeconds <= KINDA_SMALL_NUMBER) return false;
	return TimeOfDayToMinutes(State.TimeOfDay) < TimeOfDayToMinutes(State.ClockStopTime);
}

float UUDSC_TimeWeatherComponent::CalculateContinuousUDSTimeOfDay() const
{
	const int32 CurMin = TimeOfDayToMinutes(State.TimeOfDay);
	const int32 StopMin = TimeOfDayToMinutes(State.ClockStopTime);
	double SubStepMinutes = 0.0;

	if (HasAuthority() && !State.bClockStopReached && CurMin < StopMin && State.FullDayRealSeconds > KINDA_SMALL_NUMBER && ClockUpdateAccumulatorSeconds > 0.0f)
	{
		const double RealSecPerGameMin = static_cast<double>(State.FullDayRealSeconds) / 1440.0;
		if (RealSecPerGameMin > KINDA_SMALL_NUMBER)
		{
			SubStepMinutes = FMath::Min(
				static_cast<double>(StopMin - CurMin),
				static_cast<double>(ClockUpdateAccumulatorSeconds) / RealSecPerGameMin);
		}
	}

	const double TotalContinuousMinutes = static_cast<double>(CurMin) + SubStepMinutes;
	const double RawUDSScale = (TotalContinuousMinutes / 60.0) * 100.0;
	const double Wrapped = FMath::Fmod(FMath::Max(0.0, RawUDSScale), 2400.0);
	return static_cast<float>(Wrapped < 0.0 ? Wrapped + 2400.0 : Wrapped);
}

float UUDSC_TimeWeatherComponent::CalculateUDSCircularDifference(float UDSTimeA, float UDSTimeB)
{
	// 2400 UDS units == 360 degrees => 0.15 deg per UDS unit
	return FMath::Abs(FMath::FindDeltaAngleDegrees(UDSTimeA * 0.15f, UDSTimeB * 0.15f)) / 0.15f;
}

bool UUDSC_TimeWeatherComponent::AdvanceClock(float DeltaRealSeconds)
{
	if (!HasAuthority() || State.bClockPaused || !bClockAdvancementEnabled || !State.bClockAdvancementEnabled) return false;

	const int32 CurMin = TimeOfDayToMinutes(State.TimeOfDay);
	const int32 StopMin = TimeOfDayToMinutes(State.ClockStopTime);
	if (CurMin >= StopMin)
	{
		ClockUpdateAccumulatorSeconds = 0.0f;
		if (!State.bClockStopReached)
		{
			State.bClockStopReached = true;
			SynchronizeVisualsToControlSubsystem(true, false);
			OnTimeStateChanged.Broadcast(State);
			OnTimeStateChangedNative.Broadcast(State);
			OnClockStopTimeReached.Broadcast(State);
			OnClockStopTimeReachedNative.Broadcast(State);
		}
		return false;
	}

	const float RealSecPerGameMin = State.FullDayRealSeconds / 1440.0f;
	const float StepRealSeconds = RealSecPerGameMin * State.ClockUpdateGameMinutes;
	if (StepRealSeconds <= 0.0f) return false;

	ClockUpdateAccumulatorSeconds += FMath::Max(0.0f, DeltaRealSeconds);
	constexpr float PrecisionEpsilon = 1e-4f;
	if (ClockUpdateAccumulatorSeconds + PrecisionEpsilon < StepRealSeconds) return false;

	const int32 Steps = FMath::FloorToInt((ClockUpdateAccumulatorSeconds + PrecisionEpsilon) / StepRealSeconds);
	ClockUpdateAccumulatorSeconds = FMath::Max(0.0f, ClockUpdateAccumulatorSeconds - (Steps * StepRealSeconds));

	const int32 StepMinutes = FMath::RoundToInt(State.ClockUpdateGameMinutes * Steps);
	int32 NewMin = CurMin + StepMinutes;
	bool bStopReached = false;
	if (NewMin >= StopMin)
	{
		NewMin = StopMin;
		bStopReached = true;
		ClockUpdateAccumulatorSeconds = 0.0f;
		State.bClockStopReached = true;
	}

	SetTimeOfDayInternal(MinutesToTimeOfDay(NewMin));
	CheckAndBroadcastHourChanges(CurMin, NewMin);

	const EUDSC_WeatherGranularity Granularity = ClimateProfile ? ClimateProfile->Granularity : EUDSC_WeatherGranularity::Hourly;
	const int32 NewSlot = UUDSC_WeatherProbabilityEngine::GetSlotIndexForTimeOfDay(State.TimeOfDay, Granularity);
	if (NewSlot != LastWeatherSlotIndex)
	{
		RollWeatherForCurrentDateAndSlot(false);
	}

	SynchronizeVisualsToControlSubsystem(true, !bStopReached);
	OnTimeStateChanged.Broadcast(State);
	OnTimeStateChangedNative.Broadcast(State);

	if (bStopReached)
	{
		OnClockStopTimeReached.Broadcast(State);
		OnClockStopTimeReachedNative.Broadcast(State);
	}
	return true;
}

void UUDSC_TimeWeatherComponent::CheckAndBroadcastHourChanges(int32 PreviousMinutes, int32 CurrentMinutes)
{
	const int32 StartHour = PreviousMinutes / 60;
	const int32 EndHour = CurrentMinutes / 60;
	if (EndHour > StartHour)
	{
		for (int32 H = StartHour + 1; H <= EndHour; ++H)
		{
			LastBroadcastHour = H % 24;
			OnHourChanged.Broadcast(LastBroadcastHour, State);
			OnHourChangedNative.Broadcast(LastBroadcastHour, State);
		}
	}
}

void UUDSC_TimeWeatherComponent::RollWeatherForCurrentDateAndSlot(bool bForceIndependent)
{
	if (!ClimateProfile)
	{
		State.WeatherPresetId = FName(TEXT("Clear_Skies"));
		State.WeatherFamily = EUDSC_WeatherFamily::Clear;
		State.bCountsAsRain = false;
		return;
	}

	const EUDSC_WeatherGranularity Granularity = ClimateProfile->Granularity;
	const int32 SlotIndex = UUDSC_WeatherProbabilityEngine::GetSlotIndexForTimeOfDay(State.TimeOfDay, Granularity);
	LastWeatherSlotIndex = SlotIndex;

	const FUDSC_CalendarDate EffectiveDate = ComputeEffectiveDateForTimeOfDay(State.CurrentDate, State.TimeOfDay);
	const FUDSC_FeatureConfig& Config = UUDSC_DeveloperSettings::GetActiveConfigForWorld(this);
	const int32 SeedSalt = UUDSC_WeatherProbabilityEngine::BuildDateSeedSalt(EffectiveDate, Config.WeatherProbabilitySeedSalt);
	FName NewPresetId = NAME_None;
	float OutTemp = 0.0f;
	float OutHum = 0.0f;

	const bool bRolled = UUDSC_WeatherProbabilityEngine::EvaluateWeatherForTimeOfDay(
		ClimateProfile,
		EffectiveDate.Year,
		EffectiveDate.Month,
		EffectiveDate.Day,
		State.TimeOfDay,
		Granularity,
		SeedSalt,
		State.WeatherPresetId,
		State.WeatherConsecutiveSlots,
		bForceIndependent,
		NewPresetId,
		OutTemp,
		OutHum);

	if (bRolled && !NewPresetId.IsNone())
	{
		if (NewPresetId == State.WeatherPresetId)
		{
			State.WeatherConsecutiveSlots++;
		}
		else
		{
			State.WeatherPresetId = NewPresetId;
			State.WeatherConsecutiveSlots = 1;
			State.WeatherTransitionSeconds = FMath::Max(0.0f, Config.WeatherProbabilityTransitionSeconds);
		}
		State.WeatherPresetConsecutiveSlots = State.WeatherConsecutiveSlots;
		State.WeatherFamily = ClimateProfile->FindFamily(State.WeatherPresetId);
		State.bCountsAsRain = ClimateProfile->IsRainyWeatherPreset(State.WeatherPresetId);
		State.CurrentTemperatureCelsius = OutTemp;
		State.CurrentHumidityPercent = OutHum;

		if (UUDSC_ControlSubsystem* Sub = UUDSC_ControlSubsystem::Get(this))
		{
			Sub->SetWeatherPresetBySoftPath(ClimateProfile->GetUDWWeatherPreset(State.WeatherPresetId).ToSoftObjectPath(), State.WeatherTransitionSeconds);
		}
	}
}

bool UUDSC_TimeWeatherComponent::TryApplyClientWeatherToControlSubsystem(float TransitionSeconds)
{
	if (!ClimateProfile || State.WeatherPresetId.IsNone()) return false;

	UUDSC_ControlSubsystem* Sub = UUDSC_ControlSubsystem::Get(this);
	if (!Sub) return false;

	const FSoftObjectPath PresetPath = ClimateProfile->GetUDWWeatherPreset(State.WeatherPresetId).ToSoftObjectPath();
	if (PresetPath.IsNull()) return false;

	const bool bApplied = Sub->SetWeatherPresetBySoftPath(PresetPath, TransitionSeconds);
	if (bApplied)
	{
		bHasAppliedClientWeather = true;
		bHasPendingClientWeatherSync = false;
		return true;
	}

	bHasPendingClientWeatherSync = true;
	PendingClientWeatherTransitionSeconds = TransitionSeconds;
	return false;
}

void UUDSC_TimeWeatherComponent::SynchronizeVisualsToControlSubsystem(bool bSyncClock, bool bAllowSmoothDriftTolerance)
{
	UUDSC_ControlSubsystem* Sub = UUDSC_ControlSubsystem::Get(this);
	if (!Sub) return;

	Sub->SetVisualsActive(State.bVisualsActive);

	// Account for post-midnight [2400..2600] calendar date if >= 24:00
	const FUDSC_CalendarDate EffectiveSkyDate = ComputeEffectiveDateForTimeOfDay(State.CurrentDate, State.TimeOfDay);
	if (EffectiveSkyDate.IsValid())
	{
		Sub->SetSkyDate(EffectiveSkyDate.Year, EffectiveSkyDate.Month, EffectiveSkyDate.Day);
	}

	const bool bShouldAnimate = ShouldAnimateUDSTimeOfDay();
	Sub->ConfigureSkyContinuousTime(bShouldAnimate, State.FullDayRealSeconds, State.TimeSpeed);

	if (bSyncClock)
	{
		const float TargetUDSTime = HasAuthority() ? CalculateContinuousUDSTimeOfDay() : TimeOfDayToUDSScale(State.TimeOfDay);
		if (bAllowSmoothDriftTolerance && bShouldAnimate)
		{
			float LiveUDSTime = 0.0f;
			constexpr float SmoothDriftToleranceUDSUnits = 12.0f; // ~7.2 game minutes network/tick jitter tolerance
			if (Sub->GetSkyTimeOfDay(LiveUDSTime) && CalculateUDSCircularDifference(LiveUDSTime, TargetUDSTime) <= SmoothDriftToleranceUDSUnits)
			{
				Sub->SyncTrackedTimeOfDay(TargetUDSTime);
				return;
			}
		}
		Sub->SetTimeOfDay(TargetUDSTime, true);
	}
}

void UUDSC_TimeWeatherComponent::SetTimeOfDayInternal(float NewTimeOfDay)
{
	State.TimeOfDay = NewTimeOfDay;
	State.CurrentTimeOfDay = NewTimeOfDay;
}

void UUDSC_TimeWeatherComponent::SyncDateFields()
{
	State.Year = State.CurrentDate.Year;
	State.Month = State.CurrentDate.Month;
	State.Day = State.CurrentDate.Day;
}

int32 UUDSC_TimeWeatherComponent::CalculateDayOfWeek(int32 InYear, int32 InMonth, int32 InDay) const
{
	if (InYear <= 0 || InMonth < 1 || InMonth > 12 || InDay < 1) return 0;
	const int32 DaysInMonth = FDateTime::DaysInMonth(InYear, InMonth);
	const int32 ClampedDay = FMath::Clamp(InDay, 1, DaysInMonth);
	return static_cast<int32>(FDateTime(InYear, InMonth, ClampedDay).GetDayOfWeek());
}

void UUDSC_TimeWeatherComponent::OnRep_ConfigAssets()
{
	if (!HasAuthority())
	{
		if (!CalendarConfig && ClientFallbackCalendarConfig) CalendarConfig = ClientFallbackCalendarConfig;
		if (!ClimateProfile && ClientFallbackClimateProfile) ClimateProfile = ClientFallbackClimateProfile;
		if (!VisualProfile && ClientFallbackVisualProfile) VisualProfile = ClientFallbackVisualProfile;
	}

	if (CalendarConfig && State.CurrentDate.IsValid())
	{
		State.MonthDayCount = GetMonthSchedule(State.CurrentDate.Year, State.CurrentDate.Month).Num();
	}

	UUDSC_ControlSubsystem* Sub = UUDSC_ControlSubsystem::Get(this);
	if (Sub)
	{
		if (ClimateProfile) Sub->ApplySolarSimulationSettings(ClimateProfile->Geography);
		if (VisualProfile) Sub->ApplySkyWeatherProfile(VisualProfile);
		if (ClimateProfile && !State.WeatherPresetId.IsNone())
		{
			TryApplyClientWeatherToControlSubsystem(0.0f);
		}
	}

	// Only snap/latch initial client time after the first replicated State has arrived and a valid SkyActor exists.
	if (bHasReceivedInitialState)
	{
		SynchronizeVisualsToControlSubsystem(!bHasSyncedInitialClientTime, false);
		if (Sub && Sub->GetSkyActor()) bHasSyncedInitialClientTime = true;
	}

	OnTimeStateChanged.Broadcast(State);
	OnTimeStateChangedNative.Broadcast(State);
}

void UUDSC_TimeWeatherComponent::OnRep_State(const FUDSC_TimeWeatherState& OldState)
{
	bClockAdvancementEnabled = State.bClockAdvancementEnabled;

	const bool bIsInitialSync = !bHasReceivedInitialState;
	bHasReceivedInitialState = true;

	const bool bExplicitJump = bIsInitialSync
		|| !bHasSyncedInitialClientTime
		|| (State.TimeJumpSerial != OldState.TimeJumpSerial)
		|| (State.CurrentDate != OldState.CurrentDate)
		|| (State.TotalDaysAdvanced != OldState.TotalDaysAdvanced)
		|| (!OldState.bClockStopReached && State.bClockStopReached)
		|| (!OldState.bVisualsActive && State.bVisualsActive);
	const bool bTimeStepped = !FMath::IsNearlyEqual(State.TimeOfDay, OldState.TimeOfDay, 0.01f);

	SynchronizeVisualsToControlSubsystem(bExplicitJump || bTimeStepped, !bExplicitJump);

	UUDSC_ControlSubsystem* Sub = UUDSC_ControlSubsystem::Get(this);
	if (Sub)
	{
		if (Sub->GetSkyActor()) bHasSyncedInitialClientTime = true;

		const bool bWeatherChanged = (State.WeatherPresetId != OldState.WeatherPresetId) || !bHasAppliedClientWeather || bHasPendingClientWeatherSync;
		if (bWeatherChanged && ClimateProfile && !State.WeatherPresetId.IsNone())
		{
			const float TransitionSec = bHasAppliedClientWeather ? State.WeatherTransitionSeconds : 0.0f;
			TryApplyClientWeatherToControlSubsystem(TransitionSec);
		}
	}

	// Suppress incremental delta broadcasts on initial late-joiner sync (OldState is CDO defaults).
	if (!bIsInitialSync)
	{
		const int32 OldMin = TimeOfDayToMinutes(OldState.TimeOfDay);
		const int32 NewMin = TimeOfDayToMinutes(State.TimeOfDay);
		const int32 OldTotalHour = OldMin / 60;
		const int32 NewTotalHour = NewMin / 60;
		if (NewTotalHour > OldTotalHour)
		{
			for (int32 H = OldTotalHour + 1; H <= NewTotalHour; ++H)
			{
				const int32 WrappedHour = H % 24;
				LastBroadcastHour = WrappedHour;
				OnHourChanged.Broadcast(WrappedHour, State);
				OnHourChangedNative.Broadcast(WrappedHour, State);
			}
		}
		else if (NewTotalHour < OldTotalHour)
		{
			const int32 WrappedHour = NewTotalHour % 24;
			if (WrappedHour != (OldTotalHour % 24))
			{
				LastBroadcastHour = WrappedHour;
				OnHourChanged.Broadcast(WrappedHour, State);
				OnHourChangedNative.Broadcast(WrappedHour, State);
			}
		}

		if (!OldState.bClockStopReached && State.bClockStopReached)
		{
			OnClockStopTimeReached.Broadcast(State);
			OnClockStopTimeReachedNative.Broadcast(State);
		}
	}
	else
	{
		LastBroadcastHour = TimeOfDayToHour(State.TimeOfDay);
	}

	OnTimeStateChanged.Broadcast(State);
	OnTimeStateChangedNative.Broadcast(State);

	if (!bIsInitialSync && State.TotalDaysAdvanced > OldState.TotalDaysAdvanced)
	{
		const int32 DeltaDays = State.TotalDaysAdvanced - OldState.TotalDaysAdvanced;
		const FName SeasonId = GetSeasonIdForMonth(State.CurrentDate.Month);
		const bool bIsRainy = State.bCountsAsRain;
		OnDayAdvanced.Broadcast(DeltaDays, SeasonId, bIsRainy);
		OnDayAdvancedNative.Broadcast(DeltaDays, SeasonId, bIsRainy);
		if (Sub) Sub->BroadcastDayAdvanced(DeltaDays, SeasonId, bIsRainy);
	}
}

// ================================================================================================
// 7. Static Time Conversion Helpers
// ================================================================================================

int32 UUDSC_TimeWeatherComponent::TimeOfDayToMinutes(float InTimeOfDay)
{
	const float ClampedTime = FMath::Max(0.0f, InTimeOfDay);
	const int32 Hours = FMath::Clamp(FMath::FloorToInt(ClampedTime / 100.0f), 0, 26);
	if (Hours >= 26) return 26 * 60;
	const int32 Minutes = FMath::Clamp(FMath::RoundToInt(FMath::Fmod(ClampedTime, 100.0f)), 0, 59);
	return Hours * 60 + Minutes;
}

float UUDSC_TimeWeatherComponent::MinutesToTimeOfDay(int32 InMinutes)
{
	const int32 TotalMin = FMath::Clamp(InMinutes, 0, 26 * 60);
	const int32 Hours = TotalMin / 60;
	const int32 Minutes = TotalMin % 60;
	return static_cast<float>(Hours * 100 + Minutes);
}

int32 UUDSC_TimeWeatherComponent::TimeOfDayToHour(float InTimeOfDay)
{
	const int32 RawHours = FMath::Clamp(FMath::FloorToInt(FMath::Max(0.0f, InTimeOfDay) / 100.0f), 0, 26);
	return RawHours % 24;
}

float UUDSC_TimeWeatherComponent::TimeOfDayToUDSScale(float HHMMTime)
{
	const float RawScale = (static_cast<float>(TimeOfDayToMinutes(HHMMTime)) / 60.0f) * 100.0f;
	const float Wrapped = FMath::Fmod(FMath::Max(0.0f, RawScale), 2400.0f);
	return Wrapped < 0.0f ? Wrapped + 2400.0f : Wrapped;
}
