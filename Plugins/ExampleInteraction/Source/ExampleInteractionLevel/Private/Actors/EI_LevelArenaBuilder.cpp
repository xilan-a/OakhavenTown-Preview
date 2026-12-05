// Copyright Epic Games, Inc. All Rights Reserved.

#include "Actors/EI_LevelArenaBuilder.h"
#include "Actors/EI_LevelInteractableActor.h"
#include "Actors/EI_LevelPureInterfaceActor.h"
#include "Actors/EI_LevelHybridInterfaceActor.h"
#include "Actors/EI_LevelRivalBotPawn.h"
#include "Utils/EI_LevelTags.h"
#include "Actors/EI_LevelGuideSignActor.h"
#include "Components/EI_InteractorComponent.h"
#include "Components/EI_InteractableComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Utils/EI_LevelFontUtils.h"
#include "UObject/ConstructorHelpers.h"
#include "Engine/DirectionalLight.h"
#include "Engine/SkyLight.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Net/UnrealNetwork.h"

AEI_LevelArenaBuilder::AEI_LevelArenaBuilder()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	bAlwaysRelevant = true;

	USceneComponent* SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	RootComponent = SceneRoot;

	ArenaFloorMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ArenaFloorMesh"));
	ArenaFloorMesh->SetupAttachment(RootComponent);
	ArenaFloorMesh->SetRelativeLocation(FVector(0.0f, 0.0f, -10.0f));
	ArenaFloorMesh->SetRelativeScale3D(FVector(80.0f, 60.0f, 0.2f));
	ArenaFloorMesh->SetCollisionProfileName(TEXT("BlockAll"));
	ArenaFloorMesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	ArenaFloorMesh->SetNetAddressable();
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMeshFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (CubeMeshFinder.Succeeded())
	{
		CachedCubeMesh = CubeMeshFinder.Object;
		ArenaFloorMesh->SetStaticMesh(CachedCubeMesh);
	}
}

void AEI_LevelArenaBuilder::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AEI_LevelArenaBuilder, RivalBotInstance);
	DOREPLIFETIME(AEI_LevelArenaBuilder, StationA1_Press);
	DOREPLIFETIME(AEI_LevelArenaBuilder, StationB2_TimedWindow);
	DOREPLIFETIME(AEI_LevelArenaBuilder, StationD2_SolidWallStation);
	DOREPLIFETIME(AEI_LevelArenaBuilder, StationF1_Exclusive);
	DOREPLIFETIME(AEI_LevelArenaBuilder, StationF2_SafeBox);
}

void AEI_LevelArenaBuilder::BeginPlay()
{
	Super::BeginPlay();
	if (ArenaFloorMesh)
	{
		ArenaFloorMesh->SetWorldLocation(FVector(0.0f, 0.0f, -10.0f));
		ArenaFloorMesh->SetWorldRotation(FRotator::ZeroRotator);
		ArenaFloorMesh->SetWorldScale3D(FVector(80.0f, 60.0f, 0.2f));
		FEI_LevelFontUtils::ApplyColorToMesh(ArenaFloorMesh, FLinearColor(0.04f, 0.05f, 0.07f));
	}
	if (!bAutoBuildOnBeginPlay) return;

	if (HasAuthority())
	{
		ClearBuiltLab();
	}
	else if (UWorld* World = GetWorld())
	{
		TArray<AActor*> TaggedWalls;
		UGameplayStatics::GetAllActorsWithTag(World, FName(TEXT("EI_ArenaGeometry")), TaggedWalls);
		for (AActor* OldWall : TaggedWalls)
		{
			if (IsValid(OldWall) && OldWall != this) OldWall->Destroy();
		}
	}

	// 静态几何体（地板、地垫、外墙、隔断墙、D2测试墙体）在服务端与客户端本地均独立构建
	BuildFloorAndWalls();

	// 交互展台、中央引导牌、各分区展品及假人均属于网络同步实体，仅在权威服务端构建
	if (HasAuthority())
	{
		BuildCentralHub();
		BuildZoneA();
		BuildZoneB();
		BuildZoneC();
		BuildZoneD();
		BuildZoneE();
		BuildZoneF();
	}
}

void AEI_LevelArenaBuilder::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (IsValid(ManagedRivalBotPC))
	{
		ManagedRivalBotPC->UnPossess();
		ManagedRivalBotPC->Destroy();
		ManagedRivalBotPC = nullptr;
	}
	Super::EndPlay(EndPlayReason);
}

void AEI_LevelArenaBuilder::RebuildEntireLabInEditor()
{
	BuildEntireLab();
}

void AEI_LevelArenaBuilder::ClearBuiltLab()
{
	if (IsValid(ManagedRivalBotPC))
	{
		ManagedRivalBotPC->UnPossess();
		ManagedRivalBotPC->Destroy();
		ManagedRivalBotPC = nullptr;
	}

	for (AActor* Act : SpawnedArenaActors)
	{
		if (IsValid(Act)) Act->Destroy();
	}
	SpawnedArenaActors.Empty();

	// 彻底扫描并销毁 .umap 存档中上次构建遗留的所有旧演示 Actor，杜绝旧默认文本残留
	if (UWorld* World = GetWorld())
	{
		TArray<UClass*> ClassesToClean = {
			AEI_LevelInteractableActor::StaticClass(),
			AEI_LevelPureInterfaceActor::StaticClass(),
			AEI_LevelHybridInterfaceActor::StaticClass(),
			AEI_LevelGuideSignActor::StaticClass(),
			AEI_LevelRivalBotPawn::StaticClass()
		};
		for (UClass* Cls : ClassesToClean)
		{
			TArray<AActor*> Found;
			UGameplayStatics::GetAllActorsOfClass(World, Cls, Found);
			for (AActor* OldAct : Found)
			{
				if (IsValid(OldAct) && OldAct != this)
				{
					OldAct->Destroy();
				}
			}
		}

		TArray<AActor*> TaggedWalls;
		UGameplayStatics::GetAllActorsWithTag(World, FName(TEXT("EI_ArenaGeometry")), TaggedWalls);
		for (AActor* OldWall : TaggedWalls)
		{
			if (IsValid(OldWall) && OldWall != this)
			{
				OldWall->Destroy();
			}
		}
	}

	RivalBotInstance = nullptr;
	StationA1_Press = nullptr;
	StationB2_TimedWindow = nullptr;
	StationD2_SolidWallStation = nullptr;
	StationF1_Exclusive = nullptr;
	StationF2_SafeBox = nullptr;
}

void AEI_LevelArenaBuilder::BuildEntireLab()
{
	ClearBuiltLab();

	BuildFloorAndWalls();
	BuildCentralHub();
	BuildZoneA();
	BuildZoneB();
	BuildZoneC();
	BuildZoneD();
	BuildZoneE();
	BuildZoneF();
}

