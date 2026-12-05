// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "Components/CCB_CombatComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "Camera/CameraComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Data/CCB_WeaponDefinition.h"
#include "Framework/CCB_ProvingGroundsResourceProvider.h"
#include "Ports/CCB_PortC_Resource.h"
#include "Types/CCB_UseActionTypes.h"
#include "Solvers/CCB_WeaponMechanicsSolvers.h"
#include "GenericTeamAgentInterface.h"
#include "CCB_ProvingGroundsCharacter.generated.h"

/**
 * 演示与 QA 验证关卡专用玩家角色
 * 封装在 CoreCombatLevel 模块中，提供独立游戏级的完整操作体验
 * 实现 Port C (ICCB_CombatResourceProvider)，将耐力体力与格挡防守直接打通
 */
class UCCB_SuppressionComponent;
class UCCB_CombatFeelComponent;
struct FStreamableHandle;

UCLASS()
class CORECOMBATLEVEL_API ACCB_ProvingGroundsCharacter : public ACharacter, public ICCB_CombatResourceProvider, public IGenericTeamAgentInterface
{
	GENERATED_BODY()

public:
	ACCB_ProvingGroundsCharacter();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void PostInitializeComponents() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void OnJumped_Implementation() override;
	virtual void SetupPlayerInputComponent(class UInputComponent* PlayerInputComponent) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual float TakeDamage(float DamageAmount, struct FDamageEvent const& DamageEvent, class AController* EventInstigator, AActor* DamageCauser) override;

	// IGenericTeamAgentInterface
	virtual void SetGenericTeamId(const FGenericTeamId& InTeamId) override;
	virtual FGenericTeamId GetGenericTeamId() const override { return TeamId; }

	// --------------------------------------------------------------------------------------------
	// Port C: ICCB_CombatResourceProvider 实现 (打通 CurrentStamina 与格挡/招架扣体)
	// --------------------------------------------------------------------------------------------
	virtual int32 GetPortVersion() const override { return CCB_Ports::PortC_Resource_Version; }
	virtual bool CanAfford(const FGameplayTag& ResourceTag, float CostAmount) const override;
	virtual FCCB_ResourceReceipt CommitCost(const FGameplayTag& ResourceTag, float CostAmount) override;
	virtual bool RollbackCost(const FCCB_ResourceReceipt& Receipt) override;
	virtual float GetResourceAmount(const FGameplayTag& ResourceTag) const override;

	/** 服务端权威战斗管线核心组件 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="CCB|Components")
	TObjectPtr<UCCB_CombatComponent> CombatComponent;

	/** 近失压制（受害者侧；本地累积与衰减，服务器镜像供 AI/规则读取 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="CCB|Components")
	TObjectPtr<UCCB_SuppressionComponent> SuppressionComponent;

	/** COD 级第三人称/第一人称双模枪械使用体感组件 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="CCB|Components")
	TObjectPtr<UCCB_CombatFeelComponent> CombatFeelComponent;

	/** 第三人称越肩摄像机悬臂 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="CCB|Components")
	TObjectPtr<USpringArmComponent> CameraBoom;

	/** 主玩家摄像机 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="CCB|Components")
	TObjectPtr<UCameraComponent> FollowCamera;

	/** 武器骨骼网格表现组件 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="CCB|Components")
	TObjectPtr<USkeletalMeshComponent> WeaponMeshComp;

	/** 武器静态网格表现组件 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="CCB|Components")
	TObjectPtr<UStaticMeshComponent> StaticWeaponMeshComp;

	/** 快捷武器栏配置 (1:步枪, 2:手枪, 3:霰弹枪, 4:平底锅) */
	UPROPERTY(ReplicatedUsing=OnRep_WeaponLoadout, BlueprintReadOnly, Category="CCB|Loadout")
	TArray<TSoftObjectPtr<UCCB_WeaponDefinition>> WeaponLoadout;

	UFUNCTION()
	void OnRep_WeaponLoadout();

