// Copyright Epic Games, Inc. All Rights Reserved.

#include "Actors/EI_LevelInteractableActor.h"
#include "Components/EI_InteractableComponent.h"
#include "Components/EI_InteractorComponent.h"
#include "Animation/EI_AnimNotifyState_QTEWindow.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Components/PointLightComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Framework/EI_LevelPlayerController.h"
#include "Framework/EI_LevelCharacter.h"
#include "Actors/EI_LevelRivalBotPawn.h"
#include "Actors/EI_LevelArenaBuilder.h"
#include "Utils/EI_LevelTags.h"
#include "UI/EI_LevelTelemetryHUDWidget.h"
#include "Utils/EI_LevelFontUtils.h"
#include "UObject/ConstructorHelpers.h"
#include "Net/UnrealNetwork.h"

AEI_LevelInteractableActor::AEI_LevelInteractableActor()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	bReplicates = true;
	SetNetUpdateFrequency(100.0f);
	SetMinNetUpdateFrequency(30.0f);

	BasePedestalMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BasePedestalMesh"));
	RootComponent = BasePedestalMesh;
	BasePedestalMesh->SetCollisionProfileName(TEXT("BlockAll"));
	BasePedestalMesh->SetRelativeScale3D(FVector(0.75f, 0.75f, 0.90f));

	VisualIndicatorMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("VisualIndicatorMesh"));
	VisualIndicatorMesh->SetupAttachment(RootComponent);
	VisualIndicatorMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 72.0f));
	VisualIndicatorMesh->SetUsingAbsoluteScale(true);
	VisualIndicatorMesh->SetWorldScale3D(FVector(0.45f, 0.45f, 0.45f));
	VisualIndicatorMesh->SetCollisionProfileName(TEXT("NoCollision"));
	VisualIndicatorMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	RotorBarMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("RotorBarMesh"));
	RotorBarMesh->SetupAttachment(VisualIndicatorMesh);
	RotorBarMesh->SetRelativeLocation(FVector::ZeroVector);
	RotorBarMesh->SetRelativeScale3D(FVector(1.6f, 0.2f, 0.2f));
	RotorBarMesh->SetCollisionProfileName(TEXT("NoCollision"));
	RotorBarMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	IndicatorLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("IndicatorLight"));
	IndicatorLight->SetupAttachment(VisualIndicatorMesh);
	IndicatorLight->SetRelativeLocation(FVector(0.0f, 0.0f, 25.0f));
	IndicatorLight->SetIntensity(3500.0f);
	IndicatorLight->SetAttenuationRadius(320.0f);
	IndicatorLight->SetCastShadows(false);

	// 后置立式背景说明展板：位于底座后方 (-95cm)，与柱台头顶的交互提示 UI 完全分离，互不遮挡
	BackboardMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BackboardMesh"));
	BackboardMesh->SetupAttachment(RootComponent);
	BackboardMesh->SetRelativeLocation(FVector(-95.0f, 0.0f, 120.0f));
	BackboardMesh->SetRelativeScale3D(FVector(0.08f, 2.35f, 1.50f));
	BackboardMesh->SetCollisionProfileName(TEXT("NoCollision"));
	BackboardMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	DummySkeletalMesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("DummySkeletalMesh"));
	DummySkeletalMesh->SetupAttachment(RootComponent);
	DummySkeletalMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 50.0f));
	DummySkeletalMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	// 交互提示 UI 锚点：位于球体正上方净空区域 (Z=115)
	InteractableComponent = CreateDefaultSubobject<UEI_InteractableComponent>(TEXT("InteractableComponent"));
	InteractableComponent->SetupAttachment(RootComponent);
	InteractableComponent->SetRelativeLocation(FVector(0.0f, 0.0f, 115.0f));

	// 说明文字挂在后方背景展板正表面 (-88cm, Z=120)，朝向正前方 (+X)
	FloatingStatusText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("FloatingStatusText"));
	FloatingStatusText->SetupAttachment(RootComponent);
	FloatingStatusText->SetRelativeLocation(FVector(-88.0f, 0.0f, 120.0f));
	FloatingStatusText->SetRelativeRotation(FRotator::ZeroRotator);
	FloatingStatusText->SetHorizontalAlignment(EHorizTextAligment::EHTA_Center);
	FloatingStatusText->SetVerticalAlignment(EVerticalTextAligment::EVRTA_TextCenter);
	FloatingStatusText->SetWorldSize(16.0f);
	FloatingStatusText->SetTextRenderColor(FColor::White);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (CubeFinder.Succeeded())
	{
		BasePedestalMesh->SetStaticMesh(CubeFinder.Object);
		BackboardMesh->SetStaticMesh(CubeFinder.Object);
		RotorBarMesh->SetStaticMesh(CubeFinder.Object);
	}

	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereFinder(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (SphereFinder.Succeeded()) VisualIndicatorMesh->SetStaticMesh(SphereFinder.Object);
}

void AEI_LevelInteractableActor::PostActorCreated()
{
	Super::PostActorCreated();
	BindDelegates();
}

void AEI_LevelInteractableActor::PostInitializeComponents()
{
	Super::PostInitializeComponents();
	BindDelegates();
}

