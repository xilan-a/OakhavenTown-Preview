// Copyright @Cooker Dev

#include "Actors/MGC_SDGameMode.h"

#include "Actors/MGC_PlayerStateBase.h"
#include "Actors/MGC_RoomState.h"
#include "Actors/MGC_SDCharacter.h"
#include "Actors/MGC_SDGameState.h"
#include "Actors/MGC_SDInteractiveActors.h"
#include "Actors/MGC_SDPlayerController.h"
#include "Actors/MGC_SDPlayerState.h"
#include "Settings/MGC_DeveloperSettings.h"
#include "Settings/MGC_MinigameSettings.h"
#include "Modules/MGC_SDSettingSection.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"

AMGC_SDGameMode::AMGC_SDGameMode()
{
	PrimaryActorTick.bCanEverTick = true;
	GameStateClass = AMGC_SDGameState::StaticClass();
	PlayerStateClass = AMGC_SDPlayerState::StaticClass();
	PlayerControllerClass = AMGC_SDPlayerController::StaticClass();
	DefaultPawnClass = AMGC_SDCharacter::StaticClass();

	// 太空狼人杀：8 席位，4 人起局
	DefaultSeats = 8;
	MinPlayersToStart = 4;
	bRequireAllReady = true;
}

void AMGC_SDGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	Super::InitGame(MapName, Options, ErrorMessage);

	ParseOptions(Options, FMath::Max(MinPlayersToStart, 1));
	LoadSettings(Options);

	Section = LoadedSettings ? LoadedSettings->FindSection<UMGC_SDSettingSection>() : nullptr;
	if (Section)
	{
		EffectiveConfig = Section->Config;
		NumTaskStations = Section->NumTaskStations;
		TaskRingRadius = Section->TaskRingRadius;
		MeetingRingRadius = Section->MeetingRingRadius;
		MoveSpeed = Section->MoveSpeed;
		TaskHoldSeconds = Section->TaskHoldSeconds;
	}
	MoveSpeed *= FMath::Max(UMGC_DeveloperSettings::GetActiveConfig().SDMoveSpeedScale, 0.1f);

	if (EffectiveConfig.TasksPerCrew > NumTaskStations)
	{
		UE_LOG(LogTemp, Warning,
			TEXT("[MGC][SD] TasksPerCrew(%d) > NumTaskStations(%d)：任务清单尾部将无站点可达，已收敛 TasksPerCrew=%d"),
			EffectiveConfig.TasksPerCrew, NumTaskStations, NumTaskStations);
		EffectiveConfig.TasksPerCrew = FMath::Max(NumTaskStations, 0);
	}

	UE_LOG(LogTemp, Log, TEXT("[MGC][SD] 比赛配置就绪（设置来源 %s，任务点 %d，内鬼规则 ≤%d人1名/≥%d人2名）"),
		LoadedSettings ? *LoadedSettings->GetName() : TEXT("内置默认"),
		NumTaskStations,
		FMath::Max(EffectiveConfig.TwoImpostorMinPlayers - 1, 1),
		EffectiveConfig.TwoImpostorMinPlayers);
}

bool AMGC_SDGameMode::CanAutoStartMatch() const
{
	return Super::CanAutoStartMatch() && !Rules;
}

void AMGC_SDGameMode::HandleMatchHasStarted()
{
	bAutoStartPending = false;
	AutoStartDeadline = -1.f;

	Super::HandleMatchHasStarted();
	if (!HasAuthority()) return;

	SetupMatch();
}

// ---------------- 开局搭建 ----------------

