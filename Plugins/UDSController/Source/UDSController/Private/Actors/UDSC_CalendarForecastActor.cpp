// Copyright @Cooker Dev

#include "Actors/UDSC_CalendarForecastActor.h"
#include "UI/UDSC_CalendarForecastWidget.h"
#include "Components/ActorComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/WidgetComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "UObject/Package.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"

#define LOCTEXT_NAMESPACE "AUDSC_CalendarForecastActor"

namespace
{
	UClass* ResolveEIInteractableClass()
	{
		return FindObject<UClass>(nullptr, TEXT("/Script/ExampleInteraction.EI_InteractableComponent"));
	}

	void InvokeSetTextFunc(UObject* Target, const TCHAR* FuncName, const FText& Value)
	{
		if (!IsValid(Target)) return;
		UFunction* Func = Target->FindFunction(FuncName);
		if (!Func) return;

		FStructOnScope ParmsScope(Func);
		uint8* ParmsMem = ParmsScope.GetStructMemory();
		if (!ParmsMem) return;

		bool bWroteText = false;
		for (TFieldIterator<FProperty> PropIt(Func); PropIt && (PropIt->PropertyFlags & CPF_Parm); ++PropIt)
		{
			if (PropIt->PropertyFlags & CPF_ReturnParm) continue;
			if (FTextProperty* TextProp = CastField<FTextProperty>(*PropIt))
			{
				TextProp->SetPropertyValue_InContainer(ParmsMem, Value);
				bWroteText = true;
				break;
			}
		}

		if (bWroteText) Target->ProcessEvent(Func, ParmsMem);
	}

	void InvokeSetEnumOrByteParam(UObject* Target, const TCHAR* FuncName, uint8 Value)
	{
		if (!IsValid(Target)) return;
		UFunction* Func = Target->FindFunction(FuncName);
		if (!Func) return;

		FStructOnScope ParmsScope(Func);
		uint8* ParmsMem = ParmsScope.GetStructMemory();
		if (!ParmsMem) return;

		bool bWrote = false;
		for (TFieldIterator<FProperty> PropIt(Func); PropIt && (PropIt->PropertyFlags & CPF_Parm); ++PropIt)
		{
			if (PropIt->PropertyFlags & CPF_ReturnParm) continue;
			if (FEnumProperty* EnumProp = CastField<FEnumProperty>(*PropIt))
			{
				if (FNumericProperty* Underlying = EnumProp->GetUnderlyingProperty())
				{
					Underlying->SetIntPropertyValue(EnumProp->ContainerPtrToValuePtr<void>(ParmsMem), static_cast<int64>(Value));
					bWrote = true;
					break;
				}
			}
			else if (FByteProperty* ByteProp = CastField<FByteProperty>(*PropIt))
			{
				ByteProp->SetPropertyValue_InContainer(ParmsMem, Value);
				bWrote = true;
				break;
			}
		}

		if (bWrote) Target->ProcessEvent(Func, ParmsMem);
	}

	void InvokeSetFloatParam(UObject* Target, const TCHAR* FuncName, float Value)
	{
		if (!IsValid(Target)) return;
		UFunction* Func = Target->FindFunction(FuncName);
		if (!Func) return;

		FStructOnScope ParmsScope(Func);
		uint8* ParmsMem = ParmsScope.GetStructMemory();
		if (!ParmsMem) return;

		bool bWrote = false;
		for (TFieldIterator<FProperty> PropIt(Func); PropIt && (PropIt->PropertyFlags & CPF_Parm); ++PropIt)
		{
			if (PropIt->PropertyFlags & CPF_ReturnParm) continue;
			if (FNumericProperty* NumProp = CastField<FNumericProperty>(*PropIt))
			{
				if (NumProp->IsFloatingPoint())
				{
					NumProp->SetFloatingPointPropertyValue(NumProp->ContainerPtrToValuePtr<void>(ParmsMem), static_cast<double>(Value));
					bWrote = true;
					break;
				}
			}
		}

		if (bWrote) Target->ProcessEvent(Func, ParmsMem);
	}

	bool InvokeSetCalendarForecastOpen(APlayerController* PC, bool bOpen)
	{
		if (!IsValid(PC)) return false;
		UFunction* SetOpenFunc = PC->FindFunction(TEXT("SetCalendarForecastOpen"));
		if (!SetOpenFunc) return false;

		FStructOnScope ParmsScope(SetOpenFunc);
		uint8* ParmsMem = ParmsScope.GetStructMemory();
		if (!ParmsMem) return false;

		bool bWroteBool = false;
		for (TFieldIterator<FProperty> PropIt(SetOpenFunc); PropIt && (PropIt->PropertyFlags & CPF_Parm); ++PropIt)
		{
			if (PropIt->PropertyFlags & CPF_ReturnParm) continue;
			if (FBoolProperty* BoolProp = CastField<FBoolProperty>(*PropIt))
			{
				BoolProp->SetPropertyValue_InContainer(ParmsMem, bOpen);
				bWroteBool = true;
				break;
			}
		}

		if (bWroteBool) PC->ProcessEvent(SetOpenFunc, ParmsMem);
		return bWroteBool;
	}
}

