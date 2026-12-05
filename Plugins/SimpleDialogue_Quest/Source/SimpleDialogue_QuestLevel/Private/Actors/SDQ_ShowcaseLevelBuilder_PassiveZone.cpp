// Copyright @Xilan

#include "Actors/SDQ_ShowcaseLevelBuilder.h"
#include "Actors/SDQ_ShowcaseActionPedestal.h"
#include "Actors/SDQ_ShowcaseBoothSign.h"
#include "Actors/SDQ_ShowcaseBuilderHelpers.h"
#include "Actors/SDQ_ShowcaseNPC.h"
#include "Components/SDQ_DialogueComponent.h"
#include "Components/SDQ_PassiveDialogueComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Types/SDQ_ShowcaseTags.h"
#include "Utils/SDQ_ShowcaseFontUtils.h"

void ASDQ_ShowcaseLevelBuilder::BuildZone09_PassiveDialogue()
{
	UWorld* World = GetWorld();
	if (!World) return;

	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// 1. 展区立牌 Sign_09 (严格固定 Z=125.f，坐标 (+3400, 0, 125)，朝西 Yaw=180.f)
	ASDQ_ShowcaseBoothSign* Sign = GetOrSpawnLocalVisualActor<ASDQ_ShowcaseBoothSign>(World, FVector(+3400.f, 0.f, 125.f), FRotator(0.f, 180.f, 0.f), P);
	if (Sign)
	{
		Sign->SetSignContent(
			TEXT("展区 09: NPC 被动与强制对话 (Passive Dialogue)"),
			TEXT("• 动静双池严格隔离: PassiveDialogues 独立维护，绝不混入按 [E] 主动交互池 AvailableDialogues\n• 显式权威 API 驱动: 零内置碰撞球，支持指定目标强拉、最近玩家范围点名、当帧急停与客户端软聚焦\n• 忙碌排队防抢占: BusyPolicy=WaitUntilFree 遇活跃会话自动入队，关闭当前对话瞬间无缝接续弹出\n• 当帧冷却写入与距离保护: 防 1-RTT 竞态连发死循环；NonBlocking 严格校验恢复距离防首帧暂停陷阱"),
			TEXT("1. 先找北侧【督察官·霍克】按 [E] 闲聊，再按【立即强拉】基座 -> 体验急停强制盘问与动静双池隔离\n2. 按中路【延时3秒强拉】基座，立刻跑去跟霍克按 [E] 保持对话 -> 关闭霍克对话框瞬间传令官自动接续！\n3. 站在南侧绿线内按【范围点名】基座 -> 触发哨兵 800cm 最近玩家 NonBlocking 随行口令喊话\n4. 按入口【重置冷却】基座 -> 一键清空展区 09 排队、3秒冷却与加急密函 PlayOnce 已读记忆"),
			TEXT("• 站在南侧西端红色刻度线(距哨兵 720cm > 650cm 恢复距离)按【范围点名】基座: 验证 RejectedOutOfRange 超距拦截\n• 盘问结束后 3 秒内立刻连按【立即强拉】基座: 验证 RejectedOnCooldown 冷却保护与多端看板实时状态切换")
		);
	}

	// ---- 2. NPC 9A: 督察官·霍克 ----
	USDQ_DialogueAsset* DA_InspectorCasual = SDQ_ShowcaseBuilderUtils::GetOrCreateDialogueAsset(this, TEXT("DA_09_InspectorCasual"));
	DA_InspectorCasual->PresentationMode = ESDQ_DialoguePresentationMode::Blocking;
	DA_InspectorCasual->DialogueType = ESDQ_DialogueType::Daily;
	DA_InspectorCasual->Priority = 0;
	DA_InspectorCasual->bPlayOnce = false;
	{
		FSDQ_DialogueNode CasualStart;
		CasualStart.DialogueText = FText::FromString(TEXT("【主动交互池 | AvailableDialogues】执勤巡视中，无事请勿喧哗。（无论你是否刚经历过强制盘问，按 [E] 主动对话始终只会进入本条常规寒暄，绝不会被被动池污染！）"));

		FSDQ_DialogueOption OptKeepTalking;
		OptKeepTalking.bTrackReadState = false;
		OptKeepTalking.OptionText = FText::FromString(TEXT("【保持交谈占用】我正在等待传令官的延时急件入队..."));
		OptKeepTalking.NextNodeID = TEXT("Start");
		CasualStart.Options.Add(OptKeepTalking);

		FSDQ_DialogueOption OptLeaveCasual;
		OptLeaveCasual.bTrackReadState = false;
		OptLeaveCasual.OptionText = FText::FromString(TEXT("【结束交谈】如有排队中的被动急件，关闭后将立即接续弹出！"));
		OptLeaveCasual.NextNodeID = NAME_None;
		CasualStart.Options.Add(OptLeaveCasual);

		DA_InspectorCasual->GraphNodes.Add(TEXT("Start"), CasualStart);
		DA_InspectorCasual->StartNodeID = TEXT("Start");
	}
	SDQ_ShowcaseBuilderUtils::FinalizeDialogueGuids(DA_InspectorCasual, TEXT("Zone09_InspectorCasual"));
	CreatedAssets.AddUnique(DA_InspectorCasual);

	USDQ_DialogueAsset* DA_InspectorForced = SDQ_ShowcaseBuilderUtils::GetOrCreateDialogueAsset(this, TEXT("DA_09_InspectorForcedBlocking"));
	DA_InspectorForced->PresentationMode = ESDQ_DialoguePresentationMode::Blocking;
	DA_InspectorForced->DialogueType = ESDQ_DialogueType::Quest;
	DA_InspectorForced->Priority = 50;
	DA_InspectorForced->bPlayOnce = false;
	{
		FSDQ_DialogueNode ForcedStart;
		ForcedStart.DialogueText = FText::FromString(TEXT("【被动强制盘问 | Blocking】站住，<b>{PlayerName}</>！我是督察官霍克。你的移动已被服务端当帧急停（StopMovementImmediately），请立刻出示东翼通行许可！"));

		FSDQ_DialogueOption OptShowPass;
		OptShowPass.OptionText = FText::FromString(TEXT("【配合出示许可】我是前来验收被动对话系统的测试员"));
		OptShowPass.NextNodeID = TEXT("VerifyPass");
		ForcedStart.Options.Add(OptShowPass);

		FSDQ_DialogueOption OptAskWhy;
		OptAskWhy.OptionText = FText::FromString(TEXT("【询问机制原理】为什么不靠碰撞体积也能强制拉入对话？"));
		OptAskWhy.NextNodeID = TEXT("ExplainRule");
		ForcedStart.Options.Add(OptAskWhy);

		FSDQ_DialogueOption OptQuickSign;
		OptQuickSign.bTrackReadState = false;
		OptQuickSign.OptionText = FText::FromString(TEXT("【例行签字放行】明白了，立即结束盘问"));
		OptQuickSign.NextNodeID = NAME_None;
		ForcedStart.Options.Add(OptQuickSign);

		FSDQ_DialogueNode NodeVerify;
		NodeVerify.DialogueText = FText::FromString(TEXT("核验通过！本盘问资产仅存在于 <Highlight>PassiveDialogues</> 独立池中，按 [E] 主动交互绝不会误触；且触发当帧已写入 3 秒冷却，严防关闭瞬间死循环重入。"));
		FSDQ_DialogueOption OptVerifyDone;
		OptVerifyDone.bTrackReadState = false;
		OptVerifyDone.OptionText = FText::FromString(TEXT("收到，核验完毕。"));
		OptVerifyDone.NextNodeID = NAME_None;
		NodeVerify.Options.Add(OptVerifyDone);

		FSDQ_DialogueNode NodeExplain;
		NodeExplain.DialogueText = FText::FromString(TEXT("因为服务端显式调用了 <Warn>TryTriggerPassiveDialogue</>！由业务层自由决定触发时机（AI 视线、剧情脚本、任务阶段或机关），底层统一保障联机权威会话与冷却安全。"));
		FSDQ_DialogueOption OptToVerify;
		OptToVerify.OptionText = FText::FromString(TEXT("原来如此，继续出示通行许可"));
		OptToVerify.NextNodeID = TEXT("VerifyPass");
		NodeExplain.Options.Add(OptToVerify);
		FSDQ_DialogueOption OptExplainExit;
		OptExplainExit.bTrackReadState = false;
		OptExplainExit.OptionText = FText::FromString(TEXT("清楚了，结束盘问。"));
		OptExplainExit.NextNodeID = NAME_None;
		NodeExplain.Options.Add(OptExplainExit);

		DA_InspectorForced->GraphNodes.Add(TEXT("Start"), ForcedStart);
		DA_InspectorForced->GraphNodes.Add(TEXT("VerifyPass"), NodeVerify);
		DA_InspectorForced->GraphNodes.Add(TEXT("ExplainRule"), NodeExplain);
		DA_InspectorForced->StartNodeID = TEXT("Start");
	}
	SDQ_ShowcaseBuilderUtils::FinalizeDialogueGuids(DA_InspectorForced, TEXT("Zone09_InspectorForcedBlocking"));
	CreatedAssets.AddUnique(DA_InspectorForced);
	RegisterNPCDialogueBinding(SDQ_ShowcaseTags::NPC_Inspector, { DA_InspectorCasual }, { DA_InspectorForced });

	ASDQ_ShowcaseNPC* InspectorNPC = GetOrSpawnActor<ASDQ_ShowcaseNPC>(World, FVector(+4750.f, -550.f, 96.f), FRotator(0.f, 180.f, 0.f), P);
	if (InspectorNPC)
	{
		if (World->GetNetMode() != NM_Client)
		{
			InspectorNPC->NPCTag = SDQ_ShowcaseTags::NPC_Inspector;
			InspectorNPC->DisplayName = FText::FromString(TEXT("督察官·霍克"));
			InspectorNPC->NPCColor = FLinearColor(0.95f, 0.25f, 0.2f);
		}
		if (USDQ_DialogueComponent* DComp = InspectorNPC->GetDialogueComponent())
		{
			DComp->AvailableDialogues = { DA_InspectorCasual };
		}
		if (USDQ_PassiveDialogueComponent* PComp = InspectorNPC->GetPassiveDialogueComponent())
		{
			PComp->bEnablePassiveDialogue = true;
			PComp->bFallbackToAvailableDialogues = false;
			PComp->BusyPolicy = ESDQ_PassiveBusyPolicy::Skip;
			PComp->PerPlayerCooldownSeconds = 3.0f;
			PComp->bStopTargetMovementOnTrigger = true;
			PComp->bSoftFocusSpeakerOnTrigger = true;
			PComp->PassiveDialogues = { DA_InspectorForced };
		}
		if (World->GetNetMode() != NM_Client)
		{
			InspectorNPC->ApplyVisualConfig();
			InspectorNPC->ForceNetUpdate();
		}
	}

	// ---- 3. NPC 9B: 传令官·琳恩 ----
	USDQ_DialogueAsset* DA_HeraldCasual = SDQ_ShowcaseBuilderUtils::GetOrCreateDialogueAsset(this, TEXT("DA_09_HeraldCasual"));
	DA_HeraldCasual->PresentationMode = ESDQ_DialoguePresentationMode::Blocking;
	DA_HeraldCasual->DialogueType = ESDQ_DialogueType::Daily;
	DA_HeraldCasual->Priority = 0;
	DA_HeraldCasual->bPlayOnce = false;
	{
		FSDQ_DialogueNode HeraldCasualNode;
		HeraldCasualNode.DialogueText = FText::FromString(TEXT("【主动交互池】你好，{PlayerName}。去按前方的【延时3秒强拉】基座后立刻找督察官聊天，我会演示如何在不打断你的前提下排队等候递交密函！"));
		FSDQ_DialogueOption OptHeraldCasualExit;
		OptHeraldCasualExit.bTrackReadState = false;
		OptHeraldCasualExit.OptionText = FText::FromString(TEXT("好的，这就去试试。"));
		OptHeraldCasualExit.NextNodeID = NAME_None;
		HeraldCasualNode.Options.Add(OptHeraldCasualExit);
		DA_HeraldCasual->GraphNodes.Add(TEXT("Start"), HeraldCasualNode);
		DA_HeraldCasual->StartNodeID = TEXT("Start");
	}
	SDQ_ShowcaseBuilderUtils::FinalizeDialogueGuids(DA_HeraldCasual, TEXT("Zone09_HeraldCasual"));
	CreatedAssets.AddUnique(DA_HeraldCasual);

	USDQ_DialogueAsset* DA_HeraldUrgent = SDQ_ShowcaseBuilderUtils::GetOrCreateDialogueAsset(this, TEXT("DA_09_HeraldUrgentBlocking"));
	DA_HeraldUrgent->PresentationMode = ESDQ_DialoguePresentationMode::Blocking;
	DA_HeraldUrgent->DialogueType = ESDQ_DialogueType::Quest;
	DA_HeraldUrgent->Priority = 100;
	DA_HeraldUrgent->bPlayOnce = true;
	DA_HeraldUrgent->MemoryScope = ESDQ_DialogueMemoryScope::PerPlayer;
	{
		FSDQ_DialogueNode UrgentNode;
		UrgentNode.bMarkAssetAsPlayed = true;
		UrgentNode.DialogueText = FText::FromString(TEXT("【被动加急密函 | Priority=100 | PlayOnce | WaitUntilFree】<b>{PlayerName}</>，请签收最高优急件！若你刚才正在与督察官交谈，本对话已在后台队列静候而未打断你，并在会话释放后 0.2s 轮询自动接续弹出！"));
		FSDQ_DialogueOption OptSignUrgent;
		OptSignUrgent.bTrackReadState = false;
		OptSignUrgent.OptionText = FText::FromString(TEXT("【签收加急密函】排队接续丝滑无冲突！（已标记 PlayOnce）"));
		OptSignUrgent.NextNodeID = NAME_None;
		UrgentNode.Options.Add(OptSignUrgent);
		DA_HeraldUrgent->GraphNodes.Add(TEXT("Start"), UrgentNode);
		DA_HeraldUrgent->StartNodeID = TEXT("Start");
	}
	SDQ_ShowcaseBuilderUtils::FinalizeDialogueGuids(DA_HeraldUrgent, TEXT("Zone09_HeraldUrgentBlocking"));
	CreatedAssets.AddUnique(DA_HeraldUrgent);

	USDQ_DialogueAsset* DA_HeraldFollowUp = SDQ_ShowcaseBuilderUtils::GetOrCreateDialogueAsset(this, TEXT("DA_09_HeraldFollowUpBlocking"));
	DA_HeraldFollowUp->PresentationMode = ESDQ_DialoguePresentationMode::Blocking;
	DA_HeraldFollowUp->DialogueType = ESDQ_DialogueType::Daily;
	DA_HeraldFollowUp->Priority = 10;
	DA_HeraldFollowUp->bPlayOnce = false;
	{
		FSDQ_DialogueNode FollowUpNode;
		FollowUpNode.DialogueText = FText::FromString(TEXT("【被动常规通报 | Priority=10 | WaitUntilFree】你的首次加急密函已签收（bPlayOnce 过滤生效），当前自动降级为可重复触发的常规排队通报。若想重测首次密函，请按【重置冷却】基座！"));
		FSDQ_DialogueOption OptFollowUpExit;
		OptFollowUpExit.bTrackReadState = false;
		OptFollowUpExit.OptionText = FText::FromString(TEXT("收到通报。"));
		OptFollowUpExit.NextNodeID = NAME_None;
		FollowUpNode.Options.Add(OptFollowUpExit);
		DA_HeraldFollowUp->GraphNodes.Add(TEXT("Start"), FollowUpNode);
		DA_HeraldFollowUp->StartNodeID = TEXT("Start");
	}
	SDQ_ShowcaseBuilderUtils::FinalizeDialogueGuids(DA_HeraldFollowUp, TEXT("Zone09_HeraldFollowUpBlocking"));
	CreatedAssets.AddUnique(DA_HeraldFollowUp);
	RegisterNPCDialogueBinding(SDQ_ShowcaseTags::NPC_Herald, { DA_HeraldCasual }, { DA_HeraldUrgent, DA_HeraldFollowUp });

	ASDQ_ShowcaseNPC* HeraldNPC = GetOrSpawnActor<ASDQ_ShowcaseNPC>(World, FVector(+4750.f, 0.f, 96.f), FRotator(0.f, 180.f, 0.f), P);
	if (HeraldNPC)
	{
		if (World->GetNetMode() != NM_Client)
		{
			HeraldNPC->NPCTag = SDQ_ShowcaseTags::NPC_Herald;
			HeraldNPC->DisplayName = FText::FromString(TEXT("传令官·琳恩"));
			HeraldNPC->NPCColor = FLinearColor(1.0f, 0.72f, 0.15f);
		}
		if (USDQ_DialogueComponent* DComp = HeraldNPC->GetDialogueComponent())
		{
			DComp->AvailableDialogues = { DA_HeraldCasual };
		}
		if (USDQ_PassiveDialogueComponent* PComp = HeraldNPC->GetPassiveDialogueComponent())
		{
			PComp->bEnablePassiveDialogue = true;
			PComp->bFallbackToAvailableDialogues = false;
			PComp->BusyPolicy = ESDQ_PassiveBusyPolicy::WaitUntilFree;
			PComp->MaxQueueWaitSeconds = 20.0f;
			PComp->PerPlayerCooldownSeconds = 3.0f;
			PComp->bStopTargetMovementOnTrigger = true;
			PComp->bSoftFocusSpeakerOnTrigger = true;
			PComp->PassiveDialogues = { DA_HeraldUrgent, DA_HeraldFollowUp };
		}
		if (World->GetNetMode() != NM_Client)
		{
			HeraldNPC->ApplyVisualConfig();
			HeraldNPC->ForceNetUpdate();
		}
	}

	// ---- 4. NPC 9C: 哨兵·凯尔 ----
	USDQ_DialogueAsset* DA_SentryCasual = SDQ_ShowcaseBuilderUtils::GetOrCreateDialogueAsset(this, TEXT("DA_09_SentryCasual"));
	DA_SentryCasual->PresentationMode = ESDQ_DialoguePresentationMode::Blocking;
	DA_SentryCasual->DialogueType = ESDQ_DialogueType::Daily;
	DA_SentryCasual->Priority = 0;
	DA_SentryCasual->bPlayOnce = false;
	{
		FSDQ_DialogueNode SentryCasualNode;
		SentryCasualNode.DialogueText = FText::FromString(TEXT("【主动交互池】东翼哨位一切正常！在前方绿线内操作【范围点名】基座可触发我的随行非阻塞喊话；若退到西侧红线(720cm > 650cm)再按基座，将触发超距拦截保护。"));
		FSDQ_DialogueOption OptSentryCasualExit;
		OptSentryCasualExit.bTrackReadState = false;
		OptSentryCasualExit.OptionText = FText::FromString(TEXT("继续保持警戒。"));
		OptSentryCasualExit.NextNodeID = NAME_None;
		SentryCasualNode.Options.Add(OptSentryCasualExit);
		DA_SentryCasual->GraphNodes.Add(TEXT("Start"), SentryCasualNode);
		DA_SentryCasual->StartNodeID = TEXT("Start");
	}
	SDQ_ShowcaseBuilderUtils::FinalizeDialogueGuids(DA_SentryCasual, TEXT("Zone09_SentryCasual"));
	CreatedAssets.AddUnique(DA_SentryCasual);

	USDQ_DialogueAsset* DA_SentryNonBlocking = SDQ_ShowcaseBuilderUtils::GetOrCreateDialogueAsset(this, TEXT("DA_09_SentryNonBlocking"));
	DA_SentryNonBlocking->PresentationMode = ESDQ_DialoguePresentationMode::NonBlocking;
	DA_SentryNonBlocking->DialogueType = ESDQ_DialogueType::Function;
	DA_SentryNonBlocking->NonBlockingResumeDistance = 650.f;
	DA_SentryNonBlocking->NonBlockingBreakDistance = 800.f;
	DA_SentryNonBlocking->NonBlockingAutoAdvanceDelay = 2.5f;
	DA_SentryNonBlocking->NonBlockingMaxOptions = 3;
	DA_SentryNonBlocking->NonBlockingResumeText = FText::FromString(TEXT("回来就好，{PlayerName}，继续确认哨所巡逻口令！"));
	DA_SentryNonBlocking->Priority = 20;
	DA_SentryNonBlocking->bPlayOnce = false;
	{
		FSDQ_DialogueNode NBNode1;
		NBNode1.DialogueText = FText::FromString(TEXT("【被动随行喊话 1/2 | NonBlocking】喂，那边的 <b>{PlayerName}</>！你已被 800cm 范围点名命中，移动与视角保持完全自由！"));
		NBNode1.NextNodeID = TEXT("Node2");

		FSDQ_DialogueNode NBNode2;
		NBNode2.DialogueText = FText::FromString(TEXT("【被动随行喊话 2/2】请按数字键 1 / 2 回应东翼哨所口令："));

		FSDQ_DialogueOption OptCode1;
		OptCode1.bTrackReadState = false;
		OptCode1.OptionText = FText::FromString(TEXT("【1】口令确认：黎明守望"));
		OptCode1.NextNodeID = NAME_None;
		NBNode2.Options.Add(OptCode1);

		FSDQ_DialogueOption OptCode2;
		OptCode2.bTrackReadState = false;
		OptCode2.OptionText = FText::FromString(TEXT("【2】周边安全，无需支援"));
		OptCode2.NextNodeID = NAME_None;
		NBNode2.Options.Add(OptCode2);

		DA_SentryNonBlocking->GraphNodes.Add(TEXT("Node1"), NBNode1);
		DA_SentryNonBlocking->GraphNodes.Add(TEXT("Node2"), NBNode2);
		DA_SentryNonBlocking->StartNodeID = TEXT("Node1");
	}
	SDQ_ShowcaseBuilderUtils::FinalizeDialogueGuids(DA_SentryNonBlocking, TEXT("Zone09_SentryNonBlocking"));
	CreatedAssets.AddUnique(DA_SentryNonBlocking);
	RegisterNPCDialogueBinding(SDQ_ShowcaseTags::NPC_Sentry, { DA_SentryCasual }, { DA_SentryNonBlocking });

	ASDQ_ShowcaseNPC* SentryNPC = GetOrSpawnActor<ASDQ_ShowcaseNPC>(World, FVector(+4750.f, +550.f, 96.f), FRotator(0.f, 180.f, 0.f), P);
	if (SentryNPC)
	{
		if (World->GetNetMode() != NM_Client)
		{
			SentryNPC->NPCTag = SDQ_ShowcaseTags::NPC_Sentry;
			SentryNPC->DisplayName = FText::FromString(TEXT("哨兵·凯尔"));
			SentryNPC->NPCColor = FLinearColor(0.15f, 0.85f, 0.75f);
		}
		if (USDQ_DialogueComponent* DComp = SentryNPC->GetDialogueComponent())
		{
			DComp->AvailableDialogues = { DA_SentryCasual };
		}
		if (USDQ_PassiveDialogueComponent* PComp = SentryNPC->GetPassiveDialogueComponent())
		{
			PComp->bEnablePassiveDialogue = true;
			PComp->bFallbackToAvailableDialogues = false;
			PComp->BusyPolicy = ESDQ_PassiveBusyPolicy::WaitUntilFree;
			PComp->PerPlayerCooldownSeconds = 3.0f;
			PComp->bStopTargetMovementOnTrigger = false;
			PComp->bSoftFocusSpeakerOnTrigger = false;
			PComp->PassiveDialogues = { DA_SentryNonBlocking };
		}
		if (World->GetNetMode() != NM_Client)
		{
			SentryNPC->ApplyVisualConfig();
			SentryNPC->ForceNetUpdate();
		}
	}

	// 5. 四座测试交互基座
	ASDQ_ShowcaseActionPedestal* PedForceInspector = GetOrSpawnActor<ASDQ_ShowcaseActionPedestal>(World, FVector(+4250.f, -550.f, 50.f), FRotator(0.f, 180.f, 0.f), P);
	if (PedForceInspector && World->GetNetMode() != NM_Client)
	{
		PedForceInspector->Mode = ESDQ_PedestalMode::TriggerPassiveDialogue;
		PedForceInspector->TargetNPC = InspectorNPC;
		PedForceInspector->PassiveTriggerDelaySeconds = 0.0f;
		PedForceInspector->bUseNearestPlayerSearch = false;
		PedForceInspector->bBypassPassiveCooldown = false;
		PedForceInspector->Title = FText::FromString(TEXT("[立即强拉] 督察官强制盘问"));
		PedForceInspector->Subtitle = FText::FromString(TEXT("按 [E] 立即触发霍克被动阻塞盘问 (急停+软聚焦+3秒冷却)"));
		PedForceInspector->ApplyVisualConfig();
		PedForceInspector->ForceNetUpdate();
	}

	ASDQ_ShowcaseActionPedestal* PedQueueHerald = GetOrSpawnActor<ASDQ_ShowcaseActionPedestal>(World, FVector(+4250.f, 0.f, 50.f), FRotator(0.f, 180.f, 0.f), P);
	if (PedQueueHerald && World->GetNetMode() != NM_Client)
	{
		PedQueueHerald->Mode = ESDQ_PedestalMode::TriggerPassiveDialogue;
		PedQueueHerald->TargetNPC = HeraldNPC;
		PedQueueHerald->PassiveTriggerDelaySeconds = 3.0f;
		PedQueueHerald->bUseNearestPlayerSearch = false;
		PedQueueHerald->bBypassPassiveCooldown = false;
		PedQueueHerald->Title = FText::FromString(TEXT("[延时3秒强拉] 传令官忙碌排队测试"));
		PedQueueHerald->Subtitle = FText::FromString(TEXT("按完快找督察官聊天！验证 WaitUntilFree 不打断且结束瞬间接续弹出"));
		PedQueueHerald->ApplyVisualConfig();
		PedQueueHerald->ForceNetUpdate();
	}

	ASDQ_ShowcaseActionPedestal* PedNearestSentry = GetOrSpawnActor<ASDQ_ShowcaseActionPedestal>(World, FVector(+4300.f, +550.f, 50.f), FRotator(0.f, 180.f, 0.f), P);
	if (PedNearestSentry && World->GetNetMode() != NM_Client)
	{
		PedNearestSentry->Mode = ESDQ_PedestalMode::TriggerPassiveDialogue;
		PedNearestSentry->TargetNPC = SentryNPC;
		PedNearestSentry->PassiveTriggerDelaySeconds = 0.0f;
		PedNearestSentry->bUseNearestPlayerSearch = true;
		PedNearestSentry->PassiveSearchRadius = 800.0f;
		PedNearestSentry->bPassiveCheckLineOfSight = false;
		PedNearestSentry->bBypassPassiveCooldown = false;
		PedNearestSentry->Title = FText::FromString(TEXT("[范围点名] 哨兵呼叫最近玩家非阻塞喊话"));
		PedNearestSentry->Subtitle = FText::FromString(TEXT("绿线内按 [E] 正常触发随行喊话；退至红线(720cm)按 [E] 验证超距拦截"));
		PedNearestSentry->ApplyVisualConfig();
		PedNearestSentry->ForceNetUpdate();
	}

	ASDQ_ShowcaseActionPedestal* PedResetZone09 = GetOrSpawnActor<ASDQ_ShowcaseActionPedestal>(World, FVector(+3850.f, 0.f, 50.f), FRotator(0.f, 180.f, 0.f), P);
	if (PedResetZone09 && World->GetNetMode() != NM_Client)
	{
		PedResetZone09->Mode = ESDQ_PedestalMode::ResetPassiveCooldowns;
		PedResetZone09->TargetNPC = InspectorNPC;
		PedResetZone09->AdditionalResetNPCs.Empty();
		if (HeraldNPC) PedResetZone09->AdditionalResetNPCs.Add(HeraldNPC);
		if (SentryNPC) PedResetZone09->AdditionalResetNPCs.Add(SentryNPC);
		PedResetZone09->Title = FText::FromString(TEXT("[重置冷却] 清空本展区被动冷却与已读"));
		PedResetZone09->Subtitle = FText::FromString(TEXT("按 [E] 清空展区 09 延时预约、排队请求、冷却与 PlayOnce 记忆"));
		PedResetZone09->ApplyVisualConfig();
		PedResetZone09->ForceNetUpdate();
	}

	// 6. 哨兵距离阈值地面刻度线 (绿色 600cm 安全恢复区内 / 红色 720cm > 650cm 超出恢复距离拦截线)
	if (World->GetNetMode() != NM_DedicatedServer)
	{
		if (UStaticMesh* CubeMesh = FSDQ_ShowcaseFontUtils::GetBasicCubeMesh())
		{
			auto SpawnRangeLine = [&](const FVector& Loc, const FLinearColor& Col)
			{
				AStaticMeshActor* SMA = GetOrSpawnLocalVisualActor<AStaticMeshActor>(World, Loc, FRotator::ZeroRotator, P);
				if (SMA && SMA->GetStaticMeshComponent())
				{
					SMA->Tags.AddUnique(FName(TEXT("SDQ_ShowcaseStaticMesh")));
					SMA->GetStaticMeshComponent()->SetStaticMesh(CubeMesh);
					SMA->SetActorScale3D(FVector(0.04f, 2.2f, 0.02f));
					SMA->GetStaticMeshComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
					FSDQ_ShowcaseFontUtils::ApplyMeshColor(SMA->GetStaticMeshComponent(), Col);
				}
			};

			SpawnRangeLine(FVector(+4150.f, +550.f, 2.f), FLinearColor(0.1f, 1.f, 0.2f));
			SpawnRangeLine(FVector(+4030.f, +550.f, 2.f), FLinearColor(1.f, 0.2f, 0.2f));
		}
	}
}
