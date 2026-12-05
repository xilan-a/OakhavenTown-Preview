// Copyright Epic Games, Inc. All Rights Reserved.

#include "Framework/HB_DemoPlayerController.h"
#include "UI/HB_DemoControlCenterWidget.h"
#include "Framework/HB_DemoStatefulAdapter.h"
#include "Components/HB_BuildRequestComponent.h"
#include "Components/HB_BuildReplicationComponent.h"
#include "Components/HBT_TemplateRequestComponent.h"
#include "Subsystems/HB_BridgeSubsystem.h"
#include "Subsystems/HB_BuildAssetRegistry.h"
#include "Subsystems/HB_BuildAuthorityService.h"
#include "Subsystems/HB_BuildModeSubsystem.h"
#include "Subsystems/HB_ParcelRegistry.h"
#include "Settings/HB_BuildModeSettings.h"
#include "Settings/HB_DeveloperSettings.h"
#include "Data/HB_AssetDefinitions.h"
#include "Data/HBF_FarmingRegistry.h"
#include "Data/HBF_PlantAssetDefinition.h"
#include "Modules/HB_Rule_RequireSnap.h"
#include "Ports/HBT_TemplatePanelInterface.h"
#include "Solvers/HB_PlacementValidation.h"
#include "Types/HB_BuildCommandTypes.h"
#include "Types/HB_Tags.h"
#include "Actors/HB_BuildStationActor.h"
#include "Actors/HB_DemoSignboardActor.h"
#include "Actors/HB_ParcelRuntimeActor.h"
#include "Subsystems/HBF_FarmingSubsystem.h"
#include "SaveGame/HB_SaveGame.h"
#include "SaveGame/HB_SaveRecovery.h"
#include "SaveGame/HBF_SaveGame.h"
#include "SaveGame/HBT_SaveGame.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "InputCoreTypes.h"
#include "Materials/MaterialInterface.h"
#include "UObject/UObjectGlobals.h"

namespace
{
	void UpgradeLegacySoilTileVariantsOnClient(UHB_BuildAssetRegistry* AssetReg)
	{
		if (!AssetReg) return;
		static const TCHAR* SoilAssetNames[] = {
			TEXT("DA_Demo_SoilTile_Outdoor"),
			TEXT("DA_Demo_PlanterBox_4Slot"),
			TEXT("DA_Demo_SoilTile_Golden"),
			TEXT("DA_Demo_SoilTile_Greenhouse")
		};
		const TSoftObjectPtr<UMaterialInterface> BasicMat(FSoftObjectPath(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")));
		const FLinearColor DryTint(0.62f, 0.45f, 0.28f, 1.0f);
		const FLinearColor WetTint(0.12f, 0.06f, 0.03f, 1.0f);
		for (const TCHAR* AssetName : SoilAssetNames)
		{
			UBuildingAssetDefinition* Asset = AssetReg->FindAssetDefinition(FPrimaryAssetId(UBuildingAssetDefinition::PrimaryAssetType, AssetName));
			if (!Asset) continue;
			if (Asset->Variants.IsValidIndex(0))
			{
				if (Asset->Variants[0].MaterialOverride.ToSoftObjectPath() != BasicMat.ToSoftObjectPath())
				{
					Asset->Variants[0].MaterialOverride = BasicMat;
				}
				if (!Asset->Variants[0].Tint.Equals(DryTint, KINDA_SMALL_NUMBER))
				{
					Asset->Variants[0].Tint = DryTint;
				}
			}
			if (Asset->Variants.IsValidIndex(1))
			{
				if (Asset->Variants[1].MaterialOverride.ToSoftObjectPath() != BasicMat.ToSoftObjectPath())
				{
					Asset->Variants[1].MaterialOverride = BasicMat;
				}
				if (!Asset->Variants[1].Tint.Equals(WetTint, KINDA_SMALL_NUMBER))
				{
					Asset->Variants[1].Tint = WetTint;
				}
			}
		}
	}

	void EnsureZone4GreenhouseFrameOnClient(UWorld* World)
	{
		if (!World) return;

		for (TActorIterator<AHB_BuildStationActor> It(World); It; ++It)
		{
			AHB_BuildStationActor* Station = *It;
			if (!IsValid(Station)) continue;
			if (Station->GetName().Contains(TEXT("BuildStation_Zone1"))
				|| FVector::DistSquared2D(Station->GetActorLocation(), FVector(-3000.0f, -5000.0f, 0.0f)) <= FMath::Square(100.0f))
			{
				Station->SetActorLocation(FVector(-2840.0f, -5040.0f, 0.0f));
			}
		}

		for (TActorIterator<AHB_DemoSignboardActor> It(World); It; ++It)
		{
			AHB_DemoSignboardActor* Sign = *It;
			if (!IsValid(Sign)) continue;
			const FString SignName = Sign->GetName();
			if (SignName.Contains(TEXT("Signboard_Zone1"))
				|| FVector::DistSquared2D(Sign->GetActorLocation(), FVector(-2800.0f, -4800.0f, 0.0f)) <= FMath::Square(80.0f))
			{
				Sign->SetActorLocation(FVector(-2520.0f, -4750.0f, 0.0f));
			}
			else if (SignName.Contains(TEXT("Signboard_Zone3"))
				|| Sign->ZoneTitle.ToString().Contains(TEXT("展区 3")))
			{
				Sign->SetActorLocation(FVector(-1200.0f, -1240.0f, 0.0f));
			}
			else if (SignName.Contains(TEXT("Signboard_Zone4"))
				|| Sign->ZoneTitle.ToString().Contains(TEXT("展区 4")))
			{
				Sign->SetActorLocation(FVector(-200.0f, 1240.0f, 0.0f));
			}
			else if (SignName.Contains(TEXT("Signboard_Zone6"))
				|| Sign->ZoneTitle.ToString().Contains(TEXT("展区 6")))
			{
				Sign->SetActorLocation(FVector(2240.0f, 3500.0f, 0.0f));
			}
		}

		for (TActorIterator<AStaticMeshActor> It(World); It; ++It)
		{
			if (IsValid(*It) && (It->GetName().Contains(TEXT("Greenhouse_Canopy")) || It->ActorHasTag(TEXT("Greenhouse_Canopy"))))
			{
				return;
			}
		}

		UStaticMesh* CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		if (!CubeMesh) return;
		UMaterialInterface* CanopyMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/HomelandBuilder/Art/Materials/M_LegalPreview.M_LegalPreview"));

		struct FFramePartSpec
		{
			const TCHAR* Name;
			FVector Location;
			FVector Scale;
			bool bIsCanopy;
		};
		static const FFramePartSpec Parts[] = {
			{ TEXT("Greenhouse_Pillar_SW"), FVector(-1250.0f, 2250.0f, 140.0f), FVector(0.15f, 0.15f, 2.8f), false },
			{ TEXT("Greenhouse_Pillar_SE"), FVector(-750.0f,  2250.0f, 140.0f), FVector(0.15f, 0.15f, 2.8f), false },
			{ TEXT("Greenhouse_Pillar_NW"), FVector(-1250.0f, 2750.0f, 140.0f), FVector(0.15f, 0.15f, 2.8f), false },
			{ TEXT("Greenhouse_Pillar_NE"), FVector(-750.0f,  2750.0f, 140.0f), FVector(0.15f, 0.15f, 2.8f), false },
			{ TEXT("Greenhouse_Beam_South"), FVector(-1000.0f, 2250.0f, 285.0f), FVector(5.15f, 0.12f, 0.15f), false },
			{ TEXT("Greenhouse_Beam_North"), FVector(-1000.0f, 2750.0f, 285.0f), FVector(5.15f, 0.12f, 0.15f), false },
			{ TEXT("Greenhouse_Beam_West"),  FVector(-1250.0f, 2500.0f, 285.0f), FVector(0.12f, 5.15f, 0.15f), false },
			{ TEXT("Greenhouse_Beam_East"),  FVector(-750.0f,  2500.0f, 285.0f), FVector(0.12f, 5.15f, 0.15f), false },
			{ TEXT("Greenhouse_Canopy"),     FVector(-1000.0f, 2500.0f, 295.0f), FVector(5.0f, 5.0f, 0.05f), true }
		};

		for (const FFramePartSpec& Spec : Parts)
		{
			FActorSpawnParameters SP;
			SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			AStaticMeshActor* Part = World->SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass(), Spec.Location, FRotator::ZeroRotator, SP);
			if (!Part) continue;
			if (UStaticMeshComponent* SMC = Part->GetStaticMeshComponent())
			{
				SMC->SetMobility(EComponentMobility::Movable);
				SMC->SetStaticMesh(CubeMesh);
				if (Spec.bIsCanopy && CanopyMat) SMC->SetMaterial(0, CanopyMat);
				SMC->SetWorldScale3D(Spec.Scale);
				SMC->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				SMC->SetCollisionProfileName(TEXT("NoCollision"));
				SMC->SetCastShadow(false);
			}
			Part->Tags.AddUnique(FName(Spec.Name));
			Part->SetReplicates(false);
		}
	}
}

AHB_DemoPlayerController::AHB_DemoPlayerController()
{
	bShowMouseCursor = false;
	bEnableClickEvents = true;
	bEnableMouseOverEvents = true;

	BuildRequestComponent = CreateDefaultSubobject<UHB_BuildRequestComponent>(TEXT("HB_BuildRequestComponent"));
	TemplateRequestComponent = CreateDefaultSubobject<UHBT_TemplateRequestComponent>(TEXT("HBT_TemplateRequestComponent"));
}

void AHB_DemoPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	if (!InputComponent) return;

