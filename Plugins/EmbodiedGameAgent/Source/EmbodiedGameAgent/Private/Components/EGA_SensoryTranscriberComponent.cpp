// Copyright Cooker Project. All Rights Reserved.

#include "Components/EGA_SensoryTranscriberComponent.h"

#include "Components/EGA_AgentComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameplayTagAssetInterface.h"
#include "Math/UnrealMathUtility.h"
#include "Settings/EGA_ConfigDataAsset.h"
#include "Settings/EGA_DeveloperSettings.h"
#include "Subsystems/EGA_HarnessWorldSubsystem.h"
#include "Subsystems/EGA_MemorySubsystem.h"
#include "Types/EGA_Tags.h"

namespace EGA_SensoryTranscriberInternal
{
	static const FString AppearancePrefix = TEXT("EGA.Appearance.");
	static const FString StatePrefix = TEXT("EGA.State.");
	static const FString LocationPrefix = TEXT("EGA.Location.");

	static IEGA_AppearancePort* ResolveAppearancePort(const TScriptInterface<IEGA_AppearancePort>& Port)
	{
		if (IEGA_AppearancePort* DirectInterface = Port.GetInterface()) return DirectInterface;
		return Cast<IEGA_AppearancePort>(Port.GetObject());
	}

	static IEGA_InventoryPort* ResolveInventoryPort(const TScriptInterface<IEGA_InventoryPort>& Port)
	{
		if (IEGA_InventoryPort* DirectInterface = Port.GetInterface()) return DirectInterface;
		return Cast<IEGA_InventoryPort>(Port.GetObject());
	}

	static IEGA_TimeWeatherPort* ResolveTimeWeatherPort(const TScriptInterface<IEGA_TimeWeatherPort>& Port)
	{
		if (IEGA_TimeWeatherPort* DirectInterface = Port.GetInterface()) return DirectInterface;
		return Cast<IEGA_TimeWeatherPort>(Port.GetObject());
	}

	static FString ExtractSanitizedLeafToken(const FGameplayTag& Tag, const FString& OptionalPrefix)
	{
		if (!Tag.IsValid()) return TEXT("Unknown");

		FString TagStr = Tag.ToString();
		if (!OptionalPrefix.IsEmpty() && TagStr.StartsWith(OptionalPrefix))
		{
			TagStr.RightChopInline(OptionalPrefix.Len(), EAllowShrinking::No);
		}
		TagStr.ReplaceInline(TEXT("."), TEXT("_"));
		return TagStr;
	}

	static FString BuildSortedAppearanceJoin(const FGameplayTagContainer& AppearanceTags)
	{
		if (AppearanceTags.IsEmpty()) return TEXT("Appearance.Default");

		TArray<FString> SortedTagStrings;
		for (const FGameplayTag& Tag : AppearanceTags)
		{
			if (Tag.IsValid())
			{
				SortedTagStrings.Add(Tag.ToString());
			}
		}
		if (SortedTagStrings.IsEmpty()) return TEXT("Appearance.Default");

		SortedTagStrings.Sort();
		return FString::Join(SortedTagStrings, TEXT("+"));
	}

	static FGameplayTag FindFirstStateTag(const FGameplayTagContainer& Tags)
	{
		for (const FGameplayTag& Tag : Tags)
		{
			if (Tag.IsValid() && Tag.ToString().StartsWith(StatePrefix)) return Tag;
		}
		return FGameplayTag();
	}

	static void AppendAppearanceAndStateTagsFromContainer(
		const FGameplayTagContainer& SourceTags,
		FGameplayTagContainer& OutAppearanceTags,
		FGameplayTagContainer& OutStateTags)
	{
		for (const FGameplayTag& Tag : SourceTags)
		{
			if (!Tag.IsValid()) continue;
			const FString TagStr = Tag.ToString();
			if (TagStr.StartsWith(AppearancePrefix))
			{
				OutAppearanceTags.AddTag(Tag);
			}
			else if (Tag == EGA_Tags::State_Disguised || TagStr.StartsWith(StatePrefix))
			{
				OutStateTags.AddTag(Tag);
			}
		}
	}

	static void AppendKnownNativeActorTags(
		const TArray<FName>& ActorTags,
		FGameplayTagContainer& OutAppearanceTags,
		FGameplayTagContainer& OutStateTags)
	{
		if (ActorTags.IsEmpty()) return;

		if (ActorTags.Contains(EGA_Tags::State_Disguised.GetTag().GetTagName()))
		{
			OutStateTags.AddTag(EGA_Tags::State_Disguised);
		}

		const FGameplayTag KnownAppearanceTags[] = {
			EGA_Tags::Appearance_ScarLeftFace,
			EGA_Tags::Appearance_RedCloak,
			EGA_Tags::Appearance_MaskHood,
			EGA_Tags::Appearance_BloodyArmor,
			EGA_Tags::Appearance_NobleAttire
		};
		for (const FGameplayTag& CandidateTag : KnownAppearanceTags)
		{
			if (ActorTags.Contains(CandidateTag.GetTagName()))
			{
				OutAppearanceTags.AddTag(CandidateTag);
			}
		}
	}
}

UEGA_SensoryTranscriberComponent::UEGA_SensoryTranscriberComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

// ------------------------------------------------------------------------------------------------
// Authority, Zero-Fake-Switch Gates & Identity Helpers
// ------------------------------------------------------------------------------------------------

