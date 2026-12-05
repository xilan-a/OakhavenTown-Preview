// Copyright Cooker. All Rights Reserved.
// [Physical Isolation Showcase Module]

#include "Actors/CGAS_ShowcaseConsole.h"
#include "Net/UnrealNetwork.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Components/BoxComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"
#include "Utils/CGAS_ShowcaseFontUtils.h"

ACGAS_ShowcaseConsole::ACGAS_ShowcaseConsole()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	bAlwaysRelevant = true;

	RootScene = CreateDefaultSubobject<USceneComponent>(TEXT("RootScene"));
	SetRootComponent(RootScene);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMeshObj(TEXT("/Engine/BasicShapes/Cube.Cube"));
	UStaticMesh* CubeMesh = CubeMeshObj.Succeeded() ? CubeMeshObj.Object : nullptr;

	DeskMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("DeskMesh"));
	DeskMesh->SetupAttachment(RootScene);
	if (CubeMesh) DeskMesh->SetStaticMesh(CubeMesh);
	DeskMesh->SetRelativeLocation(FVector(0.f, 0.f, 45.f));
	DeskMesh->SetRelativeScale3D(FVector(0.8f, 2.2f, 0.9f));
	DeskMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	DeskMesh->SetCollisionResponseToAllChannels(ECR_Block);

	LedIndicatorMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("LedIndicatorMesh"));
	LedIndicatorMesh->SetupAttachment(RootScene);
	if (CubeMesh) LedIndicatorMesh->SetStaticMesh(CubeMesh);
	LedIndicatorMesh->SetRelativeLocation(FVector(38.f, 0.f, 91.f));
	LedIndicatorMesh->SetRelativeScale3D(FVector(0.04f, 2.18f, 0.04f));
	LedIndicatorMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	ScreenBackboardMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ScreenBackboardMesh"));
	ScreenBackboardMesh->SetupAttachment(RootScene);
	if (CubeMesh) ScreenBackboardMesh->SetStaticMesh(CubeMesh);
	ScreenBackboardMesh->SetRelativeLocation(FVector(-35.f, 0.f, 175.f));
	ScreenBackboardMesh->SetRelativeScale3D(FVector(0.08f, 3.2f, 1.6f));
	ScreenBackboardMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	ScreenBackboardMesh->SetCollisionResponseToAllChannels(ECR_Block);

	TitleTextComp = CreateDefaultSubobject<UTextRenderComponent>(TEXT("TitleTextComp"));
	TitleTextComp->SetupAttachment(RootScene);
	TitleTextComp->SetRelativeLocation(FVector(-28.f, 0.f, 225.f));
	TitleTextComp->SetRelativeRotation(FRotator::ZeroRotator);
	TitleTextComp->SetHorizontalAlignment(EHTA_Center);
	TitleTextComp->SetWorldSize(24.f);
	TitleTextComp->SetTextRenderColor(FColor::Cyan);

	// 关键修复：将 ScreenLogTextComp 的 Y 坐标设为 0.f（与 TitleTextComp 居中对齐），消除右偏错位！
	ScreenLogTextComp = CreateDefaultSubobject<UTextRenderComponent>(TEXT("ScreenLogTextComp"));
	ScreenLogTextComp->SetupAttachment(RootScene);
	ScreenLogTextComp->SetRelativeLocation(FVector(-28.f, 0.f, 195.f));
	ScreenLogTextComp->SetRelativeRotation(FRotator::ZeroRotator);
	ScreenLogTextComp->SetHorizontalAlignment(EHTA_Center);
	ScreenLogTextComp->SetWorldSize(17.f);
	ScreenLogTextComp->SetTextRenderColor(FColor::White);

	InteractionZone = CreateDefaultSubobject<UBoxComponent>(TEXT("InteractionZone"));
	InteractionZone->SetupAttachment(RootScene);
	InteractionZone->SetBoxExtent(FVector(150.f, 180.f, 100.f));
	InteractionZone->SetRelativeLocation(FVector(60.f, 0.f, 90.f));
	InteractionZone->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	InteractionZone->SetCollisionResponseToAllChannels(ECR_Ignore);
	InteractionZone->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);

	ConsoleTitle = FText::FromString(TEXT("交互总控台"));
	ConsoleSubtitle = FText::FromString(TEXT("就绪 - 请选择测试功能"));
}

