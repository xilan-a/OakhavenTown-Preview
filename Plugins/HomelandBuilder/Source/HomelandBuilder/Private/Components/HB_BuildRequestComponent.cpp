// Copyright Epic Games, Inc. All Rights Reserved.

#include "Components/HB_BuildRequestComponent.h"

#include "Settings/HBF_FarmingSettings.h"
#include "Subsystems/HBF_FarmingSubsystem.h"
#include "Data/HBF_FarmingRegistry.h"
#include "Data/HBF_PlantAssetDefinition.h"
#include "Ports/IHB_InventoryAdapter.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/Pawn.h"
#include "HomelandBuilderLog.h"
#include "Components/HB_BuildReplicationComponent.h"
#include "Subsystems/HB_BridgeSubsystem.h"
#include "Subsystems/HB_BuildAuthorityService.h"
#include "Settings/HB_BuildModeSettings.h"
#include "Settings/HB_DeveloperSettings.h"
#include "Subsystems/HB_ParcelRegistry.h"
#include "Actors/HB_ParcelRuntimeActor.h"
#include "Actors/HB_PlacedActorBase.h"
#include "Subsystems/HB_SnapRegistry.h"
#include "Actors/HB_PickupActor.h"
#include "Types/HB_Tags.h"
#include "EngineUtils.h"
#include "Actors/HBF_AdvanceDayConsole.h"
#include "Actors/HBF_PlantActor.h"
#include "Actors/HBF_SoilActor.h"
#include "Brushes/SlateColorBrush.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Styling/CoreStyle.h"
#include "TimerManager.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	FString DescribeGuid_Req(const FGuid& Guid)
	{
		return Guid.IsValid() ? Guid.ToString(EGuidFormats::DigitsWithHyphensInBraces) : TEXT("<invalid>");
	}

	bool MakeLockedBuildResult(const UHB_BuildAuthorityService* Authority, FBuildResult& OutResult)
	{
		if (!Authority || !Authority->IsExternalBuildEditLocked()) return false;
		OutResult.bSuccess = false;
		OutResult.ValidationResult = EBuildValidationResult::Invalid;
		OutResult.Message = Authority->GetExternalBuildEditLockReasonText();
		return true;
	}

	bool IsValidWireTransform(const FBuildTransform& Transform)
	{
		if (Transform.Location.ContainsNaN() ||
			!FMath::IsFinite(Transform.Location.X) ||
			!FMath::IsFinite(Transform.Location.Y) ||
			!FMath::IsFinite(Transform.Location.Z))
		{
			return false;
		}
		if (FMath::Abs(Transform.Location.X) > HB_WireLimits::MaxValidCoordinateExtent ||
			FMath::Abs(Transform.Location.Y) > HB_WireLimits::MaxValidCoordinateExtent ||
			FMath::Abs(Transform.Location.Z) > HB_WireLimits::MaxValidCoordinateExtent)
		{
			return false;
		}
		if (Transform.Rotation.ContainsNaN() ||
			!FMath::IsFinite(Transform.Rotation.Pitch) ||
			!FMath::IsFinite(Transform.Rotation.Yaw) ||
			!FMath::IsFinite(Transform.Rotation.Roll))
		{
			return false;
		}
		if (Transform.Scale3D.ContainsNaN() ||
			!FMath::IsFinite(Transform.Scale3D.X) ||
			!FMath::IsFinite(Transform.Scale3D.Y) ||
			!FMath::IsFinite(Transform.Scale3D.Z))
		{
			return false;
		}
		const auto IsScaleInRange = [](double Component) -> bool
		{
			return Component >= HB_WireLimits::MinValidScaleComponent
				&& Component <= HB_WireLimits::MaxValidScaleComponent;
		};
		return IsScaleInRange(Transform.Scale3D.X)
			&& IsScaleInRange(Transform.Scale3D.Y)
			&& IsScaleInRange(Transform.Scale3D.Z);
	}

	bool IsValidWireCascadeRecord(const FPlacedObjectRecord& Record)
	{
		if (Record.RuntimeState.Num() > HB_WireLimits::MaxRuntimeStateBytes) return false;
		if (!IsValidWireTransform(Record.Transform)) return false;
		return true;
	}

	bool IsAdvanceDayAuthorized(const UWorld* World, const APlayerController* OwningPC, const AActor* OwnerActor)
	{
		if (!World || !IsValid(OwnerActor) || !OwnerActor->HasAuthority()) return false;
		const ENetMode NetMode = World->GetNetMode();
		if (NetMode == NM_Client) return false;
		if (NetMode == NM_Standalone) return true;

		if (!IsValid(OwningPC)) return false;
		if (NetMode == NM_ListenServer && OwningPC->IsLocalController()) return true;

		static const FName AdminTag(TEXT("HB_Admin"));
		if (OwningPC->Tags.Contains(AdminTag)) return true;
		if (const APlayerState* PS = OwningPC->PlayerState)
		{
			if (PS->Tags.Contains(AdminTag)) return true;
		}
		return false;
	}
}

UHB_BuildRequestComponent::UHB_BuildRequestComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

UHB_BuildRequestComponent* UHB_BuildRequestComponent::GetOrCreate(APlayerController* OwningPlayerController, bool bAddIfMissing)
{
	if (!OwningPlayerController) return nullptr;

	UHB_BuildRequestComponent* Component = OwningPlayerController->FindComponentByClass<UHB_BuildRequestComponent>();
	if (Component || !bAddIfMissing) return Component;

	if (!OwningPlayerController->HasAuthority())
	{
		UE_LOG(LogHomelandBuilder, Warning,
			TEXT("UHB_BuildRequestComponent::GetOrCreate: PlayerController '%s' lacks UHB_BuildRequestComponent on client. Clients cannot dynamically create RPC sub-objects. Ensure CreateDefaultSubobject is called in the PlayerController constructor."),
			*OwningPlayerController->GetName());
		return nullptr;
	}

	Component = NewObject<UHB_BuildRequestComponent>(OwningPlayerController, UHB_BuildRequestComponent::StaticClass(), TEXT("HB_BuildRequestComponent"));
	if (!Component) return nullptr;

	Component->RegisterComponent();
	return Component;
}

APlayerController* UHB_BuildRequestComponent::GetOwningPlayerController() const
{
	return Cast<APlayerController>(GetOwner());
}

void UHB_BuildRequestComponent::BeginPlay()
{
	Super::BeginPlay();

	if (!GetOwningPlayerController())
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("UHB_BuildRequestComponent must be attached to an APlayerController; current owner is '%s'."),
			GetOwner() ? *GetOwner()->GetName() : TEXT("<none>"));
	}
}

void UHB_BuildRequestComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	HideFarmingFeedbackWidget();
	Super::EndPlay(EndPlayReason);
}

void UHB_BuildRequestComponent::SendFarmingFeedback(const FText& Title, const FText& Body, bool bIsError)
{
	APlayerController* OwningPC = GetOwningPlayerController();
	if (!OwningPC) return;

	if (OwningPC->IsLocalController())
	{
		ShowFarmingFeedbackWidget(Title, Body, bIsError);
	}
	else
	{
		Client_ReceiveFarmingFeedback(Title, Body, bIsError);
	}
}

void UHB_BuildRequestComponent::Client_ReceiveFarmingFeedback_Implementation(const FText& Title, const FText& Body, bool bIsError)
{
	ShowFarmingFeedbackWidget(Title, Body, bIsError);
}

