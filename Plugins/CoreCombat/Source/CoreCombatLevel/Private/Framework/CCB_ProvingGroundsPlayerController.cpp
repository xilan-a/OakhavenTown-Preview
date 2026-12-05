// Copyright Cooker Game. All Rights Reserved.

#include "Framework/CCB_ProvingGroundsPlayerController.h"
#include "Framework/CCB_ProvingGroundsCharacter.h"
#include "Framework/CCB_ProvingGroundsResourceProvider.h"
#include "UI/CCB_LevelDebugHUD.h"
#include "Actors/CCB_ProvingGroundsManager.h"
#include "Actors/CCB_CombatDummy.h"
#include "Actors/CCB_GASCombatDummy.h"
#include "Components/CCB_CombatComponent.h"
#include "Components/CCB_CombatFeelComponent.h"
#include "Data/CCB_AttackDefinition.h"
#include "Data/CCB_CombatRuleSet.h"
#include "Data/CCB_WeaponDefinition.h"
#include "Modules/CCB_BuiltinModules.h"
#include "Subsystems/CCB_RulesetSubsystem.h"
#include "Types/CCB_Tags.h"
#include "Utils/CCB_ProvingGroundsCatalog.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Net/UnrealNetwork.h"

ACCB_ProvingGroundsPlayerController::ACCB_ProvingGroundsPlayerController()
{
	bReplicates = true;
	bShowMouseCursor = false;
	bEnableClickEvents = true;
	bEnableMouseOverEvents = true;
}

void ACCB_ProvingGroundsPlayerController::ReceiveCombatCameraImpulse_Implementation(const FCCB_CameraImpulseData& Impulse)
{
	if (CurrentRulesState.bZeroRecoil) return;
	APawn* ControlledPawn = GetPawn();
	if (!ControlledPawn) return;
	if (UCCB_CombatFeelComponent* FeelComp = ControlledPawn->FindComponentByClass<UCCB_CombatFeelComponent>())
	{
		FeelComp->ReceiveCombatCameraImpulse_Implementation(Impulse);
	}
}

void ACCB_ProvingGroundsPlayerController::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ACCB_ProvingGroundsPlayerController, CurrentRulesState);
}

void ACCB_ProvingGroundsPlayerController::BeginPlay()
{
	Super::BeginPlay();

	FCCB_ProvingGroundsCatalog::EnsureInitialized();

	if (HasAuthority())
	{
		// 继承场景中已存在的控制器规则状态，保证新加入玩家与现有局内规则一致
		if (UWorld* World = GetWorld())
		{
			for (TActorIterator<ACCB_ProvingGroundsPlayerController> It(World); It; ++It)
			{
				if (*It && *It != this)
				{
					CurrentRulesState = (*It)->CurrentRulesState;
					break;
				}
			}
		}
		ApplyRulesStateToWorld();
	}
	else
	{
		OnRep_RulesState();
	}

	if (IsLocalController())
	{
		FInputModeGameOnly InputMode;
		SetInputMode(InputMode);
	}
}

void ACCB_ProvingGroundsPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	DetachHubWidgetFromViewport();
	bIsHubUIOpen = false;
	CombatHubWidget.Reset();

	Super::EndPlay(EndPlayReason);
}

void ACCB_ProvingGroundsPlayerController::DetachHubWidgetFromViewport()
{
	if (!CombatHubWidget.IsValid())
	{
		AttachedViewport.Reset();
		AttachedLocalPlayer.Reset();
		return;
	}

	UGameViewportClient* Viewport = AttachedViewport.Get();
	if (!Viewport && GetWorld()) Viewport = GetWorld()->GetGameViewport();
	if (Viewport)
	{
		if (ULocalPlayer* LP = AttachedLocalPlayer.Get())
		{
			Viewport->RemoveViewportWidgetForPlayer(LP, CombatHubWidget.ToSharedRef());
		}
		else
		{
			Viewport->RemoveViewportWidgetContent(CombatHubWidget.ToSharedRef());
		}
	}
	AttachedViewport.Reset();
	AttachedLocalPlayer.Reset();
}

void ACCB_ProvingGroundsPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	if (!InputComponent) return;

	InputComponent->BindKey(EKeys::M, IE_Pressed, this, &ACCB_ProvingGroundsPlayerController::ToggleMouseCursor);
	InputComponent->BindKey(EKeys::Tab, IE_Pressed, this, &ACCB_ProvingGroundsPlayerController::ToggleHUDDebugOverlay);

	// 绑定 [K] 打开军械库，[J] 打开枪匠改装台，[L] 打开规则与调试设置
	InputComponent->BindKey(EKeys::K, IE_Pressed, this, &ACCB_ProvingGroundsPlayerController::ToggleArmoryUI);
	InputComponent->BindKey(EKeys::J, IE_Pressed, this, &ACCB_ProvingGroundsPlayerController::ToggleGunsmithUI);
	InputComponent->BindKey(EKeys::L, IE_Pressed, this, &ACCB_ProvingGroundsPlayerController::ToggleRulesConfigUI);
}

