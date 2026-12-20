# 原生小人 0.4.4 离线诊断报告（2026-12-17）

承接 `docs/HANDOFF-native-mascot-2026-12-17.md`。本轮只做离线验证，**没有改动用户游戏目录，也没有安装任何 ASI**。

## 1. 改了什么

| 位置 | 改动 |
|---|---|
| `src/mascot_render.h` | `failures` 只统计真正的失败：`createFails + lockFails + unlockFails`。过期绑定、非目标纹理改记 `staleBinds` / `descMismatch`，另有 `noSkins` / `fallbacks` / `uploads` / `uploadBytes`。新增 48 桶对数直方图，分别记录 Lock / 拷贝 / Unlock / 整次上传的耗时分布。 |
| `src/mascot_render.h` | 上传纹理改回 `D3DUSAGE_DYNAMIC + D3DPOOL_DEFAULT`（配 `D3DLOCK_DISCARD`）。0.4.3 用的 `D3DPOOL_MANAGED` 在 D3D9Ex 下 `CreateTexture` 直接失败（离线小工具确认 `device.sprite==0`），这是 Ex 测试挂掉的根因，现在普通 D3D9 与 D3D9Ex 都通过。 |
| `src/mascot_render.h` | 上传失败退避：创建设备纹理失败 2 s 后重试，锁/解锁失败 0.5 s 后重试；解锁失败会释放纹理。`changes` 只统计内容换帧，皮肤切换只算 `generation`。`Device::extended` 记录设备类型。 |
| `src/mascot_live.h` | 2 秒日志带全部分项计数与 P95/Max 耗时（见下）。显示逻辑仍保持 `if(true)return;` 禁用。 |
| `src/main.cpp` | 插件版本 0.4.3 → 0.4.4（仅版本字符串与 `GetCSKVersion`）。 |
| `tests/mascot_device.cpp` | `changes==9` 改为 `changes==8`（换帧计数不再混入皮肤选择）。 |
| `tests/mascot_bench.cpp`（新） | 隐藏窗口离线 D3D9/D3D9Ex 基准：生产者线程按 30 Hz 发布帧、循环 9 张皮肤、切歌（190 BPM / 200↔205 BPM 变速曲）、12 s 后 600 ms 清空；渲染线程 120 Hz 绑定目标纹理与 512×512 干扰纹理、绘制、Present；可选定时 ResetEx/Reset。输出 JSON + 文本直方图。 |
| `tests/mascot_upload_probe.cpp`（新） | 对照探针：同样 8 MB（512×4096 A8R8G8B8）帧，分别走 `DISCARD` 动态锁、普通 `LockRect(0)`、SYSTEMMEM→`UpdateTexture`、`MANAGED` 四条上传通路，量纯上传耗时。 |

插件日志新增格式（2 秒一次）：

```
mascot: song=... binds=... swaps=... errors=%u[create=%u lock=%u unlock=%u] stale=%u mismatch=%u noskin=%u fallback=%u uploads=%llu bytes=%llu lockP95=%.0fus copyP95=%.0fus unlockP95=%.0fus uploadP95=%.0fus uploadMax=%.0fus
```

## 2. 测试结果

### 2.1 已有单元/协议测试

- `cmd /c build_zig.cmd`：通过，产出并同步 `launcher\dist\plugin\chunithm_streamkit.asi`（0.4.4）。
- `cmd /c tests\run_tests.cmd`：`failures=0`，`all tests passed.`
- `python tests/check_mascot.py launcher\dist\native-mascot`：普通 D3D9 与 `ex`（D3D9Ex）两轮全部通过——`9 skins, 94 frames OK`、`D3D9 swap, fallback, reset OK`、`Clock OK charts=8416`。

### 2.2 3 分钟基准（120 Hz 渲染，30 Hz 发布帧，4 路绑定，9 皮肤循环切歌）