void UHB_BuildRequestComponent::ShowFarmingFeedbackWidget(const FText& Title, const FText& Body, bool bIsError)
{
	if (IsRunningDedicatedServer()) return;

	APlayerController* OwningPC = GetOwningPlayerController();
	if (!OwningPC || !OwningPC->IsLocalController()) return;

	ULocalPlayer* LocalPlayer = OwningPC->GetLocalPlayer();
	UGameViewportClient* ViewportClient = LocalPlayer ? LocalPlayer->ViewportClient : (GEngine ? GEngine->GameViewport : nullptr);
	if (!ViewportClient) return;

	HideFarmingFeedbackWidget();

	static const FSlateColorBrush SolidBrush(FLinearColor::White);
	const FLinearColor BackgroundTint = bIsError
		? FLinearColor(0.16f, 0.04f, 0.04f, 0.92f)
		: FLinearColor(0.05f, 0.08f, 0.07f, 0.90f);
	const FLinearColor AccentColor = bIsError
		? FLinearColor(1.0f, 0.36f, 0.32f, 1.0f)
		: FLinearColor(0.46f, 0.92f, 0.56f, 1.0f);

	TSharedRef<SWidget> FeedbackCard =
		SNew(SOverlay)
		.Visibility(EVisibility::HitTestInvisible)
		+ SOverlay::Slot()
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Top)
		.Padding(FMargin(0.f, 76.f, 0.f, 0.f))
		[
			SNew(SBorder)
			.BorderImage(&SolidBrush)
			.BorderBackgroundColor(AccentColor)
			.Padding(FMargin(2.f))
			[
				SNew(SBorder)
				.BorderImage(&SolidBrush)
				.BorderBackgroundColor(BackgroundTint)
				.Padding(FMargin(18.f, 12.f))
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(FMargin(0.f, 0.f, 0.f, 6.f))
					[
						SNew(STextBlock)
						.Text(Title)
						.ColorAndOpacity(AccentColor)
						.Font(FCoreStyle::GetDefaultFontStyle("Bold", 15))
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(STextBlock)
						.Text(Body)
						.ColorAndOpacity(FLinearColor(0.94f, 0.96f, 0.95f, 1.0f))
						.Font(FCoreStyle::GetDefaultFontStyle("Regular", 12))
						.WrapTextAt(560.f)
					]
				]
			]
		];

	ActiveFeedbackWidget = FeedbackCard;
	BoundFeedbackViewportClient = ViewportClient;
	ViewportClient->AddViewportWidgetContent(FeedbackCard, 120);

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(
			FeedbackHideTimerHandle,
			this,
			&UHB_BuildRequestComponent::HideFarmingFeedbackWidget,
			bIsError ? 4.5f : 5.5f,
			false);
	}
}

void UHB_BuildRequestComponent::HideFarmingFeedbackWidget()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(FeedbackHideTimerHandle);
	}

	if (ActiveFeedbackWidget.IsValid())
	{
		if (UGameViewportClient* ViewportClient = BoundFeedbackViewportClient.Get())
		{
			ViewportClient->RemoveViewportWidgetContent(ActiveFeedbackWidget.ToSharedRef());
		}
		ActiveFeedbackWidget.Reset();
	}
	BoundFeedbackViewportClient.Reset();
}

int32 UHB_BuildRequestComponent::GetInFlightCommandCount() const
{
	return InFlightCommandCount;
}

void UHB_BuildRequestComponent::TrackOutgoing(const FPlacedObjectId& ObjectId)
{
	(void)ObjectId;
	++InFlightCommandCount;

	const FHB_FeatureConfig& ActiveConfig = UHB_DeveloperSettings::GetActiveConfig(this);
	if (!ActiveConfig.NetworkAndSecurity.bEnableClientInFlightCap) return;

	const UHB_BuildModeSettings* Settings = GetDefault<UHB_BuildModeSettings>();
	const int32 BaseCap = Settings ? Settings->MaxInFlightCommands : 32;
	const int32 Cap = ActiveConfig.NetworkAndSecurity.MaxInFlightCommandsOverride > 0
		? ActiveConfig.NetworkAndSecurity.MaxInFlightCommandsOverride
		: BaseCap;
	if (Cap > 0 && InFlightCommandCount > Cap)
	{
		UE_LOG(LogHomelandBuilder, Warning,
			TEXT("UHB_BuildRequestComponent: InFlightCommandCount=%d exceeds soft cap %d on %s."),
			InFlightCommandCount, Cap, *GetNameSafe(GetOwner()));
	}
}

void UHB_BuildRequestComponent::TrackIncoming(const FPlacedObjectId& ObjectId)
{
	(void)ObjectId;
	if (InFlightCommandCount > 0) --InFlightCommandCount;
}

bool UHB_BuildRequestComponent::ConsumeServerRequestBudget(const TCHAR* RequestKind)
{
	const FHB_FeatureConfig& ActiveConfig = UHB_DeveloperSettings::GetActiveConfig(this);
	if (!ActiveConfig.NetworkAndSecurity.bEnableServerRateLimiting) return true;

	const UHB_BuildModeSettings* Settings = GetDefault<UHB_BuildModeSettings>();
	const int32 BaseMaxPerSecond = Settings ? Settings->MaxServerRequestsPerSecond : 0;
	if (BaseMaxPerSecond <= 0) return true;

	const int32 MaxPerSecond = FMath::Max(1, FMath::RoundToInt(static_cast<float>(BaseMaxPerSecond) * FMath::Max(0.1f, ActiveConfig.NetworkAndSecurity.GlobalServerRateLimitScale)));

	const UWorld* World = GetWorld();
	if (!World) return true;

	const double Now = World->GetTimeSeconds();
	if (Now < ServerRateWindowStartSeconds || Now - ServerRateWindowStartSeconds >= 1.0)
	{
		ServerRateWindowStartSeconds = Now;
		ServerRequestsInWindow = 0;
	}

	if (ServerRequestsInWindow >= MaxPerSecond)
	{
		UE_LOG(LogHomelandBuilder, Warning,
			TEXT("Authority: throttled %s request from %s (%d/%d in the current second)."),
			RequestKind, *GetNameSafe(GetOwner()), ServerRequestsInWindow, MaxPerSecond);
		return false;
	}

	++ServerRequestsInWindow;
	return true;
}

void UHB_BuildRequestComponent::SubmitPlacement(const FBuildAuthorityPlacementRequest& Request)
{
	APlayerController* OwningPC = GetOwningPlayerController();
	if (!OwningPC)
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("SubmitPlacement called without an owning PlayerController."));
		return;
	}

	if (!OwningPC->IsLocalController())
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("SubmitPlacement called on a non-local PlayerController '%s'; ignoring."), *OwningPC->GetName());
		return;
	}

	TrackOutgoing(Request.ObjectId);
	UE_LOG(LogHomelandBuilder, Verbose,
		TEXT("Client submit Place: parcel=%s object=%s asset=%s revision=%d."),
		*DescribeGuid_Req(Request.ParcelId.Value),
		*DescribeGuid_Req(Request.ObjectId.Value),
		*Request.AssetId.ToString(),
		Request.ClientRevision);

	if (OwningPC->HasAuthority())
	{
		if (!Server_RequestPlaceObject_Validate(Request))
		{
			FBuildResult InvalidReq;
			InvalidReq.bSuccess = false;
			InvalidReq.ValidationResult = EBuildValidationResult::Invalid;
			InvalidReq.Message = NSLOCTEXT("HB_BuildRequestComponent", "InvalidPlacementRequest", "Invalid placement request payload.");
			Client_NotifyPlacementResult(Request.ObjectId, InvalidReq, Request.ClientRevision);
			return;
		}
		Server_RequestPlaceObject_Implementation(Request);
	}
	else
	{
		Server_RequestPlaceObject(Request);
	}
}

