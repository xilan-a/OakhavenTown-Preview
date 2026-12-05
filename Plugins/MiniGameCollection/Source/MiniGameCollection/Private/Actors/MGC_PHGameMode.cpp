// Copyright @Cooker Dev

#include "Actors/MGC_PHGameMode.h"

#include "Actors/MGC_PHCharacter.h"
#include "Actors/MGC_PHGameState.h"
#include "Actors/MGC_PHPlayerController.h"
#include "Actors/MGC_PHPlayerState.h"
#include "Actors/MGC_PHPropActor.h"
#include "Actors/MGC_PlayerStart.h"
#include "Actors/MGC_PlayerStateBase.h"
#include "Actors/MGC_RoomState.h"
#include "Settings/MGC_DeveloperSettings.h"
#include "Settings/MGC_MinigameSettings.h"
#include "Modules/MGC_PHSettingSection.h"
#include "Types/MGC_Types.h"
#include "CollisionQueryParams.h"
#include "Components/CapsuleComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"

AMGC_PHGameMode::AMGC_PHGameMode()
{
	PrimaryActorTick.bCanEverTick = true;
	DefaultPawnClass = AMGC_PHCharacter::StaticClass();
	PlayerControllerClass = AMGC_PHPlayerController::StaticClass();
	GameStateClass = AMGC_PHGameState::StaticClass();
	PlayerStateClass = AMGC_PHPlayerState::StaticClass();

	// 派对目标 8 席位；躲猫猫 2 人即可开局（1 猎 1 伪装）
	DefaultSeats = 8;
	MinPlayersToStart = 2;
}

AMGC_PHGameMode::~AMGC_PHGameMode() = default;

void AMGC_PHGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	Super::InitGame(MapName, Options, ErrorMessage);

	ParseOptions(Options, 1);
	LoadSettings(Options);

	Section = LoadedSettings ? LoadedSettings->FindSection<UMGC_PHSettingSection>() : nullptr;
	if (!Section)
	{
		FallbackSection = NewObject<UMGC_PHSettingSection>(this);
		Section = FallbackSection;
	}
	ServerConfig = Section->Config;

	UE_LOG(LogTemp, Log, TEXT("[MGC][PH] 比赛配置就绪：躲藏 %.1fs / 猎杀 %.1fs，道具 %d 个（设置来源 %s）"),
		ServerConfig.HidingSeconds, ServerConfig.HuntingSeconds, Section ? Section->NumDefaultProps : 0,
		LoadedSettings ? *LoadedSettings->GetName() : TEXT("内置默认"));
}

bool AMGC_PHGameMode::CanAutoStartMatch() const
{
	return Super::CanAutoStartMatch() && !Rules;
}

void AMGC_PHGameMode::HandleMatchHasStarted()
{
	bAutoStartPending = false;
	AutoStartDeadline = -1.f;

	Super::HandleMatchHasStarted();
	if (!HasAuthority()) return;

	BeginMatchRules();
}

