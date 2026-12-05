// Copyright @Cooker Dev

#include "Actors/MGC_JPTable.h"

#include "Actors/MGC_JPPlayerState.h"
#include "Actors/MGC_PlayingCardActor.h"
#include "Actors/MGC_FloatingTextActor.h"
#include "Settings/MGC_DeveloperSettings.h"
#include "Components/SceneComponent.h"
#include "Components/TextRenderComponent.h"
#include "Actors/MGC_PlayerStateBase.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CoreMisc.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"
#include "UObject/Class.h"
#include "UObject/UObjectGlobals.h"

namespace
{
	/** 牌型 ASCII 短码（TextRender 默认字体无 CJK 字形，牌面文字全走 ASCII；中文名留在数据层） */
	const TCHAR* JP_GetHandAscii(EMGC_PokerHandType Type)
	{
		switch (Type)
		{
		case EMGC_PokerHandType::HighCard: return TEXT("HIGH");
		case EMGC_PokerHandType::Pair: return TEXT("PAIR");
		case EMGC_PokerHandType::TwoPair: return TEXT("2PAIR");
		case EMGC_PokerHandType::ThreeOfAKind: return TEXT("TRIPS");
		case EMGC_PokerHandType::Straight: return TEXT("STRAIGHT");
		case EMGC_PokerHandType::Flush: return TEXT("FLUSH");
		case EMGC_PokerHandType::FullHouse: return TEXT("FULLHSE");
		case EMGC_PokerHandType::FourOfAKind: return TEXT("QUADS");
		case EMGC_PokerHandType::StraightFlush: return TEXT("STRFLUSH");
		default: return TEXT("?");
		}
	}

	/** 小丑触发条件 ASCII 短码（花色/奇偶/人头/牌型/张数上限/零弃牌/同色） */
	FString JP_GetConditionAscii(const FMGC_JokerDef& Joker)
	{
		switch (Joker.Condition)
		{
		case EMGC_JokerCondition::Always:
			return FString();
		case EMGC_JokerCondition::OnSuitScored:
			{
				const TCHAR* Suit = TEXT("?");
				switch (static_cast<EMGC_CardSuit>(Joker.ConditionParam))
				{
				case EMGC_CardSuit::Spades: Suit = TEXT("S"); break;
				case EMGC_CardSuit::Hearts: Suit = TEXT("H"); break;
				case EMGC_CardSuit::Clubs: Suit = TEXT("C"); break;
				case EMGC_CardSuit::Diamonds: Suit = TEXT("D"); break;
				default: break;
				}
				return FString(Suit);
			}
		case EMGC_JokerCondition::OnParityScored:
			return Joker.ConditionParam == 0 ? TEXT("EVEN") : TEXT("ODD");
		case EMGC_JokerCondition::OnFaceCardScored:
			return TEXT("FACE");
		case EMGC_JokerCondition::OnHandContainsType:
			if (Joker.ConditionParam < static_cast<int32>(EMGC_PokerHandType::HighCard) ||
				Joker.ConditionParam > static_cast<int32>(EMGC_PokerHandType::StraightFlush))
			{
				return TEXT("?");
			}
			return JP_GetHandAscii(static_cast<EMGC_PokerHandType>(Joker.ConditionParam));
		case EMGC_JokerCondition::OnHandSizeAtMost:
			return FString::Printf(TEXT("<=%d"), Joker.ConditionParam);
		case EMGC_JokerCondition::OnZeroDiscardsLeft:
			return TEXT("0DISC");
		case EMGC_JokerCondition::OnAllCardsSameColor:
			return Joker.ConditionParam == 0 ? TEXT("ALLBLK") : TEXT("ALLRED");
		default:
			return FString();
		}
	}

	/** 小丑效果 ASCII：+Nc（筹码）/ +Nm（加算倍率）/ xNm（乘算倍率），%g 去尾零 */
	FString JP_GetEffectAscii(const FMGC_JokerDef& Joker)
	{
		FString Effect;
		if (Joker.AddChips != 0)
		{
			Effect += FString::Printf(TEXT("+%dc"), Joker.AddChips);
		}
		if (!FMath::IsNearlyZero(Joker.AddMult))
		{
			Effect += FString::Printf(TEXT("+%gm"), Joker.AddMult);
		}
		if (!FMath::IsNearlyEqual(Joker.MulMult, 1.0f))
		{
			Effect += FString::Printf(TEXT("x%gm"), Joker.MulMult);
		}
		return Effect;
	}

	/** 小丑陈列架多行 ASCII 牌面：适配纵向扑克卡面，字号清晰可读 */
	FString JP_GetJokerLabel(const FMGC_JokerDef& Joker)
	{
		FString Label = FString::Printf(TEXT("JKR\n%s"), *Joker.JokerId.ToString().ToUpper());
		const FString Condition = JP_GetConditionAscii(Joker);
		if (!Condition.IsEmpty())
		{
			Label += TEXT("\n") + Condition;
		}
		const FString Effect = JP_GetEffectAscii(Joker);
		if (!Effect.IsEmpty())
		{
			Label += TEXT("\n") + Effect;
		}
		return Label;
	}

