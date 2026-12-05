// Copyright Cooker. All Rights Reserved.
// [Physical Isolation Showcase Module]

#include "Actors/CGAS_ShowcaseDummy.h"
#include "Net/UnrealNetwork.h"
#include "Actors/CGAS_ShowcaseLevelArchitect.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/WidgetComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"
#include "GameplayEffect.h"
#include "GameplayEffectComponents/AssetTagsGameplayEffectComponent.h"

#include "Components/CGAS_AbilitySystemComponent.h"
#include "Components/Submodules/CGAS_VitalSet.h"
#include "Components/Submodules/CGAS_MetaSet.h"
#include "Components/Submodules/CGAS_CombatSet.h"
#include "Components/Submodules/CGAS_MovementSet.h"
#include "Components/Submodules/CGAS_ResourceSet.h"
#include "Components/Submodules/CGAS_AttributeSet.h"
#include "Types/CGAS_Tags.h"
#include "Utils/CGAS_ShowcaseFontUtils.h"

#include "Components/SGAS_NPCComponent.h"
#include "Types/SGAS_StatTypes.h"
#include "Data/SGAS_StatRegistry.h"

// ============================================================================
// 原生可复制演示 GameplayEffect 子类实现 [P1-46 Fix]
// ============================================================================

UCGAS_ShowcaseArmorShredEffect::UCGAS_ShowcaseArmorShredEffect()
{
	DurationPolicy = EGameplayEffectDurationType::Infinite;
}

void UCGAS_ShowcaseArmorShredEffect::PostInitProperties()
{
	Super::PostInitProperties();
	if (Modifiers.IsEmpty())
	{
		FGameplayModifierInfo Mod;
		Mod.Attribute = UCGAS_CombatSet::GetArmorAttribute();
		Mod.ModifierOp = EGameplayModOp::Additive;
		FSetByCallerFloat SetByCaller;
		SetByCaller.DataTag = CGAS_Tags::Attribute::Combat::Armor;
		Mod.ModifierMagnitude = FGameplayEffectModifierMagnitude(SetByCaller);
		Modifiers.Add(Mod);
	}
}

UCGAS_ShowcaseTempHealthBuffEffect::UCGAS_ShowcaseTempHealthBuffEffect()
{
	DurationPolicy = EGameplayEffectDurationType::Infinite;
}

void UCGAS_ShowcaseTempHealthBuffEffect::PostInitProperties()
{
	Super::PostInitProperties();
	if (Modifiers.IsEmpty())
	{
		FGameplayModifierInfo Mod;
		Mod.Attribute = UCGAS_VitalSet::GetHealthAttribute();
		Mod.ModifierOp = EGameplayModOp::Additive;
		FSetByCallerFloat SetByCaller;
		SetByCaller.DataTag = CGAS_Tags::Attribute::Vital::Health;
		Mod.ModifierMagnitude = FGameplayEffectModifierMagnitude(SetByCaller);
		Modifiers.Add(Mod);
	}
}

UCGAS_ShowcaseTempMaxHealthBuffEffect::UCGAS_ShowcaseTempMaxHealthBuffEffect()
{
	DurationPolicy = EGameplayEffectDurationType::Infinite;
}

void UCGAS_ShowcaseTempMaxHealthBuffEffect::PostInitProperties()
{
	Super::PostInitProperties();
	if (Modifiers.IsEmpty())
	{
		FGameplayModifierInfo Mod;
		Mod.Attribute = UCGAS_VitalSet::GetMaxHealthAttribute();
		Mod.ModifierOp = EGameplayModOp::Additive;
		FSetByCallerFloat SetByCaller;
		SetByCaller.DataTag = CGAS_Tags::Attribute::Vital::MaxHealth;
		Mod.ModifierMagnitude = FGameplayEffectModifierMagnitude(SetByCaller);
		Modifiers.Add(Mod);
	}
}

UCGAS_ShowcasePersistentBuffEffect::UCGAS_ShowcasePersistentBuffEffect()
{
	DurationPolicy = EGameplayEffectDurationType::Infinite;
PRAGMA_DISABLE_DEPRECATION_WARNINGS
	StackingType = EGameplayEffectStackingType::AggregateByTarget;
PRAGMA_ENABLE_DEPRECATION_WARNINGS
	StackLimitCount = 5;

	AssetTagsComp = CreateDefaultSubobject<UAssetTagsGameplayEffectComponent>(TEXT("AssetTagsComponent"));
	if (AssetTagsComp) GEComponents.Add(AssetTagsComp);
}

void UCGAS_ShowcasePersistentBuffEffect::PostInitProperties()
{
	Super::PostInitProperties();
	if (AssetTagsComp)
	{
		FInheritedTagContainer TagMods;
		TagMods.Added.AddTag(CGAS_Tags::Persistence::SaveEffect);
		AssetTagsComp->SetAndApplyAssetTagChanges(TagMods);
	}
	CachedAssetTags.AddTag(CGAS_Tags::Persistence::SaveEffect);
}