void UHB_BuildRequestComponent::SubmitRemoval(const FBuildAuthorityRemovalRequest& Request)
{
	APlayerController* OwningPC = GetOwningPlayerController();
	if (!OwningPC || !OwningPC->IsLocalController()) return;

	TrackOutgoing(Request.ObjectId);
	if (OwningPC->HasAuthority())
	{
		if (!Server_RequestRemoveObject_Validate(Request))
		{
			FBuildResult InvalidReq;
			InvalidReq.bSuccess = false;
			InvalidReq.ValidationResult = EBuildValidationResult::Invalid;
			InvalidReq.Message = NSLOCTEXT("HB_BuildRequestComponent", "InvalidRemovalRequest", "Invalid removal request payload.");
			Client_NotifyPlacementResult(Request.ObjectId, InvalidReq, Request.ClientRevision);
			return;
		}
		Server_RequestRemoveObject_Implementation(Request);
	}
	else
	{
		Server_RequestRemoveObject(Request);
	}
}

void UHB_BuildRequestComponent::SubmitVariantChange(const FBuildAuthorityVariantRequest& Request)
{
	APlayerController* OwningPC = GetOwningPlayerController();
	if (!OwningPC || !OwningPC->IsLocalController()) return;

	TrackOutgoing(Request.ObjectId);
	if (OwningPC->HasAuthority())
	{
		if (!Server_RequestChangeVariant_Validate(Request))
		{
			FBuildResult InvalidReq;
			InvalidReq.bSuccess = false;
			InvalidReq.ValidationResult = EBuildValidationResult::Invalid;
			InvalidReq.Message = NSLOCTEXT("HB_BuildRequestComponent", "InvalidVariantRequest", "Invalid variant change request payload.");
			Client_NotifyPlacementResult(Request.ObjectId, InvalidReq, Request.ClientRevision);
			return;
		}
		Server_RequestChangeVariant_Implementation(Request);
	}
	else
	{
		Server_RequestChangeVariant(Request);
	}
}

void UHB_BuildRequestComponent::SubmitMove(const FBuildAuthorityMoveRequest& Request)
{
	APlayerController* OwningPC = GetOwningPlayerController();
	if (!OwningPC || !OwningPC->IsLocalController()) return;

	TrackOutgoing(Request.ObjectId);
	if (OwningPC->HasAuthority())
	{
		if (!Server_RequestMoveObject_Validate(Request))
		{
			FBuildResult InvalidReq;
			InvalidReq.bSuccess = false;
			InvalidReq.ValidationResult = EBuildValidationResult::Invalid;
			InvalidReq.Message = NSLOCTEXT("HB_BuildRequestComponent", "InvalidMoveRequest", "Invalid move request payload.");
			Client_NotifyPlacementResult(Request.ObjectId, InvalidReq, Request.ClientRevision);
			return;
		}
		Server_RequestMoveObject_Implementation(Request);
	}
	else
	{
		Server_RequestMoveObject(Request);
	}
}

bool UHB_BuildRequestComponent::Server_RequestPlaceObject_Validate(const FBuildAuthorityPlacementRequest& Request)
{
	if (!Request.ParcelId.IsValid() || !Request.ObjectId.IsValid() || !Request.AssetId.IsValid()) return false;
	if (!IsValidWireTransform(Request.RequestedTransform)) return false;
	if (Request.CascadeChildren.Num() > HB_WireLimits::MaxCascadeChildren) return false;
	for (const FPlacedObjectRecord& Child : Request.CascadeChildren)
	{
		if (!IsValidWireCascadeRecord(Child)) return false;
	}
	return true;
}

void UHB_BuildRequestComponent::Server_RequestPlaceObject_Implementation(const FBuildAuthorityPlacementRequest& Request)
{
	if (!ConsumeServerRequestBudget(TEXT("Place")))
	{
		FBuildResult Throttled;
		Throttled.bSuccess = false;
		Throttled.ValidationResult = EBuildValidationResult::Invalid;
		Throttled.Message = NSLOCTEXT("HB_BuildRequestComponent", "Throttled", "Too many build requests; please slow down.");
		Client_NotifyPlacementResult(Request.ObjectId, Throttled, Request.ClientRevision);
		return;
	}

	UHB_BuildAuthorityService* Authority = UHB_BuildAuthorityService::Get(this);
	APlayerController* OwningPC = GetOwningPlayerController();

	if (!Authority)
	{
		FBuildResult NoService;
		NoService.bSuccess = false;
		NoService.ValidationResult = EBuildValidationResult::Invalid;
		NoService.Message = NSLOCTEXT("HB_BuildRequestComponent", "NoAuthorityService", "Authority service unavailable on server.");
		Client_NotifyPlacementResult(Request.ObjectId, NoService, Request.ClientRevision);
		return;
	}

	FBuildResult LockedResult;
	if (MakeLockedBuildResult(Authority, LockedResult))
	{
		Client_NotifyPlacementResult(Request.ObjectId, LockedResult, Request.ClientRevision);
		return;
	}

	int32 ServerRevision = 0;
	const FBuildResult Result = Authority->TryApplyPlacement(Request, OwningPC, ServerRevision);
	Client_NotifyPlacementResult(Request.ObjectId, Result, ServerRevision);
}

bool UHB_BuildRequestComponent::Server_RequestRemoveObject_Validate(const FBuildAuthorityRemovalRequest& Request)
{
	if (!Request.ParcelId.IsValid() || !Request.ObjectId.IsValid()) return false;
	if (!IsValidWireTransform(Request.PreviousTransform)) return false;
	return true;
}

void UHB_BuildRequestComponent::Server_RequestRemoveObject_Implementation(const FBuildAuthorityRemovalRequest& Request)
{
	if (!ConsumeServerRequestBudget(TEXT("Remove")))
	{
		FBuildResult Throttled;
		Throttled.bSuccess = false;
		Throttled.ValidationResult = EBuildValidationResult::Invalid;
		Throttled.Message = NSLOCTEXT("HB_BuildRequestComponent", "Throttled", "Too many build requests; please slow down.");
		Client_NotifyPlacementResult(Request.ObjectId, Throttled, Request.ClientRevision);
		return;
	}

	UHB_BuildAuthorityService* Authority = UHB_BuildAuthorityService::Get(this);
	APlayerController* OwningPC = GetOwningPlayerController();

	if (!Authority)
	{
		FBuildResult NoService;
		NoService.bSuccess = false;
		NoService.ValidationResult = EBuildValidationResult::Invalid;
		NoService.Message = NSLOCTEXT("HB_BuildRequestComponent", "NoAuthorityService", "Authority service unavailable on server.");
		Client_NotifyPlacementResult(Request.ObjectId, NoService, Request.ClientRevision);
		return;
	}

	FBuildResult LockedResult;
	if (MakeLockedBuildResult(Authority, LockedResult))
	{
		Client_NotifyPlacementResult(Request.ObjectId, LockedResult, Request.ClientRevision);
		return;
	}

	int32 ServerRevision = 0;
	const FBuildResult Result = Authority->TryApplyRemoval(Request, OwningPC, ServerRevision);
	Client_NotifyPlacementResult(Request.ObjectId, Result, ServerRevision);
}

void UHB_BuildRequestComponent::SubmitRuntimeStateUpdate(const FParcelId& ParcelId, const FPlacedObjectId& ObjectId, const TArray<uint8>& InRuntimeState)
{
	APlayerController* OwningPC = GetOwningPlayerController();
	if (!OwningPC || !OwningPC->IsLocalController()) return;

	UE_LOG(LogHomelandBuilder, Verbose,
		TEXT("Client submit RuntimeStateUpdate: parcel=%s object=%s bytes=%d."),
		*DescribeGuid_Req(ParcelId.Value),
		*DescribeGuid_Req(ObjectId.Value),
		InRuntimeState.Num());

	if (OwningPC->HasAuthority())
	{
		if (!Server_RequestRuntimeStateUpdate_Validate(ParcelId, ObjectId, InRuntimeState)) return;
		Server_RequestRuntimeStateUpdate_Implementation(ParcelId, ObjectId, InRuntimeState);
	}
	else
	{
		Server_RequestRuntimeStateUpdate(ParcelId, ObjectId, InRuntimeState);
	}
}

