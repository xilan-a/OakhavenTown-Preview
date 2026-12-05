// Copyright Cooker Game. All Rights Reserved.

#include "Actors/CCB_ParryAttackBot.h"
#include "DrawDebugHelpers.h"
#include "Utils/CCB_LevelFontUtils.h"
#include "Components/PointLightComponent.h"
#include "Components/TextRenderComponent.h"
#include "Components/CCB_CombatComponent.h"
#include "Data/CCB_AttackDefinition.h"
#include "Modules/CCB_BuiltinModules.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"

ACCB_ParryAttackBot::ACCB_ParryAttackBot(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;

	WarningLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("WarningLight"));
	WarningLight->SetupAttachment(RootComponent);
	WarningLight->SetRelativeLocation(FVector(0.0f, 0.0f, 100.0f));
	WarningLight->SetIntensity(0.0f);
	WarningLight->SetLightColor(FColor::Yellow);
	WarningLight->SetAttenuationRadius(350.0f);

	StateText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("StateText"));
	StateText->SetupAttachment(RootComponent);
	StateText->SetRelativeLocation(FVector(0.0f, 0.0f, 195.0f));
	StateText->SetWorldSize(52.0f);
	StateText->SetTextRenderColor(FColor(245, 250, 255));
	StateText->SetHorizontalAlignment(EHorizTextAligment::EHTA_Center);
	StateText->SetText(FText::FromString(TEXT("[陪练机器人就绪]")));
}

void ACCB_ParryAttackBot::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ACCB_ParryAttackBot, bIsStaggeredByParry);
	DOREPLIFETIME(ACCB_ParryAttackBot, CurrentPhase);
	DOREPLIFETIME(ACCB_ParryAttackBot, WindupEndTime);
}

double ACCB_ParryAttackBot::GetBotServerTimeSeconds() const
{
	UWorld* World = GetWorld();
	if (!World) return 0.0;
	if (const AGameStateBase* GS = World->GetGameState()) return GS->GetServerWorldTimeSeconds();
	return World->GetTimeSeconds();
}

void ACCB_ParryAttackBot::BeginPlay()
{
	Super::BeginPlay();
	if (StateText)
	{
		FCCB_LevelFontUtils::ApplyChineseFont(StateText, 52.0f, EHorizTextAligment::EHTA_Center);
	}
	CurrentPhase = ECCB_ParryBotPhase::Idle;
	PhaseTimer = AttackIntervalSeconds;
	UpdateVisualPresentation();
}

void ACCB_ParryAttackBot::OnRep_BotPhase()
{
	UpdateVisualPresentation();
}

void ACCB_ParryAttackBot::UpdateVisualPresentation()
{
	switch (CurrentPhase)
	{
	case ECCB_ParryBotPhase::Idle:
		SetLightState(FColor::Black, 0.0f);
		if (StateText) StateText->SetText(FText::FromString(TEXT("[陪练机器人就绪]")));
		break;
	case ECCB_ParryBotPhase::Windup:
		SetLightState(FColor::Yellow, 4000.0f);
		if (StateText) StateText->SetText(FText::FromString(TEXT("[!] 蓄力前摇中! 请按 [Q] 举盾格挡/招架!")));
		break;
	case ECCB_ParryBotPhase::Attacking:
		SetLightState(FColor::Red, 6000.0f);
		if (StateText) StateText->SetText(FText::FromString(TEXT("[挥砍击发]")));
		break;
	case ECCB_ParryBotPhase::Staggered:
		SetLightState(FColor::Cyan, 8000.0f);
		if (StateText) StateText->SetText(FText::FromString(TEXT("[*] [完美招架生效!] 机器人陷入 3.0秒 Stagger 硬直!")));
		break;
	}
}

APawn* ACCB_ParryAttackBot::FindTargetPlayerPawn(float MaxDistance) const
{
	UWorld* World = GetWorld();
	if (!World) return nullptr;

	APawn* NearestPawn = nullptr;
	float NearestDistSq = FMath::Square(MaxDistance);
	const FVector BotLoc = GetActorLocation();

	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		APlayerController* PC = It->Get();
		if (!PC) continue;
		APawn* Pawn = PC->GetPawn();
		if (!Pawn) continue;

		const float DistSq = FVector::DistSquared(BotLoc, Pawn->GetActorLocation());
		if (DistSq < NearestDistSq)
		{
			NearestDistSq = DistSq;
			NearestPawn = Pawn;
		}
	}

	if (!NearestPawn)
	{
		APawn* P0 = UGameplayStatics::GetPlayerPawn(World, 0);
		if (P0 && FVector::DistSquared(BotLoc, P0->GetActorLocation()) <= NearestDistSq) NearestPawn = P0;
	}

	return NearestPawn;
}

