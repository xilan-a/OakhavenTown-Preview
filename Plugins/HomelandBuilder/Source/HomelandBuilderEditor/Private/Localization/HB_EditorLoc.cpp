// Copyright Epic Games, Inc. All Rights Reserved.

#include "Localization/HB_EditorLoc.h"

#include "Framework/Application/SlateApplication.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "Internationalization/TextLocalizationManager.h"
#include "Internationalization/TextLocalizationResource.h"
#include "Misc/App.h"
#include "Misc/ConfigCacheIni.h"
#include "UObject/Class.h"
#include "UObject/UnrealType.h"

// Self-contained plugin localization
#include "Data/HB_AssetDefinitions.h"
#include "Data/HBF_FarmingRegistry.h"
#include "Data/HBF_PlantAssetDefinition.h"
#include "Data/HBT_TemplateAssetDefinition.h"

FHB_EditorLoc::FOnLanguageChanged FHB_EditorLoc::OnLanguageChanged;
TMap<FName, FHB_EditorLocRow> FHB_EditorLoc::BuiltinLocEntries;
FDelegateHandle FHB_EditorLoc::CultureChangedHandle;
bool FHB_EditorLoc::bInitialized = false;

EHB_EditorLanguage FHB_EditorLoc::GetCurrentLanguage()
{
	FString LangStr;
	if (GConfig && (GConfig->GetString(TEXT("Editor.Localization"), TEXT("Language"), LangStr, GEditorPerProjectIni)
		|| GConfig->GetString(TEXT("HomelandBuilder.Localization"), TEXT("EditorLanguage"), LangStr, GEditorPerProjectIni)))
	{
		if (LangStr.Equals(TEXT("English"), ESearchCase::IgnoreCase) || LangStr.Equals(TEXT("en"), ESearchCase::IgnoreCase)) return EHB_EditorLanguage::English;
		if (LangStr.Equals(TEXT("Chinese"), ESearchCase::IgnoreCase)
			|| LangStr.Equals(TEXT("SimplifiedChinese"), ESearchCase::IgnoreCase)
			|| LangStr.StartsWith(TEXT("zh"), ESearchCase::IgnoreCase)) return EHB_EditorLanguage::SimplifiedChinese;
	}
	return EHB_EditorLanguage::FollowEditor;
}

void FHB_EditorLoc::SetLanguage(EHB_EditorLanguage NewLanguage)
{
	if (!GConfig) return;
	FString Val = TEXT("FollowEditor");
	if (NewLanguage == EHB_EditorLanguage::English) Val = TEXT("English");
	else if (NewLanguage == EHB_EditorLanguage::SimplifiedChinese) Val = TEXT("SimplifiedChinese");
	GConfig->SetString(TEXT("Editor.Localization"), TEXT("Language"), *Val, GEditorPerProjectIni);
	GConfig->SetString(TEXT("HomelandBuilder.Localization"), TEXT("EditorLanguage"), *Val, GEditorPerProjectIni);
	GConfig->Flush(false, GEditorPerProjectIni);

	ApplyDetailsLocalization();
	OnLanguageChanged.Broadcast();
}

bool FHB_EditorLoc::ShouldUseChinese()
{
	const EHB_EditorLanguage Lang = GetCurrentLanguage();
	if (Lang == EHB_EditorLanguage::SimplifiedChinese) return true;
	if (Lang == EHB_EditorLanguage::English) return false;
	if (!FInternationalization::IsAvailable()) return false;

	const FString Culture = FInternationalization::Get().GetCurrentCulture()->GetName();
	return Culture.StartsWith(TEXT("zh"), ESearchCase::IgnoreCase);
}

void FHB_EditorLoc::OnGlobalLanguageChanged()
{
	if (!IsRunningCommandlet() && !FApp::IsUnattended() && FSlateApplication::IsInitialized())
	{
		ApplyDetailsLocalization();
	}
	OnLanguageChanged.Broadcast();
}