void AMGC_SDGameMode::SetupMatch()
{
	TArray<int32> Seated;
	if (RoomPtr.IsValid())
	{
		for (int32 Seat = 0; Seat < RoomPtr->Seats.Num(); ++Seat)
		{
			const FMGC_PlayerSlot& Slot = RoomPtr->Seats[Seat];
			if (Slot.State == EMGC_PlayerSlotState::Occupied || Slot.State == EMGC_PlayerSlotState::Ready)
			{
				Seated.Add(Seat);
			}
		}
	}

	Rules = MakeUnique<FMGC_SDRules>(EffectiveConfig, Seated, FMath::Rand());
	Rules->OnPhaseChanged.AddUObject(this, &AMGC_SDGameMode::HandlePhaseChanged);
	Rules->OnPlayerKilled.AddUObject(this, &AMGC_SDGameMode::HandlePlayerKilled);
	Rules->OnPlayerEjected.AddUObject(this, &AMGC_SDGameMode::HandlePlayerEjected);
	Rules->OnMeetingStarted.AddUObject(this, &AMGC_SDGameMode::HandleMeetingStarted);
	Rules->OnVoteResolved.AddUObject(this, &AMGC_SDGameMode::HandleVoteResolved);
	Rules->OnFinished.AddUObject(this, &AMGC_SDGameMode::HandleSDFinished);

	// 身份下发（安全铁律：仅 COND_OwnerOnly 两条通路；船员的同伙名单恒为空数组）
	for (const int32 Seat : Seated)
	{
		if (AMGC_SDPlayerState* PS = FindPlayerStateForSeat(Seat))
		{
			PS->SetSecretRole(Rules->GetRole(Seat));
			PS->SetKnownImpostors(
				Rules->GetRole(Seat) == EMGC_SDRole::Impostor ? Rules->GetImpostorSeats() : TArray<int32>());
		}
	}

	SpawnStations();
	for (const int32 Seat : Seated)
	{
		SyncPlayerTaskStations(Seat);
	}

	if (AMGC_SDGameState* SDGS = GetGameState<AMGC_SDGameState>())
	{
		const float Now = Rules->GetTime();
		SDGS->SetSDPhase(Rules->GetPhase(), Now, Now);
		SDGS->SyncTaskProgress(Rules->GetTaskProgress(), Rules->GetTotalTasksTarget());
		SDGS->SetConfiguredMoveSpeed(MoveSpeed);
	}

	SetSeatedMaxWalkSpeed(MoveSpeed);

	UE_LOG(LogTemp, Log, TEXT("[MGC][SD] 规则层初始化：%d 名玩家，任务总目标 %d，任务点 %d 个"),
		Seated.Num(), Rules->GetTotalTasksTarget(), TaskStations.Num());
}

void AMGC_SDGameMode::SpawnStations()
{
	UWorld* World = GetWorld();
	if (!World) return;

	FActorSpawnParameters Params;
	Params.ObjectFlags |= RF_Transient;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	TaskStations.Reset();
	const int32 NumStations = FMath::Max(NumTaskStations, 1);
	const float StepRadians = UE_TWO_PI / static_cast<float>(NumStations);
	for (int32 Index = 0; Index < NumStations; ++Index)
	{
		const float Angle = StepRadians * static_cast<float>(Index);
		const FVector Position(FMath::Cos(Angle) * TaskRingRadius, FMath::Sin(Angle) * TaskRingRadius, 0.f);
		const FRotator Facing(0.f, FMath::RadiansToDegrees(Angle) + 180.f, 0.f);

		AMGC_SDTaskStation* Station = World->SpawnActor<AMGC_SDTaskStation>(Position, Facing, Params);
		if (!Station) continue;

		Station->HoldSeconds = TaskHoldSeconds;
		Station->SetTaskId(Index);
		Station->OnStationCompleted.AddDynamic(this, &AMGC_SDGameMode::HandleStationCompleted);
		TaskStations.Add(Station);
	}

	EmergencyButton = World->SpawnActor<AMGC_SDEmergencyButton>(FVector::ZeroVector, FRotator::ZeroRotator, Params);
	if (EmergencyButton)
	{
		EmergencyButton->OnEmergencyButtonPressed.AddDynamic(this, &AMGC_SDGameMode::HandleEmergencyPressed);
	}

	ReactorStation = World->SpawnActor<AMGC_SDReactorStation>(
		FVector(TaskRingRadius * 0.5f, 0.f, 0.f), FRotator::ZeroRotator, Params);
	if (ReactorStation)
	{
		ReactorStation->OnReactorFixAttempted.AddDynamic(this, &AMGC_SDGameMode::HandleReactorFixAttempted);
	}
}

