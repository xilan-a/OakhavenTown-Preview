// Copyright Cooker Project. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

#include "Components/EGA_AgentComponent.h"
#include "Components/EGA_SmartObjectAffordanceComponent.h"
#include "Data/EGA_CharacterCardDataAsset.h"
#include "Data/EGA_SkillDataAsset.h"
#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "Engine/EngineBaseTypes.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameplayTagsManager.h"
#include "HAL/FileManager.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Modules/EGA_ScenarioSimBackendModule.h"
#include "NativeGameplayTags.h"
#include "Ports/EGA_CorePorts.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Settings/EGA_ConfigDataAsset.h"
#include "Settings/EGA_DeveloperSettings.h"
#include "Solvers/EGA_InputSanitizer.h"
#include "Solvers/EGA_MemoryRetentionSolver.h"
#include "Solvers/EGA_PromptAssembler.h"
#include "Subsystems/EGA_HarnessWorldSubsystem.h"
#include "Subsystems/EGA_InferencePoolSubsystem.h"
#include "Subsystems/EGA_MCPBridgeSubsystem.h"
#include "Subsystems/EGA_MemorySubsystem.h"
#include "Subsystems/EGA_ToolsetRegistrySubsystem.h"
#include "Types/EGA_ActionPlanTypes.h"
#include "Types/EGA_CoreTypes.h"
#include "Types/EGA_OutputContracts.h"
#include "Types/EGA_Tags.h"
#include "Types/EGA_ToolsetTypes.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

namespace EGA_V3ArchitectureTestUtils
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Test_FinanceClearance, "EGA.Knowledge.V3TestFinanceClearance");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_Test_NeedRations, "EGA.Goal.V3TestRations");

	static constexpr EAutomationTestFlags TestFlags =
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter;

	static FEGA_FeatureConfig MakeDeterministicV3Config()
	{
		FEGA_FeatureConfig Config;
		Config.CoreAndTier.bEnableEmergentAgentEngine = true;
		Config.CoreAndTier.ActiveTier = EEGA_HardwareTier::Tier3_CloudEndpoint;
		Config.MemoryAndGossip.bEnableSQLiteWorkingMemory = true;
		Config.MemoryAndGossip.bEnableZeroComputeGossip = true;
		Config.bEnableAutonomousReflectionLoop = true;
		Config.bEnableMultiTurnNPCDialogue = true;
		Config.bEnableMultiStepReActEngine = true;
		Config.MaxInteractiveReActSteps = 5;
		Config.MaxAutonomousReActSteps = 3;
		Config.MaxConcurrentAutonomousDeliberations = 2;
		Config.AutonomousDeliberationCooldownSeconds = 30.0f;
		return Config;
	}

	static FString ExtractSectionBetween(const FString& Source, const FString& StartMarker, const FString& EndMarker)
	{
		const int32 StartIdx = Source.Find(StartMarker, ESearchCase::IgnoreCase, ESearchDir::FromStart);
		if (StartIdx == INDEX_NONE) return FString();
		const int32 ContentStart = StartIdx + StartMarker.Len();
		const int32 EndIdx = Source.Find(EndMarker, ESearchCase::IgnoreCase, ESearchDir::FromStart, ContentStart);
		return (EndIdx == INDEX_NONE) ? Source.Mid(ContentStart) : Source.Mid(ContentStart, EndIdx - ContentStart);
	}

	static void PumpPoolCallbacksUntil(
		UEGA_InferencePoolSubsystem* PoolSub,
		const TFunctionRef<bool()>& DonePredicate,
		int32 MaxPumps = 64)
	{
		if (!IsValid(PoolSub)) return;
		for (int32 Step = 0; Step < MaxPumps && !DonePredicate(); ++Step)
		{
			PoolSub->FlushPendingGameThreadCallbacks();
		}
	}

	/** Inline RAII settings guard keeping Module A tests 100% self-contained with zero EmbodiedGameAgentTests dependency. */
	struct FEGA_ScopedV3SettingsGuard final
	{
		bool bHadPrevOverride = false;
		FEGA_FeatureConfig PrevOverride;

		explicit FEGA_ScopedV3SettingsGuard(const FEGA_FeatureConfig& NewConfig)
		{
			bHadPrevOverride = UEGA_DeveloperSettings::HasRuntimeConfigOverride();
			if (bHadPrevOverride) PrevOverride = UEGA_DeveloperSettings::GetActiveConfig();
			UEGA_DeveloperSettings::SetRuntimeConfigOverride(NewConfig);
		}

		~FEGA_ScopedV3SettingsGuard()
		{
			if (bHadPrevOverride)
			{
				UEGA_DeveloperSettings::SetRuntimeConfigOverride(PrevOverride);
			}
			else
			{
				UEGA_DeveloperSettings::ClearRuntimeConfigOverride();
			}
		}

		FEGA_ScopedV3SettingsGuard(const FEGA_ScopedV3SettingsGuard&) = delete;
		FEGA_ScopedV3SettingsGuard& operator=(const FEGA_ScopedV3SettingsGuard&) = delete;
	};

	/**
	 * Standalone EGA-only RAII test rig (ZERO CoreGAS / CookerBridge / OakhavenTown / Cooker includes).
	 * Honors AGENTS.md Pitfall #1 (GI Outer for GI subsystems, transient Game World for World subsystems).
	 */
	struct FEGA_ScopedV3ArchTestRig final
	{
		FEGA_ScopedV3SettingsGuard SettingsGuard;
		TStrongObjectPtr<UGameInstance> TestGI;
		UWorld* TestWorld = nullptr;
		UEGA_MemorySubsystem* MemSub = nullptr;
		UEGA_InferencePoolSubsystem* PoolSub = nullptr;
		UEGA_HarnessWorldSubsystem* HarnessSub = nullptr;
		UEGA_ToolsetRegistrySubsystem* ToolsetReg = nullptr;
		UEGA_MCPBridgeSubsystem* MCPBridge = nullptr;
		FString TempTestDir;
		FString SessionDbPath;
		FString TelemetryJsonlPath;
		bool bRegisteredWorldContext = false;

		FEGA_ScopedV3ArchTestRig()
			: SettingsGuard(MakeDeterministicV3Config())
		{
		}

		explicit FEGA_ScopedV3ArchTestRig(const FEGA_FeatureConfig& CustomConfig)
			: SettingsGuard(CustomConfig)
		{
		}

		FEGA_ScopedV3ArchTestRig(const FEGA_ScopedV3ArchTestRig&) = delete;
		FEGA_ScopedV3ArchTestRig& operator=(const FEGA_ScopedV3ArchTestRig&) = delete;

		bool Initialize()
		{
			if (!GEngine) return false;

			const FString GuidToken = FGuid::NewGuid().ToString(EGuidFormats::Digits);
			TempTestDir = FPaths::ConvertRelativePathToFull(
				FPaths::ProjectSavedDir() / (TEXT("EGA/Tests_V3Arch_") + GuidToken));
			SessionDbPath = TempTestDir / TEXT("DB/Session_Working_Memory.db");
			TelemetryJsonlPath = TempTestDir / TEXT("Telemetry/V3Arch_Trajectory.jsonl");

			UGameInstance* CreatedGI = NewObject<UGameInstance>(GEngine);
			if (!CreatedGI) return false;

			TestGI.Reset(CreatedGI);
			TestGI->Init();

			MemSub = UEGA_MemorySubsystem::Get(TestGI.Get());
			PoolSub = UEGA_InferencePoolSubsystem::Get(TestGI.Get());
			if (!MemSub || !PoolSub) return false;

			IFileManager::Get().MakeDirectory(*(TempTestDir / TEXT("DB")), true);
			if (!MemSub->StartIsolatedSession(SessionDbPath)) return false;

			const FName UniqueWorldName(*FString::Printf(TEXT("EGA_V3ArchWorld_%s"), *GuidToken));
			TestWorld = UWorld::CreateWorld(EWorldType::Game, false, UniqueWorldName, GetTransientPackage());
			if (!TestWorld) return false;

			TestWorld->SetGameInstance(TestGI.Get());
			FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
			WorldContext.OwningGameInstance = TestGI.Get();
			WorldContext.SetCurrentWorld(TestWorld);
			bRegisteredWorldContext = true;
			TestWorld->InitializeActorsForPlay(FURL());
			TestWorld->BeginPlay();

			HarnessSub = UEGA_HarnessWorldSubsystem::Get(TestWorld);
			ToolsetReg = UEGA_ToolsetRegistrySubsystem::Get(TestWorld);
			MCPBridge = UEGA_MCPBridgeSubsystem::Get(TestWorld);
			if (!HarnessSub || !ToolsetReg || !MCPBridge) return false;

			HarnessSub->SetActiveTelemetryFilePath(TelemetryJsonlPath);
			HarnessSub->SetTelemetrySessionId(FString::Printf(TEXT("V3Arch_%s"), *GuidToken));
			return true;
		}

		AActor* SpawnAgentActor(
			FName InNPCId,
			UEGA_AgentComponent*& OutAgentComp,
			const FVector& Location = FVector::ZeroVector) const
		{
			OutAgentComp = nullptr;
			if (!TestWorld) return nullptr;

			FActorSpawnParameters SpawnParams;
			SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			AActor* Actor = TestWorld->SpawnActor<AActor>(AActor::StaticClass(), Location, FRotator::ZeroRotator, SpawnParams);
			if (!Actor) return nullptr;

			UEGA_AgentComponent* AgentComp = NewObject<UEGA_AgentComponent>(Actor);
			if (!AgentComp) return nullptr;

			AgentComp->NPCId = InNPCId;
			Actor->AddInstanceComponent(AgentComp);
			AgentComp->RegisterComponent();
			OutAgentComp = AgentComp;
			return Actor;
		}

		AActor* SpawnPlainActor(const FVector& Location = FVector::ZeroVector) const
		{
			if (!TestWorld) return nullptr;
			FActorSpawnParameters SpawnParams;
			SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			return TestWorld->SpawnActor<AActor>(AActor::StaticClass(), Location, FRotator::ZeroRotator, SpawnParams);
		}

		AActor* SpawnAffordanceActor(
			FName InObjectId,
			const FText& InDisplayName,
			FGameplayTag InInteractableTag,
			const TArray<FName>& InSupportedActions,
			UEGA_SmartObjectAffordanceComponent*& OutAffordanceComp,
			const FVector& Location = FVector::ZeroVector) const
		{
			OutAffordanceComp = nullptr;
			if (!TestWorld) return nullptr;

			FActorSpawnParameters SpawnParams;
			SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			AActor* Actor = TestWorld->SpawnActor<AActor>(AActor::StaticClass(), Location, FRotator::ZeroRotator, SpawnParams);
			if (!Actor) return nullptr;

			UEGA_SmartObjectAffordanceComponent* AffComp = NewObject<UEGA_SmartObjectAffordanceComponent>(Actor);
			if (!AffComp) return nullptr;

			AffComp->ObjectId = InObjectId;
			AffComp->DisplayName = InDisplayName;
			AffComp->InteractableTag = InInteractableTag;
			AffComp->SupportedActions = InSupportedActions;
			AffComp->bRequireSmartObjectSlotClaim = false;
			AffComp->bAutoRegisterSmartObjectOnBeginPlay = false;
			Actor->AddInstanceComponent(AffComp);
			AffComp->RegisterComponent();
			OutAffordanceComp = AffComp;
			return Actor;
		}

		~FEGA_ScopedV3ArchTestRig()
		{
			if (HarnessSub)
			{
				HarnessSub->OnReActStepProgress.Clear();
				HarnessSub->OnNPCStateTreeEventTriggered.Clear();
				HarnessSub->OnDialogueTurnCompleted.Clear();
				HarnessSub->ClearQuestGuardPort();
				HarnessSub->ClearTimeWeatherPort();
				HarnessSub->ClearSubsystemOverrides();
				HarnessSub->ClearAllNPCContextState();
				HarnessSub = nullptr;
			}

			if (MCPBridge)
			{
				MCPBridge->ClearSocialGraphPort();
				MCPBridge = nullptr;
			}

			ToolsetReg = nullptr;

			if (PoolSub)
			{
				PoolSub->OnRequestQueuedWaitingForSlot.Clear();
				PoolSub->OnEarlyFieldReady.Clear();
				PoolSub->OnPreSpeechEmbodimentReady.Clear();
				PoolSub->OnSpeechSentenceChunk.Clear();
				PoolSub->OnInferenceCompleted.Clear();
				PoolSub->CancelAllRequests();
				PoolSub->ClearCustomLLMBackend();
				PoolSub->ClearMockInferenceDispatch();
				PoolSub->ClearRuntimeApiKeyOverride();
				PoolSub->FlushPendingGameThreadCallbacks();
				PoolSub = nullptr;
			}

			if (TestWorld)
			{
				if (bRegisteredWorldContext && GEngine)
				{
					GEngine->DestroyWorldContext(TestWorld);
					bRegisteredWorldContext = false;
				}
				TestWorld->SetGameInstance(nullptr);
				TestWorld->DestroyWorld(false);
				TestWorld = nullptr;
			}

			if (MemSub)
			{
				MemSub->CloseSession();
				MemSub = nullptr;
			}

			if (TestGI.IsValid())
			{
				TestGI->Shutdown();
				TestGI->MarkAsGarbage();
				TestGI.Reset();
			}

			if (!TempTestDir.IsEmpty())
			{
				IFileManager::Get().DeleteDirectory(*TempTestDir, false, true);
			}
		}
	};

	static UEGA_CharacterCardDataAsset* CreateV3TestCard(
		FName InNpcId,
		const FString& InDisplayName,
		const FString& InCorePersona)
	{
		UEGA_CharacterCardDataAsset* Card = NewObject<UEGA_CharacterCardDataAsset>(GetTransientPackage());
		if (!Card) return nullptr;
		Card->NpcId = InNpcId;
		Card->DisplayName = FText::FromString(InDisplayName);
		Card->CorePersona = InCorePersona;
		return Card;
	}
}

