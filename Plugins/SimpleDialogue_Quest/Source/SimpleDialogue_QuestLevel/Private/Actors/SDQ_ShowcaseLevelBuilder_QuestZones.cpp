// Copyright @Xilan

#include "Actors/SDQ_ShowcaseLevelBuilder.h"
#include "Actors/SDQ_ShowcaseActionPedestal.h"
#include "Actors/SDQ_ShowcaseBoothSign.h"
#include "Actors/SDQ_ShowcaseBuilderHelpers.h"
#include "Actors/SDQ_ShowcaseLocationZone.h"
#include "Actors/SDQ_ShowcaseNPC.h"
#include "Components/SDQ_DialogueComponent.h"
#include "Modules/SDQ_QuestObjectives.h"
#include "Types/SDQ_DialogueAction.h"
#include "Types/SDQ_DialogueCondition.h"
#include "Types/SDQ_ShowcaseTags.h"
#include "Types/SDQ_Tags.h"

void ASDQ_ShowcaseLevelBuilder::BuildZone05_QuestObjectives()
{
	UWorld* World = GetWorld();
	if (!World) return;

	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// 说明立牌
	ASDQ_ShowcaseBoothSign* Sign = GetOrSpawnLocalVisualActor<ASDQ_ShowcaseBoothSign>(World, FVector(-5600.f, +1500.f, 125.f), FRotator(0.f, -45.f, 0.f), P);
	if (Sign)
	{
		Sign->SetSignContent(
			TEXT("展区 05: 单人多阶段任务树与背包预扫描"),
			TEXT("• 4 大内置任务目标: ReachLocation / TalkToNPC / CollectItem / GameplayEvent\n• 选项前置依赖锁定 (EnableConditions + LockedReasonText 动态置灰)\n• 收集目标存量背包预扫描 (Pre-Scan: 接取时即显示存量进度)\n• 阶段乱序跳步 (bAllowOutOfOrderSkipToStage 序列打破与进度同步)"),
			TEXT("1. 未完成前置任务尝试接取主线: 选项被置灰锁定并显示红字原因\n2. 先去矿石台捡2块矿石，找里奥完成前置，接主线: 追踪器直接显示 [2/2]！\n3. 踏入熔炉蓝色区域完成 Stage A；或直接去铁砧台捶打胚料: 自动乱序跳步进入 Stage B！\n4. 去哥布林靶机按2次E: 击杀完成，任务成功并自动发放荣誉奖励！"),
			TEXT("• 乱序跳步测试: 在 Stage A 期间直接使用铁砧胚料台(Stage B)或哥布林靶机(Stage C)，验证任务自动跳进目标阶段并直接记入对应进度！")
		);
	}

	USDQ_NPCDefinition* NPCDef_Apprentice = SDQ_ShowcaseBuilderUtils::GetOrCreateNPCDef(this, TEXT("NPCDef_05_Apprentice"), SDQ_ShowcaseTags::NPC_ApprenticeLeo, FText::FromString(TEXT("学徒里奥")));
	USDQ_NPCDefinition* NPCDef_Hidden = SDQ_ShowcaseBuilderUtils::GetOrCreateNPCDef(this, TEXT("NPCDef_05_Hidden"), SDQ_ShowcaseTags::NPC_HiddenObjectiveTarget, FText::FromString(TEXT("隐藏测试NPC")));
	USDQ_NPCDefinition* NPCDef_Blacksmith = SDQ_ShowcaseBuilderUtils::GetOrCreateNPCDef(this, TEXT("NPCDef_05_Blacksmith"), SDQ_ShowcaseTags::NPC_BlacksmithGrom, FText::FromString(TEXT("铁匠格罗姆")));
	USDQ_ItemDefinition* ItemDef_LegendarySword = SDQ_ShowcaseBuilderUtils::GetOrCreateItemDef(this, TEXT("ItemDef_05_LegendarySword"), SDQ_ShowcaseTags::Item_LegendarySword, FText::FromString(TEXT("传奇之剑奖励")));
	USDQ_ItemDefinition* ItemDef_Ore = SDQ_ShowcaseBuilderUtils::GetOrCreateItemDef(this, TEXT("ItemDef_05_Ore"), SDQ_ShowcaseTags::Item_IronOre, FText::FromString(TEXT("铁矿石")));
	CreatedAssets.AddUnique(NPCDef_Apprentice);
	CreatedAssets.AddUnique(NPCDef_Hidden);
	CreatedAssets.AddUnique(NPCDef_Blacksmith);
	CreatedAssets.AddUnique(ItemDef_LegendarySword);
	CreatedAssets.AddUnique(ItemDef_Ore);

	// ---- 前置任务 QA_05_Prereq ----
	USDQ_QuestAsset* QA_Pre = SDQ_ShowcaseBuilderUtils::GetOrCreateQuestAsset(this, TEXT("QA_05_Prereq"));
	QA_Pre->QuestTag = SDQ_ShowcaseTags::Quest_05_Prereq;
	QA_Pre->QuestName = FText::FromString(TEXT("铁匠的认可 (前置任务)"));
	QA_Pre->InitialStageTag = SDQ_ShowcaseTags::Stage_05_TalkApprentice;
	{
		FSDQ_QuestStageDef PreStage;
		PreStage.ShortDirective = FText::FromString(TEXT("与学徒里奥交谈"));
		UQuestObjective_TalkToNPC* ObjTalkApprentice = NewObject<UQuestObjective_TalkToNPC>(QA_Pre);
		ObjTalkApprentice->ObjectiveDescription = FText::FromString(TEXT("[必做] 与学徒里奥交谈"));
		ObjTalkApprentice->SetTargetNPCDef(NPCDef_Apprentice);
		PreStage.Objectives.Add(ObjTalkApprentice);

		FSDQ_QuestTransition PreTrans;
		PreTrans.TargetStageTag = SDQ_Tags::Quest::Stage::Success;
		PreStage.Transitions.Add(PreTrans);
		QA_Pre->Stages.Add(SDQ_ShowcaseTags::Stage_05_TalkApprentice, PreStage);

		FSDQ_QuestStageDef PreSuccessStage;
		PreSuccessStage.ShortDirective = FText::FromString(TEXT("前置已完成"));
		PreSuccessStage.QuestStateIfReachingThisStage = ESDQ_QuestState::Succeeded;
		QA_Pre->Stages.Add(SDQ_Tags::Quest::Stage::Success, PreSuccessStage);
	}
	SDQ_ShowcaseBuilderUtils::FinalizeQuestGuids(QA_Pre, TEXT("QA_05_Pre"));
	CreatedAssets.AddUnique(QA_Pre);

	// ---- 主线任务 QA_05_MasterObjectives ----
	USDQ_QuestAsset* QA_Master = SDQ_ShowcaseBuilderUtils::GetOrCreateQuestAsset(this, TEXT("QA_05_MasterObjectives"));
	QA_Master->QuestTag = SDQ_ShowcaseTags::Quest_05_Master;
	QA_Master->QuestName = FText::FromString(TEXT("锻造传奇之剑 (主线大任务)"));
	QA_Master->PrerequisiteQuests.Add(QA_Pre);
	QA_Master->InitialStageTag = SDQ_ShowcaseTags::Stage_05_PrepareForge;
	{
		FSDQ_QuestItemReward MasterReward;
		MasterReward.ItemDef = ItemDef_LegendarySword;
		MasterReward.Quantity = 5;
		QA_Master->ItemRewards.Add(MasterReward);

		// Stage A: 熔炉 + 收集 + 可选闲聊 + 隐藏目标
		FSDQ_QuestStageDef Stage1;
		Stage1.ShortDirective = FText::FromString(TEXT("准备材料与熔炉"));

		UQuestObjective_ReachLocation* ObjReach = NewObject<UQuestObjective_ReachLocation>(QA_Master);
		ObjReach->ObjectiveDescription = FText::FromString(TEXT("[必做] 踏入铁匠铺熔炉区域"));
		ObjReach->SetTargetLocationTag(SDQ_ShowcaseTags::Location_PersonalForge);
		Stage1.Objectives.Add(ObjReach);

		UQuestObjective_CollectItem* ObjCollect = NewObject<UQuestObjective_CollectItem>(QA_Master);
		ObjCollect->ObjectiveDescription = FText::FromString(TEXT("[必做] 收集铁矿石 (支持预扫描)"));
		ObjCollect->SetTargetItemDef(ItemDef_Ore);
		ObjCollect->SetTargetQuantity(2);
		Stage1.Objectives.Add(ObjCollect);

		UQuestObjective_TalkToNPC* ObjOptTalk = NewObject<UQuestObjective_TalkToNPC>(QA_Master);
		ObjOptTalk->ObjectiveDescription = FText::FromString(TEXT("[可选] 与学徒里奥闲聊 (不阻塞流转)"));
		ObjOptTalk->SetTargetNPCDef(NPCDef_Apprentice);
		ObjOptTalk->bIsOptional = true;
		Stage1.Objectives.Add(ObjOptTalk);

		UQuestObjective_TalkToNPC* ObjHidden = NewObject<UQuestObjective_TalkToNPC>(QA_Master);
		ObjHidden->ObjectiveDescription = FText::FromString(TEXT("【异常】如果你在UI看到此行说明 bIsHidden 过滤失效！"));
		ObjHidden->SetTargetNPCDef(NPCDef_Hidden);
		ObjHidden->bIsOptional = true;
		ObjHidden->bIsHidden = true;
		Stage1.Objectives.Add(ObjHidden);

		FSDQ_QuestTransition TransToStage2;
		TransToStage2.TargetStageTag = SDQ_ShowcaseTags::Stage_05_HammerAnvil;
		Stage1.Transitions.Add(TransToStage2);
		QA_Master->Stages.Add(SDQ_ShowcaseTags::Stage_05_PrepareForge, Stage1);

		// Stage B: 铁砧捶打胚料 (独立事件标签，支持乱序跳入)
		FSDQ_QuestStageDef Stage2;
		Stage2.ShortDirective = FText::FromString(TEXT("在铁砧旁捶打胚料"));
		Stage2.bAllowOutOfOrderSkipToStage = true;
		UQuestObjective_GameplayEvent* ObjAnvil = NewObject<UQuestObjective_GameplayEvent>(QA_Master);
		ObjAnvil->ObjectiveDescription = FText::FromString(TEXT("[必做] 在铁砧旁捶打胚料 (1/1)"));
		ObjAnvil->EventTag = SDQ_ShowcaseTags::Event_HammerAnvil;
		ObjAnvil->TargetTag = SDQ_ShowcaseTags::NPC_BlacksmithGrom;
		ObjAnvil->RequiredCount = 1;
		Stage2.Objectives.Add(ObjAnvil);

		FSDQ_QuestTransition TransToStage3;
		TransToStage3.TargetStageTag = SDQ_ShowcaseTags::Stage_05_DefeatGoblins;
		Stage2.Transitions.Add(TransToStage3);
		QA_Master->Stages.Add(SDQ_ShowcaseTags::Stage_05_HammerAnvil, Stage2);

		// Stage C: 击退偷矿哥布林 (独立事件与目标标签，支持乱序跳入)
		FSDQ_QuestStageDef Stage3;
		Stage3.ShortDirective = FText::FromString(TEXT("击退偷矿哥布林"));
		Stage3.bAllowOutOfOrderSkipToStage = true;
		UQuestObjective_GameplayEvent* ObjKill = NewObject<UQuestObjective_GameplayEvent>(QA_Master);
		ObjKill->ObjectiveDescription = FText::FromString(TEXT("[必做] 击退偷矿哥布林 (2/2)"));
		ObjKill->EventTag = SDQ_ShowcaseTags::Event_DefeatGoblin;
		ObjKill->TargetTag = SDQ_ShowcaseTags::Target_Goblin;
		ObjKill->RequiredCount = 2;
		Stage3.Objectives.Add(ObjKill);

		FSDQ_QuestTransition TransToFinal;
		TransToFinal.TargetStageTag = SDQ_Tags::Quest::Stage::Success;
		Stage3.Transitions.Add(TransToFinal);
		QA_Master->Stages.Add(SDQ_ShowcaseTags::Stage_05_DefeatGoblins, Stage3);

		FSDQ_QuestStageDef MasterSuccess;
		MasterSuccess.ShortDirective = FText::FromString(TEXT("传奇之剑锻造完毕"));
		MasterSuccess.QuestStateIfReachingThisStage = ESDQ_QuestState::Succeeded;
		QA_Master->Stages.Add(SDQ_Tags::Quest::Stage::Success, MasterSuccess);
	}
	SDQ_ShowcaseBuilderUtils::FinalizeQuestGuids(QA_Master, TEXT("QA_05_Master"));
	CreatedAssets.AddUnique(QA_Master);

	// ---- Bug #5 验证任务 QA_05_Bug5 ----
	USDQ_QuestAsset* QA_Bug5 = SDQ_ShowcaseBuilderUtils::GetOrCreateQuestAsset(this, TEXT("QA_05_Bug5"));
	QA_Bug5->QuestTag = SDQ_ShowcaseTags::Quest_05_Bug5;
	QA_Bug5->QuestName = FText::FromString(TEXT("再次与铁匠交谈 (Bug #5 验证)"));
	QA_Bug5->InitialStageTag = SDQ_ShowcaseTags::Stage_05_TalkSmithAgain;
	{
		FSDQ_QuestStageDef Bug5Stage;
		Bug5Stage.ShortDirective = FText::FromString(TEXT("再次与铁匠交谈"));
		UQuestObjective_TalkToNPC* ObjTalkSmith = NewObject<UQuestObjective_TalkToNPC>(QA_Bug5);
		ObjTalkSmith->ObjectiveDescription = FText::FromString(TEXT("[必做] 再次与铁匠交谈 (验证退出当前对话不会被秒完成)"));
		ObjTalkSmith->SetTargetNPCDef(NPCDef_Blacksmith);
		Bug5Stage.Objectives.Add(ObjTalkSmith);

		FSDQ_QuestTransition Bug5Trans;
		Bug5Trans.TargetStageTag = SDQ_Tags::Quest::Stage::Success;
		Bug5Stage.Transitions.Add(Bug5Trans);
		QA_Bug5->Stages.Add(SDQ_ShowcaseTags::Stage_05_TalkSmithAgain, Bug5Stage);

		FSDQ_QuestStageDef Bug5Success;
		Bug5Success.ShortDirective = FText::FromString(TEXT("已完成再次交谈"));
		Bug5Success.QuestStateIfReachingThisStage = ESDQ_QuestState::Succeeded;
		QA_Bug5->Stages.Add(SDQ_Tags::Quest::Stage::Success, Bug5Success);
	}
	SDQ_ShowcaseBuilderUtils::FinalizeQuestGuids(QA_Bug5, TEXT("QA_05_Bug5"));
	CreatedAssets.AddUnique(QA_Bug5);

	// ---- NPC 5A: 铁匠格罗姆 ----
	USDQ_DialogueAsset* DA_Smith = SDQ_ShowcaseBuilderUtils::GetOrCreateDialogueAsset(this, TEXT("DA_05_SmithForge"));
	{
		FSDQ_DialogueNode StartNode;
		StartNode.DialogueText = FText::FromString(TEXT("我是铁匠格罗姆。想要打造传奇之剑，必须先通过我的学徒认可！"));

		FSDQ_DialogueOption OptPre;
		OptPre.OptionText = FText::FromString(TEXT("【接取前置任务】铁匠的认可 (去找学徒里奥对话)"));
		FSDQ_Action_StartQuest ActStartPre;
		ActStartPre.QuestAsset = QA_Pre;
		OptPre.OnSelectActions.Add(FInstancedStruct::Make(ActStartPre));
		OptPre.NextNodeID = NAME_None;
		StartNode.Options.Add(OptPre);

		FSDQ_DialogueOption OptMaster;
		OptMaster.OptionText = FText::FromString(TEXT("【接取主线大任务】锻造传奇之剑 (需先完成前置)"));
		FSDQ_Condition_QuestState PreCond;
		PreCond.QuestAsset = QA_Pre;
		PreCond.RequiredState = ESDQ_QuestState::Succeeded;
		OptMaster.EnableConditions.Add(FInstancedStruct::Make(PreCond));
		OptMaster.LockedReasonText = FText::FromString(TEXT("需先完成前置任务：铁匠的认可（先找学徒里奥交谈）"));
		FSDQ_Action_StartQuest ActStartMaster;
		ActStartMaster.QuestAsset = QA_Master;
		OptMaster.OnSelectActions.Add(FInstancedStruct::Make(ActStartMaster));
		OptMaster.NextNodeID = NAME_None;
		StartNode.Options.Add(OptMaster);

		FSDQ_DialogueOption OptBug5;
		OptBug5.OptionText = FText::FromString(TEXT("【Bug #5 验证】接取'再次与铁匠交谈'任务 (验证关闭对话不会被秒完成)"));
		FSDQ_Action_StartQuest ActBug5;
		ActBug5.QuestAsset = QA_Bug5;
		OptBug5.OnSelectActions.Add(FInstancedStruct::Make(ActBug5));
		OptBug5.NextNodeID = NAME_None;
		StartNode.Options.Add(OptBug5);

		FSDQ_DialogueOption OptExit;
		OptExit.bTrackReadState = false;
		OptExit.OptionText = FText::FromString(TEXT("离开"));
		OptExit.NextNodeID = NAME_None;
		StartNode.Options.Add(OptExit);

		DA_Smith->GraphNodes.Add(TEXT("Start"), StartNode);
		DA_Smith->StartNodeID = TEXT("Start");
	}
	SDQ_ShowcaseBuilderUtils::FinalizeDialogueGuids(DA_Smith, TEXT("Zone05_Smith"));
	CreatedAssets.AddUnique(DA_Smith);
	RegisterNPCDialogueBinding(SDQ_ShowcaseTags::NPC_BlacksmithGrom, { DA_Smith });

	ASDQ_ShowcaseNPC* SmithNPC = GetOrSpawnActor<ASDQ_ShowcaseNPC>(World, FVector(-5200.f, +3200.f, 96.f), FRotator(0.f, -90.f, 0.f), P);
	if (SmithNPC)
	{
		if (World->GetNetMode() != NM_Client)
		{
			SmithNPC->NPCTag = SDQ_ShowcaseTags::NPC_BlacksmithGrom;
			SmithNPC->DisplayName = FText::FromString(TEXT("铁匠格罗姆"));
			SmithNPC->NPCColor = FLinearColor(0.8f, 0.4f, 0.1f);
			SmithNPC->ApplyVisualConfig();
			SmithNPC->ForceNetUpdate();
		}
		if (USDQ_DialogueComponent* DComp = SmithNPC->GetDialogueComponent())
		{
			DComp->AvailableDialogues = { DA_Smith };
		}
	}

	// ---- NPC 5B: 学徒里奥 ----
	USDQ_DialogueAsset* DA_Leo = SDQ_ShowcaseBuilderUtils::GetOrCreateDialogueAsset(this, TEXT("DA_05_CaptainLeo"));
	{
		FSDQ_DialogueNode StartNode;
		StartNode.DialogueText = FText::FromString(TEXT("师傅让我在这里协助你。我已经向师傅汇报了你的到来，前置任务已经完成！"));
		FSDQ_DialogueOption OptExit;
		OptExit.bTrackReadState = false;
		OptExit.OptionText = FText::FromString(TEXT("多谢里奥！"));
		OptExit.NextNodeID = NAME_None;
		StartNode.Options.Add(OptExit);
		DA_Leo->GraphNodes.Add(TEXT("Start"), StartNode);
		DA_Leo->StartNodeID = TEXT("Start");
	}
	SDQ_ShowcaseBuilderUtils::FinalizeDialogueGuids(DA_Leo, TEXT("Zone05_Leo"));
	CreatedAssets.AddUnique(DA_Leo);
	RegisterNPCDialogueBinding(SDQ_ShowcaseTags::NPC_ApprenticeLeo, { DA_Leo });

	ASDQ_ShowcaseNPC* ApprenticeNPC = GetOrSpawnActor<ASDQ_ShowcaseNPC>(World, FVector(-4500.f, +3200.f, 96.f), FRotator(0.f, -90.f, 0.f), P);
	if (ApprenticeNPC)
	{
		if (World->GetNetMode() != NM_Client)
		{
			ApprenticeNPC->NPCTag = SDQ_ShowcaseTags::NPC_ApprenticeLeo;
			ApprenticeNPC->DisplayName = FText::FromString(TEXT("学徒里奥"));
			ApprenticeNPC->NPCColor = FLinearColor(0.2f, 0.7f, 0.9f);
			ApprenticeNPC->ApplyVisualConfig();
			ApprenticeNPC->ForceNetUpdate();
		}
		if (USDQ_DialogueComponent* DComp = ApprenticeNPC->GetDialogueComponent())
		{
			DComp->AvailableDialogues = { DA_Leo };
		}
	}

	// 铁匠铺触发体积 Zone_5A (个人任务永久保留，独立 LocationTag)
	ASDQ_ShowcaseLocationZone* ZoneForge = GetOrSpawnActor<ASDQ_ShowcaseLocationZone>(World, FVector(-3700.f, +3200.f, 150.f), FRotator::ZeroRotator, P);
	if (ZoneForge && World->GetNetMode() != NM_Client)
	{
		ZoneForge->ConfigureZone(SDQ_ShowcaseTags::Location_PersonalForge, FText::FromString(TEXT("铁匠铺熔炉")), false, false);
	}

	// 矿石采集台
	ASDQ_ShowcaseActionPedestal* PedOre = GetOrSpawnActor<ASDQ_ShowcaseActionPedestal>(World, FVector(-5200.f, +2200.f, 50.f), FRotator(0.f, -90.f, 0.f), P);
	if (PedOre && World->GetNetMode() != NM_Client)
	{
		PedOre->Mode = ESDQ_PedestalMode::GiveOrRemovePlayerItem;
		PedOre->Title = FText::FromString(TEXT("铁矿石采集台"));
		PedOre->Subtitle = FText::FromString(TEXT("按 [E] 采集 +1 块铁矿石 (测试接取前预扫与收集进度)"));
		PedOre->ItemTag = SDQ_ShowcaseTags::Item_IronOre;
		PedOre->ItemQuantity = 1;
		PedOre->ApplyVisualConfig();
		PedOre->ForceNetUpdate();
	}

	// 铁砧胚料台 (Stage B 目标 / 乱序跳步点)
	ASDQ_ShowcaseActionPedestal* PedAnvil = GetOrSpawnActor<ASDQ_ShowcaseActionPedestal>(World, FVector(-4850.f, +2700.f, 50.f), FRotator(0.f, -90.f, 0.f), P);
	if (PedAnvil && World->GetNetMode() != NM_Client)
	{
		PedAnvil->Mode = ESDQ_PedestalMode::BroadcastGameplayEvent;
		PedAnvil->Title = FText::FromString(TEXT("铁砧胚料台"));
		PedAnvil->Subtitle = FText::FromString(TEXT("按 [E] 捶打铁砧胚料 (触发 Stage B 乱序跳步或目标完成)"));
		PedAnvil->EventTag = SDQ_ShowcaseTags::Event_HammerAnvil;
		PedAnvil->TargetTag = SDQ_ShowcaseTags::NPC_BlacksmithGrom;
		PedAnvil->EventCount = 1;
		PedAnvil->ApplyVisualConfig();
		PedAnvil->ForceNetUpdate();
	}

	// 哥布林击杀模拟靶 (Stage C 目标 / 乱序跳步点)
	ASDQ_ShowcaseActionPedestal* PedGoblin = GetOrSpawnActor<ASDQ_ShowcaseActionPedestal>(World, FVector(-4500.f, +2200.f, 50.f), FRotator(0.f, -90.f, 0.f), P);
	if (PedGoblin && World->GetNetMode() != NM_Client)
	{
		PedGoblin->Mode = ESDQ_PedestalMode::BroadcastGameplayEvent;
		PedGoblin->Title = FText::FromString(TEXT("偷矿哥布林靶机"));
		PedGoblin->Subtitle = FText::FromString(TEXT("按 [E] 模拟击败 1 只哥布林 (触发 Stage C 乱序跳步或目标计数)"));
		PedGoblin->EventTag = SDQ_ShowcaseTags::Event_DefeatGoblin;
		PedGoblin->TargetTag = SDQ_ShowcaseTags::Target_Goblin;
		PedGoblin->EventCount = 1;
		PedGoblin->ApplyVisualConfig();
		PedGoblin->ForceNetUpdate();
	}
}