	UPROPERTY(ReplicatedUsing=OnRep_CurrentWeaponIndex, BlueprintReadOnly, Category="CCB|Loadout")
	int32 CurrentWeaponIndex = 0;

	UFUNCTION()
	void OnRep_CurrentWeaponIndex();

	/** 权威同步的当前武器资产名（供客户端通过 Catalog 无阻塞解析瞬态武器，替代双端竞争切枪 RPC） */
	UPROPERTY(ReplicatedUsing=OnRep_ReplicatedWeaponName, BlueprintReadOnly, Category="CCB|Loadout")
	FName ReplicatedWeaponName = NAME_None;

	UFUNCTION()
	void OnRep_ReplicatedWeaponName();

	/** 可配置的默认角色骨骼网格体（通过 FStreamableManager 异步加载，避免硬编码同步阻塞） */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CCB|Visuals")
	TSoftObjectPtr<USkeletalMesh> DefaultCharacterMesh;

	/** 角色阵营 ID（供阔剑地雷等部署物继承并跳过友方/自身触发） */
	UPROPERTY(Replicated, EditAnywhere, BlueprintReadWrite, Category="CCB|Team")
	FGenericTeamId TeamId = FGenericTeamId(1);

	/** 单玩家最大同时部署阔剑地雷数量上限 */
	static constexpr int32 MaxDeployedClaymores = 3;

	/** 角色属性：生命值 */
	UPROPERTY(Replicated, BlueprintReadOnly, Category="CCB|Stats")
	float CurrentHealth = 100.0f;

	UPROPERTY(Replicated, BlueprintReadOnly, Category="CCB|Stats")
	float MaxHealth = 100.0f;

	/** 角色属性：护盾 (初始 50 / 上限 100，方便随时测试插护甲板 +25) */
	UPROPERTY(Replicated, BlueprintReadOnly, Category="CCB|Stats")
	float CurrentShield = 50.0f;

	UPROPERTY(Replicated, BlueprintReadOnly, Category="CCB|Stats")
	float MaxShield = 100.0f;

	/** 角色属性：体力耐力 */
	UPROPERTY(Replicated, BlueprintReadOnly, Category="CCB|Stats")
	float CurrentStamina = 100.0f;

	UPROPERTY(Replicated, BlueprintReadOnly, Category="CCB|Stats")
	float MaxStamina = 100.0f;

	/** 当前聚焦的可交互对象 (如展台、测试机台) */
	UPROPERTY(BlueprintReadOnly, Category="CCB|Interaction")
	TWeakObjectPtr<AActor> FocusedInteractiveActor;

	UFUNCTION(BlueprintPure, Category="CCB|Interaction")
	AActor* GetFocusedInteractiveActor() const { return FocusedInteractiveActor.Get(); }

	UFUNCTION(BlueprintPure, Category="CCB|Interaction")
	FText GetInteractionPromptText() const;

	/** 视角控制：第一人称 / 第三人称切换 */
	UFUNCTION(BlueprintCallable, Category="CCB|Camera")
	void ToggleCameraView();

	/** 第三人称左右越肩视角切换 ([X] 键) */
	UFUNCTION(BlueprintCallable, Category="CCB|Camera")
	void ToggleShoulderSide();

	/** 受击视觉/方位/破甲客户端表现通知 */
	UFUNCTION(Client, Unreliable)
	void ClientNotifyIncomingDamage(float DamageAmount, FVector WorldDamageOrigin, bool bArmorHit, bool bShieldBroken);

	UPROPERTY(BlueprintReadOnly, Category="CCB|Camera")
	bool bFirstPersonView = false;

	/** 快捷武器切换接口 */
	UFUNCTION(BlueprintCallable, Category="CCB|Loadout")
	void EquipWeaponSlot(int32 SlotIndex);

	UFUNCTION(Server, Reliable, WithValidation)
	void ServerEquipWeaponSlot(int32 SlotIndex);

	/** 从军械库 UI 直接装备任意武器，可选同时覆写快捷栏槽位 (0~3，-1表示仅直接装备) */
	UFUNCTION(BlueprintCallable, Category="CCB|Loadout")
	void EquipWeaponFromArmory(UCCB_WeaponDefinition* WeaponDef, int32 AssignToQuickSlot = -1);