void ACCB_ProvingGroundsPlayerController::ToggleMouseCursor()
{
	bShowMouseCursor = !bShowMouseCursor;
	if (bShowMouseCursor)
	{
		FInputModeGameAndUI Mode;
		Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		Mode.SetHideCursorDuringCapture(false);
		SetInputMode(Mode);
	}
	else
	{
		FInputModeGameOnly Mode;
		SetInputMode(Mode);
	}
}

void ACCB_ProvingGroundsPlayerController::ToggleHUDDebugOverlay()
{
	ACCB_LevelDebugHUD* DebugHUD = Cast<ACCB_LevelDebugHUD>(GetHUD());
	if (DebugHUD) DebugHUD->ToggleDebugOverlay();
}

void ACCB_ProvingGroundsPlayerController::ToggleArmoryUI()
{
	OpenOrSwitchHubTab(ECCB_HubPanelTab::Armory);
}

void ACCB_ProvingGroundsPlayerController::ToggleGunsmithUI()
{
	OpenOrSwitchHubTab(ECCB_HubPanelTab::Gunsmith);
}

void ACCB_ProvingGroundsPlayerController::ToggleRulesConfigUI()
{
	OpenOrSwitchHubTab(ECCB_HubPanelTab::RulesConfig);
}

void ACCB_ProvingGroundsPlayerController::OpenOrSwitchHubTab(ECCB_HubPanelTab TargetTab)
{
	if (IsNetMode(NM_DedicatedServer)) return;
	if (!IsNetMode(NM_Standalone) && !IsLocalController()) return;

	// 如果已打开且按下了相同页签快捷键，则直接关闭
	if (bIsHubUIOpen && CombatHubWidget.IsValid() && CombatHubWidget->GetActiveTab() == TargetTab)
	{
		CloseCombatHubUI();
		return;
	}

	// 打开 UI 前先停止角色正在进行的开火、瞄准与冲刺
	if (ACCB_ProvingGroundsCharacter* Char = Cast<ACCB_ProvingGroundsCharacter>(GetPawn()))
	{
		Char->StopFire();
		Char->StopAim();
		Char->StopSprint();
	}

	if (!CombatHubWidget.IsValid())
	{
		CombatHubWidget = SNew(SCCB_CombatHubOverlay)
			.OwningController(this)
			.InitialTab(TargetTab);
	}
	else
	{
		CombatHubWidget->SwitchToTab(TargetTab);
	}

	if (!bIsHubUIOpen)
	{
		CombatHubWidget->RefreshUI();
		UWorld* World = GetWorld();
		UGameViewportClient* GameViewport = World ? World->GetGameViewport() : nullptr;
		if (GameViewport)
		{
			if (ULocalPlayer* LP = GetLocalPlayer())
			{
				GameViewport->AddViewportWidgetForPlayer(LP, CombatHubWidget.ToSharedRef(), 50);
				AttachedLocalPlayer = LP;
			}
			else
			{
				GameViewport->AddViewportWidgetContent(CombatHubWidget.ToSharedRef(), 50);
				AttachedLocalPlayer.Reset();
			}
			AttachedViewport = GameViewport;
		}
		bIsHubUIOpen = true;
	}

	bShowMouseCursor = true;
	FInputModeGameAndUI Mode;
	Mode.SetWidgetToFocus(CombatHubWidget);
	Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	Mode.SetHideCursorDuringCapture(false);
	SetInputMode(Mode);
}

void ACCB_ProvingGroundsPlayerController::CloseCombatHubUI()
{
	if (!bIsHubUIOpen) return;

	DetachHubWidgetFromViewport();
	bIsHubUIOpen = false;
	bShowMouseCursor = false;

	FInputModeGameOnly GameMode;
	SetInputMode(GameMode);
}

// ================================================================================================
// Server RPCs & 规则生效
// ================================================================================================

bool ACCB_ProvingGroundsPlayerController::CanModifyLevelRules() const
{
	if (!HasAuthority()) return false;
	const ENetMode NetMode = GetNetMode();
	if (NetMode == NM_Standalone) return true;
	if (NetMode == NM_ListenServer) return IsLocalController();
	if (bHasRulesAdminPrivilege) return true;
	if (const UWorld* World = GetWorld())
	{
		if (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It)
		{
			return (It->Get() == this);
		}
	}
	return false;
}

