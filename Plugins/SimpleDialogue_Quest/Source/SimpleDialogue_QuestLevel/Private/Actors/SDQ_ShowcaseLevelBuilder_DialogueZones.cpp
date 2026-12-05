// Copyright @Xilan

#include "Actors/SDQ_ShowcaseLevelBuilder.h"
#include "Actors/SDQ_ShowcaseActionPedestal.h"
#include "Actors/SDQ_ShowcaseBoothSign.h"
#include "Actors/SDQ_ShowcaseBuilderHelpers.h"
#include "Actors/SDQ_ShowcaseNPC.h"
#include "Components/SDQ_DialogueComponent.h"
#include "Types/SDQ_DialogueAction.h"
#include "Types/SDQ_DialogueCondition.h"
#include "Types/SDQ_ShowcaseTags.h"

void ASDQ_ShowcaseLevelBuilder::BuildZone01_Scheduling()
{
	UWorld* World = GetWorld();
	if (!World) return;

	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// 说明立牌
	ASDQ_ShowcaseBoothSign* Sign = GetOrSpawnLocalVisualActor<ASDQ_ShowcaseBoothSign>(World, FVector(-5600.f, -1600.f, 125.f), FRotator(0.f, 45.f, 0.f), P);
	if (Sign)
	{
		Sign->SetSignContent(
			TEXT("展区 01: 基础阻塞对话、分支与条件过滤"),
			TEXT("• AvailableDialogues 优先级抢占 (Priority 100 vs 50 vs -10)\n• Visible vs Disabled Reason 动态置灰条件与已读三态\n• bPlayOnce 单人记忆与已读过滤\n• 条件入口与 bAutoSkip 链式动作单次权威执行"),
			TEXT("1. 与艾米丽对话: 首次触发 Priority=100 PlayOnce 对话\n2. 再次对话: 降级到 Priority=-10 随机池\n3. 在好感度基座按 E 加满 50 好感: 抢占触发 Priority=50 专属对话并解锁 AutoSkip 大师链"),
			TEXT("• 与 Bug 验证官反复对话: 验证 bPlayOnce 未勾选节点 bMarkAssetAsPlayed 时的无限重复触发\n• 与 AutoSkip 大师对话: 验证跨跳跃节点好感度增加 +10 且不发生双倍执行")
		);
	}

	USDQ_NPCDefinition* NPCDef_Emily = SDQ_ShowcaseBuilderUtils::GetOrCreateNPCDef(this, TEXT("NPCDef_01_Emily"), SDQ_ShowcaseTags::NPC_Emily, FText::FromString(TEXT("调度测试官艾米丽")));
	USDQ_NPCDefinition* NPCDef_AutoSkip = SDQ_ShowcaseBuilderUtils::GetOrCreateNPCDef(this, TEXT("NPCDef_01_AutoSkip"), SDQ_ShowcaseTags::NPC_AutoSkipMaster, FText::FromString(TEXT("AutoSkip大师")));
	CreatedAssets.AddUnique(NPCDef_Emily);
	CreatedAssets.AddUnique(NPCDef_AutoSkip);

	// ---- NPC 1A: 调度测试官艾米丽 资产 ----
	USDQ_DialogueAsset* DA_High = SDQ_ShowcaseBuilderUtils::GetOrCreateDialogueAsset(this, TEXT("DA_01_EmilyHigh"));
	DA_High->Priority = 100;
	DA_High->bPlayOnce = true;
	DA_High->MemoryScope = ESDQ_DialogueMemoryScope::PerPlayer;
	{
		FSDQ_DialogueNode Node_High;
		Node_High.bMarkAssetAsPlayed = true;
		Node_High.DialogueText = FText::FromString(TEXT("【优先级 100 | PlayOnce】初次见面，{PlayerName}！这段话我只说一次。"));
		FSDQ_DialogueOption Opt_High;
		Opt_High.OptionText = FText::FromString(TEXT("很高兴认识你。"));
		Opt_High.NextNodeID = NAME_None;
		Node_High.Options.Add(Opt_High);
		DA_High->GraphNodes.Add(TEXT("Start"), Node_High);
		DA_High->StartNodeID = TEXT("Start");
	}
	SDQ_ShowcaseBuilderUtils::FinalizeDialogueGuids(DA_High, TEXT("Zone01_EmilyHigh"));

	USDQ_DialogueAsset* DA_Affection = SDQ_ShowcaseBuilderUtils::GetOrCreateDialogueAsset(this, TEXT("DA_01_EmilyAffection"));
	DA_Affection->Priority = 50;
	{
		FSDQ_Condition_Relationship CondRel;
		CondRel.NPCDef = NPCDef_Emily;
		CondRel.CompareOp = ESDQ_CompareOp::GreaterThanOrEqualTo;
		CondRel.RequiredValue = 50;
		DA_Affection->AvailabilityConditions.Add(FInstancedStruct::Make(CondRel));

		FSDQ_DialogueNode Node_Affection;
		Node_Affection.DialogueText = FText::FromString(TEXT("【优先级 50 | 条件触发】你的好感度已达 50，这是挚友专属对话！"));
		FSDQ_DialogueOption Opt_Affection;
		Opt_Affection.OptionText = FText::FromString(TEXT("我们是最好的伙伴！"));
		Opt_Affection.NextNodeID = NAME_None;
		Node_Affection.Options.Add(Opt_Affection);
		DA_Affection->GraphNodes.Add(TEXT("Start"), Node_Affection);
		DA_Affection->StartNodeID = TEXT("Start");
	}
	SDQ_ShowcaseBuilderUtils::FinalizeDialogueGuids(DA_Affection, TEXT("Zone01_EmilyAffection"));

	USDQ_DialogueAsset* DA_TieA = SDQ_ShowcaseBuilderUtils::GetOrCreateDialogueAsset(this, TEXT("DA_01_EmilyTieA"));
	DA_TieA->Priority = -10;
	{
		FSDQ_DialogueNode Node_TieA;
		Node_TieA.DialogueText = FText::FromString(TEXT("【优先级 -10】同优先级随机池分支 A。"));
		FSDQ_DialogueOption Opt_TieA;
		Opt_TieA.OptionText = FText::FromString(TEXT("好的。"));
		Opt_TieA.NextNodeID = NAME_None;
		Node_TieA.Options.Add(Opt_TieA);
		DA_TieA->GraphNodes.Add(TEXT("Start"), Node_TieA);
		DA_TieA->StartNodeID = TEXT("Start");
	}
	SDQ_ShowcaseBuilderUtils::FinalizeDialogueGuids(DA_TieA, TEXT("Zone01_EmilyTieA"));

	USDQ_DialogueAsset* DA_TieB = SDQ_ShowcaseBuilderUtils::GetOrCreateDialogueAsset(this, TEXT("DA_01_EmilyTieB"));
	DA_TieB->Priority = -10;
	{
		FSDQ_DialogueNode Node_TieB;
		Node_TieB.DialogueText = FText::FromString(TEXT("【优先级 -10】同优先级随机池分支 B。"));
		FSDQ_DialogueOption Opt_TieB;
		Opt_TieB.OptionText = FText::FromString(TEXT("好的。"));
		Opt_TieB.NextNodeID = NAME_None;
		Node_TieB.Options.Add(Opt_TieB);
		DA_TieB->GraphNodes.Add(TEXT("Start"), Node_TieB);
		DA_TieB->StartNodeID = TEXT("Start");
	}
	SDQ_ShowcaseBuilderUtils::FinalizeDialogueGuids(DA_TieB, TEXT("Zone01_EmilyTieB"));

	CreatedAssets.AddUnique(DA_High);
	CreatedAssets.AddUnique(DA_Affection);
	CreatedAssets.AddUnique(DA_TieA);
	CreatedAssets.AddUnique(DA_TieB);
	RegisterNPCDialogueBinding(SDQ_ShowcaseTags::NPC_Emily, { DA_High, DA_Affection, DA_TieA, DA_TieB });

	ASDQ_ShowcaseNPC* EmilyNPC = GetOrSpawnActor<ASDQ_ShowcaseNPC>(World, FVector(-5100.f, -3100.f, 96.f), FRotator(0.f, 90.f, 0.f), P);
	if (EmilyNPC)
	{
		if (World->GetNetMode() != NM_Client)
		{
			EmilyNPC->NPCTag = SDQ_ShowcaseTags::NPC_Emily;
			EmilyNPC->DisplayName = FText::FromString(TEXT("调度测试官艾米丽"));
			EmilyNPC->NPCColor = FLinearColor(1.f, 0.4f, 0.7f);
			EmilyNPC->ApplyVisualConfig();
			EmilyNPC->ForceNetUpdate();
		}
		if (USDQ_DialogueComponent* DComp = EmilyNPC->GetDialogueComponent())
		{
			DComp->AvailableDialogues = { DA_High, DA_Affection, DA_TieA, DA_TieB };
		}
	}

	// ---- NPC 1B: PlayOnce 缺陷验证官 (Bug #4) ----
	USDQ_DialogueAsset* DA_Bug = SDQ_ShowcaseBuilderUtils::GetOrCreateDialogueAsset(this, TEXT("DA_01_BugPlayOnce"));
	DA_Bug->bPlayOnce = true;
	{
		FSDQ_DialogueNode BugNode;
		BugNode.bMarkAssetAsPlayed = false; // 故意未勾选，验证 Bug #4
		BugNode.DialogueText = FText::FromString(TEXT("【Bug #4 验证】我勾选了资产级 bPlayOnce，但节点未勾选 bMarkAssetAsPlayed。你可以无限次和我对话！"));
		FSDQ_DialogueOption Opt_Bug;
		Opt_Bug.OptionText = FText::FromString(TEXT("再听一遍"));
		Opt_Bug.NextNodeID = NAME_None;
		BugNode.Options.Add(Opt_Bug);
		DA_Bug->GraphNodes.Add(TEXT("Start"), BugNode);
		DA_Bug->StartNodeID = TEXT("Start");
	}
	SDQ_ShowcaseBuilderUtils::FinalizeDialogueGuids(DA_Bug, TEXT("Zone01_BugPlayOnce"));
	CreatedAssets.AddUnique(DA_Bug);
	RegisterNPCDialogueBinding(SDQ_ShowcaseTags::NPC_BugCatcher, { DA_Bug });

	ASDQ_ShowcaseNPC* BugCatcherNPC = GetOrSpawnActor<ASDQ_ShowcaseNPC>(World, FVector(-4500.f, -3100.f, 96.f), FRotator(0.f, 90.f, 0.f), P);
	if (BugCatcherNPC)
	{
		if (World->GetNetMode() != NM_Client)
		{
			BugCatcherNPC->NPCTag = SDQ_ShowcaseTags::NPC_BugCatcher;
			BugCatcherNPC->DisplayName = FText::FromString(TEXT("PlayOnce缺陷验证官"));
			BugCatcherNPC->NPCColor = FLinearColor(0.8f, 0.2f, 0.2f);
			BugCatcherNPC->ApplyVisualConfig();
			BugCatcherNPC->ForceNetUpdate();
		}
		if (USDQ_DialogueComponent* DComp = BugCatcherNPC->GetDialogueComponent())
		{
			DComp->AvailableDialogues = { DA_Bug };
		}
	}

	// ---- NPC 1C: 多入口与 AutoSkip 大师 ----
	USDQ_DialogueAsset* DA_Skip = SDQ_ShowcaseBuilderUtils::GetOrCreateDialogueAsset(this, TEXT("DA_01_AutoSkip"));
	DA_Skip->Priority = 10;
	{
		FSDQ_Condition_Relationship SkipAvailCond;
		SkipAvailCond.NPCDef = NPCDef_Emily;
		SkipAvailCond.CompareOp = ESDQ_CompareOp::GreaterThanOrEqualTo;
		SkipAvailCond.RequiredValue = 50;
		DA_Skip->AvailabilityConditions.Add(FInstancedStruct::Make(SkipAvailCond));

		FSDQ_DialogueEntryPoint EntryPoint;
		EntryPoint.StartNodeID = TEXT("Node_AutoSkip_1");
		EntryPoint.Conditions.Add(FInstancedStruct::Make(SkipAvailCond));
		DA_Skip->ConditionalStartNodes.Add(EntryPoint);
		DA_Skip->StartNodeID = TEXT("Node_Default");

		FSDQ_DialogueNode Node_Default;
		Node_Default.DialogueText = FText::FromString(TEXT("艾米丽好感度未达 50，处于默认入口。请先去艾米丽好感度台增加好感！"));
		FSDQ_DialogueOption Opt_Def;
		Opt_Def.OptionText = FText::FromString(TEXT("好的。"));
		Opt_Def.NextNodeID = NAME_None;
		Node_Default.Options.Add(Opt_Def);
		DA_Skip->GraphNodes.Add(TEXT("Node_Default"), Node_Default);

		FSDQ_DialogueNode Node_Skip1;
		Node_Skip1.bAutoSkip = true;
		Node_Skip1.NextNodeID = TEXT("Node_AutoSkip_2");
		FSDQ_Action_AddRelationship ActRel1;
		ActRel1.NPCDef = NPCDef_AutoSkip;
		ActRel1.Amount = 5;
		Node_Skip1.OnEnterActions.Add(FInstancedStruct::Make(ActRel1));
		DA_Skip->GraphNodes.Add(TEXT("Node_AutoSkip_1"), Node_Skip1);

		FSDQ_DialogueNode Node_Skip2;
		Node_Skip2.bAutoSkip = true;
		Node_Skip2.NextNodeID = TEXT("Node_Final");
		FSDQ_Action_PrintLog ActLog;
		ActLog.MessageToPrint = TEXT("AutoSkip 链第 2 跳执行成功！");
		ActLog.Duration = 3.f;
		ActLog.TextColor = FColor::Green;
		Node_Skip2.OnEnterActions.Add(FInstancedStruct::Make(ActLog));
		FSDQ_Action_AddRelationship ActRel2;
		ActRel2.NPCDef = NPCDef_AutoSkip;
		ActRel2.Amount = 5;
		Node_Skip2.OnEnterActions.Add(FInstancedStruct::Make(ActRel2));
		DA_Skip->GraphNodes.Add(TEXT("Node_AutoSkip_2"), Node_Skip2);

		FSDQ_DialogueNode Node_Final;
		Node_Final.bAutoSkip = false;
		Node_Final.DialogueText = FText::FromString(TEXT("你刚才瞬间穿过了 2 个 AutoSkip 节点，AutoSkip大师好感度自动增加了 10 点！"));
		FSDQ_DialogueOption Opt_Fin;
		Opt_Fin.OptionText = FText::FromString(TEXT("太棒了！"));
		Opt_Fin.NextNodeID = NAME_None;
		Node_Final.Options.Add(Opt_Fin);
		DA_Skip->GraphNodes.Add(TEXT("Node_Final"), Node_Final);
	}
	SDQ_ShowcaseBuilderUtils::FinalizeDialogueGuids(DA_Skip, TEXT("Zone01_AutoSkip"));

	USDQ_DialogueAsset* DA_RandomEntry = SDQ_ShowcaseBuilderUtils::GetOrCreateDialogueAsset(this, TEXT("DA_01_RandomEntry"));
	DA_RandomEntry->Priority = 0;
	DA_RandomEntry->bRandomizeStartNode = true;
	DA_RandomEntry->RandomStartNodeIDs.Add(TEXT("Node_Rand_A"));
	DA_RandomEntry->RandomStartNodeIDs.Add(TEXT("Node_Rand_B"));
	DA_RandomEntry->RandomStartNodeIDs.Add(TEXT("Node_Rand_C"));
	{
		FSDQ_DialogueNode NodeRandA;
		NodeRandA.DialogueText = FText::FromString(TEXT("【随机入口 A】你好，今天天气不错！我是随机入口测试日常对话。"));
		FSDQ_DialogueOption OptRandA;
		OptRandA.OptionText = FText::FromString(TEXT("好的。"));
		OptRandA.NextNodeID = NAME_None;
		NodeRandA.Options.Add(OptRandA);
		DA_RandomEntry->GraphNodes.Add(TEXT("Node_Rand_A"), NodeRandA);

		FSDQ_DialogueNode NodeRandB;
		NodeRandB.DialogueText = FText::FromString(TEXT("【随机入口 B】欢迎来到展区 01！你正在体验 bRandomizeStartNode 随机抽取。"));
		FSDQ_DialogueOption OptRandB;
		OptRandB.OptionText = FText::FromString(TEXT("明白。"));
		OptRandB.NextNodeID = NAME_None;
		NodeRandB.Options.Add(OptRandB);
		DA_RandomEntry->GraphNodes.Add(TEXT("Node_Rand_B"), NodeRandB);

		FSDQ_DialogueNode NodeRandC;
		NodeRandC.DialogueText = FText::FromString(TEXT("【随机入口 C】需要任何帮助随时找我！每次交互将随机进入不同入口。"));
		FSDQ_DialogueOption OptRandC;
		OptRandC.OptionText = FText::FromString(TEXT("谢谢。"));
		OptRandC.NextNodeID = NAME_None;
		NodeRandC.Options.Add(OptRandC);
		DA_RandomEntry->GraphNodes.Add(TEXT("Node_Rand_C"), NodeRandC);
	}
	SDQ_ShowcaseBuilderUtils::FinalizeDialogueGuids(DA_RandomEntry, TEXT("Zone01_RandomEntry"));

	CreatedAssets.AddUnique(DA_Skip);
	CreatedAssets.AddUnique(DA_RandomEntry);
	RegisterNPCDialogueBinding(SDQ_ShowcaseTags::NPC_AutoSkipMaster, { DA_Skip, DA_RandomEntry });

	ASDQ_ShowcaseNPC* EntryMasterNPC = GetOrSpawnActor<ASDQ_ShowcaseNPC>(World, FVector(-3900.f, -3100.f, 96.f), FRotator(0.f, 90.f, 0.f), P);
	if (EntryMasterNPC)
	{
		if (World->GetNetMode() != NM_Client)
		{
			EntryMasterNPC->NPCTag = SDQ_ShowcaseTags::NPC_AutoSkipMaster;
			EntryMasterNPC->DisplayName = FText::FromString(TEXT("AutoSkip大师"));
			EntryMasterNPC->NPCColor = FLinearColor(0.3f, 0.7f, 1.0f);
			EntryMasterNPC->ApplyVisualConfig();
			EntryMasterNPC->ForceNetUpdate();
		}
		if (USDQ_DialogueComponent* DComp = EntryMasterNPC->GetDialogueComponent())
		{
			DComp->AvailableDialogues = { DA_Skip, DA_RandomEntry };
		}
	}

	// 基座: 加好感度 +25
	ASDQ_ShowcaseActionPedestal* PedAff = GetOrSpawnActor<ASDQ_ShowcaseActionPedestal>(World, FVector(-5100.f, -2300.f, 50.f), FRotator(0.f, 90.f, 0.f), P);
	if (PedAff && World->GetNetMode() != NM_Client)
	{
		PedAff->Mode = ESDQ_PedestalMode::ModifyRelationship;
		PedAff->RelationshipDelta = 25;
		PedAff->Title = FText::FromString(TEXT("艾米丽好感度调节台"));
		PedAff->Subtitle = FText::FromString(TEXT("按 [E] 增加对艾米丽的好感度 +25"));
		PedAff->TargetNPC = EmilyNPC;
		PedAff->ApplyVisualConfig();
		PedAff->ForceNetUpdate();
	}
}

