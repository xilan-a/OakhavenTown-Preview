// Copyright @Cooker Dev

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/DirectionalLightComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Data/UDSC_CalendarConfigAsset.h"
#include "Data/UDSC_ClimateProfileAsset.h"
#include "Data/UDSC_SkyWeatherProfile.h"
#include "Editor.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Input/Events.h"
#include "InputCoreTypes.h"
#include "Misc/ScopeExit.h"
#include "Subsystems/UDSC_ControlSubsystem.h"
#include "Types/UDSC_CalendarTypes.h"
#include "Types/UDSC_ClimateTypes.h"
#include "UDSControllerEditor.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"
#include "Widgets/SNullWidget.h"
#include "Workbench/SUDSC_ClimateViews.h"
#include "Workbench/SUDSC_ParamPanel.h"
#include "Workbench/SUDSC_Workbench.h"
#include "Workbench/UDSC_PreviewSession.h"
#include "Workbench/UDSC_ViewportFocus.h"
#include "Workbench/UDSC_WorkbenchCommon.h"
#include <limits>

namespace
{
	/** 一段文字的字符数（中文按 1 个字符算）。 */
	int32 TextLength(const FString& Text) { return Text.Len(); }
}

// ------------------------------------------------------------------------------------------------
// 元数据覆盖：Profile 的每个可编辑字段都有中文标签、短提示、合法机位；数值字段有范围
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_Workbench_MetadataCoverageTest,
	"UDSController.Workbench.MetadataCoverage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_Workbench_MetadataCoverageTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const UStruct* ProfileStructs[] =
	{
		FUDSC_CloudParameters::StaticStruct(),
		FUDSC_CelestialParameters::StaticStruct(),
		FUDSC_AtmosphereParameters::StaticStruct(),
		FUDSC_SurfaceWindParameters::StaticStruct(),
	};

	int32 Checked = 0;
	for (const UStruct* Struct : ProfileStructs)
	{
		for (TFieldIterator<FProperty> It(Struct, EFieldIterationFlags::None); It; ++It)
		{
			const FProperty* Property = *It;
			if (!Property->HasAnyPropertyFlags(CPF_Edit)) continue;
			const FString Name = FString::Printf(TEXT("%s::%s"), *Struct->GetName(), *Property->GetName());
			++Checked;

			TestTrue(*(Name + TEXT(" has a DisplayName")), Property->HasMetaData(TEXT("DisplayName")));
			TestTrue(*(Name + TEXT(" has a ToolTip")), Property->HasMetaData(TEXT("ToolTip")));
			TestTrue(*(Name + TEXT(" ToolTip is short (<= 30 chars)")), TextLength(Property->GetMetaData(TEXT("ToolTip"))) <= 30);

			const FUDSC_ParamMeta Meta = FUDSC_ParamMeta::Read(Property);
			TestTrue(*(Name + TEXT(" has a valid viewport focus")), Meta.Focus != EUDSC_Focus::None);

			if (CastField<FNumericProperty>(Property))
			{
				TestTrue(*(Name + TEXT(" has ClampMin/ClampMax")), Meta.bHasClampMin && Meta.bHasClampMax);
				TestTrue(*(Name + TEXT(" UIMax is greater than UIMin")), Meta.UIMax > Meta.UIMin);
				TestTrue(*(Name + TEXT(" UI range lies within the clamp range")), Meta.UIMin >= Meta.ClampMin - KINDA_SMALL_NUMBER && Meta.UIMax <= Meta.ClampMax + KINDA_SMALL_NUMBER);
			}
		}
	}
	TestTrue(TEXT("Checked a reasonable number of profile fields"), Checked >= 20);

	// 气候资产的几个结构也必须有中文标签（工作台直接用它们生成参数行）
	const UStruct* ClimateStructs[] = { FUDSC_SolarSimulationSettings::StaticStruct(), FUDSC_WeatherContinuityRules::StaticStruct() };
	for (const UStruct* Struct : ClimateStructs)
	{
		for (TFieldIterator<FProperty> It(Struct, EFieldIterationFlags::None); It; ++It)
		{
			if (!It->HasAnyPropertyFlags(CPF_Edit)) continue;
			TestTrue(*FString::Printf(TEXT("%s::%s has a DisplayName"), *Struct->GetName(), *It->GetName()), It->HasMetaData(TEXT("DisplayName")));
		}
	}
	return true;
}

// ------------------------------------------------------------------------------------------------
// 机位数学：各机位的目标旋转符合预期
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_Workbench_FocusTransformMathTest,
	"UDSController.Workbench.FocusTransformMath",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_Workbench_FocusTransformMathTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FRotator Current(-10.0f, 123.0f, 0.0f);
	FRotator Sun(-35.0f, 40.0f, 0.0f);
	FRotator Moon(-20.0f, 220.0f, 0.0f);
	FRotator Out;

	TestTrue(TEXT("SkyZenith computes"), FUDSC_ViewportFocus::ComputeTargetRotation(EUDSC_Focus::SkyZenith, Current, Sun, Moon, Out));
	TestNearlyEqual(TEXT("SkyZenith looks up"), Out.Pitch, 70.0);
	TestNearlyEqual(TEXT("SkyZenith keeps yaw"), Out.Yaw, 123.0);

	TestTrue(TEXT("SkyHorizon computes"), FUDSC_ViewportFocus::ComputeTargetRotation(EUDSC_Focus::SkyHorizon, Current, Sun, Moon, Out));
	TestNearlyEqual(TEXT("SkyHorizon looks almost level"), Out.Pitch, 8.0);

	TestTrue(TEXT("Ground computes"), FUDSC_ViewportFocus::ComputeTargetRotation(EUDSC_Focus::Ground, Current, Sun, Moon, Out));
	TestNearlyEqual(TEXT("Ground looks down"), Out.Pitch, -55.0);
	TestNearlyEqual(TEXT("Ground keeps yaw"), Out.Yaw, 123.0);

	TestTrue(TEXT("MidAir computes"), FUDSC_ViewportFocus::ComputeTargetRotation(EUDSC_Focus::MidAir, Current, Sun, Moon, Out));
	TestNearlyEqual(TEXT("MidAir is level"), Out.Pitch, 0.0);

	// 看向太阳：相机朝向 = 光线传播方向的反方向
	TestTrue(TEXT("Sun computes"), FUDSC_ViewportFocus::ComputeTargetRotation(EUDSC_Focus::Sun, Current, Sun, Moon, Out));
	const FVector CameraForward = Out.Vector();
	const FVector ExpectedForward = -Sun.Vector();
	TestTrue(TEXT("Sun focus faces against the light direction"), CameraForward.Equals(ExpectedForward, 0.001));
	TestTrue(TEXT("Sun is above the horizon when light points downward"), CameraForward.Z > 0.0);

	TestTrue(TEXT("Moon computes"), FUDSC_ViewportFocus::ComputeTargetRotation(EUDSC_Focus::Moon, Current, Sun, Moon, Out));
	TestTrue(TEXT("Moon focus faces against the moonlight direction"), Out.Vector().Equals(-Moon.Vector(), 0.001));

	TestFalse(TEXT("Wide does not move the camera"), FUDSC_ViewportFocus::ComputeTargetRotation(EUDSC_Focus::Wide, Current, Sun, Moon, Out));
	TestFalse(TEXT("None does not move the camera"), FUDSC_ViewportFocus::ComputeTargetRotation(EUDSC_Focus::None, Current, Sun, Moon, Out));

	// 元数据字符串能解析成对应机位
	TestTrue(TEXT("Parse SkyZenith"), FUDSC_ParamMeta::ParseFocus(TEXT("SkyZenith")) == EUDSC_Focus::SkyZenith);
	TestTrue(TEXT("Parse is case-insensitive"), FUDSC_ParamMeta::ParseFocus(TEXT("ground")) == EUDSC_Focus::Ground);
	TestTrue(TEXT("Unknown string maps to None"), FUDSC_ParamMeta::ParseFocus(TEXT("Nowhere")) == EUDSC_Focus::None);
	return true;
}

