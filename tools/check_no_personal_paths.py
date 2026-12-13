"""发布前置检查：源码里不许出现个人路径 / 私服痕迹 / 明文凭据。

打包前跑（pack.cmd 会自动调）：python tools/check_no_personal_paths.py
退出码 1 = 有命中，打包中止。

确实必要的例外：在该行末尾加  # noqa: personal
"""
from __future__ import annotations

import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# 只扫源码目录（构建产物/依赖/版本库一律不进来，否则几十万文件）
ROOTS = ["web", "launcher", "src", "config", "tools", "design", "docs", "tests", "plugin"]
ROOT_FILES = [".gitignore", ".gitattributes", "README.md", "说明书.md", "AGENTS.md",
              "pack.cmd", "build-launcher.cmd", "build_zig.cmd", "deploy.cmd"]

SKIP_DIR_NAMES = {"dist", "dist.new", "dist-full", "bin", "obj", "node_modules",
                  "__pycache__", "pack", "build", ".git", ".vs", "build_zig"}
SKIP_EXT = {".png", ".jpg", ".jpeg", ".gif", ".webp", ".ico", ".ttf", ".otf", ".woff",
            ".woff2", ".zip", ".7z", ".dll", ".exe", ".asi", ".pdb", ".mp3", ".mp4",
            ".wav", ".ogg", ".cpuprofile", ".bin", ".so", ".dylib", ".log"}
SKIP_FILES = {os.path.join("tools", "check_no_personal_paths.py"),
              os.path.join("docs", "HANDOFF-2026-12-09.md")}

RULES = [
    ("私服痕迹", re.compile(r"shiroaura|naominet|aqua\.?server", re.I)),
    ("开发机路径", re.compile(r"[A-Za-z]:\\\\Users\\\\|[A-Za-z]:\\\\Game\\\\|[A-Za-z]:\\\\AI\\\\DSH|/mnt/[a-z]/Users/")),
    # 仓库地址里的 TSTB4NEW 是公开项目名，不算个人数据；个人账号只在路径里拦（见上一条）
    # 127.0.0.1:7890 是 Clash 的默认端口，配置文件里作为示例出现是正常的，不算个人数据
    ("明文凭据", re.compile(r"BEGIN (RSA |OPENSSH |EC )?PRIVATE KEY|AKIA[0-9A-Z]{16}|ghp_[A-Za-z0-9]{20,}")),
]
LINE_OK = re.compile(r"noqa:\s*personal")


def iter_files():
    for rel_root in ROOTS:
        base = os.path.join(ROOT, rel_root)
        if not os.path.isdir(base):
            continue
        for cur, dirs, files in os.walk(base):
            # 点开头的目录一律跳过（.cdp-profile / .vs / .git …，里面是浏览器缓存）
            dirs[:] = [d for d in dirs if d not in SKIP_DIR_NAMES and not d.startswith(".")]
            for name in files:
                rel = os.path.relpath(os.path.join(cur, name), ROOT)
                if rel in SKIP_FILES:
                    continue
                if os.path.splitext(name)[1].lower() in SKIP_EXT:
                    continue
                yield os.path.join(cur, name), rel
    for name in ROOT_FILES:
        p = os.path.join(ROOT, name)
        if os.path.isfile(p):
            yield p, name


def main() -> int:
    hits = []
    for path, rel in iter_files():
        try:
            with open(path, "r", encoding="utf-8", errors="replace") as f:
                for no, line in enumerate(f, 1):
                    if LINE_OK.search(line):
                        continue
                    for label, rx in RULES:
                        m = rx.search(line)
                        if m:
                            hits.append((rel, no, label, m.group(0), line.strip()[:120]))
                            break
        except OSError:
            continue

    if not hits:
        print("ok: no personal paths / private-server traces")
        return 0

    print("发现 %d 处需要清理：" % len(hits))
    for rel, no, label, token, text in hits:
        print("  [%s] %s:%d  %s  |  %s" % (label, rel, no, token, text))
    print("")
    print("修掉，或在确实必要的那行末尾加  # noqa: personal")
    return 1


if __name__ == "__main__":
    sys.exit(main())