UCGAS_ShowcaseCooldownEffect::UCGAS_ShowcaseCooldownEffect()
{
	DurationPolicy = EGameplayEffectDurationType::HasDuration;
	DurationMagnitude = FGameplayEffectModifierMagnitude(FScalableFloat(5.0f));
}

// ============================================================================
// ACGAS_ShowcaseDummy
// ============================================================================

ACGAS_ShowcaseDummy::ACGAS_ShowcaseDummy(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;

	GetCapsuleComponent()->InitCapsuleSize(35.f, 88.f);
	GetCapsuleComponent()->SetCollisionProfileName(UCollisionProfile::Pawn_ProfileName);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderMeshObj(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereMeshObj(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMeshObj(TEXT("/Engine/BasicShapes/Cube.Cube"));
	UStaticMesh* CylinderMesh = CylinderMeshObj.Succeeded() ? CylinderMeshObj.Object : nullptr;
	UStaticMesh* SphereMesh = SphereMeshObj.Succeeded() ? SphereMeshObj.Object : nullptr;
	UStaticMesh* CubeMesh = CubeMeshObj.Succeeded() ? CubeMeshObj.Object : nullptr;

	PedestalMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PedestalMesh"));
	PedestalMesh->SetupAttachment(GetRootComponent());
	if (CylinderMesh) PedestalMesh->SetStaticMesh(CylinderMesh);
	PedestalMesh->SetRelativeLocation(FVector(0.f, 0.f, -84.f));
	PedestalMesh->SetRelativeScale3D(FVector(1.1f, 1.1f, 0.08f));
	PedestalMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	PedestalMesh->SetCollisionResponseToAllChannels(ECR_Block);

	VisualBodyMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("VisualBodyMesh"));
	VisualBodyMesh->SetupAttachment(GetRootComponent());
	if (CylinderMesh) VisualBodyMesh->SetStaticMesh(CylinderMesh);
	VisualBodyMesh->SetRelativeLocation(FVector(0.f, 0.f, -10.f));
	VisualBodyMesh->SetRelativeScale3D(FVector(0.55f, 0.55f, 1.25f));
	VisualBodyMesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	VisualBodyMesh->SetCollisionResponseToAllChannels(ECR_Block);

	VisualHeadMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("VisualHeadMesh"));
	VisualHeadMesh->SetupAttachment(GetRootComponent());
	if (SphereMesh) VisualHeadMesh->SetStaticMesh(SphereMesh);
	VisualHeadMesh->SetRelativeLocation(FVector(0.f, 0.f, 62.f));
	VisualHeadMesh->SetRelativeScale3D(FVector(0.42f, 0.42f, 0.42f));
	VisualHeadMesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);

	VisualVisorMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("VisualVisorMesh"));
	VisualVisorMesh->SetupAttachment(GetRootComponent());
	if (CubeMesh) VisualVisorMesh->SetStaticMesh(CubeMesh);
	VisualVisorMesh->SetRelativeLocation(FVector(18.f, 0.f, 64.f));
	VisualVisorMesh->SetRelativeScale3D(FVector(0.10f, 0.32f, 0.12f));
	VisualVisorMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	OverheadTelemetryText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("OverheadTelemetryText"));
	OverheadTelemetryText->SetupAttachment(GetRootComponent());
	OverheadTelemetryText->SetRelativeLocation(FVector(0.f, 0.f, 110.f));
	OverheadTelemetryText->SetRelativeRotation(FRotator::ZeroRotator);
	OverheadTelemetryText->SetHorizontalAlignment(EHTA_Center);
	OverheadTelemetryText->SetVerticalAlignment(EVRTA_TextBottom);
	OverheadTelemetryText->SetWorldSize(18.f);
	OverheadTelemetryText->SetTextRenderColor(FColor::White);

	ShowcaseNPCComp = CreateDefaultSubobject<USGAS_NPCComponent>(TEXT("ShowcaseNPCComp"));

	DummyDisplayName = FText::FromString(TEXT("受试目标体"));
}

void ACGAS_ShowcaseDummy::GetPresetColors(ECGAS_DummyPreset Preset, FLinearColor& OutDummyColor, FLinearColor& OutVisorColor)
{
	OutDummyColor = FLinearColor(0.2f, 0.6f, 1.0f);
	OutVisorColor = FLinearColor(0.1f, 0.9f, 1.0f);

	switch (Preset)
	{
	case ECGAS_DummyPreset::Full_VitalAndMeta:
		OutDummyColor = FLinearColor(0.15f, 0.75f, 0.35f);
		OutVisorColor = FLinearColor(0.2f, 1.0f, 0.4f);
		break;
	case ECGAS_DummyPreset::Full_VitalOnly:
		OutDummyColor = FLinearColor(0.2f, 0.6f, 0.9f);
		OutVisorColor = FLinearColor(0.3f, 0.8f, 1.0f);
		break;
	case ECGAS_DummyPreset::Full_CoexistenceLegacy:
		OutDummyColor = FLinearColor(0.85f, 0.45f, 0.1f);
		OutVisorColor = FLinearColor(1.0f, 0.6f, 0.1f);
		break;
	case ECGAS_DummyPreset::Sim_StandardCitizen:
		OutDummyColor = FLinearColor(0.9f, 0.7f, 0.1f);
		OutVisorColor = FLinearColor(1.0f, 0.9f, 0.2f);
		break;
	case ECGAS_DummyPreset::Sim_PromotableGuard:
		OutDummyColor = FLinearColor(0.7f, 0.25f, 0.85f);
		OutVisorColor = FLinearColor(0.9f, 0.4f, 1.0f);
		break;
	case ECGAS_DummyPreset::Sim_CustomSlots13To31:
		OutDummyColor = FLinearColor(0.15f, 0.85f, 0.8f);
		OutVisorColor = FLinearColor(0.3f, 1.0f, 0.95f);
		break;
	case ECGAS_DummyPreset::Sim_NoHealthConfigured:
		OutDummyColor = FLinearColor(0.6f, 0.6f, 0.65f);
		OutVisorColor = FLinearColor(0.8f, 0.8f, 0.9f);
		break;
	default:
		break;
	}
}

