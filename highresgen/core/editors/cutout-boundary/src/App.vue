<script setup>
import { computed, onBeforeUnmount, onMounted, ref, watch } from "vue";
import { currentLang, t } from "./lib/i18n.js";
import {
  previewRendering,
  setPreviewRendering,
} from "./lib/previewRendering.js";
import {
  distance,
  nearestNode,
  nearestSegment,
  NODE_HIT_RADIUS,
  pathAt,
} from "./lib/geometry.js";
import BoundaryToolPanel from "./components/BoundaryToolPanel.vue";
import BoundaryCanvasPanel from "./components/BoundaryCanvasPanel.vue";

const props = defineProps({
  shellContext: { type: Object, default: null },
});

const embedded = computed(() => Boolean(props.shellContext?.embedded));
const API_BASE = embedded.value
  ? "/cutout/boundary"
  : window.location.pathname.replace(/\/$/, "");
const UI_STORAGE_KEY = `cutoutBoundary.state.v1:${API_BASE || "/"}`;
const AUTOSAVE_DELAY_MS = 250;
const DEFAULT_TOOL_PANEL_WIDTH = 270;
const MIN_TOOL_PANEL_WIDTH = 200;
const MAX_TOOL_PANEL_WIDTH = 520;

const workspaceRef = ref(null);
const canvasPanelRef = ref(null);
const toolPanelWidth = ref(DEFAULT_TOOL_PANEL_WIDTH);
const resizingPane = ref(false);
let paneResizeState = null;

const workspaceStyle = computed(() => ({
  "--tool-panel-width": `${toolPanelWidth.value}px`,
}));

function clampToolPanelWidth(nextWidth) {
  const total = workspaceRef.value?.clientWidth || 1000;
  const maxWidth = Math.min(MAX_TOOL_PANEL_WIDTH, Math.max(MIN_TOOL_PANEL_WIDTH, total - 320));
  return Math.min(maxWidth, Math.max(MIN_TOOL_PANEL_WIDTH, Math.round(nextWidth)));
}

function startPaneResize(event) {
  if (event.button !== 0) return;
  event.preventDefault();
  paneResizeState = {
    startX: event.clientX,
    startWidth: toolPanelWidth.value,
  };
  resizingPane.value = true;
  event.currentTarget.setPointerCapture(event.pointerId);
}

function movePaneResize(event) {
  if (!paneResizeState) return;
  toolPanelWidth.value = clampToolPanelWidth(
    paneResizeState.startWidth + (event.clientX - paneResizeState.startX)
  );
  if (!zoomManual.value && currentImage) {
    fitCanvas(false);
  }
}

function endPaneResize(event) {
  if (!paneResizeState) return;
  if (event.currentTarget.hasPointerCapture?.(event.pointerId)) {
    event.currentTarget.releasePointerCapture(event.pointerId);
  }
  paneResizeState = null;
  resizingPane.value = false;
  scheduleUiStateSave();
}

function resetPaneWidth() {
  toolPanelWidth.value = clampToolPanelWidth(DEFAULT_TOOL_PANEL_WIDTH);
  if (!zoomManual.value && currentImage) {
    fitCanvas(false);
  }
  scheduleUiStateSave();
}

function keyPaneResize(event) {
  if (event.key !== "ArrowLeft" && event.key !== "ArrowRight") return;
  event.preventDefault();
  toolPanelWidth.value = clampToolPanelWidth(
    toolPanelWidth.value + (event.key === "ArrowRight" ? 24 : -24)
  );
  if (!zoomManual.value && currentImage) {
    fitCanvas(false);
  }
  scheduleUiStateSave();
}

const sources = ref([]);
const selectedSourceIndex = ref(0);
const selectedFrameIndex = ref(0);
const selectedPathIndex = ref(-1);
const currentPaths = ref([]);
const draft = ref(null);
const mode = ref("include");
const overlayVisible = ref(true);
const viewZoom = ref(1);
const zoomManual = ref(false);
const undoDepth = ref(0);
const dragging = ref(false);

const saveStatusKind = ref("saved"); // 'saved' | 'saving' | 'error'
const saveStatusKey = ref("statusSaved");
const saveStatusTime = ref("");
const configPath = ref("");
const emptyVisible = ref(true);
const emptyText = ref("");
const imageMeta = ref("");
const toastMessage = ref("");
const toastVisible = ref(false);

