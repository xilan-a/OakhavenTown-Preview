// Copyright Cooker Game. All Rights Reserved.

#include "Actors/CCB_GASCombatDummy.h"
#include "Components/CGAS_AbilitySystemComponent.h"
#include "Components/Submodules/CGAS_VitalSet.h"
#include "Components/Submodules/CGAS_MetaSet.h"
#include "Modules/CGAS_GameplayEffect_Damage.h"
#include "Types/CGAS_Tags.h"
#include "Components/CCB_StateTagsComponent.h"
#include "Components/CCB_HitReactionComponent.h"
#include "Solvers/CCB_DamageCalculation.h"
#include "Subsystems/CCB_RulesetSubsystem.h"
#include "Types/CCB_Tags.h"
#include "Utils/CCB_LevelFontUtils.h"
#include "Components/TextRenderComponent.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "Net/UnrealNetwork.h"

ACCB_GASCombatDummy::ACCB_GASCombatDummy()
{
	bReplicates = true;

	AbilitySystemComponent = CreateDefaultSubobject<UCGAS_AbilitySystemComponent>(TEXT("AbilitySystemComponent"));
	AbilitySystemComponent->SetIsReplicated(true);
	AbilitySystemComponent->SetReplicationMode(EGameplayEffectReplicationMode::Minimal);

	VitalAttributeSet = CreateDefaultSubobject<UCGAS_VitalSet>(TEXT("VitalAttributeSet"));
	MetaAttributeSet = CreateDefaultSubobject<UCGAS_MetaSet>(TEXT("MetaAttributeSet"));

	GASTitleText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("GASTitleText"));
	GASTitleText->SetupAttachment(RootComponent);
	GASTitleText->SetRelativeLocation(FVector(0.0f, 0.0f, 195.0f));
	GASTitleText->SetRelativeRotation(FRotator::ZeroRotator);
	GASTitleText->SetHorizontalAlignment(EHTA_Center);
	GASTitleText->SetWorldSize(52.0f);
	GASTitleText->SetTextRenderColor(FColor(210, 140, 255));
	GASTitleText->SetText(FText::FromString(TEXT("【GAS 双轨对账假人】\nASC + VitalSet + MetaSet + Port B")));
}

void ACCB_GASCombatDummy::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ACCB_GASCombatDummy, ConfiguredArmor);
}

void ACCB_GASCombatDummy::BeginPlay()
{
	Super::BeginPlay();

	if (AbilitySystemComponent)
	{
		AbilitySystemComponent->InitAbilityActorInfo(this, this);
		if (HasAuthority())
		{
			if (VitalAttributeSet && !AbilitySystemComponent->GetSet<UCGAS_VitalSet>())
			{
				AbilitySystemComponent->AddAttributeSetSubobject(VitalAttributeSet.Get());
			}
			if (MetaAttributeSet && !AbilitySystemComponent->GetSet<UCGAS_MetaSet>())
			{
				AbilitySystemComponent->AddAttributeSetSubobject(MetaAttributeSet.Get());
			}
		}
	}

	if (HasAuthority() && VitalAttributeSet)
	{
		VitalAttributeSet->InitMaxHealth(MaxHealth);
		VitalAttributeSet->InitHealth(MaxHealth);
		VitalAttributeSet->InitMaxShield(0.0f);
		VitalAttributeSet->InitShield(0.0f);
		VitalAttributeSet->SetOutOfHealthBroadcasted(false);
	}

	if (!IsRunningDedicatedServer())
	{
		FCCB_LevelFontUtils::ApplyChineseFont(GASTitleText);
		if (UTextRenderComponent* TextComp = GetHeadupStatusText())
		{
			FCCB_LevelFontUtils::ApplyChineseFont(TextComp, 26.0f, EHorizTextAligment::EHTA_Center, EVerticalTextAligment::EVRTA_TextCenter);
		}
	}
	RefreshStatusWidget();
	RefreshGASDisplay();
}

UAbilitySystemComponent* ACCB_GASCombatDummy::GetAbilitySystemComponent() const
{
	return AbilitySystemComponent;
}