void AMGC_PHGameMode::BeginMatchRules()
{
	AMGC_PHGameState* PHGS = GetGameState<AMGC_PHGameState>();

	// ---------- 分队：猎人数 = Max(1, 入座数/3)，随机洗席位取猎人 ----------
	TArray<int32> SeatedSeats;
	if (RoomPtr.IsValid())
	{
		for (int32 Seat = 0; Seat < RoomPtr->Seats.Num(); ++Seat)
		{
			const FMGC_PlayerSlot& Slot = RoomPtr->Seats[Seat];
			if (Slot.State == EMGC_PlayerSlotState::Occupied || Slot.State == EMGC_PlayerSlotState::Ready)
			{
				SeatedSeats.Add(Seat);
			}
		}
	}

	const int32 NumHunters = FMath::Max(1, SeatedSeats.Num() / 3);
	FRandomStream TeamRng(FMath::Rand());
	TArray<int32> Shuffled = SeatedSeats;
	MGC_ShuffleArray(Shuffled, TeamRng);

	SeatTeams.Reset();
	for (int32 i = 0; i < Shuffled.Num(); ++i)
	{
		const int32 Team = (i < NumHunters) ? 1 : 0; // TeamId：0=伪装者 1=猎人
		SeatTeams.Add(Shuffled[i], Team);
		if (AMGC_PlayerStateBase* PS = RoomPtr.IsValid() ? RoomPtr->GetPlayerAtSeat(Shuffled[i]) : nullptr)
		{
			PS->TeamId = Team;
		}
	}

	// ---------- 规则层（仅服务器） ----------
	Rules = MakeUnique<FMGC_PHRules>(ServerConfig, SeatTeams, FMath::Rand());

	if (PHGS)
	{
		const float SpeedScale = FMath::Max(UMGC_DeveloperSettings::GetActiveConfig().PropHuntMoveSpeedScale, 0.1f);
		PHGS->InitMatchConfig(ServerConfig);
		PHGS->SetMoveSpeeds((Section ? Section->HunterMoveSpeed : 600.f) * SpeedScale, (Section ? Section->PropMoveSpeed : 450.f) * SpeedScale);
	}

	// ---------- 事件桥 ----------
	Rules->OnPhaseChanged.AddLambda([this](EMGC_PHPhase NewPhase)
	{
		HandleRulesPhase(NewPhase);
	});
	Rules->OnSeatKilled.AddLambda([this](int32 Victim, int32 Killer)
	{
		HandleRulesKilled(Victim, Killer);
	});
	Rules->OnWhistleTriggered.AddLambda([this, PHGS](const TArray<int32>& PropSeats)
	{
		if (PHGS && Rules)
		{
			PHGS->AddWhistle(Rules->GetTime(), PropSeats);
		}
	});
	Rules->OnFinished.AddLambda([this](EMGC_PHWinner Winner, const TArray<TArray<int32>>& Ranking)
	{
		HandleRulesFinished(Winner, Ranking);
	});

	// ---------- 默认道具场（世界无道具时按 Section 生成） ----------
	EnsureDefaultPropField();

	// ---------- GS/PS 初始同步 ----------
	for (const TPair<int32, int32>& Pair : SeatTeams)
	{
		if (AMGC_PHPlayerState* PS = GetPHPSAtSeat(Pair.Key))
		{
			PS->ServerSetHealth(Rules->GetHp(Pair.Key), Rules->GetMaxHp(Pair.Key), Rules->IsAlive(Pair.Key));
		}
	}
	// 构造中的首个 Hiding 广播早于绑定：手动补发一次阶段桥（初始移速 + 猎人锁位）
	HandleRulesPhase(Rules->GetPhase());

	UE_LOG(LogTemp, Log, TEXT("[MGC][PH] 规则层初始化：%d 名玩家（猎人 %d / 伪装者 %d），比赛种子已就绪"),
		SeatedSeats.Num(), NumHunters, SeatedSeats.Num() - NumHunters);
}

void AMGC_PHGameMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	TickAutoStartTimeout();

	if (!Rules || !RoomPtr.IsValid()) return;

	// 规则层自守卫（Finished 后 Tick 空转）
	Rules->Tick(DeltaSeconds);

	SyncGameState();

	// PS 血量逐帧同步（服务器权威值直达各端；含变形换 MaxHp / 伤害 / 阵亡）
	for (const TPair<int32, int32>& Pair : SeatTeams)
	{
		if (AMGC_PHPlayerState* PS = GetPHPSAtSeat(Pair.Key))
		{
			PS->ServerSetHealth(Rules->GetHp(Pair.Key), Rules->GetMaxHp(Pair.Key), Rules->IsAlive(Pair.Key));
		}
	}

	// 阶段桥：躲藏期猎人锁位（速度 0 + 回各自出生点）
	if (Rules->GetPhase() == EMGC_PHPhase::Hiding)
	{
		EnforceHuntersParked();
	}
}

void AMGC_PHGameMode::HandleSeatDisconnected(int32 SeatIndex)
{
	if (Rules && SeatIndex != INDEX_NONE)
	{
		Rules->KillSeat(SeatIndex);
	}
}

bool AMGC_PHGameMode::ShouldSpawnPawnForReconnectingPlayer(const AMGC_PlayerStateBase* PS) const
{
	if (Rules && PS && PS->SeatIndex != INDEX_NONE && Rules->IsAlive(PS->SeatIndex)) return true;
	return false;
}

