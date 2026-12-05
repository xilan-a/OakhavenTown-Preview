// Copyright @Cooker Dev

#include "Actors/MGC_ShooterGameMode.h"

#include "Actors/MGC_PlayerStateBase.h"
#include "Actors/MGC_RoomState.h"
#include "Actors/MGC_ShooterCharacter.h"
#include "Actors/MGC_ShooterGameState.h"
#include "Actors/MGC_ShooterPlayerController.h"
#include "Actors/MGC_ShooterPlayerState.h"
#include "Actors/MGC_ShooterProjectile.h"
#include "Settings/MGC_DeveloperSettings.h"
#include "Settings/MGC_MinigameSettings.h"
#include "Data/MGC_ShooterWeaponDef.h"
#include "Modules/MGC_ShooterSettingSection.h"
#include "Ports/MGC_ShooterCombatant.h"
#include "Solvers/MGC_ShooterDamageModel.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"

AMGC_ShooterGameMode::AMGC_ShooterGameMode()
{
	PrimaryActorTick.bCanEverTick = true;
	DefaultPawnClass = AMGC_ShooterCharacter::StaticClass();
	PlayerControllerClass = AMGC_ShooterPlayerController::StaticClass();
	GameStateClass = AMGC_ShooterGameState::StaticClass();
	PlayerStateClass = AMGC_ShooterPlayerState::StaticClass();

	// 2v2：街机入口流程可单人开局；派对目标 4 人
	DefaultSeats = 4;
	MinPlayersToStart = 1;
}

AMGC_ShooterGameMode::~AMGC_ShooterGameMode() = default;

void AMGC_ShooterGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	Super::InitGame(MapName, Options, ErrorMessage);

	ParseOptions(Options, 1);
	LoadSettings(Options);

	Section = LoadedSettings ? LoadedSettings->FindSection<UMGC_ShooterSettingSection>() : nullptr;
	Catalog.Reset();
	TracerClass = nullptr;
	ExplosionFxClass = nullptr;
	ImpactFxClass = nullptr;

	if (Section)
	{
		ServerConfig = Section->Config;
		Section->BuildCatalogStats(Catalog);
		if (Section->PawnClass) DefaultPawnClass = Section->PawnClass;
		TracerClass = Section->TracerClass;
		ExplosionFxClass = Section->ExplosionFxClass;
		ImpactFxClass = Section->ImpactFxClass;
	}
	if (Catalog.Num() == 0)
	{
		Catalog = UMGC_ShooterSettingSection::MakeDefaultCatalogStats();
	}
	ServerConfig.MoveSpeed *= FMath::Max(UMGC_DeveloperSettings::GetActiveConfig().ShooterMoveSpeedScale, 0.1f);

	UE_LOG(LogTemp, Log, TEXT("[MGC][Shoot] 比赛配置就绪：先赢 %d 回合，武器 %d 把（设置来源 %s）"),
		ServerConfig.RoundsToWin, Catalog.Num(), LoadedSettings ? *LoadedSettings->GetName() : TEXT("内置默认"));
}

bool AMGC_ShooterGameMode::CanAutoStartMatch() const
{
	return Super::CanAutoStartMatch() && !Rules;
}

void AMGC_ShooterGameMode::HandleMatchHasStarted()
{
	bAutoStartPending = false;
	AutoStartDeadline = -1.f;

	Super::HandleMatchHasStarted();
	if (!HasAuthority()) return;

	BeginMatchRules();
}

