<script setup>
import { computed, nextTick, onBeforeUnmount, onMounted, reactive, ref, watch } from "vue";
import {
  Check,
  CheckSquare,
  Columns2,
  FolderInput,
  Image as ImageIcon,
  LayoutPanelLeft,
  Maximize2,
  Pause,
  Play,
  SkipBack,
  SkipForward,
  Sparkles,
  Square,
  X,
} from "@lucide/vue";
import { t } from "../../lib/i18n.js";
import {
  isSmoothPreviewRendering,
  previewCssImageRendering,
  previewRendering,
  setPreviewRendering,
} from "../../lib/previewRendering.js";
import { clamp01 } from "../../lib/format.js";
import {
  attachDualPaneSync,
  createDualPaneScrollbars,
} from "../../lib/dualPaneSync.js";
import {
  computeRefinePreviewTiles,
  hasFixedSeedValue,
  normalizedResourceFrameEdgeFeathers,
  normalizedResourceFrameRefines,
  normalizedResourceFrameSeeds,
  normalizedSingleEdgeFeather,
  normalizedSingleRefine,
} from "../../lib/refineContour.js";
import {
  VALID_DUPLICATE_PREVIEW_MODES,
  VALID_PREVIEW_MODES,
} from "../../lib/persistence.js";
import { apiGet, handleApiError, studioState } from "../../stores/studioStore.js";
import { isDynamicTabActive } from "../../stores/shellTabsStore.js";
import {
  artworkPersisted,
  artworkState,
  clearMultiPreviewSelection,
  finishFeatherDraftContour,
  finishRefineDraftContour,
  getAnyResource,
  MULTI_PREVIEW_ZOOM_MAX,
  MULTI_PREVIEW_ZOOM_MIN,
  MULTI_PREVIEW_ZOOM_STEP,
  normalizeMultiPreviewZoom,
  normalizePreviewZoom,
  openMoveResourcesModal,
  openProcessingModalForResources,
  PREVIEW_ZOOM_MAX,
  PREVIEW_ZOOM_MIN,
  PREVIEW_ZOOM_STEP,
  PREVIEW_ZOOM_WHEEL_LEVELS,
  previewImageUrl,
  registerArtworkPreviewBridge,
  runResourceCommand,
  selectAllMultiPreviewCards,
  selectedMultiPreviewResources,
  selectResourceRow,
  setMultiPreviewSelection,
  setMultiPreviewZoom,
  setPreviewSplitPercent,
  setPreviewZoom,
  syncRefineEditorContext,
} from "../../stores/artworkStore.js";
import StudioPanel from "../common/StudioPanel.vue";
import ContextMenu from "../common/ContextMenu.vue";

const emit = defineEmits(["layout-save", "view-state-save"]);

const stageRef = ref(null);
const multiStageRef = ref(null);
const busyRef = ref(null);

// Non-reactive internal image caches & tokens
const previewImageCache = new Map();
const previewImageInflight = new Map();
const thumbnailCache = new Map();
const thumbnailQueue = [];
const thumbnailVersion = ref(0);
let thumbnailObserver = null;
let thumbnailActive = 0;
let multiPreviewRevision = 0;

const multiDraggingIds = ref(new Set());
const multiMenu = reactive({
  open: false,
  x: 0,
  y: 0,
  items: [],
});
const marqueeBox = reactive({
  active: false,
  left: 0,
  top: 0,
  width: 0,
  height: 0,
});
let marqueeOrigin = null;

let previewRequest = 0;
let previewNavigation = 0;
let previewRenderToken = 0;
let previewPrefetchToken = 0;
let playbackToken = 0;
let playbackTimer = null;
let resizeObserver = null;

let lastProgrammaticScrollLeft = -1;
let lastProgrammaticScrollTop = -1;
let stageDrag = null;
let lastPreparedFrame = null;

const isPlayingOrPending = computed(() =>
  artworkState.preview.playing
  || (
    artworkState.preview.desiredPlaying
    && artworkState.preview.loading
    && !artworkState.preview.multiple
    && artworkState.preview.count > 1
  )
);

const playButtonLabel = computed(() =>
  isPlayingOrPending.value ? t("preview.pause") : t("preview.play")
);

const isMultiFrame = computed(() => Math.max(1, artworkState.preview.count) > 1);

const playbackDisabled = computed(
  () => artworkState.preview.multiple || !isMultiFrame.value
);

const sliderZoomValue = computed(() =>
  Math.min(
    PREVIEW_ZOOM_MAX,
    Math.max(PREVIEW_ZOOM_MIN, Math.round(Number(artworkState.preview.zoom) || 100))
  )
);

const isFitToWindow = computed(() => !artworkState.preview.zoomManual);

const showSplitControl = computed(
  () => !artworkState.preview.multiple && artworkState.preview.mode === "split"
);

const isDuplicatePreview = computed(() =>
  !artworkState.preview.multiple
  && Boolean(artworkState.preview.isDuplicate)
  && Boolean(artworkState.preview.conflictId)
);

const previewSubtle = computed(() => {
  void artworkState.filesVersion;
  if (artworkState.preview.multiple) {
    const count =
      artworkState.preview.multiCount || artworkState.selectedRowIds.size;
    return t("preview.multiSelectedName", { count });
  }
  if (!artworkState.preview.id) {
    return "";
  }
  const resource = getAnyResource(artworkState.preview.id);
  return (
    artworkState.preview.detail?.path
    || resource?.path
    || artworkState.preview.detail?.name
    || resource?.fileName
    || artworkState.preview.id
  );
});

function modeDisabled(mode) {
  if (artworkState.preview.multiple) {
    return true;
  }
  if (isDuplicatePreview.value) {
    return !["original", "conflict", "split", "side-by-side"].includes(mode);
  }
  if (["ai", "split", "side-by-side"].includes(mode)) {
    return !artworkState.preview.generatedAvailable;
  }
  return false;
}

function playbackIntervalMs() {
  return Math.max(20, Number(artworkState.preview.frameInterval || 120));
}

function directPreviewImage() {
  const stage = stageRef.value;
  if (!stage) return null;
  return [...stage.children].find((child) => child instanceof HTMLImageElement) || null;
}

function directPreviewCanvas() {
  const stage = stageRef.value;
  if (!stage) return null;
  return [...stage.children].find((child) => child instanceof HTMLCanvasElement) || null;
}

function directSplitView() {
  const stage = stageRef.value;
  if (!stage) return null;
  return [...stage.children].find((child) => child.classList.contains("split-view")) || null;
}

function directSideBySideView() {
  const stage = stageRef.value;
  if (!stage) return null;
  return [...stage.children].find((child) => child.classList.contains("side-by-side-view")) || null;
}

function previewStageAvailableSize() {
  const stage = stageRef.value;
  if (!stage) return { width: 100, height: 80 };
  const stageStyle = getComputedStyle(stage);
  const horizontalPadding =
    (Number.parseFloat(stageStyle.paddingLeft) || 0)
    + (Number.parseFloat(stageStyle.paddingRight) || 0);
  const verticalPadding =
    (Number.parseFloat(stageStyle.paddingTop) || 0)
    + (Number.parseFloat(stageStyle.paddingBottom) || 0);
  return {
    width: Math.max(100, stage.clientWidth - horizontalPadding - 2),
    height: Math.max(80, stage.clientHeight - verticalPadding - 2),
  };
}

function autoPreviewZoom(contentWidth, contentHeight, extraWidth = 0) {
  const stage = stageRef.value;
  if (
    !(contentWidth > 0)
    || !(contentHeight > 0)
    || !stage
    || stage.clientWidth <= 0
    || stage.clientHeight <= 0
  ) {
    return artworkState.preview.zoom || 100;
  }
  const available = previewStageAvailableSize();
  const availWidth = Math.max(1, available.width - extraWidth);
  const availHeight = Math.max(1, available.height);
  const fitScale = Math.min(availWidth / contentWidth, availHeight / contentHeight);
  const fitPercent = Math.floor(fitScale * 100);
  return normalizePreviewZoom(fitPercent, { allowBelowMin: true });
}

function updateAutoPreviewZoom() {
  if (
    artworkState.preview.multiple
    || artworkState.preview.zoomManual
    || !(artworkState.preview.width > 0)
    || !(artworkState.preview.height > 0)
  ) {
    return;
  }
  if (
    directSideBySideView()
    && artworkState.preview.panelWidth > 0
    && artworkState.preview.panelHeight > 0
  ) {
    setPreviewZoom(
      autoPreviewZoom(
        artworkState.preview.panelWidth * 2,
        artworkState.preview.panelHeight,
        2
      ),
      { allowBelowMin: true }
    );
    return;
  }
  setPreviewZoom(
    autoPreviewZoom(artworkState.preview.width, artworkState.preview.height),
    { allowBelowMin: true }
  );
}

function syncPreviewStageScroll() {
  const stage = stageRef.value;
  if (!stage) return;
  const maxLeft = Math.max(0, stage.scrollWidth - stage.clientWidth);
  const maxTop = Math.max(0, stage.scrollHeight - stage.clientHeight);
  const targetLeft = Math.round(maxLeft * clamp01(artworkState.preview.panX));
  const targetTop = Math.round(maxTop * clamp01(artworkState.preview.panY));
  if (stage.scrollLeft !== targetLeft) {
    lastProgrammaticScrollLeft = targetLeft;
    stage.scrollLeft = targetLeft;
  }
  if (stage.scrollTop !== targetTop) {
    lastProgrammaticScrollTop = targetTop;
    stage.scrollTop = targetTop;
  }
}

function updateSplitPositionDom() {
  const stage = stageRef.value;
  if (!stage) return;
  const percent = Math.min(100, Math.max(0, artworkState.preview.splitPercent));
  const base = stage.querySelector(".split-base");
  const overlay = stage.querySelector(".split-overlay");
  const divider = stage.querySelector(".split-divider");
  if (base) base.style.clipPath = `inset(0 ${100 - percent}% 0 0)`;
  if (overlay) overlay.style.clipPath = `inset(0 0 0 ${percent}%)`;
  if (divider) {
    divider.style.left = `${percent}%`;
    divider.setAttribute("aria-valuenow", percent.toFixed(0));
  }
}

function applyPreviewScale() {
  const stage = stageRef.value;
  if (!stage) return;
  const scale = artworkState.preview.zoom / 100;
  const scaledWidth = Math.max(1, Math.round(artworkState.preview.width * scale));
  const scaledHeight = Math.max(1, Math.round(artworkState.preview.height * scale));
  const sideBySideView = directSideBySideView();
  if (sideBySideView) {
    const panelWidth = Math.max(
      1,
      Math.round((artworkState.preview.panelWidth || artworkState.preview.width) * scale)
    );
    const panelHeight = Math.max(
      1,
      Math.round((artworkState.preview.panelHeight || artworkState.preview.height) * scale)
    );
    for (const surface of sideBySideView.querySelectorAll("canvas")) {
      surface.style.imageRendering = previewCssImageRendering();
    }
    const available = previewStageAvailableSize();
    sideBySideView._dualSync?.layout(
      available.width,
      available.height,
      panelWidth,
      panelHeight
    );
    return;
  }
  const splitView = directSplitView();
  if (splitView) {
    splitView.style.width = `${scaledWidth}px`;
    splitView.style.height = `${scaledHeight}px`;
    for (const surface of splitView.querySelectorAll("canvas, img")) {
      surface.style.width = `${scaledWidth}px`;
      surface.style.height = `${scaledHeight}px`;
      surface.style.imageRendering = previewCssImageRendering();
    }
    updateSplitPositionDom();
    syncPreviewStageScroll();
    renderRefineContourOverlay();
    return;
  }
  const canvas = directPreviewCanvas();
  if (canvas) {
    canvas.style.width = `${scaledWidth}px`;
    canvas.style.height = `${scaledHeight}px`;
    canvas.style.imageRendering = previewCssImageRendering();
    syncPreviewStageScroll();
    renderRefineContourOverlay();
    return;
  }
  const image = directPreviewImage();
  if (!image) {
    renderRefineContourOverlay();
    return;
  }
  image.style.width = `${scaledWidth}px`;
  image.style.height = `${scaledHeight}px`;
  image.style.imageRendering = previewCssImageRendering();
  syncPreviewStageScroll();
  renderRefineContourOverlay();
}

