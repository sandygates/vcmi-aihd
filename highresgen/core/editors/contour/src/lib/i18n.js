import { ref } from "vue";

const STORAGE_KEY = "aihd.studio.lang.v1";

const MESSAGES = {
  "zh-CN": {
    editHeading: "编辑",
    save: "保存",
    drawToolsAria: "绘制工具",
    traceMode: "画线",
    traceModeTitle: "点击边缘显示引导线，拖动时沿引导线画线",
    eraserMode: "橡皮",
    undo: "撤销",
    undoTitle: "撤销最近一次画线、擦除或节点调整",
    redo: "重做",
    redoTitle: "恢复刚刚撤销的操作",
    autoCutoutLabel: "自动抠图",
    autoCutoutAria: "自动抠图方案",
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
    schemeVlmSelectTitle: "AI 智能优选：Qwen3-VL-8B 自动对比多路抠图结果并择优（Apache-2.0/MIT）",
    schemeVlmSam2: "VLM+SAM2 闭环精抠",
    schemeVlmSam2Title: "VLM+SAM2 闭环：Qwen3-VL-8B 定位 + SAM 2.1 分割 + BiRefNet 细边 + VLM 自检修补（Apache-2.0/MIT）",
    legendGuide: "待确认引导线",
    legendOpen: "未闭合绘制线",
    legendClosed: "闭合绘制线",
    legendPendingNode: "未连接端点",
    legendConnectedNode: "已连接端点",
    displayHeading: "显示",
    previewModeAria: "预览方式",
    viewComposite: "合成图",
    viewCutout: "抠图",
    viewMask: "蒙版",
    canvasZoom: "画布缩放",
    adjustHeading: "调节",
    eraserSize: "橡皮大小",
    snapRadius: "搜索距离",
    snapBias: "贴近原线",
    canvasHeading: "画布",
    referenceAria: "参考图",
    lowRefTitle: "低清图 64 × 64",
    factionBgTitle: "同阵营背景",
    overlayOnMain: "叠加到主图",
    frameSummaryDefault: "第 8 帧",
    contourSummaryDefault: "轮廓节点 0",
    prevFrame: "上一帧",
    nextFrame: "下一帧",
  },
  en: {
    editHeading: "Edit",
    save: "Save",
    drawToolsAria: "Drawing tools",
    traceMode: "Trace",
    traceModeTitle: "Click edge to preview guide line; drag to trace along it",
    eraserMode: "Eraser",
    undo: "Undo",
    undoTitle: "Undo last trace, erase, or node edit",
    redo: "Redo",
    redoTitle: "Redo last undone action",
    autoCutoutLabel: "Auto Cutout",
    autoCutoutAria: "Auto cutout schemes",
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
    schemeVlmSelectTitle: "AI Best Pick: Qwen3-VL-8B compares multiple cutout candidates and selects best (Apache-2.0/MIT)",
    schemeVlmSam2: "VLM+SAM2 Closed-Loop",
    schemeVlmSam2Title: "VLM+SAM2: Qwen3-VL-8B locate + SAM 2.1 segment + BiRefNet refine + VLM self-check (Apache-2.0/MIT)",
    legendGuide: "Guide line",
    legendOpen: "Open stroke",
    legendClosed: "Closed contour",
    legendPendingNode: "Open endpoint",
    legendConnectedNode: "Connected node",
    displayHeading: "Display",
    previewModeAria: "Preview mode",
    viewComposite: "Composite",
    viewCutout: "Cutout",
    viewMask: "Mask",
    canvasZoom: "Canvas Zoom",
    adjustHeading: "Adjust",
    eraserSize: "Eraser size",
    snapRadius: "Snap radius",
    snapBias: "Edge bias",
    canvasHeading: "Canvas",
    referenceAria: "Reference images",
    lowRefTitle: "Low-res 64 × 64",
    factionBgTitle: "Faction Background",
    overlayOnMain: "Overlay on main",
    frameSummaryDefault: "Frame 8",
    contourSummaryDefault: "Contour nodes 0",
    prevFrame: "Previous frame",
    nextFrame: "Next frame",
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
