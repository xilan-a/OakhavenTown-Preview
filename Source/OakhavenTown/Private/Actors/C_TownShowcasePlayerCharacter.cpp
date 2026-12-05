// Copyright @Cooker Dev

#include "Actors/C_TownShowcasePlayerCharacter.h"

#include "AbilitySystemComponent.h"
#include "Actors/CB_EGATownNPCCharacter.h"
#include "Actors/C_SmartFurnitureActors.h"
#include "Components/CB_EGAPlayerSessionComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/CCB_CombatComponent.h"
#include "Components/EGA_AgentComponent.h"
#include "Components/EGA_SmartObjectAffordanceComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/Submodules/CGAS_AttributeSet.h"
#include "Components/Submodules/CGAS_CombatSet.h"
#include "Components/Submodules/CGAS_MetaSet.h"
#include "Components/Submodules/CGAS_ResourceSet.h"
#include "Components/Submodules/CGAS_VitalSet.h"
#include "Data/CCB_WeaponDefinition.h"
#include "DefaultMovementSet/InstantMovementEffects/BasicInstantMovementEffects.h"
#include "EmbodiedGameAgent/CB_EGACombatEscalationComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/C_TownShowcasePlayerController.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerStart.h"
#include "MovementSet/GASPMoverComponent.h"
#include "Net/UnrealNetwork.h"
#include "Perception/AIPerceptionStimuliSourceComponent.h"
#include "Perception/AISense_Hearing.h"
#include "Perception/AISense_Sight.h"
#include "Ports/CB_PlayerBridgeInterface.h"
#include "Subsystems/CB_EGATownDirectorWorldSubsystem.h"
#include "Subsystems/EGA_LiveTelemetryWorldSubsystem.h"
#include "TimerManager.h"
#include "Types/CCB_CollisionChannels.h"
#include "Types/CCB_Tags.h"
#include "Types/EGA_Tags.h"
#include "Types/TagTypes.h"

namespace OakhavenShowcasePlayerInternal
{
	static double ResolveSynchronizedWorldTimeSeconds(const UWorld* World)
	{
		if (!IsValid(World)) return 0.0;
		if (const AGameStateBase* GameState = World->GetGameState()) return GameState->GetServerWorldTimeSeconds();
		return World->GetTimeSeconds();
	}
}

void AC_TownShowcasePlayerCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AC_TownShowcasePlayerCharacter, PlayerIncapacitationState);
	DOREPLIFETIME(AC_TownShowcasePlayerCharacter, KnockedOutWakeUpWorldSeconds);
}

AC_TownShowcasePlayerCharacter::AC_TownShowcasePlayerCharacter(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PerceptionStimuliSource = CreateDefaultSubobject<UAIPerceptionStimuliSourceComponent>(TEXT("PerceptionStimuliSource"));

	const ECollisionChannel CombatTraceChannel = CCB_Collision::GetCombatTraceChannel();
	if (UCapsuleComponent* Capsule = GetCapsuleComponent()) Capsule->SetCollisionResponseToChannel(CombatTraceChannel, ECR_Block);
	if (USkeletalMeshComponent* DriverMesh = GetMesh()) DriverMesh->SetCollisionResponseToChannel(CombatTraceChannel, ECR_Block);
	if (USkeletalMeshComponent* VisualMesh = GetVisualSkeletalMesh()) VisualMesh->SetCollisionResponseToChannel(CombatTraceChannel, ECR_Block);
}

