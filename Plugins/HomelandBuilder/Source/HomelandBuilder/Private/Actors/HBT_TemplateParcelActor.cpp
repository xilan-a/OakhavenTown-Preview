// Copyright @Xilan

#include "Actors/HBT_TemplateParcelActor.h"

#include "Blueprint/UserWidget.h"
#include "Components/BoxComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Components/HBT_OrderReplicationComponent.h"
#include "Net/UnrealNetwork.h"
#include "Components/HBT_BuildAreaComponent.h"
#include "Settings/HB_DeveloperSettings.h"
#include "Subsystems/HB_BuildModeSubsystem.h"
#include "Subsystems/HBT_TemplateParcelRegistry.h"
#include "Ports/HBT_TemplatePanelInterface.h"
#include "HomelandBuilderLog.h"

namespace
{
	FBox2D ComputeBoundary2D_Template(const FParcelBoundaryPolygon& Boundary)
	{
		bool bHasPoint = false;
		FVector2D Min(0.f, 0.f);
		FVector2D Max(0.f, 0.f);

		for (const FParcelBoundaryPoint& Point : Boundary.Points)
		{
			if (!bHasPoint)
			{
				Min = Point.Position;
				Max = Point.Position;
				bHasPoint = true;
				continue;
			}

			Min.X = FMath::Min(Min.X, Point.Position.X);
			Min.Y = FMath::Min(Min.Y, Point.Position.Y);
			Max.X = FMath::Max(Max.X, Point.Position.X);
			Max.Y = FMath::Max(Max.Y, Point.Position.Y);
		}

		return bHasPoint ? FBox2D(Min, Max) : FBox2D();
	}
}

AHBT_TemplateParcelActor::AHBT_TemplateParcelActor()
{
	bReplicates = true;
	bAlwaysRelevant = true;
	SetNetUpdateFrequency(5.f);
	SetMinNetUpdateFrequency(1.f);

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	ParcelBoxComponent = CreateDefaultSubobject<UBoxComponent>(TEXT("ParcelBoxComponent"));
	ParcelBoxComponent->SetupAttachment(SceneRoot);
	ParcelBoxComponent->SetGenerateOverlapEvents(false);
	ParcelBoxComponent->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	ParcelBoxComponent->SetCollisionObjectType(ECC_WorldStatic);
	ParcelBoxComponent->SetCollisionResponseToAllChannels(ECR_Block);
	ParcelBoxComponent->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	ParcelBoxComponent->SetHiddenInGame(false);
	ParcelBoxComponent->SetVisibility(true, true);
	ParcelBoxComponent->ShapeColor = ParcelBoxColor;
	ParcelBoxComponent->SetBoxExtent(FallbackParcelBoxExtent);
	ParcelBoxComponent->SetRelativeLocation(FallbackParcelBoxRelativeLocation);

	TemplateOrderReplicationComponent = CreateDefaultSubobject<UHBT_OrderReplicationComponent>(
		TEXT("TemplateOrderReplicationComponent"));

	BuildAreaComponent = CreateDefaultSubobject<UHBT_BuildAreaComponent>(TEXT("TemplateBuildAreaComponent"));
	BuildAreaComponent->SetupAttachment(SceneRoot);

	TemplatePanelClass = TSoftClassPtr<UUserWidget>(FSoftObjectPath(TEXT("/HomelandBuilder/UI/WBP_HBT_TemplatePanel.WBP_HBT_TemplatePanel_C")));
}

void AHBT_TemplateParcelActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

#if WITH_EDITOR
	// 编辑器兜底：若 ParcelId 还是默认空 GUID，自动生成一个并标脏（随关卡保存）。
	// 运行时不做这件事，因为多人游戏中服务端 / 客户端必须共享同一个 ParcelId（关卡序列化进 .umap）。
	if (GIsEditor && !FApp::IsGame() && !ParcelDefinition.ParcelId.Value.IsValid())
	{
		ParcelDefinition.ParcelId.Value = FGuid::NewGuid();
		Modify();
		MarkPackageDirty();
	}
#endif

	RefreshParcelVisualization();
}

void AHBT_TemplateParcelActor::BeginPlay()
{
	Super::BeginPlay();

	if (!ParcelDefinition.ParcelId.Value.IsValid())
	{
		UE_LOG(LogHomelandBuilder, Warning,
			TEXT("HBT_ParcelActor: '%s' has invalid ParcelId (zero GUID). 在编辑器中重新打开关卡或手动给 ParcelDefinition.ParcelId 生成 GUID 后保存关卡，否则订单提交会被服务端拒绝。"),
			*GetName());
	}

	RefreshParcelVisualization();
	RegisterWithTemplateRegistry();
}

