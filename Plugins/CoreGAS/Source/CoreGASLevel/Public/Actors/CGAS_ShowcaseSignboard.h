// Copyright Cooker. All Rights Reserved.
// [Physical Isolation Showcase Module]

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CGAS_ShowcaseSignboard.generated.h"

class UStaticMeshComponent;
class UTextRenderComponent;

/**
 * 3D 高清中文指示路牌与展区看板
 * 消除豆腐块，展示展区大标题、核心展示机制说明、操作台按键用途提示与快捷键指南。
 */
UCLASS()
class COREGASLEVEL_API ACGAS_ShowcaseSignboard : public AActor
{
	GENERATED_BODY()

public:
	ACGAS_ShowcaseSignboard();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Showcase|Signboard")
	FText SignTitle;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Showcase|Signboard")
	FText SignSubtitle;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Showcase|Signboard", meta = (MultiLine = true))
	FText SignDescription;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Showcase|Signboard")
	FText SignGuide;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Showcase|Signboard")
	FLinearColor ThemeColor = FLinearColor(0.1f, 0.8f, 1.0f);

	/** 动态配置看板内容与主题色 */
	void ConfigureSign(
		const FText& InTitle,
		const FText& InSubtitle,
		const FText& InDesc,
		const FText& InGuide,
		const FLinearColor& InColor);

protected:
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Showcase|Components")
	TObjectPtr<USceneComponent> RootScene;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Showcase|Components")
	TObjectPtr<UStaticMeshComponent> BasePedestal;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Showcase|Components")
	TObjectPtr<UStaticMeshComponent> PillarLeft;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Showcase|Components")
	TObjectPtr<UStaticMeshComponent> PillarRight;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Showcase|Components")
	TObjectPtr<UStaticMeshComponent> BackboardMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Showcase|Components")
	TObjectPtr<UStaticMeshComponent> FrameGlowMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Showcase|Components")
	TObjectPtr<UTextRenderComponent> TitleTextComp;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Showcase|Components")
	TObjectPtr<UTextRenderComponent> SubtitleTextComp;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Showcase|Components")
	TObjectPtr<UTextRenderComponent> DescTextComp;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Showcase|Components")
	TObjectPtr<UTextRenderComponent> GuideTextComp;

private:
	void RefreshAppearance();
};