void ACGAS_ShowcaseDummy::RefreshVisualMaterials()
{
	FLinearColor DummyColor, VisorColor;
	GetPresetColors(DummyPreset, DummyColor, VisorColor);

	UMaterialInterface* BaseMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	if (!BaseMat) return;

	if (VisualBodyMesh)
	{
		UMaterialInstanceDynamic* BodyDyn = UMaterialInstanceDynamic::Create(BaseMat, this);
		if (BodyDyn) { BodyDyn->SetVectorParameterValue(TEXT("Color"), DummyColor); VisualBodyMesh->SetMaterial(0, BodyDyn); }
	}
	if (VisualHeadMesh)
	{
		UMaterialInstanceDynamic* HeadDyn = UMaterialInstanceDynamic::Create(BaseMat, this);
		if (HeadDyn) { HeadDyn->SetVectorParameterValue(TEXT("Color"), DummyColor * 0.85f); VisualHeadMesh->SetMaterial(0, HeadDyn); }
	}
	if (VisualVisorMesh)
	{
		UMaterialInstanceDynamic* VisorDyn = UMaterialInstanceDynamic::Create(BaseMat, this);
		if (VisorDyn) { VisorDyn->SetVectorParameterValue(TEXT("Color"), VisorColor); VisualVisorMesh->SetMaterial(0, VisorDyn); }
	}
	if (PedestalMesh)
	{
		UMaterialInstanceDynamic* PedDyn = UMaterialInstanceDynamic::Create(BaseMat, this);
		if (PedDyn) { PedDyn->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.08f, 0.10f, 0.14f)); PedestalMesh->SetMaterial(0, PedDyn); }
	}
}

void ACGAS_ShowcaseDummy::BindDeterministicRegistries()
{
	if (HasAuthority() || !ShowcaseNPCComp) return;

	if (ACGAS_ShowcaseLevelArchitect* Arch = ACGAS_ShowcaseLevelArchitect::Get(this))
	{
		const bool bUseActiveDecay = (HasZoneTag(FName(TEXT("Dummy7A_Left"))) ||
									  HasZoneTag(FName(TEXT("Dummy7A_Right"))) ||
									  HasZoneTag(FName(TEXT("Dummy7B_Near"))) ||
									  HasZoneTag(FName(TEXT("Dummy7B_Mid"))) ||
									  HasZoneTag(FName(TEXT("Dummy7B_Far"))) ||
									  HasZoneTag(FName(TEXT("BenchmarkCrowd"))));
		// [P1-43 Fix] Zone 7 假人若此前被默认 0 衰减表占位，收到 ZoneTag 后强制纠偏为 ActiveDecayStatRegistry
		USGAS_StatRegistry* DesiredRegistry = bUseActiveDecay ? Arch->GetActiveDecayStatRegistry() : Arch->GetShowcaseStatRegistry();
		if (!ShowcaseNPCComp->StatRegistry || (bUseActiveDecay && ShowcaseNPCComp->StatRegistry == Arch->GetShowcaseStatRegistry()))
		{
			ShowcaseNPCComp->StatRegistry = DesiredRegistry;
		}
		if (!ShowcaseNPCComp->TagRegistry)
		{
			ShowcaseNPCComp->TagRegistry = Arch->GetShowcaseTagRegistryV1();
		}
		if (ShowcaseNPCComp->ThresholdRuleSets.IsEmpty() && Arch->GetShowcaseRuleSet())
		{
			ShowcaseNPCComp->ThresholdRuleSets.Add(Arch->GetShowcaseRuleSet());
			ShowcaseNPCComp->BuildThresholdIndex();
		}
	}
}

void ACGAS_ShowcaseDummy::OnRep_DummyPreset()
{
	RefreshVisualMaterials();
	BindDeterministicRegistries();
	UpdateTelemetryDisplay();
}

void ACGAS_ShowcaseDummy::OnRep_DummyZoneTag()
{
	BindDeterministicRegistries();
	UpdateTelemetryDisplay();
}

