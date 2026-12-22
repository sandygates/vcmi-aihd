const STORAGE_KEY = "avw-frame-reviewer-v1";
const BACKUP_STORAGE_KEY = `${STORAGE_KEY}-backup`;
const CONFLICT_STORAGE_KEY = `${STORAGE_KEY}-conflict`;
const UI_STORAGE_PREFIX = `${STORAGE_KEY}-ui:`;
const API_BASE = window.location.pathname.replace(/\/$/, "");
const DEF_PAIRING_API = "/mapping/def-pairing";
const LAUNCH_PARAMS = new URLSearchParams(window.location.search);
const REQUESTED_MAPPING = LAUNCH_PARAMS.get("mapping") || "";
const REQUESTED_MOD = LAUNCH_PARAMS.get("mod") || "data";
const REQUESTED_CONFIG = LAUNCH_PARAMS.get("config") || "";
const REQUESTED_LEFT_ID = Number.parseInt(
  LAUNCH_PARAMS.get("leftId") || "",
  10,
);
const REQUESTED_RIGHT_ID = Number.parseInt(
  LAUNCH_PARAMS.get("rightId") || "",
  10,
);
const REQUESTED_LEFT_NAME = (LAUNCH_PARAMS.get("leftName") || "").trim();
const REQUESTED_RIGHT_NAME = (LAUNCH_PARAMS.get("rightName") || "").trim();
const REQUESTED_LEFT_FRAME_INDEX = Number.parseInt(
  LAUNCH_PARAMS.get("leftFrameIndex") || "",
  10,
);

function defPairingUrl(
  endpoint,
  mod = REQUESTED_MOD,
  config = REQUESTED_CONFIG,
  mapping = REQUESTED_MAPPING,
) {
  const params = new URLSearchParams();
  params.set("mod", mod || "data");
  if (config) {
    params.set("config", config);
  }
  if (mapping) {
    params.set("mapping", mapping);
  }
  return `${DEF_PAIRING_API}/${endpoint}?${params.toString()}`;
}
const CANDIDATE_GROUP_NAMES = [
  "MOVING",
  "MOUSEON",
  "HOLDING",
  "HITTED",
  "DEFENCE",
  "DEATH",
  "DEATH_RANGED",
  "TURN_L",
  "TURN_R",
  "UNUSED_9",
  "UNUSED_10",
  "ATTACK_UP",
  "ATTACK_FRONT",
  "ATTACK_DOWN",
  "SHOOT_UP",
  "SHOOT_FRONT",
  "SHOOT_DOWN",
  "SPECIAL_UP",
  "SPECIAL_FRONT",
  "SPECIAL_DOWN",
  "MOVE_START",
  "MOVE_END",
];
const MAPPING_RULE = {
  version: 1,
  description: "扫描结果可由用户拖拽调整，并保存到工程配置。",
};
const DISPLAY_MAX_WIDTH = 140;
const DISPLAY_MAX_HEIGHT = 126;
const CANDIDATE_MAX_WIDTH = 132;
const CANDIDATE_MAX_HEIGHT = 108;
const FOREGROUND_CROP_CONCURRENCY = 12;
const displayScaleCache = new Map();
const mapDisplayScaleCache = new Map();
const pinnedCandidateGroups = new Map();
const loadedImageCache = new Map();

const elements = {
  select: document.getElementById("creature-select"),
  saveStatus: document.getElementById("save-status"),
  savePath: document.getElementById("save-path"),
  summary: document.getElementById("creature-summary"),
  mappingStrip: document.getElementById("mapping-strip"),
  mappingCount: document.getElementById("mapping-count"),
  candidateGroups: document.getElementById("candidate-groups"),
  candidateCount: document.getElementById("candidate-count"),
  previousButton: document.getElementById("previous-button"),
  nextButton: document.getElementById("next-button"),
  scanButton: document.getElementById("scan-button"),
  resetButton: document.getElementById("reset-button"),
  patternButton: document.getElementById("pattern-button"),
  exportButton: document.getElementById("export-button"),
  toast: document.getElementById("toast"),
};

let data = null;
let savedState = loadSavedState();
let selectedCreatureId = Number(savedState.selectedCreatureId);
let stateRevision = Number(savedState.revision) || 0;
let pickedCandidate = null;
let toastTimer = null;
let animationFrameIndex = 0;
let animationCreatureId = null;
let animationTimer = null;
let animationPlaying = false;
let animationViews = [];
let groupAnimationViews = [];
let groupAnimationTimer = null;
let pendingAutosavePayload = null;
let autosaveInFlight = false;
let autosavePromise = null;
let autosaveRetryTimer = null;
let explicitSaveNoticePending = false;
let fileStateLoaded = false;
let fileDirty = false;
let reloadGenericInFlight = false;
let imageLoadInFlight = false;
let pointerDragCandidate = null;
let suppressCandidateClick = false;
let genericContext = null;
let uiStateHydrated = false;
let uiStateSaveTimer = null;
let pendingRestoredUiState = null;

function uiStorageKey() {
  const scope = REQUESTED_MAPPING
    ? `${REQUESTED_MOD}:${REQUESTED_MAPPING}:${Number.isFinite(REQUESTED_LEFT_ID) ? REQUESTED_LEFT_ID : ""}${Number.isFinite(REQUESTED_LEFT_FRAME_INDEX) ? `:f${REQUESTED_LEFT_FRAME_INDEX}` : ""}`
    : `avw:${REQUESTED_MOD}`;
  return `${UI_STORAGE_PREFIX}${scope}`;
}

function loadUiState() {
  try {
    const raw = localStorage.getItem(uiStorageKey());
    if (!raw) {
      return null;
    }
    const parsed = JSON.parse(raw);
    return parsed && typeof parsed === "object" ? parsed : null;
  } catch {
    return null;
  }
}

function saveUiState() {
  window.clearTimeout(uiStateSaveTimer);
  uiStateSaveTimer = null;
  if (!uiStateHydrated) {
    return;
  }
  try {
    const pinned = {};
    for (const [creatureId, groupId] of pinnedCandidateGroups.entries()) {
      pinned[String(creatureId)] = groupId;
    }
    localStorage.setItem(uiStorageKey(), JSON.stringify({
      selectedCreatureId: Number.isInteger(selectedCreatureId)
        ? selectedCreatureId
        : null,
      pinnedGroups: pinned,
      scrollY: Math.max(0, Math.round(window.scrollY || 0)),
      mappingStripScrollLeft: Math.max(
        0,
        Math.round(elements.mappingStrip?.scrollLeft || 0)
      ),
    }));
  } catch {
    // Ignore storage failures.
  }
}

function scheduleUiStateSave() {
  window.clearTimeout(uiStateSaveTimer);
  uiStateSaveTimer = window.setTimeout(saveUiState, 120);
}

function hydrateUiStateBeforeRender() {
  const saved = loadUiState();
  pendingRestoredUiState = saved;
  if (saved?.pinnedGroups && typeof saved.pinnedGroups === "object") {
    pinnedCandidateGroups.clear();
    for (const [creatureKey, groupId] of Object.entries(saved.pinnedGroups)) {
      const creatureNum = Number(creatureKey);
      const groupNum = Number(groupId);
      if (Number.isInteger(creatureNum) && Number.isInteger(groupNum)) {
        pinnedCandidateGroups.set(creatureNum, groupNum);
      }
    }
  }
  uiStateHydrated = true;
}

function applyRestoredScrollState() {
  const saved = pendingRestoredUiState;
  pendingRestoredUiState = null;
  if (!saved) {
    return;
  }
  window.requestAnimationFrame(() => {
    if (Number.isFinite(saved.mappingStripScrollLeft) && elements.mappingStrip) {
      elements.mappingStrip.scrollLeft = Math.max(0, saved.mappingStripScrollLeft);
    }
    if (Number.isFinite(saved.scrollY) && saved.scrollY > 0) {
      window.scrollTo(0, Math.max(0, saved.scrollY));
    }
  });
}

const ANIMATION_INTERVAL_MS = 160;

function parseSavedState(value) {
  try {
    const parsed = JSON.parse(value || "{}");
    return {
      selectedCreatureId: parsed.selectedCreatureId,
      overrides: parsed.overrides && typeof parsed.overrides === "object"
        ? parsed.overrides
        : {},
      savedAt: typeof parsed.savedAt === "string" ? parsed.savedAt : "",
      revision: Number(parsed.revision) || 0,
    };
  } catch {
    return null;
  }
}

function loadSavedState() {
  const candidates = [
    parseSavedState(localStorage.getItem(STORAGE_KEY)),
    parseSavedState(localStorage.getItem(BACKUP_STORAGE_KEY)),
  ].filter(Boolean);
  if (candidates.length === 0) {
    return { overrides: {} };
  }

  candidates.sort((left, right) => {
    const leftTime = Date.parse(left.savedAt);
    const rightTime = Date.parse(right.savedAt);
    return (Number.isNaN(rightTime) ? 0 : rightTime) - (Number.isNaN(leftTime) ? 0 : leftTime);
  });
  return candidates[0];
}

function stateFromFileResult(result) {
  const payload = result?.payload;
  const savedCreatures = Array.isArray(payload?.creatures)
    ? payload.creatures
    : payload?.resources;
  if (!result?.exists || !payload || !Array.isArray(savedCreatures)) {
    return null;
  }

  const overrides = {};
  for (const creature of savedCreatures) {
    if (!Number.isInteger(creature.creatureId) || !Array.isArray(creature.mappings)) {
      continue;
    }
    const mappings = {};
    for (const mapping of creature.mappings) {
      if (!Number.isInteger(mapping.mapFrame)) {
        continue;
      }
      if (mapping.source === null) {
        mappings[mapping.mapFrame] = null;
      } else if (
        Number.isInteger(mapping.source?.group)
        && Number.isInteger(mapping.source?.frame)
      ) {
        mappings[mapping.mapFrame] = {
          group: mapping.source.group,
          frame: mapping.source.frame,
        };
      }
    }
    overrides[creature.creatureId] = mappings;
  }

  return {
    overrides,
    selectedCreatureId: payload.selectedCreatureId,
    savedAt: result.savedAt || payload.savedAt || "",
    revision: Number(result.revision ?? payload.revision) || 0,
    filePath: result.relativePath || result.path || "",
  };
}

function mirrorStateToLocal(savedAt) {
  const serialized = JSON.stringify({
    version: 2,
    revision: stateRevision,
    savedAt,
    selectedCreatureId,
    overrides: savedState.overrides,
  });
  localStorage.setItem(STORAGE_KEY, serialized);
  localStorage.setItem(BACKUP_STORAGE_KEY, serialized);
}

function updateSaveStatus(savedAt = null, error = null, filePath = null, saving = false) {
  elements.saveStatus.classList.toggle("is-error", Boolean(error));
  elements.saveStatus.classList.toggle("is-dirty", Boolean(saving));
  if (error) {
    elements.saveStatus.textContent = "文件保存失败";
    return;
  }
  if (saving) {
    elements.saveStatus.textContent = "正在保存…";
    if (filePath) {
      elements.savePath.textContent = `文件：${filePath}`;
    }
    return;
  }

  const timestamp = savedAt ? new Date(savedAt).toLocaleTimeString("zh-CN", {
    hour12: false,
    hour: "2-digit",
    minute: "2-digit",
    second: "2-digit",
  }) : "";
  elements.saveStatus.textContent = timestamp ? `已保存 ${timestamp}` : "已保存";
  if (filePath) {
    elements.savePath.textContent = `文件：${filePath}`;
  }
}

function markStateChanged() {
  fileDirty = true;
  let storedRevision = 0;
  try {
    const parsed = JSON.parse(localStorage.getItem(STORAGE_KEY) || "{}");
    storedRevision = Number(parsed.revision) || 0;
  } catch {
    storedRevision = 0;
  }
  stateRevision = Math.max(Date.now(), stateRevision + 1, storedRevision + 1);
}