	InputComponent->BindKey(EKeys::Tab, IE_Pressed, this, &AHB_DemoPlayerController::ToggleControlCenter);
	InputComponent->BindKey(EKeys::F1, IE_Pressed, this, &AHB_DemoPlayerController::ToggleControlCenter);
}

bool AHB_DemoPlayerController::IsDemoAdminAuthorized() const
{
#if UE_BUILD_SHIPPING
	return false;
#else
	if (!HasAuthority()) return false;
	if (GetNetMode() == NM_Standalone || IsLocalController() || GIsAutomationTesting) return true;
	if (IsValid(PlayerState) && PlayerState->ActorHasTag(FName(TEXT("HB_DemoAdmin")))) return true;
	return false;
#endif
}

bool AHB_DemoPlayerController::IsValidDemoSlotName(const FString& SlotName)
{
	if (SlotName.IsEmpty()) return true;
	if (SlotName.Len() > 64) return false;
	if (SlotName.Contains(TEXT(".."))) return false;
	for (const TCHAR Ch : SlotName)
	{
		const bool bAllowed = (Ch >= TEXT('a') && Ch <= TEXT('z'))
			|| (Ch >= TEXT('A') && Ch <= TEXT('Z'))
			|| (Ch >= TEXT('0') && Ch <= TEXT('9'))
			|| Ch == TEXT('_')
			|| Ch == TEXT('-');
		if (!bAllowed) return false;
	}
	return true;
}

void AHB_DemoPlayerController::ReceivedPlayer()
{
	Super::ReceivedPlayer();
}

void AHB_DemoPlayerController::BeginPlay()
{
	Super::BeginPlay();

	if (GetNetMode() == NM_Client && IsLocalController())
	{
		if (UWorld* World = GetWorld())
		{
			if (UHBF_FarmingSubsystem* FarmSub = World->GetSubsystem<UHBF_FarmingSubsystem>())
			{
				if (UHBF_FarmingRegistry* DemoReg = LoadObject<UHBF_FarmingRegistry>(nullptr, TEXT("/HomelandBuilder/HomelandBuilderLevel/Data/Farming/DA_Demo_FarmingRegistry.DA_Demo_FarmingRegistry")))
				{
					FarmSub->SetFarmingRegistry(DemoReg);
				}
			}
		}

		// Always initialize demo asset prefix on remote clients, decoupled from adapter state (Multi-PIE isolation)
		if (UGameInstance* GI = GetGameInstance())
		{
			if (UHB_BuildAssetRegistry* AssetReg = GI->GetSubsystem<UHB_BuildAssetRegistry>())
			{
				ClientPrevPreferredAssetPrefix = AssetReg->GetPreferredAssetPathPrefix();
				bModifiedClientAssetPrefix = true;
				AssetReg->SetPreferredAssetPathPrefix(TEXT("/HomelandBuilder/HomelandBuilderLevel/"));
				AssetReg->RebuildIndex();

				if (UBuildingAssetDefinition* MutableFloor = AssetReg->FindAssetDefinition(FPrimaryAssetId(UBuildingAssetDefinition::PrimaryAssetType, TEXT("DA_Demo_Floor"))))
				{
					const FGameplayTag FloorSocketTag = HB_Tags::Socket::Floor.GetTag();
					if (!MutableFloor->AllowedSocketTags.HasTagExact(FloorSocketTag))
					{
						MutableFloor->AllowedSocketTags.AddTag(FloorSocketTag);
					}
				}
				if (UBuildingAssetDefinition* MutableCeiling = AssetReg->FindAssetDefinition(FPrimaryAssetId(UBuildingAssetDefinition::PrimaryAssetType, TEXT("DA_Demo_Ceiling"))))
				{
					for (UBuildPlacementRuleBase* Rule : MutableCeiling->PlacementRules)
					{
						if (UHB_Rule_RequireSnap* SnapRule = Cast<UHB_Rule_RequireSnap>(Rule))
						{
							if (SnapRule->SearchDistance < 350.0f) SnapRule->SearchDistance = 350.0f;
						}
					}
				}
				if (UBuildingAssetDefinition* MutableWall = AssetReg->FindAssetDefinition(FPrimaryAssetId(UBuildingAssetDefinition::PrimaryAssetType, TEXT("DA_Demo_Wall"))))
				{
					const FLinearColor ExpectedTint(0.85f, 0.12f, 0.12f, 1.0f);
					if (MutableWall->Variants.IsValidIndex(1) && !MutableWall->Variants[1].Tint.Equals(ExpectedTint, KINDA_SMALL_NUMBER))
					{
						MutableWall->Variants[1].Tint = ExpectedTint;
					}
				}
				UpgradeLegacySoilTileVariantsOnClient(AssetReg);
			}
		}

		if (!FHB_DemoStatefulAdapter::Get(this))
		{
			ClientOwnedAdapter = FHB_DemoStatefulAdapter::Create(this);
			bRegisteredClientAdapter = true;

			ClientPrevInventoryAdapter = FHB_BridgeRegistry::GetRegisteredInventoryAdapter(this);
			ClientPrevInteractionAdapter = FHB_BridgeRegistry::GetRegisteredInteractionAdapter(this);
			FHB_BridgeRegistry::RegisterInventoryAdapter(ClientOwnedAdapter, this);
			FHB_BridgeRegistry::RegisterInteractionAdapter(ClientOwnedAdapter, this);
		}

		EnsureZone4GreenhouseFrameOnClient(GetWorld());
		Server_RequestClientStateSync();
	}

	if (HasAuthority())
	{
		if (TSharedPtr<FHB_DemoStatefulAdapter> Adapter = FHB_DemoStatefulAdapter::Get(this))
		{
			AdapterStateMutatedHandle = Adapter->OnPlayerStateMutated.AddUObject(
				this, &AHB_DemoPlayerController::HandleServerAdapterStateMutated);
			PushAdapterSnapshotToClient();
		}

		if (UWorld* World = GetWorld())
		{
			if (UHBF_FarmingSubsystem* FarmSub = World->GetSubsystem<UHBF_FarmingSubsystem>())
			{
				FarmingDayAdvancedHandle = FarmSub->OnDayAdvancedNative.AddUObject(
					this, &AHB_DemoPlayerController::HandleServerFarmingDayAdvanced);
				PushFarmingOverviewToClient();
			}
		}
	}

	if (!IsLocalController()) return;

	if (ULocalPlayer* LP = GetLocalPlayer())
	{
		if (UHB_BuildModeSubsystem* BSub = LP->GetSubsystem<UHB_BuildModeSubsystem>())
		{
			BuildSessionStateChangedHandle = BSub->OnBuildSessionStateChanged.AddUObject(
				this, &AHB_DemoPlayerController::HandleBuildSessionStateChanged);
		}
	}
}