void AEI_LevelInteractableActor::EnsureHumanReadableGuide()
{
	if (!InteractableComponent) return;

	// 如果检测到旧关卡存档遗留的 "按 [E] 键进行交互"，强制按真实配置替换为大白话说明！
	if (bHasCustomQAGuide && !QAInstructionText.Equals(TEXT("按 [E] 键进行交互"))) return;

	const FEI_InteractableData& Data = InteractableComponent->GetInteractableData();
	switch (Data.InteractionType)
	{
	case EEI_InteractionType::EIT_Press:
		QAInstructionText = FString::Printf(TEXT("点按 1 下 [E] 键立即触发（冷却 %.1f 秒内连按第 2 下会被拦截）"), Data.DelayBetweenInteraction);
		QAExpectedResultText = TEXT("第 1 下瞬间变绿完成（不弹进度条）；冷却期内连按会提示 Cooldown Active");
		break;
	case EEI_InteractionType::EIT_Hold:
		if (Data.InteractionDuration <= 0.01f)
		{
			QAInstructionText = TEXT("【0秒容错测试】时长被设为 0 秒，走近点按 1 下 [E] 键测试是否除零崩溃");
			QAExpectedResultText = TEXT("不会发生除以 0 卡死，按下瞬间直接按 100% 完成变绿");
		}
		else if (Data.AligningPhaseDuration > 0.f || Data.StartingPhaseDuration > 0.f)
		{
			QAInstructionText = FString::Printf(TEXT("①故意站歪一点按住 [E] 不放(前%.1fs自动转身对齐且进度锁0%%) ②读满变绿1.2s收尾期内猛甩鼠标移开视线"),
				Data.AligningPhaseDuration + Data.StartingPhaseDuration);
			QAExpectedResultText = TEXT("球色依次变：青(对齐)->黄(前摇)->蓝(读条)->绿(收尾)->灰(冷却)；收尾期移开视线绝不打断完成！");
		}
		else
		{
			QAInstructionText = FString::Printf(TEXT("走近对准展台，【按住 E 键不松手】满 %.1f 秒（半途松手进度清零）"), Data.InteractionDuration);
			QAExpectedResultText = FString::Printf(TEXT("进度条走满 %.1f 秒后头顶球变绿完成；若提前在空气中按住 E 走近，进度保持 0%% 不偷跑"), Data.InteractionDuration);
		}
		break;
	case EEI_InteractionType::EIT_PressAndHold:
		QAInstructionText = FString::Printf(TEXT("①测短按：快速轻点 1 下 [E] 立刻松手(<%.1f秒) | ②测长按：按住 [E] 不放满 %.1f 秒"),
			Data.PressInteractionThreshold, Data.InteractionDuration);
		QAExpectedResultText = TEXT("轻点松手触发「短按成功」且不闪进度条；按满时长触发「长按成功」；半途松手则取消");
		break;
	case EEI_InteractionType::EIT_HoldWithDecay:
		QAInstructionText = FString::Printf(TEXT("按住 [E] 把进度充到 70%% 左右然后【故意松手】，看它缓慢回退，没掉光前【再次按住 E】补满 %.1f 秒"), Data.InteractionDuration);
		QAExpectedResultText = FString::Printf(TEXT("松手后进度不清零，而是每秒回退 %.0f%%（球变红）；再次按住可接着往上涨直至 100%% 变绿"), Data.DecayRate * 100.f);
		break;
	case EEI_InteractionType::EIT_Mash:
		QAInstructionText = TEXT("【不要长按！】用手指【连续、快速点按 E 键】（连按约 7~8 下）把下方蓄力槽顶到 100%！也可按 1 下后停手看它漏光");
		QAExpectedResultText = FString::Printf(TEXT("每点按 1 下 [E] 猛涨 %.0f%%，顶满 100%% 变绿成功(MashSuccess)；若停手漏到 0%% 则变红失败(MashFail)"), Data.MashIncrement * 100.f);
		break;
	case EEI_InteractionType::EIT_TimedWindow:
		QAInstructionText = FString::Printf(
			TEXT("【按两下E玩法】①先点按 1 下 [E] 松手启动游标▲ -> ②盯住下方校准尺，等游标▲走到【%.0f%%~%.0f%%合格区】(最佳【%.0f%%~%.0f%%★完美区】)时，再点按第 2 下 [E] 刹停！"),
			Data.TimedWindowStart * 100.f, Data.TimedWindowEnd * 100.f, Data.TimedSweetSpotStart * 100.f, Data.TimedSweetSpotEnd * 100.f);
		QAExpectedResultText = TEXT("在 ★区按第 2 下 E 触发「完美甜点大成功」；在 ▒区按触发「普通成功」；太早按或超时不按触发「时机失败」");
		break;
	default:
		break;
	}
}

void AEI_LevelInteractableActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	ApplyCustomGeometry();
	EnsureHumanReadableGuide();
	FEI_LevelFontUtils::ApplyColorToMesh(BasePedestalMesh, PedestalColor);
	FEI_LevelFontUtils::ApplyColorToMesh(BackboardMesh, FLinearColor(0.02f, 0.03f, 0.05f));
	if (RotorBarMesh) FEI_LevelFontUtils::ApplyColorToMesh(RotorBarMesh, FLinearColor::White);
	if (InteractableComponent) UpdateIndicatorColor(InteractableComponent->GetCurrentPhase());
	if (FloatingStatusText) FEI_LevelFontUtils::ApplyChineseFont(FloatingStatusText, 16.0f);
	RefreshFloatingText();
}

void AEI_LevelInteractableActor::BindDelegates()
{
	if (!InteractableComponent || bDelegatesBound) return;
	bDelegatesBound = true;

	InteractableComponent->OnOverlapUpdated.AddUniqueDynamic(this, &AEI_LevelInteractableActor::HandleOverlapUpdated);
	InteractableComponent->OnHoverUpdated.AddUniqueDynamic(this, &AEI_LevelInteractableActor::HandleHoverUpdated);
	InteractableComponent->OnInteractionPercentageUpdated.AddUniqueDynamic(this, &AEI_LevelInteractableActor::HandlePercentageUpdated);
	InteractableComponent->OnInteractWithTrigger.AddUniqueDynamic(this, &AEI_LevelInteractableActor::HandleInteractWithTrigger);
	InteractableComponent->OnPredictedInteractWithTrigger.AddUniqueDynamic(this, &AEI_LevelInteractableActor::HandlePredictedInteractWithTrigger);
	InteractableComponent->OnInteractionFailed.AddUniqueDynamic(this, &AEI_LevelInteractableActor::HandleInteractionFailed);
	InteractableComponent->OnInteractionDenied.AddUniqueDynamic(this, &AEI_LevelInteractableActor::HandleInteractionDenied);
	InteractableComponent->OnInteractionPhaseChanged.AddUniqueDynamic(this, &AEI_LevelInteractableActor::HandleInteractionPhaseChanged);
	InteractableComponent->OnOccupancyChanged.AddUniqueDynamic(this, &AEI_LevelInteractableActor::HandleOccupancyChanged);
	InteractableComponent->OnInteractionAligningStarted.AddUniqueDynamic(this, &AEI_LevelInteractableActor::HandleInteractionAligningStarted);
}

void AEI_LevelInteractableActor::BeginPlay()
{
	Super::BeginPlay();

	BindDelegates();
	ApplyCustomGeometry();
	EnsureHumanReadableGuide();
	FEI_LevelFontUtils::ApplyColorToMesh(BasePedestalMesh, PedestalColor);
	FEI_LevelFontUtils::ApplyColorToMesh(BackboardMesh, FLinearColor(0.02f, 0.03f, 0.05f));
	if (RotorBarMesh) FEI_LevelFontUtils::ApplyColorToMesh(RotorBarMesh, FLinearColor::White);
	if (InteractableComponent) UpdateIndicatorColor(InteractableComponent->GetCurrentPhase());
	FEI_LevelFontUtils::ApplyChineseFont(FloatingStatusText, 16.0f);
	RefreshFloatingText();
	UpdateStationTickEnabled();
}

void AEI_LevelInteractableActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopActiveSimulatedNotifyQTE();
	Super::EndPlay(EndPlayReason);
}

void AEI_LevelInteractableActor::UpdateStationTickEnabled()
{
	const bool bHasActiveQTE = IsValid(ActiveNotifyState) && RemainingNotifyTime > 0.f && IsValid(DummySkeletalMesh);
	const bool bNeedsRemoteVisualSmoothing = !HasAuthority()
		&& IsValid(InteractableComponent)
		&& IsValid(VisualIndicatorMesh)
		&& InteractableComponent->GetCurrentPhase() == EEI_InteractionPhase::ActiveLoop
		&& LastPercentage > 0.f;
	SetActorTickEnabled(bHasActiveQTE || bNeedsRemoteVisualSmoothing);
}

