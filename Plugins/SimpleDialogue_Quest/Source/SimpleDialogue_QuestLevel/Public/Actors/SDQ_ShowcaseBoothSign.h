// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SDQ_ShowcaseBoothSign.generated.h"

class UStaticMeshComponent;
class UTextRenderComponent;

/**
 * SDQ Proving Ground 展区立牌。
 * 纯 C++ 渲染展区说明、标准操作指引与 QA 极限破坏性测试用例。
 */
UCLASS()
class SIMPLEDIALOGUE_QUESTLEVEL_API ASDQ_ShowcaseBoothSign : public AActor
{
	GENERATED_BODY()

public:
	ASDQ_ShowcaseBoothSign();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;

	void ApplyVisualConfig();
	void SetSignContent(const FString& InTitle, const FString& InFeatures, const FString& InSteps, const FString& InQAPoints);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sign")
	FString Title;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sign", meta = (MultiLine = true))
	FString Features;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sign", meta = (MultiLine = true))
	FString Steps;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sign", meta = (MultiLine = true))
	FString QAPoints;

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> BoardMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UTextRenderComponent> SignText;
};
