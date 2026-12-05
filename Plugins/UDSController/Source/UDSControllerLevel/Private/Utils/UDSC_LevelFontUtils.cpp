// Copyright (c) 2026 Cooker. All Rights Reserved.

#include "Utils/UDSC_LevelFontUtils.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/TextRenderComponent.h"
#include "Components/UDSC_TimeWeatherComponent.h"
#include "Engine/Font.h"
#include "Engine/FontFace.h"
#include "Engine/World.h"
#include "Fonts/FontCache.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInterface.h"
#include "Misc/App.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"
#include "UObject/ConstructorHelpers.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Text/STextBlock.h"

namespace UDSCLevelFontInternal
{
	static TStrongObjectPtr<UFont> GOwnedRuntimeChineseFont;
	static TWeakObjectPtr<UFont> GCachedDiskChineseFont;
	static TWeakObjectPtr<UFont> GCachedFallback3DFont;
	static TWeakObjectPtr<UMaterialInterface> GCachedFallback3DMat;

	static bool NeedsCompositeFontRepair(const UFont* FontObj)
	{
		if (!FontObj) return false;

		const FCompositeFont& Composite = FontObj->GetInternalCompositeFont();
		if (Composite.DefaultTypeface.Fonts.Num() == 0) return true;

		bool bHasDefault = false;
		bool bHasRegular = false;
		for (const FTypefaceEntry& Entry : Composite.DefaultTypeface.Fonts)
		{
			// Copied .uasset fonts may retain a stale cross-plugin FontFaceAsset path that resolves to nullptr at runtime.
			if (!Entry.Font.GetFontFaceAsset() && Entry.Font.GetFontFilename().IsEmpty()) return true;
			if (!Entry.Font.GetFontFaceAsset()) return true;
			if (Entry.Name == TEXT("Default")) bHasDefault = true;
			if (Entry.Name == TEXT("Regular")) bHasRegular = true;
		}
		return !bHasDefault || !bHasRegular;
	}

	static UFont* ResolveChineseFontAsset()
	{
		if (GOwnedRuntimeChineseFont.IsValid() && !NeedsCompositeFontRepair(GOwnedRuntimeChineseFont.Get())) return GOwnedRuntimeChineseFont.Get();
		if (GCachedDiskChineseFont.IsValid() && !NeedsCompositeFontRepair(GCachedDiskChineseFont.Get())) return GCachedDiskChineseFont.Get();

		UFontFace* FontFace = LoadObject<UFontFace>(nullptr, TEXT("/UDSController/UDSCLevel/Font/NotoSansSC-Black.NotoSansSC-Black"));
		UFont* DiskFont = LoadObject<UFont>(nullptr, TEXT("/UDSController/UDSCLevel/Font/NotoSansSC-Black_Font.NotoSansSC-Black_Font"));

		if (DiskFont && FontFace)
		{
			const bool bNeedModeFix = (DiskFont->FontCacheType != EFontCacheType::Runtime) || (DiskFont->RuntimeFontSource != ERuntimeFontSource::Asset);
			const bool bNeedTypefaceFix = NeedsCompositeFontRepair(DiskFont);

			if (!bNeedModeFix && !bNeedTypefaceFix)
			{
				GCachedDiskChineseFont = DiskFont;
				return DiskFont;
			}

			// Duplicate into TransientPackage before repairing so the on-disk UFont asset is never mutated in-place.
			UFont* TransientCopy = DuplicateObject<UFont>(DiskFont, GetTransientPackage());
			if (!TransientCopy) TransientCopy = NewObject<UFont>(GetTransientPackage(), NAME_None, RF_Transient);
			if (TransientCopy)
			{
				TransientCopy->SetFlags(RF_Transient);
				TransientCopy->ClearFlags(RF_Public | RF_Standalone);
				TransientCopy->FontCacheType = EFontCacheType::Runtime;
				TransientCopy->RuntimeFontSource = ERuntimeFontSource::Asset;

				FCompositeFont& MutableComposite = TransientCopy->GetMutableInternalCompositeFont();
				MutableComposite.DefaultTypeface.Fonts.Reset();
				for (const TCHAR* FaceName : { TEXT("Default"), TEXT("Regular"), TEXT("Bold") })
				{
					FTypefaceEntry Entry{ FName(FaceName) };
					Entry.Font = FFontData(FontFace);
					MutableComposite.DefaultTypeface.Fonts.Add(MoveTemp(Entry));
				}

				if (FSlateApplication::IsInitialized())
				{
					if (FSlateRenderer* Renderer = FSlateApplication::Get().GetRenderer())
					{
						TSharedRef<FSlateFontCache> FontCache = Renderer->GetFontCache();
						FontCache->FlushCompositeFont(MutableComposite);
						FontCache->FlushObject(TransientCopy);
					}
				}

				GOwnedRuntimeChineseFont.Reset(TransientCopy);
				return TransientCopy;
			}
		}

		if (!DiskFont && FontFace)
		{
			UFont* RuntimeFont = NewObject<UFont>(GetTransientPackage(), NAME_None, RF_Transient);
			if (RuntimeFont)
			{
				RuntimeFont->FontCacheType = EFontCacheType::Runtime;
				RuntimeFont->RuntimeFontSource = ERuntimeFontSource::Asset;

				FCompositeFont& MutableComposite = RuntimeFont->GetMutableInternalCompositeFont();
				MutableComposite.DefaultTypeface.Fonts.Reset();
				for (const TCHAR* FaceName : { TEXT("Default"), TEXT("Regular"), TEXT("Bold") })
				{
					FTypefaceEntry Entry{ FName(FaceName) };
					Entry.Font = FFontData(FontFace);
					MutableComposite.DefaultTypeface.Fonts.Add(MoveTemp(Entry));
				}

				if (FSlateApplication::IsInitialized())
				{
					if (FSlateRenderer* Renderer = FSlateApplication::Get().GetRenderer())
					{
						TSharedRef<FSlateFontCache> FontCache = Renderer->GetFontCache();
						FontCache->FlushCompositeFont(MutableComposite);
						FontCache->FlushObject(RuntimeFont);
					}
				}

				GOwnedRuntimeChineseFont.Reset(RuntimeFont);
				return RuntimeFont;
			}
		}

		UFont* FallbackFont = DiskFont;
		if (!FallbackFont) FallbackFont = LoadObject<UFont>(nullptr, TEXT("/Engine/EngineFonts/RobotoDistanceField.RobotoDistanceField"));
		if (!FallbackFont) FallbackFont = LoadObject<UFont>(nullptr, TEXT("/Engine/EngineFonts/Roboto.Roboto"));

		GCachedDiskChineseFont = FallbackFont;
		return FallbackFont;
	}
}