void ACGAS_ShowcaseDummy::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(ACGAS_ShowcaseDummy, DummyDisplayName);
	DOREPLIFETIME(ACGAS_ShowcaseDummy, RoleDescription);
	DOREPLIFETIME(ACGAS_ShowcaseDummy, DummyPreset);
	DOREPLIFETIME(ACGAS_ShowcaseDummy, DummyZoneTag);
	DOREPLIFETIME(ACGAS_ShowcaseDummy, LastShieldAbsorbedInContext);
	DOREPLIFETIME(ACGAS_ShowcaseDummy, LastDamageMitigated);
	DOREPLIFETIME(ACGAS_ShowcaseDummy, CurrentLOD);
}

void ACGAS_ShowcaseDummy::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	RefreshVisualMaterials();
	OverheadTelemetryText->SetRelativeLocation(FVector(0.f, 0.f, 110.f));
	FCGAS_ShowcaseFontUtils::ApplyChineseFont(OverheadTelemetryText, 18.f, EHTA_Center, EVRTA_TextBottom);
	UpdateTelemetryDisplay();
}

void ACGAS_ShowcaseDummy::BeginPlay()
{
	Super::BeginPlay();
	RefreshVisualMaterials();
	BindDeterministicRegistries();
	OverheadTelemetryText->SetRelativeLocation(FVector(0.f, 0.f, 110.f));
	FCGAS_ShowcaseFontUtils::ApplyChineseFont(OverheadTelemetryText, 18.f, EHTA_Center, EVRTA_TextBottom);
	UpdateTelemetryDisplay();
}

void ACGAS_ShowcaseDummy::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (HasAuthority() && ShowcaseNPCComp) CurrentLOD = ShowcaseNPCComp->GetSimLOD();

	if (APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr)
	{
		if (APlayerCameraManager* CamMgr = PC->PlayerCameraManager)
		{
			const FVector CamLoc = CamMgr->GetCameraLocation();
			const FVector ToCam = CamLoc - GetActorLocation();
			const FRotator LookAtYaw(0.f, ToCam.Rotation().Yaw, 0.f);

			if (!Cached3DWidgetComp.IsValid())
			{
				TArray<UWidgetComponent*> WidgetComps;
				GetComponents<UWidgetComponent>(WidgetComps);
				for (UWidgetComponent* WC : WidgetComps)
				{
					if (WC && WC->ComponentHasTag(FName(TEXT("ShowcaseFont3DWidget"))))
					{
						Cached3DWidgetComp = WC;
						break;
					}
				}
			}
			if (Cached3DWidgetComp.IsValid()) Cached3DWidgetComp->SetWorldRotation(LookAtYaw);
		}
	}

	TelemetryUpdateTimer += DeltaSeconds;
	if (TelemetryUpdateTimer < 0.08f) return;
	TelemetryUpdateTimer = 0.0f;
	UpdateTelemetryDisplay();
}

