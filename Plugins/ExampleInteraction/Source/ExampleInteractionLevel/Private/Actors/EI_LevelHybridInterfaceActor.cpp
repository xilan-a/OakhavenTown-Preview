// Copyright Epic Games, Inc. All Rights Reserved.

#include "Actors/EI_LevelHybridInterfaceActor.h"
#include "Components/EI_InteractableComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Utils/EI_LevelFontUtils.h"
#include "UObject/ConstructorHelpers.h"
#include "Net/UnrealNetwork.h"

AEI_LevelHybridInterfaceActor::AEI_LevelHybridInterfaceActor()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;

	BasePedestalMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BasePedestalMesh"));
	RootComponent = BasePedestalMesh;
	BasePedestalMesh->SetCollisionProfileName(TEXT("BlockAll"));
	BasePedestalMesh->SetRelativeScale3D(FVector(0.8f, 0.8f, 1.0f));

	InteractableComponent = CreateDefaultSubobject<UEI_InteractableComponent>(TEXT("InteractableComponent"));
	InteractableComponent->SetupAttachment(RootComponent);
	InteractableComponent->SetRelativeLocation(FVector(0.0f, 0.0f, 120.0f));

	FEI_InteractableData RealData;
	RealData.DisplayText = FText::FromString(TEXT("Real Component Text"));
	RealData.TooltipText = FText::FromString(TEXT("走近看头顶提示词是否严格显示 Real Component Text（绝不被假接口覆盖）"));
	RealData.InteractionType = EEI_InteractionType::EIT_Press;
	InteractableComponent->InteractableData = RealData;
	InteractableComponent->SetInteractionPriority(10);

	FloatingStatusText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("FloatingStatusText"));
	FloatingStatusText->SetupAttachment(RootComponent);
	FloatingStatusText->SetRelativeLocation(FVector(0.0f, 0.0f, 150.0f));
	FloatingStatusText->SetHorizontalAlignment(EHorizTextAligment::EHTA_Center);
	FloatingStatusText->SetVerticalAlignment(EVerticalTextAligment::EVRTA_TextCenter);
	FloatingStatusText->SetWorldSize(20.0f);
	FloatingStatusText->SetTextRenderColor(FColor::Yellow);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (CubeFinder.Succeeded()) BasePedestalMesh->SetStaticMesh(CubeFinder.Object);
}

void AEI_LevelHybridInterfaceActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AEI_LevelHybridInterfaceActor, bHybridActivated);
}

void AEI_LevelHybridInterfaceActor::OnRep_HybridActivated()
{
	ApplyPedestalVisualColor();
}

void AEI_LevelHybridInterfaceActor::ApplyPedestalVisualColor()
{
	const FLinearColor Color = bHybridActivated ? FLinearColor::Green : FLinearColor(0.75f, 0.55f, 0.10f);
	FEI_LevelFontUtils::ApplyColorToMesh(BasePedestalMesh, Color);
}

void AEI_LevelHybridInterfaceActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	ApplyPedestalVisualColor();
	if (!FloatingStatusText) return;
	FloatingStatusText->SetText(FText::FromString(
		TEXT("E3②_组件+接口防冲突展台 (Hybrid Actor)\n"
			 "【怎么操作】我同时挂载了「真实交互组件」和「返回假名字的C++接口」。走近看我头顶弹窗显示哪个名字，并按 [E]\n"
			 "【预期结果】检测与提示阶段真实组件优先（不生成 AutoBridge，严格显示 Real Component Text）；按 [E] 后全端同步变绿（组件会正常回调 Owner 接口执行通知）！")));
	FEI_LevelFontUtils::ApplyChineseFont(FloatingStatusText, 20.0f);
}

void AEI_LevelHybridInterfaceActor::BeginPlay()
{
	Super::BeginPlay();
	ApplyPedestalVisualColor();

	if (IsValid(InteractableComponent))
	{
		InteractableComponent->OnInteractWithTriggerNative.AddWeakLambda(
			this,
			[this](UEI_InteractorComponent*, UEI_InteractableComponent*, bool, EEI_InteractionTriggerType TriggerType, FGameplayTag)
			{
				if (TriggerType == EEI_InteractionTriggerType::EITT_TimedFail || TriggerType == EEI_InteractionTriggerType::EITT_MashFail) return;
				if (!HasAuthority()) return;
				bHybridActivated = true;
				ApplyPedestalVisualColor();
				ForceNetUpdate();
			});
	}

	if (!FloatingStatusText) return;
	FloatingStatusText->SetText(FText::FromString(
		TEXT("E3②_组件+接口防冲突展台 (Hybrid Actor)\n"
			 "【怎么操作】我同时挂载了「真实交互组件」和「返回假名字的C++接口」。走近看我头顶弹窗显示哪个名字，并按 [E]\n"
			 "【预期结果】检测与提示阶段真实组件优先（不生成 AutoBridge，严格显示 Real Component Text）；按 [E] 后全端同步变绿（组件会正常回调 Owner 接口执行通知）！")));
	FEI_LevelFontUtils::ApplyChineseFont(FloatingStatusText, 20.0f);
}

FEI_InteractableData AEI_LevelHybridInterfaceActor::EI_GetInteractionData_Implementation() const
{
	bInterfaceMethodCalled = true;
	FEI_InteractableData FakeData;
	FakeData.DisplayText = FText::FromString(TEXT("Interface Fake Text"));
	FakeData.TooltipText = FText::FromString(TEXT("Fake Interface Text - Should NOT be shown"));
	FakeData.InteractionType = EEI_InteractionType::EIT_Press;
	return FakeData;
}

bool AEI_LevelHybridInterfaceActor::EI_CanInteractWith_Implementation(UEI_InteractorComponent* Interactor) const
{
	bInterfaceMethodCalled = true;
	return true;
}

void AEI_LevelHybridInterfaceActor::EI_ExecuteInteraction_Implementation(UEI_InteractorComponent* Interactor, bool bIsLocal, EEI_InteractionTriggerType TriggerType)
{
	bInterfaceMethodCalled = true;
}

int32 AEI_LevelHybridInterfaceActor::EI_GetInteractablePriority_Implementation() const
{
	bInterfaceMethodCalled = true;
	return 1;
}

bool AEI_LevelHybridInterfaceActor::EI_IsInteractableActive_Implementation() const
{
	bInterfaceMethodCalled = true;
	return true;
}
