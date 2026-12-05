// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "MGC_FloatingTextActor.generated.h"

class UTextRenderComponent;
class UWorld;

/**
 * 世界空间浮动提示文字（纯本地表现，bReplicates=false）：
 * 生成后以 RiseSpeed 上浮，生命末段文字颜色向暗色（黑）插值模拟淡出，
 * LifeSeconds 到期自动 Destroy。
 */
UCLASS()
class MINIGAMECOLLECTION_API AMGC_FloatingTextActor : public AActor
{
	GENERATED_BODY()

public:
	AMGC_FloatingTextActor();

	virtual void Tick(float DeltaSeconds) override;

	UFUNCTION(BlueprintCallable, Category = "MGC|Feedback", meta = (WorldContext = "World"))
	static AMGC_FloatingTextActor* SpawnFloatingText(UWorld* World, const FVector& Location, const FText& Text, const FLinearColor& Color = FLinearColor::White, float LifeSeconds = 1.2f, float RiseSpeed = 60.f, float WorldSize = 6.f);

	void InitFloatingText(const FText& InText, const FLinearColor& InColor, float InLifeSeconds, float InRiseSpeed, float InWorldSize);

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|Feedback")
	TObjectPtr<UTextRenderComponent> TextRender;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Feedback", meta = (ClampMin = "0.0", ClampMax = "0.9"))
	float FadeFraction = 0.35f;

private:
	float LifeElapsed = 0.f;
	float LifeSeconds = 1.2f;
	float RiseSpeed = 60.f;
	FLinearColor BaseColor = FLinearColor::White;
};
