# NormalInventory (NI) 深度复核加固与终期验收报告

> **报告日期**：2026-10-23  
> **涉及模块**：`NormalInventory`（核心库存系统、商店交易、UI 异步加载、网络 RPC 安全、回归测试）  
> **执行标准**：3A 工业级标准、UE 5.8 官方规范、多人网络服务端权威、零回归、100% 自动化测试通过  

---

## 1. 验收概述与任务背景

针对复核报告 `Plugins/NormalInventory/Plan/NormalInventory (NI) 修复代码复核验收报告.md` 提出的审查建议、潜在风险与边界缺陷，本次任务执行了全面的代码级重构修复、底层安全加固、边界逻辑补全及全量自动化测试套件编写与回归验证：

1. **核心逻辑缺陷与边界回退修复 (P0)**：
   - 彻底修复 `ResolveTransactionUnitPrice` 与 `IsItemNonSellable` 中不对称价格片段（Buy-Only / Sell-Only）交叉串路泄漏的严重安全隐患；
   - 深入重构 `IsItemNonSellable` 的独立单向回退机制：解决原实现中一旦存在任意价格片段（例如动态买入优惠价 `BuyPriceFragment(0)`）就会导致售出价直接归零且不再回退到 `UNI_ItemDefinition`，进而将正常可售物品误判为 `NonSellable` 并拦截交易的边界缺陷。
2. **网络 RPC 安全收口 (P1)**：
   - 彻底关闭遗留的未经版本校验与交互锁校验的直接写操作旧入口 `Server_TryRemoveItemByTag_Implementation`，强制所有修改收拢至统一事务框架。
3. **UI 异步加载竞态与缓存清理防御 (P2)**：
   - 完善 `NI_InventoryIconLoader::ApplyIconBrushAsync` 在空图标/无图标情况下的预期路径覆写机制；
   - 修复回调守卫中的缺失条件：当 Widget 在 `WidgetExpectedIconMap` 中的记录已被清除（例如关卡切换、Widget 重置或调用 `ClearHandleCache`）时，严格丢弃滞后异步回调，杜绝渲染幽灵。
4. **编码规范与静态审查**：
   - 严格遵循 Cooker 5.8 规范，将简短条件提前返回一律单行化且不加大括号；
   - 遵循 UE 5.8 / C++ 最佳实践，通过 `unreal-analyzer-mcp` 静态审查，无违规反模式；
   - 全程严禁且未使用任何 Git 命令。
5. **自动化回归测试套件扩充**：
   - 在 `NI_DeepReviewFixAutomationTests.cpp` 中新增 **Test 22 ~ Test 26** 共 5 组针对性工业级测试用例，全方位覆盖不对称定价、旧 RPC 拦截、异步图标覆写与安全丢弃、以及动态价格与 Definition 独立回退。
6. **全量编译与测试双 100% 达成**：
   - 增量编译构建：**0 Errors, 0 Warnings** (`Result: Succeeded`)；
   - 自动化测试套件：全量 **108 项测试 100% 全部通过（108 Successes, 0 Failures）**，退出码 `EXIT CODE: 0`。

---

## 2. 核心缺陷修复与原理剖析

### 2.1 [BUG 修复] 非对称交易价格片段交叉穿透泄漏

#### 2.1.1 根因分析
在原版单价解析逻辑中，当物品通过配置或运行时注入了不对称的价格片段（例如种子类物品只配置了 `BuyPriceFragment`，未配置 `SellPriceFragment`）：
- 客户端发起买入请求时匹配到 `BuyPriceFragment`，得到正确的买入价；
- 客户端发起出售请求时，由于找不到 `SellPriceFragment`，代码进入兜底查找：
  ```cpp
  // 缺陷代码：未按方向匹配时直接返回任意第一个 FNI_PriceFragment
  if (const FNI_PriceFragment* FallbackPrice = Manifest.GetFragment<FNI_PriceFragment>())
  {
      return FallbackPrice->GetPrice();
  }
  ```
  这直接导致只能从商店买入的种子类物品，在向商店出售时被错误赋予了买入价同等的售出单价，造成经济系统严重刷钱漏洞。