function replacePreviewContent(node) {
  const stage = stageRef.value;
  const busy = busyRef.value;
  if (!stage) return;
  if (busy && busy.parentElement !== stage) {
    stage.append(busy);
  }
  stage.querySelector(".empty-state")?.remove();
  stage.querySelector(".multi-preview-grid")?.remove();
  const old =
    directPreviewImage()
    || directPreviewCanvas()
    || directSplitView()
    || directSideBySideView();
  if (old) {
    old.replaceWith(node);
    return;
  }
  if (busy) {
    stage.insertBefore(node, busy);
  } else {
    stage.append(node);
  }
}

function decodePreviewImage(source, alt) {
  return new Promise((resolve, reject) => {
    const image = new Image();
    image.alt = alt;
    image.onload = () => {
      if (typeof image.decode === "function") {
        image.decode().then(() => resolve(image), () => resolve(image));
      } else {
        resolve(image);
      }
    };
    image.onerror = () => reject(new Error("Preview image failed to load."));
    image.src = source;
  });
}

function drawCanvasFrame(canvas, image, width, height) {
  if (canvas.width !== width) canvas.width = width;
  if (canvas.height !== height) canvas.height = height;
  const context = canvas.getContext("2d");
  if (!context) return;
  context.clearRect(0, 0, width, height);
  const smooth = isSmoothPreviewRendering();
  context.imageSmoothingEnabled = smooth;
  if (smooth) {
    context.imageSmoothingQuality = "high";
  }
  context.drawImage(image, 0, 0, width, height);
}

function drawCanvasContainedFrame(canvas, image, width, height) {
  if (canvas.width !== width) canvas.width = width;
  if (canvas.height !== height) canvas.height = height;
  const context = canvas.getContext("2d");
  if (!context) return;
  context.clearRect(0, 0, width, height);
  const srcWidth = Math.max(1, Number(image.naturalWidth || width));
  const srcHeight = Math.max(1, Number(image.naturalHeight || height));
  const smooth = isSmoothPreviewRendering();
  if (srcWidth === width && srcHeight === height) {
    context.imageSmoothingEnabled = smooth;
    if (smooth) {
      context.imageSmoothingQuality = "high";
    }
    context.drawImage(image, 0, 0, width, height);
    return;
  }
  const scale = Math.min(width / srcWidth, height / srcHeight);
  const drawWidth = Math.max(1, Math.round(srcWidth * scale));
  const drawHeight = Math.max(1, Math.round(srcHeight * scale));
  const drawX = Math.floor((width - drawWidth) / 2);
  const drawY = Math.floor((height - drawHeight) / 2);
  context.imageSmoothingEnabled = smooth;
  if (smooth) {
    context.imageSmoothingQuality = "high";
  }
  context.drawImage(image, drawX, drawY, drawWidth, drawHeight);
}

function ensureSplitView() {
  let view = directSplitView();
  if (view) return view;
  view = document.createElement("div");
  view.className = "split-view";
  const base = document.createElement("canvas");
  base.className = "split-base";
  const overlay = document.createElement("canvas");
  overlay.className = "split-overlay";
  const divider = document.createElement("span");
  divider.className = "split-divider";
  divider.tabIndex = 0;
  divider.setAttribute("role", "separator");
  divider.setAttribute("aria-label", t("preview.splitDividerAria"));
  divider.setAttribute("aria-orientation", "vertical");
  divider.setAttribute("aria-valuemin", "0");
  divider.setAttribute("aria-valuemax", "100");
  divider.title = t("preview.splitDividerTitle");
  let splitDragging = false;
  const updateFromPointer = (event) => {
    const rect = view.getBoundingClientRect();
    if (!rect.width) return;
    setPreviewSplitPercent(((event.clientX - rect.left) / rect.width) * 100);
    updateSplitPositionDom();
  };
  const finishSplitDrag = (event) => {
    if (!splitDragging) return;
    splitDragging = false;
    divider.classList.remove("dragging");
    document.body.classList.remove("split-resizing");
    if (divider.hasPointerCapture(event.pointerId)) {
      divider.releasePointerCapture(event.pointerId);
    }
  };
  divider.addEventListener("pointerdown", (event) => {
    if (event.button !== 0) return;
    event.preventDefault();
    event.stopPropagation();
    splitDragging = true;
    divider.classList.add("dragging");
    document.body.classList.add("split-resizing");
    divider.setPointerCapture(event.pointerId);
    updateFromPointer(event);
  });
  divider.addEventListener("pointermove", (event) => {
    if (!splitDragging) return;
    event.preventDefault();
    updateFromPointer(event);
  });
  divider.addEventListener("pointerup", finishSplitDrag);
  divider.addEventListener("pointercancel", finishSplitDrag);
  divider.addEventListener("keydown", (event) => {
    const step = event.shiftKey ? 10 : 2;
    let next = artworkState.preview.splitPercent;
    if (event.key === "ArrowLeft") next -= step;
    else if (event.key === "ArrowRight") next += step;
    else if (event.key === "Home") next = 0;
    else if (event.key === "End") next = 100;
    else return;
    event.preventDefault();
    setPreviewSplitPercent(next);
    updateSplitPositionDom();
  });
  const leftLabel = document.createElement("span");
  leftLabel.className = "compare-pane-label compare-pane-label-left";
  leftLabel.hidden = true;
  const rightLabel = document.createElement("span");
  rightLabel.className = "compare-pane-label compare-pane-label-right";
  rightLabel.hidden = true;
  view.append(base, overlay, divider, leftLabel, rightLabel);
  replacePreviewContent(view);
  return view;
}

function ensureSideBySideView() {
  let view = directSideBySideView();
  if (view) return view;
  view = document.createElement("div");
  view.className = "side-by-side-view";
  const stage = document.createElement("div");
  stage.className = "side-by-side-stage";
  const leftPane = document.createElement("div");
  leftPane.className = "side-by-side-pane side-by-side-pane-left";
  const left = document.createElement("canvas");
  left.className = "side-by-side-left";
  const leftLabel = document.createElement("span");
  leftLabel.className = "compare-pane-label compare-pane-label-left";
  leftLabel.hidden = true;
  leftPane.append(left, leftLabel);
  const divider = document.createElement("span");
  divider.className = "side-by-side-divider";
  divider.setAttribute("aria-hidden", "true");
  const rightPane = document.createElement("div");
  rightPane.className = "side-by-side-pane side-by-side-pane-right";
  const right = document.createElement("canvas");
  right.className = "side-by-side-right";
  const rightLabel = document.createElement("span");
  rightLabel.className = "compare-pane-label compare-pane-label-right";
  rightLabel.hidden = true;
  rightPane.append(right, rightLabel);
  stage.append(leftPane, divider, rightPane);
  const { scrollX, spacerX, scrollY, spacerY } = createDualPaneScrollbars();
  view.append(stage, scrollY, scrollX);
  view._dualSync = attachDualPaneSync({
    stage,
    leftPane,
    rightPane,
    leftSurface: left,
    rightSurface: right,
    divider,
    scrollX,
    spacerX,
    scrollY,
    spacerY,
    getPan: () => ({
      x: artworkState.preview.panX,
      y: artworkState.preview.panY,
    }),
    setPan: (x, y) => {
      artworkState.preview.panX = x;
      artworkState.preview.panY = y;
    },
  });
  replacePreviewContent(view);
  return view;
}

function updateComparePaneLabels(container, labels) {
  const leftEl = container?.querySelector(".compare-pane-label-left");
  const rightEl = container?.querySelector(".compare-pane-label-right");
  if (!leftEl || !rightEl) return;
  if (labels && (labels.left || labels.right)) {
    leftEl.textContent = labels.left || "";
    leftEl.title = labels.leftTitle || "";
    leftEl.hidden = !labels.left;
    rightEl.textContent = labels.right || "";
    rightEl.title = labels.rightTitle || "";
    rightEl.hidden = !labels.right;
  } else {
    leftEl.hidden = true;
    rightEl.hidden = true;
  }
}

function applyPreparedPreview(frame, renderToken) {
  const stage = stageRef.value;
  if (!stage || renderToken !== previewRenderToken) return;
  lastPreparedFrame = frame;
  const width = Math.max(1, Math.round(Number(frame.width || 1)));
  const height = Math.max(1, Math.round(Number(frame.height || 1)));
  artworkState.preview.width = width;
  artworkState.preview.height = height;
  const isSideBySide =
    frame.kind === "side-by-side" && Boolean(frame.left && frame.right);
  stage.classList.remove("multi-selection");
  stage.classList.toggle("is-side-by-side", isSideBySide);
  if (isSideBySide) {
    const panelWidth = Math.max(1, Math.round(Number(frame.panelWidth || 1)));
    const panelHeight = Math.max(1, Math.round(Number(frame.panelHeight || 1)));
    artworkState.preview.panelWidth = panelWidth;
    artworkState.preview.panelHeight = panelHeight;
    const view = ensureSideBySideView();
    const canvases = view.querySelectorAll("canvas");
    drawCanvasContainedFrame(canvases[0], frame.left, panelWidth, panelHeight);
    if (frame.containRight) {
      drawCanvasContainedFrame(canvases[1], frame.right, panelWidth, panelHeight);
    } else {
      drawCanvasFrame(canvases[1], frame.right, panelWidth, panelHeight);
    }
    updateComparePaneLabels(view, frame.compareLabels);
    updateAutoPreviewZoom();
    applyPreviewScale();
    return;
  }
  artworkState.preview.panelWidth = 0;
  artworkState.preview.panelHeight = 0;
  if (frame.kind === "split" && frame.left && frame.right) {
    const view = ensureSplitView();
    const canvases = view.querySelectorAll("canvas");
    if (frame.containBoth) {
      drawCanvasContainedFrame(canvases[0], frame.left, width, height);
      drawCanvasContainedFrame(canvases[1], frame.right, width, height);
    } else {
      drawCanvasFrame(canvases[0], frame.left, width, height);
      drawCanvasFrame(canvases[1], frame.right, width, height);
    }
    updateComparePaneLabels(view, frame.compareLabels);
    updateAutoPreviewZoom();
    applyPreviewScale();
    updateSplitPositionDom();
    return;
  }
  let canvas = directPreviewCanvas();
  if (!canvas) {
    canvas = document.createElement("canvas");
    canvas.className = "preview-canvas";
    replacePreviewContent(canvas);
  }
  drawCanvasFrame(canvas, frame.image, width, height);
  updateAutoPreviewZoom();
  applyPreviewScale();
}

function previewImageCacheKey(id, variant, frame, scale = 0, version = "") {
  const effectiveScale = variant === "scaled" ? Math.max(2, scale || 2) : 0;
  return [
    studioState.mod || "data",
    studioState.config || "Real-ESRGAN",
    id,
    version || "",
    variant,
    effectiveScale,
    frame,
  ].join("|");
}

function cachePreviewImage(key, image) {
  if (previewImageCache.has(key)) {
    previewImageCache.delete(key);
  }
  previewImageCache.set(key, image);
  while (previewImageCache.size > 360) {
    previewImageCache.delete(previewImageCache.keys().next().value);
  }
}

function fetchPreviewVariantImage(
  id,
  variant,
  frame,
  { scale = 0, version = "" } = {}
) {
  const key = previewImageCacheKey(id, variant, frame, scale, version);
  if (previewImageCache.has(key)) {
    const cached = previewImageCache.get(key);
    previewImageCache.delete(key);
    previewImageCache.set(key, cached);
    return Promise.resolve(cached);
  }
  if (previewImageInflight.has(key)) {
    return previewImageInflight.get(key);
  }
  const alt = variant === "ai"
    ? "AI preview"
    : variant === "scaled"
      ? "Scaled preview"
      : "Original preview";
  const url = previewImageUrl(id, variant, frame, scale, version);
  const promise = decodePreviewImage(url, alt)
    .then((image) => {
      cachePreviewImage(key, image);
      return image;
    })
    .finally(() => {
      previewImageInflight.delete(key);
    });
  previewImageInflight.set(key, promise);
  return promise;
}