void UHB_BuildRequestComponent::SubmitPlantInteraction(
	const FPlacedObjectId& ObjectId)
{
	APlayerController* OwningPC = GetOwningPlayerController();
	if (!ObjectId.IsValid() || !OwningPC || !OwningPC->IsLocalController()) return;

	if (OwningPC->HasAuthority())
	{
		if (!Server_RequestPlantInteraction_Validate(ObjectId)) return;
		Server_RequestPlantInteraction_Implementation(ObjectId);
	}
	else
	{
		Server_RequestPlantInteraction(ObjectId);
	}
}

bool UHB_BuildRequestComponent::Server_RequestPlantInteraction_Validate(const FPlacedObjectId& ObjectId)
{
	return ObjectId.IsValid();
}

void UHB_BuildRequestComponent::Server_RequestPlantInteraction_Implementation(
	const FPlacedObjectId& ObjectId)
{
	const FHB_FeatureConfig& ActiveConfig = UHB_DeveloperSettings::GetActiveConfig(this);
	if (!ActiveConfig.Farming.bEnableFarmingSystem) return;

	if (!ConsumeServerRequestBudget(TEXT("PlantInteraction"))
		|| !ObjectId.IsValid())
	{
		return;
	}

	APlayerController* OwningPC = GetOwningPlayerController();
	APawn* ServerPawn = OwningPC ? OwningPC->GetPawn() : nullptr;
	UWorld* World = GetWorld();
	UHBF_FarmingSubsystem* FarmSubsystem =
		World ? World->GetSubsystem<UHBF_FarmingSubsystem>() : nullptr;
	UHB_BuildAuthorityService* Authority =
		World ? World->GetSubsystem<UHB_BuildAuthorityService>() : nullptr;
	if (!OwningPC || !ServerPawn || !FarmSubsystem || !Authority
		|| !Authority->HasAuthority())
	{
		return;
	}
	if (Authority->IsExternalBuildEditLocked()) return;

	FHBF_PlantInstanceData PlantData;
	if (!FarmSubsystem->GetPlantData(ObjectId, PlantData)
		|| !PlantData.OwningParcel.IsValid()
		|| !PlantData.OwningObjectId.IsValid()
		|| PlantData.OwningObjectId.Value != ObjectId.Value
		|| !Authority->CanPlayerModifyParcel(PlantData.OwningParcel, OwningPC))
	{
		return;
	}

	UHB_ParcelRegistry* ParcelRegistry = World->GetSubsystem<UHB_ParcelRegistry>();
	AParcelRuntimeActor* ParcelActor = ParcelRegistry
		? ParcelRegistry->FindParcel(PlantData.OwningParcel)
		: nullptr;
	UHB_BuildReplicationComponent* ReplicationComponent = ParcelActor
		? ParcelActor->GetBuildReplicationComponent()
		: nullptr;
	FPlacedObjectRecord Record;
	if (!ReplicationComponent
		|| !ReplicationComponent->FindRecord(ObjectId, Record)
		|| Record.ParcelId.Value != PlantData.OwningParcel.Value
		|| Record.AssetId != PlantData.AssetId)
	{
		return;
	}

	const UHBF_FarmingSettings* FarmingSettings =
		GetDefault<UHBF_FarmingSettings>();
	const float BaseMaxDistance = FarmingSettings
		? FMath::Max(0.0f, FarmingSettings->PlantInteractionMaxDistance)
		: 500.0f;
	const float MaxDistance = BaseMaxDistance * FMath::Max(0.1f, ActiveConfig.Farming.GlobalPlantInteractionDistanceScale);
	if (MaxDistance > 0.0f
		&& FVector::DistSquared(ServerPawn->GetActorLocation(), Record.Transform.Location)
			> FMath::Square(MaxDistance))
	{
		UE_LOG(LogHomelandBuilder, Warning,
			TEXT("Authority: rejected out-of-range plant interaction from %s for %s."),
			*GetNameSafe(OwningPC),
			*DescribeGuid_Req(ObjectId.Value));
		return;
	}

	if (FarmSubsystem->IsPlantDead(ObjectId))
	{
		if (FarmSubsystem->TryClearDeadPlant(ObjectId, OwningPC))
		{
			SendFarmingFeedback(
				FText::FromString(TEXT("已拔除枯死作物")),
				FText::FromString(TEXT("该耕地槽位已清理完毕，可重新播种。")),
				false);
		}
	}
	else if (FarmSubsystem->IsPlantReadyToHarvest(ObjectId))
	{
		if (!FarmSubsystem->TryHarvestPlant(ObjectId, OwningPC, ServerPawn))
		{
			SendFarmingFeedback(
				FText::FromString(TEXT("无法收获作物")),
				FText::FromString(TEXT("背包空间不足或容器无法接收收获物，请清理背包后重试。")),
				true);
		}
	}
	else
	{
		FText InspectTitle;
		FText InspectBody;
		if (UHBF_FarmingSubsystem::BuildPlantInspectFeedback(World, ObjectId, InspectTitle, InspectBody))
		{
			SendFarmingFeedback(InspectTitle, InspectBody, false);
		}
	}
}

void UHB_BuildRequestComponent::SubmitSoilInteraction(const FGuid& SoilId, const FGameplayTag& HeldItemTag)
{
	APlayerController* OwningPC = GetOwningPlayerController();
	if (!SoilId.IsValid() || !OwningPC || !OwningPC->IsLocalController()) return;

	if (OwningPC->HasAuthority())
	{
		if (!Server_RequestSoilInteraction_Validate(SoilId, HeldItemTag)) return;
		Server_RequestSoilInteraction_Implementation(SoilId, HeldItemTag);
	}
	else
	{
		Server_RequestSoilInteraction(SoilId, HeldItemTag);
	}
}

void UHB_BuildRequestComponent::SubmitTillGround(const FVector& WorldLocation)
{
	APlayerController* OwningPC = GetOwningPlayerController();
	if (!OwningPC || !OwningPC->IsLocalController()) return;
	if (WorldLocation.ContainsNaN() ||
		!FMath::IsFinite(WorldLocation.X) ||
		!FMath::IsFinite(WorldLocation.Y) ||
		!FMath::IsFinite(WorldLocation.Z))
	{
		return;
	}

	const FVector_NetQuantize QuantizedLocation(WorldLocation);
	if (OwningPC->HasAuthority())
	{
		if (!Server_RequestTillGround_Validate(QuantizedLocation)) return;
		Server_RequestTillGround_Implementation(QuantizedLocation);
	}
	else
	{
		Server_RequestTillGround(QuantizedLocation);
	}
}

void UHB_BuildRequestComponent::SubmitAdvanceDay(int32 Days)
{
	if (Days <= 0) return;
	APlayerController* OwningPC = GetOwningPlayerController();
	if (!OwningPC || !OwningPC->IsLocalController()) return;

	const int32 BoundedDays = FMath::Clamp(Days, HB_WireLimits::MinAdvanceDays, HB_WireLimits::MaxAdvanceDays);
	if (OwningPC->HasAuthority())
	{
		if (!Server_RequestAdvanceDay_Validate(BoundedDays)) return;
		Server_RequestAdvanceDay_Implementation(BoundedDays);
	}
	else
	{
		Server_RequestAdvanceDay(BoundedDays);
	}
}

bool UHB_BuildRequestComponent::Server_RequestAdvanceDay_Validate(int32 Days)
{
	return Days >= HB_WireLimits::MinAdvanceDays && Days <= HB_WireLimits::MaxAdvanceDays;
}

