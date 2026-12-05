// Copyright @Xilan

#include "Utils/SDQ_ShowcaseFontUtils.h"
#include "SimpleDialogue_QuestLevelModule.h"
#include "Framework/SDQ_ShowcaseGameMode.h"
#include "SimpleDialogue_Quest.h"
#include "Components/TextRenderComponent.h"
#include "Components/WidgetComponent.h"
#include "Components/RichTextBlock.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/DataTable.h"
#include "Engine/Font.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Fonts/SlateFontInfo.h"
#include "Framework/Application/SlateApplication.h"
#include "Materials/Material.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/Package.h"
#include "Widgets/Text/STextBlock.h"
#if WITH_EDITOR
#include "HAL/FileManager.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "UObject/SavePackage.h"
#endif

namespace
{
	TWeakObjectPtr<UFont> GCachedChineseFont;
	TWeakObjectPtr<UMaterialInterface> GCachedTranslucentTextMat;
	TWeakObjectPtr<UMaterialInterface> GCachedWidget3DTranslucentMat;
	TWeakObjectPtr<UMaterial> GCachedMasterMat;
	TWeakObjectPtr<UStaticMesh> GCachedBasicCubeMesh;
}

void FSDQ_ShowcaseFontUtils::ClearCachedResources()
{
	GCachedChineseFont.Reset();
	GCachedTranslucentTextMat.Reset();
	GCachedWidget3DTranslucentMat.Reset();
	GCachedMasterMat.Reset();
	GCachedBasicCubeMesh.Reset();
}

UFont* FSDQ_ShowcaseFontUtils::GetChineseFont()
{
	if (GCachedChineseFont.IsValid()) return GCachedChineseFont.Get();

	const ASDQ_ShowcaseGameMode* GameModeCDO = GetDefault<ASDQ_ShowcaseGameMode>();
	UFont* Loaded = GameModeCDO ? GameModeCDO->ChineseFontAsset.LoadSynchronous() : nullptr;
	if (!Loaded && GameModeCDO) Loaded = GameModeCDO->FallbackFontAsset.LoadSynchronous();
	if (!Loaded) Loaded = LoadObject<UFont>(nullptr, TEXT("/Engine/EngineFonts/RobotoDistanceField.RobotoDistanceField"));
	GCachedChineseFont = Loaded;
	return Loaded;
}

UMaterialInterface* FSDQ_ShowcaseFontUtils::GetTranslucentTextMaterial()
{
	if (GCachedTranslucentTextMat.IsValid()) return GCachedTranslucentTextMat.Get();

	const ASDQ_ShowcaseGameMode* GameModeCDO = GetDefault<ASDQ_ShowcaseGameMode>();
	UMaterialInterface* Loaded = GameModeCDO ? GameModeCDO->DefaultTextTranslucentMaterialAsset.LoadSynchronous() : nullptr;
	if (!Loaded) Loaded = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineMaterials/DefaultTextMaterialTranslucent.DefaultTextMaterialTranslucent"));
	GCachedTranslucentTextMat = Loaded;
	return Loaded;
}

UMaterialInterface* FSDQ_ShowcaseFontUtils::GetWidget3DTranslucentMaterial()
{
	if (GCachedWidget3DTranslucentMat.IsValid()) return GCachedWidget3DTranslucentMat.Get();

	const ASDQ_ShowcaseGameMode* GameModeCDO = GetDefault<ASDQ_ShowcaseGameMode>();
	UMaterialInterface* Loaded = GameModeCDO ? GameModeCDO->Widget3DTranslucentMaterialAsset.LoadSynchronous() : nullptr;
	if (!Loaded) Loaded = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineMaterials/Widget3DPassThrough_Translucent.Widget3DPassThrough_Translucent"));
	GCachedWidget3DTranslucentMat = Loaded;
	return Loaded;
}

UMaterial* FSDQ_ShowcaseFontUtils::GetMasterMaterial()
{
	if (GCachedMasterMat.IsValid()) return GCachedMasterMat.Get();

	const ASDQ_ShowcaseGameMode* GameModeCDO = GetDefault<ASDQ_ShowcaseGameMode>();
	UMaterial* Loaded = GameModeCDO ? GameModeCDO->MasterMaterialAsset.LoadSynchronous() : nullptr;
	GCachedMasterMat = Loaded;
	return Loaded;
}

UStaticMesh* FSDQ_ShowcaseFontUtils::GetBasicCubeMesh()
{
	if (GCachedBasicCubeMesh.IsValid()) return GCachedBasicCubeMesh.Get();

	const ASDQ_ShowcaseGameMode* GameModeCDO = GetDefault<ASDQ_ShowcaseGameMode>();
	UStaticMesh* Loaded = GameModeCDO ? GameModeCDO->BasicCubeMeshAsset.LoadSynchronous() : nullptr;
	if (!Loaded) Loaded = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	GCachedBasicCubeMesh = Loaded;
	return Loaded;
}