	/** 商品卡多行 ASCII 牌面 */
	FString JP_GetShopLabel(const FMGC_JPShopItem& Item)
	{
		if (Item.ItemType == EMGC_JPShopItemType::Joker) return FString::Printf(TEXT("%s\n$%d"), *JP_GetJokerLabel(Item.Joker), Item.Cost);
		return FString::Printf(TEXT("PLANET\n%s\n$%d"), JP_GetHandAscii(Item.PlanetHandType), Item.Cost);
	}
}

AMGC_JPTable::AMGC_JPTable()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	bAlwaysRelevant = true;
	NetDormancy = DORM_Never;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));

	// 规则层信号 → Tick 脏标记：无变化的帧不重复镜像/重建视觉
	Rules.OnPhaseChanged.AddLambda([this](EMGC_JPPhase) { bRulesDirty = true; });
	Rules.OnBlindSettled.AddLambda([this](int32) { bRulesDirty = true; });

	// 桌面上方常驻席位算分牌 ×4（下标 = 桌位 = 席位号 %4）：文本/位置/朝向各端本地刷新
	for (int32 Slot = 0; Slot < 4; ++Slot)
	{
		UTextRenderComponent* SeatText = CreateDefaultSubobject<UTextRenderComponent>(*FString::Printf(TEXT("SeatScoreText%d"), Slot));
		SeatText->SetupAttachment(RootComponent);
		SeatText->SetRelativeRotation(FRotator(90.f, 0.f, 180.f)); // 平铺朝上（卡牌牌面同款）
		SeatText->SetHorizontalAlignment(EHTA_Center);
		SeatText->SetVerticalAlignment(EVRTA_TextCenter);
		SeatText->SetTextRenderColor(FColor(255, 209, 64)); // 金
		SeatText->SetWorldSize(5.5f);
		// 显式无碰撞：纯视觉体不得挡 ECC_Visibility 线迹（卡牌点击/悬停命中）
		SeatText->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		SeatText->SetVisibility(false); // RefreshScoreBoard 依 RepPlayers 逐席开关
		SeatScoreTexts.Add(SeatText);
	}

	// 桌心商店倒计时牌（SHOP Ns）：显隐与文本由 TickLocalShopCountdown 本地驱动
	ShopCountdownText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("ShopCountdownText"));
	ShopCountdownText->SetupAttachment(RootComponent);
	ShopCountdownText->SetRelativeLocation(FVector(0.f, 0.f, 26.f));
	ShopCountdownText->SetRelativeRotation(FRotator(90.f, 0.f, 180.f));
	ShopCountdownText->SetHorizontalAlignment(EHTA_Center);
	ShopCountdownText->SetVerticalAlignment(EVRTA_TextCenter);
	ShopCountdownText->SetTextRenderColor(FColor(255, 209, 64)); // 金
	ShopCountdownText->SetWorldSize(8.f);
	ShopCountdownText->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ShopCountdownText->SetVisibility(false);
}

void AMGC_JPTable::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION(AMGC_JPTable, RepPhase, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_JPTable, RepBlindIndex, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_JPTable, RepBlindTarget, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_JPTable, RepPhaseTimeRemaining, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_JPTable, RepDeck, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_JPTable, RepPlayers, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_JPTable, bRepBossBlind, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_JPTable, RepDisabledSuit, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_JPTable, RepStateVersion, COND_None);
}

void AMGC_JPTable::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		FTimerManager& TM = World->GetTimerManager();
		TM.ClearTimer(DealInQuiesceHandle);
		TM.ClearTimer(TotalScoreTextHandle);
		TM.ClearTimer(JokerHighlightResetHandle);
		TM.ClearTimer(FlyOutHighlightResetHandle);
	}
	for (AMGC_PlayingCardActor* Card : AllSpawnedCards)
	{
		if (IsValid(Card)) Card->Destroy();
	}
	AllSpawnedCards.Reset();
	LocalCards.Reset();
	LocalOfferCards.Reset();
	LocalJokerRackCards.Reset();
	FlyOutCardActors.Reset();
	Super::EndPlay(EndPlayReason);
}

void AMGC_JPTable::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!HasAuthority())
	{
		// 客户端：商店倒计时纯本地显示（RepPhaseTimeRemaining 吸附 + 每帧递减）
		TickLocalShopCountdown(DeltaSeconds);
		return;
	}

	if (!Rules.bMatchOver)
	{
		bRulesDirty = false;
		Rules.Tick(DeltaSeconds);
		if (bRulesDirty)
		{
			SyncRepState();
		}

		// 商店倒计时镜像（BUG-4 数据通道）：每帧走普通属性复制；不 bump RepStateVersion、不触发视觉重建
		RepPhaseTimeRemaining = Rules.PhaseTimeRemaining;
	}

	// 服务端（listen 本机玩家）同样驱动本地倒计时显示；专用服务器在函数内短路
	TickLocalShopCountdown(DeltaSeconds);
}