void ACCB_ProvingGroundsPlayerController::BroadcastRulesStateToControllers()
{
	UWorld* World = GetWorld();
	if (!World || !HasAuthority()) return;

	for (TActorIterator<ACCB_ProvingGroundsPlayerController> It(World); It; ++It)
	{
		ACCB_ProvingGroundsPlayerController* OtherPC = *It;
		if (OtherPC && OtherPC != this)
		{
			OtherPC->CurrentRulesState = CurrentRulesState;
			OtherPC->OnRep_RulesState();
		}
	}
}

bool ACCB_ProvingGroundsPlayerController::ServerSetCombatRuleSetMode_Validate(ECCB_CombatRuleSetMode NewMode)
{
	return static_cast<uint8>(NewMode) <= static_cast<uint8>(ECCB_CombatRuleSetMode::MeleeOnly);
}

void ACCB_ProvingGroundsPlayerController::ServerSetCombatRuleSetMode_Implementation(ECCB_CombatRuleSetMode NewMode)
{
	if (!CanModifyLevelRules()) return;
	CurrentRulesState.RuleSetMode = NewMode;
	ApplyRulesStateToWorld();
	OnRep_RulesState();
}

bool ACCB_ProvingGroundsPlayerController::ServerSetNetFaultMode_Validate(ECCB_NetFaultMode NewMode)
{
	return static_cast<uint8>(NewMode) <= static_cast<uint8>(ECCB_NetFaultMode::OutOfOrder);
}

void ACCB_ProvingGroundsPlayerController::ServerSetNetFaultMode_Implementation(ECCB_NetFaultMode NewMode)
{
	if (!CanModifyLevelRules()) return;
	CurrentRulesState.NetFaultMode = NewMode;
	ApplyRulesStateToWorld();
	OnRep_RulesState();
}

bool ACCB_ProvingGroundsPlayerController::ServerSetInfiniteAmmo_Validate(bool bEnable)
{
	(void)bEnable;
	return true;
}

void ACCB_ProvingGroundsPlayerController::ServerSetInfiniteAmmo_Implementation(bool bEnable)
{
	if (!CanModifyLevelRules()) return;
	CurrentRulesState.bInfiniteAmmo = bEnable;
	ApplyRulesStateToWorld();
	OnRep_RulesState();
}

bool ACCB_ProvingGroundsPlayerController::ServerSetTrajectoryDraw_Validate(bool bEnable)
{
	(void)bEnable;
	return true;
}

void ACCB_ProvingGroundsPlayerController::ServerSetTrajectoryDraw_Implementation(bool bEnable)
{
	if (!CanModifyLevelRules()) return;
	CurrentRulesState.bTrajectoryDraw = bEnable;
	ApplyRulesStateToWorld();
	OnRep_RulesState();
}

bool ACCB_ProvingGroundsPlayerController::ServerSetTrajectoryDuration_Validate(float NewDuration)
{
	return FMath::IsFinite(NewDuration) && NewDuration >= 0.25f && NewDuration <= 30.0f;
}

void ACCB_ProvingGroundsPlayerController::ServerSetTrajectoryDuration_Implementation(float NewDuration)
{
	if (!CanModifyLevelRules()) return;
	CurrentRulesState.TrajectoryDuration = FMath::Clamp(NewDuration, 0.25f, 30.0f);
	ApplyRulesStateToWorld();
	OnRep_RulesState();
}

bool ACCB_ProvingGroundsPlayerController::ServerSetBallisticsMode_Validate(bool bEnablePhysicalBallistics)
{
	(void)bEnablePhysicalBallistics;
	return true;
}

void ACCB_ProvingGroundsPlayerController::ServerSetBallisticsMode_Implementation(bool bEnablePhysicalBallistics)
{
	if (!CanModifyLevelRules()) return;
	CurrentRulesState.bPhysicalBallistics = bEnablePhysicalBallistics;
	if (bEnablePhysicalBallistics && CurrentRulesState.RuleSetMode == ECCB_CombatRuleSetMode::MeleeOnly)
	{
		CurrentRulesState.RuleSetMode = ECCB_CombatRuleSetMode::Competitive;
	}
	ApplyRulesStateToWorld();
	OnRep_RulesState();
}

bool ACCB_ProvingGroundsPlayerController::ServerSetRecoilCompensation_Validate(bool bEnable)
{
	(void)bEnable;
	return true;
}

