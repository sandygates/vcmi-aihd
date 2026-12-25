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
  ClipboardPaste,
  Copy,
  FlipHorizontal2,
  Frame,
  LocateFixed,
} from "@lucide/vue";
import {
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
});

const emit = defineEmits([
  "cutout-mode",
  "update-process",
  "copy-config",
  "paste-config",
  "open-external-mapping",
]);

const PREVIEW_PREFS_STORAGE_KEY = "defPairing.previewPrefs.v1";
const VALID_COMPARE_MODES = new Set(["side", "overlay", "diff"]);
const VALID_TARGET_HD_MODES = new Set(["original", "split", "hd", "side-by-side"]);
const TARGET_HD_SIDE_GAP = 8;

const mode = ref("side");
const leftImage = ref(null);
const rightImage = ref(null);
const leftHdImage = ref(null);
const targetWellsContainer = ref(null);
const targetWellsWidth = ref(0);
const leftWell = ref(null);
const rightWell = ref(null);
const targetPreviewBox = ref(null);
const diffCanvas = ref(null);
const cropOverlayCanvas = ref(null);
const sourceFit = ref("original");
const previousSourceFit = ref("original");
const unpairedSourceFit = ref("original");
const manualEnteredByUser = ref(false);
const zoom = ref(100);
const showCutout = ref(false);
const showEdges = ref(false);
const targetHdMode = ref("split");
const targetSplitPercent = ref(50);
const draggingTargetSplit = ref(false);
const preferredShowCutout = ref(false);
const preferredShowEdges = ref(false);
const leftHdInfo = ref({ available: false, scale: 0, scales: [], updatedAt: 0 });
const leftHdNaturalSize = ref({ width: 0, height: 0 });
let hdFetchToken = 0;
let targetSplitDragState = null;
let previewPrefsHydrated = false;
const draftCrop = ref(null);
const draftDirty = ref(false);
const lockCropAspect = ref(true);
const overlayCropOnTarget = ref(false);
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
let panState = null;
let cropDragState = null;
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
  { value: "auto", labelKey: "cutoutAuto", titleKey: "cutoutAutoTitle" },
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
  if (mode === "builtin" || mode === "manual" || mode === "auto" || mode === "none") {
    return mode;
  }
  const algorithm = String(props.pair.process?.algorithm || "").trim();
  return algorithm.startsWith("special.") ? "builtin" : "none";
});

