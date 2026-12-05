// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "EI_LevelGuideSignActor.generated.h"

class UTextRenderComponent;

UCLASS()
class EXAMPLEINTERACTIONLEVEL_API AEI_LevelGuideSignActor : public AActor
{
	GENERATED_BODY()

public:
	AEI_LevelGuideSignActor();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Sign")
	TObjectPtr<UTextRenderComponent> SignText;

	UPROPERTY(ReplicatedUsing = OnRep_SignData, BlueprintReadOnly, Category = "Sign")
	FText BannerText;

	UPROPERTY(ReplicatedUsing = OnRep_SignData, BlueprintReadOnly, Category = "Sign")
	FColor BannerColor = FColor::Yellow;

	UPROPERTY(ReplicatedUsing = OnRep_SignData, EditAnywhere, BlueprintReadWrite, Category = "Sign")
	float BannerWorldSize = 28.0f;

	UFUNCTION(BlueprintCallable, Category = "Sign")
	void SetBannerInfo(const FText& InText, FColor InColor, float InWorldSize = -1.0f);

	UFUNCTION()
	void OnRep_SignData();
};
