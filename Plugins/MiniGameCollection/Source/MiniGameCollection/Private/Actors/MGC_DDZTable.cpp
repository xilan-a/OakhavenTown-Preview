// Copyright @Cooker Dev

#include "Actors/MGC_DDZTable.h"

#include "Actors/MGC_PlayingCardActor.h"
#include "Actors/MGC_DDZPlayerState.h"
#include "Actors/MGC_FloatingTextActor.h"
#include "Components/TextRenderComponent.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

AMGC_DDZTable::AMGC_DDZTable()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	bAlwaysRelevant = true;
	NetDormancy = DORM_Never;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));

	// 桌面上方常驻状态牌：第一行叫分摘要、第二行倍数（文本/朝向各端本地刷新，组件属性不复制）
	StatusText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("StatusText"));
	StatusText->SetupAttachment(RootComponent);
	StatusText->SetRelativeLocation(FVector(0.f, 0.f, 30.f));
	StatusText->SetRelativeRotation(FRotator(90.f, 0.f, 180.f)); // 平铺朝上（卡牌牌面同款）
	StatusText->SetHorizontalAlignment(EHTA_Center);
	StatusText->SetTextRenderColor(FColor(255, 209, 64)); // 金
	StatusText->SetWorldSize(8.f);
}

void AMGC_DDZTable::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION(AMGC_DDZTable, RepPhase, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_DDZTable, RepCurrentPlayer, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_DDZTable, RepLandlord, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_DDZTable, RepCurrentBid, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_DDZTable, RepLastPlay, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_DDZTable, RepLastPlayer, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_DDZTable, RepLastPlayedIds, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_DDZTable, RepBottomIds, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_DDZTable, RepDeck, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_DDZTable, RepHandCounts, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_DDZTable, RepMultiplier, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_DDZTable, RepGameOver, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_DDZTable, RepWinner, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_DDZTable, RepScores, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_DDZTable, RepBidSummary, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_DDZTable, RepStateVersion, COND_None);
}

void AMGC_DDZTable::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(PlayDealInQuiesceHandle);
	}
	for (AMGC_PlayingCardActor* Card : AllSpawnedCards)
	{
		if (IsValid(Card)) Card->Destroy();
	}
	AllSpawnedCards.Reset();
	LocalCards.Reset();
	Super::EndPlay(EndPlayReason);
}

void AMGC_DDZTable::InitGame(int32 InSeed)
{
	if (!HasAuthority()) return;

	Seed = InSeed;
	ConsecutiveRedeals = 0;
	State.Deal(Seed);
	SyncHandsToPlayers();
	SyncRepState();
}

bool AMGC_DDZTable::HandleBid(int32 PlayerIndex, int32 Score)
{
	if (!HasAuthority() || !State.Bid(PlayerIndex, Score)) return false;

	if (State.NeedsRedeal())
	{
		++ConsecutiveRedeals;
		Seed = static_cast<int32>((static_cast<uint32>(Seed) + 997u) & 0x7FFFFFFFu); // 防溢出回绕
		State.Redeal(Seed);
		if (ConsecutiveRedeals >= 3)
		{
			// 连续三轮全不叫：强制首家 1 分坐庄，杜绝无限重发僵局
			State.Bid(0, 1);
			State.Bid(1, 0);
			State.Bid(2, 0);
			UE_LOG(LogTemp, Log, TEXT("[MGC][DDZ] 连续 %d 轮全不叫，重发后强制 0 号席位 1 分地主"), ConsecutiveRedeals);
		}
		else
		{
			UE_LOG(LogTemp, Log, TEXT("[MGC][DDZ] 全不叫重发（第 %d 次），新洗牌种子：%d"), ConsecutiveRedeals, Seed);
		}
	}
	SyncHandsToPlayers();
	SyncRepState();
	return true;
}

bool AMGC_DDZTable::HandlePlay(int32 PlayerIndex, const TArray<int32>& CardIds)
{
	if (!HasAuthority() || !State.Play(PlayerIndex, CardIds)) return false;
	SyncHandsToPlayers();
	SyncRepState();
	return true;
}

bool AMGC_DDZTable::HandlePass(int32 PlayerIndex)
{
	if (!HasAuthority() || !State.Pass(PlayerIndex)) return false;
	SyncRepState();
	return true;
}

void AMGC_DDZTable::SyncHandsToPlayers()
{
	if (!HasAuthority()) return;

	const UWorld* World = GetWorld();
	if (!World || !World->GetGameState()) return;

	for (APlayerState* PS : World->GetGameState()->PlayerArray)
	{
		if (AMGC_DDZPlayerState* DDZ_PS = Cast<AMGC_DDZPlayerState>(PS))
		{
			const int32 Seat = DDZ_PS->SeatIndex;
			DDZ_PS->SetHand(State.Hands.IsValidIndex(Seat) ? State.Hands[Seat] : TArray<int32>());
		}
	}
}

