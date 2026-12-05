// Copyright Cooker. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Ports/CGAS_AttributeSourceInterface.h"
#include "Solvers/CGAS_AttributeLibrary.h"
#include "Types/CGAS_Tags.h"
#include "Components/Submodules/CGAS_VitalSet.h"
#include "Components/Submodules/CGAS_ResourceSet.h"
#include "Components/SGAS_NPCComponent.h"
#include "Data/SGAS_StatRegistry.h"
#include "Components/CGAS_AbilitySystemComponent.h"
#include "Tests/CGAS_TestScaffold.h"

// 1. FullGAS 后端读取测试 (绝对值与归一化)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_AttributeSourceFullGASTest,
	"CoreGAS.AttributeSource.FullGAS.VitalSetRead",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_AttributeSourceFullGASTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_TestWorldScope WorldScope(EWorldType::Game);
	UWorld* World = WorldScope.GetWorld();
	if (!TestNotNull(TEXT("World created"), World)) return false;

	AActor* TestActor = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("TestActor spawned"), TestActor)) return false;

	UCGAS_AbilitySystemComponent* ASC = NewObject<UCGAS_AbilitySystemComponent>(TestActor);
	if (!TestNotNull(TEXT("ASC created"), ASC)) return false;
	ASC->RegisterComponent();
	TestActor->AddInstanceComponent(ASC);

	UCGAS_VitalSet* VitalSet = NewObject<UCGAS_VitalSet>(TestActor);
	if (!TestNotNull(TEXT("VitalSet created"), VitalSet)) return false;
	ASC->AddAttributeSetSubobject(VitalSet);
	ASC->InitAbilityActorInfo(TestActor, TestActor);

	VitalSet->SetMaxHealth(200.0f);
	VitalSet->SetHealth(150.0f);

	ICGAS_AttributeSource* Source = Cast<ICGAS_AttributeSource>(ASC);
	if (!TestNotNull(TEXT("ASC implements ICGAS_AttributeSource"), Source)) return false;

	// 读取绝对值
	float HealthVal = 0.0f;
	const FGameplayTag HealthTag = CGAS_Tags::Attribute::Vital::Health;
	TestTrue(TEXT("GetAttributeValue succeeds for Health"), Source->GetAttributeValue(HealthTag, HealthVal));
	TestEqual(TEXT("Health absolute value matches"), HealthVal, 150.0f);

	// 读取归一化比例 (150 / 200 = 0.75)
	float NormalizedHealth = 0.0f;
	TestTrue(TEXT("GetAttributeNormalized succeeds for Health"), Source->GetAttributeNormalized(HealthTag, NormalizedHealth));
	TestNearlyEqual(TEXT("Health normalized matches"), NormalizedHealth, 0.75f, 0.001f);

	// 跨系统别名对齐读取
	float SimHealthVal = 0.0f;
	const FGameplayTag SimHealthTag = CGAS_Tags::Sim::Stat::Health;
	TestTrue(TEXT("GetAttributeValue succeeds with Sim.Stat.Health alias"), Source->GetAttributeValue(SimHealthTag, SimHealthVal));
	TestEqual(TEXT("Sim alias health matches"), SimHealthVal, 150.0f);

	return true;
}

// 2. FullGAS 状态标签与事件测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_AttributeSourceFullGASTagsTest,
	"CoreGAS.AttributeSource.FullGAS.TagsAndEvents",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_AttributeSourceFullGASTagsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_TestWorldScope WorldScope(EWorldType::Game);
	UWorld* World = WorldScope.GetWorld();
	if (!TestNotNull(TEXT("World created"), World)) return false;

	AActor* TestActor = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("TestActor spawned"), TestActor)) return false;

	UCGAS_AbilitySystemComponent* ASC = NewObject<UCGAS_AbilitySystemComponent>(TestActor);
	if (!TestNotNull(TEXT("ASC created"), ASC)) return false;
	ASC->RegisterComponent();
	ASC->InitAbilityActorInfo(TestActor, TestActor);

	ICGAS_AttributeSource* Source = Cast<ICGAS_AttributeSource>(ASC);
	if (!TestNotNull(TEXT("Source valid"), Source)) return false;

	const FGameplayTag StateTag = CGAS_Tags::Sim::State::Hungry;
	TestFalse(TEXT("Initially does not have state tag"), Source->HasStateTag(StateTag));

	bool bTagEventFired = false;
	bool bEventAddedState = false;
	Source->GetOnStateTagChangedNative().AddLambda([&](FGameplayTag Tag, bool bAdded)
	{
		if (Tag == StateTag)
		{
			bTagEventFired = true;
			bEventAddedState = bAdded;
		}
	});

	// 添加 Tag
	ASC->AddLooseGameplayTag(StateTag);
	TestTrue(TEXT("Now has state tag"), Source->HasStateTag(StateTag));
	TestTrue(TEXT("Tag changed event fired on add"), bTagEventFired);
	TestTrue(TEXT("Event reported added"), bEventAddedState);

	// 移除 Tag
	bTagEventFired = false;
	ASC->RemoveLooseGameplayTag(StateTag);
	TestFalse(TEXT("Tag successfully removed"), Source->HasStateTag(StateTag));
	TestTrue(TEXT("Tag changed event fired on remove"), bTagEventFired);
	TestFalse(TEXT("Event reported removed"), bEventAddedState);

	return true;
}