async function fetchPreparedPreviewFrame(id, mode, frame) {
  const version = artworkState.preview.previewVersion || "";
  if (artworkState.preview.isDuplicate && artworkState.preview.conflictId) {
    const conflictId = artworkState.preview.conflictId;
    const dupFrame = Math.min(
      frame,
      Math.max(0, Number(artworkState.preview.selfFrameCount || 1) - 1)
    );
    const conflictFrame = Math.min(
      frame,
      Math.max(0, Number(artworkState.preview.conflictFrameCount || 1) - 1)
    );
    const effectiveMode = VALID_DUPLICATE_PREVIEW_MODES.has(mode)
      ? mode
      : "side-by-side";
    if (effectiveMode === "split" || effectiveMode === "side-by-side") {
      const [left, right] = await Promise.all([
        fetchPreviewVariantImage(id, "original", dupFrame, { version }),
        fetchPreviewVariantImage(conflictId, "original", conflictFrame),
      ]);
      const panelWidth = Math.max(1, left.naturalWidth || 1, right.naturalWidth || 1);
      const panelHeight = Math.max(1, left.naturalHeight || 1, right.naturalHeight || 1);
      const detail = artworkState.preview.detail;
      const compareLabels = {
        left: t("preview.duplicateCurrentLabel"),
        right: t("preview.duplicateConflictLabel"),
        leftTitle: detail?.path || "",
        rightTitle: detail?.conflictPath || "",
      };
      if (effectiveMode === "side-by-side") {
        return {
          kind: "side-by-side",
          left,
          right,
          containRight: true,
          compareLabels,
          panelWidth,
          panelHeight,
          width: panelWidth * 2 + 2,
          height: panelHeight,
        };
      }
      return {
        kind: "split",
        left,
        right,
        containBoth: true,
        compareLabels,
        width: panelWidth,
        height: panelHeight,
      };
    }
    const image = effectiveMode === "conflict"
      ? await fetchPreviewVariantImage(conflictId, "original", conflictFrame)
      : await fetchPreviewVariantImage(id, "original", dupFrame, { version });
    return {
      kind: "single",
      image,
      width: Math.max(1, image.naturalWidth || 1),
      height: Math.max(1, image.naturalHeight || 1),
    };
  }

  const scale = Math.max(2, Number(artworkState.preview.generatedFactor || 2));
  const hasGenerated = Boolean(artworkState.preview.generatedAvailable);
  const effectiveMode =
    !hasGenerated && ["ai", "split", "side-by-side"].includes(mode)
      ? "original"
      : mode;

  if (effectiveMode === "split" || effectiveMode === "side-by-side") {
    const [left, right] = await Promise.all([
      fetchPreviewVariantImage(id, "scaled", frame, { scale, version }),
      fetchPreviewVariantImage(id, "ai", frame, { version }),
    ]);
    const panelWidth = Math.max(1, right.naturalWidth || left.naturalWidth || 1);
    const panelHeight = Math.max(1, right.naturalHeight || left.naturalHeight || 1);
    if (effectiveMode === "side-by-side") {
      return {
        kind: "side-by-side",
        left,
        right,
        panelWidth,
        panelHeight,
        width: panelWidth * 2 + 2,
        height: panelHeight,
      };
    }
    return {
      kind: "split",
      left,
      right,
      width: panelWidth,
      height: panelHeight,
    };
  }

  const variant =
    effectiveMode === "ai"
      ? "ai"
      : effectiveMode === "scaled"
        ? "scaled"
        : "original";
  const image = await fetchPreviewVariantImage(id, variant, frame, {
    scale,
    version,
  });
  return {
    kind: "single",
    image,
    width: Math.max(1, image.naturalWidth || 1),
    height: Math.max(1, image.naturalHeight || 1),
  };
}

function scheduleAnimationPrefetch(id, mode, startFrame, count) {
  if (count <= 1) return;
  const token = ++previewPrefetchToken;
  const scale = Math.max(2, Number(artworkState.preview.generatedFactor || 2));
  const version = artworkState.preview.previewVersion || "";
  const queue = [];
  const maxAhead = Math.min(
    count - 1,
    artworkState.preview.playing ? count - 1 : 24
  );

  if (artworkState.preview.isDuplicate && artworkState.preview.conflictId) {
    const conflictId = artworkState.preview.conflictId;
    const selfCount = Math.max(1, Number(artworkState.preview.selfFrameCount || 1));
    const conflictCount = Math.max(1, Number(artworkState.preview.conflictFrameCount || 1));
    const needSelf = mode !== "conflict";
    const needConflict = mode !== "original";
    for (let offset = 1; offset <= maxAhead; offset += 1) {
      const targetFrame = (startFrame + offset) % count;
      if (needSelf) {
        const dupFrame = Math.min(targetFrame, selfCount - 1);
        const key = previewImageCacheKey(id, "original", dupFrame, 0, version);
        if (!previewImageCache.has(key) && !previewImageInflight.has(key)) {
          queue.push({ id, frame: dupFrame, variant: "original", scale: 0, version });
        }
      }
      if (needConflict) {
        const confFrame = Math.min(targetFrame, conflictCount - 1);
        const key = previewImageCacheKey(conflictId, "original", confFrame, 0, "");
        if (!previewImageCache.has(key) && !previewImageInflight.has(key)) {
          queue.push({ id: conflictId, frame: confFrame, variant: "original", scale: 0, version: "" });
        }
      }
    }
  } else {
    const hasGenerated = Boolean(artworkState.preview.generatedAvailable);
    const effectiveMode =
      !hasGenerated && ["ai", "split", "side-by-side"].includes(mode)
        ? "original"
        : mode;
    const variants =
      effectiveMode === "split" || effectiveMode === "side-by-side"
        ? ["ai", "scaled"]
        : effectiveMode === "ai"
          ? ["ai"]
          : effectiveMode === "scaled"
            ? ["scaled"]
            : ["original"];

    for (let offset = 1; offset <= maxAhead; offset += 1) {
      const targetFrame = (startFrame + offset) % count;
      for (const variant of variants) {
        const key = previewImageCacheKey(id, variant, targetFrame, scale, version);
        if (!previewImageCache.has(key) && !previewImageInflight.has(key)) {
          queue.push({ id, frame: targetFrame, variant, scale, version });
        }
      }
    }
  }
  if (!queue.length) return;

  let index = 0;
  const pump = async () => {
    while (index < queue.length) {
      if (
        token !== previewPrefetchToken
        || id !== artworkState.preview.id
        || mode !== artworkState.preview.mode
        || artworkState.preview.multiple
        || studioState.activeFixedTab !== "resources"
        || isDynamicTabActive()
      ) {
        return;
      }
      const task = queue[index++];
      try {
        await fetchPreviewVariantImage(task.id, task.variant, task.frame, {
          scale: task.scale,
          version: task.version,
        });
      } catch {
        return;
      }
    }
  };
  const workerCount = Math.min(4, queue.length);
  for (let worker = 0; worker < workerCount; worker += 1) {
    void pump();
  }
}

function pausePlaybackTimer() {
  playbackToken += 1;
  artworkState.preview.playing = false;
  clearTimeout(playbackTimer);
  playbackTimer = null;
}

function startPlayback() {
  if (
    artworkState.preview.multiple
    || !artworkState.preview.id
    || artworkState.preview.count <= 1
    || studioState.activeFixedTab !== "resources"
    || isDynamicTabActive()
  ) {
    return false;
  }
  artworkState.preview.desiredPlaying = true;
  artworkState.preview.playing = true;
  const token = ++playbackToken;
  clearTimeout(playbackTimer);
  playbackTimer = setTimeout(() => void playbackStep(token), playbackIntervalMs());
  scheduleAnimationPrefetch(
    artworkState.preview.id,
    artworkState.preview.mode,
    artworkState.preview.frame,
    artworkState.preview.count
  );
  return true;
}

function stopPlayback(resetFrame = false) {
  artworkState.preview.desiredPlaying = false;
  pausePlaybackTimer();
  if (resetFrame) {
    artworkState.preview.frame = 0;
    if (artworkState.preview.id) {
      void loadPreviewFrame(0);
    }
  }
}

async function playbackStep(token) {
  if (!artworkState.preview.playing || token !== playbackToken) {
    return;
  }
  const count = Math.max(1, artworkState.preview.count);
  if (count <= 1) {
    pausePlaybackTimer();
    return;
  }
  const next = (artworkState.preview.frame + 1) % count;
  const loaded = await loadPreviewFrame(next, { playback: true });
  if (!artworkState.preview.playing || token !== playbackToken) {
    return;
  }
  if (!loaded || artworkState.preview.count <= 1) {
    pausePlaybackTimer();
    return;
  }
  playbackTimer = setTimeout(
    () => void playbackStep(token),
    playbackIntervalMs()
  );
}

async function loadPreviewFrame(frame, { playback = false } = {}) {
  const id = artworkState.preview.id;
  const stage = stageRef.value;
  if (!id || !stage) return false;
  const count = Math.max(1, artworkState.preview.count);
  const normalized = ((frame % count) + count) % count;
  const mode = artworkState.preview.mode;
  const navigation = ++previewNavigation;
  artworkState.preview.frame = normalized;
  syncRefineEditorContext(false);
  if (!playback) {
    emit("view-state-save");
  }
  const hasVisiblePreview = Boolean(
    directPreviewCanvas()
    || directPreviewImage()
    || directSplitView()
    || directSideBySideView()
  );
  if (!playback && !hasVisiblePreview) {
    artworkState.preview.loading = true;
  }
  try {
    const prepared = await fetchPreparedPreviewFrame(id, mode, normalized);
    if (
      navigation !== previewNavigation
      || id !== artworkState.preview.id
      || mode !== artworkState.preview.mode
    ) {
      return false;
    }
    const renderToken = ++previewRenderToken;
    applyPreparedPreview(prepared, renderToken);
    if (count > 1 && (!playback || normalized % 8 === 0)) {
      scheduleAnimationPrefetch(id, mode, normalized, count);
    }
    return true;
  } catch (error) {
    if (navigation !== previewNavigation || id !== artworkState.preview.id) {
      return false;
    }
    if (
      !directPreviewCanvas()
      && !directPreviewImage()
      && !directSplitView()
      && !directSideBySideView()
    ) {
      stage.replaceChildren();
      const failure = document.createElement("div");
      failure.className = "empty-state";
      failure.textContent = error.message;
      stage.append(failure);
      if (busyRef.value) stage.append(busyRef.value);
    }
    return false;
  } finally {
    if (navigation === previewNavigation) {
      artworkState.preview.loading = false;
    }
  }
}

async function switchPreviewMode(mode) {
  if (modeDisabled(mode)) return;
  artworkState.preview.mode = mode;
  if (isDuplicatePreview.value) {
    artworkPersisted.preferredDuplicatePreviewMode = mode;
  } else {
    artworkPersisted.preferredPreviewMode = mode;
  }
  artworkState.preview.zoomManual = false;
  artworkState.preview.panX = 0.5;
  artworkState.preview.panY = 0.5;
  emit("layout-save");
  emit("view-state-save");
  const request = previewRequest;
  const id = artworkState.preview.id;
  ++previewNavigation;
  ++previewRenderToken;
  ++previewPrefetchToken;
  const shouldKeepPlaying =
    artworkState.preview.playing || artworkState.preview.desiredPlaying;
  const token = ++playbackToken;
  if (artworkState.preview.playing) {
    clearTimeout(playbackTimer);
    playbackTimer = null;
  }
  const loaded = await loadPreviewFrame(artworkState.preview.frame);
  if (
    request !== previewRequest
    || artworkState.preview.id !== id
    || token !== playbackToken
  ) {
    return;
  }
  if (
    loaded
    && !artworkState.preview.multiple
    && studioState.activeFixedTab === "resources"
    && !isDynamicTabActive()
    && shouldKeepPlaying
    && artworkState.preview.desiredPlaying
    && artworkState.preview.count > 1
  ) {
    startPlayback();
  } else if (
    artworkState.preview.playing
    && (!loaded || artworkState.preview.count <= 1)
  ) {
    pausePlaybackTimer();
  }
}

