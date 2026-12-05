// Copyright Cooker Team. All Rights Reserved.

#include "Actors/MNA_LevelArenaBuilder.h"
#include "Components/MNA_ChatStateComponent.h"
#include "Components/MNA_LobbyStateComponent.h"
#include "Settings/MNA_DeveloperSettings.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/SkyLightComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/SkyLight.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerStart.h"

namespace MNA_ArenaConstants
{
	static const FName ArenaGeneratedTag(TEXT("MNA_ArenaGenerated"));
	static constexpr float StationSpacingX = 1800.0f;
}

AMNA_LevelArenaBuilder::AMNA_LevelArenaBuilder()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	bAlwaysRelevant = true;
	InitializeZoneDescriptors();
}

AMNA_LevelArenaBuilder* AMNA_LevelArenaBuilder::Get(const UObject* WorldContextObject)
{
	if (!WorldContextObject) return nullptr;
	UWorld* World = WorldContextObject->GetWorld();
	if (!World) return nullptr;

	for (TActorIterator<AMNA_LevelArenaBuilder> It(World); It; ++It)
	{
		if (IsValid(*It)) return *It;
	}
	return nullptr;
}

const TArray<FMNA_ShowcaseZoneDescriptor>& AMNA_LevelArenaBuilder::GetDefaultZoneDescriptors()
{
	static TArray<FMNA_ShowcaseZoneDescriptor> DefaultZones;
	if (DefaultZones.Num() == ExpectedTotalStationCount) return DefaultZones;

	DefaultZones.Reset();

	auto AddStation = [](
		int32 Index,
		const FString& Title,
		const FString& ThreePartGuide,
		const FString& HudSteps,
		const FLinearColor& Color)
	{
		FMNA_ShowcaseZoneDescriptor Desc;
		Desc.ZoneIndex = Index;
		Desc.ZoneTitle = Title;
		Desc.ZoneSummary = ThreePartGuide;
		Desc.HudStepGuide = HudSteps;
		Desc.CenterLocation = FVector(static_cast<float>(Index) * MNA_ArenaConstants::StationSpacingX, 0.0f, 0.0f);
		Desc.TeleportLandingLocation = Desc.CenterLocation + FVector(-400.0f, 0.0f, 108.0f);
		Desc.TeleportLandingRotation = FRotator(0.0f, 0.0f, 0.0f);
		Desc.AccentColor = Color;
		DefaultZones.Add(Desc);
	};

	AddStation(
		0,
		TEXT("【本站标题】第 0 站：起点总览 · 前向走廊 (+X) 与后向新增功能走廊 (-X) 枢纽"),
		TEXT("① 本站测试什么功能：双向联机实操总枢纽——正前方 (+X) 通往第 1~5 站基础联机走廊；转身正后方 (-X) 直达【后 1~后 4 站新增功能走廊】，无需重走前方站点！\n")
		TEXT("② 你该怎么操作（多窗口真实测试步骤）：\n")
		TEXT("  1) 在 UE 编辑器顶部点击运行旁边的 [⋮] -> 将【玩家数量】设为 2 ~ 4，网络模式选【作为监听服务器运行】打开多个真实窗口；\n")
		TEXT("  2) 核心按键：[E] 操作控制台 | [C] 全屏设置与跳站 | [H] 房主最高权限管控 | [V] 长按 5 扇区标点轮盘 | [B] 观战 ([Q/E] 切队友视角) | [F6] 断线重连；\n")
		TEXT("  3) 若已测过前方第 1~5 站，请直接【180° 转身向后 (-X)】穿过拱门，依次体验：后 1 站（商业敏感词+房主权限）-> 后 2 站（V键轮盘+边缘箭头+默认样式）-> 后 3 站（重连玩法状态快照）-> 后 4 站（观战部署+弱网告警）！\n")
		TEXT("③ 预期看到的正确现象：出生点正后方已全面打通无阻挡；转身直行即可一站式实测商业级聊天风控、房主最高权限及全部 4 项新增核心能力。"),
		TEXT("• 前方第 1~5 站已测过？请直接【转身向后 (-X)】走入新增功能扩展走廊！\n")
		TEXT("• 后向路线：后 1 站(敏感词+房主权限) -> 后 2 站(V键轮盘+边缘箭头+样式) -> 后 3 站(重连快照) -> 后 4 站(观战+弱网)\n")
		TEXT("• 按 [C] 可一键传送任意站点，按 [H] 打开房主管控，长按 [V] 呼出标点轮盘，按 [B] 切换观战"),
		FLinearColor(0.14f, 0.76f, 1.0f, 1.0f));

	AddStation(
		1,
		TEXT("【本站标题】第 1 站：多窗口持久身份 · 实时计分板 · 角色暂离 (AFK)"),
		TEXT("① 本站测试什么功能：多开窗口持久短 ID 自动隔离、多人实时联机计分板、角色暂离 (AFK) 头顶状态同步与非法昵称过滤。\n")
		TEXT("② 你该怎么操作（多窗口真实测试步骤）：\n")
		TEXT("  1) 让【窗口 1】和【窗口 2】面对面站立，观察彼此头顶铭牌的昵称与持久短 ID；\n")
		TEXT("  2) 按住 [Tab] 键查看实时联机计分板，核对 [房主/Server] 与 [客户端/Client] 身份、延迟和在线时长；\n")
		TEXT("  3) 按 [K] 键或对右侧 1 号控制台按 [E] 切换暂离，再对 2 号控制台按 [E] 测试含非法字符的随机改名。\n")
		TEXT("③ 预期看到的正确现象：各窗口持久短 ID 独立不冲突；切换暂离后其他窗口立刻看到对方头顶出现 [暂离 AFK] 标记；改名中 ? & = # 等非法字符被自动剔除。"),
		TEXT("• 让窗口 1 与窗口 2 面对面，观察头顶铭牌昵称与持久短 ID 互不冲突\n")
		TEXT("• 按住 [Tab] 打开实时联机计分板，区分房主/客户端、延迟与在线时长\n")
		TEXT("• 按 [K] 或右侧控制台按 [E] 切换【暂离 AFK】及测试非法字符改名过滤"),
		FLinearColor(0.18f, 0.92f, 0.56f, 1.0f));

	AddStation(
		2,
		TEXT("【本站标题】第 2 站：准备门禁 · 倒计时中断 · 房主最高权限管控（踢人/拉黑/限权/改房间设置）"),
		TEXT("① 本站测试什么功能：全员准备门禁拦截、倒计时取消中断、房主移交，以及【房主最高权限管控中心（快捷键 H）】踢人、拉黑封禁、细粒度权限限制与房间规则修改。\n")
		TEXT("② 你该怎么操作（多窗口真实测试步骤）：\n")
		TEXT("  1) 准备门禁与倒计时中断：留一个窗口未准备验证 2 号台门禁拦截；全员准备后启动 5 秒倒计时，读秒期间任一窗口取消准备验证立即中止；\n")
		TEXT("  2) 房主最高权限管控：在【房主窗口 1】按 [H]（或右侧 4 号控制台）打开房主管控面板，单独限制【窗口 2】的发言/标点/投票权限，或实时修改最大人数、锁房与慢速发言；\n")
		TEXT("  3) 踢出与拉黑重连拦截：由房主点击【拉黑封禁】将窗口 2 踢出并拉黑 -> 切到窗口 2 按 [F6] 重连，验证在 PreLogin 登录前直接被拒，直到房主点击 [解除拉黑]！\n")
		TEXT("③ 预期看到的正确现象：被限权的窗口 2 发言/标点立即被服务端拦截；被拉黑的窗口 2 重连在 PreLogin 即被拒绝，房主点击 [解除拉黑] 后立即恢复可连入！"),
		TEXT("• 留一窗口未准备验证门禁拦截；全员准备启动 5 秒倒计时后取消准备验证立即中止\n")
		TEXT("• 房主窗口 1 按 [H]（或 4 号台）限制窗口 2 发言/标点/投票，修改锁房/最大人数/慢速模式\n")
		TEXT("• 试试踢出或【拉黑封禁】窗口 2，验证被拉黑后按 [F6] 重连在 PreLogin 被拒直至 [解除拉黑]"),
		FLinearColor(1.0f, 0.68f, 0.16f, 1.0f));

	AddStation(
		3,
		TEXT("【本站标题】第 3 站：真实客户端断线角色原地保留与一键重连恢复"),
		TEXT("① 本站测试什么功能：真实客户端断开连接后服务端原地保留原角色（宽限期内不销毁），重连后直接夺回原位置角色。\n")
		TEXT("② 你该怎么操作（多窗口真实测试步骤）：\n")
		TEXT("  1) 让【客户端窗口 2】走到中央醒目的黄色【断线保留测试站台】上停下；\n")
		TEXT("  2) 用【客户端窗口 2】对右侧 1 号断线控制台按 [E] 主动断开与服务器的连接；\n")
		TEXT("  3) 切到【房主窗口 1】观察：窗口 2 的角色没有消失，而是原地保留在黄色站台上（宽限期内持续保留）；\n")
		TEXT("  4) 切回已断线的【客户端窗口 2】，直接按 [F6] 键（或对 2 号控制台按 [E]）一键重连回本机服务器！\n")
		TEXT("③ 预期看到的正确现象：断线期间窗口 1 看到角色留在黄色站台且头顶显示剩余宽限秒数；窗口 2 按 [F6] 重连后直接夺回黄色站台上的原角色，位置分毫不差！"),
		TEXT("• 第 1 步：让【客户端窗口 2】走上中央黄色站台，对 1 号控制台按 [E] 断开连接\n")
		TEXT("• 第 2 步：切到【房主窗口 1】观察窗口 2 的角色仍原地保留在黄色站台上\n")
		TEXT("• 第 3 步：切回【客户端窗口 2】按 [F6] 键一键重连，验证分毫不差夺回原角色！"),
		FLinearColor(1.0f, 0.84f, 0.14f, 1.0f));

	AddStation(
		4,
		TEXT("【本站标题】第 4 站：5 类差异化 3D 战术标点 & 【强制暂停全屏投票系统】"),
		TEXT("① 本站测试什么功能：5 种截然不同 3D 造型与配色的战术标点（[1]~[5] 切换 + [G] 放置 + 胶囊体贴身 0.0m 精准测距），以及【强制暂停全屏投票】对比。\n")
		TEXT("② 你该怎么操作（多窗口真实测试步骤）：\n")
		TEXT("  1) 按数字键 [1]~[5] 切换 5 种标点语义类型（注意仅切换类型不误触放置！），再将准星对准靶墙或地面按 [G] 放置标点；依次观察 5 种独立 3D 造型与配色（1 青色下指箭头、2 猩红感叹号、3 金色旋转菱晶、4 翠绿十字、5 紫罗兰战旗）；\n")
		TEXT("  2) 操控角色走近并贴紧地面或靶墙上的标点，验证实时距离从角色胶囊体表面起算并精准归零（0.0m）；\n")
		TEXT("  3) 对右侧 1/2 号控制台按 [E] 发起【强制暂停投票】：观察前方旋转转盘瞬间定格，全员锁屏点击赞成/反对后立即恢复旋转！\n")
		TEXT("③ 预期看到的正确现象：[1]~[5] 清晰切换类型且 5 种标点造型颜色一眼可辨；角色贴紧标点时距离显示 0.0m（无 4m 镜头误差）；强制投票期间世界时间权威定格！"),
		TEXT("• 按 [1]~[5] 切换 5 种标点语义类型（观察 5 种截然不同的 3D 造型与配色），对准目标按 [G] 放置标点\n")
		TEXT("• 操控角色走近贴紧地面或墙面标点，验证距离精准归零（0.0m）\n")
		TEXT("• 按 1/2 号控制台发起【强制暂停投票】观察旋转转盘瞬间静止，全员投完立即恢复"),
		FLinearColor(0.78f, 0.36f, 1.0f, 1.0f));

	AddStation(
		5,
		TEXT("【本站标题】第 5 站：商业级敏感词/外语/URL 拦截 · 防刷屏自动禁言 · 聊天淡出与存档"),
		TEXT("① 本站测试什么功能：商业级 Aho-Corasick 敏感词审查、语言字符集严格白名单、严禁发送任何 URL 链接、反刷屏自动禁言与多行自动触底、闲置自动淡出及双轨存档。\n")
		TEXT("② 你该怎么操作（多窗口真实测试步骤）：\n")
		TEXT("  1) 【商业级敏感词审查】：按 1 号控制台查看样例或按 [Enter] 直接发脏话及插空格/符号变体（如 f.u.c.k、傻 逼），验证均被精准打码/拦截，而正常英文词（class、assassin、spice）零误伤；\n")
		TEXT("  2) 【语言字符集白名单 & 严禁 URL】：发中文/英文/Emoji 正常放行，发俄文 Привет、韩文 안녕、日文假名 こんにちは 被拦截；发 https://...、www.baidu.com 或混淆链接 test。com 均被拦截；\n")
		TEXT("  3) 【防刷屏、多行触底与闲置淡出】：连续重复刷屏触发自动禁言；发多行长消息自动滚到底部且深色输入框白字清晰易读；静置 6 秒观察聊天框平滑淡出，再按 3 号台校验会话存档。\n")
		TEXT("③ 预期看到的正确现象：变体脏话、外语脚本与各类混淆链接被精准拦截/打码；刷屏自动禁言生效；多行消息自动滚至最底且输入框高对比度清晰可辨；静置淡出与存档回环通过！"),
		TEXT("• 敏感词与外语测试：发 f.u.c.k / 傻 逼 被打码拦截（class/spice 零误伤），发 Привет / 안녕 / こんにちは 被拦截\n")
		TEXT("• 禁链接与防刷屏测试：发 https://... / www.baidu.com / test。com 被拦截；重复刷屏触发自动禁言\n")
		TEXT("• 发多行长文本验证自动滚到底部；静置 6 秒看聊天自动淡出；房主按 3 号台校验双轨存档"),
		FLinearColor(0.22f, 0.88f, 0.92f, 1.0f));

	auto AddRearStation = [](
		int32 ZoneIdx,
		int32 RearStep,
		const FString& Title,
		const FString& ThreePartGuide,
		const FString& HudSteps,
		const FLinearColor& Color)
	{
		FMNA_ShowcaseZoneDescriptor Desc;
		Desc.ZoneIndex = ZoneIdx;
		Desc.ZoneTitle = Title;
		Desc.ZoneSummary = ThreePartGuide;
		Desc.HudStepGuide = HudSteps;
		Desc.CenterLocation = FVector(-static_cast<float>(RearStep) * MNA_ArenaConstants::StationSpacingX, 0.0f, 0.0f);
		Desc.TeleportLandingLocation = Desc.CenterLocation + FVector(380.0f, 0.0f, 108.0f);
		Desc.TeleportLandingRotation = FRotator(0.0f, 180.0f, 0.0f);
		Desc.AccentColor = Color;
		DefaultZones.Add(Desc);
	};

	AddRearStation(
		6,
		1,
		TEXT("【本站标题】后 1 站（X=-1800）：商业级敏感词/外语/URL/防刷屏审查 & 房主最高权限专站"),
		TEXT("① 本站测试什么功能：开源高品质敏感词库 + AC 自动机抗变形拆字审查、仅限中/英/Emoji 外语拦截、零漏网 URL 拦截、防刷屏自动禁言，以及【房主最高权限管控中心（快捷键 H）】踢人、拉黑封禁、限权与房间规则锁。\n")
		TEXT("② 你该怎么操作（多窗口真实测试步骤）：\n")
		TEXT("  1) 对右侧 1 号台按 [E] 一键运行【商业风控 6 维实况自检】并自动打开高对比度输入框，亲手试发 f.u.c.k、傻 逼、俄文 Привет、韩文 안녕、链接 test。com 及正常词 assassin / spice；\n")
		TEXT("  2) 房主窗口对 2 号台按 [E]（或按 [H]）打开【👑 房主最高权限管控中心】：单独限制窗口 2 发言/标点/投票、改锁房/最大人数/慢速模式，或将窗口 2【拉黑封禁】后切到窗口 2 按 [F6] 验证 PreLogin 登录前拦截；\n")
		TEXT("  3) 对 3 号台按 [E] 测试将房主最高权限移交给下一窗口，验证普通客户端按 [C] 处于只读保护而新房主立即获得完整修改权！\n")
		TEXT("③ 预期看到的正确现象：6 维风控自检全绿通过，脏话变体精准打码且正常英文零误伤，外语与各类链接秒拦；房主踢人/拉黑/禁言禁标点实时权威生效！"),
		TEXT("• 按 1 号台运行【6 维商业风控自检】并试发 f.u.c.k / Привет / test。com / assassin / spice\n")
		TEXT("• 房主按 [H] 或 2 号台打开【房主最高权限面板】：踢人、拉黑封禁(拦截 F6 重连)、禁言禁标点、改房间设置\n")
		TEXT("• 按 3 号台一键移交房主权限，对比房主可改设置 vs 普通客户端只读保护"),
		FLinearColor(0.95f, 0.58f, 0.16f, 1.0f));

	AddRearStation(
		7,
		2,
		TEXT("【本站标题】后 2 站（X=-3600）：[V] 5 扇区战术标点轮盘 · 视野外 2D 边缘箭头 · 默认样式配置"),
		TEXT("① 本站测试什么功能：核心层 AMNA_WorldPingActor 独立 3D 信标、长按 [V] 5 扇区轮盘快捷标点、背对/侧对标点时的屏幕边缘 2D 方向箭头，以及 Project Settings 中 5 类默认样式表实时热切换。\n")
		TEXT("② 你该怎么操作（多窗口真实测试步骤）：\n")
		TEXT("  1) 瞄准前方 5 色战术靶柱，长按 [V] 键不放呼出 5 扇区战术轮盘，鼠标划向任一扇区（上:位置 / 右上:危险 / 右下:物资 / 左下:支援 / 左上:确认）后松开 [V] 立即标点；\n")
		TEXT("  2) 房主对右侧 1 号台按 [E] 一键在身体四周环绕生成全部 5 种 3D 信标 -> 原地转动视角背对它们，观察屏幕四周边缘浮现的 2D 方向箭头与实时米数！走近贴紧信标验证胶囊体距离归零（0.0m）；\n")
		TEXT("  3) 房主对 2 号台按 [E] 循环切换【标准战术 / 赛博霓虹 / 巨型高对比】3 套全局默认标点样式配置，观察场上所有 3D 信标配色与尺寸实时刷新！\n")
		TEXT("③ 预期看到的正确现象：长按 [V] 松开丝滑落标；视野外信标自动贴边指示方位与距离，转回视野内平滑切回 3D 浮标；修改默认样式表全场即时同步生效！"),
		TEXT("• 对准前方靶柱【长按 V 键 -> 划向扇区 -> 松开 V】一键发出对应 3D 战术标点\n")
		TEXT("• 房主按 1 号台环绕生成全部 5 种信标 -> 原地转身背对信标，观察屏幕边缘 2D 方向追踪箭头\n")
		TEXT("• 房主按 2 号台实时切换全局默认标点样式主题（配色/缩放/字牌高度即时刷新），3 号台清空标点"),
		FLinearColor(0.20f, 0.82f, 0.98f, 1.0f));

	AddRearStation(
		8,
		3,
		TEXT("【本站标题】后 3 站（X=-5400）：断线重连【玩法状态快照交接】（积分 + 金币神装跨重连保留）"),
		TEXT("① 本站测试什么功能：FMNA_ReconnectPlayerSnapshot 完整玩法状态交接——客户端断线重连生成全新 PlayerState 后，不仅原位夺回角色，还自动恢复 Score 积分与 UPROPERTY(SaveGame) 自定义玩法属性字典！\n")
		TEXT("② 你该怎么操作（多窗口真实测试步骤）：\n")
		TEXT("  1) 让【客户端窗口 2】站上中央翠绿镶金站台，对右侧 1 号台按 [E] 领取【+250 积分 + 1880 金币 + 传说步枪 + 3级护盾】（按住 [Tab] 可见计分板积分已增加）；\n")
		TEXT("  2) 用【客户端窗口 2】对 2 号台按 [E] 主动断开连接 -> 在房主窗口 1 确认其角色仍留在翠绿站台上 -> 切回窗口 2 按 [F6] 一键重连；\n")
		TEXT("  3) 重连成功后，用【客户端窗口 2】对 3 号台按 [E] 执行快照核验（并按 [Tab] 查看积分）！\n")
		TEXT("③ 预期看到的正确现象：窗口 2 重连创建新 PlayerState 后，不仅原位夺回翠绿站台角色，[Tab] 计分板积分完好保留，3 号台核验输出 1880 金币、传说步枪与护盾等级 100% 恢复！"),
		TEXT("• 第 1 步：让【客户端窗口 2】按 1 号台领取 +250 积分与 1880 金币神装（按 [Tab] 确认积分）\n")
		TEXT("• 第 2 步：用【客户端窗口 2】站上翠绿站台，按 2 号台主动断线 -> 再按 [F6] 一键重连\n")
		TEXT("• 第 3 步：重连后按 3 号台核验：全新 PlayerState 上的积分、金币、武器与护盾 100% 完整恢复！"),
		FLinearColor(0.18f, 0.88f, 0.62f, 1.0f));

	AddRearStation(
		9,
		4,
		TEXT("【本站标题】后 4 站（X=-7200）：多人观战 / 队友视角切换 / 中途加入部署 & 右上角弱网告警模拟"),
		TEXT("① 本站测试什么功能：主动观战与 [Q]/[E] 队友视角无缝轮换、对局中晚加入玩家自动进入 [观战待部署] 席位与房主一键部署上场，以及右上角自适应弱网告警 HUD 与 4 档弱网模拟预设。\n")
		TEXT("② 你该怎么操作（多窗口真实测试步骤）：\n")
		TEXT("  1) 【主动观战与切视角】：任一窗口按 [B]（或对 1 号台按 [E]）进入观战模式，顶部居中弹出观战横幅，按 [Q] / [E] 轮换在场队友视角，按 [Tab] 可见 [观战中] 徽章，再按 [B] 重新上场；\n")
		TEXT("  2) 【中途加入观战拦截 & 房主一键部署】：先由【房主窗口 1】对 2 号台按 [E] 开启对局晚加入观战门禁 -> 再让【客户端窗口 2】对 2 号台按 [E] 进入 [观战待部署] -> 最后由房主对 3 号台按 [E] 一键部署上场！\n")
		TEXT("  3) 【右上角弱网告警模拟】：房主对 4 号台按 [E] 循环切换【轻度波动 80ms / 高延迟 180ms / 恶劣丢包 300ms+12% / 正常网络】，观察屏幕右上角自动弹出琥珀黄/猩红弱网预警卡片！\n")
		TEXT("③ 预期看到的正确现象：[Q]/[E] 丝滑锁定队友视角；待部署观战者由房主一键派上战场；注入弱网预设后右上角立即亮起黄/红弱网告警并实时跳动延迟、抖动与丢包率！"),
		TEXT("• 按 [B] 或 1 号台进入观战，按 [Q]/[E] 切换在场队友视角，按 [Tab] 查看观战徽章\n")
		TEXT("• 房主先按 2 号台开启 InGame 拦截 -> 客户端按 2 号台进入【观战待部署】 -> 房主按 3 号台【一键部署上场】\n")
		TEXT("• 房主按 4 号台循环切换 4 档弱网模拟预设，观察屏幕右上角琥珀黄 / 猩红弱网告警卡片！"),
		FLinearColor(0.68f, 0.38f, 0.98f, 1.0f));

	return DefaultZones;
}