// =================================================================================================
// TEST 1: Native ToolsetRegistry — Progressive Disclosure, Lossless Schema & Dynamic Permissions
// =================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_V3_ToolsetRegistryProgressiveLosslessTest,
	"EmbodiedGameAgent.V3.ToolsetRegistry.ProgressiveDisclosureAndLosslessSchema",
	EGA_V3ArchitectureTestUtils::TestFlags)

bool FEGA_V3_ToolsetRegistryProgressiveLosslessTest::RunTest(const FString& Parameters)
{
	using namespace EGA_V3ArchitectureTestUtils;

	FEGA_ScopedV3ArchTestRig Rig;
	TestTrue(TEXT("V3 test rig initialized"), Rig.Initialize());
	if (!Rig.ToolsetReg || !Rig.HarnessSub) return false;

	// 1. Built-in worldview-agnostic Core Toolsets auto-registered
	TestTrue(TEXT("CoreDiscovery built-in registered"), Rig.ToolsetReg->HasToolset(TEXT("CoreDiscovery")));
	TestTrue(TEXT("SelfAndSocial built-in registered"), Rig.ToolsetReg->HasToolset(TEXT("SelfAndSocial")));
	TestTrue(TEXT("WorldDiscovery built-in registered"), Rig.ToolsetReg->HasToolset(TEXT("WorldDiscovery")));
	TestTrue(TEXT("EmbodiedPlan built-in registered"), Rig.ToolsetReg->HasToolset(TEXT("EmbodiedPlan")));

	// 2. Register custom domain Toolset with long >120-char lossless description & permission gate
	const FString LongLosslessDesc = TEXT(
		"Atomically verifies customer liquidity, executes AUTO_DEDUCT_FROM_CALLER_WALLET into escrow on the authoritative server, "
		"and records cryptographic settlement BEFORE any dialogue speech may be emitted.");
	const FString LongParamDesc = TEXT(
		"Exact non-negative integer currency amount transferred atomically on the server BEFORE generating final speech.");

	FEGA_RegisteredToolset FinanceToolset;
	FinanceToolset.ToolsetName = TEXT("TestFinance");
	FinanceToolset.DisplaySummary = TEXT("Authoritative escrow & currency settlement tools");
	FinanceToolset.bAlwaysExpanded = false;
	FinanceToolset.bAllowedInInteractive = true;
	FinanceToolset.bAllowedInAutonomous = false;

	FEGA_ToolSchema SettleSchema;
	SettleSchema.ToolName = TEXT("settle_contract_vault");
	SettleSchema.ToolsetName = TEXT("TestFinance");
	SettleSchema.AccessMode = EEGA_ToolAccessMode::Write;
	SettleSchema.Description = LongLosslessDesc;
	SettleSchema.PreconditionHint = TEXT("Requires CallerKnowledgeTags to hold EGA.Knowledge.V3TestFinanceClearance and alive status.");

	FEGA_ToolParamSchema AmountParam;
	AmountParam.ParamName = TEXT("escrow_amount");
	AmountParam.ParamType = TEXT("integer");
	AmountParam.Description = LongParamDesc;
	AmountParam.bRequired = true;
	SettleSchema.Parameters.Add(AmountParam);

	FEGA_ToolParamSchema KindParam;
	KindParam.ParamName = TEXT("settlement_kind");
	KindParam.ParamType = TEXT("string");
	KindParam.Description = TEXT("Classification of the vault settlement transaction.");
	KindParam.EnumValues = { TEXT("escrow"), TEXT("repayment"), TEXT("penalty") };
	KindParam.bRequired = false;
	KindParam.DefaultValue = TEXT("escrow");
	SettleSchema.Parameters.Add(KindParam);

	FinanceToolset.Tools.Add(SettleSchema);
	FinanceToolset.PermissionCheckFunc = [](const FEGA_ToolCallContext& Ctx, FString& OutDenyReason) -> bool
	{
		if (!Ctx.CallerKnowledgeTags.HasTag(Tag_Test_FinanceClearance.GetTag()))
		{
			OutDenyReason = TEXT("MissingFinanceClearance");
			return false;
		}
		return true;
	};
	FinanceToolset.ExecuteToolFunc = [](const FEGA_ToolCallContext& Ctx, const FString& ToolName, const FString& ArgsJson) -> FEGA_ToolExecutionOutcome
	{
		return FEGA_ToolExecutionOutcome::MakeSuccess(TEXT("{\"ok\":true,\"settled\":true}"));
	};

	TestTrue(TEXT("Registered TestFinance custom toolset"), Rig.ToolsetReg->RegisterToolset(FinanceToolset));

	// 3. Lossless schema retrieval & formatting (ZERO 44-char truncation!)
	FEGA_ToolSchema FoundSchema;
	TestTrue(TEXT("Found settle_contract_vault schema"), Rig.ToolsetReg->TryFindToolSchema(TEXT("settle_contract_vault"), FoundSchema));
	TestTrue(TEXT("Schema description length > 100 chars (no 44-char truncation)"), FoundSchema.Description.Len() > 100);
	const FString LosslessRendered = UEGA_ToolsetRegistrySubsystem::FormatToolSchemaLossless(FoundSchema);
	TestTrue(TEXT("Lossless format preserves full description token"), LosslessRendered.Contains(TEXT("AUTO_DEDUCT_FROM_CALLER_WALLET")));
	TestTrue(TEXT("Lossless format preserves full param description"), LosslessRendered.Contains(TEXT("transferred atomically on the server BEFORE generating final speech")));
	TestTrue(TEXT("Lossless format preserves enum values"), LosslessRendered.Contains(TEXT("repayment")));

	// 4. Verify UEGA_SkillDataAsset lossless prompt assembly (zero 44-char truncation in PromptAssembler)
	UEGA_SkillDataAsset* TestSkill = NewObject<UEGA_SkillDataAsset>(GetTransientPackage());
	TestSkill->SkillTag = EGA_Tags::Skill_Commerce;
	TestSkill->DisplayName = FText::FromString(TEXT("EscrowSkill"));
	FEGA_MCPToolSignature LegacySig;
	LegacySig.ToolName = TEXT("settle_contract_vault");
	LegacySig.Description = LongLosslessDesc;
	FEGA_MCPToolParamDescriptor LegacyParam;
	LegacyParam.ParamName = TEXT("escrow_amount");
	LegacyParam.ParamType = TEXT("integer");
	LegacyParam.Description = LongParamDesc;
	LegacyParam.bRequired = true;
	LegacySig.Parameters.Add(LegacyParam);
	TestSkill->ToolSignatures.Add(LegacySig);

	UEGA_CharacterCardDataAsset* Card = CreateV3TestCard(TEXT("NPC_V3_Banker"), TEXT("V3 Banker"), TEXT("Precise escrow auditor."));
	FEGA_PromptAssemblyContext PromptCtx;
	PromptCtx.CharacterCard = Card;
	PromptCtx.MountedSkills.Add(TestSkill);
	PromptCtx.SanitizedSandwichPlayerInput = TEXT("Settle my escrow vault.");
	const FEGA_AssembledPromptBundle Assembled = FEGA_PromptAssembler::AssembleActorDialoguePrompt(PromptCtx, MakeDeterministicV3Config());
	TestTrue(TEXT("PromptAssembler emits FULL untruncated skill description (>44 chars)"), Assembled.FullUserPrompt.Contains(TEXT("AUTO_DEDUCT_FROM_CALLER_WALLET")));
	TestTrue(TEXT("PromptAssembler emits FULL untruncated parameter description"), Assembled.FullUserPrompt.Contains(TEXT("BEFORE generating final speech")));

	// 5. Two-level progressive disclosure: Level-1 directory vs Level-2 describe_toolset expansion
	UEGA_AgentComponent* BankerAgent = nullptr;
	AActor* BankerActor = Rig.SpawnAgentActor(TEXT("NPC_V3_Banker"), BankerAgent);
	TestNotNull(TEXT("Spawned banker actor"), BankerActor);

	FEGA_ToolCallContext AuthCtx;
	AuthCtx.World = Rig.TestWorld;
	AuthCtx.CallerNPCId = TEXT("NPC_V3_Banker");
	AuthCtx.CallerActor = BankerActor;
	AuthCtx.BrainMode = EEGA_BrainMode::Interactive;
	AuthCtx.CallerKnowledgeTags.AddTag(Tag_Test_FinanceClearance.GetTag());

	const TSet<FName> EmptyExpanded;
	const FString Level1Manifest = Rig.ToolsetReg->BuildToolsetManifestForContext(AuthCtx, EmptyExpanded);
	TestTrue(TEXT("Level-1 manifest lists TestFinance in compact directory"), Level1Manifest.Contains(TEXT("TestFinance")));
	TestFalse(TEXT("Level-1 manifest defers unexpanded tool parameter schema"), Level1Manifest.Contains(TEXT("settlement_kind")));

	const FEGA_ToolExecutionOutcome ListOutcome = Rig.ToolsetReg->ExecuteToolCall(AuthCtx, TEXT("list_toolsets"), TEXT("{}"));
	TestTrue(TEXT("list_toolsets executes successfully"), ListOutcome.bSuccess);
	TestTrue(TEXT("list_toolsets includes permitted TestFinance"), ListOutcome.ResultJson.Contains(TEXT("TestFinance")));

	const FEGA_ToolExecutionOutcome DescribeOutcome = Rig.ToolsetReg->ExecuteToolCall(
		AuthCtx,
		TEXT("describe_toolset"),
		TEXT("{\"toolset_name\":\"TestFinance\"}"));
	TestTrue(TEXT("describe_toolset(TestFinance) succeeds for authorized caller"), DescribeOutcome.bSuccess);
	TestTrue(TEXT("describe_toolset returns full lossless description"), DescribeOutcome.ResultJson.Contains(TEXT("AUTO_DEDUCT_FROM_CALLER_WALLET")));
	TestTrue(TEXT("describe_toolset returns enum values"), DescribeOutcome.ResultJson.Contains(TEXT("repayment")));

	TSet<FName> ExpandedWithFinance;
	ExpandedWithFinance.Add(TEXT("TestFinance"));
	const FString Level2Manifest = Rig.ToolsetReg->BuildToolsetManifestForContext(AuthCtx, ExpandedWithFinance);
	TestTrue(TEXT("Level-2 expanded manifest includes full tool & param schemas"), Level2Manifest.Contains(TEXT("settlement_kind")));

	// 5B. Round 11B: Dynamic AutoExpandCheckFunc expands matched callers while keeping non-matched permitted callers compact in ToolsetDirectory
	FEGA_RegisteredToolset DynamicRoleToolset;
	DynamicRoleToolset.ToolsetName = TEXT("DynamicRoleTools");
	DynamicRoleToolset.DisplaySummary = TEXT("Role-adaptive audit tools using AutoExpandCheckFunc");
	DynamicRoleToolset.bAlwaysExpanded = false;
	DynamicRoleToolset.bAutoExpandInInteractive = false;
	DynamicRoleToolset.bAutoExpandInAutonomous = false;
	DynamicRoleToolset.bAllowedInInteractive = true;
	DynamicRoleToolset.bAllowedInAutonomous = true;
	DynamicRoleToolset.AutoExpandCheckFunc = [](const FEGA_ToolCallContext& Ctx) -> bool
	{
		return Ctx.BrainMode == EEGA_BrainMode::Interactive
			&& Ctx.CallerKnowledgeTags.HasTag(Tag_Test_FinanceClearance.GetTag());
	};
	{
		FEGA_ToolSchema RoleTool;
		RoleTool.ToolName = TEXT("role_audit_ledger");
		RoleTool.ToolsetName = TEXT("DynamicRoleTools");
		RoleTool.AccessMode = EEGA_ToolAccessMode::Read;
		RoleTool.Description = TEXT("Audits role-specific ledger entries dynamically expanded only for qualified callers.");
		FEGA_ToolParamSchema EpochParam;
		EpochParam.ParamName = TEXT("ledger_epoch_key");
		EpochParam.ParamType = TEXT("string");
		EpochParam.Description = TEXT("Ledger epoch token to inspect.");
		EpochParam.bRequired = true;
		RoleTool.Parameters.Add(EpochParam);
		DynamicRoleToolset.Tools.Add(RoleTool);
	}
	DynamicRoleToolset.ExecuteToolFunc = [](const FEGA_ToolCallContext&, const FString&, const FString&) -> FEGA_ToolExecutionOutcome
	{
		return FEGA_ToolExecutionOutcome::MakeSuccess(TEXT("{\"ok\":true,\"ledger\":\"clean\"}"));
	};
	TestTrue(TEXT("Registered DynamicRoleTools with AutoExpandCheckFunc"), Rig.ToolsetReg->RegisterToolset(DynamicRoleToolset));

	const FString MatchedDynManifest = Rig.ToolsetReg->BuildToolsetManifestForContext(AuthCtx, EmptyExpanded);
	TestTrue(TEXT("AutoExpandCheckFunc auto-expands full schema for context-matched caller"), MatchedDynManifest.Contains(TEXT("ledger_epoch_key")));

	// 6. Dynamic permission pruning & Dead/KO incapacitation guard
	FEGA_ToolCallContext UnauthCtx = AuthCtx;
	UnauthCtx.CallerKnowledgeTags.Reset();
	const FString UnmatchedDynManifest = Rig.ToolsetReg->BuildToolsetManifestForContext(UnauthCtx, EmptyExpanded);
	TestTrue(TEXT("Non-matched permitted caller still sees DynamicRoleTools in compact ToolsetDirectory"), UnmatchedDynManifest.Contains(TEXT("DynamicRoleTools")));
	TestFalse(TEXT("Non-matched permitted caller does NOT auto-expand DynamicRoleTools schema"), UnmatchedDynManifest.Contains(TEXT("ledger_epoch_key")));
	FString DenyReason;
	TestFalse(TEXT("Unauthorized caller denied TestFinance"), Rig.ToolsetReg->IsToolsetPermittedForContext(TEXT("TestFinance"), UnauthCtx, &DenyReason));
	TestEqual(TEXT("Deny reason propagated"), DenyReason, FString(TEXT("MissingFinanceClearance")));
	TestFalse(TEXT("Unauthorized Level-1 manifest hides TestFinance"), UnmatchedDynManifest.Contains(TEXT("TestFinance")));
	const FEGA_ToolExecutionOutcome DeniedOutcome = Rig.ToolsetReg->ExecuteToolCall(UnauthCtx, TEXT("settle_contract_vault"), TEXT("{\"escrow_amount\":100}"));
	TestFalse(TEXT("Unauthorized ExecuteToolCall hard-rejected"), DeniedOutcome.bSuccess);

	FEGA_ToolCallContext AutoCtx = AuthCtx;
	AutoCtx.BrainMode = EEGA_BrainMode::Autonomous;
	TestFalse(TEXT("Interactive-only TestFinance denied in Autonomous brain mode"), Rig.ToolsetReg->IsToolsetPermittedForContext(TEXT("TestFinance"), AutoCtx));
	const FString AutoDynManifest = Rig.ToolsetReg->BuildToolsetManifestForContext(AutoCtx, EmptyExpanded);
	TestTrue(TEXT("AutoExpandCheckFunc keeps DynamicRoleTools compact in directory when Autonomous does not match"), AutoDynManifest.Contains(TEXT("DynamicRoleTools")));
	TestFalse(TEXT("AutoExpandCheckFunc does NOT expand DynamicRoleTools in Autonomous mode"), AutoDynManifest.Contains(TEXT("ledger_epoch_key")));

	BankerAgent->SetCombatStateAuthoritative(EEGA_CombatEscalationLevel::L3_LethalArmed, EEGA_CombatIncapacitationState::PermanentlyDead);
	const FEGA_ToolExecutionOutcome DeadOutcome = Rig.ToolsetReg->ExecuteToolCall(AuthCtx, TEXT("settle_contract_vault"), TEXT("{\"escrow_amount\":100}"));
	TestFalse(TEXT("Dead caller hard-rejected from executing Write tools"), DeadOutcome.bSuccess);

	return !HasAnyErrors();
}

