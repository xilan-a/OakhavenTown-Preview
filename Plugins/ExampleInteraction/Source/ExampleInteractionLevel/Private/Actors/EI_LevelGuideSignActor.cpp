// Copyright Epic Games, Inc. All Rights Reserved.

#include "Actors/EI_LevelGuideSignActor.h"
#include "Components/TextRenderComponent.h"
#include "Net/UnrealNetwork.h"
#include "Utils/EI_LevelFontUtils.h"

AEI_LevelGuideSignActor::AEI_LevelGuideSignActor()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;

	SignText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("SignText"));
	RootComponent = SignText;
	SignText->SetHorizontalAlignment(EHorizTextAligment::EHTA_Center);
	SignText->SetVerticalAlignment(EVerticalTextAligment::EVRTA_TextCenter);
	SignText->SetWorldSize(28.0f);
	SignText->SetTextRenderColor(FColor::Yellow);
	BannerColor = FColor::Yellow;
	BannerText = FText::FromString(
		TEXT("=== 中央枢纽操作指引 (3A 交互实验室) ===\n"
			 "【按 Tab 键】 : 打开/关闭 全屏控制台（可一键传送至 A~F 六大展区 & 测8项外挂拦截）\n"
			 "【按 V 键】   : 切换 第三人称（按角色朝向检测） / 第一人称（按准星瞄准检测）\n"
			 "【鼠标滚轮】  : 在 E1 四合一战术箱前滚动，可切换 4 种不同交互动作\n"
			 "【按 E / F 键】: 触发交互（看清展台提示是「点按1下」「按住不放」「连续狂按」还是「按两下刹停」）\n"
			 "【头顶球颜色】: 洋红=待测试 | 青色=转身对齐 | 黄色=前摇 | 蓝色=读条中 | 绿色=成功 | 红色=失败 | 灰色=冷却中")
	);
	SignText->SetText(BannerText);
}

void AEI_LevelGuideSignActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AEI_LevelGuideSignActor, BannerText);
	DOREPLIFETIME(AEI_LevelGuideSignActor, BannerColor);
	DOREPLIFETIME(AEI_LevelGuideSignActor, BannerWorldSize);
}

void AEI_LevelGuideSignActor::SetBannerInfo(const FText& InText, FColor InColor, float InWorldSize)
{
	BannerText = InText;
	BannerColor = InColor;
	if (InWorldSize > 0.0f) BannerWorldSize = InWorldSize;
	if (!SignText) return;
	SignText->SetText(BannerText);
	SignText->SetTextRenderColor(BannerColor);
	FEI_LevelFontUtils::ApplyChineseFont(SignText, BannerWorldSize);
}

void AEI_LevelGuideSignActor::OnRep_SignData()
{
	if (!SignText) return;
	SignText->SetText(BannerText);
	SignText->SetTextRenderColor(BannerColor);
	FEI_LevelFontUtils::ApplyChineseFont(SignText, BannerWorldSize);
}

void AEI_LevelGuideSignActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	if (!SignText) return;
	SignText->SetText(BannerText);
	SignText->SetTextRenderColor(BannerColor);
	FEI_LevelFontUtils::ApplyChineseFont(SignText, BannerWorldSize);
}

void AEI_LevelGuideSignActor::BeginPlay()
{
	Super::BeginPlay();
	if (!SignText) return;
	SignText->SetText(BannerText);
	SignText->SetTextRenderColor(BannerColor);
	FEI_LevelFontUtils::ApplyChineseFont(SignText, BannerWorldSize);
}

