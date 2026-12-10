"use strict";

const LOW_CONFIDENCE = 58;
const SAVE_DELAY = 650;

const state = {
  leftItems: [],
  rightItems: [],
  pairs: new Map(),
  initialPairs: new Map(),
  selectedLeftId: null,
  filter: "all",
  search: "",
  previewMode: "side",
  previewFrame: 0,
  playing: false,
  playTimer: null,
  saveTimer: null,
  scanTimer: null,
  rendering: false,
  dirty: false,
  pairingsPath: "",
};

const elements = {
  saveStatus: document.getElementById("save-status"),
  savePath: document.getElementById("save-path"),
  leftDirectory: document.getElementById("left-directory"),
  rightDirectory: document.getElementById("right-directory"),
  leftBrowse: document.getElementById("left-browse"),
  rightBrowse: document.getElementById("right-browse"),
  scanButton: document.getElementById("scan-button"),
  resetButton: document.getElementById("reset-button"),
  saveButton: document.getElementById("save-button"),
  scanProgress: document.getElementById("scan-progress"),
  progressBar: document.getElementById("progress-bar"),
  progressLabel: document.getElementById("progress-label"),
  leftCount: document.getElementById("left-count"),
  searchInput: document.getElementById("search-input"),
  filterControls: document.getElementById("filter-controls"),
  sourceList: document.getElementById("source-list"),
  pairingList: document.getElementById("pairing-list"),
  pairingEmpty: document.getElementById("pairing-empty"),
  pairingSummary: document.getElementById("pairing-summary"),
  previewTitle: document.getElementById("preview-title"),
  previewModes: document.getElementById("preview-modes"),
  comparisonStage: document.getElementById("comparison-stage"),
  previewLeft: document.getElementById("preview-left"),
  previewRight: document.getElementById("preview-right"),
  previewLeftName: document.getElementById("preview-left-name"),
  previewRightName: document.getElementById("preview-right-name"),
  diffCanvas: document.getElementById("diff-canvas"),
  playButton: document.getElementById("play-button"),
  frameSlider: document.getElementById("frame-slider"),
  frameLabel: document.getElementById("frame-label"),
  lockPairButton: document.getElementById("lock-pair-button"),
  candidateList: document.getElementById("candidate-list"),
  candidateEmpty: document.getElementById("candidate-empty"),
  candidateCount: document.getElementById("candidate-count"),
  leftContact: document.getElementById("left-contact"),
  rightContact: document.getElementById("right-contact"),
  contactMeta: document.getElementById("contact-meta"),
  toast: document.getElementById("toast"),
};

function createElement(tag, className, text) {
  const element = document.createElement(tag);
  if (className) {
    element.className = className;
  }
  if (text !== undefined) {
    element.textContent = text;
  }
  return element;
}

function createIcon(name) {
  const icon = document.createElement("i");
  icon.dataset.lucide = name;
  icon.setAttribute("aria-hidden", "true");
  return icon;
}

function updateIcons() {
  window.lucide?.createIcons({
    attrs: {
      "stroke-width": 1.8,
      "aria-hidden": "true",
    },
  });
}

function showToast(message, error = false) {
  elements.toast.textContent = message;
  elements.toast.classList.toggle("is-error", error);
  elements.toast.classList.add("is-visible");
  clearTimeout(showToast.timer);
  showToast.timer = setTimeout(() => {
    elements.toast.classList.remove("is-visible");
  }, 2600);
}

function setSaveStatus(kind, text) {
  elements.saveStatus.className = `save-status ${
    kind === "saved"
      ? "is-saved"
      : kind === "saving"
        ? "is-saving"
        : kind === "error"
          ? "is-error"
          : ""
  }`.trim();
  elements.saveStatus.textContent = text;
}

function api(path, options = {}) {
  return fetch(path, {
    cache: "no-store",
    ...options,
    headers: {
      ...(options.body ? { "Content-Type": "application/json" } : {}),
      ...(options.headers || {}),
    },
  });
}

async function readJson(response) {
  const payload = await response.json().catch(() => ({}));
  if (!response.ok || payload.ok === false) {
    throw new Error(payload.error || `HTTP ${response.status}`);
  }
  return payload;
}

function previewUrl(side, id, frame) {
  return `api/preview/${side}/${id}/${frame}`;
}

