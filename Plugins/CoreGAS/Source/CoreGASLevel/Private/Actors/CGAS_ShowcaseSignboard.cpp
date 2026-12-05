// Copyright Cooker. All Rights Reserved.
// [Physical Isolation Showcase Module]

#include "Actors/CGAS_ShowcaseSignboard.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"
#include "Utils/CGAS_ShowcaseFontUtils.h"

ACGAS_ShowcaseSignboard::ACGAS_ShowcaseSignboard()
{
	PrimaryActorTick.bCanEverTick = false;

	RootScene = CreateDefaultSubobject<USceneComponent>(TEXT("RootScene"));
	SetRootComponent(RootScene);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMeshObj(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderMeshObj(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	UStaticMesh* CubeMesh = CubeMeshObj.Succeeded() ? CubeMeshObj.Object : nullptr;
	UStaticMesh* CylinderMesh = CylinderMeshObj.Succeeded() ? CylinderMeshObj.Object : nullptr;

	// 底座基台
	BasePedestal = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BasePedestal"));
	BasePedestal->SetupAttachment(RootScene);
	BasePedestal->SetStaticMesh(CubeMesh);
	BasePedestal->SetRelativeLocation(FVector(0.f, 0.f, 6.f));
	BasePedestal->SetRelativeScale3D(FVector(0.6f, 5.0f, 0.12f));
	BasePedestal->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	BasePedestal->SetCollisionResponseToAllChannels(ECR_Block);

	// 双立柱支撑臂
	PillarLeft = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PillarLeft"));
	PillarLeft->SetupAttachment(RootScene);
	PillarLeft->SetStaticMesh(CylinderMesh);
	PillarLeft->SetRelativeLocation(FVector(0.f, -210.f, 120.f));
	PillarLeft->SetRelativeScale3D(FVector(0.14f, 0.14f, 2.2f));
	PillarLeft->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);

	PillarRight = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PillarRight"));
	PillarRight->SetupAttachment(RootScene);
	PillarRight->SetStaticMesh(CylinderMesh);
	PillarRight->SetRelativeLocation(FVector(0.f, 210.f, 120.f));
	PillarRight->SetRelativeScale3D(FVector(0.14f, 0.14f, 2.2f));
	PillarRight->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);

	// 主屏幕背板 (扩大至宽 480cm, 高 280cm，Z: 90 ~ 370，中心 Z=230)
	BackboardMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BackboardMesh"));
	BackboardMesh->SetupAttachment(RootScene);
	BackboardMesh->SetStaticMesh(CubeMesh);
	BackboardMesh->SetRelativeLocation(FVector(0.f, 0.f, 230.f));
	BackboardMesh->SetRelativeScale3D(FVector(0.08f, 4.8f, 2.8f));
	BackboardMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	BackboardMesh->SetCollisionResponseToAllChannels(ECR_Block);

	// 外边框霓虹发光环
	FrameGlowMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("FrameGlowMesh"));
	FrameGlowMesh->SetupAttachment(RootScene);
	FrameGlowMesh->SetStaticMesh(CubeMesh);
	FrameGlowMesh->SetRelativeLocation(FVector(1.f, 0.f, 230.f));
	FrameGlowMesh->SetRelativeScale3D(FVector(0.05f, 4.9f, 2.9f));
	FrameGlowMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	// 1. 展区大标题 (顶部居中 Y=0, Z=340)
	TitleTextComp = CreateDefaultSubobject<UTextRenderComponent>(TEXT("TitleTextComp"));
	TitleTextComp->SetupAttachment(RootScene);
	TitleTextComp->SetRelativeLocation(FVector(6.f, 0.f, 340.f));
	TitleTextComp->SetRelativeRotation(FRotator::ZeroRotator);
	TitleTextComp->SetHorizontalAlignment(EHTA_Center);
	TitleTextComp->SetWorldSize(28.f);
	TitleTextComp->SetTextRenderColor(FColor::Cyan);

	// 2. 机制副标题 (居中 Y=0, Z=300)
	SubtitleTextComp = CreateDefaultSubobject<UTextRenderComponent>(TEXT("SubtitleTextComp"));
	SubtitleTextComp->SetupAttachment(RootScene);
	SubtitleTextComp->SetRelativeLocation(FVector(6.f, 0.f, 300.f));
	SubtitleTextComp->SetRelativeRotation(FRotator::ZeroRotator);
	SubtitleTextComp->SetHorizontalAlignment(EHTA_Center);
	SubtitleTextComp->SetWorldSize(18.f);
	SubtitleTextComp->SetTextRenderColor(FColor(255, 215, 64));

	// 3. 详细说明正文 (水平坐标同样设为 Y=0.f，由内部 SBox 负责左对齐，彻底杜绝标题与正文错位！Z=272 向下排版)
	DescTextComp = CreateDefaultSubobject<UTextRenderComponent>(TEXT("DescTextComp"));
	DescTextComp->SetupAttachment(RootScene);
	DescTextComp->SetRelativeLocation(FVector(6.f, 0.f, 272.f));
	DescTextComp->SetRelativeRotation(FRotator::ZeroRotator);
	DescTextComp->SetHorizontalAlignment(EHTA_Left);
	DescTextComp->SetWorldSize(16.f);
	DescTextComp->SetTextRenderColor(FColor(235, 245, 255));

	// 4. 底部快捷操作提示 (居中 Y=0, Z=115)
	GuideTextComp = CreateDefaultSubobject<UTextRenderComponent>(TEXT("GuideTextComp"));
	GuideTextComp->SetupAttachment(RootScene);
	GuideTextComp->SetRelativeLocation(FVector(6.f, 0.f, 115.f));
	GuideTextComp->SetRelativeRotation(FRotator::ZeroRotator);
	GuideTextComp->SetHorizontalAlignment(EHTA_Center);
	GuideTextComp->SetWorldSize(17.f);
	GuideTextComp->SetTextRenderColor(FColor(100, 255, 160));

	SignTitle = FText::FromString(TEXT("展区指示看板"));
	SignSubtitle = FText::FromString(TEXT("核心机制展示说明"));
	SignDescription = FText::FromString(TEXT("本展区展示 CoreGAS 系统的核心功能与运行时行为。"));
	SignGuide = FText::FromString(TEXT("【操作】按 [Tab] 打开全屏便携控制台 | [E / 左键] 点击操作台按钮"));
}

