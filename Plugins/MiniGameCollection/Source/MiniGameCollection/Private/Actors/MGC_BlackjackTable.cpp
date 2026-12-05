// Copyright @Cooker Dev

#include "Actors/MGC_BlackjackTable.h"

#include "Actors/MGC_PlayingCardActor.h"
#include "Actors/MGC_PlayerStateBase.h"
#include "Actors/MGC_FloatingTextActor.h"
#include "Settings/MGC_DeveloperSettings.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"

AMGC_BlackjackTable::AMGC_BlackjackTable()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	bAlwaysRelevant = true;
	NetDormancy = DORM_Never;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));

	// 桌心下注提示牌（DDZ StatusText 同款：平铺朝上常驻；文本/可见性/朝向各端本地刷新，组件属性不复制）
	BetHintText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("BetHintText"));
	BetHintText->SetupAttachment(RootComponent);
	BetHintText->SetRelativeLocation(FVector(0.f, 0.f, 2.f)); // 桌心（发牌前中心无卡牌，不下坠穿面）
	BetHintText->SetRelativeRotation(FRotator(90.f, 0.f, 180.f)); // 平铺朝上（卡牌牌面同款）
	BetHintText->SetHorizontalAlignment(EHTA_Center);
	BetHintText->SetTextRenderColor(FColor(255, 209, 64)); // 金
	BetHintText->SetWorldSize(9.f);
	// 纯视觉体不挡 ECC_Visibility 线迹（FloatingTextActor 同款）
	BetHintText->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	// 行动席位光圈：引擎 Cylinder（50cm 半径 / 100cm 高）压成地表薄盘（半径/位置随回合本地刷新）。
	// 项目无专属半透明材质，以 BasicShapeMaterial 的 Color 向量参数调绿近似光环（不透明）
	ActiveSeatRing = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ActiveSeatRing"));
	ActiveSeatRing->SetupAttachment(RootComponent);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderMeshFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (CylinderMeshFinder.Succeeded())
	{
		ActiveSeatRing->SetStaticMesh(CylinderMeshFinder.Object);
	}
	ActiveSeatRing->SetRelativeScale3D(FVector(ActiveRingRadius / 50.f, ActiveRingRadius / 50.f, 0.006f)); // 0.6cm 薄盘
	ActiveSeatRing->SetRelativeLocation(FVector(0.f, 0.f, 0.4f)); // 稍高于地面（卡牌地图 Floor 在 Z=0）
	ActiveSeatRing->SetVisibility(false);
	ActiveSeatRing->SetCollisionEnabled(ECollisionEnabled::NoCollision); // 纯视觉体不挡 ECC_Visibility 线迹
	ActiveSeatRing->SetCastShadow(false);
}

void AMGC_BlackjackTable::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION(AMGC_BlackjackTable, RepPhase, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_BlackjackTable, RepActivePlayer, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_BlackjackTable, RepPlayers, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_BlackjackTable, RepDealerVisibleIds, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_BlackjackTable, RepDealerRevealed, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_BlackjackTable, RepDeck, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_BlackjackTable, RepNet, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_BlackjackTable, RepMinBet, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_BlackjackTable, RepStateVersion, COND_None);
}

void AMGC_BlackjackTable::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(DealerRevealFlipHandle);
		World->GetTimerManager().ClearTimer(SettleAnnounceHandle);
	}
	for (AMGC_PlayingCardActor* Card : AllSpawnedCards)
	{
		if (IsValid(Card)) Card->Destroy();
	}
	AllSpawnedCards.Reset();
	LocalCards.Reset();
	PendingRevealFlipCards.Reset();
	Super::EndPlay(EndPlayReason);
}

void AMGC_BlackjackTable::InitGame(int32 NumPlayers, int32 InSeed)
{
	InitGame(NumPlayers, NumPlayers, InSeed);
}

void AMGC_BlackjackTable::InitGame(int32 NumPlayers, int32 ExpectedBettors, int32 InSeed)
{
	if (!HasAuthority()) return;

	Seed = InSeed;
	State.StartRound(NumPlayers, ExpectedBettors, Seed);
	SyncRepState();
}

