#include "Localization/SDQ_EditorLoc.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Data/SDQ_DialogueAsset.h"
#include "Data/SDQ_NPCDefinition.h"
#include "Data/SDQ_QuestAsset.h"
#include "Engine/DataTable.h"
#include "Interfaces/SDQ_NarrativeInventoryInterface.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "Internationalization/TextLocalizationManager.h"
#include "Internationalization/TextLocalizationResource.h"
#include "Misc/App.h"
#include "Misc/ConfigCacheIni.h"
#include "CoreGlobals.h"
#include "Misc/PackageName.h"
#include "Modules/SDQ_QuestObjective.h"
#include "Modules/SDQ_QuestObjectives.h"
#include "Types/SDQ_DialogueAction.h"
#include "Types/SDQ_DialogueCondition.h"
#include "Types/SDQ_NarrativeTypes.h"
#include "Types/SDQ_QuestState.h"
#include "Types/SDQ_QuestTypes.h"
#include "UObject/Class.h"
#include "UObject/Package.h"
#include "UObject/PackageReload.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"
#include "Workbench/SDQ_EditorGraph.h"

namespace SDQEditorLocInternal
{
	struct FScopedCategoryStore
	{
		TMap<TPair<TWeakObjectPtr<const UStruct>, FName>, FString> PropCategories;
		TMap<TPair<TWeakObjectPtr<const UClass>, FName>, FString> FuncCategories;
	};

	static FScopedCategoryStore& GetScopedCategoryStore()
	{
		static FScopedCategoryStore Store;
		return Store;
	}

	static const FText* FindExtraTextIgnoreCase(const TMap<FString, FText>& Map, const FString& CultureKey)
	{
		if (Map.IsEmpty() || CultureKey.IsEmpty()) return nullptr;
		if (const FText* Direct = Map.Find(CultureKey))
		{
			if (!Direct->IsEmpty()) return Direct;
		}
		for (const auto& Pair : Map)
		{
			if (Pair.Key.Equals(CultureKey, ESearchCase::IgnoreCase) && !Pair.Value.IsEmpty()) return &Pair.Value;
		}
		return nullptr;
	}

	static const FText* TryResolveExtraText(const FSDQ_EditorLocRow* Row, bool bTooltip, const FString& CultureName, const FString& TwoLetter)
	{
		if (!Row) return nullptr;
		const TMap<FString, FText>& ExtraMap = bTooltip ? Row->ExtraTooltips : Row->ExtraTexts;
		if (ExtraMap.IsEmpty()) return nullptr;

		if (const FText* ExactMatch = FindExtraTextIgnoreCase(ExtraMap, CultureName)) return ExactMatch;

		if (!TwoLetter.IsEmpty()
			&& !TwoLetter.Equals(TEXT("en"), ESearchCase::IgnoreCase)
			&& !TwoLetter.Equals(TEXT("zh"), ESearchCase::IgnoreCase))
		{
			if (const FText* LangMatch = FindExtraTextIgnoreCase(ExtraMap, TwoLetter)) return LangMatch;
		}
		return nullptr;
	}
}

FSDQ_EditorLoc::FOnLanguageChanged FSDQ_EditorLoc::OnLanguageChanged;
TWeakObjectPtr<UDataTable> FSDQ_EditorLoc::CachedDataTable = nullptr;
bool FSDQ_EditorLoc::bInitialized = false;
bool FSDQ_EditorLoc::bHasAttemptedTableLoad = false;
bool FSDQ_EditorLoc::bCachedUseChinese = false;
ESDQ_EditorLanguage FSDQ_EditorLoc::CurrentLanguage = ESDQ_EditorLanguage::FollowEditor;
FString FSDQ_EditorLoc::CachedCultureName;
FString FSDQ_EditorLoc::CachedTwoLetterLanguage;
FDelegateHandle FSDQ_EditorLoc::CultureChangedHandle;
FDelegateHandle FSDQ_EditorLoc::PackageReloadedHandle;
FDelegateHandle FSDQ_EditorLoc::DataTableChangedHandle;

