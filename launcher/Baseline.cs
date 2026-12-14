using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json.Nodes;

namespace StreamKit.Launcher
{
    /// <summary>
    /// 「原版基准」：启动器第一次改动游戏文件之前留的一份原样副本，永不被剪枝。
    /// 覆盖启动器会改动的三样东西：segatools.ini / start.bat / chusanApp.exe。
    /// 放在 &lt;启动器&gt;\data\baseline\，每项一个文件 + manifest.json 记录来源与时间。
    /// 用途：启动器把用户的东西改坏了时，一键「还原原版」回到基准。
    /// </summary>
    internal static class Baseline
    {
        public static string Dir => Path.Combine(Paths.PluginDataDir, "baseline");
        public static readonly string[] Names = { "segatools.ini", "start.bat", "chusanApp.exe" };

        public static string TargetOf(string name)
        {
            try
            {
                switch ((name ?? "").ToLowerInvariant())
                {
                    case "segatools.ini": return Paths.FindSegatools();
                    case "start.bat":
                        var b = Paths.GameBin;
                        return string.IsNullOrEmpty(b) ? null : Path.Combine(b, "start.bat");
                    case "chusanapp.exe": return Paths.FindChusan();
                }
            }
            catch { }
            return null;
        }

        public static string FileOf(string name) => Path.Combine(Dir, name);

        private static string Sha(string path)
        {
            try
            {
                using (var sha = SHA256.Create())
                using (var fs = File.OpenRead(path))
                {
                    var h = sha.ComputeHash(fs);
                    var sb = new StringBuilder(h.Length * 2);
                    foreach (var b in h) sb.Append(b.ToString("x2"));
                    return sb.ToString();
                }
            }
            catch { return ""; }
        }

        private static JsonObject ReadManifest()
        {
            try
            {
                var p = Path.Combine(Dir, "manifest.json");
                if (File.Exists(p)) return JsonNode.Parse(File.ReadAllText(p)) as JsonObject ?? new JsonObject();
            }
            catch { }
            return new JsonObject();
        }

        private static void WriteManifest(JsonObject m)
        {
            try
            {
                Directory.CreateDirectory(Dir);
                File.WriteAllText(Path.Combine(Dir, "manifest.json"), m.ToJsonString());
            }
            catch (Exception e) { Log.Write("baseline manifest write failed: " + e.Message); }
        }

        private static void Record(string name, string source)
        {
            var m = ReadManifest();
            var f = FileOf(name);
            m[name] = new JsonObject
            {
                ["source"] = source ?? "",
                ["capturedAtUtc"] = DateTime.UtcNow.ToString("yyyy-MM-ddTHH:mm:ssZ"),
                ["size"] = File.Exists(f) ? new FileInfo(f).Length : 0,
                ["sha256"] = File.Exists(f) ? Sha(f) : ""
            };
            WriteManifest(m);
        }

        private static void Capture(string name, string from)
        {
            try
            {
                if (string.IsNullOrEmpty(from) || !File.Exists(from)) return;
                Directory.CreateDirectory(Dir);
                var dst = FileOf(name);
                if (File.Exists(dst)) return;
                File.Copy(from, dst, true);
                Record(name, from);
                Log.Write("baseline captured: " + name + " <- " + from);
            }
            catch (Exception e) { Log.Write("baseline capture failed: " + e.Message); }
        }

        /// <summary>启动器将要改 target 之前调用：还没有基准时，把当前（还没被改过的）文件存成基准。</summary>
        public static void EnsureFor(string target)
        {
            try
            {
                if (string.IsNullOrEmpty(target) || !File.Exists(target)) return;
                var fn = Path.GetFileName(target);
                foreach (var name in Names)
                {
                    if (!string.Equals(fn, name, StringComparison.OrdinalIgnoreCase)) continue;
                    if (File.Exists(FileOf(name))) return;
                    var pick = PickBackup(name, target);
                    Capture(name, !string.IsNullOrEmpty(pick) ? pick : target);
                    return;
                }
            }
            catch { }
        }

        private static string ReadAll(string p)
        {
            try { return File.ReadAllText(p); } catch { return ""; }
        }