FCCB_DamageResult ACCB_GASCombatDummy::ReceiveDamage(const FCCB_DamagePacket& Packet)
{
	FCCB_DamageResult Result;
	if (!HasAuthority() || CurrentHealth <= 0.0f) return Result;
	if (!FMath::IsFinite(Packet.Amount) || Packet.Amount <= 0.0f) return Result;

	const float MitigatedDamage = FCCB_DamageCalculator::CalculateMitigatedDamage(Packet.Amount, 1.0f, ConfiguredArmor);
	if (AbilitySystemComponent && VitalAttributeSet && MetaAttributeSet)
	{
		FGameplayEffectContextHandle EffectContext = AbilitySystemComponent->MakeEffectContext();
		AActor* InstigatorActor = Cast<AActor>(Packet.Instigator.Get());
		AActor* CauserActor = Cast<AActor>(Packet.Causer.Get());
		EffectContext.AddInstigator(InstigatorActor ? InstigatorActor : this, CauserActor ? CauserActor : this);

		FGameplayEffectSpecHandle SpecHandle = UCGAS_GameplayEffect_Damage::MakeDamageSpec(AbilitySystemComponent, MitigatedDamage, EffectContext);
		if (SpecHandle.IsValid())
		{
			AbilitySystemComponent->ApplyGameplayEffectSpecToSelf(*SpecHandle.Data.Get());
		}
		else
		{
			VitalAttributeSet->SetHealth(FMath::Max(0.0f, VitalAttributeSet->GetHealth() - MitigatedDamage));
		}
		CurrentHealth = VitalAttributeSet->GetHealth();
	}
	else if (VitalAttributeSet)
	{
		const float NewHP = FMath::Max(0.0f, VitalAttributeSet->GetHealth() - MitigatedDamage);
		VitalAttributeSet->SetHealth(NewHP);
		CurrentHealth = NewHP;
	}
	else
	{
		CurrentHealth = FMath::Max(0.0f, CurrentHealth - MitigatedDamage);
	}

	Result.bApplied = true;
	Result.ActualDamage = MitigatedDamage;
	Result.bKilled = (CurrentHealth <= 0.0f);
	Result.bArmorHit = (ConfiguredArmor > 0.0f);
	Result.bCritical = Packet.bHeadshotAny;
	Result.ResultTags = Packet.PayloadTags;

	// XMOD-02: 受击韧性与硬直反应统一由伤害/弹道管线驱动，假人内部不再重复调用 HandleCombatImpact

	// 触发与基础假人完全一致的受击光效、飘字、委托广播与血条刷新
	MulticastPlayHitFeedback(Result.ActualDamage, Packet.bHeadshotAny, Packet.RepresentativeHit.ImpactPoint, CurrentHealth, MaxHealth);
	ForceNetUpdate();
	OnDummyHit.Broadcast(this, Result.ActualDamage, Packet.bHeadshotAny, Result.bKilled);
	RefreshStatusWidget();
	RefreshGASDisplay();

	if (Result.bKilled && IsAutoResetAfterDeathEnabled())
	{
		if (GetStateTagsComponent())
		{
			GetStateTagsComponent()->SetInternalStateTag(CCB_Tags::State_Dead, true);
		}
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().SetTimer(AutoResetTimerHandle, this, &ACCB_GASCombatDummy::ResetCombatTestDummy, GetAutoResetDelay(), false);
		}
	}

	return Result;
}

void ACCB_GASCombatDummy::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!IsRunningDedicatedServer() && GASTitleText)
	{
		if (UWorld* World = GetWorld())
		{
			if (APlayerController* PC = World->GetFirstPlayerController())
			{
				if (APlayerCameraManager* CamMgr = PC->PlayerCameraManager)
				{
					const FVector CamLoc = CamMgr->GetCameraLocation();
					const FVector TitleLoc = GASTitleText->GetComponentLocation();
					GASTitleText->SetWorldRotation((CamLoc - TitleLoc).Rotation());
				}
			}
		}
	}
}

void ACCB_GASCombatDummy::OnRep_CurrentHealth()
{
	Super::OnRep_CurrentHealth();
	RefreshStatusWidget();
	RefreshGASDisplay();
}

void ACCB_GASCombatDummy::OnRep_ConfiguredArmor()
{
	RefreshStatusWidget();
	RefreshGASDisplay();
}

void ACCB_GASCombatDummy::ResetCombatTestDummy()
{
	if (!HasAuthority()) return;
	Super::ResetCombatTestDummy();

	if (VitalAttributeSet)
	{
		VitalAttributeSet->InitMaxHealth(MaxHealth);
		VitalAttributeSet->InitHealth(MaxHealth);
		VitalAttributeSet->SetOutOfHealthBroadcasted(false);
	}
	if (AbilitySystemComponent)
	{
		AbilitySystemComponent->SetLooseGameplayTagCount(CGAS_Tags::State::Dead, 0);
		AbilitySystemComponent->SetReplicatedLooseTagCount(CGAS_Tags::State::Dead, 0);
	}
	CurrentHealth = MaxHealth;
	ForceNetUpdate();
	RefreshStatusWidget();
	RefreshGASDisplay();
}