void AMGC_SDGameMode::SyncPlayerTaskStations(int32 Seat)
{
	AMGC_SDPlayerState* PS = FindPlayerStateForSeat(Seat);
	if (!PS || !Rules) return;

	if (Rules->GetRole(Seat) != EMGC_SDRole::Crewmate)
	{
		PS->SetPendingTaskStations(TArray<int32>());
		return;
	}

	const int32 NumStations = FMath::Max(TaskStations.Num(), FMath::Max(NumTaskStations, 1));
	const TArray<int32> Assigned = Rules->GetAssignedTasks(Seat);
	TArray<int32> Pending;
	for (int32 Index = 0; Index < Assigned.Num(); ++Index)
	{
		if (!Rules->IsTaskCompleted(Seat, Assigned[Index]))
		{
			Pending.AddUnique((Seat * 3 + Index) % NumStations);
		}
	}
	PS->SetPendingTaskStations(Pending);
}

// ---------------- 席位寻址 ----------------

AMGC_SDPlayerState* AMGC_SDGameMode::FindPlayerStateForSeat(int32 Seat) const
{
	return GetPlayerStateAtSeat<AMGC_SDPlayerState>(Seat);
}

AMGC_SDCharacter* AMGC_SDGameMode::FindCharacterForSeat(int32 Seat) const
{
	UWorld* World = GetWorld();
	if (!World) return nullptr;

	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* PC = It->Get();
		const AMGC_SDPlayerState* PS = PC ? Cast<AMGC_SDPlayerState>(PC->PlayerState) : nullptr;
		if (PS && PS->SeatIndex == Seat)
		{
			return Cast<AMGC_SDCharacter>(PC->GetPawn());
		}
	}
	return nullptr;
}

// ---------------- 客户端意图入口 ----------------

bool AMGC_SDGameMode::SubmitKill(int32 Seat)
{
	if (!Rules || !RoomPtr.IsValid() ||
		Rules->GetPhase() != EMGC_SDPhase::FreeRoam ||
		!Rules->IsAlive(Seat) ||
		Rules->GetRole(Seat) != EMGC_SDRole::Impostor)
	{
		return false;
	}

	const AMGC_SDCharacter* KillerChar = FindCharacterForSeat(Seat);
	if (!KillerChar) return false;

	int32 BestVictimSeat = INDEX_NONE;
	float BestDistSq = FMath::Square(KillRangeCm);
	for (int32 Other = 0; Other < RoomPtr->Seats.Num(); ++Other)
	{
		if (Other == Seat || !Rules->IsAlive(Other) || Rules->GetRole(Other) != EMGC_SDRole::Crewmate) continue;
		const AMGC_SDCharacter* VictimChar = FindCharacterForSeat(Other);
		if (!VictimChar || VictimChar->IsSDGhost()) continue;

		const float DistSq = FVector::DistSquared(KillerChar->GetActorLocation(), VictimChar->GetActorLocation());
		if (DistSq <= BestDistSq)
		{
			BestDistSq = DistSq;
			BestVictimSeat = Other;
		}
	}

	if (BestVictimSeat == INDEX_NONE) return false;
	return Rules->TryKill(Seat, BestVictimSeat);
}

bool AMGC_SDGameMode::SubmitVote(int32 Seat, int32 TargetSeat)
{
	if (!Rules || !RoomPtr.IsValid() || !RoomPtr->Seats.IsValidIndex(Seat)) return false;
	if (RoomPtr->Seats[Seat].State == EMGC_PlayerSlotState::Disconnected) return false;
	if (!FindCharacterForSeat(Seat)) return false;

	return Rules->CastVote(Seat, TargetSeat);
}

