// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "MGC_ShotImpactFlash.generated.h"

class UStaticMeshComponent;
class UWorld;

/**
 * 弹着点短促小球闪光（纯本地表现，bReplicates=false）：
 * 金色小球在命中点快速放大（0.5x → 1.4x），LifeSeconds（默认 0.1s）到期自动 Destroy。
 * 配合曳光弹使用：曳光自枪口出发，本闪光标记弹道终点（墙/命中体）。
 */
UCLASS()
class MINIGAMECOLLECTION_API AMGC_ShotImpactFlash : public AActor
{
	GENERATED_BODY()

public:
	AMGC_ShotImpactFlash();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	/** 静态便捷生成：在 Location 生成一段短促球体闪光（纯本地，不复制） */
	static void SpawnImpactFlash(UWorld* World, const FVector& Location, float LifeSeconds = 0.1f, float Diameter = 14.f);

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|Shooter")
	TObjectPtr<UStaticMeshComponent> SphereVisual;

private:
	float LifeElapsed = 0.f;
	float LifeSeconds = 0.1f;
	float BaseScale = 1.f;
};