void AMGC_ShooterGameMode::BeginMatchRules()
{
	AMGC_ShooterGameState* ShooterGS = GetGameState<AMGC_ShooterGameState>();

	// 队伍分配：席位 % NumTeams（偶数席位 0 队 / 奇数席位 1 队；出生点按 MGCSeat<N> 标签分侧摆放）
	SeatTeams.Reset();
	if (RoomPtr.IsValid())
	{
		const int32 NumTeams = FMath::Max(ServerConfig.NumTeams, 1);
		for (int32 Seat = 0; Seat < RoomPtr->Seats.Num(); ++Seat)
		{
			const FMGC_PlayerSlot& Slot = RoomPtr->Seats[Seat];
			if (Slot.State != EMGC_PlayerSlotState::Occupied && Slot.State != EMGC_PlayerSlotState::Ready) continue;

			SeatTeams.Add(Seat, Seat % NumTeams);
			if (AMGC_PlayerStateBase* PS = RoomPtr->GetPlayerAtSeat(Seat))
			{
				PS->TeamId = Seat % NumTeams;
			}
		}
	}

	// 配置/目录一次性同步到 GameState（数值目录独立复制，客户端零资产依赖）
	if (ShooterGS)
	{
		TArray<UMGC_ShooterWeaponDef*> DefList;
		if (Section)
		{
			for (const TObjectPtr<UMGC_ShooterWeaponDef>& Def : Section->WeaponCatalog)
			{
				DefList.Add(Def.Get());
			}
		}
		ShooterGS->InitMatchConfig(ServerConfig, DefList, Catalog);
		ShooterGS->SetTracerClass(TracerClass);
	}

	// 规则层（仅服务器）
	MatchSeed = FMath::Rand();
	Rules = MakeUnique<FMGC_ShooterRules>(ServerConfig, Catalog, SeatTeams, MatchSeed);

	Rules->OnPhaseChanged.AddLambda([this](EMGC_ShooterPhase NewPhase)
	{
		HandleRulesPhase(NewPhase);
	});
	Rules->OnDamaged.AddLambda([this](int32 Victim, int32 Attacker, float Damage, FName WeaponId, float HpAfter)
	{
		HandleRulesDamaged(Victim, Attacker, Damage, WeaponId, HpAfter);
	});
	Rules->OnKilled.AddLambda([this](int32 Victim, int32 Killer, FName WeaponId, float MatchTime)
	{
		HandleRulesKilled(Victim, Killer, WeaponId, MatchTime);
	});
	Rules->OnRoundEnded.AddLambda([this](int32 WinnerTeam)
	{
		HandleRulesRoundEnded(WinnerTeam);
	});
	Rules->OnMatchEnded.AddLambda([this](int32 WinnerTeam)
	{
		HandleRulesMatchEnded(WinnerTeam);
	});
	Rules->OnLoadoutSubmitted.AddLambda([this](int32 Seat, FName WeaponId)
	{
		if (AMGC_ShooterPlayerState* PS = GetShooterPSAtSeat(Seat))
		{
			PS->ServerSetLoadout(WeaponId);
		}
	});

	// 手动补发初始阶段（Loadout：重生 + 配装倒计时）
	HandleRulesPhase(Rules->GetPhase());
	SyncGameState();

	UE_LOG(LogTemp, Log, TEXT("[MGC][Shoot] 规则层初始化：%d 名玩家，比赛种子 %d"), SeatTeams.Num(), MatchSeed);
}

void AMGC_ShooterGameMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	TickAutoStartTimeout();

	if (!Rules || !RoomPtr.IsValid()) return;
	if (Rules->GetPhase() == EMGC_ShooterPhase::MatchEnd) return;

	Rules->Tick(DeltaSeconds);
	SyncGameState();

	if (Rules->GetPhase() == EMGC_ShooterPhase::Live)
	{
		RecordCombatantSnapshots();
		UpdateRingOccupancy();
		TickWeaponSimulation(DeltaSeconds);
	}
}

void AMGC_ShooterGameMode::Logout(AController* Exiting)
{
	Super::Logout(Exiting);
}

void AMGC_ShooterGameMode::HandleSeatDisconnected(int32 SeatIndex)
{
	Super::HandleSeatDisconnected(SeatIndex);

	if (!Rules || SeatIndex == INDEX_NONE || !Rules->IsParticipant(SeatIndex) || !Rules->IsAlive(SeatIndex)) return;

	if (Rules->GetPhase() == EMGC_ShooterPhase::Live)
	{
		LastHitLocation = FVector::ZeroVector;
		LastHitZone = EMGC_ShooterHitZone::Body;
		Rules->ForceKill(SeatIndex, TEXT("dc"));
	}
	else
	{
		PendingDisconnectKills.Add(SeatIndex);
	}
}

void AMGC_ShooterGameMode::HandleSeatReleased(int32 SeatIndex)
{
	Super::HandleSeatReleased(SeatIndex);

	if (!Rules || SeatIndex == INDEX_NONE || !Rules->IsParticipant(SeatIndex) || !Rules->IsAlive(SeatIndex)) return;

	if (Rules->GetPhase() == EMGC_ShooterPhase::Live)
	{
		LastHitLocation = FVector::ZeroVector;
		LastHitZone = EMGC_ShooterHitZone::Body;
		Rules->ForceKill(SeatIndex, TEXT("dc"));
	}
	else
	{
		PendingDisconnectKills.Add(SeatIndex);
	}
}