void AMNA_LevelArenaBuilder::InitializeZoneDescriptors()
{
	ZoneDescriptors = GetDefaultZoneDescriptors();
}

void AMNA_LevelArenaBuilder::RebuildConsoleCache() const
{
	CachedConsoles.Reset();
	ConsoleByActionCache.Reset();
	UWorld* World = GetWorld();
	if (!World) return;

	for (TActorIterator<AMNA_LevelActionConsole> It(World); It; ++It)
	{
		AMNA_LevelActionConsole* Console = *It;
		if (!IsValid(Console) || Console->IsActorBeingDestroyed()) continue;
		CachedConsoles.Add(Console);
		ConsoleByActionCache.Add(Console->GetConsoleAction(), Console);
	}
}

void AMNA_LevelArenaBuilder::BeginPlay()
{
	Super::BeginPlay();

	InitializeZoneDescriptors();

	if (HasAuthority() && bAutoBuildOnBeginPlay)
	{
		RebuildConsoleCache();
		const bool bMissingRearWing = (FindConsoleByAction(EMNA_LevelConsoleAction::GrantReconnectTestGameplayState) == nullptr);
		if (CachedConsoles.Num() < ExpectedArenaConsoleCount || bMissingRearWing)
		{
			BuildShowcaseArena();
		}
		else
		{
			EnsureArenaLighting();
			if (UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(this))
			{
				LobbyState->SetLobbyPhase_Authority(EMNA_LobbyPhase::Lobby);
			}
		}
	}
	else if (!IsRunningDedicatedServer())
	{
		// Ensure clients also have local sky/directional lighting if connected to an empty map without pre-placed light actors
		EnsureArenaLighting();
		RebuildConsoleCache();
	}

	if (HasAuthority())
	{
		if (UMNA_ChatStateComponent* ChatState = UMNA_ChatStateComponent::Get(this))
		{
			if (ChatState->GetChatHistory().IsEmpty())
			{
				ChatState->SendSystemAnnouncement_Authority(
					TEXT("欢迎进入 MultiNetArch 多窗口联机走廊！前方 (+X) 为第 1~5 站；若已测试过前方内容，请直接在起点【转身向后 (-X)】进入新增功能专区（商业敏感词/房主最高权限/[V] 5扇区轮盘与边缘箭头/重连状态快照/观战部署/弱网告警）！"),
					false);
			}
		}
	}

	if (IsRunningDedicatedServer())
	{
		SetActorTickEnabled(false);
		return;
	}

	SyncWorldPingBeacons();
}