void FHB_EditorLoc::PopulateBuiltinEntries()
{
	if (BuiltinLocEntries.Num() > 0) return;

	auto AddEntry = [](const FName& Key, const TCHAR* TextEn, const TCHAR* TipEn, const TCHAR* TextZh, const TCHAR* TipZh)
	{
		FHB_EditorLocRow Row;
		Row.Text_En = FText::FromString(TextEn);
		Row.Tooltip_En = FText::FromString(TipEn);
		Row.Text_Zh = FText::FromString(TextZh);
		Row.Tooltip_Zh = FText::FromString(TipZh);
		BuiltinLocEntries.Add(Key, MoveTemp(Row));
	};

	// 1. Class Display Names
	AddEntry(TEXT("Class_UBuildingAssetDefinition"), TEXT("Building Asset Definition"), TEXT("Placeable building and furniture asset definition"), TEXT("建造资产定义"), TEXT("可放置的家具或建筑构件核心定义"));
	AddEntry(TEXT("Class_UHBT_TemplateAssetDefinition"), TEXT("Template Asset Definition"), TEXT("Parcel construction order template asset definition"), TEXT("建造模板定义"), TEXT("地皮交互下单建筑模板核心定义"));
	AddEntry(TEXT("Class_UHBF_PlantAssetDefinition"), TEXT("Plant Asset Definition"), TEXT("Farming crop and harvest asset definition"), TEXT("作物定义"), TEXT("耕作种植作物生长与收获配置"));
	AddEntry(TEXT("Class_UHBF_FarmingRegistry"), TEXT("Farming Registry"), TEXT("Central registry of crops, fertilizer effects, and wild spawn rules"), TEXT("耕作总注册表"), TEXT("项目作物、肥料效果与野生作物生成规则总注册表"));

	// 2. Properties - UBuildingAssetDefinition
	AddEntry(TEXT("Prop_DisplayName"), TEXT("Display Name"), TEXT("Name displayed to the player in UI."), TEXT("显示名称"), TEXT("在游戏界面中展示给玩家的名称。"));
	AddEntry(TEXT("Prop_Description"), TEXT("Description"), TEXT("Detailed descriptive text."), TEXT("详细描述"), TEXT("资产的详细描述文本。"));
	AddEntry(TEXT("Prop_Icon"), TEXT("Icon"), TEXT("Icon texture displayed in menus and hotbars."), TEXT("图标"), TEXT("在选单与快捷栏中显示的图标贴图。"));
	AddEntry(TEXT("Prop_PreviewMesh"), TEXT("Preview Static Mesh"), TEXT("Default static mesh used for preview and placement."), TEXT("预览静态网格"), TEXT("放置与预览时使用的静态网格模型。"));
	AddEntry(TEXT("Prop_RenderMode"), TEXT("Render Mode"), TEXT("ISM (pure decoration) vs Actor (interactive)."), TEXT("渲染模式"), TEXT("ISM 实例化渲染（高性能装饰）或 Actor 实体渲染（支持交互与功能组件）。"));
	AddEntry(TEXT("Prop_ActorClass"), TEXT("Actor Class"), TEXT("Actor class spawned in Actor render mode."), TEXT("实体 Actor 类"), TEXT("在 Actor 渲染模式下生成的实体类。"));
	AddEntry(TEXT("Prop_FootprintSize"), TEXT("Footprint Size (cm)"), TEXT("Bounding footprint size in centimeters for boundary check."), TEXT("占地尺寸 (cm)"), TEXT("资产在地皮中占用的包围盒尺寸（厘米）。"));
	AddEntry(TEXT("Prop_CollisionProfileName"), TEXT("Collision Profile"), TEXT("Collision profile applied when placed."), TEXT("碰撞预设名"), TEXT("放置后使用的物理碰撞预设名称。"));
	AddEntry(TEXT("Prop_AssetTags"), TEXT("Asset Tags"), TEXT("Categorization tags for filtering and placement rules."), TEXT("建筑资产标签"), TEXT("用于规则匹配与 UI 分类筛选的 GameplayTag 集合。"));
	AddEntry(TEXT("Prop_AllowedSocketTags"), TEXT("Allowed Socket Tags"), TEXT("Wall/table sockets this asset is permitted to mount onto."), TEXT("允许挂载插槽标签"), TEXT("允许本资产吸附挂载的目标插槽标签集合。"));
	AddEntry(TEXT("Prop_Variants"), TEXT("Variants"), TEXT("Color, material, and mesh variations."), TEXT("外观变体列表"), TEXT("颜色、材质和网格模型的可选变体列表。"));
	AddEntry(TEXT("Prop_PlacementRules"), TEXT("Placement Rules"), TEXT("Validation rules executed during preview and placement."), TEXT("放置规则列表"), TEXT("放置预览与正式提交流程执行的判定规则。"));
	AddEntry(TEXT("Prop_InventoryItemTag"), TEXT("Inventory Item Tag"), TEXT("Corresponding inventory ItemTag consumed upon placement."), TEXT("关联物品标签"), TEXT("放置此建筑所扣除的背包物品 ItemTag。"));
	AddEntry(TEXT("Prop_bRefundOnDemolish"), TEXT("Refund On Demolish"), TEXT("Whether 1 item is refunded to backpack when demolished."), TEXT("拆除时退还物品"), TEXT("拆除已放置建筑时是否退还 1 件物品到背包。"));

	// 3. Properties - UHBT_TemplateAssetDefinition
	AddEntry(TEXT("Prop_TemplateTags"), TEXT("Template Tags"), TEXT("Categorization tags for parcel order filtering."), TEXT("模板分类标签"), TEXT("地皮模板分类筛选标签集合。"));
	AddEntry(TEXT("Prop_PriceMoney"), TEXT("Price Money"), TEXT("Currency cost required to place order."), TEXT("建造费用 (金币)"), TEXT("下单建造需消耗的货币金额。"));
	AddEntry(TEXT("Prop_Resources"), TEXT("Required Resources"), TEXT("List of items consumed to construct this template."), TEXT("所需建造成本"), TEXT("建造本模板需从背包扣除的物品与数量列表。"));
	AddEntry(TEXT("Prop_RefundRatio"), TEXT("Refund Ratio"), TEXT("Refund percentage if order is cancelled (0 to 1)."), TEXT("取消退款比例"), TEXT("中途取消订单时的材料与金币退还比例（0~1）。"));
	AddEntry(TEXT("Prop_DaysToBuild"), TEXT("Days To Build"), TEXT("Construction duration in in-game days."), TEXT("建造工期 (天)"), TEXT("建造施工所需的游戏内自然天数。"));
	AddEntry(TEXT("Prop_ConstructionStageActorClass"), TEXT("Construction Stage Actor Class"), TEXT("Visual scaffolding Actor displayed during construction."), TEXT("施工阶段实体类"), TEXT("工期期间在地皮上呈现的脚手架/围栏表现 Actor。"));
	AddEntry(TEXT("Prop_CompletedActorClass"), TEXT("Completed Actor Class"), TEXT("PackedLevelActor class spawned upon completion."), TEXT("竣工实体 Actor 类"), TEXT("竣工后生成的最终实体 Actor 类（推荐 PackedLevelActor）。"));
	AddEntry(TEXT("Prop_CompletedTemplateLevel"), TEXT("Completed Template Level"), TEXT("Fallback Level Instance asset loaded upon completion."), TEXT("竣工关卡资产 (兜底)"), TEXT("竣工时加载的 Level Instance 关卡资产。"));

	// 4. Properties - UHBF_PlantAssetDefinition & FHBF_HarvestYield
	AddEntry(TEXT("Prop_ConfigSummary"), TEXT("Configuration Summary"), TEXT("Human-readable configuration summary."), TEXT("配置摘要 (自动生成)"), TEXT("由系统根据当前参数自动汇总的作物表现摘要。"));
	AddEntry(TEXT("Prop_CropCategory"), TEXT("Crop Category"), TEXT("Basic, Regrowable, FruitTree, Wild, Spreading."), TEXT("作物类型"), TEXT("作物大类分支：Basic 基础作物、Regrowable 再生作物、FruitTree 果树、Wild 野生作物、Spreading 蔓延作物。"));
	AddEntry(TEXT("Prop_GrowthDaysPerStage"), TEXT("Days Per Stage"), TEXT("In-game days required for plant to grow to the next variant (stage)."), TEXT("每阶段天数"), TEXT("每个生长阶段需要几个游戏日。总成熟天数 = 每阶段天数 ×（阶段总数 - 1）。"));
	AddEntry(TEXT("Prop_NumGrowthStages"), TEXT("Total Growth Stages"), TEXT("Total number of growth stages including seed stage 0."), TEXT("阶段总数（含种子）"), TEXT("生长阶段总数，阶段 0 为种子阶段。每个阶段需对应一条 VariantBits 变体。"));
	AddEntry(TEXT("Prop_DeadVariantBits"), TEXT("Wilted Variant Bits"), TEXT("VariantBits used when plant wilts/dies (-1 = do not change mesh)."), TEXT("枯萎外观 VariantBits"), TEXT("作物枯死时切换到的变体序号。-1 = 不切换外观。"));
	AddEntry(TEXT("Prop_bRequiresWater"), TEXT("Requires Water"), TEXT("Whether water is required each day to progress growth."), TEXT("需要浇水"), TEXT("勾选后，没浇水的那天不会推进生长进度。"));
	AddEntry(TEXT("Prop_MaxDaysWithoutWater"), TEXT("Max Days Without Water"), TEXT("Consecutive unwatered days before crop dies (0 = never dies)."), TEXT("连续缺水几天枯死"), TEXT("连续多少天没浇水会枯死。0 = 永不枯死，只停止生长。"));
	AddEntry(TEXT("Prop_bCanBeFertilized"), TEXT("Can Be Fertilized"), TEXT("Whether soil fertilizers apply buffs to this crop."), TEXT("可施肥"), TEXT("勾选后，地块上的肥料对本作物生效（加速、增产等）。"));
	AddEntry(TEXT("Prop_GrowSeasons"), TEXT("Grow Seasons"), TEXT("Seasons in which this crop can grow (empty = all seasons)."), TEXT("可生长季节"), TEXT("勾选本作物能生长的季节。未勾选任何季节表示全季节可种。"));
	AddEntry(TEXT("Prop_OutOfSeasonBehavior"), TEXT("Out Of Season Behavior"), TEXT("Behavior when season changes out of growing range (Die, StopGrowing, Unaffected)."), TEXT("过季行为"), TEXT("不在适宜生长季节时的行为：Die 立即枯死、StopGrowing 停止生长、Unaffected 不受影响。"));
	AddEntry(TEXT("Prop_SeedItemDefinition"), TEXT("Seed Item Definition"), TEXT("Soft reference to the seed item definition asset."), TEXT("种子物品定义"), TEXT("选择种子物品定义资产，系统可同步种子 Tag。"));
	AddEntry(TEXT("Prop_SeedItemTag"), TEXT("Seed Item Tag"), TEXT("Runtime item tag for the seed (auto-synchronized)."), TEXT("种子物品 Tag (自动同步)"), TEXT("运行时使用的轻量种子 Tag，由种子 ItemDefinition 自动同步。"));
	AddEntry(TEXT("Prop_HarvestYields"), TEXT("Harvest Yields"), TEXT("Items yielded upon harvest (can specify multiple products and drop chances)."), TEXT("收获产出"), TEXT("收获时给玩家的物品列表，支持多产物与概率配置。"));
	AddEntry(TEXT("Prop_MaxHarvestCount"), TEXT("Max Harvest Count"), TEXT("Maximum times this crop can be harvested (0 = unlimited)."), TEXT("最大收获次数"), TEXT("这株作物一生最多能被收获几次。0 = 无限。"));
	AddEntry(TEXT("Prop_RegrowStage"), TEXT("Regrow Stage"), TEXT("Stage to regress back to after harvest for Regrowable crops."), TEXT("收获后退回到第几阶段"), TEXT("收获后植株退回到哪个生长阶段（外观与进度同步回退）。"));
	AddEntry(TEXT("Prop_RegrowDays"), TEXT("Regrow Days (0=Auto)"), TEXT("Days needed to re-mature after harvest (0 = calculate from stage)."), TEXT("再生天数（0=自动）"), TEXT("摘完之后隔几天能再摘。填 0 表示按退回阶段自动计算。"));
	AddEntry(TEXT("Prop_FruitProductionIntervalDays"), TEXT("Fruit Interval Days"), TEXT("Days between fruit harvests once mature."), TEXT("产果间隔天数"), TEXT("树长成之后，每隔几天可以摘一次果。"));
	AddEntry(TEXT("Prop_FruitSeasons"), TEXT("Fruit Seasons"), TEXT("Seasons in which fruit tree produces fruit (empty = all seasons)."), TEXT("产果季节"), TEXT("果树结果的季节集合。未勾选任何季节表示全年结果。"));
	AddEntry(TEXT("Prop_SpreadFruitDefinition"), TEXT("Spread Fruit Definition"), TEXT("PlantAssetDefinition yielded by spreading vine."), TEXT("果实资产"), TEXT("梗结出来的果实 PlantAssetDefinition 独立资产。"));
	AddEntry(TEXT("Prop_SpreadIntervalDays"), TEXT("Spread Interval Days"), TEXT("Days between fruit spread attempts."), TEXT("蔓延产果间隔天数"), TEXT("梗长成后，每隔几个有效生长日尝试长一个果。"));
	AddEntry(TEXT("Prop_SpreadSearchRadius"), TEXT("Spread Search Radius (cm)"), TEXT("Search radius in cm for empty placement socket around vine."), TEXT("蔓延半径（厘米）"), TEXT("在梗周围多大范围内寻找空地长果实。"));
	AddEntry(TEXT("Prop_MaxSimultaneousFruits"), TEXT("Max Simultaneous Fruits"), TEXT("Maximum active fruits attached to vine at once."), TEXT("同时挂果上限"), TEXT("一根梗最多同时挂几个果。"));
	AddEntry(TEXT("Prop_SpreadSurfaceCategoryTag"), TEXT("Spread Surface Category Tag"), TEXT("Surface socket category required for spread fruit."), TEXT("果实占用的表面类别"), TEXT("果实生长所需的表面插槽类别标签。"));
	AddEntry(TEXT("Prop_ItemDefinition"), TEXT("Yield Item Definition"), TEXT("Soft reference to the harvested item definition asset."), TEXT("产出物品定义"), TEXT("直接选择产出的物品资产，系统可提取并同步 ItemTag。"));
	AddEntry(TEXT("Prop_ItemTag"), TEXT("Item Tag"), TEXT("Runtime item tag identity."), TEXT("产出物品 Tag (自动同步)"), TEXT("底层运行时物品标识。"));
	AddEntry(TEXT("Prop_MinCount"), TEXT("Min Count"), TEXT("Minimum yield quantity per harvest."), TEXT("最少数量"), TEXT("每次收获产出的最小数量。"));
	AddEntry(TEXT("Prop_MaxCount"), TEXT("Max Count"), TEXT("Maximum yield quantity per harvest."), TEXT("最多数量"), TEXT("每次收获产出的最大数量。"));
	AddEntry(TEXT("Prop_DropChance"), TEXT("Drop Chance"), TEXT("Drop probability between 0.0 and 1.0."), TEXT("掉落概率"), TEXT("该产物的掉落概率（0.0~1.0，1.0=100% 必定掉落）。"));

	// 5. Properties - FHBF_FertilizerEffect & UHBF_FarmingRegistry (aligned with actual struct fields)
	AddEntry(TEXT("Prop_BonusGrowthDaysPerDay"), TEXT("Bonus Growth Days Per Day"), TEXT("Extra growth days granted each valid in-game day (1 = one day counts as two)."), TEXT("每日额外生长天数"), TEXT("每个有效生长日额外增加的天数。0=不加速，1=一天当两天用。"));
	AddEntry(TEXT("Prop_YieldMultiplier"), TEXT("Yield Multiplier"), TEXT("Multiplier applied to final harvest yield."), TEXT("产出数量倍率"), TEXT("收获数量倍率。1.0=不变；1.5=+50%。"));
	AddEntry(TEXT("Prop_BonusDropChance"), TEXT("Bonus Drop Chance"), TEXT("Bonus drop probability added to each harvest yield drop chance."), TEXT("额外掉落概率加成"), TEXT("每条产出的掉落概率加成，最终 clamp 到 [0,1]。用于「概率掉落稀有产物」类肥料。"));
	AddEntry(TEXT("Prop_bRetainWater"), TEXT("Retain Water Across Days"), TEXT("When true, fertilized soil stays watered across day transitions while fertilizer remains active."), TEXT("跨日保持土壤湿润"), TEXT("勾选后，在肥料有效期内跨日结算时保持土壤湿润，不重置为干燥。"));
	AddEntry(TEXT("Prop_Plants"), TEXT("Registered Plants"), TEXT("All plant asset definitions indexed by this farming registry."), TEXT("作物列表"), TEXT("登记到耕作总注册表的全部作物资产定义。"));
	AddEntry(TEXT("Prop_FertilizerEffects"), TEXT("Fertilizer Effects"), TEXT("Mapping from fertilizer GameplayTag to runtime FHBF_FertilizerEffect."), TEXT("肥料效果表"), TEXT("肥料类型 GameplayTag 到运行时加成效果 FHBF_FertilizerEffect 的映射表。"));
	AddEntry(TEXT("Prop_WildSpawnRules"), TEXT("Wild Spawn Rules"), TEXT("Daily natural spawn rules for wild crops."), TEXT("野生生成规则"), TEXT("野生作物按季节与概率每日自然生成的规则列表。"));

	// 6. Categories
	AddEntry(TEXT("Cat_HomelandBuilder"), TEXT("Building"), TEXT("Homeland Builder Core"), TEXT("建造核心"), TEXT("家园建造核心参数"));
	AddEntry(TEXT("Cat_HomelandBuilder|Rules"), TEXT("Placement Rules"), TEXT("Placement validation rules"), TEXT("放置规则"), TEXT("放置与对齐判定规则"));
	AddEntry(TEXT("Cat_HomelandBuilder|Backpack"), TEXT("Backpack Bridge"), TEXT("Inventory item binding and refunds"), TEXT("背包桥接"), TEXT("物品关联与拆除退还"));
	AddEntry(TEXT("Cat_HomelandBuilder|Template"), TEXT("Template"), TEXT("Template settings"), TEXT("模板设置"), TEXT("建造模板参数"));
	AddEntry(TEXT("Cat_HomelandBuilder|Template|UI"), TEXT("Template UI"), TEXT("Presentation and tags"), TEXT("模板信息"), TEXT("模板名称、描述与图标"));
	AddEntry(TEXT("Cat_HomelandBuilder|Template|Cost"), TEXT("Template Cost"), TEXT("Currency and resource requirements"), TEXT("建造成本"), TEXT("金钱与材料消耗"));
	AddEntry(TEXT("Cat_HomelandBuilder|Template|Schedule"), TEXT("Template Schedule"), TEXT("Days to build"), TEXT("工期计划"), TEXT("建造所需自然天数"));
	AddEntry(TEXT("Cat_HomelandBuilder|Template|Visual"), TEXT("Template Visual"), TEXT("Completed actors and levels"), TEXT("竣工呈现"), TEXT("竣工实体类与关卡资产"));
	AddEntry(TEXT("Cat_Farming"), TEXT("Farming"), TEXT("Plant and crop configuration"), TEXT("耕作与作物"), TEXT("作物参数与收获产出"));
	AddEntry(TEXT("Cat_Farming|① 配置摘要"), TEXT("Summary"), TEXT("Configuration summary"), TEXT("① 配置摘要"), TEXT("作物配置大白话摘要"));
	AddEntry(TEXT("Cat_Farming|② 一键工具"), TEXT("Quick Tools"), TEXT("Authoring utilities"), TEXT("② 一键工具"), TEXT("作物常用一键生成工具"));
	AddEntry(TEXT("Cat_Farming|③ 作物类型"), TEXT("Crop Category"), TEXT("Crop branch selection"), TEXT("③ 作物类型"), TEXT("作物大类核心分支"));
	AddEntry(TEXT("Cat_Farming|④ 生长"), TEXT("Growth"), TEXT("Stages and days"), TEXT("④ 生长"), TEXT("生长阶段与天数配置"));
	AddEntry(TEXT("Cat_Farming|⑤ 需求"), TEXT("Requirements"), TEXT("Water and fertilizer needs"), TEXT("⑤ 需求"), TEXT("水分与肥料需求"));
	AddEntry(TEXT("Cat_Farming|⑥ 季节"), TEXT("Seasons"), TEXT("Seasonal compatibility"), TEXT("⑥ 季节"), TEXT("适宜季节与过季行为"));
	AddEntry(TEXT("Cat_Farming|⑦ 收获"), TEXT("Harvest"), TEXT("Seed binding and yields"), TEXT("⑦ 收获"), TEXT("种子关联与收获产出"));
	AddEntry(TEXT("Cat_Farming|⑧ 再生（再生作物/野生作物）"), TEXT("Regrowth"), TEXT("Regrowth parameters"), TEXT("⑧ 再生（再生作物/野生作物）"), TEXT("再生天数与回退阶段"));
	AddEntry(TEXT("Cat_Farming|⑨ 果树"), TEXT("Fruit Tree"), TEXT("Fruit tree production"), TEXT("⑨ 果树"), TEXT("果树产果周期与季节"));
	AddEntry(TEXT("Cat_Farming|⑩ 蔓延"), TEXT("Spreading"), TEXT("Spreading vine settings"), TEXT("⑩ 蔓延"), TEXT("蔓延果实与半径设置"));
}