void AMGC_ShooterGameMode::KillPendingDisconnectedSeats()
{
	if (!Rules) return;

	for (auto It = PendingDisconnectKills.CreateIterator(); It; ++It)
	{
		const int32 Seat = *It;
		It.RemoveCurrent();

		if (!Rules->IsAlive(Seat)) continue;
		if (GetPawnAtSeat(Seat)) continue;

		LastHitLocation = FVector::ZeroVector;
		LastHitZone = EMGC_ShooterHitZone::Body;
		UE_LOG(LogTemp, Log, TEXT("[MGC][Shoot] 席位 %d 在非战斗阶段断线且未归队，进入战斗时判负"), Seat);
		Rules->ForceKill(Seat, TEXT("dc"));
	}
}

// ---------------- PC RPC 转发入口 ----------------

void AMGC_ShooterGameMode::SubmitFireCommand(AMGC_ShooterPlayerController* PC, const FMGC_ShooterFireCommand& Command)
{
	if (!Rules || Rules->GetPhase() != EMGC_ShooterPhase::Live) return;

	const AMGC_PlayerStateBase* PS = PC ? Cast<AMGC_PlayerStateBase>(PC->PlayerState) : nullptr;
	if (!PS || PS->SeatIndex == INDEX_NONE || !Weapons.Contains(PS->SeatIndex)) return;

	FMGC_ShooterFireCommand& Slot = PendingCommands.FindOrAdd(PS->SeatIndex);
	if (Command.Seq <= Slot.Seq) return;
	Slot = Command;
}

void AMGC_ShooterGameMode::SubmitReload(AMGC_ShooterPlayerController* PC)
{
	if (!Rules || Rules->GetPhase() != EMGC_ShooterPhase::Live) return;

	const AMGC_PlayerStateBase* PS = PC ? Cast<AMGC_PlayerStateBase>(PC->PlayerState) : nullptr;
	if (!PS || PS->SeatIndex == INDEX_NONE) return;

	if (FMGC_ShooterWeaponInstance* Weapon = Weapons.Find(PS->SeatIndex))
	{
		Weapon->StartReload(Rules->GetTime());
	}
}

void AMGC_ShooterGameMode::SubmitSelectWeapon(AMGC_ShooterPlayerController* PC, FName WeaponId)
{
	if (!Rules || Rules->GetPhase() != EMGC_ShooterPhase::Loadout) return;

	const AMGC_PlayerStateBase* PS = PC ? Cast<AMGC_PlayerStateBase>(PC->PlayerState) : nullptr;
	if (!PS || PS->SeatIndex == INDEX_NONE) return;

	if (Rules->SubmitLoadout(PS->SeatIndex, WeaponId))
	{
		UE_LOG(LogTemp, Log, TEXT("[MGC][Shoot] 席位 %d 配装 %s"), PS->SeatIndex, *WeaponId.ToString());
	}
}

void AMGC_ShooterGameMode::SubmitAdsState(AMGC_ShooterPlayerController* PC, bool bNewAds)
{
	if (AMGC_ShooterPlayerState* PS = PC ? Cast<AMGC_ShooterPlayerState>(PC->PlayerState) : nullptr)
	{
		PS->ServerSetAds(bNewAds);
	}
}

// ---------------- 每帧仿真 ----------------

void AMGC_ShooterGameMode::RecordCombatantSnapshots()
{
	const float Now = Rules->GetTime();
	for (const TPair<int32, int32>& Pair : SeatTeams)
	{
		if (!Rules->IsAlive(Pair.Key)) continue;
		if (const APawn* Pawn = GetPawnAtSeat(Pair.Key))
		{
			Compensator.Record(Pair.Key, Now, Pawn->GetActorLocation(), Pawn->GetSimpleCollisionRadius(), Pawn->GetSimpleCollisionHalfHeight());
		}
	}
}

void AMGC_ShooterGameMode::UpdateRingOccupancy()
{
	const bool bEnableRing = UMGC_DeveloperSettings::GetActiveConfig().bEnableShooterShrinkRing;
	const float Radius = ServerConfig.RingRadius(Rules->GetPhaseTime());
	for (const TPair<int32, int32>& Pair : SeatTeams)
	{
		if (!Rules->IsAlive(Pair.Key)) continue;
		const APawn* Pawn = GetPawnAtSeat(Pair.Key);
		const bool bOutside = bEnableRing && Pawn && FVector::Dist2D(Pawn->GetActorLocation(), ServerConfig.RingCenter) > Radius;
		Rules->SetOutsideRing(Pair.Key, bOutside);
	}
}

