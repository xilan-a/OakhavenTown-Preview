// Copyright @Xilan. Showcase Level & QA Testbed PlayerController.

#include "Framework/GWM_LevelPlayerController.h"
#include "Framework/GWM_LevelCharacter.h"
#include "Framework/GWM_LevelGameMode.h"
#include "UI/GWM_LevelRuntimeWidgets.h"
#include "UI/GWM_LevelControlCenterWidget.h"
#include "Actors/GWM_LevelTestActors.h"
#include "Actors/GWM_LevelArenaBuilder.h"
#include "Utils/GWM_LevelTags.h"
#include "Components/GWM_MapPlayerProxyComponent.h"
#include "Components/GWM_MapPOIComponent.h"
#include "Subsystems/GWM_QuestTrackingSubsystem.h"
#include "Subsystems/GWM_TrackingSubsystem.h"
#include "GameFramework/PlayerState.h"
#include "Types/GWM_Tags.h"
#include "Data/GWM_MapDataAsset.h"
#include "UI/GWM_CompassBarWidget.h"
#include "Components/Overlay.h"
#include "Components/Border.h"
#include "Components/TextBlock.h"
#include "Subsystems/GWM_MapManagerSubsystem.h"
#include "Engine/World.h"
#include "Engine/Texture2D.h"
#include "EngineUtils.h"
#include "Components/InputComponent.h"
#include "Internationalization/Internationalization.h"
#include "Internationalization/Culture.h"
#include "CollisionQueryParams.h"
#include "InputCoreTypes.h"
#include "TimerManager.h"

#define LOCTEXT_NAMESPACE "GWM_Showcase"

namespace GWM_LevelPCConstants
{
	static constexpr double MaxAllowedTeleportCoord = 200000.0;
	static constexpr float MaxInteractDistanceSq = 250000.0f; // 500cm
	static constexpr float MaxFastTravelCooldownSeconds = 60.0f;
	static constexpr double DebugSpawnCooldownSeconds = 1.0;
	static constexpr float InteractionPromptIntervalSeconds = 0.1f;
	static const FName TagClusterDummyBatch(TEXT("GWM_ClusterDummyBatch"));
	static const FName TagRPCBotBatch(TEXT("GWM_RPCBotBatch"));
	static const FName TagArenaSpawned(TEXT("GWM_ArenaSpawned"));
}

AGWM_LevelPlayerController::AGWM_LevelPlayerController(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bShowMouseCursor = false;
}

void AGWM_LevelPlayerController::BeginPlay()
{
	Super::BeginPlay();

	// 仅在本地控制器上初始化客户端侧展示数据资产、任务源、HUD 控件与交互提示轮询（避免服务端每次有远端玩家登录重复重建）
	if (!IsLocalController()) return;

	if (UWorld* World = GetWorld())
	{
		if (UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>())
		{
			const FGameplayTag ShowcaseMapTag = GWM_LevelTags::Map::World::ShowcaseArena.GetTag();
			UGWM_MapDataAsset* ActiveAsset = MapSub->GetMapDataAsset();
			if (!ActiveAsset || ActiveAsset->MapId != ShowcaseMapTag)
			{
				ActiveAsset = AGWM_LevelGameMode::EnsureRuntimeMapDataAsset(World);
			}
			CachedProceduralTileTextures.Reset();
			if (ActiveAsset)
			{
				for (const FGWM_MapTileConfig& Tile : ActiveAsset->MapTiles)
				{
					if (UTexture2D* TileTex = Tile.TileTexture.Get()) CachedProceduralTileTextures.Add(TileTex);
				}
				if (UTexture2D* PlaceholderTex = ActiveAsset->PlaceholderTileTexture.Get()) CachedProceduralTileTextures.AddUnique(PlaceholderTex);
			}
		}
		AGWM_LevelGameMode::EnsureRuntimeQuestSources(World);

		// 使用 0.1s 定时器替代 PlayerTick 每帧射线扫描与全场景遍历
		World->GetTimerManager().SetTimer(
			InteractionPromptTimerHandle,
			this,
			&AGWM_LevelPlayerController::UpdateInteractionPrompt,
			GWM_LevelPCConstants::InteractionPromptIntervalSeconds,
			true);
	}

	EnsureHUDWidget();

	if (!ControlCenterWidget)
	{
		ControlCenterWidget = CreateWidget<UGWM_LevelControlCenterWidget>(this);
		if (ControlCenterWidget)
		{
			ControlCenterWidget->AddToViewport(20);
			ControlCenterWidget->SetVisibility(ESlateVisibility::Collapsed);
		}
	}

	BindPlayerProxyDelegates();
}

void AGWM_LevelPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(InteractionPromptTimerHandle);
	}
	UnbindPlayerProxyDelegates();

#if WITH_EDITOR
	if (bCultureToggled && !OriginalCultureName.IsEmpty())
	{
		FInternationalization::Get().SetCurrentCulture(OriginalCultureName);
		bCultureToggled = false;
	}
#endif

	Super::EndPlay(EndPlayReason);
}

void AGWM_LevelPlayerController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);

	if (IsLocalController()) BindPlayerProxyDelegates();
}

void AGWM_LevelPlayerController::OnUnPossess()
{
	UnbindPlayerProxyDelegates();

	Super::OnUnPossess();
}

void AGWM_LevelPlayerController::AcknowledgePossession(APawn* P)
{
	Super::AcknowledgePossession(P);

	if (IsLocalController()) BindPlayerProxyDelegates();
}

void AGWM_LevelPlayerController::OnRep_PlayerState()
{
	Super::OnRep_PlayerState();

	if (IsLocalController()) BindPlayerProxyDelegates();
}