// =================================================================================================
// TEST 2: Multi-Step ReAct — Authoritative Read/Write Execution Strictly BEFORE Speech Generation
// =================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_V3_ReActMultiStepRealityBeforeSpeechTest,
	"EmbodiedGameAgent.V3.ReAct.MultiStepReadWriteBeforeSpeech",
	EGA_V3ArchitectureTestUtils::TestFlags)

bool FEGA_V3_ReActMultiStepRealityBeforeSpeechTest::RunTest(const FString& Parameters)
{
	using namespace EGA_V3ArchitectureTestUtils;

	FEGA_ScopedV3ArchTestRig Rig;
	TestTrue(TEXT("V3 test rig initialized"), Rig.Initialize());
	if (!Rig.ToolsetReg || !Rig.HarnessSub || !Rig.PoolSub) return false;

	UEGA_AgentComponent* BrokerAgent = nullptr;
	AActor* BrokerActor = Rig.SpawnAgentActor(TEXT("NPC_V3_Broker"), BrokerAgent);
	AActor* CustomerActor = Rig.SpawnPlainActor(FVector(150.0f, 0.0f, 0.0f));
	UEGA_CharacterCardDataAsset* BrokerCard = CreateV3TestCard(TEXT("NPC_V3_Broker"), TEXT("Broker"), TEXT("Strict escrow broker who verifies funds before speaking."));
	BrokerAgent->CharacterCard = BrokerCard;
	Rig.HarnessSub->RegisterCharacterCardForNPC(TEXT("NPC_V3_Broker"), BrokerCard);

	int32 CustomerWallet = 80;
	int32 BrokerWallet = 0;

	FEGA_RegisteredToolset BrokerToolset;
	BrokerToolset.ToolsetName = TEXT("BrokerVault");
	BrokerToolset.DisplaySummary = TEXT("Inspect customer balance and execute atomic escrow transfers");
	BrokerToolset.bAlwaysExpanded = false;

	FEGA_ToolSchema InspectTool;
	InspectTool.ToolName = TEXT("inspect_customer_balance");
	InspectTool.ToolsetName = TEXT("BrokerVault");
	InspectTool.AccessMode = EEGA_ToolAccessMode::Read;
	InspectTool.Description = TEXT("Reads the authoritative customer wallet balance without side effects.");
	BrokerToolset.Tools.Add(InspectTool);

	FEGA_ToolSchema TransferTool;
	TransferTool.ToolName = TEXT("transfer_escrow_fee");
	TransferTool.ToolsetName = TEXT("BrokerVault");
	TransferTool.AccessMode = EEGA_ToolAccessMode::Write;
	TransferTool.Description = TEXT("Atomically deducts fee from customer wallet into broker pocket BEFORE speech.");
	FEGA_ToolParamSchema FeeParam;
	FeeParam.ParamName = TEXT("amount");
	FeeParam.ParamType = TEXT("integer");
	FeeParam.Description = TEXT("Positive currency amount to deduct atomically.");
	FeeParam.bRequired = true;
	TransferTool.Parameters.Add(FeeParam);
	BrokerToolset.Tools.Add(TransferTool);

	BrokerToolset.ExecuteToolFunc = [&CustomerWallet, &BrokerWallet](
		const FEGA_ToolCallContext& Ctx,
		const FString& ToolName,
		const FString& ArgsJson) -> FEGA_ToolExecutionOutcome
	{
		if (ToolName.Equals(TEXT("inspect_customer_balance"), ESearchCase::IgnoreCase))
		{
			return FEGA_ToolExecutionOutcome::MakeSuccess(FString::Printf(
				TEXT("{\"ok\":true,\"customer_balance\":%d,\"required_fee\":500}"),
				CustomerWallet));
		}
		if (ToolName.Equals(TEXT("transfer_escrow_fee"), ESearchCase::IgnoreCase))
		{
			const int32 Fee = 500;
			if (CustomerWallet < Fee)
			{
				return FEGA_ToolExecutionOutcome::MakeError(
					TEXT("InsufficientFunds"),
					FString::Printf(TEXT("Customer only has %d, need %d"), CustomerWallet, Fee),
					FString::Printf(TEXT("\"customer_balance\":%d,\"required_fee\":%d"), CustomerWallet, Fee));
			}
			CustomerWallet -= Fee;
			BrokerWallet += Fee;
			return FEGA_ToolExecutionOutcome::MakeSuccess(
				FString::Printf(TEXT("{\"ok\":true,\"transferred\":%d,\"customer_balance\":%d,\"broker_balance\":%d}"),
					Fee, CustomerWallet, BrokerWallet),
				true);
		}
		return FEGA_ToolExecutionOutcome::MakeError(TEXT("UnknownTool"), ToolName);
	};
	TestTrue(TEXT("Registered BrokerVault toolset"), Rig.ToolsetReg->RegisterToolset(BrokerToolset));

	int32 ProgressEventCount = 0;
	Rig.HarnessSub->OnReActStepProgress.AddLambda([&ProgressEventCount](FName, FGuid, int32, const FString&)
	{
		++ProgressEventCount;
	});

	int32 ObservedCustomerWalletBeforeSpeech = -1;
	int32 ObservedBrokerWalletBeforeSpeech = -1;

	Rig.PoolSub->SetMockInferenceDispatch(FOnMockInferenceDispatch::CreateLambda(
		[PoolSub = Rig.PoolSub, &CustomerWallet, &BrokerWallet, &ObservedCustomerWalletBeforeSpeech, &ObservedBrokerWalletBeforeSpeech](
			const FEGA_InferencePoolRequest& PoolReq,
			const FEGA_LLMChatRequest& CompiledReq) -> bool
		{
			const FString Scratchpad = ExtractSectionBetween(
				CompiledReq.UserPrompt,
				TEXT("[ReActToolResults]:"),
				TEXT("[AUTHOR'S NOTE @Depth 0"));

			FString ResponseJson;
			if (!Scratchpad.Contains(TEXT("Tool=describe_toolset"), ESearchCase::IgnoreCase))
			{
				ResponseJson = TEXT("{\"step_type\":\"tool_calls\",\"thought\":\"Expand BrokerVault schema first\",\"calls\":[{\"tool\":\"describe_toolset\",\"args\":{\"toolset_name\":\"BrokerVault\"}}]}");
			}
			else if (!Scratchpad.Contains(TEXT("Tool=inspect_customer_balance"), ESearchCase::IgnoreCase))
			{
				ResponseJson = TEXT("{\"step_type\":\"tool_calls\",\"thought\":\"Check authoritative customer balance\",\"calls\":[{\"tool\":\"inspect_customer_balance\",\"args\":{}}]}");
			}
			else if (!Scratchpad.Contains(TEXT("Tool=transfer_escrow_fee"), ESearchCase::IgnoreCase))
			{
				ResponseJson = TEXT("{\"step_type\":\"tool_calls\",\"thought\":\"Execute authoritative 500 escrow transfer before speaking\",\"calls\":[{\"tool\":\"transfer_escrow_fee\",\"args\":{\"amount\":500}}]}");
			}
			else
			{
				// Snapshot live C++ state STRICTLY BEFORE final speech is emitted!
				ObservedCustomerWalletBeforeSpeech = CustomerWallet;
				ObservedBrokerWalletBeforeSpeech = BrokerWallet;
				const bool bTransferSucceeded = Scratchpad.Contains(TEXT("\"transferred\":500"), ESearchCase::IgnoreCase);
				if (bTransferSucceeded)
				{
					ResponseJson = TEXT("{\"step_type\":\"final\",\"thought\":\"Authoritative transfer succeeded\",\"final_actor_output\":{\"subtext\":\"Escrow settled\",\"face_emotion\":\"Respect\",\"leak_emotion\":\"None\",\"gesture\":\"WaveHand\",\"mcp_tool_call\":{\"tool_name\":\"none\",\"target_id\":\"\",\"quantity\":0,\"unit_price_ratio\":1.0,\"payload_json\":\"{}\"},\"speech\":\"CONFIRMED: 500 settled in escrow.\"}}");
				}
				else
				{
					ResponseJson = TEXT("{\"step_type\":\"final\",\"thought\":\"Transfer rejected by C++ authority\",\"final_actor_output\":{\"subtext\":\"Not enough funds\",\"face_emotion\":\"Suspicion\",\"leak_emotion\":\"None\",\"gesture\":\"WaveHand\",\"mcp_tool_call\":{\"tool_name\":\"none\",\"target_id\":\"\",\"quantity\":0,\"unit_price_ratio\":1.0,\"payload_json\":\"{}\"},\"speech\":\"REFUSED: InsufficientFunds verified.\"}}");
				}
			}

			PoolSub->FinishManualInferenceRequest(PoolReq.RequestId, true, ResponseJson);
			return true;
		}));

	FEGA_ToolCallContext ToolCtx;
	ToolCtx.World = Rig.TestWorld;
	ToolCtx.CallerNPCId = TEXT("NPC_V3_Broker");
	ToolCtx.CallerActor = BrokerActor;
	ToolCtx.InterlocutorEntityId = TEXT("Player");
	ToolCtx.InterlocutorActor = CustomerActor;
	ToolCtx.BrainMode = EEGA_BrainMode::Interactive;

	FEGA_PromptAssemblyContext PromptCtx;
	PromptCtx.CharacterCard = BrokerCard;
	PromptCtx.SanitizedSandwichPlayerInput = TEXT("Take 500 from my wallet to settle the escrow.");

	// Subtest A: Broke customer (80 < 500) -> truthful refusal, 0 deducted
	bool bDoneA = false;
	bool bOkA = false;
	FEGA_ActorStreamOutput OutA;
	TArray<FEGA_ReActTraceEntry> TraceA;
	const FGuid LoopA = Rig.HarnessSub->RunInteractiveReActTurn(
		ToolCtx,
		PromptCtx,
		[&](bool bSuccess, const FEGA_ActorStreamOutput& FinalOut, const TArray<FEGA_ReActTraceEntry>& Trace)
		{
			bDoneA = true;
			bOkA = bSuccess;
			OutA = FinalOut;
			TraceA = Trace;
		});
	TestTrue(TEXT("LoopA dispatched"), LoopA.IsValid());
	PumpPoolCallbacksUntil(Rig.PoolSub, [&]() { return bDoneA; });

	TestTrue(TEXT("Subtest A completed successfully"), bDoneA && bOkA);
	TestEqual(TEXT("Subtest A executed 3 ReAct tool steps before final speech"), TraceA.Num(), 3);
	TestEqual(TEXT("Subtest A broke customer keeps all 80"), CustomerWallet, 80);
	TestEqual(TEXT("Subtest A broker receives 0"), BrokerWallet, 0);
	TestTrue(TEXT("Subtest A transfer tool returned InsufficientFunds"), TraceA.Num() == 3 && !TraceA[2].Outcome.bSuccess && TraceA[2].Outcome.ErrorCode == TEXT("InsufficientFunds"));
	TestTrue(TEXT("Subtest A final speech truthfully refuses"), OutA.Speech.Contains(TEXT("REFUSED")));
	TestTrue(TEXT("OnReActStepProgress broadcast intermediate tool steps"), ProgressEventCount >= 3);

	// Subtest B: Funded customer (650 >= 500) -> 500 deducted STRICTLY BEFORE speech generation
	CustomerWallet = 650;
	BrokerWallet = 0;
	ObservedCustomerWalletBeforeSpeech = -1;
	ObservedBrokerWalletBeforeSpeech = -1;

	bool bDoneB = false;
	bool bOkB = false;
	FEGA_ActorStreamOutput OutB;
	TArray<FEGA_ReActTraceEntry> TraceB;
	const FGuid LoopB = Rig.HarnessSub->RunInteractiveReActTurn(
		ToolCtx,
		PromptCtx,
		[&](bool bSuccess, const FEGA_ActorStreamOutput& FinalOut, const TArray<FEGA_ReActTraceEntry>& Trace)
		{
			bDoneB = true;
			bOkB = bSuccess;
			OutB = FinalOut;
			TraceB = Trace;
		});
	TestTrue(TEXT("LoopB dispatched"), LoopB.IsValid());
	PumpPoolCallbacksUntil(Rig.PoolSub, [&]() { return bDoneB; });

	TestTrue(TEXT("Subtest B completed successfully"), bDoneB && bOkB);
	TestEqual(TEXT("Subtest B executed 3 ReAct tool steps before final speech"), TraceB.Num(), 3);
	TestTrue(TEXT("Subtest B transfer tool succeeded in C++"), TraceB.Num() == 3 && TraceB[2].Outcome.bSuccess);
	TestEqual(TEXT("Subtest B customer balance mutated to 150 STRICTLY BEFORE speech"), ObservedCustomerWalletBeforeSpeech, 150);
	TestEqual(TEXT("Subtest B broker balance mutated to 500 STRICTLY BEFORE speech"), ObservedBrokerWalletBeforeSpeech, 500);
	TestTrue(TEXT("Subtest B final speech confirms settled escrow"), OutB.Speech.Contains(TEXT("CONFIRMED")));

	return !HasAnyErrors();
}

