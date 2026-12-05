#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Types/CCB_CombatTypes.h"
#include "Data/CCB_WeaponDefinition.h"
#include "Types/CCB_WeaponRuntimeState.h"
#include "Data/CCB_AttachmentDefinition.h"
#include "Solvers/CCB_AttachmentRules.h"
#include "Engine/NetSerialization.h"
#include "GameplayTagContainer.h"
#include "Camera/CCB_ViewKick.h"
#include "Components/Submodules/CCB_AimStance.h"
#include "Components/Submodules/CCB_ActionStateMachine.h"
#include "Types/CCB_ActionTypes.h"
#include "Components/Submodules/CCB_FireController.h"
#include "Components/Submodules/CCB_MeleeWindowExecutor.h"
#include "Components/Submodules/CCB_PredictionLedger.h"
#include "Types/CCB_MeleeComboTypes.h"
#include "CCB_CombatComponent.generated.h"

class UCCB_AttackDefinition;
class UCCB_CombatRuleSet;
class UCCB_HitscanTargetingModule;
class UCCB_WeaponDefinition;
class UCCB_GuardProfile;
class USkeletalMeshComponent;

/**
 * Resolves the actor's visual skeletal mesh for combat animations and montages.
 * Searches for a USkeletalMeshComponent tagged "CookerVisualMesh" first before
 * falling back to ACharacter::GetMesh() or FindComponentByClass<USkeletalMeshComponent>().
 */
CORECOMBAT_API USkeletalMeshComponent* CCB_ResolveVisualSkeletalMesh(const AActor* Actor);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(
	FCCB_AttackResolvedSignature, const FCCB_AttackResult&, Result);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(
	FCCB_WeaponChangedSignature, UCCB_WeaponDefinition*, WeaponDefinition);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(
	FCCB_WeaponActionStateChangedSignature, ECCB_WeaponActionState, NewState);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(
	FCCB_AttachmentsChangedSignature, FGameplayTag, SlotTag, FPrimaryAssetId, AttachmentId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FCCB_DryFireTriggeredSignature);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(
	FCCB_FireModeSwitchedSignature, FGameplayTag, NewFireModeTag);
DECLARE_MULTICAST_DELEGATE_ThreeParams(
	FCCB_CosmeticShotFiredNativeSignature, const FCCB_AttackContext&, const FCCB_AttackResult&, bool /*bIsLocalPredicted*/);


/** Compact debug hitscan trajectory segment for batched shotgun multicast replication. */
USTRUCT()
struct FCCB_DebugTrajectorySegment
{
	GENERATED_BODY()

	UPROPERTY()
	FVector_NetQuantize TraceStart = FVector::ZeroVector;

	UPROPERTY()
	FVector_NetQuantize TraceEnd = FVector::ZeroVector;

	UPROPERTY()
	bool bBlockingHit = false;
};

/**
 * Server-authoritative, data-driven combat pipeline.
 *
 * The owning client only submits an input tag, synchronized timestamp and aim sample.
 * Equipped weapon state is authored independently on the server by the host project.
 */
