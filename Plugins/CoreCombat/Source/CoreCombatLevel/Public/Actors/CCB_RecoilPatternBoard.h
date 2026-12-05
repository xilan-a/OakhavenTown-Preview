// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Ports/CCB_PortB_Damage.h"
#include "CCB_RecoilPatternBoard.generated.h"

/**
 * 100m 靶道 Lane 1 后坐力包络与压枪实测高精度画布靶板 (350x350cm)
 */
UCLASS(Blueprintable)
class CORECOMBATLEVEL_API ACCB_RecoilPatternBoard : public AActor, public ICCB_DamageReceiver
{
	GENERATED_BODY()

public:
	ACCB_RecoilPatternBoard();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Board")
	TObjectPtr<UStaticMeshComponent> BoardMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Board")
	TObjectPtr<UTextRenderComponent> StatsText;

	/** 超过多少秒未受击则自动清空上一轮弹孔 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Board")
	float AutoResetIdleSeconds = 3.0f;

	/** 靶板空闲/清空后保留显示的标题（可由 Builder 定制，如 Lane 2 Bloom 散布板） */
	UPROPERTY(ReplicatedUsing = OnRep_BoardTitle, EditAnywhere, BlueprintReadWrite, Category = "Board")
	FText BoardTitle;

	static constexpr int32 MaxRecordedHits = 256;

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual FCCB_DamageResult ReceiveDamage(const FCCB_DamagePacket& Packet) override;
	virtual float TakeDamage(float DamageAmount, struct FDamageEvent const& DamageEvent, class AController* EventInstigator, AActor* DamageCauser) override;

	UFUNCTION(BlueprintCallable, Category = "Board")
	void SetBoardTitle(const FText& NewTitle);

	UFUNCTION()
	void OnRep_BoardTitle();

	UFUNCTION(BlueprintCallable, Category = "Board")
	void ClearBoard();

	UFUNCTION(NetMulticast, Unreliable)
	void MulticastRecordHitPoint(FVector HitPoint);

	int32 GetRecordedHitCount() const { return HitWorldPoints.Num(); }

private:
	TArray<FVector> HitWorldPoints;
	TArray<FVector2D> LocalHitOffsetsCm;
	double LastHitTimestamp = -1.0;

	void UpdateStatsDisplay();
	void RedrawTrajectory();
};