// =================================================================================================
// TEST 3: Two-Brain Architecture — Unified Interactive (Player + Peer) vs Lightweight Autonomous
// =================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_V3_TwoBrainUnifiedInteractiveAndAutonomousTest,
	"EmbodiedGameAgent.V3.TwoBrain.UnifiedInteractivePlayerAndPeer",
	EGA_V3ArchitectureTestUtils::TestFlags)

bool FEGA_V3_TwoBrainUnifiedInteractiveAndAutonomousTest::RunTest(const FString& Parameters)
{
	using namespace EGA_V3ArchitectureTestUtils;

	FEGA_ScopedV3ArchTestRig Rig;
	TestTrue(TEXT("V3 test rig initialized"), Rig.Initialize());
	if (!Rig.ToolsetReg || !Rig.HarnessSub || !Rig.PoolSub) return false;

	UEGA_AgentComponent* AliceAgent = nullptr;
	UEGA_AgentComponent* BobAgent = nullptr;
	AActor* AliceActor = Rig.SpawnAgentActor(TEXT("NPC_V3_Alice"), AliceAgent, FVector(0.0f, 0.0f, 0.0f));
	AActor* BobActor = Rig.SpawnAgentActor(TEXT("NPC_V3_Bob"), BobAgent, FVector(180.0f, 0.0f, 0.0f));
	AActor* PlayerActor = Rig.SpawnPlainActor(FVector(-180.0f, 0.0f, 0.0f));

	UEGA_CharacterCardDataAsset* AliceCard = CreateV3TestCard(TEXT("NPC_V3_Alice"), TEXT("Alice"), TEXT("Pragmatic negotiator treating players and peers equally."));
	AliceAgent->CharacterCard = AliceCard;
	Rig.HarnessSub->RegisterCharacterCardForNPC(TEXT("NPC_V3_Alice"), AliceCard);

	UEGA_SmartObjectAffordanceComponent* CanteenAff = nullptr;
	Rig.SpawnAffordanceActor(
		TEXT("SO_V3_Canteen"),
		FText::FromString(TEXT("Public Canteen")),
		EGA_Tags::Interactable_DiningTable,
		{ TEXT("eat") },
		CanteenAff,
		FVector(420.0f, 0.0f, 0.0f));
	CanteenAff->SatisfiesNeedTags.AddTag(Tag_Test_NeedRations.GetTag());
	CanteenAff->OwnershipNorm = EEGA_OwnershipNorm::PublicFree;

	// Shared Interactive-only toolset verifying Player & Peer parity + Autonomous Brain isolation
	TArray<FString> RecordedPacts;
	FEGA_RegisteredToolset PactToolset;
	PactToolset.ToolsetName = TEXT("SharedAgreement");
	PactToolset.DisplaySummary = TEXT("Records authoritative pacts between caller and any interlocutor (Player or NPC)");
	PactToolset.bAlwaysExpanded = true;
	PactToolset.bAllowedInInteractive = true;
	PactToolset.bAllowedInAutonomous = false;

	FEGA_ToolSchema PactSchema;
	PactSchema.ToolName = TEXT("record_deal_pact");
	PactSchema.ToolsetName = TEXT("SharedAgreement");
	PactSchema.AccessMode = EEGA_ToolAccessMode::Write;
	PactSchema.Description = TEXT("Authoritatively binds a pact between CallerNPCId and InterlocutorEntityId.");
	PactSchema.bAllowedInInteractive = true;
	PactSchema.bAllowedInAutonomous = false;
	PactToolset.Tools.Add(PactSchema);
	PactToolset.ExecuteToolFunc = [&RecordedPacts](const FEGA_ToolCallContext& Ctx, const FString&, const FString&) -> FEGA_ToolExecutionOutcome
	{
		const FString Entry = FString::Printf(TEXT("%s->%s"), *Ctx.CallerNPCId.ToString(), *Ctx.InterlocutorEntityId.ToString());
		RecordedPacts.Add(Entry);
		return FEGA_ToolExecutionOutcome::MakeSuccess(FString::Printf(TEXT("{\"ok\":true,\"pact\":\"%s\"}"), *Entry));
	};
	TestTrue(TEXT("Registered SharedAgreement toolset"), Rig.ToolsetReg->RegisterToolset(PactToolset));

	int32 AutonomousStepsExecuted = 0;
	bool bAutonomousSawBrainMarker = false;

	Rig.PoolSub->SetMockInferenceDispatch(FOnMockInferenceDispatch::CreateLambda(
		[PoolSub = Rig.PoolSub, &AutonomousStepsExecuted, &bAutonomousSawBrainMarker](
			const FEGA_InferencePoolRequest& PoolReq,
			const FEGA_LLMChatRequest& CompiledReq) -> bool
		{
			const bool bIsAutonomous = CompiledReq.SystemPrompt.Contains(TEXT("BrainMode=Autonomous"), ESearchCase::IgnoreCase)
				|| CompiledReq.UserPrompt.Contains(TEXT("BrainMode=Autonomous"), ESearchCase::IgnoreCase);
			const FString Scratchpad = ExtractSectionBetween(
				CompiledReq.UserPrompt,
				TEXT("[ReActToolResults]:"),
				TEXT("[AUTHOR'S NOTE @Depth 0"));

			FString ResponseJson;
			if (bIsAutonomous)
			{
				bAutonomousSawBrainMarker = true;
				++AutonomousStepsExecuted;
				if (!Scratchpad.Contains(TEXT("Tool=search_world_affordances"), ESearchCase::IgnoreCase))
				{
					ResponseJson = TEXT("{\"step_type\":\"tool_calls\",\"thought\":\"Find nearby rations affordance\",\"calls\":[{\"tool\":\"search_world_affordances\",\"args\":{\"goal_tag\":\"EGA.Goal.V3TestRations\",\"max_results\":4}}]}");
				}
				else
				{
					ResponseJson = TEXT("{\"step_type\":\"final\",\"thought\":\"Enqueue embodied eat plan\",\"final_autonomous_plan\":{\"current_motivation\":\"Satisfy hunger at discovered canteen\",\"emotional_shift\":\"Neutral\",\"plan_steps\":[{\"primitive_tool\":\"UseSmartObject\",\"target_id\":\"SO_V3_Canteen\",\"action_arg\":\"eat\",\"gait\":\"walk\",\"expected_duration\":5.0}]}}");
				}
			}
			else
			{
				if (!Scratchpad.Contains(TEXT("Tool=record_deal_pact"), ESearchCase::IgnoreCase))
				{
					ResponseJson = TEXT("{\"step_type\":\"tool_calls\",\"thought\":\"Record pact atomically\",\"calls\":[{\"tool\":\"record_deal_pact\",\"args\":{}}]}");
				}
				else
				{
					ResponseJson = TEXT("{\"step_type\":\"final\",\"thought\":\"Pact recorded\",\"final_actor_output\":{\"subtext\":\"Agreed\",\"face_emotion\":\"Joy\",\"leak_emotion\":\"None\",\"gesture\":\"WaveHand\",\"mcp_tool_call\":{\"tool_name\":\"none\",\"target_id\":\"\",\"quantity\":0,\"unit_price_ratio\":1.0,\"payload_json\":\"{}\"},\"speech\":\"Deal sealed.\"}}");
				}
			}

			PoolSub->FinishManualInferenceRequest(PoolReq.RequestId, true, ResponseJson);
			return true;
		}));

	// 1. Unified Interactive Brain with Player
	FEGA_ToolCallContext PlayerCtx;
	PlayerCtx.World = Rig.TestWorld;
	PlayerCtx.CallerNPCId = TEXT("NPC_V3_Alice");
	PlayerCtx.CallerActor = AliceActor;
	PlayerCtx.InterlocutorEntityId = TEXT("Player");
	PlayerCtx.InterlocutorActor = PlayerActor;
	PlayerCtx.BrainMode = EEGA_BrainMode::Interactive;

	FEGA_PromptAssemblyContext PromptCtx;
	PromptCtx.CharacterCard = AliceCard;
	PromptCtx.SanitizedSandwichPlayerInput = TEXT("Let us seal a pact.");

	bool bPlayerDone = false;
	bool bPlayerOk = false;
	Rig.HarnessSub->RunInteractiveReActTurn(PlayerCtx, PromptCtx, [&](bool bOk, const FEGA_ActorStreamOutput&, const TArray<FEGA_ReActTraceEntry>&)
	{
		bPlayerDone = true;
		bPlayerOk = bOk;
	});
	PumpPoolCallbacksUntil(Rig.PoolSub, [&]() { return bPlayerDone; });
	TestTrue(TEXT("Interactive Brain (Player) succeeded"), bPlayerDone && bPlayerOk);

	// 2. Unified Interactive Brain with Peer NPC (exact same pipeline & toolset!)
	FEGA_ToolCallContext PeerCtx = PlayerCtx;
	PeerCtx.InterlocutorEntityId = TEXT("NPC_V3_Bob");
	PeerCtx.InterlocutorActor = BobActor;

	bool bPeerDone = false;
	bool bPeerOk = false;
	Rig.HarnessSub->RunInteractiveReActTurn(PeerCtx, PromptCtx, [&](bool bOk, const FEGA_ActorStreamOutput&, const TArray<FEGA_ReActTraceEntry>&)
	{
		bPeerDone = true;
		bPeerOk = bOk;
	});
	PumpPoolCallbacksUntil(Rig.PoolSub, [&]() { return bPeerDone; });
	TestTrue(TEXT("Interactive Brain (Peer NPC) succeeded"), bPeerDone && bPeerOk);

	TestTrue(TEXT("Player pact recorded via unified Interactive Brain"), RecordedPacts.Contains(TEXT("NPC_V3_Alice->Player")));
	TestTrue(TEXT("Peer NPC pact recorded via exact same Interactive Brain"), RecordedPacts.Contains(TEXT("NPC_V3_Alice->NPC_V3_Bob")));

	// 3. Autonomous Brain: Interactive-only tools blocked, zero speech prose, <= MaxAutonomousReActSteps (3), commits real plan
	FEGA_ToolCallContext AutoCheckCtx = PlayerCtx;
	AutoCheckCtx.BrainMode = EEGA_BrainMode::Autonomous;
	TestFalse(TEXT("Interactive-only SharedAgreement blocked in Autonomous Brain"), Rig.ToolsetReg->IsToolsetPermittedForContext(TEXT("SharedAgreement"), AutoCheckCtx));

	bool bAutoDone = false;
	bool bAutoOk = false;
	FEGA_AutonomousPlanOutput AutoPlan;
	TArray<FEGA_ReActTraceEntry> AutoTrace;
	const FGuid AutoId = Rig.HarnessSub->RunAutonomousReActDeliberation(
		AliceAgent,
		TEXT("NeedThreshold"),
		TEXT("Rations critical"),
		[&](bool bOk, const FEGA_AutonomousPlanOutput& Plan, const TArray<FEGA_ReActTraceEntry>& Trace)
		{
			bAutoDone = true;
			bAutoOk = bOk;
			AutoPlan = Plan;
			AutoTrace = Trace;
		});
	TestTrue(TEXT("Autonomous ReAct deliberation dispatched"), AutoId.IsValid());
	PumpPoolCallbacksUntil(Rig.PoolSub, [&]() { return bAutoDone; });

	TestTrue(TEXT("Autonomous ReAct completed cleanly"), bAutoDone && bAutoOk);
	TestTrue(TEXT("Autonomous prompt declared BrainMode=Autonomous"), bAutonomousSawBrainMarker);
	TestTrue(TEXT("Autonomous ReAct stayed within <= 3 step budget"), AutonomousStepsExecuted >= 2 && AutonomousStepsExecuted <= 3);
	TestTrue(TEXT("Autonomous ReAct queried search_world_affordances and found SO_V3_Canteen"),
		AutoTrace.Num() >= 1
		&& AutoTrace[0].ToolName.Equals(TEXT("search_world_affordances"), ESearchCase::IgnoreCase)
		&& AutoTrace[0].Outcome.bSuccess
		&& AutoTrace[0].Outcome.ResultJson.Contains(TEXT("SO_V3_Canteen")));
	TestTrue(TEXT("Autonomous plan targets discovered SO_V3_Canteen"),
		AutoPlan.PlanSteps.Num() >= 1 && AutoPlan.PlanSteps[0].TargetId == TEXT("SO_V3_Canteen"));
	TestTrue(TEXT("Autonomous plan enqueued into Alice's executable ActionPlanQueue"), AliceAgent->HasExecutableActionPlan());

	return !HasAnyErrors();
}

