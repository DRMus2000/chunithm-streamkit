using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text.Json.Nodes;

namespace StreamKit.Launcher
{
    /// <summary>
    /// 特效精简：照着社区教程 / Chuni-SFX-Disabler 的做法关掉重特效，减少 GPU 峰值。
    ///   · 音符特效（ExTap 粒子）：data\acroarts 里 9 个 chu_ef_exbg_* / chu_ef_exnt_nml 换成空白 stub，
    ///     data\uvc 里的特效文件移到 data\uvc\DISABLED。
    ///   · 背景动画：data\A000\stage 与 bin\option\A*\stage 移到各自目录下的 DISABLED\stage。
    /// 原文件都保留在各自 DISABLED 目录里，随时可还原（还原 = 原样搬回去）。
    /// 标题界面 / 计数牌（chu_count_*、CHU_EF_Tap_*、ColorFilter120FPS、nf_gamecamera、st_effect_use_list）不动。
    /// </summary>
    internal static class FxTrim
    {
        public static readonly string[] Acroarts =
        {
            "chu_ef_exbg_center.afb", "chu_ef_exbg_down.afb", "chu_ef_exbg_horizontalLeft.afb",
            "chu_ef_exbg_horizontalOut.afb", "chu_ef_exbg_horizontalRight.afb", "chu_ef_exbg_nml.afb",
            "chu_ef_exbg_rotLeft.afb", "chu_ef_exbg_rotRight.afb", "chu_ef_exnt_nml.afb",
        };

        private static string StubDir => Path.Combine(Paths.ExeDir, "fx-stubs");

        public static string GameRoot
        {
            get
            {
                try
                {
                    var b = Paths.GameBin;
                    if (string.IsNullOrEmpty(b)) return null;
                    b = b.TrimEnd('\\', '/');
                    return Path.GetDirectoryName(b);
                }
                catch { return null; }
            }
        }

        public static string DataDir
        {
            get { var g = GameRoot; return string.IsNullOrEmpty(g) ? null : Path.Combine(g, "data"); }
        }

        private static bool SameBytes(string a, string b)
        {
            try
            {
                var fa = new FileInfo(a); var fb = new FileInfo(b);
                if (!fa.Exists || !fb.Exists || fa.Length != fb.Length) return false;
                var ba = File.ReadAllBytes(a); var bb = File.ReadAllBytes(b);
                if (ba.Length != bb.Length) return false;
                for (int i = 0; i < ba.Length; i++) if (ba[i] != bb[i]) return false;
                return true;
            }
            catch { return false; }
        }

        private static bool IsStub(string path)
        {
            var stub = Path.Combine(StubDir, Path.GetFileName(path));
            return File.Exists(stub) && SameBytes(path, stub);
        }

        // ---------- 状态 ----------
        public static JsonObject Status()
        {
            var res = new JsonObject();
            var data = DataDir;
            var bin = Paths.GameBin;
            if (string.IsNullOrEmpty(data) || string.IsNullOrEmpty(bin) || !Directory.Exists(data))
            {
                res["ok"] = false;
                res["error"] = "还没选对游戏目录（找不到 data 目录）";
                return res;
            }
            try
            {
                int stubbed = 0, backed = 0;
                var arts = Path.Combine(data, "acroarts");
                var artsDis = Path.Combine(arts, "DISABLED");
                foreach (var name in Acroarts)
                {
                    var f = Path.Combine(arts, name);
                    if (File.Exists(f) && IsStub(f)) stubbed++;
                    if (File.Exists(Path.Combine(artsDis, name))) backed++;
                }
                int uvcActive = 0, uvcDisabled = 0;
                var uvc = Path.Combine(data, "uvc");
                var uvcDis = Path.Combine(uvc, "DISABLED");
                if (Directory.Exists(uvc)) uvcActive = Directory.GetFiles(uvc, "*.uvc", SearchOption.TopDirectoryOnly).Length;
                if (Directory.Exists(uvcDis)) uvcDisabled = Directory.GetFiles(uvcDis, "*.uvc", SearchOption.TopDirectoryOnly).Length;

                int stageOn = 0, stageOff = 0;
                var a000 = Path.Combine(data, "A000");
                if (Directory.Exists(Path.Combine(a000, "stage"))) stageOn++;
                if (Directory.Exists(Path.Combine(a000, "DISABLED", "stage"))) stageOff++;
                var opt = Path.Combine(bin, "option");
                if (Directory.Exists(opt))
                {
                    foreach (var d in Directory.GetDirectories(opt))
                    {
                        if (Directory.Exists(Path.Combine(d, "stage"))) stageOn++;
                        if (Directory.Exists(Path.Combine(d, "DISABLED", "stage"))) stageOff++;
                    }
                }

                bool notesOff = stubbed >= Acroarts.Length && uvcActive == 0;
                bool notesPartial = !notesOff && (stubbed > 0 || uvcDisabled > 0);
                bool stageOffAll = stageOff > 0 && stageOn == 0;
                bool stagePartial = !stageOffAll && stageOff > 0;

                res["ok"] = true;
                res["data_dir"] = data;
                res["game_root"] = GameRoot ?? "";
                res["bin_dir"] = bin ?? "";
                res["has_stubs"] = Directory.Exists(StubDir) && File.Exists(Path.Combine(StubDir, Acroarts[0]));
                res["notes"] = new JsonObject
                {
                    ["disabled"] = notesOff,
                    ["partial"] = notesPartial,
                    ["stubbed"] = stubbed,
                    ["total_acroarts"] = Acroarts.Length,
                    ["orig_backed"] = backed,
                    ["uvc_active"] = uvcActive,
                    ["uvc_disabled"] = uvcDisabled,
                };
                res["stage"] = new JsonObject
                {
                    ["disabled"] = stageOffAll,
                    ["partial"] = stagePartial,
                    ["on"] = stageOn,
                    ["off"] = stageOff,
                };
            }
            catch (Exception e)
            {
                res["ok"] = false;
                res["error"] = e.Message;
            }
            return res;
        }

