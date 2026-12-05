// Copyright (c) 2026 Cooker. All Rights Reserved.

#include "Actors/UDSC_LevelArenaBuilder.h"
#include "Framework/UDSC_LevelGameMode.h"
#include "Components/StaticMeshComponent.h"
#include "Subsystems/UDSC_ControlSubsystem.h"
#include "Engine/DirectionalLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/WorldSettings.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#if WITH_EDITOR
#include "Engine/Engine.h"
#include "Engine/Level.h"
#include "HAL/FileManager.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "UObject/Linker.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#endif

AUDSC_LevelArenaBuilder::AUDSC_LevelArenaBuilder()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	bAlwaysRelevant = true;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);
}

void AUDSC_LevelArenaBuilder::BeginPlay()
{
	Super::BeginPlay();

	if (bAutoBuildOnBeginPlay)
	{
		BuildStaticArenaGeometry();
		if (HasAuthority() && !bAuthorityExhibitsBuilt)
		{
			BuildAuthorityInteractiveActors();
		}
	}
}

int32 AUDSC_LevelArenaBuilder::GetSpawnedActorCount() const
{
	int32 ValidCount = 0;
	for (const TObjectPtr<AActor>& Act : AllSpawnedActors)
	{
		if (IsValid(Act)) ValidCount++;
	}
	return ValidCount;
}

FVector AUDSC_LevelArenaBuilder::GetZoneCenter(int32 ZoneIndex)
{
	switch (ZoneIndex)
	{
	case 0: return FVector(0.0f, 0.0f, 0.0f);
	case 1: return FVector(3400.0f, -2400.0f, 0.0f);
	case 2: return FVector(3400.0f, 0.0f, 0.0f);
	case 3: return FVector(3400.0f, 2400.0f, 0.0f);
	case 4: return FVector(0.0f, 3400.0f, 0.0f);
	case 5: return FVector(-3400.0f, 2400.0f, 0.0f);
	case 6: return FVector(-3400.0f, 0.0f, 0.0f);
	case 7: return FVector(-3400.0f, -2400.0f, 0.0f);
	case 8:
	default: return FVector(0.0f, -3400.0f, 1447.5f);
	}
}

FTransform AUDSC_LevelArenaBuilder::GetZoneTeleportTransform(int32 ZoneIndex, FString& OutLabelZh, FString& OutLabelEn)
{
	switch (ZoneIndex)
	{
	case 0:
		OutLabelZh = TEXT("展区 0: 中央总控与天象中心");
		OutLabelEn = TEXT("Zone 0: Central Command Hub");
		return FTransform(FRotator(0.0f, 0.0f, 0.0f), FVector(-220.0f, 0.0f, 120.0f));
	case 1:
		OutLabelZh = TEXT("展区 1: 4种日历模式与闰年排程实验室");
		OutLabelEn = TEXT("Zone 1: 4 Calendar Modes & Leap Year Lab");
		return FTransform(FRotator(0.0f, 0.0f, 0.0f), FVector(2850.0f, -2400.0f, 120.0f));
	case 2:
		OutLabelZh = TEXT("展区 2: 权威时钟窗、多源暂停锁与整点追赶台");
		OutLabelEn = TEXT("Zone 2: Clock Window, Pause Tokens & Deadline Lab");
		return FTransform(FRotator(0.0f, 0.0f, 0.0f), FVector(2850.0f, 0.0f, 120.0f));
	case 3:
		OutLabelZh = TEXT("展区 3: 三源气候概率引擎与马尔可夫链实验室");
		OutLabelEn = TEXT("Zone 3: 3-Mode Climate & Markov Continuity Lab");
		return FTransform(FRotator(0.0f, 0.0f, 0.0f), FVector(2850.0f, 2400.0f, 120.0f));
	case 4:
		OutLabelZh = TEXT("展区 4: 二级视觉配置与冲突光源接管测试台");
		OutLabelEn = TEXT("Zone 4: SkyWeatherProfile & Conflicting Light Lab");
		return FTransform(FRotator(0.0f, 90.0f, 0.0f), FVector(0.0f, 2850.0f, 120.0f));
	case 5:
		OutLabelZh = TEXT("展区 5: 局部遮挡传感器、淋雨农田与镜头热反馈馆");
		OutLabelEn = TEXT("Zone 5: Local Sensor, Shelter, Crop & Thermal Lab");
		return FTransform(FRotator(0.0f, 180.0f, 0.0f), FVector(-2850.0f, 2400.0f, 120.0f));
	case 6:
		OutLabelZh = TEXT("展区 6: 画质分级缩放与光敏防闪无障碍实验室");
		OutLabelEn = TEXT("Zone 6: Scalability Presets & Photosensitive Lab");
		return FTransform(FRotator(0.0f, 180.0f, 0.0f), FVector(-2850.0f, 0.0f, 120.0f));
	case 7:
		OutLabelZh = TEXT("展区 7: 半途过渡无损存档与 9项压测中心");
		OutLabelEn = TEXT("Zone 7: Mid-Transition Save/Restore & QA Stress Lab");
		return FTransform(FRotator(0.0f, 180.0f, 0.0f), FVector(-2850.0f, -2400.0f, 120.0f));
	case 8:
	default:
		OutLabelZh = TEXT("展区 8: 高空天象与日月星辰全景近距观测台");
		OutLabelEn = TEXT("Zone 8: High-Altitude Solar & Celestial Observatory");
		return FTransform(FRotator(0.0f, 90.0f, 0.0f), FVector(0.0f, -3400.0f, 1580.0f));
	}
}

void AUDSC_LevelArenaBuilder::ClearShowcaseArena()
{
	for (TObjectPtr<AActor>& Act : AllSpawnedActors)
	{
		if (IsValid(Act)) Act->Destroy();
	}

	if (UWorld* World = GetWorld())
	{
		auto DestroyAllOfType = [World](UClass* ActorClass)
		{
			TArray<AActor*> ToDestroy;
			for (TActorIterator<AActor> It(World, ActorClass); It; ++It)
			{
				if (IsValid(*It)) ToDestroy.Add(*It);
			}
			for (AActor* Act : ToDestroy)
			{
				if (IsValid(Act)) Act->Destroy();
			}
		};

		DestroyAllOfType(AUDSC_LevelInteractPedestal::StaticClass());
		DestroyAllOfType(AUDSC_LevelSignboard::StaticClass());
		DestroyAllOfType(AUDSC_LevelTeleportPillar::StaticClass());
		DestroyAllOfType(AUDSC_LevelCalendarForecastActor::StaticClass());
		DestroyAllOfType(AUDSC_LevelBedExhibitActor::StaticClass());
		DestroyAllOfType(AUDSC_LevelClockEventTower::StaticClass());
		DestroyAllOfType(AUDSC_LevelShelterPavilion::StaticClass());
		DestroyAllOfType(AUDSC_LevelCropPlotActor::StaticClass());
		DestroyAllOfType(AUDSC_LevelThermalPadActor::StaticClass());
		DestroyAllOfType(AUDSC_LevelFireBrazierActor::StaticClass());
		DestroyAllOfType(AUDSC_LevelMockEnvironmentActor::StaticClass());

		TArray<AActor*> TaggedToDestroy;
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			AActor* Candidate = *It;
			if (!IsValid(Candidate) || Candidate == this) continue;
			bool bShouldDestroy = Candidate->ActorHasTag(FName(TEXT("UDSC_ArenaExhibit")))
				|| Candidate->ActorHasTag(FName(TEXT("UDSC_ArenaFloor")))
				|| Candidate->ActorHasTag(FName(TEXT("UDSC_MainFloor")))
				|| Candidate->ActorHasTag(FName(TEXT("UDSC_ObservatoryDeck")));
			if (!bShouldDestroy)
			{
				for (const FName& Tag : Candidate->Tags)
				{
					const FString TagStr = Tag.ToString();
					if (TagStr.StartsWith(TEXT("UDSC_Zone")) || TagStr.StartsWith(TEXT("UDSC_Walkway_")))
					{
						bShouldDestroy = true;
						break;
					}
				}
			}
			if (bShouldDestroy)
			{
				TaggedToDestroy.Add(Candidate);
			}
		}
		for (AActor* Act : TaggedToDestroy)
		{
			if (IsValid(Act)) Act->Destroy();
		}
	}

	AllSpawnedActors.Empty();
	SpawnedPedestals.Empty();
	SpawnedSignboards.Empty();
	SpawnedTeleportPillars.Empty();
	SpawnedForecastBoards.Empty();
	SpawnedBeds.Empty();
	SpawnedPlayerStarts.Empty();
	SpawnedShelterPavilion = nullptr;
	SpawnedClockTower = nullptr;
	SpawnedMockEnvironmentRig = nullptr;
	SpawnedCropPlot = nullptr;
	SpawnedFrostPad = nullptr;
	SpawnedHeatPad = nullptr;
	SpawnedOutdoorBrazier = nullptr;
	SpawnedShelteredBrazier = nullptr;
	bStaticGeometryBuilt = false;
	bAuthorityExhibitsBuilt = false;
}

void AUDSC_LevelArenaBuilder::RefreshArenaLanguage(bool bUseChinese)
{
	RefreshWorldArenaLanguage(GetWorld(), bUseChinese);
}

void AUDSC_LevelArenaBuilder::RefreshWorldArenaLanguage(UWorld* World, bool bUseChinese)
{
	if (!World) return;

	for (TActorIterator<AUDSC_LevelInteractPedestal> It(World); It; ++It)
	{
		if (IsValid(*It)) It->RefreshDisplayLanguage(bUseChinese);
	}
	for (TActorIterator<AUDSC_LevelSignboard> It(World); It; ++It)
	{
		if (IsValid(*It)) It->RefreshDisplayLanguage(bUseChinese);
	}
	for (TActorIterator<AUDSC_LevelTeleportPillar> It(World); It; ++It)
	{
		if (IsValid(*It)) It->RefreshDisplayLanguage(bUseChinese);
	}
	for (TActorIterator<AUDSC_LevelCalendarForecastActor> It(World); It; ++It)
	{
		if (IsValid(*It)) It->RefreshBoardSummary(bUseChinese);
	}
	for (TActorIterator<AUDSC_LevelBedExhibitActor> It(World); It; ++It)
	{
		if (IsValid(*It)) It->RefreshDisplayLanguage(bUseChinese);
	}
	for (TActorIterator<AUDSC_LevelClockEventTower> It(World); It; ++It)
	{
		if (IsValid(*It)) It->RefreshDisplayLanguage(bUseChinese);
	}
	for (TActorIterator<AUDSC_LevelShelterPavilion> It(World); It; ++It)
	{
		if (IsValid(*It)) It->RefreshDisplayLanguage(bUseChinese);
	}
	for (TActorIterator<AUDSC_LevelCropPlotActor> It(World); It; ++It)
	{
		if (IsValid(*It)) It->RefreshDisplayLanguage(bUseChinese);
	}
	for (TActorIterator<AUDSC_LevelThermalPadActor> It(World); It; ++It)
	{
		if (IsValid(*It)) It->RefreshDisplayLanguage(bUseChinese);
	}
	for (TActorIterator<AUDSC_LevelFireBrazierActor> It(World); It; ++It)
	{
		if (IsValid(*It)) It->RefreshDisplayLanguage(bUseChinese);
	}
	for (TActorIterator<AUDSC_LevelMockEnvironmentActor> It(World); It; ++It)
	{
		if (IsValid(*It)) It->RefreshReadout(bUseChinese);
	}
}

