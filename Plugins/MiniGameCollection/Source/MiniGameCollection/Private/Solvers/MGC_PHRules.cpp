// Copyright @Cooker Dev

#include "Solvers/MGC_PHRules.h"

#include "Math/UnrealMathUtility.h"
#include "Settings/MGC_DeveloperSettings.h"

FMGC_PHRules::FMGC_PHRules(const FMGC_PHConfig& InConfig, const TMap<int32, int32>& SeatToTeam, int32 Seed)
	: Config(InConfig)
	, SeatTeam(SeatToTeam)
	, Rng(Seed)
{
	// 每席位按队伍初始化血量：猎人 HunterMaxHp，伪装者 PropInitialMaxHp
	for (const TPair<int32, int32>& Pair : SeatTeam)
	{
		const float SeatMaxHp = (Pair.Value == TeamHunter) ? Config.HunterMaxHp : Config.PropInitialMaxHp;
		MaxHp.Add(Pair.Key, SeatMaxHp);
		Hp.Add(Pair.Key, SeatMaxHp);
	}
	SetPhase(EMGC_PHPhase::Hiding);
}

void FMGC_PHRules::Tick(float DeltaTime)
{
	if (Phase == EMGC_PHPhase::Finished) return;

	Time += DeltaTime;

	if (Phase == EMGC_PHPhase::Hiding)
	{
		if (Time - PhaseStart >= Config.HidingSeconds)
		{
			SetPhase(EMGC_PHPhase::Hunting);
			// 进入 Hunting 后首个口哨点
			NextWhistleTime = Time + Config.WhistleIntervalSeconds;
			CheckWin();
		}
		return;
	}

	// ---------- Hunting ----------

	// 口哨按周期触发；恰好落在猎杀期终点（PhaseEnd）的那次不吹——该时刻比赛已结束。
	// 同一 Tick 跨过多个口哨点时逐点补广播；周期非法（<=0）时禁用口哨，避免死循环。
	const float PhaseEnd = PhaseStart + Config.HuntingSeconds;
	if (UMGC_DeveloperSettings::GetActiveConfig().bEnablePropHuntWhistle && Config.WhistleIntervalSeconds > 0.f)
	{
		while (NextWhistleTime < PhaseEnd && Time >= NextWhistleTime)
		{
			OnWhistleTriggered.Broadcast(CollectAliveProps());
			NextWhistleTime += Config.WhistleIntervalSeconds;
		}
	}

	// 猎杀期倒计时归零：伪装者存活到底 → 伪装者胜
	if (Time - PhaseStart >= Config.HuntingSeconds)
	{
		Winner = EMGC_PHWinner::Props;
		Finish();
	}
}

bool FMGC_PHRules::ApplyPropDamage(int32 VictimSeat, int32 AttackerSeat, float Damage)
{
	if (Phase == EMGC_PHPhase::Finished || Damage <= 0.f) return false;
	if (!Hp.Contains(VictimSeat) || !IsAlive(VictimSeat)) return false;
	// Victim 须为伪装者、Attacker 须为猎人（未知席位 TeamOf=INDEX_NONE 自然拒绝）
	if (TeamOf(VictimSeat) != TeamProp || TeamOf(AttackerSeat) != TeamHunter) return false;

	float& HpRef = Hp.FindChecked(VictimSeat);
	HpRef = FMath::Max(0.f, HpRef - Damage);
	const bool bKilled = HpRef <= 0.f;
	if (bKilled)
	{
		OnSeatKilled.Broadcast(VictimSeat, AttackerSeat);
		CheckWin();
	}
	return true;
}

bool FMGC_PHRules::ApplyHunterPenalty(int32 HunterSeat, float PenaltyHp)
{
	if (!UMGC_DeveloperSettings::GetActiveConfig().bEnablePropHuntMissPenalty) return false;
	if (Phase == EMGC_PHPhase::Finished || PenaltyHp <= 0.f) return false;
	if (!Hp.Contains(HunterSeat) || !IsAlive(HunterSeat) || TeamOf(HunterSeat) != TeamHunter) return false;

	float& HpRef = Hp.FindChecked(HunterSeat);
	HpRef = FMath::Max(0.f, HpRef - PenaltyHp);
	const bool bKilled = HpRef <= 0.f;
	if (bKilled)
	{
		// 误射自伤致死：KillerSeat=自身席位
		OnSeatKilled.Broadcast(HunterSeat, HunterSeat);
		CheckWin();
	}
	return true;
}