        // ---------- 音符特效 ----------
        public static bool DisableNotes(out string error)
        {
            error = null;
            var data = DataDir;
            if (string.IsNullOrEmpty(data) || !Directory.Exists(data)) { error = "还没选对游戏目录"; return false; }
            try
            {
                var arts = Path.Combine(data, "acroarts");
                var artsDis = Path.Combine(arts, "DISABLED");
                Directory.CreateDirectory(arts);
                Directory.CreateDirectory(artsDis);
                foreach (var name in Acroarts)
                {
                    var stub = Path.Combine(StubDir, name);
                    if (!File.Exists(stub)) { error = "启动器缺少特效空白文件：fx-stubs\\" + name; return false; }
                    var f = Path.Combine(arts, name);
                    if (File.Exists(f) && !SameBytes(f, stub))
                    {
                        var bak = Path.Combine(artsDis, name);
                        if (!File.Exists(bak)) File.Copy(f, bak, true);   // 原版留一份进 DISABLED
                    }
                    File.Copy(stub, f, true);
                }
                var uvc = Path.Combine(data, "uvc");
                var uvcDis = Path.Combine(uvc, "DISABLED");
                if (Directory.Exists(uvc))
                {
                    Directory.CreateDirectory(uvcDis);
                    foreach (var f in Directory.GetFiles(uvc, "*.uvc", SearchOption.TopDirectoryOnly))
                        File.Move(f, Path.Combine(uvcDis, Path.GetFileName(f)), true);
                }
                Log.Write("fx: notes disabled (stub 9 afb, uvc moved to DISABLED)");
                return true;
            }
            catch (Exception e) { error = e.Message; return false; }
        }

        public static bool EnableNotes(out string error)
        {
            error = null;
            var data = DataDir;
            if (string.IsNullOrEmpty(data) || !Directory.Exists(data)) { error = "还没选对游戏目录"; return false; }
            try
            {
                var arts = Path.Combine(data, "acroarts");
                var artsDis = Path.Combine(arts, "DISABLED");
                foreach (var name in Acroarts)
                {
                    var bak = Path.Combine(artsDis, name);
                    if (File.Exists(bak)) File.Copy(bak, Path.Combine(arts, name), true);
                }
                var uvc = Path.Combine(data, "uvc");
                var uvcDis = Path.Combine(uvc, "DISABLED");
                if (Directory.Exists(uvcDis))
                {
                    foreach (var f in Directory.GetFiles(uvcDis, "*.uvc", SearchOption.TopDirectoryOnly))
                        File.Move(f, Path.Combine(uvc, Path.GetFileName(f)), true);
                }
                Log.Write("fx: notes restored");
                return true;
            }
            catch (Exception e) { error = e.Message; return false; }
        }

        // ---------- 背景动画 ----------
        private static List<(string from, string to)> StagePairs()
        {
            var pairs = new List<(string, string)>();
            var data = DataDir;
            var bin = Paths.GameBin;
            if (string.IsNullOrEmpty(data) || string.IsNullOrEmpty(bin)) return pairs;
            var a000 = Path.Combine(data, "A000");
            pairs.Add((Path.Combine(a000, "stage"), Path.Combine(a000, "DISABLED", "stage")));
            var opt = Path.Combine(bin, "option");
            if (Directory.Exists(opt))
            {
                foreach (var d in Directory.GetDirectories(opt))
                    pairs.Add((Path.Combine(d, "stage"), Path.Combine(d, "DISABLED", "stage")));
            }
            return pairs;
        }

        public static bool DisableStage(out string error)
        {
            error = null;
            if (string.IsNullOrEmpty(GameRoot)) { error = "还没选对游戏目录"; return false; }
            try
            {
                int moved = 0;
                foreach (var p in StagePairs())
                {
                    if (!Directory.Exists(p.from)) continue;
                    Directory.CreateDirectory(Path.GetDirectoryName(p.to));
                    if (!Directory.Exists(p.to)) { Directory.Move(p.from, p.to); moved++; }
                }
                Log.Write("fx: stage disabled, moved=" + moved);
                return true;
            }
            catch (Exception e) { error = e.Message; return false; }
        }

        public static bool EnableStage(out string error)
        {
            error = null;
            if (string.IsNullOrEmpty(GameRoot)) { error = "还没选对游戏目录"; return false; }
            try
            {
                int moved = 0;
                foreach (var p in StagePairs())
                {
                    if (!Directory.Exists(p.to) || Directory.Exists(p.from)) continue;
                    Directory.CreateDirectory(Path.GetDirectoryName(p.from));
                    Directory.Move(p.to, p.from); moved++;
                }
                Log.Write("fx: stage restored, moved=" + moved);
                return true;
            }
            catch (Exception e) { error = e.Message; return false; }
        }
    }
}