void AC_TownShowcasePlayerCharacter::BeginPlay()
{
	Super::BeginPlay();

	const ECollisionChannel CombatTraceChannel = CCB_Collision::GetCombatTraceChannel();
	if (UCapsuleComponent* Capsule = GetCapsuleComponent()) Capsule->SetCollisionResponseToChannel(CombatTraceChannel, ECR_Block);
	if (USkeletalMeshComponent* DriverMesh = GetMesh()) DriverMesh->SetCollisionResponseToChannel(CombatTraceChannel, ECR_Block);
	if (USkeletalMeshComponent* VisualMesh = GetVisualSkeletalMesh()) VisualMesh->SetCollisionResponseToChannel(CombatTraceChannel, ECR_Block);

	EnsureShowcaseCoreGASAttributeSets();

	if (IsValid(PerceptionStimuliSource))
	{
		PerceptionStimuliSource->RegisterForSense(UAISense_Sight::StaticClass());
		PerceptionStimuliSource->RegisterForSense(UAISense_Hearing::StaticClass());
		PerceptionStimuliSource->RegisterWithPerceptionSystem();
	}

	if (IsValid(CombatComponent))
	{
		bWasShowcaseWeaponDrawn = IsShowcaseWeaponDrawn();
		CombatComponent->OnWeaponChanged.AddUniqueDynamic(this, &AC_TownShowcasePlayerCharacter::HandleCombatWeaponChanged);
		// Note: Do NOT broadcast untargeted UAISense_Hearing Verb_NonLethalAttack/Verb_LethalAttack on every air swing,
		// as hearing events have no VictimId and pollute NPC sensory memories with UnknownTarget / CorpseViolent noise.
		// Actual hits on NPCs notify witnesses with exact VictimId & true instigator via CB_EGACombatEscalationComponent.
	}
}

void AC_TownShowcasePlayerCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(PlayerDownedRespawnTimerHandle);
	}
	ReleaseKnockedOutInputLock();
	ApplyKnockedOutCombatSuppression(false);
	UnbindVitalSetLifecycleDelegates();

	if (IsValid(CombatComponent))
	{
		CombatComponent->OnWeaponChanged.RemoveDynamic(this, &AC_TownShowcasePlayerCharacter::HandleCombatWeaponChanged);
	}

	Super::EndPlay(EndPlayReason);
}

void AC_TownShowcasePlayerCharacter::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);
	EnsureShowcaseCoreGASAttributeSets();
	if (IsPlayerKnockedOut()) ApplyKnockedOutPresentationAndInputLock(true);
}

void AC_TownShowcasePlayerCharacter::UnPossessed()
{
	ReleaseKnockedOutInputLock();
	Super::UnPossessed();
}

void AC_TownShowcasePlayerCharacter::SprintAction(bool bPressed)
{
	if (IsPlayerKnockedOut()) return;
	Super::SprintAction(bPressed);
}

void AC_TownShowcasePlayerCharacter::CrouchAction(bool bPressed)
{
	if (IsPlayerKnockedOut()) return;
	Super::CrouchAction(bPressed);
}

void AC_TownShowcasePlayerCharacter::JumpAction(bool bPressed)
{
	if (IsPlayerKnockedOut()) return;
	Super::JumpAction(bPressed);
}

void AC_TownShowcasePlayerCharacter::AimAction(bool bPressed)
{
	if (IsPlayerKnockedOut()) return;
	Super::AimAction(bPressed);
}

void AC_TownShowcasePlayerCharacter::EnsureShowcaseCoreGASAttributeSets()
{
	if (!HasAuthority()) return;
	UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	if (!IsValid(ASC)) return;

	AActor* OwnerActor = ASC->GetOwnerActor();
	if (!IsValid(OwnerActor)) OwnerActor = this;

	UCGAS_VitalSet* VitalSet = const_cast<UCGAS_VitalSet*>(ASC->GetSet<UCGAS_VitalSet>());
	if (!IsValid(VitalSet))
	{
		VitalSet = NewObject<UCGAS_VitalSet>(OwnerActor);
		if (IsValid(VitalSet))
		{
			ASC->AddSpawnedAttribute(VitalSet);
			VitalSet->InitMaxHealth(100.0f);
			VitalSet->InitHealth(100.0f);
		}
	}
	else if (VitalSet->GetMaxHealth() <= 0.0f)
	{
		VitalSet->InitMaxHealth(100.0f);
		VitalSet->InitHealth(100.0f);
	}

	if (!IsValid(ASC->GetSet<UCGAS_MetaSet>()))
	{
		if (UCGAS_MetaSet* MetaSet = NewObject<UCGAS_MetaSet>(OwnerActor); IsValid(MetaSet))
		{
			ASC->AddSpawnedAttribute(MetaSet);
		}
	}

	UCGAS_ResourceSet* ResourceSet = const_cast<UCGAS_ResourceSet*>(ASC->GetSet<UCGAS_ResourceSet>());
	if (!IsValid(ResourceSet))
	{
		ResourceSet = NewObject<UCGAS_ResourceSet>(OwnerActor);
		if (IsValid(ResourceSet))
		{
			ASC->AddSpawnedAttribute(ResourceSet);
			ResourceSet->InitMaxStamina(100.0f);
			ResourceSet->InitStamina(100.0f);
		}
	}
	else if (ResourceSet->GetMaxStamina() <= 0.0f)
	{
		ResourceSet->InitMaxStamina(100.0f);
		ResourceSet->InitStamina(100.0f);
	}

	UCGAS_CombatSet* CombatSet = const_cast<UCGAS_CombatSet*>(ASC->GetSet<UCGAS_CombatSet>());
	if (!IsValid(CombatSet))
	{
		CombatSet = NewObject<UCGAS_CombatSet>(OwnerActor);
		if (IsValid(CombatSet))
		{
			ASC->AddSpawnedAttribute(CombatSet);
			CombatSet->InitAttackPower(15.0f);
		}
	}
	else if (CombatSet->GetAttackPower() <= 0.0f)
	{
		CombatSet->InitAttackPower(15.0f);
	}

	if (IsValid(VitalSet))
	{
		BindVitalSetLifecycleDelegates(VitalSet);
		MirrorVitalHealthToLegacyAttributeSet(VitalSet->GetHealth(), VitalSet->GetMaxHealth());
	}

	OwnerActor->ForceNetUpdate();
}

