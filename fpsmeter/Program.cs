using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Globalization;
using System.IO;
using System.Text;
using System.Threading;
using System.Windows.Forms;

namespace StreamKit.FpsMeter
{
    internal static class Program
    {
        [STAThread]
        private static void Main(string[] args)
        {
            try { Application.SetHighDpiMode(HighDpiMode.SystemAware); } catch { }
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            bool demo = Array.IndexOf(args ?? new string[0], "--demo") >= 0;
            Application.Run(new MeterForm(demo));
        }
    }

    internal sealed class Frame
    {
        public double T;
        public double Ms;
        public double Gpu;
    }

    internal sealed class MeterForm : Form
    {
        private const string GameExe = "chusanApp.exe";
        private const int W = 372, H = 134;
        private const int SparkN = 150;

        private readonly object _lock = new object();
        private readonly List<Frame> _frames = new List<Frame>();
        private readonly List<double> _spark = new List<double>();
        private double _lastT;
        private long _lastArrivalTick;
        private long _total;

        private Process _pm;
        private volatile bool _hasCols;
        private int _iT = -1, _iPres = -1, _iDisp = -1, _iGpu = -1;
        private volatile string _state = "wait";   // wait | starting | live | error
        private volatile string _errText = "";
        private string _logDir;
        private DateTime _logStamp;
        private double _lastSummaryT = double.MinValue;
        private StreamWriter _rawLog, _sumLog;
        private readonly StringBuilder _errBuf = new StringBuilder();
        private int _lastStartTick;
        private readonly System.Windows.Forms.Timer _timer = new System.Windows.Forms.Timer();

        private readonly bool _demo;
        private float _scale = 1f;

        public MeterForm(bool demo = false)
        {
            _demo = demo;
            Text = "CSK 帧率指示器";
            AutoScaleMode = AutoScaleMode.None;
            FormBorderStyle = FormBorderStyle.None;
            StartPosition = FormStartPosition.Manual;
            TopMost = true;
            ShowInTaskbar = false;
            BackColor = Color.FromArgb(16, 18, 22);
            DoubleBuffered = true;
            SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true);
            try { using (var gg = CreateGraphics()) _scale = gg.DpiX / 96f; } catch { _scale = 1f; }
            if (_scale < 1f) _scale = 1f;
            ClientSize = new Size((int)Math.Round(W * _scale), (int)Math.Round(H * _scale));
            ResetPos();

            var menu = new ContextMenuStrip();
            menu.Items.Add("重置位置（右上角）", null, (s, e) => ResetPos());
            menu.Items.Add("打开日志目录", null, (s, e) => OpenLogDir());
            menu.Items.Add(new ToolStripSeparator());
            menu.Items.Add("退出", null, (s, e) => Close());
            ContextMenuStrip = menu;

            _timer.Interval = 250;
            _timer.Tick += (s, e) => Invalidate();
            _timer.Start();
        }

        protected override void OnLoad(EventArgs e)
        {
            base.OnLoad(e);
            try { using (var gp = Round(new Rectangle(0, 0, Width, Height), (int)(12 * _scale))) Region = new Region(gp); } catch { }
            if (_demo) { _state = "live"; var dt = new Thread(DemoLoop) { IsBackground = true }; dt.Start(); return; }
            var th = new Thread(WatchLoop) { IsBackground = true, Name = "csk-fps-watch" };
            th.Start();
        }

        protected override void OnFormClosing(FormClosingEventArgs e)
        {
            try { _timer.Stop(); } catch { }
            try { if (_pm != null && !_pm.HasExited) _pm.Kill(); } catch { }
            try { _rawLog?.Flush(); _rawLog?.Dispose(); _rawLog = null; } catch { }
            try { _sumLog?.Flush(); _sumLog?.Dispose(); _sumLog = null; } catch { }
            base.OnFormClosing(e);
        }

        private void ResetPos()
        {
            var wa = Screen.PrimaryScreen.WorkingArea;
            Location = new Point(wa.Right - Width - 24, wa.Top + 24);
        }

