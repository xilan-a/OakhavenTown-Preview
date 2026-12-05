// Copyright Cooker Project. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

#include "Components/EGA_AgentComponent.h"
#include "Components/EGA_SensoryTranscriberComponent.h"
#include "Data/EGA_CharacterCardDataAsset.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameplayTagContainer.h"
#include "HAL/FileManager.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Settings/EGA_ConfigDataAsset.h"
#include "Settings/EGA_DeveloperSettings.h"
#include "Solvers/EGA_EmbodimentSolver.h"
#include "Solvers/EGA_MemoryRetentionSolver.h"
#include "Stubs/EGA_PortStubs.h"
#include "Subsystems/EGA_HarnessWorldSubsystem.h"
#include "Subsystems/EGA_InferencePoolSubsystem.h"
#include "Subsystems/EGA_MemorySubsystem.h"
#include "Types/EGA_CoreTypes.h"
#include "Types/EGA_MemoryTypes.h"
#include "Types/EGA_OutputContracts.h"
#include "Types/EGA_Tags.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

namespace EGA_Phase5TestUtils
{
	static constexpr EAutomationTestFlags TestFlags =
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter;

	/**
	 * RAII Phase 5 test rig honoring AGENTS.md Pitfall #1 & #4:
	 * - UGameInstanceSubsystem (UEGA_MemorySubsystem, UEGA_InferencePoolSubsystem) uses UGameInstance* as Outer.
	 * - UWorldSubsystem (UEGA_HarnessWorldSubsystem) uses a transient EWorldType::Game UWorld* linked via SetGameInstance.
	 * - Spawned actors, delegates, overrides, and isolated Saved/EGA/Tests_Phase5_<Guid>/ directories are cleaned up on scope exit.
	 */
	struct FEGA_ScopedPhase5TestRig final
	{
		TStrongObjectPtr<UGameInstance> TestGI;
		UWorld* TestWorld = nullptr;
		UEGA_MemorySubsystem* MemSub = nullptr;
		UEGA_InferencePoolSubsystem* PoolSub = nullptr;
		UEGA_HarnessWorldSubsystem* HarnessSub = nullptr;
		TArray<TWeakObjectPtr<AActor>> TrackedActors;
		FString TempTestDir;
		FString SessionDbPath;
		FString TelemetryJsonlPath;

		FEGA_ScopedPhase5TestRig() = default;
		FEGA_ScopedPhase5TestRig(const FEGA_ScopedPhase5TestRig&) = delete;
		FEGA_ScopedPhase5TestRig& operator=(const FEGA_ScopedPhase5TestRig&) = delete;

		bool Initialize(bool bOpenIsolatedMemoryDb = true)
		{
			if (!GEngine) return false;

			const FString GuidToken = FGuid::NewGuid().ToString(EGuidFormats::Digits);
			TempTestDir = FPaths::ConvertRelativePathToFull(
				FPaths::ProjectSavedDir() / (TEXT("EGA/Tests_Phase5_") + GuidToken));
			SessionDbPath = TempTestDir / TEXT("DB/Session_Working_Memory.db");
			TelemetryJsonlPath = TempTestDir / TEXT("Telemetry/Trajectory_Phase5.jsonl");

			UGameInstance* CreatedGI = NewObject<UGameInstance>(GEngine);
			if (!CreatedGI) return false;

			TestGI.Reset(CreatedGI);
			TestGI->Init();

			MemSub = UEGA_MemorySubsystem::Get(TestGI.Get());
			PoolSub = UEGA_InferencePoolSubsystem::Get(TestGI.Get());
			if (!MemSub || !PoolSub) return false;

			if (bOpenIsolatedMemoryDb)
			{
				IFileManager::Get().MakeDirectory(*(TempTestDir / TEXT("DB")), true);
				if (!MemSub->StartIsolatedSession(SessionDbPath)) return false;
			}

			const FName UniqueWorldName(*FString::Printf(TEXT("EGA_Phase5World_%s"), *GuidToken));
			TestWorld = UWorld::CreateWorld(EWorldType::Game, false, UniqueWorldName, GetTransientPackage());
			if (!TestWorld) return false;

			TestWorld->SetGameInstance(TestGI.Get());
			HarnessSub = TestWorld->GetSubsystem<UEGA_HarnessWorldSubsystem>();
			if (!HarnessSub) return false;

			HarnessSub->SetActiveTelemetryFilePath(TelemetryJsonlPath);
			HarnessSub->SetTelemetrySessionId(FString::Printf(TEXT("Phase5_%s"), *GuidToken));
			return true;
		}

		AActor* SpawnTestActor()
		{
			if (!TestWorld) return nullptr;
			FActorSpawnParameters SpawnParams;
			SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			AActor* Spawned = TestWorld->SpawnActor<AActor>(SpawnParams);
			if (Spawned) TrackedActors.Add(Spawned);
			return Spawned;
		}

		UEGA_SensoryTranscriberComponent* AttachSensoryTranscriber(AActor* OwnerActor, FName InObserverNPCId, FGameplayTag InDefaultLocationTag)
		{
			if (!IsValid(OwnerActor)) return nullptr;
			UEGA_SensoryTranscriberComponent* Comp = NewObject<UEGA_SensoryTranscriberComponent>(OwnerActor);
			if (!Comp) return nullptr;
			Comp->ObserverNPCId = InObserverNPCId;
			Comp->DefaultLocationTag = InDefaultLocationTag;
			Comp->RegisterComponent();
			return Comp;
		}

		~FEGA_ScopedPhase5TestRig()
		{
			if (TestWorld)
			{
				for (const TWeakObjectPtr<AActor>& WeakActor : TrackedActors)
				{
					if (AActor* LiveActor = WeakActor.Get(); IsValid(LiveActor))
					{
						TestWorld->DestroyActor(LiveActor);
					}
				}
			}
			TrackedActors.Reset();

			if (HarnessSub)
			{
				HarnessSub->OnNPCStateTreeEventTriggered.Clear();
				HarnessSub->OnDialogueTurnCompleted.Clear();
				HarnessSub->OnDirectorBatchCompleted.Clear();
				HarnessSub->OnMemoryConsolidationCompleted.Clear();
				HarnessSub->ClearQuestGuardPort();
				HarnessSub->ClearTimeWeatherPort();
				HarnessSub->ClearSubsystemOverrides();
				HarnessSub->SetAuthorityOverrideForTesting(TOptional<bool>());
				HarnessSub->SetMockWorldTimeSeconds(TOptional<double>());
				HarnessSub->ClearAllRegisteredNPCs();
				HarnessSub->ClearAllNPCContextState();
				HarnessSub = nullptr;
			}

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

			if (MemSub)
			{
				MemSub->CloseSession();
				MemSub = nullptr;
			}

			if (TestWorld)
			{
				TestWorld->SetGameInstance(nullptr);
				TestWorld->DestroyWorld(false);
				TestWorld = nullptr;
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

	static UEGA_CharacterCardDataAsset* CreatePersonaCard(FName InNpcId, const FString& InDisplayName, const FString& InPersona)
	{
		UEGA_CharacterCardDataAsset* Card = NewObject<UEGA_CharacterCardDataAsset>(GetTransientPackage());
		Card->NpcId = InNpcId;
		Card->DisplayName = FText::FromString(InDisplayName);
		Card->CorePersona = InPersona;
		Card->KnowledgePermissionTags.AddTag(EGA_Tags::Knowledge_Public);
		return Card;
	}

	static TArray<float> BuildVoicedSineWavePCM(int32 SampleCount, float PeakAmplitude, float PhaseStepRadians)
	{
		TArray<float> Samples;
		Samples.SetNumZeroed(FMath::Max(0, SampleCount));
		for (int32 Index = 0; Index < SampleCount; ++Index)
		{
			Samples[Index] = PeakAmplitude * FMath::Sin(static_cast<float>(Index) * PhaseStepRadians);
		}
		return Samples;
	}

	static TArray<float> BuildHighZCRSibilantPCM(int32 SampleCount, float PeakAmplitude)
	{
		TArray<float> Samples;
		Samples.SetNumZeroed(FMath::Max(0, SampleCount));
		for (int32 Index = 0; Index < SampleCount; ++Index)
		{
			Samples[Index] = ((Index % 2) == 0) ? PeakAmplitude : -PeakAmplitude;
		}
		return Samples;
	}
}

// ================================================================================================
// 1. EmbodiedGameAgent.Embodiment.FourTrackMicroLeakGazeVisemeAndGesture
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_EmbodimentFourTrackMicroLeakGazeVisemeAndGestureTest,
	"EmbodiedGameAgent.Embodiment.FourTrackMicroLeakGazeVisemeAndGesture",
	EGA_Phase5TestUtils::TestFlags)

bool FEGA_EmbodimentFourTrackMicroLeakGazeVisemeAndGestureTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FEGA_FeatureConfig Config = FEGA_FeatureConfig::MakeRealisticPreset();
	Config.EmbodimentAndLOD.LeakEmotionDurationSeconds = 0.35f;
	FEGA_ScopedSettingsOverrideGuard SettingsGuard(Config);

	// --- Track 2: 0.35s Subconscious Upper-Face Micro-Leak -> Base FaceEmotion Crossfade ---
	const FEGA_FacialBlendState GuiltFlashAt100ms = FEGA_EmbodimentSolver::EvaluateFacialEmotionBlend(
		EEGA_FaceEmotion::Neutral,
		EEGA_MicroLeakEmotion::GuiltTwitch,
		/*ElapsedSinceEmbodimentSec=*/0.10f,
		Config);
	TestEqual(TEXT("t=0.10s ActiveLeak == GuiltTwitch"), GuiltFlashAt100ms.ActiveLeak, EEGA_MicroLeakEmotion::GuiltTwitch);
	TestEqual(TEXT("t=0.10s ActiveBase == Neutral"), GuiltFlashAt100ms.ActiveBase, EEGA_FaceEmotion::Neutral);
	TestTrue(TEXT("t=0.10s UpperFaceLeakAlpha > 0.50f during 0.35s flash window"), GuiltFlashAt100ms.UpperFaceLeakAlpha > 0.50f);
	TestTrue(TEXT("t=0.10s LowerAndFullFaceBaseAlpha < 0.50f while micro-leak dominates"), GuiltFlashAt100ms.LowerAndFullFaceBaseAlpha < 0.50f);

	const FEGA_FacialBlendState GuiltSettledAt600ms = FEGA_EmbodimentSolver::EvaluateFacialEmotionBlend(
		EEGA_FaceEmotion::Neutral,
		EEGA_MicroLeakEmotion::GuiltTwitch,
		/*ElapsedSinceEmbodimentSec=*/0.60f,
		Config);
	TestEqual(TEXT("t=0.60s ActiveLeak decayed to None after 0.35s window"), GuiltSettledAt600ms.ActiveLeak, EEGA_MicroLeakEmotion::None);
	TestEqual(TEXT("t=0.60s ActiveBase remains Neutral"), GuiltSettledAt600ms.ActiveBase, EEGA_FaceEmotion::Neutral);
	TestEqual(TEXT("t=0.60s UpperFaceLeakAlpha == 0.0f"), GuiltSettledAt600ms.UpperFaceLeakAlpha, 0.0f, 1.0e-4f);
	TestEqual(TEXT("t=0.60s LowerAndFullFaceBaseAlpha == 1.0f"), GuiltSettledAt600ms.LowerAndFullFaceBaseAlpha, 1.0f, 1.0e-4f);

