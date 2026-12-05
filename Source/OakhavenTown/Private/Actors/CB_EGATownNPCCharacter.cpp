// Copyright @Cooker Dev

#include "Actors/CB_EGATownNPCCharacter.h"

#include "Actors/CB_EGATownWorldActors.h"
#include "AI/EGA_NPCAIController.h"
#include "Animation/AnimInstance.h"
#include "Animation/EGA_NPCAnimInstance.h"
#include "Animation/Skeleton.h"
#include "Components/CapsuleComponent.h"
#include "Components/CCB_CombatComponent.h"
#include "Components/CCB_HitReactionComponent.h"
#include "Components/CB_EGADialogueInteractableComponent.h"
#include "Components/CGAS_AbilitySystemComponent.h"
#include "Components/EGA_AgentComponent.h"
#include "Components/EGA_SensoryTranscriberComponent.h"
#include "Components/EGA_SmartObjectAffordanceComponent.h"
#include "Components/GWM_MapPOIComponent.h"
#include "Components/NI_HeldItemVisualComponent.h"
#include "Components/NI_InventoryBaseComponent.h"
#include "Components/SDQ_DialogueComponent.h"
#include "Components/SDQ_PassiveDialogueComponent.h"
#include "Components/SGAS_NPCComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SphereComponent.h"
#include "Components/Submodules/CGAS_CombatSet.h"
#include "Components/Submodules/CGAS_MetaSet.h"
#include "Components/Submodules/CGAS_ResourceSet.h"
#include "Components/Submodules/CGAS_VitalSet.h"
#include "Components/UDSC_TimeWeatherComponent.h"
#include "Components/WidgetComponent.h"
#include "CoreCombat/CB_CombatBridgeComponent.h"
#include "Data/CCB_WeaponDefinition.h"
#include "Data/EGA_CharacterCardDataAsset.h"
#include "Data/EGA_LorebookDataAsset.h"
#include "Data/NI_InventoryItem.h"
#include "Data/OC_CodexEntryData.h"
#include "EmbodiedGameAgent/CB_EGAAnimGenMotionAdapter.h"
#include "EmbodiedGameAgent/CB_EGACombatEscalationComponent.h"
#include "EmbodiedGameAgent/CB_EGATTSAudioComponent.h"
#include "EmbodiedGameAgent/CB_EmbodiedAgentAdapters.h"
#include "Engine/GameInstance.h"
#include "Engine/OverlapResult.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GeneralWorldMap/CB_GWMTrackableNPCComponent.h"
#include "Interaction/CB_InteractionMotionComponent.h"
#include "Navigation/PathFollowingComponent.h"
#include "Net/UnrealNetwork.h"
#include "Perception/AIPerceptionStimuliSourceComponent.h"
#include "Perception/AISense_Hearing.h"
#include "Perception/AISense_Sight.h"
#include "Ports/CB_PlayerBridgeInterface.h"
#include "Ports/EGA_CorePorts.h"
#include "Solvers/NI_InventoryStatics.h"
#include "StateTree.h"
#include "Styling/CoreStyle.h"
#include "Subsystems/CB_EGATownDirectorWorldSubsystem.h"
#include "Types/CGAS_Tags.h"
#include "Subsystems/EGA_HarnessWorldSubsystem.h"
#include "Subsystems/EGA_LiveTelemetryWorldSubsystem.h"
#include "Subsystems/EGA_MCPBridgeSubsystem.h"
#include "Subsystems/EGA_MemorySubsystem.h"
#include "Subsystems/OC_CodexSubsystem.h"
#include "Subsystems/SGAS_SimulationSubsystem.h"
#include "Subsystems/UDSC_ControlSubsystem.h"
#include "TimerManager.h"
#include "Types/C_OakhavenTags.h"
#include "Types/CCB_CollisionChannels.h"
#include "Types/CCB_Tags.h"
#include "Types/EGA_Tags.h"
#include "Types/GWM_Tags.h"
#include "Types/SGAS_StatTypes.h"
#include "UObject/ConstructorHelpers.h"
#include "UObject/UnrealType.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	FText FormatTownNPCEmotionTag(EEGA_FaceEmotion Emotion)
	{
		switch (Emotion)
		{
		case EEGA_FaceEmotion::Joy: return NSLOCTEXT("OakhavenTown", "OverheadEmotion_Joy", "愉悦");
		case EEGA_FaceEmotion::Anger: return NSLOCTEXT("OakhavenTown", "OverheadEmotion_Anger", "怒意");
		case EEGA_FaceEmotion::Sadness: return NSLOCTEXT("OakhavenTown", "OverheadEmotion_Sadness", "低落");
		case EEGA_FaceEmotion::Fear: return NSLOCTEXT("OakhavenTown", "OverheadEmotion_Fear", "惊慌");
		case EEGA_FaceEmotion::Disgust: return NSLOCTEXT("OakhavenTown", "OverheadEmotion_Disgust", "嫌弃");
		case EEGA_FaceEmotion::Surprise: return NSLOCTEXT("OakhavenTown", "OverheadEmotion_Surprise", "诧异");
		case EEGA_FaceEmotion::Contempt: return NSLOCTEXT("OakhavenTown", "OverheadEmotion_Contempt", "不屑");
		case EEGA_FaceEmotion::Suspicion: return NSLOCTEXT("OakhavenTown", "OverheadEmotion_Suspicion", "警觉");
		case EEGA_FaceEmotion::Guilt: return NSLOCTEXT("OakhavenTown", "OverheadEmotion_Guilt", "心虚");
		case EEGA_FaceEmotion::Respect: return NSLOCTEXT("OakhavenTown", "OverheadEmotion_Respect", "敬重");
		case EEGA_FaceEmotion::Amusement: return NSLOCTEXT("OakhavenTown", "OverheadEmotion_Amusement", "笑意");
		default: return NSLOCTEXT("OakhavenTown", "OverheadEmotion_Neutral", "平静");
		}
	}

	FText FormatTownNPCActivityTag(const UEGA_AgentComponent* AgentComp, bool bCanFightLethally)
	{
		if (!IsValid(AgentComp)) return NSLOCTEXT("OakhavenTown", "OverheadActivity_Calm", "平静");

		switch (AgentComp->GetCombatEscalationLevel())
		{
		case EEGA_CombatEscalationLevel::L1_VerbalWarning:
			return NSLOCTEXT("OakhavenTown", "OverheadActivity_Warning", "警觉警告");
		case EEGA_CombatEscalationLevel::L2_UnarmedBrawl:
			return NSLOCTEXT("OakhavenTown", "OverheadActivity_Brawl", "徒手冲突");
		case EEGA_CombatEscalationLevel::L3_LethalArmed:
			return bCanFightLethally
				? NSLOCTEXT("OakhavenTown", "OverheadActivity_ArmedCombat", "拔武执法")
				: NSLOCTEXT("OakhavenTown", "OverheadActivity_FleeReport", "受惊报警");
		default:
			break;
		}

		const FEGA_ReplicatedMotionStyleState& MotionStyle = AgentComp->GetReplicatedMotionStyle();
		const FString ActiveSO = AgentComp->ReplicatedActiveSmartObjectId.IsNone()
			? MotionStyle.SmartObjectActionName.ToString()
			: AgentComp->ReplicatedActiveSmartObjectId.ToString();

		switch (MotionStyle.Posture)
		{
		case EEGA_NPCPosture::Sleeping: return NSLOCTEXT("OakhavenTown", "OverheadActivity_Sleeping", "入睡中");
		case EEGA_NPCPosture::Sitting:
			if (AgentComp->IsInActiveDialogue()) return NSLOCTEXT("OakhavenTown", "OverheadActivity_SeatedChat", "坐谈中");
			if (ActiveSO.Contains(TEXT("Table_Home"), ESearchCase::IgnoreCase) || ActiveSO.Contains(TEXT("Chair_Home"), ESearchCase::IgnoreCase))
			{
				return NSLOCTEXT("OakhavenTown", "OverheadActivity_HomeDining", "家中用餐");
			}
			if (ActiveSO.Contains(TEXT("Table_Tavern"), ESearchCase::IgnoreCase) || ActiveSO.Contains(TEXT("Chair_Tavern"), ESearchCase::IgnoreCase))
			{
				return NSLOCTEXT("OakhavenTown", "OverheadActivity_TavernDining", "酒馆小酌");
			}
			return NSLOCTEXT("OakhavenTown", "OverheadActivity_Sitting", "休憩中");
		case EEGA_NPCPosture::Working:
			if (ActiveSO.Contains(TEXT("Table_Home"), ESearchCase::IgnoreCase)) return NSLOCTEXT("OakhavenTown", "OverheadActivity_HomeDiningWork", "家中用餐");
			if (ActiveSO.Contains(TEXT("Table_Tavern"), ESearchCase::IgnoreCase)) return NSLOCTEXT("OakhavenTown", "OverheadActivity_TavernDiningWork", "酒馆用餐");
			if (ActiveSO.Contains(TEXT("Forge"), ESearchCase::IgnoreCase) || ActiveSO.Contains(TEXT("Workbench"), ESearchCase::IgnoreCase)) return NSLOCTEXT("OakhavenTown", "OverheadActivity_Forging", "打铁锻造");
			if (ActiveSO.Contains(TEXT("Stove"), ESearchCase::IgnoreCase) || ActiveSO.Contains(TEXT("Cook"), ESearchCase::IgnoreCase)) return NSLOCTEXT("OakhavenTown", "OverheadActivity_Cooking", "灶台备餐");
			if (ActiveSO.Contains(TEXT("Market"), ESearchCase::IgnoreCase) || ActiveSO.Contains(TEXT("Stall"), ESearchCase::IgnoreCase)) return NSLOCTEXT("OakhavenTown", "OverheadActivity_Vending", "摊位售货");
			if (ActiveSO.Contains(TEXT("Guard"), ESearchCase::IgnoreCase) || ActiveSO.Contains(TEXT("Watch"), ESearchCase::IgnoreCase)) return NSLOCTEXT("OakhavenTown", "OverheadActivity_GuardWatch", "站岗巡视");
			if (ActiveSO.Contains(TEXT("Loom"), ESearchCase::IgnoreCase)) return NSLOCTEXT("OakhavenTown", "OverheadActivity_Weaving", "居家织布");
			return NSLOCTEXT("OakhavenTown", "OverheadActivity_Working", "忙碌中");
		case EEGA_NPCPosture::Crouching: return NSLOCTEXT("OakhavenTown", "OverheadActivity_Crouching", "俯身查看");
		case EEGA_NPCPosture::Leaning: return NSLOCTEXT("OakhavenTown", "OverheadActivity_Leaning", "驻足歇息");
		case EEGA_NPCPosture::Standing:
		default:
			if (AgentComp->IsInActiveDialogue()) return NSLOCTEXT("OakhavenTown", "OverheadActivity_Chatting", "交谈中");
			return FormatTownNPCEmotionTag(AgentComp->GetReplicatedEmbodiment().FaceEmotion);
		}
	}

	void ConfigureHeldItemVisualPropertyDefaults(
		UNI_HeldItemVisualComponent* HeldVisual,
		FName DesiredHandSocket,
		bool bAutoSyncHotbar)
	{
		if (!IsValid(HeldVisual)) return;
		if (FNameProperty* SocketProp = FindFProperty<FNameProperty>(
			UNI_HeldItemVisualComponent::StaticClass(),
			TEXT("HandSocketName")))
		{
			SocketProp->SetPropertyValue_InContainer(HeldVisual, DesiredHandSocket);
		}
		if (FBoolProperty* AutoSyncProp = FindFProperty<FBoolProperty>(
			UNI_HeldItemVisualComponent::StaticClass(),
			TEXT("bAutoSyncHeldItemWithHotbar")))
		{
			AutoSyncProp->SetPropertyValue_InContainer(HeldVisual, bAutoSyncHotbar);
		}
	}

	FName ResolveBestHandSocketName(const USkeletalMeshComponent* MeshComp)
	{
		if (!IsValid(MeshComp)) return TEXT("hand_r");
		if (MeshComp->DoesSocketExist(TEXT("hand_rSocket"))) return TEXT("hand_rSocket");
		if (MeshComp->DoesSocketExist(TEXT("weapon_r"))) return TEXT("weapon_r");
		if (MeshComp->DoesSocketExist(TEXT("hand_r"))) return TEXT("hand_r");
		return TEXT("hand_r");
	}

	FGameplayTag ResolveHeldItemTagForActivity(
		FName ActivityOrItemId,
		const TMap<FName, FGameplayTag>& SymbolicAliases)
	{
		if (ActivityOrItemId.IsNone()) return FGameplayTag::EmptyTag;

		const FString Key = ActivityOrItemId.ToString().TrimStartAndEnd().ToLower();
		if (Key.IsEmpty() || Key == TEXT("clear") || Key == TEXT("none")) return FGameplayTag::EmptyTag;

		if (const FGameplayTag* DirectAlias = SymbolicAliases.Find(ActivityOrItemId))
		{
			if (DirectAlias->IsValid()) return *DirectAlias;
		}
		for (const TPair<FName, FGameplayTag>& Alias : SymbolicAliases)
		{
			if (Alias.Key.ToString().Equals(Key, ESearchCase::IgnoreCase) && Alias.Value.IsValid())
			{
				return Alias.Value;
			}
		}

		if (Key.Contains(TEXT("warhammer"))) return OakhavenTags::Item_Weapon_WarHammer.GetTag();
		if (Key.Contains(TEXT("sword")) || Key.Contains(TEXT("guard_weapon"))) return OakhavenTags::Item_Weapon_Longsword.GetTag();
		if (Key.Contains(TEXT("forge")) || Key.Contains(TEXT("anvil")) || Key.Contains(TEXT("workbench")) || Key.Contains(TEXT("hammer"))) return OakhavenTags::Item_Hammer.GetTag();
		if (Key.Contains(TEXT("cook")) || Key.Contains(TEXT("stove")) || Key.Contains(TEXT("ladle")) || Key.Contains(TEXT("pan"))) return OakhavenTags::Item_Weapon_FryingPan.GetTag();
		if (Key.Contains(TEXT("apple"))) return OakhavenTags::Item_Food_Apple.GetTag();
		if (Key.Contains(TEXT("drink")) || Key.Contains(TEXT("ale")) || Key.Contains(TEXT("mug")) || Key.Contains(TEXT("table_tavern"))) return OakhavenTags::Item_Drink_AleMug.GetTag();
		if (Key.Contains(TEXT("eat")) || Key.Contains(TEXT("bread")) || Key.Contains(TEXT("meal")) || Key.Contains(TEXT("dine")) || Key.Contains(TEXT("table_home"))) return OakhavenTags::Item_Food_Bread.GetTag();
		if (Key.Contains(TEXT("flour"))) return OakhavenTags::Item_Flour.GetTag();
		if (Key.Contains(TEXT("iron"))) return OakhavenTags::Item_IronIngot.GetTag();
		if (Key.Contains(TEXT("coal"))) return OakhavenTags::Item_Coal.GetTag();

		return FGameplayTag::EmptyTag;
	}
}

class SCB_EGANPCOverheadSlateWidget : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SCB_EGANPCOverheadSlateWidget) {}
		SLATE_ARGUMENT(FText, DisplayName)
		SLATE_ARGUMENT(FText, Subtitle)
		SLATE_ARGUMENT(FLinearColor, AccentColor)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs)
	{
		const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush(TEXT("GenericWhiteBox"));

		ChildSlot
		[
			SNew(SVerticalBox)

			// Optional Speech Bubble
			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Center)
			.Padding(0.0f, 0.0f, 0.0f, 4.0f)
			[
				SAssignNew(BubbleBorder, SBorder)
				.Visibility(EVisibility::Collapsed)
				.BorderImage(WhiteBrush)
				.BorderBackgroundColor(FLinearColor(0.04f, 0.06f, 0.10f, 0.88f))
				.Padding(FMargin(10.0f, 6.0f))
				[
					SNew(SBox)
					.MaxDesiredWidth(280.0f)
					[
						SAssignNew(BubbleTextBlock, STextBlock)
						.AutoWrapText(true)
						.Justification(ETextJustify::Center)
						.Font(FCoreStyle::GetDefaultFontStyle("Regular", 10))
						.ColorAndOpacity(FLinearColor(0.96f, 0.96f, 0.92f, 1.0f))
					]
				]
			]

			// Compact Nameplate Pill
			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Center)
			[
				SNew(SBorder)
				.BorderImage(WhiteBrush)
				.BorderBackgroundColor(FLinearColor(0.05f, 0.06f, 0.09f, 0.78f))
				.Padding(FMargin(10.0f, 4.0f))
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					.HAlign(HAlign_Center)
					[
						SAssignNew(NameTextBlock, STextBlock)
						.Text(InArgs._DisplayName)
						.Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
						.ColorAndOpacity(InArgs._AccentColor)
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.HAlign(HAlign_Center)
					[
						SAssignNew(SubStatusTextBlock, STextBlock)
						.Text(InArgs._Subtitle)
						.Font(FCoreStyle::GetDefaultFontStyle("Regular", 8))
						.ColorAndOpacity(FLinearColor(0.76f, 0.82f, 0.90f, 0.92f))
					]
				]
			]
		];
	}

	void UpdateNameplate(const FText& Name, const FText& Subtitle, const FLinearColor& AccentColor)
	{
		if (NameTextBlock.IsValid())
		{
			if (!NameTextBlock->GetText().EqualTo(Name)) NameTextBlock->SetText(Name);
			NameTextBlock->SetColorAndOpacity(AccentColor);
		}
		if (SubStatusTextBlock.IsValid() && !SubStatusTextBlock->GetText().EqualTo(Subtitle))
		{
			SubStatusTextBlock->SetText(Subtitle);
		}
	}

	void UpdateSpeechBubble(const FString& Text)
	{
		if (!BubbleBorder.IsValid() || !BubbleTextBlock.IsValid()) return;
		if (Text.IsEmpty())
		{
			BubbleBorder->SetVisibility(EVisibility::Collapsed);
			return;
		}
		BubbleTextBlock->SetText(FText::FromString(Text));
		BubbleBorder->SetVisibility(EVisibility::Visible);
	}

private:
	TSharedPtr<SBorder> BubbleBorder;
	TSharedPtr<STextBlock> BubbleTextBlock;
	TSharedPtr<STextBlock> NameTextBlock;
	TSharedPtr<STextBlock> SubStatusTextBlock;
};