void AMGC_ShooterGameMode::TickWeaponSimulation(float DeltaSeconds)
{
	AMGC_ShooterGameState* ShooterGS = GetGameState<AMGC_ShooterGameState>();
	const float Now = Rules->GetTime();

	Rules->SetDeferRoundEndCheck(true);

	for (TPair<int32, FMGC_ShooterWeaponInstance>& Pair : Weapons)
	{
		const int32 Seat = Pair.Key;
		FMGC_ShooterWeaponInstance& Weapon = Pair.Value;

		if (!Rules->IsAlive(Seat))
		{
			PendingCommands.Remove(Seat);
			continue;
		}

		FMGC_ShooterFireCommand Command;
		if (FMGC_ShooterFireCommand* Pending = PendingCommands.Find(Seat))
		{
			Command = *Pending;
		}

		APawn* SeatPawn = GetPawnAtSeat(Seat);
		if (SeatPawn)
		{
			Command.bMoving = SeatPawn->GetVelocity().Size2D() > 10.f;
		}
		if (AMGC_ShooterPlayerState* PS = GetShooterPSAtSeat(Seat))
		{
			bool bAdsClaim = PS->IsAds();
			if (bAdsClaim && SeatPawn)
			{
				const FMGC_ShooterWeaponStats& SeatStats = Weapon.GetStats();
				const float AdsSpeedCap = ServerConfig.MoveSpeed * SeatStats.MoveSpeedMul * SeatStats.AdsMoveMul * 1.3f;
				if (SeatPawn->GetVelocity().Size2D() > AdsSpeedCap)
				{
					bAdsClaim = false;
				}
			}
			Command.bAds = bAdsClaim;
		}

		TArray<FMGC_ShooterWeaponInstance::FMGC_PelletAngle> Pellets;
		if (Weapon.Update(Now, DeltaSeconds, Command, Pellets))
		{
			const FMGC_ShooterWeaponStats& Stats = Weapon.GetStats();
			FVector ShotImpact = FVector::ZeroVector;
			if (Stats.Delivery == EMGC_ShooterDelivery::Projectile)
			{
				FireProjectile(Seat, Stats, Command.Aim);
			}
			else
			{
				ShotImpact = ResolveHitscanShot(Seat, Weapon, Command.Aim, Pellets);
			}

			if (ShooterGS)
			{
				FMGC_ShooterShotNet Shot;
				Shot.ShooterSeat = Seat;
				Shot.WeaponId = Stats.WeaponId;
				Shot.AimDir = Command.Aim.Vector();
				if (APawn* ShooterPawn = GetPawnAtSeat(Seat))
				{
					Shot.MuzzleLoc = ShooterPawn->GetPawnViewLocation() + Shot.AimDir * 40.f;
				}
				Shot.ImpactLoc = ShotImpact;
				Shot.MatchTime = Now;
				ShooterGS->AddShotEvent(Shot);
			}
		}

		if (AMGC_ShooterPlayerState* PS = GetShooterPSAtSeat(Seat))
		{
			PS->ServerSetAmmo(Weapon.GetMag(), Weapon.GetReserve(), Weapon.IsReloading());
		}

		if (FMGC_ShooterFireCommand* Pending = PendingCommands.Find(Seat))
		{
			Pending->bTriggerDown = false;
		}
	}

	Rules->SetDeferRoundEndCheck(false);
	Rules->CheckRoundEndNow();
}