void AMGC_DDZTable::SyncRepState()
{
	RepPhase = State.Phase;
	RepCurrentPlayer = State.CurrentPlayer;
	RepLandlord = State.Landlord;
	RepCurrentBid = State.CurrentBid;
	RepLastPlay = State.LastPlay;
	RepLastPlayer = State.LastPlayer;
	RepLastPlayedIds = State.LastPlayedIds;
	RepBottomIds = State.Phase == EMGC_DDZPhase::Bidding ? TArray<int32>() : State.BottomIds;
	RepDeck = State.Deck;
	RepHandCounts.Reset();
	for (const TArray<int32>& Hand : State.Hands)
	{
		RepHandCounts.Add(Hand.Num());
	}
	RepMultiplier = State.Multiplier;
	RepGameOver = State.bOver;
	RepWinner = State.WinnerPlayer;
	RepScores = State.Scores;
	// 叫分摘要（ASCII）：-1=未轮到 → "-"，0=不叫，1-3=叫分值，如 "P0:2 P1:0 P2:-"
	RepBidSummary.Reset();
	for (int32 Player = 0; Player < State.Bids.Num(); ++Player)
	{
		if (Player > 0)
		{
			RepBidSummary += TEXT(" ");
		}
		RepBidSummary += FString::Printf(TEXT("P%d:%s"), Player,
			State.Bids[Player] < 0 ? TEXT("-") : *FString::FromInt(State.Bids[Player]));
	}
	++RepStateVersion;
	RebuildVisuals();
	HandleStateChangedVisuals();
	OnStateChanged.Broadcast();

	if (State.bOver)
	{
		OnGameOver.Broadcast(State.Scores, State.WinnerPlayer);
	}
}

int32 AMGC_DDZTable::GetLocalPlayerIndex() const
{
	const APlayerController* PC = UGameplayStatics::GetPlayerController(GetWorld(), 0);
	const AMGC_DDZPlayerState* PS = PC ? Cast<AMGC_DDZPlayerState>(PC->PlayerState) : nullptr;
	return PS && PS->IsSeated() && PS->SeatIndex <= 2 ? PS->SeatIndex : INDEX_NONE;
}

void AMGC_DDZTable::OnRep_StateVersion()
{
	// 客户端终局补广播（BUG-6）：头文件承诺 OnGameOver"各端触发"，服务端路径由 SyncRepState 广播，
	// 客户端在此检测 RepGameOver false→true 跳变补一次；首帧初始复制只记录缓存不广播
	const bool bFirstSeen = !bHasSeenRepState;
	const bool bWasOver = bLastSeenGameOver;
	bLastSeenGameOver = RepGameOver;
	bHasSeenRepState = true;

	if (bFirstSeen)
	{
		// 中途加入即旧局：当前出牌区不算"新牌"，不播入场演出
		LastAnimatedPlayIds = RepLastPlayedIds;
	}

	RebuildVisuals();
	HandleStateChangedVisuals();
	OnStateChanged.Broadcast();

	if (!bFirstSeen && RepGameOver && !bWasOver)
	{
		OnGameOver.Broadcast(RepScores, RepWinner);
	}
}

bool AMGC_DDZTable::GetLocalHandAnchor(FVector& OutAnchor) const
{
	const int32 LocalSeat = GetLocalPlayerIndex();
	if (LocalSeat == INDEX_NONE) return false;

	FVector SeatPos;
	FVector Forward;
	GetSeatBasis(LocalSeat, SeatPos, Forward);
	// 本机手牌排布中心（RebuildVisuals 手牌段同款公式）上空一点：
	// YOUR TURN / 拒绝提示漂浮字与出牌入场演出共用起点
	OutAnchor = GetActorLocation() + SeatPos + Forward * 40.f + FVector(0.f, 0.f, 12.f);
	return true;
}

void AMGC_DDZTable::HandleStateChangedVisuals()
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		return; // 纯本地表现：专用服务器无观众
	}

	// 轮到你：行动席位跳变到本机的瞬间提示一次（手牌高亮由 RebuildVisuals 生成时按回合态应用，
	// 非本机回合重建即恢复 false）
	const int32 LocalSeat = GetLocalPlayerIndex();
	const bool bLocalTurn = LocalSeat != INDEX_NONE && !RepGameOver && RepCurrentPlayer == LocalSeat;
	if (bLocalTurn && LastSeenCurrentPlayer != LocalSeat)
	{
		FVector Anchor;
		if (GetLocalHandAnchor(Anchor))
		{
			AMGC_FloatingTextActor::SpawnFloatingText(
				GetWorld(), Anchor, FText::FromString(TEXT("YOUR TURN")),
				FLinearColor(1.0f, 0.82f, 0.25f), // 金
				1.2f, 60.f, 6.f);
		}
	}
	LastSeenCurrentPlayer = RepCurrentPlayer;

	// 出牌演出静默窗口：同一次出牌会连触发两次重建（RepStateVersion 路径 + 手牌 OnRep_Hand 路径），
	// 窗口内重建对"未播过的最后一手"原样重掷演出（同帧重掷无感），窗口到期才认定已播过
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(PlayDealInQuiesceHandle, this,
			&AMGC_DDZTable::ConsumePlayDealIn, FMath::Max(DealInQuiesceDelay, 0.01f), false);
	}

	// 桌面状态牌（叫分摘要 + 倍数）：文本/朝向不复制，各端本地刷新
	RefreshStatusTextRender();
}