        private void OpenLogDir()
        {
            try
            {
                if (!string.IsNullOrEmpty(_logDir) && Directory.Exists(_logDir))
                    Process.Start(new ProcessStartInfo("explorer.exe", "\"" + _logDir + "\"") { UseShellExecute = true });
            }
            catch { }
        }

        // ---------- 拖动窗口 ----------
        [System.Runtime.InteropServices.DllImport("user32.dll")]
        private static extern bool ReleaseCapture();
        [System.Runtime.InteropServices.DllImport("user32.dll")]
        private static extern IntPtr SendMessage(IntPtr hWnd, int msg, IntPtr wParam, IntPtr lParam);

        protected override void OnMouseDown(MouseEventArgs e)
        {
            base.OnMouseDown(e);
            if (e.Button == MouseButtons.Left)
            {
                ReleaseCapture();
                SendMessage(Handle, 0xA1, (IntPtr)2, IntPtr.Zero);
            }
        }

        // ---------- PresentMon 生命周期 ----------
        private static string FindPresentMon()
        {
            string dir = AppContext.BaseDirectory;
            var cands = new List<string> {
                Path.Combine(dir, "PresentMon-2.6.1-x64.exe"),
                Path.Combine(dir, "tools", "presentmon", "PresentMon-2.6.1-x64.exe"),
                Path.Combine(dir, "..", "tools", "presentmon", "PresentMon-2.6.1-x64.exe"),
            };
            foreach (var c in cands)
            {
                try { if (File.Exists(c)) return Path.GetFullPath(c); } catch { }
            }
            return null;
        }

        private static bool GameRunning()
        {
            try
            {
                var ps = Process.GetProcessesByName("chusanApp");
                bool any = ps.Length > 0;
                foreach (var p in ps) { try { p.Dispose(); } catch { } }
                return any;
            }
            catch { return false; }
        }

        // 演示模式：模拟 120Hz + 偶发卡顿，用来看界面/验证统计（不发真实 ETW）
        private void DemoLoop()
        {
            var sw = Stopwatch.StartNew();
            var rnd = new Random(11);
            double t = 0;
            int n = 0;
            while (!IsDisposed)
            {
                n++;
                double ms = 8.33 + (rnd.NextDouble() - 0.5) * 0.8;
                if (n % 110 == 0) ms += 9 + rnd.NextDouble() * 24;          // 偶发卡顿
                if (n % 37 == 0) ms += 1.5 + rnd.NextDouble() * 3;
                Thread.Sleep((int)Math.Round(ms));
                double elapsed = sw.Elapsed.TotalSeconds;
                double dtMs = (elapsed - t) * 1000.0;
                t = elapsed;
                if (dtMs <= 0 || dtMs > 5000) continue;
                // 模拟 GPU 活跃时间：平时 1-2ms，隔几帧冲一下 7-9ms（特效重帧）
                double gpu = 0.8 + rnd.NextDouble() * 1.4;
                if (n % 9 == 0) gpu = 6.5 + rnd.NextDouble() * 3.0;
                AddFrame(t, dtMs, gpu);
                WriteSummary(t);
            }
        }

        private void AddFrame(double t, double ms, double gpu = 0)
        {
            lock (_lock)
            {
                _frames.Add(new Frame { T = t, Ms = ms, Gpu = gpu });
                _spark.Add(ms);
                if (_spark.Count > SparkN) _spark.RemoveAt(0);
                _lastT = t;
                _lastArrivalTick = Environment.TickCount;
                _total++;
                while (_frames.Count > 0 && _frames[0].T < t - 12) _frames.RemoveAt(0);
            }
            _state = "live";
        }

        private void WatchLoop()
        {
            while (!IsDisposed)
            {
                try
                {
                    bool alive = _pm != null && !_pm.HasExited;
                    if (!alive)
                    {
                        if (GameRunning())
                        {
                            if (_state == "error" && Environment.TickCount - _lastStartTick < 4000) { }
                            else StartPresentMon();
                        }
                        else if (_state != "wait")
                        {
                            _state = "wait";
                        }
                    }
                }
                catch { }
                Thread.Sleep(500);
            }
        }