FVector AMGC_ShooterGameMode::ResolveHitscanShot(int32 ShooterSeat, FMGC_ShooterWeaponInstance& Weapon, const FRotator& Aim, const TArray<FMGC_ShooterWeaponInstance::FMGC_PelletAngle>& Pellets)
{
	APawn* ShooterPawn = GetPawnAtSeat(ShooterSeat);
	if (!ShooterPawn) return FVector::ZeroVector;

	const FMGC_ShooterWeaponStats& Stats = Weapon.GetStats();
	const UWorld* World = GetWorld();
	const FVector Origin = ShooterPawn->GetPawnViewLocation();
	const FQuat AimQuat = FQuat(Aim);

	float RewindSeconds = 0.f;
	if (UMGC_DeveloperSettings::GetActiveConfig().bEnableShooterLagCompensation)
	{
		if (const AMGC_PlayerStateBase* PS = RoomPtr.IsValid() ? RoomPtr->GetPlayerAtSeat(ShooterSeat) : nullptr)
		{
			RewindSeconds = FMath::Clamp(PS->ExactPing * 0.5f * 0.001f, 0.f, 0.25f);
		}
	}

	TArray<AActor*> IgnoreActors;
	for (const TPair<int32, int32>& Pair : SeatTeams)
	{
		if (APawn* Pawn = GetPawnAtSeat(Pair.Key))
		{
			IgnoreActors.Add(Pawn);
		}
	}
	FCollisionQueryParams WallParams(SCENE_QUERY_STAT(MGC_ShooterHitscan), false);
	WallParams.AddIgnoredActors(IgnoreActors);
	WallParams.AddIgnoredActor(ShooterPawn);

	struct FAggregatedHit
	{
		float TotalDamage = 0.f;
		FVector LastPoint = FVector::ZeroVector;
		EMGC_ShooterHitZone BestZone = EMGC_ShooterHitZone::Body;
	};
	TMap<int32, FAggregatedHit> HitsBySeat;

	FVector ImpactPoint = FVector::ZeroVector;

	for (const FMGC_ShooterWeaponInstance::FMGC_PelletAngle& Pellet : Pellets)
	{
		const FVector Dir = AimQuat.RotateVector(FRotator(Pellet.PitchDeg, Pellet.YawDeg, 0.f).Vector());

		FHitResult WallHit;
		const bool bWall = World->LineTraceSingleByChannel(WallHit, Origin, Origin + Dir * Stats.MaxRange, ECC_Visibility, WallParams);

		FMGC_ShooterRewindHit PlayerHit;
		const bool bPlayer = Compensator.RewindTrace(Origin, Dir, Stats.MaxRange, Rules->GetTime(), RewindSeconds, ShooterSeat, PlayerHit);

		if (bPlayer && (!bWall || PlayerHit.Distance <= WallHit.Distance))
		{
			FAggregatedHit& Agg = HitsBySeat.FindOrAdd(PlayerHit.Seat);
			Agg.TotalDamage += MGC_ShooterDamage::Hitscan(Stats, PlayerHit.Distance, PlayerHit.Zone);
			Agg.LastPoint = PlayerHit.Point;
			if (PlayerHit.Zone == EMGC_ShooterHitZone::Head)
			{
				Agg.BestZone = EMGC_ShooterHitZone::Head;
			}
			ImpactPoint = PlayerHit.Point;
		}
		else if (bWall)
		{
			ImpactPoint = WallHit.ImpactPoint;
			if (ImpactFxClass)
			{
				FActorSpawnParameters Params;
				Params.Owner = this;
				GetWorld()->SpawnActor<AActor>(ImpactFxClass, WallHit.ImpactPoint, WallHit.ImpactNormal.Rotation(), Params);
			}
		}
	}

	for (const TPair<int32, FAggregatedHit>& HitPair : HitsBySeat)
	{
		LastHitLocation = HitPair.Value.LastPoint;
		LastHitZone = HitPair.Value.BestZone;
		Rules->ApplyDamage(HitPair.Key, ShooterSeat, HitPair.Value.TotalDamage, Stats.WeaponId, HitPair.Value.BestZone);
	}

	return ImpactPoint;
}

void AMGC_ShooterGameMode::FireProjectile(int32 ShooterSeat, const FMGC_ShooterWeaponStats& Stats, const FRotator& Aim)
{
	APawn* ShooterPawn = GetPawnAtSeat(ShooterSeat);
	if (!ShooterPawn || !GetWorld()) return;

	FVector MuzzleLoc = ShooterPawn->GetPawnViewLocation() + Aim.Vector() * 60.f;
	if (const AMGC_ShooterCharacter* ShooterChar = Cast<AMGC_ShooterCharacter>(ShooterPawn))
	{
		MuzzleLoc = ShooterChar->GetMuzzleLocation();
	}

	FHitResult NearHit;
	FCollisionQueryParams NearParams(SCENE_QUERY_STAT(MGC_ShooterMuzzleProbe), false);
	NearParams.AddIgnoredActor(ShooterPawn);
	const bool bBlockedAtMuzzle = GetWorld()->LineTraceSingleByChannel(NearHit, MuzzleLoc, MuzzleLoc + Aim.Vector() * 80.f, ECC_WorldStatic, NearParams);

	if (bBlockedAtMuzzle)
	{
		LastHitLocation = NearHit.ImpactPoint;
		LastHitZone = EMGC_ShooterHitZone::Body;
		HandleExplosion(ShooterSeat, Stats, NearHit.ImpactPoint);
		return;
	}

	FActorSpawnParameters Params;
	Params.Owner = this;
	Params.Instigator = ShooterPawn;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	if (AMGC_ShooterProjectile* Projectile = GetWorld()->SpawnActor<AMGC_ShooterProjectile>(AMGC_ShooterProjectile::StaticClass(), MuzzleLoc, Aim, Params))
	{
		Projectile->InitProjectile(ShooterSeat, Aim.Vector(), Stats, ShooterPawn);
	}
}