function cancelMultiPreviewLoading() {
  multiPreviewRevision += 1;
  thumbnailObserver?.disconnect();
  thumbnailObserver = null;
  thumbnailQueue.length = 0;
  multiMenu.open = false;
  multiDraggingIds.value = new Set();
  marqueeBox.active = false;
  marqueeOrigin = null;
}

function createThumbnailDataUrl(imageData) {
  if (!imageData) return Promise.resolve("");
  return new Promise((resolve) => {
    const image = new Image();
    image.onload = () => {
      const maxSide = Math.max(image.naturalWidth, image.naturalHeight);
      if (maxSide <= 384) {
        resolve(imageData);
        return;
      }
      const scale = 384 / maxSide;
      const canvas = document.createElement("canvas");
      canvas.width = Math.max(1, Math.round(image.naturalWidth * scale));
      canvas.height = Math.max(1, Math.round(image.naturalHeight * scale));
      const context = canvas.getContext("2d");
      if (!context) {
        resolve(imageData);
        return;
      }
      context.imageSmoothingEnabled = true;
      context.drawImage(image, 0, 0, canvas.width, canvas.height);
      resolve(canvas.toDataURL("image/png"));
    };
    image.onerror = () => resolve("");
    image.src = imageData;
  });
}

const MULTI_BASE_CARD_SIZE = 104;

const multiZoomPercent = computed(() =>
  normalizeMultiPreviewZoom(artworkState.preview.multiZoom)
);

const multiGridStyle = computed(() => ({
  "--multi-card-size": `${Math.max(
    48,
    Math.round((MULTI_BASE_CARD_SIZE * multiZoomPercent.value) / 100)
  )}px`,
}));

function onMultiZoomInput(event) {
  setMultiPreviewZoom(Number(event.target.value));
  emit("layout-save");
}

function resetMultiZoom() {
  setMultiPreviewZoom(100);
  emit("layout-save");
}

function onMultiStageWheel(event) {
  if (!event.ctrlKey && !event.metaKey) return;
  event.preventDefault();
  const delta = event.deltaY < 0 ? MULTI_PREVIEW_ZOOM_STEP : -MULTI_PREVIEW_ZOOM_STEP;
  setMultiPreviewZoom(multiZoomPercent.value + delta);
  emit("layout-save");
}

const multiSelectedCount = computed(
  () => artworkState.preview.multiSelectedIds.size
);

const multiMovableSelectedIds = computed(() =>
  selectedMultiPreviewResources()
    .filter((resource) => !resource.duplicate)
    .map((resource) => resource.id)
);

const multiHasMovableResources = computed(() =>
  (artworkState.preview.multiResources || []).some(
    (resource) => !resource.duplicate
  )
);

const marqueeStyle = computed(() => ({
  left: `${marqueeBox.left}px`,
  top: `${marqueeBox.top}px`,
  width: `${marqueeBox.width}px`,
  height: `${marqueeBox.height}px`,
}));

function multiThumbEntry(id) {
  void thumbnailVersion.value;
  if (!thumbnailCache.has(id)) {
    return { loading: true, unavailable: false, src: "" };
  }
  const cached = thumbnailCache.get(id);
  if (!cached) {
    return { loading: false, unavailable: true, src: "" };
  }
  return { loading: false, unavailable: false, src: cached };
}

function isMultiCardSelected(id) {
  return artworkState.preview.multiSelectedIds.has(id);
}

function toggleMultiCard(id) {
  const next = new Set(artworkState.preview.multiSelectedIds);
  if (next.has(id)) {
    next.delete(id);
  } else {
    next.add(id);
  }
  setMultiPreviewSelection(next, id);
  multiStageRef.value?.focus({ preventScroll: true });
}

function onMultiCardClick(event, resource) {
  const resources = artworkState.preview.multiResources || [];
  const ids = resources.map((item) => item.id);
  const targetIndex = ids.indexOf(resource.id);
  if (targetIndex < 0) return;

  if (event.shiftKey) {
    let anchorId = artworkState.preview.multiSelectionAnchorId;
    let anchorIndex = ids.indexOf(anchorId);
    if (anchorIndex < 0) {
      anchorId = resource.id;
      anchorIndex = targetIndex;
    }
    const start = Math.min(anchorIndex, targetIndex);
    const end = Math.max(anchorIndex, targetIndex);
    const rangeIds = ids.slice(start, end + 1);
    const next = event.ctrlKey || event.metaKey
      ? new Set([...artworkState.preview.multiSelectedIds, ...rangeIds])
      : new Set(rangeIds);
    setMultiPreviewSelection(next, anchorId);
  } else if (event.ctrlKey || event.metaKey) {
    const next = new Set(artworkState.preview.multiSelectedIds);
    if (next.has(resource.id)) {
      next.delete(resource.id);
    } else {
      next.add(resource.id);
    }
    setMultiPreviewSelection(next, resource.id);
  } else {
    setMultiPreviewSelection([resource.id], resource.id);
  }
  multiStageRef.value?.focus({ preventScroll: true });
}

function onMultiCardDblClick(event, resource) {
  if (event.target instanceof Element && event.target.closest(".multi-preview-check")) {
    return;
  }
  selectResourceRow(resource.id);
}

function createDragCountBadge(count, thumbSrc) {
  const badge = document.createElement("div");
  badge.className = "drag-count-badge";
  if (thumbSrc) {
    const img = document.createElement("img");
    img.src = thumbSrc;
    img.alt = "";
    img.className = "drag-count-badge-thumb";
    badge.append(img);
  }
  const label = document.createElement("span");
  label.textContent = count > 1
    ? t("preview.multiDragBadgeMulti", { count })
    : t("preview.multiDragBadgeSingle");
  badge.append(label);
  document.body.append(badge);
  return badge;
}

function onMultiCardDragStart(event, resource) {
  if (resource.duplicate) {
    event.preventDefault();
    return;
  }
  let ids;
  if (artworkState.preview.multiSelectedIds.has(resource.id)) {
    ids = multiMovableSelectedIds.value;
  } else {
    setMultiPreviewSelection([resource.id], resource.id);
    ids = [resource.id];
  }
  if (!ids.length) {
    event.preventDefault();
    return;
  }
  event.dataTransfer.effectAllowed = "move";
  event.dataTransfer.setData("application/x-aihd-resources", JSON.stringify(ids));
  multiDraggingIds.value = new Set(ids);

  const badge = createDragCountBadge(
    ids.length,
    thumbnailCache.get(resource.id) || ""
  );
  event.dataTransfer.setDragImage(badge, 18, 18);
  requestAnimationFrame(() => badge.remove());
}

function onMultiCardDragEnd() {
  multiDraggingIds.value = new Set();
}

function openMultiCardMenu(event, resource) {
  if (!artworkState.preview.multiSelectedIds.has(resource.id)) {
    setMultiPreviewSelection([resource.id], resource.id);
  }
  const selected = selectedMultiPreviewResources();
  const movable = selected.filter((item) => !item.duplicate);
  const items = [];

  if (movable.length > 0) {
    items.push({
      key: "move-to-category",
      label: movable.length > 1
        ? t("files.menuMoveToCategoryMulti", { count: movable.length })
        : t("files.menuMoveToCategory"),
      action: () => openMoveResourcesModal(movable.map((item) => item.id)),
    });
  }
  items.push(
    {
      key: "open-single",
      label: t("preview.multiMenuSinglePreview"),
      action: () => selectResourceRow(resource.id),
    },
    { type: "separator", key: "sep-sel" },
    {
      key: "select-all",
      label: t("preview.multiSelectAll"),
      action: () => selectAllMultiPreviewCards(),
    },
    {
      key: "clear-sel",
      label: t("preview.multiClearSelection"),
      disabled: selected.length === 0,
      action: () => clearMultiPreviewSelection(),
    }
  );

  if (movable.length > 0) {
    const allAnimation = movable.every((item) => Boolean(item.animation));
    const allImage = movable.every((item) => !item.animation);
    items.push(
      { type: "separator", key: "sep-type" },
      { type: "label", key: "lbl-type", label: t("files.menuResourceType") },
      {
        key: "set-animation",
        label: t("files.menuSetAnimation"),
        active: allAnimation,
        action: () =>
          runResourceCommand(resource.id, "set-animation", { targets: movable })
            .catch(handleApiError),
      },
      {
        key: "set-image",
        label: t("files.menuSetImage"),
        active: allImage,
        action: () =>
          runResourceCommand(resource.id, "set-image", { targets: movable })
            .catch(handleApiError),
      },
      {
        key: "set-seed",
        label: t("files.menuSetSeed"),
        action: () =>
          runResourceCommand(resource.id, "set-seed", { targets: movable })
            .catch(handleApiError),
      },
      {
        key: "set-processing",
        label: movable.length > 1
          ? t("processing.menuResourcesBatch", { count: movable.length })
          : (resource.processing
            ? t("processing.menuResourceActive")
            : t("processing.menuResource")),
        action: () => openProcessingModalForResources(movable),
      },
      { type: "separator", key: "sep-del" },
      {
        key: "delete-generated",
        label: t("files.menuDeleteGenerated"),
        danger: true,
        disabled: !movable.some((item) => item.hasGeneratedFiles),
        action: () =>
          runResourceCommand(resource.id, "delete-generated", { targets: movable })
            .catch(handleApiError),
      }
    );
  }

  multiMenu.x = event.clientX;
  multiMenu.y = event.clientY;
  multiMenu.items = items;
  multiMenu.open = true;
}

function onMultiStagePointerDown(event) {
  const stage = multiStageRef.value;
  if (!stage || event.button !== 0) return;
  if (event.target instanceof Element && event.target.closest(".multi-preview-card")) {
    return;
  }
  const rect = stage.getBoundingClientRect();
  if (
    event.clientX - rect.left >= stage.clientWidth
    || event.clientY - rect.top >= stage.clientHeight
  ) {
    return;
  }
  marqueeOrigin = {
    pointerId: event.pointerId,
    startX: event.clientX - rect.left + stage.scrollLeft,
    startY: event.clientY - rect.top + stage.scrollTop,
    additive: Boolean(event.ctrlKey || event.metaKey),
    baseIds: new Set(artworkState.preview.multiSelectedIds),
    moved: false,
  };
  stage.setPointerCapture(event.pointerId);
  stage.focus({ preventScroll: true });
}

function updateMarqueeSelection(stage, left, top, right, bottom) {
  const stageRect = stage.getBoundingClientRect();
  const boxLeft = stageRect.left + left - stage.scrollLeft;
  const boxTop = stageRect.top + top - stage.scrollTop;
  const boxRight = stageRect.left + right - stage.scrollLeft;
  const boxBottom = stageRect.top + bottom - stage.scrollTop;

  const hitIds = [];
  for (const card of stage.querySelectorAll(".multi-preview-card[data-resource-id]")) {
    const r = card.getBoundingClientRect();
    const intersects =
      r.right >= boxLeft
      && r.left <= boxRight
      && r.bottom >= boxTop
      && r.top <= boxBottom;
    if (intersects && card.dataset.resourceId) {
      hitIds.push(card.dataset.resourceId);
    }
  }
  if (marqueeOrigin?.additive) {
    const next = new Set(marqueeOrigin.baseIds);
    for (const id of hitIds) {
      if (marqueeOrigin.baseIds.has(id)) {
        next.delete(id);
      } else {
        next.add(id);
      }
    }
    setMultiPreviewSelection(next, hitIds[hitIds.length - 1] || "");
  } else {
    setMultiPreviewSelection(hitIds, hitIds[hitIds.length - 1] || "");
  }
}