// ------------------------------------------------------------------------------------------------
// 日出日落：赤道春分约 6:00 / 18:00；极夜返回 false
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_Workbench_SunriseSunsetTest,
	"UDSController.Workbench.SunriseSunset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_Workbench_SunriseSunsetTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	double Rise = 0.0, Set = 0.0;
	// 赤道、本初子午线、UTC，春分（第 80 天）
	TestTrue(TEXT("Equator equinox has a sunrise"), UDSC_SunMath::ComputeSunriseSunset(0.0, 0.0, 0.0, 80, Rise, Set));
	TestTrue(TEXT("Equator sunrise is around 06:00"), FMath::Abs(Rise - 6.0) < 0.35);
	TestTrue(TEXT("Equator sunset is around 18:00"), FMath::Abs(Set - 18.0) < 0.35);

	// 巴黎：夏至白天明显比冬至长
	double SummerRise = 0.0, SummerSet = 0.0, WinterRise = 0.0, WinterSet = 0.0;
	TestTrue(TEXT("Paris summer solstice"), UDSC_SunMath::ComputeSunriseSunset(48.8566, 2.3522, 1.0, 172, SummerRise, SummerSet));
	TestTrue(TEXT("Paris winter solstice"), UDSC_SunMath::ComputeSunriseSunset(48.8566, 2.3522, 1.0, 355, WinterRise, WinterSet));
	TestTrue(TEXT("Paris summer days are longer than winter days"), (SummerSet - SummerRise) > (WinterSet - WinterRise) + 5.0);

	// 北极圈内冬至极夜
	TestFalse(TEXT("Polar night has no sunrise"), UDSC_SunMath::ComputeSunriseSunset(80.0, 0.0, 0.0, 355, Rise, Set));
	// 北极圈内夏至极昼
	TestFalse(TEXT("Polar day has no sunset"), UDSC_SunMath::ComputeSunriseSunset(80.0, 0.0, 0.0, 172, Rise, Set));
	// [MIN-19] 精确南北极点 (±90°) 与 NaN 输入不得绕过极昼极夜检查
	TestFalse(TEXT("North Pole (+90) returns false without NaN bypass"), UDSC_SunMath::ComputeSunriseSunset(90.0, 0.0, 0.0, 80, Rise, Set));
	TestFalse(TEXT("South Pole (-90) returns false without NaN bypass"), UDSC_SunMath::ComputeSunriseSunset(-90.0, 0.0, 0.0, 80, Rise, Set));
	TestFalse(TEXT("NaN latitude returns false"), UDSC_SunMath::ComputeSunriseSunset(std::numeric_limits<double>::quiet_NaN(), 0.0, 0.0, 80, Rise, Set));

	TestEqual(TEXT("FormatHours pads minutes"), UDSC_SunMath::FormatHours(6.5), FString(TEXT("06:30")));
	TestEqual(TEXT("FormatHours wraps negative hours cleanly"), UDSC_SunMath::FormatHours(-0.5), FString(TEXT("23:30")));
	TestEqual(TEXT("FormatHours handles NaN safely"), UDSC_SunMath::FormatHours(std::numeric_limits<double>::quiet_NaN()), FString(TEXT("--:--")));
	return true;
}

