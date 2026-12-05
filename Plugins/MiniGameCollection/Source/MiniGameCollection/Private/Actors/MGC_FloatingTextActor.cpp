// Copyright @Cooker Dev

#include "Actors/MGC_FloatingTextActor.h"

#include "Components/TextRenderComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Settings/MGC_DeveloperSettings.h"

AMGC_FloatingTextActor::AMGC_FloatingTextActor()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = false;

	TextRender = CreateDefaultSubobject<UTextRenderComponent>(TEXT("TextRender"));
	SetRootComponent(TextRender);
	TextRender->SetHorizontalAlignment(EHTA_Center);
	TextRender->SetVerticalAlignment(EVRTA_TextCenter);
	TextRender->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	TextRender->SetTextRenderColor(FColor::White);
}

void AMGC_FloatingTextActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (RiseSpeed != 0.f) AddActorWorldOffset(FVector(0.f, 0.f, RiseSpeed * DeltaSeconds));

	LifeElapsed += DeltaSeconds;
	if (TextRender && FadeFraction > 0.f)
	{
		const float FadeStart = LifeSeconds * (1.f - FadeFraction);
		if (LifeElapsed >= FadeStart)
		{
			const float FadeSpan = FMath::Max(LifeSeconds - FadeStart, KINDA_SMALL_NUMBER);
			const float FadeAlpha = FMath::Clamp((LifeElapsed - FadeStart) / FadeSpan, 0.f, 1.f);
			TextRender->SetTextRenderColor(FMath::Lerp(BaseColor, FLinearColor::Black, FadeAlpha).ToFColor(true));
		}
	}
}

void AMGC_FloatingTextActor::InitFloatingText(const FText& InText, const FLinearColor& InColor, float InLifeSeconds, float InRiseSpeed, float InWorldSize)
{
	const float DurationScale = FMath::Max(UMGC_DeveloperSettings::GetActiveConfig().FloatingTextDurationScale, 0.1f);
	BaseColor = InColor;
	LifeSeconds = FMath::Max(InLifeSeconds * DurationScale, 0.1f);
	RiseSpeed = InRiseSpeed;
	LifeElapsed = 0.f;

	if (TextRender)
	{
		TextRender->SetText(InText);
		TextRender->SetWorldSize(FMath::Max(InWorldSize, 0.1f));
		TextRender->SetTextRenderColor(BaseColor.ToFColor(true));
	}

	SetLifeSpan(LifeSeconds);
}

AMGC_FloatingTextActor* AMGC_FloatingTextActor::SpawnFloatingText(UWorld* World, const FVector& Location, const FText& Text, const FLinearColor& Color, float LifeSeconds, float RiseSpeed, float WorldSize)
{
	if (!World) return nullptr;
	if (!UMGC_DeveloperSettings::GetActiveConfig().bEnableFloatingTextFeedback) return nullptr;

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Params.ObjectFlags |= RF_Transient;

	AMGC_FloatingTextActor* FloatingText = World->SpawnActor<AMGC_FloatingTextActor>(
		AMGC_FloatingTextActor::StaticClass(), Location, FRotator::ZeroRotator, Params);
	if (!FloatingText) return nullptr;

	FloatingText->InitFloatingText(Text, Color, LifeSeconds, RiseSpeed, WorldSize);

	if (const APlayerController* PC = World->GetFirstPlayerController())
	{
		FVector ViewLocation = FVector::ZeroVector;
		FRotator ViewRotation = FRotator::ZeroRotator;
		PC->GetPlayerViewPoint(ViewLocation, ViewRotation);
		const FVector ToCamera = ViewLocation - Location;
		if (!ToCamera.IsNearlyZero()) FloatingText->SetActorRotation(ToCamera.Rotation());
	}

	return FloatingText;
}
