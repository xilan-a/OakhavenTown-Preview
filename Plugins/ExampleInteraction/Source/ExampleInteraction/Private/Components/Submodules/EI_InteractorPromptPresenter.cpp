// Copyright Vinipi Studios 2024. All rights reserved.

#include "Components/Submodules/EI_InteractorPromptPresenter.h"

#include "Blueprint/UserWidget.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/EI_InteractableComponent.h"
#include "Components/EI_InteractorComponent.h"
#include "Components/WidgetComponent.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Misc/App.h"
#include "Settings/EI_InteractionSettings.h"
#include "TimerManager.h"

void FEI_InteractorPromptPresenter::TickPresenter(UEI_InteractorComponent& Interactor, float DeltaTime)
{
	if (!UEI_InteractionSettings::GetActiveConfig().bEnableInteractionPromptUI)
	{
		if (Interactor.bPendingPresentPromptNextTick ||
			Interactor.PendingInteractionPromptTarget.IsValid() ||
			(IsValid(Interactor.InteractionPromptPresenter) && Interactor.InteractionPromptPresenter->IsVisible()))
		{
			HideInteractionPrompt(Interactor);
		}
		return;
	}

	bool bPresentedPromptThisTick = false;
	if (Interactor.bPendingPresentPromptNextTick)
	{
		Interactor.bPendingPresentPromptNextTick = false;
		UEI_InteractableComponent* Target = Interactor.PendingInteractionPromptTarget.Get();
		Interactor.PendingInteractionPromptTarget.Reset();
		if (ShouldPresentInteractionPrompt(Interactor, Target))
		{
			PresentInteractionPrompt(Interactor, Target);
			bPresentedPromptThisTick = true;
		}
		else
		{
			HideInteractionPrompt(Interactor);
		}
	}

	if (!bPresentedPromptThisTick)
	{
		UpdateInteractionPromptFade(Interactor, DeltaTime);
	}

	// 跟随目标的世界坐标更新，并在 World 空间下计算面向当前所属玩家相机的 Billboard 朝向
	if (IsValid(Interactor.InteractionPromptPresenter) && Interactor.InteractionPromptPresenter->IsVisible())
	{
		if (Interactor.PresentedInteractionPromptTarget.IsValid())
		{
			const FVector TargetLocation = Interactor.PresentedInteractionPromptTarget->GetComponentLocation();
			FRotator TargetRotation = Interactor.PresentedInteractionPromptTarget->GetComponentRotation();

			if (Interactor.PresentedInteractionPromptTarget->GetWidgetSpace() == EWidgetSpace::World)
			{
				const APawn* PawnOwner = Cast<APawn>(Interactor.GetOwner());
				const APlayerController* PC = PawnOwner ? Cast<APlayerController>(PawnOwner->GetController()) : nullptr;
				if (PC && PC->PlayerCameraManager)
				{
					const FRotator CamRot = PC->PlayerCameraManager->GetCameraRotation();
					TargetRotation = (-CamRot.Vector()).Rotation();
				}
				else if (PawnOwner)
				{
					TargetRotation = (-PawnOwner->GetViewRotation().Vector()).Rotation();
				}
			}

			Interactor.InteractionPromptPresenter->SetWorldLocationAndRotation(TargetLocation, TargetRotation);
			Interactor.InteractionPromptPresenter->SetWorldScale3D(FVector::OneVector);
		}
		else if (Interactor.PendingInteractionPromptTarget.IsValid())
		{
			if (UUserWidget* StaleWidget = Interactor.InteractionPromptPresenter->GetWidget())
			{
				UnbindInteractionPromptWidget(nullptr, StaleWidget);
			}
			UWorld* CurrentWorld = Interactor.GetWorld();
			const bool bShowTimerActive = CurrentWorld && CurrentWorld->GetTimerManager().IsTimerActive(Interactor.InteractionPromptShowTimerHandle);
			if (!bShowTimerActive && !Interactor.bPendingPresentPromptNextTick)
			{
				HandleInteractionPromptShowDelayElapsed(Interactor);
			}
		}
		else if (!Interactor.bInteractionPromptFadeActive || Interactor.InteractionPromptFadeTargetOpacity > KINDA_SMALL_NUMBER)
		{
			HideInteractionPrompt(Interactor);
		}
	}
}