// ------------------------------------------------------------------------------------------------
// 30 天模拟：同一种子结果完全一致；连续性规则越强，切换次数越少
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_Workbench_WeatherSimDeterministicTest,
	"UDSController.Workbench.WeatherSimDeterministic",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_Workbench_WeatherSimDeterministicTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UUDSC_ClimateProfileAsset* Climate = NewObject<UUDSC_ClimateProfileAsset>(GetTransientPackage());
	TestNotNull(TEXT("Created transient climate asset"), Climate);
	if (!Climate) return false;

	// 两种天气各 50%，按日烘焙，6 月 1~30 日
	Climate->SourceType = EUDSC_ClimateSourceType::BakedAssetData;
	Climate->Granularity = EUDSC_WeatherGranularity::Daily;
	FUDSC_WeatherPaletteEntry Clear;
	Clear.WeatherPresetId = FName(TEXT("Clear"));
	Clear.Family = EUDSC_WeatherFamily::Clear;
	FUDSC_WeatherPaletteEntry Rain;
	Rain.WeatherPresetId = FName(TEXT("Rain"));
	Rain.Family = EUDSC_WeatherFamily::Rain;
	Rain.bCountsAsRainForGameplay = true;
	Climate->WeatherPalette = { Clear, Rain };
	Climate->ContinuityRules.bEnableWeatherContinuity = false;

	for (int32 Day = 1; Day <= 30; ++Day)
	{
		FUDSC_CompiledClimateDayEntry Entry;
		Entry.Month = 6;
		Entry.Day = Day;
		FUDSC_CompiledClimateSlot Slot;
		Slot.SlotIndex = 0;
		Slot.NormalizedWeights = { 0.5f, 0.5f };
		Entry.Slots.Add(Slot);
		Climate->CompiledEntries.Add(Entry);
	}
	TestTrue(TEXT("Climate has compiled data"), Climate->HasCompiledData());

	TSharedRef<SUDSC_WeatherSimStrip> StripA = SNew(SUDSC_WeatherSimStrip);
	TSharedRef<SUDSC_WeatherSimStrip> StripB = SNew(SUDSC_WeatherSimStrip);
	TestTrue(TEXT("Simulation A succeeds"), StripA->Simulate(Climate, 2026, 6, 30, 777));
	TestTrue(TEXT("Simulation B succeeds"), StripB->Simulate(Climate, 2026, 6, 30, 777));
	TestEqual(TEXT("Daily granularity gives one slot per day"), StripA->GetSlotCount(), 30);
	TestEqual(TEXT("Same seed gives the same number of weather changes"), StripA->GetChangeCount(), StripB->GetChangeCount());

	// 没有连续性：独立掷骰，应该有不少切换
	const int32 FreeChanges = StripA->GetChangeCount();
	TestTrue(TEXT("Independent rolls change weather often"), FreeChanges >= 6);

	// 打开强连续性：最短持续时段拉长、惯性倍率拉高后，切换应明显变少
	Climate->ContinuityRules.bEnableWeatherContinuity = true;
	Climate->ContinuityRules.DryMinSlots = 6;
	Climate->ContinuityRules.PrecipitationMinSlots = 6;
	Climate->ContinuityRules.StayWeightMultiplier = 30.0f;
	Climate->ContinuityRules.PrecipitationStayWeightMultiplier = 30.0f;
	Climate->ContinuityRules.AbruptChangeChance = 0.0f;
	Climate->ContinuityRules.bRequireCloudTransitionForPrecipitation = false;
	TSharedRef<SUDSC_WeatherSimStrip> Sticky = SNew(SUDSC_WeatherSimStrip);
	TestTrue(TEXT("Sticky simulation succeeds"), Sticky->Simulate(Climate, 2026, 6, 30, 777));
	TestTrue(TEXT("Strong continuity gives fewer weather changes than independent rolls"), Sticky->GetChangeCount() < FreeChanges);

	// 没有任何天气时无法模拟
	UUDSC_ClimateProfileAsset* Empty = NewObject<UUDSC_ClimateProfileAsset>(GetTransientPackage(), NAME_None, RF_Transient);
	TSharedRef<SUDSC_WeatherSimStrip> EmptyStrip = SNew(SUDSC_WeatherSimStrip);
	TestFalse(TEXT("Empty palette cannot be simulated"), EmptyStrip->Simulate(Empty, 2026, 6, 30, 1));

	Climate->MarkAsGarbage();
	Empty->MarkAsGarbage();
	return true;
}

