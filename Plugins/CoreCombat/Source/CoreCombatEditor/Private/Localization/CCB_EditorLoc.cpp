// Copyright Epic Games, Inc. All Rights Reserved.

#include "Localization/CCB_EditorLoc.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/DataTable.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "Internationalization/TextLocalizationManager.h"
#include "Internationalization/TextLocalizationResource.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/PackageName.h"
#include "Misc/App.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/Class.h"
#include "UObject/UnrealType.h"
#include "Editor.h"
#include "TimerManager.h"

// Self-contained plugin localization
#include "Data/CCB_WeaponDefinition.h"
#include "Data/CCB_AttackDefinition.h"

FCCB_EditorLoc::FOnLanguageChanged FCCB_EditorLoc::OnLanguageChanged;
TMap<FName, FCCB_EditorLocRow> FCCB_EditorLoc::BuiltinLocEntries;
FDelegateHandle FCCB_EditorLoc::CultureChangedHandle;
bool FCCB_EditorLoc::bInitialized = false;

static TWeakObjectPtr<UDataTable> G_CCB_CachedDataTable = nullptr;
static bool G_CCB_CheckedDiskDataTable = false;

static UDataTable* TryGetCachedDataTable()
{
	if (G_CCB_CachedDataTable.IsValid()) return G_CCB_CachedDataTable.Get();
	if (G_CCB_CheckedDiskDataTable || IsRunningCommandlet()) return nullptr;

	G_CCB_CheckedDiskDataTable = true;
	const FString AssetPath = FCCB_EditorLoc::GetDefaultAssetPath();
	const FString PackagePath = FPackageName::ObjectPathToPackageName(AssetPath);
	if (FPackageName::DoesPackageExist(PackagePath))
	{
		G_CCB_CachedDataTable = LoadObject<UDataTable>(nullptr, *AssetPath);
	}
	return G_CCB_CachedDataTable.Get();
}

FString FCCB_EditorLoc::GetDefaultAssetPath()
{
	return TEXT("/CoreCombat/Editor/Localization/DT_CCB_EditorLoc");
}

ECCB_EditorLanguage FCCB_EditorLoc::GetCurrentLanguage()
{
	FString LangStr;
	if (GConfig && GConfig->GetString(TEXT("CoreCombat.Localization"), TEXT("EditorLanguage"), LangStr, GEditorPerProjectIni))
	{
		if (LangStr.Equals(TEXT("English"), ESearchCase::IgnoreCase) || LangStr.Equals(TEXT("en"), ESearchCase::IgnoreCase)) return ECCB_EditorLanguage::English;
		if (LangStr.Equals(TEXT("Chinese"), ESearchCase::IgnoreCase)
			|| LangStr.Equals(TEXT("SimplifiedChinese"), ESearchCase::IgnoreCase)
			|| LangStr.StartsWith(TEXT("zh"), ESearchCase::IgnoreCase)) return ECCB_EditorLanguage::SimplifiedChinese;
	}
	return ECCB_EditorLanguage::FollowEditor;
}

void FCCB_EditorLoc::SetLanguage(ECCB_EditorLanguage NewLanguage)
{
	if (!GConfig) return;
	FString Val = TEXT("FollowEditor");
	if (NewLanguage == ECCB_EditorLanguage::English) Val = TEXT("English");
	else if (NewLanguage == ECCB_EditorLanguage::SimplifiedChinese) Val = TEXT("SimplifiedChinese");
	GConfig->SetString(TEXT("CoreCombat.Localization"), TEXT("EditorLanguage"), *Val, GEditorPerProjectIni);
	GConfig->Flush(false, GEditorPerProjectIni);

	ApplyDetailsLocalization();
	OnLanguageChanged.Broadcast();
}

bool FCCB_EditorLoc::ShouldUseChinese()
{
	const ECCB_EditorLanguage Lang = GetCurrentLanguage();
	if (Lang == ECCB_EditorLanguage::SimplifiedChinese) return true;
	if (Lang == ECCB_EditorLanguage::English) return false;
	if (!FInternationalization::IsAvailable()) return false;

	const FString Culture = FInternationalization::Get().GetCurrentCulture()->GetName();
	return Culture.StartsWith(TEXT("zh"), ESearchCase::IgnoreCase);
}

void FCCB_EditorLoc::OnGlobalLanguageChanged()
{
	ApplyDetailsLocalization();
	OnLanguageChanged.Broadcast();
}

