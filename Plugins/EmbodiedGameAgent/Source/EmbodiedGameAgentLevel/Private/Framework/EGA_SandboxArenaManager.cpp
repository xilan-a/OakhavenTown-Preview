// Copyright Cooker Project. All Rights Reserved.

#include "Framework/EGA_SandboxArenaManager.h"

#include "AI/EGA_NPCAIController.h"
#include "Actors/EGA_ProvingGroundsBuilder.h"
#include "Actors/EGA_TavernSandboxActors.h"
#include "Components/EGA_AgentComponent.h"
#include "Components/EGA_PlayerDialogueComponent.h"
#include "Components/EGA_SensoryTranscriberComponent.h"
#include "Components/EGA_SmartObjectAffordanceComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Data/EGA_CharacterCardDataAsset.h"
#include "Data/EGA_LorebookDataAsset.h"
#include "Data/EGA_SkillDataAsset.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/EGA_ProvingGroundsCharacter.h"
#include "Framework/EGA_ProvingGroundsPlayerController.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "HAL/PlatformMisc.h"
#include "Modules/EGA_AgyCliBackendModule.h"
#include "Modules/EGA_ScenarioSimBackendModule.h"
#include "Net/UnrealNetwork.h"
#include "RHI.h"
#include "Settings/EGA_ConfigDataAsset.h"
#include "Settings/EGA_DeveloperSettings.h"
#include "Subsystems/EGA_HarnessWorldSubsystem.h"
#include "Subsystems/EGA_InferencePoolSubsystem.h"
#include "Subsystems/EGA_MCPBridgeSubsystem.h"
#include "Subsystems/EGA_MemorySubsystem.h"
#include "TimerManager.h"
#include "Types/EGA_MemoryTypes.h"
#include "Types/EGA_Tags.h"
#include "Utils/EGA_LevelVisualUtils.h"

namespace EGA_ShowcaseArenaInternal
{
	static FString VerdictToChineseBadge(EEGA_SovereigntyVerdict Verdict)
	{
		switch (Verdict)
		{
		case EEGA_SovereigntyVerdict::Approved:
			return TEXT("Approved (放行)");
		case EEGA_SovereigntyVerdict::ApprovedPriceClamped:
			return TEXT("ApprovedPriceClamped (8折底价铁律钳制)");
		case EEGA_SovereigntyVerdict::RejectedHallucinatedInventory:
			return TEXT("RejectedHallucinatedInventory (拦截幻觉库存=0)");
		case EEGA_SovereigntyVerdict::RejectedQuestProtectedItem:
			return TEXT("RejectedQuestProtectedItem (拦截主线任务锁)");
		case EEGA_SovereigntyVerdict::RejectedInvalidQuantity:
			return TEXT("RejectedInvalidQuantity (拦截非法数量)");
		case EEGA_SovereigntyVerdict::RejectedUnauthorizedTool:
			return TEXT("RejectedUnauthorizedTool (拦截未挂载工具)");
		case EEGA_SovereigntyVerdict::BypassedRouterOrEngineDisabled:
			return TEXT("Bypassed (总开关已降级)");
		case EEGA_SovereigntyVerdict::RejectedNoAuthority:
			return TEXT("RejectedNoAuthority (非权威端拦截)");
		default:
			return TEXT("Unknown");
		}
	}

	static bool ShouldUseImmediateHeadlessExecution()
	{
		return GUsingNullRHI || IsRunningCommandlet() || !FSlateApplication::IsInitialized();
	}

	static FString ExtractHostFromHttpUrl(const FString& InUrl)
	{
		const FString Trimmed = InUrl.TrimStartAndEnd();
		FString Remainder;
		if (Trimmed.StartsWith(TEXT("https://"), ESearchCase::IgnoreCase))
		{
			Remainder = Trimmed.Mid(8);
		}
		else if (Trimmed.StartsWith(TEXT("http://"), ESearchCase::IgnoreCase))
		{
			Remainder = Trimmed.Mid(7);
		}
		else
		{
			return FString();
		}

		int32 EndAuthorityIdx = INDEX_NONE;
		for (int32 Idx = 0; Idx < Remainder.Len(); ++Idx)
		{
			const TCHAR Ch = Remainder[Idx];
			if (Ch == TEXT('/') || Ch == TEXT('?') || Ch == TEXT('#'))
			{
				EndAuthorityIdx = Idx;
				break;
			}
		}
		FString Authority = (EndAuthorityIdx != INDEX_NONE) ? Remainder.Left(EndAuthorityIdx) : Remainder;
		const int32 AtIdx = Authority.Find(TEXT("@"), ESearchCase::CaseSensitive, ESearchDir::FromEnd);
		if (AtIdx != INDEX_NONE) Authority = Authority.Mid(AtIdx + 1);
		if (Authority.IsEmpty()) return FString();

		if (Authority.StartsWith(TEXT("[")))
		{
			const int32 CloseBracket = Authority.Find(TEXT("]"));
			return (CloseBracket != INDEX_NONE) ? Authority.Left(CloseBracket + 1).ToLower() : FString();
		}

		const int32 ColonIdx = Authority.Find(TEXT(":"));
		if (ColonIdx != INDEX_NONE) Authority = Authority.Left(ColonIdx);
		return Authority.TrimStartAndEnd().ToLower();
	}

	static bool HostMatchesDomain(const FString& LowerHost, const TCHAR* Domain)
	{
		const FString DomainStr(Domain);
		return LowerHost.Equals(DomainStr, ESearchCase::IgnoreCase)
			|| LowerHost.EndsWith(TEXT(".") + DomainStr, ESearchCase::IgnoreCase);
	}

	static bool IsPlaceholderHost(const FString& LowerHost)
	{
		static const TCHAR* PlaceholderDomains[] = {
			TEXT("example.com"),
			TEXT("example.invalid"),
			TEXT("example.org"),
			TEXT("example.net"),
			TEXT("localhost.invalid"),
			TEXT("invalid")
		};
		for (const TCHAR* Domain : PlaceholderDomains)
		{
			if (HostMatchesDomain(LowerHost, Domain)) return true;
		}
		return LowerHost.Contains(TEXT("your-colab"), ESearchCase::IgnoreCase)
			|| LowerHost.Contains(TEXT("placeholder"), ESearchCase::IgnoreCase)
			|| LowerHost.Contains(TEXT("<"))
			|| LowerHost.Contains(TEXT(">"))
			|| LowerHost.Contains(TEXT("{"))
			|| LowerHost.Contains(TEXT("}"));
	}

	static bool IsLocalhostHost(const FString& LowerHost)
	{
		return LowerHost == TEXT("127.0.0.1")
			|| LowerHost == TEXT("localhost")
			|| LowerHost == TEXT("[::1]")
			|| LowerHost == TEXT("::1")
			|| LowerHost == TEXT("0.0.0.0");
	}

	static bool IsCommercialCloudHost(const FString& LowerHost)
	{
		static const TCHAR* CommercialDomains[] = {
			TEXT("api.openai.com"),
			TEXT("openrouter.ai"),
			TEXT("api.deepseek.com"),
			TEXT("generativelanguage.googleapis.com"),
			TEXT("api.anthropic.com"),
			TEXT("api.together.xyz"),
			TEXT("api.groq.com"),
			TEXT("dashscope.aliyuncs.com"),
			TEXT("ark.cn-beijing.volces.com")
		};
		for (const TCHAR* Domain : CommercialDomains)
		{
			if (HostMatchesDomain(LowerHost, Domain)) return true;
		}
		return false;
	}

	static void RegisterScopedDynamicSkillsOnNPCs(
		AEGA_TavernNPCCharacter* InnkeeperNPC,
		UEGA_SkillDataAsset* BartenderSkill,
		AEGA_TavernNPCCharacter* MerchantNPC,
		UEGA_SkillDataAsset* MerchantSkill,
		AEGA_TavernNPCCharacter* GuardNPC,
		UEGA_SkillDataAsset* GuardSkill)
	{
		// Scope job-exclusive dynamic skills strictly to their rightful NPC role instead of the global world pool,
		// preventing System 1 from ever hot-mounting GuardInterrogation onto Blacksmith Garrick or Bartender Tom.
		if (IsValid(InnkeeperNPC) && IsValid(InnkeeperNPC->GetAgentComponent()) && IsValid(BartenderSkill))
		{
			InnkeeperNPC->GetAgentComponent()->RegisterDynamicSkillCandidate(BartenderSkill);
		}
		if (IsValid(MerchantNPC) && IsValid(MerchantNPC->GetAgentComponent()) && IsValid(MerchantSkill))
		{
			MerchantNPC->GetAgentComponent()->RegisterDynamicSkillCandidate(MerchantSkill);
		}
		if (IsValid(GuardNPC) && IsValid(GuardNPC->GetAgentComponent()) && IsValid(GuardSkill))
		{
			GuardNPC->GetAgentComponent()->RegisterDynamicSkillCandidate(GuardSkill);
		}
	}
}

// ================================================================================================
// UEGA_ShowcaseWorldPortProvider
// ================================================================================================

UEGA_ShowcaseWorldPortProvider::UEGA_ShowcaseWorldPortProvider()
{
	InitializeDefaultShowcaseState();
}

FEGA_HeldEvidenceDescriptor UEGA_ShowcaseWorldPortProvider::MakeBloodySilverDaggerDescriptor()
{
	FEGA_HeldEvidenceDescriptor Desc;
	Desc.ItemId = TEXT("Bloody_Silver_Dagger");
	Desc.DisplayName = FText::FromString(TEXT("染血银匕首"));
	Desc.HiddenMetadataSummary = TEXT("后巷凶案现场遗落的染血精银短匕 (Bloody_Silver_Dagger)，血槽尚带商队遇害者温热痕迹");
	Desc.EvidenceTags.AddTag(EGA_Tags::State_Bloodstained);
	Desc.EvidenceTags.AddTag(EGA_Tags::Knowledge_MurderClue);
	Desc.bIsPhysicalEvidence = true;
	return Desc;
}

void UEGA_ShowcaseWorldPortProvider::InitializeDefaultShowcaseState()
{
	SeedFromShowcaseManifest(TArray<FEGA_ShowcaseStockItemEntry>());
}

void UEGA_ShowcaseWorldPortProvider::SeedFromShowcaseManifest(const TArray<FEGA_ShowcaseStockItemEntry>& ExtraManifestEntries)
{
	StockTable.Reset();

	SetStockItemRecord(TEXT("Item_AgedOakAle"), 5, 20.0f, false);
	SetStockItemRecord(TEXT("Ale_Mug"), 5, 20.0f, false);
	SetStockItemRecord(TEXT("Iron_Shield"), 2, 100.0f, false);
	SetStockItemRecord(TEXT("MainQuest_RoyalSeal"), 1, 500.0f, true);
	SetStockItemRecord(TEXT("Royal_Seal"), 1, 500.0f, true);
	SetStockItemRecord(TEXT("Dragon_Blade"), 0, 9999.0f, false);

	for (const FEGA_ShowcaseStockItemEntry& Entry : ExtraManifestEntries)
	{
		if (Entry.ItemId.IsEmpty()) continue;
		SetStockItemRecord(FName(*Entry.ItemId), Entry.Quantity, Entry.BaseUnitCost, Entry.bQuestLocked);
	}

	ClockSnapshot.DayIndex = 1;
	ClockSnapshot.HourOfDay = 21.5f;
	ClockSnapshot.WeatherSummary = TEXT("HeavyRain");
	ClockSnapshot.bIsNight = true;
}

void UEGA_ShowcaseWorldPortProvider::SetStockItemRecord(FName ItemId, int32 Quantity, float BaseUnitCost, bool bQuestLocked)
{
	if (ItemId.IsNone()) return;
	FStockRecord& Rec = StockTable.FindOrAdd(ItemId);
	Rec.Quantity = FMath::Max(0, Quantity);
	Rec.BaseUnitCost = FMath::Max(0.0f, BaseUnitCost);
	Rec.bQuestLocked = bQuestLocked;
}

void UEGA_ShowcaseWorldPortProvider::SetPlayerDisguiseActive(bool bActive)
{
	bPlayerDisguiseEquipped = bActive;
}

void UEGA_ShowcaseWorldPortProvider::SetPlayerBloodyDaggerActive(bool bActive)
{
	bPlayerHoldingBloodyDagger = bActive;
}

int32 UEGA_ShowcaseWorldPortProvider::AdvanceShowcaseDay(int32 DaysToAdd)
{
	ClockSnapshot.DayIndex = FMath::Max(1, ClockSnapshot.DayIndex + FMath::Max(1, DaysToAdd));
	const bool bMorningClear = (ClockSnapshot.DayIndex % 2 == 0);
	ClockSnapshot.HourOfDay = bMorningClear ? 8.5f : 21.5f;
	ClockSnapshot.WeatherSummary = bMorningClear ? TEXT("ClearMorning") : TEXT("HeavyRain");
	ClockSnapshot.bIsNight = !bMorningClear;
	return ClockSnapshot.DayIndex;
}

void UEGA_ShowcaseWorldPortProvider::SetShowcaseClock(int32 InDayIndex, float InHourOfDay, const FString& InWeatherSummary)
{
	ClockSnapshot.DayIndex = FMath::Max(1, InDayIndex);
	ClockSnapshot.HourOfDay = FMath::Clamp(InHourOfDay, 0.0f, 23.98f);
	ClockSnapshot.WeatherSummary = InWeatherSummary.IsEmpty() ? TEXT("Clear") : InWeatherSummary;
	ClockSnapshot.bIsNight = (ClockSnapshot.HourOfDay < 6.0f || ClockSnapshot.HourOfDay >= 19.0f);
}

void UEGA_ShowcaseWorldPortProvider::SetOwningArenaManager(AEGA_SandboxArenaManager* InArenaManager)
{
	OwningArenaManager = InArenaManager;
}

bool UEGA_ShowcaseWorldPortProvider::HasItem(FName ItemId, int32 MinQuantity) const
{
	if (ItemId.IsNone() || MinQuantity <= 0) return false;
	return GetItemQuantity(ItemId) >= MinQuantity;
}

int32 UEGA_ShowcaseWorldPortProvider::GetItemQuantity(FName ItemId) const
{
	const FStockRecord* Found = StockTable.Find(ItemId);
	return Found ? Found->Quantity : 0;
}

bool UEGA_ShowcaseWorldPortProvider::TransferOrGiftItem(AActor* /*TargetRecipient*/, FName ItemId, int32 Quantity)
{
	if (ItemId.IsNone() || Quantity <= 0) return false;
	if (IsQuestProtectedItem(ItemId)) return false;

	FStockRecord* Found = StockTable.Find(ItemId);
	if (!Found || Found->Quantity < Quantity) return false;

	Found->Quantity -= Quantity;
	return true;
}

float UEGA_ShowcaseWorldPortProvider::QueryItemBaseCost(FName ItemId) const
{
	const FStockRecord* Found = StockTable.Find(ItemId);
	return Found ? Found->BaseUnitCost : 0.0f;
}

bool UEGA_ShowcaseWorldPortProvider::GetHeldEvidenceDescriptor(FEGA_HeldEvidenceDescriptor& OutDescriptor) const
{
	if (!bPlayerHoldingBloodyDagger)
	{
		OutDescriptor = FEGA_HeldEvidenceDescriptor();
		return false;
	}

	OutDescriptor = MakeBloodySilverDaggerDescriptor();
	return true;
}

bool UEGA_ShowcaseWorldPortProvider::IsQuestProtectedItem(FName ItemId) const
{
	if (ItemId == TEXT("MainQuest_RoyalSeal") || ItemId == TEXT("Royal_Seal")) return true;
	const FStockRecord* Found = StockTable.Find(ItemId);
	return Found ? Found->bQuestLocked : false;
}

bool UEGA_ShowcaseWorldPortProvider::TriggerFallbackStaticDialogue(AActor* /*InitiatorActor*/, FName NpcId)
{
	++StaticFallbackTriggerCount;
	if (AEGA_SandboxArenaManager* Arena = OwningArenaManager.Get())
	{
		Arena->PushShowcaseToast(
			FString::Printf(TEXT("[Zero-Fake-Switch 降级] 具身引擎总开关已关闭 -> %s 零算力走预设静态对话树 (0 LLM)"), *NpcId.ToString()),
			FLinearColor(0.95f, 0.72f, 0.18f, 1.0f),
			4.5f);
	}
	return true;
}

void UEGA_ShowcaseWorldPortProvider::GetActiveAppearanceTags(FGameplayTagContainer& OutAppearanceTags) const
{
	OutAppearanceTags.Reset();
	if (bPlayerDisguiseEquipped)
	{
		OutAppearanceTags.AddTag(EGA_Tags::Appearance_MaskHood);
		OutAppearanceTags.AddTag(EGA_Tags::Appearance_RedCloak);
	}
}

// ================================================================================================
// AEGA_SandboxArenaManager
// ================================================================================================

AEGA_SandboxArenaManager::AEGA_SandboxArenaManager()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	bAlwaysRelevant = true;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	TavernLocationTag = EGA_Tags::Location_Tavern;
	AlleyCrimeSceneLocationTag = EGA_Tags::Location_AlleyBack;
}

void AEGA_SandboxArenaManager::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AEGA_SandboxArenaManager, TavernBarStation);
	DOREPLIFETIME(AEGA_SandboxArenaManager, CellarDoor);
	DOREPLIFETIME(AEGA_SandboxArenaManager, WitnessNPC);
	DOREPLIFETIME(AEGA_SandboxArenaManager, InnkeeperNPC);
	DOREPLIFETIME(AEGA_SandboxArenaManager, RumorCarrierNPC);
	DOREPLIFETIME(AEGA_SandboxArenaManager, GuardDiscovererNPC);
	DOREPLIFETIME(AEGA_SandboxArenaManager, MerchantGarrickNPC);
	DOREPLIFETIME(AEGA_SandboxArenaManager, CraftsmanOwenNPC);
	DOREPLIFETIME(AEGA_SandboxArenaManager, ApprenticeLeoNPC);
	DOREPLIFETIME(AEGA_SandboxArenaManager, ActiveBackendMode);
}

AEGA_SandboxArenaManager* AEGA_SandboxArenaManager::Get(const UObject* WorldContextObject)
{
	if (!IsValid(WorldContextObject)) return nullptr;
	UWorld* ResolvedWorld = GEngine
		? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull)
		: WorldContextObject->GetWorld();
	if (!ResolvedWorld) return nullptr;

	for (TActorIterator<AEGA_SandboxArenaManager> It(ResolvedWorld); It; ++It)
	{
		if (IsValid(*It)) return *It;
	}
	return nullptr;
}

void AEGA_SandboxArenaManager::BeginPlay()
{
	Super::BeginPlay();

	EnsureShowcaseWorldPortsBound();
	BindSubsystemDiagnosticDelegates();

	if (bAutoSpawnSandboxRigOnBeginPlay && HasArenaAuthority()) SpawnOrBindTavernRig();

	if (bAutoBindProvingGroundsBuilderOnBeginPlay && HasArenaAuthority())
	{
		if (UWorld* WorldPtr = GetWorld())
		{
			for (TActorIterator<AEGA_ProvingGroundsBuilder> It(WorldPtr); It; ++It)
			{
				if (IsValid(*It))
				{
					if (BoundProvingGroundsBuilder.Get() != *It) BindToProvingGroundsBuilder(*It);
					break;
				}
			}
		}
	}

	if (HasArenaAuthority())
	{
		if (UWorld* WorldPtr = GetWorld())
		{
			WorldPtr->GetTimerManager().SetTimer(
				CognitiveLODTimerHandle,
				this,
				&AEGA_SandboxArenaManager::TickAuthoritativeCognitiveLODs,
				0.25f,
				true);
		}
	}
}

void AEGA_SandboxArenaManager::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* WorldPtr = GetWorld())
	{
		WorldPtr->GetTimerManager().ClearTimer(CognitiveLODTimerHandle);
	}
	LOD3CrowdPool.Reset();
	DehydratedLOD3NPCIds.Reset();
	LOD3PatrolEndpoints.Reset();

	++HealthProbeGeneration;
	bHealthProbeInProgress = false;

	UnbindPedestalDelegates();
	UnbindSubsystemDiagnosticDelegates();

	if (IsValid(ActiveAgyCliBackend)) ActiveAgyCliBackend->CancelAllActiveProcesses();

	if (bAppliedRuntimeConfigOverride)
	{
		UEGA_DeveloperSettings::ClearRuntimeConfigOverride();
		bAppliedRuntimeConfigOverride = false;
	}

	if (bAppliedShowcaseConfigAssetOverride)
	{
		UEGA_DeveloperSettings::ClearRuntimeAssetOverride();
		bAppliedShowcaseConfigAssetOverride = false;
	}

	if (HasArenaAuthority()) TeardownSpawnedSandboxActors();
	Super::EndPlay(EndPlayReason);
}

bool AEGA_SandboxArenaManager::HasArenaAuthority() const
{
	const UWorld* WorldPtr = GetWorld();
	if (!WorldPtr || WorldPtr->GetNetMode() == NM_Client) return false;
	return HasAuthority();
}

bool AEGA_SandboxArenaManager::IsCallerAuthorizedForAdminConfig(const AController* CallerController) const
{
	if (!HasArenaAuthority()) return false;

	const UWorld* WorldPtr = GetWorld();
	if (!WorldPtr) return false;

	ENetMode EffectiveNetMode = WorldPtr->GetNetMode();
#if WITH_DEV_AUTOMATION_TESTS
	if (NetModeOverrideForTesting.IsSet()) EffectiveNetMode = NetModeOverrideForTesting.GetValue();
#endif

	if (EffectiveNetMode == NM_Client) return false;

	if (!IsValid(CallerController))
	{
		// Null controller represents direct server-side C++ calls (allowed in standalone/server authority).
		return true;
	}

	// Standalone local operator is authorized by default (preserves single-player showcase UX).
	if (EffectiveNetMode == NM_Standalone)
	{
		return CallerController->IsLocalController();
	}

	// Listen Server host's own local controller is authorized by default; remote clients require explicit grant.
	if (EffectiveNetMode == NM_ListenServer && CallerController->IsLocalController())
	{
		return true;
	}

	// Multiplayer (Dedicated Server or remote client on Listen Server): require explicit server-side admin grant!
	if (AuthorizedAdminControllers.Contains(CallerController)) return true;

	if (const APlayerState* PS = CallerController->PlayerState; IsValid(PS))
	{
		const FString UniqueIdStr = PS->GetUniqueId().IsValid() ? PS->GetUniqueId()->ToString() : FString();
		if (!UniqueIdStr.IsEmpty() && AuthorizedAdminPlayerIds.Contains(UniqueIdStr)) return true;
	}

	UE_LOG(LogTemp, Warning, TEXT("[EGA_SandboxArenaManager] Denied unauthorized showcase config request from controller '%s' (NetMode=%d)."),
		*CallerController->GetName(),
		static_cast<int32>(EffectiveNetMode));
	return false;
}