// ------------------------------------------------------------------------------------------------
// 预览会话：冲突灯光恢复、时间/天气/Profile 快照还原、DesignSettings 显式释放
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_Workbench_PreviewSessionRestoreAndCleanupTest,
	"UDSController.Workbench.PreviewSessionRestoreAndCleanup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_Workbench_PreviewSessionRestoreAndCleanupTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TempWorld = UWorld::CreateWorld(
		EWorldType::Editor,
		/*bInformEngineOfWorld*/ false,
		FName(TEXT("UDSC_PreviewSessionTestWorld")),
		GetTransientPackage(),
		/*bAddToRoot*/ false);
	TestNotNull(TEXT("Created isolated temporary Editor world"), TempWorld);
	if (!TempWorld) return false;

	TSharedRef<FUDSC_PreviewSession> Session = MakeShared<FUDSC_PreviewSession>();
	UUDSC_SkyWeatherProfile* InitialProfile = NewObject<UUDSC_SkyWeatherProfile>(GetTransientPackage(), NAME_None, RF_Transient);
	UUDSC_SkyWeatherProfile* PreviewProfile = NewObject<UUDSC_SkyWeatherProfile>(GetTransientPackage(), NAME_None, RF_Transient);
	UUDSC_SkyWeatherProfile* InitialPreset = NewObject<UUDSC_SkyWeatherProfile>(GetTransientPackage(), NAME_None, RF_Transient);
	UUDSC_SkyWeatherProfile* PreviewPreset = NewObject<UUDSC_SkyWeatherProfile>(GetTransientPackage(), NAME_None, RF_Transient);

	ON_SCOPE_EXIT
	{
		Session->End();
		if (TempWorld)
		{
			TempWorld->DestroyWorld(/*bInformEngineOfWorld*/ false);
			TempWorld->MarkAsGarbage();
		}
		if (InitialProfile) InitialProfile->MarkAsGarbage();
		if (PreviewProfile) PreviewProfile->MarkAsGarbage();
		if (InitialPreset) InitialPreset->MarkAsGarbage();
		if (PreviewPreset) PreviewPreset->MarkAsGarbage();
	};

	UUDSC_ControlSubsystem* Sub = TempWorld->GetSubsystem<UUDSC_ControlSubsystem>();
	TestNotNull(TEXT("UUDSC_ControlSubsystem exists on Editor world"), Sub);
	if (!Sub) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.ObjectFlags |= RF_Transient;

	// 1. 生成模拟 UDS 天空 Actor（带真实天空组件以触发冲突环境灯光抑制）
	AActor* SkyActor = TempWorld->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, SpawnParams);
	TestNotNull(TEXT("Spawned mock SkyActor"), SkyActor);
	if (!SkyActor) return false;
	USkyAtmosphereComponent* SkyAtmos = NewObject<USkyAtmosphereComponent>(SkyActor, TEXT("MockSkyAtmos"), RF_Transient);
	SkyActor->SetRootComponent(SkyAtmos);
	SkyAtmos->RegisterComponent();
	SkyActor->Tags.Add(FName(TEXT("Ultra_Dynamic_Sky")));
	SkyActor->Tags.Add(FName(TEXT("UDSC.Sky")));

	// 2. 生成关卡原本可见的 DirectionalLight 冲突灯光 Actor
	AActor* ConflictingLightActor = TempWorld->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, SpawnParams);
	TestNotNull(TEXT("Spawned conflicting light actor"), ConflictingLightActor);
	if (!ConflictingLightActor) return false;
	UDirectionalLightComponent* DirLight = NewObject<UDirectionalLightComponent>(ConflictingLightActor, TEXT("ConflictingDirLight"), RF_Transient);
	ConflictingLightActor->SetRootComponent(DirLight);
	DirLight->SetVisibility(true, false);
	DirLight->RegisterComponent();
	ConflictingLightActor->SetActorHiddenInGame(false);

	// 预设关卡初始状态（09:30、InitialProfile、InitialPreset，且冲突灯光处于正常可见状态）
	Sub->ApplySkyWeatherProfile(InitialProfile, 0.0f);
	Sub->SetWeatherPreset(InitialPreset, 0.0f);
	Sub->SetTimeOfDay(950.0f, false);
	Sub->RestoreConflictingLevelEnvironmentActors();

	TestTrue(TEXT("Conflicting DirectionalLightComponent initially visible"), DirLight->GetVisibleFlag());
	TestFalse(TEXT("Conflicting DirectionalLightComponent initially not hidden in game"), DirLight->bHiddenInGame);
	TestFalse(TEXT("DesignSettings not allocated before ApplyProfile"), Session->HasDesignSettings());

	// 3. 启动预览会话：DiscoverActors 会自动抑制冲突灯光组件，且会话已捕获初始快照
	Session->Begin(TempWorld);
	TestTrue(TEXT("PreviewSession is active after Begin"), Session->IsActive());
	TestEqual(TEXT("PreviewSession discovered SkyActor"), Session->GetSky(), SkyActor);
	TestFalse(TEXT("Conflicting DirectionalLightComponent hidden while previewing"), DirLight->GetVisibleFlag());
	TestTrue(TEXT("Conflicting DirectionalLightComponent hidden in game while previewing"), DirLight->bHiddenInGame);

	// 4. 在预览会话中修改 Profile、天气与时间，验证 DesignSettings 惰性初始化与时间推送
	Session->ApplyProfile(PreviewProfile);
	TestTrue(TEXT("DesignSettings lazily created on ApplyProfile"), Session->HasDesignSettings());

	Sub->ApplySkyWeatherProfile(PreviewProfile, 0.0f);
	Sub->SetWeatherPreset(PreviewPreset, 0.0f);
	Session->SetTimeHours(18.25f);
	TestNearlyEqual(TEXT("SetTimeHours updated subsystem TimeOfDay to 1825"), Sub->GetCurrentTimeOfDay(), 1825.0f);

	// 5. 调用 Restore()：必须恢复初始 Profile、初始天气预设、初始时间（950）及被抑制的冲突灯光组件
	Session->Restore();
	TestTrue(TEXT("Session remains active after Restore()"), Session->IsActive());
	TestEqual(TEXT("Restore() restored SavedProfile"), Sub->GetActiveProfile(), static_cast<const UUDSC_SkyWeatherProfile*>(InitialProfile));
	TestEqual(TEXT("Restore() restored SavedWeatherPreset"), Sub->GetCurrentWeatherPreset(), static_cast<UObject*>(InitialPreset));
	TestNearlyEqual(TEXT("Restore() restored SavedTimeHours (950)"), Sub->GetCurrentTimeOfDay(), 950.0f);
	TestTrue(TEXT("Restore() restored DirectionalLightComponent visibility"), DirLight->GetVisibleFlag());
	TestFalse(TEXT("Restore() restored DirectionalLightComponent HiddenInGame"), DirLight->bHiddenInGame);

	// 6. 再次触发预览改动后调用 End()：验证冲突灯光恢复且 DesignSettings 强引用被显式清空
	Session->SetTimeHours(22.0f);
	TestFalse(TEXT("SetTimeHours re-suppressed conflicting DirectionalLightComponent during preview"), DirLight->GetVisibleFlag());

	Session->End();
	TestFalse(TEXT("Session inactive after End()"), Session->IsActive());
	TestFalse(TEXT("DesignSettings TStrongObjectPtr released on End()"), Session->HasDesignSettings());
	TestTrue(TEXT("End() restored DirectionalLightComponent visibility"), DirLight->GetVisibleFlag());
	TestFalse(TEXT("End() restored DirectionalLightComponent HiddenInGame"), DirLight->bHiddenInGame);
	TestNearlyEqual(TEXT("End() restored SavedTimeHours (950)"), Sub->GetCurrentTimeOfDay(), 950.0f);

	return true;
}

// ------------------------------------------------------------------------------------------------
// 参数面板安全：FUDSC_PropTarget 弱引用偏移校验与 SUDSC_CompassDial 焦点丢失防泄漏
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_Workbench_ParamPanelSafetyAndCaptureLostTest,
	"UDSController.Workbench.ParamPanelSafetyAndCaptureLost",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_Workbench_ParamPanelSafetyAndCaptureLostTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. FUDSC_PropTarget：合法成员偏移解析、越界拒绝与 GC 标记后安全返回空指针
	UUDSC_SkyWeatherProfile* Profile = NewObject<UUDSC_SkyWeatherProfile>(GetTransientPackage(), NAME_None, RF_Transient);
	TestNotNull(TEXT("Created transient profile for FUDSC_PropTarget test"), Profile);
	if (!Profile) return false;

	FUDSC_PropTarget ValidTarget;
	ValidTarget.Bind(Profile, FUDSC_CloudParameters::StaticStruct(), &Profile->Clouds);
	TestTrue(TEXT("Valid member struct container binds"), ValidTarget.bBound);

	UObject* ResolvedOwner = nullptr;
	const UStruct* ResolvedStruct = nullptr;
	void* ResolvedContainer = ValidTarget.ResolveMutable(ResolvedOwner, ResolvedStruct);
	TestEqual(TEXT("ResolveMutable returns exact Clouds member address"), ResolvedContainer, static_cast<void*>(&Profile->Clouds));
	TestEqual(TEXT("ResolveMutable outputs Profile owner"), ResolvedOwner, static_cast<UObject*>(Profile));
	TestEqual(TEXT("ResolveMutable outputs Cloud struct"), ResolvedStruct, static_cast<const UStruct*>(FUDSC_CloudParameters::StaticStruct()));

	FUDSC_CloudParameters DetachedStackStruct;
	FUDSC_PropTarget OutOfBoundsTarget;
	OutOfBoundsTarget.Bind(Profile, FUDSC_CloudParameters::StaticStruct(), &DetachedStackStruct);
	TestFalse(TEXT("Out-of-bounds stack struct container is rejected"), OutOfBoundsTarget.bBound);
	TestNull(TEXT("Out-of-bounds target resolves to nullptr"), OutOfBoundsTarget.ResolveMutable(ResolvedOwner, ResolvedStruct));

	Profile->MarkAsGarbage();
	TestNull(TEXT("ResolveMutable returns nullptr once Owner is marked garbage"), ValidTarget.ResolveMutable(ResolvedOwner, ResolvedStruct));

	// 2. SUDSC_CompassDial：拖动中丢失鼠标捕获（如 Alt-Tab）必须重置 bDragging 并触发一次 OnDragEnd
	int32 DragBeginCount = 0;
	int32 DragEndCount = 0;
	TSharedRef<SUDSC_CompassDial> Compass = SNew(SUDSC_CompassDial)
		.Angle(90.0f)
		.OnDragBegin_Lambda([&DragBeginCount]() { ++DragBeginCount; })
		.OnDragEnd_Lambda([&DragEndCount]() { ++DragEndCount; });

	const FGeometry Geometry = FGeometry::MakeRoot(FVector2D(36.0f, 36.0f), FSlateLayoutTransform());
	TSet<FKey> PressedButtons;
	PressedButtons.Add(EKeys::LeftMouseButton);
	const FPointerEvent MouseDownEvent(
		0,
		FVector2D(30.0f, 18.0f),
		FVector2D(30.0f, 18.0f),
		PressedButtons,
		EKeys::LeftMouseButton,
		0.0f,
		FModifierKeysState());

	Compass->OnMouseButtonDown(Geometry, MouseDownEvent);
	TestTrue(TEXT("Compass enters dragging state on LeftMouseButton down"), Compass->IsDragging());
	TestEqual(TEXT("OnDragBegin fired once"), DragBeginCount, 1);
	TestEqual(TEXT("OnDragEnd not yet fired"), DragEndCount, 0);

	Compass->OnMouseCaptureLost(FCaptureLostEvent());
	TestFalse(TEXT("Compass clears bDragging on OnMouseCaptureLost"), Compass->IsDragging());
	TestEqual(TEXT("OnMouseCaptureLost fires OnDragEnd once"), DragEndCount, 1);

	Compass->OnMouseCaptureLost(FCaptureLostEvent());
	TestEqual(TEXT("Repeated OnMouseCaptureLost while idle does not double-fire OnDragEnd"), DragEndCount, 1);

	return true;
}