const isAdventureFrame = computed(() => {
  return props.pair?.process?.algorithm === "special.adventure-frame";
});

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
  if (!explicitFit && algorithm === "special.adventure-frame") {
    return "fill";
  }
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
  const bx0 = (border.boundsLeft / tgtW) * 100;
  const by0 = (border.boundsTop / tgtH) * 100;
  const bw = ((border.boundsRight - border.boundsLeft) / tgtW) * 100;
  const bh = ((border.boundsBottom - border.boundsTop) / tgtH) * 100;
  const strips = [];
  if (border.top > 0) {
    strips.push({
      key: "top",
      style: {
        left: `${bx0}%`,
        top: `${by0}%`,
        width: `${bw}%`,
        height: `${(border.top / tgtH) * 100}%`,
      },
    });
  }
  if (border.bottom > 0) {
    strips.push({
      key: "bottom",
      style: {
        left: `${bx0}%`,
        top: `${((border.boundsBottom - border.bottom) / tgtH) * 100}%`,
        width: `${bw}%`,
        height: `${(border.bottom / tgtH) * 100}%`,
      },
    });
  }
  if (border.left > 0) {
    strips.push({
      key: "left",
      style: {
        left: `${bx0}%`,
        top: `${by0}%`,
        width: `${(border.left / tgtW) * 100}%`,
        height: `${bh}%`,
      },
    });
  }
  if (border.right > 0) {
    strips.push({
      key: "right",
      style: {
        left: `${((border.boundsRight - border.right) / tgtW) * 100}%`,
        top: `${by0}%`,
        width: `${(border.right / tgtW) * 100}%`,
        height: `${bh}%`,
      },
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
  if (isAdventureFrame.value) {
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
    showCropToolbar.value
      && activeCrop.value
      && sourceNaturalSize.value.width > 0
      && sourceNaturalSize.value.height > 0
  );
});

const showCropResultOverlay = computed(() => {
  return Boolean(
    showCropToolbar.value
      && activeCrop.value
      && overlayCropOnTarget.value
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
  const y = (srcH / 2 - (visual.y + visual.height / 2)) * scale;
  if (mode.value === "side") {
    const targetWidth = targetDisplaySize.value.width || (visual.width * scale);
    return {
      x: (targetWidth - visual.width * scale) / 2 - visual.x * scale,
      y,
    };
  }
  return {
    x: (srcW / 2 - (visual.x + visual.width / 2)) * scale,
    y,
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

const previewScale = computed(() => {
  const percent = Math.min(400, Math.max(25, Number(zoom.value) || 100));
  return percent / 100;
});

const targetDisplaySize = computed(() => ({
  width: targetNaturalSize.value.width * previewScale.value,
  height: targetNaturalSize.value.height * previewScale.value,
}));

const sourceOriginalDisplaySize = computed(() => ({
  width: sourceNaturalSize.value.width * previewScale.value,
  height: sourceNaturalSize.value.height * previewScale.value,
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
  } else if (trimmedCoverLayout.value) {
    const pan = activePan("right");
    style["--pan-x"] = `${pan.x + trimmedCoverLayout.value.offsetX}px`;
    style["--pan-y"] = `${pan.y + trimmedCoverLayout.value.offsetY}px`;
  }
  return style;
});

const sourceFitImageStyle = computed(() => {
  if (effectiveSourceFit.value !== "trim-fit" || showInteractiveCropBox.value) {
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
  const width = image?.naturalWidth || 0;
  const height = image?.naturalHeight || 0;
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
  if (!image?.complete || !image.naturalWidth || !image.naturalHeight) {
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
  const needsTrimBounds =
    effectiveSourceFit.value === "trim-fit"
    || (effectiveSourceFit.value === "cover" && configuredTrimThreshold.value !== null);
  const requestId = ++trimBoundsRequestId;
  if (!needsTrimBounds) {
    sourceTrimBounds.value = null;
    return;
  }
  const threshold = activeTrimThreshold.value;
  if (hasCutout.value && !showCutout.value && previewRight.value) {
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
  sourceTrimBounds.value = computeTrimBoundsFromImage(rightImage.value, threshold);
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
  const srcImg = rightImage.value;
  const crop = activeCrop.value;
  const tgtW = targetNaturalSize.value.width;
  const tgtH = targetNaturalSize.value.height;
  const srcW = srcImg?.naturalWidth || 0;
  const srcH = srcImg?.naturalHeight || 0;
  if (!canvas || !srcImg?.complete || !crop || !tgtW || !tgtH || !srcW || !srcH) {
    return;
  }
  canvas.width = tgtW;
  canvas.height = tgtH;
  const context = canvas.getContext("2d");
  context.clearRect(0, 0, tgtW, tgtH);
  const smooth = isSmoothPreviewRendering();
  context.imageSmoothingEnabled = smooth;
  if (smooth) {
    context.imageSmoothingQuality = "high";
  }

  const flipX = cropFlipX.value;
  const orientedCropX = flipX ? srcW - (crop.x + crop.width) : crop.x;
  const orientedCropY = crop.y;
  const clipLeft = Math.max(0, orientedCropX);
  const clipTop = Math.max(0, orientedCropY);
  const clipRight = Math.min(srcW, orientedCropX + crop.width);
  const clipBottom = Math.min(srcH, orientedCropY + crop.height);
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
  orientedContext.drawImage(srcImg, 0, 0);

  let scaleX;
  let scaleY;
  let fittedLeft;
  let fittedTop;
  if (isAdventureFrame.value) {
    const scale = Math.min(tgtW / crop.width, tgtH / crop.height);
    scaleX = scale;
    scaleY = scale;
    fittedLeft = (tgtW - crop.width * scale) / 2;
    fittedTop = (tgtH - crop.height * scale) / 2;
  } else {
    scaleX = tgtW / crop.width;
    scaleY = tgtH / crop.height;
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

function selectSourceFit(fit) {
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

function selectCutoutMode(mode) {
  if (props.pair) {
    emit("cutout-mode", mode);
  }
}

function handlePasteConfig() {
  stopCropDrag();
  manualEnteredByUser.value = false;
  draftDirty.value = false;
  emit("paste-config");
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
      rightContext.fillStyle = "#000000";
      if (border.top > 0) {
        rightContext.fillRect(rx, ry, rw, (border.top / tgtH) * rightRect.height);
      }
      if (border.bottom > 0) {
        const bh = (border.bottom / tgtH) * rightRect.height;
        rightContext.fillRect(rx, ry + rh - bh, rw, bh);
      }
      if (border.left > 0) {
        rightContext.fillRect(rx, ry, (border.left / tgtW) * rightRect.width, rh);
      }
      if (border.right > 0) {
        const bw = (border.right / tgtW) * rightRect.width;
        rightContext.fillRect(rx + rw - bw, ry, bw, rh);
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
      overlayCropOnTarget: Boolean(overlayCropOnTarget.value),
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
  ],
  () => {
    void nextTick(() => {
      syncTargetWellsWidth();
      clampPansToWells();
    });
  }
);

watch([mode, displayLeftFrame, displayRightFrame, savedFlipX, savedKeepBlackBorder, detectedTargetBlackBorder], () => {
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
    void nextTick(updateCropPreviewCanvas);
  },
  { immediate: true }
);

watch([showCropResultOverlay, activeCrop, cropFlipX, savedKeepBlackBorder, detectedTargetBlackBorder], () => {
  void nextTick(updateCropPreviewCanvas);
});

watch(overlayCropOnTarget, () => {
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
      zoom.value = Math.min(400, Math.max(25, Math.round(savedZoom)));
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
      if (typeof savedPrefs?.overlayCropOnTarget === "boolean") {
        overlayCropOnTarget.value = savedPrefs.overlayCropOnTarget;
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
    clampPansToWells();
  });
});

onBeforeUnmount(() => {
  wellResizeObserver?.disconnect();
  wellResizeObserver = null;
  stopPan();
  stopCropDrag();
  stopTargetSplitDrag();
});
</script>

<template>
  <div class="preview-content">
    <div class="panel-heading">
      <div>
        <strong>{{ t("compareHeading") }}</strong>
      </div>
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
          :class="{ 'is-active': previewRendering === 'pixelated' }"
          :aria-pressed="String(previewRendering === 'pixelated')"
          :title="t('renderingPixelatedTitle')"
          @click="setPreviewRendering('pixelated')"
        >
          {{ t("renderingPixelated") }}
        </button>
        <button
          type="button"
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
        :title="t('zoomTitle')"
      >
        <span>Zoom</span>
        <input
          v-model.number="zoom"
          type="range"
          min="25"
          max="400"
          step="25"
          :aria-label="t('zoomTitle')"
        >
        <output>{{ zoom }}%</output>
      </label>
      <button
        v-if="mode !== 'diff'"
        class="preview-position-reset preview-control-group"
        type="button"
        :title="t('resetPosTitle')"
        @click="resetPan"
      >
        <LocateFixed />
        {{ t("resetPos") }}
      </button>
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
          :disabled="option.value === 'manual' && !pair"
          :class="{ 'is-active': sourceFit === option.value }"
          :title="option.title"
          @click="selectSourceFit(option.value)"
        >
          {{ option.label }}
        </button>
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
      <button
        v-if="mode !== 'diff'"
        class="preview-position-reset preview-control-group"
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
      <div
        class="segmented preview-control-group"
        role="group"
        :aria-label="t('cutoutModeAria')"
      >
        <button
          v-for="option in visibleCutoutModes"
          :key="option.value"
          type="button"
          :disabled="!pair"
          :class="{ 'is-active': activeCutoutMode === option.value }"
          :title="option.title || option.label"
          @click="selectCutoutMode(option.value)"
        >
          {{ option.label }}
        </button>
      </div>
      <button
        class="preview-position-reset preview-control-group"
        type="button"
        :disabled="!pair"
        :title="t('copyConfigTitle')"
        @click="emit('copy-config')"
      >
        <Copy />
        {{ t("copyConfig") }}
      </button>
      <button
        class="preview-position-reset preview-control-group"
        type="button"
        :disabled="!pair || !copiedConfig"
        :title="pasteConfigButtonTitle"
        @click="handlePasteConfig"
      >
        <ClipboardPaste />
        {{ t("pasteConfig") }}
      </button>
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

    <div v-if="showCropToolbar" class="crop-editor-toolbar">
      <div class="crop-inputs-group">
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
        <label class="crop-check-field" :title="t('cropOverlayTargetTitle')">
          <input v-model="overlayCropOnTarget" type="checkbox">
          <span>{{ t("cropOverlayTarget") }}</span>
        </label>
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

    <div v-if="hasCutout || hasTargetHd" class="preview-image-toolbar">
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
              <canvas
                v-if="showCropResultOverlay"
                ref="cropOverlayCanvas"
                class="crop-target-overlay"
                aria-hidden="true"
              />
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
              ref="rightImage"
              class="source-preview-image source-fit-image"
              :class="{ 'is-flipped-x': savedFlipX }"
              :style="sourceFitImageStyle"
              :data-fit="effectiveSourceFit"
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
              :data-fit="effectiveSourceFit"
              alt=""
              draggable="false"
            >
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
              v-if="showCoverCrop && !showInteractiveCropBox"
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
