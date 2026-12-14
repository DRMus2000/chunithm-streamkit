# 第三方组件与数据来源

本文件由 `tools/gen_third_party.py` 生成，请勿手改。
发布包里分发的是本项目的二进制与网页资源，不含以下组件的源码。

## NuGet 依赖

| 包 | 版本 | 许可 |
|---|---|---|
| Microsoft.Web.WebView2 | 1.0.2903.40 | MIT |

## 运行环境与数据

| 组件 | 提供方 | 许可 | 说明 |
|---|---|---|---|
| Windows Forms / .NET 运行时 | Microsoft | MIT | 启动器 UI 与运行时（framework-dependent 包不附带 runtime） |
| WebView2 Runtime | Microsoft | Microsoft 可再分发组件 | 启动器内嵌浏览器内核，由系统 Edge 提供，包内不含其二进制 |
| 曲库元数据 music_db.tsv / 别名表 | 落雪 lxns 社区数据 | 社区公开数据 | 曲名 / 定数 / 物量 / 别名；仅本地读取 |
| 曲绘与游戏 UI 素材 | SEGA / CHUNITHM 版权方 | 版权素材，非开源 | 叠层只读用户本地游戏目录，本项目不分发 |
| PresentMon（帧率指示器） | Intel / GameTechDev | MIT | fpsmeter\PresentMon-2.6.1-x64.exe，用 ETW 读取每帧呈现时间，仅本机运行 |

## 说明

- 游戏本体、曲绘、音源、字体图集版权归 SEGA / CHUNITHM 版权方所有，本项目不附带。
- 曲库与别名来自社区公开数据，仅用于本地显示；商用请自行确认许可。
- 分发修改版时请保留本文件与各依赖自带的 LICENSE。
