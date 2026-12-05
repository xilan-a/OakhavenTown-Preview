// Copyright @Cooker Dev

#if WITH_DEV_AUTOMATION_TESTS

#include "Actors/C_ChoppableTreeActor.h"
#include "Actors/C_MineableRockActor.h"
#include "Actors/C_SurvivalWorldActors.h"
#include "Actors/C_TownSurvivalActors.h"
#include "Components/EGA_SmartObjectAffordanceComponent.h"
#include "Components/EI_InteractableComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/NI_HeldItemVisualComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "CoreGlobals.h"
#include "Engine/DamageEvents.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Materials/Material.h"
#include "Misc/AutomationTest.h"
#include "Settings/CB_ConfigDataAsset.h"
#include "SmartObjectComponent.h"
#include "Subsystems/C_ChoppableTreeSubsystem.h"
#include "Subsystems/C_MineableRockSubsystem.h"
#include "TimerManager.h"
#include "Types/C_OakhavenTags.h"

namespace
{
	struct FScopedTransientSurvivalWorld
	{
		UWorld* World = nullptr;

		explicit FScopedTransientSurvivalWorld(const TCHAR* WorldName)
		{
			World = UWorld::CreateWorld(EWorldType::Game, false, FName(WorldName));
			if (IsValid(World)) World->InitializeActorsForPlay(FURL());
		}

		~FScopedTransientSurvivalWorld()
		{
			if (!IsValid(World)) return;
			World->DestroyWorld(false);
			World = nullptr;
		}

		FScopedTransientSurvivalWorld(const FScopedTransientSurvivalWorld&) = delete;
		FScopedTransientSurvivalWorld& operator=(const FScopedTransientSurvivalWorld&) = delete;
	};

	FActorSpawnParameters MakeSurvivalTestSpawnParams()
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		return Params;
	}

	void AdvanceTransientWorldTimers(UWorld* World, float DeltaSeconds)
	{
		if (!IsValid(World)) return;
		++GFrameCounter;
		World->GetTimerManager().Tick(DeltaSeconds);
	}

	bool ContainsChineseCharacter(const FString& Text)
	{
		for (const TCHAR Ch : Text)
		{
			if (Ch >= 0x4E00 && Ch <= 0x9FFF) return true;
		}
		return false;
	}

	bool HasTreeDropTag(const TArray<FC_TreeDropEntry>& Drops, const FGameplayTag& TargetTag)
	{
		for (const FC_TreeDropEntry& Entry : Drops)
		{
			if (Entry.ItemTag == TargetTag) return true;
		}
		return false;
	}

	bool HasSurvivalDropTag(const TArray<FC_SurvivalDropEntry>& Drops, const FGameplayTag& TargetTag)
	{
		for (const FC_SurvivalDropEntry& Entry : Drops)
		{
			if (Entry.ItemTag == TargetTag) return true;
		}
		return false;
	}

	bool HasRecipeItem(const TArray<FC_SurvivalItemAmount>& Items, const FGameplayTag& TargetTag)
	{
		for (const FC_SurvivalItemAmount& Amount : Items)
		{
			if (Amount.ItemTag == TargetTag && Amount.Count > 0) return true;
		}
		return false;
	}

	const FC_SurvivalRecipe* FindRecipeByIO(
		const TArray<FC_SurvivalRecipe>& Recipes,
		const FGameplayTag& RequiredInputTag,
		const FGameplayTag& RequiredOutputTag)
	{
		for (const FC_SurvivalRecipe& Recipe : Recipes)
		{
			const bool bMatchInput = !RequiredInputTag.IsValid() || HasRecipeItem(Recipe.Inputs, RequiredInputTag);
			const bool bMatchOutput = !RequiredOutputTag.IsValid() || HasRecipeItem(Recipe.Outputs, RequiredOutputTag);
			if (bMatchInput && bMatchOutput) return &Recipe;
		}
		return nullptr;
	}
}

