// Copyright @Cooker Dev

#include "Actors/MGC_Arcade.h"

#include "Actors/MGC_FloorGameMode.h"
#include "Settings/MGC_DeveloperSettings.h"
#include "Settings/MGC_MinigameSettings.h"
#include "Components/ActorComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"
#include "UObject/Package.h"

AMGC_Arcade::AMGC_Arcade()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;

	Cabinet = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Cabinet"));
	SetRootComponent(Cabinet);
	Cabinet->SetCollisionProfileName(TEXT("BlockAllDynamic"));

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMesh(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (CubeMesh.Succeeded()) Cabinet->SetStaticMesh(CubeMesh.Object);
	Cabinet->SetWorldScale3D(FVector(1.0f, 0.8f, 1.8f));
	InteractionTraceChannel = UMGC_MinigameSettings::ResolveInteractableTraceChannel();
	Cabinet->SetCollisionResponseToChannel(InteractionTraceChannel, ECR_Block);

	InteractionZone = CreateDefaultSubobject<USphereComponent>(TEXT("InteractionZone"));
	InteractionZone->SetupAttachment(Cabinet);
	InteractionZone->SetAbsolute(false, false, true);
	InteractionZone->SetSphereRadius(InteractionRadius);
	InteractionZone->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	InteractionZone->SetCollisionObjectType(ECC_WorldDynamic);
	InteractionZone->SetCollisionResponseToAllChannels(ECR_Ignore);
	InteractionZone->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	InteractionZone->SetGenerateOverlapEvents(true);

	UClass* InteractableClass = UMGC_MinigameSettings::ResolveEIInteractableClass();
	Interaction = Cast<USceneComponent>(
		CreateDefaultSubobject(
			TEXT("Interaction"),
			USceneComponent::StaticClass(),
			InteractableClass ? InteractableClass : USceneComponent::StaticClass(),
			/*bIsRequired=*/true,
			/*bIsTransient=*/false));
	if (Interaction)
	{
		Interaction->SetupAttachment(Cabinet);
		Interaction->SetRelativeLocation(FVector(0.f, 0.f, 60.f));
		ConfigureInteractionComponent();
	}

	TargetGameMode = AMGC_FloorGameMode::StaticClass();
}

void AMGC_Arcade::ConfigureInteractionComponent()
{
	UMGC_MinigameSettings::ConfigureEIInteractable(Interaction, PromptText, 0, 0.f);
}

void AMGC_Arcade::PostInitializeComponents()
{
	Super::PostInitializeComponents();
	UMGC_MinigameSettings::UpgradeEIInteractableIfNeeded(this, Interaction, Cabinet, FVector(0.f, 0.f, 60.f), PromptText, 0, 0.f);
}

void AMGC_Arcade::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	if (InteractionZone) InteractionZone->SetSphereRadius(InteractionRadius);
	ConfigureInteractionComponent();
}

void AMGC_Arcade::BeginPlay()
{
	Super::BeginPlay();

	if (Interaction)
	{
		ConfigureInteractionComponent();
		UMGC_MinigameSettings::BindEIOnInteractDelegate(this, Interaction, TEXT("HandleArcadeInteract"));
	}

	if (InteractionZone)
	{
		InteractionZone->OnComponentBeginOverlap.AddDynamic(this, &AMGC_Arcade::OnZoneBeginOverlap);
		InteractionZone->OnComponentEndOverlap.AddDynamic(this, &AMGC_Arcade::OnZoneEndOverlap);
	}
}

void AMGC_Arcade::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(AutoEnterTimerHandle);
	}
	OverlappingPawns.Empty();
	Super::EndPlay(EndPlayReason);
}

void AMGC_Arcade::OnZoneBeginOverlap(UPrimitiveComponent*, AActor* Other, UPrimitiveComponent*, int32, bool, const FHitResult&)
{
	if (!HasAuthority() || !IsValid(Other)) return;

	const FMGC_FeatureConfig& FeatureCfg = UMGC_DeveloperSettings::GetActiveConfig();
	if (!FeatureCfg.bEnableArcadeEntry || !FeatureCfg.bEnableArcadeAutoEnterZone) return;

	APawn* Pawn = Cast<APawn>(Other);
	if (!Pawn || !Pawn->IsPlayerControlled()) return;

	for (auto It = OverlappingPawns.CreateIterator(); It; ++It)
	{
		if (!It->IsValid()) It.RemoveCurrent();
	}
	OverlappingPawns.Add(Pawn);

	if (OverlappingPawns.Num() > 0 && !GetWorldTimerManager().IsTimerActive(AutoEnterTimerHandle))
	{
		const float EffectiveDelay = FMath::Max(AutoEnterDelaySeconds * FMath::Max(FeatureCfg.ArcadeAutoEnterDelayScale, 0.05f), 0.05f);
		UE_LOG(LogTemp, Log, TEXT("[MGC][Arcade] 玩家进入感应区，%.1f 秒后自动开机"), EffectiveDelay);
		GetWorldTimerManager().SetTimer(AutoEnterTimerHandle, this, &AMGC_Arcade::HandleAutoEnterTimeout, EffectiveDelay, false);
	}
}