void ACCB_ParryAttackBot::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	UWorld* World = GetWorld();
	if (CurrentPhase == ECCB_ParryBotPhase::Windup && CurrentHealth > 0.0f && World && !IsRunningDedicatedServer() && World->GetNetMode() != NM_DedicatedServer)
	{
		const float Remaining = HasAuthority()
			? FMath::Max(0.0f, PhaseTimer)
			: FMath::Max(0.0f, static_cast<float>(WindupEndTime - GetBotServerTimeSeconds()));
		if (StateText)
		{
			StateText->SetText(FText::FromString(FString::Printf(
				TEXT("[!] 蓄力前摇: %.1f 秒\n(倒计时归零瞬间按 [Q] 触发完美招架!)"), Remaining)));
		}
		const float Radius = FMath::Lerp(50.0f, 250.0f, FMath::Clamp(Remaining / FMath::Max(0.01f, WindupSeconds), 0.0f, 1.0f));
		DrawDebugCircle(World, GetActorLocation() - FVector(0.0f, 0.0f, 85.0f), Radius, 32, FColor::Yellow, false, -1.0f, 0, 2.0f, FVector(1,0,0), FVector(0,1,0), false);
	}

	if (!HasAuthority()) return;

	if (CurrentHealth <= 0.0f)
	{
		if (CurrentPhase != ECCB_ParryBotPhase::Idle || bIsStaggeredByParry)
		{
			bIsStaggeredByParry = false;
			CurrentPhase = ECCB_ParryBotPhase::Idle;
			WindupEndTime = 0.0;
			UpdateVisualPresentation();
		}
		return;
	}

	if (CurrentPhase == ECCB_ParryBotPhase::Staggered)
	{
		PhaseTimer -= DeltaSeconds;
		if (PhaseTimer <= 0.0f)
		{
			bIsStaggeredByParry = false;
			CurrentPhase = ECCB_ParryBotPhase::Idle;
			PhaseTimer = AttackIntervalSeconds;
			WindupEndTime = 0.0;
			UpdateVisualPresentation();
		}
		return;
	}

	if (CurrentPhase == ECCB_ParryBotPhase::Idle)
	{
		PhaseTimer -= DeltaSeconds;
		if (PhaseTimer <= 0.0f)
		{
			APawn* PlayerPawn = FindTargetPlayerPawn(300.0f);
			if (PlayerPawn)
			{
				CurrentPhase = ECCB_ParryBotPhase::Windup;
				PhaseTimer = WindupSeconds;
				WindupEndTime = GetBotServerTimeSeconds() + static_cast<double>(WindupSeconds);
				UpdateVisualPresentation();
				ForceNetUpdate();
			}
			else
			{
				PhaseTimer = 1.0f;
			}
		}
	}
	else if (CurrentPhase == ECCB_ParryBotPhase::Windup)
	{
		PhaseTimer -= DeltaSeconds;
		if (PhaseTimer <= 0.0f)
		{
			CurrentPhase = ECCB_ParryBotPhase::Attacking;
			PhaseTimer = 0.35f;
			WindupEndTime = 0.0;
			UpdateVisualPresentation();
			ExecuteAttackSwing();
		}
	}
	else if (CurrentPhase == ECCB_ParryBotPhase::Attacking)
	{
		PhaseTimer -= DeltaSeconds;
		if (PhaseTimer <= 0.0f)
		{
			if (CurrentPhase != ECCB_ParryBotPhase::Staggered)
			{
				CurrentPhase = ECCB_ParryBotPhase::Idle;
				PhaseTimer = AttackIntervalSeconds;
				UpdateVisualPresentation();
			}
		}
	}
}

void ACCB_ParryAttackBot::ExecuteAttackSwing()
{
	if (!HasAuthority() || CurrentHealth <= 0.0f) return;

	APawn* PlayerPawn = FindTargetPlayerPawn(250.0f);
	if (!PlayerPawn) return;

	if (!IsValid(CachedSwingAttackDef))
	{
		CachedSwingAttackDef = NewObject<UCCB_AttackDefinition>(this);
	}
	if (!IsValid(CachedDamageModule))
	{
		CachedDamageModule = NewObject<UCCB_DirectDamageEffectModule>(this);
	}
	if (!CachedSwingAttackDef || !CachedDamageModule) return;

	CachedSwingAttackDef->BaseDamage = BotAttackDamage;
	CachedSwingAttackDef->PoiseDamage = 35.0f;

	FCCB_AttackContext Context;
	Context.InstigatorActor = this;
	Context.AttackDefinition = CachedSwingAttackDef;

	FCCB_ValidatedHit ValidHit;
	ValidHit.TargetActor = PlayerPawn;
	ValidHit.HitResult.ImpactPoint = PlayerPawn->GetActorLocation();
	ValidHit.HitResult.Location = PlayerPawn->GetActorLocation();
	ValidHit.HitResult.ImpactNormal = (GetActorLocation() - PlayerPawn->GetActorLocation()).GetSafeNormal();
	ValidHit.HitResult.bBlockingHit = true;
	ValidHit.DamageScale = 1.0f;

	TArray<FCCB_ValidatedHit> Hits;
	Hits.Add(ValidHit);

	FCCB_AttackResult AttkResult;
	FText FailReason;
	CachedDamageModule->ApplyEffects(Context, Hits, AttkResult, FailReason);
}

bool ACCB_ParryAttackBot::RequestHitReaction(const FCCB_HitReactionRequest& Request)
{
	if (!HasAuthority() || CurrentHealth <= 0.0f) return false;

	if (Request.Type == ECCB_HitReactionType::Stagger)
	{
		bIsStaggeredByParry = true;
		CurrentPhase = ECCB_ParryBotPhase::Staggered;
		PhaseTimer = 3.0f;
		WindupEndTime = 0.0;
		UpdateVisualPresentation();
		ForceNetUpdate();
		return true;
	}
	return false;
}

void ACCB_ParryAttackBot::ResetCombatTestDummy()
{
	Super::ResetCombatTestDummy();
	if (HasAuthority()) ResetBotState();
}

void ACCB_ParryAttackBot::ResetBotState()
{
	if (!HasAuthority()) return;

	CurrentPhase = ECCB_ParryBotPhase::Idle;
	PhaseTimer = AttackIntervalSeconds;
	bIsStaggeredByParry = false;
	WindupEndTime = 0.0;
	UpdateVisualPresentation();
}

void ACCB_ParryAttackBot::SetLightState(const FColor& Color, float Intensity)
{
	if (!WarningLight) return;
	WarningLight->SetLightColor(Color);
	WarningLight->SetIntensity(Intensity);
}
