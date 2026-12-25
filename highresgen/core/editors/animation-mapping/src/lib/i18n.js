import { ref } from "vue";

const STORAGE_KEY = "aihd.studio.lang.v1";

const MESSAGES = {
  "zh-CN": {
    pageTitle: "动画对帧",
    eyebrow: "FRAME MATCH",
    heading: "动画对帧",
    ruleHint: "先扫描，再拖拽调整；更改即时保存到工程配置",
    statusSaved: "已保存",
    statusSavedAt: "已保存 {time}",
    statusSaving: "正在保存…",
    statusSaveFailed: "文件保存失败",
    statusLoadingImages: "正在加载帧图片…",
    statusImagesFailed: "图片加载失败",
    filePending: "文件：等待自动保存",
    filePath: "文件：{path}",
    creatureLabel: "生物",
    previous: "上一个",
    next: "下一个",
    autoScan: "自动扫描",
    reset: "重置",
    patternAll: "全量规律",
    saveToConfig: "保存到配置",
    renderingAria: "预览显示方式",
    renderingPixelated: "源点阵",
    renderingPixelatedTitle: "源点阵显示（邻近采样，保留原始像素点阵）",
    renderingSmooth: "柔和",
    renderingSmoothTitle: "柔和化显示（平滑插值缩放）",
    mappingSectionHeading: "地图帧与当前映射",
    candidateSectionHeading: "候选战斗帧",
    singleFrameCount: "单帧映射（1 帧）",
    dedupFrameCount: "{count} 个去重帧",
    candidateCount: "{count} 个候选帧",
    emptySummary: "点击“自动扫描”查找高低分辨率动画对应关系。",
    loadingSummary: "正在加载帧图片…",
    loadFailedSummary: "加载失败：{error}",
    flipTag: " · 镜像",
    badgeGroups: "{name} · 共 {count} 组",
    badgeCombatGroup: "{name} · group {group}",
    badgeSingleHint: "单帧映射：点击或拖拽候选帧替换",
    badgeRuleHint: "规则：0→g2#0 · i→g1#i",
    badgePattern: "规律 {sim}% · {delta}",
    badgeFlip: "高分帧水平镜像",
    badgeConfigOnly: "配置映射",
    badgeCheckOk: "自动检查：OK",
    badgeCheckCaution: "自动检查：需关注",
    animationHeading: "动画",
    framesCount: "{count} 帧",
    syncPreview: "同步预览",
    play: "播放",
    pause: "暂停",
    playAria: "播放动画",
    pauseAria: "暂停动画",
    lowResAnimAria: "低分动画",
    highResAnimAria: "高分映射动画",
    noAnimFrames: "无动画帧",
    unmapped: "未映射",
    unmappedSlot: "原图 / 未映射",
    mapFrameTitle: "地图 #{frame}",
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
    ruleHint: "Scan first, then drag to adjust; changes save immediately to project config",
    statusSaved: "Saved",
    statusSavedAt: "Saved {time}",
    statusSaving: "Saving...",
    statusSaveFailed: "File save failed",
    statusLoadingImages: "Loading frame images...",
    statusImagesFailed: "Image load failed",
    filePending: "File: waiting for autosave",
    filePath: "File: {path}",
    creatureLabel: "Creature",
    previous: "Prev",
    next: "Next",
    autoScan: "Auto-scan",
    reset: "Reset",
    patternAll: "Apply pattern",
    saveToConfig: "Save to config",
    renderingAria: "Preview rendering",
    renderingPixelated: "Pixel",
    renderingPixelatedTitle: "Pixelated display (nearest-neighbor, crisp source pixel grid)",
    renderingSmooth: "Smooth",
    renderingSmoothTitle: "Smooth display (interpolated scaling)",
    mappingSectionHeading: "Map Frames & Current Mapping",
    candidateSectionHeading: "Candidate Combat Frames",
    singleFrameCount: "Single frame (1 frame)",
    dedupFrameCount: "{count} unique frames",
    candidateCount: "{count} candidate frames",
    emptySummary: "Click \"Auto-scan\" to match low-res and high-res animation frames.",
    loadingSummary: "Loading frame images...",
    loadFailedSummary: "Load failed: {error}",
    flipTag: " · Flip",
    badgeGroups: "{name} · {count} groups",
    badgeCombatGroup: "{name} · group {group}",
    badgeSingleHint: "Single frame: click or drag a candidate frame to replace",
    badgeRuleHint: "Rule: 0→g2#0 · i→g1#i",
    badgePattern: "Pattern {sim}% · {delta}",
    badgeFlip: "High-res horizontally flipped",
    badgeConfigOnly: "Config mapping",
    badgeCheckOk: "Auto-check: OK",
    badgeCheckCaution: "Auto-check: Review",
    animationHeading: "Animation",
    framesCount: "{count} frames",
    syncPreview: "Sync preview",
    play: "Play",
    pause: "Pause",
    playAria: "Play animation",
    pauseAria: "Pause animation",
    lowResAnimAria: "Low-res animation",
    highResAnimAria: "High-res mapped animation",
    noAnimFrames: "No frames",
    unmapped: "Unmapped",
    unmappedSlot: "Original / Unmapped",
    mapFrameTitle: "Map #{frame}",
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
