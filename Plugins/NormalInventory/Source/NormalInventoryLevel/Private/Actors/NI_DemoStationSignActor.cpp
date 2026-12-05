// Copyright @Cooker Dev / NormalInventory

#include "Actors/NI_DemoStationSignActor.h"
#include "Components/StaticMeshComponent.h"
#include "Components/WidgetComponent.h"
#include "Components/TextBlock.h"
#include "Components/Border.h"
#include "Components/VerticalBoxSlot.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Solvers/NI_FontUtils.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	FText NormalizeSignboardKeyHints(const FText& InText)
	{
		FString S = InText.ToString();
		if (S.IsEmpty()) return InText;
		const FString Original = S;
		S.ReplaceInline(TEXT("按 Tab / I 打开背包"), TEXT("按 B / I 打开背包"));
		S.ReplaceInline(TEXT("按 Tab 打开背包"), TEXT("按 B / I 打开背包"));
		S.ReplaceInline(TEXT("打开 Tab 背包"), TEXT("打开 B / I 背包"));
		S.ReplaceInline(TEXT("按 F1 "), TEXT("按 Tab "));
		S.ReplaceInline(TEXT("按 F1"), TEXT("按 Tab"));
		S.ReplaceInline(TEXT("[F1]"), TEXT("[Tab]"));
		return (S == Original) ? InText : FText::FromString(S);
	}
}

void UNI_DemoSignboardWidget::SetSignboardData(
	const FText& InTitle,
	const FText& InSteps,
	const FText& InExpected,
	const FText& InCheckpoint,
	const FLinearColor& InAccentColor)
{
	auto StyleTextBlock = [](UTextBlock* TB, const FText& Text, int32 FontSize, bool bBold, const FLinearColor& Color, float BottomMargin)
	{
		if (!TB) return;
		TB->SetText(Text);
		TB->SetAutoWrapText(true);
		TB->SetColorAndOpacity(FSlateColor(Color));
		TB->SetShadowOffset(FVector2D(1.5f, 1.5f));
		TB->SetShadowColorAndOpacity(FLinearColor(0.0f, 0.0f, 0.0f, 0.85f));
		FSlateFontInfo FontInfo = FNI_FontUtils::MakeFontInfo(FontSize, bBold ? TEXT("Bold") : TEXT("Regular"));
		if (!FontInfo.HasValidFont())
		{
			FontInfo = TB->GetFont();
			FontInfo.Size = FontSize;
		}
		TB->SetFont(FontInfo);
		if (UVerticalBoxSlot* VSlot = Cast<UVerticalBoxSlot>(TB->Slot))
		{
			VSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, BottomMargin));
		}
	};

	StyleTextBlock(Text_ZoneTitle, NormalizeSignboardKeyHints(InTitle), 30, true, FLinearColor(1.0f, 0.94f, 0.50f, 1.0f), 14.0f);
	StyleTextBlock(Text_PlayerSteps, NormalizeSignboardKeyHints(InSteps), 21, false, FLinearColor(0.95f, 0.97f, 1.0f, 1.0f), 14.0f);
	StyleTextBlock(Text_ExpectedResult, NormalizeSignboardKeyHints(InExpected), 20, false, FLinearColor(0.68f, 0.96f, 0.76f, 1.0f), 14.0f);
	StyleTextBlock(Text_QACheckpoint, NormalizeSignboardKeyHints(InCheckpoint), 18, true, FLinearColor(0.65f, 0.85f, 1.0f, 0.96f), 0.0f);

	if (Border_Accent)
	{
		FLinearColor DarkenedBg = InAccentColor * 0.14f;
		DarkenedBg.A = 0.98f;
		Border_Accent->SetBrushColor(DarkenedBg);
		Border_Accent->SetPadding(FMargin(32.0f, 24.0f, 32.0f, 24.0f));
	}
}

ANI_DemoStationSignActor::ANI_DemoStationSignActor()
{
	PrimaryActorTick.bCanEverTick = false;

	WidgetDrawSize = FVector2D(1760.f, 1480.f);
	DefaultSignboardWidgetClass = TSoftClassPtr<UNI_DemoSignboardWidget>(
		FSoftClassPath(TEXT("/NormalInventory/NormalInventoryLevel/UI/WBP_NI_Demo_Signboard.WBP_NI_Demo_Signboard_C")));

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	RootComponent = SceneRoot;

	BaseMeshComponent = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BaseMeshComponent"));
	BaseMeshComponent->SetupAttachment(RootComponent);
	BaseMeshComponent->SetCollisionProfileName(TEXT("BlockAll"));
	BaseMeshComponent->SetRelativeLocation(FVector(0.f, 0.f, 30.f));

	BackingBoardMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BackingBoardMesh"));
	BackingBoardMesh->SetupAttachment(RootComponent);
	BackingBoardMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMeshFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (CubeMeshFinder.Succeeded())
	{
		BaseMeshComponent->SetStaticMesh(CubeMeshFinder.Object);
		BaseMeshComponent->SetRelativeScale3D(FVector(0.25f, 0.25f, 0.6f));

		BackingBoardMesh->SetStaticMesh(CubeMeshFinder.Object);
		BackingBoardMesh->SetRelativeLocation(FVector(-3.0f, 0.f, 210.f));
		BackingBoardMesh->SetRelativeScale3D(FVector(0.04f, 3.64f, 3.08f));
	}

	SignWidgetComponent = CreateDefaultSubobject<UWidgetComponent>(TEXT("SignWidgetComponent"));
	SignWidgetComponent->SetupAttachment(RootComponent);
	SignWidgetComponent->SetRelativeLocation(FVector(0.f, 0.f, 210.f));
	SignWidgetComponent->SetRelativeScale3D(FVector(0.20f, 0.20f, 0.20f));
	SignWidgetComponent->SetWidgetSpace(EWidgetSpace::World);
	SignWidgetComponent->SetDrawSize(WidgetDrawSize);
	SignWidgetComponent->SetTwoSided(false);
	SignWidgetComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	BackSignWidgetComponent = CreateDefaultSubobject<UWidgetComponent>(TEXT("BackSignWidgetComponent"));
	BackSignWidgetComponent->SetupAttachment(RootComponent);
	BackSignWidgetComponent->SetRelativeLocation(FVector(-6.0f, 0.f, 210.f));
	BackSignWidgetComponent->SetRelativeRotation(FRotator(0.f, 180.f, 0.f));
	BackSignWidgetComponent->SetRelativeScale3D(FVector(0.20f, 0.20f, 0.20f));
	BackSignWidgetComponent->SetWidgetSpace(EWidgetSpace::World);
	BackSignWidgetComponent->SetDrawSize(WidgetDrawSize);
	BackSignWidgetComponent->SetTwoSided(false);
	BackSignWidgetComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

void ANI_DemoStationSignActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	UpdateSignboardWidget();
}