	UFUNCTION(Server, Reliable, WithValidation)
	void ServerEquipWeaponByName(FName WeaponName, int32 TargetSlot);

	UFUNCTION(Server, Reliable, WithValidation)
	void ServerInteractWithActor(AActor* TargetActor);

	UFUNCTION(Server, Reliable, WithValidation)
	void ServerDeployClaymore(FVector SpawnLoc, FRotator SpawnRot);

	UFUNCTION(BlueprintPure, Category="CCB|Resources")
	UCCB_ProvingGroundsResourceProvider* GetResourceProvider() const;

	/** 开火模式循环切换 (Semi / Burst / Auto) */
	UFUNCTION(BlueprintCallable, Category="CCB|Weapon")
	void CycleFireMode();

	/** 使用动作：打绷带 (阈值 5.0，可被电击打断) */
	UFUNCTION(BlueprintCallable, Category="CCB|UseAction")
	void UseBandage();

	UFUNCTION(Server, Reliable, WithValidation)
	void ServerUseBandage();

	/** 使用动作：插护甲板 (阈值 15.0，不被电击打断) */
	UFUNCTION(BlueprintCallable, Category="CCB|UseAction")
	void UseArmorPlate();

	UFUNCTION(Server, Reliable, WithValidation)
	void ServerUseArmorPlate();

	UFUNCTION(Client, Reliable)
	void ClientInterruptUseAction();

	/** 屏息瞄准 */
	void StartHoldBreath();
	void StopHoldBreath();

	/** 掩体两脚架架枪几何检测测试 */
	void TestCheckDeploy();

	/** 放置战术地雷部署物测试 */
	void DeployClaymore();

	UPROPERTY(BlueprintReadOnly, Category="CCB|Deploy")
	bool bIsBipodDeployed = false;

	FString DeployFeedbackMessage;
	double DeployFeedbackExpireTime = -1.0;
	FVector DeployedPlayerLocation = FVector::ZeroVector;

	/** 输入事件响应函数 */
	void MoveForward(float Value);
	void MoveBackward(float Value);
	void MoveRight(float Value);
	void MoveLeft(float Value);
	void LookUp(float Value);
	void Turn(float Value);
	void StartJump();
	void StopJump();
	void StartSprint();
	void StopSprint();
	void StartCrouch();
	void StopCrouch();
	void StartFire();
	void StopFire();
	void StartAim();
	void StopAim();
	void StartGuard();
	void StopGuard();
	void DoReload();
	void DoInteract();
	void SelectSlot1();
	void SelectSlot2();
	void SelectSlot3();
	void SelectSlot4();
	void ToggleDebugHUD();