UDataTable* FSDQ_ShowcaseFontUtils::GetOrCreateChineseRichTextStyleSet()
{
	FSimpleDialogue_QuestLevelModule* Module = FSimpleDialogue_QuestLevelModule::TryGet();
	if (Module)
	{
		if (UDataTable* Existing = Module->GetChineseRichTextStyleSet()) return Existing;
	}

	UDataTable* Table = NewObject<UDataTable>(GetTransientPackage(), FName(TEXT("DT_SDQ_ChineseRichTextStyleSet")), RF_Transient | RF_Public);
	if (!Table) return nullptr;

	Table->RowStruct = FRichTextStyleRow::StaticStruct();

	UFont* ChineseFont = GetChineseFont();

	auto AddStyleRow = [&](FName RowName, const FLinearColor& Color, int32 FontSize = 18)
	{
		FRichTextStyleRow Row;
		Row.TextStyle.Font = ChineseFont ? FSlateFontInfo(ChineseFont, FontSize) : FCoreStyle::GetDefaultFontStyle("Bold", FontSize);
		Row.TextStyle.ColorAndOpacity = FSlateColor(Color);
		Row.TextStyle.ShadowColorAndOpacity = FLinearColor(0.0f, 0.0f, 0.0f, 0.85f);
		Row.TextStyle.ShadowOffset = FVector2D(1.0f, 1.0f);
		Table->AddRow(RowName, Row);
	};

	// 基础与默认样式（FName 大小写不敏感，仅添加唯一标准行名）
	AddStyleRow(FName(TEXT("Default")), FLinearColor::White, 18);
	AddStyleRow(FName(TEXT("b")), FLinearColor::White, 18);
	AddStyleRow(FName(TEXT("Bold")), FLinearColor::White, 18);

	// 功能高亮与警示标签
	AddStyleRow(FName(TEXT("Highlight")), FLinearColor(1.0f, 0.85f, 0.2f), 18);
	AddStyleRow(FName(TEXT("Warn")), FLinearColor(1.0f, 0.55f, 0.05f), 18);
	AddStyleRow(FName(TEXT("Warning")), FLinearColor(1.0f, 0.55f, 0.05f), 18);
	AddStyleRow(FName(TEXT("Error")), FLinearColor(1.0f, 0.25f, 0.25f), 18);
	AddStyleRow(FName(TEXT("Danger")), FLinearColor(1.0f, 0.25f, 0.25f), 18);
	AddStyleRow(FName(TEXT("Success")), FLinearColor(0.2f, 1.0f, 0.35f), 18);

	// 业务语义标签（交易、金币、任务、信息）
	AddStyleRow(FName(TEXT("Trade")), FLinearColor(0.15f, 0.85f, 1.0f), 18);
	AddStyleRow(FName(TEXT("Gold")), FLinearColor(1.0f, 0.85f, 0.1f), 18);
	AddStyleRow(FName(TEXT("Quest")), FLinearColor(0.85f, 0.4f, 1.0f), 18);
	AddStyleRow(FName(TEXT("Info")), FLinearColor(0.35f, 0.75f, 1.0f), 18);

	// 状态样式（次要/已读/置灰/条件未满足）
	AddStyleRow(FName(TEXT("Muted")), FLinearColor(0.6f, 0.6f, 0.6f, 0.9f), 18);
	AddStyleRow(FName(TEXT("Disabled")), FLinearColor(0.45f, 0.45f, 0.45f, 0.8f), 18);
	AddStyleRow(FName(TEXT("ConditionFail")), FLinearColor(0.45f, 0.45f, 0.45f, 0.8f), 18);

	if (Module) Module->SetChineseRichTextStyleSet(Table);
	return Table;
}