void ACGAS_ShowcaseSignboard::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

	TitleTextComp->SetRelativeLocation(FVector(6.f, 0.f, 340.f));
	SubtitleTextComp->SetRelativeLocation(FVector(6.f, 0.f, 300.f));
	DescTextComp->SetRelativeLocation(FVector(6.f, 0.f, 272.f));
	GuideTextComp->SetRelativeLocation(FVector(6.f, 0.f, 115.f));

	FCGAS_ShowcaseFontUtils::ApplyChineseFont(TitleTextComp, 28.f, EHTA_Center, EVRTA_TextCenter);
	FCGAS_ShowcaseFontUtils::ApplyChineseFont(SubtitleTextComp, 18.f, EHTA_Center, EVRTA_TextCenter);
	FCGAS_ShowcaseFontUtils::ApplyChineseFont(DescTextComp, 16.f, EHTA_Left, EVRTA_TextTop);
	FCGAS_ShowcaseFontUtils::ApplyChineseFont(GuideTextComp, 17.f, EHTA_Center, EVRTA_TextCenter);

	RefreshAppearance();
}

void ACGAS_ShowcaseSignboard::BeginPlay()
{
	Super::BeginPlay();

	TitleTextComp->SetRelativeLocation(FVector(6.f, 0.f, 340.f));
	SubtitleTextComp->SetRelativeLocation(FVector(6.f, 0.f, 300.f));
	DescTextComp->SetRelativeLocation(FVector(6.f, 0.f, 272.f));
	GuideTextComp->SetRelativeLocation(FVector(6.f, 0.f, 115.f));

	FCGAS_ShowcaseFontUtils::ApplyChineseFont(TitleTextComp, 28.f, EHTA_Center, EVRTA_TextCenter);
	FCGAS_ShowcaseFontUtils::ApplyChineseFont(SubtitleTextComp, 18.f, EHTA_Center, EVRTA_TextCenter);
	FCGAS_ShowcaseFontUtils::ApplyChineseFont(DescTextComp, 16.f, EHTA_Left, EVRTA_TextTop);
	FCGAS_ShowcaseFontUtils::ApplyChineseFont(GuideTextComp, 17.f, EHTA_Center, EVRTA_TextCenter);

	RefreshAppearance();
}

void ACGAS_ShowcaseSignboard::ConfigureSign(
	const FText& InTitle,
	const FText& InSubtitle,
	const FText& InDesc,
	const FText& InGuide,
	const FLinearColor& InColor)
{
	SignTitle = InTitle;
	SignSubtitle = InSubtitle;
	SignDescription = InDesc;
	SignGuide = InGuide;
	ThemeColor = InColor;

	RefreshAppearance();
}

void ACGAS_ShowcaseSignboard::RefreshAppearance()
{
	if (TitleTextComp)
	{
		TitleTextComp->SetText(SignTitle);
		TitleTextComp->SetTextRenderColor(ThemeColor.ToFColor(true));
	}
	if (SubtitleTextComp)
	{
		SubtitleTextComp->SetText(SignSubtitle);
	}
	if (DescTextComp)
	{
		DescTextComp->SetText(SignDescription);
	}
	if (GuideTextComp)
	{
		GuideTextComp->SetText(SignGuide);
	}

	UMaterialInterface* BasicMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	if (!BasicMat) return;

	if (BackboardMesh)
	{
		UMaterialInstanceDynamic* BackDynMat = UMaterialInstanceDynamic::Create(BasicMat, this);
		if (BackDynMat)
		{
			BackDynMat->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.02f, 0.04f, 0.08f));
			BackboardMesh->SetMaterial(0, BackDynMat);
		}
	}

	if (FrameGlowMesh)
	{
		UMaterialInstanceDynamic* GlowDynMat = UMaterialInstanceDynamic::Create(BasicMat, this);
		if (GlowDynMat)
		{
			GlowDynMat->SetVectorParameterValue(TEXT("Color"), ThemeColor);
			FrameGlowMesh->SetMaterial(0, GlowDynMat);
		}
	}

	if (BasePedestal)
	{
		UMaterialInstanceDynamic* BaseDynMat = UMaterialInstanceDynamic::Create(BasicMat, this);
		if (BaseDynMat)
		{
			BaseDynMat->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.08f, 0.10f, 0.14f));
			BasePedestal->SetMaterial(0, BaseDynMat);
		}
	}

	if (PillarLeft && PillarRight)
	{
		UMaterialInstanceDynamic* PillarDynMat = UMaterialInstanceDynamic::Create(BasicMat, this);
		if (PillarDynMat)
		{
			PillarDynMat->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.10f, 0.12f, 0.16f));
			PillarLeft->SetMaterial(0, PillarDynMat);
			PillarRight->SetMaterial(0, PillarDynMat);
		}
	}
}
