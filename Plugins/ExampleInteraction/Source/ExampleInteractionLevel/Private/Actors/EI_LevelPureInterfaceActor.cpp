// Copyright Epic Games, Inc. All Rights Reserved.

#include "Actors/EI_LevelPureInterfaceActor.h"
#include "Components/EI_InteractorComponent.h"
#include "Subsystems/EI_InteractionWorldSubsystem.h"
#include "Settings/EI_InteractionSettings.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "GameFramework/GameStateBase.h"
#include "Utils/EI_LevelFontUtils.h"
#include "UObject/ConstructorHelpers.h"
#include "Net/UnrealNetwork.h"

AEI_LevelPureInterfaceActor::AEI_LevelPureInterfaceActor()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;

	BasePedestalMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BasePedestalMesh"));
	RootComponent = BasePedestalMesh;
	BasePedestalMesh->SetCollisionProfileName(TEXT("BlockAll"));
	BasePedestalMesh->SetRelativeScale3D(FVector(0.8f, 0.8f, 1.0f));

	FloatingStatusText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("FloatingStatusText"));
	FloatingStatusText->SetupAttachment(RootComponent);
	FloatingStatusText->SetRelativeLocation(FVector(0.0f, 0.0f, 150.0f));
	FloatingStatusText->SetHorizontalAlignment(EHorizTextAligment::EHTA_Center);
	FloatingStatusText->SetVerticalAlignment(EVerticalTextAligment::EVRTA_TextCenter);
	FloatingStatusText->SetWorldSize(20.0f);
	FloatingStatusText->SetTextRenderColor(FColor::Cyan);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (CubeFinder.Succeeded()) BasePedestalMesh->SetStaticMesh(CubeFinder.Object);

	PureInterfaceData.DisplayText = FText::FromString(TEXT("E3①_零组件纯接口终端 [点按 1 下 E 交互]"));
	PureInterfaceData.TooltipText = FText::FromString(TEXT("身上无任何交互组件，仅继承 C++ 接口自动生成瞬态桥接"));
	PureInterfaceData.InteractionType = EEI_InteractionType::EIT_Press;
	PureInterfaceData.DelayBetweenInteraction = 1.0f;
}

void AEI_LevelPureInterfaceActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	FEI_LevelFontUtils::ApplyColorToMesh(BasePedestalMesh, FLinearColor(0.05f, 0.65f, 0.75f));
	RefreshText();
	if (FloatingStatusText) FEI_LevelFontUtils::ApplyChineseFont(FloatingStatusText, 20.0f);
}

void AEI_LevelPureInterfaceActor::BeginPlay()
{
	Super::BeginPlay();
	FEI_LevelFontUtils::ApplyColorToMesh(BasePedestalMesh, FLinearColor(0.05f, 0.65f, 0.75f));
	if (FloatingStatusText) FEI_LevelFontUtils::ApplyChineseFont(FloatingStatusText, 20.0f);
	RefreshText();
}

FEI_InteractableData AEI_LevelPureInterfaceActor::EI_GetInteractionData_Implementation() const
{
	return PureInterfaceData;
}

bool AEI_LevelPureInterfaceActor::EI_CanInteractWith_Implementation(UEI_InteractorComponent* Interactor) const
{
	if (UWorld* World = GetWorld())
	{
		if (HasAuthority())
		{
			if (UEI_InteractionWorldSubsystem* Subsystem = UEI_InteractionWorldSubsystem::Get(World))
			{
				if (Subsystem->IsActorOccupiedByOther(this, Interactor)) return false;
				const float EffectiveCooldown = PureInterfaceData.DelayBetweenInteraction * FMath::Max(0.f, UEI_InteractionSettings::GetActiveConfig().GlobalCooldownScale);
				if (Subsystem->IsActorInCooldown(this, EffectiveCooldown, World->GetTimeSeconds())) return false;
			}
		}
		else
		{
			const double CurrentServerTime = World->GetGameState() ? World->GetGameState()->GetServerWorldTimeSeconds() : World->GetTimeSeconds();
			if (ServerCooldownEndTime > 0.0 && CurrentServerTime < ServerCooldownEndTime) return false;
		}
	}
	return true;
}

