// Copyright Cooker. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Data/CGAS_CharacterClassInfo.h"
#include "Modules/CGAS_BackendProfile.h"
#include "Solvers/CGAS_CharacterAssetLoader.h"
#include "Actors/CGAS_CharacterBase.h"
#include "Actors/CGAS_PlayerCharacter.h"
#include "Components/Submodules/CGAS_VitalSet.h"
#include "AssetRegistry/AssetBundleData.h"
#include "Tests/CGAS_TestDelegateTarget.h"
#include "Tests/CGAS_TestScaffold.h"

// 1. PrimaryAssetId 校验测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_PrimaryAssetIdTest,
	"CoreGAS.Character.AssetLoading.PrimaryAssetId",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_PrimaryAssetIdTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UCGAS_CharacterClassInfo* ClassInfo = FCGAS_TestScaffold::CreateTransientClassInfo();
	if (!TestNotNull(TEXT("ClassInfo created"), ClassInfo)) return false;

	const FPrimaryAssetId AssetId = ClassInfo->GetPrimaryAssetId();
	TestEqual(TEXT("PrimaryAssetType should be CGAS_CharacterClass"), AssetId.PrimaryAssetType, FPrimaryAssetType(TEXT("CGAS_CharacterClass")));
	TestEqual(TEXT("PrimaryAssetName should match object FName"), AssetId.PrimaryAssetName, ClassInfo->GetFName());

	return true;
}

// 2. AssetBundleData 注册测试 (Server, Client, Sim)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_AssetBundleDataRegistrationTest,
	"CoreGAS.Character.AssetLoading.AssetBundleDataRegistration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_AssetBundleDataRegistrationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UCGAS_CharacterClassInfo* ClassInfo = FCGAS_TestScaffold::CreateTransientClassInfo();
	if (!TestNotNull(TEXT("ClassInfo created"), ClassInfo)) return false;

	// --- 测试 FullProfile ---
	UCGAS_FullProfile* FullProfile = ClassInfo->GetOrCreateFullProfile();
	if (!TestNotNull(TEXT("FullProfile created"), FullProfile)) return false;

	const FSoftObjectPath VitalSetPath(TEXT("/Script/CoreGAS.CGAS_VitalSet"));
	const FSoftObjectPath DefaultGEPath(TEXT("/Game/Test/GE_TestAttributes.GE_TestAttributes_C"));
	const FSoftObjectPath AbilityPath(TEXT("/Game/Test/GA_TestAbility.GA_TestAbility_C"));

	FullProfile->AttributeSets.Add(TSoftClassPtr<UAttributeSet>(VitalSetPath));
	FullProfile->DefaultAttributes = TSoftClassPtr<UGameplayEffect>(DefaultGEPath);
	FullProfile->DefaultAbilities.Add(FCGAS_GrantedAbility(TSoftClassPtr<UGameplayAbility>(AbilityPath)));

#if WITH_EDITORONLY_DATA
	ClassInfo->UpdateAssetBundleData();
	FAssetBundleData& BundleData = ClassInfo->GetAssetBundleDataRef();

	// 检查 Server Bundle
	const FAssetBundleEntry* ServerEntry = BundleData.FindEntry(UCGAS_CharacterClassInfo::Bundle_Server);
	TestNotNull(TEXT("Server bundle entry exists"), ServerEntry);
	if (ServerEntry)
	{
		TestTrue(TEXT("Server bundle contains VitalSet"), ServerEntry->AssetPaths.Contains(VitalSetPath.GetAssetPath()));
		TestTrue(TEXT("Server bundle contains DefaultGE"), ServerEntry->AssetPaths.Contains(DefaultGEPath.GetAssetPath()));
		TestTrue(TEXT("Server bundle contains Ability"), ServerEntry->AssetPaths.Contains(AbilityPath.GetAssetPath()));
	}

	// 检查 Client Bundle
	const FAssetBundleEntry* ClientEntry = BundleData.FindEntry(UCGAS_CharacterClassInfo::Bundle_Client);
	TestNotNull(TEXT("Client bundle entry exists"), ClientEntry);
	if (ClientEntry)
	{
		TestTrue(TEXT("Client bundle contains VitalSet"), ClientEntry->AssetPaths.Contains(VitalSetPath.GetAssetPath()));
	}
#endif

	// 测试路径提取接口 GetAssetPathsForBundles
	TArray<FSoftObjectPath> ServerPaths;
	ClassInfo->GetAssetPathsForBundles(ServerPaths, { UCGAS_CharacterClassInfo::Bundle_Server });
	TestTrue(TEXT("GetAssetPathsForBundles includes VitalSet"), ServerPaths.Contains(VitalSetPath));
	TestTrue(TEXT("GetAssetPathsForBundles includes DefaultGE"), ServerPaths.Contains(DefaultGEPath));
	TestTrue(TEXT("GetAssetPathsForBundles includes Ability"), ServerPaths.Contains(AbilityPath));

	// --- 测试 SimProfile ---
	UCGAS_SimProfile* SimProfile = ClassInfo->GetOrCreateSimProfile();
	const FSoftObjectPath StatRegPath(TEXT("/Game/Test/DA_StatReg.DA_StatReg"));
	const FSoftObjectPath RuleSetPath(TEXT("/Game/Test/DA_ThresholdRules.DA_ThresholdRules"));

	SimProfile->StatRegistryOverride = TSoftObjectPtr<USGAS_StatRegistry>(StatRegPath);
	SimProfile->ThresholdRuleSets.Add(TSoftObjectPtr<USGAS_StatThresholdRuleSet>(RuleSetPath));

