// Copyright @Cooker Dev

#include "Actors/MGC_PHCountdownActor.h"

#include "Actors/MGC_PHGameState.h"
#include "CollisionQueryParams.h"
#include "Components/TextRenderComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Actors/MGC_PlayerStart.h"
#include "GameFramework/PlayerController.h"

namespace
{
	/** 阶段倒计时文字（白/红）世界字号 */
	constexpr float PHCenterCountdownWorldSize = 48.f;

	/** 胜负横幅（金大字）世界字号 */
	constexpr float PHCenterBannerWorldSize = 72.f;

	/** 显示离地高度（厘米，高于多数道具/掩体） */
	constexpr float PHCenterLiftZ = 260.f;

	/** 探地射线起点上探高度（厘米） */
	constexpr float PHCenterGroundTraceUpZ = 2000.f;

	/** 探地射线长度（厘米，出生点质心向下找地面） */
	constexpr float PHCenterGroundTraceDepth = 5000.f;
}

AMGC_PHCountdownActor::AMGC_PHCountdownActor()
{
	PrimaryActorTick.bCanEverTick = true; // 常驻显示体：Tick 轮询 GS 阶段/剩余秒（内容变化才 SetText）
	// 纯本地表现：不参与网络
	bReplicates = false;

	CenterText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("CenterText"));
	SetRootComponent(CenterText);
	CenterText->SetHorizontalAlignment(EHTA_Center);
	CenterText->SetVerticalAlignment(EVRTA_TextCenter);
	// 显式无碰撞：纯视觉体不得挡猎人 ECC_Visibility 射线（命中/误射裁决）
	CenterText->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	CenterText->SetWorldSize(PHCenterCountdownWorldSize);
	CenterText->SetTextRenderColor(FColor::White);
	CenterText->SetHiddenInGame(true);
}

AMGC_PHCountdownActor* AMGC_PHCountdownActor::SpawnAtArenaCenter(UWorld* World)
{
	if (!World) return nullptr;

	// 场地中心：席位出生点质心（与 EnsureDefaultPropField 同款；找不到退化世界原点）
	FVector Center = FVector::ZeroVector;
	int32 StartCount = 0;
	for (TActorIterator<AMGC_PlayerStart> It(World); It; ++It)
	{
		if (!It->bSpectatorStart && It->SeatIndex != INDEX_NONE)
		{
			Center += It->GetActorLocation();
			++StartCount;
		}
	}
	if (StartCount > 0)
	{
		Center /= static_cast<double>(StartCount);
	}

	// 探地抬升（找不到地面退化为质心高度）
	float GroundZ = Center.Z;
	FHitResult GroundHit;
	if (World->LineTraceSingleByChannel(GroundHit,
		Center + FVector(0.f, 0.f, PHCenterGroundTraceUpZ), Center - FVector(0.f, 0.f, PHCenterGroundTraceDepth),
		ECC_Visibility, FCollisionQueryParams(SCENE_QUERY_STAT(MGC_PHCenterGround), false)))
	{
		GroundZ = GroundHit.ImpactPoint.Z;
	}

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Params.ObjectFlags |= RF_Transient; // 纯本地临时表现：不随关卡保存序列化

	AMGC_PHCountdownActor* Display = World->SpawnActor<AMGC_PHCountdownActor>(
		AMGC_PHCountdownActor::StaticClass(),
		FVector(Center.X, Center.Y, GroundZ + PHCenterLiftZ), FRotator::ZeroRotator, Params);
	if (!Display) return nullptr;

	// 生成瞬间面向本机首个本地玩家相机（与 SpawnFloatingText 同款；之后保持固定朝向）
	if (const APlayerController* PC = World->GetFirstPlayerController())
	{
		FVector ViewLocation = FVector::ZeroVector;
		FRotator ViewRotation = FRotator::ZeroRotator;
		PC->GetPlayerViewPoint(ViewLocation, ViewRotation);
		const FVector ToCamera = ViewLocation - Display->GetActorLocation();
		if (!ToCamera.IsNearlyZero())
		{
			Display->SetActorRotation(ToCamera.Rotation());
		}
	}

	return Display;
}

void AMGC_PHCountdownActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	RefreshDisplay();
}

void AMGC_PHCountdownActor::RefreshDisplay()
{
	const UWorld* World = GetWorld();
	const AMGC_PHGameState* GameState = World ? World->GetGameState<AMGC_PHGameState>() : nullptr;
	if (!GameState || !CenterText) return;

	const EMGC_PHPhase Phase = GameState->GetPHPhase();

	if (Phase == EMGC_PHPhase::Finished)
	{
		// 胜负横幅（金大字）：胜方复制可能晚于阶段到达，None 期保持隐藏，到达后只刷一次常驻
		const EMGC_PHWinner Winner = GameState->GetWinner();
		if (Winner == EMGC_PHWinner::None)
		{
			CenterText->SetHiddenInGame(true);
			return;
		}
		if (Winner != LastWinner)
		{
			LastWinner = Winner;
			CenterText->SetText(FText::AsCultureInvariant(
				Winner == EMGC_PHWinner::Hunters ? TEXT("HUNTERS WIN!") : TEXT("PROPS WIN!")));
			CenterText->SetTextRenderColor(FColor(255, 210, 60, 255)); // 金
			CenterText->SetWorldSize(PHCenterBannerWorldSize);
			CenterText->SetHiddenInGame(false);
		}
		return;
	}

	// 阶段倒计时：文本只在阶段/整秒变化时刷新（GS 各端按同步时钟自行推导）
	const int32 Seconds = FMath::CeilToInt(GameState->GetPhaseTimeRemaining());
	if (Phase == LastShownPhase && Seconds == LastShownSeconds) return;
	LastShownPhase = Phase;
	LastShownSeconds = Seconds;

	switch (Phase)
	{
	case EMGC_PHPhase::Hiding:
		CenterText->SetText(FText::AsCultureInvariant(FString::Printf(TEXT("HIDE %ds"), Seconds)));
		CenterText->SetTextRenderColor(FColor::White);
		break;
	case EMGC_PHPhase::Hunting:
		CenterText->SetText(FText::AsCultureInvariant(FString::Printf(TEXT("HUNT %ds"), Seconds)));
		CenterText->SetTextRenderColor(FColor(245, 70, 70, 255)); // 警示红
		break;
	default:
		break;
	}
	CenterText->SetHiddenInGame(false);
}