bool FMGC_PHRules::UpdatePropMaxHp(int32 Seat, float NewMaxHp)
{
	if (Phase == EMGC_PHPhase::Finished || !IsAlive(Seat) || TeamOf(Seat) != TeamProp) return false;

	const float ClampedMaxHp = FMath::Clamp(NewMaxHp, Config.MinPropHp, Config.MaxPropHp);
	const float OldMaxHp = MaxHp.FindChecked(Seat);
	if (OldMaxHp <= 0.f) return false;

	// 按当前血量百分比折算保持
	const float Ratio = Hp.FindChecked(Seat) / OldMaxHp;
	MaxHp[Seat] = ClampedMaxHp;
	Hp[Seat] = FMath::Clamp(ClampedMaxHp * Ratio, 0.f, ClampedMaxHp);
	return true;
}

void FMGC_PHRules::KillSeat(int32 Seat)
{
	if (Phase == EMGC_PHPhase::Finished || !IsAlive(Seat)) return;
	Hp[Seat] = 0.f;
	// 环境淘汰：KillerSeat=INDEX_NONE
	OnSeatKilled.Broadcast(Seat, INDEX_NONE);
	CheckWin();
}

void FMGC_PHRules::CheckWin()
{
	if (Phase == EMGC_PHPhase::Finished) return;
	if (GetAliveProps() == 0)
	{
		Winner = EMGC_PHWinner::Hunters;
		Finish();
	}
	else if (GetAliveHunters() == 0)
	{
		Winner = EMGC_PHWinner::Props;
		Finish();
	}
}

float FMGC_PHRules::VolumeToMaxHp(float VolumeCm3, const FMGC_PHConfig& Config)
{
	// FVector2D 在 UE5 为 double 基，映射结果显式收窄回 float
	return static_cast<float>(FMath::GetMappedRangeValueClamped(
		FVector2D(Config.VolumeMinCm3, Config.VolumeMaxCm3),
		FVector2D(Config.MinPropHp, Config.MaxPropHp),
		VolumeCm3));
}

// ---------------- 内部 ----------------

float FMGC_PHRules::GetPhaseTimeRemaining() const
{
	const float Duration = (Phase == EMGC_PHPhase::Hiding)
		? Config.HidingSeconds
		: (Phase == EMGC_PHPhase::Hunting) ? Config.HuntingSeconds
		: 0.f;
	return FMath::Max(0.f, PhaseStart + Duration - Time);
}

void FMGC_PHRules::SetPhase(EMGC_PHPhase NewPhase)
{
	if (Phase == NewPhase) return;
	Phase = NewPhase;
	PhaseStart = Time;
	OnPhaseChanged.Broadcast(NewPhase);
}

void FMGC_PHRules::Finish()
{
	if (Phase == EMGC_PHPhase::Finished) return;

	SetPhase(EMGC_PHPhase::Finished);

	// 排名分组：[0]=胜方阵营全体席位，[1]=负方阵营全体席位（组内升序，输出确定）
	const int32 WinnerTeam = (Winner == EMGC_PHWinner::Hunters) ? TeamHunter : TeamProp;
	const int32 LoserTeam = (Winner == EMGC_PHWinner::Hunters) ? TeamProp : TeamHunter;
	TArray<TArray<int32>> Ranking;
	Ranking.Add(CollectTeamSeats(WinnerTeam));
	Ranking.Add(CollectTeamSeats(LoserTeam));
	OnFinished.Broadcast(Winner, Ranking);
}

int32 FMGC_PHRules::GetAliveCount(int32 Team) const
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

TArray<int32> FMGC_PHRules::CollectAliveProps() const
{
	TArray<int32> AliveProps;
	for (const TPair<int32, int32>& Pair : SeatTeam)
	{
		if (Pair.Value == TeamProp && IsAlive(Pair.Key))
		{
			AliveProps.Add(Pair.Key);
		}
	}
	AliveProps.Sort();
	return AliveProps;
}

TArray<int32> FMGC_PHRules::CollectTeamSeats(int32 Team) const
{
	TArray<int32> Seats;
	for (const TPair<int32, int32>& Pair : SeatTeam)
	{
		if (Pair.Value == Team)
		{
			Seats.Add(Pair.Key);
		}
	}
	Seats.Sort();
	return Seats;
}