function buildExportPayload() {
  if (genericContext) {
    return buildGenericPairsPayload();
  }
  return {
    count: data.creatures.length,
    revision: stateRevision,
    selectedCreatureId,
    mappingRule: MAPPING_RULE,
    creatures: data.creatures.map((creature) => ({
      creatureId: creature.id,
      creature: creature.name,
      mapAnimation: creature.mapAnimation,
      combatAnimation: creature.combatAnimation,
      horizontalFlip: creature.horizontalFlip,
      mappings: creature.mapFrames.map((mapFrame) => ({
        mapFrame: mapFrame.mapFrame,
        duplicateMapFrames: mapFrame.mapFrames,
        source: effectiveMapping(creature, mapFrame),
      })),
    })),
  };
}

async function fetchGenericSelection(mod, config, mapping) {
  const selectUrl = defPairingUrl("api/select-mapping", mod, config, mapping);
  const response = await fetch(selectUrl, {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify({ name: mapping }),
  });
  const payload = await response.json().catch(() => ({}));
  if (!response.ok || payload.ok === false) {
    throw new Error(payload.error || `HTTP ${response.status}`);
  }
  return payload.data || {};
}

async function flushFileSave() {
  if (autosaveInFlight) {
    return autosavePromise || true;
  }

  autosaveInFlight = true;
  let lastSaveOk = true;
  autosavePromise = (async () => {
    while (pendingAutosavePayload) {
      let payload = pendingAutosavePayload;
      pendingAutosavePayload = null;
      const notifyExplicit = explicitSaveNoticePending;
      explicitSaveNoticePending = false;
      try {
        let freshSelection = null;
        if (genericContext) {
          try {
            freshSelection = await fetchGenericSelection(
              genericContext.mod,
              genericContext.config,
              genericContext.mapping,
            );
          } catch {
            freshSelection = null;
          }
          payload = buildGenericPairsPayload(freshSelection);
        }
        const saveUrl = genericContext
          ? defPairingUrl(
            "api/pairs",
            genericContext.mod,
            genericContext.config,
            genericContext.mapping,
          )
          : `${API_BASE}/api/mappings`;
        const response = await fetch(saveUrl, {
          method: "POST",
          headers: { "Content-Type": "application/json" },
          body: JSON.stringify(payload),
        });
        const result = await response.json().catch(() => ({}));
        if (!response.ok || !result.ok) {
          if (response.status === 409) {
            localStorage.setItem(CONFLICT_STORAGE_KEY, JSON.stringify(payload));
            const conflictError = new Error(result.error || "revision conflict");
            updateSaveStatus(null, conflictError);
            showToast(`保存失败：${conflictError.message}`);
            lastSaveOk = false;
            return false;
          }
          throw new Error(result.error || `HTTP ${response.status}`);
        }
        if (autosaveRetryTimer !== null) {
          window.clearTimeout(autosaveRetryTimer);
          autosaveRetryTimer = null;
        }
        if (genericContext) {
          if (freshSelection) {
            syncGenericContextSelection(freshSelection, payload.pairs);
          }
          if (!pendingAutosavePayload) {
            fileDirty = false;
          }
          genericContext.savedAt = result.savedAt || new Date().toISOString();
          updateSaveStatus(
            genericContext.savedAt,
            null,
            result.path || genericContext.filePath,
          );
          if (notifyExplicit) {
            showToast("已保存到配置");
          }
          continue;
        }
        if (Number(result.revision) > stateRevision) {
          stateRevision = Number(result.revision);
        }
        if (!pendingAutosavePayload) {
          fileDirty = false;
        }
        mirrorStateToLocal(result.savedAt);
        updateSaveStatus(result.savedAt, null, result.relativePath || result.path);
        if (notifyExplicit) {
          showToast("已保存到配置");
        }
      } catch (error) {
        lastSaveOk = false;
        if (!pendingAutosavePayload) {
          pendingAutosavePayload = payload;
        }
        updateSaveStatus(null, error);
        if (notifyExplicit) {
          showToast(`保存失败：${error.message}`);
        }
        autosaveRetryTimer = window.setTimeout(() => {
          autosaveRetryTimer = null;
          void flushFileSave();
        }, 2000);
        break;
      }
    }
    return lastSaveOk;
  })();

  try {
    return await autosavePromise;
  } finally {
    autosaveInFlight = false;
    autosavePromise = null;
  }
}

function queueFileSave() {
  if (!data || !fileDirty) {
    return Promise.resolve(true);
  }
  pendingAutosavePayload = buildExportPayload();
  if (autosaveRetryTimer !== null) {
    window.clearTimeout(autosaveRetryTimer);
    autosaveRetryTimer = null;
  }
  return flushFileSave();
}

function flushOnPageHide() {
  persistState();
  if (data && fileStateLoaded && fileDirty && navigator.sendBeacon) {
    const payload = new Blob(
      [JSON.stringify(buildExportPayload())],
      { type: "application/json" },
    );
    const saveUrl = genericContext
      ? defPairingUrl(
        "api/pairs",
        genericContext.mod,
        genericContext.config,
        genericContext.mapping,
      )
      : `${API_BASE}/api/mappings`;
    navigator.sendBeacon(saveUrl, payload);
  }
}

function persistState() {
  const savedAt = new Date().toISOString();
  if (genericContext) {
    if (fileStateLoaded && fileDirty) {
      updateSaveStatus(null, null, genericContext.filePath, true);
      return queueFileSave();
    }
    genericContext.savedAt = savedAt;
    updateSaveStatus(savedAt, null, genericContext.filePath);
    return Promise.resolve(true);
  }

  try {
    mirrorStateToLocal(savedAt);
    if (!localStorage.getItem(STORAGE_KEY) || !localStorage.getItem(BACKUP_STORAGE_KEY)) {
      throw new Error("localStorage verification failed");
    }
    updateSaveStatus(savedAt);
  } catch (error) {
    updateSaveStatus(null, error);
  }
  if (fileStateLoaded && fileDirty) {
    return queueFileSave();
  }
  return Promise.resolve(true);
}

function currentCreature() {
  if (!data?.creatures?.length) {
    return null;
  }
  return data.creatures.find((creature) => creature.id === selectedCreatureId)
    || data.creatures[0];
}

function currentCreatureIndex() {
  if (!currentCreature()) {
    return -1;
  }
  return data.creatures.findIndex((creature) => creature.id === currentCreature().id);
}

function creatureOverrides(creature) {
  return savedState.overrides[creature.id] || {};
}

function mapFrameKey(mapFrame) {
  return String(mapFrame.key ?? mapFrame.mapFrame);
}

function effectiveMapping(creature, mapFrame) {
  const overrides = creatureOverrides(creature);
  const key = mapFrameKey(mapFrame);
  if (Object.prototype.hasOwnProperty.call(overrides, key)) {
    return overrides[key];
  }
  return mapFrame.current;
}

function genericFrameReference(item, frameIndex) {
  const reference = item?.frames?.[frameIndex];
  return {
    group: Number(reference?.group ?? 0),
    frame: Number(reference?.frame ?? frameIndex),
  };
}

function genericImageUrl(item, frameIndex) {
  const reference = genericFrameReference(item, frameIndex);
  const resource = `${item.resourcePath}*${reference.group}_${reference.frame}`;
  return `/api/images/${encodeURIComponent(genericContext.mod)}/${encodeURIComponent(resource)}?variant=original`;
}

function buildGenericCreature(context) {
  const { leftItem, rightItem, animation, pairs } = context;
  const singleLeftFrameIndex = Number.isInteger(context.singleLeftFrameIndex)
    ? context.singleLeftFrameIndex
    : null;
  const leftFrames = Array.isArray(leftItem.frames) && leftItem.frames.length
    ? leftItem.frames
    : [{ group: 0, frame: 0 }];
  const rightFrames = Array.isArray(rightItem.frames) && rightItem.frames.length
    ? rightItem.frames
    : [{ group: 0, frame: 0 }];
  const leftHashes = Array.isArray(leftItem.frameHashes)
    ? leftItem.frameHashes
    : [];
  const rightHashes = Array.isArray(rightItem.frameHashes)
    ? rightItem.frameHashes
    : [];
  const relatedPairs = pairs.filter((pair) => {
    if (Number(pair.leftId) !== Number(leftItem.id)) {
      return false;
    }
    if (singleLeftFrameIndex !== null) {
      return Number(pair.leftFrameIndex) === singleLeftFrameIndex;
    }
    return Number(pair.rightId) === Number(rightItem.id);
  });

  const mapFrames = [];
  const targetByHash = new Map();
  if (singleLeftFrameIndex !== null) {
    const safeIndex = Math.max(0, Math.min(leftFrames.length - 1, singleLeftFrameIndex));
    const reference = genericFrameReference(leftItem, safeIndex);
    const hash = leftHashes[safeIndex] || `index:${safeIndex}`;
    const matchedPair = relatedPairs.find(
      (pair) => Number(pair.leftFrameIndex) === safeIndex
        && Number(pair.rightId) === Number(rightItem.id),
    ) || relatedPairs[0] || null;
    const sourceIndex = matchedPair ? Number(matchedPair.rightFrameIndex) : -1;
    mapFrames.push({
      key: `${reference.group}:${reference.frame}`,
      mapFrame: reference.frame,
      mapGroup: reference.group,
      mapFrames: [reference.frame],
      entries: [{
        group: reference.group,
        frame: reference.frame,
        frameIndex: safeIndex,
      }],
      hash,
      mapAsset: genericImageUrl(leftItem, safeIndex),
      width: Math.max(1, Number(leftItem.width) || 1),
      height: Math.max(1, Number(leftItem.height) || 1),
      isIdle: false,
      current: (
        matchedPair
        && Number(matchedPair.rightId) === Number(rightItem.id)
        && sourceIndex >= 0
        && sourceIndex < rightFrames.length
      )
        ? genericFrameReference(rightItem, sourceIndex)
        : null,
    });
  } else {
    for (let index = 0; index < leftFrames.length; ++index) {
      const reference = genericFrameReference(leftItem, index);
      const hash = leftHashes[index] || `index:${index}`;
      let mapFrame = targetByHash.get(hash);
      if (!mapFrame) {
        mapFrame = {
          key: `${reference.group}:${reference.frame}`,
          mapFrame: reference.frame,
          mapGroup: reference.group,
          mapFrames: [],
          entries: [],
          hash,
          mapAsset: genericImageUrl(leftItem, index),
          width: Math.max(1, Number(leftItem.width) || 1),
          height: Math.max(1, Number(leftItem.height) || 1),
          isIdle: false,
          current: null,
        };
        targetByHash.set(hash, mapFrame);
        mapFrames.push(mapFrame);
      }
      mapFrame.mapFrames.push(reference.frame);
      mapFrame.entries.push({
        group: reference.group,
        frame: reference.frame,
        frameIndex: index,
      });
    }
    if (mapFrames.length) {
      const idle = mapFrames.reduce((best, candidate) => {
        return candidate.mapFrames.length > best.mapFrames.length ? candidate : best;
      }, mapFrames[0]);
      idle.isIdle = true;
    }
    for (const pair of relatedPairs) {
      const targetIndex = Number(pair.leftFrameIndex);
      const sourceIndex = Number(pair.rightFrameIndex);
      if (
        targetIndex < 0
        || targetIndex >= leftFrames.length
        || sourceIndex < 0
        || sourceIndex >= rightFrames.length
      ) {
        continue;
      }
      const hash = leftHashes[targetIndex] || `index:${targetIndex}`;
      const mapFrame = targetByHash.get(hash);
      if (mapFrame && mapFrame.current === null) {
        mapFrame.current = genericFrameReference(rightItem, sourceIndex);
      }
    }
  }

  const occurrencesByHash = new Map();
  for (let index = 0; index < rightFrames.length; ++index) {
    const reference = genericFrameReference(rightItem, index);
    const hash = rightHashes[index] || `index:${index}`;
    if (!occurrencesByHash.has(hash)) {
      occurrencesByHash.set(hash, []);
    }
    occurrencesByHash.get(hash).push({
      index,
      group: reference.group,
      frame: reference.frame,
    });
  }
  const framesByGroup = new Map();
  for (let index = 0; index < rightFrames.length; ++index) {
    const reference = genericFrameReference(rightItem, index);
    const hash = rightHashes[index] || `index:${index}`;
    const duplicates = (occurrencesByHash.get(hash) || [])
      .filter((occurrence) => occurrence.index !== index)
      .map((occurrence) => ({
        group: occurrence.group,
        frame: occurrence.frame,
      }));
    if (!framesByGroup.has(reference.group)) {
      framesByGroup.set(reference.group, []);
    }
    framesByGroup.get(reference.group).push({
      frame: reference.frame,
      hash,
      width: Math.max(1, Number(rightItem.width) || 1),
      height: Math.max(1, Number(rightItem.height) || 1),
      asset: genericImageUrl(rightItem, index),
      duplicates,
    });
  }
  const candidateGroups = [...framesByGroup.entries()]
    .sort(([leftGroup], [rightGroup]) => leftGroup - rightGroup)
    .map(([group, frames]) => ({
      group,
      name: CANDIDATE_GROUP_NAMES[group] || String(group),
      frames,
    }));

  const horizontalFlip = singleLeftFrameIndex !== null
    ? Boolean(relatedPairs[0]?.process?.flipX)
    : (Boolean(animation?.process?.flipX)
      || relatedPairs.some((pair) => Boolean(pair.process?.flipX)));
  const mapAnimation = leftItem.name.replace(/\.DEF$/i, "");
  const combatAnimation = rightItem.name.replace(/\.DEF$/i, "");
  const singleRef = singleLeftFrameIndex !== null
    ? genericFrameReference(leftItem, Math.max(0, Math.min(leftFrames.length - 1, singleLeftFrameIndex)))
    : null;
  return {
    id: singleLeftFrameIndex !== null ? singleLeftFrameIndex : leftItem.id,
    name: singleRef ? `${mapAnimation} #${singleRef.frame}` : mapAnimation,
    mapAnimation: singleRef ? `${mapAnimation} ${singleRef.group}:${singleRef.frame}` : mapAnimation,
    combatAnimation,
    combatGroup: candidateGroups[0]?.group ?? 0,
    status: "ok",
    score: Number(animation?.score ?? 1),
    directionConfidence: 1,
    horizontalFlip,
    singleFrame: singleLeftFrameIndex !== null,
    singleLeftFrameIndex,
    flags: [],
    configOnly: false,
    mapFrames,
    candidateGroups,
  };
}