void AMNA_LevelArenaBuilder::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	for (AMNA_LevelWorldPingBeacon* Beacon : ActivePingBeaconActors)
	{
		if (IsValid(Beacon)) Beacon->Destroy();
	}
	ActivePingBeaconActors.Empty();
	CachedConsoles.Empty();
	ConsoleByActionCache.Empty();

	const UWorld* World = GetWorld();
	if (World && !World->bIsTearingDown && EndPlayReason == EEndPlayReason::Destroyed)
	{
		ClearSpawnedArenaActors();
	}
	else
	{
		SpawnedArenaActors.Empty();
	}
	Super::EndPlay(EndPlayReason);
}

void AMNA_LevelArenaBuilder::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (IsRunningDedicatedServer()) return;
	SyncWorldPingBeacons();
}

void AMNA_LevelArenaBuilder::BuildShowcaseArena()
{
	UWorld* World = GetWorld();
	if (!World) return;

	ClearSpawnedArenaActors();

	InitializeZoneDescriptors();
	EnsureArenaLighting();

	if (UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(this))
	{
		LobbyState->SetLobbyPhase_Authority(EMNA_LobbyPhase::Lobby);
	}

	BuildCorridorStructureAndRails();

	for (const FMNA_ShowcaseZoneDescriptor& Station : ZoneDescriptors)
	{
		SpawnStationPlatformAndArch(Station);
	}

	BuildStation0_StartAndOverview();
	BuildStation1_IdentityScoreboardAFK();
	BuildStation2_ReadyGateCountdownHost();
	BuildStation3_RealDisconnectReconnect();
	BuildStation4_WorldPingAndMandatoryVote();
	BuildStation5_ChatFadeCommandsSave();

	BuildRearStationB1_ModerationAndHostAuthority();
	BuildRearStationB2_PingWheelOffScreenAndStyles();
	BuildRearStationB3_ReconnectGameplaySnapshot();
	BuildRearStationB4_SpectatorDeployAndNetHealth();
}

void AMNA_LevelArenaBuilder::ClearSpawnedArenaActors()
{
	for (AMNA_LevelWorldPingBeacon* Beacon : ActivePingBeaconActors)
	{
		if (IsValid(Beacon)) Beacon->Destroy();
	}
	ActivePingBeaconActors.Empty();

	for (AActor* Spawned : SpawnedArenaActors)
	{
		if (IsValid(Spawned)) Spawned->Destroy();
	}
	SpawnedArenaActors.Empty();

	// Also clean any MNA_ArenaGenerated-tagged actors loaded from disk across editor/map reloads
	if (UWorld* World = GetWorld())
	{
		TArray<AActor*> TaggedActors;
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			AActor* Candidate = *It;
			if (IsValid(Candidate) && Candidate != this && !Candidate->IsActorBeingDestroyed() &&
				Candidate->ActorHasTag(MNA_ArenaConstants::ArenaGeneratedTag))
			{
				TaggedActors.Add(Candidate);
			}
		}
		for (AActor* OldActor : TaggedActors)
		{
			if (IsValid(OldActor)) OldActor->Destroy();
		}
	}

	CachedConsoles.Empty();
	ConsoleByActionCache.Empty();
}