void AHB_DemoPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (AdapterStateMutatedHandle.IsValid() || HasAuthority())
	{
		if (TSharedPtr<FHB_DemoStatefulAdapter> Adapter = FHB_DemoStatefulAdapter::Get(this))
		{
			if (AdapterStateMutatedHandle.IsValid()) Adapter->OnPlayerStateMutated.Remove(AdapterStateMutatedHandle);
			if (HasAuthority()) Adapter->RemovePlayerEntry(this);
		}
		AdapterStateMutatedHandle.Reset();
	}

	if (FarmingDayAdvancedHandle.IsValid())
	{
		if (UWorld* World = GetWorld())
		{
			if (UHBF_FarmingSubsystem* FarmSub = World->GetSubsystem<UHBF_FarmingSubsystem>())
			{
				FarmSub->OnDayAdvancedNative.Remove(FarmingDayAdvancedHandle);
			}
		}
		FarmingDayAdvancedHandle.Reset();
	}

	if (bRegisteredClientAdapter)
	{
		bRegisteredClientAdapter = false;
		if (ClientOwnedAdapter.IsValid())
		{
			const bool bOwnsInv = (FHB_BridgeRegistry::GetRegisteredInventoryAdapter(this) == ClientOwnedAdapter);
			const bool bOwnsInt = (FHB_BridgeRegistry::GetRegisteredInteractionAdapter(this) == ClientOwnedAdapter);
			FHB_BridgeRegistry::UnregisterInventoryAdapterIfMatches(ClientOwnedAdapter, this);
			FHB_BridgeRegistry::UnregisterInteractionAdapterIfMatches(ClientOwnedAdapter, this);

			if (bOwnsInv && ClientPrevInventoryAdapter.IsValid())
			{
				FHB_BridgeRegistry::RegisterInventoryAdapter(ClientPrevInventoryAdapter, this);
			}
			if (bOwnsInt && ClientPrevInteractionAdapter.IsValid())
			{
				FHB_BridgeRegistry::RegisterInteractionAdapter(ClientPrevInteractionAdapter, this);
			}

			FHB_DemoStatefulAdapter::ClearActiveInstanceIfMatches(ClientOwnedAdapter, this);
			ClientOwnedAdapter.Reset();
		}
		ClientPrevInventoryAdapter.Reset();
		ClientPrevInteractionAdapter.Reset();
	}

	if (bModifiedClientAssetPrefix)
	{
		bModifiedClientAssetPrefix = false;
		if (UGameInstance* GI = GetGameInstance())
		{
			if (UHB_BuildAssetRegistry* AssetReg = GI->GetSubsystem<UHB_BuildAssetRegistry>())
			{
				AssetReg->SetPreferredAssetPathPrefix(ClientPrevPreferredAssetPrefix);
				AssetReg->RebuildIndex();
			}
		}
	}

	if (bControlCenterInputLocked)
	{
		SetIgnoreMoveInput(false);
		SetIgnoreLookInput(false);
		bControlCenterInputLocked = false;
	}

	if (BuildSessionStateChangedHandle.IsValid())
	{
		if (ULocalPlayer* LP = GetLocalPlayer())
		{
			if (UHB_BuildModeSubsystem* BSub = LP->GetSubsystem<UHB_BuildModeSubsystem>())
			{
				BSub->OnBuildSessionStateChanged.Remove(BuildSessionStateChangedHandle);
			}
		}
		BuildSessionStateChangedHandle.Reset();
	}

	if (ControlCenterWidgetInstance)
	{
		ControlCenterWidgetInstance->RemoveFromParent();
		ControlCenterWidgetInstance = nullptr;
	}

	if (BuildPanelWidgetInstance)
	{
		BuildPanelWidgetInstance->RemoveFromParent();
		BuildPanelWidgetInstance = nullptr;
	}

	Super::EndPlay(EndPlayReason);
}

void AHB_DemoPlayerController::HandleServerAdapterStateMutated(APlayerController* MutatedPC)
{
	if (!HasAuthority()) return;
	if (MutatedPC != nullptr && MutatedPC != this) return;
	PushAdapterSnapshotToClient();
}

void AHB_DemoPlayerController::PushAdapterSnapshotToClient()
{
	if (!HasAuthority()) return;
	if (GetNetMode() == NM_Standalone) return;
	if (IsLocalController()) return;

	TSharedPtr<FHB_DemoStatefulAdapter> Adapter = FHB_DemoStatefulAdapter::Get(this);
	if (!Adapter) return;

	int32 Money = 0;
	FGameplayTag HeldTag;
	bool bSimFull = false;
	bool bSimRestricted = false;
	int32 MaxSlots = 2;
	TArray<FGameplayTag> ItemTags;
	TArray<int32> ItemCounts;
	Adapter->ExportPlayerSnapshot(this, Money, HeldTag, bSimFull, bSimRestricted, MaxSlots, ItemTags, ItemCounts);
	Client_SyncAdapterState(Money, HeldTag, bSimFull, bSimRestricted, MaxSlots, ItemTags, ItemCounts);
}

void AHB_DemoPlayerController::HandleServerFarmingDayAdvanced(int32 DaysAdvanced)
{
	(void)DaysAdvanced;
	if (!HasAuthority()) return;
	PushFarmingOverviewToClient();
}

void AHB_DemoPlayerController::PushFarmingOverviewToClient()
{
	if (!HasAuthority()) return;
	if (GetNetMode() == NM_Standalone) return;
	if (IsLocalController()) return;

	UWorld* World = GetWorld();
	UHBF_FarmingSubsystem* FarmSub = World ? World->GetSubsystem<UHBF_FarmingSubsystem>() : nullptr;
	if (!FarmSub) return;

	const FHBF_TimeVersion Ver = FarmSub->GetLastProcessedTimeVersion();
	Client_SyncFarmingOverview(Ver.DayIndex, FarmSub->GetCurrentSeason(), Ver.WeatherVersion, FarmSub->GetFarmWorldSeed());
}

void AHB_DemoPlayerController::EnsureControlCenterWidgetCreated()
{
	if (!IsLocalController() || !GetLocalPlayer()) return;
	if (ControlCenterWidgetInstance) return;
	ControlCenterWidgetInstance = CreateWidget<UHB_DemoControlCenterWidget>(this, UHB_DemoControlCenterWidget::StaticClass());
}

void AHB_DemoPlayerController::EnsureBuildPanelWidgetCreated()
{
	if (!IsLocalController() || !GetLocalPlayer()) return;
	if (BuildPanelWidgetInstance) return;

	UClass* PanelClass = StaticLoadClass(UUserWidget::StaticClass(), nullptr, TEXT("/HomelandBuilder/UI/WBP_HB_BuildPanel.WBP_HB_BuildPanel_C"));
	if (!PanelClass) return;

	BuildPanelWidgetInstance = CreateWidget<UUserWidget>(this, PanelClass);
}

void AHB_DemoPlayerController::ToggleControlCenter()
{
	if (!IsLocalController()) return;
	EnsureControlCenterWidgetCreated();
	if (!ControlCenterWidgetInstance) return;

	if (ControlCenterWidgetInstance->IsInViewport())
	{
		ControlCenterWidgetInstance->RemoveFromParent();
		if (bControlCenterInputLocked)
		{
			SetIgnoreMoveInput(false);
			SetIgnoreLookInput(false);
			bControlCenterInputLocked = false;
		}

		bool bBuildActive = false;
		if (ULocalPlayer* LP = GetLocalPlayer())
		{
			if (UHB_BuildModeSubsystem* BSub = LP->GetSubsystem<UHB_BuildModeSubsystem>())
			{
				bBuildActive = BSub->IsBuildSessionActive();
			}
		}

		UUserWidget* OpenTemplatePanel = nullptr;
		TArray<UUserWidget*> TemplatePanels;
		UWidgetBlueprintLibrary::GetAllWidgetsWithInterface(this, TemplatePanels, UHBT_TemplatePanelInterface::StaticClass(), false);
		for (UUserWidget* PanelWidget : TemplatePanels)
		{
			if (IsValid(PanelWidget) && PanelWidget->IsInViewport())
			{
				OpenTemplatePanel = PanelWidget;
				break;
			}
		}

		if (bBuildActive || OpenTemplatePanel != nullptr)
		{
			FInputModeGameAndUI Mode;
			if (OpenTemplatePanel) Mode.SetWidgetToFocus(OpenTemplatePanel->TakeWidget());
			Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
			Mode.SetHideCursorDuringCapture(false);
			SetInputMode(Mode);
			SetShowMouseCursor(true);
		}
		else
		{
			FInputModeGameOnly Mode;
			SetInputMode(Mode);
			SetShowMouseCursor(false);
		}
	}
	else
	{
		ControlCenterWidgetInstance->AddToViewport(100);
		if (!bControlCenterInputLocked)
		{
			SetIgnoreMoveInput(true);
			SetIgnoreLookInput(true);
			bControlCenterInputLocked = true;
		}
		FInputModeGameAndUI Mode;
		Mode.SetWidgetToFocus(ControlCenterWidgetInstance->TakeWidget());
		Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		SetInputMode(Mode);
		bShowMouseCursor = true;
	}
}

void AHB_DemoPlayerController::HandleBuildSessionStateChanged(bool bSessionActive)
{
	if (!IsLocalController()) return;

	if (bSessionActive)
	{
		EnsureBuildPanelWidgetCreated();
		if (!BuildPanelWidgetInstance) return;

		if (!BuildPanelWidgetInstance->IsInViewport())
		{
			BuildPanelWidgetInstance->AddToViewport(50);
		}
	}
	else
	{
		if (!BuildPanelWidgetInstance) return;
		if (BuildPanelWidgetInstance->IsInViewport())
		{
			BuildPanelWidgetInstance->RemoveFromParent();
		}
		BuildPanelWidgetInstance = nullptr;
	}
}

// ==================== Server Administrative RPCs ====================

bool AHB_DemoPlayerController::Server_SetParcelBudget_Validate(AParcelRuntimeActor* Parcel, int32 NewLimit)
{
#if UE_BUILD_SHIPPING
	return false;
#else
	(void)Parcel;
	return NewLimit >= 0 && NewLimit <= 1000000;
#endif
}

