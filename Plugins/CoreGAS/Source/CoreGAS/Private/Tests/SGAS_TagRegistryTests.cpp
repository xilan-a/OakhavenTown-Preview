// Copyright Cooker. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Data/SGAS_TagRegistry.h"
#include "Types/SGAS_TagTypes.h"
#include "Types/CGAS_Tags.h"
#include "UObject/Package.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

// ============================================================================
// 1. TagMask 基础位运算测试
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_TagMaskBitOpsTest,
	"CoreGAS.SimGAS.TagMask.BitOps",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_TagMaskBitOpsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FSGAS_TagMask Mask;
	TestEqual(TEXT("Default Bits = 0"), Mask.Bits, static_cast<uint64>(0));

	Mask.Set(0);
	Mask.Set(7);
	Mask.Set(63);
	TestTrue(TEXT("bit 0 set"), Mask.Test(0));
	TestTrue(TEXT("bit 7 set"), Mask.Test(7));
	TestTrue(TEXT("bit 63 set"), Mask.Test(63));
	TestFalse(TEXT("bit 1 unset"), Mask.Test(1));
	TestFalse(TEXT("bit 64 OOB"), Mask.Test(64));

	Mask.Clear(7);
	TestFalse(TEXT("bit 7 cleared"), Mask.Test(7));
	TestTrue(TEXT("bit 0 still set"), Mask.Test(0));

	// Set + Set 幂等
	const uint64 Before = Mask.Bits;
	Mask.Set(0);
	TestEqual(TEXT("Re-set is idempotent"), Mask.Bits, Before);

	// 越界 Set 被忽略
	Mask.Set(64);
	Mask.Set(200);
	TestEqual(TEXT("OOB Set ignored"), Mask.Bits, Before);

	Mask.Reset();
	TestEqual(TEXT("Reset clears all"), Mask.Bits, static_cast<uint64>(0));

	// 相等性比较
	FSGAS_TagMask A;
	A.Set(3);
	FSGAS_TagMask B;
	B.Set(3);
	TestTrue(TEXT("Same bits equal"), A == B);
	B.Set(4);
	TestTrue(TEXT("Diff bits unequal"), A != B);

	return true;
}

// ============================================================================
// 2. TagMask 集合运算与 Registry 互操作测试
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_TagMaskSetOperationsTest,
	"CoreGAS.SimGAS.TagMask.SetOperations",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_TagMaskSetOperationsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FSGAS_TagMask A;
	A.Add(1);
	A.Add(3);
	A.Add(5);

	TestEqual(TEXT("Count is 3"), A.Count(), 3);
	TestFalse(TEXT("Not empty"), A.IsEmpty());
	TestTrue(TEXT("Has 1"), A.Has(1));
	TestFalse(TEXT("Has 2"), A.Has(2));

	FSGAS_TagMask B;
	B.Add(3);
	B.Add(5);
	TestTrue(TEXT("A HasAll B"), A.HasAll(B));
	TestFalse(TEXT("B HasAll A"), B.HasAll(A));
	TestTrue(TEXT("A HasAny B"), A.HasAny(B));

	// 集合并集 Combine
	FSGAS_TagMask C = B;
	C.Combine(A);
	TestEqual(TEXT("C is equal to A after combine"), C, A);

	// 集合交集 Intersect
	FSGAS_TagMask D;
	D.Add(3);
	D.Add(7);
	D.Intersect(A);
	TestEqual(TEXT("D has only bit 3"), D.Bits, uint64(1) << 3);

	// 集合差集 Difference
	FSGAS_TagMask E = A;
	E.Difference(B);
	TestEqual(TEXT("E has only bit 1"), E.Bits, uint64(1) << 1);

	// 与 Registry 的互操作
	USGAS_TagRegistry* Registry = NewObject<USGAS_TagRegistry>(GetTransientPackage());
	if (!TestNotNull(TEXT("Registry"), Registry)) return false;

	const FGameplayTag BraveTag = CGAS_Tags::Sim::Trait::Brave.GetTag();
	const FGameplayTag ShyTag = CGAS_Tags::Sim::Trait::Shy.GetTag();
	if (!TestTrue(TEXT("BraveTag valid"), BraveTag.IsValid())) return false;
	if (!TestTrue(TEXT("ShyTag valid"), ShyTag.IsValid())) return false;

	FSGAS_TagBinding BindingA;
	BindingA.Tag = BraveTag;
	BindingA.Bit = 4;
	FSGAS_TagBinding BindingB;
	BindingB.Tag = ShyTag;
	BindingB.Bit = 12;

	Registry->TagBindings = { BindingA, BindingB };
	Registry->RebuildRuntimeCache();

	FSGAS_TagMask MaskWithTags;
	MaskWithTags.AddTag(BraveTag, Registry);
	TestTrue(TEXT("Mask has BraveTag"), MaskWithTags.HasTag(BraveTag, Registry));
	TestFalse(TEXT("Mask does not have ShyTag"), MaskWithTags.HasTag(ShyTag, Registry));
	TestTrue(TEXT("Bit 4 is set"), MaskWithTags.Has(4));

	// 转换为 TagContainer
	FGameplayTagContainer Container = MaskWithTags.ToTagContainer(Registry);
	TestTrue(TEXT("Container has BraveTag"), Container.HasTagExact(BraveTag));
	TestFalse(TEXT("Container does not have ShyTag"), Container.HasTagExact(ShyTag));

	// 从 TagContainer 构造 Mask
	Container.AddTag(ShyTag);
	FSGAS_TagMask RebuiltMask = FSGAS_TagMask::FromTagContainer(Container, Registry);
	TestTrue(TEXT("Rebuilt mask has BraveTag"), RebuiltMask.HasTag(BraveTag, Registry));
	TestTrue(TEXT("Rebuilt mask has ShyTag"), RebuiltMask.HasTag(ShyTag, Registry));
	TestTrue(TEXT("Bit 12 is set"), RebuiltMask.Has(12));

	return true;
}

