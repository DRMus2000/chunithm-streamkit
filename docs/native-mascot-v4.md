# 原生小人 V4 测试说明

工作树 `streamkit-native`，分支 `feature/native-mascot`。安装状态以游戏实际文件和 `AvatarBackup/Native-act05-v4/files.json` 的 SHA-256 对比为准。生成目录不代表已安装。

## 目标与边界

- V3 HD 已把打歌和公共界面的 act05 与企鹅动作分开。V4 只替换打歌资源和游戏侧 Streamkit ASI，公共场景仍用 V3 HD 自然循环。
- 由游戏原生 UI 决定位置与遮挡；专用 512 × 4096 图集仅用于打歌。插件从 Cg 获取当前 D3D9 设备，选择已合成的帧。未获得有效歌曲时间时，使用游戏原生循环。没有悬浮窗口。
- `tools/live_package.py` 基于 `tools/mascot_clock.py` 解析 C2S。加载时按歌曲与难度精确匹配；没有有效谱面、计分板未启用、首判前或插件没有连接到图形设备时不能跟拍。曲包更新后需重建 charts.bin。
- `src/mascot_clock.h` 的时钟以首次判定和 T_FIRST_MSEC 估算起点，参考后续孤立的 JUSTICE CRITICAL 小幅调整。EST-MISS 额外采用可配置的漏判延迟。不是读取音频播放头；暂停、变速练习和跳转不保证同步。OBS 播放器仍有自己的计时逻辑。

## 一次启动验证

1. 启动前确认实际 ASI 与 SRD 匹配 V4 的两个新哈希，避免启动器覆盖。按平时方式启动，保持 Streamkit 计分板开启。
2. 在 `AvatarBackup/Native-act05-v4/live-control.cmd` 切换测试条、时间偏移或循环拍数，设置约每 750ms 重读。正偏移提前。设置 4 返回自然播放，不更换文件。
3. 正常游玩，尽量打准首音。测试条 `EST` 是估算值，8 段对应帧，不是 8 拍。月葬 MASTER 190 BPM，2 拍约 632ms；天ノ弱 MASTER 从 200 BPM 起，在谱面 64.8 秒变为 205.001。可在同一次游戏启动内切换。
4. 日志检索 `mascot:`。检查 charts/atlas、device、clock、binds、swaps 和 errors。device 为 0 时检查 Cg 接口，binds 不增长时检查实际纹理格式及尺寸，swaps 不增长时检查 clock 和配置。测试程序不能证明实际游戏已连接。
5. 回退时先退出游戏，菜单 5 恢复原 ASI 与 V3 HD；6 重新启用。V4 生效期间不要用 V1–V3 或启动器原版企鹅开关覆盖资源。

## 开发验证

`python -B tests/check_mascot.py <V4目录>` 使用临时目录及隐藏测试窗口验证 D3D9 / D3D9Ex。测试涵盖变速边界、同曲重开、漏判估时、8 帧绘制、非目标纹理、回退和设备重置。`cmd /c build_zig.cmd` 构建 x86 插件。发布前需要单独验证游戏侧配对的 ASI 和 SRD，旧版 `deploy.cmd` 只处理 ASI。