bool UEGA_SensoryTranscriberComponent::HasSensoryAuthority() const
{
	if (AuthorityOverrideForTesting.IsSet()) return AuthorityOverrideForTesting.GetValue();

	const UWorld* ResolvedWorld = GetWorld();
	if (!ResolvedWorld)
	{
		ResolvedWorld = GetTypedOuter<UWorld>();
	}
	if (ResolvedWorld && ResolvedWorld->GetNetMode() == NM_Client) return false;

	if (const AActor* OwnerActor = GetOwner()) return OwnerActor->HasAuthority();
	return (ResolvedWorld != nullptr) || (GetTypedOuter<UGameInstance>() != nullptr) || MemorySubsystemOverride.IsValid();
}

void UEGA_SensoryTranscriberComponent::SetAuthorityOverrideForTesting(TOptional<bool> InAuthorityOverride)
{
	AuthorityOverrideForTesting = InAuthorityOverride;
}

void UEGA_SensoryTranscriberComponent::SetMemorySubsystemOverride(UEGA_MemorySubsystem* InMemorySubsystem)
{
	MemorySubsystemOverride = InMemorySubsystem;
}

bool UEGA_SensoryTranscriberComponent::IsSymbolicPerceptionEnabled() const
{
	return IsSymbolicPerceptionEnabledForConfig(UEGA_DeveloperSettings::GetActiveConfig());
}

bool UEGA_SensoryTranscriberComponent::IsSymbolicPerceptionEnabledForConfig(const FEGA_FeatureConfig& Config)
{
	return Config.CoreAndTier.bEnableEmergentAgentEngine && Config.SensoryAndAntiAbuse.bEnableSymbolicPerception;
}

bool UEGA_SensoryTranscriberComponent::IsMultimodalAudioInputEnabled() const
{
	return IsMultimodalAudioInputEnabledForConfig(UEGA_DeveloperSettings::GetActiveConfig());
}

bool UEGA_SensoryTranscriberComponent::IsMultimodalAudioInputEnabledForConfig(const FEGA_FeatureConfig& Config)
{
	return Config.CoreAndTier.bEnableEmergentAgentEngine && Config.SensoryAndAntiAbuse.bEnableMultimodalAudioInput;
}

bool UEGA_SensoryTranscriberComponent::IsOnDemandVisionSnapshotEnabled() const
{
	return IsOnDemandVisionSnapshotEnabledForConfig(UEGA_DeveloperSettings::GetActiveConfig());
}

bool UEGA_SensoryTranscriberComponent::IsOnDemandVisionSnapshotEnabledForConfig(const FEGA_FeatureConfig& Config)
{
	return Config.CoreAndTier.bEnableEmergentAgentEngine && Config.SensoryAndAntiAbuse.bEnableOnDemandVisionSnapshot;
}

FName UEGA_SensoryTranscriberComponent::ResolveObserverNPCId() const
{
	if (!ObserverNPCId.IsNone()) return ObserverNPCId;

	if (const AActor* OwnerActor = GetOwner())
	{
		if (const UEGA_AgentComponent* SiblingAgent = OwnerActor->FindComponentByClass<UEGA_AgentComponent>())
		{
			const FName AgentNPCId = SiblingAgent->ResolveEffectiveNPCId();
			if (!AgentNPCId.IsNone()) return AgentNPCId;
		}
		return OwnerActor->GetFName();
	}

	return GetFName();
}

float UEGA_SensoryTranscriberComponent::ComputeDefaultImportanceForVerb(FGameplayTag VerbTag)
{
	if (!VerbTag.IsValid()) return 50.0f;
	if (VerbTag == EGA_Tags::Verb_LethalAttack) return 95.0f;
	if (VerbTag == EGA_Tags::Verb_PresentEvidence) return 90.0f;
	if (VerbTag == EGA_Tags::Verb_NonLethalAttack) return 78.0f;
	if (VerbTag == EGA_Tags::Verb_Steal) return 72.0f;
	if (VerbTag == EGA_Tags::Verb_Lockpick) return 68.0f;
	if (VerbTag == EGA_Tags::Verb_DrawWeapon) return 65.0f;
	if (VerbTag == EGA_Tags::Verb_Gift) return 55.0f;
	if (VerbTag == EGA_Tags::Verb_Sneak) return 45.0f;
	return 60.0f;
}

FString UEGA_SensoryTranscriberComponent::BuildCanonicalEventId(
	FGameplayTag VerbTag,
	FName TargetId,
	FGameplayTag TargetStateTag,
	FGameplayTag LocationTag,
	int32 WorldDayIndex)
{
	const FString TargetToken = TargetId.IsNone() ? TEXT("UnknownTarget") : TargetId.ToString();
	const FString LocationToken = LocationTag.IsValid()
		? EGA_SensoryTranscriberInternal::ExtractSanitizedLeafToken(LocationTag, EGA_SensoryTranscriberInternal::LocationPrefix)
		: TEXT("UnknownLoc");
	const int32 ClampedDay = FMath::Max(1, WorldDayIndex);

	// Unify live witnessed murder and subsequent violent corpse discovery under one canonical incident key for O(1) overlap detection
	if (VerbTag == EGA_Tags::Verb_LethalAttack || TargetStateTag == EGA_Tags::State_CorpseViolent) return FString::Printf(TEXT("FatalIncident_%s_%s_Day%d"), *TargetToken, *LocationToken, ClampedDay);

	const FString VerbToken = VerbTag.IsValid()
		? EGA_SensoryTranscriberInternal::ExtractSanitizedLeafToken(VerbTag, TEXT("EGA.Verb."))
		: (TargetStateTag.IsValid()
			? EGA_SensoryTranscriberInternal::ExtractSanitizedLeafToken(TargetStateTag, EGA_SensoryTranscriberInternal::StatePrefix)
			: TEXT("Scene"));

	return FString::Printf(TEXT("Event_%s_%s_%s_Day%d"), *VerbToken, *TargetToken, *LocationToken, ClampedDay);
}