void AC_TownShowcasePlayerCharacter::BindVitalSetLifecycleDelegates(UCGAS_VitalSet* VitalSet)
{
	if (!HasAuthority() || !IsValid(VitalSet)) return;
	if (BoundVitalSet.Get() == VitalSet && VitalOutOfHealthHandle.IsValid()) return;

	UnbindVitalSetLifecycleDelegates();
	BoundVitalSet = VitalSet;
	VitalHealthChangedHandle = VitalSet->OnHealthChanged.AddUObject(
		this, &AC_TownShowcasePlayerCharacter::HandleVitalHealthChanged);
	VitalOutOfHealthHandle = VitalSet->OnOutOfHealth.AddUObject(
		this, &AC_TownShowcasePlayerCharacter::HandlePlayerOutOfHealth);
}

void AC_TownShowcasePlayerCharacter::UnbindVitalSetLifecycleDelegates()
{
	if (UCGAS_VitalSet* VitalSet = BoundVitalSet.Get())
	{
		if (VitalHealthChangedHandle.IsValid()) VitalSet->OnHealthChanged.Remove(VitalHealthChangedHandle);
		if (VitalOutOfHealthHandle.IsValid()) VitalSet->OnOutOfHealth.Remove(VitalOutOfHealthHandle);
	}
	VitalHealthChangedHandle.Reset();
	VitalOutOfHealthHandle.Reset();
	BoundVitalSet.Reset();
}

void AC_TownShowcasePlayerCharacter::MirrorVitalHealthToLegacyAttributeSet(float CurrentHealth, float MaxHealth)
{
	if (!HasAuthority()) return;
	UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	if (!IsValid(ASC)) return;

	if (UCGAS_AttributeSet* LegacySet = const_cast<UCGAS_AttributeSet*>(ASC->GetSet<UCGAS_AttributeSet>()))
	{
		const float SafeMax = FMath::Max(1.0f, MaxHealth);
		const float SafeCur = FMath::Clamp(CurrentHealth, 0.0f, SafeMax);
		if (!FMath::IsNearlyEqual(LegacySet->GetMaxHealth(), SafeMax, 0.01f))
		{
			ASC->SetNumericAttributeBase(UCGAS_AttributeSet::GetMaxHealthAttribute(), SafeMax);
		}
		if (!FMath::IsNearlyEqual(LegacySet->GetHealth(), SafeCur, 0.01f))
		{
			ASC->SetNumericAttributeBase(UCGAS_AttributeSet::GetHealthAttribute(), SafeCur);
		}
	}
}

void AC_TownShowcasePlayerCharacter::HandleVitalHealthChanged(
	AActor* /*Instigator*/,
	AActor* /*Causer*/,
	const FGameplayEffectSpec* /*Spec*/,
	float /*Magnitude*/,
	float /*OldValue*/,
	float NewValue)
{
	if (!HasAuthority()) return;
	const UCGAS_VitalSet* VitalSet = BoundVitalSet.Get();
	const float MaxHP = IsValid(VitalSet) ? VitalSet->GetMaxHealth() : 100.0f;
	MirrorVitalHealthToLegacyAttributeSet(NewValue, MaxHP);
}