void AMGC_JPTable::InitGame(const FMGC_JPConfig& InConfig, const TArray<int32>& SeatedPlayers, int32 InSeed)
{
	if (!HasAuthority()) return;

	Seed = InSeed;

	// 服务端在 Rules.OnMatchFinished（原生委托）转发动态 OnMatchFinished（GameMode 结算入口）
	if (!Rules.OnMatchFinished.IsBound())
	{
		Rules.OnMatchFinished.AddLambda([this](const TArray<TArray<int32>>& Ranking)
		{
			TArray<FMGC_JPRankGroup> Groups;
			Groups.Reserve(Ranking.Num());
			for (int32 Index = 0; Index < Ranking.Num(); ++Index)
			{
				FMGC_JPRankGroup Group;
				Group.Rank = Index + 1;
				Group.SeatIndices = Ranking[Index];
				Groups.Add(Group);
			}
			OnMatchFinished.Broadcast(Groups);
		});
	}

	Rules.InitMatch(InConfig, SeatedPlayers, InSeed);
	SyncRepState();
	SyncPrivateStates();
}

bool AMGC_JPTable::HandlePlay(int32 Seat, const TArray<int32>& CardIds)
{
	if (!HasAuthority() || !Rules.PlayHand(Seat, CardIds)) return false;

	// 算分明细 → 出牌席位 PS（OwnerOnly 下发；该席位客户端 OnRep_ScoreBreakdown 驱动演出）
	if (AMGC_JPPlayerState* JP_PS = FindPlayerStateBySeat(Seat))
	{
		JP_PS->SetLastBreakdown(Rules.LastBreakdown);
	}

	SyncRepState();
	SyncPrivateStates();

	// listen 服务端本机玩家的出牌：同步完成后（飞出卡/陈列架已在位）直接播演出
	if (Seat == GetLocalPlayerIndex())
	{
		PresentScoreBreakdown(Rules.LastBreakdown);
	}
	return true;
}

bool AMGC_JPTable::HandleDiscard(int32 Seat, const TArray<int32>& CardIds)
{
	if (!HasAuthority() || !Rules.DiscardHand(Seat, CardIds)) return false;
	SyncRepState();
	SyncPrivateStates();
	return true;
}

bool AMGC_JPTable::HandleShopBuy(int32 Seat, int32 OfferIndex, const FMGC_JPShopItem& ExpectedItem)
{
	if (!UMGC_DeveloperSettings::GetActiveConfig().bEnableJokerPokerShop) return false;
	if (!HasAuthority() || !Rules.BuyShopItem(Seat, OfferIndex, &ExpectedItem)) return false;
	SyncRepState();
	SyncPrivateStates();
	return true;
}

bool AMGC_JPTable::HandleShopReady(int32 Seat)
{
	if (!HasAuthority() || !Rules.ReadyNextBlind(Seat)) return false;
	bRulesDirty = false;
	Rules.Tick(0.f);
	SyncRepState();
	SyncPrivateStates();
	return true;
}

void AMGC_JPTable::HandleForfeit(int32 Seat)
{
	if (!HasAuthority()) return;

	// 断线=弃权（BUG-1）：规则层置淘汰+收手；AllAliveFinished 由下一帧 Tick 自然结算
	Rules.ForfeitSeat(Seat);
	SyncRepState();
	SyncPrivateStates();
}

void AMGC_JPTable::SyncRepState()
{
	RepPhase = Rules.Phase;
	RepBlindIndex = Rules.BlindIndex;
	RepBlindTarget = Rules.GetCurrentBlindTarget();
	RepPhaseTimeRemaining = Rules.PhaseTimeRemaining;
	RepDeck = Rules.Deck;
	RepPlayers.Reset();
	for (const FMGC_JPPlayerRun& Run : Rules.Runs)
	{
		FMGC_JPPlayerView& View = RepPlayers.AddDefaulted_GetRef();
		View.SeatIndex = Run.SeatIndex;
		View.bEliminated = Run.bEliminated;
		View.bFinishedBlind = Run.bFinishedBlind;
		View.BlindScore = Run.BlindScore;
		View.TotalScore = Run.TotalScore;
		View.Money = Run.Money;
		View.HandsLeft = Run.HandsLeft;
		View.DiscardsLeft = Run.DiscardsLeft;
		View.JokerCount = Run.Jokers.Num();
		View.BlindsSurvived = Run.BlindsSurvived;
	}
	const FMGC_JPBlindDef* CurrentBlind = Rules.GetCurrentBlindDef();
	bRepBossBlind = CurrentBlind ? CurrentBlind->bBoss : false;
	RepDisabledSuit = CurrentBlind ? CurrentBlind->DisabledSuit : EMGC_CardSuit::None;
	++RepStateVersion;
	RebuildVisuals();
	OnStateChanged.Broadcast();
}

