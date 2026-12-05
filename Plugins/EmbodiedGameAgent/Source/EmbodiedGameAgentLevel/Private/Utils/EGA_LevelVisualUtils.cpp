// Copyright Cooker Project. All Rights Reserved.

#include "Utils/EGA_LevelVisualUtils.h"

#include "Components/PrimitiveComponent.h"
#include "Components/WidgetComponent.h"
#include "Engine/Font.h"
#include "Engine/FontFace.h"
#include "Framework/Application/SlateApplication.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Misc/App.h"
#include "Misc/Paths.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Text/STextBlock.h"

namespace EGA_LevelVisualUtilsPrivate
{
	static UMaterialInterface* ResolveTintableParentMaterial()
	{
		static TWeakObjectPtr<UMaterialInterface> CachedTintMat;
		if (CachedTintMat.IsValid()) return CachedTintMat.Get();

		static const TCHAR* CandidatePaths[] = {
			TEXT("/CoreCombat/Materials/MI_DefaultColorway.MI_DefaultColorway"),
			TEXT("/Engine/MapTemplates/Materials/BasicAsset01.BasicAsset01"),
			TEXT("/Engine/MapTemplates/Materials/BasicAsset02.BasicAsset02"),
			TEXT("/Engine/MapTemplates/Materials/BasicAsset03.BasicAsset03"),
			TEXT("/Engine/VREditor/BasicMeshes/M_Floor_01.M_Floor_01"),
			TEXT("/Engine/EditorMaterials/WidgetMaterial_Z.WidgetMaterial_Z"),
			TEXT("/Engine/EngineDebugMaterials/DebugMeshMaterial.DebugMeshMaterial"),
			TEXT("/Engine/EngineMaterials/EmissiveMeshMaterial.EmissiveMeshMaterial"),
			TEXT("/Engine/EngineMaterials/Widget3DPassThrough_Opaque_OneSided.Widget3DPassThrough_Opaque_OneSided"),
			TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")
		};

		for (const TCHAR* Path : CandidatePaths)
		{
			UMaterialInterface* Candidate = LoadObject<UMaterialInterface>(nullptr, Path);
			if (!IsValid(Candidate)) continue;

			TArray<FMaterialParameterInfo> VecParams;
			TArray<FGuid> ParamIds;
			Candidate->GetAllVectorParameterInfo(VecParams, ParamIds);
			if (VecParams.Num() > 0)
			{
				CachedTintMat = Candidate;
				return Candidate;
			}
		}

		UMaterialInterface* BasicFallback = LoadObject<UMaterialInterface>(
			nullptr,
			TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
		CachedTintMat = BasicFallback;
		return BasicFallback;
	}
}

UFont* FEGA_LevelVisualUtils::GetShowcaseRuntimeFont()
{
	static TWeakObjectPtr<UFont> CachedRuntimeFont;
	if (CachedRuntimeFont.IsValid()) return CachedRuntimeFont.Get();

	// NOTE: CoreCombat / CoreGAS / UDSController `NotoSansSC-Black_Font` assets reference a nonexistent
	// `/SimpleDialogue_Quest/Widget/Font/NotoSansSC-Black` face (LoadErrors) -> only self-consistent sources are listed.
	static const TCHAR* CandidateFontPaths[] = {
		TEXT("/ExampleInteraction/Fonts/NotoSansSC-Black_Font.NotoSansSC-Black_Font"),
		TEXT("/HomelandBuilder/Art/Fonts/NotoSansSC-Black_Font.NotoSansSC-Black_Font"),
		TEXT("/SimpleDialogue_Quest/UI/Font/NotoSansSC-Black_Font.NotoSansSC-Black_Font"),
		TEXT("/GeneralWorldMap/GeneralWorldMapLevel/Font/NotoSansSC-Black_Font.NotoSansSC-Black_Font"),
		TEXT("/Engine/EngineFonts/Roboto.Roboto")
	};

	static const TCHAR* CandidateFacePaths[] = {
		TEXT("/ExampleInteraction/Fonts/NotoSansSC-Black.NotoSansSC-Black"),
		TEXT("/HomelandBuilder/Art/Fonts/NotoSansSC-Black.NotoSansSC-Black"),
		TEXT("/SimpleDialogue_Quest/UI/Font/NotoSansSC-Black.NotoSansSC-Black"),
		TEXT("/GeneralWorldMap/GeneralWorldMapLevel/Font/NotoSansSC-Black.NotoSansSC-Black")
	};

	UFontFace* LoadedFace = nullptr;
	for (const TCHAR* FacePath : CandidateFacePaths)
	{
		LoadedFace = LoadObject<UFontFace>(nullptr, FacePath);
		if (IsValid(LoadedFace)) break;
	}

	// Composite UFont assets are only needed when no raw font face could be resolved.
	UFont* LoadedFont = nullptr;
	if (!IsValid(LoadedFace))
	{
		for (const TCHAR* FontPath : CandidateFontPaths)
		{
			LoadedFont = LoadObject<UFont>(nullptr, FontPath);
			if (IsValid(LoadedFont)) break;
		}
	}

	UFont* RuntimeFont = NewObject<UFont>(
		GetTransientPackage(),
		MakeUniqueObjectName(GetTransientPackage(), UFont::StaticClass(), TEXT("EGA_ShowcaseRuntimeChineseFont")),
		RF_Transient);
	if (IsValid(RuntimeFont))
	{
		RuntimeFont->AddToRoot();
		RuntimeFont->FontCacheType = EFontCacheType::Runtime;
		RuntimeFont->LegacyFontSize = 12;

		FCompositeFont& MutableComposite = RuntimeFont->GetMutableInternalCompositeFont();
		if (IsValid(LoadedFace))
		{
			MutableComposite.DefaultTypeface.Fonts.Reset();
			static const FName TypefaceNames[] = { TEXT("Default"), TEXT("Regular"), TEXT("Bold") };
			for (const FName& TypefaceName : TypefaceNames)
			{
				FTypefaceEntry Entry(TypefaceName);
				Entry.Font = FFontData(LoadedFace);
				MutableComposite.DefaultTypeface.Fonts.Add(MoveTemp(Entry));
			}
		}
		else if (IsValid(LoadedFont))
		{
			MutableComposite = LoadedFont->GetInternalCompositeFont();
		}

		const FString FallbackTtfPath = FPaths::EngineContentDir() / TEXT("Slate/Fonts/DroidSansFallback.ttf");
		if (FPaths::FileExists(FallbackTtfPath))
		{
			MutableComposite.FallbackTypeface.Typeface.Fonts.Reset();
			FTypefaceEntry FallbackEntry(TEXT("Default"));
			FallbackEntry.Font = FFontData(FallbackTtfPath, EFontHinting::Default, EFontLoadingPolicy::LazyLoad);
			MutableComposite.FallbackTypeface.Typeface.Fonts.Add(MoveTemp(FallbackEntry));
		}

		if (FApp::CanEverRender() && FSlateApplication::IsInitialized())
		{
			if (FSlateRenderer* Renderer = FSlateApplication::Get().GetRenderer())
			{
				Renderer->FlushFontCache(TEXT("FEGA_LevelVisualUtils::GetShowcaseRuntimeFont"));
			}
		}
	}

	CachedRuntimeFont = RuntimeFont;
	return RuntimeFont;
}

FSlateFontInfo FEGA_LevelVisualUtils::GetShowcaseSlateFont(int32 Size)
{
	const int32 ClampedSize = FMath::Clamp(Size, 6, 128);
	if (UFont* RuntimeFont = GetShowcaseRuntimeFont()) return FSlateFontInfo(RuntimeFont, ClampedSize, TEXT("Regular"));
	return FCoreStyle::GetDefaultFontStyle("Regular", ClampedSize);
}

FSlateFontInfo FEGA_LevelVisualUtils::GetShowcaseBoldSlateFont(int32 Size)
{
	const int32 ClampedSize = FMath::Clamp(Size, 6, 128);
	if (UFont* RuntimeFont = GetShowcaseRuntimeFont()) return FSlateFontInfo(RuntimeFont, ClampedSize, TEXT("Bold"));
	return FCoreStyle::GetDefaultFontStyle("Bold", ClampedSize);
}

UFont* FEGA_LevelVisualUtils::GetShowcaseTextRenderFont()
{
	static TWeakObjectPtr<UFont> CachedTextRenderFont;
	if (CachedTextRenderFont.IsValid()) return CachedTextRenderFont.Get();

	static const TCHAR* CandidateTextRenderFonts[] = {
		TEXT("/ExampleInteraction/Fonts/NotoSansSC-Black_Font.NotoSansSC-Black_Font"),
		TEXT("/HomelandBuilder/Art/Fonts/NotoSansSC-Black_Font.NotoSansSC-Black_Font"),
		TEXT("/Engine/EngineFonts/RobotoDistanceField.RobotoDistanceField"),
		TEXT("/Engine/EngineFonts/Roboto.Roboto")
	};

	for (const TCHAR* Path : CandidateTextRenderFonts)
	{
		UFont* Candidate = LoadObject<UFont>(nullptr, Path);
		if (!IsValid(Candidate)) continue;
		if (Candidate->FontCacheType == EFontCacheType::Offline)
		{
			CachedTextRenderFont = Candidate;
			return Candidate;
		}
	}

	UFont* DistanceFieldFallback = LoadObject<UFont>(
		nullptr,
		TEXT("/Engine/EngineFonts/RobotoDistanceField.RobotoDistanceField"));
	if (IsValid(DistanceFieldFallback))
	{
		CachedTextRenderFont = DistanceFieldFallback;
		return DistanceFieldFallback;
	}

	UFont* RuntimeFallback = GetShowcaseRuntimeFont();
	CachedTextRenderFont = RuntimeFallback;
	return RuntimeFallback;
}

UMaterialInterface* FEGA_LevelVisualUtils::GetTranslucentTextMaterial()
{
	static TWeakObjectPtr<UMaterialInterface> CachedTextMat;
	if (CachedTextMat.IsValid()) return CachedTextMat.Get();

	UMaterialInterface* Loaded = LoadObject<UMaterialInterface>(
		nullptr,
		TEXT("/Engine/EngineMaterials/DefaultTextMaterialTranslucent.DefaultTextMaterialTranslucent"));
	CachedTextMat = Loaded;
	return Loaded;
}

void FEGA_LevelVisualUtils::ApplyChinese3DText(
	UTextRenderComponent* TextComp,
	float WorldSize,
	EHorizTextAligment HorizAlign,
	EVerticalTextAligment VertAlign)
{
	if (!IsValid(TextComp)) return;

	if (UFont* OfflineFont = GetShowcaseTextRenderFont())
	{
		if (OfflineFont->FontCacheType == EFontCacheType::Offline) TextComp->SetFont(OfflineFont);
	}
	if (UMaterialInterface* TextMat = GetTranslucentTextMaterial()) TextComp->SetTextMaterial(TextMat);

	const float EffectiveWorldSize = (WorldSize > 0.0f)
		? WorldSize
		: ((TextComp->WorldSize > 0.0f) ? TextComp->WorldSize : 28.0f);
	TextComp->SetWorldSize(EffectiveWorldSize);
	TextComp->SetHorizontalAlignment(HorizAlign);
	TextComp->SetVerticalAlignment(VertAlign);

	if (!FApp::CanEverRender() || IsRunningCommandlet() || !FSlateApplication::IsInitialized()) return;

	AActor* Owner = TextComp->GetOwner();
	if (!IsValid(Owner)) return;

	UWidgetComponent* WidgetComp = nullptr;
	for (USceneComponent* Child : TextComp->GetAttachChildren())
	{
		UWidgetComponent* ExistingWidget = Cast<UWidgetComponent>(Child);
		if (IsValid(ExistingWidget) && ExistingWidget->ComponentHasTag(TEXT("EGA_LevelFont3DWidget")))
		{
			WidgetComp = ExistingWidget;
			break;
		}
	}

	FVector2D Pivot(0.5f, 0.5f);
	ETextJustify::Type Justify = ETextJustify::Center;
	if (HorizAlign == EHorizTextAligment::EHTA_Left)
	{
		Pivot.X = 0.0f;
		Justify = ETextJustify::Left;
	}
	else if (HorizAlign == EHorizTextAligment::EHTA_Right)
	{
		Pivot.X = 1.0f;
		Justify = ETextJustify::Right;
	}

	EVerticalAlignment SlateVAlign = VAlign_Center;
	if (VertAlign == EVerticalTextAligment::EVRTA_TextTop)
	{
		Pivot.Y = 0.0f;
		SlateVAlign = VAlign_Top;
	}
	else if (VertAlign == EVerticalTextAligment::EVRTA_TextBottom)
	{
		Pivot.Y = 1.0f;
		SlateVAlign = VAlign_Bottom;
	}

	const bool bIsLargeBanner = (EffectiveWorldSize >= 36.0f);
	const int32 FontSize = bIsLargeBanner ? 44 : 28;
	const float BaseScale = bIsLargeBanner
		? (EffectiveWorldSize / static_cast<float>(FontSize)) * 0.38f
		: (EffectiveWorldSize / static_cast<float>(FontSize)) * 0.24f;

	if (!IsValid(WidgetComp))
	{
		const FName WidgetName = MakeUniqueObjectName(
			Owner,
			UWidgetComponent::StaticClass(),
			FName(*FString::Printf(TEXT("%s_EGA3DWidget"), *TextComp->GetName())));
		WidgetComp = NewObject<UWidgetComponent>(Owner, UWidgetComponent::StaticClass(), WidgetName, RF_Transient);
		if (IsValid(WidgetComp))
		{
			WidgetComp->ComponentTags.AddUnique(TEXT("EGA_LevelFont3DWidget"));
			WidgetComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			WidgetComp->SetCollisionResponseToAllChannels(ECR_Ignore);
			WidgetComp->SetGenerateOverlapEvents(false);
			WidgetComp->SetWidgetSpace(EWidgetSpace::World);
			WidgetComp->SetTwoSided(true);
			WidgetComp->SetBlendMode(EWidgetBlendMode::Transparent);
			WidgetComp->SetTickWhenOffscreen(true);
			WidgetComp->AttachToComponent(TextComp, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
			WidgetComp->SetRelativeLocation(FVector(2.0f, 0.0f, 0.0f));
			WidgetComp->SetRelativeRotation(FRotator::ZeroRotator);
			WidgetComp->RegisterComponent();
		}
	}

	if (IsValid(WidgetComp))
	{
		const FVector2D DrawSize = bIsLargeBanner ? FVector2D(2200.0f, 760.0f) : FVector2D(1280.0f, 460.0f);
		WidgetComp->SetDrawSize(DrawSize);
		WidgetComp->SetUsingAbsoluteScale(true);
		WidgetComp->SetWorldScale3D(FVector(BaseScale, BaseScale, BaseScale));
		WidgetComp->SetPivot(Pivot);

		static TWeakObjectPtr<UMaterialInterface> CachedWidgetTranslucentMat;
		if (!CachedWidgetTranslucentMat.IsValid())
		{
			CachedWidgetTranslucentMat = LoadObject<UMaterialInterface>(
				nullptr,
				TEXT("/Engine/EngineMaterials/Widget3DPassThrough_Translucent.Widget3DPassThrough_Translucent"));
		}
		if (CachedWidgetTranslucentMat.IsValid() && WidgetComp->GetMaterial(0) != CachedWidgetTranslucentMat.Get())
		{
			WidgetComp->SetMaterial(0, CachedWidgetTranslucentMat.Get());
		}

		FSlateFontInfo FontInfo = GetShowcaseBoldSlateFont(FontSize);
		FontInfo.OutlineSettings = FFontOutlineSettings(2, FLinearColor(0.0f, 0.0f, 0.0f, 0.92f));

		struct FBound3DTextWidgetEntry
		{
			TWeakPtr<STextBlock> TextBlock;
			EVerticalAlignment VAlign = VAlign_Center;
		};
		static TMap<TWeakObjectPtr<UWidgetComponent>, FBound3DTextWidgetEntry> BoundWidgetCache;
		if (BoundWidgetCache.Num() > 96)
		{
			for (auto It = BoundWidgetCache.CreateIterator(); It; ++It)
			{
				if (!It.Key().IsValid() || !It.Value().TextBlock.IsValid()) It.RemoveCurrent();
			}
		}

		TSharedPtr<STextBlock> ExistingTextBlock;
		bool bNeedsRebuild = true;
		if (const FBound3DTextWidgetEntry* FoundEntry = BoundWidgetCache.Find(WidgetComp))
		{
			ExistingTextBlock = FoundEntry->TextBlock.Pin();
			if (ExistingTextBlock.IsValid() && FoundEntry->VAlign == SlateVAlign)
			{
				ExistingTextBlock->SetFont(FontInfo);
				ExistingTextBlock->SetJustification(Justify);
				bNeedsRebuild = false;
			}
		}

		if (bNeedsRebuild)
		{
			TWeakObjectPtr<UTextRenderComponent> WeakTextComp(TextComp);
			TSharedRef<STextBlock> TextBlock = SNew(STextBlock)
				.Text_Lambda([WeakTextComp]() -> FText
				{
					if (!WeakTextComp.IsValid()) return FText::GetEmpty();
					return WeakTextComp->Text;
				})
				.Font(FontInfo)
				.ColorAndOpacity_Lambda([WeakTextComp]() -> FSlateColor
				{
					if (!WeakTextComp.IsValid()) return FSlateColor(FLinearColor::White);
					return FSlateColor(FLinearColor(WeakTextComp->TextRenderColor));
				})
				.ShadowColorAndOpacity(FLinearColor(0.0f, 0.0f, 0.0f, 0.92f))
				.ShadowOffset(FVector2D(2.0f, 2.0f))
				.AutoWrapText(true)
				.Justification(Justify);

			TSharedRef<SWidget> RootWidget = SNew(SBox)
				.HAlign(HAlign_Fill)
				.VAlign(SlateVAlign)
				[
					TextBlock
				];

			WidgetComp->SetSlateWidget(RootWidget);
			BoundWidgetCache.Add(WidgetComp, FBound3DTextWidgetEntry{ TextBlock, SlateVAlign });
		}

		WidgetComp->SetVisibility(true);
		WidgetComp->SetHiddenInGame(false);
		WidgetComp->RequestRenderUpdate();
	}

	TextComp->SetHiddenInGame(true);
	TextComp->SetVisibility(false);
}

UMaterialInstanceDynamic* FEGA_LevelVisualUtils::ApplyDynamicTintMaterial(
	UPrimitiveComponent* Comp,
	const FLinearColor& Color,
	float Roughness,
	float EmissiveBoost)
{
	if (!IsValid(Comp)) return nullptr;

	UMaterialInterface* BaseMat = EGA_LevelVisualUtilsPrivate::ResolveTintableParentMaterial();
	if (!IsValid(BaseMat)) BaseMat = Comp->GetMaterial(0);
	if (!IsValid(BaseMat)) return nullptr;

	UMaterialInstanceDynamic* MID = Cast<UMaterialInstanceDynamic>(Comp->GetMaterial(0));
	if (!IsValid(MID) || MID->Parent != BaseMat)
	{
		MID = UMaterialInstanceDynamic::Create(BaseMat, Comp);
		if (IsValid(MID)) Comp->SetMaterial(0, MID);
	}
	if (!IsValid(MID)) return nullptr;

	const float ClampedRoughness = FMath::Clamp(Roughness, 0.05f, 1.0f);
	const float ClampedEmissive = FMath::Max(0.0f, EmissiveBoost);
	const FLinearColor SurfaceTint = FLinearColor(
		Color.R * (1.0f + ClampedEmissive * 0.45f),
		Color.G * (1.0f + ClampedEmissive * 0.45f),
		Color.B * (1.0f + ClampedEmissive * 0.45f),
		Color.A);
	const FLinearColor EmissiveTint = Color * (0.18f + ClampedEmissive);

	TArray<FMaterialParameterInfo> VecParams;
	TArray<FGuid> VecParamIds;
	MID->GetAllVectorParameterInfo(VecParams, VecParamIds);
	for (const FMaterialParameterInfo& ParamInfo : VecParams)
	{
		const FString ParamStr = ParamInfo.Name.ToString();
		if (ParamStr.Contains(TEXT("Emissive"), ESearchCase::IgnoreCase))
		{
			MID->SetVectorParameterValueByInfo(ParamInfo, EmissiveTint);
		}
		else
		{
			MID->SetVectorParameterValueByInfo(ParamInfo, SurfaceTint);
		}
	}

	MID->SetVectorParameterValue(TEXT("Color"), SurfaceTint);
	MID->SetVectorParameterValue(TEXT("BaseColor"), SurfaceTint);
	MID->SetVectorParameterValue(TEXT("Base Color"), SurfaceTint);
	MID->SetVectorParameterValue(TEXT("SurfaceColor"), SurfaceTint);
	MID->SetVectorParameterValue(TEXT("CurrentColor"), SurfaceTint);
	MID->SetVectorParameterValue(TEXT("TintColorAndOpacity"), SurfaceTint);
	MID->SetVectorParameterValue(TEXT("EmissiveColor"), EmissiveTint);

	MID->SetScalarParameterValue(TEXT("Roughness"), ClampedRoughness);
	MID->SetScalarParameterValue(TEXT("EmissiveBoost"), ClampedEmissive);
	return MID;
}

FLinearColor FEGA_LevelVisualUtils::EmotionToTintColor(EEGA_FaceEmotion Emotion)
{
	switch (Emotion)
	{
	case EEGA_FaceEmotion::Joy:
		return FLinearColor(0.96f, 0.76f, 0.16f, 1.0f);
	case EEGA_FaceEmotion::Anger:
		return FLinearColor(0.92f, 0.15f, 0.18f, 1.0f);
	case EEGA_FaceEmotion::Sadness:
		return FLinearColor(0.24f, 0.42f, 0.80f, 1.0f);
	case EEGA_FaceEmotion::Fear:
		return FLinearColor(0.64f, 0.34f, 0.94f, 1.0f);
	case EEGA_FaceEmotion::Disgust:
		return FLinearColor(0.46f, 0.70f, 0.16f, 1.0f);
	case EEGA_FaceEmotion::Surprise:
		return FLinearColor(0.20f, 0.88f, 0.96f, 1.0f);
	case EEGA_FaceEmotion::Contempt:
		return FLinearColor(0.70f, 0.24f, 0.54f, 1.0f);
	case EEGA_FaceEmotion::Suspicion:
		return FLinearColor(0.95f, 0.56f, 0.12f, 1.0f);
	case EEGA_FaceEmotion::Guilt:
		return FLinearColor(0.76f, 0.44f, 0.36f, 1.0f);
	case EEGA_FaceEmotion::Respect:
		return FLinearColor(0.14f, 0.82f, 0.48f, 1.0f);
	case EEGA_FaceEmotion::Amusement:
		return FLinearColor(0.96f, 0.52f, 0.26f, 1.0f);
	case EEGA_FaceEmotion::Neutral:
	default:
		return FLinearColor(0.32f, 0.48f, 0.66f, 1.0f);
	}
}

FLinearColor FEGA_LevelVisualUtils::MicroLeakToTintColor(EEGA_MicroLeakEmotion LeakEmotion)
{
	switch (LeakEmotion)
	{
	case EEGA_MicroLeakEmotion::Panic:
		return FLinearColor(1.00f, 0.22f, 0.38f, 1.0f);
	case EEGA_MicroLeakEmotion::Contempt:
		return FLinearColor(0.84f, 0.24f, 0.68f, 1.0f);
	case EEGA_MicroLeakEmotion::Greed:
		return FLinearColor(1.00f, 0.84f, 0.10f, 1.0f);
	case EEGA_MicroLeakEmotion::FearFlash:
		return FLinearColor(0.72f, 0.38f, 1.00f, 1.0f);
	case EEGA_MicroLeakEmotion::GuiltTwitch:
		return FLinearColor(0.94f, 0.48f, 0.24f, 1.0f);
	case EEGA_MicroLeakEmotion::Glee:
		return FLinearColor(0.30f, 0.96f, 0.56f, 1.0f);
	case EEGA_MicroLeakEmotion::None:
	default:
		return FLinearColor(0.45f, 0.52f, 0.60f, 1.0f);
	}
}

FString FEGA_LevelVisualUtils::EmotionToDisplayString(EEGA_FaceEmotion Emotion)
{
	switch (Emotion)
	{
	case EEGA_FaceEmotion::Joy:
		return TEXT("喜悦");
	case EEGA_FaceEmotion::Anger:
		return TEXT("愤怒");
	case EEGA_FaceEmotion::Sadness:
		return TEXT("悲伤");
	case EEGA_FaceEmotion::Fear:
		return TEXT("恐惧");
	case EEGA_FaceEmotion::Disgust:
		return TEXT("厌恶");
	case EEGA_FaceEmotion::Surprise:
		return TEXT("震惊");
	case EEGA_FaceEmotion::Contempt:
		return TEXT("轻蔑");
	case EEGA_FaceEmotion::Suspicion:
		return TEXT("猜忌");
	case EEGA_FaceEmotion::Guilt:
		return TEXT("心虚");
	case EEGA_FaceEmotion::Respect:
		return TEXT("敬重");
	case EEGA_FaceEmotion::Amusement:
		return TEXT("戏谑");
	case EEGA_FaceEmotion::Neutral:
	default:
		return TEXT("平静");
	}
}

FString FEGA_LevelVisualUtils::MicroLeakToDisplayString(EEGA_MicroLeakEmotion LeakEmotion)
{
	switch (LeakEmotion)
	{
	case EEGA_MicroLeakEmotion::Panic:
		return TEXT("慌乱");
	case EEGA_MicroLeakEmotion::Contempt:
		return TEXT("冷笑");
	case EEGA_MicroLeakEmotion::Greed:
		return TEXT("贪婪");
	case EEGA_MicroLeakEmotion::FearFlash:
		return TEXT("惊惧");
	case EEGA_MicroLeakEmotion::GuiltTwitch:
		return TEXT("心虚");
	case EEGA_MicroLeakEmotion::Glee:
		return TEXT("暗喜");
	case EEGA_MicroLeakEmotion::None:
	default:
		return TEXT("无");
	}
}

FString FEGA_LevelVisualUtils::GestureToDisplayString(EEGA_GestureIntent Gesture)
{
	switch (Gesture)
	{
	case EEGA_GestureIntent::PointFinger:
		return TEXT("指认");
	case EEGA_GestureIntent::Shrug:
		return TEXT("摊手");
	case EEGA_GestureIntent::SlamTable:
		return TEXT("拍桌");
	case EEGA_GestureIntent::CrossArms:
		return TEXT("抱臂");
	case EEGA_GestureIntent::WaveHand:
		return TEXT("挥手");
	case EEGA_GestureIntent::StepBack:
		return TEXT("后退");
	case EEGA_GestureIntent::WipeCounter:
		return TEXT("擦吧台");
	case EEGA_GestureIntent::ReachWeapon:
		return TEXT("按剑");
	case EEGA_GestureIntent::None:
	default:
		return TEXT("站立");
	}
}

FString FEGA_LevelVisualUtils::CognitiveLODToDisplayString(EEGA_CognitiveLOD CognitiveLOD)
{
	switch (CognitiveLOD)
	{
	case EEGA_CognitiveLOD::LOD0_HeroFocus:
		return TEXT("LOD0 聚焦 <5m");
	case EEGA_CognitiveLOD::LOD1_DirectorBystander:
		return TEXT("LOD1 群演 <15m");
	case EEGA_CognitiveLOD::LOD2_SymbolicBackground:
		return TEXT("LOD2 符号 <60m");
	case EEGA_CognitiveLOD::LOD3_MassCrowd:
		return TEXT("LOD3 远景 >60m");
	case EEGA_CognitiveLOD::LOD_SleepIdleQueue:
	default:
		return TEXT("休眠队列");
	}
}

FString FEGA_LevelVisualUtils::CognitiveLODToShortTag(EEGA_CognitiveLOD CognitiveLOD)
{
	switch (CognitiveLOD)
	{
	case EEGA_CognitiveLOD::LOD0_HeroFocus:
		return TEXT("LOD0");
	case EEGA_CognitiveLOD::LOD1_DirectorBystander:
		return TEXT("LOD1");
	case EEGA_CognitiveLOD::LOD2_SymbolicBackground:
		return TEXT("LOD2");
	case EEGA_CognitiveLOD::LOD3_MassCrowd:
		return TEXT("LOD3");
	case EEGA_CognitiveLOD::LOD_SleepIdleQueue:
	default:
		return TEXT("休眠");
	}
}