bool AMGC_SDGameMode::SubmitTask(int32 Seat, int32 StationId)
{
	if (!Rules || StationId < 0) return false;

	const TArray<int32> Assigned = Rules->GetAssignedTasks(Seat);
	if (Assigned.Num() == 0) return false;

	const int32 NumStations = FMath::Max(TaskStations.Num(), FMath::Max(NumTaskStations, 1));
	const int32 TargetStation = StationId % NumStations;
	int32 TaskToComplete = INDEX_NONE;
	for (int32 Index = 0; Index < Assigned.Num(); ++Index)
	{
		const int32 ExpectedStation = (Seat * 3 + Index) % NumStations;
		if (ExpectedStation == TargetStation && !Rules->IsTaskCompleted(Seat, Assigned[Index]))
		{
			TaskToComplete = Assigned[Index];
			break;
		}
	}

	if (TaskToComplete == INDEX_NONE) return false;
	if (!Rules->CompleteTask(Seat, TaskToComplete)) return false;

	if (AMGC_SDPlayerState* PS = FindPlayerStateForSeat(Seat))
	{
		PS->AddCompletedTask();
	}
	SyncPlayerTaskStations(Seat);
	return true;
}

bool AMGC_SDGameMode::SubmitEmergency(int32 Seat)
{
	if (!UMGC_DeveloperSettings::GetActiveConfig().bEnableSDEmergencyMeetings) return false;
	if (!Rules) return false;

	int32* Found = EmergencyUsesLeft.Find(Seat);
	const int32 Remaining = Found ? *Found : FMath::Max(EffectiveConfig.EmergencyButtonUsesPerPlayer, 0);
	if (Remaining <= 0)
	{
		UE_LOG(LogTemp, Log, TEXT("[MGC][SD] 席位 %d 紧急按钮次数已用尽"), Seat);
		return false;
	}

	if (!Rules->StartMeeting(Seat, INDEX_NONE)) return false;
	EmergencyUsesLeft.Add(Seat, Remaining - 1);
	return true;
}

bool AMGC_SDGameMode::SubmitReactorFix(int32 Seat)
{
	return Rules ? Rules->FixSabotage(Seat) : false;
}

bool AMGC_SDGameMode::SubmitReport(int32 Seat, int32 VictimSeat)
{
	return Rules ? Rules->StartMeeting(Seat, VictimSeat) : false;
}

bool AMGC_SDGameMode::SubmitSabotage(int32 Seat)
{
	return Rules ? Rules->TriggerSabotage(Seat) : false;
}

// ---------------- 规则事件桥（仅服务端） ----------------

void AMGC_SDGameMode::HandlePhaseChanged(EMGC_SDPhase NewPhase)
{
	AMGC_SDGameState* SDGS = GetGameState<AMGC_SDGameState>();
	if (!Rules || !SDGS) return;

	const float PhaseStart = Rules->GetTime();
	const float PhaseEnd = PhaseStart + Rules->GetPhaseTimeRemaining();
	SDGS->SetSDPhase(NewPhase, PhaseStart, PhaseEnd);

	if (NewPhase == EMGC_SDPhase::FreeRoam || NewPhase == EMGC_SDPhase::Finished)
	{
		SetSeatedMaxWalkSpeed(MoveSpeed);
	}
}

void AMGC_SDGameMode::HandlePlayerKilled(int32 VictimSeat, int32 KillerSeat)
{
	UWorld* World = GetWorld();
	if (!World) return;
	UE_LOG(LogTemp, Log, TEXT("[MGC][SD] 席位 %d 被席位 %d 击杀"), VictimSeat, KillerSeat);

	FActorSpawnParameters Params;
	Params.ObjectFlags |= RF_Transient;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	const AMGC_SDCharacter* VictimChar = FindCharacterForSeat(VictimSeat);
	const FVector CorpseLocation = VictimChar ? VictimChar->GetActorLocation() : FVector::ZeroVector;
	if (AMGC_SDCorpseActor* Corpse = World->SpawnActor<AMGC_SDCorpseActor>(CorpseLocation, FRotator::ZeroRotator, Params))
	{
		Corpse->VictimSeat = VictimSeat;
		Corpse->OnCorpseReported.AddDynamic(this, &AMGC_SDGameMode::HandleCorpseReported);
		Corpses.Add(Corpse);
	}

	if (AMGC_SDPlayerState* PS = FindPlayerStateForSeat(VictimSeat))
	{
		PS->SetGhost(true);
	}
	if (AMGC_SDCharacter* Char = FindCharacterForSeat(VictimSeat))
	{
		Char->ApplyGhostVisuals(true);
	}
}

