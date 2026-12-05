// Copyright @Cooker Dev

#include "Actors/MGC_FloorArena.h"

#include "Solvers/MGC_FloorGrid.h"
#include "Actors/MGC_FloorTile.h"
#include "Actors/MGC_FloorCharacter.h"
#include "Actors/MGC_FloatingTextActor.h"
#include "Actors/MGC_PlayerStart.h"
#include "Actors/MGC_PlayerStateBase.h"
#include "Actors/MGC_RoomState.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Actors/MGC_FloorGameState.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

// 播报配色（Framework/MGC_FloatingTextActor.h 头注推荐色：金/成功绿/警示红）
static const FLinearColor FloorAnnounceGold(1.0f, 0.82f, 0.25f);
static const FLinearColor FloorAnnounceGreen(0.25f, 0.85f, 0.35f);
static const FLinearColor FloorAnnounceRed(0.95f, 0.25f, 0.25f);

AMGC_FloorArena::AMGC_FloorArena()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	bAlwaysRelevant = true;
	NetDormancy = DORM_Never;
}

void AMGC_FloorArena::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION(AMGC_FloorArena, Config, COND_None);
}

AMGC_FloorArena* AMGC_FloorArena::Get(const UObject* WorldContextObject)
{
	UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull) : nullptr;
	if (!World) return nullptr;

	// 单场一池：取第一个竞技场（未初始化的模板 CDO 已被迭代器排除）
	for (TActorIterator<AMGC_FloorArena> It(World); It; ++It)
	{
		return *It;
	}
	return nullptr;
}

void AMGC_FloorArena::BeginPlay()
{
	Super::BeginPlay();

	// Bug#1：两端都立即建场。旧实现仅权威端建场、客户端等 OnRep_Config ——
	// 而 Config 与 CDO 同值时属性无 delta 不复制，OnRep 永不触发，客户端永远空场。
	// BuildArena 幂等（先销毁旧砖再重建）；Config 真发生变化时 OnRep_Config 仍会以复制值重建。
	BuildArenaIfNeeded();

	BindToGameState();
}

void AMGC_FloorArena::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(GameStateBindRetryTimer);
	}
	Super::EndPlay(EndPlayReason);
}

void AMGC_FloorArena::BindToGameState()
{
	if (bBoundToGameState) return;

	UWorld* World = GetWorld();
	if (!World) return;

	if (AMGC_FloorGameState* FloorGS = World->GetGameState<AMGC_FloorGameState>())
	{
		// 绑定成功：清掉可能仍挂着的重试定时器
		World->GetTimerManager().ClearTimer(GameStateBindRetryTimer);
		GameStateBindRetryCount = 0;

		FloorGS->OnNetTileTriggeredNative.AddUObject(this, &AMGC_FloorArena::HandleNetTileTriggered);
		// 本地播报：消费 GS 复制委托（服务端本端立即广播 / 客户端 OnRep 广播，两路同构）
		FloorGS->OnMatchClockUpdated.AddDynamic(this, &AMGC_FloorArena::HandleMatchClockUpdated);
		FloorGS->OnFloorPhaseChanged.AddDynamic(this, &AMGC_FloorArena::HandleFloorPhaseChanged);
		FloorGS->OnEliminatedSeatsChanged.AddDynamic(this, &AMGC_FloorArena::HandleEliminatedSeatsChanged);
		// 播报基线：绑定时数组里已有的淘汰按历史处理（晚加入/重连不重播旧 OUT!）
		AnnouncedEliminatedCount = FloorGS->GetEliminatedSeats().Num();
		LastAnnouncedPhase = FloorGS->GetFloorPhase();
		bBoundToGameState = true;
		for (const FMGC_TileTriggerNet& Trigger : FloorGS->GetTriggeredTiles())
		{
			ApplyTriggerNet(Trigger.TileId, Trigger.TriggerTime, Trigger.Delay);
		}
		return;
	}

	// 附注 A 加固：GameState 生成（PreInitializeComponents）晚于 Arena BeginPlay，
	// 或客户端 GameState 通道尚未就绪 —— 0.5s 重试，最多 10 次防无限
	if (GameStateBindRetryCount < MaxGameStateBindRetries)
	{
		++GameStateBindRetryCount;
		World->GetTimerManager().SetTimer(GameStateBindRetryTimer, this, &AMGC_FloorArena::RetryBindToGameState, 0.5f, false);
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("[MGC][Floor] Arena 绑定 GameState 失败：%d 次重试后放弃"), MaxGameStateBindRetries);
	}
}

void AMGC_FloorArena::RetryBindToGameState()
{
	BindToGameState();
}

void AMGC_FloorArena::OnRep_Config()
{
	// 客户端收到服务端权威 Config 后总是重建场地，确保与服务端布局完全一致
	bBuilt = true;
	BuildArena();
	BindToGameState();
}

void AMGC_FloorArena::HandleNetTileTriggered(const FMGC_TileTriggerNet& Trigger)
{
	ApplyTriggerNet(Trigger.TileId, Trigger.TriggerTime, Trigger.Delay);
}

