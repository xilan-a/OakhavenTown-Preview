// Copyright Epic Games, Inc. All Rights Reserved.

#include "Utils/EI_LevelFontUtils.h"
#include "Components/WidgetComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Layout/SBox.h"
#include "Framework/Application/SlateApplication.h"
#include "Styling/CoreStyle.h"
#include "Engine/Font.h"
#include "Engine/FontFace.h"
#include "Materials/MaterialInterface.h"
#include "Settings/EI_InteractionSettings.h"
#include "UObject/ObjectKey.h"
#include "UObject/StrongObjectPtr.h"

namespace EILevelFontInternal
{
	struct FCached3DTextCard
	{
		TWeakObjectPtr<UWidgetComponent> WidgetComp;
		TWeakPtr<STextBlock> TextBlock;
		float AppliedWorldSize = 0.0f;
	};

	static TStrongObjectPtr<UFont> GCachedChineseFont;
	static FSoftObjectPath GCachedChineseFontPath;
	static bool GChineseFontLookupAttempted = false;
	static TMap<TObjectKey<UTextRenderComponent>, FCached3DTextCard> GCachedTextCards;

	static void PruneStaleTextCards()
	{
		for (auto It = GCachedTextCards.CreateIterator(); It; ++It)
		{
			if (!It.Value().WidgetComp.IsValid() || !It.Value().TextBlock.IsValid()) It.RemoveCurrent();
		}
	}

	static bool IsUsableRuntimeFont(const UFont* Font)
	{
		if (!IsValid(Font) || Font->FontCacheType != EFontCacheType::Runtime) return false;
		const FCompositeFont& Composite = Font->GetInternalCompositeFont();
		return Composite.DefaultTypeface.Fonts.Num() > 0 && Composite.DefaultTypeface.Fonts[0].Font.GetFontFaceAsset() != nullptr;
	}
}

void FEI_LevelFontUtils::ShutdownFontCache()
{
	EILevelFontInternal::GCachedChineseFont.Reset();
	EILevelFontInternal::GCachedChineseFontPath.Reset();
	EILevelFontInternal::GChineseFontLookupAttempted = false;
	EILevelFontInternal::GCachedTextCards.Empty();
}

UFont* FEI_LevelFontUtils::GetChineseFont()
{
	if (IsRunningDedicatedServer()) return nullptr;

	const TSoftObjectPtr<UFont>& ConfiguredFont = UEI_InteractionSettings::GetActiveConfig().FallbackChineseFont;
	const FSoftObjectPath DesiredPath = !ConfiguredFont.IsNull()
		? ConfiguredFont.ToSoftObjectPath()
		: FSoftObjectPath(FEI_FeatureConfig::GetDefaultFallbackChineseFontPath());

	if (EILevelFontInternal::GCachedChineseFontPath != DesiredPath)
	{
		EILevelFontInternal::GCachedChineseFontPath = DesiredPath;
		EILevelFontInternal::GCachedChineseFont.Reset();
		EILevelFontInternal::GChineseFontLookupAttempted = false;
	}

	if (EILevelFontInternal::GChineseFontLookupAttempted) return EILevelFontInternal::GCachedChineseFont.Get();
	EILevelFontInternal::GChineseFontLookupAttempted = true;

	// 严禁运行期原地篡改磁盘 UFont 资产的 FontCacheType 或 CompositeFont，也严禁调用 FlushFontCache
	UFont* DiskFont = DesiredPath.IsValid() ? Cast<UFont>(DesiredPath.TryLoad()) : nullptr;
	if (EILevelFontInternal::IsUsableRuntimeFont(DiskFont))
	{
		EILevelFontInternal::GCachedChineseFont.Reset(DiskFont);
		return EILevelFontInternal::GCachedChineseFont.Get();
	}

	// 若磁盘字体不可用或缺少 FontFace，仅构造一次独立瞬态回退字体（不覆写同名对象，不触碰外部插件路径）
	if (UFontFace* PluginFontFace = LoadObject<UFontFace>(nullptr, TEXT("/ExampleInteraction/Fonts/NotoSansSC-Black.NotoSansSC-Black")))
	{
		UFont* TransientFont = NewObject<UFont>(GetTransientPackage(), NAME_None, RF_Transient);
		if (IsValid(TransientFont))
		{
			TransientFont->FontCacheType = EFontCacheType::Runtime;
			FCompositeFont& MutableComposite = TransientFont->GetMutableInternalCompositeFont();
			MutableComposite.DefaultTypeface.Fonts.Reset();
			static const FName TypefaceNames[] = { TEXT("Default"), TEXT("Regular"), TEXT("Bold") };
			for (const FName& TypefaceName : TypefaceNames)
			{
				FTypefaceEntry Entry(TypefaceName);
				Entry.Font = FFontData(PluginFontFace);
				MutableComposite.DefaultTypeface.Fonts.Add(MoveTemp(Entry));
			}
#if WITH_EDITORONLY_DATA
			MutableComposite.MakeDirty();
#endif
			EILevelFontInternal::GCachedChineseFont.Reset(TransientFont);
			return EILevelFontInternal::GCachedChineseFont.Get();
		}
	}

	if (IsValid(DiskFont)) EILevelFontInternal::GCachedChineseFont.Reset(DiskFont);
	return EILevelFontInternal::GCachedChineseFont.Get();
}

