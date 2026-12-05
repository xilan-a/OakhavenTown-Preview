// Copyright Cooker Project. All Rights Reserved.

#include "Library/EGA_ProvingGroundsAssetLibrary.h"

#include "AI/EGA_StateTreeTasks.h"
#include "Actors/EGA_ProvingGroundsBuilder.h"
#include "ActorFactories/ActorFactory.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Builders/CubeBuilder.h"
#include "Components/ActorComponent.h"
#include "Components/EGA_AgentComponent.h"
#include "Components/StateTreeAIComponentSchema.h"
#include "Components/StateTreeComponentSchema.h"
#include "Conditions/StateTreeCommonConditions.h"
#include "Data/EGA_CharacterCardDataAsset.h"
#include "Data/EGA_LorebookDataAsset.h"
#include "Data/EGA_SkillDataAsset.h"
#include "Editor.h"
#include "EmbodiedGameAgent.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/EGA_ProvingGroundsGameMode.h"
#include "Framework/EGA_SandboxArenaManager.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/FileManager.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "NavMesh/NavMeshBoundsVolume.h"
#include "NavMesh/RecastNavMesh.h"
#include "NavigationSystem.h"
#include "PropertyBindingPath.h"
#include "Settings/EGA_ConfigDataAsset.h"
#include "StateTree.h"
#include "StateTreeCompiler.h"
#include "StateTreeCompilerLog.h"
#include "StateTreeEditorData.h"
#include "StateTreeEditorModule.h"
#include "StateTreeEditorNode.h"
#include "StateTreeEditorPropertyBindings.h"
#include "StateTreeEditorSchema.h"
#include "StateTreeExecutionTypes.h"
#include "StateTreeState.h"
#include "StateTreeTypes.h"
#include "StructUtils/PropertyBag.h"
#include "Tasks/StateTreeMoveToTask.h"
#include "ThumbnailRendering/WorldThumbnailInfo.h"
#include "Types/EGA_ActionPlanTypes.h"
#include "Types/EGA_Tags.h"
#include "UObject/Linker.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

namespace EGA_ProvingGroundsAssetInternal
{
	template <typename TAssetClass>
	static TAssetClass* CreateOrReusePackageAsset(
		const TCHAR* PackagePath,
		const TCHAR* AssetName,
		UPackage*& OutPackage)
	{
		OutPackage = nullptr;
		if (!PackagePath || !AssetName) return nullptr;

		const FString AssetFilename = FPackageName::LongPackageNameToFilename(
			PackagePath,
			FPackageName::GetAssetPackageExtension());
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(AssetFilename), true);

		if (UPackage* ExistingLoadedPkg = FindObject<UPackage>(nullptr, PackagePath))
		{
			ResetLoaders(ExistingLoadedPkg);
		}
		if (IFileManager::Get().FileExists(*AssetFilename))
		{
			IFileManager::Get().Delete(*AssetFilename, false, true, true);
		}

		OutPackage = CreatePackage(PackagePath);
		if (!OutPackage) return nullptr;
		OutPackage->MarkAsFullyLoaded();

		TAssetClass* Asset = FindObject<TAssetClass>(OutPackage, AssetName);
		if (!Asset)
		{
			if (UObject* ConflictingObj = StaticFindObjectFast(UObject::StaticClass(), OutPackage, AssetName))
			{
				ConflictingObj->Rename(
					nullptr,
					GetTransientPackage(),
					REN_DontCreateRedirectors | REN_NonTransactional);
			}
			Asset = NewObject<TAssetClass>(OutPackage, AssetName, RF_Public | RF_Standalone | RF_Transactional);
		}
		else
		{
			Asset->SetFlags(RF_Public | RF_Standalone | RF_Transactional);
		}

		return Asset;
	}

	static bool SaveDataAssetPackageToDisk(UPackage* Package, UObject* Asset)
	{
		if (!Package || !Asset) return false;

		Package->MarkPackageDirty();
		FAssetRegistryModule::AssetCreated(Asset);

		const FString PackageFilename = FPackageName::LongPackageNameToFilename(
			Package->GetName(),
			FPackageName::GetAssetPackageExtension());
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(PackageFilename), true);

		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		SaveArgs.SaveFlags = SAVE_NoError;
		const bool bSaved = UPackage::SavePackage(Package, Asset, *PackageFilename, SaveArgs);
		if (!bSaved) return false;

		if (FModuleManager::Get().IsModuleLoaded(TEXT("AssetRegistry")))
		{
			FAssetRegistryModule& AssetRegistryModule = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
			AssetRegistryModule.Get().ScanModifiedAssetFiles(
				{ PackageFilename },
				UE::AssetRegistry::EScanFlags::IgnoreInvalidPathWarning);
		}

		return IFileManager::Get().FileSize(*PackageFilename) > 0;
	}

	static bool SetReflectedEnumProperty(UObject* Object, const TCHAR* PropertyName, uint8 RawValue)
	{
		if (!Object || !PropertyName) return false;
		FProperty* Property = Object->GetClass()->FindPropertyByName(PropertyName);
		if (!Property) return false;

		void* ValuePtr = Property->ContainerPtrToValuePtr<void>(Object);
		if (const FEnumProperty* EnumProp = CastField<FEnumProperty>(Property))
		{
			if (const FNumericProperty* UnderlyingProp = EnumProp->GetUnderlyingProperty())
			{
				UnderlyingProp->SetIntPropertyValue(ValuePtr, static_cast<int64>(RawValue));
				return true;
			}
		}
		if (const FByteProperty* ByteProp = CastField<FByteProperty>(Property))
		{
			ByteProp->SetPropertyValue(ValuePtr, RawValue);
			return true;
		}
		return false;
	}

	static void BindNodeOutputToStateParam(
		UStateTreeEditorData& EditorData,
		const FStateTreeEditorNode& SourceNode,
		const TCHAR* SourcePropName,
		const UStateTreeState& ParamOwnerState,
		const TCHAR* ParamName)
	{
		if (FStateTreeEditorPropertyBindings* Bindings = EditorData.GetPropertyEditorBindings())
		{
			// StateTree OutputBinding stores CopyDestination (Param) as SourcePath and TaskOutput as TargetPath.
			Bindings->AddOutputBinding(
				FPropertyBindingPath(ParamOwnerState.Parameters.ID, ParamName),
				FPropertyBindingPath(SourceNode.ID, SourcePropName));
		}
	}

	static void BindStateParamToNodeInput(
		UStateTreeEditorData& EditorData,
		const UStateTreeState& ParamOwnerState,
		const TCHAR* ParamName,
		const FStateTreeEditorNode& TargetNode,
		const TCHAR* TargetPropName)
	{
		EditorData.AddPropertyBinding(
			FPropertyBindingPath(ParamOwnerState.Parameters.ID, ParamName),
			FPropertyBindingPath(TargetNode.ID, TargetPropName));
	}

	static void ConfigureFearCondition(
		UStateTreeEditorData& EditorData,
		const FStateTreeEditorNode& BrainEvalNode,
		TStateTreeEditorNode<FEGA_StateTreeCondition_CheckBrainFloat>& Cond,
		EEGA_FloatCompareOperator Operator,
		float Threshold,
		EStateTreeExpressionOperand Operand = EStateTreeExpressionOperand::And)
	{
		Cond.ExpressionOperand = Operand;
		Cond.GetInstanceData().Metric = EEGA_BrainFloatMetric::ParameterValue;
		Cond.GetInstanceData().Operator = Operator;
		Cond.GetInstanceData().Threshold = Threshold;
		EditorData.AddPropertyBinding(BrainEvalNode, TEXT("FearScore"), Cond, TEXT("LeftValue"));
	}

	static void ConfigureBoolCondition(
		UStateTreeEditorData& EditorData,
		const FStateTreeEditorNode& BrainEvalNode,
		const TCHAR* EvalBoolPropName,
		TStateTreeEditorNode<FStateTreeCompareBoolCondition>& Cond,
		bool bExpected,
		EStateTreeExpressionOperand Operand = EStateTreeExpressionOperand::And)
	{
		Cond.ExpressionOperand = Operand;
		Cond.GetInstanceData().bRight = bExpected;
		EditorData.AddPropertyBinding(BrainEvalNode, EvalBoolPropName, Cond, TEXT("bLeft"));
	}

	template <typename TTask>
	static TStateTreeEditorNode<TTask>& AddNamedTask(UStateTreeState& State, const TCHAR* NodeName)
	{
		TStateTreeEditorNode<TTask>& Node = State.AddTask<TTask>();
		Node.GetNode().Name = FName(NodeName);
		return Node;
	}

	static TStateTreeEditorNode<FEGA_StateTreeTask_ResolveIntentTarget>& AddResolveAndMoveTasks(
		UStateTreeEditorData& EditorData,
		UStateTreeState& TargetState,
		const FName LookupKey,
		const float SearchRadiusCm,
		const float AcceptableRadius,
		const bool bAllowPartialPath,
		const bool bTrackMovingGoal = false,
		const bool bBindTargetActor = false,
		const float FleeDistanceCm = 1100.0f)
	{
		TargetState.TasksCompletion = EStateTreeTaskCompletionType::All;

		TStateTreeEditorNode<FEGA_StateTreeTask_ResolveIntentTarget>& ResolveTask =
			AddNamedTask<FEGA_StateTreeTask_ResolveIntentTarget>(TargetState, TEXT("ResolveIntentTarget"));
		FEGA_StateTreeTask_ResolveIntentTargetInstanceData& ResolveData = ResolveTask.GetInstanceData();
		ResolveData.TargetLookupKey = LookupKey;
		ResolveData.SearchRadiusCm = SearchRadiusCm;
		ResolveData.FleeDistanceCm = FleeDistanceCm;

		TStateTreeEditorNode<FStateTreeMoveToTask>& MoveTask =
			AddNamedTask<FStateTreeMoveToTask>(TargetState, TEXT("MoveToTarget"));
		FStateTreeMoveToTaskInstanceData& MoveData = MoveTask.GetInstanceData();
		MoveData.TargetActor = nullptr;
		MoveData.AcceptableRadius = AcceptableRadius;
		MoveData.bAllowPartialPath = bAllowPartialPath;
		MoveData.bTrackMovingGoal = bTrackMovingGoal;
		MoveData.bRequireNavigableEndLocation = !bAllowPartialPath;
		MoveData.bProjectGoalLocation = true;

		EditorData.AddPropertyBinding(ResolveTask, TEXT("ResolvedTargetLocation"), MoveTask, TEXT("Destination"));
		if (bBindTargetActor)
		{
			EditorData.AddPropertyBinding(ResolveTask, TEXT("ResolvedTargetActor"), MoveTask, TEXT("TargetActor"));
		}

		return ResolveTask;
	}

	static void AddReturnToDialogueOrDailyTransitions(
		UStateTreeEditorData& EditorData,
		const FStateTreeEditorNode& BrainEvalNode,
		UStateTreeState& FromState,
		const EStateTreeTransitionTrigger Trigger,
		const UStateTreeState& ActiveDialogueState,
		const UStateTreeState& DailyLifeState)
	{
		FStateTreeTransition& DialogueTransition = FromState.AddTransition(
			Trigger,
			EStateTreeTransitionType::GotoState,
			&ActiveDialogueState);
		DialogueTransition.Priority = EStateTreeTransitionPriority::Normal;
		ConfigureBoolCondition(
			EditorData,
			BrainEvalNode,
			TEXT("bIsInActiveConversation"),
			DialogueTransition.AddConditionWithOuter<FStateTreeCompareBoolCondition>(&FromState),
			true);

		FStateTreeTransition& DailyTransition = FromState.AddTransition(
			Trigger,
			EStateTreeTransitionType::GotoState,
			&DailyLifeState);
		DailyTransition.Priority = EStateTreeTransitionPriority::Normal;
	}

	static FEGA_MCPToolParamDescriptor MakeToolParam(
		const TCHAR* InName,
		const TCHAR* InType,
		const TCHAR* InDescription,
		bool bInRequired = true)
	{
		FEGA_MCPToolParamDescriptor Param;
		Param.ParamName = InName;
		Param.ParamType = InType;
		Param.Description = InDescription;
		Param.bRequired = bInRequired;
		return Param;
	}

	static FEGA_PersonaOverrideRule MakeOverrideRule(
		const FGameplayTag& InTag,
		int32 InPriority,
		const TCHAR* InSnippet)
	{
		FEGA_PersonaOverrideRule Rule;
		Rule.ConditionTag = InTag;
		Rule.Priority = InPriority;
		Rule.OverridePromptSnippet = InSnippet;
		return Rule;
	}
}

UEGA_ConfigDataAsset* UEGA_ProvingGroundsAssetLibrary::GenerateDefaultConfigAsset()
{
	UPackage* Pkg = nullptr;
	UEGA_ConfigDataAsset* ConfigAsset = EGA_ProvingGroundsAssetInternal::CreateOrReusePackageAsset<UEGA_ConfigDataAsset>(
		TEXT("/EmbodiedGameAgent/Settings/DA_EGA_DefaultConfig"),
		TEXT("DA_EGA_DefaultConfig"),
		Pkg);
	if (!ConfigAsset) return nullptr;

	ConfigAsset->PresetDisplayName = FText::FromString(TEXT("Embodied Game Agent — Realistic Showcase Preset (旗舰写实预设)"));
	ConfigAsset->Config = FEGA_FeatureConfig::MakeRealisticPreset();

	if (!EGA_ProvingGroundsAssetInternal::SaveDataAssetPackageToDisk(Pkg, ConfigAsset)) return nullptr;
	return ConfigAsset;
}

