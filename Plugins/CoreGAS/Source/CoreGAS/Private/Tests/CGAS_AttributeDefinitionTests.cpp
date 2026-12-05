// Copyright Cooker. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Data/CGAS_AttributeDefinition.h"
#include "Data/CGAS_AttributeRegistry.h"
#include "Solvers/CGAS_AttributeLibrary.h"
#include "Types/CGAS_Tags.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

// -----------------------------------------------------------------------------
// 1. 属性定义数值截断、格式化与归一化测试
// -----------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGAS_AttributeDefinitionFormatAndClampTest,
	"CoreGAS.AM.AttributeDefinition.FormatAndClamp",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_AttributeDefinitionFormatAndClampTest::RunTest(const FString& Parameters)
{
	UCGAS_AttributeDefinition* Def = NewObject<UCGAS_AttributeDefinition>(GetTransientPackage());
	TestNotNull(TEXT("UCGAS_AttributeDefinition 实例化成功"), Def);
	if (!Def) return false;

	Def->AttrId = CGAS_Tags::Attribute::Vital::Health;
	Def->DefaultValue = 100.0f;
	Def->MinValue = 0.0f;
	Def->MaxValue = 100.0f;

	// ClampPolicy: ClampBoth
	Def->ClampPolicy = ECGAS_AttributeClampPolicy::ClampBoth;
	TestEqual(TEXT("ClampBoth: 负数截断为 Min"), Def->ClampValue(-10.0f), 0.0f);
	TestEqual(TEXT("ClampBoth: 超出截断为 Max"), Def->ClampValue(150.0f), 100.0f);
	TestEqual(TEXT("ClampBoth: 内部值保持"), Def->ClampValue(50.0f), 50.0f);

	// ClampPolicy: ClampMin
	Def->ClampPolicy = ECGAS_AttributeClampPolicy::ClampMin;
	TestEqual(TEXT("ClampMin: 负数截断为 Min"), Def->ClampValue(-5.0f), 0.0f);
	TestEqual(TEXT("ClampMin: 超出不截断"), Def->ClampValue(200.0f), 200.0f);

	// ClampPolicy: ClampMax
	Def->ClampPolicy = ECGAS_AttributeClampPolicy::ClampMax;
	TestEqual(TEXT("ClampMax: 负数不截断"), Def->ClampValue(-20.0f), -20.0f);
	TestEqual(TEXT("ClampMax: 超出截断为 Max"), Def->ClampValue(120.0f), 100.0f);

	// ClampPolicy: None
	Def->ClampPolicy = ECGAS_AttributeClampPolicy::None;
	TestEqual(TEXT("None: 自由区间"), Def->ClampValue(-100.0f), -100.0f);
	TestEqual(TEXT("None: 自由区间超大值"), Def->ClampValue(999.0f), 999.0f);

	// 归一化计算
	Def->MinValue = 0.0f;
	Def->MaxValue = 200.0f;
	TestEqual(TEXT("归一化 100/200 应为 0.5"), Def->CalculateNormalized(100.0f), 0.5f);
	TestEqual(TEXT("归一化 超过上限应截断为 1.0"), Def->CalculateNormalized(250.0f), 1.0f);
	TestEqual(TEXT("归一化 动态传入 Max=500 时 250 应为 0.5"), Def->CalculateNormalized(250.0f, 500.0f), 0.5f);

	// 格式化测试 (使用与运行时一致的 FNumberFormattingOptions，避免受非英文区域小数点/千分位影响)
	Def->Format = ECGAS_AttributeFormat::Integer;
	TestEqual(TEXT("Integer 格式化"), Def->FormatValue(99.6f).ToString(), FText::AsNumber(100).ToString());

	Def->Format = ECGAS_AttributeFormat::Percentage;
	Def->MaxValue = 100.0f;
	const FString PctStr = Def->FormatValue(75.0f).ToString();
	TestTrue(TEXT("Percentage 格式化包含数值与百分号"),
		PctStr.Contains(FText::AsNumber(75).ToString()) && PctStr.Contains(TEXT("%")));

	FNumberFormattingOptions OneDecimalOpts;
	OneDecimalOpts.MinimumFractionalDigits = 1;
	OneDecimalOpts.MaximumFractionalDigits = 1;
	Def->Format = ECGAS_AttributeFormat::OneDecimal;
	TestEqual(TEXT("OneDecimal 格式化"),
		Def->FormatValue(12.34f).ToString(),
		FText::AsNumber(12.34f, &OneDecimalOpts).ToString());

	FNumberFormattingOptions TwoDecimalsOpts;
	TwoDecimalsOpts.MinimumFractionalDigits = 2;
	TwoDecimalsOpts.MaximumFractionalDigits = 2;
	Def->Format = ECGAS_AttributeFormat::TwoDecimals;
	TestEqual(TEXT("TwoDecimals 格式化"),
		Def->FormatValue(12.345f).ToString(),
		FText::AsNumber(12.345f, &TwoDecimalsOpts).ToString());

	return true;
}