function findGenericSingleFrame(
  selection,
  { leftName = "", rightName = "", leftId = NaN, rightId = NaN, leftFrameIndex = NaN } = {},
) {
  const leftItems = selection.leftItems || [];
  const rightItems = selection.rightItems || [];
  const leftById = new Map(leftItems.map((item) => [Number(item.id), item]));
  const rightById = new Map(rightItems.map((item) => [Number(item.id), item]));
  const pairs = selection.pairs || [];

  const targetLeftName = normalizeDefBaseName(leftName);
  const targetRightName = normalizeDefBaseName(rightName);
  let leftItem = null;
  if (targetLeftName) {
    leftItem = leftItems.find(
      (item) => normalizeDefBaseName(item.name) === targetLeftName,
    ) || null;
  }
  if (!leftItem && Number.isFinite(leftId)) {
    leftItem = leftById.get(Number(leftId)) || null;
  }
  if (!leftItem) {
    return {
      animation: null,
      leftItems,
      rightItems,
      leftItem: null,
      rightItem: null,
      singleLeftFrameIndex: null,
      singleFrameEntries: [],
    };
  }

  const singleFrameEntries = pairs
    .filter((pair) => Number(pair.leftId) === Number(leftItem.id))
    .map((pair) => {
      const right = rightById.get(Number(pair.rightId));
      if (!right || Number(right.sourceFrameCount || right.frames?.length || 0) <= 1) {
        return null;
      }
      const ref = genericFrameReference(leftItem, Number(pair.leftFrameIndex));
      return {
        leftFrameIndex: Number(pair.leftFrameIndex),
        group: ref.group,
        frame: ref.frame,
        rightId: Number(right.id),
        rightName: right.name,
        flipX: Boolean(pair.process?.flipX),
        score: Number(pair.score ?? 1),
        process: pair.process || {},
      };
    })
    .filter(Boolean)
    .sort((a, b) => a.leftFrameIndex - b.leftFrameIndex);

  let resolvedIndex = Number.isInteger(leftFrameIndex) ? leftFrameIndex : NaN;
  let matchedEntry = Number.isInteger(resolvedIndex)
    ? singleFrameEntries.find((entry) => entry.leftFrameIndex === resolvedIndex) || null
    : null;
  if (!Number.isInteger(resolvedIndex)) {
    matchedEntry = singleFrameEntries[0] || null;
    resolvedIndex = matchedEntry ? matchedEntry.leftFrameIndex : 0;
  }

  let rightItem = matchedEntry
    ? rightById.get(Number(matchedEntry.rightId)) || null
    : null;
  if (!rightItem && targetRightName) {
    rightItem = rightItems.find(
      (item) => normalizeDefBaseName(item.name) === targetRightName,
    ) || null;
  }
  if (!rightItem && Number.isFinite(rightId)) {
    rightItem = rightById.get(Number(rightId)) || null;
  }

  return {
    animation: rightItem
      ? {
          leftId: Number(leftItem.id),
          rightId: Number(rightItem.id),
          score: Number(matchedEntry?.score ?? 1),
          process: matchedEntry?.process || {},
        }
      : null,
    leftItems,
    rightItems,
    leftItem,
    rightItem,
    singleLeftFrameIndex: resolvedIndex,
    singleFrameEntries,
  };
}

function normalizeDefBaseName(name) {
  return String(name || "").trim().replace(/\.def$/i, "").toUpperCase();
}

function findGenericAnimation(
  selection,
  { leftName = "", rightName = "", leftId = NaN, rightId = NaN } = {},
) {
  const leftItems = selection.leftItems || [];
  const rightItems = selection.rightItems || [];
  const leftById = new Map(leftItems.map((item) => [Number(item.id), item]));
  const rightById = new Map(rightItems.map((item) => [Number(item.id), item]));
  const animations = selection.animations || [];

  const targetLeftName = normalizeDefBaseName(leftName);
  const targetRightName = normalizeDefBaseName(rightName);
  let animation = null;
  if (targetLeftName) {
    if (targetRightName) {
      animation = animations.find((entry) => {
        const left = leftById.get(Number(entry.leftId));
        const right = rightById.get(Number(entry.rightId));
        return normalizeDefBaseName(left?.name) === targetLeftName
          && normalizeDefBaseName(right?.name) === targetRightName;
      }) || null;
    }
    if (!animation) {
      animation = animations.find((entry) => {
        const left = leftById.get(Number(entry.leftId));
        return normalizeDefBaseName(left?.name) === targetLeftName;
      }) || null;
    }
  }
  if (!animation && Number.isFinite(leftId)) {
    animation = animations.find((entry) => {
      return Number(entry.leftId) === leftId
        && (!Number.isFinite(rightId) || Number(entry.rightId) === rightId);
    }) || null;
  }
  if (!animation && Number.isFinite(leftId)) {
    animation = animations.find((entry) => Number(entry.leftId) === leftId) || null;
  }
  if (!animation && animations.length) {
    animation = animations[0];
  }
  return {
    animation,
    leftItems,
    rightItems,
    leftItem: animation ? leftById.get(Number(animation.leftId)) || null : null,
    rightItem: animation ? rightById.get(Number(animation.rightId)) || null : null,
  };
}

function syncGenericContextSelection(selection, savedPairEntries) {
  if (!genericContext || !selection) {
    return;
  }
  const isSingleFrame = Number.isInteger(genericContext.singleLeftFrameIndex);
  const matched = isSingleFrame
    ? findGenericSingleFrame(selection, {
        leftName: genericContext.leftItem?.name || "",
        rightName: genericContext.rightItem?.name || "",
        leftId: Number(genericContext.leftItem?.id),
        rightId: Number(genericContext.rightItem?.id),
        leftFrameIndex: genericContext.singleLeftFrameIndex,
      })
    : findGenericAnimation(selection, {
        leftName: genericContext.leftItem?.name || "",
        rightName: genericContext.rightItem?.name || "",
        leftId: Number(genericContext.leftItem?.id),
        rightId: Number(genericContext.rightItem?.id),
      });
  const leftItems = matched.leftItems;
  const rightItems = matched.rightItems;
  const leftByName = new Map(
    leftItems.map((item) => [String(item.name || "").toUpperCase(), item]),
  );
  const rightByName = new Map(
    rightItems.map((item) => [String(item.name || "").toUpperCase(), item]),
  );
  const nextPairs = [];
  for (const entry of savedPairEntries || []) {
    const left = leftByName.get(String(entry.left || "").toUpperCase());
    const right = rightByName.get(String(entry.right || "").toUpperCase());
    if (!left || !right) {
      continue;
    }
    nextPairs.push({
      leftId: Number(left.id),
      leftFrameIndex: Number(entry.leftFrameIndex),
      rightId: Number(right.id),
      rightFrameIndex: Number(entry.rightFrameIndex),
      score: Number(entry.score || 0),
      locked: Boolean(entry.locked),
      cutoutMode: entry.cutoutMode || "none",
      process: entry.process || {},
    });
  }
  genericContext.data = { ...selection, pairs: nextPairs };
  genericContext.pairs = nextPairs;
  genericContext.leftItems = leftItems;
  genericContext.rightItems = rightItems;
  if (matched.leftItem) {
    genericContext.leftItem = matched.leftItem;
  }
  if (matched.rightItem) {
    genericContext.rightItem = matched.rightItem;
  }
  if (matched.animation) {
    genericContext.animation = matched.animation;
  }
  if (isSingleFrame && Array.isArray(matched.singleFrameEntries)) {
    genericContext.singleFrameEntries = matched.singleFrameEntries;
  }
}

