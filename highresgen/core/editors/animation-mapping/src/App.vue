<script setup>
import { computed, onBeforeUnmount, onMounted, ref, watch } from "vue";
import { Pause, Play } from "@lucide/vue";
import { currentLang, t } from "./lib/i18n.js";
import {
  previewRendering,
  setPreviewRendering,
} from "./lib/previewRendering.js";
import {
  computeMapDisplayScale,
  computeMappedCombatDisplayScale,
  cropGenericCreatureFrames,
} from "./lib/spriteCrop.js";
import {
  buildGenericCreature,
  buildGenericPairsPayload,
  defPairingUrl,
  findGenericAnimation,
  findGenericSingleFrame,
  listGenericSchemeEntries,
  syncGenericContextSelection,
} from "./lib/genericPairing.js";
import ReviewHeader from "./components/ReviewHeader.vue";
import CreatureSummaryBar from "./components/CreatureSummaryBar.vue";
import MappingStripPanel from "./components/MappingStripPanel.vue";
import CandidateGroupsPanel from "./components/CandidateGroupsPanel.vue";

const props = defineProps({
  shellContext: { type: Object, default: null },
});

const embedded = computed(() => Boolean(props.shellContext?.embedded));
const API_BASE = embedded.value
  ? "/mapping/animation"
  : window.location.pathname.replace(/\/$/, "");

const STORAGE_KEY = "avw-frame-reviewer-v1";
const BACKUP_STORAGE_KEY = `${STORAGE_KEY}-backup`;
const CONFLICT_STORAGE_KEY = `${STORAGE_KEY}-conflict`;
const UI_STORAGE_PREFIX = `${STORAGE_KEY}-ui:`;
const LAYOUT_STORAGE_KEY = "animationMapping.sidebarWidth.v1";
const VIEW_PREFS_STORAGE_KEY = "animationMapping.viewPrefs.v1";
const DEFAULT_SIDEBAR_WIDTH = 280;
const MIN_SIDEBAR_WIDTH = 210;
const MAX_SIDEBAR_WIDTH = 480;
const DEFAULT_INTERVAL_MS = 160;
const MIN_INTERVAL_MS = 20;
const MAX_INTERVAL_MS = 1000;
const DEFAULT_ZOOM = 100;
const MIN_ZOOM = 50;
const MAX_ZOOM = 200;
const BASE_STRIP_COL_WIDTH = 136;
const BASE_STRIP_BOX_HEIGHT = 106;
const BASE_CAND_COL_WIDTH = 126;
const BASE_CAND_IMG_HEIGHT = 96;
const MAPPING_RULE = {
  version: 1,
  description: "扫描结果可由用户拖拽调整，并保存到工程配置。",
};

const rootElRef = ref(null);
const mappingStripPanelRef = ref(null);
const sidebarWidth = ref(DEFAULT_SIDEBAR_WIDTH);
const resizingSidebar = ref(false);
let sidebarDrag = null;

const previewZoom = ref(DEFAULT_ZOOM);
const frameIntervalMs = ref(DEFAULT_INTERVAL_MS);
const globalPlaying = ref(true);
const dedupeFrames = ref(true);

function saveViewPrefs() {
  try {
    localStorage.setItem(
      VIEW_PREFS_STORAGE_KEY,
      JSON.stringify({
        zoom: previewZoom.value,
        intervalMs: frameIntervalMs.value,
        playing: globalPlaying.value,
        dedupe: dedupeFrames.value,
      })
    );
  } catch {
    // Ignore storage failures.
  }
}

function loadViewPrefs() {
  try {
    const raw = localStorage.getItem(VIEW_PREFS_STORAGE_KEY);
    if (!raw) return;
    const saved = JSON.parse(raw);
    if (Number.isFinite(Number(saved?.zoom))) {
      previewZoom.value = Math.min(MAX_ZOOM, Math.max(MIN_ZOOM, Math.round(Number(saved.zoom))));
    }
    if (Number.isFinite(Number(saved?.intervalMs))) {
      frameIntervalMs.value = Math.min(
        MAX_INTERVAL_MS,
        Math.max(MIN_INTERVAL_MS, Number(saved.intervalMs))
      );
    }
    if (typeof saved?.playing === "boolean") {
      globalPlaying.value = saved.playing;
    }
    if (typeof saved?.dedupe === "boolean") {
      dedupeFrames.value = saved.dedupe;
    }
  } catch {
    // Ignore invalid storage.
  }
}

loadViewPrefs();

const zoomFactor = computed(() => previewZoom.value / 100);
const stripColWidth = computed(() => Math.round(BASE_STRIP_COL_WIDTH * zoomFactor.value));
const stripBoxHeight = computed(() => Math.round(BASE_STRIP_BOX_HEIGHT * zoomFactor.value));
const candColWidth = computed(() => Math.round(BASE_CAND_COL_WIDTH * zoomFactor.value));
const candImgHeight = computed(() => Math.round(BASE_CAND_IMG_HEIGHT * zoomFactor.value));
const stripInnerWidth = computed(() => Math.max(32, stripColWidth.value - 12));
const stripInnerHeight = computed(() => Math.max(32, stripBoxHeight.value - 12));
const candInnerWidth = computed(() => Math.max(32, candColWidth.value - 16));
const candInnerHeight = computed(() => Math.max(32, candImgHeight.value - 10));

const MIN_FPS = 1000 / MAX_INTERVAL_MS;
const MAX_FPS = 1000 / MIN_INTERVAL_MS;

function formatFps(value) {
  return String(Number(value.toFixed(1)));
}

const intervalInput = ref(String(Math.round(frameIntervalMs.value)));
const fpsInput = ref(formatFps(1000 / Math.max(MIN_INTERVAL_MS, frameIntervalMs.value)));

function onIntervalInput(raw) {
  intervalInput.value = String(raw);
  const parsed = Number(raw);
  if (!Number.isFinite(parsed) || parsed < MIN_INTERVAL_MS || parsed > MAX_INTERVAL_MS) {
    return;
  }
  frameIntervalMs.value = Math.round(parsed);
  fpsInput.value = formatFps(1000 / frameIntervalMs.value);
  saveViewPrefs();
  restartGlobalPlaybackTimer();
}

function onIntervalCommit(raw) {
  const parsed = Number(raw);
  const clamped = Number.isFinite(parsed)
    ? Math.min(MAX_INTERVAL_MS, Math.max(MIN_INTERVAL_MS, Math.round(parsed)))
    : Math.round(frameIntervalMs.value);
  frameIntervalMs.value = clamped;
  intervalInput.value = String(clamped);
  fpsInput.value = formatFps(1000 / clamped);
  saveViewPrefs();
  restartGlobalPlaybackTimer();
}

function onFpsInput(raw) {
  fpsInput.value = String(raw);
  const parsed = Number(raw);
  if (!Number.isFinite(parsed) || parsed < MIN_FPS || parsed > MAX_FPS) {
    return;
  }
  frameIntervalMs.value = 1000 / parsed;
  intervalInput.value = String(Math.round(frameIntervalMs.value));
  saveViewPrefs();
  restartGlobalPlaybackTimer();
}

function onFpsCommit(raw) {
  const parsed = Number(raw);
  const clampedFps = Number.isFinite(parsed)
    ? Math.min(MAX_FPS, Math.max(MIN_FPS, parsed))
    : 1000 / frameIntervalMs.value;
  frameIntervalMs.value = 1000 / clampedFps;
  fpsInput.value = formatFps(clampedFps);
  intervalInput.value = String(Math.round(frameIntervalMs.value));
  saveViewPrefs();
  restartGlobalPlaybackTimer();
}