// -----------------------------------------------------------------------------
// 2. 属性定义数据校验 (DataValidation) 测试
// -----------------------------------------------------------------------------

#if WITH_EDITOR
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGAS_AttributeDefinitionValidationTest,
	"CoreGAS.AM.AttributeDefinition.Validation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_AttributeDefinitionValidationTest::RunTest(const FString& Parameters)
{
	UCGAS_AttributeDefinition* Def = NewObject<UCGAS_AttributeDefinition>(GetTransientPackage());
	if (!TestNotNull(TEXT("UCGAS_AttributeDefinition 实例化成功"), Def)) return false;

	// 1. 默认空 Tag 应当验证失败
	{
		FDataValidationContext Context;
		EDataValidationResult Res = Def->IsDataValid(Context);
		TestEqual(TEXT("空 Tag 定义应当校验失败 (Invalid)"), Res, EDataValidationResult::Invalid);
	}

	// 2. 赋予有效 Tag，标准数值区间，应当验证通过
	Def->AttrId = CGAS_Tags::Attribute::Vital::Health;
	Def->DefaultValue = 100.0f;
	Def->MinValue = 0.0f;
	Def->MaxValue = 100.0f;
	Def->ClampPolicy = ECGAS_AttributeClampPolicy::ClampBoth;

	{
		FDataValidationContext Context;
		EDataValidationResult Res = Def->IsDataValid(Context);
		TestEqual(TEXT("合法定义应当校验通过 (Valid)"), Res, EDataValidationResult::Valid);
	}

	// 3. Min > Max 应当验证失败
	Def->MinValue = 150.0f;
	Def->MaxValue = 100.0f;
	{
		FDataValidationContext Context;
		EDataValidationResult Res = Def->IsDataValid(Context);
		TestEqual(TEXT("Min > Max 应当校验失败 (Invalid)"), Res, EDataValidationResult::Invalid);
	}

	// 4. DefaultValue < Min 应当验证失败
	Def->MinValue = 50.0f;
	Def->MaxValue = 100.0f;
	Def->DefaultValue = 20.0f;
	{
		FDataValidationContext Context;
		EDataValidationResult Res = Def->IsDataValid(Context);
		TestEqual(TEXT("DefaultValue < Min 应当校验失败 (Invalid)"), Res, EDataValidationResult::Invalid);
	}

	return true;
}
#endif // WITH_EDITOR