// =================================================================================================
// 1. OakhavenTown.Survival.TreeSpeciesAndDrops
// =================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FOakhavenTreeSpeciesAndDropsTest,
	"OakhavenTown.Survival.TreeSpeciesAndDrops",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FOakhavenTreeSpeciesAndDropsTest::RunTest(const FString& Parameters)
{
	// 1. Verify OakhavenTags::GetItemDisplayName returns non-empty Chinese display names for key survival tags.
	const TArray<FGameplayTag> KeySurvivalTags = {
		OakhavenTags::Item_Wood,
		OakhavenTags::Item_PineWood,
		OakhavenTags::Item_MagicWood,
		OakhavenTags::Item_Stone,
		OakhavenTags::Item_CopperOre,
		OakhavenTags::Item_IronOre,
		OakhavenTags::Item_Coal,
		OakhavenTags::Item_MagicCrystal,
		OakhavenTags::Item_Flour,
		OakhavenTags::Item_Crop_Apple,
		OakhavenTags::Item_Crop_Orange,
		OakhavenTags::Item_Crop_Wheat,
		OakhavenTags::Item_Food_CleanWater,
		OakhavenTags::Item_Ingredient_RiverFish
	};

	for (const FGameplayTag& Tag : KeySurvivalTags)
	{
		TestTrue(*FString::Printf(TEXT("Native survival tag is valid: %s"), *Tag.ToString()), Tag.IsValid());
		const FString DisplayStr = OakhavenTags::GetItemDisplayName(Tag).ToString();
		TestFalse(*FString::Printf(TEXT("Display name non-empty for %s"), *Tag.ToString()), DisplayStr.IsEmpty());
		TestNotEqual(*FString::Printf(TEXT("Display name is localized (not raw tag) for %s"), *Tag.ToString()), DisplayStr, Tag.GetTagName().ToString());
		TestTrue(*FString::Printf(TEXT("Display name contains Chinese characters for %s"), *Tag.ToString()), ContainsChineseCharacter(DisplayStr));
	}

	// Verify deterministic quantized forest hash helper.
	const uint32 HashA = UC_ChoppableTreeSubsystem::ComputeStableTreeHash(FVector(1234.0f, -5678.0f, 100.0f));
	const uint32 HashB = UC_ChoppableTreeSubsystem::ComputeStableTreeHash(FVector(1234.0f, -5678.0f, 100.0f));
	TestEqual(TEXT("ComputeStableTreeHash is deterministic for identical location"), HashA, HashB);

	// 2. Spawn AC_ChoppableTreeActor in a clean transient UWorld and test all 5 EC_TreeSpecies.
	FScopedTransientSurvivalWorld TestWorld(TEXT("OakhavenTreeSpeciesTestWorld"));
	if (!TestNotNull(TEXT("Transient world created"), TestWorld.World)) return false;

	const FActorSpawnParameters SpawnParams = MakeSurvivalTestSpawnParams();
	AC_ChoppableTreeActor* Tree = TestWorld.World->SpawnActor<AC_ChoppableTreeActor>(
		AC_ChoppableTreeActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	APawn* Chopper = TestWorld.World->SpawnActor<APawn>(
		APawn::StaticClass(), FVector(-150.0f, 0.0f, 0.0f), FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("ChoppableTree spawned"), Tree)) return false;
	if (!TestNotNull(TEXT("Chopper pawn spawned"), Chopper)) return false;

	// Oak
	Tree->InitializeFromForestEntry(0x1001u, nullptr, FVector::OneVector, EC_TreeSpecies::Oak, false);
	TestEqual(TEXT("Oak species assigned"), Tree->GetTreeSpecies(), EC_TreeSpecies::Oak);
	TestEqual(TEXT("Oak MaxHealth is 3.0"), Tree->MaxHealth, 3.0f, KINDA_SMALL_NUMBER);
	TestTrue(TEXT("Oak drops Item_Wood"), HasTreeDropTag(Tree->SpeciesDropTable, OakhavenTags::Item_Wood));
	TestFalse(TEXT("Oak has no HitShakeFruitTag"), Tree->HitShakeFruitTag.IsValid());

	// Pine
	Tree->InitializeFromForestEntry(0x1002u, nullptr, FVector::OneVector, EC_TreeSpecies::Pine, false);
	TestEqual(TEXT("Pine species assigned"), Tree->GetTreeSpecies(), EC_TreeSpecies::Pine);
	TestEqual(TEXT("Pine MaxHealth is 4.0"), Tree->MaxHealth, 4.0f, KINDA_SMALL_NUMBER);
	TestTrue(TEXT("Pine drops Item_PineWood"), HasTreeDropTag(Tree->SpeciesDropTable, OakhavenTags::Item_PineWood));
	TestTrue(TEXT("Pine drops Item_Resin"), HasTreeDropTag(Tree->SpeciesDropTable, OakhavenTags::Item_Resin));

	// AppleFruit
	Tree->InitializeFromForestEntry(0x1003u, nullptr, FVector::OneVector, EC_TreeSpecies::AppleFruit, false);
	TestEqual(TEXT("AppleFruit species assigned"), Tree->GetTreeSpecies(), EC_TreeSpecies::AppleFruit);
	TestTrue(TEXT("AppleFruit drops Item_Crop_Apple"), HasTreeDropTag(Tree->SpeciesDropTable, OakhavenTags::Item_Crop_Apple));
	TestEqual(TEXT("AppleFruit HitShakeFruitTag is Item_Crop_Apple"),
		Tree->HitShakeFruitTag.GetTagName(), OakhavenTags::Item_Crop_Apple.GetTag().GetTagName());
	TestTrue(TEXT("AppleFruit HitShakeFruitChance > 0"), Tree->HitShakeFruitChance > 0.0f);

	// OrangeFruit
	Tree->InitializeFromForestEntry(0x1004u, nullptr, FVector::OneVector, EC_TreeSpecies::OrangeFruit, false);
	TestEqual(TEXT("OrangeFruit species assigned"), Tree->GetTreeSpecies(), EC_TreeSpecies::OrangeFruit);
	TestTrue(TEXT("OrangeFruit drops Item_Crop_Orange"), HasTreeDropTag(Tree->SpeciesDropTable, OakhavenTags::Item_Crop_Orange));
	TestEqual(TEXT("OrangeFruit HitShakeFruitTag is Item_Crop_Orange"),
		Tree->HitShakeFruitTag.GetTagName(), OakhavenTags::Item_Crop_Orange.GetTag().GetTagName());
	TestTrue(TEXT("OrangeFruit HitShakeFruitChance > 0"), Tree->HitShakeFruitChance > 0.0f);

	// MagicWillow
	Tree->InitializeFromForestEntry(0x1005u, nullptr, FVector::OneVector, EC_TreeSpecies::MagicWillow, false);
	TestEqual(TEXT("MagicWillow species assigned"), Tree->GetTreeSpecies(), EC_TreeSpecies::MagicWillow);
	TestEqual(TEXT("MagicWillow MaxHealth is 5.0"), Tree->MaxHealth, 5.0f, KINDA_SMALL_NUMBER);
	TestTrue(TEXT("MagicWillow drops Item_MagicWood"), HasTreeDropTag(Tree->SpeciesDropTable, OakhavenTags::Item_MagicWood));
	TestTrue(TEXT("MagicWillow drops Item_GlowingSap"), HasTreeDropTag(Tree->SpeciesDropTable, OakhavenTags::Item_GlowingSap));

	// 3. Verify ApplyChopHit reduces health and transitions Standing -> Falling at 0 HP.
	Tree->InitializeFromForestEntry(0x1006u, nullptr, FVector::OneVector, EC_TreeSpecies::Oak, false);
	TestEqual(TEXT("Tree starts Standing"), Tree->GetTreeState(), EC_ChoppableTreeState::Standing);
	TestEqual(TEXT("Tree starts at full health 3.0"), Tree->GetCurrentHealth(), 3.0f, KINDA_SMALL_NUMBER);

	TestTrue(TEXT("First chop hit succeeds"), Tree->ApplyChopHit(Chopper, 1.0f));
	TestEqual(TEXT("Health drops to 2.0 after 1st chop"), Tree->GetCurrentHealth(), 2.0f, KINDA_SMALL_NUMBER);
	TestEqual(TEXT("Tree remains Standing after 1st chop"), Tree->GetTreeState(), EC_ChoppableTreeState::Standing);

	TestTrue(TEXT("Second chop hit succeeds"), Tree->ApplyChopHit(Chopper, 1.0f));
	TestEqual(TEXT("Health drops to 1.0 after 2nd chop"), Tree->GetCurrentHealth(), 1.0f, KINDA_SMALL_NUMBER);
	TestEqual(TEXT("Tree remains Standing after 2nd chop"), Tree->GetTreeState(), EC_ChoppableTreeState::Standing);

	TestTrue(TEXT("Final chop hit fells tree"), Tree->ApplyChopHit(Chopper, 1.0f));
	TestEqual(TEXT("Health reaches 0.0 on felling hit"), Tree->GetCurrentHealth(), 0.0f, KINDA_SMALL_NUMBER);
	TestEqual(TEXT("Tree transitions Standing -> Falling"), Tree->GetTreeState(), EC_ChoppableTreeState::Falling);
	TestFalse(TEXT("Additional chop rejected while Falling"), Tree->ApplyChopHit(Chopper, 1.0f));

	return true;
}

