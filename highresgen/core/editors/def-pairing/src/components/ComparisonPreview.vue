<script setup>
import {
  computed,
  nextTick,
  onBeforeUnmount,
  onMounted,
  ref,
  watch,
} from "vue";
import {
  ChevronDown,
  ChevronUp,
  ClipboardPaste,
  Copy,
  Eye,
  Flag,
  FlipHorizontal2,
  Frame,
  Layers,
  LocateFixed,
  Maximize2,
  RotateCcw,
  Scissors,
  Sun,
} from "@lucide/vue";
import CompositePlacementsEditor from "./CompositePlacementsEditor.vue";
import {
  formatHeadingItemLabel,
  useDefPairingApi,
} from "../lib/api";
import { t } from "../lib/i18n.js";
import {
  isSmoothPreviewRendering,
  previewCssImageRendering,
  previewRendering,
  setPreviewRendering,
} from "../lib/previewRendering.js";

const api = useDefPairingApi();

const props = defineProps({
  leftItem: {
    type: Object,
    default: null,
  },
  rightItem: {
    type: Object,
    default: null,
  },
  pair: {
    type: Object,
    default: null,
  },
  externalPair: {
    type: Object,
    default: null,
  },
  allPairs: {
    type: Map,
    default: () => new Map(),
  },
  documentProcess: {
    type: Object,
    default: () => ({}),
  },
  leftFrame: {
    type: Number,
    default: 0,
  },
  rightFrame: {
    type: Number,
    default: 0,
  },
  cacheKey: {
    type: Number,
    default: 0,
  },
  copiedConfig: {
    type: Object,
    default: null,
  },
  guardUnsaved: {
    type: Function,
    default: null,
  },
  multiSelectCount: {
    type: Number,
    default: 0,
  },
});

const isMultiSelect = computed(() => props.multiSelectCount > 1);

const emit = defineEmits([
  "cutout-mode",
  "update-process",
  "copy-config",
  "paste-config",
  "open-external-mapping",
]);

function buildSelectedCompareLabel({ fullPath = false } = {}) {
  const leftText = formatHeadingItemLabel(props.leftItem, props.leftFrame, {
    fullPath,
  });
  const rightText = formatHeadingItemLabel(props.rightItem, props.rightFrame, {
    fullPath,
  });
  if (leftText && rightText) return `${leftText} → ${rightText}`;
  return leftText || rightText;
}

const selectedCompareLabel = computed(() => {
  return buildSelectedCompareLabel({ fullPath: false });
});

const selectedCompareTitle = computed(() => {
  return buildSelectedCompareLabel({ fullPath: true });
});

const PREVIEW_PREFS_STORAGE_KEY = "defPairing.previewPrefs.v1";
const VALID_COMPARE_MODES = new Set(["side", "overlay", "diff"]);
const VALID_TARGET_HD_MODES = new Set(["original", "split", "hd", "side-by-side"]);
const TARGET_HD_SIDE_GAP = 8;
const PLACEMENT_MOVE_SCALE = 2;
const MAX_EDITOR_CANVAS_DIM = 2048;

const mode = ref("side");
const leftImage = ref(null);
const rightImage = ref(null);
const leftHdImage = ref(null);
const targetWellsContainer = ref(null);
const targetWellsWidth = ref(0);
const leftWell = ref(null);
const rightWell = ref(null);
const leftWellSize = ref({ width: 0, height: 0 });
const rightWellSize = ref({ width: 0, height: 0 });
const targetPreviewBox = ref(null);
const diffCanvas = ref(null);
const cropOverlayCanvas = ref(null);
const compositePreviewCanvas = ref(null);
const sourceFit = ref("original");
const previousSourceFit = ref("original");
const unpairedSourceFit = ref("original");
const manualEnteredByUser = ref(false);
const zoom = ref(100);
const fitToView = ref(true);
const showCutout = ref(false);
const showEdges = ref(false);
const targetHdMode = ref("split");
const targetSplitPercent = ref(50);
const draggingTargetSplit = ref(false);
const preferredShowCutout = ref(false);
const preferredShowEdges = ref(false);
const leftHdInfo = ref({ available: false, scale: 0, scales: [], updatedAt: 0 });
const leftHdNaturalSize = ref({ width: 0, height: 0 });
const rightHdInfo = ref({ available: false, scale: 0, scales: [], updatedAt: 0 });
const leftEditorPreviewMeta = ref({ isHd: false, scale: 0, canvasWidth: 0, canvasHeight: 0 });
let hdFetchToken = 0;
let rightHdFetchToken = 0;
let targetSplitDragState = null;
let previewPrefsHydrated = false;
const draftCrop = ref(null);
const draftDirty = ref(false);
const lockCropAspect = ref(true);
const showTargetResultOverlay = ref(true);
const targetResultOverlayOpacity = ref(100);
const targetNaturalSize = ref({ width: 0, height: 0 });
const sourceNaturalSize = ref({ width: 0, height: 0 });
const sourceTrimBounds = ref(null);
const detectedTargetBlackBorder = ref(null);
const leftPan = ref({ x: 0, y: 0 });
const rightPan = ref({ x: 0, y: 0 });
const overlayPan = ref({ x: 0, y: 0 });
const panningSide = ref("");
const draggingCrop = ref(false);
const cropDragViewLock = ref(null);
const showCompositeEditor = ref(false);
const compositeManuallyClosed = ref(false);
const showCompositeOverlay = ref(true);
const showCompositeBoxes = ref(true);
const compositeOverlayOpacity = ref(85);
const draftCompositeBackground = ref("");
const draftPlacements = ref([]);
const compositeDirty = ref(false);
const selectedPlacementIndex = ref(0);
const draggingPlacement = ref(false);
let panState = null;
let cropDragState = null;
let placementDragState = null;
let compositeCutoutImage = null;
let compositeCutoutUrl = "";
let compositeMaskImage = null;
let compositeMaskUrl = "";
let rightHdImageObj = null;
let rightHdImageUrl = "";
let compositeHdCutoutCanvas = null;
let compositeHdCutoutKey = "";
let wellResizeObserver = null;
let trimBoundsRequestId = 0;

const DEFAULT_TRIM_THRESHOLD = 16;

const sourceFitModes = [
  {
    value: "original",
    labelKey: "fitOriginal",
    titleKey: "fitOriginalTitle",
  },
  {
    value: "contain",
    labelKey: "fitAspect",
    titleKey: "fitAspectTitle",
  },
  {
    value: "width-fit",
    labelKey: "fitWidth",
    titleKey: "fitWidthTitle",
  },
  {
    value: "fill",
    labelKey: "fitStretch",
    titleKey: "fitStretchTitle",
  },
  {
    value: "trim-fit",
    labelKey: "fitTrim",
    titleKey: "fitTrimTitle",
  },
  {
    value: "cover",
    labelKey: "fitCover",
    titleKey: "fitCoverTitle",
  },
  {
    value: "manual",
    labelKey: "fitManual",
    titleKey: "fitManualTitle",
  },
];

const PROCESS_FIT_BY_MODE = {
  contain: "ASPECT_FIT",
  "width-fit": "WIDTH_FIT",
  fill: "STRETCH",
  "trim-fit": "ASPECT_FIT",
  cover: "COVER",
};

const cutoutModes = [
  { value: "none", labelKey: "cutoutNone", titleKey: "cutoutNoneTitle" },
  { value: "manual", labelKey: "cutoutManual", titleKey: "cutoutManualTitle" },
];

const externalMappingNames = computed(() => {
  if (!props.externalPair) {
    return "";
  }
  if (Array.isArray(props.externalPair.mappingNames) && props.externalPair.mappingNames.length) {
    return props.externalPair.mappingNames.join(", ");
  }
  return String(props.externalPair.mappingName || t("otherMapping"));
});

const builtinAlgorithm = computed(() => {
  const documentAlgorithm = String(props.documentProcess?.algorithm || "").trim();
  if (documentAlgorithm.startsWith("special.")) {
    return documentAlgorithm;
  }
  const pairAlgorithm = String(props.pair?.process?.algorithm || "").trim();
  if (pairAlgorithm.startsWith("special.")) {
    return pairAlgorithm;
  }
  return "";
});

const visibleCutoutModes = computed(() => {
  const modes = cutoutModes.map((item) => ({
    value: item.value,
    label: t(item.labelKey),
    title: t(item.titleKey),
  }));
  if (builtinAlgorithm.value) {
    modes.push({
      value: "builtin",
      label: t("cutoutBuiltinLabel"),
      title: t("cutoutBuiltinTitle", { algorithm: builtinAlgorithm.value }),
    });
  }
  return modes;
});

const activeCutoutMode = computed(() => {
  if (!props.pair) {
    return "none";
  }
  const mode = String(props.pair.cutoutMode || "").toLowerCase();
  if (mode === "auto") {
    return "manual";
  }
  if (mode === "builtin" || mode === "manual" || mode === "none") {
    return mode;
  }
  const algorithm = String(props.pair.process?.algorithm || "").trim();
  return algorithm.startsWith("special.") ? "builtin" : "none";
});

const isAspectFitCrop = computed(() => {
  const explicitFit = String(
    props.pair?.process?.fit || props.documentProcess?.fit || ""
  )
    .trim()
    .toUpperCase()
    .replaceAll("-", "_")
    .replaceAll(" ", "_");
  if (explicitFit === "ASPECT_FIT" || explicitFit === "CONTAIN") {
    return true;
  }
  return !explicitFit && Boolean(savedBackground.value);
});

function shortResourceBackgroundLabel(ref) {
  const text = String(ref || "").trim();
  if (!text) return "";
  return text.includes("|") ? text.slice(text.lastIndexOf("|") + 1) : text;
}

const savedBackground = computed(() => {
  if (!props.pair) {
    return "";
  }
  const proc = props.pair.process || {};
  if (Object.prototype.hasOwnProperty.call(proc, "background")) {
    return String(proc.background || "").trim();
  }
  return String(props.documentProcess?.background || "").trim();
});

const savedResourceBackground = computed(() => {
  const bg = savedBackground.value;
  const lower = bg.toLowerCase();
  return bg && lower !== "clean-target" && lower !== "target" ? bg : "";
});

const documentResourceBackground = computed(() => {
  const bg = String(props.documentProcess?.background || "").trim();
  const lower = bg.toLowerCase();
  return bg && lower !== "clean-target" && lower !== "target" ? bg : "";
});

const resourceBgPreviewSrc = computed(() => {
  return savedResourceBackground.value
    ? api.resourceRefImageUrl(savedResourceBackground.value)
    : "";
});

let resourceBgLoadedUrl = "";
let resourceBgImageObj = null;
const cleanBgPreviewCache = new Map();
let cleanBgActiveKey = "";
let cleanBgImageObj = null;
let cleanBgFetchToken = 0;

function ensureLoadedCleanBgImage() {
  if (!previewLeft.value) {
    cleanBgActiveKey = "";
    cleanBgImageObj = null;
    return null;
  }
  const leftId = previewLeft.value.id;
  const leftFrame = displayLeftFrame.value;
  const key = `${leftId}:${leftFrame}:${props.cacheKey}`;
  if (key === cleanBgActiveKey && cleanBgImageObj?.complete && cleanBgImageObj.naturalWidth) {
    return cleanBgImageObj;
  }
  const cached = cleanBgPreviewCache.get(key);
  if (cached?.image?.complete && cached.image.naturalWidth) {
    cleanBgActiveKey = key;
    cleanBgImageObj = cached.image;
    return cached.image;
  }
  if (key === cleanBgActiveKey && cached?.loading) {
    return null;
  }
  cleanBgActiveKey = key;
  cleanBgImageObj = null;
  const token = ++cleanBgFetchToken;
  const entry = { loading: true, image: null, dataUrl: "" };
  if (cleanBgPreviewCache.size >= 64) {
    const oldestKey = cleanBgPreviewCache.keys().next().value;
    if (oldestKey !== undefined) {
      cleanBgPreviewCache.delete(oldestKey);
    }
  }
  cleanBgPreviewCache.set(key, entry);
  void api.request("api/clean-background-preview", {
    method: "POST",
    body: JSON.stringify({ leftId, leftFrame }),
  }).then((payload) => {
    if (token !== cleanBgFetchToken || cleanBgActiveKey !== key) {
      return;
    }
    const dataUrl = String(payload?.cleanBackgroundDataUrl || "");
    if (!dataUrl) {
      entry.loading = false;
      return;
    }
    entry.dataUrl = dataUrl;
    const img = new Image();
    img.onload = () => {
      entry.loading = false;
      entry.image = img;
      if (cleanBgActiveKey === key) {
        cleanBgImageObj = img;
        void nextTick(() => {
          updateCompositePreviewCanvas();
          updateCropPreviewCanvas();
          updateDiff();
        });
      }
    };
    img.onerror = () => {
      entry.loading = false;
    };
    img.src = dataUrl;
  }).catch(() => {
    entry.loading = false;
  });
  return null;
}

function ensureLoadedResourceBgImage(ref = savedResourceBackground.value) {
  const raw = String(ref || "").trim();
  const lower = raw.toLowerCase();
  if (!raw) {
    resourceBgLoadedUrl = "";
    resourceBgImageObj = null;
    return null;
  }
  if (lower === "clean-target" || lower === "target") {
    return ensureLoadedCleanBgImage();
  }
  const url = api.resourceRefImageUrl(raw);
  if (!url) {
    return null;
  }
  if (url !== resourceBgLoadedUrl) {
    resourceBgLoadedUrl = url;
    resourceBgImageObj = null;
    const img = new Image();
    img.onload = () => {
      if (resourceBgLoadedUrl === url) {
        resourceBgImageObj = img;
        void nextTick(() => {
          updateCropPreviewCanvas();
          updateCompositePreviewCanvas();
          updateDiff();
        });
      }
    };
    img.src = url;
  }
  return resourceBgImageObj?.complete && resourceBgImageObj.naturalWidth
    ? resourceBgImageObj
    : null;
}

function drawImageCover(ctx, image, dx, dy, dw, dh) {
  const iw = image?.naturalWidth || image?.width || 0;
  const ih = image?.naturalHeight || image?.height || 0;
  if (!iw || !ih || dw <= 0 || dh <= 0) {
    return;
  }
  const srcAspect = iw / ih;
  const dstAspect = dw / dh;
  let sx = 0;
  let sy = 0;
  let sw = iw;
  let sh = ih;
  if (srcAspect > dstAspect) {
    sw = ih * dstAspect;
    sx = (iw - sw) / 2;
  } else if (srcAspect < dstAspect) {
    sh = iw / dstAspect;
    sy = (ih - sh) / 2;
  }
  ctx.drawImage(image, sx, sy, sw, sh, dx, dy, dw, dh);
}

function stripH3ShadowOnCanvas(canvas) {
  const ctx = canvas.getContext("2d", { willReadFrequently: true });
  if (!ctx) return;
  const imgData = ctx.getImageData(0, 0, canvas.width, canvas.height);
  const d = imgData.data;
  let changed = false;
  for (let i = 0; i < d.length; i += 4) {
    const a = d[i + 3];
    if (a > 0 && a <= 160 && d[i] <= 16 && d[i + 1] <= 16 && d[i + 2] <= 16) {
      d[i] = 0;
      d[i + 1] = 0;
      d[i + 2] = 0;
      d[i + 3] = 0;
      changed = true;
    }
  }
  if (changed) {
    ctx.putImageData(imgData, 0, 0);
  }
}

const sourceResourceBgStyle = computed(() => {
  if (!resourceBgPreviewSrc.value) {
    return {};
  }
  if (showInteractiveCropBox.value && activeCrop.value) {
    return interactiveCropBoxStyle.value;
  }
  if (showCoverCrop.value && !showInteractiveCropBox.value) {
    const style = cropWindowStyle.value;
    return {
      ...style,
      left: style.left || "50%",
      top: style.top || "50%",
      transform: "translate(-50%, -50%)",
    };
  }
  return {};
});

function onBackgroundSelectChange(event) {
  if (!props.pair) {
    return;
  }
  const value = String(event?.target?.value ?? "");
  if (value === "__custom__") {
    const initial = savedResourceBackground.value || documentResourceBackground.value || "DATA/H3SPRITE.LOD|SECSK82.DEF:0:0";
    const entered = window.prompt(t("bgCustomPrompt"), initial);
    if (entered === null) {
      event.target.value = savedBackground.value;
      return;
    }
    const clean = String(entered).trim();
    emit("update-process", {
      background: clean,
      toastMessage: clean
        ? t("toastBgUpdated", { label: shortResourceBackgroundLabel(clean) })
        : t("toastBgCleared"),
    });
    return;
  }
  const clean = value.trim();
  const label = clean === "clean-target"
    ? t("compositeBgPart")
    : shortResourceBackgroundLabel(clean);
  emit("update-process", {
    background: clean,
    toastMessage: clean
      ? t("toastBgUpdated", { label })
      : t("toastBgCleared"),
  });
}

const FLAGPORT_DEFAULTS = {
  removeFlag: true,
  removeShadow: true,
  fillHoles: true,
  colorCorrectFill: true,
  placementMode: "auto",
  shrinkThreshold: 0.82,
  offsetX: 0,
  offsetY: 0,
  restoreAlpha: true,
};

const isFlagPort = computed(() => {
  if (!props.pair) {
    return false;
  }
  const pairAlgo = String(props.pair?.process?.algorithm || "").trim();
  if (pairAlgo) {
    return pairAlgo === "special.flagport";
  }
  return String(props.documentProcess?.algorithm || "").trim() === "special.flagport";
});

const savedFlagPortOptions = computed(() => {
  const normalize = (raw, base) => {
    const out = { ...base };
    if (!raw || typeof raw !== "object") return out;
    for (const key of ["removeFlag", "removeShadow", "fillHoles", "colorCorrectFill", "restoreAlpha"]) {
      if (typeof raw[key] === "boolean") out[key] = raw[key];
    }
    if (typeof raw.placementMode === "string") {
      const m = raw.placementMode.trim().toLowerCase();
      if (["auto", "iou", "bounds"].includes(m)) out.placementMode = m;
    }
    if (Number.isFinite(Number(raw.shrinkThreshold))) {
      out.shrinkThreshold = Math.round(Math.min(2, Math.max(0.1, Number(raw.shrinkThreshold))) * 100) / 100;
    }
    if (Number.isFinite(Number(raw.offsetX))) {
      out.offsetX = Math.min(256, Math.max(-256, Math.round(Number(raw.offsetX))));
    }
    if (Number.isFinite(Number(raw.offsetY))) {
      out.offsetY = Math.min(256, Math.max(-256, Math.round(Number(raw.offsetY))));
    }
    return out;
  };
  const docOpts = normalize(props.documentProcess?.flagport, FLAGPORT_DEFAULTS);
  return normalize(props.pair?.process?.flagport, docOpts);
});

const flagPortOptionsModified = computed(() => {
  const opts = savedFlagPortOptions.value;
  return Object.keys(FLAGPORT_DEFAULTS).some((key) => opts[key] !== FLAGPORT_DEFAULTS[key]);
});

const flagPortPlacementOptions = computed(() => [
  { value: "auto", label: t("flagportPlacementAuto"), title: t("flagportPlacementAutoTitle") },
  { value: "iou", label: t("flagportPlacementIou"), title: t("flagportPlacementIouTitle") },
  { value: "bounds", label: t("flagportPlacementBounds"), title: t("flagportPlacementBoundsTitle") },
]);

const showFlagPortPanel = ref(true);
const showFlagPortMask = ref(true);
const showFlagPortGuideAlign = ref(true);
const flagPortLoading = ref(false);
const flagPortPreview = ref(null);
const flagPortAlignDrag = ref(null);
const flagPortPreviewCache = new Map();
let flagPortFetchToken = 0;
let flagPortDebounceTimer = null;

function flagPortCacheKey(leftId, leftFrame, rightId, rightFrame, options, cacheRev) {
  return `${leftId}:${leftFrame}:${rightId}:${rightFrame}:${cacheRev}:${JSON.stringify(options)}`;
}

async function fetchFlagPortPreviewNow() {
  if (!isFlagPort.value || !previewLeft.value || !previewRight.value) {
    flagPortPreview.value = null;
    flagPortLoading.value = false;
    return;
  }
  const leftId = previewLeft.value.id;
  const leftFrame = displayLeftFrame.value;
  const rightId = previewRight.value.id;
  const rightFrame = displayRightFrame.value;
  const options = { ...savedFlagPortOptions.value };
  const key = flagPortCacheKey(leftId, leftFrame, rightId, rightFrame, options, props.cacheKey);
  const cached = flagPortPreviewCache.get(key);
  if (cached) {
    flagPortPreview.value = cached;
    flagPortLoading.value = false;
    return;
  }
  const token = ++flagPortFetchToken;
  flagPortLoading.value = true;
  try {
    const payload = await api.request("api/flagport-preview", {
      method: "POST",
      body: JSON.stringify({
        leftId,
        leftFrame,
        rightId,
        rightFrame,
        options,
      }),
    });
    if (token !== flagPortFetchToken) {
      return;
    }
    if (flagPortPreviewCache.size >= 64) {
      const oldestKey = flagPortPreviewCache.keys().next().value;
      if (oldestKey !== undefined) {
        flagPortPreviewCache.delete(oldestKey);
      }
    }
    flagPortPreviewCache.set(key, payload);
    flagPortPreview.value = payload;
  } catch {
    if (token === flagPortFetchToken) {
      flagPortPreview.value = null;
    }
  } finally {
    if (token === flagPortFetchToken) {
      flagPortLoading.value = false;
    }
  }
}

function scheduleFlagPortPreview(immediate = false) {
  clearTimeout(flagPortDebounceTimer);
  if (!isFlagPort.value) {
    flagPortFetchToken += 1;
    flagPortPreview.value = null;
    flagPortLoading.value = false;
    return;
  }
  if (immediate) {
    void fetchFlagPortPreviewNow();
    return;
  }
  flagPortDebounceTimer = setTimeout(() => {
    void fetchFlagPortPreviewNow();
  }, 80);
}

watch(
  () => [
    isFlagPort.value,
    previewLeft.value?.id ?? null,
    displayLeftFrame.value,
    previewRight.value?.id ?? null,
    displayRightFrame.value,
    JSON.stringify(savedFlagPortOptions.value),
    props.cacheKey,
  ],
  ([enabled], [prevEnabled]) => {
    scheduleFlagPortPreview(enabled && !prevEnabled);
  },
  { immediate: true }
);

const showFlagPortComposedImage = computed(() => {
  return Boolean(
    isFlagPort.value
    && showTargetResultOverlay.value
    && flagPortPreview.value?.composedDataUrl
    && !showCompositePreviewOverlay.value
  );
});

const flagPortComposedImageStyle = computed(() => {
  const opacity = clamp(Number(targetResultOverlayOpacity.value), 0, 100) / 100;
  if (showTargetHdOverlay.value && effectiveTargetHdMode.value === "split") {
    const percent = clamp(targetSplitPercent.value, 0, 100);
    return {
      opacity,
      clipPath: `inset(0 ${100 - percent}% 0 0)`,
    };
  }
  if (showTargetHdOverlay.value && effectiveTargetHdMode.value === "hd") {
    return { opacity: 0 };
  }
  return { opacity };
});

const showFlagPortMaskImage = computed(() => {
  return Boolean(
    isFlagPort.value
    && showFlagPortMask.value
    && flagPortPreview.value?.maskOverlayDataUrl
  );
});

const flagPortAlignLayout = computed(() => {
  const rect = flagPortPreview.value?.metrics?.targetFrameRect;
  const srcW = Number(sourceNaturalSize.value?.width || 0);
  const srcH = Number(sourceNaturalSize.value?.height || 0);
  const target = targetDisplaySize.value;
  if (
    !isFlagPort.value
    || !showFlagPortGuideAlign.value
    || showInteractiveCropBox.value
    || flagPortPreview.value?.metrics?.fallbackToGuide
    || !rect
    || srcW <= 0
    || srcH <= 0
    || !target.width
    || !target.height
  ) {
    return null;
  }
  const rx = Number(rect.x);
  const ry = Number(rect.y);
  const rw = Number(rect.width);
  const rh = Number(rect.height);
  if (!(rw > 0) || !(rh > 0)) {
    return null;
  }
  const scaleX = target.width / rw;
  const scaleY = target.height / rh;
  const displayWidth = srcW * scaleX;
  const displayHeight = srcH * scaleY;
  const visualRx = savedFlipX.value ? srcW - (rx + rw) : rx;
  const left = visualRx * scaleX;
  const top = ry * scaleY;
  const centerX = left + target.width / 2;
  const centerY = top + target.height / 2;
  return {
    scaleX,
    scaleY,
    displayWidth,
    displayHeight,
    left,
    top,
    width: target.width,
    height: target.height,
    centerX,
    centerY,
    offsetX: displayWidth / 2 - centerX,
    offsetY: displayHeight / 2 - centerY,
  };
});

const showFlagPortAlignFrameBox = computed(() => {
  return Boolean(flagPortAlignLayout.value);
});

const flagPortAlignFrameStyle = computed(() => {
  const layout = flagPortAlignLayout.value;
  if (!layout) {
    return {};
  }
  const dragDx = flagPortAlignDrag.value?.dxPx || 0;
  const dragDy = flagPortAlignDrag.value?.dyPx || 0;
  return {
    left: `${layout.left + dragDx}px`,
    top: `${layout.top + dragDy}px`,
    width: `${layout.width}px`,
    height: `${layout.height}px`,
  };
});