void ACCB_GASCombatDummy::SetArmorValue(float InArmor)
{
	if (!HasAuthority()) return;
	ConfiguredArmor = FMath::IsFinite(InArmor) ? FMath::Max(0.0f, InArmor) : 0.0f;
	ForceNetUpdate();
	RefreshStatusWidget();
	RefreshGASDisplay();
}

void ACCB_GASCombatDummy::RefreshStatusWidget()
{
	Super::RefreshStatusWidget();

	const float ArmorVal = ConfiguredArmor;
	const float Poise = GetHitReactionComponent() ? GetHitReactionComponent()->GetCurrentPoise() : 100.0f;
	const bool bPoiseBroken = GetStateTagsComponent() && GetStateTagsComponent()->HasTag(CCB_Tags::State_PoiseBroken);

	if (UTextRenderComponent* TextComp = GetHeadupStatusText())
	{
		const bool bDamageTimerActive = GetWorld() && GetWorld()->GetTimerManager().IsTimerActive(DamageNumberTimerHandle);
		if (bDamageTimerActive)
		{
			TextComp->SetTextRenderColor(bCachedLastCritical ? FColor(255, 80, 80) : FColor(255, 230, 60));
			if (ArmorVal > 0.0f)
			{
				TextComp->SetText(FText::FromString(FString::Printf(
					TEXT("-%d%s\nHP: %d/%d | 护甲: %d | 韧性: %d%s"),
					FMath::RoundToInt(CachedLastDamage),
					bCachedLastCritical ? TEXT(" [暴击!]") : TEXT(""),
					FMath::RoundToInt(CurrentHealth),
					FMath::RoundToInt(MaxHealth),
					FMath::RoundToInt(ArmorVal),
					FMath::RoundToInt(Poise),
					bPoiseBroken ? TEXT(" [破防!]") : TEXT(""))));
			}
			else
			{
				TextComp->SetText(FText::FromString(FString::Printf(
					TEXT("-%d%s\nHP: %d/%d | 韧性: %d%s"),
					FMath::RoundToInt(CachedLastDamage),
					bCachedLastCritical ? TEXT(" [暴击!]") : TEXT(""),
					FMath::RoundToInt(CurrentHealth),
					FMath::RoundToInt(MaxHealth),
					FMath::RoundToInt(Poise),
					bPoiseBroken ? TEXT(" [破防!]") : TEXT(""))));
			}
		}
		else
		{
			TextComp->SetTextRenderColor(bPoiseBroken ? FColor(255, 100, 50) : FColor(80, 255, 120));
			if (ArmorVal > 0.0f)
			{
				TextComp->SetText(FText::FromString(FString::Printf(
					TEXT("HP: %d/%d | 护甲: %d | 韧性: %d%s"),
					FMath::RoundToInt(CurrentHealth),
					FMath::RoundToInt(MaxHealth),
					FMath::RoundToInt(ArmorVal),
					FMath::RoundToInt(Poise),
					bPoiseBroken ? TEXT(" [破防!]") : TEXT(""))));
			}
			else
			{
				TextComp->SetText(FText::FromString(FString::Printf(
					TEXT("HP: %d/%d | 韧性: %d%s"),
					FMath::RoundToInt(CurrentHealth),
					FMath::RoundToInt(MaxHealth),
					FMath::RoundToInt(Poise),
					bPoiseBroken ? TEXT(" [破防!]") : TEXT(""))));
			}
		}
	}
}

void ACCB_GASCombatDummy::RefreshGASDisplay()
{
	if (!GASTitleText) return;

	const float ArmorVal = ConfiguredArmor;
	if (ArmorVal > 0.0f)
	{
		GASTitleText->SetText(FText::FromString(FString::Printf(
			TEXT("【GAS 双轨对账假人】\n生命值: %.0f / %.0f | 护甲: %.0f (GAS管线受击)\nASC: 有效 | Port B: 桥接"),
			CurrentHealth, MaxHealth, ArmorVal)));
	}
	else
	{
		GASTitleText->SetText(FText::FromString(FString::Printf(
			TEXT("【GAS 双轨对账假人】\n生命值: %.0f / %.0f (GAS管线受击)\nASC: 有效 | Port B: 桥接"),
			CurrentHealth, MaxHealth)));
	}
	FCCB_LevelFontUtils::ApplyChineseFont(GASTitleText);
}