void AMGC_FloorArena::BuildArenaIfNeeded()
{
	if (bBuilt) return;
	bBuilt = true;
	BuildArena();
}

void AMGC_FloorArena::BuildArena()
{
	UWorld* World = GetWorld();
	if (!World) return;

	// 清理旧地砖（幂等重建）
	for (AMGC_FloorTile* Tile : Tiles)
	{
		if (IsValid(Tile))
		{
			Tile->Destroy();
		}
	}
	Tiles.Reset();

	TArray<FVector> Positions;
	const int32 Count = FMGC_FloorGrid::ComputeLayout(Config, Positions);

	FActorSpawnParameters Params;
	Params.Owner = this;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	for (int32 Id = 0; Id < Count; ++Id)
	{
		AMGC_FloorTile* Tile = World->SpawnActor<AMGC_FloorTile>(Positions[Id], FRotator::ZeroRotator, Params);
		if (Tile)
		{
			Tile->InitTile(Id, Config);
			Tiles.Add(Tile);
		}
	}

	// 席位出生点：外圈均布、面向圆心（本地生成，不复制；服务器用于框架对号入座）
	for (AMGC_PlayerStart* Start : SeatStarts)
	{
		if (IsValid(Start))
		{
			Start->Destroy();
		}
	}
	SeatStarts.Reset();

	const int32 NumStarts = FMath::Max(NumSeatStarts, 1);
	const float RingRadius = FMath::Max(Config.GridRadius - 1, 1) * Config.TileSize;
	for (int32 Seat = 0; Seat < NumStarts; ++Seat)
	{
		const float Angle = 2.f * PI * Seat / NumStarts;
		const FVector Location(FMath::Cos(Angle) * RingRadius, FMath::Sin(Angle) * RingRadius, 120.f);
		const FRotator Rotation(0.f, FMath::RadiansToDegrees(Angle) + 180.f, 0.f);

		AMGC_PlayerStart* Start = World->SpawnActor<AMGC_PlayerStart>(Location, Rotation, Params);
		if (Start)
		{
			Start->SeatIndex = Seat;
			Start->PlayerStartTag = FName(*FString::Printf(TEXT("MGCSeat%d"), Seat));
			SeatStarts.Add(Start);
		}
	}

	// 场地配置就绪或客户端 OnRep_Config 到达时，同步刷新所有角色的移动参数
	for (TActorIterator<AMGC_FloorCharacter> It(World); It; ++It)
	{
		It->ApplyMovementConfig();
	}

	UE_LOG(LogTemp, Log, TEXT("[MGC][Floor] 竞技场已生成：%d 块地砖，%d 个席位出生点"), Tiles.Num(), SeatStarts.Num());
}

AMGC_FloorTile* AMGC_FloorArena::GetTileById(int32 TileId) const
{
	return Tiles.IsValidIndex(TileId) ? Tiles[TileId].Get() : nullptr;
}

void AMGC_FloorArena::ApplyTriggerNet(int32 TileId, float TriggerTime, float Delay)
{
	if (AMGC_FloorTile* Tile = GetTileById(TileId))
	{
		Tile->ApplyTrigger(TriggerTime, Delay);
	}
}

// ---------------- 本地播报（纯表现） ----------------

void AMGC_FloorArena::HandleMatchClockUpdated(int32 SyncedMatchSeconds)
{
	const UWorld* World = GetWorld();
	const AMGC_FloorGameState* FloorGS = World ? World->GetGameState<AMGC_FloorGameState>() : nullptr;
	if (!FloorGS) return;

	const EMGC_FloorPhase Phase = FloorGS->GetFloorPhase();
	if (Phase == EMGC_FloorPhase::Countdown)
	{
		// 3-2-1 大数字（金）：委托本身即整秒粒度（框架 FMGC_OnCountdownUpdated 为 int32），
		// 按剩余整秒去重保证每秒只播一次；rise=0 原地更替，数字序列更稳
		const int32 SecondsLeft = FMath::CeilToInt(Config.Countdown - static_cast<float>(SyncedMatchSeconds));
		if (SecondsLeft > 0 && SecondsLeft != LastCountdownNumber)
		{
			LastCountdownNumber = SecondsLeft;
			// 字号基准 120cm：斜俯视相机距砖盘约 1300-1500cm，约屏占 7%（1080p 约 80px）
			AnnounceCenter(FText::AsNumber(SecondsLeft), FloorAnnounceGold, 1.0f, 0.f, 120.f);
		}
	}
	else
	{
		LastCountdownNumber = 0; // 防御：数字序列随阶段复位
	}

	// 猝死预警（红大字，一次性）：规则层时间轴 Countdown 阶段自 0 起跑 Config.Countdown 秒 →
	// Playing 起点 = Config.Countdown，MatchClock 即规则层时间，客户端用本地 Config 纯推导
	// （晚加入者同式成立）；阈值按整秒粒度判越，横幅时刻与规则层起爆差 ≤1s，播报可接受
	if (Phase == EMGC_FloorPhase::Playing && !bSuddenDeathAnnounced &&
		static_cast<float>(SyncedMatchSeconds) >= Config.Countdown + Config.MaxMatchTime)
	{
		bSuddenDeathAnnounced = true;
		AnnounceCenter(FText::FromString(TEXT("SUDDEN DEATH!")), FloorAnnounceRed, 2.0f, 25.f, 120.f);
	}
}