function formatBytes(bytes) {
  const value = Number(bytes || 0);
  if (value < 1024) {
    return `${value} B`;
  }
  if (value < 1024 * 1024) {
    return `${(value / 1024).toFixed(1)} KB`;
  }
  return `${(value / (1024 * 1024)).toFixed(1)} MB`;
}

function itemMeta(item) {
  const dimensions = item.width && item.height
    ? `${item.width}×${item.height}`
    : "未知尺寸";
  const frames = item.animation
    ? `${item.sourceFrameCount} 帧`
    : "图片";
  return `${frames} · ${dimensions} · ${formatBytes(item.size)}`;
}

function leftItem(id) {
  return state.leftItems.find((item) => item.id === id) || null;
}

function rightItem(id) {
  return state.rightItems.find((item) => item.id === id) || null;
}

function pairForLeft(leftId) {
  return state.pairs.get(leftId) || null;
}

function pairForRight(rightId) {
  for (const [leftId, pair] of state.pairs) {
    if (pair.rightId === rightId) {
      return { ...pair, leftId };
    }
  }
  return null;
}

function isLowConfidence(pair) {
  return Boolean(pair && pair.score < LOW_CONFIDENCE);
}

function filteredLeftItems() {
  const query = state.search.trim().toLocaleLowerCase();
  return state.leftItems.filter((item) => {
    if (query && !item.name.toLocaleLowerCase().includes(query)) {
      return false;
    }
    const pair = pairForLeft(item.id);
    if (state.filter === "unpaired") {
      return !pair;
    }
    if (state.filter === "low") {
      return isLowConfidence(pair);
    }
    return true;
  });
}

function setSelectedLeft(id, options = {}) {
  if (state.selectedLeftId === id && !options.force) {
    return;
  }
  state.selectedLeftId = id;
  state.previewFrame = 0;
  stopPlayback();
  renderSourceList();
  renderPairingTable();
  renderPreview();
  if (options.scrollTable) {
    document.querySelector(`.pair-row[data-left-id="${id}"]`)?.scrollIntoView({
      block: "nearest",
    });
  }
}

function sourceDotClass(pair) {
  if (!pair) {
    return "is-unpaired";
  }
  return isLowConfidence(pair) ? "is-low" : "is-paired";
}

function renderSourceList() {
  elements.sourceList.replaceChildren();
  elements.leftCount.textContent = String(state.leftItems.length);
  const items = filteredLeftItems();
  for (const item of items) {
    const pair = pairForLeft(item.id);
    const button = createElement(
      "button",
      `source-item${item.id === state.selectedLeftId ? " is-active" : ""}`
    );
    button.type = "button";
    button.dataset.leftId = String(item.id);

    const thumb = createElement("span", "thumb");
    const image = document.createElement("img");
    image.alt = "";
    image.loading = "lazy";
    image.src = previewUrl("left", item.id, 0);
    thumb.append(image);

    const copy = createElement("span", "source-name");
    copy.append(
      createElement("strong", "", item.name),
      createElement("span", "", itemMeta(item))
    );

    const status = createElement(
      "span",
      `status-dot ${sourceDotClass(pair)}`
    );
    status.title = pair
      ? isLowConfidence(pair)
        ? "低置信度配对"
        : "已配对"
      : "未配对";

    button.append(thumb, copy, status);
    button.addEventListener("click", () => setSelectedLeft(item.id, {
      scrollTable: true,
      force: true,
    }));
    button.addEventListener("dragover", (event) => {
      if (event.dataTransfer.types.includes("application/x-def-pairing-right")) {
        event.preventDefault();
      }
    });
    button.addEventListener("drop", (event) => {
      event.preventDefault();
      const rightId = Number(
        event.dataTransfer.getData("application/x-def-pairing-right")
      );
      if (Number.isInteger(rightId)) {
        assignPair(item.id, rightId);
      }
    });
    elements.sourceList.append(button);
  }
}

