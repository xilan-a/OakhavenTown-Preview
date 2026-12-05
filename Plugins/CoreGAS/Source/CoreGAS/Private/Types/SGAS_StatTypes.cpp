// Copyright Cooker. All Rights Reserved.

#include "Types/SGAS_StatTypes.h"
#include "Types/CGAS_Tags.h"

DEFINE_LOG_CATEGORY(LogSimGAS);

FSGAS_StatId FSGAS_StatId::FromLegacyEnum(ESGAS_Stat InStat)
{
	switch (InStat)
	{
	case ESGAS_Stat::Hunger:              return FSGAS_StatId(CGAS_Tags::Sim::Stat::Hunger.GetTag());
	case ESGAS_Stat::Thirst:              return FSGAS_StatId(CGAS_Tags::Sim::Stat::Thirst.GetTag());
	case ESGAS_Stat::Fatigue:             return FSGAS_StatId(CGAS_Tags::Sim::Stat::Fatigue.GetTag());
	case ESGAS_Stat::Mood:                return FSGAS_StatId(CGAS_Tags::Sim::Stat::Mood.GetTag());
	case ESGAS_Stat::Hygiene:             return FSGAS_StatId(CGAS_Tags::Sim::Stat::Hygiene.GetTag());
	case ESGAS_Stat::Energy:              return FSGAS_StatId(CGAS_Tags::Sim::Stat::Energy.GetTag());
	case ESGAS_Stat::Sociability:         return FSGAS_StatId(CGAS_Tags::Sim::Stat::Sociability.GetTag());
	case ESGAS_Stat::Money:               return FSGAS_StatId(CGAS_Tags::Sim::Stat::Money.GetTag());
	case ESGAS_Stat::RelationshipPlayer1: return FSGAS_StatId(CGAS_Tags::Sim::Stat::Relationship_Player1.GetTag());
	case ESGAS_Stat::RelationshipPlayer2: return FSGAS_StatId(CGAS_Tags::Sim::Stat::Relationship_Player2.GetTag());
	case ESGAS_Stat::RelationshipPlayer3: return FSGAS_StatId(CGAS_Tags::Sim::Stat::Relationship_Player3.GetTag());
	case ESGAS_Stat::RelationshipPlayer4: return FSGAS_StatId(CGAS_Tags::Sim::Stat::Relationship_Player4.GetTag());
	case ESGAS_Stat::Health:              return FSGAS_StatId(CGAS_Tags::Sim::Stat::Health.GetTag());
	default:                              return FSGAS_StatId();
	}
}

ESGAS_Stat FSGAS_StatId::ToLegacyEnum() const
{
	if (!Tag.IsValid()) return ESGAS_Stat::MAX_STATS;

	if (Tag == CGAS_Tags::Sim::Stat::Hunger.GetTag())               return ESGAS_Stat::Hunger;
	if (Tag == CGAS_Tags::Sim::Stat::Thirst.GetTag())               return ESGAS_Stat::Thirst;
	if (Tag == CGAS_Tags::Sim::Stat::Fatigue.GetTag())              return ESGAS_Stat::Fatigue;
	if (Tag == CGAS_Tags::Sim::Stat::Mood.GetTag())                 return ESGAS_Stat::Mood;
	if (Tag == CGAS_Tags::Sim::Stat::Hygiene.GetTag())              return ESGAS_Stat::Hygiene;
	if (Tag == CGAS_Tags::Sim::Stat::Energy.GetTag())               return ESGAS_Stat::Energy;
	if (Tag == CGAS_Tags::Sim::Stat::Sociability.GetTag())          return ESGAS_Stat::Sociability;
	if (Tag == CGAS_Tags::Sim::Stat::Money.GetTag())                return ESGAS_Stat::Money;
	if (Tag == CGAS_Tags::Sim::Stat::Relationship_Player1.GetTag()) return ESGAS_Stat::RelationshipPlayer1;
	if (Tag == CGAS_Tags::Sim::Stat::Relationship_Player2.GetTag()) return ESGAS_Stat::RelationshipPlayer2;
	if (Tag == CGAS_Tags::Sim::Stat::Relationship_Player3.GetTag()) return ESGAS_Stat::RelationshipPlayer3;
	if (Tag == CGAS_Tags::Sim::Stat::Relationship_Player4.GetTag()) return ESGAS_Stat::RelationshipPlayer4;
	if (Tag == CGAS_Tags::Sim::Stat::Health.GetTag())               return ESGAS_Stat::Health;

	return ESGAS_Stat::MAX_STATS;
}
