// Copyright Cooker. All Rights Reserved.

#include "Workbench/SCGAS_CharacterViewport.h"

#include "AdvancedPreviewScene.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimationAsset.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Data/CGAS_CharacterClassInfo.h"
#include "EditorViewportClient.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Framework/Application/SlateApplication.h"
#include "Localization/CGAS_EditorLoc.h"
#include "Materials/MaterialInterface.h"
#include "Misc/App.h"
#include "SEditorViewport.h"
#include "Styling/AppStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

class FCGAS_CharacterViewportClient final : public FEditorViewportClient
{
public:
	FCGAS_CharacterViewportClient(FAdvancedPreviewScene* InPreviewScene, const TSharedRef<SEditorViewport>& InEditorViewport)
		: FEditorViewportClient(nullptr, InPreviewScene, StaticCastSharedRef<SEditorViewport>(InEditorViewport))
		, AdvancedScene(InPreviewScene)
	{
		SetViewMode(VMI_Lit);
		bSetListenerPosition = false;
		EngineShowFlags.SetGrid(true);
		EngineShowFlags.SetSelectionOutline(false);
		SetRealtime(true);
		ResetCameraToDefault();
	}

	virtual void Tick(float DeltaSeconds) override
	{
		FEditorViewportClient::Tick(DeltaSeconds);
		UWorld* World = AdvancedScene ? AdvancedScene->GetWorld() : nullptr;
		if (World && !GIntraFrameDebuggingGameThread)
		{
			World->Tick(LEVELTICK_All, DeltaSeconds);
		}
	}

	void DetachPreviewScene()
	{
		AdvancedScene = nullptr;
		PreviewScene = nullptr;
	}

	void ResetCameraToDefault(float TargetRadius = 40.f)
	{
		const float Dist = FMath::Max(220.f, TargetRadius * 5.0f);
		SetViewLocation(FVector(Dist, Dist * 0.65f, TargetRadius * 1.6f));
		SetViewRotation(FRotator(-12.f, -145.f, 0.f));
		SetLookAtLocation(FVector(0.f, 0.f, TargetRadius * 0.5f));
		Invalidate();
	}

private:
	FAdvancedPreviewScene* AdvancedScene = nullptr;
};