// ---------------- PC RPC 转发入口 ----------------

void AMGC_PHGameMode::SubmitFire(int32 HunterSeat)
{
	if (!Rules || !RoomPtr.IsValid() || Rules->GetPhase() != EMGC_PHPhase::Hunting) return;
	if (Rules->TeamOf(HunterSeat) != 1 || !Rules->IsAlive(HunterSeat)) return;

	APawn* ShooterPawn = GetPawnAtSeat(HunterSeat);
	if (!ShooterPawn) return;

	// 射速门：每猎人开火间隔 0.3s（规则层时间）
	const float Now = Rules->GetTime();
	float& NextFire = NextFireTime.FindOrAdd(HunterSeat);
	if (Now < NextFire) return;
	NextFire = Now + HunterFireInterval;

	UWorld* World = GetWorld();
	if (!World) return;

	// 服务器视点射线（忽略自身；伪装者命中走其胶囊体）
	const FVector Origin = ShooterPawn->GetPawnViewLocation();
	const FVector Dir = ShooterPawn->GetViewRotation().Vector();

	FCollisionQueryParams Params(SCENE_QUERY_STAT(MGC_PHHunterFire), false);
	Params.AddIgnoredActor(ShooterPawn);

	FHitResult Hit;
	const bool bHit = World->LineTraceSingleByChannel(Hit, Origin, Origin + Dir * HunterFireMaxRange, ECC_Visibility, Params);
	AActor* HitActor = bHit ? Hit.GetActor() : nullptr;

	if (HitActor)
	{
		if (AMGC_PHCharacter* VictimChar = Cast<AMGC_PHCharacter>(HitActor))
		{
			const AMGC_PHPlayerState* VictimPS = VictimChar->GetPlayerState<AMGC_PHPlayerState>();
			if (VictimPS && VictimPS->SeatIndex != INDEX_NONE &&
				VictimPS->TeamId == 0 && Rules->IsAlive(VictimPS->SeatIndex))
			{
				Rules->ApplyPropDamage(VictimPS->SeatIndex, HunterSeat, ServerConfig.HunterDamagePerShot);
				return;
			}
		}
		// 命中世界静态/猎人队友/真道具等其他任何东西 → 误射自罚；空射（未命中）不罚
		Rules->ApplyHunterPenalty(HunterSeat, ServerConfig.MissPenaltyHp);
	}
}

void AMGC_PHGameMode::SubmitMorph(int32 Seat, AActor* Target)
{
	if (!Rules || !RoomPtr.IsValid() || !Target) return;
	if (Rules->TeamOf(Seat) != 0 || !Rules->IsAlive(Seat)) return;

	AMGC_PHCharacter* Character = Cast<AMGC_PHCharacter>(GetPawnAtSeat(Seat));
	if (!Character || !Character->GetCapsuleComponent()) return;

	// 目标校验：AMGC_PHPropActor（必带标记）或 Tags 含 "MGCProp"
	if (!Target->IsA(AMGC_PHPropActor::StaticClass()) && !Target->ActorHasTag(TEXT("MGCProp"))) return;

	// 距离校验：变身距离上限（拒绝时下发回执——审计 P5）
	if (FVector::Dist(Character->GetActorLocation(), Target->GetActorLocation()) > ServerConfig.MorphRangeCm)
	{
		if (AMGC_PHPlayerState* RejectPS = GetPHPSAtSeat(Seat))
		{
			if (AMGC_PHPlayerController* RejectPC = Cast<AMGC_PHPlayerController>(RejectPS->GetOwner()))
			{
				RejectPC->Client_PHMorphRejected();
			}
		}
		return;
	}

	// 网格校验：目标须有非空网格的静态网格组件
	UStaticMeshComponent* TargetMeshComp = Target->FindComponentByClass<UStaticMeshComponent>();
	UStaticMesh* TargetMesh = TargetMeshComp ? TargetMeshComp->GetStaticMesh() : nullptr;
	if (!TargetMesh) return;

	const FBoxSphereBounds Bounds = TargetMesh->GetBounds();
	const FVector Scale = TargetMeshComp->GetComponentScale();

	// 体积血量映射（局部 bounds × 组件世界缩放；镜像负缩放逐轴取绝对值——审计 P7）
	const float VolumeCm3 = MGC_PHComputePropVolumeCm3(Bounds, Scale);

	// RelativeZ 预计算：物件底面贴到胶囊底（-半高），随服务端下发给两端摆放
	const float RelativeZ = -Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() +
		MGC_PHComputeGroundAlignDeltaZ(Bounds, Scale);

	Rules->UpdatePropMaxHp(Seat, FMGC_PHRules::VolumeToMaxHp(VolumeCm3, ServerConfig));

	FMGC_PHDisguiseInfo Info;
	Info.MeshPath = TSoftObjectPtr<UStaticMesh>(TargetMesh);
	Info.WorldScale = Scale;
	Info.RelativeZ = RelativeZ;
	Info.bValid = true;
	Character->ServerSetDisguise(Info);

	UE_LOG(LogTemp, Log, TEXT("[MGC][PH] 席位 %d 变身 %s（体积 %.0fcm³ → MaxHp %.0f）"),
		Seat, *TargetMesh->GetName(), VolumeCm3, Rules->GetMaxHp(Seat));
}

