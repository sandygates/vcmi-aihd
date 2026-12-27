import { ref } from "vue";

const STORAGE_KEY = "aihd.studio.lang.v1";

const MESSAGES = {
  "zh-CN": {
    listHeading: "列表",
    workspaceHeading: "轮廓编辑",
    editHeading: "抠图工具",
    save: "保存",
    drawToolsAria: "绘制工具",
    traceMode: "半自动画线",
    traceModeTitle: "默认自由画线（沿原线往回滑撤销，路过端点自动吸附并连通，按空格直线闭合）；靠近断点自动续画；Shift 拉直边；Alt 显引导线（滚轮/右键切换算法，左键单击或 Enter 瞬时提交，拖动沿线描边）",
    eraserMode: "橡皮",
    samPointMode: "智能点选",
    samPointModeTitle: "SAM 2.1 半自动智能点选：左键前景、右键背景、拖拽框选（毫秒级实时更新）",
    samSubModeAria: "点选方式",
    samOpReplace: "重选主体",
    samOpReplaceTitle: "重新点选完整主体：左键加前景点、右键加背景点或拖拽框选",
    samOpPatch: "增补/挖除",
    samOpPatchTitle: "在现有轮廓上微调：左键点部件并入当前轮廓，右键点背景块挖除",
    samClearPoints: "清点",
    samClearPointsTitle: "清空已标记的前景/背景点位与框选",
    samPointHintDefault: "左键前景(+) · 右键背景(−) · 拖拽框选",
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
    schemeBen2: "BEN2",
    schemeBen2Title: "BEN2 抠图：精细背景去除，毛发与边缘表现优秀（MIT）",
    schemeVitMatte: "ViTMatte 细边",
    schemeVitMatteTitle: "ViTMatte 细边：基于当前轮廓（或自动粗抠）生成 Trimap 精修软边与发丝（Apache-2.0）",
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
    displayHeading: "视图显示",
    previewModeAria: "预览方式",
    viewComposite: "原图",
    viewCutout: "抠图",
    viewMask: "蒙版",
    canvasZoom: "缩放",
    canvasZoomTitle: "缩放画布（25%–1000%，支持按住鼠标中键拖动平移）",
    zoomResetTitle: "双击恢复适应窗口",
    zoomFit: "适应窗口",
    zoomFitTitle: "自动缩放画布以适应窗口（最高 1000%）",
    renderingLabel: "显示方式",
    renderingAria: "预览显示方式",
    renderingPixelated: "源点阵",
    renderingPixelatedTitle: "源点阵显示（邻近采样，保留原始像素点阵）",
    renderingSmooth: "柔和",
    renderingSmoothTitle: "柔和化显示（平滑插值缩放）",
    endpointsLabel: "端点",
    endpointsAria: "端点显示开关",
    endpointsShow: "显示",
    endpointsHide: "关闭",
    showEndpointsTitle: "显示轮廓上的未连接/已连接端点标记",
    hideEndpointsTitle: "关闭端点标记以减少遮挡（不影响画线时自动吸附端点）",
    adjustHeading: "工具参数",
    paramsButton: "参数",
    paramsButtonTitle: "展开或收起工具参数（橡皮大小、吸附距离、AI 磁力吸附）",
    eraserSize: "橡皮大小",
    snapRadius: "搜索距离",
    snapBias: "贴近原线",
    aiMagneticSnap: "AI 磁力吸附（语义边缘增强）",
    aiMagneticSnapTitle: "将 BiRefNet / SAM 2.1 语义边界融合进画线磁力吸附，暗边粘连处也能自动贴边走",
    contourAlgoHeading: "找轮廓算法（Alt + 滚轮）",
    ctrlWheelAlgo: "Alt + 滚轮切换找轮廓算法",
    ctrlWheelAlgoTitle: "开启后在半自动画线模式下按住 Alt 滚动滚轮循环切换找轮廓算法（Ctrl + 滚轮始终用于画布缩放）",
    algoRidge: "脊线追踪",
    algoLivewire: "LiveWire 最短路径",
    algoMagicwand: "颜色魔棒",
    algoSuperpixel: "SLIC 超像素",
    algoGrabcut: "交互式 GrabCut",
    algoDragTitle: "拖拽调整滚轮切换顺序",
    algoMoveUp: "上移",
    algoMoveDown: "下移",
    guideNearRadius: "引导线贴近阈值",
    guideNearRadiusTitle: "引导线必须经过光标该像素距离内，否则不显示（防止在远处凭空画出线条）",
    guideLocalRadius: "引导线范围",
    guideLocalRadiusTitle: "限制单次引导线围绕光标的最大延伸半径；拉到最右（全图）可显示完整轮廓",
    magicWandTolerance: "魔棒容差",
    canvasHeading: "画布",
    referenceAria: "参考图",
    lowRefTitle: "低清参考图",
    factionBgTitle: "同阵营背景",
    overlayOnMain: "叠加到主图",
    frameSummaryDefault: "第 8 帧",
    contourSummaryDefault: "轮廓节点 0",
    prevFrame: "上一帧",
    nextFrame: "下一帧",
    resizeSidebarAria: "调整左侧栏与画布区宽度",
    resizeAdjustAria: "调整列表与工具参数高度",
    resizeCanvasLeftAria: "调整画布与低清参考图宽度",
    resizeCanvasRightAria: "调整低清参考图与同阵营背景宽度",
    resizeTitle: "拖动调整尺寸，双击恢复默认",
  },
  en: {
    listHeading: "List",
    workspaceHeading: "Contour Editing",
    editHeading: "Cutout Tools",
    save: "Save",
    drawToolsAria: "Drawing tools",
    traceMode: "Semi-Auto Trace",
    traceModeTitle: "Freehand by default (retrace backward to undo, auto-snaps & connects when passing endpoints, Space to close with straight line); click near open endpoint to continue; Shift for straight edge; Alt for guide (Wheel/Right-click switch algo, Left-click or Enter to commit, drag to trace)",
    eraserMode: "Eraser",
    samPointMode: "Smart Click",
    samPointModeTitle: "SAM 2.1 semi-automatic click segmentation: left-click foreground, right-click background, or drag box",
    samSubModeAria: "Smart click mode",
    samOpReplace: "Select Subject",
    samOpReplaceTitle: "Re-segment whole subject with left-click (+), right-click (-), or drag box",
    samOpPatch: "Add / Erase",
    samOpPatchTitle: "Refine current contour: left-click to union missed parts, right-click to subtract background",
    samClearPoints: "Clear",
    samClearPointsTitle: "Clear all positive/negative points and drag box",
    samPointHintDefault: "Left-click (+) · Right-click (−) · Drag box",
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
    schemeBen2: "BEN2",
    schemeBen2Title: "BEN2: crisp foreground matting with strong hair & fine edge fidelity (MIT)",
    schemeVitMatte: "ViTMatte Edge",
    schemeVitMatteTitle: "ViTMatte: trimap soft-edge / hair refinement from current contour or coarse mask (Apache-2.0)",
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
    displayHeading: "View",
    previewModeAria: "Preview mode",
    viewComposite: "Original",
    viewCutout: "Cutout",
    viewMask: "Mask",
    canvasZoom: "Zoom",
    canvasZoomTitle: "Zoom canvas (25%–1000%, middle-drag to pan)",
    zoomResetTitle: "Double-click to fit canvas to window",
    zoomFit: "Fit",
    zoomFitTitle: "Auto-scale canvas to fit window (up to 1000%)",
    renderingLabel: "Rendering",
    renderingAria: "Preview rendering",
    renderingPixelated: "Pixel",
    renderingPixelatedTitle: "Pixelated display (nearest-neighbor, crisp source pixel grid)",
    renderingSmooth: "Smooth",
    renderingSmoothTitle: "Smooth display (interpolated scaling)",
    endpointsLabel: "Endpoints",
    endpointsAria: "Endpoint marker visibility",
    endpointsShow: "Show",
    endpointsHide: "Hide",
    showEndpointsTitle: "Show open and connected endpoint markers on the contour",
    hideEndpointsTitle: "Hide endpoint markers to reduce visual clutter (does not disable endpoint auto-snapping)",
    adjustHeading: "Tool Settings",
    paramsButton: "Params",
    paramsButtonTitle: "Toggle tool settings (eraser size, snap radius, AI magnetic snap)",
    eraserSize: "Eraser size",
    snapRadius: "Snap radius",
    snapBias: "Edge bias",
    aiMagneticSnap: "AI Magnetic Snap (Semantic Edges)",
    aiMagneticSnapTitle: "Blend BiRefNet / SAM 2.1 semantic boundary strength into trace snapping for dark or low-contrast edges",
    contourAlgoHeading: "Contour Algorithms (Alt + Wheel)",
    ctrlWheelAlgo: "Alt + Wheel switches contour algorithm",
    ctrlWheelAlgoTitle: "When enabled in Semi-Auto Trace mode, Alt + Wheel cycles through enabled contour algorithms (Ctrl + Wheel always zooms canvas)",
    algoRidge: "Ridge Trace",
    algoLivewire: "LiveWire Shortest Path",
    algoMagicwand: "Color Magic Wand",
    algoSuperpixel: "SLIC Superpixel",
    algoGrabcut: "Interactive GrabCut",
    algoDragTitle: "Drag to reorder wheel cycle",
    algoMoveUp: "Move up",
    algoMoveDown: "Move down",
    guideNearRadius: "Guide Near Threshold",
    guideNearRadiusTitle: "Guide line must pass within this distance of the cursor, otherwise hidden",
    guideLocalRadius: "Guide Local Range",
    guideLocalRadiusTitle: "Max distance the guide extends around the cursor; drag to max for full contour",
    magicWandTolerance: "Magic Wand Tolerance",
    canvasHeading: "Canvas",
    referenceAria: "Reference images",
    lowRefTitle: "Low-res Reference",
    factionBgTitle: "Faction Background",
    overlayOnMain: "Overlay on main",
    frameSummaryDefault: "Frame 8",
    contourSummaryDefault: "Contour nodes 0",
    prevFrame: "Previous frame",
    nextFrame: "Next frame",
    resizeSidebarAria: "Resize sidebar and workspace width",
    resizeAdjustAria: "Resize list and tool settings height",
    resizeCanvasLeftAria: "Resize canvas and low-res reference width",
    resizeCanvasRightAria: "Resize low-res reference and faction background width",
    resizeTitle: "Drag to resize, double-click to reset",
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