UMaterialInterface* FEI_LevelFontUtils::GetTranslucentTextMaterial()
{
	if (IsRunningDedicatedServer()) return nullptr;
	static TWeakObjectPtr<UMaterialInterface> CachedMat;
	if (CachedMat.IsValid()) return CachedMat.Get();

	UMaterialInterface* Loaded = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineMaterials/DefaultTextMaterialTranslucent.DefaultTextMaterialTranslucent"));
	CachedMat = Loaded;
	return Loaded;
}

UMaterialInterface* FEI_LevelFontUtils::GetBasicShapeMaterial()
{
	if (IsRunningDedicatedServer()) return nullptr;
	static TWeakObjectPtr<UMaterialInterface> CachedBasicMat;
	if (CachedBasicMat.IsValid()) return CachedBasicMat.Get();

	// 优先加载可打包的基础材质，彻底移除 Editor-Only 与 Debug 材质路径
	static const TCHAR* CandidatePaths[] = {
		TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"),
		TEXT("/Engine/EngineMaterials/EmissiveMeshMaterial.EmissiveMeshMaterial"),
		TEXT("/Engine/EngineMaterials/Widget3DPassThrough_Opaque_OneSided.Widget3DPassThrough_Opaque_OneSided")
	};

	for (const TCHAR* Path : CandidatePaths)
	{
		if (UMaterialInterface* Candidate = LoadObject<UMaterialInterface>(nullptr, Path))
		{
			CachedBasicMat = Candidate;
			return Candidate;
		}
	}

	return nullptr;
}

FSlateFontInfo FEI_LevelFontUtils::GetChineseSlateFont(int32 FontSize)
{
	UFont* Font = GetChineseFont();
	if (Font) return FSlateFontInfo(Font, FontSize);
	return FCoreStyle::GetDefaultFontStyle("Bold", FontSize);
}

void FEI_LevelFontUtils::ApplyColorToMesh(UStaticMeshComponent* MeshComp, const FLinearColor& Color)
{
	if (IsRunningDedicatedServer() || !IsValid(MeshComp)) return;

	UMaterialInterface* BaseMat = GetBasicShapeMaterial();
	if (!BaseMat) BaseMat = MeshComp->GetMaterial(0);
	if (!BaseMat) return;

	UMaterialInstanceDynamic* MID = Cast<UMaterialInstanceDynamic>(MeshComp->GetMaterial(0));
	if (!MID || MID->Parent != BaseMat)
	{
		MID = UMaterialInstanceDynamic::Create(BaseMat, MeshComp);
		if (MID) MeshComp->SetMaterial(0, MID);
	}

	if (MID)
	{
		TArray<FMaterialParameterInfo> VecParams;
		TArray<FGuid> ParamIds;
		MID->GetAllVectorParameterInfo(VecParams, ParamIds);
		for (const FMaterialParameterInfo& ParamInfo : VecParams)
		{
			MID->SetVectorParameterValueByInfo(ParamInfo, Color);
		}

		MID->SetVectorParameterValue(TEXT("Color"), Color);
		MID->SetVectorParameterValue(TEXT("BaseColor"), Color);
		MID->SetVectorParameterValue(TEXT("CurrentColor"), Color);
		MID->SetVectorParameterValue(TEXT("TintColorAndOpacity"), Color);
		MID->SetVectorParameterValue(TEXT("EmissiveColor"), Color * 0.35f);
	}
}