AActor* AUDSC_LevelArenaBuilder::SpawnFloorBlock(
	const FName& NameTag,
	const FVector& Location,
	const FVector& Scale3D,
	const FLinearColor& Color)
{
	UWorld* World = GetWorld();
	if (!World) return nullptr;

	for (TActorIterator<AActor> It(World); It; ++It)
	{
		AActor* Existing = *It;
		if (!IsValid(Existing) || !Existing->ActorHasTag(NameTag)) continue;
		Existing->Tags.AddUnique(FName(TEXT("UDSC_ArenaFloor")));
		Existing->SetActorLocation(Location);
		if (UStaticMeshComponent* ExistingMesh = Existing->FindComponentByClass<UStaticMeshComponent>())
		{
			ExistingMesh->SetWorldLocation(Location);
			ExistingMesh->SetWorldScale3D(Scale3D);
			ExistingMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			ExistingMesh->SetCollisionResponseToAllChannels(ECR_Block);
			if (World->IsGameWorld() && !Cast<UMaterialInstanceDynamic>(ExistingMesh->GetMaterial(0)))
			{
				if (UMaterialInterface* BaseMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")))
				{
					if (UMaterialInstanceDynamic* MID = ExistingMesh->CreateAndSetMaterialInstanceDynamicFromMaterial(0, BaseMat))
					{
						MID->SetVectorParameterValue(TEXT("Color"), Color);
						MID->SetVectorParameterValue(TEXT("BaseColor"), Color);
					}
				}
			}
		}
		AllSpawnedActors.AddUnique(Existing);
		return Existing;
	}

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	AActor* FloorActor = World->SpawnActor<AActor>(AActor::StaticClass(), Location, FRotator::ZeroRotator, Params);
	if (!FloorActor) return nullptr;

	FloorActor->Tags.Add(NameTag);
	FloorActor->Tags.Add(FName(TEXT("UDSC_ArenaFloor")));
	FloorActor->Tags.Add(FName(TEXT("UDSC_KeepEnvironment")));
	UStaticMeshComponent* MeshComp = NewObject<UStaticMeshComponent>(FloorActor, TEXT("FloorMeshComp"));
	FloorActor->SetRootComponent(MeshComp);
	FloorActor->AddInstanceComponent(MeshComp);
	MeshComp->SetMobility(EComponentMobility::Movable);
	MeshComp->SetWorldLocation(Location);
	MeshComp->SetWorldScale3D(Scale3D);
	MeshComp->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	MeshComp->SetCollisionResponseToAllChannels(ECR_Block);

	if (UStaticMesh* CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")))
	{
		MeshComp->SetStaticMesh(CubeMesh);
	}
	if (UMaterialInterface* BaseMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")))
	{
		if (World->IsGameWorld())
		{
			if (UMaterialInstanceDynamic* MID = MeshComp->CreateAndSetMaterialInstanceDynamicFromMaterial(0, BaseMat))
			{
				MID->SetVectorParameterValue(TEXT("Color"), Color);
				MID->SetVectorParameterValue(TEXT("BaseColor"), Color);
			}
		}
		else
		{
			MeshComp->SetMaterial(0, BaseMat);
		}
	}

	MeshComp->RegisterComponent();
	AllSpawnedActors.Add(FloorActor);
	return FloorActor;
}

void AUDSC_LevelArenaBuilder::EnsureSpacedPlayerStarts()
{
	UWorld* World = GetWorld();
	if (!World) return;

	static const FVector StartLocations[4] = {
		FVector(-250.0f, -180.0f, 120.0f),
		FVector(-250.0f,  180.0f, 120.0f),
		FVector(-450.0f, -180.0f, 120.0f),
		FVector(-450.0f,  180.0f, 120.0f)
	};
	static const FName StartTags[4] = {
		FName(TEXT("UDSC_Start_0")),
		FName(TEXT("UDSC_Start_1")),
		FName(TEXT("UDSC_Start_2")),
		FName(TEXT("UDSC_Start_3"))
	};

	APlayerStart* UntaggedLegacyStart = nullptr;
	for (TActorIterator<APlayerStart> It(World); It; ++It)
	{
		APlayerStart* PS = *It;
		if (!IsValid(PS)) continue;
		if (PS->PlayerStartTag.IsNone())
		{
			UntaggedLegacyStart = PS;
			break;
		}
	}

	SpawnedPlayerStarts.Reset();
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	for (int32 Index = 0; Index < 4; ++Index)
	{
		APlayerStart* FoundStart = nullptr;
		for (TActorIterator<APlayerStart> It(World); It; ++It)
		{
			APlayerStart* PS = *It;
			if (IsValid(PS) && (PS->PlayerStartTag == StartTags[Index] || PS->ActorHasTag(StartTags[Index])))
			{
				FoundStart = PS;
				break;
			}
		}

		if (!FoundStart && Index == 0 && IsValid(UntaggedLegacyStart))
		{
			FoundStart = UntaggedLegacyStart;
			UntaggedLegacyStart = nullptr;
		}

		if (!FoundStart)
		{
			FoundStart = World->SpawnActor<APlayerStart>(APlayerStart::StaticClass(), StartLocations[Index], FRotator::ZeroRotator, Params);
			if (FoundStart) AllSpawnedActors.AddUnique(FoundStart);
		}

		if (FoundStart)
		{
			FoundStart->SetActorLocationAndRotation(StartLocations[Index], FRotator::ZeroRotator, false, nullptr, ETeleportType::TeleportPhysics);
			FoundStart->PlayerStartTag = StartTags[Index];
			FoundStart->Tags.AddUnique(StartTags[Index]);
			SpawnedPlayerStarts.Add(FoundStart);
		}
	}
}

AUDSC_LevelSignboard* AUDSC_LevelArenaBuilder::SpawnZoneSignboard(
	int32 ZoneIndex,
	const FVector& Location,
	const FRotator& Rotation,
	const FString& TitleZh,
	const FString& TitleEn,
	const FString& BodyZh,
	const FString& BodyEn,
	const FLinearColor& AccentColor)
{
	UWorld* World = GetWorld();
	if (!World) return nullptr;

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	AUDSC_LevelSignboard* Sign = World->SpawnActor<AUDSC_LevelSignboard>(AUDSC_LevelSignboard::StaticClass(), Location, Rotation, Params);
	if (!Sign) return nullptr;

	Sign->ConfigureSignboard(ZoneIndex, TitleZh, TitleEn, BodyZh, BodyEn, AccentColor);
	SpawnedSignboards.Add(Sign);
	AllSpawnedActors.Add(Sign);
	return Sign;
}

namespace UDSCArenaFacingHelpers
{
	static FRotator ResolveFacingTowardZoneEntry(const FVector& ActorLocation)
	{
		if (ActorLocation.Z > 900.0f)
		{
			FString DummyZh, DummyEn;
			const FVector Entry8 = AUDSC_LevelArenaBuilder::GetZoneTeleportTransform(8, DummyZh, DummyEn).GetLocation();
			const FVector Delta8 = Entry8 - ActorLocation;
			return Delta8.SizeSquared2D() > 25.0f ? FRotator(0.0f, Delta8.Rotation().Yaw, 0.0f) : FRotator(0.0f, 90.0f, 0.0f);
		}

		int32 BestIdx = 0;
		float BestDistSq = TNumericLimits<float>::Max();
		for (int32 i = 0; i < 8; ++i)
		{
			const float DistSq = FVector::DistSquared2D(ActorLocation, AUDSC_LevelArenaBuilder::GetZoneCenter(i));
			if (DistSq < BestDistSq)
			{
				BestDistSq = DistSq;
				BestIdx = i;
			}
		}

		FString DummyZh, DummyEn;
		const FVector Arrival = AUDSC_LevelArenaBuilder::GetZoneTeleportTransform(BestIdx, DummyZh, DummyEn).GetLocation();
		const FVector ToPlayer = Arrival - ActorLocation;
		if (ToPlayer.SizeSquared2D() < 25.0f) return FRotator(0.0f, 180.0f, 0.0f);
		return FRotator(0.0f, ToPlayer.Rotation().Yaw, 0.0f);
	}
}

AUDSC_LevelInteractPedestal* AUDSC_LevelArenaBuilder::SpawnPedestal(
	const FVector& Location,
	EUDSC_PedestalActionType ActionType,
	const FString& TitleZh,
	const FString& TitleEn,
	const FString& DescZh,
	const FString& DescEn,
	const FLinearColor& OrbColor)
{
	UWorld* World = GetWorld();
	if (!World) return nullptr;

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	AUDSC_LevelInteractPedestal* Pedestal = World->SpawnActor<AUDSC_LevelInteractPedestal>(
		AUDSC_LevelInteractPedestal::StaticClass(),
		Location,
		UDSCArenaFacingHelpers::ResolveFacingTowardZoneEntry(Location),
		Params);
	if (!Pedestal) return nullptr;

	Pedestal->ConfigurePedestal(ActionType, TitleZh, TitleEn, DescZh, DescEn, OrbColor);
	SpawnedPedestals.Add(Pedestal);
	AllSpawnedActors.Add(Pedestal);
	return Pedestal;
}

AUDSC_LevelTeleportPillar* AUDSC_LevelArenaBuilder::SpawnTeleportPillar(
	const FVector& Location,
	int32 TargetZoneIndex,
	const FString& TitleZh,
	const FString& TitleEn,
	const FLinearColor& BeamColor)
{
	UWorld* World = GetWorld();
	if (!World) return nullptr;

	FString DummyZh, DummyEn;
	const FTransform Dest = GetZoneTeleportTransform(TargetZoneIndex, DummyZh, DummyEn);

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	AUDSC_LevelTeleportPillar* Pillar = World->SpawnActor<AUDSC_LevelTeleportPillar>(
		AUDSC_LevelTeleportPillar::StaticClass(),
		Location,
		UDSCArenaFacingHelpers::ResolveFacingTowardZoneEntry(Location),
		Params);
	if (!Pillar) return nullptr;

	Pillar->ConfigureTeleportPillar(TargetZoneIndex, Dest.GetLocation(), Dest.Rotator(), TitleZh, TitleEn, BeamColor);
	SpawnedTeleportPillars.Add(Pillar);
	AllSpawnedActors.Add(Pillar);
	return Pillar;
}

AUDSC_LevelCalendarForecastActor* AUDSC_LevelArenaBuilder::SpawnForecastNoticeBoard(
	const FVector& Location,
	const FRotator& Rotation)
{
	UWorld* World = GetWorld();
	if (!World) return nullptr;

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	AUDSC_LevelCalendarForecastActor* Board = World->SpawnActor<AUDSC_LevelCalendarForecastActor>(
		AUDSC_LevelCalendarForecastActor::StaticClass(),
		Location,
		Rotation,
		Params);
	if (!Board) return nullptr;

	SpawnedForecastBoards.Add(Board);
	AllSpawnedActors.Add(Board);
	return Board;
}

namespace UDSCLevelArenaLayout
{
	struct FStaticFloorSpec
	{
		const TCHAR* Tag;
		FVector Location;
		FVector Scale3D;
		FLinearColor Color;
	};

	static const FStaticFloorSpec GStaticFloorSpecs[] = {
		{ TEXT("UDSC_MainFloor"),          FVector(   0.0f,     0.0f,  -25.0f), FVector(135.0f, 135.0f, 0.50f), FLinearColor(0.05f, 0.06f, 0.09f, 1.0f) },
		{ TEXT("UDSC_ObservatoryDeck"),    FVector(   0.0f, -3400.0f, 1447.5f), FVector( 14.0f,  14.0f, 0.35f), FLinearColor(0.08f, 0.14f, 0.24f, 1.0f) },
		{ TEXT("UDSC_Zone0_Pad"),          FVector(   0.0f,     0.0f,    2.0f), FVector( 22.0f,  22.0f, 0.10f), FLinearColor(0.08f, 0.16f, 0.26f, 1.0f) },
		{ TEXT("UDSC_Zone1_Pad"),          FVector(3400.0f, -2400.0f,    2.0f), FVector( 18.0f,  18.0f, 0.10f), FLinearColor(0.07f, 0.15f, 0.22f, 1.0f) },
		{ TEXT("UDSC_Zone2_Pad"),          FVector(3400.0f,     0.0f,    2.0f), FVector( 18.0f,  18.0f, 0.10f), FLinearColor(0.07f, 0.18f, 0.15f, 1.0f) },
		{ TEXT("UDSC_Zone3_Pad"),          FVector(3400.0f,  2400.0f,    2.0f), FVector( 18.0f,  18.0f, 0.10f), FLinearColor(0.18f, 0.15f, 0.07f, 1.0f) },
		{ TEXT("UDSC_Zone4_Pad"),          FVector(   0.0f,  3400.0f,    2.0f), FVector( 18.0f,  18.0f, 0.10f), FLinearColor(0.14f, 0.08f, 0.22f, 1.0f) },
		{ TEXT("UDSC_Zone5_Pad"),          FVector(-3400.0f, 2400.0f,    2.0f), FVector( 18.0f,  18.0f, 0.10f), FLinearColor(0.07f, 0.19f, 0.12f, 1.0f) },
		{ TEXT("UDSC_Zone6_Pad"),          FVector(-3400.0f,    0.0f,    2.0f), FVector( 18.0f,  18.0f, 0.10f), FLinearColor(0.19f, 0.11f, 0.07f, 1.0f) },
		{ TEXT("UDSC_Zone7_Pad"),          FVector(-3400.0f, -2400.0f,   2.0f), FVector( 18.0f,  18.0f, 0.10f), FLinearColor(0.19f, 0.07f, 0.13f, 1.0f) },
		{ TEXT("UDSC_Walkway_EastMain"),   FVector(1700.0f,     0.0f,    1.0f), FVector( 18.0f,   3.2f, 0.06f), FLinearColor(0.08f, 0.12f, 0.18f, 1.0f) },
		{ TEXT("UDSC_Walkway_EastSpine"),  FVector(3400.0f,     0.0f,    1.0f), FVector(  3.2f,  48.0f, 0.06f), FLinearColor(0.08f, 0.12f, 0.18f, 1.0f) },
		{ TEXT("UDSC_Walkway_WestMain"),   FVector(-1700.0f,    0.0f,    1.0f), FVector( 18.0f,   3.2f, 0.06f), FLinearColor(0.08f, 0.12f, 0.18f, 1.0f) },
		{ TEXT("UDSC_Walkway_WestSpine"),  FVector(-3400.0f,    0.0f,    1.0f), FVector(  3.2f,  48.0f, 0.06f), FLinearColor(0.08f, 0.12f, 0.18f, 1.0f) },
		{ TEXT("UDSC_Walkway_SouthMain"),  FVector(   0.0f,  1700.0f,    1.0f), FVector(  3.2f,  18.0f, 0.06f), FLinearColor(0.08f, 0.12f, 0.18f, 1.0f) }
	};
}

void AUDSC_LevelArenaBuilder::EnsureStaticArenaFloorsForWorld(UWorld* World)
{
	if (!World) return;

	UStaticMesh* CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UMaterialInterface* BaseMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));

	for (const UDSCLevelArenaLayout::FStaticFloorSpec& Spec : UDSCLevelArenaLayout::GStaticFloorSpecs)
	{
		const FName TagName(Spec.Tag);
		bool bExists = false;
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			AActor* Existing = *It;
			if (!IsValid(Existing) || !Existing->ActorHasTag(TagName)) continue;
			Existing->Tags.AddUnique(FName(TEXT("UDSC_ArenaFloor")));
			Existing->SetActorLocation(Spec.Location);
			if (UStaticMeshComponent* ExistingMesh = Existing->FindComponentByClass<UStaticMeshComponent>())
			{
				ExistingMesh->SetWorldLocation(Spec.Location);
				ExistingMesh->SetWorldScale3D(Spec.Scale3D);
				ExistingMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
				ExistingMesh->SetCollisionResponseToAllChannels(ECR_Block);
				if (World->IsGameWorld() && BaseMat && !Cast<UMaterialInstanceDynamic>(ExistingMesh->GetMaterial(0)))
				{
					if (UMaterialInstanceDynamic* MID = ExistingMesh->CreateAndSetMaterialInstanceDynamicFromMaterial(0, BaseMat))
					{
						MID->SetVectorParameterValue(TEXT("Color"), Spec.Color);
						MID->SetVectorParameterValue(TEXT("BaseColor"), Spec.Color);
					}
				}
			}
			bExists = true;
			break;
		}
		if (bExists) continue;

		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AActor* FloorActor = World->SpawnActor<AActor>(AActor::StaticClass(), Spec.Location, FRotator::ZeroRotator, Params);
		if (!FloorActor) continue;

		FloorActor->Tags.Add(TagName);
		FloorActor->Tags.Add(FName(TEXT("UDSC_ArenaFloor")));
		FloorActor->Tags.Add(FName(TEXT("UDSC_KeepEnvironment")));
		UStaticMeshComponent* MeshComp = NewObject<UStaticMeshComponent>(FloorActor, TEXT("FloorMeshComp"));
		FloorActor->SetRootComponent(MeshComp);
		FloorActor->AddInstanceComponent(MeshComp);
		MeshComp->SetMobility(EComponentMobility::Movable);
		MeshComp->SetWorldLocation(Spec.Location);
		MeshComp->SetWorldScale3D(Spec.Scale3D);
		MeshComp->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		MeshComp->SetCollisionResponseToAllChannels(ECR_Block);
		if (CubeMesh) MeshComp->SetStaticMesh(CubeMesh);
		if (BaseMat)
		{
			if (World->IsGameWorld())
			{
				if (UMaterialInstanceDynamic* MID = MeshComp->CreateAndSetMaterialInstanceDynamicFromMaterial(0, BaseMat))
				{
					MID->SetVectorParameterValue(TEXT("Color"), Spec.Color);
					MID->SetVectorParameterValue(TEXT("BaseColor"), Spec.Color);
				}
			}
			else
			{
				MeshComp->SetMaterial(0, BaseMat);
			}
		}
		MeshComp->RegisterComponent();
	}
}