void AMGC_SDGameMode::HandlePlayerEjected(int32 Seat)
{
	UE_LOG(LogTemp, Log, TEXT("[MGC][SD] 席位 %d 被放逐"), Seat);

	if (AMGC_SDPlayerState* PS = FindPlayerStateForSeat(Seat))
	{
		PS->SetGhost(true);
	}
	if (AMGC_SDCharacter* Char = FindCharacterForSeat(Seat))
	{
		Char->ApplyGhostVisuals(true);
	}
}

void AMGC_SDGameMode::HandleMeetingStarted(int32 CallerSeat, int32 ReportedCorpseSeat)
{
	UE_LOG(LogTemp, Log, TEXT("[MGC][SD] 会议开始（召集席位 %d，报告尸体席位 %d）"), CallerSeat, ReportedCorpseSeat);

	if (AMGC_SDGameState* SDGS = GetGameState<AMGC_SDGameState>())
	{
		SDGS->ClearRevealedVotes();
	}

	GatherAlivePawnsToMeetingRing();
	DestroyAllCorpses();
}

void AMGC_SDGameMode::HandleVoteResolved(int32 EjectedSeat)
{
	AMGC_SDGameState* SDGS = GetGameState<AMGC_SDGameState>();
	if (Rules && SDGS)
	{
		SDGS->PublishVotes(Rules->GetVotes(), EjectedSeat);
	}
}

void AMGC_SDGameMode::HandleSDFinished(EMGC_SDWinner Winner)
{
	if (bResultSettled || !Rules || !RoomPtr.IsValid()) return;
	bResultSettled = true;

	if (AMGC_SDGameState* SDGS = GetGameState<AMGC_SDGameState>())
	{
		SDGS->SetWinner(Winner);
	}

	UE_LOG(LogTemp, Log, TEXT("[MGC][SD] 比赛结束，胜方：%s"),
		Winner == EMGC_SDWinner::Crew ? TEXT("船员") : TEXT("内鬼"));

	FMGC_MatchResult Result;
	Result.Outcome = EMGC_MatchOutcome::Completed;

	for (int32 Seat = 0; Seat < RoomPtr->Seats.Num(); ++Seat)
	{
		const FMGC_PlayerSlot& Slot = RoomPtr->Seats[Seat];
		if (Slot.State != EMGC_PlayerSlotState::Occupied && Slot.State != EMGC_PlayerSlotState::Ready) continue;

		const bool bOnWinningSide = (Winner == EMGC_SDWinner::Crew)
			? Rules->GetRole(Seat) == EMGC_SDRole::Crewmate
			: Rules->GetRole(Seat) == EMGC_SDRole::Impostor;

		FMGC_PlayerResult Entry;
		Entry.Player = RoomPtr->GetPlayerAtSeat(Seat);
		Entry.SeatIndex = Seat;
		Entry.Rank = bOnWinningSide ? 1 : 2;
		Entry.Score = bOnWinningSide ? 100 : 0;
		Entry.bWinner = bOnWinningSide;
		Result.PlayerResults.Add(Entry);
	}

	SettleMatch(Result);
}

// ---------------- 交互物回调 ----------------

void AMGC_SDGameMode::HandleStationCompleted(AMGC_SDTaskStation* Station, int32 SeatIndex)
{
	if (Station && SeatIndex != INDEX_NONE)
	{
		SubmitTask(SeatIndex, Station->TaskId);
	}
}

void AMGC_SDGameMode::HandleCorpseReported(int32 ReporterSeat, int32 VictimSeat)
{
	SubmitReport(ReporterSeat, VictimSeat);
}

void AMGC_SDGameMode::HandleEmergencyPressed(int32 SeatIndex)
{
	SubmitEmergency(SeatIndex);
}

void AMGC_SDGameMode::HandleReactorFixAttempted(int32 SeatIndex)
{
	SubmitReactorFix(SeatIndex);
}

// ---------------- 表现桥 ----------------

