using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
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

        // MATE：打歌隐藏包含底座的父节点，公共界面只隐藏本体引用，保留地图气泡。
        internal sealed record AvatarResource(string RelativePath, int Size, int Offset, string VisibleHash, string HiddenHash);
        internal static readonly AvatarResource PlayingAvatar = new(
            @"surfboard\play\musicInfoChara\CHU_UI_Playing_01_v10.srd", 873967, 0x25A,
            "3424BB064D5FD1F175EAD57803DE2A10533E03F27FDBC1EEF35630989BDE3935",
            "319CA95A1E70352AD7A67D9E67E2D4D83EAC3AD361A1DCFB09AC4A5D84A9AF8E");
        internal static readonly AvatarResource CommonAvatar = new(
            @"surfboard\common\commonAvatar\CHU_UI_Common_Avatar_Position_00.srd", 858531, 0x408,
            "05B3171B4AE493B2869D786FCC273608D57D9C58BF48C6BC4D3427A8B674145D",
            "4E5983A3F1DBAA48CF3F53A88FCD6F6D74C1349AC22596DEE44989934E78942B");

        private static bool AvatarHidden(FileStream file, AvatarResource avatar)
        {
            if (file.Length == avatar.Size)
            {
                file.Position = 0;
                using var sha = SHA256.Create();
                var hash = Convert.ToHexString(sha.ComputeHash(file));
                if (hash == avatar.HiddenHash) return true;
                if (hash == avatar.VisibleHash) return false;
            }
            throw new InvalidDataException("企鹅资源版本不匹配或已被其他工具修改");
        }

        private static JsonObject AvatarStatus(string data, AvatarResource avatar)
        {
            try
            {
                using var file = File.OpenRead(Path.Combine(data, avatar.RelativePath));
                if (file.Length != avatar.Size && file.Length < 1024 * 1024)
                {
                    using var sha = SHA256.Create();
                    var hash = Convert.ToHexString(sha.ComputeHash(file));
                    if (avatar == PlayingAvatar && hash == "216BDD14C0542AF9DCB4F61BEE5FEED93927CB8C5597680CDACFD61F380B6D67")
                        return new JsonObject { ["native"] = "live" };
                    if (avatar == CommonAvatar && hash == "B726C4B7E1917888BD781D0D24E7FDD8316430C9525E1E40A0E9D178F96D86D9")
                        return new JsonObject { ["native"] = "public" };
                    if ((avatar == CommonAvatar && hash == "8DCFA1B899EA48101B39ECC8DCF012273CAB52AEF202FD6AB9EBECDB91F932A5") ||
                        (avatar == PlayingAvatar && hash == "23B6A1C5E7DDB95786EAF2AEBD48B8EC9BBC9E25EC739C40D2D377A2F1E4F345"))
                        return new JsonObject { ["native"] = "hd" };
                }
                return new JsonObject { ["hidden"] = AvatarHidden(file, avatar) };
            }
            catch (FileNotFoundException) { return new JsonObject { ["error"] = "未找到 " + Path.GetFileName(avatar.RelativePath) }; }
            catch (DirectoryNotFoundException) { return new JsonObject { ["error"] = "未找到企鹅资源目录" }; }
            catch (Exception e) { return new JsonObject { ["error"] = e.Message }; }
        }

        public static void SetAvatarHidden(AvatarResource avatar, bool hidden)
        {
            var data = DataDir ?? throw new InvalidOperationException("请先选择游戏目录");
            using var file = File.Open(Path.Combine(data, avatar.RelativePath), FileMode.Open, FileAccess.ReadWrite, FileShare.None);
            var original = AvatarHidden(file, avatar);
            if (original == hidden) return;
            void WriteVisibility(bool hide)
            {
                file.Position = avatar.Offset;
                file.WriteByte((byte)(hide ? 0 : 1));
                file.Flush(true);
            }
            try
            {
                WriteVisibility(hidden);
                if (AvatarHidden(file, avatar) != hidden) throw new IOException("企鹅显示状态校验失败");
            }
            catch
            {
                WriteVisibility(original);
                throw;
            }
        }

        private static readonly object SkinLock = new();
        private static string CanonicalSkinName(string skin) => skin switch
        {
            "act01" => "Priestess01", "act02" => "Priestess02",
            "act03" => "Priestess03", "act04" => "Priestess04",
            "act05" => "amiya01", "act06" => "amiya02", _ => skin
        };
        internal static JsonObject NativeSkin(string skin = null, int beats = 0)
        {
            lock (SkinLock)
            {
                var root = GameRoot ?? throw new InvalidOperationException("请先选择游戏目录");
                var packaged = Path.Combine(Paths.ExeDir, "native-mascot");
                var dir = File.Exists(Path.Combine(packaged, "live.ini")) ? packaged
                    : Path.GetFullPath(Path.Combine(root, "..", "AvatarBackup", "Native-act05-v4"));
                var ini = Path.Combine(dir, "live.ini");
                var packs = Path.Combine(dir, "skins");
                if (!File.Exists(ini) || !Directory.Exists(packs)) throw new InvalidOperationException("尚未安装游戏内皮肤包");
                if (skin != null)
                {
                    skin = CanonicalSkinName(skin);
                    if (!System.Text.RegularExpressions.Regex.IsMatch(skin, @"\A[A-Za-z0-9_-]{1,48}\z") ||
                        !File.Exists(Path.Combine(packs, skin + ".csk")))
                        throw new InvalidOperationException("这张皮肤还没有对应的高清游戏素材");
                    if (beats < 0 || beats > 16) throw new InvalidOperationException("请填写 1 至 16 的整数拍数，或留空自动选择");
                    IniFile.Save(ini, new Dictionary<string,string> {
                        ["mascot.skin"] = skin, ["mascot.loop_beats"] = beats.ToString()
                    }, out _);
                }
                var values = IniFile.AllValues(ini);
                return new JsonObject { ["ok"] = true, ["skin"] = CanonicalSkinName(values.GetValueOrDefault("mascot.skin", "amiya01")),
                    ["beats"] = values.GetValueOrDefault("mascot.loop_beats", "0"),
                    ["package"] = dir };
            }
        }

        // 打歌时的 BPM/时钟测试条。只改游戏皮肤包 live.ini 的 [mascot] debug；
        // 插件每 750ms 热读一次，不需要重启游戏。条本身由插件限制为
        // “仅打歌流程且时间/谱面有效”时显示，结算和菜单自动回到自然循环。
        internal static JsonObject NativeReadout(bool? enabled = null)
        {
            lock (SkinLock)
            {
                var dir = NativePackageDir() ?? throw new InvalidOperationException("尚未安装游戏内皮肤包");
                var ini = Path.Combine(dir, "live.ini");
                if (!File.Exists(ini)) throw new InvalidOperationException("尚未安装游戏内皮肤包");
                if (enabled.HasValue)
                {
                    IniFile.Save(ini, new Dictionary<string, string> {
                        ["mascot.debug"] = enabled.Value ? "1" : "0"
                    }, out _);
                }
                var values = IniFile.AllValues(ini);
                var on = values.GetValueOrDefault("mascot.debug", "0").Trim() == "1";
                return new JsonObject { ["ok"] = true, ["enabled"] = on, ["package"] = dir };
            }
        }

        private static readonly string[] NativeResources =
        {
            @"data\surfboard\play\musicInfoChara\CHU_UI_Playing_01_v10.srd",
            @"data\surfboard\common\commonAvatar\CHU_UI_Common_Avatar_Position_00.srd",
            @"data\surfboard\texture\CHU_UI_CSK_Live_act05.dds",
            @"data\surfboard\texture\CHU_UI_CSK_5bc8dddd5190.dds"
        };
        private static readonly string[] NativeOriginals =
        {
            "CHU_UI_Playing_01_v10.srd",
            "CHU_UI_Common_Avatar_Position_00.srd"
        };

        private static string NativePackageDir()
        {
            var packaged = Path.Combine(Paths.ExeDir, "native-mascot");
            if (File.Exists(Path.Combine(packaged, "live.ini"))) return packaged;
            var root = GameRoot;
            if (string.IsNullOrEmpty(root)) return null;
            return Path.GetFullPath(Path.Combine(root, "..", "AvatarBackup", "Native-act05-v4"));
        }

        private static string NativeBackupDir(string root) => Path.Combine(root, "..", "AvatarBackup", "Native-Mascot");

        internal static JsonObject NativePatch(bool enable)
        {
            lock (SkinLock)
            {
                if (Paths.GameRunning) throw new InvalidOperationException("请先退出游戏再切换原生小人");
                var root = GameRoot ?? throw new InvalidOperationException("请先选择游戏目录");
                var pkg = NativePackageDir();
                if (pkg == null || !Directory.Exists(pkg)) throw new InvalidOperationException("启动器缺少原生小人资源包");
                var backup = NativeBackupDir(root);
                var resources = new[]
                {
                    (Rel: NativeResources[0], Source: Path.Combine(pkg, "CHU_UI_Playing_01_v10.srd"), Original: Path.Combine(backup, "CHU_UI_Playing_01_v10.srd.original")),
                    (Rel: NativeResources[1], Source: Path.Combine(pkg, "CHU_UI_Common_Avatar_Position_00.srd"), Original: Path.Combine(backup, "CHU_UI_Common_Avatar_Position_00.srd.original")),
                    (Rel: NativeResources[2], Source: Path.Combine(pkg, "texture", "CHU_UI_CSK_Live_act05.dds"), Original: (string)null),
                    (Rel: NativeResources[3], Source: Path.Combine(pkg, "texture", "CHU_UI_CSK_5bc8dddd5190.dds"), Original: (string)null)
                };
                foreach (var r in resources) if (!File.Exists(r.Source) && r.Original != null) throw new InvalidOperationException("资源包不完整：" + Path.GetFileName(r.Source));
                Directory.CreateDirectory(backup);
                if (enable)
                {
                    foreach (var r in resources)
                    {
                        var target = Path.Combine(root, r.Rel);
                        Directory.CreateDirectory(Path.GetDirectoryName(target));
                        var exists = File.Exists(target);
                        if (r.Original != null && !File.Exists(r.Original))
                        {
                            if (!exists) throw new InvalidOperationException("找不到原版资源：" + Path.GetFileName(target));
                            File.Copy(target, r.Original, false);
                        }
                        var source = r.Source;
                        if (File.Exists(target) && SameBytes(target, source)) continue;
                        File.Copy(source, target, true);
                        if (!File.Exists(target) || !SameBytes(target, source)) throw new IOException("资源写入校验失败：" + Path.GetFileName(target));
                    }
                }
                else
                {
                    foreach (var r in resources)
                    {
                        var target = Path.Combine(root, r.Rel);
                        if (r.Original != null)
                        {
                            if (!File.Exists(r.Original)) throw new InvalidOperationException("没有找到原版备份：" + Path.GetFileName(r.Original));
                            if (File.Exists(target) && SameBytes(target, r.Original)) continue;
                            File.Copy(r.Original, target, true);
                            if (!File.Exists(target) || !SameBytes(target, r.Original)) throw new IOException("资源还原校验失败：" + Path.GetFileName(target));
                        }
                        else if (File.Exists(target)) File.Delete(target);
                    }
                }
                var status = NativePatchStatus(root, pkg);
                status["ok"] = true;
                return status;
            }
        }

        internal static JsonObject NativePatchStatus(string root = null, string pkg = null)
        {
            root ??= GameRoot;
            pkg ??= NativePackageDir();
            if (string.IsNullOrEmpty(root) || string.IsNullOrEmpty(pkg)) return new JsonObject { ["available"] = false, ["enabled"] = false };
            var backup = NativeBackupDir(root);
            var srd0 = Path.Combine(pkg, "CHU_UI_Playing_01_v10.srd");
            var srd1 = Path.Combine(pkg, "CHU_UI_Common_Avatar_Position_00.srd");
            var active0 = File.Exists(srd0) && File.Exists(Path.Combine(root, NativeResources[0])) && SameBytes(Path.Combine(root, NativeResources[0]), srd0);
            var active1 = File.Exists(srd1) && File.Exists(Path.Combine(root, NativeResources[1])) && SameBytes(Path.Combine(root, NativeResources[1]), srd1);
            var original0 = File.Exists(Path.Combine(backup, "CHU_UI_Playing_01_v10.srd.original"));
            var original1 = File.Exists(Path.Combine(backup, "CHU_UI_Common_Avatar_Position_00.srd.original"));
            var available = File.Exists(srd0) && File.Exists(srd1);
            var enabled = active0 && active1;
            var partial = active0 != active1;
            return new JsonObject
            {
                ["available"] = available,
                ["enabled"] = enabled,
                ["partial"] = partial,
                ["backedUp"] = original0 && original1,
                ["package"] = pkg,
                ["message"] = !available ? "启动器没有内置原生小人补丁资源"
                    : enabled ? "生效中" : partial ? "补丁不完整，请重新启用或还原" : "未启用"
            };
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
                res["avatar"] = AvatarStatus(data, PlayingAvatar);
                res["commonAvatar"] = AvatarStatus(data, CommonAvatar);
                res["nativePatch"] = NativePatchStatus();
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