void ASDQ_ShowcaseLevelBuilder::BuildZone02_RichText()
{
	UWorld* World = GetWorld();
	if (!World) return;

	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// 说明立牌（编号与方法名 BuildZone02_RichText 严格对齐）
	ASDQ_ShowcaseBoothSign* Sign = GetOrSpawnLocalVisualActor<ASDQ_ShowcaseBoothSign>(World, FVector(-2600.f, -1600.f, 125.f), FRotator(0.f, 45.f, 0.f), P);
	if (Sign)
	{
		Sign->SetSignContent(
			TEXT("展区 02: 富文本打字机、黑板插值与三态选项"),
			TEXT("• 富文本标签 (<Highlight>, <Warn>, <Success>, <Trade>) 逐字输出与自动闭合\n• 运行时动态黑板插值: {PlayerName}, {SpeakerName}, {Gold}, {PlayerGold}\n• 选项三态控制: 显示条件 / 启用条件置灰 / 已读记忆追踪"),
			TEXT("1. 与罗兰对话: 观察打字机蹦字效果，点击左键跳过打字\n2. 点击选项0打听消息: 观察选项已读样式记忆\n3. 观察选项1(需600金币): 当前金币不足置灰锁定，去调节台加金币后解锁"),
			TEXT("• 在情报解锁台按 E 切换 Flag: 解锁选项2【暗号：暗影之门】\n• 阻塞对话中按 J 键打开/关闭日志: 验证鼠标光标与焦点恢复保护")
		);
	}

	USDQ_DialogueAsset* DA_Bard = SDQ_ShowcaseBuilderUtils::GetOrCreateDialogueAsset(this, TEXT("DA_02_BardRoland"));
	{
		FSDQ_DialogueNode StartNode;
		StartNode.DialogueText = FText::FromString(TEXT("你好，<b>{PlayerName}</>！我是 <b>{SpeakerName}</>。你兜里现在有 <b>{Gold}</> 枚金币。试试看在打字机还没播完时点击左键跳过！"));

		FSDQ_DialogueOption Opt0;
		Opt0.OptionText = FText::FromString(TEXT("【向 {SpeakerName} 打听消息】测试已读状态记忆"));
		Opt0.bTrackReadState = true;
		Opt0.NextNodeID = TEXT("Start");
		StartNode.Options.Add(Opt0);

		FSDQ_DialogueOption Opt1;
		Opt1.OptionText = FText::FromString(TEXT("【花费 600 金币贿赂 {SpeakerName}】"));
		FSDQ_Condition_HasMoney CondMoney;
		CondMoney.RequiredAmount = 600;
		Opt1.EnableConditions.Add(FInstancedStruct::Make(CondMoney));
		Opt1.LockedReasonText = FText::FromString(TEXT("需要至少 600 金币才能选择此项！（当前：{Gold}）"));
		Opt1.NextNodeID = TEXT("Start");
		StartNode.Options.Add(Opt1);

		FSDQ_DialogueOption Opt2;
		Opt2.OptionText = FText::FromString(TEXT("【暗号：暗影之门】只有激活情报台才可见的隐藏选项"));
		FSDQ_Condition_HasNarrativeFlag CondFlag;
		CondFlag.FlagTag = SDQ_ShowcaseTags::Flag_KnowsSecret;
		CondFlag.Scope = ESDQ_QuestScope::Personal;
		Opt2.ShowConditions.Add(FInstancedStruct::Make(CondFlag));
		Opt2.NextNodeID = TEXT("Start");
		StartNode.Options.Add(Opt2);

		FSDQ_DialogueOption Opt3;
		Opt3.OptionText = FText::FromString(TEXT("再见，{SpeakerName}。"));
		Opt3.NextNodeID = NAME_None;
		StartNode.Options.Add(Opt3);

		DA_Bard->GraphNodes.Add(TEXT("Start"), StartNode);
		DA_Bard->StartNodeID = TEXT("Start");
	}
	SDQ_ShowcaseBuilderUtils::FinalizeDialogueGuids(DA_Bard, TEXT("Zone02_Bard"));
	CreatedAssets.AddUnique(DA_Bard);
	RegisterNPCDialogueBinding(SDQ_ShowcaseTags::NPC_BardRoland, { DA_Bard });

	ASDQ_ShowcaseNPC* BardNPC = GetOrSpawnActor<ASDQ_ShowcaseNPC>(World, FVector(-1900.f, -3100.f, 96.f), FRotator(0.f, 90.f, 0.f), P);
	if (BardNPC)
	{
		if (World->GetNetMode() != NM_Client)
		{
			BardNPC->NPCTag = SDQ_ShowcaseTags::NPC_BardRoland;
			BardNPC->DisplayName = FText::FromString(TEXT("吟游诗人罗兰"));
			BardNPC->NPCColor = FLinearColor(0.8f, 0.5f, 0.2f);
			BardNPC->ApplyVisualConfig();
			BardNPC->ForceNetUpdate();
		}
		if (USDQ_DialogueComponent* DComp = BardNPC->GetDialogueComponent())
		{
			DComp->AvailableDialogues = { DA_Bard };
		}
	}

	// 基座 2A: 情报解锁台
	ASDQ_ShowcaseActionPedestal* PedSecret = GetOrSpawnActor<ASDQ_ShowcaseActionPedestal>(World, FVector(-1100.f, -2500.f, 50.f), FRotator(0.f, 90.f, 0.f), P);
	if (PedSecret && World->GetNetMode() != NM_Client)
	{
		PedSecret->Mode = ESDQ_PedestalMode::ModifyBlackboardDirect;
		PedSecret->Title = FText::FromString(TEXT("情报解锁台"));
		PedSecret->Subtitle = FText::FromString(TEXT("按 [E] 切换个人标记 KnowsSecret"));
		PedSecret->BlackboardKey = SDQ_ShowcaseTags::Flag_KnowsSecret;
		PedSecret->bSetFlagValue = true;
		PedSecret->ApplyVisualConfig();
		PedSecret->ForceNetUpdate();
	}

	// 基座 2B: 金币调节台
	ASDQ_ShowcaseActionPedestal* PedGold = GetOrSpawnActor<ASDQ_ShowcaseActionPedestal>(World, FVector(-1100.f, -3100.f, 50.f), FRotator(0.f, 90.f, 0.f), P);
	if (PedGold && World->GetNetMode() != NM_Client)
	{
		PedGold->Mode = ESDQ_PedestalMode::GiveOrRemovePlayerItem;
		PedGold->Title = FText::FromString(TEXT("金币调节台"));
		PedGold->Subtitle = FText::FromString(TEXT("按 [E] 为玩家发放 +200 金币"));
		PedGold->MoneyDelta = 200;
		PedGold->ApplyVisualConfig();
		PedGold->ForceNetUpdate();
	}
}