void AMGC_JPTable::SyncPrivateStates()
{
	if (!HasAuthority()) return;

	const UWorld* World = GetWorld();
	if (!World || !World->GetGameState()) return;

	// 私有信息只走 PlayerState 的 OwnerOnly 通道（牌桌不复制手牌/小丑/货架）
	for (APlayerState* PS : World->GetGameState()->PlayerArray)
	{
		AMGC_JPPlayerState* JP_PS = Cast<AMGC_JPPlayerState>(PS);
		if (!JP_PS)
		{
			continue;
		}

		if (const FMGC_JPPlayerRun* Run = Rules.FindRun(JP_PS->SeatIndex))
		{
			JP_PS->SetHand(Run->HandCardIds);
			JP_PS->SetJokers(Run->Jokers);
			JP_PS->SetShopOffers(Run->ShopOffers);
		}
		else
		{
			JP_PS->SetHand(TArray<int32>());
			JP_PS->SetJokers(TArray<FMGC_JokerDef>());
			JP_PS->SetShopOffers(TArray<FMGC_JPShopItem>());
		}
	}
}

AMGC_JPPlayerState* AMGC_JPTable::FindPlayerStateBySeat(int32 Seat) const
{
	const UWorld* World = GetWorld();
	if (!World || !World->GetGameState()) return nullptr;

	for (APlayerState* PS : World->GetGameState()->PlayerArray)
	{
		if (AMGC_JPPlayerState* JP_PS = Cast<AMGC_JPPlayerState>(PS))
		{
			if (JP_PS->SeatIndex == Seat) return JP_PS;
		}
	}
	return nullptr;
}

int32 AMGC_JPTable::GetLocalPlayerIndex() const
{
	// 专用服务器无本机玩家（BUG-10）：PC(0) 是第一个远端玩家，不能当本地视角
	if (IsRunningDedicatedServer()) return INDEX_NONE;

	const APlayerController* PC = UGameplayStatics::GetPlayerController(GetWorld(), 0);
	const AMGC_PlayerStateBase* PS = PC ? Cast<AMGC_PlayerStateBase>(PC->PlayerState) : nullptr;
	if (!PS || !PS->IsSeated()) return INDEX_NONE;

	// 仅当该席位在参赛镜像中（RepPlayers 各项携带 MGC 席位号）
	for (const FMGC_JPPlayerView& View : RepPlayers)
	{
		if (View.SeatIndex == PS->SeatIndex) return PS->SeatIndex;
	}
	return INDEX_NONE;
}

void AMGC_JPTable::GetSeatBasis(int32 PlayerIndex, FVector& OutSeatPos, FVector& OutForward) const
{
	// 4 席环形均布面向圆心（席位 0 在 +X，逆时针）
	const int32 Wrapped = ((PlayerIndex % 4) + 4) % 4;
	const float AngleRad = FMath::DegreesToRadians(90.f * Wrapped);
	const FVector Dir(FMath::Cos(AngleRad), FMath::Sin(AngleRad), 0.f); // 桌心指向席位
	OutSeatPos = Dir * SeatRadius;
	OutForward = -Dir;
}

AMGC_PlayingCardActor* AMGC_JPTable::FindLocalCard(int32 CardId) const
{
	const TObjectPtr<AMGC_PlayingCardActor>* Found = LocalCards.Find(CardId);
	return Found ? Found->Get() : nullptr;
}

AMGC_PlayingCardActor* AMGC_JPTable::SpawnLocalCard(int32 CardId, const FVector& WorldPos, const FRotator& Facing, bool bFaceUp, bool bRegister)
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
		// bRegister=false：不进 LocalCards 选择注册表（飞出演出卡等临时卡不可选中，且防同 id 覆盖）
		if (bRegister)
		{
			LocalCards.Add(CardId, Card);
		}
	}
	else
	{
		// 非标准牌面（小丑陈列架/商品卡）：由调用方 SetFaceLabel 定制牌面文字
		Card->InitCard(INDEX_NONE, FMGC_PlayingCard());
		Card->SetFaceUp(false);
	}
	return Card;
}