void ACGAS_ShowcaseDummy::ApplyPresetConfig()
{
	if (!HasAuthority()) return;

	UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	if (!ASC) return;

	ASC->InitAbilityActorInfo(this, this);

	// 清理已有临时效果（如破甲 GE / 临时 Buff GE）
	FGameplayEffectQuery RemoveAllQuery;
	ASC->RemoveActiveEffects(RemoveAllQuery);

	AActor* AttributeOuter = ASC->GetOwner() ? ASC->GetOwner() : static_cast<AActor*>(this);

	switch (DummyPreset)
	{
	case ECGAS_DummyPreset::Full_VitalAndMeta:
		{
			if (!ASC->GetSet<UCGAS_VitalSet>()) ASC->AddSpawnedAttribute(NewObject<UCGAS_VitalSet>(AttributeOuter));
			if (!ASC->GetSet<UCGAS_MetaSet>()) ASC->AddSpawnedAttribute(NewObject<UCGAS_MetaSet>(AttributeOuter));
			if (!ASC->GetSet<UCGAS_CombatSet>()) ASC->AddSpawnedAttribute(NewObject<UCGAS_CombatSet>(AttributeOuter));
			if (!ASC->GetSet<UCGAS_MovementSet>()) ASC->AddSpawnedAttribute(NewObject<UCGAS_MovementSet>(AttributeOuter));
			if (!ASC->GetSet<UCGAS_ResourceSet>()) ASC->AddSpawnedAttribute(NewObject<UCGAS_ResourceSet>(AttributeOuter));

			ASC->SetNumericAttributeBase(UCGAS_VitalSet::GetMaxHealthAttribute(), InitialMaxHealth);
			ASC->SetNumericAttributeBase(UCGAS_VitalSet::GetHealthAttribute(), InitialHealth);
			ASC->SetNumericAttributeBase(UCGAS_VitalSet::GetMaxShieldAttribute(), InitialMaxShield);
			ASC->SetNumericAttributeBase(UCGAS_VitalSet::GetShieldAttribute(), InitialShield);
			ASC->SetNumericAttributeBase(UCGAS_CombatSet::GetAttackPowerAttribute(), 30.0f);
			ASC->SetNumericAttributeBase(UCGAS_MovementSet::GetMoveSpeedAttribute(), InitialMoveSpeed);

			// [P1-46 Fix] 改用原生 UCLASS() UCGAS_ShowcaseArmorShredEffect CDO + SetByCaller，彻底消除 Transient 固定名覆写与不可复制缺陷
			if (InitialArmor >= 0.0f)
			{
				ASC->SetNumericAttributeBase(UCGAS_CombatSet::GetArmorAttribute(), InitialArmor);
			}
			else
			{
				ASC->SetNumericAttributeBase(UCGAS_CombatSet::GetArmorAttribute(), 0.0f);
				FGameplayEffectSpecHandle ShredSpec = ASC->MakeOutgoingSpec(
					UCGAS_ShowcaseArmorShredEffect::StaticClass(), 1.0f, ASC->MakeEffectContext());
				if (ShredSpec.IsValid())
				{
					ShredSpec.Data->SetSetByCallerMagnitude(CGAS_Tags::Attribute::Combat::Armor, InitialArmor);
					ASC->ApplyGameplayEffectSpecToSelf(*ShredSpec.Data.Get());
				}
			}
			break;
		}
	case ECGAS_DummyPreset::Full_VitalOnly:
		{
			if (!ASC->GetSet<UCGAS_VitalSet>()) ASC->AddSpawnedAttribute(NewObject<UCGAS_VitalSet>(AttributeOuter));
			ASC->SetNumericAttributeBase(UCGAS_VitalSet::GetMaxHealthAttribute(), InitialMaxHealth);
			ASC->SetNumericAttributeBase(UCGAS_VitalSet::GetHealthAttribute(), InitialHealth);
			break;
		}
	case ECGAS_DummyPreset::Full_CoexistenceLegacy:
		{
			if (!ASC->GetSet<UCGAS_VitalSet>()) ASC->AddSpawnedAttribute(NewObject<UCGAS_VitalSet>(AttributeOuter));
			if (!ASC->GetSet<UCGAS_MetaSet>()) ASC->AddSpawnedAttribute(NewObject<UCGAS_MetaSet>(AttributeOuter));
			if (!ASC->GetSet<UCGAS_AttributeSet>()) ASC->AddSpawnedAttribute(NewObject<UCGAS_AttributeSet>(AttributeOuter));
			ASC->SetNumericAttributeBase(UCGAS_VitalSet::GetMaxHealthAttribute(), InitialMaxHealth);
			ASC->SetNumericAttributeBase(UCGAS_VitalSet::GetHealthAttribute(), InitialHealth);
			ASC->SetNumericAttributeBase(UCGAS_AttributeSet::GetMaxHealthAttribute(), InitialMaxHealth);
			ASC->SetNumericAttributeBase(UCGAS_AttributeSet::GetHealthAttribute(), InitialHealth);
			break;
		}
	case ECGAS_DummyPreset::Sim_StandardCitizen:
		{
			if (ShowcaseNPCComp)
			{
				if (HasZoneTag(FName(TEXT("Dummy6B_Source"))))
				{
					ShowcaseNPCComp->SetStat(ESGAS_Stat::Hunger, 35);
					ShowcaseNPCComp->SetStat(ESGAS_Stat::Energy, 25);
					ShowcaseNPCComp->SetStat(ESGAS_Stat::Mood, 40);
					ShowcaseNPCComp->SetStat(ESGAS_Stat::Health, 80);
				}
				else if (HasZoneTag(FName(TEXT("Dummy7A_Left"))) || HasZoneTag(FName(TEXT("Dummy7A_Right"))) ||
					HasZoneTag(FName(TEXT("Dummy7B_Near"))) || HasZoneTag(FName(TEXT("Dummy7B_Mid"))) || HasZoneTag(FName(TEXT("Dummy7B_Far"))))
				{
					ShowcaseNPCComp->SetStat(ESGAS_Stat::Hunger, 180);
					ShowcaseNPCComp->SetStat(ESGAS_Stat::Energy, 80);
					ShowcaseNPCComp->SetStat(ESGAS_Stat::Mood, 70);
					ShowcaseNPCComp->SetStat(ESGAS_Stat::Health, 100);
				}
				else
				{
					ShowcaseNPCComp->SetStat(ESGAS_Stat::Hunger, 100);
					ShowcaseNPCComp->SetStat(ESGAS_Stat::Energy, 80);
					ShowcaseNPCComp->SetStat(ESGAS_Stat::Mood, 70);
					ShowcaseNPCComp->SetStat(ESGAS_Stat::Health, 100);
				}
			}
			break;
		}
	case ECGAS_DummyPreset::Sim_PromotableGuard:
		{
			if (ShowcaseNPCComp)
			{
				ShowcaseNPCComp->SetPromotedToFullGAS(false);
				ShowcaseNPCComp->SetStat(ESGAS_Stat::Health, 80);
				ShowcaseNPCComp->SetStat(ESGAS_Stat::Hunger, 90);
				ShowcaseNPCComp->SetStat(ESGAS_Stat::Energy, 80);
				ShowcaseNPCComp->SetStat(ESGAS_Stat::Mood, 85);
			}
			break;
		}
	case ECGAS_DummyPreset::Sim_CustomSlots13To31:
		{
			if (ShowcaseNPCComp)
			{
				ShowcaseNPCComp->SetStat(ESGAS_Stat::Hunger, 100);
				FSGAS_StatId CustomSlot13(CGAS_Tags::Sim::Stat::CustomWarmth);
				ShowcaseNPCComp->SetStatById(CustomSlot13, 75);
			}
			break;
		}
	case ECGAS_DummyPreset::Sim_NoHealthConfigured:
		{
			if (ShowcaseNPCComp)
			{
				ShowcaseNPCComp->SetPromotedToFullGAS(false);
				ShowcaseNPCComp->SetStat(ESGAS_Stat::Health, 0);
				ShowcaseNPCComp->SetStat(ESGAS_Stat::Hunger, 50);
			}
			break;
		}
	default:
		break;
	}

	// [P1-46 Fix] Zone 6 1号存档测试员改用原生可复制 UCGAS_ShowcaseTempHealthBuffEffect CDO + SetByCaller
	if (HasZoneTag(FName(TEXT("Dummy6A"))))
	{
		FGameplayEffectSpecHandle BuffSpec = ASC->MakeOutgoingSpec(
			UCGAS_ShowcaseTempHealthBuffEffect::StaticClass(), 1.0f, ASC->MakeEffectContext());
		if (BuffSpec.IsValid())
		{
			BuffSpec.Data->SetSetByCallerMagnitude(CGAS_Tags::Attribute::Vital::Health, 50.0f);
			ASC->ApplyGameplayEffectSpecToSelf(*BuffSpec.Data.Get());
		}
	}

	RefreshVisualMaterials();
}