bool AMGC_BlackjackTable::HandleBet(int32 PlayerIndex, int32 Tier)
{
	if (!HasAuthority()) return false;

	const float MinBetScale = FMath::Max(UMGC_DeveloperSettings::GetActiveConfig().BlackjackMinBetScale, 0.1f);
	const int32 EffectiveMinBet = FMath::Max(1, FMath::RoundToInt(State.MinBet * MinBetScale));
	const int32 Amount = EffectiveMinBet << FMath::Clamp(Tier, 0, 2);
	if (!State.PlaceBet(PlayerIndex, Amount)) return false;
	SyncRepState();
	return true;
}

bool AMGC_BlackjackTable::HandleHit(int32 PlayerIndex)
{
	if (!HasAuthority() || !State.Hit(PlayerIndex)) return false;
	SyncRepState();
	return true;
}

bool AMGC_BlackjackTable::HandleStand(int32 PlayerIndex)
{
	if (!HasAuthority() || !State.Stand(PlayerIndex)) return false;
	SyncRepState();
	return true;
}

bool AMGC_BlackjackTable::HandleDouble(int32 PlayerIndex)
{
	if (!UMGC_DeveloperSettings::GetActiveConfig().bEnableBlackjackDoubleDown) return false;
	if (!HasAuthority() || !State.DoubleDown(PlayerIndex)) return false;
	SyncRepState();
	return true;
}

bool AMGC_BlackjackTable::HandleSkipBettor(int32 PlayerIndex)
{
	if (!HasAuthority() || !State.SkipBettor(PlayerIndex)) return false;
	SyncRepState();
	return true;
}

bool AMGC_BlackjackTable::HandleForceStand(int32 PlayerIndex)
{
	if (!HasAuthority() || !State.ForceStand(PlayerIndex)) return false;
	SyncRepState();
	return true;
}

void AMGC_BlackjackTable::SyncRepState()
{
	RepPhase = State.Phase;
	RepActivePlayer = State.ActivePlayer;
	RepPlayers = State.Players;
	RepDealerRevealed = State.bDealerRevealed;
	RepDealerVisibleIds.Reset();
	const int32 VisibleCount = State.bDealerRevealed ? State.DealerIds.Num() : FMath::Min(1, State.DealerIds.Num());
	for (int32 Index = 0; Index < VisibleCount; ++Index)
	{
		RepDealerVisibleIds.Add(State.DealerIds[Index]);
	}
	RepDeck = State.Deck;
	RepNet.Reset();
	for (const FMGC_BJPlayerView& PlayerView : State.Players)
	{
		RepNet.Add(PlayerView.Net);
	}
	const float MinBetScale = FMath::Max(UMGC_DeveloperSettings::GetActiveConfig().BlackjackMinBetScale, 0.1f);
	RepMinBet = FMath::Max(1, FMath::RoundToInt(State.MinBet * MinBetScale));
	++RepStateVersion;
	RebuildVisuals();
	HandleStateChangedVisuals();
	OnStateChanged.Broadcast();

	if (State.Phase == EMGC_BJPhase::Over)
	{
		TArray<int32> Net;
		for (const FMGC_BJPlayerView& PlayerView : State.Players)
		{
			Net.Add(PlayerView.Net);
		}
		OnRoundOver.Broadcast(Net);
	}
}

int32 AMGC_BlackjackTable::GetLocalPlayerIndex() const
{
	const APlayerController* PC = UGameplayStatics::GetPlayerController(GetWorld(), 0);
	const AMGC_PlayerStateBase* PS = PC ? Cast<AMGC_PlayerStateBase>(PC->PlayerState) : nullptr;
	return PS && PS->IsSeated() && PS->SeatIndex < RepPlayers.Num() ? PS->SeatIndex : INDEX_NONE;
}

void AMGC_BlackjackTable::OnRep_StateVersion()
{
	// 客户端终局补广播（BUG-5）：头文件承诺 OnRoundOver"各端触发"，服务端路径由 SyncRepState 广播，
	// 客户端在此检测 RepPhase →Over 跳变补一次；首帧初始复制只记录缓存不广播
	const bool bFirstSeen = !bHasSeenRepState;
	const EMGC_BJPhase WasPhase = LastSeenPhase;
	LastSeenPhase = RepPhase;
	bHasSeenRepState = true;

	RebuildVisuals();
	HandleStateChangedVisuals();
	OnStateChanged.Broadcast();

	if (!bFirstSeen && RepPhase == EMGC_BJPhase::Over && WasPhase != EMGC_BJPhase::Over)
	{
		OnRoundOver.Broadcast(RepNet);
	}
}