AUDSC_CalendarForecastActor::AUDSC_CalendarForecastActor()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = false;
	bAlwaysRelevant = false;

	InteractionDisplayText = LOCTEXT("InteractionDisplay", "查看日历与天气");
	InteractionTooltipText = LOCTEXT("InteractionTooltip", "查看实际排期日期和近期天气预报");

	SceneRootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRootComponent"));
	SetRootComponent(SceneRootComponent);

	BoardMeshComponent = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BoardMeshComponent"));
	BoardMeshComponent->SetupAttachment(RootComponent);
	BoardMeshComponent->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	BoardMeshComponent->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);

	PromptWidgetComponent = CreateDefaultSubobject<UWidgetComponent>(TEXT("PromptWidgetComponent"));
	PromptWidgetComponent->SetupAttachment(BoardMeshComponent);
	PromptWidgetComponent->SetWidgetSpace(EWidgetSpace::Screen);
	PromptWidgetComponent->SetDrawAtDesiredSize(true);

	UClass* InteractableClass = ResolveEIInteractableClass();
	CalendarInteractableComponent = Cast<USceneComponent>(
		CreateDefaultSubobject(
			TEXT("CalendarInteractableComponent"),
			USceneComponent::StaticClass(),
			InteractableClass ? InteractableClass : USceneComponent::StaticClass(),
			/*bIsRequired=*/true,
			/*bIsTransient=*/false));
	if (CalendarInteractableComponent)
	{
		CalendarInteractableComponent->SetupAttachment(BoardMeshComponent);
		CalendarInteractableComponent->SetRelativeLocation(FVector(0.0f, 0.0f, 28.0f));
	}
}

void AUDSC_CalendarForecastActor::PostInitializeComponents()
{
	Super::PostInitializeComponents();
	UClass* InteractableClass = ResolveEIInteractableClass();
	if (!InteractableClass) return;
	if (!CalendarInteractableComponent || CalendarInteractableComponent->GetClass() == USceneComponent::StaticClass())
	{
		if (CalendarInteractableComponent)
		{
			// Move and rename placeholder out of this Outer before destroying to avoid StaticAllocateObject class-mismatch Fatal.
			CalendarInteractableComponent->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional);
			CalendarInteractableComponent->DestroyComponent();
			CalendarInteractableComponent = nullptr;
		}
		CalendarInteractableComponent = NewObject<USceneComponent>(this, InteractableClass, TEXT("CalendarInteractableComponent"));
		if (CalendarInteractableComponent)
		{
			AddInstanceComponent(CalendarInteractableComponent);
			CalendarInteractableComponent->SetupAttachment(BoardMeshComponent);
			CalendarInteractableComponent->SetRelativeLocation(FVector(0.0f, 0.0f, 28.0f));
			CalendarInteractableComponent->RegisterComponent();
		}
	}
}

void AUDSC_CalendarForecastActor::BeginPlay()
{
	Super::BeginPlay();
	if (!CalendarInteractableComponent) return;

	// Bind both OnPredictedInteract and OnInteract (debounced in HandleInteract) so interaction still works when client prediction is disabled.
	if (FMulticastDelegateProperty* PredictedProp = FindFProperty<FMulticastDelegateProperty>(CalendarInteractableComponent->GetClass(), TEXT("OnPredictedInteract")))
	{
		FScriptDelegate ScriptDel;
		ScriptDel.BindUFunction(this, TEXT("HandleInteract"));
		PredictedProp->AddDelegate(MoveTemp(ScriptDel), CalendarInteractableComponent);
	}
	if (FMulticastDelegateProperty* InteractProp = FindFProperty<FMulticastDelegateProperty>(CalendarInteractableComponent->GetClass(), TEXT("OnInteract")))
	{
		FScriptDelegate ScriptDel;
		ScriptDel.BindUFunction(this, TEXT("HandleInteract"));
		InteractProp->AddDelegate(MoveTemp(ScriptDel), CalendarInteractableComponent);
	}

	InvokeSetEnumOrByteParam(CalendarInteractableComponent, TEXT("SetInteractionType"), static_cast<uint8>(InteractionType));
	InvokeSetFloatParam(CalendarInteractableComponent, TEXT("SetInteractionDuration"), 0.0f);
	InvokeSetTextFunc(CalendarInteractableComponent, TEXT("SetDisplayText"), InteractionDisplayText);
	InvokeSetTextFunc(CalendarInteractableComponent, TEXT("SetTooltipText"), InteractionTooltipText);
}