void ACGAS_ShowcaseDummy::ResetDummyState()
{
	if (!HasAuthority()) return;

	OutOfHealthBroadcastCount = 0;
	HealthChangedBroadcastCount = 0;
	SimTagFlipCount = 0;
	LastDamageUnmitigated = 0.0f;
	LastDamageMitigated = 0.0f;
	LastShieldAbsorbedInContext = 0.0f;

	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponent())
	{
		if (UCGAS_AbilitySystemComponent* CGAS_ASC = Cast<UCGAS_AbilitySystemComponent>(ASC))
		{
			CGAS_ASC->SetReplicatedLooseTagCount(CGAS_Tags::State::Dead, 0);
		}
		else
		{
			ASC->SetLooseGameplayTagCount(CGAS_Tags::State::Dead, 0, EGameplayTagReplicationState::TagOnly);
		}
		if (UCGAS_VitalSet* Vital = const_cast<UCGAS_VitalSet*>(ASC->GetSet<UCGAS_VitalSet>())) Vital->ResetOutOfHealthState();
		if (UCGAS_AttributeSet* Legacy = const_cast<UCGAS_AttributeSet*>(ASC->GetSet<UCGAS_AttributeSet>())) Legacy->ResetOutOfHealthState();
	}

	ApplyPresetConfig();
	UpdateTelemetryDisplay();
}