void FCCB_EditorLoc::PopulateBuiltinEntries()
{
	if (BuiltinLocEntries.Num() > 0) return;

	auto AddEntry = [](const FName& Key, const TCHAR* TextEn, const TCHAR* TipEn, const TCHAR* TextZh, const TCHAR* TipZh)
	{
		FCCB_EditorLocRow Row;
		Row.Text_En = FText::FromString(TextEn);
		Row.Tooltip_En = FText::FromString(TipEn);
		Row.Text_Zh = FText::FromString(TextZh);
		Row.Tooltip_Zh = FText::FromString(TipZh);
		BuiltinLocEntries.Add(Key, MoveTemp(Row));
	};

	// 1. UI Section and Headers
	AddEntry(TEXT("CombatName"), TEXT("Combat"), TEXT("Configure combat parameters and weapon bindings."), TEXT("战斗"), TEXT("配置武器软关联、攻击绑定与弹药反向追踪。"));
	AddEntry(TEXT("CombatDescription"), TEXT("Configure weapon binding, attack trees and ammo associations. Authority parameters reside in WeaponDefinition and AttackDefinition."), TEXT(""), TEXT("配置武器软关联、攻击绑定与弹药反向追踪。权威参数保存在 WeaponDefinition 与 AttackDefinition 中。"), TEXT(""));
	AddEntry(TEXT("StatusNoItem"), TEXT("ItemDefinition is invalid"), TEXT(""), TEXT("ItemDefinition 已失效"), TEXT(""));
	AddEntry(TEXT("StatusNeedWeapon"), TEXT("WeaponDefinition needed"), TEXT(""), TEXT("需配置 WeaponDefinition"), TEXT(""));
	AddEntry(TEXT("StatusNeedAttack"), TEXT("AttackDefinitions needed"), TEXT(""), TEXT("需配置完整 AttackDefinition"), TEXT(""));
	AddEntry(TEXT("StatusAttackIssue"), TEXT("Attack binding issue: {0}"), TEXT(""), TEXT("攻击绑定异常：{0}"), TEXT(""));
	AddEntry(TEXT("StatusDuplicateAmmoConsumer"), TEXT("Duplicate ammo consumer: conflicting with {0} items"), TEXT(""), TEXT("⚠️ 弹药冲突：与 {0} 个 Item 重复使用相同弹药"), TEXT(""));
	AddEntry(TEXT("StatusReady"), TEXT("Weapon & Attacks Configured"), TEXT(""), TEXT("武器与攻击已配置"), TEXT(""));
	AddEntry(TEXT("WeaponSection"), TEXT("Weapon Definition"), TEXT("Choose or create a WeaponDefinition linked to this item."), TEXT("武器定义"), TEXT("选择或创建与该物品绑定的武器定义资产。"));
	AddEntry(TEXT("NoWeaponSelected"), TEXT("No Weapon Linked"), TEXT(""), TEXT("未选择武器"), TEXT(""));
	AddEntry(TEXT("ChooseWeapon"), TEXT("Choose Weapon..."), TEXT(""), TEXT("选择武器..."), TEXT(""));
	AddEntry(TEXT("CreateWeapon"), TEXT("Create & Link Weapon"), TEXT("Create a new weapon asset for this item."), TEXT("创建并关联武器"), TEXT("为当前物品创建新的武器定义资产。"));
	AddEntry(TEXT("OpenWeapon"), TEXT("Open Weapon"), TEXT("Open this weapon definition in asset editor."), TEXT("打开武器"), TEXT("在资产编辑器中打开此武器定义。"));
	AddEntry(TEXT("UnlinkWeapon"), TEXT("Unlink Weapon"), TEXT("Clear the weapon link for this item."), TEXT("解除关联"), TEXT("解除当前物品与武器定义的关联。"));
	AddEntry(TEXT("AttackBindings"), TEXT("Attack Bindings"), TEXT("Attacks bound to input tags on this weapon."), TEXT("攻击动作绑定"), TEXT("配置武器各输入 Tag 对应的攻击动作与瞄准要求。"));
	AddEntry(TEXT("NoAttacksConfigured"), TEXT("No attack actions configured for this weapon."), TEXT(""), TEXT("当前武器未配置任何攻击动作。"), TEXT(""));
	AddEntry(TEXT("AddAttack"), TEXT("+ Add Attack Binding"), TEXT("Add a new attack binding to this weapon."), TEXT("+ 添加攻击绑定"), TEXT("为此武器添加新的攻击动作绑定。"));
	AddEntry(TEXT("AmmoTracking"), TEXT("Ammo Reverse Tracking"), TEXT("Check all items that consume the same ammo tag."), TEXT("弹药反向追踪"), TEXT("检索所有消耗相同弹药 Tag 的物品。"));
	AddEntry(TEXT("AmmoCurrentTag"), TEXT("Current Weapon Ammo Tag: {0}"), TEXT(""), TEXT("当前武器消耗弹药 Tag：{0}"), TEXT(""));
	AddEntry(TEXT("AmmoConsumersFound"), TEXT("Consuming Items ({0}):"), TEXT(""), TEXT("关联消耗该弹药的物品（{0} 个）："), TEXT(""));
	AddEntry(TEXT("NoAmmoConsumers"), TEXT("No items currently consume this ammo tag."), TEXT(""), TEXT("当前没有物品使用该弹药 Tag。"), TEXT(""));
	AddEntry(TEXT("DuplicateBindingError"), TEXT("Duplicate attack bindings for [{0}] with aim requirement [{1}]."), TEXT(""), TEXT("输入 [{0}] 在瞄准模式 [{1}] 下存在重复的攻击绑定。"), TEXT(""));
	AddEntry(TEXT("UnassignedAttackError"), TEXT("Attack binding for [{0}] does not have an AttackDefinition assigned."), TEXT(""), TEXT("输入 [{0}] 对应的攻击绑定未分配 AttackDefinition 资产。"), TEXT(""));

	// 2. Class Names
	AddEntry(TEXT("Class_UCCB_WeaponDefinition"), TEXT("Weapon Definition"), TEXT("Weapon configuration DataAsset"), TEXT("武器定义"), TEXT("武器核心配置数据资产"));
	AddEntry(TEXT("Class_UCCB_AttackDefinition"), TEXT("Attack Definition"), TEXT("Attack action DataAsset"), TEXT("攻击动作定义"), TEXT("攻击行为配置数据资产"));

	// 3. Properties - UCCB_WeaponDefinition
	AddEntry(TEXT("Prop_WeaponTag"), TEXT("Weapon Tag"), TEXT("Unique gameplay tag identifying this weapon definition."), TEXT("武器标签"), TEXT("标识该武器定义的唯一 GameplayTag。"));
	AddEntry(TEXT("Prop_DisplayName"), TEXT("Display Name"), TEXT("Weapon display name shown in combat HUD and UI."), TEXT("显示名称"), TEXT("战斗界面及 UI 中显示的武器名称。"));
	AddEntry(TEXT("Prop_AttackBindings"), TEXT("Attack Bindings"), TEXT("Input action to attack definition mappings."), TEXT("攻击动作绑定列表"), TEXT("输入按键 Tag 与具体攻击动作资产的映射绑定列表。"));
	AddEntry(TEXT("Prop_AimConfiguration"), TEXT("Aim Configuration"), TEXT("Aiming mechanics, FOV, and visual indicator settings."), TEXT("瞄准配置"), TEXT("瞄准机制、视野与瞄准指示器参数设置。"));
	AddEntry(TEXT("Prop_HandlingConfiguration"), TEXT("Handling Configuration"), TEXT("Recoil, sway, mobility, and reload handling metrics."), TEXT("操控与后坐力配置"), TEXT("后坐力抖动、散布、举枪时间及移动速度配置。"));
	AddEntry(TEXT("Prop_Icon"), TEXT("Weapon UI Icon"), TEXT("Icon representing weapon in equipment and action bars."), TEXT("武器图标"), TEXT("在装备栏与快捷栏中显示的武器图标。"));
	AddEntry(TEXT("Prop_WorldStaticMesh"), TEXT("World Static Mesh"), TEXT("Static mesh representation when placed or dropped."), TEXT("世界静态网格"), TEXT("掉落或世界呈现使用的静态网格模型。"));
	AddEntry(TEXT("Prop_WorldSkeletalMesh"), TEXT("World Skeletal Mesh"), TEXT("Skeletal mesh if weapon possesses moving parts/bones."), TEXT("世界骨骼网格"), TEXT("具有独立骨骼或动画的武器网格模型。"));
	AddEntry(TEXT("Prop_AttachSocket"), TEXT("Attach Socket"), TEXT("Socket name on character skeleton to attach weapon."), TEXT("手持附着插槽"), TEXT("角色骨骼上用于附着此武器的插槽名称，默认为 hand_rSocket。"));

	// 4. Properties - FCCB_AttackBinding
	AddEntry(TEXT("Prop_InputTag"), TEXT("Input Tag"), TEXT("GameplayTag of the input action that triggers this attack."), TEXT("输入标签"), TEXT("触发该攻击的输入动作 GameplayTag。"));
	AddEntry(TEXT("Prop_AttackDefinition"), TEXT("Attack Definition"), TEXT("The attack action asset executed by this input."), TEXT("攻击动作定义"), TEXT("此输入触发的攻击行为资产。"));
	AddEntry(TEXT("Prop_AimedAttackDefinition"), TEXT("Aimed Attack Definition"), TEXT("Optional replacement attack executed while aiming."), TEXT("瞄准专用攻击定义"), TEXT("在瞄准状态下按下相同输入时替换触发的攻击行为资产。"));
	AddEntry(TEXT("Prop_AimRequirement"), TEXT("Aim Requirement"), TEXT("State condition: Any, NotAiming, or Aiming."), TEXT("瞄准状态要求"), TEXT("此绑定生效的前提条件：任意、非瞄准、或瞄准中。"));

	// 5. Properties - UCCB_AttackDefinition
	AddEntry(TEXT("Prop_AttackTag"), TEXT("Attack Tag"), TEXT("Unique identifier for this attack action."), TEXT("攻击标签"), TEXT("标识此攻击动作的唯一 GameplayTag。"));
	AddEntry(TEXT("Prop_BaseDamage"), TEXT("Base Damage"), TEXT("Base damage dealt by this attack."), TEXT("基础伤害"), TEXT("该攻击命中所造成的基准生命值伤害。"));
	AddEntry(TEXT("Prop_PoiseDamage"), TEXT("Poise Damage"), TEXT("Poise/stagger damage dealt to break enemy posture."), TEXT("失衡伤害"), TEXT("该攻击对目标韧性/失衡条造成的破坏数值。"));
	AddEntry(TEXT("Prop_CooldownSeconds"), TEXT("Cooldown (s)"), TEXT("Minimum cooldown interval between executions in seconds."), TEXT("冷却时间 (秒)"), TEXT("两次执行该攻击之间的最短冷却间隔时间（秒）。"));
	AddEntry(TEXT("Prop_ConsecutiveShotResetSeconds"), TEXT("Consecutive Shot Reset (s)"), TEXT("Time before consecutive shot spread/recoil sequence resets."), TEXT("连射重置间隔 (秒)"), TEXT("连射散布与后坐力序列复位的时间阈值。"));
	AddEntry(TEXT("Prop_bSupportsHeldInput"), TEXT("Supports Held Input"), TEXT("Whether holding input continuously channels or auto-repeats."), TEXT("支持长按/连发"), TEXT("是否支持持续按住输入键实现蓄力或连续触发。"));
	AddEntry(TEXT("Prop_ValidationModules"), TEXT("Validation Modules"), TEXT("Pre-execution conditions that determine if attack can start."), TEXT("前置校验模块"), TEXT("攻击起手前必须通过的前提条件校验模块列表。"));
	AddEntry(TEXT("Prop_CostModules"), TEXT("Cost Modules"), TEXT("Stamina, mana, or ammo consumed when attack is performed."), TEXT("消耗模块"), TEXT("发动攻击时扣除的耐力、法力或弹药消耗模块。"));
	AddEntry(TEXT("Prop_TargetingModule"), TEXT("Targeting Module"), TEXT("Strategy for finding and detecting hit targets (Trace, Projectile, etc.)."), TEXT("目标锁定/检测模块"), TEXT("攻击判定策略（射线检测、弹道投射物、碰撞重叠等）。"));
	AddEntry(TEXT("Prop_EffectModules"), TEXT("Effect Modules"), TEXT("Gameplay effects applied upon hitting targets."), TEXT("命中效果模块"), TEXT("攻击命中目标时施加的 GameplayEffect 与状态效果。"));
	AddEntry(TEXT("Prop_PresentationModules"), TEXT("Presentation Modules"), TEXT("Animations, sounds, and particle VFX played on attack execution."), TEXT("起手表现模块"), TEXT("攻击发动时播放的动作蒙太奇、音效与特效表现。"));
	AddEntry(TEXT("Prop_ImpactPresentationModules"), TEXT("Impact Presentation Modules"), TEXT("Effects and audio played when a hit is authoritatively confirmed."), TEXT("命中表现模块"), TEXT("服务端确认命中后触发的受击特效、音效与顿帧反馈。"));

	// 6. Properties - FCCB_WeaponAimConfiguration
	AddEntry(TEXT("Prop_bCanAim"), TEXT("Can Aim"), TEXT("Whether aiming / ADS mode is supported on this weapon."), TEXT("支持瞄准"), TEXT("此武器是否支持瞄准/开镜模式。"));
	AddEntry(TEXT("Prop_PrimaryInputTagWhileAiming"), TEXT("Aiming Input Override"), TEXT("Optional input tag override while aiming."), TEXT("瞄准状态输入覆盖"), TEXT("瞄准状态下的专用输入按键覆盖。"));
	AddEntry(TEXT("Prop_IndicatorType"), TEXT("Aim Indicator Type"), TEXT("Visual crosshair or projection indicator style."), TEXT("指示器类型"), TEXT("准星或弹道指示器的显示样式（十字准心、抛物线、狙击镜等）。"));
	AddEntry(TEXT("Prop_bShowIndicatorWhenNotAiming"), TEXT("Show Indicator Hip Fire"), TEXT("Display the indicator even when not in aim mode."), TEXT("腰射时显示指示器"), TEXT("在非瞄准腰射状态下是否也显示指示器。"));

	// 7. Properties - FCCB_WeaponHandlingConfiguration
	AddEntry(TEXT("Prop_AimInSeconds"), TEXT("Aim In Time (s)"), TEXT("Transition time into aiming mode in seconds."), TEXT("进入瞄准耗时 (秒)"), TEXT("举枪进入瞄准状态所需的过渡时间（秒）。"));
	AddEntry(TEXT("Prop_AimOutSeconds"), TEXT("Aim Out Time (s)"), TEXT("Transition time out of aiming mode in seconds."), TEXT("退出瞄准耗时 (秒)"), TEXT("收枪退出瞄准状态所需的过渡时间（秒）。"));
	AddEntry(TEXT("Prop_AimedFieldOfViewDegrees"), TEXT("Aimed FOV (deg)"), TEXT("Camera field of view angle while aiming."), TEXT("瞄准视场角 FOV (度)"), TEXT("瞄准开镜时的摄像机视角 FOV（度）。"));
	AddEntry(TEXT("Prop_ReloadStyle"), TEXT("Reload Style"), TEXT("Magazine exchange vs per-round cartridge reload."), TEXT("换弹风格"), TEXT("弹匣整体更换或单发逐颗装填。"));
	AddEntry(TEXT("Prop_TacticalReloadSeconds"), TEXT("Tactical Reload Time (s)"), TEXT("Reload duration with rounds remaining in chamber."), TEXT("战术换弹时间 (秒)"), TEXT("弹膛内有存弹时的快速换弹耗时（秒）。"));
	AddEntry(TEXT("Prop_EmptyReloadSeconds"), TEXT("Empty Reload Time (s)"), TEXT("Reload duration from a fully empty weapon."), TEXT("空仓换弹时间 (秒)"), TEXT("弹药完全耗尽时的空仓挂机换弹耗时（秒）。"));
	AddEntry(TEXT("Prop_ReloadStartSeconds"), TEXT("Reload Start Time (s)"), TEXT("Preparation time before inserting first round."), TEXT("逐发装填起始时间 (秒)"), TEXT("单发逐颗装填起手准备耗时（秒）。"));
	AddEntry(TEXT("Prop_ReloadInsertSeconds"), TEXT("Round Insert Time (s)"), TEXT("Duration to load each subsequent round."), TEXT("每发装填间隔 (秒)"), TEXT("逐颗装入每一发子弹的间隔时间（秒）。"));
	AddEntry(TEXT("Prop_ReloadEndSeconds"), TEXT("Reload Finish Time (s)"), TEXT("Time to close breech and return to ready."), TEXT("装填结束收尾时间 (秒)"), TEXT("单发装填完毕闭锁复位的收尾时间（秒）。"));
	AddEntry(TEXT("Prop_CycleSeconds"), TEXT("Bolt Cycle Time (s)"), TEXT("Time between shots required for bolt-action / pump cycle."), TEXT("拉栓/上膛耗时 (秒)"), TEXT("栓动或泵动武器每次射击后的强制拉栓上膛闭锁耗时（秒）。"));
	AddEntry(TEXT("Prop_WeaponMassKilograms"), TEXT("Mass (kg)"), TEXT("Carried weapon weight affecting inertia and mobility."), TEXT("武器重量 (kg)"), TEXT("武器质量（千克），影响角色跑动加速度与操控惯性。"));
	AddEntry(TEXT("Prop_MovementSpeedMultiplier"), TEXT("Move Speed Multiplier"), TEXT("Walk and run movement speed factor while carrying weapon."), TEXT("携行移速倍率"), TEXT("手持该武器时的基础移动速度缩放倍率。"));
	AddEntry(TEXT("Prop_AimingMovementSpeedMultiplier"), TEXT("Aiming Move Speed Multiplier"), TEXT("Movement speed factor while actively aiming."), TEXT("瞄准移速倍率"), TEXT("处于瞄准状态时的移动速度缩放倍率。"));
	AddEntry(TEXT("Prop_bCanSprint"), TEXT("Can Sprint"), TEXT("Whether the player can sprint while holding this weapon."), TEXT("允许冲刺"), TEXT("手持该武器时是否允许疾跑冲刺。"));
	AddEntry(TEXT("Prop_bCanSprintWhileAiming"), TEXT("Sprint While Aiming"), TEXT("Permit sprinting even while actively aiming."), TEXT("允许瞄准中冲刺"), TEXT("是否允许在瞄准姿态下直接发起冲刺。"));
	AddEntry(TEXT("Prop_CameraMotionMultiplier"), TEXT("Camera Motion Scale"), TEXT("Multiplier applied to procedural camera bob and sway."), TEXT("镜头晃动倍率"), TEXT("行走与持枪时摄像机程序化晃动强度倍率。"));
	AddEntry(TEXT("Prop_IdleSwayPitchDegrees"), TEXT("Idle Pitch Sway (deg)"), TEXT("Pitch amplitude of weapon breath sway at rest."), TEXT("静止俯仰呼吸晃动 (度)"), TEXT("站立静止时的武器上下呼吸晃动幅度（度）。"));
	AddEntry(TEXT("Prop_AimedSpreadDegrees"), TEXT("Aimed Spread (deg)"), TEXT("Base shot dispersion half-angle while aiming."), TEXT("瞄准散布半角 (度)"), TEXT("瞄准开火时的子弹初散布半角（度）。"));
	AddEntry(TEXT("Prop_HipSpreadDegrees"), TEXT("Hip Spread (deg)"), TEXT("Base shot dispersion half-angle in hip fire."), TEXT("腰射散布半角 (度)"), TEXT("腰射不开镜状态下的子弹散布半角（度）。"));
	AddEntry(TEXT("Prop_IdleSwayYawDegrees"), TEXT("Idle Yaw Sway (deg)"), TEXT("Yaw amplitude of weapon breath sway at rest."), TEXT("静止偏航呼吸晃动 (度)"), TEXT("站立静止时的武器左右呼吸晃动幅度（度）。"));
	AddEntry(TEXT("Prop_IdleSwayFrequencyHz"), TEXT("Idle Sway Frequency (Hz)"), TEXT("Cycles per second for idle breathing motion."), TEXT("静止呼吸频率 (Hz)"), TEXT("站立静止呼吸晃动的每秒震荡循环频率（Hz）。"));
	AddEntry(TEXT("Prop_MovementBobVerticalCentimeters"), TEXT("Vertical Bob (cm)"), TEXT("Vertical camera bob displacement when walking."), TEXT("垂直步行动摇 (cm)"), TEXT("行走移动时的上下镜头步态动摇位移（厘米）。"));
	AddEntry(TEXT("Prop_MovementBobLateralCentimeters"), TEXT("Lateral Bob (cm)"), TEXT("Side-to-side camera sway displacement when walking."), TEXT("水平步行动摇 (cm)"), TEXT("行走移动时的左右摇摆位移（厘米）。"));
	AddEntry(TEXT("Prop_MovementBobRollDegrees"), TEXT("Roll Bob (deg)"), TEXT("Camera roll tilt angle when walking."), TEXT("倾斜步行动摇 (度)"), TEXT("行走移动时的左右微小倾斜倾角（度）。"));
	AddEntry(TEXT("Prop_MovementBobFrequencyHz"), TEXT("Bob Frequency (Hz)"), TEXT("Step frequency driving walk motion bob."), TEXT("步频步态频率 (Hz)"), TEXT("驱动行走镜头动摇的步态频率（Hz）。"));
	AddEntry(TEXT("Prop_AimingCameraMotionMultiplier"), TEXT("Aiming Motion Multiplier"), TEXT("Camera motion reduction factor during ADS."), TEXT("开镜镜头晃动倍率"), TEXT("开镜瞄准状态下的镜头动摇抑制比例（越小越稳）。"));
	AddEntry(TEXT("Prop_RecoilControlMultiplier"), TEXT("Recoil Pitch Multiplier"), TEXT("Vertical kick multiplier (lower value = easier recoil)."), TEXT("垂直后坐力系数"), TEXT("垂直上跳后坐力大小系数（数值越低后坐力越小）。"));
	AddEntry(TEXT("Prop_RecoilStabilizationMultiplier"), TEXT("Recoil Yaw Multiplier"), TEXT("Horizontal jitter and drift multiplier."), TEXT("水平后坐力散布系数"), TEXT("水平左右跳动与漂移离散系数。"));
	AddEntry(TEXT("Prop_SprintToFireDelaySeconds"), TEXT("Sprint To Fire Delay (s)"), TEXT("Delay before firing is permitted after sprinting."), TEXT("跑射转换延迟 (秒)"), TEXT("冲刺疾跑急停后允许开火射击的过渡延迟秒数。"));
	AddEntry(TEXT("Prop_GunKickMultiplier"), TEXT("Gun Kick Multiplier"), TEXT("First-person weapon model kick impulse scale."), TEXT("枪身顿挫后跳倍率"), TEXT("开火射击时第一人称枪械模型自身后震动画倍率。"));
	AddEntry(TEXT("Prop_ViewKickToGunKickRatio"), TEXT("View Kick Ratio"), TEXT("Ratio of camera kick relative to weapon model kick."), TEXT("视口镜头震动比"), TEXT("开火时摄像机镜头震感与枪身模型后跳的比例。"));

	// 8. Categories
	AddEntry(TEXT("Cat_CoreCombat"), TEXT("Combat"), TEXT("Core Combat System"), TEXT("战斗核心"), TEXT("战斗系统核心配置"));
	AddEntry(TEXT("Cat_CoreCombat|Weapon"), TEXT("Weapon"), TEXT("Weapon definition settings"), TEXT("武器核心配置"), TEXT("武器基准属性与动作绑定"));
	AddEntry(TEXT("Cat_CoreCombat|Weapon|Aim"), TEXT("Aim & Optics"), TEXT("Aiming and sights configuration"), TEXT("瞄准与瞄具"), TEXT("瞄准状态与瞄准指示器设置"));
	AddEntry(TEXT("Cat_CoreCombat|Weapon|Handling"), TEXT("Handling"), TEXT("Handling and reload parameters"), TEXT("操控与装填"), TEXT("装填用时与操控性能"));
	AddEntry(TEXT("Cat_CoreCombat|Weapon|Handling|Weight"), TEXT("Weight & Mobility"), TEXT("Mass and mobility penalties"), TEXT("重量与机动性"), TEXT("武器负重与移速惩罚"));
	AddEntry(TEXT("Cat_CoreCombat|Weapon|Handling|Camera"), TEXT("Camera Motion"), TEXT("Breathing sway and camera motion bob"), TEXT("镜头动摇与呼吸"), TEXT("呼吸晃动与镜头步态位移"));
	AddEntry(TEXT("Cat_CoreCombat|Weapon|Handling|Spread"), TEXT("Dispersal & Spread"), TEXT("Bullet dispersion angles"), TEXT("散布与精度"), TEXT("瞄准与腰射散布半角"));
	AddEntry(TEXT("Cat_CoreCombat|Weapon|Handling|Recoil"), TEXT("Recoil Control"), TEXT("Recoil kick and stabilization"), TEXT("后坐力控制"), TEXT("后坐力跳动与垂直水平补偿"));
	AddEntry(TEXT("Cat_CoreCombat|Weapon|Handling|Mobility"), TEXT("Sprint & Agility"), TEXT("Sprint to fire transitions"), TEXT("敏捷与跑射转换"), TEXT("冲刺开火延迟与机动性"));
	AddEntry(TEXT("Cat_CoreCombat|Weapon|Handling|GunKick"), TEXT("Visual Kick"), TEXT("Model and screen punch reactions"), TEXT("射击震感与冲击"), TEXT("开火枪模顿挫与镜头冲击比"));
	AddEntry(TEXT("Cat_CoreCombat|Presentation"), TEXT("Visual Presentation"), TEXT("Meshes and weapon sockets"), TEXT("世界与手持表现"), TEXT("武器模型贴图与手部插槽"));
	AddEntry(TEXT("Cat_CoreCombat|Attack"), TEXT("Attack Properties"), TEXT("Damage and cooldown stats"), TEXT("攻击数值属性"), TEXT("基础伤害、失衡度与冷却"));
	AddEntry(TEXT("Cat_CoreCombat|Phases"), TEXT("Action Phases"), TEXT("Validation, costs, targeting and effects"), TEXT("动作流程模块"), TEXT("起手校验、消耗、目标检测与效果模块"));
}