void AMNA_LevelArenaBuilder::EnsureArenaLighting()
{
	UWorld* World = GetWorld();
	if (!World || IsRunningDedicatedServer()) return;

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	if (!HasAuthority()) Params.ObjectFlags |= RF_Transient;

	auto RegisterGeneratedLight = [this](AActor* LightActor)
	{
		if (!LightActor) return;
		LightActor->Tags.AddUnique(MNA_ArenaConstants::ArenaGeneratedTag);
		SpawnedArenaActors.Add(LightActor);
	};

	ADirectionalLight* FoundSun = nullptr;
	for (TActorIterator<ADirectionalLight> It(World); It; ++It)
	{
		if (IsValid(*It) && !It->IsActorBeingDestroyed())
		{
			FoundSun = *It;
			break;
		}
	}
	if (!FoundSun)
	{
		FoundSun = World->SpawnActor<ADirectionalLight>(FVector(4500.0f, 0.0f, 1600.0f), FRotator(-52.0f, -28.0f, 0.0f), Params);
		RegisterGeneratedLight(FoundSun);
	}
	if (FoundSun)
	{
		if (UDirectionalLightComponent* LightComp = Cast<UDirectionalLightComponent>(FoundSun->GetLightComponent()))
		{
			LightComp->SetMobility(EComponentMobility::Movable);
			LightComp->SetIntensity(9.5f);
			LightComp->SetLightColor(FLinearColor(1.0f, 0.97f, 0.92f));
			LightComp->SetAtmosphereSunLight(true);
		}
	}

	bool bHasSkyAtmosphere = false;
	for (TActorIterator<ASkyAtmosphere> It(World); It; ++It)
	{
		if (IsValid(*It) && !It->IsActorBeingDestroyed())
		{
			bHasSkyAtmosphere = true;
			break;
		}
	}
	if (!bHasSkyAtmosphere)
	{
		if (ASkyAtmosphere* Atmo = World->SpawnActor<ASkyAtmosphere>(FVector(4500.0f, 0.0f, 0.0f), FRotator::ZeroRotator, Params))
		{
			RegisterGeneratedLight(Atmo);
		}
	}

	ASkyLight* FoundSky = nullptr;
	for (TActorIterator<ASkyLight> It(World); It; ++It)
	{
		if (IsValid(*It) && !It->IsActorBeingDestroyed())
		{
			FoundSky = *It;
			break;
		}
	}
	if (!FoundSky)
	{
		FoundSky = World->SpawnActor<ASkyLight>(FVector(4500.0f, 0.0f, 1200.0f), FRotator::ZeroRotator, Params);
		RegisterGeneratedLight(FoundSky);
	}
	if (FoundSky)
	{
		if (USkyLightComponent* SkyComp = FoundSky->GetLightComponent())
		{
			SkyComp->SetMobility(EComponentMobility::Movable);
			SkyComp->SetIntensity(2.2f);
			SkyComp->SetRealTimeCapture(true);
			SkyComp->RecaptureSky();
		}
	}

	bool bHasHeightFog = false;
	for (TActorIterator<AExponentialHeightFog> It(World); It; ++It)
	{
		if (IsValid(*It) && !It->IsActorBeingDestroyed())
		{
			bHasHeightFog = true;
			break;
		}
	}
	if (!bHasHeightFog)
	{
		if (AExponentialHeightFog* Fog = World->SpawnActor<AExponentialHeightFog>(FVector(4500.0f, 0.0f, 150.0f), FRotator::ZeroRotator, Params))
		{
			if (UExponentialHeightFogComponent* FogComp = Fog->GetComponent())
			{
				FogComp->SetFogDensity(0.0035f);
			}
			RegisterGeneratedLight(Fog);
		}
	}
}

void AMNA_LevelArenaBuilder::BuildCorridorStructureAndRails()
{
	SpawnStaticDecorationBox(
		FVector(900.0f, 0.0f, -30.0f),
		FRotator::ZeroRotator,
		FVector(182.0f, 18.0f, 0.60f),
		FLinearColor(0.08f, 0.11f, 0.16f, 1.0f),
		true);

	SpawnStaticDecorationBox(
		FVector(4900.0f, 0.0f, 0.8f),
		FRotator::ZeroRotator,
		FVector(98.0f, 1.25f, 0.015f),
		FLinearColor(0.14f, 0.34f, 0.52f, 1.0f),
		false);

	SpawnStaticDecorationBox(
		FVector(-4100.0f, 0.0f, 0.8f),
		FRotator::ZeroRotator,
		FVector(80.0f, 1.45f, 0.018f),
		FLinearColor(0.24f, 0.56f, 0.86f, 1.0f),
		false);

	const FLinearColor RailWallColor(0.11f, 0.15f, 0.22f, 1.0f);
	const FLinearColor RailTrimColor(0.20f, 0.62f, 0.92f, 1.0f);

	SpawnStaticDecorationBox(FVector(900.0f, -890.0f, 46.0f), FRotator::ZeroRotator, FVector(182.0f, 0.20f, 0.92f), RailWallColor, true);
	SpawnStaticDecorationBox(FVector(900.0f, -890.0f, 95.0f), FRotator::ZeroRotator, FVector(182.0f, 0.24f, 0.07f), RailTrimColor, false);

	SpawnStaticDecorationBox(FVector(900.0f, 890.0f, 46.0f), FRotator::ZeroRotator, FVector(182.0f, 0.20f, 0.92f), RailWallColor, true);
	SpawnStaticDecorationBox(FVector(900.0f, 890.0f, 95.0f), FRotator::ZeroRotator, FVector(182.0f, 0.24f, 0.07f), RailTrimColor, false);

	SpawnStaticDecorationBox(FVector(-8190.0f, 0.0f, 52.0f), FRotator::ZeroRotator, FVector(0.20f, 18.0f, 1.04f), RailWallColor, true);
	SpawnStaticDecorationBox(FVector(-8190.0f, 0.0f, 106.0f), FRotator::ZeroRotator, FVector(0.24f, 18.0f, 0.08f), FLinearColor(0.68f, 0.38f, 0.98f, 1.0f), false);

	SpawnStaticDecorationBox(FVector(9990.0f, 0.0f, 52.0f), FRotator::ZeroRotator, FVector(0.20f, 18.0f, 1.04f), RailWallColor, true);
	SpawnStaticDecorationBox(FVector(9990.0f, 0.0f, 106.0f), FRotator::ZeroRotator, FVector(0.24f, 18.0f, 0.08f), RailTrimColor, false);

	for (int32 Idx = 0; Idx < 5; ++Idx)
	{
		if (!ZoneDescriptors.IsValidIndex(Idx + 1)) continue;
		const FMNA_ShowcaseZoneDescriptor& NextStation = ZoneDescriptors[Idx + 1];
		const float MidX = static_cast<float>(Idx) * MNA_ArenaConstants::StationSpacingX + 900.0f;

		SpawnStaticDecorationBox(
			FVector(MidX, 0.0f, 2.0f),
			FRotator::ZeroRotator,
			FVector(4.4f, 2.2f, 0.03f),
			NextStation.AccentColor * 0.85f,
			false);

		SpawnWorldBanner(
			FVector(MidX, -650.0f, 130.0f),
			FRotator(0.0f, 168.0f, 0.0f),
			FString::Printf(TEXT("-> 下一站：第 %d 站"), NextStation.ZoneIndex),
			NextStation.ZoneTitle,
			TEXT("沿正前方直线走廊继续前进"),
			NextStation.AccentColor,
			0.30f);
	}

	for (int32 RearStep = 1; RearStep <= 4; ++RearStep)
	{
		const int32 ZoneIdx = 5 + RearStep;
		if (!ZoneDescriptors.IsValidIndex(ZoneIdx)) continue;
		const FMNA_ShowcaseZoneDescriptor& NextRear = ZoneDescriptors[ZoneIdx];
		const float MidX = -static_cast<float>(RearStep - 1) * MNA_ArenaConstants::StationSpacingX - 900.0f;

		SpawnStaticDecorationBox(
			FVector(MidX, 0.0f, 2.0f),
			FRotator::ZeroRotator,
			FVector(4.4f, 2.2f, 0.03f),
			NextRear.AccentColor * 0.90f,
			false);

		SpawnWorldBanner(
			FVector(MidX, 650.0f, 130.0f),
			FRotator(0.0f, -12.0f, 0.0f),
			FString::Printf(TEXT("<- 后向扩展：后 %d 站"), RearStep),
			NextRear.ZoneTitle,
			TEXT("沿后向 (-X) 新增功能走廊直行即达"),
			NextRear.AccentColor,
			0.30f);
	}
}