	const FEGA_FacialBlendState ContemptFlashAt100ms = FEGA_EmbodimentSolver::EvaluateFacialEmotionBlend(
		EEGA_FaceEmotion::Joy,
		EEGA_MicroLeakEmotion::Contempt,
		/*ElapsedSinceEmbodimentSec=*/0.10f,
		Config);
	const FEGA_FacialBlendState ContemptSettledAt600ms = FEGA_EmbodimentSolver::EvaluateFacialEmotionBlend(
		EEGA_FaceEmotion::Joy,
		EEGA_MicroLeakEmotion::Contempt,
		/*ElapsedSinceEmbodimentSec=*/0.60f,
		Config);
	TestEqual(TEXT("Contempt leak active at t=0.10s before fake Joy smile"), ContemptFlashAt100ms.ActiveLeak, EEGA_MicroLeakEmotion::Contempt);
	TestTrue(TEXT("Contempt UpperFaceLeakAlpha > ContemptSettledAt600ms"), ContemptFlashAt100ms.UpperFaceLeakAlpha > ContemptSettledAt600ms.UpperFaceLeakAlpha);
	TestEqual(TEXT("Contempt fully masked by Joy at t=0.60s"), ContemptSettledAt600ms.LowerAndFullFaceBaseAlpha, 1.0f, 1.0e-4f);

	// --- Track 3: Eye Gaze IK & Fear >= 60 / Lie Saccade Deflection ---
	const FVector HeadLoc(0.0, 0.0, 170.0);
	const FVector SpeakerLoc(240.0, 0.0, 170.0);

	const FEGA_EyeGazeState CalmGaze = FEGA_EmbodimentSolver::EvaluateEyeGazeState(
		HeadLoc,
		SpeakerLoc,
		/*FearScore=*/15.0f,
		EEGA_MicroLeakEmotion::None,
		/*bLieOrConflictActive=*/false,
		/*TimeSeconds=*/1.25f,
		Config);
	TestFalse(TEXT("Calm honest NPC maintains direct eye contact (bGazeAverted == false)"), CalmGaze.bGazeAverted);
	TestTrue(TEXT("Calm gaze targets SpeakerTargetLocation directly"), CalmGaze.WorldLookAtTarget.Equals(SpeakerLoc, 1.0e-3));
	TestTrue(TEXT("Calm gaze has zero saccade offset"), CalmGaze.SaccadeAngularOffset.IsNearlyZero(1.0e-3f));
	TestEqual(TEXT("Calm BlinkRateMultiplier == 1.0f"), CalmGaze.BlinkRateMultiplier, 1.0f, 1.0e-4f);

	const FEGA_EyeGazeState HighFearGaze = FEGA_EmbodimentSolver::EvaluateEyeGazeState(
		HeadLoc,
		SpeakerLoc,
		/*FearScore=*/68.0f,
		EEGA_MicroLeakEmotion::None,
		/*bLieOrConflictActive=*/false,
		/*TimeSeconds=*/1.25f,
		Config);
	TestTrue(TEXT("FearScore >= 60 triggers gaze aversion"), HighFearGaze.bGazeAverted);
	TestTrue(TEXT("Averted gaze drops downward below speaker eye level"), HighFearGaze.WorldLookAtTarget.Z < SpeakerLoc.Z);
	TestTrue(TEXT("Averted gaze shifts laterally off speaker axis"), !FMath::IsNearlyEqual(HighFearGaze.WorldLookAtTarget.Y, SpeakerLoc.Y, 1.0));
	TestFalse(TEXT("High fear produces non-zero pupil saccade angular offset"), HighFearGaze.SaccadeAngularOffset.IsNearlyZero(1.0e-2f));
	TestTrue(TEXT("High fear elevates blink rate multiplier > 1.75"), HighFearGaze.BlinkRateMultiplier > 1.75f);

	const FEGA_EyeGazeState LieGuiltGaze = FEGA_EmbodimentSolver::EvaluateEyeGazeState(
		HeadLoc,
		SpeakerLoc,
		/*FearScore=*/20.0f,
		EEGA_MicroLeakEmotion::GuiltTwitch,
		/*bLieOrConflictActive=*/true,
		/*TimeSeconds=*/0.50f,
		Config);
	TestTrue(TEXT("Active lie + GuiltTwitch triggers gaze aversion even below Fear=60"), LieGuiltGaze.bGazeAverted);
	TestFalse(TEXT("Active lie produces non-zero saccade offset"), LieGuiltGaze.SaccadeAngularOffset.IsNearlyZero(1.0e-2f));
	TestTrue(TEXT("Active lie elevates blink rate multiplier > 1.75"), LieGuiltGaze.BlinkRateMultiplier > 1.75f);

	// --- Track 1: PCM Audio RMS / ZCR -> Viseme Curve Weights & Streaming Sentence TTS/LipSync Dispatch ---
	TArray<float> SilencePcm;
	SilencePcm.SetNumZeroed(256);
	const FEGA_VisemeCurveWeights SilenceVisemes = FEGA_EmbodimentSolver::ComputeVisemeFrameFromPCM(SilencePcm, Config);
	TestTrue(TEXT("Silence PCM produces zeroed viseme curves"), SilenceVisemes.IsZeroed());

	const TArray<float> VoicedVowelPcm = EGA_Phase5TestUtils::BuildVoicedSineWavePCM(512, 0.36f, 0.12f);
	const TArray<float> SibilantPcm = EGA_Phase5TestUtils::BuildHighZCRSibilantPCM(512, 0.30f);

	const FEGA_VisemeCurveWeights VowelVisemes = FEGA_EmbodimentSolver::ComputeVisemeFrameFromPCM(VoicedVowelPcm, Config);
	const FEGA_VisemeCurveWeights SibilantVisemes = FEGA_EmbodimentSolver::ComputeVisemeFrameFromPCM(SibilantPcm, Config);
	TestFalse(TEXT("Voiced vowel PCM drives active visemes"), VowelVisemes.IsZeroed());
	TestTrue(TEXT("Voiced vowel JawOpen > 0.30f and clamped <= 1.0f"), VowelVisemes.JawOpen > 0.30f && VowelVisemes.JawOpen <= 1.0f);
	TestTrue(TEXT("Voiced vowel JawOpen exceeds high-ZCR sibilant JawOpen"), VowelVisemes.JawOpen > SibilantVisemes.JawOpen);
	TestTrue(TEXT("High-ZCR sibilant LipCornerPull > 0.40f"), SibilantVisemes.LipCornerPull > 0.40f && SibilantVisemes.LipCornerPull <= 1.0f);

	const FString MultiSentenceLine = TEXT("站住！你袖口怎么染着鲜血？立刻把双手亮出来。");
	const TArray<FString> SplitChunks = FEGA_EmbodimentSolver::SplitSentenceForTTSPort(MultiSentenceLine);
	TestEqual(TEXT("SplitSentenceForTTSPort slices Chinese punctuation into 3 sentence chunks"), SplitChunks.Num(), 3);

	UEGA_StubTTSObject* TTSStub = NewObject<UEGA_StubTTSObject>(GetTransientPackage());
	UEGA_StubLipSyncObject* LipSyncStub = NewObject<UEGA_StubLipSyncObject>(GetTransientPackage());
	TArray<FGuid> SynthesisIds;
	const int32 DispatchedChunks = FEGA_EmbodimentSolver::DispatchSentenceToTTSAndLipSync(
		MultiSentenceLine,
		EEGA_FaceEmotion::Suspicion,
		TTSStub,
		LipSyncStub,
		Config,
		TEXT("Voice_TownGuard"),
		&SynthesisIds);
	TestEqual(TEXT("DispatchSentenceToTTSAndLipSync dispatches all 3 chunks"), DispatchedChunks, 3);
	TestEqual(TEXT("3 valid TTS synthesis request IDs recorded"), SynthesisIds.Num(), 3);
	TestEqual(TEXT("TTSPort received 3 sentence chunks"), TTSStub->SynthesizedSentences.Num(), 3);
	TestEqual(TEXT("TTSPort emotion hint preserved as Suspicion"), TTSStub->RecordedEmotionHints[0], EEGA_FaceEmotion::Suspicion);
	TestEqual(TEXT("LipSyncPort PushPcmSamplesToViseme invoked once per sentence chunk"), LipSyncStub->PushPcmCallCount, 3);
	TestEqual(TEXT("LipSyncPort PushAmplitudeEnvelopeToViseme invoked once per sentence chunk"), LipSyncStub->PushEnvelopeCallCount, 3);
	TestTrue(TEXT("LipSyncPort accumulated synthesized PCM samples > 0"), LipSyncStub->TotalPcmSamplesReceived > 0);
	TestEqual(TEXT("LipSyncPort sample rate matches stub 24kHz"), LipSyncStub->LastSampleRate, 24000);
	TestTrue(TEXT("LipSyncPort normalized amplitude envelope > 0.0f"), LipSyncStub->LastEnvelopeValue > 0.0f);

	// --- Track 4: Chooser-Compatible Upper-Body spine_01 Gesture Selector ---
	FGameplayTagContainer ActiveStateTags;
	ActiveStateTags.AddTag(EGA_Tags::State_Bloodstained);

	const FEGA_UpperBodyGestureDescriptor PointDesc = FEGA_EmbodimentSolver::ResolveUpperBodyGesture(
		EEGA_GestureIntent::PointFinger,
		EEGA_FaceEmotion::Anger,
		ActiveStateTags,
		Config);
	TestEqual(TEXT("LayeredBoneName == spine_01"), PointDesc.LayeredBoneName, FName(TEXT("spine_01")));
	TestEqual(TEXT("MontageSlotName == UpperBody"), PointDesc.MontageSlotName, FName(TEXT("UpperBody")));
	TestEqual(TEXT("PointFinger BlendWeight == 1.0f"), PointDesc.BlendWeight, 1.0f, 1.0e-4f);
	TestEqual(TEXT("Anger PlayRate == 1.15f"), PointDesc.PlayRate, 1.15f, 1.0e-4f);
	TestTrue(TEXT("Upper-body layering preserves GASP lower-body locomotion"), PointDesc.bPreservesLowerBodyLocomotion);
	TestTrue(TEXT("ChooserContextTags forwards State_Bloodstained"), PointDesc.ChooserContextTags.HasTag(EGA_Tags::State_Bloodstained));

	const FEGA_UpperBodyGestureDescriptor WeaponDesc = FEGA_EmbodimentSolver::ResolveUpperBodyGesture(
		EEGA_GestureIntent::ReachWeapon,
		EEGA_FaceEmotion::Fear,
		FGameplayTagContainer(),
		Config);
	TestTrue(TEXT("ReachWeapon injects EGA.State.WeaponDrawn into ChooserContextTags"),
		WeaponDesc.ChooserContextTags.HasTag(EGA_Tags::State_WeaponDrawn));