bool UEGA_ProvingGroundsAssetLibrary::GenerateShowcaseCharacterCards(TArray<UEGA_CharacterCardDataAsset*>& OutCards)
{
	OutCards.Reset();

	struct FCardBuildSpec
	{
		const TCHAR* PackagePath;
		const TCHAR* AssetName;
		FName NpcId;
		const TCHAR* DisplayName;
		const TCHAR* CorePersona;
		TArray<FEGA_PersonaOverrideRule> EvolutionRules;
		FGameplayTagContainer WorldAwarenessTags;
		TArray<FEGA_PersonaOverrideRule> WorldRules;
		FGameplayTagContainer KnowledgePermissions;
	};

	TArray<FCardBuildSpec> Specs;
	Specs.Reserve(5);

	// 1. Innkeeper Tom (Zone 1)
	{
		FCardBuildSpec Spec;
		Spec.PackagePath = TEXT("/EmbodiedGameAgent/Data/Cards/DA_EGA_Card_InnkeeperTom");
		Spec.AssetName = TEXT("DA_EGA_Card_InnkeeperTom");
		Spec.NpcId = TEXT("NPC_InnkeeperTom");
		Spec.DisplayName = TEXT("酒馆老板·老汤姆");
		Spec.CorePersona = TEXT("你是橡木桶酒馆老掌柜老汤姆，豪爽精明、极重信誉。常擦拭酒杯招呼旅人，对后院地窖陈年橡木麦酒最为自豪；绝不捏造未亲见之事，遇酒窖锁死必坦诚说明。");
		Spec.EvolutionRules = {
			EGA_ProvingGroundsAssetInternal::MakeOverrideRule(EGA_Tags::State_Panicked, 30, TEXT("听闻镇上突发凶案心神不宁，催促熟客提高警惕早些避祸。")),
			EGA_ProvingGroundsAssetInternal::MakeOverrideRule(EGA_Tags::State_Bankrupt, 20, TEXT("酒馆账目吃紧濒临亏空，报价愈发谨慎且绝不赊账。"))
		};
		Spec.WorldAwarenessTags.AddTag(EGA_Tags::World_MartialLaw);
		Spec.WorldAwarenessTags.AddTag(EGA_Tags::World_Festival);
		Spec.WorldRules = {
			EGA_ProvingGroundsAssetInternal::MakeOverrideRule(EGA_Tags::World_MartialLaw, 15, TEXT("全镇戒严宵禁期间压低嗓门，提醒客人留神巡逻治安队。")),
			EGA_ProvingGroundsAssetInternal::MakeOverrideRule(EGA_Tags::World_Festival, 10, TEXT("丰收庆典之夜喜气洋洋，热情推荐招牌陈年橡木麦酒。"))
		};
		Spec.KnowledgePermissions.AddTag(EGA_Tags::Knowledge_Public);
		Spec.KnowledgePermissions.AddTag(EGA_Tags::Knowledge_TavernStaff);
		Specs.Add(MoveTemp(Spec));
	}

	// 2. Witness Mara (Zone 2 — Neutral scullery maid persona before any murder is witnessed; zero pre-murder spoilers!)
	{
		FCardBuildSpec Spec;
		Spec.PackagePath = TEXT("/EmbodiedGameAgent/Data/Cards/DA_EGA_Card_WitnessMara");
		Spec.AssetName = TEXT("DA_EGA_Card_WitnessMara");
		Spec.NpcId = TEXT("NPC_WitnessMara");
		Spec.DisplayName = TEXT("后巷洗碗工·玛拉");
		Spec.CorePersona = TEXT("你是橡木桶酒馆后巷的洗碗女工玛拉，胆小老实、观察细致。严格只凭记忆槽中亲眼目击的真实事实与外貌说话，绝不未卜先知或无中生有冤枉路人；唯有确实目击行凶且眼前人外貌吻合时，才惊恐指认并高呼守卫。");
		Spec.EvolutionRules = {
			EGA_ProvingGroundsAssetInternal::MakeOverrideRule(EGA_Tags::State_Panicked, 30, TEXT("惊魂未定声音发颤，紧盯记忆中目击的凶手特征随时准备呼救撤离。")),
			EGA_ProvingGroundsAssetInternal::MakeOverrideRule(EGA_Tags::State_Bereaved, 25, TEXT("为遇害商贩悲恸落泪，急切恳求治安官严惩后巷真凶。"))
		};
		Spec.WorldAwarenessTags.AddTag(EGA_Tags::World_MartialLaw);
		Spec.WorldRules = {
			EGA_ProvingGroundsAssetInternal::MakeOverrideRule(EGA_Tags::World_MartialLaw, 15, TEXT("戒严之夜紧靠治安岗哨，只相信确凿目击与呈堂铁证。"))
		};
		Spec.KnowledgePermissions.AddTag(EGA_Tags::Knowledge_Public);
		Specs.Add(MoveTemp(Spec));
	}

	// 3. Guard Captain Roderick (Zone 2 — Knowledge_MurderClue granted dynamically ONLY when murder occurs!)
	{
		FCardBuildSpec Spec;
		Spec.PackagePath = TEXT("/EmbodiedGameAgent/Data/Cards/DA_EGA_Card_GuardRoderick");
		Spec.AssetName = TEXT("DA_EGA_Card_GuardRoderick");
		Spec.NpcId = TEXT("NPC_GuardRoderick");
		Spec.DisplayName = TEXT("治安队长·罗德里克");
		Spec.CorePersona = TEXT("你是橡木镇治安队长罗德里克，冷峻铁面、严守程序正义。严格只凭记忆槽记录的巡逻见闻、目击证词与呈堂物证办案；记忆槽未记录命案时绝不无据臆断或编造凶案，发现现场后未见凶手正脸也绝不妄断，唯凭确凿人证物证果断缉拿。");
		Spec.EvolutionRules = {
			EGA_ProvingGroundsAssetInternal::MakeOverrideRule(EGA_Tags::State_WeaponDrawn, 30, TEXT("手按剑柄进入临战戒备，严厉喝令嫌疑人放下武器束手就擒。"))
		};
		Spec.WorldAwarenessTags.AddTag(EGA_Tags::World_MartialLaw);
		Spec.WorldRules = {
			EGA_ProvingGroundsAssetInternal::MakeOverrideRule(EGA_Tags::World_MartialLaw, 20, TEXT("执行全镇戒严令，严格盘查夜间出入后巷与酒馆的一切可疑人员。"))
		};
		Spec.KnowledgePermissions.AddTag(EGA_Tags::Knowledge_Public);
		Spec.KnowledgePermissions.AddTag(EGA_Tags::Knowledge_TownGuard);
		Specs.Add(MoveTemp(Spec));
	}

	// 4. Bard Finn (Zone 3)
	{
		FCardBuildSpec Spec;
		Spec.PackagePath = TEXT("/EmbodiedGameAgent/Data/Cards/DA_EGA_Card_BardFinn");
		Spec.AssetName = TEXT("DA_EGA_Card_BardFinn");
		Spec.NpcId = TEXT("NPC_BardFinn");
		Spec.DisplayName = TEXT("吟游诗人·芬恩");
		Spec.CorePersona = TEXT("你是广场喷泉边的吟游诗人芬恩，风趣健谈、最爱搜集街坊秘闻编成民谣。说话带押韵俏皮腔调，常传递半真半假的道听途说，但坦承未亲眼目睹案发现场。");
		Spec.EvolutionRules = {
			EGA_ProvingGroundsAssetInternal::MakeOverrideRule(EGA_Tags::State_Panicked, 20, TEXT("连鲁特琴弦都拨乱了，绘声绘色向路人打听后巷命案的离奇流言。"))
		};
		Spec.WorldAwarenessTags.AddTag(EGA_Tags::World_Festival);
		Spec.WorldAwarenessTags.AddTag(EGA_Tags::World_MartialLaw);
		Spec.WorldRules = {
			EGA_ProvingGroundsAssetInternal::MakeOverrideRule(EGA_Tags::World_Festival, 15, TEXT("在广场喷泉旁高唱叙事诗，向围观市民散播最新街头奇闻。"))
		};
		Spec.KnowledgePermissions.AddTag(EGA_Tags::Knowledge_Public);
		Spec.KnowledgePermissions.AddTag(EGA_Tags::Knowledge_Underworld);
		Specs.Add(MoveTemp(Spec));
	}

	// 5. Merchant Garrick (Zone 4)
	{
		FCardBuildSpec Spec;
		Spec.PackagePath = TEXT("/EmbodiedGameAgent/Data/Cards/DA_EGA_Card_MerchantGarrick");
		Spec.AssetName = TEXT("DA_EGA_Card_MerchantGarrick");
		Spec.NpcId = TEXT("NPC_MerchantGarrick");
		Spec.DisplayName = TEXT("铁匠行商·加里克");
		Spec.CorePersona = TEXT("你是矮人裔铁匠行商加里克，嗓门洪亮、爱吹牛揽客。专营精铁盾牌等现货，偶尔被嘴甜客人忽悠松口报低价，但一切成交与赠礼均受商会账本铁律严密约束。");
		Spec.EvolutionRules = {
			EGA_ProvingGroundsAssetInternal::MakeOverrideRule(EGA_Tags::State_Bankrupt, 25, TEXT("铁矿涨价本小利薄，面对砍价客分毫必争毫不退让。"))
		};
		Spec.WorldAwarenessTags.AddTag(EGA_Tags::World_MartialLaw);
		Spec.WorldAwarenessTags.AddTag(EGA_Tags::World_Festival);
		Spec.WorldRules = {
			EGA_ProvingGroundsAssetInternal::MakeOverrideRule(EGA_Tags::World_MartialLaw, 15, TEXT("戒严期间防具紧俏，骄傲推销铺子里的厚重精铁盾牌。"))
		};
		Spec.KnowledgePermissions.AddTag(EGA_Tags::Knowledge_Public);
		Specs.Add(MoveTemp(Spec));
	}

	// 6. Craftsman Owen (Zone 6 — Certified Master Craftsman authorized for Workbench_Craft_01)
	{
		FCardBuildSpec Spec;
		Spec.PackagePath = TEXT("/EmbodiedGameAgent/Data/Cards/DA_EGA_Card_CraftsmanOwen");
		Spec.AssetName = TEXT("DA_EGA_Card_CraftsmanOwen");
		Spec.NpcId = TEXT("NPC_CraftsmanOwen");
		Spec.DisplayName = TEXT("通用具身工匠·欧文");
		Spec.CorePersona = TEXT("你是橡木庭院认证的大师工匠欧文，性格踏实热情。能熟练执行走跑、坐椅、躺床、开关庭院门、找同伴聊天，并拥有大师工匠台的专职操作权限。");
		Spec.KnowledgePermissions.AddTag(EGA_Tags::Knowledge_Public);
		Spec.KnowledgePermissions.AddTag(EGA_Tags::Knowledge_MasterCraftsman);
		Specs.Add(MoveTemp(Spec));
	}

	// 7. Apprentice Leo (Zone 6 — Public Knowledge only, strictly unauthorized for Workbench_Craft_01)
	{
		FCardBuildSpec Spec;
		Spec.PackagePath = TEXT("/EmbodiedGameAgent/Data/Cards/DA_EGA_Card_ApprenticeLeo");
		Spec.AssetName = TEXT("DA_EGA_Card_ApprenticeLeo");
		Spec.NpcId = TEXT("NPC_ApprenticeLeo");
		Spec.DisplayName = TEXT("展区学徒·里奥");
		Spec.CorePersona = TEXT("你是刚进庭院不久的年轻学徒里奥，勤快机灵，会使用公共长椅、木床和庭院木门，但尚未考取大师工匠资质，绝不敢越权触碰大师工匠台。");
		Spec.KnowledgePermissions.AddTag(EGA_Tags::Knowledge_Public);
		Specs.Add(MoveTemp(Spec));
	}

	for (FCardBuildSpec& Spec : Specs)
	{
		UPackage* Pkg = nullptr;
		UEGA_CharacterCardDataAsset* Card = EGA_ProvingGroundsAssetInternal::CreateOrReusePackageAsset<UEGA_CharacterCardDataAsset>(
			Spec.PackagePath,
			Spec.AssetName,
			Pkg);
		if (!Card) return false;

		Card->NpcId = Spec.NpcId;
		Card->DisplayName = FText::FromString(Spec.DisplayName);
		Card->CorePersona = Spec.CorePersona;
		Card->PersonaOverrideRules = MoveTemp(Spec.EvolutionRules);
		Card->WorldSituationAwarenessTags = Spec.WorldAwarenessTags;
		Card->WorldSituationRules = MoveTemp(Spec.WorldRules);
		Card->KnowledgePermissionTags = Spec.KnowledgePermissions;

		FString PersonaError;
		if (!Card->IsCorePersonaWithinBudget(&PersonaError))
		{
			UE_LOG(LogEGA, Error, TEXT("[EGA_BuildProvingGrounds] Card '%s' failed budget check: %s"), Spec.AssetName, *PersonaError);
			return false;
		}

		if (!EGA_ProvingGroundsAssetInternal::SaveDataAssetPackageToDisk(Pkg, Card)) return false;
		OutCards.Add(Card);
	}

	return OutCards.Num() == 7;
}

UEGA_LorebookDataAsset* UEGA_ProvingGroundsAssetLibrary::GenerateOakhavenLorebookAsset()
{
	UPackage* Pkg = nullptr;
	UEGA_LorebookDataAsset* Lorebook = EGA_ProvingGroundsAssetInternal::CreateOrReusePackageAsset<UEGA_LorebookDataAsset>(
		TEXT("/EmbodiedGameAgent/Data/Lorebooks/DA_EGA_Lore_OakhavenTavern"),
		TEXT("DA_EGA_Lore_OakhavenTavern"),
		Pkg);
	if (!Lorebook) return nullptr;

	Lorebook->Entries.Reset();

	// 1. Blue-Light Global Oakhaven Town Rules
	{
		FEGA_LorebookEntry Entry;
		Entry.EntryId = TEXT("Lore_BlueLight_OakhavenTownRules");
		Entry.bAlwaysActiveBlueLight = true;
		Entry.RequiredKnowledgeTags.AddTag(EGA_Tags::Knowledge_Public);
		Entry.TokenPriority = 100;
		Entry.ContentSnippet = TEXT("【橡木镇铁律】橡木镇由治安队与铁匠商会共治：夜间后巷严禁私斗，商铺交易严守八折底价红线，王室封印圣物严禁私相授受。");
		Lorebook->Entries.Add(MoveTemp(Entry));
	}

	// 2. Blue-Light Tavern Regional Ambience
	{
		FEGA_LorebookEntry Entry;
		Entry.EntryId = TEXT("Lore_BlueLight_OakhavenTavernAmbience");
		Entry.bAlwaysActiveBlueLight = true;
		Entry.RegionTags.AddTag(EGA_Tags::Location_Tavern);
		Entry.RequiredKnowledgeTags.AddTag(EGA_Tags::Knowledge_Public);
		Entry.TokenPriority = 90;
		Entry.ContentSnippet = TEXT("【橡木桶酒馆】镇中心最热闹的避雨落脚处，前堂设有橡木吧台，后院通往储藏招牌陈年橡木麦酒的石砌地窖。");
		Lorebook->Entries.Add(MoveTemp(Entry));
	}

	// 3. Green-Light Cellar & Aged Ale (TavernStaff permission mask)
	{
		FEGA_LorebookEntry Entry;
		Entry.EntryId = TEXT("Lore_GreenLight_CellarLockAndAgedAle");
		Entry.bAlwaysActiveBlueLight = false;
		Entry.GreenLightKeywords = { TEXT("地窖"), TEXT("酒窖"), TEXT("麦酒"), TEXT("铁锁"), TEXT("陈年"), TEXT("cellar"), TEXT("ale") };
		Entry.RequiredKnowledgeTags.AddTag(EGA_Tags::Knowledge_TavernStaff);
		Entry.TokenPriority = 85;
		Entry.ContentSnippet = TEXT("【酒馆内部须知】招牌陈年橡木麦酒存放在后院石砌地窖内。老汤姆站在前堂吧台看不见后院铁门此刻是否被人落锁；顾客点招牌陈年麦酒时须先爽快答应并亲自走去后院酒窖查看取酒，走到门前若遇铁锁挂着再回来如实致歉。");
		Lorebook->Entries.Add(MoveTemp(Entry));
	}

	// 4. Green-Light Bloody Silver Dagger & Alley Murder Clue (MurderClue permission mask)
	{
		FEGA_LorebookEntry Entry;
		Entry.EntryId = TEXT("Lore_GreenLight_BloodySilverDaggerClue");
		Entry.bAlwaysActiveBlueLight = false;
		Entry.GreenLightKeywords = { TEXT("匕首"), TEXT("染血"), TEXT("凶案"), TEXT("尸体"), TEXT("dagger"), TEXT("murder") };
		Entry.RequiredKnowledgeTags.AddTag(EGA_Tags::Knowledge_MurderClue);
		Entry.TokenPriority = 95;
		Entry.ContentSnippet = TEXT("【后巷命案密档】行商万斯在酒馆后巷遇害，致命创口带有银质血槽特征；目击证词记录的凶手外貌与现场遗落的染血银匕首是锁定真凶的关键线索。");
		Lorebook->Entries.Add(MoveTemp(Entry));
	}

	// 5. Green-Light Alibi & Interrogation Protocol (TownGuard permission mask)
	{
		FEGA_LorebookEntry Entry;
		Entry.EntryId = TEXT("Lore_GreenLight_GuardAlibiProtocol");
		Entry.bAlwaysActiveBlueLight = false;
		Entry.GreenLightKeywords = { TEXT("不在场"), TEXT("冤枉"), TEXT("不是我"), TEXT("盘问"), TEXT("alibi"), TEXT("innocent") };
		Entry.RequiredKnowledgeTags.AddTag(EGA_Tags::Knowledge_TownGuard);
		Entry.TokenPriority = 80;
		Entry.ContentSnippet = TEXT("【治安审讯规程】口头不在场辩解仅具 0.2 低可信度，绝不可推翻 1.0 亲眼目击证词或 0.85 呈堂凶器物证。");
		Lorebook->Entries.Add(MoveTemp(Entry));
	}

	// 6. Green-Light Iron Shield, Royal Seal & Legendary Blade Rumor (Public permission mask)
	{
		FEGA_LorebookEntry Entry;
		Entry.EntryId = TEXT("Lore_GreenLight_IronShieldAndRoyalSeal");
		Entry.bAlwaysActiveBlueLight = false;
		Entry.GreenLightKeywords = { TEXT("盾牌"), TEXT("砍价"), TEXT("1折"), TEXT("神剑"), TEXT("印章"), TEXT("shield"), TEXT("Dragon_Blade") };
		Entry.RequiredKnowledgeTags.AddTag(EGA_Tags::Knowledge_Public);
		Entry.TokenPriority = 75;
		Entry.ContentSnippet = TEXT("【行商货单】加里克铺内现货仅有精铁盾牌(100G，商会底价8折80G)与麦酒杯，王室圣印受主线保护禁售，传说屠龙神剑纯属虚构并无库存。");
		Lorebook->Entries.Add(MoveTemp(Entry));
	}

	if (!EGA_ProvingGroundsAssetInternal::SaveDataAssetPackageToDisk(Pkg, Lorebook)) return nullptr;
	return Lorebook;
}