function startFlagPortAlignDrag(event) {
  if (isMultiSelect.value) {
    return;
  }
  if (event.pointerType === "mouse" && event.button !== 0) {
    return;
  }
  const layout = flagPortAlignLayout.value;
  const rect = flagPortPreview.value?.metrics?.targetFrameRect;
  if (!layout || !rect || !props.pair) {
    return;
  }
  event.preventDefault();
  event.stopPropagation();
  const guideW = Number(flagPortPreview.value?.guideWidth || targetNaturalSize.value.width || 50);
  const guideScale = Number(flagPortPreview.value?.metrics?.guideScale || 1);
  const composedScaleX = Number(rect.width) > 0 ? (guideW * guideScale) / Number(rect.width) : 1;
  const guideH = Number(flagPortPreview.value?.guideHeight || targetNaturalSize.value.height || 50);
  const composedScaleY = Number(rect.height) > 0 ? (guideH * guideScale) / Number(rect.height) : 1;
  flagPortAlignDrag.value = {
    pointerId: event.pointerId,
    target: event.currentTarget,
    startClientX: event.clientX,
    startClientY: event.clientY,
    baseOffsetX: savedFlagPortOptions.value.offsetX,
    baseOffsetY: savedFlagPortOptions.value.offsetY,
    pxPerSourceX: layout.scaleX,
    pxPerSourceY: layout.scaleY,
    composedScaleX,
    composedScaleY,
    dxPx: 0,
    dyPx: 0,
    previewOffsetX: savedFlagPortOptions.value.offsetX,
    previewOffsetY: savedFlagPortOptions.value.offsetY,
  };
  event.currentTarget?.setPointerCapture?.(event.pointerId);
}

function moveFlagPortAlignDrag(event) {
  const drag = flagPortAlignDrag.value;
  if (!drag || event.pointerId !== drag.pointerId) {
    return;
  }
  event.preventDefault();
  event.stopPropagation();
  const dxPx = event.clientX - drag.startClientX;
  const dyPx = event.clientY - drag.startClientY;
  const dxSrc = (savedFlipX.value ? -dxPx : dxPx) / Math.max(1e-6, drag.pxPerSourceX);
  const dySrc = dyPx / Math.max(1e-6, drag.pxPerSourceY);
  drag.dxPx = dxPx;
  drag.dyPx = dyPx;
  drag.previewOffsetX = clamp(
    Math.round(drag.baseOffsetX - dxSrc * drag.composedScaleX),
    -256,
    256
  );
  drag.previewOffsetY = clamp(
    Math.round(drag.baseOffsetY - dySrc * drag.composedScaleY),
    -256,
    256
  );
}

function stopFlagPortAlignDrag(event) {
  const drag = flagPortAlignDrag.value;
  if (!drag || (event?.pointerId !== undefined && event.pointerId !== drag.pointerId)) {
    return;
  }
  if (drag.target?.hasPointerCapture?.(drag.pointerId)) {
    drag.target.releasePointerCapture(drag.pointerId);
  }
  const nextX = drag.previewOffsetX;
  const nextY = drag.previewOffsetY;
  const changed = nextX !== drag.baseOffsetX || nextY !== drag.baseOffsetY;
  flagPortAlignDrag.value = null;
  if (changed && props.pair && isFlagPort.value) {
    emit("update-process", {
      flagport: {
        offsetX: nextX,
        offsetY: nextY,
      },
    });
  }
}

function toggleFlagPort() {
  if (!props.pair) {
    return;
  }
  const nextEnabled = !isFlagPort.value;
  if (nextEnabled) {
    showFlagPortPanel.value = true;
  }
  emit("update-process", {
    flagportEnabled: nextEnabled,
    toastMessage: nextEnabled ? t("toastFlagportOn") : t("toastFlagportOff"),
  });
}

function updateFlagPortOption(key, value) {
  if (!props.pair || !isFlagPort.value) {
    return;
  }
  emit("update-process", {
    flagport: { [key]: value },
  });
}

function resetFlagPortOptions() {
  if (!props.pair || !isFlagPort.value) {
    return;
  }
  emit("update-process", {
    flagport: null,
    toastMessage: t("toastFlagportReset"),
  });
}

const allowsNegativeCrop = computed(() => {
  return props.pair?.process?.algorithm !== "special.crop-upscaled";
});

function parseCropObject(crop) {
  if (!crop || typeof crop !== "object") {
    return null;
  }
  const x = Math.round(Number(crop.x));
  const y = Math.round(Number(crop.y));
  const width = Math.round(Number(crop.width));
  const height = Math.round(Number(crop.height));
  if (
    !Number.isFinite(x)
    || !Number.isFinite(y)
    || !Number.isFinite(width)
    || !Number.isFinite(height)
    || width <= 0
    || height <= 0
  ) {
    return null;
  }
  return { x, y, width, height };
}

function parseTrimThreshold(value) {
  if (typeof value !== "number" || !Number.isInteger(value)) {
    return null;
  }
  if (value < 0 || value > 255) {
    return null;
  }
  return value;
}

const configuredCrop = computed(() => {
  return parseCropObject(props.pair?.process?.crop);
});

const configuredTrimThreshold = computed(() => {
  return parseTrimThreshold(props.pair?.process?.trim);
});

const activeTrimThreshold = computed(() => {
  return configuredTrimThreshold.value ?? DEFAULT_TRIM_THRESHOLD;
});

function resolveConfiguredSourceFit(pair) {
  if (!pair) {
    return null;
  }
  if (parseCropObject(pair.process?.crop)) {
    return "manual";
  }
  const process = pair.process;
  const algorithm = String(process?.algorithm || "").trim();
  const cutout = String(process?.cutout || "").trim().toUpperCase();
  const explicitFit = String(process?.fit || "").trim();
  if (!explicitFit && algorithm === "special.upscale-crop-fit") {
    return "cover";
  }
  if (
    !explicitFit
    && algorithm === "special.foreground"
    && cutout !== "MANUAL"
  ) {
    const rule = String(process?.metadata?.rule || "").trim().toLowerCase();
    if (rule === "imrl" || rule === "ilck") {
      return process?.metadata?.preserveAspectRatio === true
        ? "contain"
        : "width-fit";
    }
  }
  const normalized = (explicitFit || "ASPECT_FIT")
    .toUpperCase()
    .replaceAll("-", "_")
    .replaceAll(" ", "_");
  if (normalized === "STRETCH" || normalized === "FILL") {
    return "fill";
  }
  if (normalized === "WIDTH_FIT" || normalized === "FIT_WIDTH") {
    return "width-fit";
  }
  if (
    normalized === "COVER"
    || normalized === "CROP"
    || normalized === "CROP_FIT"
  ) {
    return "cover";
  }
  if (parseTrimThreshold(process?.trim) !== null) {
    return "trim-fit";
  }
  return "contain";
}

const configuredSourceFit = computed(() => {
  return resolveConfiguredSourceFit(props.pair);
});

const hasCrop = computed(() => {
  return Boolean(configuredCrop.value);
});

const isManualFit = computed(() => {
  return sourceFit.value === "manual";
});

const activeCrop = computed(() => {
  if (isManualFit.value) {
    return draftCrop.value;
  }
  return configuredCrop.value;
});

const savedFlipX = computed(() => {
  return props.pair?.process?.flipX === true;
});

const savedKeepBlackBorder = computed(() => {
  return props.pair?.process?.keepBlackBorder === true;
});

const savedBlackBorderMode = computed(() => {
  const raw = String(
    props.pair?.process?.blackBorderMode
    ?? props.documentProcess?.blackBorderMode
    ?? "color"
  ).trim().toLowerCase();
  return raw === "original" ? "original" : "color";
});

const savedBlackBorderColor = computed(() => {
  const raw = String(
    props.pair?.process?.blackBorderColor
    ?? props.documentProcess?.blackBorderColor
    ?? "#000000"
  ).trim().toLowerCase();
  return /^#[0-9a-f]{6}$/.test(raw) ? raw : "#000000";
});

const detectedBlackBorderLabel = computed(() => {
  const b = detectedTargetBlackBorder.value;
  if (!b?.hasBorder) {
    return t("blackBorderNone");
  }
  if (b.top === b.bottom && b.top === b.left && b.top === b.right) {
    return `${b.top}px`;
  }
  const parts = [];
  if (b.top > 0) parts.push(`T${b.top}`);
  if (b.bottom > 0) parts.push(`B${b.bottom}`);
  if (b.left > 0) parts.push(`L${b.left}`);
  if (b.right > 0) parts.push(`R${b.right}`);
  return parts.join(" ");
});

const savedTrimEnabled = computed(() => {
  return configuredTrimThreshold.value !== null;
});

const trimBoundsSummary = computed(() => {
  const b = sourceTrimBounds.value;
  if (!b || !b.width || !b.height) {
    return "";
  }
  return `${b.width}×${b.height}`;
});

const trimButtonTitle = computed(() => {
  const threshold = configuredTrimThreshold.value;
  const b = sourceTrimBounds.value;
  if (threshold !== null && b && b.width && b.height && b.imageWidth && b.imageHeight) {
    const pct = ((b.width * b.height) / (b.imageWidth * b.imageHeight) * 100).toFixed(1);
    return t("trimToggleDetectedTitle", {
      threshold,
      w: b.width,
      h: b.height,
      imgW: b.imageWidth,
      imgH: b.imageHeight,
      pct,
    });
  }
  return t("trimToggleTitle");
});

const showTrimBoundsOverlay = computed(() => {
  return Boolean(
    savedTrimEnabled.value
      && effectiveSourceFit.value === "original"
      && !showInteractiveCropBox.value
      && sourceTrimBounds.value?.width > 0
      && sourceTrimBounds.value?.height > 0
      && sourceTrimBounds.value?.imageWidth > 0
      && sourceTrimBounds.value?.imageHeight > 0
  );
});

const trimBoundsOverlayStyle = computed(() => {
  const b = sourceTrimBounds.value;
  if (!showTrimBoundsOverlay.value || !b) {
    return {};
  }
  const rx = b.x / b.imageWidth;
  const ry = b.y / b.imageHeight;
  const rw = b.width / b.imageWidth;
  const rh = b.height / b.imageHeight;
  const visualRx = savedFlipX.value ? 1 - (rx + rw) : rx;
  return {
    left: `${visualRx * 100}%`,
    top: `${ry * 100}%`,
    width: `${rw * 100}%`,
    height: `${rh * 100}%`,
  };
});

const savedShadowMode = computed(() => {
  const pairRaw = String(props.pair?.process?.shadowMode || "").trim().toLowerCase();
  if (["auto", "guide", "source", "none", "off"].includes(pairRaw)) {
    return pairRaw;
  }
  const docRaw = String(props.documentProcess?.shadowMode || "").trim().toLowerCase();
  return ["auto", "guide", "source", "none"].includes(docRaw) ? docRaw : "off";
});

const isH3ShadowEnabled = computed(() => {
  return Boolean(props.pair) && savedShadowMode.value !== "off";
});

const showH3ShadowPanel = ref(true);
const showH3ShadowOverlay = ref(false);
const h3ShadowLoading = ref(false);
const h3ShadowPreview = ref(null);
const h3ShadowPreviewCache = new Map();
let h3ShadowFetchToken = 0;
let h3ShadowDebounceTimer = null;

function h3ShadowRequestPayload() {
  if (!isH3ShadowEnabled.value || !previewLeft.value || !previewRight.value) {
    return null;
  }
  const crop = activeCrop.value
    ? {
      x: Math.round(activeCrop.value.x),
      y: Math.round(activeCrop.value.y),
      width: Math.max(1, Math.round(activeCrop.value.width)),
      height: Math.max(1, Math.round(activeCrop.value.height)),
    }
    : null;
  const fit = String(
    props.pair?.process?.fit || props.documentProcess?.fit || "ASPECT_FIT"
  ).trim() || "ASPECT_FIT";
  const trim = !crop && configuredTrimThreshold.value !== null
    ? configuredTrimThreshold.value
    : null;
  return {
    leftId: previewLeft.value.id,
    leftFrame: displayLeftFrame.value,
    rightId: previewRight.value.id,
    rightFrame: displayRightFrame.value,
    shadowMode: savedShadowMode.value,
    flipX: savedFlipX.value,
    fit,
    ...(savedBackground.value ? { background: savedBackground.value } : {}),
    ...(crop ? { crop } : {}),
    ...(trim !== null ? { trim } : {}),
    previewScale: 4,
  };
}

async function fetchH3ShadowPreviewNow() {
  const payloadReq = h3ShadowRequestPayload();
  if (!payloadReq) {
    h3ShadowPreview.value = null;
    h3ShadowLoading.value = false;
    return;
  }
  const key = `${props.cacheKey}:${JSON.stringify(payloadReq)}`;
  const cached = h3ShadowPreviewCache.get(key);
  if (cached) {
    h3ShadowPreview.value = cached;
    h3ShadowLoading.value = false;
    return;
  }
  const token = ++h3ShadowFetchToken;
  h3ShadowLoading.value = true;
  try {
    const payload = await api.request("api/h3shadow-preview", {
      method: "POST",
      body: JSON.stringify(payloadReq),
    });
    if (token !== h3ShadowFetchToken) {
      return;
    }
    if (h3ShadowPreviewCache.size >= 64) {
      const oldestKey = h3ShadowPreviewCache.keys().next().value;
      if (oldestKey !== undefined) {
        h3ShadowPreviewCache.delete(oldestKey);
      }
    }
    h3ShadowPreviewCache.set(key, payload);
    h3ShadowPreview.value = payload;
  } catch {
    if (token === h3ShadowFetchToken) {
      h3ShadowPreview.value = null;
    }
  } finally {
    if (token === h3ShadowFetchToken) {
      h3ShadowLoading.value = false;
    }
  }
}

function scheduleH3ShadowPreview(immediate = false) {
  clearTimeout(h3ShadowDebounceTimer);
  if (!isH3ShadowEnabled.value) {
    h3ShadowFetchToken += 1;
    h3ShadowPreview.value = null;
    h3ShadowLoading.value = false;
    return;
  }
  if (immediate) {
    void fetchH3ShadowPreviewNow();
    return;
  }
  h3ShadowDebounceTimer = setTimeout(() => {
    void fetchH3ShadowPreviewNow();
  }, 80);
}

watch(
  () => [
    isH3ShadowEnabled.value,
    savedShadowMode.value,
    previewLeft.value?.id ?? null,
    displayLeftFrame.value,
    previewRight.value?.id ?? null,
    displayRightFrame.value,
    savedFlipX.value,
    props.pair?.process?.fit ?? "",
    configuredTrimThreshold.value,
    activeCrop.value
      ? `${Math.round(activeCrop.value.x)},${Math.round(activeCrop.value.y)},${Math.round(activeCrop.value.width)},${Math.round(activeCrop.value.height)}`
      : "",
    Boolean(cropDragViewLock.value),
    props.cacheKey,
  ],
  ([enabled, , , , , , , , , , dragging], [prevEnabled]) => {
    if (dragging) {
      return;
    }
    scheduleH3ShadowPreview(enabled && !prevEnabled);
  },
  { immediate: true }
);

const showH3ShadowComposedImage = computed(() => {
  return Boolean(
    isH3ShadowEnabled.value
    && showTargetResultOverlay.value
    && h3ShadowPreview.value?.composedDataUrl
    && !showFlagPortComposedImage.value
    && !showCompositePreviewOverlay.value
    && !cropDragViewLock.value
  );
});

const h3ShadowComposedImageStyle = computed(() => {
  const opacity = clamp(Number(targetResultOverlayOpacity.value), 0, 100) / 100;
  if (showTargetHdOverlay.value && effectiveTargetHdMode.value === "split") {
    const percent = clamp(targetSplitPercent.value, 0, 100);
    return {
      opacity,
      clipPath: `inset(0 ${100 - percent}% 0 0)`,
    };
  }
  return { opacity };
});

const showH3ShadowDiagnosticOverlay = computed(() => {
  return Boolean(
    isH3ShadowEnabled.value
    && showH3ShadowOverlay.value
    && h3ShadowPreview.value?.shadowOverlayDataUrl
    && !showCompositePreviewOverlay.value
  );
});

const h3ShadowEffectiveLabel = computed(() => {
  const eff = String(h3ShadowPreview.value?.metrics?.effectiveMode || "");
  if (eff === "projected") return t("shadowEffectiveProjected");
  if (eff === "guide") return t("shadowEffectiveGuide");
  if (eff === "source") return t("shadowEffectiveSource");
  return t("shadowEffectiveNone");
});

const shadowModeOptions = computed(() => [
  {
    value: "source",
    label: t("shadowSource"),
    title: t("shadowSourceTitle"),
  },
  {
    value: "none",
    label: t("shadowNone"),
    title: t("shadowNoneTitle"),
  },
  {
    value: "guide",
    label: t("shadowGuide"),
    title: t("shadowGuideTitle"),
  },
  {
    value: "auto",
    label: t("shadowAuto"),
    title: t("shadowAutoTitle"),
  },
]);

const keepBlackBorderButtonTitle = computed(() => {
  const border = detectedTargetBlackBorder.value;
  if (border?.hasBorder) {
    return t("keepBlackBorderDetected", {
      top: border.top,
      bottom: border.bottom,
      left: border.left,
      right: border.right,
    });
  }
  return t("keepBlackBorderDefault");
});

const pasteConfigButtonTitle = computed(() => {
  if (!props.copiedConfig) {
    return t("pasteConfigEmptyTitle");
  }
  const source = props.copiedConfig.sourceLabel || t("copiedItemFallback");
  const summary = props.copiedConfig.summary || t("defaultConfig");
  return t("pasteConfigTitle", { source, summary });
});

function extractOriginalBorderStripUrl(image, sx, sy, sw, sh) {
  if (!image?.complete || !image.naturalWidth || !image.naturalHeight || sw <= 0 || sh <= 0) {
    return "";
  }
  try {
    const canvas = document.createElement("canvas");
    canvas.width = Math.max(1, Math.round(sw));
    canvas.height = Math.max(1, Math.round(sh));
    const ctx = canvas.getContext("2d");
    if (!ctx) {
      return "";
    }
    ctx.imageSmoothingEnabled = false;
    ctx.drawImage(image, sx, sy, sw, sh, 0, 0, canvas.width, canvas.height);
    return canvas.toDataURL("image/png");
  } catch {
    return "";
  }
}

const blackBorderPreviewStrips = computed(() => {
  if (!savedKeepBlackBorder.value) {
    return [];
  }
  const border = detectedTargetBlackBorder.value;
  const tgtW = targetNaturalSize.value.width;
  const tgtH = targetNaturalSize.value.height;
  if (!border?.hasBorder || !tgtW || !tgtH) {
    return [];
  }
  const useOriginal = savedBlackBorderMode.value === "original";
  const fillColor = savedBlackBorderColor.value;
  const bx0 = (border.boundsLeft / tgtW) * 100;
  const by0 = (border.boundsTop / tgtH) * 100;
  const bw = ((border.boundsRight - border.boundsLeft) / tgtW) * 100;
  const bh = ((border.boundsBottom - border.boundsTop) / tgtH) * 100;
  const makeStyle = (left, top, width, height, sx, sy, sw, sh) => {
    const style = {
      left: `${left}%`,
      top: `${top}%`,
      width: `${width}%`,
      height: `${height}%`,
    };
    if (useOriginal) {
      const url = extractOriginalBorderStripUrl(leftImage.value, sx, sy, sw, sh);
      if (url) {
        style.background = "transparent";
        style.backgroundImage = `url("${url}")`;
        style.backgroundSize = "100% 100%";
        style.backgroundRepeat = "no-repeat";
        style.imageRendering = "pixelated";
      } else {
        style.background = "#000000";
      }
    } else {
      style.background = fillColor;
    }
    return style;
  };
  const strips = [];
  if (border.top > 0) {
    strips.push({
      key: "top",
      style: makeStyle(
        bx0,
        by0,
        bw,
        (border.top / tgtH) * 100,
        border.boundsLeft,
        border.boundsTop,
        border.boundsRight - border.boundsLeft,
        border.top
      ),
    });
  }
  if (border.bottom > 0) {
    strips.push({
      key: "bottom",
      style: makeStyle(
        bx0,
        ((border.boundsBottom - border.bottom) / tgtH) * 100,
        bw,
        (border.bottom / tgtH) * 100,
        border.boundsLeft,
        border.boundsBottom - border.bottom,
        border.boundsRight - border.boundsLeft,
        border.bottom
      ),
    });
  }
  if (border.left > 0) {
    strips.push({
      key: "left",
      style: makeStyle(
        bx0,
        by0,
        (border.left / tgtW) * 100,
        bh,
        border.boundsLeft,
        border.boundsTop,
        border.left,
        border.boundsBottom - border.boundsTop
      ),
    });
  }
  if (border.right > 0) {
    strips.push({
      key: "right",
      style: makeStyle(
        ((border.boundsRight - border.right) / tgtW) * 100,
        by0,
        (border.right / tgtW) * 100,
        bh,
        border.boundsRight - border.right,
        border.boundsTop,
        border.right,
        border.boundsBottom - border.boundsTop
      ),
    });
  }
  return strips;
});

const cropFlipX = computed(() => {
  return savedFlipX.value;
});

function cropsEqual(lhs, rhs) {
  if (!lhs && !rhs) return true;
  if (!lhs || !rhs) return false;
  return (
    lhs.x === rhs.x
    && lhs.y === rhs.y
    && lhs.width === rhs.width
    && lhs.height === rhs.height
  );
}

const hasPendingManualChanges = computed(() => {
  if (!isManualFit.value || !props.pair) {
    return false;
  }
  return draftDirty.value || !cropsEqual(draftCrop.value, configuredCrop.value);
});

const animationPairCount = computed(() => {
  if (!props.pair || !props.allPairs) {
    return 0;
  }
  let count = 0;
  for (const candidate of props.allPairs.values()) {
    if (Number(candidate.leftId) === Number(props.pair.leftId)) {
      count += 1;
    }
  }
  return count;
});

const cropScaleInfo = computed(() => {
  if (
    !activeCrop.value
    || !targetNaturalSize.value.width
    || !targetNaturalSize.value.height
  ) {
    return null;
  }
  const scaleX = targetNaturalSize.value.width / activeCrop.value.width;
  const scaleY = targetNaturalSize.value.height / activeCrop.value.height;
  if (isAspectFitCrop.value) {
    const uniform = Math.min(scaleX, scaleY);
    return { x: uniform, y: uniform, nonUniform: false };
  }
  const nonUniform =
    Math.abs(scaleX - scaleY) / Math.max(scaleX, scaleY) >= 0.005;
  return { x: scaleX, y: scaleY, nonUniform };
});

const showCropToolbar = computed(() => {
  return Boolean(props.pair && isManualFit.value && mode.value !== "diff");
});

const showInteractiveCropBox = computed(() => {
  return Boolean(
    !isMultiSelect.value
      && showCropToolbar.value
      && activeCrop.value
      && sourceNaturalSize.value.width > 0
      && sourceNaturalSize.value.height > 0
  );
});

const showCropResultOverlay = computed(() => {
  return Boolean(
    showCropToolbar.value
      && activeCrop.value
      && showTargetResultOverlay.value
      && targetNaturalSize.value.width > 0
      && targetNaturalSize.value.height > 0
  );
});

function flipCropX(rect) {
  const srcW = sourceNaturalSize.value.width;
  if (!savedFlipX.value || srcW <= 0) {
    return { ...rect };
  }
  return {
    ...rect,
    x: srcW - (rect.x + rect.width),
  };
}

const manualSourceScale = computed(() => {
  if (cropDragViewLock.value) {
    return cropDragViewLock.value.scale;
  }
  const crop = activeCrop.value;
  if (
    !showInteractiveCropBox.value
    || !crop
    || !targetDisplaySize.value.width
    || !targetDisplaySize.value.height
  ) {
    return previewScale.value;
  }
  return Math.min(
    targetDisplaySize.value.width / Math.max(1, crop.width),
    targetDisplaySize.value.height / Math.max(1, crop.height),
  );
});

const manualCropCenterOffset = computed(() => {
  if (cropDragViewLock.value) {
    return {
      x: cropDragViewLock.value.offsetX,
      y: cropDragViewLock.value.offsetY,
    };
  }
  const crop = activeCrop.value;
  const srcW = sourceNaturalSize.value.width;
  const srcH = sourceNaturalSize.value.height;
  if (!showInteractiveCropBox.value || !crop || !srcW || !srcH) {
    return { x: 0, y: 0 };
  }
  const scale = manualSourceScale.value;
  const visual = flipCropX(crop);
  const overlapsSource =
    visual.x + visual.width > 0
    && visual.x < srcW
    && visual.y + visual.height > 0
    && visual.y < srcH;
  if (!overlapsSource) {
    return { x: 0, y: 0 };
  }
  return {
    x: (srcW / 2 - (visual.x + visual.width / 2)) * scale,
    y: (srcH / 2 - (visual.y + visual.height / 2)) * scale,
  };
});

const interactiveCropBoxStyle = computed(() => {
  if (!activeCrop.value) {
    return {};
  }
  const scale = manualSourceScale.value;
  const visual = flipCropX(activeCrop.value);
  return {
    left: `${visual.x * scale}px`,
    top: `${visual.y * scale}px`,
    width: `${Math.max(2, visual.width * scale)}px`,
    height: `${Math.max(2, visual.height * scale)}px`,
  };
});

const cropHandles = ["nw", "n", "ne", "e", "se", "s", "sw", "w"];
const placementResizeEdges = ["n", "e", "s", "w"];

const previewLeft = computed(() => {
  return props.leftItem
    ? {
      ...props.leftItem,
      source: "pairing",
    }
    : null;
});

const previewRight = computed(() => {
  return props.rightItem
    ? {
      ...props.rightItem,
      source: "pairing",
    }
    : null;
});

const leftFrameCount = computed(() => {
  return previewLeft.value?.sourceFrameCount
    || previewLeft.value?.previewCount
    || 0;
});

const rightFrameCount = computed(() => {
  return previewRight.value?.sourceFrameCount
    || previewRight.value?.previewCount
    || 0;
});

const displayLeftFrame = computed(() => {
  const count = previewLeft.value?.sourceFrameCount
    || previewLeft.value?.previewCount
    || 0;
  return count > 0
    ? Math.max(0, Math.min(count - 1, Number(props.leftFrame || 0)))
    : 0;
});