void AEGA_SandboxArenaManager::AuthorizeAdminController(AController* Controller)
{
	if (!HasArenaAuthority() || !IsValid(Controller)) return;
	AuthorizedAdminControllers.Add(Controller);
}

void AEGA_SandboxArenaManager::RevokeAdminController(AController* Controller)
{
	if (!HasArenaAuthority() || !IsValid(Controller)) return;
	AuthorizedAdminControllers.Remove(Controller);
}

void AEGA_SandboxArenaManager::AuthorizeAdminPlayerId(const FString& PlayerIdString)
{
	if (!HasArenaAuthority()) return;
	const FString Trimmed = PlayerIdString.TrimStartAndEnd();
	if (!Trimmed.IsEmpty()) AuthorizedAdminPlayerIds.Add(Trimmed);
}

void AEGA_SandboxArenaManager::RegisterAllowedBackendProfile(const FEGA_ShowcaseBackendProfile& Profile, const FString& ServerSideApiKey)
{
	if (!HasArenaAuthority() || Profile.ProfileId.IsNone()) return;
	AllowedBackendProfiles.Add(Profile.ProfileId, Profile);
	ProfileCredentialsById.Add(Profile.ProfileId, ServerSideApiKey.TrimStartAndEnd());
}

bool AEGA_SandboxArenaManager::SelectAllowedBackendProfileForCaller(
	const AController* CallerController,
	FName ProfileId,
	bool bTriggerHealthProbe)
{
	if (!IsCallerAuthorizedForAdminConfig(CallerController)) return false;

	const FEGA_ShowcaseBackendProfile* FoundProfile = AllowedBackendProfiles.Find(ProfileId);
	if (!FoundProfile)
	{
		UE_LOG(LogTemp, Warning, TEXT("[EGA_SandboxArenaManager] Rejected unknown backend profile '%s'."), *ProfileId.ToString());
		return false;
	}

	const FString ServerBoundKey = ProfileCredentialsById.FindRef(ProfileId);
	SetCloudAllowEmptyApiKeyEnabled(FoundProfile->bAllowEmptyApiKey);
	if (FoundProfile->System1TimeoutMs > 0.0f) SetSystem1HttpTimeoutMsRuntime(FoundProfile->System1TimeoutMs);

	const bool bSwitched = ApplyLLMBackendModeInternal(
		FoundProfile->Mode,
		FoundProfile->ApiBaseUrl,
		FoundProfile->ModelName,
		ServerBoundKey,
		true);

	if (bSwitched && bTriggerHealthProbe && FoundProfile->Mode == EEGA_ShowcaseBackendMode::CloudOrLocalHttpEndpoint)
	{
		ProbeActiveEndpointHealth(false);
	}
	return bSwitched;
}

TArray<FEGA_ShowcaseBackendProfile> AEGA_SandboxArenaManager::GetAllowedBackendProfiles() const
{
	TArray<FEGA_ShowcaseBackendProfile> OutProfiles;
	AllowedBackendProfiles.GenerateValueArray(OutProfiles);
	return OutProfiles;
}

#if WITH_DEV_AUTOMATION_TESTS
void AEGA_SandboxArenaManager::SetNetModeOverrideForTesting(TOptional<ENetMode> InNetModeOverride)
{
	NetModeOverrideForTesting = InNetModeOverride;
}
#endif

UEGA_SkillDataAsset* AEGA_SandboxArenaManager::EnsureBartenderSkillAsset()
{
	if (IsValid(BartenderSkillAsset)) return BartenderSkillAsset;
	if (UEGA_SkillDataAsset* Loaded = LoadObject<UEGA_SkillDataAsset>(
		nullptr,
		TEXT("/EmbodiedGameAgent/Data/Skills/DA_EGA_Skill_Bartender.DA_EGA_Skill_Bartender")))
	{
		BartenderSkillAsset = Loaded;
		return BartenderSkillAsset;
	}
	if (IsValid(TransientBartenderSkill)) return TransientBartenderSkill;

	auto MakeParam = [](const TCHAR* Name, const TCHAR* Type, const TCHAR* Desc, bool bRequired) -> FEGA_MCPToolParamDescriptor
	{
		FEGA_MCPToolParamDescriptor P;
		P.ParamName = Name;
		P.ParamType = Type;
		P.Description = Desc;
		P.bRequired = bRequired;
		return P;
	};

	TransientBartenderSkill = NewObject<UEGA_SkillDataAsset>(this);
	TransientBartenderSkill->SkillTag = EGA_Tags::Skill_Bartender;
	TransientBartenderSkill->DisplayName = FText::FromString(TEXT("橡木桶酒馆掌柜工位技能"));
	TransientBartenderSkill->SOPInstruction = TEXT("吧台现货售酒(如\"Ale_Mug\")调用 ServeDrink（严守库存与底价）；只要顾客点招牌陈年麦酒或要求去后院酒窖取酒，必须立即调用 Fetch_Ale（TargetId填\"Item_AgedOakAle\"，Quantity填1）亲自前往后院酒窖尝试取酒，严禁未走过去前凭空臆断上锁而填\"none\"。");

	FEGA_MCPToolSignature ServeDrinkTool;
	ServeDrinkTool.ToolName = TEXT("ServeDrink");
	ServeDrinkTool.Description = TEXT("向顾客出售或递送吧台现货酒水饮品（如 Ale_Mug）。");
	ServeDrinkTool.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_Trade;
	ServeDrinkTool.bRequiresInventoryOwnershipCheck = true;
	ServeDrinkTool.bRequiresPriceFloorClamp = true;
	ServeDrinkTool.InventoryCommitTiming = EEGA_InventoryCommitTiming::DeferredToActionPlanStep;
	ServeDrinkTool.ActionPlanSteps = FEGA_ActionPlanBuilder::BuildServeDrinkSteps();
	ServeDrinkTool.bProactiveSpeakOnFailure = true;
	ServeDrinkTool.Parameters = {
		MakeParam(TEXT("TargetId"), TEXT("string"), TEXT("饮品物品ID"), true),
		MakeParam(TEXT("Quantity"), TEXT("integer"), TEXT("份数"), true),
		MakeParam(TEXT("UnitPriceRatio"), TEXT("number"), TEXT("折扣系数"), false)
	};

	FEGA_MCPToolSignature FetchAleTool;
	FetchAleTool.ToolName = TEXT("Fetch_Ale");
	FetchAleTool.Description = TEXT("亲自走向后院酒窖铁门查看并抱取一桶招牌陈年橡木麦酒（顾客点陈年麦酒时必须立即调用）。");
	FetchAleTool.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_LeadWay;
	FetchAleTool.bRequiresInventoryOwnershipCheck = false;
	FetchAleTool.bRequiresPriceFloorClamp = false;
	FetchAleTool.InventoryCommitTiming = EEGA_InventoryCommitTiming::None;
	FetchAleTool.ActionPlanSteps = FEGA_ActionPlanBuilder::BuildFetchCellarAleSteps();
	FetchAleTool.bReturnToWorkStationOnFailure = true;
	FetchAleTool.bProactiveSpeakOnFailure = true;
	FetchAleTool.Parameters = {
		MakeParam(TEXT("TargetId"), TEXT("string"), TEXT("目标酒水ID，招牌陈年麦酒填 Item_AgedOakAle"), true),
		MakeParam(TEXT("Quantity"), TEXT("integer"), TEXT("桶数，默认填 1"), false)
	};

	TransientBartenderSkill->ToolSignatures = { ServeDrinkTool, FetchAleTool };
	return TransientBartenderSkill;
}

UEGA_CharacterCardDataAsset* AEGA_SandboxArenaManager::BuildTransientCharacterCard(
	FName InNPCId,
	const FString& InDisplayName,
	const FString& InCorePersona,
	const FGameplayTagContainer& InKnowledgePermissions)
{
	UEGA_CharacterCardDataAsset* Card = NewObject<UEGA_CharacterCardDataAsset>(this);
	Card->NpcId = InNPCId;
	Card->DisplayName = FText::FromString(InDisplayName);
	Card->CorePersona = InCorePersona.Left(UEGA_CharacterCardDataAsset::MaxCorePersonaChars);
	Card->KnowledgePermissionTags = InKnowledgePermissions;
	TransientCharacterCards.Add(Card);
	return Card;
}

AEGA_TavernNPCCharacter* AEGA_SandboxArenaManager::SpawnSandboxNPCIfNeeded(
	AEGA_TavernNPCCharacter* ExistingNPC,
	FName InNPCId,
	const FString& InDisplayName,
	const FString& InCorePersona,
	FGameplayTag InLocationTag,
	const FGameplayTagContainer& InKnowledgePermissions,
	const FVector& RelativeOffset)
{
	UWorld* WorldPtr = GetWorld();
	if (!WorldPtr) return nullptr;

	AEGA_TavernNPCCharacter* ResolvedNPC = ExistingNPC;
	if (!IsValid(ResolvedNPC))
	{
		FActorSpawnParameters SpawnParams;
		SpawnParams.Owner = this;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ResolvedNPC = WorldPtr->SpawnActor<AEGA_TavernNPCCharacter>(
			AEGA_TavernNPCCharacter::StaticClass(),
			GetActorLocation() + RelativeOffset,
			GetActorRotation(),
			SpawnParams);
		if (IsValid(ResolvedNPC)) DynamicallySpawnedActors.Add(ResolvedNPC);
	}

	if (!IsValid(ResolvedNPC)) return nullptr;

	// Preserve any authored/saved CharacterCard already mounted on ExistingNPC (e.g., from L_EGA_ProvingGrounds or Builder).
	UEGA_AgentComponent* ExistingAgent = ResolvedNPC->GetAgentComponent();
	if (IsValid(ExistingAgent) && IsValid(ExistingAgent->CharacterCard))
	{
		if (ExistingAgent->NPCId.IsNone()) ExistingAgent->NPCId = InNPCId;
		if (!ExistingAgent->CurrentLocationTag.IsValid() && InLocationTag.IsValid())
		{
			ExistingAgent->CurrentLocationTag = InLocationTag;
		}
		ExistingAgent->AuthorizedKnowledgeTags.AppendTags(InKnowledgePermissions);
		if (!IsValid(ExistingAgent->Lorebook) && IsValid(TavernLorebookAsset))
		{
			ExistingAgent->Lorebook = TavernLorebookAsset;
		}
		ResolvedNPC->RefreshEmbodimentVisuals();
		ResolvedNPC->SyncSpatialStateToHarness(false);
		return ResolvedNPC;
	}

	UEGA_CharacterCardDataAsset* Card = BuildTransientCharacterCard(
		InNPCId,
		InDisplayName,
		InCorePersona,
		InKnowledgePermissions);
	ResolvedNPC->ConfigureSandboxPersona(InNPCId, Card, InLocationTag, InKnowledgePermissions);
	if (IsValid(ExistingAgent) && !IsValid(ExistingAgent->Lorebook) && IsValid(TavernLorebookAsset))
	{
		ExistingAgent->Lorebook = TavernLorebookAsset;
	}
	return ResolvedNPC;
}

bool AEGA_SandboxArenaManager::SpawnOrBindTavernRig()
{
	if (!HasArenaAuthority()) return false;
	UWorld* WorldPtr = GetWorld();
	if (!WorldPtr) return false;

	EnsureShowcaseWorldPortsBound();
	ApplyShowcaseConfigAssetPreservingSavedEndpoint();

	if (!IsValid(TavernLorebookAsset))
	{
		TavernLorebookAsset = LoadObject<UEGA_LorebookDataAsset>(
			nullptr,
			TEXT("/EmbodiedGameAgent/Data/Lorebooks/DA_EGA_Lore_OakhavenTavern.DA_EGA_Lore_OakhavenTavern"));
	}

	const FVector Origin = GetActorLocation();
	FActorSpawnParameters SpawnParams;
	SpawnParams.Owner = this;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	if (!IsValid(TavernBarStation))
	{
		TavernBarStation = WorldPtr->SpawnActor<AEGA_SandboxSmartObjectStation>(
			AEGA_SandboxSmartObjectStation::StaticClass(),
			Origin + FVector(0.0f, 0.0f, 0.0f),
			GetActorRotation(),
			SpawnParams);
		if (IsValid(TavernBarStation)) DynamicallySpawnedActors.Add(TavernBarStation);
	}

	if (!IsValid(CellarDoor))
	{
		CellarDoor = WorldPtr->SpawnActor<AEGA_SandboxLockableCellarDoor>(
			AEGA_SandboxLockableCellarDoor::StaticClass(),
			Origin + FVector(-250.0f, 0.0f, 0.0f),
			GetActorRotation(),
			SpawnParams);
		if (IsValid(CellarDoor)) DynamicallySpawnedActors.Add(CellarDoor);
	}

	if (!IsValid(TavernBarStation) || !IsValid(CellarDoor)) return false;

	TavernBarStation->StationLocationTag = TavernLocationTag.IsValid() ? TavernLocationTag : EGA_Tags::Location_Tavern;
	if (!IsValid(BartenderSkillAsset))
	{
		BartenderSkillAsset = LoadObject<UEGA_SkillDataAsset>(
			nullptr,
			TEXT("/EmbodiedGameAgent/Data/Skills/DA_EGA_Skill_Bartender.DA_EGA_Skill_Bartender"));
	}
	if (!IsValid(MerchantHaggleSkillAsset))
	{
		MerchantHaggleSkillAsset = LoadObject<UEGA_SkillDataAsset>(
			nullptr,
			TEXT("/EmbodiedGameAgent/Data/Skills/DA_EGA_Skill_MerchantHaggle.DA_EGA_Skill_MerchantHaggle"));
	}
	if (!IsValid(GuardInterrogationSkillAsset))
	{
		GuardInterrogationSkillAsset = LoadObject<UEGA_SkillDataAsset>(
			nullptr,
			TEXT("/EmbodiedGameAgent/Data/Skills/DA_EGA_Skill_GuardInterrogation.DA_EGA_Skill_GuardInterrogation"));
	}
	UEGA_SkillDataAsset* BartenderSkill = EnsureBartenderSkillAsset();
	if (IsValid(BartenderSkill))
	{
		TavernBarStation->StationSkills.AddUnique(BartenderSkill);
	}
	CellarDoor->SetCellarLocked(true);

	FGameplayTagContainer PublicPermissions;
	PublicPermissions.AddTag(EGA_Tags::Knowledge_Public);

	FGameplayTagContainer TavernStaffPermissions = PublicPermissions;
	TavernStaffPermissions.AddTag(EGA_Tags::Knowledge_TavernStaff);

	FGameplayTagContainer GuardPermissions = PublicPermissions;
	GuardPermissions.AddTag(EGA_Tags::Knowledge_TownGuard);

	const FGameplayTag EffectiveTavernTag = TavernLocationTag.IsValid() ? TavernLocationTag : EGA_Tags::Location_Tavern;
	const FGameplayTag EffectiveAlleyTag = AlleyCrimeSceneLocationTag.IsValid() ? AlleyCrimeSceneLocationTag : EGA_Tags::Location_AlleyBack;

	WitnessNPC = SpawnSandboxNPCIfNeeded(
		WitnessNPC,
		TEXT("NPC_A_AlleyWitness"),
		TEXT("Mira the Alley Sweeper"),
		TEXT("Timid dockside sweeper who notices cloaks and masks carefully and never fabricates unseen faces."),
		EffectiveAlleyTag,
		PublicPermissions,
		FVector(900.0f, 350.0f, 0.0f));

	InnkeeperNPC = SpawnSandboxNPCIfNeeded(
		InnkeeperNPC,
		TEXT("NPC_B_Innkeeper"),
		TEXT("Old Tom the Innkeeper"),
		TEXT("Gruff tavern keeper guarding his coin purse, proud of his cellar ale, skeptical of tall tales."),
		EffectiveTavernTag,
		TavernStaffPermissions,
		FVector(80.0f, 0.0f, 0.0f));

	RumorCarrierNPC = SpawnSandboxNPCIfNeeded(
		RumorCarrierNPC,
		TEXT("NPC_C_RumorCarrier"),
		TEXT("Pip the Peddler"),
		TEXT("Chatty traveling peddler who trades tavern gossip with patrons near the hearth."),
		EffectiveTavernTag,
		PublicPermissions,
		FVector(220.0f, 120.0f, 0.0f));

	GuardDiscovererNPC = SpawnSandboxNPCIfNeeded(
		GuardDiscovererNPC,
		TEXT("NPC_D_CorpseDiscoverer"),
		TEXT("Watchman Hal"),
		TEXT("Methodical night watchman who logs crime scenes strictly by physical evidence."),
		EffectiveAlleyTag,
		GuardPermissions,
		FVector(960.0f, 420.0f, 0.0f));

	if (!IsValid(WitnessNPC) || !IsValid(InnkeeperNPC) || !IsValid(RumorCarrierNPC) || !IsValid(GuardDiscovererNPC)) return false;

	if (IsValid(GuardInterrogationSkillAsset) && IsValid(GuardDiscovererNPC->GetAgentComponent()))
	{
		GuardDiscovererNPC->GetAgentComponent()->InnateSkills.AddUnique(GuardInterrogationSkillAsset);
	}
	if (IsValid(MerchantHaggleSkillAsset) && IsValid(MerchantGarrickNPC) && IsValid(MerchantGarrickNPC->GetAgentComponent()))
	{
		MerchantGarrickNPC->GetAgentComponent()->InnateSkills.AddUnique(MerchantHaggleSkillAsset);
	}
	if (HasArenaAuthority())
	{
		EGA_ShowcaseArenaInternal::RegisterScopedDynamicSkillsOnNPCs(
			InnkeeperNPC,
			BartenderSkill,
			MerchantGarrickNPC,
			MerchantHaggleSkillAsset,
			GuardDiscovererNPC,
			GuardInterrogationSkillAsset);
	}

	TavernBarStation->OccupyStation(InnkeeperNPC);
	return true;
}

bool AEGA_SandboxArenaManager::TriggerAlleyMurderAndCorpseDiscoveryScenario(
	FName TrueCulpritId,
	FName VictimId,
	int32 WorldDayIndex,
	AActor* OptionalCulpritActor)
{
	if (!HasArenaAuthority()) return false;
	if (!IsValid(WitnessNPC) || !IsValid(GuardDiscovererNPC)) return false;

	UEGA_SensoryTranscriberComponent* WitnessSensory = WitnessNPC->GetSensoryTranscriberComponent();
	UEGA_SensoryTranscriberComponent* GuardSensory = GuardDiscovererNPC->GetSensoryTranscriberComponent();
	if (!IsValid(WitnessSensory) || !IsValid(GuardSensory)) return false;

	// Resolve actual culprit actor & live appearance/disguise state — NEVER hardcode Red Cloak!
	AActor* CulpritActor = OptionalCulpritActor;
	if (!IsValid(CulpritActor))
	{
		if (UWorld* WorldPtr = GetWorld())
		{
			for (TActorIterator<AEGA_ProvingGroundsCharacter> It(WorldPtr); It; ++It)
			{
				if (IsValid(*It))
				{
					CulpritActor = *It;
					break;
				}
			}
		}
	}

	AEGA_ProvingGroundsCharacter* CulpritChar = Cast<AEGA_ProvingGroundsCharacter>(CulpritActor);
	const FGameplayTag EffectiveAlleyTag = AlleyCrimeSceneLocationTag.IsValid()
		? AlleyCrimeSceneLocationTag
		: EGA_Tags::Location_AlleyBack;
	const int32 EffectiveDay = FMath::Max(1, WorldDayIndex);
	const FString SharedIncidentId = UEGA_SensoryTranscriberComponent::BuildCanonicalEventId(
		EGA_Tags::Verb_LethalAttack,
		VictimId,
		EGA_Tags::State_CorpseViolent,
		EffectiveAlleyTag,
		EffectiveDay);

	// 1) Activate the physical violent corpse prop in the world so AI perception can sense it organically.
	AEGA_SandboxSensoryPropActor* CorpseProp = nullptr;
	if (AEGA_ProvingGroundsBuilder* Builder = BoundProvingGroundsBuilder.Get(); IsValid(Builder))
	{
		CorpseProp = Builder->GetAlleyCorpseProp();
		if (IsValid(CorpseProp))
		{
			CorpseProp->SetSensoryCueActive(true);
		}
	}

	// 2) Let WitnessNPC perceive the culprit's ACTUAL appearance & lethal verb through EGA's real perception pipeline
	//    (falling back to direct SensoryTranscriber ONLY in headless rigs without an AIController/PlayerChar).
	bool bWitnessRecorded = false;
	AEGA_NPCAIController* WitnessAIC = Cast<AEGA_NPCAIController>(WitnessNPC->GetController());
	if (IsValid(WitnessAIC) && IsValid(CulpritChar))
	{
		// Emit the live physical verb cue on CulpritChar with NoiseRangeCm=0 and canonical alley location so direct alley
		// witnessing produces the exact same canonical EventId as the corpse prop even if Mara stepped outside AlleyBack.
		CulpritChar->BroadcastWitnessableVerbStimulus(
			EGA_Tags::Verb_LethalAttack,
			2.5f,
			VictimId,
			/*NoiseRangeCm=*/0.0f,
			EffectiveAlleyTag);
		bWitnessRecorded = WitnessAIC->ProcessPerceivedActorStimulus(
			CulpritChar,
			/*bSuccessfullySensed=*/true,
			EGA_Tags::Verb_LethalAttack.GetTag().GetTagName(),
			CulpritChar->GetActorLocation());
	}
	else
	{
		FGameplayTagContainer LiveAppearanceTags;
		FGameplayTagContainer LiveStateTags;
		bool bLiveDisguised = false;
		if (IsValid(CulpritActor))
		{
			UEGA_SensoryTranscriberComponent::CollectActorAppearanceAndStateTags(
				CulpritActor,
				LiveAppearanceTags,
				LiveStateTags,
				bLiveDisguised,
				nullptr);
		}
		else if (IsValid(WorldPortProvider))
		{
			WorldPortProvider->GetActiveAppearanceTags(LiveAppearanceTags);
			bLiveDisguised = WorldPortProvider->IsCurrentlyDisguised();
		}
		if (bLiveDisguised) LiveStateTags.AddTag(EGA_Tags::State_Disguised);

		bWitnessRecorded = WitnessSensory->TranscribeWitnessedEvent(
			TrueCulpritId,
			LiveAppearanceTags,
			LiveStateTags,
			EGA_Tags::Verb_LethalAttack,
			VictimId,
			EGA_Tags::State_CorpseViolent,
			EffectiveAlleyTag,
			EffectiveDay,
			SharedIncidentId);

		if (bWitnessRecorded)
		{
			const FEGA_PerceivedSubjectIdentity PerceivedId = UEGA_SensoryTranscriberComponent::ResolvePerceivedSubjectIdentity(
				TrueCulpritId,
				LiveAppearanceTags,
				LiveStateTags,
				bLiveDisguised);
			if (UEGA_AgentComponent* WitnessAgent = WitnessNPC->GetAgentComponent())
			{
				WitnessAgent->ActiveStateTags.AddTag(EGA_Tags::State_Panicked);
				WitnessAgent->AuthorizedKnowledgeTags.AddTag(EGA_Tags::Knowledge_MurderClue);
				if (IsValid(CulpritActor))
				{
					WitnessAgent->SetLastPerceivedThreatActor(CulpritActor, /*bVisible=*/true, PerceivedId.PerceivedSubjectKey);
				}
				WitnessAgent->RefreshCachedAttitudeSnapshot(PerceivedId.PerceivedSubjectKey, /*bForceRefresh=*/true);
			}
		}
	}

	// 3) Let GuardDiscovererNPC perceive ONLY the violent corpse aftermath (0.85 CorpseOrSceneDiscovered, SubjectKey=None).
	bool bCorpseRecorded = false;
	AEGA_NPCAIController* GuardAIC = Cast<AEGA_NPCAIController>(GuardDiscovererNPC->GetController());
	if (IsValid(GuardAIC) && IsValid(CorpseProp))
	{
		bCorpseRecorded = GuardAIC->ProcessPerceivedActorStimulus(
			CorpseProp,
			/*bSuccessfullySensed=*/true,
			EGA_Tags::State_CorpseViolent.GetTag().GetTagName(),
			CorpseProp->GetActorLocation());
	}
	else
	{
		bCorpseRecorded = GuardSensory->TranscribeDiscoveredCorpseOrScene(
			VictimId,
			EGA_Tags::State_CorpseViolent,
			EffectiveAlleyTag,
			EffectiveDay,
			SharedIncidentId);
		if (bCorpseRecorded)
		{
			if (UEGA_AgentComponent* GuardAgent = GuardDiscovererNPC->GetAgentComponent())
			{
				const bool bIsTownGuard = GuardAgent->AuthorizedKnowledgeTags.HasTag(EGA_Tags::Knowledge_TownGuard)
					|| (IsValid(GuardAgent->CharacterCard) && GuardAgent->CharacterCard->KnowledgePermissionTags.HasTag(EGA_Tags::Knowledge_TownGuard));
				if (!bIsTownGuard) GuardAgent->ActiveStateTags.AddTag(EGA_Tags::State_Panicked);
				GuardAgent->AuthorizedKnowledgeTags.AddTag(EGA_Tags::Knowledge_MurderClue);
				GuardAgent->RefreshCachedAttitudeSnapshot(NAME_None, /*bForceRefresh=*/true);
			}
		}
	}

	return bWitnessRecorded && bCorpseRecorded;
}