void AMGC_JPTable::RebuildVisuals()
{
	// 专用服务器无人观看本地视觉（BUG-10）：服务器从不生成本地卡牌，直接短路
	if (IsRunningDedicatedServer()) return;

	for (AMGC_PlayingCardActor* Card : AllSpawnedCards)
	{
		if (IsValid(Card))
		{
			Card->Destroy();
		}
	}
	AllSpawnedCards.Reset();
	LocalCards.Reset();
	LocalOfferCards.Reset();
	LocalJokerRackCards.Reset();
	FlyOutCardActors.Reset();

	const int32 LocalSeat = GetLocalPlayerIndex();
	AMGC_JPPlayerState* LocalPS = nullptr;
	if (const APlayerController* PC = UGameplayStatics::GetPlayerController(GetWorld(), 0))
	{
		LocalPS = Cast<AMGC_JPPlayerState>(PC->PlayerState);
	}

	// 手牌 diff（新增 = 发牌入场 / 移除 = 打出弃掉飞出）：LastSeenHandIds 在静默窗口到期才提交，
	// 同一次变更的多次重建（RepStateVersion 路径 + PS OnRep 路径）重掷同一演出（DDZ 同款）
	bool bHandChanged = false;
	TArray<int32> AddedIds;   // 新进手牌 id
	TArray<int32> RemovedIndices; // 移除卡在旧手牌（LastSeenHandIds）中的下标（算旧落位用）
	if (LocalSeat == INDEX_NONE || !LocalPS)
	{
		LastSeenHandIds.Reset();
	}
	else
	{
		const TArray<int32>& NewIds = LocalPS->HandIds;
		for (const int32 Id : NewIds)
		{
			if (!LastSeenHandIds.Contains(Id))
			{
				AddedIds.Add(Id);
			}
		}
		for (int32 Index = 0; Index < LastSeenHandIds.Num(); ++Index)
		{
			if (!NewIds.Contains(LastSeenHandIds[Index]))
			{
				RemovedIndices.Add(Index);
			}
		}
		bHandChanged = AddedIds.Num() > 0 || RemovedIndices.Num() > 0;
	}

	FVector LocalSeatPos(SeatRadius, 0.f, 0.f);
	FVector LocalForward(-1.f, 0.f, 0.f);
	if (LocalSeat != INDEX_NONE)
	{
		GetSeatBasis(LocalSeat, LocalSeatPos, LocalForward);
	}
	const FVector LocalRight = FVector::CrossProduct(FVector::UpVector, LocalForward);
	const FRotator LocalFacing = LocalForward.Rotation();

	// 1) 本机手牌：席位前方 42cm 扇形横排（选中牌维持抬起；新进牌从牌堆位滑入）
	if (LocalSeat != INDEX_NONE && LocalPS && LocalPS->HandIds.Num() > 0)
	{
		const FVector SeatPos = LocalSeatPos;
		const FVector Forward = LocalForward;
		const FVector Right = LocalRight;
		const FVector HandCenter = GetActorLocation() + SeatPos + Forward * 42.f + FVector(0.f, 0.f, 2.0f);
		const FVector DeckAnchor = GetActorLocation() + SeatPos + Forward * 14.f + FVector(0.f, 0.f, 4.f); // 牌堆位（入场演出起点）
		const int32 Num = LocalPS->HandIds.Num();

		for (int32 Index = 0; Index < Num; ++Index)
		{
			const float SlotOffset = Index - (Num - 1) * 0.5f;
			const FVector Offset = Right * (SlotOffset * HandSpacing) + FVector(0.f, 0.f, Index * 0.05f);
			const FRotator Facing = Forward.Rotation() + FRotator(0.f, SlotOffset * 2.5f, 0.f); // 轻微扇形展开
			if (AMGC_PlayingCardActor* Card = SpawnLocalCard(LocalPS->HandIds[Index], HandCenter + Offset, Facing, true))
			{
				Card->SetSelected(LocalPS->SelectedIds.Contains(LocalPS->HandIds[Index]));
				if (AddedIds.Contains(LocalPS->HandIds[Index]))
				{
					Card->PlayDealIn(DeckAnchor); // 发牌/补牌入场演出
				}
			}
		}

		// 2) 小丑陈列架：手牌区前上方一行（最多 5 张，多行 ASCII 短码牌面正对本机）；算分触发高亮窗口内重掷后重应用
		const bool bJokerWindowActive = GetWorld()->GetTimeSeconds() < JokerHighlightEndTime;
		const int32 JokerNum = FMath::Min(LocalPS->Jokers.Num(), 5);
		if (JokerNum > 0)
		{
			const FVector JokerCenter = HandCenter + Forward * 15.f + FVector(0.f, 0.f, 0.2f);
			for (int32 Index = 0; Index < JokerNum; ++Index)
			{
				const FVector Offset = Right * ((Index - (JokerNum - 1) * 0.5f) * JokerRackSpacing)
					+ FVector(0.f, 0.f, Index * 0.05f);
				if (AMGC_PlayingCardActor* Card = SpawnLocalCard(INDEX_NONE, JokerCenter + Offset, LocalFacing, false))
				{
					Card->SetFaceLabel(FText::FromString(JP_GetJokerLabel(LocalPS->Jokers[Index])));
					Card->SetFaceUp(true);
					LocalJokerRackCards.Add(Card);
					if (bJokerWindowActive && HighlightedJokerSlots.Contains(Index))
					{
						Card->SetHighlight(true);
					}
				}
			}
		}
	}

	// 3) 商店（RepPhase==Shop）：桌心朝向本机席位横排货架（商品名+价格牌面正立显示），槽位注册进 LocalOfferCards 供点击购买
	if (RepPhase == EMGC_JPPhase::Shop && LocalPS && LocalPS->ShopOffers.Num() > 0)
	{
		const int32 Num = LocalPS->ShopOffers.Num();
		const FVector ShopCenter = GetActorLocation() - LocalForward * 14.f + FVector(0.f, 0.f, 2.2f);
		for (int32 Index = 0; Index < Num; ++Index)
		{
			const FVector Offset = LocalRight * ((Index - FMath::Max(Num - 1, 1) * 0.5f) * ShopSpacing) + FVector(0.f, 0.f, Index * 0.05f);
			if (AMGC_PlayingCardActor* Card = SpawnLocalCard(INDEX_NONE, ShopCenter + Offset, LocalFacing, false))
			{
				Card->SetFaceLabel(FText::FromString(JP_GetShopLabel(LocalPS->ShopOffers[Index])));
				Card->SetFaceUp(true);
				LocalOfferCards.Add(Card);
			}
		}
	}

	// 4) 打出/弃掉的牌向桌心上方飞出：临时卡（按旧手牌落位起滑，不入 LocalCards），
	// PlayDealIn 滑到桌心后随寿命/下次重建消失（任务规格允许）；计分牌高亮窗口内重掷后重应用
	if (LocalSeat != INDEX_NONE && RemovedIndices.Num() > 0)
	{
		FVector SeatPos;
		FVector Forward;
		GetSeatBasis(LocalSeat, SeatPos, Forward);
		const FVector Right = FVector::CrossProduct(FVector::UpVector, Forward);
		const FVector HandCenter = GetActorLocation() + SeatPos + Forward * 40.f;
		const int32 OldNum = LastSeenHandIds.Num();
		const FVector FlyTarget = GetActorLocation() + FVector(0.f, 0.f, 14.f);
		const bool bFlyWindowActive = GetWorld()->GetTimeSeconds() < FlyOutHighlightEndTime;

		for (int32 Order = 0; Order < RemovedIndices.Num(); ++Order)
		{
			const int32 OldIndex = RemovedIndices[Order];
			const int32 RemovedId = LastSeenHandIds[OldIndex];
			const float SlotOffset = OldIndex - (OldNum - 1) * 0.5f;
			const FVector FromPos = HandCenter + Right * (SlotOffset * HandSpacing) + FVector(0.f, 0.f, OldIndex * 0.05f);
			const FRotator Facing = Forward.Rotation() + FRotator(0.f, SlotOffset * 3.f, 0.f);
			const FVector ToPos = FlyTarget + Right * (Order * 0.8f) + FVector(0.f, 0.f, Order * 0.4f);
			if (AMGC_PlayingCardActor* Card = SpawnLocalCard(RemovedId, ToPos, Facing, true, /*bRegister*/ false))
			{
				Card->PlayDealIn(FromPos);
				FlyOutCardActors.Add(RemovedId, Card);
				Card->SetLifeSpan(0.8f); // 演出 0.35s + 短暂停留；下次重建也会先收走（AllSpawnedCards 注册）
				if (bFlyWindowActive && HighlightedFlyOutIds.Contains(RemovedId))
				{
					Card->SetHighlight(true);
				}
			}
		}
	}

	// 5) 常驻文字：各席位算分牌刷新（商店倒计时牌由 TickLocalShopCountdown 每帧本地驱动）
	RefreshScoreBoard();

	// 6) 手牌有增减：起演出静默窗口（窗口内重建重掷同一演出；到期提交 LastSeenHandIds 并补播迟到算分演出）
	if (bHandChanged)
	{
		GetWorldTimerManager().SetTimer(DealInQuiesceHandle, this,
			&AMGC_JPTable::ConsumeDealInQuiesce, FMath::Max(DealInQuiesceDelay, 0.01f), false);
	}
}