// ------------------------------------------------------------------------------------------------
// Disguise-Aware Anti-Omniscience Subject Key Resolver (TDD §9.3)
// ------------------------------------------------------------------------------------------------

FName UEGA_SensoryTranscriberComponent::BuildDisguiseSubjectKey(const FGameplayTagContainer& AppearanceTags)
{
	TArray<FString> SortedTraits;
	for (const FGameplayTag& Tag : AppearanceTags)
	{
		if (Tag.IsValid())
		{
			SortedTraits.AddUnique(
				EGA_SensoryTranscriberInternal::ExtractSanitizedLeafToken(
					Tag,
					EGA_SensoryTranscriberInternal::AppearancePrefix));
		}
	}

	if (SortedTraits.IsEmpty()) return FName(TEXT("Disguised_UnknownFigure"));

	SortedTraits.Sort();
	return FName(*FString::Printf(TEXT("Disguised_%s"), *FString::Join(SortedTraits, TEXT("_"))));
}

FEGA_PerceivedSubjectIdentity UEGA_SensoryTranscriberComponent::ResolvePerceivedSubjectIdentity(
	FName TrueSubjectId,
	const FGameplayTagContainer& AppearanceTags,
	const FGameplayTagContainer& TargetStateTags,
	bool bForceDisguised)
{
	FEGA_PerceivedSubjectIdentity Identity;
	for (const FGameplayTag& Tag : AppearanceTags)
	{
		if (Tag.IsValid())
		{
			Identity.ObservableAppearanceTags.AddTag(Tag);
		}
	}

	Identity.AppearanceSignatureKey = EGA_SensoryTranscriberInternal::BuildSortedAppearanceJoin(Identity.ObservableAppearanceTags);

	const bool bHasDisguisedState = TargetStateTags.HasTag(EGA_Tags::State_Disguised);
	const bool bHasConcealingMaskHood = Identity.ObservableAppearanceTags.HasTag(EGA_Tags::Appearance_MaskHood);
	Identity.bIsIdentityConcealed = bForceDisguised || bHasDisguisedState || bHasConcealingMaskHood;

	if (Identity.bIsIdentityConcealed)
	{
		// TDD §9.3 Anti-Omniscience Law: NEVER leak TrueSubjectId when disguised/masked!
		Identity.PerceivedSubjectKey = BuildDisguiseSubjectKey(Identity.ObservableAppearanceTags);
	}
	else
	{
		Identity.PerceivedSubjectKey = TrueSubjectId;
	}

	return Identity;
}

FEGA_PerceivedSubjectIdentity UEGA_SensoryTranscriberComponent::ResolvePerceivedSubjectIdentity(
	FName TrueSubjectId,
	TScriptInterface<IEGA_AppearancePort> AppearancePort,
	const FGameplayTagContainer& AdditionalAppearanceTags,
	const FGameplayTagContainer& TargetStateTags)
{
	FGameplayTagContainer MergedAppearanceTags = AdditionalAppearanceTags;
	bool bPortDisguised = false;

	if (const IEGA_AppearancePort* ResolvedPort = EGA_SensoryTranscriberInternal::ResolveAppearancePort(AppearancePort))
	{
		FGameplayTagContainer PortTags;
		ResolvedPort->GetActiveAppearanceTags(PortTags);
		MergedAppearanceTags.AppendTags(PortTags);
		bPortDisguised = ResolvedPort->IsCurrentlyDisguised();
	}

	return ResolvePerceivedSubjectIdentity(TrueSubjectId, MergedAppearanceTags, TargetStateTags, bPortDisguised);
}

void UEGA_SensoryTranscriberComponent::CollectActorAppearanceAndStateTags(
	const AActor* SubjectActor,
	FGameplayTagContainer& OutAppearanceTags,
	FGameplayTagContainer& OutStateTags,
	bool& bOutPortDisguised,
	bool* OutFoundActorAppearancePort)
{
	bOutPortDisguised = false;
	if (OutFoundActorAppearancePort) *OutFoundActorAppearancePort = false;
	if (!IsValid(SubjectActor)) return;

	if (const IEGA_AppearancePort* ActorPort = Cast<IEGA_AppearancePort>(SubjectActor))
	{
		FGameplayTagContainer PortTags;
		ActorPort->GetActiveAppearanceTags(PortTags);
		OutAppearanceTags.AppendTags(PortTags);
		bOutPortDisguised = bOutPortDisguised || ActorPort->IsCurrentlyDisguised();
		if (OutFoundActorAppearancePort) *OutFoundActorAppearancePort = true;
	}

	if (const IGameplayTagAssetInterface* ActorTagInterface = Cast<IGameplayTagAssetInterface>(SubjectActor))
	{
		FGameplayTagContainer OwnedTags;
		ActorTagInterface->GetOwnedGameplayTags(OwnedTags);
		EGA_SensoryTranscriberInternal::AppendAppearanceAndStateTagsFromContainer(OwnedTags, OutAppearanceTags, OutStateTags);
	}

	EGA_SensoryTranscriberInternal::AppendKnownNativeActorTags(SubjectActor->Tags, OutAppearanceTags, OutStateTags);

	TInlineComponentArray<UActorComponent*> Components;
	SubjectActor->GetComponents(Components);
	for (UActorComponent* Comp : Components)
	{
		if (!IsValid(Comp)) continue;

		if (const IEGA_AppearancePort* CompPort = Cast<IEGA_AppearancePort>(Comp))
		{
			FGameplayTagContainer PortTags;
			CompPort->GetActiveAppearanceTags(PortTags);
			OutAppearanceTags.AppendTags(PortTags);
			bOutPortDisguised = bOutPortDisguised || CompPort->IsCurrentlyDisguised();
			if (OutFoundActorAppearancePort) *OutFoundActorAppearancePort = true;
		}

		if (const IGameplayTagAssetInterface* CompTagInterface = Cast<IGameplayTagAssetInterface>(Comp))
		{
			FGameplayTagContainer CompOwnedTags;
			CompTagInterface->GetOwnedGameplayTags(CompOwnedTags);
			EGA_SensoryTranscriberInternal::AppendAppearanceAndStateTagsFromContainer(CompOwnedTags, OutAppearanceTags, OutStateTags);
		}
	}
}