function createFileCell(item, side, empty = false) {
  const cell = createElement(
    "div",
    `file-cell file-cell-${side}${empty ? " is-empty" : ""}`
  );
  if (empty) {
    cell.append(createElement("span", "file-copy", "拖入 DEF2 文件"));
    return cell;
  }

  const thumb = createElement("span", "thumb");
  const image = document.createElement("img");
  image.alt = "";
  image.loading = "lazy";
  image.src = previewUrl(side, item.id, 0);
  thumb.append(image);

  const copy = createElement("span", "file-copy");
  copy.append(
    createElement("strong", "", item.name),
    createElement("span", "", itemMeta(item))
  );
  cell.append(thumb, copy);
  return cell;
}

function renderPairingTable() {
  elements.pairingList.replaceChildren();
  const items = filteredLeftItems();
  elements.pairingEmpty.hidden = state.leftItems.length > 0;
  const pairedCount = state.pairs.size;
  elements.pairingSummary.textContent =
    `${pairedCount} / ${state.leftItems.length} 已配对`;

  for (const left of items) {
    const pair = pairForLeft(left.id);
    const right = pair ? rightItem(pair.rightId) : null;
    const row = createElement(
      "div",
      `pair-row${left.id === state.selectedLeftId ? " is-active" : ""}${
        isLowConfidence(pair) ? " is-low" : ""
      }`
    );
    row.dataset.leftId = String(left.id);
    row.addEventListener("click", () => setSelectedLeft(left.id, { force: true }));
    row.addEventListener("dragover", (event) => {
      if (event.dataTransfer.types.includes("application/x-def-pairing-right")) {
        event.preventDefault();
        row.classList.add("is-drop-target");
      }
    });
    row.addEventListener("dragleave", () => {
      row.classList.remove("is-drop-target");
    });
    row.addEventListener("drop", (event) => {
      event.preventDefault();
      row.classList.remove("is-drop-target");
      const rightId = Number(
        event.dataTransfer.getData("application/x-def-pairing-right")
      );
      if (Number.isInteger(rightId)) {
        assignPair(left.id, rightId);
      }
    });

    const leftCell = createFileCell(left, "left");
    const link = createElement(
      "div",
      `pair-link${pair ? "" : " is-empty"}`
    );
    if (pair) {
      link.append(
        createIcon(pair.locked ? "lock" : "arrow-left-right"),
        createElement("span", "", `${pair.score.toFixed(0)}%`)
      );
    } else {
      link.append(createIcon("move-right"));
    }

    const rightCell = createFileCell(
      right || { id: -1, name: "", width: 0, height: 0, size: 0 },
      "right",
      !right
    );
    if (right) {
      rightCell.draggable = true;
      rightCell.title = "拖动到另一行以交换配对";
      rightCell.addEventListener("dragstart", (event) => {
        event.dataTransfer.effectAllowed = "move";
        event.dataTransfer.setData(
          "application/x-def-pairing-right",
          String(right.id)
        );
      });

      const actions = createElement("div", "row-actions");
      const lockButton = createElement("button", "icon-button");
      lockButton.type = "button";
      lockButton.title = pair.locked ? "解除锁定" : "锁定配对";
      lockButton.append(createIcon(pair.locked ? "lock" : "lock-open"));
      lockButton.addEventListener("click", (event) => {
        event.stopPropagation();
        toggleLock(left.id);
      });

      const clearButton = createElement("button", "icon-button");
      clearButton.type = "button";
      clearButton.title = "解除配对";
      clearButton.append(createIcon("unlink"));
      clearButton.addEventListener("click", (event) => {
        event.stopPropagation();
        clearPair(left.id);
      });
      actions.append(lockButton, clearButton);
      rightCell.append(actions);
    }

    row.append(leftCell, link, rightCell);
    elements.pairingList.append(row);
  }
  updateIcons();
}

function selectedCandidateList() {
  const left = leftItem(state.selectedLeftId);
  return left?.candidates || [];
}