function buildGenericPairsPayload(selectionOverride = null) {
  const context = genericContext;
  if (!context) {
    return { pairs: [] };
  }
  const sourceData = selectionOverride || context.data;
  const leftItems = sourceData?.leftItems || context.leftItems || [];
  const rightItems = sourceData?.rightItems || context.rightItems || [];
  const leftById = new Map(
    leftItems.map((item) => [Number(item.id), item]),
  );
  const rightById = new Map(
    rightItems.map((item) => [Number(item.id), item]),
  );
  const activeLeftName = normalizeDefBaseName(context.leftItem?.name);
  const activeRightName = normalizeDefBaseName(context.rightItem?.name);
  const activeLeftItem = leftItems.find(
    (item) => normalizeDefBaseName(item.name) === activeLeftName,
  ) || leftById.get(Number(context.leftItem?.id)) || context.leftItem;
  const activeRightItem = rightItems.find(
    (item) => normalizeDefBaseName(item.name) === activeRightName,
  ) || rightById.get(Number(context.rightItem?.id)) || context.rightItem;
  const activeLeftId = Number(activeLeftItem.id);
  const activeRightId = Number(activeRightItem.id);

  const makePairEntry = ({
    left,
    leftFrameIndex,
    right,
    rightFrameIndex,
    score,
    cutoutMode,
    process,
  }) => {
    if (!left || !right || leftFrameIndex < 0 || rightFrameIndex < 0) {
      return null;
    }
    const leftReference = genericFrameReference(left, leftFrameIndex);
    const rightReference = genericFrameReference(right, rightFrameIndex);
    return {
      left: left.name,
      leftFrameIndex,
      leftGroup: leftReference.group,
      leftFrame: leftReference.frame,
      right: right.name,
      rightFrameIndex,
      rightGroup: rightReference.group,
      rightFrame: rightReference.frame,
      score: Number(score || 0),
      locked: false,
      cutoutMode: cutoutMode || "none",
      process: process || {},
    };
  };

  const sourcePairs = sourceData?.pairs || [];
  const isSingleFrame = Number.isInteger(context.singleLeftFrameIndex);
  const singleTargetFrameIndex = isSingleFrame ? context.singleLeftFrameIndex : null;
  const activePairs = [];
  const creature = currentCreature();
  if (creature) {
    const existingForActive = sourcePairs.filter((pair) => {
      if (Number(pair.leftId) !== activeLeftId) {
        return false;
      }
      if (isSingleFrame) {
        return Number(pair.leftFrameIndex) === singleTargetFrameIndex;
      }
      return Number(pair.rightId) === activeRightId;
    });
    const existingByFrame = new Map(
      existingForActive.map((pair) => [Number(pair.leftFrameIndex), pair]),
    );
    const templatePair = existingForActive[0] || null;
    const defaultAlgorithm = String(
      sourceData?.documentProcess?.algorithm || "",
    ).trim();
    const defaultCutoutMode = defaultAlgorithm.startsWith("special.")
      ? "builtin"
      : "none";

    for (const mapFrame of creature.mapFrames) {
      const mapping = effectiveMapping(creature, mapFrame);
      if (!mapping) {
        continue;
      }
      for (const entry of mapFrame.entries || []) {
        const rightFrameIndex = (activeRightItem.frames || []).findIndex(
          (reference) => {
            return Number(reference.group ?? 0) === Number(mapping.group)
              && Number(reference.frame ?? 0) === Number(mapping.frame);
          },
        );
        if (rightFrameIndex < 0) {
          continue;
        }
        const existing = existingByFrame.get(Number(entry.frameIndex));
        const process = { ...(existing?.process || templatePair?.process || {}) };
        if (
          isSingleFrame
          && existing
          && (
            Number(existing.rightId) !== activeRightId
            || Number(existing.rightFrameIndex) !== rightFrameIndex
          )
        ) {
          delete process.crop;
        }
        if (creature.horizontalFlip) {
          process.flipX = true;
        }
        const pairEntry = makePairEntry({
          left: activeLeftItem,
          leftFrameIndex: Number(entry.frameIndex),
          right: activeRightItem,
          rightFrameIndex,
          score: existing?.score ?? templatePair?.score ?? context.animation?.score ?? 1,
          cutoutMode: existing?.cutoutMode || templatePair?.cutoutMode || defaultCutoutMode,
          process,
        });
        if (pairEntry) {
          activePairs.push(pairEntry);
        }
      }
    }
  }

  // Insert updated entries at the original position so item IDs do not shift on reload.
  const payload = [];
  let insertedActive = false;
  for (const pair of sourcePairs) {
    const matchesTarget = isSingleFrame
      ? (Number(pair.leftId) === activeLeftId
        && Number(pair.leftFrameIndex) === singleTargetFrameIndex)
      : Number(pair.leftId) === activeLeftId;
    if (matchesTarget) {
      if (!insertedActive) {
        payload.push(...activePairs);
        insertedActive = true;
      }
      continue;
    }
    const pairEntry = makePairEntry({
      left: leftById.get(Number(pair.leftId)),
      leftFrameIndex: Number(pair.leftFrameIndex),
      right: rightById.get(Number(pair.rightId)),
      rightFrameIndex: Number(pair.rightFrameIndex),
      score: pair.score,
      cutoutMode: pair.cutoutMode,
      process: pair.process,
    });
    if (pairEntry) {
      payload.push(pairEntry);
    }
  }
  if (!insertedActive) {
    payload.push(...activePairs);
  }
  return {
    mapping: context.mapping || "",
    pairs: payload,
  };
}

function candidateLookup(creature) {
  const lookup = new Map();
  for (const group of creature.candidateGroups) {
    for (const frame of group.frames) {
      lookup.set(`${group.group}:${frame.frame}`, {
        ...frame,
        group: group.group,
        groupName: group.name,
      });
    }
  }
  return lookup;
}

function showToast(message) {
  window.clearTimeout(toastTimer);
  elements.toast.textContent = message;
  elements.toast.classList.add("is-visible");
  toastTimer = window.setTimeout(() => {
    elements.toast.classList.remove("is-visible");
  }, 1600);
}

function createBadge(text, className = "") {
  const badge = document.createElement("span");
  badge.className = `badge ${className}`.trim();
  badge.textContent = text;
  return badge;
}

function renderCreatureOptions() {
  if (genericContext?.singleFrameEntries?.length) {
    const baseName = (genericContext.leftItem?.name || "").replace(/\.DEF$/i, "");
    elements.select.disabled = false;
    const fragment = document.createDocumentFragment();
    for (const entry of genericContext.singleFrameEntries) {
      const option = document.createElement("option");
      option.value = String(entry.leftFrameIndex);
      const rightLabel = (entry.rightName || "").replace(/\.DEF$/i, "");
      const flipTag = entry.flipX ? " · 镜像" : "";
      option.textContent = `${String(entry.frame).padStart(3, "0")} · ${baseName} ${entry.group}:${entry.frame} → ${rightLabel}${flipTag}`;
      fragment.append(option);
    }
    elements.select.replaceChildren(fragment);
    elements.select.value = String(genericContext.singleLeftFrameIndex);
    return;
  }
  elements.select.disabled = !data.creatures?.length;
  const fragment = document.createDocumentFragment();
  for (const creature of data.creatures) {
    const option = document.createElement("option");
    option.value = String(creature.id);
    option.textContent = `${String(creature.id).padStart(3, "0")} · ${creature.name} · ${creature.mapAnimation}`;
    fragment.append(option);
  }
  elements.select.replaceChildren(fragment);
  elements.select.value = String(selectedCreatureId);
}

function renderSummary(creature) {
  const fragment = document.createDocumentFragment();
  const name = document.createElement("span");
  name.className = "summary-name";
  name.textContent = creature.singleFrame
    ? creature.name
    : `${String(creature.id).padStart(3, "0")} ${creature.name}`;
  fragment.append(name);
  fragment.append(createBadge(creature.mapAnimation));
  fragment.append(createBadge(
    creature.singleFrame
      ? `${creature.combatAnimation} · 共 ${creature.candidateGroups.length} 组`
      : `${creature.combatAnimation} · group ${creature.combatGroup}`,
  ));
  fragment.append(createBadge(
    creature.singleFrame
      ? "单帧映射：点击或拖拽候选帧替换"
      : "规则：0→g2#0 · i→g1#i",
    "good",
  ));
  fragment.append(createBadge(`score ${creature.score.toFixed(3)}`));
  if (creature.patternSummary) {
    const similarity = Math.round(creature.patternSummary.meanSimilarity * 100);
    const delta = Math.round(creature.patternSummary.activeDelta * 100);
    const deltaLabel = delta > 0 ? `+${delta}%` : `${delta}%`;
    fragment.append(createBadge(
      `规律 ${similarity}% · ${deltaLabel}`,
      delta >= 2 ? "good" : delta <= -2 ? "warn" : "",
    ));
  }
  if (creature.horizontalFlip) {
    fragment.append(createBadge("高分帧水平镜像"));
  }
  if (creature.configOnly) {
    fragment.append(createBadge("配置映射", "good"));
  }
  if (creature.status === "ok") {
    fragment.append(createBadge("自动检查：OK", "good"));
  } else if (creature.status === "caution") {
    fragment.append(createBadge("自动检查：需关注", "warn"));
  }
  elements.summary.replaceChildren(fragment);
}

function loadImageElement(url) {
  if (!url) {
    return Promise.resolve(null);
  }
  if (loadedImageCache.has(url)) {
    return loadedImageCache.get(url);
  }
  const promise = new Promise((resolve) => {
    const image = new Image();
    image.decoding = "async";
    image.onload = () => {
      if (image.naturalWidth > 0 && image.naturalHeight > 0) {
        resolve(image);
      } else {
        loadedImageCache.delete(url);
        resolve(null);
      }
    };
    image.onerror = () => {
      loadedImageCache.delete(url);
      resolve(null);
    };
    image.src = url;
  });
  loadedImageCache.set(url, promise);
  return promise;
}

async function runWithConcurrency(items, concurrency, worker) {
  const limit = Math.max(1, Math.min(concurrency, items.length));
  let cursor = 0;
  const tasks = Array.from({ length: limit }, async () => {
    while (cursor < items.length) {
      const currentIndex = cursor++;
      await worker(items[currentIndex], currentIndex);
    }
  });
  await Promise.all(tasks);
}

function computeAlphaBounds(image, canvas, ctx) {
  const width = image.naturalWidth || image.width;
  const height = image.naturalHeight || image.height;
  if (width <= 0 || height <= 0) {
    return null;
  }
  if (canvas.width !== width || canvas.height !== height) {
    canvas.width = width;
    canvas.height = height;
  } else {
    ctx.clearRect(0, 0, width, height);
  }
  ctx.drawImage(image, 0, 0);
  let pixels;
  try {
    pixels = ctx.getImageData(0, 0, width, height).data;
  } catch {
    return null;
  }

  let left = width;
  let top = height;
  let right = -1;
  let bottom = -1;
  for (let y = 0; y < height; ++y) {
    const rowOffset = y * width * 4;
    for (let x = 0; x < width; ++x) {
      if (pixels[rowOffset + x * 4 + 3] === 0) {
        continue;
      }
      if (x < left) left = x;
      if (x > right) right = x;
      if (y < top) top = y;
      if (y > bottom) bottom = y;
    }
  }
  if (right < left || bottom < top) {
    return null;
  }
  return {
    left,
    top,
    right,
    bottom,
    imageWidth: width,
    imageHeight: height,
  };
}

function computePaddedUnionCrop(boundsList) {
  let left = Infinity;
  let top = Infinity;
  let right = -1;
  let bottom = -1;
  let imageWidth = 0;
  let imageHeight = 0;
  for (const bounds of boundsList) {
    if (!bounds) {
      continue;
    }
    if (bounds.left < left) left = bounds.left;
    if (bounds.top < top) top = bounds.top;
    if (bounds.right > right) right = bounds.right;
    if (bounds.bottom > bottom) bottom = bounds.bottom;
    imageWidth = Math.max(imageWidth, bounds.imageWidth);
    imageHeight = Math.max(imageHeight, bounds.imageHeight);
  }
  if (right < left || bottom < top || imageWidth <= 0 || imageHeight <= 0) {
    return null;
  }

  const contentWidth = right - left + 1;
  const contentHeight = bottom - top + 1;
  const padding = Math.max(2, Math.round(Math.max(contentWidth, contentHeight) * 0.04));
  const cropLeft = Math.max(0, left - padding);
  const cropTop = Math.max(0, top - padding);
  const cropRight = Math.min(imageWidth - 1, right + padding);
  const cropBottom = Math.min(imageHeight - 1, bottom + padding);
  return {
    x: cropLeft,
    y: cropTop,
    width: cropRight - cropLeft + 1,
    height: cropBottom - cropTop + 1,
  };
}

function cropFrameCollection(
  frames,
  keyPrefix,
  getAsset,
  setAsset,
  imageByKey,
  boundsByKey,
  cropCanvas,
  cropCtx,
) {
  const boundsList = [];
  for (const frame of frames) {
    const key = `${keyPrefix}:${frame.hash || getAsset(frame)}`;
    const bounds = boundsByKey.get(key);
    if (bounds) {
      boundsList.push(bounds);
    }
  }
  const crop = computePaddedUnionCrop(boundsList);
  if (!crop) {
    return;
  }

  const croppedAssetByKey = new Map();
  for (const frame of frames) {
    const key = `${keyPrefix}:${frame.hash || getAsset(frame)}`;
    const image = imageByKey.get(key);
    if (!image) {
      continue;
    }
    const naturalWidth = image.naturalWidth || image.width;
    const naturalHeight = image.naturalHeight || image.height;
    const isFullImage = crop.x === 0
      && crop.y === 0
      && crop.width === naturalWidth
      && crop.height === naturalHeight;
    if (isFullImage) {
      frame.width = naturalWidth;
      frame.height = naturalHeight;
      continue;
    }

    let croppedAsset = croppedAssetByKey.get(key);
    if (croppedAsset === undefined) {
      if (cropCanvas.width !== crop.width || cropCanvas.height !== crop.height) {
        cropCanvas.width = crop.width;
        cropCanvas.height = crop.height;
      } else {
        cropCtx.clearRect(0, 0, crop.width, crop.height);
      }
      cropCtx.drawImage(
        image,
        crop.x,
        crop.y,
        crop.width,
        crop.height,
        0,
        0,
        crop.width,
        crop.height,
      );
      try {
        croppedAsset = cropCanvas.toDataURL("image/png");
      } catch {
        croppedAsset = null;
      }
      croppedAssetByKey.set(key, croppedAsset);
    }
    if (croppedAsset) {
      setAsset(frame, croppedAsset);
      frame.width = crop.width;
      frame.height = crop.height;
    }
  }
}