UDataTable* FCCB_EditorLoc::EnsureLocalizationDataTable()
{
	if (IsRunningCommandlet()) return nullptr;
	PopulateBuiltinEntries();
	const FString AssetPath = GetDefaultAssetPath();
	const FString PackagePath = FPackageName::ObjectPathToPackageName(AssetPath);
	UDataTable* ExistingTable = FPackageName::DoesPackageExist(PackagePath) ? LoadObject<UDataTable>(nullptr, *AssetPath) : nullptr;
	if (ExistingTable)
	{
		bool bDirty = false;
		for (const auto& Pair : BuiltinLocEntries)
		{
			if (!ExistingTable->FindRow<FCCB_EditorLocRow>(Pair.Key, TEXT(""), false))
			{
				ExistingTable->AddRow(Pair.Key, Pair.Value);
				bDirty = true;
			}
		}
		if (bDirty && ExistingTable->GetPackage())
		{
			ExistingTable->GetPackage()->MarkPackageDirty();
		}
		G_CCB_CachedDataTable = ExistingTable;
		G_CCB_CheckedDiskDataTable = true;
		return ExistingTable;
	}

	const FString AssetName = FPackageName::GetLongPackageAssetName(PackagePath);

	UPackage* Package = CreatePackage(*PackagePath);
	if (!Package) return nullptr;

	UDataTable* NewTable = NewObject<UDataTable>(Package, *AssetName, RF_Public | RF_Standalone);
	if (!NewTable) return nullptr;

	NewTable->RowStruct = FCCB_EditorLocRow::StaticStruct();
	for (const auto& Pair : BuiltinLocEntries)
	{
		NewTable->AddRow(Pair.Key, Pair.Value);
	}

	FAssetRegistryModule::AssetCreated(NewTable);
	Package->MarkPackageDirty();

	G_CCB_CachedDataTable = NewTable;
	G_CCB_CheckedDiskDataTable = true;
	return NewTable;
}

