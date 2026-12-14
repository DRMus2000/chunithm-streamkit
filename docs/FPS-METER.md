# 帧率指示器（CSK-FpsMeter）

> 用来定位「打歌时偶尔卡顿」是谁的锅。

## 怎么用

1. 双击 `<安装目录>\fpsmeter\CSK-FpsMeter.exe`（会弹 UAC，需要管理员：ETW 会话必须提权）。
2. 屏幕右上角出现小浮窗：**等待 chusanApp.exe …**
3. 正常从 start.bat 启动游戏。检测到 chusanApp.exe 进程后自动开始统计；游戏退出后自动停止，下次启动自动重新开始。
4. 浮窗可左键拖动，右键菜单：重置位置 / 打开日志目录 / 退出。

## 显示什么

- **FPS**：最近 1 秒显示的帧数（≥100 白 / 50–99 黄 / <50 红）。
- **1% 低帧**：最近 5 秒里最慢的 1% 帧的平均帧率（帧时间换算）——衡量「最卡的时候有多卡」。
- **最差帧**：最近 5 秒最慢一帧的耗时（ms），>20ms 标红。
- **帧时间条**：最近 150 帧，每根柱 = 一帧的耗时；绿 = 正常，黄 = 偏慢（>1.35×中位数），红 = 卡顿（>2.2×）。细横线是基准（中位数）。

## 日志（留着事后分析）

每次游戏启动在 `<安装目录>\data\logs\` 生成两份：

- `fps-YYYYMMDD-HHMMSS.csv`：PresentMon 原始逐帧数据（TimeInSeconds / msBetweenPresents / msBetweenDisplayChange / …）
- `fps-summary-YYYYMMDD-HHMMSS.csv`：每秒一行 `time_seconds,fps,low1_fps,worst_ms,frames_in_5s`

## 怎么读

| 看到的现象 | 指向 |
|---|---|
| FPS 稳定 118–120，但偶尔一两根红柱 → `worst_ms` 20–50ms | 系统层偶发卡顿（DPC、后台进程、调度、驱动）——配合 LatencyMon |
| FPS 长期在 90–110 起伏，红柱密集 | GPU/渲染余量不足或帧节奏问题（窗口化合成、垂直同步、显存带宽） |
| 只在切歌/加载后头 1–2 秒卡 | 加载阶段正常现象 |
| 关掉计分板/插件后曲线无变化 | 与插件无关 |

## 技术说明

- 数据源：Intel **PresentMon 2.6.1**（MIT）。本程序作为它的前端：拉起 `--process_name chusanApp.exe --output_stdout`，解析 stdout CSV。
- 需要的权限：管理员（ETW）。manifest 里已声明 `requireAdministrator`。
- `--demo` 参数：不采集真实数据，模拟 120Hz + 偶发尖峰，用于验证界面/统计。
- 源码在仓库 `fpsmeter/`，`dotnet publish fpsmeter/FpsMeter.csproj -c Release -r win-x64 --self-contained false -o <目标>` 即可重编。

## 说明

- 只统计 `chusanApp.exe` 的帧；amdaemon / OBS 等不影响显示。
- 浮窗置顶显示，录制时如果 OBS 的「显示捕获」把它录进去，可以先关掉指示器再录；或用窗口捕获只捕游戏。