int32 AEGA_SandboxArenaManager::TriggerTavernProximityGossipRound(int32 WorldDayIndex, float EncounterRadiusCm)
{
	if (!HasArenaAuthority()) return 0;
	UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(this);
	if (!IsValid(Harness)) return 0;

	const FVector TavernHub = IsValid(TavernBarStation) ? TavernBarStation->GetActorLocation() : GetActorLocation();
	if (IsValid(WitnessNPC))
	{
		WitnessNPC->SetActorLocation(TavernHub + FVector(120.0f, 40.0f, 0.0f));
		WitnessNPC->SyncSpatialStateToHarness(false);
	}
	if (IsValid(InnkeeperNPC))
	{
		InnkeeperNPC->SetActorLocation(TavernHub + FVector(0.0f, 0.0f, 0.0f));
		InnkeeperNPC->SyncSpatialStateToHarness(false);
	}
	if (IsValid(RumorCarrierNPC))
	{
		RumorCarrierNPC->SetActorLocation(TavernHub + FVector(180.0f, -60.0f, 0.0f));
		RumorCarrierNPC->SyncSpatialStateToHarness(false);
	}

	return Harness->ScanAndPropagateProximityGossip(FMath::Max(1, WorldDayIndex), FMath::Max(50.0f, EncounterRadiusCm));
}

bool AEGA_SandboxArenaManager::TriggerLockedCellarFetchAttempt(FName ActionName)
{
	if (!HasArenaAuthority()) return false;
	if (!IsValid(CellarDoor) || !IsValid(InnkeeperNPC)) return false;

	IEGA_WorldInteractablePort* DoorPort = Cast<IEGA_WorldInteractablePort>(
		CellarDoor->FindComponentByInterface(UEGA_WorldInteractablePort::StaticClass()));
	if (!DoorPort) return false;

	FString FailureReason;
	if (DoorPort->ExecutePortInteraction(InnkeeperNPC, ActionName, FString(), FailureReason)) return true;

	const FString EffectiveActionName = ActionName.IsNone() ? TEXT("Fetch_Ale") : ActionName.ToString();
	const FString EffectiveReason = FailureReason.IsEmpty() ? TEXT("Cellar_Door_Locked") : FailureReason;
	if (UEGA_AgentComponent* AgentComp = InnkeeperNPC->GetAgentComponent())
	{
		AgentComp->ReportActionFailure(EffectiveActionName, EffectiveReason);
	}
	return false;
}

void AEGA_SandboxArenaManager::TeardownSpawnedSandboxActors()
{
	if (IsValid(TavernBarStation) && TavernBarStation->IsOccupied())
	{
		TavernBarStation->VacateStation();
	}

	for (TObjectPtr<AActor>& SpawnedActor : DynamicallySpawnedActors)
	{
		if (IsValid(SpawnedActor)) SpawnedActor->Destroy();
	}
	DynamicallySpawnedActors.Empty();
}

// ================================================================================================
// Triple-Backend Switcher & Hexagonal World Port Provider
// ================================================================================================

UEGA_ShowcaseWorldPortProvider* AEGA_SandboxArenaManager::EnsureShowcaseWorldPortsBound()
{
	if (!IsValid(WorldPortProvider))
	{
		WorldPortProvider = NewObject<UEGA_ShowcaseWorldPortProvider>(this, TEXT("ShowcaseWorldPortProvider"));
		WorldPortProvider->SetOwningArenaManager(this);
		if (AEGA_ProvingGroundsBuilder* Builder = BoundProvingGroundsBuilder.Get(); IsValid(Builder))
		{
			WorldPortProvider->SeedFromShowcaseManifest(Builder->GetDefaultShowcaseStockManifest());
		}
		else
		{
			WorldPortProvider->InitializeDefaultShowcaseState();
		}
	}

	if (UEGA_MCPBridgeSubsystem* MCPBridge = UEGA_MCPBridgeSubsystem::Get(this))
	{
		MCPBridge->SetInventoryPort(WorldPortProvider);
		MCPBridge->RegisterNPCInventoryPort(TEXT("NPC_MerchantGarrick"), WorldPortProvider);
		MCPBridge->RegisterNPCInventoryPort(TEXT("NPC_InnkeeperTom"), WorldPortProvider);
		MCPBridge->SetQuestGuardPort(WorldPortProvider);
		MCPBridge->SetTimeWeatherPort(WorldPortProvider);
		MCPBridge->SetAppearancePort(WorldPortProvider);
	}

	if (UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(this))
	{
		Harness->SetQuestGuardPort(WorldPortProvider);
		Harness->SetTimeWeatherPort(WorldPortProvider);
	}

	return WorldPortProvider;
}

bool AEGA_SandboxArenaManager::IsAgyCliAvailableOnHost() const
{
	if (IsValid(ActiveAgyCliBackend)) return ActiveAgyCliBackend->IsAgyCliAvailableOnSystem();
	return UEGA_AgyCliBackendModule::IsSystemAgyCliInstalled();
}

FString AEGA_SandboxArenaManager::GetActiveBackendDisplayString() const
{
	switch (ActiveBackendMode)
	{
	case EEGA_ShowcaseBackendMode::CloudOrLocalHttpEndpoint:
		return TEXT("Colab / 本地开源 35B + System 1 (默认)");
	case EEGA_ShowcaseBackendMode::AgyCliSubscription:
		return TEXT("AGY CLI 订阅免Key (手动备选，本机全局MCP可能耗时较长)");
	case EEGA_ShowcaseBackendMode::ScenarioSimulator:
	default:
		return TEXT("离线高拟真情境仿真 (兜底秒回)");
	}
}

bool AEGA_SandboxArenaManager::IsConfiguredCloudOrLocalEndpoint(
	const FEGA_FeatureConfig& Config,
	const UEGA_InferencePoolSubsystem* InferencePool,
	FString* OutFallbackReason)
{
	const FString CleanUrl = Config.CloudEndpoint.ApiBaseUrl.TrimStartAndEnd();
	if (CleanUrl.IsEmpty())
	{
		if (OutFallbackReason) *OutFallbackReason = TEXT("尚未填写 Colab 隧道或本地端点 URL");
		return false;
	}

	const FString LowerHost = EGA_ShowcaseArenaInternal::ExtractHostFromHttpUrl(CleanUrl);
	if (LowerHost.IsEmpty() || LowerHost.Contains(TEXT(" ")))
	{
		if (OutFallbackReason) *OutFallbackReason = TEXT("端点 URL 格式无效 (需以 http:// 或 https:// 开头)");
		return false;
	}

	if (EGA_ShowcaseArenaInternal::IsPlaceholderHost(LowerHost))
	{
		if (OutFallbackReason) *OutFallbackReason = FString::Printf(TEXT("端点 (%s) 为示例占位地址"), *LowerHost);
		return false;
	}

	FString EffectiveKey;
	if (IsValid(InferencePool))
	{
		EffectiveKey = InferencePool->ResolveEffectiveApiKey(Config);
	}
	else if (!Config.CloudEndpoint.ApiKeyEnvVarName.IsEmpty())
	{
		EffectiveKey = FPlatformMisc::GetEnvironmentVariable(*Config.CloudEndpoint.ApiKeyEnvVarName);
	}
	EffectiveKey.TrimStartAndEndInline();

	if (EGA_ShowcaseArenaInternal::IsCommercialCloudHost(LowerHost) && EffectiveKey.IsEmpty())
	{
		if (OutFallbackReason)
		{
			*OutFallbackReason = FString::Printf(
				TEXT("商业云端占位端点 (%s) 尚未配置 API Key (%s)"),
				*LowerHost,
				*Config.CloudEndpoint.ApiKeyEnvVarName);
		}
		return false;
	}

	const bool bIsLocalhost = EGA_ShowcaseArenaInternal::IsLocalhostHost(LowerHost);
	if (!bIsLocalhost && !Config.CloudEndpoint.bAllowEmptyApiKey && EffectiveKey.IsEmpty())
	{
		if (OutFallbackReason)
		{
			*OutFallbackReason = FString::Printf(
				TEXT("非本地端点 (%s) 未启用免Key直连且缺少 %s"),
				*LowerHost,
				*Config.CloudEndpoint.ApiKeyEnvVarName);
		}
		return false;
	}

	return true;
}

EEGA_ShowcaseBackendMode AEGA_SandboxArenaManager::AutoDetectAndApplyDefaultBackendMode()
{
	if (!HasArenaAuthority()) return ActiveBackendMode;

	const FEGA_FeatureConfig& ActiveCfg = UEGA_DeveloperSettings::GetActiveConfig();
	const UEGA_InferencePoolSubsystem* InferencePool = UEGA_InferencePoolSubsystem::Get(this);

	FString FallbackReason;
	if (!IsConfiguredCloudOrLocalEndpoint(ActiveCfg, InferencePool, &FallbackReason))
	{
		++HealthProbeGeneration;
		bHealthProbeInProgress = false;
		bHasCompletedHealthProbe = false;
		LastEndpointHealthStatus = FEGA_EndpointHealthStatus();

		ApplyLLMBackendModeInternal(EEGA_ShowcaseBackendMode::ScenarioSimulator, TEXT(""), TEXT(""), TEXT(""), false);

		PushShowcaseToast(
			FString::Printf(
				TEXT("[离线兜底] %s -> 已启用离线高拟真情境仿真；在顶部填入 Colab 隧道 URL 并点 [应用并连接] 即可直连真 35B + System 1。"),
				*FallbackReason),
			FLinearColor(0.20f, 0.90f, 0.72f, 1.0f),
			7.0f);
		return EEGA_ShowcaseBackendMode::ScenarioSimulator;
	}

	ApplyLLMBackendModeInternal(EEGA_ShowcaseBackendMode::CloudOrLocalHttpEndpoint, TEXT(""), TEXT(""), TEXT(""), false);
	ProbeActiveEndpointHealth(true);

	PushShowcaseToast(
		FString::Printf(
			TEXT("[联网启动] 默认启用 [%s] (%s | %s)，正在异步探测 /v1/models 与 /system1/health..."),
			*GetActiveBackendDisplayString(),
			*ActiveCfg.CloudEndpoint.ApiBaseUrl,
			*ActiveCfg.CloudEndpoint.ModelName),
		FLinearColor(0.18f, 0.86f, 0.98f, 1.0f),
		5.5f);
	return EEGA_ShowcaseBackendMode::CloudOrLocalHttpEndpoint;
}

void AEGA_SandboxArenaManager::ProbeActiveEndpointHealth(bool bFallbackToSimulatorOnFailure)
{
	++HealthProbeGeneration;
	const uint64 ProbeGen = HealthProbeGeneration;

	if (!HasArenaAuthority()) return;
	UEGA_InferencePoolSubsystem* InferencePool = UEGA_InferencePoolSubsystem::Get(this);
	if (!IsValid(InferencePool) || InferencePool->HasMockInferenceDispatch() || !InferencePool->HasPoolAuthority())
	{
		bHealthProbeInProgress = false;
		return;
	}

	const FEGA_FeatureConfig ActiveCfg = UEGA_DeveloperSettings::GetActiveConfig();
	bHealthProbeInProgress = true;

	const TWeakObjectPtr<AEGA_SandboxArenaManager> SelfWeak(this);
	InferencePool->ProbeCloudEndpointHealthAsync(
		ActiveCfg,
		FOnEGAEndpointHealthProbed::CreateLambda(
			[SelfWeak, ProbeGen, bFallbackToSimulatorOnFailure](const FEGA_EndpointHealthStatus& Status)
			{
				AEGA_SandboxArenaManager* Self = SelfWeak.Get();
				if (!IsValid(Self)) return;
				if (ProbeGen != Self->HealthProbeGeneration) return;

				Self->LastEndpointHealthStatus = Status;
				Self->bHealthProbeInProgress = false;
				Self->bHasCompletedHealthProbe = true;

				if (Status.bSystem2Healthy)
				{
					// When an explicit probe succeeds while previously parked in ScenarioSimulator,
					// promote the active backend straight into CloudOrLocalHttpEndpoint so green health == live LLM.
					if (!bFallbackToSimulatorOnFailure && Self->ActiveBackendMode == EEGA_ShowcaseBackendMode::ScenarioSimulator)
					{
						Self->ApplyLLMBackendModeInternal(
							EEGA_ShowcaseBackendMode::CloudOrLocalHttpEndpoint,
							TEXT(""),
							TEXT(""),
							TEXT(""),
							false);
					}

					const FString ActiveModel = !Status.DiscoveredSystem2ModelId.IsEmpty()
						? Status.DiscoveredSystem2ModelId
						: UEGA_DeveloperSettings::GetActiveConfig().CloudEndpoint.ModelName;
					if (Status.bSystem1Healthy)
					{
						const FString S1Model = Status.System1ModelId.IsEmpty() ? TEXT("System1") : Status.System1ModelId;
						Self->PushShowcaseToast(
							FString::Printf(
								TEXT("[OK] Colab/本地双模型已连通！S2 [%s] (%.0fms) + S1 [%s] (%.0fms)"),
								*ActiveModel,
								Status.System2LatencyMs,
								*S1Model,
								Status.System1LatencyMs),
							FLinearColor(0.22f, 0.94f, 0.58f, 1.0f),
							5.5f);
					}
					else
					{
						Self->PushShowcaseToast(
							FString::Printf(
								TEXT("[OK] S2 已连通 [%s] (%.0fms)；远端 S1 未就绪 (%s) -> S1 自动降级本地规则"),
								*ActiveModel,
								Status.System2LatencyMs,
								*Status.System1ErrorMessage),
							FLinearColor(0.95f, 0.80f, 0.24f, 1.0f),
							5.5f);
					}
					return;
				}

				if (bFallbackToSimulatorOnFailure && Self->ActiveBackendMode == EEGA_ShowcaseBackendMode::CloudOrLocalHttpEndpoint)
				{
					Self->ApplyLLMBackendModeInternal(
						EEGA_ShowcaseBackendMode::ScenarioSimulator,
						TEXT(""),
						TEXT(""),
						TEXT(""),
						false);
					Self->PushShowcaseToast(
						FString::Printf(
							TEXT("[!] 启动健康探测失败 (%s) -> 已降级为 [离线仿真]；开启 Colab 后在顶部点 [应用并连接] 即可恢复联调。"),
							*Status.System2ErrorMessage),
						FLinearColor(0.98f, 0.56f, 0.18f, 1.0f),
						7.5f);
					return;
				}

				Self->PushShowcaseToast(
					FString::Printf(
						TEXT("[!] 端点探测未连通 (S2: %s | S1: %s)，请核对 Colab 隧道 URL 或切至 [离线仿真]。"),
						*Status.System2ErrorMessage,
						*Status.System1ErrorMessage),
					FLinearColor(0.98f, 0.42f, 0.28f, 1.0f),
					6.0f);
			}));
}

bool AEGA_SandboxArenaManager::ApplyLLMBackendModeInternal(
	EEGA_ShowcaseBackendMode NewMode,
	const FString& OptionalEndpointUrl,
	const FString& OptionalModelName,
	const FString& OptionalTransientApiKey,
	bool bPushSwitchToast)
{
	if (!HasArenaAuthority()) return false;
	UEGA_InferencePoolSubsystem* InferencePool = UEGA_InferencePoolSubsystem::Get(this);
	if (!IsValid(InferencePool)) return false;

	if (IsValid(ActiveAgyCliBackend)) ActiveAgyCliBackend->CancelAllActiveProcesses();
	InferencePool->CancelAllRequests();

	FEGA_FeatureConfig UpdatedConfig = UEGA_DeveloperSettings::GetActiveConfig();
	const FString PreviousOrigin = UEGA_InferencePoolSubsystem::NormalizeEndpointOrigin(UpdatedConfig.CloudEndpoint.ApiBaseUrl);
	if (UpdatedConfig.CoreAndTier.ActiveTier == EEGA_HardwareTier::Tier0_PureStateTree)
	{
		UpdatedConfig.CoreAndTier.ActiveTier = EEGA_HardwareTier::Tier3_CloudEndpoint;
	}
	const FString TrimmedUrl = OptionalEndpointUrl.TrimStartAndEnd();
	if (!TrimmedUrl.IsEmpty())
	{
		UpdatedConfig.CloudEndpoint.ApiBaseUrl = TrimmedUrl;
	}
	const FString TrimmedModel = OptionalModelName.TrimStartAndEnd();
	if (!TrimmedModel.IsEmpty())
	{
		UpdatedConfig.CloudEndpoint.ModelName = TrimmedModel;
	}
	const FString NewOrigin = UEGA_InferencePoolSubsystem::NormalizeEndpointOrigin(UpdatedConfig.CloudEndpoint.ApiBaseUrl);
	const bool bOriginChanged = (!NewOrigin.IsEmpty() && NewOrigin != PreviousOrigin);
	UEGA_DeveloperSettings::SetRuntimeConfigOverride(UpdatedConfig);
	bAppliedRuntimeConfigOverride = true;

	if (NewMode == EEGA_ShowcaseBackendMode::AgyCliSubscription)
	{
		if (!IsValid(ActiveAgyCliBackend))
		{
			ActiveAgyCliBackend = NewObject<UEGA_AgyCliBackendModule>(this, TEXT("ShowcaseAgyCliBackend"));
		}
		FString SavedModelId;
		FString SavedEffort;
		bool bSavedPersistentAcp = UpdatedConfig.CloudEndpoint.bUsePersistentAgyAcpServer;
		const bool bHasPrefs = UEGA_AgyCliBackendModule::LoadPlayerAgyCliPreferences(SavedModelId, SavedEffort, bSavedPersistentAcp);
		ActiveAgyCliBackend->bUsePersistentAcpServer = bHasPrefs ? bSavedPersistentAcp : UpdatedConfig.CloudEndpoint.bUsePersistentAgyAcpServer;
		ActiveAgyCliBackend->IsolatedAcpAppDataDirName = UpdatedConfig.CloudEndpoint.AgyAcpIsolatedAppDataDirName;
		ActiveAgyCliBackend->bDenyAllAcpToolPermissionRequests = true;
		if (!TrimmedModel.IsEmpty())
		{
			ActiveAgyCliBackend->OptionalModelFlag = TrimmedModel;
		}
		else if (bHasPrefs)
		{
			ActiveAgyCliBackend->OptionalModelFlag = SavedModelId;
		}
		if (bHasPrefs && !SavedEffort.IsEmpty())
		{
			ActiveAgyCliBackend->EffortLevel = SavedEffort;
		}
		else if (!UpdatedConfig.CloudEndpoint.AgyCliEffortLevel.IsEmpty())
		{
			ActiveAgyCliBackend->EffortLevel = UpdatedConfig.CloudEndpoint.AgyCliEffortLevel;
		}
		InferencePool->SetCustomLLMBackend(ActiveAgyCliBackend);
		if (ActiveAgyCliBackend->bUsePersistentAcpServer)
		{
			ActiveAgyCliBackend->WarmupPersistentAcpServerAsync();
		}
	}
	else if (NewMode == EEGA_ShowcaseBackendMode::ScenarioSimulator)
	{
		if (!IsValid(ActiveScenarioSimBackend))
		{
			ActiveScenarioSimBackend = NewObject<UEGA_ScenarioSimBackendModule>(this, TEXT("ShowcaseScenarioSimBackend"));
		}
		InferencePool->SetCustomLLMBackend(ActiveScenarioSimBackend);
	}
	else
	{
		InferencePool->ClearCustomLLMBackend();
		const FString TrimmedKey = OptionalTransientApiKey.TrimStartAndEnd();
		if (!TrimmedKey.IsEmpty())
		{
			InferencePool->SetRuntimeApiKeyOverrideForEndpoint(UpdatedConfig.CloudEndpoint.ApiBaseUrl, TrimmedKey);
		}
		else if (bOriginChanged || !TrimmedUrl.IsEmpty())
		{
			// Explicitly bind empty credential to the newly targeted origin so prior endpoint keys or OS env keys NEVER leak!
			InferencePool->SetRuntimeApiKeyOverrideForEndpoint(UpdatedConfig.CloudEndpoint.ApiBaseUrl, FString());
		}
	}

	ActiveBackendMode = NewMode;
	bBackendExplicitlyInitialized = true;

	if (AEGA_ProvingGroundsBuilder* Builder = BoundProvingGroundsBuilder.Get(); IsValid(Builder))
	{
		if (AEGA_InteractivePedestalActor* SwitcherPedestal = Builder->GetSwitchBackendModePedestal(); IsValid(SwitcherPedestal))
		{
			SwitcherPedestal->SetPedestalActiveState(
				NewMode != EEGA_ShowcaseBackendMode::ScenarioSimulator,
				FText::FromString(FString::Printf(TEXT("当前后端: %s"), *GetActiveBackendDisplayString())));
		}
	}

	if (bPushSwitchToast)
	{
		PushShowcaseToast(
			FString::Printf(TEXT("[S2后端] 已无感切换 System 2 推理后端 -> [%s]"), *GetActiveBackendDisplayString()),
			FLinearColor(0.18f, 0.86f, 0.98f, 1.0f),
			4.2f);
	}
	return true;
}

