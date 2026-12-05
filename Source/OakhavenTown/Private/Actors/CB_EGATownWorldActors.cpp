// Copyright @Cooker Dev

#include "Actors/CB_EGATownWorldActors.h"

#include "Components/EI_InteractableComponent.h"
#include "Components/EI_InteractorComponent.h"
#include "Components/GWM_MapPOIComponent.h"
#include "Components/GWM_MapPlayerProxyComponent.h"
#include "Components/OC_CodexNetworkComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/UDSC_HeatSourceComponent.h"
#include "Data/EGA_SkillDataAsset.h"
#include "Data/OC_CodexEntryData.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Framework/C_TownShowcaseGameMode.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Net/UnrealNetwork.h"
#include "Ports/CB_PlayerBridgeInterface.h"
#include "SmartObjectComponent.h"
#include "Subsystems/CB_EGATownDirectorWorldSubsystem.h"
#include "Subsystems/GWM_MapManagerSubsystem.h"
#include "Subsystems/OC_CodexSubsystem.h"
#include "Types/EGA_Tags.h"
#include "Types/GWM_Tags.h"

namespace
{
	APlayerController* ResolveTownActorPC(AActor* InteractorActor)
	{
		if (!IsValid(InteractorActor)) return nullptr;
		if (APlayerController* PC = Cast<APlayerController>(InteractorActor)) return PC;
		if (const APawn* Pawn = Cast<APawn>(InteractorActor)) return Cast<APlayerController>(Pawn->GetController());
		if (const APlayerState* PS = Cast<APlayerState>(InteractorActor)) return Cast<APlayerController>(PS->GetOwningController());
		return nullptr;
	}

	APlayerController* ResolveProxyOwningPC(UWorld* World, const UGWM_MapPlayerProxyComponent* Proxy)
	{
		if (!IsValid(Proxy)) return nullptr;
		AActor* ProxyOwner = Proxy->GetOwner();
		if (APlayerController* DirectPC = ResolveTownActorPC(ProxyOwner)) return DirectPC;

		if (!World || !IsValid(ProxyOwner)) return nullptr;
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			APlayerController* PC = It->Get();
			if (!IsValid(PC)) continue;
			if (PC->PlayerState == ProxyOwner || PC->GetPawn() == ProxyOwner) return PC;
		}
		return nullptr;
	}
}

// =================================================================================================
// ACB_EGATownWorkstationActor
// =================================================================================================

ACB_EGATownWorkstationActor::ACB_EGATownWorkstationActor()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	StationMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("StationMesh"));
	StationMesh->SetupAttachment(SceneRoot);

	SmartObjectComponent = CreateDefaultSubobject<USmartObjectComponent>(TEXT("SmartObjectComponent"));
	SmartObjectComponent->SetupAttachment(SceneRoot);

	HeatSourceComponent = CreateDefaultSubobject<UUDSC_HeatSourceComponent>(TEXT("HeatSourceComponent"));
	HeatSourceComponent->SetupAttachment(SceneRoot);

	MapPOIComponent = CreateDefaultSubobject<UGWM_MapPOIComponent>(TEXT("MapPOIComponent"));
	MapPOIComponent->POIType = GWM_Tags::Map::POI::Shop;
	MapPOIComponent->bIsStatic = true;
	MapPOIComponent->bCanFastTravel = true;
	MapPOIComponent->bShowOnMiniMap = true;
	MapPOIComponent->bShowWhenUnrevealed = true;

	InteractablePortTag = EGA_Tags::Interactable_WorkStation;
	StationLocationTag = EGA_Tags::Location_TownSquare;
}

void ACB_EGATownWorkstationActor::BeginPlay()
{
	// 在组件 BeginPlay 注册热源与地图 POI 之前先同步初始配置，防止误启动淋雨定时器或空 POIType 被拒
	if (IsValid(MapPOIComponent))
	{
		if (!MapPOIComponent->POIType.IsValid()) MapPOIComponent->POIType = GWM_Tags::Map::POI::Shop;
		if (MapPOIComponent->LocationName.IsEmpty() && !StationAnchorId.IsNone())
		{
			MapPOIComponent->LocationName = FText::FromName(StationAnchorId);
		}
	}

	if (HasAuthority() && IsValid(HeatSourceComponent))
	{
		HeatSourceComponent->SetHeatSourceEnabled(bEnableHeatSource);
	}

	Super::BeginPlay();
}