// ------------------------------------------------------------------------------------------------
// [CRIT-08] 预览会话重连快照、空初始天气清空、PreSaveExternalActors 钩子与 Actor 替换
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_Workbench_PreviewSessionReconnectEmptyWeatherAndOfpaTest,
	"UDSController.Workbench.PreviewSessionReconnectEmptyWeatherAndOfpa",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_Workbench_PreviewSessionReconnectEmptyWeatherAndOfpaTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TempWorld = UWorld::CreateWorld(
		EWorldType::Editor,
		/*bInformEngineOfWorld*/ false,
		FName(TEXT("UDSC_PreviewReconnectTestWorld")),
		GetTransientPackage(),
		/*bAddToRoot*/ false);
	TestNotNull(TEXT("Created isolated temporary Editor world"), TempWorld);
	if (!TempWorld) return false;

	TSharedRef<FUDSC_PreviewSession> Session = MakeShared<FUDSC_PreviewSession>();
	UUDSC_SkyWeatherProfile* PreviewPreset = NewObject<UUDSC_SkyWeatherProfile>(GetTransientPackage(), NAME_None, RF_Transient);

	int32 RestoredBroadcasts = 0;
	int32 EndedBroadcasts = 0;
	const FDelegateHandle RestoredHandle = Session->OnSessionRestored.AddLambda([&RestoredBroadcasts]() { ++RestoredBroadcasts; });
	const FDelegateHandle EndedHandle = Session->OnSessionEnded.AddLambda([&EndedBroadcasts]() { ++EndedBroadcasts; });

	ON_SCOPE_EXIT
	{
		Session->OnSessionRestored.Remove(RestoredHandle);
		Session->OnSessionEnded.Remove(EndedHandle);
		Session->End();
		if (TempWorld)
		{
			TempWorld->DestroyWorld(/*bInformEngineOfWorld*/ false);
			TempWorld->MarkAsGarbage();
		}
		if (PreviewPreset) PreviewPreset->MarkAsGarbage();
	};

	UUDSC_ControlSubsystem* Sub = TempWorld->GetSubsystem<UUDSC_ControlSubsystem>();
	TestNotNull(TEXT("ControlSubsystem available"), Sub);
	if (!Sub) return false;

	// 1. 空世界（无 UDS/UDW）下 Begin 不得锁存 bHasSnapshot=true
	Session->Begin(TempWorld);
	TestTrue(TEXT("Session active even in empty world"), Session->IsActive());
	TestFalse(TEXT("Empty world does NOT latch bHasSnapshot=true"), Session->HasSnapshot());
	TestFalse(TEXT("Empty world does NOT latch bHasSnapshotTime=true"), Session->HasSnapshotTime());
	TestTrue(TEXT("PreSaveExternalActors delegate bound on Begin"), Session->IsBoundToPreSaveExternalActors());

	// 2. 放置 UDS SkyActor 并设时间为 1450 后调用 Begin(TempWorld) 重连：必须捕获新快照（1450 而非 800）
	FActorSpawnParameters SpawnParams;
	SpawnParams.ObjectFlags |= RF_Transient;
	AActor* SkyActor1 = TempWorld->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, SpawnParams);
	TestNotNull(TEXT("Spawned SkyActor1"), SkyActor1);
	if (!SkyActor1) return false;
	USkyAtmosphereComponent* SkyAtmos1 = NewObject<USkyAtmosphereComponent>(SkyActor1, TEXT("SkyAtmos1"), RF_Transient);
	SkyActor1->SetRootComponent(SkyAtmos1);
	SkyAtmos1->RegisterComponent();
	SkyActor1->Tags.Add(FName(TEXT("Ultra_Dynamic_Sky")));
	SkyActor1->Tags.Add(FName(TEXT("UDSC.Sky")));

	Sub->SetTimeOfDay(1450.0f, false);
	TestNull(TEXT("Initial CurrentWeatherPreset is null"), Sub->GetCurrentWeatherPreset());

	Session->Begin(TempWorld);
	TestTrue(TEXT("Reconnect after placing SkyActor1 captured snapshot"), Session->HasSnapshot());
	TestEqual(TEXT("Session tracks SkyActor1"), Session->GetSky(), SkyActor1);

	// 3. 预览修改时间 + 写入非空天气（初始为空）-> Restore() 必须将时间恢复到 1450 且将 CurrentWeatherPreset 清空为 nullptr
	Session->SetTimeHours(21.0f);
	TestNearlyEqual(TEXT("Preview pushed time to 2100"), Sub->GetCurrentTimeOfDay(), 2100.0f);
	Sub->SetWeatherPreset(PreviewPreset, 0.0f);
	TestEqual(TEXT("Subsystem weather mutated to PreviewPreset"), Sub->GetCurrentWeatherPreset(), static_cast<UObject*>(PreviewPreset));

	Session->Restore();
	TestNearlyEqual(TEXT("Restore() restored SkyActor1 initial time 1450 (not stale 800)"), Sub->GetCurrentTimeOfDay(), 1450.0f);
	TestNull(TEXT("Restore() cleared CurrentWeatherPreset when initial weather was null"), Sub->GetCurrentWeatherPreset());
	TestEqual(TEXT("OnSessionRestored fired once"), RestoredBroadcasts, 1);

	// 4. UE 5.9 OFPA 外部 Actor 保存钩子：广播 PreSaveExternalActors(TempWorld) 立即还原预览值
	Session->SetTimeHours(22.5f);
	TestNearlyEqual(TEXT("Preview pushed time to 2250 before OFPA save"), Sub->GetCurrentTimeOfDay(), 2250.0f);
	FEditorDelegates::PreSaveExternalActors.Broadcast(TempWorld);
	TestNearlyEqual(TEXT("PreSaveExternalActors restored time back to 1450"), Sub->GetCurrentTimeOfDay(), 1450.0f);
	TestEqual(TEXT("OnSessionRestored fired again on PreSaveExternalActors"), RestoredBroadcasts, 2);

	// 5. 替换 SkyActor1 -> SkyActor2 后重连：先还原旧目标再捕获新目标快照
	SkyActor1->Tags.Empty();
	AActor* SkyActor2 = TempWorld->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, SpawnParams);
	TestNotNull(TEXT("Spawned SkyActor2"), SkyActor2);
	if (!SkyActor2) return false;
	USkyAtmosphereComponent* SkyAtmos2 = NewObject<USkyAtmosphereComponent>(SkyActor2, TEXT("SkyAtmos2"), RF_Transient);
	SkyActor2->SetRootComponent(SkyAtmos2);
	SkyAtmos2->RegisterComponent();
	SkyActor2->Tags.Add(FName(TEXT("Ultra_Dynamic_Sky")));
	SkyActor2->Tags.Add(FName(TEXT("UDSC.Sky")));

	Session->Begin(TempWorld);
	TestEqual(TEXT("Session reconnected to SkyActor2"), Session->GetSky(), SkyActor2);
	TestTrue(TEXT("Session holds snapshot for SkyActor2"), Session->HasSnapshot());

	// 6. End() 清理所有委托绑定并广播 OnSessionEnded
	Session->End();
	TestFalse(TEXT("PreSaveExternalActors unbound on End"), Session->IsBoundToPreSaveExternalActors());
	TestEqual(TEXT("OnSessionEnded fired once"), EndedBroadcasts, 1);

	return true;
}