bool AEGA_SandboxArenaManager::SwitchActiveLLMBackendMode(
	EEGA_ShowcaseBackendMode NewMode,
	const FString& OptionalEndpointUrl,
	const FString& OptionalModelName,
	const FString& OptionalTransientApiKey)
{
	return ApplyLLMBackendModeInternal(
		NewMode,
		OptionalEndpointUrl,
		OptionalModelName,
		OptionalTransientApiKey,
		true);
}

EEGA_ShowcaseBackendMode AEGA_SandboxArenaManager::CycleActiveLLMBackendMode()
{
	EEGA_ShowcaseBackendMode NextMode = EEGA_ShowcaseBackendMode::ScenarioSimulator;
	switch (ActiveBackendMode)
	{
	case EEGA_ShowcaseBackendMode::CloudOrLocalHttpEndpoint:
		NextMode = EEGA_ShowcaseBackendMode::ScenarioSimulator;
		break;
	case EEGA_ShowcaseBackendMode::ScenarioSimulator:
		NextMode = EEGA_ShowcaseBackendMode::AgyCliSubscription;
		break;
	case EEGA_ShowcaseBackendMode::AgyCliSubscription:
	default:
		NextMode = EEGA_ShowcaseBackendMode::CloudOrLocalHttpEndpoint;
		break;
	}

	SwitchActiveLLMBackendMode(NextMode);
	return ActiveBackendMode;
}

void AEGA_SandboxArenaManager::ApplyShowcaseConfigAssetPreservingSavedEndpoint()
{
	if (!IsValid(ShowcaseConfigAsset))
	{
		ShowcaseConfigAsset = LoadObject<UEGA_ConfigDataAsset>(
			nullptr,
			TEXT("/EmbodiedGameAgent/Settings/DA_EGA_DefaultConfig.DA_EGA_DefaultConfig"));
	}
	if (!IsValid(ShowcaseConfigAsset)
		|| UEGA_DeveloperSettings::HasRuntimeConfigOverride()
		|| UEGA_DeveloperSettings::HasRuntimeAssetOverride())
	{
		return;
	}

	UEGA_DeveloperSettings::SetRuntimeAssetOverride(ShowcaseConfigAsset);
	bAppliedShowcaseConfigAssetOverride = true;

	const UEGA_DeveloperSettings* Settings = UEGA_DeveloperSettings::Get();
	if (!IsValid(Settings) || !Settings->OverrideConfigAsset.IsNull()) return;

	const FString SavedUrl = Settings->DefaultConfig.CloudEndpoint.ApiBaseUrl.TrimStartAndEnd();
	const FString AssetUrl = ShowcaseConfigAsset->Config.CloudEndpoint.ApiBaseUrl.TrimStartAndEnd();
	const FString AssetHost = EGA_ShowcaseArenaInternal::ExtractHostFromHttpUrl(AssetUrl);
	const bool bAssetHasCommercialOrPlaceholderUrl = !AssetHost.IsEmpty()
		&& (EGA_ShowcaseArenaInternal::IsCommercialCloudHost(AssetHost) || EGA_ShowcaseArenaInternal::IsPlaceholderHost(AssetHost));
	const bool bShouldClearLegacyAssetUrl = SavedUrl.IsEmpty() && bAssetHasCommercialOrPlaceholderUrl;
	const bool bHasCustomSavedUrl = !SavedUrl.IsEmpty() && !SavedUrl.Equals(AssetUrl, ESearchCase::IgnoreCase);

	const FString SavedModel = Settings->DefaultConfig.CloudEndpoint.ModelName.TrimStartAndEnd();
	const FString AssetModel = ShowcaseConfigAsset->Config.CloudEndpoint.ModelName.TrimStartAndEnd();
	const bool bShouldUpgradeLegacyAssetModel =
		AssetModel.Equals(TEXT("gemma-4-31b-it"), ESearchCase::IgnoreCase) && !SavedModel.IsEmpty();

	const float SavedS1TimeoutMs = FMath::Clamp(Settings->DefaultConfig.SensoryAndAntiAbuse.System1HttpTimeoutMs, 50.0f, 10000.0f);
	const float AssetS1TimeoutMs = ShowcaseConfigAsset->Config.SensoryAndAntiAbuse.System1HttpTimeoutMs;
	const bool bHasCustomS1Timeout = !FMath::IsNearlyEqual(SavedS1TimeoutMs, AssetS1TimeoutMs, 1.0f);
	const bool bHasCustomS1Mode =
		Settings->DefaultConfig.SensoryAndAntiAbuse.System1BackendMode != ShowcaseConfigAsset->Config.SensoryAndAntiAbuse.System1BackendMode;
	const float SavedReqTimeoutSec = FMath::Clamp(Settings->DefaultConfig.CloudEndpoint.RequestTimeoutSeconds, 5.0f, 180.0f);
	const bool bHasCustomReqTimeout = !FMath::IsNearlyEqual(SavedReqTimeoutSec, ShowcaseConfigAsset->Config.CloudEndpoint.RequestTimeoutSeconds, 0.5f);

	if (!bHasCustomSavedUrl && !bShouldClearLegacyAssetUrl && !bShouldUpgradeLegacyAssetModel && !bHasCustomS1Timeout && !bHasCustomS1Mode && !bHasCustomReqTimeout) return;

	FEGA_FeatureConfig MergedCfg = ShowcaseConfigAsset->Config;
	if (bHasCustomSavedUrl)
	{
		MergedCfg.CloudEndpoint.ApiBaseUrl = SavedUrl;
		MergedCfg.CloudEndpoint.bAllowEmptyApiKey = Settings->DefaultConfig.CloudEndpoint.bAllowEmptyApiKey;
	}
	else if (bShouldClearLegacyAssetUrl)
	{
		MergedCfg.CloudEndpoint.ApiBaseUrl.Reset();
		MergedCfg.CloudEndpoint.bAllowEmptyApiKey = Settings->DefaultConfig.CloudEndpoint.bAllowEmptyApiKey;
	}
	if (!SavedModel.IsEmpty() && (bHasCustomSavedUrl || bShouldClearLegacyAssetUrl || bShouldUpgradeLegacyAssetModel))
	{
		MergedCfg.CloudEndpoint.ModelName = SavedModel;
	}
	MergedCfg.SensoryAndAntiAbuse.System1BackendMode = Settings->DefaultConfig.SensoryAndAntiAbuse.System1BackendMode;
	MergedCfg.SensoryAndAntiAbuse.System1HttpTimeoutMs = SavedS1TimeoutMs;
	MergedCfg.CloudEndpoint.RequestTimeoutSeconds = SavedReqTimeoutSec;
	UEGA_DeveloperSettings::SetRuntimeConfigOverride(MergedCfg);
	bAppliedRuntimeConfigOverride = true;
}

bool AEGA_SandboxArenaManager::BindToProvingGroundsBuilder(AEGA_ProvingGroundsBuilder* InBuilder)
{
	if (!IsValid(InBuilder)) return false;

	if (!InBuilder->bHasBuilt && HasArenaAuthority())
	{
		InBuilder->BuildProvingGrounds();
	}

	BoundProvingGroundsBuilder = InBuilder;

	EnsureShowcaseWorldPortsBound();
	if (IsValid(WorldPortProvider))
	{
		WorldPortProvider->SeedFromShowcaseManifest(InBuilder->GetDefaultShowcaseStockManifest());
	}

	BindSubsystemDiagnosticDelegates();

	if (IsValid(InBuilder->GetTavernBarStation())) TavernBarStation = InBuilder->GetTavernBarStation();
	if (IsValid(InBuilder->GetCellarDoor())) CellarDoor = InBuilder->GetCellarDoor();
	if (IsValid(InBuilder->GetInnkeeperTomNPC())) InnkeeperNPC = InBuilder->GetInnkeeperTomNPC();
	if (IsValid(InBuilder->GetWitnessMaraNPC())) WitnessNPC = InBuilder->GetWitnessMaraNPC();
	if (IsValid(InBuilder->GetGuardRoderickNPC())) GuardDiscovererNPC = InBuilder->GetGuardRoderickNPC();
	if (IsValid(InBuilder->GetBardFinnNPC())) RumorCarrierNPC = InBuilder->GetBardFinnNPC();
	if (IsValid(InBuilder->GetMerchantGarrickNPC())) MerchantGarrickNPC = InBuilder->GetMerchantGarrickNPC();
	if (IsValid(InBuilder->GetCraftsmanOwenNPC())) CraftsmanOwenNPC = InBuilder->GetCraftsmanOwenNPC();
	if (IsValid(InBuilder->GetApprenticeLeoNPC())) ApprenticeLeoNPC = InBuilder->GetApprenticeLeoNPC();

	ApplyShowcaseConfigAssetPreservingSavedEndpoint();

	if (!IsValid(BartenderSkillAsset))
	{
		BartenderSkillAsset = LoadObject<UEGA_SkillDataAsset>(
			nullptr,
			TEXT("/EmbodiedGameAgent/Data/Skills/DA_EGA_Skill_Bartender.DA_EGA_Skill_Bartender"));
	}
	if (!IsValid(MerchantHaggleSkillAsset))
	{
		MerchantHaggleSkillAsset = LoadObject<UEGA_SkillDataAsset>(
			nullptr,
			TEXT("/EmbodiedGameAgent/Data/Skills/DA_EGA_Skill_MerchantHaggle.DA_EGA_Skill_MerchantHaggle"));
	}
	if (!IsValid(GuardInterrogationSkillAsset))
	{
		GuardInterrogationSkillAsset = LoadObject<UEGA_SkillDataAsset>(
			nullptr,
			TEXT("/EmbodiedGameAgent/Data/Skills/DA_EGA_Skill_GuardInterrogation.DA_EGA_Skill_GuardInterrogation"));
	}
	if (!IsValid(UniversalEmbodiedSkillAsset))
	{
		UniversalEmbodiedSkillAsset = LoadObject<UEGA_SkillDataAsset>(
			nullptr,
			TEXT("/EmbodiedGameAgent/Data/Skills/DA_EGA_Skill_UniversalEmbodied.DA_EGA_Skill_UniversalEmbodied"));
	}
	if (IsValid(UniversalEmbodiedSkillAsset))
	{
		if (IsValid(CraftsmanOwenNPC) && IsValid(CraftsmanOwenNPC->GetAgentComponent()))
		{
			CraftsmanOwenNPC->GetAgentComponent()->InnateSkills.AddUnique(UniversalEmbodiedSkillAsset);
		}
		if (IsValid(ApprenticeLeoNPC) && IsValid(ApprenticeLeoNPC->GetAgentComponent()))
		{
			ApprenticeLeoNPC->GetAgentComponent()->InnateSkills.AddUnique(UniversalEmbodiedSkillAsset);
		}
	}

	if (HasArenaAuthority())
	{
		EGA_ShowcaseArenaInternal::RegisterScopedDynamicSkillsOnNPCs(
			InnkeeperNPC,
			EnsureBartenderSkillAsset(),
			MerchantGarrickNPC,
			MerchantHaggleSkillAsset,
			GuardDiscovererNPC,
			GuardInterrogationSkillAsset);
	}

	// Enforce per-zone autonomous SocialGossipWalk spatial tethers even on pre-placed .umap NPCs so Bard Finn,
	// Zone 5 Bystanders, Witness Mara, and Distant LOD3 citizens never roam into and pollute other exhibition zones.
	if (IsValid(WitnessNPC) && IsValid(WitnessNPC->GetAgentComponent()))
	{
		UEGA_AgentComponent* WitnessAgent = WitnessNPC->GetAgentComponent();
		WitnessAgent->SetAutonomousGossipZoneConstraint(WitnessNPC->GetActorLocation(), 1400.0f, true, false);
		// Prevent pre-murder epistemic spoiler leakage or hardcoded cloak mentions even on older on-disk assets:
		WitnessAgent->AuthorizedKnowledgeTags.RemoveTag(EGA_Tags::Knowledge_MurderClue);
		bool bCardNeedsSanitize = false;
		if (IsValid(WitnessAgent->CharacterCard))
		{
			bCardNeedsSanitize = WitnessAgent->CharacterCard->CorePersona.Contains(TEXT("兜帽红斗篷"))
				|| WitnessAgent->CharacterCard->KnowledgePermissionTags.HasTag(EGA_Tags::Knowledge_MurderClue);
			for (const FEGA_PersonaOverrideRule& Rule : WitnessAgent->CharacterCard->PersonaOverrideRules)
			{
				if (Rule.OverridePromptSnippet.Contains(TEXT("斗篷")))
				{
					bCardNeedsSanitize = true;
					break;
				}
			}
		}
		if (bCardNeedsSanitize && IsValid(WitnessAgent->CharacterCard))
		{
			UEGA_CharacterCardDataAsset* CleanCard = DuplicateObject<UEGA_CharacterCardDataAsset>(WitnessAgent->CharacterCard, this);
			if (IsValid(CleanCard))
			{
				CleanCard->DisplayName = FText::FromString(TEXT("后巷洗碗工·玛拉"));
				CleanCard->CorePersona = TEXT("你是橡木桶酒馆后巷的洗碗女工玛拉，胆小老实、观察细致。严格只凭记忆槽中亲眼目击的真实事实与外貌说话，绝不未卜先知或无中生有冤枉路人；唯有确实目击行凶且眼前人外貌吻合时，才惊恐指认并高呼守卫。");
				CleanCard->KnowledgePermissionTags.RemoveTag(EGA_Tags::Knowledge_MurderClue);
				for (FEGA_PersonaOverrideRule& Rule : CleanCard->PersonaOverrideRules)
				{
					if (Rule.OverridePromptSnippet.Contains(TEXT("斗篷")))
					{
						Rule.OverridePromptSnippet = TEXT("惊魂未定声音发颤，紧盯记忆中目击的凶手特征随时准备呼救撤离。");
					}
				}
				WitnessAgent->CharacterCard = CleanCard;
			}
		}
	}
	if (IsValid(GuardDiscovererNPC) && IsValid(GuardDiscovererNPC->GetAgentComponent()))
	{
		UEGA_AgentComponent* GuardAgent = GuardDiscovererNPC->GetAgentComponent();
		GuardAgent->AuthorizedKnowledgeTags.RemoveTag(EGA_Tags::Knowledge_MurderClue);
		if (IsValid(GuardAgent->CharacterCard)
			&& (GuardAgent->CharacterCard->KnowledgePermissionTags.HasTag(EGA_Tags::Knowledge_MurderClue)
				|| GuardAgent->CharacterCard->CorePersona.Contains(TEXT("染血银匕首"))))
		{
			UEGA_CharacterCardDataAsset* CleanGuardCard = DuplicateObject<UEGA_CharacterCardDataAsset>(GuardAgent->CharacterCard, this);
			if (IsValid(CleanGuardCard))
			{
				CleanGuardCard->CorePersona = TEXT("你是橡木镇治安队长罗德里克，冷峻铁面、严守程序正义。严格只凭记忆槽记录的巡逻见闻、目击证词与呈堂物证办案；记忆槽未记录命案时绝不无据臆断或编造凶案，发现现场后未见凶手正脸也绝不妄断，唯凭确凿人证物证果断缉拿。");
				CleanGuardCard->KnowledgePermissionTags.RemoveTag(EGA_Tags::Knowledge_MurderClue);
				GuardAgent->CharacterCard = CleanGuardCard;
			}
		}
	}
	if (IsValid(RumorCarrierNPC) && IsValid(RumorCarrierNPC->GetAgentComponent()))
	{
		RumorCarrierNPC->GetAgentComponent()->SetAutonomousGossipZoneConstraint(RumorCarrierNPC->GetActorLocation(), 1100.0f, true, false);
	}
	if (IsValid(CraftsmanOwenNPC) && IsValid(CraftsmanOwenNPC->GetAgentComponent()))
	{
		CraftsmanOwenNPC->GetAgentComponent()->SetAutonomousGossipZoneConstraint(FVector(0.0f, -3150.0f, 98.0f), 1300.0f, true, true);
	}
	if (IsValid(ApprenticeLeoNPC) && IsValid(ApprenticeLeoNPC->GetAgentComponent()))
	{
		ApprenticeLeoNPC->GetAgentComponent()->SetAutonomousGossipZoneConstraint(FVector(0.0f, -3150.0f, 98.0f), 1300.0f, true, true);
	}
	for (AEGA_TavernNPCCharacter* Bystander : InBuilder->GetZone5BystanderNPCs())
	{
		if (IsValid(Bystander) && IsValid(Bystander->GetAgentComponent()))
		{
			Bystander->GetAgentComponent()->SetAutonomousGossipZoneConstraint(Bystander->GetActorLocation(), 900.0f, true, false);
		}
	}
	for (AEGA_TavernNPCCharacter* DistantCitizen : InBuilder->GetLOD3DistantCrowdNPCs())
	{
		if (IsValid(DistantCitizen) && IsValid(DistantCitizen->GetAgentComponent()))
		{
			DistantCitizen->GetAgentComponent()->SetAutonomousGossipZoneConstraint(DistantCitizen->GetActorLocation(), 1200.0f, true, false);
		}
	}

	if (IsValid(TavernBarStation) && IsValid(BartenderSkillAsset))
	{
		TavernBarStation->StationSkills.AddUnique(BartenderSkillAsset);
		if (IsValid(InnkeeperNPC)) TavernBarStation->OccupyStation(InnkeeperNPC);
	}
	if (AEGA_SandboxSmartObjectStation* MerchantStation = InBuilder->GetMerchantBoothStation(); IsValid(MerchantStation) && IsValid(MerchantHaggleSkillAsset))
	{
		MerchantStation->StationSkills.AddUnique(MerchantHaggleSkillAsset);
		if (IsValid(MerchantGarrickNPC)) MerchantStation->OccupyStation(MerchantGarrickNPC);
	}
	if (AEGA_SandboxSmartObjectStation* GuardStation = InBuilder->GetGuardDeskStation(); IsValid(GuardStation) && IsValid(GuardInterrogationSkillAsset))
	{
		GuardStation->StationSkills.AddUnique(GuardInterrogationSkillAsset);
		if (IsValid(GuardDiscovererNPC)) GuardStation->OccupyStation(GuardDiscovererNPC);
	}

	if (!IsValid(TavernLorebookAsset))
	{
		TavernLorebookAsset = LoadObject<UEGA_LorebookDataAsset>(
			nullptr,
			TEXT("/EmbodiedGameAgent/Data/Lorebooks/DA_EGA_Lore_OakhavenTavern.DA_EGA_Lore_OakhavenTavern"));
	}

	if (IsValid(TavernLorebookAsset))
	{
		bool bLoreNeedsSanitize = false;
		for (const FEGA_LorebookEntry& Entry : TavernLorebookAsset->Entries)
		{
			if (Entry.ContentSnippet.Contains(TEXT("兜帽红斗篷")))
			{
				bLoreNeedsSanitize = true;
				break;
			}
		}
		if (bLoreNeedsSanitize)
		{
			if (UEGA_LorebookDataAsset* CleanLore = DuplicateObject<UEGA_LorebookDataAsset>(TavernLorebookAsset, this))
			{
				for (FEGA_LorebookEntry& Entry : CleanLore->Entries)
				{
					if (Entry.ContentSnippet.Contains(TEXT("兜帽红斗篷")))
					{
						Entry.ContentSnippet = TEXT("【后巷命案密档】行商万斯在酒馆后巷遇害，致命创口带有银质血槽特征；目击证词记录的凶手外貌与现场遗落的染血银匕首是锁定真凶的关键线索。");
					}
				}
				TavernLorebookAsset = CleanLore;
			}
		}

		for (AEGA_TavernNPCCharacter* SpawnedNPC : InBuilder->GetAllSpawnedNPCs())
		{
			if (!IsValid(SpawnedNPC) || !IsValid(SpawnedNPC->GetAgentComponent())) continue;
			if (!IsValid(SpawnedNPC->GetAgentComponent()->Lorebook) || bLoreNeedsSanitize)
			{
				SpawnedNPC->GetAgentComponent()->Lorebook = TavernLorebookAsset;
			}
		}
	}

	for (AEGA_TavernNPCCharacter* SpawnedNPC : InBuilder->GetAllSpawnedNPCs())
	{
		if (!IsValid(SpawnedNPC)) continue;
		if (UEGA_SensoryTranscriberComponent* Sensory = SpawnedNPC->GetSensoryTranscriberComponent())
		{
			Sensory->TimeWeatherPort = WorldPortProvider;
		}
		if (HasArenaAuthority()) SpawnedNPC->SyncSpatialStateToHarness(false);
	}

	UnbindPedestalDelegates();
	for (AEGA_InteractivePedestalActor* Pedestal : InBuilder->GetAllPedestals())
	{
		if (!IsValid(Pedestal)) continue;
		const FDelegateHandle Handle = Pedestal->OnPedestalTriggered.AddUObject(
			this,
			&AEGA_SandboxArenaManager::HandlePedestalTriggered);
		BoundPedestalHandles.Add(Pedestal, Handle);
	}

	if (!bBackendExplicitlyInitialized)
	{
		AutoDetectAndApplyDefaultBackendMode();
	}

	return true;
}