FEI_InteractionQueryResult AEI_LevelPureInterfaceActor::EI_QueryInteractable_Implementation(UEI_InteractorComponent* Interactor) const
{
	FEI_InteractionQueryResult Result;
	Result.bCanInteract = EI_CanInteractWith_Implementation(Interactor);
	Result.bShowPromptWhenLocked = true;
	if (!Result.bCanInteract) Result.DenyReasonText = FText::FromString(TEXT("Subsystem Cooldown or Occupied"));
	return Result;
}

void AEI_LevelPureInterfaceActor::EI_ExecuteInteraction_Implementation(UEI_InteractorComponent* Interactor, bool bIsLocal, EEI_InteractionTriggerType TriggerType)
{
	if (!HasAuthority()) return;
	InteractionCount++;
	LastInteractionLog = FString::Printf(TEXT("✓ 纯接口触发成功 (第%d次)"), InteractionCount);

	if (UWorld* World = GetWorld())
	{
		if (UEI_InteractionWorldSubsystem* Subsystem = UEI_InteractionWorldSubsystem::Get(World))
		{
			Subsystem->SetActorLastInteractionTime(this, World->GetTimeSeconds());
		}
		const float EffectiveCooldown = PureInterfaceData.DelayBetweenInteraction * FMath::Max(0.f, UEI_InteractionSettings::GetActiveConfig().GlobalCooldownScale);
		const double CurrentServerTime = World->GetGameState() ? World->GetGameState()->GetServerWorldTimeSeconds() : World->GetTimeSeconds();
		ServerCooldownEndTime = (EffectiveCooldown > 0.f) ? (CurrentServerTime + EffectiveCooldown) : 0.0;
	}

	RefreshText();
	ForceNetUpdate();
}

void AEI_LevelPureInterfaceActor::EI_ExecutePredictedInteraction_Implementation(UEI_InteractorComponent* Interactor, EEI_InteractionTriggerType TriggerType)
{
	PredictedCount++;
	LastInteractionLog = FString::Printf(TEXT("本地预测触发 (第%d次)"), PredictedCount);
	RefreshText();
}

int32 AEI_LevelPureInterfaceActor::EI_GetInteractablePriority_Implementation() const
{
	return 5;
}

bool AEI_LevelPureInterfaceActor::EI_IsInteractableActive_Implementation() const
{
	return true;
}

void AEI_LevelPureInterfaceActor::RefreshText()
{
	if (!FloatingStatusText) return;

	const FString Text = FString::Printf(
		TEXT("%s %s\n【怎么操作】我身上没有挂任何交互组件！走近看能否正常弹出UI，点按 1 下 [E] 交互，并在 1 秒内连按第 2 下 [E]\n【预期结果】系统自动为我生成瞬态桥接(AutoBridge)弹出UI，按 [E] 成功计数+1，1 秒内连按被世界子系统冷却锁拦截\n成功次数: %d | 预测次数: %d | 最新反馈: %s"),
		InteractionCount > 0 ? TEXT("[✓已测通]") : TEXT("[待体验]"),
		*PureInterfaceData.DisplayText.ToString(),
		InteractionCount,
		PredictedCount,
		*LastInteractionLog
	);

	FloatingStatusText->SetText(FText::FromString(Text));
	FEI_LevelFontUtils::RefreshChineseFontText(FloatingStatusText);
}

void AEI_LevelPureInterfaceActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AEI_LevelPureInterfaceActor, InteractionCount);
	DOREPLIFETIME(AEI_LevelPureInterfaceActor, LastInteractionLog);
	DOREPLIFETIME(AEI_LevelPureInterfaceActor, ServerCooldownEndTime);
}

void AEI_LevelPureInterfaceActor::OnRep_InteractionCount()
{
	RefreshText();
}

void AEI_LevelPureInterfaceActor::OnRep_LastInteractionLog()
{
	RefreshText();
}