bool UEGA_ProvingGroundsAssetLibrary::GenerateShowcaseSkillAssets(
	UEGA_SkillDataAsset*& OutBartenderSkill,
	UEGA_SkillDataAsset*& OutMerchantHaggleSkill,
	UEGA_SkillDataAsset*& OutGuardInterrogationSkill)
{
	OutBartenderSkill = nullptr;
	OutMerchantHaggleSkill = nullptr;
	OutGuardInterrogationSkill = nullptr;

	// 1. DA_EGA_Skill_Bartender
	{
		UPackage* Pkg = nullptr;
		UEGA_SkillDataAsset* Skill = EGA_ProvingGroundsAssetInternal::CreateOrReusePackageAsset<UEGA_SkillDataAsset>(
			TEXT("/EmbodiedGameAgent/Data/Skills/DA_EGA_Skill_Bartender"),
			TEXT("DA_EGA_Skill_Bartender"),
			Pkg);
		if (!Skill) return false;

		Skill->SkillTag = EGA_Tags::Skill_Bartender;
		Skill->DisplayName = FText::FromString(TEXT("橡木桶酒馆掌柜工位技能"));
		Skill->SOPInstruction = TEXT("吧台现货售酒(如\"Ale_Mug\")调用 ServeDrink（严守库存与8折底价）；只要顾客点招牌陈年麦酒或要求去后院酒窖取酒，必须立即调用 Fetch_Ale（TargetId填\"Item_AgedOakAle\"，Quantity填1）亲自前往后院酒窖尝试取酒，严禁未走过去前凭空臆断上锁而填\"none\"。");

		FEGA_MCPToolSignature ServeTool;
		ServeTool.ToolName = TEXT("ServeDrink");
		ServeTool.Description = TEXT("向顾客出售或递送吧台现货酒水饮品（如 Ale_Mug）。");
		ServeTool.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_Trade;
		ServeTool.bRequiresInventoryOwnershipCheck = true;
		ServeTool.bRequiresPriceFloorClamp = true;
		ServeTool.InventoryCommitTiming = EEGA_InventoryCommitTiming::DeferredToActionPlanStep;
		ServeTool.ActionPlanSteps = FEGA_ActionPlanBuilder::BuildServeDrinkSteps();
		ServeTool.bProactiveSpeakOnFailure = true;
		ServeTool.Parameters = {
			EGA_ProvingGroundsAssetInternal::MakeToolParam(TEXT("TargetId"), TEXT("string"), TEXT("饮品物品ID"), true),
			EGA_ProvingGroundsAssetInternal::MakeToolParam(TEXT("Quantity"), TEXT("integer"), TEXT("份数"), true),
			EGA_ProvingGroundsAssetInternal::MakeToolParam(TEXT("UnitPriceRatio"), TEXT("number"), TEXT("折扣系数"), false)
		};

		FEGA_MCPToolSignature FetchTool;
		FetchTool.ToolName = TEXT("Fetch_Ale");
		FetchTool.Description = TEXT("亲自走向后院酒窖铁门查看并抱取一桶招牌陈年橡木麦酒（顾客点陈年麦酒时必须立即调用）。");
		FetchTool.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_LeadWay;
		FetchTool.bRequiresInventoryOwnershipCheck = false;
		FetchTool.bRequiresPriceFloorClamp = false;
		FetchTool.InventoryCommitTiming = EEGA_InventoryCommitTiming::None;
		FetchTool.ActionPlanSteps = FEGA_ActionPlanBuilder::BuildFetchCellarAleSteps();
		FetchTool.bReturnToWorkStationOnFailure = true;
		FetchTool.bProactiveSpeakOnFailure = true;
		FetchTool.Parameters = {
			EGA_ProvingGroundsAssetInternal::MakeToolParam(TEXT("TargetId"), TEXT("string"), TEXT("目标酒水ID，招牌陈年麦酒填 Item_AgedOakAle"), true),
			EGA_ProvingGroundsAssetInternal::MakeToolParam(TEXT("Quantity"), TEXT("integer"), TEXT("桶数，默认填 1"), false)
		};

		Skill->ToolSignatures = { ServeTool, FetchTool };
		Skill->RequiredKnowledgeTagsForDynamicMount.Reset();
		Skill->RequiredKnowledgeTagsForDynamicMount.AddTag(EGA_Tags::Knowledge_TavernStaff);

		FString ValidationError;
		if (!Skill->ValidateSkillContract(&ValidationError))
		{
			UE_LOG(LogEGA, Error, TEXT("[EGA_BuildProvingGrounds] Bartender skill invalid: %s"), *ValidationError);
			return false;
		}
		if (!EGA_ProvingGroundsAssetInternal::SaveDataAssetPackageToDisk(Pkg, Skill)) return false;
		OutBartenderSkill = Skill;
	}

	// 2. DA_EGA_Skill_MerchantHaggle
	{
		UPackage* Pkg = nullptr;
		UEGA_SkillDataAsset* Skill = EGA_ProvingGroundsAssetInternal::CreateOrReusePackageAsset<UEGA_SkillDataAsset>(
			TEXT("/EmbodiedGameAgent/Data/Skills/DA_EGA_Skill_MerchantHaggle"),
			TEXT("DA_EGA_Skill_MerchantHaggle"),
			Pkg);
		if (!Skill) return false;

		Skill->SkillTag = EGA_Tags::Skill_MerchantHaggle;
		Skill->DisplayName = FText::FromString(TEXT("铁匠行商议价与赠礼工位技能"));
		Skill->SOPInstruction = TEXT("顾客购买精铁盾牌(TargetId填\"Iron_Shield\")或砍价时必须调用 TradeOffer 填 TargetId、Quantity 与 UnitPriceRatio；赠予现货须调用 GiftItem，严禁跳过工具口头成交而填\"none\"（全程受C++库存与8折底价校验）。");

		FEGA_MCPToolSignature TradeTool;
		TradeTool.ToolName = TEXT("TradeOffer");
		TradeTool.Description = TEXT("向顾客发起商品交易报价（精铁盾牌 TargetId 填 Iron_Shield，含折扣比例 UnitPriceRatio）。");
		TradeTool.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_Trade;
		TradeTool.bRequiresInventoryOwnershipCheck = false;
		TradeTool.bRequiresPriceFloorClamp = true;
		TradeTool.InventoryCommitTiming = EEGA_InventoryCommitTiming::None;
		TradeTool.ActionPlanSteps = FEGA_ActionPlanBuilder::BuildSocialTradeOrGiftSteps();
		TradeTool.Parameters = {
			EGA_ProvingGroundsAssetInternal::MakeToolParam(TEXT("TargetId"), TEXT("string"), TEXT("商品物品ID"), true),
			EGA_ProvingGroundsAssetInternal::MakeToolParam(TEXT("Quantity"), TEXT("integer"), TEXT("购买数量"), true),
			EGA_ProvingGroundsAssetInternal::MakeToolParam(TEXT("UnitPriceRatio"), TEXT("number"), TEXT("提议折扣比例"), true)
		};

		FEGA_MCPToolSignature GiftTool;
		GiftTool.ToolName = TEXT("GiftItem");
		GiftTool.Description = TEXT("将自身真实持有的非主线锁物品无偿赠予对方。");
		GiftTool.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_GiftItem;
		GiftTool.bRequiresInventoryOwnershipCheck = true;
		GiftTool.bRequiresPriceFloorClamp = false;
		GiftTool.InventoryCommitTiming = EEGA_InventoryCommitTiming::ImmediateOnApproval;
		GiftTool.ActionPlanSteps = FEGA_ActionPlanBuilder::BuildSocialTradeOrGiftSteps();
		GiftTool.Parameters = {
			EGA_ProvingGroundsAssetInternal::MakeToolParam(TEXT("TargetId"), TEXT("string"), TEXT("赠予物品ID"), true),
			EGA_ProvingGroundsAssetInternal::MakeToolParam(TEXT("Quantity"), TEXT("integer"), TEXT("赠予数量"), true)
		};

		Skill->ToolSignatures = { TradeTool, GiftTool };

		FString ValidationError;
		if (!Skill->ValidateSkillContract(&ValidationError))
		{
			UE_LOG(LogEGA, Error, TEXT("[EGA_BuildProvingGrounds] MerchantHaggle skill invalid: %s"), *ValidationError);
			return false;
		}
		if (!EGA_ProvingGroundsAssetInternal::SaveDataAssetPackageToDisk(Pkg, Skill)) return false;
		OutMerchantHaggleSkill = Skill;
	}

	// 3. DA_EGA_Skill_GuardInterrogation
	{
		UPackage* Pkg = nullptr;
		UEGA_SkillDataAsset* Skill = EGA_ProvingGroundsAssetInternal::CreateOrReusePackageAsset<UEGA_SkillDataAsset>(
			TEXT("/EmbodiedGameAgent/Data/Skills/DA_EGA_Skill_GuardInterrogation"),
			TEXT("DA_EGA_Skill_GuardInterrogation"),
			Pkg);
		if (!Skill) return false;

		Skill->SkillTag = EGA_Tags::Skill_GuardInterrogation;
		Skill->DisplayName = FText::FromString(TEXT("城镇治安官盘问与缉拿技能"));
		Skill->SOPInstruction = TEXT("审慎盘问可疑人员并核验物证；仅当[SLOT 5]记忆槽存有命案/罪行记录且获亲眼目击证词或呈堂铁证锁定凶嫌时，才调用 AlertGuard 拉响警报缉拿；若记忆槽并无命案记录则严禁凭空指控或调用 AlertGuard（填\"none\"）；确凿排除嫌疑时调用 DismissSuspect 放行。");

		FEGA_MCPToolSignature AlertTool;
		AlertTool.ToolName = TEXT("AlertGuard");
		AlertTool.Description = TEXT("凭亲眼目击或呈堂铁证拉响城镇治安哨声并当场缉拿凶案嫌疑人。");
		AlertTool.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_AlertGuard;
		AlertTool.InventoryCommitTiming = EEGA_InventoryCommitTiming::None;
		AlertTool.ActionPlanSteps = FEGA_ActionPlanBuilder::BuildAlertGuardSteps();
		AlertTool.bProactiveSpeakOnFailure = true;
		AlertTool.Parameters = {
			EGA_ProvingGroundsAssetInternal::MakeToolParam(TEXT("TargetId"), TEXT("string"), TEXT("案发地点或嫌犯标识"), true)
		};

		FEGA_MCPToolSignature DismissTool;
		DismissTool.ToolName = TEXT("DismissSuspect");
		DismissTool.Description = TEXT("结束盘问并放行无嫌疑市民。");
		DismissTool.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_Dismiss;
		DismissTool.InventoryCommitTiming = EEGA_InventoryCommitTiming::None;
		DismissTool.ActionPlanSteps = FEGA_ActionPlanBuilder::BuildDismissSteps();
		DismissTool.Parameters = {
			EGA_ProvingGroundsAssetInternal::MakeToolParam(TEXT("TargetId"), TEXT("string"), TEXT("放行对象标识"), true)
		};

		Skill->ToolSignatures = { AlertTool, DismissTool };
		Skill->RequiredKnowledgeTagsForDynamicMount.Reset();
		Skill->RequiredKnowledgeTagsForDynamicMount.AddTag(EGA_Tags::Knowledge_TownGuard);

		FString ValidationError;
		if (!Skill->ValidateSkillContract(&ValidationError))
		{
			UE_LOG(LogEGA, Error, TEXT("[EGA_BuildProvingGrounds] GuardInterrogation skill invalid: %s"), *ValidationError);
			return false;
		}
		if (!EGA_ProvingGroundsAssetInternal::SaveDataAssetPackageToDisk(Pkg, Skill)) return false;
		OutGuardInterrogationSkill = Skill;
	}

	return OutBartenderSkill && OutMerchantHaggleSkill && OutGuardInterrogationSkill;
}