void AHBT_TemplateParcelActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	UnregisterFromTemplateRegistry();
	Super::EndPlay(EndPlayReason);
}

void AHBT_TemplateParcelActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AHBT_TemplateParcelActor, ParcelDefinition);
}

void AHBT_TemplateParcelActor::OnRep_ParcelDefinition()
{
	RefreshParcelVisualization();
	if (HasActorBegunPlay())
	{
		UnregisterFromTemplateRegistry();
		RegisterWithTemplateRegistry();
	}
}

#if WITH_EDITOR
void AHBT_TemplateParcelActor::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	RefreshParcelVisualization();
}

void AHBT_TemplateParcelActor::PostDuplicate(EDuplicateMode::Type DuplicateMode)
{
	Super::PostDuplicate(DuplicateMode);

	// 在编辑器中复制粘贴 actor 时，原 ParcelId 也被序列化复制 → 多个实例共享同一个 GUID，多人会出严重 bug。
	// EDuplicateMode::Normal 才是真正的 user-initiated duplication（PIE / World 类型不动）。
	if (DuplicateMode == EDuplicateMode::Normal && GIsEditor && !FApp::IsGame())
	{
		ParcelDefinition.ParcelId.Value = FGuid::NewGuid();
		Modify();
		MarkPackageDirty();
	}
}
#endif

void AHBT_TemplateParcelActor::SetParcelDefinition(const FParcelDefinition& InParcelDefinition)
{
	if (GetWorld() && GetWorld()->IsGameWorld() && !HasAuthority()) return;

	const bool bIdChanged = InParcelDefinition.ParcelId.Value != ParcelDefinition.ParcelId.Value;
	if (HasActorBegunPlay() && bIdChanged)
	{
		UnregisterFromTemplateRegistry();
	}

	ParcelDefinition = InParcelDefinition;
	RefreshParcelVisualization();

	if (HasActorBegunPlay() && bIdChanged)
	{
		RegisterWithTemplateRegistry();
	}

	if (HasAuthority()) ForceNetUpdate();
}

void AHBT_TemplateParcelActor::RefreshParcelVisualization()
{
	UpdateParcelBoxComponent();
}

void AHBT_TemplateParcelActor::SetParcelBlockerEnabled(bool bEnabled)
{
	if (bParcelBlockerEnabled == bEnabled)
	{
		return;
	}

	bParcelBlockerEnabled = bEnabled;
	UpdateParcelBoxComponent();
}

FBox AHBT_TemplateParcelActor::GetParcelWorldBounds() const
{
	return ParcelBoxComponent ? ParcelBoxComponent->Bounds.GetBox() : FBox(EForceInit::ForceInit);
}