// =================================================================================================
// 2. OakhavenTown.Survival.MineableRockLifecycle
// =================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FOakhavenMineableRockLifecycleTest,
	"OakhavenTown.Survival.MineableRockLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FOakhavenMineableRockLifecycleTest::RunTest(const FString& Parameters)
{
	FScopedTransientSurvivalWorld TestWorld(TEXT("OakhavenMineableRockTestWorld"));
	if (!TestNotNull(TEXT("Transient world created"), TestWorld.World)) return false;

	const FActorSpawnParameters SpawnParams = MakeSurvivalTestSpawnParams();
	AC_MineableRockActor* Rock = TestWorld.World->SpawnActor<AC_MineableRockActor>(
		AC_MineableRockActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	APawn* Miner = TestWorld.World->SpawnActor<APawn>(
		APawn::StaticClass(), FVector(-140.0f, 0.0f, 0.0f), FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("MineableRock spawned"), Rock)) return false;
	if (!TestNotNull(TEXT("Miner pawn spawned"), Miner)) return false;
	if (!TestNotNull(TEXT("CrystalGlowLight component valid"), Rock->CrystalGlowLight.Get())) return false;
	if (!TestNotNull(TEXT("InteractionSphere component valid"), Rock->InteractionSphere.Get())) return false;

	// 1. Test ConfigureForResourceType across all 5 EC_RockResourceType values.
	struct FRockTypeExpectation
	{
		EC_RockResourceType Type;
		FGameplayTag PrimaryDropTag;
		bool bExpectCrystalGlow;
		const TCHAR* Label;
	};

	const TArray<FRockTypeExpectation> RockCases = {
		{ EC_RockResourceType::Stone,        OakhavenTags::Item_Stone,        false, TEXT("Stone") },
		{ EC_RockResourceType::CopperOre,    OakhavenTags::Item_CopperOre,    false, TEXT("CopperOre") },
		{ EC_RockResourceType::IronOre,      OakhavenTags::Item_IronOre,      false, TEXT("IronOre") },
		{ EC_RockResourceType::Coal,         OakhavenTags::Item_Coal,         false, TEXT("Coal") },
		{ EC_RockResourceType::MagicCrystal, OakhavenTags::Item_MagicCrystal, true,  TEXT("MagicCrystal") }
	};

	for (const FRockTypeExpectation& Case : RockCases)
	{
		Rock->ConfigureForResourceType(Case.Type, false);
		TestEqual(*FString::Printf(TEXT("%s resource type configured"), Case.Label), Rock->GetResourceType(), Case.Type);
		TestEqual(*FString::Printf(TEXT("%s starts Intact"), Case.Label), Rock->GetRockState(), EC_MineableRockState::Intact);
		TestTrue(*FString::Printf(TEXT("%s DropTable contains primary drop"), Case.Label),
			HasSurvivalDropTag(Rock->DropTable, Case.PrimaryDropTag));
		TestEqual(*FString::Printf(TEXT("%s CrystalGlowLight visibility matches expectation"), Case.Label),
			Rock->CrystalGlowLight->IsVisible(), Case.bExpectCrystalGlow);
	}

	// 2. Verify strict Pickaxe requirement & full lifecycle: Intact -> Cracked -> Depleted -> RegrowRockAuthoritative -> Intact.
	Rock->ConfigureForResourceType(EC_RockResourceType::Stone, false);
	TestTrue(TEXT("AC_MineableRockActor requires Pickaxe by default"), Rock->bRequirePickaxeTool);
	TestEqual(TEXT("Stone MaxHealth is 4.0"), Rock->MaxHealth, 4.0f, KINDA_SMALL_NUMBER);
	TestEqual(TEXT("Intact InteractionSphere has QueryOnly collision"),
		Rock->InteractionSphere->GetCollisionEnabled(), ECollisionEnabled::QueryOnly);
	TestFalse(TEXT("Stone disables CrystalGlowLight"), Rock->CrystalGlowLight->IsVisible());

	UNI_HeldItemVisualComponent* MinerHeld = NewObject<UNI_HeldItemVisualComponent>(Miner, TEXT("TestMinerHeldVisual"));
	MinerHeld->RegisterComponent();

	const FDamageEvent GenericDamageEvent;

	// Bare-hand & wrong tool MUST be strictly rejected on both ApplyMineHit and TakeDamage.
	MinerHeld->ClearHeldItem();
	TestFalse(TEXT("Bare-hand ApplyMineHit is rejected"), Rock->ApplyMineHit(Miner, 1.0f));
	TestEqual(TEXT("Bare-hand TakeDamage deals 0 damage"), Rock->TakeDamage(100.0f, GenericDamageEvent, nullptr, Miner), 0.0f, KINDA_SMALL_NUMBER);
	TestEqual(TEXT("Rock health unchanged after bare-hand attempt"), Rock->GetCurrentHealth(), 4.0f, KINDA_SMALL_NUMBER);
	TestEqual(TEXT("Rock stays Intact after bare-hand attempt"), Rock->GetRockState(), EC_MineableRockState::Intact);

	MinerHeld->SetHeldItemTag(OakhavenTags::Item_Axe.GetTag());
	TestFalse(TEXT("Wrong tool (Axe) ApplyMineHit is rejected"), Rock->ApplyMineHit(Miner, 1.0f));
	TestEqual(TEXT("Wrong tool (Axe) TakeDamage deals 0 damage"), Rock->TakeDamage(100.0f, GenericDamageEvent, nullptr, Miner), 0.0f, KINDA_SMALL_NUMBER);
	TestEqual(TEXT("Rock health unchanged after Axe attempt"), Rock->GetCurrentHealth(), 4.0f, KINDA_SMALL_NUMBER);

	// Equip Pickaxe: 2x multiplier applies; verify Intact -> Cracked -> Depleted -> Regrow.
	MinerHeld->SetHeldItemTag(OakhavenTags::Item_Pickaxe.GetTag());

	// Hit 1 (0.5 * 2.0 = 1.0 dmg): 4 -> 3 (> 55% threshold 2.2), stays Intact.
	TestTrue(TEXT("1st pickaxe hit succeeds"), Rock->ApplyMineHit(Miner, 0.5f));
	TestEqual(TEXT("Health is 3.0 after 1st pickaxe hit"), Rock->GetCurrentHealth(), 3.0f, KINDA_SMALL_NUMBER);
	TestEqual(TEXT("Rock stays Intact at 3/4 HP"), Rock->GetRockState(), EC_MineableRockState::Intact);

	// Hit 2 (0.5 * 2.0 = 1.0 dmg): 3 -> 2 (<= 55% threshold 2.2), transitions Intact -> Cracked.
	TestTrue(TEXT("2nd pickaxe hit succeeds"), Rock->ApplyMineHit(Miner, 0.5f));
	TestEqual(TEXT("Health is 2.0 after 2nd pickaxe hit"), Rock->GetCurrentHealth(), 2.0f, KINDA_SMALL_NUMBER);
	TestEqual(TEXT("Rock transitions Intact -> Cracked"), Rock->GetRockState(), EC_MineableRockState::Cracked);

	// Hit 3 (1.0 * 2.0 = 2.0 dmg): 2 -> 0, transitions Cracked -> Depleted.
	TestTrue(TEXT("3rd pickaxe hit depletes rock"), Rock->ApplyMineHit(Miner, 1.0f));
	TestEqual(TEXT("Health reaches 0.0 when depleted"), Rock->GetCurrentHealth(), 0.0f, KINDA_SMALL_NUMBER);
	TestEqual(TEXT("Rock transitions Cracked -> Depleted"), Rock->GetRockState(), EC_MineableRockState::Depleted);
	TestEqual(TEXT("Depleted rock disables InteractionSphere collision"),
		Rock->InteractionSphere->GetCollisionEnabled(), ECollisionEnabled::NoCollision);
	TestFalse(TEXT("Mining depleted rock is rejected"), Rock->ApplyMineHit(Miner, 1.0f));
	TestEqual(TEXT("TakeDamage on depleted rock returns 0"), Rock->TakeDamage(100.0f, GenericDamageEvent, nullptr, Miner), 0.0f, KINDA_SMALL_NUMBER);

	// Regrow restores Intact, full MaxHealth, and QueryOnly collision; TakeDamage with Pickaxe succeeds.
	Rock->RegrowRockAuthoritative();
	TestEqual(TEXT("Regrow restores Intact state"), Rock->GetRockState(), EC_MineableRockState::Intact);
	TestEqual(TEXT("Regrow restores full MaxHealth"), Rock->GetCurrentHealth(), Rock->MaxHealth, KINDA_SMALL_NUMBER);
	TestEqual(TEXT("Regrow restores InteractionSphere QueryOnly collision"),
		Rock->InteractionSphere->GetCollisionEnabled(), ECollisionEnabled::QueryOnly);
	TestTrue(TEXT("TakeDamage with held Pickaxe succeeds"), Rock->TakeDamage(25.0f, GenericDamageEvent, nullptr, Miner) > 0.0f);
	TestTrue(TEXT("TakeDamage with held Pickaxe reduces rock health"), Rock->GetCurrentHealth() < Rock->MaxHealth);

	// 3. Verify AC_MineableOreNodeActor also enforces strict Pickaxe requirement on ApplyMineHit & TakeDamage.
	AC_MineableOreNodeActor* OreNode = TestWorld.World->SpawnActor<AC_MineableOreNodeActor>(
		AC_MineableOreNodeActor::StaticClass(), FVector(600.0f, 0.0f, 0.0f), FRotator::ZeroRotator, SpawnParams);
	if (TestNotNull(TEXT("MineableOreNode spawned"), OreNode))
	{
		TestTrue(TEXT("AC_MineableOreNodeActor requires Pickaxe by default"), OreNode->bRequirePickaxeTool);
		const float InitialOreHp = OreNode->GetCurrentHealth();

		MinerHeld->ClearHeldItem();
		TestFalse(TEXT("Bare-hand ApplyMineHit rejected on OreNode"), OreNode->ApplyMineHit(Miner, 1.0f));
		TestEqual(TEXT("Bare-hand TakeDamage rejected on OreNode"), OreNode->TakeDamage(1.0f, GenericDamageEvent, nullptr, Miner), 0.0f, KINDA_SMALL_NUMBER);
		TestEqual(TEXT("OreNode health unchanged bare-handed"), OreNode->GetCurrentHealth(), InitialOreHp, KINDA_SMALL_NUMBER);

		MinerHeld->SetHeldItemTag(OakhavenTags::Item_Axe.GetTag());
		TestFalse(TEXT("Axe ApplyMineHit rejected on OreNode"), OreNode->ApplyMineHit(Miner, 1.0f));
		TestEqual(TEXT("OreNode health unchanged with Axe"), OreNode->GetCurrentHealth(), InitialOreHp, KINDA_SMALL_NUMBER);

		MinerHeld->SetHeldItemTag(OakhavenTags::Item_Pickaxe.GetTag());
		TestTrue(TEXT("Pickaxe ApplyMineHit succeeds on OreNode"), OreNode->ApplyMineHit(Miner, 1.0f));
		TestTrue(TEXT("OreNode health reduced by Pickaxe"), OreNode->GetCurrentHealth() < InitialOreHp);
	}

	// 4. Verify UC_MineableRockSubsystem native cluster child SMC & HISM rock promotion preserves mesh/materials/transform
	//    and hides ONLY the promoted single child component or HISM instance (never the whole cluster!).
	UC_MineableRockSubsystem* RockSub = TestWorld.World->GetSubsystem<UC_MineableRockSubsystem>();
	UStaticMesh* ClusterMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/StylizedIsland/Mesh/Props/Rock_Cluster/SM_Rock_Cluster_02.SM_Rock_Cluster_02"));
	UStaticMesh* SingleRockMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/StylizedIsland/Mesh/Props/Rocks/SM_Rock_02.SM_Rock_02"));
	UStaticMesh* CrystalMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/StylizedIsland/Mesh/Props/SM_Crystals/SM_Stylized_Crystals_Mesh/SM_Stylized_Crystal_01_CrystalA.SM_Stylized_Crystal_01_CrystalA"));
	if (TestNotNull(TEXT("UC_MineableRockSubsystem created in game world"), RockSub)
		&& TestNotNull(TEXT("Native SM_Rock_Cluster_02 mesh loaded"), ClusterMesh)
		&& TestNotNull(TEXT("Native SM_Rock_02 mesh loaded"), SingleRockMesh)
		&& TestNotNull(TEXT("Native SM_Stylized_Crystal_01_CrystalA mesh loaded"), CrystalMesh))
	{
		// Mock Blueprint cluster actor (1 rock cluster base + 1 crystal child SMC + 1 giant offshore excluded SMC).
		AActor* MockClusterActor = TestWorld.World->SpawnActor<AActor>(
			AActor::StaticClass(), FVector(2000.0f, 1500.0f, 150.0f), FRotator(0.0f, 35.0f, 0.0f), SpawnParams);
		USceneComponent* ClusterRoot = NewObject<USceneComponent>(MockClusterActor, TEXT("DefaultSceneRoot"));
		MockClusterActor->SetRootComponent(ClusterRoot);
		ClusterRoot->RegisterComponent();
		ClusterRoot->SetWorldLocationAndRotation(FVector(2000.0f, 1500.0f, 150.0f), FRotator(0.0f, 35.0f, 0.0f));

		UMaterialInterface* OverrideMat = UMaterial::GetDefaultMaterial(MD_Surface);

		UStaticMeshComponent* RockBaseComp = NewObject<UStaticMeshComponent>(MockClusterActor, TEXT("SM_Rock_Cluster_01"));
		RockBaseComp->SetupAttachment(ClusterRoot);
		RockBaseComp->SetStaticMesh(ClusterMesh);
		RockBaseComp->SetRelativeScale3D(FVector(3.2f, 3.2f, 3.2f));
		RockBaseComp->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		if (IsValid(OverrideMat)) RockBaseComp->SetMaterial(0, OverrideMat);
		RockBaseComp->RegisterComponent();

		// Mimic real BP_Rock_Cluster_01/02 crystal scale (~18 cm source mesh scaled 20x -> ~360 cm world height).
		UStaticMeshComponent* CrystalChildComp = NewObject<UStaticMeshComponent>(MockClusterActor, TEXT("SM_Stylized_Crystal_01_CrystalA_low"));
		CrystalChildComp->SetupAttachment(ClusterRoot);
		CrystalChildComp->SetStaticMesh(CrystalMesh);
		CrystalChildComp->SetRelativeLocation(FVector(190.0f, 80.0f, 25.0f));
		CrystalChildComp->SetRelativeRotation(FRotator(5.0f, 110.0f, -4.0f));
		CrystalChildComp->SetRelativeScale3D(FVector(20.0f, 20.0f, 20.0f));
		CrystalChildComp->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		CrystalChildComp->RegisterComponent();

		// Giant offshore sea rock (scale 24x) MUST be excluded from indexing.
		UStaticMeshComponent* GiantSeaRockComp = NewObject<UStaticMeshComponent>(MockClusterActor, TEXT("SM_Rock_OffshoreGiant"));
		GiantSeaRockComp->SetupAttachment(ClusterRoot);
		GiantSeaRockComp->SetStaticMesh(ClusterMesh);
		GiantSeaRockComp->SetRelativeLocation(FVector(9000.0f, 0.0f, -400.0f));
		GiantSeaRockComp->SetRelativeScale3D(FVector(24.0f, 24.0f, 24.0f));
		GiantSeaRockComp->RegisterComponent();

		// Mock HISM actor with 2 mineable rock instances.
		AActor* MockHISMActor = TestWorld.World->SpawnActor<AActor>(
			AActor::StaticClass(), FVector(-2000.0f, 1500.0f, 100.0f), FRotator::ZeroRotator, SpawnParams);
		UInstancedStaticMeshComponent* RockISM = NewObject<UInstancedStaticMeshComponent>(MockHISMActor, TEXT("TestRockISM"));
		MockHISMActor->SetRootComponent(RockISM);
		RockISM->SetStaticMesh(SingleRockMesh);
		RockISM->RegisterComponent();
		const FTransform ISMInst0Transform(FRotator(0.0f, 45.0f, 0.0f), FVector(-2000.0f, 1500.0f, 100.0f), FVector(1.5f, 1.5f, 1.5f));
		const FTransform ISMInst1Transform(FRotator(0.0f, 160.0f, 0.0f), FVector(-2500.0f, 1800.0f, 100.0f), FVector(1.3f, 1.3f, 1.3f));
		RockISM->AddInstance(ISMInst0Transform, true);
		RockISM->AddInstance(ISMInst1Transform, true);

		RockSub->RefreshRockIndexFromWorld();
		TestEqual(TEXT("RockSubsystem indexes 1 cluster base + 1 crystal child + 2 HISM rocks (excluding giant offshore rock)"),
			RockSub->GetIndexedRockCount(), 4);

		const uint32 CrystalHash = UC_MineableRockSubsystem::ComputeStableComponentRockHash(
			CrystalChildComp->GetComponentLocation(), CrystalChildComp->GetFName(), CrystalMesh->GetFName());
		const uint32 BaseHash = UC_MineableRockSubsystem::ComputeStableComponentRockHash(
			RockBaseComp->GetComponentLocation(), RockBaseComp->GetFName(), ClusterMesh->GetFName());

		// Promote ONLY the crystal child SMC -> verify exact transform/mesh & sibling RockBaseComp stays visible!
		const FTransform ExpectedCrystalXform = CrystalChildComp->GetComponentTransform();
		AC_MineableRockActor* PromotedCrystal = RockSub->PromoteRockByHash(CrystalHash, false);
		if (TestNotNull(TEXT("Promoted crystal child rock actor spawned"), PromotedCrystal))
		{
			TestEqual(TEXT("Promoted crystal classified as MagicCrystal"), PromotedCrystal->GetResourceType(), EC_RockResourceType::MagicCrystal);
			TestEqual(TEXT("Promoted crystal preserves exact UStaticMesh"), PromotedCrystal->RockMesh->GetStaticMesh().Get(), CrystalMesh);
			TestTrue(TEXT("Promoted crystal preserves world location"),
				PromotedCrystal->GetActorLocation().Equals(ExpectedCrystalXform.GetLocation(), 1.0f));
			TestTrue(TEXT("Promoted crystal preserves world rotation"),
				PromotedCrystal->GetActorQuat().Equals(ExpectedCrystalXform.GetRotation(), 0.01f));
			TestTrue(TEXT("Promoted crystal preserves world scale"),
				PromotedCrystal->RockMesh->GetRelativeScale3D().Equals(ExpectedCrystalXform.GetScale3D(), 0.01f));

			TestTrue(TEXT("Source crystal child SMC is hidden in game"), CrystalChildComp->bHiddenInGame != 0);
			TestEqual(TEXT("Source crystal child SMC collision disabled"),
				CrystalChildComp->GetCollisionEnabled(), ECollisionEnabled::NoCollision);
			TestFalse(TEXT("Sibling rock base SMC on same cluster remains visible"), RockBaseComp->bHiddenInGame != 0);
			TestEqual(TEXT("Sibling rock base SMC collision remains QueryAndPhysics"),
				RockBaseComp->GetCollisionEnabled(), ECollisionEnabled::QueryAndPhysics);

			// Demote/destroy promoted crystal -> source child SMC cleanly restored.
			PromotedCrystal->PrepareSourceRestoreForDestroy();
			PromotedCrystal->Destroy();
			TestFalse(TEXT("Source crystal child SMC restored visible after demote"), CrystalChildComp->bHiddenInGame != 0);
			TestEqual(TEXT("Source crystal child SMC collision restored after demote"),
				CrystalChildComp->GetCollisionEnabled(), ECollisionEnabled::QueryAndPhysics);
		}

		// Promote the cluster rock base SMC -> verify mesh, scale, override material, and expanded InteractionSphere.
		AC_MineableRockActor* PromotedBase = RockSub->PromoteRockByHash(BaseHash, false);
		if (TestNotNull(TEXT("Promoted rock cluster base actor spawned"), PromotedBase))
		{
			TestEqual(TEXT("Promoted cluster base classified as Stone"), PromotedBase->GetResourceType(), EC_RockResourceType::Stone);
			TestEqual(TEXT("Promoted cluster base preserves SM_Rock_Cluster_02"), PromotedBase->RockMesh->GetStaticMesh().Get(), ClusterMesh);
			if (IsValid(OverrideMat))
			{
				TestEqual(TEXT("Promoted cluster base preserves override material"), PromotedBase->RockMesh->GetMaterial(0), OverrideMat);
			}
			TestTrue(TEXT("Large rock cluster expands InteractionSphere beyond default 155cm"),
				PromotedBase->InteractionSphere->GetUnscaledSphereRadius() > 155.0f);
			PromotedBase->PrepareSourceRestoreForDestroy();
			PromotedBase->Destroy();
		}

		// Promote HISM rock instance 0 -> verify ONLY instance 0 is hidden (zero scale) while instance 1 remains intact.
		const uint32 ISMHash0 = UC_MineableRockSubsystem::ComputeStableComponentRockHash(
			ISMInst0Transform.GetLocation(), RockISM->GetFName(), SingleRockMesh->GetFName());
		AC_MineableRockActor* PromotedISM = RockSub->PromoteRockByHash(ISMHash0, false);
		if (TestNotNull(TEXT("Promoted HISM rock actor spawned"), PromotedISM))
		{
			FTransform CurInst0, CurInst1;
			RockISM->GetInstanceTransform(0, CurInst0, true);
			RockISM->GetInstanceTransform(1, CurInst1, true);
			TestTrue(TEXT("Promoted HISM instance 0 scale zeroed"), CurInst0.GetScale3D().IsNearlyZero());
			TestTrue(TEXT("Sibling HISM instance 1 remains intact"), CurInst1.GetScale3D().Equals(ISMInst1Transform.GetScale3D(), 0.01f));

			PromotedISM->PrepareSourceRestoreForDestroy();
			PromotedISM->Destroy();
			RockISM->GetInstanceTransform(0, CurInst0, true);
			TestTrue(TEXT("HISM instance 0 restored after demote"), CurInst0.GetScale3D().Equals(ISMInst0Transform.GetScale3D(), 0.01f));
		}
	}

	return true;
}

