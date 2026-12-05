// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "AlphaBlend.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/PoseSnapshot.h"
#include "GameFramework/Character.h"
#include "Actors/C_PlayerCharacter.h"
#include "EmbodiedGameAgent/CB_EGAPlayerIncapacitationPort.h"
#include "Types/EGA_CoreTypes.h"
#include "C_TownShowcasePlayerCharacter.generated.h"

class AC_TownShowcasePlayerCharacter;
class UAIPerceptionStimuliSourceComponent;
class UCCB_WeaponDefinition;
class UCGAS_VitalSet;
struct FGameplayEffectSpec;

/** Single authoritative loot/confiscation record captured while the player is `KnockedOut` in-place. */
USTRUCT(BlueprintType)
struct OAKHAVENTOWN_API FCB_PlayerUnconsciousLootRecord
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Combat")
	FName LooterNPCId = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Combat")
	FString SummaryText;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Combat")
	double RecordedWorldSeconds = 0.0;
};

DECLARE_MULTICAST_DELEGATE_TwoParams(
	FCB_OnShowcasePlayerKnockedOut,
	AC_TownShowcasePlayerCharacter* /*PlayerChar*/,
	AActor* /*InstigatorActor*/);

DECLARE_MULTICAST_DELEGATE_ThreeParams(
	FCB_OnShowcasePlayerWokeUp,
	AC_TownShowcasePlayerCharacter* /*PlayerChar*/,
	bool /*bEmergencyCottageTeleport*/,
	const TArray<FString>& /*LossReport*/);

/**
 * 橡木港综合展示关卡专用玩家角色。
 * 直接继承 AC_PlayerCharacter 统一挂载的 UEFN 表现层、CoreCombat 战斗管线、装备桥接、
 * GAS 消耗品处理器与农耕动画桥接，并补充 AI 视觉/听觉感知刺激源（让 EGA 居民真实看见玩家），
 * 通过 IGameplayTagAssetInterface 实时暴露 EGA.State.WeaponDrawn / EGA.Verb.DrawWeapon / EGA.State.KnockedOut，
 * 并实作 ICB_EGAPlayerIncapacitationPort 以实现玩家↔NPC 原地昏迷与双向搜身/追责平权（EGA v4 Charter #10）。
 */