void AC_TownShowcasePlayerCharacter::HandlePlayerOutOfHealth(
	AActor* InstigatorActor,
	AActor* /*Causer*/,
	const FGameplayEffectSpec* /*Spec*/,
	float FatalMagnitude)
{
	EnterKnockedOutStateAuthoritative(InstigatorActor, FatalMagnitude);
}

void AC_TownShowcasePlayerCharacter::EnterKnockedOutStateAuthoritative(AActor* InstigatorActor, float FatalMagnitude)
{
	if (!HasAuthority() || IsPlayerKnockedOut()) return;

	PlayerIncapacitationState = EEGA_CombatIncapacitationState::KnockedOut;
	bIsShowcasePlayerDowned = true;
	UnconsciousLootRecords.Reset();
	PendingUnconsciousLossReport.Reset();

	UWorld* World = GetWorld();
	const float SafeDuration = FMath::Max(1.0f, KnockedOutDurationSeconds);
	KnockedOutWakeUpWorldSeconds = OakhavenShowcasePlayerInternal::ResolveSynchronizedWorldTimeSeconds(World) + static_cast<double>(SafeDuration);

	// Keep player alive at 1 HP in-place while incapacitated (KCD2-style KnockedOut parity, no instant teleport!).
	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponent())
	{
		if (UCGAS_VitalSet* VitalSet = const_cast<UCGAS_VitalSet*>(ASC->GetSet<UCGAS_VitalSet>()))
		{
			const float MaxHP = FMath::Max(100.0f, VitalSet->GetMaxHealth());
			ASC->SetNumericAttributeBase(UCGAS_VitalSet::GetHealthAttribute(), 1.0f);
			MirrorVitalHealthToLegacyAttributeSet(1.0f, MaxHP);
		}
	}

	ApplyKnockedOutPresentationAndInputLock(true);

	if (ICB_PlayerBridgeInterface* BridgePC = Cast<ICB_PlayerBridgeInterface>(GetController()))
	{
		BridgePC->ReceiveBridgeInfoMessage(
			FText::Format(
				NSLOCTEXT("OakhavenTown", "PlayerKnockedOutInPlaceToast", "你已重伤昏迷！将在 {0} 秒后原地苏醒（按 [Shift+R] 紧急脱离回小屋）"),
				FText::AsNumber(FMath::RoundToInt(SafeDuration))));
	}

	if (IsValid(World))
	{
		FName InstigatorId = NAME_None;
		if (IsValid(InstigatorActor))
		{
			if (const UEGA_AgentComponent* AgentComp = InstigatorActor->FindComponentByClass<UEGA_AgentComponent>())
			{
				InstigatorId = AgentComp->ResolveEffectiveNPCId();
			}
			else
			{
				InstigatorId = InstigatorActor->GetFName();
			}
		}

		if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(World))
		{
			TelemetrySub->EmitGameplayCombatEvent(
				FName(TEXT("Player")),
				TEXT("knocked_out"),
				InstigatorId,
				FatalMagnitude,
				1.0f,
				TEXT("PlayerKnockedOut_InPlace"));
		}

		OnPlayerKnockedOut.Broadcast(this, InstigatorActor);
		// Single authoritative funnel: pauses active combat swings while preserving guard fine/offense state,
		// broadcasts OnPlayerKnockedOutGlobal (Director), and notifies UEGA_HarnessWorldSubsystem once.
		UCB_EGACombatEscalationComponent::NotifyPlayerKnockedOutInWorld(World, this, InstigatorActor);

		World->GetTimerManager().ClearTimer(PlayerDownedRespawnTimerHandle);
		World->GetTimerManager().SetTimer(
			PlayerDownedRespawnTimerHandle,
			this,
			&AC_TownShowcasePlayerCharacter::ExecuteShowcasePlayerRespawn,
			SafeDuration,
			false);
	}

	ForceNetUpdate();
}

float AC_TownShowcasePlayerCharacter::GetKnockedOutRemainingSeconds() const
{
	if (!IsPlayerKnockedOut()) return 0.0f;
	const double NowSec = OakhavenShowcasePlayerInternal::ResolveSynchronizedWorldTimeSeconds(GetWorld());
	return FMath::Max(0.0f, static_cast<float>(KnockedOutWakeUpWorldSeconds - NowSec));
}