static const TMap<FName, FSDQ_EditorLocRow>& GetBuiltinLocEntries()
{
	static const TMap<FName, FSDQ_EditorLocRow> Entries = []()
	{
		TMap<FName, FSDQ_EditorLocRow> Map;

		auto AddEntry = [&Map](const FName& Key, const FText& EnText, const FText& EnTip, const FText& ZhText, const FText& ZhTip)
		{
			FSDQ_EditorLocRow Row;
			Row.Text_En = EnText;
			Row.Tooltip_En = EnTip;
			Row.Text_Zh = ZhText;
			Row.Tooltip_Zh = ZhTip;
			Map.Add(Key, MoveTemp(Row));
		};

		// Pins
		AddEntry(TEXT("Pin_Input"), INVTEXT("In"), INVTEXT("Input execution flow"), INVTEXT("入"), INVTEXT("节点输入流转引脚"));
		AddEntry(TEXT("Pin_Next"), INVTEXT("Next"), INVTEXT("Direct output connection"), INVTEXT("下一句"), INVTEXT("默认直连下一节点引脚"));
		AddEntry(TEXT("Pin_OptionFmt"), INVTEXT("Option {0}"), INVTEXT("Player choice output branch"), INVTEXT("选项 {0}"), INVTEXT("玩家选项分支引脚"));
		AddEntry(TEXT("Pin_TransitionFmt"), INVTEXT("Transition {0}"), INVTEXT("Quest stage transition branch"), INVTEXT("分支 {0}"), INVTEXT("任务阶段流转分支引脚"));
		AddEntry(TEXT("Pin_Timeout"), INVTEXT("Timeout"), INVTEXT("Branch taken when time limit expires"), INVTEXT("超时"), INVTEXT("阶段计时超时后的流转引脚"));

		// Graph node sections, chips and badges
		AddEntry(TEXT("Section_Speech"), INVTEXT("Speech"), INVTEXT("Spoken lines of this node"), INVTEXT("台词"), INVTEXT("该节点的对话台词"));
		AddEntry(TEXT("Section_EnterActions"), INVTEXT("Enter Actions"), INVTEXT("Actions executed as soon as this node is entered"), INVTEXT("进入动作"), INVTEXT("进入该节点时立即执行的动作"));
		AddEntry(TEXT("Section_Options"), INVTEXT("Options"), INVTEXT("Player choices of this node"), INVTEXT("选项"), INVTEXT("该节点提供给玩家的选项"));
		AddEntry(TEXT("Section_Conditions"), INVTEXT("Show Conditions"), INVTEXT("The option is shown only when all conditions pass"), INVTEXT("显示条件"), INVTEXT("满足全部条件才会显示该选项"));
		AddEntry(TEXT("Section_EnableConditions"), INVTEXT("Enable Conditions"), INVTEXT("All conditions must pass for this option to be selectable (otherwise locked)."), INVTEXT("启用条件"), INVTEXT("满足全部条件后该选项才可点击（未满足时锁定置灰）"));
		AddEntry(TEXT("Section_SelectActions"), INVTEXT("On Select"), INVTEXT("Actions executed when the player picks this option"), INVTEXT("选择后动作"), INVTEXT("玩家选中该选项后执行的动作"));
		AddEntry(TEXT("Section_StageActions"), INVTEXT("Stage Enter Actions"), INVTEXT("Actions executed when entering this stage"), INVTEXT("阶段进入动作"), INVTEXT("任务进入该阶段时立即执行的动作"));
		AddEntry(TEXT("Section_StageFailure"), INVTEXT("Failure Conditions"), INVTEXT("The stage fails as soon as any condition is met"), INVTEXT("失败条件"), INVTEXT("满足任一失败条件，该阶段立即判定失败"));
		AddEntry(TEXT("Section_Directive"), INVTEXT("Stage Directive"), INVTEXT("Short objective text shown in the quest tracker"), INVTEXT("阶段指令"), INVTEXT("任务追踪栏中显示的阶段目标简述"));
		AddEntry(TEXT("Section_Transitions"), INVTEXT("Transitions"), INVTEXT("Branches leaving this stage"), INVTEXT("转移"), INVTEXT("离开该阶段的流转分支"));
		AddEntry(TEXT("Label_NextFlow"), INVTEXT("Next"), INVTEXT("Used when the node has no options"), INVTEXT("下一句"), INVTEXT("节点没有选项时使用的流转"));
		AddEntry(TEXT("Label_NextFallback"), INVTEXT("Next (fallback)"), INVTEXT("Used at runtime if every conditional option is hidden."), INVTEXT("下一句（兜底）"), INVTEXT("若所有条件选项在运行时均被隐藏，则回退走 Next 连线"));
		AddEntry(TEXT("Label_NextActiveAutoSkip"), INVTEXT("Next (auto-skip)"), INVTEXT("Auto-skip nodes always jump directly through Next."), INVTEXT("下一句（自动跳过）"), INVTEXT("自动跳过节点始终直接沿 Next 连线跳转"));
		AddEntry(TEXT("Label_NextIgnored"), INVTEXT("Next (ignored: unconditional option exists)"), INVTEXT("This node has an unconditional option, so the runtime never falls back to Next."), INVTEXT("下一句（已忽略：存在无条件选项）"), INVTEXT("本节点存在无条件选项，运行时不会触发 Next 连线"));
		AddEntry(TEXT("Label_TimeoutFlow"), INVTEXT("Timeout"), INVTEXT("Flow target after the stage timer expires"), INVTEXT("超时"), INVTEXT("阶段倒计时耗尽后的流转去向"));
		AddEntry(TEXT("Label_NoText"), INVTEXT("(no text)"), INVTEXT(""), INVTEXT("（无文本）"), INVTEXT(""));
		AddEntry(TEXT("Label_Unlinked"), INVTEXT("(not linked)"), INVTEXT(""), INVTEXT("（未连接）"), INVTEXT(""));
		AddEntry(TEXT("Label_LockedReason"), INVTEXT("Locked reason"), INVTEXT("Tooltip shown to the player while the option is locked"), INVTEXT("锁定原因"), INVTEXT("选项因未满足启用条件而锁定时向玩家展示的提示"));
		AddEntry(TEXT("Label_TrackRead"), INVTEXT("Track read state"), INVTEXT("Record whether the player already chose this option and show the read marker in the UI."), INVTEXT("记录已读状态"), INVTEXT("记录玩家是否选过该选项，并在界面上显示已读标记"));
		AddEntry(TEXT("Label_TargetNPCFmt"), INVTEXT("Target NPC: {0}"), INVTEXT("Primary interaction NPC of this stage"), INVTEXT("目标 NPC：{0}"), INVTEXT("此阶段需要交互的目标 NPC"));
		AddEntry(TEXT("Hint_LockedReason"), INVTEXT("Shown when the option is locked..."), INVTEXT(""), INVTEXT("选项锁定时显示的原因..."), INVTEXT(""));
		AddEntry(TEXT("Chip_Cond"), INVTEXT("Cond x{0}"), INVTEXT("Shown only when all show-conditions pass"), INVTEXT("条件 x{0}"), INVTEXT("满足全部显示条件才会显示"));
		AddEntry(TEXT("Chip_Locked"), INVTEXT("Locked"), INVTEXT("Locked until all enable-conditions pass"), INVTEXT("锁定"), INVTEXT("满足全部启用条件前处于锁定状态"));
		AddEntry(TEXT("Chip_Act"), INVTEXT("Act x{0}"), INVTEXT("Actions executed when this option is chosen"), INVTEXT("动作 x{0}"), INVTEXT("选中该选项时执行的动作"));
		AddEntry(TEXT("Chip_Read"), INVTEXT("Read"), INVTEXT("Read state is tracked for this option"), INVTEXT("已读"), INVTEXT("该选项会记录已读状态"));
		AddEntry(TEXT("Chip_Quest"), INVTEXT("Quest"), INVTEXT("Related quest: {0}"), INVTEXT("任务"), INVTEXT("关联任务：{0}"));
		AddEntry(TEXT("Chip_TransitionCond"), INVTEXT("Cond"), INVTEXT("All conditions must pass for this transition (edit them in Details)"), INVTEXT("条件"), INVTEXT("需满足全部条件才会走该转移（在 Details 面板编辑）"));
		AddEntry(TEXT("Badge_Entry"), INVTEXT("Start"), INVTEXT("Default entry node of this dialogue"), INVTEXT("入口"), INVTEXT("该对话的默认入口节点"));
		AddEntry(TEXT("Badge_Initial"), INVTEXT("Initial"), INVTEXT("Initial stage of this quest"), INVTEXT("初始"), INVTEXT("该任务的初始阶段"));
		AddEntry(TEXT("Badge_VoiceFmt"), INVTEXT("Voice: {0}"), INVTEXT(""), INVTEXT("语音：{0}"), INVTEXT(""));
		AddEntry(TEXT("Badge_MontageFmt"), INVTEXT("Montage: {0}"), INVTEXT(""), INVTEXT("蒙太奇：{0}"), INVTEXT(""));
		AddEntry(TEXT("Badge_EmotionFmt"), INVTEXT("Emotion: {0}"), INVTEXT(""), INVTEXT("情绪：{0}"), INVTEXT(""));
		AddEntry(TEXT("Btn_ToggleCollapse"), INVTEXT("Collapse"), INVTEXT("Collapse / expand this node"), INVTEXT("折叠"), INVTEXT("折叠 / 展开该节点"));
		AddEntry(TEXT("Btn_ToggleSection"), INVTEXT("Toggle"), INVTEXT("Show / hide the details of this section"), INVTEXT("展开"), INVTEXT("显示 / 隐藏该区块的详细内容"));
		AddEntry(TEXT("Btn_DeleteTransition"), INVTEXT("Delete"), INVTEXT("Delete this transition"), INVTEXT("删除"), INVTEXT("删除该转移分支"));

		// Graph tools: find, validation, lint, preview
		AddEntry(TEXT("Find_Hint"), INVTEXT("Search IDs, speakers, texts, options, directives..."), INVTEXT(""), INVTEXT("搜索节点 ID、说话者、文本、选项、阶段指令..."), INVTEXT(""));
		AddEntry(TEXT("Find_NodeID"), INVTEXT("Node ID"), INVTEXT(""), INVTEXT("节点 ID"), INVTEXT(""));
		AddEntry(TEXT("Find_Speaker"), INVTEXT("Speaker"), INVTEXT(""), INVTEXT("说话者"), INVTEXT(""));
		AddEntry(TEXT("Find_OptionFmt"), INVTEXT("Option #{0}"), INVTEXT(""), INVTEXT("选项 #{0}"), INVTEXT(""));
		AddEntry(TEXT("Find_StageTag"), INVTEXT("Stage Tag"), INVTEXT(""), INVTEXT("阶段标签"), INVTEXT(""));
		AddEntry(TEXT("Find_StageIdentifier"), INVTEXT("Stage Identifier"), INVTEXT(""), INVTEXT("阶段别名"), INVTEXT(""));
		AddEntry(TEXT("Find_Journal"), INVTEXT("Journal Text"), INVTEXT(""), INVTEXT("日志文本"), INVTEXT(""));
		AddEntry(TEXT("Valid_Errors"), INVTEXT("Errors {0}"), INVTEXT("Show / hide errors"), INVTEXT("错误 {0}"), INVTEXT("显示 / 隐藏错误"));
		AddEntry(TEXT("Valid_Warnings"), INVTEXT("Warnings {0}"), INVTEXT("Show / hide warnings"), INVTEXT("警告 {0}"), INVTEXT("显示 / 隐藏警告"));
		AddEntry(TEXT("Valid_Info"), INVTEXT("Info {0}"), INVTEXT("Show / hide hints"), INVTEXT("提示 {0}"), INVTEXT("显示 / 隐藏提示"));
		AddEntry(TEXT("Valid_JumpHint"), INVTEXT("Double-click to jump to the node"), INVTEXT("Double-click to jump to the node"), INVTEXT("双击跳转到节点"), INVTEXT("双击跳转到节点"));
		AddEntry(TEXT("Preview_Restart"), INVTEXT("Restart"), INVTEXT("Start again from the selected entry node"), INVTEXT("重新开始"), INVTEXT("从当前选定入口重新开始"));
		AddEntry(TEXT("Preview_EntryLabel"), INVTEXT("Entry: {0}"), INVTEXT("Choose which dialogue entry point to preview"), INVTEXT("入口：{0}"), INVTEXT("选择要走读预览的对话入口"));
		AddEntry(TEXT("Preview_EntryDefault"), INVTEXT("Default: {0}"), INVTEXT("Default entry node"), INVTEXT("默认：{0}"), INVTEXT("默认入口节点"));
		AddEntry(TEXT("Preview_EntryRandom"), INVTEXT("Random #{0}: {1}"), INVTEXT("Random start candidate"), INVTEXT("随机 #{0}：{1}"), INVTEXT("随机入口候选节点"));
		AddEntry(TEXT("Preview_EntryConditional"), INVTEXT("Conditional #{0}: {1}"), INVTEXT("Conditional dynamic entry point"), INVTEXT("条件 #{0}：{1}"), INVTEXT("动态条件入口节点"));
		AddEntry(TEXT("Preview_EntryFallbackFirst"), INVTEXT("First: {0}"), INVTEXT("First available node"), INVTEXT("首节点：{0}"), INVTEXT("首个可用节点"));
		AddEntry(TEXT("Preview_FromSelected"), INVTEXT("From Selected"), INVTEXT("Start from the node selected in the graph"), INVTEXT("从选中节点开始"), INVTEXT("从图中选中的节点开始"));
		AddEntry(TEXT("Preview_Back"), INVTEXT("Back"), INVTEXT("Go one step back"), INVTEXT("上一步"), INVTEXT("返回上一步"));
		AddEntry(TEXT("Preview_Follow"), INVTEXT("Follow in graph"), INVTEXT(""), INVTEXT("图上跟随"), INVTEXT(""));
		AddEntry(TEXT("Preview_HideConditional"), INVTEXT("Hide conditional options"), INVTEXT("Conditions cannot be evaluated in the editor: hide every option that has show-conditions."), INVTEXT("隐藏有条件的选项"), INVTEXT("编辑器内无法判定条件：隐藏所有带显示条件的选项"));
		AddEntry(TEXT("Preview_DialogueOnly"), INVTEXT("Preview is available for dialogue assets only."), INVTEXT(""), INVTEXT("预览仅支持对话资产。"), INVTEXT(""));
		AddEntry(TEXT("Preview_Ended"), INVTEXT("[End of dialogue]"), INVTEXT(""), INVTEXT("【对话结束】"), INVTEXT(""));
		AddEntry(TEXT("Preview_Idle"), INVTEXT("Press Restart to walk through the dialogue."), INVTEXT(""), INVTEXT("点击「重新开始」开始走读对话。"), INVTEXT(""));
		AddEntry(TEXT("Preview_AutoSkipCycle"), INVTEXT("Auto-skip cycle detected at node '{0}'! Break the loop before running in-game."), INVTEXT(""), INVTEXT("检测到自动跳过死循环（节点「{0}」）！请在运行游戏前断开环路。"), INVTEXT(""));
		AddEntry(TEXT("Preview_AutoSkipActionsHeader"), INVTEXT("Auto-skipped actions along the way:"), INVTEXT(""), INVTEXT("途经自动跳过节点执行的动作："), INVTEXT(""));
		AddEntry(TEXT("Preview_AllOptionsHidden"), INVTEXT("(All options are conditional and hidden; falling back to Next.)"), INVTEXT(""), INVTEXT("（当前所有选项均带条件并已隐藏，按运行时规则回退到 Next。）"), INVTEXT(""));
		AddEntry(TEXT("Preview_AutoSuffix"), INVTEXT(" (auto)"), INVTEXT(""), INVTEXT("（自动）"), INVTEXT(""));
		AddEntry(TEXT("Preview_EndTrail"), INVTEXT("[End]"), INVTEXT(""), INVTEXT("【结束】"), INVTEXT(""));
		AddEntry(TEXT("Preview_CycleTrail"), INVTEXT("[Cycle!]"), INVTEXT(""), INVTEXT("【死循环！】"), INVTEXT(""));
		AddEntry(TEXT("Preview_TrailTruncated"), INVTEXT("...  >  "), INVTEXT(""), INVTEXT("...  >  "), INVTEXT(""));
		AddEntry(TEXT("Preview_RunsAction"), INVTEXT("Runs: {0}"), INVTEXT(""), INVTEXT("执行：{0}"), INVTEXT(""));
		AddEntry(TEXT("Preview_EndsHere"), INVTEXT("   (ends the dialogue)"), INVTEXT(""), INVTEXT("   （结束对话）"), INVTEXT(""));
		AddEntry(TEXT("Preview_ShowIf"), INVTEXT("Shown if: {0}"), INVTEXT(""), INVTEXT("显示条件：{0}"), INVTEXT(""));
		AddEntry(TEXT("Preview_EnabledIf"), INVTEXT("Enabled if: {0}"), INVTEXT(""), INVTEXT("启用条件：{0}"), INVTEXT(""));
		AddEntry(TEXT("Preview_LockedReason"), INVTEXT("If locked: {0}"), INVTEXT(""), INVTEXT("锁定时提示：{0}"), INVTEXT(""));
		AddEntry(TEXT("Preview_Continue"), INVTEXT("Continue >"), INVTEXT(""), INVTEXT("继续 >"), INVTEXT(""));
		AddEntry(TEXT("Preview_EndDialogue"), INVTEXT("End dialogue"), INVTEXT(""), INVTEXT("结束对话"), INVTEXT(""));
		AddEntry(TEXT("Lint_Unreachable"), INVTEXT("Node '{0}' cannot be reached from any entry point."), INVTEXT(""), INVTEXT("节点「{0}」无法从任何入口到达。"), INVTEXT(""));
		AddEntry(TEXT("Lint_EmptyText"), INVTEXT("Node '{0}' has no dialogue text."), INVTEXT(""), INVTEXT("节点「{0}」没有台词文本。"), INVTEXT(""));
		AddEntry(TEXT("Lint_EmptyOption"), INVTEXT("Option #{1} of node '{0}' has no text."), INVTEXT(""), INVTEXT("节点「{0}」的选项 #{1} 没有文本。"), INVTEXT(""));
		AddEntry(TEXT("Lint_OptionUnlinked"), INVTEXT("Option #{1} of node '{0}' is not linked: choosing it ends the dialogue."), INVTEXT(""), INVTEXT("节点「{0}」的选项 #{1} 未连接：选择后对话结束。"), INVTEXT(""));
		AddEntry(TEXT("Lint_NextIgnored"), INVTEXT("Node '{0}' has an unconditional option, so its Next link is ignored at runtime."), INVTEXT(""), INVTEXT("节点「{0}」存在无条件选项，其 Next 连线在运行时会被忽略。"), INVTEXT(""));
		AddEntry(TEXT("Lint_StageUnreachable"), INVTEXT("Stage '{0}' cannot be reached from the initial stage."), INVTEXT(""), INVTEXT("阶段「{0}」无法从初始阶段到达。"), INVTEXT(""));
		AddEntry(TEXT("Lint_DeadEnd"), INVTEXT("Stage '{0}' is not a final stage but has no linked transition or timeout: the quest cannot progress."), INVTEXT(""), INVTEXT("阶段「{0}」不是终态，却没有任何已连接的转移或超时：任务无法继续推进。"), INVTEXT(""));
		AddEntry(TEXT("Lint_TimeoutUnlinked"), INVTEXT("Stage '{0}' has a time limit but no timeout link: running out of time fails the quest."), INVTEXT(""), INVTEXT("阶段「{0}」设置了限时但没有连接超时去向：超时将直接判定任务失败。"), INVTEXT(""));

		// Headers & Labels (ASCII-safe; Slate icons are rendered separately)
		AddEntry(TEXT("Title_Succeeded"), INVTEXT("Succeeded"), INVTEXT("Quest completed successfully"), INVTEXT("成功"), INVTEXT("任务已顺利达成目标"));
		AddEntry(TEXT("Title_Failed"), INVTEXT("Failed"), INVTEXT("Quest failed"), INVTEXT("失败"), INVTEXT("任务判定失败"));
		AddEntry(TEXT("Title_QuestStage"), INVTEXT("Quest Stage"), INVTEXT("Quest stage authoring node"), INVTEXT("任务阶段"), INVTEXT("任务阶段配置节点"));
		AddEntry(TEXT("Title_ShiftEnter"), INVTEXT("(Shift+Enter newline)"), INVTEXT("Press Shift+Enter to insert line break"), INVTEXT("(Shift+Enter 换行)"), INVTEXT("按 Shift+Enter 插入换行符"));
		AddEntry(TEXT("Header_Conditions"), INVTEXT("Conditions"), INVTEXT("Branch visibility conditions"), INVTEXT("显示条件"), INVTEXT("满足全部条件才会显示该分支"));
		AddEntry(TEXT("Header_Actions"), INVTEXT("Actions"), INVTEXT("Actions executed when selected"), INVTEXT("选中触发动作"), INVTEXT("玩家选中该选项后立即执行的动作"));
		AddEntry(TEXT("Header_StageActions"), INVTEXT("Stage Enter Actions"), INVTEXT("Actions executed when entering this stage"), INVTEXT("阶段进入动作"), INVTEXT("任务进入该阶段时立即执行的动作"));
		AddEntry(TEXT("Header_StageFailure"), INVTEXT("Stage Failure Conditions"), INVTEXT("Stage fails if any condition is met"), INVTEXT("阶段失败条件"), INVTEXT("若满足任一失败条件，该阶段立即判定失败"));
		AddEntry(TEXT("Header_Directive"), INVTEXT("Stage Directive"), INVTEXT("Short quest objective instructions"), INVTEXT("阶段目标说明"), INVTEXT("玩家任务追踪栏中显示的阶段目标简述"));
		AddEntry(TEXT("Header_TimeoutFlow"), INVTEXT("Timeout Flow:"), INVTEXT("Flow target after timer expires"), INVTEXT("超时流转:"), INVTEXT("阶段限时倒计时耗尽后的流转去向"));
		AddEntry(TEXT("Header_TimeLimit"), INVTEXT("Time:"), INVTEXT("Stage time limit in seconds (0 = infinite)"), INVTEXT("限时:"), INVTEXT("阶段可选限时秒数，0 表示不设倒计时"));
		AddEntry(TEXT("Header_TargetNPC"), INVTEXT("Target NPC: {0}"), INVTEXT("Primary interaction NPC"), INVTEXT("目标交互 NPC: {0}"), INVTEXT("此阶段需要交互的目标 NPC"));
		AddEntry(TEXT("Header_DialogueText"), INVTEXT("Speech Lines"), INVTEXT("Spoken lines for this node"), INVTEXT("台词内容"), INVTEXT("该节点的对话台词文本"));
		AddEntry(TEXT("Header_NextPin"), INVTEXT("Next Flow:"), INVTEXT("Sequential output flow connection"), INVTEXT("顺序流转 (Next):"), INVTEXT("顺序直连的下一句对话流转"));
		AddEntry(TEXT("Header_Options"), INVTEXT("Options:"), INVTEXT("Player branching options"), INVTEXT("选项分支:"), INVTEXT("玩家分支选择项列表"));
		AddEntry(TEXT("Label_UnlinkedFail"), INVTEXT("Fail (Unlinked)"), INVTEXT("Unlinked transition causes quest failure"), INVTEXT("任务失败 (未连线)"), INVTEXT("未连线分支在触发时默认判定任务失败"));
		AddEntry(TEXT("Label_DialogueEnd"), INVTEXT("End of Dialogue"), INVTEXT("Unlinked next pin ends dialogue"), INVTEXT("对话结束 (End)"), INVTEXT("未连线时代表对话在此自然结束"));
		AddEntry(TEXT("Label_TargetStage"), INVTEXT("<Target Stage>"), INVTEXT("Unlinked target stage"), INVTEXT("<目标阶段>"), INVTEXT("未指定目标阶段"));
		AddEntry(TEXT("Label_EmptyStruct"), INVTEXT("<Empty>"), INVTEXT("No struct selected"), INVTEXT("<空>"), INVTEXT("未配置具体功能结构体"));
		AddEntry(TEXT("Label_NoItem"), INVTEXT("<Item>"), INVTEXT("No item asset assigned"), INVTEXT("<未设置物品>"), INVTEXT("未指定物品资产"));
		AddEntry(TEXT("Label_NoNPC"), INVTEXT("<NPC>"), INVTEXT("No NPC asset assigned"), INVTEXT("<未设置 NPC>"), INVTEXT("未指定 NPC 资产"));
		AddEntry(TEXT("Label_NoQuest"), INVTEXT("<No Quest>"), INVTEXT("No quest asset assigned"), INVTEXT("<未设置任务>"), INVTEXT("未指定任务资产"));
		AddEntry(TEXT("Label_Sec"), INVTEXT("s"), INVTEXT("Seconds"), INVTEXT("s"), INVTEXT("秒"));

		// Badges & Subtitles
		AddEntry(TEXT("Sub_Speaker"), INVTEXT("Speaker: {0}"), INVTEXT("Dialogue speaker NPC"), INVTEXT("说话人: {0}"), INVTEXT("当前台词的讲述者 NPC"));
		AddEntry(TEXT("Sub_Narrator"), INVTEXT("Narrator / Unspecified"), INVTEXT("Unspecified speaker or narrator lines"), INVTEXT("旁白 / 未指定说话人"), INVTEXT("未指定说话人，作为旁白或系统提示播放"));
		AddEntry(TEXT("Sub_AutoStage"), INVTEXT("(Auto-assigned Stage Tag)"), INVTEXT("Stage tag automatically managed"), INVTEXT("（阶段标签自动分配）"), INVTEXT("此阶段的 GameplayTag 由系统根据层级全自动生成"));
		AddEntry(TEXT("Badge_DialogueEntry"), INVTEXT("Start Entry"), INVTEXT("Root dialogue start node"), INVTEXT("对话起点"), INVTEXT("此对话资产的默认根入口节点"));
		AddEntry(TEXT("Badge_QuestInitial"), INVTEXT("Initial Stage"), INVTEXT("Root quest initial stage"), INVTEXT("初始阶段"), INVTEXT("此任务资产的默认初始激活阶段"));
		AddEntry(TEXT("Badge_Success"), INVTEXT("Success"), INVTEXT("Quest completes successfully"), INVTEXT("任务完成"), INVTEXT("达成此阶段代表整个任务顺利完成"));
		AddEntry(TEXT("Badge_Fail"), INVTEXT("Failed"), INVTEXT("Quest terminates in failure"), INVTEXT("任务失败"), INVTEXT("进入此阶段代表整个任务判定失败"));
		AddEntry(TEXT("Btn_AutoSkip"), INVTEXT("Auto Skip"), INVTEXT("Silently executes without opening dialogue UI"), INVTEXT("自动跳过"), INVTEXT("勾选后该对话节点将静默快速执行 OnEnter 动作，不弹玩家 UI"));
		AddEntry(TEXT("Btn_AddStructFmt"), INVTEXT("Add new {0}"), INVTEXT("Add new element to list"), INVTEXT("添加新 {0}"), INVTEXT("向此列表中添加新项"));

		// Buttons
		AddEntry(TEXT("Btn_AddOption"), INVTEXT("+ Option"), INVTEXT("Add player choice option"), INVTEXT("+ 选项"), INVTEXT("为当前对话添加玩家选择分支"));
		AddEntry(TEXT("Btn_AddCondition"), INVTEXT("+ Condition"), INVTEXT("Add requirement condition"), INVTEXT("+ 条件"), INVTEXT("添加前提条件"));
		AddEntry(TEXT("Btn_AddAction"), INVTEXT("+ Action"), INVTEXT("Add execution action"), INVTEXT("+ 动作"), INVTEXT("添加触发执行动作"));
		AddEntry(TEXT("Btn_AddFailureCond"), INVTEXT("+ Failure Cond"), INVTEXT("Add failure condition"), INVTEXT("+ 失败条件"), INVTEXT("添加阶段失败判定条件"));
		AddEntry(TEXT("Btn_AddTransition"), INVTEXT("+ Transition"), INVTEXT("Add new transition branch"), INVTEXT("+ 分支"), INVTEXT("添加新的任务阶段分支引脚"));
		AddEntry(TEXT("Btn_RemoveItem"), INVTEXT("Remove"), INVTEXT("Remove this item"), INVTEXT("删除"), INVTEXT("删除此项"));
		AddEntry(TEXT("Btn_DeleteOption"), INVTEXT("Delete Option"), INVTEXT("Delete this dialogue option"), INVTEXT("删除此选项"), INVTEXT("删除此玩家选项分支"));

		// Hints
		AddEntry(TEXT("Hint_DialogueText"), INVTEXT("Enter dialogue lines..."), INVTEXT("Spoken text of this dialogue node"), INVTEXT("输入对话台词..."), INVTEXT("当前对话节点的台词文本"));
		AddEntry(TEXT("Hint_OptionText"), INVTEXT("Enter player option text..."), INVTEXT("Text displayed on option button"), INVTEXT("输入玩家选项文本..."), INVTEXT("玩家在界面上看到的选项按钮文本"));
		AddEntry(TEXT("Hint_Directive"), INVTEXT("Enter quest directive for this stage..."), INVTEXT("Short objective directive displayed to player"), INVTEXT("输入该阶段任务目标说明..."), INVTEXT("显示在玩家任务追踪界面的阶段目标说明"));

		// Summaries (aligned with SDQ::StructSummary::GetStructDisplayName)
		AddEntry(TEXT("Summary_NotPrefix"), INVTEXT("[NOT] {0}"), INVTEXT("Inverted condition"), INVTEXT("[非] {0}"), INVTEXT("条件结果取反"));
		AddEntry(TEXT("Summary_GiveItem"), INVTEXT("Give: {0} x{1}"), INVTEXT("Grant item to player"), INVTEXT("给予: {0} x{1}"), INVTEXT("向背包发放指定物品"));
		AddEntry(TEXT("Summary_RemoveItem"), INVTEXT("Take: {0} x{1}"), INVTEXT("Remove item from player"), INVTEXT("扣除: {0} x{1}"), INVTEXT("从背包扣除指定物品"));
		AddEntry(TEXT("Summary_MoneyModifier"), INVTEXT("Money: {0}{1}"), INVTEXT("Modify currency amount"), INVTEXT("金钱: {0}{1}"), INVTEXT("增减背包中的货币数量"));
		AddEntry(TEXT("Summary_HasItem"), INVTEXT("Has: {0} x{1}"), INVTEXT("Requires player to possess item"), INVTEXT("拥有: {0} x{1}"), INVTEXT("判定背包是否持有指定物品及数量"));
		AddEntry(TEXT("Summary_HasMoney"), INVTEXT("Money >= {0}"), INVTEXT("Requires currency threshold"), INVTEXT("金钱 >= {0}"), INVTEXT("判定背包货币是否达到要求"));
		AddEntry(TEXT("Summary_StartQuest"), INVTEXT("Start: {0}"), INVTEXT("Starts specified quest"), INVTEXT("接取: {0}"), INVTEXT("自动接取并激活指定任务"));
		AddEntry(TEXT("Summary_ChangeQuestStage"), INVTEXT("Stage: {0} -> {1}"), INVTEXT("Forces quest stage transition"), INVTEXT("推进阶段: {0} -> {1}"), INVTEXT("将指定任务推进到目标阶段"));
		AddEntry(TEXT("Summary_QuestEnded"), INVTEXT("Ended"), INVTEXT("Succeeded or Failed"), INVTEXT("已结束"), INVTEXT("任务已成功或已失败"));
		AddEntry(TEXT("Summary_QuestState"), INVTEXT("Quest: {0} ({1})"), INVTEXT("Checks target quest state"), INVTEXT("任务: {0} ({1})"), INVTEXT("判定目标任务是否处于指定状态"));
		AddEntry(TEXT("Summary_StageObjectivesComplete"), INVTEXT("Stage Complete: {0}"), INVTEXT("Checks if stage objectives are complete"), INVTEXT("阶段目标完成: {0}"), INVTEXT("判定任务当前阶段所有目标是否已完成"));
		AddEntry(TEXT("Summary_AddAffection"), INVTEXT("Affection: {0} ({1}{2})"), INVTEXT("Modify NPC affection"), INVTEXT("好感: {0} ({1}{2})"), INVTEXT("增减指定 NPC 好感度"));
		AddEntry(TEXT("Summary_SetAffection"), INVTEXT("Affection: {0} (={1})"), INVTEXT("Set NPC affection directly"), INVTEXT("好感: {0} (={1})"), INVTEXT("直接设定指定 NPC 好感度"));
		AddEntry(TEXT("Summary_AffectionCond"), INVTEXT("Affection: {0} {1} {2}"), INVTEXT("Requires NPC affection check"), INVTEXT("好感: {0} {1} {2}"), INVTEXT("判定 NPC 好感度是否满足比较要求"));
		AddEntry(TEXT("Summary_SetNarrativeFlag"), INVTEXT("Flag: {0} = {1}"), INVTEXT("Sets a narrative flag"), INVTEXT("标记: {0} = {1}"), INVTEXT("设置叙事黑板布尔标记"));
		AddEntry(TEXT("Summary_ModifyNarrativeInt"), INVTEXT("Int: {0} ({1}{2})"), INVTEXT("Modifies a narrative integer"), INVTEXT("数值: {0} ({1}{2})"), INVTEXT("增减叙事黑板整型数值"));
		AddEntry(TEXT("Summary_SetNarrativeInt"), INVTEXT("Int: {0} = {1}"), INVTEXT("Sets a narrative integer directly"), INVTEXT("数值: {0} = {1}"), INVTEXT("直接设定叙事黑板整型数值"));
		AddEntry(TEXT("Summary_HasNarrativeFlag"), INVTEXT("Has Flag: {0}"), INVTEXT("Checks a narrative flag"), INVTEXT("拥有标记: {0}"), INVTEXT("判定叙事黑板布尔标记是否存在"));
		AddEntry(TEXT("Summary_NarrativeInt"), INVTEXT("Int: {0} {1} {2}"), INVTEXT("Compares a narrative integer"), INVTEXT("数值: {0} {1} {2}"), INVTEXT("判定叙事黑板整型数值是否满足比较要求"));
		AddEntry(TEXT("Summary_OpenShop"), INVTEXT("Open Shop: {0}"), INVTEXT("Opens a shop interface"), INVTEXT("打开商店: {0}"), INVTEXT("打开交互对象的商店界面"));
		AddEntry(TEXT("Summary_PrintLog"), INVTEXT("Log: {0}"), INVTEXT("Prints a debug message"), INVTEXT("打印: {0}"), INVTEXT("打印调试日志消息"));

		// Actions & Menus
		AddEntry(TEXT("Menu_AddDialogueNode"), INVTEXT("Add Dialogue Node"), INVTEXT("Adds a dialogue node to graph"), INVTEXT("添加对话节点"), INVTEXT("向叙事图中添加对话节点"));
		AddEntry(TEXT("Menu_AddQuestStage"), INVTEXT("Add Quest Stage"), INVTEXT("Adds a quest stage to graph"), INVTEXT("添加任务阶段"), INVTEXT("向任务图中添加阶段节点"));
		AddEntry(TEXT("Menu_NarrativeCat"), INVTEXT("Narrative"), INVTEXT("Narrative & Quest schema actions"), INVTEXT("叙事与任务"), INVTEXT("叙事与任务节点动作分类"));
		AddEntry(TEXT("Menu_WorkflowCat"), INVTEXT("Workflow"), INVTEXT("Graph workflow operations"), INVTEXT("节点流程"), INVTEXT("图表节点流程操作分类"));
		AddEntry(TEXT("Menu_SetDefaultEntry"), INVTEXT("Set as Default Entry"), INVTEXT("Marks this dialogue node as the root entry point"), INVTEXT("设为默认入口"), INVTEXT("将此对话节点标记为整个对话的起始入口"));
		AddEntry(TEXT("Menu_SetInitialStage"), INVTEXT("Set as Initial Stage"), INVTEXT("Marks this quest stage as the initial active stage"), INVTEXT("设为初始阶段"), INVTEXT("将此任务阶段标记为初始激活阶段"));
		AddEntry(TEXT("Menu_AddOptionAction"), INVTEXT("Add Option Pin"), INVTEXT("Adds a new choice option and output pin to this dialogue node"), INVTEXT("添加选项引脚"), INVTEXT("为该对话节点添加新的玩家选项输出引脚"));
		AddEntry(TEXT("Menu_AddTransitionAction"), INVTEXT("Add Transition Pin"), INVTEXT("Adds a new transition branch and output pin to this quest stage"), INVTEXT("添加分支引脚"), INVTEXT("为该任务阶段添加新的分支流转输出引脚"));
		AddEntry(TEXT("Menu_RemoveOptionPin"), INVTEXT("Remove Option Pin"), INVTEXT("Removes this option pin and associated option data"), INVTEXT("移除选项引脚"), INVTEXT("移除选中的选项分支引脚及对应数据"));
		AddEntry(TEXT("Menu_RemoveTransitionPin"), INVTEXT("Remove Transition Pin"), INVTEXT("Removes this transition pin and associated branch data"), INVTEXT("移除分支引脚"), INVTEXT("移除选中的流转分支引脚及对应数据"));

		// Toolbar
		AddEntry(TEXT("Toolbar_Language"), INVTEXT("Language"), INVTEXT("Select editor display language"), INVTEXT("语言"), INVTEXT("切换图编辑器显示语言"));
		AddEntry(TEXT("Toolbar_LangFollow"), INVTEXT("Follow Unreal Editor"), INVTEXT("Follow Unreal Editor culture setting"), INVTEXT("跟随编辑器"), INVTEXT("跟随当前虚幻编辑器界面语言设置"));
		AddEntry(TEXT("Toolbar_LangEn"), INVTEXT("English"), INVTEXT("Display in English"), INVTEXT("English (英文)"), INVTEXT("图编辑器界面强制显示为纯英文"));
		AddEntry(TEXT("Toolbar_LangZh"), INVTEXT("Simplified Chinese"), INVTEXT("Display in Simplified Chinese"), INVTEXT("简体中文 (Chinese)"), INVTEXT("图编辑器界面强制显示为简体中文"));

		// ==========================================
		// Details Panel Properties & Tooltips
		// ==========================================

		// Node Core Properties
		AddEntry(TEXT("Prop_bDefaultEntry"), INVTEXT("Is Default Entry / Initial Stage"), INVTEXT("Whether this node is the default entry point of the dialogue or initial stage of the quest (only one allowed per asset)."), INVTEXT("默认入口 / 初始阶段"), INVTEXT("勾选后该节点作为对话的默认起始入口或任务的初始激活阶段（同一个资产内仅允许一个）"));
		AddEntry(TEXT("Prop_DialogueNodeID"), INVTEXT("Dialogue Node ID"), INVTEXT("Unique identifier for this dialogue node in the graph."), INVTEXT("对话节点 ID"), INVTEXT("该对话节点在图表中的唯一标识符"));
		AddEntry(TEXT("Prop_NPCDef"), INVTEXT("Speaker / Target NPC"), INVTEXT("NPC Definition DataAsset. Determines speaker in dialogue or interaction target in quest."), INVTEXT("说话者 / 目标 NPC"), INVTEXT("NPC 资产定义（DA驱动）。对话中代表讲述者，任务中代表当前阶段的交互目标 NPC"));
		AddEntry(TEXT("Prop_NPCActorDef"), INVTEXT("Speaker NPC"), INVTEXT("NPC Definition DataAsset for the speaking character."), INVTEXT("说话者 NPC"), INVTEXT("该节点说话者的 NPC 资产定义（DA驱动）"));
		AddEntry(TEXT("Prop_DialogueText"), INVTEXT("Speech Lines"), INVTEXT("Dialogue text spoken by the NPC at this node."), INVTEXT("台词内容"), INVTEXT("当前对话节点 NPC 所述的台词文本"));
		AddEntry(TEXT("Prop_bAutoSkip"), INVTEXT("Auto Skip"), INVTEXT("If true, silently executes on-enter actions without displaying dialogue UI to the player."), INVTEXT("自动跳过"), INVTEXT("勾选后该对话节点将静默快速执行进入动作，不弹出玩家界面"));
		AddEntry(TEXT("Prop_DialogueOnEnterActions"), INVTEXT("On Enter Actions"), INVTEXT("Actions executed immediately when entering this dialogue node."), INVTEXT("进入触发动作"), INVTEXT("进入该对话节点时立即执行的动作列表"));
		AddEntry(TEXT("Prop_OnEnterActions"), INVTEXT("On Enter Actions"), INVTEXT("Actions executed immediately when entering this node or stage."), INVTEXT("进入触发动作"), INVTEXT("进入该节点或阶段时立即执行的动作列表"));
		AddEntry(TEXT("Prop_bMarkAssetAsPlayed"), INVTEXT("Mark Asset As Played"), INVTEXT("If true, marks this dialogue asset as completed once this node is reached."), INVTEXT("标记对话已完成"), INVTEXT("到达此节点后，是否将整个对话资产标记为已播放过"));
		AddEntry(TEXT("Prop_DialogueOptions"), INVTEXT("Dialogue Options"), INVTEXT("Interactive branching choice options available to the player."), INVTEXT("玩家选项分支"), INVTEXT("供玩家交互选择的分支选项列表"));
		AddEntry(TEXT("Prop_Options"), INVTEXT("Options"), INVTEXT("Player choice options for this dialogue node."), INVTEXT("玩家选项分支"), INVTEXT("供玩家交互选择的分支选项列表"));
		AddEntry(TEXT("Prop_StageIdentifier"), INVTEXT("Stage Alias"), INVTEXT("Optional short alias for the stage (e.g. GatherOre). If empty, auto-numbered as Node1, Node2, etc."), INVTEXT("阶段别名"), INVTEXT("阶段简短别名（可选，如 GatherOre）。留空时系统将按流程顺序自动编号命名为 Node1、Node2 等"));
		AddEntry(TEXT("Prop_QuestStageTag"), INVTEXT("Quest Stage Tag"), INVTEXT("GameplayTag uniquely identifying this quest stage. Automatically generated by the system."), INVTEXT("任务阶段标签"), INVTEXT("该阶段的 GameplayTag（只读显示，由系统根据任务类型、任务名与别名全自动计算并注册）"));
		AddEntry(TEXT("Prop_StageTag"), INVTEXT("Stage Tag"), INVTEXT("GameplayTag uniquely identifying this quest stage."), INVTEXT("阶段标签"), INVTEXT("标识该任务阶段的唯一 GameplayTag"));
		AddEntry(TEXT("Prop_QuestStateIfReached"), INVTEXT("Quest State On Reach"), INVTEXT("Quest state applied when this stage is reached (Active, Succeeded, Failed)."), INVTEXT("到达后任务状态"), INVTEXT("当到达该阶段时任务所处的状态（Active=进行中，Succeeded=任务顺利完成，Failed=任务判定失败）"));
		AddEntry(TEXT("Prop_StateIfReached"), INVTEXT("Quest State On Reach"), INVTEXT("Quest state applied when this stage is reached."), INVTEXT("到达后任务状态"), INVTEXT("到达此阶段时应用的任务状态"));
		AddEntry(TEXT("Prop_bAllowOutOfOrderSkipToStage"), INVTEXT("Allow Out-of-Order Skip"), INVTEXT("If true, triggering this stage's objectives early skips forward to this stage."), INVTEXT("允许跨阶段跳步"), INVTEXT("勾选后若玩家提前达成此阶段目标，可自动顺向跳步至本阶段"));
		AddEntry(TEXT("Prop_StageTargetNPC"), INVTEXT("Stage Target NPC"), INVTEXT("Target NPC Definition to interact with for this stage."), INVTEXT("阶段目标 NPC"), INVTEXT("该阶段需要寻找、交互或交付的目标 NPC 资产定义（DA驱动）"));
		AddEntry(TEXT("Prop_ShortDirective"), INVTEXT("Stage Directive"), INVTEXT("Short objective instruction displayed in player quest tracker."), INVTEXT("阶段目标说明"), INVTEXT("显示在玩家任务追踪栏中的阶段目标简短指示（例如：向村长复命）"));
		AddEntry(TEXT("Prop_StageJournalAddendum"), INVTEXT("Journal Addendum"), INVTEXT("Journal entry text appended when this stage begins."), INVTEXT("日志追加文本"), INVTEXT("当任务推进至该阶段时，追加到玩家任务日志中的背景说明文本"));
		AddEntry(TEXT("Prop_JournalAddendum"), INVTEXT("Journal Addendum"), INVTEXT("Journal entry text appended when this stage begins."), INVTEXT("日志追加文本"), INVTEXT("任务进入此阶段时追加到任务日志的说明文本"));
		AddEntry(TEXT("Prop_StageCompletedJournalAddendum"), INVTEXT("Completed Journal Addendum"), INVTEXT("Journal entry text recorded when this stage is finished."), INVTEXT("完成时日志文本"), INVTEXT("当此阶段顺利完成时，追加或替换到任务日志中的总结文本"));
		AddEntry(TEXT("Prop_CompletedJournalAddendum"), INVTEXT("Completed Journal Addendum"), INVTEXT("Journal entry text recorded when this stage is finished."), INVTEXT("完成时日志文本"), INVTEXT("此阶段完成时追加或替换到任务日志的总结文本"));
		AddEntry(TEXT("Prop_bReplaceStartTextWithCompletedText"), INVTEXT("Replace Start Text"), INVTEXT("If true, completed text replaces the starting journal text; otherwise it appends."), INVTEXT("替换起始文本"), INVTEXT("勾选后完成文本将直接替换阶段起始日志文本；不勾选则在下方追加"));
		AddEntry(TEXT("Prop_QuestOnEnterActions"), INVTEXT("Stage Enter Actions"), INVTEXT("Actions executed immediately when entering this quest stage."), INVTEXT("阶段进入动作"), INVTEXT("任务进入该阶段时立即执行的动作列表"));
		AddEntry(TEXT("Prop_QuestObjectives"), INVTEXT("Quest Objectives"), INVTEXT("Objectives that must be completed to satisfy this stage."), INVTEXT("阶段任务目标"), INVTEXT("此阶段内需要达成的具体子任务目标列表"));
		AddEntry(TEXT("Prop_Objectives"), INVTEXT("Objectives"), INVTEXT("Objectives required by this quest stage."), INVTEXT("阶段任务目标"), INVTEXT("此阶段内需要达成的具体子任务目标列表"));
		AddEntry(TEXT("Prop_QuestTransitions"), INVTEXT("Quest Transitions"), INVTEXT("Transition branches evaluated to move to subsequent stages."), INVTEXT("阶段流转分支"), INVTEXT("离开该阶段时的流转分支条件与目标阶段列表"));
		AddEntry(TEXT("Prop_Transitions"), INVTEXT("Transitions"), INVTEXT("Transition branches leaving this quest stage."), INVTEXT("阶段流转分支"), INVTEXT("离开该阶段时的流转分支列表"));
		AddEntry(TEXT("Prop_QuestFailureConditions"), INVTEXT("Failure Conditions"), INVTEXT("If any condition is met, this stage fails immediately."), INVTEXT("阶段失败条件"), INVTEXT("若满足其中任一条件，该阶段立即判定失败"));
		AddEntry(TEXT("Prop_FailureConditions"), INVTEXT("Failure Conditions"), INVTEXT("If any condition is met, this stage fails immediately."), INVTEXT("阶段失败条件"), INVTEXT("若满足其中任一条件，该阶段立即判定失败"));
		AddEntry(TEXT("Prop_TimeLimit"), INVTEXT("Time Limit (s)"), INVTEXT("Optional countdown timer in seconds for this stage. 0 indicates no limit."), INVTEXT("阶段限时 (秒)"), INVTEXT("该阶段的可选限时秒数。为 0 时表示无时间限制"));
		AddEntry(TEXT("Prop_TimeoutStageTag"), INVTEXT("Timeout Target Stage"), INVTEXT("Stage tag transitioned to when the stage timer expires."), INVTEXT("超时目标阶段"), INVTEXT("阶段倒计时耗尽后跳转的目标阶段标签（留空则直接失败）"));
		AddEntry(TEXT("Prop_bQuestSearchArea"), INVTEXT("Search Area On Map"), INVTEXT("If true, displays a circular search area radius on the world map."), INVTEXT("显示地图探索区域"), INVTEXT("是否在世界地图上以圆形搜寻区域形式显示追踪范围"));
		AddEntry(TEXT("Prop_bIsSearchArea"), INVTEXT("Search Area On Map"), INVTEXT("If true, displays a circular search area radius on the world map."), INVTEXT("显示地图探索区域"), INVTEXT("是否在世界地图上以圆形搜寻区域形式显示追踪范围"));
		AddEntry(TEXT("Prop_QuestPOILocations"), INVTEXT("POI Locations"), INVTEXT("World coordinates marked on map for quest tracking."), INVTEXT("地图追踪坐标列表"), INVTEXT("在世界地图上显示的目标指引世界坐标列表"));
		AddEntry(TEXT("Prop_POILocations"), INVTEXT("POI Locations"), INVTEXT("World coordinates marked on map for quest tracking."), INVTEXT("地图追踪坐标列表"), INVTEXT("在世界地图上显示的目标指引世界坐标列表"));
		AddEntry(TEXT("Prop_QuestPOINPCs"), INVTEXT("POI NPCs"), INVTEXT("NPCs tracked on the map for this quest stage."), INVTEXT("地图追踪目标 NPC"), INVTEXT("在世界地图上高亮追踪的目标 NPC 列表（DA驱动）"));
		AddEntry(TEXT("Prop_POINPCs"), INVTEXT("POI NPCs"), INVTEXT("NPCs tracked on the map for this quest stage."), INVTEXT("地图追踪目标 NPC"), INVTEXT("在世界地图上高亮追踪的目标 NPC 列表（DA驱动）"));

		// Dialogue Option Struct Properties
		AddEntry(TEXT("Prop_OptionText"), INVTEXT("Option Text"), INVTEXT("Text displayed on the player's dialog choice button."), INVTEXT("选项文本"), INVTEXT("显示在玩家对话界面的分支选项按钮文本"));
		AddEntry(TEXT("Prop_RelatedQuestAsset"), INVTEXT("Related Quest"), INVTEXT("Optional quest asset associated with this choice (displays quest icon in UI)."), INVTEXT("关联任务"), INVTEXT("此选项关联的任务资产（可选，DA驱动）。设置后将在选项前展示任务图标与意图"));
		AddEntry(TEXT("Prop_ShowConditions"), INVTEXT("Show Conditions"), INVTEXT("All conditions must evaluate to true for this option to appear."), INVTEXT("显示前提条件"), INVTEXT("必须满足列表中的所有条件，该选项才会对玩家显示"));
		AddEntry(TEXT("Prop_EnableConditions"), INVTEXT("Enable Conditions"), INVTEXT("All conditions must evaluate to true for this option to be selectable."), INVTEXT("启用条件"), INVTEXT("必须满足列表中的所有条件，该选项才可点击（否则锁定置灰）"));
		AddEntry(TEXT("Prop_LockedReasonText"), INVTEXT("Locked Reason"), INVTEXT("Explanation shown when this option is locked."), INVTEXT("锁定提示文本"), INVTEXT("选项因启用条件未满足被锁定时显示的提示文本"));
		AddEntry(TEXT("Prop_bTrackReadState"), INVTEXT("Track Read State"), INVTEXT("Whether to record when this option has been selected."), INVTEXT("记录已读状态"), INVTEXT("是否在玩家选择后将此选项记录为已读"));
		AddEntry(TEXT("Prop_OnSelectActions"), INVTEXT("On Select Actions"), INVTEXT("Actions executed immediately when the player selects this option."), INVTEXT("选中触发动作"), INVTEXT("玩家点击选择该选项后立即执行的动作列表"));
		AddEntry(TEXT("Prop_NextNodeID"), INVTEXT("Next Node ID"), INVTEXT("Target dialogue node ID to transition to upon selecting this option."), INVTEXT("目标节点 ID"), INVTEXT("选择该选项后流转的目标对话节点标识符"));

		// Quest Transition Struct Properties
		AddEntry(TEXT("Prop_TargetStageTag"), INVTEXT("Target Stage Tag"), INVTEXT("Target stage GameplayTag to advance to when conditions are met."), INVTEXT("目标阶段标签"), INVTEXT("满足条件时流转推进的目标任务阶段 GameplayTag"));
		AddEntry(TEXT("Prop_Conditions"), INVTEXT("Conditions"), INVTEXT("All conditions that must be fulfilled."), INVTEXT("前提条件"), INVTEXT("必须全部满足的前提条件列表"));

		// Quest Asset Root Properties
		AddEntry(TEXT("Prop_QuestLineType"), INVTEXT("Quest Line Type"), INVTEXT("Main story or side quest category used to construct hierarchical GameplayTag."), INVTEXT("任务线类型"), INVTEXT("主线任务 (Main) 或支线任务 (Side)，用于自动构建分层 GameplayTag"));
		AddEntry(TEXT("Prop_QuestIdentifier"), INVTEXT("Quest Identifier"), INVTEXT("Unique custom identifier for this quest (e.g. RepairForge)."), INVTEXT("任务标识名"), INVTEXT("任务自定义唯一标识名（如 RepairForge），与任务线拼接成规范标签"));
		AddEntry(TEXT("Prop_QuestTag"), INVTEXT("Resolved Quest Tag"), INVTEXT("Full GameplayTag automatically constructed for this quest."), INVTEXT("完整任务标签"), INVTEXT("根据任务线与标识名全自动生成的最终完整 GameplayTag"));
		AddEntry(TEXT("Prop_QuestName"), INVTEXT("Quest Name"), INVTEXT("Title of the quest displayed in the quest journal and tracker."), INVTEXT("任务名称"), INVTEXT("显示在任务日志和追踪界面中的任务标题"));
		AddEntry(TEXT("Prop_BaseDescription"), INVTEXT("Base Description"), INVTEXT("Initial overview and lore background describing the quest."), INVTEXT("任务背景描述"), INVTEXT("介绍任务背景故事与起因的详细概述文本"));
		AddEntry(TEXT("Prop_QuestGiverNPC"), INVTEXT("Quest Giver NPC"), INVTEXT("NPC Definition that initiates or offers this quest."), INVTEXT("任务委托人 (发布 NPC)"), INVTEXT("发布并接取此任务的 NPC 资产定义（DA驱动）"));
		AddEntry(TEXT("Prop_QuestTurnInNPC"), INVTEXT("Quest Turn-In NPC"), INVTEXT("NPC Definition where the completed quest is submitted."), INVTEXT("任务交付人 (复命 NPC)"), INVTEXT("任务全部目标达成后进行交付复命的 NPC 资产定义（DA驱动）"));
		AddEntry(TEXT("Prop_PrerequisiteQuests"), INVTEXT("Prerequisite Quests"), INVTEXT("Quests that must be completed before accepting this quest."), INVTEXT("前置任务列表"), INVTEXT("接取本任务前必须已完成的前置任务资产列表（DA驱动）"));
		AddEntry(TEXT("Prop_ItemRewards"), INVTEXT("Item Rewards"), INVTEXT("Items granted to the player upon successful completion."), INVTEXT("完成物品奖励"), INVTEXT("任务顺利完成时发放给玩家背包的物品奖励列表（DA驱动）"));
		AddEntry(TEXT("Prop_Icon"), INVTEXT("Icon"), INVTEXT("Custom texture icon representing this asset in graphs and UI."), INVTEXT("专属图标"), INVTEXT("用于在节点图表胶囊与界面中直观标识的图标贴图"));
		AddEntry(TEXT("Prop_Portrait"), INVTEXT("Portrait"), INVTEXT("Full or half-body portrait texture for dialogue UI."), INVTEXT("角色立绘"), INVTEXT("用于对话界面展示的角色立绘或半身像贴图"));
		AddEntry(TEXT("Prop_NPCTag"), INVTEXT("NPC Tag"), INVTEXT("Primary GameplayTag identifying this NPC."), INVTEXT("NPC 标签"), INVTEXT("用于网络同步、黑板索引与好感度关联的 NPC 主标签"));
		AddEntry(TEXT("Prop_DisplayName"), INVTEXT("Display Name"), INVTEXT("Localized display name shown in UI."), INVTEXT("显示名称"), INVTEXT("在界面与对话框中展示的本地化名称"));
		AddEntry(TEXT("Prop_Description"), INVTEXT("Description"), INVTEXT("Design description or notes."), INVTEXT("描述说明"), INVTEXT("简要设定描述或策划备注"));
		AddEntry(TEXT("Prop_InitialStageTag"), INVTEXT("Initial Stage Tag"), INVTEXT("Stage tag initially activated when this quest begins."), INVTEXT("初始激活阶段"), INVTEXT("首次接取该任务时首先跳转并激活的阶段标签"));
		AddEntry(TEXT("Prop_GlobalTransitions"), INVTEXT("Global Transitions"), INVTEXT("Narrative transitions evaluated globally across all stages."), INVTEXT("全局流转分支"), INVTEXT("独立于具体阶段的全局叙事流转规则，满足时可快速跳转阶段"));
		AddEntry(TEXT("Prop_GlobalFailureConditions"), INVTEXT("Global Failure Conditions"), INVTEXT("Conditions that cause instant quest failure if fulfilled."), INVTEXT("全局失败条件"), INVTEXT("若满足其中任一条件，无论当前处于哪个阶段，任务立即宣告失败"));
		AddEntry(TEXT("Prop_Stages"), INVTEXT("Stages"), INVTEXT("All stages defined in this quest graph."), INVTEXT("任务阶段映射"), INVTEXT("此任务图中所有阶段定义的数据映射表"));

		// Dialogue Asset Root Properties
		AddEntry(TEXT("Prop_DialogueType"), INVTEXT("Dialogue Type"), INVTEXT("Categorical usage of this dialogue (Daily, Quest, Function)."), INVTEXT("对话用途分类"), INVTEXT("当前对话的业务分类（日常/任务/功能），用于规范命名和管理"));
		AddEntry(TEXT("Prop_DialogueIdentifier"), INVTEXT("Dialogue Identifier"), INVTEXT("Custom unique identifier used to construct dialogue GameplayTag."), INVTEXT("对话标识名"), INVTEXT("自定义对话标识名称，与分类拼接生成完整 GameplayTag"));
		AddEntry(TEXT("Prop_DialogueTag"), INVTEXT("Resolved Dialogue Tag"), INVTEXT("Full GameplayTag preview for this dialogue."), INVTEXT("完整对话标签"), INVTEXT("最终拼接生成的完整 GameplayTag 预览"));
		AddEntry(TEXT("Prop_MemoryScope"), INVTEXT("Memory Scope"), INVTEXT("Dialogue history persistence scope (PerPlayer or SharedWorld)."), INVTEXT("记忆存储范围"), INVTEXT("该对话已读历史的记录范围（单玩家独立 / 全世界共享）"));
		AddEntry(TEXT("Prop_PresentationMode"), INVTEXT("Presentation Mode"), INVTEXT("UI presentation style: Blocking or Non-Blocking."), INVTEXT("呈现展现方式"), INVTEXT("对话交互形态（Blocking=锁定交互弹窗，Non-Blocking=底部字幕随行）"));
		AddEntry(TEXT("Prop_NonBlockingBreakDistance"), INVTEXT("Break Distance (cm)"), INVTEXT("Distance from speaker where non-blocking dialogue pauses."), INVTEXT("中断超出距离 (cm)"), INVTEXT("玩家远离说话 NPC 超过该距离后，非阻塞对话自动暂停"));
		AddEntry(TEXT("Prop_NonBlockingResumeDistance"), INVTEXT("Resume Distance (cm)"), INVTEXT("Distance to resume previously paused non-blocking dialogue."), INVTEXT("恢复重连距离 (cm)"), INVTEXT("玩家重新靠近 NPC 达到该距离内时，自动播放恢复台词并继续"));
		AddEntry(TEXT("Prop_NonBlockingAutoAdvanceDelay"), INVTEXT("Auto Advance Delay (s)"), INVTEXT("Seconds to display line before automatically advancing to next line."), INVTEXT("自动播放间隔 (秒)"), INVTEXT("无分支选项时单句台词驻留秒数，超时后自动播放下一句"));
		AddEntry(TEXT("Prop_NonBlockingMaxOptions"), INVTEXT("Max Options Count"), INVTEXT("Maximum visible options for non-blocking dialogue."), INVTEXT("最大可见选项数"), INVTEXT("非阻塞模式下最多同时显示的快捷按键选项数量"));
		AddEntry(TEXT("Prop_NonBlockingResumeText"), INVTEXT("Resume Speech Text"), INVTEXT("Line spoken when resuming after player returns."), INVTEXT("恢复接续台词"), INVTEXT("玩家离开后重新返回时 NPC 所述的接续台词"));
		AddEntry(TEXT("Prop_Priority"), INVTEXT("Schedule Priority"), INVTEXT("Evaluation priority for dialogue scheduling. Higher values win."), INVTEXT("调度优先级"), INVTEXT("多个对话同时满足触发条件时的抢占优先级，数值越大越优先"));
		AddEntry(TEXT("Prop_bPlayOnce"), INVTEXT("Play Once Only"), INVTEXT("If true, this dialogue will never trigger again for this NPC once played."), INVTEXT("仅播放一次"), INVTEXT("勾选后该对话被触发播放一次后将永久移出候选池"));
		AddEntry(TEXT("Prop_bEnableOptionReadState"), INVTEXT("Enable Option Read State"), INVTEXT("If false, disables option read tracking across this entire dialogue."), INVTEXT("启用选项已读状态"), INVTEXT("是否为本对话的所有选项启用已读变色功能；取消勾选则全局不记录已读"));
		AddEntry(TEXT("Prop_StartNodeID"), INVTEXT("Default Entry Node ID"), INVTEXT("Root starting dialogue node for this asset."), INVTEXT("默认起始节点 ID"), INVTEXT("本对话资产进入时的默认根起始节点"));
		AddEntry(TEXT("Prop_AvailabilityConditions"), INVTEXT("Availability Conditions"), INVTEXT("Conditions required for this dialogue to be available as a choice."), INVTEXT("接取准入条件"), INVTEXT("使此对话作为选项可用所必需满足的前提条件列表"));
		AddEntry(TEXT("Prop_bRandomizeStartNode"), INVTEXT("Randomize Start Node"), INVTEXT("If true, randomly selects an entry node from candidates pool."), INVTEXT("启用随机起始节点"), INVTEXT("勾选后将从随机起始节点候选池中随机抽取一个作为 StartNode"));
		AddEntry(TEXT("Prop_RandomStartNodeIDs"), INVTEXT("Random Start Node IDs"), INVTEXT("Candidate node IDs to randomly pick from when randomized start is enabled."), INVTEXT("随机起始节点候选池"), INVTEXT("启用随机入口后，从中随机抽取一个起始节点的 ID 列表"));
		AddEntry(TEXT("Prop_ConditionalStartNodes"), INVTEXT("Conditional Start Nodes"), INVTEXT("Dynamic entry points evaluated in order, using first whose conditions pass."), INVTEXT("动态条件入口列表"), INVTEXT("按顺序评估条件，使用首个全部条件均满足的入口点"));
		AddEntry(TEXT("Prop_GraphNodes"), INVTEXT("Graph Nodes"), INVTEXT("Internal mapping of all nodes in this asset."), INVTEXT("图表节点映射"), INVTEXT("当前资产中所有图表节点的内部数据映射表"));

		// Action & Condition Struct Properties
		AddEntry(TEXT("Prop_ItemDef"), INVTEXT("Item Definition"), INVTEXT("Item Definition DataAsset (DA-driven)."), INVTEXT("物品定义资产"), INVTEXT("物品定义资产（DA驱动）。推荐优先配置，底层自动关联对应 ItemTag"));
		AddEntry(TEXT("Prop_Quantity"), INVTEXT("Quantity"), INVTEXT("Quantity of items to grant or evaluate."), INVTEXT("数量"), INVTEXT("发放或判定的物品数量"));
		AddEntry(TEXT("Prop_Count"), INVTEXT("Count"), INVTEXT("Number of items to give, remove or check."), INVTEXT("数量"), INVTEXT("发放、扣除或判定的物品数量"));
		AddEntry(TEXT("Prop_Amount"), INVTEXT("Amount"), INVTEXT("Numeric value or currency amount to adjust."), INVTEXT("数值 / 金额"), INVTEXT("变动的数值或货币金额"));
		AddEntry(TEXT("Prop_Target"), INVTEXT("Inventory Target"), INVTEXT("Target inventory (Player or NPC)."), INVTEXT("目标背包"), INVTEXT("目标背包持有者（玩家 Player 或 NPC）"));
		AddEntry(TEXT("Prop_FailurePolicy"), INVTEXT("Failure Policy"), INVTEXT("Handling behavior if this action fails to execute."), INVTEXT("失败策略"), INVTEXT("若该动作执行失败时的处置策略（跳过继续或中止批次）"));
		AddEntry(TEXT("Prop_bInverseCondition"), INVTEXT("Inverse Condition"), INVTEXT("If true, inverts the evaluation result of this condition."), INVTEXT("反转条件结果"), INVTEXT("勾选后将反转判断结果（即满足时判定为假，不满足时为真）"));
		AddEntry(TEXT("Prop_QuestAsset"), INVTEXT("Quest Asset"), INVTEXT("Quest Asset targeted by this operation."), INVTEXT("目标任务资产"), INVTEXT("此操作或条件关联的目标任务数据资产"));
		AddEntry(TEXT("Prop_bIsGlobalQuest"), INVTEXT("Is Global Quest"), INVTEXT("If true, operates on WorldQuestComponent instead of PlayerQuestComponent."), INVTEXT("是否世界全局任务"), INVTEXT("勾选后将作用于世界全局任务组件，而非单个玩家任务组件"));
		AddEntry(TEXT("Prop_NewStageTag"), INVTEXT("New Stage Tag"), INVTEXT("Target stage tag to advance to."), INVTEXT("新阶段标签"), INVTEXT("强制流转推进的目标阶段 GameplayTag"));
		AddEntry(TEXT("Prop_RequiredValue"), INVTEXT("Required Value"), INVTEXT("Threshold value for comparison."), INVTEXT("要求阈值"), INVTEXT("用于比较判定的好感度或目标数值"));
		AddEntry(TEXT("Prop_CompareOp"), INVTEXT("Compare Operator"), INVTEXT("Comparison operator (==, !=, >, >=, <, <=)."), INVTEXT("比较运算符"), INVTEXT("数值比较运算符（等于、大于、小于等）"));
		AddEntry(TEXT("Prop_NewValue"), INVTEXT("New Value"), INVTEXT("New relationship value to set directly."), INVTEXT("设定好感数值"), INVTEXT("直接覆写设定的好感度数值"));
		AddEntry(TEXT("Prop_Value"), INVTEXT("Value"), INVTEXT("Integer value to assign directly."), INVTEXT("设定数值"), INVTEXT("直接赋给叙事黑板变量的整型数值"));
		AddEntry(TEXT("Prop_RequiredCount"), INVTEXT("Required Count"), INVTEXT("Required item count in inventory."), INVTEXT("要求持有数量"), INVTEXT("背包中至少需要持有的物品数量"));
		AddEntry(TEXT("Prop_RequiredAmount"), INVTEXT("Required Amount"), INVTEXT("Required currency amount in inventory."), INVTEXT("要求持有金额"), INVTEXT("背包中至少需要持有的货币金额"));
		AddEntry(TEXT("Prop_Scope"), INVTEXT("Scope"), INVTEXT("Evaluation scope (Personal or World)."), INVTEXT("作用域"), INVTEXT("数据或任务的判定范围（个人还是世界全局）"));
		AddEntry(TEXT("Prop_MessageToPrint"), INVTEXT("Message"), INVTEXT("Debug message to print on screen."), INVTEXT("打印消息文本"), INVTEXT("在屏幕或控制台打印的调试消息文本"));
		AddEntry(TEXT("Prop_TextColor"), INVTEXT("Text Color"), INVTEXT("Color of screen debug message."), INVTEXT("文本颜色"), INVTEXT("调试文本显示颜色"));
		AddEntry(TEXT("Prop_Duration"), INVTEXT("Duration (s)"), INVTEXT("Display duration of debug message in seconds."), INVTEXT("显示时长 (秒)"), INVTEXT("调试文本在屏幕上的停留秒数"));
		AddEntry(TEXT("Prop_bCloseDialogueBeforeOpening"), INVTEXT("Close Dialogue Before Opening"), INVTEXT("Closes the current dialogue UI before opening the shop."), INVTEXT("打开前关闭对话"), INVTEXT("勾选后将在打开商店界面前先关闭当前对话界面"));
		AddEntry(TEXT("Prop_bRequireShopComponent"), INVTEXT("Require Shop Component"), INVTEXT("Fails the action if no shop component is found on the target."), INVTEXT("要求存在商店组件"), INVTEXT("勾选后若目标对象上找不到商店组件，该动作将返回失败"));
		AddEntry(TEXT("Prop_ShopComponentName"), INVTEXT("Shop Component Name"), INVTEXT("Optional component name when multiple shop components exist."), INVTEXT("商店组件名称"), INVTEXT("可选指定要打开的商店组件名（留空使用默认商店组件）"));
		AddEntry(TEXT("Prop_bCheckUnstarted"), INVTEXT("Check Unstarted"), INVTEXT("Passes when the quest has not been started yet."), INVTEXT("检查未接取"), INVTEXT("勾选后专门判定该任务是否尚未接取"));
		AddEntry(TEXT("Prop_bCheckEnded"), INVTEXT("Check Ended"), INVTEXT("Passes when the quest has ended (Succeeded or Failed)."), INVTEXT("检查已结束"), INVTEXT("勾选后判定该任务是否已结束（成功或失败均算）"));
		AddEntry(TEXT("Prop_RequiredState"), INVTEXT("Required State"), INVTEXT("Required quest state (Active, Succeeded, Failed)."), INVTEXT("要求任务状态"), INVTEXT("判定任务必须处于的目标状态"));
		AddEntry(TEXT("Prop_bCheckSpecificStage"), INVTEXT("Check Specific Stage"), INVTEXT("Also verifies that the active quest is on a specific stage."), INVTEXT("检查特定阶段"), INVTEXT("勾选后还将校验进行中的任务是否正好处于指定阶段"));
		AddEntry(TEXT("Prop_RequiredStageTag"), INVTEXT("Required Stage Tag"), INVTEXT("Specific stage GameplayTag required when checking stage."), INVTEXT("要求阶段标签"), INVTEXT("校验任务当前所处阶段的目标 GameplayTag"));
		AddEntry(TEXT("Prop_TargetLocationTag"), INVTEXT("Target Location Tag"), INVTEXT("Target location GameplayTag to overlap with."), INVTEXT("目标地点标签"), INVTEXT("玩家需要抵达的目标地点 GameplayTag"));
		AddEntry(TEXT("Prop_TargetNPCDef"), INVTEXT("Target NPC Definition"), INVTEXT("Target NPC to interact with."), INVTEXT("目标 NPC 定义"), INVTEXT("需要寻找、交付或交互的目标 NPC 资产定义（DA驱动）"));
		AddEntry(TEXT("Prop_TargetItemDef"), INVTEXT("Target Item Definition"), INVTEXT("Target item to collect."), INVTEXT("目标物品定义"), INVTEXT("需要收集的目标物品资产定义（DA驱动）"));
		AddEntry(TEXT("Prop_TargetQuantity"), INVTEXT("Target Quantity"), INVTEXT("Target quantity required to complete objective."), INVTEXT("目标收集数量"), INVTEXT("达成任务目标所需的物品收集数量"));
		AddEntry(TEXT("Prop_TargetTag"), INVTEXT("Target Tag"), INVTEXT("Optional target GameplayTag filter for the event."), INVTEXT("目标标签"), INVTEXT("事件监听的可选目标实体/对象过滤标签"));
		AddEntry(TEXT("Prop_FlagTag"), INVTEXT("Flag Tag"), INVTEXT("GameplayTag identifier for this narrative flag."), INVTEXT("标记标签 (FlagTag)"), INVTEXT("叙事黑板布尔标记的 GameplayTag 标识"));
		AddEntry(TEXT("Prop_bValue"), INVTEXT("Flag Value"), INVTEXT("Boolean value to set for the narrative flag."), INVTEXT("设定布尔值"), INVTEXT("要赋给叙事标记的布尔值（true 或 false）"));
		AddEntry(TEXT("Prop_IntTag"), INVTEXT("Integer Tag"), INVTEXT("GameplayTag identifier for this narrative integer."), INVTEXT("整型标签 (IntTag)"), INVTEXT("叙事黑板整型变量的 GameplayTag 标识"));
		AddEntry(TEXT("Prop_Delta"), INVTEXT("Delta Amount"), INVTEXT("Integer delta to add (positive) or subtract (negative)."), INVTEXT("增减变动值"), INVTEXT("要增加（正数）或扣减（负数）的整型差值"));
		AddEntry(TEXT("Prop_EventTag"), INVTEXT("Event Tag"), INVTEXT("GameplayTag for the narrative event to listen for."), INVTEXT("事件标签 (EventTag)"), INVTEXT("监听触发的目标玩法事件 GameplayTag"));
		AddEntry(TEXT("Prop_VoiceSound"), INVTEXT("Voice Sound"), INVTEXT("Voice-over audio asset for this node."), INVTEXT("语音音频 (VoiceSound)"), INVTEXT("该节点触发时播放的语音资产（支持 3D/2D 音效）"));
		AddEntry(TEXT("Prop_SpeakerMontage"), INVTEXT("Speaker Montage"), INVTEXT("Animation montage played by speaker."), INVTEXT("说话者蒙太奇"), INVTEXT("该节点触发时说话者播放的蒙太奇动画"));
		AddEntry(TEXT("Prop_EmotionTag"), INVTEXT("Emotion Tag"), INVTEXT("Emotion or facial expression tag for speaker."), INVTEXT("情绪表情标签"), INVTEXT("说话者的情绪/表情标签（驱动面部表情或姿势）"));
		AddEntry(TEXT("Prop_ObjectiveDescription"), INVTEXT("Objective Description"), INVTEXT("Description of this quest objective."), INVTEXT("目标描述"), INVTEXT("该任务目标的文本描述"));
		AddEntry(TEXT("Prop_bIsOptional"), INVTEXT("Optional"), INVTEXT("Whether this objective is optional."), INVTEXT("可选目标"), INVTEXT("是否为可选任务目标（不影响主线完成）"));
		AddEntry(TEXT("Prop_bIsHidden"), INVTEXT("Hidden"), INVTEXT("Whether this objective is hidden until revealed."), INVTEXT("隐藏目标"), INVTEXT("是否在达成或揭示前对玩家隐藏"));
		AddEntry(TEXT("Prop_bRequireAllStageObjectivesComplete"), INVTEXT("Require All Stage Objectives"), INVTEXT("Whether all stage objectives must be completed."), INVTEXT("要求阶段目标全部完成"), INVTEXT("是否要求该阶段下的所有子目标全部达成"));

		// UFunction Buttons (CallInEditor)
		AddEntry(TEXT("Func_SyncAndRegisterDialogueTags"), INVTEXT("Register Dialogue Tags"), INVTEXT("Sync and register dialogue GameplayTags into DefaultGameplayTags.ini."), INVTEXT("同步/注册对话标签到项目"), INVTEXT("一键在当前项目中注册/同步本对话相关 GameplayTag 至 DefaultGameplayTags.ini"));
		AddEntry(TEXT("Func_SyncAndRegisterQuestTags"), INVTEXT("Register Quest Tags"), INVTEXT("Sync and register all quest GameplayTags into DefaultGameplayTags.ini."), INVTEXT("同步/注册任务标签到项目"), INVTEXT("一键在当前项目中注册/同步本任务所有 GameplayTag（包括主任务标签与阶段标签）至 DefaultGameplayTags.ini"));

		// UScriptStruct Types (Dropdown & Type Picker)
		AddEntry(TEXT("Struct_FSDQ_Action_PrintLog"), INVTEXT("Print Log (Debug)"), INVTEXT("Prints a debug message to screen or log."), INVTEXT("调试打印 (PrintLog)"), INVTEXT("在屏幕或控制台打印调试消息文本"));
		AddEntry(TEXT("Struct_FSDQ_Action_AddRelationship"), INVTEXT("Add Relationship"), INVTEXT("Modifies NPC relationship affection value."), INVTEXT("增减好感度 (AddRelationship)"), INVTEXT("增减指定 NPC 的好感度数值"));
		AddEntry(TEXT("Struct_FSDQ_Action_SetRelationship"), INVTEXT("Set Relationship"), INVTEXT("Directly sets NPC relationship affection value."), INVTEXT("设定好感度 (SetRelationship)"), INVTEXT("直接设定指定 NPC 的好感度绝对值"));
		AddEntry(TEXT("Struct_FSDQ_Action_GiveItem"), INVTEXT("Give Item"), INVTEXT("Grants items to target inventory."), INVTEXT("给予物品 (GiveItem)"), INVTEXT("向玩家或 NPC 背包发放指定物品与数量"));
		AddEntry(TEXT("Struct_FSDQ_Action_RemoveItem"), INVTEXT("Remove Item"), INVTEXT("Removes items from target inventory."), INVTEXT("扣除物品 (RemoveItem)"), INVTEXT("从玩家或 NPC 背包扣除指定物品与数量"));
		AddEntry(TEXT("Struct_FSDQ_Action_MoneyModifier"), INVTEXT("Modify Money"), INVTEXT("Adjusts player currency amount."), INVTEXT("增减金钱 (MoneyModifier)"), INVTEXT("调整玩家背包持有的货币金额"));
		AddEntry(TEXT("Struct_FSDQ_Action_StartQuest"), INVTEXT("Start Quest"), INVTEXT("Activates and begins specified quest."), INVTEXT("接取任务 (StartQuest)"), INVTEXT("自动接取并激活指定任务资产"));
		AddEntry(TEXT("Struct_FSDQ_Action_ChangeQuestStage"), INVTEXT("Change Quest Stage"), INVTEXT("Forces quest advancement to a new stage."), INVTEXT("推进任务阶段 (ChangeQuestStage)"), INVTEXT("将指定任务强制推进至新阶段"));
		AddEntry(TEXT("Struct_FSDQ_Action_OpenShop"), INVTEXT("Open Shop"), INVTEXT("Opens shop interface on interaction target."), INVTEXT("打开商店 (OpenShop)"), INVTEXT("在交互目标或 NPC 上呼出商店交易界面"));
		AddEntry(TEXT("Struct_FSDQ_Action_SetNarrativeFlag"), INVTEXT("Set Narrative Flag"), INVTEXT("Sets a narrative blackboard boolean flag."), INVTEXT("设置叙事标记 (SetNarrativeFlag)"), INVTEXT("在叙事黑板（个人或世界）中设置布尔标记"));
		AddEntry(TEXT("Struct_FSDQ_Action_ModifyNarrativeInt"), INVTEXT("Modify Narrative Int"), INVTEXT("Modifies a narrative blackboard integer value."), INVTEXT("修改叙事整型 (ModifyNarrativeInt)"), INVTEXT("在叙事黑板（个人或世界）中增减整型数值"));
		AddEntry(TEXT("Struct_FSDQ_Action_SetNarrativeInt"), INVTEXT("Set Narrative Int"), INVTEXT("Directly sets a narrative blackboard integer value."), INVTEXT("设定叙事整型 (SetNarrativeInt)"), INVTEXT("在叙事黑板（个人或世界）中直接设定整型绝对值"));
		AddEntry(TEXT("Struct_FSDQ_Condition_Relationship"), INVTEXT("Check Relationship"), INVTEXT("Checks if NPC affection meets threshold."), INVTEXT("好感度判定 (Relationship)"), INVTEXT("判定 NPC 好感度是否满足比较要求"));
		AddEntry(TEXT("Struct_FSDQ_Condition_StageObjectivesComplete"), INVTEXT("Stage Objectives Complete"), INVTEXT("Evaluates if all current stage objectives are complete."), INVTEXT("阶段目标已完成 (StageObjectivesComplete)"), INVTEXT("判定任务当前阶段所有目标是否均已达成"));
		AddEntry(TEXT("Struct_FSDQ_Condition_HasItem"), INVTEXT("Has Item"), INVTEXT("Checks if inventory contains required item count."), INVTEXT("拥有物品 (HasItem)"), INVTEXT("判定背包是否持有足够数量的指定物品"));
		AddEntry(TEXT("Struct_FSDQ_Condition_HasMoney"), INVTEXT("Has Money"), INVTEXT("Checks if inventory has required currency."), INVTEXT("拥有金钱 (HasMoney)"), INVTEXT("判定背包是否持有足够金额的货币"));
		AddEntry(TEXT("Struct_FSDQ_Condition_QuestState"), INVTEXT("Check Quest State"), INVTEXT("Evaluates state or stage of specified quest."), INVTEXT("任务状态判定 (QuestState)"), INVTEXT("判定指定任务是否处于未接取、进行中、特定阶段或已完成状态"));
		AddEntry(TEXT("Struct_FSDQ_Condition_HasNarrativeFlag"), INVTEXT("Has Narrative Flag"), INVTEXT("Checks if a narrative blackboard boolean flag is set."), INVTEXT("叙事标记判定 (HasNarrativeFlag)"), INVTEXT("判定叙事黑板中是否设置了指定布尔标记"));
		AddEntry(TEXT("Struct_FSDQ_Condition_NarrativeInt"), INVTEXT("Check Narrative Int"), INVTEXT("Checks a narrative blackboard integer value against a threshold."), INVTEXT("叙事数值判定 (NarrativeInt)"), INVTEXT("判定叙事黑板中的整型数值是否满足比较要求"));
		AddEntry(TEXT("Class_USDQ_NPCDefinition"), INVTEXT("NPC Definition"), INVTEXT("Data asset defining NPC identity, name, icon and portrait."), INVTEXT("NPC 资产定义"), INVTEXT("定义 NPC 身份标签、显示名、头像及立绘的数据资产"));

		// Enums Dropdown Options
		AddEntry(TEXT("Enum_ESDQ_QuestState_Unstarted"), INVTEXT("Unstarted"), INVTEXT("Quest has not been accepted"), INVTEXT("未开始"), INVTEXT("任务尚未接取"));
		AddEntry(TEXT("Enum_ESDQ_QuestState_Active"), INVTEXT("Active"), INVTEXT("Quest is in progress"), INVTEXT("进行中"), INVTEXT("任务正在进行中"));
		AddEntry(TEXT("Enum_ESDQ_QuestState_Succeeded"), INVTEXT("Succeeded"), INVTEXT("Quest completed successfully"), INVTEXT("已成功"), INVTEXT("任务已顺利达成目标"));
		AddEntry(TEXT("Enum_ESDQ_QuestState_Failed"), INVTEXT("Failed"), INVTEXT("Quest has failed"), INVTEXT("已失败"), INVTEXT("任务已判定失败"));

		AddEntry(TEXT("Enum_ESDQ_DialoguePresentationMode_Blocking"), INVTEXT("Blocking"), INVTEXT("Locks player movement and focuses on UI"), INVTEXT("阻塞交互窗口 (Blocking)"), INVTEXT("锁定玩家移动并弹出模态对话界面"));
		AddEntry(TEXT("Enum_ESDQ_DialoguePresentationMode_NonBlocking"), INVTEXT("Non-Blocking"), INVTEXT("Subtitles along bottom without locking controls"), INVTEXT("非阻塞底部字幕 (Non-Blocking)"), INVTEXT("底部字幕随行，玩家可自由移动"));

		AddEntry(TEXT("Enum_ESDQ_DialogueMemoryScope_PerPlayer"), INVTEXT("Per-Player"), INVTEXT("Persisted per player independently"), INVTEXT("单玩家独立 (PerPlayer)"), INVTEXT("每名玩家独立记录已读状态"));
		AddEntry(TEXT("Enum_ESDQ_DialogueMemoryScope_SharedWorld"), INVTEXT("Shared World"), INVTEXT("Shared across whole world"), INVTEXT("全世界共享 (SharedWorld)"), INVTEXT("全服务器世界共享已读状态"));

		AddEntry(TEXT("Enum_ESDQ_DialogueType_Daily"), INVTEXT("Daily Dialogue"), INVTEXT("Casual daily chat"), INVTEXT("日常对话 (Daily)"), INVTEXT("日常闲聊与普通交互"));
		AddEntry(TEXT("Enum_ESDQ_DialogueType_Quest"), INVTEXT("Quest Dialogue"), INVTEXT("Narrative mission dialogue"), INVTEXT("任务对话 (Quest)"), INVTEXT("任务剧情推进对话"));
		AddEntry(TEXT("Enum_ESDQ_DialogueType_Function"), INVTEXT("Function Dialogue"), INVTEXT("Shop, crafting or service dialogue"), INVTEXT("功能对话 (Function)"), INVTEXT("商店、锻造等功能服务交互"));

		AddEntry(TEXT("Enum_ESDQ_QuestLineType_Main"), INVTEXT("Main Quest"), INVTEXT("Main storyline quest"), INVTEXT("主线任务 (Main)"), INVTEXT("游戏主线叙事任务"));
		AddEntry(TEXT("Enum_ESDQ_QuestLineType_Side"), INVTEXT("Side Quest"), INVTEXT("Optional side branch quest"), INVTEXT("支线任务 (Side)"), INVTEXT("可选支线探索任务"));

		AddEntry(TEXT("Enum_ESDQ_CompareOp_EqualTo"), INVTEXT("Equal (==)"), INVTEXT("Value is equal"), INVTEXT("等于 (==)"), INVTEXT("数值等于"));
		AddEntry(TEXT("Enum_ESDQ_CompareOp_NotEqualTo"), INVTEXT("Not Equal (!=)"), INVTEXT("Value is not equal"), INVTEXT("不等于 (!=)"), INVTEXT("数值不等于"));
		AddEntry(TEXT("Enum_ESDQ_CompareOp_GreaterThan"), INVTEXT("Greater (>)"), INVTEXT("Value is greater than"), INVTEXT("大于 (>)"), INVTEXT("数值大于"));
		AddEntry(TEXT("Enum_ESDQ_CompareOp_GreaterThanOrEqualTo"), INVTEXT("Greater Or Equal (>=)"), INVTEXT("Value is greater or equal"), INVTEXT("大于等于 (>=)"), INVTEXT("数值大于等于"));
		AddEntry(TEXT("Enum_ESDQ_CompareOp_LessThan"), INVTEXT("Less (<)"), INVTEXT("Value is less than"), INVTEXT("小于 (<)"), INVTEXT("数值小于"));
		AddEntry(TEXT("Enum_ESDQ_CompareOp_LessThanOrEqualTo"), INVTEXT("Less Or Equal (<=)"), INVTEXT("Value is less or equal"), INVTEXT("小于等于 (<=)"), INVTEXT("数值小于等于"));

		AddEntry(TEXT("Enum_ESDQ_InventoryTarget_Player"), INVTEXT("Player (Interactor)"), INVTEXT("Operates on player inventory"), INVTEXT("玩家背包 (Player)"), INVTEXT("作用于当前交互玩家背包"));
		AddEntry(TEXT("Enum_ESDQ_InventoryTarget_NPC"), INVTEXT("NPC (Self)"), INVTEXT("Operates on NPC inventory"), INVTEXT("NPC 背包 (Self)"), INVTEXT("作用于当前交互 NPC 背包"));

		AddEntry(TEXT("Enum_ESDQ_ActionFailurePolicy_AbortBatch"), INVTEXT("Abort Batch"), INVTEXT("Stop entire batch if action fails"), INVTEXT("中止整批动作"), INVTEXT("若动作执行失败则终止后续所有动作"));
		AddEntry(TEXT("Enum_ESDQ_ActionFailurePolicy_SkipAndContinue"), INVTEXT("Skip And Continue"), INVTEXT("Skip failed action and continue remaining"), INVTEXT("跳过并继续执行"), INVTEXT("忽略失败动作并继续执行剩余动作"));

		AddEntry(TEXT("Enum_ESDQ_QuestScope_Personal"), INVTEXT("Personal Quest"), INVTEXT("Evaluated for local player"), INVTEXT("个人任务"), INVTEXT("作用于单个玩家的个人任务组件"));
		AddEntry(TEXT("Enum_ESDQ_QuestScope_World"), INVTEXT("World Quest"), INVTEXT("Evaluated across world server"), INVTEXT("世界全局任务"), INVTEXT("作用于全服务器的世界全局任务组件"));

		AddEntry(TEXT("Enum_ESDQ_ActionExecutionDomain_Authority"), INVTEXT("Server Authority"), INVTEXT("Executes on server authority only"), INVTEXT("服务端权威"), INVTEXT("仅在服务端权威环境下执行"));
		AddEntry(TEXT("Enum_ESDQ_ActionExecutionDomain_OwningClient"), INVTEXT("Owning Client"), INVTEXT("Executes on local owning client"), INVTEXT("所属客户端"), INVTEXT("在拥有该对象的本地客户端执行"));

		// Quest Objective Classes
		AddEntry(TEXT("Class_UQuestObjective_ReachLocation"), INVTEXT("Reach Location"), INVTEXT("Objective completed by reaching location volume"), INVTEXT("抵达指定地点 (Reach Location)"), INVTEXT("当玩家进入指定触发区域时完成的目标"));
		AddEntry(TEXT("Class_UQuestObjective_TalkToNPC"), INVTEXT("Talk To NPC"), INVTEXT("Objective completed by talking to NPC"), INVTEXT("与指定角色对话 (Talk To NPC)"), INVTEXT("当玩家与指定 NPC 对话完成后达成的目标"));
		AddEntry(TEXT("Class_UQuestObjective_CollectItem"), INVTEXT("Collect Item"), INVTEXT("Objective completed by gathering required items"), INVTEXT("收集指定物品 (Collect Item)"), INVTEXT("收集指定数量物品后达成的目标"));
		AddEntry(TEXT("Class_UQuestObjective_GameplayEvent"), INVTEXT("Gameplay Event"), INVTEXT("Objective completed by listening to gameplay events (e.g. kills, interactions)."), INVTEXT("游戏玩法事件 (Gameplay Event)"), INVTEXT("监听叙事通用游戏玩法事件（击杀、互动、制作等）达成目标"));

		// Scoped Details Panel Categories (applied ONLY to SDQ properties/functions, never to global UObjectCategory)
		AddEntry(TEXT("Cat_Flow"), INVTEXT("Flow"), INVTEXT("Graph execution flow"), INVTEXT("流程流转"), INVTEXT("节点出入与逻辑分支流程"));
		AddEntry(TEXT("Cat_Node"), INVTEXT("Node"), INVTEXT("Dialogue node settings"), INVTEXT("节点内容"), INVTEXT("对话节点基础配置"));
		AddEntry(TEXT("Cat_Dialogue"), INVTEXT("Dialogue"), INVTEXT("Dialogue configuration"), INVTEXT("对话内容"), INVTEXT("对话节点台词、说话人与进入动作"));
		AddEntry(TEXT("Cat_Quest"), INVTEXT("Quest"), INVTEXT("Quest stage configuration"), INVTEXT("任务阶段"), INVTEXT("任务阶段目标、状态、限时与流转"));
		AddEntry(TEXT("Cat_Option"), INVTEXT("Option"), INVTEXT("Branch option settings"), INVTEXT("分支选项"), INVTEXT("玩家选项分支文本与条件"));
		AddEntry(TEXT("Cat_Options"), INVTEXT("Options"), INVTEXT("Option behavior settings"), INVTEXT("选项设置"), INVTEXT("选项行为与已读状态设置"));
		AddEntry(TEXT("Cat_Inventory"), INVTEXT("Inventory"), INVTEXT("Inventory & item operations"), INVTEXT("背包与物品"), INVTEXT("物品、货币与背包交互"));
		AddEntry(TEXT("Cat_Relationship"), INVTEXT("Relationship"), INVTEXT("NPC relationship operations"), INVTEXT("好感度"), INVTEXT("NPC 好感度增减与判断"));
		AddEntry(TEXT("Cat_Narrative"), INVTEXT("Narrative"), INVTEXT("Narrative & quest journal entries"), INVTEXT("叙事与日志"), INVTEXT("任务背景与日志追加文本"));
		AddEntry(TEXT("Cat_Blackboard"), INVTEXT("Blackboard"), INVTEXT("Narrative blackboard variables"), INVTEXT("叙事黑板"), INVTEXT("叙事黑板变量与标志位"));
		AddEntry(TEXT("Cat_Presentation"), INVTEXT("Presentation"), INVTEXT("Audio and visual presentation"), INVTEXT("视听表现"), INVTEXT("台词语音、动作蒙太奇与表情演出"));
		AddEntry(TEXT("Cat_Presentation|Audio"), INVTEXT("Presentation|Audio"), INVTEXT("Dialogue voice and audio"), INVTEXT("视听表现|音频演出"), INVTEXT("台词语音与音效表现"));
		AddEntry(TEXT("Cat_Presentation|Animation"), INVTEXT("Presentation|Animation"), INVTEXT("Speaker montage and facial expression"), INVTEXT("视听表现|动画演出"), INVTEXT("角色蒙太奇动画与面部表情"));
		AddEntry(TEXT("Cat_Identity"), INVTEXT("Identity"), INVTEXT("Asset identifier & GameplayTag identity"), INVTEXT("身份与标识"), INVTEXT("任务线类型与 GameplayTag 标识"));
		AddEntry(TEXT("Cat_Characters"), INVTEXT("Characters"), INVTEXT("Associated NPCs"), INVTEXT("关联角色"), INVTEXT("委托人与交付人 NPC 资产定义"));
		AddEntry(TEXT("Cat_Prerequisites"), INVTEXT("Prerequisites"), INVTEXT("Prerequisite requirements"), INVTEXT("前置要求"), INVTEXT("接取前必须完成的前置任务"));
		AddEntry(TEXT("Cat_Rewards"), INVTEXT("Rewards"), INVTEXT("Quest completion rewards"), INVTEXT("任务奖励"), INVTEXT("任务顺利完成时的物品奖励"));
		AddEntry(TEXT("Cat_Reward"), INVTEXT("Rewards"), INVTEXT("Quest completion rewards"), INVTEXT("任务奖励"), INVTEXT("任务顺利完成时的物品奖励"));
		AddEntry(TEXT("Cat_Visual"), INVTEXT("Visual"), INVTEXT("Visual presentation assets"), INVTEXT("视觉表现"), INVTEXT("专属图标与界面呈现"));
		AddEntry(TEXT("Cat_Dialogue Info"), INVTEXT("Dialogue Info"), INVTEXT("Dialogue scheduling settings"), INVTEXT("对话调度"), INVTEXT("对话分类、展现模式与优先级"));
		AddEntry(TEXT("Cat_Dialogue Info|NonBlocking"), INVTEXT("Dialogue Info|Non-Blocking"), INVTEXT("Non-blocking dialogue settings"), INVTEXT("对话调度|非阻塞对话"), INVTEXT("非阻塞随行对话的中断、恢复与自动推进参数"));
		AddEntry(TEXT("Cat_Dialogue Info|Options"), INVTEXT("Dialogue Info|Options"), INVTEXT("Dialogue option settings"), INVTEXT("对话调度|选项设置"), INVTEXT("对话选项已读状态与行为配置"));
		AddEntry(TEXT("Cat_Map Tracking"), INVTEXT("Map Tracking"), INVTEXT("World map tracking markers"), INVTEXT("地图追踪"), INVTEXT("世界地图追踪点与目标 NPC"));
		AddEntry(TEXT("Cat_MapTracking"), INVTEXT("Map Tracking"), INVTEXT("World map tracking markers"), INVTEXT("地图追踪"), INVTEXT("世界地图追踪点与目标 NPC"));
		AddEntry(TEXT("Cat_Quest|Map Tracking"), INVTEXT("Quest|Map Tracking"), INVTEXT("World map tracking markers"), INVTEXT("任务阶段|地图追踪"), INVTEXT("世界地图追踪点与目标 NPC"));
		AddEntry(TEXT("Cat_Tag Operations"), INVTEXT("Tag Operations"), INVTEXT("GameplayTag management operations"), INVTEXT("标签操作"), INVTEXT("GameplayTag 命名、拼接与一键项目注册"));
		AddEntry(TEXT("Cat_TagOperations"), INVTEXT("Tag Operations"), INVTEXT("GameplayTag management operations"), INVTEXT("标签操作"), INVTEXT("GameplayTag 命名、拼接与一键项目注册"));
		AddEntry(TEXT("Cat_Graph"), INVTEXT("Graph"), INVTEXT("Graph workflow & entry configuration"), INVTEXT("图表流程"), INVTEXT("图表节点流程与入口配置"));
		AddEntry(TEXT("Cat_Objective"), INVTEXT("Objective"), INVTEXT("Quest objective parameters"), INVTEXT("任务目标"), INVTEXT("阶段子目标参数配置"));
		AddEntry(TEXT("Cat_Entry"), INVTEXT("Entry"), INVTEXT("Entry point settings"), INVTEXT("入口配置"), INVTEXT("对话动态入口条件与节点"));
		AddEntry(TEXT("Cat_Modifiers"), INVTEXT("Modifiers"), INVTEXT("Modifiers parameters"), INVTEXT("修饰参数"), INVTEXT("任务修饰属性与附加设置"));
		AddEntry(TEXT("Cat_Condition"), INVTEXT("Condition"), INVTEXT("Execution condition"), INVTEXT("前提条件"), INVTEXT("条件判定参数配置"));
		AddEntry(TEXT("Cat_Conditions"), INVTEXT("Conditions"), INVTEXT("Execution conditions"), INVTEXT("前提条件"), INVTEXT("分支流转与触发条件"));
		AddEntry(TEXT("Cat_Action"), INVTEXT("Action"), INVTEXT("Trigger action"), INVTEXT("触发动作"), INVTEXT("执行动作参数配置"));
		AddEntry(TEXT("Cat_Shop"), INVTEXT("Shop"), INVTEXT("Shop interaction settings"), INVTEXT("商店"), INVTEXT("商店组件与打开方式配置"));
		AddEntry(TEXT("Cat_Debug"), INVTEXT("Debug"), INVTEXT("Debug output settings"), INVTEXT("调试"), INVTEXT("调试日志与屏幕输出配置"));

		// Item References Section
		AddEntry(TEXT("ItemRef_SectionName"), INVTEXT("Quest & Dialogue References"), FText::GetEmpty(), INVTEXT("任务与对话引用"), FText::GetEmpty());
		AddEntry(TEXT("ItemRef_SectionDescription"), INVTEXT("Reverse search usage of current ItemTag in GiveItem, RemoveItem, HasItem, and CollectItem across dialogues and quests."), FText::GetEmpty(), INVTEXT("反向查找 GiveItem、RemoveItem、HasItem 和 CollectItem 对当前 ItemTag 的使用位置；叙事图仍在 SDQ 资产中编辑。"), FText::GetEmpty());
		AddEntry(TEXT("ItemRef_StatusNoItem"), INVTEXT("ItemDefinition is unavailable"), FText::GetEmpty(), INVTEXT("ItemDefinition 不可用"), FText::GetEmpty());
		AddEntry(TEXT("ItemRef_StatusNoTag"), INVTEXT("Configure ItemTag first"), FText::GetEmpty(), INVTEXT("请先配置 ItemTag"), FText::GetEmpty());
		AddEntry(TEXT("ItemRef_MissingItemTag"), INVTEXT("Please configure a valid ItemTag in Basic Info first to scan for quest & dialogue references."), FText::GetEmpty(), INVTEXT("请先在基础信息中配置有效 ItemTag，才能扫描任务与对话引用。"), FText::GetEmpty());
		AddEntry(TEXT("ItemRef_NoReferences"), INVTEXT("No Dialogue or Quest currently references this ItemTag. This is a valid state."), FText::GetEmpty(), INVTEXT("没有 Dialogue 或 Quest 使用当前 ItemTag。这是合法状态。"), FText::GetEmpty());
		AddEntry(TEXT("ItemRef_ReferenceRow"), INVTEXT("{0} ({1} refs)"), FText::GetEmpty(), INVTEXT("{0}（{1} 处）"), FText::GetEmpty());
		AddEntry(TEXT("ItemRef_OpenReference"), INVTEXT("Open Asset"), FText::GetEmpty(), INVTEXT("打开编辑"), FText::GetEmpty());
		AddEntry(TEXT("ItemRef_Summary"), INVTEXT("{0} Dialogue/Quest asset(s) with {1} item reference(s)"), FText::GetEmpty(), INVTEXT("{0} 个 Dialogue/Quest 资产中共有 {1} 处 Item 引用"), FText::GetEmpty());

		// Legacy Badges (ASCII-safe)
		AddEntry(TEXT("Badge_Voice"), INVTEXT("Voice: {0}"), FText::GetEmpty(), INVTEXT("语音: {0}"), FText::GetEmpty());
		AddEntry(TEXT("Badge_Montage"), INVTEXT("Montage: {0}"), FText::GetEmpty(), INVTEXT("蒙太奇: {0}"), FText::GetEmpty());
		AddEntry(TEXT("Badge_Emotion"), INVTEXT("Emotion: {0}"), FText::GetEmpty(), INVTEXT("情绪: {0}"), FText::GetEmpty());

		return Map;
	}();

	return Entries;
}

