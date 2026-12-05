// Copyright Cooker Game. All Rights Reserved.

#include "Actors/CCB_AttachmentModBench.h"
#include "Components/CCB_CombatComponent.h"
#include "Types/CCB_Tags.h"
#include "Utils/CCB_LevelFontUtils.h"
#include "Utils/CCB_ProvingGroundsCatalog.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Net/UnrealNetwork.h"
#include "UObject/ConstructorHelpers.h"
#include "Engine/World.h"

ACCB_AttachmentModBench::ACCB_AttachmentModBench()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;

	USceneComponent* SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	BenchMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BenchMesh"));
	BenchMesh->SetupAttachment(RootComponent);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (CubeFinder.Succeeded())
	{
		BenchMesh->SetStaticMesh(CubeFinder.Object);
	}
	BenchMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 45.0f));
	BenchMesh->SetRelativeScale3D(FVector(1.5f, 2.5f, 0.9f));
	BenchMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	BenchMesh->SetCollisionObjectType(ECC_WorldDynamic);
	BenchMesh->SetCollisionResponseToAllChannels(ECR_Block);
	BenchMesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);

	TitleText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("TitleText"));
	TitleText->SetupAttachment(RootComponent);
	TitleText->SetRelativeLocation(FVector(0.0f, 0.0f, 230.0f));
	TitleText->SetRelativeRotation(FRotator::ZeroRotator);
	TitleText->SetHorizontalAlignment(EHTA_Center);
	TitleText->SetWorldSize(96.0f);
	TitleText->SetTextRenderColor(FColor(60, 230, 255));
	TitleText->SetText(FText::FromString(TEXT("【枪匠配件改装实验台】")));

	StatusText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("StatusText"));
	StatusText->SetupAttachment(RootComponent);
	StatusText->SetRelativeLocation(FVector(0.0f, 0.0f, 150.0f));
	StatusText->SetRelativeRotation(FRotator::ZeroRotator);
	StatusText->SetHorizontalAlignment(EHTA_Center);
	StatusText->SetWorldSize(54.0f);
	StatusText->SetTextRenderColor(FColor(255, 240, 80));
	StatusText->SetText(FText::FromString(TEXT("靠近按 [F] 或射击切换配件组合\n当前预设: [0] 裸枪 (无配件)")));
}

void ACCB_AttachmentModBench::BeginPlay()
{
	Super::BeginPlay();

	FCCB_LevelFontUtils::ApplyChineseFont(TitleText);
	FCCB_LevelFontUtils::ApplyChineseFont(StatusText);

	// 确保试炼场配件目录已初始化（纯内存 Transient 资产，绝不覆盖磁盘资产 StatModifiers）
	FCCB_ProvingGroundsCatalog::EnsureInitialized();

	RefreshDisplay();
}

void ACCB_AttachmentModBench::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ACCB_AttachmentModBench, CurrentPresetIndex);
	DOREPLIFETIME(ACCB_AttachmentModBench, LastInteractorPawn);
}

void ACCB_AttachmentModBench::OnRep_CurrentPresetIndex()
{
	RefreshDisplay();
}

void ACCB_AttachmentModBench::OnRep_LastInteractorPawn()
{
	RefreshDisplay();
}

FCCB_DamageResult ACCB_AttachmentModBench::ReceiveDamage(const FCCB_DamagePacket& Packet)
{
	FCCB_DamageResult Result;
	if (!HasAuthority()) return Result;

	Result.ActualDamage = Packet.Amount;
	Result.bApplied = true;
	CycleAttachmentPreset(Cast<AActor>(Packet.Instigator.Get()));
	return Result;
}

