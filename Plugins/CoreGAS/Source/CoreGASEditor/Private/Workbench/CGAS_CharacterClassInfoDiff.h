#pragma once

#include "CoreMinimal.h"
#include "Data/CGAS_CharacterClassInfo.h"
#include "Modules/CGAS_BackendProfile.h"

/** 差异类型 */
enum class ECGAS_DiffType : uint8
{
	Added,
	Removed,
	Modified
};

/** 单条字段差异描述 */
struct FCGAS_DiffEntry
{
	FText Category;
	FText ItemName;
	ECGAS_DiffType Type = ECGAS_DiffType::Modified;
	FText OldValue;
	FText NewValue;

	FCGAS_DiffEntry() = default;
	FCGAS_DiffEntry(const FText& InCat, const FText& InItem, ECGAS_DiffType InType, const FText& InOld, const FText& InNew)
		: Category(InCat), ItemName(InItem), Type(InType), OldValue(InOld), NewValue(InNew) {}
};

/**
 * 角色类资产差异比较器 (ClassInfo Diff Checker)
 * 纯 C++ 算法，比对当前编辑对象与基准/已保存对象之间的结构与数值差异。
 */
class FCGAS_ClassInfoDiffChecker
{
public:
	static TArray<FCGAS_DiffEntry> Compare(
		const UCGAS_CharacterClassInfo* Current,
		const UCGAS_CharacterClassInfo* Baseline);
};