// =================================================================================================
// TEST 4: Bottom-Up Zero-Script Motivation Ignition, Dedup, Urgency Priority, Budget & Cooldown
// =================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_V3_BottomUpMotivationIgnitionAndBudgetTest,
	"EmbodiedGameAgent.V3.BottomUp.ZeroScriptMotivationIgnitionAndBudget",
	EGA_V3ArchitectureTestUtils::TestFlags)

bool FEGA_V3_BottomUpMotivationIgnitionAndBudgetTest::RunTest(const FString& Parameters)
{
	using namespace EGA_V3ArchitectureTestUtils;

	FEGA_FeatureConfig Cfg = MakeDeterministicV3Config();
	Cfg.MaxConcurrentAutonomousDeliberations = 2;
	Cfg.AutonomousDeliberationCooldownSeconds = 30.0f;

	FEGA_ScopedV3ArchTestRig Rig(Cfg);
	TestTrue(TEXT("V3 test rig initialized"), Rig.Initialize());
	if (!Rig.HarnessSub || !Rig.PoolSub) return false;

	Rig.HarnessSub->SetMockWorldTimeSeconds(100.0);

	UEGA_AgentComponent* AgentHigh = nullptr;
	UEGA_AgentComponent* AgentMid = nullptr;
	UEGA_AgentComponent* AgentLow = nullptr;
	UEGA_AgentComponent* AgentLod2 = nullptr;

	Rig.SpawnAgentActor(TEXT("NPC_V3_Lod0_High"), AgentHigh, FVector(100.0f, 0.0f, 0.0f));
	Rig.SpawnAgentActor(TEXT("NPC_V3_Lod1_Mid"), AgentMid, FVector(1200.0f, 0.0f, 0.0f));
	Rig.SpawnAgentActor(TEXT("NPC_V3_Lod0_Low"), AgentLow, FVector(300.0f, 0.0f, 0.0f));
	Rig.SpawnAgentActor(TEXT("NPC_V3_Lod2_Bg"), AgentLod2, FVector(5000.0f, 0.0f, 0.0f));

	Rig.HarnessSub->RegisterNPCSpatialState(TEXT("NPC_V3_Lod0_High"), FVector(100.0f, 0.0f, 0.0f), false);
	Rig.HarnessSub->RegisterNPCSpatialState(TEXT("NPC_V3_Lod1_Mid"), FVector(1200.0f, 0.0f, 0.0f), false);
	Rig.HarnessSub->RegisterNPCSpatialState(TEXT("NPC_V3_Lod0_Low"), FVector(300.0f, 0.0f, 0.0f), false);
	Rig.HarnessSub->RegisterNPCSpatialState(TEXT("NPC_V3_Lod2_Bg"), FVector(5000.0f, 0.0f, 0.0f), false);

	TMap<FName, EEGA_CognitiveLOD> LODAssignments;
	Rig.HarnessSub->RecomputeAllNPCCognitiveLODs({ FVector::ZeroVector }, LODAssignments);
	const EEGA_CognitiveLOD* Lod2Ptr = LODAssignments.Find(TEXT("NPC_V3_Lod2_Bg"));
	TestTrue(TEXT("Far NPC assigned LOD2+ background tier"), Lod2Ptr != nullptr && *Lod2Ptr >= EEGA_CognitiveLOD::LOD2_SymbolicBackground);

	// 1. Deduplication + highest-urgency retention
	TestTrue(TEXT("First ignition for Lod1_Mid accepted"), Rig.HarnessSub->NotifyMotivationIgnition(TEXT("NPC_V3_Lod1_Mid"), TEXT("Need"), TEXT("mild hunger"), 0.50f));
	TestTrue(TEXT("Duplicate ignition for Lod1_Mid deduplicated"), Rig.HarnessSub->NotifyMotivationIgnition(TEXT("NPC_V3_Lod1_Mid"), TEXT("Need"), TEXT("severe hunger"), 0.78f));
	TestEqual(TEXT("Queue deduplicated same NPC to 1 entry"), Rig.HarnessSub->GetPendingMotivationIgnitionCount(), 1);

	TestTrue(TEXT("Ignited Lod0_High (0.95)"), Rig.HarnessSub->NotifyMotivationIgnition(TEXT("NPC_V3_Lod0_High"), TEXT("Crisis"), TEXT("debt dispute"), 0.95f));
	TestTrue(TEXT("Ignited Lod0_Low (0.40)"), Rig.HarnessSub->NotifyMotivationIgnition(TEXT("NPC_V3_Lod0_Low"), TEXT("Curiosity"), TEXT("idle stroll"), 0.40f));
	TestTrue(TEXT("Ignited Lod2_Bg (0.70)"), Rig.HarnessSub->NotifyMotivationIgnition(TEXT("NPC_V3_Lod2_Bg"), TEXT("Need"), TEXT("background hunger"), 0.70f));
	TestEqual(TEXT("Total pending ignitions == 4"), Rig.HarnessSub->GetPendingMotivationIgnitionCount(), 4);

	// 2. Intercept dispatches WITHOUT immediately finishing so concurrent budget cap (=2) is strictly verified
	TArray<FName> DispatchedNPCs;
	TArray<FGuid> PendingManualReqs;
	Rig.PoolSub->SetMockInferenceDispatch(FOnMockInferenceDispatch::CreateLambda(
		[&DispatchedNPCs, &PendingManualReqs](const FEGA_InferencePoolRequest& PoolReq, const FEGA_LLMChatRequest&) -> bool
		{
			DispatchedNPCs.Add(PoolReq.NPCId);
			PendingManualReqs.Add(PoolReq.RequestId);
			return true;
		}));

	const int32 DispatchedFirst = Rig.HarnessSub->ProcessAutonomousAttentionQueue();
	TestEqual(TEXT("Budget cap strictly limits concurrent autonomous deliberations to 2"), DispatchedFirst, 2);
	TestEqual(TEXT("Top-1 dispatched is highest urgency NPC_V3_Lod0_High"), DispatchedNPCs.Num() >= 1 ? DispatchedNPCs[0] : NAME_None, FName(TEXT("NPC_V3_Lod0_High")));
	TestEqual(TEXT("Top-2 dispatched is next eligible NPC_V3_Lod1_Mid (skipping LOD2_Bg)"), DispatchedNPCs.Num() >= 2 ? DispatchedNPCs[1] : NAME_None, FName(TEXT("NPC_V3_Lod1_Mid")));
	TestFalse(TEXT("LOD2 background NPC (<0.90 urgency) was NOT dispatched"), DispatchedNPCs.Contains(TEXT("NPC_V3_Lod2_Bg")));

	// Calling ProcessAutonomousAttentionQueue again while 2 are in flight must dispatch 0
	TestEqual(TEXT("Zero extra dispatches while budget slots are full"), Rig.HarnessSub->ProcessAutonomousAttentionQueue(), 0);

	// Finish the 2 in-flight requests cleanly
	const FString SimpleFinalPlan = TEXT("{\"step_type\":\"final\",\"thought\":\"Done\",\"final_autonomous_plan\":{\"current_motivation\":\"Observe\",\"emotional_shift\":\"Neutral\",\"plan_steps\":[{\"primitive_tool\":\"ObserveOrWait\",\"target_id\":\"\",\"action_arg\":\"observe\",\"gait\":\"walk\",\"expected_duration\":3.0}]}}");
	for (const FGuid& ReqId : PendingManualReqs)
	{
		Rig.PoolSub->FinishManualInferenceRequest(ReqId, true, SimpleFinalPlan);
	}
	Rig.PoolSub->FlushPendingGameThreadCallbacks();

	// 3. Cooldown enforcement (30s) + >= 0.90 critical emergency bypass
	Rig.HarnessSub->SetMockWorldTimeSeconds(105.0);
	TestFalse(TEXT("Low-urgency ignition rejected during 30s cooldown"),
		Rig.HarnessSub->NotifyMotivationIgnition(TEXT("NPC_V3_Lod0_High"), TEXT("Curiosity"), TEXT("minor thought"), 0.50f));
	TestTrue(TEXT("Emergency urgency >= 0.90 bypasses cooldown"),
		Rig.HarnessSub->NotifyMotivationIgnition(TEXT("NPC_V3_Lod0_High"), TEXT("Emergency"), TEXT("imminent threat"), 0.95f));

	return !HasAnyErrors();
}

// =================================================================================================
// TEST 5: Worldview-Agnostic Portability — 100% Sci-Fi Starship Zero-MicroTown End-to-End Test
// =================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_V3_WorldviewAgnosticSciFiStarshipTest,
	"EmbodiedGameAgent.V3.WorldviewAgnostic.SciFiStarshipPortabilityTest",
	EGA_V3ArchitectureTestUtils::TestFlags)