const FHB_EditorLocRow* FHB_EditorLoc::FindLocRow(const FName& Key)
{
	if (Key.IsNone()) return nullptr;
	PopulateBuiltinEntries();
	return BuiltinLocEntries.Find(Key);
}

void FHB_EditorLoc::ApplyDetailsLocalization()
{
	if (IsRunningCommandlet()) return;
	PopulateBuiltinEntries();
	const bool bZh = ShouldUseChinese();
	FTextLocalizationResource LocResource;

	// 1. Reflect Classes and Structs
	TArray<UStruct*> StructsToLocalize = {
		UBuildingAssetDefinition::StaticClass(),
		UHBT_TemplateAssetDefinition::StaticClass(),
		UHBF_PlantAssetDefinition::StaticClass(),
		UHBF_FarmingRegistry::StaticClass(),
		FBuildVariantDefinition::StaticStruct(),
		FHBT_ResourceRequirement::StaticStruct(),
		FHBF_HarvestYield::StaticStruct(),
		FHBF_FertilizerEffect::StaticStruct()
	};

	// Localize Class Display Names directly
	TArray<TPair<UClass*, FName>> ClassesToLocalize = {
		{ UBuildingAssetDefinition::StaticClass(), TEXT("Class_UBuildingAssetDefinition") },
		{ UHBT_TemplateAssetDefinition::StaticClass(), TEXT("Class_UHBT_TemplateAssetDefinition") },
		{ UHBF_PlantAssetDefinition::StaticClass(), TEXT("Class_UHBF_PlantAssetDefinition") },
		{ UHBF_FarmingRegistry::StaticClass(), TEXT("Class_UHBF_FarmingRegistry") }
	};
	for (const auto& Pair : ClassesToLocalize)
	{
		if (UClass* Cls = Pair.Key)
		{
			if (const FHB_EditorLocRow* Row = FindLocRow(Pair.Value))
			{
				const FString ClsName = (bZh ? Row->Text_Zh : Row->Text_En).ToString();
				Cls->SetMetaData(TEXT("DisplayName"), *ClsName);
				LocResource.AddEntry(TEXT("UObjectDisplayNames"), Cls->GetName(), Cls->GetName(), ClsName, 100);
			}
		}
	}

	for (UStruct* Struct : StructsToLocalize)
	{
		if (!Struct) continue;

		for (TFieldIterator<FProperty> PropIt(Struct); PropIt; ++PropIt)
		{
			FProperty* Prop = *PropIt;
			if (!Prop) continue;

			const FName PropKeyName = FName(*FString::Printf(TEXT("Prop_%s"), *Prop->GetName()));
			const FHB_EditorLocRow* Row = FindLocRow(PropKeyName);
			if (!Row) continue;

			const FString DisplayNameStr = (bZh ? Row->Text_Zh : Row->Text_En).ToString();
			const FString ToolTipStr = (bZh ? Row->Tooltip_Zh : Row->Tooltip_En).ToString();
			if (DisplayNameStr.IsEmpty()) continue;

			Prop->SetMetaData(TEXT("DisplayName"), *DisplayNameStr);
			if (!ToolTipStr.IsEmpty()) Prop->SetMetaData(TEXT("ToolTip"), *ToolTipStr);

			const FString GroupKey = Prop->GetFullGroupName(false);
			LocResource.AddEntry(TEXT("UObjectDisplayNames"), GroupKey, Prop->GetName(), DisplayNameStr, 0);
			if (!ToolTipStr.IsEmpty())
			{
				LocResource.AddEntry(TEXT("UObjectToolTips"), GroupKey, Prop->GetName(), ToolTipStr, 0);
				LocResource.AddEntry(TEXT("UObjectShortTooltips"), GroupKey, Prop->GetName(), ToolTipStr, 0);
			}
		}
	}

	// 2. Localize Categories
	static const TArray<FName> Categories = {
		TEXT("HomelandBuilder"),
		TEXT("HomelandBuilder|Rules"),
		TEXT("HomelandBuilder|Backpack"),
		TEXT("HomelandBuilder|Template"),
		TEXT("HomelandBuilder|Template|UI"),
		TEXT("HomelandBuilder|Template|Cost"),
		TEXT("HomelandBuilder|Template|Schedule"),
		TEXT("HomelandBuilder|Template|Visual"),
		TEXT("Farming"),
		TEXT("Farming|① 配置摘要"),
		TEXT("Farming|② 一键工具"),
		TEXT("Farming|③ 作物类型"),
		TEXT("Farming|④ 生长"),
		TEXT("Farming|⑤ 需求"),
		TEXT("Farming|⑥ 季节"),
		TEXT("Farming|⑦ 收获"),
		TEXT("Farming|⑧ 再生（再生作物/野生作物）"),
		TEXT("Farming|⑨ 果树"),
		TEXT("Farming|⑩ 蔓延")
	};

	for (const FName& CatName : Categories)
	{
		const FName CatKeyName = FName(*FString::Printf(TEXT("Cat_%s"), *CatName.ToString()));
		const FHB_EditorLocRow* Row = FindLocRow(CatKeyName);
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

void FHB_EditorLoc::InitializeIfNeeded()
{
	if (bInitialized) return;
	bInitialized = true;
	PopulateBuiltinEntries();

	if (!CultureChangedHandle.IsValid() && FInternationalization::IsAvailable())
	{
		CultureChangedHandle = FInternationalization::Get().OnCultureChanged().AddStatic(&FHB_EditorLoc::OnGlobalLanguageChanged);
	}

	if (IsRunningCommandlet() || FApp::IsUnattended() || !FSlateApplication::IsInitialized()) return;
	ApplyDetailsLocalization();
}

void FHB_EditorLoc::Shutdown()
{
	if (CultureChangedHandle.IsValid())
	{
		if (FInternationalization::IsAvailable())
		{
			FInternationalization::Get().OnCultureChanged().Remove(CultureChangedHandle);
		}
		CultureChangedHandle.Reset();
	}

	OnLanguageChanged.Clear();
	BuiltinLocEntries.Reset();
	bInitialized = false;
}

FText FHB_EditorLoc::GetText(const FName& Key, const FText& FallbackEn)
{
	if (Key.IsNone()) return FallbackEn;
	PopulateBuiltinEntries();
	const bool bUseChinese = ShouldUseChinese();

	if (const FHB_EditorLocRow* Row = FindLocRow(Key))
	{
		if (bUseChinese && !Row->Text_Zh.IsEmpty()) return Row->Text_Zh;
		if (!Row->Text_En.IsEmpty()) return Row->Text_En;
	}

	return FallbackEn;
}

FText FHB_EditorLoc::GetTooltip(const FName& Key, const FText& FallbackEn)
{
	if (Key.IsNone()) return FallbackEn;
	PopulateBuiltinEntries();
	const bool bUseChinese = ShouldUseChinese();

	if (const FHB_EditorLocRow* Row = FindLocRow(Key))
	{
		if (bUseChinese && !Row->Tooltip_Zh.IsEmpty()) return Row->Tooltip_Zh;
		if (!Row->Tooltip_En.IsEmpty()) return Row->Tooltip_En;
	}

	return FallbackEn;
}