AActor* AEI_LevelArenaBuilder::SpawnStaticWall(FVector Location, FVector Extents, const FString& DebugName, const FLinearColor& Color)
{
	UWorld* World = GetWorld();
	if (!World) return nullptr;

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AActor* WallActor = World->SpawnActor<AActor>(AActor::StaticClass(), Location, FRotator::ZeroRotator, Params);
	if (!WallActor) return nullptr;

	WallActor->Tags.AddUnique(FName(TEXT("EI_ArenaGeometry")));
	WallActor->SetReplicates(false);
	WallActor->SetReplicatingMovement(false);

	UStaticMeshComponent* MeshComp = NewObject<UStaticMeshComponent>(WallActor, FName(*DebugName));
	WallActor->SetRootComponent(MeshComp);
	MeshComp->RegisterComponent();
	MeshComp->SetIsReplicated(false);

	if (!IsValid(CachedCubeMesh)) CachedCubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (IsValid(CachedCubeMesh)) MeshComp->SetStaticMesh(CachedCubeMesh);

	MeshComp->SetWorldLocation(Location);
	MeshComp->SetWorldScale3D(FVector(Extents.X / 100.0f, Extents.Y / 100.0f, Extents.Z / 100.0f));
	if (DebugName.StartsWith(TEXT("Carpet_")))
	{
		MeshComp->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		MeshComp->SetCollisionResponseToAllChannels(ECR_Ignore);
		MeshComp->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
		MeshComp->CanCharacterStepUpOn = ECB_No;
	}
	else
	{
		MeshComp->SetCollisionProfileName(TEXT("BlockAll"));
		MeshComp->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	}
	FEI_LevelFontUtils::ApplyColorToMesh(MeshComp, Color);

	SpawnedArenaActors.Add(WallActor);
	return WallActor;
}

AActor* AEI_LevelArenaBuilder::SpawnZoneBanner(FVector Location, FRotator Rotation, const FString& ZoneTitle, const FString& ZoneDesc, FColor TextColor)
{
	UWorld* World = GetWorld();
	if (!World) return nullptr;

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AEI_LevelGuideSignActor* Banner = World->SpawnActor<AEI_LevelGuideSignActor>(AEI_LevelGuideSignActor::StaticClass(), Location, Rotation, Params);
	if (Banner)
	{
		const FString FullText = FString::Printf(TEXT("【%s】\n%s"), *ZoneTitle, *ZoneDesc);
		Banner->SetBannerInfo(FText::FromString(FullText), TextColor, 30.0f);
		SpawnedArenaActors.Add(Banner);
	}
	return Banner;
}

AEI_LevelInteractableActor* AEI_LevelArenaBuilder::SpawnPedestal(
	FVector Location,
	const FString& Name,
	const FString& Instruction,
	const FString& ExpectedResult,
	const FLinearColor& PedestalColor)
{
	UWorld* World = GetWorld();
	if (!World) return nullptr;

	// 自动抬升底座 Z + 45cm 使其完整立于地面之上，并自动朝向玩家走廊（北区朝 +Y 90°，南区朝 -Y -90°）
	const FVector AdjustedLoc(Location.X, Location.Y, Location.Z + 45.0f);
	const FRotator FacingRot(0.0f, (Location.Y < 0.0f) ? 90.0f : -90.0f, 0.0f);

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AEI_LevelInteractableActor* Pedestal = World->SpawnActor<AEI_LevelInteractableActor>(
		AEI_LevelInteractableActor::StaticClass(), AdjustedLoc, FacingRot, Params);
	if (!Pedestal) return nullptr;

	Pedestal->SetDisplayNameAndTooltip(FText::FromString(Name), FText::FromString(Instruction));
	Pedestal->SetQAGuide(Instruction, ExpectedResult, PedestalColor);
	SpawnedArenaActors.Add(Pedestal);
	return Pedestal;
}

AEI_LevelRivalBotPawn* AEI_LevelArenaBuilder::EnsureRivalBotSpawned()
{
	if (!HasAuthority()) return nullptr;

	UWorld* World = GetWorld();
	if (!World) return nullptr;

	if (IsValid(RivalBotInstance)) return RivalBotInstance;

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	RivalBotInstance = World->SpawnActor<AEI_LevelRivalBotPawn>(AEI_LevelRivalBotPawn::StaticClass(), FVector(-2400.0f, -2120.0f, 90.0f), FRotator(0.0f, -90.0f, 0.0f), Params);
	if (IsValid(RivalBotInstance))
	{
		RivalBotInstance->BindValidationDelegate();
		if (World->IsGameWorld())
		{
			// 复用单个受控假 PC，杜绝反复召唤/踢出假人导致 PlayerControllerList 无限泄漏
			if (!IsValid(ManagedRivalBotPC))
			{
				ManagedRivalBotPC = World->SpawnActor<APlayerController>(APlayerController::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, Params);
			}
			if (IsValid(ManagedRivalBotPC))
			{
				ManagedRivalBotPC->Possess(RivalBotInstance);
			}
		}
		SpawnedArenaActors.Add(RivalBotInstance);
	}
	return RivalBotInstance;
}