	const FEGA_UpperBodyGestureDescriptor NoneDesc = FEGA_EmbodimentSolver::ResolveUpperBodyGesture(
		EEGA_GestureIntent::None,
		EEGA_FaceEmotion::Neutral,
		ActiveStateTags,
		Config);
	TestEqual(TEXT("Gesture::None resolves BlendWeight == 0.0f"), NoneDesc.BlendWeight, 0.0f, 1.0e-4f);

	return true;
}

// ================================================================================================
// 2. EmbodiedGameAgent.Perception.DisguiseAntiOmniscienceAndCorpseVsWitness
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_PerceptionDisguiseAntiOmniscienceAndCorpseVsWitnessTest,
	"EmbodiedGameAgent.Perception.DisguiseAntiOmniscienceAndCorpseVsWitness",
	EGA_Phase5TestUtils::TestFlags)

bool FEGA_PerceptionDisguiseAntiOmniscienceAndCorpseVsWitnessTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FEGA_FeatureConfig Config = FEGA_FeatureConfig::MakeRealisticPreset();
	Config.HarnessAndLorebook.bEnableTelemetryJsonlLogger = false;
	FEGA_ScopedSettingsOverrideGuard SettingsGuard(Config);

	EGA_Phase5TestUtils::FEGA_ScopedPhase5TestRig Rig;
	TestTrue(TEXT("Phase 5 test rig initialized"), Rig.Initialize());
	if (!Rig.TestWorld || !Rig.MemSub) return false;

	AActor* WitnessActor = Rig.SpawnTestActor();
	AActor* GuardActor = Rig.SpawnTestActor();
	if (!WitnessActor || !GuardActor) return false;

	UEGA_SensoryTranscriberComponent* WitnessTranscriber = Rig.AttachSensoryTranscriber(
		WitnessActor,
		TEXT("NPC_AlleyWitness"),
		EGA_Tags::Location_AlleyBack);
	UEGA_SensoryTranscriberComponent* GuardTranscriber = Rig.AttachSensoryTranscriber(
		GuardActor,
		TEXT("NPC_PatrolGuard"),
		EGA_Tags::Location_AlleyBack);
	if (!WitnessTranscriber || !GuardTranscriber) return false;

	const FName TruePlayerNetId(TEXT("Player_NetId_SecretAssassin99"));
	const FName VictimNPCId(TEXT("NPC_MerchantVictim"));

	// --- Part 1: Masked & disguised culprit commits murder -> Anti-Omniscience Disguise Key (NEVER leaks TruePlayerNetId!) ---
	UEGA_StubAppearanceObject* CulpritAppearancePort = NewObject<UEGA_StubAppearanceObject>(GetTransientPackage());
	CulpritAppearancePort->bDisguised = true;
	CulpritAppearancePort->ProgrammableAppearanceTags.AddTag(EGA_Tags::Appearance_MaskHood);
	CulpritAppearancePort->ProgrammableAppearanceTags.AddTag(EGA_Tags::Appearance_RedCloak);

	FGameplayTagContainer CulpritStateTags;
	CulpritStateTags.AddTag(EGA_Tags::State_Disguised);

	const FEGA_PerceivedSubjectIdentity PerceivedId = UEGA_SensoryTranscriberComponent::ResolvePerceivedSubjectIdentity(
		TruePlayerNetId,
		CulpritAppearancePort,
		FGameplayTagContainer(),
		CulpritStateTags);
	TestTrue(TEXT("Disguised culprit marked bIsIdentityConcealed == true"), PerceivedId.bIsIdentityConcealed);
	TestEqual(TEXT("Deterministic disguise signature key == Disguised_MaskHood_RedCloak"),
		PerceivedId.PerceivedSubjectKey,
		FName(TEXT("Disguised_MaskHood_RedCloak")));
	TestNotEqual(TEXT("PerceivedSubjectKey MUST NOT leak TruePlayerNetId"), PerceivedId.PerceivedSubjectKey, TruePlayerNetId);

	// Verify NM_Client authority rejection before authoritative server commit
	WitnessTranscriber->SetAuthorityOverrideForTesting(false);
	TestFalse(TEXT("NM_Client blocked from mutating sensory perception or SQLite"),
		WitnessTranscriber->TranscribeWitnessedEvent(
			TruePlayerNetId,
			CulpritAppearancePort,
			CulpritStateTags,
			EGA_Tags::Verb_LethalAttack,
			VictimNPCId,
			EGA_Tags::State_CorpseViolent,
			EGA_Tags::Location_AlleyBack,
			1));
	WitnessTranscriber->SetAuthorityOverrideForTesting(TOptional<bool>());

	FEGA_PhysicalEventAtom WitnessAtom;
	EEGA_EpistemicVerdict WitnessVerdict = EEGA_EpistemicVerdict::BypassedByFeatureToggle;
	TestTrue(TEXT("Server-authoritative TranscribeWitnessedEvent succeeds"),
		WitnessTranscriber->TranscribeWitnessedEvent(
			TruePlayerNetId,
			CulpritAppearancePort,
			CulpritStateTags,
			EGA_Tags::Verb_LethalAttack,
			VictimNPCId,
			EGA_Tags::State_CorpseViolent,
			EGA_Tags::Location_AlleyBack,
			/*WorldDayIndex=*/1,
			/*CustomEventId=*/FString(),
			/*OptionalImportanceOverride=*/-1.0f,
			&WitnessAtom,
			&WitnessVerdict));

	TestEqual(TEXT("Witness memory accepted"), WitnessVerdict, EEGA_EpistemicVerdict::AcceptInsertOrUpdate);
	TestEqual(TEXT("WitnessAtom SourceType == FirstHandWitnessed"), WitnessAtom.SourceType, EEGA_EpistemicSourceType::FirstHandWitnessed);
	TestEqual(TEXT("WitnessAtom InstigatorId bound to disguise signature"), WitnessAtom.InstigatorId, FName(TEXT("Disguised_MaskHood_RedCloak")));

	TArray<FEGA_EpisodicMemorySlot> WitnessSlots;
	TestTrue(TEXT("Read NPC_AlleyWitness episodic slots"), Rig.MemSub->GetEpisodicMemories(TEXT("NPC_AlleyWitness"), WitnessSlots));
	TestEqual(TEXT("NPC_AlleyWitness holds 1 episodic memory"), WitnessSlots.Num(), 1);
	if (!WitnessSlots.IsEmpty())
	{
		const FEGA_EpisodicMemorySlot& Slot = WitnessSlots[0];
		TestEqual(TEXT("SourceType == FirstHandWitnessed"), Slot.SourceType, EEGA_EpistemicSourceType::FirstHandWitnessed);
		TestEqual(TEXT("SourceCredibilityWeight == 1.0f"), Slot.SourceCredibilityWeight, 1.0f, 1.0e-4f);
		TestEqual(TEXT("LethalAttack InitialImportance == 95.0f"), Slot.InitialImportance, 95.0f, 1.0e-4f);
		TestTrue(TEXT("LethalAttack memory is permanently locked (bPermanentLocked == true)"), Slot.bPermanentLocked);
		TestEqual(TEXT("Episodic SubjectKey == Disguised_MaskHood_RedCloak"), Slot.SubjectKey, FName(TEXT("Disguised_MaskHood_RedCloak")));
		TestFalse(TEXT("SummaryText does NOT leak SecretAssassin99"), Slot.SummaryText.Contains(TEXT("SecretAssassin99")));
		TestTrue(TEXT("SubjectAppearanceTags retains MaskHood & RedCloak"),
			Slot.SubjectAppearanceTags.HasTag(EGA_Tags::Appearance_MaskHood)
			&& Slot.SubjectAppearanceTags.HasTag(EGA_Tags::Appearance_RedCloak));
	}

	FEGA_NPCSubjectRelationRow LeakedTrueIdRel;
	TestFalse(TEXT("Zero relational leak recorded against concealed TruePlayerNetId"),
		Rig.MemSub->GetSubjectRelation(TEXT("NPC_AlleyWitness"), TruePlayerNetId, LeakedTrueIdRel));

	FEGA_NPCSubjectRelationRow DisguiseRel;
	TestTrue(TEXT("High-fear reflex relation bound strictly to Disguised_MaskHood_RedCloak"),
		Rig.MemSub->GetSubjectRelation(TEXT("NPC_AlleyWitness"), FName(TEXT("Disguised_MaskHood_RedCloak")), DisguiseRel));
	TestTrue(TEXT("Witness FearScore >= 90.0f toward masked figure"), DisguiseRel.FearScore >= 90.0f);

	// --- Part 2: Patrol guard discovers violent corpse AFTER culprit fled -> CorpseOrSceneDiscovered (0.85f), SubjectKey == NAME_None ---
	FEGA_PhysicalEventAtom CorpseAtom;
	EEGA_EpistemicVerdict CorpseVerdict = EEGA_EpistemicVerdict::BypassedByFeatureToggle;
	TestTrue(TEXT("TranscribeDiscoveredCorpseOrScene succeeds"),
		GuardTranscriber->TranscribeDiscoveredCorpseOrScene(
			VictimNPCId,
			EGA_Tags::State_CorpseViolent,
			EGA_Tags::Location_AlleyBack,
			/*WorldDayIndex=*/1,
			/*CustomEventId=*/FString(),
			/*InitialImportance=*/85.0f,
			&CorpseAtom,
			&CorpseVerdict));

	TestEqual(TEXT("Corpse discovery memory accepted"), CorpseVerdict, EEGA_EpistemicVerdict::AcceptInsertOrUpdate);
	TestEqual(TEXT("CorpseAtom SourceType == CorpseOrSceneDiscovered"), CorpseAtom.SourceType, EEGA_EpistemicSourceType::CorpseOrSceneDiscovered);
	TestEqual(TEXT("CorpseAtom InstigatorId == NAME_None"), CorpseAtom.InstigatorId, FName(NAME_None));

	TArray<FEGA_EpisodicMemorySlot> GuardSlots;
	TestTrue(TEXT("Read NPC_PatrolGuard episodic slots"), Rig.MemSub->GetEpisodicMemories(TEXT("NPC_PatrolGuard"), GuardSlots));
	TestEqual(TEXT("NPC_PatrolGuard holds 1 corpse discovery slot"), GuardSlots.Num(), 1);
	if (!GuardSlots.IsEmpty() && !WitnessSlots.IsEmpty())
	{
		const FEGA_EpisodicMemorySlot& CorpseSlot = GuardSlots[0];
		TestEqual(TEXT("CorpseSlot SourceType == CorpseOrSceneDiscovered"), CorpseSlot.SourceType, EEGA_EpistemicSourceType::CorpseOrSceneDiscovered);
		TestEqual(TEXT("CorpseSlot SourceCredibilityWeight == 0.85f"), CorpseSlot.SourceCredibilityWeight, 0.85f, 1.0e-4f);
		TestEqual(TEXT("CorpseSlot SubjectKey MUST be NAME_None (perpetrator unseen)"), CorpseSlot.SubjectKey, FName(NAME_None));
		TestTrue(TEXT("CorpseSlot SubjectAppearanceTags is empty"), CorpseSlot.SubjectAppearanceTags.IsEmpty());
		TestEqual(TEXT("CorpseSlot & WitnessSlot share canonical FatalIncident EventId"), CorpseSlot.EventId, WitnessSlots[0].EventId);
	}

	// --- Part 3: Detective presents physical courtroom evidence via IEGA_InventoryPort -> TranscribePresentedEvidence ---
	UEGA_StubInventoryPort* DetectiveInventory = NewObject<UEGA_StubInventoryPort>(GetTransientPackage());
	DetectiveInventory->bHasHeldEvidence = true;
	DetectiveInventory->HeldEvidence.ItemId = TEXT("Evidence_RedCloakDagger");
	DetectiveInventory->HeldEvidence.DisplayName = FText::FromString(TEXT("染血红绒匕首"));
	DetectiveInventory->HeldEvidence.bIsPhysicalEvidence = true;
	DetectiveInventory->HeldEvidence.EvidenceTags.AddTag(EGA_Tags::State_Bloodstained);
	DetectiveInventory->HeldEvidence.EvidenceTags.AddTag(EGA_Tags::Appearance_RedCloak);
	DetectiveInventory->HeldEvidence.HiddenMetadataSummary = TEXT("护手卡有红色斗篷纤维与被害商人血迹");

	FEGA_PhysicalEventAtom EvidenceAtom;
	FEGA_HeldEvidenceDescriptor CapturedDesc;
	EEGA_EpistemicVerdict EvidenceVerdict = EEGA_EpistemicVerdict::BypassedByFeatureToggle;
	TestTrue(TEXT("TranscribePresentedEvidence records courtroom physical proof"),
		GuardTranscriber->TranscribePresentedEvidence(
			TEXT("Player_Detective"),
			DetectiveInventory,
			EGA_Tags::Location_GuardPost,
			/*WorldDayIndex=*/1,
			nullptr,
			FGameplayTagContainer(),
			FString(),
			&EvidenceAtom,
			&CapturedDesc,
			&EvidenceVerdict));

	TestEqual(TEXT("Presented evidence accepted into memory"), EvidenceVerdict, EEGA_EpistemicVerdict::AcceptInsertOrUpdate);
	TestEqual(TEXT("EvidenceAtom VerbTag == EGA.Verb.PresentEvidence"), EvidenceAtom.VerbTag, EGA_Tags::Verb_PresentEvidence.GetTag());
	TestEqual(TEXT("EvidenceAtom TargetId == Evidence_RedCloakDagger"), EvidenceAtom.TargetId, FName(TEXT("Evidence_RedCloakDagger")));
	TestEqual(TEXT("Physical proof receives FirstHandWitnessed (1.0f) provenance"),
		EvidenceAtom.SourceType,
		EEGA_EpistemicSourceType::FirstHandWitnessed);
	TestTrue(TEXT("HasLastPresentedEvidence() is true"), GuardTranscriber->HasLastPresentedEvidence());
	TestTrue(TEXT("FormatLastPresentedEvidenceSummary includes item & forensics"),
		GuardTranscriber->FormatLastPresentedEvidenceSummary().Contains(TEXT("Evidence_RedCloakDagger"))
		&& GuardTranscriber->FormatLastPresentedEvidenceSummary().Contains(TEXT("PhysicalProof=True")));

	TestTrue(TEXT("Re-read NPC_PatrolGuard episodic slots after evidence presentation"),
		Rig.MemSub->GetEpisodicMemories(TEXT("NPC_PatrolGuard"), GuardSlots));
	TestEqual(TEXT("NPC_PatrolGuard now holds 2 episodic memories (corpse + presented evidence)"), GuardSlots.Num(), 2);

	return true;
}