// ------------------------------------------------------------------------------------------------
// [MAJ-32] FUDSC_ViewportFocus 状态机：Wide/None/无日月不锁存原机位，MidAir 拖拽中不误释放 Realtime
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_Workbench_ViewportFocusStateMachineTest,
	"UDSController.Workbench.ViewportFocusStateMachine",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_Workbench_ViewportFocusStateMachineTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FUDSC_ViewportFocus Focus;
	const FRotator LevelView(0.0f, 45.0f, 0.0f);
	const FRotator SunRot(-35.0f, 120.0f, 0.0f);
	const FRotator MoonRot(-20.0f, 300.0f, 0.0f);
	FRotator Target = FRotator::ZeroRotator;

	// 1. Wide / None 不得锁存 OriginalRotation 或开启 Realtime
	TestFalse(TEXT("Wide focus rejected"), Focus.BeginWithExplicitStateForTests(EUDSC_Focus::Wide, LevelView, true, SunRot, MoonRot, Target));
	TestFalse(TEXT("Wide did not latch OriginalRotation"), Focus.HasOriginalRotation());
	TestFalse(TEXT("Wide did not override Realtime"), Focus.IsRealtimeOverridden());

	TestFalse(TEXT("None focus rejected"), Focus.BeginWithExplicitStateForTests(EUDSC_Focus::None, LevelView, true, SunRot, MoonRot, Target));
	TestFalse(TEXT("None did not latch OriginalRotation"), Focus.HasOriginalRotation());

	// 2. 无 UDS 日月旋转时，Sun / Moon 必须拒绝且不得锁存原机位
	TestFalse(TEXT("Sun focus rejected when GetSunAndMoonRotation fails"), Focus.BeginWithExplicitStateForTests(EUDSC_Focus::Sun, LevelView, false, FRotator::ZeroRotator, FRotator::ZeroRotator, Target));
	TestFalse(TEXT("Failed Sun did not latch OriginalRotation"), Focus.HasOriginalRotation());
	TestFalse(TEXT("Moon focus rejected when GetSunAndMoonRotation fails"), Focus.BeginWithExplicitStateForTests(EUDSC_Focus::Moon, LevelView, false, FRotator::ZeroRotator, FRotator::ZeroRotator, Target));
	TestFalse(TEXT("Failed Moon did not latch OriginalRotation"), Focus.HasOriginalRotation());

	// 3. 平视（Pitch=0）下拖动 MidAir（Target == OriginalRotation）：到达后不得在拖拽中误释放 Realtime
	TestTrue(TEXT("MidAir focus begins cleanly"), Focus.BeginWithExplicitStateForTests(EUDSC_Focus::MidAir, LevelView, true, SunRot, MoonRot, Target));
	TestTrue(TEXT("MidAir latched OriginalRotation"), Focus.HasOriginalRotation());
	TestTrue(TEXT("MidAir enabled Realtime override"), Focus.IsRealtimeOverridden());
	TestFalse(TEXT("MidAir is NOT returning to original while dragging"), Focus.IsReturningToOriginal());

	FRotator Blended = FRotator::ZeroRotator;
	Focus.AdvanceAnimationForTests(0.5f, Blended);
	TestFalse(TEXT("MidAir interpolation completed"), Focus.IsMoving());
	TestTrue(TEXT("OriginalRotation preserved while still dragging MidAir"), Focus.HasOriginalRotation());
	TestTrue(TEXT("Realtime override preserved while still dragging MidAir"), Focus.IsRealtimeOverridden());

	// 4. 松手 EndForTests() 触发显式回位，完成后才释放原机位与 Realtime
	Focus.EndForTests();
	TestTrue(TEXT("EndForTests enters explicit returning state"), Focus.IsReturningToOriginal());
	Focus.AdvanceAnimationForTests(0.5f, Blended);
	TestFalse(TEXT("Returning completed clears HasOriginalRotation"), Focus.HasOriginalRotation());
	TestFalse(TEXT("Returning completed releases Realtime override"), Focus.IsRealtimeOverridden());
	TestFalse(TEXT("Returning flag cleared after completion"), Focus.IsReturningToOriginal());

	// 5. 锁定机位模式下 EndForTests 不回位，Shutdown 清理全部状态
	Focus.SetLocked(true);
	TestTrue(TEXT("SkyZenith begins while locked"), Focus.BeginWithExplicitStateForTests(EUDSC_Focus::SkyZenith, LevelView, true, SunRot, MoonRot, Target));
	Focus.EndForTests();
	TestFalse(TEXT("Locked mode suppresses return on End"), Focus.IsReturningToOriginal());
	TestTrue(TEXT("Locked mode keeps OriginalRotation"), Focus.HasOriginalRotation());
	Focus.Shutdown();
	TestFalse(TEXT("Shutdown clears HasOriginalRotation"), Focus.HasOriginalRotation());
	TestFalse(TEXT("Shutdown clears Realtime override"), Focus.IsRealtimeOverridden());

	return true;
}