void AMGC_BlackjackTable::GetSeatBasis(int32 PlayerIndex, FVector& OutSeatPos, FVector& OutForward) const
{
	// 5 席沿 -Y 弧线排开（庄家在 +Y 侧）：席位 0 居中
	const int32 CenterSeat = 2;
	const float SpreadDeg = 28.f;
	const float AngleDeg = (PlayerIndex - CenterSeat) * SpreadDeg;
	const float AngleRad = FMath::DegreesToRadians(AngleDeg);
	const FVector Dir(FMath::Sin(AngleRad), -1.f, 0.f); // 桌心指向席位（偏左偏右）
	OutSeatPos = Dir.GetSafeNormal() * SeatRadius;
	OutForward = -OutSeatPos.GetSafeNormal();
}

AMGC_PlayingCardActor* AMGC_BlackjackTable::FindLocalCard(int32 CardId) const
{
	const TObjectPtr<AMGC_PlayingCardActor>* Found = LocalCards.Find(CardId);
	return Found ? Found->Get() : nullptr;
}

AMGC_PlayingCardActor* AMGC_BlackjackTable::SpawnLocalCard(int32 CardId, const FVector& WorldPos, const FRotator& Facing, bool bFaceUp)
{
	UWorld* World = GetWorld();
	if (!World) return nullptr;

	FActorSpawnParameters Params;
	Params.Owner = this;
	AMGC_PlayingCardActor* Card = World->SpawnActor<AMGC_PlayingCardActor>(AMGC_PlayingCardActor::StaticClass(), WorldPos, Facing, Params);
	if (!Card) return nullptr;

	AllSpawnedCards.Add(Card);

	if (RepDeck.IsValidIndex(CardId))
	{
		Card->InitCard(CardId, RepDeck[CardId]);
		Card->SetFaceUp(bFaceUp);
		LocalCards.Add(CardId, Card);
	}
	else
	{
		Card->InitCard(INDEX_NONE, FMGC_PlayingCard());
		Card->SetFaceUp(false);
	}
	return Card;
}

