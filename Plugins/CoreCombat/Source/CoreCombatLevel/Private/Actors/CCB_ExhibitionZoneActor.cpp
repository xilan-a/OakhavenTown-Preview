// Copyright Cooker Game. All Rights Reserved.

#include "Actors/CCB_ExhibitionZoneActor.h"
#include "Actors/CCB_ProvingGroundsManager.h"
#include "UI/CCB_LevelDebugHUD.h"
#include "Utils/CCB_LevelFontUtils.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "Net/UnrealNetwork.h"

ACCB_ExhibitionZoneActor::ACCB_ExhibitionZoneActor()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;

	RootScene = CreateDefaultSubobject<USceneComponent>(TEXT("RootScene"));
	SetRootComponent(RootScene);

	TriggerBox = CreateDefaultSubobject<UBoxComponent>(TEXT("TriggerBox"));
	TriggerBox->SetupAttachment(RootScene);
	TriggerBox->SetBoxExtent(FVector(1000.0f, 1000.0f, 300.0f));
	TriggerBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	TriggerBox->SetCollisionObjectType(ECC_WorldDynamic);
	TriggerBox->SetCollisionResponseToAllChannels(ECR_Ignore);
	TriggerBox->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);

	TitleText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("TitleText"));
	TitleText->SetupAttachment(RootScene);
	TitleText->SetRelativeLocation(FVector(0.0f, 0.0f, 440.0f));
	TitleText->SetWorldSize(110.0f);
	TitleText->SetTextRenderColor(FColor(255, 220, 40));
	TitleText->SetHorizontalAlignment(EHorizTextAligment::EHTA_Center);

	DescriptionText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("DescriptionText"));
	DescriptionText->SetupAttachment(RootScene);
	DescriptionText->SetRelativeLocation(FVector(0.0f, 0.0f, 330.0f));
	DescriptionText->SetWorldSize(58.0f);
	DescriptionText->SetTextRenderColor(FColor(240, 250, 255));
	DescriptionText->SetHorizontalAlignment(EHorizTextAligment::EHTA_Center);

	ChecklistText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("ChecklistText"));
	ChecklistText->SetupAttachment(RootScene);
	ChecklistText->SetRelativeLocation(FVector(0.0f, 0.0f, 215.0f));
	ChecklistText->SetWorldSize(50.0f);
	ChecklistText->SetTextRenderColor(FColor(120, 255, 180));
	ChecklistText->SetHorizontalAlignment(EHorizTextAligment::EHTA_Center);
}

void ACCB_ExhibitionZoneActor::BeginPlay()
{
	Super::BeginPlay();

	if (TriggerBox)
	{
		TriggerBox->OnComponentBeginOverlap.AddUniqueDynamic(this, &ACCB_ExhibitionZoneActor::HandleBoxBeginOverlap);
		TriggerBox->OnComponentEndOverlap.AddUniqueDynamic(this, &ACCB_ExhibitionZoneActor::HandleBoxEndOverlap);
	}

	// 支持后到达客户端的复制展区主动向管理器注册
	if (UWorld* World = GetWorld())
	{
		for (TActorIterator<ACCB_ProvingGroundsManager> It(World); It; ++It)
		{
			if (IsValid(*It)) (*It)->RegisterZone(this);
		}
	}

	RefreshSignboard();
}

void ACCB_ExhibitionZoneActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (TriggerBox)
	{
		TriggerBox->OnComponentBeginOverlap.RemoveDynamic(this, &ACCB_ExhibitionZoneActor::HandleBoxBeginOverlap);
		TriggerBox->OnComponentEndOverlap.RemoveDynamic(this, &ACCB_ExhibitionZoneActor::HandleBoxEndOverlap);
	}

	if (UWorld* World = GetWorld())
	{
		for (TActorIterator<ACCB_ProvingGroundsManager> It(World); It; ++It)
		{
			if (IsValid(*It)) (*It)->UnregisterZone(this);
		}
	}

	Super::EndPlay(EndPlayReason);
}

