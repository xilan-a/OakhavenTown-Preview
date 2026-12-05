#include "Types/CGAS_Tags.h"

namespace CGAS_Tags
{
	namespace Input
	{
		UE_DEFINE_GAMEPLAY_TAG(LMB, "Input.LMB");
		UE_DEFINE_GAMEPLAY_TAG(RMB, "Input.RMB");
		UE_DEFINE_GAMEPLAY_TAG(Space, "Input.Space");
		UE_DEFINE_GAMEPLAY_TAG(Shift, "Input.Shift");
		UE_DEFINE_GAMEPLAY_TAG(Q, "Input.Q");
		UE_DEFINE_GAMEPLAY_TAG(E, "Input.E");
		UE_DEFINE_GAMEPLAY_TAG(R, "Input.R");
		UE_DEFINE_GAMEPLAY_TAG(F, "Input.F");
	}

	namespace Event
	{
		namespace Damage
		{
			UE_DEFINE_GAMEPLAY_TAG(Received, "Event.Damage.Received");
			UE_DEFINE_GAMEPLAY_TAG(Death, "Event.Damage.Death");
		}
	}

	namespace State
	{
		UE_DEFINE_GAMEPLAY_TAG(Dead, "State.Dead");
		UE_DEFINE_GAMEPLAY_TAG(Invincible, "State.Invincible");
		UE_DEFINE_GAMEPLAY_TAG(Initialized, "CoreGAS.State.Initialized");
	}

	namespace SetByCaller
	{
		UE_DEFINE_GAMEPLAY_TAG(Damage, "SetByCaller.Damage");
		UE_DEFINE_GAMEPLAY_TAG(Healing, "SetByCaller.Healing");
	}

	namespace Attribute
	{
		namespace Vital
		{
			UE_DEFINE_GAMEPLAY_TAG(Health, "Attribute.Vital.Health");
			UE_DEFINE_GAMEPLAY_TAG(MaxHealth, "Attribute.Vital.MaxHealth");
			UE_DEFINE_GAMEPLAY_TAG(Shield, "Attribute.Vital.Shield");
			UE_DEFINE_GAMEPLAY_TAG(MaxShield, "Attribute.Vital.MaxShield");
		}
		namespace Resource
		{
			UE_DEFINE_GAMEPLAY_TAG(Stamina, "Attribute.Resource.Stamina");
			UE_DEFINE_GAMEPLAY_TAG(MaxStamina, "Attribute.Resource.MaxStamina");
			UE_DEFINE_GAMEPLAY_TAG(StaminaRegenRate, "Attribute.Resource.StaminaRegenRate");
		}
		namespace Movement
		{
			UE_DEFINE_GAMEPLAY_TAG(MoveSpeed, "Attribute.Movement.MoveSpeed");
		}
		namespace Combat
		{
			UE_DEFINE_GAMEPLAY_TAG(Armor, "Attribute.Combat.Armor");
			UE_DEFINE_GAMEPLAY_TAG(AttackPower, "Attribute.Combat.AttackPower");
			UE_DEFINE_GAMEPLAY_TAG(CriticalRate, "Attribute.Combat.CriticalRate");
			UE_DEFINE_GAMEPLAY_TAG(CriticalDamageMultiplier, "Attribute.Combat.CriticalDamageMultiplier");
		}
		namespace DailyEnergy
		{
			UE_DEFINE_GAMEPLAY_TAG(DailyEnergy, "Attribute.DailyEnergy.DailyEnergy");
			UE_DEFINE_GAMEPLAY_TAG(MaxDailyEnergy, "Attribute.DailyEnergy.MaxDailyEnergy");
		}
		namespace Survival
		{
			UE_DEFINE_GAMEPLAY_TAG(Temperature, "Attribute.Survival.Temperature");
			UE_DEFINE_GAMEPLAY_TAG(Humidity, "Attribute.Survival.Humidity");
			UE_DEFINE_GAMEPLAY_TAG(Hunger, "Attribute.Survival.Hunger");
			UE_DEFINE_GAMEPLAY_TAG(EffectiveMaxStamina, "Attribute.Survival.EffectiveMaxStamina");
		}
	}

	namespace Sim
	{
		UE_DEFINE_GAMEPLAY_TAG(Root, "Sim");