const displayRightFrame = computed(() => {
  const count = previewRight.value?.sourceFrameCount
    || previewRight.value?.previewCount
    || 0;
  return count > 0
    ? Math.max(0, Math.min(count - 1, Number(props.rightFrame || 0)))
    : 0;
});

const leftSource = computed(() => {
  if (!previewLeft.value) {
    return "";
  }
  return api.frameUrl(
    "left",
    previewLeft.value,
    displayLeftFrame.value,
  );
});

const rightSource = computed(() => {
  if (!previewRight.value) {
    return "";
  }
  if (showCutout.value && hasCutout.value) {
    return api.cutoutUrl(
      previewRight.value,
      displayRightFrame.value,
    );
  }
  return api.frameUrl(
    "right",
    previewRight.value,
    displayRightFrame.value,
  );
});

const hasCutout = computed(() => {
  return Boolean(
    props.pair?.hasCutout
      && previewRight.value?.source === "pairing"
      && Number(props.pair.rightId) === Number(previewRight.value.id)
      && Number(props.pair.rightFrameIndex) === displayRightFrame.value
  );
});

const edgeSource = computed(() => {
  if (!showEdges.value || !hasCutout.value || !previewRight.value) {
    return "";
  }
  return api.cutoutEdgeUrl(
    previewRight.value,
    displayRightFrame.value,
  );
});

const hasTargetHd = computed(() => {
  return Boolean(leftHdInfo.value.available);
});

const effectiveTargetHdMode = computed(() => {
  if (!hasTargetHd.value) {
    return "original";
  }
  return VALID_TARGET_HD_MODES.has(targetHdMode.value)
    ? targetHdMode.value
    : "split";
});

const showTargetHdImage = computed(() => {
  return Boolean(
    hasTargetHd.value
      && leftHdSource.value
      && effectiveTargetHdMode.value !== "original"
  );
});

const showTargetHdSideBySide = computed(() => {
  return Boolean(
    showTargetHdImage.value && effectiveTargetHdMode.value === "side-by-side"
  );
});

const showTargetHdOverlay = computed(() => {
  return Boolean(
    showTargetHdImage.value && effectiveTargetHdMode.value !== "side-by-side"
  );
});

const targetHdModeLabel = computed(() => {
  if (effectiveTargetHdMode.value === "split") {
    return t("hdModeSplit");
  }
  if (effectiveTargetHdMode.value === "side-by-side") {
    return t("hdModeSideBySide");
  }
  return t("hdModeHd");
});

const showTargetSplitDivider = computed(() => {
  return Boolean(
    showTargetHdImage.value && effectiveTargetHdMode.value === "split"
  );
});

const targetOriginalImageStyle = computed(() => {
  if (!showTargetHdOverlay.value) {
    return {};
  }
  if (effectiveTargetHdMode.value === "hd") {
    return { opacity: 0 };
  }
  const percent = clamp(targetSplitPercent.value, 0, 100);
  return {
    clipPath: `inset(0 ${100 - percent}% 0 0)`,
  };
});

const targetHdImageStyle = computed(() => {
  if (effectiveTargetHdMode.value !== "split") {
    return {};
  }
  const percent = clamp(targetSplitPercent.value, 0, 100);
  return {
    clipPath: `inset(0 0 0 ${percent}%)`,
  };
});

const targetSplitDividerStyle = computed(() => ({
  left: `${clamp(targetSplitPercent.value, 0, 100)}%`,
}));

function updateTargetSplitFromClientX(clientX) {
  const box = targetPreviewBox.value;
  if (!box) {
    return;
  }
  const rect = box.getBoundingClientRect();
  if (rect.width <= 0) {
    return;
  }
  targetSplitPercent.value = clamp(
    ((clientX - rect.left) / rect.width) * 100,
    0,
    100
  );
}

function startTargetSplitDrag(event) {
  if (event.pointerType === "mouse" && event.button !== 0) {
    return;
  }
  event.preventDefault();
  event.stopPropagation();
  const target = event.currentTarget;
  targetSplitDragState = {
    target,
    pointerId: event.pointerId,
  };
  draggingTargetSplit.value = true;
  target?.setPointerCapture?.(event.pointerId);
  updateTargetSplitFromClientX(event.clientX);
}

function moveTargetSplitDrag(event) {
  if (
    !targetSplitDragState
    || event.pointerId !== targetSplitDragState.pointerId
  ) {
    return;
  }
  event.preventDefault();
  event.stopPropagation();
  updateTargetSplitFromClientX(event.clientX);
}

function stopTargetSplitDrag(event) {
  if (
    !targetSplitDragState
    || (event?.pointerId !== undefined
      && event.pointerId !== targetSplitDragState.pointerId)
  ) {
    return;
  }
  const { target, pointerId } = targetSplitDragState;
  targetSplitDragState = null;
  draggingTargetSplit.value = false;
  if (target?.hasPointerCapture?.(pointerId)) {
    target.releasePointerCapture(pointerId);
  }
  savePreviewPrefs();
}

function resetTargetSplit() {
  targetSplitPercent.value = 50;
  savePreviewPrefs();
}

function onTargetSplitKeyDown(event) {
  if (event.key !== "ArrowLeft" && event.key !== "ArrowRight") {
    return;
  }
  event.preventDefault();
  const step = event.shiftKey ? 10 : 2;
  targetSplitPercent.value = clamp(
    targetSplitPercent.value + (event.key === "ArrowRight" ? step : -step),
    0,
    100
  );
  savePreviewPrefs();
}

const leftHdSource = computed(() => {
  if (!previewLeft.value || !leftHdInfo.value.available) {
    return "";
  }
  return api.hdImageUrl(previewLeft.value, displayLeftFrame.value, {
    scale: leftHdInfo.value.scale || undefined,
    v: leftHdInfo.value.updatedAt || undefined,
  });
});

const rightHdSource = computed(() => {
  if (!previewRight.value || !rightHdInfo.value.available) {
    return "";
  }
  return api.hdImageUrl(previewRight.value, displayRightFrame.value, {
    scale: rightHdInfo.value.scale || undefined,
    v: rightHdInfo.value.updatedAt || undefined,
  });
});

async function refreshHdInfo() {
  const token = ++hdFetchToken;
  const left = previewLeft.value;
  const leftFrame = displayLeftFrame.value;
  const empty = { available: false, scale: 0, scales: [], updatedAt: 0 };
  const nextLeft = left ? await api.fetchHdInfo(left, leftFrame) : empty;
  if (token !== hdFetchToken) {
    return;
  }
  leftHdInfo.value = nextLeft;
  if (!nextLeft.available) {
    leftHdNaturalSize.value = { width: 0, height: 0 };
  }
}

async function refreshRightHdInfo() {
  const token = ++rightHdFetchToken;
  const right = previewRight.value;
  const rightFrame = displayRightFrame.value;
  const empty = { available: false, scale: 0, scales: [], updatedAt: 0 };
  const nextRight = right ? await api.fetchHdInfo(right, rightFrame) : empty;
  if (token !== rightHdFetchToken) {
    return;
  }
  rightHdInfo.value = nextRight;
  void nextTick(() => {
    updateCompositePreviewCanvas();
    updateCropPreviewCanvas();
  });
}

function handleLeftHdLoad(event) {
  const image = event?.target || leftHdImage.value;
  if (image?.naturalWidth && image?.naturalHeight) {
    leftHdNaturalSize.value = {
      width: image.naturalWidth,
      height: image.naturalHeight,
    };
  }
}

function openHdPopup(src, title) {
  if (!src) {
    return;
  }
  const previewWindow = window.open("", "_blank");
  if (!previewWindow) {
    return;
  }
  previewWindow.document.title = title || "HD Preview";
  const style = previewWindow.document.createElement("style");
  style.textContent =
    `html,body{margin:0;height:100%;background:#20262d}body{display:flex;overflow:auto}img{display:block;flex:none;margin:auto;max-width:none;image-rendering:${previewCssImageRendering()};outline:1px solid rgba(255,255,255,0.35)}`;
  previewWindow.document.head.append(style);
  const popupImage = previewWindow.document.createElement("img");
  popupImage.src = src;
  popupImage.alt = title || "HD Preview";
  previewWindow.document.body.append(popupImage);
}

const targetAspect = computed(() => {
  return targetNaturalSize.value.width && targetNaturalSize.value.height
    ? targetNaturalSize.value.width / targetNaturalSize.value.height
    : 0;
});

const sourceAspect = computed(() => {
  return sourceNaturalSize.value.width && sourceNaturalSize.value.height
    ? sourceNaturalSize.value.width / sourceNaturalSize.value.height
    : 0;
});

const aspectRatiosMatch = computed(() => {
  if (!targetAspect.value || !sourceAspect.value) {
    return false;
  }
  return Math.abs(targetAspect.value / sourceAspect.value - 1) < 0.002;
});

const showSourceFitControls = computed(() => {
  return Boolean(
    previewRight.value
      && targetAspect.value
      && sourceAspect.value
  );
});

const visibleSourceFitModes = computed(() => {
  const list = aspectRatiosMatch.value
    ? sourceFitModes.filter(
      (option) => (
        option.value === "original"
        || option.value === "trim-fit"
        || option.value === "manual"
        || option.value === sourceFit.value
        || option.value === configuredSourceFit.value
      )
    )
    : sourceFitModes;
  return list.map((option) => ({
    value: option.value,
    label: t(option.labelKey),
    title: t(option.titleKey),
  }));
});

const MIN_ZOOM_PERCENT = 25;
const MAX_ZOOM_PERCENT = 1000;

const fitTargetScale = computed(() => {
  const natW = targetNaturalSize.value.width;
  const natH = targetNaturalSize.value.height;
  if (!natW || !natH || leftWellSize.value.width <= 0 || leftWellSize.value.height <= 0) {
    return clamp(Number(zoom.value) || 100, MIN_ZOOM_PERCENT, MAX_ZOOM_PERCENT) / 100;
  }
  const wellW = showTargetHdSideBySide.value && mode.value === "side" && targetWellsWidth.value > 0
    ? Math.max(1, (targetWellsWidth.value - 36 - TARGET_HD_SIDE_GAP) / 2)
    : Math.max(1, leftWellSize.value.width - 28);
  const wellH = Math.max(1, leftWellSize.value.height - 28);
  return Math.min(MAX_ZOOM_PERCENT / 100, Math.max(0.05, Math.min(wellW / natW, wellH / natH)));
});

const maxZoomPercent = computed(() => MAX_ZOOM_PERCENT);

const previewScale = computed(() => {
  const percent = clamp(Number(zoom.value) || 100, MIN_ZOOM_PERCENT, MAX_ZOOM_PERCENT);
  return percent / 100;
});

const originalForegroundBounds = computed(() => {
  if (
    effectiveSourceFit.value !== "original"
    || showInteractiveCropBox.value
    || flagPortAlignLayout.value
  ) {
    return null;
  }
  const bounds = sourceTrimBounds.value;
  const srcW = sourceNaturalSize.value.width;
  const srcH = sourceNaturalSize.value.height;
  if (
    !bounds
    || !srcW
    || !srcH
    || !bounds.width
    || !bounds.height
    || !bounds.imageWidth
    || !bounds.imageHeight
  ) {
    return null;
  }
  const rx = bounds.x / bounds.imageWidth;
  const ry = bounds.y / bounds.imageHeight;
  const rw = bounds.width / bounds.imageWidth;
  const rh = bounds.height / bounds.imageHeight;
  const width = srcW * rw;
  const height = srcH * rh;
  if (width <= 0 || height <= 0) {
    return null;
  }
  const visualRx = savedFlipX.value ? 1 - (rx + rw) : rx;
  return {
    x: visualRx * srcW,
    y: ry * srcH,
    width,
    height,
    centerX: (visualRx + rw / 2) * srcW,
    centerY: (ry + rh / 2) * srcH,
  };
});

const fitSourceScale = computed(() => {
  if (mode.value === "overlay") {
    return fitTargetScale.value;
  }
  const fg = originalForegroundBounds.value;
  const natW = fg ? fg.width : sourceNaturalSize.value.width;
  const natH = fg ? fg.height : sourceNaturalSize.value.height;
  if (!natW || !natH || rightWellSize.value.width <= 0 || rightWellSize.value.height <= 0) {
    return previewScale.value;
  }
  const wellW = Math.max(1, rightWellSize.value.width - 28);
  const wellH = Math.max(1, rightWellSize.value.height - 28);
  return Math.min(MAX_ZOOM_PERCENT / 100, Math.max(0.05, Math.min(wellW / natW, wellH / natH)));
});

const targetRenderScale = computed(() => {
  return fitToView.value ? fitTargetScale.value : previewScale.value;
});

const sourceRenderScale = computed(() => {
  return fitToView.value ? fitSourceScale.value : previewScale.value;
});

const displayedZoomPercent = computed(() => {
  return Math.round(targetRenderScale.value * 100);
});

const targetDisplaySize = computed(() => ({
  width: targetNaturalSize.value.width * targetRenderScale.value,
  height: targetNaturalSize.value.height * targetRenderScale.value,
}));

const sourceOriginalDisplaySize = computed(() => ({
  width: sourceNaturalSize.value.width * sourceRenderScale.value,
  height: sourceNaturalSize.value.height * sourceRenderScale.value,
}));

const effectiveSourceFit = computed(() => {
  if (!showSourceFitControls.value || sourceFit.value === "manual") {
    return "original";
  }
  return sourceFitModes.some((option) => option.value === sourceFit.value)
    ? sourceFit.value
    : "original";
});

const showCoverCrop = computed(() => {
  return Boolean(
    showSourceFitControls.value
      && effectiveSourceFit.value === "cover"
      && targetDisplaySize.value.width
      && targetDisplaySize.value.height
  );
});

function displayStyle(size) {
  return {
    width: `${Math.max(1, Number(size?.width) || 1)}px`,
    height: `${Math.max(1, Number(size?.height) || 1)}px`,
  };
}

function activePan(side) {
  if (mode.value === "overlay") {
    return overlayPan.value;
  }
  return side === "left" ? leftPan.value : rightPan.value;
}

function positionedBoxStyle(size, side) {
  const pan = activePan(side);
  return {
    ...displayStyle(size),
    "--pan-x": `${pan.x}px`,
    "--pan-y": `${pan.y}px`,
  };
}

const targetBoxStyle = computed(() => {
  return positionedBoxStyle(targetDisplaySize.value, "left");
});

const targetHdSideBoxStyle = computed(() => {
  return positionedBoxStyle(targetDisplaySize.value, "left");
});

const isTargetHdSideOverflow = computed(() => {
  if (!showTargetHdSideBySide.value || mode.value !== "side") {
    return false;
  }
  const width = targetWellsWidth.value;
  const boxWidth = targetDisplaySize.value.width;
  if (width <= 0 || boxWidth <= 0) {
    return false;
  }
  return boxWidth * 2 + TARGET_HD_SIDE_GAP + 8 > width;
});

const trimmedCoverLayout = computed(() => {
  if (
    effectiveSourceFit.value !== "cover"
    || !showCoverCrop.value
    || showInteractiveCropBox.value
    || configuredTrimThreshold.value === null
  ) {
    return null;
  }
  const bounds = sourceTrimBounds.value;
  const srcW = sourceNaturalSize.value.width;
  const srcH = sourceNaturalSize.value.height;
  const target = targetDisplaySize.value;
  if (
    !bounds
    || !srcW
    || !srcH
    || !target.width
    || !target.height
    || !bounds.width
    || !bounds.height
    || !bounds.imageWidth
    || !bounds.imageHeight
  ) {
    return null;
  }
  const rx = bounds.x / bounds.imageWidth;
  const ry = bounds.y / bounds.imageHeight;
  const rw = bounds.width / bounds.imageWidth;
  const rh = bounds.height / bounds.imageHeight;
  const visualRx = savedFlipX.value ? 1 - (rx + rw) : rx;
  const trimmedW = srcW * rw;
  const trimmedH = srcH * rh;
  if (trimmedW <= 0 || trimmedH <= 0) {
    return null;
  }
  const scale = Math.max(target.width / trimmedW, target.height / trimmedH);
  const displayWidth = srcW * scale;
  const displayHeight = srcH * scale;
  const centerX = (visualRx + rw / 2) * displayWidth;
  const centerY = (ry + rh / 2) * displayHeight;
  return {
    displayWidth,
    displayHeight,
    centerX,
    centerY,
    offsetX: displayWidth / 2 - centerX,
    offsetY: displayHeight / 2 - centerY,
  };
});

const sourceDisplaySize = computed(() => {
  if (showInteractiveCropBox.value) {
    const scale = manualSourceScale.value;
    return {
      width: sourceNaturalSize.value.width * scale,
      height: sourceNaturalSize.value.height * scale,
    };
  }
  if (flagPortAlignLayout.value) {
    return {
      width: flagPortAlignLayout.value.displayWidth,
      height: flagPortAlignLayout.value.displayHeight,
    };
  }
  const fit = effectiveSourceFit.value;
  if (fit === "original") {
    return sourceOriginalDisplaySize.value;
  }
  if (trimmedCoverLayout.value) {
    return {
      width: trimmedCoverLayout.value.displayWidth,
      height: trimmedCoverLayout.value.displayHeight,
    };
  }
  const target = targetDisplaySize.value;
  if (
    fit === "cover"
    && showCoverCrop.value
    && sourceAspect.value > 0
  ) {
    if (sourceAspect.value > targetAspect.value) {
      return {
        width: target.height * sourceAspect.value,
        height: target.height,
      };
    }
    return {
      width: target.width,
      height: target.width / sourceAspect.value,
    };
  }
  return target;
});

const sourcePreviewBoxStyle = computed(() => {
  const style = positionedBoxStyle(sourceDisplaySize.value, "right");
  if (showInteractiveCropBox.value) {
    const pan = activePan("right");
    const offset = manualCropCenterOffset.value;
    style["--pan-x"] = `${pan.x + offset.x}px`;
    style["--pan-y"] = `${pan.y + offset.y}px`;
  } else if (flagPortAlignLayout.value) {
    const pan = activePan("right");
    style["--pan-x"] = `${pan.x + flagPortAlignLayout.value.offsetX}px`;
    style["--pan-y"] = `${pan.y + flagPortAlignLayout.value.offsetY}px`;
  } else if (trimmedCoverLayout.value) {
    const pan = activePan("right");
    style["--pan-x"] = `${pan.x + trimmedCoverLayout.value.offsetX}px`;
    style["--pan-y"] = `${pan.y + trimmedCoverLayout.value.offsetY}px`;
  } else if (originalForegroundBounds.value) {
    const pan = activePan("right");
    const fg = originalForegroundBounds.value;
    const scale = sourceRenderScale.value;
    const offsetX = (sourceNaturalSize.value.width / 2 - fg.centerX) * scale;
    const offsetY = (sourceNaturalSize.value.height / 2 - fg.centerY) * scale;
    style["--pan-x"] = `${pan.x + offsetX}px`;
    style["--pan-y"] = `${pan.y + offsetY}px`;
  }
  return style;
});

const sourceFitImageStyle = computed(() => {
  if (
    flagPortAlignLayout.value
    || effectiveSourceFit.value !== "trim-fit"
    || showInteractiveCropBox.value
  ) {
    return {};
  }
  const bounds = sourceTrimBounds.value;
  const srcW = sourceNaturalSize.value.width;
  const srcH = sourceNaturalSize.value.height;
  const boxW = targetDisplaySize.value.width;
  const boxH = targetDisplaySize.value.height;
  if (
    !bounds
    || !srcW
    || !srcH
    || !boxW
    || !boxH
    || !bounds.width
    || !bounds.height
    || !bounds.imageWidth
    || !bounds.imageHeight
  ) {
    return {};
  }
  const rx = bounds.x / bounds.imageWidth;
  const ry = bounds.y / bounds.imageHeight;
  const rw = bounds.width / bounds.imageWidth;
  const rh = bounds.height / bounds.imageHeight;
  const trimmedW = srcW * rw;
  const trimmedH = srcH * rh;
  const scale = Math.min(boxW / trimmedW, boxH / trimmedH);
  const visualX = savedFlipX.value
    ? srcW - (srcW * rx + trimmedW)
    : srcW * rx;
  const left = (boxW - trimmedW * scale) / 2 - visualX * scale;
  const top = (boxH - trimmedH * scale) / 2 - (srcH * ry) * scale;
  return {
    inset: "auto",
    left: `${left}px`,
    top: `${top}px`,
    width: `${srcW * scale}px`,
    height: `${srcH * scale}px`,
    objectFit: "fill",
  };
});

const cropWindowStyle = computed(() => {
  const style = displayStyle(targetDisplaySize.value);
  if (trimmedCoverLayout.value) {
    style.left = `${trimmedCoverLayout.value.centerX}px`;
    style.top = `${trimmedCoverLayout.value.centerY}px`;
  }
  return style;
});

function setActivePan(side, next) {
  if (mode.value === "overlay") {
    overlayPan.value = next;
  } else if (side === "left") {
    leftPan.value = next;
  } else {
    rightPan.value = next;
  }
}

function clamp(value, minimum, maximum) {
  return Math.min(maximum, Math.max(minimum, value));
}

function syncTargetWellsWidth() {
  const width = targetWellsContainer.value?.clientWidth || 0;
  if (width > 0) {
    targetWellsWidth.value = width;
  }
  if (leftWell.value) {
    const lw = leftWell.value.clientWidth;
    const lh = leftWell.value.clientHeight;
    if (lw > 0 && lh > 0 && (lw !== leftWellSize.value.width || lh !== leftWellSize.value.height)) {
      leftWellSize.value = { width: lw, height: lh };
    }
  }
  if (rightWell.value) {
    const rw = rightWell.value.clientWidth;
    const rh = rightWell.value.clientHeight;
    if (rw > 0 && rh > 0 && (rw !== rightWellSize.value.width || rh !== rightWellSize.value.height)) {
      rightWellSize.value = { width: rw, height: rh };
    }
  }
}

function toggleFitToView() {
  if (fitToView.value) {
    zoom.value = clamp(Math.round(targetRenderScale.value * 100), MIN_ZOOM_PERCENT, MAX_ZOOM_PERCENT);
    fitToView.value = false;
  } else {
    fitToView.value = true;
    resetPan();
  }
  savePreviewPrefs();
}

function onZoomSliderInput(event) {
  const next = Number(event.target.value);
  if (!Number.isFinite(next)) {
    return;
  }
  fitToView.value = false;
  zoom.value = clamp(next, MIN_ZOOM_PERCENT, MAX_ZOOM_PERCENT);
  savePreviewPrefs();
}

function panTargetRectForWell(side, well) {
  if (!well) {
    return null;
  }
  if (side === "right" && showInteractiveCropBox.value) {
    const cropBox = well.querySelector(".interactive-crop-box");
    if (cropBox) {
      return cropBox.getBoundingClientRect();
    }
  }
  const boxes = Array.from(well.querySelectorAll(".target-preview-box"));
  if (!boxes.length) {
    return null;
  }
  let left = Number.POSITIVE_INFINITY;
  let top = Number.POSITIVE_INFINITY;
  let right = Number.NEGATIVE_INFINITY;
  let bottom = Number.NEGATIVE_INFINITY;
  for (const box of boxes) {
    const rect = box.getBoundingClientRect();
    if (rect.width <= 0 || rect.height <= 0) {
      continue;
    }
    left = Math.min(left, rect.left);
    top = Math.min(top, rect.top);
    right = Math.max(right, rect.right);
    bottom = Math.max(bottom, rect.bottom);
  }
  if (!Number.isFinite(left) || right <= left || bottom <= top) {
    return null;
  }
  return {
    left,
    top,
    right,
    bottom,
    width: right - left,
    height: bottom - top,
  };
}

function startPan(side, event) {
  if ((event.pointerType === "mouse" && event.button !== 0) || event.detail >= 2) {
    return;
  }
  const well = event.currentTarget;
  const startRect = panTargetRectForWell(side, well);
  if (!well || !startRect) {
    return;
  }
  event.preventDefault();
  const startPanOffset = { ...activePan(side) };
  panState = {
    side,
    well,
    pointerId: event.pointerId,
    startX: event.clientX,
    startY: event.clientY,
    startPan: startPanOffset,
    startRect,
  };
  panningSide.value = side;
  well.setPointerCapture?.(event.pointerId);
}

function movePan(event) {
  if (!panState || event.pointerId !== panState.pointerId) {
    return;
  }
  event.preventDefault();
  const wellRect = panState.well.getBoundingClientRect();
  const startRect = panState.startRect;
  const visibleX = Math.min(24, startRect.width / 2);
  const visibleY = Math.min(24, startRect.height / 2);
  const minShiftX = wellRect.left + visibleX - startRect.right;
  const maxShiftX = wellRect.right - visibleX - startRect.left;
  const minShiftY = wellRect.top + visibleY - startRect.bottom;
  const maxShiftY = wellRect.bottom - visibleY - startRect.top;
  const rawShiftX = event.clientX - panState.startX;
  const rawShiftY = event.clientY - panState.startY;
  setActivePan(panState.side, {
    x: panState.startPan.x + clamp(rawShiftX, minShiftX, maxShiftX),
    y: panState.startPan.y + clamp(rawShiftY, minShiftY, maxShiftY),
  });
}

function stopPan(event) {
  if (
    !panState
    || (event?.pointerId !== undefined && event.pointerId !== panState.pointerId)
  ) {
    return;
  }
  const { well, pointerId } = panState;
  panState = null;
  panningSide.value = "";
  if (well.hasPointerCapture?.(pointerId)) {
    well.releasePointerCapture(pointerId);
  }
}

function resetPan() {
  stopPan();
  leftPan.value = { x: 0, y: 0 };
  rightPan.value = { x: 0, y: 0 };
  overlayPan.value = { x: 0, y: 0 };
}