// ------------------------------------------------------------------------------------------------
// [MAJ-31] & [MAJ-34] 单侧 ClampMin 生效 + SUDSC_ParamPanel PulseFocus 句柄取消与防泄漏
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_Workbench_ParamPanelClampMinAndPulseFocusTest,
	"UDSController.Workbench.ParamPanelClampMinAndPulseFocus",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_Workbench_ParamPanelClampMinAndPulseFocusTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. [MAJ-34] 验证 7 个连续性规则字段 + DefaultRandomDaysWithoutEvents 的单侧 ClampMin 均独立解析成功
	const TArray<FName> ContinuityMin1Fields = {
		GET_MEMBER_NAME_CHECKED(FUDSC_WeatherContinuityRules, DryMinSlots),
		GET_MEMBER_NAME_CHECKED(FUDSC_WeatherContinuityRules, PrecipitationMinSlots),
		GET_MEMBER_NAME_CHECKED(FUDSC_WeatherContinuityRules, SoftMaxSlots),
		GET_MEMBER_NAME_CHECKED(FUDSC_WeatherContinuityRules, StayWeightMultiplier),
		GET_MEMBER_NAME_CHECKED(FUDSC_WeatherContinuityRules, PrecipitationStayWeightMultiplier),
		GET_MEMBER_NAME_CHECKED(FUDSC_WeatherContinuityRules, FamilyWeightMultiplier),
		GET_MEMBER_NAME_CHECKED(FUDSC_WeatherContinuityRules, CloudBridgeWeightMultiplier),
	};

	const UScriptStruct* RulesStruct = FUDSC_WeatherContinuityRules::StaticStruct();
	for (const FName& FieldName : ContinuityMin1Fields)
	{
		const FProperty* Prop = RulesStruct->FindPropertyByName(FieldName);
		TestNotNull(*FString::Printf(TEXT("Found property %s"), *FieldName.ToString()), Prop);
		if (!Prop) continue;
		const FUDSC_ParamMeta Meta = FUDSC_ParamMeta::Read(Prop);
		TestTrue(*FString::Printf(TEXT("%s has ClampMin"), *FieldName.ToString()), Meta.bHasClampMin);
		TestFalse(*FString::Printf(TEXT("%s does not force ClampMax"), *FieldName.ToString()), Meta.bHasClampMax);
		TestNearlyEqual(*FString::Printf(TEXT("%s ClampMin == 1.0"), *FieldName.ToString()), Meta.ClampMin, 1.0);
	}

	const FProperty* RandomDaysProp = UUDSC_CalendarConfigAsset::StaticClass()->FindPropertyByName(
		GET_MEMBER_NAME_CHECKED(UUDSC_CalendarConfigAsset, DefaultRandomDaysWithoutEvents));
	TestNotNull(TEXT("Found DefaultRandomDaysWithoutEvents"), RandomDaysProp);
	if (RandomDaysProp)
	{
		const FUDSC_ParamMeta Meta = FUDSC_ParamMeta::Read(RandomDaysProp);
		TestTrue(TEXT("DefaultRandomDaysWithoutEvents has ClampMin"), Meta.bHasClampMin);
		TestFalse(TEXT("DefaultRandomDaysWithoutEvents has no ClampMax"), Meta.bHasClampMax);
		TestNearlyEqual(TEXT("DefaultRandomDaysWithoutEvents ClampMin == 0.0"), Meta.ClampMin, 0.0);
	}

	// 2. [MAJ-31] PulseFocus 重入、BeginEdit 打断与析构时均取消旧 Ticker 并配对补发 OnDragEnd
	UUDSC_SkyWeatherProfile* Profile = NewObject<UUDSC_SkyWeatherProfile>(GetTransientPackage(), NAME_None, RF_Transient);
	TestNotNull(TEXT("Created transient profile"), Profile);
	if (!Profile) return false;
	ON_SCOPE_EXIT { Profile->MarkAsGarbage(); };

	int32 DragBeginCount = 0;
	int32 DragEndCount = 0;
	TSharedPtr<SUDSC_ParamPanel> Panel = SNew(SUDSC_ParamPanel)
		.Owner(Profile)
		.Struct(FUDSC_CloudParameters::StaticStruct())
		.Container(&Profile->Clouds)
		.OnDragBegin_Lambda([&DragBeginCount](EUDSC_Focus) { ++DragBeginCount; })
		.OnDragEnd_Lambda([&DragEndCount]() { ++DragEndCount; });

	Panel->TriggerPulseFocusForTests(EUDSC_Focus::SkyZenith);
	TestTrue(TEXT("PulseFocus is pending after trigger"), Panel->IsPulseFocusPendingForTests());
	TestEqual(TEXT("DragBeginCount == 1 after first pulse"), DragBeginCount, 1);
	TestEqual(TEXT("DragEndCount == 0 while pulse pending"), DragEndCount, 0);

	// 重入 PulseFocus：取消前一次并先补发 OnDragEnd
	Panel->TriggerPulseFocusForTests(EUDSC_Focus::MidAir);
	TestTrue(TEXT("PulseFocus pending after re-entry"), Panel->IsPulseFocusPendingForTests());
	TestEqual(TEXT("DragBeginCount == 2 after second pulse"), DragBeginCount, 2);
	TestEqual(TEXT("DragEndCount == 1 after cancelling first pulse"), DragEndCount, 1);

	// 开始拖动 BeginEdit：取消挂起的 PulseFocus 并先补发 OnDragEnd，再开始新拖动
	Panel->BeginEditForTests(EUDSC_Focus::Ground);
	TestFalse(TEXT("PulseFocus cleared when BeginEdit starts"), Panel->IsPulseFocusPendingForTests());
	TestEqual(TEXT("DragEndCount == 2 after BeginEdit cancelled pulse"), DragEndCount, 2);
	TestEqual(TEXT("DragBeginCount == 3 after BeginEdit"), DragBeginCount, 3);

	Panel->EndEditForTests();
	TestEqual(TEXT("DragEndCount == 3 after EndEdit"), DragEndCount, 3);

	// 挂起 PulseFocus 期间切页销毁面板：析构必须取消 Ticker 并补发 OnDragEnd，防止视口卡死
	Panel->TriggerPulseFocusForTests(EUDSC_Focus::Sun);
	TestTrue(TEXT("PulseFocus pending before panel destruction"), Panel->IsPulseFocusPendingForTests());
	TestEqual(TEXT("DragBeginCount == 4"), DragBeginCount, 4);

	Panel.Reset();
	TestEqual(TEXT("Destructor fired final OnDragEnd so DragBegin == DragEnd"), DragEndCount, DragBeginCount);

	return true;
}