#if WITH_EDITORONLY_DATA
	ClassInfo->UpdateAssetBundleData();
	const FAssetBundleEntry* SimEntry = ClassInfo->GetAssetBundleDataRef().FindEntry(UCGAS_CharacterClassInfo::Bundle_Sim);
	TestNotNull(TEXT("Sim bundle entry exists"), SimEntry);
	if (SimEntry)
	{
		TestTrue(TEXT("Sim bundle contains StatRegistry"), SimEntry->AssetPaths.Contains(StatRegPath.GetAssetPath()));
		TestTrue(TEXT("Sim bundle contains RuleSet"), SimEntry->AssetPaths.Contains(RuleSetPath.GetAssetPath()));
	}
#endif

	return true;
}

// 3. 软引用不级联硬加载测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_NoCascadingHardLoadTest,
	"CoreGAS.Character.AssetLoading.NoCascadingHardLoad",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_NoCascadingHardLoadTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UCGAS_CharacterClassInfo* ClassInfo = FCGAS_TestScaffold::CreateTransientClassInfo();
	if (!TestNotNull(TEXT("ClassInfo created"), ClassInfo)) return false;

	UCGAS_FullProfile* FullProfile = ClassInfo->GetOrCreateFullProfile();
	if (!TestNotNull(TEXT("FullProfile created"), FullProfile)) return false;

	const FSoftObjectPath FakeAbilityPath(TEXT("/Game/NonExistent/GA_Deferred.GA_Deferred_C"));
	FullProfile->DefaultAbilities.Add(FCGAS_GrantedAbility(TSoftClassPtr<UGameplayAbility>(FakeAbilityPath)));

	// 软指针在未被加载前，内部指向的指针必须为 nullptr (不产生硬级联)
	TestTrue(TEXT("AbilityClass is valid soft path"), FullProfile->DefaultAbilities[0].AbilityClass.ToSoftObjectPath().IsValid());
	TestNull(TEXT("AbilityClass object is not loaded synchronously without request"), FullProfile->DefaultAbilities[0].AbilityClass.Get());

	return true;
}

// 4. 角色就绪契约与同步/异步调度测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_CharacterReadinessContractTest,
	"CoreGAS.Character.AssetLoading.CharacterReadinessContract",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_CharacterReadinessContractTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_TestWorldScope WorldScope(EWorldType::Game);
	UWorld* World = WorldScope.GetWorld();
	if (!TestNotNull(TEXT("World created"), World)) return false;

	// 生成角色基类实例 (使用具体派生类 ACGAS_PlayerCharacter)
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	ACGAS_PlayerCharacter* TestChar = World->SpawnActor<ACGAS_PlayerCharacter>(ACGAS_PlayerCharacter::StaticClass(), SpawnParams);
	if (!TestNotNull(TEXT("Character spawned"), TestChar)) return false;

	UCGAS_TestDelegateTarget* DelegateTarget = NewObject<UCGAS_TestDelegateTarget>(GetTransientPackage());
	if (!TestNotNull(TEXT("DelegateTarget created"), DelegateTarget)) return false;
	TestChar->OnCharacterReady.AddDynamic(DelegateTarget, &UCGAS_TestDelegateTarget::OnCharacterReady);

	// 1. 初始未就绪检查
	TestFalse(TEXT("Character should not be ready initially"), TestChar->IsCharacterReady());
	TestEqual(TEXT("OnCharacterReady not broadcast initially"), DelegateTarget->CharacterReadyBroadcastCount, 0);

	// 2. 监听就绪广播
	TestChar->SetCharacterReady(true);
	TestTrue(TEXT("Character should now be ready"), TestChar->IsCharacterReady());
	TestEqual(TEXT("OnCharacterReady broadcast once on ready transition"), DelegateTarget->CharacterReadyBroadcastCount, 1);
	TestEqual(TEXT("OnCharacterReady passed matching character"), DelegateTarget->LastReadyCharacter.Get(), static_cast<ACGAS_CharacterBase*>(TestChar));

	// 3. 幂等保护：重复设置保持就绪且不重复广播
	TestChar->SetCharacterReady(true);
	TestTrue(TEXT("Character still ready"), TestChar->IsCharacterReady());
	TestEqual(TEXT("OnCharacterReady not duplicated on idempotent SetCharacterReady(true)"), DelegateTarget->CharacterReadyBroadcastCount, 1);

	// 4. 启动软引用加载 (当 ClassInfo 为空时直接就绪并再次触发广播)
	TestChar->SetCharacterReady(false);
	TestChar->CharacterClassInfoSoft = nullptr;
	TestChar->StartLoadingCharacterClass(false);
	TestTrue(TEXT("Character becomes ready immediately if ClassInfo is null"), TestChar->IsCharacterReady());
	TestEqual(TEXT("OnCharacterReady broadcast again after reset and null ClassInfo sync load"), DelegateTarget->CharacterReadyBroadcastCount, 2);
	TestEqual(TEXT("OnCharacterReady still references TestChar"), DelegateTarget->LastReadyCharacter.Get(), static_cast<ACGAS_CharacterBase*>(TestChar));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
