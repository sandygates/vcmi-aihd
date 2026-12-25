import { ref } from "vue";

const STORAGE_KEY = "aihd.studio.lang.v1";

const MESSAGES = {
  "zh-CN": {
    pageTitle: "前景边界",
    eyebrow: "CUTOUT BOUNDARY",
    statusSaved: "已保存",
    statusSavedAt: "已保存 {time}",
    statusWaiting: "等待保存",
    statusSaving: "保存中",
    statusError: "保存失败",
    statusLoadError: "加载失败",
    configLoading: "配置：加载中",
    configPath: "配置：{path}",
    sourceLabel: "源资源",
    sourceOption: "{resource} · {count} 帧",
    frameLabel: "源帧",
    frameOption: "帧 {index} · {width}×{height}",
    drawModeAria: "绘制类型",
    includeMode: "外轮廓",
    excludeMode: "孔洞",
    finish: "完成",
    cancel: "取消",
    undo: "撤销",
    delete: "删除",
    clear: "清空",
    pathsHeading: "边界路径",
    pathsEmpty: "没有边界路径",
    zoomAria: "画布缩放",
    zoomOut: "缩小",
    zoomFit: "适应",
    zoomIn: "放大",
    overlayToggle: "边界覆盖",
    renderingAria: "预览显示方式",
    renderingPixelated: "源点阵",
    renderingPixelatedTitle: "源点阵显示（邻近采样，保留原始像素点阵）",
    renderingSmooth: "柔和",
    renderingSmoothTitle: "柔和化显示（平滑插值缩放）",
    canvasAria: "抠图边界编辑画布",
    loadingImage: "正在加载高分源图",
    loadImageFailed: "加载高分源图失败",
    imageMeta: "{resource} · 帧 {frame} · {width}×{height}",
    resizeToolPanelAria: "调整工具栏与画布宽度",
    resizeTitle: "拖动调整宽度，双击恢复默认",
  },
  en: {
    pageTitle: "Foreground Boundaries",
    eyebrow: "CUTOUT BOUNDARY",
    statusSaved: "Saved",
    statusSavedAt: "Saved {time}",
    statusWaiting: "Pending save",
    statusSaving: "Saving",
    statusError: "Save failed",
    statusLoadError: "Load failed",
    configLoading: "Config: loading",
    configPath: "Config: {path}",
    sourceLabel: "Source",
    sourceOption: "{resource} · {count} frames",
    frameLabel: "Frame",
    frameOption: "Frame {index} · {width}×{height}",
    drawModeAria: "Draw mode",
    includeMode: "Outer",
    excludeMode: "Hole",
    finish: "Finish",
    cancel: "Cancel",
    undo: "Undo",
    delete: "Delete",
    clear: "Clear",
    pathsHeading: "Boundary Paths",
    pathsEmpty: "No boundary paths",
    zoomAria: "Canvas zoom",
    zoomOut: "Zoom out",
    zoomFit: "Fit",
    zoomIn: "Zoom in",
    overlayToggle: "Boundary overlay",
    renderingAria: "Preview rendering",
    renderingPixelated: "Pixel",
    renderingPixelatedTitle: "Pixelated display (nearest-neighbor, crisp source pixel grid)",
    renderingSmooth: "Smooth",
    renderingSmoothTitle: "Smooth display (interpolated scaling)",
    canvasAria: "Cutout boundary editor canvas",
    loadingImage: "Loading high-res source image",
    loadImageFailed: "Failed to load high-res source image",
    imageMeta: "{resource} · Frame {frame} · {width}×{height}",
    resizeToolPanelAria: "Resize tool panel and canvas width",
    resizeTitle: "Drag to resize width, double-click to reset",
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
