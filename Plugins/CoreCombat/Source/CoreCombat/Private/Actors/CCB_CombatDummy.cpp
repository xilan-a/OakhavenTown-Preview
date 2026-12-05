// Copyright Epic Games, Inc. All Rights Reserved.

#include "Actors/CCB_CombatDummy.h"
#include "CoreCombat.h"
#include "Components/CapsuleComponent.h"
#include "Components/CCB_CombatComponent.h"
#include "Components/CCB_HitReactionComponent.h"
#include "Components/CCB_LagCompensationComponent.h"
#include "Components/CCB_StateTagsComponent.h"
#include "Components/CCB_SuppressionComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/WidgetComponent.h"
#include "Components/TextRenderComponent.h"
#include "Types/CCB_Tags.h"
#include "UI/CCB_CombatStatusWidget.h"
#include "Types/CCB_CollisionChannels.h"
#include "Net/UnrealNetwork.h"
#include "UObject/ConstructorHelpers.h"

ACCB_CombatDummy::ACCB_CombatDummy(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;
	bReplicates = true;

	GetCapsuleComponent()->InitCapsuleSize(40.0f, 90.0f);
	GetCapsuleComponent()->ComponentTags.AddUnique(FName(TEXT("CombatHitbox")));
	GetCapsuleComponent()->SetCollisionResponseToChannel(CCB_Collision::GetCombatTraceChannel(), ECR_Block);
	if (GetMesh())
	{
		GetMesh()->SetRelativeLocation(FVector(0.0f, 0.0f, -90.0f));
		GetMesh()->SetRelativeRotation(FRotator(0.0f, -90.0f, 0.0f));
		GetMesh()->SetCollisionResponseToChannel(CCB_Collision::GetCombatTraceChannel(), ECR_Block);
	}

	CombatComponent = CreateDefaultSubobject<UCCB_CombatComponent>(TEXT("CombatComponent"));
	HitReactionComponent = CreateDefaultSubobject<UCCB_HitReactionComponent>(TEXT("HitReactionComponent"));
	LagCompensationComponent = CreateDefaultSubobject<UCCB_LagCompensationComponent>(TEXT("LagCompensationComponent"));
	// 训练假人：历史回溯 Miss 时允许回退当前帧命中，保证静止靶在任何时序下可被击中
	LagCompensationComponent->bAllowCurrentFrameFallbackHits = true;
	// 近失压制的受害者载体：弹道掠过头部时累积压制并打 CCB.State.UnderSuppression（HUD/AI 可读）
	SuppressionComponent = CreateDefaultSubobject<UCCB_SuppressionComponent>(TEXT("SuppressionComponent"));
	StateTagsComponent = CreateDefaultSubobject<UCCB_StateTagsComponent>(TEXT("StateTagsComponent"));

	TestVisualMeshComponent = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("TestVisualMeshComponent"));
	TestVisualMeshComponent->SetupAttachment(GetRootComponent());
	TestVisualMeshComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderMeshFinder(
		TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (CylinderMeshFinder.Succeeded())
	{
		TestVisualMeshComponent->SetStaticMesh(CylinderMeshFinder.Object);
		TestVisualMeshComponent->SetRelativeScale3D(FVector(0.7f, 0.7f, 1.8f));
		TestVisualMeshComponent->SetRelativeLocation(FVector::ZeroVector);
		TestVisualMeshComponent->SetRelativeRotation(FRotator::ZeroRotator);
	}

	StatusWidgetComponent = CreateDefaultSubobject<UWidgetComponent>(TEXT("StatusWidgetComponent"));
	StatusWidgetComponent->SetupAttachment(GetRootComponent());
	StatusWidgetComponent->SetRelativeLocation(FVector(0.0f, 0.0f, 155.0f));
	StatusWidgetComponent->SetWidgetSpace(EWidgetSpace::Screen);
	StatusWidgetComponent->SetDrawSize(FVector2D(150.0f, 38.0f));

	HeadupStatusText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("HeadupStatusText"));
	HeadupStatusText->SetupAttachment(GetRootComponent());
	HeadupStatusText->SetRelativeLocation(FVector(0.0f, 0.0f, 115.0f));
	HeadupStatusText->SetHorizontalAlignment(EHTA_Center);
	HeadupStatusText->SetVerticalAlignment(EVRTA_TextCenter);
	HeadupStatusText->SetWorldSize(26.0f);
	HeadupStatusText->SetTextRenderColor(FColor(80, 255, 120));

	HitFlashLightComponent = CreateDefaultSubobject<UPointLightComponent>(TEXT("HitFlashLightComponent"));
	HitFlashLightComponent->SetupAttachment(GetRootComponent());
	HitFlashLightComponent->SetRelativeLocation(FVector(0.0f, 0.0f, 40.0f));
	HitFlashLightComponent->SetIntensity(0.0f);
	HitFlashLightComponent->SetLightColor(FLinearColor(1.0f, 0.35f, 0.1f));
	HitFlashLightComponent->SetAttenuationRadius(250.0f);
	HitFlashLightComponent->SetCastShadows(false);

	FeedbackWidgetClass = TSoftClassPtr<UCCB_CombatStatusWidget>(FSoftClassPath(TEXT("/CoreCombat/UI/WBP_CCB_CombatStatus.WBP_CCB_CombatStatus_C")));
	CurrentHealth = MaxHealth;
}