void AMGC_DDZTable::ConsumePlayDealIn()
{
	LastAnimatedPlayIds = RepLastPlayedIds;
}

void AMGC_DDZTable::RefreshStatusTextRender()
{
	if (!StatusText) return;

	// 两行：叫分摘要 + 倍数。注意用 '\n' 字面量换行（TextRender 按 '\n'/<br> 断行；
	// 勿用 LINE_TERMINATOR——Windows 下为 \r\n，'\r' 无字形）
	StatusText->SetText(FText::FromString(
		FString::Printf(TEXT("%s\nMULT x%d"), *RepBidSummary, RepMultiplier)));

	// 纯本地朝向：文字转向本机席位（与手牌牌面同款朝向公式），观战/未入座保持默认北向
	float YawDeg = 0.f;
	const int32 LocalSeat = GetLocalPlayerIndex();
	if (LocalSeat != INDEX_NONE)
	{
		FVector SeatPos;
		FVector Forward;
		GetSeatBasis(LocalSeat, SeatPos, Forward);
		YawDeg = FMath::RadiansToDegrees(FMath::Atan2(Forward.Y, Forward.X));
	}
	StatusText->SetWorldRotation(FRotator(90.f, YawDeg, 180.f));
}

void AMGC_DDZTable::GetSeatBasis(int32 PlayerIndex, FVector& OutSeatPos, FVector& OutForward) const
{
	// 席位 0 在 -Y（面向 +Y），每席 120°
	const float AngleDeg = 180.f + 120.f * PlayerIndex;
	const float AngleRad = FMath::DegreesToRadians(AngleDeg);
	const FVector Dir(FMath::Sin(AngleRad), -FMath::Cos(AngleRad), 0.f); // 桌心指向席位
	OutSeatPos = Dir * SeatRadius;
	OutForward = -Dir;
}

AMGC_PlayingCardActor* AMGC_DDZTable::FindLocalCard(int32 CardId) const
{
	const TObjectPtr<AMGC_PlayingCardActor>* Found = LocalCards.Find(CardId);
	return Found ? Found->Get() : nullptr;
}

AMGC_PlayingCardActor* AMGC_DDZTable::SpawnLocalCard(int32 CardId, const FVector& WorldPos, const FRotator& Facing, bool bFaceUp, bool bRegister)
{
	UWorld* World = GetWorld();
	if (!World) return nullptr;

	FActorSpawnParameters Params;
	Params.Owner = this;
	AMGC_PlayingCardActor* Card = World->SpawnActor<AMGC_PlayingCardActor>(AMGC_PlayingCardActor::StaticClass(), WorldPos, Facing, Params);
	if (!Card) return nullptr;

	AllSpawnedCards.Add(Card);

	// CardId < 0 = 牌背（无对应牌面）
	if (RepDeck.IsValidIndex(CardId))
	{
		Card->InitCard(CardId, RepDeck[CardId]);
		Card->SetFaceUp(bFaceUp);
		// bRegister=false 的展示区（底牌等）不进注册表：注册表以 CardId 为键会被同 id 覆盖，
		// 底牌 id 与地主手牌必然重合，覆盖会导致地主点击手牌时选中反馈落在底牌 Actor 上（BUG-4）
		if (bRegister)
		{
			LocalCards.Add(CardId, Card);
		}
	}
	else
	{
		Card->InitCard(INDEX_NONE, FMGC_PlayingCard());
		Card->SetFaceUp(false);
	}
	return Card;
}