async function onToggleDedupe(checked) {
  const next = Boolean(checked);
  if (dedupeFrames.value === next) return;
  if (genericContext.value && fileDirty) {
    await persistState();
  }
  dedupeFrames.value = next;
  saveViewPrefs();
  if (genericContext.value) {
    const creature = buildGenericCreature(genericContext.value, {
      dedupe: dedupeFrames.value,
    });
    await cropGenericCreatureFrames(creature);
    reviewData.value = {
      available: true,
      configOnly: false,
      count: 1,
      creatures: [creature],
    };
    overridesByCreature.value = {};
    selectedCreatureId.value = creature.id;
    animFrameIndex.value = 0;
    restartGlobalPlaybackTimer();
  }
}
function onZoomInput(value) {
  const parsed = Number(value);
  if (!Number.isFinite(parsed)) return;
  previewZoom.value = Math.min(MAX_ZOOM, Math.max(MIN_ZOOM, Math.round(parsed)));
  saveViewPrefs();
}

const workbenchStyle = computed(() => ({
  "--sidebar-width": `${sidebarWidth.value}px`,
  "--strip-col-width": `${stripColWidth.value}px`,
  "--strip-box-height": `${stripBoxHeight.value}px`,
  "--cand-col-width": `${candColWidth.value}px`,
  "--cand-img-height": `${candImgHeight.value}px`,
}));

function clampSidebarWidth(next) {
  const total = rootElRef.value?.clientWidth || 1200;
  const maxW = Math.min(MAX_SIDEBAR_WIDTH, Math.max(MIN_SIDEBAR_WIDTH, total - 420));
  return Math.min(maxW, Math.max(MIN_SIDEBAR_WIDTH, Math.round(next)));
}

function saveSidebarWidth() {
  try {
    localStorage.setItem(LAYOUT_STORAGE_KEY, String(sidebarWidth.value));
  } catch {
    // Ignore storage failures.
  }
}

function loadSidebarWidth() {
  try {
    const raw = Number(localStorage.getItem(LAYOUT_STORAGE_KEY));
    if (Number.isFinite(raw) && raw >= MIN_SIDEBAR_WIDTH) {
      sidebarWidth.value = Math.min(MAX_SIDEBAR_WIDTH, Math.round(raw));
    }
  } catch {
    // Ignore storage failures.
  }
}

function startSidebarResize(event) {
  if (event.button !== 0) return;
  event.preventDefault();
  sidebarDrag = { startX: event.clientX, startWidth: sidebarWidth.value };
  resizingSidebar.value = true;
  event.currentTarget.setPointerCapture(event.pointerId);
}

function moveSidebarResize(event) {
  if (!sidebarDrag) return;
  sidebarWidth.value = clampSidebarWidth(
    sidebarDrag.startWidth + (event.clientX - sidebarDrag.startX)
  );
}

function endSidebarResize(event) {
  if (!sidebarDrag) return;
  if (event.currentTarget.hasPointerCapture?.(event.pointerId)) {
    event.currentTarget.releasePointerCapture(event.pointerId);
  }
  sidebarDrag = null;
  resizingSidebar.value = false;
  saveSidebarWidth();
}

function resetSidebarWidth() {
  sidebarWidth.value = clampSidebarWidth(DEFAULT_SIDEBAR_WIDTH);
  saveSidebarWidth();
}

function keySidebarResize(event) {
  if (event.key !== "ArrowLeft" && event.key !== "ArrowRight") return;
  event.preventDefault();
  sidebarWidth.value = clampSidebarWidth(
    sidebarWidth.value + (event.key === "ArrowRight" ? 24 : -24)
  );
  saveSidebarWidth();
}

loadSidebarWidth();

// Initial launch parameters (prefer shellContext.params when embedded)
const urlParams = new URLSearchParams(window.location.search);
function launchParam(key, fallback = "") {
  const fromShell = props.shellContext?.params?.[key];
  if (fromShell !== undefined && fromShell !== null && fromShell !== "") {
    return String(fromShell);
  }
  return urlParams.get(key) || fallback;
}

const initialMapping = launchParam("mapping", "");
const initialMod = launchParam("mod", "data");
const initialConfig = launchParam("config", "");
const initialLeftId = Number.parseInt(launchParam("leftId", ""), 10);
const initialRightId = Number.parseInt(launchParam("rightId", ""), 10);
const initialLeftName = launchParam(
  "leftName",
  props.shellContext?.title || ""
).trim();
const initialRightName = launchParam("rightName", "").trim();
const initialLeftFrameIndex = Number.parseInt(
  launchParam("leftFrameIndex", ""),
  10
);

// Reactive UI state
const reviewData = ref(null);
const genericContext = ref(null);
const overridesByCreature = ref({});
const selectedCreatureId = ref(NaN);
const pickedCandidate = ref(null);
const highlightedKeys = ref(null);
const pinnedGroups = ref({});
const summaryStatus = ref("");
const summaryAlert = ref(false);

const saveStatusKey = ref("statusSaved");
const saveStatusTime = ref("");
const saveError = ref(false);
const saveDirty = ref(false);
const saveFilePath = ref("");
const imageLoadInFlight = ref(false);
const toastMessage = ref("");
const toastVisible = ref(false);

// Animation state
const animFrameIndex = ref(0);
const animPlaying = ref(false);
const groupTick = ref(0);

// Pointer drag state
const draggingKey = ref("");
const pointerHoverSlotKey = ref("");
const dragPreview = ref({
  visible: false,
  x: 0,
  y: 0,
  src: "",
  placeholder: "",
  mirrored: false,
});

// Non-reactive runtime internals
let stateRevision = 0;
let animationCreatureId = null;
let animTimer = null;
let groupAnimTimer = null;
let pendingAutosavePayload = null;
let autosaveInFlight = false;
let autosavePromise = null;
let autosaveRetryTimer = null;
let explicitSaveNoticePending = false;
let fileStateLoaded = false;
let fileDirty = false;
let reloadGenericInFlight = false;
let toastTimer = null;
let pointerDrag = null;
let suppressCandidateClick = false;
let uiStateHydrated = false;
let uiStateSaveTimer = null;
let pendingRestoredUiState = null;

function mapFrameKey(mapFrame) {
  return String(mapFrame.key ?? mapFrame.mapFrame);
}

const currentCreature = computed(() => {
  const list = reviewData.value?.creatures;
  if (!list?.length) return null;
  return list.find((c) => c.id === selectedCreatureId.value) || list[0];
});

const currentCreatureIndex = computed(() => {
  if (!currentCreature.value) return -1;
  return (reviewData.value?.creatures || []).findIndex(
    (c) => c.id === currentCreature.value.id
  );
});

const currentOverrides = computed(() => {
  if (!currentCreature.value) return {};
  return overridesByCreature.value[currentCreature.value.id] || {};
});

function effectiveMapping(creature, mapFrame) {
  const overrides = overridesByCreature.value[creature.id] || {};
  const key = mapFrameKey(mapFrame);
  if (Object.prototype.hasOwnProperty.call(overrides, key)) {
    return overrides[key];
  }
  return mapFrame.current;
}