void ACB_EGATownWorkstationActor::GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const
{
	if (StationLocationTag.IsValid()) TagContainer.AddTag(StationLocationTag);
	if (InteractablePortTag.IsValid()) TagContainer.AddTag(InteractablePortTag);
}

bool ACB_EGATownWorkstationActor::OccupyStation(AActor* WorkerActor)
{
	if (!IsValid(WorkerActor)) return false;
	if (CurrentOccupant.IsValid() && CurrentOccupant.Get() != WorkerActor) return false;
	CurrentOccupant = WorkerActor;
	return true;
}

void ACB_EGATownWorkstationActor::VacateStation(AActor* WorkerActor)
{
	if (!IsValid(WorkerActor) || CurrentOccupant.Get() == WorkerActor)
	{
		CurrentOccupant.Reset();
	}
}

bool ACB_EGATownWorkstationActor::BeginWorkPostureAtStation(AActor* WorkerActor)
{
	return OccupyStation(WorkerActor);
}

void ACB_EGATownWorkstationActor::EndWorkPostureAtStation(AActor* WorkerActor)
{
	VacateStation(WorkerActor);
}

FGameplayTag ACB_EGATownWorkstationActor::GetStationSkillTag() const
{
	for (const UEGA_SkillDataAsset* Skill : StationSkills)
	{
		if (IsValid(Skill) && Skill->SkillTag.IsValid()) return Skill->SkillTag;
	}
	return FGameplayTag();
}

FTransform ACB_EGATownWorkstationActor::GetStationWorkTransform() const
{
	const FVector WorldPos = GetActorTransform().TransformPosition(WorkStandLocalOffset);
	const FRotator FacingRot = (GetActorLocation() - WorldPos).Rotation();
	return FTransform(FRotator(0.0f, FacingRot.Yaw, 0.0f), WorldPos);
}

FVector ACB_EGATownWorkstationActor::GetInteractionApproachLocation(const AActor* RequestingActor) const
{
	return GetStationWorkTransform().GetLocation();
}

bool ACB_EGATownWorkstationActor::CanInteractWithPort(
	const AActor* RequestingActor,
	FName ItemOrParamId,
	FString& OutBlockedReason) const
{
	if (bPortLocked)
	{
		OutBlockedReason = LockedFailureReason.IsEmpty() ? TEXT("Station_Locked") : LockedFailureReason;
		return false;
	}
	OutBlockedReason.Reset();
	return true;
}

bool ACB_EGATownWorkstationActor::ExecutePortInteraction(
	AActor* RequestingActor,
	FName ItemOrParamId,
	const FString& ExtraArgsJson,
	FString& OutFailureReason)
{
	if (!HasAuthority())
	{
		OutFailureReason = TEXT("NoAuthority");
		return false;
	}
	if (bPortLocked)
	{
		OutFailureReason = LockedFailureReason.IsEmpty() ? TEXT("Station_Locked") : LockedFailureReason;
		return false;
	}
	OutFailureReason.Reset();
	return true;
}

// =================================================================================================
// ACB_EGATownAnchorActor
// =================================================================================================