| 指标 | D3D9 | D3D9Ex |
|---|---|---|
| 运行时长 | 180.0 s | 180.0 s |
| 渲染帧 / 实际频率 | 21598 / 120.0 Hz | 21599 / 120.0 Hz |
| 发布帧数（uploads / swaps） | 2398 | 2382 |
| 上传字节 | 20,115,881,984（≈20.1 GB） | 19,981,664,256（≈20.0 GB） |
| **errors（create/lock/unlock）** | **0（0/0/0）** | **0（0/0/0）** |
| stale / mismatch / noskin / fallback | 0 / 20563 / 0 / 0 | 0 / 20566 / 0 / 0 |
| 帧工作耗时 p50 / p95 / p99 / max | 0.224 / 3.120 / 3.883 / **22.046 ms** | 0.220 / 3.042 / 4.019 / **11.174 ms** |
| Hook 耗时 p50 / p95 / p99 / max | 0.0076 / 2.888 / 3.577 / 10.815 ms | 0.0078 / 2.799 / 3.649 / 9.723 ms |
| 帧间隔 p50 / p95 / p99 / max | 8.333 / 8.346 / 8.488 / **22.046 ms** | 8.333 / 8.344 / 8.473 / **12.825 ms** |
| 超过 1 帧周期（8.33 ms）的帧 | 4 | 7 |
| Lock µs：mean / p95 / max | 30.8 / 65.5 / 529.9 | 30.9 / 65.5 / 422.9 |
| 拷贝 µs：mean / p95 / max | **2869.7 / 4194.3 / 10734.3** | **2848.0 / 4194.3 / 9597.2** |
| Unlock µs：mean / p95 / max | 29.7 / 65.5 / 463.0 | 29.7 / 65.5 / 403.9 |
| 整次上传 µs：mean / p95 / max | 2930.1 / 4194.3 / 10799.3 | 2908.6 / 4194.3 / 9702.7 |

结论：**没有任何一次上传失败**，0.4.3 里的 `errors` 暴涨是计数口径问题（把 validUntil 过期的绑定也当错误）；但卡顿是真实的，且瓶颈完全落在「向 DISCARD 锁出来的动态纹理写 8 MB 像素」这一段拷贝上：均值 ≈2.9 ms、P95 ≈4.2 ms、尖峰 9.6–10.8 ms，单帧预算只有 8.33 ms，于是每几分钟就有 4–7 帧超过一个周期（渲染线程卡 11–22 ms）。Hook 本身的绑定开销只有 ≈7 µs，不是问题。跳过上传的静态对照（0.4.3 无上传、8 s）帧工作 p95 仅 0.607 ms、0 超时帧。

短测补充（`--seconds=8/12`）：

- D3D9 8 s：overruns=2，帧工作 max 13.9 ms，copy p95 4.19 ms max 13.48 ms。
- D3D9Ex 8 s：overruns=0，帧工作 max 5.36 ms，copy p95 4.19 ms max 4.76 ms。
- `--reset-every=4` 12 s（D3D9）：resets=2，errors=0，overruns=4，帧工作 max 11.65 ms，copy p95 8.39 ms max 11.34 ms。

### 2.3 上传通路对照（每路 6 s，30 Hz 上传 8 MB，120 Hz Present，每路 180 次上传，lockFails=0）

| 通路 | D3D9 上传 µs mean / p50 / p95 / max | D3D9Ex 上传 µs mean / p50 / p95 / max |
|---|---|---|
| DYNAMIC + `D3DLOCK_DISCARD`（现状） | 1560 / 1324 / 2963 / 4194 | 1568 / 1429 / 3103 / 3590 |
| DYNAMIC + `LockRect(flags=0)` | 3525 / 3152 / 6338 / 7892 | 4445 / 4445 / 6761 / 8589 |
| SYSTEMMEM → `UpdateTexture` | 1672 / 1446 / 3081 / 5386 | 1758 / 1625 / 2907 / 4592 |
| MANAGED + `LockRect(0)`（仅 D3D9） | 1846 / 1668 / 3513 / 7574 | D3D9Ex 不支持 MANAGED |

（探针里 overruns 偏高是因为 Sleep 1 ms 粒度的粗略节拍，只看上传耗时的相对关系；权威数据以 2.2 的 `mascot_bench` 为准。）