void AMGC_BlackjackTable::RebuildVisuals()
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		// 纯本地表现：专用服务器无观众（卡牌 Actor SetReplicates(false)，DDZ BUG-9 同款短路），
		// 跳过每次动作约十余个 Actor 的无谓 Spawn/Destroy
		return;
	}

	// 本帧演出输入快照：预热帧（中途加入/首帧初始复制）只落位不播演出；
	// PrevVisibleIds 判定"新出现的牌"（仅新牌重掷发牌演出，旧牌不重演）
	const bool bPrimed = bLocalVisualsPrimed;
	const TSet<int32> PrevVisibleIds = LastSeenVisibleCardIds;
	// 庄家揭示跳变（false→true）：暗牌先扣放滑入，落位后翻正（翻牌感）
	const bool bJustRevealed = bPrimed && RepDealerRevealed && !bLastSeenDealerRevealed;

	for (AMGC_PlayingCardActor* Card : AllSpawnedCards)
	{
		if (IsValid(Card))
		{
			Card->Destroy();
		}
	}
	AllSpawnedCards.Reset();
	LocalCards.Reset();

	const int32 LocalSeat = GetLocalPlayerIndex();
	FRotator DealerFacing(0.f, 90.f, 0.f);
	if (LocalSeat != INDEX_NONE)
	{
		FVector LocalSeatPos;
		FVector LocalForward;
		GetSeatBasis(LocalSeat, LocalSeatPos, LocalForward);
		DealerFacing = FRotator(0.f, FMath::RadiansToDegrees(FMath::Atan2(LocalForward.Y, LocalForward.X)), 0.f);
	}
	TArray<TObjectPtr<AMGC_PlayingCardActor>> NewlyDealt;      // 本帧新出现（重掷发牌演出）
	TArray<TWeakObjectPtr<AMGC_PlayingCardActor>> RevealFlips; // 揭示帧扣放待翻正的暗牌

	// 1) 庄家区（+Y 侧，正对玩家弧线正立排开，从左向右发牌）
	{
		const int32 Num = RepDealerVisibleIds.Num();
		for (int32 Index = 0; Index < Num; ++Index)
		{
			const int32 CardId = RepDealerVisibleIds[Index];
			const FVector Offset = FVector(-(Index - FMath::Max(Num - 1, 1) * 0.5f) * 8.4f, 58.f, 2.0f);
			// 揭示跳变帧：暗牌（第 2 张，与占位同槽 BUG-8）先扣放生成、落位后翻正；
			// 庄家补牌等其余新牌正常明发
			const bool bSpawnFaceDown = bJustRevealed && Index == 1 && !PrevVisibleIds.Contains(CardId);
			if (AMGC_PlayingCardActor* Card = SpawnLocalCard(CardId, GetActorLocation() + Offset, DealerFacing, !bSpawnFaceDown))
			{
				if (!PrevVisibleIds.Contains(CardId))
				{
					NewlyDealt.Add(Card);
				}
				if (bSpawnFaceDown)
				{
					RevealFlips.Add(Card);
				}
			}
		}
		// 暗牌占位（BUG-8）：套用与明牌相同的网格公式取末槽（按 揭示后总张数 = 可见数+1 计），
		// 揭示瞬间牌面不再跳位
		if (!RepDealerRevealed)
		{
			const int32 TotalSlots = RepDealerVisibleIds.Num() + 1;
			const float LastSlotX = -(static_cast<float>(TotalSlots - 1) - FMath::Max(TotalSlots - 1, 1) * 0.5f) * 8.4f;
			SpawnLocalCard(INDEX_NONE, GetActorLocation() + FVector(LastSlotX, 58.f, 2.0f), DealerFacing, false);
		}
	}

	// 2) 玩家手牌（各席位前，明牌，牌顶沿各席位视线正立）
	for (int32 Player = 0; Player < RepPlayers.Num(); ++Player)
	{
		const FMGC_BJPlayerView& PlayerView = RepPlayers[Player];
		if (PlayerView.CardIds.Num() == 0)
		{
			continue;
		}

		FVector SeatPos;
		FVector Forward;
		GetSeatBasis(Player, SeatPos, Forward);
		const FVector Right = FVector::CrossProduct(FVector::UpVector, Forward);
		const FRotator SeatFacing(0.f, FMath::RadiansToDegrees(FMath::Atan2(Forward.Y, Forward.X)), 0.f);
		// GetSeatBasis 返回的是桌面局部偏移，须叠加牌桌世界位置（BUG-2：漏加导致牌桌离开原点时手牌漂移到原点）
		const FVector HandCenter = GetActorLocation() + SeatPos + Forward * 40.f + FVector(0.f, 0.f, 2.0f);
		const int32 Num = PlayerView.CardIds.Num();

		for (int32 Index = 0; Index < Num; ++Index)
		{
			const FVector Offset = Right * ((Index - (Num - 1) * 0.5f) * HandSpacing)
				+ FVector(0.f, 0.f, Index * 0.05f);
			if (AMGC_PlayingCardActor* Card = SpawnLocalCard(PlayerView.CardIds[Index], HandCenter + Offset, SeatFacing, true))
			{
				if (!PrevVisibleIds.Contains(PlayerView.CardIds[Index]))
				{
					NewlyDealt.Add(Card);
				}
				if (Player == LocalSeat && RepActivePlayer == Player && RepPhase == EMGC_BJPhase::PlayerTurns)
				{
					Card->SetHighlight(Index == Num - 1);
				}
			}
		}
	}

	// 3) 发牌演出（纯本地）：新出现的牌从牌堆位（桌心上方）滑入落位，PlayDealIn 到达后自动复位
	if (bPrimed && NewlyDealt.Num() > 0)
	{
		const FVector DealSource = GetActorLocation() + FVector(0.f, 0.f, DealSourceHeight);
		for (const TObjectPtr<AMGC_PlayingCardActor>& CardPtr : NewlyDealt)
		{
			if (AMGC_PlayingCardActor* Card = CardPtr.Get())
			{
				Card->PlayDealIn(DealSource);
			}
		}
	}

	// 4) 揭牌翻面（纯本地）：暗牌滑入落位后 SetFaceUp(true)，与 PlayDealIn 顺序调用形成翻牌感；
	// 定时到期前若发生重建销毁，由弱引用兜底跳过
	if (RevealFlips.Num() > 0)
	{
		PendingRevealFlipCards = MoveTemp(RevealFlips);
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().SetTimer(DealerRevealFlipHandle, this,
				&AMGC_BlackjackTable::FinishDealerRevealFlip, FMath::Max(RevealFlipDelay, 0.01f), false);
		}
	}

	// 5) 记录本帧可见牌与揭示标志（供下帧跳变检测；LocalCards 键 = 本端全部可见明牌 id）
	LastSeenVisibleCardIds.Reset();
	for (const TPair<int32, TObjectPtr<AMGC_PlayingCardActor>>& Pair : LocalCards)
	{
		LastSeenVisibleCardIds.Add(Pair.Key);
	}
	bLastSeenDealerRevealed = RepDealerRevealed;
}