// ============================================================================
// 3. TagRegistry 显式位索引与元数据测试
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_TagRegistryExplicitBindingTest,
	"CoreGAS.SimGAS.TagRegistry.ExplicitBindings",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_TagRegistryExplicitBindingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	USGAS_TagRegistry* Registry = NewObject<USGAS_TagRegistry>(GetTransientPackage());
	if (!TestNotNull(TEXT("Registry"), Registry)) return false;

	const FGameplayTag BraveTag = CGAS_Tags::Sim::Trait::Brave.GetTag();
	const FGameplayTag ShyTag = CGAS_Tags::Sim::Trait::Shy.GetTag();
	const FGameplayTag FriendlyTag = CGAS_Tags::Sim::Trait::Friendly.GetTag();
	if (!TestTrue(TEXT("BraveTag valid"), BraveTag.IsValid())) return false;
	if (!TestTrue(TEXT("ShyTag valid"), ShyTag.IsValid())) return false;
	if (!TestTrue(TEXT("FriendlyTag valid"), FriendlyTag.IsValid())) return false;

	FSGAS_TagBinding B1;
	B1.Tag = BraveTag;
	B1.Bit = 5;
	B1.ExclusiveGroup = FName("Personality");
	B1.bDeprecated = false;

	FSGAS_TagBinding B2;
	B2.Tag = ShyTag;
	B2.Bit = 19;
	B2.ExclusiveGroup = FName("Personality");
	B2.bDeprecated = false;

	FSGAS_TagBinding B3;
	B3.Tag = FriendlyTag;
	B3.Bit = 42;
	B3.ExclusiveGroup = NAME_None;
	B3.bDeprecated = true;

	Registry->TagBindings = { B1, B2, B3 };
	Registry->RebuildRuntimeCache();

	// 显式位索引 O(1) 验证
	TestEqual(TEXT("Brave mapped to bit 5"), Registry->GetBitIndex(BraveTag), 5);
	TestEqual(TEXT("Shy mapped to bit 19"), Registry->GetBitIndex(ShyTag), 19);
	TestEqual(TEXT("Friendly mapped to bit 42"), Registry->GetBitIndex(FriendlyTag), 42);

	uint8 OutBit = 0;
	TestTrue(TEXT("TryGetBitIndex for Brave"), Registry->TryGetBitIndex(BraveTag, OutBit) && OutBit == 5);

	// 反向查找
	TestEqual(TEXT("GetTagByBit(5) is Brave"), Registry->GetTagByBit(5), BraveTag);
	TestEqual(TEXT("GetTagByBit(19) is Shy"), Registry->GetTagByBit(19), ShyTag);
	TestEqual(TEXT("GetTagByBit(42) is Friendly"), Registry->GetTagByBit(42), FriendlyTag);
	TestEqual(TEXT("GetTagByBit(0) is empty"), Registry->GetTagByBit(0), FGameplayTag());

	// 废弃状态
	TestFalse(TEXT("Brave is not deprecated"), Registry->IsTagDeprecated(BraveTag));
	TestTrue(TEXT("Friendly is deprecated"), Registry->IsTagDeprecated(FriendlyTag));

	// 互斥组掩码
	const FSGAS_TagMask GroupMask = Registry->GetExclusiveGroupMask(FName("Personality"));
	TestTrue(TEXT("GroupMask has bit 5"), GroupMask.Has(5));
	TestTrue(TEXT("GroupMask has bit 19"), GroupMask.Has(19));
	TestFalse(TEXT("GroupMask does not have bit 42"), GroupMask.Has(42));

	return true;
}