void ACGAS_ShowcaseConsole::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(ACGAS_ShowcaseConsole, ConsoleTitle);
	DOREPLIFETIME(ACGAS_ShowcaseConsole, ConsoleSubtitle);
	DOREPLIFETIME(ACGAS_ShowcaseConsole, ReplicatedButtons);
	DOREPLIFETIME(ACGAS_ShowcaseConsole, ReplicatedScreenOutput);
	DOREPLIFETIME(ACGAS_ShowcaseConsole, ReplicatedScreenColor);
}

void ACGAS_ShowcaseConsole::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

	TitleTextComp->SetRelativeLocation(FVector(-28.f, 0.f, 225.f));
	ScreenLogTextComp->SetRelativeLocation(FVector(-28.f, 0.f, 195.f));

	FCGAS_ShowcaseFontUtils::ApplyChineseFont(TitleTextComp, 24.f, EHTA_Center, EVRTA_TextCenter);
	FCGAS_ShowcaseFontUtils::ApplyChineseFont(ScreenLogTextComp, 17.f, EHTA_Center, EVRTA_TextTop);

	if (TitleTextComp && !ConsoleTitle.IsEmpty()) TitleTextComp->SetText(ConsoleTitle);
	if (!ConsoleSubtitle.IsEmpty()) SetScreenOutput(ConsoleSubtitle.ToString(), FLinearColor(0.7f, 0.85f, 1.0f));
}

void ACGAS_ShowcaseConsole::BeginPlay()
{
	Super::BeginPlay();

	TitleTextComp->SetRelativeLocation(FVector(-28.f, 0.f, 225.f));
	ScreenLogTextComp->SetRelativeLocation(FVector(-28.f, 0.f, 195.f));

	FCGAS_ShowcaseFontUtils::ApplyChineseFont(TitleTextComp, 24.f, EHTA_Center, EVRTA_TextCenter);
	FCGAS_ShowcaseFontUtils::ApplyChineseFont(ScreenLogTextComp, 17.f, EHTA_Center, EVRTA_TextTop);

	UMaterialInterface* BaseMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	if (BaseMat)
	{
		if (DeskMesh)
		{
			UMaterialInstanceDynamic* DeskDynMat = UMaterialInstanceDynamic::Create(BaseMat, this);
			if (DeskDynMat)
			{
				DeskDynMat->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.06f, 0.08f, 0.12f));
				DeskMesh->SetMaterial(0, DeskDynMat);
			}
		}

		if (ScreenBackboardMesh)
		{
			UMaterialInstanceDynamic* ScreenDynMat = UMaterialInstanceDynamic::Create(BaseMat, this);
			if (ScreenDynMat)
			{
				ScreenDynMat->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.02f, 0.03f, 0.06f));
				ScreenBackboardMesh->SetMaterial(0, ScreenDynMat);
			}
		}

		if (LedIndicatorMesh)
		{
			UMaterialInstanceDynamic* LedDynMat = UMaterialInstanceDynamic::Create(BaseMat, this);
			if (LedDynMat)
			{
				LedDynMat->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.0f, 0.85f, 1.0f));
				LedIndicatorMesh->SetMaterial(0, LedDynMat);
			}
		}
	}

	if (!ConsoleTitle.IsEmpty()) TitleTextComp->SetText(ConsoleTitle);
	if (!ReplicatedScreenOutput.IsEmpty())
	{
		OnRep_ScreenOutput();
	}
	else if (!ConsoleSubtitle.IsEmpty())
	{
		SetScreenOutput(ConsoleSubtitle.ToString(), FLinearColor(0.7f, 0.85f, 1.0f));
	}

	if (!HasAuthority() && ReplicatedButtons.Num() > 0 && ButtonMeshes.IsEmpty())
	{
		RebuildButtonVisuals();
	}
}