        /// <summary>
        /// 补齐基准：对已经改过、没赶上「首次改动前」快照的老安装，从备份仓里挑最接近原版的那份。
        /// 规则：segatools.ini 取最早的 .bak；start.bat 取第一份不带 DISP_W 的 .bak-display；
        /// chusanApp.exe 取 .bak_chunipatch（打补丁前留的原版）。都找不到才拿当前文件兜底。
        /// </summary>
        /// 从备份仓里挑最接近"原版"的那一份；找不到返回 null。
        private static string PickBackup(string name, string target)
        {
            try
            {
                if (string.IsNullOrEmpty(target)) return null;
                if (name == "segatools.ini")
                {
                    var list = BackupStore.List(target, ".bak");
                    var exact = list.Where(f => f.Name.EndsWith(".bak", StringComparison.OrdinalIgnoreCase))
                                    .OrderBy(f => f.LastWriteTimeUtc).ToList();
                    return exact.Count > 0 ? exact[0].FullName : null;
                }
                if (name == "start.bat")
                {
                    var list = BackupStore.List(target, ".bak-display");
                    var pristine = list.Where(f => !ReadAll(f.FullName).Contains("DISP_W"))
                                       .OrderBy(f => f.LastWriteTimeUtc).ToList();
                    return pristine.Count > 0 ? pristine[0].FullName : null;
                }
                if (name == "chusanApp.exe")
                    return BackupStore.Existing(target, ".bak_chunipatch");
            }
            catch { }
            return null;
        }

        public static void EnsureAll()
        {
            foreach (var name in Names)
            {
                var target = TargetOf(name);
                var f = FileOf(name);
                string pick = PickBackup(name, target);
                if (!File.Exists(f))
                {
                    if (!string.IsNullOrEmpty(pick)) Capture(name, pick);
                    else if (!string.IsNullOrEmpty(target)) EnsureFor(target);
                    continue;
                }
                // 基准已经在了，但如果它是从"当前文件"抓的（说明抓的时候文件可能已经被改过），
                // 而备份仓里还有更像原版的（例如不带 DISP 段的 start.bat），就换成备份仓那份。
                try
                {
                    var m = ReadManifest();
                    var src = m[name]?["source"]?.ToString() ?? "";
                    if (!string.IsNullOrEmpty(pick) && src.Equals(target ?? "", StringComparison.OrdinalIgnoreCase))
                    {
                        File.Copy(pick, f, true);
                        Record(name, pick);
                        Log.Write("baseline upgraded from backup: " + name + " <- " + pick);
                    }
                }
                catch { }
            }
        }

        public static JsonObject Info()
        {
            var m = ReadManifest();
            var items = new JsonArray();
            foreach (var name in Names)
            {
                var f = FileOf(name);
                var target = TargetOf(name);
                var meta = m[name] as JsonObject;
                var src = meta?["source"]?.ToString() ?? "";
                items.Add(new JsonObject
                {
                    ["name"] = name,
                    ["exists"] = File.Exists(f),
                    ["size"] = File.Exists(f) ? new FileInfo(f).Length : 0,
                    ["sha256"] = File.Exists(f) ? Sha(f) : "",
                    ["capturedAtUtc"] = meta?["capturedAtUtc"]?.ToString() ?? "",
                    ["source"] = src,
                    // 来源是备份仓里的某份 → 说明是从老备份补出来的基准，不是首次改动前抓的
                    ["fromBackup"] = !string.IsNullOrEmpty(src) && src.IndexOf("\\backups\\", StringComparison.OrdinalIgnoreCase) >= 0,
                    ["target"] = target ?? "",
                    ["targetExists"] = !string.IsNullOrEmpty(target) && File.Exists(target),
                    ["targetSize"] = (!string.IsNullOrEmpty(target) && File.Exists(target)) ? new FileInfo(target).Length : 0
                });
            }
            return new JsonObject
            {
                ["ok"] = true,
                ["dir"] = Dir,
                ["items"] = items
            };
        }

        /// <summary>用基准覆盖回游戏目录；覆盖前先把现场留一份备份（.bak-before-restore-时间戳）。</summary>
        public static bool Restore(string name, out string error)
        {
            error = null;
            try
            {
                var src = FileOf(name);
                if (!File.Exists(src)) { error = "还没有「" + name + "」的原版基准"; return false; }
                var target = TargetOf(name);
                if (string.IsNullOrEmpty(target)) { error = "没找到游戏目录里的 " + name; return false; }
                Directory.CreateDirectory(Path.GetDirectoryName(target));
                if (File.Exists(target))
                {
                    try { BackupStore.Make(target, ".bak-before-restore-" + DateTime.Now.ToString("yyyyMMdd-HHmmss")); } catch { }
                }
                File.Copy(src, target, true);
                try { GameDir.Note(target, "restore baseline " + name); } catch { }
                Log.Write("baseline restored: " + name + " -> " + target);
                return true;
            }
            catch (Exception e)
            {
                error = e.Message;
                return false;
            }
        }
    }
}