void ASDQ_ShowcaseLevelBuilder::BuildZone03_Economy()
{
	UWorld* World = GetWorld();
	if (!World) return;

	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// 说明立牌
	ASDQ_ShowcaseBoothSign* Sign = GetOrSpawnLocalVisualActor<ASDQ_ShowcaseBoothSign>(World, FVector(+400.f, -1600.f, 125.f), FRotator(0.f, 45.f, 0.f), P);
	if (Sign)
	{
		Sign->SetSignContent(
			TEXT("展区 03: 原子贸易事务与背包满回滚"),
			TEXT("• 双向库存转移: 成套检查 NPC 库存与玩家货币，原子发放与扣除\n• AbortBatch 失败整体回滚 (防吞钱防吞货) vs SkipAndContinue 容错对比\n• 商店 UI 打开动作与满背包锁定模拟基座"),
			TEXT("1. 正常与军需官对话购买铁剑: 扣除100金币，获得1把铁剑，NPC库存-1\n2. 连续买光3把铁剑: 选项因满足条件不再成立自动隐藏\n3. 测试选项1(SkipAndContinue): 扣除不存在道具失败后，跳过继续发放抚恤金"),
			TEXT("• 在满背包基座开启【满背包锁定】后尝试购买: 触发 Bug #3 修复验证——\n  预检失败立即整体拦截，严禁发生先扣钱/扣NPC库存后中断的吞钱吞货漏洞！")
		);
	}

	USDQ_ItemDefinition* ItemDef_Sword = SDQ_ShowcaseBuilderUtils::GetOrCreateItemDef(this, TEXT("ItemDef_03_Sword"), SDQ_ShowcaseTags::Item_IronSword, FText::FromString(TEXT("铁剑")));
	USDQ_ItemDefinition* ItemDef_FakeVoid = SDQ_ShowcaseBuilderUtils::GetOrCreateItemDef(this, TEXT("ItemDef_03_FakeVoid"), SDQ_ShowcaseTags::Item_FakeVoid, FText::FromString(TEXT("虚空道具")));
	CreatedAssets.AddUnique(ItemDef_Sword);
	CreatedAssets.AddUnique(ItemDef_FakeVoid);

	USDQ_DialogueAsset* DA_Shop = SDQ_ShowcaseBuilderUtils::GetOrCreateDialogueAsset(this, TEXT("DA_03_ShopMarco"));
	{
		FSDQ_DialogueNode StartNode;
		StartNode.DialogueText = FText::FromString(TEXT("欢迎来到军需处！我的货架上只有少量铁剑（卖完即止）。你想做什么交易？"));

		FSDQ_DialogueOption OptBuy;
		OptBuy.OptionText = FText::FromString(TEXT("【花费 100 金币购买铁剑】（检查 NPC 是否有货 & 玩家是否有钱）"));
		FSDQ_Condition_HasItem CondNPCStock;
		CondNPCStock.Target = ESDQ_InventoryTarget::NPC;
		CondNPCStock.ItemDef = ItemDef_Sword;
		CondNPCStock.RequiredCount = 1;
		OptBuy.ShowConditions.Add(FInstancedStruct::Make(CondNPCStock));

		FSDQ_Condition_HasMoney CondPlayerMoney;
		CondPlayerMoney.Target = ESDQ_InventoryTarget::Player;
		CondPlayerMoney.RequiredAmount = 100;
		OptBuy.EnableConditions.Add(FInstancedStruct::Make(CondPlayerMoney));
		OptBuy.LockedReasonText = FText::FromString(TEXT("金币不足 100！"));

		FSDQ_Action_MoneyModifier ActDeductMoney;
		ActDeductMoney.Amount = -100;
		ActDeductMoney.FailurePolicy = ESDQ_ActionFailurePolicy::AbortBatch;
		OptBuy.OnSelectActions.Add(FInstancedStruct::Make(ActDeductMoney));

		FSDQ_Action_RemoveItem ActRemoveNPCItem;
		ActRemoveNPCItem.Target = ESDQ_InventoryTarget::NPC;
		ActRemoveNPCItem.ItemDef = ItemDef_Sword;
		ActRemoveNPCItem.Count = 1;
		ActRemoveNPCItem.FailurePolicy = ESDQ_ActionFailurePolicy::AbortBatch;
		OptBuy.OnSelectActions.Add(FInstancedStruct::Make(ActRemoveNPCItem));

		FSDQ_Action_GiveItem ActGivePlayerItem;
		ActGivePlayerItem.Target = ESDQ_InventoryTarget::Player;
		ActGivePlayerItem.ItemDef = ItemDef_Sword;
		ActGivePlayerItem.Count = 1;
		ActGivePlayerItem.FailurePolicy = ESDQ_ActionFailurePolicy::AbortBatch;
		OptBuy.OnSelectActions.Add(FInstancedStruct::Make(ActGivePlayerItem));

		OptBuy.NextNodeID = TEXT("Start");
		StartNode.Options.Add(OptBuy);

		FSDQ_DialogueOption OptSkip;
		OptSkip.OptionText = FText::FromString(TEXT("【测试 SkipAndContinue】尝试扣除不存在的道具，但继续发放 50 抚恤金"));
		FSDQ_Action_RemoveItem ActRemoveFake;
		ActRemoveFake.Target = ESDQ_InventoryTarget::Player;
		ActRemoveFake.ItemDef = ItemDef_FakeVoid;
		ActRemoveFake.Count = 99;
		ActRemoveFake.FailurePolicy = ESDQ_ActionFailurePolicy::SkipAndContinue;
		OptSkip.OnSelectActions.Add(FInstancedStruct::Make(ActRemoveFake));

		FSDQ_Action_MoneyModifier ActGrantComp;
		ActGrantComp.Amount = 50;
		ActGrantComp.FailurePolicy = ESDQ_ActionFailurePolicy::AbortBatch;
		OptSkip.OnSelectActions.Add(FInstancedStruct::Make(ActGrantComp));
		OptSkip.NextNodeID = TEXT("Start");
		StartNode.Options.Add(OptSkip);

		FSDQ_DialogueOption OptOpenShop;
		OptOpenShop.OptionText = FText::FromString(TEXT("【打开武器商店】(bCloseDialogueBeforeOpening = true)"));
		FSDQ_Action_OpenShop ActShop;
		ActShop.bCloseDialogueBeforeOpening = true;
		ActShop.ShopComponentName = TEXT("WeaponShop");
		OptOpenShop.OnSelectActions.Add(FInstancedStruct::Make(ActShop));
		OptOpenShop.NextNodeID = TEXT("Start");
		StartNode.Options.Add(OptOpenShop);

		FSDQ_DialogueOption OptOpenShopKeep;
		OptOpenShopKeep.OptionText = FText::FromString(TEXT("【叠加打开饰品店】(bCloseDialogueBeforeOpening = false)"));
		FSDQ_Action_OpenShop ActShopKeep;
		ActShopKeep.bCloseDialogueBeforeOpening = false;
		ActShopKeep.ShopComponentName = TEXT("AccessoryShop");
		OptOpenShopKeep.OnSelectActions.Add(FInstancedStruct::Make(ActShopKeep));
		OptOpenShopKeep.NextNodeID = TEXT("Start");
		StartNode.Options.Add(OptOpenShopKeep);

		FSDQ_DialogueOption OptExit;
		OptExit.bTrackReadState = false;
		OptExit.OptionText = FText::FromString(TEXT("离开"));
		OptExit.NextNodeID = NAME_None;
		StartNode.Options.Add(OptExit);

		DA_Shop->GraphNodes.Add(TEXT("Start"), StartNode);
		DA_Shop->StartNodeID = TEXT("Start");
	}
	SDQ_ShowcaseBuilderUtils::FinalizeDialogueGuids(DA_Shop, TEXT("Zone03_Shop"));
	CreatedAssets.AddUnique(DA_Shop);
	RegisterNPCDialogueBinding(SDQ_ShowcaseTags::NPC_MerchantMarco, { DA_Shop });

	ASDQ_ShowcaseNPC* MerchantNPC = GetOrSpawnActor<ASDQ_ShowcaseNPC>(World, FVector(+1100.f, -3100.f, 96.f), FRotator(0.f, 90.f, 0.f), P);
	if (MerchantNPC)
	{
		if (World->GetNetMode() != NM_Client)
		{
			MerchantNPC->NPCTag = SDQ_ShowcaseTags::NPC_MerchantMarco;
			MerchantNPC->DisplayName = FText::FromString(TEXT("军需官马尔科"));
			MerchantNPC->NPCColor = FLinearColor(0.2f, 0.8f, 0.9f);
			MerchantNPC->GetNPCInventory().Empty();
			MerchantNPC->SDQ_AddItem_Implementation(SDQ_ShowcaseTags::Item_IronSword, 3);
			MerchantNPC->ApplyVisualConfig();
			MerchantNPC->ForceNetUpdate();
		}
		if (USDQ_DialogueComponent* DComp = MerchantNPC->GetDialogueComponent())
		{
			DComp->AvailableDialogues = { DA_Shop };
		}
	}

	// 满背包模拟台
	ASDQ_ShowcaseActionPedestal* PedFullBag = GetOrSpawnActor<ASDQ_ShowcaseActionPedestal>(World, FVector(+1900.f, -2500.f, 50.f), FRotator(0.f, 90.f, 0.f), P);
	if (PedFullBag && World->GetNetMode() != NM_Client)
	{
		PedFullBag->Mode = ESDQ_PedestalMode::ToggleInventoryFullLock;
		PedFullBag->Title = FText::FromString(TEXT("满背包模拟开关"));
		PedFullBag->Subtitle = FText::FromString(TEXT("按 [E] 切换 bSimulateInventoryFull (使 SDQ_CanAddItem 返回 false)"));
		PedFullBag->ApplyVisualConfig();
		PedFullBag->ForceNetUpdate();
	}

	// NPC 补货台
	ASDQ_ShowcaseActionPedestal* PedRestock = GetOrSpawnActor<ASDQ_ShowcaseActionPedestal>(World, FVector(+1900.f, -3100.f, 50.f), FRotator(0.f, 90.f, 0.f), P);
	if (PedRestock && World->GetNetMode() != NM_Client)
	{
		PedRestock->Mode = ESDQ_PedestalMode::GiveOrRemovePlayerItem;
		PedRestock->Title = FText::FromString(TEXT("NPC 铁剑补货台"));
		PedRestock->Subtitle = FText::FromString(TEXT("按 [E] 为军需官补充 +1 把铁剑"));
		PedRestock->TargetNPC = MerchantNPC;
		PedRestock->ItemTag = SDQ_ShowcaseTags::Item_IronSword;
		PedRestock->ItemQuantity = 1;
		PedRestock->ApplyVisualConfig();
		PedRestock->ForceNetUpdate();
	}
}