ACB_EGATownAnchorActor::ACB_EGATownAnchorActor()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	PlaqueMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PlaqueMesh"));
	PlaqueMesh->SetupAttachment(SceneRoot);

	InteractionSphere = CreateDefaultSubobject<USphereComponent>(TEXT("InteractionSphere"));
	InteractionSphere->SetupAttachment(SceneRoot);
	InteractionSphere->SetSphereRadius(140.0f);
	InteractionSphere->SetRelativeLocation(FVector(0.0f, 0.0f, 80.0f));
	InteractionSphere->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	InteractionSphere->SetCollisionResponseToAllChannels(ECR_Ignore);
	InteractionSphere->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);

	InspectInteractable = CreateDefaultSubobject<UEI_InteractableComponent>(TEXT("InspectInteractable"));
	InspectInteractable->SetupAttachment(SceneRoot);
	InspectInteractable->SetRelativeLocation(FVector(0.0f, 0.0f, 130.0f));
	InspectInteractable->InteractableData.DisplayText = NSLOCTEXT("OakhavenTown", "InspectLandmark", "查阅地标铭牌");
	InspectInteractable->InteractableData.TooltipText = NSLOCTEXT("OakhavenTown", "InspectLandmarkTip", "了解橡木港历史并收录至图鉴");
	InspectInteractable->InteractableData.InteractionType = EEI_InteractionType::EIT_Press;

	MapPOIComponent = CreateDefaultSubobject<UGWM_MapPOIComponent>(TEXT("MapPOIComponent"));
	MapPOIComponent->POIType = GWM_Tags::Map::POI::Town;
	MapPOIComponent->bIsStatic = true;
	MapPOIComponent->bCanFastTravel = true;
	MapPOIComponent->bCanTrack = true;
	MapPOIComponent->bShowOnMiniMap = true;
	MapPOIComponent->bShowWhenUnrevealed = true;

	LocationTag = EGA_Tags::Location_TownSquare;
}

void ACB_EGATownAnchorActor::BeginPlay()
{
	// 在组件 BeginPlay 注册 POI 之前赋值 POIType 与 LocationName
	if (IsValid(MapPOIComponent))
	{
		if (!MapPOIComponent->POIType.IsValid()) MapPOIComponent->POIType = GWM_Tags::Map::POI::Town;
		if (!LandmarkTitle.IsEmpty()) MapPOIComponent->LocationName = LandmarkTitle;
	}

	Super::BeginPlay();

	if (IsValid(InspectInteractable))
	{
		if (!bEnableInspectPlaque)
		{
			if (IsValid(InteractionSphere)) InteractionSphere->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			return;
		}
		if (HasAuthority() && !LandmarkTitle.IsEmpty())
		{
			InspectInteractable->SetDisplayText(FText::Format(
				NSLOCTEXT("OakhavenTown", "InspectNamedLandmark", "查阅：{0}"), LandmarkTitle));
		}
		InspectInteractable->OnInteract.AddUniqueDynamic(this, &ACB_EGATownAnchorActor::HandlePlaqueInteracted);
	}
}

void ACB_EGATownAnchorActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (IsValid(InspectInteractable))
	{
		InspectInteractable->OnInteract.RemoveDynamic(this, &ACB_EGATownAnchorActor::HandlePlaqueInteracted);
	}
	Super::EndPlay(EndPlayReason);
}

void ACB_EGATownAnchorActor::GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const
{
	if (LocationTag.IsValid()) TagContainer.AddTag(LocationTag);
}

bool ACB_EGATownAnchorActor::IsEntryUnlocked_Implementation() const
{
	if (!IsValid(LandmarkCodexEntry) || !LandmarkCodexEntry->EntryTag.IsValid()) return false;
	const UWorld* World = GetWorld();
	const UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	const UOC_CodexSubsystem* CodexSub = GI ? GI->GetSubsystem<UOC_CodexSubsystem>() : nullptr;
	return IsValid(CodexSub) && CodexSub->IsEntryUnlocked(LandmarkCodexEntry->EntryTag);
}

void ACB_EGATownAnchorActor::HandlePlaqueInteracted(
	UEI_InteractorComponent* Interactor,
	UEI_InteractableComponent* Interactable,
	bool bIsLocal)
{
	if (bIsLocal || !HasAuthority() || !IsValid(Interactor)) return;

	AActor* InteractorActor = Interactor->GetOwner();
	APlayerController* PC = ResolveTownActorPC(InteractorActor);
	if (!IsValid(PC)) return;

	if (UOC_CodexNetworkComponent* CodexNet = PC->FindComponentByClass<UOC_CodexNetworkComponent>())
	{
		CodexNet->NotifyActorInteracted(this);
	}

	if (!LandmarkLoreSummary.IsEmpty())
	{
		if (ICB_PlayerBridgeInterface* BridgePC = Cast<ICB_PlayerBridgeInterface>(PC))
		{
			BridgePC->ReceiveBridgeInfoMessage(LandmarkLoreSummary);
		}
	}
}