void ACCB_ProvingGroundsPlayerController::ServerSetRecoilCompensation_Implementation(bool bEnable)
{
	if (!CanModifyLevelRules()) return;
	CurrentRulesState.bRecoilCompensation = bEnable;
	ApplyRulesStateToWorld();
	OnRep_RulesState();
}

bool ACCB_ProvingGroundsPlayerController::ServerSetZeroRecoil_Validate(bool bEnable)
{
	(void)bEnable;
	return true;
}

void ACCB_ProvingGroundsPlayerController::ServerSetZeroRecoil_Implementation(bool bEnable)
{
	if (!CanModifyLevelRules()) return;
	CurrentRulesState.bZeroRecoil = bEnable;
	ApplyRulesStateToWorld();
	OnRep_RulesState();
}

bool ACCB_ProvingGroundsPlayerController::ServerResetAllDummies_Validate()
{
	return true;
}

void ACCB_ProvingGroundsPlayerController::ServerResetAllDummies_Implementation()
{
	UWorld* World = GetWorld();
	if (!World || !CanModifyLevelRules()) return;

	for (TActorIterator<ACCB_CombatDummy> It(World); It; ++It)
	{
		if (*It) (*It)->ResetCombatTestDummy();
	}
}

bool ACCB_ProvingGroundsPlayerController::ServerSetDummyHealthPreset_Validate(float NewHealth, float NewShield)
{
	return FMath::IsFinite(NewHealth) && FMath::IsFinite(NewShield)
		&& NewHealth >= 0.0f && NewHealth <= 100000.0f
		&& NewShield >= 0.0f && NewShield <= 100000.0f;
}

void ACCB_ProvingGroundsPlayerController::ServerSetDummyHealthPreset_Implementation(float NewHealth, float NewShield)
{
	UWorld* World = GetWorld();
	if (!World || !CanModifyLevelRules()) return;

	CurrentRulesState.DummyHealth = NewHealth;
	CurrentRulesState.DummyShield = NewShield;

	FFloatProperty* MaxHealthProp = CastField<FFloatProperty>(ACCB_CombatDummy::StaticClass()->FindPropertyByName(TEXT("MaxHealth")));
	FFloatProperty* CurHealthProp = CastField<FFloatProperty>(ACCB_CombatDummy::StaticClass()->FindPropertyByName(TEXT("CurrentHealth")));

	for (TActorIterator<ACCB_CombatDummy> It(World); It; ++It)
	{
		ACCB_CombatDummy* Dummy = *It;
		if (!Dummy) continue;

		if (NewHealth <= 0.0f)
		{
			FCCB_DamagePacket KillPacket;
			KillPacket.Amount = 99999.0f;
			KillPacket.Instigator = GetPawn();
			Dummy->ReceiveDamage(KillPacket);
		}
		else
		{
			if (MaxHealthProp) MaxHealthProp->SetPropertyValue_InContainer(Dummy, NewHealth);
			if (CurHealthProp) CurHealthProp->SetPropertyValue_InContainer(Dummy, NewHealth);
			Dummy->ResetCombatTestDummy();
			if (ACCB_GASCombatDummy* GASDummy = Cast<ACCB_GASCombatDummy>(Dummy))
			{
				GASDummy->SetArmorValue(NewShield);
				GASDummy->OnRep_CurrentHealth();
			}
		}
	}

	BroadcastRulesStateToControllers();
	OnRep_RulesState();
}

bool ACCB_ProvingGroundsPlayerController::ServerExecuteNetFaultAction_Validate(ECCB_NetFaultAction Action)
{
	return static_cast<uint8>(Action) <= static_cast<uint8>(ECCB_NetFaultAction::ResetRejectionCounters);
}

void ACCB_ProvingGroundsPlayerController::ServerExecuteNetFaultAction_Implementation(ECCB_NetFaultAction Action)
{
	UWorld* World = GetWorld();
	if (!World || !HasAuthority()) return;

	ExecuteFaultAction(Action, GetPawn());
}