void ACCB_CombatDummy::BeginPlay()
{
	Super::BeginPlay();
	if (HasAuthority()) CurrentHealth = MaxHealth;

	// 强制重置网格体相对位移以消除序列化或外部调整引起的碰撞箱错位（Cylinder 原生轴心在几何中心 Z=0）
	if (TestVisualMeshComponent)
	{
		TestVisualMeshComponent->SetRelativeLocation(FVector::ZeroVector);
		TestVisualMeshComponent->SetRelativeRotation(FRotator::ZeroRotator);
		DefaultVisualScale = TestVisualMeshComponent->GetRelativeScale3D();
	}

	// 若使用了骨骼网格体，将其对齐到胶囊体底部 (0, 0, -HalfHeight)
	if (GetMesh() && GetCapsuleComponent())
	{
		const float HalfHeight = GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight();
		GetMesh()->SetRelativeLocation(FVector(0.0f, 0.0f, -HalfHeight));
		GetMesh()->SetRelativeRotation(FRotator(0.0f, -90.0f, 0.0f));
	}

	if (IsRunningDedicatedServer())
	{
		SetActorTickEnabled(false);
		return;
	}

	if (StatusWidgetComponent)
	{
		if (!StatusWidgetComponent->GetWidgetClass())
		{
			UClass* LoadedWidgetClass = FeedbackWidgetClass.LoadSynchronous();
			if (LoadedWidgetClass)
			{
				StatusWidgetComponent->SetWidgetClass(LoadedWidgetClass);
				StatusWidgetComponent->InitWidget();
			}
		}
		// 保持 Screen 空间，紧凑尺寸悬于头顶上方，不改写 WidgetSpace 防止 SceneProxy 丢失
		StatusWidgetComponent->SetRelativeLocation(FVector(0.0f, 0.0f, 155.0f));
		StatusWidgetComponent->SetDrawSize(FVector2D(150.0f, 38.0f));
		StatusWidget = Cast<UCCB_CombatStatusWidget>(StatusWidgetComponent->GetUserWidgetObject());
	}
	if (HeadupStatusText)
	{
		HeadupStatusText->SetRelativeLocation(FVector(0.0f, 0.0f, 115.0f));
		UCCB_CombatStatusWidget::ApplyChinese3DText(HeadupStatusText);
	}
	RefreshStatusWidget();
}

void ACCB_CombatDummy::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!IsRunningDedicatedServer() && HeadupStatusText)
	{
		if (UWorld* World = GetWorld())
		{
			if (APlayerController* PC = World->GetFirstPlayerController())
			{
				if (APlayerCameraManager* CamMgr = PC->PlayerCameraManager)
				{
					const FVector CamLoc = CamMgr->GetCameraLocation();
					const FVector TextLoc = HeadupStatusText->GetComponentLocation();
					HeadupStatusText->SetWorldRotation((CamLoc - TextLoc).Rotation());
				}
			}
		}
	}
}

void ACCB_CombatDummy::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(DamageNumberTimerHandle);
		World->GetTimerManager().ClearTimer(HitFlashTimerHandle);
		World->GetTimerManager().ClearTimer(AutoResetTimerHandle);
	}
	Super::EndPlay(EndPlayReason);
}

void ACCB_CombatDummy::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ACCB_CombatDummy, MaxHealth);
	DOREPLIFETIME(ACCB_CombatDummy, CurrentHealth);
}