UUDSC_LevelWorldTextWidgetComponent::UUDSC_LevelWorldTextWidgetComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
	SetTickMode(ETickMode::Enabled);
	SetTwoSided(false);
	SetBlendMode(EWidgetBlendMode::Transparent);
	SetOutputDepthAndVelocity(true);
	SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

void UUDSC_LevelWorldTextWidgetComponent::BeginPlay()
{
	Super::BeginPlay();
	if (IsRunningDedicatedServer())
	{
		SetComponentTickEnabled(false);
		return;
	}
	UpdateBillboardFacing();
}

void UUDSC_LevelWorldTextWidgetComponent::TickComponent(float DeltaTime, enum ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	if (bBillboardToCamera && !IsRunningDedicatedServer())
	{
		UpdateBillboardFacing();
	}
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
}

void UUDSC_LevelWorldTextWidgetComponent::SetBillboardToCamera(bool bInBillboard, float InMaxPitchDegrees)
{
	bBillboardToCamera = bInBillboard;
	MaxBillboardPitchDegrees = FMath::Clamp(InMaxPitchDegrees, 0.0f, 80.0f);
}

FRotator UUDSC_LevelWorldTextWidgetComponent::ComputeBillboardWorldRotation(
	const FVector& WidgetLocation,
	const FVector& CameraLocation,
	float MaxPitchDegrees)
{
	const FVector ToCamera = CameraLocation - WidgetLocation;
	if (ToCamera.SizeSquared() < 1.0f) return FRotator::ZeroRotator;

	FRotator LookRot = ToCamera.Rotation();
	LookRot.Pitch = FMath::Clamp(FRotator::NormalizeAxis(LookRot.Pitch), -MaxPitchDegrees, MaxPitchDegrees);
	LookRot.Roll = 0.0f;
	return LookRot;
}

void UUDSC_LevelWorldTextWidgetComponent::UpdateBillboardFacing()
{
	if (!bBillboardToCamera) return;
	UWorld* World = GetWorld();
	if (!World) return;

	APlayerController* LocalPC = nullptr;
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		APlayerController* Candidate = It->Get();
		if (Candidate && Candidate->IsLocalController())
		{
			LocalPC = Candidate;
			break;
		}
	}
	if (!LocalPC) LocalPC = World->GetFirstPlayerController();
	if (!LocalPC) return;

	FVector CamLoc = FVector::ZeroVector;
	FRotator CamRot = FRotator::ZeroRotator;
	if (LocalPC->PlayerCameraManager)
	{
		CamLoc = LocalPC->PlayerCameraManager->GetCameraLocation();
	}
	else
	{
		LocalPC->GetPlayerViewPoint(CamLoc, CamRot);
	}
	UpdateBillboardFacingToLocation(CamLoc);
}