FEGA_PerceivedSubjectIdentity UEGA_SensoryTranscriberComponent::ResolvePerceivedSubjectIdentityFromActor(
	const AActor* SubjectActor,
	FName FallbackTrueSubjectId,
	const FGameplayTagContainer& AdditionalAppearanceTags,
	const FGameplayTagContainer& TargetStateTags)
{
	const FName ResolvedTrueId = !FallbackTrueSubjectId.IsNone()
		? FallbackTrueSubjectId
		: (IsValid(SubjectActor) ? SubjectActor->GetFName() : NAME_None);

	if (!IsValid(SubjectActor)) return ResolvePerceivedSubjectIdentity(ResolvedTrueId, AdditionalAppearanceTags, TargetStateTags, false);

	FGameplayTagContainer MergedAppearanceTags = AdditionalAppearanceTags;
	FGameplayTagContainer MergedStateTags = TargetStateTags;
	bool bForceDisguised = false;
	CollectActorAppearanceAndStateTags(SubjectActor, MergedAppearanceTags, MergedStateTags, bForceDisguised, nullptr);

	return ResolvePerceivedSubjectIdentity(ResolvedTrueId, MergedAppearanceTags, MergedStateTags, bForceDisguised);
}

// ------------------------------------------------------------------------------------------------
// Authoritative Sensory Transcriptions
// ------------------------------------------------------------------------------------------------

bool UEGA_SensoryTranscriberComponent::TranscribeWitnessedEvent(
	FName TrueInstigatorId,
	const FGameplayTagContainer& InstigatorAppearanceTags,
	const FGameplayTagContainer& InstigatorStateTags,
	FGameplayTag VerbTag,
	FName TargetId,
	FGameplayTag TargetStateTag,
	FGameplayTag LocationTag,
	int32 WorldDayIndex,
	const FString& CustomEventId,
	float OptionalImportanceOverride,
	FEGA_PhysicalEventAtom* OutAtom,
	EEGA_EpistemicVerdict* OutMemoryVerdict)
{
	if (!HasSensoryAuthority() || !IsSymbolicPerceptionEnabled()) return false;
	if (!VerbTag.IsValid()) return false;

	const FEGA_FeatureConfig& Config = UEGA_DeveloperSettings::GetActiveConfig();
	const FEGA_PerceivedSubjectIdentity PerceivedIdentity = ResolvePerceivedSubjectIdentity(
		TrueInstigatorId,
		InstigatorAppearanceTags,
		InstigatorStateTags,
		false);

	const FGameplayTag EffectiveLocationTag = ResolveEffectiveLocationTag(LocationTag);
	const int32 EffectiveDayIndex = ResolveEffectiveDayIndex(WorldDayIndex);

	FEGA_PhysicalEventAtom Atom;
	Atom.InstigatorId = PerceivedIdentity.PerceivedSubjectKey;
	Atom.InstigatorAppearanceTags = PerceivedIdentity.ObservableAppearanceTags;
	Atom.VerbTag = VerbTag;
	Atom.TargetId = TargetId;
	Atom.TargetStateTag = TargetStateTag;
	Atom.LocationTag = EffectiveLocationTag;
	Atom.SourceType = EEGA_EpistemicSourceType::FirstHandWitnessed;
	Atom.WorldTimestampSeconds = ResolveCurrentWorldTimestampSeconds();
	Atom.WorldDayIndex = EffectiveDayIndex;

	PushRecentAtom(Atom);
	if (OutAtom)
	{
		*OutAtom = Atom;
	}
	OnPhysicalAtomTranscribed.Broadcast(Atom);

	const FName ResolvedNPCId = ResolveObserverNPCId();
	const FString EffectiveEventId = CustomEventId.IsEmpty()
		? BuildCanonicalEventId(VerbTag, TargetId, TargetStateTag, EffectiveLocationTag, EffectiveDayIndex)
		: CustomEventId;
	const float EffectiveImportance = (OptionalImportanceOverride >= 0.0f)
		? FMath::Clamp(OptionalImportanceOverride, 0.0f, 100.0f)
		: ComputeDefaultImportanceForVerb(VerbTag);

	const FString WitnessSummary = FString::Printf(
		TEXT("I personally witnessed %s (%s) perform %s on %s at %s on Day %d."),
		Atom.InstigatorId.IsNone() ? TEXT("Unknown") : *Atom.InstigatorId.ToString(),
		*PerceivedIdentity.AppearanceSignatureKey,
		*VerbTag.ToString(),
		TargetId.IsNone() ? TEXT("None") : *TargetId.ToString(),
		EffectiveLocationTag.IsValid() ? *EffectiveLocationTag.ToString() : TEXT("Unknown"),
		EffectiveDayIndex);

	const FEGA_EpisodicMemorySlot CandidateSlot = FEGA_EpisodicMemorySlot::MakeFromPhysicalAtom(
		ResolvedNPCId,
		EffectiveEventId,
		Atom,
		EffectiveImportance,
		WitnessSummary,
		Config.MemoryAndGossip.PermanentLockImportance);

	UEGA_MemorySubsystem* MemSub = ResolveMemorySubsystem();
	if (!MemSub || !MemSub->IsMemorySystemEnabled())
	{
		if (OutMemoryVerdict)
		{
			*OutMemoryVerdict = EEGA_EpistemicVerdict::BypassedByFeatureToggle;
		}
		return true;
	}

	const bool bCommitted = MemSub->RecordEpisodicMemory(ResolvedNPCId, CandidateSlot, OutMemoryVerdict);
	if (bCommitted && VerbTag == EGA_Tags::Verb_LethalAttack && !PerceivedIdentity.PerceivedSubjectKey.IsNone())
	{
		FEGA_NPCSubjectRelationRow SubjectRel;
		if (!MemSub->GetSubjectRelation(ResolvedNPCId, PerceivedIdentity.PerceivedSubjectKey, SubjectRel))
		{
			SubjectRel.NPCId = ResolvedNPCId;
			SubjectRel.SubjectKey = PerceivedIdentity.PerceivedSubjectKey;
		}
		SubjectRel.FearScore = FMath::Max(SubjectRel.FearScore, 90.0f);
		SubjectRel.DisgustScore = FMath::Max(SubjectRel.DisgustScore, 75.0f);
		SubjectRel.IgnoreUntilWorldSeconds = 0.0;
		SubjectRel.ConsecutiveRepeatCount = 0;
		MemSub->UpsertSubjectRelation(SubjectRel);

		// Witnessing a lethal murder supersedes any prior petty anti-spam cold-shoulder across all subjects.
		if (UEGA_HarnessWorldSubsystem* HarnessSub = UEGA_HarnessWorldSubsystem::Get(this))
		{
			HarnessSub->ClearNPCQuarantineState(ResolvedNPCId, NAME_None);
		}
		else
		{
			MemSub->ClearSubjectQuarantine(ResolvedNPCId, NAME_None);
		}
	}
	else if (bCommitted
		&& !PerceivedIdentity.PerceivedSubjectKey.IsNone()
		&& (VerbTag == EGA_Tags::Verb_NonLethalAttack
			|| VerbTag == EGA_Tags::Verb_Steal
			|| VerbTag == EGA_Tags::Verb_DrawWeapon))
	{
		if (UEGA_HarnessWorldSubsystem* HarnessSub = UEGA_HarnessWorldSubsystem::Get(this))
		{
			HarnessSub->ClearNPCQuarantineState(ResolvedNPCId, PerceivedIdentity.PerceivedSubjectKey);
		}
		else
		{
			MemSub->ClearSubjectQuarantine(ResolvedNPCId, PerceivedIdentity.PerceivedSubjectKey);
		}
	}

	return bCommitted;
}