class SCGAS_CharacterViewportInternal final : public SEditorViewport
{
public:
	SLATE_BEGIN_ARGS(SCGAS_CharacterViewportInternal) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs)
	{
		FAdvancedPreviewScene::ConstructionValues CVS;
		CVS.bCreatePhysicsScene = false;
		CVS.LightBrightness = 3.0f;
		CVS.SkyBrightness = 1.0f;
		PreviewScene = MakeShared<FAdvancedPreviewScene>(CVS);
		PreviewScene->SetFloorVisibility(true, true);
		PreviewScene->SetFloorOffset(40.0f);

		SEditorViewport::Construct(SEditorViewport::FArguments());
		EnsurePreviewComponentsCreated();
	}

	virtual ~SCGAS_CharacterViewportInternal() override
	{
		// Strict reverse teardown: destroy SceneViewport & Client before PreviewScene to prevent UAF.
		if (ViewportClient.IsValid())
		{
			ViewportClient->Viewport = nullptr;
		}
		SceneViewport.Reset();
		Client.Reset();
		if (ViewportClient.IsValid())
		{
			ViewportClient->DetachPreviewScene();
		}
		ViewportClient.Reset();
		CollisionSphereComp.Reset();
		SkeletalMeshComp.Reset();
		FallbackCylinderComp.Reset();
		AttachmentComps.Reset();
		PreviewScene.Reset();
	}

	void EnsurePreviewComponentsCreated()
	{
		if (!PreviewScene.IsValid()) return;
		UWorld* PreviewWorld = PreviewScene->GetWorld();
		UObject* ComponentOuter = PreviewWorld ? static_cast<UObject*>(PreviewWorld) : static_cast<UObject*>(GetTransientPackage());

		if (!CollisionSphereComp.IsValid())
		{
			USphereComponent* NewSphere = NewObject<USphereComponent>(ComponentOuter, NAME_None, RF_Transient);
			NewSphere->InitSphereRadius(40.f);
			NewSphere->ShapeColor = FColor(60, 200, 255, 255);
			NewSphere->bDrawOnlyIfSelected = false;
			NewSphere->SetHiddenInGame(false);
			PreviewScene->AddComponent(NewSphere, FTransform::Identity);
			CollisionSphereComp = NewSphere;
		}

		if (!SkeletalMeshComp.IsValid())
		{
			USkeletalMeshComponent* NewSkelMesh = NewObject<USkeletalMeshComponent>(ComponentOuter, NAME_None, RF_Transient);
			NewSkelMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			PreviewScene->AddComponent(NewSkelMesh, FTransform::Identity);
			SkeletalMeshComp = NewSkelMesh;
		}

		if (!FallbackCylinderComp.IsValid())
		{
			UStaticMeshComponent* NewFallback = NewObject<UStaticMeshComponent>(ComponentOuter, NAME_None, RF_Transient);
			NewFallback->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			if (UStaticMesh* CylinderMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder")))
			{
				NewFallback->SetStaticMesh(CylinderMesh);
			}
			PreviewScene->AddComponent(NewFallback, FTransform::Identity);
			FallbackCylinderComp = NewFallback;
		}
	}

	void UpdateSceneFromResolvedData(const FCGAS_ResolvedCharacterData& ResolvedData, bool bShowCollision, bool bPlayAnim)
	{
		if (!PreviewScene.IsValid()) return;
		EnsurePreviewComponentsCreated();

		const float Radius = FMath::Max(5.f, ResolvedData.CollisionRadius);
		PreviewScene->SetFloorOffset(Radius);

		if (USphereComponent* Sphere = CollisionSphereComp.Get())
		{
			Sphere->SetSphereRadius(Radius);
			Sphere->SetVisibility(bShowCollision);
		}

		// Clear previous dynamic attachments
		for (const TWeakObjectPtr<USceneComponent>& AttachWeak : AttachmentComps)
		{
			if (USceneComponent* AttachComp = AttachWeak.Get()) PreviewScene->RemoveComponent(AttachComp);
		}
		AttachmentComps.Reset();

		UWorld* PreviewWorld = PreviewScene->GetWorld();
		UObject* ComponentOuter = PreviewWorld ? static_cast<UObject*>(PreviewWorld) : static_cast<UObject*>(GetTransientPackage());

		USkeletalMesh* LoadedMesh = !ResolvedData.SkeletalMesh.IsNull() ? ResolvedData.SkeletalMesh.LoadSynchronous() : nullptr;
		if (USkeletalMeshComponent* SkelMesh = SkeletalMeshComp.Get())
		{
			SkelMesh->SetSkeletalMesh(LoadedMesh);
			SkelMesh->SetRelativeTransform(ResolvedData.MeshRelativeTransform);
			SkelMesh->SetVisibility(LoadedMesh != nullptr);

			// Clear and apply material overrides
			SkelMesh->EmptyOverrideMaterials();
			if (LoadedMesh)
			{
				for (const TPair<int32, TSoftObjectPtr<UMaterialInterface>>& MatPair : ResolvedData.MaterialOverrides)
				{
					if (MatPair.Key >= 0 && !MatPair.Value.IsNull())
					{
						if (UMaterialInterface* Mat = MatPair.Value.LoadSynchronous())
						{
							SkelMesh->SetMaterial(MatPair.Key, Mat);
						}
					}
				}

				bool bAnimationApplied = false;
				if (!ResolvedData.PreviewAnimation.IsNull())
				{
					if (UAnimationAsset* AnimAsset = ResolvedData.PreviewAnimation.LoadSynchronous())
					{
						SkelMesh->SetAnimationMode(EAnimationMode::AnimationSingleNode);
						SkelMesh->SetAnimation(AnimAsset);
						SkelMesh->Play(true);
						SkelMesh->GlobalAnimRateScale = bPlayAnim ? 1.0f : 0.0f;
						bAnimationApplied = true;
					}
				}
				else if (!ResolvedData.AnimClass.IsNull())
				{
					if (UClass* AnimCls = ResolvedData.AnimClass.LoadSynchronous())
					{
						SkelMesh->SetAnimationMode(EAnimationMode::AnimationBlueprint);
						SkelMesh->SetAnimInstanceClass(AnimCls);
						SkelMesh->GlobalAnimRateScale = bPlayAnim ? 1.0f : 0.0f;
						bAnimationApplied = true;
					}
				}

				if (!bAnimationApplied)
				{
					SkelMesh->Stop();
					SkelMesh->SetAnimation(nullptr);
					SkelMesh->SetAnimInstanceClass(nullptr);
					SkelMesh->GlobalAnimRateScale = 1.0f;
				}

				// Attach socket preview items
				for (int32 Idx = 0; Idx < ResolvedData.SocketAttachments.Num(); ++Idx)
				{
					const FCGAS_SocketAttachmentEntry& Entry = ResolvedData.SocketAttachments[Idx];
					if (!Entry.StaticMesh.IsNull())
					{
						if (UStaticMesh* SM = Entry.StaticMesh.LoadSynchronous())
						{
							UStaticMeshComponent* SMComp = NewObject<UStaticMeshComponent>(ComponentOuter, NAME_None, RF_Transient);
							SMComp->SetStaticMesh(SM);
							SMComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
							PreviewScene->AddComponent(SMComp, Entry.RelativeTransform);
							SMComp->AttachToComponent(SkelMesh, FAttachmentTransformRules::KeepRelativeTransform, Entry.SocketName);
							SMComp->SetRelativeTransform(Entry.RelativeTransform);
							AttachmentComps.Add(SMComp);
						}
					}
					else if (!Entry.SkeletalMesh.IsNull())
					{
						if (USkeletalMesh* SK = Entry.SkeletalMesh.LoadSynchronous())
						{
							USkeletalMeshComponent* SKComp = NewObject<USkeletalMeshComponent>(ComponentOuter, NAME_None, RF_Transient);
							SKComp->SetSkeletalMesh(SK);
							SKComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
							PreviewScene->AddComponent(SKComp, Entry.RelativeTransform);
							SKComp->AttachToComponent(SkelMesh, FAttachmentTransformRules::KeepRelativeTransform, Entry.SocketName);
							SKComp->SetRelativeTransform(Entry.RelativeTransform);
							AttachmentComps.Add(SKComp);
						}
					}
				}
			}
			else
			{
				SkelMesh->Stop();
				SkelMesh->SetAnimation(nullptr);
				SkelMesh->SetAnimInstanceClass(nullptr);
				SkelMesh->GlobalAnimRateScale = 1.0f;
			}
		}

		if (UStaticMeshComponent* Fallback = FallbackCylinderComp.Get())
		{
			const bool bShowFallback = (LoadedMesh == nullptr);
			Fallback->SetVisibility(bShowFallback);
			if (bShowFallback)
			{
				const float ScaleXY = (Radius / 50.f) * ResolvedData.UniformScale;
				const float ScaleZ = (Radius / 50.f) * ResolvedData.UniformScale;
				Fallback->SetRelativeScale3D(FVector(ScaleXY, ScaleXY, ScaleZ));
			}
		}

		if (ViewportClient.IsValid())
		{
			ViewportClient->Invalidate();
		}
	}

	void FocusCamera(float Radius)
	{
		if (ViewportClient.IsValid())
		{
			ViewportClient->ResetCameraToDefault(Radius);
		}
	}

protected:
	virtual TSharedRef<FEditorViewportClient> MakeEditorViewportClient() override
	{
		ViewportClient = MakeShared<FCGAS_CharacterViewportClient>(PreviewScene.Get(), SharedThis(this));
		return ViewportClient.ToSharedRef();
	}

private:
	TSharedPtr<FAdvancedPreviewScene> PreviewScene;
	TSharedPtr<FCGAS_CharacterViewportClient> ViewportClient;
	TWeakObjectPtr<USphereComponent> CollisionSphereComp;
	TWeakObjectPtr<USkeletalMeshComponent> SkeletalMeshComp;
	TWeakObjectPtr<UStaticMeshComponent> FallbackCylinderComp;
	TArray<TWeakObjectPtr<USceneComponent>> AttachmentComps;
};