void ACCB_ProvingGroundsPlayerController::ExecuteFaultAction(ECCB_NetFaultAction Action, AActor* InstigatorPawn)
{
	if (!InstigatorPawn) return;
	if (AController* C = Cast<AController>(InstigatorPawn)) InstigatorPawn = C->GetPawn();
	if (!InstigatorPawn) return;
	UCCB_CombatComponent* CombatComp = InstigatorPawn->FindComponentByClass<UCCB_CombatComponent>();
	if (!CombatComp) return;

	const double CurrentServerTime = CombatComp->GetSynchronizedServerTimeSeconds();
	FVector EyeLocation = InstigatorPawn->GetActorLocation();
	FRotator EyeRotation = InstigatorPawn->GetActorRotation();
	InstigatorPawn->GetActorEyesViewPoint(EyeLocation, EyeRotation);

	FCCB_AttackRequest Request;
	Request.AttackTag = CCB_Tags::Attack_Hitscan_Primary;
	if (const UCCB_WeaponDefinition* WeaponDef = CombatComp->GetWeaponDefinition())
	{
		if (const UCCB_AttackDefinition* PrimaryAttack = WeaponDef->FindAttackForInputTag(CCB_Tags::Input_Primary))
		{
			Request.AttackTag = PrimaryAttack->AttackTag;
		}
	}
	Request.ClientSequence = 0; // 设为 0 豁免序列号校验，避免污染 LastAcceptedStartSequence 导致后续开火哑火
	Request.FireSessionId = 8888 + static_cast<uint32>(Action);
	Request.ShotIndexInSession = 0;
	Request.WeaponRevision = CombatComp->GetWeaponPublicState().Revision;
	Request.ClientWorldTimeSeconds = CurrentServerTime;
	Request.AimOrigin = EyeLocation;
	Request.AimDirection = EyeRotation.Vector();

	switch (Action)
	{
	case ECCB_NetFaultAction::InjectFutureTimestamp:
		Request.ClientWorldTimeSeconds = CurrentServerTime + 300.0;
		CombatComp->ServerStartAttack(CCB_Tags::Input_Primary, Request);
		break;

	case ECCB_NetFaultAction::InjectOriginOffsetCheat:
	{
		Request.ClientWorldTimeSeconds = CurrentServerTime + 0.25;
		Request.AimOrigin = EyeLocation + FVector(400.0, 0.0, 0.0);
		const float SavedTolerance = CombatComp->ValidationTolerances.FutureRequestToleranceSeconds;
		const FCCB_FireRateValidator SavedValidator = CombatComp->GetServerFireRateValidator();
		CombatComp->ValidationTolerances.FutureRequestToleranceSeconds = 0.5f;
		CombatComp->ServerStartAttack(CCB_Tags::Input_Primary, Request);
		CombatComp->ValidationTolerances.FutureRequestToleranceSeconds = SavedTolerance;
		CombatComp->GetServerFireRateValidator() = SavedValidator;
		break;
	}

	case ECCB_NetFaultAction::InjectSilentAimAngle:
	{
		Request.ClientWorldTimeSeconds = CurrentServerTime + 0.25;
		Request.AimDirection = (-EyeRotation.Vector()).GetSafeNormal();
		const float SavedTolerance = CombatComp->ValidationTolerances.FutureRequestToleranceSeconds;
		const FCCB_FireRateValidator SavedValidator = CombatComp->GetServerFireRateValidator();
		CombatComp->ValidationTolerances.FutureRequestToleranceSeconds = 0.5f;
		CombatComp->ServerStartAttack(CCB_Tags::Input_Primary, Request);
		CombatComp->ValidationTolerances.FutureRequestToleranceSeconds = SavedTolerance;
		CombatComp->GetServerFireRateValidator() = SavedValidator;
		break;
	}

	case ECCB_NetFaultAction::InjectSpeedHackBurst:
		CombatComp->ServerStartAttack(CCB_Tags::Input_Primary, Request);
		Request.ClientWorldTimeSeconds = CurrentServerTime + 0.001;
		CombatComp->ServerStartAttack(CCB_Tags::Input_Primary, Request);
		break;

	case ECCB_NetFaultAction::InjectStaleRevision:
	{
		Request.ClientWorldTimeSeconds = CurrentServerTime + 0.25;
		Request.WeaponRevision = 999;
		const float SavedTolerance = CombatComp->ValidationTolerances.FutureRequestToleranceSeconds;
		const FCCB_FireRateValidator SavedValidator = CombatComp->GetServerFireRateValidator();
		CombatComp->ValidationTolerances.FutureRequestToleranceSeconds = 0.5f;
		CombatComp->ServerStartAttack(CCB_Tags::Input_Primary, Request);
		CombatComp->ValidationTolerances.FutureRequestToleranceSeconds = SavedTolerance;
		CombatComp->GetServerFireRateValidator() = SavedValidator;
		break;
	}

	case ECCB_NetFaultAction::ResetRejectionCounters:
		CombatComp->ResetRejectionCounts();
		CombatComp->GetServerFireRateValidator().Reset();
		break;
	}
}