void AC_TownShowcasePlayerCharacter::RecordUnconsciousLootIncident(FName LooterNPCId, const FString& SummaryText)
{
	const FString CleanSummary = SummaryText.TrimStartAndEnd();
	if (CleanSummary.IsEmpty()) return;

	FCB_PlayerUnconsciousLootRecord Record;
	Record.LooterNPCId = LooterNPCId;
	Record.SummaryText = CleanSummary;
	Record.RecordedWorldSeconds = OakhavenShowcasePlayerInternal::ResolveSynchronizedWorldTimeSeconds(GetWorld());
	UnconsciousLootRecords.Add(Record);
	PendingUnconsciousLossReport.Add(CleanSummary);
}

void AC_TownShowcasePlayerCharacter::AdvanceKnockedOutTimerForTest(float DeltaSeconds)
{
	if (!HasAuthority() || !IsPlayerKnockedOut()) return;

	KnockedOutWakeUpWorldSeconds -= static_cast<double>(FMath::Max(0.0f, DeltaSeconds));
	const float Remaining = GetKnockedOutRemainingSeconds();
	if (Remaining <= KINDA_SMALL_NUMBER)
	{
		WakeUpFromKnockedOut(/*bEmergencyCottageTeleport=*/false);
		return;
	}

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(PlayerDownedRespawnTimerHandle);
		World->GetTimerManager().SetTimer(
			PlayerDownedRespawnTimerHandle,
			this,
			&AC_TownShowcasePlayerCharacter::ExecuteShowcasePlayerRespawn,
			Remaining,
			false);
	}
}

void AC_TownShowcasePlayerCharacter::Server_RequestEmergencyCottageWakeUp_Implementation()
{
	if (!HasAuthority() || !IsPlayerKnockedOut()) return;
	WakeUpFromKnockedOut(/*bEmergencyCottageTeleport=*/true);
}

void AC_TownShowcasePlayerCharacter::Client_ReceiveUnconsciousWakeUpReport_Implementation(
	const TArray<FString>& LossSummaries,
	bool bEmergencyCottageTeleport)
{
	if (AC_TownShowcasePlayerController* ShowcasePC = Cast<AC_TownShowcasePlayerController>(GetController()))
	{
		ShowcasePC->UpdateKnockedOutCountdownOverlay(false, 0.0f);
		if (UCB_EGAPlayerSessionComponent* SessionComp = ShowcasePC->GetEGASessionComponent())
		{
			SessionComp->ShowUnconsciousWakeUpLossToast(LossSummaries, bEmergencyCottageTeleport);
			return;
		}
	}

	if (ICB_PlayerBridgeInterface* BridgePC = Cast<ICB_PlayerBridgeInterface>(GetController()))
	{
		if (!LossSummaries.IsEmpty())
		{
			const FString Joined = FString::Join(LossSummaries, TEXT("；"));
			BridgePC->ReceiveBridgeInfoMessage(FText::FromString(FString::Printf(TEXT("昏迷苏醒！失物记录：%s"), *Joined)));
		}
		else
		{
			BridgePC->ReceiveBridgeInfoMessage(
				bEmergencyCottageTeleport
					? NSLOCTEXT("OakhavenTown", "PlayerEmergencyWakeToast", "你已紧急脱离并在小屋苏醒。")
					: NSLOCTEXT("OakhavenTown", "PlayerInPlaceWakeToast", "你在原地缓缓苏醒，恢复了部分生命值。"));
		}
	}
}

void AC_TownShowcasePlayerCharacter::OnRep_PlayerIncapacitationState()
{
	bIsShowcasePlayerDowned = IsPlayerKnockedOut();
	ApplyKnockedOutPresentationAndInputLock(IsPlayerKnockedOut());
}

void AC_TownShowcasePlayerCharacter::ReleaseKnockedOutInputLock()
{
	if (!bAppliedKnockedOutInputLock) return;

	APlayerController* TargetPC = KnockedOutLockedPC.IsValid()
		? KnockedOutLockedPC.Get()
		: Cast<APlayerController>(GetController());
	if (IsValid(TargetPC))
	{
		TargetPC->SetIgnoreMoveInput(false);
	}
	bAppliedKnockedOutInputLock = false;
	KnockedOutLockedPC.Reset();
}