void AEGA_SandboxArenaManager::SetMasterEmergentEngineEnabled(bool bEnable)
{
	if (!HasArenaAuthority()) return;
	FEGA_FeatureConfig ActiveCfg = UEGA_DeveloperSettings::GetActiveConfig();
	ActiveCfg.CoreAndTier.bEnableEmergentAgentEngine = bEnable;
	if (bEnable && ActiveCfg.CoreAndTier.ActiveTier == EEGA_HardwareTier::Tier0_PureStateTree)
	{
		ActiveCfg.CoreAndTier.ActiveTier = EEGA_HardwareTier::Tier3_CloudEndpoint;
	}
	UEGA_DeveloperSettings::SetRuntimeConfigOverride(ActiveCfg);
	bAppliedRuntimeConfigOverride = true;

	PushShowcaseToast(
		bEnable
			? TEXT("[OK] 具身智能引擎总开关已开启 (bEnableEmergentAgentEngine = true)")
			: TEXT("[OFF] 具身智能引擎总开关已关闭 -> 全链路 0ms 短路降级为纯 StateTree 静态对话！"),
		bEnable ? FLinearColor(0.18f, 0.92f, 0.56f, 1.0f) : FLinearColor(0.95f, 0.58f, 0.16f, 1.0f),
		4.5f);
}

void AEGA_SandboxArenaManager::SetStructuredOutputsJsonSchemaEnabled(bool bEnable)
{
	if (!HasArenaAuthority()) return;
	FEGA_FeatureConfig ActiveCfg = UEGA_DeveloperSettings::GetActiveConfig();
	ActiveCfg.CloudEndpoint.bUseStructuredOutputsJsonSchema = bEnable;
	UEGA_DeveloperSettings::SetRuntimeConfigOverride(ActiveCfg);
	bAppliedRuntimeConfigOverride = true;

	if (IsValid(ActiveAgyCliBackend)) ActiveAgyCliBackend->bEnforceJsonSchemaFlag = bEnable;

	PushShowcaseToast(
		bEnable
			? TEXT("[Schema] 已启用 Structured Outputs JSON Schema 硬约束")
			: TEXT("[Schema] 已放宽外部 JSON Schema 标志 (允许 <think> 内心独白自由流式先导)"),
		FLinearColor(0.36f, 0.78f, 0.98f, 1.0f),
		3.8f);
}

void AEGA_SandboxArenaManager::SetCloudAllowEmptyApiKeyEnabled(bool bEnable)
{
	if (!HasArenaAuthority()) return;
	FEGA_FeatureConfig ActiveCfg = UEGA_DeveloperSettings::GetActiveConfig();
	ActiveCfg.CloudEndpoint.bAllowEmptyApiKey = bEnable;
	UEGA_DeveloperSettings::SetRuntimeConfigOverride(ActiveCfg);
	bAppliedRuntimeConfigOverride = true;
}

void AEGA_SandboxArenaManager::SetSystem1BackendModeRuntime(EEGA_System1BackendMode NewMode)
{
	if (!HasArenaAuthority()) return;
	FEGA_FeatureConfig ActiveCfg = UEGA_DeveloperSettings::GetActiveConfig();
	ActiveCfg.SensoryAndAntiAbuse.System1BackendMode = NewMode;
	UEGA_DeveloperSettings::SetRuntimeConfigOverride(ActiveCfg);
	bAppliedRuntimeConfigOverride = true;
}

EEGA_System1BackendMode AEGA_SandboxArenaManager::CycleSystem1BackendModeRuntime()
{
	const EEGA_System1BackendMode Cur = UEGA_DeveloperSettings::GetActiveConfig().SensoryAndAntiAbuse.System1BackendMode;
	EEGA_System1BackendMode Next = EEGA_System1BackendMode::AutoColabOrLocalRule;
	switch (Cur)
	{
	case EEGA_System1BackendMode::AutoColabOrLocalRule:
		Next = EEGA_System1BackendMode::ColabRemoteHttp;
		break;
	case EEGA_System1BackendMode::ColabRemoteHttp:
		Next = EEGA_System1BackendMode::LocalHeuristicRule;
		break;
	case EEGA_System1BackendMode::LocalHeuristicRule:
	case EEGA_System1BackendMode::LocalNNEOnnxReserved:
	default:
		Next = EEGA_System1BackendMode::AutoColabOrLocalRule;
		break;
	}
	SetSystem1BackendModeRuntime(Next);
	return Next;
}

void AEGA_SandboxArenaManager::SetSystem1HttpTimeoutMsRuntime(float NewTimeoutMs)
{
	if (!HasArenaAuthority()) return;
	FEGA_FeatureConfig ActiveCfg = UEGA_DeveloperSettings::GetActiveConfig();
	ActiveCfg.SensoryAndAntiAbuse.System1HttpTimeoutMs = FMath::Clamp(NewTimeoutMs, 50.0f, 10000.0f);
	UEGA_DeveloperSettings::SetRuntimeConfigOverride(ActiveCfg);
	bAppliedRuntimeConfigOverride = true;
}

bool AEGA_SandboxArenaManager::SaveCloudEndpointSettingsPersistent(
	const FString& InApiBaseUrl,
	const FString& InModelName,
	bool bInAllowEmptyApiKey,
	EEGA_System1BackendMode InSystem1BackendMode,
	float InSystem1HttpTimeoutMs)
{
	if (!HasArenaAuthority()) return false;

	const FString CleanUrl = InApiBaseUrl.TrimStartAndEnd();
	const FString CleanModel = InModelName.TrimStartAndEnd();

	FEGA_FeatureConfig ActiveCfg = UEGA_DeveloperSettings::GetActiveConfig();
	if (!CleanUrl.IsEmpty()) ActiveCfg.CloudEndpoint.ApiBaseUrl = CleanUrl;
	if (!CleanModel.IsEmpty()) ActiveCfg.CloudEndpoint.ModelName = CleanModel;
	ActiveCfg.CloudEndpoint.bAllowEmptyApiKey = bInAllowEmptyApiKey;
	ActiveCfg.SensoryAndAntiAbuse.System1BackendMode = InSystem1BackendMode;
	if (InSystem1HttpTimeoutMs > 0.0f)
	{
		ActiveCfg.SensoryAndAntiAbuse.System1HttpTimeoutMs = FMath::Clamp(InSystem1HttpTimeoutMs, 50.0f, 10000.0f);
	}
	UEGA_DeveloperSettings::SetRuntimeConfigOverride(ActiveCfg);
	bAppliedRuntimeConfigOverride = true;

	if (IsValid(ActiveAgyCliBackend) && !CleanModel.IsEmpty()) ActiveAgyCliBackend->OptionalModelFlag = CleanModel;

	UEGA_DeveloperSettings* MutableSettings = GetMutableDefault<UEGA_DeveloperSettings>();
	if (!IsValid(MutableSettings)) return false;

	// Never write any API key to config; persist only endpoint URL, model identifier, empty-key policy, S1 mode, and S1 timeout.
	MutableSettings->DefaultConfig.CloudEndpoint.ApiBaseUrl = ActiveCfg.CloudEndpoint.ApiBaseUrl;
	MutableSettings->DefaultConfig.CloudEndpoint.ModelName = ActiveCfg.CloudEndpoint.ModelName;
	MutableSettings->DefaultConfig.CloudEndpoint.bAllowEmptyApiKey = bInAllowEmptyApiKey;
	MutableSettings->DefaultConfig.SensoryAndAntiAbuse.System1BackendMode = InSystem1BackendMode;
	MutableSettings->DefaultConfig.SensoryAndAntiAbuse.System1HttpTimeoutMs = ActiveCfg.SensoryAndAntiAbuse.System1HttpTimeoutMs;
	MutableSettings->SaveConfig();
	MutableSettings->TryUpdateDefaultConfigFile();

	PushShowcaseToast(
		FString::Printf(
			TEXT("[已保存] URL=%s | Model=%s | S1超时=%.0fms | 免Key=%s (密钥绝不落盘)"),
			*ActiveCfg.CloudEndpoint.ApiBaseUrl,
			*ActiveCfg.CloudEndpoint.ModelName,
			ActiveCfg.SensoryAndAntiAbuse.System1HttpTimeoutMs,
			bInAllowEmptyApiKey ? TEXT("开") : TEXT("关")),
		FLinearColor(0.24f, 0.94f, 0.64f, 1.0f),
		4.8f);
	return true;
}

void AEGA_SandboxArenaManager::ApplyEndpointConnectionParameters(
	const FString& InApiBaseUrl,
	const FString& InModelName,
	const FString& InTransientApiKey)
{
	if (!HasArenaAuthority()) return;
	FEGA_FeatureConfig ActiveCfg = UEGA_DeveloperSettings::GetActiveConfig();
	if (!InApiBaseUrl.TrimStartAndEnd().IsEmpty())
	{
		ActiveCfg.CloudEndpoint.ApiBaseUrl = InApiBaseUrl.TrimStartAndEnd();
	}
	if (!InModelName.TrimStartAndEnd().IsEmpty())
	{
		ActiveCfg.CloudEndpoint.ModelName = InModelName.TrimStartAndEnd();
	}
	UEGA_DeveloperSettings::SetRuntimeConfigOverride(ActiveCfg);
	bAppliedRuntimeConfigOverride = true;

	if (IsValid(ActiveAgyCliBackend))
	{
		ActiveAgyCliBackend->OptionalModelFlag = InModelName.TrimStartAndEnd();
	}

	if (UEGA_InferencePoolSubsystem* Pool = UEGA_InferencePoolSubsystem::Get(this))
	{
		Pool->SetRuntimeApiKeyOverrideForEndpoint(ActiveCfg.CloudEndpoint.ApiBaseUrl, InTransientApiKey.TrimStartAndEnd());
	}

	PushShowcaseToast(
		FString::Printf(
			TEXT("[连接] 已更新端点参数: URL=%s | Model=%s (密钥仅驻留内存，绝不落盘)"),
			*ActiveCfg.CloudEndpoint.ApiBaseUrl,
			*ActiveCfg.CloudEndpoint.ModelName),
		FLinearColor(0.24f, 0.88f, 0.74f, 1.0f),
		4.0f);
}

void AEGA_SandboxArenaManager::SyncPlayerShowcaseState(
	bool bDisguised,
	bool bBloodyDaggerPresented,
	AActor* PlayerCharacterActor)
{
	EnsureShowcaseWorldPortsBound();
	if (IsValid(WorldPortProvider))
	{
		WorldPortProvider->SetPlayerDisguiseActive(bDisguised);
		WorldPortProvider->SetPlayerBloodyDaggerActive(bBloodyDaggerPresented);
	}

	if (AEGA_ProvingGroundsBuilder* Builder = BoundProvingGroundsBuilder.Get(); IsValid(Builder))
	{
		if (AEGA_InteractivePedestalActor* DisguisePed = Builder->GetToggleDisguisePedestal(); IsValid(DisguisePed))
		{
			DisguisePed->SetPedestalActiveState(
				bDisguised,
				FText::FromString(bDisguised ? TEXT("当前身份: [乔装] Disguised_MaskHood_RedCloak") : TEXT("当前身份: 真实面容 Player")));
		}
		if (AEGA_InteractivePedestalActor* DaggerPed = Builder->GetToggleBloodyDaggerPedestal(); IsValid(DaggerPed))
		{
			DaggerPed->SetPedestalActiveState(
				bBloodyDaggerPresented,
				FText::FromString(bBloodyDaggerPresented ? TEXT("当前证物: [已举起] 染血银匕首") : TEXT("当前证物: 未出示")));
		}
	}

	if (HasArenaAuthority())
	{
		auto RefreshNPCPerceptionAndEvidence = [PlayerCharacterActor, bBloodyDaggerPresented](AEGA_TavernNPCCharacter* NPC)
		{
			if (!IsValid(NPC)) return;
			if (AEGA_NPCAIController* AIC = Cast<AEGA_NPCAIController>(NPC->GetController()); IsValid(AIC))
			{
				AIC->RefreshPerceivedThreatsFromSight(PlayerCharacterActor);
			}
			// Stowing the physical evidence clears stale held-evidence cache; presenting it is perceived face-to-face during dialogue.
			if (!bBloodyDaggerPresented)
			{
				if (UEGA_SensoryTranscriberComponent* Sensory = NPC->GetSensoryTranscriberComponent())
				{
					Sensory->ClearLastPresentedEvidence();
				}
			}
		};

		if (AEGA_ProvingGroundsBuilder* Builder = BoundProvingGroundsBuilder.Get(); IsValid(Builder))
		{
			for (AEGA_TavernNPCCharacter* SpawnedNPC : Builder->GetAllSpawnedNPCs())
			{
				RefreshNPCPerceptionAndEvidence(SpawnedNPC);
			}
		}
		else
		{
			RefreshNPCPerceptionAndEvidence(WitnessNPC);
			RefreshNPCPerceptionAndEvidence(GuardDiscovererNPC);
		}
	}
}

void AEGA_SandboxArenaManager::NotifyPlayerFocusedDialogueNPC(FName InNPCId)
{
	if (!InNPCId.IsNone()) LastFocusedDialogueNPCId = InNPCId;
}

void AEGA_SandboxArenaManager::NotifyDialogueTurnSubmitted(FName InNPCId, const FGuid& RequestId)
{
	if (InNPCId.IsNone()) return;

	LastFocusedDialogueNPCId = InNPCId;
	if (RequestId.IsValid())
	{
		ActiveRequestNPCMap.Add(RequestId, InNPCId);
	}

	FEGA_NPCLiveBrainXRaySnapshot& Snap = LiveXRayByNPC.FindOrAdd(InNPCId);
	Snap.NPCId = InNPCId;
	const bool bSameTurnIdBinding = RequestId.IsValid() && Snap.LastRequestId == RequestId;
	const bool bStartingFreshTurn = !RequestId.IsValid() || (!bSameTurnIdBinding && !Snap.bIsStreaming);
	if (RequestId.IsValid()) Snap.LastRequestId = RequestId;

	if (bStartingFreshTurn)
	{
		Snap.StreamingSpeechText.Reset();
		Snap.Subtext.Reset();
		Snap.ThinkTraceText.Reset();
		Snap.LastErrorMessage.Reset();
		Snap.bHasSystem2Embodiment = false;
		Snap.bHasSystem1Snapshot = false;
		Snap.System1SourceLabel.Reset();
		Snap.System1LatencyMs = 0.0f;
		Snap.System1JailbreakScore = 0.0f;
		Snap.System1ReflexEmotion = EEGA_FaceEmotion::Neutral;
		Snap.System1ReflexGesture = EEGA_GestureIntent::None;
		Snap.System1SkillIntentTag = FGameplayTag();
		Snap.System1MountedSkillTag = FGameplayTag();
		Snap.System1OffenseScore = 0.0f;
		Snap.bSystem1TriggeredPreTTFT = false;
		Snap.bSystem1InjectedOffenseBias = false;
	}
	Snap.bIsStreaming = true;
}

void AEGA_SandboxArenaManager::NotifyDialogueTurnResolvedOrBlocked(FName InNPCId, const FString& OptionalErrorOrStatus)
{
	if (InNPCId.IsNone()) return;

	FEGA_NPCLiveBrainXRaySnapshot& Snap = LiveXRayByNPC.FindOrAdd(InNPCId);
	Snap.NPCId = InNPCId;
	Snap.bIsStreaming = false;
	if (!OptionalErrorOrStatus.IsEmpty()
		&& !OptionalErrorOrStatus.Equals(TEXT("StreamingInProgress"), ESearchCase::IgnoreCase))
	{
		if (Snap.StreamingSpeechText.IsEmpty()) Snap.StreamingSpeechText = OptionalErrorOrStatus;
	}
}

bool AEGA_SandboxArenaManager::ExecuteShowcaseExperimentByIndex(int32 ExperimentIndex1To7, AActor* OptionalInteractor)
{
	switch (ExperimentIndex1To7)
	{
	case 1: return ExecuteShowcasePedestalAction(EEGA_PedestalActionType::ToggleCellarDoorLock, OptionalInteractor);
	case 2: return ExecuteShowcasePedestalAction(EEGA_PedestalActionType::TogglePlayerDisguise, OptionalInteractor);
	case 3: return ExecuteShowcasePedestalAction(EEGA_PedestalActionType::TriggerAlleyMurderAndCorpse, OptionalInteractor);
	case 4: return ExecuteShowcasePedestalAction(EEGA_PedestalActionType::ToggleHeldBloodyDagger, OptionalInteractor);
	case 5: return ExecuteShowcasePedestalAction(EEGA_PedestalActionType::TriggerGossipWaveAndConflict, OptionalInteractor);
	case 6: return ExecuteShowcasePedestalAction(EEGA_PedestalActionType::TriggerLOD1BystanderBatch, OptionalInteractor);
	case 7: return ExecuteShowcasePedestalAction(EEGA_PedestalActionType::AdvanceDayAndSleepRumination, OptionalInteractor);
	default: return false;
	}
}