void UHB_BuildRequestComponent::Server_RequestAdvanceDay_Implementation(int32 Days)
{
	(void)Days;

	const FHB_FeatureConfig& ActiveConfig = UHB_DeveloperSettings::GetActiveConfig(this);
	if (!ActiveConfig.Farming.bEnableFarmingSystem) return;

	if (!ConsumeServerRequestBudget(TEXT("AdvanceDay"))) return;

	UWorld* World = GetWorld();
	if (!World) return;

	APlayerController* OwningPC = GetOwningPlayerController();
	if (!IsAdvanceDayAuthorized(World, OwningPC, GetOwner()))
	{
		UE_LOG(LogHomelandBuilder, Warning,
			TEXT("Server_RequestAdvanceDay rejected: caller '%s' lacks host/admin permission."),
			*GetNameSafe(GetOwner()));
		SendFarmingFeedback(
			NSLOCTEXT("HB_BuildRequestComponent", "AdvanceDayDeniedTitle", "无法推进天数"),
			NSLOCTEXT("HB_BuildRequestComponent", "AdvanceDayDeniedBody", "仅房主或管理员可执行时间推进操作。"),
			true);
		return;
	}

	if (const UHB_BuildAuthorityService* Authority = UHB_BuildAuthorityService::Get(this))
	{
		if (Authority->IsExternalBuildEditLocked())
		{
			UE_LOG(LogHomelandBuilder, Warning,
				TEXT("Server_RequestAdvanceDay rejected: build/edit operations are externally locked."));
			const FText LockReason = Authority->GetExternalBuildEditLockReasonText();
			SendFarmingFeedback(
				NSLOCTEXT("HB_BuildRequestComponent", "AdvanceDayLockedTitle", "无法推进天数"),
				LockReason.IsEmpty()
					? NSLOCTEXT("HB_BuildRequestComponent", "AdvanceDayLockedBody", "当前处于外部编辑锁定状态，无法推进时间。")
					: LockReason,
				true);
			return;
		}
	}

	constexpr double AdvanceDayCooldownSeconds = 1.0;
	const double NowSeconds = World->GetTimeSeconds();
	if (bHasAdvancedDay && NowSeconds >= LastAdvanceDayServerTimeSeconds && (NowSeconds - LastAdvanceDayServerTimeSeconds) < AdvanceDayCooldownSeconds)
	{
		UE_LOG(LogHomelandBuilder, Warning,
			TEXT("Server_RequestAdvanceDay rejected: cooldown active (%.2fs remaining) for %s."),
			AdvanceDayCooldownSeconds - (NowSeconds - LastAdvanceDayServerTimeSeconds),
			*GetNameSafe(GetOwner()));
		SendFarmingFeedback(
			NSLOCTEXT("HB_BuildRequestComponent", "AdvanceDayCooldownTitle", "推进天数冷却中"),
			NSLOCTEXT("HB_BuildRequestComponent", "AdvanceDayCooldownBody", "操作过于频繁，请稍候再试。"),
			true);
		return;
	}

	APawn* OwningPawn = nullptr;
	if (OwningPC)
	{
		OwningPawn = OwningPC->GetPawn();
	}
	else if (APawn* PawnOwner = Cast<APawn>(GetOwner()))
	{
		OwningPawn = PawnOwner;
	}

	AHBF_AdvanceDayConsole* MatchedConsole = nullptr;
	constexpr double MaxDistanceSq = 500.0 * 500.0;
	double BestDistSq = MaxDistanceSq;

	for (TActorIterator<AHBF_AdvanceDayConsole> It(World); It; ++It)
	{
		AHBF_AdvanceDayConsole* Console = *It;
		if (!IsValid(Console) || !IsValid(OwningPawn)) continue;

		const double DistSq = FVector::DistSquared(Console->GetActorLocation(), OwningPawn->GetActorLocation());
		if (DistSq <= BestDistSq)
		{
			BestDistSq = DistSq;
			MatchedConsole = Console;
		}
	}

	if (!MatchedConsole)
	{
		UE_LOG(LogHomelandBuilder, Warning,
			TEXT("Server_RequestAdvanceDay rejected: player is not within range of an AHBF_AdvanceDayConsole."));
		SendFarmingFeedback(
			NSLOCTEXT("HB_BuildRequestComponent", "AdvanceDayRangeTitle", "推进天数失败"),
			NSLOCTEXT("HB_BuildRequestComponent", "AdvanceDayRangeBody", "距离时间推进控制台过远（需靠近至 5 米内操作）。"),
			true);
		return;
	}

	// Never trust client Days argument; use the server-authoritative value from the matched console.
	const int32 AuthoritativeDays = MatchedConsole->GetDaysToAdvancePerInteract();

	if (UHBF_FarmingSubsystem* FarmSub = World->GetSubsystem<UHBF_FarmingSubsystem>())
	{
		bHasAdvancedDay = true;
		LastAdvanceDayServerTimeSeconds = NowSeconds;

		FarmSub->AdvanceDay(AuthoritativeDays);
		const int32 NewDayIndex = FarmSub->GetLastProcessedTimeVersion().DayIndex;
		SendFarmingFeedback(
			FText::Format(NSLOCTEXT("HB_BuildRequestComponent", "AdvanceDayOkTitle", "时间推进 +{0} 天"), FText::AsNumber(AuthoritativeDays)),
			FText::Format(NSLOCTEXT("HB_BuildRequestComponent", "AdvanceDayOkBody", "当前农场第 {0} 天\n已结算作物生长、室外水分消耗、肥料剩余天数与自然野生生成。"), FText::AsNumber(NewDayIndex)),
			false);
	}
}

bool UHB_BuildRequestComponent::Server_RequestSoilInteraction_Validate(const FGuid& SoilId, const FGameplayTag& HeldItemTag)
{
	(void)HeldItemTag;
	return SoilId.IsValid();
}

