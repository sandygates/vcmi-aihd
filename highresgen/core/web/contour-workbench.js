(() => {
  const CW_MESSAGES = {
    "zh-CN": {
      pageTitle: "抠图",
      traceMode: "半自动画线",
      traceModeTitle: "默认自由画线（沿原线往回滑撤销，路过端点自动吸附并连通，按空格直线闭合）；靠近断点自动续画；Shift 拉直边；Alt 显引导线（滚轮/右键切换算法，左键单击或 Enter 瞬时提交，拖动沿线描边）",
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
      genAllTitle: "为 {total} 个源图帧生成 AI 高清",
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
      toastSavedSvgShared: "已保存第 {frame} 帧（SVG 轮廓 + PNG mask，已共用至 {count} 处配对）",
      toastSavedOpen: "已保存第 {frame} 帧（仅 PNG mask，轮廓未闭合）",
      toastSavedOpenShared: "已保存第 {frame} 帧（仅 PNG mask，轮廓未闭合，已共用至 {count} 处配对）",
      savedSvgMask: "完整闭合轮廓已保存为 SVG，并更新 PNG mask。",
      savedSvgMaskShared: "完整闭合轮廓已保存为 SVG，并更新 PNG mask（共用至 {count} 处配对）。",
      savedOpenMask: "轮廓未完整闭合，已保存 PNG mask{reason}。",
      savedOpenMaskShared: "轮廓未完整闭合，已保存 PNG mask（共用至 {count} 处配对）{reason}。",
      frameSilentSaved: "第 {frame} 帧（{time}）：{summary}",
      frameSaved: "已保存第 {frame} 帧（{time}）：{summary}",
      saveFailed: "保存失败：{error}",
      schemePortrait: "BiRefNet 肖像",
      schemePortraitTitle: "BiRefNet 肖像：人像/发丝与头肩轮廓优先（MIT）",
      schemeGeneral: "BiRefNet 通用",
      schemeGeneralTitle: "BiRefNet 通用：通用生物/武器/道具轮廓（MIT）",
      schemeUnion: "BiRefNet 联合",
      schemeUnionTitle: "BiRefNet 联合：肖像与通用并集，减少配饰漏抠（MIT）",
      schemeBen2: "BEN2",
      schemeBen2Title: "BEN2 抠图：精细背景去除，毛发与边缘表现优秀（MIT）",
      schemeVitMatte: "ViTMatte 细边",
      schemeVitMatteTitle: "ViTMatte 细边：基于当前轮廓（或自动粗抠）生成 Trimap 精修软边与发丝（Apache-2.0）",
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
      colSource: "源图",
      colPairedTarget: "配对目标",
      sharedTargetsBadge: "共用 {count} 处配对",
      sharedTargetsTooltip: "共用同一套抠图（{count} 处配对）：\n{list}",
      sharedTargetsMore: "…等共 {count} 处",
      sharedTargetSelectAria: "切换共用此源图抠图的低清参考目标",
      sharedTargetPrevTitle: "上一个参考目标",
      sharedTargetNextTitle: "下一个参考目标",
      sharedTargetNoCutoutTag: "无抠图",
    },
    en: {
      pageTitle: "Cutout",
      traceMode: "Semi-Auto Trace",
      traceModeTitle: "Freehand by default (retrace backward to undo, auto-snaps & connects when passing endpoints, Space to close with straight line); click near open endpoint to continue; Shift for straight edge; Alt for guide (Wheel/Right-click switch algo, Left-click or Enter to commit, drag to trace)",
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
      genAllTitle: "Generate AI HD for {total} unique source frames",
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
      toastSavedSvgShared: "Saved frame {frame} (SVG contour + PNG mask, shared across {count} pairings)",
      toastSavedOpen: "Saved frame {frame} (PNG mask only; contour open)",
      toastSavedOpenShared: "Saved frame {frame} (PNG mask only; contour open, shared across {count} pairings)",
      savedSvgMask: "Closed contour saved as SVG and PNG mask updated.",
      savedSvgMaskShared: "Closed contour saved as SVG and PNG mask updated (shared across {count} pairings).",
      savedOpenMask: "Contour not fully closed; saved PNG mask{reason}.",
      savedOpenMaskShared: "Contour not fully closed; saved PNG mask (shared across {count} pairings){reason}.",
      frameSilentSaved: "Frame {frame} ({time}): {summary}",
      frameSaved: "Saved frame {frame} ({time}): {summary}",
      saveFailed: "Save failed: {error}",
      schemePortrait: "BiRefNet Portrait",
      schemePortraitTitle: "BiRefNet Portrait: prioritizes hair and head/shoulder edges (MIT)",
      schemeGeneral: "BiRefNet General",
      schemeGeneralTitle: "BiRefNet General: general creatures, weapons, and props (MIT)",
      schemeUnion: "BiRefNet Union",
      schemeUnionTitle: "BiRefNet Union: union of Portrait & General to retain accessories (MIT)",
      schemeBen2: "BEN2",
      schemeBen2Title: "BEN2: crisp foreground matting with strong hair & fine edge fidelity (MIT)",
      schemeVitMatte: "ViTMatte Edge",
      schemeVitMatteTitle: "ViTMatte: trimap soft-edge / hair refinement from current contour or coarse mask (Apache-2.0)",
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
      colSource: "Source",
      colPairedTarget: "Paired Target",
      sharedTargetsBadge: "Shared ({count})",
      sharedTargetsTooltip: "Shared cutout ({count} pairings):\n{list}",
      sharedTargetsMore: "... ({count} total)",
      sharedTargetSelectAria: "Switch low-res reference target sharing this source cutout",
      sharedTargetPrevTitle: "Previous reference target",
      sharedTargetNextTitle: "Next reference target",
      sharedTargetNoCutoutTag: "no cutout",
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
  let sourceGroupByKey = new Map();
  let pairKeyToSourceKey = new Map();
  let panelSourceItems = [];
  let panelSourcePairs = new Map();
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
        zoom: Math.max(MIN_FIT_CANVAS_ZOOM, Math.min(MAX_CANVAS_ZOOM, Number(zoom) || 2)),
        zoomAutoFit: Boolean(zoomAutoFit),
        showEndpoints: Boolean(showEndpoints),
        eraserRadius: Number(elements.eraserRadius?.value) || 8,
        snapRadius: Number(document.querySelector("#snapRadius")?.value) || 7,
        snapBias: Number(document.querySelector("#snapBias")?.value) || 4,
        showLowOverlay: Boolean(document.querySelector("#showLowOverlay")?.checked),
        showFactionOverlay: Boolean(document.querySelector("#showFactionOverlay")?.checked),
        altWheelSwitchAlgo: Boolean(altWheelSwitchAlgo),
        activeContourAlgo,
        lastUsedContourAlgo,
        contourAlgoOrder: [...contourAlgoOrder],
        enabledContourAlgos: { ...enabledContourAlgos },
        guideNearRadius: Number(guideNearRadius) || 8,
        guideLocalRadius: Number(guideLocalRadius) || 48,
        magicWandTolerance: Number(magicWandTolerance) || 22,
        mappingSearch,
        mappingDeduplicateFrames: Boolean(mappingDeduplicateFrames),
        lastPairByScope,
      }));
    } catch {
      // Ignore storage failures.
    }
  }

  const MIN_FIT_CANVAS_ZOOM = 0.05;
  const MIN_CANVAS_ZOOM = 0.25;
  const MAX_CANVAS_ZOOM = 10;
  const CANVAS_ZOOM_WHEEL_PERCENTS = [
    25, 50, 75, 100, 125, 150, 200, 250, 300, 400, 500, 600, 700, 800, 900, 1000,
  ];
  savedWorkbenchState = loadWorkbenchState();
  let zoomAutoFit = typeof savedWorkbenchState?.zoomAutoFit === "boolean"
    ? savedWorkbenchState.zoomAutoFit
    : true;
  let showEndpoints = typeof savedWorkbenchState?.showEndpoints === "boolean"
    ? savedWorkbenchState.showEndpoints
    : true;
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

  function describeTargetPair(pair) {
    if (!pair) {
      return "";
    }
    const leftItem = mappingLeftById.get(Number(pair.leftId));
    const ref = frameReference(leftItem, Number(pair.leftFrameIndex));
    const name = String(leftItem?.name || `#${pair.leftId}`);
    return `${name} ${ref.group}:${ref.frame}`;
  }

  function canonicalSourceRefForPair(pair) {
    const rightItem = mappingRightById.get(Number(pair.rightId));
    const ref = frameReference(rightItem, Number(pair.rightFrameIndex));
    const sourcePath = String(rightItem?.sourcePath || "").replaceAll("\\", "/").trim().toLowerCase();
    const name = String(rightItem?.name || "").replaceAll("\\", "/").trim().toLowerCase();
    if (sourcePath || name) {
      return `${sourcePath}|${name}:${ref.group}:${ref.frame}`;
    }
    return `${Number(pair.rightId)}:${Number(pair.rightFrameIndex)}`;
  }

  function buildPanelPairForSourceGroup(group) {
    const activeRaw = mappingPairs.get(group.activePairKey) || group.pairs[0];
    const targetLabels = group.pairs.map((candidate) => describeTargetPair(candidate));
    const maxListed = 12;
    const listLines = targetLabels.slice(0, maxListed);
    if (targetLabels.length > maxListed) {
      listLines.push(cwT("sharedTargetsMore", { count: targetLabels.length }));
    }
    const sharedTooltip = group.pairs.length > 1
      ? cwT("sharedTargetsTooltip", {
        count: group.pairs.length,
        list: listLines.join("\n"),
      })
      : "";
    return {
      leftId: group.rightId,
      leftFrameIndex: group.rightFrameIndex,
      rightId: Number(activeRaw.leftId),
      rightFrameIndex: Number(activeRaw.leftFrameIndex),
      rawPairKey: pairKey(activeRaw),
      cutoutMode: activeRaw.cutoutMode,
      sharedCount: group.pairs.length,
      sharedTooltip,
      searchText: targetLabels.join(" "),
    };
  }

  function rebuildSharedSourceGroups() {
    sourceGroupByKey = new Map();
    pairKeyToSourceKey = new Map();
    panelSourceItems = [];
    panelSourcePairs = new Map();

    const canonicalToSourceKey = new Map();
    const usedRightIds = new Set();

    for (const pair of mappingPairs.values()) {
      const rawKey = pairKey(pair);
      const canonical = canonicalSourceRefForPair(pair);
      let sourceKey = canonicalToSourceKey.get(canonical);
      if (!sourceKey) {
        sourceKey = `${Number(pair.rightId)}:${Number(pair.rightFrameIndex)}`;
        canonicalToSourceKey.set(canonical, sourceKey);
        sourceGroupByKey.set(sourceKey, {
          sourceKey,
          rightId: Number(pair.rightId),
          rightFrameIndex: Number(pair.rightFrameIndex),
          canonicalRef: canonical,
          pairs: [],
          activePairKey: "",
        });
        usedRightIds.add(Number(pair.rightId));
      }
      const group = sourceGroupByKey.get(sourceKey);
      group.pairs.push(pair);
      pairKeyToSourceKey.set(rawKey, sourceKey);
    }

    for (const item of mappingRightById.values()) {
      if (usedRightIds.has(Number(item.id))) {
        panelSourceItems.push(item);
      }
    }

    for (const group of sourceGroupByKey.values()) {
      group.pairs.sort((a, b) =>
        (Number(a.leftId) - Number(b.leftId))
        || (Number(a.leftFrameIndex) - Number(b.leftFrameIndex))
      );
      const preferred = group.pairs.find(
        (candidate) => String(candidate.cutoutMode || "").toLowerCase() !== "none"
      ) || group.pairs[0];
      group.activePairKey = preferred ? pairKey(preferred) : "";
      panelSourcePairs.set(group.sourceKey, buildPanelPairForSourceGroup(group));
    }
  }

  function sourceGroupForPairKey(rawKey) {
    const sourceKey = rawKey ? pairKeyToSourceKey.get(rawKey) : "";
    return sourceKey ? sourceGroupByKey.get(sourceKey) || null : null;
  }

  function setGroupActiveTargetPair(rawKey) {
    const group = sourceGroupForPairKey(rawKey);
    if (!group || !mappingPairs.has(rawKey)) {
      return null;
    }
    if (group.activePairKey !== rawKey) {
      group.activePairKey = rawKey;
      panelSourcePairs.set(group.sourceKey, buildPanelPairForSourceGroup(group));
    }
    return group;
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
    return atlasThumb(kind === "target" ? "source" : "target", item, frameIndex);
  }

  let sharedTargetBarEl = null;
  let sharedTargetBadgeEl = null;
  let sharedTargetSelectEl = null;
  let sharedTargetPrevBtn = null;
  let sharedTargetNextBtn = null;

  function ensureSharedTargetBar() {
    if (sharedTargetBarEl) {
      return sharedTargetBarEl;
    }
    const lowTitle = document.querySelector("#lowReferenceTitle");
    if (!lowTitle) {
      return null;
    }
    const bar = document.createElement("div");
    bar.id = "sharedTargetBar";
    bar.className = "shared-target-bar";
    bar.hidden = true;
    bar.innerHTML = `
      <div class="shared-target-meta">
        <span id="sharedTargetBadge" class="shared-target-badge"></span>
        <div class="shared-target-nav">
          <button id="sharedTargetPrev" type="button" class="shared-target-nav-btn">‹</button>
          <button id="sharedTargetNext" type="button" class="shared-target-nav-btn">›</button>
        </div>
      </div>
      <select id="sharedTargetSelect" class="shared-target-select"></select>
    `;
    lowTitle.insertAdjacentElement("afterend", bar);
    sharedTargetBarEl = bar;
    sharedTargetBadgeEl = bar.querySelector("#sharedTargetBadge");
    sharedTargetSelectEl = bar.querySelector("#sharedTargetSelect");
    sharedTargetPrevBtn = bar.querySelector("#sharedTargetPrev");
    sharedTargetNextBtn = bar.querySelector("#sharedTargetNext");

    sharedTargetSelectEl.addEventListener("change", () => {
      const nextKey = sharedTargetSelectEl.value;
      if (nextKey && mappingPairs.has(nextKey)) {
        void switchSharedReferenceTarget(nextKey);
      }
    });
    const stepTarget = (delta) => {
      const group = sourceGroupForPairKey(activePairKey);
      if (!group || group.pairs.length < 2) {
        return;
      }
      const idx = group.pairs.findIndex((p) => pairKey(p) === activePairKey);
      const base = idx >= 0 ? idx : 0;
      const nextIdx = (base + delta + group.pairs.length) % group.pairs.length;
      const nextPair = group.pairs[nextIdx];
      if (nextPair) {
        void switchSharedReferenceTarget(pairKey(nextPair));
      }
    };
    sharedTargetPrevBtn.addEventListener("click", () => stepTarget(-1));
    sharedTargetNextBtn.addEventListener("click", () => stepTarget(1));
    return bar;
  }

  function syncSharedTargetBar(pairOverride = null) {
    const bar = ensureSharedTargetBar();
    if (!bar) {
      return;
    }
    const pair = pairOverride || mappingPairForCurrentFrame();
    const rawKey = pair ? pairKey(pair) : activePairKey;
    const group = sourceGroupForPairKey(rawKey);
    const wasHidden = bar.hidden;
    if (!group || group.pairs.length <= 1) {
      bar.hidden = true;
      if (!wasHidden) {
        requestAnimationFrame(() => updateZoom());
      }
      return;
    }
    bar.hidden = false;
    if (wasHidden) {
      requestAnimationFrame(() => updateZoom());
    }
    sharedTargetBadgeEl.textContent = cwT("sharedTargetsBadge", {
      count: group.pairs.length,
    });
    sharedTargetSelectEl.setAttribute("aria-label", cwT("sharedTargetSelectAria"));
    sharedTargetPrevBtn.title = cwT("sharedTargetPrevTitle");
    sharedTargetNextBtn.title = cwT("sharedTargetNextTitle");

    const optionsSig = group.pairs
      .map((p) => `${pairKey(p)}:${String(p.cutoutMode || "")}:${cwLang()}`)
      .join("|");
    if (sharedTargetSelectEl.dataset.sig !== optionsSig) {
      sharedTargetSelectEl.dataset.sig = optionsSig;
      const fragment = document.createDocumentFragment();
      for (const candidate of group.pairs) {
        const option = document.createElement("option");
        const key = pairKey(candidate);
        option.value = key;
        const noCutout = String(candidate.cutoutMode || "").toLowerCase() === "none";
        option.textContent = noCutout
          ? `${describeTargetPair(candidate)} (${cwT("sharedTargetNoCutoutTag")})`
          : describeTargetPair(candidate);
        fragment.append(option);
      }
      sharedTargetSelectEl.replaceChildren(fragment);
    }
    if (sharedTargetSelectEl.value !== rawKey) {
      sharedTargetSelectEl.value = rawKey;
    }
  }

  function syncMappingPanel(pairOverride = null) {
    const pair = pairOverride || mappingPairForCurrentFrame();
    const rawKey = pair ? pairKey(pair) : activePairKey;
    const group = setGroupActiveTargetPair(rawKey) || sourceGroupForPairKey(rawKey);
    mappingPanel.setData({
      items: panelSourceItems,
      rightById: mappingLeftById,
      pairs: panelSourcePairs,
      selectedId: group ? Number(group.rightId) : null,
      selectedFrame: group ? Number(group.rightFrameIndex) : 0,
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
      groupCountMode: "visible",
      columnLabels: {
        path: cwT("colSource"),
        source: cwT("colPairedTarget"),
      },
    });
    syncSharedTargetBar(pair);
  }

  async function switchSharedReferenceTarget(nextRawPairKey) {
    const pair = nextRawPairKey ? mappingPairs.get(nextRawPairKey) : null;
    if (!pair) {
      return;
    }
    if (nextRawPairKey === activePairKey) {
      syncMappingPanel(pair);
      return;
    }
    activePairKey = nextRawPairKey;
    setGroupActiveTargetPair(nextRawPairKey);
    updateViewState({
      pair: activePairKey,
      frame: Number(pair.rightFrameIndex),
    });
    syncMappingPanel(pair);
    saveWorkbenchState();
    const effectiveFrame = Number(pair.rightFrameIndex);
    void refreshWorkspaceFilePath(nextRawPairKey, effectiveFrame);
    await reloadTargetReferenceOnly(nextRawPairKey, effectiveFrame);
  }

  async function selectPair(pair) {
    if (!pair) {
      return;
    }
    const nextPairKey = pairKey(pair);
    const nextSourceKey = pairKeyToSourceKey.get(nextPairKey) || "";
    const currentSourceKey = activePairKey
      ? (pairKeyToSourceKey.get(activePairKey) || "")
      : "";
    if (nextSourceKey && nextSourceKey === currentSourceKey) {
      await switchSharedReferenceTarget(nextPairKey);
      return;
    }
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
    setGroupActiveTargetPair(nextPairKey);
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
    const rightId = Number(event.detail.id);
    const currentGroup = sourceGroupForPairKey(activePairKey);
    if (currentGroup && Number(currentGroup.rightId) === rightId) {
      return;
    }
    const group = Array.from(sourceGroupByKey.values()).find(
      (candidate) => Number(candidate.rightId) === rightId
    );
    if (group) {
      void selectPair(mappingPairs.get(group.activePairKey));
    }
  });
  mappingPanel.addEventListener("select-frame", (event) => {
    const id = Number(event.detail.leftId);
    const frameIndex = Number(event.detail.frameIndex);
    const key = `${id}:${frameIndex}`;
    if (event.detail?.pairKey) {
      const group = sourceGroupByKey.get(key);
      if (group) {
        void selectPair(mappingPairs.get(group.activePairKey));
      }
      return;
    }
    // External callers (e.g. nativeEditors.updateParams) pass raw target pairKey.
    const rawPair = mappingPairs.get(key);
    if (rawPair) {
      void selectPair(rawPair);
      return;
    }
    const fallbackGroup = sourceGroupByKey.get(key);
    if (fallbackGroup) {
      void selectPair(mappingPairs.get(fallbackGroup.activePairKey));
    }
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
    rebuildSharedSourceGroups();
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
        const firstGroup = sourceGroupByKey.values().next().value || null;
        if (firstGroup?.activePairKey) {
          activePairKey = firstGroup.activePairKey;
        } else {
          const firstPair = mappingPairs.values().next().value || null;
          if (firstPair) {
            activePairKey = pairKey(firstPair);
          }
        }
      }
    }
    setGroupActiveTargetPair(activePairKey);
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
          process: (data.documentProcess && typeof data.documentProcess === "object")
            ? data.documentProcess
            : (data.process && typeof data.process === "object" ? data.process : {}),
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
    const statusKey = pairKeyToSourceKey.get(pair) || pair;
    aiStatusByKey.set(statusKey, state);
    mappingPanel.setData({
      showAiStatus: true,
      aiStatusByKey,
    });
    syncGenerateAllButton();
  }

  function syncGenerateAllButton() {
    const total = sourceGroupByKey.size || mappingPairs.size;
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
      for (const [sourceKey, group] of sourceGroupByKey.entries()) {
        let resolvedState = data.statuses?.[group.activePairKey];
        if (!resolvedState) {
          for (const candidate of group.pairs) {
            const candidateState = data.statuses?.[pairKey(candidate)];
            if (candidateState) {
              resolvedState = candidateState;
              break;
            }
          }
        }
        statuses.set(sourceKey, resolvedState || "missing");
      }
      aiStatusByKey = statuses;
      mappingPanel.setData({
        showAiStatus: true,
        aiStatusByKey,
      });
      syncGenerateAllButton();

      if (aiGenerateAllActive) {
        const total = sourceGroupByKey.size || mappingPairs.size;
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
      const total = Number(data.total ?? (sourceGroupByKey.size || mappingPairs.size));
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

  function aiSourceContextKey(pairKeyValue, frameValue) {
    const sourceKey = pairKeyValue
      ? (pairKeyToSourceKey.get(pairKeyValue) || pairKeyValue)
      : "";
    return `${sourceKey}:${frameValue}`;
  }

  function loadAiPreview(pair, frameValue) {
    aiState = "loading";
    aiStatusMessage = cwT("aiLoading");
    syncAiControls();
    const expectedContextKey = aiSourceContextKey(pair, frameValue);
    const image = new Image();
    image.addEventListener("load", () => {
      if (aiSourceContextKey(currentAiPairKey(), frame) !== expectedContextKey) {
        return;
      }
      aiPreviewImage = image;
      aiState = "ready";
      aiStatusMessage = cwT("aiCacheReady");
      setAiStatus(pair, "ready");
      syncAiControls();
      if (aiViewActive) {
        invalidateContourAlgoCaches();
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
    const statusContextKey = aiSourceContextKey(pair, frame);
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
    const generationContextKey = aiSourceContextKey(pair, frame);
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
    const key = aiSourceContextKey(pair, frame);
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
    invalidateContourAlgoCaches();
    syncAiControls();
    render();
    saveWorkbenchState();
  });
  aiImageViewButton.addEventListener("click", () => {
    if (aiState === "ready" && aiPreviewImage) {
      aiViewActive = true;
      invalidateContourAlgoCaches();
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
  syncMappingPanel = function syncMappingPanelWithAiSource(pairOverride = null) {
    originalSyncMappingPanel(pairOverride);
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

  async function reloadTargetReferenceOnly(pairKeyValue, frameValue) {
    if (!pairKeyValue || !mappingPairs.has(pairKeyValue)) {
      return false;
    }
    if (!activePairSourceImage) {
      const ok = await ensurePairImagesLoaded(pairKeyValue, frameValue);
      if (ok) {
        extractLowReference();
        render();
      }
      return ok;
    }
    const seq = ++pairImageLoadSeq;
    const apiFrame = maskFrameFor(frameValue);
    const targetUrl =
      nativeTargetImageUrl(pairKeyValue)
      || mappingPairUrl("target", pairKeyValue, apiFrame);
    const tgtImg = await loadCachedPairImage(targetUrl);
    if (seq !== pairImageLoadSeq || pairKeyValue !== activePairKey) {
      return false;
    }
    activePairTargetImage = tgtImg;
    activePairImageKey = pairKeyValue;
    extractLowReference();
    render();
    return true;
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

  function describeArchiveReference(reference, frameIndex = null) {
    if (!reference) {
      return "";
    }
    const coord = `${reference.group}:${reference.frame}`;
    const hasIndex = Number.isInteger(frameIndex) && frameIndex >= 0;
    const location = hasIndex
      ? `${reference.entry} #${frameIndex} (${coord})`
      : `${reference.entry}:${coord}`;
    return reference.file
      ? `${reference.file} › ${location}`
      : String(reference.reference || location);
  }

  function workspaceFileRow(label, path, missing = false, displayOverride = "") {
    const row = document.createElement("button");
    row.type = "button";
    row.className = "workspace-file-row";
    row.dataset.missing = String(Boolean(missing));
    const shownPath = displayOverride || path;
    const displayValue = missing ? `${shownPath}${cwT("filePathNotCreated")}` : shownPath;
    row.title = `${label}: ${displayValue}\n${cwT("filePathCopyTitle")}`;
    const labelEl = document.createElement("span");
    labelEl.className = "workspace-file-label";
    labelEl.textContent = label;
    const valueEl = document.createElement("span");
    valueEl.className = "workspace-file-value";
    valueEl.textContent = displayValue;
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

  function renderWorkspaceFilePath(info, frameValue = null) {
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
    const frameIndex = Number.isInteger(Number(frameValue)) && Number(frameValue) >= 0
      ? Number(frameValue)
      : null;
    const sourceCopyText = describeArchiveReference(info.source);
    const sourceDisplayText = describeArchiveReference(info.source, frameIndex);
    container.replaceChildren(
      workspaceFileRow(cwT("filePathSource"), sourceCopyText, false, sourceDisplayText),
      workspaceFileRow(
        cwT("filePathContour"),
        String(info.contourPath || ""),
        !info.contourExists
      )
    );
    container.title = [
      `${cwT("filePathSource")}: ${sourceDisplayText}`,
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
      renderWorkspaceFilePath(info, maskFrameFor(frameValue));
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
      const savedPairKey = await resolvePairKey();
      const response = await fetch(
        mappingPairUrl("save", savedPairKey, saveFrame),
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
      const savedGroup = sourceGroupForPairKey(savedPairKey);
      const sharedCount = Number(
        result.sharedPairCount
        || savedGroup?.pairs?.length
        || 1
      );
      if (savedGroup) {
        for (const candidate of savedGroup.pairs) {
          const isPrimary = pairKey(candidate) === savedPairKey;
          const existingMode = String(candidate.cutoutMode || "").toLowerCase();
          if (isPrimary || existingMode !== "none") {
            candidate.cutoutMode = "manual";
          }
        }
        panelSourcePairs.set(
          savedGroup.sourceKey,
          buildPanelPairForSourceGroup(savedGroup)
        );
      }
      if (savedPairKey === activePairKey) {
        void refreshWorkspaceFilePath(savedPairKey, displayFrame);
        syncSharedTargetBar();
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
      const reasonText = contourState.reason
        ? (cwLang() === "en" ? ` (${contourState.reason})` : `（${contourState.reason}）`)
        : "";
      const summary = isSvg
        ? (sharedCount > 1
          ? cwT("savedSvgMaskShared", { count: sharedCount })
          : cwT("savedSvgMask"))
        : (sharedCount > 1
          ? cwT("savedOpenMaskShared", { count: sharedCount, reason: reasonText })
          : cwT("savedOpenMask", { reason: reasonText }));
      setStatus(
        silent
          ? cwT("frameSilentSaved", { frame: displayFrame, time: savedTime, summary })
          : cwT("frameSaved", { frame: displayFrame, time: savedTime, summary }),
        "saved"
      );
      if (!silent) {
        showContourToast(
          isSvg
            ? (sharedCount > 1
              ? cwT("toastSavedSvgShared", { frame: displayFrame, count: sharedCount })
              : cwT("toastSavedSvg", { frame: displayFrame }))
            : (sharedCount > 1
              ? cwT("toastSavedOpenShared", { frame: displayFrame, count: sharedCount })
              : cwT("toastSavedOpen", { frame: displayFrame })),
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
  contourSvg.setAttribute("preserveAspectRatio", "none");
  contourSvg.setAttribute("aria-hidden", "true");
  elements.stage.append(contourSvg);
  let contourSvgSignature = "";

  function currentCanvasDisplayScales() {
    const rect = elements.overlayCanvas?.getBoundingClientRect?.();
    if (
      rect
      && rect.width > 0
      && rect.height > 0
      && OVERLAY_WIDTH > 0
      && OVERLAY_HEIGHT > 0
    ) {
      return {
        scaleX: rect.width / OVERLAY_WIDTH,
        scaleY: rect.height / OVERLAY_HEIGHT,
      };
    }
    const fallback = Math.max(1, Number(zoom) || 2);
    return { scaleX: fallback, scaleY: fallback };
  }

  function currentCanvasDisplayScale() {
    const { scaleX, scaleY } = currentCanvasDisplayScales();
    return Math.min(scaleX, scaleY);
  }

  function svgVisualScaleFactor() {
    const scale = currentCanvasDisplayScale();
    if (scale < 1) {
      return Math.min(1.5, 0.35 + 0.65 / Math.max(0.25, scale));
    }
    return Math.max(0.22, Math.min(1, 2.4 / Math.max(1, scale)));
  }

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
    const factor = svgVisualScaleFactor();
    const baseScale = Math.max(0.01, currentCanvasDisplayScale());
    const data = compactSvgPathData(pathPoints, { closed });
    const line = document.createElementNS(svgNamespace, "path");
    line.setAttribute("d", data);
    line.setAttribute("fill", "none");
    line.setAttribute("stroke", color);
    line.setAttribute("stroke-width", String(roundedSvgValue(1.5 * factor * baseScale, 3)));
    line.setAttribute("vector-effect", "non-scaling-stroke");
    line.setAttribute("stroke-linecap", "round");
    line.setAttribute("stroke-linejoin", "round");
    if (dashed) {
      line.setAttribute(
        "stroke-dasharray",
        `${roundedSvgValue(4 * factor * baseScale, 2)} ${roundedSvgValue(3 * factor * baseScale, 2)}`
      );
    }
    if (className) {
      line.classList.add(...className.split(/\s+/).filter(Boolean));
    }
    line.style.filter = `drop-shadow(0 0 ${roundedSvgValue(0.9 * factor, 2)}px ${haloColor})`;
    group.append(line);
  }

  function appendSvgPoint(group, point, {
    radius,
    fill,
    stroke,
    className = "",
  }) {
    const factor = svgVisualScaleFactor();
    const { scaleX, scaleY } = currentCanvasDisplayScales();
    const baseScale = Math.max(0.01, Math.min(scaleX, scaleY));
    const screenRadius = radius * factor * baseScale;
    const coordinate = svgCoordinate(point);
    const ellipse = document.createElementNS(svgNamespace, "ellipse");
    ellipse.setAttribute("cx", String(coordinate.x));
    ellipse.setAttribute("cy", String(coordinate.y));
    ellipse.setAttribute("rx", String(roundedSvgValue(screenRadius / Math.max(0.01, scaleX), 3)));
    ellipse.setAttribute("ry", String(roundedSvgValue(screenRadius / Math.max(0.01, scaleY), 3)));
    ellipse.setAttribute("fill", fill);
    ellipse.setAttribute("stroke", stroke);
    ellipse.setAttribute("stroke-width", String(roundedSvgValue(0.8 * factor * baseScale, 3)));
    ellipse.setAttribute("vector-effect", "non-scaling-stroke");
    if (className) {
      ellipse.classList.add(...className.split(/\s+/).filter(Boolean));
    }
    group.append(ellipse);
  }

  function activeTraceEndpointHighlights() {
    const keys = [];
    let selfClosePoint = null;
    if (isTraceDisplayMode()) {
      if (!activeTraceStroke && traceHoverEndpoint) {
        keys.push(endpointKey(traceHoverEndpoint));
      } else if (activeTraceStroke && !activeTraceStroke.autoPreview) {
        if (activeTraceStroke.continuationSource) {
          keys.push(endpointKey(activeTraceStroke.continuationSource));
        }
        if (activeTraceStroke.snappedTargetEndpoint) {
          keys.push(endpointKey(activeTraceStroke.snappedTargetEndpoint));
        } else if (activeTraceStroke.selfCloseLoop && activeTraceStroke.points?.length) {
          selfClosePoint = activeTraceStroke.points[0];
        }
      }
    }
    return { keys, selfClosePoint };
  }

  function stableSvgSignature(closedEdges) {
    const svgScale = roundedSvgValue(svgVisualScaleFactor(), 2);
    const { scaleX, scaleY } = currentCanvasDisplayScales();
    const displayScales = [roundedSvgValue(scaleX, 2), roundedSvgValue(scaleY, 2)];
    if (isTraceDisplayMode()) {
      const { keys, selfClosePoint } = activeTraceEndpointHighlights();
      return JSON.stringify({
        mode,
        frame,
        showEndpoints: Boolean(showEndpoints),
        svgScale,
        displayScales,
        highlightedEndpoints: keys,
        selfClosePoint,
        traceSegments,
        traceLinks,
        closedSegments: [...closedEdges.segmentIndices],
        closedLinks: [...closedEdges.linkIndices],
      });
    }
    return JSON.stringify({
      mode,
      showEndpoints: Boolean(showEndpoints),
      svgScale,
      displayScales,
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
      const { keys, selfClosePoint } = activeTraceEndpointHighlights();
      const highlightedKeySet = new Set(keys);
      if (showEndpoints || highlightedKeySet.size > 0) {
        for (const endpoint of traceEndpoints()) {
          const connected = endpointIsConnected(endpoint);
          const highlighted = highlightedKeySet.has(endpointKey(endpoint));
          if (!showEndpoints && !highlighted) {
            continue;
          }
          appendSvgPoint(nodes, endpoint.point, {
            radius: 2.4,
            fill: highlighted
              ? "#22c55e"
              : connected
                ? contourColors.connected
                : contourColors.unconnected,
            stroke: highlighted
              ? "#123b43"
              : connected
                ? "#f3f5f7"
                : "#123b43",
            className: `contour-endpoint ${
              highlighted
                ? "is-hovered"
                : connected
                  ? "is-connected"
                  : "is-pending"
            }`,
          });
        }
      }
      if (selfClosePoint) {
        appendSvgPoint(nodes, selfClosePoint, {
          radius: 2.4,
          fill: "#22c55e",
          stroke: "#123b43",
          className: "contour-endpoint is-hovered",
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
    if (showEndpoints) {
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
    if (isTraceDisplayMode() && !activeTraceStroke && traceHoverGuide?.referencePoints?.length >= 2) {
      const hoverPoints = traceHoverGuide.referencePoints;
      overlayContext.beginPath();
      overlayContext.moveTo(hoverPoints[0].x, hoverPoints[0].y);
      for (let index = 1; index < hoverPoints.length; index += 1) {
        overlayContext.lineTo(hoverPoints[index].x, hoverPoints[index].y);
      }
      overlayContext.lineWidth = 3.5;
      overlayContext.strokeStyle = "#123b43";
      overlayContext.stroke();
      overlayContext.setLineDash([4, 3]);
      overlayContext.lineWidth = 2;
      overlayContext.strokeStyle = contourColors.guide;
      overlayContext.stroke();
      overlayContext.setLineDash([]);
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
      if (!autoPreview && activeTraceStroke.straightAnchor) {
        const anchor = activeTraceStroke.straightAnchor;
        const tip = strokePoints[strokePoints.length - 1] || anchor;
        overlayContext.beginPath();
        overlayContext.moveTo(anchor.x, anchor.y);
        overlayContext.lineTo(tip.x, tip.y);
        overlayContext.setLineDash([4, 3]);
        overlayContext.lineWidth = 1.8;
        overlayContext.strokeStyle = "#38bdf8";
        overlayContext.stroke();
        overlayContext.setLineDash([]);
        overlayContext.beginPath();
        overlayContext.arc(anchor.x, anchor.y, 2.8, 0, Math.PI * 2);
        overlayContext.fillStyle = "#38bdf8";
        overlayContext.strokeStyle = "#123b43";
        overlayContext.lineWidth = 1.2;
        overlayContext.fill();
        overlayContext.stroke();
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

  // ==================== 画线模式：默认自由画线、断点续画提示、沿线回退撤销、Shift 直边辅助、空格直线闭合、Alt 引导线 + 左键单击/Enter 瞬时确认 ====================
  let traceGuideModifierHeld = false;
  let traceStraightModifierHeld = false;
  let traceHoverCursor = null;
  let traceHoverEndpoint = null;
  let traceHoverGuide = null;
  let traceHoverGuidePoint = null;
  let traceSuppressContextMenuUntil = 0;
  let traceCanvasHintTimer = null;

  // ==================== 多算法快速找轮廓引擎（脊线 / LiveWire / 魔棒 / SLIC 超像素 / 交互式 GrabCut） ====================
  const CONTOUR_FINDER_ALGOS = [
    { id: "ridge", zh: "脊线追踪", en: "Ridge Trace" },
    { id: "livewire", zh: "LiveWire 最短路径", en: "LiveWire" },
    { id: "magicwand", zh: "颜色魔棒", en: "Magic Wand" },
    { id: "superpixel", zh: "SLIC 超像素", en: "SLIC Superpixel" },
    { id: "grabcut", zh: "交互式 GrabCut", en: "Interactive GrabCut" },
  ];

  let altWheelSwitchAlgo = typeof savedWorkbenchState?.altWheelSwitchAlgo === "boolean"
    ? savedWorkbenchState.altWheelSwitchAlgo
    : (typeof savedWorkbenchState?.ctrlWheelSwitchAlgo === "boolean"
      ? savedWorkbenchState.ctrlWheelSwitchAlgo
      : true);
  let enabledContourAlgos = {
    ridge: true,
    livewire: true,
    magicwand: true,
    superpixel: true,
    grabcut: true,
  };
  if (savedWorkbenchState?.enabledContourAlgos && typeof savedWorkbenchState.enabledContourAlgos === "object") {
    for (const algo of CONTOUR_FINDER_ALGOS) {
      if (typeof savedWorkbenchState.enabledContourAlgos[algo.id] === "boolean") {
        enabledContourAlgos[algo.id] = savedWorkbenchState.enabledContourAlgos[algo.id];
      }
    }
    if (!CONTOUR_FINDER_ALGOS.some((a) => enabledContourAlgos[a.id])) {
      enabledContourAlgos.ridge = true;
    }
  }
  function sanitizeContourAlgoOrder(rawOrder) {
    const validIds = CONTOUR_FINDER_ALGOS.map((a) => a.id);
    const out = [];
    if (Array.isArray(rawOrder)) {
      for (const id of rawOrder) {
        if (validIds.includes(id) && !out.includes(id)) {
          out.push(id);
        }
      }
    }
    for (const id of validIds) {
      if (!out.includes(id)) {
        out.push(id);
      }
    }
    return out;
  }

  let contourAlgoOrder = sanitizeContourAlgoOrder(savedWorkbenchState?.contourAlgoOrder);
  let lastUsedContourAlgo = (
    typeof savedWorkbenchState?.lastUsedContourAlgo === "string"
    && contourAlgoOrder.includes(savedWorkbenchState.lastUsedContourAlgo)
    && enabledContourAlgos[savedWorkbenchState.lastUsedContourAlgo]
  )
    ? savedWorkbenchState.lastUsedContourAlgo
    : "";
  let activeContourAlgo = lastUsedContourAlgo || contourAlgoOrder.find((id) => enabledContourAlgos[id]) || "ridge";
  let guideNearRadius = Number.isFinite(Number(savedWorkbenchState?.guideNearRadius))
    ? Math.max(2, Math.min(36, Math.round(Number(savedWorkbenchState.guideNearRadius))))
    : 8;
  let guideLocalRadius = Number.isFinite(Number(savedWorkbenchState?.guideLocalRadius))
    ? Math.max(16, Math.min(260, Math.round(Number(savedWorkbenchState.guideLocalRadius))))
    : 48;
  let magicWandTolerance = Number.isFinite(Number(savedWorkbenchState?.magicWandTolerance))
    ? Math.max(6, Math.min(60, Math.round(Number(savedWorkbenchState.magicWandTolerance))))
    : 22;

  function isGuideRangeUnlimited() {
    return guideLocalRadius >= 260;
  }

  function pointToSegmentDistance(px, py, ax, ay, bx, by) {
    const abx = bx - ax;
    const aby = by - ay;
    const lenSq = abx * abx + aby * aby;
    if (lenSq <= 1e-6) {
      return Math.hypot(px - ax, py - ay);
    }
    const t = Math.max(0, Math.min(1, ((px - ax) * abx + (py - ay) * aby) / lenSq));
    return Math.hypot(px - (ax + abx * t), py - (ay + aby * t));
  }

  function minDistanceToPolyline(point, pts) {
    if (!point || !Array.isArray(pts) || pts.length === 0) {
      return Infinity;
    }
    if (pts.length === 1) {
      return Math.hypot(point.x - pts[0].x, point.y - pts[0].y);
    }
    let best = Infinity;
    for (let i = 1; i < pts.length; i += 1) {
      const d = pointToSegmentDistance(point.x, point.y, pts[i - 1].x, pts[i - 1].y, pts[i].x, pts[i].y);
      if (d < best) {
        best = d;
      }
    }
    return best;
  }

  function guideHoldTolerance() {
    return Math.max(12, Math.round(guideNearRadius * 1.5));
  }

  function densifyPolylineForClipping(pts, maxStep = 2.0) {
    if (!Array.isArray(pts) || pts.length < 2) {
      return Array.isArray(pts) ? pts.slice() : [];
    }
    const out = [{ x: pts[0].x, y: pts[0].y }];
    for (let i = 1; i < pts.length; i += 1) {
      const prev = pts[i - 1];
      const cur = pts[i];
      const dist = Math.hypot(cur.x - prev.x, cur.y - prev.y);
      if (dist > maxStep) {
        const steps = Math.ceil(dist / maxStep);
        for (let s = 1; s <= steps; s += 1) {
          const r = s / steps;
          out.push({
            x: prev.x + (cur.x - prev.x) * r,
            y: prev.y + (cur.y - prev.y) * r,
          });
        }
      } else {
        out.push({ x: cur.x, y: cur.y });
      }
    }
    return out;
  }

  function isArtificialCanvasBorderPoint(pt) {
    return pt.x <= 1.2 || pt.x >= WIDTH - 2.2 || pt.y <= 1.2 || pt.y >= HEIGHT - 2.2;
  }

  function nearestBoundedTraceSeed(point, maxRadius, previousPoint = null, previousDirection = null) {
    const radius = Math.max(2, Math.ceil(maxRadius));
    const minX = Math.max(1, Math.round(point.x) - radius);
    const maxX = Math.min(WIDTH - 2, Math.round(point.x) + radius);
    const minY = Math.max(1, Math.round(point.y) - radius);
    const maxY = Math.min(HEIGHT - 2, Math.round(point.y) + radius);
    let best = null;
    let bestScore = Number.NEGATIVE_INFINITY;
    for (let y = minY; y <= maxY; y += 1) {
      for (let x = minX; x <= maxX; x += 1) {
        const distance = Math.hypot(x - point.x, y - point.y);
        if (distance > maxRadius) {
          continue;
        }
        const strength = edgeMap[y * WIDTH + x];
        if (strength < minimumEdgeStrength) {
          continue;
        }
        let dirBonus = 0;
        if (previousPoint && previousDirection) {
          const mx = x - previousPoint.x;
          const my = y - previousPoint.y;
          const ml = Math.hypot(mx, my);
          if (ml > 0.001) {
            const align = (mx * previousDirection.x + my * previousDirection.y) / ml;
            dirBonus = align * 4;
          }
        }
        const score = Math.min(strength, 60) * 0.45 - distance * (2.6 + snapBias * 0.2) + dirBonus;
        if (score > bestScore) {
          bestScore = score;
          best = { x, y, strength };
        }
      }
    }
    return best;
  }

  // Strictly enforce that any guide line passes within `nearRadius` of `point`,
  // and clip overly long contours to the continuous local segment within `localRadius`
  // around `point` so guides never jump or sprawl far away from where the user pointed.
  function clipGuideToLocalRange(
    referencePoints,
    point,
    {
      closed = false,
      nearRadius = guideNearRadius,
      localRadius = guideLocalRadius,
      trimCanvasBorder = false,
    } = {}
  ) {
    if (!Array.isArray(referencePoints) || referencePoints.length < 2 || !point) {
      return null;
    }
    const dense = densifyPolylineForClipping(referencePoints, 2.0);
    const cursorNearBorder = isArtificialCanvasBorderPoint(point);

    let bestIdx = -1;
    let bestDist = Infinity;
    for (let i = 0; i < dense.length; i += 1) {
      const p = dense[i];
      if (trimCanvasBorder && !cursorNearBorder && isArtificialCanvasBorderPoint(p)) {
        continue;
      }
      const d = Math.hypot(p.x - point.x, p.y - point.y);
      if (d < bestDist) {
        bestDist = d;
        bestIdx = i;
      }
    }
    for (let i = 1; i < dense.length; i += 1) {
      const a = dense[i - 1];
      const b = dense[i];
      if (trimCanvasBorder && !cursorNearBorder && isArtificialCanvasBorderPoint(a) && isArtificialCanvasBorderPoint(b)) {
        continue;
      }
      const d = pointToSegmentDistance(point.x, point.y, a.x, a.y, b.x, b.y);
      if (d < bestDist) {
        bestDist = d;
        bestIdx = Math.hypot(a.x - point.x, a.y - point.y) <= Math.hypot(b.x - point.x, b.y - point.y) ? i - 1 : i;
      }
    }
    if (bestIdx < 0 || bestDist > nearRadius) {
      return null;
    }

    const unlimited = localRadius >= 260;
    const withinAll = !unlimited && dense.every((p) => {
      if (trimCanvasBorder && !cursorNearBorder && isArtificialCanvasBorderPoint(p)) {
        return false;
      }
      return Math.hypot(p.x - point.x, p.y - point.y) <= localRadius;
    });
    if (unlimited && !(trimCanvasBorder && !cursorNearBorder && dense.some(isArtificialCanvasBorderPoint))) {
      return { referencePoints, closed };
    }
    if (withinAll) {
      return { referencePoints, closed };
    }

    const effectiveLocalR = unlimited ? 1e6 : localRadius;
    const isAllowed = (p) => {
      if (trimCanvasBorder && !cursorNearBorder && isArtificialCanvasBorderPoint(p)) {
        return false;
      }
      return Math.hypot(p.x - point.x, p.y - point.y) <= effectiveLocalR;
    };

    if (closed) {
      const ring = dense.slice();
      if (ring.length >= 2 && Math.hypot(ring[0].x - ring[ring.length - 1].x, ring[0].y - ring[ring.length - 1].y) <= 1.2) {
        ring.pop();
      }
      const M = ring.length;
      if (M < 3) {
        return null;
      }
      const start = Math.min(bestIdx, M - 1);
      if (!isAllowed(ring[start])) {
        return null;
      }
      const back = [];
      let stepsBack = 0;
      while (stepsBack < M - 1) {
        const idx = (start - 1 - stepsBack + M * 4) % M;
        if (!isAllowed(ring[idx])) {
          break;
        }
        back.push(ring[idx]);
        stepsBack += 1;
      }
      const fwd = [];
      let stepsFwd = 0;
      while (stepsFwd + stepsBack < M - 1) {
        const idx = (start + 1 + stepsFwd) % M;
        if (!isAllowed(ring[idx])) {
          break;
        }
        fwd.push(ring[idx]);
        stepsFwd += 1;
      }
      const fullRingKept = stepsBack + stepsFwd + 1 >= M;
      const merged = back.reverse().concat([ring[start]], fwd);
      if (merged.length < 2) {
        return null;
      }
      const simplified = simplifyPoints(merged, 0.7);
      if (fullRingKept && simplified.length >= 3) {
        const f = simplified[0];
        const l = simplified[simplified.length - 1];
        if (Math.hypot(f.x - l.x, f.y - l.y) > 0.5) {
          simplified.push({ x: f.x, y: f.y });
        }
        return { referencePoints: simplified, closed: true };
      }
      return simplified.length >= 2 ? { referencePoints: simplified, closed: false } : null;
    }

    let lo = bestIdx;
    while (lo > 0 && isAllowed(dense[lo - 1])) {
      lo -= 1;
    }
    let hi = bestIdx;
    while (hi + 1 < dense.length && isAllowed(dense[hi + 1])) {
      hi += 1;
    }
    const sliced = dense.slice(lo, hi + 1);
    if (sliced.length < 2) {
      return null;
    }
    const simplified = simplifyPoints(sliced, 0.65);
    return simplified.length >= 2 ? { referencePoints: simplified, closed: false } : null;
  }

  function noNearbyEdgeHintText() {
    return cwLang() === "en"
      ? `no edge within ${guideNearRadius}px (move closer or raise threshold)`
      : `${guideNearRadius}px 内无贴近边缘（移近边缘或调大阈值）`;
  }

  let contourSourceRevision = 0;
  let contourLabCache = null; // { rev, data: Float32Array }
  let contourSlicCache = null; // { rev, labels: Int32Array }
  let contourLivewireCache = null; // { rev, ax, ay, parent: Int32Array }
  const contourGrabcutCache = new Map(); // key -> Array<Array<{x,y}>>
  let grabcutDebounceTimer = null;
  let grabcutRequestSeq = 0;

  function invalidateContourAlgoCaches({ clearGrabcut = false } = {}) {
    contourSourceRevision += 1;
    contourLabCache = null;
    contourSlicCache = null;
    contourLivewireCache = null;
    if (clearGrabcut) {
      contourGrabcutCache.clear();
    }
  }

  function contourAlgoLabel(algoId) {
    const entry = CONTOUR_FINDER_ALGOS.find((a) => a.id === algoId) || CONTOUR_FINDER_ALGOS[0];
    return cwLang() === "en" ? entry.en : entry.zh;
  }

  function enabledContourAlgoIds() {
    const ids = contourAlgoOrder.filter((id) => enabledContourAlgos[id]);
    return ids.length > 0 ? ids : ["ridge"];
  }

  function defaultContourAlgoId() {
    return enabledContourAlgoIds()[0];
  }

  function preferredStartContourAlgoId() {
    if (lastUsedContourAlgo && enabledContourAlgos[lastUsedContourAlgo] && contourAlgoOrder.includes(lastUsedContourAlgo)) {
      return lastUsedContourAlgo;
    }
    return defaultContourAlgoId();
  }

  function recordLastUsedContourAlgo(algoId) {
    if (!algoId || !enabledContourAlgos[algoId] || !contourAlgoOrder.includes(algoId)) {
      return;
    }
    const changed = lastUsedContourAlgo !== algoId || activeContourAlgo !== algoId;
    lastUsedContourAlgo = algoId;
    activeContourAlgo = algoId;
    if (changed) {
      syncContourAlgoSettingsUi();
      updateTraceModeHint();
      saveWorkbenchState();
    }
  }

  function resetContourAlgoToDefault() {
    const startId = preferredStartContourAlgoId();
    if (activeContourAlgo !== startId) {
      activeContourAlgo = startId;
      syncContourAlgoSettingsUi();
      updateTraceModeHint();
    }
    return startId;
  }

  function moveContourAlgoOrder(algoId, delta) {
    const idx = contourAlgoOrder.indexOf(algoId);
    if (idx < 0) {
      return;
    }
    const targetIdx = idx + delta;
    if (targetIdx < 0 || targetIdx >= contourAlgoOrder.length) {
      return;
    }
    const prevFirst = defaultContourAlgoId();
    const next = [...contourAlgoOrder];
    const [moved] = next.splice(idx, 1);
    next.splice(targetIdx, 0, moved);
    contourAlgoOrder = next;
    const nextFirst = defaultContourAlgoId();
    if (nextFirst !== prevFirst) {
      lastUsedContourAlgo = "";
    }
    activeContourAlgo = preferredStartContourAlgoId();
    syncContourAlgoSettingsUi();
    updateTraceModeHint();
    saveWorkbenchState();
    refreshActiveContourGuideNow();
  }

  function reorderContourAlgoBefore(draggedId, targetId, insertAfter = false) {
    if (!draggedId || !targetId || draggedId === targetId) {
      return;
    }
    const fromIdx = contourAlgoOrder.indexOf(draggedId);
    const toIdx = contourAlgoOrder.indexOf(targetId);
    if (fromIdx < 0 || toIdx < 0) {
      return;
    }
    const prevFirst = defaultContourAlgoId();
    const next = [...contourAlgoOrder];
    next.splice(fromIdx, 1);
    let insertIdx = next.indexOf(targetId);
    if (insertAfter) {
      insertIdx += 1;
    }
    next.splice(insertIdx, 0, draggedId);
    contourAlgoOrder = next;
    const nextFirst = defaultContourAlgoId();
    if (nextFirst !== prevFirst) {
      lastUsedContourAlgo = "";
    }
    activeContourAlgo = preferredStartContourAlgoId();
    syncContourAlgoSettingsUi();
    updateTraceModeHint();
    saveWorkbenchState();
    refreshActiveContourGuideNow();
  }

  function formatAlgoSwitchBanner(algoId, extra = "") {
    const ids = enabledContourAlgoIds();
    const idx = Math.max(0, ids.indexOf(algoId));
    const label = contourAlgoLabel(algoId);
    const isEn = cwLang() === "en";
    const wheelTip = ids.length > 1
      ? (altWheelSwitchAlgo
        ? (isEn ? "Wheel/Right-click switch · " : "滚轮/右键切换 · ")
        : (isEn ? "Right-click switch · " : "右键切换 · "))
      : "";
    const commitTip = activeTraceStroke
      ? (isEn ? "Enter commit" : "Enter 提交")
      : (isEn ? "Click/Enter commit" : "左键单击/Enter 提交");
    const extraPart = extra ? ` · ${extra}` : "";
    return isEn
      ? `Contour [${idx + 1}/${ids.length}]: ${label} (${wheelTip}${commitTip})${extraPart}`
      : `找轮廓 [${idx + 1}/${ids.length}]：${label}（${wheelTip}${commitTip}）${extraPart}`;
  }

  function activeSourceRgba232x256() {
    if (aiViewActive && aiState === "ready" && aiPreviewImage) {
      const off = document.createElement("canvas");
      off.width = WIDTH;
      off.height = HEIGHT;
      const ctx = off.getContext("2d");
      ctx.drawImage(aiPreviewImage, 0, 0, WIDTH, HEIGHT);
      return ctx.getImageData(0, 0, WIDTH, HEIGHT).data;
    }
    return sourcePixels;
  }

  function getCachedLabBuffer() {
    if (contourLabCache && contourLabCache.rev === contourSourceRevision) {
      return contourLabCache.data;
    }
    const rgba = activeSourceRgba232x256();
    const count = WIDTH * HEIGHT;
    const lab = new Float32Array(count * 3);
    const f = (t) => (t > 0.008856 ? Math.cbrt(t) : 7.787 * t + 16 / 116);
    for (let i = 0; i < count; i += 1) {
      const p = i * 4;
      let r = rgba[p] / 255;
      let g = rgba[p + 1] / 255;
      let b = rgba[p + 2] / 255;
      r = r > 0.04045 ? Math.pow((r + 0.055) / 1.055, 2.4) : r / 12.92;
      g = g > 0.04045 ? Math.pow((g + 0.055) / 1.055, 2.4) : g / 12.92;
      b = b > 0.04045 ? Math.pow((b + 0.055) / 1.055, 2.4) : b / 12.92;
      const x = (r * 0.4124564 + g * 0.3575761 + b * 0.1804375) / 0.95047;
      const y = (r * 0.2126729 + g * 0.7151522 + b * 0.0721750);
      const z = (r * 0.0193339 + g * 0.1191920 + b * 0.9503041) / 1.08883;
      const fx = f(x);
      const fy = f(y);
      const fz = f(z);
      const o = i * 3;
      lab[o] = 116 * fy - 16;
      lab[o + 1] = 500 * (fx - fy);
      lab[o + 2] = 200 * (fy - fz);
    }
    contourLabCache = { rev: contourSourceRevision, data: lab };
    return lab;
  }

  function extractMaskOuterBoundary(maskU8, minArea = 10) {
    let startX = -1;
    let startY = -1;
    let area = 0;
    for (let y = 0; y < HEIGHT; y += 1) {
      const row = y * WIDTH;
      for (let x = 0; x < WIDTH; x += 1) {
        if (maskU8[row + x]) {
          area += 1;
          if (startX < 0) {
            startX = x;
            startY = y;
          }
        }
      }
    }
    if (startX < 0 || area < minArea) {
      return [];
    }
    // Moore-Neighbor boundary tracing (clockwise from West).
    const dx = [-1, -1, 0, 1, 1, 1, 0, -1];
    const dy = [0, -1, -1, -1, 0, 1, 1, 1];
    const inside = (x, y) => x >= 0 && x < WIDTH && y >= 0 && y < HEIGHT && maskU8[y * WIDTH + x] !== 0;

    let cx = startX;
    let cy = startY;
    let backDir = 0; // entered start from west (outside)
    const raw = [{ x: cx, y: cy }];
    const maxSteps = Math.min(WIDTH * HEIGHT * 2, 16000);
    let firstNextX = -1;
    let firstNextY = -1;

    for (let step = 0; step < maxSteps; step += 1) {
      let foundDir = -1;
      for (let k = 1; k <= 8; k += 1) {
        const dir = (backDir + k) & 7;
        const nx = cx + dx[dir];
        const ny = cy + dy[dir];
        if (inside(nx, ny)) {
          foundDir = dir;
          break;
        }
      }
      if (foundDir < 0) {
        break;
      }
      const nx = cx + dx[foundDir];
      const ny = cy + dy[foundDir];
      if (step === 0) {
        firstNextX = nx;
        firstNextY = ny;
      } else if (cx === startX && cy === startY && nx === firstNextX && ny === firstNextY) {
        break;
      }
      // Backtrack neighbor is the empty pixel just before foundDir.
      const prevDir = (foundDir + 7) & 7;
      const bx = cx + dx[prevDir];
      const by = cy + dy[prevDir];
      cx = nx;
      cy = ny;
      // Compute direction from new (cx, cy) back to (bx, by).
      const rdx = bx - cx;
      const rdy = by - cy;
      let newBack = 0;
      for (let d = 0; d < 8; d += 1) {
        if (dx[d] === rdx && dy[d] === rdy) {
          newBack = d;
          break;
        }
      }
      backDir = newBack;
      raw.push({ x: cx, y: cy });
    }
    if (raw.length < 4) {
      return [];
    }
    const simplified = simplifyPoints(raw, 0.85);
    if (simplified.length < 3) {
      return [];
    }
    const first = simplified[0];
    const last = simplified[simplified.length - 1];
    if (Math.hypot(first.x - last.x, first.y - last.y) > 0.5) {
      simplified.push({ x: first.x, y: first.y });
    }
    return simplified;
  }

  function getLiveWireParentMap(ax, ay) {
    const N = WIDTH * HEIGHT;
    if (
      contourLivewireCache
      && contourLivewireCache.rev === contourSourceRevision
      && contourLivewireCache.ax === ax
      && contourLivewireCache.ay === ay
    ) {
      return contourLivewireCache.parent;
    }
    let maxEdge = 1;
    for (let i = 0; i < N; i += 1) {
      if (edgeMap[i] > maxEdge) maxEdge = edgeMap[i];
    }
    const invMax = 1 / maxEdge;
    const pixelCost = new Float32Array(N);
    for (let i = 0; i < N; i += 1) {
      const norm = Math.min(1, edgeMap[i] * invMax);
      const inv = 1 - Math.pow(norm, 0.72);
      pixelCost[i] = 0.04 + 0.96 * inv * inv;
    }

    const dist = new Float32Array(N);
    dist.fill(1e30);
    const parent = new Int32Array(N);
    parent.fill(-1);
    const visited = new Uint8Array(N);

    const heapNodes = new Int32Array(N * 2);
    const heapKeys = new Float32Array(N * 2);
    let heapSize = 0;

    const push = (node, key) => {
      if (heapSize >= heapNodes.length) return;
      let i = heapSize++;
      heapNodes[i] = node;
      heapKeys[i] = key;
      while (i > 0) {
        const p = (i - 1) >> 1;
        if (heapKeys[p] <= heapKeys[i]) break;
        const tn = heapNodes[p]; const tk = heapKeys[p];
        heapNodes[p] = heapNodes[i]; heapKeys[p] = heapKeys[i];
        heapNodes[i] = tn; heapKeys[i] = tk;
        i = p;
      }
    };
    const pop = () => {
      const top = heapNodes[0];
      heapSize -= 1;
      if (heapSize > 0) {
        heapNodes[0] = heapNodes[heapSize];
        heapKeys[0] = heapKeys[heapSize];
        let i = 0;
        while (true) {
          const l = (i << 1) + 1;
          const r = l + 1;
          let smallest = i;
          if (l < heapSize && heapKeys[l] < heapKeys[smallest]) smallest = l;
          if (r < heapSize && heapKeys[r] < heapKeys[smallest]) smallest = r;
          if (smallest === i) break;
          const tn = heapNodes[i]; const tk = heapKeys[i];
          heapNodes[i] = heapNodes[smallest]; heapKeys[i] = heapKeys[smallest];
          heapNodes[smallest] = tn; heapKeys[smallest] = tk;
          i = smallest;
        }
      }
      return top;
    };

    const startIdx = ay * WIDTH + ax;
    dist[startIdx] = 0;
    push(startIdx, 0);

    const ndx = [-1, 0, 1, -1, 1, -1, 0, 1];
    const ndy = [-1, -1, -1, 0, 0, 1, 1, 1];
    const nstep = [1.4142, 1, 1.4142, 1, 1, 1.4142, 1, 1.4142];

    while (heapSize > 0) {
      const u = pop();
      if (visited[u]) continue;
      visited[u] = 1;
      const ux = u % WIDTH;
      const uy = (u - ux) / WIDTH;
      const du = dist[u];
      for (let d = 0; d < 8; d += 1) {
        const nx = ux + ndx[d];
        const ny = uy + ndy[d];
        if (nx < 0 || nx >= WIDTH || ny < 0 || ny >= HEIGHT) continue;
        const v = ny * WIDTH + nx;
        if (visited[v]) continue;
        const nd = du + nstep[d] * pixelCost[v];
        if (nd < dist[v]) {
          dist[v] = nd;
          parent[v] = u;
          push(v, nd);
        }
      }
    }
    contourLivewireCache = { rev: contourSourceRevision, ax, ay, parent };
    return parent;
  }

  function traceLiveWirePath(parent, ax, ay, tx, ty) {
    const startIdx = ay * WIDTH + ax;
    let cur = ty * WIDTH + tx;
    const revPath = [];
    let guard = 0;
    while (cur >= 0 && guard < 2000) {
      const px = cur % WIDTH;
      const py = (cur - px) / WIDTH;
      revPath.push({ x: px, y: py });
      if (cur === startIdx) break;
      cur = parent[cur];
      guard += 1;
    }
    if (revPath.length < 2 || cur !== startIdx) {
      return [];
    }
    revPath.reverse();
    return revPath;
  }

  function probeLiveWireEdgeTarget(origin, dirX, dirY, probeDist) {
    const px = Math.max(1, Math.min(WIDTH - 2, origin.x + dirX * probeDist));
    const py = Math.max(1, Math.min(HEIGHT - 2, origin.y + dirY * probeDist));
    const snapped = nearestBoundedTraceSeed({ x: px, y: py }, 12);
    return snapped || { x: Math.round(px), y: Math.round(py) };
  }

  function computeLiveWireGuide(point, anchorOverride = null, continuationSource = null) {
    let anchor = anchorOverride;
    let contSrc = continuationSource;
    const maxEpDist = isGuideRangeUnlimited() ? 180 : Math.max(traceEndpointSnapRadius(), guideLocalRadius);
    const openEps = traceEndpoints().filter((ep) => !endpointIsConnected(ep));

    if (!anchor && openEps.length > 0) {
      // Pick the closest unconnected endpoint within range; if hovering right on top of one,
      // prefer bridging to a second nearby endpoint if available.
      const sorted = openEps
        .map((ep) => ({ ep, d: Math.hypot(ep.point.x - point.x, ep.point.y - point.y) }))
        .filter((item) => item.d <= maxEpDist)
        .sort((a, b) => a.d - b.d);
      if (sorted.length > 0) {
        const closest = sorted[0];
        if (closest.d < 3 && sorted.length >= 2) {
          // Hovering directly on an endpoint: bridge it to the next open endpoint via LiveWire.
          const a = closest.ep.point;
          const b = sorted[1].ep.point;
          const ax = Math.max(0, Math.min(WIDTH - 1, Math.round(a.x)));
          const ay = Math.max(0, Math.min(HEIGHT - 1, Math.round(a.y)));
          const tx = Math.max(0, Math.min(WIDTH - 1, Math.round(b.x)));
          const ty = Math.max(0, Math.min(HEIGHT - 1, Math.round(b.y)));
          const parent = getLiveWireParentMap(ax, ay);
          const path = traceLiveWirePath(parent, ax, ay, tx, ty);
          const simplified = simplifyPoints(path, 0.55);
          if (simplified.length >= 2) {
            return {
              referencePoints: simplified,
              borderGuide: null,
              continuationSource: {
                segmentIndex: closest.ep.segmentIndex,
                endIndex: closest.ep.endIndex,
                point: { ...a },
              },
              closed: false,
              algo: "livewire",
              fallbackNote: "桥接相邻断点",
            };
          }
        } else if (closest.d >= 3) {
          anchor = closest.ep.point;
          contSrc = {
            segmentIndex: closest.ep.segmentIndex,
            endIndex: closest.ep.endIndex,
            point: { ...closest.ep.point },
          };
        } else {
          // Single open endpoint directly under cursor: extend outward from endpoint using Dijkstra.
          const outDir = traceEndpointOutwardDirection(closest.ep);
          if (outDir) {
            const probeR = Math.min(36, Math.max(14, Math.round(guideLocalRadius * 0.7)));
            const tgt = probeLiveWireEdgeTarget(closest.ep.point, outDir.x, outDir.y, probeR);
            const ax = Math.max(0, Math.min(WIDTH - 1, Math.round(closest.ep.point.x)));
            const ay = Math.max(0, Math.min(HEIGHT - 1, Math.round(closest.ep.point.y)));
            const tx = Math.max(0, Math.min(WIDTH - 1, Math.round(tgt.x)));
            const ty = Math.max(0, Math.min(HEIGHT - 1, Math.round(tgt.y)));
            if (Math.hypot(tx - ax, ty - ay) >= 2) {
              const parent = getLiveWireParentMap(ax, ay);
              const path = traceLiveWirePath(parent, ax, ay, tx, ty);
              const simplified = simplifyPoints(path, 0.55);
              if (simplified.length >= 2) {
                return {
                  referencePoints: simplified,
                  borderGuide: null,
                  continuationSource: {
                    segmentIndex: closest.ep.segmentIndex,
                    endIndex: closest.ep.endIndex,
                    point: { ...closest.ep.point },
                  },
                  closed: false,
                  algo: "livewire",
                  fallbackNote: "从断点向外寻路",
                };
              }
            }
          }
        }
      }
    }

    if (anchor) {
      const targetSeed = nearestBoundedTraceSeed(point, guideNearRadius);
      if (!targetSeed && Math.hypot(anchor.x - point.x, anchor.y - point.y) > guideNearRadius) {
        return null;
      }
      const targetPt = targetSeed || point;
      const ax = Math.max(0, Math.min(WIDTH - 1, Math.round(anchor.x)));
      const ay = Math.max(0, Math.min(HEIGHT - 1, Math.round(anchor.y)));
      const tx = Math.max(0, Math.min(WIDTH - 1, Math.round(targetPt.x)));
      const ty = Math.max(0, Math.min(HEIGHT - 1, Math.round(targetPt.y)));
      if (Math.hypot(tx - ax, ty - ay) >= 2) {
        const parent = getLiveWireParentMap(ax, ay);
        const path = traceLiveWirePath(parent, ax, ay, tx, ty);
        const simplified = simplifyPoints(path, 0.55);
        if (simplified.length >= 2) {
          return {
            referencePoints: simplified,
            borderGuide: null,
            continuationSource: contSrc,
            closed: false,
            algo: "livewire",
            fallbackNote: "从断点最短边寻路",
          };
        }
      }
    }

    // No distant anchor (fresh hover or mid-stroke tip at cursor): run local bidirectional
    // LiveWire Dijkstra centered at the strongest nearby edge pixel so 2/5 always gives a
    // true shortest-edge path passing right through the cursor.
    const seed = nearestBoundedTraceSeed(point, guideNearRadius);
    if (!seed) {
      return null;
    }
    const tangent = sourceEdgeTangent(seed.x, seed.y);
    if (tangent) {
      const probeR = Math.min(34, Math.max(14, Math.round(guideLocalRadius * 0.65)));
      const backTarget = probeLiveWireEdgeTarget(seed, -tangent.x, -tangent.y, probeR);
      const fwdTarget = probeLiveWireEdgeTarget(seed, tangent.x, tangent.y, probeR);
      const sx = Math.max(0, Math.min(WIDTH - 1, Math.round(seed.x)));
      const sy = Math.max(0, Math.min(HEIGHT - 1, Math.round(seed.y)));
      const parent = getLiveWireParentMap(sx, sy);
      const pathBack = traceLiveWirePath(
        parent,
        sx,
        sy,
        Math.max(0, Math.min(WIDTH - 1, Math.round(backTarget.x))),
        Math.max(0, Math.min(HEIGHT - 1, Math.round(backTarget.y)))
      );
      const pathFwd = traceLiveWirePath(
        parent,
        sx,
        sy,
        Math.max(0, Math.min(WIDTH - 1, Math.round(fwdTarget.x))),
        Math.max(0, Math.min(HEIGHT - 1, Math.round(fwdTarget.y)))
      );
      const combined = pathBack.length >= 2
        ? pathBack.slice(1).reverse().concat(pathFwd.length >= 2 ? pathFwd : [{ x: sx, y: sy }])
        : pathFwd;
      const clipped = clipGuideToLocalRange(combined, point, {
        closed: false,
        nearRadius: guideNearRadius,
        localRadius: guideLocalRadius,
      });
      if (clipped) {
        return {
          referencePoints: clipped.referencePoints,
          borderGuide: null,
          continuationSource: contSrc,
          closed: false,
          algo: "livewire",
          fallbackNote: "局部最短边寻路",
        };
      }
    }

    const rawRef = buildTraceReference(seed);
    const clipped = clipGuideToLocalRange(rawRef, point, { closed: false });
    return clipped
      ? { referencePoints: clipped.referencePoints, borderGuide: null, continuationSource: contSrc, closed: false, algo: "livewire", fallbackNote: "局部边缘寻路" }
      : null;
  }

  function computeMagicWandGuide(point) {
    const sx = Math.max(0, Math.min(WIDTH - 1, Math.round(point.x)));
    const sy = Math.max(0, Math.min(HEIGHT - 1, Math.round(point.y)));
    const lab = getCachedLabBuffer();

    // Average 3x3 patch around cursor to avoid single-pixel noise.
    let sL = 0; let sA = 0; let sB = 0; let cnt = 0;
    for (let dy = -1; dy <= 1; dy += 1) {
      for (let dx = -1; dx <= 1; dx += 1) {
        const nx = sx + dx;
        const ny = sy + dy;
        if (nx >= 0 && nx < WIDTH && ny >= 0 && ny < HEIGHT) {
          const o = (ny * WIDTH + nx) * 3;
          sL += lab[o]; sA += lab[o + 1]; sB += lab[o + 2];
          cnt += 1;
        }
      }
    }
    sL /= cnt; sA /= cnt; sB /= cnt;

    const tolSq = magicWandTolerance * magicWandTolerance;
    const N = WIDTH * HEIGHT;
    const visited = new Uint8Array(N);
    const mask = new Uint8Array(N);
    const queue = new Int32Array(N);
    let head = 0;
    let tail = 0;
    const seedIdx = sy * WIDTH + sx;
    visited[seedIdx] = 1;
    mask[seedIdx] = 1;
    queue[tail++] = seedIdx;
    let filled = 1;
    const maxFilled = Math.floor(N * 0.92);
    const useBox = !isGuideRangeUnlimited();
    const boxR = guideLocalRadius + 14;
    const minBX = useBox ? Math.max(0, sx - boxR) : 0;
    const maxBX = useBox ? Math.min(WIDTH - 1, sx + boxR) : WIDTH - 1;
    const minBY = useBox ? Math.max(0, sy - boxR) : 0;
    const maxBY = useBox ? Math.min(HEIGHT - 1, sy + boxR) : HEIGHT - 1;

    while (head < tail && filled < maxFilled) {
      const idx = queue[head++];
      const x = idx % WIDTH;
      const y = (idx - x) / WIDTH;
      if (x > minBX) {
        const n = idx - 1;
        if (!visited[n]) {
          visited[n] = 1;
          const o = n * 3;
          const dL = lab[o] - sL; const da = lab[o + 1] - sA; const db = lab[o + 2] - sB;
          if (dL * dL + da * da + db * db <= tolSq) {
            mask[n] = 1; queue[tail++] = n; filled += 1;
          }
        }
      }
      if (x < maxBX) {
        const n = idx + 1;
        if (!visited[n]) {
          visited[n] = 1;
          const o = n * 3;
          const dL = lab[o] - sL; const da = lab[o + 1] - sA; const db = lab[o + 2] - sB;
          if (dL * dL + da * da + db * db <= tolSq) {
            mask[n] = 1; queue[tail++] = n; filled += 1;
          }
        }
      }
      if (y > minBY) {
        const n = idx - WIDTH;
        if (!visited[n]) {
          visited[n] = 1;
          const o = n * 3;
          const dL = lab[o] - sL; const da = lab[o + 1] - sA; const db = lab[o + 2] - sB;
          if (dL * dL + da * da + db * db <= tolSq) {
            mask[n] = 1; queue[tail++] = n; filled += 1;
          }
        }
      }
      if (y < maxBY) {
        const n = idx + WIDTH;
        if (!visited[n]) {
          visited[n] = 1;
          const o = n * 3;
          const dL = lab[o] - sL; const da = lab[o + 1] - sA; const db = lab[o + 2] - sB;
          if (dL * dL + da * da + db * db <= tolSq) {
            mask[n] = 1; queue[tail++] = n; filled += 1;
          }
        }
      }
    }

    if (filled >= maxFilled || filled < 12) {
      return null;
    }
    const loop = extractMaskOuterBoundary(mask, 12);
    const clipped = clipGuideToLocalRange(loop, point, {
      closed: true,
      nearRadius: guideNearRadius,
      localRadius: guideLocalRadius,
      trimCanvasBorder: true,
    });
    return clipped
      ? { referencePoints: clipped.referencePoints, borderGuide: null, continuationSource: null, closed: clipped.closed, algo: "magicwand" }
      : null;
  }

  function getCachedSlicLabels() {
    if (contourSlicCache && contourSlicCache.rev === contourSourceRevision) {
      return contourSlicCache.labels;
    }
    const lab = getCachedLabBuffer();
    const S = 18;
    const compactness = 18;
    const invS2 = (compactness * compactness) / (S * S);
    const centersL = [];
    const centersA = [];
    const centersB = [];
    const centersX = [];
    const centersY = [];

    for (let cy = Math.floor(S / 2); cy < HEIGHT; cy += S) {
      for (let cx = Math.floor(S / 2); cx < WIDTH; cx += S) {
        // Nudge initial center to lowest gradient in 3x3 neighborhood.
        let bx = cx; let by = cy; let bestE = Infinity;
        for (let dy = -1; dy <= 1; dy += 1) {
          for (let dx = -1; dx <= 1; dx += 1) {
            const nx = Math.max(0, Math.min(WIDTH - 1, cx + dx));
            const ny = Math.max(0, Math.min(HEIGHT - 1, cy + dy));
            const e = edgeMap[ny * WIDTH + nx];
            if (e < bestE) {
              bestE = e; bx = nx; by = ny;
            }
          }
        }
        const o = (by * WIDTH + bx) * 3;
        centersL.push(lab[o]);
        centersA.push(lab[o + 1]);
        centersB.push(lab[o + 2]);
        centersX.push(bx);
        centersY.push(by);
      }
    }

    const K = centersX.length;
    const N = WIDTH * HEIGHT;
    const labels = new Int32Array(N);
    const dist = new Float32Array(N);
    const sumL = new Float64Array(K);
    const sumA = new Float64Array(K);
    const sumB = new Float64Array(K);
    const sumX = new Float64Array(K);
    const sumY = new Float64Array(K);
    const counts = new Int32Array(K);
    const win = S * 2;

    for (let iter = 0; iter < 4; iter += 1) {
      dist.fill(1e30);
      for (let k = 0; k < K; k += 1) {
        const cL = centersL[k]; const cA = centersA[k]; const cB = centersB[k];
        const cx = centersX[k]; const cy = centersY[k];
        const x0 = Math.max(0, Math.floor(cx - win));
        const x1 = Math.min(WIDTH - 1, Math.ceil(cx + win));
        const y0 = Math.max(0, Math.floor(cy - win));
        const y1 = Math.min(HEIGHT - 1, Math.ceil(cy + win));
        for (let y = y0; y <= y1; y += 1) {
          const dy = y - cy;
          const dy2 = dy * dy;
          const row = y * WIDTH;
          for (let x = x0; x <= x1; x += 1) {
            const idx = row + x;
            const o = idx * 3;
            const dL = lab[o] - cL;
            const da = lab[o + 1] - cA;
            const db = lab[o + 2] - cB;
            const dx = x - cx;
            const D = dL * dL + da * da + db * db + (dx * dx + dy2) * invS2;
            if (D < dist[idx]) {
              dist[idx] = D;
              labels[idx] = k;
            }
          }
        }
      }
      sumL.fill(0); sumA.fill(0); sumB.fill(0); sumX.fill(0); sumY.fill(0); counts.fill(0);
      for (let y = 0; y < HEIGHT; y += 1) {
        const row = y * WIDTH;
        for (let x = 0; x < WIDTH; x += 1) {
          const idx = row + x;
          const k = labels[idx];
          const o = idx * 3;
          sumL[k] += lab[o];
          sumA[k] += lab[o + 1];
          sumB[k] += lab[o + 2];
          sumX[k] += x;
          sumY[k] += y;
          counts[k] += 1;
        }
      }
      for (let k = 0; k < K; k += 1) {
        const c = counts[k];
        if (c > 0) {
          centersL[k] = sumL[k] / c;
          centersA[k] = sumA[k] / c;
          centersB[k] = sumB[k] / c;
          centersX[k] = sumX[k] / c;
          centersY[k] = sumY[k] / c;
        }
      }
    }

    contourSlicCache = { rev: contourSourceRevision, labels };
    return labels;
  }

  function computeSuperpixelGuide(point, strokePoints = null) {
    const labels = getCachedSlicLabels();
    const selectedLabels = new Set();
    const addPt = (pt) => {
      const x = Math.max(0, Math.min(WIDTH - 1, Math.round(pt.x)));
      const y = Math.max(0, Math.min(HEIGHT - 1, Math.round(pt.y)));
      selectedLabels.add(labels[y * WIDTH + x]);
    };
    addPt(point);
    if (Array.isArray(strokePoints) && strokePoints.length > 0) {
      const step = Math.max(1, Math.floor(strokePoints.length / 24));
      for (let i = 0; i < strokePoints.length; i += step) {
        addPt(strokePoints[i]);
      }
    }
    const N = WIDTH * HEIGHT;
    const mask = new Uint8Array(N);
    for (let i = 0; i < N; i += 1) {
      if (selectedLabels.has(labels[i])) {
        mask[i] = 1;
      }
    }
    const loop = extractMaskOuterBoundary(mask, 8);
    const clipped = clipGuideToLocalRange(loop, point, {
      closed: true,
      nearRadius: guideNearRadius,
      localRadius: guideLocalRadius,
      trimCanvasBorder: true,
    });
    return clipped
      ? { referencePoints: clipped.referencePoints, borderGuide: null, continuationSource: null, closed: clipped.closed, algo: "superpixel" }
      : null;
  }

  function pickClosestContourLoop(paths, point) {
    if (!Array.isArray(paths) || paths.length === 0) {
      return [];
    }
    let best = null;
    let bestDist = Infinity;
    for (const path of paths) {
      if (!Array.isArray(path) || path.length < 3) continue;
      let minDist = Infinity;
      for (let i = 0; i < path.length; i += 1) {
        const pi = path[i];
        const pj = path[(i + 1) % path.length];
        const d = pointToSegmentDistance(point.x, point.y, pi.x, pi.y, pj.x, pj.y);
        if (d < minDist) minDist = d;
      }
      if (minDist < bestDist) {
        bestDist = minDist;
        best = path;
      }
    }
    if (!best || bestDist > guideNearRadius) {
      return [];
    }
    const loop = best.map((p) => ({ x: p.x, y: p.y }));
    if (loop.length >= 3) {
      const f = loop[0];
      const l = loop[loop.length - 1];
      if (Math.hypot(f.x - l.x, f.y - l.y) > 0.5) {
        loop.push({ x: f.x, y: f.y });
      }
    }
    return loop;
  }

  function scheduleInteractiveGrabCutGuide(point, strokePoints = null) {
    const gx = Math.round(point.x / 6);
    const gy = Math.round(point.y / 6);
    const useHighRes = Boolean(aiViewActive && aiState === "ready");
    const roiExpand = isGuideRangeUnlimited() ? 96 : Math.max(28, Math.min(120, guideLocalRadius + 12));
    const cacheKey = `${activePairKey}:${frame}:${useHighRes}:${roiExpand}:${gx}:${gy}`;
    if (!strokePoints && contourGrabcutCache.has(cacheKey)) {
      const cachedPaths = contourGrabcutCache.get(cacheKey);
      const loop = pickClosestContourLoop(cachedPaths, point);
      const clipped = clipGuideToLocalRange(loop, point, {
        closed: true,
        nearRadius: guideNearRadius,
        localRadius: guideLocalRadius,
        trimCanvasBorder: true,
      });
      if (!clipped) {
        showTraceCanvasHint(formatAlgoSwitchBanner("grabcut", noNearbyEdgeHintText()), "algo");
        return null;
      }
      return { referencePoints: clipped.referencePoints, borderGuide: null, continuationSource: null, closed: clipped.closed, algo: "grabcut" };
    }

    clearTimeout(grabcutDebounceTimer);
    const reqSeq = ++grabcutRequestSeq;
    const targetFrame = frame;
    const targetPoint = { x: point.x, y: point.y };
    const sampledStroke = Array.isArray(strokePoints) && strokePoints.length > 2
      ? strokePoints.filter((_, idx) => idx % Math.max(1, Math.floor(strokePoints.length / 8)) === 0).map((p) => [p.x, p.y])
      : [];

    showTraceCanvasHint(formatAlgoSwitchBanner("grabcut", cwLang() === "en" ? "computing..." : "计算轮廓中..."), "algo");
    grabcutDebounceTimer = setTimeout(async () => {
      try {
        const pairKey = await resolvePairKey();
        if (!pairKey || reqSeq !== grabcutRequestSeq || frame !== targetFrame || mode !== "trace") {
          return;
        }
        const apiFrame = maskFrameFor(targetFrame);
        const resp = await fetch(
          scopedApiUrl(`api/interactive-grabcut/${encodeURIComponent(pairKey)}/${apiFrame}`, pairKey),
          {
            method: "POST",
            headers: { "Content-Type": "application/json" },
            body: JSON.stringify({
              useHighRes,
              point: [targetPoint.x, targetPoint.y],
              strokePoints: sampledStroke,
              radius: Math.max(5, Math.min(14, guideNearRadius)),
              roiExpand,
            }),
          }
        );
        const data = await resp.json().catch(() => ({}));
        if (reqSeq !== grabcutRequestSeq || frame !== targetFrame || mode !== "trace" || !traceGuideModifierHeld) {
          return;
        }
        if (!resp.ok || !data.contourSvg) {
          showTraceCanvasHint(formatAlgoSwitchBanner("grabcut", data.error || "未检测到轮廓"), "algo");
          return;
        }
        const paths = parseSvgContour(data.contourSvg);
        if (!strokePoints) {
          if (contourGrabcutCache.size >= 32) {
            const firstKey = contourGrabcutCache.keys().next().value;
            contourGrabcutCache.delete(firstKey);
          }
          contourGrabcutCache.set(cacheKey, paths);
        }
        const loop = pickClosestContourLoop(paths, targetPoint);
        const clipped = clipGuideToLocalRange(loop, targetPoint, {
          closed: true,
          nearRadius: guideNearRadius,
          localRadius: guideLocalRadius,
          trimCanvasBorder: true,
        });
        if (!clipped) {
          if (activeTraceStroke && !activeTraceStroke.freehand) {
            activeTraceStroke.referencePoints = [];
            activeTraceStroke.closedGuide = false;
    activeTraceStroke.guideAlgo = activeContourAlgo;
          } else if (!activeTraceStroke) {
            traceHoverGuide = null;
          }
          showTraceCanvasHint(formatAlgoSwitchBanner("grabcut", noNearbyEdgeHintText()), "algo");
          renderOverlay();
          return;
        }
        const guideObj = {
          referencePoints: clipped.referencePoints,
          borderGuide: null,
          continuationSource: null,
          closed: clipped.closed,
          algo: "grabcut",
        };
        if (activeTraceStroke && !activeTraceStroke.freehand) {
          activeTraceStroke.referencePoints = clipped.referencePoints;
          activeTraceStroke.closedGuide = clipped.closed;
          activeTraceStroke.borderGuide = null;
        } else if (!activeTraceStroke) {
          traceHoverGuide = guideObj;
          traceHoverGuidePoint = { ...targetPoint };
        }
        const ms = Number(data.elapsedMs || 0);
        showTraceCanvasHint(formatAlgoSwitchBanner("grabcut", `${ms}ms`), "algo");
        renderOverlay();
      } catch {
        // Ignore transient interactive grabcut errors while hovering.
      }
    }, 105);

    return null;
  }

  function buildRidgeHoverGuide(point) {
    const continuationEndpoint = nearestUnconnectedTraceEndpoint(
      point,
      Math.min(traceEndpointSnapRadius(), Math.max(guideNearRadius, 6))
    );
    if (continuationEndpoint) {
      const seed = nearestBoundedTraceSeed(continuationEndpoint.point, Math.min(snapRadius, guideNearRadius))
        || nearestTraceSeed(continuationEndpoint.point);
      const rawRef = seed
        ? buildTraceReference(
          seed,
          continuationEndpoint.segmentIndex,
          traceEndpointOutwardDirection(continuationEndpoint),
          endpointKey(continuationEndpoint)
        )
        : [];
      const clipped = clipGuideToLocalRange(rawRef, continuationEndpoint.point, {
        closed: false,
        nearRadius: Math.max(guideNearRadius, 6),
        localRadius: guideLocalRadius,
      });
      return clipped
        ? {
          referencePoints: clipped.referencePoints,
          borderGuide: null,
          continuationSource: {
            segmentIndex: continuationEndpoint.segmentIndex,
            endIndex: continuationEndpoint.endIndex,
            point: { ...continuationEndpoint.point },
          },
          closed: false,
          algo: "ridge",
        }
        : null;
    }
    const borderGuide = nearestImageBorderGuide(point);
    if (borderGuide && borderGuide.distance <= guideNearRadius) {
      const rawRef = buildBorderGuideReference(borderGuide);
      const clipped = clipGuideToLocalRange(rawRef, point, {
        closed: false,
        nearRadius: guideNearRadius,
        localRadius: guideLocalRadius,
      });
      return clipped
        ? { referencePoints: clipped.referencePoints, borderGuide: borderGuide.side, continuationSource: null, closed: false, algo: "ridge" }
        : null;
    }
    const seed = nearestBoundedTraceSeed(point, Math.min(Math.max(2, snapRadius), guideNearRadius));
    const rawRef = seed ? buildTraceReference(seed) : [];
    const clipped = clipGuideToLocalRange(rawRef, point, {
      closed: false,
      nearRadius: guideNearRadius,
      localRadius: guideLocalRadius,
    });
    return clipped
      ? { referencePoints: clipped.referencePoints, borderGuide: null, continuationSource: null, closed: false, algo: "ridge" }
      : null;
  }

  function syncContourAlgoSettingsUi() {
    const wheelToggle = document.querySelector("#ctrlWheelAlgoToggle");
    if (wheelToggle) {
      wheelToggle.checked = Boolean(altWheelSwitchAlgo);
    }
    const nearInput = document.querySelector("#guideNearRadius");
    const nearVal = document.querySelector("#guideNearRadiusValue");
    if (nearInput && Number(nearInput.value) !== guideNearRadius) {
      nearInput.value = String(guideNearRadius);
    }
    if (nearVal) {
      nearVal.textContent = `${guideNearRadius} px`;
    }
    const localInput = document.querySelector("#guideLocalRadius");
    const localVal = document.querySelector("#guideLocalRadiusValue");
    if (localInput && Number(localInput.value) !== guideLocalRadius) {
      localInput.value = String(guideLocalRadius);
    }
    if (localVal) {
      localVal.textContent = isGuideRangeUnlimited()
        ? (cwLang() === "en" ? "Full" : "全图")
        : `${guideLocalRadius} px`;
    }
    const tolInput = document.querySelector("#magicWandTolerance");
    const tolVal = document.querySelector("#magicWandToleranceValue");
    if (tolInput && Number(tolInput.value) !== magicWandTolerance) {
      tolInput.value = String(magicWandTolerance);
    }
    if (tolVal) {
      tolVal.textContent = `ΔE ${magicWandTolerance}`;
    }
    const listEl = document.querySelector("#contourAlgoList");
    const defaultId = defaultContourAlgoId();
    const defaultLabel = cwLang() === "en" ? "Default" : "默认";
    contourAlgoOrder.forEach((algoId, orderIdx) => {
      const row = document.querySelector(`[data-algo-row="${algoId}"]`);
      const cb = document.querySelector(`input[data-algo-enable="${algoId}"]`);
      const btn = document.querySelector(`button[data-algo-select="${algoId}"]`);
      const upBtn = document.querySelector(`button[data-algo-move="${algoId}:-1"]`);
      const downBtn = document.querySelector(`button[data-algo-move="${algoId}:1"]`);
      const enabled = Boolean(enabledContourAlgos[algoId]);
      const active = activeContourAlgo === algoId;
      const isDefault = enabled && algoId === defaultId;
      if (listEl && row) {
        listEl.append(row);
      }
      if (cb) cb.checked = enabled;
      if (row) {
        row.classList.toggle("is-active", active);
        row.classList.toggle("is-disabled", !enabled);
        row.classList.toggle("is-default", isDefault);
        let badge = row.querySelector(".contour-algo-default-badge");
        if (isDefault) {
          if (!badge) {
            badge = document.createElement("span");
            badge.className = "contour-algo-default-badge";
            const actions = row.querySelector(".contour-algo-order-actions");
            if (actions) {
              actions.insertAdjacentElement("beforebegin", badge);
            } else {
              row.append(badge);
            }
          }
          badge.textContent = defaultLabel;
          badge.hidden = false;
        } else if (badge) {
          badge.hidden = true;
        }
      }
      if (btn) {
        btn.disabled = !enabled;
        btn.classList.toggle("is-active", active);
      }
      if (upBtn) upBtn.disabled = orderIdx === 0;
      if (downBtn) downBtn.disabled = orderIdx === contourAlgoOrder.length - 1;
    });
  }

  function refreshActiveContourGuideNow() {
    if (mode !== "trace") {
      return;
    }
    clearTimeout(grabcutDebounceTimer);
    grabcutRequestSeq += 1;
    if (activeTraceStroke && !activeTraceStroke.freehand) {
      regenerateTraceGuide(activeTraceStroke.lastCursor);
      return;
    }
    if (traceGuideModifierHeld && (traceHoverGuidePoint || traceHoverCursor)) {
      const anchorPt = traceHoverGuidePoint || traceHoverCursor;
      traceHoverGuidePoint = { ...anchorPt };
      traceHoverGuide = buildHoverTraceGuide(anchorPt);
      if (activeContourAlgo !== "grabcut") {
        const extra = !traceHoverGuide
          ? noNearbyEdgeHintText()
          : activeContourAlgo === "magicwand"
            ? `ΔE ${magicWandTolerance}`
            : (traceHoverGuide?.fallbackNote || "");
        const msg = formatAlgoSwitchBanner(activeContourAlgo, extra);
        showTraceCanvasHint(msg, "algo");
        setStatus(msg);
      }
      renderOverlay();
    }
  }

  function selectContourAlgo(nextAlgoId, { announce = true, remember = false } = {}) {
    if (!CONTOUR_FINDER_ALGOS.some((a) => a.id === nextAlgoId) || !enabledContourAlgos[nextAlgoId]) {
      return;
    }
    activeContourAlgo = nextAlgoId;
    if (remember) {
      lastUsedContourAlgo = nextAlgoId;
    }
    syncContourAlgoSettingsUi();
    updateTraceModeHint();
    saveWorkbenchState();
    if (announce && mode === "trace") {
      const msg = formatAlgoSwitchBanner(activeContourAlgo);
      showTraceCanvasHint(msg, "algo", traceGuideModifierHeld ? 0 : 2200);
      setStatus(msg);
    }
    refreshActiveContourGuideNow();
  }

  function cycleContourAlgo(delta) {
    const ids = enabledContourAlgoIds();
    if (ids.length <= 1) {
      if (mode === "trace") {
        showTraceCanvasHint(formatAlgoSwitchBanner(ids[0]), "algo", 1800);
      }
      return;
    }
    const curIdx = Math.max(0, ids.indexOf(activeContourAlgo));
    const nextIdx = (curIdx + (delta >= 0 ? 1 : -1) + ids.length) % ids.length;
    selectContourAlgo(ids[nextIdx], { announce: true, remember: false });
  }

  function bindContourAlgoSettingsControls() {
    const wheelToggle = document.querySelector("#ctrlWheelAlgoToggle");
    wheelToggle?.addEventListener("change", () => {
      altWheelSwitchAlgo = Boolean(wheelToggle.checked);
      syncContourAlgoSettingsUi();
      saveWorkbenchState();
      updateTraceModeHint();
    });

    const nearInput = document.querySelector("#guideNearRadius");
    nearInput?.addEventListener("input", () => {
      guideNearRadius = Math.max(2, Math.min(36, Math.round(Number(nearInput.value) || 8)));
      syncContourAlgoSettingsUi();
      saveWorkbenchState();
      refreshActiveContourGuideNow();
    });

    const localInput = document.querySelector("#guideLocalRadius");
    localInput?.addEventListener("input", () => {
      guideLocalRadius = Math.max(16, Math.min(260, Math.round(Number(localInput.value) || 48)));
      syncContourAlgoSettingsUi();
      saveWorkbenchState();
      refreshActiveContourGuideNow();
    });

    const tolInput = document.querySelector("#magicWandTolerance");
    tolInput?.addEventListener("input", () => {
      magicWandTolerance = Math.max(6, Math.min(60, Math.round(Number(tolInput.value) || 22)));
      syncContourAlgoSettingsUi();
      saveWorkbenchState();
      if (activeContourAlgo === "magicwand") {
        refreshActiveContourGuideNow();
      }
    });

    let draggedAlgoId = "";
    const clearDragClasses = () => {
      for (const el of document.querySelectorAll("#contourAlgoList .contour-algo-item")) {
        el.classList.remove("is-dragging", "is-drag-over-before", "is-drag-over-after");
      }
    };

    for (const algo of CONTOUR_FINDER_ALGOS) {
      const row = document.querySelector(`[data-algo-row="${algo.id}"]`);
      const cb = document.querySelector(`input[data-algo-enable="${algo.id}"]`);
      cb?.addEventListener("change", () => {
        const nextChecked = Boolean(cb.checked);
        const remaining = contourAlgoOrder.filter((id) =>
          id === algo.id ? nextChecked : Boolean(enabledContourAlgos[id])
        );
        if (remaining.length === 0) {
          cb.checked = true;
          return;
        }
        enabledContourAlgos[algo.id] = nextChecked;
        if (!nextChecked && lastUsedContourAlgo === algo.id) {
          lastUsedContourAlgo = "";
        }
        activeContourAlgo = preferredStartContourAlgoId();
        syncContourAlgoSettingsUi();
        updateTraceModeHint();
        saveWorkbenchState();
        refreshActiveContourGuideNow();
      });

      const btn = document.querySelector(`button[data-algo-select="${algo.id}"]`);
      btn?.addEventListener("click", () => {
        selectContourAlgo(algo.id, { announce: true, remember: true });
      });

      const upBtn = document.querySelector(`button[data-algo-move="${algo.id}:-1"]`);
      upBtn?.addEventListener("click", (event) => {
        event.stopPropagation();
        moveContourAlgoOrder(algo.id, -1);
      });

      const downBtn = document.querySelector(`button[data-algo-move="${algo.id}:1"]`);
      downBtn?.addEventListener("click", (event) => {
        event.stopPropagation();
        moveContourAlgoOrder(algo.id, 1);
      });

      if (row) {
        row.addEventListener("dragstart", (event) => {
          draggedAlgoId = algo.id;
          row.classList.add("is-dragging");
          if (event.dataTransfer) {
            event.dataTransfer.effectAllowed = "move";
            event.dataTransfer.setData("text/plain", algo.id);
          }
        });
        row.addEventListener("dragover", (event) => {
          if (!draggedAlgoId || draggedAlgoId === algo.id) {
            return;
          }
          event.preventDefault();
          if (event.dataTransfer) {
            event.dataTransfer.dropEffect = "move";
          }
          const rect = row.getBoundingClientRect();
          const after = event.clientY > rect.top + rect.height / 2;
          clearDragClasses();
          document.querySelector(`[data-algo-row="${draggedAlgoId}"]`)?.classList.add("is-dragging");
          row.classList.add(after ? "is-drag-over-after" : "is-drag-over-before");
        });
        row.addEventListener("drop", (event) => {
          if (!draggedAlgoId || draggedAlgoId === algo.id) {
            return;
          }
          event.preventDefault();
          event.stopPropagation();
          const rect = row.getBoundingClientRect();
          const after = event.clientY > rect.top + rect.height / 2;
          const movingId = draggedAlgoId;
          draggedAlgoId = "";
          clearDragClasses();
          reorderContourAlgoBefore(movingId, algo.id, after);
        });
        row.addEventListener("dragend", () => {
          draggedAlgoId = "";
          clearDragClasses();
        });
      }
    }
    syncContourAlgoSettingsUi();
  }

  // Disable legacy 0.5s hold-to-commit guide behavior; users commit explicitly via
  // Alt+Left-Click (hover), Alt+Enter, or dragging along the guide, and switch algorithms via Alt+Wheel / Alt+Right-Click.
  scheduleTraceLongPress = function disabledTraceLongPress() {
    cancelTraceLongPress();
  };
  updateTraceLongPress = function disabledUpdateTraceLongPress() {
    cancelTraceLongPress();
  };

  function traceEndpointSnapRadius() {
    const scale = currentCanvasDisplayScale();
    const base = Math.max(11, Math.round(snapRadius * 1.4));
    return Math.max(2.5, Math.min(base, 20 / Math.max(1, scale)));
  }

  function tracePassEndpointSnapRadius() {
    const scale = currentCanvasDisplayScale();
    const base = Math.max(6, Math.round(snapRadius * 0.95));
    return Math.max(2.0, Math.min(base, 14 / Math.max(1, scale)));
  }

  function segmentPointProjection(segStart, segEnd, target) {
    const dx = segEnd.x - segStart.x;
    const dy = segEnd.y - segStart.y;
    const lenSq = dx * dx + dy * dy;
    const t = lenSq > 1e-6
      ? Math.max(0, Math.min(1, ((target.x - segStart.x) * dx + (target.y - segStart.y) * dy) / lenSq))
      : 0;
    const x = segStart.x + dx * t;
    const y = segStart.y + dy * t;
    return {
      t,
      x,
      y,
      distance: Math.hypot(target.x - x, target.y - y),
    };
  }

  function recomputeStrokeMetrics(stroke) {
    if (!stroke || !Array.isArray(stroke.points) || stroke.points.length === 0) {
      return;
    }
    const pts = stroke.points;
    const startPt = pts[0];
    let arcLength = 0;
    let maxDistFromStart = 0;
    for (let i = 1; i < pts.length; i += 1) {
      arcLength += Math.hypot(pts[i].x - pts[i - 1].x, pts[i].y - pts[i - 1].y);
      const fromStart = Math.hypot(pts[i].x - startPt.x, pts[i].y - startPt.y);
      if (fromStart > maxDistFromStart) {
        maxDistFromStart = fromStart;
      }
    }
    stroke.arcLength = arcLength;
    stroke.maxDistFromStart = maxDistFromStart;
  }

  function captureInitialNearbyEndpoints(startPoint, excludedKey = "") {
    const nearby = new Map();
    const guardRadius = tracePassEndpointSnapRadius() * 1.35;
    for (const ep of traceEndpoints()) {
      if (endpointIsConnected(ep)) {
        continue;
      }
      const key = endpointKey(ep);
      if (key === excludedKey) {
        continue;
      }
      const dist = Math.hypot(ep.point.x - startPoint.x, ep.point.y - startPoint.y);
      if (dist <= guardRadius) {
        nearby.set(key, dist);
      }
    }
    return nearby;
  }

  function findPassThroughEndpointHit(segStart, segEnd, stroke, radius = tracePassEndpointSnapRadius()) {
    if (!stroke) {
      return null;
    }
    const excludedKey = stroke.continuationSource
      ? endpointKey(stroke.continuationSource)
      : "";
    const stepLen = Math.hypot(segEnd.x - segStart.x, segEnd.y - segStart.y);
    const totalArc = (stroke.arcLength || 0) + stepLen;
    let best = null;

    for (const ep of traceEndpoints()) {
      if (endpointIsConnected(ep)) {
        continue;
      }
      const key = endpointKey(ep);
      if (key === excludedKey) {
        continue;
      }
      const proj = segmentPointProjection(segStart, segEnd, ep.point);
      if (proj.distance > radius) {
        continue;
      }
      const initialDist = stroke.initialNearbyEndpoints?.get(key);
      if (initialDist !== undefined) {
        const startDist = Math.hypot(segStart.x - ep.point.x, segStart.y - ep.point.y);
        const endDist = Math.hypot(segEnd.x - ep.point.x, segEnd.y - ep.point.y);
        const movedCloser = endDist < startDist - 0.1 || proj.distance <= Math.max(1.6, initialDist * 0.45);
        const closeEnough = Math.min(endDist, proj.distance) <= Math.min(radius, Math.max(1.8, initialDist * 0.65));
        if (!movedCloser || !closeEnough) {
          continue;
        }
      } else if (totalArc < 1.5) {
        continue;
      }
      if (
        !best
        || proj.t < best.proj.t - 0.05
        || (Math.abs(proj.t - best.proj.t) <= 0.05 && proj.distance < best.proj.distance)
      ) {
        best = { kind: "endpoint", endpoint: ep, proj };
      }
    }

    if (best) {
      return best;
    }

    if (
      !stroke.continuationSource
      && stroke.points.length >= 6
      && totalArc >= Math.max(18, radius * 3)
      && (stroke.maxDistFromStart || 0) >= Math.max(8, radius * 1.8)
    ) {
      const startPt = stroke.points[0];
      const proj = segmentPointProjection(segStart, segEnd, startPt);
      if (proj.distance <= radius) {
        return {
          kind: "self",
          point: { x: startPt.x, y: startPt.y },
          proj,
        };
      }
    }
    return null;
  }

  function findStraightTargetEndpointHit(point, stroke, radius = tracePassEndpointSnapRadius()) {
    if (!stroke) {
      return null;
    }
    const excludedKey = stroke.continuationSource
      ? endpointKey(stroke.continuationSource)
      : "";
    let best = null;
    let bestDist = radius;
    for (const ep of traceEndpoints()) {
      if (endpointIsConnected(ep)) {
        continue;
      }
      const key = endpointKey(ep);
      if (key === excludedKey) {
        continue;
      }
      const dist = Math.hypot(ep.point.x - point.x, ep.point.y - point.y);
      if (dist <= bestDist) {
        bestDist = dist;
        best = { kind: "endpoint", endpoint: ep };
      }
    }
    if (best) {
      return best;
    }
    if (!stroke.continuationSource && stroke.points.length >= 3) {
      const startPt = stroke.points[0];
      const dist = Math.hypot(startPt.x - point.x, startPt.y - point.y);
      const anchor = stroke.straightAnchor;
      const anchorDist = anchor
        ? Math.hypot(anchor.x - startPt.x, anchor.y - startPt.y)
        : 0;
      if (dist <= radius && anchorDist >= Math.max(6, radius * 1.2)) {
        return { kind: "self", point: { x: startPt.x, y: startPt.y } };
      }
    }
    return null;
  }

  function ensureTraceCanvasHint() {
    let el = document.querySelector("#traceCanvasHint");
    if (!el) {
      const host = document.querySelector("#viewport") || document.querySelector("#workspace");
      if (host) {
        if (getComputedStyle(host).position === "static") {
          host.style.position = "relative";
        }
        el = document.createElement("div");
        el.id = "traceCanvasHint";
        el.className = "trace-canvas-hint";
        el.setAttribute("role", "status");
        el.setAttribute("aria-live", "polite");
        host.append(el);
      }
    }
    return el;
  }

  function showTraceCanvasHint(message, kind = "endpoint", autoHideMs = 0) {
    clearTimeout(traceCanvasHintTimer);
    traceCanvasHintTimer = null;
    if (mode !== "trace" || !message) {
      hideTraceCanvasHint();
      return;
    }
    const el = ensureTraceCanvasHint();
    if (!el) {
      return;
    }
    el.textContent = message;
    el.dataset.kind = kind;
    el.classList.add("is-visible");
    if (autoHideMs > 0) {
      traceCanvasHintTimer = setTimeout(() => {
        el.classList.remove("is-visible");
      }, autoHideMs);
    }
  }

  function hideTraceCanvasHint() {
    clearTimeout(traceCanvasHintTimer);
    traceCanvasHintTimer = null;
    const el = document.querySelector("#traceCanvasHint");
    if (el) {
      el.classList.remove("is-visible");
    }
  }

  function buildHoverTraceGuide(point) {
    if (mode !== "trace" || activeTraceStroke || !point) {
      return null;
    }
    if (activeContourAlgo === "livewire") {
      return computeLiveWireGuide(point);
    }
    if (activeContourAlgo === "magicwand") {
      return computeMagicWandGuide(point);
    }
    if (activeContourAlgo === "superpixel") {
      return computeSuperpixelGuide(point);
    }
    if (activeContourAlgo === "grabcut") {
      return scheduleInteractiveGrabCutGuide(point);
    }
    return buildRidgeHoverGuide(point);
  }

  function clearTraceHoverGuide({ renderNow = true } = {}) {
    const hadGuide = Boolean(traceHoverGuide) || Boolean(traceHoverEndpoint);
    traceHoverGuide = null;
    traceHoverGuidePoint = null;
    traceHoverEndpoint = null;
    hideTraceCanvasHint();
    if (hadGuide && renderNow) {
      renderOverlay();
    }
    return hadGuide;
  }

  function findOpenTraceEndpointPair(preferredSegmentIndex = -1) {
    const openEndpoints = traceEndpoints().filter((ep) => !endpointIsConnected(ep));
    if (openEndpoints.length < 2) {
      return null;
    }
    const openByKey = new Map(openEndpoints.map((ep) => [endpointKey(ep), ep]));
    const adj = new Map();
    const linkKeys = (a, b) => {
      if (!adj.has(a)) adj.set(a, new Set());
      if (!adj.has(b)) adj.set(b, new Set());
      adj.get(a).add(b);
      adj.get(b).add(a);
    };
    traceSegments.forEach((seg, segIdx) => {
      if (seg.length >= 2) {
        linkKeys(`${segIdx}:0`, `${segIdx}:${seg.length - 1}`);
      }
    });
    for (const link of traceLinks) {
      if (link?.source && link?.target) {
        linkKeys(endpointKey(link.source), endpointKey(link.target));
      }
    }

    const visited = new Set();
    const candidates = [];
    for (const [startKey] of openByKey) {
      if (visited.has(startKey)) {
        continue;
      }
      const queue = [startKey];
      visited.add(startKey);
      const compOpen = [];
      let maxSegIdx = -1;
      let hasPreferred = false;
      while (queue.length > 0) {
        const key = queue.shift();
        const segIdx = Number(key.split(":")[0]);
        if (Number.isFinite(segIdx)) {
          if (segIdx > maxSegIdx) maxSegIdx = segIdx;
          if (segIdx === preferredSegmentIndex) hasPreferred = true;
        }
        if (openByKey.has(key)) {
          compOpen.push(openByKey.get(key));
        }
        for (const next of adj.get(key) ?? []) {
          if (!visited.has(next)) {
            visited.add(next);
            queue.push(next);
          }
        }
      }
      if (compOpen.length === 2) {
        candidates.push({
          pair: compOpen,
          hasPreferred,
          maxSegIdx,
        });
      }
    }
    if (candidates.length === 0) {
      return null;
    }
    candidates.sort((a, b) => {
      if (a.hasPreferred !== b.hasPreferred) {
        return a.hasPreferred ? -1 : 1;
      }
      return b.maxSegIdx - a.maxSegIdx;
    });
    return candidates[0].pair;
  }

  function appendStraightClosingSegment(endpointA, endpointB) {
    const startPt = endpointA.point;
    const endPt = endpointB.point;
    const dx = endPt.x - startPt.x;
    const dy = endPt.y - startPt.y;
    const dist = Math.hypot(dx, dy);
    if (dist < 1.5) {
      traceLinks.push({
        kind: "direct",
        source: { segmentIndex: endpointA.segmentIndex, endIndex: endpointA.endIndex },
        target: { segmentIndex: endpointB.segmentIndex, endIndex: endpointB.endIndex },
        points: [{ x: startPt.x, y: startPt.y }, { x: endPt.x, y: endPt.y }],
      });
      return;
    }
    const steps = Math.max(2, Math.ceil(dist / 1.5));
    const straightPoints = [];
    for (let i = 0; i <= steps; i += 1) {
      const ratio = i / steps;
      straightPoints.push({
        x: startPt.x + dx * ratio,
        y: startPt.y + dy * ratio,
      });
    }
    const closingSegIdx = traceSegments.length;
    traceSegments.push(straightPoints);
    traceLinks.push({
      kind: "direct",
      source: { segmentIndex: endpointA.segmentIndex, endIndex: endpointA.endIndex },
      target: { segmentIndex: closingSegIdx, endIndex: 0 },
      points: [{ x: startPt.x, y: startPt.y }, { ...straightPoints[0] }],
    });
    traceLinks.push({
      kind: "direct",
      source: { segmentIndex: closingSegIdx, endIndex: straightPoints.length - 1 },
      target: { segmentIndex: endpointB.segmentIndex, endIndex: endpointB.endIndex },
      points: [{ ...straightPoints[straightPoints.length - 1] }, { x: endPt.x, y: endPt.y }],
    });
  }

  function closeFreehandContourWithStraightLine() {
    if (mode !== "trace" || traceGuideModifierHeld) {
      return false;
    }
    if (activeTraceStroke && !activeTraceStroke.freehand) {
      return false;
    }

    let preferredSegIdx = -1;
    let committedActive = false;

    if (activeTraceStroke) {
      const stroke = activeTraceStroke;
      cancelTraceLongPress();
      activeTraceStroke = null;
      if (stroke.points.length >= 2) {
        pushTraceUndo();
        committedActive = true;
        if (traceSegments.length === 0) {
          traceSegments = [];
          traceLinks = [];
          traceSegmentCount = 0;
        }
        const newSegIdx = traceSegments.length;
        preferredSegIdx = newSegIdx;
        appendTraceStroke(smoothTraceStroke(stroke.points));
        connectContinuedTraceStroke(stroke, newSegIdx);
        autoConnectNearbyTraceEndpoints(newSegIdx);
      } else if (stroke.continuationSource) {
        preferredSegIdx = stroke.continuationSource.segmentIndex;
      } else {
        renderOverlay();
        return false;
      }
    }

    const openPair = findOpenTraceEndpointPair(preferredSegIdx);
    if (!openPair) {
      if (committedActive) {
        tracePath = buildTraceDrawingPoints();
        traceSegmentCount = traceSegments.length;
        linkCycle = null;
        points = simplifyPoints(tracePath, 0.9);
        sourcePoints = [];
        snappedPoints = [];
        selectedIndex = -1;
        updateMaskFromContour();
        render();
        scheduleSave();
        elements.overlayCanvas.style.cursor = "crosshair";
        showTraceCanvasHint("轮廓已自动闭合", "connected", 2000);
        setStatus("轮廓已闭合。", "saved");
        return true;
      }
      return false;
    }

    if (!committedActive) {
      pushTraceUndo();
    }
    appendStraightClosingSegment(openPair[0], openPair[1]);
    traceHoverEndpoint = null;
    tracePath = buildTraceDrawingPoints();
    traceSegmentCount = traceSegments.length;
    linkCycle = null;
    points = simplifyPoints(tracePath, 0.9);
    sourcePoints = [];
    snappedPoints = [];
    selectedIndex = -1;
    updateMaskFromContour();
    render();
    scheduleSave();
    elements.overlayCanvas.style.cursor = "crosshair";
    showTraceCanvasHint("已用直线闭合轮廓（可按 Ctrl+Z 撤销）", "connected", 2200);
    setStatus("已用直线连接最后一段并闭合轮廓。", "saved");
    return true;
  }

  function exitActiveTraceGuideMode({ silent = false } = {}) {
    if (!activeTraceStroke) {
      return false;
    }
    const wasGuide = !activeTraceStroke.freehand
      || activeTraceStroke.referencePoints.length > 0
      || activeTraceStroke.autoPreview
      || Boolean(activeTraceStroke.borderGuide);
    cancelTraceLongPress();
    activeTraceStroke.freehand = true;
    activeTraceStroke.referencePoints = [];
    activeTraceStroke.borderGuide = null;
    activeTraceStroke.autoPreview = false;
    if (wasGuide) {
      renderOverlay();
      if (!silent) {
        setStatus("已退出引导线模式，切回自由画线（再按 Alt 可重新进入引导线模式）。");
      }
    }
    return wasGuide;
  }

  function updateStraightSegmentToPoint(point) {
    if (!activeTraceStroke?.straightAnchor) {
      return;
    }
    const anchor = activeTraceStroke.straightAnchor;
    const baseLen = Math.max(1, Number(activeTraceStroke.straightBaseLength || 1));
    activeTraceStroke.points.length = Math.min(activeTraceStroke.points.length, baseLen);
    const snapHit = findStraightTargetEndpointHit(point, activeTraceStroke);
    const targetPoint = snapHit
      ? (snapHit.kind === "endpoint" ? snapHit.endpoint.point : snapHit.point)
      : point;
    activeTraceStroke.snappedTargetEndpoint = snapHit?.kind === "endpoint" ? snapHit.endpoint : null;
    activeTraceStroke.selfCloseLoop = snapHit?.kind === "self";
    if (snapHit) {
      const isEn = cwLang() === "en";
      showTraceCanvasHint(
        isEn ? "Snapped to endpoint: release to connect" : "已吸附端点：松开即自动连通",
        "connected"
      );
    } else if (!traceGuideModifierHeld) {
      hideTraceCanvasHint();
    }
    const dx = targetPoint.x - anchor.x;
    const dy = targetPoint.y - anchor.y;
    const dist = Math.hypot(dx, dy);
    if (dist >= 0.6) {
      const steps = Math.max(1, Math.ceil(dist / 1.5));
      for (let step = 1; step <= steps; step += 1) {
        const ratio = step / steps;
        activeTraceStroke.points.push({
          x: anchor.x + dx * ratio,
          y: anchor.y + dy * ratio,
          snapped: Boolean(snapHit && step === steps),
        });
      }
    } else if (snapHit) {
      activeTraceStroke.points.push({
        x: targetPoint.x,
        y: targetPoint.y,
        snapped: true,
      });
    }
    recomputeStrokeMetrics(activeTraceStroke);
    activeTraceStroke.lastCursor = { ...point };
    renderOverlay();
  }

  function tryBacktrackActiveStroke(point) {
    if (!activeTraceStroke || activeTraceStroke.straightAnchor) {
      return false;
    }
    const pts = activeTraceStroke.points;
    if (pts.length < 3) {
      return false;
    }
    const tip = pts[pts.length - 1];
    const distToTip = Math.hypot(point.x - tip.x, point.y - tip.y);
    if (distToTip < 0.8) {
      return false;
    }
    // Walk backward from the current tip along at most 32 px of arc length so
    // retracing backward rewinds smoothly without ever jumping across a closing loop.
    let arcLen = 0;
    let bestIdx = -1;
    let bestDist = Infinity;
    for (let i = pts.length - 2; i >= 0; i -= 1) {
      const next = pts[i + 1];
      const cur = pts[i];
      arcLen += Math.hypot(next.x - cur.x, next.y - cur.y);
      if (arcLen > 32) {
        break;
      }
      const d = Math.hypot(point.x - cur.x, point.y - cur.y);
      if (d < bestDist) {
        bestDist = d;
        bestIdx = i;
      }
    }
    const retractRadius = activeTraceStroke.freehand
      ? 4.5
      : Math.max(5.5, snapRadius * 0.9);
    if (bestIdx >= 0 && bestDist <= retractRadius && bestDist + 0.45 < distToTip) {
      cancelTraceLongPress();
      pts.length = bestIdx + 1;
      activeTraceStroke.snappedTargetEndpoint = null;
      activeTraceStroke.selfCloseLoop = false;
      recomputeStrokeMetrics(activeTraceStroke);
      activeTraceStroke.lastCursor = { ...point };
      if (!activeTraceStroke.backtrackNotified) {
        activeTraceStroke.backtrackNotified = true;
        setStatus("已沿原线往回撤销，继续拖动即可重画。");
      }
      renderOverlay();
      return true;
    }
    activeTraceStroke.backtrackNotified = false;
    return false;
  }

  function commitClosedGuideLoop(loopPoints, algoLabel) {
    if (!Array.isArray(loopPoints) || loopPoints.length < 4) {
      return false;
    }
    pushTraceUndo();
    const cleaned = loopPoints.map((pt) => ({ x: pt.x, y: pt.y }));
    const first = cleaned[0];
    const last = cleaned[cleaned.length - 1];
    if (Math.hypot(first.x - last.x, first.y - last.y) <= 1.2) {
      cleaned.pop();
    }
    if (cleaned.length < 3) {
      return false;
    }
    const segIdx = traceSegments.length;
    traceSegments.push(cleaned);
    traceLinks.push({
      kind: "direct",
      source: { segmentIndex: segIdx, endIndex: cleaned.length - 1 },
      target: { segmentIndex: segIdx, endIndex: 0 },
      points: [{ ...cleaned[cleaned.length - 1] }, { ...cleaned[0] }],
    });
    tracePath = buildTraceDrawingPoints();
    traceSegmentCount = traceSegments.length;
    linkCycle = null;
    points = simplifyPoints(tracePath, 0.9);
    sourcePoints = [];
    snappedPoints = [];
    selectedIndex = -1;
    updateMaskFromContour();
    render();
    scheduleSave();
    elements.overlayCanvas.style.cursor = "crosshair";
    showTraceCanvasHint(`已瞬时提交 ${algoLabel} 闭合轮廓`, "connected", 1800);
    setStatus(`已瞬时提交 ${algoLabel} 闭合轮廓。`, "saved");
    return true;
  }

  function commitActiveGuideInstantly() {
    if (mode !== "trace") {
      return false;
    }
    if (
      activeTraceStroke
      && !activeTraceStroke.freehand
      && activeTraceStroke.referencePoints.length >= 2
    ) {
      cancelTraceLongPress();
      const refPts = activeTraceStroke.referencePoints;
      const commitAlgo = activeTraceStroke.guideAlgo || activeContourAlgo;
      activeTraceStroke.startedFromGuideClickCandidate = false;
      recordLastUsedContourAlgo(commitAlgo);
      if (activeTraceStroke.closedGuide && refPts.length >= 4) {
        activeTraceStroke = null;
        return commitClosedGuideLoop(refPts, contourAlgoLabel(commitAlgo));
      }
      activeTraceStroke.autoPreview = false;
      activeTraceStroke.straightAnchor = null;
      activeTraceStroke.straightBaseLength = 0;
      if (activeTraceStroke.points.length > 2) {
        // Keep the prefix already drawn before Alt was pressed, then append the
        // remaining portion of the guide line starting from the current stroke tip.
        const tip = activeTraceStroke.points[activeTraceStroke.points.length - 1];
        let nearestIdx = 0;
        let nearestDist = Infinity;
        for (let i = 0; i < refPts.length; i += 1) {
          const d = Math.hypot(refPts[i].x - tip.x, refPts[i].y - tip.y);
          if (d < nearestDist) {
            nearestDist = d;
            nearestIdx = i;
          }
        }
        const tail = refPts.slice(nearestIdx + 1);
        for (const refPt of tail) {
          activeTraceStroke.points.push({ x: refPt.x, y: refPt.y, snapped: true });
        }
      } else {
        activeTraceStroke.points = refPts.map((refPt) => ({
          x: refPt.x,
          y: refPt.y,
          snapped: true,
        }));
      }
      const lastPt = activeTraceStroke.points[activeTraceStroke.points.length - 1];
      activeTraceStroke.lastCursor = { x: lastPt.x, y: lastPt.y };
      finishTraceStroke();
      elements.overlayCanvas.style.cursor = "crosshair";
      showTraceCanvasHint("已瞬时提交引导线轮廓", "connected", 1800);
      setStatus("已瞬时提交引导线轮廓。", "saved");
      return true;
    }
    if (
      !activeTraceStroke
      && traceGuideModifierHeld
      && traceHoverGuide?.referencePoints?.length >= 2
    ) {
      const guide = traceHoverGuide;
      const refPts = guide.referencePoints;
      recordLastUsedContourAlgo(guide.algo || activeContourAlgo);
      clearTraceHoverGuide({ renderNow: false });
      if (guide.closed && refPts.length >= 4) {
        return commitClosedGuideLoop(refPts, contourAlgoLabel(guide.algo || activeContourAlgo));
      }
      activeTraceStroke = {
        lastCursor: { ...refPts[refPts.length - 1] },
        gestureStart: { ...refPts[0] },
        referencePoints: refPts,
        borderGuide: guide.borderGuide || null,
        autoPreview: false,
        freehand: false,
        straightAnchor: null,
        straightBaseLength: 0,
        continuationSource: guide.continuationSource || null,
        points: refPts.map((refPt) => ({
          x: refPt.x,
          y: refPt.y,
          snapped: true,
        })),
      };
      finishTraceStroke();
      elements.overlayCanvas.style.cursor = "crosshair";
      showTraceCanvasHint("已瞬时提交预览引导线轮廓", "connected", 1800);
      setStatus("已瞬时提交预览引导线轮廓。", "saved");
      return true;
    }
    return false;
  }

    const originalFinishTraceStroke = finishTraceStroke;
    finishTraceStroke = function finishTraceStrokeWithEndpointSnap() {
      cancelTraceLongPress();
      if (!activeTraceStroke) {
        return;
      }
      const stroke = activeTraceStroke;
      if (
        stroke.startedFromGuideClickCandidate
        && !stroke.draggedBeyondClickThreshold
        && !stroke.freehand
        && stroke.referencePoints.length >= 2
      ) {
        stroke.startedFromGuideClickCandidate = false;
        commitActiveGuideInstantly();
        return;
      }
      let finalTarget = stroke.snappedTargetEndpoint || null;
      const selfCloseLoop = Boolean(stroke.selfCloseLoop);

      if (!finalTarget && !selfCloseLoop && stroke.points.length >= 2) {
        const tip = stroke.points[stroke.points.length - 1];
        const excludedKey = stroke.continuationSource
          ? endpointKey(stroke.continuationSource)
          : "";
        let nearTarget = null;
        let nearDist = tracePassEndpointSnapRadius();
        for (const ep of traceEndpoints()) {
          if (endpointIsConnected(ep) || endpointKey(ep) === excludedKey) {
            continue;
          }
          const d = Math.hypot(ep.point.x - tip.x, ep.point.y - tip.y);
          if (d <= nearDist) {
            nearDist = d;
            nearTarget = ep;
          }
        }
        if (nearTarget) {
          finalTarget = nearTarget;
          if (Math.hypot(nearTarget.point.x - tip.x, nearTarget.point.y - tip.y) > 0.05) {
            stroke.points.push({ x: nearTarget.point.x, y: nearTarget.point.y, snapped: true });
          }
        }
      }

      if (!finalTarget && !selfCloseLoop) {
        originalFinishTraceStroke();
        return;
      }

      activeTraceStroke = null;
      if (stroke.points.length < 2) {
        renderOverlay();
        return;
      }

      pushTraceUndo();
      if (traceSegments.length === 0) {
        traceSegments = [];
        traceLinks = [];
        traceSegmentCount = 0;
      }
      const newSegmentIndex = traceSegments.length;
      const smoothed = smoothTraceStroke(stroke.points);
      if (finalTarget && smoothed.length >= 2) {
        smoothed[smoothed.length - 1] = {
          x: finalTarget.point.x,
          y: finalTarget.point.y,
          snapped: true,
        };
      } else if (selfCloseLoop && smoothed.length >= 2) {
        smoothed[smoothed.length - 1] = {
          x: smoothed[0].x,
          y: smoothed[0].y,
          snapped: true,
        };
      }
      appendTraceStroke(smoothed);
      const newSeg = traceSegments[newSegmentIndex];
      const terminalIndex = newSeg.length - 1;

      if (stroke.continuationSource) {
        const src = stroke.continuationSource;
        traceLinks.push({
          kind: "direct",
          source: {
            segmentIndex: src.segmentIndex,
            endIndex: src.endIndex,
          },
          target: {
            segmentIndex: newSegmentIndex,
            endIndex: 0,
          },
          points: [
            { ...src.point },
            { ...newSeg[0] },
          ],
        });
      }

      if (finalTarget && !endpointIsConnected(finalTarget)) {
        traceLinks.push({
          kind: "direct",
          source: {
            segmentIndex: newSegmentIndex,
            endIndex: terminalIndex,
          },
          target: {
            segmentIndex: finalTarget.segmentIndex,
            endIndex: finalTarget.endIndex,
          },
          points: [
            { ...newSeg[terminalIndex] },
            { ...finalTarget.point },
          ],
          autoSnapped: true,
        });
      } else if (selfCloseLoop && !stroke.continuationSource) {
        traceLinks.push({
          kind: "direct",
          source: {
            segmentIndex: newSegmentIndex,
            endIndex: terminalIndex,
          },
          target: {
            segmentIndex: newSegmentIndex,
            endIndex: 0,
          },
          points: [
            { ...newSeg[terminalIndex] },
            { ...newSeg[0] },
          ],
          autoSnapped: true,
        });
      }

      autoConnectNearbyTraceEndpoints(newSegmentIndex);
      tracePath = buildTraceDrawingPoints();
      traceSegmentCount = traceSegments.length;
      linkCycle = null;
      points = simplifyPoints(tracePath, 0.9);
      sourcePoints = [];
      snappedPoints = [];
      selectedIndex = -1;
      traceHoverEndpoint = null;
      updateMaskFromContour();
      render();
      scheduleSave();

      const closedNow = closedTraceEdgeSets().segmentIndices.has(newSegmentIndex);
      const isEn = cwLang() === "en";
      const hintMsg = closedNow
        ? (isEn ? "Snapped to endpoint & closed contour" : "已自动吸附端点并闭合轮廓")
        : (isEn ? "Snapped to endpoint & connected" : "已自动吸附端点并连通");
      showTraceCanvasHint(hintMsg, "connected", 2000);
      setStatus(`${hintMsg}。`, "saved");
    };

  // Base engine passes (event.ctrlKey || event.metaKey) as the 2nd parameter;
  // ignore that legacy argument and use Alt (traceGuideModifierHeld) for PS-aligned guide-line mode.
  beginTraceStroke = function beginTraceStrokeFreehandDefault(point, _legacyCtrlHeld = false) {
    // Unify click continuation radius with hover highlight radius so clicking
    // whenever the endpoint ring is shown always continues that open endpoint.
    const guideMode = Boolean(traceGuideModifierHeld);
    const nearbyEndpoint = nearestUnconnectedTraceEndpoint(point, traceEndpointSnapRadius());
    if (nearbyEndpoint) {
      beginTraceContinuation(nearbyEndpoint, guideMode);
      return;
    }
    cancelTraceLongPress();
    const inheritedHoverGuide = (
      guideMode
      && traceHoverGuide?.referencePoints?.length >= 2
      && minDistanceToPolyline(point, traceHoverGuide.referencePoints) <= guideHoldTolerance()
    )
      ? traceHoverGuide
      : null;
    clearTraceHoverGuide({ renderNow: false });
    const freehand = !guideMode;
    let borderGuide = null;
    let seed = null;
    let referencePoints = [];
    let closedGuide = false;
    let snappedStart = null;
    if (guideMode) {
      if (inheritedHoverGuide) {
        referencePoints = inheritedHoverGuide.referencePoints.map((pt) => ({ x: pt.x, y: pt.y }));
        closedGuide = Boolean(inheritedHoverGuide.closed);
        borderGuide = inheritedHoverGuide.borderGuide ? { side: inheritedHoverGuide.borderGuide } : null;
        const hit = nearestPolylinePoint(point, referencePoints);
        if (hit && hit.distance <= guideHoldTolerance()) {
          snappedStart = { x: hit.x, y: hit.y };
        }
      } else if (activeContourAlgo === "ridge") {
        const res = buildRidgeHoverGuide(point);
        borderGuide = res?.borderGuide ? nearestImageBorderGuide(point) : null;
        seed = borderGuide ? null : nearestBoundedTraceSeed(point, Math.min(Math.max(2, snapRadius), guideNearRadius));
        referencePoints = res?.referencePoints || [];
      } else {
        const res = activeContourAlgo === "livewire"
          ? computeLiveWireGuide(point)
          : activeContourAlgo === "magicwand"
            ? computeMagicWandGuide(point)
            : activeContourAlgo === "superpixel"
              ? computeSuperpixelGuide(point)
              : scheduleInteractiveGrabCutGuide(point);
        referencePoints = res?.referencePoints || [];
        closedGuide = Boolean(res?.closed);
      }
    }
    const startPoint = guideMode ? (snappedStart || borderGuide?.projected || seed) : null;
    const firstPoint = startPoint
      ? { x: startPoint.x, y: startPoint.y, snapped: true }
      : { x: point.x, y: point.y, snapped: false };
    const startStraight = freehand && traceStraightModifierHeld;
    activeTraceStroke = {
      lastCursor: { ...point },
      gestureStart: { ...point },
      pointerDownPoint: { ...point },
      startedFromGuideClickCandidate: guideMode && referencePoints.length >= 2,
      draggedBeyondClickThreshold: false,
      guideAlgo: inheritedHoverGuide?.algo || activeContourAlgo,
      referencePoints,
      closedGuide,
      borderGuide: borderGuide?.side || null,
      autoPreview: false,
      freehand,
      straightAnchor: startStraight ? { x: firstPoint.x, y: firstPoint.y } : null,
      straightBaseLength: startStraight ? 1 : 0,
      backtrackNotified: false,
      arcLength: 0,
      maxDistFromStart: 0,
      snappedTargetEndpoint: null,
      selfCloseLoop: false,
      initialNearbyEndpoints: captureInitialNearbyEndpoints(firstPoint),
      points: [firstPoint],
    };
    renderOverlay();
    setStatus(
      startStraight
        ? "直边辅助模式：拖动拉出直线，松开 Shift 确认线段。"
        : freehand
          ? "自由画线模式：沿原线往回滑可撤销，按住 Shift 拉直边，按住 Alt 显引导线。"
          : borderGuide
            ? "引导线模式：已显示图片外框引导线；滚轮/右键切换算法，左键单击或按 Enter 瞬时提交，拖动沿线描边，松开 Alt 退出。"
            : seed
              ? `引导线模式：已生成 ${referencePoints.length} 点轮廓引导线；滚轮/右键切换算法，左键单击或按 Enter 瞬时提交，拖动沿线描边，松开 Alt 退出。`
              : "引导线模式：附近未检测到明显边缘，移动鼠标靠近轮廓即可显示引导线。"
    );
  };

  beginTraceContinuation = function beginTraceContinuationFreehandDefault(endpoint, _legacyCtrlHeld = false) {
    cancelTraceLongPress();
    const guideMode = Boolean(traceGuideModifierHeld);
    const inheritedHoverGuide = (
      guideMode
      && traceHoverGuide?.referencePoints?.length >= 2
      && minDistanceToPolyline(endpoint.point, traceHoverGuide.referencePoints) <= guideHoldTolerance()
    )
      ? traceHoverGuide
      : null;
    clearTraceHoverGuide({ renderNow: false });
    const freehand = !guideMode;
    let referencePoints = [];
    let closedGuide = false;
    if (guideMode) {
      if (inheritedHoverGuide) {
        referencePoints = inheritedHoverGuide.referencePoints.map((pt) => ({ x: pt.x, y: pt.y }));
        closedGuide = Boolean(inheritedHoverGuide.closed);
      } else {
        const seed = nearestBoundedTraceSeed(endpoint.point, Math.min(snapRadius, guideNearRadius))
          || nearestTraceSeed(endpoint.point);
        const rawRef = seed
          ? buildTraceReference(
            seed,
            endpoint.segmentIndex,
            traceEndpointOutwardDirection(endpoint),
            endpointKey(endpoint)
          )
          : [];
        const clipped = clipGuideToLocalRange(rawRef, endpoint.point, {
          closed: false,
          nearRadius: Math.max(guideNearRadius, 6),
          localRadius: guideLocalRadius,
        });
        referencePoints = clipped?.referencePoints || [];
      }
    }
    const startStraight = freehand && traceStraightModifierHeld;
    activeTraceStroke = {
      lastCursor: { ...endpoint.point },
      gestureStart: { ...endpoint.point },
      pointerDownPoint: { ...endpoint.point },
      startedFromGuideClickCandidate: guideMode && referencePoints.length >= 2,
      draggedBeyondClickThreshold: false,
      guideAlgo: inheritedHoverGuide?.algo || activeContourAlgo,
      referencePoints,
      closedGuide,
      borderGuide: null,
      autoPreview: false,
      freehand,
      straightAnchor: startStraight ? { x: endpoint.point.x, y: endpoint.point.y } : null,
      straightBaseLength: startStraight ? 1 : 0,
      backtrackNotified: false,
      arcLength: 0,
      maxDistFromStart: 0,
      snappedTargetEndpoint: null,
      selfCloseLoop: false,
      initialNearbyEndpoints: captureInitialNearbyEndpoints(endpoint.point, endpointKey(endpoint)),
      continuationSource: {
        segmentIndex: endpoint.segmentIndex,
        endIndex: endpoint.endIndex,
        point: { ...endpoint.point },
      },
      points: [{
        x: endpoint.point.x,
        y: endpoint.point.y,
        snapped: true,
      }],
    };
    renderOverlay();
    showTraceCanvasHint(
      guideMode
        ? "已自动接续原断点（引导线模式 · 滚轮/右键切算法 · 左键单击/Enter 提交）"
        : "已自动接续原断点 · 拖动续画，按空格直线闭合",
      "connected",
      2400
    );
    setStatus(
      startStraight
        ? "已自动接续原断点（直边辅助）：拖动拉出直线，松开 Shift 确认，按空格闭合。"
        : freehand
          ? "已自动接续原断点（自由续画 · 往回滑可撤销 · 按空格直线闭合）。"
          : "已自动接续原断点（引导线模式）：滚轮/右键切算法，左键单击或按 Enter 瞬时提交，拖动沿线描边，松开 Alt 退回自由画线。"
    );
  };

  regenerateTraceGuide = function regenerateTraceGuideForCtrl(point = null) {
    if (!activeTraceStroke) {
      return false;
    }
    const cursor = point || activeTraceStroke.lastCursor;
    activeTraceStroke.closedGuide = false;
    activeTraceStroke.guideAlgo = activeContourAlgo;

    if (activeContourAlgo === "livewire") {
      const tip = activeTraceStroke.points[activeTraceStroke.points.length - 1] || null;
      const useTipAnchor = tip && Math.hypot(tip.x - cursor.x, tip.y - cursor.y) >= 3 ? tip : null;
      const res = computeLiveWireGuide(cursor, useTipAnchor, activeTraceStroke.continuationSource || null);
      activeTraceStroke.borderGuide = null;
      activeTraceStroke.referencePoints = res?.referencePoints || [];
      renderOverlay();
      const extra = activeTraceStroke.referencePoints.length < 2
        ? noNearbyEdgeHintText()
        : (res?.fallbackNote || "");
      const msg = formatAlgoSwitchBanner("livewire", extra);
      showTraceCanvasHint(msg, "algo");
      setStatus(msg);
      return activeTraceStroke.referencePoints.length >= 2;
    }
    if (activeContourAlgo === "magicwand") {
      const res = computeMagicWandGuide(cursor);
      activeTraceStroke.borderGuide = null;
      activeTraceStroke.referencePoints = res?.referencePoints || [];
      activeTraceStroke.closedGuide = Boolean(res?.closed);
      renderOverlay();
      showTraceCanvasHint(formatAlgoSwitchBanner("magicwand", `ΔE ${magicWandTolerance}`), "algo");
      setStatus(formatAlgoSwitchBanner("magicwand", `ΔE ${magicWandTolerance}`));
      return activeTraceStroke.referencePoints.length >= 2;
    }
    if (activeContourAlgo === "superpixel") {
      const res = computeSuperpixelGuide(cursor, activeTraceStroke.points);
      activeTraceStroke.borderGuide = null;
      activeTraceStroke.referencePoints = res?.referencePoints || [];
      activeTraceStroke.closedGuide = Boolean(res?.closed);
      renderOverlay();
      showTraceCanvasHint(formatAlgoSwitchBanner("superpixel"), "algo");
      setStatus(formatAlgoSwitchBanner("superpixel"));
      return activeTraceStroke.referencePoints.length >= 2;
    }
    if (activeContourAlgo === "grabcut") {
      const res = scheduleInteractiveGrabCutGuide(cursor, activeTraceStroke.points);
      activeTraceStroke.borderGuide = null;
      activeTraceStroke.referencePoints = res?.referencePoints || [];
      activeTraceStroke.closedGuide = Boolean(res?.closed);
      renderOverlay();
      return activeTraceStroke.referencePoints.length >= 2;
    }

    const continuation = activeTraceStroke.continuationSource;
    if (!continuation) {
      const borderGuide = nearestImageBorderGuide(cursor);
      if (borderGuide && borderGuide.distance <= guideNearRadius) {
        const clippedBorder = clipGuideToLocalRange(buildBorderGuideReference(borderGuide), cursor, {
          closed: false,
          nearRadius: guideNearRadius,
          localRadius: guideLocalRadius,
        });
        if (clippedBorder) {
          activeTraceStroke.borderGuide = borderGuide.side;
          activeTraceStroke.referencePoints = clippedBorder.referencePoints;
          renderOverlay();
          showTraceCanvasHint(formatAlgoSwitchBanner("ridge", "图片外框"), "algo");
          setStatus("引导线模式：已显示图片外框引导线；滚轮/右键切算法，按 Enter 瞬时提交，松开 Alt 退出。");
          return true;
        }
      }
    }
    activeTraceStroke.borderGuide = null;
    const strokePoints = activeTraceStroke.points;
    const previous = strokePoints[strokePoints.length - 1] || null;
    const previousPrevious = strokePoints[strokePoints.length - 2] || null;
    const previousDirection = previous && previousPrevious
      ? normalizeDirection(
        previous.x - previousPrevious.x,
        previous.y - previousPrevious.y
      )
      : null;
    const seed = nearestBoundedTraceSeed(
      cursor,
      Math.min(Math.max(2, snapRadius), guideNearRadius),
      previous,
      previousDirection
    );
    if (!seed) {
      activeTraceStroke.referencePoints = [];
      renderOverlay();
      showTraceCanvasHint(formatAlgoSwitchBanner("ridge", noNearbyEdgeHintText()), "algo");
      setStatus(`引导线模式：${noNearbyEdgeHintText()}。`);
      return false;
    }
    const rawRidgeRef = buildTraceReference(
      seed,
      continuation?.segmentIndex ?? -1,
      continuation ? traceEndpointOutwardDirection(continuation) : null,
      continuation ? endpointKey(continuation) : null
    );
    const clippedRidge = clipGuideToLocalRange(rawRidgeRef, cursor, {
      closed: false,
      nearRadius: guideNearRadius,
      localRadius: guideLocalRadius,
    });
    activeTraceStroke.referencePoints = clippedRidge?.referencePoints || [];
    renderOverlay();
    if (activeTraceStroke.referencePoints.length < 2) {
      showTraceCanvasHint(formatAlgoSwitchBanner("ridge", noNearbyEdgeHintText()), "algo");
      return false;
    }
    showTraceCanvasHint(formatAlgoSwitchBanner("ridge"), "algo");
    setStatus(
      `引导线模式：已显示 ${activeTraceStroke.referencePoints.length} 点轮廓路径（滚轮/右键切算法，按 Enter 瞬时提交，松开 Alt 退出）。`
    );
    return true;
  };

  extendTraceStroke = function extendTraceStrokeFreehandDefault(point, _legacyCtrlHeld = false) {
    if (!activeTraceStroke) {
      return;
    }
    const guideMode = Boolean(traceGuideModifierHeld);
    const freehand = !guideMode;
    if (
      activeTraceStroke.startedFromGuideClickCandidate
      && !activeTraceStroke.draggedBeyondClickThreshold
      && guideMode
    ) {
      const clickOrigin = activeTraceStroke.pointerDownPoint || activeTraceStroke.gestureStart;
      const clickTol = Math.max(1.5, Math.min(4.5, 5 / Math.max(0.25, Number(zoom) || 1)));
      if (clickOrigin && Math.hypot(point.x - clickOrigin.x, point.y - clickOrigin.y) <= clickTol) {
        return;
      }
      activeTraceStroke.draggedBeyondClickThreshold = true;
    }
    if (activeTraceStroke.freehand && guideMode) {
      activeTraceStroke.straightAnchor = null;
      activeTraceStroke.straightBaseLength = 0;
      activeTraceStroke.freehand = false;
      regenerateTraceGuide(point);
    } else if (!activeTraceStroke.freehand && freehand) {
      exitActiveTraceGuideMode();
    } else {
      activeTraceStroke.freehand = freehand;
    }

    if (freehand && traceStraightModifierHeld) {
      if (!activeTraceStroke.straightAnchor) {
        const tip = activeTraceStroke.points[activeTraceStroke.points.length - 1] || point;
        activeTraceStroke.straightAnchor = { x: tip.x, y: tip.y };
        activeTraceStroke.straightBaseLength = activeTraceStroke.points.length;
      }
      updateStraightSegmentToPoint(point);
      return;
    }
    if (activeTraceStroke.straightAnchor) {
      activeTraceStroke.straightAnchor = null;
      activeTraceStroke.straightBaseLength = 0;
    }

    if (tryBacktrackActiveStroke(point)) {
      return;
    }

    const start = activeTraceStroke.lastCursor;
    const distance = Math.hypot(point.x - start.x, point.y - start.y);
    const steps = Math.max(1, Math.ceil(distance / 1.5));
    for (let step = 1; step <= steps; step += 1) {
      const ratio = step / steps;
      const cursor = {
        x: start.x + (point.x - start.x) * ratio,
        y: start.y + (point.y - start.y) * ratio,
      };
      const previous = activeTraceStroke.points[
        activeTraceStroke.points.length - 1
      ];
      const previousPrevious = activeTraceStroke.points[
        activeTraceStroke.points.length - 2
      ];
      const previousDirection = previousPrevious
        ? {
          x: previous.x - previousPrevious.x,
          y: previous.y - previousPrevious.y,
        }
        : null;
      const previousLength = previousDirection
        ? Math.hypot(previousDirection.x, previousDirection.y)
        : 0;
      if (previousDirection && previousLength > 0.001) {
        previousDirection.x /= previousLength;
        previousDirection.y /= previousLength;
      }
      let candidate = null;
      if (freehand) {
        candidate = { x: cursor.x, y: cursor.y, snapped: false };
      } else if (activeTraceStroke.referencePoints.length >= 2) {
        const referenceHit = nearestPolylinePoint(
          cursor,
          activeTraceStroke.referencePoints
        );
        if (
          referenceHit
          && referenceHit.distance <= Math.max(4, snapRadius * 1.5)
        ) {
          recordLastUsedContourAlgo(activeContourAlgo);
          candidate = {
            x: referenceHit.x,
            y: referenceHit.y,
            snapped: true,
          };
        } else {
          candidate = { x: cursor.x, y: cursor.y, snapped: false };
        }
      } else {
        const seed = nearestTraceSeed(cursor, previous, previousDirection);
        candidate = seed
          ? { x: seed.x, y: seed.y, snapped: true }
          : { x: cursor.x, y: cursor.y, snapped: false };
      }
      const passHit = findPassThroughEndpointHit(previous, candidate, activeTraceStroke);
      if (passHit) {
        const targetPt = passHit.kind === "endpoint"
          ? passHit.endpoint.point
          : passHit.point;
        if (passHit.proj) {
          const projDistFromPrev = Math.hypot(
            passHit.proj.x - previous.x,
            passHit.proj.y - previous.y
          );
          const projDistToTarget = Math.hypot(
            targetPt.x - passHit.proj.x,
            targetPt.y - passHit.proj.y
          );
          if (projDistFromPrev >= 0.6 && projDistToTarget >= 0.6) {
            activeTraceStroke.points.push({
              x: passHit.proj.x,
              y: passHit.proj.y,
              snapped: Boolean(candidate.snapped),
            });
          }
        }
        const latestTip = activeTraceStroke.points[activeTraceStroke.points.length - 1];
        if (
          Math.hypot(targetPt.x - latestTip.x, targetPt.y - latestTip.y) >= 0.05
          || activeTraceStroke.points.length < 2
        ) {
          activeTraceStroke.points.push({
            x: targetPt.x,
            y: targetPt.y,
            snapped: true,
          });
        }
        activeTraceStroke.lastCursor = { x: targetPt.x, y: targetPt.y };
        activeTraceStroke.snappedTargetEndpoint = passHit.kind === "endpoint"
          ? passHit.endpoint
          : null;
        activeTraceStroke.selfCloseLoop = passHit.kind === "self";
        finishTraceStroke();
        elements.overlayCanvas.style.cursor = "crosshair";
        return;
      }
      const stepDist = Math.hypot(candidate.x - previous.x, candidate.y - previous.y);
      if (stepDist >= 0.6) {
        activeTraceStroke.points.push(candidate);
        activeTraceStroke.arcLength = (activeTraceStroke.arcLength || 0) + stepDist;
        const firstPt = activeTraceStroke.points[0];
        const fromStart = Math.hypot(candidate.x - firstPt.x, candidate.y - firstPt.y);
        if (fromStart > (activeTraceStroke.maxDistFromStart || 0)) {
          activeTraceStroke.maxDistFromStart = fromStart;
        }
      }
    }
    activeTraceStroke.lastCursor = { ...point };
    renderOverlay();
  };

  let traceRightButtonWasDown = false;

  // In trace mode, right-click ONLY switches contour algorithms when Alt/guide mode is active
  // and must never trigger finishPointer (window mouseup/pointerup), stroke extension, or context menu.
  window.addEventListener("mouseup", (event) => {
    if (mode !== "trace" || event.button !== 2) {
      return;
    }
    traceRightButtonWasDown = false;
    event.preventDefault();
    event.stopImmediatePropagation();
  }, true);

  window.addEventListener("pointerup", (event) => {
    if (mode !== "trace") {
      return;
    }
    if ((event.buttons & 2) === 0) {
      traceRightButtonWasDown = false;
    }
    if (event.button === 2) {
      event.preventDefault();
      event.stopImmediatePropagation();
    }
  }, true);

  window.addEventListener("auxclick", (event) => {
    if (mode === "trace" && event.button === 2) {
      event.preventDefault();
      event.stopImmediatePropagation();
    }
  }, true);

  elements.overlayCanvas.addEventListener("mousedown", (event) => {
    if (mode === "trace" && event.button === 2) {
      event.preventDefault();
      event.stopImmediatePropagation();
    }
  }, true);

  elements.overlayCanvas.addEventListener("dblclick", (event) => {
    if (mode === "trace" && event.altKey) {
      event.preventDefault();
      event.stopImmediatePropagation();
    }
  }, true);

  elements.overlayCanvas.addEventListener("pointerdown", (event) => {
    traceGuideModifierHeld = Boolean(event.altKey);
    traceStraightModifierHeld = Boolean(event.shiftKey);
    if (mode !== "trace") {
      return;
    }
    if (event.button === 2) {
      traceSuppressContextMenuUntil = Date.now() + 500;
      if (traceGuideModifierHeld || (activeTraceStroke && !activeTraceStroke.freehand)) {
        traceRightButtonWasDown = true;
        traceGuideModifierHeld = true;
        cycleContourAlgo(1);
      }
      event.preventDefault();
      event.stopImmediatePropagation();
    }
  }, true);

  elements.viewport.addEventListener("contextmenu", (event) => {
    if (mode === "trace") {
      event.preventDefault();
      event.stopImmediatePropagation();
    }
  }, true);

  elements.overlayCanvas.addEventListener("pointermove", (event) => {
    const point = eventPoint(event);
    traceHoverCursor = point;
    traceGuideModifierHeld = Boolean(event.altKey);
    traceStraightModifierHeld = Boolean(event.shiftKey);
    const rightDownNow = (event.buttons & 2) !== 0;
    if (rightDownNow && !traceRightButtonWasDown && mode === "trace") {
      traceRightButtonWasDown = true;
      traceSuppressContextMenuUntil = Date.now() + 500;
      if (traceGuideModifierHeld || (activeTraceStroke && !activeTraceStroke.freehand)) {
        // Chorded right-click while already holding left mouse button to draw.
        traceGuideModifierHeld = true;
        cycleContourAlgo(1);
      }
      if (event.button === 2) {
        event.preventDefault();
        event.stopImmediatePropagation();
        return;
      }
    } else if (!rightDownNow && traceRightButtonWasDown) {
      traceRightButtonWasDown = false;
      if (mode === "trace" && event.button === 2) {
        event.preventDefault();
        event.stopImmediatePropagation();
        return;
      }
    }
    if (mode !== "trace" || activeTraceStroke) {
      return;
    }

    const nextHoverEp = nearestUnconnectedTraceEndpoint(point, traceEndpointSnapRadius());
    const prevKey = traceHoverEndpoint ? endpointKey(traceHoverEndpoint) : "";
    const nextKey = nextHoverEp ? endpointKey(nextHoverEp) : "";
    let needsRender = false;
    if (prevKey !== nextKey) {
      traceHoverEndpoint = nextHoverEp;
      needsRender = true;
    }
    if (prevKey !== nextKey) {
      if (nextHoverEp) {
        showTraceCanvasHint(
          traceGuideModifierHeld
            ? "靠近原断点：左键单击/Enter 秒吃接续，拖动沿线描边（滚轮/右键切算法）"
            : "靠近原断点：点击将自动接续此断点（按空格可直线闭合）",
          "endpoint"
        );
        setStatus("靠近未连接端点：按下左键将自动接续原断点继续绘制。");
      } else if (!traceGuideModifierHeld) {
        hideTraceCanvasHint();
      }
    }

    if (!traceGuideModifierHeld) {
      if (traceHoverGuide) {
        traceHoverGuide = null;
        traceHoverGuidePoint = null;
        needsRender = true;
      }
      if (needsRender) {
        renderOverlay();
      }
      return;
    }
    // Keep the current locked guide steady while the cursor remains near it so small
    // hand movements or tracing along the preview never make the guide jump or flip direction.
    const hasLockedGuide = Boolean(traceHoverGuide?.referencePoints?.length >= 2);
    if (hasLockedGuide) {
      const distToLocked = minDistanceToPolyline(point, traceHoverGuide.referencePoints);
      if (distToLocked <= guideHoldTolerance()) {
        if (needsRender) {
          renderOverlay();
        }
        return;
      }
    }
    const moveStep = hasLockedGuide ? Math.max(4, guideNearRadius * 0.5) : 2;
    if (
      !traceHoverGuidePoint
      || Math.hypot(point.x - traceHoverGuidePoint.x, point.y - traceHoverGuidePoint.y) >= moveStep
    ) {
      traceHoverGuidePoint = { ...point };
      traceHoverGuide = buildHoverTraceGuide(point);
      if (activeContourAlgo !== "grabcut") {
        const extra = !traceHoverGuide
          ? noNearbyEdgeHintText()
          : activeContourAlgo === "magicwand"
            ? `ΔE ${magicWandTolerance}`
            : (traceHoverGuide?.fallbackNote || "");
        showTraceCanvasHint(formatAlgoSwitchBanner(activeContourAlgo, extra), "algo");
      }
      needsRender = true;
    }
    if (needsRender) {
      renderOverlay();
    }
  }, true);

  elements.viewport.addEventListener("wheel", (event) => {
    if (Math.abs(event.deltaY) < 0.01 && Math.abs(event.deltaX) < 0.01) {
      return;
    }
    const delta = event.deltaY !== 0 ? event.deltaY : event.deltaX;
    if (event.altKey && !event.ctrlKey && !event.metaKey) {
      if (mode === "trace" && altWheelSwitchAlgo) {
        event.preventDefault();
        event.stopImmediatePropagation();
        traceGuideModifierHeld = true;
        cycleContourAlgo(delta > 0 ? 1 : -1);
      }
      return;
    }
    if (!(event.ctrlKey || event.metaKey)) {
      return;
    }
    event.preventDefault();
    event.stopImmediatePropagation();
    const currentPercent = Math.round(
      Math.max(MIN_FIT_CANVAS_ZOOM, Math.min(MAX_CANVAS_ZOOM, Number(zoom) || 1)) * 100
    );
    let nextPercent = currentPercent;
    if (delta < 0) {
      nextPercent = CANVAS_ZOOM_WHEEL_PERCENTS.find((p) => p > currentPercent)
        ?? CANVAS_ZOOM_WHEEL_PERCENTS[CANVAS_ZOOM_WHEEL_PERCENTS.length - 1];
    } else {
      for (let i = CANVAS_ZOOM_WHEEL_PERCENTS.length - 1; i >= 0; i -= 1) {
        if (CANVAS_ZOOM_WHEEL_PERCENTS[i] < currentPercent) {
          nextPercent = CANVAS_ZOOM_WHEEL_PERCENTS[i];
          break;
        }
      }
      if (nextPercent === currentPercent) {
        nextPercent = CANVAS_ZOOM_WHEEL_PERCENTS[0];
      }
    }
    const nextZoom = nextPercent / 100;
    if (Math.abs(nextZoom - zoom) > 1e-4) {
      setZoom(nextZoom, {
        anchorClientX: event.clientX,
        anchorClientY: event.clientY,
      });
    }
  }, { capture: true, passive: false });

  elements.overlayCanvas.addEventListener("pointerleave", () => {
    traceHoverCursor = null;
    clearTraceHoverGuide();
  });

  document.addEventListener("keydown", (event) => {
    if (event.key === "Shift") {
      traceStraightModifierHeld = true;
      if (
        !event.repeat
        && mode === "trace"
        && activeTraceStroke
        && activeTraceStroke.freehand
        && !activeTraceStroke.straightAnchor
      ) {
        const tip = activeTraceStroke.points[activeTraceStroke.points.length - 1]
          || activeTraceStroke.lastCursor;
        activeTraceStroke.straightAnchor = { x: tip.x, y: tip.y };
        activeTraceStroke.straightBaseLength = activeTraceStroke.points.length;
        renderOverlay();
        setStatus("直边辅助：已锁定起点，拖动拉出直线，松开 Shift 确认线段。");
      }
      return;
    }
    if (event.code === "Space" || event.key === " ") {
      if (mode !== "trace" || event.altKey) {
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
      if (closeFreehandContourWithStraightLine()) {
        event.preventDefault();
        event.stopImmediatePropagation();
      }
      return;
    }
    if (event.key === "Enter") {
      if (mode !== "trace") {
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
      if (
        (traceGuideModifierHeld || (activeTraceStroke && !activeTraceStroke.freehand))
        && commitActiveGuideInstantly()
      ) {
        event.preventDefault();
        event.stopImmediatePropagation();
      }
      return;
    }
    if (event.key !== "Alt") {
      return;
    }
    if (mode === "trace" || activeTraceStroke) {
      // Prevent Windows browsers (Edge/Chrome/Firefox) from shifting focus to the menu bar on Alt press.
      event.preventDefault();
    }
    traceGuideModifierHeld = true;
    if (event.repeat || mode !== "trace") {
      return;
    }
    resetContourAlgoToDefault();
    if (activeTraceStroke) {
      if (activeTraceStroke.freehand) {
        activeTraceStroke.straightAnchor = null;
        activeTraceStroke.straightBaseLength = 0;
        activeTraceStroke.freehand = false;
        const ok = regenerateTraceGuide(activeTraceStroke.lastCursor);
        if (ok) {
          activeTraceStroke.gestureStart = { ...activeTraceStroke.lastCursor };
        }
      }
      return;
    }
    if (traceHoverCursor) {
      traceHoverGuidePoint = { ...traceHoverCursor };
      traceHoverGuide = buildHoverTraceGuide(traceHoverCursor);
      if (activeContourAlgo !== "grabcut") {
        const extra = !traceHoverGuide
          ? noNearbyEdgeHintText()
          : activeContourAlgo === "magicwand"
            ? `ΔE ${magicWandTolerance}`
            : (traceHoverGuide?.fallbackNote || "");
        showTraceCanvasHint(formatAlgoSwitchBanner(activeContourAlgo, extra), "algo");
      }
      renderOverlay();
      setStatus(
        traceHoverGuide
          ? `${formatAlgoSwitchBanner(activeContourAlgo)}（松开 Alt 退出）`
          : `${formatAlgoSwitchBanner(activeContourAlgo, noNearbyEdgeHintText())}`
      );
    }
  }, true);

  document.addEventListener("keyup", (event) => {
    if (event.key === "Shift") {
      traceStraightModifierHeld = Boolean(event.shiftKey);
      if (!traceStraightModifierHeld && activeTraceStroke?.straightAnchor) {
        const shouldCommitSnap = Boolean(
          activeTraceStroke.snappedTargetEndpoint || activeTraceStroke.selfCloseLoop
        );
        activeTraceStroke.straightAnchor = null;
        activeTraceStroke.straightBaseLength = 0;
        if (shouldCommitSnap) {
          finishTraceStroke();
          elements.overlayCanvas.style.cursor = "crosshair";
        } else {
          renderOverlay();
          setStatus("已固定直线段，可继续自由画线（再按 Shift 接下一条直边，按 Alt 切引导线）。");
        }
      }
      return;
    }
    if (event.key === "Control" || event.key === "Meta") {
      if (mode === "trace" || activeTraceStroke) {
        // Prevent the legacy base-engine keyup handler from forcing guide mode on Ctrl release.
        event.stopImmediatePropagation();
      }
      return;
    }
    if (event.key !== "Alt") {
      return;
    }
    traceGuideModifierHeld = Boolean(event.altKey);
    if (traceGuideModifierHeld) {
      return;
    }
    if (mode === "trace" || activeTraceStroke) {
      // Prevent Windows browser menu-bar activation when releasing Alt after guide mode.
      event.preventDefault();
    }
    resetContourAlgoToDefault();
    if (activeTraceStroke) {
      exitActiveTraceGuideMode();
      return;
    }
    if (clearTraceHoverGuide()) {
      setStatus("已退出引导线模式，回到自由画线。");
    }
  }, true);

  window.addEventListener("blur", () => {
    traceGuideModifierHeld = false;
    traceStraightModifierHeld = false;
    traceRightButtonWasDown = false;
    resetContourAlgoToDefault();
    clearTraceHoverGuide();
    if (activeTraceStroke?.straightAnchor) {
      activeTraceStroke.straightAnchor = null;
      activeTraceStroke.straightBaseLength = 0;
    }
    if (activeTraceStroke && !activeTraceStroke.freehand) {
      exitActiveTraceGuideMode({ silent: true });
    }
  });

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

  function fitPreviewLayout(options = null) {
    if (!(canvasViewport.clientWidth > 0 && canvasViewport.clientHeight > 0)) {
      return;
    }
    const opts = options
      && typeof options === "object"
      && !Array.isArray(options)
      && !(options instanceof Event)
      ? options
      : null;

    const prevVpRect = canvasViewport.getBoundingClientRect();
    const prevStageRect = elements.stage.getBoundingClientRect();
    const hasPrevStage = prevStageRect.width > 1 && prevStageRect.height > 1;
    const anchorInVpX = Number.isFinite(opts?.anchorClientX)
      ? opts.anchorClientX - prevVpRect.left
      : canvasViewport.clientWidth / 2;
    const anchorInVpY = Number.isFinite(opts?.anchorClientY)
      ? opts.anchorClientY - prevVpRect.top
      : canvasViewport.clientHeight / 2;
    const relX = hasPrevStage
      ? (prevVpRect.left + anchorInVpX - prevStageRect.left) / prevStageRect.width
      : 0.5;
    const relY = hasPrevStage
      ? (prevVpRect.top + anchorInVpY - prevStageRect.top) / prevStageRect.height
      : 0.5;

    const restoreViewportAnchor = (stageWidth, stageHeight) => {
      if (
        !hasPrevStage
        || (
          Math.abs(prevStageRect.width - stageWidth) <= 0.5
          && Math.abs(prevStageRect.height - stageHeight) <= 0.5
        )
      ) {
        return;
      }
      const nextVpRect = canvasViewport.getBoundingClientRect();
      const nextStageRect = elements.stage.getBoundingClientRect();
      const stageOffsetX = nextStageRect.left - nextVpRect.left + canvasViewport.scrollLeft;
      const stageOffsetY = nextStageRect.top - nextVpRect.top + canvasViewport.scrollTop;
      const maxScrollLeft = Math.max(0, canvasViewport.scrollWidth - canvasViewport.clientWidth);
      const maxScrollTop = Math.max(0, canvasViewport.scrollHeight - canvasViewport.clientHeight);
      const targetScrollLeft = stageOffsetX + relX * nextStageRect.width - anchorInVpX;
      const targetScrollTop = stageOffsetY + relY * nextStageRect.height - anchorInVpY;
      canvasViewport.scrollLeft = Math.max(0, Math.min(maxScrollLeft, targetScrollLeft));
      canvasViewport.scrollTop = Math.max(0, Math.min(maxScrollTop, targetScrollTop));
    };

    const geom = activePairGeometry();
    const lowPreviewBox = elements.lowCanvas?.closest(".reference-preview") || null;
    const factionPreviewBox = elements.factionBackgroundCanvas?.closest(".reference-preview") || null;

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
      const mainFitUnitScale = Math.min(
        leftAvailW / (leftSpanW + baseSrcW * ringRatioX),
        leftAvailH / (leftSpanH + baseSrcH * ringRatioY)
      );
      let unitScale = mainFitUnitScale;

      const rightUnscaledW = Math.max(1, baseSrcW * geom.targetScaleW);
      const rightUnscaledH = Math.max(1, baseSrcH * geom.targetScaleH);
      let lowFitScale = unitScale;
      if (lowPreviewBox && lowPreviewBox.clientWidth > 0 && lowPreviewBox.clientHeight > 0) {
        const rightAvailW = Math.max(1, lowPreviewBox.clientWidth - 34);
        const rightAvailH = Math.max(1, lowPreviewBox.clientHeight - 28);
        lowFitScale = Math.min(
          rightAvailW / rightUnscaledW,
          rightAvailH / rightUnscaledH
        );
        unitScale = Math.min(unitScale, lowFitScale);
      }

      let factionFitScale = unitScale;
      if (factionPreviewBox && factionPreviewBox.clientWidth > 0 && factionPreviewBox.clientHeight > 0) {
        const factionAvailW = Math.max(1, factionPreviewBox.clientWidth - 34);
        const factionAvailH = Math.max(1, factionPreviewBox.clientHeight - 28);
        factionFitScale = Math.min(
          factionAvailW / baseSrcW,
          factionAvailH / baseSrcH
        );
      }

      const geomFactor = Math.max(WIDTH / baseSrcW, HEIGHT / baseSrcH);
      if (zoomAutoFit) {
        const rawFitZoom = mainFitUnitScale / Math.max(1e-6, geomFactor);
        const clampedFitZoom = Math.min(
          MAX_CANVAS_ZOOM,
          Math.max(MIN_FIT_CANVAS_ZOOM, rawFitZoom)
        );
        zoom = Math.max(MIN_FIT_CANVAS_ZOOM, Math.floor(clampedFitZoom * 100) / 100);
        updateZoomControlsUi();
      }
      const zoomScale = zoom * geomFactor;
      const mainScale = Math.max(MIN_FIT_CANVAS_ZOOM, zoomScale);
      const lowRefScale = Math.max(MIN_FIT_CANVAS_ZOOM, Math.min(zoomScale, lowFitScale));
      const factionRefScale = Math.max(MIN_FIT_CANVAS_ZOOM, Math.min(zoomScale, factionFitScale));

      const imageWidth = Math.max(1, baseSrcW * mainScale);
      const imageHeight = Math.max(1, baseSrcH * mainScale);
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

      const rightDisplayW = Math.max(1, rightUnscaledW * lowRefScale);
      const rightDisplayH = Math.max(1, rightUnscaledH * lowRefScale);
      elements.lowCanvas.style.width = `${rightDisplayW}px`;
      elements.lowCanvas.style.height = `${rightDisplayH}px`;
      elements.factionBackgroundCanvas.style.width = `${Math.max(1, baseSrcW * factionRefScale)}px`;
      elements.factionBackgroundCanvas.style.height = `${Math.max(1, baseSrcH * factionRefScale)}px`;

      updateTargetRegionOverlay(geom, marginX, marginY, imageWidth, imageHeight);
      restoreViewportAnchor(stageWidth, stageHeight);
      return;
    }

    if (zoomAutoFit) {
      const rawFitZoom = Math.min(
        Math.max(1, canvasViewport.clientWidth - 34) / Math.max(1, OVERLAY_WIDTH),
        Math.max(1, canvasViewport.clientHeight - 28) / Math.max(1, OVERLAY_HEIGHT)
      );
      const clampedFitZoom = Math.min(
        MAX_CANVAS_ZOOM,
        Math.max(MIN_FIT_CANVAS_ZOOM, rawFitZoom)
      );
      zoom = Math.max(MIN_FIT_CANVAS_ZOOM, Math.floor(clampedFitZoom * 100) / 100);
      updateZoomControlsUi();
    }
    const mainScale = Math.max(MIN_FIT_CANVAS_ZOOM, zoom);
    const stageWidth = OVERLAY_WIDTH * mainScale;
    const stageHeight = OVERLAY_HEIGHT * mainScale;
    const imageWidth = WIDTH * mainScale;
    const imageHeight = HEIGHT * mainScale;
    const margin = OUTLINE_RING * mainScale;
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
      const box = canvas?.closest(".reference-preview");
      const boxFitScale = box && box.clientWidth > 0 && box.clientHeight > 0
        ? Math.min(
          Math.max(1, box.clientWidth - 34) / WIDTH,
          Math.max(1, box.clientHeight - 28) / HEIGHT
        )
        : mainScale;
      const refScale = Math.max(0.2, Math.min(mainScale, boxFitScale));
      canvas.style.width = `${WIDTH * refScale}px`;
      canvas.style.height = `${HEIGHT * refScale}px`;
    }
    updateTargetRegionOverlay(null, margin, margin, imageWidth, imageHeight);
    restoreViewportAnchor(stageWidth, stageHeight);
  }

  function normalizeCanvasZoom(value, { allowBelowMin = false } = {}) {
    const numeric = Number(value);
    if (!Number.isFinite(numeric)) {
      return 1;
    }
    const minZoom = allowBelowMin ? MIN_FIT_CANVAS_ZOOM : MIN_CANVAS_ZOOM;
    const clamped = Math.max(minZoom, Math.min(MAX_CANVAS_ZOOM, numeric));
    return Math.round(clamped * 100) / 100;
  }

  function updateZoomControlsUi() {
    const normalizedZoom = normalizeCanvasZoom(zoom, { allowBelowMin: zoomAutoFit });
    const percent = Math.round(normalizedZoom * 100);
    const sliderPercent = Math.min(
      Math.round(MAX_CANVAS_ZOOM * 100),
      Math.max(Math.round(MIN_CANVAS_ZOOM * 100), percent)
    );
    const slider = document.querySelector("#canvasZoomSlider");
    if (slider && Number(slider.value) !== sliderPercent) {
      slider.value = String(sliderPercent);
    }
    const readout = document.querySelector("#zoomValueReadout");
    if (readout) {
      readout.textContent = `${percent}%`;
    }
    const fitBtn = document.querySelector("#zoomFitButton");
    if (fitBtn) {
      fitBtn.classList.toggle("is-active", zoomAutoFit);
      fitBtn.setAttribute("aria-pressed", String(zoomAutoFit));
    }
  }

  function applyEndpointsVisibilityUi() {
    for (const button of document.querySelectorAll(".endpoints-group button[data-show-endpoints]")) {
      const active = (button.dataset.showEndpoints === "true") === Boolean(showEndpoints);
      button.classList.toggle("is-active", active);
      button.setAttribute("aria-pressed", String(active));
    }
  }

  function setShowEndpoints(nextVisible, { save = true, rerender = true } = {}) {
    showEndpoints = Boolean(nextVisible);
    applyEndpointsVisibilityUi();
    if (rerender) {
      renderOverlay();
    }
    if (save) {
      saveWorkbenchState();
    }
  }

  setZoom = function setCanvasZoomExtended(nextZoom, options = null) {
    const numeric = Number(nextZoom);
    if (!Number.isFinite(numeric)) {
      return;
    }
    zoomAutoFit = false;
    zoom = normalizeCanvasZoom(numeric);
    updateZoomControlsUi();
    fitPreviewLayout(options);
    renderOverlay();
    saveWorkbenchState();
  };

  function setZoomAutoFit(enabled, { save = true } = {}) {
    zoomAutoFit = Boolean(enabled);
    if (!zoomAutoFit) {
      zoom = normalizeCanvasZoom(zoom);
    }
    updateZoomControlsUi();
    fitPreviewLayout();
    renderOverlay();
    if (save) {
      saveWorkbenchState();
    }
  }

  let middlePanState = null;
  canvasViewport.addEventListener("pointerdown", (event) => {
    if (event.button !== 1) {
      return;
    }
    event.preventDefault();
    event.stopImmediatePropagation();
    middlePanState = {
      pointerId: event.pointerId,
      startX: event.clientX,
      startY: event.clientY,
      startScrollLeft: canvasViewport.scrollLeft,
      startScrollTop: canvasViewport.scrollTop,
    };
    canvasViewport.classList.add("is-panning");
    canvasViewport.setPointerCapture?.(event.pointerId);
  }, true);

  canvasViewport.addEventListener("pointermove", (event) => {
    if (!middlePanState || event.pointerId !== middlePanState.pointerId) {
      return;
    }
    event.preventDefault();
    event.stopImmediatePropagation();
    canvasViewport.scrollLeft = middlePanState.startScrollLeft - (event.clientX - middlePanState.startX);
    canvasViewport.scrollTop = middlePanState.startScrollTop - (event.clientY - middlePanState.startY);
  }, true);

  function endMiddlePan(event) {
    if (!middlePanState || (event && event.pointerId !== middlePanState.pointerId)) {
      return;
    }
    const pid = middlePanState.pointerId;
    middlePanState = null;
    canvasViewport.classList.remove("is-panning");
    if (canvasViewport.hasPointerCapture?.(pid)) {
      canvasViewport.releasePointerCapture(pid);
    }
  }

  canvasViewport.addEventListener("pointerup", endMiddlePan, true);
  canvasViewport.addEventListener("pointercancel", endMiddlePan, true);
  canvasViewport.addEventListener("auxclick", (event) => {
    if (event.button === 1) {
      event.preventDefault();
    }
  }, true);

  const syncPreviewLayout = () => {
    fitPreviewLayout();
    renderOverlay();
  };
  updateZoom = () => {
    updateZoomControlsUi();
    syncPreviewLayout();
  };
  window.addEventListener("resize", syncPreviewLayout);
  const previewObserver = new ResizeObserver(syncPreviewLayout);
  for (const box of previewBoxes()) {
    previewObserver.observe(box);
  }
  updateZoomControlsUi();
  applyEndpointsVisibilityUi();
  requestAnimationFrame(syncPreviewLayout);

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
    if (nextMode !== "trace") {
      clearTraceHoverGuide({ renderNow: false });
    }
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
    const eraserPanel = ensureEraserQuickPanel();
    if (eraserPanel) {
      eraserPanel.hidden = nextMode !== "eraser";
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
    if (typeof updateTraceModeHint === "function") {
      updateTraceModeHint();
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
      if (savedWorkbenchState.zoomAutoFit === false) {
        const savedZoom = Number(savedWorkbenchState.zoom);
        if (Number.isFinite(savedZoom)) {
          const clampedZoom = normalizeCanvasZoom(savedZoom);
          zoomAutoFit = false;
          if (Math.abs(clampedZoom - zoom) > 1e-4) {
            setZoom(clampedZoom);
          } else {
            updateZoomControlsUi();
          }
        }
      } else {
        setZoomAutoFit(true, { save: false });
      }
      if (typeof savedWorkbenchState.showEndpoints === "boolean") {
        setShowEndpoints(savedWorkbenchState.showEndpoints, { save: false, rerender: false });
      } else {
        applyEndpointsVisibilityUi();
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
  const canvasZoomSlider = document.querySelector("#canvasZoomSlider");
  canvasZoomSlider?.addEventListener("input", () => {
    const percent = Number(canvasZoomSlider.value);
    if (Number.isFinite(percent)) {
      setZoom(percent / 100);
    }
  });
  document.querySelector("#zoomValueReadout")?.addEventListener("dblclick", (event) => {
    event.preventDefault();
    setZoomAutoFit(true);
  });
  document.querySelector("#zoomFitButton")?.addEventListener("click", () => {
    setZoomAutoFit(!zoomAutoFit);
  });
  for (const button of document.querySelectorAll(".endpoints-group button[data-show-endpoints]")) {
    button.addEventListener("click", () => {
      setShowEndpoints(button.dataset.showEndpoints === "true");
    });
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

  function ensureEraserQuickPanel() {
    let panel = document.querySelector("#eraserQuickPanel");
    if (panel) {
      return panel;
    }
    const anchor = document.querySelector("#samPointPanel")
      || document.querySelector(".edit-panel .segmented");
    if (!anchor) {
      return null;
    }
    const isEn = cwLang() === "en";
    const initialVal = Number(elements.eraserRadius?.value) || 8;
    panel = document.createElement("div");
    panel.id = "eraserQuickPanel";
    panel.className = "eraser-quick-panel";
    panel.hidden = mode !== "eraser";
    panel.setAttribute("role", "group");
    panel.setAttribute("aria-label", isEn ? "Eraser size" : "橡皮大小");
    panel.innerHTML = `
      <span class="eraser-quick-label">${isEn ? "Size" : "大小"}</span>
      <input id="eraserQuickRadius" class="eraser-quick-range" type="range" min="2" max="24" step="1" value="${initialVal}">
      <span id="eraserQuickRadiusValue" class="eraser-quick-value">${initialVal} px</span>
    `;
    anchor.insertAdjacentElement("afterend", panel);

    const quickInput = panel.querySelector("#eraserQuickRadius");
    const quickValue = panel.querySelector("#eraserQuickRadiusValue");
    const syncQuickFromMain = () => {
      const v = Number(elements.eraserRadius?.value) || 8;
      if (quickInput && Number(quickInput.value) !== v) {
        quickInput.value = String(v);
      }
      if (quickValue) {
        quickValue.textContent = `${v} px`;
      }
    };
    quickInput?.addEventListener("input", () => {
      const v = Number(quickInput.value) || 8;
      if (quickValue) {
        quickValue.textContent = `${v} px`;
      }
      if (elements.eraserRadius && Number(elements.eraserRadius.value) !== v) {
        elements.eraserRadius.value = String(v);
        elements.eraserRadius.dispatchEvent(new Event("input", { bubbles: true }));
      }
    });
    elements.eraserRadius?.addEventListener("input", syncQuickFromMain);
    syncQuickFromMain();
    return panel;
  }

  ensureEraserQuickPanel();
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
      id: "ben2",
      labelKey: "schemeBen2",
      titleKey: "schemeBen2Title",
    },
    {
      id: "vitmatte",
      labelKey: "schemeVitMatte",
      titleKey: "schemeVitMatteTitle",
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
    const startedAt = Date.now();
    const isHeavyAiScheme = schemeId === "ben2"
      || schemeId === "vitmatte"
      || schemeId.startsWith("birefnet")
      || schemeId.startsWith("vlm-");
    const elapsedTimer = isHeavyAiScheme
      ? setInterval(() => {
        if (!autoCutoutBusy || autoCutoutBusyScheme !== schemeId) {
          return;
        }
        const sec = Math.floor((Date.now() - startedAt) / 1000);
        if (sec >= 2) {
          const msg = cwLang() === "en"
            ? `Initializing / running ${label} (${sec}s)...`
            : `正在初始化/运行 ${label}（首次加载模型稍慢，已耗时 ${sec}s）...`;
          setAutoCutoutStatus(msg, "running");
          setStatus(msg);
        }
      }, 600)
      : null;

    try {
      const requestBody = {
        scheme: schemeId,
        useHighRes,
      };
      if (schemeId === "vitmatte") {
        updateMaskFromContour();
        let fgPixels = 0;
        for (let i = 0; i < contourMask.length; i += 1) {
          if (contourMask[i] >= 128) fgPixels += 1;
        }
        if (fgPixels >= 32 && fgPixels < contourMask.length * 0.99) {
          requestBody.baseMaskPngBase64 = currentMaskBase64Png();
        }
      }
      const response = await fetch(
        scopedApiUrl(`api/auto-cutout/${encodeURIComponent(pairKey)}/${apiFrame}`, pairKey),
        {
          method: "POST",
          headers: { "Content-Type": "application/json" },
          body: JSON.stringify(requestBody),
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
      pushUndo();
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
      if (
        aiMagneticEnabled
        && (schemeId.startsWith("birefnet") || schemeId.startsWith("vlm-") || schemeId === "ben2" || schemeId === "vitmatte")
      ) {
        void loadAiEdgeMapForCurrentFrame({ force: true });
      }
    } catch (error) {
      if (frame === targetFrame) {
        setAutoCutoutStatus(cwT("cutoutFailedShort", { label, error: error.message }), "error");
        setStatus(cwT("cutoutFailedStatus", { label, error: error.message }), "error");
      }
    } finally {
      if (elapsedTimer !== null) {
        clearInterval(elapsedTimer);
      }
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
      clearTraceHoverGuide({ renderNow: false });
      invalidateContourAlgoCaches({ clearGrabcut: true });
      resetContourAlgoToDefault();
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
    const factor = Math.max(0.35, svgVisualScaleFactor());
    const { scaleX, scaleY } = currentCanvasDisplayScales();
    const baseScale = Math.max(0.01, Math.min(scaleX, scaleY));
    if (activeBox && activeBox[2] - activeBox[0] >= 4 && activeBox[3] - activeBox[1] >= 4) {
      const rect = document.createElementNS(svgNamespace, "rect");
      rect.setAttribute("x", String(activeBox[0]));
      rect.setAttribute("y", String(activeBox[1]));
      rect.setAttribute("width", String(activeBox[2] - activeBox[0]));
      rect.setAttribute("height", String(activeBox[3] - activeBox[1]));
      rect.setAttribute("fill", "rgba(56, 189, 248, 0.12)");
      rect.setAttribute("stroke", "#0284c7");
      rect.setAttribute("stroke-width", String(roundedSvgValue(1.4 * factor * baseScale, 3)));
      rect.setAttribute("vector-effect", "non-scaling-stroke");
      rect.setAttribute(
        "stroke-dasharray",
        `${roundedSvgValue(4 * factor * baseScale, 2)} ${roundedSvgValue(3 * factor * baseScale, 2)}`
      );
      samOverlayGroup.append(rect);
    }
    const screenRadius = 3.8 * factor * baseScale;
    const rx = String(roundedSvgValue(screenRadius / Math.max(0.01, scaleX), 3));
    const ry = String(roundedSvgValue(screenRadius / Math.max(0.01, scaleY), 3));
    const pointStrokeWidth = String(roundedSvgValue(1.3 * factor * baseScale, 3));
    for (const pt of samPoints) {
      const isPos = pt.label > 0;
      const ellipse = document.createElementNS(svgNamespace, "ellipse");
      ellipse.setAttribute("cx", String(pt.x));
      ellipse.setAttribute("cy", String(pt.y));
      ellipse.setAttribute("rx", rx);
      ellipse.setAttribute("ry", ry);
      ellipse.setAttribute("fill", isPos ? "#16a34a" : "#dc2626");
      ellipse.setAttribute("stroke", "#ffffff");
      ellipse.setAttribute("stroke-width", pointStrokeWidth);
      ellipse.setAttribute("vector-effect", "non-scaling-stroke");
      samOverlayGroup.append(ellipse);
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
    invalidateContourAlgoCaches();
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

  // ==================== 工具栏操作说明弹层与底部快捷提示 ====================
  function ensureTraceModeHintEl() {
    let el = document.querySelector("#traceModeHint");
    if (!el) {
      const samHint = document.querySelector("#samPointHint");
      const metaRow = document.querySelector(".workspace-footer .footer-meta-row");
      if (samHint || metaRow) {
        el = document.createElement("span");
        el.id = "traceModeHint";
        el.className = "trace-mode-hint";
        if (samHint) {
          samHint.insertAdjacentElement("beforebegin", el);
        } else {
          metaRow.append(el);
        }
      }
    }
    return el;
  }

  function updateTraceModeHint() {
    const el = ensureTraceModeHintEl();
    if (!el) {
      return;
    }
    const isEn = cwLang() === "en";
    if (mode === "trace") {
      const algoName = contourAlgoLabel(activeContourAlgo);
      const wheelPart = altWheelSwitchAlgo
        ? (isEn ? ` · Alt+Wheel/Right-click switch (${algoName})` : ` · Alt+滚轮/右键切算法（${algoName}）`)
        : (isEn ? ` · Alt+Right-click switch (${algoName})` : ` · Alt+右键切算法（${algoName}）`);
      el.textContent = isEn
        ? `Semi-Auto Trace: Freehand · Pass endpoint auto-snaps · Retrace undo · Shift straight · Space close · Alt guide (Click/Enter commit)${wheelPart}`
        : `半自动画线：自由画线 · 路过端点自动吸附 · 往回滑撤销 · Shift 直边 · 空格闭合 · Alt 引导线（左键单击/Enter 提交）${wheelPart}`;
    } else if (mode === "eraser") {
      el.textContent = isEn
        ? "Drag to erase contour · Broken ends become yellow endpoints (switch to Semi-Auto Trace to continue)"
        : "拖动擦除轮廓线 · 擦断处变黄色端点，切回半自动画线靠近断点自动续画";
    } else {
      el.textContent = "";
    }
  }

  function renderContourHelpContent(popover) {
    const isEn = cwLang() === "en";
    if (isEn) {
      popover.innerHTML = `
        <div class="help-popover-title">Contour Cutout Shortcuts &amp; Guide</div>
        <div class="help-popover-section">
          <h3>Smart Click (SAM 2.1)</h3>
          <ul class="help-popover-list">
            <li><span class="help-key">Select Subject</span><span class="help-desc">Left (+) / Right (−) / Drag box; re-segments whole subject</span></li>
            <li><span class="help-key">Add / Erase</span><span class="help-desc">Left click/box to union part; Right click to subtract background</span></li>
            <li><span class="help-key">Clear / <kbd>Esc</kbd></span><span class="help-desc">Clear prompt dots/box (undoable); Esc cancels drag box</span></li>
          </ul>
        </div>
        <div class="help-popover-section">
          <h3>Semi-Auto Trace (Default Freehand)</h3>
          <ul class="help-popover-list">
            <li><span class="help-key">Left Drag</span><span class="help-desc">Freehand draw along cursor</span></li>
            <li><span class="help-key">Retrace Back</span><span class="help-desc">Slide backward along current stroke to undo tail</span></li>
            <li><span class="help-key">Near / Pass Endpoint</span><span class="help-desc">Click near open endpoint to continue; passing an endpoint while drawing auto-snaps &amp; connects</span></li>
            <li><span class="help-key">Hold <kbd>Shift</kbd></span><span class="help-desc">Straight edge helper (snaps to endpoints); release Shift to lock/connect</span></li>
            <li><span class="help-key"><kbd>Space</kbd></span><span class="help-desc">Close current/open contour with a final straight line</span></li>
            <li><span class="help-key">Hold <kbd>Alt</kbd></span><span class="help-desc">Show contour guide line (PS-style modifier); release Alt to exit (repeatable)</span></li>
            <li><span class="help-key"><kbd>Alt</kbd>+Wheel / Right</span><span class="help-desc">Cycle contour algorithms: Ridge / LiveWire / Magic Wand / SLIC / GrabCut (hover or mid-stroke)</span></li>
            <li><span class="help-key"><kbd>Alt</kbd>+Click / <kbd>Enter</kbd></span><span class="help-desc">Instantly commit full guide line (Alt+Left-click on hover, or Enter mid-stroke; drag to trace along guide)</span></li>
          </ul>
        </div>
        <div class="help-popover-section">
          <h3>Navigation &amp; General</h3>
          <ul class="help-popover-list">
            <li><span class="help-key"><kbd>↑</kbd> / <kbd>↓</kbd></span><span class="help-desc">Switch previous / next item in the left list</span></li>
            <li><span class="help-key"><kbd>Ctrl</kbd>+<kbd>Z</kbd> / <kbd>Y</kbd></span><span class="help-desc">Undo / Redo (trace, eraser, and SAM prompts)</span></li>
            <li><span class="help-key"><kbd>Ctrl</kbd>+<kbd>S</kbd></span><span class="help-desc">Save contour SVG and cutout mask PNG</span></li>
            <li><span class="help-key"><kbd>T</kbd> / <kbd>E</kbd> / <kbd>Ctrl</kbd>+Wheel</span><span class="help-desc">Switch Semi-Auto Trace / Eraser; zoom canvas (25%–1000%, middle-drag to pan)</span></li>
          </ul>
        </div>
      `;
      return;
    }
    popover.innerHTML = `
      <div class="help-popover-title">轮廓抠图操作与快捷键说明</div>
      <div class="help-popover-section">
        <h3>智能点选（SAM 2.1）</h3>
        <ul class="help-popover-list">
          <li><span class="help-key">重选主体</span><span class="help-desc">左键前景(+)、右键背景(−)、拖拽蓝框，累积提示重算完整主体</span></li>
          <li><span class="help-key">增补 / 挖除</span><span class="help-desc">保留现有轮廓：左键点/框漏抠部件并入，右键点多余背景挖除</span></li>
          <li><span class="help-key">清点 / <kbd>Esc</kbd></span><span class="help-desc">仅清空提示点与蓝框（支持撤销）；拖拽蓝框中途按 Esc 取消</span></li>
        </ul>
      </div>
      <div class="help-popover-section">
        <h3>半自动画线（默认自由模式）</h3>
        <ul class="help-popover-list">
          <li><span class="help-key">左键拖动</span><span class="help-desc">默认自由画线，完全跟随鼠标轨迹</span></li>
          <li><span class="help-key">沿线往回滑</span><span class="help-desc">无需按退格键，顺着刚画的线往回走自动撤销尾段</span></li>
          <li><span class="help-key">靠近 / 路过端点</span><span class="help-desc">悬停黄色断点点击可自动续画；画线途中路过端点会自动吸附并连通</span></li>
          <li><span class="help-key">按住 <kbd>Shift</kbd></span><span class="help-desc">直边辅助：锁定起点拉出直线（靠近端点自动吸附），松开 Shift 固定或连通</span></li>
          <li><span class="help-key">自由模式 <kbd>Space</kbd></span><span class="help-desc">最后一段用直线直接闭合当前或未闭合轮廓</span></li>
          <li><span class="help-key">按住 <kbd>Alt</kbd></span><span class="help-desc">显示轮廓引导线并沿边追踪（与 PS 习惯一致），松开 Alt 立即退出，可反复切换</span></li>
          <li><span class="help-key"><kbd>Alt</kbd>+滚轮 / 右键</span><span class="help-desc">循环切换找轮廓算法：脊线追踪 / LiveWire / 颜色魔棒 / SLIC 超像素 / 交互式 GrabCut（悬停或画线中途按住 Alt 均可）</span></li>
          <li><span class="help-key"><kbd>Alt</kbd>+左键单击 / <kbd>Enter</kbd></span><span class="help-desc">瞬时提交整条预览引导线（悬停可直接 Alt+左键单击秒吃，画线中途按 Enter 提交；按住左键拖动仍可沿线描边）</span></li>
        </ul>
      </div>
      <div class="help-popover-section">
        <h3>橡皮、列表与全局快捷键</h3>
        <ul class="help-popover-list">
          <li><span class="help-key">橡皮拖动</span><span class="help-desc">擦断轮廓线并生成黄色端点，可在「参数」调整橡皮大小</span></li>
          <li><span class="help-key"><kbd>↑</kbd> / <kbd>↓</kbd></span><span class="help-desc">上下切换左侧列表帧（自动滚动定位）</span></li>
          <li><span class="help-key"><kbd>Ctrl</kbd>+<kbd>Z</kbd> / <kbd>Y</kbd></span><span class="help-desc">撤销 / 重做（覆盖半自动画线、橡皮、重选主体点位/蓝框与清点）</span></li>
          <li><span class="help-key"><kbd>Ctrl</kbd>+<kbd>S</kbd></span><span class="help-desc">保存当前帧轮廓 SVG 与透明蒙版 PNG</span></li>
          <li><span class="help-key"><kbd>T</kbd> / <kbd>E</kbd> / <kbd>Ctrl</kbd>+滚轮</span><span class="help-desc">切换半自动画线 / 橡皮；缩放画布（25%–1000%，按住鼠标中键可拖动画布）</span></li>
        </ul>
      </div>
    `;
  }

  function ensureContourHelpControls() {
    if (document.querySelector("#contourHelpButton")) {
      return;
    }
    const paramsAnchor = document.querySelector(".params-popover-anchor");
    if (!paramsAnchor) {
      return;
    }
    const anchor = document.createElement("div");
    anchor.className = "help-popover-anchor";

    const btn = document.createElement("button");
    btn.id = "contourHelpButton";
    btn.type = "button";
    btn.className = "button button-secondary help-toggle-button";
    btn.setAttribute("aria-haspopup", "dialog");
    btn.setAttribute("aria-expanded", "false");

    const popover = document.createElement("div");
    popover.id = "contourHelpPopover";
    popover.className = "help-popover";
    popover.setAttribute("role", "dialog");
    popover.hidden = true;

    const syncLabel = () => {
      const isEn = cwLang() === "en";
      btn.textContent = isEn ? "? Help" : "? 说明";
      btn.title = isEn
        ? "Show contour editing shortcuts and usage guide"
        : "查看轮廓抠图操作说明与快捷键";
      popover.setAttribute("aria-label", isEn ? "Contour Help" : "轮廓抠图操作说明");
      renderContourHelpContent(popover);
    };
    syncLabel();

    const setOpen = (open) => {
      popover.hidden = !open;
      btn.classList.toggle("is-active", open);
      btn.setAttribute("aria-expanded", String(open));
      if (open) {
        syncLabel();
      }
    };

    btn.addEventListener("click", (event) => {
      event.stopPropagation();
      setOpen(popover.hidden);
    });
    window.addEventListener("pointerdown", (event) => {
      if (popover.hidden) {
        return;
      }
      const path = typeof event.composedPath === "function" ? event.composedPath() : [];
      if (path.includes(anchor) || anchor.contains(event.target)) {
        return;
      }
      setOpen(false);
    }, true);
    window.addEventListener("keydown", (event) => {
      if (!popover.hidden && event.key === "Escape") {
        setOpen(false);
      }
    });

    anchor.append(btn, popover);
    paramsAnchor.insertAdjacentElement("afterend", anchor);
  }

  bindContourAlgoSettingsControls();
  ensureContourHelpControls();
  updateTraceModeHint();

  restoreWorkbenchControls();
  void refreshAutoCutoutSchemes();

  pollingMappingData();
})();