void SCGAS_CharacterViewport::Construct(const FArguments& InArgs)
{
	ClassInfo = InArgs._ClassInfo;
	CurrentPreviewSeed = 1337;

	TSharedRef<SWidget> ViewportContentWidget = SNullWidget::NullWidget;
	if (FSlateApplication::IsInitialized() && FApp::CanEverRender() && !IsRunningCommandlet())
	{
		ViewportWidget = SNew(SCGAS_CharacterViewportInternal);
		ViewportContentWidget = ViewportWidget.ToSharedRef();
	}
	else
	{
		ViewportContentWidget = SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text(INVTEXT("3D Preview Viewport (Headless / NullRHI Mode)"))
			];
	}

	const TWeakPtr<SCGAS_CharacterViewport> WeakSelf = StaticCastWeakPtr<SCGAS_CharacterViewport>(AsWeak());

	ChildSlot
	[
		SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
		.Padding(2.0f)
		[
			SNew(SVerticalBox)
			// 1. 顶部 3D 视口工具栏
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
				.Padding(FMargin(8.0f, 5.0f))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(0.f, 0.f, 6.f, 0.f)
					[
						SNew(SImage)
						.Image(FAppStyle::GetBrush(TEXT("Icons.Visibility")))
						.ColorAndOpacity(FLinearColor(0.35f, 0.8f, 1.0f, 1.0f))
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(0.f, 0.f, 8.f, 0.f)
					[
						SNew(STextBlock)
						.Text_Lambda([]() { return CGAS_ED_LOC("Viewport_Header", "Pawn 3D Viewport Preview"); })
						.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
						.ColorAndOpacity(FLinearColor::White)
					]
					+ SHorizontalBox::Slot()
					.FillWidth(1.0f)
					[
						SNullWidget::NullWidget
					]
					// 重置视角按钮
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(2.f, 0.f)
					[
						SNew(SButton)
						.ButtonStyle(FAppStyle::Get(), TEXT("SimpleButton"))
						.ToolTipText_Lambda([]() { return CGAS_ED_TIP("Viewport_Focus_Tip", "Reset camera focus to Pawn center"); })
						.OnClicked(this, &SCGAS_CharacterViewport::HandleFocusCameraClicked)
						[
							SNew(STextBlock)
							.Text_Lambda([]() { return CGAS_ED_LOC("Viewport_Btn_Focus", "Focus"); })
						]
					]
					// 碰撞球线框开关按钮
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(2.f, 0.f)
					[
						SNew(SButton)
						.ButtonStyle(FAppStyle::Get(), TEXT("SimpleButton"))
						.ToolTipText_Lambda([]() { return CGAS_ED_TIP("Viewport_Collision_Tip", "Toggle root collision sphere wireframe"); })
						.OnClicked(this, &SCGAS_CharacterViewport::HandleToggleCollisionClicked)
						[
							SNew(STextBlock)
							.Text_Lambda([WeakSelf]()
							{
								const TSharedPtr<SCGAS_CharacterViewport> Pinned = WeakSelf.Pin();
								return (Pinned.IsValid() && Pinned->bShowCollisionWireframe)
									? CGAS_ED_LOC("Viewport_Btn_ColOn", "● Collision")
									: CGAS_ED_LOC("Viewport_Btn_ColOff", "○ Collision");
							})
							.ColorAndOpacity_Lambda([WeakSelf]()
							{
								const TSharedPtr<SCGAS_CharacterViewport> Pinned = WeakSelf.Pin();
								return (Pinned.IsValid() && Pinned->bShowCollisionWireframe)
									? FLinearColor(0.35f, 0.9f, 1.0f, 1.0f)
									: FLinearColor(0.6f, 0.6f, 0.6f, 1.0f);
							})
						]
					]
					// 动画播放/暂停按钮
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(2.f, 0.f)
					[
						SNew(SButton)
						.ButtonStyle(FAppStyle::Get(), TEXT("SimpleButton"))
						.ToolTipText_Lambda([]() { return CGAS_ED_TIP("Viewport_Anim_Tip", "Play or pause preview animation"); })
						.OnClicked(this, &SCGAS_CharacterViewport::HandleToggleAnimPlayClicked)
						[
							SNew(STextBlock)
							.Text_Lambda([WeakSelf]()
							{
								const TSharedPtr<SCGAS_CharacterViewport> Pinned = WeakSelf.Pin();
								return (Pinned.IsValid() && Pinned->bPlayPreviewAnimation)
									? CGAS_ED_LOC("Viewport_Btn_AnimPlay", "▶ Anim")
									: CGAS_ED_LOC("Viewport_Btn_AnimPause", "⏸ Anim");
							})
						]
					]
					// 随机模板 Roll 按钮 (仅在 RandomTemplate 模式启用，绝不静默修改资产 ArchetypeMode)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(4.f, 0.f, 0.f, 0.f)
					[
						SNew(SButton)
						.ButtonStyle(FAppStyle::Get(), TEXT("PrimaryButton"))
						.IsEnabled_Lambda([WeakSelf]()
						{
							const TSharedPtr<SCGAS_CharacterViewport> Pinned = WeakSelf.Pin();
							const UCGAS_CharacterClassInfo* Info = Pinned.IsValid() ? Pinned->ClassInfo.Get() : nullptr;
							return Info && Info->IsRandomTemplate();
						})
						.ToolTipText_Lambda([WeakSelf]()
						{
							const TSharedPtr<SCGAS_CharacterViewport> Pinned = WeakSelf.Pin();
							const UCGAS_CharacterClassInfo* Info = Pinned.IsValid() ? Pinned->ClassInfo.Get() : nullptr;
							if (Info && Info->IsRandomTemplate())
							{
								return CGAS_ED_TIP("Viewport_Roll_Tip", "Roll a new deterministic seed and preview randomized appearance, scale, and attributes");
							}
							return CGAS_ED_TIP("Viewport_Roll_DisabledTip", "Available only in Random Template mode. Switch Archetype Mode in Overview to preview random seeds.");
						})
						.OnClicked(this, &SCGAS_CharacterViewport::HandleRollRandomSeedClicked)
						[
							SNew(STextBlock)
							.Text_Lambda([WeakSelf]()
							{
								const TSharedPtr<SCGAS_CharacterViewport> Pinned = WeakSelf.Pin();
								const UCGAS_CharacterClassInfo* Info = Pinned.IsValid() ? Pinned->ClassInfo.Get() : nullptr;
								if (Info && Info->IsRandomTemplate())
								{
									return FText::Format(INVTEXT("🎲 Roll (#{0})"), FText::AsNumber(Pinned->CurrentPreviewSeed));
								}
								return CGAS_ED_LOC("Viewport_Btn_Roll", "🎲 Roll Seed");
							})
						]
					]
				]
			]
			// 2. 3D 视口主画布 + 底部实时参数浮层
			+ SVerticalBox::Slot()
			.FillHeight(1.0f)
			[
				SNew(SOverlay)
				+ SOverlay::Slot()
				[
					ViewportContentWidget
				]
				// 底部半透明实时参数与随机抽样摘要卡片
				+ SOverlay::Slot()
				.HAlign(HAlign_Fill)
				.VAlign(VAlign_Bottom)
				.Padding(8.0f)
				[
					SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
					.BorderBackgroundColor(FLinearColor(0.04f, 0.06f, 0.10f, 0.88f))
					.Padding(FMargin(10.0f, 8.0f))
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot()
						.AutoHeight()
						[
							SNew(STextBlock)
							.Text(this, &SCGAS_CharacterViewport::GetSummaryTitleText)
							.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
							.ColorAndOpacity(FLinearColor(0.45f, 0.88f, 1.0f, 1.0f))
							.AutoWrapText(true)
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(0.f, 3.f, 0.f, 0.f)
						[
							SNew(STextBlock)
							.Text(this, &SCGAS_CharacterViewport::GetSummaryDetailsText)
							.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.NormalFont")))
							.ColorAndOpacity(FLinearColor(0.85f, 0.90f, 0.95f, 0.95f))
							.AutoWrapText(true)
						]
					]
				]
			]
		]
	];

	RefreshPreview();
}