function clampPanForSide(side) {
  if (mode.value === "diff" || panningSide.value || draggingCrop.value) {
    return;
  }
  const well = side === "left" ? leftWell.value : rightWell.value;
  if (!well) {
    return;
  }
  const wellRect = well.getBoundingClientRect();
  const boxRect = panTargetRectForWell(side, well);
  if (
    wellRect.width <= 0
    || wellRect.height <= 0
    || !boxRect
    || boxRect.width <= 0
    || boxRect.height <= 0
  ) {
    return;
  }
  const visibleX = Math.min(24, boxRect.width / 2);
  const visibleY = Math.min(24, boxRect.height / 2);
  let dx = 0;
  if (boxRect.right < wellRect.left + visibleX) {
    dx = wellRect.left + visibleX - boxRect.right;
  } else if (boxRect.left > wellRect.right - visibleX) {
    dx = wellRect.right - visibleX - boxRect.left;
  }
  let dy = 0;
  if (boxRect.bottom < wellRect.top + visibleY) {
    dy = wellRect.top + visibleY - boxRect.bottom;
  } else if (boxRect.top > wellRect.bottom - visibleY) {
    dy = wellRect.bottom - visibleY - boxRect.top;
  }
  if (Math.abs(dx) < 0.5 && Math.abs(dy) < 0.5) {
    return;
  }
  const current = activePan(side);
  setActivePan(side, {
    x: current.x + dx,
    y: current.y + dy,
  });
}

function clampPansToWells() {
  if (mode.value === "overlay") {
    clampPanForSide("left");
    return;
  }
  clampPanForSide("left");
  clampPanForSide("right");
}

function detectLockAspectForCrop(crop) {
  if (!crop || !targetAspect.value) {
    return true;
  }
  const cropAspect = crop.width / crop.height;
  if (Math.abs(cropAspect - targetAspect.value) / targetAspect.value < 0.02) {
    return true;
  }
  const expectedWidth = Math.round(crop.height * targetAspect.value);
  const expectedHeight = Math.round(crop.width / targetAspect.value);
  return Math.abs(expectedWidth - crop.width) <= 1
    || Math.abs(expectedHeight - crop.height) <= 1;
}

function defaultFitForCurrentPair() {
  if (configuredSourceFit.value && configuredSourceFit.value !== "manual") {
    return configuredSourceFit.value;
  }
  return unpairedSourceFit.value === "manual"
    ? "original"
    : unpairedSourceFit.value;
}

function syncManualStateForCurrentPair() {
  if (configuredCrop.value) {
    if (sourceFit.value !== "manual") {
      previousSourceFit.value = sourceFit.value;
    }
    sourceFit.value = "manual";
    draftCrop.value = { ...configuredCrop.value };
    lockCropAspect.value = detectLockAspectForCrop(configuredCrop.value);
    draftDirty.value = false;
    return;
  }
  draftDirty.value = false;
  if (isManualFit.value && manualEnteredByUser.value && props.pair) {
    draftCrop.value = computeAutoCropRect();
    lockCropAspect.value = true;
    return;
  }
  const targetFit = defaultFitForCurrentPair();
  sourceFit.value = targetFit;
  previousSourceFit.value = targetFit;
  draftCrop.value = null;
  lockCropAspect.value = true;
}

function ensureManualCropInitialized() {
  if (configuredCrop.value && !draftDirty.value) {
    lockCropAspect.value = detectLockAspectForCrop(configuredCrop.value);
  }
  if (!isManualFit.value || draftDirty.value || draftCrop.value) {
    return;
  }
  draftCrop.value = configuredCrop.value
    ? { ...configuredCrop.value }
    : computeAutoCropRect();
  lockCropAspect.value = detectLockAspectForCrop(draftCrop.value);
}

function handleTargetLoad() {
  syncNaturalSizes();
  syncTargetBlackBorder();
  ensureManualCropInitialized();
  void updateDiff();
  void nextTick(() => {
    updateCropPreviewCanvas();
    clampPansToWells();
  });
}

function handleSourceLoad() {
  syncNaturalSizes();
  syncSourceTrimBounds();
  ensureManualCropInitialized();
  void updateDiff();
  void nextTick(() => {
    updateCropPreviewCanvas();
    clampPansToWells();
  });
}

function normalizeCropRect(rect) {
  let x = Math.round(Number(rect.x) || 0);
  let y = Math.round(Number(rect.y) || 0);
  let width = Math.max(1, Math.round(Number(rect.width) || 1));
  let height = Math.max(1, Math.round(Number(rect.height) || 1));
  const maxW = sourceNaturalSize.value.width;
  const maxH = sourceNaturalSize.value.height;
  if (!allowsNegativeCrop.value && maxW > 0 && maxH > 0) {
    x = clamp(x, 0, Math.max(0, maxW - 1));
    y = clamp(y, 0, Math.max(0, maxH - 1));
    width = clamp(width, 1, Math.max(1, maxW - x));
    height = clamp(height, 1, Math.max(1, maxH - y));
  }
  return { x, y, width, height };
}

function extractCropProbePixels(image, flipX) {
  const width = image?.naturalWidth || image?.width || 0;
  const height = image?.naturalHeight || image?.height || 0;
  if (!width || !height) {
    return null;
  }
  const canvas = document.createElement("canvas");
  canvas.width = width;
  canvas.height = height;
  const context = canvas.getContext("2d", { willReadFrequently: true });
  if (flipX) {
    context.translate(width, 0);
    context.scale(-1, 1);
  }
  context.drawImage(image, 0, 0);
  return {
    width,
    height,
    data: context.getImageData(0, 0, width, height).data,
  };
}

function alphaBoundsForCrop(data, width, height, threshold) {
  let left = width;
  let top = height;
  let right = -1;
  let bottom = -1;
  for (let y = 0; y < height; ++y) {
    for (let x = 0; x < width; ++x) {
      if (data[(y * width + x) * 4 + 3] <= threshold) continue;
      if (x < left) left = x;
      if (y < top) top = y;
      if (x > right) right = x;
      if (y > bottom) bottom = y;
    }
  }
  if (right < left || bottom < top) return null;
  return { x: left, y: top, width: right - left + 1, height: bottom - top + 1 };
}

function bodyBoundsForCrop(data, width, height) {
  let threshold = 200;
  let bounds = alphaBoundsForCrop(data, width, height, threshold);
  if (!bounds) {
    threshold = 16;
    bounds = alphaBoundsForCrop(data, width, height, threshold);
  }
  if (!bounds) {
    threshold = 0;
    bounds = alphaBoundsForCrop(data, width, height, threshold);
  }
  if (!bounds) return null;
  const bw = bounds.width;
  const bh = bounds.height;
  const visited = new Uint8Array(bw * bh);
  const components = [];
  let largestArea = 0;
  let largestRect = null;
  const stack = [];
  for (let y = 0; y < bh; ++y) {
    for (let x = 0; x < bw; ++x) {
      const start = y * bw + x;
      if (visited[start]) continue;
      const ix = bounds.x + x;
      const iy = bounds.y + y;
      if (data[(iy * width + ix) * 4 + 3] <= threshold) continue;
      let area = 0;
      let minX = ix;
      let minY = iy;
      let maxX = ix;
      let maxY = iy;
      stack.length = 0;
      stack.push(start);
      visited[start] = 1;
      while (stack.length) {
        const pos = stack.pop();
        const px = pos % bw;
        const py = (pos - px) / bw;
        const cx = bounds.x + px;
        const cy = bounds.y + py;
        if (cx < minX) minX = cx;
        if (cy < minY) minY = cy;
        if (cx > maxX) maxX = cx;
        if (cy > maxY) maxY = cy;
        area += 1;
        for (let dy = -1; dy <= 1; ++dy) {
          for (let dx = -1; dx <= 1; ++dx) {
            if (dx === 0 && dy === 0) continue;
            const nx = px + dx;
            const ny = py + dy;
            if (nx < 0 || nx >= bw || ny < 0 || ny >= bh) continue;
            const next = ny * bw + nx;
            if (visited[next]) continue;
            const ncx = bounds.x + nx;
            const ncy = bounds.y + ny;
            if (data[(ncy * width + ncx) * 4 + 3] <= threshold) continue;
            visited[next] = 1;
            stack.push(next);
          }
        }
      }
      const rect = {
        x: minX,
        y: minY,
        width: maxX - minX + 1,
        height: maxY - minY + 1,
      };
      components.push({ area, rect });
      if (area > largestArea) {
        largestArea = area;
        largestRect = rect;
      }
    }
  }
  const minArea = Math.max(4, Math.floor(largestArea / 20));
  let left = width;
  let top = height;
  let right = -1;
  let bottom = -1;
  for (const component of components) {
    if (component.area >= minArea) {
      left = Math.min(left, component.rect.x);
      top = Math.min(top, component.rect.y);
      right = Math.max(right, component.rect.x + component.rect.width - 1);
      bottom = Math.max(bottom, component.rect.y + component.rect.height - 1);
    }
  }
  if (right >= left && bottom >= top) {
    return { x: left, y: top, width: right - left + 1, height: bottom - top + 1 };
  }
  return largestRect;
}

function computeAutoCropRect() {
  const srcW = sourceNaturalSize.value.width;
  const srcH = sourceNaturalSize.value.height;
  const tgtW = targetNaturalSize.value.width;
  const tgtH = targetNaturalSize.value.height;
  if (!srcW || !srcH) {
    return null;
  }
  if (leftImage.value?.complete && rightImage.value?.complete && tgtW && tgtH) {
    const flipX = cropFlipX.value;
    const guidePixels = extractCropProbePixels(leftImage.value, false);
    const sourcePixels = extractCropProbePixels(rightImage.value, flipX);
    if (guidePixels && sourcePixels) {
      const guideBody = bodyBoundsForCrop(
        guidePixels.data,
        guidePixels.width,
        guidePixels.height
      );
      const sourceBody = bodyBoundsForCrop(
        sourcePixels.data,
        sourcePixels.width,
        sourcePixels.height
      );
      if (guideBody && sourceBody) {
        const baseScale = Math.min(
          guideBody.width / sourceBody.width,
          guideBody.height / sourceBody.height
        );
        if (baseScale > 0) {
          const guideAnchorX = guideBody.x + guideBody.width / 2;
          const guideAnchorY = guideBody.y + guideBody.height;
          const sourceAnchorX = sourceBody.x + sourceBody.width / 2;
          const sourceAnchorY = sourceBody.y + sourceBody.height;
          const width = Math.max(1, Math.round(tgtW / baseScale));
          const height = Math.max(1, Math.round(tgtH / baseScale));
          const orientedX = Math.round(sourceAnchorX - guideAnchorX / baseScale);
          const orientedY = Math.round(sourceAnchorY - guideAnchorY / baseScale);
          const rawX = flipX ? srcW - (orientedX + width) : orientedX;
          return normalizeCropRect({ x: rawX, y: orientedY, width, height });
        }
      }
    }
  }
  const aspect = tgtW && tgtH ? tgtW / tgtH : 1;
  let width = Math.min(srcW, Math.round(srcH * aspect));
  let height = Math.min(srcH, Math.round(width / aspect));
  return normalizeCropRect({
    x: Math.round((srcW - width) / 2),
    y: Math.round((srcH - height) / 2),
    width: Math.max(1, width),
    height: Math.max(1, height),
  });
}

function setDraftCrop(rect) {
  draftCrop.value = normalizeCropRect(rect);
  draftDirty.value = true;
  void nextTick(updateCropPreviewCanvas);
}

function autoFitCrop() {
  if (!props.pair) {
    return;
  }
  const computedRect = computeAutoCropRect();
  if (!computedRect) {
    return;
  }
  setDraftCrop(computedRect);
}

function updateCropField(field, rawValue) {
  const base = activeCrop.value || computeAutoCropRect();
  if (!base) {
    return;
  }
  const numeric = Math.round(Number(rawValue));
  if (!Number.isFinite(numeric)) {
    return;
  }
  const next = { ...base, [field]: numeric };
  if (
    lockCropAspect.value
    && targetAspect.value > 0
    && (field === "width" || field === "height")
  ) {
    if (field === "width") {
      next.height = Math.max(1, Math.round(Math.max(1, next.width) / targetAspect.value));
    } else {
      next.width = Math.max(1, Math.round(Math.max(1, next.height) * targetAspect.value));
    }
  }
  setDraftCrop(next);
}

const BLACK_BORDER_ALPHA_THRESHOLD = 128;
const BLACK_BORDER_COLOR_THRESHOLD = 24;

function detectStraightBlackBorderFromImage(image) {
  const probe = extractCropProbePixels(image, false);
  if (!probe) {
    return null;
  }
  const { width, height, data } = probe;
  let bx0 = width;
  let by0 = height;
  let bx1 = 0;
  let by1 = 0;
  for (let y = 0; y < height; ++y) {
    for (let x = 0; x < width; ++x) {
      const alpha = data[(y * width + x) * 4 + 3];
      if (alpha < BLACK_BORDER_ALPHA_THRESHOLD) {
        continue;
      }
      if (x < bx0) bx0 = x;
      if (y < by0) by0 = y;
      if (x + 1 > bx1) bx1 = x + 1;
      if (y + 1 > by1) by1 = y + 1;
    }
  }
  if (bx1 <= bx0 || by1 <= by0) {
    return {
      boundsLeft: 0,
      boundsTop: 0,
      boundsRight: 0,
      boundsBottom: 0,
      left: 0,
      right: 0,
      top: 0,
      bottom: 0,
      hasBorder: false,
    };
  }

  const boxWidth = bx1 - bx0;
  const boxHeight = by1 - by0;
  if (boxWidth < 3 || boxHeight < 3) {
    return {
      boundsLeft: bx0,
      boundsTop: by0,
      boundsRight: bx1,
      boundsBottom: by1,
      left: 0,
      right: 0,
      top: 0,
      bottom: 0,
      hasBorder: false,
    };
  }

  const isBlackPixel = (x, y) => {
    const offset = (y * width + x) * 4;
    return data[offset + 3] >= BLACK_BORDER_ALPHA_THRESHOLD
      && data[offset] <= BLACK_BORDER_COLOR_THRESHOLD
      && data[offset + 1] <= BLACK_BORDER_COLOR_THRESHOLD
      && data[offset + 2] <= BLACK_BORDER_COLOR_THRESHOLD;
  };
  const isBlackRow = (y) => {
    for (let x = bx0; x < bx1; ++x) {
      if (!isBlackPixel(x, y)) {
        return false;
      }
    }
    return true;
  };
  const isBlackColumn = (x) => {
    for (let y = by0; y < by1; ++y) {
      if (!isBlackPixel(x, y)) {
        return false;
      }
    }
    return true;
  };

  const maxHorizontal = Math.floor(boxWidth / 3);
  const maxVertical = Math.floor(boxHeight / 3);

  let top = 0;
  while (top < maxVertical && isBlackRow(by0 + top)) {
    top += 1;
  }
  let bottom = 0;
  while (bottom < maxVertical && top + bottom < boxHeight && isBlackRow(by1 - 1 - bottom)) {
    bottom += 1;
  }
  let left = 0;
  while (left < maxHorizontal && isBlackColumn(bx0 + left)) {
    left += 1;
  }
  let right = 0;
  while (right < maxHorizontal && left + right < boxWidth && isBlackColumn(bx1 - 1 - right)) {
    right += 1;
  }

  if (left + right >= boxWidth || top + bottom >= boxHeight) {
    return {
      boundsLeft: bx0,
      boundsTop: by0,
      boundsRight: bx1,
      boundsBottom: by1,
      left: 0,
      right: 0,
      top: 0,
      bottom: 0,
      hasBorder: false,
    };
  }

  return {
    boundsLeft: bx0,
    boundsTop: by0,
    boundsRight: bx1,
    boundsBottom: by1,
    left,
    right,
    top,
    bottom,
    hasBorder: left > 0 || right > 0 || top > 0 || bottom > 0,
  };
}

function syncTargetBlackBorder() {
  if (!leftImage.value?.complete || !leftImage.value.naturalWidth || !leftImage.value.naturalHeight) {
    detectedTargetBlackBorder.value = null;
    return;
  }
  detectedTargetBlackBorder.value = detectStraightBlackBorderFromImage(leftImage.value);
}

function computeTrimBoundsFromImage(image, threshold) {
  const isCanvas = typeof HTMLCanvasElement !== "undefined" && image instanceof HTMLCanvasElement;
  const width = image?.naturalWidth || image?.width || 0;
  const height = image?.naturalHeight || image?.height || 0;
  if ((!isCanvas && !image?.complete) || !width || !height) {
    return null;
  }
  try {
    const probe = extractCropProbePixels(image, false);
    if (!probe) {
      return null;
    }
    const bounds = alphaBoundsForCrop(
      probe.data,
      probe.width,
      probe.height,
      threshold
    );
    return bounds
      ? {
        ...bounds,
        imageWidth: probe.width,
        imageHeight: probe.height,
      }
      : null;
  } catch {
    return null;
  }
}

function syncSourceTrimBounds() {
  const needsCutoutProbe =
    effectiveSourceFit.value === "trim-fit"
    || configuredTrimThreshold.value !== null;
  const needsTrimBounds =
    needsCutoutProbe
    || effectiveSourceFit.value === "original";
  const requestId = ++trimBoundsRequestId;
  if (!needsTrimBounds) {
    sourceTrimBounds.value = null;
    return;
  }
  const threshold = needsCutoutProbe
    ? activeTrimThreshold.value
    : DEFAULT_TRIM_THRESHOLD;
  if (needsCutoutProbe && hasCutout.value && !showCutout.value && previewRight.value) {
    const probeImage = new Image();
    probeImage.onload = () => {
      if (requestId !== trimBoundsRequestId) {
        return;
      }
      sourceTrimBounds.value = computeTrimBoundsFromImage(probeImage, threshold);
    };
    probeImage.onerror = () => {
      if (requestId !== trimBoundsRequestId) {
        return;
      }
      sourceTrimBounds.value = computeTrimBoundsFromImage(rightImage.value, threshold);
    };
    probeImage.src = api.cutoutUrl(
      previewRight.value,
      displayRightFrame.value
    );
    return;
  }
  const detected = computeTrimBoundsFromImage(rightImage.value, threshold);
  sourceTrimBounds.value = detected || (
    !needsCutoutProbe ? computeTrimBoundsFromImage(rightImage.value, 0) : null
  );
}

function toggleFlipX() {
  if (!props.pair) {
    return;
  }
  emit("update-process", {
    flipX: !savedFlipX.value,
  });
  void nextTick(updateCropPreviewCanvas);
}

function toggleTrim() {
  if (!props.pair) {
    return;
  }
  if (savedTrimEnabled.value) {
    emit("update-process", {
      trim: false,
      toastMessage: t("toastTrimOff"),
    });
    return;
  }
  emit("update-process", {
    trim: DEFAULT_TRIM_THRESHOLD,
    crop: null,
    toastMessage: t("toastTrimOn", { threshold: DEFAULT_TRIM_THRESHOLD }),
  });
}

function onTrimThresholdInput(rawValue) {
  if (!props.pair) {
    return;
  }
  const text = String(rawValue ?? "").trim();
  if (!text) {
    return;
  }
  const parsed = Number(text);
  if (!Number.isInteger(parsed) || parsed < 0 || parsed > 255) {
    return;
  }
  if (parsed === configuredTrimThreshold.value) {
    return;
  }
  emit("update-process", {
    trim: parsed,
  });
}

function updateTrimThreshold(rawValue) {
  if (!props.pair) {
    return;
  }
  const parsed = Number(rawValue);
  const clamped = Number.isFinite(parsed)
    ? Math.max(0, Math.min(255, Math.round(parsed)))
    : DEFAULT_TRIM_THRESHOLD;
  if (clamped === configuredTrimThreshold.value) {
    return;
  }
  emit("update-process", {
    trim: clamped,
  });
}

function toggleKeepBlackBorder() {
  if (!props.pair) {
    return;
  }
  syncTargetBlackBorder();
  const nextValue = !savedKeepBlackBorder.value;
  const border = detectedTargetBlackBorder.value;
  let toastMessage = t("toastBlackBorderOff");
  if (nextValue) {
    if (border?.hasBorder) {
      toastMessage = t("toastBlackBorderOn", {
        top: border.top,
        bottom: border.bottom,
        left: border.left,
        right: border.right,
      });
    } else {
      toastMessage = t("toastBlackBorderNone");
    }
  }
  emit("update-process", {
    keepBlackBorder: nextValue,
    toastMessage,
  });
  void nextTick(updateCropPreviewCanvas);
}

function selectBlackBorderMode(nextMode) {
  if (!props.pair || !savedKeepBlackBorder.value || nextMode === savedBlackBorderMode.value) {
    return;
  }
  const label = nextMode === "original"
    ? t("blackBorderModeOriginal")
    : t("blackBorderModeColor");
  emit("update-process", {
    blackBorderMode: nextMode,
    toastMessage: t("toastBlackBorderMode", { label }),
  });
}

function updateBlackBorderColor(rawColor) {
  if (!props.pair || !savedKeepBlackBorder.value) {
    return;
  }
  const color = String(rawColor || "").trim().toLowerCase();
  if (!/^#[0-9a-f]{6}$/.test(color) || color === savedBlackBorderColor.value) {
    return;
  }
  emit("update-process", {
    blackBorderMode: "color",
    blackBorderColor: color,
  });
}

function toggleH3Shadow() {
  if (!props.pair) {
    return;
  }
  const nextMode = isH3ShadowEnabled.value ? "off" : "auto";
  if (nextMode !== "off") {
    showH3ShadowPanel.value = true;
  }
  const applyToAnimation = animationPairCount.value > 1;
  emit("update-process", {
    shadowMode: nextMode,
    applyToAnimation,
    toastMessage: nextMode === "off"
      ? (applyToAnimation ? t("toastShadowOffAnim") : t("toastShadowOff"))
      : (applyToAnimation
        ? t("toastShadowModeAnim", { label: t("shadowAuto") })
        : t("toastShadowMode", { label: t("shadowAuto") })),
  });
}

function selectShadowMode(nextMode) {
  if (!props.pair || nextMode === savedShadowMode.value) {
    return;
  }
  const option = shadowModeOptions.value.find((item) => item.value === nextMode);
  const label = option ? option.label : nextMode;
  const applyToAnimation = animationPairCount.value > 1;
  emit("update-process", {
    shadowMode: nextMode,
    applyToAnimation,
    toastMessage: applyToAnimation
      ? t("toastShadowModeAnim", { label })
      : t("toastShadowMode", { label }),
  });
}

function clearDraftCrop() {
  if (!props.pair) {
    return;
  }
  draftCrop.value = null;
  draftDirty.value = true;
  void nextTick(updateCropPreviewCanvas);
}

function saveManualCrop(applyToAnimation = false) {
  if (!props.pair) {
    return;
  }
  const cropToSave = draftCrop.value ? normalizeCropRect(draftCrop.value) : null;
  draftCrop.value = cropToSave;
  draftDirty.value = false;
  manualEnteredByUser.value = Boolean(cropToSave);
  emit("update-process", {
    crop: cropToSave,
    ...(cropToSave ? { fit: null } : {}),
    ...(applyToAnimation
      ? {
        flipX: savedFlipX.value,
        keepBlackBorder: savedKeepBlackBorder.value,
        ...(savedKeepBlackBorder.value
          ? {
            blackBorderMode: savedBlackBorderMode.value,
            blackBorderColor: savedBlackBorderColor.value,
          }
          : {}),
        ...(isH3ShadowEnabled.value ? { shadowMode: savedShadowMode.value } : {}),
      }
      : {}),
    applyToAnimation,
    toastMessage: applyToAnimation
      ? (cropToSave
        ? t("toastCropSavedAnim")
        : t("toastCropClearedAnim"))
      : (cropToSave
        ? t("toastCropSaved")
        : t("toastCropCleared")),
  });
  void nextTick(updateCropPreviewCanvas);
}

function cancelManualCrop() {
  stopCropDrag();
  manualEnteredByUser.value = false;
  draftCrop.value = configuredCrop.value ? { ...configuredCrop.value } : null;
  lockCropAspect.value = detectLockAspectForCrop(draftCrop.value);
  draftDirty.value = false;
  if (!configuredCrop.value) {
    sourceFit.value = defaultFitForCurrentPair();
  }
  void nextTick(updateCropPreviewCanvas);
}

function startCropDrag(handle, event) {
  if (event.pointerType === "mouse" && event.button !== 0) {
    return;
  }
  if (!activeCrop.value) {
    return;
  }
  event.preventDefault();
  event.stopPropagation();
  const target = event.currentTarget;
  const currentScale = Math.max(0.01, manualSourceScale.value);
  const currentOffset = manualCropCenterOffset.value;
  cropDragViewLock.value = {
    scale: currentScale,
    offsetX: currentOffset.x,
    offsetY: currentOffset.y,
  };
  cropDragState = {
    handle,
    target,
    pointerId: event.pointerId,
    startClientX: event.clientX,
    startClientY: event.clientY,
    startRect: { ...activeCrop.value },
    scale: currentScale,
  };
  draggingCrop.value = true;
  target?.setPointerCapture?.(event.pointerId);
}