void AMGC_DDZTable::RebuildVisuals()
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		// 专用服务器上卡牌 Actor 纯本地无观众（SetReplicates(false)），
		// 跳过每次动作约 60 个 Actor 的无谓 Spawn/Destroy（BUG-9）
		return;
	}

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
	FVector LocalForward(0.f, 1.f, 0.f);
	if (LocalSeat != INDEX_NONE)
	{
		FVector LocalSeatPos;
		GetSeatBasis(LocalSeat, LocalSeatPos, LocalForward);
	}
	const FVector LocalRight = FVector::CrossProduct(FVector::UpVector, LocalForward);
	const FRotator CenterFacing(0.f, FMath::RadiansToDegrees(FMath::Atan2(LocalForward.Y, LocalForward.X)), 0.f);
	// 轮到你：本机手牌整体微抬提示（非本机回合重建即恢复 false）
	const bool bLocalTurn = LocalSeat != INDEX_NONE && !RepGameOver && RepCurrentPlayer == LocalSeat;

	// 1) 手牌：本机（明，横排+选中抬起）；他人（背面紧凑叠）
	for (int32 Player = 0; Player < RepHandCounts.Num(); ++Player)
	{
		FVector SeatPos;
		FVector Forward;
		GetSeatBasis(Player, SeatPos, Forward);
		const FVector Right = FVector::CrossProduct(FVector::UpVector, Forward);
		const FVector HandCenter = GetActorLocation() + SeatPos + Forward * 40.f + FVector(0.f, 0.f, 2.0f);
		const float FacingYaw = FMath::RadiansToDegrees(FMath::Atan2(Forward.Y, Forward.X));

		if (Player == LocalSeat)
		{
			const APlayerController* PC = UGameplayStatics::GetPlayerController(GetWorld(), 0);
			const AMGC_DDZPlayerState* PS = PC ? Cast<AMGC_DDZPlayerState>(PC->PlayerState) : nullptr;
			if (PS)
			{
				const int32 Num = PS->HandIds.Num();
				for (int32 Index = 0; Index < Num; ++Index)
				{
					const FVector Offset = Right * ((Index - (Num - 1) * 0.5f) * HandSpacing) + FVector(0.f, 0.f, Index * 0.03f);
					if (AMGC_PlayingCardActor* Card = SpawnLocalCard(PS->HandIds[Index], HandCenter + Offset, FRotator(0.f, FacingYaw, 0.f), true))
					{
						if (PS->SelectedIds.Contains(PS->HandIds[Index]))
						{
							Card->SetSelected(true);
						}
						Card->SetHighlight(bLocalTurn);
					}
				}
			}
		}
		else
		{
			const int32 Num = RepHandCounts[Player];
			const float Spacing = FMath::Min(HandSpacing * 0.7f, 60.f / FMath::Max(Num, 1));
			for (int32 Index = 0; Index < Num; ++Index)
			{
				const FVector Offset = Right * ((Index - (Num - 1) * 0.5f) * Spacing);
				SpawnLocalCard(INDEX_NONE, HandCenter + Offset + FVector(0.f, 0.f, Index * 0.03f), FRotator(0.f, FacingYaw, 0.f), false);
			}
		}
	}

	// 2) 最后一手牌：出牌者席位与桌心之间，面向本机观察者正立显示
	if (RepLastPlayedIds.Num() > 0 && RepLastPlayer != INDEX_NONE)
	{
		FVector SeatPos;
		FVector Forward;
		GetSeatBasis(RepLastPlayer, SeatPos, Forward);
		const FVector PlayCenter = GetActorLocation() + SeatPos * 0.36f + FVector(0.f, 0.f, 2.3f);
		const int32 Num = RepLastPlayedIds.Num();
		AMGC_PlayingCardActor* LastPlayCard = nullptr;
		for (int32 Index = 0; Index < Num; ++Index)
		{
			const FVector Offset = LocalRight * ((Index - (Num - 1) * 0.5f) * 5.8f) + FVector(0.f, 0.f, Index * 0.03f);
			LastPlayCard = SpawnLocalCard(RepLastPlayedIds[Index], PlayCenter + Offset, CenterFacing, true, false);
		}

		// 出牌演出（本地）：出牌区刚出现未见过的最后一手时，最后一张从本机手牌区上沿滑入。
		// 静默窗口（HandleStateChangedVisuals）内同帧的第二次重建会原样重掷，窗口过后不重播
		if (LastPlayCard && RepLastPlayedIds != LastAnimatedPlayIds)
		{
			FVector Anchor;
			if (!GetLocalHandAnchor(Anchor))
			{
				// 观战者无本机手牌区：回退桌心上方，保证仍能看到入场演出
				Anchor = GetActorLocation() + FVector(0.f, 0.f, 30.f);
			}
			LastPlayCard->PlayDealIn(Anchor);
		}
	}

	// 3) 底牌：叫分结束后桌心展示（bRegister=false：同 id 不覆盖地主手牌 Actor 的选中注册，BUG-4）
	if (RepBottomIds.Num() > 0)
	{
		for (int32 Index = 0; Index < RepBottomIds.Num(); ++Index)
		{
			const FVector Offset = LocalRight * ((Index - 1) * 8.2f) + FVector(0.f, 0.f, 2.0f);
			SpawnLocalCard(RepBottomIds[Index], GetActorLocation() + Offset, CenterFacing, true, false);
		}
	}
}