void AMGC_ShooterGameMode::HandleExplosion(int32 OwnerSeat, const FMGC_ShooterWeaponStats& Stats, const FVector& Center)
{
	if (!Rules || Rules->GetPhase() != EMGC_ShooterPhase::Live) return;

	if (ExplosionFxClass)
	{
		FActorSpawnParameters Params;
		Params.Owner = this;
		GetWorld()->SpawnActor<AActor>(ExplosionFxClass, Center, FRotator::ZeroRotator, Params);
	}

	TArray<AActor*> IgnoreActors;
	for (const TPair<int32, int32>& Pair : SeatTeams)
	{
		if (APawn* Pawn = GetPawnAtSeat(Pair.Key))
		{
			IgnoreActors.Add(Pawn);
		}
	}
	FCollisionQueryParams LosParams(SCENE_QUERY_STAT(MGC_ShooterExplosionLos), false);
	LosParams.AddIgnoredActors(IgnoreActors);

	for (const TPair<int32, int32>& Pair : SeatTeams)
	{
		const int32 Seat = Pair.Key;
		if (!Rules->IsAlive(Seat)) continue;
		APawn* Pawn = GetPawnAtSeat(Seat);
		if (!Pawn) continue;

		const FVector Chest = Pawn->GetActorLocation() + FVector(0.f, 0.f, Pawn->GetSimpleCollisionHalfHeight() * 0.5f);
		const float Distance = FVector::Dist(Chest, Center);
		if (Distance > Stats.ExplosionRadius) continue;

		FHitResult BlockHit;
		if (GetWorld()->LineTraceSingleByChannel(BlockHit, Center, Chest, ECC_Visibility, LosParams)) continue;

		float Damage = MGC_ShooterDamage::Splash(Stats, Distance);
		if (Seat == OwnerSeat)
		{
			Damage *= Stats.SelfDamageMul;
		}
		LastHitLocation = Chest;
		LastHitZone = EMGC_ShooterHitZone::Body;
		Rules->ApplyDamage(Seat, OwnerSeat, Damage, Stats.WeaponId);
	}
}

// ---------------- 规则事件桥 ----------------

void AMGC_ShooterGameMode::HandleRulesPhase(EMGC_ShooterPhase NewPhase)
{
	AMGC_ShooterGameState* ShooterGS = GetGameState<AMGC_ShooterGameState>();

	switch (NewPhase)
	{
	case EMGC_ShooterPhase::Loadout:
		RespawnAllForRound();
		if (ShooterGS) ShooterGS->StartCountdown(FMath::CeilToInt(ServerConfig.LoadoutSeconds));
		break;
	case EMGC_ShooterPhase::Freeze:
		EquipAllWeapons();
		if (ShooterGS) ShooterGS->StartCountdown(FMath::CeilToInt(ServerConfig.FreezeSeconds));
		break;
	case EMGC_ShooterPhase::Live:
		Compensator.Empty();
		KillPendingDisconnectedSeats();
		if (ShooterGS) ShooterGS->StartCountdown(FMath::CeilToInt(ServerConfig.RoundHardCapSeconds));
		break;
	case EMGC_ShooterPhase::RoundEnd:
	case EMGC_ShooterPhase::MatchEnd:
		if (ShooterGS) ShooterGS->StopCountdown();
		break;
	}

	SyncGameState();
}

void AMGC_ShooterGameMode::HandleRulesDamaged(int32 Victim, int32 Attacker, float Damage, FName WeaponId, float HpAfter)
{
	if (AMGC_ShooterPlayerState* PS = GetShooterPSAtSeat(Victim))
	{
		PS->ServerSetCombatState(HpAfter, HpAfter > 0.f);
	}

	FMGC_ShooterDamageFeedback Feedback;
	Feedback.VictimSeat = Victim;
	Feedback.AttackerSeat = Attacker;
	Feedback.Damage = Damage;
	Feedback.HpAfter = HpAfter;
	Feedback.WeaponId = WeaponId;
	if (WeaponId == TEXT("ring") || WeaponId == TEXT("dc"))
	{
		LastHitZone = EMGC_ShooterHitZone::Body;
		if (const APawn* VictimPawn = GetPawnAtSeat(Victim))
		{
			LastHitLocation = VictimPawn->GetActorLocation();
		}
	}
	Feedback.HitLocation = LastHitLocation;
	Feedback.HitZone = LastHitZone;
	Feedback.bKilled = false;
	if (AActor* VictimActor = GetPawnAtSeat(Victim))
	{
		if (IMGC_ShooterCombatant* Combatant = Cast<IMGC_ShooterCombatant>(VictimActor))
		{
			Combatant->MGC_OnDamaged(Feedback);
		}
	}

	if (Feedback.HpAfter > 0.f && Feedback.Damage >= 1.f)
	{
		if (AMGC_ShooterPlayerController* AttackerPC = GetShooterPCAtSeat(Attacker))
		{
			AttackerPC->Client_HitConfirm(Feedback);
		}
		if (AMGC_ShooterPlayerController* VictimPC = GetShooterPCAtSeat(Victim))
		{
			VictimPC->Client_TookDamage(Feedback);
		}
	}
}