// Non-reactive internal state
let boundaryBySource = new Map();
let currentImage = null;
let draftHover = null;
let fitZoom = 1;
let undoStack = [];
let dragState = null;
let suppressClick = false;
let saveTimer = null;
let saveInFlight = false;
let saveQueued = false;
let toastTimer = null;
let uiStateHydrated = false;
let uiSaveTimer = null;
let pendingRestoredUi = null;

const currentSource = computed(
  () => sources.value[selectedSourceIndex.value] || null
);
const currentFrames = computed(() => currentSource.value?.frames || []);
const currentFrame = computed(
  () => currentFrames.value[selectedFrameIndex.value] || null
);

const saveStatusText = computed(() => {
  if (saveStatusKey.value === "statusSavedAt") {
    return t("statusSavedAt", { time: saveStatusTime.value });
  }
  return t(saveStatusKey.value);
});

const savePathText = computed(() =>
  configPath.value
    ? t("configPath", { path: configPath.value })
    : t("configLoading")
);

const zoomPercent = computed(() => Math.round(viewZoom.value * 100));

const cursorStyle = computed(() =>
  dragging.value ? "grabbing" : draft.value ? "crosshair" : "default"
);

function notifyShellDirty(dirty) {
  props.shellContext?.onMetaChange?.({ dirty: Boolean(dirty) });
}

function boundaryKey(source, frameIndex) {
  return `${source.resource}\u0000${frameIndex}`;
}

function readUiState() {
  try {
    const raw = localStorage.getItem(UI_STORAGE_KEY);
    if (!raw) return null;
    const parsed = JSON.parse(raw);
    return parsed && typeof parsed === "object" ? parsed : null;
  } catch {
    return null;
  }
}