void UHB_BuildRequestComponent::Server_RequestSoilInteraction_Implementation(
	const FGuid& SoilId,
	const FGameplayTag& HeldItemTag)
{
	const FHB_FeatureConfig& ActiveConfig = UHB_DeveloperSettings::GetActiveConfig(this);
	if (!ActiveConfig.Farming.bEnableFarmingSystem) return;

	if (!ConsumeServerRequestBudget(TEXT("SoilInteraction"))) return;

	APlayerController* OwningPC = GetOwningPlayerController();
	APawn* ServerPawn = OwningPC ? OwningPC->GetPawn() : nullptr;
	if (!IsValid(OwningPC) || !IsValid(ServerPawn)) return;

	UWorld* World = GetWorld();
	UHBF_FarmingSubsystem* FarmSubsystem = World ? World->GetSubsystem<UHBF_FarmingSubsystem>() : nullptr;
	UHB_BuildAuthorityService* Authority = UHB_BuildAuthorityService::Get(this);
	if (!World || !FarmSubsystem || !Authority) return;
	if (Authority->IsExternalBuildEditLocked()) return;

	FHBF_SoilData SoilData;
	if (!FarmSubsystem->GetSoilData(SoilId, SoilData)) return;

	if (SoilData.OwningParcel.IsValid() && !Authority->CanPlayerModifyParcel(SoilData.OwningParcel, OwningPC)) return;

	// 服务端距离防作弊校验
	FVector SoilLocation = FVector::ZeroVector;
	bool bFoundSoilLocation = false;
	UHB_SnapRegistry* SnapRegistry = World->GetSubsystem<UHB_SnapRegistry>();
	if (SnapRegistry)
	{
		FTransform SoilTransform;
		if (SnapRegistry->TryGetProviderTransform(SoilId, SoilTransform))
		{
			SoilLocation = SoilTransform.GetLocation();
			bFoundSoilLocation = true;
		}
	}
	if (!bFoundSoilLocation && SoilData.OwningParcel.IsValid() && SoilData.OwningObjectId.IsValid())
	{
		UHB_ParcelRegistry* ParcelRegistry = World->GetSubsystem<UHB_ParcelRegistry>();
		AParcelRuntimeActor* ParcelActor = ParcelRegistry ? ParcelRegistry->FindParcel(SoilData.OwningParcel) : nullptr;
		UHB_BuildReplicationComponent* ReplicationComponent = ParcelActor ? ParcelActor->GetBuildReplicationComponent() : nullptr;
		FPlacedObjectRecord Record;
		if (ReplicationComponent && ReplicationComponent->FindRecord(SoilData.OwningObjectId, Record))
		{
			SoilLocation = Record.Transform.Location;
			bFoundSoilLocation = true;
		}
	}

	const UHBF_FarmingSettings* FarmingSettings = GetDefault<UHBF_FarmingSettings>();
	const double BaseMaxDistance = FarmingSettings ? FMath::Max(0.0, static_cast<double>(FarmingSettings->PlantInteractionMaxDistance)) : 500.0;
	const double MaxDistance = BaseMaxDistance * FMath::Max(0.1, static_cast<double>(ActiveConfig.Farming.GlobalPlantInteractionDistanceScale));
	if (MaxDistance > 0.0
		&& (!bFoundSoilLocation || FVector::DistSquared(ServerPawn->GetActorLocation(), SoilLocation) > FMath::Square(MaxDistance)))
	{
		UE_LOG(LogHomelandBuilder, Warning,
			TEXT("Authority: rejected out-of-range soil interaction from %s for %s."),
			*GetNameSafe(OwningPC),
			*DescribeGuid_Req(SoilId));
		return;
	}

	// Resolve server-authoritative held item via registered InteractionAdapter; fall back to client HeldItemTag ONLY when no interaction adapter is bound (headless tests).
	FGameplayTag AuthoritativeHeldItemTag = HeldItemTag;
	if (TSharedPtr<IHB_InteractionAdapter> RegisteredInteractionAdapter = FHB_BridgeRegistry::GetRegisteredInteractionAdapter(this))
	{
		AuthoritativeHeldItemTag = RegisteredInteractionAdapter->GetPlayerHeldItemTag(OwningPC);
	}
	else if (TSharedPtr<IHB_InventoryAdapter> RegisteredInvAdapter = FHB_BridgeRegistry::GetRegisteredInventoryAdapter(this))
	{
		const FGameplayTag ServerHeld = RegisteredInvAdapter->GetPlayerHeldItemTag(OwningPC);
		if (ServerHeld.IsValid()) AuthoritativeHeldItemTag = ServerHeld;
	}

	FPlacedObjectId TargetPlantId;
	UHBF_PlantAssetDefinition* PlantDef = nullptr;
	FHB_SnapSocketHandle FreeSocketHandle;
	FTransform PlantingTransform;
	FGameplayTag FertilizerTypeTag;
	int32 FertilizerDuration = 0;
	FText DisplayText;

	const EHBF_SoilInteractionAction Action = UHBF_FarmingSubsystem::DetermineSoilInteraction(
		World, SoilId, AuthoritativeHeldItemTag, OwningPC,
		TargetPlantId, PlantDef, FreeSocketHandle, PlantingTransform,
		FertilizerTypeTag, FertilizerDuration, DisplayText);

	switch (Action)
	{
	case EHBF_SoilInteractionAction::ClearDead:
		if (FarmSubsystem->TryClearDeadPlant(TargetPlantId, OwningPC))
		{
			SendFarmingFeedback(
				NSLOCTEXT("HB_BuildRequestComponent", "DeadPlantClearedTitle", "已拔除枯死作物"),
				NSLOCTEXT("HB_BuildRequestComponent", "DeadPlantClearedBody", "该耕地槽位已清理完毕，可重新播种。"),
				false);
		}
		break;

	case EHBF_SoilInteractionAction::Harvest:
		if (!FarmSubsystem->TryHarvestPlant(TargetPlantId, OwningPC, ServerPawn))
		{
			SendFarmingFeedback(
				NSLOCTEXT("HB_BuildRequestComponent", "CannotHarvestTitle", "无法收获作物"),
				NSLOCTEXT("HB_BuildRequestComponent", "CannotHarvestBody", "背包空间不足或容器无法接收收获物，请清理背包后重试。"),
				true);
		}
		break;

	case EHBF_SoilInteractionAction::Plant:
		if (PlantDef)
		{
			if (!SoilData.OwningParcel.IsValid())
			{
				SendFarmingFeedback(
					NSLOCTEXT("HB_BuildRequestComponent", "SampleSoilTitle", "展示样本土壤"),
					NSLOCTEXT("HB_BuildRequestComponent", "SampleSoilBody", "此地块为展区外展示样本（未绑定建造地皮），无法在此种植。\n请前往展区内耕地进行种植测试。"),
					true);
				break;
			}

			TSharedPtr<IHB_InventoryAdapter> InvAdapter = FHB_BridgeRegistry::GetInventoryAdapter(this);
			if (!InvAdapter.IsValid() || !InvAdapter->HasItem(OwningPC, AuthoritativeHeldItemTag, 1))
			{
				SendFarmingFeedback(
					NSLOCTEXT("HB_BuildRequestComponent", "CannotPlantTitle", "无法播种"),
					NSLOCTEXT("HB_BuildRequestComponent", "MissingSeedBody", "背包中缺少该作物种子。"),
					true);
				break;
			}

			if (!InvAdapter->ConsumeItem(OwningPC, AuthoritativeHeldItemTag, 1))
			{
				SendFarmingFeedback(
					NSLOCTEXT("HB_BuildRequestComponent", "CannotPlantTitle", "无法播种"),
					NSLOCTEXT("HB_BuildRequestComponent", "ConsumeSeedFailedBody", "扣除作物种子失败，无法播种。"),
					true);
				break;
			}

			FBuildAuthorityPlacementRequest Request;
			Request.ParcelId = SoilData.OwningParcel;
			Request.ObjectId = FPlacedObjectId(FGuid::NewGuid());
			Request.AssetId = PlantDef->GetPrimaryAssetId();
			Request.RequestedTransform.Location = PlantingTransform.GetLocation();
			Request.RequestedTransform.Rotation = PlantingTransform.Rotator();
			Request.RequestedTransform.Scale3D = FVector::OneVector;
			Request.VariantBits = 0;
			Request.ClientRevision = 0;
			Request.AttachedSocketHandle = FreeSocketHandle;

			int32 OutServerRevision = 0;
			const FBuildResult Result = Authority->TryApplySystemPlacement(Request, OutServerRevision);
			if (!Result.bSuccess)
			{
				InvAdapter->GrantItem(OwningPC, AuthoritativeHeldItemTag, 1);
				SendFarmingFeedback(
					NSLOCTEXT("HB_BuildRequestComponent", "PlantFailedTitle", "播种失败"),
					Result.Message.IsEmpty()
						? NSLOCTEXT("HB_BuildRequestComponent", "PlantFailedBody", "当前位置无法种植该作物，请确认建造地皮权限或槽位未被占用。")
						: Result.Message,
					true);
			}
			else
			{
				FarmSubsystem->NotifyFarmingActionExecuted(
					OwningPC,
					EHBF_SoilInteractionAction::Plant,
					SoilId,
					Request.ObjectId,
					AuthoritativeHeldItemTag);
			}
		}
		break;

	case EHBF_SoilInteractionAction::Fertilize:
		{
			TSharedPtr<IHB_InventoryAdapter> InvAdapter = FHB_BridgeRegistry::GetInventoryAdapter(this);
			if (!InvAdapter.IsValid() || !InvAdapter->HasItem(OwningPC, AuthoritativeHeldItemTag, 1))
			{
				SendFarmingFeedback(
					NSLOCTEXT("HB_BuildRequestComponent", "CannotFertilizeTitle", "无法施肥"),
					NSLOCTEXT("HB_BuildRequestComponent", "MissingFertilizerBody", "背包中缺少该肥料。"),
					true);
				break;
			}

			if (!InvAdapter->ConsumeItem(OwningPC, AuthoritativeHeldItemTag, 1))
			{
				SendFarmingFeedback(
					NSLOCTEXT("HB_BuildRequestComponent", "CannotFertilizeTitle", "无法施肥"),
					NSLOCTEXT("HB_BuildRequestComponent", "ConsumeFertilizerFailedBody", "扣除肥料失败，无法施肥。"),
					true);
				break;
			}

			if (FarmSubsystem->ApplyFertilizerToSoil(SoilId, FertilizerTypeTag, FertilizerDuration, OwningPC))
			{
				SendFarmingFeedback(
					NSLOCTEXT("HB_BuildRequestComponent", "FertilizeSuccessTitle", "施肥成功"),
					FText::Format(NSLOCTEXT("HB_BuildRequestComponent", "FertilizeSuccessBody", "已为耕地施加肥料，可持续 {0} 天。"), FText::AsNumber(FertilizerDuration)),
					false);
			}
			else
			{
				InvAdapter->GrantItem(OwningPC, AuthoritativeHeldItemTag, 1);
				SendFarmingFeedback(
					NSLOCTEXT("HB_BuildRequestComponent", "CannotFertilizeTitle", "无法施肥"),
					NSLOCTEXT("HB_BuildRequestComponent", "FertilizeInvalidSoilBody", "当前地块不支持施肥或土壤状态无效。"),
					true);
			}
		}
		break;

	case EHBF_SoilInteractionAction::Water:
		if (!SoilData.bIsWatered)
		{
			const FGameplayTag RequiredWateringCanTag = SoilData.WateringCanTag.IsValid()
				? SoilData.WateringCanTag
				: (FarmingSettings ? FarmingSettings->WateringCanTag : FGameplayTag::EmptyTag);
			if (RequiredWateringCanTag.IsValid())
			{
				TSharedPtr<IHB_InventoryAdapter> InvAdapter = FHB_BridgeRegistry::GetInventoryAdapter(this);
				if (!InvAdapter.IsValid() || !InvAdapter->HasItem(OwningPC, RequiredWateringCanTag, 1))
				{
					UE_LOG(LogHomelandBuilder, Warning,
						TEXT("Authority: rejected soil watering from %s — missing required watering can '%s'."),
						*GetNameSafe(OwningPC), *RequiredWateringCanTag.ToString());
					SendFarmingFeedback(
						NSLOCTEXT("HB_BuildRequestComponent", "CannotWaterTitle", "无法浇水"),
						NSLOCTEXT("HB_BuildRequestComponent", "MissingWateringCanBody", "需要持有对应的浇水工具才能为该耕地浇水。"),
						true);
					break;
				}
			}

			SoilData.bIsWatered = true;
			FarmSubsystem->SetSoilData(SoilId, SoilData);
			FarmSubsystem->SyncSoilVisualStateToWorld(SoilId);

			if (SoilData.OwningParcel.IsValid() && SoilData.OwningObjectId.IsValid())
			{
				Authority->TryApplyObjectVariantBits(
					SoilData.OwningParcel,
					SoilData.OwningObjectId,
					SoilData.WateredVariantBits,
					OwningPC,
					/*bGameplayDriven=*/true);
			}

			FarmSubsystem->NotifyFarmingActionExecuted(
				OwningPC,
				EHBF_SoilInteractionAction::Water,
				SoilId,
				SoilData.OwningObjectId,
				AuthoritativeHeldItemTag);
		}
		break;

	default:
		if (!AuthoritativeHeldItemTag.IsValid())
		{
			FText SoilTitle;
			FText SoilBody;
			if (UHBF_FarmingSubsystem::BuildSoilInspectFeedback(World, SoilId, SoilTitle, SoilBody))
			{
				SendFarmingFeedback(SoilTitle, SoilBody, false);
			}
		}
		break;
	}
}