void AMNA_LevelArenaBuilder::SpawnStationPlatformAndArch(const FMNA_ShowcaseZoneDescriptor& Station)
{
	const FVector C = Station.CenterLocation;
	const bool bIsRearStation = (C.X < -100.0f);

	SpawnStaticDecorationBox(
		C + FVector(0.0f, 0.0f, 2.0f),
		FRotator::ZeroRotator,
		FVector(12.8f, 16.4f, 0.04f),
		FLinearColor(0.11f, 0.15f, 0.22f, 1.0f),
		true);

	SpawnStaticDecorationBox(C + FVector(640.0f, 0.0f, 5.0f), FRotator::ZeroRotator, FVector(0.22f, 16.4f, 0.04f), Station.AccentColor, false);
	SpawnStaticDecorationBox(C + FVector(-640.0f, 0.0f, 5.0f), FRotator::ZeroRotator, FVector(0.22f, 16.4f, 0.04f), Station.AccentColor, false);
	SpawnStaticDecorationBox(C + FVector(0.0f, 820.0f, 5.0f), FRotator::ZeroRotator, FVector(12.8f, 0.22f, 0.04f), Station.AccentColor, false);
	SpawnStaticDecorationBox(C + FVector(0.0f, -820.0f, 5.0f), FRotator::ZeroRotator, FVector(12.8f, 0.22f, 0.04f), Station.AccentColor, false);

	const float ArchOffsetX = bIsRearStation ? 520.0f : -520.0f;
	SpawnStaticDecorationBox(C + FVector(ArchOffsetX, -820.0f, 250.0f), FRotator::ZeroRotator, FVector(0.32f, 0.32f, 5.0f), Station.AccentColor * 0.75f, true);
	SpawnStaticDecorationBox(C + FVector(ArchOffsetX, 820.0f, 250.0f), FRotator::ZeroRotator, FVector(0.32f, 0.32f, 5.0f), Station.AccentColor * 0.75f, true);
	SpawnStaticDecorationBox(C + FVector(ArchOffsetX, 0.0f, 505.0f), FRotator::ZeroRotator, FVector(0.38f, 16.8f, 0.28f), Station.AccentColor, false);

	const FVector SignOffset = bIsRearStation ? FVector(-210.0f, 430.0f, 4.0f) : FVector(210.0f, -430.0f, 4.0f);
	const FRotator SignRot = bIsRearStation ? FRotator(0.0f, -14.0f, 0.0f) : FRotator(0.0f, 166.0f, 0.0f);
	SpawnSignboard(
		Station.ZoneIndex,
		C + SignOffset,
		SignRot,
		Station.ZoneTitle,
		Station.ZoneSummary,
		Station.AccentColor);
}

void AMNA_LevelArenaBuilder::BuildStation0_StartAndOverview()
{
	UWorld* World = GetWorld();
	if (!World || !ZoneDescriptors.IsValidIndex(0)) return;
	const FMNA_ShowcaseZoneDescriptor& S0 = ZoneDescriptors[0];

	TArray<APlayerStart*> OldStarts;
	for (TActorIterator<APlayerStart> It(World); It; ++It)
	{
		if (IsValid(*It) && !It->IsActorBeingDestroyed()) OldStarts.Add(*It);
	}
	for (APlayerStart* OldPS : OldStarts)
	{
		OldPS->Destroy();
	}

	const float SpawnY[4] = { -270.0f, -90.0f, 90.0f, 270.0f };
	const FLinearColor SpawnColors[4] = {
		FLinearColor(0.16f, 0.75f, 1.0f, 1.0f),
		FLinearColor(0.20f, 0.92f, 0.52f, 1.0f),
		FLinearColor(1.0f, 0.72f, 0.18f, 1.0f),
		FLinearColor(0.82f, 0.42f, 1.0f, 1.0f)
	};

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	for (int32 SlotIdx = 0; SlotIdx < 4; ++SlotIdx)
	{
		const FVector PadPos(-380.0f, SpawnY[SlotIdx], 5.5f);
		SpawnStaticDecorationBox(PadPos, FRotator::ZeroRotator, FVector(1.35f, 1.35f, 0.04f), SpawnColors[SlotIdx], false);

		if (APlayerStart* PS = World->SpawnActor<APlayerStart>(
			FVector(-380.0f, SpawnY[SlotIdx], 102.0f),
			FRotator(0.0f, 0.0f, 0.0f),
			SpawnParams))
		{
			PS->PlayerStartTag = FName(*FString::Printf(TEXT("MNA_%dP"), SlotIdx + 1));
			PS->Tags.AddUnique(MNA_ArenaConstants::ArenaGeneratedTag);
			SpawnedArenaActors.Add(PS);
		}
	}

	SpawnWorldBanner(
		FVector(-535.0f, 0.0f, 365.0f),
		FRotator(0.0f, 0.0f, 0.0f),
		TEXT("<- 新增功能后向扩展走廊（后 1 站 ~ 后 4 站 · 无需重走第 1~5 站！）"),
		TEXT("直达：商业级敏感词与房主最高权限 -> [V] 5扇区轮盘与边缘箭头 -> 重连玩法状态快照 -> 观战部署与弱网告警"),
		TEXT("直接穿过本拱门沿 -X 方向直行即可逐站体验全部新增内容！"),
		FLinearColor(0.96f, 0.64f, 0.18f, 1.0f),
		0.32f);

	SpawnWorldBanner(
		FVector(240.0f, 0.0f, 365.0f),
		FRotator(0.0f, 180.0f, 0.0f),
		TEXT("1P ~ 4P 双向联机枢纽（前方第 1~5 站已测完？请直接【转身向后 -X】！）"),
		TEXT("身后拱门直通后 1~后 4 站：敏感词与房主权限 · [V] 标点轮盘与边缘箭头 · 重连状态快照 · 观战部署与弱网告警"),
		TEXT("也可随时按 [C] 一键跳站传送，按 [H] 打开房主最高权限面板"),
		S0.AccentColor,
		0.30f);

	SpawnConsole(
		0,
		S0.CenterLocation + FVector(80.0f, 300.0f, 4.0f),
		FRotator(0.0f, -154.0f, 0.0f),
		EMNA_LevelConsoleAction::OpenControlCenterUI,
		TEXT("打开全屏插件设置中心（快捷键 C）"),
		TEXT("实时调节全插件所有联机参数、投票开关、淡出倍率及一键跳站传送"),
		S0.AccentColor);

	SpawnConsole(
		0,
		S0.CenterLocation + FVector(280.0f, 560.0f, 4.0f),
		FRotator(0.0f, -154.0f, 0.0f),
		EMNA_LevelConsoleAction::ToggleLobbyHUDPanel,
		TEXT("打开 / 关闭准备大厅面板（快捷键 L）"),
		TEXT("查看房间真实在线玩家列表、切换已准备状态、执行房主开局与移交"),
		FLinearColor(0.22f, 0.90f, 0.62f, 1.0f));
}

void AMNA_LevelArenaBuilder::BuildStation1_IdentityScoreboardAFK()
{
	if (!ZoneDescriptors.IsValidIndex(1)) return;
	const FMNA_ShowcaseZoneDescriptor& S1 = ZoneDescriptors[1];

	SpawnConsole(
		1,
		S1.CenterLocation + FVector(80.0f, 300.0f, 4.0f),
		FRotator(0.0f, -154.0f, 0.0f),
		EMNA_LevelConsoleAction::ToggleLocalPlayerAFK,
		TEXT("切换当前窗口玩家的【暂离 AFK】状态（快捷键 K）"),
		TEXT("切换后从另一个窗口观察本角色头顶铭牌与 [Tab] 计分板立刻同步 [暂离] 状态"),
		S1.AccentColor);

	SpawnConsole(
		1,
		S1.CenterLocation + FVector(280.0f, 560.0f, 4.0f),
		FRotator(0.0f, -154.0f, 0.0f),
		EMNA_LevelConsoleAction::RandomizeSanitizedNickname,
		TEXT("随机更换当前玩家测试昵称（含非法字符过滤演示）"),
		TEXT("自动使用带 ? & = # 非法字符的原始测试昵称请求服务端清洗并全服广播更新"),
		FLinearColor(0.28f, 0.82f, 1.0f, 1.0f));
}

void AMNA_LevelArenaBuilder::BuildStation2_ReadyGateCountdownHost()
{
	if (!ZoneDescriptors.IsValidIndex(2)) return;
	const FMNA_ShowcaseZoneDescriptor& S2 = ZoneDescriptors[2];

	SpawnConsole(
		2,
		S2.CenterLocation + FVector(-30.0f, 220.0f, 4.0f),
		FRotator(0.0f, -152.0f, 0.0f),
		EMNA_LevelConsoleAction::ToggleLocalPlayerReady,
		TEXT("切换当前窗口玩家的【已准备 / 未准备】状态"),
		TEXT("在各真实窗口分别切换准备状态；倒计时期间取消准备可验证倒计时立即自动中止"),
		FLinearColor(0.24f, 0.92f, 0.52f, 1.0f));

	SpawnConsole(
		2,
		S2.CenterLocation + FVector(130.0f, 390.0f, 4.0f),
		FRotator(0.0f, -152.0f, 0.0f),
		EMNA_LevelConsoleAction::HostToggleReadyCountdown,
		TEXT("【房主操作】启动 / 取消 5 秒全员开局倒计时"),
		TEXT("有人未准备时将被门禁拦截提示；全员已准备后启动 5 秒开局倒计时"),
		S2.AccentColor);

	SpawnConsole(
		2,
		S2.CenterLocation + FVector(290.0f, 560.0f, 4.0f),
		FRotator(0.0f, -152.0f, 0.0f),
		EMNA_LevelConsoleAction::HostTransferToNextPlayer,
		TEXT("【房主操作】将房主权限移交给下一位在线真实玩家"),
		TEXT("将大厅房主身份权威移交给窗口 2 等下一位真实在线玩家"),
		FLinearColor(0.95f, 0.45f, 0.24f, 1.0f));

	SpawnConsole(
		2,
		S2.CenterLocation + FVector(450.0f, 730.0f, 4.0f),
		FRotator(0.0f, -152.0f, 0.0f),
		EMNA_LevelConsoleAction::OpenHostAdminPanel,
		TEXT("打开【房主最高权限管控中心】（快捷键 H：踢出/拉黑封禁/禁言禁标点/修改房间基础设置）"),
		TEXT("房主可限制指定玩家发言/标点/投票、改锁房/最大人数/慢速模式、踢人或拉黑封禁（含解除拉黑）"),
		FLinearColor(1.0f, 0.78f, 0.12f, 1.0f));
}