ACB_EGATownNPCCharacter::ACB_EGATownNPCCharacter()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	SetReplicateMovement(true);

	AIControllerClass = AEGA_NPCAIController::StaticClass();
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;

	bUseControllerRotationYaw = false;
	bUseControllerRotationPitch = false;
	bUseControllerRotationRoll = false;

	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->bOrientRotationToMovement = false;
		MoveComp->bUseControllerDesiredRotation = true;
		if (FNavMovementProperties* NavProps = MoveComp->GetNavMovementProperties()) NavProps->bUseAccelerationForPaths = true;
		MoveComp->NavAgentProps.AgentRadius = 30.0f;
		MoveComp->NavAgentProps.AgentHeight = 176.0f;
		MoveComp->RotationRate = FRotator(0.0f, 360.0f, 0.0f);
		MoveComp->MaxWalkSpeed = 175.0f;
		MoveComp->MaxAcceleration = 600.0f;
		MoveComp->BrakingDecelerationWalking = 512.0f;
		MoveComp->MaxStepHeight = 45.0f;
		MoveComp->PerchRadiusThreshold = 12.0f;
	}

	if (UCapsuleComponent* Capsule = GetCapsuleComponent())
	{
		Capsule->InitCapsuleSize(30.0f, 88.0f);
		Capsule->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);
		Capsule->SetCollisionResponseToChannel(CCB_Collision::GetCombatTraceChannel(), ECR_Block);
	}

	if (USkeletalMeshComponent* MeshComp = GetMesh())
	{
		MeshComp->SetRelativeLocation(FVector(0.0f, 0.0f, -88.0f));
		MeshComp->SetRelativeRotation(FRotator(0.0f, -90.0f, 0.0f));
		MeshComp->SetCanEverAffectNavigation(false);
		MeshComp->SetCollisionResponseToChannel(CCB_Collision::GetCombatTraceChannel(), ECR_Block);
		MeshComp->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;

		static ConstructorHelpers::FObjectFinder<USkeletalMesh> DefaultUEFNMeshFinder(
			TEXT("/AnimGenExample/Characters/UEFN_Mannequin/Meshes/SKM_UEFN_Mannequin.SKM_UEFN_Mannequin"));
		if (DefaultUEFNMeshFinder.Succeeded())
		{
			MeshComp->SetSkeletalMeshAsset(DefaultUEFNMeshFinder.Object);
		}
		MeshComp->SetAnimInstanceClass(UCB_EGAAnimGenAnimInstance::StaticClass());
	}

	DefaultStateTreeAsset = TSoftObjectPtr<UStateTree>(FSoftObjectPath(TEXT("/EmbodiedGameAgent/AI/ST_EGA_NPCMaster.ST_EGA_NPCMaster")));

	AgentComponent = CreateDefaultSubobject<UEGA_AgentComponent>(TEXT("AgentComponent"));
	AgentComponent->SetDefaultStateTreeAsset(DefaultStateTreeAsset);

	SensoryTranscriberComponent = CreateDefaultSubobject<UEGA_SensoryTranscriberComponent>(TEXT("SensoryTranscriberComponent"));
	PerceptionStimuliSource = CreateDefaultSubobject<UAIPerceptionStimuliSourceComponent>(TEXT("PerceptionStimuliSource"));

	InteractionSphere = CreateDefaultSubobject<USphereComponent>(TEXT("InteractionSphere"));
	InteractionSphere->SetupAttachment(GetRootComponent());
	InteractionSphere->SetSphereRadius(140.0f);
	InteractionSphere->SetRelativeLocation(FVector(0.0f, 0.0f, 50.0f));
	InteractionSphere->SetCanEverAffectNavigation(false);
	InteractionSphere->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	InteractionSphere->SetCollisionResponseToAllChannels(ECR_Ignore);
	InteractionSphere->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);
	InteractionSphere->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);

	DialogueInteractable = CreateDefaultSubobject<UCB_EGADialogueInteractableComponent>(TEXT("DialogueInteractable"));
	DialogueInteractable->SetupAttachment(GetRootComponent());
	DialogueInteractable->SetRelativeLocation(FVector(0.0f, 0.0f, 110.0f));
	DialogueInteractable->SetInteractionPriority(10);

	MapPOIComponent = CreateDefaultSubobject<UGWM_MapPOIComponent>(TEXT("MapPOIComponent"));
	MapPOIComponent->POIType = GWM_Tags::Map::POI::Merchant;
	MapPOIComponent->bIsStatic = false;
	MapPOIComponent->bCanFastTravel = false;
	MapPOIComponent->bCanTrack = true;
	MapPOIComponent->bShowOnMiniMap = true;
	MapPOIComponent->bShowWhenUnrevealed = true;
	MapPOIComponent->TrackingUpdateRate = 0.25f;

	TrackableNPCComponent = CreateDefaultSubobject<UCB_GWMTrackableNPCComponent>(TEXT("TrackableNPCComponent"));
	NPCInventoryComponent = CreateDefaultSubobject<UNI_InventoryBaseComponent>(TEXT("NPCInventoryComponent"));

	HeldItemVisualComponent = CreateDefaultSubobject<UNI_HeldItemVisualComponent>(TEXT("HeldItemVisualComponent"));
	ConfigureHeldItemVisualPropertyDefaults(HeldItemVisualComponent, TEXT("hand_r"), false);

	InteractionMotionComponent = CreateDefaultSubobject<UCB_InteractionMotionComponent>(TEXT("InteractionMotionComponent"));

	AbilitySystemComponent = CreateDefaultSubobject<UCGAS_AbilitySystemComponent>(TEXT("AbilitySystemComponent"));
	AbilitySystemComponent->SetIsReplicated(true);
	AbilitySystemComponent->SetReplicationMode(EGameplayEffectReplicationMode::Minimal);

	VitalSet = CreateDefaultSubobject<UCGAS_VitalSet>(TEXT("VitalSet"));
	ResourceSet = CreateDefaultSubobject<UCGAS_ResourceSet>(TEXT("ResourceSet"));
	CombatSet = CreateDefaultSubobject<UCGAS_CombatSet>(TEXT("CombatSet"));
	MetaSet = CreateDefaultSubobject<UCGAS_MetaSet>(TEXT("MetaSet"));

	AbilitySystemComponent->AddSpawnedAttribute(VitalSet);
	AbilitySystemComponent->AddSpawnedAttribute(ResourceSet);
	AbilitySystemComponent->AddSpawnedAttribute(CombatSet);
	AbilitySystemComponent->AddSpawnedAttribute(MetaSet);

	SimGASComponent = CreateDefaultSubobject<USGAS_NPCComponent>(TEXT("SimGASComponent"));
	SimGASComponent->bAutoSimulate = true;

	CombatComponent = CreateDefaultSubobject<UCCB_CombatComponent>(TEXT("CombatComponent"));
	HitReactionComponent = CreateDefaultSubobject<UCCB_HitReactionComponent>(TEXT("HitReactionComponent"));
	CombatBridgeComponent = CreateDefaultSubobject<UCB_CombatBridgeComponent>(TEXT("CombatBridgeComponent"));
	CombatEscalationComponent = CreateDefaultSubobject<UCB_EGACombatEscalationComponent>(TEXT("CombatEscalationComponent"));

	SDQDialogueComponent = CreateDefaultSubobject<USDQ_DialogueComponent>(TEXT("SDQDialogueComponent"));
	SDQPassiveDialogueComponent = CreateDefaultSubobject<USDQ_PassiveDialogueComponent>(TEXT("SDQPassiveDialogueComponent"));

	OverheadWidgetComponent = CreateDefaultSubobject<UWidgetComponent>(TEXT("OverheadWidgetComponent"));
	OverheadWidgetComponent->SetupAttachment(GetRootComponent());
	OverheadWidgetComponent->SetRelativeLocation(FVector(0.0f, 0.0f, 118.0f));
	OverheadWidgetComponent->SetWidgetSpace(EWidgetSpace::Screen);
	OverheadWidgetComponent->SetDrawAtDesiredSize(true);
	OverheadWidgetComponent->SetPivot(FVector2D(0.5f, 1.0f));
	OverheadWidgetComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	OverheadWidgetComponent->SetCanEverAffectNavigation(false);

	AnimGenMotionAdapter = CreateDefaultSubobject<UCB_EGAAnimGenMotionAdapter>(TEXT("AnimGenMotionAdapter"));
	TTSAudioComponent = CreateDefaultSubobject<UCB_EGATTSAudioComponent>(TEXT("TTSAudioComponent"));
}

void ACB_EGATownNPCCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ACB_EGATownNPCCharacter, NPCId);
	DOREPLIFETIME(ACB_EGATownNPCCharacter, DisplayTitle);
	DOREPLIFETIME(ACB_EGATownNPCCharacter, RoleSubtitle);
	DOREPLIFETIME(ACB_EGATownNPCCharacter, NameplateAccentColor);
	DOREPLIFETIME(ACB_EGATownNPCCharacter, bFemalePresentation);
	DOREPLIFETIME(ACB_EGATownNPCCharacter, AnimGenStyleTagOverride);
	DOREPLIFETIME(ACB_EGATownNPCCharacter, bIsPermanentlyDeceased);
}

void ACB_EGATownNPCCharacter::EnsureAnimGenPresentationSetup()
{
	USkeletalMeshComponent* MeshComp = GetMesh();
	if (!IsValid(MeshComp)) return;

	// Infer female presentation from pre-serialized mesh or villager identity before any mesh upgrade.
	if (!bFemalePresentation)
	{
		const FString MeshName = IsValid(MeshComp->GetSkeletalMeshAsset()) ? MeshComp->GetSkeletalMeshAsset()->GetName() : FString();
		const FString IdText = NPCId.ToString();
		const FString TitleText = DisplayTitle.ToString();
		if (MeshName.Contains(TEXT("Quinn"), ESearchCase::IgnoreCase) ||
			MeshName.Contains(TEXT("Elara"), ESearchCase::IgnoreCase) ||
			MeshName.Contains(TEXT("Female"), ESearchCase::IgnoreCase) ||
			IdText.Contains(TEXT("Nora"), ESearchCase::IgnoreCase) ||
			IdText.Contains(TEXT("Mara"), ESearchCase::IgnoreCase) ||
			IdText.Contains(TEXT("Female"), ESearchCase::IgnoreCase) ||
			TitleText.Contains(TEXT("诺拉")) ||
			TitleText.Contains(TEXT("玛拉")))
		{
			bFemalePresentation = true;
		}
	}

	if (bUseAnimGenPresentation)
	{
		const UClass* CurrentAnimClass = MeshComp->GetAnimClass();
		const bool bHasCustomBlueprintAnim = (CurrentAnimClass != nullptr)
			&& (CurrentAnimClass != UEGA_NPCAnimInstance::StaticClass())
			&& (CurrentAnimClass != UCB_EGAAnimGenAnimInstance::StaticClass());

		// Upgrade bare C++ UEGA_NPCAnimInstance (no AnimGraph) or missing mesh/AnimClass to mature AnimGenExample UEFN setup,
		// while leaving bespoke Blueprint NPC subclasses (e.g. Polyart BP_CB_EGATownNPC_Male/Female) intact.
		if (!bHasCustomBlueprintAnim || !IsValid(MeshComp->GetSkeletalMeshAsset()))
		{
			const USkeletalMesh* ExistingMesh = MeshComp->GetSkeletalMeshAsset();
			const USkeleton* ExistingSkeleton = IsValid(ExistingMesh) ? ExistingMesh->GetSkeleton() : nullptr;
			const bool bIsUEFNSkeleton = IsValid(ExistingSkeleton)
				&& ExistingSkeleton->GetName().Contains(TEXT("UEFN_Mannequin"), ESearchCase::IgnoreCase);

			if (!bIsUEFNSkeleton)
			{
				if (USkeletalMesh* UEFNMesh = LoadObject<USkeletalMesh>(nullptr, UCB_EGAAnimGenAnimInstance::GetDefaultUEFNMannequinMeshPath()))
				{
					MeshComp->SetSkeletalMeshAsset(UEFNMesh);
				}
			}

			MeshComp->SetRelativeLocation(FVector(0.0f, 0.0f, -88.0f));
			MeshComp->SetRelativeRotation(FRotator(0.0f, -90.0f, 0.0f));
			MeshComp->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
			MeshComp->SetAnimationMode(EAnimationMode::AnimationBlueprint);
			if (MeshComp->GetAnimClass() != UCB_EGAAnimGenAnimInstance::StaticClass())
			{
				MeshComp->SetAnimInstanceClass(UCB_EGAAnimGenAnimInstance::StaticClass());
			}
			if (GetWorld() && GetWorld()->IsGameWorld() && !Cast<UCB_EGAAnimGenAnimInstance>(MeshComp->GetAnimInstance()))
			{
				MeshComp->InitAnim(true);
			}
		}
	}

	if (IsValid(AnimGenMotionAdapter))
	{
		AnimGenMotionAdapter->SetFemalePresentation(bFemalePresentation);
		if (!AnimGenStyleTagOverride.IsNone())
		{
			AnimGenMotionAdapter->SetStyleTagOverride(AnimGenStyleTagOverride);
		}
	}
}