void AEI_LevelInteractableActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!HasAuthority() && IsValid(InteractableComponent) && IsValid(VisualIndicatorMesh))
	{
		if (InteractableComponent->GetCurrentPhase() == EEI_InteractionPhase::ActiveLoop && LastPercentage > 0.f)
		{
			const UEI_InteractorComponent* Occupant = InteractableComponent->GetOccupyingInteractor();
			const APawn* OccupantPawn = Occupant ? Cast<APawn>(Occupant->GetOwner()) : nullptr;
			const bool bIsLocalOccupant = OccupantPawn && OccupantPawn->IsLocallyControlled();
			if (!bIsLocalOccupant)
			{
				EEI_InteractionType Type = InteractableComponent->GetInteractableData().InteractionType;
				float Duration = 0.f;
				float DecayRate = 0.f;
				InteractableComponent->GetEffectiveInteractionDetails(Type, Duration, DecayRate);
				if (Duration > 0.01f && Type != EEI_InteractionType::EIT_Mash)
				{
					DisplayedVisualPercentage = FMath::Min(0.99f, DisplayedVisualPercentage + (DeltaSeconds / Duration));
				}
				DisplayedVisualPercentage = FMath::FInterpTo(DisplayedVisualPercentage, LastPercentage, DeltaSeconds, 20.0f);
				const float Scale = CustomIndicatorScale.X + (DisplayedVisualPercentage * 0.25f);
				VisualIndicatorMesh->SetWorldScale3D(FVector(Scale));
				VisualIndicatorMesh->SetRelativeRotation(FRotator(0.f, DisplayedVisualPercentage * 360.f, 0.f));
			}
		}
	}

	if (IsValid(ActiveNotifyState) && RemainingNotifyTime > 0.f && IsValid(DummySkeletalMesh))
	{
		FAnimNotifyEventReference DummyRef;
		ActiveNotifyState->NotifyTick(DummySkeletalMesh, nullptr, DeltaSeconds, DummyRef);
		RemainingNotifyTime -= DeltaSeconds;
		if (RemainingNotifyTime <= 0.f || (IsValid(InteractableComponent) && InteractableComponent->IsNotifyQTECompleted()))
		{
			StopActiveSimulatedNotifyQTE();
			RefreshFloatingText();
		}
	}
	else
	{
		UpdateStationTickEnabled();
	}
}

void AEI_LevelInteractableActor::BeginLocalSimulatedNotifyQTE(UEI_AnimNotifyState_QTEWindow* LocalNotify, float TotalDuration)
{
	if (!IsValid(LocalNotify) || !IsValid(DummySkeletalMesh)) return;
	StopActiveSimulatedNotifyQTE();

	const float SafeDuration = FMath::Max(0.1f, TotalDuration);
	ActiveNotifyState = LocalNotify;
	RemainingNotifyTime = SafeDuration;
	FAnimNotifyEventReference DummyRef;
	ActiveNotifyState->NotifyBegin(DummySkeletalMesh, nullptr, SafeDuration, DummyRef);
	UpdateStationTickEnabled();
	RefreshFloatingText();
}

void AEI_LevelInteractableActor::StopActiveSimulatedNotifyQTE()
{
	if (IsValid(ActiveNotifyState) && IsValid(DummySkeletalMesh))
	{
		FAnimNotifyEventReference DummyRef;
		ActiveNotifyState->NotifyEnd(DummySkeletalMesh, nullptr, DummyRef);
	}
	ActiveNotifyState = nullptr;
	RemainingNotifyTime = 0.f;
	UpdateStationTickEnabled();
}

void AEI_LevelInteractableActor::StartSimulatedNotifyQTE(UEI_AnimNotifyState_QTEWindow* NotifyAsset, float TotalDuration)
{
	if (!IsValid(DummySkeletalMesh)) return;

	bool bBulletTime = (SpecialRole == EEI_DemoStationSpecialRole::BulletTimeNotifyQTE);
	float TimeDilation = bBulletTime ? 0.25f : 1.0f;
	float WinStart = bBulletTime ? 0.35f : 0.30f;
	float WinEnd = 0.85f;
	float SweetStart = bBulletTime ? 0.55f : 0.50f;
	float SweetEnd = 0.70f;
	FText PromptText = bBulletTime
		? FText::FromString(TEXT("★【0.25x慢动作中】等游标进 55%~70%★区再按 1 下 E！"))
		: FText::FromString(TEXT("★【甲乙已同时启动】等游标进区再按 1 下 E 只完成甲！"));

	if (IsValid(NotifyAsset))
	{
		bBulletTime = NotifyAsset->bEnableTimeDilation;
		TimeDilation = NotifyAsset->CustomTimeDilation;
		WinStart = NotifyAsset->TimedWindowStart;
		WinEnd = NotifyAsset->TimedWindowEnd;
		SweetStart = NotifyAsset->TimedSweetSpotStart;
		SweetEnd = NotifyAsset->TimedSweetSpotEnd;
		if (!NotifyAsset->OverridePromptText.IsEmpty()) PromptText = NotifyAsset->OverridePromptText;
	}

	if (HasAuthority())
	{
		Multicast_StartSimulatedNotifyQTE(bBulletTime, TimeDilation, WinStart, WinEnd, SweetStart, SweetEnd, PromptText, TotalDuration);
		return;
	}

	if (IsValid(NotifyAsset))
	{
		BeginLocalSimulatedNotifyQTE(NotifyAsset, TotalDuration);
	}
}

void AEI_LevelInteractableActor::Multicast_StartSimulatedNotifyQTE_Implementation(
	bool bInEnableTimeDilation,
	float InTimeDilation,
	float InTimedWindowStart,
	float InTimedWindowEnd,
	float InTimedSweetSpotStart,
	float InTimedSweetSpotEnd,
	const FText& InOverridePromptText,
	float InTotalDuration)
{
	if (!IsValid(DummySkeletalMesh)) return;

	UEI_AnimNotifyState_QTEWindow* LocalNotify = NewObject<UEI_AnimNotifyState_QTEWindow>(this, NAME_None, RF_Transient);
	if (!IsValid(LocalNotify)) return;

	LocalNotify->bEnableTimeDilation = bInEnableTimeDilation;
	LocalNotify->CustomTimeDilation = InTimeDilation;
	LocalNotify->TimedWindowStart = InTimedWindowStart;
	LocalNotify->TimedWindowEnd = InTimedWindowEnd;
	LocalNotify->TimedSweetSpotStart = InTimedSweetSpotStart;
	LocalNotify->TimedSweetSpotEnd = InTimedSweetSpotEnd;
	LocalNotify->OverridePromptText = InOverridePromptText;

	BeginLocalSimulatedNotifyQTE(LocalNotify, InTotalDuration);
}