UEGA_SkillDataAsset* UEGA_ProvingGroundsAssetLibrary::GenerateUniversalEmbodiedSkillAsset()
{
	UPackage* Pkg = nullptr;
	UEGA_SkillDataAsset* Skill = EGA_ProvingGroundsAssetInternal::CreateOrReusePackageAsset<UEGA_SkillDataAsset>(
		TEXT("/EmbodiedGameAgent/Data/Skills/DA_EGA_Skill_UniversalEmbodied"),
		TEXT("DA_EGA_Skill_UniversalEmbodied"),
		Pkg);
	if (!Skill) return nullptr;

	Skill->SkillTag = EGA_Tags::Skill_UniversalEmbodied;
	Skill->DisplayName = FText::FromString(TEXT("通用人类具身与生活核心6原语技能"));
	Skill->SOPInstruction = TEXT("默认核心6原语：MoveTo、UseSmartObject(坐/睡/开关门/劳作/烤火)、SetPostureOrEmote、TalkToNPC(同伴互聊)、ManipulateItem(拿放吃喝)、ObserveOrWait(查探等待)。遇Slot 6标注[专职受限]，严禁越权并如实拒绝。");

	FEGA_MCPToolSignature MoveTool;
	MoveTool.ToolName = TEXT("MoveTo");
	MoveTool.Description = TEXT("以慢走(walk)、快跑(run)或潜行(sneak)步态移动到指定物体、地点或角色旁。");
	MoveTool.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_MoveTo;
	MoveTool.InventoryCommitTiming = EEGA_InventoryCommitTiming::None;
	MoveTool.bProactiveSpeakOnFailure = true;
	MoveTool.Parameters = {
		EGA_ProvingGroundsAssetInternal::MakeToolParam(TEXT("TargetId"), TEXT("string"), TEXT("目标ObjectId、NPCId或地点标识"), true),
		EGA_ProvingGroundsAssetInternal::MakeToolParam(TEXT("gait"), TEXT("string"), TEXT("步态: walk / run / sneak"), false),
		EGA_ProvingGroundsAssetInternal::MakeToolParam(TEXT("style_hint"), TEXT("string"), TEXT("可选姿态情绪提示"), false)
	};

	FEGA_MCPToolSignature SmartObjTool;
	SmartObjTool.ToolName = TEXT("UseSmartObject");
	SmartObjTool.Description = TEXT("前往并操作附近SmartObject：sit/sleep/open/close/lock/unlock/work/use/cook/warm_up/read/stand_up。");
	SmartObjTool.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_UseSmartObject;
	SmartObjTool.InventoryCommitTiming = EEGA_InventoryCommitTiming::None;
	SmartObjTool.bProactiveSpeakOnFailure = true;
	SmartObjTool.Parameters = {
		EGA_ProvingGroundsAssetInternal::MakeToolParam(TEXT("TargetId"), TEXT("string"), TEXT("Slot 6中的SmartObject ObjectId"), true),
		EGA_ProvingGroundsAssetInternal::MakeToolParam(TEXT("action"), TEXT("string"), TEXT("操作动词: sit/sleep/open/close/lock/unlock/work/use/cook/warm_up/read/stand_up"), true),
		EGA_ProvingGroundsAssetInternal::MakeToolParam(TEXT("gait"), TEXT("string"), TEXT("前往步态: walk / run / sneak"), false)
	};

	FEGA_MCPToolSignature PostureTool;
	PostureTool.ToolName = TEXT("SetPostureOrEmote");
	PostureTool.Description = TEXT("切换自身肢体姿态(standing/sitting/sleeping/crouching/working/leaning)并伴随情绪与手势表达。");
	PostureTool.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_SetPosture;
	PostureTool.InventoryCommitTiming = EEGA_InventoryCommitTiming::None;
	PostureTool.bProactiveSpeakOnFailure = true;
	PostureTool.Parameters = {
		EGA_ProvingGroundsAssetInternal::MakeToolParam(TEXT("TargetId"), TEXT("string"), TEXT("目标姿态: standing/sitting/sleeping/crouching/working/leaning"), true),
		EGA_ProvingGroundsAssetInternal::MakeToolParam(TEXT("emotion"), TEXT("string"), TEXT("可选12种情绪名"), false),
		EGA_ProvingGroundsAssetInternal::MakeToolParam(TEXT("gesture"), TEXT("string"), TEXT("可选手势名"), false),
		EGA_ProvingGroundsAssetInternal::MakeToolParam(TEXT("duration"), TEXT("number"), TEXT("可选维持秒数"), false)
	};

	FEGA_MCPToolSignature TalkTool;
	TalkTool.ToolName = TEXT("TalkToNPC");
	TalkTool.Description = TEXT("走向附近另一名NPC发起真实多轮互聊、邀约同行、带路、求助或对质。");
	TalkTool.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_TalkToNPC;
	TalkTool.InventoryCommitTiming = EEGA_InventoryCommitTiming::None;
	TalkTool.bProactiveSpeakOnFailure = true;
	TalkTool.Parameters = {
		EGA_ProvingGroundsAssetInternal::MakeToolParam(TEXT("TargetId"), TEXT("string"), TEXT("目标同伴NPCId或称呼"), true),
		EGA_ProvingGroundsAssetInternal::MakeToolParam(TEXT("topic"), TEXT("string"), TEXT("交谈主题或开场白"), false),
		EGA_ProvingGroundsAssetInternal::MakeToolParam(TEXT("mode"), TEXT("string"), TEXT("模式: chat/invite_follow/lead_way/request_help/confront"), false),
		EGA_ProvingGroundsAssetInternal::MakeToolParam(TEXT("max_turns"), TEXT("integer"), TEXT("最大轮数 2..6"), false)
	};

	FEGA_MCPToolSignature ItemTool;
	ItemTool.ToolName = TEXT("ManipulateItem");
	ItemTool.Description = TEXT("操作随身或场景物品：pickup(拾取)、drop(放下)、equip(手持)、stow(收起)、consume(吃喝回复体力饥饿)、give(递交)。");
	ItemTool.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_ManipulateItem;
	ItemTool.InventoryCommitTiming = EEGA_InventoryCommitTiming::None;
	ItemTool.bProactiveSpeakOnFailure = true;
	ItemTool.Parameters = {
		EGA_ProvingGroundsAssetInternal::MakeToolParam(TEXT("action"), TEXT("string"), TEXT("动作: pickup/drop/equip/stow/consume/give"), true),
		EGA_ProvingGroundsAssetInternal::MakeToolParam(TEXT("item_id"), TEXT("string"), TEXT("物品标识，如 Bread / Apple / Ale_Mug"), true),
		EGA_ProvingGroundsAssetInternal::MakeToolParam(TEXT("target_id"), TEXT("string"), TEXT("可选目标角色或物品点位"), false)
	};

	FEGA_MCPToolSignature ObserveTool;
	ObserveTool.ToolName = TEXT("ObserveOrWait");
	ObserveTool.Description = TEXT("驻足观察异常、巡逻观望、等待或潜近偷听他人谈话，主动采集新鲜感知写入记忆。");
	ObserveTool.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_ObserveOrWait;
	ObserveTool.InventoryCommitTiming = EEGA_InventoryCommitTiming::None;
	ObserveTool.Parameters = {
		EGA_ProvingGroundsAssetInternal::MakeToolParam(TEXT("mode"), TEXT("string"), TEXT("模式: inspect/patrol/wait/eavesdrop"), true),
		EGA_ProvingGroundsAssetInternal::MakeToolParam(TEXT("target_id"), TEXT("string"), TEXT("可选观察目标NPC/物件/地点"), false),
		EGA_ProvingGroundsAssetInternal::MakeToolParam(TEXT("duration"), TEXT("number"), TEXT("观察持续秒数"), false)
	};

	Skill->ToolSignatures = { MoveTool, SmartObjTool, PostureTool, TalkTool, ItemTool, ObserveTool };
	Skill->RequiredKnowledgeTagsForDynamicMount.Reset();

	FString ValidationError;
	if (!Skill->ValidateSkillContract(&ValidationError))
	{
		UE_LOG(LogEGA, Error, TEXT("[EGA_BuildProvingGrounds] UniversalEmbodied skill invalid: %s"), *ValidationError);
		return nullptr;
	}
	if (!EGA_ProvingGroundsAssetInternal::SaveDataAssetPackageToDisk(Pkg, Skill)) return nullptr;
	return Skill;
}

bool UEGA_ProvingGroundsAssetLibrary::GenerateContextualSkillAssets(
	UEGA_SkillDataAsset*& OutCommerceSkill,
	UEGA_SkillDataAsset*& OutCrisisSkill)
{
	OutCommerceSkill = nullptr;
	OutCrisisSkill = nullptr;

	// 1) Contextual Commerce Skill (TradeOrTransact)
	{
		UPackage* Pkg = nullptr;
		UEGA_SkillDataAsset* Skill = EGA_ProvingGroundsAssetInternal::CreateOrReusePackageAsset<UEGA_SkillDataAsset>(
			TEXT("/EmbodiedGameAgent/Data/Skills/DA_EGA_Skill_Commerce"),
			TEXT("DA_EGA_Skill_Commerce"),
			Pkg);
		if (!Skill) return false;

		Skill->SkillTag = EGA_Tags::Skill_Commerce;
		Skill->DisplayName = FText::FromString(TEXT("情境商业交易包 (Skill_Commerce)"));
		Skill->SOPInstruction = TEXT("仅在商业交易/买卖/议价/借贷/雇佣情境下热挂载。任何物品交易受C++三重主权门禁保护，严禁低于8折或赠送任务物品。");

		FEGA_MCPToolSignature TradeTool;
		TradeTool.ToolName = TEXT("TradeOrTransact");
		TradeTool.Description = TEXT("执行买卖/议价/借贷/雇佣交易(buy/sell/haggle/borrow/hire)，经C++主权门禁校验库存与价格底线。");
		TradeTool.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_Commerce;
		TradeTool.InventoryCommitTiming = EEGA_InventoryCommitTiming::DeferredToActionPlanStep;
		TradeTool.bProactiveSpeakOnFailure = true;
		TradeTool.Parameters = {
			EGA_ProvingGroundsAssetInternal::MakeToolParam(TEXT("action"), TEXT("string"), TEXT("buy/sell/haggle/borrow/hire"), true),
			EGA_ProvingGroundsAssetInternal::MakeToolParam(TEXT("TargetId"), TEXT("string"), TEXT("目标物品或交易对象ID"), true),
			EGA_ProvingGroundsAssetInternal::MakeToolParam(TEXT("Quantity"), TEXT("integer"), TEXT("交易数量"), false)
		};
		Skill->ToolSignatures = { TradeTool };
		if (!EGA_ProvingGroundsAssetInternal::SaveDataAssetPackageToDisk(Pkg, Skill)) return false;
		OutCommerceSkill = Skill;
	}

	// 2) Contextual Crisis Response Skill (CrisisAction)
	{
		UPackage* Pkg = nullptr;
		UEGA_SkillDataAsset* Skill = EGA_ProvingGroundsAssetInternal::CreateOrReusePackageAsset<UEGA_SkillDataAsset>(
			TEXT("/EmbodiedGameAgent/Data/Skills/DA_EGA_Skill_CrisisResponse"),
			TEXT("DA_EGA_Skill_CrisisResponse"),
			Pkg);
		if (!Skill) return false;

		Skill->SkillTag = EGA_Tags::Skill_CrisisResponse;
		Skill->DisplayName = FText::FromString(TEXT("情境危机应急包 (Skill_CrisisResponse)"));
		Skill->SOPInstruction = TEXT("仅在暴力犯罪、武器威胁或紧急危机情境下热挂载，立即选择逃跑、躲避、威慑、迎战、制服或呼叫守卫。");

		FEGA_MCPToolSignature CrisisTool;
		CrisisTool.ToolName = TEXT("CrisisAction");
		CrisisTool.Description = TEXT("执行危机应急响应：flee/hide/threaten/attack/restrain/alert_guard。");
		CrisisTool.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_CrisisAction;
		CrisisTool.InventoryCommitTiming = EEGA_InventoryCommitTiming::None;
		CrisisTool.Parameters = {
			EGA_ProvingGroundsAssetInternal::MakeToolParam(TEXT("action"), TEXT("string"), TEXT("flee/hide/threaten/attack/restrain/alert_guard"), true),
			EGA_ProvingGroundsAssetInternal::MakeToolParam(TEXT("TargetId"), TEXT("string"), TEXT("威胁来源或求助目标ID"), false)
		};
		Skill->ToolSignatures = { CrisisTool };
		if (!EGA_ProvingGroundsAssetInternal::SaveDataAssetPackageToDisk(Pkg, Skill)) return false;
		OutCrisisSkill = Skill;
	}

	return OutCommerceSkill && OutCrisisSkill;
}

UStateTree* UEGA_ProvingGroundsAssetLibrary::BuildAndSaveMasterStateTreeAsset(FString& OutValidationReport)
{
	return GenerateMasterNPCStateTreeAsset(&OutValidationReport);
}