void AEI_LevelArenaBuilder::BuildFloorAndWalls()
{
	if (UWorld* World = GetWorld())
	{
		if (!UGameplayStatics::GetActorOfClass(World, ADirectionalLight::StaticClass()))
		{
			FActorSpawnParameters LightParams;
			LightParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			if (ADirectionalLight* DirLight = World->SpawnActor<ADirectionalLight>(ADirectionalLight::StaticClass(), FVector(0.f, 0.f, 800.f), FRotator(-50.f, -35.f, 0.f), LightParams))
			{
				if (UDirectionalLightComponent* Comp = Cast<UDirectionalLightComponent>(DirLight->GetLightComponent()))
				{
					Comp->SetMobility(EComponentMobility::Movable);
					Comp->SetIntensity(6.0f);
				}
				SpawnedArenaActors.Add(DirLight);
			}
		}
		if (!UGameplayStatics::GetActorOfClass(World, ASkyLight::StaticClass()))
		{
			FActorSpawnParameters SkyParams;
			SkyParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			if (ASkyLight* Sky = World->SpawnActor<ASkyLight>(ASkyLight::StaticClass(), FVector(0.f, 0.f, 500.f), FRotator::ZeroRotator, SkyParams))
			{
				if (USkyLightComponent* Comp = Sky->GetLightComponent())
				{
					Comp->SetMobility(EComponentMobility::Movable);
					Comp->bLowerHemisphereIsBlack = false;
					Comp->SetIntensity(2.0f);
					Comp->RecaptureSky();
				}
				SpawnedArenaActors.Add(Sky);
			}
		}
	}

	// 7 大功能区彩色地垫 (Zone Carpets)（主地面已由 ArenaFloorMesh 提供，移除冗余 Floor_Main 消除 Z-Fighting）
	SpawnStaticWall(FVector(0.0f, 0.0f, 1.0f), FVector(1600.0f, 1400.0f, 2.0f), TEXT("Carpet_Hub"), FLinearColor(0.02f, 0.22f, 0.28f));
	SpawnStaticWall(FVector(2000.0f, -1800.0f, 1.0f), FVector(1700.0f, 1400.0f, 2.0f), TEXT("Carpet_ZoneA"), FLinearColor(0.04f, 0.16f, 0.35f));
	SpawnStaticWall(FVector(0.0f, -1800.0f, 1.0f), FVector(1700.0f, 1400.0f, 2.0f), TEXT("Carpet_ZoneB"), FLinearColor(0.32f, 0.16f, 0.02f));
	SpawnStaticWall(FVector(0.0f, 1800.0f, 1.0f), FVector(1700.0f, 1400.0f, 2.0f), TEXT("Carpet_ZoneC"), FLinearColor(0.22f, 0.06f, 0.35f));
	SpawnStaticWall(FVector(2000.0f, 1800.0f, 1.0f), FVector(1700.0f, 1400.0f, 2.0f), TEXT("Carpet_ZoneD"), FLinearColor(0.04f, 0.25f, 0.12f));
	SpawnStaticWall(FVector(-2000.0f, 1800.0f, 1.0f), FVector(1700.0f, 1400.0f, 2.0f), TEXT("Carpet_ZoneE"), FLinearColor(0.30f, 0.25f, 0.03f));
	SpawnStaticWall(FVector(-2000.0f, -1800.0f, 1.0f), FVector(1700.0f, 1400.0f, 2.0f), TEXT("Carpet_ZoneF"), FLinearColor(0.32f, 0.05f, 0.07f));

	// 外围四周高墙
	const FLinearColor OuterWallColor(0.10f, 0.12f, 0.15f);
	SpawnStaticWall(FVector(0.0f, -3000.0f, 300.0f), FVector(8000.0f, 40.0f, 600.0f), TEXT("Wall_North"), OuterWallColor);
	SpawnStaticWall(FVector(0.0f, 3000.0f, 300.0f), FVector(8000.0f, 40.0f, 600.0f), TEXT("Wall_South"), OuterWallColor);
	SpawnStaticWall(FVector(-4000.0f, 0.0f, 300.0f), FVector(40.0f, 6000.0f, 600.0f), TEXT("Wall_West"), OuterWallColor);
	SpawnStaticWall(FVector(4000.0f, 0.0f, 300.0f), FVector(40.0f, 6000.0f, 600.0f), TEXT("Wall_East"), OuterWallColor);

	// 展区隔断墙
	const FLinearColor DivWallColor(0.16f, 0.20f, 0.26f);
	SpawnStaticWall(FVector(2000.0f, -1000.0f, 150.0f), FVector(1400.0f, 20.0f, 300.0f), TEXT("Div_ZoneA_Top"), DivWallColor);
	SpawnStaticWall(FVector(-2000.0f, -1000.0f, 150.0f), FVector(1400.0f, 20.0f, 300.0f), TEXT("Div_ZoneF_Top"), DivWallColor);
	SpawnStaticWall(FVector(2000.0f, 1000.0f, 150.0f), FVector(1400.0f, 20.0f, 300.0f), TEXT("Div_ZoneD_Bottom"), DivWallColor);
	SpawnStaticWall(FVector(-2000.0f, 1000.0f, 150.0f), FVector(1400.0f, 20.0f, 300.0f), TEXT("Div_ZoneE_Bottom"), DivWallColor);

	// D2: 视线遮挡实验静态几何体（实心高红墙与 90cm 橙色矮挡板，靠近高柜前方确保主射线必挡、双终点回退必过）
	SpawnStaticWall(FVector(1780.0f, 2180.0f, 150.0f), FVector(160.0f, 20.0f, 300.0f), TEXT("D2_SolidWall"), FLinearColor(0.55f, 0.12f, 0.12f));
	SpawnStaticWall(FVector(1980.0f, 2290.0f, 45.0f), FVector(140.0f, 20.0f, 90.0f), TEXT("D2_LowBarrier45cm"), FLinearColor(0.85f, 0.45f, 0.05f));
}

void AEI_LevelArenaBuilder::BuildCentralHub()
{
	UWorld* World = GetWorld();
	if (!World) return;

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AEI_LevelGuideSignActor* SignActor = World->SpawnActor<AEI_LevelGuideSignActor>(AEI_LevelGuideSignActor::StaticClass(), FVector(380.0f, 0.0f, 130.0f), FRotator(0.0f, 180.0f, 0.0f), Params);
	if (SignActor)
	{
		SpawnedArenaActors.Add(SignActor);
	}
}