void AEI_LevelInteractableActor::Multicast_StartNotifyQTE_Implementation(bool bBulletTime, float Duration)
{
	if (!IsValid(DummySkeletalMesh)) return;
	UEI_AnimNotifyState_QTEWindow* LocalNotify = NewObject<UEI_AnimNotifyState_QTEWindow>(this, NAME_None, RF_Transient);
	if (!IsValid(LocalNotify)) return;

	if (bBulletTime)
	{
		LocalNotify->bEnableTimeDilation = true;
		LocalNotify->CustomTimeDilation = 0.25f;
		LocalNotify->TimedWindowStart = 0.35f;
		LocalNotify->TimedWindowEnd = 0.85f;
		LocalNotify->TimedSweetSpotStart = 0.55f;
		LocalNotify->TimedSweetSpotEnd = 0.70f;
		LocalNotify->OverridePromptText = FText::FromString(TEXT("★【0.25x慢动作中】等游标进 55%~70%★区再按 1 下 E！"));
	}
	else
	{
		LocalNotify->bEnableTimeDilation = false;
		LocalNotify->TimedWindowStart = 0.30f;
		LocalNotify->TimedWindowEnd = 0.85f;
		LocalNotify->TimedSweetSpotStart = 0.50f;
		LocalNotify->TimedSweetSpotEnd = 0.70f;
		LocalNotify->OverridePromptText = FText::FromString(TEXT("★【甲乙已同时启动】等游标进区再按 1 下 E 只完成甲！"));
	}

	BeginLocalSimulatedNotifyQTE(LocalNotify, Duration);

	// B4 并发隔离演练：甲乙严格共享同一个 UEI_AnimNotifyState_QTEWindow 实例，验证 WorldSubsystem 按 MeshComp 隔离
	if (!bBulletTime && IsValid(LinkedPartnerStation))
	{
		LinkedPartnerStation->BeginLocalSimulatedNotifyQTE(LocalNotify, Duration);
	}
}

void AEI_LevelInteractableActor::Multicast_StopSimulatedNotifyQTE_Implementation()
{
	StopActiveSimulatedNotifyQTE();
	RefreshFloatingText();
}

void AEI_LevelInteractableActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AEI_LevelInteractableActor, PedestalColor);
	DOREPLIFETIME(AEI_LevelInteractableActor, QAInstructionText);
	DOREPLIFETIME(AEI_LevelInteractableActor, QAExpectedResultText);
	DOREPLIFETIME(AEI_LevelInteractableActor, bHasCustomQAGuide);
	DOREPLIFETIME(AEI_LevelInteractableActor, SpecialRole);
	DOREPLIFETIME(AEI_LevelInteractableActor, LinkedTargetStation);
	DOREPLIFETIME(AEI_LevelInteractableActor, LinkedPartnerStation);
	DOREPLIFETIME(AEI_LevelInteractableActor, bHasVerifiedPass);
	DOREPLIFETIME(AEI_LevelInteractableActor, CustomPedestalScale);
	DOREPLIFETIME(AEI_LevelInteractableActor, CustomInteractableOffset);
	DOREPLIFETIME(AEI_LevelInteractableActor, bHideBackboard);
	DOREPLIFETIME(AEI_LevelInteractableActor, CustomIndicatorOffset);
	DOREPLIFETIME(AEI_LevelInteractableActor, CustomIndicatorScale);
	DOREPLIFETIME(AEI_LevelInteractableActor, LastEventSummary);
}

void AEI_LevelInteractableActor::SetCustomGeometry(const FVector& InPedestalScale, const FVector& InInteractableOffset, bool bInHideBackboard, const FVector& InIndicatorOffset, const FVector& InIndicatorScale)
{
	CustomPedestalScale = InPedestalScale;
	CustomInteractableOffset = InInteractableOffset;
	bHideBackboard = bInHideBackboard;
	CustomIndicatorOffset = InIndicatorOffset;
	CustomIndicatorScale = InIndicatorScale;
	ApplyCustomGeometry();
}

void AEI_LevelInteractableActor::OnRep_CustomGeometry()
{
	ApplyCustomGeometry();
}

void AEI_LevelInteractableActor::ApplyCustomGeometry()
{
	if (BasePedestalMesh) BasePedestalMesh->SetWorldScale3D(CustomPedestalScale);
	if (InteractableComponent) InteractableComponent->SetRelativeLocation(CustomInteractableOffset);
	if (BackboardMesh) BackboardMesh->SetVisibility(!bHideBackboard);
	if (VisualIndicatorMesh)
	{
		VisualIndicatorMesh->SetRelativeLocation(CustomIndicatorOffset);
		VisualIndicatorMesh->SetWorldScale3D(CustomIndicatorScale);
	}
}

void AEI_LevelInteractableActor::OnRep_LastEventSummary()
{
	RefreshFloatingText();
	UWorld* World = GetWorld();
	if (!World || !IsValid(InteractableComponent)) return;

	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		AEI_LevelPlayerController* PC = Cast<AEI_LevelPlayerController>(It->Get());
		if (!IsValid(PC) || !PC->IsLocalController()) continue;

		APawn* Pawn = PC->GetPawn();
		UEI_InteractorComponent* Interactor = Pawn ? Pawn->FindComponentByClass<UEI_InteractorComponent>() : nullptr;
		if (!IsValid(Interactor) || Interactor->GetHoveringInteractable() != InteractableComponent) continue;

		if (UEI_LevelTelemetryHUDWidget* HUD = PC->GetTelemetryHUDWidget())
		{
			HUD->UpdateActiveStationGuide(
				InteractableComponent->GetEffectiveDisplayText().ToString(),
				QAInstructionText,
				QAExpectedResultText,
				LastEventSummary,
				bHasVerifiedPass);
		}
	}
}

void AEI_LevelInteractableActor::OnRep_PedestalColor()
{
	FEI_LevelFontUtils::ApplyColorToMesh(BasePedestalMesh, PedestalColor);
}

void AEI_LevelInteractableActor::OnRep_QAGuide()
{
	RefreshFloatingText();
}

void AEI_LevelInteractableActor::OnRep_SpecialRole()
{
	RefreshFloatingText();
}

void AEI_LevelInteractableActor::OnRep_VerifiedPass()
{
	if (InteractableComponent) UpdateIndicatorColor(InteractableComponent->GetCurrentPhase());
	RefreshFloatingText();
}

void AEI_LevelInteractableActor::SetQAGuide(const FString& InInstruction, const FString& InExpectedResult, const FLinearColor& InPedestalColor)
{
	bHasCustomQAGuide = true;
	QAInstructionText = InInstruction;
	QAExpectedResultText = InExpectedResult;
	PedestalColor = InPedestalColor;
	FEI_LevelFontUtils::ApplyColorToMesh(BasePedestalMesh, PedestalColor);
	FEI_LevelFontUtils::ApplyColorToMesh(BackboardMesh, FLinearColor(0.02f, 0.03f, 0.05f));
	if (InteractableComponent) UpdateIndicatorColor(InteractableComponent->GetCurrentPhase());
	RefreshFloatingText();
}

