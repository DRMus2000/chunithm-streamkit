# 流程停扫 / 插件假阴性修复（2026-12-21）

## 1. 结算后 `in_game` 残留，FlowWatcher 不再找新流程对象

- `src/flow.h`：暂停条件改为 `in_game && chart_active`；暂停态做成 15 秒租约，租约到期仍允许重扫。
- 扫描失败改为 500 ms 起步、指数退避、最长 30 秒；`SetPaused(false)` 与 `Invalidate()` 立即清退避并唤醒扫描线程。
- `Stop()` 会 join 线程；不再 detach。
- `tests/flow_test.cpp` 覆盖暂停条件、租约与退避策略。

## 2. 同一首歌的旧结算分 / 旧 `in_game` 误判

- 新增 `web/runtime_state.js` 作为游玩/结算态唯一判定：
  - `flow`（索引 11/12/13）仍是最高优先级。
  - 有 `chart_active` 的现代插件走布尔兜底；旧插件走判定数兜底。
  - 新局开始时封存旧成绩作为基线，旧分数不再直接算结算；比分变化、打满判定数或实时分等于结算分才锁存为结算。
- `web/index.html` 的流程角标、队列播放态、`in_game` 改用统一结果；兜底态标 `EST`，不混进 flow 计数。
- `tests/runtime_state_test.js` 覆盖新局/旧分残留/同分/重开/流程恢复。

## 3. 启动器把「插件没加载」显示成了空值

- `launcher/Server.cs`：`/api/status` 新增 `plugin_state`（`idle/starting/ready/not_loaded`）、`plugin_reason`、`plugin_message`、`plugin_grace_ms`、`plugin_elapsed_ms`。
- 游戏进程出现后重置 `/health` 探测缓存与失败退避；20 秒启动宽限内是 `starting`，之后仍无应答是 `not_loaded/no_response`；缺 ASI 或未检测到 loader 直接给出对应原因。
- `launcher/ui-shell/app.js` + `app.css`：游戏运行但插件未加载时，仪表盘标题下显示红色告警条与「打开插件设置」按钮；等待期显示黄色提示；首页保留卡片高度并可纵向滚动。

## 验证

- `cmd /c build_zig.cmd`：通过。
- `tests\run_tests.cmd`：`flow_test`、`runtime_state_test` 通过；唯一失败是既有的 `queue_test: random all does not force difficulty`（与本次改动无关）。
- `build-launcher.cmd`：发布通过。
- 已部署到本机启动器/游戏插件目录（备份在 `backups/issue-fix-2026-12-21`）。
- 实际启动更新后的启动器，用临时同名进程模拟游戏运行：2 秒时返回 `starting`，26 秒时返回 `not_loaded/no_response`；进程退出后回到 `idle`。截图确认红色告警可见。
- `launcher/check-launcher.py` 在本机受限环境下因 HttpListener 自检端口无法绑定未完整跑完；不是编译或接口断言失败。

## 发布

- 启动器 **2.0.5** · 插件 **0.4.11**，发布包 `ChunithmStreamkit-2.0.5.zip`。
- README 项目主页补充 QQ 反馈群：**1040890237**。
- 逻辑由离线单测与状态模拟覆盖；仍待真实整局游玩反馈确认。