void AEI_LevelArenaBuilder::BuildZoneA()
{
	const FLinearColor ZoneAColor(0.10f, 0.42f, 0.85f);
	SpawnZoneBanner(
		FVector(2000.0f, -1050.0f, 220.0f),
		FRotator(0.0f, -90.0f, 0.0f),
		TEXT("Zone A : 基础交互方式与按键手感测试区 (东北蓝区)"),
		TEXT("体验：点按开关 / 按住读条 / 轻点与长按二合一 / 松手缓慢回退阀门 / 一指按住五连冠跑道 / 按住无限连采"),
		FColor(100, 200, 255));

	// A1: 短按
	AEI_LevelInteractableActor* A1 = SpawnPedestal(
		FVector(1400.0f, -2300.0f, 0.0f),
		TEXT("A1_短按开关 [点按 1 下 E]"),
		TEXT("① 走近点按 1 下 [E] 键立即触发；② 在半秒内故意快速连按第 2 下 [E] 键"),
		TEXT("① 第1下瞬间变绿完成(无多余进度条)；② 半秒内的第2下被冷却锁拦截，提示 Cooldown Active"),
		ZoneAColor);
	if (A1)
	{
		A1->SetupAsPress(0.5f);
		StationA1_Press = A1;
	}

	// A2: 标准长按 (关掉自动串联，专门测预按住防撕裂)
	AEI_LevelInteractableActor* A2 = SpawnPedestal(
		FVector(1700.0f, -2300.0f, 0.0f),
		TEXT("A2_长按读条台 [按住 E 满 1.5秒]"),
		TEXT("① 对准按住 [E] 键不松手满 1.5 秒；② 退后两步，在空气中先按住 [E] 不放再走近本台"),
		TEXT("① 按满 1.5 秒变绿完成，半途松手立刻清零；② 空气中提前按住走近时进度严格保持 0% 不偷跑"),
		ZoneAColor);
	if (A2)
	{
		A2->SetupAsHold(1.5f, 1.0f);
		A2->InteractableComponent->InteractableData.SetKeyOverride(false, false, false);
		A2->InteractableComponent->InteractableData.InteractionKey.Reset();
		A2->InteractableComponent->RefreshInteractableData();
		A2->InteractableComponent->CacheInteractionKey();
	}

	// A3: 短按+长按复合
	AEI_LevelInteractableActor* A3 = SpawnPedestal(
		FVector(2000.0f, -2300.0f, 0.0f),
		TEXT("A3_轻点/长按二合一 [轻点E 或 按住E 1.8秒]"),
		TEXT("① 测短按：快速轻点 1 下 [E] 立刻松手(<0.3秒)；② 测放弃：按住 1 秒松手；③ 测长按：按住满 1.8 秒"),
		TEXT("① 轻点松手触发「短按成功」且不闪进度条；② 按1秒松手取消；③ 按满 1.8 秒触发「长按成功」"),
		ZoneAColor);
	if (A3) A3->SetupAsPressAndHold(0.3f, 1.8f);

	// A4: 阻尼衰减长按
	AEI_LevelInteractableActor* A4 = SpawnPedestal(
		FVector(2300.0f, -2300.0f, 0.0f),
		TEXT("A4_松手缓慢回退阀门 [按住E蓄力，松手慢退]"),
		TEXT("① 按住 [E] 把进度充到 70% 左右然后【故意松手】；② 看它往回掉，在没掉光前【再次按住 E】补满"),
		TEXT("① 松手后进度不清零，而是每秒缓慢回退 40%(球变红)；② 再次按住可接着剩余进度补满变绿"),
		ZoneAColor);
	if (A4) A4->SetupAsHoldWithDecay(2.5f, 0.4f);

	// A5: 零时长容错
	AEI_LevelInteractableActor* A5 = SpawnPedestal(
		FVector(2600.0f, -2300.0f, 0.0f),
		TEXT("A5_零秒长按防卡死台 [点按 1 下 E]"),
		TEXT("模拟策划把「长按时长」误填成 0.0 秒的极端情况，走近按 1 下 [E] 键测试"),
		TEXT("程序不会除以 0 崩溃或卡死，按下瞬间直接按 100% 完成变绿"),
		ZoneAColor);
	if (A5) A5->SetupAsHold(0.0f, 0.5f);

	// A6: 连续长按串联跑道 (5根柱子均通过 SetKeyOverride 开启自动串联与输入消耗)
	for (int32 i = 0; i < 5; ++i)
	{
		const float X = 1500.0f + i * 200.0f;
		const FString ModeDesc = (i == 0 || i == 3) ? TEXT("短按秒开") : (i == 2 ? TEXT("复合转长按1s") : TEXT("长按1s"));
		AEI_LevelInteractableActor* Col = SpawnPedestal(
			FVector(X, -1400.0f, 0.0f),
			FString::Printf(TEXT("A6_跑道第%d柱(%s) [全程按住E别松手]"), i + 1, *ModeDesc),
			TEXT("站在第 1 柱前，【手指一直按住 E 键千万别松手】，按 D 键向右横移走过全部 5 根柱子！"),
			TEXT("全程不用松手重按！走过短按柱秒触发，走过长按柱自动开始读条，5 根柱子依次变绿通关！"),
			FLinearColor(0.05f, 0.60f, 0.90f));
		if (Col)
		{
			if (i == 0 || i == 3) Col->SetupAsPress(0.2f);
			else if (i == 2) Col->SetupAsPressAndHold(0.2f, 1.0f);
			else Col->SetupAsHold(1.0f, 0.2f);
			Col->InteractableComponent->InteractableData.SetKeyOverride(true, false, true);
			Col->InteractableComponent->InteractableData.InteractionKey.Reset();
			Col->InteractableComponent->RefreshInteractableData();
			Col->InteractableComponent->CacheInteractionKey();
		}
	}

	// A7: 持续按住无限循环台 (通过 SetKeyOverride 开启 Repeat)
	AEI_LevelInteractableActor* A7 = SpawnPedestal(
		FVector(2500.0f, -1400.0f, 0.0f),
		TEXT("A7_自动连刷矿机 [按住 E 不放连续完成]"),
		TEXT("走近展台，【一直按住 E 键不松手】保持 3 秒以上（类似持续伐木/挖矿）"),
		TEXT("不用松手重按！每 0.8 秒自动跑满完成 1 次并立即开启下一轮读条，可连续完成多次"),
		ZoneAColor);
	if (A7)
	{
		A7->SetupAsHold(0.8f, 0.0f);
		A7->InteractableComponent->InteractableData.SetKeyOverride(false, true, false);
		A7->InteractableComponent->InteractableData.InteractionKey.Reset();
		A7->InteractableComponent->RefreshInteractableData();
		A7->InteractableComponent->CacheInteractionKey();
	}

	// A8: 输入强制消耗台 (通过 SetKeyOverride 开启 Consume)
	AEI_LevelInteractableActor* A8 = SpawnPedestal(
		FVector(2700.0f, -1400.0f, 0.0f),
		TEXT("A8_单次防连触开关 [按住 E 不放也只触发1次]"),
		TEXT("按下 [E] 键触发后，手指故意【继续死死按住 E 键不松手】"),
		TEXT("触发 1 次后系统自动切断并消耗掉本次按键输入，一直按着也绝不会误触第 2 次"),
		ZoneAColor);
	if (A8)
	{
		A8->SetupAsPress(0.5f);
		A8->InteractableComponent->InteractableData.SetKeyOverride(false, false, true);
		A8->InteractableComponent->InteractableData.InteractionKey.Reset();
		A8->InteractableComponent->RefreshInteractableData();
		A8->InteractableComponent->CacheInteractionKey();
	}
}