		namespace Stat
		{
			UE_DEFINE_GAMEPLAY_TAG(Health, "Sim.Stat.Health");
			UE_DEFINE_GAMEPLAY_TAG(Hunger, "Sim.Stat.Hunger");
			UE_DEFINE_GAMEPLAY_TAG(Thirst, "Sim.Stat.Thirst");
			UE_DEFINE_GAMEPLAY_TAG(Fatigue, "Sim.Stat.Fatigue");
			UE_DEFINE_GAMEPLAY_TAG(Mood, "Sim.Stat.Mood");
			UE_DEFINE_GAMEPLAY_TAG(Hygiene, "Sim.Stat.Hygiene");
			UE_DEFINE_GAMEPLAY_TAG(Energy, "Sim.Stat.Energy");
			UE_DEFINE_GAMEPLAY_TAG(Sociability, "Sim.Stat.Sociability");
			UE_DEFINE_GAMEPLAY_TAG(Money, "Sim.Stat.Money");
			UE_DEFINE_GAMEPLAY_TAG(Relationship_Player1, "Sim.Stat.Relationship.Player1");
			UE_DEFINE_GAMEPLAY_TAG(Relationship_Player2, "Sim.Stat.Relationship.Player2");
			UE_DEFINE_GAMEPLAY_TAG(Relationship_Player3, "Sim.Stat.Relationship.Player3");
			UE_DEFINE_GAMEPLAY_TAG(Relationship_Player4, "Sim.Stat.Relationship.Player4");
			UE_DEFINE_GAMEPLAY_TAG(CustomWorkbench, "Sim.Stat.CustomWorkbench");
			UE_DEFINE_GAMEPLAY_TAG(CustomWarmth, "Sim.Stat.CustomWarmth");
			UE_DEFINE_GAMEPLAY_TAG(CustomSanity, "Sim.Stat.CustomSanity");
		}
		namespace State
		{
			UE_DEFINE_GAMEPLAY_TAG(Root, "Sim.State");
			UE_DEFINE_GAMEPLAY_TAG(Hungry, "Sim.State.Hungry");
		}
		namespace Factor
		{
			UE_DEFINE_GAMEPLAY_TAG(Temperature, "Sim.Factor.Temperature");
		}
		namespace Trait
		{
			UE_DEFINE_GAMEPLAY_TAG(Root, "Sim.Trait");
			UE_DEFINE_GAMEPLAY_TAG(Brave, "Sim.Trait.Brave");
			UE_DEFINE_GAMEPLAY_TAG(Friendly, "Sim.Trait.Friendly");
			UE_DEFINE_GAMEPLAY_TAG(Shy, "Sim.Trait.Shy");
		}
		namespace Identity
		{
			UE_DEFINE_GAMEPLAY_TAG(Root, "Sim.Identity");
			UE_DEFINE_GAMEPLAY_TAG(Villager, "Sim.Identity.Villager");
			UE_DEFINE_GAMEPLAY_TAG(Guard, "Sim.Identity.Guard");
			UE_DEFINE_GAMEPLAY_TAG(Merchant, "Sim.Identity.Merchant");
		}
		namespace Ability
		{
			UE_DEFINE_GAMEPLAY_TAG(Root, "Sim.Ability");
		}
		namespace Relation
		{
			UE_DEFINE_GAMEPLAY_TAG(Root, "Sim.Relation");
			UE_DEFINE_GAMEPLAY_TAG(Friend, "Sim.Relation.Friend");
			UE_DEFINE_GAMEPLAY_TAG(Rival, "Sim.Relation.Rival");
			UE_DEFINE_GAMEPLAY_TAG(Enemy, "Sim.Relation.Enemy");
			UE_DEFINE_GAMEPLAY_TAG(Employer, "Sim.Relation.Employer");
			UE_DEFINE_GAMEPLAY_TAG(Debtor, "Sim.Relation.Debtor");
			UE_DEFINE_GAMEPLAY_TAG(Family, "Sim.Relation.Family");
			UE_DEFINE_GAMEPLAY_TAG(WantedCriminal, "Sim.Relation.WantedCriminal");
			UE_DEFINE_GAMEPLAY_TAG(TrustedAlly, "Sim.Relation.TrustedAlly");
		}
	}

	namespace Persistence
	{
		UE_DEFINE_GAMEPLAY_TAG(SaveEffect, "CoreGAS.Persistence.SaveEffect");
	}
}