	// --------------------------------------------------------------------------------------------
	// 运行时动作与机制状态
	// --------------------------------------------------------------------------------------------
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="CCB|UseAction")
	bool bIsPerformingUseAction = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="CCB|UseAction")
	FCCB_UseActionDefinition ActiveUseActionDef;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="CCB|UseAction")
	FCCB_UseActionState ActiveUseActionState;

	UPROPERTY(Replicated, VisibleAnywhere, BlueprintReadOnly, Category="CCB|Mechanics")
	FCCB_WeaponHeatState HeatState;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CCB|Mechanics")
	FCCB_WeaponHeatConfig HeatConfig;

	/** 当前手持武器是否属于积热/过热武器（基于原生 CCB_Tags::Weapon_HeavyMachineGun 判定） */
	UFUNCTION(BlueprintPure, Category="CCB|Mechanics")
	bool IsHoldingHeatWeapon() const;

	/** 当前手持武器是否处于服务端权威过热锁死状态 */
	UFUNCTION(BlueprintPure, Category="CCB|Mechanics")
	bool IsWeaponOverheatedLocked() const { return IsHoldingHeatWeapon() && HeatState.bIsOverheated; }

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="CCB|Mechanics")
	float BreathRemaining = 4.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="CCB|Mechanics")
	float BreathSwayMultiplier = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CCB|Mechanics")
	FCCB_BreathConfig BreathConfig;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="CCB|Mechanics")
	bool bHoldingBreath = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="CCB|Mechanics")
	bool bIsFiringInputHeld = false;

	/** 每发实际射出的子弹累积武器热量（替代旧版"按住即每帧积热"的错误模型） */
	UFUNCTION()
	void HandleShotResolved(const FCCB_AttackResult& Result);

	/** 按当前武器类型施加单发热量；仅重机枪类武器积热，触发过热立即掐断连发。 */
	void ApplyShotHeat();

	/** 切换武器时热量清零（热量属于武器而非角色）。 */
	void ResetHeatForWeaponSwitch();

	/** 配件变化：把弹匣容量增量应用到资源提供方快照。 */
	UFUNCTION()
	void HandleAttachmentsChanged(FGameplayTag SlotTag, FPrimaryAssetId AttachmentId);

	/** 重算弹匣容量 = 基础容量 + 配件增量，并钳制当前弹数。 */
	void ApplyAttachmentMagazineDelta();

	/** 当前武器的基础弹匣容量（未含配件增量）。 */
	int32 BaseMagazineCapacity = 30;

	UFUNCTION(Server, Reliable, WithValidation)
	void ServerSetSprinting(bool bNewSprinting);

	UFUNCTION(Server, Reliable, WithValidation)
	void ServerSetHoldingBreath(bool bNewHolding);

	UPROPERTY(ReplicatedUsing=OnRep_ReplicatedAmmoSnapshot, BlueprintReadOnly, Category="CCB|Resources")
	FCCB_WeaponResourceSnapshot ReplicatedAmmoSnapshot;

	UFUNCTION()
	void OnRep_ReplicatedAmmoSnapshot();

	UFUNCTION()
	void HandleWeaponActionStateChanged(ECCB_WeaponActionState NewState);

	void SyncAmmoSnapshotToClient();

	TMap<FName, FCCB_WeaponResourceSnapshot> SavedWeaponAmmoMap;
	TMap<FName, int32> SavedBaseMagazineCapacityMap;
	TMap<FName, TArray<FCCB_WeaponAttachmentState>> SavedWeaponAttachmentsMap;
	FName CurrentTrackedWeaponName = NAME_None;

protected:
	UPROPERTY(Transient)
	TObjectPtr<UCCB_ProvingGroundsResourceProvider> ResourceProvider;

	void EnsureResourceProvider();
	void InitAmmoForWeapon(UCCB_WeaponDefinition* Weapon);
	void RestoreSavedAttachmentsForWeapon(FName WeaponName);
	int32 ResolveDefaultBaseMagazineCapacity(const UCCB_WeaponDefinition* Weapon, int32& OutDefaultReserve, bool& OutHasMagazine) const;
	UCCB_WeaponDefinition* ResolveLoadoutWeapon(int32 SlotIndex) const;
	void ApplyAuthoritativeWeaponEquip(UCCB_WeaponDefinition* WeaponDef);
	void ApplyResolvedWeaponMeshes(UCCB_WeaponDefinition* Weapon, USkeletalMesh* SkMesh, UStaticMesh* StMesh);
	void InterruptActiveUseActionIfNeeded(bool bWantsSwitchWeapon, bool bWantsFire);

	UFUNCTION()
	void HandleWeaponChanged(UCCB_WeaponDefinition* NewWeapon);

	void RefreshWeaponVisuals(UCCB_WeaponDefinition* Weapon);
	void UpdateInteractionTrace();

	float TargetCameraFOV = 90.0f;
	double LastHeatShotServerTime = -10.0;
	bool bHandleWeaponChangedRan = false;
	bool bRestoringWeaponAttachments = false;
	TSharedPtr<FStreamableHandle> CharacterMeshLoadHandle;
	TSharedPtr<FStreamableHandle> LoadoutPreloadHandle;
	TSharedPtr<FStreamableHandle> WeaponMeshLoadHandle;
};