function renderCandidates() {
  elements.candidateList.replaceChildren();
  const candidates = selectedCandidateList();
  elements.candidateCount.textContent = String(candidates.length);
  elements.candidateEmpty.hidden = candidates.length > 0;
  elements.candidateList.hidden = candidates.length === 0;

  for (const candidate of candidates) {
    const item = rightItem(candidate.id);
    if (!item) {
      continue;
    }
    const occupied = pairForRight(item.id);
    const card = createElement(
      "button",
      `candidate-card${occupied ? " is-assigned" : ""}`
    );
    card.type = "button";
    card.draggable = true;
    card.title = occupied ? "已配对，点击可移动" : "点击配对";
    card.addEventListener("click", () => {
      if (state.selectedLeftId !== null) {
        assignPair(state.selectedLeftId, item.id, candidate.score);
      }
    });
    card.addEventListener("dragstart", (event) => {
      event.dataTransfer.effectAllowed = "move";
      event.dataTransfer.setData(
        "application/x-def-pairing-right",
        String(item.id)
      );
    });

    const image = document.createElement("img");
    image.alt = "";
    image.loading = "lazy";
    image.src = previewUrl("right", item.id, 0);
    card.append(
      image,
      createElement("strong", "", item.name),
      createElement("span", "", `${candidate.score.toFixed(0)}%`)
    );
    elements.candidateList.append(card);
  }
  updateIcons();
}

function contactFrameCount(item) {
  return item?.previewCount || 0;
}

function renderContactStrip(container, item, side) {
  container.replaceChildren();
  if (!item || !item.previewCount) {
    return;
  }
  for (let frame = 0; frame < item.previewCount; frame += 1) {
    const button = createElement(
      "button",
      `contact-frame${
        frame === state.previewFrame % item.previewCount ? " is-active" : ""
      }`
    );
    button.type = "button";
    button.title = item.animation
      ? `代表帧 ${item.previewFrames?.[frame] ?? frame}`
      : item.name;
    const image = document.createElement("img");
    image.alt = "";
    image.loading = "lazy";
    image.src = previewUrl(side, item.id, frame);
    button.append(image);
    button.addEventListener("click", () => {
      state.previewFrame = frame;
      stopPlayback();
      renderPreview();
    });
    container.append(button);
  }
}

function currentPreviewPair() {
  const left = leftItem(state.selectedLeftId);
  const pair = left ? pairForLeft(left.id) : null;
  const right = pair ? rightItem(pair.rightId) : null;
  return { left, right, pair };
}

function drawContained(context, image, size) {
  if (!image.complete || !image.naturalWidth || !image.naturalHeight) {
    return null;
  }
  const scale = Math.min(
    size / image.naturalWidth,
    size / image.naturalHeight
  );
  const width = image.naturalWidth * scale;
  const height = image.naturalHeight * scale;
  const x = (size - width) / 2;
  const y = (size - height) / 2;
  context.drawImage(image, x, y, width, height);
  return { x, y, width, height };
}