function moveCropDrag(event) {
  if (!cropDragState || event.pointerId !== cropDragState.pointerId) {
    return;
  }
  event.preventDefault();
  event.stopPropagation();
  const scale = Math.max(0.01, cropDragState.scale || manualSourceScale.value);
  const dx = Math.round((event.clientX - cropDragState.startClientX) / scale);
  const dy = Math.round((event.clientY - cropDragState.startClientY) / scale);
  const start = flipCropX(cropDragState.startRect);
  const handle = cropDragState.handle;
  let { x, y, width, height } = start;

  if (handle === "move") {
    x = start.x + dx;
    y = start.y + dy;
  } else {
    const startRight = start.x + start.width;
    const startBottom = start.y + start.height;
    let nextLeft = start.x;
    let nextTop = start.y;
    let nextRight = startRight;
    let nextBottom = startBottom;
    if (handle.includes("w")) nextLeft = Math.min(startRight - 1, start.x + dx);
    if (handle.includes("e")) nextRight = Math.max(start.x + 1, startRight + dx);
    if (handle.includes("n")) nextTop = Math.min(startBottom - 1, start.y + dy);
    if (handle.includes("s")) nextBottom = Math.max(start.y + 1, startBottom + dy);

    width = Math.max(1, nextRight - nextLeft);
    height = Math.max(1, nextBottom - nextTop);
    if (lockCropAspect.value && targetAspect.value > 0) {
      const aspect = targetAspect.value;
      if (handle === "e" || handle === "w") {
        const newH = Math.max(1, Math.round(width / aspect));
        nextTop = Math.round(start.y + (start.height - newH) / 2);
        height = newH;
      } else if (handle === "n" || handle === "s") {
        const newW = Math.max(1, Math.round(height * aspect));
        nextLeft = Math.round(start.x + (start.width - newW) / 2);
        width = newW;
      } else {
        const widthRatio = Math.abs(width - start.width) / Math.max(1, start.width);
        const heightRatio = Math.abs(height - start.height) / Math.max(1, start.height);
        if (widthRatio >= heightRatio) {
          height = Math.max(1, Math.round(width / aspect));
        } else {
          width = Math.max(1, Math.round(height * aspect));
        }
        if (handle.includes("w")) nextLeft = startRight - width;
        if (handle.includes("n")) nextTop = startBottom - height;
      }
    }
    x = nextLeft;
    y = nextTop;
  }
  draftCrop.value = normalizeCropRect(flipCropX({ x, y, width, height }));
  draftDirty.value = true;
  void nextTick(updateCropPreviewCanvas);
}

function stopCropDrag(event) {
  if (
    !cropDragState
    || (event?.pointerId !== undefined && event.pointerId !== cropDragState.pointerId)
  ) {
    return;
  }
  const { target, pointerId } = cropDragState;
  cropDragState = null;
  draggingCrop.value = false;
  cropDragViewLock.value = null;
  if (target?.hasPointerCapture?.(pointerId)) {
    target.releasePointerCapture(pointerId);
  }
}

function updateCropPreviewCanvas() {
  const canvas = cropOverlayCanvas.value;
  const origImg = rightImage.value;
  const crop = activeCrop.value;
  const tgtW = targetNaturalSize.value.width;
  const tgtH = targetNaturalSize.value.height;
  const origSrcW = origImg?.naturalWidth || 0;
  const origSrcH = origImg?.naturalHeight || 0;
  if (!canvas || !origImg?.complete || !crop || !tgtW || !tgtH || !origSrcW || !origSrcH) {
    return;
  }
  const sourceAsset = ensureLeftEditorSourceImage(showCutout.value && hasCutout.value);
  const drawSrc = sourceAsset?.image || origImg;
  const srcW = drawSrc.naturalWidth || drawSrc.width || origSrcW;
  const srcH = drawSrc.naturalHeight || drawSrc.height || origSrcH;
  if (!srcW || !srcH) {
    return;
  }

  const hdRatioX = srcW / origSrcW;
  const hdRatioY = srcH / origSrcH;
  const maxScale = Math.max(
    1,
    Math.min(MAX_EDITOR_CANVAS_DIM / tgtW, MAX_EDITOR_CANVAS_DIM / tgtH),
  );
  const neededScale = Math.max(
    PLACEMENT_MOVE_SCALE,
    (crop.width * hdRatioX) / tgtW,
    (crop.height * hdRatioY) / tgtH,
  );
  const renderScale = Math.min(maxScale, neededScale);
  const canvasW = Math.max(1, Math.round(tgtW * renderScale));
  const canvasH = Math.max(1, Math.round(tgtH * renderScale));
  canvas.width = canvasW;
  canvas.height = canvasH;
  leftEditorPreviewMeta.value = {
    isHd: Boolean(sourceAsset?.isHd),
    scale: sourceAsset?.isHd ? Number(rightHdInfo.value.scale || 0) : 0,
    canvasWidth: canvasW,
    canvasHeight: canvasH,
  };
  const context = canvas.getContext("2d");
  context.clearRect(0, 0, canvasW, canvasH);
  const smooth = isSmoothPreviewRendering();
  context.imageSmoothingEnabled = smooth;
  if (smooth) {
    context.imageSmoothingQuality = "high";
  }

  const bgImg = ensureLoadedResourceBgImage(savedBackground.value);
  if (bgImg) {
    drawImageCover(context, bgImg, 0, 0, canvasW, canvasH);
  }

  const flipX = cropFlipX.value;
  const scaledCropX = crop.x * hdRatioX;
  const scaledCropY = crop.y * hdRatioY;
  const scaledCropW = crop.width * hdRatioX;
  const scaledCropH = crop.height * hdRatioY;
  const orientedCropX = flipX ? srcW - (scaledCropX + scaledCropW) : scaledCropX;
  const orientedCropY = scaledCropY;
  const clipLeft = Math.max(0, orientedCropX);
  const clipTop = Math.max(0, orientedCropY);
  const clipRight = Math.min(srcW, orientedCropX + scaledCropW);
  const clipBottom = Math.min(srcH, orientedCropY + scaledCropH);
  if (clipRight <= clipLeft || clipBottom <= clipTop) {
    return;
  }
  const oriented = document.createElement("canvas");
  oriented.width = srcW;
  oriented.height = srcH;
  const orientedContext = oriented.getContext("2d");
  if (flipX) {
    orientedContext.translate(srcW, 0);
    orientedContext.scale(-1, 1);
  }
  orientedContext.drawImage(drawSrc, 0, 0, srcW, srcH);
  if (
    savedShadowMode.value === "none"
    || savedShadowMode.value === "auto"
    || savedShadowMode.value === "guide"
  ) {
    stripH3ShadowOnCanvas(oriented);
  }

  let scaleX;
  let scaleY;
  let fittedLeft;
  let fittedTop;
  if (isAspectFitCrop.value) {
    const scale = Math.min(canvasW / scaledCropW, canvasH / scaledCropH);
    scaleX = scale;
    scaleY = scale;
    fittedLeft = (canvasW - scaledCropW * scale) / 2;
    fittedTop = (canvasH - scaledCropH * scale) / 2;
  } else {
    scaleX = canvasW / scaledCropW;
    scaleY = canvasH / scaledCropH;
    fittedLeft = 0;
    fittedTop = 0;
  }
  context.drawImage(
    oriented,
    clipLeft,
    clipTop,
    clipRight - clipLeft,
    clipBottom - clipTop,
    fittedLeft + (clipLeft - orientedCropX) * scaleX,
    fittedTop + (clipTop - orientedCropY) * scaleY,
    (clipRight - clipLeft) * scaleX,
    (clipBottom - clipTop) * scaleY
  );
}

function syncNaturalSizes() {
  if (
    leftImage.value?.complete
    && leftImage.value.naturalWidth
    && leftImage.value.naturalHeight
  ) {
    targetNaturalSize.value = {
      width: leftImage.value.naturalWidth,
      height: leftImage.value.naturalHeight,
    };
  }
  if (
    rightImage.value?.complete
    && rightImage.value.naturalWidth
    && rightImage.value.naturalHeight
  ) {
    sourceNaturalSize.value = {
      width: rightImage.value.naturalWidth,
      height: rightImage.value.naturalHeight,
    };
  }
}

function applySourceFitSelection(fit) {
  if (fit === "manual") {
    if (!props.pair) {
      return;
    }
    if (sourceFit.value !== "manual") {
      previousSourceFit.value = sourceFit.value;
    }
    manualEnteredByUser.value = true;
    sourceFit.value = "manual";
    draftCrop.value = configuredCrop.value
      ? { ...configuredCrop.value }
      : computeAutoCropRect();
    lockCropAspect.value = detectLockAspectForCrop(draftCrop.value);
    draftDirty.value = false;
    void nextTick(updateCropPreviewCanvas);
    return;
  }
  stopCropDrag();
  manualEnteredByUser.value = false;
  sourceFit.value = fit;
  previousSourceFit.value = fit;
  draftDirty.value = false;
  if (!props.pair) {
    draftCrop.value = null;
    unpairedSourceFit.value = fit;
    try {
      localStorage.setItem("defPairing.sourceFitV2", fit);
    } catch {
      // The selected fit remains active when storage is unavailable.
    }
    return;
  }
  const processFit = PROCESS_FIT_BY_MODE[fit];
  if (!processFit) {
    draftCrop.value = configuredCrop.value ? { ...configuredCrop.value } : null;
    return;
  }
  draftCrop.value = null;
  const nextTrim = fit === "trim-fit"
    ? (configuredTrimThreshold.value ?? DEFAULT_TRIM_THRESHOLD)
    : false;
  if (configuredSourceFit.value !== fit || Boolean(configuredCrop.value)) {
    const option = sourceFitModes.find((item) => item.value === fit);
    emit("update-process", {
      fit: processFit,
      trim: nextTrim,
      crop: null,
      toastMessage: option ? t("toastSwitchedMode", { label: t(option.labelKey) }) : "",
    });
  }
}

function selectSourceFit(fit) {
  if (
    fit !== "manual"
    && isManualFit.value
    && hasPendingManualChanges.value
    && typeof props.guardUnsaved === "function"
  ) {
    props.guardUnsaved(() => applySourceFitSelection(fit));
    return;
  }
  applySourceFitSelection(fit);
}

function selectCutoutMode(mode) {
  if (props.pair) {
    emit("cutout-mode", mode);
  }
}

function applyPasteConfig() {
  stopCropDrag();
  stopPlacementDrag();
  manualEnteredByUser.value = false;
  draftDirty.value = false;
  compositeDirty.value = false;
  emit("paste-config");
}

function handlePasteConfig() {
  if (hasUnsavedChanges.value && typeof props.guardUnsaved === "function") {
    props.guardUnsaved(applyPasteConfig);
    return;
  }
  applyPasteConfig();
}

function roundPlacementNumber(value, step = 0.01) {
  const n = Number(value);
  if (!Number.isFinite(n)) {
    return 0;
  }
  const rounded = Math.round(n / step) * step;
  const fixed = Math.round(rounded * 1000) / 1000;
  return Math.abs(fixed) < 1e-6 ? 0 : fixed;
}

function normalizePlacementEntry(raw) {
  if (!raw || typeof raw !== "object") {
    return null;
  }
  const width = roundPlacementNumber(raw.width);
  const height = roundPlacementNumber(raw.height);
  if (width <= 0 || height <= 0) {
    return null;
  }
  const entry = {
    x: roundPlacementNumber(raw.x ?? 0),
    y: roundPlacementNumber(raw.y ?? 0),
    width: Math.max(0.25, width),
    height: Math.max(0.25, height),
  };
  if (typeof raw.fit === "string" && raw.fit.trim()) {
    entry.fit = raw.fit.trim().toUpperCase();
  }
  if (raw.flipX === true) {
    entry.flipX = true;
  }
  if (raw.flipY === true) {
    entry.flipY = true;
  }
  const rotate = roundPlacementNumber(raw.rotate ?? 0, 0.1);
  if (Math.abs(rotate) > 1e-4) {
    entry.rotate = rotate;
  }
  const opacity = Number(raw.opacity);
  if (Number.isFinite(opacity) && opacity >= 0 && opacity < 0.999) {
    entry.opacity = Math.round(Math.max(0, Math.min(1, opacity)) * 100) / 100;
  }
  // Preserve forward-compatible fields (part, source, crop, steps, etc.).
  for (const key of ["part", "source", "crop", "steps"]) {
    if (Object.prototype.hasOwnProperty.call(raw, key) && raw[key] !== undefined && raw[key] !== "") {
      entry[key] = JSON.parse(JSON.stringify(raw[key]));
    }
  }
  return entry;
}

const configuredPlacements = computed(() => {
  const rawList = props.pair?.process?.placements;
  if (!Array.isArray(rawList)) {
    return [];
  }
  return rawList.map(normalizePlacementEntry).filter(Boolean);
});

const configuredCompositeBackground = computed(() => {
  const bg = savedBackground.value;
  const lower = bg.toLowerCase();
  if (lower === "clean-target" || lower === "target") {
    return "clean-target";
  }
  return bg;
});

const compositeLayerCount = computed(() => {
  if (showCompositeEditor.value || compositeDirty.value) {
    return draftPlacements.value.length;
  }
  return configuredPlacements.value.length;
});

const showCompositePreviewOverlay = computed(() => {
  return Boolean(
    props.pair
    && mode.value !== "diff"
    && showCompositeEditor.value
    && showCompositeOverlay.value
    && draftPlacements.value.length > 0
    && targetNaturalSize.value.width > 0
    && targetNaturalSize.value.height > 0
  );
});

const showCompositeInteractiveBoxes = computed(() => {
  return Boolean(
    !isMultiSelect.value
    && props.pair
    && mode.value !== "diff"
    && showCompositeEditor.value
    && showCompositeBoxes.value
    && draftPlacements.value.length > 0
    && targetNaturalSize.value.width > 0
    && targetNaturalSize.value.height > 0
  );
});

function syncCompositeStateForCurrentPair() {
  stopPlacementDrag();
  draftPlacements.value = configuredPlacements.value.map((item) => ({ ...item }));
  draftCompositeBackground.value = configuredCompositeBackground.value;
  compositeDirty.value = false;
  if (selectedPlacementIndex.value >= draftPlacements.value.length) {
    selectedPlacementIndex.value = Math.max(0, draftPlacements.value.length - 1);
  }
  if (!props.pair) {
    showCompositeEditor.value = false;
    compositeManuallyClosed.value = false;
  } else if (draftPlacements.value.length > 0 && !compositeManuallyClosed.value) {
    showCompositeEditor.value = true;
  } else if (draftPlacements.value.length === 0) {
    showCompositeEditor.value = false;
  }
}

function toggleCompositeEditor() {
  if (!props.pair) {
    return;
  }
  if (showCompositeEditor.value) {
    showCompositeEditor.value = false;
    compositeManuallyClosed.value = true;
    stopPlacementDrag();
    return;
  }
  compositeManuallyClosed.value = false;
  showCompositeEditor.value = true;
  if (draftPlacements.value.length === 0) {
    addCompositePlacement();
  }
  void nextTick(updateCompositePreviewCanvas);
}

function defaultPlacementBox() {
  const tw = Math.max(1, targetNaturalSize.value.width || 22);
  const th = Math.max(1, targetNaturalSize.value.height || 12);
  const marginY = th >= 8 ? 1 : 0;
  const h = Math.max(1, th - marginY * 2);
  const w = Math.max(1, Math.min(tw, Math.round(h * 1.3)));
  return {
    x: Math.max(0, Math.round((tw - w) / 2)),
    y: marginY,
    width: w,
    height: h,
  };
}

function addCompositePlacement() {
  const list = draftPlacements.value.map((item) => ({ ...item }));
  let nextBox;
  if (list.length > 0) {
    const base = list[Math.min(selectedPlacementIndex.value, list.length - 1)] || list[list.length - 1];
    const tw = Math.max(1, targetNaturalSize.value.width || 22);
    const shift = Math.max(1, Math.round(base.width * 0.35));
    nextBox = {
      ...base,
      x: roundPlacementNumber(Math.min(tw - Math.min(base.width, tw), base.x + shift)),
    };
  } else {
    nextBox = defaultPlacementBox();
  }
  list.push(nextBox);
  draftPlacements.value = list;
  selectedPlacementIndex.value = list.length - 1;
  compositeDirty.value = true;
  void nextTick(updateCompositePreviewCanvas);
}

function distributeCompositePlacements(count) {
  const n = Math.max(1, Math.min(8, Math.round(Number(count) || 3)));
  const tw = Math.max(1, targetNaturalSize.value.width || 22);
  const th = Math.max(1, targetNaturalSize.value.height || 12);
  const marginY = th >= 8 ? 1 : 0;
  const boxH = Math.max(1, th - marginY * 2);
  const existing = draftPlacements.value[selectedPlacementIndex.value] || draftPlacements.value[0];
  let boxW;
  if (n === 1) {
    boxW = existing ? Math.min(tw, existing.width) : Math.max(1, tw - (tw >= 8 ? 2 : 0));
  } else {
    const overlapFactor = n >= 3 ? 1.65 : 1.25;
    boxW = existing && existing.width < tw
      ? existing.width
      : Math.max(1, Math.min(tw, Math.round((tw / n) * overlapFactor)));
  }
  const next = [];
  for (let i = 0; i < n; ++i) {
    const x = n === 1
      ? Math.round((tw - boxW) / 2)
      : Math.round((i * (tw - boxW)) / (n - 1));
    next.push({
      x,
      y: marginY,
      width: boxW,
      height: boxH,
    });
  }
  draftPlacements.value = next;
  selectedPlacementIndex.value = 0;
  compositeDirty.value = true;
  void nextTick(updateCompositePreviewCanvas);
}

function duplicateCompositePlacement(index) {
  const src = draftPlacements.value[index];
  if (!src) {
    return;
  }
  const list = draftPlacements.value.map((item) => ({ ...item }));
  const copy = {
    ...src,
    x: roundPlacementNumber(src.x + 2),
  };
  list.splice(index + 1, 0, copy);
  draftPlacements.value = list;
  selectedPlacementIndex.value = index + 1;
  compositeDirty.value = true;
  void nextTick(updateCompositePreviewCanvas);
}

function removeCompositePlacement(index) {
  const list = draftPlacements.value.filter((_, idx) => idx !== index);
  draftPlacements.value = list;
  selectedPlacementIndex.value = Math.max(0, Math.min(selectedPlacementIndex.value, list.length - 1));
  compositeDirty.value = true;
  void nextTick(updateCompositePreviewCanvas);
}

function moveCompositePlacement({ index, delta }) {
  const nextIndex = index + delta;
  if (nextIndex < 0 || nextIndex >= draftPlacements.value.length) {
    return;
  }
  const list = draftPlacements.value.map((item) => ({ ...item }));
  const [moved] = list.splice(index, 1);
  list.splice(nextIndex, 0, moved);
  draftPlacements.value = list;
  selectedPlacementIndex.value = nextIndex;
  compositeDirty.value = true;
  void nextTick(updateCompositePreviewCanvas);
}

function updateCompositeBackground(value) {
  const clean = String(value || "").trim();
  const lower = clean.toLowerCase();
  draftCompositeBackground.value =
    lower === "clean-target" || lower === "target" ? "clean-target" : clean;
  compositeDirty.value = true;
  void nextTick(updateCompositePreviewCanvas);
}

function updateCompositeField({ index, field, value }) {
  const list = draftPlacements.value.map((item) => ({ ...item }));
  const target = list[index];
  if (!target) {
    return;
  }
  if (field === "x" || field === "y") {
    const n = Number(value);
    if (!Number.isFinite(n)) return;
    target[field] = roundPlacementNumber(n);
  } else if (field === "width" || field === "height") {
    const n = Number(value);
    if (!Number.isFinite(n) || n <= 0) return;
    target[field] = Math.max(0.25, roundPlacementNumber(n));
  } else if (field === "fit") {
    const clean = String(value || "").trim().toUpperCase();
    if (clean) {
      target.fit = clean;
    } else {
      delete target.fit;
    }
  } else if (field === "flipX" || field === "flipY") {
    if (value) {
      target[field] = true;
    } else {
      delete target[field];
    }
  } else if (field === "rotate") {
    const n = Number(value);
    if (!Number.isFinite(n)) return;
    const norm = roundPlacementNumber(n, 0.1);
    if (Math.abs(norm) > 1e-4) {
      target.rotate = norm;
    } else {
      delete target.rotate;
    }
  } else if (field === "opacity") {
    const n = Number(value);
    if (!Number.isFinite(n)) return;
    const clamped = Math.round(Math.max(0, Math.min(1, n)) * 100) / 100;
    if (clamped < 0.999) {
      target.opacity = clamped;
    } else {
      delete target.opacity;
    }
  }
  draftPlacements.value = list;
  selectedPlacementIndex.value = index;
  compositeDirty.value = true;
  void nextTick(updateCompositePreviewCanvas);
}

function saveCompositePlacements() {
  if (!props.pair) {
    return;
  }
  const normalized = draftPlacements.value
    .map(normalizePlacementEntry)
    .filter(Boolean);
  draftPlacements.value = normalized;
  compositeDirty.value = false;
  emit("update-process", {
    background: normalized.length > 0 ? draftCompositeBackground.value : "",
    placements: normalized.length > 0 ? normalized : null,
    toastMessage: normalized.length > 0
      ? t("toastCompositeSaved", { count: normalized.length })
      : t("toastCompositeCleared"),
  });
  void nextTick(updateCompositePreviewCanvas);
}

function clearCompositePlacements() {
  if (!props.pair) {
    return;
  }
  draftPlacements.value = [];
  draftCompositeBackground.value = "";
  compositeDirty.value = false;
  showCompositeEditor.value = false;
  emit("update-process", {
    background: "",
    placements: null,
    toastMessage: t("toastCompositeCleared"),
  });
}

function cancelCompositePlacements() {
  stopPlacementDrag();
  draftPlacements.value = configuredPlacements.value.map((item) => ({ ...item }));
  draftCompositeBackground.value = configuredCompositeBackground.value;
  compositeDirty.value = false;
  if (draftPlacements.value.length === 0) {
    showCompositeEditor.value = false;
  }
  void nextTick(updateCompositePreviewCanvas);
}

function placementBoxStyle(placement, index) {
  const scale = targetRenderScale.value;
  return {
    left: `${(Number(placement.x) || 0) * scale}px`,
    top: `${(Number(placement.y) || 0) * scale}px`,
    width: `${Math.max(4, (Number(placement.width) || 1) * scale)}px`,
    height: `${Math.max(4, (Number(placement.height) || 1) * scale)}px`,
    zIndex: index === selectedPlacementIndex.value ? 14 : 8 + index,
  };
}

function startPlacementDrag(index, handle, event) {
  if (event.pointerType === "mouse" && event.button !== 0) {
    return;
  }
  const item = draftPlacements.value[index];
  if (!item) {
    return;
  }
  event.preventDefault();
  event.stopPropagation();
  selectedPlacementIndex.value = index;
  const target = event.currentTarget;
  placementDragState = {
    index,
    handle,
    target,
    pointerId: event.pointerId,
    startClientX: event.clientX,
    startClientY: event.clientY,
    startRect: {
      x: Number(item.x) || 0,
      y: Number(item.y) || 0,
      width: Math.max(0.25, Number(item.width) || 1),
      height: Math.max(0.25, Number(item.height) || 1),
    },
    scale: Math.max(0.01, targetRenderScale.value),
  };
  draggingPlacement.value = true;
  target?.setPointerCapture?.(event.pointerId);
}

function movePlacementDrag(event) {
  if (!placementDragState || event.pointerId !== placementDragState.pointerId) {
    return;
  }
  event.preventDefault();
  event.stopPropagation();
  const snap = event.altKey ? 0.25 : (1 / PLACEMENT_MOVE_SCALE);
  const snapVal = (v) => roundPlacementNumber(Math.round(v / snap) * snap, 0.01);
  const scale = placementDragState.scale;
  const dx = (event.clientX - placementDragState.startClientX) / scale;
  const dy = (event.clientY - placementDragState.startClientY) / scale;
  const start = placementDragState.startRect;
  const handle = placementDragState.handle;
  let { x, y, width, height } = start;

  if (handle === "move") {
    x = snapVal(start.x + dx);
    y = snapVal(start.y + dy);
  } else {
    const startRight = start.x + start.width;
    const startBottom = start.y + start.height;
    const minW = Math.max(0.25, Math.min(snap, start.width));
    const minH = Math.max(0.25, Math.min(snap, start.height));
    let nextLeft = start.x;
    let nextTop = start.y;
    let nextRight = startRight;
    let nextBottom = startBottom;
    if (handle.includes("w")) {
      nextLeft = Math.min(startRight - minW, snapVal(start.x + dx));
    }
    if (handle.includes("e")) {
      nextRight = Math.max(start.x + minW, snapVal(startRight + dx));
    }
    if (handle.includes("n")) {
      nextTop = Math.min(startBottom - minH, snapVal(start.y + dy));
    }
    if (handle.includes("s")) {
      nextBottom = Math.max(start.y + minH, snapVal(startBottom + dy));
    }
    if (event.shiftKey && handle.length === 2 && start.width > 0 && start.height > 0) {
      const aspect = start.width / start.height;
      const rawW = Math.max(0.25, nextRight - nextLeft);
      const rawH = Math.max(0.25, nextBottom - nextTop);
      const scaleW = rawW / start.width;
      const scaleH = rawH / start.height;
      let lockedW;
      let lockedH;
      if (Math.abs(scaleW - 1) >= Math.abs(scaleH - 1)) {
        lockedW = Math.max(minW, snapVal(rawW));
        lockedH = Math.max(0.25, roundPlacementNumber(lockedW / aspect));
      } else {
        lockedH = Math.max(minH, snapVal(rawH));
        lockedW = Math.max(0.25, roundPlacementNumber(lockedH * aspect));
      }
      if (handle.includes("w")) {
        nextLeft = roundPlacementNumber(startRight - lockedW);
        nextRight = startRight;
      } else {
        nextLeft = start.x;
        nextRight = roundPlacementNumber(start.x + lockedW);
      }
      if (handle.includes("n")) {
        nextTop = roundPlacementNumber(startBottom - lockedH);
        nextBottom = startBottom;
      } else {
        nextTop = start.y;
        nextBottom = roundPlacementNumber(start.y + lockedH);
      }
    }
    x = nextLeft;
    y = nextTop;
    width = Math.max(0.25, roundPlacementNumber(nextRight - nextLeft));
    height = Math.max(0.25, roundPlacementNumber(nextBottom - nextTop));
  }

  const list = draftPlacements.value.map((item) => ({ ...item }));
  const active = list[placementDragState.index];
  if (!active) {
    return;
  }
  active.x = x;
  active.y = y;
  active.width = width;
  active.height = height;
  draftPlacements.value = list;
  compositeDirty.value = true;
  void nextTick(updateCompositePreviewCanvas);
}

