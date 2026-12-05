// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Types/MGC_ShooterTypes.h"
#include "MGC_ShooterProjectile.generated.h"

class USphereComponent;
class UStaticMeshComponent;
class AMGC_ShooterGameMode;
class APawn;

/**
 * 《射击对决》投射物（RPG 等）：服务器模拟 + 移动复制。
 * 客户端仅看到位置表现；命中/爆炸/伤害全部由服务器裁决后回调 GameMode 处理。
 * 逐帧用射线步进而非碰撞回调，避免高速穿墙。
 */
UCLASS()
class MINIGAMECOLLECTION_API AMGC_ShooterProjectile : public AActor
{
	GENERATED_BODY()

public:
	AMGC_ShooterProjectile();

	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** 服务器初始化（生成后立即调用一次；InShooterPawn 供飞行 sweep 忽略射手自身） */
	void InitProjectile(int32 InOwnerSeat, const FVector& InDir, const FMGC_ShooterWeaponStats& InStats, APawn* InShooterPawn = nullptr);

	int32 GetOwnerSeat() const { return OwnerSeat; }

protected:
	/** 命中：通知 GameMode 处理爆炸结算（中心点、是否直接命中物体表面） */
	void ExplodeAt(const FVector& Center);

	UPROPERTY(VisibleAnywhere, Category = "MGC|Shooter")
	TObjectPtr<USphereComponent> Collision;

	UPROPERTY(VisibleAnywhere, Category = "MGC|Shooter")
	TObjectPtr<UStaticMeshComponent> Visual;

	UPROPERTY(Replicated)
	int32 OwnerSeat = INDEX_NONE;

	UPROPERTY(Replicated)
	FName WeaponId;

	// ---- 以下仅服务器使用（客户端不需要伤害参数；普通成员不复制） ----
	FMGC_ShooterWeaponStats ServerStats;
	FVector Direction = FVector::ForwardVector;
	FVector SpawnLocation = FVector::ZeroVector;
	TWeakObjectPtr<APawn> ShooterPawn; // 射手弱引用：飞行 sweep 忽略自身（Pawn 的 Instigator 通常为空，不能只靠 GetInstigator）
	bool bArmed = false;
	bool bExploded = false;
};