void AC_TownShowcasePlayerCharacter::ApplyKnockedOutCombatSuppression(bool bSuppress)
{
	if (IsValid(CombatComponent))
	{
		if (bSuppress)
		{
			CombatComponent->AttackInputReleased(CCB_Tags::Input_Primary);
			CombatComponent->AttackInputReleased(CCB_Tags::Input_Heavy);
			if (HasAuthority())
			{
				CombatComponent->CloseAttackWindow();
				if (UCCB_WeaponDefinition* CurrentDef = CombatComponent->GetWeaponDefinition(); IsValid(CurrentDef))
				{
					StashedKnockedOutWeaponDef = CurrentDef;
					bSuppressWeaponChangedNoiseForKnockedOut = true;
					CombatComponent->SetWeaponDefinition(nullptr);
					bSuppressWeaponChangedNoiseForKnockedOut = false;
				}
			}
		}
		else if (HasAuthority())
		{
			if (StashedKnockedOutWeaponDef.IsValid() && !IsValid(CombatComponent->GetWeaponDefinition()))
			{
				bSuppressWeaponChangedNoiseForKnockedOut = true;
				CombatComponent->SetWeaponDefinition(StashedKnockedOutWeaponDef.Get());
				bSuppressWeaponChangedNoiseForKnockedOut = false;
			}
			StashedKnockedOutWeaponDef.Reset();
		}
	}

	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponent())
	{
		if (bSuppress && !bAppliedKnockedOutASCTag)
		{
			ASC->AddLooseGameplayTag(EGA_Tags::State_KnockedOut);
			bAppliedKnockedOutASCTag = true;
		}
		else if (!bSuppress && bAppliedKnockedOutASCTag)
		{
			ASC->RemoveLooseGameplayTag(EGA_Tags::State_KnockedOut);
			bAppliedKnockedOutASCTag = false;
		}
	}
	else if (!bSuppress)
	{
		bAppliedKnockedOutASCTag = false;
	}
}

void AC_TownShowcasePlayerCharacter::ApplyKnockedOutPresentationAndInputLock(bool bKnockedOut)
{
	ApplyKnockedOutCombatSuppression(bKnockedOut);

	if (bKnockedOut) MoveAction(FVector2D::ZeroVector);
	if (FGASPInputState* InputState = PlayerInputState.GetMutablePtr<FGASPInputState>())
	{
		InputState->DesiredStance = bKnockedOut ? StanceTags::Crouching : StanceTags::Standing;
		if (bKnockedOut) InputState->DesiredGait = GaitTags::Walk;
	}

	APlayerController* PC = Cast<APlayerController>(GetController());
	if (bKnockedOut)
	{
		// Strictly 1:1 refcount-balanced move input lock while keeping camera look LIVE so the downed player
		// can observe nearby NPCs looting/reacting!
		if (bAppliedKnockedOutInputLock && KnockedOutLockedPC.Get() != PC)
		{
			ReleaseKnockedOutInputLock();
		}
		if (!bAppliedKnockedOutInputLock && IsValid(PC))
		{
			PC->SetIgnoreMoveInput(true);
			bAppliedKnockedOutInputLock = true;
			KnockedOutLockedPC = PC;
		}
		if (IsValid(PC)) PC->SetIgnoreLookInput(false);
	}
	else
	{
		ReleaseKnockedOutInputLock();
	}

	if (AC_TownShowcasePlayerController* ShowcasePC = Cast<AC_TownShowcasePlayerController>(PC))
	{
		const float RemainingSec = bKnockedOut ? GetKnockedOutRemainingSeconds() : 0.0f;
		ShowcasePC->UpdateKnockedOutCountdownOverlay(bKnockedOut, RemainingSec);
		if (UCB_EGAPlayerSessionComponent* SessionComp = ShowcasePC->GetEGASessionComponent())
		{
			SessionComp->UpdateLocalKnockedOutHUD(bKnockedOut, RemainingSec);
		}
	}
}

void AC_TownShowcasePlayerCharacter::ExecuteShowcasePlayerRespawn()
{
	WakeUpFromKnockedOut(/*bEmergencyCottageTeleport=*/false);
}