FString ACGAS_ShowcaseDummy::BuildTelemetryString() const
{
	auto MakeBar = [](float Cur, float Max, int32 BarLen = 8) -> FString
	{
		if (Max <= 0.f) return TEXT("[░░░░░░░░]");
		const float Pct = FMath::Clamp(Cur / Max, 0.f, 1.f);
		const int32 Filled = FMath::RoundToInt(Pct * BarLen);
		FString Bar = TEXT("[");
		for (int32 i = 0; i < BarLen; ++i) Bar += (i < Filled) ? TEXT("█") : TEXT("░");
		Bar += TEXT("]");
		return Bar;
	};

	// 第 1 行：名字；第 2 行：一句话定位（极简不刷屏）
	FString OutStr = FString::Printf(TEXT("【%s】\n"), *DummyDisplayName.ToString());
	if (!RoleDescription.IsEmpty())
	{
		OutStr += FString::Printf(TEXT("%s\n"), *RoleDescription.ToString());
	}

	UAbilitySystemComponent* ASC = const_cast<ACGAS_ShowcaseDummy*>(this)->GetAbilitySystemComponent();
	const bool bIsSimPreset = (DummyPreset == ECGAS_DummyPreset::Sim_StandardCitizen ||
		DummyPreset == ECGAS_DummyPreset::Sim_PromotableGuard ||
		DummyPreset == ECGAS_DummyPreset::Sim_CustomSlots13To31 ||
		DummyPreset == ECGAS_DummyPreset::Sim_NoHealthConfigured);
	const bool bIsPromoted = (ShowcaseNPCComp && ShowcaseNPCComp->IsPromotedToFullGAS());

	// 针对 Zone 7 专门展示：平滑外推 vs 离散整数、视距与 LOD0/LOD1/LOD2 状态！
	if (HasZoneTag(FName(TEXT("Dummy7A_Left"))))
	{
		const uint8 RawH = ShowcaseNPCComp ? ShowcaseNPCComp->GetStat(ESGAS_Stat::Hunger) : 100;
		OutStr += FString::Printf(TEXT("离散整数同步 %s %d / 200 (每秒跳1次)"), *MakeBar(RawH, 200.f), RawH);
		return OutStr;
	}
	if (HasZoneTag(FName(TEXT("Dummy7A_Right"))))
	{
		float SmoothVal = 100.f;
		if (ShowcaseNPCComp) ShowcaseNPCComp->GetAttributeValue(CGAS_Tags::Sim::Stat::Hunger, SmoothVal);
		const uint8 RawH = ShowcaseNPCComp ? ShowcaseNPCComp->GetStat(ESGAS_Stat::Hunger) : 100;
		OutStr += FString::Printf(TEXT("60FPS平滑外推 %s %.2f / 200 (底值:%d)"), *MakeBar(SmoothVal, 200.f), SmoothVal, RawH);
		return OutStr;
	}
	if (HasZoneTag(FName(TEXT("Dummy7B_Near"))) || HasZoneTag(FName(TEXT("Dummy7B_Mid"))) || HasZoneTag(FName(TEXT("Dummy7B_Far"))))
	{
		float DistMeters = 0.f;
		if (const UWorld* W = GetWorld())
		{
			if (const APlayerController* PC = W->GetFirstPlayerController())
			{
				if (const APawn* P = PC->GetPawn()) DistMeters = FVector::Dist(P->GetActorLocation(), GetActorLocation()) / 100.f;
			}
		}
		// [P1-44 Fix] 客户端读取已复制的 CurrentLOD，避免永远显示本地未复制的 LOD0
		const ESGAS_SimLOD CurLOD = HasAuthority() ? (ShowcaseNPCComp ? ShowcaseNPCComp->GetSimLOD() : CurrentLOD) : CurrentLOD;
		const FString LodLabel = (CurLOD == ESGAS_SimLOD::LOD0_Near) ? TEXT("🟢[LOD0 近景全速 1Hz]") :
			((CurLOD == ESGAS_SimLOD::LOD1_Mid) ? TEXT("🟡[LOD1 中景降频 1/3Hz]") : TEXT("💤[LOD2 远景0Hz休眠+最小堆闹钟]"));
		const uint8 RawH = ShowcaseNPCComp ? ShowcaseNPCComp->GetStat(ESGAS_Stat::Hunger) : 100;
		OutStr += FString::Printf(TEXT("距玩家: %.1f米 -> %s\n饱食度: %d / 200"), DistMeters, *LodLabel, RawH);
		return OutStr;
	}

	// 针对 Zone 6 的 1号假人：清晰展示 BaseValue vs 临时 Buff
	if (HasZoneTag(FName(TEXT("Dummy6A"))) && ASC && ASC->GetSet<UCGAS_VitalSet>())
	{
		const float CurH = ASC->GetNumericAttribute(UCGAS_VitalSet::GetHealthAttribute());
		const float BaseH = ASC->GetNumericAttributeBase(UCGAS_VitalSet::GetHealthAttribute());
		const float MaxH = ASC->GetNumericAttribute(UCGAS_VitalSet::GetMaxHealthAttribute());
		const float BuffDelta = CurH - BaseH;
		OutStr += FString::Printf(TEXT("当前生命 %s %.0f / %.0f\n(基础值 Base=%.0f | 临时Buff=%+.0f)"),
			*MakeBar(CurH, MaxH), CurH, MaxH, BaseH, BuffDelta);
		return OutStr;
	}

	// 针对 Zone 1 的 3号移速假人：只展示移速同步
	if (HasZoneTag(FName(TEXT("Dummy1C"))) && ASC)
	{
		if (const UCGAS_MovementSet* Move = ASC->GetSet<UCGAS_MovementSet>())
		{
			OutStr += FString::Printf(TEXT("GAS移速属性: %.0f  <->  CMC移动组件速度: %.0f"),
				Move->GetMoveSpeed(), GetCharacterMovement() ? GetCharacterMovement()->MaxWalkSpeed : 0.f);
			return OutStr;
		}
	}

	// FullGAS 战斗体显示
	if (ASC && (!bIsSimPreset || bIsPromoted))
	{
		if (bIsPromoted)
		{
			OutStr += TEXT("⚡当前模式: [已晋升为 FullGAS 战斗态 (66Hz)]\n");
		}

		if (const UCGAS_VitalSet* Vital = ASC->GetSet<UCGAS_VitalSet>())
		{
			const float CurHp = Vital->GetHealth();
			const float MaxHp = Vital->GetMaxHealth();
			const float CurSh = Vital->GetShield();
			const float MaxSh = Vital->GetMaxShield();

			if (CurSh > 0.f || HasZoneTag(FName(TEXT("Dummy2A"))))
			{
				OutStr += FString::Printf(TEXT("生命 %s %.0f/%.0f | 护盾 %s %.0f/%.0f\n"),
					*MakeBar(CurHp, MaxHp, 6), CurHp, MaxHp, *MakeBar(CurSh, MaxSh, 6), CurSh, MaxSh);
			}
			else
			{
				OutStr += FString::Printf(TEXT("生命 %s %.0f / %.0f\n"), *MakeBar(CurHp, MaxHp, 8), CurHp, MaxHp);
			}
		}

		// 新旧属性集并存测试员专门显示对比
		if (const UCGAS_AttributeSet* Legacy = ASC->GetSet<UCGAS_AttributeSet>())
		{
			OutStr += FString::Printf(TEXT("旧版Legacy生命: %.0f/%.0f (受击不双扣)"), Legacy->GetHealth(), Legacy->GetMaxHealth());
			return OutStr;
		}

		// Zone 2 护甲与状态标签显示
		if (HasZoneTag(FName(TEXT("Dummy2B_1"))) || HasZoneTag(FName(TEXT("Dummy2B_2"))) || HasZoneTag(FName(TEXT("Dummy2B_3"))))
		{
			if (const UCGAS_CombatSet* Combat = ASC->GetSet<UCGAS_CombatSet>())
			{
				const float ArmorVal = Combat->GetArmor();
				const float Mult = 100.f / FMath::Max(100.f + ArmorVal, 10.f);
				OutStr += FString::Printf(TEXT("当前护甲: %.0f (受伤倍率: %.1fx / %.0f%%)"), ArmorVal, Mult, Mult * 100.f);
				if (ASC->HasMatchingGameplayTag(CGAS_Tags::State::Dead)) OutStr += TEXT(" 💀[已死亡 State.Dead]");
				return OutStr;
			}
		}

		const bool bDead = ASC->HasMatchingGameplayTag(CGAS_Tags::State::Dead);
		const bool bInvincible = ASC->HasMatchingGameplayTag(CGAS_Tags::State::Invincible);
		if (bDead || bInvincible || HasZoneTag(FName(TEXT("Dummy2B_4"))) || HasZoneTag(FName(TEXT("Dummy2D_2"))))
		{
			OutStr += FString::Printf(TEXT("状态: %s %s"),
				bDead ? TEXT("💀[已死亡 State.Dead]") : TEXT("🟢[存活]"),
				bInvincible ? TEXT("🛡️[无敌 State.Invincible]") : TEXT(""));
		}
	}
	// SimGAS 轻量村民显示
	else if (ShowcaseNPCComp)
	{
		if (HasZoneTag(FName(TEXT("Dummy5A"))))
		{
			const uint8 CurH = ShowcaseNPCComp->GetStat(ESGAS_Stat::Health);
			const uint8 MaxH = ShowcaseNPCComp->ResolveMaxValue(ESGAS_Stat::Health);
			OutStr += FString::Printf(TEXT("当前模式: [SimGAS 轻量态 2Hz] | 生命: %d / %d (%.0f%%)"),
				CurH, MaxH, MaxH > 0 ? (float(CurH) / float(MaxH) * 100.f) : 0.f);
			return OutStr;
		}
		if (HasZoneTag(FName(TEXT("Dummy5C"))))
		{
			OutStr += TEXT("当前模式: [SimGAS 无血量平民 (生命=0, 饱食=50)]");
			return OutStr;
		}
		if (HasZoneTag(FName(TEXT("Dummy4A"))))
		{
			const FSGAS_StatId WarmthId(CGAS_Tags::Sim::Stat::CustomWarmth);
			OutStr += FString::Printf(TEXT("温暖度(Slot13): %d / 100  |  饱食度: %d / 200"),
				ShowcaseNPCComp->GetStatById(WarmthId), ShowcaseNPCComp->GetStat(ESGAS_Stat::Hunger));
			return OutStr;
		}

		const bool bHungry = ShowcaseNPCComp->HasTag(CGAS_Tags::Sim::State::Hungry);
		const bool bBrave = ShowcaseNPCComp->HasTag(CGAS_Tags::Sim::Trait::Brave);
		OutStr += FString::Printf(TEXT("饱食: %d | 精力: %d | 心情: %d\n状态: %s %s (掩码:0x%02llX)"),
			ShowcaseNPCComp->GetStat(ESGAS_Stat::Hunger),
			ShowcaseNPCComp->GetStat(ESGAS_Stat::Energy),
			ShowcaseNPCComp->GetStat(ESGAS_Stat::Mood),
			bHungry ? TEXT("🍖[饥饿中 Hungry]") : TEXT("😊[饱腹正常]"),
			bBrave ? TEXT("⚔️[勇敢 Brave]") : TEXT(""),
			ShowcaseNPCComp->GetTagMask().Bits);
	}

	return OutStr;
}

void ACGAS_ShowcaseDummy::UpdateTelemetryDisplay()
{
	if (!OverheadTelemetryText) return;
	if (!HasAuthority() && ShowcaseNPCComp && !ShowcaseNPCComp->StatRegistry)
	{
		BindDeterministicRegistries();
	}
	OverheadTelemetryText->SetText(FText::FromString(BuildTelemetryString()));
}

void ACGAS_ShowcaseDummy::HandleSimTagChanged(FGameplayTag Tag, bool bAdded)
{
	SimTagFlipCount++;
}
