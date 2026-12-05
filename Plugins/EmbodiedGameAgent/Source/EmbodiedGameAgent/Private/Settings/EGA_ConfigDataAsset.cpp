// Copyright Cooker Project. All Rights Reserved.

#include "Settings/EGA_ConfigDataAsset.h"
#include "UObject/Package.h"

FEGA_FeatureConfig FEGA_FeatureConfig::MakeRealisticPreset()
{
	FEGA_FeatureConfig Preset;
	Preset.CoreAndTier.bEnableEmergentAgentEngine = true;
	Preset.CoreAndTier.bIsolateWorkerThreadAffinity = true;
	Preset.CoreAndTier.ActiveTier = EEGA_HardwareTier::Tier3_CloudEndpoint;
	Preset.CoreAndTier.MaxConcurrentKVSlots = 4;
	Preset.CoreAndTier.MinVRAMHeadroomMB = 1536;

	Preset.SensoryAndAntiAbuse.bEnableSymbolicPerception = true;
	Preset.SensoryAndAntiAbuse.bEnableMultimodalAudioInput = true;
	Preset.SensoryAndAntiAbuse.bEnableOnDemandVisionSnapshot = true;
	Preset.SensoryAndAntiAbuse.bEnableInputEntropyAndLengthGate = true;
	Preset.SensoryAndAntiAbuse.MaxPlayerInputChars = 72;
	Preset.SensoryAndAntiAbuse.bEnableSystem1Classifier = true;
	Preset.SensoryAndAntiAbuse.System1BackendMode = EEGA_System1BackendMode::AutoColabOrLocalRule;
	Preset.SensoryAndAntiAbuse.System1HttpTimeoutMs = 2500.0f;
	Preset.SensoryAndAntiAbuse.bEnablePreTTFTReflexEmbodiment = true;
	Preset.SensoryAndAntiAbuse.bEnableSystem1DynamicSkillMount = true;
	Preset.SensoryAndAntiAbuse.bAllowSpeculativeParallelDispatch = false;
	Preset.SensoryAndAntiAbuse.RepeatIgnoreCount = 3;
	Preset.SensoryAndAntiAbuse.IgnoreCooldownSeconds = 240.0f;

	Preset.HarnessAndLorebook.bEnableDynamicCharacterCard = true;
	Preset.HarnessAndLorebook.bEnablePermissionMaskedLorebook = true;
	Preset.HarnessAndLorebook.bEnableProgressiveSkillMounting = true;
	Preset.HarnessAndLorebook.bEnableTelemetryJsonlLogger = true;
	Preset.HarnessAndLorebook.bEnablePIEDebugMCPHttpPort = false;
	Preset.HarnessAndLorebook.MaxSlidingContextTurns = 5;
	Preset.HarnessAndLorebook.MaxActiveMCPTools = 8;
	Preset.HarnessAndLorebook.LocalSurroundingsRadiusCm = 1500.0f;

	Preset.MemoryAndGossip.bEnableSQLiteWorkingMemory = true;
	Preset.MemoryAndGossip.bEnableZeroComputeGossip = true;
	Preset.MemoryAndGossip.bEnableLazyMemoryConsolidation = true;
	Preset.MemoryAndGossip.bEnableSleepRumination = true;
	Preset.MemoryAndGossip.DailyDecayRate = 4.0f;
	Preset.MemoryAndGossip.MaxSleepRuminationNPCs = 3;

	Preset.MCPAndSovereignty.bEnableInMemoryMCPRouter = true;
	Preset.MCPAndSovereignty.bEnableSovereigntyGate = true;
	Preset.MCPAndSovereignty.bEnforceQuestItemProtection = true;
	Preset.MCPAndSovereignty.MinTradePriceFloorRatio = 0.85f;

	Preset.EmbodimentAndLOD.bEnableStreamingChunkedTTS = true;
	Preset.EmbodimentAndLOD.bEnableAudioToVisemeLipSync = true;
	Preset.EmbodimentAndLOD.bEnableUpperFaceMicroExpression = true;
	Preset.EmbodimentAndLOD.bEnableChooserGestureBlend = true;
	Preset.EmbodimentAndLOD.bEnableDirectorBatchLOD1 = true;

	Preset.CloudEndpoint.bUseStructuredOutputsJsonSchema = true;
	Preset.CloudEndpoint.bAllowEmptyApiKey = true;
	Preset.CloudEndpoint.bInjectNgrokSkipWarningHeader = true;
	Preset.CloudEndpoint.ModelName = TEXT("Qwen/Qwen3.6-35B-A3B");
	Preset.CloudEndpoint.RequestTimeoutSeconds = 45.0f;

	return Preset;
}