// ============================================================================
// 4. TagRegistry 父标签预计算层次查询测试
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_TagRegistryParentQueryTest,
	"CoreGAS.SimGAS.TagRegistry.ParentQuery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_TagRegistryParentQueryTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	USGAS_TagRegistry* Registry = NewObject<USGAS_TagRegistry>(GetTransientPackage());
	if (!TestNotNull(TEXT("Registry"), Registry)) return false;

	const FGameplayTag TraitBrave = CGAS_Tags::Sim::Trait::Brave.GetTag();
	const FGameplayTag TraitShy = CGAS_Tags::Sim::Trait::Shy.GetTag();
	const FGameplayTag StateHungry = CGAS_Tags::Sim::State::Hungry.GetTag();

	FSGAS_TagBinding B1;
	B1.Tag = TraitBrave;
	B1.Bit = 2;
	FSGAS_TagBinding B2;
	B2.Tag = TraitShy;
	B2.Bit = 6;
	FSGAS_TagBinding B3;
	B3.Tag = StateHungry;
	B3.Bit = 10;

	Registry->TagBindings = { B1, B2, B3 };
	Registry->RebuildRuntimeCache();

	const FGameplayTag TraitRoot = CGAS_Tags::Sim::Trait::Root.GetTag();
	const FGameplayTag StateRoot = CGAS_Tags::Sim::State::Root.GetTag();
	const FGameplayTag SimRoot = CGAS_Tags::Sim::Root.GetTag();

	// 查询 Sim.Trait：必须命中 bit 2 和 bit 6，不包含 bit 10
	const FSGAS_TagMask TraitMask = Registry->GetMaskForTagOrParent(TraitRoot);
	TestTrue(TEXT("TraitMask hits Brave (bit 2)"), TraitMask.Has(2));
	TestTrue(TEXT("TraitMask hits Shy (bit 6)"), TraitMask.Has(6));
	TestFalse(TEXT("TraitMask does not hit Hungry (bit 10)"), TraitMask.Has(10));

	// 查询 Sim.State：必须命中 bit 10，不包含 bit 2 和 bit 6
	const FSGAS_TagMask StateMask = Registry->GetMaskForTagOrParent(StateRoot);
	TestFalse(TEXT("StateMask does not hit Brave"), StateMask.Has(2));
	TestFalse(TEXT("StateMask does not hit Shy"), StateMask.Has(6));
	TestTrue(TEXT("StateMask hits Hungry (bit 10)"), StateMask.Has(10));

	// 查询全局根 Sim：命中 bit 2, 6, 10
	const FSGAS_TagMask GlobalSimMask = Registry->GetMaskForTagOrParent(SimRoot);
	TestTrue(TEXT("Sim hits Brave"), GlobalSimMask.Has(2));
	TestTrue(TEXT("Sim hits Shy"), GlobalSimMask.Has(6));
	TestTrue(TEXT("Sim hits Hungry"), GlobalSimMask.Has(10));

	// 查询未注册父标签
	const FGameplayTag IdentityRoot = CGAS_Tags::Sim::Identity::Root.GetTag();
	const FSGAS_TagMask IdentityMask = Registry->GetMaskForTagOrParent(IdentityRoot);
	TestTrue(TEXT("IdentityMask is empty"), IdentityMask.IsEmpty());

	return true;
}