UWidgetComponent* FSDQ_ShowcaseFontUtils::ApplyChineseFont(
	UTextRenderComponent* TextComp,
	float WorldSize,
	EHorizTextAligment HorizAlign,
	EVerticalTextAligment VertAlign,
	const FVector2D& CustomDrawSize,
	float CustomScale,
	const FVector2D& CustomPivot,
	float WrapTextAt,
	const FText& TextOverride,
	TSharedPtr<STextBlock>* OutTextBlock)
{
	if (OutTextBlock) OutTextBlock->Reset();
	if (!TextComp) return nullptr;

	AActor* Owner = TextComp->GetOwner();
	if (!Owner || Owner->HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject)) return nullptr;

	UWorld* World = Owner->GetWorld();
	if (!World || World->bIsTearingDown || World->GetNetMode() == NM_DedicatedServer) return nullptr;

	const FText DisplayText = !TextOverride.IsEmpty() ? TextOverride : TextComp->Text;

	UFont* Font = GetChineseFont();
	const float EffectiveWorldSize = (WorldSize > 0.0f) ? WorldSize : (TextComp->WorldSize > 0.0f ? TextComp->WorldSize : 18.0f);

	if (!FSlateApplication::IsInitialized()) return nullptr;

	// 按目标 TextComp 专属名称精准查重，绝不误删同一 Actor 上的其他 3D 文本组件
	UWidgetComponent* WidgetComp = nullptr;
	const FName TargetWidgetName = FName(*FString::Printf(TEXT("%s_3DWidget"), *TextComp->GetName()));
	const FName TargetWidgetTag = FName(*FString::Printf(TEXT("SDQ_Showcase3DWidget_%s"), *TextComp->GetName()));
	TArray<UWidgetComponent*> ExistingWidgets;
	Owner->GetComponents<UWidgetComponent>(ExistingWidgets);
	for (UWidgetComponent* Existing : ExistingWidgets)
	{
		if (Existing && (Existing->GetFName() == TargetWidgetName || Existing->ComponentHasTag(TargetWidgetTag)))
		{
			if (!WidgetComp)
			{
				WidgetComp = Existing;
			}
			else
			{
				Existing->DestroyComponent();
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

	if (VertAlign == EVerticalTextAligment::EVRTA_TextTop)
	{
		Pivot.Y = 0.0f;
	}
	else if (VertAlign == EVerticalTextAligment::EVRTA_TextBottom)
	{
		Pivot.Y = 1.0f;
	}

	if (CustomPivot.X >= 0.0f && CustomPivot.Y >= 0.0f)
	{
		Pivot = CustomPivot;
	}

	const FVector2D FinalDrawSize = (CustomDrawSize.X > 0.0f && CustomDrawSize.Y > 0.0f) ? CustomDrawSize : FVector2D(1600.0f, 900.0f);
	const float BaseScale = (CustomScale > 0.0f) ? CustomScale : ((EffectiveWorldSize / 24.0f) * 0.26f);
	const float EffectiveWrapAt = (WrapTextAt > 0.0f) ? WrapTextAt : (FinalDrawSize.X - 40.0f);

	const int32 FontSize = (EffectiveWorldSize >= 24.0f) ? 46 : (EffectiveWorldSize >= 20.0f ? 38 : (EffectiveWorldSize >= 14.0f ? 32 : 26));
	FSlateFontInfo FontInfo = Font ? FSlateFontInfo(Font, FontSize) : FCoreStyle::GetDefaultFontStyle("Bold", FontSize);

	if (!WidgetComp)
	{
		WidgetComp = NewObject<UWidgetComponent>(Owner, UWidgetComponent::StaticClass(), TargetWidgetName);
		if (WidgetComp)
		{
			WidgetComp->ComponentTags.AddUnique(TargetWidgetTag);
			WidgetComp->RegisterComponent();

			USceneComponent* AttachParent = TextComp->GetAttachParent() ? TextComp->GetAttachParent() : Owner->GetRootComponent();
			WidgetComp->AttachToComponent(AttachParent, FAttachmentTransformRules::KeepRelativeTransform);
			WidgetComp->SetRelativeLocation(TextComp->GetRelativeLocation());
			WidgetComp->SetRelativeRotation(TextComp->GetRelativeRotation());

			WidgetComp->SetWidgetSpace(EWidgetSpace::World);
			WidgetComp->SetTwoSided(true);

			if (UMaterialInterface* TranslucentMat = GetWidget3DTranslucentMaterial())
			{
				WidgetComp->SetMaterial(0, TranslucentMat);
			}
		}
	}

	if (WidgetComp)
	{
		USceneComponent* AttachParent = TextComp->GetAttachParent() ? TextComp->GetAttachParent() : Owner->GetRootComponent();
		if (AttachParent && WidgetComp->GetAttachParent() != AttachParent)
		{
			WidgetComp->AttachToComponent(AttachParent, FAttachmentTransformRules::KeepRelativeTransform);
		}
		WidgetComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		WidgetComp->SetCollisionResponseToAllChannels(ECR_Ignore);
		WidgetComp->SetAbsolute(false, false, true);
		WidgetComp->SetRelativeLocation(TextComp->GetRelativeLocation());
		WidgetComp->SetRelativeRotation(TextComp->GetRelativeRotation());
		WidgetComp->SetDrawSize(FinalDrawSize);
		WidgetComp->SetWorldScale3D(FVector(BaseScale, BaseScale, BaseScale));
		WidgetComp->SetPivot(Pivot);

		const FColor RenderColor = (TextComp->TextRenderColor != FColor::Black) ? TextComp->TextRenderColor : FColor::White;
		TSharedRef<STextBlock> TextBlock = SNew(STextBlock)
			.Text(DisplayText)
			.Font(FontInfo)
			.ColorAndOpacity(FSlateColor(FLinearColor(RenderColor)))
			.ShadowColorAndOpacity(FLinearColor(0.0f, 0.0f, 0.0f, 0.95f))
			.ShadowOffset(FVector2D(2.0f, 2.0f))
			.AutoWrapText(true)
			.WrapTextAt(EffectiveWrapAt)
			.Justification(Justify);

		WidgetComp->SetSlateWidget(TextBlock);
		WidgetComp->SetVisibility(true);
		WidgetComp->SetHiddenInGame(false);

		if (OutTextBlock) *OutTextBlock = TextBlock;
	}

	// 清空并隐藏原生 TextRenderComponent，杜绝 Tofu 方块渲染
	TextComp->SetText(FText::GetEmpty());
	TextComp->SetVisibility(false, true);
	TextComp->SetHiddenInGame(true, true);
	TextComp->SetComponentTickEnabled(false);

	return WidgetComp;
}

UMaterialInstanceDynamic* FSDQ_ShowcaseFontUtils::ApplyMeshColor(UPrimitiveComponent* MeshComp, const FLinearColor& Color)
{
	if (!MeshComp) return nullptr;

	UMaterial* MasterMat = GetMasterMaterial();
	UMaterialInstanceDynamic* MID = MeshComp->CreateDynamicMaterialInstance(0, MasterMat ? MasterMat : MeshComp->GetMaterial(0));
	if (MID)
	{
		MID->SetVectorParameterValue(TEXT("Color"), Color);
		MID->SetVectorParameterValue(TEXT("BaseColor"), Color);
		MID->SetVectorParameterValue(TEXT("TintColor"), Color);
	}
	return MID;
}

#if WITH_EDITOR
UMaterial* FSDQ_ShowcaseFontUtils::EnsureMasterMaterialAssetSaved()
{
	const FString MasterMatPkgName = TEXT("/SimpleDialogue_Quest/SimpleDialogue_QuestLevel/Materials/M_SDQ_Master");
	UMaterial* MasterMat = GetMasterMaterial();
	if (!MasterMat)
	{
		UPackage* NewMatPkg = CreatePackage(*MasterMatPkgName);
		if (!NewMatPkg) return nullptr;
		NewMatPkg->FullyLoad();
		MasterMat = NewObject<UMaterial>(NewMatPkg, TEXT("M_SDQ_Master"), RF_Public | RF_Standalone | RF_Transactional);
		GCachedMasterMat = MasterMat;
	}
	if (!MasterMat || !MasterMat->GetEditorOnlyData()) return MasterMat;

	bool bHasColorParam = false;
	UMaterialExpressionVectorParameter* FoundVecParam = nullptr;
	for (UMaterialExpression* Expr : MasterMat->GetEditorOnlyData()->ExpressionCollection.Expressions)
	{
		if (UMaterialExpressionVectorParameter* VecParam = Cast<UMaterialExpressionVectorParameter>(Expr))
		{
			if (VecParam->ParameterName == TEXT("Color"))
			{
				bHasColorParam = true;
				FoundVecParam = VecParam;
				break;
			}
		}
	}

	bool bNeedsSave = !FPackageName::DoesPackageExist(MasterMatPkgName);
	if (!bHasColorParam)
	{
		FoundVecParam = NewObject<UMaterialExpressionVectorParameter>(MasterMat);
		FoundVecParam->ParameterName = TEXT("Color");
		FoundVecParam->DefaultValue = FLinearColor::White;
		MasterMat->GetEditorOnlyData()->ExpressionCollection.Expressions.Add(FoundVecParam);
		bNeedsSave = true;
	}

	if (FoundVecParam && MasterMat->GetEditorOnlyData()->BaseColor.Expression != FoundVecParam)
	{
		MasterMat->GetEditorOnlyData()->BaseColor.Connect(0, FoundVecParam);
		bNeedsSave = true;
	}

	if (bNeedsSave || MasterMat->GetOutermost()->IsDirty())
	{
		MasterMat->PreEditChange(nullptr);
		MasterMat->PostEditChange();
		MasterMat->MarkPackageDirty();

		if (UPackage* MatPackage = MasterMat->GetOutermost())
		{
			FSavePackageArgs SaveArgs;
			SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
			const FString PackageFilename = FPackageName::LongPackageNameToFilename(
				MatPackage->GetName(), FPackageName::GetAssetPackageExtension());
			IFileManager::Get().MakeDirectory(*FPaths::GetPath(PackageFilename), true);
			const bool bSaved = UPackage::SavePackage(MatPackage, MasterMat, *PackageFilename, SaveArgs);
			UE_LOG(LogSDQ, Log, TEXT("M_SDQ_Master 材质补齐 Color 参数并存盘: %s (Saved=%d)"), *PackageFilename, bSaved ? 1 : 0);
		}
	}

	return MasterMat;
}
#endif