void AHB_DemoPlayerController::Server_SetParcelBudget_Implementation(AParcelRuntimeActor* Parcel, int32 NewLimit)
{
	if (!IsDemoAdminAuthorized())
	{
		Client_ReceiveAdminLog(TEXT("🛡️ 拒绝执行：仅限单机/宿主机或已授权管理员可调用 Demo 管理命令"));
		return;
	}
	if (!IsValid(Parcel)) return;

	const FParcelDefinition OldDef = Parcel->GetParcelDefinition();
	const FParcelRuntimeState OldRuntime = Parcel->GetRuntimeState();
	const int32 SafeLimit = FMath::Clamp(NewLimit, 0, 1000000);
	const UHB_BuildAuthorityService* Auth = UHB_BuildAuthorityService::Get(this);
	const int32 CostPerObject = Auth
		? FMath::Max(1, Auth->GetEffectiveBasePlacementBudgetCost())
		: FMath::Max(1, GetDefault<UHB_BuildModeSettings>()->PlacementBudgetCost);

	int32 OldUsed = 0;
	if (OldDef.BudgetLimit > 0)
	{
		OldUsed = FMath::Max(0, OldDef.BudgetLimit - OldRuntime.BudgetRemaining);
	}
	else
	{
		UHB_BuildAssetRegistry* AssetReg = UHB_BuildAssetRegistry::Get(this);
		int32 BudgetedCount = 0;
		for (const FPlacedObjectRecord& Record : Parcel->GetLayoutState().PlacedObjects)
		{
			if ((Record.Flags & HB_PlacedObjectFlags::SystemPlaced) != 0) continue;
			if (AssetReg)
			{
				if (const UBuildingAssetDefinition* AssetDef = AssetReg->FindAssetDefinition(Record.AssetId))
				{
					if (AssetDef->IsA<UHBF_PlantAssetDefinition>()) continue;
				}
			}
			++BudgetedCount;
		}
		OldUsed = BudgetedCount * CostPerObject;
	}

	FParcelDefinition Def = OldDef;
	Def.BudgetLimit = SafeLimit;
	Parcel->SetParcelDefinition(Def);

	FParcelRuntimeState Runtime = Parcel->GetRuntimeState();
	Runtime.BudgetTotal = SafeLimit;
	Runtime.BudgetRemaining = (SafeLimit > 0) ? FMath::Max(0, SafeLimit - OldUsed) : 0;
	Parcel->SetRuntimeState(Runtime);
	Parcel->ForceNetUpdate();

	Client_ReceiveAdminLog(FString::Printf(
		TEXT("权威更新地皮 [%s] 预算上限 -> %d (已用=%d, 剩余=%d)"),
		*Def.DisplayName.ToString(),
		SafeLimit,
		OldUsed,
		Runtime.BudgetRemaining));
}

bool AHB_DemoPlayerController::Server_ToggleParcelEditable_Validate(AParcelRuntimeActor* Parcel)
{
#if UE_BUILD_SHIPPING
	return false;
#else
	(void)Parcel;
	return true;
#endif
}

void AHB_DemoPlayerController::Server_ToggleParcelEditable_Implementation(AParcelRuntimeActor* Parcel)
{
	if (!IsDemoAdminAuthorized())
	{
		Client_ReceiveAdminLog(TEXT("🛡️ 拒绝执行：仅限单机/宿主机或已授权管理员可调用 Demo 管理命令"));
		return;
	}
	if (!IsValid(Parcel)) return;

	FParcelRuntimeState State = Parcel->GetRuntimeState();
	State.bEditable = !State.bEditable;
	Parcel->SetRuntimeState(State);
	Parcel->ForceNetUpdate();

	Client_ReceiveAdminLog(FString::Printf(
		TEXT("权威切换地皮 [%s] 可编辑状态 -> %s"),
		*Parcel->GetParcelDefinition().DisplayName.ToString(),
		State.bEditable ? TEXT("True (可编辑)") : TEXT("False (锁定)")));
}

bool AHB_DemoPlayerController::Server_CycleParcelOwner_Validate(AParcelRuntimeActor* Parcel)
{
#if UE_BUILD_SHIPPING
	return false;
#else
	(void)Parcel;
	return true;
#endif
}

void AHB_DemoPlayerController::Server_CycleParcelOwner_Implementation(AParcelRuntimeActor* Parcel)
{
	if (!IsDemoAdminAuthorized())
	{
		Client_ReceiveAdminLog(TEXT("🛡️ 拒绝执行：仅限单机/宿主机或已授权管理员可调用 Demo 管理命令"));
		return;
	}
	if (!IsValid(Parcel)) return;

	FName SelfOwner = FName(*FString::Printf(TEXT("ObjectId_%d"), GetUniqueID()));
	if (PlayerState)
	{
		const FString PlayerName = PlayerState->GetPlayerName();
		if (!PlayerName.IsEmpty()) SelfOwner = FName(*PlayerName);
		else SelfOwner = PlayerState->GetFName();
	}

	FParcelDefinition Def = Parcel->GetParcelDefinition();
	const FName CurOwner = Def.OwnerId;
	FName NextOwner = NAME_None;
	if (CurOwner == NAME_None) NextOwner = SelfOwner;
	else if (CurOwner == SelfOwner) NextOwner = FName(TEXT("OtherPlayer_999"));
	else NextOwner = NAME_None;

	Def.OwnerId = NextOwner;
	Parcel->SetParcelDefinition(Def);
	Parcel->ForceNetUpdate();
	Client_ReceiveAdminLog(FString::Printf(
		TEXT("权威切换地皮 [%s] 所有人 -> %s"),
		*Def.DisplayName.ToString(),
		*NextOwner.ToString()));
}

bool AHB_DemoPlayerController::Server_AdminAdvanceDay_Validate(int32 Days, EHBF_Season Season)
{
#if UE_BUILD_SHIPPING
	return false;
#else
	return Days >= -365 && Days <= 365
		&& static_cast<uint8>(Season) <= static_cast<uint8>(EHBF_Season::Winter);
#endif
}

void AHB_DemoPlayerController::Server_AdminAdvanceDay_Implementation(int32 Days, EHBF_Season Season)
{
	if (!IsDemoAdminAuthorized())
	{
		Client_ReceiveAdminLog(TEXT("🛡️ 拒绝执行：仅限单机/宿主机或已授权管理员可调用 Demo 管理命令"));
		return;
	}
	UWorld* World = GetWorld();
	if (!World) return;
	if (UHBF_FarmingSubsystem* Sub = World->GetSubsystem<UHBF_FarmingSubsystem>())
	{
		Sub->AdvanceDayWithSeason(Days, Season);
		static const TCHAR* SeasonNames[] = { TEXT("Spring"), TEXT("Summer"), TEXT("Autumn"), TEXT("Winter") };
		const int32 SeasonIdx = FMath::Clamp(static_cast<int32>(Sub->GetCurrentSeason()), 0, 3);
		Client_ReceiveAdminLog(FString::Printf(
			TEXT("⏭️ 服务端权威时间推进: 请求+%d天 -> 当前 第%d天 (%s)"),
			Days,
			Sub->GetLastProcessedTimeVersion().DayIndex,
			SeasonNames[SeasonIdx]));
	}
}

bool AHB_DemoPlayerController::Server_AdminAdvanceDayWithVersion_Validate(const FHBF_TimeVersion& TimeVersion)
{
#if UE_BUILD_SHIPPING
	return false;
#else
	return TimeVersion.DayIndex >= 0 && TimeVersion.DayIndex <= 1000000
		&& static_cast<uint8>(TimeVersion.Season) <= static_cast<uint8>(EHBF_Season::Winter)
		&& TimeVersion.WeatherVersion >= 0 && TimeVersion.WeatherVersion <= 1000000;
#endif
}

void AHB_DemoPlayerController::Server_AdminAdvanceDayWithVersion_Implementation(const FHBF_TimeVersion& TimeVersion)
{
	if (!IsDemoAdminAuthorized())
	{
		Client_ReceiveAdminLog(TEXT("🛡️ 拒绝执行：仅限单机/宿主机或已授权管理员可调用 Demo 管理命令"));
		return;
	}
	UWorld* World = GetWorld();
	if (!World) return;
	if (UHBF_FarmingSubsystem* Sub = World->GetSubsystem<UHBF_FarmingSubsystem>())
	{
		const bool bApplied = Sub->AdvanceDayWithVersion(TimeVersion);
		Client_ReceiveAdminLog(FString::Printf(
			TEXT("🔁 服务端幂等时间推进 (DayIndex=%d): %s"),
			TimeVersion.DayIndex,
			bApplied ? TEXT("首次执行推进成功") : TEXT("TimeVersion 一致 -> 幂等跳过！")));
	}
}

bool AHB_DemoPlayerController::Server_AdminAutoWaterAllSoil_Validate()
{
#if UE_BUILD_SHIPPING
	return false;
#else
	return true;
#endif
}

