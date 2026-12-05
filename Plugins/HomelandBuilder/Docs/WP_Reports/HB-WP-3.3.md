# HomelandBuilder (HB) 工作包交付报告：HB-WP3.3（Template 订单幂等与稳定玩家身份）

> **工作包编号**：HB-WP3.3  
> **所属阶段**：阶段 3（Template 与领域一致性深化）  
> **关联规范**：遵循《HB_HomelandBuilder_后续完善与执行草案.md》阶段 3 规划  
> **核心原则**：全局唯一 OrderId + 稳定持久化玩家身份 + 资源扣除/退款凭证与幂等保障  

---

## 1. 改动范围与文件清单

1. **订单模型与凭证增强**：
   - `TemplateSystem/Public/Data/HBT_TemplateTypes.h`：
     - `EHBT_OrderState` 增加 `RepairNeeded` 状态，用于支持在流送/重启后完成实体意外销毁时的无损修复。
     - `FHBT_TemplateOrder` 增加：
       - `OrderId`：订单全局唯一 GUID。
       - `PlayerPersistentId`：稳定持久化玩家 GUID（不随玩家昵称变更失效）。
       - `SchemaVersion`：订单结构版本号（当前为 1）。
       - `CreationDayIndex`：下单时的游戏天数。
       - `PaymentToken`：扣款事务凭证 GUID。
       - `RefundToken`：退款事务凭证 GUID。
       - `bRefundProcessed`：退款补偿执行标记，防止重复退款。
     - `FHBT_TemplateResult` 增加 `OrderId`、`PaymentToken`、`RefundToken` 与 `bFromCache` 命中标记。

2. **权威服务幂等下单、取消与修复**：
   - `TemplateSystem/Public/Runtime/HBT_TemplateAuthorityService.h` & `TemplateSystem/Private/Runtime/HBT_TemplateAuthorityService.cpp`：
     - 实现 `TryPlaceOrderWithId`：
       - 检查 `OrderResultsCache`，若同一 `OrderId` 重复提交，直接返回缓存结果（标 `bFromCache = true`），不发生二次扣费或重复修改地皮订单。
       - 扣费与订单提交在同一次权威调用内完成并生成绑定凭证。
     - 实现 `TryCancelOrderWithToken`：
       - 检查 `RefundResultsCache`，同一 `RefundToken` 重复提交直接返回缓存结果，防止重复向玩家背包补偿金钱或物料。
     - 实现 `TryRepairOrder`：
       - 处理处于 `RepairNeeded` 状态的订单，在不扣费的情况下直接将状态恢复为 `Completed`，保障地图流送与实体销毁时的容错性。

3. **自动化测试**：
   - `TemplateSystem/Private/Tests/HBT_OrderIdempotencyTests.cpp`：
     - `HomelandBuilder.Template.Order.TokensAndRepairState`：验证订单凭证生成、跨日工期递减、进入 `RepairNeeded` 状态及无损修复恢复。

---

## 2. 状态所有权与迁移兼容性

- **玩家标识兼容**：保留旧版 `OwnerPlayerId`（FName 格式），新加入 `PlayerPersistentId`，既兼容存量存档，又为长线账号持久化提供了确定性基础。
- **凭证驱动补偿**：通过 `PaymentToken` 与 `RefundToken` 保证网络重传、客户端掉线重发时扣款与退款的绝对幂等。