// =================================================================================================
// 3. OakhavenTown.Survival.ForageableNodeLifecycle
// =================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FOakhavenForageableNodeLifecycleTest,
	"OakhavenTown.Survival.ForageableNodeLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FOakhavenForageableNodeLifecycleTest::RunTest(const FString& Parameters)
{
	FScopedTransientSurvivalWorld TestWorld(TEXT("OakhavenForageNodeTestWorld"));
	if (!TestNotNull(TEXT("Transient world created"), TestWorld.World)) return false;

	const FActorSpawnParameters SpawnParams = MakeSurvivalTestSpawnParams();
	AC_ForageableNodeActor* Node = TestWorld.World->SpawnActor<AC_ForageableNodeActor>(
		AC_ForageableNodeActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	APawn* Gatherer = TestWorld.World->SpawnActor<APawn>(
		APawn::StaticClass(), FVector(-100.0f, 0.0f, 0.0f), FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("ForageableNode spawned"), Node)) return false;
	if (!TestNotNull(TEXT("Gatherer pawn spawned"), Gatherer)) return false;
	if (!TestNotNull(TEXT("GlowLight component valid"), Node->GlowLight.Get())) return false;
	if (!TestNotNull(TEXT("InteractionSphere component valid"), Node->InteractionSphere.Get())) return false;

	struct FForageTypeExpectation
	{
		EC_ForageNodeType Type;
		FGameplayTag PrimaryDropTag;
		bool bExpectGlow;
		const TCHAR* Label;
	};

	const TArray<FForageTypeExpectation> ForageCases = {
		{ EC_ForageNodeType::WildBerry,        OakhavenTags::Item_Crop_WildBerry,    false, TEXT("WildBerry") },
		{ EC_ForageNodeType::WildWheat,        OakhavenTags::Item_Crop_Wheat,        false, TEXT("WildWheat") },
		{ EC_ForageNodeType::WildHerbs,        OakhavenTags::Item_Ingredient_Herbs,  false, TEXT("WildHerbs") },
		{ EC_ForageNodeType::ForestMushroom,   OakhavenTags::Item_Crop_WildMushroom, false, TEXT("ForestMushroom") },
		{ EC_ForageNodeType::GlowMushroom,     OakhavenTags::Item_Crop_GlowMushroom, true,  TEXT("GlowMushroom") },
		{ EC_ForageNodeType::CoastalShellfish, OakhavenTags::Item_Shellfish,         false, TEXT("CoastalShellfish") }
	};

	for (const FForageTypeExpectation& Case : ForageCases)
	{
		Node->ConfigureForNodeType(Case.Type, false);
		TestFalse(*FString::Printf(TEXT("%s starts unharvested"), Case.Label), Node->IsHarvested());
		TestTrue(*FString::Printf(TEXT("%s DropTable contains primary drop"), Case.Label),
			HasSurvivalDropTag(Node->DropTable, Case.PrimaryDropTag));
		TestEqual(*FString::Printf(TEXT("%s GlowLight visibility matches expectation"), Case.Label),
			Node->GlowLight->IsVisible(), Case.bExpectGlow);
	}

	// Test GlowMushroom forage -> double-forage rejection -> regrow cycle.
	Node->ConfigureForNodeType(EC_ForageNodeType::GlowMushroom, false);
	TestTrue(TEXT("GlowMushroom enables GlowLight before harvest"), Node->GlowLight->IsVisible());
	TestFalse(TEXT("GlowMushroom starts not harvested"), Node->IsHarvested());

	TestTrue(TEXT("First TryForageAuthoritative succeeds"), Node->TryForageAuthoritative(Gatherer));
	TestTrue(TEXT("IsHarvested becomes true after foraging"), Node->IsHarvested());
	TestFalse(TEXT("GlowLight turns off after GlowMushroom harvest"), Node->GlowLight->IsVisible());
	TestEqual(TEXT("InteractionSphere collision disabled after harvest"),
		Node->InteractionSphere->GetCollisionEnabled(), ECollisionEnabled::NoCollision);
	TestFalse(TEXT("Second immediate TryForageAuthoritative is rejected"), Node->TryForageAuthoritative(Gatherer));

	Node->RegrowAuthoritative();
	TestFalse(TEXT("RegrowAuthoritative restores IsHarvested == false"), Node->IsHarvested());
	TestTrue(TEXT("RegrowAuthoritative re-enables GlowLight for GlowMushroom"), Node->GlowLight->IsVisible());
	TestEqual(TEXT("RegrowAuthoritative restores InteractionSphere QueryOnly collision"),
		Node->InteractionSphere->GetCollisionEnabled(), ECollisionEnabled::QueryOnly);

	// 2. Verify animation-first foraging lifecycle on AC_ForageableNodeActor:
	//    harvest MUST NOT complete at Frame 0; plant stays visible until animation timer finishes!
	TestTrue(TEXT("BeginForageWithAnimationAuthoritative starts foraging"), Node->BeginForageWithAnimationAuthoritative(Gatherer));
	TestFalse(TEXT("ForageableNode is NOT harvested immediately on animation start"), Node->IsHarvested());
	TestTrue(TEXT("ForageableNode reports IsForagingInProgress == true"), Node->IsForagingInProgress());
	TestTrue(TEXT("ForageableNode IntactMesh stays visible while animation plays"), Node->IntactMesh->IsVisible());
	TestTrue(TEXT("GlowMushroom GlowLight stays visible while animation plays"), Node->GlowLight->IsVisible());
	TestFalse(TEXT("Re-triggering forage while in progress is rejected"), Node->BeginForageWithAnimationAuthoritative(Gatherer));

	const float NodeAnimDuration = Node->GetLastScheduledForageDuration();
	TestTrue(TEXT("Scheduled forage animation duration is within [0.75s, 2.2s]"),
		NodeAnimDuration >= 0.75f - KINDA_SMALL_NUMBER && NodeAnimDuration <= 2.2f + KINDA_SMALL_NUMBER);

	// Flush pending timer into active heap and advance partway (< full duration): still unharvested!
	AdvanceTransientWorldTimers(TestWorld.World, 0.05f);
	AdvanceTransientWorldTimers(TestWorld.World, NodeAnimDuration * 0.4f);
	TestFalse(TEXT("ForageableNode remains unharvested mid-animation"), Node->IsHarvested());
	TestTrue(TEXT("ForageableNode remains in-progress mid-animation"), Node->IsForagingInProgress());
	TestTrue(TEXT("ForageableNode IntactMesh remains visible mid-animation"), Node->IntactMesh->IsVisible());

	// Advance past full duration: harvest commits now!
	AdvanceTransientWorldTimers(TestWorld.World, NodeAnimDuration + 0.15f);
	TestTrue(TEXT("ForageableNode commits IsHarvested == true after animation finishes"), Node->IsHarvested());
	TestFalse(TEXT("ForageableNode clears IsForagingInProgress after completion"), Node->IsForagingInProgress());
	TestFalse(TEXT("ForageableNode IntactMesh hides after completion"), Node->IntactMesh->IsVisible());

	// 3. Verify animation-first foraging lifecycle on AC_ForageBushActor as well.
	AC_ForageBushActor* Bush = TestWorld.World->SpawnActor<AC_ForageBushActor>(
		AC_ForageBushActor::StaticClass(), FVector(300.0f, 0.0f, 0.0f), FRotator::ZeroRotator, SpawnParams);
	if (TestNotNull(TEXT("ForageBushActor spawned"), Bush))
	{
		TestTrue(TEXT("ForageBush BeginForageWithAnimationAuthoritative starts"), Bush->BeginForageWithAnimationAuthoritative(Gatherer));
		TestFalse(TEXT("ForageBush is NOT harvested at Frame 0"), Bush->IsHarvested());
		TestTrue(TEXT("ForageBush reports IsForagingInProgress == true"), Bush->IsForagingInProgress());
		TestFalse(TEXT("ForageBush rejects double-trigger while in progress"), Bush->BeginForageWithAnimationAuthoritative(Gatherer));

		const float BushAnimDuration = Bush->GetLastScheduledForageDuration();
		AdvanceTransientWorldTimers(TestWorld.World, 0.05f);
		AdvanceTransientWorldTimers(TestWorld.World, BushAnimDuration * 0.4f);
		TestFalse(TEXT("ForageBush remains unharvested mid-animation"), Bush->IsHarvested());
		TestTrue(TEXT("ForageBush remains in-progress mid-animation"), Bush->IsForagingInProgress());

		AdvanceTransientWorldTimers(TestWorld.World, BushAnimDuration + 0.15f);
		TestTrue(TEXT("ForageBush commits IsHarvested == true after animation finishes"), Bush->IsHarvested());
		TestFalse(TEXT("ForageBush clears IsForagingInProgress after completion"), Bush->IsForagingInProgress());
	}

	return true;
}