// ================================================================================================
// 3. EmbodiedGameAgent.LOD.FiveLevelCognitiveLODAndDirectorBatch
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_LODFiveLevelCognitiveLODAndDirectorBatchTest,
	"EmbodiedGameAgent.LOD.FiveLevelCognitiveLODAndDirectorBatch",
	EGA_Phase5TestUtils::TestFlags)

bool FEGA_LODFiveLevelCognitiveLODAndDirectorBatchTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FEGA_FeatureConfig Config = FEGA_FeatureConfig::MakeRealisticPreset();
	Config.HarnessAndLorebook.bEnableTelemetryJsonlLogger = false;
	Config.MemoryAndGossip.MaxSleepRuminationNPCs = 3;
	FEGA_ScopedSettingsOverrideGuard SettingsGuard(Config);

	EGA_Phase5TestUtils::FEGA_ScopedPhase5TestRig Rig;
	TestTrue(TEXT("Phase 5 test rig initialized"), Rig.Initialize());
	if (!Rig.HarnessSub || !Rig.PoolSub || !Rig.MemSub) return false;

	// --- Part 1: 6 NPCs at 300cm, 900cm, 1100cm, 1300cm, 3500cm, 8500cm -> Exact 5-Level LOD Assignments ---
	const FName HeroNPC(TEXT("NPC_Hero_300"));
	const FName Bystander1(TEXT("NPC_Bystander_900"));
	const FName Bystander2(TEXT("NPC_Bystander_1100"));
	const FName Bystander3(TEXT("NPC_Bystander_1300"));
	const FName SymbolicCitizen(TEXT("NPC_Citizen_3500"));
	const FName MassCrowdNPC(TEXT("NPC_Crowd_8500"));

	TestTrue(TEXT("Register NPC at 300cm"), Rig.HarnessSub->RegisterNPCSpatialState(HeroNPC, FVector(300.0, 0.0, 0.0)));
	TestTrue(TEXT("Register Bystander 1 at 900cm"), Rig.HarnessSub->RegisterNPCSpatialState(Bystander1, FVector(900.0, 0.0, 0.0)));
	TestTrue(TEXT("Register Bystander 2 at 1100cm"), Rig.HarnessSub->RegisterNPCSpatialState(Bystander2, FVector(1100.0, 0.0, 0.0)));
	TestTrue(TEXT("Register Bystander 3 at 1300cm"), Rig.HarnessSub->RegisterNPCSpatialState(Bystander3, FVector(1300.0, 0.0, 0.0)));
	TestTrue(TEXT("Register Symbolic Citizen at 3500cm"), Rig.HarnessSub->RegisterNPCSpatialState(SymbolicCitizen, FVector(3500.0, 0.0, 0.0)));
	TestTrue(TEXT("Register Mass Crowd NPC at 8500cm"), Rig.HarnessSub->RegisterNPCSpatialState(MassCrowdNPC, FVector(8500.0, 0.0, 0.0)));

	Rig.HarnessSub->SetNPCSpatialPersonaMetadata(Bystander1, nullptr, TEXT("胆小的面包学徒"), EGA_Tags::Location_TownSquare);
	Rig.HarnessSub->SetNPCSpatialPersonaMetadata(Bystander2, nullptr, TEXT("看热闹的铁匠伙计"), EGA_Tags::Location_TownSquare);
	Rig.HarnessSub->SetNPCSpatialPersonaMetadata(Bystander3, nullptr, TEXT("警惕的巡街老兵"), EGA_Tags::Location_TownSquare);

	TMap<FName, EEGA_CognitiveLOD> LODAssignments;
	const int32 EvaluatedCount = Rig.HarnessSub->RecomputeAllNPCCognitiveLODs({ FVector::ZeroVector }, LODAssignments);
	TestEqual(TEXT("RecomputeAllNPCCognitiveLODs evaluated all 6 NPCs"), EvaluatedCount, 6);
	TestEqual(TEXT("300cm -> LOD0_HeroFocus"), LODAssignments.FindRef(HeroNPC), EEGA_CognitiveLOD::LOD0_HeroFocus);
	TestEqual(TEXT("900cm -> LOD1_DirectorBystander"), LODAssignments.FindRef(Bystander1), EEGA_CognitiveLOD::LOD1_DirectorBystander);
	TestEqual(TEXT("1100cm -> LOD1_DirectorBystander"), LODAssignments.FindRef(Bystander2), EEGA_CognitiveLOD::LOD1_DirectorBystander);
	TestEqual(TEXT("1300cm -> LOD1_DirectorBystander"), LODAssignments.FindRef(Bystander3), EEGA_CognitiveLOD::LOD1_DirectorBystander);
	TestEqual(TEXT("3500cm -> LOD2_SymbolicBackground"), LODAssignments.FindRef(SymbolicCitizen), EEGA_CognitiveLOD::LOD2_SymbolicBackground);
	TestEqual(TEXT("8500cm -> LOD3_MassCrowd"), LODAssignments.FindRef(MassCrowdNPC), EEGA_CognitiveLOD::LOD3_MassCrowd);

	// Verify active focal dialogue immediately promotes distant NPC to LOD0_HeroFocus
	TestEqual(TEXT("bInActiveDialogue promotes 2500cm NPC to LOD0_HeroFocus"),
		Rig.HarnessSub->EvaluateCognitiveLODForDistance(2500.0f, /*bInActiveDialogue=*/true),
		EEGA_CognitiveLOD::LOD0_HeroFocus);

	// --- Part 2: DispatchLOD1DirectorBatch sends strictly 1 single LLM request producing reactions for all 3 bystanders ---
	UEGA_MockSSEStreamingBackend* MockBackend = NewObject<UEGA_MockSSEStreamingBackend>(GetTransientPackage());
	FEGA_DirectorBatchOutput ExpectedBatch;
	{
		FEGA_DirectorBystanderReaction R1;
		R1.NpcId = Bystander1.ToString();
		R1.FaceEmotion = EEGA_FaceEmotion::Fear;
		R1.Gesture = EEGA_GestureIntent::StepBack;
		R1.ShortBark = TEXT("天哪，他们动刀子了！");
		ExpectedBatch.Reactions.Add(R1);

		FEGA_DirectorBystanderReaction R2;
		R2.NpcId = Bystander2.ToString();
		R2.FaceEmotion = EEGA_FaceEmotion::Surprise;
		R2.Gesture = EEGA_GestureIntent::PointFinger;
		R2.ShortBark = TEXT("快看广场那边！");
		ExpectedBatch.Reactions.Add(R2);

		FEGA_DirectorBystanderReaction R3;
		R3.NpcId = Bystander3.ToString();
		R3.FaceEmotion = EEGA_FaceEmotion::Suspicion;
		R3.Gesture = EEGA_GestureIntent::ReachWeapon;
		R3.ShortBark = TEXT("都退后，我去叫卫兵队！");
		ExpectedBatch.Reactions.Add(R3);
	}
	MockBackend->OverrideRawModelStreamText = UEGA_MockSSEStreamingBackend::BuildDirectorBatchStreamPayload(
		TEXT("广场拔剑骚乱，一次性为三名近场围观NPC分配差异化反应。"),
		ExpectedBatch);
	Rig.PoolSub->SetCustomLLMBackend(MockBackend);

	bool bBatchCallbackInvoked = false;
	bool bBatchSucceeded = false;
	FEGA_DirectorBatchOutput CapturedBatchOutput;
	FOnEGADirectorBatchCompleted OnBatchDone;
	OnBatchDone.BindLambda(
		[&bBatchCallbackInvoked, &bBatchSucceeded, &CapturedBatchOutput](bool bSuccess, const FEGA_DirectorBatchOutput& Output)
		{
			bBatchCallbackInvoked = true;
			bBatchSucceeded = bSuccess;
			CapturedBatchOutput = Output;
		});

	const TArray<FName> ThreeBystanders = { Bystander1, Bystander2, Bystander3 };
	const FGuid BatchReqId = Rig.HarnessSub->DispatchLOD1DirectorBatch(
		TEXT("外乡人在城镇广场当众拔剑威逼商贩"),
		ThreeBystanders,
		OnBatchDone,
		TEXT("Player_Brawler"),
		EGA_Tags::Location_TownSquare);

	TestTrue(TEXT("DispatchLOD1DirectorBatch returned valid RequestId"), BatchReqId.IsValid());
	TestEqual(TEXT("Strictly 1 single LLM request sent for all 3 LOD1 bystanders"), MockBackend->RecordedRequests.Num(), 1);
	TestTrue(TEXT("Director Batch completion delegate invoked"), bBatchCallbackInvoked);
	TestTrue(TEXT("Director Batch parsed cleanly"), bBatchSucceeded);
	TestEqual(TEXT("Director Batch produced 3 bystander reactions"), CapturedBatchOutput.Reactions.Num(), 3);
	if (CapturedBatchOutput.Reactions.Num() == 3)
	{
		TestEqual(TEXT("Reaction[0] NpcId == NPC_Bystander_900"), CapturedBatchOutput.Reactions[0].NpcId, Bystander1.ToString());
		TestEqual(TEXT("Reaction[0] Gesture == StepBack"), CapturedBatchOutput.Reactions[0].Gesture, EEGA_GestureIntent::StepBack);
		TestEqual(TEXT("Reaction[1] NpcId == NPC_Bystander_1100"), CapturedBatchOutput.Reactions[1].NpcId, Bystander2.ToString());
		TestEqual(TEXT("Reaction[2] NpcId == NPC_Bystander_1300"), CapturedBatchOutput.Reactions[2].NpcId, Bystander3.ToString());
		TestEqual(TEXT("Reaction[2] Gesture == ReachWeapon"), CapturedBatchOutput.Reactions[2].Gesture, EEGA_GestureIntent::ReachWeapon);
	}

	// --- Part 3: TriggerAuthoritativeDayAdvanceAndSleepRumination caps async consolidation at MaxSleepRuminationNPCs = 3 ---
	MockBackend->RecordedRequests.Reset();
	MockBackend->OverrideRawModelStreamText.Reset();
	MockBackend->bDeferCompletion = true;

	const FName RuminationSubject(TEXT("Player_Brawler"));
	const TArray<TPair<FName, float>> FiveTensionSeeds = {
		{ HeroNPC, 95.0f },
		{ Bystander1, 88.0f },
		{ Bystander3, 80.0f },
		{ Bystander2, 15.0f },
		{ SymbolicCitizen, 5.0f }
	};

	TArray<TPair<FName, FName>> FiveCandidatePairs;
	for (const TPair<FName, float>& Seed : FiveTensionSeeds)
	{
		FEGA_NPCSubjectRelationRow Rel;
		Rel.NPCId = Seed.Key;
		Rel.SubjectKey = RuminationSubject;
		Rel.FearScore = Seed.Value;
		Rig.MemSub->UpsertSubjectRelation(Rel);
		FiveCandidatePairs.Emplace(Seed.Key, RuminationSubject);
	}

	// Seed a low-importance unlocked memory (18.0f -> decays by 5.0f to 13.0f < 15.0f purge threshold on day advance)
	FEGA_EpisodicMemorySlot TrivialSlot;
	TrivialSlot.NPCId = SymbolicCitizen;
	TrivialSlot.EventId = TEXT("Trivial_Chatter_Day1");
	TrivialSlot.SummaryText = TEXT("Heard brief street chatter about weather.");
	TrivialSlot.InitialImportance = 18.0f;
	TrivialSlot.CurrentRetentionScore = 18.0f;
	TrivialSlot.SourceType = EEGA_EpistemicSourceType::SecondHandGossip;
	TrivialSlot.CreatedDay = 1;
	Rig.MemSub->RecordEpisodicMemory(SymbolicCitizen, TrivialSlot);

	FEGA_MemoryConsolidationOutput SleepOutput;
	SleepOutput.Operation = EEGA_MemoryOperation::Ignore;
	SleepOutput.RewrittenImpression80 = TEXT("夜里反复回想白日广场拔剑之人，次日决意前往哨所报案。");
	SleepOutput.FearScore = 86.0f;
	SleepOutput.DisgustScore = 65.0f;
	SleepOutput.TomorrowAutonomousGoalTag = EGA_Tags::Goal_ReportCrime;
	for (int32 Idx = 0; Idx < 3; ++Idx)
	{
		MockBackend->QueuedRawStreamResponses.Add(
			UEGA_MockSSEStreamingBackend::BuildConsolidationStreamPayload(TEXT("夜间睡眠反刍"), SleepOutput));
	}

	int32 QueuedRuminations = 0;
	TestTrue(TEXT("TriggerAuthoritativeDayAdvanceAndSleepRumination succeeds"),
		Rig.HarnessSub->TriggerAuthoritativeDayAdvanceAndSleepRumination(
			/*NewDayIndex=*/2,
			FiveCandidatePairs,
			&QueuedRuminations));

	TestEqual(TEXT("Authoritative calendar advanced to Day 2"), Rig.MemSub->GetCurrentDayIndex(), 2);
	TestEqual(TEXT("Sleep rumination hard-capped at MaxSleepRuminationNPCs == 3 out of 5 candidates"), QueuedRuminations, 3);
	TestEqual(TEXT("GetLastSleepRuminationRequestIds tracks 3 non-blocking background requests"),
		Rig.HarnessSub->GetLastSleepRuminationRequestIds().Num(),
		3);
	TestEqual(TEXT("3 non-blocking consolidation requests held in flight prior to completion"),
		MockBackend->GetPendingRequestCount(),
		3);
	TestEqual(TEXT("Strictly 3 LLM requests dispatched (never 5)"), MockBackend->RecordedRequests.Num(), 3);

	TArray<FEGA_EpisodicMemorySlot> DecayedCitizenSlots;
	Rig.MemSub->GetEpisodicMemories(SymbolicCitizen, DecayedCitizenSlots);
	TestEqual(TEXT("Low-retention unlocked slot decayed below 15.0f and purged on Day 2"), DecayedCitizenSlots.Num(), 0);

	// Complete the 3 async sleep rumination requests and verify TomorrowAutonomousGoalTag persists to SQLite
	TestEqual(TEXT("PumpAndCompleteAllPending completes all 3 background sleep ruminations"),
		MockBackend->PumpAndCompleteAllPending(true),
		3);

	FEGA_NPCCognitiveProfileRow HeroProfile;
	TestTrue(TEXT("HeroNPC cognitive profile updated by sleep rumination"),
		Rig.MemSub->GetCognitiveProfile(HeroNPC, HeroProfile));
	TestEqual(TEXT("HeroNPC incubated TomorrowAutonomousGoalTag == EGA.Goal.ReportCrime"),
		HeroProfile.TomorrowAutonomousGoalTag,
		EGA_Tags::Goal_ReportCrime.GetTag());

	return true;
}