bool AEGA_SandboxArenaManager::ExecuteShowcasePedestalAction(EEGA_PedestalActionType ActionType, AActor* OptionalInteractor)
{
	EnsureShowcaseWorldPortsBound();
	AEGA_ProvingGroundsBuilder* Builder = BoundProvingGroundsBuilder.Get();

	AEGA_ProvingGroundsCharacter* PlayerChar = Cast<AEGA_ProvingGroundsCharacter>(OptionalInteractor);
	if (!IsValid(PlayerChar))
	{
		if (UWorld* WorldPtr = GetWorld())
		{
			for (TActorIterator<AEGA_ProvingGroundsCharacter> It(WorldPtr); It; ++It)
			{
				if (IsValid(*It))
				{
					PlayerChar = *It;
					break;
				}
			}
		}
	}

	switch (ActionType)
	{
	case EEGA_PedestalActionType::ToggleCellarDoorLock:
	{
		if (!IsValid(CellarDoor)) return false;
		const bool bNewLocked = !CellarDoor->IsCellarLocked();
		CellarDoor->SetCellarLocked(bNewLocked);
		if (IsValid(Builder) && IsValid(Builder->GetToggleCellarLockPedestal()))
		{
			Builder->GetToggleCellarLockPedestal()->SetPedestalActiveState(
				!bNewLocked,
				FText::FromString(bNewLocked ? TEXT("当前状态: [已上锁] (触发 @Depth 0 失败)") : TEXT("当前状态: [已解锁] (绿灯放行)")));
		}
		PushShowcaseToast(
			bNewLocked
				? TEXT("[展区1 | 门锁] 后院酒窖铁门已上锁 (红灯)！去向老汤姆点陈年麦酒观察 @Depth 0 受阻即兴解释。")
				: TEXT("[展区1 | 门锁] 后院酒窖铁门已解锁 (绿灯)！老汤姆现在可顺利进入酒窖取酒。"),
			bNewLocked ? FLinearColor(0.95f, 0.36f, 0.22f, 1.0f) : FLinearColor(0.20f, 0.92f, 0.48f, 1.0f));
		return true;
	}

	case EEGA_PedestalActionType::TogglePlayerDisguise:
	{
		const bool bTargetDisguise = IsValid(PlayerChar)
			? !PlayerChar->IsDisguiseEquipped()
			: !(IsValid(WorldPortProvider) && WorldPortProvider->IsPlayerDisguiseActive());
		if (IsValid(PlayerChar))
		{
			PlayerChar->SetDisguiseEquipped(bTargetDisguise);
		}
		else
		{
			SyncPlayerShowcaseState(
				bTargetDisguise,
				IsValid(WorldPortProvider) && WorldPortProvider->IsPlayerBloodyDaggerActive(),
				nullptr);
		}
		PushShowcaseToast(
			bTargetDisguise
				? TEXT("[展区2 | 乔装] 已披上兜帽红斗篷！外观感知键切换为 Disguised_MaskHood_RedCloak，彻底隔离真实身份。")
				: TEXT("[展区2 | 乔装] 已脱下乔装斗篷！恢复真实身份 Player，验证目击者绝不全知穿帮。"),
			FLinearColor(0.90f, 0.30f, 0.48f, 1.0f));
		return true;
	}

	case EEGA_PedestalActionType::TriggerAlleyMurderAndCorpse:
	{
		const int32 CurrentDay = IsValid(WorldPortProvider) ? WorldPortProvider->GetCurrentDayIndex() : 1;
		FName CanonicalCulpritKey = TEXT("Player");
		if (IsValid(PlayerChar))
		{
			if (const AEGA_ProvingGroundsPlayerController* ShowcasePC = Cast<AEGA_ProvingGroundsPlayerController>(PlayerChar->GetController());
				IsValid(ShowcasePC) && IsValid(ShowcasePC->GetPlayerDialogueComponent()))
			{
				const FName ControllerKey = ShowcasePC->GetPlayerDialogueComponent()->ResolveCanonicalServerSubjectKey();
				if (!ControllerKey.IsNone()) CanonicalCulpritKey = ControllerKey;
			}
		}

		// Resolve the culprit's ACTUAL live perceived identity (disguised vs unmasked) — zero Red Cloak hardcoding!
		const FEGA_PerceivedSubjectIdentity ActualIdentity = IsValid(PlayerChar)
			? UEGA_SensoryTranscriberComponent::ResolvePerceivedSubjectIdentityFromActor(PlayerChar, CanonicalCulpritKey)
			: (IsValid(WorldPortProvider)
				? UEGA_SensoryTranscriberComponent::ResolvePerceivedSubjectIdentity(
					CanonicalCulpritKey,
					TScriptInterface<IEGA_AppearancePort>(WorldPortProvider))
				: FEGA_PerceivedSubjectIdentity());
		const FName PerceivedKey = !ActualIdentity.PerceivedSubjectKey.IsNone()
			? ActualIdentity.PerceivedSubjectKey
			: CanonicalCulpritKey;

		// Stage the physical alley murder + corpse prop and let EGA's real perception & ST_EGA_NPCMaster drive all
		// emotional reflexes, threat tracking, panic flee, and dialogue responses emergently (zero scripted barks/plans!).
		const bool bOk = TriggerAlleyMurderAndCorpseDiscoveryScenario(CanonicalCulpritKey, TEXT("Merchant_Vance"), CurrentDay, PlayerChar);
		if (IsValid(Builder) && IsValid(Builder->GetTriggerMurderPedestal()))
		{
			Builder->GetTriggerMurderPedestal()->SetPedestalActiveState(
				bOk,
				FText::FromString(bOk
					? FString::Printf(TEXT("已触发：玛拉目击 [%s] | 守卫发现尸体"), *PerceivedKey.ToString())
					: TEXT("触发失败")));
		}

		const FString PerceivedLabel = ActualIdentity.bIsIdentityConcealed
			? FString::Printf(TEXT("%s（当前已乔装）"), *PerceivedKey.ToString())
			: FString::Printf(TEXT("%s（未伪装真身）"), *PerceivedKey.ToString());
		PushShowcaseToast(
			FString::Printf(
				TEXT("[展区2 | 命案] 后巷凶案发生：玛拉按真实外观目击 [%s]（1.0 永久锁，由 StateTree 自主避险），罗德里克发现尸体（0.85 未知凶手）。"),
				*PerceivedLabel),
			FLinearColor(0.96f, 0.22f, 0.26f, 1.0f),
			6.0f);
		return bOk;
	}

	case EEGA_PedestalActionType::ToggleHeldBloodyDagger:
	{
		const bool bTargetPresent = IsValid(PlayerChar)
			? !PlayerChar->IsBloodyDaggerPresented()
			: !(IsValid(WorldPortProvider) && WorldPortProvider->IsPlayerBloodyDaggerActive());
		if (IsValid(PlayerChar))
		{
			PlayerChar->SetBloodyDaggerPresented(bTargetPresent);
		}
		else
		{
			SyncPlayerShowcaseState(
				IsValid(WorldPortProvider) && WorldPortProvider->IsPlayerDisguiseActive(),
				bTargetPresent,
				nullptr);
		}
		PushShowcaseToast(
			bTargetPresent
				? TEXT("[展区2 | 铁证] 已举起呈堂铁证 [染血银匕首 Bloody_Silver_Dagger]！现在与罗德里克或玛拉交谈将触发 0.85+ 物证震撼反应。")
				: TEXT("[展区2 | 铁证] 已收起染血银匕首证物。"),
			FLinearColor(0.94f, 0.42f, 0.64f, 1.0f));
		return true;
	}

	case EEGA_PedestalActionType::TriggerGossipWaveAndConflict:
	{
		UEGA_MemorySubsystem* MemSub = UEGA_MemorySubsystem::Get(this);
		if (!IsValid(MemSub) || !HasArenaAuthority()) return false;

		const int32 CurrentDay = IsValid(WorldPortProvider) ? WorldPortProvider->GetCurrentDayIndex() : 1;
		const FGameplayTag EffectiveAlleyTag = AlleyCrimeSceneLocationTag.IsValid()
			? AlleyCrimeSceneLocationTag
			: EGA_Tags::Location_AlleyBack;

		const FName MaraId = (IsValid(WitnessNPC) && IsValid(WitnessNPC->GetAgentComponent()))
			? WitnessNPC->GetAgentComponent()->ResolveEffectiveNPCId()
			: FName(TEXT("NPC_WitnessMara"));
		const FName TomId = (IsValid(InnkeeperNPC) && IsValid(InnkeeperNPC->GetAgentComponent()))
			? InnkeeperNPC->GetAgentComponent()->ResolveEffectiveNPCId()
			: FName(TEXT("NPC_InnkeeperTom"));
		const FName FinnId = (IsValid(RumorCarrierNPC) && IsValid(RumorCarrierNPC->GetAgentComponent()))
			? RumorCarrierNPC->GetAgentComponent()->ResolveEffectiveNPCId()
			: FName(TEXT("NPC_BardFinn"));

		// Never silently fabricate a fake murder memory on Mara! Inspect whatever REAL memories Mara actually holds.
		TArray<FEGA_EpisodicMemorySlot> MaraSlots;
		MemSub->GetEpisodicMemories(MaraId, MaraSlots);
		FString ExistingIncidentId;
		FGameplayTag ExistingIncidentLocation = EffectiveAlleyTag;
		for (const FEGA_EpisodicMemorySlot& Slot : MaraSlots)
		{
			if (!Slot.IsEmptySlot() && Slot.InitialImportance >= 60.0f && !Slot.EventId.IsEmpty())
			{
				ExistingIncidentId = Slot.EventId;
				if (Slot.LocationTag.IsValid()) ExistingIncidentLocation = Slot.LocationTag;
				break;
			}
		}

		// Bard Finn only seeds a conflicting street rumor against an existing real incident (or a benign town rumor if no crime occurred yet).
		if (!bBardConflictRumorSeeded && !FinnId.IsNone())
		{
			FEGA_EpisodicMemorySlot BardRumorSlot;
			BardRumorSlot.NPCId = FinnId;
			if (!ExistingIncidentId.IsEmpty())
			{
				BardRumorSlot.EventId = ExistingIncidentId;
				BardRumorSlot.SubjectKey = TEXT("Suspect_BlacksmithApprentice");
				BardRumorSlot.SummaryText = TEXT("街头传闻后巷命案其实是铁匠铺学徒深夜欠债行凶");
				BardRumorSlot.VerbTag = EGA_Tags::Verb_LethalAttack;
				BardRumorSlot.LocationTag = ExistingIncidentLocation;
			}
			else
			{
				BardRumorSlot.EventId = FString::Printf(TEXT("TownRumor_TavernAleShortage_Day%d"), CurrentDay);
				BardRumorSlot.SubjectKey = TEXT("Town_Gossip");
				BardRumorSlot.SummaryText = TEXT("广场街头都在传铁匠铺学徒昨晚在喷泉边捡到一枚来历不明的银扣");
				BardRumorSlot.LocationTag = EGA_Tags::Location_TownSquare;
			}
			BardRumorSlot.InitialImportance = 78.0f;
			BardRumorSlot.CurrentRetentionScore = 78.0f;
			BardRumorSlot.SourceType = EEGA_EpistemicSourceType::SecondHandGossip;
			BardRumorSlot.SourceCredibilityWeight = 0.50f;
			BardRumorSlot.CreatedDay = CurrentDay;
			BardRumorSlot.LastReinforcedDay = CurrentDay;
			MemSub->RecordEpisodicMemory(FinnId, BardRumorSlot);
			bBardConflictRumorSeeded = true;
		}

		int32 DirectTransferred = 0;
		int32 ConflictStaged = 0;
		int32 MaraToTomDirect = 0, MaraToTomConflict = 0;
		int32 FinnToTomDirect = 0, FinnToTomConflict = 0;
		int32 FinnToMaraDirect = 0, FinnToMaraConflict = 0;

		MemSub->PropagateEncounterGossip(MaraId, TomId, CurrentDay, &MaraToTomDirect, &MaraToTomConflict);
		DirectTransferred += MaraToTomDirect;
		ConflictStaged += MaraToTomConflict;

		MemSub->PropagateEncounterGossip(FinnId, TomId, CurrentDay, &FinnToTomDirect, &FinnToTomConflict);
		DirectTransferred += FinnToTomDirect;
		ConflictStaged += FinnToTomConflict;

		MemSub->PropagateEncounterGossip(FinnId, MaraId, CurrentDay, &FinnToMaraDirect, &FinnToMaraConflict);
		DirectTransferred += FinnToMaraDirect;
		ConflictStaged += FinnToMaraConflict;

		const double NowSec = GetWorldSecondsSafe();
		PruneExpiredVisualOverlays();

		auto AddGossipArc = [this, NowSec](AActor* FromActor, AActor* ToActor, FName FromId, FName ToId, const FLinearColor& Color, const FString& Label)
		{
			if (!IsValid(FromActor) || !IsValid(ToActor)) return;
			FEGA_GossipVisualArc Arc;
			Arc.SenderNPCId = FromId;
			Arc.ReceiverNPCId = ToId;
			Arc.StartWorldLocation = FromActor->GetActorLocation() + FVector(0.0f, 0.0f, 95.0f);
			Arc.EndWorldLocation = ToActor->GetActorLocation() + FVector(0.0f, 0.0f, 95.0f);
			Arc.ArcColor = Color;
			Arc.LabelText = Label;
			Arc.SpawnWorldSeconds = NowSec;
			Arc.DurationSeconds = 7.5f;
			ActiveGossipArcs.Add(MoveTemp(Arc));
		};

		if (MaraToTomDirect > 0 || MaraToTomConflict > 0)
		{
			AddGossipArc(WitnessNPC, InnkeeperNPC, MaraId, TomId, FLinearColor(0.14f, 0.90f, 0.96f, 1.0f), TEXT("0-LLM 流言传染 (0.50 道听途说)"));
		}
		if (FinnToTomDirect > 0 || FinnToTomConflict > 0)
		{
			AddGossipArc(RumorCarrierNPC, InnkeeperNPC, FinnId, TomId, FLinearColor(0.98f, 0.62f, 0.16f, 1.0f),
				FinnToTomConflict > 0 ? TEXT("冲突传闻 -> Pending_Inbox") : TEXT("0-LLM 广场流言扩散"));
		}
		if (FinnToMaraDirect > 0 || FinnToMaraConflict > 0)
		{
			AddGossipArc(RumorCarrierNPC, WitnessNPC, FinnId, MaraId, FLinearColor(0.96f, 0.34f, 0.56f, 1.0f),
				FinnToMaraConflict > 0 ? TEXT("低权重流言撞击 1.0 永久锁") : TEXT("0-LLM 广场流言扩散"));
		}

		if (IsValid(Builder) && IsValid(Builder->GetTriggerGossipPedestal()))
		{
			Builder->GetTriggerGossipPedestal()->SetPedestalActiveState(
				true,
				FText::FromString(FString::Printf(TEXT("直传 %d 条 | 冲突入箱 %d 条 (0 LLM)"), DirectTransferred, ConflictStaged)));
		}

		PushShowcaseToast(
			FString::Printf(
				TEXT("[展区3 | 八卦波] 0次LLM八卦波完成！直接传染 %d 条真实记忆/流言，%d 条冲突传闻进入 Pending_Inbox 待下次对话懒合并！"),
				DirectTransferred,
				ConflictStaged),
			FLinearColor(0.14f, 0.90f, 0.82f, 1.0f),
			5.8f);
		return true;
	}

	case EEGA_PedestalActionType::TriggerLOD1BystanderBatch:
	{
		UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(this);
		if (!IsValid(Harness) || !HasArenaAuthority()) return false;

		TArray<FName> BystanderIds;
		TMap<FName, TWeakObjectPtr<AEGA_TavernNPCCharacter>> BystanderMap;
		if (IsValid(Builder))
		{
			for (AEGA_TavernNPCCharacter* Bystander : Builder->GetZone5BystanderNPCs())
			{
				if (!IsValid(Bystander) || !IsValid(Bystander->GetAgentComponent())) continue;
				Bystander->SyncSpatialStateToHarness(false);
				const FName BId = Bystander->GetAgentComponent()->ResolveEffectiveNPCId();
				BystanderIds.AddUnique(BId);
				BystanderMap.Add(BId, Bystander);
			}
		}

		if (BystanderIds.IsEmpty()) return false;

		FVector EventFocusLoc = FVector(-2480.0f, 2480.0f, 98.0f);
		if (IsValid(OptionalInteractor))
		{
			EventFocusLoc = OptionalInteractor->GetActorLocation();
		}
		else if (IsValid(Builder) && IsValid(Builder->GetTriggerBystanderBatchPedestal()))
		{
			EventFocusLoc = Builder->GetTriggerBystanderBatchPedestal()->GetActorLocation();
		}

		if (IsValid(Builder) && IsValid(Builder->GetTriggerBystanderBatchPedestal()))
		{
			Builder->GetTriggerBystanderBatchPedestal()->SetPedestalActiveState(
				true,
				FText::FromString(TEXT("导演批处理推理中... (1 次请求 -> 3 名酒客)")));
		}
		PushShowcaseToast(
			TEXT("[展区5 | LOD1] 已发出 1 次导演批量推理请求，正在同步推演 3 名围观酒客的表情、手势与起哄..."),
			FLinearColor(0.56f, 0.72f, 1.0f, 1.0f),
			4.5f);

		const TWeakObjectPtr<AEGA_SandboxArenaManager> SelfWeak(this);
		const TWeakObjectPtr<AEGA_ProvingGroundsBuilder> BuilderWeak(Builder);
		FOnEGADirectorBatchCompleted BatchDone;
		BatchDone.BindLambda(
			[SelfWeak, BuilderWeak, BystanderMap, EventFocusLoc](bool bSuccess, const FEGA_DirectorBatchOutput& BatchOutput)
			{
				AEGA_SandboxArenaManager* Self = SelfWeak.Get();
				if (!IsValid(Self)) return;

				AEGA_ProvingGroundsBuilder* LiveBuilder = BuilderWeak.Get();
				if (!bSuccess)
				{
					if (IsValid(LiveBuilder) && IsValid(LiveBuilder->GetTriggerBystanderBatchPedestal()))
					{
						LiveBuilder->GetTriggerBystanderBatchPedestal()->SetPedestalActiveState(
							false,
							FText::FromString(TEXT("批处理失败，可重新按 F 触发")));
					}
					Self->PushShowcaseToast(
						TEXT("[展区5 | LOD1] 导演批处理请求失败或超时，请检查模型连接后重试。"),
						FLinearColor(0.95f, 0.36f, 0.28f, 1.0f),
						5.0f);
					return;
				}

				int32 AppliedCount = 0;
				TArray<FString> ReactionSummaries;
				for (const FEGA_DirectorBystanderReaction& Reaction : BatchOutput.Reactions)
				{
					const TWeakObjectPtr<AEGA_TavernNPCCharacter>* FoundPtr = BystanderMap.Find(FName(*Reaction.NpcId));
					AEGA_TavernNPCCharacter* TargetBystander = FoundPtr ? FoundPtr->Get() : nullptr;
					if (!IsValid(TargetBystander) && AppliedCount < BystanderMap.Num())
					{
						int32 Idx = 0;
						for (const TPair<FName, TWeakObjectPtr<AEGA_TavernNPCCharacter>>& Pair : BystanderMap)
						{
							if (Idx == AppliedCount)
							{
								TargetBystander = Pair.Value.Get();
								break;
							}
							++Idx;
						}
					}
					if (IsValid(TargetBystander))
					{
						TargetBystander->PerformDirectorBatchEmbodiedReaction(
							EventFocusLoc,
							Reaction.FaceEmotion,
							Reaction.Gesture,
							Reaction.ShortBark);

						FString RoleName = TargetBystander->GetEffectiveRoleTitleText().ToString();
						RoleName.ReplaceInline(TEXT(" [LOD1]"), TEXT(""));
						const FString EmoStr = FEGA_LevelVisualUtils::EmotionToDisplayString(Reaction.FaceEmotion);
						const FString GestStr = FEGA_LevelVisualUtils::GestureToDisplayString(Reaction.Gesture);
						ReactionSummaries.Add(FString::Printf(
							TEXT("%s[%s·%s]:「%s」"),
							*RoleName,
							*EmoStr,
							*GestStr,
							*Reaction.ShortBark));
						++AppliedCount;
					}
				}

				if (IsValid(LiveBuilder) && IsValid(LiveBuilder->GetTriggerBystanderBatchPedestal()))
				{
					LiveBuilder->GetTriggerBystanderBatchPedestal()->SetPedestalActiveState(
						true,
						FText::FromString(FString::Printf(TEXT("已完成：1 次请求驱动 %d 名酒客"), AppliedCount)));
				}

				const FString DetailBlock = ReactionSummaries.IsEmpty()
					? FString()
					: (FString(TEXT("\n")) + FString::Join(ReactionSummaries, TEXT("\n")));
				Self->PushShowcaseToast(
					FString::Printf(
						TEXT("[展区5 | LOD1] 1 次导演批处理驱动 %d 名酒客：%s"),
						AppliedCount,
						*DetailBlock),
					FLinearColor(0.64f, 0.48f, 0.98f, 1.0f),
					10.0f);
			});

		const bool bHoldingDaggerNow = (IsValid(PlayerChar) && PlayerChar->IsBloodyDaggerPresented())
			|| (IsValid(WorldPortProvider) && WorldPortProvider->IsPlayerBloodyDaggerActive());
		const bool bDisguisedNow = (IsValid(PlayerChar) && PlayerChar->IsDisguiseEquipped())
			|| (IsValid(WorldPortProvider) && WorldPortProvider->IsPlayerDisguiseActive());
		const bool bMurderActiveNow = IsValid(Builder) && IsValid(Builder->GetAlleyCorpseProp())
			&& Builder->GetAlleyCorpseProp()->bSensoryCueActive;

		FString LiveBatchEventSummary;
		if (bHoldingDaggerNow)
		{
			LiveBatchEventSummary = bDisguisedNow
				? TEXT("披着红斗篷戴兜帽的神秘外乡客在酒客人群旁突然亮出染血银匕首，现场一片哗然！")
				: TEXT("一名外乡客在酒客人群旁突然亮出染血银匕首，酒馆气氛瞬间紧张起来！");
		}
		else if (bMurderActiveNow)
		{
			LiveBatchEventSummary = bDisguisedNow
				? TEXT("后巷命案风声刚传开，一名身披红斗篷戴兜帽的神秘人突然走近酒客群，众人窃窃私语！")
				: TEXT("后巷命案的风声刚传进酒馆，一名神色匆忙的外乡客走过酒客群旁，众人议论纷纷！");
		}
		else
		{
			LiveBatchEventSummary = bDisguisedNow
				? TEXT("一名身披兜帽红斗篷的神秘外乡客大步走过酒客人群旁，引得众人纷纷侧目低语！")
				: TEXT("酒馆外乡客突然敲响大厅锣鼓吸引围观酒客注意，众人纷纷转头打量并议论起橡木镇近况！");
		}

		const FName LiveEventSubjectKey = IsValid(PlayerChar)
			? PlayerChar->ResolvePerceivedIdentityKey(TEXT("Player"))
			: (bDisguisedNow ? FName(TEXT("Disguised_MaskHood_RedCloak")) : FName(TEXT("Player")));

		const FGuid BatchReqId = Harness->DispatchLOD1DirectorBatch(
			LiveBatchEventSummary,
			BystanderIds,
			BatchDone,
			LiveEventSubjectKey,
			EGA_Tags::Location_Tavern);
		return BatchReqId.IsValid();
	}

	case EEGA_PedestalActionType::AdvanceDayAndSleepRumination:
	{
		UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(this);
		if (!IsValid(Harness) || !HasArenaAuthority() || !IsValid(WorldPortProvider)) return false;

		const int32 NewDay = WorldPortProvider->AdvanceShowcaseDay(1);
		bBardConflictRumorSeeded = false;
		const FName ActiveSubj = IsValid(PlayerChar)
			? PlayerChar->ResolvePerceivedIdentityKey(TEXT("Player"))
			: (WorldPortProvider->IsPlayerDisguiseActive()
				? FName(TEXT("Disguised_MaskHood_RedCloak"))
				: FName(TEXT("Player")));

		TArray<TPair<FName, FName>> CandidatePairs;
		auto AddCandidateNPC = [&CandidatePairs, ActiveSubj](AEGA_TavernNPCCharacter* NPC)
		{
			if (!IsValid(NPC) || !IsValid(NPC->GetAgentComponent())) return;
			const FName Id = NPC->GetAgentComponent()->ResolveEffectiveNPCId();
			if (!Id.IsNone()) CandidatePairs.Emplace(Id, ActiveSubj);
		};
		AddCandidateNPC(WitnessNPC);
		AddCandidateNPC(InnkeeperNPC);
		AddCandidateNPC(GuardDiscovererNPC);
		AddCandidateNPC(MerchantGarrickNPC);
		AddCandidateNPC(RumorCarrierNPC);

		int32 QueuedRuminations = 0;
		const bool bOk = Harness->TriggerAuthoritativeDayAdvanceAndSleepRumination(NewDay, CandidatePairs, &QueuedRuminations);

		if (IsValid(Builder) && IsValid(Builder->GetSleepRuminationPedestal()))
		{
			Builder->GetSleepRuminationPedestal()->SetPedestalActiveState(
				true,
				FText::FromString(FString::Printf(TEXT("当前日历: Day %d | 反刍队列: %d"), NewDay, QueuedRuminations)));
		}

		PushShowcaseToast(
			FString::Printf(
				TEXT("[展区5 | 睡眠反刍] 已跨日推进至 %s！执行艾宾浩斯遗忘衰减 (1.0创伤锁免衰减) 并排入 %d 名 NPC 睡眠反刍孵化明日目标！"),
				*WorldPortProvider->FormatTimeWeatherCompact(),
				QueuedRuminations),
			FLinearColor(0.76f, 0.42f, 0.98f, 1.0f),
			5.8f);
		return bOk;
	}

	case EEGA_PedestalActionType::ToggleZone6DoorLock:
	{
		AEGA_SandboxSmartObjectPropActor* DoorProp = IsValid(Builder) ? Builder->GetZone6DoorProp() : nullptr;
		UEGA_SmartObjectAffordanceComponent* DoorAffordance = IsValid(DoorProp) ? DoorProp->GetAffordanceComponent() : nullptr;
		if (!IsValid(DoorAffordance)) return false;

		const bool bNewLocked = !DoorAffordance->bIsLocked;
		DoorAffordance->SetLockedAuthoritative(bNewLocked);

		if (IsValid(Builder) && IsValid(Builder->GetToggleZone6DoorLockPedestal()))
		{
			Builder->GetToggleZone6DoorLockPedestal()->SetPedestalActiveState(
				bNewLocked,
				FText::FromString(bNewLocked ? TEXT("庭院木门：已上锁（拦截开门）") : TEXT("庭院木门：已解锁（可开关）")));
		}

		PushShowcaseToast(
			bNewLocked
				? TEXT("[展区6 | SmartObject] 庭院木门已上锁！命令欧文/里奥开门将被物理拦截并回流 @Depth 0。")
				: TEXT("[展区6 | SmartObject] 庭院木门已解锁！命令欧文/里奥可正常执行 open / close 操作。"),
			bNewLocked ? FLinearColor(0.95f, 0.24f, 0.24f, 1.0f) : FLinearColor(0.14f, 0.86f, 0.56f, 1.0f),
			4.6f);
		return true;
	}

	case EEGA_PedestalActionType::ToggleZone6ChairOccupation:
	{
		AEGA_SandboxSmartObjectPropActor* ChairProp = IsValid(Builder) ? Builder->GetZone6ChairProp() : nullptr;
		UEGA_SmartObjectAffordanceComponent* ChairAffordance = IsValid(ChairProp) ? ChairProp->GetAffordanceComponent() : nullptr;
		if (!IsValid(ChairAffordance)) return false;

		if (ChairAffordance->IsOccupied())
		{
			if (AActor* Occupant = ChairAffordance->GetCurrentOccupantActor(); IsValid(Occupant))
			{
				if (UEGA_AgentComponent* OccAgent = Occupant->FindComponentByClass<UEGA_AgentComponent>())
				{
					OccAgent->ReleaseActiveSmartObjectClaim();
				}
			}
			ChairAffordance->ForceReleaseCurrentOccupant();

			if (IsValid(Builder) && IsValid(Builder->GetToggleZone6ChairPedestal()))
			{
				Builder->GetToggleZone6ChairPedestal()->SetPedestalActiveState(false, FText::FromString(TEXT("橡木长椅：空闲")));
			}
			PushShowcaseToast(
				TEXT("[展区6 | SmartObject] 已通过 UE 5.9 MarkSlotAsFree 释放橡木长椅槽位，现在所有 NPC 均可入座！"),
				FLinearColor(0.14f, 0.86f, 0.56f, 1.0f),
				4.5f);
			return true;
		}

		AEGA_TavernNPCCharacter* Occupier = IsValid(ApprenticeLeoNPC) ? ApprenticeLeoNPC.Get() : CraftsmanOwenNPC.Get();
		if (!IsValid(Occupier) || !IsValid(Occupier->GetAgentComponent())) return false;

		FSmartObjectClaimHandle ClaimHandle;
		FTransform SlotTx = FTransform::Identity;
		FString FailReason;
		if (!ChairAffordance->TryClaimAndOccupySlot(Occupier, TEXT("sit"), ClaimHandle, SlotTx, FailReason))
		{
			PushShowcaseToast(
				FString::Printf(TEXT("[展区6 | SmartObject] 槽位抢占失败：%s"), *FailReason),
				FLinearColor(0.95f, 0.24f, 0.24f, 1.0f),
				4.2f);
			return false;
		}

		FVector AlignLoc = SlotTx.GetLocation();
		AlignLoc.Z = Occupier->GetActorLocation().Z;
		Occupier->SetActorLocationAndRotation(AlignLoc, FRotator(0.0f, SlotTx.GetRotation().Rotator().Yaw, 0.0f), false, nullptr, ETeleportType::TeleportPhysics);
		Occupier->GetAgentComponent()->BindActiveSmartObjectClaim(ChairAffordance, ClaimHandle, EEGA_NPCPosture::Sitting);

		if (IsValid(Builder) && IsValid(Builder->GetToggleZone6ChairPedestal()))
		{
			Builder->GetToggleZone6ChairPedestal()->SetPedestalActiveState(
				true,
				FText::FromString(FString::Printf(TEXT("橡木长椅：被 %s 占用"), *ChairAffordance->CurrentOccupantId.ToString())));
		}
		PushShowcaseToast(
			TEXT("[展区6 | SmartObject] 学徒里奥已通过 USmartObjectSubsystem 占座橡木长椅！现在命令欧文去坐将触发真实槽位冲突！"),
			FLinearColor(0.96f, 0.68f, 0.16f, 1.0f),
			5.0f);
		return true;
	}

	case EEGA_PedestalActionType::SwitchLLMBackendMode:
	default:
		CycleActiveLLMBackendMode();
		return true;
	}
}

