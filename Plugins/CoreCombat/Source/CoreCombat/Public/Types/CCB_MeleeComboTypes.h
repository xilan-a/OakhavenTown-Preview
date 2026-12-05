// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "CCB_MeleeComboTypes.generated.h"

class UCCB_AttackDefinition;

/**
 * 近战连招输入类型
 */
UENUM(BlueprintType)
enum class ECCB_MeleeInputType : uint8
{
	None UMETA(DisplayName = "无输入"),
	Light UMETA(DisplayName = "轻击 (Light)"),
	Heavy UMETA(DisplayName = "重击 (Heavy)"),
	Special UMETA(DisplayName = "特殊/体术 (Special)")
};

/**
 * 连招节点 (一段攻击动作的窗口与属性)
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_MeleeComboNode
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Node")
	FName NodeId = NAME_None;

	/** 攻击标识 Tag (必须带 CoreCombat.Attack.Melee 类别约束) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Node", meta = (Categories = "CoreCombat.Attack.Melee"))
	FGameplayTag AttackTag;

	/** 动作总时长 (秒) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Timing", meta = (ClampMin = "0.01", Units = "s"))
	float DurationSeconds = 0.8f;

	/** 允许输入下一段连招的窗口起点 (秒) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Timing", meta = (ClampMin = "0.0", Units = "s"))
	float ComboWindowStart = 0.3f;

	/** 允许输入下一段连招的窗口终点 (秒) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Timing", meta = (ClampMin = "0.0", Units = "s"))
	float ComboWindowEnd = 0.6f;

	/** 最早可被防御/闪避取消或连招跳段的后摇时间点 (秒，0 = 默认使用 ComboWindowEnd) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Timing", meta = (ClampMin = "0.0", Units = "s"))
	float EarlyCancelTime = 0.0f;

	/** 基础伤害值 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Damage")
	float BaseDamage = 35.0f;

	/** 是否支持蓄力 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Damage")
	bool bIsChargeable = false;

	/** 命中每次消耗的武器耐久度 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Durability")
	float DurabilityCostPerHit = 1.0f;

	/** 该段连招对应的攻击定义资产（为空时回退至武器 AttackBindings） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Combo")
	TObjectPtr<UCCB_AttackDefinition> AttackDefinition = nullptr;

	/** 可选蒙太奇分段名（为空时使用攻击模块默认 StartSection） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Combo")
	FName MontageSection = NAME_None;

	/** 该段连招伤害倍率 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Combo", meta=(ClampMin="0.1"))
	float DamageMultiplier = 1.0f;

	/** 该段连招削韧/架势伤害倍率 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Combo", meta=(ClampMin="0.1"))
	float PoiseMultiplier = 1.0f;
};

/**
 * 连招转换边 (连招图中的转移条件)
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_MeleeComboEdge
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Transition")
	FName FromNodeId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Transition")
	FName ToNodeId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Transition")
	ECCB_MeleeInputType RequiredInput = ECCB_MeleeInputType::Light;
};

/**
 * 武器级数据驱动近战连招图 (2-4 段轻/重击连招)
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_MeleeComboGraph
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Combo")
	TArray<FCCB_MeleeComboNode> Nodes;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Combo")
	TArray<FCCB_MeleeComboEdge> Edges;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Combo")
	FName EntryLightNodeId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Combo")
	FName EntryHeavyNodeId = NAME_None;

	const FCCB_MeleeComboNode* FindNode(FName NodeId) const
	{
		if (NodeId.IsNone()) return nullptr;
		for (const FCCB_MeleeComboNode& Node : Nodes)
		{
			if (Node.NodeId == NodeId) return &Node;
		}
		return nullptr;
	}

	bool HasValidGraph() const
	{
		if (Nodes.IsEmpty()) return false;
		if (!EntryLightNodeId.IsNone() && FindNode(EntryLightNodeId) != nullptr) return true;
		if (!EntryHeavyNodeId.IsNone() && FindNode(EntryHeavyNodeId) != nullptr) return true;
		return false;
	}

	FName ResolveEntryNodeId(ECCB_MeleeInputType InputType) const
	{
		if (InputType == ECCB_MeleeInputType::Heavy && !EntryHeavyNodeId.IsNone() && FindNode(EntryHeavyNodeId) != nullptr)
		{
			return EntryHeavyNodeId;
		}
		if (!EntryLightNodeId.IsNone() && FindNode(EntryLightNodeId) != nullptr) return EntryLightNodeId;
		if (!EntryHeavyNodeId.IsNone() && FindNode(EntryHeavyNodeId) != nullptr) return EntryHeavyNodeId;
		return Nodes.IsEmpty() ? NAME_None : Nodes[0].NodeId;
	}
};

/**
 * 连招运行时状态机与输入缓冲
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_MeleeComboRuntimeState
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "State")
	FName CurrentNodeId = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "State")
	float ElapsedTime = 0.0f;

	/** 一格输入缓冲 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Buffer")
	ECCB_MeleeInputType BufferedInput = ECCB_MeleeInputType::None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "State")
	bool bIsAttacking = false;

	/** 当前武器耐久值 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Durability")
	float CurrentDurability = 100.0f;

	/** 是否已彻底磨损失效 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Durability")
	bool bIsBroken = false;
};