function onMultiStagePointerMove(event) {
  const stage = multiStageRef.value;
  if (!stage || !marqueeOrigin || marqueeOrigin.pointerId !== event.pointerId) {
    return;
  }
  const rect = stage.getBoundingClientRect();
  const curX = Math.max(
    0,
    Math.min(stage.scrollWidth, event.clientX - rect.left + stage.scrollLeft)
  );
  const curY = Math.max(
    0,
    Math.min(stage.scrollHeight, event.clientY - rect.top + stage.scrollTop)
  );
  if (!marqueeOrigin.moved) {
    if (Math.hypot(curX - marqueeOrigin.startX, curY - marqueeOrigin.startY) < 4) {
      return;
    }
    marqueeOrigin.moved = true;
  }
  const left = Math.min(marqueeOrigin.startX, curX);
  const top = Math.min(marqueeOrigin.startY, curY);
  const right = Math.max(marqueeOrigin.startX, curX);
  const bottom = Math.max(marqueeOrigin.startY, curY);
  marqueeBox.active = true;
  marqueeBox.left = left;
  marqueeBox.top = top;
  marqueeBox.width = right - left;
  marqueeBox.height = bottom - top;
  updateMarqueeSelection(stage, left, top, right, bottom);
}

function onMultiStagePointerUp(event) {
  const stage = multiStageRef.value;
  if (!marqueeOrigin || marqueeOrigin.pointerId !== event.pointerId) return;
  const origin = marqueeOrigin;
  marqueeOrigin = null;
  marqueeBox.active = false;
  if (stage?.hasPointerCapture?.(event.pointerId)) {
    stage.releasePointerCapture(event.pointerId);
  }
  if (!origin.moved && !origin.additive) {
    clearMultiPreviewSelection();
  }
}

function onMultiStageKeyDown(event) {
  const ctrl = event.ctrlKey || event.metaKey;
  if (ctrl && event.key.toLowerCase() === "a") {
    event.preventDefault();
    selectAllMultiPreviewCards();
    return;
  }
  if (event.key === "Escape" && artworkState.preview.multiSelectedIds.size > 0) {
    event.preventDefault();
    clearMultiPreviewSelection();
  }
}

function pumpThumbnailQueue() {
  while (thumbnailActive < 1 && thumbnailQueue.length) {
    const task = thumbnailQueue.shift();
    if (task.revision !== multiPreviewRevision) continue;
    thumbnailActive += 1;
    void (async () => {
      try {
        if (!thumbnailCache.has(task.resource.id)) {
          const detail = await apiGet(
            `resources/${encodeURIComponent(task.resource.id)}`
          );
          const preview = await createThumbnailDataUrl(detail.preview || "");
          thumbnailCache.set(task.resource.id, preview);
          if (thumbnailCache.size > 400) {
            thumbnailCache.delete(thumbnailCache.keys().next().value);
          }
          thumbnailVersion.value += 1;
        }
      } catch {
        if (!thumbnailCache.has(task.resource.id)) {
          thumbnailCache.set(task.resource.id, "");
          thumbnailVersion.value += 1;
        }
      } finally {
        thumbnailActive = Math.max(0, thumbnailActive - 1);
        pumpThumbnailQueue();
      }
    })();
  }
}

function queueThumbnailLoad(resource, revision) {
  thumbnailQueue.push({ resource, revision });
  pumpThumbnailQueue();
}

function renderMultiResourcePreview(resources) {
  lastPreparedFrame = null;
  cancelMultiPreviewLoading();
  artworkState.preview.loading = false;
  pausePlaybackTimer();
  ++previewRequest;
  ++previewNavigation;
  ++previewRenderToken;
  ++previewPrefetchToken;
  previewImageInflight.clear();

  const validIds = new Set(resources.map((item) => item.id));
  const retainedSelected = new Set(
    [...artworkState.preview.multiSelectedIds].filter((id) => validIds.has(id))
  );
  artworkState.preview.multiSelectedIds = retainedSelected;
  if (!validIds.has(artworkState.preview.multiSelectionAnchorId)) {
    artworkState.preview.multiSelectionAnchorId = [...retainedSelected][0] || "";
  }

  artworkState.preview.multiple = true;
  artworkState.preview.id = "";
  artworkState.preview.frame = 0;
  artworkState.preview.count = 1;
  artworkState.preview.detail = null;
  artworkState.preview.error = "";
  artworkState.preview.multiCount = resources.length;
  artworkState.preview.multiResources = resources;
  multiDraggingIds.value = new Set();

  const revision = multiPreviewRevision;
  void nextTick(() => {
    if (revision !== multiPreviewRevision || !artworkState.preview.multiple) {
      return;
    }
    const stage = multiStageRef.value;
    if (!stage) return;
    const byId = new Map(resources.map((item) => [item.id, item]));
    const uncached = [];
    for (const card of stage.querySelectorAll(".multi-preview-card[data-resource-id]")) {
      const id = card.dataset.resourceId;
      if (!id || thumbnailCache.has(id)) continue;
      const resource = byId.get(id);
      if (resource) {
        uncached.push({ card, resource });
      }
    }
    if (!uncached.length) return;
    if ("IntersectionObserver" in window) {
      const cardMap = new Map(uncached.map((entry) => [entry.card, entry.resource]));
      const observer = new IntersectionObserver(
        (entries) => {
          for (const entry of entries) {
            if (!entry.isIntersecting) continue;
            observer.unobserve(entry.target);
            const resource = cardMap.get(entry.target);
            if (resource) {
              queueThumbnailLoad(resource, revision);
            }
          }
        },
        { root: stage, rootMargin: "120px" }
      );
      thumbnailObserver = observer;
      for (const entry of uncached) {
        observer.observe(entry.card);
      }
    } else {
      for (const entry of uncached) {
        queueThumbnailLoad(entry.resource, revision);
      }
    }
  });
}

function clearPreview() {
  const stage = stageRef.value;
  lastPreparedFrame = null;
  cancelMultiPreviewLoading();
  artworkState.preview.loading = false;
  artworkState.preview.detail = null;
  artworkState.preview.error = "";
  artworkState.preview.multiCount = 0;
  pausePlaybackTimer();
  ++previewRequest;
  ++previewNavigation;
  ++previewRenderToken;
  ++previewPrefetchToken;
  previewImageInflight.clear();
  previewImageCache.clear();
  artworkState.preview.multiple = false;
  artworkState.preview.id = "";
  artworkState.preview.frame = 0;
  artworkState.preview.count = 1;
  artworkState.preview.generatedAvailable = false;
  artworkState.preview.isDuplicate = false;
  artworkState.preview.conflictId = "";
  artworkState.preview.selfFrameCount = 1;
  artworkState.preview.conflictFrameCount = 1;
  artworkState.preview.previewVersion = "";
  artworkState.preview.zoomManual = false;
  artworkState.preview.panX = 0.5;
  artworkState.preview.panY = 0.5;
  artworkState.preview.width = 0;
  artworkState.preview.height = 0;
  artworkState.preview.panelWidth = 0;
  artworkState.preview.panelHeight = 0;
  if (stage) {
    stage.classList.remove("multi-selection", "is-side-by-side");
    stage.replaceChildren();
    const empty = document.createElement("div");
    empty.className = "empty-state";
    empty.textContent = t("preview.empty");
    stage.append(empty);
    if (busyRef.value) stage.append(busyRef.value);
  }
}

async function loadPreview(id, { frame = null } = {}) {
  const stage = stageRef.value;
  if (!id || !stage) return;
  cancelMultiPreviewLoading();
  const request = ++previewRequest;
  ++previewNavigation;
  ++previewRenderToken;
  ++previewPrefetchToken;
  const explicitFrame = Number.isInteger(frame) && frame >= 0 ? frame : null;
  const restoredPreview =
    explicitFrame === null
    && artworkPersisted.pendingPreview
    && artworkPersisted.pendingPreview.id === id
      ? artworkPersisted.pendingPreview
      : null;
  if (explicitFrame !== null || restoredPreview) {
    artworkPersisted.pendingPreview = null;
  }
  const resource = getAnyResource(id);
  artworkState.preview.multiple = false;
  artworkState.preview.id = id;
  artworkState.preview.detail = null;
  artworkState.preview.error = "";
  artworkState.preview.frame = explicitFrame !== null
    ? explicitFrame
    : restoredPreview
      ? restoredPreview.frame
      : 0;
  artworkState.preview.count = Math.max(1, Number(resource?.frameCount || 1));
  artworkState.preview.loading = true;
  artworkState.preview.zoomManual = Boolean(restoredPreview?.zoomManual);
  if (artworkState.preview.zoomManual && restoredPreview?.zoom !== null) {
    setPreviewZoom(restoredPreview.zoom);
  }
  artworkState.preview.panX =
    restoredPreview?.panX !== null && restoredPreview?.panX !== undefined
      ? clamp01(restoredPreview.panX)
      : 0.5;
  artworkState.preview.panY =
    restoredPreview?.panY !== null && restoredPreview?.panY !== undefined
      ? clamp01(restoredPreview.panY)
      : 0.5;
  pausePlaybackTimer();
  stage.classList.remove("multi-selection", "is-side-by-side");
  const loading = document.createElement("div");
  loading.className = "empty-state";
  loading.textContent = t("preview.loading");
  replacePreviewContent(loading);

  try {
    const detail = await apiGet(`resources/${encodeURIComponent(id)}`);
    if (request !== previewRequest || artworkState.preview.id !== id) return;
    artworkState.preview.count = Math.max(1, Number(detail.frameCount || 1));
    if (typeof detail.defaultSeed === "number") {
      artworkState.defaultSeed = detail.defaultSeed;
    }
    if (typeof detail.defaultRefineSeed === "number") {
      artworkState.defaultRefineSeed = detail.defaultRefineSeed;
    }
    if (resource) {
      resource.seed = hasFixedSeedValue(detail.seed) ? detail.seed : null;
      resource.frameSeeds = normalizedResourceFrameSeeds(detail);
      resource.refine = normalizedSingleRefine(
        detail.refine,
        artworkState.defaultRefineSeed
      );
      resource.frameRefines = normalizedResourceFrameRefines(
        detail,
        artworkState.defaultRefineSeed
      );
      resource.edgeFeather = normalizedSingleEdgeFeather(detail.edgeFeather);
      resource.frameEdgeFeathers = normalizedResourceFrameEdgeFeathers(detail);
      resource.sourcePath = detail.sourcePath || resource.sourcePath || "";
      resource.sourceEntry = detail.sourceEntry || resource.sourceEntry || "";
      resource.reference = detail.reference || resource.reference || "";
      if (resource.duplicate && typeof detail.diffLevel === "string" && detail.diffLevel) {
        resource.diffLevel = detail.diffLevel;
      }
      resource.generatedUpdatedAt =
        typeof detail.generatedUpdatedAt === "number" && detail.generatedUpdatedAt > 0
          ? detail.generatedUpdatedAt
          : null;
      artworkState.filesVersion += 1;
    }
    artworkState.preview.generatedAvailable = Boolean(detail.generated);
    artworkState.preview.generatedFactor = Number(detail.generatedFactor || 2);
    artworkState.preview.isDuplicate = Boolean(detail.duplicate);
    artworkState.preview.conflictId = String(detail.conflictResourceId || "");
    artworkState.preview.selfFrameCount = Math.max(1, Number(detail.frameCount || 1));
    artworkState.preview.conflictFrameCount = detail.duplicate
      ? Math.max(1, Number(detail.conflictFrameCount || detail.frameCount || 1))
      : 1;
    artworkState.preview.sourceWidth = Math.max(0, Number(detail.width || 0));
    artworkState.preview.sourceHeight = Math.max(0, Number(detail.height || 0));
    artworkState.preview.previewVersion = String(detail.previewVersion || "");
    if (artworkState.preview.isDuplicate && artworkState.preview.conflictId) {
      artworkState.preview.count = Math.max(
        artworkState.preview.selfFrameCount,
        artworkState.preview.conflictFrameCount
      );
      artworkState.preview.mode = VALID_DUPLICATE_PREVIEW_MODES.has(
        artworkPersisted.preferredDuplicatePreviewMode
      )
        ? artworkPersisted.preferredDuplicatePreviewMode
        : "side-by-side";
    } else {
      if (artworkState.preview.mode === "conflict") {
        artworkState.preview.mode = "original";
      }
      if (
        artworkState.preview.generatedAvailable
        && VALID_PREVIEW_MODES.has(artworkPersisted.preferredPreviewMode)
      ) {
        artworkState.preview.mode = artworkPersisted.preferredPreviewMode;
      }
      if (
        !artworkState.preview.generatedAvailable
        && ["ai", "split", "side-by-side"].includes(artworkState.preview.mode)
      ) {
        artworkState.preview.mode = "original";
      }
    }
    artworkState.preview.detail = detail;
    syncRefineEditorContext(true);

    if (detail.preview) {
      const originalKey = previewImageCacheKey(
        id,
        "original",
        0,
        0,
        artworkState.preview.previewVersion
      );
      if (!previewImageCache.has(originalKey)) {
        try {
          const firstImage = await decodePreviewImage(
            detail.preview,
            "Original preview"
          );
          cachePreviewImage(originalKey, firstImage);
        } catch {
          // Fallback to binary endpoint
        }
      }
    }

    const requestedFrame = explicitFrame !== null
      ? explicitFrame
      : restoredPreview
        ? restoredPreview.frame
        : 0;
    const initialFrame = Math.min(
      Math.max(0, requestedFrame),
      Math.max(0, artworkState.preview.count - 1)
    );
    const loaded = await loadPreviewFrame(initialFrame);
    if (request !== previewRequest || artworkState.preview.id !== id) return;
    artworkState.preview.loading = false;
    if (
      loaded
      && !artworkState.preview.multiple
      && studioState.activeFixedTab === "resources"
      && !isDynamicTabActive()
      && artworkState.preview.desiredPlaying
      && artworkState.preview.count > 1
    ) {
      startPlayback();
    }
  } catch (error) {
    if (request === previewRequest && artworkState.preview.id === id) {
      artworkState.preview.loading = false;
      artworkState.preview.error = error.message;
      stage.replaceChildren();
      const failure = document.createElement("div");
      failure.className = "empty-state";
      failure.textContent = error.message;
      stage.append(failure);
      if (busyRef.value) stage.append(busyRef.value);
    }
  } finally {
    if (request === previewRequest && artworkState.preview.id === id) {
      artworkState.preview.loading = false;
    }
  }
}