void AEI_LevelArenaBuilder::BuildZoneB()
{
	const FLinearColor ZoneBColor(0.88f, 0.42f, 0.05f);
	SpawnZoneBanner(
		FVector(0.0f, -1050.0f, 220.0f),
		FRotator(0.0f, -90.0f, 0.0f),
		TEXT("Zone B : QTE 狂按、两段式时机校准 & 子弹时间区 (中北橙区)"),
		TEXT("体验：B1 连续快速狂按E键 / B2 按第1下E启动游标、进区按第2下E刹停 / B3 0.25x慢动作弹反 / B4 双假人隔离"),
		FColor(255, 180, 60));

	// B1: 高频连打
	AEI_LevelInteractableActor* B1 = SpawnPedestal(
		FVector(-600.0f, -2300.0f, 0.0f),
		TEXT("B1_QTE狂按发电机 [连续快速狂按 E 键！勿长按]"),
		TEXT("① 测成功：不要长按！用手指【连续、快速点按 E 键】(连按约7~8下)把蓄力槽顶满！② 测失败：只按1下[E]然后停手等它漏光"),
		TEXT("① 每点按1下[E]猛涨20%，顶满100%变绿成功(MashSuccess)；② 停手后漏光到0%变红失败(MashFail)"),
		ZoneBColor);
	if (B1) B1->SetupAsMash(3.0f, 0.20f, 0.35f, 12.0f);

	// B2: 时机校准终端
	AEI_LevelInteractableActor* B2 = SpawnPedestal(
		FVector(-200.0f, -2300.0f, 0.0f),
		TEXT("B2_时机校准仪 [第1下按E启动游标 -> 进区按第2下E刹停]"),
		TEXT("【按两下E玩法】① 先点按 1 下 [E] 松手启动游标▲；② 盯住下方校准尺，当游标▲移动到【▒40%~85%合格区】或【★60%~70%完美区】时，立刻再点按 1 下 [E] 刹停！"),
		TEXT("在 ★60~70%区按第2下E触发「完美甜点大成功」；在 ▒40~85%区按触发「普通成功」；太早按或超时不按触发「失败」"),
		ZoneBColor);
	if (B2)
	{
		B2->SetupAsTimedWindow(2.5f, 0.4f, 0.85f, 0.6f, 0.7f, 0.5f);
		StationB2_TimedWindow = B2;
	}

	// B3: 蒙太奇子弹时间 QTE 假人
	AEI_LevelInteractableActor* B3 = SpawnPedestal(
		FVector(200.0f, -2300.0f, 0.0f),
		TEXT("B3_慢动作弹反台 [第1下按E开0.25x慢动作 -> 进区按第2下E]"),
		TEXT("① 第1步：点按 1 下 [E] 开启全场 0.25 倍慢动作(子弹时间)，游标▲开始移动；② 第2步：等游标▲走到【55%~70%★完美区】时，再点按 1 下 [E] 弹反！"),
		TEXT("开启瞬间全场变慢为 0.25 倍速；按中第 2 下 [E]（或时间结束）后，全场自动恢复 1.0 倍正常速度！"),
		FLinearColor(0.95f, 0.25f, 0.10f));
	if (B3)
	{
		B3->SetupAsPress(0.2f);
		B3->SpecialRole = EEI_DemoStationSpecialRole::BulletTimeNotifyQTE;
		if (B3->InteractableComponent)
		{
			B3->InteractableComponent->InteractableData.TimedWindowStart = 0.35f;
			B3->InteractableComponent->InteractableData.TimedWindowEnd = 0.85f;
			B3->InteractableComponent->InteractableData.TimedSweetSpotStart = 0.55f;
			B3->InteractableComponent->InteractableData.TimedSweetSpotEnd = 0.70f;
			B3->InteractableComponent->RefreshInteractableData();
		}
	}

	// B4: 多角色共享 Notify 并发假人甲 & 乙
	AEI_LevelInteractableActor* B4A = SpawnPedestal(
		FVector(520.0f, -2300.0f, 0.0f),
		TEXT("B4_左：甲号假人 [第1下按E同时启动甲乙 -> 进区再按E只完成甲]"),
		TEXT("① 对准本【甲号假人】先点按 1 下 [E]，使甲和右边的乙同时开始跑游标；② 保持对准【甲】，等游标进【30%~85%区】时再点按 1 下 [E] 让甲成功，故意不管乙！"),
		TEXT("左边的【甲】立刻变绿成功，而右边的【乙】绝不会被甲传染误判，乙会自己跑完时间并正常变红报超时失败！"),
		ZoneBColor);
	AEI_LevelInteractableActor* B4B = SpawnPedestal(
		FVector(680.0f, -2300.0f, 0.0f),
		TEXT("B4_右：乙号对照靶 [请去操作左边的甲，观察我会不会串台]"),
		TEXT("我是甲号假人的对照观察靶（和甲共用同一个动画通知资产）。请去对左边的【甲】按 E，不要按我！"),
		TEXT("当你在左边让【甲】成功时，我不会被串台污染，我会在时间跑完后正常显示「超时失败(TimedFail)」"),
		ZoneBColor);
	if (B4A && B4B)
	{
		B4A->SetupAsPress(0.2f);
		B4A->SpecialRole = EEI_DemoStationSpecialRole::SharedNotifyConcurrency;
		B4A->LinkedPartnerStation = B4B;
		if (B4A->InteractableComponent)
		{
			B4A->InteractableComponent->InteractableData.TimedWindowStart = 0.30f;
			B4A->InteractableComponent->InteractableData.TimedWindowEnd = 0.85f;
			B4A->InteractableComponent->InteractableData.TimedSweetSpotStart = 0.50f;
			B4A->InteractableComponent->InteractableData.TimedSweetSpotEnd = 0.70f;
			B4A->InteractableComponent->RefreshInteractableData();
		}
		B4B->SetupAsTimedWindow(2.5f, 0.3f, 0.85f, 0.5f, 0.7f, 0.5f);
	}

	// B5: 动画帧擦除手轮
	AEI_LevelInteractableActor* B5 = SpawnPedestal(
		FVector(0.0f, -1400.0f, 0.0f),
		TEXT("B5_进度驱动动作手轮 [按住E看头顶球随进度旋转放大]"),
		TEXT("按住 [E] 键不放，观察头顶球体如何随着进度条同步放大并旋转；按到一半松手，观察球体如何平滑倒退回原样"),
		TEXT("按住或回退时头顶球丝滑旋转缩放（平滑插值 Tick 运行中）；静止在 0% 或 100% 时自动休眠零开销"),
		ZoneBColor);
	if (B5)
	{
		B5->SetupAsHoldWithDecay(2.0f, 0.5f);
		B5->InteractableComponent->InteractableData.bEnableAnimationScrubbing = true;
	}
}

void AEI_LevelArenaBuilder::BuildZoneC()
{
	const FLinearColor ZoneCColor(0.55f, 0.18f, 0.85f);
	SpawnZoneBanner(
		FVector(0.0f, 1050.0f, 220.0f),
		FRotator(0.0f, 90.0f, 0.0f),
		TEXT("Zone C : 六阶段完整生命周期 & 自动走位对齐区 (中南紫区)"),
		TEXT("体验：C1 自动转身对位(青) -> 前摇(黄) -> 读条(蓝) -> 收尾防打断(绿) -> 冷却(灰) / C2 失败退场硬直锁定期"),
		FColor(210, 140, 255));

	// C1: 六阶段全生命周期工作台
	AEI_LevelInteractableActor* C1 = SpawnPedestal(
		FVector(-400.0f, 2200.0f, 0.0f),
		TEXT("C1_六阶段全流程演武台 [站歪一点按住E不放，变绿时猛甩鼠标]"),
		TEXT("① 故意站在展台侧面偏斜处，【一直按住 E 键不放】；② 看前 1.5 秒自动转身对齐且进度锁 0%；③ 等读满变绿进入 1.2 秒收尾期时，立刻猛甩鼠标移开视线！"),
		TEXT("球色依次变：青(对齐0.8s)->黄(前摇0.7s)->蓝(读条1.5s)->绿(收尾1.2s)->灰(冷却2s)；变绿收尾期移开视线绝不打断！"),
		ZoneCColor);
	if (C1) C1->SetupSixPhaseLifecycle(0.8f, 0.7f, 1.5f, 1.2f, 1.0f, 2.0f);

	// C2: Aborting 退场保护测试台
	AEI_LevelInteractableActor* C2 = SpawnPedestal(
		FVector(400.0f, 2200.0f, 0.0f),
		TEXT("C2_失败硬直保护台 [快速连按 2 下 E 制造失败，再狂按 E]"),
		TEXT("① 对准展台故意【快速连按 2 下 E 键】（在游标刚起步 <40% 时立刻按下第 2 下制造失误）；② 在头顶球变红的 1.5 秒内，立刻狂按 [E] 键试试！"),
		TEXT("失误后头顶球变红进入 1.5 秒「失败退场硬直期(Aborting)」，这 1.5 秒内按 [E] 会被系统拒绝，1.5 秒后才恢复空闲"),
		ZoneCColor);
	if (C2) C2->SetupAsTimedWindow(1.5f, 0.4f, 0.85f, 0.6f, 0.7f, 1.5f);
}