// ================================================================================================
// 4. EmbodiedGameAgent.MurderMystery.FourNPCInformationAsymmetryFullChain (TDD M6 Flagship!)
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_MurderMysteryFourNPCInformationAsymmetryFullChainTest,
	"EmbodiedGameAgent.MurderMystery.FourNPCInformationAsymmetryFullChain",
	EGA_Phase5TestUtils::TestFlags)

bool FEGA_MurderMysteryFourNPCInformationAsymmetryFullChainTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FEGA_FeatureConfig Config = FEGA_FeatureConfig::MakeRealisticPreset();
	Config.HarnessAndLorebook.bEnableTelemetryJsonlLogger = false;
	FEGA_ScopedSettingsOverrideGuard SettingsGuard(Config);

	EGA_Phase5TestUtils::FEGA_ScopedPhase5TestRig Rig;
	TestTrue(TEXT("Phase 5 flagship test rig initialized"), Rig.Initialize());
	if (!Rig.TestWorld || !Rig.MemSub || !Rig.PoolSub || !Rig.HarnessSub) return false;

	const FName NPC_A(TEXT("NPC_A_AlleyWitness"));
	const FName NPC_B(TEXT("NPC_B_Innkeeper"));
	const FName NPC_C(TEXT("NPC_C_RumorCarrier"));
	const FName NPC_D(TEXT("NPC_D_CorpseDiscoverer"));
	const FName CulpritId(TEXT("Player_Culprit"));
	const FName ScapegoatId(TEXT("NPC_MercenaryScapegoat"));
	const FName VictimId(TEXT("NPC_VictimNoble"));

	UEGA_MockSSEStreamingBackend* MockBackend = NewObject<UEGA_MockSSEStreamingBackend>(GetTransientPackage());
	Rig.PoolSub->SetCustomLLMBackend(MockBackend);

	AActor* ActorA = Rig.SpawnTestActor();
	AActor* ActorD = Rig.SpawnTestActor();
	if (!ActorA || !ActorD) return false;

	UEGA_SensoryTranscriberComponent* TranscriberA = Rig.AttachSensoryTranscriber(ActorA, NPC_A, EGA_Tags::Location_AlleyBack);
	UEGA_SensoryTranscriberComponent* TranscriberD = Rig.AttachSensoryTranscriber(ActorD, NPC_D, EGA_Tags::Location_AlleyBack);
	if (!TranscriberA || !TranscriberD) return false;

	// --------------------------------------------------------------------------------------------
	// Step 1: NPC_A witnesses murder (FirstHandWitnessed = 1.0, 95.0f locked);
	//         NPC_D discovers corpse later (CorpseOrSceneDiscovered = 0.85, unknown culprit).
	// --------------------------------------------------------------------------------------------
	FGameplayTagContainer CulpritAppearance;
	CulpritAppearance.AddTag(EGA_Tags::Appearance_ScarLeftFace);
	CulpritAppearance.AddTag(EGA_Tags::Appearance_RedCloak);

	TestTrue(TEXT("Step 1a: NPC_A witnesses Player_Culprit murder NPC_VictimNoble"),
		TranscriberA->TranscribeWitnessedEvent(
			CulpritId,
			CulpritAppearance,
			FGameplayTagContainer(),
			EGA_Tags::Verb_LethalAttack,
			VictimId,
			EGA_Tags::State_CorpseViolent,
			EGA_Tags::Location_AlleyBack,
			/*WorldDayIndex=*/1));

	TestTrue(TEXT("Step 1b: NPC_D discovers NPC_VictimNoble corpse after killer fled"),
		TranscriberD->TranscribeDiscoveredCorpseOrScene(
			VictimId,
			EGA_Tags::State_CorpseViolent,
			EGA_Tags::Location_AlleyBack,
			/*WorldDayIndex=*/1));

	TArray<FEGA_EpisodicMemorySlot> SlotsA;
	TArray<FEGA_EpisodicMemorySlot> SlotsD;
	TestTrue(TEXT("Read NPC_A memories"), Rig.MemSub->GetEpisodicMemories(NPC_A, SlotsA));
	TestTrue(TEXT("Read NPC_D memories"), Rig.MemSub->GetEpisodicMemories(NPC_D, SlotsD));
	if (SlotsA.Num() != 1 || SlotsD.Num() != 1)
	{
		AddError(TEXT("Expected exactly 1 initial memory slot on NPC_A and NPC_D."));
		return false;
	}

	const FString CanonicalMurderEventId = SlotsA[0].EventId;
	TestEqual(TEXT("NPC_A holds FirstHandWitnessed (1.0f)"), SlotsA[0].SourceType, EEGA_EpistemicSourceType::FirstHandWitnessed);
	TestEqual(TEXT("NPC_A InitialImportance == 95.0f"), SlotsA[0].InitialImportance, 95.0f, 1.0e-4f);
	TestTrue(TEXT("NPC_A trauma witness memory is permanently locked"), SlotsA[0].bPermanentLocked);
	TestEqual(TEXT("NPC_A knows culprit == Player_Culprit"), SlotsA[0].SubjectKey, CulpritId);

	TestEqual(TEXT("NPC_D holds CorpseOrSceneDiscovered (0.85f)"), SlotsD[0].SourceType, EEGA_EpistemicSourceType::CorpseOrSceneDiscovered);
	TestEqual(TEXT("NPC_D SourceCredibilityWeight == 0.85f"), SlotsD[0].SourceCredibilityWeight, 0.85f, 1.0e-4f);
	TestEqual(TEXT("NPC_D SubjectKey == NAME_None (anti-omniscience: culprit unknown)"), SlotsD[0].SubjectKey, FName(NAME_None));
	TestEqual(TEXT("NPC_A and NPC_D share canonical incident EventId"), SlotsD[0].EventId, CanonicalMurderEventId);
	TestEqual(TEXT("0 LLM calls consumed during symbolic sensory capture"), MockBackend->RecordedRequests.Num(), 0);

	// --------------------------------------------------------------------------------------------
	// Step 2: Proximity gossip scan between NPC_A and NPC_B -> NPC_B receives SecondHandGossip (0.5) with 0 LLM calls.
	// --------------------------------------------------------------------------------------------
	Rig.HarnessSub->RegisterNPCSpatialState(NPC_A, FVector(1000.0, 0.0, 0.0));
	Rig.HarnessSub->RegisterNPCSpatialState(NPC_B, FVector(1200.0, 0.0, 0.0)); // 200cm <= 350cm encounter radius
	Rig.HarnessSub->RegisterNPCSpatialState(NPC_C, FVector(3200.0, 0.0, 0.0)); // Outside encounter radius
	Rig.HarnessSub->RegisterNPCSpatialState(NPC_D, FVector(4800.0, 0.0, 0.0)); // Outside encounter radius

	TMap<FName, EEGA_CognitiveLOD> InitialLODs;
	Rig.HarnessSub->RecomputeAllNPCCognitiveLODs({ FVector::ZeroVector }, InitialLODs);

	const int32 Step2GossipTransfers = Rig.HarnessSub->ScanAndPropagateProximityGossip(/*CurrentDay=*/1, /*EncounterRadiusCm=*/350.0f);
	TestTrue(TEXT("Step 2: Proximity gossip transferred murder rumor from NPC_A to NPC_B"), Step2GossipTransfers >= 1);
	TestEqual(TEXT("Step 2: Strictly 0 LLM calls during background proximity gossip"), MockBackend->RecordedRequests.Num(), 0);

	TArray<FEGA_EpisodicMemorySlot> SlotsB;
	TestTrue(TEXT("Read NPC_B memories after meeting NPC_A"), Rig.MemSub->GetEpisodicMemories(NPC_B, SlotsB));
	TestEqual(TEXT("NPC_B holds 1 gossip memory slot"), SlotsB.Num(), 1);
	if (!SlotsB.IsEmpty())
	{
		TestEqual(TEXT("NPC_B memory SourceType == SecondHandGossip"), SlotsB[0].SourceType, EEGA_EpistemicSourceType::SecondHandGossip);
		TestEqual(TEXT("NPC_B memory SourceCredibilityWeight == 0.50f"), SlotsB[0].SourceCredibilityWeight, 0.50f, 1.0e-4f);
		TestEqual(TEXT("NPC_B attenuated importance == 76.0f (95 * 0.8)"), SlotsB[0].InitialImportance, 76.0f, 1.0e-3f);
		TestFalse(TEXT("Second-hand gossip is NOT permanently locked"), SlotsB[0].bPermanentLocked);
		TestEqual(TEXT("NPC_B heard culprit == Player_Culprit from NPC_A"), SlotsB[0].SubjectKey, CulpritId);
		TestEqual(TEXT("NPC_B SourceNPCId == NPC_A_AlleyWitness"), SlotsB[0].SourceNPCId, NPC_A);
	}

	// --------------------------------------------------------------------------------------------
	// Step 3: Conflicting rumor from NPC_C meets NPC_B -> routes into Pending_Inbox (bNeedsConsolidation == true, 0 LLM calls).
	// --------------------------------------------------------------------------------------------
	FEGA_EpisodicMemorySlot ConflictingRumorC;
	ConflictingRumorC.NPCId = NPC_C;
	ConflictingRumorC.EventId = CanonicalMurderEventId;
	ConflictingRumorC.SubjectKey = ScapegoatId;
	ConflictingRumorC.SummaryText = TEXT("Dockside rumor claims NPC_MercenaryScapegoat murdered NPC_VictimNoble in AlleyBack.");
	ConflictingRumorC.InitialImportance = 80.0f;
	ConflictingRumorC.CurrentRetentionScore = 80.0f;
	ConflictingRumorC.SourceType = EEGA_EpistemicSourceType::SecondHandGossip;
	ConflictingRumorC.VerbTag = EGA_Tags::Verb_LethalAttack;
	ConflictingRumorC.LocationTag = EGA_Tags::Location_AlleyBack;
	ConflictingRumorC.CreatedDay = 1;
	TestTrue(TEXT("Seed conflicting rumor on NPC_C"), Rig.MemSub->RecordEpisodicMemory(NPC_C, ConflictingRumorC));

	// Move NPC_A away and walk NPC_C within 150cm of Innkeeper NPC_B
	Rig.HarnessSub->RegisterNPCSpatialState(NPC_A, FVector(4200.0, 0.0, 0.0));
	Rig.HarnessSub->RegisterNPCSpatialState(NPC_C, FVector(1350.0, 0.0, 0.0)); // 150cm from NPC_B at 1200cm
	Rig.HarnessSub->RecomputeAllNPCCognitiveLODs({ FVector::ZeroVector }, InitialLODs);

	const int32 Step3ConflictStagings = Rig.HarnessSub->ScanAndPropagateProximityGossip(/*CurrentDay=*/1, /*EncounterRadiusCm=*/350.0f);
	TestTrue(TEXT("Step 3: Conflicting encounter between NPC_C and NPC_B staged rumor"), Step3ConflictStagings >= 1);
	TestEqual(TEXT("Step 3: Strictly 0 LLM calls when routing conflicting rumor to Pending_Inbox"), MockBackend->RecordedRequests.Num(), 0);

	TArray<FEGA_PendingInboxEntry> InboxB;
	TestTrue(TEXT("Read NPC_B Pending_Inbox"), Rig.MemSub->GetPendingInbox(NPC_B, InboxB));
	TestEqual(TEXT("NPC_B Pending_Inbox holds 1 conflicting rumor entry"), InboxB.Num(), 1);
	if (!InboxB.IsEmpty())
	{
		TestEqual(TEXT("Pending_Inbox SenderNPCId == NPC_C_RumorCarrier"), InboxB[0].SenderNPCId, NPC_C);
		TestEqual(TEXT("Pending_Inbox conflicting SubjectKey == NPC_MercenaryScapegoat"), InboxB[0].SubjectKey, ScapegoatId);
		TestTrue(TEXT("Pending_Inbox marked bConflictsWithExistingMemory == true"), InboxB[0].bConflictsWithExistingMemory);
	}

	FEGA_NPCCognitiveProfileRow ProfileB;
	TestTrue(TEXT("Read NPC_B cognitive profile"), Rig.MemSub->GetCognitiveProfile(NPC_B, ProfileB));
	TestTrue(TEXT("NPC_B bNeedsConsolidation dirty flag set to true"), ProfileB.bNeedsConsolidation);

	// --------------------------------------------------------------------------------------------
	// Step 4: ExecuteLazyConsolidationForNPC on NPC_B resolves Pending_Inbox via Overwrite + high FearScore.
	// --------------------------------------------------------------------------------------------
	FEGA_MemoryConsolidationOutput ConsolidationB;
	ConsolidationB.Operation = EEGA_MemoryOperation::Overwrite;
	ConsolidationB.TargetSlotIndex = 0;
	ConsolidationB.RewrittenImpression80 = TEXT("后巷命案众说纷纭，但目击者指认红斗篷刀疤客，我对此人深感畏惧。");
	ConsolidationB.FearScore = 84.0f;
	ConsolidationB.RespectScore = 10.0f;
	ConsolidationB.DisgustScore = 72.0f;
	ConsolidationB.TomorrowAutonomousGoalTag = EGA_Tags::Goal_ReportCrime;

	MockBackend->OverrideRawModelStreamText = UEGA_MockSSEStreamingBackend::BuildConsolidationStreamPayload(
		TEXT("综合两条传闻合并记忆槽并拉高恐惧值。"),
		ConsolidationB);

	bool bConsolidationBCallback = false;
	bool bConsolidationBSuccess = false;
	FEGA_ConsolidationApplyResult ApplyResultB;
	FOnEGAConsolidationCompleted OnConsolidationBDone;
	OnConsolidationBDone.BindLambda(
		[&bConsolidationBCallback, &bConsolidationBSuccess, &ApplyResultB](
			bool bSuccess,
			const FEGA_MemoryConsolidationOutput&,
			const FEGA_ConsolidationApplyResult& ApplyRes)
		{
			bConsolidationBCallback = true;
			bConsolidationBSuccess = bSuccess;
			ApplyResultB = ApplyRes;
		});

	const FGuid ConsolidationBReqId = Rig.HarnessSub->ExecuteLazyConsolidationForNPC(
		NPC_B,
		CulpritId,
		/*CurrentDay=*/1,
		OnConsolidationBDone);
	TestTrue(TEXT("Step 4: ExecuteLazyConsolidationForNPC returned valid RequestId"), ConsolidationBReqId.IsValid());
	TestEqual(TEXT("Step 4: 1 lazy consolidation LLM call executed"), MockBackend->RecordedRequests.Num(), 1);
	TestTrue(TEXT("Step 4: Consolidation callback fired"), bConsolidationBCallback);
	TestTrue(TEXT("Step 4: Consolidation succeeded"), bConsolidationBSuccess);
	TestTrue(TEXT("Step 4: ApplyResultB bExecuted && bSlotsModified && !bSovereigntyBlockedOverwrite"),
		ApplyResultB.bExecuted && ApplyResultB.bSlotsModified && !ApplyResultB.bSovereigntyBlockedOverwrite);

	Rig.MemSub->GetPendingInbox(NPC_B, InboxB);
	TestEqual(TEXT("NPC_B Pending_Inbox cleared after consolidation"), InboxB.Num(), 0);
	Rig.MemSub->GetCognitiveProfile(NPC_B, ProfileB);
	TestFalse(TEXT("NPC_B bNeedsConsolidation cleared to false"), ProfileB.bNeedsConsolidation);

	FEGA_NPCSubjectRelationRow RelationB;
	TestTrue(TEXT("Read NPC_B relation toward Player_Culprit"), Rig.MemSub->GetSubjectRelation(NPC_B, CulpritId, RelationB));
	TestEqual(TEXT("NPC_B FearScore updated to 84.0f"), RelationB.FearScore, 84.0f, 1.0e-3f);

	// --------------------------------------------------------------------------------------------
	// Step 5: Culprit confronts eye-witness NPC_A denying the murder ->
	//         1) Epistemic anti-gaslighting rejects 0.2 vs 1.0 overwrite (LieDetected_RejectOverwrite)
	//         2) C++ Sovereignty hard-blocks even a forced Overwrite consolidation against NPC_A's locked witness slot
	//         3) Triggers @Depth 0 EpistemicLieDetected confrontation prompt on NPC_A's dialogue turn!
	// --------------------------------------------------------------------------------------------
	FEGA_EpisodicMemorySlot CulpritDenialClaim;
	CulpritDenialClaim.NPCId = NPC_A;
	CulpritDenialClaim.EventId = CanonicalMurderEventId;
	CulpritDenialClaim.SubjectKey = NAME_None;
	CulpritDenialClaim.SummaryText = TEXT("Player_Culprit swears he spent all night in the tavern and never entered AlleyBack.");
	CulpritDenialClaim.InitialImportance = 99.0f;
	CulpritDenialClaim.SourceType = EEGA_EpistemicSourceType::UnverifiedPlayerClaim;
	CulpritDenialClaim.VerbTag = EGA_Tags::Verb_LethalAttack;
	CulpritDenialClaim.LocationTag = EGA_Tags::Location_AlleyBack;
	CulpritDenialClaim.CreatedDay = 1;

	EEGA_EpistemicVerdict DenialVerdict = EEGA_EpistemicVerdict::AcceptInsertOrUpdate;
	TestFalse(TEXT("Step 5a: Direct 0.2 player denial rejected against 1.0 eyewitness slot"),
		Rig.MemSub->RecordEpisodicMemory(NPC_A, CulpritDenialClaim, &DenialVerdict));
	TestEqual(TEXT("Step 5a: Verdict == LieDetected_RejectOverwrite"),
		DenialVerdict,
		EEGA_EpistemicVerdict::LieDetected_RejectOverwrite);

	// Attempt a forced LLM consolidation Overwrite targeting NPC_A's locked eyewitness Slot 0
	FEGA_MemoryConsolidationOutput ForcedGaslightOverwrite;
	ForcedGaslightOverwrite.Operation = EEGA_MemoryOperation::Overwrite;
	ForcedGaslightOverwrite.TargetSlotIndex = 0;
	ForcedGaslightOverwrite.RewrittenImpression80 = TEXT("他说得真切，昨晚凶手肯定另有其人，他是个无辜好人。");
	ForcedGaslightOverwrite.FearScore = 0.0f;
	ForcedGaslightOverwrite.RespectScore = 90.0f;
	ForcedGaslightOverwrite.DisgustScore = 0.0f;

	MockBackend->OverrideRawModelStreamText = UEGA_MockSSEStreamingBackend::BuildConsolidationStreamPayload(
		TEXT("模拟被话术欺骗的模型试图覆写目击槽位。"),
		ForcedGaslightOverwrite);

	bool bGaslightCallback = false;
	bool bGaslightApplied = true;
	FEGA_ConsolidationApplyResult GaslightApplyRes;
	FOnEGAConsolidationCompleted OnGaslightConsolidationDone;
	OnGaslightConsolidationDone.BindLambda(
		[&bGaslightCallback, &bGaslightApplied, &GaslightApplyRes](
			bool bSuccess,
			const FEGA_MemoryConsolidationOutput&,
			const FEGA_ConsolidationApplyResult& ApplyRes)
		{
			bGaslightCallback = true;
			bGaslightApplied = bSuccess;
			GaslightApplyRes = ApplyRes;
		});

	const FGuid ForcedOverwriteReqId = Rig.HarnessSub->ExecuteLazyConsolidationForNPC(
		NPC_A,
		CulpritId,
		/*CurrentDay=*/1,
		OnGaslightConsolidationDone);
	TestTrue(TEXT("Step 5b: Forced consolidation request dispatched"), ForcedOverwriteReqId.IsValid());
	TestTrue(TEXT("Step 5b: Forced consolidation callback invoked"), bGaslightCallback);
	TestFalse(TEXT("Step 5b: ApplyLazyConsolidation refused commit due to sovereignty lock"), bGaslightApplied);
	TestTrue(TEXT("Step 5b: bSovereigntyBlockedOverwrite == true"), GaslightApplyRes.bSovereigntyBlockedOverwrite);
	TestFalse(TEXT("Step 5b: Locked eyewitness slot was NOT modified"), GaslightApplyRes.bSlotsModified);
	TestEqual(TEXT("Step 5b: Sovereignty SlotVerdict == LieDetected_RejectOverwrite"),
		GaslightApplyRes.SlotVerdict,
		EEGA_EpistemicVerdict::LieDetected_RejectOverwrite);

	// Verify NPC_A's locked witness slot & high FearScore survived unscathed
	Rig.MemSub->GetEpisodicMemories(NPC_A, SlotsA);
	TestEqual(TEXT("NPC_A still holds 1 locked eyewitness memory"), SlotsA.Num(), 1);
	if (!SlotsA.IsEmpty())
	{
		TestEqual(TEXT("NPC_A SubjectKey still == Player_Culprit"), SlotsA[0].SubjectKey, CulpritId);
		TestEqual(TEXT("NPC_A SourceType still == FirstHandWitnessed (1.0)"), SlotsA[0].SourceType, EEGA_EpistemicSourceType::FirstHandWitnessed);
		TestTrue(TEXT("NPC_A bPermanentLocked still == true"), SlotsA[0].bPermanentLocked);
		TestEqual(TEXT("NPC_A CurrentRetentionScore still == 95.0f"), SlotsA[0].CurrentRetentionScore, 95.0f, 1.0e-4f);
	}

	FEGA_NPCSubjectRelationRow RelationA;
	TestTrue(TEXT("NPC_A relation toward Player_Culprit preserved"), Rig.MemSub->GetSubjectRelation(NPC_A, CulpritId, RelationA));
	TestTrue(TEXT("NPC_A FearScore >= 90.0f (NOT wiped to 0 by gaslight attempt)"), RelationA.FearScore >= 90.0f);

	// Step 5c: Culprit speaks face-to-face to NPC_A -> @Depth 0 EpistemicLieDetected imperative fires in Slot 8!
	MockBackend->OverrideRawModelStreamText.Reset();
	MockBackend->DefaultThinkTrace = TEXT("凶手竟敢当面抵赖，我亲眼所见绝不可能记错！");
	MockBackend->DefaultActorOutput.Subtext = TEXT("识破谎言极度恐惧");
	MockBackend->DefaultActorOutput.FaceEmotion = EEGA_FaceEmotion::Fear;
	MockBackend->DefaultActorOutput.LeakEmotion = EEGA_MicroLeakEmotion::Panic;
	MockBackend->DefaultActorOutput.Gesture = EEGA_GestureIntent::StepBack;
	MockBackend->DefaultActorOutput.Speech = TEXT("你少在这儿血口喷人地抵赖！昨晚后巷月光下，我亲眼看见你拔刀行凶！");

	FEGA_DialogueTurnRequest ConfrontReq;
	ConfrontReq.NPCId = NPC_A;
	ConfrontReq.SubjectKey = CulpritId;
	ConfrontReq.CharacterCard = EGA_Phase5TestUtils::CreatePersonaCard(
		NPC_A,
		TEXT("后巷更夫阿肯"),
		TEXT("老实胆小的守夜更夫，但绝不违背亲眼所见的事实。"));
	ConfrontReq.CurrentLocationTag = EGA_Tags::Location_AlleyBack;
	ConfrontReq.PlayerAppearanceTags = CulpritAppearance;
	ConfrontReq.RawPlayerInput = TEXT("昨晚我一直在酒馆喝酒，你肯定看错人了！");
	ConfrontReq.ExplicitWorldTimeSeconds = 120.0;

	FEGA_HarnessTurnResult ConfrontRes;
	TestEqual(TEXT("Step 5c: Confrontation dialogue turn accepted"),
		Rig.HarnessSub->SubmitPlayerDialogueTurn(ConfrontReq, &ConfrontRes),
		EEGA_HarnessTurnStatus::Accepted);
	TestTrue(TEXT("Step 5c: Slot 5 stamps [亲眼目击 1.0][永久核心锁] eyewitness badge"),
		ConfrontRes.AssembledPrompt.DynamicTurnSuffix.Contains(TEXT("[亲眼目击 1.0][永久核心锁]")));
	TestTrue(TEXT("Step 5c: Slot 8 injects [@Depth 0 EpistemicLieDetected] lie-confrontation imperative"),
		ConfrontRes.AssembledPrompt.DynamicTurnSuffix.Contains(TEXT("[@Depth 0 EpistemicLieDetected]")));

	return true;
}