async function cropGenericCreatureFrames(creature) {
  if (!creature) {
    return;
  }
  const scratchCanvas = document.createElement("canvas");
  const scratchCtx = scratchCanvas.getContext("2d", { willReadFrequently: true });
  const cropCanvas = document.createElement("canvas");
  const cropCtx = cropCanvas.getContext("2d");
  if (!scratchCtx || !cropCtx) {
    return;
  }

  const urlByKey = new Map();
  for (const mapFrame of creature.mapFrames || []) {
    if (!mapFrame.mapAsset) {
      continue;
    }
    const key = `map:${mapFrame.hash || mapFrame.mapAsset}`;
    if (!urlByKey.has(key)) {
      urlByKey.set(key, mapFrame.mapAsset);
    }
  }
  for (const group of creature.candidateGroups || []) {
    for (const frame of group.frames || []) {
      if (!frame.asset) {
        continue;
      }
      const key = `combat:${frame.hash || frame.asset}`;
      if (!urlByKey.has(key)) {
        urlByKey.set(key, frame.asset);
      }
    }
  }

  const entries = [...urlByKey.entries()];
  const imageByKey = new Map();
  await runWithConcurrency(entries, FOREGROUND_CROP_CONCURRENCY, async ([key, url]) => {
    const image = await loadImageElement(url);
    if (image) {
      imageByKey.set(key, image);
    }
  });

  const boundsByKey = new Map();
  for (const [key, image] of imageByKey.entries()) {
    const bounds = computeAlphaBounds(image, scratchCanvas, scratchCtx);
    if (bounds) {
      boundsByKey.set(key, bounds);
    }
  }

  cropFrameCollection(
    creature.mapFrames || [],
    "map",
    (frame) => frame.mapAsset,
    (frame, asset) => {
      frame.mapAsset = asset;
    },
    imageByKey,
    boundsByKey,
    cropCanvas,
    cropCtx,
  );
  for (const group of creature.candidateGroups || []) {
    cropFrameCollection(
      group.frames || [],
      "combat",
      (frame) => frame.asset,
      (frame, asset) => {
        frame.asset = asset;
      },
      imageByKey,
      boundsByKey,
      cropCanvas,
      cropCtx,
    );
  }

  displayScaleCache.delete(creature.id);
  mapDisplayScaleCache.delete(creature.id);
}

function displayScale(creature) {
  if (displayScaleCache.has(creature.id)) {
    return displayScaleCache.get(creature.id);
  }

  let maxWidth = 1;
  let maxHeight = 1;
  const frames = [];
  for (const group of creature.candidateGroups) {
    frames.push(...group.frames);
  }
  if (frames.length === 0) {
    frames.push(...creature.mapFrames);
  }
  for (const frame of frames) {
    maxWidth = Math.max(maxWidth, Number(frame.width) || 1);
    maxHeight = Math.max(maxHeight, Number(frame.height) || 1);
  }

  const scale = Math.min(DISPLAY_MAX_WIDTH / maxWidth, DISPLAY_MAX_HEIGHT / maxHeight);
  displayScaleCache.set(creature.id, scale);
  return scale;
}

function mappedCombatDisplayScale(creature, lookup) {
  let maxWidth = 0;
  let maxHeight = 0;
  for (const mapFrame of creature.mapFrames || []) {
    const mapping = effectiveMapping(creature, mapFrame);
    if (!mapping) {
      continue;
    }
    const source = lookup.get(`${mapping.group}:${mapping.frame}`);
    if (!source) {
      continue;
    }
    maxWidth = Math.max(maxWidth, Number(source.width) || 1);
    maxHeight = Math.max(maxHeight, Number(source.height) || 1);
  }
  if (maxWidth <= 0 || maxHeight <= 0) {
    return displayScale(creature);
  }
  return Math.min(DISPLAY_MAX_WIDTH / maxWidth, DISPLAY_MAX_HEIGHT / maxHeight);
}

function candidateGroupDisplayScale(group) {
  let maxWidth = 1;
  let maxHeight = 1;
  for (const frame of group.frames || []) {
    maxWidth = Math.max(maxWidth, Number(frame.width) || 1);
    maxHeight = Math.max(maxHeight, Number(frame.height) || 1);
  }
  return Math.min(CANDIDATE_MAX_WIDTH / maxWidth, CANDIDATE_MAX_HEIGHT / maxHeight);
}

function mapDisplayScale(creature) {
  if (mapDisplayScaleCache.has(creature.id)) {
    return mapDisplayScaleCache.get(creature.id);
  }

  let maxWidth = 1;
  let maxHeight = 1;
  for (const frame of creature.mapFrames) {
    maxWidth = Math.max(maxWidth, Number(frame.width) || 1);
    maxHeight = Math.max(maxHeight, Number(frame.height) || 1);
  }

  const scale = Math.min(DISPLAY_MAX_WIDTH / maxWidth, DISPLAY_MAX_HEIGHT / maxHeight);
  mapDisplayScaleCache.set(creature.id, scale);
  return scale;
}

function makeSpriteImage(asset, alt, frame = null, scale = null, role = "", mirrored = false) {
  if (!asset) {
    const placeholder = document.createElement("span");
    placeholder.className = "sprite-placeholder";
    placeholder.textContent = frame
      ? `#${frame.frame ?? frame.mapFrame ?? "?"}`
      : "?";
    placeholder.title = alt;
    placeholder.setAttribute("aria-label", alt);
    placeholder.classList.toggle("sprite-mirrored", mirrored);
    return placeholder;
  }

  const image = document.createElement("img");
  image.src = asset;
  image.alt = alt;
  image.loading = "lazy";
  image.draggable = false;
  if (frame && scale !== null) {
    const width = Math.max(1, Math.round(frame.width * scale));
    const height = Math.max(1, Math.round(frame.height * scale));
    image.width = width;
    image.height = height;
    image.style.width = `${width}px`;
    image.style.height = `${height}px`;
    image.dataset.sourceWidth = String(frame.width);
    image.dataset.sourceHeight = String(frame.height);
    image.dataset.displayScale = String(scale);
    image.dataset.displayRole = role;
    image.dataset.mirrored = String(mirrored);
    image.classList.toggle("sprite-mirrored", mirrored);
  }
  return image;
}

function createAnimationColumn(creature, mapScale, combatScale, extraClass = "") {
  const frames = animationFrames(creature);
  const column = document.createElement("article");
  column.className = `mapping-column animation-column ${extraClass}`.trim();

  const heading = document.createElement("div");
  heading.className = "frame-heading";
  const title = document.createElement("strong");
  title.textContent = "动画";
  const frameBadge = createBadge(`${frames.length} 帧`);
  heading.append(title, frameBadge);

  const mapCard = document.createElement("div");
  mapCard.className = "frame-card";
  mapCard.setAttribute("aria-label", "低分动画");

  const arrow = document.createElement("div");
  arrow.className = "mapping-arrow";
  arrow.innerHTML = '<i data-lucide="arrow-down" aria-hidden="true"></i>';

  const combatCard = document.createElement("div");
  combatCard.className = "drop-slot";
  combatCard.setAttribute("aria-label", "高分映射动画");

  const label = document.createElement("div");
  label.className = "mapping-label";
  const sourceId = document.createElement("span");
  sourceId.className = "source-id";
  sourceId.textContent = "同步预览";
  const position = document.createElement("span");
  position.className = "animation-position";
  label.append(sourceId, position);

  const controls = document.createElement("div");
  controls.className = "animation-play-controls";
  const toggle = document.createElement("button");
  toggle.type = "button";
  toggle.className = "button button-primary animation-play-button";
  toggle.disabled = frames.length < 2;
  controls.append(toggle);

  column.append(heading, mapCard, arrow, combatCard, label, controls);
  const view = {
    creature,
    frames,
    frameBadge,
    mapCard,
    combatCard,
    toggle,
    position,
    mapScale,
    combatScale,
  };
  animationViews.push(view);
  toggle.addEventListener("click", toggleAnimation);
  return column;
}

function renderMapping(creature) {
  animationViews = [];
  const lookup = candidateLookup(creature);
  const mapScale = mapDisplayScale(creature);
  const combatScale = mappedCombatDisplayScale(creature, lookup);
  const fragment = document.createDocumentFragment();
  const overrides = creatureOverrides(creature);
  if (!creature.singleFrame) {
    fragment.append(createAnimationColumn(creature, mapScale, combatScale));
  }

  for (const mapFrame of creature.mapFrames) {
    const mapping = effectiveMapping(creature, mapFrame);
    const changed = Object.prototype.hasOwnProperty.call(
      overrides,
      mapFrameKey(mapFrame),
    );
    const column = document.createElement("article");
    column.className = "mapping-column";

    const heading = document.createElement("div");
    heading.className = "frame-heading";
    const number = document.createElement("strong");
    number.textContent = `地图 #${mapFrame.mapFrame}`;
    heading.append(number);
    heading.append(createBadge(mapFrame.isIdle ? "idle" : `×${mapFrame.mapFrames.length}`));

    const mapCard = document.createElement("div");
    mapCard.className = "frame-card";
    mapCard.append(makeSpriteImage(
      mapFrame.mapAsset,
      `地图帧 ${mapFrame.mapFrame}`,
      mapFrame,
      mapScale,
      "map",
    ));

    const arrow = document.createElement("div");
    arrow.className = "mapping-arrow";
    arrow.innerHTML = '<i data-lucide="arrow-down" aria-hidden="true"></i>';

    const slot = document.createElement("button");
    slot.type = "button";
    slot.className = `drop-slot${changed ? " is-modified" : ""}${mapping ? "" : " is-empty"}`;
    slot.dataset.mapFrame = mapFrameKey(mapFrame);
    slot.setAttribute("aria-label", mapping
      ? `地图帧 ${mapFrame.mapFrame}，当前战斗帧组 ${mapping.group} 帧 ${mapping.frame}`
      : `地图帧 ${mapFrame.mapFrame}，未映射`);

    if (mapping) {
      const source = lookup.get(`${mapping.group}:${mapping.frame}`);
      if (source) {
        slot.append(makeSpriteImage(
          source.asset,
          `战斗帧组 ${mapping.group} 帧 ${mapping.frame}`,
          source,
          combatScale,
          "combat",
          creature.horizontalFlip,
        ));
      }
    } else {
      slot.textContent = "原图 / 未映射";
    }

    slot.addEventListener("dragover", (event) => {
      event.preventDefault();
      slot.classList.add("is-over");
    });
    slot.addEventListener("dragleave", () => {
      slot.classList.remove("is-over");
    });
    slot.addEventListener("drop", (event) => {
      event.preventDefault();
      slot.classList.remove("is-over");
      const candidate = parseCandidateData(event.dataTransfer.getData("text/plain"));
      if (candidate) {
        applyMapping(creature, mapFrame, candidate);
      }
    });
    slot.addEventListener("click", () => {
      if (pickedCandidate) {
        applyMapping(creature, mapFrame, pickedCandidate);
      }
    });
    if (mapping) {
      const candidateKey = `${mapping.group}:${mapping.frame}`;
      const setCandidateHighlight = (highlighted) => {
        const relatedKeys = new Set([candidateKey]);
        const source = lookup.get(candidateKey);
        for (const duplicate of source?.duplicates || []) {
          relatedKeys.add(`${duplicate.group}:${duplicate.frame}`);
        }
        for (const candidate of elements.candidateGroups.querySelectorAll(".candidate-card")) {
          candidate.classList.toggle(
            "is-mapping-peer",
            relatedKeys.has(candidate.dataset.candidate),
          );
        }
      };
      slot.addEventListener("mouseenter", () => setCandidateHighlight(true));
      slot.addEventListener("mouseleave", () => setCandidateHighlight(false));
      slot.addEventListener("focus", () => setCandidateHighlight(true));
      slot.addEventListener("blur", () => setCandidateHighlight(false));
    }

    const label = document.createElement("div");
    label.className = "mapping-label";
    const sourceId = document.createElement("span");
    sourceId.className = "source-id";
    sourceId.textContent = mapping
      ? `g${mapping.group} · #${mapping.frame}`
      : "未映射";
    label.append(sourceId);
    if (
      mapFrame.pattern
      && mapping
      && mapping.group === mapFrame.pattern.group
      && mapping.frame === mapFrame.pattern.frame
    ) {
      const similarity = Math.round(mapFrame.pattern.similarity * 100);
      label.append(createBadge(
        `${similarity}%`,
        similarity >= 75 ? "good" : similarity < 45 ? "warn" : "",
      ));
    }
    if (changed) {
      label.append(createBadge("已修改", "warn"));
    }

    column.append(heading, mapCard, arrow, slot, label);
    fragment.append(column);
  }

  elements.mappingStrip.replaceChildren(fragment);
  elements.mappingCount.textContent = creature.singleFrame
    ? "单帧映射（1 帧）"
    : `${creature.mapFrames.length} 个去重帧`;
  if (window.lucide) {
    window.lucide.createIcons({ attrs: { width: 15, height: 15 } });
  }
}