FString FEI_LevelFontUtils::PhaseToDisplayString(EEI_InteractionPhase Phase)
{
	switch (Phase)
	{
	case EEI_InteractionPhase::Idle:       return TEXT("空闲待命 (Idle)");
	case EEI_InteractionPhase::Aligning:   return TEXT("阶段1: 自动转身对齐中 (Aligning)");
	case EEI_InteractionPhase::Starting:   return TEXT("阶段2: 前摇进场动作中 (Starting)");
	case EEI_InteractionPhase::ActiveLoop: return TEXT("阶段3: 正在交互读条中 (ActiveLoop)");
	case EEI_InteractionPhase::Completing: return TEXT("阶段4: 完成收尾保护期 (Completing)");
	case EEI_InteractionPhase::Aborting:   return TEXT("阶段5: 失败退场硬直期 (Aborting)");
	case EEI_InteractionPhase::Cooldown:   return TEXT("阶段6: 冷却锁定中 (Cooldown)");
	default:                               return TEXT("未知");
	}
}

FString FEI_LevelFontUtils::TriggerToDisplayString(EEI_InteractionTriggerType Trigger)
{
	switch (Trigger)
	{
	case EEI_InteractionTriggerType::EITT_Press:          return TEXT("短按成功 (Press)");
	case EEI_InteractionTriggerType::EITT_Hold:           return TEXT("长按读满成功 (Hold)");
	case EEI_InteractionTriggerType::EITT_MashSuccess:    return TEXT("狂按蓄满成功! (MashSuccess)");
	case EEI_InteractionTriggerType::EITT_MashFail:       return TEXT("停手漏光失败 (MashFail)");
	case EEI_InteractionTriggerType::EITT_TimedSuccess:   return TEXT("合格区间命中成功! (TimedSuccess)");
	case EEI_InteractionTriggerType::EITT_TimedSweetSpot: return TEXT("★完美甜点区间大成功! (SweetSpot)");
	case EEI_InteractionTriggerType::EITT_TimedFail:      return TEXT("时机按错/超时失败 (TimedFail)");
	default:                                              return TEXT("未知");
	}
}

FString FEI_LevelFontUtils::TypeToDisplayString(EEI_InteractionType Type)
{
	switch (Type)
	{
	case EEI_InteractionType::EIT_Press:         return TEXT("短按1下即触发 (Press)");
	case EEI_InteractionType::EIT_Hold:          return TEXT("按住不放读条 (Hold)");
	case EEI_InteractionType::EIT_PressAndHold:  return TEXT("轻点=短按 / 按住=长按 (PressAndHold)");
	case EEI_InteractionType::EIT_HoldWithDecay: return TEXT("按住蓄力 / 松手缓慢回退 (HoldWithDecay)");
	case EEI_InteractionType::EIT_Mash:          return TEXT("连续快速狂按E键 (Mash)");
	case EEI_InteractionType::EIT_TimedWindow:   return TEXT("按第1下E启动游标 -> 进区按第2下E刹停 (TimedWindow)");
	default:                                     return TEXT("未知");
	}
}