void ACCB_CombatDummy::OnRep_MaxHealth()
{
	RefreshStatusWidget();
}

void ACCB_CombatDummy::OnRep_CurrentHealth()
{
	if (CurrentHealth >= MaxHealth && GetWorld()) GetWorld()->GetTimerManager().ClearTimer(DamageNumberTimerHandle);
	RefreshStatusWidget();
}

void ACCB_CombatDummy::MulticastPlayHitFeedback_Implementation(float Damage, bool bCritical, const FVector& ImpactPoint, float AuthoritativeCurrentHealth, float AuthoritativeMaxHealth)
{
	(void)ImpactPoint;
	(void)AuthoritativeCurrentHealth;
	(void)AuthoritativeMaxHealth;
	if (IsRunningDedicatedServer()) return;

	CachedLastDamage = Damage;
	bCachedLastCritical = bCritical;

	// CORE-09: 不在不可靠多播中覆写 ReplicatedUsing 血量字段，避免乱序 RPC 导致血条回退或吞没 OnRep_CurrentHealth
	if (HitFlashLightComponent)
	{
		HitFlashLightComponent->SetIntensity(HitFlashIntensity);
	}
	if (TestVisualMeshComponent && HitPulseScale > 1.0f)
	{
		TestVisualMeshComponent->SetRelativeScale3D(DefaultVisualScale * HitPulseScale);
	}

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(HitFlashTimerHandle, this, &ACCB_CombatDummy::RestoreHitVisual, FMath::Max(HitFlashDuration, 0.02f), false);
		World->GetTimerManager().ClearTimer(DamageNumberTimerHandle);
		World->GetTimerManager().SetTimer(DamageNumberTimerHandle, this, &ACCB_CombatDummy::HideDamageNumber, FMath::Max(DamageNumberDuration, 0.05f), false);
	}

	if (StatusWidget) StatusWidget->ShowDamage(Damage);
	RefreshStatusWidget();
}

FCCB_DamageResult ACCB_CombatDummy::ReceiveDamage(const FCCB_DamagePacket& Packet)
{
	UE_LOG(LogCoreCombat, Verbose, TEXT("[CCB_FIRE_LOG][Dummy::ReceiveDamage] Received call! Dummy=%s, Damage=%f, CurrentHealth=%f, bHeadshot=%d"),
		*GetName(), Packet.Amount, CurrentHealth, Packet.bHeadshotAny);

	FCCB_DamageResult Result;
	if (!HasAuthority()) return Result;
	if (CurrentHealth <= 0.0f || !FMath::IsFinite(Packet.Amount) || Packet.Amount <= 0.0f) return Result;

	const float EffectiveDamage = Packet.Amount;
	CurrentHealth = FMath::Max(0.0f, CurrentHealth - EffectiveDamage);

	Result.bApplied = true;
	Result.ActualDamage = EffectiveDamage;
	Result.bKilled = (CurrentHealth <= 0.0f);
	Result.bCritical = Packet.bHeadshotAny;
	Result.ResultTags = Packet.PayloadTags;

	// Visual flash & numbers（网络多播至所有客户端表现）
	MulticastPlayHitFeedback(EffectiveDamage, Packet.bHeadshotAny, Packet.RepresentativeHit.ImpactPoint, CurrentHealth, MaxHealth);
	ForceNetUpdate();

	// 触发受击委托广播，通知监听者（如射击场总管统计与 TTK 计时）
	OnDummyHit.Broadcast(this, EffectiveDamage, Packet.bHeadshotAny, Result.bKilled);

	// XMOD-02: 受击反应与韧性扣减统一由伤害效果模块与弹道子系统驱动，避免假人内部硬编码 20.0f 二次扣韧

	if (!IsRunningDedicatedServer()) RefreshStatusWidget();

	if (Result.bKilled)
	{
		if (StateTagsComponent) StateTagsComponent->SetInternalStateTag(CCB_Tags::State_Dead, true);
		if (bAutoResetAfterDeath)
		{
			if (UWorld* World = GetWorld())
			{
				World->GetTimerManager().SetTimer(AutoResetTimerHandle, this, &ACCB_CombatDummy::ResetCombatTestDummy, AutoResetDelay, false);
			}
		}
	}

	return Result;
}