void AUDSC_LevelArenaBuilder::BuildStaticArenaGeometry()
{
	UWorld* World = GetWorld();
	if (!World) return;

	for (const UDSCLevelArenaLayout::FStaticFloorSpec& Spec : UDSCLevelArenaLayout::GStaticFloorSpecs)
	{
		SpawnFloorBlock(FName(Spec.Tag), Spec.Location, Spec.Scale3D, Spec.Color);
	}

	if (HasAuthority())
	{
		EnsureSpacedPlayerStarts();
	}

	bStaticGeometryBuilt = true;
}

void AUDSC_LevelArenaBuilder::BuildAuthorityInteractiveActors()
{
	UWorld* World = GetWorld();
	if (!World || !HasAuthority() || bAuthorityExhibitsBuilt) return;
	bAuthorityExhibitsBuilt = true;

	// ========================================================================
	// ZONE 0: Central Command Hub & Solar/Time Observatory (Center 0, 0)
	// ========================================================================
	SpawnZoneSignboard(
		0,
		FVector(820.0f, 0.0f, 10.0f),
		FRotator(0.0f, 180.0f, 0.0f),
		TEXT("展区 0: 中央总控与全馆测试导航台"),
		TEXT("Zone 0: UDSController Central Hub & QA Navigation"),
		TEXT("1. 随时按 [Tab] 打开 6 分页全屏总控与压测中心 | 对准基座或展品按 [F/E] 交互\n2. 按 [C] 打开月历与双日气象预报 | 按 [O] 打开画质与光敏保护 | 按 [L] 切换中/英\n3. 步入身后 8 座传送光柱或直接按键盘数字键 [0~8] 可瞬间传送至任意测试展区"),
		TEXT("1. Press [Tab] anywhere for 6-Tab Control & QA Center | Press [F/E] to interact\n2. Press [C] for Monthly Calendar & Forecast | [O] Scalability UI | [L] ZH/EN\n3. Step into the 8 Teleport Pillars or press [0~8] to jump to any Zone instantly"),
		FLinearColor(0.18f, 0.72f, 1.0f, 1.0f));

	SpawnPedestal(FVector(360.0f, -360.0f, 10.0f), EUDSC_PedestalActionType::OpenControlCenter,
		TEXT("全屏总控中心 [Tab]"), TEXT("Open Control Center [Tab]"),
		TEXT("打开 6 分页全量配置与压测界面"), TEXT("Open 6-Tab Converged Settings & QA UI"), FLinearColor(0.2f, 0.85f, 1.0f, 1.0f));
	SpawnPedestal(FVector(360.0f, -120.0f, 10.0f), EUDSC_PedestalActionType::OpenCalendarForecast,
		TEXT("月历与双日预报 [C]"), TEXT("Calendar Forecast [C]"),
		TEXT("打开纯代码构建的月历与今明天气预报"), TEXT("Open Pure-C++ Calendar & Forecast Modal"), FLinearColor(0.25f, 0.92f, 0.55f, 1.0f));
	SpawnPedestal(FVector(360.0f, 120.0f, 10.0f), EUDSC_PedestalActionType::OpenWeatherSettings,
		TEXT("画质与无障碍设置 [O]"), TEXT("Weather Settings [O]"),
		TEXT("打开四档画质预设与光敏防闪保护界面"), TEXT("Open Scalability & Photosensitive UI"), FLinearColor(0.65f, 0.45f, 1.0f, 1.0f));
	SpawnPedestal(FVector(360.0f, 360.0f, 10.0f), EUDSC_PedestalActionType::ResetShowcaseDefault,
		TEXT("重置全馆默认状态"), TEXT("Reset All Defaults"),
		TEXT("恢复 2026-03-01 08:36 晴空默认基线"), TEXT("Restore 2026-03-01 08:36 Clear_Skies Baseline"), FLinearColor(1.0f, 0.65f, 0.2f, 1.0f));

	SpawnForecastNoticeBoard(FVector(560.0f, 560.0f, 10.0f), FRotator(0.0f, -145.0f, 0.0f));

	// 8 Teleport Pillars arranged in an arc around Zone 0 + Return Pillar on High Observatory
	SpawnTeleportPillar(FVector(-680.0f, -750.0f, 10.0f), 1, TEXT("前往 展区 1: 日历与闰年"), TEXT("To Zone 1: Calendar & Leap Year"), FLinearColor(0.25f, 0.85f, 1.0f, 1.0f));
	SpawnTeleportPillar(FVector(-680.0f, -530.0f, 10.0f), 2, TEXT("前往 展区 2: 时钟窗与暂停锁"), TEXT("To Zone 2: Clock & Pause Tokens"), FLinearColor(0.25f, 0.95f, 0.65f, 1.0f));
	SpawnTeleportPillar(FVector(-680.0f, -310.0f, 10.0f), 3, TEXT("前往 展区 3: 三源概率与马尔可夫"), TEXT("To Zone 3: Climate & Markov"), FLinearColor(0.95f, 0.78f, 0.25f, 1.0f));
	SpawnTeleportPillar(FVector(-680.0f, -90.0f, 10.0f), 4, TEXT("前往 展区 4: 视觉配置与冲突光源"), TEXT("To Zone 4: SkyProfile & Lights"), FLinearColor(0.75f, 0.48f, 1.0f, 1.0f));
	SpawnTeleportPillar(FVector(-680.0f, 130.0f, 10.0f), 5, TEXT("前往 展区 5: 遮挡传感与淋雨农田"), TEXT("To Zone 5: Shelter & Crops"), FLinearColor(0.2f, 0.95f, 0.4f, 1.0f));
	SpawnTeleportPillar(FVector(-680.0f, 350.0f, 10.0f), 6, TEXT("前往 展区 6: 画质分级与光敏防闪"), TEXT("To Zone 6: Scalability & Flash"), FLinearColor(1.0f, 0.52f, 0.25f, 1.0f));
	SpawnTeleportPillar(FVector(-680.0f, 570.0f, 10.0f), 7, TEXT("前往 展区 7: 半途存档与压测中心"), TEXT("To Zone 7: Save & QA Suites"), FLinearColor(1.0f, 0.32f, 0.52f, 1.0f));
	SpawnTeleportPillar(FVector(-680.0f, 790.0f, 10.0f), 8, TEXT("前往 展区 8: 高空天象观测台"), TEXT("To Zone 8: High Observatory"), FLinearColor(0.55f, 0.85f, 1.0f, 1.0f));
	SpawnTeleportPillar(FVector(0.0f, -3850.0f, 1465.0f), 0, TEXT("返回 展区 0: 中央总控台"), TEXT("Return To Zone 0: Central Hub"), FLinearColor(0.2f, 0.9f, 1.0f, 1.0f));

	// ========================================================================
	// ZONE 1: 4 Calendar Modes, Leap Year & Multiplayer Sleep Consensus Lab (+3400, -2400)
	// ========================================================================
	const FVector Z1(3400.0f, -2400.0f, 0.0f);
	SpawnZoneSignboard(
		1,
		Z1 + FVector(650.0f, 0.0f, 10.0f),
		FRotator(0.0f, 180.0f, 0.0f),
		TEXT("展区 1: 4种日历模式、闰年边界与多人就寝共识实验室"),
		TEXT("Zone 1: 4 Calendar Modes, Leap Year & Sleep Consensus Lab"),
		TEXT("• 4 种日历模式: 连续公历 / 固定28天制 / 稀疏事件驱动 / 自定义日期序列\n• 闰年与跨年验证: 2028-02-28 -> 02-29 闰日 vs 2026-02-28 -> 03-01；12-31 跨年进入次年 01-01\n• 多人就寝共识展台: 双床位按 [F/E] 入睡等待全员共识过夜，或测试 25:50 -> 26:00 深夜强制昏睡唤醒"),
		TEXT("• 4 CalendarModes: ContinuousGregorian, FixedDays(28), SparseEventDriven, CustomDateSequence\n• Boundary QA: 2028-02-28 -> Feb 29 (Leap Year) vs 2026-02-28 -> Mar 1; Dec 31 -> Jan 1\n• Sleep Consensus Exhibit: 2 Beds [F/E] for multiplayer sleep vote + 25:50 -> 26:00 forced pass-out"),
		FLinearColor(0.25f, 0.82f, 1.0f, 1.0f));

	SpawnPedestal(Z1 + FVector(180.0f, -525.0f, 10.0f), EUDSC_PedestalActionType::Calendar_ModeGregorian,
		TEXT("模式1: 连续公历"), TEXT("Mode 1: Gregorian"), TEXT("启用真实月份天数与闰年规则"), TEXT("Standard Month Lengths + Leap Year"), FLinearColor(0.2f, 0.78f, 1.0f, 1.0f));
	SpawnPedestal(Z1 + FVector(180.0f, -175.0f, 10.0f), EUDSC_PedestalActionType::Calendar_ModeFixed28,
		TEXT("模式2: 固定28天/月"), TEXT("Mode 2: Fixed 28 Days"), TEXT("所有月份固定28天 (牧场物语式)"), TEXT("Uniform 28-Day Months"), FLinearColor(0.2f, 0.85f, 0.75f, 1.0f));
	SpawnPedestal(Z1 + FVector(180.0f, 175.0f, 10.0f), EUDSC_PedestalActionType::Calendar_ModeSparseEvents,
		TEXT("模式3: 稀疏事件驱动"), TEXT("Mode 3: Sparse Events"), TEXT("城镇缓冲日 + 固定事件节点排程"), TEXT("Random Town Days + Fixed Events"), FLinearColor(0.95f, 0.75f, 0.25f, 1.0f));
	SpawnPedestal(Z1 + FVector(180.0f, 525.0f, 10.0f), EUDSC_PedestalActionType::Calendar_ModeCustomSequence,
		TEXT("模式4: 自定义日期序列"), TEXT("Mode 4: Custom Sequence"), TEXT("按手写6节点序列推进(含闰日)"), TEXT("Explicit 6-Step Date Sequence"), FLinearColor(0.85f, 0.45f, 1.0f, 1.0f));

	SpawnPedestal(Z1 + FVector(-140.0f, -525.0f, 10.0f), EUDSC_PedestalActionType::Calendar_JumpLeapEve2028,
		TEXT("跳转 2028-02-28 (闰年)"), TEXT("Jump 2028-02-28 (Leap)"), TEXT("再按推进下一日将进入 02-29"), TEXT("Next Day -> 2028-02-29 Leap Day"), FLinearColor(0.3f, 0.95f, 0.45f, 1.0f));
	SpawnPedestal(Z1 + FVector(-140.0f, -175.0f, 10.0f), EUDSC_PedestalActionType::Calendar_JumpNonLeapEve2026,
		TEXT("跳转 2026-02-28 (平年)"), TEXT("Jump 2026-02-28 (NonLeap)"), TEXT("再按推进下一日直接进入 03-01"), TEXT("Next Day -> 2026-03-01"), FLinearColor(1.0f, 0.65f, 0.25f, 1.0f));
	SpawnPedestal(Z1 + FVector(-140.0f, 175.0f, 10.0f), EUDSC_PedestalActionType::Calendar_JumpYearEndDec31,
		TEXT("跳转 2026-12-31 (跨年)"), TEXT("Jump 2026-12-31 (YearEnd)"), TEXT("测试跨年翻转至 2027-01-01"), TEXT("Next Day -> 2027-01-01"), FLinearColor(1.0f, 0.42f, 0.55f, 1.0f));
	SpawnPedestal(Z1 + FVector(-140.0f, 525.0f, 10.0f), EUDSC_PedestalActionType::Calendar_AdvanceNextDay,
		TEXT(">> 推进至下一日 [N] <<"), TEXT(">> Advance Next Day [N] <<"), TEXT("触发服务端跨日推进下一天"), TEXT("Call ServerAdvanceToNextDay()"), FLinearColor(0.15f, 0.95f, 0.4f, 1.0f));

	// Zone 1 Sleep Consensus & Late-Night Pass-Out Exhibit (2 Beds + 25:50 Pedestal)
	SpawnPedestal(Z1 + FVector(-430.0f, 0.0f, 10.0f), EUDSC_PedestalActionType::Sleep_FastForwardLateNight2550,
		TEXT("快进至深夜 25:50 (昏睡测试)"), TEXT("Fast-Forward 25:50 (Pass-Out)"),
		TEXT("测试 26:00 强制昏睡自动唤醒次日"), TEXT("Test 26:00 Forced Pass-Out Wakeup"), FLinearColor(0.65f, 0.48f, 1.0f, 1.0f));
	{
		FActorSpawnParameters BedParams;
		BedParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

		if (AUDSC_LevelBedExhibitActor* BedA = World->SpawnActor<AUDSC_LevelBedExhibitActor>(
			AUDSC_LevelBedExhibitActor::StaticClass(),
			Z1 + FVector(-430.0f, -310.0f, 10.0f),
			FRotator::ZeroRotator,
			BedParams))
		{
			BedA->ConfigureBedExhibit(1, FGuid::NewGuid());
			SpawnedBeds.Add(BedA);
			AllSpawnedActors.Add(BedA);
		}

		if (AUDSC_LevelBedExhibitActor* BedB = World->SpawnActor<AUDSC_LevelBedExhibitActor>(
			AUDSC_LevelBedExhibitActor::StaticClass(),
			Z1 + FVector(-430.0f, 310.0f, 10.0f),
			FRotator::ZeroRotator,
			BedParams))
		{
			BedB->ConfigureBedExhibit(2, FGuid::NewGuid());
			SpawnedBeds.Add(BedB);
			AllSpawnedActors.Add(BedB);
		}
	}

	SpawnForecastNoticeBoard(Z1 + FVector(450.0f, 620.0f, 10.0f), FRotator(0.0f, -135.0f, 0.0f));
	SpawnTeleportPillar(Z1 + FVector(-720.0f, -660.0f, 10.0f), 0, TEXT("返回中央总控台"), TEXT("Return To Central Hub"), FLinearColor(0.2f, 0.85f, 1.0f, 1.0f));

	// ========================================================================
	// ZONE 2: Authoritative Clock Window, Multi-Token Pause & Deadline Lab (+3400, 0)
	// ========================================================================
	const FVector Z2(3400.0f, 0.0f, 0.0f);
	SpawnZoneSignboard(
		2,
		Z2 + FVector(650.0f, 0.0f, 10.0f),
		FRotator(0.0f, 180.0f, 0.0f),
		TEXT("展区 2: 权威时钟窗口、多源暂停锁引用计数与截止事件塔"),
		TEXT("Zone 2: Clock Window, Multi-Source Pause Tokens & Event Tower"),
		TEXT("• 窗口钳制: 设定 06:00 会自动钳制到起始时刻 (08:00)；到达截止时刻 (24:00) 触发昏睡截止闩锁\n• 多源暂停锁: 同时叠加「界面菜单」与「过场动画」令牌，验证只有移除全部令牌后时钟才恢复运行\n• 整点追赶: 点击【跳跃 +3 小时】观察右侧事件塔整点变化事件连续触发 3 次，绝不漏报"),
		TEXT("• Window Clamp: 06:00 clamps to ClockStartTime(08:00); reaching ClockStopTime(24:00) latches deadline\n• Multi-Token Pause: Add both 'UI_Menu' & 'Cutscene' tokens; clock resumes ONLY when all are cleared\n• Multi-Hour Catch-Up: Click [+3 Hours] and watch the Event Tower fire OnHourChanged for every hour"),
		FLinearColor(0.2f, 0.95f, 0.6f, 1.0f));

	SpawnPedestal(Z2 + FVector(180.0f, -525.0f, 10.0f), EUDSC_PedestalActionType::Clock_JumpDawn0600,
		TEXT("时刻: 06:00 (起点钳制)"), TEXT("Time: 06:00 (Start Clamp)"), TEXT("测试早于每日起始时刻的边界钳制"), TEXT("Clamps to ClockStartTime (08:00)"), FLinearColor(0.35f, 0.82f, 1.0f, 1.0f));
	SpawnPedestal(Z2 + FVector(180.0f, -175.0f, 10.0f), EUDSC_PedestalActionType::Clock_JumpNoon1200,
		TEXT("时刻: 12:00 (正午太阳)"), TEXT("Time: 12:00 (Solar Noon)"), TEXT("跳转至 12:00 观察正午日照高度"), TEXT("Jump to 12:00 Solar Noon"), FLinearColor(1.0f, 0.88f, 0.25f, 1.0f));
	SpawnPedestal(Z2 + FVector(180.0f, 175.0f, 10.0f), EUDSC_PedestalActionType::Clock_JumpNearDeadline2350,
		TEXT("时刻: 23:50 (临近截止)"), TEXT("Time: 23:50 (Near Stop)"), TEXT("测试抵达 24:00 触发截止闩锁"), TEXT("Approach 24:00 ClockStopTime"), FLinearColor(1.0f, 0.35f, 0.35f, 1.0f));
	SpawnPedestal(Z2 + FVector(180.0f, 525.0f, 10.0f), EUDSC_PedestalActionType::Clock_JumpPlus3Hours,
		TEXT("跳跃 +3 小时 (追赶测试)"), TEXT("Jump +3 Hours (Catch-Up)"), TEXT("验证跨整点逐小时触发整点播报"), TEXT("Fires OnHourChanged for each hour"), FLinearColor(0.25f, 0.95f, 0.55f, 1.0f));

	SpawnPedestal(Z2 + FVector(-140.0f, -525.0f, 10.0f), EUDSC_PedestalActionType::Clock_TogglePauseTokenUI,
		TEXT("暂停锁: 切换「界面菜单」"), TEXT("Token: Toggle 'UI_Menu'"), TEXT("添加/移除界面菜单暂停令牌"), TEXT("Add/Remove 'UI_Menu' Token"), FLinearColor(0.35f, 0.65f, 1.0f, 1.0f));
	SpawnPedestal(Z2 + FVector(-140.0f, -175.0f, 10.0f), EUDSC_PedestalActionType::Clock_TogglePauseTokenCutscene,
		TEXT("暂停锁: 切换「过场动画」"), TEXT("Token: Toggle 'Cutscene'"), TEXT("添加/移除过场动画暂停令牌"), TEXT("Add/Remove 'Cutscene' Token"), FLinearColor(0.75f, 0.45f, 1.0f, 1.0f));
	SpawnPedestal(Z2 + FVector(-140.0f, 175.0f, 10.0f), EUDSC_PedestalActionType::Clock_ClearAllPauseTokens,
		TEXT("清空全部暂停令牌"), TEXT("Clear All Pause Tokens"), TEXT("清除全部暂停令牌并恢复时钟"), TEXT("Clear all tokens & resume clock"), FLinearColor(0.2f, 0.95f, 0.45f, 1.0f));
	SpawnPedestal(Z2 + FVector(-140.0f, 525.0f, 10.0f), EUDSC_PedestalActionType::Clock_CycleTimeSpeed,
		TEXT("切换流速 (1倍/5倍/20倍)"), TEXT("Cycle Speed (1x/5x/20x)"), TEXT("循环切换权威时钟推进倍速"), TEXT("Cycle TimeSpeed multiplier"), FLinearColor(1.0f, 0.72f, 0.25f, 1.0f));

	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		SpawnedClockTower = World->SpawnActor<AUDSC_LevelClockEventTower>(
			AUDSC_LevelClockEventTower::StaticClass(),
			Z2 + FVector(450.0f, 640.0f, 10.0f),
			FRotator(0.0f, 180.0f, 0.0f),
			Params);
		if (SpawnedClockTower) AllSpawnedActors.Add(SpawnedClockTower);
	}
	SpawnTeleportPillar(Z2 + FVector(-720.0f, -660.0f, 10.0f), 0, TEXT("返回中央总控台"), TEXT("Return To Central Hub"), FLinearColor(0.2f, 0.85f, 1.0f, 1.0f));

	// ========================================================================
	// ZONE 3: 3-Source Climate Probability & Markov Continuity Lab (+3400, +2400)
	// ========================================================================
	const FVector Z3(3400.0f, 2400.0f, 0.0f);
	SpawnZoneSignboard(
		3,
		Z3 + FVector(650.0f, 0.0f, 10.0f),
		FRotator(0.0f, 180.0f, 0.0f),
		TEXT("展区 3: 三源气候概率引擎与马尔可夫连续性状态机实验室"),
		TEXT("Zone 3: 3-Mode Climate Probability & Markov Chain Lab"),
		TEXT("• 三源热切换: 模式 A (数据表 4 级通配) / 模式 B (外部 JSON 配置) / 模式 C (365 天烘焙数组 + 2/29 回退)\n• 评估粒度切换: 按日 (每日1次) / 按时段 (早中晚夜4段) / 按小时 (24小时逐时采样)\n• 马尔可夫链审计: 一键执行 100 步蒙特卡洛采样，验证开启晴雨过渡桥时『晴天直接跳雨雪』违规次数恒为 0"),
		TEXT("• 3-Mode Switch: Mode A (DataTable 4-tier wildcard), Mode B (External JSON v2), Mode C (365-day O(1) Baked)\n• Granularity Switch: Daily (1/day), Period (4/day), Hourly (24/day)\n• Markov Audit: Run 100-Step Monte Carlo audit proving 0 direct Clear->Rain/Snow jumps when Cloud Bridge is ON"),
		FLinearColor(1.0f, 0.78f, 0.22f, 1.0f));

	SpawnPedestal(Z3 + FVector(180.0f, -525.0f, 10.0f), EUDSC_PedestalActionType::Climate_SourceDataTableCSV,
		TEXT("数据源 A: 数据表 (CSV)"), TEXT("Source A: DataTable CSV"), TEXT("4级通配符优先级匹配"), TEXT("4-Tier Wildcard Hierarchy"), FLinearColor(0.25f, 0.85f, 1.0f, 1.0f));
	SpawnPedestal(Z3 + FVector(180.0f, -175.0f, 10.0f), EUDSC_PedestalActionType::Climate_SourceExternalJson,
		TEXT("数据源 B: 外部 JSON"), TEXT("Source B: External JSON"), TEXT("热加载本地气候配置 JSON"), TEXT("Hot-reload External JSON v2"), FLinearColor(0.95f, 0.75f, 0.25f, 1.0f));
	SpawnPedestal(Z3 + FVector(180.0f, 175.0f, 10.0f), EUDSC_PedestalActionType::Climate_SourceBakedAsset,
		TEXT("数据源 C: 预烘焙查询数组"), TEXT("Source C: Baked Asset"), TEXT("365天编译数组 + 2/29闰日回退"), TEXT("365-Day O(1) Array + Feb29 Fallback"), FLinearColor(0.3f, 0.95f, 0.55f, 1.0f));
	SpawnPedestal(Z3 + FVector(180.0f, 525.0f, 10.0f), EUDSC_PedestalActionType::Climate_ToggleCloudBridgeRule,
		TEXT("马尔可夫: 晴雨多云过渡桥"), TEXT("Markov: Cloud Bridge"), TEXT("切换晴<->雨雪强制经过多云/雾"), TEXT("Toggle Clear<->Precip Cloud Bridge"), FLinearColor(0.82f, 0.48f, 1.0f, 1.0f));

	SpawnPedestal(Z3 + FVector(-140.0f, -525.0f, 10.0f), EUDSC_PedestalActionType::Climate_GranularityDaily,
		TEXT("粒度: 按日 (1次/日)"), TEXT("Granularity: Daily (1/d)"), TEXT("全天保持同一主导天气"), TEXT("1 Weather Evaluation Per Day"), FLinearColor(0.4f, 0.75f, 1.0f, 1.0f));
	SpawnPedestal(Z3 + FVector(-140.0f, -175.0f, 10.0f), EUDSC_PedestalActionType::Climate_GranularityPeriod,
		TEXT("粒度: 按时段 (4段/日)"), TEXT("Granularity: Period (4/d)"), TEXT("晨/午/暮/夜 4 时段评估"), TEXT("4 Period Slots Per Day"), FLinearColor(0.4f, 0.88f, 0.9f, 1.0f));
	SpawnPedestal(Z3 + FVector(-140.0f, 175.0f, 10.0f), EUDSC_PedestalActionType::Climate_GranularityHourly,
		TEXT("粒度: 按小时 (24次/日)"), TEXT("Granularity: Hourly (24/d)"), TEXT("每游戏小时独立评估槽位"), TEXT("24 Hourly Slots Per Day"), FLinearColor(0.4f, 0.95f, 0.7f, 1.0f));
	SpawnPedestal(Z3 + FVector(-140.0f, 525.0f, 10.0f), EUDSC_PedestalActionType::Climate_Run100RollMarkovAudit,
		TEXT("执行 100步马尔可夫审计"), TEXT("Run 100-Step Markov Audit"), TEXT("验证晴雨过渡桥与转移分布"), TEXT("Verify Cloud Bridge & Histogram"), FLinearColor(0.2f, 0.98f, 0.45f, 1.0f));

	SpawnTeleportPillar(Z3 + FVector(-720.0f, -660.0f, 10.0f), 0, TEXT("返回中央总控台"), TEXT("Return To Central Hub"), FLinearColor(0.2f, 0.85f, 1.0f, 1.0f));

	// ========================================================================
	// ZONE 4: Secondary Sky/Weather Profiles, Sky Driver Toggle & Conflicting Light Lab (0, +3400)
	// ========================================================================
	const FVector Z4(0.0f, 3400.0f, 0.0f);
	SpawnZoneSignboard(
		4,
		Z4 + FVector(0.0f, 650.0f, 10.0f),
		FRotator(0.0f, -90.0f, 0.0f),
		TEXT("展区 4: 二级视觉配置、天空驱动切换与冲突光源接管台"),
		TEXT("Zone 4: SkyWeatherProfile, Sky Driver Toggle & Light Suppression"),
		TEXT("• 天空驱动热切换: 默认软加载真实系统天空与天气插件；支持一键切换至纯 C++ 动态天光与单一反射遥测靶\n• 冲突光源接管验证: 未打豁免标签的原生平行光会被自动隐藏，带豁免标签的光源始终保留\n• 点击 [恢复冲突原生光源] 可无损还原所有被接管光源的原始可见性与逐帧更新状态"),
		TEXT("• Sky Driver Toggle: Soft-loads Real UDS/UDW by default, or toggles Pure-C++ Sky + Single Reflection Probe\n• Conflicting Light Suppression: Untagged level lights are suppressed while 'UDSC_KeepEnvironment' stays active\n• Click [Restore Conflicting Lights] to losslessly restore original visibility & tick state"),
		FLinearColor(0.75f, 0.48f, 1.0f, 1.0f));

	SpawnPedestal(Z4 + FVector(-525.0f, 180.0f, 10.0f), EUDSC_PedestalActionType::Profile_PresetClearMorning,
		TEXT("预设: 晴朗清晨"), TEXT("Preset: ClearMorning"), TEXT("晴朗清晨低云量配置"), TEXT("Clear Morning SkyProfile"), FLinearColor(0.3f, 0.85f, 1.0f, 1.0f));
	SpawnPedestal(Z4 + FVector(-175.0f, 180.0f, 10.0f), EUDSC_PedestalActionType::Profile_PresetOvercastNoon,
		TEXT("预设: 阴天正午"), TEXT("Preset: OvercastNoon"), TEXT("阴天正午厚云高湿配置"), TEXT("Overcast Noon SkyProfile"), FLinearColor(0.55f, 0.72f, 0.85f, 1.0f));
	SpawnPedestal(Z4 + FVector(175.0f, 180.0f, 10.0f), EUDSC_PedestalActionType::Profile_PresetStormDusk,
		TEXT("预设: 雷暴黄昏"), TEXT("Preset: StormDusk"), TEXT("雷暴黄昏强风闪电配置"), TEXT("Storm Dusk SkyProfile"), FLinearColor(0.68f, 0.35f, 1.0f, 1.0f));
	SpawnPedestal(Z4 + FVector(525.0f, 180.0f, 10.0f), EUDSC_PedestalActionType::Profile_PresetClearNight,
		TEXT("预设: 晴朗夜空"), TEXT("Preset: ClearNight"), TEXT("晴朗夜空璀璨星光与极光"), TEXT("Clear Night Stars & Aurora"), FLinearColor(0.25f, 0.45f, 0.95f, 1.0f));

	SpawnPedestal(Z4 + FVector(-525.0f, -140.0f, 10.0f), EUDSC_PedestalActionType::Profile_PresetSnowNight,
		TEXT("预设: 寒夜飘雪"), TEXT("Preset: SnowNight"), TEXT("寒夜飘雪高湿积雪配置"), TEXT("Snow Night SkyProfile"), FLinearColor(0.65f, 0.92f, 1.0f, 1.0f));
	SpawnPedestal(Z4 + FVector(-175.0f, -140.0f, 10.0f), EUDSC_PedestalActionType::Profile_DisableConflictingLights,
		TEXT("抑制冲突原生光源"), TEXT("Suppress Conflicting Lights"), TEXT("隐藏未豁免光源，保留豁免标签光源"), TEXT("Suppress untagged level lights"), FLinearColor(1.0f, 0.45f, 0.25f, 1.0f));
	SpawnPedestal(Z4 + FVector(175.0f, -140.0f, 10.0f), EUDSC_PedestalActionType::Profile_RestoreConflictingLights,
		TEXT("恢复冲突原生光源"), TEXT("Restore Conflicting Lights"), TEXT("无损还原被接管光源的显隐与更新状态"), TEXT("Restore suppressed level lights"), FLinearColor(0.25f, 0.95f, 0.55f, 1.0f));
	SpawnPedestal(Z4 + FVector(525.0f, -140.0f, 10.0f), EUDSC_PedestalActionType::Profile_Run26FieldBindingAudit,
		TEXT("审计 27 项反射绑定"), TEXT("Audit 27 Reflection Bindings"), TEXT("检查天空与天气反射属性匹配情况"), TEXT("Audit FUDSC_ProfileBindings"), FLinearColor(1.0f, 0.85f, 0.3f, 1.0f));

	SpawnPedestal(Z4 + FVector(0.0f, -420.0f, 10.0f), EUDSC_PedestalActionType::Sky_ToggleRealUDSOrMock,
		TEXT("切换天空驱动: 真实天空/模拟靶"), TEXT("Toggle Sky: Real UDS / Mock"),
		TEXT("热切换真实天空插件与纯 C++ 模拟天空"), TEXT("Switch Real UDS <-> Pure C++ Sky"), FLinearColor(0.25f, 0.92f, 0.95f, 1.0f));

	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

		// Single dedicated Reflection Telemetry Inspector Pedestal in Zone 4 (eliminates 4x duplicate mock rigs)
		SpawnedMockEnvironmentRig = World->SpawnActor<AUDSC_LevelMockEnvironmentActor>(
			AUDSC_LevelMockEnvironmentActor::StaticClass(),
			Z4 + FVector(640.0f, 260.0f, 10.0f),
			FRotator(0.0f, -135.0f, 0.0f),
			Params);
		if (SpawnedMockEnvironmentRig)
		{
			SpawnedMockEnvironmentRig->ConfigureMockRole(true);
			AllSpawnedActors.Add(SpawnedMockEnvironmentRig);
		}

		if (ADirectionalLight* ConflictingLight = World->SpawnActor<ADirectionalLight>(
			ADirectionalLight::StaticClass(),
			Z4 + FVector(640.0f, -180.0f, 180.0f),
			FRotator(-45.0f, -90.0f, 0.0f),
			Params))
		{
			ConflictingLight->Tags.Add(FName(TEXT("UDSC_ArenaExhibit")));
			AllSpawnedActors.Add(ConflictingLight);
		}

		if (ADirectionalLight* ExemptLight = World->SpawnActor<ADirectionalLight>(
			ADirectionalLight::StaticClass(),
			Z4 + FVector(640.0f, -380.0f, 180.0f),
			FRotator(-35.0f, -45.0f, 0.0f),
			Params))
		{
			ExemptLight->Tags.Add(FName(TEXT("UDSC_KeepEnvironment")));
			ExemptLight->Tags.Add(FName(TEXT("UDSC_ArenaExhibit")));
			AllSpawnedActors.Add(ExemptLight);
		}
	}
	SpawnTeleportPillar(Z4 + FVector(-660.0f, -720.0f, 10.0f), 0, TEXT("返回中央总控台"), TEXT("Return To Central Hub"), FLinearColor(0.2f, 0.85f, 1.0f, 1.0f));

	// ========================================================================
	// ZONE 5: Local Weather Sensor, Shelter Pavilion, Rain-Extinguish Braziers, Crops & Thermal Lab (-3400, +2400)
	// ========================================================================
	const FVector Z5(-3400.0f, 2400.0f, 0.0f);
	SpawnZoneSignboard(
		5,
		Z5 + FVector(-650.0f, 0.0f, 10.0f),
		FRotator(0.0f, 0.0f, 0.0f),
		TEXT("展区 5: 局部传感器、避雨亭内外体感对比、淋雨灭火花盆与农田馆"),
		TEXT("Zone 5: Sensor, Shelter Thermal Contrast, Rain Braziers & Crops"),
		TEXT("• 暴雨寒潮对比: 点击亭外【暴雨寒潮对比预设】走入有顶避雨亭，实时对比户外湿冷与亭内干爽温暖体感\n• 淋雨灭火花盆对比: 暴雨中【露天火盆】自动淋雨熄灭，而【亭内避雨火盆】受屋顶保护持续燃烧供暖\n• 自动浇水农田与寒霜/热浪踏板: 测试雨天隔日自动浇灌农田及屏幕镜头冷热视觉反馈"),
		TEXT("• Cold Storm Contrast: Trigger [Cold Rainstorm Contrast] & walk under the Pavilion to compare EffectiveTemp\n• Rain-Extinguish Braziers: Rain extinguishes the Outdoor Brazier while the Sheltered Brazier stays lit & warm\n• Auto-Watered Crop Plot & Thermal Step-Pads: Test bCountsAsRain crop watering & screen frost/heat FX"),
		FLinearColor(0.25f, 0.95f, 0.48f, 1.0f));

	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		SpawnedShelterPavilion = World->SpawnActor<AUDSC_LevelShelterPavilion>(
			AUDSC_LevelShelterPavilion::StaticClass(),
			Z5 + FVector(-220.0f, -260.0f, 10.0f),
			FRotator::ZeroRotator,
			Params);
		if (SpawnedShelterPavilion) AllSpawnedActors.Add(SpawnedShelterPavilion);

		// Sheltered Fire Brazier placed under Zone 5 Pavilion roof (offset from center so QA-9 raycast origin stays clear)
		SpawnedShelteredBrazier = World->SpawnActor<AUDSC_LevelFireBrazierActor>(
			AUDSC_LevelFireBrazierActor::StaticClass(),
			Z5 + FVector(-340.0f, -260.0f, 10.0f),
			FRotator::ZeroRotator,
			Params);
		if (SpawnedShelteredBrazier)
		{
			SpawnedShelteredBrazier->ConfigureBrazier(true);
			AllSpawnedActors.Add(SpawnedShelteredBrazier);
		}

		// Outdoor Fire Brazier placed under open sky beside Zone 5 Pavilion (auto-extinguishes in Rain/Storm)
		SpawnedOutdoorBrazier = World->SpawnActor<AUDSC_LevelFireBrazierActor>(
			AUDSC_LevelFireBrazierActor::StaticClass(),
			Z5 + FVector(-220.0f, -660.0f, 10.0f),
			FRotator::ZeroRotator,
			Params);
		if (SpawnedOutdoorBrazier)
		{
			SpawnedOutdoorBrazier->ConfigureBrazier(false);
			AllSpawnedActors.Add(SpawnedOutdoorBrazier);
		}

		SpawnedCropPlot = World->SpawnActor<AUDSC_LevelCropPlotActor>(
			AUDSC_LevelCropPlotActor::StaticClass(),
			Z5 + FVector(-220.0f, 360.0f, 10.0f),
			FRotator::ZeroRotator,
			Params);
		if (SpawnedCropPlot) AllSpawnedActors.Add(SpawnedCropPlot);

		SpawnedFrostPad = World->SpawnActor<AUDSC_LevelThermalPadActor>(
			AUDSC_LevelThermalPadActor::StaticClass(),
			Z5 + FVector(40.0f, -180.0f, 10.0f),
			FRotator::ZeroRotator,
			Params);
		if (SpawnedFrostPad)
		{
			SpawnedFrostPad->ConfigureThermalPad(true, 0.85f);
			AllSpawnedActors.Add(SpawnedFrostPad);
		}

		SpawnedHeatPad = World->SpawnActor<AUDSC_LevelThermalPadActor>(
			AUDSC_LevelThermalPadActor::StaticClass(),
			Z5 + FVector(40.0f, 180.0f, 10.0f),
			FRotator::ZeroRotator,
			Params);
		if (SpawnedHeatPad)
		{
			SpawnedHeatPad->ConfigureThermalPad(false, 0.85f);
			AllSpawnedActors.Add(SpawnedHeatPad);
		}
	}

	SpawnPedestal(Z5 + FVector(80.0f, -430.0f, 10.0f), EUDSC_PedestalActionType::Sensor_ForceColdRainStormContrast,
		TEXT("暴雨寒潮对比预设"), TEXT("Cold Rainstorm Contrast"),
		TEXT("一键寒潮暴雨对比亭内外温湿度与火盆"), TEXT("Cold Storm: Outdoor vs Pavilion & Braziers"), FLinearColor(0.18f, 0.85f, 1.0f, 1.0f));
	SpawnPedestal(Z5 + FVector(-40.0f, -660.0f, 10.0f), EUDSC_PedestalActionType::Heat_RelightOutdoorBrazier,
		TEXT("重新点燃露天火盆"), TEXT("Relight Outdoor Brazier"),
		TEXT("恢复被雨水浇灭的露天热源火盆"), TEXT("Relight Rain-Extinguished Brazier"), FLinearColor(1.0f, 0.55f, 0.15f, 1.0f));

	SpawnPedestal(Z5 + FVector(320.0f, -500.0f, 10.0f), EUDSC_PedestalActionType::Sensor_ForceRainStormForShelterTest,
		TEXT("开启暴风雨(测试避雨亭)"), TEXT("Force Rainstorm (Shelter)"), TEXT("走入避雨亭对比直淋雨水与避雨状态"), TEXT("Compare Indoor vs Outdoor Sensor"), FLinearColor(0.2f, 0.72f, 1.0f, 1.0f));
	SpawnPedestal(Z5 + FVector(320.0f, -300.0f, 10.0f), EUDSC_PedestalActionType::Sensor_ToggleMockSensorOverride,
		TEXT("切换传感器模拟覆写"), TEXT("Toggle Sensor Mock Mode"), TEXT("强制注入 -12.5°C 室内模拟采样数据"), TEXT("Inject -12.5C Mock Sensor Sample"), FLinearColor(0.75f, 0.45f, 1.0f, 1.0f));
	SpawnPedestal(Z5 + FVector(320.0f, -100.0f, 10.0f), EUDSC_PedestalActionType::Sensor_ApplyFrostFeedback,
		TEXT("镜头反馈: 寒霜 (0.85)"), TEXT("Thermal: Frost (0.85)"), TEXT("开启屏幕边缘寒霜冰晶视觉反馈"), TEXT("Apply Frost Screen Vignette"), FLinearColor(0.3f, 0.88f, 1.0f, 1.0f));
	SpawnPedestal(Z5 + FVector(320.0f, 100.0f, 10.0f), EUDSC_PedestalActionType::Sensor_ApplyHeatFeedback,
		TEXT("镜头反馈: 热浪 (0.85)"), TEXT("Thermal: Heat (0.85)"), TEXT("开启屏幕边缘热浪灼烧视觉反馈"), TEXT("Apply Heat Distortion Vignette"), FLinearColor(1.0f, 0.48f, 0.18f, 1.0f));
	SpawnPedestal(Z5 + FVector(320.0f, 300.0f, 10.0f), EUDSC_PedestalActionType::Sensor_ClearThermalFeedback,
		TEXT("清除镜头冷热反馈"), TEXT("Clear Thermal Feedback"), TEXT("重置画面寒霜与热浪特效为 0.0"), TEXT("Reset Frost & Heat to 0.0"), FLinearColor(0.85f, 0.85f, 0.85f, 1.0f));
	SpawnPedestal(Z5 + FVector(320.0f, 500.0f, 10.0f), EUDSC_PedestalActionType::Sensor_AdvanceRainyDayForCropPlot,
		TEXT("模拟雨天隔日推进(浇灌农田)"), TEXT("Rainy Day Advance (Crops)"), TEXT("验证雨天标记自动触发农田浇水生长"), TEXT("Verify bCountsAsRain Crop Watering"), FLinearColor(0.2f, 0.95f, 0.38f, 1.0f));

	SpawnTeleportPillar(Z5 + FVector(680.0f, -720.0f, 10.0f), 0, TEXT("返回中央总控台"), TEXT("Return To Central Hub"), FLinearColor(0.2f, 0.85f, 1.0f, 1.0f));

	// ========================================================================
	// ZONE 6: User Scalability Presets & Photosensitive Accessibility Lab (-3400, 0)
	// ========================================================================
	const FVector Z6(-3400.0f, 0.0f, 0.0f);
	SpawnZoneSignboard(
		6,
		Z6 + FVector(-650.0f, 0.0f, 10.0f),
		FRotator(0.0f, 0.0f, 0.0f),
		TEXT("展区 6: 画质四档预设、光敏防闪保护与自定义雷击靶场"),
		TEXT("Zone 6: User Scalability Presets, Photosensitive Clamp & Lightning Range"),
		TEXT("• 四档画质预设: 低 / 中 / 高 / 史诗一键缩放粒子密度、体积雾、云速与碰撞精度，修改单项自动识别为自定义档\n• 光敏无障碍保护: 开启防闪保护后将闪电强光严格钳制在 <= 0.10，防止雷暴强光闪屏刺眼\n• 自定义雷击靶场: 点击【触发自定义坐标雷击】测试指定坐标落雷、雷击计数与光敏防闪钳制效果"),
		TEXT("• 4 Quality Presets: Low / Medium / High / Epic scale particles, volumetric fog, cloud speed & collision\n• Photosensitive Protection: bReduceLightningFlashes clamps Flash_Lightning <= 0.10 during storms\n• Lightning Range: Click [Trigger Custom Lightning Strike] to test TriggerLightningStrike"),
		FLinearColor(1.0f, 0.55f, 0.22f, 1.0f));

	SpawnPedestal(Z6 + FVector(-180.0f, -450.0f, 10.0f), EUDSC_PedestalActionType::Scalability_PresetLow,
		TEXT("画质预设: 低档"), TEXT("Quality: Low"), TEXT("粒子 0.35倍 | 关闭体积雾与材质天气"), TEXT("Particles 0.35x | No Volumetric Fog"), FLinearColor(0.45f, 0.65f, 0.85f, 1.0f));
	SpawnPedestal(Z6 + FVector(-180.0f, -150.0f, 10.0f), EUDSC_PedestalActionType::Scalability_PresetMedium,
		TEXT("画质预设: 中档"), TEXT("Quality: Medium"), TEXT("粒子 0.65倍 | 启用体积雾 (0.75倍)"), TEXT("Particles 0.65x | Fog 0.75x"), FLinearColor(0.35f, 0.78f, 0.95f, 1.0f));
	SpawnPedestal(Z6 + FVector(-180.0f, 150.0f, 10.0f), EUDSC_PedestalActionType::Scalability_PresetHigh,
		TEXT("画质预设: 高档"), TEXT("Quality: High"), TEXT("粒子 1.0倍 | 标准体积雾与地表湿润"), TEXT("Particles 1.0x | Full Fog & Wetness"), FLinearColor(0.25f, 0.88f, 1.0f, 1.0f));
	SpawnPedestal(Z6 + FVector(-180.0f, 450.0f, 10.0f), EUDSC_PedestalActionType::Scalability_PresetEpic,
		TEXT("画质预设: 史诗"), TEXT("Quality: Epic"), TEXT("粒子 1.35倍 | 体积雾 1.25倍 | 高精碰撞"), TEXT("Particles 1.35x | High Collision"), FLinearColor(0.68f, 0.45f, 1.0f, 1.0f));

	SpawnPedestal(Z6 + FVector(160.0f, -450.0f, 10.0f), EUDSC_PedestalActionType::Scalability_TogglePhotosensitiveClamp,
		TEXT("切换光敏防闪保护 (<=0.10)"), TEXT("Toggle Photosensitive Clamp"), TEXT("将闪电强光严格钳制在 <= 0.10"), TEXT("Clamp Flash_Lightning <= 0.10"), FLinearColor(0.25f, 0.95f, 0.55f, 1.0f));
	SpawnPedestal(Z6 + FVector(160.0f, -150.0f, 10.0f), EUDSC_PedestalActionType::Scalability_TriggerLightningStrike,
		TEXT("触发自定义坐标雷击"), TEXT("Trigger Lightning Strike"), TEXT("在预设落雷点生成雷击并检验防闪"), TEXT("Call TriggerLightningStrike()"), FLinearColor(1.0f, 0.88f, 0.25f, 1.0f));
	SpawnPedestal(Z6 + FVector(160.0f, 150.0f, 10.0f), EUDSC_PedestalActionType::Scalability_ToggleVolumetricFog,
		TEXT("切换体积雾开关"), TEXT("Toggle Volumetric Fog"), TEXT("实时开关全局体积雾渲染通道"), TEXT("Toggle bEnableVolumetricFog"), FLinearColor(0.35f, 0.82f, 0.92f, 1.0f));
	SpawnPedestal(Z6 + FVector(160.0f, 450.0f, 10.0f), EUDSC_PedestalActionType::OpenWeatherSettings,
		TEXT("打开独立画质设置窗口 [O]"), TEXT("Open Weather Settings UI [O]"), TEXT("打开画质与无障碍设置面板"), TEXT("Open Standalone Settings Modal"), FLinearColor(0.95f, 0.52f, 0.28f, 1.0f));

	SpawnTeleportPillar(Z6 + FVector(720.0f, 660.0f, 10.0f), 0, TEXT("返回中央总控台"), TEXT("Return To Central Hub"), FLinearColor(0.2f, 0.85f, 1.0f, 1.0f));

	// ========================================================================
	// ZONE 7: Lossless Save/Restore, Mid-Transition Blend & QA Stress Lab (-3400, -2400)
	// ========================================================================
	const FVector Z7(-3400.0f, -2400.0f, 0.0f);
	SpawnZoneSignboard(
		7,
		Z7 + FVector(-650.0f, 0.0f, 10.0f),
		FRotator(0.0f, 0.0f, 0.0f),
		TEXT("展区 7: 半途天气过渡无损存档恢复与 9 项自动化质检压测中心"),
		TEXT("Zone 7: Mid-Transition Save/Restore & 9-Suite Automated QA Lab"),
		TEXT("• 三步存档验证: 1.捕获完整快照 -> 2.篡改日期/雷暴/暂停锁 -> 3.无损恢复原日期/天气与暂停锁引用计数\n• 半途过渡恢复: 4.注入 50% 晴转雷暴过渡快照 (10项过渡字段 + 剩余计时 8/16 秒)，验证读档后平滑续播\n• 一键全量压测: 5.运行全部 9 项边界与对抗性自检套件，屏幕与控制台实时输出通过/失败报告"),
		TEXT("• 3-Step Save/Load: 1.Capture Slot -> 2.Mutate Date/Storm/Pause -> 3.Restore Slot losslessly\n• Mid-Transition Resume: 4.Inject 50% Weather Blend Snapshot (10 fields + 8/16s timer) & verify ResumeWeatherTransition\n• Full QA Stress Suite: 5.Run all 9 boundary & adversarial QA suites with instant PASS/FAIL telemetry"),
		FLinearColor(1.0f, 0.35f, 0.58f, 1.0f));

	SpawnPedestal(Z7 + FVector(0.0f, -520.0f, 10.0f), EUDSC_PedestalActionType::SaveLoad_CaptureSlot,
		TEXT("1. 捕获完整存档快照"), TEXT("1. Capture Save Snapshot"), TEXT("将当前时间、气候与状态存入存档槽 A"), TEXT("Call CaptureSaveState(SlotA)"), FLinearColor(0.2f, 0.92f, 0.55f, 1.0f));
	SpawnPedestal(Z7 + FVector(0.0f, -260.0f, 10.0f), EUDSC_PedestalActionType::SaveLoad_MutateWorldState,
		TEXT("2. 篡改日期/天气/暂停锁"), TEXT("2. Mutate World State"), TEXT("改为 2027-11-19 21:40 雷暴并暂停"), TEXT("Mutate to 2027-11-19 Storm + Paused"), FLinearColor(1.0f, 0.55f, 0.2f, 1.0f));
	SpawnPedestal(Z7 + FVector(0.0f, 0.0f, 10.0f), EUDSC_PedestalActionType::SaveLoad_RestoreSlot,
		TEXT("3. 无损恢复存档快照"), TEXT("3. Restore Save Snapshot"), TEXT("读取存档槽 A 无损还原时间天气状态"), TEXT("Call ApplySaveState(SlotA)"), FLinearColor(0.25f, 0.82f, 1.0f, 1.0f));
	SpawnPedestal(Z7 + FVector(0.0f, 260.0f, 10.0f), EUDSC_PedestalActionType::SaveLoad_InjectMidTransition50Pct,
		TEXT("4. 注入50%半途过渡快照"), TEXT("4. Inject 50% Blend State"), TEXT("验证半途读档后 10 项天气过渡平滑续播"), TEXT("Test 10-Field Mid-Transition Resume"), FLinearColor(0.78f, 0.45f, 1.0f, 1.0f));
	SpawnPedestal(Z7 + FVector(0.0f, 520.0f, 10.0f), EUDSC_PedestalActionType::QA_RunAll10StressSuites,
		TEXT("5. 一键运行全部自检压测"), TEXT("5. Run All QA Stress Suites"), TEXT("执行 9 大边界对抗自检并输出验收报告"), TEXT("Execute all 9 QA verification suites"), FLinearColor(0.15f, 1.0f, 0.45f, 1.0f));

	SpawnTeleportPillar(Z7 + FVector(720.0f, 660.0f, 10.0f), 0, TEXT("返回中央总控台"), TEXT("Return To Central Hub"), FLinearColor(0.2f, 0.85f, 1.0f, 1.0f));

	if (AUDSC_LevelGameState* LevelGS = World->GetGameState<AUDSC_LevelGameState>())
	{
		LevelGS->RefreshSkyEnvironmentRig();
	}
}