void SCGAS_CharacterViewport::RefreshPreview()
{
	UCGAS_CharacterClassInfo* Info = ClassInfo.Get();
	if (!Info) return;

	UCGAS_CharacterInitializer::EvaluateCharacterTemplate(Info, CurrentPreviewSeed, LastResolvedData, 1);

	if (ViewportWidget.IsValid())
	{
		ViewportWidget->UpdateSceneFromResolvedData(LastResolvedData, bShowCollisionWireframe, bPlayPreviewAnimation);
	}
}

int32 SCGAS_CharacterViewport::RollRandomPreviewSeed()
{
	CurrentPreviewSeed = FMath::RandRange(1000, 999999);
	RefreshPreview();
	return CurrentPreviewSeed;
}

void SCGAS_CharacterViewport::SetPreviewSeed(int32 InSeed)
{
	CurrentPreviewSeed = InSeed;
	RefreshPreview();
}

void SCGAS_CharacterViewport::SetShowCollisionWireframe(bool bShow)
{
	bShowCollisionWireframe = bShow;
	RefreshPreview();
}

void SCGAS_CharacterViewport::FocusViewportOnCharacter()
{
	if (ViewportWidget.IsValid())
	{
		ViewportWidget->FocusCamera(LastResolvedData.CollisionRadius);
	}
}