FEGA_FeatureConfig FEGA_FeatureConfig::MakeArcadePreset()
{
	FEGA_FeatureConfig Preset;
	Preset.CoreAndTier.bEnableEmergentAgentEngine = true;
	Preset.CoreAndTier.ActiveTier = EEGA_HardwareTier::Tier3_CloudEndpoint;
	Preset.CoreAndTier.MaxConcurrentKVSlots = 3;

	Preset.SensoryAndAntiAbuse.bEnableSymbolicPerception = true;
	Preset.SensoryAndAntiAbuse.bEnableMultimodalAudioInput = false;
	Preset.SensoryAndAntiAbuse.bEnableOnDemandVisionSnapshot = false;
	Preset.SensoryAndAntiAbuse.bEnableInputEntropyAndLengthGate = true;
	Preset.SensoryAndAntiAbuse.MaxPlayerInputChars = 80;
	Preset.SensoryAndAntiAbuse.bEnableSystem1Classifier = true;
	Preset.SensoryAndAntiAbuse.System1BackendMode = EEGA_System1BackendMode::AutoColabOrLocalRule;
	Preset.SensoryAndAntiAbuse.System1HttpTimeoutMs = 2500.0f;
	Preset.SensoryAndAntiAbuse.bEnablePreTTFTReflexEmbodiment = true;
	Preset.SensoryAndAntiAbuse.bEnableSystem1DynamicSkillMount = true;
	Preset.SensoryAndAntiAbuse.bAllowSpeculativeParallelDispatch = false;
	Preset.SensoryAndAntiAbuse.RepeatIgnoreCount = 5;
	Preset.SensoryAndAntiAbuse.IgnoreCooldownSeconds = 45.0f;

	Preset.HarnessAndLorebook.bEnableTelemetryJsonlLogger = false;
	Preset.HarnessAndLorebook.bEnablePIEDebugMCPHttpPort = false;
	Preset.HarnessAndLorebook.MaxSlidingContextTurns = 3;

	Preset.MemoryAndGossip.DailyDecayRate = 10.0f;
	Preset.MemoryAndGossip.MaxSleepRuminationNPCs = 2;

	Preset.MCPAndSovereignty.MinTradePriceFloorRatio = 0.70f;
	Preset.MCPAndSovereignty.MaxSingleGiftQuantity = 25;

	Preset.CloudEndpoint.bUseStructuredOutputsJsonSchema = true;
	Preset.CloudEndpoint.bAllowEmptyApiKey = true;
	Preset.CloudEndpoint.bInjectNgrokSkipWarningHeader = true;
	Preset.CloudEndpoint.ModelName = TEXT("Qwen/Qwen3.6-35B-A3B");
	Preset.CloudEndpoint.RequestTimeoutSeconds = 20.0f;

	return Preset;
}