void AEI_LevelInteractableActor::SetDisplayNameAndTooltip(const FText& InName, const FText& InTooltip)
{
	if (!InteractableComponent) return;
	FEI_InteractableData Data = InteractableComponent->GetInteractableData();
	Data.DisplayText = InName;
	Data.TooltipText = InTooltip;
	InteractableComponent->InteractableData = Data;
	InteractableComponent->RefreshInteractableData();
	RefreshFloatingText();
}

void AEI_LevelInteractableActor::SetupAsPress(float InDelay)
{
	if (!InteractableComponent) return;
	FEI_InteractableData Data = InteractableComponent->GetInteractableData();
	Data.InteractionType = EEI_InteractionType::EIT_Press;
	Data.DelayBetweenInteraction = InDelay;
	InteractableComponent->InteractableData = Data;
	InteractableComponent->RefreshInteractableData();
	EnsureHumanReadableGuide();
	RefreshFloatingText();
}

void AEI_LevelInteractableActor::SetupAsHold(float InDuration, float InDelay)
{
	if (!InteractableComponent) return;
	FEI_InteractableData Data = InteractableComponent->GetInteractableData();
	Data.InteractionType = EEI_InteractionType::EIT_Hold;
	Data.InteractionDuration = InDuration;
	Data.DelayBetweenInteraction = InDelay;
	InteractableComponent->InteractableData = Data;
	InteractableComponent->RefreshInteractableData();
	EnsureHumanReadableGuide();
	RefreshFloatingText();
}

void AEI_LevelInteractableActor::SetupAsPressAndHold(float InThreshold, float InDuration)
{
	if (!InteractableComponent) return;
	FEI_InteractableData Data = InteractableComponent->GetInteractableData();
	Data.InteractionType = EEI_InteractionType::EIT_PressAndHold;
	Data.PressInteractionThreshold = InThreshold;
	Data.InteractionDuration = InDuration;
	InteractableComponent->InteractableData = Data;
	InteractableComponent->RefreshInteractableData();
	EnsureHumanReadableGuide();
	RefreshFloatingText();
}

void AEI_LevelInteractableActor::SetupAsHoldWithDecay(float InDuration, float InDecayRate)
{
	if (!InteractableComponent) return;
	FEI_InteractableData Data = InteractableComponent->GetInteractableData();
	Data.InteractionType = EEI_InteractionType::EIT_HoldWithDecay;
	Data.InteractionDuration = InDuration;
	Data.DecayRate = InDecayRate;
	InteractableComponent->InteractableData = Data;
	InteractableComponent->RefreshInteractableData();
	EnsureHumanReadableGuide();
	RefreshFloatingText();
}

void AEI_LevelInteractableActor::SetupAsMash(float InDuration, float InIncrement, float InDecayRate, float InMaxFreq)
{
	if (!InteractableComponent) return;
	FEI_InteractableData Data = InteractableComponent->GetInteractableData();
	Data.InteractionType = EEI_InteractionType::EIT_Mash;
	Data.InteractionDuration = InDuration;
	Data.MashIncrement = InIncrement;
	Data.DecayRate = InDecayRate;
	Data.MaxMashFrequency = InMaxFreq;
	InteractableComponent->InteractableData = Data;
	InteractableComponent->RefreshInteractableData();
	EnsureHumanReadableGuide();
	RefreshFloatingText();
}

void AEI_LevelInteractableActor::SetupAsTimedWindow(float InDuration, float WinStart, float WinEnd, float SweetStart, float SweetEnd, float InAbortDuration)
{
	if (!InteractableComponent) return;
	FEI_InteractableData Data = InteractableComponent->GetInteractableData();
	Data.InteractionType = EEI_InteractionType::EIT_TimedWindow;
	Data.InteractionDuration = InDuration;
	Data.TimedWindowStart = WinStart;
	Data.TimedWindowEnd = WinEnd;
	Data.TimedSweetSpotStart = SweetStart;
	Data.TimedSweetSpotEnd = SweetEnd;
	Data.AbortPhaseDuration = InAbortDuration;
	InteractableComponent->InteractableData = Data;
	InteractableComponent->RefreshInteractableData();
	EnsureHumanReadableGuide();
	RefreshFloatingText();
}

void AEI_LevelInteractableActor::SetupSixPhaseLifecycle(float AlignDur, float StartDur, float LoopDur, float CompDur, float AbortDur, float CooldownDur)
{
	if (!InteractableComponent) return;
	FEI_InteractableData Data = InteractableComponent->GetInteractableData();
	Data.InteractionType = EEI_InteractionType::EIT_Hold;
	Data.AligningPhaseDuration = AlignDur;
	Data.StartingPhaseDuration = StartDur;
	Data.InteractionDuration = LoopDur;
	Data.CompletionPhaseDuration = CompDur;
	Data.AbortPhaseDuration = AbortDur;
	Data.DelayBetweenInteraction = CooldownDur;
	InteractableComponent->InteractableData = Data;
	InteractableComponent->RefreshInteractableData();
	EnsureHumanReadableGuide();
	RefreshFloatingText();
}

void AEI_LevelInteractableActor::ForwardToLocalPlayerHUD(const FString& Category, const FString& Message, UEI_InteractorComponent* SourceInteractor)
{
	OnTelemetryBroadcast.Broadcast(Category, Message);
	UWorld* World = GetWorld();
	if (!World) return;

	UEI_InteractorComponent* RelevantInteractor = SourceInteractor;
	if (!IsValid(RelevantInteractor) && IsValid(InteractableComponent)) RelevantInteractor = InteractableComponent->GetOccupyingInteractor();
	if (!IsValid(RelevantInteractor)) RelevantInteractor = LastReceivedHoverInteractor.Get();

	AEI_LevelPlayerController* TargetPC = nullptr;
	if (IsValid(RelevantInteractor))
	{
		AActor* InteractorOwner = RelevantInteractor->GetOwner();
		if (APawn* PawnOwner = Cast<APawn>(InteractorOwner))
		{
			TargetPC = Cast<AEI_LevelPlayerController>(PawnOwner->GetController());
		}
		else if (AEI_LevelPlayerController* OwnerPC = Cast<AEI_LevelPlayerController>(InteractorOwner))
		{
			TargetPC = OwnerPC;
		}
	}
	else if (!SourceInteractor)
	{
		TargetPC = Cast<AEI_LevelPlayerController>(World->GetFirstPlayerController());
	}

	if (!IsValid(TargetPC)) return;

	if (TargetPC->IsLocalController())
	{
		TargetPC->LogTelemetry(Category, Message);
		if (UEI_LevelTelemetryHUDWidget* HUD = TargetPC->GetTelemetryHUDWidget())
		{
			if (bOrderViolationDetected) HUD->ShowOrderViolationAlert(Message);
			if (IsValid(InteractableComponent) && InteractableComponent->GetIsBeingHovered())
			{
				const UEI_InteractorComponent* Occupier = InteractableComponent->GetOccupyingInteractor();
				const FString OccupantName = (IsValid(Occupier) && IsValid(Occupier->GetOwner()))
					? Occupier->GetOwner()->GetName()
					: TEXT("无");
				const FString DisplayTitle = InteractableComponent->GetEffectiveDisplayText().ToString();
				HUD->UpdateTelemetry(
					DisplayTitle,
					static_cast<int32>(InteractableComponent->GetVisualPhase()),
					LastPercentage,
					OccupantName);
				HUD->UpdateActiveStationGuide(
					DisplayTitle,
					QAInstructionText,
					QAExpectedResultText,
					LastEventSummary,
					bHasVerifiedPass);
			}
		}
	}
	else if (HasAuthority())
	{
		TargetPC->Client_ReceiveTelemetryLog(Category, Message);
	}
}