// =================================================================================================
// 4. OakhavenTown.Survival.CraftingStationsRecipes
// =================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FOakhavenCraftingStationsRecipesTest,
	"OakhavenTown.Survival.CraftingStationsRecipes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FOakhavenCraftingStationsRecipesTest::RunTest(const FString& Parameters)
{
	FScopedTransientSurvivalWorld TestWorld(TEXT("OakhavenCraftingStationsTestWorld"));
	if (!TestNotNull(TEXT("Transient world created"), TestWorld.World)) return false;

	const FActorSpawnParameters SpawnParams = MakeSurvivalTestSpawnParams();

	// 1. WindmillMillstone: Wheat -> Flour recipe, no fire/heat emission.
	AC_SurvivalCraftingStationActor* Millstone = TestWorld.World->SpawnActor<AC_SurvivalCraftingStationActor>(
		AC_SurvivalCraftingStationActor::StaticClass(), FVector(0.0f, 0.0f, 0.0f), FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("WindmillMillstone spawned"), Millstone)) return false;
	Millstone->ConfigureForStationType(EC_CraftingStationType::WindmillMillstone, false);
	TestFalse(TEXT("WindmillMillstone does not emit heat/fire light"), Millstone->bEmitHeatAndFireLight);
	TestNotNull(TEXT("WindmillMillstone has Wheat -> Flour recipe"),
		FindRecipeByIO(Millstone->Recipes, OakhavenTags::Item_Crop_Wheat, OakhavenTags::Item_Flour));
	if (TestNotNull(TEXT("WindmillMillstone CraftInteractable valid"), Millstone->CraftInteractable.Get()))
	{
		TestEqual(TEXT("WindmillMillstone uses Action_MillGrain"),
			Millstone->CraftInteractable->ActionTag.GetTagName(), OakhavenTags::Action_MillGrain.GetTag().GetTagName());
	}

	// 2. CarpenterWorkbench: tool recipes with bSkipIfPlayerAlreadyOwnsOutput == true + plank recipes.
	AC_SurvivalCraftingStationActor* Workbench = TestWorld.World->SpawnActor<AC_SurvivalCraftingStationActor>(
		AC_SurvivalCraftingStationActor::StaticClass(), FVector(400.0f, 0.0f, 0.0f), FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("CarpenterWorkbench spawned"), Workbench)) return false;
	Workbench->ConfigureForStationType(EC_CraftingStationType::CarpenterWorkbench, false);
	TestFalse(TEXT("CarpenterWorkbench does not emit heat/fire light"), Workbench->bEmitHeatAndFireLight);

	const TArray<FGameplayTag> ToolOutputs = {
		OakhavenTags::Item_Axe,
		OakhavenTags::Item_Pickaxe,
		OakhavenTags::Item_Hoe,
		OakhavenTags::Item_FishingRod
	};
	for (const FGameplayTag& ToolTag : ToolOutputs)
	{
		const FC_SurvivalRecipe* ToolRecipe = FindRecipeByIO(Workbench->Recipes, FGameplayTag(), ToolTag);
		if (TestNotNull(*FString::Printf(TEXT("Workbench has tool recipe for %s"), *ToolTag.ToString()), ToolRecipe))
		{
			TestTrue(*FString::Printf(TEXT("Tool recipe %s skips if player already owns output"), *ToolTag.ToString()),
				ToolRecipe->bSkipIfPlayerAlreadyOwnsOutput);
		}
	}

	const FC_SurvivalRecipe* PinePlankRecipe = FindRecipeByIO(Workbench->Recipes, OakhavenTags::Item_PineWood, OakhavenTags::Item_Plank);
	const FC_SurvivalRecipe* OakPlankRecipe = FindRecipeByIO(Workbench->Recipes, OakhavenTags::Item_Wood, OakhavenTags::Item_Plank);
	if (TestNotNull(TEXT("Workbench has PineWood -> Plank recipe"), PinePlankRecipe))
	{
		TestFalse(TEXT("PineWood -> Plank recipe does not skip when owned"), PinePlankRecipe->bSkipIfPlayerAlreadyOwnsOutput);
	}
	if (TestNotNull(TEXT("Workbench has Wood -> Plank recipe"), OakPlankRecipe))
	{
		TestFalse(TEXT("Wood -> Plank recipe does not skip when owned"), OakPlankRecipe->bSkipIfPlayerAlreadyOwnsOutput);
	}

	// 3. OreSmelter: emits heat/fire light and includes IronOre -> IronIngot smelting recipe.
	AC_SurvivalCraftingStationActor* Smelter = TestWorld.World->SpawnActor<AC_SurvivalCraftingStationActor>(
		AC_SurvivalCraftingStationActor::StaticClass(), FVector(800.0f, 0.0f, 0.0f), FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("OreSmelter spawned"), Smelter)) return false;
	Smelter->ConfigureForStationType(EC_CraftingStationType::OreSmelter, false);
	TestTrue(TEXT("OreSmelter enables bEmitHeatAndFireLight"), Smelter->bEmitHeatAndFireLight);
	TestNotNull(TEXT("OreSmelter has IronOre -> IronIngot recipe"),
		FindRecipeByIO(Smelter->Recipes, OakhavenTags::Item_IronOre, OakhavenTags::Item_IronIngot));

	// 4. CampfireGrill: emits heat/fire light and includes RiverFish -> RoastedFish cooking recipe.
	AC_SurvivalCraftingStationActor* Campfire = TestWorld.World->SpawnActor<AC_SurvivalCraftingStationActor>(
		AC_SurvivalCraftingStationActor::StaticClass(), FVector(1200.0f, 0.0f, 0.0f), FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("CampfireGrill spawned"), Campfire)) return false;
	Campfire->ConfigureForStationType(EC_CraftingStationType::CampfireGrill, false);
	TestTrue(TEXT("CampfireGrill enables bEmitHeatAndFireLight"), Campfire->bEmitHeatAndFireLight);
	TestNotNull(TEXT("CampfireGrill has RiverFish -> RoastedFish recipe"),
		FindRecipeByIO(Campfire->Recipes, OakhavenTags::Item_Ingredient_RiverFish, OakhavenTags::Item_Food_RoastedFish));

	return true;
}