UCLASS(ClassGroup=(CoreCombat), meta=(BlueprintSpawnableComponent))
class CORECOMBAT_API UCCB_CombatComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UCCB_CombatComponent();

	/** Sets local presentation state on clients and authoritative replicated state on the server. */
	UFUNCTION(BlueprintCallable, Category="CoreCombat|Equipment")
	void SetWeaponDefinition(UCCB_WeaponDefinition* NewWeaponDefinition);

	UFUNCTION(BlueprintPure, Category="CoreCombat|Equipment")
	UCCB_WeaponDefinition* GetWeaponDefinition() const;

	/** Requests switching to a new fire mode (validates archetype support and synchronizes). */
	UFUNCTION(BlueprintCallable, Category="CoreCombat|FireMode")
	bool RequestSwitchFireMode(FGameplayTag NewFireModeTag);

	/** Returns active fire mode tag on this weapon. */
	UFUNCTION(BlueprintPure, Category="CoreCombat|FireMode")
	FGameplayTag GetCurrentFireModeTag() const;

	/** Returns effective configuration for the current fire mode. */
	UFUNCTION(BlueprintPure, Category="CoreCombat|FireMode")
	FCCB_FireModeConfig GetCurrentFireModeConfig() const;

	/** Normalized charge progress [0.0, 1.0] for charge weapons. */
	UFUNCTION(BlueprintPure, Category="CoreCombat|FireMode")
	float GetChargeProgress() const;

	/** Normalized spin-up progress [0.0, 1.0] for spin-up weapons. */
	UFUNCTION(BlueprintPure, Category="CoreCombat|FireMode")
	float GetSpinUpProgress() const;

	/** Number of burst rounds fired so far in the active burst cycle. */
	UFUNCTION(BlueprintPure, Category="CoreCombat|FireMode")
	int32 GetBurstShotsFiredInRound() const;

	/** Accessor for the pure fire mode state machine. */
	FCCB_FireModeStateMachine& GetFireModeStateMachine() { return FireControllerSubmodule.GetStateMachine(); }
	const FCCB_FireModeStateMachine& GetFireModeStateMachine() const { return FireControllerSubmodule.GetStateMachine(); }

	/** Updates owning-client presentation immediately and validates the state on the server. */
	UFUNCTION(BlueprintCallable, Category="CoreCombat|Aim")
	void SetAiming(bool bNewAiming);

	UFUNCTION(BlueprintPure, Category="CoreCombat|Aim")
	bool IsAiming() const;

	/** Continuous local ADS transition used by camera and crosshair presentation. */
	UFUNCTION(BlueprintPure, Category="CoreCombat|Aim")
	float GetAimAlpha() const;

	UFUNCTION(BlueprintPure, Category="CoreCombat|Accuracy")
	float GetCurrentAccuracyBloomDegrees() const;

	UFUNCTION(BlueprintPure, Category="CoreCombat|Accuracy")
	float GetCurrentSpreadHalfAngleDegrees() const;

	/** Resolves the actor's visual skeletal mesh (prefers CookerVisualMesh tag before GetMesh fallback). */
	UFUNCTION(BlueprintPure, Category="CoreCombat|Presentation")
	static USkeletalMeshComponent* ResolveVisualSkeletalMesh(const AActor* Actor);

	UFUNCTION(BlueprintPure, Category="CoreCombat|Weapon")
	ECCB_WeaponActionState GetWeaponActionState() const
	{
		// 换弹本地预测：owning client 在服务器确认到达前的 RTT 窗口内
		// 用预测状态覆盖复制值，保证本地输入门控与表现即时生效。
		return bHasLocalPredictedAction ? LocalPredictedActionState : WeaponActionState;
	}

	/** Current fine-grained reload presentation stage for animation & foley consumers. */
	UFUNCTION(BlueprintPure, Category="CoreCombat|Weapon")
	ECCB_ReloadPresentationType GetActiveReloadPresentationType() const { return ActiveReloadPresentationType; }

	/** Current melee combo runtime state (node id, elapsed time, input buffer, durability). */
	UFUNCTION(BlueprintPure, Category="CoreCombat|Melee")
	const FCCB_MeleeComboRuntimeState& GetMeleeComboRuntimeState() const { return ComboRuntimeState; }

	/** Resets active melee combo swing & input buffer state cleanly. */
	UFUNCTION(BlueprintCallable, Category="CoreCombat|Melee")
	void ResetMeleeComboState();

	/** Starts an authoritative reload using the equipped weapon handling profile. Owning clients predict the entry locally. */
	UFUNCTION(BlueprintCallable, Category="CoreCombat|Weapon")
	void RequestReload();

	/** Optional host-project bridge. The server also discovers providers on the owning Controller. */
	UFUNCTION(BlueprintCallable, Category="CoreCombat|Resources")
	void SetResourceProviderObject(UObject* NewResourceProviderObject);

	UFUNCTION(BlueprintPure, Category="CoreCombat|Rules")
	UCCB_CombatRuleSet* GetCombatRuleSet() const { return CombatRuleSet; }

	/** Called from local Enhanced Input. */
	UFUNCTION(BlueprintCallable, Category="CoreCombat|Input")
	void AttackInputPressed(FGameplayTag InputTag, FVector AimOrigin, FVector AimDirection);

	UFUNCTION(BlueprintCallable, Category="CoreCombat|Input")
	void AttackInputReleased(FGameplayTag InputTag);

	/** 检查当前是否有攻击输入正在按住 */
	UFUNCTION(BlueprintPure, Category="CoreCombat|Input")
	bool IsInputHeld() const { return LocalHeldInputTag.IsValid(); }

	/** 获取当前正在按住的输入 Tag */
	UFUNCTION(BlueprintPure, Category="CoreCombat|Input")
	FGameplayTag GetLocalHeldInputTag() const { return LocalHeldInputTag; }

	/** AnimNotifyState entry points; only the authority executes targeting/effects. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="CoreCombat|Attack Window")
	void SetActiveAttackWindowIndex(int32 InWindowIndex);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="CoreCombat|Attack Window")
	void OpenAttackWindow();

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="CoreCombat|Attack Window")
	void TickAttackWindow();

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="CoreCombat|Attack Window")
	void CloseAttackWindow();

	/** Used by server-authoritative projectiles to resolve their eventual impact. */
	bool ResolveDeferredHits(const FCCB_AttackContext& Context,
		const TArray<FCCB_ValidatedHit>& Hits, FCCB_AttackResult& OutResult,
		const FHitResult* PrimaryImpact = nullptr);

	/**
	 * Called on the owning client when the authoritative projectile for a locally
	 * predicted throw replicates in; destroys the matching cosmetic double.
	 */
	void NotifyPredictedProjectileReconciled(uint32 ClientSequence);

	/** Advances an absolute cadence deadline without emitting missed catch-up shots. */
	static double AdvanceCadenceDeadline(double PreviousDeadline,
		double IntervalSeconds, double CurrentTimeSeconds);

	/** Local-only camera response used by recoil presentation modules. */
	void ApplyLocalViewRecoil(float PitchUpDegrees, float YawDegrees,
		bool bRecoverViewRotation, float RecoveryDelaySeconds,
		float RecoverySpeedDegreesPerSecond, float KickApplicationSpeed,
		float RecoveryPercentage = 1.0f);

	/** Accumulates and deducts user pull-down (counter-recoil / 压枪) angular displacement from remaining view recovery. */
	UFUNCTION(BlueprintCallable, Category="CoreCombat|Recoil")
	void AccumulateUserCounterRecoil(float UserPitchDeltaDegrees, float UserYawDeltaDegrees);

	UFUNCTION(BlueprintPure, Category="CoreCombat|Recoil")
	float GetLocalRecoilPitchRemaining() const { return ViewKickSubmodule.GetLocalRecoilPitchRemaining(); }

	UFUNCTION(BlueprintPure, Category="CoreCombat|Recoil")
	float GetLocalRecoilYawRemaining() const { return ViewKickSubmodule.GetLocalRecoilYawRemaining(); }

	UFUNCTION(BlueprintCallable, Category="CoreCombat|Recoil")
	void SetUserRecoilCompensation(bool bInCompensatePitch, bool bInCompensateYaw)
	{
		bCompensatePitchUserPull = bInCompensatePitch;
		bCompensateYawUserPull = bInCompensateYaw;
		ViewKickSubmodule.SetUserRecoilCompensation(bInCompensatePitch, bInCompensateYaw);
	}

	UFUNCTION(BlueprintCallable, Category="CoreCombat|Recoil")
	void ResetLocalRecoil();

	/** Applies a transient physics-based spring kick to the weapon model in local space (Gun Kick). */
	UFUNCTION(BlueprintCallable, Category="CoreCombat|GunKick")
	void ApplyLocalGunKick(float StrengthMultiplier = 1.0f, float HorizontalBias = 0.0f);

	/** Retrieves current first-person weapon model kick transform offset for AnimBP or weapon mesh. */
	UFUNCTION(BlueprintPure, Category="CoreCombat|GunKick")
	void GetGunKickTransform(FVector& OutTranslation, FRotator& OutRotation) const;

	UFUNCTION(BlueprintPure, Category="CoreCombat|Sprint")
	bool IsOwnerSprinting() const;

	UFUNCTION(BlueprintCallable, Category="CoreCombat|Sprint")
	void SetOwnerSprinting(bool bNewSprinting);

	/** Returns remaining sprint-to-fire delay required before firing. 0 means ready. */
	UFUNCTION(BlueprintPure, Category="CoreCombat|Sprint")
	float GetRemainingSprintToFireDelaySeconds() const;

	UFUNCTION(BlueprintPure, Category="CoreCombat|Time")
	double GetSynchronizedServerTimeSeconds() const;

	UFUNCTION(BlueprintPure, Category="CoreCombat|ClockSync")
	double GetSmoothedClockSyncRTT() const;

	UFUNCTION(BlueprintPure, Category="CoreCombat|ClockSync")
	double GetClockSyncUncertainty() const;

	UFUNCTION(BlueprintPure, Category="CoreCombat|Networking")
	float GetAuthoritativeRTT() const;

	void SetSimulatedRTT(float InRTT) { SimulatedRTT = InRTT; }

	/** Returns cached resolved weapon handling configuration by const reference. */
	const FCCB_WeaponHandlingConfiguration& GetResolvedHandlingConfiguration() const;

	/** Invalidates the resolved handling cache, forcing recalculation on next access. */
	UFUNCTION(BlueprintCallable, Category="CoreCombat|Weapon|Handling")
	void InvalidateResolvedHandling();

	/** Debug/Test: Returns number of times handling configuration was resolved from scratch. */
	UFUNCTION(BlueprintPure, Category="CoreCombat|Weapon|Handling")
	int32 GetHandlingResolutionCounter() const { return HandlingResolutionCounter; }

	/** Resolves the underlying resource provider object (bound component or owning actor). */
	UObject* ResolveResourceProviderObject() const;

	/** Returns available ammunition for firing, checking local resource provider or prediction ledger. */
	UFUNCTION(BlueprintPure, Category="CoreCombat|Ammo")
	int32 GetPredictedAvailableAmmo() const;

	const FCCB_ClockSync& GetClockSync() const { return ClockSync; }
	FCCB_ClockSync& GetClockSync() { return ClockSync; }

	FCCB_ViewKick& GetViewKickSubmodule() { return ViewKickSubmodule; }
	const FCCB_ViewKick& GetViewKickSubmodule() const { return ViewKickSubmodule; }

	FCCB_AimStance& GetAimStanceSubmodule() { return AimStanceSubmodule; }
	const FCCB_AimStance& GetAimStanceSubmodule() const { return AimStanceSubmodule; }

	FCCB_ActionStateMachine& GetActionStateMachine() { return ActionStateMachine; }
	const FCCB_ActionStateMachine& GetActionStateMachine() const { return ActionStateMachine; }

	FCCB_FireController& GetFireControllerSubmodule() { return FireControllerSubmodule; }
	const FCCB_FireController& GetFireControllerSubmodule() const { return FireControllerSubmodule; }

	FCCB_PredictionLedger& GetPredictionLedgerSubmodule() { return PredictionLedgerSubmodule; }
	const FCCB_PredictionLedger& GetPredictionLedgerSubmodule() const { return PredictionLedgerSubmodule; }

	/** Synchronize authoritative baseline ammunition into the prediction ledger. */
	void UpdateAuthoritativeAmmo(int32 MagazineRounds, int32 ReserveRounds);

	FCCB_FireRateValidator& GetServerFireRateValidator() { return ServerFireRateValidator; }
	const FCCB_FireRateValidator& GetServerFireRateValidator() const { return ServerFireRateValidator; }

	bool HasAuthority() const
	{
		const AActor* Owner = GetOwner();
		return Owner ? Owner->HasAuthority() : false;
	}

	/** Client/presentation-side multicast attack resolution event (not broadcast on Dedicated Server). */
	UPROPERTY(BlueprintAssignable, Category="CoreCombat|Events")
	FCCB_AttackResolvedSignature OnAttackResolved;

	/** Client/presentation-side multicast attack impact event (not broadcast on Dedicated Server). */
	UPROPERTY(BlueprintAssignable, Category="CoreCombat|Events")
	FCCB_AttackResolvedSignature OnAttackImpact;

	/** Server-authoritative attack resolution event (fires synchronously on authority including Dedicated Server). */
	UPROPERTY(BlueprintAssignable, Category="CoreCombat|Events")
	FCCB_AttackResolvedSignature OnAuthoritativeAttackResolved;

	/** Server-authoritative impact event (fires synchronously on authority including Dedicated Server). */
	UPROPERTY(BlueprintAssignable, Category="CoreCombat|Events")
	FCCB_AttackResolvedSignature OnAuthoritativeAttackImpact;

	UPROPERTY(BlueprintAssignable, Category="CoreCombat|Events")
	FCCB_AttackResolvedSignature OnAttackRejected;

	UPROPERTY(BlueprintAssignable, Category="CoreCombat|Events")
	FCCB_WeaponChangedSignature OnWeaponChanged;

	UPROPERTY(BlueprintAssignable, Category="CoreCombat|Events")
	FCCB_WeaponActionStateChangedSignature OnWeaponActionStateChanged;

	UPROPERTY(BlueprintAssignable, Category="CoreCombat|Events")
	FCCB_AttachmentsChangedSignature OnAttachmentsChanged;

	/** Fired locally when trigger is pulled on an empty magazine. */
	UPROPERTY(BlueprintAssignable, Category="CoreCombat|Events")
	FCCB_DryFireTriggeredSignature OnDryFireTriggered;

	/** Fired when active fire mode switches (Semi / Burst / Auto). */
	UPROPERTY(BlueprintAssignable, Category="CoreCombat|Events")
	FCCB_FireModeSwitchedSignature OnFireModeSwitched;

	/** Native deduplicated cosmetic shot hook: runs at 0ms on AutonomousProxy prediction and once on SimulatedProxy/ListenServer multicast. */
	FCCB_CosmeticShotFiredNativeSignature OnCosmeticShotFired;

	/** Returns true if any currently equipped attachment suppresses firearm audio (Silencer). */
	UFUNCTION(BlueprintPure, Category="CoreCombat|Equipment")
	bool IsMuzzleSuppressed() const;

	/** Returns true if any currently equipped attachment suppresses muzzle flash and dynamic muzzle light. */
	UFUNCTION(BlueprintPure, Category="CoreCombat|Equipment")
	bool ShouldSuppressMuzzleFlash() const;

	/** Requests to equip or unequip an attachment at SlotTag. Server-authoritative with client prediction prevention. */
	/** 当前已装备配件提供的弹匣容量增量（枪匠/弹药系统消费）。 */
	UFUNCTION(BlueprintPure, Category="CoreCombat|Equipment")
	int32 GetAttachmentMagazineCapacityDelta() const;

	/** 已装备配件的人类可读清单（槽位: 名称 + 关键数值），供 HUD/枪匠面板显示。 */
	UFUNCTION(BlueprintPure, Category="CoreCombat|Equipment")
	TArray<FString> GetAttachmentDisplaySummary() const;

	UFUNCTION(BlueprintCallable, Category="CoreCombat|Equipment")
	bool RequestSetAttachment(FGameplayTag SlotTag, FPrimaryAssetId AttachmentId);

	UFUNCTION(BlueprintPure, Category="CoreCombat|Equipment")
	const FCCB_WeaponPublicState& GetWeaponPublicState() const { return WeaponPublicState; }

	/** Whether client is permitted to switch weapon definition directly via ServerSetWeaponDefinition (only for debug/showcase). */
	UPROPERTY(EditDefaultsOnly, Category="CoreCombat|Security")
	bool bAllowClientAuthoritativeWeaponSwitch = false;

	/** 默认格挡防御配置资产 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Defense")
	TObjectPtr<UCCB_GuardProfile> DefaultGuardProfile;

	/** 解除格挡后重新举盾的最小服务端冷却时间，防止反复开关刷取无限完美弹反窗口。 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Defense", meta=(ClampMin="0.0", Units="s"))
	float MinGuardReRaiseIntervalSeconds = 0.35f;

	UPROPERTY(Transient, ReplicatedUsing=OnRep_IsGuarding)
	bool bIsGuarding = false;

	UPROPERTY(Transient)
	double GuardStartTimeSeconds = 0.0;

	UFUNCTION(BlueprintPure, Category="CoreCombat|Defense")
	const UCCB_GuardProfile* GetActiveGuardProfile() const;

	UFUNCTION(BlueprintPure, Category="CoreCombat|Defense")
	bool IsGuarding() const { return bIsGuarding; }

	UFUNCTION(BlueprintPure, Category="CoreCombat|Defense")
	double GetGuardStartTimeSeconds() const { return GuardStartTimeSeconds; }

	UFUNCTION(BlueprintCallable, Category="CoreCombat|Defense")
	void SetGuarding(bool bNewGuarding);

	UFUNCTION(Server, Reliable)
	void ServerSetGuarding(bool bNewGuarding);

	UFUNCTION(BlueprintPure, Category="CoreCombat|Deploy")
	bool IsBipodDeployed() const { return bIsBipodDeployed; }

	UFUNCTION(BlueprintCallable, Category="CoreCombat|Deploy")
	void SetBipodDeployed(bool bNewDeployed);

	UFUNCTION(Server, Reliable)
	void ServerSetBipodDeployed(bool bNewDeployed);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType,
		FActorComponentTickFunction* ThisTickFunction) override;
	virtual void GetLifetimeReplicatedProps(
		TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION()
	void OnRep_WeaponDefinition();

	UFUNCTION()
	void OnRep_WeaponPublicState(const FCCB_WeaponPublicState& PreviousState);

	UFUNCTION()
	void OnRep_WeaponActionState(ECCB_WeaponActionState PreviousState);

	UFUNCTION()
	void OnRep_IsGuarding();

	UFUNCTION()
	void OnRep_IsBipodDeployed();

	UFUNCTION()
	void OnRep_ServerAiming();

public:
	UFUNCTION(Server, Reliable)
	void ServerSetAttachment(FGameplayTag SlotTag, FPrimaryAssetId AttachmentId);

	/** 服务端权威设置当前武器 */
	UFUNCTION(Server, Reliable)
	void ServerSetWeaponDefinition(UCCB_WeaponDefinition* NewWeaponDefinition);

	/** 服务器拒绝武器/配件/开火模式变更请求时强制同步权威状态，防止客户端版本永久漂移。 */
	UFUNCTION(Client, Reliable)
	void ClientSyncAuthoritativeWeaponState(const FCCB_WeaponPublicState& AuthoritativeState,
		UCCB_WeaponDefinition* AuthoritativeWeapon);

	/** 服务器拒绝格挡/脚架切换时将权威状态同步回客户端。 */
	UFUNCTION(Client, Reliable)
	void ClientSyncGuardAndBipodState(bool bAuthoritativeGuarding, bool bAuthoritativeBipod);


	UFUNCTION(Server, Reliable)
	void ServerStartAttack(FGameplayTag InputTag, const FCCB_AttackRequest& Request);

	/** Lightweight server RPC to buffer a melee combo input during an active combo swing. */
	UFUNCTION(Server, Reliable)
	void ServerBufferComboInput(FGameplayTag InputTag);

	UFUNCTION(Server, Unreliable)
	void ServerSubmitShotBatch(const FCCB_ShotBatch& Batch);

	UFUNCTION(Client, Unreliable)
	void ClientAckShotSession(uint32 FireSessionId, uint32 HighestProcessedShotIndex,
		const FCCB_AuthoritativeCombatState& AuthoritativeState);

	UFUNCTION(Server, Reliable)
	void ServerStopAttack(FGameplayTag InputTag, const FCCB_ShotBatch& FinalUnackedBatch,
		uint32 ClientSequence);

	UFUNCTION(Server, Reliable)
	void ServerSetAiming(bool bNewAiming);

	UFUNCTION(Server, Reliable)
	void ServerRequestReload();

	UFUNCTION(Server, Reliable)
	void ServerSetFireMode(FGameplayTag NewFireModeTag);

	UFUNCTION(Server, Unreliable)
	void ServerSendClockSyncPing(uint8 PingId, double ClientSendTimeSeconds);

	UFUNCTION(Client, Unreliable)
	void ClientReceiveClockSyncPong(uint8 PingId, double ClientSendTimeSeconds, double ServerTimeSeconds);

	UFUNCTION(Client, Reliable)
	void ClientAttackRejected(const FCCB_AttackResult& Result);

	/** 服务器拒绝客户端发起的换弹时回滚本地预测（可靠，仅在预测存活时有意义）。 */
	UFUNCTION(Client, Reliable)
	void ClientReloadRejected(const FText& Reason);

	UFUNCTION(NetMulticast, Unreliable)
	void MulticastAttackResolved(UCCB_AttackDefinition* AttackDefinition,
		const FCCB_CompactAttackPayload& Payload);

	UFUNCTION(NetMulticast, Unreliable)
	void MulticastAttackImpact(UCCB_AttackDefinition* AttackDefinition,
		const FCCB_CompactAttackPayload& Payload);

	/** Plays the weapon's configured ActionMontages[ActionState] on the visual skeletal mesh on all clients. */
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastPlayWeaponActionMontage(ECCB_ActionState ActionState);

	/** Plays parry / block impact montage & feel feedback on all clients when a guarded hit resolves. */
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastPlayGuardFeedback(bool bPerfectParry, bool bGuardBroken);

	UFUNCTION(NetMulticast, Unreliable)
	void MulticastDrawDebugHitscanTrajectory(
		FVector_NetQuantize TraceStart, FVector_NetQuantize TraceEnd,
		bool bBlockingHit, FColor TraceColor, FColor HitColor,
		float Duration, float Thickness);

	UFUNCTION(NetMulticast, Unreliable)
	void MulticastDrawDebugHitscanTrajectories(
		const TArray<FCCB_DebugTrajectorySegment>& Segments,
		FColor TraceColor, FColor HitColor,
		float Duration, float Thickness);

	/** Co-op default rule set. Assign a project asset to override it. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Rules")
	TObjectPtr<UCCB_CombatRuleSet> CombatRuleSet;

	UPROPERTY(ReplicatedUsing=OnRep_WeaponDefinition, BlueprintReadOnly,
		Category="CoreCombat|Equipment")
	TObjectPtr<UCCB_WeaponDefinition> AuthoritativeWeaponDefinition;

	UPROPERTY(ReplicatedUsing=OnRep_WeaponPublicState, BlueprintReadOnly,
		Category="CoreCombat|Equipment")
	FCCB_WeaponPublicState WeaponPublicState;

	UPROPERTY(ReplicatedUsing=OnRep_WeaponActionState, BlueprintReadOnly,
		Category="CoreCombat|Weapon")
	ECCB_WeaponActionState WeaponActionState = ECCB_WeaponActionState::Ready;

public:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Security")
	FCCB_ValidationTolerances ValidationTolerances;

	UFUNCTION(BlueprintPure, Category="CoreCombat|Security")
	int32 GetRejectionCount(ECCB_ValidationRejectionReason Reason) const;

	UFUNCTION(BlueprintCallable, Category="CoreCombat|Security")
	void ResetRejectionCounts();

	void RecordValidationRejection(ECCB_ValidationRejectionReason Reason, const FString& Detail);

	UFUNCTION(BlueprintPure, Category="CoreCombat|Security")
	const FCCB_ValidationTolerances& GetValidationTolerances() const { return ValidationTolerances; }

	/** Returns effective validation tolerances (explicit override -> CombatRuleSet -> RulesetSubsystem -> DeveloperSettings). */
	FCCB_ValidationTolerances GetEffectiveValidationTolerances() const;

	void SetValidationTolerances(const FCCB_ValidationTolerances& InTolerances)
	{
		ValidationTolerances = InTolerances;
		bHasExplicitValidationTolerances = true;
	}

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Recoil")
	bool bCompensatePitchUserPull = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Recoil")
	bool bCompensateYawUserPull = false;