bool FEI_InteractorPromptPresenter::ShouldPresentInteractionPrompt(
	const UEI_InteractorComponent& Interactor,
	const UEI_InteractableComponent* Interactable)
{
	if (!UEI_InteractionSettings::GetActiveConfig().bEnableInteractionPromptUI) return false;

	if (!Interactor.bDetectionActive || !IsValid(Interactable) || Interactable != Interactor.HoveringInteractable ||
		!Interactable->IsInteractionPromptLocallyEnabled() || Interactor.IsInteractionPromptSuppressed() ||
		Interactable->GetInteractionPromptWidgetClass() == nullptr)
	{
		return false;
	}

	const FEI_InteractionQueryResult QRes = Interactable->QueryCanInteract(const_cast<UEI_InteractorComponent*>(&Interactor));
	if (!QRes.bCanInteract && !QRes.bShowPromptWhenLocked) return false;

	return true;
}

bool FEI_InteractorPromptPresenter::EnsureInteractionPromptPresenter(
	UEI_InteractorComponent& Interactor,
	ULocalPlayer* LocalPlayer)
{
	if (IsValid(Interactor.InteractionPromptPresenter))
	{
		if (IsValid(LocalPlayer) && Interactor.InteractionPromptPresenter->GetOwnerPlayer() != LocalPlayer)
		{
			Interactor.InteractionPromptPresenter->SetOwnerPlayer(LocalPlayer);
		}
		return true;
	}

	AActor* OwnerActor = Interactor.GetOwner();
	if (!IsValid(OwnerActor)) return false;

	Interactor.InteractionPromptPresenter = NewObject<UWidgetComponent>(OwnerActor, NAME_None, RF_Transient);
	if (!IsValid(Interactor.InteractionPromptPresenter)) return false;

	OwnerActor->AddInstanceComponent(Interactor.InteractionPromptPresenter);
	if (USceneComponent* RootComponent = OwnerActor->GetRootComponent())
	{
		Interactor.InteractionPromptPresenter->SetupAttachment(RootComponent);
	}

	Interactor.InteractionPromptPresenter->SetWidgetSpace(EWidgetSpace::Screen);
	Interactor.InteractionPromptPresenter->SetDrawAtDesiredSize(true);
	Interactor.InteractionPromptPresenter->SetPivot(FVector2D(0.5f, 1.f));
	Interactor.InteractionPromptPresenter->SetGenerateOverlapEvents(false);
	Interactor.InteractionPromptPresenter->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Interactor.InteractionPromptPresenter->SetTwoSided(true);
	// 分屏隔离：World 空间提示仅对所属本地玩家可见
	Interactor.InteractionPromptPresenter->SetOnlyOwnerSee(true);
	// 开启 TickWhenOffscreen，杜绝 Screen 空间下因无 3D 渲染代理更新 LastRenderTime 而被 ShouldDrawWidget 剔除
	Interactor.InteractionPromptPresenter->SetTickWhenOffscreen(true);
	Interactor.InteractionPromptPresenter->PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
	if (IsValid(LocalPlayer))
	{
		Interactor.InteractionPromptPresenter->SetOwnerPlayer(LocalPlayer);
	}
	Interactor.InteractionPromptPresenter->RegisterComponent();
	Interactor.InteractionPromptPresenter->SetVisibility(false, true);
	ApplyInteractionPromptOpacity(Interactor, 0.f);
	return true;
}