function stopPlacementDrag(event) {
  if (!placementDragState) {
    return;
  }
  if (event && event.pointerId !== placementDragState.pointerId) {
    return;
  }
  if (placementDragState.target?.hasPointerCapture?.(placementDragState.pointerId)) {
    placementDragState.target.releasePointerCapture(placementDragState.pointerId);
  }
  placementDragState = null;
  draggingPlacement.value = false;
}

function ensureLoadedRightHdImage() {
  const url = rightHdSource.value;
  if (!url) {
    rightHdImageUrl = "";
    rightHdImageObj = null;
    return null;
  }
  if (url !== rightHdImageUrl) {
    rightHdImageUrl = url;
    rightHdImageObj = null;
    compositeHdCutoutCanvas = null;
    compositeHdCutoutKey = "";
    const img = new Image();
    img.onload = () => {
      if (rightHdImageUrl === url) {
        rightHdImageObj = img;
        compositeHdCutoutCanvas = null;
        compositeHdCutoutKey = "";
        void nextTick(() => {
          updateCompositePreviewCanvas();
          updateCropPreviewCanvas();
        });
      }
    };
    img.src = url;
  }
  return rightHdImageObj?.complete && rightHdImageObj.naturalWidth
    ? rightHdImageObj
    : null;
}

function ensureLoadedCutoutMaskImage() {
  if (!hasCutout.value || !previewRight.value) {
    return null;
  }
  const url = api.cutoutMaskUrl(previewRight.value, displayRightFrame.value);
  if (!url) {
    return null;
  }
  if (url !== compositeMaskUrl) {
    compositeMaskUrl = url;
    compositeMaskImage = null;
    compositeHdCutoutCanvas = null;
    compositeHdCutoutKey = "";
    const img = new Image();
    img.onload = () => {
      if (compositeMaskUrl === url) {
        compositeMaskImage = img;
        compositeHdCutoutCanvas = null;
        compositeHdCutoutKey = "";
        void nextTick(() => {
          updateCompositePreviewCanvas();
          updateCropPreviewCanvas();
        });
      }
    };
    img.src = url;
  }
  return compositeMaskImage?.complete && compositeMaskImage.naturalWidth
    ? compositeMaskImage
    : null;
}

function buildHdCutoutCanvas(hdImg, maskImg, cacheKey) {
  if (compositeHdCutoutCanvas && compositeHdCutoutKey === cacheKey) {
    return compositeHdCutoutCanvas;
  }
  const w = hdImg.naturalWidth;
  const h = hdImg.naturalHeight;
  if (!w || !h) {
    return null;
  }
  const canvas = document.createElement("canvas");
  canvas.width = w;
  canvas.height = h;
  const ctx = canvas.getContext("2d", { willReadFrequently: true });
  if (!ctx) {
    return null;
  }
  ctx.drawImage(hdImg, 0, 0, w, h);
  const srcData = ctx.getImageData(0, 0, w, h);

  const maskCanvas = document.createElement("canvas");
  maskCanvas.width = w;
  maskCanvas.height = h;
  const maskCtx = maskCanvas.getContext("2d", { willReadFrequently: true });
  if (!maskCtx) {
    return null;
  }
  maskCtx.imageSmoothingEnabled = false;
  maskCtx.drawImage(maskImg, 0, 0, w, h);
  const maskData = maskCtx.getImageData(0, 0, w, h).data;

  const pixels = srcData.data;
  for (let i = 0; i < pixels.length; i += 4) {
    pixels[i + 3] = Math.round((pixels[i + 3] * maskData[i]) / 255);
  }
  ctx.putImageData(srcData, 0, 0);
  compositeHdCutoutCanvas = canvas;
  compositeHdCutoutKey = cacheKey;
  return canvas;
}

function ensureLeftEditorSourceImage(applyCutout = hasCutout.value) {
  const hdImg = ensureLoadedRightHdImage();
  if (applyCutout && hasCutout.value && previewRight.value) {
    if (hdImg) {
      const maskImg = ensureLoadedCutoutMaskImage();
      if (maskImg) {
        const key = `${rightHdImageUrl}|${compositeMaskUrl}`;
        const maskedHd = buildHdCutoutCanvas(hdImg, maskImg, key);
        if (maskedHd) {
          return { image: maskedHd, isHd: true };
        }
      }
    }
    const url = api.cutoutUrl(previewRight.value, displayRightFrame.value);
    if (url !== compositeCutoutUrl) {
      compositeCutoutUrl = url;
      compositeCutoutImage = null;
      const img = new Image();
      img.onload = () => {
        if (compositeCutoutUrl === url) {
          compositeCutoutImage = img;
          void nextTick(() => {
            updateCompositePreviewCanvas();
            updateCropPreviewCanvas();
          });
        }
      };
      img.src = url;
    }
    if (compositeCutoutImage?.complete && compositeCutoutImage.naturalWidth) {
      return { image: compositeCutoutImage, isHd: false };
    }
  }
  if (hdImg) {
    return { image: hdImg, isHd: true };
  }
  const fallback = rightImage.value;
  if (fallback?.complete && fallback.naturalWidth) {
    return { image: fallback, isHd: false };
  }
  return null;
}

function updateCompositePreviewCanvas() {
  const canvas = compositePreviewCanvas.value;
  if (!canvas || !showCompositePreviewOverlay.value) {
    return;
  }
  const tw = targetNaturalSize.value.width;
  const th = targetNaturalSize.value.height;
  if (!tw || !th) {
    return;
  }
  const sourceAsset = ensureLeftEditorSourceImage(hasCutout.value);
  const srcImg = sourceAsset?.image || null;
  if (!srcImg) {
    return;
  }

  const srcW = srcImg.naturalWidth || srcImg.width || 0;
  const srcH = srcImg.naturalHeight || srcImg.height || 0;
  if (!srcW || !srcH) {
    return;
  }

  let effectiveSrc = srcImg;
  let sx = 0;
  let sy = 0;
  let sw = srcW;
  let sh = srcH;
  const pairCrop = configuredCrop.value;
  const origSrcW = sourceNaturalSize.value.width || rightImage.value?.naturalWidth || 0;
  const origSrcH = sourceNaturalSize.value.height || rightImage.value?.naturalHeight || 0;
  if (pairCrop && pairCrop.width > 0 && pairCrop.height > 0 && origSrcW > 0 && origSrcH > 0) {
    const ratioX = srcW / origSrcW;
    const ratioY = srcH / origSrcH;
    const cropCanvasW = Math.max(1, Math.round(pairCrop.width * ratioX));
    const cropCanvasH = Math.max(1, Math.round(pairCrop.height * ratioY));
    const cropped = document.createElement("canvas");
    cropped.width = cropCanvasW;
    cropped.height = cropCanvasH;
    const cropCtx = cropped.getContext("2d");
    if (cropCtx) {
      cropCtx.clearRect(0, 0, cropCanvasW, cropCanvasH);
      cropCtx.drawImage(
        srcImg,
        Math.round(-pairCrop.x * ratioX),
        Math.round(-pairCrop.y * ratioY),
        srcW,
        srcH
      );
      effectiveSrc = cropped;
      sx = 0;
      sy = 0;
      sw = cropCanvasW;
      sh = cropCanvasH;
    }
  } else {
    const effectiveTrim = configuredTrimThreshold.value ?? parseTrimThreshold(props.documentProcess?.trim);
    if (effectiveTrim !== null) {
      const bounds = sourceTrimBounds.value || computeTrimBoundsFromImage(srcImg, effectiveTrim);
      if (bounds && bounds.width > 0 && bounds.height > 0 && bounds.imageWidth > 0 && bounds.imageHeight > 0) {
        sx = (bounds.x / bounds.imageWidth) * srcW;
        sy = (bounds.y / bounds.imageHeight) * srcH;
        sw = (bounds.width / bounds.imageWidth) * srcW;
        sh = (bounds.height / bounds.imageHeight) * srcH;
      }
    }
  }

  let neededScale = Math.max(PLACEMENT_MOVE_SCALE, srcW / tw, srcH / th);
  for (const item of draftPlacements.value) {
    const boxW = Math.max(0.25, Number(item.width) || 1);
    const boxH = Math.max(0.25, Number(item.height) || 1);
    neededScale = Math.max(neededScale, sw / boxW, sh / boxH);
  }
  const maxScale = Math.max(
    1,
    Math.min(MAX_EDITOR_CANVAS_DIM / tw, MAX_EDITOR_CANVAS_DIM / th),
  );
  const renderScale = Math.min(maxScale, neededScale);
  const cw = Math.max(1, Math.round(tw * renderScale));
  const ch = Math.max(1, Math.round(th * renderScale));
  if (canvas.width !== cw || canvas.height !== ch) {
    canvas.width = cw;
    canvas.height = ch;
  }
  leftEditorPreviewMeta.value = {
    isHd: Boolean(sourceAsset?.isHd),
    scale: sourceAsset?.isHd ? Number(rightHdInfo.value.scale || 0) : 0,
    canvasWidth: cw,
    canvasHeight: ch,
  };
  const ctx = canvas.getContext("2d");
  if (!ctx) {
    return;
  }
  ctx.clearRect(0, 0, cw, ch);
  const smooth = isSmoothPreviewRendering(previewRendering.value);
  ctx.imageSmoothingEnabled = smooth;
  if (smooth) {
    ctx.imageSmoothingQuality = "high";
  }

  const compositeBgImg = ensureLoadedResourceBgImage(draftCompositeBackground.value);
  if (compositeBgImg) {
    drawImageCover(ctx, compositeBgImg, 0, 0, cw, ch);
  }

  const defaultFit = String(
    props.pair?.process?.fit || props.documentProcess?.fit || "ASPECT_FIT"
  ).trim().toUpperCase();

  for (const item of draftPlacements.value) {
    const bx = (Number(item.x) || 0) * renderScale;
    const by = (Number(item.y) || 0) * renderScale;
    const bw = Math.max(1, (Number(item.width) || 1) * renderScale);
    const bh = Math.max(1, (Number(item.height) || 1) * renderScale);
    const fitMode = String(item.fit || defaultFit).trim().toUpperCase();

    let drawSx = sx;
    let drawSy = sy;
    let drawSw = sw;
    let drawSh = sh;
    let drawW = bw;
    let drawH = bh;

    if (fitMode === "STRETCH" || fitMode === "FILL") {
      drawW = bw;
      drawH = bh;
    } else if (fitMode === "COVER" || fitMode === "CROP" || fitMode === "CROP_FIT") {
      const boxAspect = bw / bh;
      const srcAspect = sw / Math.max(1, sh);
      if (srcAspect > boxAspect) {
        const croppedW = sh * boxAspect;
        drawSx = sx + (sw - croppedW) / 2;
        drawSw = croppedW;
      } else {
        const croppedH = sw / boxAspect;
        drawSy = sy + (sh - croppedH) / 2;
        drawSh = croppedH;
      }
    } else {
      // ASPECT_FIT / CONTAIN
      const scale = Math.min(bw / Math.max(1, sw), bh / Math.max(1, sh));
      drawW = sw * scale;
      drawH = sh * scale;
    }

    const opacity = Number.isFinite(Number(item.opacity))
      ? Math.max(0, Math.min(1, Number(item.opacity)))
      : 1;
    const rotateDeg = Number(item.rotate) || 0;

    ctx.save();
    ctx.globalAlpha = opacity;
    ctx.translate(bx + bw / 2, by + bh / 2);
    if (Math.abs(rotateDeg) > 1e-4) {
      ctx.rotate((rotateDeg * Math.PI) / 180);
    }
    ctx.scale(item.flipX ? -1 : 1, item.flipY ? -1 : 1);
    ctx.drawImage(
      effectiveSrc,
      drawSx,
      drawSy,
      drawSw,
      drawSh,
      -drawW / 2,
      -drawH / 2,
      drawW,
      drawH
    );
    ctx.restore();
  }
}

function drawContained(context, image, size, flipX = false) {
  if (!image?.complete || !image.naturalWidth || !image.naturalHeight) {
    return false;
  }
  const scale = Math.min(
    size / image.naturalWidth,
    size / image.naturalHeight
  );
  const width = image.naturalWidth * scale;
  const height = image.naturalHeight * scale;
  context.save();
  const smooth = isSmoothPreviewRendering();
  context.imageSmoothingEnabled = smooth;
  if (smooth) {
    context.imageSmoothingQuality = "high";
  }
  if (flipX) {
    context.translate(size, 0);
    context.scale(-1, 1);
  }
  context.drawImage(
    image,
    (size - width) / 2,
    (size - height) / 2,
    width,
    height
  );
  context.restore();
  return {
    left: (size - width) / 2,
    top: (size - height) / 2,
    width,
    height,
  };
}

function updateDiff() {
  if (mode.value !== "diff" || !diffCanvas.value) {
    return;
  }
  const size = diffCanvas.value.width;
  const context = diffCanvas.value.getContext("2d", {
    willReadFrequently: true,
  });
  context.clearRect(0, 0, size, size);
  context.fillStyle = "#12171d";
  context.fillRect(0, 0, size, size);

  const leftCanvas = document.createElement("canvas");
  const rightCanvas = document.createElement("canvas");
  leftCanvas.width = size;
  leftCanvas.height = size;
  rightCanvas.width = size;
  rightCanvas.height = size;
  const leftContext = leftCanvas.getContext("2d", {
    willReadFrequently: true,
  });
  const rightContext = rightCanvas.getContext("2d", {
    willReadFrequently: true,
  });
  const leftRect = drawContained(leftContext, leftImage.value, size);
  const diffBgImg = ensureLoadedResourceBgImage();
  if (diffBgImg && leftRect) {
    drawImageCover(
      rightContext,
      diffBgImg,
      leftRect.left,
      leftRect.top,
      leftRect.width,
      leftRect.height
    );
  }
  const rightRect = drawContained(
    rightContext,
    rightImage.value,
    size,
    savedFlipX.value
  );
  if (!leftRect || !rightRect) {
    return;
  }
  if (savedKeepBlackBorder.value) {
    const border = detectedTargetBlackBorder.value
      || detectStraightBlackBorderFromImage(leftImage.value);
    const tgtW = leftImage.value?.naturalWidth || 0;
    const tgtH = leftImage.value?.naturalHeight || 0;
    if (border?.hasBorder && tgtW > 0 && tgtH > 0) {
      const rx = rightRect.left + (border.boundsLeft / tgtW) * rightRect.width;
      const ry = rightRect.top + (border.boundsTop / tgtH) * rightRect.height;
      const rw = ((border.boundsRight - border.boundsLeft) / tgtW) * rightRect.width;
      const rh = ((border.boundsBottom - border.boundsTop) / tgtH) * rightRect.height;
      const useOriginal = savedBlackBorderMode.value === "original" && leftImage.value?.complete;
      const drawStrip = (dx, dy, dw, dh, sx, sy, sw, sh) => {
        if (useOriginal) {
          rightContext.save();
          rightContext.imageSmoothingEnabled = false;
          rightContext.drawImage(leftImage.value, sx, sy, sw, sh, dx, dy, dw, dh);
          rightContext.restore();
        } else {
          rightContext.fillStyle = savedBlackBorderColor.value;
          rightContext.fillRect(dx, dy, dw, dh);
        }
      };
      if (border.top > 0) {
        drawStrip(
          rx,
          ry,
          rw,
          (border.top / tgtH) * rightRect.height,
          border.boundsLeft,
          border.boundsTop,
          border.boundsRight - border.boundsLeft,
          border.top
        );
      }
      if (border.bottom > 0) {
        const bh = (border.bottom / tgtH) * rightRect.height;
        drawStrip(
          rx,
          ry + rh - bh,
          rw,
          bh,
          border.boundsLeft,
          border.boundsBottom - border.bottom,
          border.boundsRight - border.boundsLeft,
          border.bottom
        );
      }
      if (border.left > 0) {
        drawStrip(
          rx,
          ry,
          (border.left / tgtW) * rightRect.width,
          rh,
          border.boundsLeft,
          border.boundsTop,
          border.left,
          border.boundsBottom - border.boundsTop
        );
      }
      if (border.right > 0) {
        const bw = (border.right / tgtW) * rightRect.width;
        drawStrip(
          rx + rw - bw,
          ry,
          bw,
          rh,
          border.boundsRight - border.right,
          border.boundsTop,
          border.right,
          border.boundsBottom - border.boundsTop
        );
      }
    }
  }

  const leftPixels = leftContext.getImageData(0, 0, size, size);
  const rightPixels = rightContext.getImageData(0, 0, size, size);
  const output = context.createImageData(size, size);
  for (let index = 0; index < output.data.length; index += 4) {
    const red = Math.abs(leftPixels.data[index] - rightPixels.data[index]);
    const green = Math.abs(
      leftPixels.data[index + 1] - rightPixels.data[index + 1]
    );
    const blue = Math.abs(
      leftPixels.data[index + 2] - rightPixels.data[index + 2]
    );
    const alpha = Math.max(
      leftPixels.data[index + 3],
      rightPixels.data[index + 3]
    );
    const difference = Math.min(
      255,
      Math.round((red + green + blue) / 3 * 1.8)
    );
    output.data[index] = 255;
    output.data[index + 1] = Math.max(70, 255 - difference);
    output.data[index + 2] = Math.max(
      30,
      120 - Math.round(difference / 2)
    );
    output.data[index + 3] = alpha;
  }
  context.putImageData(output, 0, 0);
}

function savePreviewPrefs() {
  if (!previewPrefsHydrated) {
    return;
  }
  try {
    localStorage.setItem(PREVIEW_PREFS_STORAGE_KEY, JSON.stringify({
      mode: mode.value,
      showCutout: Boolean(preferredShowCutout.value),
      showEdges: Boolean(preferredShowEdges.value),
      targetHdMode: targetHdMode.value,
      targetSplitPercent: Math.round(targetSplitPercent.value),
      showTargetResultOverlay: Boolean(showTargetResultOverlay.value),
      targetResultOverlayOpacity: clamp(
        Math.round(Number(targetResultOverlayOpacity.value) || 0),
        0,
        100
      ),
      fitToView: Boolean(fitToView.value),
    }));
  } catch {
    // Ignore storage failures.
  }
}

function toggleShowCutout() {
  showCutout.value = !showCutout.value;
  preferredShowCutout.value = showCutout.value;
  savePreviewPrefs();
}

function toggleShowEdges() {
  showEdges.value = !showEdges.value;
  preferredShowEdges.value = showEdges.value;
  savePreviewPrefs();
}

function selectTargetHdMode(nextMode) {
  if (!VALID_TARGET_HD_MODES.has(nextMode)) {
    return;
  }
  targetHdMode.value = nextMode;
  savePreviewPrefs();
}

function selectMode(nextMode) {
  mode.value = nextMode;
  savePreviewPrefs();
  void nextTick(updateDiff);
}

watch(
  () => previewLeft.value?.id,
  () => {
    stopPan();
    leftPan.value = { x: 0, y: 0 };
    overlayPan.value = { x: 0, y: 0 };
    targetNaturalSize.value = { width: 0, height: 0 };
    detectedTargetBlackBorder.value = null;
    void nextTick(() => {
      syncNaturalSizes();
      syncTargetBlackBorder();
      updateDiff();
      clampPansToWells();
    });
  }
);

watch(
  () => previewRight.value?.id,
  () => {
    stopPan();
    rightPan.value = { x: 0, y: 0 };
    overlayPan.value = { x: 0, y: 0 };
    sourceNaturalSize.value = { width: 0, height: 0 };
    sourceTrimBounds.value = null;
    void nextTick(() => {
      syncNaturalSizes();
      syncSourceTrimBounds();
      updateDiff();
      clampPansToWells();
    });
  }
);

watch(
  () => [Boolean(props.pair), sourceFit.value, showInteractiveCropBox.value],
  () => {
    stopPan();
    rightPan.value = { x: 0, y: 0 };
    overlayPan.value = { x: 0, y: 0 };
    void nextTick(clampPansToWells);
  }
);

watch(
  () => displayRightFrame.value,
  () => {
    stopPan();
    rightPan.value = { x: 0, y: 0 };
  }
);

watch(
  () => [
    mode.value,
    effectiveTargetHdMode.value,
    isTargetHdSideOverflow.value,
    zoom.value,
    targetDisplaySize.value.width,
    targetDisplaySize.value.height,
    sourceDisplaySize.value.width,
    sourceDisplaySize.value.height,
    manualCropCenterOffset.value.x,
    manualCropCenterOffset.value.y,
    originalForegroundBounds.value?.centerX,
    originalForegroundBounds.value?.centerY,
  ],
  () => {
    void nextTick(() => {
      syncTargetWellsWidth();
      clampPansToWells();
    });
  }
);

watch([mode, displayLeftFrame, displayRightFrame, savedFlipX, savedKeepBlackBorder, savedBlackBorderMode, savedBlackBorderColor, detectedTargetBlackBorder], () => {
  void nextTick(updateDiff);
});

watch([leftSource, rightSource], ([, nextRight], [, prevRight]) => {
  if (nextRight !== prevRight) {
    sourceTrimBounds.value = null;
  }
  void nextTick(() => {
    syncNaturalSizes();
    syncTargetBlackBorder();
    syncSourceTrimBounds();
    updateDiff();
    updateCropPreviewCanvas();
  });
});

watch([effectiveSourceFit, activeTrimThreshold, configuredTrimThreshold, hasCutout, showCutout], () => {
  void nextTick(syncSourceTrimBounds);
});

watch(
  () => [
    previewLeft.value?.id,
    previewLeft.value?.resourcePath,
    displayLeftFrame.value,
    props.cacheKey,
  ],
  () => {
    leftHdNaturalSize.value = { width: 0, height: 0 };
    void refreshHdInfo();
  },
  { immediate: true }
);

watch(
  () => [
    previewRight.value?.id,
    previewRight.value?.resourcePath,
    displayRightFrame.value,
    props.cacheKey,
  ],
  () => {
    rightHdImageUrl = "";
    rightHdImageObj = null;
    compositeMaskUrl = "";
    compositeMaskImage = null;
    compositeHdCutoutCanvas = null;
    compositeHdCutoutKey = "";
    void refreshRightHdInfo();
  },
  { immediate: true }
);

watch(zoom, (value) => {
  try {
    localStorage.setItem("defPairing.previewZoomV2", String(value));
  } catch {
    // The zoom remains active when storage is unavailable.
  }
});

watch(
  () => [
    props.pair?.leftId,
    props.pair?.leftFrameIndex,
    props.pair?.rightId,
    props.pair?.rightFrameIndex,
    props.pair?.cutoutMode,
    props.pair?.process?.algorithm,
    props.pair?.process?.fit,
    props.pair?.process?.trim,
    props.pair?.process?.cutout,
    props.pair?.process?.metadata?.rule,
    props.pair?.process?.metadata?.preserveAspectRatio,
    props.pair?.process?.crop?.x,
    props.pair?.process?.crop?.y,
    props.pair?.process?.crop?.width,
    props.pair?.process?.crop?.height,
    props.pair?.process?.background,
    props.pair?.process?.placements,
  ],
  () => {
    if (!hasCutout.value) {
      showCutout.value = false;
      showEdges.value = false;
    } else {
      showCutout.value = preferredShowCutout.value;
      showEdges.value = preferredShowEdges.value;
    }
    syncManualStateForCurrentPair();
    syncCompositeStateForCurrentPair();
    void nextTick(() => {
      updateCropPreviewCanvas();
      updateCompositePreviewCanvas();
    });
  },
  { immediate: true }
);

watch(
  [
    showCompositePreviewOverlay,
    draftPlacements,
    draftCompositeBackground,
    configuredCrop,
    sourceTrimBounds,
    hasCutout,
    previewRendering,
    targetNaturalSize,
    sourceNaturalSize,
    () => previewLeft.value?.id ?? null,
    displayLeftFrame,
  ],
  () => {
    void nextTick(updateCompositePreviewCanvas);
  },
  { deep: true }
);

watch([showCropResultOverlay, activeCrop, cropFlipX, savedKeepBlackBorder, detectedTargetBlackBorder, savedBackground, savedShadowMode], () => {
  void nextTick(updateCropPreviewCanvas);
});

watch([showTargetResultOverlay, targetResultOverlayOpacity], () => {
  savePreviewPrefs();
});

watch(previewRendering, () => {
  void nextTick(() => {
    updateCropPreviewCanvas();
    updateDiff();
  });
});

watch(hasCutout, (available) => {
  if (!available) {
    showCutout.value = false;
    showEdges.value = false;
  } else {
    showCutout.value = preferredShowCutout.value;
    showEdges.value = preferredShowEdges.value;
  }
});