FEGA_FeatureConfig FEGA_FeatureConfig::MakeMinimalPerformancePreset()
{
	FEGA_FeatureConfig Preset;
	Preset.CoreAndTier.bEnableEmergentAgentEngine = true;
	Preset.CoreAndTier.bIsolateWorkerThreadAffinity = true;
	Preset.CoreAndTier.ActiveTier = EEGA_HardwareTier::Tier1_Local4GB;
	Preset.CoreAndTier.MaxConcurrentKVSlots = 1;
	Preset.CoreAndTier.MinVRAMHeadroomMB = 2048;

	Preset.SensoryAndAntiAbuse.bEnableSymbolicPerception = true;
	Preset.SensoryAndAntiAbuse.bEnableMultimodalAudioInput = false;
	Preset.SensoryAndAntiAbuse.bEnableOnDemandVisionSnapshot = false;
	Preset.SensoryAndAntiAbuse.MaxPlayerInputChars = 60;
	Preset.SensoryAndAntiAbuse.bEnableSystem1Classifier = true;
	Preset.SensoryAndAntiAbuse.System1BackendMode = EEGA_System1BackendMode::LocalHeuristicRule;
	Preset.SensoryAndAntiAbuse.bEnablePreTTFTReflexEmbodiment = false;
	Preset.SensoryAndAntiAbuse.bEnableSystem1DynamicSkillMount = true;
	Preset.SensoryAndAntiAbuse.bAllowSpeculativeParallelDispatch = false;

	Preset.HarnessAndLorebook.bEnableTelemetryJsonlLogger = false;
	Preset.HarnessAndLorebook.bEnablePIEDebugMCPHttpPort = false;
	Preset.HarnessAndLorebook.MaxSlidingContextTurns = 2;
	Preset.HarnessAndLorebook.LocalSurroundingsRadiusCm = 800.0f;

	Preset.MemoryAndGossip.bEnableSleepRumination = false;
	Preset.MemoryAndGossip.MaxSleepRuminationNPCs = 1;

	Preset.EmbodimentAndLOD.bEnableStreamingChunkedTTS = false;
	Preset.EmbodimentAndLOD.bEnableAudioToVisemeLipSync = false;
	Preset.EmbodimentAndLOD.bEnableUpperFaceMicroExpression = false;
	Preset.EmbodimentAndLOD.bEnableChooserGestureBlend = false;
	Preset.EmbodimentAndLOD.bEnableDirectorBatchLOD1 = false;
	Preset.EmbodimentAndLOD.LOD0MaxDistanceCm = 350.0f;
	Preset.EmbodimentAndLOD.LOD1MaxDistanceCm = 900.0f;
	Preset.EmbodimentAndLOD.LOD2MaxDistanceCm = 3000.0f;
	Preset.EmbodimentAndLOD.LOD1TickInterval = 0.30f;
	Preset.EmbodimentAndLOD.LOD2TickInterval = 1.25f;

	Preset.CloudEndpoint.bUseStructuredOutputsJsonSchema = true;
	Preset.CloudEndpoint.bAllowEmptyApiKey = true;
	Preset.CloudEndpoint.bInjectNgrokSkipWarningHeader = true;
	Preset.CloudEndpoint.ModelName = TEXT("Qwen/Qwen3.6-35B-A3B");
	Preset.CloudEndpoint.RequestTimeoutSeconds = 30.0f;

	return Preset;
}

UEGA_ConfigDataAsset* UEGA_ConfigDataAsset::MakeRealisticPreset(UObject* Outer)
{
	UObject* ResolvedOuter = Outer ? Outer : GetTransientPackage();
	UEGA_ConfigDataAsset* Asset = NewObject<UEGA_ConfigDataAsset>(ResolvedOuter);
	Asset->PresetDisplayName = FText::FromString(TEXT("Realistic Flagship Preset"));
	Asset->Config = FEGA_FeatureConfig::MakeRealisticPreset();
	return Asset;
}

UEGA_ConfigDataAsset* UEGA_ConfigDataAsset::MakeArcadePreset(UObject* Outer)
{
	UObject* ResolvedOuter = Outer ? Outer : GetTransientPackage();
	UEGA_ConfigDataAsset* Asset = NewObject<UEGA_ConfigDataAsset>(ResolvedOuter);
	Asset->PresetDisplayName = FText::FromString(TEXT("Arcade Fast-Paced Preset"));
	Asset->Config = FEGA_FeatureConfig::MakeArcadePreset();
	return Asset;
}

UEGA_ConfigDataAsset* UEGA_ConfigDataAsset::MakeMinimalPerformancePreset(UObject* Outer)
{
	UObject* ResolvedOuter = Outer ? Outer : GetTransientPackage();
	UEGA_ConfigDataAsset* Asset = NewObject<UEGA_ConfigDataAsset>(ResolvedOuter);
	Asset->PresetDisplayName = FText::FromString(TEXT("Minimal Performance Preset"));
	Asset->Config = FEGA_FeatureConfig::MakeMinimalPerformancePreset();
	return Asset;
}