protected:

private:
	float SimulatedRTT = -1.0f;
	TMap<ECCB_ValidationRejectionReason, int32> RejectionCounts;
	mutable FCCB_WeaponHandlingConfiguration CachedResolvedHandling;
	mutable bool bResolvedHandlingDirty = true;
	mutable int32 HandlingResolutionCounter = 0;

	FCCB_AttackRequest BuildLocalRequest(UCCB_AttackDefinition* AttackDefinition,
		const FVector& AimOrigin, const FVector& AimDirection, bool bInputHeld);
	void PredictLocalAttack(FGameplayTag InputTag, UCCB_AttackDefinition* AttackDefinition,
		const FCCB_AttackRequest& Request, const FCCB_MeleeComboNode* ComboNodeOverride = nullptr);
	void SendUnackedShotWindow();
	void EmitLocalPredictedShot(FGameplayTag InputTag, double ShotTime,
		const FVector* OverrideAimOrigin = nullptr, const FVector* OverrideAimDirection = nullptr);
	void HandleServerSessionTimeout();
	bool TryStartReload(bool bRequireEmptyMagazine, FText* OutFailureReason = nullptr);

	// --- 换弹本地预测（owning client only，仅覆盖上行 RTT 窗口） ---
	/** 预测前置守卫：本地受控非权威、有效状态 Ready、有武器、本地弹药预检未明确拒绝。 */
	bool CanStartLocalReloadPrediction() const;
	/** 进入本地预测状态（广播 Reloading、启动兜底计时器）。Duration 为估算的换弹总时长。 */
	void StartLocalReloadPrediction(float EstimatedDurationSeconds,
		bool bEmptyReload = false, ECCB_ReloadStyle ReloadStyle = ECCB_ReloadStyle::Magazine);
	/** 丢弃预测并广播回 Ready（服务器拒绝/武器切换/兜底超时）。 */
	void RollbackLocalReloadPrediction();
	void HandleLocalReloadPredictionTimeout();

	FCCB_ActionTimingProfile BuildActionTimingProfile(ECCB_ActionState State) const;
	void ExecuteCommitReload(int32 MaxRoundsToLoad);
	void AdvanceOrFinishAction(ECCB_ActionState FinishedState, double CurrentServerTime);
	void FinishWeaponAction();
	void BeginCycleAfterSuccessfulAttack();
	void SetWeaponActionStateAuthority(ECCB_WeaponActionState NewState);
	void HandleFallbackWindowBegin();
	void HandleFallbackWindowEnd();
	void ExecutePendingAttackWindow(float StepDeltaSeconds = 0.0f);
	void ClearHeldAttackState();
	void ClearPendingDeferredAttack();
	UCCB_AttackDefinition* ResolveComboNodeAttackDefinition(
		const UCCB_WeaponDefinition* Weapon, const FCCB_MeleeComboNode& Node,
		FGameplayTag FallbackInputTag) const;
	void DispatchMeleeComboNodeTransition(FName NewNodeId);
	void PlayWeaponActionMontageLocal(ECCB_ActionState ActionState);
	void UpdateGuardLoopMontage(bool bGuardingActive);
	static ECCB_ReloadPresentationType ResolveReloadPresentationType(ECCB_ActionState ActionState);
	void ConfigureCombatCollision() const;
	void PreloadWeaponPresentationAssets(
		const UCCB_WeaponDefinition* WeaponDefinition);
	const UCCB_AttachmentDefinition* ResolveAttachmentDefinition(
		const FPrimaryAssetId& AttachmentId) const;
	const UCCB_CombatRuleSet* ResolveActiveCombatRuleSet() const;
	bool ValidateServerBipodDeploy() const;
	bool HasServerProcessedShotIndex(uint32 ShotIndex) const;
	void MarkServerProcessedShotIndex(uint32 ShotIndex);
	FCCB_AuthoritativeCombatState BuildAuthoritativeCombatState(uint32 FireSessionId) const;
	void RecordControlRotationSample(double TimeSeconds, const FRotator& Rotation);
	bool SampleControlRotation(double RequestedTimeSeconds, FRotator& OutRotation) const;
	void PopulateAuthoritativeShotMetadata(UCCB_AttackDefinition* AttackDefinition,
		FCCB_AttackContext& InOutContext, FCCB_AttackResult& InOutResult);
	void PopulatePredictedAccuracy(UCCB_AttackDefinition* AttackDefinition,
		FCCB_AttackContext& InOutContext, FCCB_AttackResult& InOutResult);
	void PresentDebugHitscanTrajectory(const FCCB_AttackContext& Context,
		const FCCB_AttackResult& Result);

	FCCB_AttackResult ProcessServerAttack(FGameplayTag InputTag,
		const FCCB_AttackRequest& Request,
		const FCCB_MeleeComboNode* ComboNodeOverride = nullptr,
		bool bIsComboTransition = false);
	void BroadcastSuppression(const FCCB_AttackContext& Context,
		const FCCB_AttackResult& Result);
	bool ValidateServerRequest(FGameplayTag InputTag,
		const FCCB_AttackRequest& Request, UCCB_AttackDefinition*& OutAttack,
		FCCB_AttackResult& OutFailure,
		const FCCB_MeleeComboNode* ComboNodeOverride = nullptr,
		bool bIsComboTransition = false);
	bool ApplyEffects(const FCCB_AttackContext& Context,
		const TArray<FCCB_ValidatedHit>& Hits, FCCB_AttackResult& InOutResult,
		FText& OutFailureReason) const;
	void RollbackCosts(const FCCB_AttackContext& Context) const;
	void RejectAttack(const FCCB_AttackResult& Result);
	void PresentAttack(UCCB_AttackDefinition* AttackDefinition,
		const FCCB_AttackResult& Result);
	void PresentImpact(UCCB_AttackDefinition* AttackDefinition,
		const FCCB_AttackResult& Result);
	float GetAuthoritativeAimAlpha(double ServerTimeSeconds) const;
	bool IsNewerSequence(uint32 Candidate, uint32 Baseline) const;
	bool IsOwnerLocallyControlled() const;

	UPROPERTY(Transient)
	FCCB_ClockSync ClockSync;

	UPROPERTY(Transient)
	TObjectPtr<UCCB_WeaponDefinition> LocalWeaponDefinition;

	UPROPERTY(Transient)
	TObjectPtr<UObject> ResourceProviderObject;

	UPROPERTY(Transient)
	FCCB_AttackContext PendingDeferredContext;

	/** 兼容镜像：GunKick 弹簧唯一源已收敛到 ViewKickSubmodule，此处每帧同步供旧 BP 读取。 */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="CoreCombat|GunKick", meta=(AllowPrivateAccess="true"))
	FVector CurrentGunKickTranslation = FVector::ZeroVector;

	/** 兼容镜像：GunKick 弹簧唯一源已收敛到 ViewKickSubmodule，此处每帧同步供旧 BP 读取。 */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="CoreCombat|GunKick", meta=(AllowPrivateAccess="true"))
	FRotator CurrentGunKickRotation = FRotator::ZeroRotator;

	/** 配件资产解析缓存（含真负缓存集合），避免射击热路径反复走同步加载回退链。 */
	mutable TMap<FPrimaryAssetId, TWeakObjectPtr<const UCCB_AttachmentDefinition>> AttachmentDefinitionCache;
	mutable TSet<FPrimaryAssetId> FailedAttachmentIds;

	/** 服务器侧控制旋转历史采样（O(1) 环形缓冲，角度校验回溯用）。 */
	struct FCCB_ControlRotationSample
	{
		double TimeSeconds = 0.0;
		float Pitch = 0.0f;
		float Yaw = 0.0f;
	};
	static constexpr int32 ControlRotationHistoryCapacity = 32;
	static constexpr double ControlRotationSampleIntervalSeconds = 1.0 / 30.0;
	FCCB_ControlRotationSample ControlRotationSamples[ControlRotationHistoryCapacity];
	int32 ControlRotationHead = 0;
	int32 ControlRotationCount = 0;

	UPROPERTY(Transient)
	FCCB_AttackResult PendingDeferredResult;

	TSet<TWeakObjectPtr<AActor>> PendingHitActors;
	TMap<FGameplayTag, double> LastAttackTimeByTag;
	TSharedPtr<struct FStreamableHandle> PresentationPreloadHandle;

	FGameplayTag LocalHeldInputTag;
	FGameplayTag ServerHeldInputTag;
	FGameplayTag LastAuthoritativeShotAttackTag;
	uint32 NextClientSequence = 0;
	uint32 NextFireSessionId = 0;
	uint32 NextAimSampleSequence = 0;
	uint32 LocalHeldFireSessionId = 0;
	uint32 NextLocalHeldShotIndex = 0;
	uint32 NextAuthoritativeShotSequence = 0;
	uint32 LastAcceptedStartSequence = 0;
	int32 LastConsecutiveShotIndex = -1;
	double LastAuthoritativeShotTimeSeconds = -1.0;
	double NextLocalAutomaticFireTimeSeconds = 0.0;
	double LastLocalAccuracyShotTimeSeconds = -1.0;
	double LastAuthoritativeAccuracyShotTimeSeconds = -1.0;
	float LocalAccuracyBloomDegrees = 0.0f;
	float AuthoritativeAccuracyBloomDegrees = 0.0f;
	TWeakObjectPtr<UCCB_HitscanTargetingModule> LastLocalAccuracyModule;
	TWeakObjectPtr<UCCB_HitscanTargetingModule> LastAuthoritativeAccuracyModule;
	TWeakObjectPtr<UCCB_WeaponDefinition> LastAuthoritativeShotWeapon;
	/** Server-only ADS transition state; client-supplied AimAlpha is never authoritative. */
	double ServerAimTransitionStartTimeSeconds = 0.0;
	float ServerAimTransitionStartAlpha = 0.0f;
	double LastGuardEndTimeSeconds = -100.0;
	bool bHasAcceptedStartSequence = false;
	bool bHasLocalWeaponOverride = false;
	bool bLocalSessionStartSent = false;
	bool bPendingDeferredAttack = false;
	bool bAttackWindowOpen = false;

	UPROPERTY(Transient, ReplicatedUsing=OnRep_ServerAiming)
	bool bServerAiming = false;

	bool bReloadWasEmpty = false;

	UPROPERTY(Transient)
	FCCB_MeleeComboRuntimeState ComboRuntimeState;

	FGameplayTag ActiveComboInputTag;
	uint32 ActiveComboFireSessionId = 0;
	uint32 ActiveComboStepIndex = 0;

	ECCB_ReloadPresentationType ActiveReloadPresentationType = ECCB_ReloadPresentationType::None;
	ECCB_ActionState LastLocallyPredictedMontageState = ECCB_ActionState::Idle;

	FCCB_MeleeWindowExecutor ActiveMeleeWindowExecutor;
	bool bUseIncrementalMeleeExecutor = false;
	int32 ActiveAttackWindowIndex = 0;
	double LastAttackWindowStepTimeSeconds = -1.0;
	uint64 LastAttackWindowStepFrame = 0;

	UPROPERTY(Transient, ReplicatedUsing=OnRep_IsBipodDeployed)
	bool bIsBipodDeployed = false;

	FCCB_ValidationTolerances InitialValidationTolerances;
	bool bHasExplicitValidationTolerances = false;

	FCCB_FireRateValidator ServerFireRateValidator;
	FCCB_FireModeValidator ServerFireModeValidator;
	double ServerFireSessionStartTimeSeconds = 0.0;
	uint32 ActiveServerFireSessionId = 0;
	uint32 HighestServerProcessedShotIndex = 0;
	uint64 ServerProcessedShotMask = 0;
	bool bHasServerProcessedShotInSession = false;
	uint32 HighestServerProcessedClientSequence = 0;
	double LastServerShotReceivedTimeSeconds = 0.0;
	FGameplayTag CurrentFireModeTag;

	// --- 换弹本地预测状态（owning client only） ---
	/** 预测的动作状态；仅在 bHasLocalPredictedAction 为真时有效。 */
	ECCB_WeaponActionState LocalPredictedActionState = ECCB_WeaponActionState::Ready;
	bool bHasLocalPredictedAction = false;
	FTimerHandle LocalReloadFallbackTimer;

	FTimerHandle ServerSessionTimeoutTimer;
	FTimerHandle FallbackWindowBeginTimer;
	FTimerHandle FallbackWindowEndTimer;

	// Strangler Fig Pattern: Submodule instances (Pure C++ structs)
	FCCB_ViewKick ViewKickSubmodule;
	FCCB_AimStance AimStanceSubmodule;
	FCCB_ActionStateMachine ActionStateMachine;
	FCCB_FireController FireControllerSubmodule;
	FCCB_PredictionLedger PredictionLedgerSubmodule;

#if WITH_DEV_AUTOMATION_TESTS
	friend class FCCB_ValidationToleranceTests;
	friend class FCCB_RecoilCompensationTest;
	friend class FCCB_RecoilCounterRecoilPartialTest;
	friend class FCCB_RecoilCounterRecoilOvercompensationTest;
	friend class FCCB_RecoilCounterRecoilYawTest;
	friend class FCCB_StranglerSubmodulesTests;
	friend class FCCB_ReloadPredictionLifecycleTest;
	friend class FCCB_ReloadPredictionDivergenceTest;
	void SetTestRecoilRemaining(float InPitch, float InYaw) { ViewKickSubmodule.SetTestRecoilRemaining(InPitch, InYaw); }
#endif
};