void ACB_EGATownNPCCharacter::BeginPlay()
{
	// Ensure AnimGen UEFN mesh & AnimInstance are bound before Super::BeginPlay() initializes animation components.
	EnsureAnimGenPresentationSetup();

	// Re-assert CoreCombatTrace blocking at runtime so pre-baked map instances also receive melee/ballistic traces.
	if (UCapsuleComponent* Capsule = GetCapsuleComponent())
	{
		Capsule->SetCollisionResponseToChannel(CCB_Collision::GetCombatTraceChannel(), ECR_Block);
	}
	if (USkeletalMeshComponent* MeshComp = GetMesh())
	{
		MeshComp->SetCollisionResponseToChannel(CCB_Collision::GetCombatTraceChannel(), ECR_Block);
	}

	if (IsValid(HeldItemVisualComponent))
	{
		const FName BestHandSocket = ResolveBestHandSocketName(GetMesh());
		ConfigureHeldItemVisualPropertyDefaults(HeldItemVisualComponent, BestHandSocket, false);
	}

	// 在 Super::BeginPlay() 触发组件 BeginPlay 注册 POI / 动态追踪之前完成元数据赋值
	if (IsValid(MapPOIComponent))
	{
		if (!MapPOIComponent->POIType.IsValid()) MapPOIComponent->POIType = GWM_Tags::Map::POI::Merchant;
		MapPOIComponent->LocationName = GetEffectiveDisplayTitle();
	}

	if (IsValid(TrackableNPCComponent) && NarrativeNPCTag.IsValid())
	{
		TrackableNPCComponent->TrackableTargetTag = NarrativeNPCTag;
	}

	if (IsValid(SDQDialogueComponent) && NarrativeNPCTag.IsValid() && !SDQDialogueComponent->NPCTag.IsValid())
	{
		SDQDialogueComponent->NPCTag = NarrativeNPCTag;
	}

	if (IsValid(CombatBridgeComponent) && NarrativeNPCTag.IsValid() && !CombatBridgeComponent->VictimIdentityTag.IsValid())
	{
		CombatBridgeComponent->VictimIdentityTag = NarrativeNPCTag;
	}

	if (IsValid(AbilitySystemComponent))
	{
		if (IsValid(VitalSet)) AbilitySystemComponent->AddSpawnedAttribute(VitalSet);
		if (IsValid(ResourceSet)) AbilitySystemComponent->AddSpawnedAttribute(ResourceSet);
		if (IsValid(CombatSet)) AbilitySystemComponent->AddSpawnedAttribute(CombatSet);
		if (IsValid(MetaSet)) AbilitySystemComponent->AddSpawnedAttribute(MetaSet);
	}

	Super::BeginPlay();

	if (IsValid(AbilitySystemComponent))
	{
		AbilitySystemComponent->InitAbilityActorInfo(this, this);
	}

	if (IsValid(PerceptionStimuliSource))
	{
		PerceptionStimuliSource->RegisterForSense(UAISense_Sight::StaticClass());
		PerceptionStimuliSource->RegisterForSense(UAISense_Hearing::StaticClass());
		PerceptionStimuliSource->RegisterWithPerceptionSystem();
	}

	if (IsValid(AgentComponent))
	{
		if (!NPCId.IsNone()) AgentComponent->NPCId = NPCId;
		if (IsValid(CharacterCard)) AgentComponent->CharacterCard = CharacterCard;
		ApplyMicroTownV3CharacterCardData();
		if (IsValid(Lorebook)) AgentComponent->Lorebook = Lorebook;
		if (InnateSkills.Num() > 0) AgentComponent->InnateSkills = InnateSkills;
		if (DynamicSkillCandidates.Num() > 0) AgentComponent->DynamicSkillCandidates = DynamicSkillCandidates;
		if (InitialLocationTag.IsValid()) AgentComponent->CurrentLocationTag = InitialLocationTag;
		if (!InitialKnowledgeTags.IsEmpty()) AgentComponent->AuthorizedKnowledgeTags.AppendTags(InitialKnowledgeTags);
		if (!DefaultStateTreeAsset.IsNull()) AgentComponent->SetDefaultStateTreeAsset(DefaultStateTreeAsset);

		SpeechDelegateHandle = AgentComponent->OnSpeechSentenceReceived.AddUObject(
			this, &ACB_EGATownNPCCharacter::HandleSpeechSentenceReceived);
		EmbodimentDelegateHandle = AgentComponent->OnEmbodimentUpdated.AddUObject(
			this, &ACB_EGATownNPCCharacter::HandleEmbodimentUpdated);
		MotionStyleDelegateHandle = AgentComponent->OnMotionStyleUpdated.AddUObject(
			this, &ACB_EGATownNPCCharacter::HandleMotionStyleUpdated);
		PostureDelegateHandle = AgentComponent->OnPostureUpdated.AddUObject(
			this, &ACB_EGATownNPCCharacter::HandlePostureUpdated);
		DialogueInterruptedDelegateHandle = AgentComponent->OnDialogueInterrupted.AddUObject(
			this, &ACB_EGATownNPCCharacter::HandleDialogueInterrupted);
	}

	if (IsValid(CombatEscalationComponent))
	{
		EscalationChangedDelegateHandle = CombatEscalationComponent->OnCombatEscalationChanged.AddUObject(
			this, &ACB_EGATownNPCCharacter::HandleCombatEscalationChanged);
		IncapacitatedDelegateHandle = CombatEscalationComponent->OnNPCIncapacitated.AddUObject(
			this, &ACB_EGATownNPCCharacter::HandleNPCIncapacitated);
	}

	if (IsValid(DialogueInteractable))
	{
		if (NarrativeNPCTag.IsValid()) DialogueInteractable->NarrativeNPCTag = NarrativeNPCTag;
		if (HasAuthority()) DialogueInteractable->SetInteractionActiveAuthority(!bIsPermanentlyDeceased);
	}

	RefreshPresentationMeta();

	if (IsValid(AgentComponent))
	{
		if (HasAuthority())
		{
			AgentComponent->SyncAuthoritativeMotionStyle();
			SyncMovementGaitSpeed(AgentComponent->GetReplicatedMotionStyle());
		}
		else if (IsValid(AnimGenMotionAdapter))
		{
			AnimGenMotionAdapter->ApplyMotionStyleState(this, AgentComponent->GetReplicatedMotionStyle());
		}
	}

	if (HasAuthority())
	{
		// 0. 权威初始化 CGAS 四大属性集、CCB 战斗桥接与四阶冲突升级组件
		if (IsValid(VitalSet))
		{
			VitalSet->InitMaxHealth(InitialMaxHealth);
			VitalSet->InitHealth(InitialMaxHealth);
		}
		if (IsValid(ResourceSet))
		{
			ResourceSet->InitMaxStamina(InitialMaxStamina);
			ResourceSet->InitStamina(InitialMaxStamina);
		}
		if (IsValid(CombatSet))
		{
			CombatSet->InitAttackPower(14.0f);
		}
		if (IsValid(AbilitySystemComponent))
		{
			AbilitySystemComponent->BindAttributeSourceDelegates();
			SimGASHealthSyncHandle = AbilitySystemComponent->GetGameplayAttributeValueChangeDelegate(
				UCGAS_VitalSet::GetHealthAttribute()).AddWeakLambda(this, [this](const FOnAttributeChangeData&)
				{
					SyncSimGASFromCoreGASAndEGA();
				});
		}
		if (IsValid(CombatComponent) && IsValid(CombatBridgeComponent))
		{
			CombatComponent->SetResourceProviderObject(CombatBridgeComponent);
		}
		const FName EffectiveId = IsValid(AgentComponent) ? AgentComponent->ResolveEffectiveNPCId() : GetFName();
		if (IsValid(CombatEscalationComponent))
		{
			CombatEscalationComponent->bIsTownGuard = bRoleIsTownGuard;
			CombatEscalationComponent->bCanFightLethally = bRoleCanFightLethally;
			const bool bIsElderArchetype = (IsValid(CharacterCard) && CharacterCard->ArchetypeStyleTag == EGA_Tags::AnimStyle_Archetype_Elder)
				|| EffectiveId.ToString().Contains(TEXT("Elder"), ESearchCase::IgnoreCase)
				|| EffectiveId.ToString().Contains(TEXT("Nora"), ESearchCase::IgnoreCase);
			CombatEscalationComponent->bFleesFromViolence = bIsElderArchetype && !bRoleIsTownGuard && !bRoleCanFightLethally;
			CombatEscalationComponent->bCanAssistNeighbors = !CombatEscalationComponent->bFleesFromViolence;
			if (!RoleLethalWeaponAsset.IsNull()) CombatEscalationComponent->LethalWeaponAsset = RoleLethalWeaponAsset;
			CombatEscalationComponent->BindVitalAndDamageDelegates();
		}
		if (IsValid(CombatBridgeComponent))
		{
			CombatBridgeComponent->SyncWeaponFromEquippedSlot();
		}
		if (IsValid(SimGASComponent))
		{
			SimGASComponent->SimNPCIdentifier = EffectiveId;
			SimGASComponent->bAutoSimulate = true;
			if (UWorld* World = GetWorld())
			{
				if (USGAS_SimulationSubsystem* SimSub = World->GetSubsystem<USGAS_SimulationSubsystem>())
				{
					if (SimGASComponent->RegisteredBucketIndex == INDEX_NONE) SimSub->RegisterComponent(SimGASComponent);
				}
			}
		}

		// 1. 绑定常驻工位（若有，支持 TownWorkstation 与携带 SmartObjectAffordance 的 MicroTownSmartProp）
		if (IsValid(AssignedWorkStation) && IsValid(AgentComponent))
		{
			if (ACB_EGATownWorkstationActor* TownStation = Cast<ACB_EGATownWorkstationActor>(AssignedWorkStation))
			{
				TArray<const UEGA_SkillDataAsset*> JobSkills;
				for (UEGA_SkillDataAsset* Skill : TownStation->GetStationSkills())
				{
					if (IsValid(Skill)) JobSkills.Add(Skill);
				}
				AgentComponent->AssignJobStation(TownStation, JobSkills, TownStation->StationLocationTag);
				TownStation->OccupyStation(this);
			}
			else if (UEGA_SmartObjectAffordanceComponent* StationAffordance = AssignedWorkStation->FindComponentByClass<UEGA_SmartObjectAffordanceComponent>())
			{
				TArray<const UEGA_SkillDataAsset*> JobSkills;
				for (UEGA_SkillDataAsset* Skill : StationAffordance->StationProgressiveSkills)
				{
					if (IsValid(Skill)) JobSkills.Add(Skill);
				}
				AgentComponent->AssignJobStation(AssignedWorkStation, JobSkills, StationAffordance->StationLocationTag);
			}
			else
			{
				AgentComponent->SetAssignedWorkStationActor(AssignedWorkStation);
			}
		}

		// 2. 初始化真实 NormalInventory 初始金币/货物并注册至 EGA 宿主库存端口
		if (IsValid(NPCInventoryComponent))
		{
			if (NPCInventoryComponent->GetMoney() == 0 && InitialMoneyCoins > 0)
			{
				NPCInventoryComponent->SetMoney(InitialMoneyCoins);
			}

			for (const TPair<FGameplayTag, int32>& Pair : StartingInventoryItems)
			{
				if (Pair.Key.IsValid() && Pair.Value > 0)
				{
					NPCInventoryComponent->TryAddItemByTag(Pair.Key, Pair.Value);
				}
			}

			ConfigureMerchantShopAndBackroom();
			SyncSimGASFromCoreGASAndEGA();

			if (UCB_EGAInventoryPortAdapter* InvAdapter = UCB_EmbodiedAgentBridgeWiring::RegisterNPCInventoryAdapter(
				GetWorld(), EffectiveId, this, NPCInventoryComponent))
			{
				for (const TPair<FName, FGameplayTag>& Alias : SymbolicItemTagAliases)
				{
					if (!Alias.Key.IsNone() && Alias.Value.IsValid())
					{
						InvAdapter->RegisterSymbolicItemTagAlias(Alias.Key, Alias.Value);
					}
				}
			}
		}

		// 3. 注册至 EGA 城镇导演子系统与 Harness 空间表
		if (UCB_EGATownDirectorWorldSubsystem* Director = UCB_EGATownDirectorWorldSubsystem::Get(this))
		{
			Director->RegisterTownNPC(this);
		}
		SyncSpatialStateToHarness(false);

		// 4. 预埋初始高重要性城镇记忆（防重复写入，且使用当前日索引）
		if (!InitialSeedMemorySummary.IsEmpty())
		{
			if (UEGA_MemorySubsystem* MemSub = UEGA_MemorySubsystem::Get(this))
			{
				if (MemSub->IsSessionOpen())
				{
					const FString SeedEventId = FString::Printf(TEXT("TownSeed_%s"), *EffectiveId.ToString());
					TArray<FEGA_EpisodicMemorySlot> ExistingSlots;
					MemSub->GetEpisodicMemories(EffectiveId, ExistingSlots);
					const bool bAlreadySeeded = ExistingSlots.ContainsByPredicate(
						[&SeedEventId](const FEGA_EpisodicMemorySlot& Slot)
						{
							return Slot.EventId.Equals(SeedEventId, ESearchCase::IgnoreCase);
						});

					if (!bAlreadySeeded)
					{
						const int32 SeedDay = FMath::Max(1, MemSub->GetCurrentDayIndex());
						FEGA_EpisodicMemorySlot SeedSlot;
						SeedSlot.NPCId = EffectiveId;
						SeedSlot.EventId = SeedEventId;
						SeedSlot.SummaryText = InitialSeedMemorySummary;
						SeedSlot.InitialImportance = InitialSeedMemoryImportance;
						SeedSlot.CurrentRetentionScore = InitialSeedMemoryImportance;
						SeedSlot.SourceType = EEGA_EpistemicSourceType::FirstHandWitnessed;
						SeedSlot.SourceCredibilityWeight = 1.0f;
						SeedSlot.LocationTag = InitialLocationTag.IsValid() ? InitialLocationTag : EGA_Tags::Location_TownSquare;
						SeedSlot.CreatedDay = SeedDay;
						SeedSlot.LastReinforcedDay = SeedDay;
						MemSub->RecordEpisodicMemory(EffectiveId, SeedSlot);
					}
				}
			}
		}

		if (AEGA_NPCAIController* EGAAC = Cast<AEGA_NPCAIController>(GetController()))
		{
			EGAAC->StartOrResumeStateTree();
		}

		NavStuckAnchorLocation = GetActorLocation();
		NavStuckAccumSeconds = 0.0f;
		NavStuckReportCooldownSec = 0.0f;
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().SetTimer(
				NavStuckWatchdogTimerHandle,
				this,
				&ACB_EGATownNPCCharacter::TickNavigationStuckWatchdog,
				1.0f,
				true);
		}
	}

	if (GetNetMode() != NM_DedicatedServer)
	{
		SetupOverheadSlateWidget();
		RefreshOverheadWidgetState();
	}
}

void ACB_EGATownNPCCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(BubbleClearTimerHandle);
		World->GetTimerManager().ClearTimer(PendingTurnTTSTimerHandle);
		World->GetTimerManager().ClearTimer(NavStuckWatchdogTimerHandle);
		World->GetTimerManager().ClearTimer(BribeContractTickTimerHandle);
		World->GetTimerManager().ClearTimer(CorpseInteractionSyncTimerHandle);
	}
	ActiveSpeechBubbleTurnSequence = 0;
	CoalescedTurnSpeechText.Reset();
	ActiveBribeContractTarget.Reset();
	RuntimeCharacterCard.Reset();

	if (IsValid(OverheadWidgetComponent))
	{
		OverheadWidgetComponent->SetVisibility(false);
		OverheadWidgetComponent->SetSlateWidget(nullptr);
	}
	OverheadSlateWidget.Reset();

	if (IsValid(AgentComponent))
	{
		if (SpeechDelegateHandle.IsValid()) AgentComponent->OnSpeechSentenceReceived.Remove(SpeechDelegateHandle);
		if (EmbodimentDelegateHandle.IsValid()) AgentComponent->OnEmbodimentUpdated.Remove(EmbodimentDelegateHandle);
		if (MotionStyleDelegateHandle.IsValid()) AgentComponent->OnMotionStyleUpdated.Remove(MotionStyleDelegateHandle);
		if (PostureDelegateHandle.IsValid()) AgentComponent->OnPostureUpdated.Remove(PostureDelegateHandle);
		if (DialogueInterruptedDelegateHandle.IsValid()) AgentComponent->OnDialogueInterrupted.Remove(DialogueInterruptedDelegateHandle);
	}
	SpeechDelegateHandle.Reset();
	EmbodimentDelegateHandle.Reset();
	MotionStyleDelegateHandle.Reset();
	PostureDelegateHandle.Reset();
	DialogueInterruptedDelegateHandle.Reset();

	if (IsValid(CombatEscalationComponent))
	{
		if (EscalationChangedDelegateHandle.IsValid()) CombatEscalationComponent->OnCombatEscalationChanged.Remove(EscalationChangedDelegateHandle);
		if (IncapacitatedDelegateHandle.IsValid()) CombatEscalationComponent->OnNPCIncapacitated.Remove(IncapacitatedDelegateHandle);
	}
	EscalationChangedDelegateHandle.Reset();
	IncapacitatedDelegateHandle.Reset();

	if (IsValid(AbilitySystemComponent) && SimGASHealthSyncHandle.IsValid())
	{
		AbilitySystemComponent->GetGameplayAttributeValueChangeDelegate(UCGAS_VitalSet::GetHealthAttribute()).Remove(SimGASHealthSyncHandle);
	}
	SimGASHealthSyncHandle.Reset();

	if (HasAuthority())
	{
		const FName EffectiveId = IsValid(AgentComponent) ? AgentComponent->ResolveEffectiveNPCId() : GetFName();

		if (IsValid(DialogueInteractable))
		{
			DialogueInteractable->SetDialogueOccupancyAuthority(false, nullptr);
		}
		if (UEGA_MCPBridgeSubsystem* MCPBridge = UEGA_MCPBridgeSubsystem::Get(this))
		{
			MCPBridge->UnregisterNPCInventoryPort(EffectiveId);
		}
		if (IsValid(AssignedWorkStation))
		{
			if (IEGA_SmartObjectStationPort* StationPort = Cast<IEGA_SmartObjectStationPort>(AssignedWorkStation))
			{
				StationPort->VacateStation(this);
			}
		}
		if (UCB_EGATownDirectorWorldSubsystem* Director = UCB_EGATownDirectorWorldSubsystem::Get(this))
		{
			Director->UnregisterTownNPC(this);
		}
		if (UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(this))
		{
			Harness->UnregisterNPC(EffectiveId);
		}
	}

	Super::EndPlay(EndPlayReason);
}

UAbilitySystemComponent* ACB_EGATownNPCCharacter::GetAbilitySystemComponent() const
{
	return AbilitySystemComponent;
}

void ACB_EGATownNPCCharacter::GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const
{
	if (IsValid(AgentComponent))
	{
		if (AgentComponent->CurrentLocationTag.IsValid()) TagContainer.AddTag(AgentComponent->CurrentLocationTag);
		TagContainer.AppendTags(AgentComponent->ActiveStateTags);
	}
	if (IsValid(AbilitySystemComponent))
	{
		FGameplayTagContainer ASCTags;
		AbilitySystemComponent->GetOwnedGameplayTags(ASCTags);
		TagContainer.AppendTags(ASCTags);
	}
}

void ACB_EGATownNPCCharacter::SyncHeldItemVisualForActivity(FName ActivityOrItemId)
{
	if (!HasAuthority()) return;

	const FString Key = ActivityOrItemId.IsNone()
		? FString()
		: ActivityOrItemId.ToString().TrimStartAndEnd().ToLower();
	const bool bShouldClear = ActivityOrItemId.IsNone() || Key.IsEmpty() || Key == TEXT("clear") || Key == TEXT("none");

	if (bShouldClear)
	{
		if (IsValid(HeldItemVisualComponent)) HeldItemVisualComponent->ClearHeldItem();
		LastSyncedCarriedItemId = NAME_None;
		if (!bSyncingHeldVisualFromMotionStyle && IsValid(AgentComponent) && !AgentComponent->GetReplicatedMotionStyle().CarriedItemId.IsNone())
		{
			TGuardValue<bool> SyncGuard(bSyncingHeldVisualFromMotionStyle, true);
			AgentComponent->SetCarriedItemAuthoritative(NAME_None);
		}
		return;
	}

	if (bIsPermanentlyDeceased) return;

	const FGameplayTag ResolvedItemTag = ResolveHeldItemTagForActivity(ActivityOrItemId, SymbolicItemTagAliases);
	if (!ResolvedItemTag.IsValid()) return;

	if (IsValid(HeldItemVisualComponent))
	{
		HeldItemVisualComponent->SetHeldItemTag(ResolvedItemTag);
	}

	LastSyncedCarriedItemId = ActivityOrItemId;
	if (!bSyncingHeldVisualFromMotionStyle && IsValid(AgentComponent) && AgentComponent->GetReplicatedMotionStyle().CarriedItemId != ActivityOrItemId)
	{
		TGuardValue<bool> SyncGuard(bSyncingHeldVisualFromMotionStyle, true);
		AgentComponent->SetCarriedItemAuthoritative(ActivityOrItemId);
	}
}

bool ACB_EGATownNPCCharacter::BeginSmoothFurnitureAlignment(
	AActor* FurnitureActor,
	const FTransform& EntryTransform,
	const FTransform& SeatTransform,
	EEGA_NPCPosture TargetPosture)
{
	if (!HasAuthority() || !IsValid(InteractionMotionComponent) || bIsPermanentlyDeceased) return false;

	if (AEGA_NPCAIController* EGAAC = Cast<AEGA_NPCAIController>(GetController())) EGAAC->StopMovement();
	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement()) MoveComp->StopMovementImmediately();

	if (InteractionMotionComponent->IsMovementLocked())
	{
		InteractionMotionComponent->ForceUnlockAll(TEXT("SwitchFurniture"));
	}

	const FName LockReason = (TargetPosture == EEGA_NPCPosture::Sleeping)
		? FName(TEXT("EGA_Sleep"))
		: FName(TEXT("EGA_Furniture"));

	FCB_FurnitureTransitionParams Params;
	Params.EntryTransform = EntryTransform;
	Params.SeatTransform = SeatTransform;
	Params.ApproachDuration = 0.0f;
	Params.SettleDuration = 0.45f;
	Params.FurnitureActor = FurnitureActor;
	Params.bPlayTransitionMontage = false;
	Params.bSyncControlRotation = false;
	Params.LockReason = LockReason;

	ActiveFurnitureActor = FurnitureActor;
	ActiveFurnitureSeatTransform = SeatTransform;
	ActiveFurnitureLockReason = LockReason;

	InteractionMotionComponent->BeginSmoothFurnitureEnter(Params);

	if (IsValid(AgentComponent))
	{
		AgentComponent->SetAuthoritativePosture(TargetPosture);
	}

	return true;
}

void ACB_EGATownNPCCharacter::EndSmoothFurnitureAlignment(const FTransform& ExitTransform)
{
	if (!HasAuthority()) return;

	if (IsValid(InteractionMotionComponent))
	{
		FCB_FurnitureTransitionParams Params;
		Params.EntryTransform = ExitTransform;
		Params.SeatTransform = ActiveFurnitureSeatTransform.Equals(FTransform::Identity)
			? GetActorTransform()
			: ActiveFurnitureSeatTransform;
		Params.ApproachDuration = 0.0f;
		Params.SettleDuration = 0.45f;
		Params.FurnitureActor = ActiveFurnitureActor;
		Params.bPlayTransitionMontage = false;
		Params.bSyncControlRotation = false;
		Params.LockReason = ActiveFurnitureLockReason.IsNone()
			? FName(TEXT("EGA_Furniture"))
			: ActiveFurnitureLockReason;

		InteractionMotionComponent->BeginSmoothFurnitureExit(Params);
	}

	ActiveFurnitureActor.Reset();
	ActiveFurnitureSeatTransform = FTransform::Identity;
	ActiveFurnitureLockReason = NAME_None;

	if (IsValid(AgentComponent))
	{
		AgentComponent->SetAuthoritativePosture(EEGA_NPCPosture::Standing);
	}
}

bool ACB_EGATownNPCCharacter::IsEntryUnlocked_Implementation() const
{
	if (!IsValid(CodexEntryData) || !CodexEntryData->EntryTag.IsValid()) return false;
	const UWorld* World = GetWorld();
	const UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	const UOC_CodexSubsystem* CodexSub = GI ? GI->GetSubsystem<UOC_CodexSubsystem>() : nullptr;
	return IsValid(CodexSub) && CodexSub->IsEntryUnlocked(CodexEntryData->EntryTag);
}

const UEGA_CharacterCardDataAsset* ACB_EGATownNPCCharacter::GetEffectiveCharacterCard() const
{
	if (RuntimeCharacterCard.IsValid()) return RuntimeCharacterCard.Get();
	if (IsValid(AgentComponent) && IsValid(AgentComponent->CharacterCard)) return AgentComponent->CharacterCard.Get();
	return CharacterCard.Get();
}