bool UEGA_SensoryTranscriberComponent::TranscribeWitnessedEvent(
	FName TrueInstigatorId,
	TScriptInterface<IEGA_AppearancePort> InstigatorAppearancePort,
	const FGameplayTagContainer& InstigatorStateTags,
	FGameplayTag VerbTag,
	FName TargetId,
	FGameplayTag TargetStateTag,
	FGameplayTag LocationTag,
	int32 WorldDayIndex,
	const FString& CustomEventId,
	float OptionalImportanceOverride,
	FEGA_PhysicalEventAtom* OutAtom,
	EEGA_EpistemicVerdict* OutMemoryVerdict)
{
	FGameplayTagContainer PortAppearanceTags;
	FGameplayTagContainer EffectiveStateTags = InstigatorStateTags;

	if (const IEGA_AppearancePort* ResolvedPort = EGA_SensoryTranscriberInternal::ResolveAppearancePort(InstigatorAppearancePort))
	{
		ResolvedPort->GetActiveAppearanceTags(PortAppearanceTags);
		if (ResolvedPort->IsCurrentlyDisguised())
		{
			EffectiveStateTags.AddTag(EGA_Tags::State_Disguised);
		}
	}

	return TranscribeWitnessedEvent(
		TrueInstigatorId,
		PortAppearanceTags,
		EffectiveStateTags,
		VerbTag,
		TargetId,
		TargetStateTag,
		LocationTag,
		WorldDayIndex,
		CustomEventId,
		OptionalImportanceOverride,
		OutAtom,
		OutMemoryVerdict);
}