void AMNA_LevelArenaBuilder::BuildStation3_RealDisconnectReconnect()
{
	if (!ZoneDescriptors.IsValidIndex(3)) return;
	const FMNA_ShowcaseZoneDescriptor& S3 = ZoneDescriptors[3];

	const FVector StageCenter = S3.CenterLocation + FVector(-40.0f, 35.0f, 0.0f);
	SpawnStaticDecorationBox(
		StageCenter + FVector(0.0f, 0.0f, 6.5f),
		FRotator::ZeroRotator,
		FVector(3.40f, 3.40f, 0.06f),
		FLinearColor(1.0f, 0.78f, 0.06f, 1.0f),
		true);

	SpawnStaticDecorationBox(
		StageCenter + FVector(0.0f, 0.0f, 10.0f),
		FRotator::ZeroRotator,
		FVector(2.75f, 2.75f, 0.04f),
		FLinearColor(1.0f, 0.92f, 0.22f, 1.0f),
		true);

	SpawnWorldBanner(
		StageCenter + FVector(0.0f, 0.0f, 205.0f),
		FRotator(0.0f, 180.0f, 0.0f),
		TEXT("【断线保留测试站台】"),
		TEXT("请让【客户端窗口 2】站在此黄色站台中央停下 -> 再用窗口 2 对右侧 1 号控制台按 [E] 断线"),
		TEXT("窗口 1 可亲眼看到角色留在原地；随后切回窗口 2 按 [F6] 一键重连夺回原角色！"),
		FLinearColor(1.0f, 0.88f, 0.16f, 1.0f),
		0.32f);

	SpawnConsole(
		3,
		S3.CenterLocation + FVector(20.0f, 330.0f, 4.0f),
		FRotator(0.0f, -152.0f, 0.0f),
		EMNA_LevelConsoleAction::ClientDisconnectSelf,
		TEXT("【客户端窗口专用】断开当前窗口连接（断线后按 F6 一键重连）"),
		TEXT("断开客户端窗口与服务器的真实连接，触发服务端原地保留黄色站台上的角色"),
		FLinearColor(1.0f, 0.46f, 0.16f, 1.0f));

	SpawnConsole(
		3,
		S3.CenterLocation + FVector(210.0f, 525.0f, 4.0f),
		FRotator(0.0f, -152.0f, 0.0f),
		EMNA_LevelConsoleAction::ReconnectToSavedServer,
		TEXT("【断线状态专用】一键重连回本机服务器（快捷键 F6）"),
		TEXT("断线窗口按 [F6] 或按此控制台即可连回本机监听端口，直接夺回原位置角色"),
		FLinearColor(0.20f, 0.95f, 0.52f, 1.0f));

	SpawnConsole(
		3,
		S3.CenterLocation + FVector(400.0f, 720.0f, 4.0f),
		FRotator(0.0f, -152.0f, 0.0f),
		EMNA_LevelConsoleAction::HostClearDisconnectedPawns,
		TEXT("【房主操作】立即清空所有断线保留中的角色快照"),
		TEXT("无需等待宽限期结束，立即由房主服务端销毁并清空所有断线保留角色"),
		FLinearColor(0.92f, 0.28f, 0.28f, 1.0f));
}

void AMNA_LevelArenaBuilder::BuildStation4_WorldPingAndMandatoryVote()
{
	UWorld* World = GetWorld();
	if (!World || !ZoneDescriptors.IsValidIndex(4)) return;
	const FMNA_ShowcaseZoneDescriptor& S4 = ZoneDescriptors[4];

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	if (AMNA_LevelTimeSpinner* Spinner = World->SpawnActor<AMNA_LevelTimeSpinner>(
		S4.CenterLocation + FVector(260.0f, -20.0f, 4.0f),
		FRotator(0.0f, 180.0f, 0.0f),
		SpawnParams))
	{
		Spinner->Tags.AddUnique(MNA_ArenaConstants::ArenaGeneratedTag);
		SpawnedArenaActors.Add(Spinner);
	}

	const FVector WallBase = S4.CenterLocation + FVector(490.0f, 430.0f, 4.0f);
	const FRotator WallRot(0.0f, 162.0f, 0.0f);

	SpawnStaticDecorationBox(
		WallBase + FVector(0.0f, 0.0f, 165.0f),
		WallRot,
		FVector(0.28f, 4.80f, 3.20f),
		FLinearColor(0.07f, 0.10f, 0.16f, 1.0f),
		true);

	const FLinearColor TargetColors[5] = {
		FLinearColor(0.15f, 0.80f, 1.0f, 1.0f),
		FLinearColor(1.0f, 0.20f, 0.18f, 1.0f),
		FLinearColor(1.0f, 0.82f, 0.16f, 1.0f),
		FLinearColor(0.20f, 0.95f, 0.42f, 1.0f),
		FLinearColor(0.78f, 0.36f, 1.0f, 1.0f)
	};
	for (int32 i = 0; i < 5; ++i)
	{
		const float OffsetY = (static_cast<float>(i) - 2.0f) * 86.0f;
		const FVector LocalOffset = WallRot.RotateVector(FVector(18.0f, OffsetY, 165.0f));
		SpawnStaticDecorationBox(
			WallBase + LocalOffset,
			WallRot,
			FVector(0.10f, 0.68f, 1.85f),
			TargetColors[i],
			true);
	}

	SpawnWorldBanner(
		WallBase + FVector(-20.0f, 0.0f, 368.0f),
		WallRot,
		TEXT("【5 类差异化 3D 战术标点瞄准靶墙】"),
		TEXT("先按 [1]~[5] 切换 5 种标点类型（仅切换不直接放置） -> 再将准星对准目标按 [G] 放置标点！"),
		TEXT("对比 5 种独特 3D 造型与高饱和配色，并操控角色走近贴紧标点验证距离归零（0.0m）"),
		S4.AccentColor,
		0.31f);

	SpawnConsole(
		4,
		S4.CenterLocation + FVector(-40.0f, 240.0f, 4.0f),
		FRotator(0.0f, -150.0f, 0.0f),
		EMNA_LevelConsoleAction::StartMandatoryUnanimousVote,
		TEXT("发起【强制暂停投票：全员一致同意】（暂停时间 · 全员锁屏必投 · 无时限）"),
		TEXT("观察前方旋转转盘瞬间静止！所有窗口全屏锁死必投，全员投完立即解锁并恢复时间"),
		FLinearColor(0.92f, 0.32f, 1.0f, 1.0f));

	SpawnConsole(
		4,
		S4.CenterLocation + FVector(150.0f, 465.0f, 4.0f),
		FRotator(0.0f, -150.0f, 0.0f),
		EMNA_LevelConsoleAction::StartMandatoryMajorityVote,
		TEXT("发起【强制暂停投票：过半数通过】（暂停时间 · 全员锁屏必投 · 无时限）"),
		TEXT("暂停世界时间并锁定全员屏幕，待全部在线玩家完成投票后按过半数规则结算"),
		S4.AccentColor);

	SpawnConsole(
		4,
		S4.CenterLocation + FVector(340.0f, 690.0f, 4.0f),
		FRotator(0.0f, -150.0f, 0.0f),
		EMNA_LevelConsoleAction::StartStandardTimedVote,
		TEXT("发起【常规限时投票（对比）】（不暂停时间 · 边走边按 F8 赞成 / F9 反对）"),
		TEXT("对比非阻塞限时投票：前方转盘保持旋转，玩家可边跑边按 [F8] 赞成 / [F9] 反对"),
		FLinearColor(0.25f, 0.78f, 1.0f, 1.0f));
}

void AMNA_LevelArenaBuilder::BuildStation5_ChatFadeCommandsSave()
{
	if (!ZoneDescriptors.IsValidIndex(5)) return;
	const FMNA_ShowcaseZoneDescriptor& S5 = ZoneDescriptors[5];

	SpawnConsole(
		5,
		S5.CenterLocation + FVector(0.0f, 250.0f, 4.0f),
		FRotator(0.0f, -152.0f, 0.0f),
		EMNA_LevelConsoleAction::OpenChatModerationSampleGuide,
		TEXT("打开高对比度聊天框并查看【敏感词/禁外语/禁URL/防刷屏】实测样例"),
		TEXT("在本地聊天框推送 4 大商业级聊天审查测试样例（f.u.c.k / 傻 逼 / Привет / www.baidu.com / test。com）并自动聚焦输入框"),
		FLinearColor(0.20f, 0.78f, 1.0f, 1.0f));

	SpawnConsole(
		5,
		S5.CenterLocation + FVector(190.0f, 475.0f, 4.0f),
		FRotator(0.0f, -152.0f, 0.0f),
		EMNA_LevelConsoleAction::SendFadeTestAnnouncement,
		TEXT("发送一条全服测试消息（不碰键盘等待 6 秒，观察聊天文字自动淡出消失）"),
		TEXT("发送后静置约 6~7 秒观察左下角聊天框平滑淡出隐藏，再按 [Enter] 验证历史完整重现"),
		S5.AccentColor);

	SpawnConsole(
		5,
		S5.CenterLocation + FVector(380.0f, 700.0f, 4.0f),
		FRotator(0.0f, -152.0f, 0.0f),
		EMNA_LevelConsoleAction::RunSaveGameRoundTripCheck,
		TEXT("【房主操作】执行服务端会话快照保存与读档回环校验"),
		TEXT("在隔离临时槽位上对当前房间名册与客户端存档执行双轨 SaveGame 回环一致性校验"),
		FLinearColor(0.28f, 0.95f, 0.58f, 1.0f));
}