FString FSDQ_EditorLoc::GetDefaultAssetPath()
{
	return TEXT("/SimpleDialogue_Quest/Editor/Localization/DT_SDQ_EditorLoc");
}

void FSDQ_EditorLoc::RefreshCachedLanguageState()
{
	CachedCultureName.Reset();
	CachedTwoLetterLanguage.Reset();

	if (FInternationalization::IsAvailable())
	{
		const FCultureRef Culture = FInternationalization::Get().GetCurrentCulture();
		CachedCultureName = Culture->GetName();
		CachedTwoLetterLanguage = Culture->GetTwoLetterISOLanguageName();
	}

	if (CurrentLanguage == ESDQ_EditorLanguage::Chinese)
	{
		bCachedUseChinese = true;
	}
	else if (CurrentLanguage == ESDQ_EditorLanguage::English)
	{
		bCachedUseChinese = false;
	}
	else
	{
		bCachedUseChinese = CachedTwoLetterLanguage.Equals(TEXT("zh"), ESearchCase::IgnoreCase);
	}
}

void FSDQ_EditorLoc::BindDataTableChanged(UDataTable* Table)
{
	UnbindDataTableChanged();
	if (!IsValid(Table)) return;
	DataTableChangedHandle = Table->OnDataTableChanged().AddStatic(&FSDQ_EditorLoc::HandleDataTableChanged);
}