int32 AMGC_JPTable::FindLocalOfferSlot(const AMGC_PlayingCardActor* Card) const
{
	if (!Card) return INDEX_NONE;

	for (int32 Slot = 0; Slot < LocalOfferCards.Num(); ++Slot)
	{
		if (LocalOfferCards[Slot].Get() == Card)
		{
			return Slot; // 下标即 PS->ShopOffers 下标（重建时按货架序注册）
		}
	}
	return INDEX_NONE;
}

void AMGC_JPTable::SetPendingScorePresentation(const FMGC_JPScoreBreakdown& InBreakdown, int32 InVersion, int32 InSeat)
{
	if (InVersion == PendingScoreBreakdownVersion)
	{
		return; // 同一手重复通知（幂等）
	}
	if (InSeat == INDEX_NONE || InSeat != GetLocalPlayerIndex())
	{
		return; // 仅演出本机席位的得分
	}

	PendingScoreBreakdownVersion = InVersion;
	PendingScoreBreakdown = InBreakdown;
	PendingScoreSeat = InSeat;
	bHasPendingScoreBreakdown = true;

	// 手牌演出静默窗口在跑：等窗口到期补播（届时最后一次重建的卡牌已在位）；否则立即播
	if (!GetWorldTimerManager().IsTimerActive(DealInQuiesceHandle))
	{
		PresentScoreBreakdown(InBreakdown);
	}
}