void AHB_DemoPlayerController::Server_AdminAutoWaterAllSoil_Implementation()
{
	if (!IsDemoAdminAuthorized())
	{
		Client_ReceiveAdminLog(TEXT("🛡️ 拒绝执行：仅限单机/宿主机或已授权管理员可调用 Demo 管理命令"));
		return;
	}
	UWorld* World = GetWorld();
	if (!World) return;
	if (UHBF_FarmingSubsystem* Sub = World->GetSubsystem<UHBF_FarmingSubsystem>())
	{
		Sub->AutoWaterAllSoil();
		Client_ReceiveAdminLog(TEXT("🌧️ 服务端权威触发全图降雨: AutoWaterAllSoil 完成（室外耕地湿润，温室耕地保持干燥）"));
	}
}

bool AHB_DemoPlayerController::Server_AdminSetParcelEditable_Validate(const FParcelId& ParcelId, bool bNewEditable)
{
#if UE_BUILD_SHIPPING
	return false;
#else
	(void)bNewEditable;
	return ParcelId.IsValid();
#endif
}

void AHB_DemoPlayerController::Server_AdminSetParcelEditable_Implementation(const FParcelId& ParcelId, bool bNewEditable)
{
	if (!IsDemoAdminAuthorized())
	{
		Client_ReceiveAdminLog(TEXT("🛡️ 拒绝执行：仅限单机/宿主机或已授权管理员可调用 Demo 管理命令"));
		return;
	}
	UHB_ParcelRegistry* Reg = UHB_ParcelRegistry::Get(this);
	if (!Reg) return;
	AParcelRuntimeActor* Parcel = Reg->FindParcel(ParcelId);
	if (!Parcel) return;

	FParcelRuntimeState State = Parcel->GetRuntimeState();
	State.bEditable = bNewEditable;
	Parcel->SetRuntimeState(State);
	Parcel->ForceNetUpdate();
}

bool AHB_DemoPlayerController::Server_AdminSetParcelOwner_Validate(const FParcelId& ParcelId, FName NewOwnerId)
{
#if UE_BUILD_SHIPPING
	return false;
#else
	return ParcelId.IsValid() && (NewOwnerId.IsNone() || NewOwnerId.ToString().Len() <= 128);
#endif
}

void AHB_DemoPlayerController::Server_AdminSetParcelOwner_Implementation(const FParcelId& ParcelId, FName NewOwnerId)
{
	if (!IsDemoAdminAuthorized())
	{
		Client_ReceiveAdminLog(TEXT("🛡️ 拒绝执行：仅限单机/宿主机或已授权管理员可调用 Demo 管理命令"));
		return;
	}
	UHB_ParcelRegistry* Reg = UHB_ParcelRegistry::Get(this);
	if (!Reg) return;
	AParcelRuntimeActor* Parcel = Reg->FindParcel(ParcelId);
	if (!Parcel) return;

	FParcelDefinition Def = Parcel->GetParcelDefinition();
	Def.OwnerId = NewOwnerId;
	Parcel->SetParcelDefinition(Def);
	Parcel->ForceNetUpdate();
}

bool AHB_DemoPlayerController::Server_AdminSetParcelBudget_Validate(const FParcelId& ParcelId, int32 NewBudgetLimit)
{
#if UE_BUILD_SHIPPING
	return false;
#else
	return ParcelId.IsValid() && NewBudgetLimit >= 0 && NewBudgetLimit <= 1000000;
#endif
}

void AHB_DemoPlayerController::Server_AdminSetParcelBudget_Implementation(const FParcelId& ParcelId, int32 NewBudgetLimit)
{
	if (!IsDemoAdminAuthorized())
	{
		Client_ReceiveAdminLog(TEXT("🛡️ 拒绝执行：仅限单机/宿主机或已授权管理员可调用 Demo 管理命令"));
		return;
	}
	UHB_ParcelRegistry* Reg = UHB_ParcelRegistry::Get(this);
	if (!Reg) return;
	AParcelRuntimeActor* Parcel = Reg->FindParcel(ParcelId);
	if (!Parcel) return;

	Server_SetParcelBudget_Implementation(Parcel, NewBudgetLimit);
}

bool AHB_DemoPlayerController::Server_AdminSaveAll_Validate(const FString& SlotName)
{
#if UE_BUILD_SHIPPING
	return false;
#else
	return IsValidDemoSlotName(SlotName);
#endif
}

void AHB_DemoPlayerController::Server_AdminSaveAll_Implementation(const FString& SlotName)
{
	if (!IsDemoAdminAuthorized())
	{
		Client_ReceiveAdminLog(TEXT("🛡️ 拒绝执行：仅限单机/宿主机或已授权管理员可调用 Demo 管理命令"));
		return;
	}
	if (!IsValidDemoSlotName(SlotName)) return;

	const FString BaseSlot = SlotName.IsEmpty() ? TEXT("Slot_Demo_1") : SlotName;
	const bool bHB = UHB_SaveGame::SaveWorldHomelandToSlot(this, BaseSlot + TEXT("_HB"));
	const bool bHBF = UHBF_SaveGame::SaveWorldFarmingToSlot(this, BaseSlot + TEXT("_HBF"));
	const bool bHBT = UHBT_SaveGame::SaveWorldTemplatesToSlot(this, BaseSlot + TEXT("_HBT"));
	Client_ReceiveAdminLog(FString::Printf(
		TEXT("💾 全量保存 [%s]: Homeland=%s | Farming=%s | Templates=%s"),
		*BaseSlot,
		bHB ? TEXT("OK") : TEXT("FAIL"),
		bHBF ? TEXT("OK") : TEXT("FAIL"),
		bHBT ? TEXT("OK") : TEXT("FAIL")));
}

bool AHB_DemoPlayerController::Server_AdminLoadAll_Validate(const FString& SlotName)
{
#if UE_BUILD_SHIPPING
	return false;
#else
	return IsValidDemoSlotName(SlotName);
#endif
}

void AHB_DemoPlayerController::Server_AdminLoadAll_Implementation(const FString& SlotName)
{
	if (!IsDemoAdminAuthorized())
	{
		Client_ReceiveAdminLog(TEXT("🛡️ 拒绝执行：仅限单机/宿主机或已授权管理员可调用 Demo 管理命令"));
		return;
	}
	if (!IsValidDemoSlotName(SlotName)) return;

	const FString BaseSlot = SlotName.IsEmpty() ? TEXT("Slot_Demo_1") : SlotName;
	const int32 RestoredParcels = UHB_SaveGame::LoadWorldHomelandFromSlot(this, BaseSlot + TEXT("_HB"));
	const int32 RestoredFarming = UHBF_SaveGame::LoadWorldFarmingFromSlot(this, BaseSlot + TEXT("_HBF"));
	const int32 RestoredTemplates = UHBT_SaveGame::LoadWorldTemplatesFromSlot(this, BaseSlot + TEXT("_HBT"));

	if (UWorld* World = GetWorld())
	{
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			if (AHB_DemoPlayerController* DemoPC = Cast<AHB_DemoPlayerController>(It->Get()))
			{
				DemoPC->PushFarmingOverviewToClient();
				DemoPC->PushAdapterSnapshotToClient();
			}
		}
	}

	Client_ReceiveAdminLog(FString::Printf(
		TEXT("📂 全量恢复 [%s]: 恢复地皮=%d | 农耕记录=%d | 模板订单=%d"),
		*BaseSlot,
		RestoredParcels,
		RestoredFarming,
		RestoredTemplates));
}

bool AHB_DemoPlayerController::Server_AdminInjectCorruptSaveAndRestore_Validate()
{
#if UE_BUILD_SHIPPING
	return false;
#else
	return true;
#endif
}