void FSDQ_EditorLoc::UnbindDataTableChanged()
{
	if (DataTableChangedHandle.IsValid() && UObjectInitialized())
	{
		if (UDataTable* Table = CachedDataTable.Get())
		{
			Table->OnDataTableChanged().Remove(DataTableChangedHandle);
		}
	}
	DataTableChangedHandle.Reset();
}

void FSDQ_EditorLoc::HandleCultureChanged()
{
	if (IsEngineExitRequested() || !bInitialized) return;

	const bool bPrevUseChinese = bCachedUseChinese;
	const FString PrevCulture = CachedCultureName;
	RefreshCachedLanguageState();

	if (CurrentLanguage == ESDQ_EditorLanguage::FollowEditor
		&& (bCachedUseChinese != bPrevUseChinese || !CachedCultureName.Equals(PrevCulture, ESearchCase::IgnoreCase)))
	{
		ApplyDetailsLocalization();
		OnLanguageChanged.Broadcast();
	}
}

void FSDQ_EditorLoc::HandleDataTableChanged()
{
	if (IsEngineExitRequested() || !bInitialized) return;

	ApplyDetailsLocalization();
	OnLanguageChanged.Broadcast();
}

void FSDQ_EditorLoc::HandlePackageReloaded(EPackageReloadPhase ReloadPhase, FPackageReloadedEvent* Event)
{
	if (IsEngineExitRequested() || !bInitialized || !Event) return;

	const FString TargetPackageName = FPackageName::ObjectPathToPackageName(GetDefaultAssetPath());
	const UPackage* OldPkg = Event->GetOldPackage();
	const UPackage* NewPkg = Event->GetNewPackage();
	const bool bMatches = (OldPkg && OldPkg->GetName() == TargetPackageName)
		|| (NewPkg && NewPkg->GetName() == TargetPackageName)
		|| (CachedDataTable.IsValid() && OldPkg && CachedDataTable->GetPackage() == OldPkg);
	if (!bMatches) return;

	if (ReloadPhase == EPackageReloadPhase::PrePackageLoad || ReloadPhase == EPackageReloadPhase::PrePackageFixup)
	{
		InvalidateDataTableCache();
	}
	else if (ReloadPhase == EPackageReloadPhase::PostPackageFixup)
	{
		InvalidateDataTableCache();
		EnsureLocalizationDataTable();
		ApplyDetailsLocalization();
		OnLanguageChanged.Broadcast();
	}
}