void UUDSC_LevelWorldTextWidgetComponent::UpdateBillboardFacingToLocation(const FVector& CameraLocation)
{
	if (!bBillboardToCamera) return;
	const FVector CompLoc = GetComponentLocation();
	if (FVector::DistSquared(CompLoc, CameraLocation) < 1.0f) return;

	const FRotator NewWorldRot = ComputeBillboardWorldRotation(CompLoc, CameraLocation, MaxBillboardPitchDegrees);
	if (!GetComponentRotation().Equals(NewWorldRot, 0.15f))
	{
		SetWorldRotation(NewWorldRot);
	}
}

FSlateFontInfo FUDSC_LevelFontUtils::GetLevelFont(int32 Size, FName TypefaceName)
{
	const int32 SafeSize = FMath::Max(11, Size);
	const FName EffectiveTypeface = TypefaceName.IsNone() ? FName(TEXT("Regular")) : TypefaceName;
	if (UFont* FontObj = UDSCLevelFontInternal::ResolveChineseFontAsset()) return FSlateFontInfo(FontObj, SafeSize, EffectiveTypeface);
	return FCoreStyle::GetDefaultFontStyle(EffectiveTypeface, SafeSize);
}

void FUDSC_LevelFontUtils::ShutdownFontCaches()
{
	UDSCLevelFontInternal::GOwnedRuntimeChineseFont.Reset();
	UDSCLevelFontInternal::GCachedDiskChineseFont.Reset();
	UDSCLevelFontInternal::GCachedFallback3DFont.Reset();
	UDSCLevelFontInternal::GCachedFallback3DMat.Reset();
}

FString FUDSC_LevelFontUtils::LocalizeWeatherPresetName(FName WeatherId, bool bUseChinese)
{
	if (!bUseChinese) return WeatherId.ToString();
	if (WeatherId == FName(TEXT("Dust"))) return TEXT("沙尘");
	return UUDSC_TimeWeatherComponent::GetChineseWeatherDisplayName(WeatherId).ToString();
}

FString FUDSC_LevelFontUtils::LocalizeSeasonName(FName SeasonId, bool bUseChinese)
{
	if (!bUseChinese) return SeasonId.ToString();
	const FString Name = SeasonId.ToString();
	if (Name.Equals(TEXT("Spring"), ESearchCase::IgnoreCase)) return TEXT("春季");
	if (Name.Equals(TEXT("Summer"), ESearchCase::IgnoreCase)) return TEXT("夏季");
	if (Name.Equals(TEXT("Autumn"), ESearchCase::IgnoreCase) || Name.Equals(TEXT("Fall"), ESearchCase::IgnoreCase)) return TEXT("秋季");
	if (Name.Equals(TEXT("Winter"), ESearchCase::IgnoreCase)) return TEXT("冬季");
	return Name;
}