void FEI_InteractorPromptPresenter::DestroyInteractionPromptPresenter(UEI_InteractorComponent& Interactor)
{
	CancelPendingInteractionPrompt(Interactor);

	if (IsValid(Interactor.HoveringInteractable))
	{
		Interactor.HoveringInteractable->OnUpdateWidgetInfo.RemoveDynamic(
			&Interactor, &UEI_InteractorComponent::HandleInteractionPromptSourceUpdated);
	}

	if (IsValid(Interactor.InteractionPromptPresenter))
	{
		if (UUserWidget* UserWidget = Interactor.InteractionPromptPresenter->GetWidget())
		{
			UnbindInteractionPromptWidget(Interactor.PresentedInteractionPromptTarget.Get(), UserWidget);
		}

		Interactor.InteractionPromptPresenter->SetWidget(nullptr);
		Interactor.InteractionPromptPresenter->ReleaseResources();
		Interactor.InteractionPromptPresenter->DestroyComponent();
		Interactor.InteractionPromptPresenter = nullptr;
	}

	for (TPair<TSubclassOf<UUserWidget>, TObjectPtr<UUserWidget>>& Pair : Interactor.PooledPromptWidgets)
	{
		if (IsValid(Pair.Value))
		{
			UnbindInteractionPromptWidget(Interactor.PresentedInteractionPromptTarget.Get(), Pair.Value);
		}
	}
	Interactor.PooledPromptWidgets.Reset();

	Interactor.PendingInteractionPromptTarget.Reset();
	Interactor.PresentedInteractionPromptTarget.Reset();
	Interactor.bInteractionPromptFadeActive = false;
	Interactor.InteractionPromptOpacity = 0.f;
}

void FEI_InteractorPromptPresenter::RequestInteractionPrompt(
	UEI_InteractorComponent& Interactor,
	UEI_InteractableComponent* Interactable)
{
	if (!ShouldPresentInteractionPrompt(Interactor, Interactable))
	{
		HideInteractionPrompt(Interactor);
		return;
	}

	if (Interactor.PresentedInteractionPromptTarget.Get() == Interactable &&
		IsValid(Interactor.InteractionPromptPresenter) &&
		Interactor.InteractionPromptPresenter->IsVisible())
	{
		if (Interactor.InteractionPromptFadeTargetOpacity >= 1.f) return;
		const float FadeScale = FMath::Max(0.f, UEI_InteractionSettings::GetActiveConfig().PromptFadeDurationScale);
		StartInteractionPromptFade(Interactor, 1.f, Interactor.InteractionPromptFadeInDuration * FadeScale);
		return;
	}

	UWorld* World = Interactor.GetWorld();
	if (!IsValid(World)) return;

	if (Interactor.PendingInteractionPromptTarget.Get() == Interactable &&
		World->GetTimerManager().IsTimerActive(Interactor.InteractionPromptShowTimerHandle))
	{
		return;
	}

	CancelPendingInteractionPrompt(Interactor);
	Interactor.PendingInteractionPromptTarget = Interactable;

	if (Interactor.PresentedInteractionPromptTarget.IsValid() &&
		Interactor.PresentedInteractionPromptTarget.Get() != Interactable)
	{
		HideInteractionPrompt(Interactor);
		Interactor.PendingInteractionPromptTarget = Interactable;
	}

	const float EffectiveShowDelay = Interactor.GetInteractionPromptShowDelay();
	if (EffectiveShowDelay <= 0.f)
	{
		HandleInteractionPromptShowDelayElapsed(Interactor);
		return;
	}

	World->GetTimerManager().SetTimer(
		Interactor.InteractionPromptShowTimerHandle,
		&Interactor,
		&UEI_InteractorComponent::HandleInteractionPromptShowDelayElapsed,
		EffectiveShowDelay,
		false);
}

void FEI_InteractorPromptPresenter::HideInteractionPrompt(UEI_InteractorComponent& Interactor)
{
	CancelPendingInteractionPrompt(Interactor);

	if (!IsValid(Interactor.InteractionPromptPresenter))
	{
		Interactor.PresentedInteractionPromptTarget.Reset();
		return;
	}

	if (UUserWidget* UserWidget = Interactor.InteractionPromptPresenter->GetWidget())
	{
		UnbindInteractionPromptWidget(Interactor.PresentedInteractionPromptTarget.Get(), UserWidget);
	}
	const float FadeScale = FMath::Max(0.f, UEI_InteractionSettings::GetActiveConfig().PromptFadeDurationScale);
	StartInteractionPromptFade(Interactor, 0.f, Interactor.InteractionPromptFadeOutDuration * FadeScale);
}