const candidateLookup = computed(() => {
  const lookup = new Map();
  for (const group of currentCreature.value?.candidateGroups || []) {
    for (const frame of group.frames || []) {
      lookup.set(`${group.group}:${frame.frame}`, {
        ...frame,
        group: group.group,
        groupName: group.name,
      });
    }
  }
  return lookup;
});

const mapScale = computed(() =>
  currentCreature.value
    ? computeMapDisplayScale(
      currentCreature.value,
      stripInnerWidth.value,
      stripInnerHeight.value
    )
    : 1
);

const combatScale = computed(() =>
  currentCreature.value
    ? computeMappedCombatDisplayScale(
      currentCreature.value,
      candidateLookup.value,
      effectiveMapping,
      stripInnerWidth.value,
      stripInnerHeight.value
    )
    : 1
);

const animFrames = computed(() => {
  const creature = currentCreature.value;
  if (!creature) return [];
  const moving = (creature.mapFrames || []).filter((f) => !f.isIdle);
  return moving.length > 0 ? moving : creature.mapFrames || [];
});

const pinnedGroupId = computed(() => {
  if (!currentCreature.value) return null;
  const val = pinnedGroups.value[currentCreature.value.id];
  return Number.isInteger(val) ? val : null;
});

const displayCandidateGroups = computed(() => {
  const creature = currentCreature.value;
  if (!creature) return [];
  const shouldDedupe = dedupeFrames.value;
  const groups = [...(creature.candidateGroups || [])]
    .sort((a, b) => a.group - b.group)
    .map((group) => {
      if (!shouldDedupe) {
        return { ...group, frames: [...(group.frames || [])] };
      }
      const hidden = new Set();
      const frames = [];
      for (const frame of group.frames) {
        if (hidden.has(frame.frame)) continue;
        frames.push(frame);
        for (const dup of frame.duplicates || []) {
          if (dup.group === group.group) hidden.add(dup.frame);
        }
      }
      return { ...group, frames };
    });
  const pinned = pinnedGroupId.value;
  const pinnedIdx = groups.findIndex((g) => g.group === pinned);
  if (pinnedIdx > 0) {
    groups.unshift(groups.splice(pinnedIdx, 1)[0]);
  }
  return groups;
});

const usedCandidateKeys = computed(() => {
  const used = new Set();
  const creature = currentCreature.value;
  if (!creature) return used;
  for (const mapFrame of creature.mapFrames || []) {
    const m = effectiveMapping(creature, mapFrame);
    if (m) used.add(`${m.group}:${m.frame}`);
  }
  return used;
});

const selectOptions = computed(() => {
  if (genericContext.value?.schemeEntries?.length) {
    return genericContext.value.schemeEntries.map((entry, index) => {
      const flipTag = entry.flipX ? t("flipTag") : "";
      return {
        value: entry.key,
        label: `${String(index + 1).padStart(2, "0")} · ${entry.label}${flipTag}`,
      };
    });
  }
  return (reviewData.value?.creatures || []).map((creature) => ({
    value: creature.id,
    label: `${String(creature.id).padStart(3, "0")} · ${creature.name} · ${creature.mapAnimation}`,
  }));
});

const selectedValue = computed(() => {
  if (genericContext.value?.schemeEntries?.length) {
    return genericContext.value.activeEntryKey || "";
  }
  return currentCreature.value?.id ?? "";
});

const prevDisabled = computed(() => {
  if (!currentCreature.value) return true;
  if (genericContext.value?.schemeEntries?.length) {
    const idx = genericContext.value.schemeEntries.findIndex(
      (e) => e.key === genericContext.value.activeEntryKey
    );
    return idx <= 0;
  }
  return currentCreatureIndex.value <= 0;
});

const nextDisabled = computed(() => {
  if (!currentCreature.value) return true;
  if (genericContext.value?.schemeEntries?.length) {
    const entries = genericContext.value.schemeEntries;
    const idx = entries.findIndex(
      (e) => e.key === genericContext.value.activeEntryKey
    );
    return idx < 0 || idx >= entries.length - 1;
  }
  return currentCreatureIndex.value >= (reviewData.value?.creatures?.length || 0) - 1;
});

const saveStatusText = computed(() => {
  if (saveStatusKey.value === "statusSavedAt") {
    return t("statusSavedAt", { time: saveStatusTime.value });
  }
  return t(saveStatusKey.value);
});

const savePathText = computed(() =>
  saveFilePath.value
    ? t("filePath", { path: saveFilePath.value })
    : t("filePending")
);

function uiStorageKey() {
  const scope = initialMapping
    ? `${initialMod}:${initialMapping}:${Number.isFinite(initialLeftId) ? initialLeftId : ""}${Number.isFinite(initialLeftFrameIndex) ? `:f${initialLeftFrameIndex}` : ""}`
    : `avw:${initialMod}`;
  return `${UI_STORAGE_PREFIX}${scope}`;
}

function loadUiState() {
  try {
    const raw = localStorage.getItem(uiStorageKey());
    if (!raw) return null;
    const parsed = JSON.parse(raw);
    return parsed && typeof parsed === "object" ? parsed : null;
  } catch {
    return null;
  }
}

function saveUiState() {
  window.clearTimeout(uiStateSaveTimer);
  uiStateSaveTimer = null;
  if (!uiStateHydrated) return;
  const stripEl = mappingStripPanelRef.value?.getStripEl?.();
  try {
    localStorage.setItem(
      uiStorageKey(),
      JSON.stringify({
        selectedCreatureId: Number.isInteger(selectedCreatureId.value)
          ? selectedCreatureId.value
          : null,
        pinnedGroups: { ...pinnedGroups.value },
        scrollY: Math.max(0, Math.round(window.scrollY || 0)),
        mappingStripScrollLeft: Math.max(
          0,
          Math.round(stripEl?.scrollLeft || 0)
        ),
      })
    );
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
    const next = {};
    for (const [k, v] of Object.entries(saved.pinnedGroups)) {
      const cn = Number(k);
      const gn = Number(v);
      if (Number.isInteger(cn) && Number.isInteger(gn)) next[cn] = gn;
    }
    pinnedGroups.value = next;
  }
  uiStateHydrated = true;
}

function applyRestoredScrollState() {
  const saved = pendingRestoredUiState;
  pendingRestoredUiState = null;
  if (!saved) return;
  const stripEl = mappingStripPanelRef.value?.getStripEl?.();
  window.requestAnimationFrame(() => {
    if (Number.isFinite(saved.mappingStripScrollLeft) && stripEl) {
      stripEl.scrollLeft = Math.max(0, saved.mappingStripScrollLeft);
    }
    if (!embedded.value && Number.isFinite(saved.scrollY) && saved.scrollY > 0) {
      window.scrollTo(0, Math.max(0, saved.scrollY));
    }
  });
}