void FSDQ_EditorLoc::InitializeIfNeeded()
{
	if (bInitialized) return;
	bInitialized = true;

	// Read persisted language selection from EditorPerProjectUserSettings
	FString SavedLang;
	if (GConfig && GConfig->GetString(TEXT("SimpleDialogue_Quest.Localization"), TEXT("EditorLanguage"), SavedLang, GEditorPerProjectIni))
	{
		if (SavedLang == TEXT("English")) CurrentLanguage = ESDQ_EditorLanguage::English;
		else if (SavedLang == TEXT("Chinese")) CurrentLanguage = ESDQ_EditorLanguage::Chinese;
		else CurrentLanguage = ESDQ_EditorLanguage::FollowEditor;
	}

	RefreshCachedLanguageState();

	if (FInternationalization::IsAvailable() && !CultureChangedHandle.IsValid())
	{
		CultureChangedHandle = FInternationalization::Get().OnCultureChanged().AddStatic(&FSDQ_EditorLoc::HandleCultureChanged);
	}
	if (!PackageReloadedHandle.IsValid())
	{
		PackageReloadedHandle = FCoreUObjectDelegates::OnPackageReloaded.AddStatic(&FSDQ_EditorLoc::HandlePackageReloaded);
	}

	EnsureLocalizationDataTable();
	ApplyDetailsLocalization();
}