        private void StartPresentMon()
        {
            var exe = FindPresentMon();
            if (exe == null) { _state = "error"; _errText = "找不到 PresentMon-2.6.1-x64.exe（应与本程序同目录）"; return; }
            _lastStartTick = Environment.TickCount;
            lock (_lock)
            {
                _frames.Clear(); _spark.Clear(); _hasCols = false; _lastT = 0; _total = 0; _lastSummaryT = double.MinValue;
            }
            _iT = _iPres = _iDisp = _iGpu = -1;
            _state = "starting"; _errText = "";
            lock (_errBuf) _errBuf.Clear();
            OpenLogFiles();
            var psi = new ProcessStartInfo
            {
                FileName = exe,
                Arguments = "--process_name " + GameExe + " --output_stdout --no_console_stats --v1_metrics --stop_existing_session --session_name CSKFpsMeter --terminate_on_proc_exit",
                UseShellExecute = false,
                CreateNoWindow = true,
                RedirectStandardOutput = true,
                RedirectStandardError = true,
            };
            var p = new Process { StartInfo = psi };
            p.OutputDataReceived += (s, e) => { if (e.Data != null) OnLine(e.Data); };
            p.ErrorDataReceived += (s, e) =>
            {
                if (e.Data == null) return;
                lock (_errBuf)
                {
                    _errBuf.AppendLine(e.Data);
                    if (_errBuf.Length > 800) _errBuf.Remove(0, _errBuf.Length - 800);
                }
            };
            p.Exited += (s, e) =>
            {
                try
                {
                    string err;
                    lock (_errBuf) err = _errBuf.ToString().Trim();
                    if (!string.IsNullOrEmpty(err))
                    {
                        // 只在游戏还在跑（说明不是正常退出）时把错误留下
                        if (GameRunning()) { _state = "error"; _errText = FirstLine(err); }
                    }
                }
                catch { }
            };
            try
            {
                p.Start();
                p.BeginOutputReadLine();
                p.BeginErrorReadLine();
                _pm = p;
            }
            catch (Exception ex)
            {
                _state = "error"; _errText = "启动 PresentMon 失败：" + ex.Message;
            }
        }

        private static string FirstLine(string s)
        {
            int i = s.IndexOf('\n');
            string line = i >= 0 ? s.Substring(0, i) : s;
            line = line.Trim();
            return line.Length > 90 ? line.Substring(0, 90) + "…" : line;
        }

        private void OpenLogFiles()
        {
            try
            {
                string dir = AppContext.BaseDirectory;
                _logDir = Path.Combine(dir, "data", "logs");
                try { Directory.CreateDirectory(_logDir); }
                catch { _logDir = Path.Combine(dir, "fps-logs"); Directory.CreateDirectory(_logDir); }
                _logStamp = DateTime.Now;
                try { _rawLog?.Dispose(); } catch { }
                try { _sumLog?.Dispose(); } catch { }
                string stamp = _logStamp.ToString("yyyyMMdd-HHmmss");
                _rawLog = new StreamWriter(Path.Combine(_logDir, "fps-" + stamp + ".csv"), false, new UTF8Encoding(false)) { AutoFlush = true };
                _sumLog = new StreamWriter(Path.Combine(_logDir, "fps-summary-" + stamp + ".csv"), false, new UTF8Encoding(false)) { AutoFlush = true };
                _sumLog.WriteLine("time_seconds,fps,low1_fps,worst_ms,frames_in_5s,gpu_now_ms,gpu_peak_ms");
            }
            catch { _rawLog = null; _sumLog = null; }
        }

        // ---------- CSV 解析 ----------
        private static List<string> SplitCsv(string s)
        {
            var res = new List<string>();
            var sb = new StringBuilder();
            bool q = false;
            foreach (char ch in s)
            {
                if (ch == '"') { q = !q; continue; }
                if (ch == ',' && !q) { res.Add(sb.ToString()); sb.Clear(); continue; }
                sb.Append(ch);
            }
            res.Add(sb.ToString());
            return res;
        }

        private static double Num(string s)
        {
            double v;
            double.TryParse(s, NumberStyles.Float, CultureInfo.InvariantCulture, out v);
            return v;
        }