void AMGC_ShooterGameMode::HandleRulesKilled(int32 Victim, int32 Killer, FName WeaponId, float MatchTime)
{
	if (WeaponId == TEXT("ring") || WeaponId == TEXT("dc"))
	{
		LastHitZone = EMGC_ShooterHitZone::Body;
		if (const APawn* VictimPawn = GetPawnAtSeat(Victim))
		{
			LastHitLocation = VictimPawn->GetActorLocation();
		}
	}

	if (AMGC_ShooterPlayerState* VictimPS = GetShooterPSAtSeat(Victim))
	{
		VictimPS->ServerSetCombatState(0.f, false);
		VictimPS->ServerAddDeath();
	}

	if (Killer >= 0 && Killer != Victim)
	{
		if (AMGC_ShooterPlayerState* KillerPS = GetShooterPSAtSeat(Killer))
		{
			KillerPS->ServerAddKill();
			KillerPS->SetScore(static_cast<float>(KillerPS->GetKills()) * 100.f);
		}
	}

	Compensator.Forget(Victim);

	if (AMGC_ShooterGameState* ShooterGS = GetGameState<AMGC_ShooterGameState>())
	{
		FMGC_ShooterKillFeedEntry Entry;
		Entry.VictimSeat = Victim;
		Entry.KillerSeat = Killer;
		Entry.WeaponId = WeaponId;
		Entry.bHeadshot = (LastHitZone == EMGC_ShooterHitZone::Head);
		Entry.MatchTime = MatchTime;
		ShooterGS->AddKillFeed(Entry);
	}

	FMGC_ShooterDamageFeedback Feedback;
	Feedback.VictimSeat = Victim;
	Feedback.AttackerSeat = Killer;
	Feedback.WeaponId = WeaponId;
	Feedback.HitLocation = LastHitLocation;
	Feedback.HitZone = LastHitZone;
	Feedback.HpAfter = 0.f;
	Feedback.bKilled = true;
	if (AActor* VictimActor = GetPawnAtSeat(Victim))
	{
		if (IMGC_ShooterCombatant* Combatant = Cast<IMGC_ShooterCombatant>(VictimActor))
		{
			Combatant->MGC_OnKilled(Feedback);
		}
	}

	if (AMGC_ShooterPlayerController* VictimPC = GetShooterPCAtSeat(Victim))
	{
		VictimPC->Client_TookDamage(Feedback);
	}
	if (Killer >= 0 && Killer != Victim)
	{
		if (AMGC_ShooterPlayerController* KillerPC = GetShooterPCAtSeat(Killer))
		{
			KillerPC->Client_TookDamage(Feedback);
		}
	}
}

void AMGC_ShooterGameMode::HandleRulesRoundEnded(int32 WinnerTeam)
{
	if (AMGC_ShooterGameState* ShooterGS = GetGameState<AMGC_ShooterGameState>())
	{
		ShooterGS->SetRoundWinner(WinnerTeam);
	}

	SyncGameState();
	UE_LOG(LogTemp, Log, TEXT("[MGC][Shoot] 回合 %d 结束：胜方 %s，比分 %d:%d"),
		Rules ? Rules->GetRound() : 0,
		WinnerTeam >= 0 ? *FString::Printf(TEXT("队伍 %d"), WinnerTeam) : TEXT("平局"),
		Rules ? Rules->GetScore(0) : 0,
		Rules ? Rules->GetScore(1) : 0);
}

void AMGC_ShooterGameMode::HandleRulesMatchEnded(int32 WinnerTeam)
{
	BuildMatchResultAndSettle(WinnerTeam);
}