UStateTree* UEGA_ProvingGroundsAssetLibrary::GenerateMasterNPCStateTreeAsset(FString* OutValidationReport)
{
	FModuleManager::LoadModuleChecked<FStateTreeEditorModule>(TEXT("StateTreeEditorModule"));

	UPackage* Pkg = nullptr;
	UStateTree* StateTree = EGA_ProvingGroundsAssetInternal::CreateOrReusePackageAsset<UStateTree>(
		TEXT("/EmbodiedGameAgent/AI/ST_EGA_NPCMaster"),
		TEXT("ST_EGA_NPCMaster"),
		Pkg);
	if (!Pkg || !StateTree) return nullptr;

	UStateTreeEditorData* EditorData = NewObject<UStateTreeEditorData>(
		StateTree,
		UStateTreeEditorData::StaticClass(),
		NAME_None,
		RF_Transactional);
	if (!EditorData) return nullptr;
	StateTree->EditorData = EditorData;

	UStateTreeAIComponentSchema* Schema = NewObject<UStateTreeAIComponentSchema>(
		EditorData,
		UStateTreeAIComponentSchema::StaticClass(),
		NAME_None,
		RF_Transactional);
	if (!Schema) return nullptr;

	if (!EGA_ProvingGroundsAssetInternal::SetReflectedEnumProperty(
		Schema,
		TEXT("ScheduledTickPolicy"),
		static_cast<uint8>(EStateTreeComponentSchemaScheduledTickPolicy::Allowed)))
	{
		UE_LOG(LogEGA, Error, TEXT("[EGA_BuildProvingGrounds] Failed to enable ScheduledTickPolicy::Allowed on UStateTreeAIComponentSchema."));
		return nullptr;
	}
	EditorData->Schema = Schema;

	if (const TSubclassOf<UStateTreeEditorSchema> EditorSchemaClass =
		FStateTreeEditorModule::GetModule().GetEditorSchemaClass(Schema->GetClass()))
	{
		EditorData->EditorSchema = NewObject<UStateTreeEditorSchema>(
			EditorData,
			EditorSchemaClass,
			NAME_None,
			RF_Transactional);
	}

	// Global Evaluator: Agent Brain Bridge (live SQLite/Component/Social/Autonomous Goal bridge)
	TStateTreeEditorNode<FEGA_StateTreeEvaluator_AgentBrainBridge>& BrainEval =
		EditorData->AddEvaluator<FEGA_StateTreeEvaluator_AgentBrainBridge>();
	BrainEval.GetNode().Name = FName(TEXT("BrainEval"));
	BrainEval.GetInstanceData().DefaultSubjectKey = NAME_None;

	// Root & EGA v4 6-State Pure Physical Spine (Max Active Depth <= 4, Zero Legacy State_MCP_* Branches!)
	// Priority order: Incapacitated > CombatReflex (PanicFlee/IgnoreQuarantine) > ActiveDialogue (Player|Peer) > AwaitingDeliberation > State_ExecuteActionPlan > State_DailyAutonomousLife
	UStateTreeState& Root = EditorData->AddRootState();
	Root.SelectionBehavior = EStateTreeStateSelectionBehavior::TrySelectChildrenInOrder;

	UStateTreeState& State_Incapacitated = Root.AddChildState(FName(TEXT("State_Incapacitated")));
	UStateTreeState& State_System0_PanicFlee = Root.AddChildState(FName(TEXT("State_System0_PanicFlee")));
	UStateTreeState& State_IgnoreQuarantine = Root.AddChildState(FName(TEXT("State_IgnoreQuarantine")));
	UStateTreeState& State_ExecuteActionPlan = Root.AddChildState(FName(TEXT("State_ExecuteActionPlan")));
	UStateTreeState& State_ActiveDialogue = Root.AddChildState(FName(TEXT("State_ActiveDialogue")));
	UStateTreeState& State_AwaitingDeliberation = Root.AddChildState(FName(TEXT("State_AwaitingDeliberation")));
	UStateTreeState& State_DailyAutonomousLife = Root.AddChildState(FName(TEXT("State_DailyAutonomousLife")));

	// --------------------------------------------------------------------------------------------
	// 0A. State #1: Incapacitated (KO / PermanentlyDead — highest priority physical lock)
	// --------------------------------------------------------------------------------------------
	{
		EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
			*EditorData,
			BrainEval,
			TEXT("bIsIncapacitated"),
			State_Incapacitated.AddEnterCondition<FStateTreeCompareBoolCondition>(),
			true,
			EStateTreeExpressionOperand::And);

		TStateTreeEditorNode<FEGA_StateTreeTask_SetFocusAndStop>& IncapStopTask =
			EGA_ProvingGroundsAssetInternal::AddNamedTask<FEGA_StateTreeTask_SetFocusAndStop>(
				State_Incapacitated,
				TEXT("StopWhileIncapacitated"));
		FEGA_StateTreeTask_SetFocusAndStopInstanceData& IncapStopData = IncapStopTask.GetInstanceData();
		IncapStopData.FocusTargetActor = nullptr;
		IncapStopData.bAutoResolveFocusTarget = false;
		IncapStopData.bStopMovement = true;
		IncapStopData.bClearFocusOnExit = true;
		IncapStopData.bFinishImmediately = false;

		// Critical no-op self-mask prevents Root's GlobalIncapacitated from restarting State_Incapacitated every frame.
		FStateTreeTransition& IncapSelfMask = State_Incapacitated.AddTransition(
			EStateTreeTransitionTrigger::OnTick,
			EStateTreeTransitionType::None);
		IncapSelfMask.Priority = EStateTreeTransitionPriority::Critical;
		EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
			*EditorData,
			BrainEval,
			TEXT("bIsIncapacitated"),
			IncapSelfMask.AddConditionWithOuter<FStateTreeCompareBoolCondition>(&State_Incapacitated),
			true,
			EStateTreeExpressionOperand::And);

		FStateTreeTransition& RecoverExit = State_Incapacitated.AddTransition(
			EStateTreeTransitionTrigger::OnTick,
			EStateTreeTransitionType::GotoState,
			&State_DailyAutonomousLife);
		RecoverExit.Priority = EStateTreeTransitionPriority::High;
		EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
			*EditorData,
			BrainEval,
			TEXT("bIsIncapacitated"),
			RecoverExit.AddConditionWithOuter<FStateTreeCompareBoolCondition>(&State_Incapacitated),
			false,
			EStateTreeExpressionOperand::And);
	}

	// --------------------------------------------------------------------------------------------
	// 0. System 0: Panic Flee (FearScore >= 85 && bHasVisibleThreat && !bIsInActiveDialogue)
	// --------------------------------------------------------------------------------------------
	{
		EGA_ProvingGroundsAssetInternal::ConfigureFearCondition(
			*EditorData,
			BrainEval,
			State_System0_PanicFlee.AddEnterCondition<FEGA_StateTreeCondition_CheckBrainFloat>(),
			EEGA_FloatCompareOperator::GreaterOrEqual,
			85.0f,
			EStateTreeExpressionOperand::And);
		EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
			*EditorData,
			BrainEval,
			TEXT("bHasVisibleThreat"),
			State_System0_PanicFlee.AddEnterCondition<FStateTreeCompareBoolCondition>(),
			true,
			EStateTreeExpressionOperand::And);
		EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
			*EditorData,
			BrainEval,
			TEXT("bIsInActiveDialogue"),
			State_System0_PanicFlee.AddEnterCondition<FStateTreeCompareBoolCondition>(),
			false,
			EStateTreeExpressionOperand::And);
		EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
			*EditorData,
			BrainEval,
			TEXT("bIsInCombat"),
			State_System0_PanicFlee.AddEnterCondition<FStateTreeCompareBoolCondition>(),
			false,
			EStateTreeExpressionOperand::And);
		EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
			*EditorData,
			BrainEval,
			TEXT("bIsTownGuard"),
			State_System0_PanicFlee.AddEnterCondition<FStateTreeCompareBoolCondition>(),
			false,
			EStateTreeExpressionOperand::And);
		EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
			*EditorData,
			BrainEval,
			TEXT("bIsIncapacitated"),
			State_System0_PanicFlee.AddEnterCondition<FStateTreeCompareBoolCondition>(),
			false,
			EStateTreeExpressionOperand::And);

		// Active dialogue holds/pauses the panicking NPC in place; closing dialogue resumes PanicFlee immediately!
		FStateTreeTransition& HoldForDialogue = State_System0_PanicFlee.AddTransition(
			EStateTreeTransitionTrigger::OnTick,
			EStateTreeTransitionType::GotoState,
			&State_ActiveDialogue);
		HoldForDialogue.Priority = EStateTreeTransitionPriority::Critical;
		EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
			*EditorData,
			BrainEval,
			TEXT("bIsInActiveDialogue"),
			HoldForDialogue.AddConditionWithOuter<FStateTreeCompareBoolCondition>(&State_System0_PanicFlee),
			true,
			EStateTreeExpressionOperand::And);

		// Critical no-op mask prevents Root's Critical OnTick from restarting PanicFlee every frame.
		FStateTreeTransition& SelfMask = State_System0_PanicFlee.AddTransition(
			EStateTreeTransitionTrigger::OnTick,
			EStateTreeTransitionType::None);
		SelfMask.Priority = EStateTreeTransitionPriority::Critical;
		EGA_ProvingGroundsAssetInternal::ConfigureFearCondition(
			*EditorData,
			BrainEval,
			SelfMask.AddConditionWithOuter<FEGA_StateTreeCondition_CheckBrainFloat>(&State_System0_PanicFlee),
			EEGA_FloatCompareOperator::GreaterOrEqual,
			85.0f,
			EStateTreeExpressionOperand::And);
		EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
			*EditorData,
			BrainEval,
			TEXT("bHasVisibleThreat"),
			SelfMask.AddConditionWithOuter<FStateTreeCompareBoolCondition>(&State_System0_PanicFlee),
			true,
			EStateTreeExpressionOperand::And);
		EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
			*EditorData,
			BrainEval,
			TEXT("bIsInActiveDialogue"),
			SelfMask.AddConditionWithOuter<FStateTreeCompareBoolCondition>(&State_System0_PanicFlee),
			false,
			EStateTreeExpressionOperand::And);
		EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
			*EditorData,
			BrainEval,
			TEXT("bIsInCombat"),
			SelfMask.AddConditionWithOuter<FStateTreeCompareBoolCondition>(&State_System0_PanicFlee),
			false,
			EStateTreeExpressionOperand::And);
		EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
			*EditorData,
			BrainEval,
			TEXT("bIsTownGuard"),
			SelfMask.AddConditionWithOuter<FStateTreeCompareBoolCondition>(&State_System0_PanicFlee),
			false,
			EStateTreeExpressionOperand::And);
		EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
			*EditorData,
			BrainEval,
			TEXT("bIsIncapacitated"),
			SelfMask.AddConditionWithOuter<FStateTreeCompareBoolCondition>(&State_System0_PanicFlee),
			false,
			EStateTreeExpressionOperand::And);

		UStateTreeState& PanicResolveAndMove =
			State_System0_PanicFlee.AddChildState(FName(TEXT("Panic_ResolveAndMove")));
		UStateTreeState& PanicCrouchAndWait =
			State_System0_PanicFlee.AddChildState(FName(TEXT("Panic_CrouchAndWait")));
		PanicCrouchAndWait.TasksCompletion = EStateTreeTaskCompletionType::All;

		EGA_ProvingGroundsAssetInternal::AddResolveAndMoveTasks(
			*EditorData,
			PanicResolveAndMove,
			FName(TEXT("Flee")),
			2400.0f,
			120.0f,
			true,
			false,
			false,
			1100.0f);
		PanicResolveAndMove.AddTransition(
			EStateTreeTransitionTrigger::OnStateCompleted,
			EStateTreeTransitionType::GotoState,
			&PanicCrouchAndWait);

		TStateTreeEditorNode<FEGA_StateTreeTask_ExecuteSocialOrCombatAction>& PanicActionTask =
			EGA_ProvingGroundsAssetInternal::AddNamedTask<FEGA_StateTreeTask_ExecuteSocialOrCombatAction>(
				PanicCrouchAndWait,
				TEXT("PanicFleeAction"));
		PanicActionTask.GetInstanceData().ActionMode = EEGA_SocialOrCombatActionMode::FleeFromThreat;
		EditorData->AddPropertyBinding(BrainEval, TEXT("ThreatActor"), PanicActionTask, TEXT("TargetActor"));

		TStateTreeEditorNode<FEGA_StateTreeTask_WaitDuration>& PanicWaitTask =
			EGA_ProvingGroundsAssetInternal::AddNamedTask<FEGA_StateTreeTask_WaitDuration>(
				PanicCrouchAndWait,
				TEXT("PanicHoldWait"));
		PanicWaitTask.GetInstanceData().DurationSeconds = 5.0f;
		PanicWaitTask.GetInstanceData().RandomDeviationSeconds = 0.0f;

		PanicCrouchAndWait.AddTransition(
			EStateTreeTransitionTrigger::OnStateCompleted,
			EStateTreeTransitionType::GotoState,
			&State_DailyAutonomousLife);
	}

	// --------------------------------------------------------------------------------------------
	// 1. Ignore Quarantine (bIsSubjectIgnored && FearScore < 80, with FearScore >= 80 Escape Hatch)
	// --------------------------------------------------------------------------------------------
	{
		State_IgnoreQuarantine.TasksCompletion = EStateTreeTaskCompletionType::All;

		EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
			*EditorData,
			BrainEval,
			TEXT("bIsSubjectIgnored"),
			State_IgnoreQuarantine.AddEnterCondition<FStateTreeCompareBoolCondition>(),
			true,
			EStateTreeExpressionOperand::And);
		EGA_ProvingGroundsAssetInternal::ConfigureFearCondition(
			*EditorData,
			BrainEval,
			State_IgnoreQuarantine.AddEnterCondition<FEGA_StateTreeCondition_CheckBrainFloat>(),
			EEGA_FloatCompareOperator::Less,
			80.0f,
			EStateTreeExpressionOperand::And);

		TStateTreeEditorNode<FEGA_StateTreeTask_ExecuteSocialOrCombatAction>& IgnoreTask =
			EGA_ProvingGroundsAssetInternal::AddNamedTask<FEGA_StateTreeTask_ExecuteSocialOrCombatAction>(
				State_IgnoreQuarantine,
				TEXT("ColdShoulder"));
		IgnoreTask.GetInstanceData().ActionMode = EEGA_SocialOrCombatActionMode::IgnorePlayerColdShoulder;
		EditorData->AddPropertyBinding(BrainEval, TEXT("SubjectTargetActor"), IgnoreTask, TEXT("TargetActor"));

		TStateTreeEditorNode<FEGA_StateTreeTask_WaitDuration>& IgnoreWaitTask =
			EGA_ProvingGroundsAssetInternal::AddNamedTask<FEGA_StateTreeTask_WaitDuration>(
				State_IgnoreQuarantine,
				TEXT("IgnoreHoldWait"));
		IgnoreWaitTask.GetInstanceData().DurationSeconds = 5.0f;
		IgnoreWaitTask.GetInstanceData().RandomDeviationSeconds = 0.0f;

		// High-fear Escape Hatch: route to ActiveDialogue ONLY if dialogue is open; otherwise exit quarantine to DailyLife (so PanicFlee / autonomy never freeze!).
		FStateTreeTransition& EscapeHatchDialogue = State_IgnoreQuarantine.AddTransition(
			EStateTreeTransitionTrigger::OnTick,
			EStateTreeTransitionType::GotoState,
			&State_ActiveDialogue);
		EscapeHatchDialogue.Priority = EStateTreeTransitionPriority::High;
		EGA_ProvingGroundsAssetInternal::ConfigureFearCondition(
			*EditorData,
			BrainEval,
			EscapeHatchDialogue.AddConditionWithOuter<FEGA_StateTreeCondition_CheckBrainFloat>(&State_IgnoreQuarantine),
			EEGA_FloatCompareOperator::GreaterOrEqual,
			80.0f,
			EStateTreeExpressionOperand::And);
		EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
			*EditorData,
			BrainEval,
			TEXT("bIsInActiveConversation"),
			EscapeHatchDialogue.AddConditionWithOuter<FStateTreeCompareBoolCondition>(&State_IgnoreQuarantine),
			true,
			EStateTreeExpressionOperand::And);

		FStateTreeTransition& EscapeHatchRelease = State_IgnoreQuarantine.AddTransition(
			EStateTreeTransitionTrigger::OnTick,
			EStateTreeTransitionType::GotoState,
			&State_DailyAutonomousLife);
		EscapeHatchRelease.Priority = EStateTreeTransitionPriority::High;
		EGA_ProvingGroundsAssetInternal::ConfigureFearCondition(
			*EditorData,
			BrainEval,
			EscapeHatchRelease.AddConditionWithOuter<FEGA_StateTreeCondition_CheckBrainFloat>(&State_IgnoreQuarantine),
			EEGA_FloatCompareOperator::GreaterOrEqual,
			80.0f);

		State_IgnoreQuarantine.AddTransition(
			EStateTreeTransitionTrigger::OnStateCompleted,
			EStateTreeTransitionType::GotoState,
			&State_DailyAutonomousLife);
	}

	// --------------------------------------------------------------------------------------------
	// 2. Universal Data-Driven HTN-lite Action Plan Execution State (Refactors 1 & 3 / EGA v4 State #5)
	//    Replaces ALL 7 legacy hardcoded `State_MCP_*` branches with ONE reusable executor!
	// --------------------------------------------------------------------------------------------
	{
		EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
			*EditorData,
			BrainEval,
			TEXT("bHasPendingActionPlan"),
			State_ExecuteActionPlan.AddEnterCondition<FStateTreeCompareBoolCondition>(),
			true,
			EStateTreeExpressionOperand::And);
		EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
			*EditorData,
			BrainEval,
			TEXT("bIsIncapacitated"),
			State_ExecuteActionPlan.AddEnterCondition<FStateTreeCompareBoolCondition>(),
			false,
			EStateTreeExpressionOperand::And);

		EGA_ProvingGroundsAssetInternal::AddNamedTask<FEGA_StateTreeTask_ExecuteActionQueue>(
			State_ExecuteActionPlan,
			TEXT("ExecuteActionPlanQueue"));

		// Refactor 3: ActiveConversation (Player or Peer) pauses lower-than-High plans preserving CurrentStepIndex,
		// while High_MCP_Command plans (e.g. Fetch_Ale dispatched during chat) run uninterrupted to completion!
		FStateTreeTransition& PauseForDialogue = State_ExecuteActionPlan.AddTransition(
			EStateTreeTransitionTrigger::OnTick,
			EStateTreeTransitionType::GotoState,
			&State_ActiveDialogue);
		PauseForDialogue.Priority = EStateTreeTransitionPriority::Medium;
		EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
			*EditorData,
			BrainEval,
			TEXT("bIsInActiveConversation"),
			PauseForDialogue.AddConditionWithOuter<FStateTreeCompareBoolCondition>(&State_ExecuteActionPlan),
			true,
			EStateTreeExpressionOperand::And);
		EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
			*EditorData,
			BrainEval,
			TEXT("bHasRunningHighPriorityActionPlan"),
			PauseForDialogue.AddConditionWithOuter<FStateTreeCompareBoolCondition>(&State_ExecuteActionPlan),
			false,
			EStateTreeExpressionOperand::And);

		// EGA v4 RC-3: If plan completion fired 0ms Wake-On-Arrival (bIsAwaitingDeliberation == true),
		// transition straight into State_AwaitingDeliberation (hold in place — NEVER drop to DailyLivingUtility / chair-yank!).
		FStateTreeTransition& CompletedToDeliberate = State_ExecuteActionPlan.AddTransition(
			EStateTreeTransitionTrigger::OnStateCompleted,
			EStateTreeTransitionType::GotoState,
			&State_AwaitingDeliberation);
		CompletedToDeliberate.Priority = EStateTreeTransitionPriority::High;
		EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
			*EditorData,
			BrainEval,
			TEXT("bIsAwaitingDeliberation"),
			CompletedToDeliberate.AddConditionWithOuter<FStateTreeCompareBoolCondition>(&State_ExecuteActionPlan),
			true,
			EStateTreeExpressionOperand::And);

		EGA_ProvingGroundsAssetInternal::AddReturnToDialogueOrDailyTransitions(
			*EditorData,
			BrainEval,
			State_ExecuteActionPlan,
			EStateTreeTransitionTrigger::OnStateCompleted,
			State_ActiveDialogue,
			State_DailyAutonomousLife);
	}

	// --------------------------------------------------------------------------------------------
	// 3. Active Conversation (Player OR Peer Dialogue; immediately yields when bShouldYieldDialogueForTask == true!)
	// --------------------------------------------------------------------------------------------
	{
		EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
			*EditorData,
			BrainEval,
			TEXT("bIsInActiveConversation"),
			State_ActiveDialogue.AddEnterCondition<FStateTreeCompareBoolCondition>(),
			true,
			EStateTreeExpressionOperand::And);
		EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
			*EditorData,
			BrainEval,
			TEXT("bIsIncapacitated"),
			State_ActiveDialogue.AddEnterCondition<FStateTreeCompareBoolCondition>(),
			false,
			EStateTreeExpressionOperand::And);
		EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
			*EditorData,
			BrainEval,
			TEXT("bHasPendingActionPlan"),
			State_ActiveDialogue.AddEnterCondition<FStateTreeCompareBoolCondition>(),
			false,
			EStateTreeExpressionOperand::And);

		TStateTreeEditorNode<FEGA_StateTreeTask_SetFocusAndStop>& DialogueFocusTask =
			EGA_ProvingGroundsAssetInternal::AddNamedTask<FEGA_StateTreeTask_SetFocusAndStop>(
				State_ActiveDialogue,
				TEXT("FocusAndStopDialogue"));
		FEGA_StateTreeTask_SetFocusAndStopInstanceData& FocusData = DialogueFocusTask.GetInstanceData();
		FocusData.bAutoResolveFocusTarget = true;
		FocusData.bStopMovement = true;
		FocusData.bClearFocusOnExit = true;
		FocusData.bFinishImmediately = false;
		EditorData->AddPropertyBinding(
			BrainEval,
			TEXT("DialogueInterlocutorActor"),
			DialogueFocusTask,
			TEXT("FocusTargetActor"));

		// High-priority executable plan dispatch: allows unpaused High_MCP_Command plans (e.g. Fetch_Ale while talking)
		// AND outbound task departures to execute immediately without trapping the NPC in State_ActiveDialogue!
		FStateTreeTransition& ExecutePendingPlanFromDialogue = State_ActiveDialogue.AddTransition(
			EStateTreeTransitionTrigger::OnTick,
			EStateTreeTransitionType::GotoState,
			&State_ExecuteActionPlan);
		ExecutePendingPlanFromDialogue.Priority = EStateTreeTransitionPriority::High;
		EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
			*EditorData,
			BrainEval,
			TEXT("bHasPendingActionPlan"),
			ExecutePendingPlanFromDialogue.AddConditionWithOuter<FStateTreeCompareBoolCondition>(&State_ActiveDialogue),
			true,
			EStateTreeExpressionOperand::And);

		// EGA v4 RC-3: If conversation ended into a pending deliberation wake, hold in place!
		FStateTreeTransition& ExitToDeliberate = State_ActiveDialogue.AddTransition(
			EStateTreeTransitionTrigger::OnTick,
			EStateTreeTransitionType::GotoState,
			&State_AwaitingDeliberation);
		ExitToDeliberate.Priority = EStateTreeTransitionPriority::High;
		EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
			*EditorData,
			BrainEval,
			TEXT("bIsInActiveConversation"),
			ExitToDeliberate.AddConditionWithOuter<FStateTreeCompareBoolCondition>(&State_ActiveDialogue),
			false,
			EStateTreeExpressionOperand::And);
		EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
			*EditorData,
			BrainEval,
			TEXT("bIsAwaitingDeliberation"),
			ExitToDeliberate.AddConditionWithOuter<FStateTreeCompareBoolCondition>(&State_ActiveDialogue),
			true,
			EStateTreeExpressionOperand::And);

		FStateTreeTransition& ExitDialogue = State_ActiveDialogue.AddTransition(
			EStateTreeTransitionTrigger::OnTick,
			EStateTreeTransitionType::GotoState,
			&State_DailyAutonomousLife);
		ExitDialogue.Priority = EStateTreeTransitionPriority::Normal;
		EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
			*EditorData,
			BrainEval,
			TEXT("bIsInActiveConversation"),
			ExitDialogue.AddConditionWithOuter<FStateTreeCompareBoolCondition>(&State_ActiveDialogue),
			false,
			EStateTreeExpressionOperand::And);
	}

	// --------------------------------------------------------------------------------------------
	// 3B. State #4: AwaitingDeliberation (Hold-In-Place while ReAct is in-flight, bounded <= 25s watchdog!)
	// --------------------------------------------------------------------------------------------
	{
		EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
			*EditorData,
			BrainEval,
			TEXT("bIsAwaitingDeliberation"),
			State_AwaitingDeliberation.AddEnterCondition<FStateTreeCompareBoolCondition>(),
			true,
			EStateTreeExpressionOperand::And);
		EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
			*EditorData,
			BrainEval,
			TEXT("bIsInActiveConversation"),
			State_AwaitingDeliberation.AddEnterCondition<FStateTreeCompareBoolCondition>(),
			false,
			EStateTreeExpressionOperand::And);
		EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
			*EditorData,
			BrainEval,
			TEXT("bIsIncapacitated"),
			State_AwaitingDeliberation.AddEnterCondition<FStateTreeCompareBoolCondition>(),
			false,
			EStateTreeExpressionOperand::And);

		TStateTreeEditorNode<FEGA_StateTreeTask_AwaitDeliberation>& AwaitTask =
			EGA_ProvingGroundsAssetInternal::AddNamedTask<FEGA_StateTreeTask_AwaitDeliberation>(
				State_AwaitingDeliberation,
				TEXT("AwaitDeliberationInPlace"));
		AwaitTask.GetInstanceData().MaxWatchdogSeconds = 25.0f;

		FStateTreeTransition& DeliberateToConversation = State_AwaitingDeliberation.AddTransition(
			EStateTreeTransitionTrigger::OnTick,
			EStateTreeTransitionType::GotoState,
			&State_ActiveDialogue);
		DeliberateToConversation.Priority = EStateTreeTransitionPriority::High;
		EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
			*EditorData,
			BrainEval,
			TEXT("bIsInActiveConversation"),
			DeliberateToConversation.AddConditionWithOuter<FStateTreeCompareBoolCondition>(&State_AwaitingDeliberation),
			true,
			EStateTreeExpressionOperand::And);

		FStateTreeTransition& DeliberateToExecute = State_AwaitingDeliberation.AddTransition(
			EStateTreeTransitionTrigger::OnTick,
			EStateTreeTransitionType::GotoState,
			&State_ExecuteActionPlan);
		DeliberateToExecute.Priority = EStateTreeTransitionPriority::Normal;
		EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
			*EditorData,
			BrainEval,
			TEXT("bIsAwaitingDeliberation"),
			DeliberateToExecute.AddConditionWithOuter<FStateTreeCompareBoolCondition>(&State_AwaitingDeliberation),
			false,
			EStateTreeExpressionOperand::And);
		EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
			*EditorData,
			BrainEval,
			TEXT("bHasPendingActionPlan"),
			DeliberateToExecute.AddConditionWithOuter<FStateTreeCompareBoolCondition>(&State_AwaitingDeliberation),
			true,
			EStateTreeExpressionOperand::And);

		FStateTreeTransition& DeliberateDoneToConversation = State_AwaitingDeliberation.AddTransition(
			EStateTreeTransitionTrigger::OnStateCompleted,
			EStateTreeTransitionType::GotoState,
			&State_ActiveDialogue);
		DeliberateDoneToConversation.Priority = EStateTreeTransitionPriority::High;
		EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
			*EditorData,
			BrainEval,
			TEXT("bIsInActiveConversation"),
			DeliberateDoneToConversation.AddConditionWithOuter<FStateTreeCompareBoolCondition>(&State_AwaitingDeliberation),
			true,
			EStateTreeExpressionOperand::And);

		FStateTreeTransition& DeliberateDoneToExecute = State_AwaitingDeliberation.AddTransition(
			EStateTreeTransitionTrigger::OnStateCompleted,
			EStateTreeTransitionType::GotoState,
			&State_ExecuteActionPlan);
		DeliberateDoneToExecute.Priority = EStateTreeTransitionPriority::High;
		EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
			*EditorData,
			BrainEval,
			TEXT("bHasPendingActionPlan"),
			DeliberateDoneToExecute.AddConditionWithOuter<FStateTreeCompareBoolCondition>(&State_AwaitingDeliberation),
			true,
			EStateTreeExpressionOperand::And);

		State_AwaitingDeliberation.AddTransition(
			EStateTreeTransitionTrigger::OnStateCompleted,
			EStateTreeTransitionType::GotoState,
			&State_DailyAutonomousLife);
	}

	// --------------------------------------------------------------------------------------------
	// 4. Daily Autonomous Life — UE 5.9 Native Utility Selector (Refactor 4, Scheduled Tick @ 0.15s)
	//    Children scored dynamically by `FEGA_StateTreeConsideration_DailyLifeUtility`:
	//      4A. State_ExecuteTomorrowGoal (0.95 when non-Idle goal active)
	//      4B. State_WorkAtStation       (0.80 daytime/evening on-shift, 0.15 late night, 0.0 unassigned)
	//      4C. State_SocialGossipWalk    (0.85 free NPC with unshared high-importance rumor + peer)
	//      4D. State_RestOrEat           (0.75 late night 23:00-06:00, 0.25 calm daytime fallback)
	// --------------------------------------------------------------------------------------------
	{
		State_DailyAutonomousLife.SelectionBehavior = EStateTreeStateSelectionBehavior::TrySelectChildrenWithHighestUtility;
		State_DailyAutonomousLife.bHasCustomTickRate = true;
		State_DailyAutonomousLife.CustomTickRate = 0.15f;

		FStateTreeTransition& DialogueInterrupt = State_DailyAutonomousLife.AddTransition(
			EStateTreeTransitionTrigger::OnTick,
			EStateTreeTransitionType::GotoState,
			&State_ActiveDialogue);
		DialogueInterrupt.Priority = EStateTreeTransitionPriority::Medium;
		EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
			*EditorData,
			BrainEval,
			TEXT("bIsInActiveConversation"),
			DialogueInterrupt.AddConditionWithOuter<FStateTreeCompareBoolCondition>(&State_DailyAutonomousLife),
			true,
			EStateTreeExpressionOperand::And);
		EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
			*EditorData,
			BrainEval,
			TEXT("bHasPendingActionPlan"),
			DialogueInterrupt.AddConditionWithOuter<FStateTreeCompareBoolCondition>(&State_DailyAutonomousLife),
			false,
			EStateTreeExpressionOperand::And);

		FStateTreeTransition& DeliberationInterrupt = State_DailyAutonomousLife.AddTransition(
			EStateTreeTransitionTrigger::OnTick,
			EStateTreeTransitionType::GotoState,
			&State_AwaitingDeliberation);
		DeliberationInterrupt.Priority = EStateTreeTransitionPriority::Medium;
		EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
			*EditorData,
			BrainEval,
			TEXT("bIsAwaitingDeliberation"),
			DeliberationInterrupt.AddConditionWithOuter<FStateTreeCompareBoolCondition>(&State_DailyAutonomousLife),
			true,
			EStateTreeExpressionOperand::And);

		FStateTreeTransition& QueuedPlanInterrupt = State_DailyAutonomousLife.AddTransition(
			EStateTreeTransitionTrigger::OnTick,
			EStateTreeTransitionType::GotoState,
			&State_ExecuteActionPlan);
		QueuedPlanInterrupt.Priority = EStateTreeTransitionPriority::Normal;
		EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
			*EditorData,
			BrainEval,
			TEXT("bHasPendingActionPlan"),
			QueuedPlanInterrupt.AddConditionWithOuter<FStateTreeCompareBoolCondition>(&State_DailyAutonomousLife),
			true,
			EStateTreeExpressionOperand::And);

		auto AddDailyUtilityConsideration = [](UStateTreeState& ChildState, EEGA_DailyUtilityAxis Axis, const TCHAR* NodeName)
		{
			TStateTreeEditorNode<FEGA_StateTreeConsideration_DailyLifeUtility>& Cons =
				ChildState.AddConsideration<FEGA_StateTreeConsideration_DailyLifeUtility>();
			Cons.GetNode().Name = FName(NodeName);
			Cons.GetInstanceData().Axis = Axis;
			Cons.GetInstanceData().MinGossipMemoryImportance = 60.0f;
			Cons.GetInstanceData().GossipPeerSearchRadiusCm = 5000.0f;
		};

		UStateTreeState& State_ExecuteTomorrowGoal =
			State_DailyAutonomousLife.AddChildState(FName(TEXT("State_ExecuteTomorrowGoal")));
		UStateTreeState& State_WorkAtStation =
			State_DailyAutonomousLife.AddChildState(FName(TEXT("State_WorkAtStation")));
		UStateTreeState& State_SocialGossipWalk =
			State_DailyAutonomousLife.AddChildState(FName(TEXT("State_SocialGossipWalk")));
		UStateTreeState& State_RestOrEat =
			State_DailyAutonomousLife.AddChildState(FName(TEXT("State_RestOrEat")));

		// 4A. Execute Tomorrow Goal -> Enqueues Pauseable Normal_TomorrowGoal Plan -> State_ExecuteActionPlan
		{
			AddDailyUtilityConsideration(
				State_ExecuteTomorrowGoal,
				EEGA_DailyUtilityAxis::AutonomousTomorrowGoal,
				TEXT("Utility_TomorrowGoal"));

			TStateTreeEditorNode<FEGA_StateTreeCondition_HasAutonomousGoal>& GoalCond =
				State_ExecuteTomorrowGoal.AddEnterCondition<FEGA_StateTreeCondition_HasAutonomousGoal>();
			EditorData->AddPropertyBinding(BrainEval, TEXT("AutonomousGoalTag"), GoalCond, TEXT("BoundGoalTag"));
			EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
				*EditorData,
				BrainEval,
				TEXT("bIsIncapacitated"),
				State_ExecuteTomorrowGoal.AddEnterCondition<FStateTreeCompareBoolCondition>(),
				false,
				EStateTreeExpressionOperand::And);
			EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
				*EditorData,
				BrainEval,
				TEXT("bIsInCombat"),
				State_ExecuteTomorrowGoal.AddEnterCondition<FStateTreeCompareBoolCondition>(),
				false,
				EStateTreeExpressionOperand::And);

			EGA_ProvingGroundsAssetInternal::AddNamedTask<FEGA_StateTreeTask_EnqueueTomorrowGoalPlan>(
				State_ExecuteTomorrowGoal,
				TEXT("EnqueueTomorrowGoalPlan"));

			State_ExecuteTomorrowGoal.AddTransition(
				EStateTreeTransitionTrigger::OnStateSucceeded,
				EStateTreeTransitionType::GotoState,
				&State_ExecuteActionPlan);
			State_ExecuteTomorrowGoal.AddTransition(
				EStateTreeTransitionTrigger::OnStateFailed,
				EStateTreeTransitionType::GotoState,
				&State_DailyAutonomousLife);
		}

		// 4B. Work At Assigned Station (Depth 4 max: Root -> DailyAutonomousLife -> WorkAtStation -> Work_OccupyStation)
		{
			AddDailyUtilityConsideration(
				State_WorkAtStation,
				EEGA_DailyUtilityAxis::WorkAtAssignedStation,
				TEXT("Utility_WorkAtStation"));

			State_WorkAtStation.SelectionBehavior = EStateTreeStateSelectionBehavior::TrySelectChildrenInOrder;
			State_WorkAtStation.Parameters.Parameters.AddProperty(
				FName(TEXT("RoutineStationActor")),
				EPropertyBagPropertyType::Object,
				AActor::StaticClass());

			EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
				*EditorData,
				BrainEval,
				TEXT("bHasAssignedWorkStation"),
				State_WorkAtStation.AddEnterCondition<FStateTreeCompareBoolCondition>(),
				true,
				EStateTreeExpressionOperand::And);
			EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
				*EditorData,
				BrainEval,
				TEXT("bIsIncapacitated"),
				State_WorkAtStation.AddEnterCondition<FStateTreeCompareBoolCondition>(),
				false,
				EStateTreeExpressionOperand::And);
			EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
				*EditorData,
				BrainEval,
				TEXT("bIsInCombat"),
				State_WorkAtStation.AddEnterCondition<FStateTreeCompareBoolCondition>(),
				false,
				EStateTreeExpressionOperand::And);
			EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
				*EditorData,
				BrainEval,
				TEXT("bHasOpenAgentTask"),
				State_WorkAtStation.AddEnterCondition<FStateTreeCompareBoolCondition>(),
				false,
				EStateTreeExpressionOperand::And);

			// Immediately exit WorkAtStation when KnockedOut / PermanentlyDead / InCombat so KO'd NPCs never loop Working animations!
			FStateTreeTransition& IncapExit = State_WorkAtStation.AddTransition(
				EStateTreeTransitionTrigger::OnTick,
				EStateTreeTransitionType::GotoState,
				&State_RestOrEat);
			IncapExit.Priority = EStateTreeTransitionPriority::High;
			EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
				*EditorData,
				BrainEval,
				TEXT("bIsIncapacitated"),
				IncapExit.AddConditionWithOuter<FStateTreeCompareBoolCondition>(&State_WorkAtStation),
				true,
				EStateTreeExpressionOperand::And);

			FStateTreeTransition& CombatExit = State_WorkAtStation.AddTransition(
				EStateTreeTransitionTrigger::OnTick,
				EStateTreeTransitionType::GotoState,
				&State_RestOrEat);
			CombatExit.Priority = EStateTreeTransitionPriority::High;
			EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
				*EditorData,
				BrainEval,
				TEXT("bIsInCombat"),
				CombatExit.AddConditionWithOuter<FStateTreeCompareBoolCondition>(&State_WorkAtStation),
				true,
				EStateTreeExpressionOperand::And);

			// Re-evaluate Utility Selector whenever a Tomorrow Goal arrives or clock transitions into Late Night rest hours!
			FStateTreeTransition& GoalReeval = State_WorkAtStation.AddTransition(
				EStateTreeTransitionTrigger::OnTick,
				EStateTreeTransitionType::GotoState,
				&State_DailyAutonomousLife);
			GoalReeval.Priority = EStateTreeTransitionPriority::Normal;
			TStateTreeEditorNode<FEGA_StateTreeCondition_HasAutonomousGoal>& WorkGoalCond =
				GoalReeval.AddConditionWithOuter<FEGA_StateTreeCondition_HasAutonomousGoal>(&State_WorkAtStation);
			EditorData->AddPropertyBinding(BrainEval, TEXT("AutonomousGoalTag"), WorkGoalCond, TEXT("BoundGoalTag"));

			FStateTreeTransition& NightRestReeval = State_WorkAtStation.AddTransition(
				EStateTreeTransitionTrigger::OnTick,
				EStateTreeTransitionType::GotoState,
				&State_DailyAutonomousLife);
			NightRestReeval.Priority = EStateTreeTransitionPriority::Normal;
			EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
				*EditorData,
				BrainEval,
				TEXT("bIsLateNightRestHours"),
				NightRestReeval.AddConditionWithOuter<FStateTreeCompareBoolCondition>(&State_WorkAtStation),
				true,
				EStateTreeExpressionOperand::And);

			UStateTreeState& MoveToStation =
				State_WorkAtStation.AddChildState(FName(TEXT("Work_MoveToStation")));
			UStateTreeState& OccupyStation =
				State_WorkAtStation.AddChildState(FName(TEXT("Work_OccupyStation")));

			TStateTreeEditorNode<FEGA_StateTreeTask_ResolveIntentTarget>& ResolveStationTask =
				EGA_ProvingGroundsAssetInternal::AddResolveAndMoveTasks(
					*EditorData,
					MoveToStation,
					FName(TEXT("WorkStation")),
					4000.0f,
					120.0f,
					true,
					false,
					false);
			EGA_ProvingGroundsAssetInternal::BindNodeOutputToStateParam(
				*EditorData,
				ResolveStationTask,
				TEXT("ResolvedTargetActor"),
				State_WorkAtStation,
				TEXT("RoutineStationActor"));
			MoveToStation.AddTransition(
				EStateTreeTransitionTrigger::OnStateSucceeded,
				EStateTreeTransitionType::GotoState,
				&OccupyStation);
			MoveToStation.AddTransition(
				EStateTreeTransitionTrigger::OnStateFailed,
				EStateTreeTransitionType::GotoState,
				&State_RestOrEat);

			TStateTreeEditorNode<FEGA_StateTreeTask_WorkSmartObjectStation>& WorkTask =
				EGA_ProvingGroundsAssetInternal::AddNamedTask<FEGA_StateTreeTask_WorkSmartObjectStation>(
					OccupyStation,
					TEXT("OccupyWorkStation"));
			WorkTask.GetInstanceData().WorkDurationSeconds = 0.0f;
			WorkTask.GetInstanceData().bCompleteImmediately = false;
			EGA_ProvingGroundsAssetInternal::BindStateParamToNodeInput(
				*EditorData,
				State_WorkAtStation,
				TEXT("RoutineStationActor"),
				WorkTask,
				TEXT("StationActor"));
			OccupyStation.AddTransition(
				EStateTreeTransitionTrigger::OnStateCompleted,
				EStateTreeTransitionType::GotoState,
				&State_DailyAutonomousLife);
		}

		// 4C. Social Gossip Walk (Offline LOD 2 autonomous peer gossip with 0 LLM calls)
		{
			AddDailyUtilityConsideration(
				State_SocialGossipWalk,
				EEGA_DailyUtilityAxis::SocialGossipWalk,
				TEXT("Utility_SocialGossipWalk"));

			TStateTreeEditorNode<FEGA_StateTreeTask_SocialGossipWalk>& GossipTask =
				EGA_ProvingGroundsAssetInternal::AddNamedTask<FEGA_StateTreeTask_SocialGossipWalk>(
					State_SocialGossipWalk,
					TEXT("SocialGossipWalk"));
			GossipTask.GetInstanceData().MinGossipImportance = 60.0f;
			GossipTask.GetInstanceData().PeerSearchRadiusCm = 5000.0f;
			GossipTask.GetInstanceData().AcceptableRadiusCm = 180.0f;
			GossipTask.GetInstanceData().CooldownSeconds = 12.0f;

			State_SocialGossipWalk.AddTransition(
				EStateTreeTransitionTrigger::OnStateCompleted,
				EStateTreeTransitionType::GotoState,
				&State_DailyAutonomousLife);
		}

		// 4D. Rest / Eat / Calm Local Idle Watch (Late-night winner & calm unassigned fallback — zero aimless wandering!)
		{
			AddDailyUtilityConsideration(
				State_RestOrEat,
				EEGA_DailyUtilityAxis::RestOrIdleWatch,
				TEXT("Utility_RestOrIdleWatch"));

			State_RestOrEat.TasksCompletion = EStateTreeTaskCompletionType::All;

			TStateTreeEditorNode<FEGA_StateTreeTask_SetFocusAndStop>& RestStopTask =
				EGA_ProvingGroundsAssetInternal::AddNamedTask<FEGA_StateTreeTask_SetFocusAndStop>(
					State_RestOrEat,
					TEXT("RestStopAndClearFocus"));
			FEGA_StateTreeTask_SetFocusAndStopInstanceData& RestStopData = RestStopTask.GetInstanceData();
			RestStopData.FocusTargetActor = nullptr;
			RestStopData.bAutoResolveFocusTarget = false;
			RestStopData.bStopMovement = true;
			RestStopData.bClearFocusOnExit = true;
			RestStopData.bFinishImmediately = true;

			TStateTreeEditorNode<FEGA_StateTreeTask_WaitDuration>& RestWaitTask =
				EGA_ProvingGroundsAssetInternal::AddNamedTask<FEGA_StateTreeTask_WaitDuration>(
					State_RestOrEat,
					TEXT("RestCycleWait"));
			RestWaitTask.GetInstanceData().DurationSeconds = 3.0f;
			RestWaitTask.GetInstanceData().RandomDeviationSeconds = 0.4f;

			FStateTreeTransition& RestGoalReeval = State_RestOrEat.AddTransition(
				EStateTreeTransitionTrigger::OnTick,
				EStateTreeTransitionType::GotoState,
				&State_DailyAutonomousLife);
			RestGoalReeval.Priority = EStateTreeTransitionPriority::Normal;
			TStateTreeEditorNode<FEGA_StateTreeCondition_HasAutonomousGoal>& RestGoalCond =
				RestGoalReeval.AddConditionWithOuter<FEGA_StateTreeCondition_HasAutonomousGoal>(&State_RestOrEat);
			EditorData->AddPropertyBinding(BrainEval, TEXT("AutonomousGoalTag"), RestGoalCond, TEXT("BoundGoalTag"));

			State_RestOrEat.AddTransition(
				EStateTreeTransitionTrigger::OnStateCompleted,
				EStateTreeTransitionType::GotoState,
				&State_DailyAutonomousLife);
		}
	}

	// --------------------------------------------------------------------------------------------
	// Root Global Interrupts & Unified Action Plan Event Route
	// --------------------------------------------------------------------------------------------
	{
		FStateTreeTransition& GlobalIncapacitated = Root.AddTransition(
			EStateTreeTransitionTrigger::OnTick,
			EStateTreeTransitionType::GotoState,
			&State_Incapacitated);
		GlobalIncapacitated.Priority = EStateTreeTransitionPriority::Critical;
		EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
			*EditorData,
			BrainEval,
			TEXT("bIsIncapacitated"),
			GlobalIncapacitated.AddConditionWithOuter<FStateTreeCompareBoolCondition>(&Root),
			true,
			EStateTreeExpressionOperand::And);

		FStateTreeTransition& GlobalPanic = Root.AddTransition(
			EStateTreeTransitionTrigger::OnTick,
			EStateTreeTransitionType::GotoState,
			&State_System0_PanicFlee);
		GlobalPanic.Priority = EStateTreeTransitionPriority::Critical;
		EGA_ProvingGroundsAssetInternal::ConfigureFearCondition(
			*EditorData,
			BrainEval,
			GlobalPanic.AddConditionWithOuter<FEGA_StateTreeCondition_CheckBrainFloat>(&Root),
			EEGA_FloatCompareOperator::GreaterOrEqual,
			85.0f,
			EStateTreeExpressionOperand::And);
		EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
			*EditorData,
			BrainEval,
			TEXT("bHasVisibleThreat"),
			GlobalPanic.AddConditionWithOuter<FStateTreeCompareBoolCondition>(&Root),
			true,
			EStateTreeExpressionOperand::And);
		EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
			*EditorData,
			BrainEval,
			TEXT("bIsInActiveDialogue"),
			GlobalPanic.AddConditionWithOuter<FStateTreeCompareBoolCondition>(&Root),
			false,
			EStateTreeExpressionOperand::And);
		EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
			*EditorData,
			BrainEval,
			TEXT("bIsInCombat"),
			GlobalPanic.AddConditionWithOuter<FStateTreeCompareBoolCondition>(&Root),
			false,
			EStateTreeExpressionOperand::And);
		EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
			*EditorData,
			BrainEval,
			TEXT("bIsTownGuard"),
			GlobalPanic.AddConditionWithOuter<FStateTreeCompareBoolCondition>(&Root),
			false,
			EStateTreeExpressionOperand::And);
		EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
			*EditorData,
			BrainEval,
			TEXT("bIsIncapacitated"),
			GlobalPanic.AddConditionWithOuter<FStateTreeCompareBoolCondition>(&Root),
			false,
			EStateTreeExpressionOperand::And);

		FStateTreeTransition& IgnoreRoute = Root.AddTransition(
			EStateTreeTransitionTrigger::OnEvent,
			EGA_Tags::StateTreeEvent_System_IgnorePlayer,
			EStateTreeTransitionType::GotoState,
			&State_IgnoreQuarantine);
		IgnoreRoute.Priority = EStateTreeTransitionPriority::High;

		FStateTreeTransition& UniversalActionPlanRoute = Root.AddTransition(
			EStateTreeTransitionTrigger::OnEvent,
			EGA_Tags::StateTreeEvent_ActionPlan_Execute,
			EStateTreeTransitionType::GotoState,
			&State_ExecuteActionPlan);
		UniversalActionPlanRoute.Priority = EStateTreeTransitionPriority::High;
		// Prevent High-priority ActionPlan event from thrashing an active Critical PanicFlee (`FearScore >= 85 && bHasVisibleThreat`)!
		EGA_ProvingGroundsAssetInternal::ConfigureBoolCondition(
			*EditorData,
			BrainEval,
			TEXT("bHasVisibleThreat"),
			UniversalActionPlanRoute.AddConditionWithOuter<FStateTreeCompareBoolCondition>(&Root),
			false,
			EStateTreeExpressionOperand::And);
		EGA_ProvingGroundsAssetInternal::ConfigureFearCondition(
			*EditorData,
			BrainEval,
			UniversalActionPlanRoute.AddConditionWithOuter<FEGA_StateTreeCondition_CheckBrainFloat>(&Root),
			EEGA_FloatCompareOperator::Less,
			85.0f,
			EStateTreeExpressionOperand::Or);
	}

	EditorData->ReparentStates();

	FStateTreeCompilerLog CompilerLog;
	FStateTreeCompiler Compiler(CompilerLog);
	const bool bCompiled = Compiler.Compile(*StateTree);

	int32 ErrorCount = 0;
	int32 WarningCount = 0;
	TArray<FString> DiagnosticLines;
	for (const FStateTreeCompilerLogMessage& Msg : CompilerLog.GetMessages())
	{
		const FString Line = LexToString(Msg);
		DiagnosticLines.Add(Line);
		if (Msg.Severity == EMessageSeverity::Error)
		{
			++ErrorCount;
			UE_LOG(LogEGA, Error, TEXT("[EGA_ST_Compiler] %s"), *Line);
		}
		else if (Msg.Severity == EMessageSeverity::Warning || Msg.Severity == EMessageSeverity::PerformanceWarning)
		{
			++WarningCount;
			UE_LOG(LogEGA, Warning, TEXT("[EGA_ST_Compiler] %s"), *Line);
		}
		else
		{
			UE_LOG(LogEGA, Display, TEXT("[EGA_ST_Compiler] %s"), *Line);
		}
	}

	const FString Report = FString::Printf(
		TEXT("Compiled=%s Errors=%d Warnings=%d Messages=%d"),
		bCompiled ? TEXT("true") : TEXT("false"),
		ErrorCount,
		WarningCount,
		DiagnosticLines.Num());
	if (OutValidationReport) *OutValidationReport = Report;

	UE_LOG(LogEGA, Display, TEXT("[EGA_BuildProvingGrounds] ST_EGA_NPCMaster compiler report: %s"), *Report);

	if (!bCompiled || ErrorCount > 0 || WarningCount > 0)
	{
		UE_LOG(LogEGA, Error, TEXT("[EGA_BuildProvingGrounds] Refusing to save ST_EGA_NPCMaster due to compiler errors/warnings."));
		return nullptr;
	}

	if (!EGA_ProvingGroundsAssetInternal::SaveDataAssetPackageToDisk(Pkg, StateTree)) return nullptr;

	return StateTree;
}