function parseSavedState(value) {
  try {
    const parsed = JSON.parse(value || "{}");
    return {
      selectedCreatureId: parsed.selectedCreatureId,
      overrides:
        parsed.overrides && typeof parsed.overrides === "object"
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
  if (!candidates.length) return { overrides: {} };
  candidates.sort((a, b) => {
    const lt = Date.parse(a.savedAt);
    const rt = Date.parse(b.savedAt);
    return (Number.isNaN(rt) ? 0 : rt) - (Number.isNaN(lt) ? 0 : lt);
  });
  return candidates[0];
}

function stateFromFileResult(result) {
  const payload = result?.payload;
  const savedCreatures = Array.isArray(payload?.creatures)
    ? payload.creatures
    : payload?.resources;
  if (!result?.exists || !payload || !Array.isArray(savedCreatures)) return null;
  const overrides = {};
  for (const creature of savedCreatures) {
    if (!Number.isInteger(creature.creatureId) || !Array.isArray(creature.mappings)) {
      continue;
    }
    const mappings = {};
    for (const m of creature.mappings) {
      if (!Number.isInteger(m.mapFrame)) continue;
      if (m.source === null) {
        mappings[m.mapFrame] = null;
      } else if (
        Number.isInteger(m.source?.group)
        && Number.isInteger(m.source?.frame)
      ) {
        mappings[m.mapFrame] = { group: m.source.group, frame: m.source.frame };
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
    selectedCreatureId: selectedCreatureId.value,
    overrides: overridesByCreature.value,
  });
  localStorage.setItem(STORAGE_KEY, serialized);
  localStorage.setItem(BACKUP_STORAGE_KEY, serialized);
}

function updateSaveStatus(
  savedAt = null,
  error = null,
  filePath = null,
  saving = false
) {
  saveError.value = Boolean(error);
  saveDirty.value = Boolean(saving);
  props.shellContext?.onMetaChange?.({ dirty: Boolean(saving || fileDirty) });
  if (filePath) saveFilePath.value = filePath;
  if (error) {
    saveStatusKey.value = "statusSaveFailed";
    return;
  }
  if (saving) {
    saveStatusKey.value = "statusSaving";
    return;
  }
  if (savedAt) {
    const locale = currentLang.value === "en" ? "en-US" : "zh-CN";
    saveStatusTime.value = new Date(savedAt).toLocaleTimeString(locale, {
      hour12: false,
      hour: "2-digit",
      minute: "2-digit",
      second: "2-digit",
    });
    saveStatusKey.value = "statusSavedAt";
  } else {
    saveStatusKey.value = "statusSaved";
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

function showToast(message) {
  window.clearTimeout(toastTimer);
  toastMessage.value = String(message || "");
  toastVisible.value = true;
  toastTimer = window.setTimeout(() => {
    toastVisible.value = false;
  }, 1600);
}

function buildExportPayload() {
  if (genericContext.value) {
    return buildGenericPairsPayload(
      genericContext.value,
      currentCreature.value,
      effectiveMapping
    );
  }
  return {
    count: reviewData.value.creatures.length,
    revision: stateRevision,
    selectedCreatureId: selectedCreatureId.value,
    mappingRule: MAPPING_RULE,
    creatures: reviewData.value.creatures.map((creature) => ({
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
  if (autosaveInFlight) return autosavePromise || true;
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
        if (genericContext.value) {
          try {
            freshSelection = await fetchGenericSelection(
              genericContext.value.mod,
              genericContext.value.config,
              genericContext.value.mapping
            );
          } catch {
            freshSelection = null;
          }
          payload = buildGenericPairsPayload(
            genericContext.value,
            currentCreature.value,
            effectiveMapping,
            freshSelection
          );
        }
        const saveUrl = genericContext.value
          ? defPairingUrl(
            "api/pairs",
            genericContext.value.mod,
            genericContext.value.config,
            genericContext.value.mapping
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
            const err = new Error(result.error || "revision conflict");
            updateSaveStatus(null, err);
            showToast(t("toastSaveError", { error: err.message }));
            lastSaveOk = false;
            return false;
          }
          throw new Error(result.error || `HTTP ${response.status}`);
        }
        if (autosaveRetryTimer !== null) {
          window.clearTimeout(autosaveRetryTimer);
          autosaveRetryTimer = null;
        }
        if (genericContext.value) {
          if (freshSelection) {
            syncGenericContextSelection(
              genericContext.value,
              freshSelection,
              payload.pairs
            );
          }
          if (!pendingAutosavePayload) fileDirty = false;
          genericContext.value.savedAt =
            result.savedAt || new Date().toISOString();
          updateSaveStatus(
            genericContext.value.savedAt,
            null,
            result.path || genericContext.value.filePath
          );
          props.shellContext?.onDataChanged?.({
            scope: "mapping",
            mapping: genericContext.value.mapping || "",
          });
          if (notifyExplicit) showToast(t("toastSavedConfig"));
          continue;
        }
        if (Number(result.revision) > stateRevision) {
          stateRevision = Number(result.revision);
        }
        if (!pendingAutosavePayload) fileDirty = false;
        mirrorStateToLocal(result.savedAt);
        updateSaveStatus(result.savedAt, null, result.relativePath || result.path);
        props.shellContext?.onDataChanged?.({ scope: "mapping", mapping: "" });
        if (notifyExplicit) showToast(t("toastSavedConfig"));
      } catch (error) {
        lastSaveOk = false;
        if (!pendingAutosavePayload) pendingAutosavePayload = payload;
        updateSaveStatus(null, error);
        if (notifyExplicit) showToast(t("toastSaveError", { error: error.message }));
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
  if (!reviewData.value || !fileDirty) return Promise.resolve(true);
  pendingAutosavePayload = buildExportPayload();
  if (autosaveRetryTimer !== null) {
    window.clearTimeout(autosaveRetryTimer);
    autosaveRetryTimer = null;
  }
  return flushFileSave();
}

function persistState() {
  const savedAt = new Date().toISOString();
  if (genericContext.value) {
    if (fileStateLoaded && fileDirty) {
      updateSaveStatus(null, null, genericContext.value.filePath, true);
      return queueFileSave();
    }
    genericContext.value.savedAt = savedAt;
    updateSaveStatus(savedAt, null, genericContext.value.filePath);
    return Promise.resolve(true);
  }
  try {
    mirrorStateToLocal(savedAt);
    updateSaveStatus(savedAt);
  } catch (error) {
    updateSaveStatus(null, error);
  }
  if (fileStateLoaded && fileDirty) {
    return queueFileSave();
  }
  return Promise.resolve(true);
}

function flushOnPageHide() {
  persistState();
  if (reviewData.value && fileStateLoaded && fileDirty && navigator.sendBeacon) {
    const payload = new Blob([JSON.stringify(buildExportPayload())], {
      type: "application/json",
    });
    const saveUrl = genericContext.value
      ? defPairingUrl(
        "api/pairs",
        genericContext.value.mod,
        genericContext.value.config,
        genericContext.value.mapping
      )
      : `${API_BASE}/api/mappings`;
    navigator.sendBeacon(saveUrl, payload);
  }
}

// Unified global animation timer (controls both top strip preview and candidate group previews)
const hasPlayableAnimations = computed(() => {
  const hasTop = animFrames.value.length >= 2 && !currentCreature.value?.singleFrame;
  const hasGroups = displayCandidateGroups.value.some((g) => (g.frames?.length || 0) > 1);
  return hasTop || hasGroups;
});

function stopAnimation() {
  if (animTimer !== null) {
    window.clearInterval(animTimer);
    animTimer = null;
  }
  if (groupAnimTimer !== null) {
    window.clearInterval(groupAnimTimer);
    groupAnimTimer = null;
  }
  animPlaying.value = false;
}

function restartGlobalPlaybackTimer() {
  if (animTimer !== null) {
    window.clearInterval(animTimer);
    animTimer = null;
  }
  if (groupAnimTimer !== null) {
    window.clearInterval(groupAnimTimer);
    groupAnimTimer = null;
  }
  if (!globalPlaying.value || !hasPlayableAnimations.value) {
    animPlaying.value = false;
    return;
  }
  animPlaying.value = true;
  animTimer = window.setInterval(() => {
    const len = animFrames.value.length;
    if (!currentCreature.value?.singleFrame && len >= 2) {
      animFrameIndex.value = (animFrameIndex.value + 1) % len;
    }
    if (displayCandidateGroups.value.some((g) => (g.frames?.length || 0) > 1)) {
      groupTick.value += 1;
    }
  }, Math.max(MIN_INTERVAL_MS, Math.round(frameIntervalMs.value)));
}

function toggleAnimation() {
  globalPlaying.value = !globalPlaying.value;
  saveViewPrefs();
  restartGlobalPlaybackTimer();
}

watch(
  currentCreature,
  (creature) => {
    if (!creature) {
      stopAnimation();
      return;
    }
    if (animationCreatureId !== creature.id) {
      animationCreatureId = creature.id;
      animFrameIndex.value = 0;
    }
    restartGlobalPlaybackTimer();
  },
  { immediate: true }
);

// Mapping editing actions
function applyMapping(mapFrame, candidate) {
  const creature = currentCreature.value;
  if (!creature) return;
  const nextForCreature = { ...(overridesByCreature.value[creature.id] || {}) };
  nextForCreature[mapFrameKey(mapFrame)] = {
    group: candidate.group,
    frame: candidate.frame,
  };
  overridesByCreature.value = {
    ...overridesByCreature.value,
    [creature.id]: nextForCreature,
  };
  markStateChanged();
  pickedCandidate.value = null;
  void persistState();
  showToast(
    t("toastMapped", {
      mapFrame: mapFrame.mapFrame,
      group: candidate.group,
      frame: candidate.frame,
    })
  );
}

function onSlotClick(mapFrame) {
  if (pickedCandidate.value) {
    applyMapping(mapFrame, pickedCandidate.value);
  }
}

function onTogglePin(groupId) {
  const creature = currentCreature.value;
  if (!creature) return;
  const next = { ...pinnedGroups.value };
  if (next[creature.id] === groupId) {
    delete next[creature.id];
    pinnedGroups.value = next;
    showToast(t("toastUnpinned", { group: groupId }));
  } else {
    next[creature.id] = groupId;
    pinnedGroups.value = next;
    showToast(t("toastPinned", { group: groupId }));
  }
  saveUiState();
}

function onApplyGroup(group) {
  const creature = currentCreature.value;
  if (!creature) return;
  const nextForCreature = { ...(overridesByCreature.value[creature.id] || {}) };
  const frameCount = Math.min(group.frames.length, creature.mapFrames.length);
  const mapStart = creature.mapFrames.length - frameCount;
  for (let i = 0; i < frameCount; ++i) {
    const mf = creature.mapFrames[mapStart + i];
    const fr = group.frames[i];
    nextForCreature[mapFrameKey(mf)] = { group: group.group, frame: fr.frame };
  }
  overridesByCreature.value = {
    ...overridesByCreature.value,
    [creature.id]: nextForCreature,
  };
  markStateChanged();
  pickedCandidate.value = null;
  void persistState();
  showToast(t("toastGroupApplied", { group: group.group, count: frameCount }));
}

function onCandidateClick(candidate) {
  if (suppressCandidateClick) return;
  const creature = currentCreature.value;
  if (creature?.singleFrame && creature.mapFrames.length === 1) {
    applyMapping(creature.mapFrames[0], candidate);
    return;
  }
  pickedCandidate.value = candidate;
  showToast(t("toastPicked", { group: candidate.group, frame: candidate.frame }));
}

// Shadow-DOM-safe elementFromPoint helper
function hitDropSlot(clientX, clientY) {
  const root = rootElRef.value?.getRootNode?.() || document;
  const fn = typeof root.elementFromPoint === "function"
    ? (x, y) => root.elementFromPoint(x, y)
    : (x, y) => document.elementFromPoint(x, y);
  return fn(clientX, clientY)?.closest?.(".drop-slot[data-map-frame]") || null;
}

function onCandidatePointerDown({ event, candidate }) {
  if (event.pointerType === "mouse" && event.button !== 0) return;
  const button = event.currentTarget;
  pointerDrag = {
    candidate,
    key: `${candidate.group}:${candidate.frame}`,
    button,
    pointerId: event.pointerId,
    startX: event.clientX,
    startY: event.clientY,
    moved: false,
  };
  button?.setPointerCapture?.(event.pointerId);
}

function positionPreview(clientX, clientY) {
  const margin = 8;
  const offset = 14;
  const size = 84;
  dragPreview.value.x = Math.min(
    window.innerWidth - size - margin,
    Math.max(margin, clientX + offset)
  );
  dragPreview.value.y = Math.min(
    window.innerHeight - size - margin,
    Math.max(margin, clientY + offset)
  );
}

function onDocumentPointerMove(event) {
  if (!pointerDrag || event.pointerId !== pointerDrag.pointerId) return;
  const dist = Math.hypot(
    event.clientX - pointerDrag.startX,
    event.clientY - pointerDrag.startY
  );
  if (!pointerDrag.moved && dist < 5) return;
  pointerDrag.moved = true;
  draggingKey.value = pointerDrag.key;
  document.body.classList.add("is-pointer-dragging");
  event.preventDefault();
  if (!dragPreview.value.visible) {
    const src = candidateLookup.value.get(pointerDrag.key);
    dragPreview.value = {
      visible: true,
      x: 0,
      y: 0,
      src: src?.asset || "",
      placeholder: `#${pointerDrag.candidate.frame}`,
      mirrored: Boolean(currentCreature.value?.horizontalFlip),
    };
  }
  positionPreview(event.clientX, event.clientY);
  const slot = hitDropSlot(event.clientX, event.clientY);
  pointerHoverSlotKey.value = slot?.dataset?.mapFrame || "";
}

function onDocumentPointerCancel(event) {
  finishPointerDrag(event, true);
}

function finishPointerDrag(event, cancelled = false) {
  const drag = pointerDrag;
  if (!drag || event.pointerId !== drag.pointerId) return;
  pointerDrag = null;
  draggingKey.value = "";
  pointerHoverSlotKey.value = "";
  dragPreview.value.visible = false;
  document.body.classList.remove("is-pointer-dragging");
  if (drag.button?.hasPointerCapture?.(event.pointerId)) {
    drag.button.releasePointerCapture(event.pointerId);
  }
  if (cancelled || !drag.moved) return;
  suppressCandidateClick = true;
  window.setTimeout(() => {
    suppressCandidateClick = false;
  }, 0);
  const target = hitDropSlot(event.clientX, event.clientY);
  if (!target) {
    showToast(t("toastDropHint"));
    return;
  }
  const creature = currentCreature.value;
  const mf = creature?.mapFrames?.find(
    (f) => mapFrameKey(f) === target.dataset.mapFrame
  );
  if (mf) {
    applyMapping(mf, drag.candidate);
  }
}

async function navigateGenericSchemeEntry(entry) {
  if (!entry || !genericContext.value) return;
  await persistState();
  pickedCandidate.value = null;
  await loadGenericReviewer({
    leftId: entry.leftId,
    rightId: entry.rightId,
    leftName: entry.leftName,
    rightName: entry.rightName,
    singleFrame: entry.kind === "single",
    leftFrameIndex: entry.kind === "single" ? entry.leftFrameIndex : null,
  });
}

function navigateCreature(offset) {
  if (genericContext.value?.schemeEntries?.length) {
    const entries = genericContext.value.schemeEntries;
    const idx = entries.findIndex(
      (e) => e.key === genericContext.value.activeEntryKey
    );
    const target = entries[idx + offset];
    if (target) void navigateGenericSchemeEntry(target);
    return;
  }
  const target = reviewData.value?.creatures?.[currentCreatureIndex.value + offset];
  if (!target) return;
  void persistState();
  selectedCreatureId.value = target.id;
  markStateChanged();
  pickedCandidate.value = null;
  void persistState();
  saveUiState();
  showToast(offset > 0 ? t("toastSavedNext") : t("toastSavedPrev"));
}

function onSelectChange(value) {
  if (genericContext.value?.schemeEntries?.length) {
    const targetEntry = genericContext.value.schemeEntries.find(
      (e) => e.key === value
    );
    if (targetEntry) void navigateGenericSchemeEntry(targetEntry);
    return;
  }
  selectedCreatureId.value = Number(value);
  markStateChanged();
  pickedCandidate.value = null;
  void persistState();
  saveUiState();
}

function onReset() {
  const creature = currentCreature.value;
  if (!creature) return;
  const next = { ...overridesByCreature.value };
  delete next[creature.id];
  overridesByCreature.value = next;
  markStateChanged();
  pickedCandidate.value = null;
  void persistState();
  showToast(t("toastResetDone"));
}

function applyPatternToAll() {
  const list = reviewData.value?.creatures || [];
  let appliedCreatures = 0;
  let appliedFrames = 0;
  let unmappedFrames = 0;
  const nextOverrides = { ...overridesByCreature.value };

  for (const creature of list) {
    const group1 = creature.candidateGroups.find((g) => g.group === 1);
    const group2 = creature.candidateGroups.find((g) => g.group === 2);
    const mappings = {};
    for (const [position, mapFrame] of creature.mapFrames.entries()) {
      const source =
        position === 0 ? { group: 2, frame: 0 } : { group: 1, frame: position };
      const sourceGroup = source.group === 2 ? group2 : group1;
      if (!sourceGroup || source.frame >= sourceGroup.frames.length) {
        mappings[mapFrameKey(mapFrame)] = null;
        unmappedFrames += 1;
        continue;
      }
      mappings[mapFrameKey(mapFrame)] = source;
      appliedFrames += 1;
    }
    nextOverrides[creature.id] = mappings;
    appliedCreatures += 1;
  }
  overridesByCreature.value = nextOverrides;
  markStateChanged();
  void persistState();
  showToast(
    t("toastPatternApplied", {
      creatures: appliedCreatures,
      frames: appliedFrames,
      unmapped: unmappedFrames
        ? t("toastPatternUnmapped", { count: unmappedFrames })
        : "",
    })
  );
}

function exportMappings() {
  if (!reviewData.value) return Promise.resolve(true);
  fileDirty = true;
  explicitSaveNoticePending = true;
  showToast(t("toastSavingCount", { count: reviewData.value.creatures.length }));
  return persistState();
}

async function loadGenericReviewer(overrides = null) {
  const mod = overrides?.mod || genericContext.value?.mod || initialMod;
  const config =
    overrides?.config ?? genericContext.value?.config ?? initialConfig;
  const mapping =
    overrides?.mapping || genericContext.value?.mapping || initialMapping;
  const selection = await fetchGenericSelection(mod, config, mapping);
  const preferredLeftName =
    overrides?.leftName || genericContext.value?.leftItem?.name || initialLeftName;
  const preferredRightName =
    overrides?.rightName
    || genericContext.value?.rightItem?.name
    || initialRightName;
  const hasOverrideLeftId =
    overrides?.leftId !== undefined
    && overrides?.leftId !== null
    && overrides?.leftId !== ""
    && Number.isFinite(Number(overrides.leftId));
  const hasOverrideRightId =
    overrides?.rightId !== undefined
    && overrides?.rightId !== null
    && overrides?.rightId !== ""
    && Number.isFinite(Number(overrides.rightId));
  const preferredLeftId = hasOverrideLeftId
    ? Number(overrides.leftId)
    : genericContext.value
      ? Number(genericContext.value.leftItem?.id)
      : initialLeftId;
  const preferredRightId = hasOverrideRightId
    ? Number(overrides.rightId)
    : genericContext.value
      ? Number(genericContext.value.rightItem?.id)
      : initialRightId;

  const hasExplicitSingleFlag =
    overrides && Object.prototype.hasOwnProperty.call(overrides, "singleFrame");
  const hasOverrideLeftFrame =
    overrides?.leftFrameIndex !== undefined
    && overrides?.leftFrameIndex !== null
    && overrides?.leftFrameIndex !== ""
    && Number.isInteger(Number(overrides.leftFrameIndex));
  const preferredLeftFrameIndex = hasExplicitSingleFlag
    ? (overrides.singleFrame && hasOverrideLeftFrame ? Number(overrides.leftFrameIndex) : NaN)
    : hasOverrideLeftFrame
      ? Number(overrides.leftFrameIndex)
      : Number.isInteger(genericContext.value?.singleLeftFrameIndex)
        ? genericContext.value.singleLeftFrameIndex
        : Number.isInteger(initialLeftFrameIndex)
          ? initialLeftFrameIndex
          : NaN;
  const isSingleFrame = Number.isInteger(preferredLeftFrameIndex);

  const schemeEntries = listGenericSchemeEntries(selection);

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

  if (!isSingleFrame && !matched.animation) {
    throw new Error(t("errNoPairedAnim"));
  }
  if (!matched.leftItem || !matched.rightItem) {
    throw new Error(
      isSingleFrame ? t("errMissingSingleDef") : t("errMissingPairDef")
    );
  }

  const activeEntryKey = isSingleFrame
    ? `single:${matched.leftItem.id}:${matched.singleLeftFrameIndex}`
    : `anim:${matched.leftItem.id}:${matched.rightItem.id}`;

  const isReload = Boolean(genericContext.value);
  const ctx = {
    mod,
    config,
    mapping,
    data: selection,
    pairs: selection.pairs || [],
    leftItems: matched.leftItems,
    rightItems: matched.rightItems,
    leftItem: matched.leftItem,
    rightItem: matched.rightItem,
    animation: matched.animation || {
      leftId: matched.leftItem.id,
      rightId: matched.rightItem.id,
      score: 1,
      process: {},
    },
    singleLeftFrameIndex: isSingleFrame ? matched.singleLeftFrameIndex : null,
    singleFrameEntries: isSingleFrame ? matched.singleFrameEntries : null,
    schemeEntries,
    activeEntryKey,
    filePath: selection.pairingsPath || "",
    savedAt: new Date().toISOString(),
  };
  genericContext.value = ctx;
  const creature = buildGenericCreature(ctx, { dedupe: dedupeFrames.value });

  const subtitle = creature.name || "";
  props.shellContext?.onMetaChange?.({
    title: mapping || creature.name,
    subtitle,
    params: {
      leftId: matched.leftItem.id,
      rightId: matched.rightItem.id,
      leftName: matched.leftItem.name || "",
      rightName: matched.rightItem.name || "",
      singleFrame: isSingleFrame,
      leftFrameIndex: isSingleFrame ? matched.singleLeftFrameIndex : null,
    },
  });

  if (!isReload) {
    summaryStatus.value = t("loadingSummary");
    summaryAlert.value = false;
  }
  await cropGenericCreatureFrames(creature);

  reviewData.value = {
    available: true,
    configOnly: false,
    count: 1,
    creatures: [creature],
  };
  overridesByCreature.value = {};
  selectedCreatureId.value = creature.id;
  stateRevision = Date.now();
  fileStateLoaded = true;
  fileDirty = false;
  summaryStatus.value = "";
  updateSaveStatus(ctx.savedAt, null, ctx.filePath);

  if (!isReload) {
    hydrateUiStateBeforeRender();
    applyRestoredScrollState();
  }
}

async function loadReviewer() {
  if (initialMapping) {
    return loadGenericReviewer();
  }
  const [dataResponse, mappingResponse] = await Promise.all([
    fetch(`${API_BASE}/api/data`, { cache: "no-store" }),
    fetch(`${API_BASE}/api/mappings`, { cache: "no-store" }),
  ]);
  if (!dataResponse.ok) {
    throw new Error(t("errScanDataRead", { status: dataResponse.status }));
  }
  if (!mappingResponse.ok) {
    throw new Error(t("errMappingConfigRead", { status: mappingResponse.status }));
  }

  const loaded = await dataResponse.json();
  loaded.creatures?.sort((a, b) => (Number(a.id) || 0) - (Number(b.id) || 0));
  reviewData.value = loaded;

  const fileResult = await mappingResponse.json();
  const fileState = stateFromFileResult(fileResult);
  if (fileState) {
    overridesByCreature.value = fileState.overrides;
    stateRevision = fileState.revision;
    if (Number.isInteger(fileState.selectedCreatureId)) {
      selectedCreatureId.value = fileState.selectedCreatureId;
    }
    fileStateLoaded = true;
    fileDirty = false;
    mirrorStateToLocal(fileState.savedAt);
    updateSaveStatus(fileState.savedAt, null, fileState.filePath);
  } else if (!fileResult.exists) {
    fileStateLoaded = true;
    fileDirty = false;
    overridesByCreature.value = {};
  }

  hydrateUiStateBeforeRender();
  if (
    Number.isInteger(pendingRestoredUiState?.selectedCreatureId)
    && loaded.creatures?.some(
      (c) => c.id === pendingRestoredUiState.selectedCreatureId
    )
  ) {
    selectedCreatureId.value = pendingRestoredUiState.selectedCreatureId;
  }
  if (
    loaded.creatures?.length
    && !loaded.creatures.some((c) => c.id === selectedCreatureId.value)
  ) {
    selectedCreatureId.value = loaded.creatures[0].id;
  }
  summaryStatus.value = "";
  applyRestoredScrollState();
}

async function waitForScanCompletion() {
  for (;;) {
    const response = await fetch(`${API_BASE}/api/status`, { cache: "no-store" });
    if (!response.ok) throw new Error(`HTTP ${response.status}`);
    const status = await response.json();
    if (!status.scanning) return;
    await new Promise((resolve) => window.setTimeout(resolve, 800));
  }
}

async function loadReviewImages(automatic = false) {
  if (imageLoadInFlight.value) return;
  imageLoadInFlight.value = true;
  saveError.value = false;
  saveStatusKey.value = "statusLoadingImages";
  showToast(t("toastLoadingBg"));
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
      showToast(
        t("toastImagesLoaded", {
          count: result.count || reviewData.value?.creatures?.length || 0,
        })
      );
    }
  } catch (error) {
    saveError.value = true;
    saveStatusKey.value = "statusImagesFailed";
    showToast(t("toastImagesError", { error: error.message }));
  } finally {
    imageLoadInFlight.value = false;
  }
}

function onKeyDown(event) {
  if (props.shellContext?.isActive && !props.shellContext.isActive()) return;
  if (event.key === "Escape") {
    pickedCandidate.value = null;
  }
}

function onStorage(event) {
  if (
    genericContext.value
    || !reviewData.value
    || (event.key !== STORAGE_KEY && event.key !== BACKUP_STORAGE_KEY)
  ) {
    return;
  }
  const latest = loadSavedState();
  if (!latest || (latest.revision || 0) < stateRevision) return;
  overridesByCreature.value = latest.overrides;
  stateRevision = latest.revision || 0;
  selectedCreatureId.value = Number(latest.selectedCreatureId);
  pickedCandidate.value = null;
}

function onVisibilityChange() {
  if (document.visibilityState === "hidden") void persistState();
}

function onPageHide() {
  saveUiState();
  flushOnPageHide();
}

function onBeforeUnload() {
  saveUiState();
  void persistState();
}

watch(currentLang, () => {
  if (!embedded.value) document.title = t("pageTitle");
});

onMounted(async () => {
  if (!embedded.value) document.title = t("pageTitle");
  const initialSaved = loadSavedState();
  overridesByCreature.value = initialSaved.overrides || {};
  selectedCreatureId.value = Number(initialSaved.selectedCreatureId);
  stateRevision = Number(initialSaved.revision) || 0;

  document.addEventListener("pointermove", onDocumentPointerMove);
  document.addEventListener("pointerup", finishPointerDrag);
  document.addEventListener("pointercancel", onDocumentPointerCancel);
  document.addEventListener("keydown", onKeyDown);
  document.addEventListener("visibilitychange", onVisibilityChange);
  window.addEventListener("scroll", scheduleUiStateSave, { passive: true });
  window.addEventListener("pagehide", onPageHide);
  window.addEventListener("beforeunload", onBeforeUnload);
  window.addEventListener("storage", onStorage);
  navigator.storage?.persist?.().catch(() => {});

  try {
    await loadReviewer();
    if (reviewData.value?.configOnly && reviewData.value.creatures?.length > 0) {
      await loadReviewImages(true);
    }
  } catch (error) {
    summaryStatus.value = t("loadFailedSummary", { error: error.message });
    summaryAlert.value = true;
  }
});

onBeforeUnmount(() => {
  stopAnimation();
  if (groupAnimTimer !== null) window.clearInterval(groupAnimTimer);
  window.clearTimeout(autosaveRetryTimer);
  window.clearTimeout(uiStateSaveTimer);
  window.clearTimeout(toastTimer);
  document.removeEventListener("pointermove", onDocumentPointerMove);
  document.removeEventListener("pointerup", finishPointerDrag);
  document.removeEventListener("pointercancel", onDocumentPointerCancel);
  document.removeEventListener("keydown", onKeyDown);
  document.removeEventListener("visibilitychange", onVisibilityChange);
  window.removeEventListener("scroll", scheduleUiStateSave);
  window.removeEventListener("pagehide", onPageHide);
  window.removeEventListener("beforeunload", onBeforeUnload);
  window.removeEventListener("storage", onStorage);
});

defineExpose({
  async updateParams(nextParams = {}) {
    if (
      !genericContext.value
      || reloadGenericInFlight
      || autosaveInFlight
    ) {
      return;
    }
    if (fileDirty) {
      await persistState();
    }
    reloadGenericInFlight = true;
    try {
      await loadGenericReviewer(nextParams);
    } catch (error) {
      showToast(t("toastRefreshFailed", { error: error.message }));
    } finally {
      reloadGenericInFlight = false;
    }
  },
  activate(info) {
    if (info?.stale && genericContext.value) {
      void this.updateParams?.(info);
    }
  },
  deactivate() {},
  async save() {
    if (!reviewData.value) return true;
    fileDirty = true;
    const ok = await persistState();
    if (ok) props.shellContext?.onMetaChange?.({ dirty: false });
    return ok;
  },
});
</script>

<template>
  <div
    ref="rootElRef"
    class="animation-review-root"
    :style="workbenchStyle"
    :data-preview-rendering="previewRendering"
  >
    <ReviewHeader
      :embedded="embedded"
      :save-status-text="saveStatusText"
      :save-error="saveError"
      :save-dirty="saveDirty"
      :save-path-text="savePathText"
      :select-options="selectOptions"
      :selected-value="selectedValue"
      :select-disabled="!currentCreature"
      :prev-disabled="prevDisabled"
      :next-disabled="nextDisabled"
      :show-scan="!genericContext"
      :scan-disabled="imageLoadInFlight"
      :reset-disabled="!currentCreature"
      :show-pattern="!currentCreature?.singleFrame"
      :pattern-disabled="!currentCreature || Boolean(currentCreature?.singleFrame)"
      :export-disabled="!currentCreature"
      @select-change="onSelectChange"
      @previous="navigateCreature(-1)"
      @next="navigateCreature(1)"
      @scan="loadReviewImages(false)"
      @reset="onReset"
      @pattern="applyPatternToAll"
      @export="exportMappings"
    />

    <div
      class="pane-resizer"
      :class="{ dragging: resizingSidebar }"
      role="separator"
      aria-orientation="vertical"
      tabindex="0"
      :aria-label="t('resizeSidebarAria')"
      :title="t('resizeTitle')"
      @pointerdown="startSidebarResize"
      @pointermove="moveSidebarResize"
      @pointerup="endSidebarResize"
      @pointercancel="endSidebarResize"
      @dblclick="resetSidebarWidth"
      @keydown="keySidebarResize"
    />

    <main class="editor-workspace">
      <header class="panel-header editor-header">
        <div class="editor-header-left">
          <h2>{{ t("editorHeading") }}</h2>
          <CreatureSummaryBar
            :creature="currentCreature"
            :status-message="summaryStatus"
            :is-alert="summaryAlert"
          />
        </div>
      </header>

      <div class="editor-toolbar">
        <button
          class="button compact"
          :class="animPlaying ? 'button-primary' : 'button-secondary'"
          type="button"
          :disabled="!hasPlayableAnimations"
          :title="animPlaying ? t('pauseAllTitle') : t('playAllTitle')"
          @click="toggleAnimation"
        >
          <Pause v-if="animPlaying" :size="13" aria-hidden="true" />
          <Play v-else :size="13" aria-hidden="true" />
          <span>{{ animPlaying ? t("pause") : t("play") }}</span>
        </button>

        <label class="compact-control" :title="t('intervalTitle')">
          <span>{{ t("intervalLabel") }}</span>
          <input
            type="number"
            min="20"
            max="1000"
            step="10"
            :value="intervalInput"
            @input="onIntervalInput($event.target.value)"
            @change="onIntervalCommit($event.target.value)"
            @blur="onIntervalCommit($event.target.value)"
          >
          <span class="unit">ms</span>
        </label>

        <label class="compact-control" :title="t('fpsTitle')">
          <span>{{ t("fpsLabel") }}</span>
          <input
            type="number"
            min="1"
            max="50"
            step="1"
            :value="fpsInput"
            @input="onFpsInput($event.target.value)"
            @change="onFpsCommit($event.target.value)"
            @blur="onFpsCommit($event.target.value)"
          >
        </label>

        <span class="toolbar-sep" aria-hidden="true" />

        <label class="compact-control zoom-control" :title="t('zoomTitle')">
          <span>{{ t("zoomLabel") }}</span>
          <input
            type="range"
            min="50"
            max="200"
            step="10"
            :value="previewZoom"
            @input="onZoomInput($event.target.value)"
          >
          <output>{{ previewZoom }}%</output>
        </label>

        <label
          class="dedupe-toggle"
          :class="{ 'is-active': dedupeFrames }"
          :title="t('dedupeTitle')"
        >
          <input
            type="checkbox"
            :checked="dedupeFrames"
            @change="onToggleDedupe($event.target.checked)"
          >
          <span>{{ t("dedupeLabel") }}</span>
        </label>

        <div
          class="rendering-segmented"
          role="group"
          :aria-label="t('renderingAria')"
        >
          <button
            class="rendering-segment"
            :class="{ 'is-active': previewRendering === 'pixelated' }"
            type="button"
            :aria-pressed="String(previewRendering === 'pixelated')"
            :title="t('renderingPixelatedTitle')"
            @click="setPreviewRendering('pixelated')"
          >
            {{ t("renderingPixelated") }}
          </button>
          <button
            class="rendering-segment"
            :class="{ 'is-active': previewRendering === 'smooth' }"
            type="button"
            :aria-pressed="String(previewRendering === 'smooth')"
            :title="t('renderingSmoothTitle')"
            @click="setPreviewRendering('smooth')"
          >
            {{ t("renderingSmooth") }}
          </button>
        </div>
      </div>

      <div class="editor-top-pane">
        <MappingStripPanel
          ref="mappingStripPanelRef"
          :creature="currentCreature"
          :overrides="currentOverrides"
          :lookup="candidateLookup"
          :map-scale="mapScale"
          :combat-scale="combatScale"
          :anim-frames="animFrames"
          :anim-frame-index="animFrameIndex"
          :pointer-hover-slot-key="pointerHoverSlotKey"
          @apply-mapping="applyMapping($event.mapFrame, $event.candidate)"
          @slot-click="onSlotClick"
          @slot-hover="highlightedKeys = $event"
          @strip-scroll="scheduleUiStateSave"
        />
      </div>

      <div class="editor-bottom-pane">
        <CandidateGroupsPanel
          :creature="currentCreature"
          :groups="displayCandidateGroups"
          :pinned-group-id="pinnedGroupId"
          :used-keys="usedCandidateKeys"
          :highlighted-keys="highlightedKeys"
          :picked-candidate="pickedCandidate"
          :dragging-key="draggingKey"
          :group-tick="groupTick"
          :box-width="candInnerWidth"
          :box-height="candInnerHeight"
          @toggle-pin="onTogglePin"
          @apply-group="onApplyGroup"
          @candidate-click="onCandidateClick"
          @candidate-pointerdown="onCandidatePointerDown"
        />
      </div>
    </main>

    <div
      v-if="dragPreview.visible"
      class="candidate-drag-preview"
      aria-hidden="true"
      :style="{
        transform: `translate3d(${dragPreview.x}px, ${dragPreview.y}px, 0)`,
      }"
    >
      <img
        v-if="dragPreview.src"
        :src="dragPreview.src"
        alt=""
        class="candidate-drag-preview-image"
        :class="{ 'sprite-mirrored': dragPreview.mirrored }"
      >
      <span
        v-else
        class="candidate-drag-preview-placeholder"
        :class="{ 'sprite-mirrored': dragPreview.mirrored }"
      >
        {{ dragPreview.placeholder }}
      </span>
    </div>

    <div
      id="toast"
      class="toast"
      :class="{ 'is-visible': toastVisible }"
      role="status"
      aria-live="polite"
    >
      {{ toastMessage }}
    </div>
  </div>
</template>