bool UEGA_SensoryTranscriberComponent::TranscribeDiscoveredCorpseOrScene(
	FName VictimOrSceneTargetId,
	FGameplayTag DiscoveredStateTag,
	FGameplayTag LocationTag,
	int32 WorldDayIndex,
	const FString& CustomEventId,
	float InitialImportance,
	FEGA_PhysicalEventAtom* OutAtom,
	EEGA_EpistemicVerdict* OutMemoryVerdict)
{
	if (!HasSensoryAuthority() || !IsSymbolicPerceptionEnabled()) return false;
	if (VictimOrSceneTargetId.IsNone() && !DiscoveredStateTag.IsValid()) return false;

	const FEGA_FeatureConfig& Config = UEGA_DeveloperSettings::GetActiveConfig();
	const FGameplayTag EffectiveLocationTag = ResolveEffectiveLocationTag(LocationTag);
	const int32 EffectiveDayIndex = ResolveEffectiveDayIndex(WorldDayIndex);

	// CRITICAL TDD §6.4 ANTI-OMNISCIENCE RULE: Perpetrator is unseen on corpse/scene discovery -> InstigatorId & SubjectKey MUST be NAME_None!
	FEGA_PhysicalEventAtom Atom;
	Atom.InstigatorId = NAME_None;
	Atom.InstigatorAppearanceTags.Reset();
	Atom.VerbTag = (DiscoveredStateTag == EGA_Tags::State_CorpseViolent)
		? EGA_Tags::Verb_LethalAttack.GetTag()
		: FGameplayTag();
	Atom.TargetId = VictimOrSceneTargetId;
	Atom.TargetStateTag = DiscoveredStateTag;
	Atom.LocationTag = EffectiveLocationTag;
	Atom.SourceType = EEGA_EpistemicSourceType::CorpseOrSceneDiscovered;
	Atom.WorldTimestampSeconds = ResolveCurrentWorldTimestampSeconds();
	Atom.WorldDayIndex = EffectiveDayIndex;

	PushRecentAtom(Atom);
	if (OutAtom)
	{
		*OutAtom = Atom;
	}
	OnPhysicalAtomTranscribed.Broadcast(Atom);

	const FName ResolvedNPCId = ResolveObserverNPCId();
	const FString EffectiveEventId = CustomEventId.IsEmpty()
		? BuildCanonicalEventId(Atom.VerbTag, VictimOrSceneTargetId, DiscoveredStateTag, EffectiveLocationTag, EffectiveDayIndex)
		: CustomEventId;
	const float ClampedImportance = FMath::Clamp(InitialImportance, 0.0f, 100.0f);

	const FString SceneSummary = FString::Printf(
		TEXT("I discovered %s (%s) at %s on Day %d, but I did not see who was responsible."),
		VictimOrSceneTargetId.IsNone() ? TEXT("UnknownScene") : *VictimOrSceneTargetId.ToString(),
		DiscoveredStateTag.IsValid() ? *DiscoveredStateTag.ToString() : TEXT("Aftermath"),
		EffectiveLocationTag.IsValid() ? *EffectiveLocationTag.ToString() : TEXT("Unknown"),
		EffectiveDayIndex);

	FEGA_EpisodicMemorySlot CandidateSlot = FEGA_EpisodicMemorySlot::MakeFromPhysicalAtom(
		ResolvedNPCId,
		EffectiveEventId,
		Atom,
		ClampedImportance,
		SceneSummary,
		Config.MemoryAndGossip.PermanentLockImportance);
	CandidateSlot.SubjectKey = NAME_None;
	CandidateSlot.SubjectAppearanceTags.Reset();

	UEGA_MemorySubsystem* MemSub = ResolveMemorySubsystem();
	if (!MemSub || !MemSub->IsMemorySystemEnabled())
	{
		if (OutMemoryVerdict)
		{
			*OutMemoryVerdict = EEGA_EpistemicVerdict::BypassedByFeatureToggle;
		}
		return true;
	}

	const bool bRecorded = MemSub->RecordEpisodicMemory(ResolvedNPCId, CandidateSlot, OutMemoryVerdict);
	if (bRecorded && (DiscoveredStateTag == EGA_Tags::State_CorpseViolent || ClampedImportance >= 80.0f))
	{
		if (UEGA_HarnessWorldSubsystem* HarnessSub = UEGA_HarnessWorldSubsystem::Get(this))
		{
			HarnessSub->ClearNPCQuarantineState(ResolvedNPCId, NAME_None);
		}
		else
		{
			MemSub->ClearSubjectQuarantine(ResolvedNPCId, NAME_None);
		}
	}
	return bRecorded;
}