void ANI_DemoStationSignActor::PostInitializeComponents()
{
	Super::PostInitializeComponents();
	UpdateSignboardWidget();
}

void ANI_DemoStationSignActor::BeginPlay()
{
	Super::BeginPlay();
	UpdateSignboardWidget();
}

void ANI_DemoStationSignActor::UpdateSignboardWidget()
{
	if (!SignWidgetComponent) return;

	WidgetDrawSize.X = FMath::Max(WidgetDrawSize.X, 1760.f);
	WidgetDrawSize.Y = FMath::Max(WidgetDrawSize.Y, 1480.f);
	PlayerStepsText = NormalizeSignboardKeyHints(PlayerStepsText);
	ExpectedResultText = NormalizeSignboardKeyHints(ExpectedResultText);

	const float BoardScale = 0.20f;
	const float WorldWidth = WidgetDrawSize.X * BoardScale;
	const float WorldHeight = WidgetDrawSize.Y * BoardScale;
	const float CenterZ = 62.0f + WorldHeight * 0.5f;

	SignWidgetComponent->SetRelativeScale3D(FVector(BoardScale, BoardScale, BoardScale));
	SignWidgetComponent->SetRelativeLocation(FVector(0.f, 0.f, CenterZ));
	SignWidgetComponent->SetTwoSided(false);

	if (BackingBoardMesh)
	{
		BackingBoardMesh->SetRelativeLocation(FVector(-3.0f, 0.f, CenterZ));
		BackingBoardMesh->SetRelativeScale3D(FVector(0.04f, (WorldWidth + 12.0f) / 100.0f, (WorldHeight + 12.0f) / 100.0f));
	}

	if (GetNetMode() == NM_DedicatedServer) return;

	UClass* ResolvedWidgetClass = SignWidgetComponent->GetWidgetClass();
	if (!ResolvedWidgetClass && !DefaultSignboardWidgetClass.IsNull())
	{
		ResolvedWidgetClass = DefaultSignboardWidgetClass.LoadSynchronous();
		if (ResolvedWidgetClass) SignWidgetComponent->SetWidgetClass(ResolvedWidgetClass);
	}

	auto ConfigureFaceWidget = [&](UWidgetComponent* FaceComp)
	{
		if (!FaceComp) return;
		if (!FaceComp->GetWidgetClass() && ResolvedWidgetClass) FaceComp->SetWidgetClass(ResolvedWidgetClass);
		FaceComp->SetDrawSize(WidgetDrawSize);
		FaceComp->SetWidgetSpace(WidgetSpace);
		if (!FaceComp->GetUserWidgetObject()) FaceComp->InitWidget();
		if (UNI_DemoSignboardWidget* SignWidget = Cast<UNI_DemoSignboardWidget>(FaceComp->GetUserWidgetObject()))
		{
			SignWidget->SetSignboardData(ZoneTitle, PlayerStepsText, ExpectedResultText, QACheckpointText, AccentColor);
			FaceComp->RequestRedraw();
		}
	};

	ConfigureFaceWidget(SignWidgetComponent);

	if (BackSignWidgetComponent)
	{
		BackSignWidgetComponent->SetRelativeScale3D(FVector(BoardScale, BoardScale, BoardScale));
		BackSignWidgetComponent->SetRelativeLocation(FVector(-6.0f, 0.f, CenterZ));
		BackSignWidgetComponent->SetRelativeRotation(FRotator(0.f, 180.f, 0.f));
		BackSignWidgetComponent->SetTwoSided(false);
		ConfigureFaceWidget(BackSignWidgetComponent);
	}
}

void ANI_DemoStationSignActor::SetupSignboardData(
	const FText& InTitle,
	const FText& InSteps,
	const FText& InExpected,
	const FText& InCheckpoint,
	const FLinearColor& InAccentColor)
{
	ZoneTitle = InTitle;
	PlayerStepsText = InSteps;
	ExpectedResultText = InExpected;
	QACheckpointText = InCheckpoint;
	AccentColor = InAccentColor;
	UpdateSignboardWidget();
}