void ACGAS_ShowcaseConsole::OnRep_ConsoleConfig()
{
	if (TitleTextComp && !ConsoleTitle.IsEmpty()) TitleTextComp->SetText(ConsoleTitle);
	if (!ConsoleSubtitle.IsEmpty() && ReplicatedScreenOutput.IsEmpty())
	{
		if (ScreenLogTextComp)
		{
			ScreenLogTextComp->SetText(ConsoleSubtitle);
			ScreenLogTextComp->SetTextRenderColor(FLinearColor(0.8f, 0.9f, 1.0f).ToFColor(true));
		}
	}
	RebuildButtonVisuals();
}

void ACGAS_ShowcaseConsole::OnRep_ScreenOutput()
{
	if (!ScreenLogTextComp) return;
	ScreenLogTextComp->SetText(FText::FromString(ReplicatedScreenOutput));
	ScreenLogTextComp->SetTextRenderColor(ReplicatedScreenColor.ToFColor(true));
}

void ACGAS_ShowcaseConsole::ConfigureButtons(
	const FText& InTitle,
	const FText& InSubtitle,
	const TArray<FCGAS_ConsoleButtonDef>& InButtons)
{
	ConsoleTitle = InTitle;
	ConsoleSubtitle = InSubtitle;
	ButtonDefs = InButtons;

	ReplicatedButtons.Reset(ButtonDefs.Num());
	for (const FCGAS_ConsoleButtonDef& Def : ButtonDefs)
	{
		FCGAS_ReplicatedConsoleButton RepBtn;
		RepBtn.ButtonLabel = Def.ButtonLabel;
		RepBtn.Tooltip = Def.Tooltip;
		RepBtn.ButtonColor = Def.ButtonColor;
		RepBtn.CommandId = Def.CommandId;
		RepBtn.CommandParam = Def.CommandParam;
		ReplicatedButtons.Add(RepBtn);
	}

	if (TitleTextComp) TitleTextComp->SetText(InTitle);
	SetScreenOutput(InSubtitle.ToString(), FLinearColor(0.8f, 0.9f, 1.0f));

	RebuildButtonVisuals();
}