void AMNA_LevelArenaBuilder::BuildRearStationB1_ModerationAndHostAuthority()
{
	if (!ZoneDescriptors.IsValidIndex(6)) return;
	const FMNA_ShowcaseZoneDescriptor& B1 = ZoneDescriptors[6];
	const FRotator RearConsoleRot(0.0f, 28.0f, 0.0f);

	SpawnWorldBanner(
		B1.CenterLocation + FVector(-420.0f, 0.0f, 265.0f),
		FRotator(0.0f, 0.0f, 0.0f),
		TEXT("后 1 站：商业级聊天内容审查 & 房主最高权限管控专站"),
		TEXT("内置开源敏感词库 + AC 自动机抗变形拆字 · 严限中/英/Emoji · 零漏网 URL 拦截 · 刷屏自动禁言"),
		TEXT("按 [H] 或 2 号台打开房主最高权限面板：踢出 / 拉黑拦截重连 / 禁言禁标点禁投票 / 锁房改上限"),
		B1.AccentColor,
		0.31f);

	SpawnConsole(
		6,
		B1.CenterLocation + FVector(160.0f, -280.0f, 4.0f),
		RearConsoleRot,
		EMNA_LevelConsoleAction::RunCommercialModerationSelfCheck,
		TEXT("1 号台：一键运行【商业级聊天审查 6 维实况自检】+ 打开测试输入框"),
		TEXT("当场校验敏感词拆字变形、Scunthorpe 抗误伤、俄韩日外语拦截、混淆 URL 拦截并打开高对比度输入框"),
		FLinearColor(0.20f, 0.86f, 0.96f, 1.0f));

	SpawnConsole(
		6,
		B1.CenterLocation + FVector(-80.0f, -490.0f, 4.0f),
		RearConsoleRot,
		EMNA_LevelConsoleAction::RearOpenHostAdminCenter,
		TEXT("2 号台：👑 打开【房主最高权限管控中心】（快捷键 H）"),
		TEXT("房主可执行踢出、拉黑封禁（PreLogin 登录前拦截重连）、禁言/禁标点/禁投票、修改锁房与最大人数"),
		FLinearColor(0.98f, 0.72f, 0.14f, 1.0f));

	SpawnConsole(
		6,
		B1.CenterLocation + FVector(-320.0f, -700.0f, 4.0f),
		RearConsoleRot,
		EMNA_LevelConsoleAction::RearHostTransferPrivilege,
		TEXT("3 号台：【房主操作】一键将房主最高权限移交给下一窗口"),
		TEXT("移交后对比：原窗口按 [C] 变为普通客户端只读保护，新房主窗口立即获得完整参数与管控最高权限"),
		FLinearColor(0.76f, 0.44f, 1.0f, 1.0f));
}

void AMNA_LevelArenaBuilder::BuildRearStationB2_PingWheelOffScreenAndStyles()
{
	if (!ZoneDescriptors.IsValidIndex(7)) return;
	const FMNA_ShowcaseZoneDescriptor& B2 = ZoneDescriptors[7];
	const FRotator RearConsoleRot(0.0f, 28.0f, 0.0f);

	const FLinearColor TargetColors[5] = {
		FLinearColor(0.12f, 0.84f, 1.0f, 1.0f),
		FLinearColor(1.0f, 0.22f, 0.24f, 1.0f),
		FLinearColor(1.0f, 0.78f, 0.14f, 1.0f),
		FLinearColor(0.18f, 0.95f, 0.46f, 1.0f),
		FLinearColor(0.74f, 0.40f, 1.0f, 1.0f)
	};
	for (int32 PillarIdx = 0; PillarIdx < 5; ++PillarIdx)
	{
		const float OffsetY = -360.0f + static_cast<float>(PillarIdx) * 180.0f;
		SpawnStaticDecorationBox(
			B2.CenterLocation + FVector(-460.0f, OffsetY, 110.0f),
			FRotator::ZeroRotator,
			FVector(0.45f, 1.15f, 2.20f),
			TargetColors[PillarIdx],
			true);
	}

	SpawnWorldBanner(
		B2.CenterLocation + FVector(-450.0f, 0.0f, 305.0f),
		FRotator(0.0f, 0.0f, 0.0f),
		TEXT("后 2 站：长按 [V] 呼出 5 扇区战术轮盘 -> 划向扇区松开立即落标！"),
		TEXT("房主按 1 号台环绕生成全部 5 种信标 -> 原地转身背对信标，观察屏幕四周 2D 边缘追踪箭头与实时米数"),
		TEXT("房主按 2 号台实时热切换全局默认标点样式预设（Project Settings -> MultiNetArch 亦可持久配置）"),
		B2.AccentColor,
		0.31f);

	SpawnConsole(
		7,
		B2.CenterLocation + FVector(160.0f, -280.0f, 4.0f),
		RearConsoleRot,
		EMNA_LevelConsoleAction::SpawnSurroundFivePingShowcase,
		TEXT("1 号台：【房主操作】环绕生成【全部 5 种 3D 战术信标】（转身看边缘 2D 箭头！）"),
		TEXT("在当前站点四周生成位置/危险/物资/支援/确认 5 座 3D 信标，背对信标即可验证 2D 边缘方向箭头"),
		FLinearColor(0.18f, 0.85f, 1.0f, 1.0f));

	SpawnConsole(
		7,
		B2.CenterLocation + FVector(-80.0f, -490.0f, 4.0f),
		RearConsoleRot,
		EMNA_LevelConsoleAction::CycleWorldPingStyleThemePreset,
		TEXT("2 号台：【房主操作】循环切换【全局默认标点样式主题预设】"),
		TEXT("在【标准战术 / 赛博霓虹 / 巨型高对比】3 套默认样式间切换并同步全场客户端即时刷新"),
		FLinearColor(0.96f, 0.62f, 0.18f, 1.0f));

	SpawnConsole(
		7,
		B2.CenterLocation + FVector(-320.0f, -700.0f, 4.0f),
		RearConsoleRot,
		EMNA_LevelConsoleAction::ClearAllActiveWorldPings,
		TEXT("3 号台：【房主操作】一键清空全场所有 3D 战术标点"),
		TEXT("清除当前所有激活中的世界标点，方便重新使用 [V] 轮盘或 [1~5]+[G] 测试"),
		FLinearColor(0.88f, 0.34f, 0.36f, 1.0f));
}

void AMNA_LevelArenaBuilder::BuildRearStationB3_ReconnectGameplaySnapshot()
{
	if (!ZoneDescriptors.IsValidIndex(8)) return;
	const FMNA_ShowcaseZoneDescriptor& B3 = ZoneDescriptors[8];
	const FRotator RearConsoleRot(0.0f, 28.0f, 0.0f);

	SpawnStaticDecorationBox(
		B3.CenterLocation + FVector(0.0f, 60.0f, 7.0f),
		FRotator::ZeroRotator,
		FVector(3.4f, 3.4f, 0.06f),
		FLinearColor(0.14f, 0.88f, 0.62f, 1.0f),
		false);

	SpawnWorldBanner(
		B3.CenterLocation + FVector(-410.0f, 60.0f, 265.0f),
		FRotator(0.0f, 0.0f, 0.0f),
		TEXT("后 3 站：【断线重连玩法状态快照交接】翠绿实测站台"),
		TEXT("1 号台领 +250 积分与 1880 金币传说步枪 -> 客户端窗口 2 在 2 号台断线 -> 按 [F6] 重连"),
		TEXT("重连生成全新 PlayerState 后按 3 号台核验：积分与 SaveGame 自定义属性字典 100% 自动恢复！"),
		B3.AccentColor,
		0.31f);

	SpawnConsole(
		8,
		B3.CenterLocation + FVector(160.0f, -280.0f, 4.0f),
		RearConsoleRot,
		EMNA_LevelConsoleAction::GrantReconnectTestGameplayState,
		TEXT("1 号台：发放【+250 积分 + 1880 金币 + 传说步枪 + 3级护盾】测试状态"),
		TEXT("向当前窗口玩家的 PlayerState::Score 与 SavedGameplayAttributes 写入完整玩法数据"),
		FLinearColor(0.22f, 0.92f, 0.60f, 1.0f));

	SpawnConsole(
		8,
		B3.CenterLocation + FVector(-80.0f, -490.0f, 4.0f),
		RearConsoleRot,
		EMNA_LevelConsoleAction::RearClientDisconnectForSnapshotTest,
		TEXT("2 号台：【客户端窗口 2 按 E】携带当前积分装备主动断线（按 F6 重连）"),
		TEXT("断开连接时服务端自动捕获 FMNA_ReconnectPlayerSnapshot（位置 + 积分 + SaveGame 属性）"),
		FLinearColor(1.0f, 0.76f, 0.16f, 1.0f));

	SpawnConsole(
		8,
		B3.CenterLocation + FVector(-320.0f, -700.0f, 4.0f),
		RearConsoleRot,
		EMNA_LevelConsoleAction::InspectReconnectGameplayState,
		TEXT("3 号台：核验当前玩家【重连后恢复的积分与自定义玩法属性快照】"),
		TEXT("读取当前 PlayerState 积分与金币/主武器/护盾键值并打印核验报告，证实跨重连零丢失"),
		FLinearColor(0.24f, 0.78f, 1.0f, 1.0f));
}