void AMGC_BlackjackTable::HandleStateChangedVisuals()
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		return; // 纯本地表现：专用服务器无观众
	}
	UWorld* World = GetWorld();
	if (!World) return;

	// 爆牌反馈：席位 bBust false→true 跳变瞬间头顶 BUST!（红大字；首帧快照不播）
	if (LastSeenBust.Num() == RepPlayers.Num())
	{
		for (int32 Player = 0; Player < RepPlayers.Num(); ++Player)
		{
			if (RepPlayers[Player].bBust && !LastSeenBust[Player])
			{
				AMGC_FloatingTextActor::SpawnFloatingText(World, GetSeatHeadAnchor(Player),
					FText::FromString(TEXT("BUST!")),
					FLinearColor(0.95f, 0.25f, 0.25f), // 警示红
					1.6f, 50.f, 10.f);
			}
		}
	}
	LastSeenBust.SetNum(RepPlayers.Num());
	for (int32 Player = 0; Player < RepPlayers.Num(); ++Player)
	{
		LastSeenBust[Player] = RepPlayers[Player].bBust;
	}

	// Over 结算播报（去重；延迟等庄家翻面落幕再报点数与净分）。
	// 首帧即 Over（中途加入旧局）不播报：本局此后再无状态更新，标志位不会被补触发
	if (RepPhase == EMGC_BJPhase::Over)
	{
		if (!bSettleAnnouncedLocally && bLocalVisualsPrimed)
		{
			bSettleAnnouncedLocally = true;
			World->GetTimerManager().SetTimer(SettleAnnounceHandle, this,
				&AMGC_BlackjackTable::PlaySettleAnnouncement, FMath::Max(SettleAnnounceDelay, 0.01f), false);
		}
	}
	else
	{
		bSettleAnnouncedLocally = false;
	}

	// 桌心下注提示 + 行动席位光圈（幂等刷新，纯本地）
	RefreshBetHintTextRender();
	UpdateActiveSeatRing();

	// 本端表现已热身：其后重建才允许重掷一次性演出（发牌滑入/翻面/播报）
	bLocalVisualsPrimed = true;
}

void AMGC_BlackjackTable::RefreshBetHintTextRender()
{
	if (!BetHintText) return;

	// 仅下注阶段常驻（其余阶段隐藏）；MinBet 服务端 Section 配置经 RepMinBet 下发
	const bool bBetting = RepPhase == EMGC_BJPhase::Betting;
	BetHintText->SetVisibility(bBetting);
	if (!bBetting) return;

	// ASCII 文本（项目无 CJK 字体，TextRender 默认字体无中文字形）
	BetHintText->SetText(FText::FromString(
		FString::Printf(TEXT("BET: 1/2/3 (MIN %d)"), RepMinBet)));

	// 纯本地朝向：文字转向本机席位（DDZ StatusText 同款公式），观战/未入座保持默认北向
	float YawDeg = 0.f;
	const int32 LocalSeat = GetLocalPlayerIndex();
	if (LocalSeat != INDEX_NONE)
	{
		FVector SeatPos;
		FVector Forward;
		GetSeatBasis(LocalSeat, SeatPos, Forward);
		YawDeg = FMath::RadiansToDegrees(FMath::Atan2(Forward.Y, Forward.X));
	}
	BetHintText->SetWorldRotation(FRotator(90.f, YawDeg, 180.f));
}