// ------------------------------------------------------------------------------------------------
// [MAJ-25], [SUG-11], [MIN-25] 昼夜播放响应 PIE/Save/MapChange 自动停止 + Fmod 回绕 + 类型安全工作台 API
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_Workbench_PlaybackLifecycleAndModuleSafetyTest,
	"UDSController.Workbench.PlaybackLifecycleAndModuleSafety",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_Workbench_PlaybackLifecycleAndModuleSafetyTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TempWorld = UWorld::CreateWorld(
		EWorldType::Editor,
		/*bInformEngineOfWorld*/ false,
		FName(TEXT("UDSC_WorkbenchPlaybackTestWorld")),
		GetTransientPackage(),
		/*bAddToRoot*/ false);
	TestNotNull(TEXT("Created isolated temp world"), TempWorld);
	if (!TempWorld) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.ObjectFlags |= RF_Transient;
	AActor* SkyActor = TempWorld->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, SpawnParams);
	if (SkyActor)
	{
		USkyAtmosphereComponent* SkyAtmos = NewObject<USkyAtmosphereComponent>(SkyActor, TEXT("PlayTestAtmos"), RF_Transient);
		SkyActor->SetRootComponent(SkyAtmos);
		SkyAtmos->RegisterComponent();
		SkyActor->Tags.Add(FName(TEXT("Ultra_Dynamic_Sky")));
		SkyActor->Tags.Add(FName(TEXT("UDSC.Sky")));
	}

	TSharedRef<SUDSC_Workbench> Workbench = SNew(SUDSC_Workbench);
	ON_SCOPE_EXIT
	{
		Workbench->SetPlayingForTests(false);
		if (TSharedPtr<FUDSC_PreviewSession> Sess = Workbench->GetSessionForTests()) Sess->End();
		if (TempWorld)
		{
			TempWorld->DestroyWorld(/*bInformEngineOfWorld*/ false);
			TempWorld->MarkAsGarbage();
		}
	};

	TSharedPtr<FUDSC_PreviewSession> Session = Workbench->GetSessionForTests();
	TestTrue(TEXT("Workbench created preview session"), Session.IsValid());
	if (!Session.IsValid()) return false;

	Session->Begin(TempWorld);
	TestTrue(TEXT("Session active on TempWorld"), Session->IsActive());

	// 1. [SUG-11] 大步长 TickPlayback 通过 FMath::Fmod 正确回绕至 [0, 24)
	Workbench->SetPlayingForTests(true);
	TestTrue(TEXT("Playback started"), Workbench->IsPlayingForTests());
	TestTrue(TEXT("TickPlayback continues while active"), Workbench->TickPlaybackForTests(100.0f));
	TestTrue(TEXT("TimeHours stays within [0, 24) after huge hitch"), Session->GetTimeHours() >= 0.0f && Session->GetTimeHours() < 24.0f);

	// 2. [MAJ-25] PreBeginPIE 自动停止昼夜播放
	FEditorDelegates::PreBeginPIE.Broadcast(false);
	TestFalse(TEXT("Playback auto-stopped on PreBeginPIE"), Workbench->IsPlayingForTests());

	// 3. [MAJ-25] PreSaveExternalActors 自动停止昼夜播放
	Workbench->SetPlayingForTests(true);
	TestTrue(TEXT("Playback restarted"), Workbench->IsPlayingForTests());
	FEditorDelegates::PreSaveExternalActors.Broadcast(TempWorld);
	TestFalse(TEXT("Playback auto-stopped on PreSaveExternalActors"), Workbench->IsPlayingForTests());

	// 4. [MAJ-25] MapChange 结束会话并停止昼夜播放，之后 TickPlayback 立即返回 false
	Workbench->SetPlayingForTests(true);
	TestTrue(TEXT("Playback restarted before MapChange"), Workbench->IsPlayingForTests());
	FEditorDelegates::MapChange.Broadcast(0);
	TestFalse(TEXT("Playback auto-stopped on MapChange"), Workbench->IsPlayingForTests());
	TestFalse(TEXT("Session ended on MapChange"), Session->IsActive());
	TestFalse(TEXT("TickPlayback returns false when session inactive"), Workbench->TickPlaybackForTests(0.1f));

	// 5. [MIN-25] FUDSControllerEditorModule 类型安全检查：传入非工作台 Widget 安全忽略不崩溃
	FUDSControllerEditorModule::FocusWorkbenchAsset(SNullWidget::NullWidget, nullptr);
	FUDSControllerEditorModule::SelectWorkbenchPage(SNullWidget::NullWidget, 0);

	TSharedRef<SWidget> TrackedWidget = FUDSControllerEditorModule::CreateWorkbenchWidget();
	FUDSControllerEditorModule::SelectWorkbenchPage(TrackedWidget, 1);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