void AC_TownShowcasePlayerCharacter::WakeUpFromKnockedOut(bool bEmergencyCottageTeleport)
{
	if (!HasAuthority()) return;
	if (!IsPlayerKnockedOut() && !bIsShowcasePlayerDowned) return;

	UWorld* World = GetWorld();
	if (!IsValid(World)) return;

	World->GetTimerManager().ClearTimer(PlayerDownedRespawnTimerHandle);

	const float ClampedWakeFrac = FMath::Clamp(WakeUpHealthFraction, 0.05f, 1.0f);
	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponent())
	{
		if (UCGAS_VitalSet* VitalSet = const_cast<UCGAS_VitalSet*>(ASC->GetSet<UCGAS_VitalSet>()))
		{
			const float MaxHP = FMath::Max(100.0f, VitalSet->GetMaxHealth());
			const float RestoredHP = FMath::Max(1.0f, MaxHP * ClampedWakeFrac);
			VitalSet->ResetOutOfHealthState();
			ASC->SetNumericAttributeBase(UCGAS_VitalSet::GetHealthAttribute(), RestoredHP);
			MirrorVitalHealthToLegacyAttributeSet(RestoredHP, MaxHP);
		}
		if (const UCGAS_ResourceSet* ResourceSet = ASC->GetSet<UCGAS_ResourceSet>())
		{
			const float MaxStam = FMath::Max(100.0f, ResourceSet->GetMaxStamina());
			const float RestoredStam = FMath::Max(35.0f, MaxStam * ClampedWakeFrac);
			ASC->SetNumericAttributeBase(UCGAS_ResourceSet::GetStaminaAttribute(), RestoredStam);
		}
		if (AActor* OwnerActor = ASC->GetOwnerActor(); IsValid(OwnerActor))
		{
			OwnerActor->ForceNetUpdate();
		}
	}

	// Anti-spawn-camp protection: clear all active NPC combat aggro locks against this waking player.
	UCB_EGACombatEscalationComponent::ClearAllNPCHostilityAgainstActor(World, this, FName(TEXT("PlayerWokeUpFromKO")));

	if (bEmergencyCottageTeleport)
	{
		TeleportToSafeCottageSpawn();
	}

	PlayerIncapacitationState = EEGA_CombatIncapacitationState::Active;
	bIsShowcasePlayerDowned = false;
	KnockedOutWakeUpWorldSeconds = 0.0;
	++ShowcaseRespawnCount;

	ApplyKnockedOutPresentationAndInputLock(false);
	Client_ReceiveUnconsciousWakeUpReport(PendingUnconsciousLossReport, bEmergencyCottageTeleport);
	OnPlayerWokeUp.Broadcast(this, bEmergencyCottageTeleport, PendingUnconsciousLossReport);

	if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(World))
	{
		const FVector WakeLoc = GetActorLocation();
		TelemetrySub->EmitEvent(
			TEXT("player_respawned"),
			FName(TEXT("Player")),
			FString::Printf(
				TEXT("WokeUp%s at (%.0f,%.0f,%.0f) Count=%d Losses=%d"),
				bEmergencyCottageTeleport ? TEXT("_EmergencyCottage") : TEXT("_InPlace"),
				WakeLoc.X, WakeLoc.Y, WakeLoc.Z,
				ShowcaseRespawnCount,
				PendingUnconsciousLossReport.Num()));
	}

	ForceNetUpdate();
}

