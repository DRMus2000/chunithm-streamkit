# 2.0.2

2.0.1 之后 3 天的修复包：主要是叠层计分/连击的正确性、点歌系统、以及一整套发布基础设施。覆盖安装即可（ini 不覆盖）。

## 叠层（web/index.html）

- 分数来源收口为「钩子 → 公式」两级，结算不再切 result_score
- 公式改整数权重（CRITICAL 101 / JUSTICE 100 / ATTACK 50），消除浮点 floor 造成的 ±1 分抖动
- SCORE− 也改为钩子优先（max_score hook），关了钩子才落公式
- maxcombo 改为本曲单调递增，计数回落只清当前连击、不再让历史最大倒退
- 未指定难度的点歌请求：打任何难度都标 PLAYING，打完按 id 自动出队
- 开局不再沿用上一局 result_score；换曲清零连击；FC / AJ / AJC 角标只在判定数达标后出现
- 判定数关闭时 JUDGE 卡降级显示（灰掉 + 提示）而不是整块消失
- 手机页 CSP 补 frame-src，修复内嵌叠层 iframe 被拦成禁止图标
- 叠层 / 手机页加严格 CSP（只读、只连本机）

## 点歌系统（启动器 + 插件）

- 随机点歌：14+ = 14.5–15.0；未指定难度默认 MASTER；等级区间取最高命中档
- 随机点歌补上版本 / 流派过滤（MATE / NEW / X-VERSE-X / ORIGINAL …）
- 等级条件支持全角符号与零宽字符；解析不了的数字条件直接报错，不再退化成任意等级
- 点歌冷却默认 0（不限），直播页做成可调项（秒，改完即写 ini）
- 「合并到成绩」按钮：把本机记录的新高分并回 best.json（推分表据此更新）

## 启动器

- 连击开关拆分：显示（nocombo）与数据源（combo.hook）不再互相牵连
- 版本行显示构建提交 / 时间 / 「与包一致」；磁盘 asi 与包内不一致时出红条
- headless（无窗口）实例不再监听 8771，避免关掉窗口后手机仍能连进来

## 发布基础设施

- 打包前置检查：源码无个人路径 / 私服痕迹、THIRD-PARTY.md 不过期（pack.cmd 自动跑，失败即中止）
- 包内 manifest.json（version / pluginVersion / commit / builtAtUtc / 文件 sha256）
- /api/status 暴露 pkg_version / pkg_commit / pkg_built_at / asi_matches_package
- 第三方组件清单 docs/THIRD-PARTY.md（自动生成）

## 插件 0.3.3

- 配置由 CSK_INI 定位（游戏目录只留 asi）
- 曲库没加载时明确回报 data_dir，而不是只说「没找到」

## 测试

check-launcher 99 · check-ui 26 · check-install 41 · design check-live 30（0 失败）

## 升级方式

解压新包 → 选游戏目录 → 安装·更新插件。**必须从启动器启动游戏**（游戏目录只有 asi，靠注入的 CSK_INI 找配置）。