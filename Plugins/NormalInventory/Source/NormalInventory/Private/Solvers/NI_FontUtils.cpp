// Copyright @Xilan

#include "Solvers/NI_FontUtils.h"
#include "Engine/Font.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/Paths.h"
#include "Rendering/SlateRenderer.h"
#include "Settings/NI_DeveloperSettings.h"
#include "Styling/CoreStyle.h"

namespace
{
	TWeakObjectPtr<UFont> GCachedChineseFont;
	TWeakObjectPtr<UFont> GOwnedTransientChineseFont;
	FSoftObjectPath GLastAttemptedConfiguredFontPath;
	bool GTransientFallbackAttempted = false;
}

UFont* FNI_FontUtils::GetChineseFont()
{
	const TSoftObjectPtr<UFont>& ConfiguredFont = UNI_DeveloperSettings::GetActiveConfig().FallbackChineseFont;
	const FSoftObjectPath& ConfiguredPath = ConfiguredFont.ToSoftObjectPath();

	// 1. 优先读取配置的 FallbackChineseFont（严格只读，绝不原地修改外部 .uasset 字体资产）。
	if (ConfiguredPath != GLastAttemptedConfiguredFontPath)
	{
		GLastAttemptedConfiguredFontPath = ConfiguredPath;
		if (GCachedChineseFont.Get() != GOwnedTransientChineseFont.Get())
		{
			GCachedChineseFont.Reset();
		}

		if (!ConfiguredPath.IsNull())
		{
			UFont* ExternalFont = ConfiguredFont.Get();
			if (!IsValid(ExternalFont))
			{
				ExternalFont = ConfiguredFont.LoadSynchronous();
			}
			if (IsValid(ExternalFont))
			{
				GCachedChineseFont = ExternalFont;
				return ExternalFont;
			}
		}
	}

	if (UFont* Existing = GCachedChineseFont.Get(); IsValid(Existing)) return Existing;
	if (UFont* OwnedTransient = GOwnedTransientChineseFont.Get(); IsValid(OwnedTransient))
	{
		GCachedChineseFont = OwnedTransient;
		return OwnedTransient;
	}

	// 2. 单次闩锁回退：仅基于引擎自带 DroidSansFallback.ttf 构造插件私有的 Transient UFont。
	if (GTransientFallbackAttempted) return nullptr;
	GTransientFallbackAttempted = true;

	const FString FallbackTtfPath = FPaths::EngineContentDir() / TEXT("Slate/Fonts/DroidSansFallback.ttf");
	if (!FPaths::FileExists(FallbackTtfPath)) return nullptr;

	UFont* TransientFont = NewObject<UFont>(
		GetTransientPackage(),
		MakeUniqueObjectName(GetTransientPackage(), UFont::StaticClass(), TEXT("NI_RuntimeChineseFont")),
		RF_Transient);
	if (!IsValid(TransientFont)) return nullptr;

	TransientFont->AddToRoot();
	TransientFont->FontCacheType = EFontCacheType::Runtime;

	FCompositeFont& MutableComposite = TransientFont->GetMutableInternalCompositeFont();
	MutableComposite.DefaultTypeface.Fonts.Reset();
	static const FName TypefaceNames[] = { TEXT("Default"), TEXT("Regular"), TEXT("Bold") };
	for (const FName& TypefaceName : TypefaceNames)
	{
		FTypefaceEntry Entry(TypefaceName);
		Entry.Font = FFontData(FallbackTtfPath, EFontHinting::Default, EFontLoadingPolicy::LazyLoad);
		MutableComposite.DefaultTypeface.Fonts.Add(MoveTemp(Entry));
	}

	MutableComposite.FallbackTypeface.Typeface.Fonts.Reset();
	FTypefaceEntry FallbackEntry(TEXT("Default"));
	FallbackEntry.Font = FFontData(FallbackTtfPath, EFontHinting::Default, EFontLoadingPolicy::LazyLoad);
	MutableComposite.FallbackTypeface.Typeface.Fonts.Add(MoveTemp(FallbackEntry));

	if (FSlateApplication::IsInitialized())
	{
		if (FSlateRenderer* Renderer = FSlateApplication::Get().GetRenderer())
		{
			Renderer->FlushFontCache(TEXT("FNI_FontUtils::GetChineseFont"));
		}
	}

	GOwnedTransientChineseFont = TransientFont;
	GCachedChineseFont = TransientFont;
	return TransientFont;
}

FSlateFontInfo FNI_FontUtils::MakeFontInfo(int32 Size, FName Typeface)
{
	const int32 ClampedSize = FMath::Max(6, Size);
	if (UFont* Font = GetChineseFont()) return FSlateFontInfo(Font, ClampedSize, Typeface);
	return FCoreStyle::GetDefaultFontStyle(Typeface, ClampedSize);
}

void FNI_FontUtils::Shutdown()
{
	if (UFont* OwnedTransient = GOwnedTransientChineseFont.Get())
	{
		if (OwnedTransient->IsRooted())
		{
			OwnedTransient->RemoveFromRoot();
		}
	}
	GOwnedTransientChineseFont.Reset();
	GCachedChineseFont.Reset();
	GLastAttemptedConfiguredFontPath.Reset();
	GTransientFallbackAttempted = false;
}