void FEI_InteractorPromptPresenter::CancelPendingInteractionPrompt(UEI_InteractorComponent& Interactor)
{
	Interactor.bPendingPresentPromptNextTick = false;
	Interactor.bSkipNextInteractionPromptFadeTick = false;
	if (UWorld* World = Interactor.GetWorld())
	{
		World->GetTimerManager().ClearTimer(Interactor.InteractionPromptShowTimerHandle);
	}
	Interactor.InteractionPromptShowTimerHandle.Invalidate();
	Interactor.PendingInteractionPromptTarget.Reset();
}

void FEI_InteractorPromptPresenter::HandleInteractionPromptShowDelayElapsed(UEI_InteractorComponent& Interactor)
{
	UEI_InteractableComponent* Interactable = Interactor.PendingInteractionPromptTarget.Get();
	Interactor.InteractionPromptShowTimerHandle.Invalidate();

	if (!ShouldPresentInteractionPrompt(Interactor, Interactable))
	{
		Interactor.PendingInteractionPromptTarget.Reset();
		HideInteractionPrompt(Interactor);
		return;
	}

	if (Interactor.PresentedInteractionPromptTarget.Get() == Interactable &&
		IsValid(Interactor.InteractionPromptPresenter) &&
		Interactor.InteractionPromptPresenter->IsVisible())
	{
		Interactor.PendingInteractionPromptTarget.Reset();
		if (Interactor.InteractionPromptFadeTargetOpacity < 1.f)
		{
			const float FadeScale = FMath::Max(0.f, UEI_InteractionSettings::GetActiveConfig().PromptFadeDurationScale);
			StartInteractionPromptFade(Interactor, 1.f, Interactor.InteractionPromptFadeInDuration * FadeScale);
		}
		return;
	}

	Interactor.bPendingPresentPromptNextTick = true;
}

