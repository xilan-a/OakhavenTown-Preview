// Copyright @Cooker Dev

#include "Solvers/MGC_ShooterRules.h"

#include "Settings/MGC_DeveloperSettings.h"

FMGC_ShooterRules::FMGC_ShooterRules(const FMGC_ShooterConfig& InConfig, const TArray<FMGC_ShooterWeaponStats>& InCatalog, const TMap<int32, int32>& SeatToTeam, int32 Seed)
	: Config(InConfig)
	, SeatTeam(SeatToTeam)
	, Rng(Seed)
{
	for (const FMGC_ShooterWeaponStats& Stats : InCatalog)
	{
		Catalog.Add(Stats.WeaponId, Stats);
	}

	Score.SetNumZeroed(FMath::Max(Config.NumTeams, 2));
	ResetHp();
	StartRound();
}

void FMGC_ShooterRules::Tick(float DeltaTime)
{
	if (Phase == EMGC_ShooterPhase::MatchEnd) return;

	Time += DeltaTime;
	const float PhaseTime = Time - PhaseStart;

	switch (Phase)
	{
	case EMGC_ShooterPhase::Loadout:
	{
		// 全员提交即提前进入冻结
		bool bAllSubmitted = true;
		for (const TPair<int32, int32>& Pair : SeatTeam)
		{
			if (!Loadouts.Contains(Pair.Key))
			{
				bAllSubmitted = false;
				break;
			}
		}
		if (bAllSubmitted || PhaseTime >= Config.LoadoutSeconds)
		{
			SetPhase(EMGC_ShooterPhase::Freeze);
		}
		break;
	}
	case EMGC_ShooterPhase::Freeze:
		if (PhaseTime >= Config.FreezeSeconds)
		{
			ResetHp();
			SetPhase(EMGC_ShooterPhase::Live);
		}
		break;
	case EMGC_ShooterPhase::Live:
		ApplyRingDamage(DeltaTime);
		if (Phase == EMGC_ShooterPhase::Live && PhaseTime >= Config.RoundHardCapSeconds)
		{
			ResolveTimeout();
		}
		break;
	case EMGC_ShooterPhase::RoundEnd:
		if (PhaseTime >= Config.RoundEndSeconds)
		{
			int32 Winner = INDEX_NONE;
			for (int32 Team = 0; Team < Score.Num(); ++Team)
			{
				if (Score[Team] >= Config.RoundsToWin)
				{
					Winner = Team;
					break;
				}
			}
			if (Winner != INDEX_NONE)
			{
				SetPhase(EMGC_ShooterPhase::MatchEnd);
				OnMatchEnded.Broadcast(Winner);
			}
			else
			{
				StartRound();
			}
		}
		break;
	default:
		break;
	}
}

bool FMGC_ShooterRules::SubmitLoadout(int32 Seat, FName WeaponId)
{
	if (Phase != EMGC_ShooterPhase::Loadout || !SeatTeam.Contains(Seat)) return false;

	const FMGC_ShooterWeaponStats* Stats = Catalog.Find(WeaponId);
	if (!Stats) return false;

	// 重武器配装限制：每队最多 MaxHeavyPerTeam 把（自己已提交的不计）
	if (Stats->bHeavy)
	{
		const int32 Team = SeatTeam.FindChecked(Seat);
		if (CountTeamHeavy(Team, Seat) >= Config.MaxHeavyPerTeam) return false;
	}

	Loadouts.Add(Seat, WeaponId);
	OnLoadoutSubmitted.Broadcast(Seat, WeaponId);
	return true;
}

FName FMGC_ShooterRules::GetLoadout(int32 Seat) const
{
	if (const FName* Found = Loadouts.Find(Seat)) return *Found;
	return Config.DefaultWeaponId;
}

bool FMGC_ShooterRules::FindWeaponStats(FName WeaponId, FMGC_ShooterWeaponStats& OutStats) const
{
	if (const FMGC_ShooterWeaponStats* Found = Catalog.Find(WeaponId))
	{
		OutStats = *Found;
		return true;
	}
	return false;
}

bool FMGC_ShooterRules::ApplyDamage(int32 VictimSeat, int32 AttackerSeat, float Damage, FName WeaponId, EMGC_ShooterHitZone Zone)
{
	if (Phase != EMGC_ShooterPhase::Live || !IsAlive(VictimSeat) || Damage <= 0.f) return false;

	// 无友伤：同队且非自伤直接拒绝（派对向，避免队友矛盾）
	if (AttackerSeat >= 0 && AttackerSeat != VictimSeat &&
		TeamOf(AttackerSeat) != INDEX_NONE && TeamOf(AttackerSeat) == TeamOf(VictimSeat))
	{
		return false;
	}

	float* HpPtr = Hp.Find(VictimSeat);
	if (!HpPtr) return false;

	const float DamageScale = FMath::Max(UMGC_DeveloperSettings::GetActiveConfig().ShooterGlobalDamageScale, 0.1f);
	const float EffectiveDamage = Damage * DamageScale;

	*HpPtr = FMath::Max(0.f, *HpPtr - EffectiveDamage);
	const bool bKilled = *HpPtr <= 0.f;
	OnDamaged.Broadcast(VictimSeat, AttackerSeat, EffectiveDamage, WeaponId, *HpPtr);

	if (bKilled)
	{
		OnKilled.Broadcast(VictimSeat, AttackerSeat, WeaponId, Time);
		CheckRoundEnd();
	}
	return bKilled;
}

void FMGC_ShooterRules::SetOutsideRing(int32 Seat, bool bOutside)
{
	if (!SeatTeam.Contains(Seat)) return;
	if (bOutside)
	{
		OutsideRing.Add(Seat);
	}
	else
	{
		OutsideRing.Remove(Seat);
	}
}