void AMGC_PHGameMode::SubmitPropLocked(int32 Seat, bool bLocked)
{
	if (bLocked && !UMGC_DeveloperSettings::GetActiveConfig().bEnablePropHuntMorphLock) return;
	if (!Rules || !RoomPtr.IsValid()) return;
	if (Rules->TeamOf(Seat) != 0 || !Rules->IsAlive(Seat)) return;

	if (AMGC_PHCharacter* Character = Cast<AMGC_PHCharacter>(GetPawnAtSeat(Seat)))
	{
		Character->ServerSetPropLocked(bLocked);
	}
}

// ---------------- 服务器工具 ----------------

AMGC_PHPlayerState* AMGC_PHGameMode::GetPHPSAtSeat(int32 Seat) const
{
	return GetPlayerStateAtSeat<AMGC_PHPlayerState>(Seat);
}

void AMGC_PHGameMode::SetSeatSpeed(int32 Seat, float Speed) const
{
	if (APawn* Pawn = GetPawnAtSeat(Seat))
	{
		if (const ACharacter* Character = Cast<ACharacter>(Pawn))
		{
			if (UCharacterMovementComponent* Movement = Character->GetCharacterMovement())
			{
				Movement->MaxWalkSpeed = Speed;
			}
		}
	}
}

void AMGC_PHGameMode::EnforceHuntersParked() const
{
	for (const TPair<int32, int32>& Pair : SeatTeams)
	{
		if (Pair.Value != 1) continue; // TeamId 1 = 猎人

		APawn* Pawn = GetPawnAtSeat(Pair.Key);
		if (!Pawn) continue;

		SetSeatSpeed(Pair.Key, 0.f);

		// 传送回各自出生点（仅水平偏离才回位：Z 向下落不算离开，避免落地抖动）
		if (const AActor* Start = FindSeatStart(Pair.Key))
		{
			if (FVector::Dist2D(Pawn->GetActorLocation(), Start->GetActorLocation()) > 50.f)
			{
				Pawn->TeleportTo(Start->GetActorLocation(), Start->GetActorRotation());
			}
		}
	}
}

// ---------------- 规则事件桥 ----------------

void AMGC_PHGameMode::HandleRulesPhase(EMGC_PHPhase NewPhase)
{
	const float SpeedScale = FMath::Max(UMGC_DeveloperSettings::GetActiveConfig().PropHuntMoveSpeedScale, 0.1f);
	const float HunterSpeed = (Section ? Section->HunterMoveSpeed : 600.f) * SpeedScale;
	const float PropSpeed = (Section ? Section->PropMoveSpeed : 450.f) * SpeedScale;

	switch (NewPhase)
	{
	case EMGC_PHPhase::Hiding:
		for (const TPair<int32, int32>& Pair : SeatTeams)
		{
			SetSeatSpeed(Pair.Key, Pair.Value == 1 ? 0.f : PropSpeed);
		}
		break;
	case EMGC_PHPhase::Hunting:
		for (const TPair<int32, int32>& Pair : SeatTeams)
		{
			SetSeatSpeed(Pair.Key, Pair.Value == 1 ? HunterSpeed : PropSpeed);
		}
		break;
	case EMGC_PHPhase::Finished:
		for (const TPair<int32, int32>& Pair : SeatTeams)
		{
			SetSeatSpeed(Pair.Key, 0.f);
		}
		break;
	}

	SyncGameState();
}

