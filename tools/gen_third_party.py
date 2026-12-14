"""生成 docs/THIRD-PARTY.md：分发的二进制用到了谁的代码/数据，各自什么许可。

用法：python tools/gen_third_party.py [--check]
  --check  只比对不写；不一致退出码 1（打包前置检查用）
"""
from __future__ import annotations

import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "docs", "THIRD-PARTY.md")
CSPROJ = os.path.join(ROOT, "launcher", "ChunithmStreamkit.Launcher.csproj")

FIXED = [
    ("Windows Forms / .NET 运行时", "Microsoft", "MIT",
     "启动器 UI 与运行时（framework-dependent 包不附带 runtime）"),
    ("WebView2 Runtime", "Microsoft", "Microsoft 可再分发组件",
     "启动器内嵌浏览器内核，由系统 Edge 提供，包内不含其二进制"),
    ("曲库元数据 music_db.tsv / 别名表", "落雪 lxns 社区数据", "社区公开数据",
     "曲名 / 定数 / 物量 / 别名；仅本地读取"),
    ("曲绘与游戏 UI 素材", "SEGA / CHUNITHM 版权方", "版权素材，非开源",
     "叠层只读用户本地游戏目录，本项目不分发"),
    ("PresentMon（帧率指示器）", "Intel / GameTechDev", "MIT",
     "fpsmeter\\PresentMon-2.6.1-x64.exe，用 ETW 读取每帧呈现时间，仅本机运行"),
]


def read_packages():
    try:
        text = open(CSPROJ, "r", encoding="utf-8").read()
    except OSError:
        return []
    return re.findall(r'PackageReference Include="([^"]+)" Version="([^"]+)"', text)


def build() -> str:
    L = ["# 第三方组件与数据来源", "",
         "本文件由 `tools/gen_third_party.py` 生成，请勿手改。",
         "发布包里分发的是本项目的二进制与网页资源，不含以下组件的源码。", "",
         "## NuGet 依赖", "", "| 包 | 版本 | 许可 |", "|---|---|---|"]
    pkgs = read_packages()
    if pkgs:
        for name, ver in pkgs:
            lic = "MIT" if name.startswith("Microsoft.Web.WebView2") else "见包内 LICENSE"
            L.append("| %s | %s | %s |" % (name, ver, lic))
    else:
        L.append("| （未找到 PackageReference） | - | - |")
    L += ["", "## 运行环境与数据", "", "| 组件 | 提供方 | 许可 | 说明 |", "|---|---|---|---|"]
    for name, vendor, lic, note in FIXED:
        L.append("| %s | %s | %s | %s |" % (name, vendor, lic, note))
    L += ["", "## 说明", "",
          "- 游戏本体、曲绘、音源、字体图集版权归 SEGA / CHUNITHM 版权方所有，本项目不附带。",
          "- 曲库与别名来自社区公开数据，仅用于本地显示；商用请自行确认许可。",
          "- 分发修改版时请保留本文件与各依赖自带的 LICENSE。", ""]
    return "\n".join(L)


def main() -> int:
    text = build()
    if "--check" in sys.argv:
        try:
            cur = open(OUT, "r", encoding="utf-8").read()
        except OSError:
            print("missing:", OUT)
            return 1
        if cur.strip() != text.strip():
            print("THIRD-PARTY.md stale -> python tools/gen_third_party.py")
            return 1
        print("ok: THIRD-PARTY.md up to date")
        return 0
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    open(OUT, "w", encoding="utf-8", newline="\n").write(text)
    print("wrote", OUT)
    return 0


if __name__ == "__main__":
    sys.exit(main())