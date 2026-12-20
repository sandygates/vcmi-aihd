const API_BASE = window.location.pathname.replace(/\/$/, "");
const UI_STORAGE_KEY = `cutoutBoundary.state.v1:${API_BASE || "/"}`;
const AUTOSAVE_DELAY_MS = 250;
const NODE_HIT_RADIUS = 9;
const INITIAL_SEARCH_PARAMS = new URLSearchParams(window.location.search);
const requestedFrameParam = INITIAL_SEARCH_PARAMS.get("frame");
const requestedFrame = requestedFrameParam === null
  ? Number.NaN
  : Number(requestedFrameParam);

const elements = {
  sourceSelect: document.getElementById("source-select"),
  frameSelect: document.getElementById("frame-select"),
  saveStatus: document.getElementById("save-status"),
  savePath: document.getElementById("save-path"),
  includeMode: document.getElementById("include-mode"),
  excludeMode: document.getElementById("exclude-mode"),
  finishButton: document.getElementById("finish-button"),
  cancelButton: document.getElementById("cancel-button"),
  undoButton: document.getElementById("undo-button"),
  deleteButton: document.getElementById("delete-button"),
  clearButton: document.getElementById("clear-button"),
  pathList: document.getElementById("path-list"),
  pathCount: document.getElementById("path-count"),
  zoomOut: document.getElementById("zoom-out"),
  zoomFit: document.getElementById("zoom-fit"),
  zoomIn: document.getElementById("zoom-in"),
  zoomValue: document.getElementById("zoom-value"),
  imageMeta: document.getElementById("image-meta"),
  overlayToggle: document.getElementById("overlay-toggle"),
  stage: document.getElementById("canvas-stage"),
  canvas: document.getElementById("editor-canvas"),
  canvasEmpty: document.getElementById("canvas-empty"),
  toast: document.getElementById("toast"),
};

const context = elements.canvas.getContext("2d");
let reviewData = null;
let boundaryBySource = new Map();
let selectedSourceIndex = 0;
let selectedFrameIndex = 0;
let selectedPathIndex = -1;
let currentPaths = [];
let currentImage = null;
let draft = null;
let draftHover = null;
let mode = "include";
let viewZoom = 1;
let fitZoom = 1;
let zoomManual = false;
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

function readUiState() {
  try {
    const raw = localStorage.getItem(UI_STORAGE_KEY);
    if (!raw) {
      return null;
    }
    const parsed = JSON.parse(raw);
    return parsed && typeof parsed === "object" ? parsed : null;
  } catch {
    return null;
  }
}