// Refine Contour SVG Overlay
function refinePreviewSurfaceTarget() {
  const stage = stageRef.value;
  if (!stage || artworkState.preview.multiple || directSideBySideView()) {
    return null;
  }
  const splitView = directSplitView();
  if (splitView) {
    return { host: splitView, surface: splitView, relativeToHost: true };
  }
  const canvas = directPreviewCanvas();
  if (canvas) {
    return { host: stage, surface: canvas, relativeToHost: false };
  }
  const img = directPreviewImage();
  if (img) {
    return { host: stage, surface: img, relativeToHost: false };
  }
  return null;
}

function clientPointToSource1x(svg, clientX, clientY) {
  const rect = svg.getBoundingClientRect();
  const srcW = artworkState.preview.sourceWidth;
  const srcH = artworkState.preview.sourceHeight;
  if (!rect.width || !rect.height || !srcW || !srcH) return null;
  const x = Math.max(0, Math.min(srcW, ((clientX - rect.left) / rect.width) * srcW));
  const y = Math.max(0, Math.min(srcH, ((clientY - rect.top) / rect.height) * srcH));
  return [Math.round(x * 4) / 4, Math.round(y * 4) / 4];
}

function renderSingleContourOverlay(
  stage,
  target,
  ed,
  {
    overlayClass,
    includeClass,
    excludeClass,
    draftClass,
    vertexClass,
    finishDraft,
    showTiles = false,
  }
) {
  const existing = stage.querySelector(`.${overlayClass}`);
  const srcW = artworkState.preview.sourceWidth;
  const srcH = artworkState.preview.sourceHeight;
  const shouldShow =
    !artworkState.preview.multiple
    && srcW > 0
    && srcH > 0
    && (ed.editing || (ed.visible && (ed.contours.length > 0 || showTiles)));
  if (!shouldShow || !target) {
    existing?.remove();
    return;
  }

  const SVG_NS = "http://www.w3.org/2000/svg";
  let svg = existing;
  if (!svg || svg.parentElement !== target.host) {
    svg?.remove();
    svg = document.createElementNS(SVG_NS, "svg");
    svg.classList.add(overlayClass);
    target.host.append(svg);

    svg.addEventListener("contextmenu", (event) => {
      if (!ed.editing) return;
      event.preventDefault();
      event.stopPropagation();
      if (ed.draftPoints.length > 0) {
        ed.draftPoints.pop();
        renderRefineContourOverlay();
      }
    });

    svg.addEventListener("dblclick", (event) => {
      if (!ed.editing) return;
      event.preventDefault();
      event.stopPropagation();
      finishDraft();
    });

    svg.addEventListener("pointerdown", (event) => {
      if (!ed.editing || event.button !== 0) return;
      event.stopPropagation();
      const targetEl = event.target;
      if (targetEl?.dataset?.vertexContour !== undefined) {
        const ci = Number(targetEl.dataset.vertexContour);
        const pi = Number(targetEl.dataset.vertexPoint);
        ed.selectedIndex = ci;
        ed.dragging = {
          contourIndex: ci,
          pointIndex: pi,
          pointerId: event.pointerId,
        };
        svg.setPointerCapture(event.pointerId);
        renderRefineContourOverlay();
        return;
      }
      if (targetEl?.dataset?.draftStart === "1" && ed.draftPoints.length >= 3) {
        finishDraft();
        return;
      }
      if (
        targetEl?.dataset?.contourIndex !== undefined
        && ed.draftPoints.length === 0
      ) {
        const ci = Number(targetEl.dataset.contourIndex);
        if (ed.selectedIndex !== ci) {
          ed.selectedIndex = ci;
          renderRefineContourOverlay();
          return;
        }
      }
      const pt = clientPointToSource1x(svg, event.clientX, event.clientY);
      if (!pt) return;
      ed.draftPoints.push(pt);
      renderRefineContourOverlay();
    });

    svg.addEventListener("pointermove", (event) => {
      const drag = ed.dragging;
      if (!drag || drag.pointerId !== event.pointerId) return;
      event.stopPropagation();
      const pt = clientPointToSource1x(svg, event.clientX, event.clientY);
      const contour = ed.contours[drag.contourIndex];
      if (pt && contour && contour.points[drag.pointIndex]) {
        contour.points[drag.pointIndex] = pt;
        renderRefineContourOverlay();
      }
    });

    const endDrag = (event) => {
      if (ed.dragging?.pointerId === event.pointerId) {
        ed.dragging = null;
      }
    };
    svg.addEventListener("pointerup", endDrag);
    svg.addEventListener("pointercancel", endDrag);
  }

  svg.classList.toggle("is-editing", ed.editing);
  svg.setAttribute("viewBox", `0 0 ${srcW} ${srcH}`);
  svg.setAttribute("preserveAspectRatio", "none");
  if (target.relativeToHost) {
    svg.style.left = "0px";
    svg.style.top = "0px";
    svg.style.width = "100%";
    svg.style.height = "100%";
  } else {
    svg.style.left = `${target.surface.offsetLeft}px`;
    svg.style.top = `${target.surface.offsetTop}px`;
    svg.style.width = `${target.surface.offsetWidth}px`;
    svg.style.height = `${target.surface.offsetHeight}px`;
  }

  svg.replaceChildren();
  const displayScaleX = (target.surface.offsetWidth || srcW) / srcW;
  const vertexR = Math.max(1.5, 4.5 / Math.max(0.15, displayScaleX));

  if (showTiles) {
    const { tiles } = computeRefinePreviewTiles({
      sourceWidth: srcW,
      sourceHeight: srcH,
      generatedFactor: artworkState.preview.generatedFactor,
      resolution: ed.form.resolution,
      tiled: ed.form.tiled,
      tileOverlap: ed.form.tileOverlap,
      contextPadding: ed.form.contextPadding,
      contours: ed.contours,
    });
    for (const [x0, y0, x1, y1] of tiles) {
      const rect = document.createElementNS(SVG_NS, "rect");
      rect.setAttribute("x", String(x0));
      rect.setAttribute("y", String(y0));
      rect.setAttribute("width", String(Math.max(0, x1 - x0)));
      rect.setAttribute("height", String(Math.max(0, y1 - y0)));
      rect.setAttribute("class", "refine-tile-preview");
      svg.append(rect);
    }
  }

  ed.contours.forEach((contour, ci) => {
    const poly = document.createElementNS(SVG_NS, "polygon");
    poly.setAttribute(
      "points",
      contour.points.map(([x, y]) => `${x},${y}`).join(" ")
    );
    poly.setAttribute(
      "class",
      `${contour.include ? includeClass : excludeClass}${
        ci === ed.selectedIndex ? " is-selected" : ""
      }`
    );
    poly.dataset.contourIndex = String(ci);
    svg.append(poly);

    if (ed.editing) {
      contour.points.forEach(([x, y], pi) => {
        const handle = document.createElementNS(SVG_NS, "circle");
        handle.setAttribute("cx", String(x));
        handle.setAttribute("cy", String(y));
        handle.setAttribute("r", String(vertexR));
        handle.setAttribute("class", vertexClass);
        handle.dataset.vertexContour = String(ci);
        handle.dataset.vertexPoint = String(pi);
        svg.append(handle);
      });
    }
  });

  if (ed.draftPoints.length > 0) {
    const draft = document.createElementNS(
      SVG_NS,
      ed.draftPoints.length >= 3 ? "polygon" : "polyline"
    );
    draft.setAttribute(
      "points",
      ed.draftPoints.map(([x, y]) => `${x},${y}`).join(" ")
    );
    draft.setAttribute("class", draftClass);
    svg.append(draft);

    ed.draftPoints.forEach(([x, y], idx) => {
      const dot = document.createElementNS(SVG_NS, "circle");
      dot.setAttribute("cx", String(x));
      dot.setAttribute("cy", String(y));
      dot.setAttribute("r", String(idx === 0 ? vertexR * 1.25 : vertexR));
      dot.setAttribute(
        "class",
        `${vertexClass}${idx === 0 ? " is-start" : ""}`
      );
      if (idx === 0) dot.dataset.draftStart = "1";
      svg.append(dot);
    });
  }
}

function renderRefineContourOverlay() {
  const stage = stageRef.value;
  if (!stage) return;
  const target = !artworkState.preview.multiple
    && artworkState.preview.sourceWidth > 0
    && artworkState.preview.sourceHeight > 0
    ? refinePreviewSurfaceTarget()
    : null;

  renderSingleContourOverlay(stage, target, artworkState.refineEditor, {
    overlayClass: "refine-contour-overlay",
    includeClass: "refine-contour-poly-include",
    excludeClass: "refine-contour-poly-exclude",
    draftClass: "refine-contour-draft",
    vertexClass: "refine-contour-vertex",
    finishDraft: finishRefineDraftContour,
    showTiles: Boolean(artworkState.refineEditor.form.tiled),
  });
  renderSingleContourOverlay(stage, target, artworkState.featherEditor, {
    overlayClass: "feather-contour-overlay",
    includeClass: "feather-contour-poly-include",
    excludeClass: "feather-contour-poly-exclude",
    draftClass: "feather-contour-draft",
    vertexClass: "refine-contour-vertex",
    finishDraft: finishFeatherDraftContour,
    showTiles: false,
  });
}

// Stage event handlers
function onStageWheel(event) {
  const stage = stageRef.value;
  if (
    !stage
    || artworkState.preview.multiple
    || !event.ctrlKey
    || !stage.querySelector("canvas, img")
  ) {
    return;
  }
  event.preventDefault();
  const currentPercent = Math.round(Number(artworkState.preview.zoom) || 100);
  let nextZoom = currentPercent;
  if (event.deltaY < 0) {
    nextZoom = PREVIEW_ZOOM_WHEEL_LEVELS.find((p) => p > currentPercent)
      ?? PREVIEW_ZOOM_WHEEL_LEVELS[PREVIEW_ZOOM_WHEEL_LEVELS.length - 1];
  } else {
    for (let i = PREVIEW_ZOOM_WHEEL_LEVELS.length - 1; i >= 0; i -= 1) {
      if (PREVIEW_ZOOM_WHEEL_LEVELS[i] < currentPercent) {
        nextZoom = PREVIEW_ZOOM_WHEEL_LEVELS[i];
        break;
      }
    }
    if (nextZoom === currentPercent) {
      nextZoom = PREVIEW_ZOOM_WHEEL_LEVELS[0];
    }
  }
  artworkState.preview.zoomManual = true;
  setPreviewZoom(nextZoom);
  applyPreviewScale();
  emit("view-state-save");
}