void AEI_LevelInteractableActor::HandleOverlapUpdated(bool bIsOverlapping, UEI_InteractorComponent* OverlappingInteractor, UEI_InteractableComponent* Interactable)
{
	if (!IsValid(InteractableComponent)) return;
	if (!bIsOverlapping && bTrackedHover)
	{
		bOrderViolationDetected = true;
		OrderViolationCount++;
		ForwardToLocalPlayerHUD(TEXT("StackOrder"), FString::Printf(TEXT("违规: %s Overlap早于Hover结束!"), *GetName()), OverlappingInteractor);
	}

	LastReceivedOverlapInteractor = OverlappingInteractor;
	const bool bStateChanged = (bTrackedOverlap != bIsOverlapping);
	bTrackedOverlap = bIsOverlapping;
	RefreshFloatingText();
	if (bStateChanged)
	{
		ForwardToLocalPlayerHUD(TEXT("Overlap"), FString::Printf(TEXT("%s Overlap %s"), *InteractableComponent->GetEffectiveDisplayText().ToString(), bIsOverlapping ? TEXT("进入") : TEXT("离开")), OverlappingInteractor);
	}
}

void AEI_LevelInteractableActor::HandleHoverUpdated(bool bIsHovering, UEI_InteractorComponent* HoveringInteractor, UEI_InteractableComponent* Interactable)
{
	if (!IsValid(InteractableComponent)) return;
	LastReceivedHoverInteractor = HoveringInteractor;
	if (bIsHovering && !bTrackedOverlap)
	{
		bOrderViolationDetected = true;
		OrderViolationCount++;
		ForwardToLocalPlayerHUD(TEXT("StackOrder"), FString::Printf(TEXT("违规: %s Hover早于Overlap开始!"), *GetName()), HoveringInteractor);
	}

	const bool bStateChanged = (bTrackedHover != bIsHovering);
	bTrackedHover = bIsHovering;
	RefreshFloatingText();
	if (bStateChanged)
	{
		ForwardToLocalPlayerHUD(TEXT("Hover"), FString::Printf(TEXT("%s Hover %s"), *InteractableComponent->GetEffectiveDisplayText().ToString(), bIsHovering ? TEXT("聚焦") : TEXT("移开")), HoveringInteractor);
	}

	if (!bIsHovering && IsValid(HoveringInteractor))
	{
		AEI_LevelPlayerController* LocalPC = nullptr;
		if (APawn* PawnOwner = Cast<APawn>(HoveringInteractor->GetOwner()))
		{
			LocalPC = Cast<AEI_LevelPlayerController>(PawnOwner->GetController());
		}
		if (IsValid(LocalPC) && LocalPC->IsLocalController())
		{
			if (UEI_LevelTelemetryHUDWidget* HUD = LocalPC->GetTelemetryHUDWidget())
			{
				HUD->UpdateTelemetry(TEXT("无"), 0, 0.f, TEXT("无"));
				HUD->ClearActiveStationGuide();
			}
		}
	}
}

void AEI_LevelInteractableActor::HandlePercentageUpdated(float Percentage, UEI_InteractableComponent* Interactable)
{
	if (!IsValid(InteractableComponent)) return;
	LastPercentage = Percentage;
	DisplayedVisualPercentage = Percentage;
	if (VisualIndicatorMesh)
	{
		const float Scale = CustomIndicatorScale.X + (Percentage * 0.25f);
		VisualIndicatorMesh->SetWorldScale3D(FVector(Scale));
		VisualIndicatorMesh->SetRelativeRotation(FRotator(0.f, Percentage * 360.f, 0.f));
	}
	UpdateStationTickEnabled();
	RefreshFloatingText();
}