// =================================================================================================
// ACB_TownShowcaseBootstrapActor
// =================================================================================================

ACB_TownShowcaseBootstrapActor::ACB_TownShowcaseBootstrapActor()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	bAlwaysRelevant = true;
}

void ACB_TownShowcaseBootstrapActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ACB_TownShowcaseBootstrapActor, ReplicatedShowcaseTownDayRealSeconds);
	DOREPLIFETIME(ACB_TownShowcaseBootstrapActor, ReplicatedShowcaseStartTimeOfDay);
}

void ACB_TownShowcaseBootstrapActor::BeginPlay()
{
	Super::BeginPlay();

	UWorld* World = GetWorld();
	if (!World) return;

	if (HasAuthority())
	{
		if (const AC_TownShowcaseGameMode* ShowcaseGM = World->GetAuthGameMode<AC_TownShowcaseGameMode>())
		{
			ReplicatedShowcaseTownDayRealSeconds = ShowcaseGM->GetShowcaseTownDayRealSeconds();
			ReplicatedShowcaseStartTimeOfDay = ShowcaseGM->GetShowcaseStartTimeOfDay();
		}
	}

	// 在服务端与远端客户端同时持有引用计数展示配置覆写，彻底消除远端客户端与服务器配置脱节
	ShowcaseConfigToken = AC_TownShowcaseGameMode::AcquireShowcaseConfigOverride(
		ReplicatedShowcaseStartTimeOfDay,
		ReplicatedShowcaseTownDayRealSeconds,
		false);

	if (UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>())
	{
		if (IsValid(TownMapDataAsset))
		{
			MapSub->SetMapDataAsset(TownMapDataAsset);
		}
	}

	if (HasAuthority())
	{
		BindAllExistingPlayerProxies();

		PostLoginHandle = FGameModeEvents::GameModePostLoginEvent.AddUObject(
			this, &ACB_TownShowcaseBootstrapActor::HandlePlayerPostLogin);
		ActorSpawnedHandle = World->AddOnActorSpawnedHandler(
			FOnActorSpawned::FDelegate::CreateUObject(this, &ACB_TownShowcaseBootstrapActor::HandleActorSpawned));

		if (UCB_EGATownDirectorWorldSubsystem* Director = UCB_EGATownDirectorWorldSubsystem::Get(this))
		{
			Director->EnsureBackendReady(bAutoMountOfflineScenarioSimFallback);
		}
	}
}

void ACB_TownShowcaseBootstrapActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (PostLoginHandle.IsValid())
	{
		FGameModeEvents::GameModePostLoginEvent.Remove(PostLoginHandle);
		PostLoginHandle.Reset();
	}

	if (ActorSpawnedHandle.IsValid())
	{
		if (UWorld* World = GetWorld())
		{
			World->RemoveOnActorSpawnedHandler(ActorSpawnedHandle);
		}
		ActorSpawnedHandle.Reset();
	}

	for (const TPair<TWeakObjectPtr<UGWM_MapPlayerProxyComponent>, FDelegateHandle>& Entry : BoundProxyRegionHandles)
	{
		if (UGWM_MapPlayerProxyComponent* Proxy = Entry.Key.Get(); IsValid(Proxy) && Entry.Value.IsValid())
		{
			Proxy->OnRegionUnlockedForOwnerNative.Remove(Entry.Value);
		}
	}
	BoundProxyRegionHandles.Reset();

	AC_TownShowcaseGameMode::ReleaseShowcaseConfigOverride(ShowcaseConfigToken);
	Super::EndPlay(EndPlayReason);
}

void ACB_TownShowcaseBootstrapActor::OnRep_ShowcaseTimeConfig()
{
	if (ShowcaseConfigToken == 0)
	{
		ShowcaseConfigToken = AC_TownShowcaseGameMode::AcquireShowcaseConfigOverride(
			ReplicatedShowcaseStartTimeOfDay,
			ReplicatedShowcaseTownDayRealSeconds,
			true);
		return;
	}

	// 无闪烁刷新当前持有的展示时间配置覆写（引用计数 +1 后立即 -1，不触发回滚）
	uint64 RefreshToken = AC_TownShowcaseGameMode::AcquireShowcaseConfigOverride(
		ReplicatedShowcaseStartTimeOfDay,
		ReplicatedShowcaseTownDayRealSeconds,
		true);
	AC_TownShowcaseGameMode::ReleaseShowcaseConfigOverride(RefreshToken);
}