function onStageDblClick(event) {
  const stage = stageRef.value;
  if (
    !stage
    || event.target.closest(".split-divider")
    || event.target.closest(".multi-preview-card")
    || artworkState.refineEditor.editing
  ) {
    return;
  }
  const sideBySide = directSideBySideView();
  let popupDataUrl = "";
  let popupAlt = "Resource preview";
  if (sideBySide) {
    const canvases = sideBySide.querySelectorAll("canvas");
    if (canvases.length >= 2) {
      const leftCanvas = canvases[0];
      const rightCanvas = canvases[1];
      const composite = document.createElement("canvas");
      composite.width = leftCanvas.width + 2 + rightCanvas.width;
      composite.height = Math.max(leftCanvas.height, rightCanvas.height);
      const context = composite.getContext("2d");
      if (context) {
        context.drawImage(leftCanvas, 0, 0);
        context.fillStyle = "rgb(110, 120, 130)";
        context.fillRect(leftCanvas.width, 0, 2, composite.height);
        context.drawImage(rightCanvas, leftCanvas.width + 2, 0);
        popupDataUrl = composite.toDataURL("image/png");
      }
    }
  } else {
    const surface =
      directPreviewCanvas()
      || directPreviewImage()
      || stage.querySelector(".split-view canvas, .split-view img");
    if (!surface) return;
    popupDataUrl =
      surface instanceof HTMLCanvasElement
        ? surface.toDataURL("image/png")
        : surface.src;
    popupAlt = surface instanceof HTMLCanvasElement ? "Resource preview" : surface.alt;
  }
  if (!popupDataUrl) return;
  const previewWindow = window.open("", "_blank");
  if (!previewWindow) return;
  const res = getAnyResource(artworkState.preview.id);
  previewWindow.document.title =
    artworkState.preview.detail?.name || res?.fileName || t("preview.popoutTitle");
  const style = previewWindow.document.createElement("style");
  style.textContent =
    `html,body{margin:0;height:100%;background:#20262d}body{display:flex;overflow:auto}img{display:block;flex:none;margin:auto;max-width:none;image-rendering:${previewCssImageRendering()};outline:1px solid rgba(255,255,255,0.35)}`;
  previewWindow.document.head.append(style);
  const popupImage = previewWindow.document.createElement("img");
  popupImage.src = popupDataUrl;
  popupImage.alt = popupAlt;
  previewWindow.document.body.append(popupImage);
}

function onStageScroll() {
  const stage = stageRef.value;
  if (!stage || artworkState.preview.multiple || directSideBySideView()) return;
  const maxLeft = Math.max(0, stage.scrollWidth - stage.clientWidth);
  const maxTop = Math.max(0, stage.scrollHeight - stage.clientHeight);
  if (
    lastProgrammaticScrollLeft >= 0
    && stage.scrollLeft === lastProgrammaticScrollLeft
  ) {
    lastProgrammaticScrollLeft = -1;
  } else {
    lastProgrammaticScrollLeft = -1;
    if (maxLeft > 0) artworkState.preview.panX = clamp01(stage.scrollLeft / maxLeft);
  }
  if (
    lastProgrammaticScrollTop >= 0
    && stage.scrollTop === lastProgrammaticScrollTop
  ) {
    lastProgrammaticScrollTop = -1;
  } else {
    lastProgrammaticScrollTop = -1;
    if (maxTop > 0) artworkState.preview.panY = clamp01(stage.scrollTop / maxTop);
  }
  emit("view-state-save");
}

function onStagePointerDown(event) {
  const stage = stageRef.value;
  if (
    !stage
    || artworkState.preview.multiple
    || event.button !== 0
    || event.target.closest(".side-by-side-view")
    || !event.target.closest("canvas, img, .split-view")
    || event.target.closest(".multi-preview-card")
  ) {
    return;
  }
  stageDrag = {
    x: event.clientX,
    y: event.clientY,
    left: stage.scrollLeft,
    top: stage.scrollTop,
  };
  stage.classList.add("dragging");
  stage.setPointerCapture(event.pointerId);
}

function onStagePointerMove(event) {
  const stage = stageRef.value;
  if (!stageDrag || !stage) return;
  stage.scrollLeft = stageDrag.left - (event.clientX - stageDrag.x);
  stage.scrollTop = stageDrag.top - (event.clientY - stageDrag.y);
}

function finishStageDrag(event) {
  const stage = stageRef.value;
  if (!stageDrag || !stage) return;
  stageDrag = null;
  stage.classList.remove("dragging");
  if (stage.hasPointerCapture?.(event.pointerId)) {
    stage.releasePointerCapture(event.pointerId);
  }
}

// Playback control handlers
function onPrevFrame() {
  stopPlayback();
  void loadPreviewFrame(artworkState.preview.frame - 1);
}

function onNextFrame() {
  stopPlayback();
  void loadPreviewFrame(artworkState.preview.frame + 1);
}

function onTogglePlay() {
  if (isPlayingOrPending.value) {
    stopPlayback();
    return;
  }
  startPlayback();
}

function onStop() {
  stopPlayback(true);
}

function onFrameNumberChange(event) {
  stopPlayback();
  void loadPreviewFrame(Number(event.target.value || 1) - 1);
}

function onIntervalChange(event) {
  const val = Math.min(2000, Math.max(20, Math.round(Number(event.target.value || 120))));
  artworkState.preview.frameInterval = val;
  emit("layout-save");
  if (artworkState.preview.playing) {
    startPlayback();
  }
}

function onZoomInput(event) {
  const zoom = Number(event.target.value);
  if (!Number.isFinite(zoom)) return;
  artworkState.preview.zoomManual = true;
  setPreviewZoom(zoom);
  applyPreviewScale();
  emit("view-state-save");
}

function toggleFitPreviewZoom() {
  if (!artworkState.preview.zoomManual) {
    artworkState.preview.zoomManual = true;
    setPreviewZoom(artworkState.preview.zoom);
    applyPreviewScale();
  } else {
    artworkState.preview.zoomManual = false;
    artworkState.preview.panX = 0.5;
    artworkState.preview.panY = 0.5;
    updateAutoPreviewZoom();
    applyPreviewScale();
  }
  emit("view-state-save");
}

function resetFitPreviewZoom() {
  artworkState.preview.zoomManual = false;
  artworkState.preview.panX = 0.5;
  artworkState.preview.panY = 0.5;
  updateAutoPreviewZoom();
  applyPreviewScale();
  emit("view-state-save");
}

function onSplitInput(event) {
  setPreviewSplitPercent(event.target.value || 50);
  updateSplitPositionDom();
}

function onDocumentKeyDown(event) {
  if (isDynamicTabActive()) return;
  const activeEd = artworkState.featherEditor.editing
    ? { ed: artworkState.featherEditor, finish: finishFeatherDraftContour }
    : artworkState.refineEditor.editing
      ? { ed: artworkState.refineEditor, finish: finishRefineDraftContour }
      : null;
  if (!activeEd) return;
  const tag = event.target?.tagName;
  if (tag === "INPUT" || tag === "TEXTAREA" || tag === "SELECT") return;
  const { ed, finish } = activeEd;
  if (event.key === "Enter" && ed.draftPoints.length >= 3) {
    event.preventDefault();
    finish();
  } else if (
    event.key === "Backspace"
    && ed.draftPoints.length > 0
  ) {
    event.preventDefault();
    ed.draftPoints.pop();
    renderRefineContourOverlay();
  } else if (event.key === "Escape") {
    event.preventDefault();
    if (ed.draftPoints.length > 0) {
      ed.draftPoints = [];
    } else {
      ed.editing = false;
    }
    renderRefineContourOverlay();
  } else if (
    event.key === "Delete"
    && ed.selectedIndex >= 0
    && ed.selectedIndex < ed.contours.length
  ) {
    event.preventDefault();
    ed.contours.splice(ed.selectedIndex, 1);
    ed.selectedIndex = -1;
    renderRefineContourOverlay();
  }
}

watch(
  () => artworkState.preview.splitPercent,
  () => {
    updateSplitPositionDom();
  }
);

watch(previewRendering, () => {
  if (lastPreparedFrame && !artworkState.preview.multiple) {
    applyPreparedPreview(lastPreparedFrame, previewRenderToken);
  } else {
    applyPreviewScale();
  }
});

onMounted(() => {
  registerArtworkPreviewBridge({
    loadPreview,
    loadPreviewFrame,
    clearPreview,
    renderMultiResourcePreview,
    pausePlaybackTimer,
    startPlayback,
    stopPlayback,
    switchPreviewMode,
    applyPreviewScale,
    updateAutoPreviewZoom,
    renderRefineContourOverlay,
    isSideBySideActive: () => Boolean(directSideBySideView()),
  });

  if (typeof ResizeObserver === "function" && stageRef.value) {
    resizeObserver = new ResizeObserver(() => {
      if (
        !artworkState.preview.multiple
        && artworkState.preview.width > 0
        && artworkState.preview.height > 0
      ) {
        if (!artworkState.preview.zoomManual) {
          updateAutoPreviewZoom();
        }
        applyPreviewScale();
      }
    });
    resizeObserver.observe(stageRef.value);
  }
  document.addEventListener("keydown", onDocumentKeyDown);
});

onBeforeUnmount(() => {
  pausePlaybackTimer();
  cancelMultiPreviewLoading();
  resizeObserver?.disconnect();
  document.removeEventListener("keydown", onDocumentKeyDown);
});
</script>