function animationFrames(creature) {
  const movingFrames = creature.mapFrames.filter((frame) => !frame.isIdle);
  return movingFrames.length > 0 ? movingFrames : creature.mapFrames;
}

function updateAnimationToggle() {
  for (const animationView of animationViews) {
    animationView.toggle.replaceChildren();
    const icon = document.createElement("i");
    icon.dataset.lucide = animationPlaying ? "pause" : "play";
    icon.setAttribute("aria-hidden", "true");
    const label = document.createElement("span");
    label.textContent = animationPlaying ? "暂停" : "播放";
    animationView.toggle.append(icon, label);
    animationView.toggle.setAttribute(
      "aria-label",
      animationPlaying ? "暂停动画" : "播放动画",
    );
  }
  if (window.lucide) {
    window.lucide.createIcons({ attrs: { width: 16, height: 16 } });
  }
}

function stopAnimation() {
  if (animationTimer !== null) {
    window.clearInterval(animationTimer);
    animationTimer = null;
  }
  animationPlaying = false;
  updateAnimationToggle();
}

function renderAnimationFrame(creature, frames = animationFrames(creature)) {
  if (frames.length === 0) {
    for (const animationView of animationViews) {
      animationView.mapCard.textContent = "无动画帧";
      animationView.combatCard.textContent = "无动画帧";
      animationView.position.textContent = "0 / 0";
    }
    return;
  }

  animationFrameIndex = Math.min(animationFrameIndex, frames.length - 1);
  const mapFrame = frames[animationFrameIndex];
  const mapping = effectiveMapping(creature, mapFrame);
  const lookup = candidateLookup(creature);
  const source = mapping ? lookup.get(`${mapping.group}:${mapping.frame}`) : null;

  for (const animationView of animationViews) {
    animationView.mapCard.replaceChildren(makeSpriteImage(
      mapFrame.mapAsset,
      `动画低分地图帧 ${mapFrame.mapFrame}`,
      mapFrame,
      animationView.mapScale,
      "animation-map",
    ));

    if (source) {
      animationView.combatCard.replaceChildren(makeSpriteImage(
        source.asset,
        `动画高分帧组 ${mapping.group} 帧 ${mapping.frame}`,
        source,
        animationView.combatScale,
        "animation-combat",
        creature.horizontalFlip,
      ));
      animationView.combatCard.setAttribute(
        "aria-label",
        `高分映射动画，组 ${mapping.group} 帧 ${mapping.frame}`,
      );
    } else {
      const unmapped = document.createElement("span");
      unmapped.className = "unmapped";
      unmapped.textContent = "未映射";
      animationView.combatCard.replaceChildren(unmapped);
      animationView.combatCard.setAttribute("aria-label", "高分映射动画，未映射");
    }

    animationView.mapCard.setAttribute(
      "aria-label",
      `低分动画，地图帧 ${mapFrame.mapFrame}`,
    );
    animationView.position.textContent = `${animationFrameIndex + 1} / ${frames.length}`;
  }
}

function renderAnimation(creature) {
  if (animationViews.length === 0) {
    return;
  }

  if (animationCreatureId !== creature.id) {
    stopAnimation();
    animationCreatureId = creature.id;
    animationFrameIndex = 0;
  }

  const frames = animationFrames(creature);
  for (const animationView of animationViews) {
    animationView.frames = frames;
    animationView.toggle.disabled = frames.length < 2;
    animationView.frameBadge.textContent = `${frames.length} 帧`;
  }
  renderAnimationFrame(creature, frames);
  updateAnimationToggle();
  startAnimation();
}

function startAnimation() {
  if (animationPlaying || animationViews.length === 0) {
    return;
  }

  const creature = animationViews[0].creature;
  const frames = animationViews[0].frames;
  if (frames.length < 2) {
    return;
  }

  animationPlaying = true;
  updateAnimationToggle();
  animationTimer = window.setInterval(() => {
    animationFrameIndex = (animationFrameIndex + 1) % frames.length;
    renderAnimationFrame(creature, frames);
  }, ANIMATION_INTERVAL_MS);
}

function toggleAnimation() {
  if (animationPlaying) {
    stopAnimation();
    return;
  }
  startAnimation();
}

function candidateGroupsForDisplay(creature) {
  const groups = [...(creature.candidateGroups || [])]
    .sort((left, right) => left.group - right.group)
    .map((group) => {
      const hiddenFrames = new Set();
      const frames = [];
      for (const frame of group.frames) {
        if (hiddenFrames.has(frame.frame)) {
          continue;
        }
        frames.push(frame);
        for (const duplicate of frame.duplicates || []) {
          if (duplicate.group === group.group) {
            hiddenFrames.add(duplicate.frame);
          }
        }
      }
      return { ...group, frames };
    });
  const pinnedGroup = pinnedCandidateGroups.get(creature.id);
  const pinnedIndex = groups.findIndex((group) => group.group === pinnedGroup);
  if (pinnedIndex > 0) {
    groups.unshift(groups.splice(pinnedIndex, 1)[0]);
  }
  return groups;
}

function renderGroupAnimationFrame(view) {
  if (view.frames.length === 0) {
    view.card.textContent = "无动画帧";
    return;
  }

  const frame = view.frames[view.frameIndex % view.frames.length];
  view.card.replaceChildren(makeSpriteImage(
    frame.asset,
    `候选组 ${view.group.group} 动画帧 ${frame.frame}`,
    frame,
    view.scale,
    "group-animation",
    view.creature.horizontalFlip,
  ));
  view.card.setAttribute(
    "aria-label",
    `候选组 ${view.group.group} 动画，帧 ${frame.frame}`,
  );
}

function stopGroupAnimations() {
  if (groupAnimationTimer !== null) {
    window.clearInterval(groupAnimationTimer);
    groupAnimationTimer = null;
  }
}

function startGroupAnimations() {
  stopGroupAnimations();
  if (!groupAnimationViews.some((view) => view.frames.length > 1)) {
    return;
  }

  groupAnimationTimer = window.setInterval(() => {
    for (const view of groupAnimationViews) {
      if (view.frames.length < 2) {
        continue;
      }
      view.frameIndex = (view.frameIndex + 1) % view.frames.length;
      renderGroupAnimationFrame(view);
    }
  }, ANIMATION_INTERVAL_MS);
}

function createGroupAnimationColumn(creature, group, scale) {
  const column = document.createElement("article");
  column.className = "candidate-card group-animation-column";

  const card = document.createElement("div");
  card.className = "candidate-image group-animation-frame";
  card.setAttribute("aria-label", `候选组 ${group.group} 动画`);

  const spacer = document.createElement("span");
  spacer.className = "candidate-footer group-animation-spacer";
  spacer.setAttribute("aria-hidden", "true");

  column.append(card, spacer);
  const view = {
    creature,
    group,
    frames: group.frames,
    frameIndex: 0,
    card,
    scale,
  };
  groupAnimationViews.push(view);
  renderGroupAnimationFrame(view);
  return column;
}

function applyCandidateGroupToMappings(creature, group) {
  const mappings = creatureOverrides(creature);
  markStateChanged();
  const frameCount = Math.min(group.frames.length, creature.mapFrames.length);
  const mapStart = creature.mapFrames.length - frameCount;
  for(let index = 0; index < frameCount; ++index) {
    const mapFrame = creature.mapFrames[mapStart + index];
    const frame = group.frames[index];
    mappings[mapFrameKey(mapFrame)] = {
      group: group.group,
      frame: frame.frame,
    };
  }
  savedState.overrides[creature.id] = mappings;
  pickedCandidate = null;
  persistState();
  render();
  showToast(`已将 group ${group.group} 的 ${frameCount} 帧右对齐填入映射区第二排`);
}