void AEI_LevelArenaBuilder::BuildZoneD()
{
	const FLinearColor ZoneDColor(0.10f, 0.65f, 0.35f);
	SpawnZoneBanner(
		FVector(2000.0f, 1050.0f, 220.0f),
		FRotator(0.0f, 90.0f, 0.0f),
		TEXT("Zone D : 视线遮挡、高低差、扇形角度 & 优先级区 (东南绿区)"),
		TEXT("体验：D1 按[V]切第一人称上下点选三层货架 / D2 实心红墙防穿墙 vs 45cm矮墙双终点防误挡 / D3 扇形罗盘 / D4 高优抢占"),
		FColor(100, 255, 160));

	// D1: 高低差立体货架
	AEI_LevelInteractableActor* D1Lower = SpawnPedestal(
		FVector(1400.0f, 2300.0f, 10.0f),
		TEXT("D1_下层地板货物(Z=10) [按 V 键切第一/第三人称对比]"),
		TEXT("① 默认第三人称直接站在货架前按 [E]；② 按键盘 [V] 键切到第一人称准星模式，低头用准星对准下层按 [E]"),
		TEXT("第三人称自动忽略高度差惩罚，无需低头也能选中脚下货物；第一人称低头对准下层即可精准点选"),
		ZoneDColor);
	AEI_LevelInteractableActor* D1Middle = SpawnPedestal(
		FVector(1400.0f, 2300.0f, 110.0f),
		TEXT("D1_中层胸口货物(Z=110) [按 V 键切第一人称平视点选]"),
		TEXT("按 [V] 键切到第一人称模式，平视将准星对准本中层货物并按 [E]；或往后退远观察自动取消"),
		TEXT("准星对准中层时高亮选中本层，退后超出检测盒距离立即取消选中"),
		ZoneDColor);
	AEI_LevelInteractableActor* D1Upper = SpawnPedestal(
		FVector(1400.0f, 2300.0f, 210.0f),
		TEXT("D1_上层高处货物(Z=210) [按 V 键切第一人称抬头点选]"),
		TEXT("按 [V] 键切到第一人称模式，抬头将准星对准最顶层货物并按 [E] 键"),
		TEXT("第一人称 6 次方视角锐化算法精准锁定顶层高处展品，三层之间上下移动鼠标丝滑切换"),
		ZoneDColor);

	TArray<AEI_LevelInteractableActor*> D1Tiers = { D1Lower, D1Middle, D1Upper };
	for (AEI_LevelInteractableActor* Tier : D1Tiers)
	{
		if (!Tier) continue;
		Tier->SetCustomGeometry(FVector(0.5f, 0.5f, 0.25f), FVector(45.0f, 0.0f, 20.0f), true, FVector(20.0f, 0.0f, 25.0f), FVector(0.25f, 0.25f, 0.25f));
	}

	// D2: 视线遮挡实验室 (实心高墙 vs 45cm矮墙双终点回退)
	AEI_LevelInteractableActor* D2Solid = SpawnPedestal(
		FVector(1780.0f, 2380.0f, 0.0f),
		TEXT("D2_实心红墙后展台 [先隔着红墙看我，再绕过来按 E]"),
		TEXT("① 先站在红色高墙的正前方（隔着红墙往后看）；② 再从侧面绕到红墙后面，面对面看着本展台按 [E]"),
		TEXT("① 隔着红墙时视线被挡住，绝不弹出穿墙提示 UI 且按 [E] 无效；② 绕过红墙后正常显示 UI 并可按 [E] 成功"),
		ZoneDColor);
	StationD2_SolidWallStation = D2Solid;

	// 90cm 橙色矮挡板 + 高柜（交互点放在世界 Z≈12.6cm 被矮墙严格遮挡，但受限双终点回退抬升至 Z≈52.6cm 越过矮墙）
	AEI_LevelInteractableActor* Cabinet = SpawnPedestal(
		FVector(1980.0f, 2350.0f, 45.0f),
		TEXT("D2_矮栏杆后高柜 [不用绕路！直接隔着橙色矮墙按 E]"),
		TEXT("不用绕路！直接站在 90 厘米高的橙色矮挡板外面，隔着矮挡板对准里面的高柜按 [E] 键"),
		TEXT("虽然高柜底部交互点被矮挡板严格遮挡，但「双终点视线检测」自动向上微偏回退检测高柜中部，隔着矮墙照样成功交互！"),
		ZoneDColor);
	if (Cabinet)
	{
		Cabinet->SetCustomGeometry(FVector(0.8f, 0.8f, 1.8f), FVector(0.0f, 0.0f, -43.0f));
	}

	// D3: 双角度锥体罗盘柱 (MaxInteractionAngle=45, MaxPromptVisibleAngle=110, bShowPromptWhenLocked=true)
	AEI_LevelInteractableActor* D3 = SpawnPedestal(
		FVector(2280.0f, 2300.0f, 0.0f),
		TEXT("D3_扇形角度罗盘柱 [正面可按 / 侧面带锁 / 背面隐藏]"),
		TEXT("围着柱子走一圈测试 3 个方位：① 站在【正前方】(面对文字板,±45°内)按[E]；② 走到【左右正侧面】(45°~110°)看提示并按[E]；③ 绕到【正背面】(>110°)看提示"),
		TEXT("① 正前方：正常按[E]变绿！② 左右侧面：能看到带锁提示，按[E]提示 Outside Cone 拒绝；③ 正背面：提示框自动隐藏"),
		FLinearColor(0.05f, 0.75f, 0.55f));
	if (D3 && D3->InteractableComponent)
	{
		D3->SetActorRotation(FRotator(0.0f, -90.0f, 0.0f));
		D3->InteractableComponent->SetMaxInteractionAngle(45.0f);
		D3->InteractableComponent->SetMaxPromptVisibleAngle(110.0f);
		D3->InteractableComponent->SetShowPromptWhenLocked(true);
	}

	// D4: 优先级碾压与防抖滞回
	SpawnPedestal(
		FVector(2580.0f, 2300.0f, 0.0f),
		TEXT("D4_左：普通优先级台(Priority=0) [站在两台中间看谁被选中]"),
		TEXT("我与右边的 VIP 展台紧挨着（仅隔 60 厘米）。请站在我们两座展台的【正中间】按 [E] 键"),
		TEXT("由于右边展台优先级(10)高于本台(0)，站在中间时系统 100% 优先选中右边的高优台（防止满地杂物挡住重要目标）"),
		ZoneDColor);
	AEI_LevelInteractableActor* D4_P10 = SpawnPedestal(
		FVector(2640.0f, 2300.0f, 0.0f),
		TEXT("D4_右：VIP高优先级台(Priority=10) [站两台中间永远优先选我]"),
		TEXT("站在我与左边普通台的【正中间】按 [E] 键"),
		TEXT("Priority=10 无条件战胜 Priority=0！哪怕你离左边普通台稍近一点，也会优先触发本 VIP 展台"),
		FLinearColor(0.20f, 0.85f, 0.40f));
	if (D4_P10 && D4_P10->InteractableComponent) D4_P10->InteractableComponent->SetInteractionPriority(10);
}