void ACB_EGATownNPCCharacter::ApplyMicroTownV3CharacterCardData()
{
	if (!IsValid(AgentComponent)) return;

	const FName EffectiveId = !NPCId.IsNone()
		? NPCId
		: (IsValid(CharacterCard) && !CharacterCard->NpcId.IsNone() ? CharacterCard->NpcId : AgentComponent->ResolveEffectiveNPCId());

	// Always work on a transient runtime copy so disk CharacterCard `.uasset` assets are NEVER dirtied during PIE/tests.
	UEGA_CharacterCardDataAsset* RuntimeCard = RuntimeCharacterCard.Get();
	if (!IsValid(RuntimeCard))
	{
		RuntimeCard = IsValid(CharacterCard)
			? DuplicateObject<UEGA_CharacterCardDataAsset>(CharacterCard, this)
			: NewObject<UEGA_CharacterCardDataAsset>(this);
		if (!IsValid(RuntimeCard)) return;
		RuntimeCard->SetFlags(RF_Transient);
		RuntimeCharacterCard = RuntimeCard;
	}

	if (RuntimeCard->NpcId.IsNone() && !EffectiveId.IsNone()) RuntimeCard->NpcId = EffectiveId;
	if (RuntimeCard->DisplayName.IsEmpty())
	{
		const FText EffectiveTitle = GetEffectiveDisplayTitle();
		if (!EffectiveTitle.IsEmpty()) RuntimeCard->DisplayName = EffectiveTitle;
	}

	auto MakeEdge = [](
		FName TargetId,
		float Affinity,
		float Trust,
		float Fear,
		int32 DebtCoins,
		const TArray<FGameplayTag>& RelationTags)
	{
		FEGA_InitialSocialEdgeSpec Spec;
		Spec.TargetEntityId = TargetId;
		Spec.InitialAffinity = Affinity;
		Spec.InitialTrust = Trust;
		Spec.InitialFear = Fear;
		Spec.InitialDebtCoins = DebtCoins;
		for (const FGameplayTag& Tag : RelationTags)
		{
			if (Tag.IsValid()) Spec.InitialRelationTags.AddTag(Tag);
		}
		return Spec;
	};

	const FString IdStr = EffectiveId.ToString();
	if (IdStr.Equals(TEXT("NPC_MT_InnkeeperTom"), ESearchCase::IgnoreCase))
	{
		if (RuntimeCard->WeeklyRestDays.IsEmpty()) RuntimeCard->WeeklyRestDays = { 6 };
		if (RuntimeCard->WeeklyScheduleSummary.IsEmpty())
		{
			RuntimeCard->WeeklyScheduleSummary = TEXT("周一至周六守酒馆炉灶烘焙售卖，周日休息日减少劳作并在酒馆和广场与邻里寒暄。");
		}
		RuntimeCard->DriveProfile = { 0.78f, 0.45f, 0.28f, 0.85f, 0.55f };
		if (RuntimeCard->PersonalWorkplaceId.IsNone()) RuntimeCard->PersonalWorkplaceId = FName(TEXT("Stove_HearthTavern_01"));
		if (RuntimeCard->PersonalHomeTableId.IsNone()) RuntimeCard->PersonalHomeTableId = FName(TEXT("Table_Home_Tom"));
		if (RuntimeCard->PersonalBedId.IsNone()) RuntimeCard->PersonalBedId = FName(TEXT("Bed_Tavern_Tom"));
		if (!RuntimeCard->PreferredSocialVenueTag.IsValid()) RuntimeCard->PreferredSocialVenueTag = EGA_Tags::Location_Tavern;
		if (RuntimeCard->AspirationSeeds.IsEmpty())
		{
			RuntimeCard->AspirationSeeds = {
				TEXT("守好酒馆私人炉灶Stove_HearthTavern_01，确保傍晚前备足石磨面粉烤制黑麦面包供应镇民。"),
				TEXT("若熟人或邻里商谈借用炉灶烹饪，只要谈妥合理租金或以成品分润抵租，可签字授予限时借用许可。"),
				TEXT("催促醉汉布拉姆干活还清酒账，维护酒馆经营口碑。")
			};
		}
		if (RuntimeCard->InitialSocialEdges.IsEmpty())
		{
			RuntimeCard->InitialSocialEdges.Add(MakeEdge(
				FName(TEXT("NPC_MT_DrunkardBram")), -18.0f, 28.0f, 5.0f, 25,
				{ CGAS_Tags::Sim::Relation::Debtor.GetTag() }));
			RuntimeCard->InitialSocialEdges.Add(MakeEdge(
				FName(TEXT("NPC_MT_MerchantGarrick")), 32.0f, 72.0f, 0.0f, 0,
				{ CGAS_Tags::Sim::Relation::Friend.GetTag() }));
			RuntimeCard->InitialSocialEdges.Add(MakeEdge(
				FName(TEXT("NPC_MT_ElderNora")), 42.0f, 82.0f, 0.0f, 0,
				{ CGAS_Tags::Sim::Relation::Friend.GetTag() }));
			RuntimeCard->InitialSocialEdges.Add(MakeEdge(
				FName(TEXT("NPC_MT_GuardRoderick")), 35.0f, 80.0f, 0.0f, 0,
				{ CGAS_Tags::Sim::Relation::TrustedAlly.GetTag() }));
		}
	}
	else if (IdStr.Equals(TEXT("NPC_MT_DrunkardBram"), ESearchCase::IgnoreCase))
	{
		if (RuntimeCard->WeeklyRestDays.IsEmpty()) RuntimeCard->WeeklyRestDays = { 0, 3, 6 };
		if (RuntimeCard->WeeklyScheduleSummary.IsEmpty())
		{
			RuntimeCard->WeeklyScheduleSummary = TEXT("常在酒馆与广场闲晃，囊中羞涩时容易盯上无人看管的货摊或与债主爆发口角。");
		}
		RuntimeCard->DriveProfile = { 0.20f, 0.84f, 0.72f, 0.68f, 0.62f };
		if (RuntimeCard->PersonalHomeTableId.IsNone()) RuntimeCard->PersonalHomeTableId = FName(TEXT("Table_Home_Bram"));
		if (RuntimeCard->PersonalBedId.IsNone()) RuntimeCard->PersonalBedId = FName(TEXT("Bed_Cottage_02"));
		if (!RuntimeCard->PreferredSocialVenueTag.IsValid()) RuntimeCard->PreferredSocialVenueTag = EGA_Tags::Location_Tavern;
		if (RuntimeCard->AspirationSeeds.IsEmpty())
		{
			RuntimeCard->AspirationSeeds = {
				TEXT("设法接跑腿活或打听集市稀缺面粉行情来赚取酒钱，并想办法还清欠老汤姆的酒账。"),
				TEXT("爱在酒馆和广场四处传话换取好处，偶尔会夸大或编造未经核实的消息。")
			};
		}
		if (RuntimeCard->InitialSocialEdges.IsEmpty())
		{
			RuntimeCard->InitialSocialEdges.Add(MakeEdge(
				FName(TEXT("NPC_MT_InnkeeperTom")), -15.0f, 35.0f, 12.0f, -25,
				{ CGAS_Tags::Sim::Relation::Debtor.GetTag() }));
			RuntimeCard->InitialSocialEdges.Add(MakeEdge(
				FName(TEXT("NPC_MT_GuardRoderick")), -35.0f, 22.0f, 48.0f, 0,
				{ CGAS_Tags::Sim::Relation::Rival.GetTag() }));
			RuntimeCard->InitialSocialEdges.Add(MakeEdge(
				FName(TEXT("NPC_MT_MerchantGarrick")), -10.0f, 35.0f, 5.0f, 0, {}));
		}
	}
	else if (IdStr.Equals(TEXT("NPC_MT_ElderNora"), ESearchCase::IgnoreCase))
	{
		if (RuntimeCard->WeeklyRestDays.IsEmpty()) RuntimeCard->WeeklyRestDays = { 5, 6 };
		if (RuntimeCard->WeeklyScheduleSummary.IsEmpty())
		{
			RuntimeCard->WeeklyScheduleSummary = TEXT("周一至周五白天在院落织布，周末休息日在中心广场与酒馆同邻里聊天歇息。");
		}
		RuntimeCard->DriveProfile = { 0.90f, 0.18f, 0.08f, 0.80f, 0.70f };
		if (RuntimeCard->PersonalWorkplaceId.IsNone()) RuntimeCard->PersonalWorkplaceId = FName(TEXT("Loom_Cottage_01"));
		if (RuntimeCard->PersonalHomeTableId.IsNone()) RuntimeCard->PersonalHomeTableId = FName(TEXT("Table_Home_Nora"));
		if (RuntimeCard->PersonalBedId.IsNone()) RuntimeCard->PersonalBedId = FName(TEXT("Bed_Cottage_01"));
		if (!RuntimeCard->PreferredSocialVenueTag.IsValid()) RuntimeCard->PreferredSocialVenueTag = EGA_Tags::Location_TownSquare;
		if (RuntimeCard->AspirationSeeds.IsEmpty())
		{
			RuntimeCard->AspirationSeeds = {
				TEXT("留意小屋旁临期食材箱Pantry_PerishableCrate_01，若发现食材快变质就设法商谈借用老汤姆的炉灶将其烹成热炖肉，宁愿付租金或以成品抵租也不浪费粮食。"),
				TEXT("照料邻里并在广场闲聊了解镇上物价与新鲜事，优先信赖口碑好的老友。")
			};
		}
		if (RuntimeCard->InitialSocialEdges.IsEmpty())
		{
			RuntimeCard->InitialSocialEdges.Add(MakeEdge(
				FName(TEXT("NPC_MT_InnkeeperTom")), 45.0f, 85.0f, 0.0f, 0,
				{ CGAS_Tags::Sim::Relation::Friend.GetTag() }));
			RuntimeCard->InitialSocialEdges.Add(MakeEdge(
				FName(TEXT("NPC_MT_GuardRoderick")), 48.0f, 88.0f, 0.0f, 0,
				{ CGAS_Tags::Sim::Relation::TrustedAlly.GetTag() }));
			RuntimeCard->InitialSocialEdges.Add(MakeEdge(
				FName(TEXT("NPC_MT_BlacksmithOrin")), 36.0f, 78.0f, 0.0f, 0,
				{ CGAS_Tags::Sim::Relation::Friend.GetTag() }));
			RuntimeCard->InitialSocialEdges.Add(MakeEdge(
				FName(TEXT("NPC_MT_DrunkardBram")), -12.0f, 30.0f, 15.0f, 0, {}));
		}
	}
	else if (IdStr.Equals(TEXT("NPC_MT_MerchantGarrick"), ESearchCase::IgnoreCase))
	{
		if (RuntimeCard->WeeklyRestDays.IsEmpty()) RuntimeCard->WeeklyRestDays = { 2 };
		if (RuntimeCard->WeeklyScheduleSummary.IsEmpty())
		{
			RuntimeCard->WeeklyScheduleSummary = TEXT("每日清晨进货并守集市摊位售卖，周三休市盘点并到酒馆打探行情与推销。");
		}
		RuntimeCard->DriveProfile = { 0.64f, 0.76f, 0.25f, 0.82f, 0.74f };
		if (RuntimeCard->PersonalWorkplaceId.IsNone()) RuntimeCard->PersonalWorkplaceId = FName(TEXT("MarketStall_01"));
		if (RuntimeCard->PersonalHomeTableId.IsNone()) RuntimeCard->PersonalHomeTableId = FName(TEXT("Table_Home_Garrick"));
		if (RuntimeCard->PersonalBedId.IsNone()) RuntimeCard->PersonalBedId = FName(TEXT("Bed_Market_Garrick"));
		if (!RuntimeCard->PreferredSocialVenueTag.IsValid()) RuntimeCard->PreferredSocialVenueTag = EGA_Tags::Location_Market;
		if (RuntimeCard->AspirationSeeds.IsEmpty())
		{
			RuntimeCard->AspirationSeeds = {
				TEXT("盯紧集市稀缺面粉袋Mill_FlourSack_01与果蔬库存，掌握买家需求以合理价格售出获利。"),
				TEXT("与老汤姆和铁匠奥林维持稳定供货往来，对信用不佳者的口头传闻保持警惕。")
			};
		}
		if (RuntimeCard->InitialSocialEdges.IsEmpty())
		{
			RuntimeCard->InitialSocialEdges.Add(MakeEdge(
				FName(TEXT("NPC_MT_BlacksmithOrin")), 38.0f, 76.0f, 0.0f, 0,
				{ CGAS_Tags::Sim::Relation::Friend.GetTag() }));
			RuntimeCard->InitialSocialEdges.Add(MakeEdge(
				FName(TEXT("NPC_MT_InnkeeperTom")), 32.0f, 74.0f, 0.0f, 0,
				{ CGAS_Tags::Sim::Relation::Friend.GetTag() }));
			RuntimeCard->InitialSocialEdges.Add(MakeEdge(
				FName(TEXT("NPC_MT_DrunkardBram")), -22.0f, 24.0f, 8.0f, 0,
				{ CGAS_Tags::Sim::Relation::Rival.GetTag() }));
		}
	}
	else if (IdStr.Equals(TEXT("NPC_MT_GuardRoderick"), ESearchCase::IgnoreCase))
	{
		if (RuntimeCard->WeeklyRestDays.IsEmpty()) RuntimeCard->WeeklyRestDays = { 4 };
		if (RuntimeCard->WeeklyScheduleSummary.IsEmpty())
		{
			RuntimeCard->WeeklyScheduleSummary = TEXT("每日巡防南门岗亭、集市与中心广场维护治安，周五轮休在酒馆短暂歇脚。");
		}
		RuntimeCard->DriveProfile = { 0.96f, 0.12f, 0.58f, 0.52f, 0.65f };
		if (RuntimeCard->PersonalWorkplaceId.IsNone()) RuntimeCard->PersonalWorkplaceId = FName(TEXT("GuardPost_Watch_01"));
		if (RuntimeCard->PersonalHomeTableId.IsNone()) RuntimeCard->PersonalHomeTableId = FName(TEXT("Table_Home_Roderick"));
		if (RuntimeCard->PersonalBedId.IsNone()) RuntimeCard->PersonalBedId = FName(TEXT("Bed_Guard_Roderick"));
		if (!RuntimeCard->PreferredSocialVenueTag.IsValid()) RuntimeCard->PreferredSocialVenueTag = EGA_Tags::Location_GuardPost;
		if (RuntimeCard->AspirationSeeds.IsEmpty())
		{
			RuntimeCard->AspirationSeeds = {
				TEXT("维护橡木微镇治安与产权契约秩序，凡事以亲眼目击和权威证据为准，轻信未经核实的传闻前务必亲自查证。"),
				TEXT("巡视集市、酒馆与公告栏，及时受理报案与悬赏。")
			};
		}
		if (RuntimeCard->InitialSocialEdges.IsEmpty())
		{
			RuntimeCard->InitialSocialEdges.Add(MakeEdge(
				FName(TEXT("NPC_MT_DrunkardBram")), -26.0f, 25.0f, 0.0f, 0,
				{ CGAS_Tags::Sim::Relation::Rival.GetTag() }));
			RuntimeCard->InitialSocialEdges.Add(MakeEdge(
				FName(TEXT("NPC_MT_InnkeeperTom")), 35.0f, 82.0f, 0.0f, 0,
				{ CGAS_Tags::Sim::Relation::TrustedAlly.GetTag() }));
			RuntimeCard->InitialSocialEdges.Add(MakeEdge(
				FName(TEXT("NPC_MT_ElderNora")), 46.0f, 88.0f, 0.0f, 0,
				{ CGAS_Tags::Sim::Relation::Friend.GetTag() }));
		}
	}
	else if (IdStr.Equals(TEXT("NPC_MT_BlacksmithOrin"), ESearchCase::IgnoreCase))
	{
		if (RuntimeCard->WeeklyRestDays.IsEmpty()) RuntimeCard->WeeklyRestDays = { 6 };
		if (RuntimeCard->WeeklyScheduleSummary.IsEmpty())
		{
			RuntimeCard->WeeklyScheduleSummary = TEXT("周一至周六在铁匠锻造台打铁并承接铸造委托，周日熄炉休息并到酒馆与好友加里克小酌。");
		}
		RuntimeCard->DriveProfile = { 0.80f, 0.42f, 0.48f, 0.56f, 0.50f };
		if (RuntimeCard->PersonalWorkplaceId.IsNone()) RuntimeCard->PersonalWorkplaceId = FName(TEXT("Workbench_Forge_01"));
		if (RuntimeCard->PersonalHomeTableId.IsNone()) RuntimeCard->PersonalHomeTableId = FName(TEXT("Table_Home_Orin"));
		if (RuntimeCard->PersonalBedId.IsNone()) RuntimeCard->PersonalBedId = FName(TEXT("Bed_Forge_Orin"));
		if (!RuntimeCard->PreferredSocialVenueTag.IsValid()) RuntimeCard->PreferredSocialVenueTag = EGA_Tags::Location_Tavern;
		if (RuntimeCard->AspirationSeeds.IsEmpty())
		{
			RuntimeCard->AspirationSeeds = {
				TEXT("确保锻造台Workbench_Forge_01煤炭与铁矿不断档，按时锻造优质铁锭与兵器履行订单。"),
				TEXT("闲暇时到酒馆与好友加里克、老汤姆交流商情。")
			};
		}
		if (RuntimeCard->InitialSocialEdges.IsEmpty())
		{
			RuntimeCard->InitialSocialEdges.Add(MakeEdge(
				FName(TEXT("NPC_MT_MerchantGarrick")), 38.0f, 78.0f, 0.0f, 0,
				{ CGAS_Tags::Sim::Relation::Friend.GetTag() }));
			RuntimeCard->InitialSocialEdges.Add(MakeEdge(
				FName(TEXT("NPC_MT_InnkeeperTom")), 28.0f, 72.0f, 0.0f, 0,
				{ CGAS_Tags::Sim::Relation::Friend.GetTag() }));
			RuntimeCard->InitialSocialEdges.Add(MakeEdge(
				FName(TEXT("NPC_MT_GuardRoderick")), 30.0f, 75.0f, 0.0f, 0,
				{ CGAS_Tags::Sim::Relation::Friend.GetTag() }));
		}
	}

	AgentComponent->CharacterCard = RuntimeCard;
	if (UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(GetWorld()))
	{
		Harness->RegisterCharacterCardForNPC(EffectiveId, RuntimeCard);
	}
}

FText ACB_EGATownNPCCharacter::GetEffectiveDisplayTitle() const
{
	if (!DisplayTitle.IsEmpty()) return DisplayTitle;
	if (IsValid(CharacterCard) && !CharacterCard->DisplayName.IsEmpty()) return CharacterCard->DisplayName;
	if (!NPCId.IsNone()) return FText::FromName(NPCId);
	return FText::FromName(GetFName());
}

void ACB_EGATownNPCCharacter::TriggerAmbientBark(
	const FString& BarkText,
	EEGA_FaceEmotion Emotion,
	EEGA_GestureIntent Gesture)
{
	if (!HasAuthority()) return;

	if (IsValid(AgentComponent))
	{
		AgentComponent->ApplyAuthoritativeEmbodimentState(Emotion, EEGA_MicroLeakEmotion::None, Gesture, NAME_None);
	}

	if (!BarkText.IsEmpty())
	{
		Multicast_ShowAmbientBark(BarkText, Emotion, Gesture);
	}
}

void ACB_EGATownNPCCharacter::Multicast_ShowAmbientBark_Implementation(
	const FString& BarkText,
	EEGA_FaceEmotion Emotion,
	EEGA_GestureIntent Gesture)
{
	if (GetNetMode() == NM_DedicatedServer || BarkText.IsEmpty()) return;

	ActiveBubbleText = BarkText;
	if (OverheadSlateWidget.IsValid())
	{
		OverheadSlateWidget->UpdateSpeechBubble(ActiveBubbleText);
		RefreshOverheadWidgetState();
	}

	const float BubbleDuration = FMath::Clamp(3.0f + BarkText.Len() * 0.075f, 3.5f, 6.5f);
	if (IsValid(AnimGenMotionAdapter))
	{
		AnimGenMotionAdapter->NotifySpeechActivity(this, Emotion, BubbleDuration);
		if (Gesture != EEGA_GestureIntent::None) AnimGenMotionAdapter->TriggerEmbodimentGesture(this, Gesture, Emotion);
	}

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(
			BubbleClearTimerHandle,
			this,
			&ACB_EGATownNPCCharacter::ClearExpiredSpeechBubble,
			BubbleDuration,
			false);
	}
}