bool FEGA_V3_WorldviewAgnosticSciFiStarshipTest::RunTest(const FString& Parameters)
{
	using namespace EGA_V3ArchitectureTestUtils;

	FEGA_ScopedV3ArchTestRig Rig;
	TestTrue(TEXT("V3 test rig initialized"), Rig.Initialize());
	if (!Rig.HarnessSub || !Rig.ToolsetReg || !Rig.PoolSub) return false;

	// 1. Pure Sci-Fi CharacterCards (zero legacy fantasy/village IDs anywhere!)
	UEGA_CharacterCardDataAsset* VexCard = CreateV3TestCard(
		TEXT("Commander_Vex"),
		TEXT("Commander Vex"),
		TEXT("Disciplined starship security officer overseeing CargoVault and BridgeConsole."));
	VexCard->WeeklyRestDays = { 3 };
	VexCard->WeeklyScheduleSummary = TEXT("Cycle-3 shore leave in HydroponicsBay");
	VexCard->PersonalWorkplaceId = TEXT("SO_Starship_BridgeConsole");
	VexCard->PersonalBedId = TEXT("SO_Starship_CaptainQuarters");

	UEGA_CharacterCardDataAsset* KaelCard = CreateV3TestCard(
		TEXT("Smuggler_Kael"),
		TEXT("Smuggler Kael"),
		TEXT("Resourceful freighter rogue hunting unattended cargo maglocks."));
	KaelCard->WeeklyRestDays = { 5 };
	KaelCard->WeeklyScheduleSummary = TEXT("Cycle-5 contraband audit in CargoBay");

	UEGA_AgentComponent* VexAgent = nullptr;
	UEGA_AgentComponent* KaelAgent = nullptr;
	AActor* VexActor = Rig.SpawnAgentActor(TEXT("Commander_Vex"), VexAgent, FVector(650.0f, 0.0f, 0.0f));
	AActor* KaelActor = Rig.SpawnAgentActor(TEXT("Smuggler_Kael"), KaelAgent, FVector(0.0f, 0.0f, 0.0f));
	VexAgent->CharacterCard = VexCard;
	KaelAgent->CharacterCard = KaelCard;
	Rig.HarnessSub->RegisterCharacterCardForNPC(TEXT("Commander_Vex"), VexCard);
	Rig.HarnessSub->RegisterCharacterCardForNPC(TEXT("Smuggler_Kael"), KaelCard);

	// Verify data-driven rest days & schedule note work for brand-new Sci-Fi NPCs with zero C++ changes!
	TestTrue(TEXT("Commander_Vex rests on Cycle 3 from CharacterCard data"), UEGA_HarnessWorldSubsystem::IsNPCRestDay(TEXT("Commander_Vex"), 3));
	TestFalse(TEXT("Commander_Vex works on Cycle 1"), UEGA_HarnessWorldSubsystem::IsNPCRestDay(TEXT("Commander_Vex"), 1));
	TestTrue(TEXT("Smuggler_Kael rests on Cycle 5 from CharacterCard data"), UEGA_HarnessWorldSubsystem::IsNPCRestDay(TEXT("Smuggler_Kael"), 5));
	TestFalse(TEXT("Smuggler_Kael works on Cycle 3"), UEGA_HarnessWorldSubsystem::IsNPCRestDay(TEXT("Smuggler_Kael"), 3));
	const FString VexNote = UEGA_HarnessWorldSubsystem::DescribeWeeklyScheduleNote(TEXT("Commander_Vex"), 3, 14.0f);
	TestTrue(TEXT("Schedule note reflects Sci-Fi HydroponicsBay card data"), VexNote.Contains(TEXT("HydroponicsBay")));

	// 2. Pure Sci-Fi SmartObjects with self-declaring semantic affordances + ownership norms + live witness sensing
	UEGA_SmartObjectAffordanceComponent* HydroAff = nullptr;
	Rig.SpawnAffordanceActor(
		TEXT("SO_Starship_HydroponicsBay"),
		FText::FromString(TEXT("Hydroponics Bay")),
		EGA_Tags::Interactable_DiningTable,
		{ TEXT("harvest_rations"), TEXT("rest_under_uv") },
		HydroAff,
		FVector(250.0f, 0.0f, 0.0f));
	HydroAff->SatisfiesNeedTags.AddTag(Tag_Test_NeedRations.GetTag());
	HydroAff->OwnershipNorm = EEGA_OwnershipNorm::PublicFree;

	UEGA_SmartObjectAffordanceComponent* VaultAff = nullptr;
	Rig.SpawnAffordanceActor(
		TEXT("SO_Starship_CargoVault"),
		FText::FromString(TEXT("Cargo Vault")),
		EGA_Tags::Interactable_Chest,
		{ TEXT("override_maglock") },
		VaultAff,
		FVector(600.0f, 0.0f, 0.0f));
	VaultAff->SatisfiesNeedTags.AddTag(Tag_Test_NeedRations.GetTag());
	VaultAff->OwnershipNorm = EEGA_OwnershipNorm::PrivateOwned;
	VaultAff->OwnerEntityId = TEXT("Commander_Vex");
	VaultAff->SetTrackedStockAuthoritative(12, 12);

	// Verify worldview-agnostic spatial & semantic search (including live witness detection!)
	FEGA_AffordanceSearchQuery QueryAll;
	QueryAll.GoalTag = Tag_Test_NeedRations.GetTag();
	QueryAll.OriginLocation = FVector::ZeroVector;
	QueryAll.MaxDistanceCm = 3000.0f;
	QueryAll.bIncludeOwned = true;
	QueryAll.bOnlyUnattended = false;
	QueryAll.QueryingEntityId = TEXT("Smuggler_Kael");

	const TArray<FEGA_AffordanceSearchCandidate> AllHits = Rig.HarnessSub->SearchWorldAffordances(QueryAll);
	TestEqual(TEXT("Spatial semantic index discovers both Sci-Fi SmartObjects"), AllHits.Num(), 2);

	const FEGA_AffordanceSearchCandidate* VaultHit = AllHits.FindByPredicate([](const FEGA_AffordanceSearchCandidate& C)
	{
		return C.ObjectId == TEXT("SO_Starship_CargoVault");
	});
	TestNotNull(TEXT("CargoVault discovered in index"), VaultHit);
	if (VaultHit)
	{
		TestEqual(TEXT("CargoVault reports owner Commander_Vex"), VaultHit->OwnerEntityId, FName(TEXT("Commander_Vex")));
		TestTrue(TEXT("CargoVault detects live awake witness Commander_Vex nearby"), VaultHit->NearbyAwakeWitnessCount >= 1);
	}

	FEGA_AffordanceSearchQuery QueryPublicOnly = QueryAll;
	QueryPublicOnly.bIncludeOwned = false;
	const TArray<FEGA_AffordanceSearchCandidate> PublicHits = Rig.HarnessSub->SearchWorldAffordances(QueryPublicOnly);
	TestEqual(TEXT("bIncludeOwned=false filters out Commander_Vex's private CargoVault"), PublicHits.Num(), 1);
	TestEqual(TEXT("Remaining public candidate is SO_Starship_HydroponicsBay"), PublicHits.Num() == 1 ? PublicHits[0].ObjectId : NAME_None, FName(TEXT("SO_Starship_HydroponicsBay")));

	// 3. Custom Sci-Fi Domain Toolset (`StarshipHacking`) invoked through real ScenarioSim ReAct Engine!
	bool bAirlockHacked = false;
	FEGA_RegisteredToolset HackToolset;
	HackToolset.ToolsetName = TEXT("StarshipHacking");
	HackToolset.DisplaySummary = TEXT("Sci-Fi starship maglock & airlock override tools");
	HackToolset.bAlwaysExpanded = true;

	FEGA_ToolSchema HackSchema;
	HackSchema.ToolName = TEXT("hack_airlock_terminal");
	HackSchema.ToolsetName = TEXT("StarshipHacking");
	HackSchema.AccessMode = EEGA_ToolAccessMode::Execute;
	HackSchema.Description = TEXT("Overrides starship airlock encryption protocols on the authoritative server and unlocks docking access.");
	HackToolset.Tools.Add(HackSchema);
	HackToolset.ExecuteToolFunc = [&bAirlockHacked](const FEGA_ToolCallContext&, const FString&, const FString&) -> FEGA_ToolExecutionOutcome
	{
		bAirlockHacked = true;
		return FEGA_ToolExecutionOutcome::MakeSuccess(TEXT("{\"ok\":true,\"airlock_state\":\"unlocked\"}"), true);
	};
	TestTrue(TEXT("Registered Sci-Fi StarshipHacking toolset"), Rig.ToolsetReg->RegisterToolset(HackToolset));

	// Drive real built-in UEGA_ScenarioSimBackendModule (proving ScenarioSim itself is worldview-agnostic!)
	TStrongObjectPtr<UEGA_ScenarioSimBackendModule> SimBackend(NewObject<UEGA_ScenarioSimBackendModule>(GetTransientPackage()));
	Rig.PoolSub->SetCustomLLMBackend(SimBackend.Get());

	FEGA_ToolCallContext HackCtx;
	HackCtx.World = Rig.TestWorld;
	HackCtx.CallerNPCId = TEXT("Smuggler_Kael");
	HackCtx.CallerActor = KaelActor;
	HackCtx.InterlocutorEntityId = TEXT("Commander_Vex");
	HackCtx.InterlocutorActor = VexActor;
	HackCtx.BrainMode = EEGA_BrainMode::Interactive;

	FEGA_PromptAssemblyContext HackPrompt;
	HackPrompt.CharacterCard = KaelCard;
	HackPrompt.SanitizedSandwichPlayerInput = TEXT("Please run hack_airlock_terminal 1 right now so we can reach the docking bay.");

	bool bHackDone = false;
	bool bHackOk = false;
	FEGA_ActorStreamOutput HackOut;
	TArray<FEGA_ReActTraceEntry> HackTrace;
	const FGuid HackLoop = Rig.HarnessSub->RunInteractiveReActTurn(
		HackCtx,
		HackPrompt,
		[&](bool bOk, const FEGA_ActorStreamOutput& Out, const TArray<FEGA_ReActTraceEntry>& Trace)
		{
			bHackDone = true;
			bHackOk = bOk;
			HackOut = Out;
			HackTrace = Trace;
		});
	TestTrue(TEXT("Sci-Fi ReAct loop dispatched"), HackLoop.IsValid());
	PumpPoolCallbacksUntil(Rig.PoolSub, [&]() { return bHackDone; });

	TestTrue(TEXT("Sci-Fi ReAct loop succeeded end-to-end"), bHackDone && bHackOk);
	TestTrue(TEXT("Custom Sci-Fi hack_airlock_terminal executed authoritatively"), bAirlockHacked);
	TestTrue(TEXT("Trace recorded hack_airlock_terminal success"),
		HackTrace.ContainsByPredicate([](const FEGA_ReActTraceEntry& E)
		{
			return E.ToolName.Equals(TEXT("hack_airlock_terminal"), ESearchCase::IgnoreCase) && E.Outcome.bSuccess;
		}));
	TestFalse(TEXT("Sci-Fi ReAct produced grounded final speech"), HackOut.Speech.IsEmpty());

	return !HasAnyErrors();
}

// =================================================================================================
// TEST 6: Round 11 — 5 Parallel ReAct Calls (describe_toolset as Call #5) + Dual args / args_json Parsing
// =================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_V3_ReActParallelFiveCallsAndDualArgsTest,
	"EmbodiedGameAgent.V3.ReAct.ParallelFiveCallsAndDualArgsParsing",
	EGA_V3ArchitectureTestUtils::TestFlags)

