import { ref } from "vue";

const STORAGE_KEY = "aihd.studio.lang.v1";

const MESSAGES = {
  "zh-CN": {
    pageTitle: "选帧匹配",
    eyebrow: "FRAME MATCH",
    heading: "选帧匹配",
    listHeading: "列表",
    editorHeading: "编辑",
    searchPlaceholder: "搜索名称或文件",
    emptyList: "没有匹配项",
    resizeSidebarAria: "调整列表与编辑区宽度",
    resizeTitle: "拖动调整宽度，双击恢复默认",
    applyGroupLabel: "整组填入",
    zoomLabel: "缩放",
    zoomTitle: "缩放编辑区图片与卡片大小",
    intervalLabel: "间隔",
    intervalTitle: "动画帧间隔（毫秒）",
    fpsLabel: "FPS",
    fpsTitle: "动画播放帧率（每秒帧数）",
    playAllTitle: "整体播放所有动画",
    pauseAllTitle: "整体暂停所有动画",
    dedupeLabel: "去重",
    dedupeTitle: "合并相同画面的重复帧；取消勾选可展开全部原始帧",
    ruleHint: "拖拽或点击候选帧完成匹配",
    statusSaved: "已保存",
    statusSavedAt: "已保存 {time}",
    statusSaving: "保存中…",
    statusSaveFailed: "保存失败",
    statusLoadingImages: "加载帧图片…",
    statusImagesFailed: "图片加载失败",
    filePending: "等待自动保存",
    filePath: "保存路径：{path}",
    creatureLabel: "生物",
    previous: "上一个",
    next: "下一个",
    autoScan: "自动扫描",
    reset: "重置",
    patternAll: "全量规律",
    saveToConfig: "保存",
    renderingAria: "预览显示方式",
    renderingPixelated: "源点阵",
    renderingPixelatedTitle: "源点阵显示（邻近采样，保留原始像素点阵）",
    renderingSmooth: "柔和",
    renderingSmoothTitle: "柔和化显示（平滑插值缩放）",
    mappingSectionHeading: "目标帧匹配",
    candidateSectionHeading: "候选源帧",
    targetScaleBadge: "相对目标 {ratio}×",
    targetScaleTitle: "候选源帧有效尺寸约 {srcW}×{srcH} px，目标图约 {tgtW}×{tgtH} px（线性倍率 {ratio}×，宽 {wRatio}× / 高 {hRatio}×）",
    singleFrameCount: "单帧（1 帧）",
    dedupFrameCount: "{count} 帧",
    candidateCount: "{count} 候选帧",
    emptySummary: "点击左侧「自动扫描」载入动画帧。",
    loadingSummary: "正在加载帧图片…",
    loadFailedSummary: "加载失败：{error}",
    flipTag: " · 镜像",
    badgeGroups: "{name} ({count} 组)",
    badgeCombatGroup: "{name} · g{group}",
    badgeSingleHint: "单帧模式",
    badgeRuleHint: "",
    badgePattern: "规律 {sim}% ({delta})",
    badgeFlip: "镜像",
    badgeConfigOnly: "配置",
    badgeCheckOk: "OK",
    badgeCheckCaution: "需关注",
    animationHeading: "动画",
    framesCount: "{count} 帧",
    syncPreview: "同步预览",
    play: "播放",
    pause: "暂停",
    playAria: "播放动画",
    pauseAria: "暂停动画",
    lowResAnimAria: "低分动画",
    highResAnimAria: "高分匹配动画",
    noAnimFrames: "无动画帧",
    unmapped: "未匹配",
    unmappedSlot: "原图 / 未匹配",
    mapFrameTitle: "目标 #{frame}",
    modifiedBadge: "已修改",
    pinGroup: "置顶 group {group}",
    unpinGroup: "取消置顶 group {group}",
    toastPinned: "已置顶 group {group}",
    toastUnpinned: "已取消置顶 group {group}",
    applyGroupTitle: "从映射区右侧开始，将 group {group} 的帧依次填入第二排",
    toastGroupApplied: "已将 group {group} 的 {count} 帧右对齐填入映射区第二排",
    toastPicked: "已选择 g{group} · #{frame}",
    toastDropHint: "请拖到地图帧的映射框",
    toastMapped: "地图 #{mapFrame} → g{group} · #{frame}",
    toastSavedNext: "已保存，已切换到下一个",
    toastSavedPrev: "已保存，正在查看上一个",
    toastPatternApplied: "已写入 {creatures} 个生物 · {frames} 帧{unmapped}",
    toastPatternUnmapped: "，{count} 帧无对应",
    toastSavingCount: "正在保存 {count} 个生物映射",
    toastSavedConfig: "已保存到配置",
    toastSaveError: "保存失败：{error}",
    toastResetDone: "当前生物映射已重置",
    toastRefreshFailed: "刷新映射失败：{error}",
    toastLoadingBg: "正在后台加载高低分辨率帧图片",
    toastImagesLoaded: "图片加载完成：{count} 个资源",
    toastImagesError: "图片加载失败：{error}",
    errNoPairedAnim: "该动画没有完成了初步 DEF 配对的映射。",
    errMissingSingleDef: "找不到该单帧映射对应的目标或源 DEF 文件。",
    errMissingPairDef: "找不到 1:1 DEF 配对对应的动画文件。",
    errScanDataRead: "扫描数据读取失败：{status}",
    errMappingConfigRead: "映射配置读取失败：{status}",
  },
  en: {
    pageTitle: "Frame Match",
    eyebrow: "FRAME MATCH",
    heading: "Frame Match",
    listHeading: "List",
    editorHeading: "Edit",
    searchPlaceholder: "Search name or file",
    emptyList: "No matching items",
    resizeSidebarAria: "Resize list and editor width",
    resizeTitle: "Drag to resize, double-click to reset",
    applyGroupLabel: "Fill group",
    zoomLabel: "Zoom",
    zoomTitle: "Zoom editor sprites and cards",
    intervalLabel: "Interval",
    intervalTitle: "Animation frame interval (ms)",
    fpsLabel: "FPS",
    fpsTitle: "Animation playback rate (frames per second)",
    playAllTitle: "Play all animations",
    pauseAllTitle: "Pause all animations",
    dedupeLabel: "Dedupe",
    dedupeTitle: "Merge identical frames; uncheck to show all raw frames",
    ruleHint: "Drag or click a candidate frame to match",
    statusSaved: "Saved",
    statusSavedAt: "Saved {time}",
    statusSaving: "Saving...",
    statusSaveFailed: "Save failed",
    statusLoadingImages: "Loading frames...",
    statusImagesFailed: "Image load failed",
    filePending: "Waiting for autosave",
    filePath: "Save path: {path}",
    creatureLabel: "Creature",
    previous: "Prev",
    next: "Next",
    autoScan: "Auto-scan",
    reset: "Reset",
    patternAll: "Apply pattern",
    saveToConfig: "Save",
    renderingAria: "Preview rendering",
    renderingPixelated: "Pixel",
    renderingPixelatedTitle: "Pixelated display (nearest-neighbor, crisp source pixel grid)",
    renderingSmooth: "Smooth",
    renderingSmoothTitle: "Smooth display (interpolated scaling)",
    mappingSectionHeading: "Target Frames & Matches",
    candidateSectionHeading: "Candidate Source Frames",
    targetScaleBadge: "{ratio}× target",
    targetScaleTitle: "Candidate foreground ~{srcW}×{srcH} px vs target ~{tgtW}×{tgtH} px (linear {ratio}×, W {wRatio}× / H {hRatio}×)",
    singleFrameCount: "Single (1 frame)",
    dedupFrameCount: "{count} frames",
    candidateCount: "{count} candidates",
    emptySummary: "Click \"Auto-scan\" on the left to load frames.",
    loadingSummary: "Loading frame images...",
    loadFailedSummary: "Load failed: {error}",
    flipTag: " · Flip",
    badgeGroups: "{name} ({count} groups)",
    badgeCombatGroup: "{name} · g{group}",
    badgeSingleHint: "Single frame",
    badgeRuleHint: "",
    badgePattern: "Pattern {sim}% ({delta})",
    badgeFlip: "Flip",
    badgeConfigOnly: "Config",
    badgeCheckOk: "OK",
    badgeCheckCaution: "Review",
    animationHeading: "Animation",
    framesCount: "{count} frames",
    syncPreview: "Sync preview",
    play: "Play",
    pause: "Pause",
    playAria: "Play animation",
    pauseAria: "Pause animation",
    lowResAnimAria: "Low-res animation",
    highResAnimAria: "High-res matched animation",
    noAnimFrames: "No frames",
    unmapped: "Unmatched",
    unmappedSlot: "Original / Unmatched",
    mapFrameTitle: "Target #{frame}",
    modifiedBadge: "Modified",
    pinGroup: "Pin group {group}",
    unpinGroup: "Unpin group {group}",
    toastPinned: "Pinned group {group}",
    toastUnpinned: "Unpinned group {group}",
    applyGroupTitle: "Fill second row from right with frames from group {group}",
    toastGroupApplied: "Filled {count} frames from group {group} (right-aligned)",
    toastPicked: "Selected g{group} · #{frame}",
    toastDropHint: "Drop onto a map frame slot",
    toastMapped: "Map #{mapFrame} → g{group} · #{frame}",
    toastSavedNext: "Saved, switched to next",
    toastSavedPrev: "Saved, switched to previous",
    toastPatternApplied: "Applied to {creatures} creatures · {frames} frames{unmapped}",
    toastPatternUnmapped: ", {count} unmapped",
    toastSavingCount: "Saving mappings for {count} creatures",
    toastSavedConfig: "Saved to config",
    toastSaveError: "Save failed: {error}",
    toastResetDone: "Reset mappings for current creature",
    toastRefreshFailed: "Refresh failed: {error}",
    toastLoadingBg: "Loading low-res and high-res frame images in background",
    toastImagesLoaded: "Images loaded: {count} resources",
    toastImagesError: "Image load failed: {error}",
    errNoPairedAnim: "No initial DEF pairing exists for this animation.",
    errMissingSingleDef: "Target or source DEF file for this single-frame mapping was not found.",
    errMissingPairDef: "Animation files for this 1:1 DEF pairing were not found.",
    errScanDataRead: "Failed to read scan data: {status}",
    errMappingConfigRead: "Failed to read mapping config: {status}",
  },
};