void FEI_InteractorPromptPresenter::PresentInteractionPrompt(
	UEI_InteractorComponent& Interactor,
	UEI_InteractableComponent* Interactable)
{
	if (!FApp::CanEverRender() || !ShouldPresentInteractionPrompt(Interactor, Interactable)) return;

	TGuardValue<bool> PresentingGuard(Interactor.bIsPresentingInteractionPrompt, true);
	CancelPendingInteractionPrompt(Interactor);

	APawn* Pawn = Cast<APawn>(Interactor.GetOwner());
	APlayerController* PlayerController = IsValid(Pawn) ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
	ULocalPlayer* LocalPlayer = IsValid(PlayerController) ? PlayerController->GetLocalPlayer() : nullptr;
	if (!EnsureInteractionPromptPresenter(Interactor, LocalPlayer)) return;

	TSubclassOf<UUserWidget> WidgetClass = Interactable->GetInteractionPromptWidgetClass();
	if (!WidgetClass)
	{
		HideInteractionPrompt(Interactor);
		return;
	}

	UUserWidget* ExistingWidget = Interactor.InteractionPromptPresenter->GetWidget();
	if (IsValid(ExistingWidget))
	{
		UnbindInteractionPromptWidget(Interactor.PresentedInteractionPromptTarget.Get(), ExistingWidget);
	}

	// 换类或重配置前先隐藏，防止 SetWidgetClass / SetWidget 首帧以不透明状态闪现
	Interactor.InteractionPromptPresenter->SetVisibility(false, true);
	ConfigureInteractionPromptPresenter(Interactor, Interactable);

	// 按 WidgetClass 池化复用 UUserWidget 实例，避免反复创建销毁引发 GC 抖动
	UUserWidget* UserWidget = nullptr;
	if (TObjectPtr<UUserWidget>* PooledPtr = Interactor.PooledPromptWidgets.Find(WidgetClass))
	{
		if (IsValid(*PooledPtr) && (!IsValid(LocalPlayer) || (*PooledPtr)->GetOwningLocalPlayer() == LocalPlayer))
		{
			UserWidget = *PooledPtr;
		}
		else
		{
			Interactor.PooledPromptWidgets.Remove(WidgetClass);
		}
	}

	if (!IsValid(UserWidget))
	{
		UWorld* World = Interactor.GetWorld();
		if (IsValid(PlayerController))
		{
			UserWidget = CreateWidget<UUserWidget>(PlayerController, WidgetClass);
		}
		else if (IsValid(World))
		{
			UserWidget = CreateWidget<UUserWidget>(World, WidgetClass);
		}

		if (IsValid(UserWidget))
		{
			Interactor.PooledPromptWidgets.Add(WidgetClass, UserWidget);
		}
	}

	if (!IsValid(UserWidget))
	{
		HideInteractionPrompt(Interactor);
		return;
	}

	// 注入 Presenter 前先严格归零透明度，杜绝首帧闪现
	UserWidget->SetVisibility(ESlateVisibility::HitTestInvisible);
	UserWidget->SetRenderOpacity(0.f);
	if (Interactor.InteractionPromptPresenter->GetWidget() != UserWidget)
	{
		Interactor.InteractionPromptPresenter->SetWidget(UserWidget);
	}

	Interactor.PresentedInteractionPromptTarget = Interactable;

	// 0. 呈现前先将根透明度严格锁为 0.0f，并先同步挂入 WidgetComponent（Screen 层 / World 窗口）持久持有 Slate 实例，
	//    杜绝局部 TakeWidget() 临时引用出作用域触发 SObjectWidget 析构 -> NativeDestruct() 清空 BoundInteractableComponent 与委托绑定！
	ApplyInteractionPromptOpacity(Interactor, 0.f);
	Interactor.InteractionPromptPresenter->SetTickMode(ETickMode::Enabled);
	Interactor.InteractionPromptPresenter->SetVisibility(true, true);
	Interactor.InteractionPromptPresenter->SetComponentTickEnabled(true);
	Interactor.InteractionPromptPresenter->UpdateWidget();

	// 1. 在 Slate 容器稳定持有控件后再初始化控件数据与回调绑定，确保 BoundInteractableComponent 与 OnUpdateWidgetInfo 持久生效
	Interactable->InitializeInteractionPromptWidget(UserWidget, &Interactor);

	// 2. 再次确认初始透明度严格归零（防止蓝图回调改写根透明度）
	ApplyInteractionPromptOpacity(Interactor, 0.f);

	// 3. 强制 Slate 布局预计算并请求渲染更新，确保尺寸和几何体有效杜绝首帧闪烁
	UserWidget->ForceLayoutPrepass();
	Interactor.InteractionPromptPresenter->RequestRenderUpdate();

	// 5. 如果呈现时已存在交互进度，同步初始进度与死区逻辑
	if (Interactable->GetInteractionTime() > 0.f && Interactable->GetInteractionDuration() > 0.f)
	{
		Interactable->SetCurrentInteractionTime(Interactable->GetInteractionTime(), &Interactor);
	}

	const float FadeScale = FMath::Max(0.f, UEI_InteractionSettings::GetActiveConfig().PromptFadeDurationScale);
	const float EffectiveFadeInDuration = Interactor.InteractionPromptFadeInDuration * FadeScale;
	if (EffectiveFadeInDuration <= KINDA_SMALL_NUMBER)
	{
		// 零淡入时依然保留 1 帧 0.0f 预热帧，待 Slate 完成首帧投影后于下一帧瞬间显示为 1.0f
		Interactor.InteractionPromptFadeStartOpacity = 0.f;
		Interactor.InteractionPromptFadeTargetOpacity = 1.f;
		Interactor.InteractionPromptFadeElapsed = 0.f;
		Interactor.InteractionPromptFadeDuration = 0.f;
		Interactor.bInteractionPromptFadeActive = true;
		Interactor.bSkipNextInteractionPromptFadeTick = true;
	}
	else
	{
		StartInteractionPromptFade(Interactor, 1.f, EffectiveFadeInDuration);
		if (Interactor.bInteractionPromptFadeActive)
		{
			Interactor.bSkipNextInteractionPromptFadeTick = true;
		}
	}
}