// -----------------------------------------------------------------------------
// 3. 属性注册表快速检索、后端过滤与重复拦截测试
// -----------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGAS_AttributeRegistryLookupTest,
	"CoreGAS.AM.AttributeRegistry.LookupAndFiltering",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_AttributeRegistryLookupTest::RunTest(const FString& Parameters)
{
	UCGAS_AttributeRegistry* Registry = NewObject<UCGAS_AttributeRegistry>(GetTransientPackage());
	TestNotNull(TEXT("UCGAS_AttributeRegistry 实例化成功"), Registry);
	if (!Registry) return false;

	// 创建 DefA (Health, FullGAS 专属)
	UCGAS_AttributeDefinition* DefA = NewObject<UCGAS_AttributeDefinition>(Registry);
	DefA->AttrId = CGAS_Tags::Attribute::Vital::Health;
	DefA->DefaultValue = 100.0f;
	DefA->MinValue = 0.0f;
	DefA->MaxValue = 200.0f;
	DefA->ClampPolicy = ECGAS_AttributeClampPolicy::ClampBoth;
	DefA->Backend = ECGAS_AttributeBackend::Full;
	DefA->Format = ECGAS_AttributeFormat::Integer;

	// 创建 DefB (Stamina, 双后端通用)
	UCGAS_AttributeDefinition* DefB = NewObject<UCGAS_AttributeDefinition>(Registry);
	DefB->AttrId = CGAS_Tags::Attribute::Resource::Stamina;
	DefB->DefaultValue = 80.0f;
	DefB->MinValue = 0.0f;
	DefB->MaxValue = 100.0f;
	DefB->ClampPolicy = ECGAS_AttributeClampPolicy::ClampBoth;
	DefB->Backend = ECGAS_AttributeBackend::Both;
	DefB->Format = ECGAS_AttributeFormat::OneDecimal;

	// 创建 DefC (Hunger, SimGAS 专属)
	UCGAS_AttributeDefinition* DefC = NewObject<UCGAS_AttributeDefinition>(Registry);
	DefC->AttrId = CGAS_Tags::Sim::Stat::Hunger;
	DefC->DefaultValue = 0.0f;
	DefC->MinValue = 0.0f;
	DefC->MaxValue = 255.0f;
	DefC->ClampPolicy = ECGAS_AttributeClampPolicy::ClampBoth;
	DefC->Backend = ECGAS_AttributeBackend::Sim;
	DefC->Format = ECGAS_AttributeFormat::Integer;

	Registry->Definitions.Add(DefA);
	Registry->Definitions.Add(DefB);
	Registry->Definitions.Add(DefC);
	Registry->RebuildRuntimeCache();

	// 1. 查找定义
	const UCGAS_AttributeDefinition* FoundA = Registry->FindDefinition(CGAS_Tags::Attribute::Vital::Health);
	TestTrue(TEXT("FindDefinition: Health 查找正确"), FoundA == DefA);

	const UCGAS_AttributeDefinition* FoundB = Registry->FindDefinition(CGAS_Tags::Attribute::Resource::Stamina);
	TestTrue(TEXT("FindDefinition: Stamina 查找正确"), FoundB == DefB);

	const UCGAS_AttributeDefinition* FoundNonExistent = Registry->FindDefinition(CGAS_Tags::Attribute::Combat::Armor);
	TestNull(TEXT("未注册属性应当返回 nullptr"), FoundNonExistent);

	// 2. 注册表辅助方法与函数库调用
	float DefaultVal = 0.0f;
	TestTrue(TEXT("GetDefaultValue 成功"), Registry->GetDefaultValue(CGAS_Tags::Attribute::Resource::Stamina, DefaultVal));
	TestEqual(TEXT("DefaultVal 应为 80.0"), DefaultVal, 80.0f);

	float ClampedVal = 0.0f;
	TestTrue(TEXT("ClampValue 成功"), Registry->ClampValue(CGAS_Tags::Attribute::Vital::Health, 999.0f, ClampedVal));
	TestEqual(TEXT("ClampedVal 应为 200.0"), ClampedVal, 200.0f);

	FText FormattedText;
	TestTrue(TEXT("FormatValue 成功"), Registry->FormatValue(CGAS_Tags::Attribute::Resource::Stamina, 50.56f, FormattedText));
	FNumberFormattingOptions RegistryOneDecimalOpts;
	RegistryOneDecimalOpts.MinimumFractionalDigits = 1;
	RegistryOneDecimalOpts.MaximumFractionalDigits = 1;
	TestEqual(TEXT("FormattedText 匹配 50.6 格式化输出"),
		FormattedText.ToString(),
		FText::AsNumber(50.56f, &RegistryOneDecimalOpts).ToString());

	// 3. 后端过滤测试
	TArray<UCGAS_AttributeDefinition*> FullDefs;
	Registry->GetDefinitionsByBackend(ECGAS_AttributeBackend::Full, FullDefs);
	TestEqual(TEXT("Full 后端应匹配 2 项 (DefA + DefB)"), FullDefs.Num(), 2);
	TestTrue(TEXT("FullDefs 包含 DefA"), FullDefs.Contains(DefA));
	TestTrue(TEXT("FullDefs 包含 DefB"), FullDefs.Contains(DefB));

	TArray<UCGAS_AttributeDefinition*> SimDefs;
	Registry->GetDefinitionsByBackend(ECGAS_AttributeBackend::Sim, SimDefs);
	TestEqual(TEXT("Sim 后端应匹配 2 项 (DefC + DefB)"), SimDefs.Num(), 2);
	TestTrue(TEXT("SimDefs 包含 DefC"), SimDefs.Contains(DefC));
	TestTrue(TEXT("SimDefs 包含 DefB"), SimDefs.Contains(DefB));

#if WITH_EDITOR
	// 4. 重复 AttrId 的 DataValidation 校验
	{
		FDataValidationContext Context;
		EDataValidationResult Res = Registry->IsDataValid(Context);
		TestEqual(TEXT("正常注册表校验应当为 Valid"), Res, EDataValidationResult::Valid);
	}

	// 添加一个拥有相同 AttrId 的重复项
	UCGAS_AttributeDefinition* DuplicateDef = NewObject<UCGAS_AttributeDefinition>(Registry);
	DuplicateDef->AttrId = CGAS_Tags::Attribute::Vital::Health;
	DuplicateDef->DefaultValue = 50.0f;
	DuplicateDef->MinValue = 0.0f;
	DuplicateDef->MaxValue = 100.0f;
	Registry->Definitions.Add(DuplicateDef);

	{
		FDataValidationContext Context;
		EDataValidationResult Res = Registry->IsDataValid(Context);
		TestEqual(TEXT("存在重复 AttrId 的注册表应当校验失败 (Invalid)"), Res, EDataValidationResult::Invalid);
	}
#endif

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