// ============================================================================
// 5. TagRegistry 兼容扫描重建测试 (旧语义保证)
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_TagRegistryRebuildTest,
	"CoreGAS.SimGAS.TagRegistry.Rebuild",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_TagRegistryRebuildTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	USGAS_TagRegistry* Registry = NewObject<USGAS_TagRegistry>(GetTransientPackage());
	if (!TestNotNull(TEXT("Registry"), Registry)) return false;

	Registry->TagBindings.Reset();
	Registry->ScannedRoots.Reset();
	Registry->ScannedRoots.AddTag(CGAS_Tags::Sim::Trait::Root.GetTag());
	Registry->RebuildFromScannedRoots();

	const FGameplayTag BraveTag = CGAS_Tags::Sim::Trait::Brave.GetTag();
	const FGameplayTag FriendlyTag = CGAS_Tags::Sim::Trait::Friendly.GetTag();
	const FGameplayTag ShyTag = CGAS_Tags::Sim::Trait::Shy.GetTag();

	const int32 BraveBit = Registry->GetBitIndex(BraveTag);
	const int32 FriendlyBit = Registry->GetBitIndex(FriendlyTag);
	const int32 ShyBit = Registry->GetBitIndex(ShyTag);

	TestNotEqual(TEXT("Brave found"), BraveBit, static_cast<int32>(INDEX_NONE));
	TestNotEqual(TEXT("Friendly found"), FriendlyBit, static_cast<int32>(INDEX_NONE));
	TestNotEqual(TEXT("Shy found"), ShyBit, static_cast<int32>(INDEX_NONE));

	// 字典序排序：Brave < Friendly < Shy
	TestTrue(TEXT("Brave < Friendly"), BraveBit < FriendlyBit);
	TestTrue(TEXT("Friendly < Shy"), FriendlyBit < ShyBit);

	// 反向查找
	TestEqual(TEXT("GetTagByBit(BraveBit)"), Registry->GetTagByBit(BraveBit), BraveTag);
	TestEqual(TEXT("GetTagByBit(FriendlyBit)"), Registry->GetTagByBit(FriendlyBit), FriendlyTag);
	TestEqual(TEXT("GetTagByBit(ShyBit)"), Registry->GetTagByBit(ShyBit), ShyTag);
	TestEqual(TEXT("GetTagByBit(out-of-range)"), Registry->GetTagByBit(999), FGameplayTag());

	return true;
}

// ============================================================================
// 6. TagRegistry 数据校验 IsDataValid 拦截测试 (4 类错误)
// ============================================================================

