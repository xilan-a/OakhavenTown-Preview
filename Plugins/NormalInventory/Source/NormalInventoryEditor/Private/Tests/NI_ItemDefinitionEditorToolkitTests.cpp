// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Data/NI_ItemDefinition.h"
#include "Misc/Guid.h"
#include "Misc/ScopeExit.h"
#include "UObject/Package.h"
#include "Workbench/NI_ItemDefinitionEditorToolkit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FNI_ItemDefinitionEditorAuxiliaryObjectTest,
	"NormalInventory.Editor.ItemWorkbench.AuxiliaryObjectTracking",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_ItemDefinitionEditorAuxiliaryObjectTest::RunTest(
	const FString& Parameters)
{
	(void)Parameters;
	const FString TestId = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	UPackage* PrimaryPackage = CreatePackage(*FString::Printf(
		TEXT("/Engine/Transient/NI_ItemEditorPrimary_%s"), *TestId));
	UPackage* AuxiliaryPackage = CreatePackage(*FString::Printf(
		TEXT("/Engine/Transient/NI_ItemEditorAuxiliary_%s"), *TestId));
	UPackage* SecondAuxiliaryPackage = CreatePackage(*FString::Printf(
		TEXT("/Engine/Transient/NI_ItemEditorSecondAuxiliary_%s"), *TestId));
	UNI_ItemDefinition* Primary = NewObject<UNI_ItemDefinition>(
		PrimaryPackage, TEXT("Primary"), RF_Public | RF_Standalone);
	UNI_ItemDefinition* Auxiliary = NewObject<UNI_ItemDefinition>(
		AuxiliaryPackage, TEXT("Auxiliary"), RF_Public | RF_Standalone);
	UNI_ItemDefinition* SecondAuxiliary = NewObject<UNI_ItemDefinition>(
		SecondAuxiliaryPackage, TEXT("SecondAuxiliary"),
		RF_Public | RF_Standalone);

	ON_SCOPE_EXIT
	{
		auto CleanupAsset = [](UObject* Obj)
		{
			if (!IsValid(Obj)) return;
			Obj->ClearFlags(RF_Standalone);
			Obj->MarkAsGarbage();
		};
		CleanupAsset(Primary);
		CleanupAsset(Auxiliary);
		CleanupAsset(SecondAuxiliary);
	};

	if (!TestNotNull(TEXT("Primary ItemDefinition"), Primary) || !TestNotNull(TEXT("Auxiliary Definition"), Auxiliary) || !TestNotNull(TEXT("Second Auxiliary Definition"), SecondAuxiliary)) return false;

	PrimaryPackage->SetDirtyFlag(false);
	AuxiliaryPackage->SetDirtyFlag(false);
	SecondAuxiliaryPackage->SetDirtyFlag(false);

	TSharedRef<FNI_ItemDefinitionEditorToolkit> Toolkit = MakeShared<FNI_ItemDefinitionEditorToolkit>();
	Toolkit->SetPrimaryEditingObjectForTests(Primary);
	Toolkit->TrackEditingObject(Auxiliary);
	Toolkit->TrackEditingObject(Auxiliary);
	Toolkit->TrackEditingObject(SecondAuxiliary);
	Toolkit->TrackEditingObject(Primary);
	Toolkit->TrackEditingObject(nullptr);

	const int32 PrimaryObjectCount = Toolkit->GetPrimaryEditingObjectCountForTests();
	TestEqual(TEXT("Only the ItemDefinition remains a base editing object"), PrimaryObjectCount, 1);
	if (PrimaryObjectCount == 1)
	{
		TestEqual(TEXT("The base editor keeps the primary ItemDefinition"),
			Toolkit->GetPrimaryEditingObjectForTests(),
			static_cast<UObject*>(Primary));
	}
	TestEqual(TEXT("Distinct auxiliary definitions are tracked once each"),
		Toolkit->GetAuxiliaryEditingObjectCountForTests(), 2);

	// Clean auxiliary objects must NOT be returned as saveable or trigger dirty tab suffix
	TArray<UObject*> CleanSaveableObjects;
	Toolkit->GetSaveableObjects(CleanSaveableObjects);
	TestTrue(TEXT("The primary ItemDefinition remains saveable"), CleanSaveableObjects.Contains(Primary));
	TestFalse(TEXT("Clean auxiliary definition is excluded from save prompt"), CleanSaveableObjects.Contains(Auxiliary));
	TestFalse(TEXT("Clean second auxiliary definition is excluded from save prompt"), CleanSaveableObjects.Contains(SecondAuxiliary));
	TestTrue(TEXT("Clean packages produce empty tab suffix"), Toolkit->GetTabSuffix().IsEmpty());

	// Dirty auxiliary object IS included in GetSaveableObjects and shows '*' tab suffix
	AuxiliaryPackage->SetDirtyFlag(true);
	TArray<UObject*> DirtySaveableObjects;
	Toolkit->GetSaveableObjects(DirtySaveableObjects);
	TestTrue(TEXT("Dirty auxiliary definition is included in Ctrl+S"), DirtySaveableObjects.Contains(Auxiliary));
	TestFalse(TEXT("Clean second auxiliary definition remains excluded from Ctrl+S"), DirtySaveableObjects.Contains(SecondAuxiliary));
	TestEqual(TEXT("Dirty auxiliary asset sets tab suffix to '*'"), Toolkit->GetTabSuffix().ToString(), TEXT("*"));

	// UntrackEditingObject removes tracked object cleanly
	Toolkit->UntrackEditingObject(Auxiliary);
	TestEqual(TEXT("Untracking reduces auxiliary object count"), Toolkit->GetAuxiliaryEditingObjectCountForTests(), 1);
	TArray<UObject*> AfterUntrackSaveables;
	Toolkit->GetSaveableObjects(AfterUntrackSaveables);
	TestFalse(TEXT("Untracked auxiliary definition is excluded from saveables"), AfterUntrackSaveables.Contains(Auxiliary));

	// Garbage-marked auxiliary object is safely ignored
	SecondAuxiliaryPackage->SetDirtyFlag(true);
	SecondAuxiliary->ClearFlags(RF_Standalone);
	SecondAuxiliary->MarkAsGarbage();
	TArray<UObject*> AfterGarbageSaveables;
	Toolkit->GetSaveableObjects(AfterGarbageSaveables);
	TestFalse(TEXT("Garbage-marked auxiliary definition is excluded from saveables"), AfterGarbageSaveables.Contains(SecondAuxiliary));
	TestEqual(TEXT("Garbage-marked auxiliary definition is excluded from valid count"), Toolkit->GetAuxiliaryEditingObjectCountForTests(), 0);

	Toolkit->SetPrimaryEditingObjectForTests(nullptr);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