<template>
  <StudioPanel
    tag="aside"
    panel-class="preview-panel"
    :title="t('preview.heading')"
    :subtle="previewSubtle"
  >
    <template #controls>
      <div class="panel-toolbar preview-toolbar">
        <div
          id="preview-modes"
          class="segmented"
          role="group"
          :aria-label="t('preview.modeAria')"
        >
          <button
            class="segment"
            :class="{ active: artworkState.preview.mode === 'original' }"
            type="button"
            :disabled="modeDisabled('original')"
            @click="switchPreviewMode('original')"
          >
            <ImageIcon class="button-icon" :size="14" aria-hidden="true" />
            <span>{{ t("preview.modeOriginal") }}</span>
          </button>
          <button
            v-if="!isDuplicatePreview"
            class="segment"
            :class="{ active: artworkState.preview.mode === 'scaled' }"
            type="button"
            :disabled="modeDisabled('scaled')"
            @click="switchPreviewMode('scaled')"
          >
            <Maximize2 class="button-icon" :size="14" aria-hidden="true" />
            <span>x{{ artworkState.preview.generatedFactor }}</span>
          </button>
          <button
            v-if="!isDuplicatePreview"
            class="segment"
            :class="{ active: artworkState.preview.mode === 'ai' }"
            type="button"
            :disabled="modeDisabled('ai')"
            @click="switchPreviewMode('ai')"
          >
            <Sparkles class="button-icon" :size="14" aria-hidden="true" />
            <span>{{ t("preview.modeAi") }}</span>
          </button>
          <button
            v-if="isDuplicatePreview"
            class="segment"
            :class="{ active: artworkState.preview.mode === 'conflict' }"
            type="button"
            :disabled="modeDisabled('conflict')"
            @click="switchPreviewMode('conflict')"
          >
            <ImageIcon class="button-icon" :size="14" aria-hidden="true" />
            <span>{{ t("preview.modeConflict") }}</span>
          </button>
          <button
            class="segment"
            :class="{ active: artworkState.preview.mode === 'split' }"
            type="button"
            :disabled="modeDisabled('split')"
            @click="switchPreviewMode('split')"
          >
            <Columns2 class="button-icon" :size="14" aria-hidden="true" />
            <span>{{ t("preview.modeSplit") }}</span>
          </button>
          <button
            class="segment"
            :class="{ active: artworkState.preview.mode === 'side-by-side' }"
            type="button"
            :disabled="modeDisabled('side-by-side')"
            @click="switchPreviewMode('side-by-side')"
          >
            <LayoutPanelLeft class="button-icon" :size="14" aria-hidden="true" />
            <span>{{ t("preview.modeSideBySide") }}</span>
          </button>
        </div>

        <div
          class="segmented preview-rendering-toggle"
          role="group"
          :aria-label="t('preview.renderingAria')"
        >
          <button
            class="segment"
            :class="{ active: previewRendering === 'pixelated' }"
            type="button"
            :aria-pressed="String(previewRendering === 'pixelated')"
            :title="t('preview.renderingPixelatedTitle')"
            @click="setPreviewRendering('pixelated')"
          >
            <span>{{ t("preview.renderingPixelated") }}</span>
          </button>
          <button
            class="segment"
            :class="{ active: previewRendering === 'smooth' }"
            type="button"
            :aria-pressed="String(previewRendering === 'smooth')"
            :title="t('preview.renderingSmoothTitle')"
            @click="setPreviewRendering('smooth')"
          >
            <span>{{ t("preview.renderingSmooth") }}</span>
          </button>
        </div>
      </div>
    </template>

    <div v-if="artworkState.preview.multiple" class="multi-preview-bar">
      <span
        class="multi-preview-bar-status"
        :class="{ 'has-selection': multiSelectedCount > 0 }"
      >
        {{
          multiSelectedCount > 0
            ? t("preview.multiBarSelected", {
              selected: multiSelectedCount,
              total: artworkState.preview.multiCount,
            })
            : t("preview.multiBarHint", {
              total: artworkState.preview.multiCount,
            })
        }}
      </span>
      <div class="multi-preview-bar-actions">
        <button
          class="button secondary compact"
          type="button"
          :disabled="multiSelectedCount >= artworkState.preview.multiCount"
          :title="t('preview.multiSelectAllTitle')"
          @click="selectAllMultiPreviewCards"
        >
          <CheckSquare class="button-icon" :size="13" aria-hidden="true" />
          <span>{{ t("preview.multiSelectAll") }}</span>
        </button>
        <button
          v-if="multiSelectedCount > 0"
          class="button secondary compact"
          type="button"
          :title="t('preview.multiClearSelectionTitle')"
          @click="clearMultiPreviewSelection"
        >
          <X class="button-icon" :size="13" aria-hidden="true" />
          <span>{{ t("preview.multiClearSelection") }}</span>
        </button>
        <button
          v-if="multiHasMovableResources"
          class="button primary compact"
          type="button"
          :disabled="multiMovableSelectedIds.length === 0"
          :title="
            multiMovableSelectedIds.length > 0
              ? t('preview.multiMoveButtonTitle', {
                count: multiMovableSelectedIds.length,
              })
              : t('preview.multiMoveButtonDisabledTitle')
          "
          @click="openMoveResourcesModal(multiMovableSelectedIds)"
        >
          <FolderInput class="button-icon" :size="13" aria-hidden="true" />
          <span>
            {{
              multiMovableSelectedIds.length > 0
                ? t("preview.multiMoveButtonCount", {
                  count: multiMovableSelectedIds.length,
                })
                : t("preview.multiMoveButton")
            }}
          </span>
        </button>
      </div>
    </div>

    <div
      v-if="artworkState.preview.multiple"
      ref="multiStageRef"
      class="preview-stage multi-selection"
      role="listbox"
      aria-multiselectable="true"
      tabindex="0"
      :data-preview-rendering="previewRendering"
      @wheel="onMultiStageWheel"
      @pointerdown="onMultiStagePointerDown"
      @pointermove="onMultiStagePointerMove"
      @pointerup="onMultiStagePointerUp"
      @pointercancel="onMultiStagePointerUp"
      @keydown="onMultiStageKeyDown"
    >
      <div
        class="multi-preview-grid"
        :class="{ 'is-compact-cards': multiZoomPercent <= 75 }"
        :style="multiGridStyle"
      >
        <div
          v-for="resource in artworkState.preview.multiResources"
          :key="resource.id"
          class="multi-preview-card"
          :class="{
            'is-selected': isMultiCardSelected(resource.id),
            'is-dragging': multiDraggingIds.has(resource.id),
            unavailable: multiThumbEntry(resource.id).unavailable,
          }"
          role="option"
          :aria-selected="String(isMultiCardSelected(resource.id))"
          tabindex="-1"
          :draggable="!resource.duplicate"
          :data-resource-id="resource.id"
          :title="resource.path"
          @click="onMultiCardClick($event, resource)"
          @dblclick="onMultiCardDblClick($event, resource)"
          @contextmenu.prevent.stop="openMultiCardMenu($event, resource)"
          @dragstart="onMultiCardDragStart($event, resource)"
          @dragend="onMultiCardDragEnd"
        >
          <button
            type="button"
            class="multi-preview-check"
            :class="{ 'is-checked': isMultiCardSelected(resource.id) }"
            :aria-label="t('preview.multiToggleCardAria', { name: resource.fileName })"
            :title="t('preview.multiToggleCardTitle')"
            @click.stop="toggleMultiCard(resource.id)"
            @dblclick.stop
            @mousedown.stop
          >
            <Check
              v-if="isMultiCardSelected(resource.id)"
              :size="11"
              aria-hidden="true"
            />
          </button>
          <span class="multi-preview-thumb">
            <span class="multi-preview-placeholder">
              {{ resource.animation ? "DEF" : "IMG" }}
            </span>
            <img
              v-if="!multiThumbEntry(resource.id).unavailable"
              class="multi-preview-image"
              :class="{ loading: multiThumbEntry(resource.id).loading }"
              :src="multiThumbEntry(resource.id).src || undefined"
              alt=""
              draggable="false"
            >
          </span>
          <span class="multi-preview-name" :title="resource.path">
            {{ resource.fileName }}
          </span>
        </div>
      </div>
      <div
        v-if="marqueeBox.active"
        class="multi-preview-marquee"
        :style="marqueeStyle"
      />
    </div>

    <div
      v-show="!artworkState.preview.multiple"
      id="preview-stage"
      ref="stageRef"
      class="preview-stage"
      :data-preview-rendering="previewRendering"
      @wheel="onStageWheel"
      @dblclick="onStageDblClick"
      @scroll="onStageScroll"
      @pointerdown="onStagePointerDown"
      @pointermove="onStagePointerMove"
      @pointerup="finishStageDrag"
      @pointercancel="finishStageDrag"
    >
      <div class="empty-state">{{ t("preview.empty") }}</div>
      <div
        id="preview-busy"
        ref="busyRef"
        class="preview-busy"
        :hidden="!artworkState.preview.loading"
      >
        {{ t("preview.loading") }}
      </div>
    </div>

    <ContextMenu
      :open="multiMenu.open"
      :x="multiMenu.x"
      :y="multiMenu.y"
      :items="multiMenu.items"
      @close="multiMenu.open = false"
    />

    <div class="playback-bar">
      <div
        v-show="!artworkState.preview.multiple"
        class="playback-group"
        :title="t('preview.playbackTitle')"
      >
        <button
          id="frame-previous"
          class="icon-button"
          type="button"
          :disabled="playbackDisabled"
          :title="t('preview.prevFrame')"
          :aria-label="t('preview.prevFrame')"
          @click="onPrevFrame"
        >
          <SkipBack class="button-icon" :size="14" aria-hidden="true" />
        </button>
        <button
          id="play-button"
          class="icon-button"
          type="button"
          :disabled="playbackDisabled"
          :title="playButtonLabel"
          :aria-label="playButtonLabel"
          @click="onTogglePlay"
        >
          <Pause
            v-if="isPlayingOrPending"
            class="button-icon"
            :size="14"
            aria-hidden="true"
          />
          <Play v-else class="button-icon" :size="14" aria-hidden="true" />
        </button>
        <button
          id="frame-next"
          class="icon-button"
          type="button"
          :disabled="playbackDisabled"
          :title="t('preview.nextFrame')"
          :aria-label="t('preview.nextFrame')"
          @click="onNextFrame"
        >
          <SkipForward class="button-icon" :size="14" aria-hidden="true" />
        </button>
        <button
          id="stop-button"
          class="icon-button"
          type="button"
          :disabled="playbackDisabled"
          :title="t('preview.stop')"
          :aria-label="t('preview.stop')"
          @click="onStop"
        >
          <Square class="button-icon" :size="14" aria-hidden="true" />
        </button>
        <label class="compact-field">
          <span>{{ t("preview.frameLabel") }}</span>
          <input
            id="frame-number"
            type="number"
            min="1"
            :max="Math.max(1, artworkState.preview.count)"
            :value="artworkState.preview.frame + 1"
            :disabled="playbackDisabled"
            @change="onFrameNumberChange"
          >
          <span id="frame-count">/ {{ Math.max(1, artworkState.preview.count) }}</span>
        </label>
        <label class="compact-field">
          <span>{{ t("preview.intervalLabel") }}</span>
          <input
            id="frame-interval"
            type="number"
            min="20"
            max="2000"
            step="10"
            :value="artworkState.preview.frameInterval"
            :disabled="artworkState.preview.multiple"
            @change="onIntervalChange"
          >
          <span>ms</span>
        </label>
      </div>

      <span
        v-if="artworkState.preview.multiple"
        class="multi-preview-zoom-hint"
      >
        {{ t("preview.multiZoomHint") }}
      </span>

      <div
        v-if="!artworkState.preview.multiple"
        class="preview-zoom-group"
      >
        <label
          class="zoom-field"
          :title="t('preview.zoomTitle')"
        >
          <span>{{ t("preview.zoomLabel") }}</span>
          <input
            id="preview-zoom"
            type="range"
            :min="PREVIEW_ZOOM_MIN"
            :max="PREVIEW_ZOOM_MAX"
            :step="PREVIEW_ZOOM_STEP"
            :value="sliderZoomValue"
            @input="onZoomInput"
          >
          <output
            id="zoom-value"
            class="zoom-output-reset"
            :title="t('preview.fitToWindowTitle')"
            @dblclick.prevent="resetFitPreviewZoom"
          >
            {{ artworkState.preview.zoom }}%
          </output>
        </label>
        <button
          id="preview-fit-button"
          class="button secondary compact preview-fit-button"
          :class="{ active: isFitToWindow }"
          type="button"
          :aria-pressed="String(isFitToWindow)"
          :title="t('preview.fitToWindowTitle')"
          @click="toggleFitPreviewZoom"
        >
          <Maximize2 class="button-icon" :size="12" aria-hidden="true" />
          <span>{{ t("preview.fitToWindow") }}</span>
        </button>
      </div>

      <label
        v-else
        class="zoom-field"
        :title="t('preview.multiZoomTitle')"
      >
        <span>{{ t("preview.zoomLabel") }}</span>
        <input
          id="multi-preview-zoom"
          type="range"
          :min="MULTI_PREVIEW_ZOOM_MIN"
          :max="MULTI_PREVIEW_ZOOM_MAX"
          :step="MULTI_PREVIEW_ZOOM_STEP"
          :value="multiZoomPercent"
          @input="onMultiZoomInput"
        >
        <output
          id="multi-zoom-value"
          class="multi-zoom-output"
          :title="t('preview.multiZoomResetTitle')"
          @dblclick.prevent="resetMultiZoom"
        >
          {{ multiZoomPercent }}%
        </output>
      </label>

      <label
        v-show="showSplitControl"
        id="split-control"
        class="split-field"
        :title="t('preview.splitTitle')"
      >
        <span>{{ t("preview.splitLabel") }}</span>
        <input
          id="split-position"
          type="range"
          min="0"
          max="100"
          step="1"
          :value="artworkState.preview.splitPercent"
          @input="onSplitInput"
        >
        <output id="split-value">{{ Math.round(artworkState.preview.splitPercent) }}%</output>
      </label>
    </div>
  </StudioPanel>
</template>
