#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""启动器运行时自检：真在浏览器里跑，断言而不是看图。

用法:  python check-live.py [端口]
依赖:  先起静态服务器  python serve.py 8899
"""
import json, subprocess, sys, time, urllib.request, base64, pathlib

PORT_WEB = next((a for a in sys.argv[1:] if not a.startswith("-")), "8899")
STRICT = "--strict" in sys.argv
CHROME = r"C:\Program Files\Google\Chrome\Application\chrome.exe"
DEVPORT = 9390
UDD = pathlib.Path(__file__).resolve().parent / ".cdp-profile"
OUT = pathlib.Path(__file__).resolve().parent.parent / ".design-audit" / "check"

PAGES = [
    (0, "pg-home",     "仪表盘"),
    (2, "pg-skin",     "皮肤"),
    (3, "pg-board",    "计分板"),
    (4, "pg-live",     "直播"),
    (5, "pg-mascot",   "小人"),
    (6, "pg-plugin",   "插件设置"),
    (7, "pg-profile",  "档案"),
    (1, "pg-settings", "游戏设置"),
]
SCROLL_OK = {"pg-board", "pg-mascot", "pg-profile", "pg-settings"}   # 内容多，允许滚动

# 版面度量：只读 DOM 计算值，不判红。判据见 design/DESIGN_CONTRACT.md §6
METRIC_JS = r'''
(function(){
  const sec=document.querySelector('#pages > section.on'); if(!sec) return 'null';
  const OK=[0,1,2,3,4,6,8,9,10,11,12,13,14,16,20,22,24,26,30,32,34,36,40];
  const PROPS=['paddingTop','paddingRight','paddingBottom','paddingLeft','marginTop','marginRight',
               'marginBottom','marginLeft','rowGap','columnGap','borderRadius','fontSize'];
  const nodes=[].slice.call(sec.querySelectorAll('*')).slice(0,700);
  let total=0, hit=0; const off={};
  for(const e of nodes){
    const cs=getComputedStyle(e);
    for(const p of PROPS){
      const v=cs[p]; if(!v || v.indexOf('px')<0) continue;
      const nums=v.match(/-?\d+(\.\d+)?/g)||[];
      for(const s of nums){
        const n=Math.round(parseFloat(s)*10)/10;
        if(!isFinite(n)) continue;
        total++;
        if(OK.indexOf(n)>=0) hit++; else off[n]=(off[n]||0)+1;
      }
    }
  }
  const cards=[].slice.call(sec.querySelectorAll('.card')).filter(function(c){return c.getBoundingClientRect().width>10;});
  const L={}, T={};
  for(const c of cards){ const r=c.getBoundingClientRect();
    const l=Math.round(r.left), t=Math.round(r.top);
    L[l]=(L[l]||0)+1; T[t]=(T[t]||0)+1; }
  const top=Object.keys(off).sort(function(a,b){return off[b]-off[a];}).slice(0,5)
            .map(function(k){return k+'px*'+off[k];});
  return JSON.stringify({
    scale: total?Math.round(1000*hit/total)/10:null,
    samples: total,
    cards: cards.length,
    edgesX: Object.keys(L).length,
    edgesY: Object.keys(T).length,
    offTop: top.join(' ')
  });
})()
'''

METRICS = []

results = []
def check(name, ok, detail=""):
    results.append((ok, name, detail))

def main():
    OUT.mkdir(parents=True, exist_ok=True)
    proc = subprocess.Popen([CHROME, "--headless=new", "--disable-gpu", "--no-sandbox",
                             "--remote-debugging-port=%d" % DEVPORT,
                             "--user-data-dir=" + str(UDD), "--window-size=1280,800", "about:blank"],
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    ws = None
    try:
        lst = None
        for _ in range(80):
            try:
                lst = json.load(urllib.request.urlopen("http://127.0.0.1:%d/json/list" % DEVPORT, timeout=1))
                if lst: break
            except Exception: time.sleep(0.25)
        page = [t for t in lst if t.get("type") == "page"][0]
        import websocket
        ws = websocket.create_connection(page["webSocketDebuggerUrl"], timeout=180)
        mid = [0]
        def cmd(m, p=None):
            mid[0] += 1; i = mid[0]
            ws.send(json.dumps({"id": i, "method": m, "params": p or {}}))
            while True:
                r = json.loads(ws.recv())
                if r.get("id") == i: return r
        def ev(expr):
            r = cmd("Runtime.evaluate", {"expression": expr, "returnByValue": True})
            try: return r["result"]["result"].get("value")
            except Exception: return None

        cmd("Runtime.enable"); cmd("Page.enable"); cmd("Network.enable")
        cmd("Network.setCacheDisabled", {"cacheDisabled": True})
        cmd("Emulation.setDeviceMetricsOverride",
            {"width": 1280, "height": 800, "deviceScaleFactor": 1, "mobile": False})
        cmd("Page.addScriptToEvaluateOnNewDocument",
            {"source": "window.__errs=[];window.onerror=function(m,s,l){window.__errs.push(String(m)+'@'+l);return false};"})
        # 清掉原型的状态记忆，保证断言从初始状态开始
        try:
            cmd("Storage.clearDataForOrigin", {"origin": "http://127.0.0.1:%s" % PORT_WEB,
                                               "storageTypes": "local_storage"})
        except Exception:
            pass
        cmd("Page.navigate", {"url": "http://127.0.0.1:%s/design/launcher.html?on&dm&v=%d" % (PORT_WEB, int(time.time()))})
        time.sleep(4)

        # 1. rail 顺序
        order = ev("JSON.stringify([].slice.call(document.querySelectorAll('.rail-item .lb')).map(e=>e.textContent))")
        exp = [p[2] for p in PAGES]
        check("rail 顺序", json.loads(order) == exp, str(order))

        # 2. 标题装饰小字
        deco = ev("document.querySelectorAll('#pages .card-h .tag').length")
        check("标题里没有 .tag 装饰", deco == 0, "剩余 %s 个" % deco)
        # .fname 只允许出现在「文件名 / 当前值」位置（Segatools / 显示模式 / 本体补丁）
        bad_fname = ev("""JSON.stringify([].slice.call(document.querySelectorAll('#pages .card-h .fname'))
            .map(function(e){return e.textContent.trim()})
            .filter(function(t){return /[\u4e00-\u9fa5]/.test(t)}))""")
        check(".fname 不写中文描述", json.loads(bad_fname) == [], str(bad_fname))

        # 3. 逐页：溢出 + 关键元素 + 截图
        key_el = {"pg-skin": ".skinprev", "pg-live": "#platTabs", "pg-plugin": "#pg-plugin .prow",
                  "pg-board": ".phcard", "pg-mascot": ".rail"}
        for idx, pid, label in PAGES:
            ev("(function(){var e=document.querySelector('.rail-item[data-p=\"%d\"]'); if(e) e.click();})()" % idx)
            time.sleep(1.1)
            got = ev("(function(){var s=document.querySelector('#pages > section.on'); return s?s.id:'';})()")
            check("%s 能打开" % label, got == pid, got)
            over = ev("(function(){var c=document.querySelector('.content'); return c?c.scrollHeight-c.clientHeight:-1;})()")
            if pid in SCROLL_OK:
                check("%s 可滚动" % label, isinstance(over, int) and over >= 0, "溢出 %s" % over)
            else:
                check("%s 不溢出" % label, over == 0, "溢出 %s" % over)
            k = key_el.get(pid)
            if k:
                check("%s 关键元素 %s" % (label, k), bool(ev("!!document.querySelector('%s')" % k)))

        # 4. 布局审计：横向溢出 / 文本被裁 / 越出卡片（白名单跳过轮播与装饰）
        AUDIT = r"""