void ACGAS_ShowcaseConsole::RebuildButtonVisuals()
{
	for (UStaticMeshComponent* OldBtn : ButtonMeshes)
	{
		if (OldBtn) OldBtn->DestroyComponent();
	}
	for (UTextRenderComponent* OldLbl : ButtonLabels)
	{
		if (OldLbl)
		{
			// [P2-34 Fix] 同步销毁 ApplyChineseFont 动态绑定的 <Name>_3DWidget，杜绝重建后残影叠字与组件泄漏
			FCGAS_ShowcaseFontUtils::DestroyChineseFontWidget(OldLbl);
			OldLbl->DestroyComponent();
		}
	}
	ButtonMeshes.Empty();
	ButtonLabels.Empty();

	const int32 NumBtns = ReplicatedButtons.Num();
	if (NumBtns == 0) return;

	UStaticMesh* CylinderMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	const float TotalSpanY = FMath::Min(180.f, (NumBtns - 1) * 42.f);
	const float StartY = -TotalSpanY * 0.5f;
	const float StepY = (NumBtns > 1) ? (TotalSpanY / (NumBtns - 1)) : 0.f;

	UMaterialInterface* BaseMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));

	for (int32 i = 0; i < NumBtns; ++i)
	{
		const float PosY = StartY + i * StepY;
		const FCGAS_ReplicatedConsoleButton& BtnCfg = ReplicatedButtons[i];

		UStaticMeshComponent* BtnComp = NewObject<UStaticMeshComponent>(this);
		BtnComp->SetupAttachment(RootScene);
		if (CylinderMesh) BtnComp->SetStaticMesh(CylinderMesh);
		BtnComp->SetRelativeLocation(FVector(15.f, PosY, 95.f));
		BtnComp->SetRelativeScale3D(FVector(0.25f, 0.25f, 0.12f));
		BtnComp->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		BtnComp->SetCollisionResponseToAllChannels(ECR_Block);
		BtnComp->ComponentTags.Add(FName(*FString::Printf(TEXT("ShowcaseBtn_%d"), i)));
		BtnComp->RegisterComponent();

		if (BaseMat)
		{
			UMaterialInstanceDynamic* DynMat = UMaterialInstanceDynamic::Create(BaseMat, this);
			if (DynMat)
			{
				DynMat->SetVectorParameterValue(TEXT("Color"), BtnCfg.ButtonColor);
				BtnComp->SetMaterial(0, DynMat);
			}
		}
		ButtonMeshes.Add(BtnComp);

		UTextRenderComponent* LblComp = NewObject<UTextRenderComponent>(this);
		LblComp->SetupAttachment(RootScene);
		LblComp->SetRelativeLocation(FVector(28.f, PosY, 98.f));
		LblComp->SetRelativeRotation(FRotator(40.f, 0.f, 0.f));
		LblComp->SetHorizontalAlignment(EHTA_Center);
		LblComp->SetWorldSize(15.f);
		LblComp->SetTextRenderColor(BtnCfg.ButtonColor.ToFColor(true));
		LblComp->SetText(BtnCfg.ButtonLabel);
		LblComp->RegisterComponent();
		FCGAS_ShowcaseFontUtils::ApplyChineseFont(LblComp, 15.f, EHTA_Center, EVRTA_TextCenter);
		ButtonLabels.Add(LblComp);
	}
}

int32 ACGAS_ShowcaseConsole::GetButtonIndexAtHit(const FHitResult& HitResult) const
{
	UPrimitiveComponent* HitComp = HitResult.GetComponent();
	if (!HitComp) return INDEX_NONE;

	const int32 NumButtons = GetButtonCount();
	// 1. 直接命中具体按钮圆柱网格组件
	for (int32 i = 0; i < ButtonMeshes.Num(); ++i)
	{
		if (ButtonMeshes[i] == HitComp && i < NumButtons) return i;
	}

	// 2. 命中台面或背板时，计算与各按钮的最近距离（空间容差 50cm）
	if (ButtonMeshes.Num() > 0)
	{
		int32 ClosestIdx = INDEX_NONE;
		float MinDistSq = FMath::Square(50.f);

		for (int32 i = 0; i < ButtonMeshes.Num(); ++i)
		{
			if (!ButtonMeshes[i] || i >= NumButtons) continue;
			const float DistSq = FVector::DistSquared(HitResult.ImpactPoint, ButtonMeshes[i]->GetComponentLocation());
			if (DistSq < MinDistSq)
			{
				MinDistSq = DistSq;
				ClosestIdx = i;
			}
		}

		if (ClosestIdx != INDEX_NONE) return ClosestIdx;
	}

	return INDEX_NONE;
}

bool ACGAS_ShowcaseConsole::GetButtonCommandAtHit(const FHitResult& HitResult, FName& OutCommandId, float& OutParam, FText& OutLabel) const
{
	OutCommandId = NAME_None;
	OutParam = 0.0f;
	OutLabel = FText::GetEmpty();

	int32 TargetIdx = GetButtonIndexAtHit(HitResult);
	if (TargetIdx == INDEX_NONE && ReplicatedButtons.Num() > 0)
	{
		TargetIdx = 0;
	}
	if (!ReplicatedButtons.IsValidIndex(TargetIdx)) return false;

	OutCommandId = ReplicatedButtons[TargetIdx].CommandId;
	OutParam = ReplicatedButtons[TargetIdx].CommandParam;
	OutLabel = ReplicatedButtons[TargetIdx].ButtonLabel;
	return !OutCommandId.IsNone();
}