function updateLocationHashState() {
  try {
    const source = currentSource();
    if (!source) {
      return;
    }
    const url = new URL(window.location.href);
    const hash = new URLSearchParams(url.hash.replace(/^#/, ""));
    hash.set("source", source.resource);
    hash.set("frame", String(selectedFrameIndex));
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
  if (!uiStateHydrated) {
    return;
  }
  try {
    localStorage.setItem(UI_STORAGE_KEY, JSON.stringify({
      sourceResource: currentSource()?.resource || "",
      frameIndex: selectedFrameIndex,
      selectedPathIndex,
      mode: mode === "exclude" ? "exclude" : "include",
      overlayVisible: Boolean(elements.overlayToggle.checked),
      zoomManual: Boolean(zoomManual),
      viewZoom: Number.isFinite(viewZoom) ? viewZoom : 1,
      stageScrollLeft: Math.max(0, Math.round(elements.stage.scrollLeft)),
      stageScrollTop: Math.max(0, Math.round(elements.stage.scrollTop)),
    }));
  } catch {
    // Ignore storage failures.
  }
}

function scheduleUiStateSave() {
  window.clearTimeout(uiSaveTimer);
  uiSaveTimer = window.setTimeout(saveUiState, 120);
}

function refreshIcons() {
  if (window.lucide) {
    window.lucide.createIcons({ attrs: { width: 16, height: 16 } });
  }
}

function currentSource() {
  return reviewData?.sources?.[selectedSourceIndex] || null;
}

function currentFrame() {
  return currentSource()?.frames?.[selectedFrameIndex] || null;
}

function sourceKey(source = currentSource()) {
  return source?.resource || "";
}

function boundaryKey(source, frameIndex) {
  return `${source.resource}\u0000${frameIndex}`;
}

function hydrateBoundaries(document) {
  boundaryBySource = new Map();
  const sources = Array.isArray(document?.sources) ? document.sources : [];
  for(const source of sources) {
    const frames = Array.isArray(source.frames) ? source.frames : [];
    for(const frame of frames) {
      boundaryBySource.set(boundaryKey(source, Number(frame.index)), {
        sourceWidth: Number(frame.sourceWidth) || 0,
        sourceHeight: Number(frame.sourceHeight) || 0,
        paths: Array.isArray(frame.paths)
          ? frame.paths.map((path) => ({
              include: path.include !== false,
              points: Array.isArray(path.points)
                ? path.points
                    .filter((point) => Array.isArray(point) && point.length === 2)
                    .map((point) => ({ x: Number(point[0]), y: Number(point[1]) }))
                : [],
            }))
          : [],
      });
    }
  }
}

function loadCurrentBoundary() {
  const source = currentSource();
  const frame = currentFrame();
  if (!source || !frame) {
    currentPaths = [];
    return;
  }
  const stored = boundaryBySource.get(boundaryKey(source, selectedFrameIndex));
  if (!stored) {
    currentPaths = [];
  } else {
    currentPaths = stored.paths.map((path) => ({
      include: path.include,
      points: path.points.map((point) => ({ x: point.x, y: point.y })),
    }));
  }
  selectedPathIndex = -1;
  undoStack = [];
}

function storeCurrentBoundary() {
  const source = currentSource();
  const frame = currentFrame();
  if (!source || !frame) {
    return;
  }
  boundaryBySource.set(boundaryKey(source, selectedFrameIndex), {
    sourceWidth: currentImage?.naturalWidth || Number(frame.width) || 1,
    sourceHeight: currentImage?.naturalHeight || Number(frame.height) || 1,
    paths: currentPaths.map((path) => ({
      include: path.include,
      points: path.points.map((point) => ({ x: point.x, y: point.y })),
    })),
  });
}

function buildBoundaryPayload() {
  const sources = [];
  for (const source of reviewData?.sources || []) {
    const frames = [];
    for (const frame of source.frames || []) {
      const boundary = boundaryBySource.get(boundaryKey(source, Number(frame.index)));
      if (!boundary || boundary.paths.length === 0) {
        continue;
      }
      frames.push({
        index: Number(frame.index),
        sourceWidth: boundary.sourceWidth || Number(frame.width) || 1,
        sourceHeight: boundary.sourceHeight || Number(frame.height) || 1,
        paths: boundary.paths.map((path) => ({
          include: path.include,
          points: path.points.map((point) => [point.x, point.y]),
        })),
      });
    }
    if (frames.length > 0) {
      sources.push({ resource: source.resource, frames });
    }
  }
  return { sources };
}

function setSaveStatus(text, kind = "saved") {
  elements.saveStatus.textContent = text;
  elements.saveStatus.classList.toggle("is-saving", kind === "saving");
  elements.saveStatus.classList.toggle("is-error", kind === "error");
  elements.saveStatus.classList.toggle("is-saved", kind === "saved");
}

function showToast(message) {
  window.clearTimeout(toastTimer);
  elements.toast.textContent = message;
  elements.toast.classList.add("is-visible");
  toastTimer = window.setTimeout(() => elements.toast.classList.remove("is-visible"), 1800);
}

function scheduleSave() {
  storeCurrentBoundary();
  window.clearTimeout(saveTimer);
  setSaveStatus("等待保存", "saving");
  saveTimer = window.setTimeout(flushSave, AUTOSAVE_DELAY_MS);
}

async function flushSave() {
  if (saveInFlight) {
    saveQueued = true;
    return;
  }
  saveInFlight = true;
  do {
    saveQueued = false;
    setSaveStatus("保存中", "saving");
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
      const time = new Date(result.savedAt).toLocaleTimeString("zh-CN", {
        hour12: false,
        hour: "2-digit",
        minute: "2-digit",
        second: "2-digit",
      });
      setSaveStatus(`已保存 ${time}`, "saved");
      if (result.path) {
        elements.savePath.textContent = `配置：${result.path}`;
      }
    } catch (error) {
      setSaveStatus("保存失败", "error");
      showToast(error.message || String(error));
      window.setTimeout(scheduleSave, 1600);
    }
  } while (saveQueued && !elements.saveStatus.classList.contains("is-error"));
  saveInFlight = false;
}

function pushUndoSnapshot() {
  undoStack.push(JSON.stringify(currentPaths));
  if (undoStack.length > 80) {
    undoStack.shift();
  }
  updateControls();
}

function undo() {
  const previous = undoStack.pop();
  if (previous === undefined) {
    return;
  }
  currentPaths = JSON.parse(previous);
  selectedPathIndex = Math.min(selectedPathIndex, currentPaths.length - 1);
  draft = null;
  draftHover = null;
  updateControls();
  renderPathList();
  draw();
  scheduleSave();
}

function resizeSelect(select, entries, valueKey, label) {
  select.replaceChildren();
  for (const entry of entries) {
    const option = document.createElement("option");
    option.value = String(entry[valueKey]);
    option.textContent = label(entry);
    select.append(option);
  }
}

function renderSourceOptions() {
  resizeSelect(
    elements.sourceSelect,
    reviewData?.sources || [],
    "id",
    (source) => `${source.resource} · ${source.frames?.length || 0} 帧`,
  );
  elements.sourceSelect.value = String(selectedSourceIndex);
}

function renderFrameOptions() {
  const source = currentSource();
  resizeSelect(
    elements.frameSelect,
    source?.frames || [],
    "index",
    (frame) => `帧 ${frame.index} · ${frame.width}×${frame.height}`,
  );
  elements.frameSelect.value = String(selectedFrameIndex);
}

function renderPathList() {
  elements.pathList.replaceChildren();
  elements.pathCount.textContent = String(currentPaths.length);
  if (currentPaths.length === 0) {
    const empty = document.createElement("div");
    empty.className = "path-empty";
    empty.textContent = "没有边界路径";
    elements.pathList.append(empty);
    return;
  }

  currentPaths.forEach((path, index) => {
    const button = document.createElement("button");
    button.type = "button";
    button.className = `path-row${index === selectedPathIndex ? " is-selected" : ""}`;
    button.dataset.kind = path.include ? "include" : "exclude";
    const swatch = document.createElement("span");
    swatch.className = "path-swatch";
    const label = document.createElement("span");
    label.className = "path-label";
    label.textContent = `${path.include ? "外轮廓" : "孔洞"} ${index + 1}`;
    const points = document.createElement("span");
    points.className = "path-points";
    points.textContent = String(path.points.length);
    button.append(swatch, label, points);
    button.addEventListener("click", () => {
      selectedPathIndex = index;
      renderPathList();
      updateControls();
      draw();
      scheduleUiStateSave();
    });
    elements.pathList.append(button);
  });
}

function updateControls() {
  const drawing = Boolean(draft);
  const selectedExists = selectedPathIndex >= 0 && selectedPathIndex < currentPaths.length;
  elements.finishButton.disabled = !draft || draft.points.length < 3;
  elements.cancelButton.disabled = !drawing;
  elements.undoButton.disabled = undoStack.length === 0;
  elements.deleteButton.disabled = !selectedExists || drawing;
  elements.clearButton.disabled = currentPaths.length === 0 || drawing;
  elements.includeMode.classList.toggle("is-active", mode === "include");
  elements.excludeMode.classList.toggle("is-active", mode === "exclude");
  elements.includeMode.setAttribute("aria-pressed", String(mode === "include"));
  elements.excludeMode.setAttribute("aria-pressed", String(mode === "exclude"));
  elements.canvas.style.cursor = dragState ? "grabbing" : drawing ? "crosshair" : "default";
}

function setMode(nextMode) {
  if (draft) {
    finishDraft();
  }
  mode = nextMode;
  updateControls();
  scheduleUiStateSave();
}

function startDraft(nextMode = mode) {
  if (draft) {
    finishDraft();
  }
  mode = nextMode;
  draft = { include: mode === "include", points: [] };
  draftHover = null;
  selectedPathIndex = -1;
  updateControls();
  renderPathList();
  draw();
  scheduleUiStateSave();
}

function finishDraft() {
  if (!draft || draft.points.length < 3) {
    return;
  }
  pushUndoSnapshot();
  currentPaths.push(draft);
  selectedPathIndex = currentPaths.length - 1;
  draft = null;
  draftHover = null;
  updateControls();
  renderPathList();
  draw();
  scheduleSave();
}

function cancelDraft() {
  draft = null;
  draftHover = null;
  updateControls();
  draw();
}

function deleteSelected() {
  if (selectedPathIndex < 0 || selectedPathIndex >= currentPaths.length) {
    return;
  }
  pushUndoSnapshot();
  currentPaths.splice(selectedPathIndex, 1);
  selectedPathIndex = Math.min(selectedPathIndex, currentPaths.length - 1);
  updateControls();
  renderPathList();
  draw();
  scheduleSave();
}

function clearPaths() {
  if (currentPaths.length === 0) {
    return;
  }
  pushUndoSnapshot();
  currentPaths = [];
  selectedPathIndex = -1;
  draft = null;
  updateControls();
  renderPathList();
  draw();
  scheduleSave();
}

function canvasPoint(event) {
  const rect = elements.canvas.getBoundingClientRect();
  return {
    x: (event.clientX - rect.left) * elements.canvas.width / rect.width,
    y: (event.clientY - rect.top) * elements.canvas.height / rect.height,
  };
}

function distance(left, right) {
  return Math.hypot(left.x - right.x, left.y - right.y);
}

function pointInPolygon(point, polygon) {
  let inside = false;
  for (let index = 0, previous = polygon.length - 1; index < polygon.length; previous = index++) {
    const currentPoint = polygon[index];
    const previousPoint = polygon[previous];
    const intersects =
      currentPoint.y > point.y !== previousPoint.y > point.y
      && point.x <
        (previousPoint.x - currentPoint.x) * (point.y - currentPoint.y)
          / (previousPoint.y - currentPoint.y) + currentPoint.x;
    if (intersects) {
      inside = !inside;
    }
  }
  return inside;
}

function nearestNode(point) {
  const radius = NODE_HIT_RADIUS / Math.max(viewZoom, 0.01);
  for (let pathIndex = currentPaths.length - 1; pathIndex >= 0; --pathIndex) {
    const path = currentPaths[pathIndex];
    for (let pointIndex = 0; pointIndex < path.points.length; ++pointIndex) {
      if (distance(point, path.points[pointIndex]) <= radius) {
        return { pathIndex, pointIndex };
      }
    }
  }
  return null;
}

function nearestSegment(point) {
  const radius = 7 / Math.max(viewZoom, 0.01);
  let nearest = null;
  currentPaths.forEach((path, pathIndex) => {
    if (path.points.length < 2) {
      return;
    }
    for (let pointIndex = 0; pointIndex < path.points.length; ++pointIndex) {
      const start = path.points[pointIndex];
      const end = path.points[(pointIndex + 1) % path.points.length];
      const dx = end.x - start.x;
      const dy = end.y - start.y;
      const lengthSquared = dx * dx + dy * dy;
      if (lengthSquared === 0) {
        continue;
      }
      const amount = Math.max(
        0,
        Math.min(1, ((point.x - start.x) * dx + (point.y - start.y) * dy) / lengthSquared),
      );
      const projected = { x: start.x + amount * dx, y: start.y + amount * dy };
      const candidateDistance = distance(point, projected);
      if (candidateDistance <= radius && (!nearest || candidateDistance < nearest.distance)) {
        nearest = {
          pathIndex,
          pointIndex: pointIndex + 1,
          point: projected,
          distance: candidateDistance,
        };
      }
    }
  });
  return nearest;
}

function pathAt(point) {
  for (let index = currentPaths.length - 1; index >= 0; --index) {
    if (currentPaths[index].points.length >= 3 && pointInPolygon(point, currentPaths[index].points)) {
      return index;
    }
  }
  return -1;
}

function drawPath(path, color, fill) {
  if (path.points.length === 0) {
    return;
  }
  context.beginPath();
  context.moveTo(path.points[0].x, path.points[0].y);
  for (let index = 1; index < path.points.length; ++index) {
    context.lineTo(path.points[index].x, path.points[index].y);
  }
  if (path.points.length >= 3) {
    context.closePath();
    if (fill) {
      context.fillStyle = fill;
      context.fill();
    }
  }
  context.strokeStyle = color;
  context.lineWidth = Math.max(1, 1.4 / Math.max(viewZoom, 0.01));
  context.stroke();
}

function drawNodes(path, color) {
  const radius = Math.max(2, 4 / Math.max(viewZoom, 0.01));
  for (const point of path.points) {
    context.beginPath();
    context.arc(point.x, point.y, radius, 0, Math.PI * 2);
    context.fillStyle = "#17191c";
    context.fill();
    context.strokeStyle = color;
    context.lineWidth = Math.max(1, 1.4 / Math.max(viewZoom, 0.01));
    context.stroke();
  }
}

function draw() {
  context.clearRect(0, 0, elements.canvas.width, elements.canvas.height);
  if (!currentImage) {
    return;
  }
  context.drawImage(currentImage, 0, 0);
  if (!elements.overlayToggle.checked) {
    return;
  }

  currentPaths.forEach((path, index) => {
    const include = path.include;
    drawPath(
      path,
      include ? "#76c65a" : "#f07167",
      include ? "rgba(118,198,90,0.14)" : "rgba(240,113,103,0.22)",
    );
    drawNodes(path, index === selectedPathIndex ? "#f0c25e" : include ? "#76c65a" : "#f07167");
  });

  if (draft) {
    drawPath(draft, draft.include ? "#a6ee84" : "#ff948c", draft.include ? "rgba(118,198,90,0.1)" : "rgba(240,113,103,0.16)");
    if (draftHover && draft.points.length > 0) {
      const last = draft.points[draft.points.length - 1];
      context.beginPath();
      context.moveTo(last.x, last.y);
      context.lineTo(draftHover.x, draftHover.y);
      context.strokeStyle = draft.include ? "#a6ee84" : "#ff948c";
      context.lineWidth = Math.max(1, 1.2 / Math.max(viewZoom, 0.01));
      context.stroke();
    }
    drawNodes(draft, draft.include ? "#a6ee84" : "#ff948c");
  }
}

function updateCanvasScale() {
  if (!currentImage) {
    return;
  }
  elements.canvas.width = currentImage.naturalWidth;
  elements.canvas.height = currentImage.naturalHeight;
  elements.canvas.style.width = `${Math.max(1, Math.round(currentImage.naturalWidth * viewZoom))}px`;
  elements.canvas.style.height = `${Math.max(1, Math.round(currentImage.naturalHeight * viewZoom))}px`;
  elements.zoomValue.textContent = `${Math.round(viewZoom * 100)}%`;
  draw();
}

function fitCanvas(markAuto = true) {
  if (!currentImage) {
    return;
  }
  const availableWidth = Math.max(160, elements.stage.clientWidth - 48);
  const availableHeight = Math.max(160, elements.stage.clientHeight - 48);
  fitZoom = Math.min(availableWidth / currentImage.naturalWidth, availableHeight / currentImage.naturalHeight);
  fitZoom = Math.max(0.1, Math.min(fitZoom, 4));
  viewZoom = fitZoom;
  if (markAuto) {
    zoomManual = false;
    scheduleUiStateSave();
  }
  updateCanvasScale();
}

function setZoom(nextZoom) {
  zoomManual = true;
  viewZoom = Math.max(0.1, Math.min(8, nextZoom));
  updateCanvasScale();
  scheduleUiStateSave();
}

function loadImage(url) {
  return new Promise((resolve, reject) => {
    const image = new Image();
    image.onload = () => resolve(image);
    image.onerror = () => reject(new Error("加载高分源图失败"));
    image.src = `${API_BASE}/${url}?t=${Date.now()}`;
  });
}

async function selectSourceFrame() {
  const source = currentSource();
  const frame = currentFrame();
  if (!source || !frame) {
    return;
  }
  elements.canvasEmpty.hidden = false;
  elements.canvasEmpty.textContent = source.error || "正在加载高分源图";
  elements.imageMeta.textContent = `${source.resource} · 帧 ${selectedFrameIndex} · ${frame.width}×${frame.height}`;
  try {
    currentImage = await loadImage(frame.imageUrl);
    elements.canvasEmpty.hidden = true;
    elements.imageMeta.textContent =
      `${source.resource} · 帧 ${selectedFrameIndex} · ${currentImage.naturalWidth}×${currentImage.naturalHeight}`;
    loadCurrentBoundary();
    const restored = pendingRestoredUi;
    pendingRestoredUi = null;
    if (
      restored
      && restored.sourceResource === source.resource
      && restored.frameIndex === selectedFrameIndex
      && Number.isInteger(restored.selectedPathIndex)
      && restored.selectedPathIndex >= 0
      && restored.selectedPathIndex < currentPaths.length
    ) {
      selectedPathIndex = restored.selectedPathIndex;
    }
    renderPathList();
    updateControls();
    if (restored?.zoomManual && Number.isFinite(restored.viewZoom) && restored.viewZoom > 0) {
      zoomManual = true;
      viewZoom = Math.max(0.1, Math.min(8, restored.viewZoom));
      updateCanvasScale();
    } else if (zoomManual && Number.isFinite(viewZoom) && viewZoom > 0) {
      updateCanvasScale();
    } else {
      fitCanvas(false);
    }
    if (restored) {
      window.requestAnimationFrame(() => {
        if (Number.isFinite(restored.stageScrollLeft)) {
          elements.stage.scrollLeft = Math.max(0, restored.stageScrollLeft);
        }
        if (Number.isFinite(restored.stageScrollTop)) {
          elements.stage.scrollTop = Math.max(0, restored.stageScrollTop);
        }
      });
    }
    updateLocationHashState();
    saveUiState();
  } catch (error) {
    currentImage = null;
    elements.canvasEmpty.hidden = false;
    elements.canvasEmpty.textContent = error.message;
    showToast(error.message);
  }
}

async function initialize() {
  refreshIcons();
  try {
    const response = await fetch(`${API_BASE}/api/data`);
    const result = await response.json();
    if (!response.ok || !result.ok) {
      throw new Error(result.error || `HTTP ${response.status}`);
    }
    reviewData = result;
    reviewData.sources = (result.sources || []).map((source, index) => ({ ...source, id: index }));
    elements.savePath.textContent = `配置：${result.path}`;
    hydrateBoundaries(result.boundaries);
    const saved = readUiState();
    const hashParams = new URLSearchParams(window.location.hash.replace(/^#/, ""));
    const hashSource = hashParams.get("source") || "";
    const hashFrameParam = hashParams.get("frame");
    const hashFrame = hashFrameParam === null ? Number.NaN : Number(hashFrameParam);
    const desiredSourceResource = hashSource || saved?.sourceResource || "";
    const matchedSourceIndex = desiredSourceResource
      ? reviewData.sources.findIndex((source) => source.resource === desiredSourceResource)
      : -1;
    selectedSourceIndex = matchedSourceIndex >= 0 ? matchedSourceIndex : 0;
    const selectedSourceFrames = reviewData.sources[selectedSourceIndex]?.frames || [];
    const candidateFrame = Number.isInteger(hashFrame)
      ? hashFrame
      : Number.isInteger(requestedFrame)
        ? requestedFrame
        : Number.isInteger(saved?.frameIndex)
          ? saved.frameIndex
          : 0;
    selectedFrameIndex = candidateFrame >= 0 && candidateFrame < selectedSourceFrames.length
      ? candidateFrame
      : 0;
    if (saved) {
      if (saved.mode === "exclude" || saved.mode === "include") {
        mode = saved.mode;
      }
      if (typeof saved.overlayVisible === "boolean") {
        elements.overlayToggle.checked = saved.overlayVisible;
      }
      pendingRestoredUi = saved;
    }
    uiStateHydrated = true;
    renderSourceOptions();
    renderFrameOptions();
    await selectSourceFrame();
  } catch (error) {
    setSaveStatus("加载失败", "error");
    elements.canvasEmpty.textContent = error.message;
    showToast(error.message);
  }
}

elements.sourceSelect.addEventListener("change", async () => {
  selectedSourceIndex = Number(elements.sourceSelect.value);
  selectedFrameIndex = 0;
  renderFrameOptions();
  await selectSourceFrame();
});

elements.frameSelect.addEventListener("change", async () => {
  selectedFrameIndex = Number(elements.frameSelect.value);
  await selectSourceFrame();
});

elements.includeMode.addEventListener("click", () => {
  if (draft?.include) {
    finishDraft();
  } else {
    startDraft("include");
  }
});

elements.excludeMode.addEventListener("click", () => {
  if (draft && !draft.include) {
    finishDraft();
  } else {
    startDraft("exclude");
  }
});

elements.finishButton.addEventListener("click", finishDraft);
elements.cancelButton.addEventListener("click", cancelDraft);
elements.undoButton.addEventListener("click", undo);
elements.deleteButton.addEventListener("click", deleteSelected);
elements.clearButton.addEventListener("click", clearPaths);
elements.zoomOut.addEventListener("click", () => setZoom(viewZoom / 1.25));
elements.zoomIn.addEventListener("click", () => setZoom(viewZoom * 1.25));
elements.zoomFit.addEventListener("click", () => fitCanvas(true));
elements.overlayToggle.addEventListener("change", () => {
  draw();
  scheduleUiStateSave();
});
elements.stage.addEventListener("scroll", scheduleUiStateSave, { passive: true });
window.addEventListener("pagehide", saveUiState);
window.addEventListener("beforeunload", saveUiState);

elements.canvas.addEventListener("pointerdown", (event) => {
  if (!currentImage || event.button !== 0) {
    return;
  }
  const point = canvasPoint(event);
  if (!draft) {
    const node = nearestNode(point);
    if (node) {
      pushUndoSnapshot();
      selectedPathIndex = node.pathIndex;
      dragState = { ...node, moved: false };
      elements.canvas.setPointerCapture(event.pointerId);
      renderPathList();
      updateControls();
      draw();
      return;
    }
    const pathIndex = pathAt(point);
    if (pathIndex >= 0) {
      selectedPathIndex = pathIndex;
      renderPathList();
      updateControls();
      draw();
    }
  }
});

elements.canvas.addEventListener("pointermove", (event) => {
  if (!currentImage) {
    return;
  }
  const point = canvasPoint(event);
  if (dragState) {
    const path = currentPaths[dragState.pathIndex];
    if (path && path.points[dragState.pointIndex]) {
      path.points[dragState.pointIndex] = point;
      dragState.moved = true;
      draw();
    }
    return;
  }
  if (draft) {
    draftHover = point;
    draw();
  }
});

elements.canvas.addEventListener("pointerup", (event) => {
  if (dragState) {
    const moved = dragState.moved;
    dragState = null;
    suppressClick = moved;
    updateControls();
    if (moved) {
      scheduleSave();
      draw();
    }
    elements.canvas.releasePointerCapture(event.pointerId);
    return;
  }
  if (!draft || !currentImage) {
    return;
  }
  const point = canvasPoint(event);
  const first = draft.points[0];
  if (
    first
    && draft.points.length >= 3
    && distance(point, first) <= NODE_HIT_RADIUS / Math.max(viewZoom, 0.01)
  ) {
    finishDraft();
    return;
  }
  draft.points.push(point);
  updateControls();
  draw();
});

elements.canvas.addEventListener("click", (event) => {
  if (suppressClick) {
    suppressClick = false;
    event.preventDefault();
  }
});

elements.canvas.addEventListener("dblclick", (event) => {
  if (draft || !currentImage) {
    return;
  }
  const segment = nearestSegment(canvasPoint(event));
  if (!segment) {
    return;
  }
  pushUndoSnapshot();
  currentPaths[segment.pathIndex].points.splice(segment.pointIndex, 0, segment.point);
  selectedPathIndex = segment.pathIndex;
  updateControls();
  renderPathList();
  draw();
  scheduleSave();
});

window.addEventListener("keydown", (event) => {
  const tag = document.activeElement?.tagName;
  if (tag === "INPUT" || tag === "SELECT" || tag === "TEXTAREA") {
    return;
  }
  if (event.key === "Enter" && draft) {
    event.preventDefault();
    finishDraft();
  } else if (event.key === "Escape" && draft) {
    event.preventDefault();
    cancelDraft();
  } else if ((event.key === "Delete" || event.key === "Backspace") && !draft) {
    event.preventDefault();
    deleteSelected();
  } else if ((event.ctrlKey || event.metaKey) && event.key.toLowerCase() === "z") {
    event.preventDefault();
    undo();
  }
});

window.addEventListener("beforeunload", () => {
  storeCurrentBoundary();
  if (navigator.sendBeacon) {
    navigator.sendBeacon(
      `${API_BASE}/api/boundaries`,
      new Blob([JSON.stringify(buildBoundaryPayload())], { type: "application/json" }),
    );
  }
});

initialize();