FReply SCGAS_CharacterViewport::HandleFocusCameraClicked()
{
	FocusViewportOnCharacter();
	return FReply::Handled();
}

FReply SCGAS_CharacterViewport::HandleToggleCollisionClicked()
{
	SetShowCollisionWireframe(!bShowCollisionWireframe);
	return FReply::Handled();
}

FReply SCGAS_CharacterViewport::HandleToggleAnimPlayClicked()
{
	bPlayPreviewAnimation = !bPlayPreviewAnimation;
	RefreshPreview();
	return FReply::Handled();
}

FReply SCGAS_CharacterViewport::HandleRollRandomSeedClicked()
{
	const UCGAS_CharacterClassInfo* Info = ClassInfo.Get();
	if (!Info || !Info->IsRandomTemplate()) return FReply::Handled();

	RollRandomPreviewSeed();
	return FReply::Handled();
}

FText SCGAS_CharacterViewport::GetSummaryTitleText() const
{
	const UCGAS_CharacterClassInfo* Info = ClassInfo.Get();
	if (!Info) return INVTEXT("未绑定角色资产");

	const FString PawnClassName = !Info->PawnConfig.PawnClass.IsNull()
		? Info->PawnConfig.PawnClass.GetAssetName()
		: TEXT("ASGAS_NPCPawn");

	const FString NameStr = !LastResolvedData.ResolvedDisplayName.IsEmptyOrWhitespace()
		? LastResolvedData.ResolvedDisplayName.ToString()
		: (!Info->CharacterDisplayName.IsEmptyOrWhitespace() ? Info->CharacterDisplayName.ToString() : Info->GetName());

	FString GenderStr = TEXT("未定");
	switch (LastResolvedData.ResolvedGender)
	{
	case ECGAS_CharacterGender::Male: GenderStr = TEXT("男"); break;
	case ECGAS_CharacterGender::Female: GenderStr = TEXT("女"); break;
	case ECGAS_CharacterGender::NonBinary: GenderStr = TEXT("其他"); break;
	default: break;
	}

	if (Info->IsRandomTemplate())
	{
		return FText::FromString(FString::Printf(
			TEXT("[🎲 随机模板 #%d] 姓名: %s (%s, %d岁) | 身高: %.0fcm (x%.2f) | 体重: %.1fkg"),
			CurrentPreviewSeed,
			*NameStr,
			*GenderStr,
			LastResolvedData.ResolvedAge,
			LastResolvedData.ResolvedHeightCm,
			LastResolvedData.UniformScale,
			LastResolvedData.ResolvedWeightKg));
	}

	return FText::FromString(FString::Printf(
		TEXT("[具体角色] 姓名: %s (%s, %d岁) | 身高: %.0fcm (x%.2f) | 体重: %.1fkg | 移速: %d"),
		*NameStr,
		*GenderStr,
		LastResolvedData.ResolvedAge,
		LastResolvedData.ResolvedHeightCm,
		LastResolvedData.UniformScale,
		LastResolvedData.ResolvedWeightKg,
		FMath::RoundToInt(LastResolvedData.MaxMoveSpeed)));
}