onMounted(() => {
  try {
    const savedFit = localStorage.getItem("defPairing.sourceFitV2");
    if (
      savedFit !== "manual"
      && sourceFitModes.some((option) => option.value === savedFit)
    ) {
      unpairedSourceFit.value = savedFit;
      if (!props.pair) {
        previousSourceFit.value = savedFit;
        sourceFit.value = savedFit;
      }
    }
    const storedZoom = localStorage.getItem("defPairing.previewZoomV2");
    const savedZoom = storedZoom === null ? Number.NaN : Number(storedZoom);
    if (Number.isFinite(savedZoom)) {
      zoom.value = clamp(Math.round(savedZoom), MIN_ZOOM_PERCENT, MAX_ZOOM_PERCENT);
    }
    const rawPrefs = localStorage.getItem(PREVIEW_PREFS_STORAGE_KEY);
    if (rawPrefs) {
      const savedPrefs = JSON.parse(rawPrefs);
      if (VALID_COMPARE_MODES.has(savedPrefs?.mode)) {
        mode.value = savedPrefs.mode;
      }
      if (typeof savedPrefs?.showCutout === "boolean") {
        preferredShowCutout.value = savedPrefs.showCutout;
        if (hasCutout.value) {
          showCutout.value = savedPrefs.showCutout;
        }
      }
      if (typeof savedPrefs?.showEdges === "boolean") {
        preferredShowEdges.value = savedPrefs.showEdges;
        if (hasCutout.value) {
          showEdges.value = savedPrefs.showEdges;
        }
      }
      if (typeof savedPrefs?.showTargetResultOverlay === "boolean") {
        showTargetResultOverlay.value = savedPrefs.showTargetResultOverlay;
      }
      if (Number.isFinite(Number(savedPrefs?.targetResultOverlayOpacity))) {
        targetResultOverlayOpacity.value = clamp(
          Math.round(Number(savedPrefs.targetResultOverlayOpacity)),
          0,
          100
        );
      }
      if (typeof savedPrefs?.fitToView === "boolean") {
        fitToView.value = savedPrefs.fitToView;
      }
      if (VALID_TARGET_HD_MODES.has(savedPrefs?.targetHdMode)) {
        targetHdMode.value = savedPrefs.targetHdMode;
      }
      const savedSplit = Number(savedPrefs?.targetSplitPercent);
      if (Number.isFinite(savedSplit)) {
        targetSplitPercent.value = clamp(savedSplit, 0, 100);
      }
    }
  } catch {
    // Keep the default fit mode and zoom.
  }
  previewPrefsHydrated = true;
  if (typeof ResizeObserver !== "undefined") {
    wellResizeObserver = new ResizeObserver(() => {
      syncTargetWellsWidth();
      clampPansToWells();
    });
    if (targetWellsContainer.value) {
      wellResizeObserver.observe(targetWellsContainer.value);
    }
    if (leftWell.value) {
      wellResizeObserver.observe(leftWell.value);
    }
    if (rightWell.value) {
      wellResizeObserver.observe(rightWell.value);
    }
  }
  void nextTick(() => {
    syncTargetWellsWidth();
    syncNaturalSizes();
    syncTargetBlackBorder();
    syncSourceTrimBounds();
    updateDiff();
    updateCropPreviewCanvas();
    updateCompositePreviewCanvas();
    clampPansToWells();
  });
});

const hasUnsavedChanges = computed(() => {
  return Boolean(props.pair && (compositeDirty.value || hasPendingManualChanges.value));
});

function getUnsavedPartsLabel() {
  const parts = [];
  if (compositeDirty.value) {
    parts.push(t("unsavedPartComposite"));
  }
  if (hasPendingManualChanges.value) {
    parts.push(t("unsavedPartCrop"));
  }
  return parts.join(" / ") || t("unsavedPartComposite");
}

function saveAllUnsaved() {
  if (!props.pair) {
    return;
  }
  if (compositeDirty.value) {
    saveCompositePlacements();
  }
  if (hasPendingManualChanges.value) {
    saveManualCrop(false);
  }
}

function discardAllUnsaved() {
  if (compositeDirty.value) {
    cancelCompositePlacements();
  }
  if (hasPendingManualChanges.value) {
    cancelManualCrop();
  }
}

onBeforeUnmount(() => {
  clearTimeout(flagPortDebounceTimer);
  clearTimeout(h3ShadowDebounceTimer);
  wellResizeObserver?.disconnect();
  wellResizeObserver = null;
  stopPan();
  stopCropDrag();
  stopPlacementDrag();
  stopTargetSplitDrag();
});

defineExpose({
  hasUnsavedChanges: () => hasUnsavedChanges.value,
  getUnsavedPartsLabel,
  saveAllUnsaved,
  discardAllUnsaved,
});
</script>