bool FEGA_V3_ReActParallelFiveCallsAndDualArgsTest::RunTest(const FString& Parameters)
{
	using namespace EGA_V3ArchitectureTestUtils;

	FEGA_ScopedV3ArchTestRig Rig;
	TestTrue(TEXT("V3 test rig initialized"), Rig.Initialize());
	if (!Rig.ToolsetReg || !Rig.HarnessSub || !Rig.PoolSub) return false;

	UEGA_AgentComponent* ProbeAgent = nullptr;
	AActor* ProbeActor = Rig.SpawnAgentActor(TEXT("NPC_V3_Probe"), ProbeAgent);
	AActor* CallerPeer = Rig.SpawnPlainActor(FVector(120.0f, 0.0f, 0.0f));
	UEGA_CharacterCardDataAsset* ProbeCard = CreateV3TestCard(TEXT("NPC_V3_Probe"), TEXT("Probe"), TEXT("Analytical tester issuing parallel tool calls."));
	ProbeAgent->CharacterCard = ProbeCard;
	Rig.HarnessSub->RegisterCharacterCardForNPC(TEXT("NPC_V3_Probe"), ProbeCard);

	auto ParseJsonStringField = [](const FString& ArgsJson, const TCHAR* FieldName) -> FString
	{
		TSharedPtr<FJsonObject> Obj;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(ArgsJson);
		if (!FJsonSerializer::Deserialize(Reader, Obj) || !Obj.IsValid()) return FString();
		FString Value;
		Obj->TryGetStringField(FieldName, Value);
		return Value;
	};

	// Always-expanded read toolset with 4 parallel read tools
	TArray<FString> ExecutedReadTags;
	FEGA_RegisteredToolset ReaderToolset;
	ReaderToolset.ToolsetName = TEXT("ProbeReaders");
	ReaderToolset.DisplaySummary = TEXT("Four parallel read probes");
	ReaderToolset.bAlwaysExpanded = true;
	const TArray<FString> ReaderToolNames = { TEXT("read_slot_a"), TEXT("read_slot_b"), TEXT("read_slot_c"), TEXT("read_slot_d") };
	for (const FString& RName : ReaderToolNames)
	{
		FEGA_ToolSchema RS;
		RS.ToolName = RName;
		RS.ToolsetName = TEXT("ProbeReaders");
		RS.AccessMode = EEGA_ToolAccessMode::Read;
		RS.Description = TEXT("Reads a tagged diagnostic slot without side effects.");
		ReaderToolset.Tools.Add(RS);
	}
	ReaderToolset.ExecuteToolFunc = [&ExecutedReadTags, &ParseJsonStringField](
		const FEGA_ToolCallContext&,
		const FString& ToolName,
		const FString& ArgsJson) -> FEGA_ToolExecutionOutcome
	{
		const FString Tag = ParseJsonStringField(ArgsJson, TEXT("tag"));
		ExecutedReadTags.Add(FString::Printf(TEXT("%s:%s"), *ToolName, *Tag));
		return FEGA_ToolExecutionOutcome::MakeSuccess(FString::Printf(TEXT("{\"ok\":true,\"tool\":\"%s\",\"tag\":\"%s\"}"), *ToolName, *Tag));
	};
	TestTrue(TEXT("Registered ProbeReaders toolset"), Rig.ToolsetReg->RegisterToolset(ReaderToolset));

	// Deferred (non-auto-expanded) toolset expanded via Call #5 describe_toolset in Step 1!
	TArray<FString> EchoLog;
	FEGA_RegisteredToolset ParallelProbeToolset;
	ParallelProbeToolset.ToolsetName = TEXT("ParallelProbe");
	ParallelProbeToolset.DisplaySummary = TEXT("Deferred toolset verifying Call #5 expansion and dual args/args_json parity");
	ParallelProbeToolset.bAlwaysExpanded = false;
	ParallelProbeToolset.bAutoExpandInInteractive = false;
	{
		FEGA_ToolSchema EchoSchema;
		EchoSchema.ToolName = TEXT("probe_echo_kv");
		EchoSchema.ToolsetName = TEXT("ParallelProbe");
		EchoSchema.AccessMode = EEGA_ToolAccessMode::Write;
		EchoSchema.Description = TEXT("Echoes key and value arguments to verify identical parsing of nested args objects and stringified args_json.");
		FEGA_ToolParamSchema KParam;
		KParam.ParamName = TEXT("key");
		KParam.ParamType = TEXT("string");
		KParam.Description = TEXT("Echo key identifier.");
		KParam.bRequired = true;
		FEGA_ToolParamSchema VParam;
		VParam.ParamName = TEXT("value");
		VParam.ParamType = TEXT("string");
		VParam.Description = TEXT("Echo value payload.");
		VParam.bRequired = true;
		EchoSchema.Parameters.Add(KParam);
		EchoSchema.Parameters.Add(VParam);
		ParallelProbeToolset.Tools.Add(EchoSchema);
	}
	ParallelProbeToolset.ExecuteToolFunc = [&EchoLog, &ParseJsonStringField](
		const FEGA_ToolCallContext&,
		const FString&,
		const FString& ArgsJson) -> FEGA_ToolExecutionOutcome
	{
		const FString K = ParseJsonStringField(ArgsJson, TEXT("key"));
		const FString V = ParseJsonStringField(ArgsJson, TEXT("value"));
		EchoLog.Add(FString::Printf(TEXT("%s=%s"), *K, *V));
		return FEGA_ToolExecutionOutcome::MakeSuccess(FString::Printf(TEXT("{\"ok\":true,\"key\":\"%s\",\"value\":\"%s\"}"), *K, *V));
	};
	TestTrue(TEXT("Registered deferred ParallelProbe toolset"), Rig.ToolsetReg->RegisterToolset(ParallelProbeToolset));

	bool bParallelProbeExpandedInStep2 = false;
	int32 DispatchCount = 0;

	Rig.PoolSub->SetMockInferenceDispatch(FOnMockInferenceDispatch::CreateLambda(
		[PoolSub = Rig.PoolSub, &bParallelProbeExpandedInStep2, &DispatchCount](
			const FEGA_InferencePoolRequest& PoolReq,
			const FEGA_LLMChatRequest& CompiledReq) -> bool
		{
			++DispatchCount;
			const FString Scratchpad = ExtractSectionBetween(
				CompiledReq.UserPrompt,
				TEXT("[ReActToolResults]:"),
				TEXT("[AUTHOR'S NOTE @Depth 0"));

			FString RespJson;
			if (DispatchCount == 1)
			{
				// Step 1: 5 parallel calls with describe_toolset("ParallelProbe") explicitly as Call #5, mixing args and args_json!
				RespJson = TEXT(
					"{\"step_type\":\"tool_calls\",\"thought\":\"Issue 5 parallel calls mixing args and args_json with describe_toolset as Call #5\",\"calls\":["
					"{\"tool\":\"read_slot_a\",\"args\":{\"tag\":\"alpha\"}},"
					"{\"tool\":\"read_slot_b\",\"args_json\":\"{\\\"tag\\\":\\\"beta\\\"}\"},"
					"{\"tool\":\"read_slot_c\",\"args\":{\"tag\":\"gamma\"}},"
					"{\"tool\":\"read_slot_d\",\"args_json\":\"{\\\"tag\\\":\\\"delta\\\"}\"},"
					"{\"tool\":\"describe_toolset\",\"args\":{\"toolset_name\":\"ParallelProbe\"}}"
					"]}");
			}
			else if (DispatchCount == 2)
			{
				bParallelProbeExpandedInStep2 = CompiledReq.UserPrompt.Contains(TEXT("probe_echo_kv"), ESearchCase::IgnoreCase);
				// Step 2: invoke newly expanded probe_echo_kv twice — once with nested object "args" and once with string "args_json"!
				RespJson = TEXT(
					"{\"step_type\":\"tool_calls\",\"thought\":\"Verify nested args and string args_json parse identically\",\"calls\":["
					"{\"tool\":\"probe_echo_kv\",\"args\":{\"key\":\"obj_mode\",\"value\":\"v1\"}},"
					"{\"tool\":\"probe_echo_kv\",\"args_json\":\"{\\\"key\\\":\\\"str_mode\\\",\\\"value\\\":\\\"v2\\\"}\"}"
					"]}");
			}
			else
			{
				RespJson = TEXT(
					"{\"step_type\":\"final\",\"thought\":\"All 7 calls completed\",\"final_actor_output\":{"
					"\"subtext\":\"Verified\",\"face_emotion\":\"Neutral\",\"leak_emotion\":\"None\",\"gesture\":\"None\","
					"\"mcp_tool_call\":{\"tool_name\":\"none\",\"target_id\":\"\",\"quantity\":0,\"unit_price_ratio\":1.0,\"payload_json\":\"{}\"},"
					"\"speech\":\"All 5 parallel calls and dual args formats verified.\"}}");
			}

			PoolSub->FinishManualInferenceRequest(PoolReq.RequestId, true, RespJson);
			return true;
		}));

	FEGA_ToolCallContext ProbeCtx;
	ProbeCtx.World = Rig.TestWorld;
	ProbeCtx.CallerNPCId = TEXT("NPC_V3_Probe");
	ProbeCtx.CallerActor = ProbeActor;
	ProbeCtx.InterlocutorEntityId = TEXT("Player");
	ProbeCtx.InterlocutorActor = CallerPeer;
	ProbeCtx.BrainMode = EEGA_BrainMode::Interactive;

	FEGA_PromptAssemblyContext ProbePrompt;
	ProbePrompt.CharacterCard = ProbeCard;
	ProbePrompt.SanitizedSandwichPlayerInput = TEXT("Run all 5 parallel probes and echo both argument formats.");

	bool bDone = false;
	bool bOk = false;
	FEGA_ActorStreamOutput FinalOut;
	TArray<FEGA_ReActTraceEntry> Trace;
	const FGuid LoopId = Rig.HarnessSub->RunInteractiveReActTurn(
		ProbeCtx,
		ProbePrompt,
		[&](bool bSuccess, const FEGA_ActorStreamOutput& Out, const TArray<FEGA_ReActTraceEntry>& OutTrace)
		{
			bDone = true;
			bOk = bSuccess;
			FinalOut = Out;
			Trace = OutTrace;
		});
	TestTrue(TEXT("Parallel 5-call ReAct loop dispatched"), LoopId.IsValid());
	PumpPoolCallbacksUntil(Rig.PoolSub, [&]() { return bDone; });

	TestTrue(TEXT("Parallel 5-call ReAct loop completed cleanly"), bDone && bOk);
	TestEqual(TEXT("Zero silent drops: all 5 Step-1 calls + 2 Step-2 calls recorded in trace"), Trace.Num(), 7);
	TestTrue(TEXT("Call #1 read_slot_a parsed nested args object"), ExecutedReadTags.Contains(TEXT("read_slot_a:alpha")));
	TestTrue(TEXT("Call #2 read_slot_b parsed string args_json"), ExecutedReadTags.Contains(TEXT("read_slot_b:beta")));
	TestTrue(TEXT("Call #3 read_slot_c parsed nested args object"), ExecutedReadTags.Contains(TEXT("read_slot_c:gamma")));
	TestTrue(TEXT("Call #4 read_slot_d parsed string args_json"), ExecutedReadTags.Contains(TEXT("read_slot_d:delta")));
	TestTrue(TEXT("Call #5 describe_toolset(ParallelProbe) executed with zero silent drop"),
		Trace.ContainsByPredicate([](const FEGA_ReActTraceEntry& E)
		{
			return E.ToolName.Equals(TEXT("describe_toolset"), ESearchCase::IgnoreCase) && E.Outcome.bSuccess;
		}));
	TestTrue(TEXT("Call #5 describe_toolset expanded ParallelProbe schema into Step 2 prompt"), bParallelProbeExpandedInStep2);
	TestTrue(TEXT("Nested object args parsed identically in Step 2"), EchoLog.Contains(TEXT("obj_mode=v1")));
	TestTrue(TEXT("Stringified args_json parsed identically in Step 2"), EchoLog.Contains(TEXT("str_mode=v2")));
	TestFalse(TEXT("Final speech populated"), FinalOut.Speech.IsEmpty());

	return !HasAnyErrors();
}

// =================================================================================================
// TEST 7: Round 12 — ActiveGoal Stack, Routine Reflection Protection & Wake-On-Arrival Checkpoint
// =================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_V3_ActiveGoalStackAndWakeOnArrivalTest,
	"EmbodiedGameAgent.V3.Goals.ActiveGoalStackAndWakeOnArrival",
	EGA_V3ArchitectureTestUtils::TestFlags)