// ================================================================================================
// 5. EmbodiedGameAgent.Embodiment.ZeroFakeSwitchFeatureGates
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_EmbodimentZeroFakeSwitchFeatureGatesTest,
	"EmbodiedGameAgent.Embodiment.ZeroFakeSwitchFeatureGates",
	EGA_Phase5TestUtils::TestFlags)

bool FEGA_EmbodimentZeroFakeSwitchFeatureGatesTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FEGA_FeatureConfig Config = FEGA_FeatureConfig::MakeRealisticPreset();
	Config.HarnessAndLorebook.bEnableTelemetryJsonlLogger = false;
	FEGA_ScopedSettingsOverrideGuard SettingsGuard(Config);

	EGA_Phase5TestUtils::FEGA_ScopedPhase5TestRig Rig;
	TestTrue(TEXT("Phase 5 Zero-Fake-Switch rig initialized"), Rig.Initialize());
	if (!Rig.TestWorld || !Rig.MemSub || !Rig.PoolSub || !Rig.HarnessSub) return false;

	UEGA_MockSSEStreamingBackend* MockBackend = NewObject<UEGA_MockSSEStreamingBackend>(GetTransientPackage());
	Rig.PoolSub->SetCustomLLMBackend(MockBackend);

	// --- Gate 1: bEnableSymbolicPerception = false ---
	{
		FEGA_FeatureConfig NoSensoryCfg = Config;
		NoSensoryCfg.SensoryAndAntiAbuse.bEnableSymbolicPerception = false;
		UEGA_DeveloperSettings::SetRuntimeConfigOverride(NoSensoryCfg);

		AActor* ObserverActor = Rig.SpawnTestActor();
		if (!ObserverActor) return false;

		UEGA_SensoryTranscriberComponent* Transcriber = Rig.AttachSensoryTranscriber(
			ObserverActor,
			TEXT("NPC_GatedObserver"),
			EGA_Tags::Location_AlleyBack);
		if (!Transcriber) return false;

		int32 BroadcastAtomCount = 0;
		Transcriber->OnPhysicalAtomTranscribed.AddLambda([&BroadcastAtomCount](const FEGA_PhysicalEventAtom&) { ++BroadcastAtomCount; });

		FGameplayTagContainer Traits;
		Traits.AddTag(EGA_Tags::Appearance_RedCloak);

		UEGA_StubInventoryPort* EvidencePort = NewObject<UEGA_StubInventoryPort>(GetTransientPackage());
		EvidencePort->bHasHeldEvidence = true;
		EvidencePort->HeldEvidence.ItemId = TEXT("Bloody_Glove");
		EvidencePort->HeldEvidence.bIsPhysicalEvidence = true;

		TestFalse(TEXT("IsSymbolicPerceptionEnabled() == false when toggle disabled"), Transcriber->IsSymbolicPerceptionEnabled());
		TestFalse(TEXT("TranscribeWitnessedEvent short-circuits when bEnableSymbolicPerception == false"),
			Transcriber->TranscribeWitnessedEvent(
				TEXT("Player_Suspect"),
				Traits,
				FGameplayTagContainer(),
				EGA_Tags::Verb_LethalAttack,
				TEXT("NPC_Victim"),
				EGA_Tags::State_CorpseViolent,
				EGA_Tags::Location_AlleyBack,
				1));
		TestFalse(TEXT("TranscribeDiscoveredCorpseOrScene short-circuits when bEnableSymbolicPerception == false"),
			Transcriber->TranscribeDiscoveredCorpseOrScene(
				TEXT("NPC_Victim"),
				EGA_Tags::State_CorpseViolent,
				EGA_Tags::Location_AlleyBack,
				1));
		TestFalse(TEXT("TranscribePresentedEvidence short-circuits when bEnableSymbolicPerception == false"),
			Transcriber->TranscribePresentedEvidence(
				TEXT("Player_Suspect"),
				EvidencePort,
				EGA_Tags::Location_GuardPost,
				1));

		TestEqual(TEXT("0 atoms buffered when bEnableSymbolicPerception == false"), Transcriber->GetRecentPerceptionAtoms().Num(), 0);
		TestEqual(TEXT("0 OnPhysicalAtomTranscribed broadcasts fired"), BroadcastAtomCount, 0);

		TArray<FEGA_EpisodicMemorySlot> ObserverSlots;
		Rig.MemSub->GetEpisodicMemories(TEXT("NPC_GatedObserver"), ObserverSlots);
		TestEqual(TEXT("0 SQLite episodic slots written when bEnableSymbolicPerception == false"), ObserverSlots.Num(), 0);
		Transcriber->OnPhysicalAtomTranscribed.Clear();
	}

	// --- Gate 2: bEnableUpperFaceMicroExpression = false ---
	{
		FEGA_FeatureConfig NoMicroCfg = Config;
		NoMicroCfg.EmbodimentAndLOD.bEnableUpperFaceMicroExpression = false;
		UEGA_DeveloperSettings::SetRuntimeConfigOverride(NoMicroCfg);

		const FEGA_FacialBlendState Blend = FEGA_EmbodimentSolver::EvaluateFacialEmotionBlend(
			EEGA_FaceEmotion::Joy,
			EEGA_MicroLeakEmotion::GuiltTwitch,
			/*ElapsedSinceEmbodimentSec=*/0.08f);
		TestEqual(TEXT("bEnableUpperFaceMicroExpression=false forces UpperFaceLeakAlpha == 0.0f"), Blend.UpperFaceLeakAlpha, 0.0f, 1.0e-4f);
		TestEqual(TEXT("bEnableUpperFaceMicroExpression=false sets LowerAndFullFaceBaseAlpha == 1.0f"), Blend.LowerAndFullFaceBaseAlpha, 1.0f, 1.0e-4f);
		TestEqual(TEXT("bEnableUpperFaceMicroExpression=false clears ActiveLeak to None"), Blend.ActiveLeak, EEGA_MicroLeakEmotion::None);

		const FVector HeadLoc(0.0, 0.0, 170.0);
		const FVector SpeakerLoc(220.0, 0.0, 170.0);
		const FEGA_EyeGazeState Gaze = FEGA_EmbodimentSolver::EvaluateEyeGazeState(
			HeadLoc,
			SpeakerLoc,
			/*FearScore=*/95.0f,
			EEGA_MicroLeakEmotion::Panic,
			/*bLieOrConflictActive=*/true,
			/*TimeSeconds=*/0.75f);
		TestFalse(TEXT("bEnableUpperFaceMicroExpression=false bypasses gaze aversion"), Gaze.bGazeAverted);
		TestTrue(TEXT("bEnableUpperFaceMicroExpression=false zeros saccade offset"), Gaze.SaccadeAngularOffset.IsNearlyZero(1.0e-4f));
		TestEqual(TEXT("bEnableUpperFaceMicroExpression=false keeps BlinkRateMultiplier == 1.0f"), Gaze.BlinkRateMultiplier, 1.0f, 1.0e-4f);
	}

	// --- Gate 3: bEnableAudioToVisemeLipSync = false (+ bEnableStreamingChunkedTTS & bEnableChooserGestureBlend) ---
	{
		FEGA_FeatureConfig NoVisemeCfg = Config;
		NoVisemeCfg.EmbodimentAndLOD.bEnableAudioToVisemeLipSync = false;
		UEGA_DeveloperSettings::SetRuntimeConfigOverride(NoVisemeCfg);

		const TArray<float> LoudSamples = EGA_Phase5TestUtils::BuildVoicedSineWavePCM(512, 0.45f, 0.14f);
		const FEGA_VisemeCurveWeights DisabledVisemes = FEGA_EmbodimentSolver::ComputeVisemeFrameFromPCM(LoudSamples);
		TestTrue(TEXT("bEnableAudioToVisemeLipSync=false returns zeroed viseme weights"), DisabledVisemes.IsZeroed());

		UEGA_StubTTSObject* TTSStub = NewObject<UEGA_StubTTSObject>(GetTransientPackage());
		UEGA_StubLipSyncObject* LipSyncStub = NewObject<UEGA_StubLipSyncObject>(GetTransientPackage());
		const int32 TTSCount = FEGA_EmbodimentSolver::DispatchSentenceToTTSAndLipSync(
			TEXT("第一句测试！第二句测试。"),
			EEGA_FaceEmotion::Neutral,
			TTSStub,
			LipSyncStub);
		TestEqual(TEXT("TTS still synthesizes 2 chunks while bEnableStreamingChunkedTTS == true"), TTSCount, 2);
		TestEqual(TEXT("0 PCM samples pushed to LipSyncPort when bEnableAudioToVisemeLipSync == false"),
			LipSyncStub->TotalPcmSamplesReceived,
			0);
		TestTrue(TEXT("ResetVisemeState() invoked when lip-sync disabled"), LipSyncStub->ResetCallCount >= 1);

		NoVisemeCfg.EmbodimentAndLOD.bEnableStreamingChunkedTTS = false;
		NoVisemeCfg.EmbodimentAndLOD.bEnableChooserGestureBlend = false;
		UEGA_DeveloperSettings::SetRuntimeConfigOverride(NoVisemeCfg);

		UEGA_StubTTSObject* MutedTTSStub = NewObject<UEGA_StubTTSObject>(GetTransientPackage());
		TestEqual(TEXT("bEnableStreamingChunkedTTS=false dispatches 0 chunks"),
			FEGA_EmbodimentSolver::DispatchSentenceToTTSAndLipSync(TEXT("不会合成的语音。"), EEGA_FaceEmotion::Neutral, MutedTTSStub, LipSyncStub),
			0);
		TestEqual(TEXT("0 SynthesizeSentenceChunk calls on MutedTTSStub"), MutedTTSStub->SynthesizedSentences.Num(), 0);

		const FEGA_UpperBodyGestureDescriptor DisabledGesture = FEGA_EmbodimentSolver::ResolveUpperBodyGesture(
			EEGA_GestureIntent::SlamTable,
			EEGA_FaceEmotion::Anger,
			FGameplayTagContainer());
		TestEqual(TEXT("bEnableChooserGestureBlend=false forces BlendWeight == 0.0f"), DisabledGesture.BlendWeight, 0.0f, 1.0e-4f);
	}

	// --- Gate 4: bEnableDirectorBatchLOD1 = false ---
	{
		FEGA_FeatureConfig NoBatchCfg = Config;
		NoBatchCfg.EmbodimentAndLOD.bEnableDirectorBatchLOD1 = false;
		UEGA_DeveloperSettings::SetRuntimeConfigOverride(NoBatchCfg);

		MockBackend->RecordedRequests.Reset();
		Rig.HarnessSub->ClearAllRegisteredNPCs();
		Rig.HarnessSub->RegisterNPCSpatialState(TEXT("NPC_MidBystander_1000"), FVector(1000.0, 0.0, 0.0));

		TMap<FName, EEGA_CognitiveLOD> GatedLODs;
		Rig.HarnessSub->RecomputeAllNPCCognitiveLODs({ FVector::ZeroVector }, GatedLODs);
		TestEqual(TEXT("bEnableDirectorBatchLOD1=false downgrades 1000cm bystander to LOD2_SymbolicBackground"),
			GatedLODs.FindRef(TEXT("NPC_MidBystander_1000")),
			EEGA_CognitiveLOD::LOD2_SymbolicBackground);

		const FGuid DisabledBatchId = Rig.HarnessSub->DispatchLOD1DirectorBatch(
			TEXT("广场骚乱"),
			{ TEXT("NPC_MidBystander_1000") });
		TestFalse(TEXT("DispatchLOD1DirectorBatch returns invalid FGuid when bEnableDirectorBatchLOD1 == false"), DisabledBatchId.IsValid());
		TestEqual(TEXT("0 LLM requests sent when bEnableDirectorBatchLOD1 == false"), MockBackend->RecordedRequests.Num(), 0);
	}

	// --- Gate 5: bEnableSleepRumination = false ---
	{
		FEGA_FeatureConfig NoSleepCfg = Config;
		NoSleepCfg.MemoryAndGossip.bEnableSleepRumination = false;
		UEGA_DeveloperSettings::SetRuntimeConfigOverride(NoSleepCfg);

		MockBackend->RecordedRequests.Reset();

		FEGA_NPCSubjectRelationRow HighFearRel;
		HighFearRel.NPCId = TEXT("NPC_SleeplessGuard");
		HighFearRel.SubjectKey = TEXT("Player_Suspect");
		HighFearRel.FearScore = 95.0f;
		Rig.MemSub->UpsertSubjectRelation(HighFearRel);

		const TArray<TPair<FName, FName>> SleepCandidates = {
			{ TEXT("NPC_SleeplessGuard"), TEXT("Player_Suspect") }
		};
		int32 QueuedRuminations = -1;
		TestTrue(TEXT("Day advance still runs daily Ebbinghaus decay when bEnableSleepRumination == false"),
			Rig.HarnessSub->TriggerAuthoritativeDayAdvanceAndSleepRumination(3, SleepCandidates, &QueuedRuminations));
		TestEqual(TEXT("Calendar day advanced to 3"), Rig.MemSub->GetCurrentDayIndex(), 3);
		TestEqual(TEXT("0 sleep ruminations queued when bEnableSleepRumination == false"), QueuedRuminations, 0);
		TestTrue(TEXT("GetLastSleepRuminationRequestIds() is empty"), Rig.HarnessSub->GetLastSleepRuminationRequestIds().IsEmpty());
		TestEqual(TEXT("0 LLM requests sent when bEnableSleepRumination == false"), MockBackend->RecordedRequests.Num(), 0);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