bool ACGAS_ShowcaseConsole::TriggerButtonByHit(const FHitResult& HitResult, FText& OutTriggeredLabel)
{
	if (!HasAuthority()) return false;

	const int32 TargetIdx = GetButtonIndexAtHit(HitResult);
	if (TargetIdx != INDEX_NONE && ButtonDefs.IsValidIndex(TargetIdx))
	{
		OutTriggeredLabel = ButtonDefs[TargetIdx].ButtonLabel;
		TriggerButtonByIndex(TargetIdx);
		return true;
	}

	// 容错降级：若命中控制台整体但距离所有按钮都较远，默认触发第 0 项主测试按钮
	if (ButtonDefs.Num() > 0)
	{
		OutTriggeredLabel = ButtonDefs[0].ButtonLabel;
		TriggerButtonByIndex(0);
		return true;
	}

	return false;
}

bool ACGAS_ShowcaseConsole::TriggerButtonByComponent(UPrimitiveComponent* HitComponent, FText& OutTriggeredLabel)
{
	if (!HasAuthority()) return false;
	if (!HitComponent) return false;

	for (int32 i = 0; i < ButtonMeshes.Num(); ++i)
	{
		if (ButtonMeshes[i] == HitComponent && ButtonDefs.IsValidIndex(i))
		{
			OutTriggeredLabel = ButtonDefs[i].ButtonLabel;
			TriggerButtonByIndex(i);
			return true;
		}
	}

	// 容错降级：若玩家命中台面或屏幕，默认触发第 0 项主测试按钮
	if (ButtonDefs.Num() > 0)
	{
		OutTriggeredLabel = ButtonDefs[0].ButtonLabel;
		TriggerButtonByIndex(0);
		return true;
	}

	return false;
}

void ACGAS_ShowcaseConsole::TriggerButtonByIndex(int32 ButtonIndex)
{
	if (!HasAuthority()) return;
	if (!ButtonDefs.IsValidIndex(ButtonIndex)) return;

	if (LedIndicatorMesh)
	{
		if (UMaterialInstanceDynamic* LedMat = Cast<UMaterialInstanceDynamic>(LedIndicatorMesh->GetMaterial(0)))
		{
			LedMat->SetVectorParameterValue(TEXT("Color"), ButtonDefs[ButtonIndex].ButtonColor);
		}
	}

	if (ButtonDefs[ButtonIndex].OnPressed)
	{
		ButtonDefs[ButtonIndex].OnPressed();
	}
}

bool ACGAS_ShowcaseConsole::GetButtonInfo(int32 ButtonIndex, FText& OutLabel, FText& OutTooltip) const
{
	if (ButtonDefs.IsValidIndex(ButtonIndex))
	{
		OutLabel = ButtonDefs[ButtonIndex].ButtonLabel;
		OutTooltip = ButtonDefs[ButtonIndex].Tooltip;
		return true;
	}
	if (ReplicatedButtons.IsValidIndex(ButtonIndex))
	{
		OutLabel = ReplicatedButtons[ButtonIndex].ButtonLabel;
		OutTooltip = ReplicatedButtons[ButtonIndex].Tooltip;
		return true;
	}
	return false;
}

void ACGAS_ShowcaseConsole::SetScreenOutput(const FString& InOutputText, FLinearColor TextColor)
{
	if (HasAuthority())
	{
		ReplicatedScreenOutput = InOutputText;
		ReplicatedScreenColor = TextColor;
	}
	if (!ScreenLogTextComp) return;
	ScreenLogTextComp->SetText(FText::FromString(InOutputText));
	ScreenLogTextComp->SetTextRenderColor(TextColor.ToFColor(true));
}