FString FEI_LevelFontUtils::BuildVisualProgressBar(
	EEI_InteractionType Type,
	float CurrentProgress,
	float WinStart,
	float WinEnd,
	float SweetStart,
	float SweetEnd,
	bool bIsNotifyQTE)
{
	const float Clamped = FMath::Clamp(CurrentProgress, 0.0f, 1.0f);
	const int32 TotalSegments = 20;

	if (Type == EEI_InteractionType::EIT_TimedWindow || bIsNotifyQTE)
	{
		const bool bRunning = (Clamped > 0.001f);
		const int32 CursorIdx = FMath::Clamp(FMath::RoundToInt(Clamped * (TotalSegments - 1)), 0, TotalSegments - 1);

		FString Bar = TEXT("[");
		for (int32 i = 0; i < TotalSegments; ++i)
		{
			const float SegPos = (static_cast<float>(i) + 0.5f) / static_cast<float>(TotalSegments);
			if (bRunning && i == CursorIdx)
			{
				Bar += TEXT("▲");
			}
			else if (SegPos >= SweetStart && SegPos <= SweetEnd)
			{
				Bar += TEXT("★");
			}
			else if (SegPos >= WinStart && SegPos <= WinEnd)
			{
				Bar += TEXT("▒");
			}
			else
			{
				Bar += TEXT("░");
			}
		}
		Bar += TEXT("]");

		FString Hint;
		if (!bRunning)
		{
			Hint = TEXT("▶ 第1步: 先点按 1 下 [E] 启动游标▲ (勿长按!)");
		}
		else if (Clamped >= SweetStart && Clamped <= SweetEnd)
		{
			Hint = FString::Printf(TEXT("★ %.0f%% 已进【★完美区】！立刻点按第 2 下 [E]！"), Clamped * 100.f);
		}
		else if (Clamped >= WinStart && Clamped <= WinEnd)
		{
			Hint = FString::Printf(TEXT("✓ %.0f%% 已进【▒合格区】！现在按 [E] 或等 ★完美区！"), Clamped * 100.f);
		}
		else if (Clamped < WinStart)
		{
			Hint = FString::Printf(TEXT("[等待] 游标 %.0f%% 还没进区，先别按 [E]！等走到 ▒ 或 ★ 再按！"), Clamped * 100.f);
		}
		else
		{
			Hint = FString::Printf(TEXT("[!] 游标 %.0f%% 已过区！即将超时失败..."), Clamped * 100.f);
		}
		return FString::Printf(TEXT("校准尺: %s (░失败区 | ▒%.0f~%.0f%%合格 | ★%.0f~%.0f%%完美) -> %s"),
			*Bar, WinStart * 100.f, WinEnd * 100.f, SweetStart * 100.f, SweetEnd * 100.f, *Hint);
	}

	if (Type == EEI_InteractionType::EIT_Mash)
	{
		const int32 Filled = FMath::RoundToInt(Clamped * TotalSegments);
		FString Bar = TEXT("[");
		for (int32 i = 0; i < TotalSegments; ++i)
		{
			Bar += (i < Filled) ? TEXT("█") : TEXT("░");
		}
		Bar += TEXT("]");
		const FString MashHint = (Clamped > 0.001f)
			? FString::Printf(TEXT("★ %.0f%% 快继续狂按 [E] 键！停手会漏光归零！"), Clamped * 100.f)
			: TEXT("▶ 请连续、快速点按 [E] 键把槽顶满 (按住不放无效!)");
		return FString::Printf(TEXT("狂按蓄力槽: %s -> %s"), *Bar, *MashHint);
	}

	if (Type == EEI_InteractionType::EIT_Hold || Type == EEI_InteractionType::EIT_PressAndHold || Type == EEI_InteractionType::EIT_HoldWithDecay)
	{
		const int32 Filled = FMath::RoundToInt(Clamped * TotalSegments);
		FString Bar = TEXT("[");
		for (int32 i = 0; i < TotalSegments; ++i)
		{
			Bar += (i < Filled) ? TEXT("█") : TEXT("░");
		}
		Bar += TEXT("]");
		return FString::Printf(TEXT("长按进度槽: %s %.0f%%"), *Bar, Clamped * 100.f);
	}

	return TEXT("点按模式：无需读条，按 1 下 [E] 键立即触发");
}

