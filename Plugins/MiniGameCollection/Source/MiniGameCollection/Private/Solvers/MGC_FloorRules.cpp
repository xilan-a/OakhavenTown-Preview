// Copyright @Cooker Dev

#include "Solvers/MGC_FloorRules.h"

#include "Math/UnrealMathUtility.h"
#include "Settings/MGC_DeveloperSettings.h"

FMGC_FloorRules::FMGC_FloorRules(const FMGC_FloorConfig& InConfig, int32 TileCount, const TArray<int32>& PlayerIds, int32 Seed)
	: Config(InConfig)
	, Rng(Seed)
{
	Tiles.Init(FMGC_TileTimeline(), FMath::Max(TileCount, 0));
	for (const int32 PlayerId : PlayerIds)
	{
		Alive.Add(PlayerId);
	}
	TotalPlayers = Alive.Num();
	SetPhase(EMGC_FloorPhase::Countdown);
}

void FMGC_FloorRules::Tick(float DeltaTime)
{
	if (Phase == EMGC_FloorPhase::Finished) return;

	Time += DeltaTime;

	switch (Phase)
	{
	case EMGC_FloorPhase::Countdown:
		if (Time - PhaseStart >= Config.Countdown)
		{
			SetPhase(EMGC_FloorPhase::Playing);
		}
		break;

	case EMGC_FloorPhase::Playing:
		if (UMGC_DeveloperSettings::GetActiveConfig().bEnableFloorSuddenDeath && Time - PhaseStart > Config.MaxMatchTime)
		{
			TickSuddenDeath();
		}
		break;

	default:
		break;
	}
}

bool FMGC_FloorRules::ReportStep(int32 PlayerId, int32 TileId)
{
	if (Phase != EMGC_FloorPhase::Playing) return false;
	if (!Alive.Contains(PlayerId)) return false;
	if (!Tiles.IsValidIndex(TileId) || Tiles[TileId].IsTriggered()) return false;

	// 宽限期内不触发
	if (Time - PhaseStart < Config.GracePeriod) return false;

	TriggerTile(TileId);
	return true;
}

void FMGC_FloorRules::ReportFell(int32 PlayerId)
{
	if (Phase != EMGC_FloorPhase::Playing || !Alive.Contains(PlayerId)) return;
	EliminateGroup(TArray<int32> { PlayerId });
}

void FMGC_FloorRules::ReportFellMany(const TArray<int32>& PlayerIds)
{
	if (Phase != EMGC_FloorPhase::Playing) return;

	TArray<int32> Valid;
	for (const int32 PlayerId : PlayerIds)
	{
		if (Alive.Contains(PlayerId))
		{
			Valid.Add(PlayerId);
		}
	}
	if (Valid.Num() > 0)
	{
		EliminateGroup(Valid);
	}
}

EMGC_TileState FMGC_FloorRules::GetTileState(int32 TileId) const
{
	return Tiles.IsValidIndex(TileId)
		? Tiles[TileId].Evaluate(Time, Config.WarnRatio, Config.FallDuration)
		: EMGC_TileState::Idle;
}

int32 FMGC_FloorRules::GetTriggeredCount() const
{
	int32 Count = 0;
	for (const FMGC_TileTimeline& Tile : Tiles)
	{
		if (Tile.IsTriggered())
		{
			++Count;
		}
	}
	return Count;
}

// ---------------- 内部 ----------------

void FMGC_FloorRules::TriggerTile(int32 TileId)
{
	const float DelayScale = FMath::Max(UMGC_DeveloperSettings::GetActiveConfig().FloorTileVanishDelayScale, 0.1f);
	const float Delay = Config.GetDelay(Alive.Num(), TotalPlayers) * DelayScale;
	FMGC_TileTimeline NewTimeline;
	NewTimeline.TriggerTime = Time;
	NewTimeline.Delay = Delay;
	Tiles[TileId] = NewTimeline;
	OnTileTriggered.Broadcast(TileId, Time, Delay);
}

void FMGC_FloorRules::TickSuddenDeath()
{
	if (Time - LastSuddenDeath < Config.SuddenDeathInterval) return;
	LastSuddenDeath = Time;

	// 随机强制触发一块未触发地砖，防止拖局
	TArray<int32> Candidates;
	Candidates.Reserve(Tiles.Num());
	for (int32 Index = 0; Index < Tiles.Num(); ++Index)
	{
		if (!Tiles[Index].IsTriggered())
		{
			Candidates.Add(Index);
		}
	}
	if (Candidates.Num() > 0)
	{
		TriggerTile(Candidates[Rng.RandHelper(Candidates.Num())]);
	}
}

void FMGC_FloorRules::EliminateGroup(const TArray<int32>& Group)
{
	for (const int32 PlayerId : Group)
	{
		Alive.Remove(PlayerId);
		OnPlayerEliminated.Broadcast(PlayerId, Time);
	}
	EliminationOrder.Add(Group);

	if (Alive.Num() <= 1)
	{
		Finish();
	}
}

void FMGC_FloorRules::Finish()
{
	// 最后存活者为第 1 名，淘汰越晚名次越靠前
	TArray<TArray<int32>> Ranking;
	if (Alive.Num() == 1)
	{
		Ranking.Add(Alive.Array());
	}
	for (int32 Index = EliminationOrder.Num() - 1; Index >= 0; --Index)
	{
		Ranking.Add(EliminationOrder[Index]);
	}

	SetPhase(EMGC_FloorPhase::Finished);
	OnFinished.Broadcast(Ranking);
}

void FMGC_FloorRules::SetPhase(EMGC_FloorPhase NewPhase)
{
	Phase = NewPhase;
	PhaseStart = Time;
	OnPhaseChanged.Broadcast(NewPhase);
}