void ASDQ_ShowcaseLevelBuilder::BuildZone06_Timers()
{
	UWorld* World = GetWorld();
	if (!World) return;

	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// 说明立牌（编号与方法名 BuildZone06_Timers 严格对齐）
	ASDQ_ShowcaseBoothSign* Sign = GetOrSpawnLocalVisualActor<ASDQ_ShowcaseBoothSign>(World, FVector(-2600.f, +1500.f, 125.f), FRotator(0.f, -45.f, 0.f), P);
	if (Sign)
	{
		Sign->SetSignContent(
			TEXT("展区 06: 阶段限时倒计时、超时分支与乱序跨阶段跳步"),
			TEXT("• TimeLimit 阶段权威倒计时 (StageDeadlineServerTime)\n• 两级超时分流: 配置 TimeoutStageTag (跳转备用逃生阶段) vs 未配置直接宣告 Failed\n• 乱序跨阶段跳步 (A->B->C 阶段跳跃与多路线达成) vs GlobalTransitions 全局跳步"),
			TEXT("1. 接取限时试炼: 12秒倒计时启动，超时流转至逃生阶段，再超时宣告失败\n2. 误触警报测试: 倒计时期间触发误触警报器，任务因 GlobalFailureConditions 立即失败\n3. 接取核心骇入试炼: 3 阶段任务 (A:前往熔炉 -> B:安保密码 -> C:控制终端)\n4. 处于阶段 A 时直接前往控制终端按 E: 触发跨阶段跳步直接跳过阶段 B 进入阶段 C！"),
			TEXT("• 乱序跳步验证: 在阶段 A 期间直接与控制核心终端交互，验证中间阶段 B 被自动跨过且核心进度直接+1")
		);
	}

	// ---- 任务资产: QA_06_TimedTrial ----
	USDQ_QuestAsset* QA_Trial = SDQ_ShowcaseBuilderUtils::GetOrCreateQuestAsset(this, TEXT("QA_06_TimedTrial"));
	QA_Trial->QuestTag = SDQ_ShowcaseTags::Quest_06_TimedTrial;
	QA_Trial->QuestName = FText::FromString(TEXT("紧急拆弹试炼 (限时倒计时)"));
	QA_Trial->InitialStageTag = SDQ_ShowcaseTags::Stage_06_DefuseBomb;
	{
		FSDQ_Condition_HasNarrativeFlag FailCond;
		FailCond.FlagTag = SDQ_ShowcaseTags::Flag_AlarmTriggered;
		FailCond.Scope = ESDQ_QuestScope::Personal;
		QA_Trial->GlobalFailureConditions.Add(FInstancedStruct::Make(FailCond));

		FSDQ_QuestTransition GlobalTrans;
		GlobalTrans.TargetStageTag = SDQ_Tags::Quest::Stage::Success;
		FSDQ_Condition_NarrativeInt ClueCond;
		ClueCond.IntTag = SDQ_ShowcaseTags::Int_SecretClue;
		ClueCond.CompareOp = ESDQ_CompareOp::EqualTo;
		ClueCond.RequiredValue = 100;
		GlobalTrans.Conditions.Add(FInstancedStruct::Make(ClueCond));
		QA_Trial->GlobalTransitions.Add(GlobalTrans);

		FSDQ_QuestStageDef Stage1;
		Stage1.ShortDirective = FText::FromString(TEXT("12秒紧急拆弹"));
		Stage1.TimeLimit = 12.0f;
		Stage1.TimeoutStageTag = SDQ_ShowcaseTags::Stage_06_FallbackEscape;
		UQuestObjective_GameplayEvent* ObjDefuse = NewObject<UQuestObjective_GameplayEvent>(QA_Trial);
		ObjDefuse->ObjectiveDescription = FText::FromString(TEXT("[必做] 拆除炸弹"));
		ObjDefuse->EventTag = SDQ_ShowcaseTags::Event_DefuseBomb;
		ObjDefuse->TargetTag = SDQ_ShowcaseTags::Target_Bomb;
		ObjDefuse->RequiredCount = 1;
		Stage1.Objectives.Add(ObjDefuse);
		FSDQ_QuestTransition TransSuccess;
		TransSuccess.TargetStageTag = SDQ_Tags::Quest::Stage::Success;
		Stage1.Transitions.Add(TransSuccess);
		QA_Trial->Stages.Add(SDQ_ShowcaseTags::Stage_06_DefuseBomb, Stage1);

		FSDQ_QuestStageDef Stage2;
		Stage2.ShortDirective = FText::FromString(TEXT("拆弹超时！备用逃生阶段"));
		Stage2.TimeLimit = 10.0f;
		QA_Trial->Stages.Add(SDQ_ShowcaseTags::Stage_06_FallbackEscape, Stage2);

		FSDQ_QuestStageDef StageSucc;
		StageSucc.ShortDirective = FText::FromString(TEXT("试炼成功完成"));
		StageSucc.QuestStateIfReachingThisStage = ESDQ_QuestState::Succeeded;
		QA_Trial->Stages.Add(SDQ_Tags::Quest::Stage::Success, StageSucc);
	}
	SDQ_ShowcaseBuilderUtils::FinalizeQuestGuids(QA_Trial, TEXT("QA_06_Trial"));
	CreatedAssets.AddUnique(QA_Trial);

	// ---- 任务资产: QA_06_Shortcut ----
	USDQ_QuestAsset* QA_Shortcut = SDQ_ShowcaseBuilderUtils::GetOrCreateQuestAsset(this, TEXT("QA_06_Shortcut"));
	QA_Shortcut->QuestTag = SDQ_ShowcaseTags::Quest_06_Shortcut;
	QA_Shortcut->QuestName = FText::FromString(TEXT("核心骇入试炼 (多阶段乱序跳步)"));
	QA_Shortcut->InitialStageTag = SDQ_ShowcaseTags::Stage_06_ReachOutpost;
	{
		FSDQ_QuestStageDef ShortStageA;
		ShortStageA.ShortDirective = FText::FromString(TEXT("第一阶段：前往熔炉哨站"));
		UQuestObjective_ReachLocation* ObjShortReach = NewObject<UQuestObjective_ReachLocation>(QA_Shortcut);
		ObjShortReach->ObjectiveDescription = FText::FromString(TEXT("[必做] 踏入铁匠铺熔炉区域"));
		ObjShortReach->SetTargetLocationTag(SDQ_ShowcaseTags::Location_PersonalForge);
		ShortStageA.Objectives.Add(ObjShortReach);

		FSDQ_QuestTransition ShortTransAtoB;
		ShortTransAtoB.TargetStageTag = SDQ_ShowcaseTags::Stage_06_CrackPasscode;
		ShortStageA.Transitions.Add(ShortTransAtoB);
		QA_Shortcut->Stages.Add(SDQ_ShowcaseTags::Stage_06_ReachOutpost, ShortStageA);

		FSDQ_QuestStageDef ShortStageB;
		ShortStageB.ShortDirective = FText::FromString(TEXT("第二阶段：破解安保密码锁"));
		ShortStageB.bAllowOutOfOrderSkipToStage = true;
		UQuestObjective_GameplayEvent* ObjShortPasscode = NewObject<UQuestObjective_GameplayEvent>(QA_Shortcut);
		ObjShortPasscode->ObjectiveDescription = FText::FromString(TEXT("[必做] 破解安保密码锁 (1/1)"));
		ObjShortPasscode->EventTag = SDQ_ShowcaseTags::Event_HackPasscode;
		ObjShortPasscode->TargetTag = SDQ_ShowcaseTags::Target_PasscodePanel;
		ObjShortPasscode->RequiredCount = 1;
		ShortStageB.Objectives.Add(ObjShortPasscode);

		FSDQ_QuestTransition ShortTransBtoC;
		ShortTransBtoC.TargetStageTag = SDQ_ShowcaseTags::Stage_06_HackCore;
		ShortStageB.Transitions.Add(ShortTransBtoC);
		QA_Shortcut->Stages.Add(SDQ_ShowcaseTags::Stage_06_CrackPasscode, ShortStageB);

		FSDQ_QuestStageDef ShortStageC;
		ShortStageC.ShortDirective = FText::FromString(TEXT("第三阶段：骇入控制核心终端"));
		ShortStageC.bAllowOutOfOrderSkipToStage = true;
		UQuestObjective_GameplayEvent* ObjShortCore = NewObject<UQuestObjective_GameplayEvent>(QA_Shortcut);
		ObjShortCore->ObjectiveDescription = FText::FromString(TEXT("[必做] 骇入控制核心终端 (1/1)"));
		ObjShortCore->EventTag = SDQ_ShowcaseTags::Event_HackCore;
		ObjShortCore->TargetTag = SDQ_ShowcaseTags::Target_ControlCore;
		ObjShortCore->RequiredCount = 1;
		ShortStageC.Objectives.Add(ObjShortCore);

		FSDQ_QuestTransition ShortTransCtoSucc;
		ShortTransCtoSucc.TargetStageTag = SDQ_Tags::Quest::Stage::Success;
		ShortStageC.Transitions.Add(ShortTransCtoSucc);
		QA_Shortcut->Stages.Add(SDQ_ShowcaseTags::Stage_06_HackCore, ShortStageC);

		FSDQ_QuestStageDef ShortStageSucc;
		ShortStageSucc.ShortDirective = FText::FromString(TEXT("核心骇入试炼完成"));
		ShortStageSucc.QuestStateIfReachingThisStage = ESDQ_QuestState::Succeeded;
		QA_Shortcut->Stages.Add(SDQ_Tags::Quest::Stage::Success, ShortStageSucc);
	}
	SDQ_ShowcaseBuilderUtils::FinalizeQuestGuids(QA_Shortcut, TEXT("QA_06_Shortcut"));
	CreatedAssets.AddUnique(QA_Shortcut);

	// ---- 试炼考官薇拉 ----
	USDQ_DialogueAsset* DA_Vera = SDQ_ShowcaseBuilderUtils::GetOrCreateDialogueAsset(this, TEXT("DA_06_VeraTrial"));
	{
		FSDQ_DialogueNode StartNode;
		StartNode.DialogueText = FText::FromString(TEXT("准备好迎接极限倒计时与多阶段跳步挑战了吗？你可以选择限时试炼或核心骇入！"));

		FSDQ_DialogueOption OptStart;
		OptStart.OptionText = FText::FromString(TEXT("【接取 12 秒限时试炼】拆弹挑战"));
		FSDQ_Action_SetNarrativeFlag ClearAlarm;
		ClearAlarm.FlagTag = SDQ_ShowcaseTags::Flag_AlarmTriggered;
		ClearAlarm.bValue = false;
		ClearAlarm.Scope = ESDQ_QuestScope::Personal;
		OptStart.OnSelectActions.Add(FInstancedStruct::Make(ClearAlarm));

		FSDQ_Action_SetNarrativeInt ResetClue;
		ResetClue.IntTag = SDQ_ShowcaseTags::Int_SecretClue;
		ResetClue.Value = 0;
		ResetClue.Scope = ESDQ_QuestScope::Personal;
		OptStart.OnSelectActions.Add(FInstancedStruct::Make(ResetClue));

		FSDQ_Action_StartQuest ActStart;
		ActStart.QuestAsset = QA_Trial;
		OptStart.OnSelectActions.Add(FInstancedStruct::Make(ActStart));
		OptStart.NextNodeID = NAME_None;
		StartNode.Options.Add(OptStart);

		FSDQ_DialogueOption OptShortcut;
		OptShortcut.OptionText = FText::FromString(TEXT("【接取多阶段跳步任务】核心骇入试炼 (体验 A->B->C 乱序跳步)"));
		FSDQ_Action_StartQuest ActShortcut;
		ActShortcut.QuestAsset = QA_Shortcut;
		OptShortcut.OnSelectActions.Add(FInstancedStruct::Make(ActShortcut));
		OptShortcut.NextNodeID = NAME_None;
		StartNode.Options.Add(OptShortcut);

		FSDQ_DialogueOption OptExit;
		OptExit.bTrackReadState = false;
		OptExit.OptionText = FText::FromString(TEXT("离开"));
		OptExit.NextNodeID = NAME_None;
		StartNode.Options.Add(OptExit);

		DA_Vera->GraphNodes.Add(TEXT("Start"), StartNode);
		DA_Vera->StartNodeID = TEXT("Start");
	}
	SDQ_ShowcaseBuilderUtils::FinalizeDialogueGuids(DA_Vera, TEXT("Zone06_Vera"));
	CreatedAssets.AddUnique(DA_Vera);
	RegisterNPCDialogueBinding(SDQ_ShowcaseTags::NPC_TrialMasterVera, { DA_Vera });

	ASDQ_ShowcaseNPC* VeraNPC = GetOrSpawnActor<ASDQ_ShowcaseNPC>(World, FVector(-2000.f, +3200.f, 96.f), FRotator(0.f, -90.f, 0.f), P);
	if (VeraNPC)
	{
		if (World->GetNetMode() != NM_Client)
		{
			VeraNPC->NPCTag = SDQ_ShowcaseTags::NPC_TrialMasterVera;
			VeraNPC->DisplayName = FText::FromString(TEXT("试炼考官薇拉"));
			VeraNPC->NPCColor = FLinearColor(0.9f, 0.2f, 0.8f);
			VeraNPC->ApplyVisualConfig();
			VeraNPC->ForceNetUpdate();
		}
		if (USDQ_DialogueComponent* DComp = VeraNPC->GetDialogueComponent())
		{
			DComp->AvailableDialogues = { DA_Vera };
		}
	}

	// 拆弹装置（完全独立于展区 05 铁砧事件！）
	ASDQ_ShowcaseActionPedestal* PedDefuse = GetOrSpawnActor<ASDQ_ShowcaseActionPedestal>(World, FVector(-1500.f, +2400.f, 50.f), FRotator(0.f, -90.f, 0.f), P);
	if (PedDefuse && World->GetNetMode() != NM_Client)
	{
		PedDefuse->Mode = ESDQ_PedestalMode::BroadcastGameplayEvent;
		PedDefuse->Title = FText::FromString(TEXT("拆弹装置"));
		PedDefuse->Subtitle = FText::FromString(TEXT("按 [E] 拆除炸弹 (完成限时阶段目标)"));
		PedDefuse->EventTag = SDQ_ShowcaseTags::Event_DefuseBomb;
		PedDefuse->TargetTag = SDQ_ShowcaseTags::Target_Bomb;
		PedDefuse->EventCount = 1;
		PedDefuse->ApplyVisualConfig();
		PedDefuse->ForceNetUpdate();
	}

	// 误触警报器
	ASDQ_ShowcaseActionPedestal* PedAlarm = GetOrSpawnActor<ASDQ_ShowcaseActionPedestal>(World, FVector(-1000.f, +2400.f, 50.f), FRotator(0.f, -90.f, 0.f), P);
	if (PedAlarm && World->GetNetMode() != NM_Client)
	{
		PedAlarm->Mode = ESDQ_PedestalMode::ModifyBlackboardDirect;
		PedAlarm->Title = FText::FromString(TEXT("误触警报器"));
		PedAlarm->Subtitle = FText::FromString(TEXT("按 [E] 触发全局失败条件 (Flag.AlarmTriggered)"));
		PedAlarm->BlackboardKey = SDQ_ShowcaseTags::Flag_AlarmTriggered;
		PedAlarm->bSetFlagValue = true;
		PedAlarm->ApplyVisualConfig();
		PedAlarm->ForceNetUpdate();
	}

	// 密道捷径台
	ASDQ_ShowcaseActionPedestal* PedClue = GetOrSpawnActor<ASDQ_ShowcaseActionPedestal>(World, FVector(-1000.f, +3200.f, 50.f), FRotator(0.f, -90.f, 0.f), P);
	if (PedClue && World->GetNetMode() != NM_Client)
	{
		PedClue->Mode = ESDQ_PedestalMode::ModifyBlackboardDirect;
		PedClue->Title = FText::FromString(TEXT("密道线索捷径台"));
		PedClue->Subtitle = FText::FromString(TEXT("按 [E] 设置 Int.SecretClue=100 (触发全局跳步)"));
		PedClue->BlackboardKey = SDQ_ShowcaseTags::Int_SecretClue;
		PedClue->BlackboardIntValue = 100;
		PedClue->ApplyVisualConfig();
		PedClue->ForceNetUpdate();
	}

	// 安保密码基座 (Stage B)
	ASDQ_ShowcaseActionPedestal* PedPasscode = GetOrSpawnActor<ASDQ_ShowcaseActionPedestal>(World, FVector(-1500.f, +3000.f, 50.f), FRotator(0.f, -90.f, 0.f), P);
	if (PedPasscode && World->GetNetMode() != NM_Client)
	{
		PedPasscode->Mode = ESDQ_PedestalMode::BroadcastGameplayEvent;
		PedPasscode->Title = FText::FromString(TEXT("安保密码基座"));
		PedPasscode->Subtitle = FText::FromString(TEXT("按 [E] 破解安保密码 (触发 Stage B 乱序跳步或目标完成)"));
		PedPasscode->EventTag = SDQ_ShowcaseTags::Event_HackPasscode;
		PedPasscode->TargetTag = SDQ_ShowcaseTags::Target_PasscodePanel;
		PedPasscode->EventCount = 1;
		PedPasscode->ApplyVisualConfig();
		PedPasscode->ForceNetUpdate();
	}

	// 控制核心终端 (Stage C)
	ASDQ_ShowcaseActionPedestal* PedCore = GetOrSpawnActor<ASDQ_ShowcaseActionPedestal>(World, FVector(-2000.f, +2400.f, 50.f), FRotator(0.f, -90.f, 0.f), P);
	if (PedCore && World->GetNetMode() != NM_Client)
	{
		PedCore->Mode = ESDQ_PedestalMode::BroadcastGameplayEvent;
		PedCore->Title = FText::FromString(TEXT("控制核心终端"));
		PedCore->Subtitle = FText::FromString(TEXT("按 [E] 骇入核心终端 (触发 Stage C 跨阶段跳步直接跳入终段)"));
		PedCore->EventTag = SDQ_ShowcaseTags::Event_HackCore;
		PedCore->TargetTag = SDQ_ShowcaseTags::Target_ControlCore;
		PedCore->EventCount = 1;
		PedCore->ApplyVisualConfig();
		PedCore->ForceNetUpdate();
	}
}