void FEI_LevelFontUtils::ApplyChineseFont(
	UTextRenderComponent* TextComp,
	float WorldSize,
	EHorizTextAligment HorizAlign,
	EVerticalTextAligment VertAlign)
{
	if (!IsValid(TextComp)) return;

	const float EffectiveWorldSize = (WorldSize > 0.0f) ? WorldSize : (TextComp->WorldSize > 0.0f ? TextComp->WorldSize : 20.0f);
	TextComp->SetWorldSize(EffectiveWorldSize);
	TextComp->SetHorizontalAlignment(HorizAlign);
	TextComp->SetVerticalAlignment(VertAlign);

	if (IsRunningDedicatedServer()) return;

	UFont* Font = GetChineseFont();
	if (Font && Font->FontCacheType == EFontCacheType::Offline) TextComp->SetFont(Font);
	if (UMaterialInterface* Mat = GetTranslucentTextMaterial()) TextComp->SetTextMaterial(Mat);

	if (!FSlateApplication::IsInitialized()) return;

	AActor* Owner = TextComp->GetOwner();
	if (!IsValid(Owner)) return;

	EILevelFontInternal::PruneStaleTextCards();

	const TObjectKey<UTextRenderComponent> CompKey(TextComp);
	if (EILevelFontInternal::FCached3DTextCard* Existing = EILevelFontInternal::GCachedTextCards.Find(CompKey))
	{
		if (Existing->WidgetComp.IsValid() && Existing->TextBlock.IsValid() && FMath::IsNearlyEqual(Existing->AppliedWorldSize, EffectiveWorldSize))
		{
			TSharedPtr<STextBlock> Block = Existing->TextBlock.Pin();
			Block->SetText(TextComp->Text);
			Block->SetColorAndOpacity(FSlateColor(FLinearColor(TextComp->TextRenderColor)));
			Existing->WidgetComp->RequestRenderUpdate();
			TextComp->SetHiddenInGame(true);
			TextComp->SetVisibility(false, false);
			return;
		}
	}

	UWidgetComponent* WidgetComp = nullptr;
	for (USceneComponent* Child : TextComp->GetAttachChildren())
	{
		if (UWidgetComponent* ExistingWidget = Cast<UWidgetComponent>(Child))
		{
			if (ExistingWidget->ComponentHasTag(FName(TEXT("LevelFont3DWidget"))))
			{
				WidgetComp = ExistingWidget;
				break;
			}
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

	const bool bIsBanner = (EffectiveWorldSize >= 26.0f);
	const int32 FontSize = bIsBanner ? 21 : 12;
	const float BaseScale = bIsBanner
		? (EffectiveWorldSize / static_cast<float>(FontSize)) * 0.35f
		: (EffectiveWorldSize / static_cast<float>(FontSize)) * 0.18f;

	if (!IsValid(WidgetComp))
	{
		const FName WidgetName = MakeUniqueObjectName(Owner, UWidgetComponent::StaticClass(), FName(*FString::Printf(TEXT("%s_3DWidget"), *TextComp->GetName())));
		WidgetComp = NewObject<UWidgetComponent>(Owner, UWidgetComponent::StaticClass(), WidgetName, RF_Transient);
		if (IsValid(WidgetComp))
		{
			WidgetComp->SetFlags(RF_Transient);
			WidgetComp->ComponentTags.AddUnique(FName(TEXT("LevelFont3DWidget")));
			WidgetComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			WidgetComp->SetCollisionResponseToAllChannels(ECR_Ignore);
			WidgetComp->SetGenerateOverlapEvents(false);
			WidgetComp->SetWidgetSpace(EWidgetSpace::World);
			WidgetComp->SetTwoSided(true);
			WidgetComp->SetManuallyRedraw(true);
			WidgetComp->SetTickWhenOffscreen(false);
			WidgetComp->RegisterComponent();
			WidgetComp->AttachToComponent(TextComp, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
			WidgetComp->SetRelativeLocation(FVector(2.0f, 0.0f, 0.0f));
			WidgetComp->SetRelativeRotation(FRotator::ZeroRotator);
		}
	}

	if (IsValid(WidgetComp))
	{
		WidgetComp->SetFlags(RF_Transient);
		WidgetComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		WidgetComp->SetCollisionResponseToAllChannels(ECR_Ignore);
		WidgetComp->SetManuallyRedraw(true);
		WidgetComp->SetTickWhenOffscreen(false);
		const FVector2D CardDrawSize = bIsBanner ? FVector2D(1024.0f, 320.0f) : FVector2D(512.0f, 256.0f);
		WidgetComp->SetDrawSize(CardDrawSize);
		WidgetComp->SetUsingAbsoluteScale(true);
		WidgetComp->SetWorldScale3D(FVector(BaseScale, BaseScale, BaseScale));
		WidgetComp->SetPivot(Pivot);
		WidgetComp->SetBlendMode(EWidgetBlendMode::Transparent);

		static TWeakObjectPtr<UMaterialInterface> CachedWidgetTranslucentMat;
		if (!CachedWidgetTranslucentMat.IsValid()) CachedWidgetTranslucentMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineMaterials/Widget3DPassThrough_Translucent.Widget3DPassThrough_Translucent"));
		if (CachedWidgetTranslucentMat.IsValid()) WidgetComp->SetMaterial(0, CachedWidgetTranslucentMat.Get());

		FSlateFontInfo FontInfo = Font ? FSlateFontInfo(Font, FontSize) : FCoreStyle::GetDefaultFontStyle("Bold", FontSize);
		FontInfo.OutlineSettings = FFontOutlineSettings(1, FLinearColor(0.0f, 0.0f, 0.0f, 0.95f));

		TSharedRef<STextBlock> TextBlock = SNew(STextBlock)
			.Text(TextComp->Text)
			.Font(FontInfo)
			.ColorAndOpacity(FSlateColor(FLinearColor(TextComp->TextRenderColor)))
			.ShadowColorAndOpacity(FLinearColor(0.0f, 0.0f, 0.0f, 0.95f))
			.ShadowOffset(FVector2D(1.0f, 1.0f))
			.AutoWrapText(true)
			.Justification(Justify);

		TSharedRef<SWidget> RootWidget = SNew(SBox)
			.HAlign(HAlign_Fill)
			.VAlign(SlateVAlign)
			[
				TextBlock
			];

		WidgetComp->SetSlateWidget(RootWidget);
		WidgetComp->SetHiddenInGame(false);
		WidgetComp->SetVisibility(true);
		WidgetComp->RequestRenderUpdate();

		EILevelFontInternal::FCached3DTextCard& Entry = EILevelFontInternal::GCachedTextCards.FindOrAdd(CompKey);
		Entry.WidgetComp = WidgetComp;
		Entry.TextBlock = TextBlock;
		Entry.AppliedWorldSize = EffectiveWorldSize;
	}

	TextComp->SetHiddenInGame(true);
	TextComp->SetVisibility(false, false);
}

void FEI_LevelFontUtils::RefreshChineseFontText(UTextRenderComponent* TextComp)
{
	if (!IsValid(TextComp) || IsRunningDedicatedServer() || !FSlateApplication::IsInitialized()) return;

	const TObjectKey<UTextRenderComponent> CompKey(TextComp);
	if (EILevelFontInternal::FCached3DTextCard* Existing = EILevelFontInternal::GCachedTextCards.Find(CompKey))
	{
		if (Existing->WidgetComp.IsValid() && Existing->TextBlock.IsValid())
		{
			TSharedPtr<STextBlock> Block = Existing->TextBlock.Pin();
			Block->SetText(TextComp->Text);
			Block->SetColorAndOpacity(FSlateColor(FLinearColor(TextComp->TextRenderColor)));
			Existing->WidgetComp->RequestRenderUpdate();
			return;
		}
	}

	ApplyChineseFont(TextComp, TextComp->WorldSize, TextComp->HorizontalAlignment, TextComp->VerticalAlignment);
}