void ACCB_ProvingGroundsPlayerController::ApplyRulesStateToWorld()
{
	UWorld* World = GetWorld();
	if (!World || !HasAuthority()) return;

	// 0. 多人游戏权威同步：将当前控制器的规则状态同步给全场其他 PlayerController，确保复制到各自所有者客户端
	BroadcastRulesStateToControllers();

	// 1. 同步当前 World 隔离的规则开关（绝不跨 World/PIE 交叉污染）
	if (UCCB_ProvingGroundsLevelRulesSubsystem* LevelRulesSub = UCCB_ProvingGroundsLevelRulesSubsystem::Get(World))
	{
		LevelRulesSub->SetInfiniteAmmo(CurrentRulesState.bInfiniteAmmo);
		LevelRulesSub->SetTrajectoryDebug(CurrentRulesState.bTrajectoryDraw, CurrentRulesState.TrajectoryDuration);
	}

	// 2. 更新 UCCB_RulesetSubsystem 与全局活跃 CombatRuleSet (同时应用到 VsPlayer 与 VsAI，使靶场假人与玩家均遵循相同规则)
	UCCB_RulesetSubsystem* RulesetSub = UCCB_RulesetSubsystem::Get(World);
	UCCB_CombatRuleSet* ActiveRuleset = RulesetSub ? RulesetSub->GetActiveRuleset() : nullptr;
	if (ActiveRuleset)
	{
		switch (CurrentRulesState.RuleSetMode)
		{
		case ECCB_CombatRuleSetMode::Competitive:
			ActiveRuleset->bEnablePvP = true;
			ActiveRuleset->bAllowFriendlyFire = false;
			ActiveRuleset->VsPlayer.bFriendlyFire = false;
			ActiveRuleset->VsPlayer.DamageScale = 1.0f;
			ActiveRuleset->VsPlayer.HeadshotDamageScale = 1.5f;
			ActiveRuleset->VsPlayer.RecoilRandomnessScale = CurrentRulesState.bZeroRecoil ? 0.0f : 1.0f;
			ActiveRuleset->VsPlayer.AimAssistScale = 1.0f;
			ActiveRuleset->VsPlayer.FlinchScale = 1.0f;
			ActiveRuleset->VsPlayer.bHitStopEnabled = true;

			ActiveRuleset->VsAI.bFriendlyFire = false;
			ActiveRuleset->VsAI.DamageScale = 1.0f;
			ActiveRuleset->VsAI.HeadshotDamageScale = 1.5f;
			ActiveRuleset->VsAI.RecoilRandomnessScale = CurrentRulesState.bZeroRecoil ? 0.0f : 1.0f;
			ActiveRuleset->VsAI.AimAssistScale = 1.0f;
			ActiveRuleset->VsAI.FlinchScale = 1.0f;
			ActiveRuleset->VsAI.bHitStopEnabled = true;
			break;

		case ECCB_CombatRuleSetMode::Hardcore:
			ActiveRuleset->bEnablePvP = true;
			ActiveRuleset->bAllowFriendlyFire = true;
			ActiveRuleset->VsPlayer.bFriendlyFire = true;
			ActiveRuleset->VsPlayer.DamageScale = 2.0f;
			ActiveRuleset->VsPlayer.HeadshotDamageScale = 2.5f;
			ActiveRuleset->VsPlayer.RecoilRandomnessScale = CurrentRulesState.bZeroRecoil ? 0.0f : 1.8f;
			ActiveRuleset->VsPlayer.AimAssistScale = 0.5f;
			ActiveRuleset->VsPlayer.FlinchScale = 2.0f;
			ActiveRuleset->VsPlayer.bHitStopEnabled = true;

			ActiveRuleset->VsAI.bFriendlyFire = true;
			ActiveRuleset->VsAI.DamageScale = 2.0f;
			ActiveRuleset->VsAI.HeadshotDamageScale = 2.5f;
			ActiveRuleset->VsAI.RecoilRandomnessScale = CurrentRulesState.bZeroRecoil ? 0.0f : 1.8f;
			ActiveRuleset->VsAI.AimAssistScale = 0.5f;
			ActiveRuleset->VsAI.FlinchScale = 2.0f;
			ActiveRuleset->VsAI.bHitStopEnabled = true;
			break;

		case ECCB_CombatRuleSetMode::Arcade:
			ActiveRuleset->bEnablePvP = true;
			ActiveRuleset->bAllowFriendlyFire = false;
			ActiveRuleset->VsPlayer.bFriendlyFire = false;
			ActiveRuleset->VsPlayer.DamageScale = 1.0f;
			ActiveRuleset->VsPlayer.HeadshotDamageScale = 1.5f;
			ActiveRuleset->VsPlayer.RecoilRandomnessScale = CurrentRulesState.bZeroRecoil ? 0.0f : 0.15f;
			ActiveRuleset->VsPlayer.AimAssistScale = 1.5f;
			ActiveRuleset->VsPlayer.FlinchScale = 0.2f;
			ActiveRuleset->VsPlayer.bHitStopEnabled = false;

			ActiveRuleset->VsAI.bFriendlyFire = false;
			ActiveRuleset->VsAI.DamageScale = 1.0f;
			ActiveRuleset->VsAI.HeadshotDamageScale = 1.5f;
			ActiveRuleset->VsAI.RecoilRandomnessScale = CurrentRulesState.bZeroRecoil ? 0.0f : 0.15f;
			ActiveRuleset->VsAI.AimAssistScale = 1.5f;
			ActiveRuleset->VsAI.FlinchScale = 0.2f;
			ActiveRuleset->VsAI.bHitStopEnabled = false;
			break;

		case ECCB_CombatRuleSetMode::MeleeOnly:
			ActiveRuleset->bEnablePvP = true;
			ActiveRuleset->bAllowFriendlyFire = false;
			ActiveRuleset->VsPlayer.bFriendlyFire = false;
			ActiveRuleset->VsPlayer.DamageScale = 1.5f;
			ActiveRuleset->VsPlayer.HeadshotDamageScale = 2.0f;
			ActiveRuleset->VsPlayer.RecoilRandomnessScale = CurrentRulesState.bZeroRecoil ? 0.0f : 1.0f;
			ActiveRuleset->VsPlayer.AimAssistScale = 1.0f;
			ActiveRuleset->VsPlayer.FlinchScale = 1.8f;
			ActiveRuleset->VsPlayer.bHitStopEnabled = true;

			ActiveRuleset->VsAI.bFriendlyFire = false;
			ActiveRuleset->VsAI.DamageScale = 1.5f;
			ActiveRuleset->VsAI.HeadshotDamageScale = 2.0f;
			ActiveRuleset->VsAI.RecoilRandomnessScale = CurrentRulesState.bZeroRecoil ? 0.0f : 1.0f;
			ActiveRuleset->VsAI.AimAssistScale = 1.0f;
			ActiveRuleset->VsAI.FlinchScale = 1.8f;
			ActiveRuleset->VsAI.bHitStopEnabled = true;
			break;
		}

		if (CurrentRulesState.bZeroRecoil)
		{
			ActiveRuleset->VsPlayer.RecoilRandomnessScale = 0.0f;
			ActiveRuleset->VsAI.RecoilRandomnessScale = 0.0f;
		}
	}

	// 3. 计算网络故障模拟参数并同步至 NetDriver 与 CombatComponent
	float SimulatedLatencyMs = 0.0f;
	switch (CurrentRulesState.NetFaultMode)
	{
	case ECCB_NetFaultMode::Normal:
		SimulatedLatencyMs = 0.0f;
		break;
	case ECCB_NetFaultMode::HighLatency:
		SimulatedLatencyMs = 150.0f;
		break;
	case ECCB_NetFaultMode::PacketLoss:
		SimulatedLatencyMs = 0.0f;
		break;
	case ECCB_NetFaultMode::Jitter:
		SimulatedLatencyMs = 50.0f;
		break;
	case ECCB_NetFaultMode::OutOfOrder:
		SimulatedLatencyMs = 60.0f;
		break;
	}

	if (UNetDriver* Driver = World->GetNetDriver())
	{
		FPacketSimulationSettings Settings;
		switch (CurrentRulesState.NetFaultMode)
		{
		case ECCB_NetFaultMode::Normal:
			break;
		case ECCB_NetFaultMode::HighLatency:
			Settings.PktLag = 150;
			break;
		case ECCB_NetFaultMode::PacketLoss:
			Settings.PktLoss = 10;
			break;
		case ECCB_NetFaultMode::Jitter:
			Settings.PktLag = 50;
			Settings.PktLagVariance = 50;
			break;
		case ECCB_NetFaultMode::OutOfOrder:
			Settings.PktLag = 60;
			Settings.PktLagVariance = 30;
			Settings.PktOrder = 20;
			break;
		}
		Driver->SetPacketSimulationSettings(Settings);
	}

	// 4. 为场景内所有 Pawn 的 CombatComponent 同步规则引用、模拟 RTT 与后坐控制
	for (TActorIterator<APawn> It(World); It; ++It)
	{
		if (UCCB_CombatComponent* Comp = It->FindComponentByClass<UCCB_CombatComponent>())
		{
			if (ActiveRuleset) Comp->CombatRuleSet = ActiveRuleset;
			Comp->SetSimulatedRTT(SimulatedLatencyMs / 1000.0f);
			Comp->bCompensatePitchUserPull = CurrentRulesState.bRecoilCompensation;
			Comp->bCompensateYawUserPull = CurrentRulesState.bRecoilCompensation;
			if (CurrentRulesState.bZeroRecoil) Comp->ResetLocalRecoil();
		}
	}

	// 5. 武器自动适配切换 (全场所有角色双向无死锁切换，并同步 1 号主武器槽位)
	for (TActorIterator<ACCB_ProvingGroundsCharacter> CharIt(World); CharIt; ++CharIt)
	{
		ACCB_ProvingGroundsCharacter* Char = *CharIt;
		if (!Char) continue;
		UCCB_CombatComponent* Comp = Char->CombatComponent.Get();
		UCCB_WeaponDefinition* CurDef = Comp ? Comp->GetWeaponDefinition() : nullptr;
		const FName CurName = CurDef ? CurDef->GetFName() : NAME_None;

		const FName TargetRifleName = CurrentRulesState.bPhysicalBallistics ? FName("DA_CCB_BallisticRifle") : FName("DA_CCB_AssaultRifle");
		if (UCCB_WeaponDefinition* TargetRifle = FCCB_ProvingGroundsCatalog::FindWeaponByName(TargetRifleName))
		{
			if (Char->WeaponLoadout.IsValidIndex(0)) Char->WeaponLoadout[0] = TargetRifle;
		}

		if (CurrentRulesState.RuleSetMode == ECCB_CombatRuleSetMode::MeleeOnly)
		{
			if (CurName != FName("DA_CCB_FryingPan"))
			{
				if (UCCB_WeaponDefinition* Pan = FCCB_ProvingGroundsCatalog::FindWeaponByName(FName("DA_CCB_FryingPan")))
				{
					Char->EquipWeaponFromArmory(Pan, -1);
				}
			}
		}
		else if (CurName == FName("DA_CCB_FryingPan"))
		{
			if (UCCB_WeaponDefinition* Rifle = FCCB_ProvingGroundsCatalog::FindWeaponByName(TargetRifleName))
			{
				Char->EquipWeaponFromArmory(Rifle, 0);
			}
		}
		else if (CurrentRulesState.bPhysicalBallistics && CurName != FName("DA_CCB_BallisticRifle"))
		{
			if (UCCB_WeaponDefinition* BallisticRifle = FCCB_ProvingGroundsCatalog::FindWeaponByName(FName("DA_CCB_BallisticRifle")))
			{
				Char->EquipWeaponFromArmory(BallisticRifle, 0);
			}
		}
		else if (!CurrentRulesState.bPhysicalBallistics && CurName == FName("DA_CCB_BallisticRifle"))
		{
			if (UCCB_WeaponDefinition* AssaultRifle = FCCB_ProvingGroundsCatalog::FindWeaponByName(FName("DA_CCB_AssaultRifle")))
			{
				Char->EquipWeaponFromArmory(AssaultRifle, 0);
			}
		}
	}
}