void ASDQ_ShowcaseLevelBuilder::BuildZone07_WorldQuests()
{
	UWorld* World = GetWorld();
	if (!World) return;

	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// 说明立牌（编号与方法名 BuildZone07_WorldQuests 严格对齐，彻底消除缺失展区 07）
	ASDQ_ShowcaseBoothSign* Sign = GetOrSpawnLocalVisualActor<ASDQ_ShowcaseBoothSign>(World, FVector(+400.f, +1500.f, 125.f), FRotator(0.f, -45.f, 0.f), P);
	if (Sign)
	{
		Sign->SetSignContent(
			TEXT("展区 07: 世界共享任务（WorldQuest）与多人协作"),
			TEXT("• USDQ_WorldQuestComponent 全服共享任务同步 (FastArray 同步)\n• 区域体积 bDestroyOnOverlap 区分: 世界任务触发 ConsumeVolume() 自动销毁自身\n• USDQ_DialogueComponent::bExclusiveSingleInteractor 多人独占锁与假人抢占排队"),
			TEXT("1. 与指挥官接取世界任务，踏入橙色世界体积: 体积触发后彻底从世界销毁消失！\n2. 观察阶段进入动作: 验证世界任务向玩家正常发放防线荣誉铁剑\n3. 在抢占台按 E 生成假人锁定独占官 8 秒: 此时玩家走去交互被严格拒绝"),
			TEXT("• 观察独占官头顶看板: 多端客户端实时同步显示【独占锁: 占用中(DummyPawn)】，8秒后自动释放")
		);
	}

	USDQ_ItemDefinition* ItemDef_WorldSword = SDQ_ShowcaseBuilderUtils::GetOrCreateItemDef(this, TEXT("ItemDef_07_WorldSword"), SDQ_ShowcaseTags::Item_WorldHonorSword, FText::FromString(TEXT("防线荣誉铁剑")));
	CreatedAssets.AddUnique(ItemDef_WorldSword);

	// 世界任务资产（独立 QuestTag / StageTag / LocationTag）
	USDQ_QuestAsset* QA_World = SDQ_ShowcaseBuilderUtils::GetOrCreateQuestAsset(this, TEXT("QA_07_WorldBoss"));
	QA_World->QuestTag = SDQ_ShowcaseTags::Quest_07_WorldBeacon;
	QA_World->QuestName = FText::FromString(TEXT("世界全局任务：防线信标"));
	QA_World->InitialStageTag = SDQ_ShowcaseTags::Stage_07_ActivateBeacon;
	{
		FSDQ_QuestStageDef WorldStage1;
		WorldStage1.ShortDirective = FText::FromString(TEXT("激活世界一次性信标"));
		UQuestObjective_ReachLocation* ObjBeacon = NewObject<UQuestObjective_ReachLocation>(QA_World);
		ObjBeacon->ObjectiveDescription = FText::FromString(TEXT("[必做] 踏入橙色一次性世界信标区域"));
		ObjBeacon->SetTargetLocationTag(SDQ_ShowcaseTags::Location_WorldBeacon);
		WorldStage1.Objectives.Add(ObjBeacon);

		FSDQ_QuestTransition TransStage2;
		TransStage2.TargetStageTag = SDQ_Tags::Quest::Stage::Success;
		WorldStage1.Transitions.Add(TransStage2);
		QA_World->Stages.Add(SDQ_ShowcaseTags::Stage_07_ActivateBeacon, WorldStage1);

		FSDQ_QuestStageDef WorldStageSucc;
		WorldStageSucc.ShortDirective = FText::FromString(TEXT("防线成功确立"));
		WorldStageSucc.QuestStateIfReachingThisStage = ESDQ_QuestState::Succeeded;
		FSDQ_Action_SetNarrativeFlag ActSaveWorld;
		ActSaveWorld.FlagTag = SDQ_ShowcaseTags::Flag_WorldSaved;
		ActSaveWorld.Scope = ESDQ_QuestScope::World;
		WorldStageSucc.OnEnterActions.Add(FInstancedStruct::Make<FSDQ_Action_SetNarrativeFlag>(ActSaveWorld));

		FSDQ_Action_GiveItem ActGiveWorldReward;
		ActGiveWorldReward.Target = ESDQ_InventoryTarget::Player;
		ActGiveWorldReward.ItemDef = ItemDef_WorldSword;
		ActGiveWorldReward.Count = 1;
		ActGiveWorldReward.FailurePolicy = ESDQ_ActionFailurePolicy::AbortBatch;
		WorldStageSucc.OnEnterActions.Add(FInstancedStruct::Make<FSDQ_Action_GiveItem>(ActGiveWorldReward));

		QA_World->Stages.Add(SDQ_Tags::Quest::Stage::Success, WorldStageSucc);
	}
	SDQ_ShowcaseBuilderUtils::FinalizeQuestGuids(QA_World, TEXT("QA_07_World"));
	CreatedAssets.AddUnique(QA_World);

	// ---- 世界任务发布官 ----
	USDQ_DialogueAsset* DA_Cmd = SDQ_ShowcaseBuilderUtils::GetOrCreateDialogueAsset(this, TEXT("DA_07_Commander"));
	{
		FSDQ_DialogueNode StartNode;
		StartNode.DialogueText = FText::FromString(TEXT("这是全服所有玩家共享的世界任务。一次性信标被激活后将直接在全场景中消耗销毁！"));
		FSDQ_DialogueOption OptStart;
		OptStart.OptionText = FText::FromString(TEXT("【接取世界任务】激活防线信标"));
		FSDQ_Action_StartQuest ActStart;
		ActStart.bIsGlobalQuest = true;
		ActStart.QuestAsset = QA_World;
		OptStart.OnSelectActions.Add(FInstancedStruct::Make(ActStart));
		OptStart.NextNodeID = NAME_None;
		StartNode.Options.Add(OptStart);

		FSDQ_DialogueOption OptExit;
		OptExit.bTrackReadState = false;
		OptExit.OptionText = FText::FromString(TEXT("离开"));
		OptExit.NextNodeID = NAME_None;
		StartNode.Options.Add(OptExit);

		DA_Cmd->GraphNodes.Add(TEXT("Start"), StartNode);
		DA_Cmd->StartNodeID = TEXT("Start");
	}
	SDQ_ShowcaseBuilderUtils::FinalizeDialogueGuids(DA_Cmd, TEXT("Zone07_Commander"));
	CreatedAssets.AddUnique(DA_Cmd);
	RegisterNPCDialogueBinding(SDQ_ShowcaseTags::NPC_WorldCommander, { DA_Cmd });

	ASDQ_ShowcaseNPC* CommanderNPC = GetOrSpawnActor<ASDQ_ShowcaseNPC>(World, FVector(+900.f, +3200.f, 96.f), FRotator(0.f, -90.f, 0.f), P);
	if (CommanderNPC)
	{
		if (World->GetNetMode() != NM_Client)
		{
			CommanderNPC->NPCTag = SDQ_ShowcaseTags::NPC_WorldCommander;
			CommanderNPC->DisplayName = FText::FromString(TEXT("世界任务指挥官"));
			CommanderNPC->NPCColor = FLinearColor(1.0f, 0.6f, 0.1f);
			CommanderNPC->ApplyVisualConfig();
			CommanderNPC->ForceNetUpdate();
		}
		if (USDQ_DialogueComponent* DComp = CommanderNPC->GetDialogueComponent())
		{
			DComp->AvailableDialogues = { DA_Cmd };
		}
	}

	// ---- 独占锁测试官 ----
	USDQ_DialogueAsset* DA_Ex = SDQ_ShowcaseBuilderUtils::GetOrCreateDialogueAsset(this, TEXT("DA_07_ExclusiveDummy"));
	{
		FSDQ_DialogueNode StartNode;
		StartNode.DialogueText = FText::FromString(TEXT("我是独占对话测试官。在我和别人交谈时，全服任何其他人都无法插嘴！"));
		FSDQ_DialogueOption OptExit;
		OptExit.bTrackReadState = false;
		OptExit.OptionText = FText::FromString(TEXT("明白。"));
		OptExit.NextNodeID = NAME_None;
		StartNode.Options.Add(OptExit);
		DA_Ex->GraphNodes.Add(TEXT("Start"), StartNode);
		DA_Ex->StartNodeID = TEXT("Start");
	}
	SDQ_ShowcaseBuilderUtils::FinalizeDialogueGuids(DA_Ex, TEXT("Zone07_Exclusive"));
	CreatedAssets.AddUnique(DA_Ex);
	RegisterNPCDialogueBinding(SDQ_ShowcaseTags::NPC_ExclusiveVIP, { DA_Ex });

	ASDQ_ShowcaseNPC* ExclusiveNPC = GetOrSpawnActor<ASDQ_ShowcaseNPC>(World, FVector(+1600.f, +3200.f, 96.f), FRotator(0.f, -90.f, 0.f), P);
	if (ExclusiveNPC)
	{
		if (World->GetNetMode() != NM_Client)
		{
			ExclusiveNPC->NPCTag = SDQ_ShowcaseTags::NPC_ExclusiveVIP;
			ExclusiveNPC->DisplayName = FText::FromString(TEXT("独占锁测试官"));
			ExclusiveNPC->NPCColor = FLinearColor(0.8f, 0.1f, 0.5f);
			if (USDQ_DialogueComponent* DComp = ExclusiveNPC->GetDialogueComponent()) DComp->bExclusiveSingleInteractor = true;
			ExclusiveNPC->ApplyVisualConfig();
			ExclusiveNPC->ForceNetUpdate();
		}
		if (USDQ_DialogueComponent* DComp = ExclusiveNPC->GetDialogueComponent())
		{
			DComp->AvailableDialogues = { DA_Ex };
		}
	}

	// 模拟假人抢占台
	ASDQ_ShowcaseActionPedestal* PedDummy = GetOrSpawnActor<ASDQ_ShowcaseActionPedestal>(World, FVector(+1600.f, +2300.f, 50.f), FRotator(0.f, -90.f, 0.f), P);
	if (PedDummy && World->GetNetMode() != NM_Client)
	{
		PedDummy->Mode = ESDQ_PedestalMode::DummyExclusiveLock;
		PedDummy->Title = FText::FromString(TEXT("第二玩家假人抢占台"));
		PedDummy->Subtitle = FText::FromString(TEXT("按 [E] 派假人占用独占官 8 秒 (测试防抢占)"));
		PedDummy->TargetNPC = ExclusiveNPC;
		PedDummy->ApplyVisualConfig();
		PedDummy->ForceNetUpdate();
	}

	// 一次性世界信标体积 (橙色，bDestroyOnOverlap = true，独立 Location_WorldBeacon 标签)
	ASDQ_ShowcaseLocationZone* ZoneWorld = GetOrSpawnActor<ASDQ_ShowcaseLocationZone>(World, FVector(+2300.f, +2800.f, 150.f), FRotator::ZeroRotator, P);
	if (ZoneWorld && World->GetNetMode() != NM_Client)
	{
		ZoneWorld->ConfigureZone(SDQ_ShowcaseTags::Location_WorldBeacon, FText::FromString(TEXT("一次性世界信标")), true, true);
	}
}