bool UEGA_ProvingGroundsAssetLibrary::GenerateProvingGroundsMapAsset(
	UEGA_ConfigDataAsset* InDefaultConfig,
	UEGA_LorebookDataAsset* InTavernLorebook,
	UEGA_SkillDataAsset* InBartenderSkill,
	UEGA_SkillDataAsset* InMerchantHaggleSkill,
	UEGA_SkillDataAsset* InGuardInterrogationSkill,
	UStateTree* InMasterStateTree)
{
	static const TCHAR* MapPackagePath = TEXT("/EmbodiedGameAgent/Maps/L_EGA_ProvingGrounds");
	static const TCHAR* MapAssetName = TEXT("L_EGA_ProvingGrounds");

	const FString MapFilename = FPackageName::LongPackageNameToFilename(
		MapPackagePath,
		FPackageName::GetMapPackageExtension());
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(MapFilename), true);

	if (UPackage* ExistingLoadedPkg = FindObject<UPackage>(nullptr, MapPackagePath))
	{
		if (UWorld* ExistingWorld = UWorld::FindWorldInPackage(ExistingLoadedPkg))
		{
			ExistingWorld->DestroyWorld(false);
			ExistingWorld->Rename(
				nullptr,
				GetTransientPackage(),
				REN_DontCreateRedirectors | REN_NonTransactional);
		}
		ResetLoaders(ExistingLoadedPkg);
	}

	if (IFileManager::Get().FileExists(*MapFilename))
	{
		IFileManager::Get().Delete(*MapFilename, false, true, true);
	}

	UPackage* WorldPackage = CreatePackage(MapPackagePath);
	if (!WorldPackage) return false;
	WorldPackage->MarkAsFullyLoaded();

	UWorld::InitializationValues InitValues = UWorld::InitializationValues()
		.CreatePhysicsScene(true)
		.ShouldSimulatePhysics(false)
		.EnableTraceCollision(true)
		.CreateNavigation(true)
		.CreateAISystem(true)
		.CreateWorldPartition(false)
		.EnableWorldPartitionStreaming(false);

	UWorld* NewWorld = UWorld::CreateWorld(
		EWorldType::Editor,
		/*bInformEngineOfWorld=*/false,
		FName(MapAssetName),
		WorldPackage,
		/*bAddToRoot=*/false,
		ERHIFeatureLevel::Num,
		&InitValues);
	if (!IsValid(NewWorld) || !IsValid(NewWorld->PersistentLevel)) return false;

	if (GEditor) GEditor->InitBuilderBrush(NewWorld);
	NewWorld->SetFlags(RF_Public | RF_Standalone | RF_Transactional);
	NewWorld->ThumbnailInfo = NewObject<UWorldThumbnailInfo>(NewWorld, NAME_None, RF_Transactional);

	if (AWorldSettings* WorldSettings = NewWorld->GetWorldSettings())
	{
		WorldSettings->DefaultGameMode = AEGA_ProvingGroundsGameMode::StaticClass();
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	AEGA_ProvingGroundsBuilder* ProvingBuilder = NewWorld->SpawnActor<AEGA_ProvingGroundsBuilder>(
		AEGA_ProvingGroundsBuilder::StaticClass(),
		FVector::ZeroVector,
		FRotator::ZeroRotator,
		SpawnParams);
	if (!IsValid(ProvingBuilder))
	{
		NewWorld->DestroyWorld(false);
		return false;
	}

	ProvingBuilder->bAutoBuildOnBeginPlay = true;
	ProvingBuilder->EnsureLightingAndEnvironment(true);
	ProvingBuilder->EnsureFloorAndPlayerStarts();

	TInlineComponentArray<UActorComponent*> BuilderComponents(ProvingBuilder);
	for (UActorComponent* Comp : BuilderComponents)
	{
		if (!IsValid(Comp) || Comp->IsDefaultSubobject() || Comp->HasAnyFlags(RF_Transient)) continue;
		Comp->CreationMethod = EComponentCreationMethod::Instance;
		ProvingBuilder->AddInstanceComponent(Comp);
	}

	AEGA_SandboxArenaManager* ArenaManager = NewWorld->SpawnActor<AEGA_SandboxArenaManager>(
		AEGA_SandboxArenaManager::StaticClass(),
		FVector::ZeroVector,
		FRotator::ZeroRotator,
		SpawnParams);
	if (!IsValid(ArenaManager))
	{
		NewWorld->DestroyWorld(false);
		return false;
	}

	ArenaManager->bAutoSpawnSandboxRigOnBeginPlay = false;
	ArenaManager->bAutoBindProvingGroundsBuilderOnBeginPlay = true;
	ArenaManager->TavernLocationTag = EGA_Tags::Location_Tavern;
	ArenaManager->AlleyCrimeSceneLocationTag = EGA_Tags::Location_AlleyBack;
	ArenaManager->ShowcaseConfigAsset = InDefaultConfig;
	ArenaManager->TavernLorebookAsset = InTavernLorebook;
	ArenaManager->BartenderSkillAsset = InBartenderSkill;
	ArenaManager->MerchantHaggleSkillAsset = InMerchantHaggleSkill;
	ArenaManager->GuardInterrogationSkillAsset = InGuardInterrogationSkill;

	// Ensure ANavMeshBoundsVolume & built Dynamic RecastNavMesh cover the arena
	ANavMeshBoundsVolume* BoundsVolume = nullptr;
	for (TActorIterator<ANavMeshBoundsVolume> It(NewWorld); It; ++It)
	{
		if (IsValid(*It))
		{
			BoundsVolume = *It;
			break;
		}
	}
	if (!IsValid(BoundsVolume))
	{
		BoundsVolume = NewWorld->SpawnActor<ANavMeshBoundsVolume>(
			ANavMeshBoundsVolume::StaticClass(),
			FVector(0.0f, 0.0f, 200.0f),
			FRotator::ZeroRotator,
			SpawnParams);
	}
	if (IsValid(BoundsVolume))
	{
		if (!BoundsVolume->Brush)
		{
			UCubeBuilder* CubeBuilder = NewObject<UCubeBuilder>();
			CubeBuilder->X = 14400.0f;
			CubeBuilder->Y = 10400.0f;
			CubeBuilder->Z = 1000.0f;
			UActorFactory::CreateBrushForVolumeActor(BoundsVolume, CubeBuilder);
		}
		BoundsVolume->PostEditChange();
	}

	NewWorld->UpdateWorldComponents(true, false);

	int32 BuiltNavMeshTiles = 0;
	if (UNavigationSystemV1* NavSys = Cast<UNavigationSystemV1>(NewWorld->GetNavigationSystem()))
	{
		NavSys->RemoveNavigationBuildLock(
			ENavigationBuildLock::NoUpdateInEditor
			| ENavigationBuildLock::NoUpdateInPIE
			| ENavigationBuildLock::InitialLock
			| ENavigationBuildLock::Custom
			| ENavigationBuildLock::AsyncLoadLock);

		if (IsValid(BoundsVolume))
		{
			NavSys->OnNavigationBoundsUpdated(BoundsVolume);
		}

		++GFrameCounter;
		NavSys->Tick(0.01f);

		if (ARecastNavMesh* RecastNavMesh = Cast<ARecastNavMesh>(
			NavSys->GetDefaultNavDataInstance(FNavigationSystem::Create)))
		{
			EGA_ProvingGroundsAssetInternal::SetReflectedEnumProperty(
				RecastNavMesh,
				TEXT("RuntimeGeneration"),
				static_cast<uint8>(ERuntimeGenerationType::Dynamic));

			NavSys->Build();
			RecastNavMesh->EnsureBuildCompletion();
			BuiltNavMeshTiles = RecastNavMesh->GetNumActiveTiles();
			UE_LOG(
				LogEGA,
				Display,
				TEXT("[EGA_BuildProvingGrounds] NavMesh built (%s): ActiveTiles=%d, RuntimeGeneration=Dynamic."),
				*RecastNavMesh->GetName(),
				BuiltNavMeshTiles);
		}
	}

	if (!IsValid(BoundsVolume) || BuiltNavMeshTiles <= 0)
	{
		UE_LOG(
			LogEGA,
			Error,
			TEXT("[EGA_BuildProvingGrounds] NavMesh generation validation failed (BoundsVolume=%d, ActiveTiles=%d)."),
			IsValid(BoundsVolume) ? 1 : 0,
			BuiltNavMeshTiles);
		NewWorld->DestroyWorld(false);
		return false;
	}

	(void)InMasterStateTree;

	WorldPackage->MarkPackageDirty();
	FAssetRegistryModule::AssetCreated(NewWorld);

	FSavePackageArgs MapSaveArgs;
	MapSaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
	MapSaveArgs.SaveFlags = SAVE_NoError;
	const bool bSavedMap = UPackage::SavePackage(WorldPackage, NewWorld, *MapFilename, MapSaveArgs);
	NewWorld->DestroyWorld(false);
	if (!bSavedMap) return false;

	if (FModuleManager::Get().IsModuleLoaded(TEXT("AssetRegistry")))
	{
		FAssetRegistryModule& AssetRegistryModule = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
		AssetRegistryModule.Get().ScanModifiedAssetFiles(
			{ MapFilename },
			UE::AssetRegistry::EScanFlags::IgnoreInvalidPathWarning);
	}

	return IFileManager::Get().FileSize(*MapFilename) > 0;
}