void AEI_LevelInteractableActor::ExecuteSpecialStationRole(UEI_InteractorComponent* Interactor, EEI_InteractionTriggerType TriggerType)
{
	if (!HasAuthority()) return;
	if (SpecialRole == EEI_DemoStationSpecialRole::None) return;

	if (SpecialRole == EEI_DemoStationSpecialRole::BulletTimeNotifyQTE)
	{
		if (!ActiveNotifyState)
		{
			Multicast_StartNotifyQTE(true, 1.5f);
			LastEventSummary = TEXT("⚡ 已开启 0.25x 慢动作 QTE！盯住上方刻度尺，游标进 ★区时再按 1 下 E！");
		}
	}
	else if (SpecialRole == EEI_DemoStationSpecialRole::SharedNotifyConcurrency)
	{
		if (!ActiveNotifyState)
		{
			// 单次广播由 B4A 在各端构造唯一共享 Notify 实例并同步驱动 B4A 与 LinkedPartnerStation (B4B)
			Multicast_StartNotifyQTE(false, 2.5f);
			LastEventSummary = TEXT("甲和乙已同时开始跑游标！请等游标进 ★区再对【甲】按 1 下 E！");
		}
	}
	else if (SpecialRole == EEI_DemoStationSpecialRole::GrantClearanceTags)
	{
		if (Interactor)
		{
			if (AEI_LevelCharacter* Char = Cast<AEI_LevelCharacter>(Interactor->GetOwner()))
			{
				Char->ToggleGameplayTag(EI_LevelTags::Ability_Clearance_Level3);
				Char->ToggleGameplayTag(EI_LevelTags::State_Equipped_Tool);
				const bool bHas = Char->HasMatchingGameplayTag(EI_LevelTags::Ability_Clearance_Level3);
				LastEventSummary = bHas
					? TEXT("✓ 已领到【3级权限卡 + 工具】！现在去后面按 E2 金库门即可开门！")
					: TEXT("已交回【3级权限卡 + 工具】！现在 E2 金库门已重新锁上");
			}
		}
	}
	else if (SpecialRole == EEI_DemoStationSpecialRole::ToggleStunnedBlockTag)
	{
		if (Interactor)
		{
			if (AEI_LevelCharacter* Char = Cast<AEI_LevelCharacter>(Interactor->GetOwner()))
			{
				Char->ToggleGameplayTag(EI_LevelTags::Status_Debuff_Stunned);
				const bool bStunned = Char->HasMatchingGameplayTag(EI_LevelTags::Status_Debuff_Stunned);
				LastEventSummary = bStunned
					? TEXT("⚡ 已给自己挂上【眩晕状态】！现在就算有权限卡，去按 E2 金库门也会被禁止！")
					: TEXT("✓ 已解除【眩晕状态】！可以正常去开门了");
			}
		}
	}
	else if (SpecialRole == EEI_DemoStationSpecialRole::RivalBotStartOccupy)
	{
		if (AEI_LevelArenaBuilder* Builder = Cast<AEI_LevelArenaBuilder>(UGameplayStatics::GetActorOfClass(GetWorld(), AEI_LevelArenaBuilder::StaticClass())))
		{
			AEI_LevelRivalBotPawn* Bot = Builder->EnsureRivalBotSpawned();
			if (Bot && IsValid(LinkedTargetStation) && LinkedTargetStation->InteractableComponent)
			{
				LinkedTargetStation->InteractableComponent->ClearPersistedOccupancy();
				Bot->CommandStartHold(LinkedTargetStation->InteractableComponent);
				LastEventSummary = TEXT("✓ 橙色假人已占住后方 F1 主终端！你现在去按 F1 会被互斥锁拦截！");
			}
		}
	}
	else if (SpecialRole == EEI_DemoStationSpecialRole::RivalBotDisconnectDestroy)
	{
		if (AEI_LevelArenaBuilder* Builder = Cast<AEI_LevelArenaBuilder>(UGameplayStatics::GetActorOfClass(GetWorld(), AEI_LevelArenaBuilder::StaticClass())))
		{
			if (Builder->RivalBotInstance)
			{
				Builder->RivalBotInstance->CommandSimulateDisconnectDestroy();
				Builder->RivalBotInstance = nullptr;
			}
		}
		if (IsValid(LinkedTargetStation) && LinkedTargetStation->InteractableComponent)
		{
			LinkedTargetStation->InteractableComponent->ClearPersistedOccupancy();
		}
		LastEventSummary = TEXT("✓ 后方 F1 主终端的独占锁已解开（若有假人已销毁），现在可重新抢占 F1！");
	}
	else if (SpecialRole == EEI_DemoStationSpecialRole::RivalBotToggleConcurrent)
	{
		if (IsValid(LinkedTargetStation) && LinkedTargetStation->InteractableComponent)
		{
			const bool bNewVal = !LinkedTargetStation->InteractableComponent->GetAllowConcurrentInteractors();
			LinkedTargetStation->InteractableComponent->SetAllowConcurrentInteractors(bNewVal);
			LastEventSummary = bNewVal
				? TEXT("✓ F1 已开启【允许多人同时按】！现在就算假人占着 F1，你也能一起按！")
				: TEXT("[锁] F1 已恢复【单人独占模式】！一人占用时其他人禁止插手");
		}
	}
}

void AEI_LevelInteractableActor::HandleInteractWithTrigger(UEI_InteractorComponent* Interactor, UEI_InteractableComponent* Interactable, bool bIsLocal, EEI_InteractionTriggerType TriggerType, FGameplayTag ActionOptionTag)
{
	if (!IsValid(InteractableComponent)) return;
	if (TriggerType == EEI_InteractionTriggerType::EITT_TimedFail || TriggerType == EEI_InteractionTriggerType::EITT_MashFail) return;

	bHasVerifiedPass = true;
	const FString TriggerStr = FEI_LevelFontUtils::TriggerToDisplayString(TriggerType);
	const FString TagStr = ActionOptionTag.IsValid() ? FString::Printf(TEXT(" [子动作:%s]"), *ActionOptionTag.ToString()) : TEXT("");
	LastEventSummary = FString::Printf(TEXT("✓ %s%s"), *TriggerStr, *TagStr);

	ExecuteSpecialStationRole(Interactor, TriggerType);
	UpdateIndicatorColor(InteractableComponent->GetCurrentPhase());
	RefreshFloatingText();
	ForwardToLocalPlayerHUD(TEXT("Interact"), FString::Printf(TEXT("%s -> %s"), *InteractableComponent->GetEffectiveDisplayText().ToString(), *LastEventSummary), Interactor);
}

void AEI_LevelInteractableActor::HandlePredictedInteractWithTrigger(UEI_InteractorComponent* Interactor, UEI_InteractableComponent* Interactable, bool bIsLocal, EEI_InteractionTriggerType TriggerType, FGameplayTag ActionOptionTag)
{
	if (!IsValid(InteractableComponent)) return;
	const FString TriggerStr = FEI_LevelFontUtils::TriggerToDisplayString(TriggerType);
	LastEventSummary = FString::Printf(TEXT("本地预测: %s"), *TriggerStr);
	RefreshFloatingText();
	ForwardToLocalPlayerHUD(TEXT("Predict"), FString::Printf(TEXT("%s -> %s"), *InteractableComponent->GetEffectiveDisplayText().ToString(), *LastEventSummary), Interactor);
}

void AEI_LevelInteractableActor::HandleInteractionFailed(UEI_InteractorComponent* Interactor, UEI_InteractableComponent* Interactable, EEI_InteractionTriggerType FailType)
{
	if (!IsValid(InteractableComponent)) return;
	const FString FailStr = FEI_LevelFontUtils::TriggerToDisplayString(FailType);
	LastEventSummary = FString::Printf(TEXT("✗ 交互失败: %s"), *FailStr);
	RefreshFloatingText();
	ForwardToLocalPlayerHUD(TEXT("Fail"), FString::Printf(TEXT("%s -> %s"), *InteractableComponent->GetEffectiveDisplayText().ToString(), *LastEventSummary), Interactor);
}

void AEI_LevelInteractableActor::HandleInteractionDenied(UEI_InteractorComponent* Interactor, UEI_InteractableComponent* Interactable, const FText& DenyReason)
{
	if (!IsValid(InteractableComponent)) return;
	LastEventSummary = FString::Printf(TEXT("[锁] 被系统拦截拒绝: %s"), *DenyReason.ToString());
	RefreshFloatingText();
	ForwardToLocalPlayerHUD(TEXT("Denied"), FString::Printf(TEXT("%s -> %s"), *InteractableComponent->GetEffectiveDisplayText().ToString(), *LastEventSummary), Interactor);
}

void AEI_LevelInteractableActor::HandleInteractionPhaseChanged(UEI_InteractableComponent* Interactable, EEI_InteractionPhase NewPhase, EEI_InteractionPhase OldPhase)
{
	if (!IsValid(InteractableComponent)) return;
	if (OldPhase == EEI_InteractionPhase::Aligning && NewPhase != EEI_InteractionPhase::Aligning)
	{
		UEI_InteractorComponent* RelevantInteractor = InteractableComponent->GetOccupyingInteractor();
		if (!IsValid(RelevantInteractor)) RelevantInteractor = LastReceivedHoverInteractor.Get();
		if (IsValid(RelevantInteractor))
		{
			if (AEI_LevelCharacter* Char = Cast<AEI_LevelCharacter>(RelevantInteractor->GetOwner())) Char->StopAligning();
		}
	}

	UpdateIndicatorColor(NewPhase);
	UpdateStationTickEnabled();
	RefreshFloatingText();
	ForwardToLocalPlayerHUD(TEXT("Phase"), FString::Printf(TEXT("%s: %s -> %s"),
		*InteractableComponent->GetEffectiveDisplayText().ToString(),
		*FEI_LevelFontUtils::PhaseToDisplayString(OldPhase),
		*FEI_LevelFontUtils::PhaseToDisplayString(NewPhase)));
}