void FCCB_EditorLoc::ApplyDetailsLocalization()
{
	PopulateBuiltinEntries();
	const bool bZh = ShouldUseChinese();
	FTextLocalizationResource LocResource;

	// 1. Reflect Classes and Structs
	TArray<UStruct*> StructsToLocalize = {
		UCCB_WeaponDefinition::StaticClass(),
		UCCB_AttackDefinition::StaticClass(),
		FCCB_AttackBinding::StaticStruct(),
		FCCB_WeaponAimConfiguration::StaticStruct(),
		FCCB_WeaponHandlingConfiguration::StaticStruct()
	};

	// Localize Class Display Names directly (UE 5.9 AddEntry signature: Namespace, Key, SourceString, LocalizedString, Priority)
	TArray<TPair<UClass*, FName>> ClassesToLocalize = {
		{ UCCB_WeaponDefinition::StaticClass(), TEXT("Class_UCCB_WeaponDefinition") },
		{ UCCB_AttackDefinition::StaticClass(), TEXT("Class_UCCB_AttackDefinition") }
	};
	for (const auto& Pair : ClassesToLocalize)
	{
		UClass* Cls = Pair.Key;
		if (!Cls) continue;
		const FCCB_EditorLocRow* Row = BuiltinLocEntries.Find(Pair.Value);
		if (!Row) continue;

		const FString ClsName = (bZh ? Row->Text_Zh : Row->Text_En).ToString();
		if (ClsName.IsEmpty()) continue;

		Cls->SetMetaData(TEXT("DisplayName"), *ClsName);
		const FString ClassKey = Cls->GetName();
		LocResource.AddEntry(TEXT("UObjectDisplayNames"), ClassKey, ClassKey, ClsName, 100);
	}

	for (UStruct* Struct : StructsToLocalize)
	{
		if (!Struct) continue;

		for (TFieldIterator<FProperty> PropIt(Struct); PropIt; ++PropIt)
		{
			FProperty* Prop = *PropIt;
			if (!Prop) continue;

			const FName PropKeyName = FName(*FString::Printf(TEXT("Prop_%s"), *Prop->GetName()));
			const FCCB_EditorLocRow* Row = BuiltinLocEntries.Find(PropKeyName);
			if (!Row) continue;

			const FString DisplayNameStr = (bZh ? Row->Text_Zh : Row->Text_En).ToString();
			const FString ToolTipStr = (bZh ? Row->Tooltip_Zh : Row->Tooltip_En).ToString();
			if (DisplayNameStr.IsEmpty()) continue;

			Prop->SetMetaData(TEXT("DisplayName"), *DisplayNameStr);
			if (!ToolTipStr.IsEmpty()) Prop->SetMetaData(TEXT("ToolTip"), *ToolTipStr);

			const FString PropFullKey = Prop->GetFullGroupName(false) + TEXT(".") + Prop->GetName();
			LocResource.AddEntry(TEXT("UObjectDisplayNames"), PropFullKey, Prop->GetName(), DisplayNameStr, 0);
			if (!ToolTipStr.IsEmpty())
			{
				LocResource.AddEntry(TEXT("UObjectToolTips"), PropFullKey, Prop->GetName(), ToolTipStr, 0);
				LocResource.AddEntry(TEXT("UObjectShortTooltips"), PropFullKey, Prop->GetName(), ToolTipStr, 0);
			}
		}
	}

	// 2. Localize Categories
	static const TArray<FName> Categories = {
		TEXT("CoreCombat"),
		TEXT("CoreCombat|Weapon"),
		TEXT("CoreCombat|Weapon|Aim"),
		TEXT("CoreCombat|Weapon|Handling"),
		TEXT("CoreCombat|Weapon|Handling|Weight"),
		TEXT("CoreCombat|Weapon|Handling|Camera"),
		TEXT("CoreCombat|Weapon|Handling|Spread"),
		TEXT("CoreCombat|Weapon|Handling|Recoil"),
		TEXT("CoreCombat|Weapon|Handling|Mobility"),
		TEXT("CoreCombat|Weapon|Handling|GunKick"),
		TEXT("CoreCombat|Presentation"),
		TEXT("CoreCombat|Attack"),
		TEXT("CoreCombat|Phases")
	};

	for (const FName& CatName : Categories)
	{
		const FName CatKeyName = FName(*FString::Printf(TEXT("Cat_%s"), *CatName.ToString()));
		const FCCB_EditorLocRow* Row = BuiltinLocEntries.Find(CatKeyName);
		if (!Row) continue;

		const FString CatDisplayStr = (bZh ? Row->Text_Zh : Row->Text_En).ToString();
		if (!CatDisplayStr.IsEmpty())
		{
			LocResource.AddEntry(TEXT("UObjectCategory"), CatName.ToString(), CatName.ToString(), CatDisplayStr, 0);
		}
	}

	if (!LocResource.IsEmpty())
	{
		FTextLocalizationManager::Get().UpdateFromLocalizationResource(LocResource);
	}
}