#if WITH_EDITOR
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_TagRegistryDataValidationTest,
	"CoreGAS.SimGAS.TagRegistry.DataValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_TagRegistryDataValidationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	USGAS_TagRegistry* Registry = NewObject<USGAS_TagRegistry>(GetTransientPackage());
	if (!TestNotNull(TEXT("Registry"), Registry)) return false;

	const FGameplayTag BraveTag = CGAS_Tags::Sim::Trait::Brave.GetTag();
	const FGameplayTag ShyTag = CGAS_Tags::Sim::Trait::Shy.GetTag();
	if (!TestTrue(TEXT("BraveTag valid"), BraveTag.IsValid())) return false;
	if (!TestTrue(TEXT("ShyTag valid"), ShyTag.IsValid())) return false;

	// --- 场景 A: 合法配置 ---
	{
		Registry->TagBindings.Reset();
		FSGAS_TagBinding B1;
		B1.Tag = BraveTag;
		B1.Bit = 0;
		FSGAS_TagBinding B2;
		B2.Tag = ShyTag;
		B2.Bit = 1;
		Registry->TagBindings = { B1, B2 };

		FDataValidationContext Context;
		const EDataValidationResult Res = Registry->IsDataValid(Context);
		TestEqual(TEXT("Valid config passes"), Res, EDataValidationResult::Valid);
		TestEqual(TEXT("No errors"), Context.GetNumErrors(), 0);
	}

	// --- 场景 B: 错误类型 1 - 位重复 (Duplicate Bit) ---
	{
		Registry->TagBindings.Reset();
		FSGAS_TagBinding B1;
		B1.Tag = BraveTag;
		B1.Bit = 5;
		FSGAS_TagBinding B2;
		B2.Tag = ShyTag;
		B2.Bit = 5; // 重复使用 bit 5
		Registry->TagBindings = { B1, B2 };

		FDataValidationContext Context;
		const EDataValidationResult Res = Registry->IsDataValid(Context);
		TestEqual(TEXT("Bit collision fails"), Res, EDataValidationResult::Invalid);
		TestTrue(TEXT("Bit collision logged error"), Context.GetNumErrors() > 0);
	}

	// --- 场景 C: 错误类型 2 - 标签重复 (Duplicate Tag) ---
	{
		Registry->TagBindings.Reset();
		FSGAS_TagBinding B1;
		B1.Tag = BraveTag;
		B1.Bit = 1;
		FSGAS_TagBinding B2;
		B2.Tag = BraveTag;
		B2.Bit = 2; // 重复配置 BraveTag
		Registry->TagBindings = { B1, B2 };

		FDataValidationContext Context;
		const EDataValidationResult Res = Registry->IsDataValid(Context);
		TestEqual(TEXT("Duplicate tag fails"), Res, EDataValidationResult::Invalid);
		TestTrue(TEXT("Duplicate tag logged error"), Context.GetNumErrors() > 0);
	}

	// --- 场景 D: 错误类型 3 - 位越界 (Bit Out of Range >= 64) ---
	{
		Registry->TagBindings.Reset();
		FSGAS_TagBinding B1;
		B1.Tag = BraveTag;
		B1.Bit = 64; // 越界
		Registry->TagBindings = { B1 };

		FDataValidationContext Context;
		const EDataValidationResult Res = Registry->IsDataValid(Context);
		TestEqual(TEXT("Bit >= 64 fails"), Res, EDataValidationResult::Invalid);
		TestTrue(TEXT("Bit >= 64 logged error"), Context.GetNumErrors() > 0);
	}

	// --- 场景 E: 错误类型 4 - 非 Sim.* 标签 (Non-Sim Tag) ---
	{
		Registry->TagBindings.Reset();
		const FGameplayTag NonSimTag = CGAS_Tags::State::Dead.GetTag();
		if (!TestTrue(TEXT("Non-Sim native tag CGAS_Tags::State::Dead must be valid"), NonSimTag.IsValid())) return false;

		FSGAS_TagBinding B1;
		B1.Tag = NonSimTag;
		B1.Bit = 0;
		Registry->TagBindings = { B1 };

		FDataValidationContext Context;
		const EDataValidationResult Res = Registry->IsDataValid(Context);
		TestEqual(TEXT("Non-Sim tag fails"), Res, EDataValidationResult::Invalid);
		TestTrue(TEXT("Non-Sim tag logged error"), Context.GetNumErrors() > 0);
	}

	// --- 场景 F: 废弃标记触发 Warning ---
	{
		Registry->TagBindings.Reset();
		FSGAS_TagBinding B1;
		B1.Tag = BraveTag;
		B1.Bit = 0;
		B1.bDeprecated = true;
		Registry->TagBindings = { B1 };

		FDataValidationContext Context;
		const EDataValidationResult Res = Registry->IsDataValid(Context);
		TestNotEqual(TEXT("Deprecated tag does not invalidate"), Res, EDataValidationResult::Invalid);
		TestTrue(TEXT("Deprecated tag produces warning"), Context.GetNumWarnings() > 0);
	}

	return true;
}
#endif // WITH_EDITOR

#endif // WITH_DEV_AUTOMATION_TESTS