void FEI_InteractorPromptPresenter::ConfigureInteractionPromptPresenter(
	UEI_InteractorComponent& Interactor,
	UEI_InteractableComponent* Interactable)
{
	if (!IsValid(Interactor.InteractionPromptPresenter) || !IsValid(Interactable)) return;

	const EWidgetSpace OldSpace = Interactor.InteractionPromptPresenter->GetWidgetSpace();
	const EWidgetSpace NewSpace = Interactable->GetWidgetSpace();
	const bool bSpaceChanged = (OldSpace != NewSpace);

	if (bSpaceChanged)
	{
		// World <-> Screen 切换时先解绑并显式 ReleaseResources()，防止游戏世界 ReregisterComponent 泄漏 RenderTarget / SVirtualWindow
		Interactor.InteractionPromptPresenter->SetVisibility(false, true);
		Interactor.InteractionPromptPresenter->SetWidget(nullptr);
		Interactor.InteractionPromptPresenter->ReleaseResources();
		Interactor.InteractionPromptPresenter->SetWidgetSpace(NewSpace);
		Interactor.InteractionPromptPresenter->SetBlendMode(EWidgetBlendMode::Transparent);
		if (Interactor.InteractionPromptPresenter->IsRegistered())
		{
			Interactor.InteractionPromptPresenter->ReregisterComponent();
		}
	}
	else
	{
		Interactor.InteractionPromptPresenter->SetWidgetSpace(NewSpace);
	}

	FVector2D TargetDrawSize = Interactable->GetDrawSize();
	if (TargetDrawSize.IsNearlyZero()) TargetDrawSize = FVector2D(200.f, 80.f);
	Interactor.InteractionPromptPresenter->SetDrawSize(TargetDrawSize);
	Interactor.InteractionPromptPresenter->SetDrawAtDesiredSize(Interactable->GetDrawAtDesiredSize());
	Interactor.InteractionPromptPresenter->SetPivot(Interactable->GetPivot());
	Interactor.InteractionPromptPresenter->SetTwoSided(Interactable->GetTwoSided());
	Interactor.InteractionPromptPresenter->SetOnlyOwnerSee(true);

	// 保持 Presenter 处于独立世界变换空间，防止世界物品被 Destroy 时导致 Presenter 生命周期错乱或缩放畸变
	Interactor.InteractionPromptPresenter->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
	Interactor.InteractionPromptPresenter->SetWorldLocationAndRotation(
		Interactable->GetComponentLocation(),
		Interactable->GetComponentRotation());
	Interactor.InteractionPromptPresenter->SetWorldScale3D(FVector::OneVector);

	if (NewSpace == EWidgetSpace::World)
	{
		Interactor.InteractionPromptPresenter->UpdateMaterialInstanceParameters();
		Interactor.InteractionPromptPresenter->MarkRenderStateDirty();
	}
}

void FEI_InteractorPromptPresenter::UnbindInteractionPromptWidget(
	UEI_InteractableComponent* Interactable,
	UUserWidget* UserWidget)
{
	if (!IsValid(Interactable) || !IsValid(UserWidget)) return;

	Interactable->OnUpdateWidgetInfo.RemoveAll(UserWidget);
	Interactable->OnOverlapUpdated.RemoveAll(UserWidget);
	Interactable->OnHoverUpdated.RemoveAll(UserWidget);
	Interactable->OnInteractionPercentageUpdated.RemoveAll(UserWidget);
}

void FEI_InteractorPromptPresenter::StartInteractionPromptFade(
	UEI_InteractorComponent& Interactor,
	float TargetOpacity,
	float Duration)
{
	Interactor.InteractionPromptFadeStartOpacity = Interactor.InteractionPromptOpacity;
	Interactor.InteractionPromptFadeTargetOpacity = FMath::Clamp(TargetOpacity, 0.f, 1.f);
	Interactor.InteractionPromptFadeElapsed = 0.f;
	Interactor.InteractionPromptFadeDuration = FMath::Max(0.f, Duration);

	if (Interactor.InteractionPromptFadeDuration <= KINDA_SMALL_NUMBER ||
		FMath::IsNearlyEqual(Interactor.InteractionPromptFadeStartOpacity, Interactor.InteractionPromptFadeTargetOpacity))
	{
		Interactor.bInteractionPromptFadeActive = false;
		ApplyInteractionPromptOpacity(Interactor, Interactor.InteractionPromptFadeTargetOpacity);
		if (FMath::IsNearlyZero(Interactor.InteractionPromptFadeTargetOpacity))
		{
			FinalizeHiddenInteractionPrompt(Interactor);
		}
		return;
	}

	Interactor.bInteractionPromptFadeActive = true;
}