void AMNA_LevelArenaBuilder::BuildRearStationB4_SpectatorDeployAndNetHealth()
{
	if (!ZoneDescriptors.IsValidIndex(9)) return;
	const FMNA_ShowcaseZoneDescriptor& B4 = ZoneDescriptors[9];
	const FRotator RearConsoleRot(0.0f, 28.0f, 0.0f);

	SpawnWorldBanner(
		B4.CenterLocation + FVector(-430.0f, 0.0f, 275.0f),
		FRotator(0.0f, 0.0f, 0.0f),
		TEXT("后 4 站：多人观战视角轮换 · 晚加入待部署席位 & 右上角弱网告警模拟"),
		TEXT("按 [B] 或 1 号台进入观战并用 [Q]/[E] 切队友视角 | 房主先按 2 号台开拦截 -> 客户端进待部署席 -> 房主 3 号台一键派上场"),
		TEXT("房主按 4 号台循环注入 4 档弱网预设（80ms / 180ms / 300ms+12%丢包），观察右上角黄/红弱网告警卡片！"),
		B4.AccentColor,
		0.31f);

	SpawnConsole(
		9,
		B4.CenterLocation + FVector(240.0f, -260.0f, 4.0f),
		RearConsoleRot,
		EMNA_LevelConsoleAction::ToggleLocalSpectatorMode,
		TEXT("1 号台：切换当前窗口【多人观战模式】（快捷键 B，按 Q/E 切队友视角）"),
		TEXT("进入观战后销毁实体角色并锁定在场队友视角，顶部弹出观战横幅，按 [B] 随时重返赛场"),
		FLinearColor(0.56f, 0.44f, 1.0f, 1.0f));

	SpawnConsole(
		9,
		B4.CenterLocation + FVector(30.0f, -420.0f, 4.0f),
		RearConsoleRot,
		EMNA_LevelConsoleAction::HostToggleInGameLateJoinHoldMode,
		TEXT("2 号台：【房主开启】对局晚加入观战拦截（开启后客户端按 E 进入待部署）"),
		TEXT("房主按 E 切换对局中晚加入拦截门禁；开启后普通客户端按 E 模拟中途加入进入待部署观战席！"),
		FLinearColor(0.94f, 0.56f, 0.20f, 1.0f));

	SpawnConsole(
		9,
		B4.CenterLocation + FVector(-180.0f, -580.0f, 4.0f),
		RearConsoleRot,
		EMNA_LevelConsoleAction::HostDeployWaitingSpectatorsNow,
		TEXT("3 号台：【房主操作】一键部署所有【观战待部署】玩家立即上场参战"),
		TEXT("将所有处于 [观战待部署] 席位的玩家一键生成实体角色并恢复完整操控权"),
		FLinearColor(0.20f, 0.90f, 0.58f, 1.0f));

	SpawnConsole(
		9,
		B4.CenterLocation + FVector(-390.0f, -740.0f, 4.0f),
		RearConsoleRot,
		EMNA_LevelConsoleAction::CycleWeakNetSimulationPreset,
		TEXT("4 号台：【房主操作】循环切换 4 档【弱网模拟预设】验证右上角弱网告警 HUD"),
		TEXT("依次切换：轻度波动(80ms) -> 高延迟(180ms) -> 恶劣丢包(300ms+12%) -> 正常网络(自动隐藏)"),
		FLinearColor(0.96f, 0.28f, 0.34f, 1.0f));
}

void AMNA_LevelArenaBuilder::SyncWorldPingBeacons()
{
	if (IsRunningDedicatedServer()) return;
	UWorld* World = GetWorld();
	if (!World) return;

	if (UMNA_DeveloperSettings::GetActiveConfig().bAutoSpawnWorldPingActors)
	{
		if (ActivePingBeaconActors.IsEmpty()) return;
		for (AMNA_LevelWorldPingBeacon* Beacon : ActivePingBeaconActors)
		{
			if (IsValid(Beacon)) Beacon->Destroy();
		}
		ActivePingBeaconActors.Empty();
		return;
	}

	UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(this);
	if (!LobbyState)
	{
		if (ActivePingBeaconActors.IsEmpty()) return;
		for (AMNA_LevelWorldPingBeacon* Beacon : ActivePingBeaconActors)
		{
			if (IsValid(Beacon)) Beacon->Destroy();
		}
		ActivePingBeaconActors.Empty();
		return;
	}

	const TArray<FMNA_WorldPingItem>& ActivePings = LobbyState->GetActiveWorldPings();
	if (ActivePings.IsEmpty() && ActivePingBeaconActors.IsEmpty()) return;

	const double CurrentServerTime = LobbyState->GetServerWorldTimeSecondsSafe();

	for (int32 i = ActivePingBeaconActors.Num() - 1; i >= 0; --i)
	{
		AMNA_LevelWorldPingBeacon* Beacon = ActivePingBeaconActors[i];
		if (!IsValid(Beacon))
		{
			ActivePingBeaconActors.RemoveAt(i);
			continue;
		}
		const bool bStillActive = ActivePings.ContainsByPredicate([Beacon](const FMNA_WorldPingItem& Item)
		{
			return Item.PingId == Beacon->GetTrackedPingId();
		});
		if (!bStillActive)
		{
			Beacon->Destroy();
			ActivePingBeaconActors.RemoveAt(i);
		}
	}

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	for (const FMNA_WorldPingItem& PingItem : ActivePings)
	{
		AMNA_LevelWorldPingBeacon* MatchingBeacon = nullptr;
		for (AMNA_LevelWorldPingBeacon* Candidate : ActivePingBeaconActors)
		{
			if (IsValid(Candidate) && Candidate->GetTrackedPingId() == PingItem.PingId)
			{
				MatchingBeacon = Candidate;
				break;
			}
		}

		if (!MatchingBeacon)
		{
			MatchingBeacon = World->SpawnActor<AMNA_LevelWorldPingBeacon>(
				FVector(PingItem.WorldLocation),
				FRotator::ZeroRotator,
				Params);
			if (MatchingBeacon) ActivePingBeaconActors.Add(MatchingBeacon);
		}

		if (MatchingBeacon)
		{
			MatchingBeacon->UpdateFromPingItem(PingItem, CurrentServerTime);
		}
	}
}

int32 AMNA_LevelArenaBuilder::ResolveNearestZoneIndex(const FVector& WorldLocation) const
{
	if (WorldLocation.X < -900.0f)
	{
		const int32 RearStep = FMath::Clamp(FMath::RoundToInt(-WorldLocation.X / MNA_ArenaConstants::StationSpacingX), 1, 4);
		return 5 + RearStep;
	}
	return FMath::Clamp(FMath::RoundToInt(WorldLocation.X / MNA_ArenaConstants::StationSpacingX), 0, 5);
}

AMNA_LevelActionConsole* AMNA_LevelArenaBuilder::FindConsoleByAction(EMNA_LevelConsoleAction Action) const
{
	if (const TWeakObjectPtr<AMNA_LevelActionConsole>* Cached = ConsoleByActionCache.Find(Action))
	{
		if (Cached->IsValid() && !Cached->Get()->IsActorBeingDestroyed()) return Cached->Get();
	}

	RebuildConsoleCache();
	if (const TWeakObjectPtr<AMNA_LevelActionConsole>* Refreshed = ConsoleByActionCache.Find(Action))
	{
		if (Refreshed->IsValid()) return Refreshed->Get();
	}
	return nullptr;
}

AMNA_LevelSignboard* AMNA_LevelArenaBuilder::SpawnSignboard(
	int32 StationIdx,
	const FVector& Location,
	const FRotator& Rotation,
	const FString& Title,
	const FString& Description,
	const FLinearColor& Color)
{
	UWorld* World = GetWorld();
	if (!World) return nullptr;

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AMNA_LevelSignboard* Board = World->SpawnActor<AMNA_LevelSignboard>(Location, Rotation, Params);
	if (Board)
	{
		Board->ConfigureSignboard(StationIdx, Title, Description, Color);
		Board->Tags.AddUnique(MNA_ArenaConstants::ArenaGeneratedTag);
		SpawnedArenaActors.Add(Board);
	}
	return Board;
}

AMNA_LevelActionConsole* AMNA_LevelArenaBuilder::SpawnConsole(
	int32 StationIdx,
	const FVector& Location,
	const FRotator& Rotation,
	EMNA_LevelConsoleAction Action,
	const FString& Title,
	const FString& Description,
	const FLinearColor& Color)
{
	UWorld* World = GetWorld();
	if (!World) return nullptr;

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AMNA_LevelActionConsole* Console = World->SpawnActor<AMNA_LevelActionConsole>(Location, Rotation, Params);
	if (Console)
	{
		Console->ConfigureConsole(StationIdx, Action, Title, Description, Color);
		Console->Tags.AddUnique(MNA_ArenaConstants::ArenaGeneratedTag);
		SpawnedArenaActors.Add(Console);
		CachedConsoles.Add(Console);
		ConsoleByActionCache.Add(Action, Console);
	}
	return Console;
}

AMNA_LevelWorldBanner* AMNA_LevelArenaBuilder::SpawnWorldBanner(
	const FVector& Location,
	const FRotator& Rotation,
	const FString& Title,
	const FString& Subtitle,
	const FString& Footer,
	const FLinearColor& Color,
	float WorldScale)
{
	UWorld* World = GetWorld();
	if (!World) return nullptr;

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AMNA_LevelWorldBanner* Banner = World->SpawnActor<AMNA_LevelWorldBanner>(Location, Rotation, Params);
	if (Banner)
	{
		Banner->ConfigureBanner(Title, Subtitle, Footer, Color, WorldScale);
		Banner->Tags.AddUnique(MNA_ArenaConstants::ArenaGeneratedTag);
		SpawnedArenaActors.Add(Banner);
	}
	return Banner;
}

AActor* AMNA_LevelArenaBuilder::SpawnStaticDecorationBox(
	const FVector& Location,
	const FRotator& Rotation,
	const FVector& Scale3D,
	const FLinearColor& Color,
	bool bEnableCollision)
{
	UWorld* World = GetWorld();
	if (!World) return nullptr;

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AMNA_LevelTintedBlock* BoxActor = World->SpawnActor<AMNA_LevelTintedBlock>(Location, Rotation, Params);
	if (!BoxActor) return nullptr;

	BoxActor->ConfigureBlock(Scale3D, Color, bEnableCollision);
	BoxActor->Tags.AddUnique(MNA_ArenaConstants::ArenaGeneratedTag);
	SpawnedArenaActors.Add(BoxActor);
	return BoxActor;
}