void AMGC_PHGameMode::HandleRulesKilled(int32 Victim, int32 Killer)
{
	if (AMGC_PHPlayerState* PS = GetPHPSAtSeat(Victim))
	{
		PS->ServerSetHealth(0.f, Rules ? Rules->GetMaxHp(Victim) : 0.f, false);
	}

	if (APawn* Pawn = GetPawnAtSeat(Victim))
	{
		Pawn->SetActorHiddenInGame(true);
		Pawn->SetActorEnableCollision(false);

		if (ACharacter* Character = Cast<ACharacter>(Pawn))
		{
			if (UCharacterMovementComponent* Movement = Character->GetCharacterMovement())
			{
				Movement->DisableMovement();
				Movement->Velocity = FVector::ZeroVector;
			}
		}

		if (AController* PawnController = Pawn->GetController())
		{
			PawnController->SetIgnoreMoveInput(true);
			if (AMGC_PlayerControllerBase* MGCPC = Cast<AMGC_PlayerControllerBase>(PawnController))
			{
				for (const TPair<int32, int32>& Pair : SeatTeams)
				{
					if (Pair.Key == Victim || !Rules || !Rules->IsAlive(Pair.Key)) continue;
					if (APawn* AlivePawn = GetPawnAtSeat(Pair.Key))
					{
						MGCPC->SetViewTarget(AlivePawn);
						MGCPC->Client_SpectateTarget(AlivePawn);
						break;
					}
				}
			}
		}
	}

	UE_LOG(LogTemp, Log, TEXT("[MGC][PH] 席位 %d 阵亡（击杀者 %d）"), Victim, Killer);
}

void AMGC_PHGameMode::HandleRulesFinished(EMGC_PHWinner Winner, const TArray<TArray<int32>>& Ranking)
{
	SyncGameState();

	if (bResultSettled || !RoomPtr.IsValid()) return;
	bResultSettled = true;

	FMGC_MatchResult Result;
	Result.Outcome = EMGC_MatchOutcome::Completed;

	int32 Rank = 1;
	for (const TArray<int32>& Group : Ranking)
	{
		for (const int32 Seat : Group)
		{
			FMGC_PlayerResult Entry;
			Entry.Player = RoomPtr->GetPlayerAtSeat(Seat);
			Entry.SeatIndex = Seat;
			Entry.Rank = Rank;
			Entry.Score = (Rank == 1) ? 100 : 0;
			Entry.bWinner = (Rank == 1);
			Result.PlayerResults.Add(Entry);
		}
		++Rank;
	}

	UE_LOG(LogTemp, Log, TEXT("[MGC][PH] 比赛结束：胜方 %s，进入框架结算"),
		Winner == EMGC_PHWinner::Hunters ? TEXT("猎人") :
		Winner == EMGC_PHWinner::Props ? TEXT("伪装者") : TEXT("无"));
	SettleMatch(Result);
}

void AMGC_PHGameMode::SyncGameState()
{
	AMGC_PHGameState* PHGS = GetGameState<AMGC_PHGameState>();
	if (!PHGS || !Rules) return;

	const float Duration = (Rules->GetPhase() == EMGC_PHPhase::Hiding) ? ServerConfig.HidingSeconds :
		(Rules->GetPhase() == EMGC_PHPhase::Hunting) ? ServerConfig.HuntingSeconds : 0.f;
	const float PhaseStartMatchTime = Rules->GetTime() - (Duration - Rules->GetPhaseTimeRemaining());

	PHGS->SyncMatchClock(Rules->GetTime());
	if (Rules->GetPhase() != EMGC_PHPhase::Finished || PHGS->GetPHPhase() != EMGC_PHPhase::Finished)
	{
		PHGS->SetPHPhase(Rules->GetPhase(), PhaseStartMatchTime);
	}
	PHGS->SetWinner(Rules->GetWinner());
}