bool UHB_BuildRequestComponent::Server_RequestTillGround_Validate(FVector_NetQuantize WorldLocation)
{
	return !WorldLocation.ContainsNaN() &&
		FMath::IsFinite(WorldLocation.X) &&
		FMath::IsFinite(WorldLocation.Y) &&
		FMath::IsFinite(WorldLocation.Z);
}

void UHB_BuildRequestComponent::Server_RequestTillGround_Implementation(FVector_NetQuantize WorldLocation)
{
	const FHB_FeatureConfig& ActiveConfig = UHB_DeveloperSettings::GetActiveConfig(this);
	if (!ActiveConfig.Farming.bEnableFarmingSystem) return;

	if (!ConsumeServerRequestBudget(TEXT("TillGround"))) return;

	APlayerController* OwningPC = GetOwningPlayerController();
	APawn* ServerPawn = OwningPC ? OwningPC->GetPawn() : nullptr;
	if (!IsValid(OwningPC) || !IsValid(ServerPawn)) return;

	constexpr double MaxTillDistance = 500.0;
	if (FVector::DistSquared(ServerPawn->GetActorLocation(), WorldLocation) > FMath::Square(MaxTillDistance))
	{
		UE_LOG(LogHomelandBuilder, Warning,
			TEXT("Authority: rejected out-of-range till ground request from %s."),
			*GetNameSafe(OwningPC));
		SendFarmingFeedback(
			NSLOCTEXT("HB_BuildRequestComponent", "TillTooFarTitle", "无法开垦"),
			NSLOCTEXT("HB_BuildRequestComponent", "TillTooFarBody", "目标位置距离过远，请走近后再开垦土地。"),
			true);
		return;
	}

	UWorld* World = GetWorld();
	UHBF_FarmingSubsystem* FarmSubsystem = World ? World->GetSubsystem<UHBF_FarmingSubsystem>() : nullptr;
	if (!FarmSubsystem) return;

	FGameplayTag AuthoritativeHeldItemTag;
	if (TSharedPtr<IHB_InteractionAdapter> RegisteredInteractionAdapter = FHB_BridgeRegistry::GetRegisteredInteractionAdapter(this))
	{
		AuthoritativeHeldItemTag = RegisteredInteractionAdapter->GetPlayerHeldItemTag(OwningPC);
	}
	else if (TSharedPtr<IHB_InventoryAdapter> RegisteredInvAdapter = FHB_BridgeRegistry::GetRegisteredInventoryAdapter(this))
	{
		AuthoritativeHeldItemTag = RegisteredInvAdapter->GetPlayerHeldItemTag(OwningPC);
	}

	FText FailureReason;
	if (FarmSubsystem->TryTillGroundAtLocation(OwningPC, WorldLocation, AuthoritativeHeldItemTag, FailureReason))
	{
		SendFarmingFeedback(
			NSLOCTEXT("HB_BuildRequestComponent", "TillSuccessTitle", "开垦成功"),
			NSLOCTEXT("HB_BuildRequestComponent", "TillSuccessBody", "已开垦出一块可种植耕地。"),
			false);
	}
	else
	{
		SendFarmingFeedback(
			NSLOCTEXT("HB_BuildRequestComponent", "TillFailedTitle", "无法开垦"),
			FailureReason.IsEmpty()
				? NSLOCTEXT("HB_BuildRequestComponent", "TillFailedBody", "当前位置无法开垦土地。")
				: FailureReason,
			true);
	}
}

bool UHB_BuildRequestComponent::Server_RequestRuntimeStateUpdate_Validate(const FParcelId& ParcelId, const FPlacedObjectId& ObjectId, const TArray<uint8>& InRuntimeState)
{
	if (!ParcelId.IsValid() || !ObjectId.IsValid()) return false;
	if (InRuntimeState.Num() > HB_WireLimits::MaxRuntimeStateBytes) return false;
	return true;
}