bool UEGA_SensoryTranscriberComponent::TranscribePresentedEvidence(
	FName PresenterTrueId,
	TScriptInterface<IEGA_InventoryPort> PresenterInventoryPort,
	FGameplayTag LocationTag,
	int32 WorldDayIndex,
	TScriptInterface<IEGA_AppearancePort> OptionalPresenterAppearancePort,
	const FGameplayTagContainer& PresenterStateTags,
	const FString& CustomEventId,
	FEGA_PhysicalEventAtom* OutAtom,
	FEGA_HeldEvidenceDescriptor* OutEvidenceDescriptor,
	EEGA_EpistemicVerdict* OutMemoryVerdict)
{
	if (!HasSensoryAuthority() || !IsSymbolicPerceptionEnabled()) return false;

	const IEGA_InventoryPort* ResolvedInventory = EGA_SensoryTranscriberInternal::ResolveInventoryPort(PresenterInventoryPort);
	if (!ResolvedInventory) return false;

	FEGA_HeldEvidenceDescriptor HeldDesc;
	if (!ResolvedInventory->GetHeldEvidenceDescriptor(HeldDesc) || HeldDesc.ItemId.IsNone()) return false;

	LastPresentedEvidence = HeldDesc;
	bHasPresentedEvidence = true;
	if (OutEvidenceDescriptor)
	{
		*OutEvidenceDescriptor = HeldDesc;
	}

	const FEGA_FeatureConfig& Config = UEGA_DeveloperSettings::GetActiveConfig();
	const FEGA_PerceivedSubjectIdentity PresenterIdentity = ResolvePerceivedSubjectIdentity(
		PresenterTrueId,
		OptionalPresenterAppearancePort,
		FGameplayTagContainer(),
		PresenterStateTags);

	const FGameplayTag EffectiveLocationTag = ResolveEffectiveLocationTag(LocationTag);
	const int32 EffectiveDayIndex = ResolveEffectiveDayIndex(WorldDayIndex);
	const FGameplayTag EvidenceVerbTag = EGA_Tags::Verb_PresentEvidence;
	const FGameplayTag EvidenceStateTag = EGA_SensoryTranscriberInternal::FindFirstStateTag(HeldDesc.EvidenceTags);

	FEGA_PhysicalEventAtom Atom;
	Atom.InstigatorId = PresenterIdentity.PerceivedSubjectKey;
	Atom.InstigatorAppearanceTags = PresenterIdentity.ObservableAppearanceTags;
	Atom.VerbTag = EvidenceVerbTag;
	Atom.TargetId = HeldDesc.ItemId;
	Atom.TargetStateTag = EvidenceStateTag;
	Atom.LocationTag = EffectiveLocationTag;
	Atom.SourceType = HeldDesc.bIsPhysicalEvidence
		? EEGA_EpistemicSourceType::FirstHandWitnessed
		: EEGA_EpistemicSourceType::CorpseOrSceneDiscovered;
	Atom.WorldTimestampSeconds = ResolveCurrentWorldTimestampSeconds();
	Atom.WorldDayIndex = EffectiveDayIndex;

	PushRecentAtom(Atom);
	if (OutAtom)
	{
		*OutAtom = Atom;
	}
	OnPhysicalAtomTranscribed.Broadcast(Atom);

	const FName ResolvedNPCId = ResolveObserverNPCId();
	const FString EffectiveEventId = CustomEventId.IsEmpty()
		? BuildCanonicalEventId(EvidenceVerbTag, HeldDesc.ItemId, EvidenceStateTag, EffectiveLocationTag, EffectiveDayIndex)
		: CustomEventId;
	const float EvidenceImportance = HeldDesc.bIsPhysicalEvidence ? 90.0f : 72.0f;

	const FString EvidenceSummary = FormatLastPresentedEvidenceSummary();
	const FEGA_EpisodicMemorySlot CandidateSlot = FEGA_EpisodicMemorySlot::MakeFromPhysicalAtom(
		ResolvedNPCId,
		EffectiveEventId,
		Atom,
		EvidenceImportance,
		EvidenceSummary,
		Config.MemoryAndGossip.PermanentLockImportance);

	UEGA_MemorySubsystem* MemSub = ResolveMemorySubsystem();
	if (!MemSub || !MemSub->IsMemorySystemEnabled())
	{
		if (OutMemoryVerdict)
		{
			*OutMemoryVerdict = EEGA_EpistemicVerdict::BypassedByFeatureToggle;
		}
		return true;
	}

	const bool bRecordedEvidence = MemSub->RecordEpisodicMemory(ResolvedNPCId, CandidateSlot, OutMemoryVerdict);
	if (HeldDesc.bIsPhysicalEvidence && !PresenterIdentity.PerceivedSubjectKey.IsNone())
	{
		if (UEGA_HarnessWorldSubsystem* HarnessSub = UEGA_HarnessWorldSubsystem::Get(this))
		{
			HarnessSub->ClearNPCQuarantineState(ResolvedNPCId, PresenterIdentity.PerceivedSubjectKey);
		}
		else
		{
			MemSub->ClearSubjectQuarantine(ResolvedNPCId, PresenterIdentity.PerceivedSubjectKey);
		}
	}
	return bRecordedEvidence;
}

// ------------------------------------------------------------------------------------------------
// Recent Perception Buffer & Held Evidence Accessors
// ------------------------------------------------------------------------------------------------

TArray<FEGA_PhysicalEventAtom> UEGA_SensoryTranscriberComponent::FilterPerceptionAtomsByRadius(
	const TArray<FEGA_PhysicalEventAtom>& Atoms,
	float MaxRadiusCm)
{
	const float ClampedRadius = FMath::Max(0.0f, MaxRadiusCm);
	TArray<FEGA_PhysicalEventAtom> Filtered;
	Filtered.Reserve(Atoms.Num());
	for (const FEGA_PhysicalEventAtom& Atom : Atoms)
	{
		if (Atom.DistanceFromObserverCm < 0.0f || Atom.DistanceFromObserverCm <= ClampedRadius)
		{
			Filtered.Add(Atom);
		}
	}
	return Filtered;
}

TArray<FEGA_PhysicalEventAtom> UEGA_SensoryTranscriberComponent::GetRecentPerceptionAtomsWithinConfiguredRadius() const
{
	const float LocalRadiusCm = UEGA_DeveloperSettings::GetActiveConfig().HarnessAndLorebook.LocalSurroundingsRadiusCm;
	TArray<FEGA_PhysicalEventAtom> Filtered = FilterPerceptionAtomsByRadius(RecentPerceptionAtoms, LocalRadiusCm);

	// Expire stale transient weapon-drawn atoms in live play worlds (timestamp > 0) so NPCs never fixate forever
	// after a passerby sheathed their weapon, while preserving deterministic timestamp=0 headless unit tests.
	const double NowSeconds = ResolveCurrentWorldTimestampSeconds();
	if (NowSeconds > 0.0)
	{
		static constexpr double MaxTransientDrawWeaponAgeSeconds = 45.0;
		Filtered.RemoveAll([NowSeconds](const FEGA_PhysicalEventAtom& Atom)
		{
			return Atom.VerbTag == EGA_Tags::Verb_DrawWeapon
				&& Atom.WorldTimestampSeconds > 0.0
				&& (NowSeconds - Atom.WorldTimestampSeconds) > MaxTransientDrawWeaponAgeSeconds;
		});
	}

	return Filtered;
}

void UEGA_SensoryTranscriberComponent::ClearRecentPerceptionBuffer()
{
	RecentPerceptionAtoms.Reset();
	ClearLastPresentedEvidence();
}

void UEGA_SensoryTranscriberComponent::ClearLastPresentedEvidence()
{
	LastPresentedEvidence = FEGA_HeldEvidenceDescriptor();
	bHasPresentedEvidence = false;
}