void AUDSC_CalendarForecastActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (CalendarInteractableComponent)
	{
		FScriptDelegate ScriptDel;
		ScriptDel.BindUFunction(this, TEXT("HandleInteract"));
		if (FMulticastDelegateProperty* PredictedProp = FindFProperty<FMulticastDelegateProperty>(CalendarInteractableComponent->GetClass(), TEXT("OnPredictedInteract")))
		{
			PredictedProp->RemoveDelegate(ScriptDel, CalendarInteractableComponent);
		}
		if (FMulticastDelegateProperty* InteractProp = FindFProperty<FMulticastDelegateProperty>(CalendarInteractableComponent->GetClass(), TEXT("OnInteract")))
		{
			InteractProp->RemoveDelegate(ScriptDel, CalendarInteractableComponent);
		}
	}
	CloseForecastUI();
	Super::EndPlay(EndPlayReason);
}

void AUDSC_CalendarForecastActor::HandleInteract(
	UActorComponent* Interactor,
	USceneComponent* Interactable,
	bool bIsLocal)
{
	(void)Interactable;
	if (!bIsLocal || !Interactor) return;

	APawn* InteractorPawn = Cast<APawn>(Interactor->GetOwner());
	if (!InteractorPawn) return;

	APlayerController* PC = Cast<APlayerController>(InteractorPawn->GetController());
	if (!PC || !PC->IsLocalController()) return;

	const double NowSeconds = GetWorld() ? GetWorld()->GetTimeSeconds() : -1.0;
	if (NowSeconds >= 0.0 && (NowSeconds - LastInteractWorldSeconds) < 0.05) return;
	LastInteractWorldSeconds = NowSeconds;

	if (InvokeSetCalendarForecastOpen(PC, true))
	{
		bRoutedForecastOpenToController = true;
		RoutedController = PC;
		OnCalendarForecastOpened.Broadcast(this, PC);
		return;
	}

	OpenForecastUI(PC);
}

void AUDSC_CalendarForecastActor::OpenForecastUI(APlayerController* PlayerController)
{
	if (!PlayerController || !PlayerController->IsLocalController()) return;
	if (IsForecastUIOpen()) return;

	if (!ActiveForecastWidget)
	{
		UClass* WidgetClass = ForecastWidgetClass ? ForecastWidgetClass.Get() : UUDSC_CalendarForecastWidget::StaticClass();
		ActiveForecastWidget = CreateWidget<UUDSC_CalendarForecastWidget>(PlayerController, WidgetClass);
	}

	if (!ActiveForecastWidget) return;

	ActiveForecastWidget->OnRequestClose.RemoveAll(this);
	ActiveForecastWidget->OnRequestClose.AddUObject(this, &AUDSC_CalendarForecastActor::CloseForecastUI);

	if (!ActiveForecastWidget->IsInViewport()) ActiveForecastWidget->AddToViewport(100);

	ActiveForecastWidget->OpenForCurrentDate();

	FInputModeGameAndUI InputMode;
	InputMode.SetWidgetToFocus(ActiveForecastWidget->TakeWidget());
	InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	PlayerController->SetInputMode(InputMode);
	PlayerController->SetShowMouseCursor(true);

	OnCalendarForecastOpened.Broadcast(this, PlayerController);
}

void AUDSC_CalendarForecastActor::CloseForecastUI()
{
	if (bRoutedForecastOpenToController)
	{
		APlayerController* PC = RoutedController.Get();
		bRoutedForecastOpenToController = false;
		RoutedController.Reset();
		if (IsValid(PC))
		{
			InvokeSetCalendarForecastOpen(PC, false);
			if (PC->IsLocalController()) OnCalendarForecastClosed.Broadcast(this, PC);
		}
		return;
	}

	if (!ActiveForecastWidget) return;

	UUDSC_CalendarForecastWidget* WidgetToClose = ActiveForecastWidget;
	ActiveForecastWidget = nullptr;

	APlayerController* PC = WidgetToClose->GetOwningPlayer();
	WidgetToClose->OnRequestClose.RemoveAll(this);
	if (WidgetToClose->IsInViewport()) WidgetToClose->RemoveFromParent();
	WidgetToClose->CloseForecastWidget();

	if (PC && PC->IsLocalController())
	{
		FInputModeGameOnly InputMode;
		PC->SetInputMode(InputMode);
		PC->SetShowMouseCursor(false);
		OnCalendarForecastClosed.Broadcast(this, PC);
	}
}

bool AUDSC_CalendarForecastActor::IsForecastUIOpen() const
{
	return (ActiveForecastWidget && ActiveForecastWidget->IsInViewport()) || bRoutedForecastOpenToController;
}

#undef LOCTEXT_NAMESPACE