FText SCGAS_CharacterViewport::GetSummaryDetailsText() const
{
	const UCGAS_CharacterClassInfo* Info = ClassInfo.Get();
	if (!Info) return FText::GetEmpty();

	const FString MeshName = !LastResolvedData.SkeletalMesh.IsNull()
		? LastResolvedData.SkeletalMesh.GetAssetName()
		: TEXT("默认占位体 (未指定 SkeletalMesh)");

	const FString AnimName = !LastResolvedData.AnimClass.IsNull()
		? LastResolvedData.AnimClass.GetAssetName()
		: (!LastResolvedData.PreviewAnimation.IsNull() ? LastResolvedData.PreviewAnimation.GetAssetName() : TEXT("未指定动画"));

	FString ExtraSummary;
	if (Info->GetRuntimeMode() == ECGAS_CharacterRuntimeMode::FullGAS)
	{
		ExtraSummary = FString::Printf(TEXT("属性数: %d | 技能数: %d"),
			LastResolvedData.ResolvedFullAttributes.Num(),
			LastResolvedData.ResolvedAbilities.Num());
	}
	else
	{
		ExtraSummary = FString::Printf(TEXT("Sim属性数: %d | 标签数: %d"),
			LastResolvedData.ResolvedSimStats.Num(),
			LastResolvedData.ResolvedSimTags.Num());
	}

	return FText::FromString(FString::Printf(
		TEXT("Mesh: %s | Anim: %s | 挂件: %d | 性格标签: %d | %s"),
		*MeshName,
		*AnimName,
		LastResolvedData.SocketAttachments.Num(),
		LastResolvedData.ResolvedPersonalityTags.Num(),
		*ExtraSummary));
}