void FSDQ_EditorLoc::Shutdown()
{
	UnbindDataTableChanged();

	if (CultureChangedHandle.IsValid() && FInternationalization::IsAvailable())
	{
		FInternationalization::Get().OnCultureChanged().Remove(CultureChangedHandle);
	}
	CultureChangedHandle.Reset();

	if (PackageReloadedHandle.IsValid())
	{
		FCoreUObjectDelegates::OnPackageReloaded.Remove(PackageReloadedHandle);
	}
	PackageReloadedHandle.Reset();

	SDQEditorLocInternal::FScopedCategoryStore& CategoryStore = SDQEditorLocInternal::GetScopedCategoryStore();
	if (UObjectInitialized())
	{
		for (const auto& Pair : CategoryStore.PropCategories)
		{
			const UStruct* Struct = Pair.Key.Key.Get();
			if (!IsValid(Struct)) continue;
			if (FProperty* Prop = Struct->FindPropertyByName(Pair.Key.Value))
			{
				Prop->SetMetaData(TEXT("Category"), *Pair.Value);
			}
		}
		for (const auto& Pair : CategoryStore.FuncCategories)
		{
			const UClass* ClassObj = Pair.Key.Key.Get();
			if (!IsValid(ClassObj)) continue;
			if (UFunction* Func = ClassObj->FindFunctionByName(Pair.Key.Value, EIncludeSuperFlag::ExcludeSuper))
			{
				Func->SetMetaData(TEXT("Category"), *Pair.Value);
			}
		}
	}
	CategoryStore.PropCategories.Reset();
	CategoryStore.FuncCategories.Reset();

	OnLanguageChanged.Clear();
	CachedDataTable.Reset();
	bHasAttemptedTableLoad = false;
	bInitialized = false;
}

