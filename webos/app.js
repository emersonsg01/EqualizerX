/* Tesseract Equalizer for LG webOS.
 * Tesseract Studio / Emerson de Souza Gonçalves - https://portifolio-henna-omega.vercel.app/
 *  - Controle do PC: talks to TesseractEqualizerService over its HTTP API (port 47800).
 *  - Ouvir na TV: streams the PC Tesseract Player queue and plays it on the TV
 *    through a WebAudio chain (16-band EQ with the same bands as the desktop,
 *    bass boost, night compressor, stereo widening).
 * Works with the TV remote (arrows / OK / Back) and with a mouse ("Magic Remote").
 */
(function () {
    "use strict";
    var $ = function (id) { return document.getElementById(id); };
    var store = {
        get: function (k, d) { try { var v = localStorage.getItem("eqx." + k); return v === null ? d : JSON.parse(v); } catch (e) { return d; } },
        set: function (k, v) { try { localStorage.setItem("eqx." + k, JSON.stringify(v)); } catch (e) {} }
    };

    // ------------------------------------------------------------ PC API
    var pc = { host: store.get("host", ""), token: store.get("token", ""), name: "" };
    function base() { return "http://" + pc.host + ":47800"; }

    function request(method, path, body, cb) {
        var x = new XMLHttpRequest();
        x.open(method, base() + path, true);
        x.timeout = 6000;
        if (pc.token) x.setRequestHeader("X-EQX-Token", pc.token);
        x.setRequestHeader("Content-Type", "text/plain");
        x.onload = function () {
            var data = null;
            try { data = JSON.parse(x.responseText); } catch (e) {}
            cb(x.status, data);
        };
        x.onerror = x.ontimeout = function () { cb(0, null); };
        x.send(body || "");
    }
    function cmd(line, cb) {
        request("POST", "/api/cmd", line, function (status, data) {
            if (status === 403) { showConnect("O PC não reconhece mais esta TV. Pareie de novo."); return; }
            if (cb) cb(data && data.reply ? data.reply : "ERROR sem resposta");
        });
    }
    function cmdJson(line, cb) {
        cmd(line, function (reply) {
            if (reply.indexOf("OK ") !== 0) return cb(null);
            try { cb(JSON.parse(reply.substring(3))); } catch (e) { cb(null); }
        });
    }

    // ------------------------------------------------------------ screens
    var current = "connect";
    function show(name) {
        current = name;
        ["connect", "control", "listen", "eq"].forEach(function (s) { $(s).hidden = s !== name; });
        $("tabs").hidden = name === "connect";
        var tabs = document.querySelectorAll(".tab");
        for (var i = 0; i < tabs.length; i++) tabs[i].classList.toggle("active", tabs[i].dataset.tab === name);
        if (name === "eq") renderBands();
        setTimeout(function () { focusFirst(name); }, 0);
    }
    function showConnect(message) {
        $("connectMsg").textContent = message || "";
        $("host").value = pc.host;
        $("pairBox").hidden = true;
        show("connect");
    }

    function connect() {
        pc.host = $("host").value.trim();
        if (!pc.host) return;
        $("connectMsg").textContent = "Conectando…";
        request("POST", "/api/hello", "", function (status, data) {
            if (status !== 200 || !data) {
                $("connectMsg").textContent = "Não encontrei o Tesseract Equalizer em " + pc.host + ". O controle remoto está ligado no PC?";
                return;
            }
            pc.name = data.name;
            store.set("host", pc.host);
            $("pcname").textContent = "🖥 " + pc.name;
            if (!pc.token) { askPairing(); return; }
            cmd("PING", function (reply) {
                if (reply === "PONG") { $("connectMsg").textContent = ""; show("control"); refreshAll(); }
                else askPairing();
            });
        });
    }
    function askPairing() {
        pc.token = "";
        $("connectMsg").textContent = "";
        $("pairBox").hidden = false;
        $("code").focus();
    }
    function pair() {
        var body = JSON.stringify({ code: $("code").value.replace(/\D/g, ""), name: "TV LG webOS" });
        request("POST", "/api/pair", body, function (status, data) {
            if (status === 200 && data && data.token) {
                pc.token = data.token;
                store.set("token", pc.token);
                $("code").value = "";
                show("control");
                refreshAll();
            } else {
                $("connectMsg").textContent = (data && data.error) || "Não foi possível parear.";
            }
        });
    }

    // ------------------------------------------------------------ sliders (D-pad friendly)
    function setupSlider(el, value, label, onChange) {
        if (!el.querySelector(".fill")) el.innerHTML = '<div class="fill"></div><div class="label"><span></span><b></b></div>';
        el.dataset.value = value;
        el.querySelector(".label span").textContent = label || el.dataset.label || "";
        var min = +el.dataset.min, max = +el.dataset.max;
        el.querySelector(".fill").style.width = ((value - min) / (max - min) * 100) + "%";
        el.querySelector(".label b").textContent = (+value).toFixed(0) + " dB";
        el.onchange = onChange;
    }
    function nudgeSlider(el, dir) {
        var v = Math.max(+el.dataset.min, Math.min(+el.dataset.max, +el.dataset.value + dir * (+el.dataset.step || 1)));
        setupSlider(el, v, null, el.onchange);
        if (el.onchange) el.onchange(v);
    }

    // ------------------------------------------------------------ control the PC
    var presetsLoaded = false;
    function refreshControl() {
        cmdJson("ROUTE STATUS JSON", function (r) {
            if (!r) return;
            var master = $("master");
            if (document.activeElement !== master || !master.querySelector(".fill"))
                setupSlider(master, r.masterGainDb, "Master", function (v) { cmd("SET master gain " + v); });
            $("muteBtn").textContent = r.masterMute ? "Tirar do mudo" : "Mudo";
            $("muteBtn").dataset.mute = r.masterMute ? "1" : "0";
            $("routeSource").textContent = r.active ? "— " + r.sourceName : "— nenhuma rota ativa";
            var box = $("outputs");
            var ids = (r.outputs || []).map(function (o) { return o.id; }).join("|");
            if (box.dataset.ids !== ids) {
                box.dataset.ids = ids;
                box.innerHTML = "";
                (r.outputs || []).forEach(function (o) {
                    var s = document.createElement("div");
                    s.className = "slider focusable";
                    s.tabIndex = 0;
                    s.dataset.min = -60; s.dataset.max = 12; s.dataset.step = 1; s.dataset.id = o.id;
                    box.appendChild(s);
                });
            }
            (r.outputs || []).forEach(function (o, i) {
                var s = box.children[i];
                if (s && (document.activeElement !== s || !s.querySelector(".fill")))
                    setupSlider(s, o.gainDb, o.name, function (v) { cmd("SET " + o.id + " output.gain " + v); });
            });
        });
        cmdJson("PLAYER STATUS JSON", function (p) {
            if (!p) return;
            playerQueue = p.queue || [];
            var t = p.index >= 0 && p.queue[p.index] ? p.queue[p.index].title : "Nada tocando";
            $("pcTrack").textContent = t;
            $("pcPlay").textContent = p.state === "playing" ? "❚❚" : "▶";
            $("pcPlay").dataset.state = p.state;
            if (current === "listen") renderQueue();
        });
        if (!presetsLoaded) cmdJson("PRESET LIST JSON", function (j) {
            if (!j) return;
            presetsLoaded = true;
            var box = $("presets");
            box.innerHTML = "";
            j.presets.forEach(function (name) {
                var b = document.createElement("button");
                b.className = "focusable";
                b.textContent = name;
                b.onclick = function () {
                    var outs = $("outputs").dataset.ids ? $("outputs").dataset.ids.split("|") : [];
                    outs.forEach(function (id) { cmd("PRESET APPLY " + id + " " + name); });
                };
                box.appendChild(b);
            });
        });
    }

    // ------------------------------------------------------------ listen on the TV (WebAudio)
    var BANDS = 16, LOW = 25, HIGH = 18000;
    function bandHz(i) { return LOW * Math.pow(HIGH / LOW, i / (BANDS - 1)); }
    var eq = store.get("eq", { gains: [], bass: false, compressor: false, wide: false });
    while (eq.gains.length < BANDS) eq.gains.push(0);
    var audio = $("audio"), ctx = null, nodes = null, playerQueue = [], tvIndex = -1;

    function buildGraph() {
        if (ctx) return;
        var AC = window.AudioContext || window.webkitAudioContext;
        ctx = new AC();
        var src = ctx.createMediaElementSource(audio);
        nodes = { filters: [] };
        var last = src;
        for (var i = 0; i < BANDS; i++) {
            var f = ctx.createBiquadFilter();
            f.type = "peaking"; f.frequency.value = bandHz(i); f.Q.value = 1.41; f.gain.value = eq.gains[i];
            last.connect(f); last = f; nodes.filters.push(f);
        }
        nodes.bass = ctx.createBiquadFilter();
        nodes.bass.type = "lowshelf"; nodes.bass.frequency.value = 90;
        last.connect(nodes.bass);
        // Stereo widening: mid/side with a boosted side.
        var splitter = ctx.createChannelSplitter(2), merger = ctx.createChannelMerger(2);
        nodes.bass.connect(splitter);
        var lToL = ctx.createGain(), rToR = ctx.createGain(), lToR = ctx.createGain(), rToL = ctx.createGain();
        splitter.connect(lToL, 0); splitter.connect(lToR, 0); splitter.connect(rToR, 1); splitter.connect(rToL, 1);
        lToL.connect(merger, 0, 0); rToL.connect(merger, 0, 0); rToR.connect(merger, 0, 1); lToR.connect(merger, 0, 1);
        nodes.wide = { lToL: lToL, rToR: rToR, lToR: lToR, rToL: rToL };
        nodes.comp = ctx.createDynamicsCompressor();
        merger.connect(nodes.comp);
        nodes.out = ctx.createGain();
        nodes.comp.connect(nodes.out);
        nodes.out.connect(ctx.destination);
        applyEffects();
    }
    function applyEffects() {
        store.set("eq", eq);
        if (!nodes) return;
        nodes.filters.forEach(function (f, i) { f.gain.setTargetAtTime(eq.gains[i], ctx.currentTime, 0.03); });
        nodes.bass.gain.setTargetAtTime(eq.bass ? 6 : 0, ctx.currentTime, 0.05);
        var w = eq.wide ? 0.35 : 0; // side gain: L' = L + w(L-R)
        nodes.wide.lToL.gain.value = 1 + w; nodes.wide.rToR.gain.value = 1 + w;
        nodes.wide.lToR.gain.value = -w; nodes.wide.rToL.gain.value = -w;
        var c = nodes.comp;
        if (eq.compressor) { c.threshold.value = -30; c.ratio.value = 6; c.knee.value = 6; c.attack.value = 0.01; c.release.value = 0.15; nodes.out.gain.value = 2.2; }
        else { c.threshold.value = 0; c.ratio.value = 1; nodes.out.gain.value = 1; }
        var toggles = document.querySelectorAll(".toggle");
        for (var i = 0; i < toggles.length; i++) toggles[i].classList.toggle("on", !!eq[toggles[i].dataset.effect]);
    }
    function playIndex(i) {
        if (i < 0 || i >= playerQueue.length) return;
        buildGraph();
        if (ctx.state === "suspended") ctx.resume();
        tvIndex = i;
        audio.src = base() + "/media/" + i + "?t=" + encodeURIComponent(pc.token);
        audio.play();
        $("tvTrack").textContent = playerQueue[i].title;
        renderQueue();
    }
    function fmt(t) { t = Math.max(0, Math.floor(t || 0)); return Math.floor(t / 60) + ":" + ("0" + t % 60).slice(-2); }
    audio.addEventListener("timeupdate", function () {
        $("tvTime").textContent = fmt(audio.currentTime) + " / " + fmt(audio.duration);
        $("tvProgress").style.width = (audio.duration ? audio.currentTime / audio.duration * 100 : 0) + "%";
    });
    audio.addEventListener("play", function () { $("tvPlay").textContent = "❚❚"; });
    audio.addEventListener("pause", function () { $("tvPlay").textContent = "▶"; });
    audio.addEventListener("ended", function () { playIndex(tvIndex + 1); });
    audio.addEventListener("error", function () { $("tvTrack").textContent = "A TV não reproduz este formato (" + (playerQueue[tvIndex] || {}).title + ")"; });

    function renderQueue() {
        var box = $("queue");
        var key = playerQueue.map(function (t) { return t.path; }).join("|") + "#" + tvIndex;
        if (box.dataset.key === key) return;
        box.dataset.key = key;
        box.innerHTML = playerQueue.length ? "" : '<p class="muted">A fila do Tesseract Player do PC está vazia. Adicione músicas no PC.</p>';
        playerQueue.forEach(function (t, i) {
            var b = document.createElement("button");
            b.className = "focusable" + (i === tvIndex ? " current" : "");
            b.innerHTML = "<span></span><span class='muted mono'>" + fmt(t.duration) + "</span>";
            b.firstChild.textContent = (i === tvIndex ? "▶ " : "") + t.title;
            b.onclick = function () { playIndex(i); };
            box.appendChild(b);
        });
    }

    // ------------------------------------------------------------ TV equalizer screen
    var presets = {
        "Plano": [0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0],
        "Graves": [6, 5, 4, 3, 2, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0],
        "Voz clara": [-2, -2, -1, 0, 0, 0, 0, 1, 2, 3, 3, 2, 1, 0, 0, 0],
        "Cinema": [4, 3, 2, 1, 0, -1, -1, 0, 1, 1, 2, 2, 2, 1, 1, 0],
        "Agudos": [0, 0, 0, 0, 0, 0, 0, 0, 1, 2, 3, 4, 4, 4, 3, 2]
    };
    var selectedBand = 0;
    function renderBands() {
        var box = $("bands");
        if (!box.children.length) {
            for (var i = 0; i < BANDS; i++) {
                var hz = bandHz(i);
                var d = document.createElement("div");
                d.className = "band focusable";
                d.tabIndex = 0;
                d.dataset.band = i;
                d.innerHTML = '<b></b><div class="bar"><div class="zero"></div><div class="knob"></div></div><span>' +
                    (hz >= 1000 ? (hz / 1000).toFixed(hz >= 10000 ? 0 : 1) + "k" : Math.round(hz)) + "</span>";
                box.appendChild(d);
            }
            var pbox = $("tvPresets");
            Object.keys(presets).forEach(function (name) {
                var b = document.createElement("button");
                b.className = "focusable";
                b.textContent = name;
                b.onclick = function () { eq.gains = presets[name].slice(); applyEffects(); renderBands(); };
                pbox.appendChild(b);
            });
        }
        for (var j = 0; j < BANDS; j++) {
            var el = box.children[j];
            el.querySelector("b").textContent = (eq.gains[j] > 0 ? "+" : "") + eq.gains[j];
            el.querySelector(".knob").style.top = (50 - eq.gains[j] / 12 * 50) + "%";
        }
    }

    // ------------------------------------------------------------ remote control navigation
    function focusables() {
        var screen = $(current);
        var list = [].slice.call(document.querySelectorAll("#tabs .focusable")).filter(function () { return !$("tabs").hidden; });
        return list.concat([].slice.call(screen.querySelectorAll(".focusable"))).filter(function (e) {
            return e.offsetParent !== null && !e.disabled;
        });
    }
    function focusFirst(name) {
        var list = [].slice.call($(name).querySelectorAll(".focusable")).filter(function (e) { return e.offsetParent !== null; });
        if (list.length) list[0].focus();
    }
    function moveFocus(dx, dy) {
        var cur = document.activeElement;
        var list = focusables();
        if (!cur || list.indexOf(cur) < 0) { if (list.length) list[0].focus(); return; }
        var a = cur.getBoundingClientRect(), ax = a.left + a.width / 2, ay = a.top + a.height / 2;
        var best = null, bestScore = Infinity;
        list.forEach(function (e) {
            if (e === cur) return;
            var b = e.getBoundingClientRect(), bx = b.left + b.width / 2, by = b.top + b.height / 2;
            var ddx = bx - ax, ddy = by - ay;
            if (dx && Math.sign(ddx) !== dx) return;
            if (dy && Math.sign(ddy) !== dy) return;
            if (dx && Math.abs(ddx) < 4) return;
            if (dy && Math.abs(ddy) < 4) return;
            // Gap between the boxes on the cross axis (0 when they overlap): the
            // element right below a wide slider wins over one far away in line.
            var gapX = Math.max(0, Math.max(a.left, b.left) - Math.min(a.right, b.right));
            var gapY = Math.max(0, Math.max(a.top, b.top) - Math.min(a.bottom, b.bottom));
            var score = dx ? Math.abs(ddx) + gapY * 4 : Math.abs(ddy) + gapX * 4;
            if (score < bestScore) { bestScore = score; best = e; }
        });
        if (best) best.focus();
    }
    document.addEventListener("keydown", function (e) {
        var el = document.activeElement;
        var k = e.keyCode;
        var isInput = el && el.tagName === "INPUT";
        if (k === 461 || k === 27) { // Back
            if (current !== "connect" && current !== "control") { show("control"); e.preventDefault(); }
            return;
        }
        if (el && el.classList.contains("slider") && (k === 37 || k === 39)) { nudgeSlider(el, k === 39 ? 1 : -1); e.preventDefault(); return; }
        if (el && el.classList.contains("band") && (k === 38 || k === 40)) {
            var i = +el.dataset.band;
            eq.gains[i] = Math.max(-12, Math.min(12, eq.gains[i] + (k === 38 ? 1 : -1)));
            applyEffects(); renderBands(); e.preventDefault(); return;
        }
        if (isInput && (k === 37 || k === 39)) return; // cursor inside the field
        if (k === 37) { moveFocus(-1, 0); e.preventDefault(); }
        else if (k === 39) { moveFocus(1, 0); e.preventDefault(); }
        else if (k === 38) { moveFocus(0, -1); e.preventDefault(); }
        else if (k === 40) { moveFocus(0, 1); e.preventDefault(); }
        else if (k === 13 && isInput) { if (el.id === "host") connect(); else if (el.id === "code") pair(); }
        else if (k === 415) audio.play();   // media keys of the LG remote
        else if (k === 19) audio.pause();
    });

    // ------------------------------------------------------------ wiring
    $("connectBtn").onclick = connect;
    $("pairBtn").onclick = pair;
    $("muteBtn").onclick = function () { cmd("SET master mute " + ($("muteBtn").dataset.mute === "1" ? 0 : 1), refreshControl); };
    $("pcPlay").onclick = function () { cmd($("pcPlay").dataset.state === "playing" ? "PLAYER PAUSE" : "PLAYER PLAY", refreshControl); };
    [].forEach.call(document.querySelectorAll("[data-send]"), function (b) { b.onclick = function () { cmd(b.dataset.send, refreshControl); }; });
    [].forEach.call(document.querySelectorAll(".tab"), function (b) { b.onclick = function () { show(b.dataset.tab); if (b.dataset.tab === "listen") renderQueue(); }; });
    [].forEach.call(document.querySelectorAll(".toggle"), function (b) {
        b.onclick = function () { eq[b.dataset.effect] = !eq[b.dataset.effect]; applyEffects(); };
    });
    $("tvPlay").onclick = function () {
        if (tvIndex < 0) return playIndex(0);
        if (audio.paused) { if (ctx) ctx.resume(); audio.play(); } else audio.pause();
    };
    $("tvPrev").onclick = function () { playIndex(Math.max(0, tvIndex - 1)); };
    $("tvNext").onclick = function () { playIndex(tvIndex + 1); };
    $("tvBack10").onclick = function () { audio.currentTime = Math.max(0, audio.currentTime - 10); };
    $("tvFwd10").onclick = function () { audio.currentTime = Math.min(audio.duration || 0, audio.currentTime + 10); };
    var slider = $("master");
    slider.tabIndex = 0;
    slider.dataset.label = "Master";

    function refreshAll() { refreshControl(); }
    setInterval(function () { if (current !== "connect" && pc.token) refreshControl(); }, 1500);
    applyEffects();

    if (pc.host && pc.token) { $("host").value = pc.host; connect(); }
    else showConnect("");
})();