        private void ParseHeader(string[] cols)
        {
            int it = -1, ip = -1, id = -1, ig = -1;
            for (int i = 0; i < cols.Length; i++)
            {
                string c = cols[i].Trim().Trim('"').ToLowerInvariant();
                if (c == "timeinseconds") it = i;
                else if (c == "msbetweenpresents") ip = i;
                else if (c == "msbetweendisplaychange") id = i;   // 之前笔误写成 before，导致一直用 pres 间隔
                else if (c == "msgpuactive") ig = i;               // GPU 活跃时间（每帧）
            }
            if (it < 0) { _state = "error"; _errText = "没认出 PresentMon 表头（第一列=" + (cols.Length > 0 ? cols[0].Trim().Trim('"') : "") + "）"; return; }
            _iT = it; _iPres = ip; _iDisp = id; _iGpu = ig;
            _hasCols = true;
        }

        private void OnLine(string line)
        {
            if (line == null) return;
            if (!_hasCols)
            {
                if (line.IndexOf("Application", StringComparison.OrdinalIgnoreCase) >= 0 && line.Contains(","))
                {
                    var hc = SplitCsv(line).ToArray();
                    if (hc.Length >= 2 && hc[1].Trim().Trim('"').Equals("ProcessID", StringComparison.OrdinalIgnoreCase))
                        ParseHeader(hc);
                }
                return;
            }
            try { if (_rawLog != null) _rawLog.WriteLine(line); } catch { }
            var p = SplitCsv(line);
            if (p.Count <= _iT || _iT < 0) return;
            double t = Num(p[_iT]);
            double pres = (_iPres >= 0 && p.Count > _iPres) ? Num(p[_iPres]) : 0;
            double disp = (_iDisp >= 0 && p.Count > _iDisp) ? Num(p[_iDisp]) : 0;
            double ms = disp > 0 ? disp : pres;
            if (!(ms > 0) || ms > 5000) return;
            double gpu = (_iGpu >= 0 && p.Count > _iGpu) ? Num(p[_iGpu]) : 0;
            if (gpu < 0) gpu = 0;
            AddFrame(t, ms, gpu);
            WriteSummary(t);
        }

        private struct Stats
        {
            public bool ok;
            public double fps, low1, worst;
            public double gpuNow, gpuPeak;
            public bool hasGpu;
            public int n;
        }

        private Stats Compute()
        {
            var s = new Stats();
            lock (_lock)
            {
                if (_frames.Count == 0 || _lastT <= 0) return s;
                if (Environment.TickCount - _lastArrivalTick > 1500) return s;   // 没新帧了（暂停/加载中）
                double t1 = _lastT;
                int n1 = 0;
                var ms = new List<double>();
                double gpuPeak = 0, gpuLast = 0;
                bool anyGpu = false;
                foreach (var f in _frames)
                {
                    if (f.T >= t1 - 1.0) n1++;
                    if (f.T >= t1 - 5.0)
                    {
                        ms.Add(f.Ms);
                        if (f.Gpu > 0) anyGpu = true;
                        if (f.Gpu > gpuPeak) gpuPeak = f.Gpu;
                    }
                }
                if (ms.Count == 0) return s;
                for (int i = _frames.Count - 1; i >= 0; i--) { if (_frames[i].Gpu > 0) { gpuLast = _frames[i].Gpu; break; } }
                s.hasGpu = anyGpu;
                s.gpuNow = gpuLast;
                s.gpuPeak = gpuPeak;
                s.fps = n1;
                ms.Sort((a, b) => b.CompareTo(a));
                int k = Math.Max(1, (int)Math.Round(ms.Count * 0.01));
                double sum = 0;
                for (int i = 0; i < k; i++) sum += ms[i];
                s.low1 = 1000.0 / (sum / k);
                s.worst = ms[0];
                s.n = ms.Count;
                s.ok = true;
            }
            return s;
        }