// ---------------- 默认道具场 ----------------

void AMGC_PHGameMode::EnsureDefaultPropField()
{
	UWorld* World = GetWorld();
	if (!World) return;

	// 世界已有道具（Tags 含 "MGCProp"）→ 不生成（地图手工摆场优先）
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (It->ActorHasTag(TEXT("MGCProp"))) return;
	}

	const int32 Count = Section ? Section->NumDefaultProps : 24;
	const float RingRadius = Section ? Section->PropRingRadius : 900.f;
	const TArray<TSoftObjectPtr<UStaticMesh>>& Meshes = Section->PropMeshes;
	const TArray<FVector>& Scales = Section->PropScales;

	// 道具场中心：席位出生点质心（退化为世界原点）
	FVector Center = FVector::ZeroVector;
	int32 StartCount = 0;
	for (TActorIterator<APlayerStart> It(World); It; ++It)
	{
		if (const AMGC_PlayerStart* Start = Cast<AMGC_PlayerStart>(*It))
		{
			if (!Start->bSpectatorStart && Start->SeatIndex != INDEX_NONE)
			{
				Center += Start->GetActorLocation();
				++StartCount;
			}
		}
	}
	if (StartCount > 0)
	{
		Center /= static_cast<double>(StartCount);
	}

	FRandomStream PropRng(FMath::Rand());
	const int32 RingCount = (Count + 1) / 2;

	int32 SpawnedCount = 0;
	for (int32 i = 0; i < Count; ++i)
	{
		float Angle = 0.f;
		float Radius = 0.f;
		if (i < RingCount)
		{
			Angle = 2.f * PI * i / FMath::Max(RingCount, 1) + PropRng.FRand() * 0.1f;
			Radius = RingRadius * (0.9f + 0.2f * PropRng.FRand());
		}
		else
		{
			Angle = 2.f * PI * PropRng.FRand();
			Radius = RingRadius * 0.55f * PropRng.FRand();
		}

		const FVector XY = Center + FVector(FMath::Cos(Angle) * Radius, FMath::Sin(Angle) * Radius, 0.f);

		int32 MeshIndex = 0;
		if (Meshes.Num() > 0 && Scales.Num() > 0)
		{
			MeshIndex = PropRng.RandRange(0, FMath::Min(Meshes.Num(), Scales.Num()) - 1);
		}
		else if (Meshes.Num() > 0)
		{
			MeshIndex = PropRng.RandRange(0, Meshes.Num() - 1);
		}
		const TSoftObjectPtr<UStaticMesh> MeshPath = Meshes.IsValidIndex(MeshIndex)
			? Meshes[MeshIndex]
			: TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cube.Cube")));
		const FVector Scale = Scales.IsValidIndex(MeshIndex) ? Scales[MeshIndex] : FVector::OneVector;

		float Z = Center.Z;
		FHitResult GroundHit;
		if (World->LineTraceSingleByChannel(GroundHit,
			XY + FVector(0.f, 0.f, 600.f), XY - FVector(0.f, 0.f, 600.f),
			ECC_Visibility, FCollisionQueryParams(SCENE_QUERY_STAT(MGC_PHPropGround), false)))
		{
			Z = GroundHit.ImpactPoint.Z;
		}

		if (UStaticMesh* SpawnMesh = MeshPath.LoadSynchronous())
		{
			Z += MGC_PHComputeGroundAlignDeltaZ(SpawnMesh->GetBounds(), Scale);
		}

		const FTransform SpawnTransform(FRotator(0.f, PropRng.FRand() * 360.f, 0.f), FVector(XY.X, XY.Y, Z));
		AMGC_PHPropActor* Prop = World->SpawnActorDeferred<AMGC_PHPropActor>(
			AMGC_PHPropActor::StaticClass(), SpawnTransform, this, nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (Prop)
		{
			Prop->PropMesh = MeshPath;
			Prop->PropScale = Scale;
			Prop->FinishSpawning(SpawnTransform);
			++SpawnedCount;
		}
	}

	UE_LOG(LogTemp, Log, TEXT("[MGC][PH] 默认道具场已生成：%d/%d 个道具（外圈半径 %.0fcm）"),
		SpawnedCount, Count, RingRadius);
}