void UHB_BuildRequestComponent::Server_RequestRuntimeStateUpdate_Implementation(const FParcelId& ParcelId, const FPlacedObjectId& ObjectId, const TArray<uint8>& InRuntimeState)
{
	if (!ConsumeServerRequestBudget(TEXT("RuntimeState"))) return;

	if (UWorld* World = GetWorld())
	{
		if (UHBF_FarmingSubsystem* FarmSub = World->GetSubsystem<UHBF_FarmingSubsystem>())
		{
			FHBF_SoilData DummySoil;
			FHBF_PlantInstanceData DummyPlant;
			if (FarmSub->GetSoilData(ObjectId.Value, DummySoil) || FarmSub->GetPlantData(ObjectId, DummyPlant))
			{
				UE_LOG(LogHomelandBuilder, Warning,
					TEXT("Server_RequestRuntimeStateUpdate rejected: object=%s is an authoritative farming entity."),
					*DescribeGuid_Req(ObjectId.Value));
				return;
			}
		}
	}

	UHB_BuildAuthorityService* Authority = UHB_BuildAuthorityService::Get(this);
	APlayerController* OwningPC = GetOwningPlayerController();

	if (!Authority)
	{
		UE_LOG(LogHomelandBuilder, Warning,
			TEXT("Server_RequestRuntimeStateUpdate: authority service unavailable."));
		return;
	}
	if (Authority->IsExternalBuildEditLocked())
	{
		UE_LOG(LogHomelandBuilder, Warning,
			TEXT("Server_RequestRuntimeStateUpdate rejected: build/edit operations are externally locked."));
		return;
	}

	const FBuildResult Result = Authority->TryApplyRuntimeStateUpdate(ParcelId, ObjectId, InRuntimeState, OwningPC);
	if (!Result.bSuccess)
	{
		UE_LOG(LogHomelandBuilder, Warning,
			TEXT("Server_RequestRuntimeStateUpdate rejected: parcel=%s object=%s validation=%d."),
			*DescribeGuid_Req(ParcelId.Value),
			*DescribeGuid_Req(ObjectId.Value),
			static_cast<int32>(Result.ValidationResult));
	}
}

bool UHB_BuildRequestComponent::Server_RequestChangeVariant_Validate(const FBuildAuthorityVariantRequest& Request)
{
	if (!Request.ParcelId.IsValid() || !Request.ObjectId.IsValid() || !Request.AssetId.IsValid()) return false;
	if (!IsValidWireTransform(Request.ObjectTransform)) return false;
	return true;
}

void UHB_BuildRequestComponent::Server_RequestChangeVariant_Implementation(const FBuildAuthorityVariantRequest& Request)
{
	if (!ConsumeServerRequestBudget(TEXT("ChangeVariant")))
	{
		FBuildResult Throttled;
		Throttled.bSuccess = false;
		Throttled.ValidationResult = EBuildValidationResult::Invalid;
		Throttled.Message = NSLOCTEXT("HB_BuildRequestComponent", "Throttled", "Too many build requests; please slow down.");
		Client_NotifyPlacementResult(Request.ObjectId, Throttled, Request.ClientRevision);
		return;
	}

	UHB_BuildAuthorityService* Authority = UHB_BuildAuthorityService::Get(this);
	APlayerController* OwningPC = GetOwningPlayerController();

	if (!Authority)
	{
		FBuildResult NoService;
		NoService.bSuccess = false;
		NoService.ValidationResult = EBuildValidationResult::Invalid;
		NoService.Message = NSLOCTEXT("HB_BuildRequestComponent", "NoAuthorityService", "Authority service unavailable on server.");
		Client_NotifyPlacementResult(Request.ObjectId, NoService, Request.ClientRevision);
		return;
	}

	FBuildResult LockedResult;
	if (MakeLockedBuildResult(Authority, LockedResult))
	{
		Client_NotifyPlacementResult(Request.ObjectId, LockedResult, Request.ClientRevision);
		return;
	}

	int32 ServerRevision = 0;
	const FBuildResult Result = Authority->TryApplyVariantChange(Request, OwningPC, ServerRevision);
	Client_NotifyPlacementResult(Request.ObjectId, Result, ServerRevision);
}

bool UHB_BuildRequestComponent::Server_RequestMoveObject_Validate(const FBuildAuthorityMoveRequest& Request)
{
	if (!Request.ParcelId.IsValid() || !Request.ObjectId.IsValid()) return false;
	if (!IsValidWireTransform(Request.PreviousTransform)) return false;
	if (!IsValidWireTransform(Request.NewTransform)) return false;
	if (Request.CascadeMovedChildren.Num() > HB_WireLimits::MaxCascadeChildren) return false;
	for (const FPlacedObjectRecord& Child : Request.CascadeMovedChildren)
	{
		if (!IsValidWireCascadeRecord(Child)) return false;
	}
	return true;
}

void UHB_BuildRequestComponent::Server_RequestMoveObject_Implementation(const FBuildAuthorityMoveRequest& Request)
{
	if (!ConsumeServerRequestBudget(TEXT("Move")))
	{
		FBuildResult Throttled;
		Throttled.bSuccess = false;
		Throttled.ValidationResult = EBuildValidationResult::Invalid;
		Throttled.Message = NSLOCTEXT("HB_BuildRequestComponent", "Throttled", "Too many build requests; please slow down.");
		Client_NotifyPlacementResult(Request.ObjectId, Throttled, Request.ClientRevision);
		return;
	}

	UHB_BuildAuthorityService* Authority = UHB_BuildAuthorityService::Get(this);
	APlayerController* OwningPC = GetOwningPlayerController();

	if (!Authority)
	{
		FBuildResult NoService;
		NoService.bSuccess = false;
		NoService.ValidationResult = EBuildValidationResult::Invalid;
		NoService.Message = NSLOCTEXT("HB_BuildRequestComponent", "NoAuthorityService", "Authority service unavailable on server.");
		Client_NotifyPlacementResult(Request.ObjectId, NoService, Request.ClientRevision);
		return;
	}

	FBuildResult LockedResult;
	if (MakeLockedBuildResult(Authority, LockedResult))
	{
		Client_NotifyPlacementResult(Request.ObjectId, LockedResult, Request.ClientRevision);
		return;
	}

	int32 ServerRevision = 0;
	const FBuildResult Result = Authority->TryApplyMove(Request, OwningPC, ServerRevision);
	Client_NotifyPlacementResult(Request.ObjectId, Result, ServerRevision);
}

void UHB_BuildRequestComponent::Client_NotifyPlacementResult_Implementation(const FPlacedObjectId& ObjectId, const FBuildResult& Result, int32 ServerRevision)
{
	TrackIncoming(ObjectId);
	UE_LOG(LogHomelandBuilder, Verbose,
		TEXT("Client received placement result: object=%s success=%d validation=%d serverRevision=%d."),
		*DescribeGuid_Req(ObjectId.Value),
		Result.bSuccess ? 1 : 0,
		static_cast<int32>(Result.ValidationResult),
		ServerRevision);

	OnPlacementResult.Broadcast(ObjectId, Result, ServerRevision);
}

void UHB_BuildRequestComponent::SubmitPickup(AHB_PickupActor* PickupActor)
{
	if (!IsValid(PickupActor)) return;
	APlayerController* OwningPC = GetOwningPlayerController();
	if (!OwningPC || !OwningPC->IsLocalController()) return;

	if (OwningPC->HasAuthority())
	{
		if (!Server_RequestPickup_Validate(PickupActor)) return;
		Server_RequestPickup_Implementation(PickupActor);
	}
	else
	{
		Server_RequestPickup(PickupActor);
	}
}

bool UHB_BuildRequestComponent::Server_RequestPickup_Validate(AHB_PickupActor* PickupActor)
{
	(void)PickupActor;
	// Null/destroyed PickupActor can occur legitimately if another player picked it up mid-flight; handle gracefully in _Implementation without disconnecting client.
	return true;
}

void UHB_BuildRequestComponent::Server_RequestPickup_Implementation(AHB_PickupActor* PickupActor)
{
	if (!ConsumeServerRequestBudget(TEXT("Pickup")) || !IsValid(PickupActor)) return;
	APlayerController* OwningPC = GetOwningPlayerController();
	if (!IsValid(OwningPC)) return;

	PickupActor->ServerExecutePickup(OwningPC);
}