void ACB_TownShowcaseBootstrapActor::BindAllExistingPlayerProxies()
{
	UWorld* World = GetWorld();
	if (!World || !HasAuthority()) return;

	if (UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>())
	{
		for (UGWM_MapPlayerProxyComponent* Proxy : MapSub->GetAllPlayerProxies())
		{
			TryBindPlayerProxy(Proxy);
		}
	}

	if (const AGameStateBase* GS = World->GetGameState())
	{
		for (APlayerState* PS : GS->PlayerArray)
		{
			TryBindPlayerProxyForActor(PS);
		}
	}

	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		if (APlayerController* PC = It->Get())
		{
			TryBindPlayerProxyForActor(PC->PlayerState);
			TryBindPlayerProxyForActor(PC->GetPawn());
		}
	}
}

void ACB_TownShowcaseBootstrapActor::TryBindPlayerProxyForActor(AActor* CandidateActor)
{
	if (!IsValid(CandidateActor)) return;
	if (UGWM_MapPlayerProxyComponent* Proxy = CandidateActor->FindComponentByClass<UGWM_MapPlayerProxyComponent>())
	{
		TryBindPlayerProxy(Proxy);
	}
}

void ACB_TownShowcaseBootstrapActor::TryBindPlayerProxy(UGWM_MapPlayerProxyComponent* Proxy)
{
	if (!HasAuthority() || !IsValid(Proxy)) return;

	const TWeakObjectPtr<UGWM_MapPlayerProxyComponent> WeakProxy(Proxy);
	if (BoundProxyRegionHandles.Contains(WeakProxy)) return;

	const FDelegateHandle Handle = Proxy->OnRegionUnlockedForOwnerNative.AddUObject(
		this,
		&ACB_TownShowcaseBootstrapActor::HandlePlayerRegionUnlocked,
		WeakProxy);
	BoundProxyRegionHandles.Add(WeakProxy, Handle);
}

void ACB_TownShowcaseBootstrapActor::HandlePlayerPostLogin(AGameModeBase* GameMode, APlayerController* NewPlayer)
{
	if (!HasAuthority() || !IsValid(NewPlayer) || NewPlayer->GetWorld() != GetWorld()) return;
	TryBindPlayerProxyForActor(NewPlayer->PlayerState);
	TryBindPlayerProxyForActor(NewPlayer->GetPawn());
}

void ACB_TownShowcaseBootstrapActor::HandleActorSpawned(AActor* SpawnedActor)
{
	if (!HasAuthority() || !IsValid(SpawnedActor)) return;
	if (SpawnedActor->IsA<APlayerState>() || SpawnedActor->IsA<APawn>())
	{
		TryBindPlayerProxyForActor(SpawnedActor);
	}
}

void ACB_TownShowcaseBootstrapActor::HandlePlayerRegionUnlocked(
	FGameplayTag RegionTag,
	TWeakObjectPtr<UGWM_MapPlayerProxyComponent> WeakProxy)
{
	if (!HasAuthority() || !RegionTag.IsValid()) return;

	const FGameplayTag* CodexTagPtr = RegionToCodexUnlockMap.Find(RegionTag);
	if (!CodexTagPtr || !CodexTagPtr->IsValid()) return;

	UGWM_MapPlayerProxyComponent* Proxy = WeakProxy.Get();
	if (!IsValid(Proxy)) return;

	APlayerController* OwningPC = ResolveProxyOwningPC(GetWorld(), Proxy);
	if (!IsValid(OwningPC)) return;

	if (UOC_CodexNetworkComponent* CodexNet = OwningPC->FindComponentByClass<UOC_CodexNetworkComponent>())
	{
		CodexNet->ServerUnlockEntry(*CodexTagPtr);
	}
}