UUDSC_LevelWorldTextWidgetComponent* FUDSC_LevelFontUtils::SetupChinese3DText(
	UTextRenderComponent* TextComp,
	AActor* OwnerActor,
	bool bBillboardToCamera,
	bool bForceCreateInTests)
{
	if (!TextComp) return nullptr;

	if (!OwnerActor) OwnerActor = TextComp->GetOwner();

	const bool bAllowWidgetCreation = !IsRunningDedicatedServer() && !IsRunningCommandlet() && (!FApp::IsUnattended() || bForceCreateInTests);
	if (OwnerActor && OwnerActor->GetWorld() && bAllowWidgetCreation)
	{
		FSlateFontInfo SlateFont = GetLevelFont(28);
		TWeakObjectPtr<UTextRenderComponent> WeakTextComp(TextComp);
		const FName TagName = FName(*FString::Printf(TEXT("UDSC_3DTextWidget_%s"), *TextComp->GetName()));

		UUDSC_LevelWorldTextWidgetComponent* TargetWidgetComp = nullptr;
		TArray<UUDSC_LevelWorldTextWidgetComponent*> ExistingComps;
		OwnerActor->GetComponents<UUDSC_LevelWorldTextWidgetComponent>(ExistingComps);
		for (UUDSC_LevelWorldTextWidgetComponent* Comp : ExistingComps)
		{
			if (Comp && Comp->ComponentHasTag(TagName))
			{
				TargetWidgetComp = Comp;
				break;
			}
		}

		if (!TargetWidgetComp)
		{
			TargetWidgetComp = NewObject<UUDSC_LevelWorldTextWidgetComponent>(OwnerActor, NAME_None, RF_Transient);
			if (TargetWidgetComp)
			{
				TargetWidgetComp->ComponentTags.Add(TagName);
				OwnerActor->AddInstanceComponent(TargetWidgetComp);
				TargetWidgetComp->SetupAttachment(TextComp);
				TargetWidgetComp->SetRelativeLocation(bBillboardToCamera ? FVector::ZeroVector : FVector(1.5f, 0.0f, 0.0f));
				TargetWidgetComp->SetRelativeRotation(FRotator::ZeroRotator);
				TargetWidgetComp->SetWidgetSpace(EWidgetSpace::World);
				TargetWidgetComp->SetDrawAtDesiredSize(true);
				TargetWidgetComp->SetPivot(FVector2D(0.5f, 0.5f));
				TargetWidgetComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				TargetWidgetComp->SetTwoSided(false);
				TargetWidgetComp->SetBlendMode(EWidgetBlendMode::Transparent);
				TargetWidgetComp->SetOutputDepthAndVelocity(true);
				TargetWidgetComp->SetTickWhenOffscreen(false);
				TargetWidgetComp->SetBillboardToCamera(bBillboardToCamera, 24.0f);

				const float TargetScale = FMath::Max(0.16f, TextComp->WorldSize / 40.0f);
				TargetWidgetComp->SetRelativeScale3D(FVector(TargetScale));

				TSharedRef<STextBlock> SlateText = SNew(STextBlock)
					.Font(SlateFont)
					.Justification(ETextJustify::Center)
					.ShadowOffset(FVector2D(1.6f, 1.6f))
					.ShadowColorAndOpacity(FLinearColor(0.0f, 0.0f, 0.0f, 0.94f))
					.Text_Lambda([WeakTextComp]() -> FText
					{
						return WeakTextComp.IsValid() ? WeakTextComp->Text : FText::GetEmpty();
					})
					.ColorAndOpacity_Lambda([WeakTextComp]() -> FSlateColor
					{
						return WeakTextComp.IsValid()
							? FSlateColor(FLinearColor(WeakTextComp->TextRenderColor))
							: FSlateColor(FLinearColor::White);
					});

				if (bBillboardToCamera)
				{
					TargetWidgetComp->SetSlateWidget(
						SNew(SBox)
						.Padding(FMargin(6.0f, 3.0f))
						.HAlign(HAlign_Center)
						.VAlign(VAlign_Center)
						[
							SNew(SBorder)
							.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
							.BorderBackgroundColor(FLinearColor(0.02f, 0.05f, 0.10f, 0.78f))
							.Padding(FMargin(14.0f, 6.0f))
							.HAlign(HAlign_Center)
							.VAlign(VAlign_Center)
							.Visibility_Lambda([WeakTextComp]() -> EVisibility
							{
								return (WeakTextComp.IsValid() && !WeakTextComp->Text.IsEmpty())
									? EVisibility::SelfHitTestInvisible
									: EVisibility::Collapsed;
							})
							[
								SlateText
							]
						]
					);
				}
				else
				{
					TargetWidgetComp->SetSlateWidget(
						SNew(SBox)
						.Padding(FMargin(14.0f, 8.0f))
						.HAlign(HAlign_Center)
						.VAlign(VAlign_Center)
						[
							SlateText
						]
					);
				}

				TargetWidgetComp->RegisterComponent();
				TargetWidgetComp->UpdateBillboardFacing();
			}
		}
		else
		{
			TargetWidgetComp->SetBillboardToCamera(bBillboardToCamera, 24.0f);
			TargetWidgetComp->UpdateBillboardFacing();
		}

		TextComp->SetHiddenInGame(true);
		TextComp->SetVisibility(false);
		return TargetWidgetComp;
	}

	if (!UDSCLevelFontInternal::GCachedFallback3DFont.IsValid())
	{
		UFont* LoadedFallbackFont = LoadObject<UFont>(nullptr, TEXT("/Engine/EngineFonts/RobotoDistanceField.RobotoDistanceField"));
		if (!LoadedFallbackFont) LoadedFallbackFont = LoadObject<UFont>(nullptr, TEXT("/Engine/EngineFonts/Roboto.Roboto"));
		UDSCLevelFontInternal::GCachedFallback3DFont = LoadedFallbackFont;
	}
	if (!UDSCLevelFontInternal::GCachedFallback3DMat.IsValid())
	{
		UDSCLevelFontInternal::GCachedFallback3DMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineMaterials/DefaultTextMaterialOpaque.DefaultTextMaterialOpaque"));
	}
	if (UFont* FallbackFont = UDSCLevelFontInternal::GCachedFallback3DFont.Get()) TextComp->SetFont(FallbackFont);
	if (UMaterialInterface* FallbackMat = UDSCLevelFontInternal::GCachedFallback3DMat.Get()) TextComp->SetTextMaterial(FallbackMat);
	return nullptr;
}