void ASDQ_ShowcaseLevelBuilder::BuildZone08_SaveLoad()
{
	UWorld* World = GetWorld();
	if (!World) return;

	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// 说明立牌
	ASDQ_ShowcaseBoothSign* Sign = GetOrSpawnLocalVisualActor<ASDQ_ShowcaseBoothSign>(World, FVector(+3400.f, +1500.f, 125.f), FRotator(0.f, -45.f, 0.f), P);
	if (Sign)
	{
		Sign->SetSignContent(
			TEXT("展区 08: 存档持久化、流式卸载与模糊测试 (Fuzzing)"),
			TEXT("• SaveNarrativeState / LoadNarrativeState 状态快照与安全恢复顺序\n• 限时任务 SavedRemainingTimeSeconds 倒计时精确冻结与恢复\n• IsSaveDataCompatible 存档版本门禁 (拦截旧版 SaveVersion=3)\n• World Partition 跨区块卸载记忆恢复 (Record/RestoreDialogueState)\n• 非法 GUID / 越界索引 / 超额扣款 / 负数量边界真实断言测试"),
			TEXT("1. 在展区05/06接取限时任务后跑到此处按 F5 快速存档\n2. 等待超时失败后按 F9 读档: 验证任务回到激活态且剩余时间精确续跑\n3. 注入台测试: 注入 SaveVersion=3 损坏存档，验证被门禁安全拦截\n4. 模糊测试台测试: 按 E 触发 50 次非法 GUID/越界索引与负数量边界断言，验证零扣款零污染"),
			TEXT("• 与流式测试NPC对话留下已读记录，点击卸载台销毁该NPC，2秒后重新加载——多端同步验证名字/材质/已读记忆自动恢复！")
		);
	}

	// 存档终端
	ASDQ_ShowcaseActionPedestal* PedSave = GetOrSpawnActor<ASDQ_ShowcaseActionPedestal>(World, FVector(+3700.f, +2500.f, 50.f), FRotator(0.f, -90.f, 0.f), P);
	if (PedSave && World->GetNetMode() != NM_Client)
	{
		PedSave->Mode = ESDQ_PedestalMode::SaveLoadOperation;
		PedSave->SaveOpSubtype = 0;
		PedSave->Title = FText::FromString(TEXT("全量存档终端 [Save]"));
		PedSave->Subtitle = FText::FromString(TEXT("按 [E] 快速执行 SaveNarrativeState"));
		PedSave->ApplyVisualConfig();
		PedSave->ForceNetUpdate();
	}

	// 读档终端
	ASDQ_ShowcaseActionPedestal* PedLoad = GetOrSpawnActor<ASDQ_ShowcaseActionPedestal>(World, FVector(+4200.f, +2500.f, 50.f), FRotator(0.f, -90.f, 0.f), P);
	if (PedLoad && World->GetNetMode() != NM_Client)
	{
		PedLoad->Mode = ESDQ_PedestalMode::SaveLoadOperation;
		PedLoad->SaveOpSubtype = 1;
		PedLoad->Title = FText::FromString(TEXT("全量读档终端 [Load]"));
		PedLoad->Subtitle = FText::FromString(TEXT("按 [E] 快速执行 LoadNarrativeState"));
		PedLoad->ApplyVisualConfig();
		PedLoad->ForceNetUpdate();
	}

	// 损坏版本注入台
	ASDQ_ShowcaseActionPedestal* PedBadVer = GetOrSpawnActor<ASDQ_ShowcaseActionPedestal>(World, FVector(+4700.f, +2500.f, 50.f), FRotator(0.f, -90.f, 0.f), P);
	if (PedBadVer && World->GetNetMode() != NM_Client)
	{
		PedBadVer->Mode = ESDQ_PedestalMode::SaveLoadOperation;
		PedBadVer->SaveOpSubtype = 2;
		PedBadVer->Title = FText::FromString(TEXT("版本门禁拦截台"));
		PedBadVer->Subtitle = FText::FromString(TEXT("按 [E] 注入 SaveVersion=3 验证门禁拦截"));
		PedBadVer->ApplyVisualConfig();
		PedBadVer->ForceNetUpdate();
	}

	// 中途加入恢复台
	ASDQ_ShowcaseActionPedestal* PedLateJoin = GetOrSpawnActor<ASDQ_ShowcaseActionPedestal>(World, FVector(+5200.f, +2500.f, 50.f), FRotator(0.f, -90.f, 0.f), P);
	if (PedLateJoin && World->GetNetMode() != NM_Client)
	{
		PedLateJoin->Mode = ESDQ_PedestalMode::SaveLoadOperation;
		PedLateJoin->SaveOpSubtype = 3;
		PedLateJoin->Title = FText::FromString(TEXT("中途加入恢复台"));
		PedLateJoin->Subtitle = FText::FromString(TEXT("按 [E] 模拟玩家断线重连 (RestorePlayerState)"));
		PedLateJoin->ApplyVisualConfig();
		PedLateJoin->ForceNetUpdate();
	}

	// 高频并发冲击与模糊注入测试台
	ASDQ_ShowcaseActionPedestal* PedFuzz = GetOrSpawnActor<ASDQ_ShowcaseActionPedestal>(World, FVector(+5600.f, +2500.f, 50.f), FRotator(0.f, -90.f, 0.f), P);
	if (PedFuzz && World->GetNetMode() != NM_Client)
	{
		PedFuzz->Mode = ESDQ_PedestalMode::FuzzingBoundaryTest;
		PedFuzz->Title = FText::FromString(TEXT("高频并发与模糊注入测试台"));
		PedFuzz->Subtitle = FText::FromString(TEXT("按 [E] 触发 50 次非法 GUID/越界索引与负数量边界断言"));
		PedFuzz->ApplyVisualConfig();
		PedFuzz->ForceNetUpdate();
	}

	// ---- 流式卸载测试 NPC ----
	USDQ_DialogueAsset* DA_Stream = SDQ_ShowcaseBuilderUtils::GetOrCreateDialogueAsset(this, TEXT("DA_08_StreamMerchant"));
	DA_Stream->bPlayOnce = true;
	{
		FSDQ_DialogueNode StartNode;
		StartNode.bMarkAssetAsPlayed = true;
		StartNode.DialogueText = FText::FromString(TEXT("【跨流式记忆测试】这段话记录在 Subsystem 缓存中。即使我被 Destroy 卸载再重新 Spawn，我依然记得你！"));
		FSDQ_DialogueOption OptExit;
		OptExit.bTrackReadState = false;
		OptExit.OptionText = FText::FromString(TEXT("已记录。"));
		OptExit.NextNodeID = NAME_None;
		StartNode.Options.Add(OptExit);
		DA_Stream->GraphNodes.Add(TEXT("Start"), StartNode);
		DA_Stream->StartNodeID = TEXT("Start");
	}
	SDQ_ShowcaseBuilderUtils::FinalizeDialogueGuids(DA_Stream, TEXT("Zone08_Stream"));
	CreatedAssets.AddUnique(DA_Stream);
	RegisterNPCDialogueBinding(SDQ_ShowcaseTags::NPC_StreamTester, { DA_Stream });

	ASDQ_ShowcaseNPC* StreamNPC = GetOrSpawnActor<ASDQ_ShowcaseNPC>(World, FVector(+4200.f, +3300.f, 96.f), FRotator(0.f, -90.f, 0.f), P);
	if (StreamNPC)
	{
		if (World->GetNetMode() != NM_Client)
		{
			StreamNPC->NPCTag = SDQ_ShowcaseTags::NPC_StreamTester;
			StreamNPC->DisplayName = FText::FromString(TEXT("流式重载测试官"));
			StreamNPC->NPCColor = FLinearColor(0.6f, 0.2f, 0.9f);
			StreamNPC->ApplyVisualConfig();
			StreamNPC->ForceNetUpdate();
		}
		if (USDQ_DialogueComponent* DComp = StreamNPC->GetDialogueComponent())
		{
			DComp->AvailableDialogues = { DA_Stream };
		}
		if (PedFuzz && World->GetNetMode() != NM_Client)
		{
			PedFuzz->TargetNPC = StreamNPC;
		}
	}

	// 流式循环模拟台
	ASDQ_ShowcaseActionPedestal* PedStream = GetOrSpawnActor<ASDQ_ShowcaseActionPedestal>(World, FVector(+4900.f, +3300.f, 50.f), FRotator(0.f, -90.f, 0.f), P);
	if (PedStream && World->GetNetMode() != NM_Client)
	{
		PedStream->Mode = ESDQ_PedestalMode::StreamNPCToggle;
		PedStream->Title = FText::FromString(TEXT("World Partition 卸载模拟器"));
		PedStream->Subtitle = FText::FromString(TEXT("按 [E] 销毁旁边 NPC 并在 2 秒后重新加载"));
		PedStream->TargetNPC = StreamNPC;
		PedStream->ApplyVisualConfig();
		PedStream->ForceNetUpdate();
	}
}