        private void WriteSummary(double t)
        {
            if (_sumLog == null) return;
            if (_lastSummaryT > double.MinValue && t - _lastSummaryT < 1.0) return;
            if (_lastSummaryT == double.MinValue) _lastSummaryT = t;
            if (t - _lastSummaryT < 1.0) return;
            _lastSummaryT = t;
            var s = Compute();
            if (!s.ok) return;
            try
            {
                _sumLog.WriteLine(string.Format(CultureInfo.InvariantCulture, "{0:F2},{1},{2:F1},{3:F2},{4},{5:F2},{6:F2}",
                    t, (int)Math.Round(s.fps), s.low1, s.worst, s.n, s.gpuNow, s.gpuPeak));
            }
            catch { }
        }

        // ---------- 绘制 ----------
        private static GraphicsPath Round(Rectangle r, int rad)
        {
            var p = new GraphicsPath();
            int d = rad * 2;
            p.AddArc(r.X, r.Y, d, d, 180, 90);
            p.AddArc(r.Right - d, r.Y, d, d, 270, 90);
            p.AddArc(r.Right - d, r.Bottom - d, d, d, 0, 90);
            p.AddArc(r.X, r.Bottom - d, d, d, 90, 90);
            p.CloseFigure();
            return p;
        }

        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics;
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.Clear(Color.FromArgb(16, 18, 22));
            float s = _scale;
            Func<int, int> S = v => (int)Math.Round(v * s);
            using (var pen = new Pen(Color.FromArgb(52, 62, 78), 1f))
            using (var path = Round(new Rectangle(0, 0, Width - 1, Height - 1), S(12)))
                g.DrawPath(pen, path);

