// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "MGC_ChessShatterFxActor.generated.h"

class UStaticMeshComponent;
class UMaterialInterface;

/**
 * 《Wizard Chess 3D》（4 Argon 风格）吃子石雕粉碎物理表现体（纯本地生成，不复制）。
 * 棋子被吃瞬间在原位爆裂为多块受冲击力飞溅的石块，在棋盘上弹跳散落后平滑消散。
 */
UCLASS()
class MINIGAMECOLLECTION_API AMGC_ChessShatterFxActor : public AActor
{
	GENERATED_BODY()

public:
	AMGC_ChessShatterFxActor();

	virtual void Tick(float DeltaSeconds) override;

	/**
	 * 触发碎石迸发
	 * @param AttackDir    进攻方冲锋方向（水平归一化）
	 * @param SquareSize   当前棋盘方格尺寸（用于等比缩放碎石与冲量）
	 * @param PieceMat     被吃棋子的原材质（保持黑白石雕配色一致）
	 */
	void InitShatter(const FVector& AttackDir, float SquareSize, UMaterialInterface* PieceMat);

private:
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> Shards;

	TArray<FVector> InitialScales;
	float Elapsed = 0.f;
	float LifeSpanSeconds = 2.2f;
};