void AC_TownShowcasePlayerCharacter::TeleportToSafeCottageSpawn()
{
	UWorld* World = GetWorld();
	if (!IsValid(World)) return;

	bool bFoundRespawnSpot = false;
	FVector RespawnLoc = GetActorLocation();
	FRotator RespawnRot = GetActorRotation();

	for (TActorIterator<AC_SmartBedActor> It(World); It; ++It)
	{
		AC_SmartBedActor* Bed = *It;
		if (!IsValid(Bed)) continue;
		const UEGA_SmartObjectAffordanceComponent* Affordance = Bed->FindComponentByClass<UEGA_SmartObjectAffordanceComponent>();
		if (Bed->Ownership == EC_SmartPropOwnership::Player
			|| Bed->GetName().Contains(TEXT("PlayerCottage"), ESearchCase::IgnoreCase)
			|| (IsValid(Affordance) && Affordance->ObjectId == TEXT("Bed_PlayerCottage")))
		{
			RespawnLoc = Bed->GetInteractionApproachLocation(this) + FVector(0.0f, 0.0f, 10.0f);
			RespawnRot = (Bed->GetActorLocation() - RespawnLoc).GetSafeNormal2D().Rotation();
			bFoundRespawnSpot = true;
			break;
		}
	}

	if (!bFoundRespawnSpot)
	{
		for (TActorIterator<APlayerStart> It(World); It; ++It)
		{
			if (!IsValid(*It)) continue;
			RespawnLoc = (*It)->GetActorLocation();
			RespawnRot = (*It)->GetActorRotation();
			bFoundRespawnSpot = true;
			if ((*It)->GetName().Contains(TEXT("MicroTownSquare"), ESearchCase::IgnoreCase)) break;
		}
	}

	if (bFoundRespawnSpot)
	{
		World->FindTeleportSpot(this, RespawnLoc, RespawnRot);
		if (UGASPMoverComponent* MoverComp = GetMoverComponent(); IsValid(MoverComp) && HasActorBegunPlay())
		{
			TSharedPtr<FTeleportEffect> TeleportEffect = MakeShared<FTeleportEffect>();
			TeleportEffect->TargetLocation = RespawnLoc;
			TeleportEffect->bUseActorRotation = false;
			TeleportEffect->TargetRotation = RespawnRot;
			MoverComp->QueueInstantMovementEffect(TeleportEffect);
		}
		else
		{
			SetActorLocationAndRotation(RespawnLoc, RespawnRot, false, nullptr, ETeleportType::TeleportPhysics);
		}
		if (APlayerController* PC = Cast<APlayerController>(GetController()))
		{
			PC->SetControlRotation(RespawnRot);
		}
	}
}

void AC_TownShowcasePlayerCharacter::GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const
{
	Super::GetOwnedGameplayTags(TagContainer);
	if (IsPlayerKnockedOut()) TagContainer.AddTag(EGA_Tags::State_KnockedOut);
	if (!IsShowcaseWeaponDrawn()) return;

	TagContainer.AddTag(EGA_Tags::State_WeaponDrawn);
	TagContainer.AddTag(EGA_Tags::Verb_DrawWeapon);
}

bool AC_TownShowcasePlayerCharacter::IsShowcaseWeaponDrawn() const
{
	if (!IsValid(CombatComponent)) return false;

	const UCCB_WeaponDefinition* WeaponDef = CombatComponent->GetWeaponDefinition();
	if (!IsValid(WeaponDef)) return false;
	if (!WeaponDef->WeaponTag.IsValid()) return false;
	if (WeaponDef->WeaponTag.MatchesTag(CCB_Tags::Weapon_Unarmed)) return false;
	if (WeaponDef->WeaponTag.MatchesTag(CCB_Tags::Weapon_Torch)) return false;
	if (WeaponDef->GetName().Contains(TEXT("Unarmed"), ESearchCase::IgnoreCase)) return false;

	return true;
}

bool AC_TownShowcasePlayerCharacter::IsShowcaseCrouching() const
{
	if (GetStanceMode() == StanceTags::Crouching) return true;
	if (const UGASPMoverComponent* MoverComp = GetMoverComponent()) return MoverComp->IsCrouching();
	return false;
}

void AC_TownShowcasePlayerCharacter::HandleCombatWeaponChanged(UCCB_WeaponDefinition* NewWeaponDefinition)
{
	if (!HasAuthority() || bSuppressWeaponChangedNoiseForKnockedOut || IsPlayerKnockedOut()) return;

	const bool bNowWeaponDrawn = IsValid(NewWeaponDefinition) && IsShowcaseWeaponDrawn();
	const bool bTransitionedToArmed = bNowWeaponDrawn && !bWasShowcaseWeaponDrawn;
	bWasShowcaseWeaponDrawn = bNowWeaponDrawn;

	if (!bTransitionedToArmed) return;
	NotifyWeaponDrawnStimulusToEGA();
}

void AC_TownShowcasePlayerCharacter::NotifyWeaponDrawnStimulusToEGA()
{
	if (!HasAuthority() || !IsShowcaseWeaponDrawn()) return;

	if (UWorld* World = GetWorld())
	{
		UAISense_Hearing::ReportNoiseEvent(
			World,
			GetActorLocation(),
			1.0f,
			this,
			1800.0f,
			EGA_Tags::Verb_DrawWeapon.GetTag().GetTagName());
	}
}