void ACB_EGATownNPCCharacter::SyncSpatialStateToHarness(bool bInActiveDialogue)
{
	if (!HasAuthority() || !IsValid(AgentComponent)) return;

	UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(this);
	if (!IsValid(Harness)) return;

	const FName EffectiveId = AgentComponent->ResolveEffectiveNPCId();
	Harness->RegisterNPCSpatialState(EffectiveId, GetActorLocation(), bInActiveDialogue || AgentComponent->IsInActiveDialogue());
	Harness->SetNPCSpatialPersonaMetadata(
		EffectiveId,
		AgentComponent->CharacterCard,
		GetEffectiveDisplayTitle().ToString(),
		AgentComponent->CurrentLocationTag);
}

void ACB_EGATownNPCCharacter::ApplyCognitiveLODSettings(EEGA_CognitiveLOD NewLOD)
{
	if (!HasAuthority() || !IsValid(AgentComponent)) return;

	const bool bChanged = (AgentComponent->CognitiveLOD != NewLOD);
	AgentComponent->CognitiveLOD = NewLOD;
	if (IsValid(AnimGenMotionAdapter))
	{
		int32 OutLOD = 0;
		float OutPeriod = 0.0f;
		AnimGenMotionAdapter->UpdateCognitiveLODMotionBudget(this, NewLOD, OutLOD, OutPeriod);
	}
	if (bChanged) AgentComponent->SyncAuthoritativeMotionStyle();

	if (AEGA_NPCAIController* EGAAC = Cast<AEGA_NPCAIController>(GetController()))
	{
		switch (NewLOD)
		{
		case EEGA_CognitiveLOD::LOD0_HeroFocus:
			EGAAC->SetStateTreeTickInterval(0.0f);
			break;
		case EEGA_CognitiveLOD::LOD1_DirectorBystander:
			EGAAC->SetStateTreeTickInterval(0.25f);
			break;
		default:
			EGAAC->SetStateTreeTickInterval(0.6f);
			break;
		}
	}
}

void ACB_EGATownNPCCharacter::OnRep_PresentationMeta()
{
	RefreshPresentationMeta();
}

void ACB_EGATownNPCCharacter::RefreshPresentationMeta()
{
	const FText NameText = GetEffectiveDisplayTitle();

	if (IsValid(AnimGenMotionAdapter))
	{
		AnimGenMotionAdapter->SetFemalePresentation(bFemalePresentation);
		if (!AnimGenStyleTagOverride.IsNone())
		{
			AnimGenMotionAdapter->SetStyleTagOverride(AnimGenStyleTagOverride);
		}
	}

	const EEGA_CombatIncapacitationState IncapState = bIsPermanentlyDeceased
		? EEGA_CombatIncapacitationState::PermanentlyDead
		: (IsValid(AgentComponent) ? AgentComponent->GetIncapacitationState() : EEGA_CombatIncapacitationState::Active);

	if (IsValid(DialogueInteractable) && !NameText.IsEmpty())
	{
		if (IncapState == EEGA_CombatIncapacitationState::PermanentlyDead)
		{
			DialogueInteractable->InteractPromptText = FText::Format(
				NSLOCTEXT("OakhavenTown", "LootCorpseNamedNPC", "搜刮尸体：{0}"), NameText);
		}
		else if (IncapState == EEGA_CombatIncapacitationState::KnockedOut)
		{
			DialogueInteractable->InteractPromptText = FText::Format(
				NSLOCTEXT("OakhavenTown", "LootKnockedOutNamedNPC", "搜身（昏迷）：{0}"), NameText);
		}
		else
		{
			DialogueInteractable->InteractPromptText = FText::Format(
				NSLOCTEXT("OakhavenTown", "TalkToNamedNPC", "与 {0} 交谈"), NameText);
		}
		if (HasAuthority())
		{
			DialogueInteractable->SetDisplayText(DialogueInteractable->InteractPromptText);
		}
	}

	if (IsValid(MapPOIComponent) && !NameText.IsEmpty())
	{
		MapPOIComponent->LocationName = NameText;
	}

	if (IsValid(InteractionSphere))
	{
		InteractionSphere->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		InteractionSphere->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);
		if (IncapState == EEGA_CombatIncapacitationState::PermanentlyDead)
		{
			InteractionSphere->SetSphereRadius(180.0f);
			SyncCorpseInteractionSphereToRagdoll();
		}
		else if (IncapState == EEGA_CombatIncapacitationState::Active)
		{
			InteractionSphere->SetSphereRadius(140.0f);
			InteractionSphere->SetRelativeLocation(FVector(0.0f, 0.0f, 50.0f));
		}
	}

	RefreshOverheadWidgetState();
}

void ACB_EGATownNPCCharacter::SetupOverheadSlateWidget()
{
	if (!IsValid(OverheadWidgetComponent)) return;

	OverheadSlateWidget = SNew(SCB_EGANPCOverheadSlateWidget)
		.DisplayName(GetEffectiveDisplayTitle())
		.Subtitle(RoleSubtitle)
		.AccentColor(NameplateAccentColor);

	OverheadWidgetComponent->SetSlateWidget(OverheadSlateWidget);
}

void ACB_EGATownNPCCharacter::RefreshOverheadWidgetState()
{
	if (!OverheadSlateWidget.IsValid()) return;

	const bool bDeceased = bIsPermanentlyDeceased
		|| (IsValid(CombatEscalationComponent) && CombatEscalationComponent->IncapacitationState == EEGA_CombatIncapacitationState::PermanentlyDead);
	const bool bKnockedOut = !bDeceased
		&& IsValid(CombatEscalationComponent)
		&& CombatEscalationComponent->IncapacitationState == EEGA_CombatIncapacitationState::KnockedOut;

	FText DisplayNameText = GetEffectiveDisplayTitle();
	if (bDeceased)
	{
		DisplayNameText = FText::Format(
			NSLOCTEXT("OakhavenTown", "OverheadNameDeceasedFormat", "{0} [已故]"),
			DisplayNameText);
	}

	FText SubText = RoleSubtitle.IsEmpty()
		? NSLOCTEXT("OakhavenTown", "DefaultOverheadResidentRole", "橡木镇居民")
		: RoleSubtitle;
	if (bKnockedOut)
	{
		SubText = NSLOCTEXT("OakhavenTown", "OverheadStatusKnockedOut", "[昏迷]");
	}
	else if (!bDeceased && IsValid(AgentComponent))
	{
		const bool bFighterRole = IsValid(CombatEscalationComponent)
			? (CombatEscalationComponent->bCanFightLethally || CombatEscalationComponent->bIsTownGuard)
			: (bRoleCanFightLethally || bRoleIsTownGuard);
		const FText StatusText = FormatTownNPCActivityTag(AgentComponent, bFighterRole);
		SubText = FText::Format(
			NSLOCTEXT("OakhavenTown", "OverheadSubtitleFormat", "{0} · {1}"),
			SubText,
			StatusText);
	}

	OverheadSlateWidget->UpdateNameplate(DisplayNameText, SubText, NameplateAccentColor);
}

void ACB_EGATownNPCCharacter::SyncMovementGaitSpeed(const FEGA_ReplicatedMotionStyleState& MotionStyleState)
{
	if (!HasAuthority() || !IsValid(AnimGenMotionAdapter)) return;
	UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	if (!IsValid(MoveComp)) return;

	const float DesiredSpeed = AnimGenMotionAdapter->ComputeDesiredWalkSpeedCmPerSec(MotionStyleState);
	if (!FMath::IsNearlyEqual(MoveComp->MaxWalkSpeed, DesiredSpeed, 0.5f)) MoveComp->MaxWalkSpeed = DesiredSpeed;
}

void ACB_EGATownNPCCharacter::HandleSpeechSentenceReceived(
	const FString& SentenceText,
	EEGA_FaceEmotion Emotion,
	uint32 TurnSequence)
{
	if (GetNetMode() == NM_DedicatedServer) return;
	const FString CleanText = SentenceText.TrimStartAndEnd();
	if (CleanText.IsEmpty()) return;

	// Coalesce chunks belonging to the same TurnSequence into ONE unified bubble & ONE TTS clip (no flicker/spam).
	if (TurnSequence != 0 && TurnSequence == ActiveSpeechBubbleTurnSequence && !CoalescedTurnSpeechText.IsEmpty())
	{
		if (CoalescedTurnSpeechText.Contains(CleanText)) return;
		const TCHAR LastCh = CoalescedTurnSpeechText[CoalescedTurnSpeechText.Len() - 1];
		const TCHAR FirstCh = CleanText[0];
		const bool bNeedsSpace = FChar::IsAlnum(LastCh) && FChar::IsAlnum(FirstCh) && LastCh < 128 && FirstCh < 128;
		if (bNeedsSpace) CoalescedTurnSpeechText.AppendChar(TEXT(' '));
		CoalescedTurnSpeechText.Append(CleanText);
	}
	else
	{
		ActiveSpeechBubbleTurnSequence = TurnSequence;
		CoalescedTurnSpeechText = CleanText;
	}

	ActiveBubbleText = CoalescedTurnSpeechText;
	PendingTurnTTSEmotion = Emotion;

	if (HasAuthority()) SyncSimGASFromCoreGASAndEGA();

	if (OverheadSlateWidget.IsValid())
	{
		OverheadSlateWidget->UpdateSpeechBubble(ActiveBubbleText);
		RefreshOverheadWidgetState();
	}

	const float BubbleDuration = FMath::Clamp(3.0f + ActiveBubbleText.Len() * 0.075f, 3.5f, 8.0f);
	if (IsValid(AnimGenMotionAdapter))
	{
		AnimGenMotionAdapter->NotifySpeechActivity(this, Emotion, BubbleDuration);
	}

	if (UWorld* World = GetWorld())
	{
		if (TurnSequence != 0 && !GIsAutomationTesting)
		{
			World->GetTimerManager().SetTimer(
				PendingTurnTTSTimerHandle,
				this,
				&ACB_EGATownNPCCharacter::FlushCoalescedTurnTTS,
				0.06f,
				false);
		}
		else
		{
			World->GetTimerManager().ClearTimer(PendingTurnTTSTimerHandle);
			FlushCoalescedTurnTTS();
		}

		World->GetTimerManager().SetTimer(
			BubbleClearTimerHandle,
			this,
			&ACB_EGATownNPCCharacter::ClearExpiredSpeechBubble,
			BubbleDuration,
			false);
	}
	else
	{
		FlushCoalescedTurnTTS();
	}
}

void ACB_EGATownNPCCharacter::FlushCoalescedTurnTTS()
{
	if (GetNetMode() == NM_DedicatedServer || CoalescedTurnSpeechText.IsEmpty()) return;
	if (!IsValid(TTSAudioComponent) || !IsValid(AgentComponent)) return;

	FEGA_TTSSynthesisRequest TTSReq;
	TTSReq.NPCId = AgentComponent->ResolveEffectiveNPCId();
	TTSReq.SentenceText = CoalescedTurnSpeechText;
	TTSReq.VoiceId = IsValid(AgentComponent->CharacterCard) ? AgentComponent->CharacterCard->VoiceId : TTSReq.NPCId;
	TTSReq.EmotionHint = PendingTurnTTSEmotion;
	TTSReq.SpeechRate = IsValid(AgentComponent->CharacterCard) ? AgentComponent->CharacterCard->VoiceSpeechRate : 1.0f;
	TTSReq.PreferredTier = (AgentComponent->CognitiveLOD == EEGA_CognitiveLOD::LOD0_HeroFocus)
		? EEGA_TTSTier::GatewayOpus
		: EEGA_TTSTier::LocalLightweight;
	TTSAudioComponent->SynthesizeSentenceChunkEx(TTSReq, FEGA_OnTTSSynthesisCompleted());
}

void ACB_EGATownNPCCharacter::HandleEmbodimentUpdated(const FEGA_ReplicatedEmbodimentState& EmbodimentState)
{
	RefreshOverheadWidgetState();

	if (GetNetMode() != NM_DedicatedServer && IsValid(AnimGenMotionAdapter) && EmbodimentState.Gesture != EEGA_GestureIntent::None)
	{
		const bool bUrgentConflictGesture = IsValid(AgentComponent)
			&& AgentComponent->GetCombatEscalationLevel() != EEGA_CombatEscalationLevel::Peaceful
			&& (EmbodimentState.Gesture == EEGA_GestureIntent::PointFinger
				|| EmbodimentState.Gesture == EEGA_GestureIntent::ReachWeapon
				|| EmbodimentState.Gesture == EEGA_GestureIntent::StepBack
				|| EmbodimentState.Gesture == EEGA_GestureIntent::SlamTable);
		AnimGenMotionAdapter->TriggerEmbodimentGesture(this, EmbodimentState.Gesture, EmbodimentState.FaceEmotion, bUrgentConflictGesture);
	}
}

void ACB_EGATownNPCCharacter::HandleMotionStyleUpdated(const FEGA_ReplicatedMotionStyleState& MotionStyleState)
{
	SyncMovementGaitSpeed(MotionStyleState);
	if (HasAuthority() && !bSyncingHeldVisualFromMotionStyle && MotionStyleState.CarriedItemId != LastSyncedCarriedItemId)
	{
		TGuardValue<bool> SyncGuard(bSyncingHeldVisualFromMotionStyle, true);
		LastSyncedCarriedItemId = MotionStyleState.CarriedItemId;
		bShowingTemporaryPropVisual = false;
		SyncHeldItemVisualForActivity(MotionStyleState.CarriedItemId);
	}
	if (HasAuthority()) SyncSimGASFromCoreGASAndEGA();
	RefreshOverheadWidgetState();
}

void ACB_EGATownNPCCharacter::HandlePostureUpdated(EEGA_NPCPosture NewPosture, FName ActiveSmartObjectId)
{
	if (HasAuthority() && NewPosture != EEGA_NPCPosture::Standing)
	{
		if (AEGA_NPCAIController* EGAAC = Cast<AEGA_NPCAIController>(GetController())) EGAAC->StopMovement();
		if (UCharacterMovementComponent* MoveComp = GetCharacterMovement()) MoveComp->StopMovementImmediately();
	}

	if (HasAuthority() && IsValid(HeldItemVisualComponent))
	{
		const bool bInCombat = IsValid(CombatEscalationComponent)
			&& (CombatEscalationComponent->EscalationLevel == EEGA_CombatEscalationLevel::L2_UnarmedBrawl
				|| CombatEscalationComponent->EscalationLevel == EEGA_CombatEscalationLevel::L3_LethalArmed);

		if (NewPosture == EEGA_NPCPosture::Sleeping)
		{
			HeldItemVisualComponent->ClearHeldItem();
			bShowingTemporaryPropVisual = false;
		}
		else if (!bInCombat && (NewPosture == EEGA_NPCPosture::Working || NewPosture == EEGA_NPCPosture::Sitting))
		{
			const bool bHasExplicitCarriedItem = IsValid(AgentComponent)
				&& !AgentComponent->GetReplicatedMotionStyle().CarriedItemId.IsNone();
			if (!bHasExplicitCarriedItem && !ActiveSmartObjectId.IsNone())
			{
				const FGameplayTag PropTag = ResolveHeldItemTagForActivity(ActiveSmartObjectId, SymbolicItemTagAliases);
				if (PropTag.IsValid())
				{
					HeldItemVisualComponent->SetHeldItemTag(PropTag);
					bShowingTemporaryPropVisual = true;
				}
			}
		}
		else if (NewPosture == EEGA_NPCPosture::Standing && bShowingTemporaryPropVisual && !bInCombat)
		{
			HeldItemVisualComponent->ClearHeldItem();
			bShowingTemporaryPropVisual = false;
		}
	}

	if (GetNetMode() != NM_DedicatedServer && IsValid(AnimGenMotionAdapter) && IsValid(AgentComponent))
	{
		AnimGenMotionAdapter->SyncPostureAndSmartObjectMontage(this, AgentComponent->GetReplicatedMotionStyle());
	}
	RefreshOverheadWidgetState();
}

void ACB_EGATownNPCCharacter::HandleDialogueInterrupted(EEGA_InterruptionSeverity Severity, const FString& StimulusSummary)
{
	if (Severity == EEGA_InterruptionSeverity::Crisis)
	{
		ClearExpiredSpeechBubble();
		if (HasAuthority() && IsValid(InteractionMotionComponent) && InteractionMotionComponent->IsMovementLocked())
		{
			InteractionMotionComponent->ForceUnlockAll(TEXT("DialogueCrisisInterrupt"));
		}
		ActiveFurnitureActor.Reset();
		ActiveFurnitureSeatTransform = FTransform::Identity;
		ActiveFurnitureLockReason = NAME_None;
	}
	RefreshOverheadWidgetState();
}

