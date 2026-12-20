# 原生小人 / 企鹅替换 交接（2026-12-17）

> 工作树：`X:\AI\DSH\chunithm tools\streamkit-native`，分支 `feature/native-mascot`。
> 相关旧交接：`chunithm-streamkit\docs\HANDOFF-avatar-hide-2026-12-15.md`（DSH 的 CommonAvatarObject 调研，不要覆盖）。
> 当前结论：**已回退到“原版企鹅隐藏、自定义小人暂不绘制”的稳定状态**。自定义小人的渲染方案需要重做，不能继续在当前 SetTexture 整张纹理上传方案上小修小补。

## 1. 当前游戏实际状态（重要）

| 项目 | 当前值 |
|---|---|
| 打歌 SRD | `319CA95A1E70352AD7A67D9E67E2D4D83EAC3AD361A1DCFB09AC4A5D84A9AF8E`（隐藏版） |
| 公共 SRD | `4E5983A3F1DBAA48CF3F53A88FCD6F6D74C1349AC22596DEE44989934E78942B`（隐藏版） |
| 自定义 DDS | 已从游戏 `data\surfboard\texture` 删除 |
| 游戏目录 ASI | `EBD7E5D4A868AF19...`（0.4.3，`mascot_live.h` 中 `if(true)return` 已禁用自定义绘制） |
| 启动器 | 2.0.4 |
| 发布包插件 | 0.4.3，同 ASI 哈希 `EBD7E5D4A868AF19...` |
| 启动器清单 | 已重新生成，与上述一致 |

稳定状态对应：

- 双击 `start.bat` 或通过 `ChunithmStreamkit\ChunithmStreamkit.Launcher.exe` 启动，游戏正常。
- 原版企鹅在打歌和公共界面都不可见。
- 不绘制自定义小人，不进行纹理上传/时钟计算，不再有之前的卡顿路径。
- `ChunithmStreamkit\native-mascot` 仍在启动器目录中，`NativePatchStatus()` 会显示未启用；**不要点「原生小人补丁 → 启用」**，否则会重新复制实验 SRD/DDS 并启用旧渲染路径。

## 2. 已确认可用部分

### 2.1 隐藏原版企鹅

- 打歌：`SDHD - MATE\data\surfboard\play\musicInfoChara\CHU_UI_Playing_01_v10.srd`，偏移 `0x25A`（`01 → 00`）。
- 公共：`data\surfboard\common\commonAvatar\CHU_UI_Common_Avatar_Position_00.srd`，偏移 `0x408`（`01 → 00`）。
- 原始可见版备份在 `AvatarBackup\Native-Mascot\*.srd.original`、`AvatarBackup\CHU_UI_*.srd.original`（哈希 `3424BB...` / `05B317...`）。
- 要恢复“无企鹅”稳定态：保留原版 SRD 后再把 `0x25A`、`0x408` 设为 `00`。不要只从原始备份复制后忘记这两字节，否则企鹅会重新可见。

### 2.2 启动器能力