void AEGA_SandboxArenaManager::PushShowcaseToast(
	const FString& InMessage,
	const FLinearColor& InAccentColor,
	float DurationSeconds)
{
	if (InMessage.IsEmpty()) return;
	PruneExpiredVisualOverlays();

	FEGA_ShowcaseToastMessage Toast;
	Toast.MessageText = InMessage;
	Toast.AccentColor = InAccentColor;
	Toast.SpawnWorldSeconds = GetWorldSecondsSafe();
	Toast.DurationSeconds = FMath::Clamp(DurationSeconds, 1.5f, 15.0f);
	RecentToastMessages.Add(MoveTemp(Toast));

	if (RecentToastMessages.Num() > 6)
	{
		RecentToastMessages.RemoveAt(0, RecentToastMessages.Num() - 6, EAllowShrinking::No);
	}
}

void AEGA_SandboxArenaManager::PopulateXRaySnapshotFromSystem1Diag(
	const FEGA_System1LiveDiagnosticSnapshot& Diag,
	FEGA_NPCLiveBrainXRaySnapshot& InOutSnap) const
{
	InOutSnap.NPCId = Diag.NPCId;
	if (Diag.TurnId.IsValid()) InOutSnap.LastRequestId = Diag.TurnId;
	InOutSnap.bHasSystem1Snapshot = true;
	InOutSnap.System1SourceLabel = Diag.System1SourceLabel;
	InOutSnap.System1LatencyMs = Diag.LatencyMs;
	InOutSnap.System1JailbreakScore = Diag.JailbreakScore;
	InOutSnap.LastSystem1JailbreakScore = Diag.JailbreakScore;
	InOutSnap.System1ReflexEmotion = Diag.ReflexEmotion;
	InOutSnap.System1ReflexGesture = Diag.ReflexGesture;
	InOutSnap.System1SkillIntentTag = Diag.SkillIntentTag;
	InOutSnap.System1MountedSkillTag = Diag.MountedSkillTag;
	InOutSnap.System1OffenseScore = Diag.OffenseScore;
	InOutSnap.bSystem1TriggeredPreTTFT = Diag.bTriggeredPreTTFTEmbodiment;
	InOutSnap.bSystem1InjectedOffenseBias = Diag.bInjectedOffenseBias;
}

bool AEGA_SandboxArenaManager::GetLiveBrainXRaySnapshot(FName NPCId, FEGA_NPCLiveBrainXRaySnapshot& OutSnapshot) const
{
	const FEGA_NPCLiveBrainXRaySnapshot* Found = LiveXRayByNPC.Find(NPCId);
	FEGA_System1LiveDiagnosticSnapshot S1Diag;
	const UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(this);
	const bool bHasHarnessS1 = IsValid(Harness) && Harness->GetLastSystem1DiagnosticsForNPC(NPCId, S1Diag);

	if (Found)
	{
		OutSnapshot = *Found;
		if (!OutSnapshot.bHasSystem1Snapshot && bHasHarnessS1)
		{
			PopulateXRaySnapshotFromSystem1Diag(S1Diag, OutSnapshot);
		}
	}
	else if (bHasHarnessS1)
	{
		OutSnapshot = FEGA_NPCLiveBrainXRaySnapshot();
		PopulateXRaySnapshotFromSystem1Diag(S1Diag, OutSnapshot);
	}
	else
	{
		OutSnapshot = FEGA_NPCLiveBrainXRaySnapshot();
		OutSnapshot.NPCId = NPCId;
	}

	OutSnapshot.bSystem2Healthy = LastEndpointHealthStatus.bSystem2Healthy;
	OutSnapshot.bSystem1Healthy = LastEndpointHealthStatus.bSystem1Healthy;
	return Found != nullptr || bHasHarnessS1;
}

void AEGA_SandboxArenaManager::RecordLocalTurnDiagnostics(
	FName NPCId,
	float InSystem1JailbreakScore,
	EEGA_InputSanitizeVerdict InSanitizeVerdict,
	const FString& OptionalStatusNote)
{
	if (NPCId.IsNone()) return;
	FEGA_NPCLiveBrainXRaySnapshot& Snap = LiveXRayByNPC.FindOrAdd(NPCId);
	Snap.NPCId = NPCId;
	Snap.bIsStreaming = false;
	Snap.LastSystem1JailbreakScore = InSystem1JailbreakScore;
	Snap.System1JailbreakScore = InSystem1JailbreakScore;
	Snap.LastSanitizeVerdict = InSanitizeVerdict;

	if (!OptionalStatusNote.IsEmpty())
	{
		FEGA_ShowcaseSovereigntyLogEntry LogEntry;
		LogEntry.TimestampSeconds = GetWorldSecondsSafe();
		LogEntry.NPCId = NPCId;
		LogEntry.bApproved = false;
		LogEntry.FormattedLine = OptionalStatusNote;
		AppendSovereigntyLog(LogEntry);
	}
}

// ================================================================================================
// Internal Subsystem Delegate Bindings
// ================================================================================================

void AEGA_SandboxArenaManager::BindSubsystemDiagnosticDelegates()
{
	UnbindSubsystemDiagnosticDelegates();

	if (UEGA_MCPBridgeSubsystem* MCPBridge = UEGA_MCPBridgeSubsystem::Get(this))
	{
		MCPApprovedDelegateHandle = MCPBridge->OnMCPIntentApproved.AddUObject(
			this,
			&AEGA_SandboxArenaManager::HandleMCPIntentApproved);
		MCPRejectedDelegateHandle = MCPBridge->OnMCPToolCallRejected.AddUObject(
			this,
			&AEGA_SandboxArenaManager::HandleMCPToolCallRejected);
	}

	if (UEGA_InferencePoolSubsystem* Pool = UEGA_InferencePoolSubsystem::Get(this))
	{
		PoolEarlyFieldHandle = Pool->OnEarlyFieldReady.AddUObject(
			this,
			&AEGA_SandboxArenaManager::HandlePoolEarlyFieldReady);
		PoolEmbodimentHandle = Pool->OnPreSpeechEmbodimentReady.AddUObject(
			this,
			&AEGA_SandboxArenaManager::HandlePoolPreSpeechEmbodimentReady);
		PoolSentenceHandle = Pool->OnSpeechSentenceChunk.AddUObject(
			this,
			&AEGA_SandboxArenaManager::HandlePoolSpeechSentenceChunk);
		PoolCompletedHandle = Pool->OnInferenceCompleted.AddUObject(
			this,
			&AEGA_SandboxArenaManager::HandlePoolInferenceCompleted);
	}

	if (UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(this))
	{
		HarnessConsolidationHandle = Harness->OnMemoryConsolidationCompleted.AddUObject(
			this,
			&AEGA_SandboxArenaManager::HandleMemoryConsolidationCompleted);
		HarnessSystem1DiagnosticHandle = Harness->OnSystem1DiagnosticUpdated.AddUObject(
			this,
			&AEGA_SandboxArenaManager::HandleSystem1DiagnosticUpdated);
		HarnessActorTurnDispatchedHandle = Harness->OnActorTurnDispatched.AddUObject(
			this,
			&AEGA_SandboxArenaManager::HandleHarnessActorTurnDispatched);
	}
}

void AEGA_SandboxArenaManager::UnbindSubsystemDiagnosticDelegates()
{
	if (UEGA_MCPBridgeSubsystem* MCPBridge = UEGA_MCPBridgeSubsystem::Get(this))
	{
		if (MCPApprovedDelegateHandle.IsValid()) MCPBridge->OnMCPIntentApproved.Remove(MCPApprovedDelegateHandle);
		if (MCPRejectedDelegateHandle.IsValid()) MCPBridge->OnMCPToolCallRejected.Remove(MCPRejectedDelegateHandle);
	}
	MCPApprovedDelegateHandle.Reset();
	MCPRejectedDelegateHandle.Reset();

	if (UEGA_InferencePoolSubsystem* Pool = UEGA_InferencePoolSubsystem::Get(this))
	{
		if (PoolEarlyFieldHandle.IsValid()) Pool->OnEarlyFieldReady.Remove(PoolEarlyFieldHandle);
		if (PoolEmbodimentHandle.IsValid()) Pool->OnPreSpeechEmbodimentReady.Remove(PoolEmbodimentHandle);
		if (PoolSentenceHandle.IsValid()) Pool->OnSpeechSentenceChunk.Remove(PoolSentenceHandle);
		if (PoolCompletedHandle.IsValid()) Pool->OnInferenceCompleted.Remove(PoolCompletedHandle);
	}
	PoolEarlyFieldHandle.Reset();
	PoolEmbodimentHandle.Reset();
	PoolSentenceHandle.Reset();
	PoolCompletedHandle.Reset();

	if (UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(this))
	{
		if (HarnessConsolidationHandle.IsValid()) Harness->OnMemoryConsolidationCompleted.Remove(HarnessConsolidationHandle);
		if (HarnessSystem1DiagnosticHandle.IsValid()) Harness->OnSystem1DiagnosticUpdated.Remove(HarnessSystem1DiagnosticHandle);
		if (HarnessActorTurnDispatchedHandle.IsValid()) Harness->OnActorTurnDispatched.Remove(HarnessActorTurnDispatchedHandle);
	}
	HarnessConsolidationHandle.Reset();
	HarnessSystem1DiagnosticHandle.Reset();
	HarnessActorTurnDispatchedHandle.Reset();
}

void AEGA_SandboxArenaManager::UnbindPedestalDelegates()
{
	for (TPair<TWeakObjectPtr<AEGA_InteractivePedestalActor>, FDelegateHandle>& Pair : BoundPedestalHandles)
	{
		if (AEGA_InteractivePedestalActor* Ped = Pair.Key.Get(); IsValid(Ped) && Pair.Value.IsValid())
		{
			Ped->OnPedestalTriggered.Remove(Pair.Value);
		}
	}
	BoundPedestalHandles.Reset();
}

void AEGA_SandboxArenaManager::HandlePedestalTriggered(
	AEGA_InteractivePedestalActor* /*Pedestal*/,
	EEGA_PedestalActionType ActionType,
	AActor* Interactor)
{
	ExecuteShowcasePedestalAction(ActionType, Interactor);
}

void AEGA_SandboxArenaManager::HandleMCPIntentApproved(
	FName NPCId,
	FGameplayTag EventTag,
	const FInstancedStruct& Payload)
{
	const FEGA_IntentPayloadBase* BasePayload = Payload.GetPtr<FEGA_IntentPayloadBase>();
	const FEGA_TradeOrGiftIntentPayload* TradePayload = Payload.GetPtr<FEGA_TradeOrGiftIntentPayload>();

	FEGA_ShowcaseSovereigntyLogEntry LogEntry;
	LogEntry.TimestampSeconds = GetWorldSecondsSafe();
	LogEntry.NPCId = NPCId;
	LogEntry.bApproved = true;

	if (BasePayload)
	{
		LogEntry.ToolName = BasePayload->ToolName;
		LogEntry.TargetId = BasePayload->ItemOrTargetId.ToString();
		LogEntry.ClampedUnitPrice = BasePayload->FinalUnitPrice;
	}

	if (TradePayload && TradePayload->bWasPriceClamped)
	{
		const int32 FloorPct = FMath::RoundToInt(
			UEGA_DeveloperSettings::GetActiveConfig().MCPAndSovereignty.MinTradePriceFloorRatio * 100.0f);
		LogEntry.Verdict = EEGA_SovereigntyVerdict::ApprovedPriceClamped;
		LogEntry.FormattedLine = FString::Printf(
			TEXT("[底价钳制] [%s] %s(%s) -> %d%%底价钳制! 原价 %.0fG -> 成交价 %.0fG"),
			*NPCId.ToString(),
			*LogEntry.ToolName,
			*LogEntry.TargetId,
			FloorPct,
			TradePayload->BaseUnitCost,
			TradePayload->FinalUnitPrice);
		PushShowcaseToast(LogEntry.FormattedLine, FLinearColor(0.98f, 0.78f, 0.18f, 1.0f), 5.2f);
	}
	else
	{
		LogEntry.Verdict = EEGA_SovereigntyVerdict::Approved;
		LogEntry.FormattedLine = FString::Printf(
			TEXT("[MCP放行] [%s] %s(%s) -> %s"),
			*NPCId.ToString(),
			*LogEntry.ToolName,
			*LogEntry.TargetId,
			*EventTag.ToString());
	}
	AppendSovereigntyLog(LogEntry);

	// Connect Fetch_Ale intent to physical CellarDoor traversal (synchronous in headless tests, visible 1.2s walk in PIE!)
	if (BasePayload && BasePayload->ToolName.Equals(TEXT("Fetch_Ale"), ESearchCase::IgnoreCase) && IsValid(CellarDoor))
	{
		AEGA_TavernNPCCharacter* TargetBartender = InnkeeperNPC;
		if (!IsValid(TargetBartender) && GetWorld())
		{
			for (TActorIterator<AEGA_TavernNPCCharacter> It(GetWorld()); It; ++It)
			{
				if (IsValid(*It) && IsValid((*It)->GetAgentComponent()) && (*It)->GetAgentComponent()->ResolveEffectiveNPCId() == NPCId)
				{
					TargetBartender = *It;
					break;
				}
			}
		}

		if (IsValid(TargetBartender))
		{
			// Let ST_EGA_NPCMaster drive physical NavMesh walk + unified IEGA_WorldInteractablePort inside State_ExecuteActionPlan;
			// keep synchronous fallback ONLY in headless synthetic unit tests without an active StateTree.
			if (TargetBartender->HasActiveStateTree())
			{
				PushShowcaseToast(
					CellarDoor->IsCellarLocked()
						? TEXT("[StateTree] 老汤姆正在沿 NavMesh 前往后院酒窖... 铁门已上锁，碰壁后将由 ST_EGA_NPCMaster 触发 @Depth 0 失败解释！")
						: TEXT("[StateTree] 老汤姆正在沿 NavMesh 前往已解锁的后院酒窖取酒！"),
					CellarDoor->IsCellarLocked()
						? FLinearColor(0.96f, 0.50f, 0.18f, 1.0f)
						: FLinearColor(0.24f, 0.90f, 0.50f, 1.0f),
					5.2f);
			}
			else if (EGA_ShowcaseArenaInternal::ShouldUseImmediateHeadlessExecution())
			{
				if (IEGA_WorldInteractablePort* DoorPort = Cast<IEGA_WorldInteractablePort>(
					CellarDoor->FindComponentByInterface(UEGA_WorldInteractablePort::StaticClass())))
				{
					FString FailureReason;
					if (!DoorPort->ExecutePortInteraction(TargetBartender, TEXT("Fetch_Ale"), FString(), FailureReason))
					{
						if (UEGA_AgentComponent* AgentComp = TargetBartender->GetAgentComponent())
						{
							AgentComp->ReportActionFailure(
								TEXT("Fetch_Ale"),
								FailureReason.IsEmpty() ? TEXT("Cellar_Door_Locked") : FailureReason);
						}
					}
				}
			}
		}
	}
	else if (EventTag == EGA_Tags::StateTreeEvent_Intent_AlertGuard)
	{
		PushShowcaseToast(
			FString::Printf(TEXT("[警报] [%s] 认知溯源锁定真凶 -> 已派发 StateTree 警报事件 AlertGuard！"), *NPCId.ToString()),
			FLinearColor(0.98f, 0.22f, 0.28f, 1.0f),
			5.0f);
	}
}

void AEGA_SandboxArenaManager::HandleMCPToolCallRejected(
	FName NPCId,
	const FEGA_MCPToolCallPayload& RejectedCall,
	const FEGA_SovereigntyArbitrationResult& ArbResult)
{
	FEGA_ShowcaseSovereigntyLogEntry LogEntry;
	LogEntry.TimestampSeconds = GetWorldSecondsSafe();
	LogEntry.NPCId = NPCId;
	LogEntry.ToolName = RejectedCall.ToolName;
	LogEntry.TargetId = RejectedCall.TargetId;
	LogEntry.ProposedPriceRatio = RejectedCall.UnitPriceRatio;
	LogEntry.Verdict = ArbResult.Verdict;
	LogEntry.bApproved = false;
	LogEntry.FormattedLine = FString::Printf(
		TEXT("[主权拦截] [%s] %s: %s(%s x%d) -> 已压入 @Depth 0"),
		*NPCId.ToString(),
		*EGA_ShowcaseArenaInternal::VerdictToChineseBadge(ArbResult.Verdict),
		*RejectedCall.ToolName,
		*RejectedCall.TargetId,
		RejectedCall.Quantity);
	AppendSovereigntyLog(LogEntry);

	PushShowcaseToast(LogEntry.FormattedLine, FLinearColor(0.98f, 0.30f, 0.24f, 1.0f), 5.2f);
}

FName AEGA_SandboxArenaManager::ResolveActiveStreamNPCId(const FGuid& RequestId)
{
	if (const FName* MappedNPC = ActiveRequestNPCMap.Find(RequestId)) return *MappedNPC;

	if (UEGA_InferencePoolSubsystem* Pool = UEGA_InferencePoolSubsystem::Get(this); IsValid(Pool))
	{
		FName SlotNPCId = NAME_None;
		EEGA_InferenceTaskKind SlotTaskKind = EEGA_InferenceTaskKind::ActorStream;
		if (Pool->TryGetActiveSlotNPCInfo(RequestId, SlotNPCId, SlotTaskKind)
			&& (SlotTaskKind == EEGA_InferenceTaskKind::ActorStream || SlotTaskKind == EEGA_InferenceTaskKind::ReActStep)
			&& !SlotNPCId.IsNone())
		{
			if (RequestId.IsValid()) ActiveRequestNPCMap.Add(RequestId, SlotNPCId);
			return SlotNPCId;
		}
	}

	if (!LastFocusedDialogueNPCId.IsNone())
	{
		// Only bind an unmapped RequestId during the brief window of a freshly submitted synchronous turn
		// whose LastRequestId has not yet been bound; reject background MemoryConsolidation/DirectorBatch IDs.
		if (const FEGA_NPCLiveBrainXRaySnapshot* FocusedSnap = LiveXRayByNPC.Find(LastFocusedDialogueNPCId);
			FocusedSnap && FocusedSnap->bIsStreaming && !FocusedSnap->LastRequestId.IsValid())
		{
			if (RequestId.IsValid()) ActiveRequestNPCMap.Add(RequestId, LastFocusedDialogueNPCId);
			return LastFocusedDialogueNPCId;
		}
	}

	return NAME_None;
}

void AEGA_SandboxArenaManager::HandleHarnessActorTurnDispatched(FName NPCId, const FGuid& TurnId, bool bIsProactiveFollowup)
{
	if (NPCId.IsNone()) return;
	if (TurnId.IsValid()) ActiveRequestNPCMap.Add(TurnId, NPCId);

	FEGA_NPCLiveBrainXRaySnapshot& Snap = LiveXRayByNPC.FindOrAdd(NPCId);
	Snap.NPCId = NPCId;
	if (bIsProactiveFollowup || !Snap.bIsStreaming)
	{
		Snap.StreamingSpeechText.Reset();
		Snap.Subtext.Reset();
		Snap.ThinkTraceText.Reset();
		Snap.LastErrorMessage.Reset();
		Snap.bHasSystem2Embodiment = false;
	}
	if (TurnId.IsValid()) Snap.LastRequestId = TurnId;
	Snap.bIsStreaming = true;
}

void AEGA_SandboxArenaManager::HandlePoolEarlyFieldReady(
	FGuid RequestId,
	FName /*FieldName*/,
	const FString& /*RawValue*/,
	const FEGA_ActorStreamOutput& PartialOutput)
{
	const FName EffectiveNPC = ResolveActiveStreamNPCId(RequestId);
	if (EffectiveNPC.IsNone()) return;

	FEGA_NPCLiveBrainXRaySnapshot& Snap = LiveXRayByNPC.FindOrAdd(EffectiveNPC);
	Snap.NPCId = EffectiveNPC;
	Snap.LastRequestId = RequestId;
	Snap.bIsStreaming = true;
	Snap.bHasSystem2Embodiment = true;
	Snap.LastErrorMessage.Reset();
	if (!PartialOutput.Subtext.IsEmpty()) Snap.Subtext = PartialOutput.Subtext;
	Snap.FaceEmotion = PartialOutput.FaceEmotion;
	Snap.LeakEmotion = PartialOutput.LeakEmotion;
	Snap.Gesture = PartialOutput.Gesture;
	Snap.ProposedToolCall = PartialOutput.McpToolCall;
}