void AHB_DemoPlayerController::Server_AdminInjectCorruptSaveAndRestore_Implementation()
{
	if (!IsDemoAdminAuthorized())
	{
		Client_ReceiveAdminLog(TEXT("🛡️ 拒绝执行：仅限单机/宿主机或已授权管理员可调用 Demo 管理命令"));
		return;
	}

	const FPrimaryAssetId ValidFloorId(UBuildingAssetDefinition::PrimaryAssetType, TEXT("DA_Demo_Floor"));

	FHB_ParcelSaveEntry CorruptedEntry;
	CorruptedEntry.ParcelId = FParcelId(FGuid::NewGuid());

	// Record 0: Invalid Transform (NaN)
	FPlacedObjectRecord Rec0;
	Rec0.ObjectId = FPlacedObjectId(FGuid::NewGuid());
	Rec0.AssetId = ValidFloorId;
	Rec0.Transform.Location = FVector(NAN, 0.0f, 0.0f);
	CorruptedEntry.PlacedObjects.Add(Rec0);

	// Record 1: Empty AssetId
	FPlacedObjectRecord Rec1;
	Rec1.ObjectId = FPlacedObjectId(FGuid::NewGuid());
	Rec1.AssetId = FPrimaryAssetId();
	CorruptedEntry.PlacedObjects.Add(Rec1);

	// Record 2 & 3: Duplicate ObjectId
	const FGuid SharedGuid = FGuid::NewGuid();
	FPlacedObjectRecord Rec2;
	Rec2.ObjectId = FPlacedObjectId(SharedGuid);
	Rec2.AssetId = ValidFloorId;
	CorruptedEntry.PlacedObjects.Add(Rec2);

	FPlacedObjectRecord Rec3;
	Rec3.ObjectId = FPlacedObjectId(SharedGuid);
	Rec3.AssetId = ValidFloorId;
	CorruptedEntry.PlacedObjects.Add(Rec3);

	// Record 4: Zero Scale3D
	FPlacedObjectRecord Rec4;
	Rec4.ObjectId = FPlacedObjectId(FGuid::NewGuid());
	Rec4.AssetId = ValidFloorId;
	Rec4.Transform.Scale3D = FVector::ZeroVector;
	CorruptedEntry.PlacedObjects.Add(Rec4);

	// Record 5: Out of bounds location (> 9,999,999)
	FPlacedObjectRecord Rec5;
	Rec5.ObjectId = FPlacedObjectId(FGuid::NewGuid());
	Rec5.AssetId = ValidFloorId;
	Rec5.Transform.Location = FVector(99999999.0f, 0.0f, 0.0f);
	CorruptedEntry.PlacedObjects.Add(Rec5);

	FHB_CorruptionReport Report;
	FHB_SaveRecovery::SanitizeParcelSaveEntry(CorruptedEntry, Report);

	Client_ReceiveAdminLog(FString::Printf(
		TEXT("💥 注入 5 类坏数据 (NaN坐标、空AssetId、重复ObjectId、全零Scale、超界坐标 99999999)\n✅ 坏数据清洗报告: 跳过损坏记录=%d | 重映射重复ObjectId=%d | 修复非法变换=%d | 丢弃未解析AssetId=%d | 剩余合法对象=%d"),
		Report.CorruptedRecordsSkipped,
		Report.DuplicateObjectIdsRepaired,
		Report.InvalidTransformsRepaired,
		Report.UnresolvedAssetIdsDropped,
		CorruptedEntry.PlacedObjects.Num()));
}

bool AHB_DemoPlayerController::Server_AdminSetPlayerMoney_Validate(int32 NewMoney)
{
#if UE_BUILD_SHIPPING
	return false;
#else
	return NewMoney >= 0 && NewMoney <= 100000000;
#endif
}

void AHB_DemoPlayerController::Server_AdminSetPlayerMoney_Implementation(int32 NewMoney)
{
	if (!IsDemoAdminAuthorized())
	{
		Client_ReceiveAdminLog(TEXT("🛡️ 拒绝执行：仅限单机/宿主机或已授权管理员可调用 Demo 管理命令"));
		return;
	}
	if (TSharedPtr<FHB_DemoStatefulAdapter> Adapter = FHB_DemoStatefulAdapter::Get(this))
	{
		const int32 SafeMoney = FMath::Clamp(NewMoney, 0, 100000000);
		Adapter->SetPlayerMoney(SafeMoney, this);
		Client_ReceiveAdminLog(FString::Printf(TEXT("💰 服务端权威设置金钱: %d"), SafeMoney));
	}
}

bool AHB_DemoPlayerController::Server_AdminFillInventory_Validate()
{
#if UE_BUILD_SHIPPING
	return false;
#else
	return true;
#endif
}

void AHB_DemoPlayerController::Server_AdminFillInventory_Implementation()
{
	if (!IsDemoAdminAuthorized())
	{
		Client_ReceiveAdminLog(TEXT("🛡️ 拒绝执行：仅限单机/宿主机或已授权管理员可调用 Demo 管理命令"));
		return;
	}
	if (TSharedPtr<FHB_DemoStatefulAdapter> Adapter = FHB_DemoStatefulAdapter::Get(this))
	{
		Adapter->GiveAllBuildingMaterialsAndSeeds(50, this);
		Client_ReceiveAdminLog(TEXT("🎒 服务端权威补满全套建材与种子 (每项 50 件)"));
	}
}

bool AHB_DemoPlayerController::Server_AdminClearInventory_Validate()
{
#if UE_BUILD_SHIPPING
	return false;
#else
	return true;
#endif
}

void AHB_DemoPlayerController::Server_AdminClearInventory_Implementation()
{
	if (!IsDemoAdminAuthorized())
	{
		Client_ReceiveAdminLog(TEXT("🛡️ 拒绝执行：仅限单机/宿主机或已授权管理员可调用 Demo 管理命令"));
		return;
	}
	if (TSharedPtr<FHB_DemoStatefulAdapter> Adapter = FHB_DemoStatefulAdapter::Get(this))
	{
		Adapter->ClearAllItems(this);
		Client_ReceiveAdminLog(TEXT("🗑️ 服务端权威清空所有建材与物品"));
	}
}

bool AHB_DemoPlayerController::Server_AdminSetSimulateBackpackFull_Validate(bool bFull)
{
#if UE_BUILD_SHIPPING
	return false;
#else
	(void)bFull;
	return true;
#endif
}

void AHB_DemoPlayerController::Server_AdminSetSimulateBackpackFull_Implementation(bool bFull)
{
	if (!IsDemoAdminAuthorized())
	{
		Client_ReceiveAdminLog(TEXT("🛡️ 拒绝执行：仅限单机/宿主机或已授权管理员可调用 Demo 管理命令"));
		return;
	}
	if (TSharedPtr<FHB_DemoStatefulAdapter> Adapter = FHB_DemoStatefulAdapter::Get(this))
	{
		Adapter->SetSimulateInventoryFull(bFull, this);
		Client_ReceiveAdminLog(FString::Printf(TEXT("📦 服务端模拟背包已满状态 -> %s"), bFull ? TEXT("开启 (拒绝入包)") : TEXT("关闭")));
	}
}

bool AHB_DemoPlayerController::Server_AdminSetSimulateCapacityLimit2_Validate(bool bLimit2)
{
#if UE_BUILD_SHIPPING
	return false;
#else
	(void)bLimit2;
	return true;
#endif
}

void AHB_DemoPlayerController::Server_AdminSetSimulateCapacityLimit2_Implementation(bool bLimit2)
{
	if (!IsDemoAdminAuthorized())
	{
		Client_ReceiveAdminLog(TEXT("🛡️ 拒绝执行：仅限单机/宿主机或已授权管理员可调用 Demo 管理命令"));
		return;
	}
	if (TSharedPtr<FHB_DemoStatefulAdapter> Adapter = FHB_DemoStatefulAdapter::Get(this))
	{
		Adapter->SetSimulateRestrictedCapacity(bLimit2, 2, this);
		Client_ReceiveAdminLog(FString::Printf(TEXT("📦 服务端模拟容量仅剩 2 格状态 -> %s"), bLimit2 ? TEXT("开启 (最大存入 2 件)") : TEXT("关闭")));
	}
}

bool AHB_DemoPlayerController::Server_AdminSetHeldItemTag_Validate(const FGameplayTag& NewTag)
{
#if UE_BUILD_SHIPPING
	return false;
#else
	return !NewTag.IsValid() || NewTag.ToString().Len() <= 128;
#endif
}

void AHB_DemoPlayerController::Server_AdminSetHeldItemTag_Implementation(const FGameplayTag& NewTag)
{
	if (!IsDemoAdminAuthorized())
	{
		Client_ReceiveAdminLog(TEXT("🛡️ 拒绝执行：仅限单机/宿主机或已授权管理员可调用 Demo 管理命令"));
		return;
	}
	if (TSharedPtr<FHB_DemoStatefulAdapter> Adapter = FHB_DemoStatefulAdapter::Get(this))
	{
		Adapter->SetHeldItemTag(NewTag, this);
		Client_ReceiveAdminLog(FString::Printf(TEXT("✋ 服务端权威切换手持物品 Tag: %s"), *NewTag.ToString()));
	}
}

bool AHB_DemoPlayerController::Server_AdminTeleportToZone_Validate(int32 ZoneIndex)
{
#if UE_BUILD_SHIPPING
	return false;
#else
	return ZoneIndex >= 0 && ZoneIndex <= 6;
#endif
}