void AGWM_LevelPlayerController::PlayerTick(float DeltaTime)
{
	Super::PlayerTick(DeltaTime);
}

void AGWM_LevelPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	if (!InputComponent) return;

	InputComponent->BindKey(EKeys::M, IE_Pressed, this, &AGWM_LevelPlayerController::ToggleWorldMap);
	InputComponent->BindKey(EKeys::Tab, IE_Pressed, this, &AGWM_LevelPlayerController::ToggleControlCenter);
	InputComponent->BindKey(EKeys::L, IE_Pressed, this, &AGWM_LevelPlayerController::ToggleLanguage);
	InputComponent->BindKey(EKeys::F, IE_Pressed, this, &AGWM_LevelPlayerController::Interact);
	InputComponent->BindKey(EKeys::C, IE_Pressed, this, &AGWM_LevelPlayerController::ToggleCompassBar);
}

void AGWM_LevelPlayerController::EnsureHUDWidget()
{
	if (!IsLocalController()) return;

	if (!HUDWidget)
	{
		HUDWidget = CreateWidget<UGWM_LevelHUDWidget>(this);
		if (HUDWidget) HUDWidget->AddToViewport(1);
	}
	if (HUDWidget)
	{
		MiniMapWidget = HUDWidget->MiniMapWidget;
		CompassBarWidget = HUDWidget->CompassBarWidget;
		TrackingIndicatorWidget = HUDWidget->TrackingIndicatorWidget;
	}
}

void AGWM_LevelPlayerController::BindPlayerProxyDelegates()
{
	if (!IsLocalController()) return;

	UGWM_MapPlayerProxyComponent* Proxy = GetPlayerProxyComponent();
	if (BoundFastTravelProxy.Get() == Proxy && Proxy != nullptr) return;

	UnbindPlayerProxyDelegates();
	if (!Proxy) return;

	Proxy->OnFastTravelResultNative.RemoveAll(this);
	Proxy->OnFastTravelResultNative.AddUObject(this, &AGWM_LevelPlayerController::HandleFastTravelResult);
	BoundFastTravelProxy = Proxy;
}

void AGWM_LevelPlayerController::UnbindPlayerProxyDelegates()
{
	if (UGWM_MapPlayerProxyComponent* OldProxy = BoundFastTravelProxy.Get())
	{
		OldProxy->OnFastTravelResultNative.RemoveAll(this);
	}
	BoundFastTravelProxy.Reset();
}

void AGWM_LevelPlayerController::ToggleWorldMap()
{
	if (!IsLocalController()) return;

	if (!WorldMapWidget)
	{
		WorldMapWidget = CreateWidget<UGWM_LevelWorldMapWidget>(this);
		if (WorldMapWidget)
		{
			WorldMapWidget->AddToViewport(10);
			WorldMapWidget->SetVisibility(ESlateVisibility::Collapsed);
			const float ZoomSpd = ControlCenterWidget ? ControlCenterWidget->GetZoomSpeed() : 10.0f;
			const float PanSpd = ControlCenterWidget ? ControlCenterWidget->GetPanSpeed() : 10.0f;
			const bool bClamp = ControlCenterWidget ? ControlCenterWidget->GetBoundsClamping() : true;
			const float ClusterDist = ControlCenterWidget ? ControlCenterWidget->GetClusterThreshold() : 30.0f;
			const bool bSemantic = ControlCenterWidget ? ControlCenterWidget->GetSemanticZoom() : true;
			const float FadeSpd = ControlCenterWidget ? ControlCenterWidget->GetFogFadeSpeed() : 2.0f;
			const float LockedFog = ControlCenterWidget ? ControlCenterWidget->GetLockedFogAmount() : 0.90f;

			WorldMapWidget->SetZoomSpeed(ZoomSpd);
			WorldMapWidget->SetPanSpeed(PanSpd);
			WorldMapWidget->SetBoundsClamping(bClamp);
			WorldMapWidget->SetClusterDistanceThreshold(ClusterDist);
			WorldMapWidget->SetSemanticZoom(bSemantic);
			for (UGWM_MapTileWidget* TileWidget : WorldMapWidget->GetTileWidgets())
			{
				if (UGWM_LevelMapTileWidget* LevelTile = Cast<UGWM_LevelMapTileWidget>(TileWidget))
				{
					LevelTile->SetFadeSpeed(FadeSpd);
					LevelTile->SetLockedFog(LockedFog);
					LevelTile->RefreshFogState(true);
				}
			}
		}
	}
	if (!WorldMapWidget) return;

	BindPlayerProxyDelegates();

	const bool bIsVisible = (WorldMapWidget->GetVisibility() == ESlateVisibility::Visible || WorldMapWidget->GetVisibility() == ESlateVisibility::SelfHitTestInvisible);
	if (bIsVisible)
	{
		WorldMapWidget->SetVisibility(ESlateVisibility::Collapsed);
		FInputModeGameOnly InputMode;
		SetInputMode(InputMode);
		bShowMouseCursor = false;
	}
	else
	{
		if (ControlCenterWidget && (ControlCenterWidget->GetVisibility() == ESlateVisibility::Visible || ControlCenterWidget->GetVisibility() == ESlateVisibility::SelfHitTestInvisible))
		{
			ControlCenterWidget->ToggleControlCenter();
		}

		WorldMapWidget->SetVisibility(ESlateVisibility::Visible);
		FInputModeGameAndUI InputMode;
		InputMode.SetWidgetToFocus(WorldMapWidget->TakeWidget());
		InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		SetInputMode(InputMode);
		bShowMouseCursor = true;
	}

	UpdateHUDHotkeyTipVisibility();
}