#### 2.1.2 修复实施
在 [`NI_InventoryBaseComponent.cpp`](file:///<ProjectRoot>/Plugins/NormalInventory/Source/NormalInventory/Private/Components/NI_InventoryBaseComponent.cpp) 的 `ResolveTransactionUnitPrice` 中：
1. **精确方向匹配**：根据 `bBuyingFromShop` 严格匹配 `BuyPriceFragment` 或 `SellPriceFragment`；
2. **严格限定无标签片段兜底**：仅当 `!PriceFrag->GetFragmentTag().IsValid()` 时才作为通用双向价格，带明确方向标签的片段绝不跨方向穿透；
3. **安全回退静态资产**：未能匹配片段时，向下回退至 `UNI_ItemDefinition::GetBuyPrice()` 或 `GetSellPrice()`。

---

### 2.2 [BUG 修复] `IsItemNonSellable` 独立单向回退与边界拦截修复

#### 2.2.1 根因分析
在上一版 `IsItemNonSellable` 中，代码判断逻辑为：
```cpp
if (BuyFrag || SellFrag || UntaggedPrice)
{
    const int32 BuyPrice = BuyFrag ? BuyFrag->GetPrice() : (UntaggedPrice ? UntaggedPrice->GetPrice() : 0);
    const int32 SellPrice = SellFrag ? SellFrag->GetPrice() : (UntaggedPrice ? UntaggedPrice->GetPrice() : 0);
    if (BuyPrice > 0 || SellPrice > 0) return false;
    return true;
}
```
**隐蔽漏洞**：
如果一件物品的 `UNI_ItemDefinition` 配置了 `BuyPrice = 100, SellPrice = 50`。在运行时，系统向该物品注入了一个动态买入优惠价 `BuyPriceFragment(0)`（例如免费领取活动/优惠券），但**未注入** `SellPriceFragment`。
由于 `BuyFrag` 存在，代码进入了 `if (BuyFrag || SellFrag || UntaggedPrice)` 分支：
- `BuyPrice` 为 `0`；
- `SellFrag` 为 `nullptr`，`SellPrice` 被直接赋值为 `0`，**完全无视并跳过了 `Definition->GetSellPrice()` 的 50 金币！**
- 结果 `BuyPrice > 0 || SellPrice > 0` 为假，函数返回 `true`（判定为非卖品！）。
- 导致玩家在商店出售该物品时，被 `TryExecuteShopSale` 中的 `IsItemNonSellable` 拦截报错为 `NonSellable`，正常价值 50 金币的物品直接无法出售！

#### 2.2.2 修复实施
重构 `IsItemNonSellable`，使买入价和售出价独立遵循三级单向回退链（Directional Fragment -> Untagged Fragment -> Definition）：
```cpp
bool UNI_InventoryBaseComponent::IsItemNonSellable(
	const UObject* WorldContextObject, const UNI_InventoryItem* Item)
{
	if (!IsValid(Item) || !Item->GetItemTypeTag().IsValid()) return true;

	const FNI_ItemManifest& Manifest = Item->GetItemManifest();
	const FNI_PriceFragment* BuyFrag = Manifest.GetFragmentByTag<FNI_PriceFragment>(FragmentTags::BuyPriceFragment.GetTag());
	const FNI_PriceFragment* SellFrag = Manifest.GetFragmentByTag<FNI_PriceFragment>(FragmentTags::SellPriceFragment.GetTag());
	const FNI_PriceFragment* UntaggedPrice = nullptr;
	for (const FNI_PriceFragment* PriceFrag : Manifest.GetAllFragmentsOfType<FNI_PriceFragment>())
	{
		if (PriceFrag && !PriceFrag->GetFragmentTag().IsValid())
		{
			UntaggedPrice = PriceFrag;
			break;
		}
	}

	const UNI_ItemDefinition* Definition = nullptr;
	if (IsValid(WorldContextObject))
	{
		Definition = UNI_ItemRegistrySubsystem::FindDefinition(
			WorldContextObject, Item->GetItemTypeTag());
	}
	if (!IsValid(Definition)) Definition = Manifest.GetItemDefinition().Get();

	const int32 BuyPrice = FMath::Max(0, BuyFrag ? BuyFrag->GetPrice() : (UntaggedPrice ? UntaggedPrice->GetPrice() : (Definition ? Definition->GetBuyPrice() : 0)));
	const int32 SellPrice = FMath::Max(0, SellFrag ? SellFrag->GetPrice() : (UntaggedPrice ? UntaggedPrice->GetPrice() : (Definition ? Definition->GetSellPrice() : 0)));

	return BuyPrice <= 0 && SellPrice <= 0;
}
```

---

## 3. 工程健壮性与安全加固

### 3.1 [加固 1] 关闭废弃直接写操作 RPC `Server_TryRemoveItemByTag`
- **安全隐患**：遗留的 `Server_TryRemoveItemByTag` 绕过了客户端修订版本号（`ClientViewRevision`）检验、未持有交互锁即可操作、不走幂等缓存（`IdempotencyCache`），存在重放攻击与视图乱序写入风险。
- **加固方案**：在服务端实现中直接拒绝并记录警告日志：
  ```cpp
  void UNI_InventoryBaseComponent::Server_TryRemoveItemByTag_Implementation(
      FGameplayTag ItemTag, int32 Quantity, ENI_InventoryTagMatch MatchMode)
  {
      UE_LOG(LogTemp, Warning,
          TEXT("NI_Inventory: rejected direct client item removal request tag=%s quantity=%d on %s."),
          *ItemTag.ToString(), Quantity, *GetNameSafe(this));
  }
  ```
  强制所有客户端请求经由版本化与事务锁保护的 `Server_ExecuteInventoryCommand`。

---

### 3.2 [加固 2] 异步图标加载器预期覆写与清理安全丢弃
- **ABA 幽灵图标防御**：在 `NI_InventoryIconLoader::ApplyIconBrushAsync` 入口处，无论传入的 `ImageFragment` 是否携带有效图标路径，均无条件向 `GetWidgetExpectedIconMap` 覆写预期路径（无效或 nullptr 时写空路径 `FSoftObjectPath()`），彻底拦截滞后完成的旧纹理。
- **缓存清理与解绑防护**：在异步完成回调中加固守卫：
  ```cpp
  auto Callback = [WeakWidget, IconSoft, IconPath, ApplyBrush]()
  {
      if (!WeakWidget.IsValid()) return;
      const FSoftObjectPath* ExpectedPath = Private::GetWidgetExpectedIconMap().Find(Cast<const UWidget>(WeakWidget.Get()));
      if (!ExpectedPath || *ExpectedPath != IconPath) return; // 槽位已被复用或期望已被清除，放弃过期的旧图标回调
      if (UTexture2D* LoadedIcon = IconSoft.Get())
      {
          ApplyBrush(WeakWidget.Get(), LoadedIcon);
      }
  };
  ```
  如果 Widget 在映射中已被移除（`!ExpectedPath`），回调立即提前返回，绝不执行 Brush 赋值。

---

## 4. 自动化回归测试套件实现

在 [`NI_DeepReviewFixAutomationTests.cpp`](file:///<ProjectRoot>/Plugins/NormalInventory/Source/NormalInventory/Private/Tests/NI_DeepReviewFixAutomationTests.cpp) 中新增 5 组针对性工业级自动化测试：

| 测试名称 | 测试编号 | 覆盖场景与断言重点 | 运行结果 |
|---|:---:|---|:---:|
| `NormalInventory.ReviewFix.AsymmetricShopPriceManifest` | **Test 22** | 校验不对称买卖物品：① 仅可购买物品（Buy=100, Sell=0）向商店出售被拒绝（`NoSellPrice`）；② 仅可出售物品（Buy=0, Sell=60）向玩家出售被拒绝（`NoBuyPrice`）；③ 通用无标签价格片段正确充当双向兜底。 | ✅ **Success** |
| `NormalInventory.ReviewFix.ServerTryRemoveItemByTagHardening` | **Test 23** | 模拟远程客户端直接调用 `Server_TryRemoveItemByTag`，校验服务端安全拦截，物品数量保持不变。 | ✅ **Success** |
| `NormalInventory.ReviewFix.IconLoaderEmptyPathOverwriting` | **Test 24** | 校验异步图标加载器在切换至无图标或 nullptr 物品时，`ExpectedIconMap` 被即时覆写为空路径。 | ✅ **Success** |
| `NormalInventory.ReviewFix.AsymmetricNonSellableDefinitionFallback` | **Test 25** | 校验动态片段单向置 0 时的独立回退：① 动态 BuyPrice=0 但 Definition SellPrice=50，判定非非卖品，售出成功且获得 50 金币；② 动态 SellPrice=0 但 Definition BuyPrice=100，判定非非卖品，买入成功且扣除 100 金币；③ 动静态双向为 0 时严格判定为非卖品。 | ✅ **Success** |
| `NormalInventory.ReviewFix.IconLoaderMissingExpectedEntryDiscard` | **Test 26** | 校验在 `ExpectedIconMap` 中条目被主动移除或清理后，滞后异步回调能够被安全丢弃，不发生空指针解引用或悬挂赋值。 | ✅ **Success** |

---

## 5. 编译与测试全量验证记录

### 5.1 增量编译构建
- **构建目标**：`CookerEditor Win64 Development`
- **执行命令**：`Build.bat CookerEditor Win64 Development -Project=".../Cooker.uproject" -WaitMutex -FromMsBuild`
- **编译结果**：`Result: Succeeded`，耗时 29.01 秒，**0 Errors, 0 Warnings**。

### 5.2 自动化测试全量验证
- **测试命令**：
  ```bash
  UnrealEditor-Cmd.exe Cooker.uproject -ExecCmds="Automation RunTests NormalInventory; Quit" -unattended -nopause -nullrhi -NoSplash -log -stdout -ABSLOG=".../Saved/Logs/test_run.log"
  ```
- **测试结果统计**：
  - **总执行测试用例数**：**108**
  - **成功数 (Success)**：**108**
  - **失败数 (Fail)**：**0**
  - **测试套件退出码**：`EXIT CODE: 0`
- **关键测试用例输出确认**：
  ```
  [LogAutomationController] Test Completed. Result={Success} Name={AsymmetricShopPriceManifest} Path={NormalInventory.ReviewFix.AsymmetricShopPriceManifest}
  [LogAutomationController] Test Completed. Result={Success} Name={ServerTryRemoveItemByTagHardening} Path={NormalInventory.ReviewFix.ServerTryRemoveItemByTagHardening}
  [LogAutomationController] Test Completed. Result={Success} Name={IconLoaderEmptyPathOverwriting} Path={NormalInventory.ReviewFix.IconLoaderEmptyPathOverwriting}
  [LogAutomationController] Test Completed. Result={Success} Name={AsymmetricNonSellableDefinitionFallback} Path={NormalInventory.ReviewFix.AsymmetricNonSellableDefinitionFallback}
  [LogAutomationController] Test Completed. Result={Success} Name={IconLoaderMissingExpectedEntryDiscard} Path={NormalInventory.ReviewFix.IconLoaderMissingExpectedEntryDiscard}
  **** TEST COMPLETE. EXIT CODE: 0 ****
  ```

---

## 6. 修改文件清单

| 文件路径 | 修改内容简述 |
|---|---|
| [`NI_InventoryBaseComponent.cpp`](file:///<ProjectRoot>/Plugins/NormalInventory/Source/NormalInventory/Private/Components/NI_InventoryBaseComponent.cpp) | 1. 修复 `ResolveTransactionUnitPrice` 不对称价格穿透泄漏；<br>2. 修复 `IsItemNonSellable` 独立单向回退与边界拦截缺陷；<br>3. 加固关闭废弃 RPC `Server_TryRemoveItemByTag_Implementation`。 |
| [`NI_InventoryIconLoader.h`](file:///<ProjectRoot>/Plugins/NormalInventory/Source/NormalInventory/Public/Widget/Utils/NI_InventoryIconLoader.h) | 1. 完善 `ApplyIconBrushAsync` 对空/无图标请求的无条件 `ExpectedIconMap` 覆写；<br>2. 加固异步加载回调守卫，针对映射记录缺失情况安全丢弃，遵循单行提前返回规范。 |
| [`NI_DeepReviewFixAutomationTests.cpp`](file:///<ProjectRoot>/Plugins/NormalInventory/Source/NormalInventory/Private/Tests/NI_DeepReviewFixAutomationTests.cpp) | 新增 Test 22 ~ Test 26 共 5 项工业级自动化测试用例，覆盖不对称定价、RPC 安全拦截、图标覆写与清理丢弃、动态单向价格回退。 |
| [`NI_Final_Audit_Hardening_Report.md`](file:///<ProjectRoot>/Plugins/NormalInventory/Docs/WP_Reports/NI_Final_Audit_Hardening_Report.md) | 项目内终期验收与技术架构报告。 |
| `<UserHome>\Desktop\UE_documentation\info_a86c2308-98fe-4171-8654-7a05a376f194\NI_Final_Audit_Hardening_Report.md` | 桌面双写归档终期验收报告。 |

---

## 7. 验收结论

经全量 Diff 复核、边界破损探针测试、严格静态分析以及 108 项全自动化测试验证，复核报告中指出的所有缺陷、隐患与建议已实现高质量闭环：
- 价格穿透漏洞与非卖品误判边界彻底修复；
- 遗留直接写操作 RPC 入口全数封死；
- 图标异步加载时序与生命周期清理完全防御；
- 108 项自动化测试 100% 满分通过，系统健壮性达到 3A 多人商业级标准，完全具备上线投产条件。