void FCCB_EditorLoc::InitializeIfNeeded()
{
	if (bInitialized) return;
	bInitialized = true;
	PopulateBuiltinEntries();

	if (!IsRunningCommandlet())
	{
		if (FInternationalization::IsAvailable() && !CultureChangedHandle.IsValid())
		{
			CultureChangedHandle = FInternationalization::Get().OnCultureChanged().AddStatic(&FCCB_EditorLoc::OnGlobalLanguageChanged);
		}

		// Read-only lookup: never create or dirty /CoreCombat/Editor/Localization/DT_CCB_EditorLoc at module startup.
		TryGetCachedDataTable();
	}

	ApplyDetailsLocalization();
}

void FCCB_EditorLoc::Shutdown()
{
	if (CultureChangedHandle.IsValid())
	{
		if (FInternationalization::IsAvailable())
		{
			FInternationalization::Get().OnCultureChanged().Remove(CultureChangedHandle);
		}
		CultureChangedHandle.Reset();
	}

	G_CCB_CachedDataTable.Reset();
	G_CCB_CheckedDiskDataTable = false;
	bInitialized = false;
}

FText FCCB_EditorLoc::GetText(const FName& Key, const FText& FallbackEn)
{
	InitializeIfNeeded();
	const bool bUseChinese = ShouldUseChinese();

	if (UDataTable* DT = TryGetCachedDataTable())
	{
		if (FCCB_EditorLocRow* Row = DT->FindRow<FCCB_EditorLocRow>(Key, TEXT(""), false))
		{
			if (bUseChinese && !Row->Text_Zh.IsEmpty()) return Row->Text_Zh;
			if (!Row->Text_En.IsEmpty()) return Row->Text_En;
		}
	}

	if (FCCB_EditorLocRow* BuiltinRow = BuiltinLocEntries.Find(Key))
	{
		if (bUseChinese && !BuiltinRow->Text_Zh.IsEmpty()) return BuiltinRow->Text_Zh;
		if (!BuiltinRow->Text_En.IsEmpty()) return BuiltinRow->Text_En;
	}

	return FallbackEn;
}

FText FCCB_EditorLoc::GetTooltip(const FName& Key, const FText& FallbackEn)
{
	InitializeIfNeeded();
	const bool bUseChinese = ShouldUseChinese();

	if (UDataTable* DT = TryGetCachedDataTable())
	{
		if (FCCB_EditorLocRow* Row = DT->FindRow<FCCB_EditorLocRow>(Key, TEXT(""), false))
		{
			if (bUseChinese && !Row->Tooltip_Zh.IsEmpty()) return Row->Tooltip_Zh;
			if (!Row->Tooltip_En.IsEmpty()) return Row->Tooltip_En;
		}
	}

	if (FCCB_EditorLocRow* BuiltinRow = BuiltinLocEntries.Find(Key))
	{
		if (bUseChinese && !BuiltinRow->Tooltip_Zh.IsEmpty()) return BuiltinRow->Tooltip_Zh;
		if (!BuiltinRow->Tooltip_En.IsEmpty()) return BuiltinRow->Tooltip_En;
	}

	return FallbackEn;
}