- `ChunithmStreamkit\` 下已有 `native-mascot\`：
  - `CHU_UI_Playing_01_v10.srd`
  - `CHU_UI_Common_Avatar_Position_00.srd`
  - `texture\CHU_UI_CSK_Live_act05.dds`
  - `texture\CHU_UI_CSK_5bc8dddd5190.dds`
  - `charts.bin`（8,416 份 C2S 时间表）
  - `live.ini`
  - `skins\*.csk`（9 套皮肤、94 帧）
- 插件已改为优先读取 `ChunithmStreamkit\native-mascot`，不再依赖 `AvatarBackup\Native-act05-v4`。
- 启动器「小人」页已有：
  - 「原生小人补丁　状态　[启用/关闭]」
  - 皮肤选择 + 「应用到游戏」
  - 启用时自动备份原版 SRD，关闭时恢复原版 SRD 并删除自定义 DDS。
- 原版企鹅两个按钮在自定义补丁启用时故意显示「自定义」且禁用，避免和补丁资源冲突；这是设计行为。

### 2.3 皮肤与素材

- 9 套皮肤：`act01`~`act06`（8 帧/2 拍）、`alice`（4 帧/1 拍，自带不透明背景）、`amiya`（27 帧/6 拍）、`kirby`（15 帧/1 拍）。
- 每帧 512×512，D3D 用的是 `512×4096`（8 行）竖排图集；皮肤包是 `.csk`（8 字节头 + 时长 + BGRA 帧）。
- 原始 WebP/JSON 位于 `ChunithmStreamkit\data\web\mascot_*.webp/json`。
- 生成工具：`tools/native_skins.py`（生成 `build_zig\skins-v5\*.csk`），`tools/mascot_hd.py` / `tools/hd_rhythm.py`（旧 DDS/SRD 实验工具，仅参考）。

### 2.4 音乐时钟调研

- 游戏用 CRI Atom/ADX2，C2S 可解析 BPM 分段、首尾时间。
- 47 号音频播放计数能工作：从歌曲开始（前奏/无判定也可）、每首歌重置、变速曲可跟随。
  - ADX2 manager `base+0x18B7378` → driver → `+0x1E4` → 槽位 47/48；槽位节点 `+0x10` 为 id，`+0x24` 为 player，`+0xA6==1`，`+0xB8` 为 elapsed(ms)，`+0xBC` 为 voice serial。
  - 47 有效，48 实测未使用；仍在实验代码 `src/mascot_audio_probe.h`。
  - 已实现跨 voice/epoch 连续化、卡住时用估算桥接，避免回零重新起拍。
- 之前 Yume 的日志仅作为参考；Streamkit 不依赖 Yume。
- BPM 调试条的每秒变化只是测试用，正式版应隐藏或降频；不要把它当正式 UI 问题。

## 3. 当前失败点 / 尚未解决

### 3.1 现象

0.4.3 仍偶发卡顿，日志 `mascot: song=... errors=...` 的 `errors` 继续增长（例如 21896 → 40943）。用户反馈一局中偶发“小人卡一下/动作不连续”。

### 3.2 已做但无效的修改

- 0.4.1/0.4.2：处理音频计数 voice 换代、同实例归零、暂停等，避免回退 act05。
- 0.4.3：把 D3D9 纹理从 `D3DUSAGE_DYNAMIC + D3DPOOL_DEFAULT` 改为 `D3DPOOL_MANAGED`，仍无效。
- 因此不能宣称这是 `D3DPOOL` 问题，也不能再基于错误判断继续修。

### 3.3 需先纠正的测量问题

`src/mascot_render.h` 中 `failures` 计数不只表示纹理上传失败：

```cpp
if (LONG(validUntil.load() - GetTickCount()) < 0) ++failures;
...
else if (live && device.upload(...)) ...
else if (!device.retry || ...) { ++failures; ... }
```

`validUntil` 每 350ms 过期，`SetTexture` 高频调用会大量触发第一处 `++failures`，所以日志中的 `errors` 不能直接等同于 `LockRect`/上传失败。下一版必须先拆分计数器：

- create texture 失败
- lock 失败
- unlock 失败
- 非目标纹理/尺寸不匹配
- `validUntil` 过期（仅诊断）
- 掉帧/上传耗时 P95

### 3.4 当前方案的真实瓶颈

当前每次换帧都会：

1. `LockRect` 整张 512×4096 纹理（约 8 MB）。
2. 在游戏渲染线程里写 8 份相同 512×512 帧（因为 SRD 里 8 行都可能被游戏自己的动画采样）。
3. `UnlockRect`，然后继续绘制。

即使上传成功，这个 8 MB/帧的渲染线程内存写入也足以让 120Hz 游戏出现抖动；再加上 `SetTexture` 在游戏每帧多次绑定，开销被放大。它不是一个可以长期保留的注入方案。

## 4. 推荐的重做方向（未实现，交接给下一轮）

### 4.1 不要静态修改 `chusanApp.exe`

- 无源码/PDB/符号，静态改 EXE 不可维护，游戏更新就失效，分发风险高。
- 继续使用 ASI 运行时 Hook，便于卸载/回退。

### 4.2 首选：Hook 游戏原生的 UI 精灵绘制层

目标不是 Hook `IDirect3DDevice9::SetTexture` 每次换贴图，而是找到游戏绘制 `L_Playing_Avatar` / UI 精灵（Cg/projView）时选择图集帧/纹理坐标的高层函数：

- 读到本次绘制的贴图 ID 或精灵节点；
- 只对自定义人物节点替换为“帧索引 / UV 偏移”；
- 图集在加载时一次性上传为静态纹理（如 2048×1024 或按 `512×4096` 预生成，静态不锁定）；
- 运行时每帧只做一次帧号计算，不改纹理内容。

这样既保留游戏原生位置、缩放、裁切、层级，也把渲染线程开销降到最低。

### 4.3 备选（优先级较低）

- 自己 Hook `Present`/`EndScene` 后在正确 UI 层绘制精灵：全屏 Hook 侵入大，且容易盖住 HUD/音符，不作为首选。
- 利用 SRD 自带动画轨道：只能播放固定节奏，无法按歌曲 BPM 变速，不满足需求。
- 继续 Hook `SetTexture` 但改为 512×512 单纹理/子区域更新：可作为临时降级方案，仍是在渲染线程写 1MB/帧，不解决“在游戏线程里做大纹理写入”的结构性问题，优先级低于 4.2。

## 5. 离线验证要求（必须）

在接回游戏之前：

1. 用独立小 D3D9 测试程序模拟多帧、多皮肤（8/15/27 帧）、120Hz 运行 3 分钟以上。
2. 测量每帧 CPU 时间、`LockRect`/Unlock 耗时、上传字节数；目标：正常游玩无可感知帧时间尖峰，不出现任何 texture lock 失败。
3. 新增分项错误计数器，分开统计“过期”和真正失败。
4. 测试切歌、暂停、续关、结算、游戏切换分辨率/设备重置、LostDevice。
5. 用模拟游戏时序验证不抢占主线程、不阻塞渲染；必要时把帧选择做成无锁原子读取。
6. 通过后再通过启动器「原生小人补丁」开关安装，且保持关一次可恢复原版。

## 6. 关键文件

```
src/main.cpp                    ASI 入口，0.4.3，调用 liveMascot.open/update
src/mascot_live.h               当前含 if(true)return 临时禁用绘制（约第 52 行）
src/mascot_render.h             旧 D3D9 纹理上传/Hook（问题集中处）
src/mascot_audio_probe.h        47 号音频计数读取/连续化
src/mascot_clock.h              C2S 时间表、相位计算、时钟
launcher/FxTrim.cs              NativePatch/NativeSkin/资源状态
launcher/Server.cs              /api/fx、/api/mascot/skin、/api/mascot/patch
launcher/ui-shell/app.js        小人页：原生小人补丁开关、皮肤应用
tools/live_package.py           旧打包脚本（读 AvatarBackup，仅参考）
tools/native_skins.py           WebP → .csk（无损 512×512 帧）
tools/clock_replay.py           Yume 历史日志离线分析
tools/analyze_live_clock.py     0.3.6 实时 clock-probe 分析
tests/mascot_device.cpp         离线时钟/音频/皮肤/D3D9 测试
tests/check_mascot.py           构建并运行上述测试
docs/native-mascot-v4.md        上一阶段说明
```

## 7. 回退 / 恢复命令要点

- 恢复到“原版企鹅隐藏、自定义关闭”：
  - 两个 SRD 使用可见原版备份再设 `0x25A`/`0x408 = 0`（或直接从当前稳定态复制）；
  - 删除 `data\surfboard\texture\CHU_UI_CSK_*.dds`；
  - 安装禁用绘制 ASI（哈希前缀 `EBD7E5D4A868AF19`）；
  - 不要点启动器「原生小人补丁 → 启用」。
- 实验备份目录：`AvatarBackup\Native-Mascot`、`AvatarBackup\stable-no-penguin`（旧自定义 SRD 暂存）、`ChunithmStreamkit\native-mascot`（启动器资源包）。
- 启动器内若提示插件与发布包不一致，优先打开 `ChunithmStreamkit\` 自用启动器，不要点旧 `start.bat` 直接跑的旧插件。

## 8. 给下一位接手者的一句话

**保留“SRD 隐藏企鹅”这个已验证的成功点；放弃当前“每帧整张 512×4096 纹理上传”的渲染实现；先在离线 D3D9 环境写分项探针找出真实卡顿来源，再研究游戏原生 UI 精灵绘制层 Hook（静态图集 + 帧索引/UV），不要在没有独立验证前再往用户游戏目录装实验版本。**

## 9. 接手进展（0.4.4，2026-12-17 凌晨）

详细数据与复现命令见 `docs/NATIVE-MASCOT-BENCH-2026-12-17.md`。

- 已完成 §5 的第 1、3 条（离线部分）：`src/mascot_render.h` 拆分计数，`failures` 只含 create/lock/unlock 真失败，过期绑定→`staleBinds`，非目标纹理→`descMismatch`；新增 Lock/拷贝/Unlock/整次上传直方图，`mascot_live.h` 的 2 秒日志直接输出全部分项与 P95/Max。
- D3D9Ex 兼容恢复：0.4.3 的 `D3DPOOL_MANAGED` 在 Ex 下建纹理失败；改回 `D3DUSAGE_DYNAMIC + D3DPOOL_DEFAULT + D3DLOCK_DISCARD` 后 `tests/check_mascot.py` 普通/Ex 两轮都过。`changes` 现在只数内容换帧。版本 0.4.4，`run_tests.cmd` 全过。
- 新增 `tests/mascot_bench.cpp`：隐藏窗口 120 Hz 渲染、30 Hz 发布、9 皮肤循环切歌（含 200↔205 BPM 变速曲）、干扰纹理绑定、可定时 ResetEx/Reset。180 s 结果：D3D9 21598 帧 / D3D9Ex 21599 帧，**errors=0（create/lock/unlock 全 0）**，上传 2398 / 2382 次共约 20 GB；帧工作 p95 3.12 / 3.04 ms，max 22.05 / 11.17 ms，超过 8.33 ms 的帧 4 / 7 次。
- 卡顿定位：Hook 绑定本身仅 ≈7 µs；整次上传 mean ≈2.9 ms、p95 ≈4.2 ms、max 9.6–10.8 ms，其中 Lock≈31 µs、Unlock≈30 µs，**几乎全部耗在向 DISCARD 锁出的内存写 8 MB 像素的拷贝上**。无上传的静态对照帧工作 p95 仅 0.6 ms、0 超时帧。
- 新增 `tests/mascot_upload_probe.cpp`：DISCARD 1.56 ms、普通 Lock 3.5–4.4 ms、SYSTEMMEM→UpdateTexture 1.67–1.76 ms、MANAGED 1.85 ms（均值），**换上传通路无济于事**；每帧 8 MB 的写入成本是硬代价。
- 尚未做：§4.2 游戏原生 UI 精灵绘制层 Hook 的逆向（游戏内零改动、零新运行数据）；§5 其余项（暂停/续关/结算的真实游戏验证）。`src/mascot_live.h` 的 `if(true)return;` 保持禁用；未向用户游戏目录安装任何东西。
- 回归线：以后任何方案用同样参数跑 `mascot_bench`，要求 errors=0、overruns≈0、帧工作 p95 < 1 ms、每帧上传字节≈0。

## 10. 接手进展（0.4.5，2026-12-17 晚）：按帧静态纹理缓存

详细数据、复现命令和风险见 `docs/NATIVE-MASCOT-BENCH-2026-12-17.md` §6。

- **做法**：不改 `SetTexture` Hook 入口、不逆向游戏二进制，只把 `src/mascot_render.h` 的 `Device` 从「每次换帧重写一张 512×4096 动态纹理」改成「每动画帧一张只写一次的纹理，之后仅绑定指针」。纹理按皮肤缓存（`CacheEntry` 持有 `shared_ptr<Skin>`），池上限 `MaxCacheBytes = 48 帧 = 384 MiB`，满了按 LRU 淘汰其它皮肤；调试字条（`value>>9`）仍走旧上传路径，建帧失败也回退旧路径。Reset/clear 释放全部缓存。
- **实测（180 s，120 Hz，30 Hz 发布，每 2 s 换皮肤）**：
  - D3D9：帧 21600 / 120.0 Hz，overruns=2，帧工作 p50/p95/p99/max = 0.112/0.662/1.329/7.424 ms；errors=0；uploads=48（共 384 MiB，全部在预热期），hits=82192、misses=48；上传拷贝 mean 552 µs / p95 2097 µs。
  - D3D9Ex：帧 21597 / 120.0 Hz，overruns=3，帧工作 p50/p95/p99/max = 0.116/0.753/1.950/17.193 ms；errors=0；uploads=48（384 MiB），hits=82208、misses=48。
  - 对照 0.4.4：uploads≈2400 次 / ≈20 GB，帧工作 p95 ≈3.0–3.1 ms、max 11–22 ms、overruns 4–7。**上传字节降到约 1/50，稳态（第二首歌起）上传为 0；p95 已进 1 ms 线内。** D3D9Ex 的 max 17.2 ms 是一次系统调度抖动，第一次 Ex 测试受桌面负载干扰更重（p95 1.09 ms），以复测为准。
  - 固定皮肤 12–16 s：act05 只上传 8 次、alice 4 次，之后全命中；amiya 27 帧皮肤 16 s 内建了 26 帧（208 MiB），errors=0。`--reset-every=4` 12 s：resets=2、errors=0，Reset 后重建期间 p95≈1.74 ms。
- **机器检查**：`tests\check_mascot.py launcher\dist\native-mascot` 普通/Ex 全过（含新增的跨皮肤回头命中零上传用例、池上限与 Reset 释放用例）；`build_zig.cmd` 通过，`build_zig\chunithm_streamkit.asi` 已同步到 `launcher\dist\plugin`（同哈希，前缀 `4D6F77B64D068662`，版本 0.4.5）。`tests\run_tests.cmd` 仍在 `queue_test` 的 `FAIL random all does not force difficulty` 处失败，本轮改动前已复现，与 mascot 无关。
- **仍未做**：`src/mascot_live.h` 的 `if(true)return;` 保持禁用；未安装到真实游戏目录，未做游戏内实测。显存代价：单皮肤 32–216 MiB 不等，多皮肤切换会到 384 MiB 上限；低显存/32 位进程需评估下调 `MaxCacheBytes`。调试读数开启时仍是旧上传路径。下一步经启动器启用 0.4.5 后在真实对局看日志 `mascot:` 行：稳态 `uploads` 不增长、`hits` 持续增长、`errors=0`。

## 11. 接手进展（2026-12-17 深夜）：§4.2 只读逆向第一落点

完整地址、对象布局、控制流和复现要点见 **`docs/NATIVE-SPRITE-REVERSE-2026-12-17.md`**。本轮只读反汇编，没有源码改动、没有新 ASI、没有安装；§4.2 仍未实现，但不能把它和已完成的插件内缓存混为一谈。

- **已定位原生绘制入口**：`air::Sprite::Render(void* ctx)` 在 VA `0x1060380`（RVA `0xC60380`，跳板 `0x467A7B`）。构造函数在 `0x1060120`，栈对象大小 `0x1B8`；RTTI 确认 `.?AVSprite@air@@`。
- **它确实走游戏自己的提交层**：`Render` 把纹理包装指针 `[this+0x174]` 存到内嵌辅助对象（`this+8`，RTTI 名 `sea::DynamicPrimitiveEntryHelper`，vtable `0x18A83F0`），依次调用 helper 的 `vtable+8`（`0x6DE970`，配置/锁顶点缓冲，实参 `4,3,6,1`）、`vtable+4`（`0x6C9CD0`，取 `helper+0x150` 的写指针槽）和 `vtable+0x10`（`0x6DF020`，提交/结束本次图元）。helper 内部通过全局 `[0x1CAE9BC]` 渲染管理器调 `0x670360` / `0x670BD0` 等。
- **每帧提交 6 个顶点**：每个 24 字节（`x,y,z,color,u,v`），由 `Render` 按宽高 `[+0x180]/[+0x184]`、原点 `[+0x178]/[+0x17C]`、UV 缩放 `[+0x188]/[+0x18C]`、四个 UV 基准点 `[+0x190..+0x19F]`、可选 4×4 矩阵 `[+0x1A0]`、模式 `[+0x1AC]`（0..5）生成；这是天然的“静态图集 + 帧 UV”落点。纹理包装对象的引用计数/宽高读取已识别（`0xE7DF40` / `0xE7E0D0` / `0xE7E700` / `0xE7E6B0`），底层对象构造仍未逆向。
- **调用者共 4 处**（均经跳板 `0x467A7B`）：`0xAE5748`（`projView::System` 一带转发方法；System 构造 `0xAE4660` 在 `this+0x70` 内嵌 Sprite）、`0xC5F8FE`（`0xC5F820` 在栈上构造临时 Sprite，设纹理指针+矩形后直接 Render，再析构，像一个现成的“指定纹理画矩形”包装）、`0x10611E8`、`0x108707E`。尚未把其中某个实例直接对应到 `L_Playing_Avatar` / `Cg`。
- **下一步**：先逆向纹理包装对象能否由插件构造（或让游戏资源管理器加载我们的图集），再确定 4 个 caller 中哪个是稳定、可安全注入的宿主；确认线程/设备/Reset 和引用生命周期后，才写离线探针验证 6 顶点命中。在这之前不向游戏目录装实验 ASI，0.4.5 是保底。

## 12. 接手进展（2026-12-17 更晚）：原生精灵顶点 Hook 实验原型（仅离线）

本轮在上一节只读定位的基础上写了一个**实验原型**，把“改帧号/UV、不再重写整张纹理”落到了 `air::Sprite::Render` 内部。它仍未经真实游戏验证，也没有安装到用户游戏目录或发布目录；`launcher\dist\plugin\chunithm_streamkit.asi` 已恢复为已验证的 0.4.5（SHA256 前缀 `4D6F77B64D068662`）。实验 ASI 只在 `build_zig\chunithm_streamkit_native_experiment.asi`（SHA256 前缀 `7AB1701F4DBC9CF0`）。

- **新增 `src/mascot_native.h`**：`install()` 只对当前进程 `chusanApp.exe` 映像做内存补丁，校验并替换 RVA `0xC609F7` 处 5 字节 `8D 4F 08 8B 01`（`lea ecx,[edi+8]; mov eax,[ecx]`）为 `E9 rel32`；naked stub 用 `pushal/pushfl` 保存现场，调用 `csk_native_sprite_uv_c`，恢复后重放原 5 字节并跳回 `+5`。该点是 `air::Sprite::Render` 刚生成 6 个顶点之后、调用 helper 提交之前；`EDI` 是 Sprite，`ESI` 指向存顶点缓冲指针的槽。
- **每帧只改 6 对 UV**：`writeUVs()` 按 6 顶点×24 字节布局，仅写 `+16/+20` 的 `u/v`；帧 `f` 在静态图集中的列 `f/8`、行 `f%8`；每格 512×512，图集宽 `512*ceil(count/8)`、高 4096，UV 取半像素内缩。`onSprite()` 只在 `native_sprite` 开启、当前游戏 Sprite 的纹理包装尺寸确为 512×4096、共享皮肤当前帧合法且对应图集 generation 已上传时改写；否则保留原生 UV（`notReady/otherSprites/badFrame` 计数）。
- **插件侧配合**：`src/mascot_render.h` 的 `Device` 增加 `atlasMode` 与每皮肤一张 `atlasTex`；`presentAtlas()` 通过 `LockRect(DISCARD)` 把该皮肤所有帧一次性写进静态图集，发布 `atlasVersion/Count/Cols/Width/Height`，之后同 generation 命中只返回指针；切换皮肤、clear/Reset 时释放旧图集。`setTexture` 在 `atlasMode` 下改走 `presentAtlas`，仍然由现有 Cg 设备 vtable Hook 把我们的静态图集替换给游戏绑定。**所以这是混合原型**：UV/顶点提交走游戏原生 `air::Sprite::Render` 与 helper，图集资源本身仍由插件 D3D9 纹理在绑定时注入，还没有让游戏资源管理器加载图集。
- **接线与开关**：`src/mascot_live.h` 读 ini `[mascot] native_sprite=1`（默认 0）；仅当 `mascot` ready 且开关开启时尝试 `native::install()`，成功才启用 `atlasMode`。普通 ini 没有该键，行为保持 0.4.5。`build_zig.cmd` 的 CFLAGS 追加 `-DCSK_NATIVE_SPRITE_HOOK`，仅 ASI 构建编入 naked stub 符号；`mascot_native.h` 在该宏未定义时 `install()` 直接返回 false，避免普通测试可执行文件链接时因内联汇编符号被 LTO 消去而失败。
- **离线验证（不涉及游戏进程/游戏目录）**：
  - 纯 UV 数学测试（临时 harness 编译执行）：覆盖 8/15/27/64 帧数及非 UV 顶点字节不变，输出 `native atlas UV math: 54 vertex UV pairs OK`。
  - 隐藏窗口真实 D3D9 HAL 集成测试（临时 harness，直接调用 `connectDevice` 与 `onSprite`）：9 个皮肤包（含 27 帧 `amiya`）全部帧绑定、图集尺寸/版本/计数、同皮肤复用、真实纹理 `LockRect` 抽查每帧首尾像素一致、只改 UV 不改其它顶点字节均通过；最终输出 `atlas device OK: skins=9 vertexRewrites=188 tilesPixelChecked=36 builds=9 uploads=9 bytes=109051904 callbacks=188 rewrites=188 otherSprites=0`、`ALL OK`；随后 `Reset` 成功并确认图集/版本已清空。早先一次 `Reset` 失败经查是测试 harness 的 `GetTexture` 引用未 Release 导致图集引用计数上涨，并非渲染器代码问题；修正 harness 后通过（`mascot_render.h` 无相关残留改动）。
  - 构建 `cmd /c build_zig.cmd` 成功，ASI 内可见 `csk_native_sprite_back` / `csk_native_sprite_uv_c` 链接告警解析；单独无宏编译 `tests\mascot_device.cpp` 成功；`python tests\check_mascot.py launcher\dist\native-mascot` 回归通过（`9 skins, 94 frames OK`、`D3D9 swap, fallback, reset OK` 等）。
- **风险/未完成**：未在真实 `chusanApp.exe` 加载实验 ASI，未验证 RVA `0xC609F7` 在实际对局各阶段是否始终命中、命中哪些 512×4096 精灵（可能包括非吉祥物精灵而被一并改 UV）、线程/Reset/暂停/结算行为；图集路径只实测普通 D3D9，尚未测 D3D9Ex；图集引用由 `Device` 管理，游戏资源生命周期未接入；实验版启用时原有 `mascot_live.h` 的后续 `update()` 逻辑被 `if(!experimental)return;` 跳过，需要后续审查。下一步应先做不接游戏的更完整探针/真实账号离线日志验证，再决定是否开启 `native_sprite=1` 小步实测。

## 13. 修复整理（0.4.6，2026-12-21）

回到 Astra 的既有小人渲染路线，只修卡顿与错误计数，不再走原生绘制入口实验。

- 移除 `mascot_live.h` 中的 `native_sprite` 实验门控、原生钩子安装和 d3d 绘制追踪；移除 `mascot_render.h` 中的 Draw API 钩子、纹理诊断表、顶点抓取与静态图集实验字段。`build_zig.cmd` 不再定义 `CSK_NATIVE_SPRITE_HOOK`。现在小人在 `mascot` ready、enabled、Cg 设备连接后即可工作，不再需要 `native_sprite=1`。
- 保留按动作帧缓存纹理：每帧第一次用到时生成一次 512×4096（8 个 UV 行显示同一姿势），以后换帧只返回已缓存的纹理指针；LRU 最多缓存 48 帧（384 MiB），Reset 释放。`errors` 只计 create/lock/unlock 真失败；过期、非目标纹理、缺皮肤、回退分别统计；另记录换帧、上传、缓存命中/未命中与耗时直方图。
- `live.ini` 正式使用 `debug=0`（BPM 字测试条会强制走旧的每帧重写路径）；同时去掉遗留的 `native_sprite=1`。正式皮肤只按歌曲拍点选帧。
- 验证：`cmd /c build_zig.cmd` 成功，ASI 1515520 字节，SHA-256 前缀 `F412B98A5815A561`；`python tests\check_mascot.py launcher\dist\native-mascot` 的 D3D9 与 D3D9Ex 全通过。清理后重编基准各跑 20 秒（120Hz、30Hz发布、4次绑定、9皮肤轮换）：D3D9 2401帧，overruns=0，errors=0，uploads=45，built=45，misses=45，hits=9263，frameWork P95=0.524ms；D3D9Ex 2401帧，overruns=0，errors=0，uploads=47，built=47，misses=47，hits=9257，frameWork P95=0.562ms。
- 已备份并更新实际 `ChunithmStreamkit\native-mascot\live.ini`（debug=0、去掉 native_sprite，其余保留）；已把干净 ASI 安装到游戏 `bin` 与启动器 `plugin`，四处哈希一致。尚未让用户开一局做最终真机验收。

## 14. 测试条 BPM 闪烁与结算不归位（0.4.7，2026-12-21）

- 根因一：`encode()` 把调试 BPM×10 放在 bit 8 起，读取端却按 bit 9 起解码并固定用 bit 8 作音频标志；`publish()` 的 upcoming 预览又单独改写成另一个位域。两路数据随预览切换，于是测试条在 184.0 与 92.0 间跳。现统一为低 6 位帧号、bit 6 标记、bit 8 音频时钟、bit 9 起 BPM×10，upcoming 不再二次改写。
- 根因二：`Live::update` 用 `in_game`/旧的有粘性的分数和判定计数判定歌曲是否还在进行；结算时这些值可能仍为真，故继续显示歌曲 BPM。新增 `GameplayActive()`：要求 `in_game && chart_active`，且 flow 12..14（结算）强制为假。时钟、音频探针、原生 BPM 锁和发布目标全部使用该门控；离场后发布空目标，恢复默认自然循环并回到缓存纹理路径。
- 调试位域与门控加入 `tests/mascot_device.cpp`；`python tests\check_mascot.py launcher\dist\native-mascot` 的普通/D3D9Ex 两轮均通过（含 `gameplay gate OK`）。
- `cmd /c build_zig.cmd` 成功，ASI 1515520 字节，SHA-256 前缀 `3166A22DE45FBFF2`，同步到 `launcher\dist\plugin` 并已覆盖启动器 `plugin\chunithm_streamkit.asi`。部署时游戏仍在运行、`bin\chunithm_streamkit.asi` 被占用；需等 `chusanApp` 退出后替换并核对同一哈希，再重启游戏验证。
- 游戏侧 `native-mascot\live.ini` 暂时保持 `debug=1`，以便应用后直接观察测试条；确认正常后改回 `debug=0`。

## 15. 皮肤命名与游戏内热切换（0.4.10，2026-12-21）

- 皮肤对应关系：`act01..act04 → Priestess01..Priestess04`，`act05..act06 → amiya01..amiya02`。原有 `amiya`（27 帧/6 拍）、`alice`、`kirby` 保持不变；九套素材内容和帧数不变。改名的 `.csk`、`skins\index.json`、`web\mascot_*.json/.webp`、`mascot_index.json`、启动器内置列表与测试列表同步更新。
- 热切换根因在 `Live::update()`：读配置每 750 ms 正常，但只有 `skinName` 为空（首次加载）时才调用 `readSkin`；之后启动器把新名字写入 `live.ini`，代码仍构造空的 `candidate`，于是保留旧 `shared_ptr<Skin>`，直到重启。现在只要名字变化就重新加载并记录 `mascot: skin=...`；加载失败保留当前皮肤，下一轮继续尝试。
- 兼容旧值：插件、启动器 `/api/mascot/skin` 的读写和 OBS `mascot.html?skin=` 都把六个旧名映射到新名。旧配置里的 `skin=act05` 会读成 `amiya01`；启动器保存别名时写回规范新名。
- 回归：`tests/mascot_device.cpp` 末尾新增 `live.ini hot skin switch OK`，同一 `Live` 实例连续从 `act01`→`act05`→`act06`→`amiya`，断言皮肤对象更换/帧数变化，不存在的名字保留旧皮肤。`tests/check_mascot.py` 改为从发布包 `native-mascot\skins` 复制素材，D3D9 与 D3D9Ex 均通过（9 skins, 94 frames OK；hot switch OK）。启动器 API 实测旧名 `act06/act05` 返回并保存 `amiya02/amiya01`，新名 `Priestess03/amiya02` 正常，最后恢复 `kirby`。已截图核对改名后的九宫格与预览地址。
- 部署：插件版本 **0.4.10**，ASI 1,523,712 字节，SHA-256 前缀 `9F1E3B6C5E8ECF1D`；游戏 `bin`、启动器 `plugin`、发布包 `plugin` 一致。启动器重新发布，安装目录 DLL 已更新为 512,512 字节、前缀 `02B1B8791138505A`；`launcher\dist\manifest.json` 的 pluginVersion=0.4.10。玩家若当时仍开着游戏，旧进程继续用内存中旧插件，退出再开后才加载 0.4.10。正式 `live.ini` 保持 `debug=0`、`skin=kirby`。