function updateLocationHashState() {
  const source = currentSource.value;
  if (!source) return;
  props.shellContext?.onMetaChange?.({
    subtitle: `#${selectedFrameIndex.value}`,
    params: {
      source: source.resource,
      frame: selectedFrameIndex.value,
    },
  });
  if (embedded.value) return;
  try {
    const url = new URL(window.location.href);
    const hash = new URLSearchParams(url.hash.replace(/^#/, ""));
    hash.set("source", source.resource);
    hash.set("frame", String(selectedFrameIndex.value));
    url.searchParams.delete("frame");
    url.hash = `#${hash.toString()}`;
    window.history.replaceState(null, "", url);
  } catch {
    // Ignore history API errors.
  }
}

function saveUiState() {
  window.clearTimeout(uiSaveTimer);
  uiSaveTimer = null;
  if (!uiStateHydrated) return;
  const stage = canvasPanelRef.value?.getStageEl?.();
  try {
    localStorage.setItem(
      UI_STORAGE_KEY,
      JSON.stringify({
        sourceResource: currentSource.value?.resource || "",
        frameIndex: selectedFrameIndex.value,
        selectedPathIndex: selectedPathIndex.value,
        mode: mode.value === "exclude" ? "exclude" : "include",
        overlayVisible: Boolean(overlayVisible.value),
        zoomManual: Boolean(zoomManual.value),
        viewZoom: Number.isFinite(viewZoom.value) ? viewZoom.value : 1,
        stageScrollLeft: Math.max(0, Math.round(stage?.scrollLeft || 0)),
        stageScrollTop: Math.max(0, Math.round(stage?.scrollTop || 0)),
        toolPanelWidth: toolPanelWidth.value,
      })
    );
  } catch {
    // Ignore storage failures.
  }
}

function scheduleUiStateSave() {
  window.clearTimeout(uiSaveTimer);
  uiSaveTimer = window.setTimeout(saveUiState, 120);
}

function hydrateBoundaries(doc) {
  boundaryBySource = new Map();
  const list = Array.isArray(doc?.sources) ? doc.sources : [];
  for (const source of list) {
    const frames = Array.isArray(source.frames) ? source.frames : [];
    for (const frame of frames) {
      boundaryBySource.set(boundaryKey(source, Number(frame.index)), {
        sourceWidth: Number(frame.sourceWidth) || 0,
        sourceHeight: Number(frame.sourceHeight) || 0,
        paths: Array.isArray(frame.paths)
          ? frame.paths.map((path) => ({
            include: path.include !== false,
            points: Array.isArray(path.points)
              ? path.points
                .filter((pt) => Array.isArray(pt) && pt.length === 2)
                .map((pt) => ({ x: Number(pt[0]), y: Number(pt[1]) }))
              : [],
          }))
          : [],
      });
    }
  }
}

function loadCurrentBoundary() {
  const source = currentSource.value;
  const frame = currentFrame.value;
  if (!source || !frame) {
    currentPaths.value = [];
    return;
  }
  const stored = boundaryBySource.get(
    boundaryKey(source, selectedFrameIndex.value)
  );
  if (!stored) {
    currentPaths.value = [];
  } else {
    currentPaths.value = stored.paths.map((path) => ({
      include: path.include,
      points: path.points.map((pt) => ({ x: pt.x, y: pt.y })),
    }));
  }
  selectedPathIndex.value = -1;
  undoStack = [];
  undoDepth.value = 0;
}

function storeCurrentBoundary() {
  const source = currentSource.value;
  const frame = currentFrame.value;
  if (!source || !frame) return;
  boundaryBySource.set(boundaryKey(source, selectedFrameIndex.value), {
    sourceWidth: currentImage?.naturalWidth || Number(frame.width) || 1,
    sourceHeight: currentImage?.naturalHeight || Number(frame.height) || 1,
    paths: currentPaths.value.map((path) => ({
      include: path.include,
      points: path.points.map((pt) => ({ x: pt.x, y: pt.y })),
    })),
  });
}

function buildBoundaryPayload() {
  const out = [];
  for (const source of sources.value) {
    const frames = [];
    for (const frame of source.frames || []) {
      const boundary = boundaryBySource.get(
        boundaryKey(source, Number(frame.index))
      );
      if (!boundary || boundary.paths.length === 0) continue;
      frames.push({
        index: Number(frame.index),
        sourceWidth: boundary.sourceWidth || Number(frame.width) || 1,
        sourceHeight: boundary.sourceHeight || Number(frame.height) || 1,
        paths: boundary.paths.map((path) => ({
          include: path.include,
          points: path.points.map((pt) => [pt.x, pt.y]),
        })),
      });
    }
    if (frames.length > 0) {
      out.push({ resource: source.resource, frames });
    }
  }
  return { sources: out };
}

function showToast(message) {
  window.clearTimeout(toastTimer);
  toastMessage.value = String(message || "");
  toastVisible.value = true;
  toastTimer = window.setTimeout(() => {
    toastVisible.value = false;
  }, 1800);
}

function scheduleSave() {
  storeCurrentBoundary();
  window.clearTimeout(saveTimer);
  saveStatusKind.value = "saving";
  saveStatusKey.value = "statusWaiting";
  notifyShellDirty(true);
  saveTimer = window.setTimeout(flushSave, AUTOSAVE_DELAY_MS);
}

async function flushSave() {
  window.clearTimeout(saveTimer);
  saveTimer = null;
  if (saveInFlight) {
    saveQueued = true;
    return true;
  }
  saveInFlight = true;
  let ok = true;
  do {
    saveQueued = false;
    saveStatusKind.value = "saving";
    saveStatusKey.value = "statusSaving";
    notifyShellDirty(true);
    try {
      const response = await fetch(`${API_BASE}/api/boundaries`, {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify(buildBoundaryPayload()),
      });
      const result = await response.json().catch(() => ({}));
      if (!response.ok || !result.ok) {
        throw new Error(result.error || `HTTP ${response.status}`);
      }
      const locale = currentLang.value === "en" ? "en-US" : "zh-CN";
      saveStatusTime.value = new Date(result.savedAt).toLocaleTimeString(locale, {
        hour12: false,
        hour: "2-digit",
        minute: "2-digit",
        second: "2-digit",
      });
      saveStatusKind.value = "saved";
      saveStatusKey.value = "statusSavedAt";
      if (result.path) {
        configPath.value = result.path;
      }
      notifyShellDirty(false);
      props.shellContext?.onDataChanged?.({
        scope: "boundary",
        source: currentSource.value?.resource || "",
      });
    } catch (error) {
      ok = false;
      saveStatusKind.value = "error";
      saveStatusKey.value = "statusError";
      showToast(error.message || String(error));
      window.setTimeout(scheduleSave, 1600);
    }
  } while (saveQueued && saveStatusKind.value !== "error");
  saveInFlight = false;
  return ok;
}

function pushUndoSnapshot() {
  undoStack.push(JSON.stringify(currentPaths.value));
  if (undoStack.length > 80) undoStack.shift();
  undoDepth.value = undoStack.length;
}

function undo() {
  const previous = undoStack.pop();
  if (previous === undefined) return;
  undoDepth.value = undoStack.length;
  currentPaths.value = JSON.parse(previous);
  selectedPathIndex.value = Math.min(
    selectedPathIndex.value,
    currentPaths.value.length - 1
  );
  draft.value = null;
  draftHover = null;
  draw();
  scheduleSave();
}

function startDraft(nextMode = mode.value) {
  if (draft.value) finishDraft();
  mode.value = nextMode;
  draft.value = { include: nextMode === "include", points: [] };
  draftHover = null;
  selectedPathIndex.value = -1;
  draw();
  scheduleUiStateSave();
}

function onToggleMode(nextMode) {
  if (nextMode === "include" && draft.value?.include) {
    finishDraft();
  } else if (nextMode === "exclude" && draft.value && !draft.value.include) {
    finishDraft();
  } else {
    startDraft(nextMode);
  }
}

function finishDraft() {
  if (!draft.value || draft.value.points.length < 3) return;
  pushUndoSnapshot();
  currentPaths.value.push(draft.value);
  selectedPathIndex.value = currentPaths.value.length - 1;
  draft.value = null;
  draftHover = null;
  draw();
  scheduleSave();
}

function cancelDraft() {
  draft.value = null;
  draftHover = null;
  draw();
}

function deleteSelected() {
  if (
    selectedPathIndex.value < 0
    || selectedPathIndex.value >= currentPaths.value.length
  ) {
    return;
  }
  pushUndoSnapshot();
  currentPaths.value.splice(selectedPathIndex.value, 1);
  selectedPathIndex.value = Math.min(
    selectedPathIndex.value,
    currentPaths.value.length - 1
  );
  draw();
  scheduleSave();
}

function clearPaths() {
  if (currentPaths.value.length === 0) return;
  pushUndoSnapshot();
  currentPaths.value = [];
  selectedPathIndex.value = -1;
  draft.value = null;
  draw();
  scheduleSave();
}

function selectPath(index) {
  selectedPathIndex.value = index;
  draw();
  scheduleUiStateSave();
}

function canvasPoint(event) {
  const canvas = canvasPanelRef.value?.getCanvasEl?.();
  if (!canvas) return { x: 0, y: 0 };
  const rect = canvas.getBoundingClientRect();
  return {
    x: ((event.clientX - rect.left) * canvas.width) / rect.width,
    y: ((event.clientY - rect.top) * canvas.height) / rect.height,
  };
}

function drawPath(ctx, path, color, fill) {
  if (path.points.length === 0) return;
  ctx.beginPath();
  ctx.moveTo(path.points[0].x, path.points[0].y);
  for (let i = 1; i < path.points.length; ++i) {
    ctx.lineTo(path.points[i].x, path.points[i].y);
  }
  if (path.points.length >= 3) {
    ctx.closePath();
    if (fill) {
      ctx.fillStyle = fill;
      ctx.fill();
    }
  }
  ctx.strokeStyle = color;
  ctx.lineWidth = Math.max(1, 1.4 / Math.max(viewZoom.value, 0.01));
  ctx.stroke();
}

function drawNodes(ctx, path, color) {
  const radius = Math.max(2, 4 / Math.max(viewZoom.value, 0.01));
  for (const pt of path.points) {
    ctx.beginPath();
    ctx.arc(pt.x, pt.y, radius, 0, Math.PI * 2);
    ctx.fillStyle = "#17191c";
    ctx.fill();
    ctx.strokeStyle = color;
    ctx.lineWidth = Math.max(1, 1.4 / Math.max(viewZoom.value, 0.01));
    ctx.stroke();
  }
}

function draw() {
  const canvas = canvasPanelRef.value?.getCanvasEl?.();
  if (!canvas) return;
  const ctx = canvas.getContext("2d");
  if (!ctx) return;
  ctx.clearRect(0, 0, canvas.width, canvas.height);
  if (!currentImage) return;
  const smooth = previewRendering.value === "smooth";
  ctx.imageSmoothingEnabled = smooth;
  if (smooth) {
    ctx.imageSmoothingQuality = "high";
  }
  ctx.drawImage(currentImage, 0, 0);
  if (!overlayVisible.value) return;

  currentPaths.value.forEach((path, index) => {
    const inc = path.include;
    drawPath(
      ctx,
      path,
      inc ? "#76c65a" : "#f07167",
      inc ? "rgba(118,198,90,0.14)" : "rgba(240,113,103,0.22)"
    );
    drawNodes(
      ctx,
      path,
      index === selectedPathIndex.value
        ? "#f0c25e"
        : inc
          ? "#76c65a"
          : "#f07167"
    );
  });

  if (draft.value) {
    const d = draft.value;
    drawPath(
      ctx,
      d,
      d.include ? "#a6ee84" : "#ff948c",
      d.include ? "rgba(118,198,90,0.1)" : "rgba(240,113,103,0.16)"
    );
    if (draftHover && d.points.length > 0) {
      const last = d.points[d.points.length - 1];
      ctx.beginPath();
      ctx.moveTo(last.x, last.y);
      ctx.lineTo(draftHover.x, draftHover.y);
      ctx.strokeStyle = d.include ? "#a6ee84" : "#ff948c";
      ctx.lineWidth = Math.max(1, 1.2 / Math.max(viewZoom.value, 0.01));
      ctx.stroke();
    }
    drawNodes(ctx, d, d.include ? "#a6ee84" : "#ff948c");
  }
}

function updateCanvasScale() {
  const canvas = canvasPanelRef.value?.getCanvasEl?.();
  if (!currentImage || !canvas) return;
  canvas.width = currentImage.naturalWidth;
  canvas.height = currentImage.naturalHeight;
  canvas.style.width = `${Math.max(1, Math.round(currentImage.naturalWidth * viewZoom.value))}px`;
  canvas.style.height = `${Math.max(1, Math.round(currentImage.naturalHeight * viewZoom.value))}px`;
  draw();
}

const MIN_FIT_ZOOM = 0.05;
const MIN_MANUAL_ZOOM = 0.25;
const MAX_ZOOM = 10;

function fitCanvas(markAuto = true) {
  const stage = canvasPanelRef.value?.getStageEl?.();
  if (!currentImage || !stage) return;
  const availableWidth = Math.max(160, stage.clientWidth - 48);
  const availableHeight = Math.max(160, stage.clientHeight - 48);
  fitZoom = Math.min(
    availableWidth / currentImage.naturalWidth,
    availableHeight / currentImage.naturalHeight
  );
  fitZoom = Math.max(MIN_FIT_ZOOM, Math.min(fitZoom, MAX_ZOOM));
  viewZoom.value = fitZoom;
  if (markAuto) {
    zoomManual.value = false;
    scheduleUiStateSave();
  }
  updateCanvasScale();
}

function setZoom(nextZoom) {
  zoomManual.value = true;
  viewZoom.value = Math.max(MIN_MANUAL_ZOOM, Math.min(MAX_ZOOM, nextZoom));
  updateCanvasScale();
  scheduleUiStateSave();
}

function loadImage(url) {
  return new Promise((resolve, reject) => {
    const image = new Image();
    image.onload = () => resolve(image);
    image.onerror = () => reject(new Error(t("loadImageFailed")));
    image.src = `${API_BASE}/${url}?t=${Date.now()}`;
  });
}

function updateImageMeta() {
  const source = currentSource.value;
  const frame = currentFrame.value;
  if (!source || !frame) {
    imageMeta.value = "";
    return;
  }
  imageMeta.value = t("imageMeta", {
    resource: source.resource,
    frame: selectedFrameIndex.value,
    width: currentImage?.naturalWidth || frame.width,
    height: currentImage?.naturalHeight || frame.height,
  });
}

async function selectSourceFrame() {
  const source = currentSource.value;
  const frame = currentFrame.value;
  if (!source || !frame) return;
  emptyVisible.value = true;
  emptyText.value = source.error || t("loadingImage");
  updateImageMeta();
  try {
    currentImage = await loadImage(frame.imageUrl);
    emptyVisible.value = false;
    updateImageMeta();
    loadCurrentBoundary();
    const restored = pendingRestoredUi;
    pendingRestoredUi = null;
    if (
      restored
      && restored.sourceResource === source.resource
      && restored.frameIndex === selectedFrameIndex.value
      && Number.isInteger(restored.selectedPathIndex)
      && restored.selectedPathIndex >= 0
      && restored.selectedPathIndex < currentPaths.value.length
    ) {
      selectedPathIndex.value = restored.selectedPathIndex;
    }
    if (
      restored?.zoomManual
      && Number.isFinite(restored.viewZoom)
      && restored.viewZoom > 0
    ) {
      zoomManual.value = true;
      viewZoom.value = Math.max(MIN_MANUAL_ZOOM, Math.min(MAX_ZOOM, restored.viewZoom));
      updateCanvasScale();
    } else if (zoomManual.value && Number.isFinite(viewZoom.value) && viewZoom.value > 0) {
      updateCanvasScale();
    } else {
      fitCanvas(false);
    }
    if (restored) {
      const stage = canvasPanelRef.value?.getStageEl?.();
      window.requestAnimationFrame(() => {
        if (stage && Number.isFinite(restored.stageScrollLeft)) {
          stage.scrollLeft = Math.max(0, restored.stageScrollLeft);
        }
        if (stage && Number.isFinite(restored.stageScrollTop)) {
          stage.scrollTop = Math.max(0, restored.stageScrollTop);
        }
      });
    }
    updateLocationHashState();
    saveUiState();
  } catch (error) {
    currentImage = null;
    emptyVisible.value = true;
    emptyText.value = error.message;
    showToast(error.message);
  }
}

async function onSelectSource(nextIndex) {
  selectedSourceIndex.value = nextIndex;
  selectedFrameIndex.value = 0;
  await selectSourceFrame();
}

async function onSelectFrame(nextIndex) {
  selectedFrameIndex.value = nextIndex;
  await selectSourceFrame();
}

function onCanvasPointerDown(event) {
  if (!currentImage || event.button !== 0) return;
  const point = canvasPoint(event);
  if (!draft.value) {
    const node = nearestNode(currentPaths.value, point, viewZoom.value);
    if (node) {
      pushUndoSnapshot();
      selectedPathIndex.value = node.pathIndex;
      dragState = { ...node, moved: false };
      dragging.value = true;
      event.currentTarget.setPointerCapture(event.pointerId);
      draw();
      return;
    }
    const idx = pathAt(currentPaths.value, point);
    if (idx >= 0) {
      selectedPathIndex.value = idx;
      draw();
    }
  }
}

function onCanvasPointerMove(event) {
  if (!currentImage) return;
  const point = canvasPoint(event);
  if (dragState) {
    const path = currentPaths.value[dragState.pathIndex];
    if (path && path.points[dragState.pointIndex]) {
      path.points[dragState.pointIndex] = point;
      dragState.moved = true;
      draw();
    }
    return;
  }
  if (draft.value) {
    draftHover = point;
    draw();
  }
}

function onCanvasPointerUp(event) {
  if (dragState) {
    const moved = dragState.moved;
    dragState = null;
    dragging.value = false;
    suppressClick = moved;
    if (moved) {
      scheduleSave();
      draw();
    }
    if (event.currentTarget.hasPointerCapture?.(event.pointerId)) {
      event.currentTarget.releasePointerCapture(event.pointerId);
    }
    return;
  }
  if (!draft.value || !currentImage) return;
  const point = canvasPoint(event);
  const first = draft.value.points[0];
  if (
    first
    && draft.value.points.length >= 3
    && distance(point, first) <= NODE_HIT_RADIUS / Math.max(viewZoom.value, 0.01)
  ) {
    finishDraft();
    return;
  }
  draft.value.points.push(point);
  draw();
}

function onCanvasClick(event) {
  if (suppressClick) {
    suppressClick = false;
    event.preventDefault();
  }
}

function onCanvasDblClick(event) {
  if (draft.value || !currentImage) return;
  const seg = nearestSegment(currentPaths.value, canvasPoint(event), viewZoom.value);
  if (!seg) return;
  pushUndoSnapshot();
  currentPaths.value[seg.pathIndex].points.splice(seg.pointIndex, 0, seg.point);
  selectedPathIndex.value = seg.pathIndex;
  draw();
  scheduleSave();
}

function onKeyDown(event) {
  if (props.shellContext?.isActive && !props.shellContext.isActive()) {
    return;
  }
  const tag = document.activeElement?.tagName;
  if (tag === "INPUT" || tag === "SELECT" || tag === "TEXTAREA") return;
  if (event.key === "Enter" && draft.value) {
    event.preventDefault();
    finishDraft();
  } else if (event.key === "Escape" && draft.value) {
    event.preventDefault();
    cancelDraft();
  } else if ((event.key === "Delete" || event.key === "Backspace") && !draft.value) {
    event.preventDefault();
    deleteSelected();
  } else if ((event.ctrlKey || event.metaKey) && event.key.toLowerCase() === "z") {
    event.preventDefault();
    undo();
  }
}

function onBeforeUnload() {
  saveUiState();
  storeCurrentBoundary();
  if (navigator.sendBeacon && sources.value.length > 0) {
    navigator.sendBeacon(
      `${API_BASE}/api/boundaries`,
      new Blob([JSON.stringify(buildBoundaryPayload())], {
        type: "application/json",
      })
    );
  }
}

watch(overlayVisible, () => {
  draw();
  scheduleUiStateSave();
});

watch(previewRendering, () => {
  draw();
});

watch(currentLang, () => {
  updateImageMeta();
  if (!embedded.value) {
    document.title = t("pageTitle");
  }
});

async function initialize() {
  if (!embedded.value) {
    document.title = t("pageTitle");
  }
  try {
    const response = await fetch(`${API_BASE}/api/data`);
    const result = await response.json();
    if (!response.ok || !result.ok) {
      throw new Error(result.error || `HTTP ${response.status}`);
    }
    sources.value = (result.sources || []).map((source, index) => ({
      ...source,
      id: index,
    }));
    configPath.value = result.path || "";
    hydrateBoundaries(result.boundaries);

    const saved = readUiState();
    const initialParams = props.shellContext?.params || null;
    const urlParams = new URLSearchParams(window.location.search);
    const hashParams = new URLSearchParams(window.location.hash.replace(/^#/, ""));

    const desiredSourceResource =
      initialParams?.source
      || hashParams.get("source")
      || saved?.sourceResource
      || "";
    const matchedSourceIndex = desiredSourceResource
      ? sources.value.findIndex((s) => s.resource === desiredSourceResource)
      : -1;
    selectedSourceIndex.value = matchedSourceIndex >= 0 ? matchedSourceIndex : 0;

    const frames = sources.value[selectedSourceIndex.value]?.frames || [];
    const paramFrame =
      initialParams?.frame !== undefined && initialParams?.frame !== null
        ? Number(initialParams.frame)
        : Number.NaN;
    const hashFrameParam = hashParams.get("frame");
    const hashFrame = hashFrameParam === null ? Number.NaN : Number(hashFrameParam);
    const searchFrameParam = urlParams.get("frame");
    const searchFrame =
      searchFrameParam === null ? Number.NaN : Number(searchFrameParam);
    const candidateFrame = Number.isInteger(paramFrame)
      ? paramFrame
      : Number.isInteger(hashFrame)
        ? hashFrame
        : Number.isInteger(searchFrame)
          ? searchFrame
          : Number.isInteger(saved?.frameIndex)
            ? saved.frameIndex
            : 0;
    selectedFrameIndex.value =
      candidateFrame >= 0 && candidateFrame < frames.length ? candidateFrame : 0;

    if (saved) {
      if (saved.mode === "exclude" || saved.mode === "include") {
        mode.value = saved.mode;
      }
      if (typeof saved.overlayVisible === "boolean") {
        overlayVisible.value = saved.overlayVisible;
      }
      if (Number.isFinite(Number(saved.toolPanelWidth)) && Number(saved.toolPanelWidth) >= MIN_TOOL_PANEL_WIDTH) {
        toolPanelWidth.value = Math.round(Number(saved.toolPanelWidth));
      }
      pendingRestoredUi = saved;
    }
    uiStateHydrated = true;
    await selectSourceFrame();
  } catch (error) {
    saveStatusKind.value = "error";
    saveStatusKey.value = "statusLoadError";
    emptyText.value = error.message;
    showToast(error.message);
  }
}

onMounted(() => {
  window.addEventListener("keydown", onKeyDown);
  window.addEventListener("pagehide", saveUiState);
  window.addEventListener("beforeunload", onBeforeUnload);
  void initialize();
});

onBeforeUnmount(() => {
  window.clearTimeout(saveTimer);
  window.clearTimeout(uiSaveTimer);
  window.clearTimeout(toastTimer);
  window.removeEventListener("keydown", onKeyDown);
  window.removeEventListener("pagehide", saveUiState);
  window.removeEventListener("beforeunload", onBeforeUnload);
});

defineExpose({
  async updateParams(nextParams = {}) {
    if (nextParams.source) {
      const idx = sources.value.findIndex((s) => s.resource === nextParams.source);
      if (idx >= 0) selectedSourceIndex.value = idx;
    }
    if (Number.isInteger(Number(nextParams.frame))) {
      const frames = currentFrames.value;
      const f = Number(nextParams.frame);
      if (f >= 0 && f < frames.length) {
        selectedFrameIndex.value = f;
      }
    }
    await selectSourceFrame();
  },
  activate() {
    if (!zoomManual.value && currentImage) {
      requestAnimationFrame(() => fitCanvas(false));
    }
  },
  deactivate() {},
  async save() {
    storeCurrentBoundary();
    return flushSave();
  },
});
</script>

<template>
  <header class="app-header" :class="{ 'is-embedded': embedded }">
    <div v-if="!embedded" class="title-block">
      <span class="eyebrow">{{ t("eyebrow") }}</span>
      <h1>{{ t("pageTitle") }}</h1>
    </div>
    <div class="save-block">
      <span
        id="save-status"
        class="save-status"
        :class="{
          'is-saved': saveStatusKind === 'saved',
          'is-saving': saveStatusKind === 'saving',
          'is-error': saveStatusKind === 'error',
        }"
        aria-live="polite"
      >
        {{ saveStatusText }}
      </span>
      <span id="save-path" class="save-path">{{ savePathText }}</span>
    </div>
  </header>

  <main ref="workspaceRef" class="workspace" :style="workspaceStyle">
    <BoundaryToolPanel
      :sources="sources"
      :selected-source-index="selectedSourceIndex"
      :frames="currentFrames"
      :selected-frame-index="selectedFrameIndex"
      :mode="mode"
      :drawing="Boolean(draft)"
      :can-finish="Boolean(draft && draft.points.length >= 3)"
      :can-undo="undoDepth > 0"
      :can-delete="
        selectedPathIndex >= 0
        && selectedPathIndex < currentPaths.length
        && !draft
      "
      :can-clear="currentPaths.length > 0 && !draft"
      :paths="currentPaths"
      :selected-path-index="selectedPathIndex"
      :zoom-percent="zoomPercent"
      :zoom-fit-active="!zoomManual"
      @select-source="onSelectSource"
      @select-frame="onSelectFrame"
      @toggle-mode="onToggleMode"
      @finish="finishDraft"
      @cancel="cancelDraft"
      @undo="undo"
      @delete="deleteSelected"
      @clear="clearPaths"
      @select-path="selectPath"
      @zoom-out="setZoom(viewZoom / 1.25)"
      @zoom-fit="fitCanvas(true)"
      @zoom-in="setZoom(viewZoom * 1.25)"
    />

    <div
      class="pane-resizer"
      :class="{ dragging: resizingPane }"
      role="separator"
      aria-orientation="vertical"
      tabindex="0"
      :aria-label="t('resizeToolPanelAria')"
      :title="t('resizeTitle')"
      @pointerdown="startPaneResize"
      @pointermove="movePaneResize"
      @pointerup="endPaneResize"
      @pointercancel="endPaneResize"
      @dblclick="resetPaneWidth"
      @keydown="keyPaneResize"
    />

    <BoundaryCanvasPanel
      ref="canvasPanelRef"
      :image-meta="imageMeta"
      :overlay-visible="overlayVisible"
      :preview-rendering="previewRendering"
      :empty-visible="emptyVisible"
      :empty-text="emptyText"
      :cursor-style="cursorStyle"
      @update:overlay-visible="overlayVisible = $event"
      @update:preview-rendering="setPreviewRendering($event)"
      @stage-scroll="scheduleUiStateSave"
      @canvas-pointerdown="onCanvasPointerDown"
      @canvas-pointermove="onCanvasPointerMove"
      @canvas-pointerup="onCanvasPointerUp"
      @canvas-click="onCanvasClick"
      @canvas-dblclick="onCanvasDblClick"
    />
  </main>

  <div
    id="toast"
    class="toast"
    :class="{ 'is-visible': toastVisible }"
    role="status"
    aria-live="polite"
  >
    {{ toastMessage }}
  </div>
</template>