UCLASS(Blueprintable)
class OAKHAVENTOWN_API AC_TownShowcasePlayerCharacter
	: public AC_PlayerCharacter
	, public ICB_EGAPlayerIncapacitationPort
{
	GENERATED_BODY()

public:
	AC_TownShowcasePlayerCharacter(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void PossessedBy(AController* NewController) override;
	virtual void UnPossessed() override;
	virtual void SprintAction(bool bPressed) override;
	virtual void CrouchAction(bool bPressed) override;
	virtual void JumpAction(bool bPressed) override;
	virtual void AimAction(bool bPressed) override;

	// ~Begin IGameplayTagAssetInterface
	virtual void GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const override;
	// ~End IGameplayTagAssetInterface

	// ~Begin ICB_EGAPlayerIncapacitationPort
	virtual EEGA_CombatIncapacitationState GetPlayerIncapacitationState() const override { return PlayerIncapacitationState; }
	virtual bool IsPlayerKnockedOut() const override { return PlayerIncapacitationState == EEGA_CombatIncapacitationState::KnockedOut; }
	virtual float GetKnockedOutRemainingSeconds() const override;
	virtual void RecordUnconsciousLootIncident(FName LooterNPCId, const FString& SummaryText) override;
	virtual TArray<FString> GetPendingUnconsciousLossReport() const override { return PendingUnconsciousLossReport; }
	virtual void WakeUpFromKnockedOut(bool bEmergencyCottageTeleport = false) override;
	// ~End ICB_EGAPlayerIncapacitationPort

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Combat")
	bool IsShowcaseWeaponDrawn() const;

	/** Returns true when the player is physically crouched under GASP Mover or standard ACharacter stance. */
	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Stealth")
	bool IsShowcaseCrouching() const;

	/** Returns true while the showcase player is downed (`KnockedOut`) and awaiting in-place recovery or emergency wake. */
	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Combat")
	bool IsShowcasePlayerDowned() const { return bIsShowcasePlayerDowned || IsPlayerKnockedOut(); }

	/** Returns how many times the showcase player has been downed and safely recovered/respawned in this session. */
	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Combat")
	int32 GetShowcaseRespawnCount() const { return ShowcaseRespawnCount; }

	/** Server-authoritative entry into in-place `KnockedOut` state (called by `HandlePlayerOutOfHealth` or deterministic tests). */
	UFUNCTION(BlueprintAuthorityOnly, BlueprintCallable, Category = "OakhavenTown|Combat")
	void EnterKnockedOutStateAuthoritative(AActor* InstigatorActor, float FatalMagnitude = 0.0f);

	/** Deterministic test helper: advances remaining knocked-out recovery countdown and wakes immediately when elapsed. */
	UFUNCTION(BlueprintAuthorityOnly, BlueprintCallable, Category = "OakhavenTown|Combat")
	void AdvanceKnockedOutTimerForTest(float DeltaSeconds);

	/** Owning client requests `Shift+R` anti-stuck emergency wake-up back at safe cottage spawn. */
	UFUNCTION(Server, Reliable, BlueprintCallable, Category = "OakhavenTown|Combat")
	void Server_RequestEmergencyCottageWakeUp();

	/** Authoritative server delivers wake-up loss/looter retaliation report to owning client HUD/dialogue session. */
	UFUNCTION(Client, Reliable)
	void Client_ReceiveUnconsciousWakeUpReport(const TArray<FString>& LossSummaries, bool bEmergencyCottageTeleport);

	/** Structured unconscious loot records from the latest/current knocked-out episode (for retaliation/UI/tests). */
	UFUNCTION(BlueprintPure, Category = "OakhavenTown|Combat")
	const TArray<FCB_PlayerUnconsciousLootRecord>& GetUnconsciousLootRecords() const { return UnconsciousLootRecords; }

	/** Clears pending unconscious loss report strings once consumed by wake-up UI. */
	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|Combat")
	void ClearPendingUnconsciousLossReport() { PendingUnconsciousLossReport.Reset(); }

	/** Real seconds the player stays in-place `KnockedOut` before automatic ~35% HP wake-up (default 16s). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "OakhavenTown|Combat", meta = (ClampMin = "1.0"))
	float KnockedOutDurationSeconds = 16.0f;

	/** Fraction of MaxHealth restored upon in-place wake-up from `KnockedOut` (default 35%). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "OakhavenTown|Combat", meta = (ClampMin = "0.05", ClampMax = "1.0"))
	float WakeUpHealthFraction = 0.35f;

	FCB_OnShowcasePlayerKnockedOut OnPlayerKnockedOut;
	FCB_OnShowcasePlayerWokeUp OnPlayerWokeUp;

protected:
	UFUNCTION()
	void HandleCombatWeaponChanged(UCCB_WeaponDefinition* NewWeaponDefinition);

	UFUNCTION()
	void OnRep_PlayerIncapacitationState();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Components")
	TObjectPtr<UAIPerceptionStimuliSourceComponent> PerceptionStimuliSource = nullptr;

	UPROPERTY(ReplicatedUsing = OnRep_PlayerIncapacitationState, VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Combat")
	EEGA_CombatIncapacitationState PlayerIncapacitationState = EEGA_CombatIncapacitationState::Active;

	UPROPERTY(Replicated, VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|Combat")
	double KnockedOutWakeUpWorldSeconds = 0.0;

private:
	void EnsureShowcaseCoreGASAttributeSets();
	void BindVitalSetLifecycleDelegates(UCGAS_VitalSet* VitalSet);
	void UnbindVitalSetLifecycleDelegates();
	void HandleVitalHealthChanged(
		AActor* Instigator,
		AActor* Causer,
		const FGameplayEffectSpec* Spec,
		float Magnitude,
		float OldValue,
		float NewValue);
	void HandlePlayerOutOfHealth(
		AActor* Instigator,
		AActor* Causer,
		const FGameplayEffectSpec* Spec,
		float FatalMagnitude);
	void ExecuteShowcasePlayerRespawn();
	void ApplyKnockedOutPresentationAndInputLock(bool bKnockedOut);
	void ApplyKnockedOutCombatSuppression(bool bSuppress);
	void ReleaseKnockedOutInputLock();
	void TeleportToSafeCottageSpawn();
	void MirrorVitalHealthToLegacyAttributeSet(float CurrentHealth, float MaxHealth);
	void NotifyWeaponDrawnStimulusToEGA();

	TWeakObjectPtr<UCGAS_VitalSet> BoundVitalSet;
	TWeakObjectPtr<APlayerController> KnockedOutLockedPC;
	TWeakObjectPtr<UCCB_WeaponDefinition> StashedKnockedOutWeaponDef;
	FDelegateHandle VitalHealthChangedHandle;
	FDelegateHandle VitalOutOfHealthHandle;
	FTimerHandle PlayerDownedRespawnTimerHandle;
	TArray<FCB_PlayerUnconsciousLootRecord> UnconsciousLootRecords;
	TArray<FString> PendingUnconsciousLossReport;
	bool bWasShowcaseWeaponDrawn = false;
	bool bIsShowcasePlayerDowned = false;
	bool bAppliedKnockedOutInputLock = false;
	bool bAppliedKnockedOutASCTag = false;
	bool bSuppressWeaponChangedNoiseForKnockedOut = false;
	int32 ShowcaseRespawnCount = 0;
};
