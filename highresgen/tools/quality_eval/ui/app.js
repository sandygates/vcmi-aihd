(() => {
  const DATA = window.EVAL_DATA;
  if (!DATA || !Array.isArray(DATA.items)) {
    document.body.innerHTML = "<h2 style='padding:24px;color:#fff'>无法加载 eval_data.js</h2>";
    return;
  }

  const CANDIDATES = DATA.candidates || [];
  const VETO_TAGS = DATA.veto_tags || [];
  const STORAGE_KEY = `vcmi_quality_eval_reviews_${DATA.report_id || "default"}`;
  const VISIBLE_STORAGE_KEY = `vcmi_quality_eval_visible_${DATA.report_id || "default"}`;
  const BOTTOM_COLLAPSED_KEY = "vcmi_quality_eval_bottom_collapsed";

  function loadBottomCollapsed() {
    try {
      return localStorage.getItem(BOTTOM_COLLAPSED_KEY) === "1";
    } catch {
      return false;
    }
  }

  function saveBottomCollapsed(collapsed) {
    try {
      localStorage.setItem(BOTTOM_COLLAPSED_KEY, collapsed ? "1" : "0");
    } catch {
      // Ignore storage quota errors in restricted file:// contexts.
    }
  }

  function loadVisibleCandidates() {
    try {
      const raw = localStorage.getItem(VISIBLE_STORAGE_KEY);
      if (raw) {
        const arr = JSON.parse(raw);
        if (Array.isArray(arr)) {
          const valid = arr.filter((name) => CANDIDATES.includes(name));
          if (valid.length > 0) return new Set(valid);
        }
      }
    } catch {
      // Fallback to showing all candidates.
    }
    return new Set(CANDIDATES);
  }

  function saveVisibleCandidates() {
    try {
      localStorage.setItem(VISIBLE_STORAGE_KEY, JSON.stringify([...state.visibleCandidates]));
    } catch {
      // Ignore storage quota errors in restricted file:// contexts.
    }
  }

  const state = {
    filter: "all",
    category: "all",
    folder: "all",
    page: 0,
    pageSize: 80,
    search: "",
    sort: "risk",
    currentId: DATA.items[0]?.id || null,
    showOrig: true,
    origPixelated: true,
    showFaceBox: true,
    visibleCandidates: loadVisibleCandidates(),
    algoPopoverOpen: false,
    bottomCollapsed: loadBottomCollapsed(),
    viewportFullscreen: false,
    mode: "side", // side | wipe | flicker | diff
    zoomMode: "fit",
    scale: 1,
    panX: 0,
    panY: 0,
    bgClass: "bg-checker",
    blind: false,
    blindOrders: {},
    wipeLeft: CANDIDATES[0] || "orig",
    wipeRight: CANDIDATES[1] || CANDIDATES[0] || "orig",
    wipePos: 0.5,
    flickerKey: CANDIDATES[0] || "orig",
    diffA: "orig",
    diffB: CANDIDATES[0] || "orig",
    animPlaying: true,
    animFrameIdx: 0,
    animFps: 8,
    animTimer: null,
    serverSync: false,
    reviews: loadLocalReviews(), // itemId -> { winner, tags: [], note, ts }
  };

  function loadLocalReviews() {
    try {
      const raw = localStorage.getItem(STORAGE_KEY);
      return raw ? JSON.parse(raw) : {};
    } catch {
      return {};
    }
  }

  function saveReviews() {
    try {
      localStorage.setItem(STORAGE_KEY, JSON.stringify(state.reviews));
    } catch {
      // Ignore storage quota errors in restricted file:// contexts.
    }
    if (state.serverSync) {
      fetch("/api/reviews", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({ report_id: DATA.report_id, reviews: state.reviews }),
      })
        .then((r) => {
          if (r.ok) {
            setSaveBadge("已同步服务端");
          }
        })
        .catch(() => {});
    }
  }

  function setSaveBadge(text) {
    const el = document.getElementById("save-badge");
    if (el) el.textContent = text;
  }

  function probeServerReviews() {
    if (window.location.protocol !== "http:" && window.location.protocol !== "https:") return;
    fetch("/api/reviews")
      .then((r) => (r.ok ? r.json() : null))
      .then((payload) => {
        if (!payload || typeof payload !== "object") return;
        state.serverSync = true;
        if (payload.reviews && typeof payload.reviews === "object") {
          state.reviews = { ...state.reviews, ...payload.reviews };
        }
        setSaveBadge("服务端已连接");
        renderAll();
      })
      .catch(() => {});
  }

  function getBlindOrder(itemId) {
    if (!state.blindOrders[itemId]) {
      const arr = [...CANDIDATES];
      for (let i = arr.length - 1; i > 0; i--) {
        const j = Math.floor(Math.random() * (i + 1));
        [arr[i], arr[j]] = [arr[j], arr[i]];
      }
      state.blindOrders[itemId] = arr;
    }
    return state.blindOrders[itemId];
  }

  function getVisibleCandidates() {
    return CANDIDATES.filter((c) => state.visibleCandidates.has(c));
  }

  function getOrderedCandidates(itemId) {
    const base = state.blind ? getBlindOrder(itemId) : CANDIDATES;
    return base.filter((c) => state.visibleCandidates.has(c));
  }

  function displayName(key, itemId) {
    if (key === "orig") return "原图 (Original)";
    if (!state.blind) return key;
    const order = getOrderedCandidates(itemId);
    const idx = order.indexOf(key);
    if (idx >= 0) return `方案 ${String.fromCharCode(65 + idx)}`;
    const fullIdx = getBlindOrder(itemId).indexOf(key);
    return fullIdx >= 0 ? `隐藏方案 ${fullIdx + 1}` : key;
  }

  function syncActiveModeKeys(item) {
    const ordered = item ? getOrderedCandidates(item.id) : getVisibleCandidates();
    const allowed = new Set(["orig", ...ordered]);
    if (!allowed.has(state.wipeLeft)) {
      state.wipeLeft = ordered[0] || "orig";
    }
    if (!allowed.has(state.wipeRight)) {
      state.wipeRight = ordered.find((k) => k !== state.wipeLeft) || (state.wipeLeft !== "orig" ? "orig" : (ordered[0] || "orig"));
    }
    if (!allowed.has(state.flickerKey)) {
      state.flickerKey = ordered[0] || "orig";
    }
    if (!allowed.has(state.diffA)) {
      state.diffA = "orig";
    }
    if (!allowed.has(state.diffB)) {
      state.diffB = ordered.find((k) => k !== state.diffA) || ordered[0] || "orig";
    }
  }

  function applyCandidateVisibilityChange() {
    saveVisibleCandidates();
    syncActiveModeKeys(currentItem());
    renderAlgoPicker();
    renderHeaderAndLeaderboard();
    renderStage();
  }

  function toggleCandidate(name) {
    if (state.visibleCandidates.has(name)) {
      state.visibleCandidates.delete(name);
    } else {
      state.visibleCandidates.add(name);
    }
    applyCandidateVisibilityChange();
  }

  function soloCandidate(name) {
    state.visibleCandidates = new Set([name]);
    applyCandidateVisibilityChange();
  }

  function setAlgoPopoverOpen(open) {
    state.algoPopoverOpen = Boolean(open) && !state.blind;
    const pop = document.getElementById("algo-popover");
    const btn = document.getElementById("btn-algo-picker");
    if (pop) pop.classList.toggle("hidden", !state.algoPopoverOpen);
    if (btn) {
      btn.setAttribute("aria-expanded", String(state.algoPopoverOpen));
      btn.classList.toggle("active", !state.blind && (state.visibleCandidates.size < CANDIDATES.length || state.algoPopoverOpen));
    }
  }

  function renderAlgoPicker() {
    const btn = document.getElementById("btn-algo-picker");
    const pop = document.getElementById("algo-popover");
    const list = document.getElementById("algo-popover-list");
    if (!btn || !pop || !list) return;

    const total = CANDIDATES.length;
    const vis = state.visibleCandidates.size;
    if (state.blind) {
      state.algoPopoverOpen = false;
      pop.classList.add("hidden");
      btn.disabled = true;
      btn.classList.remove("active");
      btn.setAttribute("aria-expanded", "false");
      btn.textContent = `算法：${vis}/${total} (盲测)`;
      return;
    }

    btn.disabled = false;
    btn.textContent = vis === total ? `算法：全部 (${total}) ▾` : `算法：${vis}/${total} ▾`;
    btn.classList.toggle("active", vis < total || state.algoPopoverOpen);
    pop.classList.toggle("hidden", !state.algoPopoverOpen);
    btn.setAttribute("aria-expanded", String(state.algoPopoverOpen));

    const summaryCands = DATA.summary?.candidates || {};
    list.innerHTML = CANDIDATES.map((name) => {
      const checked = state.visibleCandidates.has(name);
      const avg = summaryCands[name]?.avg_score;
      return `
        <div class="algo-option">
          <label class="algo-option-label" title="${escapeHtml(name)}">
            <input type="checkbox" data-algo-check="${escapeHtml(name)}" ${checked ? "checked" : ""}>
            <span class="algo-option-name">${escapeHtml(name)}</span>
            ${avg != null ? `<span class="algo-option-score">${avg}</span>` : ""}
          </label>
          <button type="button" class="algo-only-btn" data-algo-solo="${escapeHtml(name)}" title="仅显示该算法">仅看</button>
        </div>
      `;
    }).join("");

    list.querySelectorAll("[data-algo-check]").forEach((chk) => {
      chk.addEventListener("change", () => toggleCandidate(chk.dataset.algoCheck));
    });
    list.querySelectorAll("[data-algo-solo]").forEach((soloBtn) => {
      soloBtn.addEventListener("click", (e) => {
        e.stopPropagation();
        soloCandidate(soloBtn.dataset.algoSolo);
      });
    });
  }

  function filteredItems() {
    const q = state.search.trim().toLowerCase();
    const list = DATA.items.filter((it) => {
      const ev = it.evaluation;
      const rev = state.reviews[it.id];
      if (state.category !== "all" && ev.category !== state.category) return false;
      if (state.folder !== "all" && (it.folder || "") !== state.folder) return false;
      if (state.filter === "veto" && !ev.any_veto) return false;
      if (state.filter === "warn" && !ev.any_warn) return false;
      if (state.filter === "vlm" && !it.vlm_audit) return false;
      if (state.filter === "portrait" && ev.category !== "portrait") return false;
      if (state.filter === "anim" && !it.is_animation) return false;
      if (state.filter === "unreviewed" && rev?.winner) return false;
      if (state.filter === "reviewed" && !rev?.winner) return false;
      if (q) {
        const hay = `${it.title} ${it.id} ${it.folder || ""} ${ev.category_label} ${ev.vlm_summary || ""}`.toLowerCase();
        if (!hay.includes(q)) return false;
      }
      return true;
    });

    if (state.sort === "risk") {
      list.sort((a, b) => b.evaluation.risk_score - a.evaluation.risk_score);
    } else if (state.sort === "spread") {
      list.sort((a, b) => b.evaluation.score_spread - a.evaluation.score_spread);
    } else if (state.sort === "score-asc") {
      const minScore = (it) => Math.min(...Object.values(it.evaluation.candidates).map((c) => c.final_score));
      list.sort((a, b) => minScore(a) - minScore(b));
    }
    return list;
  }

  function currentItem() {
    return DATA.items.find((it) => it.id === state.currentId) || filteredItems()[0] || DATA.items[0] || null;
  }

  function srcFor(item, key) {
    if (!item) return "";
    if (item.is_animation && Array.isArray(item.frames) && item.frames.length) {
      const f = item.frames[state.animFrameIdx % item.frames.length];
      return key === "orig" ? f.orig : (f.candidates?.[key] || "");
    }
    return key === "orig" ? item.orig_path : (item.candidate_paths?.[key] || "");
  }

  function renderHeaderAndLeaderboard() {
    document.getElementById("report-title").textContent = DATA.title || "AI 高清质量评判工作台";
    document.getElementById("mode-badge").textContent = DATA.eval_mode === "mapping" ? "映射对比" : "多模型横评";
    const s = DATA.summary;
    const revCount = Object.values(state.reviews).filter((r) => r && r.winner).length;
    const vlmPart = DATA.vlm_audited_count ? ` · VLM(${DATA.vlm_model || "local"}) 审计 ${DATA.vlm_audited_count} 项` : "";
    document.getElementById("global-stats").textContent =
      `共 ${s.total_items} 项 · 红线 VETO ${s.veto_items} · 预警 WARN ${s.warn_items} · 人工已复核 ${revCount}/${s.total_items}${vlmPart} · 生成于 ${DATA.generated_at || ""}`;

    const lb = document.getElementById("leaderboard-strip");
    if (state.blind) {
      lb.innerHTML = `<div class="lb-card"><span class="lb-name">盲测模式已开启</span><span class="lb-stat">当前对比 ${state.visibleCandidates.size}/${CANDIDATES.length} 个方案 · 总览榜与模型名已隐藏，关闭盲测后恢复显示</span></div>`;
      return;
    }

    const humanWins = {};
    for (const r of Object.values(state.reviews)) {
      if (r?.winner) humanWins[r.winner] = (humanWins[r.winner] || 0) + 1;
    }

    const showAllHtml = state.visibleCandidates.size < CANDIDATES.length
      ? `<button type="button" class="btn btn-xs active lb-show-all" id="btn-lb-show-all" title="显示全部算法">显示全部 (${state.visibleCandidates.size}/${CANDIDATES.length})</button>`
      : "";

    lb.innerHTML = showAllHtml + CANDIDATES.map((name) => {
      const cs = s.candidates[name] || {};
      const visible = state.visibleCandidates.has(name);
      return `
        <div class="lb-card lb-toggle ${visible ? "" : "lb-hidden"}" data-lb-cand="${escapeHtml(name)}" title="点击${visible ? "隐藏" : "显示"}「${escapeHtml(name)}」">
          <input type="checkbox" class="lb-check" ${visible ? "checked" : ""} aria-label="显示 ${escapeHtml(name)}">
          <span class="lb-name">${escapeHtml(name)}</span>
          <span class="lb-score">均分 ${cs.avg_score ?? "-"}</span>
          <span class="lb-stat">通过 <strong>${cs.pass_count ?? 0}</strong></span>
          <span class="lb-stat">预警 <strong>${cs.warn_count ?? 0}</strong></span>
          <span class="lb-stat ${cs.veto_count > 0 ? "lb-veto" : ""}">红线 ${cs.veto_count ?? 0}</span>
          <span class="lb-stat">自动胜 <strong>${cs.win_count ?? 0}</strong></span>
          <span class="lb-stat">人工胜 <strong>${humanWins[name] || 0}</strong></span>
        </div>
      `;
    }).join("");

    lb.querySelector("#btn-lb-show-all")?.addEventListener("click", () => {
      state.visibleCandidates = new Set(CANDIDATES);
      applyCandidateVisibilityChange();
    });
    lb.querySelectorAll("[data-lb-cand]").forEach((card) => {
      const name = card.dataset.lbCand;
      const chk = card.querySelector(".lb-check");
      card.addEventListener("click", (e) => {
        if (e.target === chk) return;
        toggleCandidate(name);
      });
      chk?.addEventListener("change", () => toggleCandidate(name));
    });
  }

  function renderCategoryPills() {
    const counts = DATA.summary?.category_counts || {};
    const wrap = document.getElementById("category-pills");
    const labels = DATA.category_labels || {};
    const cats = Object.keys(counts);
    wrap.innerHTML = `<button type="button" class="pill ${state.category === "all" ? "active" : ""}" data-cat="all">全类别</button>` +
      cats.map((c) => `<button type="button" class="pill ${state.category === c ? "active" : ""}" data-cat="${c}">${escapeHtml(labels[c] || c)} (${counts[c]})</button>`).join("");
    wrap.querySelectorAll(".pill").forEach((btn) => {
      btn.addEventListener("click", () => {
        state.category = btn.dataset.cat;
        renderSidebar();
        renderStage();
      });
    });
  }

  function renderFolderSelect() {
    const sel = document.getElementById("folder-select");
    if (!sel) return;
    const counts = {};
    for (const it of DATA.items) {
      if (it.folder) counts[it.folder] = (counts[it.folder] || 0) + 1;
    }
    const folders = Object.keys(counts).sort();
    if (folders.length <= 1) {
      sel.classList.add("hidden");
      return;
    }
    sel.classList.remove("hidden");
    sel.innerHTML = `<option value="all">全部目录 (${DATA.items.length})</option>` +
      folders.map((f) => `<option value="${escapeHtml(f)}" ${f === state.folder ? "selected" : ""}>${escapeHtml(f)} (${counts[f]})</option>`).join("");
  }

  function syncBottomCollapseUI() {
    const content = document.getElementById("bottom-content");
    const btn = document.getElementById("btn-toggle-bottom");
    const arrow = document.getElementById("bottom-collapse-arrow");
    const label = document.getElementById("bottom-collapse-label");
    const miniNav = document.getElementById("bottom-collapse-nav");
    if (!content) return;
    content.classList.toggle("hidden", state.bottomCollapsed);
    if (btn) btn.setAttribute("aria-expanded", String(!state.bottomCollapsed));
    if (arrow) arrow.textContent = state.bottomCollapsed ? "▸" : "▾";
    if (label) label.textContent = state.bottomCollapsed ? "展开诊断与复核区" : "收起诊断与复核区";
    if (miniNav) miniNav.classList.toggle("hidden", !state.bottomCollapsed);
    requestAnimationFrame(() => applyTransformAll(currentItem()));
  }

  function syncFullscreenUI() {
    const panel = document.getElementById("compare-panel");
    const btn = document.getElementById("btn-viewport-fullscreen");
    const isNative = Boolean(panel && document.fullscreenElement === panel);
    const active = isNative || state.viewportFullscreen;
    if (panel) panel.classList.toggle("is-fullscreen", active && !isNative);
    if (btn) {
      btn.classList.toggle("active", active);
      btn.textContent = active ? "✕ 退出全屏" : "⛶ 全屏";
    }
    requestAnimationFrame(() => applyTransformAll(currentItem()));
    setTimeout(() => applyTransformAll(currentItem()), 80);
  }

  function toggleViewportFullscreen() {
    const panel = document.getElementById("compare-panel");
    if (!panel) return;
    if (document.fullscreenElement === panel) {
      state.viewportFullscreen = false;
      if (document.exitFullscreen) {
        document.exitFullscreen().catch(() => syncFullscreenUI());
      } else {
        syncFullscreenUI();
      }
      return;
    }
    if (state.viewportFullscreen) {
      state.viewportFullscreen = false;
      syncFullscreenUI();
      return;
    }
    if (panel.requestFullscreen) {
      panel.requestFullscreen()
        .then(() => {
          state.viewportFullscreen = true;
          syncFullscreenUI();
        })
        .catch(() => {
          state.viewportFullscreen = true;
          syncFullscreenUI();
        });
    } else {
      state.viewportFullscreen = true;
      syncFullscreenUI();
    }
  }

  function setNavCounterText(text) {
    const el = document.getElementById("nav-counter");
    if (el) el.textContent = text;
    const mini = document.getElementById("nav-counter-mini");
    if (mini) mini.textContent = text;
    const fs = document.getElementById("nav-counter-fs");
    if (fs) fs.textContent = text;
  }

  function renderSidebar() {
    const items = filteredItems();
    const listEl = document.getElementById("item-list");
    const pagerEl = document.getElementById("sidebar-pager");
    if (!items.length) {
      listEl.innerHTML = `<div style="padding:16px;color:var(--muted);text-align:center;">无匹配项</div>`;
      setNavCounterText("0 / 0");
      if (pagerEl) pagerEl.classList.add("hidden");
      return;
    }
    let idx = items.findIndex((x) => x.id === state.currentId);
    if (idx < 0) {
      state.currentId = items[0].id;
      idx = 0;
    }

    const totalPages = Math.max(1, Math.ceil(items.length / state.pageSize));
    const itemPage = Math.floor(idx / state.pageSize);
    if (state.page >= totalPages) state.page = totalPages - 1;
    if (state.page < 0) state.page = 0;
    const start = state.page * state.pageSize;
    const slice = items.slice(start, start + state.pageSize);

    if (pagerEl) {
      pagerEl.classList.toggle("hidden", totalPages <= 1);
      document.getElementById("page-info").textContent = `第 ${state.page + 1} / ${totalPages} 页 (${items.length} 项)`;
    }

    listEl.innerHTML = slice.map((it) => {
      const ev = it.evaluation;
      const rev = state.reviews[it.id];
      const worst = ev.any_veto ? "VETO" : (ev.any_warn ? "WARN" : "PASS");
      const active = it.id === state.currentId ? "active" : "";
      const vlmTag = it.vlm_audit ? " · VLM" : "";
      const winLabel = rev?.winner ? `人工:${state.blind ? "已选" : rev.winner}` : (state.blind ? "" : `自动:${ev.auto_winner}`);
      return `
        <div class="item-row ${active}" data-id="${escapeHtml(it.id)}">
          <div class="item-row-top">
            <span class="item-row-title" title="${escapeHtml(it.title)}">${escapeHtml(it.title)}</span>
            <span class="badge badge-${worst}">${worst}</span>
          </div>
          <div class="item-row-meta">
            <span>${escapeHtml(ev.category_label)}${it.is_animation ? " · 动画" : ""}${vlmTag}</span>
            <span>${escapeHtml(winLabel)}</span>
          </div>
        </div>
      `;
    }).join("");

    listEl.querySelectorAll(".item-row").forEach((row) => {
      row.addEventListener("click", () => {
        state.currentId = row.dataset.id;
        state.animFrameIdx = 0;
        renderSidebar();
        renderStage();
      });
    });

    setNavCounterText(`${idx + 1} / ${items.length}`);
  }

  function stopAnim() {
    if (state.animTimer !== null) {
      clearInterval(state.animTimer);
      state.animTimer = null;
    }
  }

  function syncAnimTimer(item) {
    stopAnim();
    const bar = document.getElementById("anim-toolbar");
    if (!item || !item.is_animation || !item.frames?.length) {
      bar.classList.add("hidden");
      return;
    }
    bar.classList.remove("hidden");
    const slider = document.getElementById("anim-slider");
    slider.max = String(Math.max(0, item.frames.length - 1));
    slider.value = String(state.animFrameIdx % item.frames.length);
    document.getElementById("anim-frame-label").textContent = `${(state.animFrameIdx % item.frames.length) + 1} / ${item.frames.length}`;
    document.getElementById("btn-anim-play").textContent = state.animPlaying ? "暂停" : "播放";

    if (state.animPlaying && item.frames.length > 1) {
      state.animTimer = setInterval(() => {
        state.animFrameIdx = (state.animFrameIdx + 1) % item.frames.length;
        updateViewportImages(item);
        slider.value = String(state.animFrameIdx);
        document.getElementById("anim-frame-label").textContent = `${state.animFrameIdx + 1} / ${item.frames.length}`;
      }, Math.round(1000 / state.animFps));
    }
  }

  function updateViewportImages(item) {
    document.querySelectorAll("[data-img-key]").forEach((img) => {
      const key = img.dataset.imgKey;
      const nextSrc = srcFor(item, key);
      if (nextSrc && img.getAttribute("src") !== nextSrc) {
        img.setAttribute("src", nextSrc);
      }
    });
    if (state.mode === "diff") {
      renderDiffCanvas(item);
    }
  }

  function computeFitScale(item, paneEl) {
    if (!item || !paneEl) return 1;
    const rect = paneEl.getBoundingClientRect();
    const w = item.cand_w || (item.orig_w * 4) || 256;
    const h = item.cand_h || (item.orig_h * 4) || 256;
    const s = Math.min((rect.width - 24) / Math.max(1, w), (rect.height - 24) / Math.max(1, h));
    return Math.max(0.15, Math.min(8, s));
  }

  function applyTransformAll(item) {
    const vp = document.getElementById("viewport-area");
    const samplePane = vp.querySelector(".pane-canvas") || vp.querySelector(".wipe-container");
    const scale = state.zoomMode === "fit" ? computeFitScale(item, samplePane) : state.scale;
    vp.querySelectorAll(".img-stage-wrap").forEach((wrap) => {
      wrap.style.transform = `translate(${state.panX}px, ${state.panY}px) scale(${scale})`;
    });
  }

  function buildFaceOverlayHtml(item) {
    if (!state.showFaceBox || !item.face_roi) return "";
    const r = item.face_roi;
    return `<div class="face-box" style="left:${r.x * 100}%;top:${r.y * 100}%;width:${r.w * 100}%;height:${r.h * 100}%;"></div>`;
  }

  function bindPanZoom(container, item) {
    let dragging = false;
    let startX = 0;
    let startY = 0;
    let baseX = 0;
    let baseY = 0;
    container.addEventListener("mousedown", (e) => {
      if (e.button !== 0) return;
      dragging = true;
      startX = e.clientX;
      startY = e.clientY;
      baseX = state.panX;
      baseY = state.panY;
    });
    window.addEventListener("mousemove", (e) => {
      if (!dragging) return;
      state.panX = baseX + (e.clientX - startX);
      state.panY = baseY + (e.clientY - startY);
      applyTransformAll(item);
    });
    window.addEventListener("mouseup", () => { dragging = false; });
    container.addEventListener("wheel", (e) => {
      e.preventDefault();
      const base = state.zoomMode === "fit" ? computeFitScale(item, container) : state.scale;
      const factor = e.deltaY < 0 ? 1.18 : 1 / 1.18;
      state.zoomMode = "custom";
      state.scale = Math.max(0.2, Math.min(12, base * factor));
      document.querySelectorAll("#zoom-group .btn").forEach((b) => b.classList.remove("active"));
      applyTransformAll(item);
    }, { passive: false });
  }

  function renderModeExtra(item) {
    const extra = document.getElementById("mode-extra-controls");
    const keys = ["orig", ...getOrderedCandidates(item.id)];
    if (state.mode === "wipe") {
      extra.innerHTML = `
        <span style="color:var(--muted);font-size:11px;">左:</span>
        <select id="wipe-left-sel" class="select-input">${keys.map((k) => `<option value="${escapeHtml(k)}" ${k === state.wipeLeft ? "selected" : ""}>${escapeHtml(displayName(k, item.id))}</option>`).join("")}</select>
        <span style="color:var(--muted);font-size:11px;">右:</span>
        <select id="wipe-right-sel" class="select-input">${keys.map((k) => `<option value="${escapeHtml(k)}" ${k === state.wipeRight ? "selected" : ""}>${escapeHtml(displayName(k, item.id))}</option>`).join("")}</select>
      `;
      document.getElementById("wipe-left-sel").addEventListener("change", (e) => { state.wipeLeft = e.target.value; renderViewport(item); });
      document.getElementById("wipe-right-sel").addEventListener("change", (e) => { state.wipeRight = e.target.value; renderViewport(item); });
    } else if (state.mode === "flicker") {
      extra.innerHTML = keys.map((k, idx) =>
        `<button type="button" class="btn ${state.flickerKey === k ? "active" : ""}" data-fk="${escapeHtml(k)}">[${idx}] ${escapeHtml(displayName(k, item.id))}</button>`
      ).join("");
      extra.querySelectorAll("[data-fk]").forEach((b) => {
        b.addEventListener("click", () => { state.flickerKey = b.dataset.fk; renderModeExtra(item); renderViewport(item); });
      });
    } else if (state.mode === "diff") {
      extra.innerHTML = `
        <span style="color:var(--muted);font-size:11px;">基准 A:</span>
        <select id="diff-a-sel" class="select-input">${keys.map((k) => `<option value="${escapeHtml(k)}" ${k === state.diffA ? "selected" : ""}>${escapeHtml(displayName(k, item.id))}</option>`).join("")}</select>
        <span style="color:var(--muted);font-size:11px;">对比 B:</span>
        <select id="diff-b-sel" class="select-input">${keys.map((k) => `<option value="${escapeHtml(k)}" ${k === state.diffB ? "selected" : ""}>${escapeHtml(displayName(k, item.id))}</option>`).join("")}</select>
      `;
      document.getElementById("diff-a-sel").addEventListener("change", (e) => { state.diffA = e.target.value; renderViewport(item); });
      document.getElementById("diff-b-sel").addEventListener("change", (e) => { state.diffB = e.target.value; renderViewport(item); });
    } else {
      extra.innerHTML = `<span style="color:var(--muted);font-size:11px;">滚轮缩放 · 拖拽同步平移 · 0~9 瞬切 · ↑/↓/←/→ 切换条目</span>`;
    }
  }

  function renderDiffCanvas(item) {
    const canvas = document.getElementById("diff-heatmap-canvas");
    if (!canvas) return;
    const srcA = srcFor(item, state.diffA);
    const srcB = srcFor(item, state.diffB);
    const imA = new Image();
    const imB = new Image();
    let loaded = 0;
    const onLoad = () => {
      loaded += 1;
      if (loaded < 2) return;
      const w = Math.max(imA.naturalWidth, imB.naturalWidth);
      const h = Math.max(imA.naturalHeight, imB.naturalHeight);
      canvas.width = w;
      canvas.height = h;
      const ctx = canvas.getContext("2d");
      const offA = document.createElement("canvas");
      const offB = document.createElement("canvas");
      offA.width = offB.width = w;
      offA.height = offB.height = h;
      const cA = offA.getContext("2d");
      const cB = offB.getContext("2d");
      cA.imageSmoothingEnabled = state.diffA !== "orig";
      cB.imageSmoothingEnabled = state.diffB !== "orig";
      cA.drawImage(imA, 0, 0, w, h);
      cB.drawImage(imB, 0, 0, w, h);
      try {
        const dA = cA.getImageData(0, 0, w, h).data;
        const dB = cB.getImageData(0, 0, w, h).data;
        const out = ctx.createImageData(w, h);
        for (let i = 0; i < dA.length; i += 4) {
          const dr = Math.abs(dA[i] - dB[i]);
          const dg = Math.abs(dA[i + 1] - dB[i + 1]);
          const db = Math.abs(dA[i + 2] - dB[i + 2]);
          const da = Math.abs(dA[i + 3] - dB[i + 3]);
          const amp = Math.min(255, Math.max(dr, dg, db, da) * 4);
          // Blend grayscale base with red/yellow diff heat.
          const lum = Math.round(0.3 * dB[i] + 0.59 * dB[i + 1] + 0.11 * dB[i + 2]);
          const mix = amp / 255;
          out.data[i] = Math.round(lum * (1 - mix) + 255 * mix);
          out.data[i + 1] = Math.round(lum * (1 - mix) + Math.max(0, 220 - amp) * mix);
          out.data[i + 2] = Math.round(lum * (1 - mix) + 20 * mix);
          out.data[i + 3] = Math.max(dA[i + 3], dB[i + 3]);
        }
        ctx.putImageData(out, 0, 0);
      } catch {
        ctx.drawImage(imB, 0, 0, w, h);
      }
      applyTransformAll(item);
    };
    imA.onload = onLoad;
    imB.onload = onLoad;
    imA.src = srcA;
    imB.src = srcB;
  }

  function renderViewport(item) {
    const vp = document.getElementById("viewport-area");
    if (!item) {
      vp.innerHTML = "";
      return;
    }
    const w = item.cand_w || (item.orig_w * 4) || 256;
    const h = item.cand_h || (item.orig_h * 4) || 256;
    const ordered = getOrderedCandidates(item.id);
    const faceHtml = buildFaceOverlayHtml(item);

    if (state.mode === "side") {
      const keys = (state.showOrig ? ["orig"] : []).concat(ordered);
      if (!keys.length) {
        vp.innerHTML = `
          <div class="empty-viewport-hint">
            <div>当前未选择任何要显示的算法（原图参考也已关闭）</div>
            <button type="button" class="btn active" id="btn-restore-algos">显示全部算法</button>
          </div>
        `;
        vp.querySelector("#btn-restore-algos")?.addEventListener("click", () => {
          state.visibleCandidates = new Set(CANDIDATES);
          applyCandidateVisibilityChange();
        });
        return;
      }
      const cols = keys.length <= 3 ? keys.length : Math.ceil(keys.length / 2);
      const rows = keys.length <= 3 ? 1 : 2;
      vp.innerHTML = `<div class="side-grid" style="grid-template-columns:repeat(${cols},minmax(0,1fr));grid-template-rows:repeat(${rows},minmax(0,1fr));">` +
        keys.map((k) => {
          const ev = k === "orig" ? null : item.evaluation.candidates[k];
          const badge = ev ? `<span class="badge badge-${ev.status}">${ev.status} ${ev.final_score}</span>` : `<span class="badge badge-cat">${item.orig_w}×${item.orig_h}</span>`;
          const cls = (k === "orig" && state.origPixelated) ? "pixelated" : "";
          return `
            <div class="pane">
              <div class="pane-head">
                <strong>${escapeHtml(displayName(k, item.id))}</strong>
                ${badge}
              </div>
              <div class="pane-canvas ${state.bgClass}">
                <div class="img-stage-wrap" style="width:${w}px;height:${h}px;">
                  <img data-img-key="${escapeHtml(k)}" src="${escapeHtml(srcFor(item, k))}" width="${w}" height="${h}" class="${cls}">
                  ${faceHtml}
                </div>
              </div>
            </div>
          `;
        }).join("") + `</div>`;
      vp.querySelectorAll(".pane-canvas").forEach((c) => bindPanZoom(c, item));
      applyTransformAll(item);
      return;
    }

    if (state.mode === "wipe") {
      const pct = Math.round(state.wipePos * 100);
      const lCls = state.wipeLeft === "orig" && state.origPixelated ? "pixelated" : "";
      const rCls = state.wipeRight === "orig" && state.origPixelated ? "pixelated" : "";
      vp.innerHTML = `
        <div class="wipe-container ${state.bgClass}" id="wipe-container">
          <div class="wipe-layer">
            <div class="img-stage-wrap" style="width:${w}px;height:${h}px;">
              <img data-img-key="${escapeHtml(state.wipeRight)}" src="${escapeHtml(srcFor(item, state.wipeRight))}" width="${w}" height="${h}" class="${rCls}">
              ${faceHtml}
            </div>
          </div>
          <div class="wipe-layer" id="wipe-left-layer" style="clip-path:inset(0 ${100 - pct}% 0 0);">
            <div class="img-stage-wrap" style="width:${w}px;height:${h}px;">
              <img data-img-key="${escapeHtml(state.wipeLeft)}" src="${escapeHtml(srcFor(item, state.wipeLeft))}" width="${w}" height="${h}" class="${lCls}">
              ${faceHtml}
            </div>
          </div>
          <div class="wipe-divider" id="wipe-divider" style="left:${pct}%;"></div>
          <div class="wipe-label wipe-label-left">${escapeHtml(displayName(state.wipeLeft, item.id))}</div>
          <div class="wipe-label wipe-label-right">${escapeHtml(displayName(state.wipeRight, item.id))}</div>
        </div>
      `;
      const box = document.getElementById("wipe-container");
      const updatePos = (clientX) => {
        const r = box.getBoundingClientRect();
        state.wipePos = Math.max(0.02, Math.min(0.98, (clientX - r.left) / Math.max(1, r.width)));
        const p = state.wipePos * 100;
        document.getElementById("wipe-left-layer").style.clipPath = `inset(0 ${100 - p}% 0 0)`;
        document.getElementById("wipe-divider").style.left = `${p}%`;
      };
      let sliding = false;
      box.addEventListener("mousedown", (e) => {
        if (e.shiftKey) return;
        sliding = true;
        updatePos(e.clientX);
      });
      window.addEventListener("mousemove", (e) => { if (sliding) updatePos(e.clientX); });
      window.addEventListener("mouseup", () => { sliding = false; });
      box.addEventListener("wheel", (e) => {
        e.preventDefault();
        const base = state.zoomMode === "fit" ? computeFitScale(item, box) : state.scale;
        state.zoomMode = "custom";
        state.scale = Math.max(0.2, Math.min(12, base * (e.deltaY < 0 ? 1.18 : 1 / 1.18)));
        applyTransformAll(item);
      }, { passive: false });
      applyTransformAll(item);
      return;
    }

    if (state.mode === "flicker") {
      const k = state.flickerKey;
      const cls = k === "orig" && state.origPixelated ? "pixelated" : "";
      vp.innerHTML = `
        <div class="pane" style="flex:1;">
          <div class="pane-head">
            <strong>原位瞬切：${escapeHtml(displayName(k, item.id))}</strong>
            <span style="color:var(--muted);font-size:11px;">按键盘 0~9 秒切</span>
          </div>
          <div class="pane-canvas ${state.bgClass}">
            <div class="img-stage-wrap" style="width:${w}px;height:${h}px;">
              <img data-img-key="${escapeHtml(k)}" src="${escapeHtml(srcFor(item, k))}" width="${w}" height="${h}" class="${cls}">
              ${faceHtml}
            </div>
          </div>
        </div>
      `;
      bindPanZoom(vp.querySelector(".pane-canvas"), item);
      applyTransformAll(item);
      return;
    }

    if (state.mode === "diff") {
      vp.innerHTML = `
        <div class="pane" style="flex:1;">
          <div class="pane-head">
            <strong>像素差异热力图（4× 放大）：${escapeHtml(displayName(state.diffA, item.id))} vs ${escapeHtml(displayName(state.diffB, item.id))}</strong>
            <span style="color:var(--muted);font-size:11px;">越红代表差异越大</span>
          </div>
          <div class="pane-canvas ${state.bgClass}">
            <div class="img-stage-wrap" style="width:${w}px;height:${h}px;">
              <canvas id="diff-heatmap-canvas" width="${w}" height="${h}"></canvas>
              ${faceHtml}
            </div>
          </div>
        </div>
      `;
      bindPanZoom(vp.querySelector(".pane-canvas"), item);
      renderDiffCanvas(item);
    }
  }

  function renderDiagnosis(item) {
    const panel = document.getElementById("diagnosis-panel");
    if (!item) { panel.innerHTML = ""; return; }
    const ordered = getOrderedCandidates(item.id);
    if (!ordered.length) {
      panel.innerHTML = `<div class="diag-empty">当前未选择显示任何算法，请在顶部「算法」菜单或总览栏中勾选要显示的算法。</div>`;
      return;
    }
    panel.innerHTML = ordered.map((name) => {
      const ev = item.evaluation.candidates[name];
      const m = item.metrics[name] || {};
      if (!ev) return "";
      const reasonsHtml = [
        ...ev.veto_reasons.map((r) => `<div class="reason-veto">✖ 红线：${escapeHtml(r)}</div>`),
        ...ev.warn_reasons.map((r) => `<div class="reason-warn">▲ 预警：${escapeHtml(r)}</div>`),
        ...ev.improvements.map((r) => `<div class="reason-pro">↑ 提升：${escapeHtml(r)}</div>`),
        ...ev.degradations.filter((d) => !ev.veto_reasons.some((v) => v.includes(d.slice(0, 6)))).slice(0, 3).map((r) => `<div class="reason-con">↓ 下降：${escapeHtml(r)}</div>`),
      ].join("");

      const cells = [
        ["Lab ΔE p95", m.lab_delta_e_p95],
        ["GMSD 结构", m.backproj_gmsd],
        ["SSIM", m.backproj_ssim],
        ["边缘细节", m.detail_gain != null ? `${m.detail_gain}x` : "-"],
        ["平坦噪声σ", m.flat_noise_sigma],
        ["振铃过冲", m.ringing_overshoot],
      ];
      if (m.has_texture_zone) {
        cells.splice(4, 0, ["4x微纹理", m.hf_texture_gain != null ? `${m.hf_texture_gain}x` : "-"]);
      }
      if (m.has_alpha) {
        cells.push(["黑边暗化", m.alpha_edge_darkening], ["Alpha IoU", m.alpha_iou]);
      }
      if (m.face_detected) {
        cells.push(["人脸 GMSD", m.face_gmsd], ["人脸 ΔE", m.face_delta_e_p95]);
      }
      if (m.static_flicker != null) {
        cells.push(["静态闪烁", m.static_flicker], ["光流闪烁", m.warped_flicker]);
      }
      if (DATA.eval_mode === "mapping") {
        cells.push(["轮廓 IoU", m.mapping_fg_iou], ["色系相关", m.mapping_hist_corr]);
      }
      if (m.nr_topiq != null) cells.push(["TOPIQ-NR", m.nr_topiq]);
      if (m.backproj_dists != null) cells.push(["DISTS", m.backproj_dists]);

      return `
        <div class="diag-card status-${ev.status}">
          <div class="diag-head">
            <span class="diag-title">${escapeHtml(displayName(name, item.id))}</span>
            <span><span class="badge badge-${ev.status}">${ev.status}</span> <span class="diag-score">${ev.final_score}</span></span>
          </div>
          <div class="diag-reasons">${reasonsHtml || "<div style='color:var(--muted)'>各项指标正常</div>"}</div>
          <div class="metrics-grid">
            ${cells.map(([k, v]) => `<div class="metric-cell"><span>${escapeHtml(k)}</span><span>${v ?? "-"}</span></div>`).join("")}
          </div>
        </div>
      `;
    }).join("");
  }

  function renderReviewDock(item) {
    const voteWrap = document.getElementById("vote-buttons");
    const tagWrap = document.getElementById("veto-tags");
    const noteEl = document.getElementById("note-input");
    if (!item) return;

    const rev = state.reviews[item.id] || { winner: "", tags: [], note: "" };
    const ordered = getOrderedCandidates(item.id);
    const voteOpts = [
      ...ordered.map((name, idx) => ({ id: name, label: `${displayName(name, item.id)} 胜 [${idx + 1}]`, cls: "" })),
      { id: "tie", label: "差不多 [E]", cls: "" },
      { id: "none_acceptable", label: "都不可接受 [X]", cls: "vote-bad" },
    ];

    const hiddenVoteHtml =
      rev.winner && rev.winner !== "tie" && rev.winner !== "none_acceptable" && !ordered.includes(rev.winner)
        ? `<span class="badge badge-cat" title="当前已投票给被隐藏的算法">已投隐藏项：${escapeHtml(displayName(rev.winner, item.id))}</span>`
        : "";

    voteWrap.innerHTML = voteOpts.map((o) =>
      `<button type="button" class="vote-btn ${o.cls} ${rev.winner === o.id ? "selected" : ""}" data-vote="${escapeHtml(o.id)}">${escapeHtml(o.label)}</button>`
    ).join("") + hiddenVoteHtml;

    voteWrap.querySelectorAll(".vote-btn").forEach((b) => {
      b.addEventListener("click", () => setVote(item, b.dataset.vote));
    });

    tagWrap.innerHTML = `<span style="color:var(--muted);font-size:11px;">红线标签：</span>` + VETO_TAGS.map((t) => {
      const on = (rev.tags || []).includes(t.id);
      return `<button type="button" class="tag-chip ${on ? "active" : ""}" data-tag="${escapeHtml(t.id)}">${escapeHtml(t.label)}</button>`;
    }).join("");

    tagWrap.querySelectorAll(".tag-chip").forEach((b) => {
      b.addEventListener("click", () => {
        const cur = state.reviews[item.id] || { winner: "", tags: [], note: "" };
        const set = new Set(cur.tags || []);
        if (set.has(b.dataset.tag)) set.delete(b.dataset.tag);
        else set.add(b.dataset.tag);
        state.reviews[item.id] = { ...cur, tags: [...set], ts: Date.now() };
        saveReviews();
        renderReviewDock(item);
      });
    });

    noteEl.value = rev.note || "";
  }

  function setVote(item, winner) {
    const cur = state.reviews[item.id] || { winner: "", tags: [], note: "" };
    state.reviews[item.id] = { ...cur, winner: cur.winner === winner ? "" : winner, ts: Date.now() };
    saveReviews();
    renderHeaderAndLeaderboard();
    renderSidebar();
    renderReviewDock(item);
    if (document.getElementById("chk-auto-next").checked && state.reviews[item.id].winner) {
      stepItem(1);
    }
  }

  function stepItem(delta) {
    const items = filteredItems();
    if (!items.length) return;
    const idx = items.findIndex((x) => x.id === state.currentId);
    const nextIdx = (idx + delta + items.length) % items.length;
    state.currentId = items[nextIdx].id;
    state.page = Math.floor(nextIdx / state.pageSize);
    state.animFrameIdx = 0;
    renderSidebar();
    document.querySelector("#item-list .item-row.active")?.scrollIntoView({ block: "nearest" });
    renderStage();
  }

  function renderStage() {
    const item = currentItem();
    if (!item) {
      document.getElementById("stage-title").textContent = "无条目";
      document.getElementById("stage-sub").textContent = "";
      renderViewport(null);
      renderDiagnosis(null);
      return;
    }
    const ev = item.evaluation;
    document.getElementById("stage-title").textContent = item.title;
    document.getElementById("stage-sub").textContent =
      `类别: ${ev.category_label} · 原始 ${item.orig_w}×${item.orig_h} → 高清 ${item.cand_w}×${item.cand_h} · 风险分 ${ev.risk_score} · 分歧度 ${ev.score_spread}${ev.vlm_summary ? " · VLM: " + ev.vlm_summary : ""}`;
    syncActiveModeKeys(item);
    syncAnimTimer(item);
    renderModeExtra(item);
    renderViewport(item);
    renderDiagnosis(item);
    renderReviewDock(item);
  }

  function renderSummaryModal() {
    const body = document.getElementById("summary-modal-body");
    const s = DATA.summary;
    const humanWins = {};
    const tagCounts = {};
    for (const r of Object.values(state.reviews)) {
      if (r?.winner) humanWins[r.winner] = (humanWins[r.winner] || 0) + 1;
      for (const t of (r?.tags || [])) tagCounts[t] = (tagCounts[t] || 0) + 1;
    }
    body.innerHTML = `
      <h4 style="margin:0 0 8px;">候选方案综合排名</h4>
      <table class="summary-table">
        <thead><tr><th>候选方案</th><th>平均分</th><th>通过 (PASS)</th><th>预警 (WARN)</th><th>红线 (VETO)</th><th>自动胜出</th><th>人工投票胜出</th></tr></thead>
        <tbody>
          ${CANDIDATES.map((c) => {
            const cs = s.candidates[c] || {};
            const hiddenTag = state.visibleCandidates.has(c) ? "" : ` <span class="badge badge-cat">已隐藏</span>`;
            return `<tr><td><strong>${escapeHtml(c)}</strong>${hiddenTag}</td><td>${cs.avg_score}</td><td>${cs.pass_count} (${cs.pass_rate_pct}%)</td><td>${cs.warn_count}</td><td>${cs.veto_count}</td><td>${cs.win_count}</td><td>${humanWins[c] || 0}</td></tr>`;
          }).join("")}
        </tbody>
      </table>
      <h4 style="margin:0 0 8px;">人工标注红线频次</h4>
      <div style="display:flex;flex-wrap:wrap;gap:6px;">
        ${VETO_TAGS.map((t) => `<span class="badge badge-cat">${escapeHtml(t.label)}: ${tagCounts[t.id] || 0}</span>`).join("")}
      </div>
    `;
  }

  function downloadFile(filename, content, mime) {
    const blob = new Blob([content], { type: mime });
    const a = document.createElement("a");
    a.href = URL.createObjectURL(blob);
    a.download = filename;
    a.click();
    URL.revokeObjectURL(a.href);
  }

  function escapeHtml(s) {
    return String(s ?? "").replace(/[&<>"']/g, (ch) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[ch]));
  }

  function bindGlobalEvents() {
    document.getElementById("btn-toggle-orig").addEventListener("click", (e) => {
      state.showOrig = !state.showOrig;
      const origLabel = `原图：${state.showOrig ? "开" : "关"}`;
      e.target.classList.toggle("active", state.showOrig);
      e.target.textContent = origLabel;
      const fsOrig = document.getElementById("btn-fs-orig");
      if (fsOrig) {
        fsOrig.classList.toggle("active", state.showOrig);
        fsOrig.textContent = origLabel;
      }
      renderViewport(currentItem());
    });
    document.getElementById("btn-fs-orig")?.addEventListener("click", () => {
      document.getElementById("btn-toggle-orig")?.click();
    });
    document.getElementById("btn-fs-fit")?.addEventListener("click", () => {
      document.querySelector('#zoom-group .btn[data-zoom="fit"]')?.click();
    });
    document.getElementById("btn-fs-100")?.addEventListener("click", () => {
      document.querySelector('#zoom-group .btn[data-zoom="1"]')?.click();
    });
    document.getElementById("btn-prev-fs")?.addEventListener("click", () => stepItem(-1));
    document.getElementById("btn-next-fs")?.addEventListener("click", () => stepItem(1));
    document.getElementById("btn-viewport-fullscreen")?.addEventListener("click", () => toggleViewportFullscreen());
    document.addEventListener("fullscreenchange", () => {
      const panel = document.getElementById("compare-panel");
      state.viewportFullscreen = Boolean(panel && document.fullscreenElement === panel);
      syncFullscreenUI();
    });
    document.getElementById("btn-orig-pixel").addEventListener("click", (e) => {
      state.origPixelated = !state.origPixelated;
      e.target.classList.toggle("active", state.origPixelated);
      e.target.textContent = `原图：${state.origPixelated ? "像素" : "平滑"}`;
      renderViewport(currentItem());
    });
    document.getElementById("btn-face-box").addEventListener("click", (e) => {
      state.showFaceBox = !state.showFaceBox;
      e.target.classList.toggle("active", state.showFaceBox);
      e.target.textContent = `人脸框：${state.showFaceBox ? "开" : "关"}`;
      renderViewport(currentItem());
    });
    document.getElementById("btn-algo-picker")?.addEventListener("click", (e) => {
      e.stopPropagation();
      setAlgoPopoverOpen(!state.algoPopoverOpen);
    });
    document.getElementById("algo-popover")?.addEventListener("click", (e) => {
      e.stopPropagation();
    });
    document.getElementById("btn-algo-all")?.addEventListener("click", () => {
      state.visibleCandidates = new Set(CANDIDATES);
      applyCandidateVisibilityChange();
    });
    document.getElementById("btn-algo-invert")?.addEventListener("click", () => {
      const next = new Set();
      for (const c of CANDIDATES) {
        if (!state.visibleCandidates.has(c)) next.add(c);
      }
      state.visibleCandidates = next;
      applyCandidateVisibilityChange();
    });
    document.getElementById("btn-algo-none")?.addEventListener("click", () => {
      state.visibleCandidates = new Set();
      applyCandidateVisibilityChange();
    });
    document.addEventListener("click", (e) => {
      if (!state.algoPopoverOpen) return;
      const wrap = document.getElementById("algo-picker-wrap");
      if (wrap && !wrap.contains(e.target)) {
        setAlgoPopoverOpen(false);
      }
    });
    document.querySelectorAll("#mode-group .btn").forEach((b) => {
      b.addEventListener("click", () => {
        state.mode = b.dataset.mode;
        document.querySelectorAll("#mode-group .btn").forEach((x) => x.classList.toggle("active", x === b));
        renderModeExtra(currentItem());
        renderViewport(currentItem());
      });
    });
    document.querySelectorAll("#zoom-group .btn").forEach((b) => {
      b.addEventListener("click", () => {
        state.zoomMode = b.dataset.zoom;
        if (state.zoomMode !== "fit") state.scale = Number(state.zoomMode);
        state.panX = 0;
        state.panY = 0;
        document.querySelectorAll("#zoom-group .btn").forEach((x) => x.classList.toggle("active", x === b));
        applyTransformAll(currentItem());
      });
    });
    document.getElementById("bg-select").addEventListener("change", (e) => {
      state.bgClass = e.target.value;
      renderViewport(currentItem());
    });
    document.getElementById("btn-blind").addEventListener("click", (e) => {
      state.blind = !state.blind;
      e.target.classList.toggle("active", state.blind);
      e.target.textContent = `盲测：${state.blind ? "开" : "关"}`;
      renderAll();
    });
    document.getElementById("search-input").addEventListener("input", (e) => {
      state.search = e.target.value;
      state.page = 0;
      renderSidebar();
      renderStage();
    });
    document.getElementById("sort-select").addEventListener("change", (e) => {
      state.sort = e.target.value;
      state.page = 0;
      renderSidebar();
      renderStage();
    });
    document.getElementById("folder-select")?.addEventListener("change", (e) => {
      state.folder = e.target.value;
      state.page = 0;
      renderSidebar();
      renderStage();
    });
    document.getElementById("btn-page-prev")?.addEventListener("click", () => {
      state.page = Math.max(0, state.page - 1);
      renderSidebar();
    });
    document.getElementById("btn-page-next")?.addEventListener("click", () => {
      state.page += 1;
      renderSidebar();
    });
    document.querySelectorAll("#filter-pills .pill").forEach((p) => {
      p.addEventListener("click", () => {
        state.filter = p.dataset.filter;
        state.page = 0;
        document.querySelectorAll("#filter-pills .pill").forEach((x) => x.classList.toggle("active", x === p));
        renderSidebar();
        renderStage();
      });
    });
    document.getElementById("btn-prev").addEventListener("click", () => stepItem(-1));
    document.getElementById("btn-next").addEventListener("click", () => stepItem(1));
    document.getElementById("btn-prev-mini")?.addEventListener("click", () => stepItem(-1));
    document.getElementById("btn-next-mini")?.addEventListener("click", () => stepItem(1));
    document.getElementById("btn-toggle-bottom")?.addEventListener("click", () => {
      state.bottomCollapsed = !state.bottomCollapsed;
      saveBottomCollapsed(state.bottomCollapsed);
      syncBottomCollapseUI();
    });
    window.addEventListener("resize", () => applyTransformAll(currentItem()));
    document.getElementById("note-input").addEventListener("input", (e) => {
      const item = currentItem();
      if (!item) return;
      const cur = state.reviews[item.id] || { winner: "", tags: [], note: "" };
      state.reviews[item.id] = { ...cur, note: e.target.value, ts: Date.now() };
      saveReviews();
    });
    document.getElementById("btn-anim-play").addEventListener("click", () => {
      state.animPlaying = !state.animPlaying;
      syncAnimTimer(currentItem());
    });
    document.getElementById("btn-anim-prev").addEventListener("click", () => {
      const item = currentItem();
      if (!item?.frames?.length) return;
      state.animPlaying = false;
      state.animFrameIdx = (state.animFrameIdx - 1 + item.frames.length) % item.frames.length;
      syncAnimTimer(item);
      updateViewportImages(item);
    });
    document.getElementById("btn-anim-next").addEventListener("click", () => {
      const item = currentItem();
      if (!item?.frames?.length) return;
      state.animPlaying = false;
      state.animFrameIdx = (state.animFrameIdx + 1) % item.frames.length;
      syncAnimTimer(item);
      updateViewportImages(item);
    });
    document.getElementById("anim-slider").addEventListener("input", (e) => {
      state.animPlaying = false;
      state.animFrameIdx = Number(e.target.value);
      syncAnimTimer(currentItem());
      updateViewportImages(currentItem());
    });
    document.getElementById("anim-fps-select").addEventListener("change", (e) => {
      state.animFps = Number(e.target.value);
      syncAnimTimer(currentItem());
    });
    document.getElementById("btn-summary").addEventListener("click", () => {
      renderSummaryModal();
      document.getElementById("summary-modal").classList.remove("hidden");
    });
    document.getElementById("btn-close-modal").addEventListener("click", () => {
      document.getElementById("summary-modal").classList.add("hidden");
    });
    document.getElementById("btn-export-json").addEventListener("click", () => {
      downloadFile("quality_eval_reviews.json", JSON.stringify({ report_id: DATA.report_id, reviews: state.reviews, summary: DATA.summary }, null, 2), "application/json");
    });
    document.getElementById("btn-export-csv").addEventListener("click", () => {
      const rows = [["id", "title", "category", "auto_winner", "any_veto", "human_winner", "veto_tags", "note"]];
      for (const it of DATA.items) {
        const rev = state.reviews[it.id] || {};
        rows.push([
          it.id,
          it.title,
          it.evaluation.category,
          it.evaluation.auto_winner,
          it.evaluation.any_veto ? "1" : "0",
          rev.winner || "",
          (rev.tags || []).join(";"),
          rev.note || "",
        ]);
      }
      const csv = rows.map((r) => r.map((x) => `"${String(x).replace(/"/g, '""')}"`).join(",")).join("\n");
      downloadFile("quality_eval_reviews.csv", "\ufeff" + csv, "text/csv;charset=utf-8");
    });
    document.getElementById("import-json-input").addEventListener("change", (e) => {
      const file = e.target.files?.[0];
      if (!file) return;
      file.text().then((txt) => {
        const parsed = JSON.parse(txt);
        const imported = parsed.reviews || parsed;
        if (imported && typeof imported === "object") {
          state.reviews = { ...state.reviews, ...imported };
          saveReviews();
          renderAll();
          renderSummaryModal();
        }
      });
    });

    window.addEventListener("keydown", (e) => {
      if (e.key === "Escape") {
        if (state.algoPopoverOpen) setAlgoPopoverOpen(false);
        document.getElementById("summary-modal")?.classList.add("hidden");
        if (state.viewportFullscreen && !document.fullscreenElement) {
          state.viewportFullscreen = false;
          syncFullscreenUI();
        }
        return;
      }
      if (e.altKey || e.ctrlKey || e.metaKey) return;
      if (!document.getElementById("summary-modal")?.classList.contains("hidden")) return;
      const tag = e.target?.tagName;
      if (tag === "TEXTAREA" || tag === "SELECT" || (tag === "INPUT" && e.target.type !== "checkbox")) return;
      const item = currentItem();
      if (!item) return;
      if (e.key === "ArrowLeft" || e.key === "ArrowUp") {
        e.preventDefault();
        stepItem(-1);
      } else if (e.key === "ArrowRight" || e.key === "ArrowDown") {
        e.preventDefault();
        stepItem(1);
      } else if (e.key.toLowerCase() === "o") document.getElementById("btn-toggle-orig").click();
      else if (e.key.toLowerCase() === "d") document.getElementById("btn-toggle-bottom")?.click();
      else if (e.key.toLowerCase() === "f") toggleViewportFullscreen();
      else if (e.key.toLowerCase() === "p" && item.is_animation) document.getElementById("btn-anim-play").click();
      else if (e.key === "," && item.is_animation) document.getElementById("btn-anim-prev").click();
      else if (e.key === "." && item.is_animation) document.getElementById("btn-anim-next").click();
      else if (e.key.toLowerCase() === "e") setVote(item, "tie");
      else if (e.key.toLowerCase() === "x") setVote(item, "none_acceptable");
      else if (/^[0-9]$/.test(e.key)) {
        const num = Number(e.key);
        const ordered = getOrderedCandidates(item.id);
        if (state.mode === "flicker") {
          const keys = ["orig", ...ordered];
          if (num < keys.length) {
            state.flickerKey = keys[num];
            renderModeExtra(item);
            renderViewport(item);
          }
        } else if (num >= 1 && num <= ordered.length) {
          setVote(item, ordered[num - 1]);
        }
      }
    });
  }

  function renderAll() {
    syncActiveModeKeys(currentItem());
    syncBottomCollapseUI();
    renderAlgoPicker();
    renderHeaderAndLeaderboard();
    renderFolderSelect();
    renderCategoryPills();
    renderSidebar();
    renderStage();
  }

  bindGlobalEvents();
  renderAll();
  probeServerReviews();
})();