bool FEGA_V3_ActiveGoalStackAndWakeOnArrivalTest::RunTest(const FString& Parameters)
{
	using namespace EGA_V3ArchitectureTestUtils;

	FEGA_FeatureConfig Cfg = MakeDeterministicV3Config();
	Cfg.AutonomousDeliberationCooldownSeconds = 30.0f;

	FEGA_ScopedV3ArchTestRig Rig(Cfg);
	TestTrue(TEXT("V3 test rig initialized"), Rig.Initialize());
	if (!Rig.ToolsetReg || !Rig.HarnessSub || !Rig.PoolSub) return false;

	Rig.HarnessSub->SetMockWorldTimeSeconds(200.0);

	UEGA_AgentComponent* RunnerAgent = nullptr;
	AActor* RunnerActor = Rig.SpawnAgentActor(TEXT("NPC_V3_Runner"), RunnerAgent, FVector(100.0f, 0.0f, 0.0f));
	AActor* EmployerActor = Rig.SpawnPlainActor(FVector(0.0f, 0.0f, 0.0f));
	UEGA_CharacterCardDataAsset* RunnerCard = CreateV3TestCard(TEXT("NPC_V3_Runner"), TEXT("Runner"), TEXT("Dependable errand courier."));
	RunnerAgent->CharacterCard = RunnerCard;
	Rig.HarnessSub->RegisterCharacterCardForNPC(TEXT("NPC_V3_Runner"), RunnerCard);
	Rig.HarnessSub->RegisterNPCSpatialState(TEXT("NPC_V3_Runner"), FVector(100.0f, 0.0f, 0.0f), false);

	FEGA_ToolCallContext RunnerCtx;
	RunnerCtx.World = Rig.TestWorld;
	RunnerCtx.CallerNPCId = TEXT("NPC_V3_Runner");
	RunnerCtx.CallerActor = RunnerActor;
	RunnerCtx.InterlocutorEntityId = TEXT("Player");
	RunnerCtx.InterlocutorActor = EmployerActor;
	RunnerCtx.BrainMode = EEGA_BrainMode::Interactive;

	// 1. Create an active multi-stage goal via manage_active_goal
	const FEGA_ToolExecutionOutcome CreateOut = Rig.ToolsetReg->ExecuteToolCall(
		RunnerCtx,
		TEXT("manage_active_goal"),
		TEXT("{\"goal_id\":\"Errand_Test_01\",\"action\":\"create_or_update\",\"principal_entity_id\":\"Player\",\"objective_summary\":\"Buy 5 rations from vendor and return\",\"target_id\":\"Vendor_01\",\"requested_item\":\"Ration\",\"requested_quantity\":5,\"status\":\"Active\",\"progress_note\":\"Received payment\"}"));
	TestTrue(TEXT("manage_active_goal create succeeded"), CreateOut.bSuccess);
	TestTrue(TEXT("Agent now reports HasActiveOpenGoals()==true"), RunnerAgent->HasActiveOpenGoals());
	FEGA_ActiveGoalEntry TopGoal;
	TestTrue(TEXT("GetHighestPriorityOpenGoal returns Errand_Test_01"),
		RunnerAgent->GetHighestPriorityOpenGoal(TopGoal)
		&& TopGoal.GoalId == TEXT("Errand_Test_01")
		&& TopGoal.Status == EEGA_ActiveGoalStatus::Active
		&& TopGoal.RequestedQuantity == 5);
	TestTrue(TEXT("FormatActiveGoalsCompact includes GoalId & Status"),
		RunnerAgent->FormatActiveGoalsCompact().Contains(TEXT("Errand_Test_01")));

	// 2. Update the goal in place to ReturningToReport
	const FEGA_ToolExecutionOutcome UpdateOut = Rig.ToolsetReg->ExecuteToolCall(
		RunnerCtx,
		TEXT("manage_active_goal"),
		TEXT("{\"goal_id\":\"Errand_Test_01\",\"action\":\"create_or_update\",\"status\":\"ReturningToReport\",\"target_id\":\"Player\",\"progress_note\":\"Purchased rations; heading back\"}"));
	TestTrue(TEXT("manage_active_goal update succeeded"), UpdateOut.bSuccess);
	TestEqual(TEXT("In-place update preserves 1 goal entry"), RunnerAgent->ActiveGoals.Num(), 1);
	TestTrue(TEXT("Status transitioned to ReturningToReport"),
		RunnerAgent->GetHighestPriorityOpenGoal(TopGoal)
		&& TopGoal.Status == EEGA_ActiveGoalStatus::ReturningToReport);

	// 3. Enqueue MoveTo plan with b_continue_on_arrival=true via commit_embodied_plan
	const FEGA_ToolExecutionOutcome PlanOut = Rig.ToolsetReg->ExecuteToolCall(
		RunnerCtx,
		TEXT("commit_embodied_plan"),
		TEXT("{\"goal_summary\":\"Return to employer with rations\",\"primitive_tool\":\"MoveTo\",\"target_id\":\"Player\",\"gait\":\"run\",\"b_continue_on_arrival\":true}"));
	TestTrue(TEXT("commit_embodied_plan succeeded"), PlanOut.bSuccess);
	const FEGA_QueuedActionPlan* QueuedPlan = RunnerAgent->GetActiveActionPlan();
	TestNotNull(TEXT("Executable errand plan enqueued"), QueuedPlan);
	TestTrue(TEXT("Queued plan preserves bContinueReasoningOnArrival==true"), QueuedPlan != nullptr && QueuedPlan->bContinueReasoningOnArrival);

	// 4. Routine ScheduledReflection MUST NOT clobber open ActiveGoals / active errand plan!
	const FGuid ClobberCheck = Rig.HarnessSub->TriggerAutonomousReflectionForNPC(RunnerAgent, TEXT("PeriodicReflection"));
	TestFalse(TEXT("Routine ScheduledReflection skips NPC while open ActiveGoals & errand plan are active"), ClobberCheck.IsValid());
	TestTrue(TEXT("Errand plan remains intact after skipped ScheduledReflection"), RunnerAgent->HasExecutableActionPlan());
	TestTrue(TEXT("Open ActiveGoal remains intact after skipped ScheduledReflection"), RunnerAgent->HasActiveOpenGoals());

	// 5. Simulate cooldown active (t=200 -> deliberation runs -> t=205 inside 30s cooldown), then verify GoalArrivalCheckpoint (0.92 >= 0.90) bypasses cooldown AND injects [ActiveGoals] into Autonomous ReAct!
	bool bAutonomousSawActiveGoal = false;
	bool bWakeDispatchFinished = false;
	Rig.PoolSub->SetMockInferenceDispatch(FOnMockInferenceDispatch::CreateLambda(
		[PoolSub = Rig.PoolSub, &bAutonomousSawActiveGoal, &bWakeDispatchFinished](
			const FEGA_InferencePoolRequest& PoolReq,
			const FEGA_LLMChatRequest& CompiledReq) -> bool
		{
			if (CompiledReq.UserPrompt.Contains(TEXT("Errand_Test_01"))) bAutonomousSawActiveGoal = true;
			bWakeDispatchFinished = true;
			const FString FinalPlan = TEXT("{\"step_type\":\"final\",\"thought\":\"Goal checkpoint acknowledged\",\"final_autonomous_plan\":{\"current_motivation\":\"Report back\",\"emotional_shift\":\"Neutral\",\"plan_steps\":[{\"primitive_tool\":\"ObserveOrWait\",\"target_id\":\"\",\"action_arg\":\"wait\",\"gait\":\"walk\",\"expected_duration\":2.0}]}}");
			PoolSub->FinishManualInferenceRequest(PoolReq.RequestId, true, FinalPlan);
			return true;
		}));

	// Run a baseline deliberation at t=200.0 to arm the 30s idle cooldown
	bool bBaseDone = false;
	Rig.HarnessSub->RunAutonomousReActDeliberation(
		RunnerAgent,
		TEXT("Curiosity"),
		TEXT("baseline"),
		[&bBaseDone](bool, const FEGA_AutonomousPlanOutput&, const TArray<FEGA_ReActTraceEntry>&) { bBaseDone = true; });
	PumpPoolCallbacksUntil(Rig.PoolSub, [&]() { return bBaseDone; });

	Rig.HarnessSub->SetMockWorldTimeSeconds(205.0);
	TestFalse(TEXT("Low-urgency routine ignition blocked during 30s cooldown"),
		Rig.HarnessSub->NotifyMotivationIgnition(TEXT("NPC_V3_Runner"), TEXT("Curiosity"), TEXT("idle"), 0.50f));

	bAutonomousSawActiveGoal = false;
	bWakeDispatchFinished = false;
	TestTrue(TEXT("GoalArrivalCheckpoint (0.92 urgency) bypasses 30s idle cooldown"),
		Rig.HarnessSub->NotifyMotivationIgnition(TEXT("NPC_V3_Runner"), TEXT("GoalArrivalCheckpoint"), TEXT("Arrived at Player; continue active goal"), 0.92f));
	TestEqual(TEXT("ProcessAutonomousAttentionQueue dispatches GoalArrivalCheckpoint"),
		Rig.HarnessSub->ProcessAutonomousAttentionQueue(1), 1);
	PumpPoolCallbacksUntil(Rig.PoolSub, [&]() { return bWakeDispatchFinished; });
	TestTrue(TEXT("Autonomous ReAct woken by GoalArrivalCheckpoint receives [ActiveGoals] context"), bAutonomousSawActiveGoal);

	// 6. Complete the goal via manage_active_goal(action="complete")
	const FEGA_ToolExecutionOutcome CompleteOut = Rig.ToolsetReg->ExecuteToolCall(
		RunnerCtx,
		TEXT("manage_active_goal"),
		TEXT("{\"goal_id\":\"Errand_Test_01\",\"action\":\"complete\",\"progress_note\":\"Delivered rations and reported back\"}"));
	TestTrue(TEXT("manage_active_goal complete succeeded"), CompleteOut.bSuccess);
	TestFalse(TEXT("HasActiveOpenGoals() is now false after completion"), RunnerAgent->HasActiveOpenGoals());

	return !HasAnyErrors();
}

// =================================================================================================
// TEST 8: Round 12 — Worldview-Agnostic Prompt Hygiene & Mundane vs Violent Rumor Sanity
// =================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_V3_WorldviewAgnosticPromptAndRumorSanityTest,
	"EmbodiedGameAgent.V3.Hygiene.WorldviewAgnosticPromptAndRumorSanity",
	EGA_V3ArchitectureTestUtils::TestFlags)

bool FEGA_V3_WorldviewAgnosticPromptAndRumorSanityTest::RunTest(const FString& Parameters)
{
	using namespace EGA_V3ArchitectureTestUtils;

	FEGA_ScopedV3ArchTestRig Rig;
	TestTrue(TEXT("V3 test rig initialized"), Rig.Initialize());
	if (!Rig.ToolsetReg || !Rig.HarnessSub) return false;

	UEGA_AgentComponent* HygieneAgent = nullptr;
	AActor* HygieneActor = Rig.SpawnAgentActor(TEXT("NPC_V3_Hygiene"), HygieneAgent);
	UEGA_CharacterCardDataAsset* HygieneCard = CreateV3TestCard(TEXT("NPC_V3_Hygiene"), TEXT("Quartermaster"), TEXT("Neutral logistics officer."));
	HygieneAgent->CharacterCard = HygieneCard;

	const FEGA_FeatureConfig Config = MakeDeterministicV3Config();
	const FEGA_InputSanitizeResult Sanitized = FEGA_InputSanitizer::SanitizePlayerInput(
		TEXT("Could you inspect the supply crate for me?"),
		TArray<FString>(),
		Config,
		TEXT("Quartermaster"));
	TestTrue(TEXT("Sanitizer accepts clean utterance"), Sanitized.bAllowLLMCall);

	FEGA_ToolCallContext HygieneCtx;
	HygieneCtx.World = Rig.TestWorld;
	HygieneCtx.CallerNPCId = TEXT("NPC_V3_Hygiene");
	HygieneCtx.CallerActor = HygieneActor;
	HygieneCtx.InterlocutorEntityId = TEXT("Player");
	HygieneCtx.BrainMode = EEGA_BrainMode::Interactive;

	FEGA_PromptAssemblyContext PromptCtx;
	PromptCtx.CharacterCard = HygieneCard;
	PromptCtx.SanitizedSandwichPlayerInput = Sanitized.SandwichWrappedInput;
	PromptCtx.ToolsetManifestSection = Rig.ToolsetReg->BuildToolsetManifestForContext(HygieneCtx, TSet<FName>());

	const FEGA_AssembledPromptBundle Bundle = FEGA_PromptAssembler::AssembleActorDialoguePrompt(PromptCtx, Config);
	const FString CombinedPrompt = Bundle.FullSystemPrompt + TEXT("\n") + Bundle.FullUserPrompt;

	// 1. Assert ZERO legacy medieval/fantasy hardcoded prompt clichés
	TestFalse(TEXT("Prompt contains ZERO '兜帽'"), CombinedPrompt.Contains(TEXT("兜帽")));
	TestFalse(TEXT("Prompt contains ZERO '面具'"), CombinedPrompt.Contains(TEXT("面具")));
	TestFalse(TEXT("Prompt contains ZERO '红斗篷'"), CombinedPrompt.Contains(TEXT("红斗篷")));
	TestFalse(TEXT("Prompt contains ZERO '外乡人'"), CombinedPrompt.Contains(TEXT("外乡人")));
	TestFalse(TEXT("Prompt contains ZERO '异界怪词'"), CombinedPrompt.Contains(TEXT("异界怪词")));
	TestFalse(TEXT("Prompt contains ZERO '滥呼卫兵'"), CombinedPrompt.Contains(TEXT("滥呼卫兵")));
	TestFalse(TEXT("ReAct Slot 1 omits legacy 'mcp_tool_call' rule"), Bundle.FullSystemPrompt.Contains(TEXT("mcp_tool_call")));

	// 2. Rumor sanity: Drunkard relaying mundane bread/ale memory MUST NOT fabricate "差点出人命"
	FName MundaneDistortion = NAME_None;
	const FString MundaneRumor = FEGA_MemoryRetentionSolver::ApplyPersonaBiasedRumorMutation(
		TEXT("NPC_V3_Drunkard"),
		EGA_Tags::AnimStyle_Archetype_Drunkard,
		nullptr,
		TEXT("在柜台买了一块热面包和一杯麦酒，价格挺实惠。"),
		1,
		MundaneDistortion);
	TestFalse(TEXT("Mundane bread/ale rumor does NOT inject '差点出人命'"), MundaneRumor.Contains(TEXT("差点出人命")));
	TestTrue(TEXT("Mundane drunkard rumor stays benign casual chatter"), MundaneRumor.Contains(TEXT("酒气闲聊")) || MundaneRumor.Contains(TEXT("面包")));

	// 3. Violent conflict rumor STILL exaggerates cleanly under Drunkard persona
	FName ViolentDistortion = NAME_None;
	const FString ViolentRumor = FEGA_MemoryRetentionSolver::ApplyPersonaBiasedRumorMutation(
		TEXT("NPC_V3_Drunkard"),
		EGA_Tags::AnimStyle_Archetype_Drunkard,
		nullptr,
		TEXT("酒馆门口发生争执并推搡打架，有人流血倒地。"),
		1,
		ViolentDistortion);
	TestEqual(TEXT("Violent drunkard rumor sets ExaggeratedByDrunkard distortion tag"), ViolentDistortion, FName(TEXT("ExaggeratedByDrunkard")));
	TestTrue(TEXT("Violent conflict rumor still exaggerates cleanly"), ViolentRumor.Contains(TEXT("差点出人命")));

	return !HasAnyErrors();
}

#endif // WITH_DEV_AUTOMATION_TESTS
