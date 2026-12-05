// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameplayTagContainer.h"
#include "Ports/CCB_PortB_Damage.h"
#include "Ports/CCB_PortVersions.h"
#include "CCB_ShootingTargetActor.generated.h"

class UCapsuleComponent;
class UStaticMeshComponent;
class UCCB_LagCompensationComponent;
class UTextRenderComponent;
class UWidgetComponent;
class UCCB_CombatStatusWidget;

/**
 * 靶标运动模式
 */
UENUM(BlueprintType)
enum class ECCB_TargetMovementMode : uint8
{
	Static UMETA(DisplayName = "Static"),
	Linear UMETA(DisplayName = "Linear"),
	RandomPatrol UMETA(DisplayName = "Random Patrol"),
	CrouchJump UMETA(DisplayName = "Crouch Jump"),
	Circular UMETA(DisplayName = "Circular")
};

/**
 * 靶标运动配置
 */
USTRUCT(BlueprintType)
struct CORECOMBATTESTS_API FCCB_TargetMovementConfig
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Movement")
	ECCB_TargetMovementMode Mode = ECCB_TargetMovementMode::Static;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Movement")
	float Speed = 300.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Movement")
	float Distance = 500.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Movement")
	FVector AxisDirection = FVector(0.0f, 1.0f, 0.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Movement")
	float TurnInterval = 0.4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Movement")
	float CycleDuration = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Movement")
	int32 RandomSeed = 1337;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FCCB_OnTargetHitDelegate, class ACCB_ShootingTargetActor*, Target, float, DamageDealt, FGameplayTag, HitZone, bool, bWasKilled);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FCCB_OnTargetResetDelegate, class ACCB_ShootingTargetActor*, Target);

/**
 * ACCB_ShootingTargetActor
 * 射击场靶标 Actor：支持静止、匀速移动、随机折返、蹲起跳跃，支持护甲与多部位受击
 */
UCLASS(BlueprintType, Blueprintable)
class CORECOMBATTESTS_API ACCB_ShootingTargetActor : public AActor, public ICCB_DamageReceiver
{
	GENERATED_BODY()

public:
	ACCB_ShootingTargetActor();

	// ICCB_DamageReceiver (Port B)
	virtual int32 GetPortVersion() const override { return CCB_Ports::PortB_Damage_Version; }
	virtual FCCB_DamageResult ReceiveDamage(const FCCB_DamagePacket& Packet) override;

	// AActor TakeDamage fallback
	virtual float TakeDamage(float DamageAmount, struct FDamageEvent const& DamageEvent, class AController* EventInstigator, AActor* DamageCauser) override;

	virtual void PostActorCreated() override;
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** 设置初始出生点（用于位移基准与重置） */
	UFUNCTION(BlueprintCallable, Category = "CCB|Target")
	void SetInitialSpawnLocation(const FVector& NewLocation);

	/** 纯函数：给定时刻 TimeSeconds 计算靶标全局位置 */
	UFUNCTION(BlueprintPure, Category = "CCB|Target")
	FVector EvaluatePositionAtTime(double TimeSeconds) const;

	/** 静态纯函数：给定配置、基准位置与时刻计算靶标全局位置 */
	static FVector EvaluatePositionAtTime(const FCCB_TargetMovementConfig& InConfig, const FVector& InInitialLocation, double TimeSeconds);

	/** 离线步进更新运动轨迹（测试及 Tick 通用，按累计时间步进） */
	UFUNCTION(BlueprintCallable, Category = "CCB|Target")
	void UpdateMovement(float DeltaSeconds);

	/** 施加受击伤害 */
	UFUNCTION(BlueprintCallable, Category = "CCB|Target")
	float ApplyHit(float RawDamage, FGameplayTag HitZone, bool bHeadshot = false);

	/** 重置靶标状态与位置 */
	UFUNCTION(BlueprintCallable, Category = "CCB|Target")
	void ResetTarget();

	/** 设置运动参数 */
	UFUNCTION(BlueprintCallable, Category = "CCB|Target")
	void SetMovementConfig(const FCCB_TargetMovementConfig& NewConfig);

	/** 设置生命与护甲 */
	UFUNCTION(BlueprintCallable, Category = "CCB|Target")
	void SetVitals(float InMaxHealth, float InMaxArmor, float InArmorAbsorption);

	UFUNCTION(NetMulticast, Unreliable)
	void MulticastOnTargetHit(float Damage, float AuthoritativeHealth, float AuthoritativeMaxHealth, int32 AuthoritativeHitCount, FGameplayTag HitRegionTag);

	void UpdateVisuals(float LastDamageAmount = 0.0f, int32 HitCount = -1);

public:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UCapsuleComponent> RootCapsule;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> TargetMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UCCB_LagCompensationComponent> LagCompensationComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UTextRenderComponent> StatusTextComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UWidgetComponent> StatusWidgetComponent;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Components")
	TSoftClassPtr<UCCB_CombatStatusWidget> FeedbackWidgetClass;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Replicated, Category = "Movement")
	FCCB_TargetMovementConfig MovementConfig;

	UPROPERTY(Replicated)
	double SpawnServerTimeSeconds = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_InitialSpawnLocation, Category = "Movement")
	FVector InitialSpawnLocation = FVector::ZeroVector;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Movement")
	bool bInitialSpawnLocationSet = false;

	UFUNCTION()
	void OnRep_InitialSpawnLocation();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Replicated, Category = "Stats")
	float MaxHealth = 100.0f;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, ReplicatedUsing = OnRep_TargetVitals, Category = "Stats")
	float CurrentHealth = 100.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Replicated, Category = "Stats")
	float MaxArmor = 0.0f;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Replicated, Category = "Stats")
	float CurrentArmor = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Replicated, Category = "Stats")
	float ArmorAbsorptionRate = 0.5f;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, ReplicatedUsing = OnRep_TargetVitals, Category = "Stats")
	bool bIsDead = false;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, ReplicatedUsing = OnRep_TargetVitals, Category = "Stats")
	int32 TotalHitCount = 0;

	UFUNCTION()
	void OnRep_TargetVitals();

	UPROPERTY(BlueprintAssignable, Category = "CCB|Target")
	FCCB_OnTargetHitDelegate OnTargetHit;

	UPROPERTY(BlueprintAssignable, Category = "CCB|Target")
	FCCB_OnTargetResetDelegate OnTargetReset;

private:
	void HideDamageNumber();

	double AccumulatedMovementTimeSeconds = 0.0;
	float CachedLastDamage = 0.0f;
	FTimerHandle DamageNumberTimerHandle;

	UPROPERTY(Transient)
	TObjectPtr<UCCB_CombatStatusWidget> StatusWidget;
};