void ACCB_ProvingGroundsPlayerController::OnRep_RulesState()
{
	FCCB_ProvingGroundsCatalog::EnsureInitialized();

	// 1. 同步当前 World 隔离的客户端规则状态
	if (UCCB_ProvingGroundsLevelRulesSubsystem* LevelRulesSub = UCCB_ProvingGroundsLevelRulesSubsystem::Get(this))
	{
		LevelRulesSub->SetInfiniteAmmo(CurrentRulesState.bInfiniteAmmo);
		LevelRulesSub->SetTrajectoryDebug(CurrentRulesState.bTrajectoryDraw, CurrentRulesState.TrajectoryDuration);
	}

	// 2. 本地 Pawn 后坐补偿与无后坐设置同步（武器切换由权威端 ApplyRulesStateToWorld 复制驱动，此处严禁反弹切枪 RPC）
	if (ACCB_ProvingGroundsCharacter* Char = Cast<ACCB_ProvingGroundsCharacter>(GetPawn()))
	{
		if (UCCB_CombatComponent* Comp = Char->CombatComponent.Get())
		{
			Comp->bCompensatePitchUserPull = CurrentRulesState.bRecoilCompensation;
			Comp->bCompensateYawUserPull = CurrentRulesState.bRecoilCompensation;
			if (CurrentRulesState.bZeroRecoil) Comp->ResetLocalRecoil();
		}
	}

	// 3. 刷新打开的 Slate UI
	if (CombatHubWidget.IsValid()) CombatHubWidget->RefreshUI();
}

