r"""生成发布 manifest.json（版本自述 + 文件校验清单）。

用法：python tools/gen_manifest.py <stage_dir>
  stage_dir 里应有 plugin\chunithm_streamkit.asi 与 plugin\VERSION。
输出：<stage_dir>\manifest.json
"""
from __future__ import annotations

import datetime as dt
import hashlib
import json
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def git_commit() -> str:
    try:
        return subprocess.run(["git", "rev-parse", "HEAD"], cwd=ROOT, capture_output=True,
                              text=True, timeout=10).stdout.strip()
    except Exception:
        return ""


def sha256_of(path: str) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def main() -> int:
    if len(sys.argv) < 2:
        print("usage: gen_manifest.py <stage_dir>")
        return 2
    stage = os.path.abspath(sys.argv[1])
    ver_arg = sys.argv[2].strip() if len(sys.argv) > 2 else ""
    if not os.path.isdir(stage):
        print("not a dir:", stage)
        return 2

    ver = ver_arg
    pver = ""
    for name, target in (("VERSION", "plugin"),):
        p = os.path.join(stage, target, name) if target else os.path.join(stage, name)
        if os.path.isfile(p):
            pver = open(p, "r", encoding="utf-8", errors="replace").read().strip()

    # 启动器版本从 exe 旁边拿不到，交给调用方写在 build-info.txt（可选）
    bi = os.path.join(stage, "build-info.txt")
    commit = git_commit()
    if os.path.isfile(bi):
        for line in open(bi, "r", encoding="utf-8", errors="replace"):
            if line.startswith("version="):
                ver = line.split("=", 1)[1].strip()
            elif line.startswith("commit="):
                commit = line.split("=", 1)[1].strip()

    files = []
    for cur, dirs, names in os.walk(stage):
        dirs[:] = [d for d in dirs if d not in ("data", "state")]
        for name in names:
            if name == "manifest.json":
                continue
            full = os.path.join(cur, name)
            rel = os.path.relpath(full, stage).replace("\\", "/")
            files.append({
                "path": rel,
                "size": os.path.getsize(full),
                "sha256": sha256_of(full),
            })
    files.sort(key=lambda x: x["path"])

    asi = [f for f in files if f["path"] == "plugin/chunithm_streamkit.asi"]
    doc = {
        "schema": 1,
        "product": "ChunithmStreamkit",
        "version": ver,
        "pluginVersion": pver,
        "commit": commit,
        "builtAtUtc": dt.datetime.now(dt.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "asi": asi[0] if asi else None,
        "files": files,
    }
    out = os.path.join(stage, "manifest.json")
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        json.dump(doc, f, ensure_ascii=False, indent=1)
    print("manifest: %s  version=%s plugin=%s files=%d" % (out, ver or "?", pver or "?", len(files)))
    return 0


if __name__ == "__main__":
    sys.exit(main())