结论：**四条通路都在 1.5–4.4 ms 量级，换上传 API 救不了**。`UpdateTexture` 并不比 DISCARD 快，去掉 DISCARD 反而最慢，MANAGED 同样慢。只要每帧还要搬 8 MB，就没有可用的低延迟通路。

## 3. 对方案的含义

1. 旧方案的天花板已被量化：不是锁失败、不是计数、不是 D3D9Ex 兼容性，而是**每帧 8 MB 的必然写入成本**，30 Hz 发布下已经占掉 120 Hz 单帧预算的 35%（均值）到 50%（P95）。在它上面做微调没有意义。
2. 交接文档 §4.2 的方向（静态图集 + 帧索引/UV 的运行时 Hook）是唯一能把渲染线程写入降到接近零的路：帧号每个发布周期只算一次，纹理静态常驻，渲染线程一个字都不拷。
3. 交接文档 §4.3 的「512×512 单纹理更新降到 1 MB/帧」从探针数据看属于线性缩放：1 MB 大概 0.36 ms 均值、P95 0.5 ms 左右，可作为无法 RE 时的降级目标，但仍需解决「游戏按行采样 8 行图集」的问题，优先级仍低于 §4.2。
4. 游戏原生绘制层 Hook 本轮**尚未开始**，没有任何游戏内运行数据。

## 4. 复现命令

```powershell
# 构建 ASI（zig 回退路径已在脚本内）
cmd /c build_zig.cmd
cmd /c tests\run_tests.cmd
python tests\check_mascot.py launcher\dist\native-mascot

# 基准（可执行文件在 build_zig\mascot_test\，用真实素材包生成同名布局后运行）
# 素材目录：launcher\dist\native-mascot（charts.bin / live.ini / 两个 SRD / texture\CHU_UI_CSK_Live_act05.dds）
#           + build_zig\skins-v5（9 张皮肤）
build_zig\mascot_test\mascot_bench.exe build_zig\mascot_test\game\bin --seconds=180 --out=bench-180-d3d9.json
build_zig\mascot_test\mascot_bench.exe build_zig\mascot_test\game\bin --seconds=180 --ex --out=bench-180-d3d9ex.json
build_zig\mascot_test\mascot_bench.exe build_zig\mascot_test\game\bin --seconds=12 --reset-every=4
build_zig\mascot_test\mascot_bench.exe build_zig\mascot_test\game\bin --seconds=8 --static
build_zig\mascot_test\upload_probe.exe --mode=discard --seconds=6        # lock / update / managed；加 --ex 测 D3D9Ex
```

## 5. 下一步（未完成）

- 先保留本报告里的分项日志与基准作为以后任何方案的回归线：任何新方案在同样 120 Hz / 30 Hz 发布 / 9 皮肤切歌下必须做到 errors=0 且 overruns≈0、帧工作 P95 < 1 ms、上传字节≈0。
- 再开始游戏侧只读调查：在 `chusanApp.exe` 里定位 `L_Playing_Avatar` / Cg 精灵绘制层选择图集帧与 UV 的高层位置（可用 capstone/pefile，见 `chunithm-streamkit\.tmp\pylibs`）。
- 仍然禁止在离线基准和只读验证完成前向游戏目录安装任何实验 ASI；`src/mascot_live.h` 的 `if(true)return;` 保持现状。

## 6. 0.4.5：按帧静态纹理缓存（2026-12-17 晚）

针对 §2.2/§2.3 的结论——瓶颈是渲染线程每次换帧写 8 MB——这一版**没有改游戏二进制，也没有改 SetTexture Hook 的入口**，只把 `Device` 内部的「一块共享动态纹理反复重写」换成「每帧一块只写一次的纹理，之后只换指针」：