(function(){
  const sec=document.querySelector('#pages > section.on'); if(!sec) return '[]';
  const SKIP=['ad-track','ad-slide','ad-ic','ad-tx','ad-t','ad-d','ad-tag','ad-dot','blob',
              'themeitem','themelist','pvrow','pvf','bigprev'];
  const bad=[];
  sec.querySelectorAll('*').forEach(e=>{
    const r=e.getBoundingClientRect(); if(r.width<=0||r.height<=0) return;
    const cls=String(e.className||'');
    if(SKIP.some(k=>cls.split(' ').includes(k))) return;
    const p=e.parentElement; if(!p) return;
    const pr=p.getBoundingClientRect();
    const cs=getComputedStyle(e);
    if(cs.textOverflow!=='ellipsis' && cs.overflow==='visible' && r.right>pr.right+1.5)
      bad.push({k:'overflow-right', cls:cls.slice(0,24), over:Math.round(r.right-pr.right)});
    if(e.children.length===0 && e.scrollWidth>e.clientWidth+1 && cs.textOverflow!=='ellipsis'
       && cs.overflow!=='auto' && cs.overflow!=='scroll')
      bad.push({k:'text-clipped', cls:cls.slice(0,24), extra:e.scrollWidth-e.clientWidth});
    const card=e.closest('.card'); 
    if(card && card!==e){
      const cr=card.getBoundingClientRect();
      if(r.right>cr.right+1.5 || r.left<cr.left-1.5)
        bad.push({k:'outside-card', cls:cls.slice(0,24), dr:Math.round(r.right-cr.right)});
    }
  });
  const seen=new Set(), out=[];
  for(const b of bad){ const k2=b.k+b.cls; if(seen.has(k2)) continue; seen.add(k2); out.push(b); }
  return JSON.stringify(out.slice(0,10));
})()
"""
        for idx, pid, label in PAGES:
            ev("(function(){var e=document.querySelector('.rail-item[data-p=\"%d\"]'); if(e) e.click();})()" % idx)
            time.sleep(1.0)
            try: issues = json.loads(ev(AUDIT) or "[]")
            except Exception: issues = []
            check("%s 布局无溢出" % label, issues == [], str(issues)[:120])

        # 5. console 错误
        errs = ev("JSON.stringify(window.__errs||[])")
        check("无 JS 报错", json.loads(errs) == [], errs)

        # 5b. 版面度量：刻度命中率 + 卡片边线数（只报数；--strict 才判红）
        for idx, pid, label in PAGES:
            ev("(function(){var e=document.querySelector('.rail-item[data-p=\"%d\"]'); if(e) e.click();})()" % idx)
            time.sleep(0.9)
            try: m = json.loads(ev(METRIC_JS) or "null")
            except Exception: m = None
            if m: METRICS.append((label, m))

        # 5. 截图存档
        for idx, pid, label in PAGES:
            ev("(function(){var e=document.querySelector('.rail-item[data-p=\"%d\"]'); if(e) e.click();})()" % idx)
            time.sleep(0.9)
            s = cmd("Page.captureScreenshot", {"format": "png"})
            (OUT / (pid + ".png")).write_bytes(base64.b64decode(s["result"]["data"]))
    finally:
        try:
            if ws: ws.close()
        except Exception: pass
        proc.terminate()
        try: proc.wait(timeout=5)
        except Exception: proc.kill()

main()

bad = [r for r in results if not r[0]]
for ok, name, detail in results:
    print(("PASS  " if ok else "FAIL  ") + name + ("" if ok else "  << " + str(detail)))

# 版面度量：加 --strict 才影响退出码
strict_fail = []
if METRICS:
    print()
    print("=== 版面度量（%s）===" % ("--strict 生效" if STRICT else "只报数，加 --strict 才判红"))
    print("%-10s %5s %6s %6s %7s  %s" % ("页面", "卡片", "edgesX", "edgesY", "scale%", "越界值 top"))
    for label, m in METRICS:
        sc = m.get("scale")
        print("%-10s %5s %6s %6s %7s  %s" % (label, m.get("cards"), m.get("edgesX"), m.get("edgesY"),
                                              ("-" if sc is None else "%.1f" % sc), m.get("offTop", "")))
        if STRICT:
            if sc is not None and sc < 50:
                strict_fail.append("%s scale %.1f%% < 50%%" % (label, sc))
            if (m.get("edgesX") or 0) > 5:
                strict_fail.append("%s edgesX %s > 5" % (label, m.get("edgesX")))
if strict_fail:
    print()
    for s in strict_fail:
        print("STRICT  " + s)
print()
print("结果: %d 项通过, %d 项失败    截图: %s" % (len(results) - len(bad), len(bad), OUT))
sys.exit(1 if (bad or strict_fail) else 0)