// 3. SimGAS 后端读取测试 (绝对值与归一化)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_AttributeSourceSimGASTest,
	"CoreGAS.AttributeSource.SimGAS.StatRead",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_AttributeSourceSimGASTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_TestWorldScope WorldScope(EWorldType::Game);
	UWorld* World = WorldScope.GetWorld();
	if (!TestNotNull(TEXT("World created"), World)) return false;

	AActor* TestActor = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("TestActor spawned"), TestActor)) return false;

	USGAS_NPCComponent* NPCComp = NewObject<USGAS_NPCComponent>(TestActor);
	if (!TestNotNull(TEXT("NPCComp created"), NPCComp)) return false;
	NPCComp->RegisterComponent();

	ICGAS_AttributeSource* Source = Cast<ICGAS_AttributeSource>(NPCComp);
	if (!TestNotNull(TEXT("NPCComponent implements ICGAS_AttributeSource"), Source)) return false;

	// 设置 Hunger = 100
	NPCComp->SetStat(ESGAS_Stat::Hunger, 100);

	const FGameplayTag HungerTag = FSGAS_StatId::FromLegacyEnum(ESGAS_Stat::Hunger).GetTag();
	float Val = 0.0f;
	TestTrue(TEXT("GetAttributeValue succeeds for Hunger"), Source->GetAttributeValue(HungerTag, Val));
	TestEqual(TEXT("Hunger absolute value matches"), Val, 100.0f);

	float Norm = 0.0f;
	TestTrue(TEXT("GetAttributeNormalized succeeds for Hunger"), Source->GetAttributeNormalized(HungerTag, Norm));
	TestNearlyEqual(TEXT("Hunger normalized matches 100/255"), Norm, 100.0f / 255.0f, 0.001f);

	return true;
}

// 4. 蓝图函数库门面多态解析测试 (UCGAS_AttributeLibrary)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_AttributeLibraryPolymorphicTest,
	"CoreGAS.AttributeSource.Library.PolymorphicResolution",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_AttributeLibraryPolymorphicTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_TestWorldScope WorldScope(EWorldType::Game);
	UWorld* World = WorldScope.GetWorld();
	if (!TestNotNull(TEXT("World created"), World)) return false;

	// 1. 测试 FullGAS Actor
	AActor* FullActor = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("FullActor spawned"), FullActor)) return false;
	UCGAS_AbilitySystemComponent* ASC = NewObject<UCGAS_AbilitySystemComponent>(FullActor);
	if (!TestNotNull(TEXT("ASC created"), ASC)) return false;
	ASC->RegisterComponent();
	FullActor->AddInstanceComponent(ASC);
	UCGAS_VitalSet* VitalSet = NewObject<UCGAS_VitalSet>(FullActor);
	if (!TestNotNull(TEXT("VitalSet created"), VitalSet)) return false;
	ASC->AddAttributeSetSubobject(VitalSet);
	ASC->InitAbilityActorInfo(FullActor, FullActor);
	VitalSet->SetMaxHealth(100.0f);
	VitalSet->SetHealth(80.0f);

	TScriptInterface<ICGAS_AttributeSource> FullSource = UCGAS_AttributeLibrary::FindAttributeSource(FullActor);
	TestNotNull(TEXT("FullActor source resolved"), FullSource.GetInterface());

	float FullHealth = 0.0f;
	const FGameplayTag HealthTag = CGAS_Tags::Attribute::Vital::Health;
	TestTrue(TEXT("Library reads FullActor Health"), UCGAS_AttributeLibrary::GetAttributeValue(FullActor, HealthTag, FullHealth));
	TestEqual(TEXT("Library FullActor Health value"), FullHealth, 80.0f);

	float FullNorm = 0.0f;
	TestTrue(TEXT("Library reads FullActor Health norm"), UCGAS_AttributeLibrary::GetAttributeNormalized(FullActor, HealthTag, FullNorm));
	TestNearlyEqual(TEXT("Library FullActor Health norm matches"), FullNorm, 0.8f, 0.001f);

	// 2. 测试 SimGAS Actor
	AActor* SimActor = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("SimActor spawned"), SimActor)) return false;
	USGAS_NPCComponent* NPCComp = NewObject<USGAS_NPCComponent>(SimActor);
	if (!TestNotNull(TEXT("NPCComp created"), NPCComp)) return false;
	NPCComp->RegisterComponent();
	SimActor->AddInstanceComponent(NPCComp);
	NPCComp->SetStat(ESGAS_Stat::Mood, 204);

	TScriptInterface<ICGAS_AttributeSource> SimSource = UCGAS_AttributeLibrary::FindAttributeSource(SimActor);
	TestNotNull(TEXT("SimActor source resolved"), SimSource.GetInterface());

	float SimMood = 0.0f;
	const FGameplayTag MoodTag = FSGAS_StatId::FromLegacyEnum(ESGAS_Stat::Mood).GetTag();
	TestTrue(TEXT("Library reads SimActor Mood"), UCGAS_AttributeLibrary::GetAttributeValue(SimActor, MoodTag, SimMood));
	TestEqual(TEXT("Library SimActor Mood value"), SimMood, 204.0f);

	float SimNorm = 0.0f;
	TestTrue(TEXT("Library reads SimActor Mood norm"), UCGAS_AttributeLibrary::GetAttributeNormalized(SimActor, MoodTag, SimNorm));
	TestNearlyEqual(TEXT("Library SimActor Mood norm matches"), SimNorm, 204.0f / 255.0f, 0.001f);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