function renderCandidates(creature) {
  const fragment = document.createDocumentFragment();
  const groups = candidateGroupsForDisplay(creature);
  groupAnimationViews = [];
  const used = new Set();
  for (const mapFrame of creature.mapFrames) {
    const mapping = effectiveMapping(creature, mapFrame);
    if (mapping) {
      used.add(`${mapping.group}:${mapping.frame}`);
    }
  }

  let total = 0;
  for (const group of groups) {
    total += group.frames.length;
    const section = document.createElement("section");
    section.className = `candidate-group group-${group.group}`;
    if (pinnedCandidateGroups.get(creature.id) === group.group) {
      section.classList.add("is-pinned");
    }
    const heading = document.createElement("div");
    heading.className = "candidate-group-header";
    const titleButton = document.createElement("button");
    titleButton.type = "button";
    titleButton.className = "candidate-group-title";
    const swatch = document.createElement("span");
    swatch.className = "group-swatch";
    const title = document.createElement("h3");
    title.textContent = `group ${group.group} · ${group.name}`;
    titleButton.append(swatch, title);
    titleButton.setAttribute(
      "aria-label",
      pinnedCandidateGroups.get(creature.id) === group.group
        ? `取消置顶 group ${group.group}`
        : `置顶 group ${group.group}`,
    );
    titleButton.addEventListener("click", () => {
      if (pinnedCandidateGroups.get(creature.id) === group.group) {
        pinnedCandidateGroups.delete(creature.id);
        showToast(`已取消置顶 group ${group.group}`);
      } else {
        pinnedCandidateGroups.set(creature.id, group.group);
        showToast(`已置顶 group ${group.group}`);
      }
      saveUiState();
      render();
    });

    const toMappingButton = document.createElement("button");
    toMappingButton.type = "button";
    toMappingButton.className = "candidate-group-to-mapping";
    toMappingButton.setAttribute(
      "aria-label",
      `从映射区右侧开始，将 group ${group.group} 的帧依次填入第二排`,
    );
    toMappingButton.title = toMappingButton.getAttribute("aria-label");
    const toMappingIcon = document.createElement("i");
    toMappingIcon.dataset.lucide = "arrow-right-to-line";
    toMappingIcon.setAttribute("aria-hidden", "true");
    toMappingButton.append(toMappingIcon);
    toMappingButton.addEventListener("click", () => {
      applyCandidateGroupToMappings(creature, group);
    });
    if (creature.singleFrame) {
      heading.append(titleButton);
    } else {
      heading.append(titleButton, toMappingButton);
    }

    const groupScale = candidateGroupDisplayScale(group);
    const grid = document.createElement("div");
    grid.className = "candidate-grid";
    const body = document.createElement("div");
    body.className = "candidate-group-body";
    for (const frame of group.frames) {
      const key = `${group.group}:${frame.frame}`;
      const button = document.createElement("button");
      button.type = "button";
      button.className = "candidate-card";
      button.draggable = false;
      button.dataset.candidate = key;
      button.setAttribute("aria-label", `组 ${group.group} 帧 ${frame.frame}`);
      if (used.has(key)) {
        button.classList.add("is-used");
      }
      if (pickedCandidate
        && pickedCandidate.group === group.group
        && pickedCandidate.frame === frame.frame) {
        button.classList.add("is-picked");
      }

      const imageWrap = document.createElement("span");
      imageWrap.className = "candidate-image";
      imageWrap.append(makeSpriteImage(
        frame.asset,
        `候选帧组 ${group.group} 帧 ${frame.frame}`,
        frame,
        groupScale,
        "candidate",
        creature.horizontalFlip,
      ));

      const footer = document.createElement("span");
      footer.className = "candidate-footer";
      const footerMeta = document.createElement("span");
      footerMeta.className = "candidate-footer-meta";
      const frameNumber = document.createElement("strong");
      frameNumber.textContent = `#${frame.frame}`;
      footerMeta.append(frameNumber);
      const dragIcon = document.createElement("i");
      dragIcon.dataset.lucide = "grip-vertical";
      dragIcon.setAttribute("aria-hidden", "true");
      footer.append(footerMeta, dragIcon);
      button.append(imageWrap, footer);

      button.addEventListener("click", () => {
        if (suppressCandidateClick) {
          return;
        }
        if (creature.singleFrame && creature.mapFrames.length === 1) {
          applyMapping(creature, creature.mapFrames[0], {
            group: group.group,
            frame: frame.frame,
          });
          return;
        }
        pickedCandidate = {
          group: group.group,
          frame: frame.frame,
        };
        render();
        showToast(`已选择 g${group.group} · #${frame.frame}`);
      });
      button.addEventListener("pointerdown", (event) => {
        if (event.pointerType === "mouse" && event.button !== 0) {
          return;
        }
        pointerDragCandidate = {
          candidate: { group: group.group, frame: frame.frame },
          button,
          pointerId: event.pointerId,
          startX: event.clientX,
          startY: event.clientY,
          moved: false,
        };
        if (button.setPointerCapture) {
          button.setPointerCapture(event.pointerId);
        }
      });

      grid.append(button);
    }

    body.append(createGroupAnimationColumn(creature, group, groupScale), grid);
    section.append(heading, body);
    fragment.append(section);
  }

  elements.candidateGroups.replaceChildren(fragment);
  elements.candidateCount.textContent = `${total} 个候选帧`;
  startGroupAnimations();
  if (window.lucide) {
    window.lucide.createIcons({ attrs: { width: 15, height: 15 } });
  }
}

function parseCandidateData(value) {
  try {
    const parsed = JSON.parse(value);
    return Number.isInteger(parsed.group) && Number.isInteger(parsed.frame)
      ? parsed
      : null;
  } catch {
    return null;
  }
}

function clearPointerDropTarget() {
  for (const slot of document.querySelectorAll(".drop-slot.is-over")) {
    slot.classList.remove("is-over");
  }
}

function updatePointerDropTarget(clientX, clientY) {
  const slot = document.elementFromPoint(clientX, clientY)?.closest?.(
    ".drop-slot[data-map-frame]",
  );
  for (const candidate of document.querySelectorAll(".drop-slot.is-over")) {
    candidate.classList.toggle("is-over", candidate === slot);
  }
}

function positionPointerDragPreview(drag, clientX, clientY) {
  if (!drag.preview) {
    return;
  }
  const margin = 8;
  const offset = 14;
  const width = drag.preview.offsetWidth || 84;
  const height = drag.preview.offsetHeight || 84;
  const x = Math.min(
    window.innerWidth - width - margin,
    Math.max(margin, clientX + offset),
  );
  const y = Math.min(
    window.innerHeight - height - margin,
    Math.max(margin, clientY + offset),
  );
  drag.preview.style.transform = `translate3d(${x}px, ${y}px, 0)`;
}

function createPointerDragPreview(drag, clientX, clientY) {
  const source = drag.button.querySelector(
    ".candidate-image img, .candidate-image .sprite-placeholder",
  );
  if (!source) {
    return;
  }

  const preview = document.createElement("div");
  preview.className = "candidate-drag-preview";
  preview.setAttribute("aria-hidden", "true");
  const previewContent = source.cloneNode(true);
  previewContent.removeAttribute("width");
  previewContent.removeAttribute("height");
  previewContent.removeAttribute("style");
  previewContent.className = source.tagName === "IMG"
    ? "candidate-drag-preview-image"
    : "candidate-drag-preview-placeholder";
  if (source.classList.contains("sprite-mirrored")) {
    previewContent.classList.add("sprite-mirrored");
  }
  preview.append(previewContent);
  document.body.append(preview);
  drag.preview = preview;
  positionPointerDragPreview(drag, clientX, clientY);
}

function finishPointerDrag(event, cancelled = false) {
  const drag = pointerDragCandidate;
  if (!drag || event.pointerId !== drag.pointerId) {
    return;
  }

  pointerDragCandidate = null;
  drag.button.classList.remove("is-dragging");
  drag.preview?.remove();
  document.body.classList.remove("is-pointer-dragging");
  clearPointerDropTarget();
  if (drag.button.hasPointerCapture?.(event.pointerId)) {
    drag.button.releasePointerCapture(event.pointerId);
  }
  if (cancelled || !drag.moved) {
    return;
  }

  suppressCandidateClick = true;
  window.setTimeout(() => {
    suppressCandidateClick = false;
  }, 0);

  const target = document.elementFromPoint(event.clientX, event.clientY)?.closest?.(
    ".drop-slot[data-map-frame]",
  );
  if (!target) {
    showToast("请拖到地图帧的映射框");
    return;
  }

  const creature = currentCreature();
  const mapFrame = creature.mapFrames.find(
    (frame) => mapFrameKey(frame) === target.dataset.mapFrame,
  );
  if (mapFrame) {
    applyMapping(creature, mapFrame, drag.candidate);
  }
}

document.addEventListener("pointermove", (event) => {
  if (!pointerDragCandidate || event.pointerId !== pointerDragCandidate.pointerId) {
    return;
  }

  const distance = Math.hypot(
    event.clientX - pointerDragCandidate.startX,
    event.clientY - pointerDragCandidate.startY,
  );
  if (!pointerDragCandidate.moved && distance < 5) {
    return;
  }

  pointerDragCandidate.moved = true;
  pointerDragCandidate.button.classList.add("is-dragging");
  document.body.classList.add("is-pointer-dragging");
  event.preventDefault();
  if (!pointerDragCandidate.preview) {
    createPointerDragPreview(pointerDragCandidate, event.clientX, event.clientY);
  }
  positionPointerDragPreview(pointerDragCandidate, event.clientX, event.clientY);
  updatePointerDropTarget(event.clientX, event.clientY);
});
document.addEventListener("pointerup", (event) => finishPointerDrag(event));
document.addEventListener("pointercancel", (event) => finishPointerDrag(event, true));

function applyMapping(creature, mapFrame, candidate) {
  const overrides = creatureOverrides(creature);
  markStateChanged();
  overrides[mapFrameKey(mapFrame)] = {
    group: candidate.group,
    frame: candidate.frame,
  };
  savedState.overrides[creature.id] = overrides;
  pickedCandidate = null;
  persistState();
  render();
  showToast(`地图 #${mapFrame.mapFrame} → g${candidate.group} · #${candidate.frame}`);
}

async function navigateSingleFrameEntry(entry) {
  if (!entry || !genericContext) {
    return;
  }
  await persistState();
  pickedCandidate = null;
  await loadGenericReviewer({
    leftFrameIndex: entry.leftFrameIndex,
    rightId: entry.rightId,
    rightName: entry.rightName,
  });
  const reduceMotion = window.matchMedia("(prefers-reduced-motion: reduce)").matches;
  window.scrollTo({ top: 0, behavior: reduceMotion ? "auto" : "smooth" });
}

function navigateCreature(offset) {
  if (genericContext?.singleFrameEntries?.length) {
    const entries = genericContext.singleFrameEntries;
    const currentIndex = entries.findIndex(
      (entry) => entry.leftFrameIndex === genericContext.singleLeftFrameIndex,
    );
    const target = entries[currentIndex + offset];
    if (!target) {
      return;
    }
    void navigateSingleFrameEntry(target);
    return;
  }
  const currentIndex = currentCreatureIndex();
  const target = data.creatures[currentIndex + offset];
  if (!target) {
    return;
  }

  persistState();
  selectedCreatureId = target.id;
  markStateChanged();
  pickedCandidate = null;
  persistState();
  render();

  const reduceMotion = window.matchMedia("(prefers-reduced-motion: reduce)").matches;
  window.scrollTo({ top: 0, behavior: reduceMotion ? "auto" : "smooth" });
  showToast(offset > 0 ? "已保存，已切换到下一个" : "已保存，正在查看上一个");
}

function applyPatternToAll() {
  let appliedCreatures = 0;
  let appliedFrames = 0;
  let unmappedFrames = 0;

  for (const creature of data.creatures) {
    const group1 = creature.candidateGroups.find((group) => group.group === 1);
    const group2 = creature.candidateGroups.find((group) => group.group === 2);
    const mappings = {};

    for (const [position, mapFrame] of creature.mapFrames.entries()) {
      const source = position === 0
        ? { group: 2, frame: 0 }
        : { group: 1, frame: position };
      const sourceGroup = source.group === 2 ? group2 : group1;
      if (!sourceGroup || source.frame >= sourceGroup.frames.length) {
        mappings[mapFrameKey(mapFrame)] = null;
        unmappedFrames++;
        continue;
      }
      mappings[mapFrameKey(mapFrame)] = source;
      appliedFrames++;
    }

    savedState.overrides[creature.id] = mappings;
    appliedCreatures++;
  }

  markStateChanged();
  persistState();
  render();
  showToast(
    `已写入 ${appliedCreatures} 个生物 · ${appliedFrames} 帧${unmappedFrames ? `，${unmappedFrames} 帧无对应` : ""}`,
  );
}

function render() {
  const creature = currentCreature();
  if (!creature) {
    stopAnimation();
    stopGroupAnimations();
    elements.summary.textContent = "点击“自动扫描”查找高低分辨率动画对应关系。";
    elements.mappingStrip.replaceChildren();
    elements.candidateGroups.replaceChildren();
    animationViews = [];
    groupAnimationViews = [];
    elements.mappingCount.textContent = "";
    elements.candidateCount.textContent = "";
    elements.previousButton.disabled = true;
    elements.nextButton.disabled = true;
    elements.select.disabled = true;
    elements.resetButton.disabled = true;
    elements.patternButton.disabled = true;
    elements.exportButton.disabled = true;
    return;
  }
  const singleEntries = genericContext?.singleFrameEntries || null;
  const singleIndex = singleEntries
    ? singleEntries.findIndex(
        (entry) => entry.leftFrameIndex === genericContext.singleLeftFrameIndex,
      )
    : -1;
  const currentIndex = currentCreatureIndex();
  stopAnimation();
  stopGroupAnimations();
  selectedCreatureId = creature.id;
  elements.select.value = singleEntries
    ? String(genericContext.singleLeftFrameIndex)
    : String(creature.id);
  elements.previousButton.disabled = singleEntries
    ? singleIndex <= 0
    : currentIndex <= 0;
  elements.nextButton.disabled = singleEntries
    ? (singleIndex < 0 || singleIndex >= singleEntries.length - 1)
    : currentIndex >= data.creatures.length - 1;
  elements.select.disabled = false;
  elements.resetButton.disabled = false;
  elements.patternButton.hidden = Boolean(creature.singleFrame);
  elements.patternButton.disabled = Boolean(creature.singleFrame);
  elements.exportButton.disabled = false;
  renderSummary(creature);
  renderMapping(creature);
  renderCandidates(creature);
  renderAnimation(creature);
}