ESDQ_EditorLanguage FSDQ_EditorLoc::GetCurrentLanguage()
{
	InitializeIfNeeded();
	return CurrentLanguage;
}

void FSDQ_EditorLoc::SetLanguage(ESDQ_EditorLanguage NewLanguage)
{
	InitializeIfNeeded();
	if (CurrentLanguage == NewLanguage) return;

	CurrentLanguage = NewLanguage;
	RefreshCachedLanguageState();

	if (GConfig)
	{
		FString LangStr = TEXT("FollowEditor");
		if (CurrentLanguage == ESDQ_EditorLanguage::English) LangStr = TEXT("English");
		else if (CurrentLanguage == ESDQ_EditorLanguage::Chinese) LangStr = TEXT("Chinese");

		GConfig->SetString(TEXT("SimpleDialogue_Quest.Localization"), TEXT("EditorLanguage"), *LangStr, GEditorPerProjectIni);
		GConfig->Flush(false, GEditorPerProjectIni);
	}

	ApplyDetailsLocalization();
	OnLanguageChanged.Broadcast();
}

bool FSDQ_EditorLoc::ShouldUseChinese()
{
	InitializeIfNeeded();
	return bCachedUseChinese;
}

void FSDQ_EditorLoc::InvalidateDataTableCache()
{
	UnbindDataTableChanged();
	CachedDataTable.Reset();
	bHasAttemptedTableLoad = false;
}

UDataTable* FSDQ_EditorLoc::EnsureLocalizationDataTable()
{
	if (CachedDataTable.IsValid()) return CachedDataTable.Get();
	if (bHasAttemptedTableLoad) return nullptr;
	bHasAttemptedTableLoad = true;

	const FString AssetPath = GetDefaultAssetPath();
	UDataTable* LoadedTable = FindObject<UDataTable>(nullptr, *AssetPath);
	if (!LoadedTable)
	{
		const FString PackagePath = FPackageName::ObjectPathToPackageName(AssetPath);
		if (FPackageName::DoesPackageExist(PackagePath))
		{
			LoadedTable = LoadObject<UDataTable>(nullptr, *AssetPath, TEXT(""), LOAD_Quiet | LOAD_NoWarn);
		}
	}

	if (!IsValid(LoadedTable) || LoadedTable->GetRowStruct() != FSDQ_EditorLocRow::StaticStruct()) return nullptr;

	CachedDataTable = LoadedTable;
	BindDataTableChanged(LoadedTable);
	return LoadedTable;
}

UDataTable* FSDQ_EditorLoc::RebuildLocalizationDataTableAsset()
{
	InitializeIfNeeded();

	const FString AssetPath = GetDefaultAssetPath();
	const FString PackagePath = FPackageName::ObjectPathToPackageName(AssetPath);
	const FString AssetName = FPackageName::GetLongPackageAssetName(PackagePath);

	UDataTable* Table = CachedDataTable.Get();
	if (!IsValid(Table)) Table = FindObject<UDataTable>(nullptr, *AssetPath);
	if (!IsValid(Table) && FPackageName::DoesPackageExist(PackagePath))
	{
		Table = LoadObject<UDataTable>(nullptr, *AssetPath, TEXT(""), LOAD_Quiet | LOAD_NoWarn);
	}

	bool bDirty = false;
	if (!IsValid(Table))
	{
		UPackage* Package = CreatePackage(*PackagePath);
		if (!Package) return nullptr;

		Table = NewObject<UDataTable>(Package, *AssetName, RF_Public | RF_Standalone);
		if (!Table) return nullptr;

		Table->RowStruct = FSDQ_EditorLocRow::StaticStruct();
		FAssetRegistryModule::AssetCreated(Table);
		bDirty = true;
	}
	else if (Table->GetRowStruct() != FSDQ_EditorLocRow::StaticStruct()) return nullptr;

	const TMap<FName, FSDQ_EditorLocRow>& Builtins = GetBuiltinLocEntries();
	for (const auto& Pair : Builtins)
	{
		FSDQ_EditorLocRow* ExistingRow = Table->FindRow<FSDQ_EditorLocRow>(Pair.Key, TEXT(""), false);
		if (!ExistingRow)
		{
			Table->AddRow(Pair.Key, Pair.Value);
			bDirty = true;
		}
		else
		{
			if (ExistingRow->Text_En.IsEmpty() && !Pair.Value.Text_En.IsEmpty()) { ExistingRow->Text_En = Pair.Value.Text_En; bDirty = true; }
			if (ExistingRow->Tooltip_En.IsEmpty() && !Pair.Value.Tooltip_En.IsEmpty()) { ExistingRow->Tooltip_En = Pair.Value.Tooltip_En; bDirty = true; }
			if (ExistingRow->Text_Zh.IsEmpty() && !Pair.Value.Text_Zh.IsEmpty()) { ExistingRow->Text_Zh = Pair.Value.Text_Zh; bDirty = true; }
			if (ExistingRow->Tooltip_Zh.IsEmpty() && !Pair.Value.Tooltip_Zh.IsEmpty()) { ExistingRow->Tooltip_Zh = Pair.Value.Tooltip_Zh; bDirty = true; }
		}
	}

	if (bDirty && Table->GetPackage() && !IsRunningCommandlet() && !FApp::IsUnattended())
	{
		Table->GetPackage()->MarkPackageDirty();
	}

	CachedDataTable = Table;
	bHasAttemptedTableLoad = true;
	BindDataTableChanged(Table);
	ApplyDetailsLocalization();
	OnLanguageChanged.Broadcast();
	return Table;
}

const FSDQ_EditorLocRow* FSDQ_EditorLoc::FindOverrideRow(const FName& Key)
{
	InitializeIfNeeded();
	if (!CachedDataTable.IsValid()) return nullptr;
	return CachedDataTable->FindRow<FSDQ_EditorLocRow>(Key, TEXT(""), false);
}

const FSDQ_EditorLocRow* FSDQ_EditorLoc::FindRow(const FName& Key)
{
	if (const FSDQ_EditorLocRow* OverrideRow = FindOverrideRow(Key)) return OverrideRow;
	return GetBuiltinLocEntries().Find(Key);
}

FText FSDQ_EditorLoc::ResolveTextFromRows(const FSDQ_EditorLocRow* OverrideRow, const FSDQ_EditorLocRow* BuiltinRow, const FText& FallbackEn, bool bTooltip)
{
	auto PickEn = [bTooltip](const FSDQ_EditorLocRow* Row) -> const FText*
	{
		if (!Row) return nullptr;
		const FText& Value = bTooltip ? Row->Tooltip_En : Row->Text_En;
		return Value.IsEmpty() ? nullptr : &Value;
	};
	auto PickZh = [bTooltip](const FSDQ_EditorLocRow* Row) -> const FText*
	{
		if (!Row) return nullptr;
		const FText& Value = bTooltip ? Row->Tooltip_Zh : Row->Text_Zh;
		return Value.IsEmpty() ? nullptr : &Value;
	};

	if (CurrentLanguage == ESDQ_EditorLanguage::FollowEditor && !CachedCultureName.IsEmpty())
	{
		if (const FText* Extra = SDQEditorLocInternal::TryResolveExtraText(OverrideRow, bTooltip, CachedCultureName, CachedTwoLetterLanguage)) return *Extra;
		if (const FText* Extra = SDQEditorLocInternal::TryResolveExtraText(BuiltinRow, bTooltip, CachedCultureName, CachedTwoLetterLanguage)) return *Extra;
	}

	if (bCachedUseChinese)
	{
		if (const FText* Text = PickZh(OverrideRow)) return *Text;
		if (const FText* Text = PickZh(BuiltinRow)) return *Text;
		if (const FText* Text = PickEn(OverrideRow)) return *Text;
		if (const FText* Text = PickEn(BuiltinRow)) return *Text;
		return FallbackEn;
	}

	if (const FText* Text = PickEn(OverrideRow)) return *Text;
	if (const FText* Text = PickEn(BuiltinRow)) return *Text;
	if (!FallbackEn.IsEmpty()) return FallbackEn;
	if (const FText* Text = PickZh(OverrideRow)) return *Text;
	if (const FText* Text = PickZh(BuiltinRow)) return *Text;
	return FText::GetEmpty();
}

FText FSDQ_EditorLoc::GetText(const FName& Key, const FText& FallbackEn)
{
	const FSDQ_EditorLocRow* OverrideRow = FindOverrideRow(Key);
	const FSDQ_EditorLocRow* BuiltinRow = GetBuiltinLocEntries().Find(Key);
	if (!OverrideRow && !BuiltinRow) return FallbackEn;
	return ResolveTextFromRows(OverrideRow, BuiltinRow, FallbackEn, false);
}

FText FSDQ_EditorLoc::GetTooltip(const FName& Key, const FText& FallbackEn)
{
	const FSDQ_EditorLocRow* OverrideRow = FindOverrideRow(Key);
	const FSDQ_EditorLocRow* BuiltinRow = GetBuiltinLocEntries().Find(Key);
	if (!OverrideRow && !BuiltinRow) return FallbackEn;
	return ResolveTextFromRows(OverrideRow, BuiltinRow, FallbackEn, true);
}