void AMGC_SDGameMode::GatherAlivePawnsToMeetingRing()
{
	if (!Rules) return;

	TArray<AMGC_SDCharacter*> AliveChars;
	if (RoomPtr.IsValid())
	{
		for (int32 Seat = 0; Seat < RoomPtr->Seats.Num(); ++Seat)
		{
			if (!Rules->IsAlive(Seat)) continue;
			if (AMGC_SDCharacter* Char = FindCharacterForSeat(Seat))
			{
				AliveChars.Add(Char);
			}
		}
	}

	const int32 Num = AliveChars.Num();
	for (int32 Index = 0; Index < Num; ++Index)
	{
		const float Angle = (UE_TWO_PI * static_cast<float>(Index)) / static_cast<float>(FMath::Max(Num, 1));
		const FVector Position(
			FMath::Cos(Angle) * MeetingRingRadius,
			FMath::Sin(Angle) * MeetingRingRadius,
			98.f);
		const FRotator Facing(0.f, FMath::RadiansToDegrees(Angle) + 180.f, 0.f);

		AliveChars[Index]->SetActorLocationAndRotation(Position, Facing);
		if (AController* Controller = AliveChars[Index]->GetController())
		{
			Controller->SetControlRotation(Facing);
			if (APlayerController* PC = Cast<APlayerController>(Controller))
			{
				PC->ClientSetRotation(Facing, true);
			}
		}
	}

	SetSeatedMaxWalkSpeed(0.f);
}

void AMGC_SDGameMode::SetSeatedMaxWalkSpeed(float InSpeed)
{
	if (!RoomPtr.IsValid()) return;
	for (int32 Seat = 0; Seat < RoomPtr->Seats.Num(); ++Seat)
	{
		if (AMGC_SDCharacter* Char = FindCharacterForSeat(Seat))
		{
			Char->SetMaxWalkSpeed(InSpeed);
		}
	}
}

void AMGC_SDGameMode::DestroyAllCorpses()
{
	for (const TObjectPtr<AMGC_SDCorpseActor>& Corpse : Corpses)
	{
		if (Corpse) Corpse->Destroy();
	}
	Corpses.Reset();
}

// ---------------- 主循环 ----------------

void AMGC_SDGameMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!HasAuthority()) return;

	TickAutoStartTimeout();

	if (!Rules) return;

	Rules->Tick(DeltaSeconds);

	AMGC_SDGameState* SDGS = GetGameState<AMGC_SDGameState>();
	if (!SDGS) return;

	SDGS->SyncMatchClock(Rules->GetTime());
	SDGS->SyncTaskProgress(Rules->GetTaskProgress(), Rules->GetTotalTasksTarget());
	SDGS->SetSabotage(
		Rules->IsSabotageActive(),
		Rules->GetTime() + Rules->GetSabotageTimeRemaining());

	SDGS->SyncVotesCast(
		Rules->GetPhase() == EMGC_SDPhase::Voting ? Rules->GetVotes().Num() : 0);

	if (RoomPtr.IsValid())
	{
		for (int32 Seat = 0; Seat < RoomPtr->Seats.Num(); ++Seat)
		{
			if (AMGC_SDPlayerState* PS = FindPlayerStateForSeat(Seat))
			{
				PS->SetKillCd(Rules->GetKillCooldownRemaining(Seat));
			}
		}
	}
}

void AMGC_SDGameMode::HandleSeatReleased(int32 SeatIndex)
{
	Super::HandleSeatReleased(SeatIndex);

	if (Rules && RoomPtr.IsValid())
	{
		Rules->RemoveSeat(SeatIndex);
	}

	if (AMGC_SDPlayerState* PS = FindPlayerStateForSeat(SeatIndex))
	{
		PS->SetGhost(true);
	}
	if (AMGC_SDCharacter* Char = FindCharacterForSeat(SeatIndex))
	{
		Char->SetActorHiddenInGame(true);
	}

	UE_LOG(LogTemp, Log, TEXT("[MGC][SD] 席位 %d 断线宽限到期，座位已释放并永久离场"), SeatIndex);
}