void AHBT_TemplateParcelActor::UpdateParcelBoxComponent()
{
	if (!ParcelBoxComponent)
	{
		return;
	}

	const FBox2D Boundary2D = ComputeBoundary2D_Template(ParcelDefinition.Boundary);
	if (Boundary2D.bIsValid)
	{
		const FVector2D Center = Boundary2D.GetCenter();
		const FVector2D Extent = Boundary2D.GetExtent();
		const float ZExtent = FMath::Max(50.f, FallbackParcelBoxExtent.Z);

		ParcelBoxComponent->SetBoxExtent(FVector(Extent.X, Extent.Y, ZExtent));
		ParcelBoxComponent->SetRelativeLocation(FVector(Center.X, Center.Y, ZExtent));
	}
	else
	{
		ParcelBoxComponent->SetBoxExtent(FallbackParcelBoxExtent);
		ParcelBoxComponent->SetRelativeLocation(FallbackParcelBoxRelativeLocation);
	}

	ParcelBoxComponent->ShapeColor = ParcelBoxColor;
	ParcelBoxComponent->SetHiddenInGame(!bShowParcelBoxInGame);
	ParcelBoxComponent->SetVisibility(bShowParcelBoxInGame, true);

	const bool bShouldBlockPawn = bUseParcelBoxAsAirWall && bParcelBlockerEnabled;
	const bool bShouldBlockVisibility = bParcelBlockerEnabled;
	ParcelBoxComponent->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	ParcelBoxComponent->SetCollisionResponseToAllChannels(ECR_Ignore);
	if (bShouldBlockVisibility)
	{
		ParcelBoxComponent->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	}
	if (bShouldBlockPawn)
	{
		ParcelBoxComponent->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
	}

	// Completed 状态下 ParcelBoxComponent 不再阻挡 ECC_Visibility（避免室内射线与交互被整个大立方体截断），
	// 改由 4 条贴合边界的低矮空心围栏条维持 [F] 边缘/门口交互。
	static const FName CompletedPerimeterTag(TEXT("HBT_CompletedPerimeter"));
	TArray<UBoxComponent*> ExistingPerimeterBoxes;
	TArray<UBoxComponent*> AllBoxes;
	GetComponents<UBoxComponent>(AllBoxes);
	for (UBoxComponent* Box : AllBoxes)
	{
		if (Box && Box != ParcelBoxComponent && Box->ComponentHasTag(CompletedPerimeterTag))
		{
			ExistingPerimeterBoxes.Add(Box);
		}
	}

	if (bShouldBlockVisibility)
	{
		for (UBoxComponent* PerimeterBox : ExistingPerimeterBoxes)
		{
			PerimeterBox->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			PerimeterBox->SetCollisionResponseToAllChannels(ECR_Ignore);
		}
	}
	else if (GetWorld() && GetWorld()->IsGameWorld() && !HasAnyFlags(RF_ClassDefaultObject))
	{
		USceneComponent* AttachTarget = GetRootComponent() ? GetRootComponent() : Cast<USceneComponent>(ParcelBoxComponent.Get());
		if (AttachTarget)
		{
			const FVector RawExtent = ParcelBoxComponent->GetUnscaledBoxExtent();
			const float HalfX = FMath::Max(40.0f, static_cast<float>(RawExtent.X));
			const float HalfY = FMath::Max(40.0f, static_cast<float>(RawExtent.Y));
			const FVector BoxRelLoc = (ParcelBoxComponent == AttachTarget) ? FVector::ZeroVector : ParcelBoxComponent->GetRelativeLocation();
			constexpr float StripHalfThickness = 15.0f;
			constexpr float StripHalfHeight = 80.0f;
			const float LongSpanX = FMath::Max(10.0f, HalfX - 2.0f * StripHalfThickness);

			struct FPerimeterStripSpec
			{
				FName Name;
				FVector RelativeLocation;
				FVector BoxExtent;
			};

			const FPerimeterStripSpec Specs[4] =
			{
				{ FName(TEXT("CompletedPerimeter_PosX")), FVector(BoxRelLoc.X + HalfX - StripHalfThickness, BoxRelLoc.Y, StripHalfHeight), FVector(StripHalfThickness, HalfY, StripHalfHeight) },
				{ FName(TEXT("CompletedPerimeter_NegX")), FVector(BoxRelLoc.X - HalfX + StripHalfThickness, BoxRelLoc.Y, StripHalfHeight), FVector(StripHalfThickness, HalfY, StripHalfHeight) },
				{ FName(TEXT("CompletedPerimeter_PosY")), FVector(BoxRelLoc.X, BoxRelLoc.Y + HalfY - StripHalfThickness, StripHalfHeight), FVector(LongSpanX, StripHalfThickness, StripHalfHeight) },
				{ FName(TEXT("CompletedPerimeter_NegY")), FVector(BoxRelLoc.X, BoxRelLoc.Y - HalfY + StripHalfThickness, StripHalfHeight), FVector(LongSpanX, StripHalfThickness, StripHalfHeight) }
			};

			for (const FPerimeterStripSpec& Spec : Specs)
			{
				UBoxComponent* StripBox = nullptr;
				for (UBoxComponent* Candidate : ExistingPerimeterBoxes)
				{
					if (Candidate && Candidate->GetFName() == Spec.Name)
					{
						StripBox = Candidate;
						break;
					}
				}
				if (!StripBox)
				{
					StripBox = NewObject<UBoxComponent>(this, Spec.Name);
					if (!StripBox) continue;
					StripBox->ComponentTags.Add(CompletedPerimeterTag);
					StripBox->SetHiddenInGame(true);
					StripBox->SetCanEverAffectNavigation(false);
					StripBox->SetupAttachment(AttachTarget);
					StripBox->RegisterComponent();
				}
				StripBox->SetRelativeLocation(Spec.RelativeLocation);
				StripBox->SetBoxExtent(Spec.BoxExtent, true);
				StripBox->SetCollisionObjectType(ECC_WorldDynamic);
				StripBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
				StripBox->SetCollisionResponseToAllChannels(ECR_Ignore);
				StripBox->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
			}
		}
	}
}