float ACCB_CombatDummy::TakeDamage(float DamageAmount, struct FDamageEvent const& DamageEvent, class AController* EventInstigator, AActor* DamageCauser)
{
	if (!HasAuthority() || !FMath::IsFinite(DamageAmount) || DamageAmount <= 0.0f) return 0.0f;
	const float SuperDamage = Super::TakeDamage(DamageAmount, DamageEvent, EventInstigator, DamageCauser);
	if (SuperDamage <= 0.0f) return 0.0f;

	FCCB_DamagePacket Packet;
	Packet.Amount = SuperDamage;
	Packet.Instigator = EventInstigator ? Cast<UObject>(EventInstigator) : Cast<UObject>(DamageCauser);
	Packet.Causer = DamageCauser;
	ReceiveDamage(Packet);
	return SuperDamage;
}

void ACCB_CombatDummy::ResetCombatTestDummy()
{
	if (!HasAuthority()) return;

	CurrentHealth = MaxHealth;
	ForceNetUpdate();
	if (StateTagsComponent) StateTagsComponent->SetInternalStateTag(CCB_Tags::State_Dead, false);

	if (!IsRunningDedicatedServer())
	{
		RestoreHitVisual();
		HideDamageNumber();
		RefreshStatusWidget();
	}
}

void ACCB_CombatDummy::RefreshStatusWidget()
{
	if (IsRunningDedicatedServer()) return;
	const float Poise = HitReactionComponent ? HitReactionComponent->GetCurrentPoise() : 100.0f;
	const float MaxPoiseVal = HitReactionComponent ? HitReactionComponent->GetMaxPoise() : 100.0f;
	const bool bPoiseBroken = StateTagsComponent && StateTagsComponent->HasTag(CCB_Tags::State_PoiseBroken);

	if (TestVisualMeshComponent)
	{
		TestVisualMeshComponent->SetRelativeRotation(bPoiseBroken ? FRotator(0.0f, 0.0f, 15.0f) : FRotator::ZeroRotator);
	}

	if (HeadupStatusText)
	{
		const bool bDamageTimerActive = GetWorld() && GetWorld()->GetTimerManager().IsTimerActive(DamageNumberTimerHandle);
		if (bDamageTimerActive)
		{
			HeadupStatusText->SetTextRenderColor(bCachedLastCritical ? FColor(255, 80, 80) : FColor(255, 230, 60));
			HeadupStatusText->SetText(FText::FromString(FString::Printf(
				TEXT("-%d%s\nHP: %d/%d | 韧性: %d%s"),
				FMath::RoundToInt(CachedLastDamage),
				bCachedLastCritical ? TEXT(" [暴击!]") : TEXT(""),
				FMath::RoundToInt(CurrentHealth),
				FMath::RoundToInt(MaxHealth),
				FMath::RoundToInt(Poise),
				bPoiseBroken ? TEXT(" [破防!]") : TEXT(""))));
		}
		else
		{
			HeadupStatusText->SetTextRenderColor(bPoiseBroken ? FColor(255, 100, 50) : FColor(80, 255, 120));
			HeadupStatusText->SetText(FText::FromString(FString::Printf(
				TEXT("HP: %d/%d | 韧性: %d%s"),
				FMath::RoundToInt(CurrentHealth),
				FMath::RoundToInt(MaxHealth),
				FMath::RoundToInt(Poise),
				bPoiseBroken ? TEXT(" [破防!]") : TEXT(""))));
		}
		UCCB_CombatStatusWidget::ApplyChinese3DText(HeadupStatusText);
	}

	if (!StatusWidget && StatusWidgetComponent)
	{
		StatusWidget = Cast<UCCB_CombatStatusWidget>(StatusWidgetComponent->GetUserWidgetObject());
	}
	if (StatusWidget)
	{
		StatusWidget->SetHealth(CurrentHealth, MaxHealth);
		StatusWidget->SetPoise(Poise, MaxPoiseVal, bPoiseBroken);
	}
}

void ACCB_CombatDummy::HideDamageNumber()
{
	if (StatusWidget) StatusWidget->HideDamage();
	RefreshStatusWidget();
}

void ACCB_CombatDummy::RestoreHitVisual()
{
	if (HitFlashLightComponent)
	{
		HitFlashLightComponent->SetIntensity(0.0f);
	}
	if (TestVisualMeshComponent)
	{
		TestVisualMeshComponent->SetRelativeScale3D(DefaultVisualScale);
	}
}