void AGWM_LevelPlayerController::ToggleControlCenter()
{
	if (!IsLocalController()) return;

	if (!ControlCenterWidget)
	{
		ControlCenterWidget = CreateWidget<UGWM_LevelControlCenterWidget>(this);
		if (ControlCenterWidget)
		{
			ControlCenterWidget->AddToViewport(20);
			ControlCenterWidget->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
	if (!ControlCenterWidget) return;

	if (WorldMapWidget && (WorldMapWidget->GetVisibility() == ESlateVisibility::Visible || WorldMapWidget->GetVisibility() == ESlateVisibility::SelfHitTestInvisible))
	{
		WorldMapWidget->SetVisibility(ESlateVisibility::Collapsed);
	}

	ControlCenterWidget->ToggleControlCenter();
	UpdateHUDHotkeyTipVisibility();
}

void AGWM_LevelPlayerController::UpdateHUDHotkeyTipVisibility()
{
	if (!HUDWidget) return;

	const bool bIsWorldMapOpen = IsWorldMapOpen();
	const bool bIsControlCenterOpen = ControlCenterWidget && (ControlCenterWidget->GetVisibility() == ESlateVisibility::Visible || ControlCenterWidget->GetVisibility() == ESlateVisibility::SelfHitTestInvisible);
	const bool bOverlayOpen = bIsWorldMapOpen || bIsControlCenterOpen;

	if (HUDWidget->HotkeyTipBorder)
	{
		HUDWidget->HotkeyTipBorder->SetVisibility(bOverlayOpen ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
	}
	if (bOverlayOpen)
	{
		HUDWidget->HideInteractionPrompt();
		bLastPromptVisible = false;
		LastPromptActor.Reset();
		LastPromptText.Reset();
		if (HUDWidget->CenterReticleText) HUDWidget->CenterReticleText->SetVisibility(ESlateVisibility::Collapsed);
	}
	else
	{
		if (HUDWidget->CenterReticleText) HUDWidget->CenterReticleText->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		UpdateInteractionPrompt();
	}
}

bool AGWM_LevelPlayerController::IsWorldMapOpen() const
{
	return WorldMapWidget && (WorldMapWidget->GetVisibility() == ESlateVisibility::Visible || WorldMapWidget->GetVisibility() == ESlateVisibility::SelfHitTestInvisible);
}

void AGWM_LevelPlayerController::HandleFastTravelResult(bool bSuccess, FGameplayTag DestinationPOITag, FVector_NetQuantize DestinationLocation, FGuid DestinationStablePOIId)
{
	(void)DestinationPOITag;
	(void)DestinationStablePOIId;
	const FText ResultText = bSuccess
		? FText::Format(
			LOCTEXT("FastTravelSuccessFmt", "[快速传送成功] 已抵达 ({0}, {1}, {2}) — 按 [M] 返回场景观察，或 0.2s 内再次双击测试冷却拦截"),
			FText::AsNumber(FMath::RoundToInt(DestinationLocation.X)),
			FText::AsNumber(FMath::RoundToInt(DestinationLocation.Y)),
			FText::AsNumber(FMath::RoundToInt(DestinationLocation.Z)))
		: LOCTEXT("FastTravelBlockedMsg", "[快速传送被服务端拦截] 传送冷却中，或目标区域迷雾尚未解锁！");
	const FString FormattedMsg = ResultText.ToString();

	if (HUDWidget) HUDWidget->ShowActionToast(FormattedMsg);
	if (WorldMapWidget) WorldMapWidget->ShowMapToast(FormattedMsg, bSuccess);
	if (ControlCenterWidget) ControlCenterWidget->SetStatusText(ResultText);
}

void AGWM_LevelPlayerController::ToggleLanguage()
{
	if (!IsLocalController()) return;

	const FString CurrentCulture = FInternationalization::Get().GetCurrentCulture()->GetName();
	if (!bCultureToggled)
	{
		OriginalCultureName = CurrentCulture;
		bCultureToggled = true;
	}
	const FString NewCulture = CurrentCulture.StartsWith(TEXT("zh"), ESearchCase::IgnoreCase) ? TEXT("en") : TEXT("zh-Hans");
	FInternationalization::Get().SetCurrentCulture(NewCulture);

	if (ControlCenterWidget)
	{
		ControlCenterWidget->SetStatusText(FText::Format(
			LOCTEXT("LanguageToggledFmt", "Language toggled to: {0}"),
			FText::FromString(NewCulture)));
	}
}

AActor* AGWM_LevelPlayerController::TraceForInteractableActor() const
{
	APawn* ControlledPawn = GetPawn();
	if (!ControlledPawn) return nullptr;

	UWorld* World = GetWorld();
	if (!World) return nullptr;

	auto IsSupportedInteractable = [](AActor* Candidate) -> bool
	{
		if (!IsValid(Candidate)) return false;
		return Candidate->IsA<AGWM_LevelInteractPedestal>()
			|| Candidate->IsA<AGWM_LevelTeleportPillar>()
			|| Candidate->IsA<AGWM_LevelTargetDummy>();
	};

	FVector ViewLocation;
	FRotator ViewRotation;
	GetPlayerViewPoint(ViewLocation, ViewRotation);

	const FVector TraceStart = ViewLocation;
	const FVector TraceEnd = TraceStart + (ViewRotation.Vector() * 320.0f);

	FHitResult HitResult;
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(GWM_PlayerInteractTrace), false, ControlledPawn);
	FCollisionShape SphereShape = FCollisionShape::MakeSphere(45.0f);

	if (World->SweepSingleByChannel(HitResult, TraceStart, TraceEnd, FQuat::Identity, ECC_Visibility, SphereShape, QueryParams))
	{
		if (IsSupportedInteractable(HitResult.GetActor())) return HitResult.GetActor();
	}

	const FVector PawnLoc = ControlledPawn->GetActorLocation();
	const FVector PawnForwardDir = ControlledPawn->GetActorForwardVector().GetSafeNormal2D();
	const FVector PawnForwardEnd = PawnLoc + (PawnForwardDir * 240.0f);
	if (World->SweepSingleByChannel(HitResult, PawnLoc, PawnForwardEnd, FQuat::Identity, ECC_Visibility, SphereShape, QueryParams))
	{
		if (IsSupportedInteractable(HitResult.GetActor())) return HitResult.GetActor();
	}

	// 近身朝向兜底检测（保证玩家站在交互基座/传送柱/靶标正前方 260cm 内且朝向目标时稳定识别）
	AActor* BestActor = nullptr;
	float BestDistSq = 260.0f * 260.0f;
	const FVector AimDir = ViewRotation.Vector().GetSafeNormal2D().IsNearlyZero() ? PawnForwardDir : ViewRotation.Vector().GetSafeNormal2D();

	auto CheckCandidate = [&](AActor* Candidate)
	{
		if (!IsValid(Candidate)) return;
		const FVector ToTarget = Candidate->GetActorLocation() - PawnLoc;
		const float DistSq2D = FVector::DistSquared2D(PawnLoc, Candidate->GetActorLocation());
		if (DistSq2D > BestDistSq || FMath::Abs(ToTarget.Z) > 220.0f) return;
		const FVector Dir2D = FVector(ToTarget.X, ToTarget.Y, 0.0f).GetSafeNormal();
		if (Dir2D.IsNearlyZero() || FVector::DotProduct(AimDir, Dir2D) >= 0.35f || FVector::DotProduct(PawnForwardDir, Dir2D) >= 0.35f)
		{
			BestDistSq = DistSq2D;
			BestActor = Candidate;
		}
	};

	for (TActorIterator<AGWM_LevelInteractPedestal> It(World); It; ++It) CheckCandidate(*It);
	for (TActorIterator<AGWM_LevelTeleportPillar> It(World); It; ++It) CheckCandidate(*It);
	for (TActorIterator<AGWM_LevelTargetDummy> It(World); It; ++It) CheckCandidate(*It);

	return BestActor;
}

void AGWM_LevelPlayerController::UpdateInteractionPrompt()
{
	if (!HUDWidget) return;

	const bool bIsControlCenterOpen = ControlCenterWidget && (ControlCenterWidget->GetVisibility() == ESlateVisibility::Visible || ControlCenterWidget->GetVisibility() == ESlateVisibility::SelfHitTestInvisible);
	if (IsWorldMapOpen() || bIsControlCenterOpen)
	{
		if (bLastPromptVisible)
		{
			HUDWidget->HideInteractionPrompt();
			bLastPromptVisible = false;
			LastPromptActor.Reset();
			LastPromptText.Reset();
		}
		return;
	}

	AActor* HitActor = TraceForInteractableActor();
	FString NewPrompt;
	if (AGWM_LevelInteractPedestal* Pedestal = Cast<AGWM_LevelInteractPedestal>(HitActor))
	{
		NewPrompt = Pedestal->GetInteractionPrompt();
	}
	else if (AGWM_LevelTeleportPillar* Pillar = Cast<AGWM_LevelTeleportPillar>(HitActor))
	{
		NewPrompt = Pillar->GetInteractionPrompt();
	}
	else if (AGWM_LevelTargetDummy* Dummy = Cast<AGWM_LevelTargetDummy>(HitActor))
	{
		NewPrompt = Dummy->GetInteractionPrompt();
	}

	if (!NewPrompt.IsEmpty())
	{
		if (bLastPromptVisible && LastPromptActor.Get() == HitActor && LastPromptText == NewPrompt) return;

		LastPromptActor = HitActor;
		LastPromptText = NewPrompt;
		bLastPromptVisible = true;
		HUDWidget->ShowInteractionPrompt(NewPrompt);
		return;
	}

	if (bLastPromptVisible)
	{
		HUDWidget->HideInteractionPrompt();
		bLastPromptVisible = false;
		LastPromptActor.Reset();
		LastPromptText.Reset();
	}
}

void AGWM_LevelPlayerController::Interact()
{
	if (!IsLocalController()) return;

	AActor* HitActor = TraceForInteractableActor();
	if (!HitActor) return;

	if (!HasAuthority())
	{
		// OpenControlCenter 为纯本地 UI 动作，无需上行 Server_Interact 避免服务端无效执行
		if (AGWM_LevelInteractPedestal* Pedestal = Cast<AGWM_LevelInteractPedestal>(HitActor))
		{
			if (Pedestal->GetActionType() == EGWM_PedestalActionType::OpenControlCenter)
			{
				Pedestal->OnInteract(this);
				return;
			}
		}
		Server_Interact(HitActor);
		return;
	}

	if (AGWM_LevelInteractPedestal* Pedestal = Cast<AGWM_LevelInteractPedestal>(HitActor))
	{
		Pedestal->OnInteract(this);
		UpdateInteractionPrompt();
		return;
	}
	if (AGWM_LevelTeleportPillar* Pillar = Cast<AGWM_LevelTeleportPillar>(HitActor))
	{
		Pillar->OnInteract(this);
		UpdateInteractionPrompt();
		return;
	}
	if (AGWM_LevelTargetDummy* Dummy = Cast<AGWM_LevelTargetDummy>(HitActor))
	{
		Dummy->ToggleActive();
		UpdateInteractionPrompt();
		Client_NotifyStatusMessage(FText::Format(
			LOCTEXT("ToggledDummyFmt", "Toggled Target Dummy [{0}]: {1}"),
			FText::FromString(Dummy->CustomTitle),
			Dummy->bTargetActive ? LOCTEXT("DummyActiveState", "Active") : LOCTEXT("DummyInactiveState", "Inactive")).ToString());
		return;
	}
}

void AGWM_LevelPlayerController::Server_Interact_Implementation(AActor* TargetActor)
{
	if (!IsValid(TargetActor)) return;
	APawn* ControlledPawn = GetPawn();
	if (!IsValid(ControlledPawn)) return;

	if (FVector::DistSquared(ControlledPawn->GetActorLocation(), TargetActor->GetActorLocation()) > GWM_LevelPCConstants::MaxInteractDistanceSq) return;

	if (AGWM_LevelInteractPedestal* Pedestal = Cast<AGWM_LevelInteractPedestal>(TargetActor))
	{
		// OpenControlCenter 为纯客户端本地 UI 交互，服务端跳过
		if (Pedestal->GetActionType() == EGWM_PedestalActionType::OpenControlCenter) return;
		Pedestal->OnInteract(this);
		return;
	}
	if (AGWM_LevelTeleportPillar* Pillar = Cast<AGWM_LevelTeleportPillar>(TargetActor))
	{
		Pillar->OnInteract(this);
		return;
	}
	if (AGWM_LevelTargetDummy* Dummy = Cast<AGWM_LevelTargetDummy>(TargetActor))
	{
		Dummy->ToggleActive();
		Client_NotifyStatusMessage(FText::Format(
			LOCTEXT("ToggledDummyFmt", "Toggled Target Dummy [{0}]: {1}"),
			FText::FromString(Dummy->CustomTitle),
			Dummy->bTargetActive ? LOCTEXT("DummyActiveState", "Active") : LOCTEXT("DummyInactiveState", "Inactive")).ToString());
		return;
	}
}

bool AGWM_LevelPlayerController::Server_Interact_Validate(AActor* TargetActor)
{
	(void)TargetActor;
	return true;
}

void AGWM_LevelPlayerController::Client_NotifyStatusMessage_Implementation(const FString& Msg)
{
	EnsureHUDWidget();
	if (HUDWidget) HUDWidget->ShowActionToast(Msg);
	if (WorldMapWidget) WorldMapWidget->ShowMapToast(Msg, true);
	if (ControlCenterWidget) ControlCenterWidget->SetStatusText(FText::FromString(Msg));
}

void AGWM_LevelPlayerController::Client_ExecuteTrackingAction_Implementation(EGWM_PedestalActionType ActionType)
{
	UWorld* World = GetWorld();
	if (!World) return;

	UGWM_TrackingSubsystem* TrackingSub = World->GetSubsystem<UGWM_TrackingSubsystem>();
	if (!TrackingSub) return;

	UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>();

	switch (ActionType)
	{
	case EGWM_PedestalActionType::FSM_Unresolved:
	{
		FGWM_TrackableId UnresolvedTarget;
		UnresolvedTarget.StableId = FGuid::NewGuid();
		TrackingSub->SetPrimaryTarget(UnresolvedTarget);
		break;
	}

	case EGWM_PedestalActionType::FSM_Hidden:
	{
		const FGameplayTag SnowMountainTag = GWM_Tags::Map::Region::SnowMountain.GetTag();
		if (MapSub && MapSub->IsRegionUnlocked(SnowMountainTag))
		{
			TArray<FGameplayTag> Unlocked = MapSub->GetUnlockedRegionsSnapshot();
			Unlocked.Remove(SnowMountainTag);
			MapSub->ReplaceUnlockedRegions(Unlocked);
		}

		FGWM_TrackableId HiddenChestTarget;
		HiddenChestTarget.StableId = FGuid(0xC8E50001, 0, 0, 1);
		HiddenChestTarget.SemanticTag = GWM_Tags::Map::POI::Chest.GetTag();
		TrackingSub->SetPrimaryTarget(HiddenChestTarget);
		break;
	}

	case EGWM_PedestalActionType::FSM_Active45m:
	{
		FGWM_TrackableId ActiveBeaconTarget;
		ActiveBeaconTarget.StableId = FGuid(0xBEAC0045, 0, 0, 1);
		ActiveBeaconTarget.SemanticTag = GWM_Tags::Map::POI::QuestTracking.GetTag();
		TrackingSub->SetPrimaryTarget(ActiveBeaconTarget);
		break;
	}

	case EGWM_PedestalActionType::FSM_Far1500m:
	{
		FGWM_TrackableId FarCarrierTarget;
		FarCarrierTarget.StableId = FGuid(0xFA150000, 0, 0, 1);
		FarCarrierTarget.SemanticTag = GWM_Tags::Map::POI::QuestTracking.GetTag();
		TrackingSub->SetPrimaryTarget(FarCarrierTarget);
		break;
	}

	case EGWM_PedestalActionType::FSM_Complete:
	{
		TrackingSub->CompletePrimaryTarget();
		break;
	}

	default:
		break;
	}
}

void AGWM_LevelPlayerController::Server_ExecutePedestalAction_Implementation(AGWM_LevelInteractPedestal* Pedestal, EGWM_PedestalActionType InActionType)
{
#if !UE_BUILD_SHIPPING
	if (!IsValid(Pedestal)) return;
	APawn* ControlledPawn = GetPawn();
	if (!IsValid(ControlledPawn)) return;
	if (FVector::DistSquared(ControlledPawn->GetActorLocation(), Pedestal->GetActorLocation()) > GWM_LevelPCConstants::MaxInteractDistanceSq) return;

	// 严禁客户端远程篡改交互台既定动作类型，仅允许校验一致的动作执行
	if (Pedestal->GetActionType() != InActionType) return;
	if (InActionType == EGWM_PedestalActionType::OpenControlCenter) return;

	Pedestal->OnInteract(this);
#else
	(void)Pedestal;
	(void)InActionType;
#endif
}

bool AGWM_LevelPlayerController::Server_ExecutePedestalAction_Validate(AGWM_LevelInteractPedestal* Pedestal, EGWM_PedestalActionType InActionType)
{
	(void)Pedestal;
	return static_cast<uint8>(InActionType) <= static_cast<uint8>(EGWM_PedestalActionType::LoadSlot);
}

void AGWM_LevelPlayerController::ToggleCompassBar()
{
	if (!IsLocalController()) return;

	if (HUDWidget && HUDWidget->CompassOverlay)
	{
		const bool bVisible = (HUDWidget->CompassOverlay->GetVisibility() == ESlateVisibility::Visible || HUDWidget->CompassOverlay->GetVisibility() == ESlateVisibility::SelfHitTestInvisible);
		HUDWidget->CompassOverlay->SetVisibility(bVisible ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
		return;
	}
	if (!CompassBarWidget) return;
	const bool bVisible = (CompassBarWidget->GetVisibility() == ESlateVisibility::Visible || CompassBarWidget->GetVisibility() == ESlateVisibility::SelfHitTestInvisible);
	CompassBarWidget->SetVisibility(bVisible ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
}

// --- M2 / Requirement R1: 控制中心服务端权威 RPC 与代理查找 ---

UGWM_MapPlayerProxyComponent* AGWM_LevelPlayerController::GetPlayerProxyComponent() const
{
	if (APawn* P = GetPawn())
	{
		if (UGWM_MapPlayerProxyComponent* Proxy = P->FindComponentByClass<UGWM_MapPlayerProxyComponent>()) return Proxy;
	}
	if (PlayerState)
	{
		if (UGWM_MapPlayerProxyComponent* Proxy = PlayerState->FindComponentByClass<UGWM_MapPlayerProxyComponent>()) return Proxy;
	}
	return nullptr;
}

void AGWM_LevelPlayerController::Server_TeleportPlayerTo_Implementation(const FVector& TargetLocation, const FRotator& TargetRotation)
{
#if !UE_BUILD_SHIPPING
	if (TargetLocation.ContainsNaN() || TargetRotation.ContainsNaN()) return;
	if (TargetLocation.GetAbsMax() > GWM_LevelPCConstants::MaxAllowedTeleportCoord) return;

	APawn* ControlledPawn = GetPawn();
	if (!IsValid(ControlledPawn)) return;

	ControlledPawn->TeleportTo(TargetLocation, TargetRotation);
	SetControlRotation(TargetRotation);
	ClientSetRotation(TargetRotation);
	Client_NotifyStatusMessage(FText::Format(
		LOCTEXT("TeleportedToLocationFmt", "Teleported to Location ({0}, {1}, {2})"),
		FText::AsNumber(FMath::RoundToInt(TargetLocation.X)),
		FText::AsNumber(FMath::RoundToInt(TargetLocation.Y)),
		FText::AsNumber(FMath::RoundToInt(TargetLocation.Z))).ToString());
#else
	(void)TargetLocation;
	(void)TargetRotation;
#endif
}

bool AGWM_LevelPlayerController::Server_TeleportPlayerTo_Validate(const FVector& TargetLocation, const FRotator& TargetRotation)
{
	const bool bLocFinite = FMath::IsFinite(TargetLocation.X) && FMath::IsFinite(TargetLocation.Y) && FMath::IsFinite(TargetLocation.Z);
	const bool bRotFinite = FMath::IsFinite(TargetRotation.Pitch) && FMath::IsFinite(TargetRotation.Yaw) && FMath::IsFinite(TargetRotation.Roll);
	return bLocFinite && bRotFinite && TargetLocation.GetAbsMax() <= GWM_LevelPCConstants::MaxAllowedTeleportCoord;
}

void AGWM_LevelPlayerController::Server_UnlockRegion_Implementation(const FGameplayTag& RegionTag)
{
#if !UE_BUILD_SHIPPING
	if (!RegionTag.IsValid() || !RegionTag.MatchesTag(GWM_LevelTags::Map::Region::Root.GetTag())) return;
	UGWM_MapPlayerProxyComponent* Proxy = GetPlayerProxyComponent();
	if (!Proxy) return;

	const bool bUnlocked = Proxy->UnlockRegionForOwner(RegionTag);
	if (bUnlocked)
	{
		Client_NotifyStatusMessage(FText::Format(
			LOCTEXT("UnlockedRegionFmt", "Unlocked Region: {0}"),
			FText::FromString(RegionTag.ToString())).ToString());
	}
	else
	{
		Client_NotifyStatusMessage(FText::Format(
			LOCTEXT("RegionAlreadyUnlockedFmt", "Region already unlocked or invalid: {0}"),
			FText::FromString(RegionTag.ToString())).ToString());
	}
#else
	(void)RegionTag;
#endif
}

bool AGWM_LevelPlayerController::Server_UnlockRegion_Validate(const FGameplayTag& RegionTag)
{
	return RegionTag.IsValid() && RegionTag.MatchesTag(GWM_LevelTags::Map::Region::Root.GetTag());
}

void AGWM_LevelPlayerController::Server_ResetAllRegions_Implementation()
{
#if !UE_BUILD_SHIPPING
	UGWM_MapPlayerProxyComponent* Proxy = GetPlayerProxyComponent();
	if (!Proxy) return;

	Proxy->ReplaceUnlockedRegionsAuthority(TArray<FGameplayTag>(), true);
	Client_NotifyStatusMessage(LOCTEXT("ResetAllFogMsg", "Reset All Fog: Replaced UnlockedRegions with empty list.").ToString());
#endif
}

bool AGWM_LevelPlayerController::Server_ResetAllRegions_Validate()
{
	return true;
}

void AGWM_LevelPlayerController::Server_SetFastTravelCooldown_Implementation(float NewCooldown)
{
#if !UE_BUILD_SHIPPING
	if (!FMath::IsFinite(NewCooldown)) return;
	UGWM_MapPlayerProxyComponent* Proxy = GetPlayerProxyComponent();
	if (!Proxy) return;

	Proxy->FastTravelCooldownSeconds = FMath::Clamp(NewCooldown, 0.0f, GWM_LevelPCConstants::MaxFastTravelCooldownSeconds);
	Client_NotifyStatusMessage(FText::Format(
		LOCTEXT("FastTravelCooldownSetFmt", "Fast Travel Cooldown set to {0} s"),
		FText::FromString(FString::Printf(TEXT("%.1f"), Proxy->FastTravelCooldownSeconds))).ToString());
#else
	(void)NewCooldown;
#endif
}

bool AGWM_LevelPlayerController::Server_SetFastTravelCooldown_Validate(float NewCooldown)
{
	return FMath::IsFinite(NewCooldown) && NewCooldown >= 0.0f && NewCooldown <= GWM_LevelPCConstants::MaxFastTravelCooldownSeconds;
}

void AGWM_LevelPlayerController::Server_SetFastTravelSafetyOptions_Implementation(bool bEnableSweep, bool bHoldUntilGround)
{
#if !UE_BUILD_SHIPPING
	UGWM_MapPlayerProxyComponent* Proxy = GetPlayerProxyComponent();
	if (!Proxy) return;

	// 仅作用于当前调用玩家自身的 Proxy，绝不越权改写全服其他玩家或其他 PIE 世界
	Proxy->SetFastTravelSafetyOptions(bEnableSweep, bHoldUntilGround);
#else
	(void)bEnableSweep;
	(void)bHoldUntilGround;
#endif
}

bool AGWM_LevelPlayerController::Server_SetFastTravelSafetyOptions_Validate(bool bEnableSweep, bool bHoldUntilGround)
{
	(void)bEnableSweep;
	(void)bHoldUntilGround;
	return true;
}

void AGWM_LevelPlayerController::Client_RegisterDynamicBossQuest_Implementation()
{
	UWorld* World = GetWorld();
	if (!World) return;

	// 动态首领任务源由 AGWM_LevelTargetDummy 作为唯一所有者负责注册与清理，此处仅刷新视图
	if (UGWM_QuestTrackingSubsystem* QuestSub = World->GetSubsystem<UGWM_QuestTrackingSubsystem>())
	{
		QuestSub->ForceRefresh();
	}
}

void AGWM_LevelPlayerController::Server_Spawn50ClusterDummies_Implementation()
{
#if !UE_BUILD_SHIPPING
	UWorld* World = GetWorld();
	if (!World) return;

	const double Now = World->GetTimeSeconds();
	if ((Now - LastClusterSpawnServerTime) < GWM_LevelPCConstants::DebugSpawnCooldownSeconds) return;
	LastClusterSpawnServerTime = Now;

	// 回收旧批次聚类点，防止反复调用造成无限堆积
	TArray<AGWM_LevelPOIActor*> OldBatch;
	for (TActorIterator<AGWM_LevelPOIActor> It(World); It; ++It)
	{
		if (IsValid(*It) && It->ActorHasTag(GWM_LevelPCConstants::TagClusterDummyBatch))
		{
			OldBatch.Add(*It);
		}
	}
	for (AGWM_LevelPOIActor* OldPOI : OldBatch)
	{
		OldPOI->Destroy();
	}

	const FVector BaseLoc(6500.0f, 6500.0f, 0.0f);
	for (int32 i = 0; i < 50; ++i)
	{
		const float Angle = (float)i / 50.0f * 2.0f * PI;
		const float Radius = 100.0f + (float)(i % 10) * 60.0f;
		const FVector SpawnLoc = BaseLoc + FVector(FMath::Cos(Angle) * Radius, FMath::Sin(Angle) * Radius, 0.0f);

		const FTransform SpawnTransform(FRotator::ZeroRotator, SpawnLoc);
		AGWM_LevelPOIActor* POIActor = World->SpawnActorDeferred<AGWM_LevelPOIActor>(
			AGWM_LevelPOIActor::StaticClass(),
			SpawnTransform,
			nullptr,
			nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (POIActor)
		{
			POIActor->SetupPOI(
				GWM_Tags::Map::POI::Chest.GetTag(),
				FText::Format(LOCTEXT("ClusterDummyNameFmt", "Cluster Dummy #{0}"), FText::AsNumber(i + 1)),
				FGameplayTag(),
				1,
				false,
				true);
			POIActor->SetVisualMesh(nullptr, FVector(0.8f, 0.8f, 0.8f), FLinearColor(0.95f, 0.75f, 0.20f, 1.0f));
			POIActor->Tags.AddUnique(GWM_LevelPCConstants::TagArenaSpawned);
			POIActor->Tags.AddUnique(GWM_LevelPCConstants::TagClusterDummyBatch);
			POIActor->FinishSpawning(SpawnTransform);
		}
	}

	Client_NotifyStatusMessage(LOCTEXT("Spawned50ClusterDummiesMsg", "Spawned 50 Replicated Cluster Dummies in Zone 2 around (6500, 6500).").ToString());
#endif
}

bool AGWM_LevelPlayerController::Server_Spawn50ClusterDummies_Validate()
{
	return true;
}

void AGWM_LevelPlayerController::Server_TriggerDynamicNPCSpawn_Implementation()
{
#if !UE_BUILD_SHIPPING
	UWorld* World = GetWorld();
	if (!World) return;

	const double Now = World->GetTimeSeconds();
	if ((Now - LastDynamicBossSpawnServerTime) < GWM_LevelPCConstants::DebugSpawnCooldownSeconds) return;
	LastDynamicBossSpawnServerTime = Now;

	const FGameplayTag BossLateTag = GWM_LevelTags::Map::POI::BossLate.GetTag();
	TArray<AGWM_LevelTargetDummy*> ExistingBosses;
	for (TActorIterator<AGWM_LevelTargetDummy> It(World); It; ++It)
	{
		if (IsValid(*It) && It->TargetTag == BossLateTag)
		{
			ExistingBosses.Add(*It);
		}
	}
	for (AGWM_LevelTargetDummy* OldBoss : ExistingBosses)
	{
		OldBoss->Destroy();
	}

	const FVector SpawnLoc(-6500.0f, 9000.0f, 100.0f);
	const FTransform SpawnTransform(FRotator::ZeroRotator, SpawnLoc);
	AGWM_LevelTargetDummy* DynamicNPCActor = World->SpawnActorDeferred<AGWM_LevelTargetDummy>(
		AGWM_LevelTargetDummy::StaticClass(),
		SpawnTransform,
		nullptr,
		nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (DynamicNPCActor)
	{
		DynamicNPCActor->SetupDummy(
			BossLateTag,
			BossLateTag,
			LOCTEXT("LateSpawnBossTitle", "延迟刷出动态首领 (Late Spawn Boss)").ToString(),
			true,
			true,
			true,
			true,
			true,
			FVector(1.0f, 1.0f, 1.8f));
		DynamicNPCActor->Tags.AddUnique(BossLateTag.GetTagName());
		DynamicNPCActor->Tags.AddUnique(GWM_LevelPCConstants::TagArenaSpawned);
		DynamicNPCActor->bTargetActive = true;
		DynamicNPCActor->FinishSpawning(SpawnTransform);

		const FString SpawnedMsg = LOCTEXT("SpawnedDynamicNPCMsg", "Spawned Replicated Dynamic NPC Dummy at (-6500, 9000).").ToString();
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			if (AGWM_LevelPlayerController* LevelPC = Cast<AGWM_LevelPlayerController>(It->Get()))
			{
				LevelPC->Client_NotifyStatusMessage(SpawnedMsg);
			}
		}
	}
#endif
}

bool AGWM_LevelPlayerController::Server_TriggerDynamicNPCSpawn_Validate()
{
	return true;
}

void AGWM_LevelPlayerController::Server_SpawnTeammateBot_Implementation()
{
#if !UE_BUILD_SHIPPING
	UWorld* World = GetWorld();
	if (!World) return;

	const double Now = World->GetTimeSeconds();
	if ((Now - LastBotSpawnServerTime) < GWM_LevelPCConstants::DebugSpawnCooldownSeconds) return;
	LastBotSpawnServerTime = Now;

	// 回收先前由 QA RPC 生成的模拟队友，避免无限刷出造成性能与带宽泄漏
	TArray<AGWM_LevelRemoteBotPawn*> OldBots;
	for (TActorIterator<AGWM_LevelRemoteBotPawn> It(World); It; ++It)
	{
		if (IsValid(*It) && It->ActorHasTag(GWM_LevelPCConstants::TagRPCBotBatch))
		{
			OldBots.Add(*It);
		}
	}
	for (AGWM_LevelRemoteBotPawn* OldBot : OldBots)
	{
		OldBot->Destroy();
	}

	const FVector BotSpawnLoc(0.0f, -6000.0f, 120.0f);
	const FTransform SpawnTransform(FRotator::ZeroRotator, BotSpawnLoc);
	AGWM_LevelRemoteBotPawn* BotPawn = World->SpawnActorDeferred<AGWM_LevelRemoteBotPawn>(
		AGWM_LevelRemoteBotPawn::StaticClass(),
		SpawnTransform,
		nullptr,
		nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);

	if (BotPawn)
	{
		BotPawn->CenterLocation = BotSpawnLoc;
		BotPawn->Tags.AddUnique(GWM_LevelPCConstants::TagArenaSpawned);
		BotPawn->Tags.AddUnique(GWM_LevelPCConstants::TagRPCBotBatch);
		BotPawn->FinishSpawning(SpawnTransform);
		Client_NotifyStatusMessage(LOCTEXT("SpawnedTeammateBotMsg", "Spawned Replicated 60FPS Teammate Bot at (0, -6000).").ToString());
	}
#endif
}

bool AGWM_LevelPlayerController::Server_SpawnTeammateBot_Validate()
{
	return true;
}

#undef LOCTEXT_NAMESPACE