void FEI_InteractorPromptPresenter::UpdateInteractionPromptFade(
	UEI_InteractorComponent& Interactor,
	float DeltaTime)
{
	if (!Interactor.bInteractionPromptFadeActive) return;
	if (Interactor.bSkipNextInteractionPromptFadeTick)
	{
		Interactor.bSkipNextInteractionPromptFadeTick = false;
		ApplyInteractionPromptOpacity(Interactor, Interactor.InteractionPromptFadeStartOpacity);
		return;
	}

	Interactor.InteractionPromptFadeElapsed += FMath::Max(0.f, DeltaTime);
	ApplyInteractionPromptOpacity(Interactor, EvaluateInteractionPromptFade(
		Interactor.InteractionPromptFadeStartOpacity,
		Interactor.InteractionPromptFadeTargetOpacity,
		Interactor.InteractionPromptFadeElapsed,
		Interactor.InteractionPromptFadeDuration));

	if (Interactor.InteractionPromptFadeElapsed >= Interactor.InteractionPromptFadeDuration)
	{
		Interactor.bInteractionPromptFadeActive = false;
		ApplyInteractionPromptOpacity(Interactor, Interactor.InteractionPromptFadeTargetOpacity);
		if (FMath::IsNearlyZero(Interactor.InteractionPromptFadeTargetOpacity))
		{
			FinalizeHiddenInteractionPrompt(Interactor);
		}
	}
}

void FEI_InteractorPromptPresenter::ApplyInteractionPromptOpacity(
	UEI_InteractorComponent& Interactor,
	float Opacity)
{
	Interactor.InteractionPromptOpacity = FMath::Clamp(Opacity, 0.f, 1.f);
	if (!IsValid(Interactor.InteractionPromptPresenter)) return;

	const bool bScreenSpace = Interactor.InteractionPromptPresenter->GetWidgetSpace() == EWidgetSpace::Screen;
	Interactor.InteractionPromptPresenter->SetTintColorAndOpacity(
		FLinearColor(1.f, 1.f, 1.f, bScreenSpace ? 1.f : Interactor.InteractionPromptOpacity));

	if (UUserWidget* UserWidget = Interactor.InteractionPromptPresenter->GetWidget())
	{
		UserWidget->SetRenderOpacity(bScreenSpace ? Interactor.InteractionPromptOpacity : 1.f);
	}
}

void FEI_InteractorPromptPresenter::FinalizeHiddenInteractionPrompt(UEI_InteractorComponent& Interactor)
{
	if (!IsValid(Interactor.InteractionPromptPresenter))
	{
		Interactor.PresentedInteractionPromptTarget.Reset();
		return;
	}

	if (UUserWidget* UserWidget = Interactor.InteractionPromptPresenter->GetWidget())
	{
		UnbindInteractionPromptWidget(Interactor.PresentedInteractionPromptTarget.Get(), UserWidget);
	}
	Interactor.InteractionPromptPresenter->SetVisibility(false, true);
	Interactor.PresentedInteractionPromptTarget.Reset();

	if (!Interactor.bDetectionActive)
	{
		Interactor.SetComponentTickEnabled(false);
	}
}

float FEI_InteractorPromptPresenter::EvaluateInteractionPromptFade(
	float StartOpacity,
	float TargetOpacity,
	float Elapsed,
	float Duration)
{
	if (Duration <= KINDA_SMALL_NUMBER) return FMath::Clamp(TargetOpacity, 0.f, 1.f);

	const float Alpha = FMath::Clamp(Elapsed / Duration, 0.f, 1.f);
	return FMath::Lerp(
		FMath::Clamp(StartOpacity, 0.f, 1.f),
		FMath::Clamp(TargetOpacity, 0.f, 1.f),
		Alpha);
}