void AMGC_BlackjackTable::UpdateActiveSeatRing()
{
	if (!ActiveSeatRing) return;

	// 仅玩家行动阶段显示于当前行动席位（下注/庄家/结算阶段无光圈）
	const bool bShowRing = RepPhase == EMGC_BJPhase::PlayerTurns && RepPlayers.IsValidIndex(RepActivePlayer);
	ActiveSeatRing->SetVisibility(bShowRing);
	if (!bShowRing) return;

	// 半径每次刷新（配置改动即时生效）；0.6cm 薄盘（引擎 Cylinder 50cm 半径 / 100cm 高）
	ActiveSeatRing->SetRelativeScale3D(FVector(ActiveRingRadius / 50.f, ActiveRingRadius / 50.f, 0.006f));

	// 基础材质首次显示时实例化（引擎 BasicShapeMaterial 的 Color 向量参数调绿）
	if (!ActiveSeatRingMID)
	{
		ActiveSeatRingMID = ActiveSeatRing->CreateAndSetMaterialInstanceDynamic(0);
	}
	if (ActiveSeatRingMID)
	{
		ActiveSeatRingMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.25f, 0.85f, 0.35f));
	}

	// 轮换即移动：光圈落到当前行动席位标记位（地表稍高于地面；手牌位于席位与桌心之间，
	// 与光圈径向错开互不遮挡）
	FVector SeatPos;
	FVector Forward;
	GetSeatBasis(RepActivePlayer, SeatPos, Forward);
	ActiveSeatRing->SetRelativeLocation(FVector(SeatPos.X, SeatPos.Y, 0.4f));
}

void AMGC_BlackjackTable::FinishDealerRevealFlip()
{
	// 揭示帧扣放的暗牌翻正（PlayDealIn 落位后的 SetFaceUp(true) 顺序调用，翻牌感收尾）；
	// 定时期间可能发生重建销毁：弱引用兜底仅翻正仍存活的
	for (const TWeakObjectPtr<AMGC_PlayingCardActor>& CardPtr : PendingRevealFlipCards)
	{
		if (AMGC_PlayingCardActor* Card = CardPtr.Get())
		{
			Card->SetFaceUp(true);
		}
	}
	PendingRevealFlipCards.Reset();
}

void AMGC_BlackjackTable::PlaySettleAnnouncement()
{
	UWorld* World = GetWorld();
	if (!World || RepPhase != EMGC_BJPhase::Over)
	{
		return; // 定时到期前状态已离开 Over（异常路径）不播报
	}

	// 庄家区点数：DEALER 20（依本端可见牌推导，与牌面一致）
	{
		TArray<FMGC_PlayingCard> DealerCards;
		for (const int32 CardId : RepDealerVisibleIds)
		{
			if (RepDeck.IsValidIndex(CardId))
			{
				DealerCards.Add(RepDeck[CardId]);
			}
		}
		if (DealerCards.Num() > 0)
		{
			bool bSoft = false;
			const int32 DealerValue = FMGC_BlackjackState::HandValue(DealerCards, bSoft);
			AMGC_FloatingTextActor::SpawnFloatingText(World,
				GetActorLocation() + FVector(0.f, 60.f, 25.f), // 庄家卡区（RebuildVisuals +Y 60 同位）上空
				FText::FromString(FString::Printf(TEXT("DEALER %d"), DealerValue)),
				FLinearColor::White, 1.8f, 45.f, 8.f);
		}
	}

	// 各下注席位净分：+75（绿）/ -50（红）/ PUSH（白）；未下注席位（含断线跳过者）不播报
	for (int32 Player = 0; Player < RepPlayers.Num() && Player < RepNet.Num(); ++Player)
	{
		const FMGC_BJPlayerView& PlayerView = RepPlayers[Player];
		if (PlayerView.Bet <= 0)
		{
			continue;
		}

		const int32 Net = RepNet[Player];
		FText Text;
		FLinearColor Color = FLinearColor::White;
		if (Net > 0)
		{
			Text = FText::FromString(FString::Printf(TEXT("+%d"), Net));
			Color = FLinearColor(0.25f, 0.85f, 0.35f); // 成功绿
		}
		else if (Net < 0)
		{
			Text = FText::FromString(FString::Printf(TEXT("%d"), Net)); // 负号随 int32 自带
			Color = FLinearColor(0.95f, 0.25f, 0.25f); // 警示红
		}
		else
		{
			Text = FText::FromString(TEXT("PUSH"));
		}

		AMGC_FloatingTextActor::SpawnFloatingText(World, GetSeatHeadAnchor(Player), Text, Color, 1.8f, 45.f, 8.f);
	}
}

FVector AMGC_BlackjackTable::GetSeatHeadAnchor(int32 PlayerIndex) const
{
	FVector SeatPos;
	FVector Forward;
	GetSeatBasis(PlayerIndex, SeatPos, Forward);
	// 席位标记（光圈同位）上空：漂浮字面向本机相机由 SpawnFloatingText 处理
	return GetActorLocation() + SeatPos + FVector(0.f, 0.f, 30.f);
}