void ACCB_ExhibitionZoneActor::SetupZoneInfo(
	FName InZoneId,
	const FText& InTitle,
	const FText& InDescription,
	const TArray<FString>& InChecklist,
	const FVector& BoxExtent)
{
	ZoneId = InZoneId;
	ZoneTitle = InTitle;
	ZoneDescription = InDescription;
	TestChecklist = InChecklist;
	TriggerBoxExtent = BoxExtent;
	if (TriggerBox) TriggerBox->SetBoxExtent(BoxExtent);

	RefreshSignboard();
}

void ACCB_ExhibitionZoneActor::OnRep_ZoneData()
{
	RefreshSignboard();
}

void ACCB_ExhibitionZoneActor::OnRep_BoxExtent()
{
	if (TriggerBox) TriggerBox->SetBoxExtent(TriggerBoxExtent);
}

void ACCB_ExhibitionZoneActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(ACCB_ExhibitionZoneActor, ZoneId);
	DOREPLIFETIME(ACCB_ExhibitionZoneActor, ZoneTitle);
	DOREPLIFETIME(ACCB_ExhibitionZoneActor, ZoneDescription);
	DOREPLIFETIME(ACCB_ExhibitionZoneActor, TestChecklist);
	DOREPLIFETIME(ACCB_ExhibitionZoneActor, TriggerBoxExtent);
}

void ACCB_ExhibitionZoneActor::RefreshSignboard()
{
	if (TitleText)
	{
		FCCB_LevelFontUtils::ApplyChineseFont(TitleText, 110.0f, EHorizTextAligment::EHTA_Center);
		TitleText->SetText(ZoneTitle.IsEmpty() ? FText::FromName(ZoneId) : ZoneTitle);
	}
	if (DescriptionText)
	{
		FCCB_LevelFontUtils::ApplyChineseFont(DescriptionText, 58.0f, EHorizTextAligment::EHTA_Center);
		DescriptionText->SetText(ZoneDescription);
	}
	if (ChecklistText)
	{
		FCCB_LevelFontUtils::ApplyChineseFont(ChecklistText, 50.0f, EHorizTextAligment::EHTA_Center);
		// 操作指引以①②③ 步骤化展示，进区即可见，不再依赖 Tab 调试看板
		FString Steps;
		// ①-⑧ 圆圈序号前缀
		const TCHAR Circled[] = { 0x2460, 0x2461, 0x2462, 0x2463, 0x2464, 0x2465, 0x2466, 0x2467 };
		Steps.Reset();
		for (int32 i = 0; i < TestChecklist.Num(); ++i)
		{
			if (i > 0) Steps += TEXT("\n");
			Steps += Circled[FMath::Min<int32>(i, static_cast<int32>(UE_ARRAY_COUNT(Circled)) - 1)];
			Steps += TEXT(" ");
			Steps += TestChecklist[i];
		}
		ChecklistText->SetText(FText::FromString(Steps));
	}
}

void ACCB_ExhibitionZoneActor::HandleBoxBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
	UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
	if (!OtherActor) return;
	APawn* Pawn = Cast<APawn>(OtherActor);
	if (!Pawn) return;
	APlayerController* PC = Cast<APlayerController>(Pawn->GetController());
	if (!PC || !PC->IsLocalController()) return;

	if (OnPlayerEnterZone.IsBound())
	{
		OnPlayerEnterZone.Broadcast(this, PC);
	}
	else if (ACCB_LevelDebugHUD* HUD = Cast<ACCB_LevelDebugHUD>(PC->GetHUD()))
	{
		HUD->SetActiveZone(this);
	}
}

void ACCB_ExhibitionZoneActor::HandleBoxEndOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
	UPrimitiveComponent* OtherComp, int32 OtherBodyIndex)
{
	if (!OtherActor) return;
	APawn* Pawn = Cast<APawn>(OtherActor);
	if (!Pawn) return;
	APlayerController* PC = Cast<APlayerController>(Pawn->GetController());
	if (!PC || !PC->IsLocalController()) return;

	if (OnPlayerExitZone.IsBound())
	{
		OnPlayerExitZone.Broadcast(this, PC);
	}
	else if (ACCB_LevelDebugHUD* HUD = Cast<ACCB_LevelDebugHUD>(PC->GetHUD()))
	{
		HUD->SetActiveZone(nullptr);
	}
}
