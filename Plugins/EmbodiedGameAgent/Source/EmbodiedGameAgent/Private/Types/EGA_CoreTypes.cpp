// Copyright Cooker Project. All Rights Reserved.

#include "Types/EGA_CoreTypes.h"
#include "Types/EGA_Tags.h"

FString FEGA_NPCVitalNeeds::FormatNeedsCompact() const
{
	return FString::Printf(
		TEXT("Hunger=%.0f%% Energy=%.0f%% Social=%.0f%% Fatigue=%.0f%% Gold=%d"),
		FMath::Clamp(Hunger01, 0.0f, 1.0f) * 100.0f,
		FMath::Clamp(Energy01, 0.0f, 1.0f) * 100.0f,
		FMath::Clamp(Social01, 0.0f, 1.0f) * 100.0f,
		FMath::Clamp(Fatigue01, 0.0f, 1.0f) * 100.0f,
		GoldCoins);
}

FGameplayTag FEGA_MotionStyleHelpers::FaceEmotionToMoodTag(EEGA_FaceEmotion Emotion)
{
	switch (Emotion)
	{
	case EEGA_FaceEmotion::Joy:			return EGA_Tags::AnimStyle_Mood_Joy;
	case EEGA_FaceEmotion::Anger:		return EGA_Tags::AnimStyle_Mood_Anger;
	case EEGA_FaceEmotion::Sadness:		return EGA_Tags::AnimStyle_Mood_Sadness;
	case EEGA_FaceEmotion::Fear:		return EGA_Tags::AnimStyle_Mood_Fear;
	case EEGA_FaceEmotion::Disgust:		return EGA_Tags::AnimStyle_Mood_Disgust;
	case EEGA_FaceEmotion::Surprise:	return EGA_Tags::AnimStyle_Mood_Surprise;
	case EEGA_FaceEmotion::Contempt:	return EGA_Tags::AnimStyle_Mood_Contempt;
	case EEGA_FaceEmotion::Suspicion:	return EGA_Tags::AnimStyle_Mood_Suspicion;
	case EEGA_FaceEmotion::Guilt:		return EGA_Tags::AnimStyle_Mood_Guilt;
	case EEGA_FaceEmotion::Respect:		return EGA_Tags::AnimStyle_Mood_Respect;
	case EEGA_FaceEmotion::Amusement:	return EGA_Tags::AnimStyle_Mood_Amusement;
	case EEGA_FaceEmotion::Neutral:
	default:							return EGA_Tags::AnimStyle_Mood_Neutral;
	}
}

EEGA_VocalFillerKind FEGA_MotionStyleHelpers::ResolveSystem1VocalFiller(EEGA_FaceEmotion ReflexEmotion, float OffenseScore01)
{
	if (OffenseScore01 >= 0.65f) return EEGA_VocalFillerKind::ScoffAnger;
	switch (ReflexEmotion)
	{
	case EEGA_FaceEmotion::Surprise:
	case EEGA_FaceEmotion::Fear:
		return EEGA_VocalFillerKind::GaspSurprise;
	case EEGA_FaceEmotion::Anger:
	case EEGA_FaceEmotion::Disgust:
	case EEGA_FaceEmotion::Contempt:
		return EEGA_VocalFillerKind::ScoffAnger;
	case EEGA_FaceEmotion::Sadness:
		return EEGA_VocalFillerKind::SighSadness;
	case EEGA_FaceEmotion::Guilt:
		return EEGA_VocalFillerKind::CoughGuilt;
	case EEGA_FaceEmotion::Suspicion:
		return EEGA_VocalFillerKind::AlertHuh;
	case EEGA_FaceEmotion::Joy:
	case EEGA_FaceEmotion::Amusement:
		return EEGA_VocalFillerKind::ChuckleJoy;
	case EEGA_FaceEmotion::Respect:
	case EEGA_FaceEmotion::Neutral:
	default:
		return EEGA_VocalFillerKind::ThinkHmm;
	}
}

float FEGA_EpistemicWeights::GetSourceWeight(EEGA_EpistemicSourceType SourceType)
{
	switch (SourceType)
	{
	case EEGA_EpistemicSourceType::FirstHandWitnessed:
		return 1.0f;
	case EEGA_EpistemicSourceType::CorpseOrSceneDiscovered:
		return 0.85f;
	case EEGA_EpistemicSourceType::TrustedOfficialReport:
		return 0.75f;
	case EEGA_EpistemicSourceType::SecondHandGossip:
		return 0.5f;
	case EEGA_EpistemicSourceType::UnverifiedPlayerClaim:
		return 0.2f;
	default:
		return 0.2f;
	}
}

bool FEGA_EpistemicWeights::CanOverwriteSource(EEGA_EpistemicSourceType ExistingSource, EEGA_EpistemicSourceType IncomingSource)
{
	if (ExistingSource == EEGA_EpistemicSourceType::FirstHandWitnessed) return IncomingSource == EEGA_EpistemicSourceType::FirstHandWitnessed;
	return GetSourceWeight(IncomingSource) >= GetSourceWeight(ExistingSource);
}

FString FEGA_PhysicalEventAtom::FormatAtomCompact() const
{
	TArray<FString> AppearanceNames;
	for (const FGameplayTag& Tag : InstigatorAppearanceTags)
	{
		if (Tag.IsValid())
		{
			AppearanceNames.Add(Tag.ToString());
		}
	}
	AppearanceNames.Sort();

	const FString AppearanceStr = AppearanceNames.Num() > 0 ? FString::Join(AppearanceNames, TEXT("+")) : TEXT("None");
	const FString InstigatorStr = InstigatorId.IsNone() ? TEXT("Unknown") : InstigatorId.ToString();
	const FString VerbStr = VerbTag.IsValid() ? VerbTag.ToString() : TEXT("None");
	const FString TargetStr = TargetId.IsNone() ? TEXT("None") : TargetId.ToString();
	const FString StateStr = TargetStateTag.IsValid() ? TargetStateTag.ToString() : TEXT("None");
	const FString LocationStr = LocationTag.IsValid() ? LocationTag.ToString() : TEXT("Unknown");
	const float Weight = FEGA_EpistemicWeights::GetSourceWeight(SourceType);

	return FString::Printf(
		TEXT("[Day=%d|Loc=%s|Src=%.2f|Actor=%s(%s)|Verb=%s|Target=%s(%s)]"),
		WorldDayIndex,
		*LocationStr,
		Weight,
		*InstigatorStr,
		*AppearanceStr,
		*VerbStr,
		*TargetStr,
		*StateStr);
}