void AHB_DemoPlayerController::Server_AdminTeleportToZone_Implementation(int32 ZoneIndex)
{
	if (!IsDemoAdminAuthorized())
	{
		Client_ReceiveAdminLog(TEXT("🛡️ 拒绝执行：仅限单机/宿主机或已授权管理员可调用 Demo 管理命令"));
		return;
	}
	APawn* ControlledPawn = GetPawn();
	if (!ControlledPawn) return;

	static const FVector ZoneLocations[] = {
		FVector(0.0f, -250.0f, 100.0f),        // Zone 0: Central Hub (facing Signboard_Zone0 & Beacon)
		FVector(-2200.0f, -4750.0f, 100.0f),   // Zone 1: Validation & Slope (facing Signboard_Zone1 & BuildStation_Zone1)
		FVector(-2450.0f, 2200.0f, 100.0f),    // Zone 2: Snap & Cutaway (facing Signboard_Zone2 & BuildStation_Zone2)
		FVector(-1200.0f, -950.0f, 100.0f),    // Zone 3: Farming Core (facing Signboard_Zone3)
		FVector(-100.0f, 950.0f, 100.0f),      // Zone 4: Seasons & FruitTrees (facing Signboard_Zone4 & Console)
		FVector(2350.0f, -3500.0f, 100.0f),    // Zone 5: Templates & Construction (facing Signboard_Zone5)
		FVector(1950.0f, 3500.0f, 100.0f)      // Zone 6: Save/Load & Stress (facing Signboard_Zone6)
	};

	if (ZoneIndex >= 0 && ZoneIndex < UE_ARRAY_COUNT(ZoneLocations))
	{
		// End any active build session before relocating the pawn
		Client_EndBuildSession();
		const FVector& Dest = ZoneLocations[ZoneIndex];
		ControlledPawn->SetActorLocation(Dest, false, nullptr, ETeleportType::ResetPhysics);
		Client_ReceiveAdminLog(FString::Printf(TEXT("📍 权威传送至 Zone %d: (%.0f, %.0f, %.0f)"), ZoneIndex, Dest.X, Dest.Y, Dest.Z));
	}
}

bool AHB_DemoPlayerController::Server_AdminCycleParcelOwner_Validate(const FParcelId& ParcelId)
{
#if UE_BUILD_SHIPPING
	return false;
#else
	return ParcelId.IsValid();
#endif
}

void AHB_DemoPlayerController::Server_AdminCycleParcelOwner_Implementation(const FParcelId& ParcelId)
{
	if (!IsDemoAdminAuthorized())
	{
		Client_ReceiveAdminLog(TEXT("🛡️ 拒绝执行：仅限单机/宿主机或已授权管理员可调用 Demo 管理命令"));
		return;
	}
	UHB_ParcelRegistry* Reg = UHB_ParcelRegistry::Get(this);
	if (!Reg) return;
	AParcelRuntimeActor* Parcel = Reg->FindParcel(ParcelId);
	if (!Parcel) return;

	Server_CycleParcelOwner_Implementation(Parcel);
}

bool AHB_DemoPlayerController::Server_AdminToggleOwnershipMatch_Validate()
{
#if UE_BUILD_SHIPPING
	return false;
#else
	return true;
#endif
}

void AHB_DemoPlayerController::Server_AdminToggleOwnershipMatch_Implementation()
{
	if (!IsDemoAdminAuthorized())
	{
		Client_ReceiveAdminLog(TEXT("🛡️ 拒绝执行：仅限单机/宿主机或已授权管理员可调用 Demo 管理命令"));
		return;
	}

	FHB_FeatureConfig Config = UHB_DeveloperSettings::GetActiveConfig(this);
	Config.NetworkAndSecurity.bRequireParcelOwnership = !Config.NetworkAndSecurity.bRequireParcelOwnership;
	UHB_DeveloperSettings::SetRuntimeFeatureConfigOverride(Config, this);

	Client_ReceiveAdminLog(FString::Printf(TEXT("权威切换 bRequireParcelOwnership -> %s"),
		Config.NetworkAndSecurity.bRequireParcelOwnership ? TEXT("True (严格校验所有权)") : TEXT("False (允许所有人编辑)")));
}

bool AHB_DemoPlayerController::Server_AdminTestCommandIdReplay_Validate(const FParcelId& ParcelId)
{
#if UE_BUILD_SHIPPING
	return false;
#else
	return ParcelId.IsValid();
#endif
}

void AHB_DemoPlayerController::Server_AdminTestCommandIdReplay_Implementation(const FParcelId& ParcelId)
{
	if (!IsDemoAdminAuthorized())
	{
		Client_ReceiveAdminLog(TEXT("🛡️ 拒绝执行：仅限单机/宿主机或已授权管理员可调用 Demo 管理命令"));
		return;
	}
	UHB_BuildAuthorityService* Auth = UHB_BuildAuthorityService::Get(this);
	UHB_ParcelRegistry* Reg = UHB_ParcelRegistry::Get(this);
	if (!Auth || !Reg)
	{
		Client_ReceiveAdminLog(TEXT("❌ CommandId 幂等重放测试失败: Authority 或 ParcelRegistry 不可用"));
		return;
	}

	AParcelRuntimeActor* Parcel = Reg->FindParcel(ParcelId);
	if (!Parcel)
	{
		Client_ReceiveAdminLog(TEXT("❌ CommandId 幂等重放测试失败: 未找到目标地皮"));
		return;
	}

	const FPrimaryAssetId FloorAssetId(UBuildingAssetDefinition::PrimaryAssetType, TEXT("DA_Demo_Floor"));
	UHB_BuildAssetRegistry* AssetReg = UHB_BuildAssetRegistry::Get(this);
	UBuildingAssetDefinition* FloorDef = AssetReg ? AssetReg->FindAssetDefinition(FloorAssetId) : nullptr;
	if (!FloorDef)
	{
		FloorDef = LoadObject<UBuildingAssetDefinition>(nullptr, TEXT("/HomelandBuilder/HomelandBuilderLevel/Data/Buildings/DA_Demo_Floor.DA_Demo_Floor"));
	}
	if (!FloorDef)
	{
		Client_ReceiveAdminLog(TEXT("❌ CommandId 幂等重放测试失败: 未加载到 DA_Demo_Floor 资产定义"));
		return;
	}

	const FPlacedObjectId TestObjectId(FGuid::NewGuid());
	const FParcelDefinition ParcelDef = Parcel->GetParcelDefinition();
	double MinX = -1400.0, MaxX = 1400.0, MinY = -1400.0, MaxY = 1400.0;
	if (ParcelDef.Boundary.Points.Num() >= 3)
	{
		MinX = MAX_dbl; MaxX = -MAX_dbl; MinY = MAX_dbl; MaxY = -MAX_dbl;
		for (const FParcelBoundaryPoint& Pt : ParcelDef.Boundary.Points)
		{
			MinX = FMath::Min(MinX, Pt.Position.X);
			MaxX = FMath::Max(MaxX, Pt.Position.X);
			MinY = FMath::Min(MinY, Pt.Position.Y);
			MaxY = FMath::Max(MaxY, Pt.Position.Y);
		}
	}

	TArray<FVector2D> Candidates;
	Candidates.Add(FVector2D(0.0, 0.0));
	Candidates.Add(FVector2D(800.0, 800.0));
	Candidates.Add(FVector2D(-800.0, 800.0));
	Candidates.Add(FVector2D(800.0, -800.0));
	Candidates.Add(FVector2D(-800.0, -800.0));
	for (double Y = MinY + 250.0; Y <= MaxY - 250.0; Y += 450.0)
	{
		for (double X = MinX + 250.0; X <= MaxX - 250.0; X += 450.0)
		{
			Candidates.Add(FVector2D(X, Y));
		}
	}

	FVector SelectedWorldPt = FVector::ZeroVector;
	bool bFoundClearSpot = false;
	const FTransform ParcelTransform = Parcel->GetActorTransform();
	UWorld* World = GetWorld();

	for (const FVector2D& LocalPt : Candidates)
	{
		const FVector WorldPt = ParcelTransform.TransformPosition(FVector(LocalPt.X, LocalPt.Y, 0.0));
		FBuildPlacementRequest Req;
		Req.ParcelId = ParcelId;
		Req.AssetId = FloorAssetId;
		Req.ObjectId = TestObjectId;
		Req.RequestedTransform.Location = WorldPt;
		Req.RequestedTransform.Rotation = FRotator::ZeroRotator;
		Req.RequestedTransform.Scale3D = FVector::OneVector;

		FBuildPlacementQuery Query;
		Query.PlacementContext = Parcel->MakePlacementContext();
		Query.PlacementContext.World = World;
		Query.PlacementRequest = Req;
		Query.AssetDefinition = FloorDef;
		Query.World = World;
		if (APawn* ControlledPawn = GetPawn()) Query.IgnoredActors.Add(ControlledPawn);
		Query.PreviewTransform = FTransform(FRotator::ZeroRotator, WorldPt, FVector::OneVector);

		const FBuildPlacementValidationResult Validation = UHB_PlacementValidationLibrary::ValidatePlacement(Query);
		if (Validation.IsAllowed())
		{
			SelectedWorldPt = WorldPt;
			bFoundClearSpot = true;
			break;
		}
	}

	if (!bFoundClearSpot)
	{
		Client_ReceiveAdminLog(FString::Printf(
			TEXT("❌ CommandId 幂等重放测试失败: 地皮 [%s] 内未找到空旷合法的测试坐标"),
			*ParcelDef.DisplayName.ToString()));
		return;
	}

	UHB_BuildReplicationComponent* RepComp = Parcel->GetBuildReplicationComponent();
	const int32 InitialRev = RepComp ? RepComp->GetLayoutRevision() : 0;

	FHB_BuildCommandContext Ctx;
	Ctx.CommandId = FHB_BuildCommandId(FGuid::NewGuid());
	Ctx.CommandType = EHB_BuildCommandType::Place;
	Ctx.ParcelId = ParcelId;
	Ctx.ObjectId = TestObjectId;
	Ctx.AssetId = FloorAssetId;
	Ctx.RequestedTransform.Location = SelectedWorldPt;
	Ctx.RequestedTransform.Rotation = FRotator::ZeroRotator;
	Ctx.RequestedTransform.Scale3D = FVector::OneVector;
	Ctx.ClientRevision = InitialRev;

	const FHB_BuildCommandResult Res1 = Auth->ExecuteBuildCommand(Ctx, this);
	const FHB_BuildCommandResult Res2 = Auth->ExecuteBuildCommand(Ctx, this);

	int32 CleanupRev = 0;
	if (Res1.BuildResult.bSuccess)
	{
		Auth->TryRemovePlacedObject(ParcelId, TestObjectId, this, true, nullptr, &CleanupRev, false);
	}

	const bool bIdempotentPass = Res1.BuildResult.bSuccess && Res2.BuildResult.bSuccess && Res2.bFromCache && (Res1.ServerRevision == Res2.ServerRevision);
	Client_ReceiveAdminLog(FString::Printf(
		TEXT("%s CommandId 幂等重放测试 [地皮=%s, 坐标=(%.0f,%.0f)]: 首次=%s (Rev=%d) | 二次重放=%s (bFromCache=%s, Rev=%d)%s"),
		bIdempotentPass ? TEXT("🔁") : TEXT("❌"),
		*ParcelDef.DisplayName.ToString(),
		SelectedWorldPt.X,
		SelectedWorldPt.Y,
		Res1.BuildResult.bSuccess ? TEXT("成功") : TEXT("失败"),
		Res1.ServerRevision,
		Res2.BuildResult.bSuccess ? TEXT("成功") : TEXT("失败"),
		Res2.bFromCache ? TEXT("true") : TEXT("false"),
		Res2.ServerRevision,
		Res1.BuildResult.bSuccess ? TEXT("") : *FString::Printf(TEXT(" | 原因: %s"), *Res1.BuildResult.Message.ToString())));
}