void AMGC_ShooterGameMode::BuildMatchResultAndSettle(int32 WinnerTeam)
{
	if (bResultSettled || !RoomPtr.IsValid()) return;
	bResultSettled = true;

	FMGC_MatchResult Result;
	Result.Outcome = EMGC_MatchOutcome::Completed;

	for (int32 Seat = 0; Seat < RoomPtr->Seats.Num(); ++Seat)
	{
		const FMGC_PlayerSlot& Slot = RoomPtr->Seats[Seat];
		if (Slot.State != EMGC_PlayerSlotState::Occupied && Slot.State != EMGC_PlayerSlotState::Ready) continue;

		FMGC_PlayerResult Entry;
		Entry.Player = RoomPtr->GetPlayerAtSeat(Seat);
		Entry.SeatIndex = Seat;
		Entry.bWinner = (WinnerTeam >= 0 && Rules->TeamOf(Seat) == WinnerTeam);
		Entry.Rank = (WinnerTeam >= 0) ? (Entry.bWinner ? 1 : 2) : 1;
		if (AMGC_ShooterPlayerState* PS = Cast<AMGC_ShooterPlayerState>(Entry.Player))
		{
			Entry.Score = PS->GetKills() * 100 + (Entry.bWinner ? 300 : 0);
		}
		Result.PlayerResults.Add(Entry);
	}

	UE_LOG(LogTemp, Log, TEXT("[MGC][Shoot] 比赛结束：胜方 %s，进入框架结算"),
		WinnerTeam >= 0 ? *FString::Printf(TEXT("队伍 %d"), WinnerTeam) : TEXT("平局"));
	SettleMatch(Result);
}

// ---------------- 回合内务 ----------------

void AMGC_ShooterGameMode::RespawnAllForRound()
{
	if (!RoomPtr.IsValid()) return;

	for (int32 Seat = 0; Seat < RoomPtr->Seats.Num(); ++Seat)
	{
		const AMGC_PlayerStateBase* PS = RoomPtr->GetPlayerAtSeat(Seat);
		APlayerController* PC = PS ? Cast<APlayerController>(PS->GetOwner()) : nullptr;
		if (!PC) continue;

		if (APawn* OldPawn = PC->GetPawn())
		{
			PC->UnPossess();
			OldPawn->Destroy();
		}
		RestartPlayer(PC);

		if (AActor* NewPawn = PC->GetPawn())
		{
			if (IMGC_ShooterCombatant* Combatant = Cast<IMGC_ShooterCombatant>(NewPawn))
			{
				Combatant->MGC_OnRoundRespawned();
			}
		}
	}
}

void AMGC_ShooterGameMode::EquipAllWeapons()
{
	if (!Rules) return;

	Weapons.Reset();
	PendingCommands.Reset();

	for (const TPair<int32, int32>& Pair : SeatTeams)
	{
		const int32 Seat = Pair.Key;
		const FName WeaponId = Rules->GetLoadout(Seat);
		FMGC_ShooterWeaponStats Stats;
		if (!Rules->FindWeaponStats(WeaponId, Stats)) continue;

		Weapons.Add(Seat, FMGC_ShooterWeaponInstance(Stats, MatchSeed + Seat * 7919));

		if (AMGC_ShooterPlayerState* PS = GetShooterPSAtSeat(Seat))
		{
			PS->ServerSetLoadout(WeaponId);
			PS->ServerSetCombatState(ServerConfig.MaxHp, true);
			PS->ServerSetAmmo(FMath::Max(Stats.MagSize, 0), FMath::Max(Stats.MagSize, 0) * FMath::Max(Stats.ReserveMags, 0), false);
			PS->ServerSetAds(false);
		}
	}
}

// ---------------- 查询 ----------------

AMGC_ShooterPlayerState* AMGC_ShooterGameMode::GetShooterPSAtSeat(int32 Seat) const
{
	return GetPlayerStateAtSeat<AMGC_ShooterPlayerState>(Seat);
}

AMGC_ShooterPlayerController* AMGC_ShooterGameMode::GetShooterPCAtSeat(int32 Seat) const
{
	const AMGC_PlayerStateBase* PS = GetBasePlayerStateAtSeat(Seat);
	return PS ? Cast<AMGC_ShooterPlayerController>(PS->GetOwner()) : nullptr;
}

void AMGC_ShooterGameMode::SyncGameState()
{
	AMGC_ShooterGameState* ShooterGS = GetGameState<AMGC_ShooterGameState>();
	if (!ShooterGS || !Rules) return;

	ShooterGS->SyncMatchClock(Rules->GetTime());
	ShooterGS->SetShooterPhase(Rules->GetPhase(), Rules->GetTime() - Rules->GetPhaseTime());
	ShooterGS->SetRoundNumber(Rules->GetRound());
	ShooterGS->SetScores(Rules->GetScores());
}

bool AMGC_ShooterGameMode::ShouldSpawnPawnForReconnectingPlayer(const AMGC_PlayerStateBase* PS) const
{
	if (Rules && PS && PS->SeatIndex != INDEX_NONE && Rules->IsAlive(PS->SeatIndex)) return true;
	return false;
}