void AMGC_FloorArena::HandleFloorPhaseChanged(EMGC_FloorPhase NewPhase)
{
	// GO!（绿）：仅本地亲历 Countdown → Playing 转换时播报（晚加入直接处于 Playing 不播）
	if (NewPhase == EMGC_FloorPhase::Playing && LastAnnouncedPhase == EMGC_FloorPhase::Countdown)
	{
		AnnounceCenter(FText::FromString(TEXT("GO!")), FloorAnnounceGreen, 0.9f, 60.f, 100.f);
	}
	LastAnnouncedPhase = NewPhase;
}

void AMGC_FloorArena::HandleEliminatedSeatsChanged(const TArray<int32>& EliminatedSeats)
{
	const UWorld* World = GetWorld();

	for (int32 Index = AnnouncedEliminatedCount; Index < EliminatedSeats.Num(); ++Index)
	{
		const int32 Seat = EliminatedSeats[Index];

		// OUT!（红）：席位出生点即"席位位置"的本地确定性锚点（外圈按席位号分角度，观战可辨认）；
		// 越界席位兜底回场地中心
		FVector OutLocation = GetActorLocation() + FVector(0.f, 0.f, CenterAnnounceHeight);
		if (SeatStarts.IsValidIndex(Seat) && SeatStarts[Seat])
		{
			OutLocation = SeatStarts[Seat]->GetActorLocation();
		}
		AnnounceAt(OutLocation, FText::FromString(TEXT("OUT!")), FloorAnnounceRed, 1.2f, 60.f, 55.f);

		// LEFT: N（白）：场地中心剩余人数
		const int32 Alive = ComputeAliveCount(EliminatedSeats);
		if (Alive != INDEX_NONE)
		{
			AnnounceCenter(FText::FromString(FString::Printf(TEXT("LEFT: %d"), Alive)), FLinearColor::White, 1.2f, 30.f, 65.f);
		}

		// ELIMINATED（红大字，驻留 2s）：仅淘汰者本人视角；抬升一层避开同刻的 LEFT: N。
		// 取首个 PC（与 SpawnFloatingText 面向相机的取法同款）；专服上即使误配对也无输出
		//（AnnounceAt 对 NM_DedicatedServer 直接短路）
		APlayerController* LocalPC = World ? World->GetFirstPlayerController() : nullptr;
		const AMGC_PlayerStateBase* LocalPS = LocalPC ? Cast<AMGC_PlayerStateBase>(LocalPC->PlayerState) : nullptr;
		if (LocalPS && LocalPS->SeatIndex == Seat)
		{
			AnnounceCenter(FText::FromString(TEXT("ELIMINATED")), FloorAnnounceRed, 2.0f, 25.f, 150.f, 140.f);
		}
	}

	AnnouncedEliminatedCount = EliminatedSeats.Num();
}

void AMGC_FloorArena::AnnounceCenter(const FText& Text, const FLinearColor& Color, float LifeSeconds, float RiseSpeed, float WorldSize, float HeightBonus) const
{
	// 砖盘以布局坐标原点为中心（BuildArena 直接按布局坐标生成地砖，Arena 生成于原点），
	// Actor 位置抬升 CenterAnnounceHeight 即砖盘上空中心
	AnnounceAt(GetActorLocation() + FVector(0.f, 0.f, CenterAnnounceHeight + HeightBonus), Text, Color, LifeSeconds, RiseSpeed, WorldSize);
}

void AMGC_FloorArena::AnnounceAt(const FVector& Location, const FText& Text, const FLinearColor& Color, float LifeSeconds, float RiseSpeed, float WorldSize) const
{
	UWorld* World = GetWorld();
	if (!World || GetNetMode() == NM_DedicatedServer)
	{
		return; // 纯本地表现：专服无观众不播
	}

	AMGC_FloatingTextActor::SpawnFloatingText(World, Location, Text, Color, LifeSeconds, RiseSpeed, WorldSize * AnnounceTextScale);
}

int32 AMGC_FloorArena::ComputeAliveCount(const TArray<int32>& EliminatedSeats) const
{
	const AMGC_RoomState* Room = AMGC_RoomState::Get(this);
	if (!Room) return INDEX_NONE;

	// 非空席位且不在淘汰集合 = 规则层存活集合（断线未释放的 Disconnected 席位仍可重连，计入存活）
	int32 Alive = 0;
	for (int32 Seat = 0; Seat < Room->Seats.Num(); ++Seat)
	{
		if (Room->Seats[Seat].State != EMGC_PlayerSlotState::Empty && !EliminatedSeats.Contains(Seat))
		{
			++Alive;
		}
	}
	return Alive;
}