            using (var fBig = new Font("Segoe UI", 22f, FontStyle.Bold))
            using (var fLbl = new Font("Microsoft YaHei UI", 8f, FontStyle.Regular))
            using (var fVal = new Font("Segoe UI", 13f, FontStyle.Bold))
            using (var fTiny = new Font("Microsoft YaHei UI", 7.5f, FontStyle.Regular))
            {
                string state = _state;
                if (state == "wait" || state == "starting")
                {
                    TextRenderer.DrawText(g, state == "wait" ? "等待 chusanApp.exe …" : "正在启动 PresentMon …", fVal,
                        new Point(S(16), S(34)), Color.FromArgb(200, 210, 225), TextFormatFlags.NoPadding);
                    TextRenderer.DrawText(g, state == "wait" ? "启动游戏后自动开始统计帧率 · 右键菜单" : "", fTiny,
                        new Point(S(18), S(72)), Color.FromArgb(130, 140, 155), TextFormatFlags.NoPadding);
                    return;
                }
                if (state == "error")
                {
                    TextRenderer.DrawText(g, "PresentMon 出错", fVal, new Point(S(16), S(22)), Color.FromArgb(255, 110, 110), TextFormatFlags.NoPadding);
                    TextRenderer.DrawText(g, _errText ?? "", fTiny, new Rectangle(S(16), S(56), S(W - 32), S(60)), Color.FromArgb(230, 170, 170), TextFormatFlags.NoPadding | TextFormatFlags.WordBreak);
                    return;
                }

                var st = Compute();
                var white = Color.FromArgb(242, 246, 252);
                var dim = Color.FromArgb(140, 150, 168);

                string fpsTxt = st.ok ? ((int)Math.Round(st.fps)).ToString(CultureInfo.InvariantCulture) : "—";
                var fpsSize = TextRenderer.MeasureText(g, fpsTxt, fBig, new Size(S(300), S(60)), TextFormatFlags.NoPadding);
                var fpsColor = !st.ok ? dim : (st.fps >= 100 ? white : (st.fps >= 50 ? Color.FromArgb(255, 212, 0) : Color.FromArgb(255, 96, 96)));
                TextRenderer.DrawText(g, fpsTxt, fBig, new Point(S(14), S(4)), fpsColor, TextFormatFlags.NoPadding);
                TextRenderer.DrawText(g, "FPS", fLbl, new Point(S(14) + fpsSize.Width + S(6), S(30)), dim, TextFormatFlags.NoPadding);

                int x2 = S(150);
                TextRenderer.DrawText(g, "1% 低帧", fLbl, new Point(x2, S(10)), dim, TextFormatFlags.NoPadding);
                string lowTxt = st.ok ? ((int)Math.Round(st.low1)).ToString(CultureInfo.InvariantCulture) : "—";
                TextRenderer.DrawText(g, lowTxt, fVal, new Point(x2, S(27)), st.ok && st.low1 < 60 ? Color.FromArgb(255, 110, 110) : white, TextFormatFlags.NoPadding);

                int x3 = S(262);
                TextRenderer.DrawText(g, "最差帧", fLbl, new Point(x3, S(10)), dim, TextFormatFlags.NoPadding);
                string worstTxt = st.ok ? st.worst.ToString("0.0", CultureInfo.InvariantCulture) + " ms" : "—";
                TextRenderer.DrawText(g, worstTxt, fVal, new Point(x3, S(27)), st.ok && st.worst > 20 ? Color.FromArgb(255, 110, 110) : white, TextFormatFlags.NoPadding);

                // GPU 活跃时间（msGPUActive）：当前帧 + 最近 5 秒峰值
                string gpuTxt;
                if (st.hasGpu) gpuTxt = "GPU 活跃 " + st.gpuNow.ToString("0.0", CultureInfo.InvariantCulture) + " ms · 5s 峰值 " + st.gpuPeak.ToString("0.0", CultureInfo.InvariantCulture) + " ms";
                else gpuTxt = "GPU 活跃 —（PresentMon 没给这列）";
                TextRenderer.DrawText(g, gpuTxt, fTiny, new Point(S(14), S(47)), st.hasGpu && st.gpuPeak > 7.5 ? Color.FromArgb(255, 196, 0) : dim, TextFormatFlags.NoPadding);

                var rect = new Rectangle(S(12), S(62), S(W - 24), S(42));
                using (var bg = new SolidBrush(Color.FromArgb(9, 11, 14)))
                    g.FillRectangle(bg, rect);
                double[] spark;
                lock (_lock) spark = _spark.ToArray();
                if (spark.Length > 0)
                {
                    var sorted = (double[])spark.Clone();
                    Array.Sort(sorted);
                    double baseMs = sorted[sorted.Length / 2];
                    if (baseMs <= 0) baseMs = 8.33;
                    double topMs = Math.Max(baseMs * 2.5, sorted[sorted.Length - 1]);
                    if (topMs <= 0) topMs = 33;
                    int n = spark.Length;
                    float bw = (float)rect.Width / SparkN;
                    for (int i = 0; i < n; i++)
                    {
                        double ms = spark[i];
                        float h = (float)Math.Min(1.0, ms / topMs) * rect.Height;
                        if (h < 1) h = 1;
                        Color c = ms <= baseMs * 1.35 ? Color.FromArgb(61, 220, 132) : (ms <= baseMs * 2.2 ? Color.FromArgb(255, 212, 0) : Color.FromArgb(255, 86, 86));
                        int bx = (int)(rect.X + (SparkN - n + i) * bw);
                        using (var br = new SolidBrush(c))
                            g.FillRectangle(br, bx, rect.Bottom - h, (float)Math.Max(1.0, bw - 0.6), h);
                    }
                    using (var penBase = new Pen(Color.FromArgb(70, 80, 100), 1f))
                    {
                        float y = rect.Bottom - (float)Math.Min(1.0, baseMs / topMs) * rect.Height;
                        g.DrawLine(penBase, rect.Left, y, rect.Right, y);
                    }
                }
                TextRenderer.DrawText(g, "帧时间（最近 " + SparkN + " 帧）", fTiny, new Point(S(14), S(110)), dim, TextFormatFlags.NoPadding);
                string right = "共 " + _total.ToString("N0", CultureInfo.InvariantCulture) + " 帧";
                var rs = TextRenderer.MeasureText(g, right, fTiny, new Size(S(200), S(20)), TextFormatFlags.NoPadding);
                TextRenderer.DrawText(g, right, fTiny, new Point(Width - rs.Width - S(14), S(110)), dim, TextFormatFlags.NoPadding);
            }
        }
    }
}