void AEI_LevelInteractableActor::HandleOccupancyChanged(UEI_InteractableComponent* Interactable, UEI_InteractorComponent* Occupier)
{
	if (!IsValid(InteractableComponent)) return;
	UpdateIndicatorColor(InteractableComponent->GetCurrentPhase());
	RefreshFloatingText();
	const FString OccName = (IsValid(Occupier) && IsValid(Occupier->GetOwner())) ? Occupier->GetOwner()->GetName() : TEXT("无");
	ForwardToLocalPlayerHUD(TEXT("Occupancy"), FString::Printf(TEXT("%s 占用变更: %s"), *InteractableComponent->GetEffectiveDisplayText().ToString(), *OccName), Occupier);
}

void AEI_LevelInteractableActor::HandleInteractionAligningStarted(UEI_InteractableComponent* Interactable, UEI_InteractorComponent* Interactor, const FTransform& TargetSyncTransform)
{
	if (!IsValid(InteractableComponent)) return;
	if (IsValid(Interactor))
	{
		if (AEI_LevelCharacter* Char = Cast<AEI_LevelCharacter>(Interactor->GetOwner()))
		{
			const float AlignDur = Interactable ? Interactable->GetInteractableData().AligningPhaseDuration : 0.8f;
			Char->StartAligningToTarget(TargetSyncTransform, AlignDur, InteractableComponent);
		}
	}
	ForwardToLocalPlayerHUD(TEXT("Aligning"), FString::Printf(TEXT("%s 启动对位吸附 -> %s"), *InteractableComponent->GetEffectiveDisplayText().ToString(), *TargetSyncTransform.GetLocation().ToCompactString()), Interactor);
}

void AEI_LevelInteractableActor::RefreshFloatingText()
{
	if (!IsValid(FloatingStatusText) || !IsValid(InteractableComponent)) return;

	const EEI_InteractionPhase Phase = InteractableComponent->GetVisualPhase();
	const UEI_InteractorComponent* Occupier = InteractableComponent->GetOccupyingInteractor();
	const FString OccupantName = (IsValid(Occupier) && IsValid(Occupier->GetOwner()))
		? Occupier->GetOwner()->GetName()
		: TEXT("无");

	const FString PassBadge = bHasVerifiedPass ? TEXT("[✓已测通]") : TEXT("[待体验]");
	const FString ViolationWarning = bOrderViolationDetected ? TEXT("\n[!!! 栈顺序违规报警 !!!]") : TEXT("");

	EEI_InteractionType EffectiveType = InteractableComponent->GetInteractableData().InteractionType;
	float EffectiveDuration = 0.f;
	float EffectiveDecayRate = 0.f;
	InteractableComponent->GetEffectiveInteractionDetails(EffectiveType, EffectiveDuration, EffectiveDecayRate);

	float WinStart = 0.4f;
	float WinEnd = 0.85f;
	float SweetStart = 0.6f;
	float SweetEnd = 0.7f;
	InteractableComponent->GetTimedWindowBounds(WinStart, WinEnd, SweetStart, SweetEnd);

	const bool bIsNotifyRole = (SpecialRole == EEI_DemoStationSpecialRole::BulletTimeNotifyQTE || SpecialRole == EEI_DemoStationSpecialRole::SharedNotifyConcurrency);
	const FString VisualBarLine = FEI_LevelFontUtils::BuildVisualProgressBar(
		EffectiveType,
		LastPercentage,
		WinStart,
		WinEnd,
		SweetStart,
		SweetEnd,
		bIsNotifyRole || InteractableComponent->IsNotifyDrivenQTE());

	const FString Formatted = FString::Printf(
		TEXT("%s %s\n【怎么操作】%s\n【预期结果】%s\n%s\n状态: %s | 占用者: %s | 最新反馈: %s%s"),
		*PassBadge,
		*InteractableComponent->GetEffectiveDisplayText().ToString(),
		*QAInstructionText,
		*QAExpectedResultText,
		*VisualBarLine,
		*FEI_LevelFontUtils::PhaseToDisplayString(Phase),
		*OccupantName,
		*LastEventSummary,
		*ViolationWarning
	);

	FloatingStatusText->SetText(FText::FromString(Formatted));
	if (bOrderViolationDetected)
	{
		FloatingStatusText->SetTextRenderColor(FColor::Red);
	}
	else if (bHasVerifiedPass)
	{
		FloatingStatusText->SetTextRenderColor(FColor(80, 255, 120));
	}
	else
	{
		FloatingStatusText->SetTextRenderColor(FColor::White);
	}
	FEI_LevelFontUtils::RefreshChineseFontText(FloatingStatusText);
}

void AEI_LevelInteractableActor::UpdateIndicatorColor(EEI_InteractionPhase Phase)
{
	if (!VisualIndicatorMesh) return;

	FLinearColor Color = FLinearColor(0.95f, 0.25f, 0.85f); // 未测试空闲态：醒目洋红
	switch (Phase)
	{
	case EEI_InteractionPhase::Idle:
		Color = bHasVerifiedPass ? FLinearColor(0.1f, 0.85f, 0.3f) : FLinearColor(0.95f, 0.25f, 0.85f);
		break;
	case EEI_InteractionPhase::Aligning:
		Color = FLinearColor(0.0f, 0.95f, 1.0f); // 青色：对位中
		break;
	case EEI_InteractionPhase::Starting:
		Color = FLinearColor(1.0f, 0.85f, 0.0f); // 金黄：启动前摇
		break;
	case EEI_InteractionPhase::ActiveLoop:
		Color = FLinearColor(0.05f, 0.45f, 1.0f); // 电光蓝：读条推进中
		break;
	case EEI_InteractionPhase::Completing:
		Color = FLinearColor(0.0f, 1.0f, 0.15f); // 翠绿：完成收尾
		break;
	case EEI_InteractionPhase::Aborting:
		Color = FLinearColor(1.0f, 0.05f, 0.05f); // 纯红：失败/中止退场
		break;
	case EEI_InteractionPhase::Cooldown:
		Color = FLinearColor(0.25f, 0.25f, 0.30f); // 暗灰：冷却锁定
		break;
	default:
		break;
	}

	FEI_LevelFontUtils::ApplyColorToMesh(VisualIndicatorMesh, Color);
	if (IndicatorLight)
	{
		IndicatorLight->SetLightColor(Color);
	}
}