void AHBT_TemplateParcelActor::RegisterWithTemplateRegistry()
{
	if (UHBT_TemplateParcelRegistry* Registry = UHBT_TemplateParcelRegistry::Get(this))
	{
		Registry->RegisterParcel(this);
		LastRegisteredParcelId = ParcelDefinition.ParcelId;
	}
}

void AHBT_TemplateParcelActor::UnregisterFromTemplateRegistry()
{
	if (UHBT_TemplateParcelRegistry* Registry = UHBT_TemplateParcelRegistry::Get(this))
	{
		// OnRep_ParcelDefinition overwrites ParcelDefinition before this runs; temporarily restore old ID so registry removes the stale key.
		if (LastRegisteredParcelId.IsValid() && LastRegisteredParcelId != ParcelDefinition.ParcelId)
		{
			const FParcelId CurrentId = ParcelDefinition.ParcelId;
			ParcelDefinition.ParcelId = LastRegisteredParcelId;
			Registry->UnregisterParcel(this);
			ParcelDefinition.ParcelId = CurrentId;
		}
		else
		{
			Registry->UnregisterParcel(this);
		}
	}
	LastRegisteredParcelId = FParcelId();
}

bool AHBT_TemplateParcelActor::CanInteractWithTarget(APlayerController* PC, const FGameplayTag& HeldItemTag, FText& OutPromptText) const
{
	(void)HeldItemTag;
	if (!IsValid(PC)) return false;
	if (!UHB_DeveloperSettings::GetActiveConfig(this).TemplateConstruction.bEnableTemplateSystem) return false;
	if (const ULocalPlayer* LP = PC->GetLocalPlayer())
	{
		if (const UHB_BuildModeSubsystem* BuildSub = LP->GetSubsystem<UHB_BuildModeSubsystem>())
		{
			if (BuildSub->IsBuildModeBlocked()) return false;
		}
	}

	OutPromptText = NSLOCTEXT("HomelandBuilder", "PromptOpenTemplatePanel", "建造模板");
	return true;
}

void AHBT_TemplateParcelActor::ExecuteInteraction(APlayerController* PC, const FGameplayTag& HeldItemTag)
{
	(void)HeldItemTag;
	if (!IsValid(PC)) return;
	if (!UHB_DeveloperSettings::GetActiveConfig(this).TemplateConstruction.bEnableTemplateSystem) return;
	if (const ULocalPlayer* LP = PC->GetLocalPlayer())
	{
		if (const UHB_BuildModeSubsystem* BuildSub = LP->GetSubsystem<UHB_BuildModeSubsystem>())
		{
			if (BuildSub->IsBuildModeBlocked()) return;
		}
	}

	OnTemplateParcelInteracted.Broadcast(PC);

	// 原生弹出模板建造面板 WBP_HBT_TemplatePanel（输入模式/光标交由 UHBT_TemplatePanelWidgetBase 统一接管）
	if (!PC->IsLocalController()) return;
	if (ActivePanelWidget.IsValid() && ActivePanelWidget->IsInViewport()) return;

	UClass* PanelClass = TemplatePanelClass.LoadSynchronous();
	if (!PanelClass) PanelClass = StaticLoadClass(UUserWidget::StaticClass(), nullptr, TEXT("/HomelandBuilder/UI/WBP_HBT_TemplatePanel.WBP_HBT_TemplatePanel_C"));
	if (!PanelClass) return;

	UUserWidget* PanelWidget = CreateWidget<UUserWidget>(PC, PanelClass);
	if (!PanelWidget) return;

	ActivePanelWidget = PanelWidget;
	bool bInitializedViaInterface = false;
	if (PanelWidget->GetClass()->ImplementsInterface(UHBT_TemplatePanelInterface::StaticClass()))
	{
		IHBT_TemplatePanelInterface::Execute_InitializeTemplatePanel(PanelWidget, PC, this);
		bInitializedViaInterface = true;
	}
	else if (IHBT_TemplatePanelInterface* PanelInterface = Cast<IHBT_TemplatePanelInterface>(PanelWidget))
	{
		PanelInterface->Execute_InitializeTemplatePanel(PanelWidget, PC, this);
		bInitializedViaInterface = true;
	}

	PanelWidget->AddToViewport(100);
	if (!bInitializedViaInterface)
	{
		PC->SetShowMouseCursor(true);
		FInputModeGameAndUI InputMode;
		InputMode.SetWidgetToFocus(PanelWidget->TakeWidget());
		InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		PC->SetInputMode(InputMode);
	}

	UE_LOG(LogHomelandBuilder, Log, TEXT("[HBT] Opened TemplatePanel for Parcel %s"), *ParcelDefinition.ParcelId.Value.ToString());
}
