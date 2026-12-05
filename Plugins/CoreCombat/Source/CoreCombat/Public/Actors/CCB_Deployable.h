// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GenericTeamAgentInterface.h"
#include "GameplayTagContainer.h"
#include "Components/CCB_DeployableIntegrity.h"
#include "Ports/CCB_PortVersions.h"
#include "Ports/CCB_PortB_Damage.h"
#include "CCB_Deployable.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnCCBDeployableArmed);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnCCBDeployableInteraction, FName, InteractionType, AActor*, Instigator);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnCCBDeployableDetonated, AActor*, Instigator);

/**
 * 部署物基础 Actor (WP5.6)
 * 支持队伍识别、结构耐久、布防延时、生命期计时与交互拆除/回收/黑入
 */
UCLASS(Abstract, BlueprintType, Blueprintable)
class CORECOMBAT_API ACCB_Deployable : public AActor, public IGenericTeamAgentInterface, public ICCB_DamageReceiver
{
	GENERATED_BODY()

public:
	ACCB_Deployable();

	// ICCB_DamageReceiver (Port B)
	virtual int32 GetPortVersion() const override { return CCB_Ports::PortB_Damage_Version; }
	virtual FCCB_DamageResult ReceiveDamage(const FCCB_DamagePacket& Packet) override;

	// AActor TakeDamage fallback
	virtual float TakeDamage(float DamageAmount, struct FDamageEvent const& DamageEvent, class AController* EventInstigator, AActor* DamageCauser) override;

	/** 部署物结构完整度组件 (C++ 构造函数以 CreateDefaultSubobject 创建) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CCB|Deployable|Components")
	TObjectPtr<UCCB_DeployableIntegrity> IntegrityComponent;

	/** 部署物类型标识 (必须带 Categories="CoreCombat.Deployable") */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Deployable|Identity", meta = (Categories = "CoreCombat.Deployable"))
	FGameplayTag DeployableTypeTag;

	/** 最大允许交互距离 (cm，0 = 不限制距离) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Deployable|Interaction", meta = (ClampMin = "0.0", Units = "cm"))
	float MaxInteractionDistance = 300.0f;

	/** 布防所需延时 (秒) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Deployable|Timing")
	float ArmingTimeSeconds = 1.5f;

	/** 部署物生命期 (秒，0 = 无限) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Deployable|Timing")
	float LifespanSeconds = 0.0f;

	/** 所有者阵亡/离线时是否自动清理销毁 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Deployable|Lifecycle")
	bool bDestroyOnOwnerDeath = true;

	/** 每个所有者最大存活数量上限 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Deployable|Lifecycle")
	int32 MaxAllowedPerOwner = 2;

	/** 是否已完成布防生效 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, ReplicatedUsing = OnRep_IsArmed, Category = "CCB|Deployable|State")
	bool bIsArmed = false;

	/** 所属队伍 ID */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Replicated, Category = "CCB|Deployable|Team")
	FGenericTeamId TeamId = FGenericTeamId::NoTeam;

	/** 部署者弱引用 */
	UPROPERTY(BlueprintReadOnly, Category = "CCB|Deployable|Lifecycle")
	TWeakObjectPtr<AActor> OwnerActor;

public:
	// IGenericTeamAgentInterface
	virtual void SetGenericTeamId(const FGenericTeamId& InTeamID) override { TeamId = InTeamID; }
	virtual FGenericTeamId GetGenericTeamId() const override { return TeamId; }

	/** 交互: 拆除请求 */
	UFUNCTION(BlueprintCallable, Category = "CCB|Deployable|Interaction")
	virtual bool RequestDisarm(AActor* InInstigator);

	/** 交互: 回收请求 */
	UFUNCTION(BlueprintCallable, Category = "CCB|Deployable|Interaction")
	virtual bool RequestRetrieve(AActor* InInstigator);

	/** 交互: 黑入切换队伍 */
	UFUNCTION(BlueprintCallable, Category = "CCB|Deployable|Interaction")
	virtual bool RequestHack(AActor* InInstigator, uint8 NewTeamId);

	/** 遥控引爆 (C4 等) */
	UFUNCTION(BlueprintCallable, Category = "CCB|Deployable|Interaction")
	virtual bool RequestRemoteDetonate(AActor* InInstigator);

	/** 主动触发引爆/生效 */
	UFUNCTION(BlueprintCallable, Category = "CCB|Deployable|Actions")
	virtual void TriggerDetonation(AActor* InInstigator);

public:
	UPROPERTY(BlueprintAssignable, Category = "CCB|Deployable|Events")
	FOnCCBDeployableArmed OnDeployableArmed;

	UPROPERTY(BlueprintAssignable, Category = "CCB|Deployable|Events")
	FOnCCBDeployableInteraction OnDeployableInteraction;

	UPROPERTY(BlueprintAssignable, Category = "CCB|Deployable|Events")
	FOnCCBDeployableDetonated OnDeployableDetonated;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION()
	virtual void OnRep_IsArmed();

	UFUNCTION()
	virtual void HandleIntegrityDestroyed(AActor* InInstigator);

private:
	bool IsOperationalForInteraction() const;
	bool IsActorOwnerOrAlly(const AActor* Candidate) const;
	bool IsActorWithinInteractionRange(const AActor* Candidate) const;
	void EnforceMaxAllowedPerOwner();

	float ElapsedArmingSeconds = 0.0f;
	float ElapsedLifespanSeconds = 0.0f;
	bool bHasDetonated = false;
	TWeakObjectPtr<class UCCB_StateTagsComponent> CachedOwnerStateTags;
};