void AEI_LevelArenaBuilder::BuildZoneE()
{
	const FLinearColor ZoneEColor(0.82f, 0.65f, 0.08f);
	SpawnZoneBanner(
		FVector(-2000.0f, 1050.0f, 220.0f),
		FRotator(0.0f, 90.0f, 0.0f),
		TEXT("Zone E : 鼠标滚轮多动作、Tag权限门禁 & 纯接口区 (西南金区)"),
		TEXT("体验：E1 滚轮切换4种动作与模式 / E2 领权限卡开门与眩晕拦截 / E3 零组件纯接口与混合防冲突 / E4 3D空间提示牌"),
		FColor(255, 230, 90));

	// E1: 多动作战术箱
	AEI_LevelInteractableActor* E1 = SpawnPedestal(
		FVector(-2650.0f, 2300.0f, 0.0f),
		TEXT("E1_滚轮四合一战术箱 [滚动鼠标滚轮切换 4 种动作后按 E]"),
		TEXT("① 对准本箱，上下滚动【鼠标滚轮】切换动作（0=短按开箱，1=按住1.5s撬锁，2=轻点或按住1.2s爆破，3=按住2s阻尼齿轮）；② 选好后按 [E] 体验对应模式！"),
		TEXT("滚轮切到哪一项，按 [E] 就自动按那一项的规则（短按/长按/复合/阻尼）执行，并在结果栏打印对应的子选项标签"),
		ZoneEColor);
	if (E1 && E1->InteractableComponent)
	{
		FEI_InteractableData Data = E1->InteractableComponent->GetInteractableData();
		Data.DisplayText = FText::FromString(TEXT("E1_滚轮四合一战术箱 [滚轮切换动作]"));
		Data.InteractionType = EEI_InteractionType::EIT_Press;

		FEI_InteractionOption Opt1;
		Opt1.OptionTag = EI_LevelTags::Interaction_Action_Lockpick;
		Opt1.DisplayText = FText::FromString(TEXT("动作1: 长按撬锁(按住E 1.5s)"));
		Opt1.InteractionType = EEI_InteractionType::EIT_Hold;
		Opt1.InteractionDuration = 1.5f;

		FEI_InteractionOption Opt2;
		Opt2.OptionTag = EI_LevelTags::Interaction_Action_Explode;
		Opt2.DisplayText = FText::FromString(TEXT("动作2: 复合爆破(轻点E或按住1.2s)"));
		Opt2.InteractionType = EEI_InteractionType::EIT_PressAndHold;
		Opt2.InteractionDuration = 1.2f;

		FEI_InteractionOption Opt3;
		Opt3.OptionTag = EI_LevelTags::Interaction_Action_Gear;
		Opt3.DisplayText = FText::FromString(TEXT("动作3: 阻尼齿轮(按住E 2.0s,松手慢退)"));
		Opt3.InteractionType = EEI_InteractionType::EIT_HoldWithDecay;
		Opt3.InteractionDuration = 2.0f;

		Data.InteractionOptions.Add(Opt1);
		Data.InteractionOptions.Add(Opt2);
		Data.InteractionOptions.Add(Opt3);

		E1->InteractableComponent->InteractableData = Data;
		E1->InteractableComponent->RefreshInteractableData();
	}

	// E2: GameplayTag 权限门禁 + 两个配套 Tag 授权开关台
	AEI_LevelInteractableActor* E2 = SpawnPedestal(
		FVector(-2250.0f, 2350.0f, 0.0f),
		TEXT("E2_Tag权限金库门 [需先去左前绿台领权限卡 | 挂眩晕时禁开]"),
		TEXT("① 直接按 [E] 测无卡被拒；② 去左前方【绿色发卡机】按 [E] 领卡后再回来按 [E] 开门；③ 去右前方【红色电击器】按 [E] 挂上眩晕后再回来按 [E]"),
		TEXT("① 无卡时提示 Missing Required Tag 拒绝；② 领卡后成功开门变绿；③ 挂上眩晕后就算有卡也被 Blocked by Tag 强制拦截！"),
		ZoneEColor);
	if (E2 && E2->InteractableComponent)
	{
		FEI_InteractableData Data = E2->InteractableComponent->GetInteractableData();
		Data.InteractionType = EEI_InteractionType::EIT_Press;
		Data.RequiredInteractorTags.AddTag(EI_LevelTags::Ability_Clearance_Level3);
		Data.RequiredInteractorTags.AddTag(EI_LevelTags::State_Equipped_Tool);
		Data.BlockedInteractorTags.AddTag(EI_LevelTags::Status_Debuff_Stunned);
		E2->InteractableComponent->InteractableData = Data;
		E2->InteractableComponent->RefreshInteractableData();
	}

	AEI_LevelInteractableActor* E2_Grant = SpawnPedestal(
		FVector(-2330.0f, 2100.0f, 0.0f),
		TEXT("E2左_绿色权限发卡机 [点按 E 领取/交回 3级权限卡+工具]"),
		TEXT("点按 1 下 [E] 键，给自己发放（或交回）「3级权限卡 + 工具」标签，然后去按后面的 E2 金库门"),
		TEXT("领卡后后面的 E2 金库门立即解锁可开；再次按下交回权限卡后 E2 金库门重新上锁"),
		FLinearColor(0.15f, 0.75f, 0.35f));
	if (E2_Grant)
	{
		E2_Grant->SetupAsPress(0.2f);
		E2_Grant->SpecialRole = EEI_DemoStationSpecialRole::GrantClearanceTags;
	}

	AEI_LevelInteractableActor* E2_Stun = SpawnPedestal(
		FVector(-2170.0f, 2100.0f, 0.0f),
		TEXT("E2右_红色眩晕电击器 [点按 E 给自己挂上/解除 眩晕状态]"),
		TEXT("点按 1 下 [E] 键，给自己挂上（或解除）「眩晕禁止交互 (Stunned)」状态，然后去按后面的 E2 金库门"),
		TEXT("挂上眩晕状态后，哪怕你手里有 3 级权限卡，后面的 E2 金库门也会因为你处于眩晕状态而拒绝开门！"),
		FLinearColor(0.85f, 0.20f, 0.20f));
	if (E2_Stun)
	{
		E2_Stun->SetupAsPress(0.2f);
		E2_Stun->SpecialRole = EEI_DemoStationSpecialRole::ToggleStunnedBlockTag;
	}

	// E3: 纯接口 Actor 与 混合隔离 Actor
	UWorld* World = GetWorld();
	if (World)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

		AEI_LevelPureInterfaceActor* PureActor = World->SpawnActor<AEI_LevelPureInterfaceActor>(AEI_LevelPureInterfaceActor::StaticClass(), FVector(-1880.0f, 2300.0f, 45.0f), FRotator(0.0f, -90.0f, 0.0f), Params);
		if (PureActor) SpawnedArenaActors.Add(PureActor);

		AEI_LevelHybridInterfaceActor* HybridActor = World->SpawnActor<AEI_LevelHybridInterfaceActor>(AEI_LevelHybridInterfaceActor::StaticClass(), FVector(-1720.0f, 2300.0f, 45.0f), FRotator(0.0f, -90.0f, 0.0f), Params);
		if (HybridActor)
		{
			SpawnedArenaActors.Add(HybridActor);
		}
	}

	// E4: 3D 世界空间广告牌提示 vs Screen 空间提示
	AEI_LevelInteractableActor* E4 = SpawnPedestal(
		FVector(-1400.0f, 2300.0f, 0.0f),
		TEXT("E4_3D空间广告牌提示台 [绕着走看3D提示牌 | 刚对准瞬间立刻按E]"),
		TEXT("① 围着本台左右走动，观察头顶 3D 提示框如何自动转头朝向你的镜头；② 把镜头移开再猛甩回对准本台的【同一瞬间】立刻按 [E] 键！"),
		TEXT("① 3D 空间提示牌始终朝向玩家摄像机；② 在 0.2 秒提示淡入延迟期内急按 [E] 立即弹出 UI 并完成交互，绝不吞键！"),
		ZoneEColor);
	if (E4 && E4->InteractableComponent)
	{
		E4->SetupAsPress(0.5f);
		E4->InteractableComponent->SetWidgetSpace(EWidgetSpace::World);
	}
}