function updateDiff() {
  if (state.previewMode !== "diff") {
    elements.diffCanvas.hidden = true;
    return;
  }
  elements.diffCanvas.hidden = false;
  const size = elements.diffCanvas.width;
  const context = elements.diffCanvas.getContext("2d", {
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
  const left = drawContained(leftContext, elements.previewLeft, size);
  const right = drawContained(rightContext, elements.previewRight, size);
  if (!left || !right) {
    return;
  }
  const leftPixels = leftContext.getImageData(0, 0, size, size);
  const rightPixels = rightContext.getImageData(0, 0, size, size);
  const output = context.createImageData(size, size);
  for (let index = 0; index < output.data.length; index += 4) {
    const red = Math.abs(
      leftPixels.data[index] - rightPixels.data[index]
    );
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
    const difference = Math.min(255, Math.round((red + green + blue) / 3 * 1.8));
    output.data[index] = 255;
    output.data[index + 1] = Math.max(70, 255 - difference);
    output.data[index + 2] = Math.max(30, 120 - Math.round(difference / 2));
    output.data[index + 3] = Math.min(255, alpha);
  }
  context.putImageData(output, 0, 0);
}

function updatePreviewImages(left, right) {
  const leftFrame = left?.previewCount
    ? state.previewFrame % left.previewCount
    : 0;
  const rightFrame = right?.previewCount
    ? state.previewFrame % right.previewCount
    : 0;
  elements.previewLeft.src = left
    ? previewUrl("left", left.id, leftFrame)
    : "";
  elements.previewRight.src = right
    ? previewUrl("right", right.id, rightFrame)
    : "";
  elements.previewLeftName.textContent = left?.name || "-";
  elements.previewRightName.textContent = right?.name || "-";
  elements.previewLeft.onload = updateDiff;
  elements.previewRight.onload = updateDiff;
}

function renderPreview() {
  const { left, right, pair } = currentPreviewPair();
  elements.previewTitle.textContent =
    left && right ? `${left.name} ↔ ${right.name}` : left?.name || "未选择";
  elements.lockPairButton.disabled = !pair;
  elements.lockPairButton.classList.toggle("is-active", Boolean(pair?.locked));
  elements.lockPairButton.title = pair?.locked ? "解除锁定" : "锁定当前配对";
  elements.lockPairButton.replaceChildren(
    createIcon(pair?.locked ? "lock" : "lock-open")
  );

  updatePreviewImages(left, right);
  renderCandidates();

  const frameCount = Math.max(
    contactFrameCount(left),
    contactFrameCount(right)
  );
  const frame = frameCount > 0 ? state.previewFrame % frameCount : 0;
  elements.frameSlider.max = String(Math.max(0, frameCount - 1));
  elements.frameSlider.value = String(frame);
  elements.frameSlider.disabled = frameCount <= 1;
  elements.frameLabel.textContent = frameCount > 0
    ? `${frame + 1} / ${frameCount}`
    : "0 / 0";
  elements.contactMeta.textContent = left?.animation || right?.animation
    ? `${left?.sourceFrameCount || 0} / ${right?.sourceFrameCount || 0} 原始帧`
    : "";

  renderContactStrip(elements.leftContact, left, "left");
  renderContactStrip(elements.rightContact, right, "right");
  elements.comparisonStage.dataset.mode = state.previewMode;
  updateDiff();
  updateIcons();
}

function renderAll() {
  state.rendering = true;
  renderSourceList();
  renderPairingTable();
  renderPreview();
  state.rendering = false;
  updateIcons();
}

function removeRightAssignment(rightId) {
  const existing = pairForRight(rightId);
  if (existing) {
    state.pairs.delete(existing.leftId);
    return existing.leftId;
  }
  return null;
}

function assignPair(leftId, rightId, suppliedScore = null) {
  const left = leftItem(leftId);
  const right = rightItem(rightId);
  if (!left || !right) {
    return;
  }
  const current = pairForLeft(leftId);
  if (current?.locked) {
    showToast("当前配对已锁定", true);
    return;
  }
  const occupied = pairForRight(rightId);
  if (occupied && occupied.leftId !== leftId) {
    const occupiedPair = pairForLeft(occupied.leftId);
    if (occupiedPair?.locked) {
      showToast("目标文件属于已锁定配对", true);
      return;
    }
    state.pairs.delete(occupied.leftId);
  }

  const candidate = left.candidates?.find((item) => item.id === rightId);
  state.pairs.set(leftId, {
    rightId,
    score:
      suppliedScore ??
      candidate?.score ??
      current?.score ??
      0,
    locked: false,
  });
  state.selectedLeftId = leftId;
  markDirty();
  renderAll();
}

function clearPair(leftId) {
  const pair = pairForLeft(leftId);
  if (!pair) {
    return;
  }
  if (pair.locked) {
    showToast("请先解除锁定", true);
    return;
  }
  state.pairs.delete(leftId);
  markDirty();
  renderAll();
}

function toggleLock(leftId) {
  const pair = pairForLeft(leftId);
  if (!pair) {
    return;
  }
  pair.locked = !pair.locked;
  markDirty();
  renderAll();
}

function resetToInitialPairs() {
  state.pairs = new Map(
    [...state.initialPairs].map(([leftId, pair]) => [
      leftId,
      { ...pair },
    ])
  );
  markDirty();
  renderAll();
  showToast("已恢复自动配对结果");
}

function pairPayload() {
  const result = [];
  for (const [leftId, pair] of state.pairs) {
    const left = leftItem(leftId);
    const right = rightItem(pair.rightId);
    if (left && right) {
      result.push({
        left: left.name,
        right: right.name,
        score: pair.score,
        locked: Boolean(pair.locked),
      });
    }
  }
  return result;
}

async function savePairs(options = {}) {
  clearTimeout(state.saveTimer);
  state.saveTimer = null;
  if (!state.leftItems.length || state.rendering) {
    return;
  }
  setSaveStatus("saving", "保存中");
  try {
    const payload = await readJson(await api("api/pairs", {
      method: "POST",
      body: JSON.stringify({ pairs: pairPayload() }),
    }));
    state.dirty = false;
    state.pairingsPath = payload.path || state.pairingsPath;
    elements.savePath.textContent = state.pairingsPath
      ? `保存至 ${state.pairingsPath}`
      : "";
    setSaveStatus("saved", "已自动保存");
    if (!options.silent) {
      showToast(`已保存 ${payload.count} 组配对`);
    }
  } catch (error) {
    setSaveStatus("error", "保存失败");
    showToast(error.message, true);
  }
}

function scheduleSave() {
  if (state.rendering) {
    return;
  }
  clearTimeout(state.saveTimer);
  state.saveTimer = setTimeout(() => {
    void savePairs({ silent: true });
  }, SAVE_DELAY);
}

function markDirty() {
  state.dirty = true;
  setSaveStatus("saving", "待保存");
  elements.saveButton.disabled = false;
  scheduleSave();
}

function stopPlayback() {
  state.playing = false;
  clearInterval(state.playTimer);
  state.playTimer = null;
  elements.playButton.classList.remove("is-active");
  elements.playButton.replaceChildren(createIcon("play"));
  updateIcons();
}

function togglePlayback() {
  if (state.playing) {
    stopPlayback();
    return;
  }
  const { left, right } = currentPreviewPair();
  const frameCount = Math.max(
    contactFrameCount(left),
    contactFrameCount(right)
  );
  if (frameCount <= 1) {
    return;
  }
  state.playing = true;
  elements.playButton.classList.add("is-active");
  elements.playButton.replaceChildren(createIcon("pause"));
  state.playTimer = setInterval(() => {
    state.previewFrame = (state.previewFrame + 1) % frameCount;
    renderPreview();
  }, 460);
  updateIcons();
}

async function browseDirectory(side) {
  try {
    const payload = await readJson(await api(
      `api/select-directory/${side}`,
      { method: "POST", body: "{}" }
    ));
    if (payload.path) {
      if (side === "left") {
        elements.leftDirectory.value = payload.path;
      } else {
        elements.rightDirectory.value = payload.path;
      }
    }
  } catch (error) {
    showToast(error.message, true);
  }
}

function setScanning(scanning) {
  elements.scanButton.disabled = scanning;
  elements.leftBrowse.disabled = scanning;
  elements.rightBrowse.disabled = scanning;
  elements.leftDirectory.disabled = scanning;
  elements.rightDirectory.disabled = scanning;
  elements.scanProgress.hidden = !scanning;
  if (scanning) {
    elements.scanButton.replaceChildren(
      createIcon("loader-circle"),
      document.createTextNode("扫描中")
    );
  } else {
    elements.scanButton.replaceChildren(
      createIcon("scan-search"),
      document.createTextNode("扫描并配对")
    );
  }
  updateIcons();
}

function updateProgress(value) {
  const progress = Math.max(0, Math.min(100, Number(value || 0)));
  elements.progressBar.style.width = `${progress}%`;
  elements.progressLabel.textContent = `${progress}%`;
}

async function pollScan() {
  clearTimeout(state.scanTimer);
  try {
    const status = await readJson(await api("api/status"));
    updateProgress(status.progress);
    if (status.scanning) {
      state.scanTimer = setTimeout(pollScan, 320);
      return;
    }
    setScanning(false);
    if (status.error) {
      setSaveStatus("error", "扫描失败");
      showToast(status.error, true);
      return;
    }
    await loadData();
    showToast("扫描和自动配对完成");
  } catch (error) {
    setScanning(false);
    setSaveStatus("error", "扫描失败");
    showToast(error.message, true);
  }
}

async function startScan() {
  const leftDirectory = elements.leftDirectory.value.trim();
  const rightDirectory = elements.rightDirectory.value.trim();
  if (!leftDirectory || !rightDirectory) {
    showToast("请选择两个目录", true);
    return;
  }
  stopPlayback();
  setScanning(true);
  updateProgress(0);
  setSaveStatus("", "正在扫描");
  try {
    await readJson(await api("api/scan", {
      method: "POST",
      body: JSON.stringify({ leftDirectory, rightDirectory }),
    }));
    void pollScan();
  } catch (error) {
    setScanning(false);
    setSaveStatus("error", "扫描失败");
    showToast(error.message, true);
  }
}

function loadPairingData(data) {
  state.leftItems = Array.isArray(data.leftItems) ? data.leftItems : [];
  state.rightItems = Array.isArray(data.rightItems) ? data.rightItems : [];
  state.pairingsPath = data.pairingsPath || "";
  state.pairs = new Map();
  for (const pair of data.pairs || []) {
    state.pairs.set(Number(pair.leftId), {
      rightId: Number(pair.rightId),
      score: Number(pair.score || 0),
      locked: Boolean(pair.locked),
    });
  }
  state.initialPairs = new Map(
    [...state.pairs].map(([leftId, pair]) => [leftId, { ...pair }])
  );
  state.selectedLeftId = state.leftItems[0]?.id ?? null;
  state.previewFrame = 0;
  stopPlayback();
  elements.leftDirectory.value = data.leftDirectory || "";
  elements.rightDirectory.value = data.rightDirectory || "";
  elements.savePath.textContent = state.pairingsPath
    ? `保存至 ${state.pairingsPath}`
    : "";
  elements.scanButton.disabled = false;
  elements.resetButton.disabled = state.leftItems.length === 0;
  elements.saveButton.disabled = state.leftItems.length === 0;
  if (state.leftItems.length) {
    setSaveStatus("saved", "已载入");
  }
  renderAll();
}

async function loadData() {
  try {
    const data = await readJson(await api("api/data"));
    loadPairingData(data);
    return data;
  } catch (error) {
    setSaveStatus("error", "载入失败");
    showToast(error.message, true);
    return null;
  }
}

function bindEvents() {
  elements.scanButton.addEventListener("click", () => void startScan());
  elements.leftBrowse.addEventListener("click", () => void browseDirectory("left"));
  elements.rightBrowse.addEventListener("click", () => void browseDirectory("right"));
  elements.saveButton.addEventListener("click", () => void savePairs());
  elements.resetButton.addEventListener("click", resetToInitialPairs);
  elements.searchInput.addEventListener("input", () => {
    state.search = elements.searchInput.value;
    renderSourceList();
    renderPairingTable();
  });

  elements.filterControls.addEventListener("click", (event) => {
    const button = event.target.closest("button[data-filter]");
    if (!button) {
      return;
    }
    state.filter = button.dataset.filter;
    for (const candidate of elements.filterControls.querySelectorAll("button")) {
      candidate.classList.toggle("is-active", candidate === button);
    }
    renderSourceList();
    renderPairingTable();
  });

  elements.previewModes.addEventListener("click", (event) => {
    const button = event.target.closest("button[data-mode]");
    if (!button) {
      return;
    }
    state.previewMode = button.dataset.mode;
    for (const candidate of elements.previewModes.querySelectorAll("button")) {
      candidate.classList.toggle("is-active", candidate === button);
    }
    renderPreview();
  });

  elements.frameSlider.addEventListener("input", () => {
    state.previewFrame = Number(elements.frameSlider.value);
    stopPlayback();
    renderPreview();
  });
  elements.playButton.addEventListener("click", togglePlayback);
  elements.lockPairButton.addEventListener("click", () => {
    if (state.selectedLeftId !== null) {
      toggleLock(state.selectedLeftId);
    }
  });

  document.addEventListener("keydown", (event) => {
    if (
      event.target instanceof HTMLInputElement
      || event.target instanceof HTMLTextAreaElement
    ) {
      return;
    }
    if (event.key === "ArrowDown" || event.key === "ArrowUp") {
      event.preventDefault();
      const items = filteredLeftItems();
      if (!items.length) {
        return;
      }
      const current = items.findIndex((item) => item.id === state.selectedLeftId);
      const delta = event.key === "ArrowDown" ? 1 : -1;
      const next = Math.max(
        0,
        Math.min(items.length - 1, (current < 0 ? 0 : current) + delta)
      );
      setSelectedLeft(items[next].id, { scrollTable: true, force: true });
    }
  });

  window.addEventListener("beforeunload", () => {
    clearTimeout(state.scanTimer);
    clearInterval(state.playTimer);
  });
}

async function initialize() {
  bindEvents();
  await loadData();
  if (!state.leftItems.length) {
    setSaveStatus("", "等待扫描");
  }
  updateIcons();
}

void initialize();
