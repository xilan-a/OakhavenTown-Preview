// Copyright @Xilan

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Data/NI_ItemDefinition.h"
#include "Localization/NI_EditorLoc.h"
#include "Misc/DataValidation.h"
#include "Misc/Guid.h"
#include "Misc/ScopeExit.h"
#include "NormalInventoryEditor.h"
#include "Types/NI_GameplayTags.h"
#include "Types/NI_ItemFragment.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"
#include "Widgets/Text/STextBlock.h"
#include "Workbench/NI_ItemEditorSectionProvider.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ItemDefinitionEditorFragmentKeyTest,
	"NormalInventory.Editor.ItemDefinition.ExactFragmentKey",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_ItemDefinitionEditorFragmentKeyTest::RunTest(
	const FString& Parameters)
{
	(void)Parameters;

	UNI_ItemDefinition* Definition = NewObject<UNI_ItemDefinition>();
	ON_SCOPE_EXIT
	{
		if (IsValid(Definition)) Definition->MarkAsGarbage();
	};
	if (!TestNotNull(TEXT("Transient ItemDefinition"), Definition)) return false;

	FNI_ItemFragment* First =
		Definition->FindOrAddMutableDefaultFragmentForEditor(
			FNI_TextFragment::StaticStruct(),
			FragmentTags::ItemNameFragment);
	TestNotNull(TEXT("First exact-key fragment is created"), First);

	FNI_ItemFragment* Reused =
		Definition->FindOrAddMutableDefaultFragmentForEditor(
			FNI_TextFragment::StaticStruct(),
			FragmentTags::ItemNameFragment);
	TestTrue(TEXT("Adding the same exact key is idempotent"),
		Reused == First);

	FNI_ItemFragment* ConflictingStruct =
		Definition->FindOrAddMutableDefaultFragmentForEditor(
			FNI_LabeledNumberFragment::StaticStruct(),
			FragmentTags::ItemNameFragment);
	TestNull(TEXT("A valid FragmentTag cannot be owned by another struct"),
		ConflictingStruct);

	TestEqual(TEXT("Wrong struct cannot remove the existing fragment"),
		Definition->RemoveDefaultFragmentsForEditor(
			FNI_LabeledNumberFragment::StaticStruct(),
			FragmentTags::ItemNameFragment),
		0);
	TestNotNull(TEXT("Failed removal leaves the original intact"),
		Definition->FindDefaultFragmentForEditor(
			FNI_TextFragment::StaticStruct(),
			FragmentTags::ItemNameFragment));

	TestEqual(TEXT("Unique exact key is removed once"),
		Definition->RemoveDefaultFragmentsForEditor(
			FNI_TextFragment::StaticStruct(),
			FragmentTags::ItemNameFragment),
		1);
	TestNull(TEXT("Removed exact key is no longer present"),
		Definition->FindDefaultFragmentForEditor(
			FNI_TextFragment::StaticStruct(),
			FragmentTags::ItemNameFragment));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_EditorLocBehaviorTest,
	"NormalInventory.Editor.Localization.GuardAndSwitch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_EditorLocBehaviorTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. Commandlet and non-editor environment guard
	TestFalse(TEXT("Commandlet environment must disable localization mutation"),
		FNI_EditorLoc::IsLocalizationAllowedForEnvironment(true, true));
	TestFalse(TEXT("Non-editor environment must disable localization mutation"),
		FNI_EditorLoc::IsLocalizationAllowedForEnvironment(false, false));
	TestTrue(TEXT("Interactive editor allows localization"),
		FNI_EditorLoc::IsLocalizationAllowedForEnvironment(false, true));

	// 2. Namespaced property lookup separates same-named properties across structs
	const FProperty* DefMaxStackProp = UNI_ItemDefinition::StaticClass()->FindPropertyByName(TEXT("MaxStackSize"));
	const FProperty* FragMaxStackProp = FNI_StackableFragment::StaticStruct()->FindPropertyByName(TEXT("MaxStackSize"));
	if (!TestNotNull(TEXT("UNI_ItemDefinition::MaxStackSize exists"), DefMaxStackProp)
		|| !TestNotNull(TEXT("FNI_StackableFragment::MaxStackSize exists"), FragMaxStackProp))
	{
		return false;
	}

	const FNI_EditorLocRow* DefRow = FNI_EditorLoc::FindPropertyRow(UNI_ItemDefinition::StaticClass(), DefMaxStackProp);
	const FNI_EditorLocRow* FragRow = FNI_EditorLoc::FindPropertyRow(FNI_StackableFragment::StaticStruct(), FragMaxStackProp);
	TestNotNull(TEXT("Namespaced UNI_ItemDefinition row resolves"), DefRow);
	TestNotNull(TEXT("Namespaced FNI_StackableFragment row resolves"), FragRow);
	if (DefRow && FragRow)
	{
		TestNotEqual(TEXT("Namespaced rows for MaxStackSize are distinct"),
			DefRow->Text_En.ToString(), FragRow->Text_En.ToString());
	}

	// 3. Language switching updates GetText/GetCategoryDisplayName without mutating FProperty DisplayName metadata
	const ENI_EditorLanguage SavedLanguage = FNI_EditorLoc::GetCurrentLanguage();
	const FString OriginalMetaDisplayName = DefMaxStackProp->GetMetaData(TEXT("DisplayName"));
	ON_SCOPE_EXIT
	{
		FNI_EditorLoc::SetLanguage(SavedLanguage);
	};

	FNI_EditorLoc::SetLanguage(ENI_EditorLanguage::English);
	TestEqual(TEXT("Language switches to English"), FNI_EditorLoc::GetCurrentLanguage(), ENI_EditorLanguage::English);
	TestEqual(TEXT("Section_Core resolves English text"),
		FNI_EditorLoc::GetText(TEXT("Section_Core")).ToString(), TEXT("Basic Information"));
	TestEqual(TEXT("Workbench category resolves English text"),
		FNI_EditorLoc::GetCategoryDisplayName(TEXT("Inventory|Assets")).ToString(), TEXT("Visual Presentation"));

	FNI_EditorLoc::SetLanguage(ENI_EditorLanguage::Chinese);
	TestEqual(TEXT("Language switches to Chinese"), FNI_EditorLoc::GetCurrentLanguage(), ENI_EditorLanguage::Chinese);
	TestEqual(TEXT("Section_Core resolves Chinese text"),
		FNI_EditorLoc::GetText(TEXT("Section_Core")).ToString(), TEXT("基础信息"));
	TestEqual(TEXT("Workbench category resolves Chinese text"),
		FNI_EditorLoc::GetCategoryDisplayName(TEXT("Inventory|Assets")).ToString(), TEXT("世界与手持表现"));

	TestEqual(TEXT("ApplyDetailsLocalization never mutates FProperty DisplayName metadata"),
		DefMaxStackProp->GetMetaData(TEXT("DisplayName")), OriginalMetaDisplayName);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ItemEditorPropertyFilterTest,
	"NormalInventory.Editor.PropertyFilter.GuidNarrowing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_ItemEditorPropertyFilterTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UScriptStruct* ScratchStruct = NewObject<UScriptStruct>(GetTransientPackage(), NAME_None, RF_Transient);
	FStrProperty* GuideProp = new FStrProperty(FFieldVariant(ScratchStruct), TEXT("Guide"));
	FStrProperty* GuidanceProp = new FStrProperty(FFieldVariant(ScratchStruct), TEXT("Guidance"));
	FStrProperty* GuidProp = new FStrProperty(FFieldVariant(ScratchStruct), TEXT("Guid"));
	FStrProperty* ItemGuidProp = new FStrProperty(FFieldVariant(ScratchStruct), TEXT("ItemGuid"));
	FStructProperty* StructGuidProp = new FStructProperty(FFieldVariant(ScratchStruct), TEXT("UniqueKey"));
	StructGuidProp->Struct = TBaseStructure<FGuid>::Get();

	GuideProp->SetPropertyFlags(CPF_Edit);
	GuidanceProp->SetPropertyFlags(CPF_Edit);
	GuidProp->SetPropertyFlags(CPF_Edit);
	ItemGuidProp->SetPropertyFlags(CPF_Edit);
	StructGuidProp->SetPropertyFlags(CPF_Edit);

	ON_SCOPE_EXIT
	{
		delete GuideProp;
		delete GuidanceProp;
		delete GuidProp;
		delete ItemGuidProp;
		delete StructGuidProp;
		if (IsValid(ScratchStruct)) ScratchStruct->MarkAsGarbage();
	};

	TestTrue(TEXT("'Guide' must stay visible (not false-positive Guid match)"),
		FNI_ItemEditorPropertyFilter::IsPropertyVisible(*GuideProp));
	TestTrue(TEXT("'Guidance' must stay visible (not false-positive Guid match)"),
		FNI_ItemEditorPropertyFilter::IsPropertyVisible(*GuidanceProp));
	TestFalse(TEXT("'Guid' must be hidden"),
		FNI_ItemEditorPropertyFilter::IsPropertyVisible(*GuidProp));
	TestFalse(TEXT("'ItemGuid' must be hidden"),
		FNI_ItemEditorPropertyFilter::IsPropertyVisible(*ItemGuidProp));
	TestFalse(TEXT("FGuid struct property must be hidden regardless of name"),
		FNI_ItemEditorPropertyFilter::IsPropertyVisible(*StructGuidProp));

	TSet<FName> ExtraHidden = { TEXT("Guide") };
	TestFalse(TEXT("AdditionalHiddenProperties hides listed property"),
		FNI_ItemEditorPropertyFilter::IsPropertyVisible(*GuideProp, {}, ExtraHidden));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_WorkbenchCustomDAGCSafetyTest,
	"NormalInventory.Editor.Workbench.CustomDAGCSafetyAndWidgetType",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_WorkbenchCustomDAGCSafetyTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	INormalInventoryEditorModule& Module = INormalInventoryEditorModule::Get();

	// 1. Non-workbench widget passed to module APIs must not crash or mis-cast
	TSharedRef<SWidget> ForeignWidget = SNew(STextBlock).Text(INVTEXT("NotAWorkbench"));
	TestEqual(TEXT("Non-workbench returns empty section IDs"),
		Module.GetWorkbenchAvailableSectionIds(ForeignWidget).Num(), 0);
	TestEqual(TEXT("Non-workbench returns NAME_None selected section"),
		Module.GetWorkbenchSelectedSectionId(ForeignWidget), NAME_None);
	TestNull(TEXT("Non-workbench returns null active content"),
		Module.GetWorkbenchActiveSectionContent(ForeignWidget).Get());
	Module.ActivateWorkbenchSection(ForeignWidget, TEXT("NI.Core"));
	Module.TriggerWorkbenchContextRefresh(ForeignWidget);

	// 2. Dynamic DataAsset UClass GC safety + unique SectionId with SlotTag
	const FString TestId = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	UPackage* TestPkg = CreatePackage(*FString::Printf(TEXT("/Engine/Transient/NI_CustomDA_%s"), *TestId));
	UNI_ItemDefinition* Definition = NewObject<UNI_ItemDefinition>(TestPkg, TEXT("TestDef"), RF_Public | RF_Standalone);
	UClass* DynamicDAClass = NewObject<UClass>(TestPkg, *FString::Printf(TEXT("DynamicTestDA_%s_C"), *TestId), RF_Public | RF_Transient);
	DynamicDAClass->SetSuperStruct(UDataAsset::StaticClass());
	DynamicDAClass->Bind();
	DynamicDAClass->StaticLink(true);

	ON_SCOPE_EXIT
	{
		if (IsValid(Definition))
		{
			Definition->ClearFlags(RF_Standalone);
			Definition->MarkAsGarbage();
		}
		if (IsValid(DynamicDAClass)) DynamicDAClass->MarkAsGarbage();
	};

	FNI_AssociatedDataAssetsFragment* Fragment = static_cast<FNI_AssociatedDataAssetsFragment*>(
		Definition->FindOrAddMutableDefaultFragmentForEditor(FNI_AssociatedDataAssetsFragment::StaticStruct()));
	if (!TestNotNull(TEXT("AssociatedDataAssetsFragment created"), Fragment)) return false;

	FNI_AssociatedDataAssetEntry EntryA;
	EntryA.AssetClass = DynamicDAClass;
	EntryA.SlotTag = FragmentTags::ItemNameFragment;
	Fragment->Entries.Add(EntryA);

	FNI_AssociatedDataAssetEntry EntryB;
	EntryB.AssetClass = DynamicDAClass;
	EntryB.SlotTag = FragmentTags::FlavorTextFragment;
	Fragment->Entries.Add(EntryB);

	TSharedRef<SWidget> Workbench = Module.CreateItemWorkbenchWidget(Definition);
	const TArray<FName> SectionIds = Module.GetWorkbenchAvailableSectionIds(Workbench);

	int32 CustomDACount = 0;
	FName FirstCustomSectionId = NAME_None;
	for (const FName& Id : SectionIds)
	{
		if (Id.ToString().StartsWith(TEXT("CustomDA_")))
		{
			++CustomDACount;
			if (FirstCustomSectionId.IsNone()) FirstCustomSectionId = Id;
		}
	}
	TestEqual(TEXT("Two entries with same class and distinct SlotTags produce two unique CustomDA sections"),
		CustomDACount, 2);
	TestTrue(TEXT("Advanced section is available"), SectionIds.Contains(TEXT("NI.Advanced")));

	// Activate CustomDA section, then invalidate the dynamic UClass (simulating BP delete/GC) and refresh safely
	if (!FirstCustomSectionId.IsNone())
	{
		Module.ActivateWorkbenchSection(Workbench, FirstCustomSectionId);
		TestEqual(TEXT("Selected section switches to CustomDA"),
			Module.GetWorkbenchSelectedSectionId(Workbench), FirstCustomSectionId);
		TestNotNull(TEXT("Active section content is constructed"),
			Module.GetWorkbenchActiveSectionContent(Workbench).Get());
	}

	DynamicDAClass->MarkAsGarbage();
	Module.TriggerWorkbenchContextRefresh(Workbench);

	Module.ActivateWorkbenchSection(Workbench, TEXT("NI.Advanced"));
	TestEqual(TEXT("Selected section switches to NI.Advanced"),
		Module.GetWorkbenchSelectedSectionId(Workbench), FName(TEXT("NI.Advanced")));
	TestNotNull(TEXT("NI.Advanced builds full details view safely"),
		Module.GetWorkbenchActiveSectionContent(Workbench).Get());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_WorkbenchValidationAndConflictTest,
	"NormalInventory.Editor.Workbench.ValidationAndConflictDetection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_WorkbenchValidationAndConflictTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	INormalInventoryEditorModule& Module = INormalInventoryEditorModule::Get();
	const FString TestId = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	UPackage* PkgA = CreatePackage(*FString::Printf(TEXT("/Engine/Transient/NI_ConflictA_%s"), *TestId));
	UPackage* PkgB = CreatePackage(*FString::Printf(TEXT("/Engine/Transient/NI_ConflictB_%s"), *TestId));
	UNI_ItemDefinition* DefA = NewObject<UNI_ItemDefinition>(PkgA, TEXT("DefA"), RF_Public | RF_Standalone);
	UNI_ItemDefinition* DefB = NewObject<UNI_ItemDefinition>(PkgB, TEXT("DefB"), RF_Public | RF_Standalone);

	ON_SCOPE_EXIT
	{
		auto Cleanup = [](UObject* Obj)
		{
			if (!IsValid(Obj)) return;
			Obj->ClearFlags(RF_Standalone);
			Obj->MarkAsGarbage();
		};
		Cleanup(DefA);
		Cleanup(DefB);
	};

	if (!TestNotNull(TEXT("DefA"), DefA) || !TestNotNull(TEXT("DefB"), DefB)) return false;

	// 1. Missing ItemTag fails validation
	{
		FDataValidationContext MissingTagContext;
		const EDataValidationResult Result = Module.ValidateItemDefinition(DefA, MissingTagContext);
		TestEqual(TEXT("Missing ItemTag fails validation"), Result, EDataValidationResult::Invalid);
		TestTrue(TEXT("Missing ItemTag emits at least one error"), MissingTagContext.GetNumErrors() > 0);
	}

	// 2. Duplicate in-memory ItemTag across two definitions fails validation
	DefA->SetItemTagForEditor(GameItems::Quest::Relic);
	DefB->SetItemTagForEditor(GameItems::Quest::Relic);
	{
		FDataValidationContext ConflictContext;
		const EDataValidationResult Result = Module.ValidateItemDefinition(DefA, ConflictContext);
		TestEqual(TEXT("Duplicate in-memory ItemTag fails validation"), Result, EDataValidationResult::Invalid);
		TestTrue(TEXT("Duplicate tag emits conflict error"), ConflictContext.GetNumErrors() > 0);
	}

	// 3. Assigning a unique tag resolves the conflict
	DefB->SetItemTagForEditor(GameItems::Tools::Torch);
	{
		FDataValidationContext CleanContext;
		const EDataValidationResult Result = Module.ValidateItemDefinition(DefA, CleanContext);
		TestEqual(TEXT("Unique ItemTag passes validation"), Result, EDataValidationResult::Valid);
		TestEqual(TEXT("No validation errors remain"), CleanContext.GetNumErrors(), 0u);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