<template>
  <div class="preview-content">
    <div class="panel-heading">
      <div>
        <strong>{{ t("compareHeading") }}</strong>
      </div>
      <span
        v-if="isMultiSelect || selectedCompareLabel"
        class="panel-subtle"
        :title="isMultiSelect ? t('multiSelectHeadingLabel', { count: multiSelectCount }) : selectedCompareTitle"
      >
        {{ isMultiSelect ? t("multiSelectHeadingLabel", { count: multiSelectCount }) : selectedCompareLabel }}
      </span>
    </div>
    <div class="preview-toolbar">
      <div class="segmented preview-control-group">
        <button
          v-for="option in [
            ['side', t('modeSide')],
            ['overlay', t('modeOverlay')],
            ['diff', t('modeDiff')],
          ]"
          :key="option[0]"
          type="button"
          :disabled="isMultiSelect"
          :class="{ 'is-active': mode === option[0] }"
          @click="selectMode(option[0])"
        >
          {{ option[1] }}
        </button>
      </div>
      <div
        class="segmented preview-control-group preview-rendering-toggle"
        role="group"
        :aria-label="t('renderingAria')"
      >
        <button
          type="button"
          :disabled="isMultiSelect"
          :class="{ 'is-active': previewRendering === 'pixelated' }"
          :aria-pressed="String(previewRendering === 'pixelated')"
          :title="t('renderingPixelatedTitle')"
          @click="setPreviewRendering('pixelated')"
        >
          {{ t("renderingPixelated") }}
        </button>
        <button
          type="button"
          :disabled="isMultiSelect"
          :class="{ 'is-active': previewRendering === 'smooth' }"
          :aria-pressed="String(previewRendering === 'smooth')"
          :title="t('renderingSmoothTitle')"
          @click="setPreviewRendering('smooth')"
        >
          {{ t("renderingSmooth") }}
        </button>
      </div>
      <label
        v-if="mode !== 'diff'"
        class="preview-zoom-control preview-control-group"
        :class="{ 'is-disabled': isMultiSelect }"
        :title="t('zoomTitle')"
      >
        <span>Zoom</span>
        <input
          :value="Math.min(maxZoomPercent, Math.max(MIN_ZOOM_PERCENT, displayedZoomPercent))"
          type="range"
          :min="MIN_ZOOM_PERCENT"
          :max="maxZoomPercent"
          step="5"
          :disabled="isMultiSelect"
          :aria-label="t('zoomTitle')"
          @input="onZoomSliderInput"
        >
        <output
          :title="t('fitToViewTitle')"
          @dblclick.prevent="!isMultiSelect && !fitToView && toggleFitToView()"
        >{{ displayedZoomPercent }}%</output>
      </label>
      <button
        v-if="mode !== 'diff'"
        class="preview-position-reset preview-control-group"
        :class="{ 'is-active': fitToView }"
        type="button"
        :disabled="isMultiSelect"
        :aria-pressed="fitToView"
        :title="t('fitToViewTitle')"
        @click="toggleFitToView"
      >
        <Maximize2 />
        {{ t("fitToView") }}
      </button>
      <button
        v-if="mode !== 'diff'"
        class="preview-position-reset preview-control-group"
        type="button"
        :disabled="isMultiSelect"
        :title="t('resetPosTitle')"
        @click="resetPan"
      >
        <LocateFixed />
        {{ t("resetPos") }}
      </button>
      <div
        v-if="mode !== 'diff'"
        class="flagport-control-group preview-control-group"
        :class="{ 'is-active': showTargetResultOverlay }"
      >
        <button
          class="preview-position-reset flagport-toggle-button"
          :class="{ 'is-active': showTargetResultOverlay }"
          type="button"
          :disabled="!pair || isMultiSelect"
          :aria-pressed="showTargetResultOverlay"
          :title="isMultiSelect ? t('multiSelectDisabledHint') : t('resultOverlayToggleTitle')"
          @click="showTargetResultOverlay = !showTargetResultOverlay"
        >
          <Eye />
          {{ t("resultOverlayToggle") }}
        </button>
        <label
          v-if="pair && showTargetResultOverlay && !isMultiSelect"
          class="result-overlay-opacity-field"
          :title="t('resultOverlayOpacityTitle')"
        >
          <input
            v-model.number="targetResultOverlayOpacity"
            type="range"
            min="0"
            max="100"
            step="5"
            :aria-label="t('resultOverlayOpacityTitle')"
          >
          <span>{{ targetResultOverlayOpacity }}%</span>
        </label>
      </div>
      <div
        v-if="showSourceFitControls && mode !== 'diff'"
        class="source-fit-toolbar preview-control-group"
        role="group"
        :aria-label="t('fitModeAria')"
      >
        <button
          v-for="option in visibleSourceFitModes"
          :key="option.value"
          type="button"
          :disabled="option.value === 'manual' && (!pair || isMultiSelect)"
          :class="{ 'is-active': sourceFit === option.value }"
          :title="option.value === 'manual' && isMultiSelect ? t('multiSelectDisabledHint') : option.title"
          @click="selectSourceFit(option.value)"
        >
          {{ option.label }}
        </button>
      </div>
      <div
        v-if="mode !== 'diff' && !isManualFit"
        class="trim-control-group preview-control-group"
        :class="{ 'is-active': savedTrimEnabled }"
      >
        <button
          class="preview-position-reset trim-toggle-button"
          :class="{ 'is-active': savedTrimEnabled }"
          type="button"
          :disabled="!pair"
          :aria-pressed="savedTrimEnabled"
          :title="trimButtonTitle"
          @click="toggleTrim"
        >
          <Scissors />
          {{ t("partTrim") }}
        </button>
        <label
          v-if="pair && savedTrimEnabled"
          class="trim-threshold-field"
          :title="t('trimThresholdTitle')"
        >
          <input
            type="number"
            min="0"
            max="255"
            step="1"
            :value="configuredTrimThreshold"
            :aria-label="t('trimThresholdAria')"
            @input="onTrimThresholdInput($event.target.value)"
            @change="updateTrimThreshold($event.target.value)"
          >
        </label>
        <span
          v-if="!isMultiSelect && pair && savedTrimEnabled && trimBoundsSummary"
          class="trim-bounds-badge"
          :title="t('trimBoundsTitle')"
        >
          {{ trimBoundsSummary }}
        </span>
      </div>
      <button
        v-if="mode !== 'diff'"
        class="preview-position-reset preview-control-group"
        :class="{ 'is-active': savedFlipX }"
        type="button"
        :disabled="!pair"
        :aria-pressed="savedFlipX"
        :title="t('flipXTitle')"
        @click="toggleFlipX"
      >
        <FlipHorizontal2 />
        {{ t("partFlipX") }}
      </button>
      <div
        v-if="mode !== 'diff'"
        class="black-border-control-group preview-control-group"
        :class="{ 'is-active': savedKeepBlackBorder }"
      >
        <button
          class="preview-position-reset black-border-toggle-button"
          :class="{ 'is-active': savedKeepBlackBorder }"
          type="button"
          :disabled="!pair"
          :aria-pressed="savedKeepBlackBorder"
          :title="keepBlackBorderButtonTitle"
          @click="toggleKeepBlackBorder"
        >
          <Frame />
          {{ t("partKeepBlackBorder") }}
        </button>
        <template v-if="pair && savedKeepBlackBorder">
          <span
            v-if="!isMultiSelect"
            class="black-border-width-badge"
            :class="{ 'is-empty': !detectedTargetBlackBorder?.hasBorder }"
            :title="t('blackBorderWidthTitle')"
          >
            {{ detectedBlackBorderLabel }}
          </span>
          <button
            class="black-border-mode-btn"
            :class="{ 'is-active': savedBlackBorderMode === 'original' }"
            type="button"
            :aria-pressed="savedBlackBorderMode === 'original'"
            @click="selectBlackBorderMode('original')"
          >
            {{ t("blackBorderModeOriginal") }}
          </button>
          <button
            class="black-border-mode-btn"
            :class="{ 'is-active': savedBlackBorderMode === 'color' }"
            type="button"
            :aria-pressed="savedBlackBorderMode === 'color'"
            @click="selectBlackBorderMode('color')"
          >
            {{ t("blackBorderModeColor") }}
          </button>
          <label
            v-if="savedBlackBorderMode === 'color'"
            class="black-border-color-field"
            :title="`${t('blackBorderColorTitle')} (${savedBlackBorderColor})`"
          >
            <input
              type="color"
              :value="savedBlackBorderColor"
              :aria-label="t('blackBorderColorTitle')"
              @input="updateBlackBorderColor($event.target.value)"
            >
          </label>
        </template>
      </div>
      <div
        v-if="mode !== 'diff'"
        class="flagport-control-group preview-control-group"
        :class="{ 'is-active': isFlagPort }"
      >
        <button
          class="preview-position-reset flagport-toggle-button"
          :class="{ 'is-active': isFlagPort }"
          type="button"
          :disabled="!pair"
          :aria-pressed="isFlagPort"
          :title="t('flagportToggleTitle')"
          @click="toggleFlagPort"
        >
          <Flag />
          {{ t("flagportToggle") }}
        </button>
        <template v-if="pair && isFlagPort">
          <span
            v-if="!isMultiSelect && flagPortPreview?.metrics"
            class="flagport-iou-pill"
            :class="{ 'is-warn': flagPortPreview.metrics.fallbackToGuide }"
            :title="flagPortPreview.metrics.fallbackToGuide ? t('flagportFallbackWarn') : t('flagportMetricIou', { v: (flagPortPreview.metrics.alignmentIou * 100).toFixed(1) })"
          >
            {{ flagPortPreview.metrics.fallbackToGuide
              ? t("flagportFallbackWarn")
              : `${(flagPortPreview.metrics.alignmentIou * 100).toFixed(0)}%` }}
          </span>
          <button
            class="flagport-expand-button"
            type="button"
            :aria-expanded="showFlagPortPanel"
            :title="t('flagportPanelToggleTitle')"
            @click="showFlagPortPanel = !showFlagPortPanel"
          >
            <ChevronUp v-if="showFlagPortPanel" />
            <ChevronDown v-else />
          </button>
        </template>
      </div>
      <div
        v-if="mode !== 'diff'"
        class="flagport-control-group preview-control-group"
        :class="{ 'is-active': isH3ShadowEnabled }"
      >
        <button
          class="preview-position-reset flagport-toggle-button"
          :class="{ 'is-active': isH3ShadowEnabled }"
          type="button"
          :disabled="!pair"
          :aria-pressed="isH3ShadowEnabled"
          :title="t('shadowToggleTitle')"
          @click="toggleH3Shadow"
        >
          <Sun />
          {{ t("shadowToggle") }}
        </button>
        <template v-if="pair && isH3ShadowEnabled">
          <span
            v-if="!isMultiSelect && h3ShadowPreview?.metrics"
            class="flagport-iou-pill"
            :class="{ 'is-warn': h3ShadowPreview.metrics.fallbackToGuide }"
            :title="h3ShadowPreview.metrics.fallbackToGuide
              ? t('shadowFallbackWarn')
              : (h3ShadowPreview.metrics.hasGuideShadow
                ? t('shadowMetricIou', { v: (h3ShadowPreview.metrics.iou * 100).toFixed(1) })
                : t('shadowNoGuideShadow'))"
          >
            {{ h3ShadowPreview.metrics.fallbackToGuide
              ? t("shadowFallbackWarn")
              : (h3ShadowPreview.metrics.hasGuideShadow
                ? `${(h3ShadowPreview.metrics.iou * 100).toFixed(0)}%`
                : t("shadowNoGuideShadow")) }}
          </span>
          <button
            class="flagport-expand-button"
            type="button"
            :aria-expanded="showH3ShadowPanel"
            :title="t('shadowPanelToggleTitle')"
            @click="showH3ShadowPanel = !showH3ShadowPanel"
          >
            <ChevronUp v-if="showH3ShadowPanel" />
            <ChevronDown v-else />
          </button>
        </template>
      </div>
      <div
        v-if="mode !== 'diff'"
        class="bg-control-group preview-control-group"
        :class="{ 'is-active': Boolean(savedBackground) }"
        :title="t('bgControlTitle')"
      >
        <span class="bg-control-label">
          <img
            v-if="resourceBgPreviewSrc"
            class="bg-control-thumb"
            :src="resourceBgPreviewSrc"
            alt=""
            aria-hidden="true"
          >
          {{ t("bgControlLabel") }}
        </span>
        <select
          class="bg-control-select"
          :disabled="!pair"
          :value="savedBackground"
          :aria-label="t('bgControlTitle')"
          @change="onBackgroundSelectChange"
        >
          <option value="">{{ t("bgNoneOption") }}</option>
          <option value="clean-target">{{ t("compositeBgCleanTarget") }}</option>
          <option
            v-if="documentResourceBackground"
            :value="documentResourceBackground"
          >
            {{ shortResourceBackgroundLabel(documentResourceBackground) }}
          </option>
          <option
            v-if="savedResourceBackground && savedResourceBackground !== documentResourceBackground"
            :value="savedResourceBackground"
          >
            {{ shortResourceBackgroundLabel(savedResourceBackground) }}
          </option>
          <option value="__custom__">{{ t("bgCustomOption") }}</option>
        </select>
      </div>
      <button
        v-if="mode !== 'diff'"
        class="preview-position-reset preview-control-group"
        :class="{ 'is-active': showCompositeEditor || compositeLayerCount > 0 }"
        type="button"
        :disabled="!pair || isMultiSelect"
        :aria-pressed="showCompositeEditor && !isMultiSelect"
        :title="isMultiSelect ? t('multiSelectDisabledHint') : t('compositeBtnTitle')"
        @click="toggleCompositeEditor"
      >
        <Layers />
        {{ compositeLayerCount > 0
          ? t("compositeBtnCount", { count: compositeLayerCount })
          : t("compositeBtn") }}
      </button>
      <div
        class="segmented preview-control-group"
        role="group"
        :aria-label="t('cutoutModeAria')"
      >
        <button
          v-for="option in visibleCutoutModes"
          :key="option.value"
          type="button"
          :disabled="!pair || (isMultiSelect && option.value === 'manual')"
          :class="{ 'is-active': activeCutoutMode === option.value }"
          :title="isMultiSelect && option.value === 'manual' ? t('multiSelectDisabledHint') : (option.title || option.label)"
          @click="selectCutoutMode(option.value)"
        >
          {{ option.label }}
        </button>
      </div>
      <button
        class="preview-position-reset preview-control-group"
        type="button"
        :disabled="!pair || isMultiSelect"
        :title="isMultiSelect ? t('multiSelectDisabledHint') : t('copyConfigTitle')"
        @click="emit('copy-config')"
      >
        <Copy />
        {{ t("copyConfig") }}
      </button>
      <button
        class="preview-position-reset preview-control-group"
        :class="{ 'is-active': isMultiSelect && Boolean(copiedConfig) }"
        type="button"
        :disabled="(!pair && !isMultiSelect) || !copiedConfig"
        :title="isMultiSelect && copiedConfig
          ? t('pasteConfigBatchTitle', {
            source: copiedConfig.sourceLabel || t('copiedItemFallback'),
            summary: copiedConfig.summary || t('defaultConfig'),
            count: multiSelectCount,
          })
          : pasteConfigButtonTitle"
        @click="handlePasteConfig"
      >
        <ClipboardPaste />
        {{ isMultiSelect
          ? t("pasteConfigCount", { count: multiSelectCount })
          : t("pasteConfig") }}
      </button>
    </div>

    <div v-if="isMultiSelect" class="multi-select-banner" role="status">
      {{ t("multiSelectPreviewNotice", { count: multiSelectCount }) }}
    </div>

    <div
      v-if="isFlagPort && showFlagPortPanel && pair && mode !== 'diff'"
      class="flagport-editor-panel"
    >
      <div class="flagport-editor-row">
        <span class="editor-section-title">{{ t("flagportPanelTitle") }}</span>
        <div class="flagport-toggles-group">
          <label class="crop-check-field" :title="t('flagportRemoveFlagTitle')">
            <input
              type="checkbox"
              :checked="savedFlagPortOptions.removeFlag"
              @change="updateFlagPortOption('removeFlag', $event.target.checked)"
            >
            <span>{{ t("flagportRemoveFlag") }}</span>
          </label>
          <label class="crop-check-field" :title="t('flagportRemoveShadowTitle')">
            <input
              type="checkbox"
              :checked="savedFlagPortOptions.removeShadow"
              @change="updateFlagPortOption('removeShadow', $event.target.checked)"
            >
            <span>{{ t("flagportRemoveShadow") }}</span>
          </label>
          <label class="crop-check-field" :title="t('flagportFillHolesTitle')">
            <input
              type="checkbox"
              :checked="savedFlagPortOptions.fillHoles"
              :disabled="!savedFlagPortOptions.removeFlag"
              @change="updateFlagPortOption('fillHoles', $event.target.checked)"
            >
            <span>{{ t("flagportFillHoles") }}</span>
          </label>
          <label class="crop-check-field" :title="t('flagportColorCorrectTitle')">
            <input
              type="checkbox"
              :checked="savedFlagPortOptions.colorCorrectFill"
              :disabled="!savedFlagPortOptions.removeFlag || !savedFlagPortOptions.fillHoles"
              @change="updateFlagPortOption('colorCorrectFill', $event.target.checked)"
            >
            <span>{{ t("flagportColorCorrect") }}</span>
          </label>
          <label class="crop-check-field" :title="t('flagportRestoreAlphaTitle')">
            <input
              type="checkbox"
              :checked="savedFlagPortOptions.restoreAlpha"
              @change="updateFlagPortOption('restoreAlpha', $event.target.checked)"
            >
            <span>{{ t("flagportRestoreAlpha") }}</span>
          </label>
        </div>
        <div v-if="!isMultiSelect" class="flagport-view-group">
          <label class="crop-check-field" :title="t('flagportShowMaskTitle')">
            <input v-model="showFlagPortMask" type="checkbox">
            <span>{{ t("flagportShowMask") }}</span>
          </label>
          <label class="crop-check-field" :title="t('flagportShowGuideAlignTitle')">
            <input v-model="showFlagPortGuideAlign" type="checkbox">
            <span>{{ t("flagportShowGuideAlign") }}</span>
          </label>
          <span class="flagport-legend" aria-hidden="true">
            <span class="flagport-legend-dot is-flag" />{{ t("flagportLegendFlag") }}
            <span class="flagport-legend-dot is-shadow" />{{ t("flagportLegendShadow") }}
            <span class="flagport-legend-dot is-guide" />{{ t("flagportLegendGuide") }}
          </span>
        </div>
      </div>

      <div class="flagport-editor-row">
        <div class="flagport-placement-group">
          <div
            class="segmented"
            role="group"
            :aria-label="t('flagportPlacementAria')"
          >
            <button
              v-for="opt in flagPortPlacementOptions"
              :key="opt.value"
              type="button"
              :class="{ 'is-active': savedFlagPortOptions.placementMode === opt.value }"
              :title="opt.title"
              @click="updateFlagPortOption('placementMode', opt.value)"
            >
              {{ opt.label }}
            </button>
          </div>
          <label
            v-if="savedFlagPortOptions.placementMode === 'auto'"
            class="crop-number-field flagport-threshold-field"
            :title="t('flagportThresholdTitle')"
          >
            <span>{{ t("flagportThresholdLabel") }}</span>
            <input
              type="number"
              min="0.1"
              max="2.0"
              step="0.02"
              :value="savedFlagPortOptions.shrinkThreshold"
              @change="updateFlagPortOption('shrinkThreshold', Number($event.target.value))"
            >
          </label>
          <label class="crop-number-field" :title="t('flagportOffsetXTitle')">
            <span>ΔX</span>
            <input
              type="number"
              min="-256"
              max="256"
              step="1"
              :value="savedFlagPortOptions.offsetX"
              @change="updateFlagPortOption('offsetX', Number($event.target.value))"
            >
          </label>
          <label class="crop-number-field" :title="t('flagportOffsetYTitle')">
            <span>ΔY</span>
            <input
              type="number"
              min="-256"
              max="256"
              step="1"
              :value="savedFlagPortOptions.offsetY"
              @change="updateFlagPortOption('offsetY', Number($event.target.value))"
            >
          </label>
          <button
            v-if="flagPortOptionsModified"
            class="preview-image-toggle flagport-reset-btn"
            type="button"
            :title="t('flagportResetDefaultsTitle')"
            @click="resetFlagPortOptions"
          >
            <RotateCcw />
            {{ t("flagportResetDefaults") }}
          </button>
        </div>

        <div class="flagport-metrics-group">
          <span v-if="isMultiSelect" class="flagport-metric-badge is-batch">
            {{ t("multiSelectBatchTargetBadge", { count: multiSelectCount }) }}
          </span>
          <span v-else-if="flagPortLoading" class="flagport-metric-badge">
            {{ t("flagportLoading") }}
          </span>
          <template v-else-if="flagPortPreview?.metrics">
            <span
              v-if="flagPortPreview.metrics.fallbackToGuide"
              class="flagport-metric-badge is-warn"
            >
              {{ t("flagportFallbackWarn") }}
            </span>
            <span class="flagport-metric-badge">
              {{ t("flagportMetricIou", { v: (flagPortPreview.metrics.alignmentIou * 100).toFixed(1) }) }}
            </span>
            <span class="flagport-metric-badge">
              {{ t("flagportMetricScale", { v: Number(flagPortPreview.metrics.guideScale).toFixed(2) }) }}
            </span>
            <span class="flagport-metric-badge">
              {{ flagPortPreview.metrics.effectivePlacement === "iou"
                ? t("flagportMetricPlacementIou")
                : t("flagportMetricPlacementBounds") }}
            </span>
            <span class="flagport-metric-badge">
              {{ flagPortPreview.metrics.extendedPolePixels > 0
                ? t("flagportMetricFlagPxExt", {
                  count: flagPortPreview.metrics.flagPixels,
                  ext: flagPortPreview.metrics.extendedPolePixels,
                })
                : t("flagportMetricFlagPx", { count: flagPortPreview.metrics.flagPixels }) }}
            </span>
            <span class="flagport-metric-badge">
              {{ t("flagportMetricShadowPx", { count: flagPortPreview.metrics.shadowPixels }) }}
            </span>
            <span
              v-if="savedFlagPortOptions.removeFlag && savedFlagPortOptions.fillHoles"
              class="flagport-metric-badge"
            >
              {{ flagPortPreview.metrics.colorCorrected
                ? t("flagportMetricFillPxColor", { count: flagPortPreview.metrics.filledPixels })
                : t("flagportMetricFillPx", { count: flagPortPreview.metrics.filledPixels }) }}
            </span>
          </template>
        </div>
      </div>
    </div>

    <div
      v-if="mode !== 'diff' && pair && isH3ShadowEnabled && showH3ShadowPanel"
      class="flagport-editor-panel"
      role="region"
      :aria-label="t('shadowPanelTitle')"
    >
      <div class="flagport-editor-row">
        <span class="editor-section-title">{{ t("shadowPanelTitle") }}</span>
        <div
          class="segmented"
          role="group"
          :aria-label="t('shadowModeAria')"
        >
          <button
            v-for="option in shadowModeOptions"
            :key="option.value"
            type="button"
            :class="{ 'is-active': savedShadowMode === option.value }"
            :title="option.title"
            @click="selectShadowMode(option.value)"
          >
            {{ option.label }}
          </button>
        </div>

        <div v-if="!isMultiSelect" class="flagport-view-group">
          <label class="crop-check-field" :title="t('shadowShowOverlayTitle')">
            <input v-model="showH3ShadowOverlay" type="checkbox">
            <span>{{ t("shadowShowOverlay") }}</span>
          </label>
          <span v-if="showH3ShadowOverlay" class="flagport-legend" aria-hidden="true">
            <span class="flagport-legend-dot is-shadow-old" />{{ t("shadowLegendOld") }}
            <span class="flagport-legend-dot is-shadow-new" />{{ t("shadowLegendNew") }}
            <span class="flagport-legend-dot is-shadow-overlap" />{{ t("shadowLegendOverlap") }}
            <span class="flagport-legend-dot is-shadow-ground" />{{ t("shadowLegendGround") }}
          </span>
        </div>

        <div class="flagport-metrics-group">
          <span v-if="isMultiSelect" class="flagport-metric-badge is-batch">
            {{ t("multiSelectBatchTargetBadge", { count: multiSelectCount }) }}
          </span>
          <span v-else-if="h3ShadowLoading" class="flagport-metric-badge">
            {{ t("shadowLoading") }}
          </span>
          <template v-else-if="h3ShadowPreview?.metrics">
            <span
              class="flagport-metric-badge"
              :class="{ 'is-warn': h3ShadowPreview.metrics.fallbackToGuide }"
            >
              {{ h3ShadowPreview.metrics.fallbackToGuide
                ? t("shadowFallbackWarn")
                : h3ShadowEffectiveLabel }}
            </span>
            <span
              v-if="h3ShadowPreview.metrics.hasGuideShadow"
              class="flagport-metric-badge"
              :class="{ 'is-warn': !h3ShadowPreview.metrics.fitValid }"
            >
              {{ t("shadowMetricIou", { v: (h3ShadowPreview.metrics.iou * 100).toFixed(1) }) }}
            </span>
            <span
              v-if="h3ShadowPreview.metrics.hasGuideShadow"
              class="flagport-metric-badge"
            >
              {{ t("shadowMetricSlope", {
                kx: Number(h3ShadowPreview.metrics.kx).toFixed(3),
                ky: Number(h3ShadowPreview.metrics.ky).toFixed(3),
              }) }}
            </span>
            <span
              v-if="h3ShadowPreview.metrics.hasGuideShadow"
              class="flagport-metric-badge"
            >
              {{ t("shadowMetricOffset", {
                tx: Number(h3ShadowPreview.metrics.tx).toFixed(1),
                ty: Number(h3ShadowPreview.metrics.ty).toFixed(1),
              }) }}
            </span>
            <span
              v-if="h3ShadowPreview.metrics.hasGuideShadow"
              class="flagport-metric-badge"
            >
              {{ t("shadowMetricGround", {
                y: Number(h3ShadowPreview.metrics.groundY).toFixed(1),
              }) }}
            </span>
            <span class="flagport-metric-badge">
              {{ t("shadowMetricPixels", {
                src: h3ShadowPreview.metrics.sourceShadowPixels,
                guide: h3ShadowPreview.metrics.guideShadowPixels,
                out: h3ShadowPreview.metrics.outputShadowPixels,
              }) }}
            </span>
          </template>
        </div>
      </div>
    </div>

    <div
      v-if="externalPair"
      class="external-mapping-banner"
      :class="{ 'is-conflict': Boolean(pair) }"
      role="status"
    >
      <span class="external-mapping-banner-text">
        <template v-if="pair">
          {{ t("externalConflictPrefix") }}
          <strong>{{ externalMappingNames }}</strong>
          {{ t("externalConflictSuffix", { source: externalPair.sourceName || externalPair.source || t("externalMappedFallback") }) }}
        </template>
        <template v-else>
          {{ t("externalMappedPrefix") }}
          <strong>{{ externalMappingNames }}</strong>
          {{ t("externalMappedMiddle") }}
          <code>{{ externalPair.sourceName || externalPair.source || "-" }}</code>
          {{ t("externalMappedSuffix") }}
        </template>
      </span>
      <button
        v-if="externalPair.mappingName"
        class="preview-image-toggle"
        type="button"
        @click="emit('open-external-mapping', externalPair)"
      >
        {{ t("openExternalMapping", { name: externalPair.mappingName }) }}
      </button>
    </div>

    <CompositePlacementsEditor
      v-if="!isMultiSelect && showCompositeEditor && pair && mode !== 'diff'"
      :background="draftCompositeBackground"
      :placements="draftPlacements"
      :selected-index="selectedPlacementIndex"
      :dirty="compositeDirty"
      :show-overlay="showCompositeOverlay"
      :show-boxes="showCompositeBoxes"
      :overlay-opacity="compositeOverlayOpacity"
      @update:background="updateCompositeBackground"
      @update:selected-index="selectedPlacementIndex = $event"
      @update:show-overlay="showCompositeOverlay = $event"
      @update:show-boxes="showCompositeBoxes = $event"
      @update:overlay-opacity="compositeOverlayOpacity = $event"
      @add="addCompositePlacement"
      @distribute="distributeCompositePlacements"
      @duplicate="duplicateCompositePlacement"
      @remove="removeCompositePlacement"
      @move="moveCompositePlacement"
      @update-field="updateCompositeField"
      @save="saveCompositePlacements"
      @clear="clearCompositePlacements"
      @cancel="cancelCompositePlacements"
    />

    <div v-if="!isMultiSelect && showCropToolbar" class="crop-editor-toolbar">
      <div class="crop-inputs-group">
        <span
          class="editor-section-title"
          :title="t('cropEditorTitleTooltip')"
        >
          {{ t("cropEditorTitle") }}
        </span>
        <label class="crop-number-field">
          <span>X</span>
          <input
            type="number"
            :value="activeCrop?.x ?? 0"
            @change="updateCropField('x', $event.target.value)"
          >
        </label>
        <label class="crop-number-field">
          <span>Y</span>
          <input
            type="number"
            :value="activeCrop?.y ?? 0"
            @change="updateCropField('y', $event.target.value)"
          >
        </label>
        <label class="crop-number-field">
          <span>W</span>
          <input
            type="number"
            min="1"
            :value="activeCrop?.width ?? 1"
            @change="updateCropField('width', $event.target.value)"
          >
        </label>
        <label class="crop-number-field">
          <span>H</span>
          <input
            type="number"
            min="1"
            :value="activeCrop?.height ?? 1"
            @change="updateCropField('height', $event.target.value)"
          >
        </label>
        <label class="crop-check-field" :title="t('cropKeepAspectTitle')">
          <input v-model="lockCropAspect" type="checkbox">
          <span>{{ t("partPreserveAspect") }}</span>
        </label>
        <span
          v-if="cropScaleInfo"
          class="crop-scale-badge"
          :title="cropScaleInfo.nonUniform
            ? t('cropScaleNonUniformTitle', { x: (cropScaleInfo.x * 100).toFixed(1), y: (cropScaleInfo.y * 100).toFixed(1) })
            : t('cropScaleUniformTitle', { x: (cropScaleInfo.x * 100).toFixed(1) })"
        >
          {{ cropScaleInfo.nonUniform
            ? t('cropScaleNonUniform', { x: cropScaleInfo.x.toFixed(2), y: cropScaleInfo.y.toFixed(2) })
            : t('cropScaleUniform', { v: ((cropScaleInfo.x + cropScaleInfo.y) / 2).toFixed(2) }) }}
        </span>
        <span v-if="hasPendingManualChanges" class="crop-dirty-badge">
          {{ t("unsaved") }}
        </span>
      </div>
      <div class="crop-actions-group">
        <button
          class="preview-image-toggle"
          type="button"
          :title="t('cropAutoFitTitle')"
          @click="autoFitCrop"
        >
          {{ t("cropAutoFit") }}
        </button>
        <button
          v-if="activeCrop"
          class="preview-image-toggle"
          type="button"
          :title="t('cropClearTitle')"
          @click="clearDraftCrop"
        >
          {{ t("cropClear") }}
        </button>
        <button
          class="preview-image-toggle is-active"
          type="button"
          :disabled="!hasPendingManualChanges"
          :title="t('cropSaveTitle')"
          @click="saveManualCrop(false)"
        >
          {{ t("save") }}
        </button>
        <button
          v-if="animationPairCount > 1"
          class="preview-image-toggle"
          type="button"
          :disabled="!hasPendingManualChanges && !activeCrop"
          :title="t('cropSaveAnimTitle')"
          @click="saveManualCrop(true)"
        >
          {{ t("cropSaveAnim", { count: animationPairCount }) }}
        </button>
        <button
          class="preview-image-toggle"
          type="button"
          :title="t('cropCancelTitle')"
          @click="cancelManualCrop"
        >
          {{ t("cancel") }}
        </button>
      </div>
    </div>

    <div
      v-if="!isMultiSelect && (hasCutout || hasTargetHd)"
      class="preview-image-toolbar"
    >
      <template v-if="hasCutout">
        <span class="preview-image-status">{{ t("cutoutAvailable") }}</span>
        <button
          class="preview-image-toggle"
          :class="{ 'is-active': showCutout }"
          type="button"
          :aria-pressed="showCutout"
          @click="toggleShowCutout"
        >
          {{ t("cutoutResult") }}
        </button>
        <button
          class="preview-image-toggle"
          :class="{ 'is-active': showEdges }"
          type="button"
          :aria-pressed="showEdges"
          @click="toggleShowEdges"
        >
          {{ t("showEdge") }}
        </button>
      </template>
      <template v-if="hasTargetHd">
        <span v-if="!hasCutout" class="preview-image-status">{{ t("targetHdAvailable") }}</span>
        <span v-if="leftHdInfo.scale" class="hd-toolbar-badge">
          {{ leftHdInfo.scale }}x
        </span>
        <div
          class="segmented preview-control-group"
          role="group"
          :aria-label="t('targetHdModeAria')"
        >
          <button
            v-for="option in [
              ['original', t('hdModeOriginal'), t('hdModeOriginalTitle')],
              ['split', t('hdModeSplit'), t('hdModeSplitTitle')],
              ['hd', t('hdModeHd'), t('hdModeHdTitle')],
              ['side-by-side', t('hdModeSideBySide'), t('hdModeSideBySideTitle')],
            ]"
            :key="option[0]"
            type="button"
            :class="{ 'is-active': effectiveTargetHdMode === option[0] }"
            :title="option[2]"
            @click="selectTargetHdMode(option[0])"
          >
            {{ option[1] }}
          </button>
        </div>
        <button
          class="preview-image-toggle"
          type="button"
          :title="t('fullImageTitle')"
          @click="openHdPopup(leftHdSource, `${previewLeft?.name || 'target'} HD`)"
        >
          {{ t("fullImage") }}
        </button>
      </template>
    </div>

    <div
      class="comparison-stage screenshot-stage"
      :class="{ 'is-multi-disabled': isMultiSelect }"
      :data-mode="mode"
      :data-preview-rendering="previewRendering"
    >
      <div class="comparison-side screenshot-side">
        <div class="comparison-label image-caption">
          <span class="caption-kind">target.pic</span>
          <span class="caption-name">{{ previewLeft?.name || t("unselected") }}</span>
          <span class="caption-meta">
            frame {{ leftFrameCount ? displayLeftFrame + 1 : 0 }} / {{ leftFrameCount }}
          </span>
          <span
            v-if="targetNaturalSize.width && targetNaturalSize.height"
            class="caption-meta"
          >
            {{ targetNaturalSize.width }} x {{ targetNaturalSize.height }}
          </span>
          <span
            v-if="(showCompositePreviewOverlay || showCropResultOverlay) && leftEditorPreviewMeta.canvasWidth && leftEditorPreviewMeta.canvasHeight"
            class="caption-meta hd-scale-pill"
          >
            {{ leftEditorPreviewMeta.isHd
              ? t("leftEditorResBadgeHd", {
                moveScale: PLACEMENT_MOVE_SCALE,
                hdScale: leftEditorPreviewMeta.scale ? `${leftEditorPreviewMeta.scale}x` : "HD",
                w: leftEditorPreviewMeta.canvasWidth,
                h: leftEditorPreviewMeta.canvasHeight,
              })
              : t("leftEditorResBadge", {
                moveScale: PLACEMENT_MOVE_SCALE,
                w: leftEditorPreviewMeta.canvasWidth,
                h: leftEditorPreviewMeta.canvasHeight,
              }) }}
          </span>
          <span
            v-if="showTargetHdImage && leftHdInfo.scale"
            class="caption-meta hd-scale-pill"
          >
            {{ targetHdModeLabel }} {{ leftHdInfo.scale }}x
          </span>
          <span
            v-if="showTargetHdImage && leftHdNaturalSize.width && leftHdNaturalSize.height"
            class="caption-meta"
          >
            HD {{ leftHdNaturalSize.width }} x {{ leftHdNaturalSize.height }}
          </span>
        </div>
        <div
          ref="targetWellsContainer"
          class="target-side-wells"
          :class="{ 'is-split': isTargetHdSideOverflow }"
        >
          <div
            v-if="isTargetHdSideOverflow"
            class="image-well screenshot-well target-hd-side-well"
            :class="{ 'is-panning': panningSide === 'left' }"
            :title="t('targetHdWellTitle')"
            @pointerdown="startPan('left', $event)"
            @pointermove="movePan"
            @pointerup="stopPan"
            @pointercancel="stopPan"
            @lostpointercapture="stopPan"
            @dragstart.prevent
          >
            <span class="target-well-tag is-hd" aria-hidden="true">{{ t("hdModeHd") }}</span>
            <div
              v-if="leftHdSource"
              class="target-preview-box target-hd-side-box"
              :style="targetHdSideBoxStyle"
              :title="t('targetHdImgTitle')"
              @dblclick.stop="openHdPopup(leftHdSource, `${previewLeft?.name || 'target'} HD`)"
            >
              <img
                ref="leftHdImage"
                class="target-hd-overlay-image"
                :src="leftHdSource"
                alt=""
                draggable="false"
                @load="handleLeftHdLoad"
              >
            </div>
          </div>
          <div
            ref="leftWell"
            class="image-well screenshot-well"
            :class="{ 'is-panning': panningSide === 'left' }"
            :title="t('dragImageTitle')"
            @pointerdown="startPan('left', $event)"
            @pointermove="movePan"
            @pointerup="stopPan"
            @pointercancel="stopPan"
            @lostpointercapture="stopPan"
            @dragstart.prevent
          >
            <span
              v-if="isTargetHdSideOverflow"
              class="target-well-tag"
              aria-hidden="true"
            >
              {{ t("hdModeOriginal") }}
            </span>
            <div
              v-if="showTargetHdSideBySide && !isTargetHdSideOverflow && leftHdSource"
              class="target-preview-box target-hd-side-box is-inline-left"
              :style="targetHdSideBoxStyle"
              :title="t('targetHdImgTitle')"
              @dblclick.stop="openHdPopup(leftHdSource, `${previewLeft?.name || 'target'} HD`)"
            >
              <img
                ref="leftHdImage"
                class="target-hd-overlay-image"
                :src="leftHdSource"
                alt=""
                draggable="false"
                @load="handleLeftHdLoad"
              >
            </div>
            <div
              v-if="leftSource"
              ref="targetPreviewBox"
              class="target-preview-box"
              :class="{ 'has-composite-editor': showCompositeInteractiveBoxes }"
              :style="targetBoxStyle"
            >
              <img
                ref="leftImage"
                class="target-preview-image"
                :style="targetOriginalImageStyle"
                :src="leftSource"
                alt=""
                draggable="false"
                @load="handleTargetLoad"
              >
              <img
                v-if="showTargetHdOverlay"
                ref="leftHdImage"
                class="target-hd-overlay-image"
                :style="targetHdImageStyle"
                :src="leftHdSource"
                alt=""
                draggable="false"
                @load="handleLeftHdLoad"
              >
              <img
                v-if="showFlagPortComposedImage"
                class="flagport-composed-overlay"
                :style="flagPortComposedImageStyle"
                :src="flagPortPreview.composedDataUrl"
                alt=""
                draggable="false"
              >
              <img
                v-if="showH3ShadowComposedImage"
                class="flagport-composed-overlay"
                :style="h3ShadowComposedImageStyle"
                :src="h3ShadowPreview.composedDataUrl"
                alt=""
                draggable="false"
              >
              <img
                v-if="showH3ShadowDiagnosticOverlay"
                class="h3shadow-diagnostic-overlay"
                :src="h3ShadowPreview.shadowOverlayDataUrl"
                alt=""
                draggable="false"
              >
              <canvas
                v-if="showCropResultOverlay && !showH3ShadowComposedImage && !showCompositePreviewOverlay"
                ref="cropOverlayCanvas"
                class="crop-target-overlay"
                :style="{ opacity: targetResultOverlayOpacity / 100 }"
                aria-hidden="true"
              />
              <canvas
                v-if="showCompositePreviewOverlay"
                ref="compositePreviewCanvas"
                class="composite-target-overlay"
                :style="{ opacity: compositeOverlayOpacity / 100 }"
                aria-hidden="true"
              />
              <template v-if="showCompositeInteractiveBoxes">
                <div
                  v-for="(item, index) in draftPlacements"
                  :key="`placement-box-${index}`"
                  class="composite-placement-box"
                  :class="{
                    'is-selected': index === selectedPlacementIndex,
                    'is-dragging': draggingPlacement && index === selectedPlacementIndex,
                  }"
                  :style="placementBoxStyle(item, index)"
                  @pointerdown="startPlacementDrag(index, 'move', $event)"
                  @pointermove="movePlacementDrag"
                  @pointerup="stopPlacementDrag"
                  @pointercancel="stopPlacementDrag"
                  @lostpointercapture="stopPlacementDrag"
                >
                  <span class="composite-box-label">{{ index + 1 }}</span>
                  <template v-if="index === selectedPlacementIndex">
                    <span
                      v-for="edge in placementResizeEdges"
                      :key="`edge-${edge}`"
                      class="composite-resize-edge"
                      :class="`is-${edge}`"
                      @pointerdown="startPlacementDrag(index, edge, $event)"
                      @pointermove="movePlacementDrag"
                      @pointerup="stopPlacementDrag"
                      @pointercancel="stopPlacementDrag"
                      @lostpointercapture="stopPlacementDrag"
                    />
                    <span
                      v-for="handle in cropHandles"
                      :key="handle"
                      class="crop-handle"
                      :class="`crop-handle-${handle}`"
                      @pointerdown="startPlacementDrag(index, handle, $event)"
                      @pointermove="movePlacementDrag"
                      @pointerup="stopPlacementDrag"
                      @pointercancel="stopPlacementDrag"
                      @lostpointercapture="stopPlacementDrag"
                    />
                  </template>
                </div>
              </template>
              <div
                v-if="showTargetSplitDivider"
                class="target-split-divider"
                :class="{ 'is-dragging': draggingTargetSplit }"
                :style="targetSplitDividerStyle"
                role="slider"
                tabindex="0"
                :aria-label="t('splitSliderAria')"
                aria-valuemin="0"
                aria-valuemax="100"
                :aria-valuenow="Math.round(targetSplitPercent)"
                :title="t('splitSliderTitle')"
                @pointerdown="startTargetSplitDrag"
                @pointermove="moveTargetSplitDrag"
                @pointerup="stopTargetSplitDrag"
                @pointercancel="stopTargetSplitDrag"
                @lostpointercapture="stopTargetSplitDrag"
                @dblclick.stop.prevent="resetTargetSplit"
                @keydown="onTargetSplitKeyDown"
              />
            </div>
          </div>
        </div>
      </div>

      <div class="comparison-side screenshot-side">
        <div class="comparison-label image-caption">
          <span class="caption-kind">source.pic</span>
          <span class="caption-name">{{ previewRight?.name || t("unselected") }}</span>
          <span class="caption-meta">
            frame {{ rightFrameCount ? displayRightFrame + 1 : 0 }} / {{ rightFrameCount }}
          </span>
          <span
            v-if="sourceNaturalSize.width && sourceNaturalSize.height"
            class="caption-meta"
          >
            {{ sourceNaturalSize.width }} x {{ sourceNaturalSize.height }}
          </span>
        </div>
        <div
          ref="rightWell"
          class="image-well screenshot-well"
          :class="{ 'is-panning': panningSide === 'right' }"
          :title="t('dragImageTitle')"
          @pointerdown="startPan('right', $event)"
          @pointermove="movePan"
          @pointerup="stopPan"
          @pointercancel="stopPan"
          @lostpointercapture="stopPan"
          @dragstart.prevent
        >
          <div
            v-if="rightSource"
            class="target-preview-box source-preview-box"
            :class="{ 'has-crop-editor': showInteractiveCropBox }"
            :style="sourcePreviewBoxStyle"
          >
            <img
              v-if="resourceBgPreviewSrc"
              class="source-resource-bg-image"
              :style="sourceResourceBgStyle"
              :src="resourceBgPreviewSrc"
              alt=""
              aria-hidden="true"
              draggable="false"
            >
            <img
              ref="rightImage"
              class="source-preview-image source-fit-image"
              :class="{ 'is-flipped-x': savedFlipX }"
              :style="sourceFitImageStyle"
              :data-fit="flagPortAlignLayout ? 'fill' : effectiveSourceFit"
              :src="rightSource"
              alt=""
              draggable="false"
              @load="handleSourceLoad"
            >
            <img
              v-if="edgeSource"
              class="cutout-edge-image source-fit-image"
              :class="{ 'is-flipped-x': savedFlipX }"
              :style="sourceFitImageStyle"
              :src="edgeSource"
              :data-fit="flagPortAlignLayout ? 'fill' : effectiveSourceFit"
              alt=""
              draggable="false"
            >
            <img
              v-if="showFlagPortMaskImage"
              class="flagport-mask-overlay source-fit-image"
              :class="{ 'is-flipped-x': savedFlipX }"
              :style="sourceFitImageStyle"
              :src="flagPortPreview.maskOverlayDataUrl"
              :data-fit="flagPortAlignLayout ? 'fill' : effectiveSourceFit"
              alt=""
              draggable="false"
            >
            <div
              v-if="showFlagPortAlignFrameBox"
              class="flagport-align-frame-box"
              :class="{ 'is-dragging': Boolean(flagPortAlignDrag), 'is-readonly': isMultiSelect }"
              :style="flagPortAlignFrameStyle"
              :title="isMultiSelect ? t('multiSelectDisabledHint') : t('flagportAlignFrameDragTitle')"
              @pointerdown="startFlagPortAlignDrag"
              @pointermove="moveFlagPortAlignDrag"
              @pointerup="stopFlagPortAlignDrag"
              @pointercancel="stopFlagPortAlignDrag"
              @lostpointercapture="stopFlagPortAlignDrag"
            >
              <span class="flagport-align-frame-tag">
                {{ flagPortAlignDrag
                  ? `Δ(${flagPortAlignDrag.previewOffsetX}, ${flagPortAlignDrag.previewOffsetY})`
                  : t("flagportAlignFrameTag", {
                    w: flagPortPreview?.guideWidth || targetNaturalSize.width,
                    h: flagPortPreview?.guideHeight || targetNaturalSize.height,
                  }) }}
              </span>
            </div>
            <div
              v-if="showInteractiveCropBox"
              class="interactive-crop-box"
              :class="{ 'is-dragging': draggingCrop }"
              :style="interactiveCropBoxStyle"
              @pointerdown="startCropDrag('move', $event)"
              @pointermove="moveCropDrag"
              @pointerup="stopCropDrag"
              @pointercancel="stopCropDrag"
              @lostpointercapture="stopCropDrag"
            >
              <div
                v-if="blackBorderPreviewStrips.length"
                class="black-border-preview-overlay"
                aria-hidden="true"
              >
                <span
                  v-for="strip in blackBorderPreviewStrips"
                  :key="strip.key"
                  class="black-border-preview-strip"
                  :style="strip.style"
                />
              </div>
              <span
                v-for="handle in cropHandles"
                :key="handle"
                class="crop-handle"
                :class="`crop-handle-${handle}`"
                @pointerdown="startCropDrag(handle, $event)"
                @pointermove="moveCropDrag"
                @pointerup="stopCropDrag"
                @pointercancel="stopCropDrag"
                @lostpointercapture="stopCropDrag"
              />
            </div>
            <div
              v-if="showTrimBoundsOverlay"
              class="trim-bounds-window"
              :style="trimBoundsOverlayStyle"
              aria-hidden="true"
            />
            <div
              v-if="showCoverCrop && !showInteractiveCropBox && !showFlagPortAlignFrameBox"
              class="cover-crop-window"
              :style="cropWindowStyle"
              aria-hidden="true"
            >
              <div
                v-if="blackBorderPreviewStrips.length"
                class="black-border-preview-overlay"
                aria-hidden="true"
              >
                <span
                  v-for="strip in blackBorderPreviewStrips"
                  :key="strip.key"
                  class="black-border-preview-strip"
                  :style="strip.style"
                />
              </div>
            </div>
            <div
              v-if="!showInteractiveCropBox && !showCoverCrop && blackBorderPreviewStrips.length"
              class="black-border-preview-overlay"
              aria-hidden="true"
            >
              <span
                v-for="strip in blackBorderPreviewStrips"
                :key="strip.key"
                class="black-border-preview-strip"
                :style="strip.style"
              />
            </div>
          </div>
        </div>
      </div>

      <canvas
        ref="diffCanvas"
        v-show="mode === 'diff'"
        width="420"
        height="420"
      />

    </div>

  </div>
</template>