// =================================================================================================
// 5. OakhavenTown.Survival.WellAndFishingCooldown
// =================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FOakhavenWellAndFishingCooldownTest,
	"OakhavenTown.Survival.WellAndFishingCooldown",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FOakhavenWellAndFishingCooldownTest::RunTest(const FString& Parameters)
{
	FScopedTransientSurvivalWorld TestWorld(TEXT("OakhavenWellAndFishingTestWorld"));
	if (!TestNotNull(TEXT("Transient world created"), TestWorld.World)) return false;

	const FActorSpawnParameters SpawnParams = MakeSurvivalTestSpawnParams();
	AC_WaterWellActor* Well = TestWorld.World->SpawnActor<AC_WaterWellActor>(
		AC_WaterWellActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	AC_FishingSpotActor* FishingSpot = TestWorld.World->SpawnActor<AC_FishingSpotActor>(
		AC_FishingSpotActor::StaticClass(), FVector(500.0f, 0.0f, 0.0f), FRotator::ZeroRotator, SpawnParams);
	APawn* Survivor = TestWorld.World->SpawnActor<APawn>(
		APawn::StaticClass(), FVector(-120.0f, 0.0f, 0.0f), FRotator::ZeroRotator, SpawnParams);

	if (!TestNotNull(TEXT("WaterWell spawned"), Well)) return false;
	if (!TestNotNull(TEXT("FishingSpot spawned"), FishingSpot)) return false;
	if (!TestNotNull(TEXT("Survivor pawn spawned"), Survivor)) return false;

	// 1. WaterWell component wiring, ActionTag validity, and draw cooldown enforcement.
	TestNotNull(TEXT("WaterWell SmartObjectComponent is non-null"), Well->SmartObjectComponent.Get());
	TestNotNull(TEXT("WaterWell SmartObjectAffordance is non-null"), Well->SmartObjectAffordance.Get());
	if (TestNotNull(TEXT("WaterWell WellInteractable is non-null"), Well->WellInteractable.Get()))
	{
		TestTrue(TEXT("WaterWell ActionTag is valid"), Well->WellInteractable->ActionTag.IsValid());
		TestEqual(TEXT("WaterWell ActionTag matches Action_WaterWell"),
			Well->WellInteractable->ActionTag.GetTagName(), OakhavenTags::Action_WaterWell.GetTag().GetTagName());
	}
	TestTrue(TEXT("First TryDrawWaterAuthoritative succeeds"), Well->TryDrawWaterAuthoritative(Survivor));
	TestFalse(TEXT("Immediate second TryDrawWaterAuthoritative blocked by cooldown"), Well->TryDrawWaterAuthoritative(Survivor));

	// 2. FishingSpot component wiring, ActionTag validity, and fishing cooldown enforcement.
	TestNotNull(TEXT("FishingSpot SmartObjectComponent is non-null"), FishingSpot->SmartObjectComponent.Get());
	TestNotNull(TEXT("FishingSpot SmartObjectAffordance is non-null"), FishingSpot->SmartObjectAffordance.Get());
	if (TestNotNull(TEXT("FishingSpot FishingInteractable is non-null"), FishingSpot->FishingInteractable.Get()))
	{
		TestTrue(TEXT("FishingSpot ActionTag is valid"), FishingSpot->FishingInteractable->ActionTag.IsValid());
		TestEqual(TEXT("FishingSpot ActionTag matches Action_Fish"),
			FishingSpot->FishingInteractable->ActionTag.GetTagName(), OakhavenTags::Action_Fish.GetTag().GetTagName());
	}
	TestTrue(TEXT("First TryFishAuthoritative succeeds"), FishingSpot->TryFishAuthoritative(Survivor));
	TestFalse(TEXT("Immediate second TryFishAuthoritative blocked by cooldown"), FishingSpot->TryFishAuthoritative(Survivor));

	return true;
}

// =================================================================================================
// 6. OakhavenTown.Survival.HotbarToolAndCrossSessionIntegration
// =================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FOakhavenHotbarToolIntegrationTest,
	"OakhavenTown.Survival.HotbarToolAndCrossSessionIntegration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FOakhavenHotbarToolIntegrationTest::RunTest(const FString& Parameters)
{
	FScopedTransientSurvivalWorld TestWorld(TEXT("OakhavenHotbarToolIntegrationWorld"));
	if (!TestNotNull(TEXT("Transient world created"), TestWorld.World)) return false;

	const FActorSpawnParameters SpawnParams = MakeSurvivalTestSpawnParams();
	APawn* Survivor = TestWorld.World->SpawnActor<APawn>(
		APawn::StaticClass(), FVector(-140.0f, 0.0f, 0.0f), FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("Survivor pawn spawned"), Survivor)) return false;

	UNI_HeldItemVisualComponent* HeldComp = NewObject<UNI_HeldItemVisualComponent>(Survivor, TEXT("TestHeldVisual"));
	HeldComp->RegisterComponent();

	// 1. Choppable tree multiplier strictly tracks NI hotbar held Axe.
	AC_ChoppableTreeActor* Tree = TestWorld.World->SpawnActor<AC_ChoppableTreeActor>(
		AC_ChoppableTreeActor::StaticClass(), FVector(0.0f, 0.0f, 0.0f), FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("Tree spawned"), Tree)) return false;
	Tree->InitializeFromForestEntry(0x2001u, nullptr, FVector::OneVector, EC_TreeSpecies::MagicWillow, false);
	const float InitialTreeHp = Tree->GetCurrentHealth();
	TestTrue(TEXT("MagicWillow has >= 5.0 health for multi-hit tool test"), InitialTreeHp >= 5.0f);

	HeldComp->ClearHeldItem();
	TestTrue(TEXT("Bare-hand chop applies 1x damage"), Tree->ApplyChopHit(Survivor, 1.0f));
	TestEqual(TEXT("Tree health drops by 1.0 bare-handed"), Tree->GetCurrentHealth(), InitialTreeHp - 1.0f, KINDA_SMALL_NUMBER);

	HeldComp->SetHeldItemTag(OakhavenTags::Item_Pickaxe.GetTag());
	TestTrue(TEXT("Wrong tool (Pickaxe) on tree applies 1x damage"), Tree->ApplyChopHit(Survivor, 1.0f));
	TestEqual(TEXT("Tree health drops by 1.0 with Pickaxe"), Tree->GetCurrentHealth(), InitialTreeHp - 2.0f, KINDA_SMALL_NUMBER);

	HeldComp->SetHeldItemTag(OakhavenTags::Item_Axe.GetTag());
	TestTrue(TEXT("Held Axe applies 2x chop damage"), Tree->ApplyChopHit(Survivor, 1.0f));
	TestEqual(TEXT("Tree health drops by 2.0 with held Axe"), Tree->GetCurrentHealth(), InitialTreeHp - 4.0f, KINDA_SMALL_NUMBER);

	// 2. Mineable rock strictly requires NI hotbar held Pickaxe (bare-hand & Axe rejected, Pickaxe deals 2x).
	AC_MineableRockActor* Rock = TestWorld.World->SpawnActor<AC_MineableRockActor>(
		AC_MineableRockActor::StaticClass(), FVector(300.0f, 0.0f, 0.0f), FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("Rock spawned"), Rock)) return false;
	Rock->ConfigureForResourceType(EC_RockResourceType::IronOre, false);
	const float InitialRockHp = Rock->GetCurrentHealth();
	const FDamageEvent RockDmg;

	HeldComp->ClearHeldItem();
	TestFalse(TEXT("Bare-hand on rock is rejected"), Rock->ApplyMineHit(Survivor, 1.0f));
	TestEqual(TEXT("Bare-hand TakeDamage on rock deals 0"), Rock->TakeDamage(50.0f, RockDmg, nullptr, Survivor), 0.0f, KINDA_SMALL_NUMBER);
	TestEqual(TEXT("Rock health unchanged bare-handed"), Rock->GetCurrentHealth(), InitialRockHp, KINDA_SMALL_NUMBER);

	HeldComp->SetHeldItemTag(OakhavenTags::Item_Axe.GetTag());
	TestFalse(TEXT("Wrong tool (Axe) on rock is rejected"), Rock->ApplyMineHit(Survivor, 1.0f));
	TestEqual(TEXT("Wrong tool (Axe) TakeDamage on rock deals 0"), Rock->TakeDamage(50.0f, RockDmg, nullptr, Survivor), 0.0f, KINDA_SMALL_NUMBER);
	TestEqual(TEXT("Rock health unchanged with Axe"), Rock->GetCurrentHealth(), InitialRockHp, KINDA_SMALL_NUMBER);

	HeldComp->SetHeldItemTag(OakhavenTags::Item_Pickaxe.GetTag());
	TestTrue(TEXT("Held Pickaxe applies 2x mine damage"), Rock->ApplyMineHit(Survivor, 1.0f));
	TestEqual(TEXT("Rock health drops by 2.0 with held Pickaxe"), Rock->GetCurrentHealth(), InitialRockHp - 2.0f, KINDA_SMALL_NUMBER);

	// 3. Forageable node TakeDamage requires held Sickle (left-click swing).
	AC_ForageableNodeActor* ForageNode = TestWorld.World->SpawnActor<AC_ForageableNodeActor>(
		AC_ForageableNodeActor::StaticClass(), FVector(600.0f, 0.0f, 0.0f), FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("ForageNode spawned"), ForageNode)) return false;
	ForageNode->ConfigureForNodeType(EC_ForageNodeType::WildWheat, false);

	const FDamageEvent GenericDmg;
	HeldComp->ClearHeldItem();
	TestEqual(TEXT("Bare-hand damage does not harvest ForageNode"), ForageNode->TakeDamage(1.0f, GenericDmg, nullptr, Survivor), 0.0f, KINDA_SMALL_NUMBER);
	TestFalse(TEXT("ForageNode remains unharvested without Sickle"), ForageNode->IsHarvested());

	HeldComp->SetHeldItemTag(OakhavenTags::Item_Sickle.GetTag());
	TestTrue(TEXT("Held Sickle TakeDamage harvests ForageNode"), ForageNode->TakeDamage(1.0f, GenericDmg, nullptr, Survivor) > 0.0f);
	TestTrue(TEXT("ForageNode is harvested after Sickle swing"), ForageNode->IsHarvested());

	// 4. FishingSpot TakeDamage requires held FishingRod (left-click cast).
	AC_FishingSpotActor* FishingSpot = TestWorld.World->SpawnActor<AC_FishingSpotActor>(
		AC_FishingSpotActor::StaticClass(), FVector(900.0f, 0.0f, 0.0f), FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("FishingSpot spawned"), FishingSpot)) return false;

	HeldComp->ClearHeldItem();
	TestEqual(TEXT("Bare-hand damage ignored by FishingSpot"), FishingSpot->TakeDamage(1.0f, GenericDmg, nullptr, Survivor), 0.0f, KINDA_SMALL_NUMBER);

	HeldComp->SetHeldItemTag(OakhavenTags::Item_FishingRod.GetTag());
	TestTrue(TEXT("Held FishingRod TakeDamage triggers fishing"), FishingSpot->TakeDamage(1.0f, GenericDmg, nullptr, Survivor) > 0.0f);
	TestEqual(TEXT("Immediate second FishingRod TakeDamage blocked by cooldown"), FishingSpot->TakeDamage(1.0f, GenericDmg, nullptr, Survivor), 0.0f, KINDA_SMALL_NUMBER);

	// 5. Overlay mappings cover Sickle, Food, and Crop items.
	const FCB_FeatureConfig BridgeConfig;
	TestTrue(TEXT("Sickle mapped in HeldItemTagToOverlayTag"), BridgeConfig.HeldItemTagToOverlayTag.Contains(OakhavenTags::Item_Sickle.GetTag()));
	TestTrue(TEXT("GameItems.Food mapped in HeldItemTagToOverlayTag"),
		BridgeConfig.HeldItemTagToOverlayTag.Contains(FGameplayTag::RequestGameplayTag(FName(TEXT("GameItems.Food")), false)));
	TestTrue(TEXT("GameItems.Crop mapped in HeldItemTagToOverlayTag"),
		BridgeConfig.HeldItemTagToOverlayTag.Contains(FGameplayTag::RequestGameplayTag(FName(TEXT("GameItems.Crop")), false)));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