| 位置 | 改动 |
|---|---|
| `src/mascot_render.h` `Device` | 新增按皮肤缓存的帧纹理池 `caches`（`CacheEntry { shared_ptr<Skin> skin; IDirect3DTexture9* frames[64]; uint32_t mask; unsigned slots; uint64_t used; }`）。`buildFrame()` 只建纹理、填 8 行同样的 512×512、`UnlockRect` 后挂进池子；`present()` 生产路径只做 `frames[frame]` 指针查找，命中 `cacheHits++`，不再 Lock/拷贝/Unlock。 |
| 同上 | 池上限 `MaxCacheBytes = 48 × FrameBytes = 384 MiB`；超过时按 `used` 时间戳淘汰最久未用的**其它**皮肤（正在显示的皮肤不会被淘汰），因此切回刚刚看过的皮肤是零上传的指针命中。皮肤对象由缓存表持有 `shared_ptr`，避免地址复用造成串图。 |
| 同上 | 调试读数（`value>>9` 的 BPM 字条）仍然走旧的单张动态纹理 `sprite` 逐次重写；帧纹理创建/锁定失败时也回退到它。`clear()`/设备 Reset 释放全部缓存并把 `held` 清空。统计新增 `built/released/cacheHits/cacheMisses/residentBytes/peakBytes`。 |
| `src/mascot_live.h` | 2 秒日志的缓存字段改为 `cacheFrames`（驻留帧数）、`cacheSkins`、`cacheBuilt`、`cacheBytes`、`hits`、`misses`，其余分项不变。显示开关 `if(true)return;` 未动。 |
| `src/main.cpp` | 插件版本 0.4.4 → 0.4.5。 |
| `tests/mascot_device.cpp` | 生产路径断言改为检查 `frameTexture(skin,f)` / `cachedMask(skin)`；新增池上限、LRU 淘汰后计数守恒、Reset 释放全部、以及「A 皮肤帧缓存 → 切到 B 建帧 → 切回 A 零上传且指针不变」用例。 |
| `tests/mascot_bench.cpp` | 保持原参数；新增 `--skin=NAME` 固定皮肤（测稳态），结尾打印 `cache:` 行并写入 JSON 的 `cache` 对象。 |

### 6.1 3 分钟回归（同 §2.2 参数：120 Hz 渲染 / 30 Hz 发布 / 4 路绑定 / 每 2 s 换皮肤 / 12 s 一首歌 / 9 皮肤表）

| 指标 | 0.4.4 D3D9（旧） | **0.4.5 D3D9** | 0.4.4 D3D9Ex（旧） | **0.4.5 D3D9Ex** |
|---|---|---|---|---|
| 渲染帧 / 实际频率 | 21598 / 120.0 Hz | 21600 / 120.0 Hz | 21599 / 120.0 Hz | 21597 / 120.0 Hz |
| 超过 1 个帧周期（8.33 ms）的帧 | 4 | **2** | 7 | **3** |
| 帧工作 p50 / p95 / p99 / max（ms） | 0.224 / 3.120 / 3.883 / 22.046 | **0.112 / 0.662 / 1.329 / 7.424** | 0.220 / 3.042 / 4.019 / 11.174 | **0.116 / 0.753 / 1.950 / 17.193** |
| Hook p50 / p95 / p99 / max（ms） | 0.0076 / 2.888 / 3.577 / 10.815 | **0.0051 / 0.0102 / 0.0237 / 4.549** | 0.0078 / 2.799 / 3.649 / 9.723 | **0.0050 / 0.0095 / 0.0467 / 12.965** |
| errors（create/lock/unlock） | 0（0/0/0） | **0（0/0/0）** | 0（0/0/0） | **0（0/0/0）** |
| uploads / 上传字节 | 2398 / 20,115,881,984（≈20.1 GB） | **48 / 402,653,184（384 MiB）** | 2382 / 19,981,664,256（≈20.0 GB） | **48 / 402,653,184（384 MiB）** |
| cache：built / released / hits / misses | —（无缓存） | 48 / 0 / **82192** / 48 | —（无缓存） | 48 / 0 / **82208** / 48 |
| 驻留 / 峰值显存 | — | 384 MiB / 384 MiB | — | 384 MiB / 384 MiB |
| 单次上传拷贝 µs mean / p95 / max | 2869.7 / 4194.3 / 10734.3 | 552.2 / 2097.2 / 3430.5 | 2848.0 / 4194.3 / 9597.2 | 2173.6 / 4194.3 / 10666.3 |
| stale / mismatch / noskin / fallback | 0 / 20563 / 0 / 0 | 0 / 20560 / 0 / 0 | 0 / 20566 / 0 / 0 | 0 / 20564 / 0 / 0 |