FString UEGA_SensoryTranscriberComponent::FormatLastPresentedEvidenceSummary() const
{
	if (!bHasPresentedEvidence || LastPresentedEvidence.ItemId.IsNone()) return FString();

	const FString DisplayStr = LastPresentedEvidence.DisplayName.IsEmpty()
		? LastPresentedEvidence.ItemId.ToString()
		: LastPresentedEvidence.DisplayName.ToString();
	const FString TagsStr = LastPresentedEvidence.EvidenceTags.IsEmpty()
		? TEXT("None")
		: LastPresentedEvidence.EvidenceTags.ToStringSimple();

	return FString::Printf(
		TEXT("[HeldEvidence Item=%s (%s) | PhysicalProof=%s | Tags=%s | Forensics=%s]"),
		*LastPresentedEvidence.ItemId.ToString(),
		*DisplayStr,
		LastPresentedEvidence.bIsPhysicalEvidence ? TEXT("True") : TEXT("False"),
		*TagsStr,
		*LastPresentedEvidence.HiddenMetadataSummary);
}

// ------------------------------------------------------------------------------------------------
// Private Helpers
// ------------------------------------------------------------------------------------------------

UEGA_MemorySubsystem* UEGA_SensoryTranscriberComponent::ResolveMemorySubsystem() const
{
	if (MemorySubsystemOverride.IsValid()) return MemorySubsystemOverride.Get();
	if (UEGA_MemorySubsystem* DirectSub = UEGA_MemorySubsystem::Get(this)) return DirectSub;
	if (const AActor* OwnerActor = GetOwner())
	{
		if (UEGA_MemorySubsystem* OwnerSub = UEGA_MemorySubsystem::Get(OwnerActor)) return OwnerSub;
	}
	if (const UGameInstance* TypedGI = GetTypedOuter<UGameInstance>()) return TypedGI->GetSubsystem<UEGA_MemorySubsystem>();
	if (const UWorld* TypedWorld = GetTypedOuter<UWorld>())
	{
		if (UGameInstance* WorldGI = TypedWorld->GetGameInstance()) return WorldGI->GetSubsystem<UEGA_MemorySubsystem>();
	}
	return nullptr;
}

FGameplayTag UEGA_SensoryTranscriberComponent::ResolveEffectiveLocationTag(FGameplayTag ExplicitLocationTag) const
{
	if (ExplicitLocationTag.IsValid()) return ExplicitLocationTag;
	if (DefaultLocationTag.IsValid()) return DefaultLocationTag;

	if (const AActor* OwnerActor = GetOwner())
	{
		if (const UEGA_AgentComponent* SiblingAgent = OwnerActor->FindComponentByClass<UEGA_AgentComponent>())
		{
			if (SiblingAgent->CurrentLocationTag.IsValid()) return SiblingAgent->CurrentLocationTag;
		}
	}

	return FGameplayTag();
}

int32 UEGA_SensoryTranscriberComponent::ResolveEffectiveDayIndex(int32 ExplicitDayIndex) const
{
	if (ExplicitDayIndex > 0) return ExplicitDayIndex;
	if (const IEGA_TimeWeatherPort* ResolvedTW = EGA_SensoryTranscriberInternal::ResolveTimeWeatherPort(TimeWeatherPort)) return FMath::Max(1, ResolvedTW->GetCurrentDayIndex());
	if (const UEGA_MemorySubsystem* MemSub = ResolveMemorySubsystem()) return FMath::Max(1, MemSub->GetCurrentDayIndex());
	return 1;
}

double UEGA_SensoryTranscriberComponent::ResolveCurrentWorldTimestampSeconds() const
{
	if (const UWorld* World = GetWorld()) return World->GetTimeSeconds();
	if (const UWorld* TypedWorld = GetTypedOuter<UWorld>()) return TypedWorld->GetTimeSeconds();
	return 0.0;
}

void UEGA_SensoryTranscriberComponent::PushRecentAtom(const FEGA_PhysicalEventAtom& Atom)
{
	// Deduplicate rapid repeated observations of the exact same physical event so Slot 6 never floods with copies.
	static constexpr double DedupWindowSeconds = 15.0;
	for (int32 Idx = RecentPerceptionAtoms.Num() - 1; Idx >= 0; --Idx)
	{
		FEGA_PhysicalEventAtom& Existing = RecentPerceptionAtoms[Idx];
		const bool bSameEvent = Existing.InstigatorId == Atom.InstigatorId
			&& Existing.VerbTag == Atom.VerbTag
			&& Existing.TargetId == Atom.TargetId
			&& Existing.LocationTag == Atom.LocationTag
			&& Existing.SourceType == Atom.SourceType;
		const bool bWithinDedupWindow = (Atom.WorldTimestampSeconds <= 0.0 && Existing.WorldTimestampSeconds <= 0.0)
			? (Atom.VerbTag == EGA_Tags::Verb_DrawWeapon)
			: (FMath::Abs(Atom.WorldTimestampSeconds - Existing.WorldTimestampSeconds) <= DedupWindowSeconds);
		if (bSameEvent && bWithinDedupWindow)
		{
			Existing.WorldTimestampSeconds = Atom.WorldTimestampSeconds;
			Existing.DistanceFromObserverCm = Atom.DistanceFromObserverCm;
			return;
		}
	}

	const int32 BoundedCap = FMath::Clamp(MaxRecentPerceptionAtoms, 1, 64);
	while (RecentPerceptionAtoms.Num() >= BoundedCap)
	{
		RecentPerceptionAtoms.RemoveAt(0);
	}
	RecentPerceptionAtoms.Add(Atom);
}