void AMGC_JPTable::PresentScoreBreakdown(const FMGC_JPScoreBreakdown& InBreakdown)
{
	UWorld* World = GetWorld();
	if (!World || IsRunningDedicatedServer()) return;
	bHasPendingScoreBreakdown = false;
	PendingScoreBreakdown = InBreakdown; // 第二拍（延迟 0.5s）总分漂浮字读取用

	// 本机手牌区上沿锚点（未入座回退桌心上方）
	FVector Anchor = GetActorLocation() + FVector(0.f, 0.f, 20.f);
	const int32 LocalSeat = GetLocalPlayerIndex();
	if (LocalSeat != INDEX_NONE)
	{
		FVector SeatPos;
		FVector Forward;
		GetSeatBasis(LocalSeat, SeatPos, Forward);
		Anchor = GetActorLocation() + SeatPos + Forward * 40.f + FVector(0.f, 0.f, 12.f);
	}

	// 第一拍：牌型 + 本手得分（金）
	AMGC_FloatingTextActor::SpawnFloatingText(World, Anchor,
		FText::FromString(FString::Printf(TEXT("%s +%d"), JP_GetHandAscii(InBreakdown.HandType), InBreakdown.FinalScore)),
		FLinearColor(1.0f, 0.82f, 0.25f), // 金
		1.0f, 60.f, 6.f);

	// 第二拍：总分（大金），延迟 0.5s 与第一拍错开
	GetWorldTimerManager().SetTimer(TotalScoreTextHandle, this, &AMGC_JPTable::PresentTotalScoreText, 0.5f, false);

	// 触发小丑高亮 1s（窗口记录：重建重掷后对新 Actor 重应用，定时器到期统一复位）
	HighlightedJokerSlots.Reset();
	for (const int32 Slot : InBreakdown.TriggeredJokerSlotIndices)
	{
		if (!HighlightedJokerSlots.Contains(Slot))
		{
			HighlightedJokerSlots.Add(Slot);
		}
	}
	JokerHighlightEndTime = World->GetTimeSeconds() + 1.f;
	for (const int32 Slot : HighlightedJokerSlots)
	{
		AMGC_PlayingCardActor* Joker = LocalJokerRackCards.IsValidIndex(Slot) ? LocalJokerRackCards[Slot].Get() : nullptr;
		if (IsValid(Joker))
		{
			Joker->SetHighlight(true);
		}
	}
	GetWorldTimerManager().SetTimer(JokerHighlightResetHandle, this, &AMGC_JPTable::ResetJokerHighlights, 1.f, false);

	// 计分牌（打出牌中实际计分的）同步高亮 1s：ScoringCardIds（出牌下标）→ 出牌 id → 飞出卡
	HighlightedFlyOutIds.Reset();
	for (const int32 PlayedIndex : InBreakdown.ScoringCardIds)
	{
		if (InBreakdown.PlayedCardIds.IsValidIndex(PlayedIndex))
		{
			const int32 ScoredId = InBreakdown.PlayedCardIds[PlayedIndex];
			if (!HighlightedFlyOutIds.Contains(ScoredId))
			{
				HighlightedFlyOutIds.Add(ScoredId);
			}
		}
	}
	FlyOutHighlightEndTime = World->GetTimeSeconds() + 1.f;
	for (const TPair<int32, TObjectPtr<AMGC_PlayingCardActor>>& Pair : FlyOutCardActors)
	{
		if (HighlightedFlyOutIds.Contains(Pair.Key) && IsValid(Pair.Value.Get()))
		{
			Pair.Value->SetHighlight(true);
		}
	}
	GetWorldTimerManager().SetTimer(FlyOutHighlightResetHandle, this, &AMGC_JPTable::ResetFlyOutHighlights, 1.f, false);
}

void AMGC_JPTable::PresentTotalScoreText()
{
	UWorld* World = GetWorld();
	if (!World || IsRunningDedicatedServer()) return;

	// 锚点重新推导（与第一拍同点起飘，字号更大上浮更快）
	FVector Anchor = GetActorLocation() + FVector(0.f, 0.f, 20.f);
	const int32 LocalSeat = GetLocalPlayerIndex();
	if (LocalSeat != INDEX_NONE)
	{
		FVector SeatPos;
		FVector Forward;
		GetSeatBasis(LocalSeat, SeatPos, Forward);
		Anchor = GetActorLocation() + SeatPos + Forward * 40.f + FVector(0.f, 0.f, 12.f);
	}

	AMGC_FloatingTextActor::SpawnFloatingText(World, Anchor,
		FText::FromString(FString::Printf(TEXT("+%d"), PendingScoreBreakdown.FinalScore)),
		FLinearColor(1.0f, 0.82f, 0.25f), // 大金
		1.4f, 80.f, 10.f);
}

void AMGC_JPTable::ResetJokerHighlights()
{
	HighlightedJokerSlots.Reset();
	for (const TObjectPtr<AMGC_PlayingCardActor>& Card : LocalJokerRackCards)
	{
		if (IsValid(Card.Get()))
		{
			Card->SetHighlight(false);
		}
	}
}

void AMGC_JPTable::ResetFlyOutHighlights()
{
	HighlightedFlyOutIds.Reset();
	for (const TPair<int32, TObjectPtr<AMGC_PlayingCardActor>>& Pair : FlyOutCardActors)
	{
		if (IsValid(Pair.Value.Get()))
		{
			Pair.Value->SetHighlight(false);
		}
	}
}

