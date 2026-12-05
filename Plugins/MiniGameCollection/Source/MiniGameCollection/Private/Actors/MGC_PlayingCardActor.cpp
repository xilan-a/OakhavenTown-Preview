// Copyright @Cooker Dev

#include "Actors/MGC_PlayingCardActor.h"

#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "UObject/ConstructorHelpers.h"

AMGC_PlayingCardActor::AMGC_PlayingCardActor()
{
	// 动画按需 Tick（棋盘同款）：仅存在活动动画时开启，收敛后自动关闭省开销
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	// 纯本地表现：不参与网络
	SetReplicates(false);

	CardRoot = CreateDefaultSubobject<USceneComponent>(TEXT("CardRoot"));
	SetRootComponent(CardRoot);

	Body = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Body"));
	Body->SetupAttachment(CardRoot);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMesh(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (CubeMesh.Succeeded())
	{
		Body->SetStaticMesh(CubeMesh.Object);
	}
	// 引擎 Cube（100cm）：缩放为纵向扑克比例 10.4 × 7.2 × 0.12 cm（+X 为牌顶方向，+Y 为牌宽方向）
	Body->SetRelativeScale3D(FVector(0.104f, 0.072f, 0.0012f));
	Body->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Body->SetCollisionResponseToAllChannels(ECR_Ignore);
	Body->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);

	FaceText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("FaceText"));
	FaceText->SetupAttachment(CardRoot); // 挂载于 CardRoot，不继承 Body 的非均匀缩放
	FaceText->SetRelativeLocation(FVector(0.f, 0.f, 0.12f)); // 高于 0.06cm 的盒体顶面，防深度竞争
	FaceText->SetRelativeRotation(FRotator(90.f, 0.f, 180.f)); // 平铺面朝 +Z，字顶朝 CardRoot +X
	FaceText->SetHorizontalAlignment(EHTA_Center);
	FaceText->SetVerticalAlignment(EVRTA_TextCenter);
	FaceText->SetTextRenderColor(FColor::Black);
	FaceText->SetWorldSize(2.8f);
}

void AMGC_PlayingCardActor::InitCard(int32 InCardId, const FMGC_PlayingCard& InCard)
{
	CardId = InCardId;
	Card = InCard;
	FaceLabelOverride = FText::GetEmpty();
	bIsSelected = false;
	bIsHighlighted = false;
	bIsHovered = false;
	// 重建即取消在途发牌演出与 Z 动画（落位/姿态由牌桌重新指定，等价旧行为的瞬时归零）
	bDealInActive = false;
	CurrentZOffset = 0.f;
	TargetZOffset = 0.f;
	UpdateCardTransformAndColor();
	RefreshVisuals();
	UpdateTickEnabled();
}

void AMGC_PlayingCardActor::SetFaceUp(bool bInFaceUp)
{
	bFaceUp = bInFaceUp;
	RefreshVisuals();
}

void AMGC_PlayingCardActor::SetSelected(bool bSelected)
{
	bIsSelected = bSelected;
	UpdateCardTransformAndColor();
	UpdateTickEnabled();
}

void AMGC_PlayingCardActor::SetHighlight(bool bHighlight)
{
	bIsHighlighted = bHighlight;
	UpdateCardTransformAndColor();
	UpdateTickEnabled();
}

void AMGC_PlayingCardActor::SetHovered(bool bHovered)
{
	// 光标逐帧命中会重复调用同值：无变化不开 Tick
	if (bIsHovered == bHovered) return;
	bIsHovered = bHovered;
	UpdateCardTransformAndColor();
	UpdateTickEnabled();
}

void AMGC_PlayingCardActor::PlayDealIn(const FVector& FromLocation, float Duration)
{
	DealInStartLocation = FromLocation;
	// 演出中重掷：保持原落位目标不重定位，仅换起点（避免半途改落位造成跳变）
	if (!bDealInActive)
	{
		DealInEndLocation = GetActorLocation();
	}
	DealInElapsed = 0.f;
	DealInDuration = FMath::Max(Duration, 0.f);

	if (DealInDuration <= KINDA_SMALL_NUMBER)
	{
		// 零时长：直接落位，不起动画
		SetActorLocation(DealInEndLocation);
		bDealInActive = false;
		UpdateTickEnabled();
		return;
	}
	bDealInActive = true;
	UpdateTickEnabled();
}

void AMGC_PlayingCardActor::SetFaceLabel(const FText& InLabel)
{
	FaceLabelOverride = InLabel;
	RefreshVisuals();
}