void FMGC_ShooterRules::ForceKill(int32 VictimSeat, FName ReasonWeaponId)
{
	if (Phase != EMGC_ShooterPhase::Live || !IsAlive(VictimSeat)) return;
	Hp.Add(VictimSeat, 0.f);
	OnKilled.Broadcast(VictimSeat, INDEX_NONE, ReasonWeaponId, Time);
	CheckRoundEnd();
}

int32 FMGC_ShooterRules::GetAliveCount(int32 Team) const
{
	int32 Count = 0;
	for (const TPair<int32, int32>& Pair : SeatTeam)
	{
		if (Pair.Value == Team && IsAlive(Pair.Key))
		{
			++Count;
		}
	}
	return Count;
}

float FMGC_ShooterRules::GetTeamTotalHp(int32 Team) const
{
	float Total = 0.f;
	for (const TPair<int32, int32>& Pair : SeatTeam)
	{
		if (Pair.Value == Team)
		{
			Total += GetHp(Pair.Key);
		}
	}
	return Total;
}

// ---------------- 内部 ----------------

void FMGC_ShooterRules::SetPhase(EMGC_ShooterPhase NewPhase)
{
	if (Phase == NewPhase) return;
	Phase = NewPhase;
	PhaseStart = Time;
	OnPhaseChanged.Broadcast(NewPhase);
}

void FMGC_ShooterRules::StartRound()
{
	++Round;
	Loadouts.Reset();
	OutsideRing.Reset();
	ResetHp();
	SetPhase(EMGC_ShooterPhase::Loadout);
}

void FMGC_ShooterRules::ResetHp()
{
	for (const TPair<int32, int32>& Pair : SeatTeam)
	{
		Hp.Add(Pair.Key, Config.MaxHp);
	}
}

void FMGC_ShooterRules::CheckRoundEnd()
{
	if (Phase != EMGC_ShooterPhase::Live || bDeferRoundEndCheck) return;

	TSet<int32> ParticipatingTeams;
	for (const TPair<int32, int32>& Pair : SeatTeam)
	{
		ParticipatingTeams.Add(Pair.Value);
	}

	const auto IsTeamAlive = [this](int32 Team)
	{
		for (const TPair<int32, int32>& Pair : SeatTeam)
		{
			if (Pair.Value == Team && IsAlive(Pair.Key)) return true;
		}
		return false;
	};

	// 遍历全部队伍（NumTeams 配置允许 2..4）：0 个存活队 → 平局；1 个 → 该队胜；≥2 个 → 继续
	int32 SoleAliveTeam = INDEX_NONE;
	for (int32 Team = 0; Team < Score.Num(); ++Team)
	{
		if (!IsTeamAlive(Team)) continue;
		if (SoleAliveTeam != INDEX_NONE) return; // 多队存活，回合继续
		SoleAliveTeam = Team;
	}

	// 单队/单人练习模式：存活期间继续战斗，直到超时或全灭才结束回合
	if (ParticipatingTeams.Num() < 2 && SoleAliveTeam != INDEX_NONE) return;

	// 双方同时团灭（同帧互杀）→ 平局（SoleAliveTeam == INDEX_NONE）
	EndRound(SoleAliveTeam);
}

void FMGC_ShooterRules::ResolveTimeout()
{
	float BestHp = -1.f;
	int32 Winner = INDEX_NONE;
	bool bTie = false;
	for (int32 Team = 0; Team < Score.Num(); ++Team)
	{
		const float Total = GetTeamTotalHp(Team);
		if (Total > BestHp + KINDA_SMALL_NUMBER)
		{
			BestHp = Total;
			Winner = Team;
			bTie = false;
		}
		else if (FMath::Abs(Total - BestHp) <= KINDA_SMALL_NUMBER)
		{
			bTie = true;
		}
	}
	EndRound(bTie ? INDEX_NONE : Winner);
}

void FMGC_ShooterRules::EndRound(int32 WinnerTeam)
{
	if (WinnerTeam >= 0 && Score.IsValidIndex(WinnerTeam))
	{
		++Score[WinnerTeam];
	}
	SetPhase(EMGC_ShooterPhase::RoundEnd);
	OnRoundEnded.Broadcast(WinnerTeam);
}

void FMGC_ShooterRules::ApplyRingDamage(float DeltaTime)
{
	if (!UMGC_DeveloperSettings::GetActiveConfig().bEnableShooterShrinkRing) return;
	const float Dps = Config.RingDps(GetPhaseTime());
	if (Dps <= 0.f || OutsideRing.IsEmpty()) return;

	// 同帧圈外伤害原子结算：全部结算后统一判回合结束（同帧团灭 → 平局）
	TArray<int32> OutsideList = OutsideRing.Array();
	bDeferRoundEndCheck = true;
	for (const int32 Seat : OutsideList)
	{
		if (Phase != EMGC_ShooterPhase::Live || !IsAlive(Seat)) continue;
		ApplyDamage(Seat, INDEX_NONE, Dps * DeltaTime, TEXT("ring"));
	}
	bDeferRoundEndCheck = false;
	CheckRoundEnd();
}

int32 FMGC_ShooterRules::CountTeamHeavy(int32 Team, int32 ExceptSeat) const
{
	int32 Count = 0;
	for (const TPair<int32, FName>& Pair : Loadouts)
	{
		if (Pair.Key == ExceptSeat || TeamOf(Pair.Key) != Team) continue;
		if (const FMGC_ShooterWeaponStats* Stats = Catalog.Find(Pair.Value); Stats && Stats->bHeavy)
		{
			++Count;
		}
	}
	return Count;
}