function normalizeLang(raw) {
  const s = String(raw || "").trim().toLowerCase();
  if (s === "en" || s.startsWith("en-") || s === "english") return "en";
  if (s === "zh" || s.startsWith("zh-") || s === "chinese") return "zh-CN";
  return "";
}

function detectInitialLang() {
  if (typeof window !== "undefined") {
    const shellLang = normalizeLang(window.VcmiHighresI18n?.getLang?.());
    if (shellLang) return shellLang;
    const urlLang = normalizeLang(new URLSearchParams(window.location.search).get("lang"));
    if (urlLang) return urlLang;
    try {
      const stored = normalizeLang(localStorage.getItem(STORAGE_KEY));
      if (stored) return stored;
    } catch {
      // ignore
    }
    const nav = normalizeLang(navigator.language);
    if (nav) return nav;
  }
  return "zh-CN";
}

export const currentLang = ref(detectInitialLang());

if (typeof window !== "undefined" && window.VcmiHighresI18n?.onChange) {
  window.VcmiHighresI18n.onChange((lang) => {
    const normalized = normalizeLang(lang);
    if (normalized) {
      currentLang.value = normalized;
    }
  });
}

export function t(key, vars = null) {
  const lang = currentLang.value;
  let template = MESSAGES[lang]?.[key] ?? MESSAGES["zh-CN"]?.[key] ?? key;
  if (vars && typeof vars === "object") {
    for (const [k, v] of Object.entries(vars)) {
      template = template.replaceAll(`{${k}}`, String(v ?? ""));
    }
  }
  return template;
}