void AMGC_PlayingCardActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// 发牌/出牌演出：从起点滑入落位（SmoothStep 缓入缓出，棋子滑动同款）
	if (bDealInActive)
	{
		DealInElapsed += DeltaSeconds;
		const float Duration = FMath::Max(DealInDuration, KINDA_SMALL_NUMBER);
		const float Alpha = FMath::Clamp(DealInElapsed / Duration, 0.f, 1.f);
		const float SmoothAlpha = FMath::SmoothStep(0.f, 1.f, Alpha);
		SetActorLocation(FMath::Lerp(DealInStartLocation, DealInEndLocation, SmoothAlpha));

		if (Alpha >= 1.f)
		{
			// 到达后自动精确复位落位
			SetActorLocation(DealInEndLocation);
			bDealInActive = false;
		}
	}

	// 选中/高亮/悬停 Z 抬升平滑趋近
	if (!FMath::IsNearlyEqual(CurrentZOffset, TargetZOffset, 0.01f))
	{
		CurrentZOffset = FMath::FInterpTo(CurrentZOffset, TargetZOffset, DeltaSeconds, ZInterpSpeed);
		if (FMath::IsNearlyEqual(CurrentZOffset, TargetZOffset, 0.01f))
		{
			CurrentZOffset = TargetZOffset; // 收敛吸附，杜绝永久亚毫米长尾
		}
		ApplyZOffset();
	}

	UpdateTickEnabled(); // 无活动动画自动关 Tick
}

void AMGC_PlayingCardActor::UpdateCardTransformAndColor()
{
	// 目标 Z：选中/高亮抬升 + 悬停微抬（Z 本体由 Tick 平滑趋近，见 Tick/ApplyZOffset）
	TargetZOffset = 0.f;
	if (bIsSelected)
	{
		TargetZOffset = 3.5f;
	}
	else if (bIsHighlighted)
	{
		TargetZOffset = 1.5f;
	}
	if (bIsHovered)
	{
		TargetZOffset += 0.8f;
	}

	// 应用当前 Z（未收敛时 Tick 继续趋近；已收敛时与目标一致）
	ApplyZOffset();

	if (FaceText)
	{
		const FColor DefaultColor = (Card.Suit == EMGC_CardSuit::Hearts || Card.Suit == EMGC_CardSuit::Diamonds)
			? FColor(180, 20, 20) : FColor::Black;
		FaceText->SetTextRenderColor(bIsSelected ? FColor(200, 120, 0) : DefaultColor);
	}
}

void AMGC_PlayingCardActor::ApplyZOffset()
{
	if (Body) Body->SetRelativeLocation(FVector(0.f, 0.f, CurrentZOffset));
	if (FaceText)
	{
		FaceText->SetRelativeLocation(FVector(0.f, 0.f, CurrentZOffset + 0.12f));
	}
}

void AMGC_PlayingCardActor::UpdateTickEnabled()
{
	const bool bNeedTick = bDealInActive
		|| !FMath::IsNearlyEqual(CurrentZOffset, TargetZOffset, 0.01f);
	if (bNeedTick != IsActorTickEnabled())
	{
		SetActorTickEnabled(bNeedTick);
	}
}

void AMGC_PlayingCardActor::RefreshVisuals()
{
	if (FaceText)
	{
		FaceText->SetVisibility(bFaceUp);
		// 牌面文字：优先自定义覆盖（小丑牌/商品卡 ASCII 短码），否则回退标准点数花色标签
		const FText Label = FaceLabelOverride.IsEmpty()
			? FText::FromString(Card.ToLabel())
			: FaceLabelOverride;
		FaceText->SetText(Label);

		// 自定义牌面支持多行断行与卡面宽高双向自适应字号
		if (!FaceLabelOverride.IsEmpty())
		{
			TArray<FString> Lines;
			Label.ToString().ParseIntoArray(Lines, TEXT("\n"), false);
			int32 MaxLineLen = 1;
			for (const FString& Line : Lines)
			{
				MaxLineLen = FMath::Max(MaxLineLen, Line.Len());
			}
			const int32 NumLines = FMath::Max(1, Lines.Num());
			const float FitWidth = 6.2f / (static_cast<float>(MaxLineLen) * 0.55f);
			const float FitHeight = 9.0f / (static_cast<float>(NumLines) * 1.15f);
			FaceText->SetWorldSize(FMath::Clamp(FMath::Min(FitWidth, FitHeight), 0.9f, 2.6f));
		}
		else
		{
			FaceText->SetWorldSize(2.8f);
		}
	}
}