void AMGC_Arcade::OnZoneEndOverlap(UPrimitiveComponent*, AActor* Other, UPrimitiveComponent*, int32)
{
	if (!HasAuthority()) return;

	if (APawn* LeavingPawn = Cast<APawn>(Other))
	{
		OverlappingPawns.Remove(LeavingPawn);
	}
	for (auto It = OverlappingPawns.CreateIterator(); It; ++It)
	{
		if (!It->IsValid() || !(*It)->IsPlayerControlled()) It.RemoveCurrent();
	}

	if (OverlappingPawns.IsEmpty())
	{
		if (GetWorldTimerManager().IsTimerActive(AutoEnterTimerHandle))
		{
			UE_LOG(LogTemp, Log, TEXT("[MGC][Arcade] 玩家离开感应区，取消自动开机"));
			GetWorldTimerManager().ClearTimer(AutoEnterTimerHandle);
		}
	}
}

void AMGC_Arcade::HandleAutoEnterTimeout()
{
	OverlappingPawns.Empty();
	UE_LOG(LogTemp, Log, TEXT("[MGC][Arcade] 感应确认完成，自动开机"));
	StartTravelToMiniGame();
}

FString AMGC_Arcade::GetTravelURL() const
{
	FString URL = TargetMapPath;

	if (TargetGameMode)
	{
		URL += FString::Printf(TEXT("?game=%s"), *TargetGameMode->GetPathName());
	}

	URL += TEXT("?MGCStart=1");

	if (bCarryPlayerCount)
	{
		int32 NumPlayers = 1;
		if (AGameModeBase* GameMode = GetWorld() ? GetWorld()->GetAuthGameMode() : nullptr)
		{
			NumPlayers = FMath::Max(GameMode->GetNumPlayers(), 1);
		}
		URL += FString::Printf(TEXT("?MGCPlayers=%d"), NumPlayers);
	}

	if (!TravelExtraOptions.IsEmpty())
	{
		URL += TravelExtraOptions.StartsWith(TEXT("?")) ? TravelExtraOptions : TEXT("?") + TravelExtraOptions;
	}

	if (const UWorld* World = GetWorld())
	{
		if (const UPackage* Pkg = World->GetOutermost())
		{
			const FString RawPkgName = Pkg->GetName();
			if (RawPkgName.StartsWith(TEXT("/")) &&
				!RawPkgName.StartsWith(TEXT("/Engine/Transient")) &&
				!RawPkgName.StartsWith(TEXT("/Temp/")) &&
				!URL.Contains(TEXT("MGCReturn=")))
			{
				const FString CleanMapPath = UWorld::RemovePIEPrefix(RawPkgName);
				if (!CleanMapPath.IsEmpty()) URL += FString::Printf(TEXT("?MGCReturn=%s"), *CleanMapPath);
			}
		}
	}

	return URL;
}

void AMGC_Arcade::HandleArcadeInteract(UActorComponent* Interactor, USceneComponent* Interactable, bool bIsLocal)
{
	(void)Interactor;
	(void)Interactable;
	if (bIsLocal || !HasAuthority()) return;
	StartTravelToMiniGame();
}

void AMGC_Arcade::StartTravelToMiniGame()
{
	if (!HasAuthority() || bTravelStarted) return;
	if (!UMGC_DeveloperSettings::GetActiveConfig().bEnableArcadeEntry) return;
	bTravelStarted = true;
	GetWorldTimerManager().ClearTimer(AutoEnterTimerHandle);

	const FString TravelURL = GetTravelURL();
	UE_LOG(LogTemp, Log, TEXT("[MGC][Arcade] 触发开始小游戏：%s"), *TravelURL);
	if (!GetWorld()->ServerTravel(TravelURL))
	{
		bTravelStarted = false;
		UE_LOG(LogTemp, Warning, TEXT("[MGC][Arcade] ServerTravel 失败，已回滚 bTravelStarted 允许重试：%s"), *TravelURL);
	}
}
