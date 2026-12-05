// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/SDQ_PlayerQuestComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameplayTagContainer.h"
#include "Types/SDQ_Tags.h"

namespace
{
	FGameplayTag GetRelTestNPCTag()
	{
		return SDQ_Tags::NPC::Blacksmith;
	}

	FGameplayTag GetRelTestOtherTag()
	{
		return SDQ_Tags::Quest::Location::Forge;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_RelationshipSubsystem_InitialValueZeroTest,
	"SimpleDialogue_Quest.Relationship.InitialValueZero",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_RelationshipSubsystem_InitialValueZeroTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("TestWorld_RelInit"), GetTransientPackage());
	if (!TestNotNull(TEXT("World allocation"), World)) return false;

	AActor* OwnerActor = World->SpawnActor<AActor>();
	USDQ_PlayerQuestComponent* PQC = NewObject<USDQ_PlayerQuestComponent>(OwnerActor);
	PQC->RegisterComponent();

	FGameplayTag TestTag = GetRelTestNPCTag();
	if (!TestTrue(TEXT("Tag is valid"), TestTag.IsValid()))
	{
		World->DestroyWorld(true);
		return false;
	}

	const int32 Val = PQC->GetRelationship(TestTag);
	TestEqual(TEXT("Initial value should be 0"), Val, 0);

	World->DestroyWorld(true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_RelationshipSubsystem_SetAndGetTest,
	"SimpleDialogue_Quest.Relationship.SetAndGet",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_RelationshipSubsystem_SetAndGetTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("TestWorld_RelSetGet"), GetTransientPackage());
	if (!TestNotNull(TEXT("World allocation"), World)) return false;

	AActor* OwnerActor = World->SpawnActor<AActor>();
	USDQ_PlayerQuestComponent* PQC = NewObject<USDQ_PlayerQuestComponent>(OwnerActor);
	PQC->RegisterComponent();

	FGameplayTag TestTag = GetRelTestNPCTag();
	if (!TestTrue(TEXT("Tag is valid"), TestTag.IsValid()))
	{
		World->DestroyWorld(true);
		return false;
	}

	PQC->SetRelationship(TestTag, 50);
	const int32 Val = PQC->GetRelationship(TestTag);
	TestEqual(TEXT("Value should be 50 after set"), Val, 50);

	World->DestroyWorld(true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_RelationshipSubsystem_ModifyTest,
	"SimpleDialogue_Quest.Relationship.Modify",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_RelationshipSubsystem_ModifyTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("TestWorld_RelModify"), GetTransientPackage());
	if (!TestNotNull(TEXT("World allocation"), World)) return false;

	AActor* OwnerActor = World->SpawnActor<AActor>();
	USDQ_PlayerQuestComponent* PQC = NewObject<USDQ_PlayerQuestComponent>(OwnerActor);
	PQC->RegisterComponent();

	FGameplayTag TestTag = GetRelTestNPCTag();
	if (!TestTrue(TEXT("Tag is valid"), TestTag.IsValid()))
	{
		World->DestroyWorld(true);
		return false;
	}

	PQC->SetRelationship(TestTag, 10);
	PQC->AddRelationship(TestTag, -15);

	const int32 Val = PQC->GetRelationship(TestTag);
	TestEqual(TEXT("Value should be -5 after modify"), Val, -5);

	World->DestroyWorld(true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_RelationshipSubsystem_SetAllTest,
	"SimpleDialogue_Quest.Relationship.SetAll",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_RelationshipSubsystem_SetAllTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("TestWorld_RelSetAll"), GetTransientPackage());
	if (!TestNotNull(TEXT("World allocation"), World)) return false;

	AActor* OwnerActor = World->SpawnActor<AActor>();
	USDQ_PlayerQuestComponent* PQC = NewObject<USDQ_PlayerQuestComponent>(OwnerActor);
	PQC->RegisterComponent();

	FGameplayTag TagA = GetRelTestNPCTag();
	FGameplayTag TagB = GetRelTestOtherTag();
	if (!TestTrue(TEXT("Tags are valid"), TagA.IsValid() && TagB.IsValid()))
	{
		World->DestroyWorld(true);
		return false;
	}

	TMap<FGameplayTag, int32> InputMap;
	InputMap.Add(TagA, 100);
	InputMap.Add(TagB, 200);

	PQC->SetAllRelationships(InputMap);

	TMap<FGameplayTag, int32> OutputMap = PQC->GetAllRelationships();
	TestEqual(TEXT("Output map size is 2"), OutputMap.Num(), 2);
	TestEqual(TEXT("TagA relationship in output map is 100"), OutputMap.FindRef(TagA), 100);
	TestEqual(TEXT("TagB relationship in output map is 200"), OutputMap.FindRef(TagB), 200);

	World->DestroyWorld(true);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