void ACB_EGATownNPCCharacter::HandleCombatEscalationChanged(
	AActor* NPC,
	EEGA_CombatEscalationLevel OldLevel,
	EEGA_CombatEscalationLevel NewLevel,
	AActor* Opponent)
{
	if (NPC != this || bIsPermanentlyDeceased) return;

	const bool bActiveConflict = (NewLevel == EEGA_CombatEscalationLevel::L1_VerbalWarning
		|| NewLevel == EEGA_CombatEscalationLevel::L2_UnarmedBrawl
		|| NewLevel == EEGA_CombatEscalationLevel::L3_LethalArmed);

	bool bUnlockedFurniture = false;
	bool bGazeTargetSet = false;
	bool bAIFocusSet = false;
	FString TriggeredGesture = TEXT("None");
	FString WeaponPropEquipped = TEXT("none");
	FString ChosenAction = TEXT("escalation_noop");

	const bool bFighterRole = IsValid(CombatEscalationComponent)
		? (CombatEscalationComponent->bCanFightLethally || CombatEscalationComponent->bIsTownGuard)
		: (bRoleCanFightLethally || bRoleIsTownGuard);

	if (bActiveConflict)
	{
		if (HasAuthority())
		{
			if (IsValid(InteractionMotionComponent) && InteractionMotionComponent->IsMovementLocked())
			{
				InteractionMotionComponent->ForceUnlockAll(TEXT("CombatEscalation"));
				bUnlockedFurniture = true;
			}
			ActiveFurnitureActor.Reset();
			ActiveFurnitureSeatTransform = FTransform::Identity;
			ActiveFurnitureLockReason = NAME_None;

			if (IsValid(AgentComponent))
			{
				AgentComponent->ReleaseActiveSmartObjectClaim();
				if (AgentComponent->GetReplicatedPosture() != EEGA_NPCPosture::Standing)
				{
					AgentComponent->SetAuthoritativePosture(EEGA_NPCPosture::Standing);
				}
				AgentComponent->ClearActionPlanQueue();
				if (IsValid(Opponent))
				{
					AgentComponent->ReplicatedGazeTargetActor = Opponent;
					bGazeTargetSet = true;
				}
			}
			if (AEGA_NPCAIController* EGAAC = Cast<AEGA_NPCAIController>(GetController()))
			{
				if (IsValid(Opponent))
				{
					EGAAC->SetFocus(Opponent, EAIFocusPriority::Gameplay);
					bAIFocusSet = true;
				}
			}
		}

		if (NewLevel == EEGA_CombatEscalationLevel::L1_VerbalWarning)
		{
			ChosenAction = TEXT("L1_point_and_glare");
			TriggeredGesture = TEXT("PointFinger");
			if (GetNetMode() != NM_DedicatedServer && IsValid(AnimGenMotionAdapter))
			{
				AnimGenMotionAdapter->TriggerEmbodimentGesture(this, EEGA_GestureIntent::PointFinger, EEGA_FaceEmotion::Anger, true);
			}
		}
		else if (NewLevel == EEGA_CombatEscalationLevel::L2_UnarmedBrawl)
		{
			ChosenAction = TEXT("L2_brawl_stance");
			TriggeredGesture = TEXT("SlamTable");
			if (HasAuthority() && IsValid(HeldItemVisualComponent) && bShowingTemporaryPropVisual)
			{
				HeldItemVisualComponent->ClearHeldItem();
				bShowingTemporaryPropVisual = false;
			}
			if (GetNetMode() != NM_DedicatedServer && IsValid(AnimGenMotionAdapter))
			{
				AnimGenMotionAdapter->TriggerEmbodimentGesture(this, EEGA_GestureIntent::SlamTable, EEGA_FaceEmotion::Anger, true);
			}
		}
		else if (NewLevel == EEGA_CombatEscalationLevel::L3_LethalArmed)
		{
			ChosenAction = bFighterRole ? TEXT("L3_draw_weapon") : TEXT("L3_flee_stepback");
			TriggeredGesture = bFighterRole ? TEXT("ReachWeapon") : TEXT("StepBack");
			if (HasAuthority() && IsValid(HeldItemVisualComponent))
			{
				if (bFighterRole)
				{
					const FName WeaponKey = (IsValid(CombatEscalationComponent) ? CombatEscalationComponent->bIsTownGuard : bRoleIsTownGuard)
						? FName(TEXT("guard_weapon"))
						: FName(TEXT("warhammer"));
					const FGameplayTag WeaponTag = ResolveHeldItemTagForActivity(WeaponKey, SymbolicItemTagAliases);
					if (WeaponTag.IsValid())
					{
						HeldItemVisualComponent->SetHeldItemTag(WeaponTag);
						bShowingTemporaryPropVisual = true;
						WeaponPropEquipped = WeaponKey.ToString();
					}
				}
				else if (bShowingTemporaryPropVisual)
				{
					HeldItemVisualComponent->ClearHeldItem();
					bShowingTemporaryPropVisual = false;
				}
			}
			if (GetNetMode() != NM_DedicatedServer && IsValid(AnimGenMotionAdapter))
			{
				AnimGenMotionAdapter->TriggerEmbodimentGesture(
					this,
					bFighterRole ? EEGA_GestureIntent::ReachWeapon : EEGA_GestureIntent::StepBack,
					bFighterRole ? EEGA_FaceEmotion::Anger : EEGA_FaceEmotion::Fear,
					true);
			}
		}
	}
	else if (NewLevel == EEGA_CombatEscalationLevel::Peaceful || NewLevel == EEGA_CombatEscalationLevel::L4_PostCombatSettlement)
	{
		ChosenAction = TEXT("conflict_settled_clear");
		if (HasAuthority())
		{
			if (IsValid(AgentComponent))
			{
				if (AgentComponent->ReplicatedGazeTargetActor == Opponent)
				{
					AgentComponent->ReplicatedGazeTargetActor = nullptr;
				}
				if (NewLevel == EEGA_CombatEscalationLevel::Peaceful)
				{
					AgentComponent->ActiveStateTags.RemoveTag(EGA_Tags::AnimStyle_State_Armed);
					AgentComponent->SetMovementGaitAuthoritative(EEGA_MovementGait::Walk);
					AgentComponent->ApplyAuthoritativeEmbodimentState(
						EEGA_FaceEmotion::Neutral,
						EEGA_MicroLeakEmotion::None,
						EEGA_GestureIntent::None,
						NAME_None);
				}
			}
			if (AEGA_NPCAIController* EGAAC = Cast<AEGA_NPCAIController>(GetController()))
			{
				EGAAC->ClearFocus(EAIFocusPriority::Gameplay);
			}
			if (IsValid(HeldItemVisualComponent) && bShowingTemporaryPropVisual)
			{
				HeldItemVisualComponent->ClearHeldItem();
				bShowingTemporaryPropVisual = false;
			}
			// Restore merchant shop mode and talk prompt when a knocked-out villager wakes back up.
			if (NewLevel == EEGA_CombatEscalationLevel::Peaceful && !bIsPermanentlyDeceased)
			{
				const bool bIsActiveBody = !IsValid(CombatEscalationComponent)
					|| CombatEscalationComponent->IncapacitationState == EEGA_CombatIncapacitationState::Active;
				if (bIsActiveBody)
				{
					if (bEnableMerchantShop && IsValid(NPCInventoryComponent) && !NPCInventoryComponent->IsShopInventory())
					{
						NPCInventoryComponent->SetShopInventoryEnabled(true);
					}
					RefreshPresentationMeta();
				}
			}
		}
		if (GetNetMode() != NM_DedicatedServer)
		{
			if (USkeletalMeshComponent* MeshComp = GetMesh(); IsValid(MeshComp))
			{
				if (UAnimInstance* AnimInst = MeshComp->GetAnimInstance(); IsValid(AnimInst))
				{
					AnimInst->StopSlotAnimation(0.18f, FName(TEXT("DefaultSlot")));
					AnimInst->StopSlotAnimation(0.18f, FName(TEXT("UpperBody")));
				}
			}
			if (IsValid(AnimGenMotionAdapter) && IsValid(AgentComponent))
			{
				AnimGenMotionAdapter->SyncPostureAndSmartObjectMontage(this, AgentComponent->GetReplicatedMotionStyle());
			}
		}
	}

	if (HasAuthority())
	{
		if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(this))
		{
			const UEnum* LevelEnum = StaticEnum<EEGA_CombatEscalationLevel>();
			const FString OldStr = LevelEnum ? LevelEnum->GetNameStringByValue(static_cast<int64>(OldLevel)) : TEXT("Unknown");
			const FString NewStr = LevelEnum ? LevelEnum->GetNameStringByValue(static_cast<int64>(NewLevel)) : TEXT("Unknown");
			const FName EffectiveId = IsValid(AgentComponent) ? AgentComponent->ResolveEffectiveNPCId() : GetFName();
			const FString OpponentName = IsValid(Opponent) ? Opponent->GetName() : TEXT("none");
			const float DistCm = IsValid(Opponent) ? FVector::Dist2D(GetActorLocation(), Opponent->GetActorLocation()) : -1.0f;
			const FString OffenseStr = (IsValid(CombatEscalationComponent) && !CombatEscalationComponent->CurrentOffenseReason.IsNone())
				? CombatEscalationComponent->CurrentOffenseReason.ToString()
				: TEXT("none");

			TMap<FString, FString> Extra;
			Extra.Add(TEXT("old_level"), OldStr);
			Extra.Add(TEXT("new_level"), NewStr);
			Extra.Add(TEXT("distance_cm"), FString::Printf(TEXT("%.1f"), DistCm));
			Extra.Add(TEXT("furniture_unlocked"), bUnlockedFurniture ? TEXT("true") : TEXT("false"));
			Extra.Add(TEXT("gaze_target_set"), bGazeTargetSet ? TEXT("true") : TEXT("false"));
			Extra.Add(TEXT("ai_focus_set"), bAIFocusSet ? TEXT("true") : TEXT("false"));
			Extra.Add(TEXT("gesture"), TriggeredGesture);
			Extra.Add(TEXT("weapon_prop_equipped"), WeaponPropEquipped);
			Extra.Add(TEXT("fighter_role"), bFighterRole ? TEXT("true") : TEXT("false"));

			const FString Reason = FString::Printf(TEXT("%s->%s offense=%s"), *OldStr, *NewStr, *OffenseStr);
			TelemetrySub->EmitGameplayDecisionEvent(
				EffectiveId,
				TEXT("conflict_physical_reaction"),
				ChosenAction,
				OpponentName,
				Reason,
				Extra);
		}
	}

	RefreshOverheadWidgetState();
}

void ACB_EGATownNPCCharacter::HandleNPCIncapacitated(
	AActor* NPC,
	EEGA_CombatIncapacitationState NewState,
	AActor* InInstigator)
{
	if (NPC != this) return;

	if (NewState == EEGA_CombatIncapacitationState::PermanentlyDead)
	{
		bIsPermanentlyDeceased = true;
		if (IsValid(HeldItemVisualComponent)) HeldItemVisualComponent->ClearHeldItem();
		bShowingTemporaryPropVisual = false;
		if (HasAuthority() && IsValid(InteractionMotionComponent) && InteractionMotionComponent->IsMovementLocked())
		{
			InteractionMotionComponent->ForceUnlockAll(TEXT("PermanentlyDead"));
		}
		ActiveFurnitureActor.Reset();
		ActiveFurnitureSeatTransform = FTransform::Identity;
		ActiveFurnitureLockReason = NAME_None;
		if (HasAuthority() && IsValid(AgentComponent))
		{
			AgentComponent->ReleaseActiveSmartObjectClaim();
			AgentComponent->SetAuthoritativePosture(EEGA_NPCPosture::Standing);
			AgentComponent->ClearActionPlanQueue();
		}
		if (HasAuthority() && IsValid(NPCInventoryComponent))
		{
			NPCInventoryComponent->SetShopInventoryEnabled(false);
			NPCInventoryComponent->SetAllowExternalInteraction(true);
			NPCInventoryComponent->SetInteractionPermissions(true, true, true);
			NPCInventoryComponent->SetMaxInteractionDistance(450.0f);
			NPCInventoryComponent->SetRequireInteractionLineOfSight(false);
		}
		if (GetNetMode() != NM_DedicatedServer && IsValid(AnimGenMotionAdapter) && IsValid(AgentComponent))
		{
			AnimGenMotionAdapter->SyncPostureAndSmartObjectMontage(this, AgentComponent->GetReplicatedMotionStyle());
		}
		// KCD2-style corpse looting: keep InteractionSphere + DialogueInteractable active and track ragdoll pelvis.
		if (IsValid(InteractionSphere))
		{
			InteractionSphere->SetSphereRadius(180.0f);
			InteractionSphere->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
			InteractionSphere->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);
		}
		if (HasAuthority() && IsValid(DialogueInteractable))
		{
			DialogueInteractable->SetDialogueOccupancyAuthority(false, nullptr);
			DialogueInteractable->SetInteractionActiveAuthority(true);
		}
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().SetTimer(
				CorpseInteractionSyncTimerHandle,
				this,
				&ACB_EGATownNPCCharacter::SyncCorpseInteractionSphereToRagdoll,
				0.35f,
				true);
		}
		ClearExpiredSpeechBubble();
		RefreshPresentationMeta();
		ForceNetUpdate();
		return;
	}

	if (NewState == EEGA_CombatIncapacitationState::KnockedOut)
	{
		if (IsValid(HeldItemVisualComponent)) HeldItemVisualComponent->ClearHeldItem();
		bShowingTemporaryPropVisual = false;
		if (HasAuthority() && IsValid(InteractionMotionComponent) && InteractionMotionComponent->IsMovementLocked())
		{
			InteractionMotionComponent->ForceUnlockAll(TEXT("KnockedOut"));
		}
		ActiveFurnitureActor.Reset();
		ActiveFurnitureSeatTransform = FTransform::Identity;
		ActiveFurnitureLockReason = NAME_None;
		if (HasAuthority() && IsValid(AgentComponent))
		{
			AgentComponent->ReleaseActiveSmartObjectClaim();
			AgentComponent->SetAuthoritativePosture(EEGA_NPCPosture::Standing);
			AgentComponent->ClearActionPlanQueue();
		}
		if (HasAuthority() && IsValid(NPCInventoryComponent))
		{
			NPCInventoryComponent->SetShopInventoryEnabled(false);
			NPCInventoryComponent->SetAllowExternalInteraction(true);
			NPCInventoryComponent->SetInteractionPermissions(true, true, true);
			NPCInventoryComponent->SetMaxInteractionDistance(450.0f);
			NPCInventoryComponent->SetRequireInteractionLineOfSight(false);
		}
		if (HasAuthority() && IsValid(DialogueInteractable))
		{
			DialogueInteractable->SetDialogueOccupancyAuthority(false, nullptr);
			DialogueInteractable->SetInteractionActiveAuthority(true);
		}
		if (GetNetMode() != NM_DedicatedServer && IsValid(AnimGenMotionAdapter) && IsValid(AgentComponent))
		{
			AnimGenMotionAdapter->SyncPostureAndSmartObjectMontage(this, AgentComponent->GetReplicatedMotionStyle());
		}
		ClearExpiredSpeechBubble();
		RefreshPresentationMeta();
		ForceNetUpdate();
		return;
	}

	RefreshOverheadWidgetState();
}

void ACB_EGATownNPCCharacter::SyncCorpseInteractionSphereToRagdoll()
{
	if (!IsValid(InteractionSphere)) return;
	if (!bIsPermanentlyDeceased)
	{
		if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(CorpseInteractionSyncTimerHandle);
		return;
	}

	const USkeletalMeshComponent* MeshComp = GetMesh();
	if (!IsValid(MeshComp)) return;

	FVector TargetWorldLoc = FVector::ZeroVector;
	if (MeshComp->GetBoneIndex(FName(TEXT("pelvis"))) != INDEX_NONE)
	{
		TargetWorldLoc = MeshComp->GetBoneLocation(FName(TEXT("pelvis")));
	}
	else if (MeshComp->GetBoneIndex(FName(TEXT("hips"))) != INDEX_NONE)
	{
		TargetWorldLoc = MeshComp->GetBoneLocation(FName(TEXT("hips")));
	}
	else if (MeshComp->GetBoneIndex(FName(TEXT("spine_01"))) != INDEX_NONE)
	{
		TargetWorldLoc = MeshComp->GetBoneLocation(FName(TEXT("spine_01")));
	}
	if (TargetWorldLoc.IsNearlyZero()) TargetWorldLoc = MeshComp->Bounds.Origin;
	if (TargetWorldLoc.IsNearlyZero()) TargetWorldLoc = GetActorLocation();

	InteractionSphere->SetWorldLocation(TargetWorldLoc + FVector(0.0f, 0.0f, 25.0f));
}

bool ACB_EGATownNPCCharacter::LootCorpseOrUnconsciousBody(
	AActor* LooterActor,
	int32& OutLootedCoins,
	bool& OutWitnessedCrime)
{
	OutLootedCoins = 0;
	OutWitnessedCrime = false;
	if (!HasAuthority() || !IsValid(LooterActor)) return false;

	const EEGA_CombatIncapacitationState IncapState = bIsPermanentlyDeceased
		? EEGA_CombatIncapacitationState::PermanentlyDead
		: (IsValid(CombatEscalationComponent)
			? CombatEscalationComponent->IncapacitationState
			: (IsValid(AgentComponent) ? AgentComponent->GetIncapacitationState() : EEGA_CombatIncapacitationState::Active));
	if (IncapState == EEGA_CombatIncapacitationState::Active) return false;

	APlayerController* PC = Cast<APlayerController>(LooterActor);
	if (!IsValid(PC))
	{
		if (const APawn* LooterPawn = Cast<APawn>(LooterActor)) PC = Cast<APlayerController>(LooterPawn->GetController());
	}
	AActor* EffectiveLooter = (IsValid(PC) && IsValid(PC->GetPawn()))
		? static_cast<AActor*>(PC->GetPawn())
		: LooterActor;

	// Ensure dead/KO merchant is strictly in free container mode (0g transfer), never a paid shop.
	if (IsValid(NPCInventoryComponent))
	{
		if (NPCInventoryComponent->IsShopInventory()) NPCInventoryComponent->SetShopInventoryEnabled(false);
		NPCInventoryComponent->SetAllowExternalInteraction(true);
		NPCInventoryComponent->SetInteractionPermissions(true, true, true);
		NPCInventoryComponent->SetMaxInteractionDistance(450.0f);
		NPCInventoryComponent->SetRequireInteractionLineOfSight(false);
	}

	UNI_InventoryBaseComponent* PlayerMainInv = IsValid(PC) ? UNI_InventoryStatics::GetInventoryComponent(PC) : nullptr;
	if (!IsValid(PlayerMainInv)) PlayerMainInv = UNI_InventoryStatics::ResolveAutoResolveTargetFor(EffectiveLooter);

	// 1. Loot carried gold coins directly into player's NI wallet (0 conjuration; Charter #10 parity: living KnockedOut capped at 40%, PermanentlyDead allows 100%).
	const bool bIsPermanentlyDead = (IncapState == EEGA_CombatIncapacitationState::PermanentlyDead);
	if (IsValid(NPCInventoryComponent) && IsValid(PlayerMainInv))
	{
		const int32 CorpseCoins = FMath::Max(0, NPCInventoryComponent->GetMoney());
		const int32 MaxLootableCoins = bIsPermanentlyDead
			? CorpseCoins
			: FMath::FloorToInt(static_cast<float>(CorpseCoins) * 0.40f);
		if (MaxLootableCoins > 0 && NPCInventoryComponent->ConsumeMoney(MaxLootableCoins))
		{
			PlayerMainInv->AddMoney(MaxLootableCoins);
			OutLootedCoins = MaxLootableCoins;
			if (IsValid(AgentComponent))
			{
				AgentComponent->VitalNeeds.GoldCoins = FMath::Max(0, NPCInventoryComponent->GetMoney());
			}
			if (ICB_PlayerBridgeInterface* BridgePC = Cast<ICB_PlayerBridgeInterface>(PC))
			{
				BridgePC->ReceiveBridgeInfoMessage(bIsPermanentlyDead
					? FText::Format(
						NSLOCTEXT("OakhavenTown", "LootCorpseCoinsToast", "从 {0} 身上搜刮了 {1} 金币"),
						GetEffectiveDisplayTitle(),
						FText::AsNumber(OutLootedCoins))
					: FText::Format(
						NSLOCTEXT("OakhavenTown", "LootUnconsciousCoinsToast", "从昏迷的 {0} 身上搜刮了 {1} 金币（昏迷搜身单次上限40%）"),
						GetEffectiveDisplayTitle(),
						FText::AsNumber(OutLootedCoins)));
			}
		}
	}

	// 2. Open free NI chest/container transfer UI so player can drag/quick-transfer items at 0g.
	bool bOpenedContainer = false;
	if (IsValid(PlayerMainInv) && IsValid(NPCInventoryComponent))
	{
		bOpenedContainer = PlayerMainInv->TryBeginInventoryInteraction(this);
	}

	// 3. Check awake living witnesses for corpse-looting / unconscious pickpocketing crime detection.
	const FVector LootLoc = IsValid(InteractionSphere) ? InteractionSphere->GetComponentLocation() : GetActorLocation();
	const FName CrimeReason = (IncapState == EEGA_CombatIncapacitationState::PermanentlyDead)
		? FName(TEXT("CorpseLooting"))
		: FName(TEXT("PickpocketUnconscious"));
	if (UWorld* World = GetWorld())
	{
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			AActor* Candidate = *It;
			if (!IsValid(Candidate) || Candidate == this || Candidate == EffectiveLooter || Candidate == PC) continue;

			UCB_EGACombatEscalationComponent* WitnessEsc = Candidate->FindComponentByClass<UCB_EGACombatEscalationComponent>();
			if (!IsValid(WitnessEsc) || WitnessEsc->IncapacitationState != EEGA_CombatIncapacitationState::Active) continue;

			const UEGA_AgentComponent* WitnessAgent = Candidate->FindComponentByClass<UEGA_AgentComponent>();
			if (IsValid(WitnessAgent) && WitnessAgent->ReplicatedPosture == EEGA_NPCPosture::Sleeping) continue;

			if (!UCB_EGACombatEscalationComponent::CanActorWitnessTheft(Candidate, EffectiveLooter, LootLoc, 1400.0f)) continue;

			OutWitnessedCrime = true;
			WitnessEsc->NotifyWitnessedTheft(
				EffectiveLooter,
				CrimeReason,
				FMath::Max(25, OutLootedCoins),
				LootLoc,
				false);
		}
	}

	// 4. Emit Section [9] corpse-loot telemetry.
	if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(this))
	{
		const FName CorpseNPCId = IsValid(AgentComponent) ? AgentComponent->ResolveEffectiveNPCId() : GetFName();
		TMap<FString, FString> Extra;
		Extra.Add(TEXT("incap_state"), IncapState == EEGA_CombatIncapacitationState::PermanentlyDead ? TEXT("PermanentlyDead") : TEXT("KnockedOut"));
		Extra.Add(TEXT("container_opened"), bOpenedContainer ? TEXT("true") : TEXT("false"));
		Extra.Add(TEXT("shop_mode_active"), (IsValid(NPCInventoryComponent) && NPCInventoryComponent->IsShopInventory()) ? TEXT("true") : TEXT("false"));
		TelemetrySub->EmitGameplayCorpseLootEvent(
			CorpseNPCId,
			CorpseNPCId,
			OutLootedCoins,
			0,
			OutWitnessedCrime,
			FString::Printf(TEXT("Looted %s (%dg coins, container=%d, witnessed=%d)"),
				*CorpseNPCId.ToString(),
				OutLootedCoins,
				bOpenedContainer ? 1 : 0,
				OutWitnessedCrime ? 1 : 0),
			Extra);
	}

	return bOpenedContainer || OutLootedCoins > 0 || IsValid(NPCInventoryComponent);
}