bool AHB_DemoPlayerController::Server_AdminProbeRuntimeStateUpdate_Validate(
	const FParcelId& ParcelId,
	const FPlacedObjectId& ObjectId,
	const TArray<uint8>& Payload,
	const FString& TestLabel)
{
#if UE_BUILD_SHIPPING
	return false;
#else
	return ParcelId.IsValid()
		&& ObjectId.IsValid()
		&& Payload.Num() <= 8192
		&& TestLabel.Len() <= 128;
#endif
}

void AHB_DemoPlayerController::Server_AdminProbeRuntimeStateUpdate_Implementation(
	const FParcelId& ParcelId,
	const FPlacedObjectId& ObjectId,
	const TArray<uint8>& Payload,
	const FString& TestLabel)
{
	if (!IsDemoAdminAuthorized())
	{
		Client_ReceiveAdminLog(TEXT("🛡️ 拒绝执行：仅限单机/宿主机或已授权管理员可调用 Demo 管理命令"));
		return;
	}
	UHB_BuildAuthorityService* Auth = UHB_BuildAuthorityService::Get(this);
	if (!Auth)
	{
		Client_ReceiveAdminLog(FString::Printf(TEXT("❌ [%s] 服务端 Authority 不可用"), *TestLabel));
		return;
	}

	FBuildResult Result;
	if (Auth->IsExternalBuildEditLocked())
	{
		Result.bSuccess = false;
		Result.ValidationResult = EBuildValidationResult::Invalid;
		Result.Message = Auth->GetExternalBuildEditLockReasonText();
	}
	else
	{
		Result = Auth->TryApplyRuntimeStateUpdate(ParcelId, ObjectId, Payload, this);
	}

	Client_ReceiveAdminLog(FString::Printf(
		TEXT("%s [%s] 服务端实测结果: Success=%s | Validation=%d | Message=%s"),
		Result.bSuccess ? TEXT("✅") : TEXT("🛡️"),
		*TestLabel,
		Result.bSuccess ? TEXT("TRUE") : TEXT("FALSE (已按规则拦截)"),
		static_cast<int32>(Result.ValidationResult),
		*Result.Message.ToString()));
}

bool AHB_DemoPlayerController::Server_AdminViewAuditTrail_Validate()
{
#if UE_BUILD_SHIPPING
	return false;
#else
	return true;
#endif
}

void AHB_DemoPlayerController::Server_AdminViewAuditTrail_Implementation()
{
	if (!IsDemoAdminAuthorized())
	{
		Client_ReceiveAdminLog(TEXT("🛡️ 拒绝执行：仅限单机/宿主机或已授权管理员可调用 Demo 管理命令"));
		return;
	}
	UHB_BuildAuthorityService* Auth = UHB_BuildAuthorityService::Get(this);
	if (!Auth)
	{
		Client_ReceiveAdminLog(TEXT("❌ 服务端 UHB_BuildAuthorityService 不可用"));
		return;
	}

	const TArray<FHB_CommandAuditRecord>& Trail = Auth->GetCommandAuditTrail();
	FString Report = FString::Printf(TEXT("=== 服务端 Authority 命令审计流水 (共 %d 条) ==="), Trail.Num());
	for (int32 i = FMath::Max(0, Trail.Num() - 5); i < Trail.Num(); ++i)
	{
		const FHB_CommandAuditRecord& Rec = Trail[i];
		Report += FString::Printf(TEXT("\n#%d [%s] Type=%d Rev=%d Success=%s"),
			i, *Rec.InstigatorName, static_cast<int32>(Rec.CommandType), Rec.ServerRevision, Rec.bSuccess ? TEXT("TRUE") : TEXT("FALSE"));
	}
	Client_ReceiveAdminLog(Report);
}

bool AHB_DemoPlayerController::Server_RequestClientStateSync_Validate()
{
	return true;
}

void AHB_DemoPlayerController::Server_RequestClientStateSync_Implementation()
{
	if (!HasAuthority()) return;
	if (UWorld* World = GetWorld())
	{
		const double Now = World->GetTimeSeconds();
		if (Now - LastClientStateSyncTime < 0.25) return;
		LastClientStateSyncTime = Now;
	}
	PushAdapterSnapshotToClient();
	PushFarmingOverviewToClient();
}

void AHB_DemoPlayerController::Client_SyncAdapterState_Implementation(
	int32 InMoney,
	FGameplayTag InHeldTag,
	bool bInSimFull,
	bool bInSimRestricted,
	int32 InMaxSlots,
	const TArray<FGameplayTag>& InItemTags,
	const TArray<int32>& InItemCounts)
{
	if (HasAuthority()) return;
	if (TSharedPtr<FHB_DemoStatefulAdapter> Adapter = FHB_DemoStatefulAdapter::Get(this))
	{
		Adapter->ApplyClientSnapshot(this, InMoney, InHeldTag, bInSimFull, bInSimRestricted, InMaxSlots, InItemTags, InItemCounts);
	}
}

void AHB_DemoPlayerController::Client_SyncFarmingOverview_Implementation(
	int32 InDayIndex,
	EHBF_Season InSeason,
	int32 InWeatherVersion,
	int64 InWorldSeed)
{
	if (HasAuthority()) return;
	UWorld* World = GetWorld();
	if (!World) return;

	if (UHBF_FarmingSubsystem* FarmSub = World->GetSubsystem<UHBF_FarmingSubsystem>())
	{
		FHBF_TimeVersion TimeVer;
		TimeVer.DayIndex = InDayIndex;
		TimeVer.Season = InSeason;
		TimeVer.WeatherVersion = InWeatherVersion;
		FarmSub->SetLastProcessedTimeVersion(TimeVer);
		FarmSub->SetCurrentSeason(InSeason);
		FarmSub->SetFarmWorldSeed(InWorldSeed);
	}
}

void AHB_DemoPlayerController::Client_ReceiveAdminLog_Implementation(const FString& Message)
{
	if (!IsLocalController()) return;
	EnsureControlCenterWidgetCreated();
	if (ControlCenterWidgetInstance)
	{
		ControlCenterWidgetInstance->AppendLogMessage(Message);
	}
}

void AHB_DemoPlayerController::Client_EndBuildSession_Implementation()
{
	if (!IsLocalController()) return;
	if (ULocalPlayer* LP = GetLocalPlayer())
	{
		if (UHB_BuildModeSubsystem* BSub = LP->GetSubsystem<UHB_BuildModeSubsystem>())
		{
			if (BSub->IsBuildSessionActive()) BSub->EndBuildSession();
		}
	}
}