void ACCB_AttachmentModBench::CycleAttachmentPreset(AActor* InstigatorActor)
{
	if (!HasAuthority()) return;

	if (AController* C = Cast<AController>(InstigatorActor)) InstigatorActor = C->GetPawn();
	APawn* Pawn = Cast<APawn>(InstigatorActor);
	UCCB_CombatComponent* CombatComp = Pawn ? Pawn->FindComponentByClass<UCCB_CombatComponent>() : nullptr;
	if (!Pawn || !CombatComp)
	{
		// 无有效交互者：仅推进选中槽位（台面独立循环显示）
		CurrentPresetIndex = (CurrentPresetIndex + 1) % 4;
		RefreshDisplay();
		return;
	}
	LastInteractorPawn = Pawn;

	const FPrimaryAssetId Options[4] = {
		FPrimaryAssetId(TEXT("CCBAttachment"), TEXT("DA_CCB_ExtMag")),
		FPrimaryAssetId(TEXT("CCBAttachment"), TEXT("DA_CCB_ACOG4x")),
		FPrimaryAssetId(TEXT("CCBAttachment"), TEXT("DA_CCB_Silencer")),
		FPrimaryAssetId(TEXT("CCBAttachment"), TEXT("DA_CCB_Foregrip")),
	};
	const FGameplayTag Slots[4] = {
		CCB_Tags::Attachment_Slot_Magazine,
		CCB_Tags::Attachment_Slot_Optic,
		CCB_Tags::Attachment_Slot_Muzzle,
		CCB_Tags::Attachment_Slot_Underbarrel,
	};

	// 逐槽编辑：[F] 取反“当前槽位”配件（装↔卸），随后推进到下一槽
	const int32 SlotIdx = CurrentPresetIndex % 4;
	bool bHasAttachment = false;
	for (const FCCB_WeaponAttachmentState& Attach : CombatComp->GetWeaponPublicState().Attachments)
	{
		if (Attach.SlotTag.MatchesTagExact(Slots[SlotIdx]) && Attach.AttachmentId.IsValid())
		{
			bHasAttachment = true;
			break;
		}
	}
	CombatComp->RequestSetAttachment(Slots[SlotIdx],
		bHasAttachment ? FPrimaryAssetId() : Options[SlotIdx]);

	CurrentPresetIndex = (CurrentPresetIndex + 1) % 4;

	RefreshDisplay();
}

void ACCB_AttachmentModBench::RefreshDisplay()
{
	static const TCHAR* SlotNames[4] = { TEXT("弹匣"), TEXT("瞄具"), TEXT("枪口"), TEXT("下挂") };

	// 显示最近交互者的实时装配状态
	FString SlotsStr;
	if (const APawn* Pawn = LastInteractorPawn.Get(); IsValid(Pawn))
	{
		if (const UCCB_CombatComponent* CombatComp = Pawn->FindComponentByClass<UCCB_CombatComponent>())
		{
			TArray<FString> Summary = const_cast<UCCB_CombatComponent*>(CombatComp)->GetAttachmentDisplaySummary();
			if (Summary.IsEmpty())
			{
				for (int32 i = 0; i < 4; ++i)
				{
					SlotsStr += FString::Printf(TEXT("%s:○无  "), SlotNames[i]);
				}
			}
			else
			{
				for (const FString& Line : Summary)
				{
					SlotsStr += Line + TEXT("  ");
				}
			}
			const int32 MagDelta = const_cast<UCCB_CombatComponent*>(CombatComp)->GetAttachmentMagazineCapacityDelta();
			if (MagDelta != 0)
			{
				SlotsStr += FString::Printf(TEXT("| 弹匣容量%+d"), MagDelta);
			}
		}
	}
	if (SlotsStr.IsEmpty())
	{
		SlotsStr = TEXT("手持武器靠近后按 [F] 逐槽改装");
	}

	const FString StatusStr = FString::Printf(
		TEXT("[F] 切换下一槽并取反: %s\n%s"),
		SlotNames[CurrentPresetIndex % 4], *SlotsStr);

	if (StatusText)
	{
		StatusText->SetText(FText::FromString(StatusStr));
		FCCB_LevelFontUtils::ApplyChineseFont(StatusText);
	}
}