void AMGC_JPTable::ConsumeDealInQuiesce()
{
	// 静默窗口到期：本次变更认定为已播，提交当前手牌快照（其后重建不再重掷演出）
	AMGC_JPPlayerState* LocalPS = nullptr;
	if (GetLocalPlayerIndex() != INDEX_NONE)
	{
		if (const APlayerController* PC = UGameplayStatics::GetPlayerController(GetWorld(), 0))
		{
			LocalPS = Cast<AMGC_JPPlayerState>(PC->PlayerState);
		}
	}
	LastSeenHandIds = LocalPS ? LocalPS->HandIds : TArray<int32>();

	// 跨 Actor 复制包序迟到（PS 包晚于 Table 包等）的算分演出在此兜底补播（仅本机席位）；
	// 正常路径（演出版本先于/随最后一次重建到达）已在 SetPendingScorePresentation 直接播掉
	if (bHasPendingScoreBreakdown && PendingScoreSeat == GetLocalPlayerIndex())
	{
		PresentScoreBreakdown(PendingScoreBreakdown);
	}
}

void AMGC_JPTable::TickLocalShopCountdown(float DeltaSeconds)
{
	if (IsRunningDedicatedServer() || !ShopCountdownText) return;

	if (RepPhase != EMGC_JPPhase::Shop)
	{
		if (LastDisplayedCountdown != -1)
		{
			ShopCountdownText->SetVisibility(false);
			LastDisplayedCountdown = -1;
			bLocalCountdownInit = false;
		}
		return;
	}

	// 进入商店/初始同步/权威值明显偏离（复制到达）时吸附权威值；其余时间本地每帧递减（视觉呈现归本端）
	if (!bLocalCountdownInit || RepPhaseTimeRemaining < LocalCountdownSeconds - 0.5f)
	{
		LocalCountdownSeconds = RepPhaseTimeRemaining;
		bLocalCountdownInit = true;
	}
	LocalCountdownSeconds = FMath::Max(0.f, LocalCountdownSeconds - DeltaSeconds);

	// 每秒本地刷新显示（整秒变化才 SetText，避免每帧刷文本），朝向对齐本机席位
	const int32 Displayed = FMath::CeilToInt(LocalCountdownSeconds);
	if (Displayed != LastDisplayedCountdown)
	{
		LastDisplayedCountdown = Displayed;
		float YawDeg = 180.f;
		const int32 LocalSeat = GetLocalPlayerIndex();
		if (LocalSeat != INDEX_NONE)
		{
			FVector SeatPos;
			FVector Forward;
			GetSeatBasis(LocalSeat, SeatPos, Forward);
			YawDeg = FMath::RadiansToDegrees(FMath::Atan2(Forward.Y, Forward.X));
		}
		ShopCountdownText->SetWorldRotation(FRotator(90.f, YawDeg, 180.f));
		ShopCountdownText->SetVisibility(true);
		ShopCountdownText->SetText(FText::FromString(FString::Printf(TEXT("SHOP %ds (N: NEXT)"), Displayed)));
	}
}

void AMGC_JPTable::RefreshScoreBoard()
{
	if (IsRunningDedicatedServer())
	{
		return; // 纯本地表现：专用服务器无观众
	}

	// 每个桌位（0..3 = 席位号 %4）一行：P1 120/300 H3 D2 $8（BlindScore/Target/Hands/Discards/Money）
	for (int32 Slot = 0; Slot < SeatScoreTexts.Num(); ++Slot)
	{
		UTextRenderComponent* SeatText = SeatScoreTexts[Slot].Get();
		if (!SeatText)
		{
			continue;
		}

		const FMGC_JPPlayerView* View = nullptr;
		int32 ViewSeat = INDEX_NONE;
		for (const FMGC_JPPlayerView& Entry : RepPlayers)
		{
			if (((Entry.SeatIndex % 4) + 4) % 4 == Slot)
			{
				View = &Entry;
				ViewSeat = Entry.SeatIndex;
				break;
			}
		}

		if (!View || ViewSeat == INDEX_NONE)
		{
			SeatText->SetVisibility(false);
			continue;
		}

		// 位置/朝向：席位环内侧 55% 半径处平铺朝上，字头朝该席位（本位视角正向可读）
		FVector SeatPos;
		FVector Forward;
		GetSeatBasis(ViewSeat, SeatPos, Forward);
		SeatText->SetRelativeLocation(SeatPos * 0.55f + FVector(0.f, 0.f, 18.f));
		const float YawDeg = FMath::RadiansToDegrees(FMath::Atan2(Forward.Y, Forward.X));
		SeatText->SetRelativeRotation(FRotator(90.f, YawDeg, 180.f));

		FString Line = FString::Printf(TEXT("P%d %lld/%lld H%d D%d $%d"),
			ViewSeat + 1, View->BlindScore, RepBlindTarget, View->HandsLeft, View->DiscardsLeft, View->Money);
		if (View->bEliminated)
		{
			Line += TEXT("  OUT");
		}
		SeatText->SetText(FText::FromString(Line));
		SeatText->SetTextRenderColor(View->bEliminated ? FColor(150, 150, 150) : FColor(255, 209, 64));
		SeatText->SetVisibility(true);
	}
}