void AEI_LevelArenaBuilder::BuildZoneF()
{
	const FLinearColor ZoneFColor(0.82f, 0.14f, 0.18f);
	SpawnZoneBanner(
		FVector(-2000.0f, -1050.0f, 220.0f),
		FRotator(0.0f, -90.0f, 0.0f),
		TEXT("Zone F : 多人抢占互斥锁、掉线防死锁 & 服务端反作弊室 (西北红区)"),
		TEXT("体验：用①②③号开关操控橙色假人占住F1、模拟假人掉线自动解锁 / 按[Tab]点右侧8个外挂按钮看右下角反作弊拦截"),
		FColor(255, 110, 120));

	// F1: 独占终端 + 假人 + 3个现场控制开关
	StationF1_Exclusive = SpawnPedestal(
		FVector(-2400.0f, -2350.0f, 0.0f),
		TEXT("F1_独占主终端 [单人读条完成即持久占用 / 也可按①号开关让假人占住]"),
		TEXT("① 任意玩家按住[E]读满5秒完成交互后将持久占用本终端(或按前方①号开关让假人占用)，另一玩家再来按[E]将被拦截；② 按【②号红色开关】可释放独占锁！"),
		TEXT("① 一方交互完成占用(或假人占用)期间，另一方按本台会被拒绝(Target Occupied)；② 按②号开关或占用者掉线后锁立即解开，另一方可正常交互！"),
		ZoneFColor);
	if (StationF1_Exclusive)
	{
		StationF1_Exclusive->SetupAsHold(5.0f, 1.0f);
		if (StationF1_Exclusive->InteractableComponent)
		{
			StationF1_Exclusive->InteractableComponent->SetPersistOccupancyAfterCommit(true);
		}
	}

	EnsureRivalBotSpawned();

	AEI_LevelInteractableActor* F1_CmdOccupy = SpawnPedestal(
		FVector(-2600.0f, -1950.0f, 0.0f),
		TEXT("F1开关①：命令橙色假人占住 F1 主终端 [点按 E]"),
		TEXT("点按 1 下 [E] 键，命令旁边的橙色假人开始长按占用后方的 F1 主终端（然后你去按 F1 试试能不能抢）"),
		TEXT("F1 主终端的占用者变为假人且球变蓝；此时你去按 F1 会被服务端互斥锁拦截并提示 Target Occupied"),
		FLinearColor(0.90f, 0.45f, 0.10f));
	if (F1_CmdOccupy)
	{
		F1_CmdOccupy->SetupAsPress(0.2f);
		F1_CmdOccupy->SpecialRole = EEI_DemoStationSpecialRole::RivalBotStartOccupy;
		F1_CmdOccupy->LinkedTargetStation = StationF1_Exclusive;
	}

	AEI_LevelInteractableActor* F1_CmdDisconnect = SpawnPedestal(
		FVector(-2400.0f, -1950.0f, 0.0f),
		TEXT("F1开关②：踢掉假人模拟拔网线掉线 [点按 E]"),
		TEXT("在橙色假人正占着 F1 主终端时，点按 1 下 [E] 直接销毁假人（模拟队友长按到一半突然掉线或死亡）"),
		TEXT("假人消失瞬间自动触发 EndPlay 解开 F1 的独占锁并恢复空闲态，你立刻就能去正常使用 F1（绝不永久卡死）！"),
		FLinearColor(0.90f, 0.15f, 0.15f));
	if (F1_CmdDisconnect)
	{
		F1_CmdDisconnect->SetupAsPress(0.2f);
		F1_CmdDisconnect->SpecialRole = EEI_DemoStationSpecialRole::RivalBotDisconnectDestroy;
		F1_CmdDisconnect->LinkedTargetStation = StationF1_Exclusive;
	}

	AEI_LevelInteractableActor* F1_CmdConcurrent = SpawnPedestal(
		FVector(-2200.0f, -1950.0f, 0.0f),
		TEXT("F1开关③：切换 F1「单人独占 / 允许多人同时按」 [点按 E]"),
		TEXT("点按 1 下 [E] 键开启「允许多人并发」，再按【①号开关】召唤假人占住 F1，然后你也去按住 F1 试试！"),
		TEXT("开启多人并发后，哪怕假人正在占用 F1，你也可以同时对 F1 进行读条交互！"),
		FLinearColor(0.15f, 0.70f, 0.40f));
	if (F1_CmdConcurrent)
	{
		F1_CmdConcurrent->SetupAsPress(0.2f);
		F1_CmdConcurrent->SpecialRole = EEI_DemoStationSpecialRole::RivalBotToggleConcurrent;
		F1_CmdConcurrent->LinkedTargetStation = StationF1_Exclusive;
	}

	// F2: 反作弊矩阵保险箱 (MaxInteractionAngle = 60°)
	StationF2_SafeBox = SpawnPedestal(
		FVector(-1600.0f, -2350.0f, 0.0f),
		TEXT("F2_反作弊金库 [正常按住E 2s可开 | 按Tab点右侧8个外挂按钮测拦截]"),
		TEXT("① 正面按住 [E] 满 2 秒可正常开箱；② 按键盘 [Tab] 打开全屏控制台，点击最右列【注入 1 ~ 注入 8】共 8 个外挂按钮，看屏幕右下角红色日志！"),
		TEXT("服务端精准拦截全部 8 类外挂伪造请求（跨Actor伪造/隔空取物/隔墙透视/背刺/跳过按下/0秒加速/窗口外伪造/恶意打断），右下角实时打印拦截原因！"),
		FLinearColor(0.90f, 0.10f, 0.25f));
	if (StationF2_SafeBox && StationF2_SafeBox->InteractableComponent)
	{
		StationF2_SafeBox->SetupAsHold(2.0f, 1.0f);
		StationF2_SafeBox->InteractableComponent->SetMaxInteractionAngle(60.0f);
	}
}