void ASDQ_ShowcaseLevelBuilder::BuildZone04_NonBlocking()
{
	UWorld* World = GetWorld();
	if (!World) return;

	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// 说明立牌（编号与方法名 BuildZone04_NonBlocking 严格对齐）
	ASDQ_ShowcaseBoothSign* Sign = GetOrSpawnLocalVisualActor<ASDQ_ShowcaseBoothSign>(World, FVector(+3400.f, -1600.f, 125.f), FRotator(0.f, 45.f, 0.f), P);
	if (Sign)
	{
		Sign->SetSignContent(
			TEXT("展区 04: 非阻塞随行对话与距离迟滞区间"),
			TEXT("• ESDQ_DialoguePresentationMode::NonBlocking 随行非阻塞模式\n• 屏幕底部轻量字幕，角色移动奔跑视角完全自由\n• 距离中断(800cm)与距离恢复(650cm)迟滞区间(Hysteresis)\n• 智能驻留时长与超长文本标签闭合截断，按 1/2/3 快捷选项"),
			TEXT("1. 与巡林客开启对话，角色自由跑动\n2. 走出绿色环(700cm): 对话不中断 (未超800cm)\n3. 跨出红色环(820cm): 对话暂停字幕隐藏，Telemetry显示 bPaused=TRUE\n4. 走回绿环内(600cm): 触发接续台词并恢复后续对话与选项"),
			TEXT("• 在跨出 800cm 暂停期间狂按数字键 1/2/3: 验证暂停状态下按键注入被严格拦截\n• 选项截取测试: 验证当配置4个选项时只取前3个供 1/2/3 快捷键选择")
		);
	}

	USDQ_DialogueAsset* DA_Ranger = SDQ_ShowcaseBuilderUtils::GetOrCreateDialogueAsset(this, TEXT("DA_04_RangerSubtitles"));
	DA_Ranger->PresentationMode = ESDQ_DialoguePresentationMode::NonBlocking;
	DA_Ranger->NonBlockingBreakDistance = 800.f;
	DA_Ranger->NonBlockingResumeDistance = 650.f;
	DA_Ranger->NonBlockingAutoAdvanceDelay = 2.0f;
	DA_Ranger->NonBlockingMaxOptions = 3;
	DA_Ranger->NonBlockingResumeText = FText::FromString(TEXT("哦，{PlayerName}，你回来了！我们刚才说到哪儿来着……"));
	{
		FSDQ_DialogueNode Node1;
		Node1.DialogueText = FText::FromString(TEXT("【第1句-短句】跟紧我，别掉队。"));
		Node1.NextNodeID = TEXT("Node2");
		DA_Ranger->GraphNodes.Add(TEXT("Node1"), Node1);

		FSDQ_DialogueNode Node2;
		Node2.DialogueText = FText::FromString(TEXT("【第2句-长句】在这片森林里，任何粗心大意都可能导致致命的后果。<Highlight>一定要注意脚下的陷阱与四周潜伏的野兽！</>保持警惕，随时准备战斗。"));
		Node2.NextNodeID = TEXT("Node3");
		DA_Ranger->GraphNodes.Add(TEXT("Node2"), Node2);

		FSDQ_DialogueNode Node3;
		Node3.DialogueText = FText::FromString(TEXT("前面有岔路口，你打算往哪边走？（按键盘 1 / 2 / 3 快捷选择）"));

		auto AddOpt = [&](const FString& Txt)
		{
			FSDQ_DialogueOption O;
			O.OptionText = FText::FromString(Txt);
			O.NextNodeID = NAME_None;
			Node3.Options.Add(O);
		};
		AddOpt(TEXT("【1】走左侧林间小径"));
		AddOpt(TEXT("【2】走右侧河岸大路"));
		AddOpt(TEXT("【3】原地休整扎营"));
		AddOpt(TEXT("【4】（超额第4项，测试截断过滤）"));

		DA_Ranger->GraphNodes.Add(TEXT("Node3"), Node3);
		DA_Ranger->StartNodeID = TEXT("Node1");
	}
	SDQ_ShowcaseBuilderUtils::FinalizeDialogueGuids(DA_Ranger, TEXT("Zone04_Ranger"));
	CreatedAssets.AddUnique(DA_Ranger);
	RegisterNPCDialogueBinding(SDQ_ShowcaseTags::NPC_RangerKael, { DA_Ranger });

	ASDQ_ShowcaseNPC* RangerNPC = GetOrSpawnActor<ASDQ_ShowcaseNPC>(World, FVector(+4500.f, -2500.f, 96.f), FRotator(0.f, 90.f, 0.f), P);
	if (RangerNPC)
	{
		if (World->GetNetMode() != NM_Client)
		{
			RangerNPC->NPCTag = SDQ_ShowcaseTags::NPC_RangerKael;
			RangerNPC->DisplayName = FText::FromString(TEXT("巡林客凯恩"));
			RangerNPC->NPCColor = FLinearColor(0.1f, 0.8f, 0.3f);
			RangerNPC->SetShowDistanceRings(true);
			RangerNPC->ApplyVisualConfig();
			RangerNPC->ForceNetUpdate();
		}
		if (USDQ_DialogueComponent* DComp = RangerNPC->GetDialogueComponent())
		{
			DComp->AvailableDialogues = { DA_Ranger };
		}
	}
}