void FSDQ_EditorLoc::ApplyDetailsLocalization()
{
	if (!bInitialized)
	{
		InitializeIfNeeded();
		return;
	}

	FTextLocalizationResource LocResource;
	const TMap<FName, FSDQ_EditorLocRow>& Builtins = GetBuiltinLocEntries();
	SDQEditorLocInternal::FScopedCategoryStore& CategoryStore = SDQEditorLocInternal::GetScopedCategoryStore();

	auto ResolveCategoryDisplay = [&Builtins](const FString& RawCategory) -> FString
	{
		if (RawCategory.IsEmpty()) return RawCategory;

		const FName ExactKey = FName(*FString::Printf(TEXT("Cat_%s"), *RawCategory));
		const FSDQ_EditorLocRow* ExactOverride = FindOverrideRow(ExactKey);
		const FSDQ_EditorLocRow* ExactBuiltin = Builtins.Find(ExactKey);
		if (ExactOverride || ExactBuiltin)
		{
			const FText Resolved = ResolveTextFromRows(ExactOverride, ExactBuiltin, FText::FromString(RawCategory), false);
			if (!Resolved.IsEmpty()) return Resolved.ToString();
		}

		if (RawCategory.Contains(TEXT("|")))
		{
			TArray<FString> Segments;
			RawCategory.ParseIntoArray(Segments, TEXT("|"), false);
			bool bAnyTranslated = false;
			for (FString& Segment : Segments)
			{
				const FString Trimmed = Segment.TrimStartAndEnd();
				const FName SegKey = FName(*FString::Printf(TEXT("Cat_%s"), *Trimmed));
				const FSDQ_EditorLocRow* SegOverride = FindOverrideRow(SegKey);
				const FSDQ_EditorLocRow* SegBuiltin = Builtins.Find(SegKey);
				if (SegOverride || SegBuiltin)
				{
					const FText ResolvedSeg = ResolveTextFromRows(SegOverride, SegBuiltin, FText::FromString(Trimmed), false);
					if (!ResolvedSeg.IsEmpty())
					{
						Segment = ResolvedSeg.ToString();
						bAnyTranslated = true;
					}
				}
			}
			if (bAnyTranslated) return FString::Join(Segments, TEXT("|"));
		}

		return RawCategory;
	};

	// 1. Structs and Classes to reflect and localize own properties (ExcludeSuper avoids engine base properties)
	TArray<UStruct*> StructsToLocalize = {
		USDQ_EditorGraphNode::StaticClass(),
		USDQ_DialogueAsset::StaticClass(),
		USDQ_QuestAsset::StaticClass(),
		USDQ_QuestObjective::StaticClass(),
		UQuestObjective_ReachLocation::StaticClass(),
		UQuestObjective_TalkToNPC::StaticClass(),
		UQuestObjective_CollectItem::StaticClass(),
		UQuestObjective_GameplayEvent::StaticClass(),
		FSDQ_DialogueEntryPoint::StaticStruct(),
		FSDQ_DialogueOption::StaticStruct(),
		FSDQ_QuestTransition::StaticStruct(),
		FSDQ_QuestStageDef::StaticStruct(),
		FSDQ_QuestItemReward::StaticStruct(),
		FSDQ_DialogueActionBase::StaticStruct(),
		FSDQ_Action_PrintLog::StaticStruct(),
		FSDQ_Action_AddRelationship::StaticStruct(),
		FSDQ_Action_SetRelationship::StaticStruct(),
		FSDQ_Action_GiveItem::StaticStruct(),
		FSDQ_Action_RemoveItem::StaticStruct(),
		FSDQ_Action_MoneyModifier::StaticStruct(),
		FSDQ_Action_StartQuest::StaticStruct(),
		FSDQ_Action_ChangeQuestStage::StaticStruct(),
		FSDQ_Action_SetNarrativeFlag::StaticStruct(),
		FSDQ_Action_ModifyNarrativeInt::StaticStruct(),
		FSDQ_Action_SetNarrativeInt::StaticStruct(),
		FSDQ_Action_OpenShop::StaticStruct(),
		FSDQ_DialogueConditionBase::StaticStruct(),
		FSDQ_Condition_Relationship::StaticStruct(),
		FSDQ_Condition_StageObjectivesComplete::StaticStruct(),
		FSDQ_Condition_HasItem::StaticStruct(),
		FSDQ_Condition_HasMoney::StaticStruct(),
		FSDQ_Condition_HasNarrativeFlag::StaticStruct(),
		FSDQ_Condition_NarrativeInt::StaticStruct(),
		FSDQ_Condition_QuestState::StaticStruct(),
		USDQ_NPCDefinition::StaticClass()
	};

	for (UStruct* Struct : StructsToLocalize)
	{
		if (!Struct) continue;

		for (TFieldIterator<FProperty> PropIt(Struct, EFieldIteratorFlags::ExcludeSuper); PropIt; ++PropIt)
		{
			FProperty* Prop = *PropIt;
			if (!Prop) continue;

			// Localize Category metadata strictly on this SDQ property (never polluting global UObjectCategory)
			const TPair<TWeakObjectPtr<const UStruct>, FName> CatStoreKey(Struct, Prop->GetFName());
			FString* OriginalCat = CategoryStore.PropCategories.Find(CatStoreKey);
			if (!OriginalCat && Prop->HasMetaData(TEXT("Category")))
			{
				const FString& RawCat = Prop->GetMetaData(TEXT("Category"));
				if (!RawCat.IsEmpty()) OriginalCat = &CategoryStore.PropCategories.Add(CatStoreKey, RawCat);
			}
			if (OriginalCat && !OriginalCat->IsEmpty())
			{
				const FString LocalizedCat = ResolveCategoryDisplay(*OriginalCat);
				if (!LocalizedCat.IsEmpty()) Prop->SetMetaData(TEXT("Category"), *LocalizedCat);
			}

			const FName PropKeyName = FName(*FString::Printf(TEXT("Prop_%s"), *Prop->GetName()));
			const FSDQ_EditorLocRow* OverrideRow = FindOverrideRow(PropKeyName);
			const FSDQ_EditorLocRow* BuiltinRow = Builtins.Find(PropKeyName);
			if (!OverrideRow && !BuiltinRow) continue;

			const FString DisplayNameStr = ResolveTextFromRows(OverrideRow, BuiltinRow, FText::GetEmpty(), false).ToString();
			const FString ToolTipStr = ResolveTextFromRows(OverrideRow, BuiltinRow, FText::GetEmpty(), true).ToString();
			if (DisplayNameStr.IsEmpty()) continue;

			Prop->SetMetaData(TEXT("DisplayName"), *DisplayNameStr);
			if (!ToolTipStr.IsEmpty()) Prop->SetMetaData(TEXT("ToolTip"), *ToolTipStr);

			const FString GroupKey = Prop->GetFullGroupName(false);
			LocResource.AddEntry(TEXT("UObjectDisplayNames"), GroupKey, Prop->GetName(), DisplayNameStr, 100);
			if (!ToolTipStr.IsEmpty())
			{
				LocResource.AddEntry(TEXT("UObjectToolTips"), GroupKey, Prop->GetName(), ToolTipStr, 100);
				LocResource.AddEntry(TEXT("UObjectShortTooltips"), GroupKey, Prop->GetName(), ToolTipStr, 100);
			}
		}
	}

	// 2. CallInEditor UFunction Buttons (e.g. Sync & Register tags)
	TArray<UClass*> ClassesWithFunctions = {
		USDQ_DialogueAsset::StaticClass(),
		USDQ_QuestAsset::StaticClass()
	};

	for (UClass* ClassObj : ClassesWithFunctions)
	{
		if (!ClassObj) continue;

		for (TFieldIterator<UFunction> FuncIt(ClassObj, EFieldIteratorFlags::ExcludeSuper); FuncIt; ++FuncIt)
		{
			UFunction* Func = *FuncIt;
			if (!Func) continue;

			const TPair<TWeakObjectPtr<const UClass>, FName> CatStoreKey(ClassObj, Func->GetFName());
			FString* OriginalCat = CategoryStore.FuncCategories.Find(CatStoreKey);
			if (!OriginalCat && Func->HasMetaData(TEXT("Category")))
			{
				const FString& RawCat = Func->GetMetaData(TEXT("Category"));
				if (!RawCat.IsEmpty()) OriginalCat = &CategoryStore.FuncCategories.Add(CatStoreKey, RawCat);
			}
			if (OriginalCat && !OriginalCat->IsEmpty())
			{
				const FString LocalizedCat = ResolveCategoryDisplay(*OriginalCat);
				if (!LocalizedCat.IsEmpty()) Func->SetMetaData(TEXT("Category"), *LocalizedCat);
			}

			const FName FuncKeyName = FName(*FString::Printf(TEXT("Func_%s"), *Func->GetName()));
			const FSDQ_EditorLocRow* OverrideRow = FindOverrideRow(FuncKeyName);
			const FSDQ_EditorLocRow* BuiltinRow = Builtins.Find(FuncKeyName);
			if (!OverrideRow && !BuiltinRow) continue;

			const FString DisplayNameStr = ResolveTextFromRows(OverrideRow, BuiltinRow, FText::GetEmpty(), false).ToString();
			const FString ToolTipStr = ResolveTextFromRows(OverrideRow, BuiltinRow, FText::GetEmpty(), true).ToString();
			if (DisplayNameStr.IsEmpty()) continue;

			Func->SetMetaData(TEXT("DisplayName"), *DisplayNameStr);
			if (!ToolTipStr.IsEmpty()) Func->SetMetaData(TEXT("ToolTip"), *ToolTipStr);

			const FString GroupKey = Func->GetFullGroupName(false);
			LocResource.AddEntry(TEXT("UObjectDisplayNames"), GroupKey, Func->GetName(), DisplayNameStr, 100);
			LocResource.AddEntry(TEXT("UObjectDisplayNames"), Func->GetName(), Func->GetName(), DisplayNameStr, 100);
			if (!ToolTipStr.IsEmpty())
			{
				LocResource.AddEntry(TEXT("UObjectToolTips"), GroupKey, Func->GetName(), ToolTipStr, 100);
				LocResource.AddEntry(TEXT("UObjectShortTooltips"), GroupKey, Func->GetName(), ToolTipStr, 100);
			}
		}
	}

	// 3. UScriptStruct Types DisplayName & ToolTip (for InstancedStruct dropdown pickers & menus)
	TArray<UScriptStruct*> ActionAndConditionStructs = {
		FSDQ_Action_PrintLog::StaticStruct(),
		FSDQ_Action_AddRelationship::StaticStruct(),
		FSDQ_Action_SetRelationship::StaticStruct(),
		FSDQ_Action_GiveItem::StaticStruct(),
		FSDQ_Action_RemoveItem::StaticStruct(),
		FSDQ_Action_MoneyModifier::StaticStruct(),
		FSDQ_Action_StartQuest::StaticStruct(),
		FSDQ_Action_ChangeQuestStage::StaticStruct(),
		FSDQ_Action_SetNarrativeFlag::StaticStruct(),
		FSDQ_Action_ModifyNarrativeInt::StaticStruct(),
		FSDQ_Action_SetNarrativeInt::StaticStruct(),
		FSDQ_Action_OpenShop::StaticStruct(),
		FSDQ_Condition_Relationship::StaticStruct(),
		FSDQ_Condition_StageObjectivesComplete::StaticStruct(),
		FSDQ_Condition_HasItem::StaticStruct(),
		FSDQ_Condition_HasMoney::StaticStruct(),
		FSDQ_Condition_HasNarrativeFlag::StaticStruct(),
		FSDQ_Condition_NarrativeInt::StaticStruct(),
		FSDQ_Condition_QuestState::StaticStruct()
	};

	for (UScriptStruct* StructObj : ActionAndConditionStructs)
	{
		if (!StructObj) continue;

		const FName StructKeyName = FName(*FString::Printf(TEXT("Struct_%s"), *StructObj->GetName()));
		const FSDQ_EditorLocRow* OverrideRow = FindOverrideRow(StructKeyName);
		const FSDQ_EditorLocRow* BuiltinRow = Builtins.Find(StructKeyName);
		if (!OverrideRow && !BuiltinRow) continue;

		const FString DisplayNameStr = ResolveTextFromRows(OverrideRow, BuiltinRow, FText::GetEmpty(), false).ToString();
		const FString ToolTipStr = ResolveTextFromRows(OverrideRow, BuiltinRow, FText::GetEmpty(), true).ToString();
		if (DisplayNameStr.IsEmpty()) continue;

		StructObj->SetMetaData(TEXT("DisplayName"), *DisplayNameStr);
		if (!ToolTipStr.IsEmpty()) StructObj->SetMetaData(TEXT("ToolTip"), *ToolTipStr);

		const FString GroupKey = StructObj->GetFullGroupName(false);
		LocResource.AddEntry(TEXT("UObjectDisplayNames"), GroupKey, StructObj->GetName(), DisplayNameStr, 100);
		LocResource.AddEntry(TEXT("UObjectDisplayNames"), StructObj->GetName(), StructObj->GetName(), DisplayNameStr, 100);
		if (!ToolTipStr.IsEmpty())
		{
			LocResource.AddEntry(TEXT("UObjectToolTips"), GroupKey, StructObj->GetName(), ToolTipStr, 100);
			LocResource.AddEntry(TEXT("UObjectShortTooltips"), GroupKey, StructObj->GetName(), ToolTipStr, 100);
		}
	}

	// 4. Concrete SDQ Classes DisplayName
	TArray<UClass*> LocalizedClasses = {
		USDQ_NPCDefinition::StaticClass(),
		UQuestObjective_ReachLocation::StaticClass(),
		UQuestObjective_TalkToNPC::StaticClass(),
		UQuestObjective_CollectItem::StaticClass(),
		UQuestObjective_GameplayEvent::StaticClass()
	};

	for (UClass* ObjClass : LocalizedClasses)
	{
		if (!ObjClass) continue;

		const FName ClassKeyName = FName(*FString::Printf(TEXT("Class_%s"), *ObjClass->GetName()));
		const FSDQ_EditorLocRow* OverrideRow = FindOverrideRow(ClassKeyName);
		const FSDQ_EditorLocRow* BuiltinRow = Builtins.Find(ClassKeyName);
		if (!OverrideRow && !BuiltinRow) continue;

		const FString DisplayNameStr = ResolveTextFromRows(OverrideRow, BuiltinRow, FText::GetEmpty(), false).ToString();
		const FString ToolTipStr = ResolveTextFromRows(OverrideRow, BuiltinRow, FText::GetEmpty(), true).ToString();
		if (DisplayNameStr.IsEmpty()) continue;

		ObjClass->SetMetaData(TEXT("DisplayName"), *DisplayNameStr);
		if (!ToolTipStr.IsEmpty()) ObjClass->SetMetaData(TEXT("ToolTip"), *ToolTipStr);

		const FString GroupKey = ObjClass->GetFullGroupName(false);
		LocResource.AddEntry(TEXT("UObjectDisplayNames"), GroupKey, ObjClass->GetName(), DisplayNameStr, 100);
		LocResource.AddEntry(TEXT("UObjectDisplayNames"), ObjClass->GetName(), ObjClass->GetName(), DisplayNameStr, 100);
	}

	// 5. Enums (Dropdowns in Details Panel)
	TArray<UEnum*> EnumsToLocalize = {
		StaticEnum<ESDQ_QuestState>(),
		StaticEnum<ESDQ_DialoguePresentationMode>(),
		StaticEnum<ESDQ_DialogueMemoryScope>(),
		StaticEnum<ESDQ_DialogueType>(),
		StaticEnum<ESDQ_QuestLineType>(),
		StaticEnum<ESDQ_CompareOp>(),
		StaticEnum<ESDQ_InventoryTarget>(),
		StaticEnum<ESDQ_ActionFailurePolicy>(),
		StaticEnum<ESDQ_QuestScope>(),
		StaticEnum<ESDQ_ActionExecutionDomain>()
	};

	for (UEnum* EnumObj : EnumsToLocalize)
	{
		if (!EnumObj) continue;

		const int32 NumEntries = EnumObj->NumEnums();
		for (int32 Index = 0; Index < NumEntries; ++Index)
		{
			const FString ValueNameStr = EnumObj->GetNameStringByIndex(Index);
			if (ValueNameStr.EndsWith(TEXT("_MAX"))) continue;

			const FName EnumKeyName = FName(*FString::Printf(TEXT("Enum_%s_%s"), *EnumObj->GetName(), *ValueNameStr));
			const FSDQ_EditorLocRow* OverrideRow = FindOverrideRow(EnumKeyName);
			const FSDQ_EditorLocRow* BuiltinRow = Builtins.Find(EnumKeyName);
			if (!OverrideRow && !BuiltinRow) continue;

			const FString DisplayNameStr = ResolveTextFromRows(OverrideRow, BuiltinRow, FText::GetEmpty(), false).ToString();
			const FString ToolTipStr = ResolveTextFromRows(OverrideRow, BuiltinRow, FText::GetEmpty(), true).ToString();
			if (DisplayNameStr.IsEmpty()) continue;

			EnumObj->SetMetaData(TEXT("DisplayName"), *DisplayNameStr, Index);
			if (!ToolTipStr.IsEmpty()) EnumObj->SetMetaData(TEXT("ToolTip"), *ToolTipStr, Index);

			const FString GroupKey = EnumObj->GetFullGroupName(false);
			LocResource.AddEntry(TEXT("UObjectDisplayNames"), FString::Printf(TEXT("%s::%s"), *GroupKey, *ValueNameStr), ValueNameStr, DisplayNameStr, 100);
			LocResource.AddEntry(TEXT("UObjectDisplayNames"), FString::Printf(TEXT("%s::%s"), *EnumObj->GetName(), *ValueNameStr), ValueNameStr, DisplayNameStr, 100);
		}
	}

	// 6. Commit SDQ-specific display names and tooltips to engine LiveTable (zero global UObjectCategory injection)
	if (!LocResource.IsEmpty())
	{
		FTextLocalizationManager::Get().UpdateFromLocalizationResource(LocResource);
	}
}
