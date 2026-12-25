(() => {
  const CW_MESSAGES = {
    "zh-CN": {
      pageTitle: "抠图",
      traceMode: "画线",
      traceModeTitle: "点击边缘显示引导线，拖动时沿引导线画线",
      mappingLoadFailed: "映射列表载入失败：{error}",
      imageSourceLabel: "图像来源",
      origSource: "原始 source",
      genAiHd: "生成 AI 高清",
      aiHd: "AI 高清",
      generating: "生成中...",
      retryAiHd: "重试 AI 高清",
      genAll: "生成全部",
      genAllBusy: "生成中 {ready}/{total}",
      genAllNoneTitle: "没有可生成的映射",
      genAllTitle: "为 {total} 个已映射帧生成 AI 高清",
      genAllDone: "全部生成完成：{ready}/{total}",
      genAllIncomplete: "全部生成未完成：{ready}/{total}，失败 {failed}",
      genAllRunning: "正在生成全部 AI 高清：{ready}/{total}",
      genAllStatusErr: "全部生成状态查询失败：{error}",
      genAllSubmitting: "正在提交全部 AI 高清任务...",
      genAllReady: "AI 高清已全部就绪：{ready}/{total}",
      genAllSubmitted: "已提交 {submitted} 个 AI 高清任务...",
      genAllSubmitErr: "全部生成任务提交失败：{error}",
      aiLoading: "正在载入 AI 高清...",
      aiCacheReady: "AI 高清缓存已就绪",
      aiImgReadErr: "AI 高清图片读取失败",
      noMappingYet: "尚未找到映射",
      aiCoreRunning: "core 正在生成 AI 高清...",
      aiQueued: "AI 高清任务已排队...",
      showingOrigSource: "当前显示原始 source",
      aiStatusErr: "AI 高清状态读取失败：{error}",
      aiDoneLoading: "AI 高清生成完成，正在载入...",
      aiGenFailed: "AI 高清生成失败",
      aiWaitingCore: "等待 core 生成任务...",
      aiJobErr: "AI 高清任务查询失败：{error}",
      aiAutoGen: "未找到 AI 缓存，正在自动生成...",
      aiSubmitting: "正在提交 AI 高清任务...",
      aiCacheLoading: "AI 高清缓存已就绪，正在载入...",
      aiAutoRunning: "未找到缓存，core 正在自动生成 AI 高清...",
      aiStarted: "core 已开始生成 AI 高清...",
      aiGenErr: "AI 高清生成失败：{error}",
      aiCheckingCache: "正在检查 AI 高清缓存...",
      openContours: "{count} 处轮廓尚未闭合",
      noContourSave: "没有可保存的轮廓",
      tooFewNodes: "闭合轮廓不足 3 个有效整数节点",
      noClosedContour: "没有可保存的闭合轮廓",
      svgCoordIncomplete: "SVG 轮廓坐标不完整。",
      svgCoordInvalid: "SVG 轮廓坐标无效。",
      svgCmdOrder: "SVG 轮廓命令顺序无效。",
      svgOnePerPath: "每个 SVG path 只能包含一条轮廓。",
      svgMustStartM: "SVG 轮廓必须以 M 开始。",
      svgAfterZ: "SVG 轮廓在 Z 后仍包含数据。",
      svgUnsupportedCmd: "不支持的 SVG 轮廓命令：{cmd}",
      svgMustClose: "SVG 轮廓必须是完整闭合曲线。",
      svgMinNodes: "SVG 轮廓至少需要 3 个节点。",
      svgInvalidFormat: "SVG 轮廓文件格式无效。",
      svgNotSvg: "轮廓文件不是 SVG。",
      svgNoClosed: "SVG 中没有完整闭合轮廓。",
      needOneContour: "至少需要绘制一条完整轮廓。",
      saveBtnLabel: "保存",
      saveBtnDirtyLabel: "保存 *",
      saveBtnSavingLabel: "保存中...",
      saveBtnSavedLabel: "已保存 ✓",
      saveTitleDirty: "当前轮廓有未保存修改（Ctrl+S 保存）",
      saveTitleClean: "当前轮廓已保存（点击可重新保存）",
      saveTitleSaving: "正在保存轮廓与蒙版...",
      saveBadgeDirty: "未保存",
      saveBadgeSaving: "保存中...",
      saveBadgeSaved: "已保存",
      saveBadgeSavedAt: "已保存 {time}",
      saveBadgeEmpty: "未保存过",
      saveBadgeError: "保存失败",
      toastSavedSvg: "已保存第 {frame} 帧（SVG 轮廓 + PNG mask）",
      toastSavedOpen: "已保存第 {frame} 帧（仅 PNG mask，轮廓未闭合）",
      savedSvgMask: "完整闭合轮廓已保存为 SVG，并更新 PNG mask。",
      savedOpenMask: "轮廓未完整闭合，已保存 PNG mask{reason}。",
      frameSilentSaved: "第 {frame} 帧（{time}）：{summary}",
      frameSaved: "已保存第 {frame} 帧（{time}）：{summary}",
      saveFailed: "保存失败：{error}",
      schemePortrait: "BiRefNet 肖像",
      schemePortraitTitle: "BiRefNet 肖像：人像/发丝与头肩轮廓优先（MIT）",
      schemeGeneral: "BiRefNet 通用",
      schemeGeneralTitle: "BiRefNet 通用：通用生物/武器/道具轮廓（MIT）",
      schemeUnion: "BiRefNet 联合",
      schemeUnionTitle: "BiRefNet 联合：肖像与通用并集，减少配饰漏抠（MIT）",
      schemeProjection: "投影抠图",
      schemeProjectionTitle: "投影抠图：内置 C++ 投影与背景分离（零显存）",
      schemeGrabcut: "GrabCut",
      schemeGrabcutTitle: "GrabCut：内置 C++ 图割前景分离（零显存）",
      schemeVlmSelect: "AI 智能优选",
      schemeVlmSelectTitle: "AI 智能优选：Qwen3-VL-8B 自动对比多路抠图并择优（Apache-2.0/MIT）",
      schemeVlmSam2: "VLM+SAM2 闭环精抠",
      schemeVlmSam2Title: "VLM+SAM2 闭环：Qwen3-VL-8B 定位 + SAM 2.1 分割 + BiRefNet 细边 + VLM 自检修补（Apache-2.0/MIT）",
      autoCutoutLabel: "自动抠图",
      autoCutoutAria: "自动抠图方案",
      schemeUnavailable: "{label} 不可用：{reason}",
      missingModel: "缺少模型",
      noMappingForCutout: "当前帧尚未找到映射配置。",
      noMappingForCutoutStatus: "当前帧尚未找到映射配置，无法执行自动抠图。",
      runningScheme: "正在运行 {label}...",
      runningSchemeStatus: "正在使用 {label} 生成自动轮廓...",
      scoreUnit: " {score}分",
      roundsUnit: " · {rounds}轮",
      cutoutDoneShort: "{label}{verdict}{chosen}：{paths} 曲线 / {points} 节点（{seconds}s{provider}）{reason}",
      cutoutDoneStatus: "已生成 {label}{verdict} 轮廓（{paths} 条曲线，{points} 节点，未保存）{reason}",
      cutoutFailedShort: "{label} 失败：{error}",
      cutoutFailedStatus: "自动抠图失败（{label}）：{error}",
      filePathSource: "源图",
      filePathContour: "轮廓",
      filePathTarget: "目标",
      filePathMask: "蒙版",
      filePathMapping: "映射配置",
      filePathNotCreated: "（尚未创建）",
      filePathCopyTitle: "点击复制路径",
      filePathCopied: "已复制：{path}",
      filePathFailed: "文件路径读取失败：{error}",
    },
    en: {
      pageTitle: "Cutout",
      traceMode: "Trace",
      traceModeTitle: "Click edge to preview guide line; drag to trace along it",
      mappingLoadFailed: "Failed to load mapping list: {error}",
      imageSourceLabel: "Image source",
      origSource: "Original source",
      genAiHd: "Generate AI HD",
      aiHd: "AI HD",
      generating: "Generating...",
      retryAiHd: "Retry AI HD",
      genAll: "Generate all",
      genAllBusy: "Generating {ready}/{total}",
      genAllNoneTitle: "No mappings available to generate",
      genAllTitle: "Generate AI HD for {total} mapped frames",
      genAllDone: "All generated: {ready}/{total}",
      genAllIncomplete: "Incomplete: {ready}/{total}, failed {failed}",
      genAllRunning: "Generating all AI HD: {ready}/{total}",
      genAllStatusErr: "Failed to poll batch status: {error}",
      genAllSubmitting: "Submitting batch AI HD jobs...",
      genAllReady: "All AI HD ready: {ready}/{total}",
      genAllSubmitted: "Submitted {submitted} AI HD jobs...",
      genAllSubmitErr: "Failed to submit batch jobs: {error}",
      aiLoading: "Loading AI HD...",
      aiCacheReady: "AI HD cache ready",
      aiImgReadErr: "Failed to read AI HD image",
      noMappingYet: "Mapping not found",
      aiCoreRunning: "Worker generating AI HD...",
      aiQueued: "AI HD job queued...",
      showingOrigSource: "Showing original source",
      aiStatusErr: "Failed to read AI HD status: {error}",
      aiDoneLoading: "AI HD finished, loading...",
      aiGenFailed: "AI HD generation failed",
      aiWaitingCore: "Waiting for worker...",
      aiJobErr: "Failed to query AI HD job: {error}",
      aiAutoGen: "AI cache missing, auto-generating...",
      aiSubmitting: "Submitting AI HD job...",
      aiCacheLoading: "AI HD cache ready, loading...",
      aiAutoRunning: "Cache missing, worker auto-generating AI HD...",
      aiStarted: "Worker started AI HD generation...",
      aiGenErr: "AI HD generation failed: {error}",
      aiCheckingCache: "Checking AI HD cache...",
      openContours: "{count} contour(s) still open",
      noContourSave: "No contour to save",
      tooFewNodes: "Closed contour has fewer than 3 valid integer nodes",
      noClosedContour: "No closed contour to save",
      svgCoordIncomplete: "Incomplete SVG contour coordinates.",
      svgCoordInvalid: "Invalid SVG contour coordinates.",
      svgCmdOrder: "Invalid SVG contour command sequence.",
      svgOnePerPath: "Each SVG path may only contain one contour.",
      svgMustStartM: "SVG contour must start with M.",
      svgAfterZ: "SVG contour has trailing data after Z.",
      svgUnsupportedCmd: "Unsupported SVG contour command: {cmd}",
      svgMustClose: "SVG contour must be a closed path.",
      svgMinNodes: "SVG contour requires at least 3 nodes.",
      svgInvalidFormat: "Invalid SVG contour file format.",
      svgNotSvg: "Contour file is not an SVG.",
      svgNoClosed: "No closed contour found in SVG.",
      needOneContour: "Draw at least one complete contour.",
      saveBtnLabel: "Save",
      saveBtnDirtyLabel: "Save *",
      saveBtnSavingLabel: "Saving...",
      saveBtnSavedLabel: "Saved ✓",
      saveTitleDirty: "Unsaved contour changes (Ctrl+S to save)",
      saveTitleClean: "Contour is saved (click to save again)",
      saveTitleSaving: "Saving contour and mask...",
      saveBadgeDirty: "Unsaved",
      saveBadgeSaving: "Saving...",
      saveBadgeSaved: "Saved",
      saveBadgeSavedAt: "Saved {time}",
      saveBadgeEmpty: "Not saved",
      saveBadgeError: "Save failed",
      toastSavedSvg: "Saved frame {frame} (SVG contour + PNG mask)",
      toastSavedOpen: "Saved frame {frame} (PNG mask only; contour open)",
      savedSvgMask: "Closed contour saved as SVG and PNG mask updated.",
      savedOpenMask: "Contour not fully closed; saved PNG mask{reason}.",
      frameSilentSaved: "Frame {frame} ({time}): {summary}",
      frameSaved: "Saved frame {frame} ({time}): {summary}",
      saveFailed: "Save failed: {error}",
      schemePortrait: "BiRefNet Portrait",
      schemePortraitTitle: "BiRefNet Portrait: prioritizes hair and head/shoulder edges (MIT)",
      schemeGeneral: "BiRefNet General",
      schemeGeneralTitle: "BiRefNet General: general creatures, weapons, and props (MIT)",
      schemeUnion: "BiRefNet Union",
      schemeUnionTitle: "BiRefNet Union: union of Portrait & General to retain accessories (MIT)",
      schemeProjection: "Projection",
      schemeProjectionTitle: "Projection: built-in C++ foreground/background separation (0 VRAM)",
      schemeGrabcut: "GrabCut",
      schemeGrabcutTitle: "GrabCut: built-in C++ graph-cut segmentation (0 VRAM)",
      schemeVlmSelect: "AI Best Pick",
      schemeVlmSelectTitle: "AI Best Pick: Qwen3-VL-8B compares multiple cutout candidates (Apache-2.0/MIT)",
      schemeVlmSam2: "VLM+SAM2 Closed-Loop",
      schemeVlmSam2Title: "VLM+SAM2: Qwen3-VL-8B locate + SAM 2.1 segment + BiRefNet refine + VLM check (Apache-2.0/MIT)",
      autoCutoutLabel: "Auto Cutout",
      autoCutoutAria: "Auto cutout schemes",
      schemeUnavailable: "{label} unavailable: {reason}",
      missingModel: "missing model",
      noMappingForCutout: "Mapping config not found for current frame.",
      noMappingForCutoutStatus: "Mapping config not found; cannot run auto cutout.",
      runningScheme: "Running {label}...",
      runningSchemeStatus: "Generating auto contour with {label}...",
      scoreUnit: " {score}pts",
      roundsUnit: " · {rounds}r",
      cutoutDoneShort: "{label}{verdict}{chosen}: {paths} path(s) / {points} nodes ({seconds}s{provider}){reason}",
      cutoutDoneStatus: "Generated {label}{verdict} contour ({paths} path(s), {points} nodes, unsaved){reason}",
      cutoutFailedShort: "{label} failed: {error}",
      cutoutFailedStatus: "Auto cutout failed ({label}): {error}",
      filePathSource: "Source",
      filePathContour: "Contour",
      filePathTarget: "Target",
      filePathMask: "Mask",
      filePathMapping: "Mapping",
      filePathNotCreated: " (not created yet)",
      filePathCopyTitle: "Click to copy path",
      filePathCopied: "Copied: {path}",
      filePathFailed: "Failed to read file paths: {error}",
    },
  };

  function cwLang() {
    const norm = (raw) => {
      const s = String(raw || "").trim().toLowerCase();
      if (s === "en" || s.startsWith("en-") || s === "english") return "en";
      if (s === "zh" || s.startsWith("zh-") || s === "chinese") return "zh-CN";
      return "";
    };
    const fromShell = norm(window.VcmiHighresI18n?.getLang?.());
    if (fromShell) return fromShell;
    const fromUrl = norm(new URLSearchParams(location.search).get("lang"));
    if (fromUrl) return fromUrl;
    try {
      const fromStore = norm(localStorage.getItem("aihd.studio.lang.v1"));
      if (fromStore) return fromStore;
    } catch {
      // ignore
    }
    const nav = norm(navigator.language);
    return nav || "zh-CN";
  }

  function cwT(key, vars = null) {
    const lang = cwLang();
    let str = CW_MESSAGES[lang]?.[key] ?? CW_MESSAGES["zh-CN"]?.[key] ?? key;
    if (vars) {
      for (const [k, v] of Object.entries(vars)) {
        str = str.replaceAll(`{${k}}`, String(v ?? ""));
      }
    }
    return str;
  }

  const MAPPING_BASE = "/mapping/def-pairing/";
  const MAPPING_DATA_URL = `${MAPPING_BASE}api/data`;
  const PERSISTED_MAPPING_URL = "api/mapping-list";

  const sidebar = document.querySelector(".sidebar");
  if (!sidebar) {
    return;
  }

  document.title = cwT("pageTitle");
  document.querySelector(".topbar")?.setAttribute("hidden", "");

  const traceLabelSpan = elements.traceModeButton.querySelector("span");
  if (traceLabelSpan) {
    traceLabelSpan.textContent = cwT("traceMode");
  } else {
    elements.traceModeButton.textContent = cwT("traceMode");
  }
  elements.traceModeButton.title = cwT("traceModeTitle");
  elements.drawModeButton.hidden = true;
  elements.dragModeButton.hidden = true;
  elements.deleteNodeButton.hidden = true;
  document.addEventListener("keydown", (event) => {
    if (
      !event.ctrlKey
      && !event.metaKey
      && ["d", "v"].includes(event.key.toLowerCase())
    ) {
      event.preventDefault();
      event.stopImmediatePropagation();
    }
  }, true);

  const mappingPanel = sidebar.querySelector("mapping-panel");
  if (!mappingPanel) {
    return;
  }

  const WORKBENCH_STORAGE_KEY = "contourWorkbench.state.v1";
  let mappingPairs = new Map();
  let mappingLeftById = new Map();
  let mappingRightById = new Map();
  let mappingDocumentProcess = {};
  let activePairKey = "";
  let mappingSearch = "";
  let mappingDeduplicateFrames = false;
  let savedWorkbenchState = null;
  let workbenchHydrated = false;
  let loadGeneration = 0;
  let aiStatusByKey = new Map();
  let aiStatusesLoading = false;
  let aiGenerateAllActive = false;
  let aiGenerateAllTimer = null;
  let aiGenerateAllStartedAt = 0;

  function loadWorkbenchState() {
    try {
      const raw = localStorage.getItem(WORKBENCH_STORAGE_KEY);
      if (!raw) {
        return null;
      }
      const parsed = JSON.parse(raw);
      return parsed && typeof parsed === "object" ? parsed : null;
    } catch {
      return null;
    }
  }

  function workbenchScopeKey() {
    return requestedMappingName() || "default";
  }

  function currentActiveImageView() {
    if (document.querySelector("#viewCutoutButton")?.classList.contains("is-active")) {
      return "cutout";
    }
    if (document.querySelector("#viewMaskButton")?.classList.contains("is-active")) {
      return "mask";
    }
    return "original";
  }

  function saveWorkbenchState() {
    if (!workbenchHydrated) {
      return;
    }
    try {
      const existing = loadWorkbenchState() || {};
      const lastPairByScope = existing.lastPairByScope && typeof existing.lastPairByScope === "object"
        ? { ...existing.lastPairByScope }
        : {};
      if (activePairKey) {
        lastPairByScope[workbenchScopeKey()] = activePairKey;
      }
      localStorage.setItem(WORKBENCH_STORAGE_KEY, JSON.stringify({
        toolMode: mode === "eraser" ? "eraser" : "trace",
        imageView: currentActiveImageView(),
        aiViewActive: Boolean(aiViewActive),
        zoom: Number(zoom) || 2,
        eraserRadius: Number(elements.eraserRadius?.value) || 8,
        snapRadius: Number(document.querySelector("#snapRadius")?.value) || 7,
        snapBias: Number(document.querySelector("#snapBias")?.value) || 4,
        showLowOverlay: Boolean(document.querySelector("#showLowOverlay")?.checked),
        showFactionOverlay: Boolean(document.querySelector("#showFactionOverlay")?.checked),
        mappingSearch,
        mappingDeduplicateFrames: Boolean(mappingDeduplicateFrames),
        lastPairByScope,
      }));
    } catch {
      // Ignore storage failures.
    }
  }

  savedWorkbenchState = loadWorkbenchState();
  if (savedWorkbenchState) {
    if (typeof savedWorkbenchState.mappingSearch === "string") {
      mappingSearch = savedWorkbenchState.mappingSearch;
    }
    if (typeof savedWorkbenchState.mappingDeduplicateFrames === "boolean") {
      mappingDeduplicateFrames = savedWorkbenchState.mappingDeduplicateFrames;
    }
  }

  function pairKey(pair) {
    return `${pair.leftId}:${pair.leftFrameIndex}`;
  }

  function viewStateParameter(name) {
    const hash = new URLSearchParams(location.hash.replace(/^#/, ""));
    return hash.has(name)
      ? hash.get(name)
      : new URLSearchParams(location.search).get(name);
  }

  function updateViewState(values) {
    const url = new URL(location.href);
    const hash = new URLSearchParams(url.hash.replace(/^#/, ""));
    for (const [key, value] of Object.entries(values)) {
      if (value === null || value === undefined || value === "") {
        hash.delete(key);
      } else {
        hash.set(key, String(value));
      }
    }
    for (const key of ["pair", "frame"]) {
      url.searchParams.delete(key);
    }
    if (hash.has("pair")) {
      hash.delete("frame");
    }
    url.hash = hash.toString() ? `#${hash.toString()}` : "";
    history.replaceState(null, "", url);
  }

  function requestedMappingName() {
    return new URLSearchParams(location.search).get("mapping") || "";
  }

  function requestedModId() {
    const explicit = new URLSearchParams(location.search).get("mod");
    if (explicit) return explicit.trim();
    const parts = requestedMappingName().split("/").filter(Boolean);
    return parts.length >= 3 ? parts[0] : "data";
  }

  function requestedConfigName() {
    const explicit = new URLSearchParams(location.search).get("config");
    if (explicit) return explicit.trim();
    const parts = requestedMappingName().split("/").filter(Boolean);
    return parts.length >= 3 ? parts[1] : "";
  }

  function isPortraitMapping() {
    const requested = requestedMappingName().toLowerCase();
    if (!requested) {
      return true;
    }
    if (requested.includes("creature small portraits") || requested.includes("cprsmall")) {
      return true;
    }
    const pair = mappingPairs.get(activePairKey);
    const leftItem = pair ? mappingLeftById.get(Number(pair.leftId)) : null;
    const rightItem = pair ? mappingRightById.get(Number(pair.rightId)) : null;
    const leftName = String(leftItem?.name || "").toLowerCase();
    const rightName = String(rightItem?.name || "").toLowerCase();
    return leftName.includes("cprsmall") || rightName.includes("twcrport");
  }

  function appendQuery(baseUrl, params) {
    const search = new URLSearchParams();
    for (const [k, v] of Object.entries(params || {})) {
      if (v !== undefined && v !== null && v !== "") {
        search.set(k, String(v));
      }
    }
    const qs = search.toString();
    if (!qs) {
      return baseUrl;
    }
    return baseUrl.includes("?") ? `${baseUrl}&${qs}` : `${baseUrl}?${qs}`;
  }

  function targetReferenceForPair(pair) {
    if (!pair) {
      return "";
    }
    const leftItem = mappingLeftById.get(Number(pair.leftId));
    if (!leftItem) {
      return "";
    }
    const ref = frameReference(leftItem, Number(pair.leftFrameIndex));
    const sourcePath = String(leftItem.sourcePath || "").trim();
    const name = String(leftItem.name || "").trim();
    if (sourcePath && name) {
      return `${sourcePath}|${name}:${ref.group}:${ref.frame}`;
    }
    return name || "";
  }

  function activeMappingQueryParams(pairKeyOverride = "") {
    const params = {};
    const mod = requestedModId();
    const config = requestedConfigName();
    const mapping = requestedMappingName().trim();
    if (mod) params.mod = mod;
    if (config) params.config = config;
    if (mapping) params.mapping = mapping;
    const key = pairKeyOverride || activePairKey || "";
    const pair = key ? mappingPairs.get(key) : null;
    const targetRef = targetReferenceForPair(pair);
    if (targetRef) {
      params.target = targetRef;
    }
    return params;
  }

  function scopedApiUrl(path, pairKeyOverride = "", extra = null) {
    const params = activeMappingQueryParams(pairKeyOverride);
    if (extra && typeof extra === "object") {
      Object.assign(params, extra);
    }
    return appendQuery(path, params);
  }

  const legacyMappingPairUrl = mappingPairUrl;
  mappingPairUrl = function mappingPairUrlWithScope(kind, pairKeyValue, frameValue) {
    return scopedApiUrl(
      legacyMappingPairUrl(kind, pairKeyValue, frameValue),
      pairKeyValue
    );
  };

  const legacyResolvePairKey = resolvePairKey;
  resolvePairKey = async function resolveActivePairKey() {
    if (activePairKey && mappingPairs.has(activePairKey)) {
      return activePairKey;
    }
    const direct = viewStateParameter("pair");
    if (direct && mappingPairs.has(direct)) {
      return direct;
    }
    return legacyResolvePairKey();
  };

  const legacyMaskFrameFor = maskFrameFor;
  maskFrameFor = function maskFrameForActivePair(frameValue) {
    if (activePairKey && mappingPairs.has(activePairKey)) {
      const pair = mappingPairs.get(activePairKey);
      const leftItem = mappingLeftById.get(Number(pair.leftId));
      const ref = frameReference(leftItem, Number(pair.leftFrameIndex));
      return Number(ref.frame);
    }
    if (requestedMappingName()) {
      return frameValue;
    }
    return legacyMaskFrameFor(frameValue);
  };

  function frameReference(item, frameIndex) {
    const reference = item?.frames?.[frameIndex];
    return {
      group: Number(reference?.group ?? 0),
      frame: Number(reference?.frame ?? frameIndex),
    };
  }

  function normalizePersistedMappings(data) {
    const leftItems = [];
    const rightItems = [];
    const pairs = [];

    for (const [index, group] of (data.groups ?? []).entries()) {
      const groupPairs = Array.isArray(group.pairs) ? group.pairs : [];
      if (groupPairs.length === 0) {
        continue;
      }
      const leftId = index;
      const rightId = index;
      const leftFrames = [];
      const rightFrames = [];
      for (const pair of groupPairs) {
        leftFrames[Number(pair.targetFrame)] = {
          group: Number(pair.targetGroup),
          frame: Number(pair.targetFrame),
        };
        rightFrames[Number(pair.sourceFrame)] = {
          group: Number(pair.sourceGroup),
          frame: Number(pair.sourceFrame),
        };
        pairs.push({
          leftId,
          leftFrameIndex: Number(pair.targetFrame),
          rightId,
          rightFrameIndex: Number(pair.sourceFrame),
          cutoutMode: pair.cutoutMode,
        });
      }
      leftItems.push({
        id: leftId,
        name: `${group.targetName} · ${group.name}`,
        mappingName: group.name,
        sourceFrameCount: Math.max(
          1,
          ...groupPairs.map((pair) => Number(pair.targetFrame) + 1)
        ),
        frames: leftFrames,
      });
      rightItems.push({
        id: rightId,
        name: group.sourceName,
        mappingName: group.name,
        sourceFrameCount: Math.max(
          1,
          ...groupPairs.map((pair) => Number(pair.sourceFrame) + 1)
        ),
        frames: rightFrames,
      });
    }

    return { leftItems, rightItems, pairs };
  }

  function mappingPairForCurrentFrame() {
    const activePair = mappingPairs.get(activePairKey) || null;
    if (activePair && Number(activePair.rightFrameIndex) === Number(frame)) {
      return activePair;
    }
    const activeItem = activePair
      ? mappingLeftById.get(Number(activePair.leftId))
      : null;
    const mappingName =
      activeItem?.mappingName || requestedMappingName();
    return Array.from(mappingPairs.values()).find((pair) => {
      if (Number(pair.rightFrameIndex) !== Number(frame)) {
        return false;
      }
      if (!mappingName) {
        return true;
      }
      const left = mappingLeftById.get(Number(pair.leftId));
      return String(left?.mappingName || "").toLocaleLowerCase()
        === mappingName.toLocaleLowerCase();
    }) ?? activePair;
  }

  function atlasThumb(kind, item, frameIndex) {
    const image = kind === "source" ? sourceImage : lowImage;
    if (!image) {
      return null;
    }
    const tileWidth = kind === "source" ? WIDTH : LOW_WIDTH;
    const tileHeight = kind === "source" ? HEIGHT : LOW_HEIGHT;
    const columns = kind === "source" ? COLUMNS : LOW_COLUMNS;
    const rows = kind === "source" ? ROWS : LOW_ROWS;
    const reference = frameReference(item, frameIndex);
    const column = reference.frame % columns;
    const row = Math.floor(reference.frame / columns);
    if (row < 0 || row >= rows) {
      return null;
    }
    const canvas = document.createElement("canvas");
    canvas.width = 29;
    canvas.height = 32;
    const context = canvas.getContext("2d");
    context.imageSmoothingEnabled = false;
    context.clearRect(0, 0, canvas.width, canvas.height);
    context.drawImage(
      image,
      column * tileWidth,
      row * tileHeight,
      tileWidth,
      tileHeight,
      0,
      0,
      canvas.width,
      canvas.height
    );
    return canvas;
  }

  function frameImageResolverForPanel(kind, item, frameIndex) {
    if (item?.resourcePath) {
      const mod = requestedModId() || "data";
      return `/api/images/${encodeURIComponent(mod)}/${encodeURIComponent(item.resourcePath)}?variant=atlas&tile=24&columns=16`;
    }
    return atlasThumb(kind, item, frameIndex);
  }

  function syncMappingPanel(pairOverride = null) {
    const pair = pairOverride || mappingPairForCurrentFrame();
    mappingPanel.setData({
      items: Array.from(mappingLeftById.values()),
      rightById: mappingRightById,
      pairs: mappingPairs,
      selectedId: pair ? Number(pair.leftId) : null,
      selectedFrame: pair ? Number(pair.leftFrameIndex) : 0,
      filter: "mapped",
      search: mappingSearch,
      deduplicateFrames: mappingDeduplicateFrames,
      showFilters: false,
      showSearch: true,
      showActions: false,
      expandSelectedOnly: false,
      lowConfidence: 0,
      showAiStatus: true,
      aiStatusByKey,
    });
  }

  async function selectPair(pair) {
    if (!pair) {
      return;
    }
    const nextPairKey = pairKey(pair);
    const samePair = nextPairKey === activePairKey;
    const nextFrame = Number(pair.rightFrameIndex);
    if (!samePair && hasUnsavedChanges()) {
      if (
        !window.confirm(
          `第 ${frame} 帧有未保存的轮廓修改。切换后会丢失这些修改，继续吗？`
        )
      ) {
        syncMappingPanel();
        return;
      }
    }
    activePairKey = nextPairKey;
    updateViewState({
      pair: activePairKey,
      frame: nextFrame,
    });
    // Reflect the newly selected row in the sidebar immediately so rapid
    // ArrowUp / ArrowDown navigation always advances from the latest selection.
    syncMappingPanel(pair);
    if (!samePair || nextFrame !== Number(frame)) {
      await loadFrame(nextFrame);
    }
    if (activePairKey !== nextPairKey) {
      return;
    }
    syncMappingPanel(pair);
    saveWorkbenchState();
  }

  mappingPanel.addEventListener("select", (event) => {
    if (event.detail?.fromFrame) {
      return;
    }
    const leftId = Number(event.detail.id);
    const currentPair = activePairKey ? mappingPairs.get(activePairKey) : null;
    if (currentPair && Number(currentPair.leftId) === leftId) {
      return;
    }
    const pair = Array.from(mappingPairs.values()).find(
      (candidate) => Number(candidate.leftId) === leftId
    );
    void selectPair(pair);
  });
  mappingPanel.addEventListener("select-frame", (event) => {
    const leftId = Number(event.detail.leftId);
    const frameIndex = Number(event.detail.frameIndex);
    void selectPair(mappingPairs.get(`${leftId}:${frameIndex}`));
  });
  mappingPanel.addEventListener("search-change", (event) => {
    mappingSearch = String(event.detail?.search || "");
    saveWorkbenchState();
  });
  mappingPanel.addEventListener("dedupe-change", (event) => {
    mappingDeduplicateFrames = Boolean(event.detail?.deduplicateFrames);
    saveWorkbenchState();
  });

  document.addEventListener("keydown", (event) => {
    if (
      event.defaultPrevented
      || event.ctrlKey
      || event.metaKey
      || event.altKey
      || (event.key !== "ArrowUp" && event.key !== "ArrowDown")
    ) {
      return;
    }
    const origin = typeof event.composedPath === "function"
      ? event.composedPath()[0]
      : event.target;
    if (
      origin instanceof HTMLInputElement
      || origin instanceof HTMLTextAreaElement
      || origin instanceof HTMLSelectElement
      || origin?.isContentEditable
    ) {
      return;
    }
    if (typeof mappingPanel.moveSelection === "function") {
      event.preventDefault();
      mappingPanel.moveSelection(event.key === "ArrowDown" ? 1 : -1);
    }
  });

  function createEmptyMapping(message) {
    mappingPanel.setData({
      items: [],
      rightById: new Map(),
      pairs: new Map(),
      selectedId: null,
      selectedFrame: 0,
      filter: "mapped",
      showFilters: false,
      showSearch: false,
      showActions: false,
      expandSelectedOnly: false,
      emptyText: message,
    });
  }

  function applyMappingData(data) {
    mappingDocumentProcess =
      data.process && typeof data.process === "object" ? { ...data.process } : {};
    mappingLeftById = new Map(
      (data.leftItems ?? []).map((item) => [Number(item.id), item])
    );
    mappingRightById = new Map(
      (data.rightItems ?? []).map((item) => [Number(item.id), item])
    );
    mappingPairs = new Map();
    for (const pair of data.pairs ?? []) {
      mappingPairs.set(pairKey(pair), pair);
    }
    const requestedPair = viewStateParameter("pair");
    const savedPair = savedWorkbenchState?.lastPairByScope?.[workbenchScopeKey()] || "";
    if (requestedPair && mappingPairs.has(requestedPair)) {
      activePairKey = requestedPair;
    } else if (savedPair && mappingPairs.has(savedPair)) {
      activePairKey = savedPair;
    } else {
      const requestedMapping = requestedMappingName();
      const item = Array.from(mappingLeftById.values()).find(
        (candidate) =>
          String(candidate.mappingName || "").toLocaleLowerCase()
          === requestedMapping.toLocaleLowerCase()
      );
      const pair = item
        ? Array.from(mappingPairs.values()).find(
          (candidate) => Number(candidate.leftId) === Number(item.id)
        )
        : null;
      if (pair) {
        activePairKey = pairKey(pair);
      } else {
        const firstPair = mappingPairs.values().next().value || null;
        if (firstPair) {
          activePairKey = pairKey(firstPair);
        }
      }
    }
    const pair = mappingPairs.get(activePairKey);
    syncMappingPanel();
    if (pair && sourceImage && lowImage) {
      void loadFrame(Number(pair.rightFrameIndex));
    }
    void refreshAllAiStatuses();
  }

  function mappingDataUrl() {
    const url = new URL(MAPPING_DATA_URL, location.origin);
    const requested = requestedMappingName().trim();
    if (requested) {
      const parts = requested.split("/").filter(Boolean);
      if (parts.length >= 3) {
        url.searchParams.set("mod", parts[0]);
        url.searchParams.set("config", parts[1]);
        url.searchParams.set("mapping", parts.slice(2).join("/"));
      } else {
        const mod = requestedModId();
        const config = requestedConfigName();
        if (mod) url.searchParams.set("mod", mod);
        if (config) url.searchParams.set("config", config);
        url.searchParams.set("mapping", requested);
      }
    }
    return url.toString();
  }

  function pollingMappingData() {
    const generation = ++loadGeneration;
    const load = async () => {
      try {
        const response = await fetch(mappingDataUrl(), { cache: "no-store" });
        if (!response.ok) {
          throw new Error(`HTTP ${response.status}`);
        }
        const data = await response.json();
        if (generation !== loadGeneration) {
          return;
        }
        if (data.scanning) {
          setTimeout(load, 500);
          return;
        }
        if (data.error) {
          throw new Error(data.error);
        }
        let applied = {
          leftItems: Array.isArray(data.leftItems) ? data.leftItems : [],
          rightItems: Array.isArray(data.rightItems) ? data.rightItems : [],
          pairs: Array.isArray(data.pairs) ? data.pairs : [],
          process: data.process && typeof data.process === "object" ? data.process : {},
        };
        if (applied.pairs.length === 0) {
          const persistedResponse = await fetch(PERSISTED_MAPPING_URL, {
            cache: "no-store",
          });
          if (persistedResponse.ok) {
            applied = normalizePersistedMappings(
              await persistedResponse.json()
            );
          }
        }
        applyMappingData(applied);
      } catch (error) {
        createEmptyMapping(cwT("mappingLoadFailed", { error: error.message }));
      }
    };
    void load();
  }

  const sourceImagePanel = document.createElement("div");
  sourceImagePanel.className = "field ai-source-field";
  const existingFooterAiStatus = document.querySelector("#aiImageStatus");
  sourceImagePanel.innerHTML = `
    <span class="field-label">${cwT("imageSourceLabel")}</span>
    <div class="view-tabs ai-source-tabs" role="group" aria-label="${cwT("imageSourceLabel")}">
      <button id="sourceImageViewButton" type="button" class="is-active" aria-pressed="true">${cwT("origSource")}</button>
      <button id="aiImageViewButton" type="button" aria-pressed="false">${cwT("genAiHd")}</button>
    </div>
    <div class="ai-source-actions">
      <button id="generateAllAiButton" type="button">${cwT("genAll")}</button>
    </div>
    ${existingFooterAiStatus ? "" : '<div id="aiImageStatus" class="ai-source-status" role="status"></div>'}
  `;
  const viewTabs = document.querySelector(".display-panel .view-tabs");
  viewTabs?.insertAdjacentElement("afterend", sourceImagePanel);
  const sourceImageViewButton = sourceImagePanel.querySelector(
    "#sourceImageViewButton"
  );
  const aiImageViewButton = sourceImagePanel.querySelector(
    "#aiImageViewButton"
  );
  const generateAllAiButton = sourceImagePanel.querySelector(
    "#generateAllAiButton"
  );
  const aiImageStatus = existingFooterAiStatus
    || sourceImagePanel.querySelector("#aiImageStatus");
  const canvasStage = document.querySelector("#canvasStage");
  let aiPreviewImage = null;
  let aiViewActive = Boolean(savedWorkbenchState?.aiViewActive);
  let aiJobId = "";
  let aiPollTimer = null;
  let aiContextKey = "";
  let aiState = "missing";
  let aiStatusMessage = "";

  function aiStatusCount(state) {
    let count = 0;
    for (const value of aiStatusByKey.values()) {
      if (value === state) {
        ++count;
      }
    }
    return count;
  }

  function setAiStatus(pair, state) {
    if (!pair) {
      return;
    }
    aiStatusByKey.set(pair, state);
    mappingPanel.setData({
      showAiStatus: true,
      aiStatusByKey,
    });
    syncGenerateAllButton();
  }

  function syncGenerateAllButton() {
    const total = mappingPairs.size;
    const ready = aiStatusCount("ready");
    const pending = aiStatusCount("queued") + aiStatusCount("running");
    generateAllAiButton.disabled = total === 0 || aiGenerateAllActive;
    generateAllAiButton.dataset.busy = String(aiGenerateAllActive);
    if (aiGenerateAllActive) {
      generateAllAiButton.textContent =
        cwT("genAllBusy", { ready, total })
        + (pending > 0 ? "..." : "");
    } else {
      generateAllAiButton.textContent = cwT("genAll");
    }
    generateAllAiButton.title = total === 0
      ? cwT("genAllNoneTitle")
      : cwT("genAllTitle", { total });
  }

  function currentAiPairKey() {
    return activePairKey
      || viewStateParameter("pair")
      || "";
  }

  function highResApiUrl(kind, pair, frameValue) {
    return scopedApiUrl(
      `api/highres-${kind}/${encodeURIComponent(pair)}/${frameValue}`,
      pair
    );
  }

  function syncAiControls() {
    const busy = ["checking", "loading", "queued", "running"].includes(
      aiState
    );
    sourceImageViewButton.classList.toggle("is-active", !aiViewActive);
    sourceImageViewButton.setAttribute(
      "aria-pressed",
      String(!aiViewActive)
    );
    aiImageViewButton.classList.toggle("is-active", aiViewActive);
    aiImageViewButton.setAttribute("aria-pressed", String(aiViewActive));
    aiImageViewButton.dataset.busy = String(busy);
    aiImageViewButton.disabled = busy;
    aiImageViewButton.textContent = aiState === "ready"
      ? cwT("aiHd")
      : busy
        ? cwT("generating")
        : aiState === "failed"
          ? cwT("retryAiHd")
          : cwT("genAiHd");
    aiImageStatus.textContent = aiStatusMessage;
    aiImageStatus.dataset.state = aiState;
    if (canvasStage) {
      canvasStage.dataset.aiBusy = String(busy && aiViewActive);
    }
    syncGenerateAllButton();
  }

  function stopAiPolling() {
    if (aiPollTimer !== null) {
      clearTimeout(aiPollTimer);
      aiPollTimer = null;
    }
  }

  function stopGenerateAllPolling() {
    if (aiGenerateAllTimer !== null) {
      clearTimeout(aiGenerateAllTimer);
      aiGenerateAllTimer = null;
    }
  }

  function finishGenerateAll(success, message) {
    aiGenerateAllActive = false;
    stopGenerateAllPolling();
    aiStatusMessage = message;
    syncAiControls();
    if (success && aiViewActive) {
      void refreshAiStatus({ autoGenerate: false });
    }
  }

  function scheduleGenerateAllPolling() {
    stopGenerateAllPolling();
    if (!aiGenerateAllActive) {
      return;
    }
    aiGenerateAllTimer = setTimeout(() => {
      void refreshAllAiStatuses();
    }, 700);
  }

  async function refreshAllAiStatuses() {
    if (aiStatusesLoading || mappingPairs.size === 0) {
      return;
    }
    aiStatusesLoading = true;
    try {
      const response = await fetch(scopedApiUrl("api/highres-statuses"), {
        cache: "no-store",
      });
      const data = await response.json();
      if (!response.ok) {
        throw new Error(data.error || `HTTP ${response.status}`);
      }
      const statuses = new Map();
      for (const key of mappingPairs.keys()) {
        statuses.set(key, data.statuses?.[key] || "missing");
      }
      aiStatusByKey = statuses;
      mappingPanel.setData({
        showAiStatus: true,
        aiStatusByKey,
      });
      syncGenerateAllButton();

      if (aiGenerateAllActive) {
        const total = mappingPairs.size;
        const ready = aiStatusCount("ready");
        const failed = aiStatusCount("failed");
        if (ready === total) {
          finishGenerateAll(true, cwT("genAllDone", { ready, total }));
        } else if (failed > 0 && ready + failed === total) {
          finishGenerateAll(
            false,
            cwT("genAllIncomplete", { ready, total, failed })
          );
        } else {
          aiStatusMessage = cwT("genAllRunning", { ready, total });
          syncAiControls();
          scheduleGenerateAllPolling();
        }
      }
    } catch (error) {
      if (aiGenerateAllActive) {
        if (Date.now() - aiGenerateAllStartedAt > 10 * 60 * 1000) {
          finishGenerateAll(
            false,
            cwT("genAllStatusErr", { error: error.message })
          );
        } else {
          scheduleGenerateAllPolling();
        }
      }
    } finally {
      aiStatusesLoading = false;
    }
  }

  async function startGenerateAll() {
    if (aiGenerateAllActive || mappingPairs.size === 0) {
      return;
    }
    aiGenerateAllActive = true;
    aiGenerateAllStartedAt = Date.now();
    for (const [key, state] of aiStatusByKey) {
      if (state !== "ready") {
        aiStatusByKey.set(key, "queued");
      }
    }
    mappingPanel.setData({
      showAiStatus: true,
      aiStatusByKey,
    });
    aiStatusMessage = cwT("genAllSubmitting");
    syncAiControls();
    try {
      const response = await fetch(scopedApiUrl("api/highres-generate-all"), {
        method: "POST",
      });
      const data = await response.json();
      if (!response.ok) {
        throw new Error(data.error || `HTTP ${response.status}`);
      }
      const total = Number(data.total ?? mappingPairs.size);
      const ready = Number(data.ready ?? 0);
      const submitted = Number(data.submitted ?? 0);
      const failed = Number(data.failed ?? 0);
      if (ready === total && submitted === 0) {
        finishGenerateAll(true, cwT("genAllReady", { ready, total }));
      } else if (failed > 0 && ready + failed === total && submitted === 0) {
        finishGenerateAll(
          false,
          cwT("genAllIncomplete", { ready, total, failed })
        );
      } else {
        aiStatusMessage = cwT("genAllSubmitted", { submitted });
        syncAiControls();
        scheduleGenerateAllPolling();
      }
    } catch (error) {
      finishGenerateAll(false, cwT("genAllSubmitErr", { error: error.message }));
    }
  }

  function loadAiPreview(pair, frameValue) {
    aiState = "loading";
    aiStatusMessage = cwT("aiLoading");
    syncAiControls();
    const image = new Image();
    image.addEventListener("load", () => {
      if (`${currentAiPairKey()}:${frame}` !== `${pair}:${frameValue}`) {
        return;
      }
      aiPreviewImage = image;
      aiState = "ready";
      aiStatusMessage = cwT("aiCacheReady");
      setAiStatus(pair, "ready");
      syncAiControls();
      if (aiViewActive) {
        render();
      }
    }, { once: true });
    image.addEventListener("error", () => {
      aiState = "failed";
      aiStatusMessage = cwT("aiImgReadErr");
      setAiStatus(pair, "failed");
      syncAiControls();
      render();
    }, { once: true });
    image.src = appendQuery(
      highResApiUrl("image", pair, frameValue),
      { t: Date.now() }
    );
  }

  async function refreshAiStatus({ autoGenerate = false } = {}) {
    const pair = currentAiPairKey();
    if (!pair) {
      aiState = aiViewActive ? "failed" : "missing";
      aiStatusMessage = cwT("noMappingYet");
      syncAiControls();
      return;
    }
    const statusContextKey = `${pair}:${frame}`;
    try {
      const response = await fetch(
        highResApiUrl("status", pair, frame),
        { cache: "no-store" }
      );
      const data = await response.json();
      if (!response.ok) {
        throw new Error(data.error || `HTTP ${response.status}`);
      }
      if (statusContextKey !== aiContextKey) {
        return;
      }
      if (data.state === "ready") {
        loadAiPreview(pair, frame);
      } else if (["queued", "running"].includes(data.state)) {
        aiState = data.state;
        aiStatusMessage = data.state === "running"
          ? cwT("aiCoreRunning")
          : cwT("aiQueued");
        setAiStatus(pair, data.state);
        syncAiControls();
      } else if (autoGenerate && aiViewActive) {
        await startAiGeneration({ automatic: true });
      } else {
        aiState = "missing";
        aiStatusMessage = cwT("showingOrigSource");
        setAiStatus(pair, "missing");
        syncAiControls();
      }
    } catch (error) {
      aiState = "failed";
      aiStatusMessage = cwT("aiStatusErr", { error: error.message });
      setAiStatus(pair, "failed");
      syncAiControls();
    }
  }

  async function pollAiJob() {
    if (!aiJobId) {
      return;
    }
    const jobId = aiJobId;
    const jobContextKey = aiContextKey;
    try {
      const response = await fetch(
        `api/highres-jobs/${encodeURIComponent(jobId)}`,
        { cache: "no-store" }
      );
      const data = await response.json();
      if (!response.ok) {
        throw new Error(data.error || `HTTP ${response.status}`);
      }
      if (jobContextKey !== aiContextKey || aiJobId !== jobId) {
        return;
      }
      if (data.state === "ready") {
        aiJobId = "";
        aiState = "loading";
        aiStatusMessage = cwT("aiDoneLoading");
        syncAiControls();
        await refreshAiStatus({ autoGenerate: false });
        return;
      }
      if (data.state === "failed") {
        aiJobId = "";
        aiState = "failed";
        aiStatusMessage = data.error || cwT("aiGenFailed");
        setAiStatus(
          jobContextKey.slice(0, jobContextKey.lastIndexOf(":")),
          "failed"
        );
        syncAiControls();
        return;
      }
      aiState = data.state;
      aiStatusMessage = data.state === "running"
        ? cwT("aiCoreRunning")
        : cwT("aiWaitingCore");
      setAiStatus(
        jobContextKey.slice(0, jobContextKey.lastIndexOf(":")),
        data.state
      );
      syncAiControls();
      aiPollTimer = setTimeout(() => void pollAiJob(), 500);
    } catch (error) {
      if (aiJobId !== jobId) {
        return;
      }
      aiState = "failed";
      aiStatusMessage = cwT("aiJobErr", { error: error.message });
      syncAiControls();
    }
  }

  async function startAiGeneration({ automatic = false } = {}) {
    const pair = currentAiPairKey();
    if (!pair) {
      aiStatusMessage = cwT("noMappingYet");
      syncAiControls();
      return;
    }
    stopAiPolling();
    const generationContextKey = `${pair}:${frame}`;
    aiJobId = "";
    aiViewActive = true;
    aiState = "checking";
    aiStatusMessage = automatic
      ? cwT("aiAutoGen")
      : cwT("aiSubmitting");
    setAiStatus(pair, "queued");
    syncAiControls();
    render();
    try {
      const response = await fetch(
        highResApiUrl("generate", pair, frame),
        { method: "POST" }
      );
      const data = await response.json();
      if (!response.ok) {
        throw new Error(data.error || `HTTP ${response.status}`);
      }
      if (generationContextKey !== aiContextKey) {
        return;
      }
      aiJobId = data.jobId || "";
      aiState = data.state || "queued";
      setAiStatus(pair, aiState);
      aiStatusMessage = aiState === "ready"
        ? cwT("aiCacheLoading")
        : automatic
          ? cwT("aiAutoRunning")
          : cwT("aiStarted");
      syncAiControls();
      if (aiState === "ready") {
        await refreshAiStatus({ autoGenerate: false });
      } else {
        void pollAiJob();
      }
    } catch (error) {
      aiState = "failed";
      aiStatusMessage = cwT("aiGenErr", { error: error.message });
      setAiStatus(pair, "failed");
      syncAiControls();
    }
  }

  function syncAiContext() {
    const pair = currentAiPairKey();
    const key = `${pair}:${frame}`;
    if (key === aiContextKey) {
      return;
    }
    aiContextKey = key;
    stopAiPolling();
    aiJobId = "";
    aiPreviewImage = null;
    aiState = aiViewActive ? "checking" : "missing";
    aiStatusMessage = aiViewActive
      ? cwT("aiCheckingCache")
      : cwT("showingOrigSource");
    syncAiControls();
    render();
    void refreshAiStatus({ autoGenerate: aiViewActive });
  }

  sourceImageViewButton.addEventListener("click", () => {
    aiViewActive = false;
    syncAiControls();
    render();
    saveWorkbenchState();
  });
  aiImageViewButton.addEventListener("click", () => {
    if (aiState === "ready" && aiPreviewImage) {
      aiViewActive = true;
      syncAiControls();
      render();
      saveWorkbenchState();
      return;
    }
    if (["checking", "loading", "queued", "running"].includes(aiState)) {
      return;
    }
    aiViewActive = true;
    syncAiControls();
    render();
    saveWorkbenchState();
    void startAiGeneration({ automatic: aiState !== "failed" });
  });
  generateAllAiButton.addEventListener("click", () => {
    void startGenerateAll();
  });
  const PREVIEW_RENDERING_STORAGE_KEY = "aihd.studio.previewRendering.v1";
  const PREVIEW_RENDERING_EVENT = "vcmi-preview-rendering-change";

  function normalizePreviewRendering(value) {
    return value === "smooth" ? "smooth" : "pixelated";
  }

  let previewRenderingMode = "pixelated";
  try {
    previewRenderingMode = normalizePreviewRendering(
      localStorage.getItem(PREVIEW_RENDERING_STORAGE_KEY)
    );
  } catch {
    previewRenderingMode = "pixelated";
  }

  function applyPreviewRenderingUi() {
    const workspaceEl = document.querySelector("#workspace");
    if (workspaceEl) {
      workspaceEl.dataset.previewRendering = previewRenderingMode;
    }
    for (const btn of document.querySelectorAll(".rendering-group button[data-rendering]")) {
      const active = btn.dataset.rendering === previewRenderingMode;
      btn.classList.toggle("is-active", active);
      btn.setAttribute("aria-pressed", String(active));
    }
  }

  function setPreviewRenderingMode(nextMode, { broadcast = true, rerender = true } = {}) {
    const normalized = normalizePreviewRendering(nextMode);
    const changed = previewRenderingMode !== normalized;
    previewRenderingMode = normalized;
    applyPreviewRenderingUi();
    if (broadcast && changed) {
      try {
        localStorage.setItem(PREVIEW_RENDERING_STORAGE_KEY, normalized);
      } catch {
        // Ignore storage errors.
      }
      try {
        window.dispatchEvent(
          new CustomEvent(PREVIEW_RENDERING_EVENT, {
            detail: { mode: normalized },
          })
        );
      } catch {
        // Ignore event dispatch errors.
      }
    }
    if (rerender && changed) {
      extractLowReference();
      render();
    }
  }

  const originalRenderImage = renderImage;
  renderImage = function renderImageWithAiPreview() {
    originalRenderImage();
    if (aiViewActive && aiPreviewImage && imageView !== "mask") {
      imageContext.clearRect(0, 0, WIDTH, HEIGHT);
      const smooth = previewRenderingMode === "smooth";
      imageContext.imageSmoothingEnabled = smooth;
      if (smooth) {
        imageContext.imageSmoothingQuality = "high";
      }
      imageContext.drawImage(aiPreviewImage, 0, 0, WIDTH, HEIGHT);
      if (imageView === "cutout") {
        const output = imageContext.getImageData(0, 0, WIDTH, HEIGHT);
        for (let index = 0; index < contourMask.length; index += 1) {
          const alpha = index * 4 + 3;
          output.data[alpha] = Math.round(
            output.data[alpha] * contourMask[index] / 255
          );
        }
        imageContext.putImageData(output, 0, 0);
      }
    }
  };
  syncAiControls();
  const originalSyncMappingPanel = syncMappingPanel;
  syncMappingPanel = function syncMappingPanelWithAiSource() {
    originalSyncMappingPanel();
    syncAiContext();
  };

  const pairImageCache = new Map();
  let pairImageLoadSeq = 0;
  let activePairSourceImage = null;
  let activePairTargetImage = null;
  let activePairImageKey = "";
  let activePairTrimCacheKey = "";
  let activePairTrimRect = null;

  function effectivePairProcess(pair) {
    const doc = mappingDocumentProcess && typeof mappingDocumentProcess === "object"
      ? mappingDocumentProcess
      : {};
    const own = pair?.process && typeof pair.process === "object"
      ? pair.process
      : {};
    return { ...doc, ...own };
  }

  function resolvePairFitSpec(process) {
    const algorithm = String(process?.algorithm || "").trim();
    const cutout = String(process?.cutout || "").trim().toUpperCase();
    const explicitFit = String(process?.fit || "").trim();
    if (algorithm === "special.adventure-frame") {
      return { mode: "fill", label: "ADVENTURE FIT" };
    }
    if (!explicitFit && algorithm === "special.upscale-crop-fit") {
      return { mode: "cover", label: "CROP FIT" };
    }
    if (!explicitFit && process?.crop && typeof process.crop === "object") {
      return { mode: "crop", label: "CROP" };
    }
    if (!explicitFit && algorithm === "special.foreground" && cutout !== "MANUAL") {
      const rule = String(process?.metadata?.rule || "").trim().toLowerCase();
      if (rule === "imrl" || rule === "ilck") {
        if (process?.metadata?.preserveAspectRatio === true) {
          return { mode: "contain", label: "ASPECT FIT" };
        }
        return { mode: "width-fit", label: "WIDTH FIT" };
      }
    }
    const configured = explicitFit || "ASPECT_FIT";
    const normalized = configured
      .toUpperCase()
      .replaceAll("-", "_")
      .replaceAll(" ", "_");
    if (normalized === "STRETCH" || normalized === "FILL") {
      return { mode: "fill", label: "STRETCH" };
    }
    if (normalized === "WIDTH_FIT" || normalized === "FIT_WIDTH") {
      return { mode: "width-fit", label: "WIDTH FIT" };
    }
    if (
      normalized === "COVER"
      || normalized === "CROP"
      || normalized === "CROP_FIT"
    ) {
      return { mode: "cover", label: "COVER" };
    }
    if (
      typeof process?.trim === "number"
      && Number.isInteger(process.trim)
      && process.trim >= 0
      && process.trim <= 255
    ) {
      return { mode: "trim-contain", label: "TRIM FIT" };
    }
    return { mode: "contain", label: "ASPECT FIT" };
  }

  function computeSourceTrimBounds(image, threshold) {
    const width = Math.max(1, image.naturalWidth || image.width || 1);
    const height = Math.max(1, image.naturalHeight || image.height || 1);
    const cacheKey = `${activePairImageKey}:${width}x${height}:${threshold}`;
    if (activePairTrimCacheKey === cacheKey && activePairTrimRect) {
      return activePairTrimRect;
    }
    try {
      const probe = document.createElement("canvas");
      probe.width = width;
      probe.height = height;
      const ctx = probe.getContext("2d", { willReadFrequently: true });
      ctx.drawImage(image, 0, 0);
      const pixels = ctx.getImageData(0, 0, width, height).data;
      let left = width;
      let top = height;
      let right = -1;
      let bottom = -1;
      for (let y = 0; y < height; ++y) {
        for (let x = 0; x < width; ++x) {
          if (pixels[(y * width + x) * 4 + 3] <= threshold) {
            continue;
          }
          if (x < left) left = x;
          if (y < top) top = y;
          if (x > right) right = x;
          if (y > bottom) bottom = y;
        }
      }
      if (right >= left && bottom >= top) {
        activePairTrimCacheKey = cacheKey;
        activePairTrimRect = {
          x: left,
          y: top,
          width: right - left + 1,
          height: bottom - top + 1,
        };
        return activePairTrimRect;
      }
    } catch {
      // Ignore canvas readback failures.
    }
    return { x: 0, y: 0, width, height };
  }

  function activePairGeometry() {
    if (
      !activePairKey
      || !mappingPairs.has(activePairKey)
      || activePairImageKey !== activePairKey
      || !activePairSourceImage
      || !activePairTargetImage
    ) {
      return null;
    }
    const pair = mappingPairs.get(activePairKey);
    const proc = effectivePairProcess(pair);
    const srcW = Math.max(
      1,
      activePairSourceImage.naturalWidth || activePairSourceImage.width || WIDTH
    );
    const srcH = Math.max(
      1,
      activePairSourceImage.naturalHeight || activePairSourceImage.height || HEIGHT
    );
    const tgtW = Math.max(
      1,
      activePairTargetImage.naturalWidth || activePairTargetImage.width || WIDTH
    );
    const tgtH = Math.max(
      1,
      activePairTargetImage.naturalHeight || activePairTargetImage.height || HEIGHT
    );

    const rawCrop = proc?.crop;
    if (
      rawCrop
      && typeof rawCrop === "object"
      && Number.isFinite(Number(rawCrop.width))
      && Number.isFinite(Number(rawCrop.height))
      && Number(rawCrop.width) > 0
      && Number(rawCrop.height) > 0
    ) {
      const cx = Number(rawCrop.x) || 0;
      const cy = Number(rawCrop.y) || 0;
      const cw = Number(rawCrop.width);
      const ch = Number(rawCrop.height);
      const boxNorm = {
        x: cx / srcW,
        y: cy / srcH,
        w: cw / srcW,
        h: ch / srcH,
      };
      return {
        srcW,
        srcH,
        tgtW,
        tgtH,
        mode: "crop",
        label: `CROP ${Math.round(cw)}×${Math.round(ch)}`,
        boxNorm,
        targetScaleW: cw / srcW,
        targetScaleH: ch / srcH,
        isCropped:
          boxNorm.x > 0.002
          || boxNorm.y > 0.002
          || boxNorm.x + boxNorm.w < 0.998
          || boxNorm.y + boxNorm.h < 0.998,
      };
    }

    const fit = resolvePairFitSpec(proc);
    let boxNorm = { x: 0, y: 0, w: 1, h: 1 };
    let targetScaleW = 1;
    let targetScaleH = 1;

    if (fit.mode === "cover") {
      const s = Math.max(tgtW / srcW, tgtH / srcH);
      const visW = tgtW / s;
      const visH = tgtH / s;
      boxNorm = {
        x: (1 - visW / srcW) / 2,
        y: (1 - visH / srcH) / 2,
        w: visW / srcW,
        h: visH / srcH,
      };
      targetScaleW = boxNorm.w;
      targetScaleH = boxNorm.h;
    } else if (fit.mode === "trim-contain") {
      const threshold = Math.max(0, Math.min(255, Math.trunc(Number(proc.trim))));
      const trim = computeSourceTrimBounds(activePairSourceImage, threshold);
      const s = Math.min(tgtW / trim.width, tgtH / trim.height);
      const visW = tgtW / s;
      const visH = tgtH / s;
      const centerX = trim.x + trim.width / 2;
      const centerY = trim.y + trim.height / 2;
      boxNorm = {
        x: (centerX - visW / 2) / srcW,
        y: (centerY - visH / 2) / srcH,
        w: visW / srcW,
        h: visH / srcH,
      };
      targetScaleW = boxNorm.w;
      targetScaleH = boxNorm.h;
    } else if (fit.mode === "width-fit") {
      const sx = tgtW / srcW;
      if (srcH * sx <= tgtH + 0.001) {
        const visH = tgtH / sx;
        boxNorm = {
          x: 0,
          y: (1 - visH / srcH) / 2,
          w: 1,
          h: visH / srcH,
        };
        targetScaleW = 1;
        targetScaleH = boxNorm.h;
      } else {
        boxNorm = { x: 0, y: 0, w: 1, h: 1 };
        targetScaleW = 1;
        targetScaleH = (tgtH / tgtW) * (srcW / srcH);
      }
    } else if (fit.mode === "fill") {
      boxNorm = { x: 0, y: 0, w: 1, h: 1 };
      const s = Math.min(srcW / tgtW, srcH / tgtH);
      targetScaleW = (tgtW * s) / srcW;
      targetScaleH = (tgtH * s) / srcH;
    } else {
      // ASPECT_FIT / contain
      const s = Math.min(tgtW / srcW, tgtH / srcH);
      const visW = tgtW / s;
      const visH = tgtH / s;
      boxNorm = {
        x: (1 - visW / srcW) / 2,
        y: (1 - visH / srcH) / 2,
        w: visW / srcW,
        h: visH / srcH,
      };
      targetScaleW = boxNorm.w;
      targetScaleH = boxNorm.h;
    }

    return {
      srcW,
      srcH,
      tgtW,
      tgtH,
      mode: fit.mode,
      label: fit.label,
      boxNorm,
      targetScaleW,
      targetScaleH,
      isCropped:
        boxNorm.x > 0.002
        || boxNorm.y > 0.002
        || boxNorm.x + boxNorm.w < 0.998
        || boxNorm.y + boxNorm.h < 0.998,
    };
  }

  function loadCachedPairImage(url) {
    if (!url) {
      return Promise.resolve(null);
    }
    const cached = pairImageCache.get(url);
    if (cached) {
      return cached;
    }
    const promise = loadImage(url).catch(() => {
      pairImageCache.delete(url);
      return null;
    });
    pairImageCache.set(url, promise);
    return promise;
  }

  function syncFactionReferenceVisibility() {
    const showFaction = isPortraitMapping();
    const factionPanel = elements.factionBackgroundCanvas?.closest(".reference-panel");
    if (factionPanel) {
      factionPanel.hidden = !showFaction;
    }
    requestAnimationFrame(() => updateZoom());
    if (!showFaction) {
      factionBackgroundContext.clearRect(0, 0, WIDTH, HEIGHT);
      factionBackgroundPixels = new Uint8ClampedArray(WIDTH * HEIGHT * 4);
      if (elements.showFactionOverlay) {
        elements.showFactionOverlay.checked = false;
      }
    }
  }

  const legacyExtractTile = extractTile;
  extractTile = function extractTileForActivePair(image) {
    if (activePairKey && mappingPairs.has(activePairKey)) {
      sourceContext.clearRect(0, 0, WIDTH, HEIGHT);
      if (activePairImageKey === activePairKey && activePairSourceImage) {
        const smooth = previewRenderingMode === "smooth";
        sourceContext.imageSmoothingEnabled = smooth;
        if (smooth) {
          sourceContext.imageSmoothingQuality = "high";
        }
        sourceContext.drawImage(activePairSourceImage, 0, 0, WIDTH, HEIGHT);
        return sourceContext.getImageData(0, 0, WIDTH, HEIGHT).data;
      }
      if (!isPortraitMapping()) {
        return sourceContext.getImageData(0, 0, WIDTH, HEIGHT).data;
      }
    }
    return legacyExtractTile(image);
  };

  const legacyExtractLowReference = extractLowReference;
  extractLowReference = function extractLowReferenceForActivePair() {
    const lowTitleEl = document.querySelector("#lowReferenceTitle");
    if (activePairKey && mappingPairs.has(activePairKey)) {
      lowScaledContext.clearRect(0, 0, WIDTH, HEIGHT);
      if (activePairImageKey === activePairKey && activePairTargetImage) {
        const geom = activePairGeometry();
        const srcW = Math.max(
          1,
          activePairTargetImage.naturalWidth || activePairTargetImage.width || WIDTH
        );
        const srcH = Math.max(
          1,
          activePairTargetImage.naturalHeight || activePairTargetImage.height || HEIGHT
        );
        const box = geom?.boxNorm || { x: 0, y: 0, w: 1, h: 1 };
        const drawX = box.x * WIDTH;
        const drawY = box.y * HEIGHT;
        const drawW = Math.max(1, box.w * WIDTH);
        const drawH = Math.max(1, box.h * HEIGHT);

        lowScaledContext.imageSmoothingEnabled = false;
        lowScaledContext.drawImage(
          activePairTargetImage,
          0,
          0,
          srcW,
          srcH,
          drawX,
          drawY,
          drawW,
          drawH
        );

        if (elements.lowCanvas.width !== srcW) {
          elements.lowCanvas.width = srcW;
        }
        if (elements.lowCanvas.height !== srcH) {
          elements.lowCanvas.height = srcH;
        }
        lowContext.clearRect(0, 0, srcW, srcH);
        const smoothLow = previewRenderingMode === "smooth";
        lowContext.imageSmoothingEnabled = smoothLow;
        if (smoothLow) {
          lowContext.imageSmoothingQuality = "high";
        }
        lowContext.drawImage(activePairTargetImage, 0, 0, srcW, srcH);

        if (lowTitleEl) {
          const modeSuffix = geom?.label ? ` · ${geom.label}` : "";
          lowTitleEl.textContent = cwLang() === "en"
            ? `Low-res Reference ${srcW} × ${srcH}${modeSuffix}`
            : `低清参考图 ${srcW} × ${srcH}${modeSuffix}`;
        }
        const lowPixels = lowScaledContext.getImageData(0, 0, WIDTH, HEIGHT).data;
        lowMask = new Uint8ClampedArray(WIDTH * HEIGHT);
        for (let i = 0; i < lowMask.length; i += 1) {
          lowMask[i] = lowPixels[i * 4 + 3];
        }
        requestAnimationFrame(() => updateZoom());
        return;
      }
      if (!isPortraitMapping()) {
        if (elements.lowCanvas.width !== WIDTH) elements.lowCanvas.width = WIDTH;
        if (elements.lowCanvas.height !== HEIGHT) elements.lowCanvas.height = HEIGHT;
        lowContext.clearRect(0, 0, WIDTH, HEIGHT);
        lowMask = new Uint8ClampedArray(WIDTH * HEIGHT);
        return;
      }
    }
    if (elements.lowCanvas.width !== WIDTH) elements.lowCanvas.width = WIDTH;
    if (elements.lowCanvas.height !== HEIGHT) elements.lowCanvas.height = HEIGHT;
    lowContext.clearRect(0, 0, WIDTH, HEIGHT);
    return legacyExtractLowReference();
  };

  const legacyExtractFactionBackground = extractFactionBackground;
  extractFactionBackground = function extractFactionBackgroundForActivePair() {
    syncFactionReferenceVisibility();
    if (!isPortraitMapping()) {
      return;
    }
    return legacyExtractFactionBackground();
  };

  function nativeTargetImageUrl(pairKeyValue) {
    const pair = pairKeyValue ? mappingPairs.get(pairKeyValue) : null;
    const leftItem = pair ? mappingLeftById.get(Number(pair.leftId)) : null;
    if (!leftItem?.resourcePath) {
      return "";
    }
    const mod = requestedModId() || "data";
    const config = requestedConfigName();
    const isMultiFrame = Boolean(
      leftItem.animation
      || Number(leftItem.sourceFrameCount || 1) > 1
      || (Array.isArray(leftItem.frames) && leftItem.frames.length > 0)
      || String(leftItem.name || "").toLowerCase().endsWith(".def")
    );
    let resource = leftItem.resourcePath;
    if (isMultiFrame) {
      const ref = frameReference(leftItem, Number(pair.leftFrameIndex));
      resource = `${leftItem.resourcePath}*${ref.group}_${ref.frame}`;
    }
    return appendQuery(
      `/api/images/${encodeURIComponent(mod)}/${encodeURIComponent(resource)}`,
      { config, variant: "original" }
    );
  }

  async function ensurePairImagesLoaded(pairKeyValue, frameValue) {
    if (!pairKeyValue || !mappingPairs.has(pairKeyValue)) {
      activePairSourceImage = null;
      activePairTargetImage = null;
      activePairImageKey = "";
      syncFactionReferenceVisibility();
      return false;
    }
    const seq = ++pairImageLoadSeq;
    const apiFrame = maskFrameFor(frameValue);
    const sourceUrl = mappingPairUrl("source", pairKeyValue, apiFrame);
    const targetUrl =
      nativeTargetImageUrl(pairKeyValue)
      || mappingPairUrl("target", pairKeyValue, apiFrame);
    const [srcImg, tgtImg] = await Promise.all([
      loadCachedPairImage(sourceUrl),
      loadCachedPairImage(targetUrl),
    ]);
    if (seq !== pairImageLoadSeq || pairKeyValue !== activePairKey) {
      return false;
    }
    activePairSourceImage = srcImg;
    activePairTargetImage = tgtImg;
    activePairImageKey = pairKeyValue;
    return true;
  }

  const legacyLoadManualContour = loadManualContour;
  const legacyLoadFrame = loadFrame;
  let frameHasSavedContour = false;
  let lastSavedTimeText = "";
  let saveErrorActive = false;
  let justSavedActive = false;
  let justSavedTimer = null;
  let toastTimer = null;
  let lastKnownEditRevision = -1;
  let workspaceFileTitle = "";
  let workspaceFileSeq = 0;

  function formatSaveClock(date = new Date()) {
    const locale = cwLang() === "en" ? "en-US" : "zh-CN";
    return date.toLocaleTimeString(locale, {
      hour12: false,
      hour: "2-digit",
      minute: "2-digit",
      second: "2-digit",
    });
  }

  function ensureSaveStateBadge() {
    let badge = document.querySelector("#saveStateBadge");
    if (!badge) {
      const heading = document.querySelector(".edit-panel .panel-heading");
      const h2 = heading?.querySelector("h2");
      if (heading && h2) {
        let titleWrap = heading.querySelector(".panel-heading-title");
        if (!titleWrap) {
          titleWrap = document.createElement("div");
          titleWrap.className = "panel-heading-title";
          h2.parentNode.insertBefore(titleWrap, h2);
          titleWrap.append(h2);
        }
        badge = document.createElement("span");
        badge.id = "saveStateBadge";
        badge.className = "save-state-badge";
        badge.setAttribute("role", "status");
        badge.setAttribute("aria-live", "polite");
        titleWrap.append(badge);
      }
    }
    return badge;
  }

  function ensureWorkspaceFilePath() {
    let container = document.querySelector("#workspaceFilePath");
    if (!container) {
      const header = document.querySelector(".workspace-header");
      if (!header) {
        return null;
      }
      container = document.createElement("div");
      container.id = "workspaceFilePath";
      container.className = "workspace-file-path";
      header.append(container);
    }
    return container;
  }

  function describeArchiveReference(reference) {
    if (!reference) {
      return "";
    }
    const location = `${reference.entry}:${reference.group}:${reference.frame}`;
    return reference.file
      ? `${reference.file} › ${location}`
      : String(reference.reference || location);
  }

  function workspaceFileRow(label, path, missing = false) {
    const row = document.createElement("button");
    row.type = "button";
    row.className = "workspace-file-row";
    row.dataset.missing = String(Boolean(missing));
    row.title = cwT("filePathCopyTitle");
    const labelEl = document.createElement("span");
    labelEl.className = "workspace-file-label";
    labelEl.textContent = label;
    const valueEl = document.createElement("span");
    valueEl.className = "workspace-file-value";
    valueEl.textContent = missing ? `${path}${cwT("filePathNotCreated")}` : path;
    row.append(labelEl, valueEl);
    row.addEventListener("click", async () => {
      try {
        await navigator.clipboard.writeText(path);
        showContourToast(cwT("filePathCopied", { path }));
      } catch (error) {
        showContourToast(error.message, "error");
      }
    });
    return row;
  }

  function renderWorkspaceFilePath(info) {
    const container = ensureWorkspaceFilePath();
    if (!container) {
      return;
    }
    if (!info) {
      container.replaceChildren();
      workspaceFileTitle = "";
      updateSaveButton();
      return;
    }
    const sourceText = describeArchiveReference(info.source);
    container.replaceChildren(
      workspaceFileRow(cwT("filePathSource"), sourceText),
      workspaceFileRow(
        cwT("filePathContour"),
        String(info.contourPath || ""),
        !info.contourExists
      )
    );
    container.title = [
      `${cwT("filePathSource")}: ${sourceText}`,
      `${cwT("filePathTarget")}: ${describeArchiveReference(info.target)}`,
      `${cwT("filePathContour")}: ${info.contourPath || ""}`,
      `${cwT("filePathMask")}: ${info.maskPath || ""}`,
      `${cwT("filePathMapping")}: ${info.mappingPath || ""}`,
    ].join("\n");
    workspaceFileTitle = String(info.source?.reference || "");
    updateSaveButton();
  }

  async function refreshWorkspaceFilePath(pairKeyValue, frameValue) {
    const seq = ++workspaceFileSeq;
    if (!pairKeyValue || !mappingPairs.has(pairKeyValue)) {
      renderWorkspaceFilePath(null);
      return;
    }
    try {
      const response = await fetch(
        appendQuery(
          mappingPairUrl("info", pairKeyValue, maskFrameFor(frameValue)),
          { t: Date.now() }
        ),
        { cache: "no-store" }
      );
      const info = await response.json().catch(() => ({}));
      if (seq !== workspaceFileSeq) {
        return;
      }
      if (!response.ok) {
        throw new Error(info.error || `HTTP ${response.status}`);
      }
      renderWorkspaceFilePath(info);
    } catch (error) {
      if (seq !== workspaceFileSeq) {
        return;
      }
      const container = ensureWorkspaceFilePath();
      if (container) {
        container.textContent = cwT("filePathFailed", { error: error.message });
      }
    }
  }

  function ensureContourToast() {
    let toastEl = document.querySelector("#contourToast");
    if (!toastEl) {
      const host = elements.workspace || document.querySelector("main") || document.body;
      if (host) {
        toastEl = document.createElement("div");
        toastEl.id = "contourToast";
        toastEl.className = "contour-toast";
        toastEl.setAttribute("role", "status");
        toastEl.setAttribute("aria-live", "polite");
        host.append(toastEl);
      }
    }
    return toastEl;
  }

  function showContourToast(message, kind = "saved") {
    const toastEl = ensureContourToast();
    if (!toastEl) {
      return;
    }
    clearTimeout(toastTimer);
    toastEl.textContent = String(message || "");
    toastEl.dataset.kind = kind;
    toastEl.classList.add("is-visible");
    const duration = kind === "error" ? 3600 : 2400;
    toastTimer = setTimeout(() => {
      toastEl.classList.remove("is-visible");
    }, duration);
  }

  function setSaveButtonLabel(text) {
    const labelSpan = elements.saveButton?.querySelector("span");
    if (labelSpan) {
      labelSpan.textContent = text;
    } else if (elements.saveButton) {
      elements.saveButton.textContent = text;
    }
  }

  updateSaveButton = function updateWorkbenchSaveButton() {
    if (editRevision !== lastKnownEditRevision) {
      lastKnownEditRevision = editRevision;
      saveErrorActive = false;
      if (dirty) {
        justSavedActive = false;
        clearTimeout(justSavedTimer);
        justSavedTimer = null;
      }
    }
    const isDirty = Boolean(dirty);
    const isSaving = Boolean(saving);
    if (elements.saveButton) {
      elements.saveButton.disabled = isSaving;
      elements.saveButton.dataset.dirty = String(isDirty);
      elements.saveButton.dataset.saving = String(isSaving);
      elements.saveButton.classList.toggle("has-unsaved", isDirty && !isSaving);
      elements.saveButton.classList.toggle("is-saving", isSaving);
      elements.saveButton.classList.toggle(
        "is-just-saved",
        justSavedActive && !isDirty && !isSaving
      );
      elements.saveButton.classList.toggle(
        "is-clean",
        !isDirty && !isSaving && !justSavedActive
      );
      if (isSaving) {
        setSaveButtonLabel(cwT("saveBtnSavingLabel"));
        elements.saveButton.title = cwT("saveTitleSaving");
      } else if (isDirty) {
        setSaveButtonLabel(cwT("saveBtnDirtyLabel"));
        elements.saveButton.title = cwT("saveTitleDirty");
      } else if (justSavedActive) {
        setSaveButtonLabel(cwT("saveBtnSavedLabel"));
        elements.saveButton.title = cwT("saveTitleClean");
      } else {
        setSaveButtonLabel(cwT("saveBtnLabel"));
        elements.saveButton.title = cwT("saveTitleClean");
      }
    }

    const badge = ensureSaveStateBadge();
    if (badge) {
      if (isSaving) {
        badge.textContent = cwT("saveBadgeSaving");
        badge.dataset.state = "saving";
      } else if (saveErrorActive) {
        badge.textContent = cwT("saveBadgeError");
        badge.dataset.state = "error";
      } else if (isDirty) {
        badge.textContent = cwT("saveBadgeDirty");
        badge.dataset.state = "dirty";
      } else if (lastSavedTimeText) {
        badge.textContent = cwT("saveBadgeSavedAt", { time: lastSavedTimeText });
        badge.dataset.state = "saved";
      } else if (frameHasSavedContour) {
        badge.textContent = cwT("saveBadgeSaved");
        badge.dataset.state = "saved";
      } else {
        badge.textContent = cwT("saveBadgeEmpty");
        badge.dataset.state = "empty";
      }
    }

    const titleBase = workspaceFileTitle
      ? `${cwT("pageTitle")} - ${workspaceFileTitle}`
      : cwT("pageTitle");
    document.title = isDirty ? `* ${titleBase}` : titleBase;
    window.__vcmiContourShellBridge?.onDirtyChange?.(isDirty);
  };

  loadFrame = async function loadFrameWithoutStaleAiPreview(frameValue) {
    aiPreviewImage = null;
    frameHasSavedContour = false;
    lastSavedTimeText = "";
    saveErrorActive = false;
    justSavedActive = false;
    clearTimeout(justSavedTimer);
    justSavedTimer = null;
    const currentKey = activePairKey;
    const pair = currentKey ? mappingPairs.get(currentKey) : null;
    const effectiveFrame = pair ? Number(pair.rightFrameIndex) : frameValue;
    void refreshWorkspaceFilePath(currentKey, effectiveFrame);
    if (currentKey && mappingPairs.has(currentKey)) {
      const ok = await ensurePairImagesLoaded(currentKey, effectiveFrame);
      if (!ok || currentKey !== activePairKey) {
        return;
      }
    } else {
      syncFactionReferenceVisibility();
    }
    return legacyLoadFrame(effectiveFrame);
  };

  function quantizedContour(input) {
    const normalized = [];
    for (const candidate of simplifyPoints(input, 0.9)) {
      const point = {
        x: Math.round(clampToEditArea(candidate.x, WIDTH)),
        y: Math.round(clampToEditArea(candidate.y, HEIGHT)),
      };
      const previous = normalized[normalized.length - 1];
      if (previous && previous.x === point.x && previous.y === point.y) {
        continue;
      }
      normalized.push(point);
    }
    if (
      normalized.length > 1
      && normalized[0].x === normalized.at(-1).x
      && normalized[0].y === normalized.at(-1).y
    ) {
      normalized.pop();
    }
    if (normalized.length < 3) {
      return [];
    }
    let twiceArea = 0;
    for (let index = 0; index < normalized.length; ++index) {
      const current = normalized[index];
      const next = normalized[(index + 1) % normalized.length];
      twiceArea += current.x * next.y - next.x * current.y;
    }
    return twiceArea === 0 ? [] : normalized;
  }

  function currentClosedContourState() {
    if (traceSegments.length > 0) {
      const components = buildTraceGraphComponents();
      const openComponents = components.filter((component) => !component.closed);
      if (components.length === 0 || openComponents.length > 0) {
        return {
          complete: false,
          paths: [],
          reason: openComponents.length > 0
            ? cwT("openContours", { count: openComponents.length })
            : cwT("noContourSave"),
        };
      }
      const paths = components.map((component) =>
        quantizedContour(component.points)
      );
      if (paths.some((path) => path.length === 0)) {
        return {
          complete: false,
          paths: [],
          reason: cwT("tooFewNodes"),
        };
      }
      return { complete: true, paths, reason: "" };
    }

    const path = quantizedContour(points);
    return path.length > 0
      ? { complete: true, paths: [path], reason: "" }
      : {
          complete: false,
          paths: [],
          reason: cwT("noClosedContour"),
        };
  }

  function roundedSvgValue(value, precision) {
    const scale = 10 ** precision;
    const rounded = Math.round(value * scale) / scale;
    return Object.is(rounded, -0) ? 0 : rounded;
  }

  function compactSvgPathData(
    pathPoints,
    {
      closed = false,
      precision = 2,
    } = {}
  ) {
    if (pathPoints.length === 0) {
      return "";
    }
    const first = {
      x: roundedSvgValue(pathPoints[0].x, precision),
      y: roundedSvgValue(pathPoints[0].y, precision),
    };
    const commands = [`M${first.x} ${first.y}`];
    let activeCommand = "";
    let activeValues = [];
    let previous = first;
    const flush = () => {
      if (activeCommand) {
        commands.push(`${activeCommand}${activeValues.join(" ")}`);
        activeCommand = "";
        activeValues = [];
      }
    };
    const append = (command, values) => {
      if (activeCommand && activeCommand !== command) {
        flush();
      }
      activeCommand = command;
      activeValues.push(...values.map(String));
    };
    for (const sourcePoint of pathPoints.slice(1)) {
      const point = {
        x: roundedSvgValue(sourcePoint.x, precision),
        y: roundedSvgValue(sourcePoint.y, precision),
      };
      const dx = roundedSvgValue(point.x - previous.x, precision);
      const dy = roundedSvgValue(point.y - previous.y, precision);
      if (dx === 0) {
        append("v", [dy]);
      } else if (dy === 0) {
        append("h", [dx]);
      } else {
        append("l", [dx, dy]);
      }
      previous = point;
    }
    flush();
    if (closed) {
      commands.push("z");
    }
    return commands.join("");
  }

  function svgContourText(paths) {
    const pathElements = paths.map((path) =>
      `  <path d="${compactSvgPathData(path, {
        closed: true,
        precision: 0,
      })}"/>`
    ).join("\n");
    return [
      '<svg xmlns="http://www.w3.org/2000/svg" viewBox="-1 -1 234 258">',
      pathElements,
      "</svg>",
      "",
    ].join("\n");
  }

  function parseSvgPathData(data) {
    const tokens = data.match(
      /[MmLlHhVvZz]|-?(?:\d+\.?\d*|\.\d+)(?:e[-+]?\d+)?/gi
    ) ?? [];
    const points = [];
    let index = 0;
    let closed = false;
    let current = { x: 0, y: 0 };
    let start = { x: 0, y: 0 };
    const readNumber = () => {
      if (index >= tokens.length || /^[a-z]$/i.test(tokens[index])) {
        throw new Error(cwT("svgCoordIncomplete"));
      }
      const value = Number(tokens[index++]);
      if (!Number.isFinite(value)) {
        throw new Error(cwT("svgCoordInvalid"));
      }
      return value;
    };
    const addPoint = (x, y) => {
      current = {
        x: Math.round(clampToEditArea(x, WIDTH)),
        y: Math.round(clampToEditArea(y, HEIGHT)),
      };
      points.push({ ...current });
    };
    const hasNumber = () =>
      index < tokens.length && !/^[a-z]$/i.test(tokens[index]);

    while (index < tokens.length) {
      if (!/^[a-z]$/i.test(tokens[index])) {
        throw new Error(cwT("svgCmdOrder"));
      }
      const command = tokens[index++];
      const relative = command === command.toLowerCase();
      if (command.toLowerCase() === "m") {
        if (points.length > 0) {
          throw new Error(cwT("svgOnePerPath"));
        }
        const x = readNumber() + (relative ? current.x : 0);
        const y = readNumber() + (relative ? current.y : 0);
        addPoint(x, y);
        start = { ...current };
        while (hasNumber()) {
          addPoint(
            readNumber() + (relative ? current.x : 0),
            readNumber() + (relative ? current.y : 0)
          );
        }
      } else if (command.toLowerCase() === "l") {
        if (points.length === 0) {
          throw new Error(cwT("svgMustStartM"));
        }
        while (hasNumber()) {
          const x = readNumber() + (relative ? current.x : 0);
          const y = readNumber() + (relative ? current.y : 0);
          addPoint(x, y);
        }
      } else if (command.toLowerCase() === "h") {
        if (points.length === 0) {
          throw new Error(cwT("svgMustStartM"));
        }
        while (hasNumber()) {
          const x = readNumber() + (relative ? current.x : 0);
          addPoint(x, current.y);
        }
      } else if (command.toLowerCase() === "v") {
        if (points.length === 0) {
          throw new Error(cwT("svgMustStartM"));
        }
        while (hasNumber()) {
          const y = readNumber() + (relative ? current.y : 0);
          addPoint(current.x, y);
        }
      } else if (command.toLowerCase() === "z") {
        closed = true;
        if (index !== tokens.length) {
          throw new Error(cwT("svgAfterZ"));
        }
        break;
      } else {
        throw new Error(cwT("svgUnsupportedCmd", { cmd: command }));
      }
    }

    if (!closed) {
      throw new Error(cwT("svgMustClose"));
    }
    if (
      points.length > 1
      && points[0].x === points.at(-1).x
      && points[0].y === points.at(-1).y
    ) {
      points.pop();
    }
    if (points.length < 3) {
      throw new Error(cwT("svgMinNodes"));
    }
    return points;
  }

  function parseSvgContour(text) {
    const document = new DOMParser().parseFromString(text, "image/svg+xml");
    if (document.querySelector("parsererror")) {
      throw new Error(cwT("svgInvalidFormat"));
    }
    const root = document.documentElement;
    if (!root || root.localName !== "svg") {
      throw new Error(cwT("svgNotSvg"));
    }
    const paths = Array.from(document.querySelectorAll("path"))
      .map((path) => parseSvgPathData(path.getAttribute("d") ?? ""));
    if (paths.length === 0) {
      throw new Error(cwT("svgNoClosed"));
    }
    return paths;
  }

  function applySvgContours(paths) {
    traceSegments = paths.map((path) =>
      path.map((point) => ({ x: point.x, y: point.y }))
    );
    traceLinks = traceSegments.map((segment, index) => ({
      kind: "direct",
      projected: false,
      source: {
        segmentIndex: index,
        endIndex: segment.length - 1,
      },
      target: {
        segmentIndex: index,
        endIndex: 0,
      },
      points: [
        { ...segment.at(-1) },
        { ...segment[0] },
      ],
    }));
    traceSegmentCount = traceSegments.length;
    tracePath = buildTraceDrawingPoints();
    points = tracePath.length >= 3
      ? simplifyPoints(tracePath, 0.9).map((point) => ({
          x: Math.round(point.x),
          y: Math.round(point.y),
        }))
      : [];
    sourcePoints = [];
    snappedPoints = [];
    selectedIndex = -1;
    linkCycle = null;
  }

  loadManualContour = async function loadManualContourSvg(frameValue) {
    const pairKey = await resolvePairKey();
    const response = await fetch(
      appendQuery(mappingPairUrl("contour", pairKey, frameValue), { t: Date.now() }),
      { cache: "no-store" }
    );
    if (!response.ok) {
      frameHasSavedContour = false;
      return false;
    }
    const text = await response.text();
    if (!text.trim()) {
      frameHasSavedContour = false;
      return false;
    }
    if (text.trimStart().startsWith("<")) {
      applySvgContours(parseSvgContour(text));
      frameHasSavedContour = true;
      return true;
    }
    const loaded = await legacyLoadManualContour(frameValue);
    frameHasSavedContour = Boolean(loaded);
    return loaded;
  };

  saveAll = async function saveSvgContour(silent = false) {
    const contourState = currentClosedContourState();
    if (!contourState.complete && points.length < 3) {
      const errMsg = cwT("needOneContour");
      saveErrorActive = true;
      setStatus(errMsg, "error");
      updateSaveButton();
      if (!silent) {
        showContourToast(errMsg, "error");
      }
      return false;
    }
    if (saving) {
      pendingSave = true;
      return false;
    }

    saving = true;
    pendingSave = false;
    saveErrorActive = false;
    justSavedActive = false;
    clearTimeout(justSavedTimer);
    justSavedTimer = null;
    updateSaveButton();

    const displayFrame = frame;
    const saveFrame = maskFrameFor(displayFrame);
    const saveRevision = editRevision;
    updateMaskFromContour();
    let ok = false;
    try {
      const maskPixels = maskContext.createImageData(WIDTH, HEIGHT);
      for (let index = 0; index < contourMask.length; ++index) {
        const target = index * 4;
        maskPixels.data[target] = contourMask[index];
        maskPixels.data[target + 1] = contourMask[index];
        maskPixels.data[target + 2] = contourMask[index];
        maskPixels.data[target + 3] = 255;
      }
      maskContext.putImageData(maskPixels, 0, 0);
      const pairKey = await resolvePairKey();
      const response = await fetch(
        mappingPairUrl("save", pairKey, saveFrame),
        {
          method: "POST",
          headers: { "Content-Type": "application/json" },
          body: JSON.stringify({
            maskPngBase64: maskCanvas.toDataURL("image/png"),
            contourComplete: contourState.complete,
            contourSvg: contourState.complete
              ? svgContourText(contourState.paths)
              : "",
          }),
        }
      );
      const result = await response.json().catch(() => ({}));
      if (!response.ok) {
        throw new Error(result.error || `HTTP ${response.status}`);
      }
      ok = true;
      if (pairKey === activePairKey) {
        void refreshWorkspaceFilePath(pairKey, displayFrame);
      }
      const savedTime = formatSaveClock();
      if (displayFrame === frame && saveRevision === editRevision) {
        savedRevision = saveRevision;
        savedStateSignature = contourStateSignature();
        dirty = false;
        frameHasSavedContour = true;
        lastSavedTimeText = savedTime;
        justSavedActive = true;
        clearTimeout(justSavedTimer);
        justSavedTimer = setTimeout(() => {
          justSavedActive = false;
          updateSaveButton();
        }, 2200);
        undoStack = [];
        redoStack = [];
        updateHistoryButtons();
      }
      const isSvg = result.contourFormat === "SVG";
      const summary = isSvg
        ? cwT("savedSvgMask")
        : cwT("savedOpenMask", {
          reason: contourState.reason
            ? (cwLang() === "en" ? ` (${contourState.reason})` : `（${contourState.reason}）`)
            : "",
        });
      setStatus(
        silent
          ? cwT("frameSilentSaved", { frame: displayFrame, time: savedTime, summary })
          : cwT("frameSaved", { frame: displayFrame, time: savedTime, summary }),
        "saved"
      );
      if (!silent) {
        showContourToast(
          isSvg
            ? cwT("toastSavedSvg", { frame: displayFrame })
            : cwT("toastSavedOpen", { frame: displayFrame }),
          isSvg ? "saved" : "warn"
        );
      }
    } catch (error) {
      pendingSave = false;
      saveErrorActive = true;
      const errMsg = cwT("saveFailed", { error: error.message });
      setStatus(errMsg, "error");
      if (!silent) {
        showContourToast(errMsg, "error");
      }
    } finally {
      saving = false;
      pendingSave = false;
      updateSaveButton();
    }
    return ok;
  };

  window.__vcmiContourApi = {
    save: () => saveAll(false),
    isDirty: () => hasUnsavedChanges(),
  };
  updateSaveButton();

  const svgNamespace = "http://www.w3.org/2000/svg";
  const contourSvg = document.createElementNS(svgNamespace, "svg");
  contourSvg.id = "contourSvgOverlay";
  contourSvg.classList.add("contour-svg-overlay");
  contourSvg.setAttribute(
    "viewBox",
    `-${OUTLINE_RING} -${OUTLINE_RING} ${OVERLAY_WIDTH} ${OVERLAY_HEIGHT}`
  );
  contourSvg.setAttribute("preserveAspectRatio", "xMidYMid meet");
  contourSvg.setAttribute("aria-hidden", "true");
  elements.stage.append(contourSvg);
  let contourSvgSignature = "";

  function svgCoordinate(point) {
    return {
      x: roundedSvgValue(point.x, 2),
      y: roundedSvgValue(point.y, 2),
    };
  }

  function appendSvgPath(
    group,
    pathPoints,
    {
      closed = false,
      color,
      haloColor,
      dashed = false,
      className = "",
    }
  ) {
    if (pathPoints.length < 2) {
      return;
    }
    const data = compactSvgPathData(pathPoints, { closed });
    const line = document.createElementNS(svgNamespace, "path");
    line.setAttribute("d", data);
    line.setAttribute("fill", "none");
    line.setAttribute("stroke", color);
    line.setAttribute("stroke-width", "1.5");
    line.setAttribute("stroke-linecap", "round");
    line.setAttribute("stroke-linejoin", "round");
    if (dashed) {
      line.setAttribute("stroke-dasharray", "4 3");
    }
    if (className) {
      line.classList.add(...className.split(/\s+/).filter(Boolean));
    }
    line.style.filter = `drop-shadow(0 0 0.9px ${haloColor})`;
    group.append(line);
  }

  function appendSvgPoint(group, point, {
    radius,
    fill,
    stroke,
    className = "",
  }) {
    const coordinate = svgCoordinate(point);
    const circle = document.createElementNS(svgNamespace, "circle");
    circle.setAttribute("cx", String(coordinate.x));
    circle.setAttribute("cy", String(coordinate.y));
    circle.setAttribute("r", String(radius));
    circle.setAttribute("fill", fill);
    circle.setAttribute("stroke", stroke);
    circle.setAttribute("stroke-width", "0.8");
    if (className) {
      circle.classList.add(...className.split(/\s+/).filter(Boolean));
    }
    group.append(circle);
  }

  function stableSvgSignature(closedEdges) {
    if (isTraceDisplayMode()) {
      return JSON.stringify({
        mode,
        frame,
        traceSegments,
        traceLinks,
        closedSegments: [...closedEdges.segmentIndices],
        closedLinks: [...closedEdges.linkIndices],
      });
    }
    return JSON.stringify({
      mode,
      points,
      selectedIndex,
      snappedPoints,
    });
  }

  function updateContourSvg(closedEdges) {
    const signature = stableSvgSignature(closedEdges);
    if (signature === contourSvgSignature) {
      return;
    }
    contourSvgSignature = signature;
    contourSvg.replaceChildren();

    const lines = document.createElementNS(svgNamespace, "g");
    lines.classList.add("contour-svg-lines");
    const nodes = document.createElementNS(svgNamespace, "g");
    nodes.classList.add("contour-svg-nodes");
    contourSvg.append(lines, nodes);

    if (isTraceDisplayMode()) {
      for (const component of buildTraceGraphComponents()) {
        if (!component.closed) {
          continue;
        }
        const componentPoints = component.points.map((point) => ({ ...point }));
        const first = componentPoints[0];
        const last = componentPoints.at(-1);
        if (first && last && first.x === last.x && first.y === last.y) {
          componentPoints.pop();
        }
        appendSvgPath(lines, componentPoints, {
          closed: true,
          color: closedContourColor,
          haloColor: "#123b43",
          className: "contour-segment contour-component is-closed",
        });
      }
      for (const [linkIndex, link] of traceLinks.entries()) {
        if (closedEdges.linkIndices.has(linkIndex)) {
          continue;
        }
        const direct = link.kind !== "guided";
        appendSvgPath(lines, link.points, {
          color: direct ? contourColors.open : contourColors.guide,
          haloColor: direct ? "#f3f5f7" : "#123b43",
          dashed: !link.kind.startsWith("guided") && !link.projected,
          className: "contour-link is-open",
        });
      }
      for (const [segmentIndex, segment] of traceSegments.entries()) {
        if (closedEdges.segmentIndices.has(segmentIndex)) {
          continue;
        }
        appendSvgPath(lines, segment, {
          color: contourColors.open,
          haloColor: "#123b43",
          className: "contour-segment is-open",
        });
      }
      for (const endpoint of traceEndpoints()) {
        const connected = endpointIsConnected(endpoint);
        appendSvgPoint(nodes, endpoint.point, {
          radius: 2.4,
          fill: connected
            ? contourColors.connected
            : contourColors.unconnected,
          stroke: connected ? "#f3f5f7" : "#123b43",
          className: `contour-endpoint ${connected ? "is-connected" : "is-pending"}`,
        });
      }
      return;
    }

    if (snappedPoints.length >= 3) {
      appendSvgPath(lines, snappedPoints, {
        closed: true,
        color: "#1f9b70",
        haloColor: "#123b43",
        className: "contour-primary is-snapped",
      });
    } else if (points.length >= 3) {
      appendSvgPath(lines, points, {
        closed: true,
        color: "#f0b429",
        haloColor: "#123b43",
        className: "contour-primary is-points",
      });
    }
    for (const [index, point] of points.entries()) {
      const selected = index === selectedIndex;
      appendSvgPoint(nodes, point, {
        radius: selected ? 3 : 2,
        fill: selected ? "#e0503a" : "#f0b429",
        stroke: "#20272a",
        className: `contour-node ${selected ? "is-selected" : ""}`,
      });
    }
  }

  function renderTransientOverlay() {
    overlayContext.clearRect(0, 0, OVERLAY_WIDTH, OVERLAY_HEIGHT);
    overlayContext.save();
    overlayContext.translate(OUTLINE_RING, OUTLINE_RING);
    if (!isTraceDisplayMode() && sourcePoints.length >= 3) {
      overlayContext.beginPath();
      overlayContext.moveTo(sourcePoints[0].x, sourcePoints[0].y);
      for (let index = 1; index < sourcePoints.length; index += 1) {
        overlayContext.lineTo(sourcePoints[index].x, sourcePoints[index].y);
      }
      overlayContext.closePath();
      overlayContext.setLineDash([4, 3]);
      overlayContext.lineWidth = 1;
      overlayContext.strokeStyle = "#316fbc";
      overlayContext.stroke();
      overlayContext.setLineDash([]);
    }
    const boundarySegments = isTraceDisplayMode()
      ? []
      : dragPreview
        ? dragPreview.boundarySegments
        : recentBoundarySegments;
    if (boundarySegments.length > 0) {
      overlayContext.save();
      overlayContext.lineCap = "round";
      overlayContext.lineJoin = "round";
      for (const segment of boundarySegments) {
        if (segment.length < 2) {
          continue;
        }
        overlayContext.beginPath();
        overlayContext.moveTo(segment[0].x, segment[0].y);
        for (let index = 1; index < segment.length; index += 1) {
          overlayContext.lineTo(segment[index].x, segment[index].y);
        }
        overlayContext.lineWidth = 3;
        overlayContext.strokeStyle = "#123b43";
        overlayContext.stroke();
        overlayContext.lineWidth = 1.5;
        overlayContext.strokeStyle = contourColors.guide;
        overlayContext.stroke();
      }
      overlayContext.restore();
    }
    if (isTraceDisplayMode() && activeTraceStroke) {
      const strokePoints = activeTraceStroke.points;
      const referencePoints = activeTraceStroke.referencePoints;
      const autoPreview = Boolean(activeTraceStroke.autoPreview);
      if (referencePoints.length >= 2) {
        overlayContext.beginPath();
        overlayContext.moveTo(referencePoints[0].x, referencePoints[0].y);
        for (let index = 1; index < referencePoints.length; index += 1) {
          overlayContext.lineTo(referencePoints[index].x, referencePoints[index].y);
        }
        overlayContext.lineWidth = 3.5;
        overlayContext.strokeStyle = "#123b43";
        overlayContext.stroke();
        overlayContext.setLineDash(autoPreview ? [] : [4, 3]);
        overlayContext.lineWidth = autoPreview ? 2.4 : 2;
        overlayContext.strokeStyle = contourColors.guide;
        overlayContext.stroke();
        overlayContext.setLineDash([]);
      }
      if (!autoPreview && strokePoints.length >= 2) {
        for (let index = 1; index < strokePoints.length; index += 1) {
          const previous = strokePoints[index - 1];
          const current = strokePoints[index];
          overlayContext.beginPath();
          overlayContext.moveTo(previous.x, previous.y);
          overlayContext.lineTo(current.x, current.y);
          overlayContext.lineWidth = 3;
          overlayContext.strokeStyle = "#123b43";
          overlayContext.stroke();
          overlayContext.lineWidth = 1.5;
          overlayContext.strokeStyle = contourColors.open;
          overlayContext.stroke();
        }
      }
    }
    if (isTraceDisplayMode() && eraserStroke) {
      const last = eraserStroke.lastPoint;
      overlayContext.beginPath();
      overlayContext.arc(last.x, last.y, eraserRadius, 0, Math.PI * 2);
      overlayContext.lineWidth = 1.5;
      overlayContext.strokeStyle = "#d94d3f";
      overlayContext.setLineDash([3, 2]);
      overlayContext.stroke();
      overlayContext.setLineDash([]);
    }
    overlayContext.restore();
  }

  renderOverlay = function renderSvgOverlay() {
    const closedEdges = isTraceDisplayMode()
      ? closedTraceEdgeSets()
      : { segmentIndices: new Set(), linkIndices: new Set() };
    updateContourSvg(closedEdges);
    renderTransientOverlay();
  };

  const canvasViewport = elements.viewport.querySelector(".canvas-viewport");
  if (!canvasViewport) {
    return;
  }

  const previewBoxes = () => [
    canvasViewport,
    ...document.querySelectorAll(".reference-preview"),
  ];

  function ensureTargetRegionOverlay() {
    let overlay = elements.stage?.querySelector("#targetRegionOverlay");
    if (!overlay && elements.stage) {
      overlay = document.createElement("div");
      overlay.id = "targetRegionOverlay";
      overlay.className = "target-region-overlay";
      overlay.setAttribute("aria-hidden", "true");
      overlay.innerHTML = `
        <svg class="target-region-dim-svg" viewBox="0 0 100 100" preserveAspectRatio="none">
          <path class="target-region-dim-path" fill-rule="evenodd" d=""></path>
        </svg>
        <div class="target-region-box">
          <span class="target-region-corner tl"></span>
          <span class="target-region-corner tr"></span>
          <span class="target-region-corner bl"></span>
          <span class="target-region-corner br"></span>
        </div>
      `;
      if (elements.imageCanvas && elements.imageCanvas.parentElement === elements.stage) {
        elements.imageCanvas.insertAdjacentElement("afterend", overlay);
      } else {
        elements.stage.append(overlay);
      }
    }
    return overlay;
  }

  function updateTargetRegionOverlay(geom, marginX, marginY, imageWidth, imageHeight) {
    const overlay = ensureTargetRegionOverlay();
    if (!overlay) {
      return;
    }
    if (!geom || !geom.boxNorm) {
      overlay.hidden = true;
      return;
    }
    overlay.hidden = false;
    overlay.style.left = `${marginX}px`;
    overlay.style.top = `${marginY}px`;
    overlay.style.width = `${imageWidth}px`;
    overlay.style.height = `${imageHeight}px`;

    const box = geom.boxNorm;
    const boxLeft = box.x * imageWidth;
    const boxTop = box.y * imageHeight;
    const boxW = Math.max(1, box.w * imageWidth);
    const boxH = Math.max(1, box.h * imageHeight);

    const boxEl = overlay.querySelector(".target-region-box");
    if (boxEl) {
      boxEl.style.left = `${boxLeft}px`;
      boxEl.style.top = `${boxTop}px`;
      boxEl.style.width = `${boxW}px`;
      boxEl.style.height = `${boxH}px`;
      boxEl.classList.toggle("is-cropped", Boolean(geom.isCropped));
    }

    const dimPath = overlay.querySelector(".target-region-dim-path");
    if (dimPath) {
      if (geom.isCropped) {
        const x1 = Math.max(0, Math.min(100, box.x * 100));
        const y1 = Math.max(0, Math.min(100, box.y * 100));
        const x2 = Math.max(x1, Math.min(100, (box.x + box.w) * 100));
        const y2 = Math.max(y1, Math.min(100, (box.y + box.h) * 100));
        dimPath.setAttribute(
          "d",
          `M0 0 H100 V100 H0 Z M${x1.toFixed(3)} ${y1.toFixed(3)} H${x2.toFixed(3)} V${y2.toFixed(3)} H${x1.toFixed(3)} Z`
        );
      } else {
        dimPath.setAttribute("d", "");
      }
    }
  }

  function fitPreviewLayout() {
    if (!(canvasViewport.clientWidth > 0 && canvasViewport.clientHeight > 0)) {
      return;
    }
    const geom = activePairGeometry();
    const lowPreviewBox = elements.lowCanvas?.closest(".reference-preview") || null;

    if (geom) {
      const baseSrcW = geom.srcW;
      const baseSrcH = geom.srcH;
      const padLeftX = 34;
      const padLeftY = 28;
      const box = geom.boxNorm;

      const extentMinX = Math.min(0, box.x);
      const extentMaxX = Math.max(1, box.x + box.w);
      const extentMinY = Math.min(0, box.y);
      const extentMaxY = Math.max(1, box.y + box.h);
      const leftSpanW = baseSrcW * (extentMaxX - extentMinX);
      const leftSpanH = baseSrcH * (extentMaxY - extentMinY);

      const leftAvailW = Math.max(1, canvasViewport.clientWidth - padLeftX);
      const leftAvailH = Math.max(1, canvasViewport.clientHeight - padLeftY);
      const ringRatioX = (OUTLINE_RING * 2) / WIDTH;
      const ringRatioY = (OUTLINE_RING * 2) / HEIGHT;
      let unitScale = Math.min(
        leftAvailW / (leftSpanW + baseSrcW * ringRatioX),
        leftAvailH / (leftSpanH + baseSrcH * ringRatioY)
      );

      const rightUnscaledW = Math.max(1, baseSrcW * geom.targetScaleW);
      const rightUnscaledH = Math.max(1, baseSrcH * geom.targetScaleH);
      if (lowPreviewBox && lowPreviewBox.clientWidth > 0 && lowPreviewBox.clientHeight > 0) {
        const rightAvailW = Math.max(1, lowPreviewBox.clientWidth - 34);
        const rightAvailH = Math.max(1, lowPreviewBox.clientHeight - 28);
        unitScale = Math.min(
          unitScale,
          rightAvailW / rightUnscaledW,
          rightAvailH / rightUnscaledH
        );
      }

      const zoomCap = zoom * Math.max(WIDTH / baseSrcW, HEIGHT / baseSrcH);
      const finalScale = Math.max(0.15, Math.min(zoomCap, unitScale));

      const imageWidth = Math.max(1, baseSrcW * finalScale);
      const imageHeight = Math.max(1, baseSrcH * finalScale);
      const marginX = OUTLINE_RING * (imageWidth / WIDTH);
      const marginY = OUTLINE_RING * (imageHeight / HEIGHT);
      const stageWidth = imageWidth + marginX * 2;
      const stageHeight = imageHeight + marginY * 2;

      elements.stage.style.width = `${stageWidth}px`;
      elements.stage.style.height = `${stageHeight}px`;
      elements.imageCanvas.style.width = `${imageWidth}px`;
      elements.imageCanvas.style.height = `${imageHeight}px`;
      elements.imageCanvas.style.left = `${marginX}px`;
      elements.imageCanvas.style.top = `${marginY}px`;
      elements.overlayCanvas.style.width = `${stageWidth}px`;
      elements.overlayCanvas.style.height = `${stageHeight}px`;

      const rightDisplayW = Math.max(1, rightUnscaledW * finalScale);
      const rightDisplayH = Math.max(1, rightUnscaledH * finalScale);
      elements.lowCanvas.style.width = `${rightDisplayW}px`;
      elements.lowCanvas.style.height = `${rightDisplayH}px`;
      elements.factionBackgroundCanvas.style.width = `${imageWidth}px`;
      elements.factionBackgroundCanvas.style.height = `${imageHeight}px`;

      updateTargetRegionOverlay(geom, marginX, marginY, imageWidth, imageHeight);
      return;
    }

    const widthLimit = Math.max(1, canvasViewport.clientWidth - 12);
    const heightLimit = Math.max(1, canvasViewport.clientHeight - 12);
    const fitScale = Math.min(
      widthLimit / OVERLAY_WIDTH,
      heightLimit / OVERLAY_HEIGHT
    );
    const previewScale = Math.max(0.2, Math.min(zoom, fitScale));
    const stageWidth = OVERLAY_WIDTH * previewScale;
    const stageHeight = OVERLAY_HEIGHT * previewScale;
    const imageWidth = WIDTH * previewScale;
    const imageHeight = HEIGHT * previewScale;
    const margin = OUTLINE_RING * previewScale;
    elements.stage.style.width = `${stageWidth}px`;
    elements.stage.style.height = `${stageHeight}px`;
    elements.imageCanvas.style.width = `${imageWidth}px`;
    elements.imageCanvas.style.height = `${imageHeight}px`;
    elements.imageCanvas.style.left = `${margin}px`;
    elements.imageCanvas.style.top = `${margin}px`;
    elements.overlayCanvas.style.width = `${stageWidth}px`;
    elements.overlayCanvas.style.height = `${stageHeight}px`;
    for (const canvas of [
      elements.lowCanvas,
      elements.factionBackgroundCanvas,
    ]) {
      canvas.style.width = `${imageWidth}px`;
      canvas.style.height = `${imageHeight}px`;
    }
    updateTargetRegionOverlay(null, margin, margin, imageWidth, imageHeight);
  }

  updateZoom = fitPreviewLayout;
  window.addEventListener("resize", fitPreviewLayout);
  const previewObserver = new ResizeObserver(fitPreviewLayout);
  for (const box of previewBoxes()) {
    previewObserver.observe(box);
  }
  requestAnimationFrame(fitPreviewLayout);

  const eraserCursor = document.createElement("div");
  eraserCursor.className = "eraser-cursor";
  elements.stage.append(eraserCursor);

  function updateEraserCursorSize() {
    const overlayRect = elements.overlayCanvas.getBoundingClientRect();
    const currentScale = overlayRect.width / OVERLAY_WIDTH;
    const diameter = eraserRadius * 2 * currentScale;
    eraserCursor.style.width = `${diameter}px`;
    eraserCursor.style.height = `${diameter}px`;
  }

  function positionEraserCursor(event) {
    if (mode !== "eraser") {
      eraserCursor.classList.remove("is-visible");
      return;
    }
    const overlayRect = elements.overlayCanvas.getBoundingClientRect();
    if (
      event.clientX < overlayRect.left
      || event.clientY < overlayRect.top
      || event.clientX > overlayRect.right
      || event.clientY > overlayRect.bottom
    ) {
      eraserCursor.classList.remove("is-visible");
      return;
    }
    updateEraserCursorSize();
    eraserCursor.style.left = `${event.clientX - overlayRect.left}px`;
    eraserCursor.style.top = `${event.clientY - overlayRect.top}px`;
    eraserCursor.classList.add("is-visible");
  }

  let onSamModeChanged = null;
  const originalSetMode = setMode;
  setMode = (nextMode) => {
    if (nextMode === "sam") {
      mode = "sam";
      elements.traceModeButton?.setAttribute("aria-checked", "false");
      elements.traceModeButton?.classList.remove("is-active");
      elements.eraserModeButton?.setAttribute("aria-checked", "false");
      elements.eraserModeButton?.classList.remove("is-active");
      elements.drawModeButton?.setAttribute("aria-checked", "false");
      elements.drawModeButton?.classList.remove("is-active");
    } else {
      originalSetMode(nextMode);
    }
    const samBtn = document.querySelector("#samPointModeButton");
    const samPanel = document.querySelector("#samPointPanel");
    if (samBtn) {
      samBtn.classList.toggle("is-active", nextMode === "sam");
      samBtn.setAttribute("aria-checked", String(nextMode === "sam"));
    }
    if (samPanel) {
      samPanel.hidden = nextMode !== "sam";
    }
    elements.overlayCanvas.classList.toggle(
      "is-eraser-mode",
      nextMode === "eraser"
    );
    elements.overlayCanvas.classList.toggle(
      "is-sam-mode",
      nextMode === "sam"
    );
    if (nextMode !== "eraser") {
      eraserCursor.classList.remove("is-visible");
    }
    if (typeof onSamModeChanged === "function") {
      onSamModeChanged(nextMode === "sam");
    }
    saveWorkbenchState();
  };

  function restoreWorkbenchControls() {
    if (savedWorkbenchState) {
      const viewButtonMap = {
        original: document.querySelector("#viewOriginalButton"),
        cutout: document.querySelector("#viewCutoutButton"),
        mask: document.querySelector("#viewMaskButton"),
      };
      const targetViewButton = viewButtonMap[savedWorkbenchState.imageView];
      if (targetViewButton && !targetViewButton.classList.contains("is-active")) {
        targetViewButton.click();
      }
      const savedZoom = Number(savedWorkbenchState.zoom);
      if (Number.isFinite(savedZoom)) {
        const zoomButton = document.querySelector(
          `.zoom-group button[data-zoom="${savedZoom}"]`
        );
        if (zoomButton && !zoomButton.classList.contains("is-active")) {
          zoomButton.click();
        }
      }
      for (const [selector, key] of [
        ["#eraserRadius", "eraserRadius"],
        ["#snapRadius", "snapRadius"],
        ["#snapBias", "snapBias"],
      ]) {
        const input = document.querySelector(selector);
        const value = Number(savedWorkbenchState[key]);
        if (input && Number.isFinite(value)) {
          input.value = String(value);
          input.dispatchEvent(new Event("input", { bubbles: true }));
        }
      }
      for (const [selector, key] of [
        ["#showLowOverlay", "showLowOverlay"],
        ["#showFactionOverlay", "showFactionOverlay"],
      ]) {
        const checkbox = document.querySelector(selector);
        if (checkbox && typeof savedWorkbenchState[key] === "boolean") {
          checkbox.checked = savedWorkbenchState[key];
          checkbox.dispatchEvent(new Event("change", { bubbles: true }));
        }
      }
    }
    const initialMode = savedWorkbenchState?.toolMode === "eraser"
      ? "eraser"
      : "trace";
    setMode(initialMode);
    workbenchHydrated = true;
    saveWorkbenchState();
  }

  for (const selector of [
    "#viewOriginalButton",
    "#viewCutoutButton",
    "#viewMaskButton",
    ".zoom-group button[data-zoom]",
  ]) {
    for (const button of document.querySelectorAll(selector)) {
      button.addEventListener("click", () => {
        requestAnimationFrame(saveWorkbenchState);
      });
    }
  }
  for (const button of document.querySelectorAll(".rendering-group button[data-rendering]")) {
    button.addEventListener("click", () => {
      setPreviewRenderingMode(button.dataset.rendering, { broadcast: true, rerender: true });
    });
  }
  window.addEventListener(PREVIEW_RENDERING_EVENT, (event) => {
    setPreviewRenderingMode(event?.detail?.mode, { broadcast: false, rerender: true });
  });
  window.addEventListener("storage", (event) => {
    if (event.key === PREVIEW_RENDERING_STORAGE_KEY) {
      setPreviewRenderingMode(event.newValue, { broadcast: false, rerender: true });
    }
  });
  applyPreviewRenderingUi();

  for (const selector of ["#eraserRadius", "#snapRadius", "#snapBias"]) {
    document.querySelector(selector)?.addEventListener("input", saveWorkbenchState);
  }
  for (const selector of ["#showLowOverlay", "#showFactionOverlay"]) {
    document.querySelector(selector)?.addEventListener("change", saveWorkbenchState);
  }
  window.addEventListener("pagehide", saveWorkbenchState);
  window.addEventListener("beforeunload", saveWorkbenchState);

  elements.overlayCanvas.addEventListener("pointermove", positionEraserCursor);
  elements.overlayCanvas.addEventListener("pointerenter", positionEraserCursor);
  elements.overlayCanvas.addEventListener("pointerleave", () => {
    eraserCursor.classList.remove("is-visible");
  });
  elements.eraserRadius.addEventListener("input", () => {
    if (eraserCursor.classList.contains("is-visible")) {
      updateEraserCursorSize();
    }
  });

  const summary = elements.frameSummary;
  new MutationObserver(() => {
    syncMappingPanel();
    mappingPanel.refresh();
    syncAiContext();
  }).observe(summary, {
    childList: true,
    characterData: true,
    subtree: true,
  });
  window.addEventListener("focus", syncMappingPanel);

  mappingPanel.setFrameImageResolver(frameImageResolverForPanel);

  const AUTO_CUTOUT_SCHEMES = [
    {
      id: "birefnet-portrait",
      labelKey: "schemePortrait",
      titleKey: "schemePortraitTitle",
    },
    {
      id: "birefnet-general",
      labelKey: "schemeGeneral",
      titleKey: "schemeGeneralTitle",
    },
    {
      id: "birefnet-union",
      labelKey: "schemeUnion",
      titleKey: "schemeUnionTitle",
    },
    {
      id: "projection",
      labelKey: "schemeProjection",
      titleKey: "schemeProjectionTitle",
    },
    {
      id: "grabcut",
      labelKey: "schemeGrabcut",
      titleKey: "schemeGrabcutTitle",
    },
    {
      id: "vlm-select",
      labelKey: "schemeVlmSelect",
      titleKey: "schemeVlmSelectTitle",
      extraClass: "auto-cutout-ai",
    },
    {
      id: "vlm-sam2",
      labelKey: "schemeVlmSam2",
      titleKey: "schemeVlmSam2Title",
      extraClass: "auto-cutout-ai auto-cutout-span",
    },
  ];

  function ensureAutoCutoutControls() {
    let group = document.querySelector("#autoCutoutGroup");
    let statusEl = document.querySelector("#autoCutoutStatus");
    if (!group) {
      const editPanel = document.querySelector(".edit-panel");
      const buttonGrid = editPanel?.querySelector(".button-grid");
      if (buttonGrid) {
        const wrapper = document.createElement("div");
        wrapper.className = "field auto-cutout-field";
        wrapper.innerHTML = `
          <span class="field-label">${cwT("autoCutoutLabel")}</span>
          <div class="auto-cutout-grid" id="autoCutoutGroup" role="group" aria-label="${cwT("autoCutoutAria")}">
            ${AUTO_CUTOUT_SCHEMES.map(
              (scheme) => `
                <button
                  class="button button-secondary auto-cutout-button ${scheme.extraClass || ""}"
                  type="button"
                  data-cutout-scheme="${scheme.id}"
                  title="${cwT(scheme.titleKey)}"
                >${cwT(scheme.labelKey)}</button>
              `
            ).join("")}
          </div>
          <div class="auto-cutout-status" id="autoCutoutStatus" role="status"></div>
        `;
        buttonGrid.insertAdjacentElement("afterend", wrapper);
        group = wrapper.querySelector("#autoCutoutGroup");
        statusEl = wrapper.querySelector("#autoCutoutStatus");
      }
    } else {
      for (const scheme of AUTO_CUTOUT_SCHEMES) {
        if (!group.querySelector(`button[data-cutout-scheme="${scheme.id}"]`)) {
          const btn = document.createElement("button");
          btn.type = "button";
          btn.className = `button button-secondary auto-cutout-button ${scheme.extraClass || ""}`.trim();
          btn.dataset.cutoutScheme = scheme.id;
          btn.title = cwT(scheme.titleKey);
          btn.textContent = cwT(scheme.labelKey);
          group.append(btn);
        }
      }
    }
    return { group, statusEl };
  }

  const { group: autoCutoutGroup, statusEl: autoCutoutStatus } =
    ensureAutoCutoutControls();
  const autoCutoutButtons = autoCutoutGroup
    ? Array.from(autoCutoutGroup.querySelectorAll("button[data-cutout-scheme]"))
    : [];
  const autoCutoutAvailability = new Map();
  let autoCutoutBusy = false;
  let autoCutoutBusyScheme = "";
  let autoCutoutActiveScheme = "";
  let autoCutoutFrameContext = -1;

  function setAutoCutoutStatus(message, state = "") {
    if (!autoCutoutStatus) {
      return;
    }
    autoCutoutStatus.textContent = message;
    autoCutoutStatus.dataset.state = state;
  }

  function syncAutoCutoutButtons() {
    for (const button of autoCutoutButtons) {
      const schemeId = button.dataset.cutoutScheme || "";
      const meta = autoCutoutAvailability.get(schemeId);
      const available = meta ? Boolean(meta.available) : true;
      const isBusy = autoCutoutBusy && autoCutoutBusyScheme === schemeId;
      button.disabled = autoCutoutBusy || !available;
      button.dataset.busy = String(isBusy);
      button.classList.toggle(
        "is-active",
        !autoCutoutBusy && autoCutoutActiveScheme === schemeId
      );
      if (meta) {
        button.title = available
          ? (meta.description || button.title)
          : cwT("schemeUnavailable", {
            label: meta.label || schemeId,
            reason: meta.reason || cwT("missingModel"),
          });
      }
    }
  }

  async function refreshAutoCutoutSchemes() {
    if (autoCutoutButtons.length === 0) {
      return;
    }
    try {
      const response = await fetch("api/auto-cutout/schemes", {
        cache: "no-store",
      });
      if (!response.ok) {
        return;
      }
      const payload = await response.json();
      for (const item of payload.schemes ?? []) {
        if (item && item.id) {
          autoCutoutAvailability.set(String(item.id), item);
        }
      }
      if (typeof payload.interactiveSam2Available === "boolean") {
        setSamInteractiveAvailability(
          payload.interactiveSam2Available,
          payload.interactiveSam2Reason || ""
        );
      }
      syncAutoCutoutButtons();
    } catch {
      // Keep default button states when scheme discovery fails.
    }
  }

  async function runAutoCutoutScheme(schemeId) {
    if (autoCutoutBusy || !schemeId) {
      return;
    }
    const meta = autoCutoutAvailability.get(schemeId);
    const fallbackMeta = AUTO_CUTOUT_SCHEMES.find((s) => s.id === schemeId);
    const label = meta?.label || (fallbackMeta ? cwT(fallbackMeta.labelKey) : schemeId);

    const pairKey = await resolvePairKey();
    if (!pairKey) {
      setAutoCutoutStatus(cwT("noMappingForCutout"), "error");
      setStatus(cwT("noMappingForCutoutStatus"), "error");
      return;
    }

    const targetFrame = frame;
    const apiFrame = maskFrameFor(targetFrame);
    const useHighRes = Boolean(aiViewActive && aiState === "ready");
    autoCutoutBusy = true;
    autoCutoutBusyScheme = schemeId;
    syncAutoCutoutButtons();
    setAutoCutoutStatus(cwT("runningScheme", { label }), "running");
    setStatus(cwT("runningSchemeStatus", { label }));

    try {
      const response = await fetch(
        scopedApiUrl(`api/auto-cutout/${encodeURIComponent(pairKey)}/${apiFrame}`, pairKey),
        {
          method: "POST",
          headers: { "Content-Type": "application/json" },
          body: JSON.stringify({
            scheme: schemeId,
            useHighRes,
          }),
        }
      );
      const result = await response.json().catch(() => ({}));
      if (!response.ok || !result.contourSvg) {
        throw new Error(result.error || `HTTP ${response.status}`);
      }
      if (frame !== targetFrame) {
        return;
      }
      const paths = parseSvgContour(result.contourSvg);
      // "replace" already pushed the pre-click snapshot (with previous contour & SAM prompts)
      // when the user placed the point/box; "add"/"subtract" push history right before applying.
      if (op !== "replace") {
        pushUndo();
      }
      applySvgContours(paths);
      updateMaskFromContour();
      editRevision += 1;
      dirty = contourStateSignature() !== savedStateSignature;
      updateSaveButton();
      updateHistoryButtons();
      render();

      autoCutoutActiveScheme = schemeId;
      autoCutoutFrameContext = targetFrame;
      const seconds = (Number(result.elapsedMs || 0) / 1000).toFixed(2);
      const providerText = result.provider ? ` · ${result.provider}` : "";
      const pathCount = Number(result.pathCount || paths.length);
      const pointCount = Number(result.pointCount || 0);
      const verdict = String(result.verdict || "");
      const score = Number.isFinite(Number(result.score)) && Number(result.score) > 0
        ? cwT("scoreUnit", { score: Number(result.score) })
        : "";
      const rounds = Number(result.rounds || 0) > 1
        ? cwT("roundsUnit", { rounds: Number(result.rounds) })
        : "";
      const chosenNote = result.selectedScheme && result.selectedScheme !== schemeId
        ? ` → ${result.selectedScheme}`
        : "";
      const reasonNote = result.reason ? ` | ${result.reason}` : "";
      const verdictTag = verdict ? ` [${verdict}${score}${rounds}]` : "";
      const statusState = verdict && verdict !== "PASS" ? "warn" : "ready";
      setAutoCutoutStatus(
        cwT("cutoutDoneShort", {
          label,
          verdict: verdictTag,
          chosen: chosenNote,
          paths: pathCount,
          points: pointCount,
          seconds,
          provider: providerText,
          reason: reasonNote,
        }),
        statusState
      );
      setStatus(
        cwT("cutoutDoneStatus", {
          label,
          verdict: verdictTag,
          paths: pathCount,
          points: pointCount,
          reason: reasonNote,
        })
      );
      if (aiMagneticEnabled && (schemeId.startsWith("birefnet") || schemeId.startsWith("vlm-"))) {
        void loadAiEdgeMapForCurrentFrame({ force: true });
      }
    } catch (error) {
      if (frame === targetFrame) {
        setAutoCutoutStatus(cwT("cutoutFailedShort", { label, error: error.message }), "error");
        setStatus(cwT("cutoutFailedStatus", { label, error: error.message }), "error");
      }
    } finally {
      autoCutoutBusy = false;
      autoCutoutBusyScheme = "";
      syncAutoCutoutButtons();
    }
  }

  for (const button of autoCutoutButtons) {
    button.addEventListener("click", () => {
      void runAutoCutoutScheme(button.dataset.cutoutScheme || "");
    });
  }

  const originalSyncAiContextForCutout = syncAiContext;
  syncAiContext = function syncAiContextAndCutout() {
    originalSyncAiContextForCutout();
    if (autoCutoutFrameContext !== frame) {
      autoCutoutActiveScheme = "";
      autoCutoutFrameContext = frame;
      setAutoCutoutStatus("", "");
      syncAutoCutoutButtons();
      clearSamPromptState({ silent: true });
      if (mode === "sam") {
        void prewarmSam2ForCurrentFrame();
      }
      aiEdgeValues = null;
      aiEdgeFrameKey = "";
      if (aiMagneticEnabled) {
        void loadAiEdgeMapForCurrentFrame();
      }
    }
  };

  // ==================== SAM 2.1 半自动智能点选工具 ====================
  function ensureSamPointControls() {
    const segmented = document.querySelector(".edit-panel .segmented");
    let samBtn = document.querySelector("#samPointModeButton");
    if (segmented && !samBtn) {
      segmented.classList.add("segmented-3");
      samBtn = document.createElement("button");
      samBtn.id = "samPointModeButton";
      samBtn.type = "button";
      samBtn.setAttribute("role", "radio");
      samBtn.setAttribute("aria-checked", "false");
      samBtn.title = "SAM 2.1 半自动智能点选：左键加前景、右键去背景、拖拽框选";
      samBtn.textContent = "智能点选";
      segmented.append(samBtn);
    }
    let panel = document.querySelector("#samPointPanel");
    if (segmented && !panel) {
      panel = document.createElement("div");
      panel.id = "samPointPanel";
      panel.className = "sam-point-panel";
      panel.hidden = true;
      panel.innerHTML = `
        <div class="sam-point-row">
          <div class="sam-submode-tabs" role="group" aria-label="点选方式">
            <button class="button button-secondary is-active" id="samOpReplaceButton" type="button" data-sam-op="replace">重选主体</button>
            <button class="button button-secondary" id="samOpPatchButton" type="button" data-sam-op="patch">增补/挖除</button>
          </div>
          <button class="button button-secondary" id="samClearPointsButton" type="button">清点</button>
        </div>
        <div class="sam-point-hint" id="samPointHint">左键前景(+) · 右键背景(−) · 拖拽框选</div>
        <div class="sam-point-status" id="samPointStatus" role="status"></div>
      `;
      segmented.insertAdjacentElement("afterend", panel);
    }
    return {
      samBtn,
      panel,
      replaceBtn: document.querySelector("#samOpReplaceButton"),
      patchBtn: document.querySelector("#samOpPatchButton"),
      clearBtn: document.querySelector("#samClearPointsButton"),
      hintEl: document.querySelector("#samPointHint"),
      statusEl: document.querySelector("#samPointStatus"),
    };
  }

  const samUi = ensureSamPointControls();
  let samInteractiveAvailable = true;
  let samSubMode = "replace"; // "replace" | "patch"
  let samPoints = []; // [{ x, y, label: 1|0 }]
  let samBbox = null; // [x1, y1, x2, y2] | null
  let samDragStart = null;
  let samDragCurrent = null;
  let samRequestBusy = false;
  let samPrewarmInFlight = false;
  let samPrewarmKey = "";
  let samPendingReplace = false;
  let samPendingPatchQueue = [];
  let samSessionToken = 0;
  let samBusyStartedAt = 0;
  let samBusyPhase = ""; // "prewarm" | "replace" | "add" | "subtract"
  let samElapsedTimer = null;
  let samBannerHideTimer = null;

  const SAM_PREWARM_TIMEOUT_MS = 105000;
  const SAM_SEGMENT_TIMEOUT_MS = 130000;

  const samOverlayGroup = document.createElementNS(svgNamespace, "g");
  samOverlayGroup.id = "samPromptOverlayGroup";
  contourSvg.append(samOverlayGroup);

  function ensureSamCanvasBanner() {
    let banner = document.querySelector("#samCanvasBanner");
    if (!banner) {
      const host = document.querySelector("#viewport") || document.querySelector("#workspace");
      if (host) {
        if (getComputedStyle(host).position === "static") {
          host.style.position = "relative";
        }
        banner = document.createElement("div");
        banner.id = "samCanvasBanner";
        banner.className = "sam-canvas-banner";
        banner.setAttribute("role", "status");
        banner.setAttribute("aria-live", "polite");
        banner.innerHTML = `<span class="sam-canvas-banner-dot" aria-hidden="true"></span><span class="sam-canvas-banner-text"></span>`;
        host.append(banner);
      }
    }
    return banner;
  }

  function hideSamCanvasBanner() {
    clearTimeout(samBannerHideTimer);
    samBannerHideTimer = null;
    const banner = document.querySelector("#samCanvasBanner");
    if (banner) {
      banner.classList.remove("is-visible");
    }
  }

  function setSamStatus(message, state = "", { banner = true, autoHideMs = 0 } = {}) {
    if (samUi.statusEl) {
      samUi.statusEl.textContent = message;
      samUi.statusEl.dataset.state = state;
    }
    clearTimeout(samBannerHideTimer);
    samBannerHideTimer = null;
    if (!banner || mode !== "sam" || !message) {
      if (!message || mode !== "sam") {
        hideSamCanvasBanner();
      }
      return;
    }
    const bannerEl = ensureSamCanvasBanner();
    if (!bannerEl) {
      return;
    }
    const textEl = bannerEl.querySelector(".sam-canvas-banner-text");
    if (textEl) {
      textEl.textContent = message;
    } else {
      bannerEl.textContent = message;
    }
    bannerEl.dataset.state = state || "info";
    bannerEl.classList.add("is-visible");
    if (autoHideMs > 0) {
      samBannerHideTimer = setTimeout(() => {
        bannerEl.classList.remove("is-visible");
      }, autoHideMs);
    }
  }

  function describeSamPendingPrompts() {
    const parts = [];
    if (samPendingReplace) {
      if (samPoints.length > 0) {
        parts.push(`${samPoints.length} 个点位`);
      }
      if (samBbox) {
        parts.push("框选区域");
      }
    }
    if (samPendingPatchQueue.length > 0) {
      parts.push(`${samPendingPatchQueue.length} 项局部修补`);
    }
    return parts.join(" + ");
  }

  function formatSamBusyMessage() {
    const elapsedSec = Math.max(0, (Date.now() - samBusyStartedAt) / 1000);
    const elapsedText = elapsedSec >= 1 ? `已耗时 ${elapsedSec.toFixed(0)}s` : "";
    const pendingDesc = describeSamPendingPrompts();

    if (samBusyPhase === "prewarm") {
      if (pendingDesc) {
        return elapsedText
          ? `SAM 2.1 正在冷启动/预热（${elapsedText}），已记录 ${pendingDesc}，就绪后自动分割...`
          : `SAM 2.1 正在预热，已记录 ${pendingDesc}，就绪后自动分割...`;
      }
      if (elapsedSec >= 2) {
        return `正在预热 SAM 2.1 模型（首次约 20–50 秒，${elapsedText}）...`;
      }
      return "正在预热 SAM 2.1 图像特征...";
    }

    const opLabel = samBusyPhase === "add"
      ? "正在并入局部"
      : samBusyPhase === "subtract"
        ? "正在挖除区域"
        : "正在实时分割";
    if (pendingDesc) {
      return elapsedText
        ? `${opLabel}（${elapsedText}），已记录新操作（${pendingDesc}），完成后自动更新...`
        : `${opLabel}，已记录新操作（${pendingDesc}），完成后自动更新...`;
    }
    return elapsedText ? `${opLabel}（${elapsedText}）...` : `${opLabel}...`;
  }

  function startSamBusyTimer(phase) {
    samBusyPhase = phase;
    samBusyStartedAt = Date.now();
    clearInterval(samElapsedTimer);
    setSamStatus(formatSamBusyMessage(), "running");
    samElapsedTimer = setInterval(() => {
      if (!samPrewarmInFlight && !samRequestBusy) {
        clearInterval(samElapsedTimer);
        samElapsedTimer = null;
        return;
      }
      setSamStatus(formatSamBusyMessage(), "running");
    }, 500);
  }

  function stopSamBusyTimer() {
    clearInterval(samElapsedTimer);
    samElapsedTimer = null;
    samBusyPhase = "";
  }

  async function fetchJsonWithTimeout(url, options, timeoutMs) {
    const controller = new AbortController();
    const timer = setTimeout(() => controller.abort(), timeoutMs);
    try {
      const response = await fetch(url, { ...options, signal: controller.signal });
      const data = await response.json().catch(() => ({}));
      return { response, data };
    } catch (error) {
      if (error && error.name === "AbortError") {
        throw new Error(`请求超时（超过 ${Math.round(timeoutMs / 1000)} 秒），请重试或检查后端服务状态`);
      }
      throw error;
    } finally {
      clearTimeout(timer);
    }
  }

  function setSamInteractiveAvailability(available, reason) {
    samInteractiveAvailable = Boolean(available);
    if (samUi.samBtn) {
      samUi.samBtn.disabled = !samInteractiveAvailable;
      if (!samInteractiveAvailable && reason) {
        samUi.samBtn.title = `智能点选不可用：${reason}`;
      }
    }
  }

  function updateSamSubModeUi() {
    samUi.replaceBtn?.classList.toggle("is-active", samSubMode === "replace");
    samUi.patchBtn?.classList.toggle("is-active", samSubMode === "patch");
    if (samUi.hintEl) {
      samUi.hintEl.textContent = samSubMode === "replace"
        ? "左键前景(+) · 右键背景(−) · 拖拽框选（自动重选主体）"
        : "左键点击局部并入当前轮廓(+) · 右键点击背景块挖除(−)";
    }
  }

  function renderSamOverlay() {
    samOverlayGroup.replaceChildren();
    if (mode !== "sam") {
      return;
    }
    const activeBox = samDragStart && samDragCurrent
      ? [
          Math.min(samDragStart.x, samDragCurrent.x),
          Math.min(samDragStart.y, samDragCurrent.y),
          Math.max(samDragStart.x, samDragCurrent.x),
          Math.max(samDragStart.y, samDragCurrent.y),
        ]
      : samBbox;
    if (activeBox && activeBox[2] - activeBox[0] >= 4 && activeBox[3] - activeBox[1] >= 4) {
      const rect = document.createElementNS(svgNamespace, "rect");
      rect.setAttribute("x", String(activeBox[0]));
      rect.setAttribute("y", String(activeBox[1]));
      rect.setAttribute("width", String(activeBox[2] - activeBox[0]));
      rect.setAttribute("height", String(activeBox[3] - activeBox[1]));
      rect.setAttribute("fill", "rgba(56, 189, 248, 0.12)");
      rect.setAttribute("stroke", "#0284c7");
      rect.setAttribute("stroke-width", "1.4");
      rect.setAttribute("stroke-dasharray", "4 3");
      samOverlayGroup.append(rect);
    }
    for (const pt of samPoints) {
      const isPos = pt.label > 0;
      const circle = document.createElementNS(svgNamespace, "circle");
      circle.setAttribute("cx", String(pt.x));
      circle.setAttribute("cy", String(pt.y));
      circle.setAttribute("r", "3.8");
      circle.setAttribute("fill", isPos ? "#16a34a" : "#dc2626");
      circle.setAttribute("stroke", "#ffffff");
      circle.setAttribute("stroke-width", "1.3");
      samOverlayGroup.append(circle);
    }
  }

  // Keep SAM prompt overlay on top after every contour overlay re-render.
  const originalRenderOverlayForSam = renderOverlay;
  renderOverlay = function renderOverlayWithSamPrompts() {
    originalRenderOverlayForSam();
    if (samOverlayGroup.parentNode !== contourSvg) {
      contourSvg.append(samOverlayGroup);
    } else {
      contourSvg.appendChild(samOverlayGroup);
    }
    renderSamOverlay();
  };

  // Include SAM prompt dots/box in the global undo/redo history so every
  // "重选主体" click, box drag, and "清点" can be undone and redone cleanly.
  const originalCaptureContourStateForSam = captureContourState;
  captureContourState = function captureContourStateWithSam() {
    const state = originalCaptureContourStateForSam();
    state.samPoints = samPoints.map((pt) => ({ x: pt.x, y: pt.y, label: pt.label }));
    state.samBbox = samBbox ? [...samBbox] : null;
    state.samSubMode = samSubMode;
    return state;
  };

  const originalRestoreContourStateForSam = restoreContourState;
  restoreContourState = function restoreContourStateWithSam(state) {
    samSessionToken += 1;
    samDragStart = null;
    samDragCurrent = null;
    samPendingReplace = false;
    samPendingPatchQueue = [];
    samPoints = Array.isArray(state?.samPoints)
      ? state.samPoints.map((pt) => ({ x: pt.x, y: pt.y, label: pt.label }))
      : [];
    samBbox = Array.isArray(state?.samBbox) && state.samBbox.length === 4
      ? [...state.samBbox]
      : null;
    if (mode === "sam" && (state?.samSubMode === "replace" || state?.samSubMode === "patch")) {
      samSubMode = state.samSubMode;
      updateSamSubModeUi();
    }
    originalRestoreContourStateForSam(state);
    renderSamOverlay();
    if (samPrewarmInFlight) {
      setSamStatus(formatSamBusyMessage(), "running", { banner: true });
    } else if (!samRequestBusy) {
      stopSamBusyTimer();
      hideSamCanvasBanner();
    }
  };

  function clearSamPromptState({ silent = false, recordUndo = false } = {}) {
    const hadPrompts = samPoints.length > 0 || samBbox !== null;
    if (recordUndo && hadPrompts) {
      pushUndo();
    }
    samSessionToken += 1;
    samPoints = [];
    samBbox = null;
    samDragStart = null;
    samDragCurrent = null;
    samPendingReplace = false;
    samPendingPatchQueue = [];
    renderSamOverlay();
    if (!silent) {
      setSamStatus(
        hadPrompts
          ? "已清空点位（可按 Ctrl+Z 撤销），可重新左键/右键点击或框选。"
          : "当前没有可清空的点位。",
        "ready",
        {
          banner: true,
          autoHideMs: 1800,
        }
      );
    } else if (!samPrewarmInFlight) {
      hideSamCanvasBanner();
    }
  }

  function currentMaskBase64Png() {
    updateMaskFromContour();
    const maskPixels = maskContext.createImageData(WIDTH, HEIGHT);
    for (let index = 0; index < contourMask.length; ++index) {
      const target = index * 4;
      const v = contourMask[index];
      maskPixels.data[target] = v;
      maskPixels.data[target + 1] = v;
      maskPixels.data[target + 2] = v;
      maskPixels.data[target + 3] = 255;
    }
    maskContext.putImageData(maskPixels, 0, 0);
    return maskCanvas.toDataURL("image/png");
  }

  async function prewarmSam2ForCurrentFrame() {
    if (!samInteractiveAvailable) {
      return;
    }
    const pairKey = await resolvePairKey();
    if (!pairKey) {
      return;
    }
    const targetFrame = frame;
    const apiFrame = maskFrameFor(targetFrame);
    const useHighRes = Boolean(aiViewActive && aiState === "ready");
    const key = `${pairKey}:${apiFrame}:${useHighRes}`;
    if (samPrewarmKey === key || samPrewarmInFlight) {
      return;
    }
    samPrewarmKey = key;
    samPrewarmInFlight = true;
    startSamBusyTimer("prewarm");
    let prewarmSucceeded = false;
    try {
      const { response: resp, data } = await fetchJsonWithTimeout(
        scopedApiUrl(`api/sam2-interactive/prewarm/${encodeURIComponent(pairKey)}/${apiFrame}`, pairKey),
        {
          method: "POST",
          headers: { "Content-Type": "application/json" },
          body: JSON.stringify({ useHighRes }),
        },
        SAM_PREWARM_TIMEOUT_MS
      );
      if (!resp.ok || !data.ok) {
        throw new Error(data.error || `HTTP ${resp.status}`);
      }
      prewarmSucceeded = true;
      if (frame === targetFrame) {
        const ms = Number(data.encodeMs || 0);
        const readyMsg = data.cacheHit
          ? "SAM 2.1 特征已缓存，点击画布即可毫秒级响应。"
          : `SAM 2.1 特征已就绪（${(ms / 1000).toFixed(2)}s），后续点击约 25ms。`;
        stopSamBusyTimer();
        setSamStatus(readyMsg, "ready", {
          banner: !(samPendingReplace || samPendingPatchQueue.length > 0),
          autoHideMs: 2200,
        });
      }
    } catch (error) {
      samPrewarmKey = "";
      stopSamBusyTimer();
      if (frame === targetFrame) {
        const errMsg = `SAM 2.1 预热失败：${error.message}`;
        setSamStatus(errMsg, "error", { banner: true });
        setStatus(errMsg, "error");
        showContourToast(errMsg, "error");
      }
    } finally {
      samPrewarmInFlight = false;
      if (!samRequestBusy) {
        stopSamBusyTimer();
      }
      if (prewarmSucceeded && frame === targetFrame && mode === "sam") {
        void drainSamPendingWork();
      } else if (frame !== targetFrame && mode === "sam") {
        void prewarmSam2ForCurrentFrame();
      } else if (!prewarmSucceeded) {
        samPendingReplace = false;
        samPendingPatchQueue = [];
      }
    }
  }

  onSamModeChanged = function handleSamModeChanged(active) {
    renderSamOverlay();
    if (active) {
      updateSamSubModeUi();
      void prewarmSam2ForCurrentFrame();
    } else {
      samPendingReplace = false;
      samPendingPatchQueue = [];
      if (!samRequestBusy && !samPrewarmInFlight) {
        stopSamBusyTimer();
      }
      hideSamCanvasBanner();
    }
  };

  async function drainSamPendingWork() {
    if (samRequestBusy || samPrewarmInFlight || mode !== "sam") {
      return;
    }
    if (samPendingReplace) {
      samPendingReplace = false;
      if (samPoints.length > 0 || samBbox) {
        await invokeSam2Segment({
          op: "replace",
          points: samPoints.map((p) => [p.x, p.y]),
          labels: samPoints.map((p) => p.label),
          bbox: samBbox,
        });
      }
      return;
    }
    if (samPendingPatchQueue.length > 0) {
      const nextPatch = samPendingPatchQueue.shift();
      if (nextPatch) {
        await invokeSam2Segment(nextPatch);
      }
    }
  }

  function queueSamReplaceOrRun() {
    if (samPrewarmInFlight || samRequestBusy) {
      samPendingReplace = true;
      setSamStatus(formatSamBusyMessage(), "running", { banner: true });
      return;
    }
    void invokeSam2Segment({
      op: "replace",
      points: samPoints.map((p) => [p.x, p.y]),
      labels: samPoints.map((p) => p.label),
      bbox: samBbox,
    });
  }

  function queueSamPatchOrRun(job) {
    if (samPrewarmInFlight || samRequestBusy) {
      if (samPendingPatchQueue.length < 8) {
        samPendingPatchQueue.push(job);
      } else {
        samPendingPatchQueue[samPendingPatchQueue.length - 1] = job;
      }
      setSamStatus(formatSamBusyMessage(), "running", { banner: true });
      return;
    }
    void invokeSam2Segment(job);
  }

  async function invokeSam2Segment({ op, points, labels, bbox }) {
    if (samRequestBusy) {
      if (op === "replace") {
        samPendingReplace = true;
      } else if (samPendingPatchQueue.length < 8) {
        samPendingPatchQueue.push({ op, points, labels, bbox });
      }
      setSamStatus(formatSamBusyMessage(), "running", { banner: true });
      return;
    }
    const pairKey = await resolvePairKey();
    if (!pairKey) {
      setSamStatus("尚未找到当前帧映射配置。", "error", { banner: true });
      return;
    }
    const targetFrame = frame;
    const tokenAtStart = samSessionToken;
    const apiFrame = maskFrameFor(targetFrame);
    const useHighRes = Boolean(aiViewActive && aiState === "ready");
    const body = {
      useHighRes,
      op,
      granularity: op === "replace" ? "whole" : "part",
      focal: op === "add" || op === "subtract",
      points,
      labels,
      bbox: bbox || null,
    };
    if (op === "add" || op === "subtract") {
      body.baseMaskPngBase64 = currentMaskBase64Png();
    }

    samRequestBusy = true;
    startSamBusyTimer(op);
    try {
      const { response, data: result } = await fetchJsonWithTimeout(
        scopedApiUrl(`api/sam2-interactive/${encodeURIComponent(pairKey)}/${apiFrame}`, pairKey),
        {
          method: "POST",
          headers: { "Content-Type": "application/json" },
          body: JSON.stringify(body),
        },
        SAM_SEGMENT_TIMEOUT_MS
      );
      if (!response.ok || !result.contourSvg) {
        throw new Error(result.error || `HTTP ${response.status}`);
      }
      if (frame !== targetFrame || samSessionToken !== tokenAtStart) {
        return;
      }
      const paths = parseSvgContour(result.contourSvg);
      // "replace" already pushed the pre-click snapshot (with previous contour & SAM prompts)
      // when the user placed the point/box; "add"/"subtract" push history right before applying.
      if (op !== "replace") {
        pushUndo();
      }
      applySvgContours(paths);
      updateMaskFromContour();
      editRevision += 1;
      dirty = contourStateSignature() !== savedStateSignature;
      updateSaveButton();
      updateHistoryButtons();
      render();

      const decodeMs = Number(result.decodeMs || result.elapsedMs || 0);
      const encodeMs = Number(result.encodeMs || 0);
      const timing = encodeMs > 0
        ? `编码 ${encodeMs}ms + 分割 ${decodeMs}ms`
        : `${decodeMs}ms`;
      const actionLabel = op === "add"
        ? (result.focal ? "局部聚焦增补" : "局部增补")
        : op === "subtract"
          ? (result.focal ? "局部聚焦挖除" : "局部挖除")
          : "智能点选";
      const hasMorePending = samPendingReplace || samPendingPatchQueue.length > 0;
      stopSamBusyTimer();
      setSamStatus(
        `${actionLabel}完成：${result.pathCount} 曲线 / ${result.pointCount} 节点（${timing}）`,
        "ready",
        { banner: !hasMorePending, autoHideMs: 2000 }
      );
      setStatus(
        `SAM 2.1 ${actionLabel}已更新轮廓（${result.pathCount} 条曲线，${result.pointCount} 节点，未保存），可继续点选或切回画线/橡皮微调。`
      );
    } catch (error) {
      stopSamBusyTimer();
      if (frame === targetFrame && samSessionToken === tokenAtStart) {
        const errMsg = `SAM 2.1 点选失败：${error.message}`;
        setSamStatus(errMsg, "error", { banner: true });
        setStatus(errMsg, "error");
        showContourToast(errMsg, "error");
      }
    } finally {
      samRequestBusy = false;
      if (!samPrewarmInFlight) {
        stopSamBusyTimer();
      }
      if (frame === targetFrame && mode === "sam" && (samPendingReplace || samPendingPatchQueue.length > 0)) {
        void drainSamPendingWork();
      }
    }
  }

  function overlayEventToCanvasPoint(event) {
    const rect = elements.overlayCanvas.getBoundingClientRect();
    const ox = ((event.clientX - rect.left) / Math.max(1, rect.width)) * OVERLAY_WIDTH - OUTLINE_RING;
    const oy = ((event.clientY - rect.top) / Math.max(1, rect.height)) * OVERLAY_HEIGHT - OUTLINE_RING;
    return {
      x: Math.max(0, Math.min(WIDTH - 1, Math.round(ox))),
      y: Math.max(0, Math.min(HEIGHT - 1, Math.round(oy))),
    };
  }

  samUi.samBtn?.addEventListener("click", () => {
    if (!samInteractiveAvailable) {
      return;
    }
    setMode("sam");
  });
  samUi.replaceBtn?.addEventListener("click", () => {
    samSubMode = "replace";
    samPendingPatchQueue = [];
    updateSamSubModeUi();
    renderSamOverlay();
  });
  samUi.patchBtn?.addEventListener("click", () => {
    const switchingFromReplace = samSubMode !== "patch";
    if (switchingFromReplace && (samPoints.length > 0 || samBbox !== null)) {
      pushUndo();
    }
    samSubMode = "patch";
    clearSamPromptState({ silent: true, recordUndo: false });
    updateSamSubModeUi();
    setSamStatus("增补/挖除模式：左键点击把漏抠部件并入，右键点击把多余背景挖除。", "ready", {
      banner: true,
      autoHideMs: 2400,
    });
  });
  samUi.clearBtn?.addEventListener("click", () => {
    clearSamPromptState({ recordUndo: true });
  });

  window.addEventListener("keydown", (event) => {
    if (mode === "sam" && event.key === "Escape" && samDragStart) {
      event.preventDefault();
      samDragStart = null;
      samDragCurrent = null;
      renderSamOverlay();
    }
  });

  elements.overlayCanvas.addEventListener("contextmenu", (event) => {
    if (mode !== "sam") {
      return;
    }
    event.preventDefault();
    event.stopImmediatePropagation();
  }, true);

  elements.overlayCanvas.addEventListener("pointerdown", (event) => {
    if (mode !== "sam") {
      return;
    }
    if (event.button !== 0 && event.button !== 2) {
      return;
    }
    event.preventDefault();
    event.stopImmediatePropagation();
    const pt = overlayEventToCanvasPoint(event);
    if (event.button === 2) {
      if (samSubMode === "replace") {
        pushUndo();
        samPoints.push({ x: pt.x, y: pt.y, label: 0 });
        renderSamOverlay();
        queueSamReplaceOrRun();
      } else {
        // Patch mode right-click: segment the clicked background object and subtract from current mask.
        queueSamPatchOrRun({
          op: "subtract",
          points: [[pt.x, pt.y]],
          labels: [1],
          bbox: null,
        });
      }
      return;
    }
    samDragStart = pt;
    samDragCurrent = pt;
    renderSamOverlay();
  }, true);

  elements.overlayCanvas.addEventListener("pointermove", (event) => {
    if (mode !== "sam" || !samDragStart) {
      return;
    }
    event.preventDefault();
    event.stopImmediatePropagation();
    samDragCurrent = overlayEventToCanvasPoint(event);
    renderSamOverlay();
  }, true);

  elements.overlayCanvas.addEventListener("pointerup", (event) => {
    if (mode !== "sam" || !samDragStart || event.button !== 0) {
      return;
    }
    event.preventDefault();
    event.stopImmediatePropagation();
    const start = samDragStart;
    const end = overlayEventToCanvasPoint(event);
    samDragStart = null;
    samDragCurrent = null;
    const dist = Math.hypot(end.x - start.x, end.y - start.y);

    if (samSubMode === "replace") {
      pushUndo();
      if (dist >= 6) {
        samBbox = [
          Math.min(start.x, end.x),
          Math.min(start.y, end.y),
          Math.max(start.x, end.x),
          Math.max(start.y, end.y),
        ];
      } else {
        samPoints.push({ x: end.x, y: end.y, label: 1 });
      }
      renderSamOverlay();
      queueSamReplaceOrRun();
    } else {
      // Patch mode left-click / drag: segment the missed part and union onto current contour.
      const patchBox = dist >= 6
        ? [
            Math.min(start.x, end.x),
            Math.min(start.y, end.y),
            Math.max(start.x, end.x),
            Math.max(start.y, end.y),
          ]
        : null;
      const patchPts = patchBox ? [] : [[end.x, end.y]];
      const patchLbls = patchBox ? [] : [1];
      renderSamOverlay();
      queueSamPatchOrRun({
        op: "add",
        points: patchPts,
        labels: patchLbls,
        bbox: patchBox,
      });
    }
  }, true);

  // ==================== AI 语义边缘增强画线磁力吸附 ====================
  function ensureAiMagneticControls() {
    let toggle = document.querySelector("#aiMagneticSnapToggle");
    let statusEl = document.querySelector("#aiMagneticSnapStatus");
    if (!toggle) {
      const panel = document.querySelector(".adjustment-panel");
      if (panel) {
        const div = document.createElement("div");
        div.className = "field ai-magnetic-field";
        div.innerHTML = `
          <label class="ai-magnetic-toggle" title="将 BiRefNet / SAM 2.1 语义边界融合进画线磁力吸附，暗边粘连处也能自动贴边走">
            <input id="aiMagneticSnapToggle" type="checkbox">
            <span>AI 磁力吸附（语义边缘增强）</span>
          </label>
          <div id="aiMagneticSnapStatus" class="ai-magnetic-status" role="status"></div>
        `;
        panel.append(div);
        toggle = div.querySelector("#aiMagneticSnapToggle");
        statusEl = div.querySelector("#aiMagneticSnapStatus");
      }
    }
    return { toggle, statusEl };
  }

  const aiMagneticUi = ensureAiMagneticControls();
  let rgbEdgeMapSnapshot = new Float32Array(edgeMap);
  let aiEdgeValues = null;
  let aiEdgeFrameKey = "";
  let aiMagneticEnabled = Boolean(aiMagneticUi.toggle?.checked);

  function setAiMagneticStatus(msg, state = "") {
    if (!aiMagneticUi.statusEl) {
      return;
    }
    aiMagneticUi.statusEl.textContent = msg;
    aiMagneticUi.statusEl.dataset.state = state;
  }

  function applyBlendedEdgeMap() {
    if (!rgbEdgeMapSnapshot || rgbEdgeMapSnapshot.length !== WIDTH * HEIGHT) {
      return;
    }
    if (!aiMagneticEnabled || !aiEdgeValues || aiEdgeValues.length !== WIDTH * HEIGHT) {
      edgeMap.set(rgbEdgeMapSnapshot);
      return;
    }
    for (let i = 0; i < WIDTH * HEIGHT; ++i) {
      // Suppress noisy internal texture gradients while creating a strong ridge along AI semantic boundaries.
      edgeMap[i] = rgbEdgeMapSnapshot[i] * 0.45 + aiEdgeValues[i] * 1.15;
    }
  }

  const originalBuildEdgeMapForAi = buildEdgeMap;
  buildEdgeMap = function buildEdgeMapWithAiSemanticSnap() {
    originalBuildEdgeMapForAi();
    rgbEdgeMapSnapshot = new Float32Array(edgeMap);
    applyBlendedEdgeMap();
  };

  async function loadAiEdgeMapForCurrentFrame({ force = false } = {}) {
    if (!aiMagneticEnabled) {
      return;
    }
    const pairKey = await resolvePairKey();
    if (!pairKey) {
      return;
    }
    const targetFrame = frame;
    const apiFrame = maskFrameFor(targetFrame);
    const useHighRes = Boolean(aiViewActive && aiState === "ready");
    const key = `${pairKey}:${apiFrame}:${useHighRes}`;
    if (!force && aiEdgeFrameKey === key && aiEdgeValues) {
      applyBlendedEdgeMap();
      return;
    }
    setAiMagneticStatus("正在计算 AI 语义边缘图...", "running");
    try {
      const resp = await fetch(
        scopedApiUrl(`api/ai-edge-map/${encodeURIComponent(pairKey)}/${apiFrame}`, pairKey),
        {
          method: "POST",
          headers: { "Content-Type": "application/json" },
          body: JSON.stringify({ useHighRes }),
        }
      );
      if (!resp.ok) {
        const err = await resp.json().catch(() => ({}));
        throw new Error(err.error || `HTTP ${resp.status}`);
      }
      const blob = await resp.blob();
      const bitmap = await createImageBitmap(blob);
      const canvas = document.createElement("canvas");
      canvas.width = WIDTH;
      canvas.height = HEIGHT;
      const ctx = canvas.getContext("2d");
      ctx.drawImage(bitmap, 0, 0, WIDTH, HEIGHT);
      bitmap.close?.();
      const pixels = ctx.getImageData(0, 0, WIDTH, HEIGHT).data;
      const values = new Uint8Array(WIDTH * HEIGHT);
      for (let i = 0; i < WIDTH * HEIGHT; ++i) {
        values[i] = pixels[i * 4];
      }
      if (frame !== targetFrame) {
        return;
      }
      aiEdgeValues = values;
      aiEdgeFrameKey = key;
      applyBlendedEdgeMap();
      setAiMagneticStatus("AI 语义磁力吸附已激活（画线时自动沿主体边缘贴合）", "ready");
    } catch (error) {
      if (frame === targetFrame) {
        setAiMagneticStatus(`AI 边缘图加载失败：${error.message}`, "error");
      }
    }
  }

  aiMagneticUi.toggle?.addEventListener("change", () => {
    aiMagneticEnabled = Boolean(aiMagneticUi.toggle.checked);
    if (aiMagneticEnabled) {
      void loadAiEdgeMapForCurrentFrame();
    } else {
      applyBlendedEdgeMap();
      setAiMagneticStatus("已切换回原图颜色梯度吸附");
    }
  });

  restoreWorkbenchControls();
  void refreshAutoCutoutSchemes();

  pollingMappingData();
})();