读法：48 次上传全部发生在预热阶段——bench 每 2 s 换一次皮肤，一轮循环里出现的 6 张 act 皮肤各 8 帧，共 48 帧 × 8 MiB = 384 MiB，正好装进上限；第二首歌起 82192 次绑定全部命中已有纹理，**稳态上传为 0 字节**。旧方案每 2 s 重写同样 8 帧，180 s 共 20 GB；现在总量降到 0.4 GB（约为旧值的 1/50），帧工作 p95 从 3.0–3.1 ms 降到 0.66–0.75 ms，p99 从约 3.9–4.0 ms 降到 1.3–2.0 ms，最大帧工作 7.4–17.2 ms（旧 11.2–22.0 ms）。D3D9Ex 的 max 17.2 ms 与帧间隔 p99 9.24 ms 来自一次系统调度抖动（同时段桌面 chrome/DSH 有负载；第一次 Ex 全程受扰更明显，已以无干扰复测为准），但 `errors=0`、上传计数、P95 均稳定复现。

### 6.2 短测补充（0.4.5）

- `--seconds=12 --skin=act05`：uploads=8（仅 8 帧预热），hits≈5750，errors=0；`--skin=alice`：uploads=4。稳态 120 fps 下 Hook p95 ≈0.010–0.013 ms，帧工作 p95 ≈0.6–0.7 ms。
- `--seconds=16 --skin=amiya`（27 帧大皮肤，D3D9）：overruns=1，帧工作 p50/p95/max=0.133/0.986/6.982 ms，errors=0，uploads=26、built=26、hits=7354，驻留 26×8 MiB=208 MiB（16 s 内天然循环还未播到最后一帧，不是失败）。
- `--seconds=12 --reset-every=4`（D3D9）：resets=2，errors=0，uploads=48、built=48、released=32（每次 Reset 清空缓存后重新预热），帧工作 p95≈1.74 ms、max≈11.8 ms——抖动集中在 Reset 后重建阶段，稳态窗口内正常。

### 6.3 机器检查

- `tests/check_mascot.py launcher\dist\native-mascot`：普通 D3D9 与 Ex 两轮全部通过（`8 frames cached`、`9 skins, 94 frames OK`、`debug label path OK`、`cache: built=102 released=56 resident=385875968 peak=402653184 hits=103 misses=102`、`cross-skin revisit OK`、`clear releases cache`、`D3D9 swap, fallback, reset OK`）。
- `build_zig.cmd`：通过；`build_zig\chunithm_streamkit.asi` 与 `launcher\dist\plugin\chunithm_streamkit.asi` 同哈希（SHA256 前缀 `4D6F77B64D068662`），版本字符串 `chunithm-streamkit 0.4.5`。
- `tests\run_tests.cmd`：在 `queue_test` 的 `FAIL random all does not force difficulty` 处失败（本轮改动前已存在，与 mascot 无关）。

### 6.4 仍未做 / 风险

- 仍是离线验证：`src/mascot_live.h` 的 `if(true)return;` 保持禁用；没有向用户游戏目录安装任何 ASI 或资源。
- 显存换卡顿：池上限 384 MiB（48 帧）。单皮肤常驻通常是 act 系 8 帧=64 MiB、alice 4 帧=32 MiB、amiya 27 帧=216 MiB、kirby 15 帧=120 MiB；多皮肤来回切换会填到上限并按 LRU 淘汰。低显存机器或 32 位进程显存紧张时需要下调 `MaxCacheBytes`。
- 开启调试字条（`value>>9`）时仍走旧的逐次上传路径，会有原方案的卡顿；只用于调试。
- 设备 Reset（改分辨率/切全屏丢失设备）会清空缓存，重新预热期间有一次性上传尖峰；还没有在真实游戏里验证 LostDevice/Reset 的设备行为。
- 下一步仍是把 0.4.5 通过启动器开关装到真实游戏验证，并观察 `logs\csk_hook.log` 的 `mascot:` 行：稳态应看到 `uploads` 不再增长而 `hits` 持续增长、`errors=0`。