void AUDSC_LevelArenaBuilder::BuildShowcaseArena()
{
	UWorld* World = GetWorld();
	if (!World) return;

	ClearShowcaseArena();
	BuildStaticArenaGeometry();
	if (HasAuthority())
	{
		BuildAuthorityInteractiveActors();
	}
}

#if WITH_EDITOR
bool AUDSC_LevelArenaBuilder::RegenerateShowcaseMap()
{
	return RegenerateShowcaseMapAsset(nullptr);
}

bool AUDSC_LevelArenaBuilder::RegenerateShowcaseMapAsset(FString* OutError)
{
	if (!GEngine)
	{
		if (OutError) *OutError = TEXT("GEngine is not initialized yet");
		return false;
	}

	const FString MapPackagePath = TEXT("/UDSController/UDSCLevel/L_UDSC_Showcase");
	const FString MapFileName = FPackageName::LongPackageNameToFilename(MapPackagePath, FPackageName::GetMapPackageExtension());

	IFileManager::Get().MakeDirectory(*FPaths::GetPath(MapFileName), true);
	if (UPackage* ExistingPkg = FindPackage(nullptr, *MapPackagePath))
	{
		ResetLoaders(ExistingPkg);
		if (UWorld* ExistingWorld = UWorld::FindWorldInPackage(ExistingPkg))
		{
			ExistingWorld->CleanupWorld();
			ExistingWorld->ClearFlags(RF_Public | RF_Standalone);
			ExistingWorld->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional | REN_AllowPackageLinkerMismatch);
		}
		const FName EvictedPkgName = MakeUniqueObjectName(nullptr, UPackage::StaticClass(), FName(TEXT("/Temp/Evicted_L_UDSC_Showcase")));
		ExistingPkg->Rename(*EvictedPkgName.ToString(), nullptr, REN_DontCreateRedirectors | REN_NonTransactional | REN_AllowPackageLinkerMismatch);
	}
	if (FPaths::FileExists(MapFileName))
	{
		IFileManager::Get().Delete(*MapFileName, false, true, true);
	}

	UPackage* MapPkg = CreatePackage(*MapPackagePath);
	if (!MapPkg)
	{
		if (OutError) *OutError = TEXT("Failed to create package /UDSController/UDSCLevel/L_UDSC_Showcase");
		return false;
	}

	UWorld* MapWorld = FindObject<UWorld>(MapPkg, TEXT("L_UDSC_Showcase"));
	if (!MapWorld)
	{
		MapWorld = UWorld::CreateWorld(EWorldType::None, false, TEXT("L_UDSC_Showcase"), MapPkg, false);
	}
	if (!MapWorld)
	{
		if (OutError) *OutError = TEXT("Failed to create L_UDSC_Showcase UWorld");
		return false;
	}

	MapWorld->SetFlags(RF_Public | RF_Standalone);
	if (MapWorld->PersistentLevel)
	{
		MapWorld->PersistentLevel->ClearFlags(RF_Public | RF_Standalone);
		MapWorld->PersistentLevel->SetFlags(RF_Transactional);
	}
	if (AWorldSettings* WS = MapWorld->GetWorldSettings())
	{
		WS->DefaultGameMode = AUDSC_LevelGameMode::StaticClass();
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	MapWorld->SpawnActor<AUDSC_LevelFallbackSkyActor>(
		AUDSC_LevelFallbackSkyActor::StaticClass(),
		FVector::ZeroVector,
		FRotator::ZeroRotator,
		SpawnParams);

	AUDSC_LevelArenaBuilder* Builder = MapWorld->SpawnActor<AUDSC_LevelArenaBuilder>(
		AUDSC_LevelArenaBuilder::StaticClass(),
		FVector::ZeroVector,
		FRotator::ZeroRotator,
		SpawnParams);
	if (Builder)
	{
		Builder->bAutoBuildOnBeginPlay = true;
		Builder->BuildStaticArenaGeometry();
		Builder->EnsureSpacedPlayerStarts();
	}

	MapPkg->MarkPackageDirty();

	FSavePackageArgs SaveArgs;
	SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
	const bool bSaved = UPackage::SavePackage(MapPkg, MapWorld, *MapFileName, SaveArgs);
	MapWorld->DestroyWorld(false);

	if (!bSaved || !FPaths::FileExists(MapFileName))
	{
		if (OutError) *OutError = FString::Printf(TEXT("SavePackage failed for %s"), *MapFileName);
		return false;
	}
	return true;
}
#endif