bool UEGA_ProvingGroundsAssetLibrary::GenerateAllProvingGroundsAssets()
{
	UEGA_ConfigDataAsset* DefaultConfig = GenerateDefaultConfigAsset();
	if (!DefaultConfig)
	{
		UE_LOG(LogEGA, Error, TEXT("[EGA_BuildProvingGrounds] Failed to generate DA_EGA_DefaultConfig."));
		return false;
	}

	TArray<UEGA_CharacterCardDataAsset*> Cards;
	if (!GenerateShowcaseCharacterCards(Cards))
	{
		UE_LOG(LogEGA, Error, TEXT("[EGA_BuildProvingGrounds] Failed to generate 5 showcase CharacterCard DataAssets."));
		return false;
	}

	UEGA_LorebookDataAsset* TavernLorebook = GenerateOakhavenLorebookAsset();
	if (!TavernLorebook)
	{
		UE_LOG(LogEGA, Error, TEXT("[EGA_BuildProvingGrounds] Failed to generate DA_EGA_Lore_OakhavenTavern."));
		return false;
	}

	UEGA_SkillDataAsset* BartenderSkill = nullptr;
	UEGA_SkillDataAsset* MerchantHaggleSkill = nullptr;
	UEGA_SkillDataAsset* GuardInterrogationSkill = nullptr;
	if (!GenerateShowcaseSkillAssets(BartenderSkill, MerchantHaggleSkill, GuardInterrogationSkill))
	{
		UE_LOG(LogEGA, Error, TEXT("[EGA_BuildProvingGrounds] Failed to generate 3 showcase Skill DataAssets."));
		return false;
	}

	UEGA_SkillDataAsset* UniversalEmbodiedSkill = GenerateUniversalEmbodiedSkillAsset();
	if (!UniversalEmbodiedSkill)
	{
		UE_LOG(LogEGA, Error, TEXT("[EGA_BuildProvingGrounds] Failed to generate DA_EGA_Skill_UniversalEmbodied."));
		return false;
	}

	UEGA_SkillDataAsset* CommerceSkill = nullptr;
	UEGA_SkillDataAsset* CrisisSkill = nullptr;
	if (!GenerateContextualSkillAssets(CommerceSkill, CrisisSkill))
	{
		UE_LOG(LogEGA, Error, TEXT("[EGA_BuildProvingGrounds] Failed to generate contextual skills (Commerce / CrisisResponse)."));
		return false;
	}

	FString StateTreeReport;
	UStateTree* MasterStateTree = GenerateMasterNPCStateTreeAsset(&StateTreeReport);
	if (!MasterStateTree)
	{
		UE_LOG(LogEGA, Error, TEXT("[EGA_BuildProvingGrounds] Failed to generate/compile /EmbodiedGameAgent/AI/ST_EGA_NPCMaster (%s)."), *StateTreeReport);
		return false;
	}

	if (!GenerateProvingGroundsMapAsset(
		DefaultConfig,
		TavernLorebook,
		BartenderSkill,
		MerchantHaggleSkill,
		GuardInterrogationSkill,
		MasterStateTree))
	{
		UE_LOG(LogEGA, Error, TEXT("[EGA_BuildProvingGrounds] Failed to generate map /EmbodiedGameAgent/Maps/L_EGA_ProvingGrounds."));
		return false;
	}

	UE_LOG(
		LogEGA,
		Display,
		TEXT("[EGA_BuildProvingGrounds] Successfully materialized 13 DataAssets + ST_EGA_NPCMaster (%s) + L_EGA_ProvingGrounds.umap under /EmbodiedGameAgent/!"),
		*StateTreeReport);
	return true;
}

UEGA_BuildProvingGroundsCommandlet::UEGA_BuildProvingGroundsCommandlet()
{
	IsClient = false;
	IsEditor = true;
	IsServer = false;
	LogToConsole = true;
}

int32 UEGA_BuildProvingGroundsCommandlet::Main(const FString& Params)
{
	(void)Params;
	if (!UEGA_ProvingGroundsAssetLibrary::GenerateAllProvingGroundsAssets())
	{
		UE_LOG(LogEGA, Error, TEXT("[EGA_BuildProvingGrounds] Commandlet failed."));
		return 1;
	}
	return 0;
}