function exportMappings() {
  fileDirty = true;
  explicitSaveNoticePending = true;
  showToast(`正在保存 ${data.creatures.length} 个生物映射`);
  return persistState();
}

elements.select.addEventListener("change", () => {
  if (genericContext?.singleFrameEntries?.length) {
    const targetIndex = Number(elements.select.value);
    const targetEntry = genericContext.singleFrameEntries.find(
      (entry) => entry.leftFrameIndex === targetIndex,
    );
    if (targetEntry) {
      void navigateSingleFrameEntry(targetEntry);
    }
    return;
  }
  selectedCreatureId = Number(elements.select.value);
  markStateChanged();
  pickedCandidate = null;
  persistState();
  saveUiState();
  render();
});

elements.previousButton.addEventListener("click", () => {
  navigateCreature(-1);
  saveUiState();
});
elements.nextButton.addEventListener("click", () => {
  navigateCreature(1);
  saveUiState();
});

elements.resetButton.addEventListener("click", () => {
  const creature = currentCreature();
  markStateChanged();
  delete savedState.overrides[creature.id];
  pickedCandidate = null;
  persistState();
  render();
  showToast("当前生物映射已重置");
});

elements.patternButton.addEventListener("click", applyPatternToAll);

elements.exportButton.addEventListener("click", exportMappings);

window.addEventListener("scroll", scheduleUiStateSave, { passive: true });
elements.mappingStrip?.addEventListener("scroll", scheduleUiStateSave, { passive: true });
window.addEventListener("pagehide", () => {
  saveUiState();
  flushOnPageHide();
});
window.addEventListener("beforeunload", () => {
  saveUiState();
  persistState();
});
document.addEventListener("visibilitychange", () => {
  if (document.visibilityState === "hidden") {
    persistState();
  }
});
window.addEventListener("storage", (event) => {
  if (
    genericContext
    ||
    !data
    || (event.key !== STORAGE_KEY && event.key !== BACKUP_STORAGE_KEY)
  ) {
    return;
  }

  const latest = loadSavedState();
  if (!latest || (latest.revision || 0) < stateRevision) {
    return;
  }
  savedState = latest;
  stateRevision = latest.revision || 0;
  selectedCreatureId = Number(latest.selectedCreatureId);
  pickedCandidate = null;
  render();
});
navigator.storage?.persist?.().catch(() => {});

document.addEventListener("keydown", (event) => {
  if (event.key === "Escape") {
    pickedCandidate = null;
    render();
  }
});

async function loadGenericReviewer(overrides = null) {
  const mod = overrides?.mod || genericContext?.mod || REQUESTED_MOD;
  const config = overrides?.config ?? genericContext?.config ?? REQUESTED_CONFIG;
  const mapping = overrides?.mapping || genericContext?.mapping || REQUESTED_MAPPING;
  const selection = await fetchGenericSelection(mod, config, mapping);
  const preferredLeftName = overrides?.leftName
    || genericContext?.leftItem?.name
    || REQUESTED_LEFT_NAME;
  const preferredRightName = overrides?.rightName
    || genericContext?.rightItem?.name
    || REQUESTED_RIGHT_NAME;
  const hasOverrideLeftId = overrides?.leftId !== undefined
    && overrides?.leftId !== null
    && overrides?.leftId !== ""
    && Number.isFinite(Number(overrides.leftId));
  const hasOverrideRightId = overrides?.rightId !== undefined
    && overrides?.rightId !== null
    && overrides?.rightId !== ""
    && Number.isFinite(Number(overrides.rightId));
  const preferredLeftId = hasOverrideLeftId
    ? Number(overrides.leftId)
    : (genericContext ? Number(genericContext.leftItem?.id) : REQUESTED_LEFT_ID);
  const preferredRightId = hasOverrideRightId
    ? Number(overrides.rightId)
    : (genericContext ? Number(genericContext.rightItem?.id) : REQUESTED_RIGHT_ID);

  const hasOverrideLeftFrameIndex = overrides?.leftFrameIndex !== undefined
    && overrides?.leftFrameIndex !== null
    && overrides?.leftFrameIndex !== ""
    && Number.isInteger(Number(overrides.leftFrameIndex));
  const preferredLeftFrameIndex = hasOverrideLeftFrameIndex
    ? Number(overrides.leftFrameIndex)
    : (
        Number.isInteger(genericContext?.singleLeftFrameIndex)
          ? genericContext.singleLeftFrameIndex
          : (Number.isInteger(REQUESTED_LEFT_FRAME_INDEX) ? REQUESTED_LEFT_FRAME_INDEX : NaN)
      );
  const isSingleFrame = Number.isInteger(preferredLeftFrameIndex);

  const matched = isSingleFrame
    ? findGenericSingleFrame(selection, {
        leftName: preferredLeftName,
        rightName: preferredRightName,
        leftId: preferredLeftId,
        rightId: preferredRightId,
        leftFrameIndex: preferredLeftFrameIndex,
      })
    : findGenericAnimation(selection, {
        leftName: preferredLeftName,
        rightName: preferredRightName,
        leftId: preferredLeftId,
        rightId: preferredRightId,
      });
  const {
    animation,
    leftItems,
    rightItems,
    leftItem,
    rightItem,
  } = matched;
  if (!isSingleFrame && !animation) {
    throw new Error("该动画没有完成了初步 DEF 配对的映射。");
  }
  if (!leftItem || !rightItem) {
    throw new Error(
      isSingleFrame
        ? "找不到该单帧映射对应的目标或源 DEF 文件。"
        : "找不到 1:1 DEF 配对对应的动画文件。",
    );
  }

  const isReload = Boolean(genericContext);
  genericContext = {
    mod,
    config,
    mapping,
    data: selection,
    pairs: selection.pairs || [],
    leftItems,
    rightItems,
    leftItem,
    rightItem,
    animation: animation || { leftId: leftItem.id, rightId: rightItem.id, score: 1, process: {} },
    singleLeftFrameIndex: isSingleFrame ? matched.singleLeftFrameIndex : null,
    singleFrameEntries: isSingleFrame ? matched.singleFrameEntries : null,
    filePath: selection.pairingsPath || "",
    savedAt: new Date().toISOString(),
  };
  const creature = buildGenericCreature(genericContext);
  data = {
    available: true,
    configOnly: false,
    count: 1,
    creatures: [creature],
  };
  savedState = {
    overrides: {},
    selectedCreatureId: creature.id,
  };
  selectedCreatureId = creature.id;
  stateRevision = Date.now();
  fileStateLoaded = true;
  fileDirty = false;
  elements.scanButton.hidden = true;
  updateSaveStatus(
    genericContext.savedAt,
    null,
    genericContext.filePath,
  );
  if (!isReload) {
    elements.summary.textContent = "正在加载帧图片…";
  }
  await cropGenericCreatureFrames(creature);
  if (!isReload) {
    hydrateUiStateBeforeRender();
  }
  renderCreatureOptions();
  render();
  if (!isReload) {
    applyRestoredScrollState();
  }
  if (window.lucide) {
    window.lucide.createIcons({ attrs: { width: 16, height: 16 } });
  }
}

window.__vcmiReloadAnimationMapping = async (params = {}) => {
  if (!genericContext || reloadGenericInFlight || autosaveInFlight || fileDirty) {
    return;
  }
  reloadGenericInFlight = true;
  try {
    await loadGenericReviewer(params);
  } catch (error) {
    showToast(`刷新映射失败：${error.message}`);
  } finally {
    reloadGenericInFlight = false;
  }
};

window.__vcmiSaveAnimationMapping = async () => {
  if (!data) {
    return true;
  }
  fileDirty = true;
  return persistState();
};

async function loadReviewer() {
  if (REQUESTED_MAPPING) {
    return loadGenericReviewer();
  }
  const [dataResponse, mappingResponse] = await Promise.all([
    fetch(`${API_BASE}/api/data`, { cache: "no-store" }),
    fetch(`${API_BASE}/api/mappings`, { cache: "no-store" }),
  ]);
  if (!dataResponse.ok) {
    throw new Error(`扫描数据读取失败：${dataResponse.status}`);
  }
  if (!mappingResponse.ok) {
    throw new Error(`映射配置读取失败：${mappingResponse.status}`);
  }

  data = await dataResponse.json();
  data.creatures?.sort((left, right) => {
    const leftId = Number.isInteger(left.id) ? left.id : Number(left.id) || 0;
    const rightId = Number.isInteger(right.id) ? right.id : Number(right.id) || 0;
    return leftId - rightId;
  });
  const fileResult = await mappingResponse.json();
  const fileState = stateFromFileResult(fileResult);
  if (fileState) {
    savedState = fileState;
    stateRevision = fileState.revision;
    if (Number.isInteger(fileState.selectedCreatureId)) {
      selectedCreatureId = fileState.selectedCreatureId;
    }
    fileStateLoaded = true;
    fileDirty = false;
    mirrorStateToLocal(fileState.savedAt);
    updateSaveStatus(fileState.savedAt, null, fileState.filePath);
  } else if (!fileResult.exists) {
    fileStateLoaded = true;
    fileDirty = false;
    savedState = { overrides: {} };
  }

  hydrateUiStateBeforeRender();
  if (
    Number.isInteger(pendingRestoredUiState?.selectedCreatureId)
    && data.creatures?.some(
      (creature) => creature.id === pendingRestoredUiState.selectedCreatureId
    )
  ) {
    selectedCreatureId = pendingRestoredUiState.selectedCreatureId;
  }

  if (data.creatures?.length && !data.creatures.some((creature) => creature.id === selectedCreatureId)) {
    selectedCreatureId = data.creatures[0].id;
  }
  renderCreatureOptions();
  render();
  applyRestoredScrollState();
  if (window.lucide) {
    window.lucide.createIcons({ attrs: { width: 16, height: 16 } });
  }
}

async function waitForScanCompletion() {
  for (;;) {
    const response = await fetch(`${API_BASE}/api/status`, { cache: "no-store" });
    if (!response.ok) {
      throw new Error(`HTTP ${response.status}`);
    }
    const status = await response.json();
    if (!status.scanning) {
      return;
    }
    await new Promise((resolve) => window.setTimeout(resolve, 800));
  }
}

async function loadReviewImages(automatic = false) {
  if (imageLoadInFlight) {
    return;
  }

  imageLoadInFlight = true;
  elements.scanButton.disabled = true;
  elements.saveStatus.classList.remove("is-error");
  elements.saveStatus.textContent = "正在加载帧图片…";
  showToast("正在后台加载高低分辨率帧图片");
  try {
    const response = await fetch(`${API_BASE}/api/scan`, {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: "{}",
    });
    const result = await response.json().catch(() => ({}));
    if (response.status === 409) {
      await waitForScanCompletion();
    } else if (!response.ok || !result.ok) {
      throw new Error(result.error || `HTTP ${response.status}`);
    }
    await loadReviewer();
    if (!automatic) {
      showToast(`图片加载完成：${result.count || data.creatures.length} 个资源`);
    }
  } catch (error) {
    elements.saveStatus.classList.add("is-error");
    elements.saveStatus.textContent = "图片加载失败";
    showToast(`图片加载失败：${error.message}`);
  } finally {
    imageLoadInFlight = false;
    elements.scanButton.disabled = false;
  }
}

elements.scanButton.addEventListener("click", () => loadReviewImages(false));

loadReviewer()
  .then(() => {
    if (data?.configOnly && data.creatures?.length > 0) {
      return loadReviewImages(true);
    }
  })
  .catch((error) => {
  elements.summary.textContent = `加载失败：${error.message}`;
  elements.summary.setAttribute("role", "alert");
  });