void ACB_EGATownNPCCharacter::TickNavigationStuckWatchdog()
{
	if (!HasAuthority() || bIsPermanentlyDeceased) return;

	const FVector CurLoc = GetActorLocation();
	if (GetNetMode() == NM_DedicatedServer && IsValid(AgentComponent))
	{
		const float SpeedSq2D = GetVelocity().SizeSquared2D();
		if (SpeedSq2D > FMath::Square(25.0f) && AgentComponent->ReplicatedPosture != EEGA_NPCPosture::Standing)
		{
			if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(this))
			{
				const UEnum* PostureEnum = StaticEnum<EEGA_NPCPosture>();
				const FString PostureStr = PostureEnum
					? PostureEnum->GetNameStringByValue(static_cast<int64>(AgentComponent->ReplicatedPosture))
					: TEXT("NonStanding");
				TMap<FString, FString> Extra;
				Extra.Add(TEXT("speed_2d_cm_s"), FString::Printf(TEXT("%.1f"), FMath::Sqrt(SpeedSq2D)));
				Extra.Add(TEXT("posture"), PostureStr);
				Extra.Add(TEXT("smart_object_id"), AgentComponent->ReplicatedActiveSmartObjectId.ToString());
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("posture_while_moving"),
					AgentComponent->ResolveEffectiveNPCId(),
					FString::Printf(TEXT("DedicatedServer moving %.1f cm/s while posture=%s"), FMath::Sqrt(SpeedSq2D), *PostureStr),
					Extra);
			}
		}
	}

	AEGA_NPCAIController* EGAAC = Cast<AEGA_NPCAIController>(GetController());
	UPathFollowingComponent* PathComp = IsValid(EGAAC) ? EGAAC->GetPathFollowingComponent() : nullptr;
	if (!IsValid(PathComp) || PathComp->GetStatus() != EPathFollowingStatus::Moving)
	{
		NavStuckAnchorLocation = CurLoc;
		NavStuckAccumSeconds = 0.0f;
		NavStuckReportCooldownSec = 0.0f;
		return;
	}

	if (NavStuckAnchorLocation.IsNearlyZero())
	{
		NavStuckAnchorLocation = CurLoc;
		return;
	}

	const float MovedCm = FVector::Dist2D(CurLoc, NavStuckAnchorLocation);
	if (MovedCm >= 15.0f)
	{
		NavStuckAnchorLocation = CurLoc;
		NavStuckAccumSeconds = 0.0f;
		NavStuckReportCooldownSec = 0.0f;
		return;
	}

	NavStuckAccumSeconds += 1.0f;
	if (NavStuckReportCooldownSec > 0.0f) NavStuckReportCooldownSec = FMath::Max(0.0f, NavStuckReportCooldownSec - 1.0f);
	if (NavStuckAccumSeconds < 4.0f || NavStuckReportCooldownSec > 0.0f) return;

	NavStuckReportCooldownSec = 8.0f;

	UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(this);
	if (!IsValid(TelemetrySub)) return;

	const FVector GoalLoc = PathComp->GetCurrentTargetLocation();
	const AActor* GoalActor = PathComp->GetMoveGoal();
	const float DistToGoalCm = FVector::Dist2D(CurLoc, GoalLoc);

	FString TargetObjectId = TEXT("MoveLocation");
	if (IsValid(GoalActor))
	{
		if (const UEGA_SmartObjectAffordanceComponent* GoalAff = GoalActor->FindComponentByClass<UEGA_SmartObjectAffordanceComponent>())
		{
			TargetObjectId = !GoalAff->ObjectId.IsNone() ? GoalAff->ObjectId.ToString() : GoalActor->GetName();
		}
		else
		{
			TargetObjectId = GoalActor->GetName();
		}
	}
	else if (IsValid(AgentComponent) && !AgentComponent->ReplicatedActiveActionPlanName.IsNone())
	{
		TargetObjectId = AgentComponent->ReplicatedActiveActionPlanName.ToString();
	}

	const bool bIsIndoorTarget = TargetObjectId.Contains(TEXT("Bed_"), ESearchCase::IgnoreCase)
		|| TargetObjectId.Contains(TEXT("Table_Home"), ESearchCase::IgnoreCase)
		|| TargetObjectId.Contains(TEXT("Chair_Home"), ESearchCase::IgnoreCase)
		|| TargetObjectId.Contains(TEXT("Door_"), ESearchCase::IgnoreCase)
		|| TargetObjectId.Contains(TEXT("House_"), ESearchCase::IgnoreCase)
		|| TargetObjectId.Contains(TEXT("Cottage"), ESearchCase::IgnoreCase)
		|| TargetObjectId.Contains(TEXT("Chest_"), ESearchCase::IgnoreCase)
		|| TargetObjectId.Contains(TEXT("Wardrobe_"), ESearchCase::IgnoreCase);

	FString NearbyDoorDesc = TEXT("none");
	FString NearestBlockerDesc = TEXT("none");
	float BestDoorDist = 99999.0f;
	float BestBlockerDist = 99999.0f;

	if (UWorld* World = GetWorld())
	{
		TArray<FOverlapResult> Overlaps;
		FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(CB_NPCNavStuckWatchdog), false, this);
		if (World->OverlapMultiByObjectType(
			Overlaps,
			CurLoc,
			FQuat::Identity,
			FCollisionObjectQueryParams::AllObjects,
			FCollisionShape::MakeSphere(180.0f),
			QueryParams))
		{
			for (const FOverlapResult& Overlap : Overlaps)
			{
				const AActor* Other = Overlap.GetActor();
				if (!IsValid(Other) || Other == this) continue;

				const FString OtherName = Other->GetName();
				if (OtherName.Contains(TEXT("Floor"), ESearchCase::IgnoreCase) || OtherName.Contains(TEXT("Landscape"), ESearchCase::IgnoreCase)) continue;

				const float OtherDist = FVector::Dist2D(CurLoc, Other->GetActorLocation());
				const UEGA_SmartObjectAffordanceComponent* OtherAff = Other->FindComponentByClass<UEGA_SmartObjectAffordanceComponent>();
				const bool bLooksLikeDoor = OtherName.Contains(TEXT("Door"), ESearchCase::IgnoreCase)
					|| (IsValid(OtherAff) && OtherAff->ObjectId.ToString().Contains(TEXT("Door"), ESearchCase::IgnoreCase));

				if (bLooksLikeDoor && OtherDist < BestDoorDist)
				{
					BestDoorDist = OtherDist;
					const FString DoorId = (IsValid(OtherAff) && !OtherAff->ObjectId.IsNone()) ? OtherAff->ObjectId.ToString() : OtherName;
					const bool bDoorOpen = IsValid(OtherAff) ? OtherAff->bIsOpen : false;
					const bool bDoorLocked = IsValid(OtherAff) ? OtherAff->bIsLocked : false;
					NearbyDoorDesc = FString::Printf(TEXT("%s(open=%s,locked=%s,dist=%.0f)"),
						*DoorId,
						bDoorOpen ? TEXT("true") : TEXT("false"),
						bDoorLocked ? TEXT("true") : TEXT("false"),
						OtherDist);
				}
				else if (OtherDist < BestBlockerDist)
				{
					BestBlockerDist = OtherDist;
					const FString BlockerLabel = (IsValid(OtherAff) && !OtherAff->ObjectId.IsNone()) ? OtherAff->ObjectId.ToString() : OtherName;
					NearestBlockerDesc = FString::Printf(TEXT("%s(dist=%.0f)"), *BlockerLabel, OtherDist);
				}
			}
		}
	}

	const bool bMoveLocked = IsValid(InteractionMotionComponent) && InteractionMotionComponent->IsMovementLocked();
	const UEnum* PostureEnum = StaticEnum<EEGA_NPCPosture>();
	const FString PostureStr = (IsValid(AgentComponent) && PostureEnum)
		? PostureEnum->GetNameStringByValue(static_cast<int64>(AgentComponent->ReplicatedPosture))
		: TEXT("Standing");
	const FString PlanStr = (IsValid(AgentComponent) && !AgentComponent->ReplicatedActiveActionPlanName.IsNone())
		? AgentComponent->ReplicatedActiveActionPlanName.ToString()
		: TEXT("none");

	const FString Detail = FString::Printf(
		TEXT("stuck=%.0fs moved=%.1fcm loc=(%.0f,%.0f,%.0f) goal=(%.0f,%.0f,%.0f) door=%s blocker=%s move_locked=%s posture=%s plan=%s"),
		NavStuckAccumSeconds,
		MovedCm,
		CurLoc.X, CurLoc.Y, CurLoc.Z,
		GoalLoc.X, GoalLoc.Y, GoalLoc.Z,
		*NearbyDoorDesc,
		*NearestBlockerDesc,
		bMoveLocked ? TEXT("true") : TEXT("false"),
		*PostureStr,
		*PlanStr);

	const FName EffectiveId = IsValid(AgentComponent) ? AgentComponent->ResolveEffectiveNPCId() : GetFName();
	TelemetrySub->EmitGameplayNavEvent(EffectiveId, TEXT("move_stuck"), TargetObjectId, bIsIndoorTarget, DistToGoalCm, Detail);
}

void ACB_EGATownNPCCharacter::SyncSimGASFromCoreGASAndEGA()
{
	if (!HasAuthority() || !IsValid(SimGASComponent)) return;

	USGAS_NPCComponent::FScopedBatchUpdate BatchScope(SimGASComponent->bIsBatchUpdating);

	if (IsValid(VitalSet))
	{
		const float MaxHP = FMath::Max(1.0f, VitalSet->GetMaxHealth());
		const float HealthPct = FMath::Clamp(VitalSet->GetHealth() / MaxHP, 0.0f, 1.0f);
		SimGASComponent->SetStat(ESGAS_Stat::Health, static_cast<uint8>(FMath::RoundToInt(HealthPct * 100.0f)));
	}

	if (IsValid(AgentComponent))
	{
		const FEGA_NPCVitalNeeds& Needs = AgentComponent->VitalNeeds;
		SimGASComponent->SetStat(ESGAS_Stat::Hunger, static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(Needs.Hunger01 * 100.0f), 0, 100)));
		SimGASComponent->SetStat(ESGAS_Stat::Energy, static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(Needs.Energy01 * 100.0f), 0, 100)));
		SimGASComponent->SetStat(ESGAS_Stat::Fatigue, static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(Needs.Fatigue01 * 100.0f), 0, 100)));
		SimGASComponent->SetStat(ESGAS_Stat::Sociability, static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(Needs.Social01 * 100.0f), 0, 100)));
	}

	if (IsValid(NPCInventoryComponent))
	{
		const int32 RawCoins = FMath::Max(0, NPCInventoryComponent->GetMoney());
		if (IsValid(AgentComponent)) AgentComponent->VitalNeeds.GoldCoins = RawCoins;
		const int32 Coins = FMath::Clamp(RawCoins, 0, 255);
		SimGASComponent->SetStat(ESGAS_Stat::Money, static_cast<uint8>(Coins));
	}
}

FString ACB_EGATownNPCCharacter::FormatSelfEmbodiedStateForPrompt(const AActor* Interlocutor) const
{
	const float HP = IsValid(VitalSet) ? VitalSet->GetHealth() : InitialMaxHealth;
	const float MaxHP = IsValid(VitalSet) ? FMath::Max(1.0f, VitalSet->GetMaxHealth()) : InitialMaxHealth;
	const float HPRatio = FMath::Clamp(HP / MaxHP, 0.0f, 1.0f);

	const EEGA_CombatIncapacitationState IncapState = IsValid(CombatEscalationComponent)
		? CombatEscalationComponent->IncapacitationState
		: EEGA_CombatIncapacitationState::Active;

	FString InjuryTier = TEXT("健康");
	if (bIsPermanentlyDeceased || IncapState == EEGA_CombatIncapacitationState::PermanentlyDead) InjuryTier = TEXT("已故");
	else if (IncapState == EEGA_CombatIncapacitationState::KnockedOut) InjuryTier = TEXT("昏迷倒地");
	else if (HPRatio < 0.25f) InjuryTier = TEXT("濒危重伤");
	else if (HPRatio < 0.50f) InjuryTier = TEXT("重伤流血");
	else if (HPRatio < 0.85f) InjuryTier = TEXT("轻伤挂彩");

	const float Stamina = IsValid(ResourceSet) ? ResourceSet->GetStamina() : InitialMaxStamina;
	const float MaxStamina = IsValid(ResourceSet) ? FMath::Max(1.0f, ResourceSet->GetMaxStamina()) : InitialMaxStamina;
	const float AttackPower = IsValid(CombatSet) ? CombatSet->GetAttackPower() : 14.0f;
	const float ArmorDefense = IsValid(CombatSet) ? CombatSet->GetArmor() : 0.0f;

	int32 HungerPct = 30;
	int32 EnergyPct = 80;
	int32 FatiguePct = 20;
	int32 SocialPct = 60;
	if (IsValid(AgentComponent))
	{
		HungerPct = FMath::Clamp(FMath::RoundToInt(AgentComponent->VitalNeeds.Hunger01 * 100.0f), 0, 100);
		EnergyPct = FMath::Clamp(FMath::RoundToInt(AgentComponent->VitalNeeds.Energy01 * 100.0f), 0, 100);
		FatiguePct = FMath::Clamp(FMath::RoundToInt(AgentComponent->VitalNeeds.Fatigue01 * 100.0f), 0, 100);
		SocialPct = FMath::Clamp(FMath::RoundToInt(AgentComponent->VitalNeeds.Social01 * 100.0f), 0, 100);
	}

	FString SimGASDesc = TEXT("未挂载");
	if (IsValid(SimGASComponent))
	{
		const UEnum* SimLODEnum = StaticEnum<ESGAS_SimLOD>();
		const FString SimLODStr = SimLODEnum
			? SimLODEnum->GetNameStringByValue(static_cast<int64>(SimGASComponent->GetSimLOD()))
			: TEXT("LOD0");
		FGameplayTagContainer SimTags;
		SimGASComponent->GetOwnedTagsContainer(SimTags);
		const FString SimTagStr = SimTags.IsEmpty() ? TEXT("无") : SimTags.ToStringSimple();
		SimGASDesc = FString::Printf(
			TEXT("LOD=%s, HealthByte=%u, Registered=%s, ActiveTags=[%s]"),
			*SimLODStr,
			SimGASComponent->GetStat(ESGAS_Stat::Health),
			SimGASComponent->RegisteredBucketIndex != INDEX_NONE ? TEXT("true") : TEXT("false"),
			*SimTagStr);
	}

	const int32 GoldCoins = IsValid(NPCInventoryComponent)
		? NPCInventoryComponent->GetMoney()
		: (IsValid(AgentComponent) ? AgentComponent->VitalNeeds.GoldCoins : InitialMoneyCoins);

	FString WeaponOrCarried = TEXT("徒手/空手");
	if (IsValid(CombatComponent) && IsValid(CombatComponent->GetWeaponDefinition()))
	{
		const UCCB_WeaponDefinition* Wep = CombatComponent->GetWeaponDefinition();
		const FString WepName = !Wep->DisplayName.IsEmpty() ? Wep->DisplayName.ToString() : Wep->GetName();
		if (!Wep->WeaponTag.MatchesTag(CCB_Tags::Weapon_Unarmed) && !WepName.Contains(TEXT("Unarmed"), ESearchCase::IgnoreCase))
		{
			WeaponOrCarried = WepName;
		}
	}
	if (IsValid(AgentComponent) && !AgentComponent->GetReplicatedMotionStyle().CarriedItemId.IsNone())
	{
		WeaponOrCarried = FString::Printf(TEXT("%s (手持物:%s)"), *WeaponOrCarried, *AgentComponent->GetReplicatedMotionStyle().CarriedItemId.ToString());
	}

	FString PostureStr = TEXT("Standing");
	FString LocationStr = InitialLocationTag.IsValid() ? InitialLocationTag.ToString() : TEXT("EGA.Location.TownSquare");
	FString ActiveSOStr = TEXT("无");
	if (IsValid(AgentComponent))
	{
		const UEnum* PostureEnum = StaticEnum<EEGA_NPCPosture>();
		if (PostureEnum) PostureStr = PostureEnum->GetNameStringByValue(static_cast<int64>(AgentComponent->ReplicatedPosture));
		if (AgentComponent->CurrentLocationTag.IsValid()) LocationStr = AgentComponent->CurrentLocationTag.ToString();
		if (!AgentComponent->ReplicatedActiveSmartObjectId.IsNone()) ActiveSOStr = AgentComponent->ReplicatedActiveSmartObjectId.ToString();
	}

	FString WeatherPhaseDesc = TEXT("晴朗 15°C");
	if (UWorld* World = GetWorld())
	{
		if (UUDSC_ControlSubsystem* ControlSub = World->GetSubsystem<UUDSC_ControlSubsystem>())
		{
			if (const UUDSC_TimeWeatherComponent* TimeComp = ControlSub->GetTimeWeatherComponent())
			{
				const FUDSC_TimeWeatherState& TW = TimeComp->GetState();
				const int32 Hour = UUDSC_TimeWeatherComponent::TimeOfDayToHour(TW.TimeOfDay);
				const FString PhaseStr = (Hour >= 21 || Hour < 6) ? TEXT("夜晚睡眠")
					: (Hour < 9 ? TEXT("清晨") : (Hour < 12 ? TEXT("上午工作") : (Hour < 14 ? TEXT("午间用餐") : (Hour < 18 ? TEXT("下午事务") : TEXT("傍晚休闲")))));
				WeatherPhaseDesc = FString::Printf(
					TEXT("Day%d %02d:00(%s) 天气=%s 气温=%.0f°C"),
					FMath::Max(1, TW.TotalDaysAdvanced + 1),
					Hour,
					*PhaseStr,
					*TW.WeatherPresetId.ToString(),
					TW.CurrentTemperatureCelsius);
			}
		}
	}

	const EEGA_CombatEscalationLevel EscLevel = IsValid(CombatEscalationComponent)
		? CombatEscalationComponent->EscalationLevel
		: (IsValid(AgentComponent) ? AgentComponent->GetCombatEscalationLevel() : EEGA_CombatEscalationLevel::Peaceful);
	const UEnum* EscEnum = StaticEnum<EEGA_CombatEscalationLevel>();
	const FString EscStr = EscEnum ? EscEnum->GetNameStringByValue(static_cast<int64>(EscLevel)) : TEXT("Peaceful");

	FString InterlocutorDistStr;
	if (IsValid(Interlocutor))
	{
		InterlocutorDistStr = FString::Printf(TEXT(" | 距对话者=%.0fcm"), FVector::Dist2D(GetActorLocation(), Interlocutor->GetActorLocation()));
	}

	return FString::Printf(
		TEXT("[SELF_EMBODIED_STATE]\n")
		TEXT("- 生命与伤势: HP=%.0f/%.0f (%s) | 体力=%.0f/%.0f | 攻击力=%.0f | 护甲防御=%.0f\n")
		TEXT("- 生理需求: 饥饿=%d%% | 精力=%d%% | 疲劳=%d%% | 社交=%d%% | 随身金币=%dg\n")
		TEXT("- SimGAS状态: %s\n")
		TEXT("- 姿态与装备: 姿态=%s (工位/家具=%s) | 装备=%s | 区域=%s%s\n")
		TEXT("- 环境与冲突: %s | 冲突警戒=%s"),
		HP, MaxHP, *InjuryTier, Stamina, MaxStamina, AttackPower, ArmorDefense,
		HungerPct, EnergyPct, FatiguePct, SocialPct, GoldCoins,
		*SimGASDesc,
		*PostureStr, *ActiveSOStr, *WeaponOrCarried, *LocationStr, *InterlocutorDistStr,
		*WeatherPhaseDesc, *EscStr);
}