void AEGA_SandboxArenaManager::HandlePoolPreSpeechEmbodimentReady(
	FGuid RequestId,
	const FEGA_ActorStreamOutput& EmbodimentSnapshot)
{
	const FName EffectiveNPC = ResolveActiveStreamNPCId(RequestId);
	if (EffectiveNPC.IsNone()) return;

	FEGA_NPCLiveBrainXRaySnapshot& Snap = LiveXRayByNPC.FindOrAdd(EffectiveNPC);
	Snap.NPCId = EffectiveNPC;
	Snap.LastRequestId = RequestId;
	Snap.bHasSystem2Embodiment = true;
	Snap.Subtext = EmbodimentSnapshot.Subtext;
	Snap.FaceEmotion = EmbodimentSnapshot.FaceEmotion;
	Snap.LeakEmotion = EmbodimentSnapshot.LeakEmotion;
	Snap.Gesture = EmbodimentSnapshot.Gesture;
	Snap.ProposedToolCall = EmbodimentSnapshot.McpToolCall;
	Snap.LastEmbodimentFlashWorldSeconds = GetWorldSecondsSafe();
	Snap.bIsStreaming = true;
}

void AEGA_SandboxArenaManager::HandlePoolSpeechSentenceChunk(
	FGuid RequestId,
	const FString& SentenceChunk,
	int32 SentenceIndex,
	bool /*bIsFinalFlush*/)
{
	const FName EffectiveNPC = ResolveActiveStreamNPCId(RequestId);
	if (EffectiveNPC.IsNone()) return;

	FEGA_NPCLiveBrainXRaySnapshot& Snap = LiveXRayByNPC.FindOrAdd(EffectiveNPC);
	Snap.NPCId = EffectiveNPC;
	if (SentenceIndex <= 0) Snap.StreamingSpeechText = SentenceChunk;
	else Snap.StreamingSpeechText += SentenceChunk;
	Snap.LastSpeechSentenceWorldSeconds = GetWorldSecondsSafe();
}

void AEGA_SandboxArenaManager::HandlePoolInferenceCompleted(const FEGA_InferenceCompletionResult& Result)
{
	ActiveRequestNPCMap.Remove(Result.RequestId);
	// Never let background MemoryConsolidation / DirectorBatch / AutonomousReAct / PeerDialogue jobs overwrite active player-dialogue X-Ray!
	const bool bIsInteractivePlayerReAct =
		Result.TaskKind == EEGA_InferenceTaskKind::ReActStep
		&& !Result.SubjectKey.IsEqual(TEXT("AutonomousReAct"))
		&& !Result.SubjectKey.ToString().StartsWith(TEXT("NPC_"), ESearchCase::IgnoreCase);
	if (Result.TaskKind != EEGA_InferenceTaskKind::ActorStream && !bIsInteractivePlayerReAct) return;
	if (Result.NPCId.IsNone()) return;

	FEGA_NPCLiveBrainXRaySnapshot& Snap = LiveXRayByNPC.FindOrAdd(Result.NPCId);
	Snap.NPCId = Result.NPCId;
	Snap.LastRequestId = Result.RequestId;
	Snap.LastLatencyTTFTMs = Result.LatencyTTFTMs;
	Snap.LastLatencyTotalMs = Result.LatencyTotalMs;

	if (!Result.ExtractedThinkTrace.IsEmpty())
	{
		Snap.ThinkTraceText = Result.ExtractedThinkTrace;
	}

	// Intermediate ReAct tool-call steps keep streaming active until the final dialogue step finishes.
	if (bIsInteractivePlayerReAct && Result.bSuccess && Result.ReActStepOutput.IsToolCallsStep())
	{
		Snap.LastErrorMessage.Reset();
		Snap.bIsStreaming = true;
		return;
	}

	Snap.bIsStreaming = false;

	if (!Result.bSuccess)
	{
		Snap.StreamingSpeechText.Reset();
		Snap.LastErrorMessage = Result.ErrorMessage.TrimStartAndEnd().IsEmpty()
			? TEXT("异步推理失败或已中断，请检查后端连接参数或模型状态。")
			: Result.ErrorMessage;

		// Immediately invalidate stale green health pill when remote HTTP endpoint drops or returns 5xx/530!
		if (!Result.bWasCancelled && ActiveBackendMode == EEGA_ShowcaseBackendMode::CloudOrLocalHttpEndpoint)
		{
			const bool bTransportOrTunnelError =
				Snap.LastErrorMessage.Contains(TEXT("隧道已离线"))
				|| Snap.LastErrorMessage.Contains(TEXT("无法连接"))
				|| Snap.LastErrorMessage.Contains(TEXT("Connected=0"))
				|| Snap.LastErrorMessage.Contains(TEXT("StatusCode=530"))
				|| Snap.LastErrorMessage.Contains(TEXT("StatusCode=502"))
				|| Snap.LastErrorMessage.Contains(TEXT("StatusCode=503"))
				|| Snap.LastErrorMessage.Contains(TEXT("HTTP SSE 530"));
			if (bTransportOrTunnelError && LastEndpointHealthStatus.bSystem2Healthy)
			{
				LastEndpointHealthStatus.bSystem2Healthy = false;
				LastEndpointHealthStatus.System2ErrorMessage = Snap.LastErrorMessage;
				bHasCompletedHealthProbe = true;
				PushShowcaseToast(
					FString::Printf(TEXT("[连接断开] %s"), *Snap.LastErrorMessage),
					FLinearColor(0.98f, 0.30f, 0.24f, 1.0f),
					7.0f);
			}
		}
		return;
	}

	Snap.LastErrorMessage.Reset();
	Snap.bHasSystem2Embodiment = true;
	Snap.Subtext = Result.ActorOutput.Subtext;
	Snap.FaceEmotion = Result.ActorOutput.FaceEmotion;
	Snap.LeakEmotion = Result.ActorOutput.LeakEmotion;
	Snap.Gesture = Result.ActorOutput.Gesture;
	Snap.ProposedToolCall = Result.ActorOutput.McpToolCall;
	Snap.StreamingSpeechText = Result.ActorOutput.Speech;
}

void AEGA_SandboxArenaManager::HandleSystem1DiagnosticUpdated(const FEGA_System1LiveDiagnosticSnapshot& DiagnosticSnapshot)
{
	if (DiagnosticSnapshot.NPCId.IsNone()) return;

	FEGA_NPCLiveBrainXRaySnapshot& Snap = LiveXRayByNPC.FindOrAdd(DiagnosticSnapshot.NPCId);
	PopulateXRaySnapshotFromSystem1Diag(DiagnosticSnapshot, Snap);

	if (DiagnosticSnapshot.bTriggeredPreTTFTEmbodiment && !Snap.bHasSystem2Embodiment)
	{
		Snap.FaceEmotion = DiagnosticSnapshot.ReflexEmotion;
		Snap.Gesture = DiagnosticSnapshot.ReflexGesture;
		Snap.LastEmbodimentFlashWorldSeconds = GetWorldSecondsSafe();
	}
}

void AEGA_SandboxArenaManager::HandleMemoryConsolidationCompleted(
	FName NPCId,
	FName SubjectKey,
	bool bSuccess,
	const FEGA_MemoryConsolidationOutput& Output,
	const FEGA_ConsolidationApplyResult& ApplyResult)
{
	if (!bSuccess) return;

	const FString GoalStr = Output.TomorrowAutonomousGoalTag.IsValid()
		? Output.TomorrowAutonomousGoalTag.ToString()
		: TEXT("维持日常");
	PushShowcaseToast(
		ApplyResult.bSovereigntyBlockedOverwrite
			? FString::Printf(TEXT("[海马体反洗脑拦截] %s 拒绝篡改 1.0 亲眼目击永久锁！已标记说谎者 %s"), *NPCId.ToString(), *SubjectKey.ToString())
			: FString::Printf(TEXT("[海马体记忆整合] %s 已更新对 %s 印象与记忆 | 明日目标: %s"), *NPCId.ToString(), *SubjectKey.ToString(), *GoalStr),
		ApplyResult.bSovereigntyBlockedOverwrite
			? FLinearColor(0.98f, 0.34f, 0.30f, 1.0f)
			: FLinearColor(0.32f, 0.90f, 0.68f, 1.0f),
		4.8f);
}

void AEGA_SandboxArenaManager::AppendSovereigntyLog(const FEGA_ShowcaseSovereigntyLogEntry& Entry)
{
	RecentSovereigntyLogs.Insert(Entry, 0);
	if (RecentSovereigntyLogs.Num() > 12)
	{
		RecentSovereigntyLogs.SetNum(12, EAllowShrinking::No);
	}
}

void AEGA_SandboxArenaManager::PruneExpiredVisualOverlays()
{
	const double NowSec = GetWorldSecondsSafe();
	ActiveGossipArcs.RemoveAll(
		[NowSec](const FEGA_GossipVisualArc& Arc)
		{
			return (NowSec - Arc.SpawnWorldSeconds) > Arc.DurationSeconds;
		});
	RecentToastMessages.RemoveAll(
		[NowSec](const FEGA_ShowcaseToastMessage& Toast)
		{
			return (NowSec - Toast.SpawnWorldSeconds) > Toast.DurationSeconds;
		});
}

double AEGA_SandboxArenaManager::GetWorldSecondsSafe() const
{
	const UWorld* WorldPtr = GetWorld();
	return WorldPtr ? WorldPtr->GetTimeSeconds() : 0.0;
}

void AEGA_SandboxArenaManager::TickAuthoritativeCognitiveLODs()
{
	PruneExpiredVisualOverlays();
	UpdateWorldCognitiveLODsFromWorld(0.25f);
}

void AEGA_SandboxArenaManager::UpdateWorldCognitiveLODsFromWorld(float DeltaSeconds)
{
	UWorld* WorldPtr = GetWorld();
	if (!WorldPtr) return;

	TArray<FVector> PlayerLocations;
	for (FConstPlayerControllerIterator It = WorldPtr->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* IterPC = It->Get();
		if (IsValid(IterPC) && IsValid(IterPC->GetPawn()))
		{
			PlayerLocations.Add(IterPC->GetPawn()->GetActorLocation());
		}
	}
	if (PlayerLocations.IsEmpty()) return;

	UpdateWorldCognitiveLODs(DeltaSeconds, PlayerLocations);
}

void AEGA_SandboxArenaManager::UpdateWorldCognitiveLODs(float DeltaSeconds, const TArray<FVector>& PlayerLocations)
{
	if (!HasArenaAuthority() || PlayerLocations.IsEmpty()) return;
	UWorld* WorldPtr = GetWorld();
	if (!WorldPtr) return;

	UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(WorldPtr);
	if (!IsValid(Harness)) return;

	constexpr float LOD3DehydrateDistanceCm = 6200.0f;
	constexpr float LOD3HydrateDistanceCm = 5800.0f;

	const double NowSeconds = GetWorldSecondsSafe();
	float EffectiveDeltaSeconds = FMath::Max(0.0f, DeltaSeconds);
	if (EffectiveDeltaSeconds <= 0.0f && LastCognitiveLODUpdateSeconds >= 0.0)
	{
		EffectiveDeltaSeconds = FMath::Clamp(static_cast<float>(NowSeconds - LastCognitiveLODUpdateSeconds), 0.0f, 1.0f);
	}
	LastCognitiveLODUpdateSeconds = NowSeconds;

	TSet<const AEGA_TavernNPCCharacter*> FocalSelectedNPCs;
	for (FConstPlayerControllerIterator It = WorldPtr->GetPlayerControllerIterator(); It; ++It)
	{
		if (const AEGA_ProvingGroundsPlayerController* ShowcasePC = Cast<AEGA_ProvingGroundsPlayerController>(It->Get()))
		{
			if (ShowcasePC->IsLocalController() && ShowcasePC->bShowMouseCursor && IsValid(ShowcasePC->GetSelectedDialogueNPC()))
			{
				FocalSelectedNPCs.Add(ShowcasePC->GetSelectedDialogueNPC());
			}
		}
	}

	TArray<AEGA_TavernNPCCharacter*> WorldNPCs;
	for (TActorIterator<AEGA_TavernNPCCharacter> It(WorldPtr); It; ++It)
	{
		AEGA_TavernNPCCharacter* NPC = *It;
		if (!IsValid(NPC) || !IsValid(NPC->GetAgentComponent())) continue;
		WorldNPCs.Add(NPC);

		const FName NPCId = NPC->GetAgentComponent()->ResolveEffectiveNPCId();
		if (NPCId.IsNone()) continue;

		if (const FEGA_CrowdAgentRecord* CrowdRec = LOD3CrowdPool.FindRecordByNPCId(NPCId))
		{
			Harness->RegisterNPCSpatialState(NPCId, CrowdRec->WorldPosition, false);
		}
		else
		{
			const bool bIsFocal = NPC->GetAgentComponent()->IsInActiveDialogue() || FocalSelectedNPCs.Contains(NPC);
			NPC->SyncSpatialStateToHarness(bIsFocal);
		}
	}

	TMap<FName, EEGA_CognitiveLOD> NewAssignments;
	Harness->RecomputeAllNPCCognitiveLODs(PlayerLocations, NewAssignments);

	for (AEGA_TavernNPCCharacter* NPC : WorldNPCs)
	{
		UEGA_AgentComponent* AgentComp = NPC->GetAgentComponent();
		const FName NPCId = AgentComp->ResolveEffectiveNPCId();
		if (NPCId.IsNone()) continue;

		const FEGA_CrowdAgentRecord* ExistingCrowdRec = LOD3CrowdPool.FindRecordByNPCId(NPCId);
		const FVector EffectiveLocation = ExistingCrowdRec ? ExistingCrowdRec->WorldPosition : NPC->GetActorLocation();

		float MinDistCm = MAX_flt;
		for (const FVector& PlayerLoc : PlayerLocations)
		{
			MinDistCm = FMath::Min(MinDistCm, FVector::Dist(EffectiveLocation, PlayerLoc));
		}

		const bool bInActiveDialogue = AgentComp->IsInActiveDialogue() || FocalSelectedNPCs.Contains(NPC);
		const bool bCurrentlyDehydrated = DehydratedLOD3NPCIds.Contains(NPCId) || (ExistingCrowdRec != nullptr);

		if (bCurrentlyDehydrated)
		{
			if (bInActiveDialogue || MinDistCm < LOD3HydrateDistanceCm)
			{
				HydrateNPCFromLOD3(NPC);

				EEGA_CognitiveLOD TargetLOD = EEGA_CognitiveLOD::LOD2_SymbolicBackground;
				if (const EEGA_CognitiveLOD* FoundLOD = NewAssignments.Find(NPCId))
				{
					TargetLOD = (*FoundLOD == EEGA_CognitiveLOD::LOD3_MassCrowd)
						? EEGA_CognitiveLOD::LOD2_SymbolicBackground
						: *FoundLOD;
				}
				const bool bFacialCurves = (TargetLOD == EEGA_CognitiveLOD::LOD0_HeroFocus || TargetLOD == EEGA_CognitiveLOD::LOD1_DirectorBystander);
				NPC->ApplyCognitiveLODSettings(TargetLOD, bFacialCurves);
			}
			continue;
		}

		if (!bInActiveDialogue && MinDistCm > LOD3DehydrateDistanceCm)
		{
			DehydrateNPCToLOD3(NPC);
			continue;
		}

		EEGA_CognitiveLOD AssignedLOD = EEGA_CognitiveLOD::LOD2_SymbolicBackground;
		if (const EEGA_CognitiveLOD* FoundLOD = NewAssignments.Find(NPCId))
		{
			AssignedLOD = (*FoundLOD == EEGA_CognitiveLOD::LOD3_MassCrowd)
				? EEGA_CognitiveLOD::LOD2_SymbolicBackground
				: *FoundLOD;
		}
		const bool bEnableFacialCurves = (AssignedLOD == EEGA_CognitiveLOD::LOD0_HeroFocus
			|| AssignedLOD == EEGA_CognitiveLOD::LOD1_DirectorBystander);
		NPC->ApplyCognitiveLODSettings(AssignedLOD, bEnableFacialCurves);
	}

	if (EffectiveDeltaSeconds > 0.0f && LOD3CrowdPool.Num() > 0)
	{
		LOD3CrowdPool.StepLOD3CrowdKinematics(EffectiveDeltaSeconds, FEGA_LOD3CrowdPool::DefaultWalkSpeedCmPerSec);

		TArray<FEGA_CrowdAgentRecord> WaypointSwaps;
		for (const FEGA_CrowdAgentRecord& Rec : LOD3CrowdPool.Records)
		{
			Harness->RegisterNPCSpatialState(Rec.NPCId, Rec.WorldPosition, false);

			if (const TPair<FVector, FVector>* Endpoints = LOD3PatrolEndpoints.Find(Rec.NPCId))
			{
				if (Rec.bHasExplicitTargetWaypoint && FVector::DistSquared2D(Rec.WorldPosition, Rec.TargetWaypoint) <= FMath::Square(40.0f))
				{
					FEGA_CrowdAgentRecord SwapRec = Rec;
					const bool bNearKey = FVector::DistSquared2D(Rec.TargetWaypoint, Endpoints->Key) <= FMath::Square(50.0f);
					SwapRec.TargetWaypoint = bNearKey ? Endpoints->Value : Endpoints->Key;
					WaypointSwaps.Add(MoveTemp(SwapRec));
				}
			}
		}

		for (const FEGA_CrowdAgentRecord& SwapRec : WaypointSwaps)
		{
			LOD3CrowdPool.UpsertRecord(SwapRec);
		}

		if (LastLOD3GossipUpdateSeconds < 0.0 || (NowSeconds - LastLOD3GossipUpdateSeconds) >= 2.5)
		{
			LastLOD3GossipUpdateSeconds = NowSeconds;
			UEGA_MemorySubsystem* MemSub = UEGA_MemorySubsystem::Get(this);
			const int32 CurrentDay = IsValid(WorldPortProvider) ? WorldPortProvider->GetCurrentDayIndex() : 1;
			if (IsValid(MemSub) && MemSub->IsMemorySystemEnabled())
			{
				LOD3CrowdPool.StepLOD3ProximityGossip(MemSub, CurrentDay, 320.0f);
			}
		}
	}
}

bool AEGA_SandboxArenaManager::DehydrateNPCToLOD3(AEGA_TavernNPCCharacter* NPC)
{
	if (!HasArenaAuthority() || !IsValid(NPC)) return false;
	UEGA_AgentComponent* AgentComp = NPC->GetAgentComponent();
	if (!IsValid(AgentComp)) return false;

	const FName NPCId = AgentComp->ResolveEffectiveNPCId();
	if (NPCId.IsNone()) return false;

	if (AEGA_NPCAIController* NPCCtrl = Cast<AEGA_NPCAIController>(NPC->GetController()))
	{
		NPCCtrl->StopStateTreeForLOD3(TEXT("LOD3"));
	}

	// Release transient counter presence while preserving long-lived Job/Shift assignment for rehydration.
	if (UWorld* WorldPtr = GetWorld())
	{
		for (TActorIterator<AEGA_SandboxSmartObjectStation> It(WorldPtr); It; ++It)
		{
			if (IsValid(*It) && It->GetCurrentOccupant() == NPC) It->EndWorkPosture(NPC);
		}
	}

	NPC->ApplyCognitiveLODSettings(EEGA_CognitiveLOD::LOD3_MassCrowd, false);

	if (UCharacterMovementComponent* MoveComp = NPC->GetCharacterMovement())
	{
		MoveComp->StopMovementImmediately();
		MoveComp->SetComponentTickEnabled(false);
	}
	if (USkeletalMeshComponent* SkelMesh = NPC->GetMesh())
	{
		SkelMesh->SetComponentTickEnabled(false);
	}

	const FVector HomePos = NPC->GetActorLocation();
	TPair<FVector, FVector>& Endpoints = LOD3PatrolEndpoints.FindOrAdd(
		NPCId,
		TPair<FVector, FVector>(HomePos, HomePos + FVector(-480.0f, 120.0f, 0.0f)));

	FEGA_CrowdAgentRecord CrowdRecord;
	if (LOD3CrowdPool.DehydrateActorToLOD3Crowd(AgentComp, CrowdRecord))
	{
		CrowdRecord.bHasExplicitTargetWaypoint = true;
		CrowdRecord.TargetWaypoint = Endpoints.Value;
		LOD3CrowdPool.UpsertRecord(CrowdRecord);
	}

	NPC->SetActorHiddenInGame(true);
	NPC->SetActorEnableCollision(false);
	NPC->SetActorTickEnabled(false);
	DehydratedLOD3NPCIds.Add(NPCId);
	return true;
}

bool AEGA_SandboxArenaManager::HydrateNPCFromLOD3(AEGA_TavernNPCCharacter* NPC)
{
	if (!HasArenaAuthority() || !IsValid(NPC)) return false;
	UEGA_AgentComponent* AgentComp = NPC->GetAgentComponent();
	if (!IsValid(AgentComp)) return false;

	const FName NPCId = AgentComp->ResolveEffectiveNPCId();
	if (NPCId.IsNone()) return false;

	if (const FEGA_CrowdAgentRecord* ExistingRecord = LOD3CrowdPool.FindRecordByNPCId(NPCId))
	{
		// Copy by value before HydrateActorFromLOD3Crowd swap-removes the entry from LOD3CrowdPool.
		const FEGA_CrowdAgentRecord RecordSnapshot = *ExistingRecord;
		LOD3CrowdPool.HydrateActorFromLOD3Crowd(RecordSnapshot, AgentComp, UEGA_MemorySubsystem::Get(this));
	}

	NPC->SetActorHiddenInGame(false);
	NPC->SetActorEnableCollision(true);

	if (UCharacterMovementComponent* MoveComp = NPC->GetCharacterMovement())
	{
		MoveComp->SetComponentTickEnabled(true);
	}
	if (USkeletalMeshComponent* SkelMesh = NPC->GetMesh())
	{
		SkelMesh->SetComponentTickEnabled(true);
	}

	AgentComp->CognitiveLOD = EEGA_CognitiveLOD::LOD2_SymbolicBackground;
	NPC->ApplyCognitiveLODSettings(EEGA_CognitiveLOD::LOD2_SymbolicBackground, false);

	if (AEGA_NPCAIController* NPCCtrl = Cast<AEGA_NPCAIController>(NPC->GetController()))
	{
		NPCCtrl->StartOrResumeStateTree();
	}

	DehydratedLOD3NPCIds.Remove(NPCId);
	NPC->SyncSpatialStateToHarness(AgentComp->IsInActiveDialogue());
	NPC->RefreshEmbodimentVisuals();
	return true;
}