void ACB_EGATownNPCCharacter::ConfigureMerchantShopAndBackroom()
{
	if (!HasAuthority() || !IsValid(NPCInventoryComponent)) return;
	if (!bEnableMerchantShop) return;

	NPCInventoryComponent->SetShopInventoryEnabled(true);
	NPCInventoryComponent->SetAllowExternalInteraction(true);
	NPCInventoryComponent->SetShopRules(
		/*bCanSellToPlayers=*/true,
		/*bCanBuyFromPlayers=*/true,
		/*bHasInfiniteStock=*/false,
		/*bStoresPurchasedItems=*/true,
		/*bRequiresMoneyToBuyFromPlayers=*/true);

	if (!bBackroomSeeded && !BackroomSeedItems.IsEmpty())
	{
		bool bAddedAny = false;
		for (const FCB_TownNPCBackroomItemSeed& Seed : BackroomSeedItems)
		{
			if (!Seed.ItemTag.IsValid() || Seed.Quantity <= 0) continue;
			if (NPCInventoryComponent->AddBackroomItem(Seed.ItemTag, Seed.Quantity, Seed.CustomBuyPriceCoins))
			{
				bAddedAny = true;
			}
		}
		if (bAddedAny) bBackroomSeeded = true;
	}
}

bool ACB_EGATownNPCCharacter::BuildPublicShopCatalog(TArray<FEGA_PublicShopCatalogEntry>& OutCatalog) const
{
	if (bIsPermanentlyDeceased || !bEnableMerchantShop) return false;
	if (!IsValid(NPCInventoryComponent) || !NPCInventoryComponent->IsShopInventory()) return false;

	const bool bInfinite = NPCInventoryComponent->DoesShopHaveInfiniteStock();
	TMap<FName, int32> IndexByItemId;
	for (int32 ExistingIdx = 0; ExistingIdx < OutCatalog.Num(); ++ExistingIdx)
	{
		if (!OutCatalog[ExistingIdx].ItemId.IsNone()) IndexByItemId.Add(OutCatalog[ExistingIdx].ItemId, ExistingIdx);
	}

	auto UpsertEntry = [&](FName ItemId, const FString& DisplayName, int32 Qty, int32 UnitPrice)
	{
		if (ItemId.IsNone() || (Qty <= 0 && !bInfinite)) return;
		if (int32* FoundIdx = IndexByItemId.Find(ItemId))
		{
			FEGA_PublicShopCatalogEntry& Existing = OutCatalog[*FoundIdx];
			Existing.AvailableStock = FMath::Max(Existing.AvailableStock, Qty);
			if (UnitPrice > 0) Existing.UnitPriceCoins = UnitPrice;
			Existing.bInfiniteStock = Existing.bInfiniteStock || bInfinite;
			if (Existing.DisplayName.IsEmpty() && !DisplayName.IsEmpty()) Existing.DisplayName = DisplayName;
			return;
		}

		FEGA_PublicShopCatalogEntry Entry;
		Entry.ItemId = ItemId;
		Entry.DisplayName = DisplayName.IsEmpty() ? ItemId.ToString() : DisplayName;
		Entry.AvailableStock = FMath::Max(0, Qty);
		Entry.UnitPriceCoins = FMath::Max(1, UnitPrice);
		Entry.bInfiniteStock = bInfinite;
		IndexByItemId.Add(ItemId, OutCatalog.Add(Entry));
	};

	// Front-of-house Itemized NI items ONLY (BackroomStockItems is intentionally excluded from public catalog!).
	for (const UNI_InventoryItem* Item : NPCInventoryComponent->GetAllInventoryItems())
	{
		if (!IsValid(Item)) continue;
		const int32 Qty = Item->GetTotalStackCount();
		if (Qty <= 0 && !bInfinite) continue;
		const FGameplayTag ItemTag = Item->GetItemTypeTag();
		if (!ItemTag.IsValid()) continue;

		const int32 UnitPrice = FMath::Max(1, NPCInventoryComponent->GetEffectiveShopUnitPrice(Item, /*bBuyingFromShop=*/true, nullptr));
		const FString DisplayName = OakhavenTags::GetItemDisplayName(ItemTag).ToString().TrimStartAndEnd();
		UpsertEntry(ItemTag.GetTagName(), DisplayName, Qty, UnitPrice);
	}

	// Front-of-house Lightweight NI items ONLY.
	for (const FNI_LightweightItemEntry& LwEntry : NPCInventoryComponent->GetLightweightItems())
	{
		if (!LwEntry.ItemTag.IsValid() || (LwEntry.Count <= 0 && !bInfinite)) continue;
		const int32 UnitPrice = FMath::Max(1, NPCInventoryComponent->GetEffectiveShopBuyPriceForTag(LwEntry.ItemTag, nullptr));
		const FString DisplayName = OakhavenTags::GetItemDisplayName(LwEntry.ItemTag).ToString().TrimStartAndEnd();
		UpsertEntry(LwEntry.ItemTag.GetTagName(), DisplayName, LwEntry.Count, UnitPrice);
	}

	return !OutCatalog.IsEmpty();
}

bool ACB_EGATownNPCCharacter::ExecuteBribeAssaultContract(
	AActor* TargetNPC,
	bool bIsAssault,
	const FString& TauntLine)
{
	if (!HasAuthority() || bIsPermanentlyDeceased || !IsValid(TargetNPC) || TargetNPC == this) return false;
	if (const ACB_EGATownNPCCharacter* TargetTownNPC = Cast<ACB_EGATownNPCCharacter>(TargetNPC))
	{
		if (TargetTownNPC->IsPermanentlyDeceased()) return false;
	}

	// 1. Immediately break out of any SmartObject, furniture lock, or stationary posture before sprinting.
	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement()) MoveComp->StopMovementImmediately();
	if (IsValid(InteractionMotionComponent) && InteractionMotionComponent->IsMovementLocked())
	{
		InteractionMotionComponent->ForceUnlockAll(TEXT("BribeContract"));
	}
	ActiveFurnitureActor.Reset();
	ActiveFurnitureSeatTransform = FTransform::Identity;
	ActiveFurnitureLockReason = NAME_None;

	if (IsValid(AgentComponent))
	{
		AgentComponent->ReleaseActiveSmartObjectClaim();
		AgentComponent->SetAuthoritativePosture(EEGA_NPCPosture::Standing);
		AgentComponent->ClearActionPlanQueue();
		AgentComponent->SetMovementGaitAuthoritative(EEGA_MovementGait::Run);
		AgentComponent->ReplicatedGazeTargetActor = TargetNPC;
	}

	ActiveBribeContractTarget = TargetNPC;
	bActiveBribeContractIsAssault = bIsAssault;
	ActiveBribeContractTaunt = !TauntLine.TrimStartAndEnd().IsEmpty()
		? TauntLine.TrimStartAndEnd()
		: (bIsAssault
			? TEXT("有人花钱让我教训你一顿，别怪我不客气！")
			: TEXT("老实点！有人托我给你带个话，别再碍事了！"));
	BribeContractElapsedSec = 0.0f;
	bBribeConfrontationTriggered = false;

	if (AEGA_NPCAIController* EGAAC = Cast<AEGA_NPCAIController>(GetController()))
	{
		EGAAC->SetFocus(TargetNPC, EAIFocusPriority::Gameplay);
		EGAAC->MoveToActor(TargetNPC, 140.0f, true, true, false);
	}

	const float Dist2D = FVector::Dist2D(GetActorLocation(), TargetNPC->GetActorLocation());
	if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(this))
	{
		const FName EffectiveId = IsValid(AgentComponent) ? AgentComponent->ResolveEffectiveNPCId() : GetFName();
		const UEGA_AgentComponent* TargetAgent = TargetNPC->FindComponentByClass<UEGA_AgentComponent>();
		const FString TargetIdStr = IsValid(TargetAgent) ? TargetAgent->ResolveEffectiveNPCId().ToString() : TargetNPC->GetName();

		TMap<FString, FString> Extra;
		Extra.Add(TEXT("is_assault"), bIsAssault ? TEXT("true") : TEXT("false"));
		Extra.Add(TEXT("distance_cm"), FString::Printf(TEXT("%.1f"), Dist2D));
		Extra.Add(TEXT("taunt"), ActiveBribeContractTaunt);
		TelemetrySub->EmitGameplayDecisionEvent(
			EffectiveId,
			TEXT("bribe_contract_exec"),
			bIsAssault ? TEXT("sprint_to_assault") : TEXT("sprint_to_intimidate"),
			TargetIdStr,
			TEXT("BribeContractAccepted"),
			Extra);
	}

	if (Dist2D <= 340.0f)
	{
		ExecuteBribeConfrontationNow(TargetNPC);
		return true;
	}

	// Within combat engage radius, enter L2_UnarmedBrawl immediately so the bribed NPC sprints aggressively to brawl.
	if (bIsAssault && Dist2D <= 2400.0f && IsValid(CombatEscalationComponent))
	{
		CombatEscalationComponent->RequestEscalateConflict(
			this,
			TargetNPC,
			EEGA_CombatEscalationLevel::L2_UnarmedBrawl,
			FName(TEXT("BribeAssaultContract")),
			0);
	}

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(
			BribeContractTickTimerHandle,
			this,
			&ACB_EGATownNPCCharacter::TickBribeAssaultContract,
			0.25f,
			true);
	}
	return true;
}

void ACB_EGATownNPCCharacter::TickBribeAssaultContract()
{
	if (!HasAuthority() || bIsPermanentlyDeceased || bBribeConfrontationTriggered)
	{
		if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(BribeContractTickTimerHandle);
		return;
	}

	AActor* TargetNPC = ActiveBribeContractTarget.Get();
	if (!IsValid(TargetNPC))
	{
		if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(BribeContractTickTimerHandle);
		return;
	}

	BribeContractElapsedSec += 0.25f;
	const float Dist2D = FVector::Dist2D(GetActorLocation(), TargetNPC->GetActorLocation());
	if (Dist2D <= 340.0f)
	{
		ExecuteBribeConfrontationNow(TargetNPC);
		return;
	}

	if (BribeContractElapsedSec >= 18.0f)
	{
		if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(BribeContractTickTimerHandle);
		ActiveBribeContractTarget.Reset();
		return;
	}

	if (IsValid(AgentComponent) && AgentComponent->GetReplicatedPosture() != EEGA_NPCPosture::Standing)
	{
		AgentComponent->ReleaseActiveSmartObjectClaim();
		AgentComponent->SetAuthoritativePosture(EEGA_NPCPosture::Standing);
		AgentComponent->ClearActionPlanQueue();
	}

	if (AEGA_NPCAIController* EGAAC = Cast<AEGA_NPCAIController>(GetController()))
	{
		EGAAC->MoveToActor(TargetNPC, 140.0f, true, true, false);
	}
}

void ACB_EGATownNPCCharacter::ExecuteBribeConfrontationNow(AActor* TargetNPC)
{
	if (!HasAuthority() || bBribeConfrontationTriggered || !IsValid(TargetNPC)) return;
	bBribeConfrontationTriggered = true;

	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(BribeContractTickTimerHandle);

	TriggerAmbientBark(ActiveBribeContractTaunt, EEGA_FaceEmotion::Anger, EEGA_GestureIntent::PointFinger);

	const EEGA_CombatEscalationLevel DesiredLevel = bActiveBribeContractIsAssault
		? EEGA_CombatEscalationLevel::L2_UnarmedBrawl
		: EEGA_CombatEscalationLevel::L1_VerbalWarning;
	const FName OffenseReason = bActiveBribeContractIsAssault
		? FName(TEXT("BribeAssaultContract"))
		: FName(TEXT("BribeIntimidateContract"));

	if (IsValid(CombatEscalationComponent))
	{
		CombatEscalationComponent->RequestEscalateConflict(this, TargetNPC, DesiredLevel, OffenseReason, 0);
	}
	if (UCB_EGACombatEscalationComponent* TargetEsc = TargetNPC->FindComponentByClass<UCB_EGACombatEscalationComponent>())
	{
		TargetEsc->RequestEscalateConflict(TargetNPC, this, DesiredLevel, OffenseReason, 0);
	}

	// Notify nearby awake witnesses (bystanders <= 1600cm defend/call guard) AND dispatch Town Guards town-wide on public assault!
	if (UWorld* World = GetWorld())
	{
		for (TActorIterator<ACB_EGATownNPCCharacter> It(World); It; ++It)
		{
			ACB_EGATownNPCCharacter* WitnessNPC = *It;
			if (!IsValid(WitnessNPC) || WitnessNPC == this || WitnessNPC == TargetNPC || WitnessNPC->IsPermanentlyDeceased()) continue;

			UCB_EGACombatEscalationComponent* WitnessEsc = WitnessNPC->GetCombatEscalationComponent();
			if (!IsValid(WitnessEsc) || WitnessEsc->IncapacitationState != EEGA_CombatIncapacitationState::Active) continue;
			if (IsValid(WitnessNPC->GetAgentComponent()) && WitnessNPC->GetAgentComponent()->ReplicatedPosture == EEGA_NPCPosture::Sleeping) continue;

			const bool bIsGuard = WitnessNPC->bRoleIsTownGuard || WitnessEsc->bIsTownGuard;
			const float WitnessDist = FVector::Dist2D(WitnessNPC->GetActorLocation(), GetActorLocation());

			if (bIsGuard)
			{
				if (!bActiveBribeContractIsAssault && WitnessDist > 1600.0f) continue;

				if (bActiveBribeContractIsAssault)
				{
					WitnessEsc->ReceiveGuardCrimeDispatch(
						TargetNPC,
						this,
						FName(TEXT("WitnessedPublicBrawl")),
						GetActorLocation());
				}
				else if (WitnessEsc->EscalationLevel == EEGA_CombatEscalationLevel::Peaceful)
				{
					WitnessEsc->RequestEscalateConflict(
						WitnessNPC,
						this,
						EEGA_CombatEscalationLevel::L1_VerbalWarning,
						FName(TEXT("WitnessedPublicBrawl")),
						25);
					WitnessNPC->TriggerAmbientBark(
						TEXT("住手！橡木镇上不准寻衅斗殴！"),
						EEGA_FaceEmotion::Anger,
						EEGA_GestureIntent::PointFinger);
				}

				if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(this))
				{
					const FName GuardId = IsValid(WitnessNPC->GetAgentComponent()) ? WitnessNPC->GetAgentComponent()->ResolveEffectiveNPCId() : WitnessNPC->GetFName();
					const FName CulpritId = IsValid(AgentComponent) ? AgentComponent->ResolveEffectiveNPCId() : GetFName();
					TMap<FString, FString> Extra;
					Extra.Add(TEXT("guard_distance_cm"), FString::Printf(TEXT("%.1f"), WitnessDist));
					Extra.Add(TEXT("is_assault"), bActiveBribeContractIsAssault ? TEXT("true") : TEXT("false"));
					TelemetrySub->EmitGameplayDecisionEvent(
						GuardId,
						TEXT("bribe_brawl_witnessed"),
						bActiveBribeContractIsAssault ? TEXT("guard_dispatch_L2") : TEXT("guard_intervene_L1"),
						CulpritId.ToString(),
						TEXT("WitnessedPublicBrawl"),
						Extra);
				}
			}
			else if (bActiveBribeContractIsAssault && WitnessDist <= 1600.0f)
			{
				WitnessEsc->TriggerWitnessDefenseAssist(TargetNPC, this, false, 0.0f);
			}
		}
	}
}

void ACB_EGATownNPCCharacter::ClearExpiredSpeechBubble()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(BubbleClearTimerHandle);
	}
	ActiveBubbleText.Reset();
	ActiveSpeechBubbleTurnSequence = 0;
	CoalescedTurnSpeechText.Reset();
	if (OverheadSlateWidget.IsValid())
	{
		OverheadSlateWidget->UpdateSpeechBubble(FString());
	}
}
