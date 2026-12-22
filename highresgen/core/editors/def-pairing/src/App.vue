<script setup>
import {
  computed,
  nextTick,
  onBeforeUnmount,
  onMounted,
  provide,
  ref,
} from "vue";
import { Save, X } from "@lucide/vue";
import CandidatePanel from "./components/CandidatePanel.vue";
import ComparisonPreview from "./components/ComparisonPreview.vue";
import PairingTable from "./components/PairingTable.vue";
import ResourcePickerDialog from "./components/ResourcePickerDialog.vue";
import {
  DEF_PAIRING_API_KEY,
  createDefPairingApi,
  frameLabel,
  framePairKey,
  frameReference,
  isSameResource,
} from "./lib/api";

const props = defineProps({
  shellContext: {
    type: Object,
    default: null,
  },
});

const api = createDefPairingApi(props.shellContext);
provide(DEF_PAIRING_API_KEY, api);
const {
  currentConfigName,
  currentModId,
  mappingNameFromLocation,
  request,
  setMappingNameInLocation,
  updateViewState,
  viewStateFromLocation,
} = api;

const LOW_CONFIDENCE = 58;
const SAVE_DELAY = 650;
const PANE_STORAGE_KEY = "defPairing.paneWidths";
const VIEW_STATE_STORAGE_PREFIX = "defPairing.viewState.v1:";
const COPIED_CONFIG_STORAGE_KEY = "defPairing.copiedPairConfig.v1";
const MAIN_WINDOW_NAME = "vcmi-highres-main";
const VALID_LEFT_FILTERS = new Set(["all", "unpaired", "mapped"]);
const DEFAULT_LEFT_PANE = 360;
const DEFAULT_MIDDLE_PANE = 340;
const MIN_LEFT_PANE = 240;
const MIN_MIDDLE_PANE = 220;
const MIN_PREVIEW_PANE = 360;
const PANE_RESIZER_WIDTH = 8;

const leftItems = ref([]);
const rightItems = ref([]);
const pairs = ref(new Map());
const externalPairs = ref(new Map());
const animationPairs = ref(new Map());
const documentProcess = ref({});
const selectedLeftId = ref(null);
const selectedCandidateId = ref(null);
const selectedLeftFrame = ref(0);
const selectedRightFrame = ref(0);
const selectedSide = ref("left");
const contentRevision = ref(0);
const dataRevision = ref(0);
const comparisonPreview = ref(null);
const candidatePanel = ref(null);
const workspace = ref(null);
const leftPaneWidth = ref(DEFAULT_LEFT_PANE);
const middlePaneWidth = ref(DEFAULT_MIDDLE_PANE);
const resizingPane = ref(null);
const filter = ref("mapped");
const search = ref("");
const deduplicateFrames = ref(false);
const activeMappingName = ref(mappingNameFromLocation());
const scanning = ref(false);
const saveStatus = ref({
  kind: "",
  text: "等待扫描",
});
const pairingsPath = ref("");
const copiedPairConfig = ref(null);
const toast = ref({
  visible: false,
  error: false,
  message: "",
});
const configEditorOpen = ref(false);
const configEditorText = ref("");
const configEditorPath = ref("");
const configEditorError = ref("");
const configEditorSaving = ref(false);
const resourcePicker = ref({
  open: false,
  side: "left",
  busy: false,
  error: "",
});

let saveTimer = null;
let scanTimer = null;
let toastTimer = null;
let paneResize = null;
let viewStateHydrated = false;
let storedSelectionFallback = null;
let mainWindowRef = null;
let mainJumpSequence = 0;

function viewStateStorageKey(mappingName = activeMappingName.value) {
  const scope = mappingName || mappingNameFromLocation() || "default";
  return `${VIEW_STATE_STORAGE_PREFIX}${currentModId()}:${currentConfigName()}:${scope}`;
}

function saveViewPreferences() {
  if (!viewStateHydrated) {
    return;
  }
  try {
    const pair = selectedLeftId.value === null
      ? null
      : pairForLeftFrame(selectedLeftId.value, selectedLeftFrame.value);
    const rightDiffers = !pair
      || selectedCandidateId.value !== pair.rightId
      || selectedRightFrame.value !== pair.rightFrameIndex;
    localStorage.setItem(viewStateStorageKey(), JSON.stringify({
      filter: filter.value,
      search: search.value,
      deduplicateFrames: Boolean(deduplicateFrames.value),
      selection: selectedLeftId.value === null
        ? null
        : {
          leftId: selectedLeftId.value,
          leftFrame: selectedLeftFrame.value,
          rightId: rightDiffers ? selectedCandidateId.value : null,
          rightFrame: rightDiffers ? selectedRightFrame.value : null,
          side: selectedSide.value,
        },
    }));
  } catch {
    // Ignore storage failures.
  }
}

function loadViewPreferences(mappingName = activeMappingName.value) {
  storedSelectionFallback = null;
  try {
    const raw = localStorage.getItem(viewStateStorageKey(mappingName));
    if (raw) {
      const saved = JSON.parse(raw);
      if (VALID_LEFT_FILTERS.has(saved?.filter)) {
        filter.value = saved.filter;
      }
      if (typeof saved?.search === "string") {
        search.value = saved.search;
      }
      if (typeof saved?.deduplicateFrames === "boolean") {
        deduplicateFrames.value = saved.deduplicateFrames;
      }
      if (saved?.selection && typeof saved.selection === "object") {
        storedSelectionFallback = saved.selection;
      }
    }
  } catch {
    // Ignore invalid persisted view preferences.
  }
  viewStateHydrated = true;
}

const candidateStorageScope = computed(() => {
  const scope = activeMappingName.value || mappingNameFromLocation() || "default";
  return `${currentModId()}:${currentConfigName()}:${scope}`;
});

const workspaceStyle = computed(() => ({
  "--left-pane-width": `${leftPaneWidth.value}px`,
  "--middle-pane-width": `${middlePaneWidth.value}px`,
  "--pane-resizer-width": `${PANE_RESIZER_WIDTH}px`,
}));

const rightById = computed(() => {
  return new Map(rightItems.value.map((item) => [item.id, item]));
});

function frameCountFor(item) {
  return Math.max(1, Number(item?.sourceFrameCount || 1));
}

function pairForLeftFrame(leftId, leftFrame) {
  return pairs.value.get(framePairKey(leftId, leftFrame)) || null;
}

const selectedLeft = computed(() => {
  return leftItems.value.find((item) => item.id === selectedLeftId.value)
    || null;
});

const currentPair = computed(() => {
  return selectedLeftId.value === null
    ? null
    : pairForLeftFrame(selectedLeftId.value, selectedLeftFrame.value);
});

const currentExternalPair = computed(() => {
  return selectedLeftId.value === null
    ? null
    : externalPairs.value.get(
      framePairKey(selectedLeftId.value, selectedLeftFrame.value)
    ) || null;
});

const previewRight = computed(() => {
  if (selectedCandidateId.value !== null) {
    return rightById.value.get(selectedCandidateId.value) || null;
  }
  if (currentPair.value) {
    return rightById.value.get(currentPair.value.rightId) || null;
  }
  return null;
});

function showToast(message, error = false) {
  toast.value = { visible: true, error, message };
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => {
    toast.value.visible = false;
  }, 2600);
}

function setSaveStatus(kind, text) {
  saveStatus.value = { kind, text };
}

function pairForRightFrame(rightId, rightFrame) {
  rightId = Number(rightId);
  rightFrame = Number(rightFrame);
  for (const pair of pairs.value.values()) {
    if (
      pair.rightId === rightId
      && pair.rightFrameIndex === rightFrame
    ) {
      return pair;
    }
  }
  return null;
}

function firstPairForRight(rightId) {
  rightId = Number(rightId);
  for (const pair of pairs.value.values()) {
    if (pair.rightId === rightId) {
      return pair;
    }
  }
  return null;
}

function firstFrameForFilter(item) {
  if (!item) {
    return 0;
  }
  const frameCount = frameCountFor(item);
  for (let frame = 0; frame < frameCount; ++frame) {
    const pair = pairForLeftFrame(item.id, frame);
    if (filter.value === "unpaired" && !pair) {
      return frame;
    }
    if (filter.value === "mapped" && pair) {
      return frame;
    }
    if (
      filter.value === "low"
      && pair
      && pair.score < LOW_CONFIDENCE
    ) {
      return frame;
    }
  }
  return 0;
}

function persistSelectionState() {
  const pair = selectedLeftId.value === null
    ? null
    : pairForLeftFrame(selectedLeftId.value, selectedLeftFrame.value);
  const rightDiffers = !pair
    || selectedCandidateId.value !== pair.rightId
    || selectedRightFrame.value !== pair.rightFrameIndex;
  updateViewState({
    pair: selectedLeftId.value === null
      ? ""
      : framePairKey(selectedLeftId.value, selectedLeftFrame.value),
    left: null,
    leftFrame: null,
    right: rightDiffers ? selectedCandidateId.value : null,
    rightFrame: rightDiffers ? selectedRightFrame.value : null,
    side: selectedSide.value,
  });
  saveViewPreferences();
}

function restoreSelectionState() {
  const locationState = viewStateFromLocation();
  const hasExplicitLocationSelection =
    locationState.leftId !== null || locationState.rightId !== null;
  const fallback = !hasExplicitLocationSelection ? storedSelectionFallback : null;
  const state = fallback
    ? {
      leftId: Number.isFinite(Number(fallback.leftId))
        ? Number(fallback.leftId)
        : null,
      leftFrame: Number.isFinite(Number(fallback.leftFrame))
        ? Number(fallback.leftFrame)
        : null,
      rightId: fallback.rightId !== null && Number.isFinite(Number(fallback.rightId))
        ? Number(fallback.rightId)
        : null,
      rightFrame: fallback.rightFrame !== null && Number.isFinite(Number(fallback.rightFrame))
        ? Number(fallback.rightFrame)
        : null,
      side: typeof fallback.side === "string" ? fallback.side : "",
    }
    : locationState;
  let item = leftItems.value.find(
    (candidate) => candidate.id === state.leftId
  );
  if (!item && state.rightId !== null) {
    const candidatePair = pairForRightFrame(
      state.rightId,
      state.rightFrame ?? 0
    ) || firstPairForRight(state.rightId);
    item = candidatePair
      ? leftItems.value.find(
        (candidate) => candidate.id === candidatePair.leftId
      )
      : null;
  }
  item ||= leftItems.value[0];
  if (!item) {
    selectedLeftId.value = null;
    selectedCandidateId.value = null;
    return;
  }

  selectedLeftId.value = item.id;
  const frameCount = frameCountFor(item);
  selectedLeftFrame.value =
    state.leftFrame !== null && state.leftFrame < frameCount
      ? state.leftFrame
      : firstFrameForFilter(item);
  const pair = pairForLeftFrame(item.id, selectedLeftFrame.value);
  const hasLocationSelection =
    state.leftId !== null || state.rightId !== null;
  if (hasLocationSelection && !pair && filter.value === "mapped") {
    filter.value = "all";
  }
  const firstCandidate = (item.candidates || []).find(
    (candidate) => !isSameResource(item, rightById.value.get(candidate.id))
  );
  if (pair) {
    selectedCandidateId.value = pair.rightId;
    selectedRightFrame.value = pair.rightFrameIndex;
  } else if (
    state.rightId !== null
    && rightById.value.has(state.rightId)
    && !isSameResource(item, rightById.value.get(state.rightId))
  ) {
    selectedCandidateId.value = state.rightId;
    const right = rightById.value.get(state.rightId);
    selectedRightFrame.value =
      state.rightFrame !== null
      && state.rightFrame < frameCountFor(right)
        ? state.rightFrame
        : 0;
  } else {
    selectedCandidateId.value = firstCandidate?.id ?? null;
    selectedRightFrame.value = 0;
  }
  selectedSide.value = state.side === "right" ? "right" : "left";
  alignSelectedRows();
}

function selectLeft(leftId) {
  selectedLeftId.value = leftId;
  const item = leftItems.value.find((candidate) => candidate.id === leftId);
  selectedLeftFrame.value = firstFrameForFilter(item);
  selectedSide.value = "left";
  const pair = pairForLeftFrame(leftId, selectedLeftFrame.value);
  if (pair) {
    selectedCandidateId.value = pair.rightId;
    selectedRightFrame.value = pair.rightFrameIndex;
  } else {
    const firstCandidate = (item?.candidates || []).find(
      (candidate) => !isSameResource(item, rightById.value.get(candidate.id))
    );
    selectedCandidateId.value = firstCandidate?.id ?? null;
    selectedRightFrame.value = 0;
  }
  if (pair) {
    alignSelectedRows();
  } else {
    scrollSelectedRowIntoView("left");
  }
  persistSelectionState();
}

function assignPair(
  leftId,
  leftFrame,
  rightId,
  rightFrame,
  suppliedScore = null
) {
  const left = leftItems.value.find((item) => item.id === leftId);
  const right = rightById.value.get(rightId);
  if (!left || !right) {
    return;
  }
  if (isSameResource(left, right)) {
    showToast("不能将资源映射到自身", true);
    return;
  }
  leftFrame = Number(leftFrame);
  rightFrame = Number(rightFrame);
  if (
    leftFrame < 0
    || leftFrame >= frameCountFor(left)
    || rightFrame < 0
    || rightFrame >= frameCountFor(right)
  ) {
    return;
  }
  const leftKey = framePairKey(leftId, leftFrame);
  const external = externalPairs.value.get(leftKey);
  if (external) {
    const names = Array.isArray(external.mappingNames) && external.mappingNames.length
      ? external.mappingNames.join(", ")
      : (external.mappingName || "其他映射");
    showToast(
      `该目标帧已在其他映射 (${names}) 中映射，不能重复绑定；请先在 ${names} 中解绑`,
      true
    );
    return;
  }
  const current = pairs.value.get(leftKey);
  const existingSourcePair = pairForRightFrame(rightId, rightFrame);

  const next = new Map(pairs.value);
  const candidate = left.candidates?.find((item) => item.id === rightId);
  const keepsCutout = current
    && current.rightId === rightId
    && current.rightFrameIndex === rightFrame;
  const effectiveProcess = current?.process
    ? { ...current.process }
    : { ...(documentProcess.value || {}) };
  const effectiveAlgorithm = String(effectiveProcess.algorithm || "").trim();
  const defaultCutout = String(effectiveProcess.cutout || "").toLowerCase();
  const effectiveCutoutMode = current?.cutoutMode
    || (
      effectiveAlgorithm.startsWith("special.")
      && !(effectiveAlgorithm === "special.foreground" && defaultCutout === "manual")
        ? "builtin"
        : (defaultCutout === "auto" || defaultCutout === "manual" ? defaultCutout : "none")
    );
  next.set(leftKey, {
    leftId,
    leftFrameIndex: leftFrame,
    rightId,
    rightFrameIndex: rightFrame,
    score: suppliedScore ?? candidate?.score ?? current?.score ?? 0,
    locked: false,
    cutoutMode: effectiveCutoutMode,
    process: effectiveProcess,
    hasCutout: Boolean(
      (keepsCutout && current?.hasCutout)
      || existingSourcePair?.hasCutout
    ),
  });
  pairs.value = next;
  selectedLeftId.value = leftId;
  selectedLeftFrame.value = leftFrame;
  selectedCandidateId.value = rightId;
  selectedRightFrame.value = rightFrame;
  markDirty();
  alignSelectedRows();
  persistSelectionState();
}

function clearPair(leftId, leftFrame) {
  if (leftId === null) {
    return;
  }
  const key = framePairKey(leftId, leftFrame);
  const pair = pairs.value.get(key);
  if (!pair) {
    return;
  }
  const next = new Map(pairs.value);
  next.delete(key);
  pairs.value = next;
  const left = leftItems.value.find((item) => item.id === leftId);
  if (left) {
    showToast(`已解绑 ${left.name} 帧 ${Number(leftFrame) + 1}`);
  }
  markDirty();
}

async function setCutoutMode(mode) {
  const pair = currentPair.value;
  if (!pair || selectedLeftId.value === null) {
    showToast("请先选择一个已映射的帧", true);
    return;
  }
  const docProcess = documentProcess.value || {};
  const docAlgorithm = String(docProcess.algorithm || "").trim();
  const docHasBuiltin = docAlgorithm.startsWith("special.");
  const currentAlgorithm = String(pair.process?.algorithm || "").trim();
  const builtinAlgorithm = docHasBuiltin
    ? docAlgorithm
    : (currentAlgorithm.startsWith("special.") ? currentAlgorithm : "");

  if (mode === "builtin" && !builtinAlgorithm) {
    return;
  }

  let changed = false;
  if (pair.cutoutMode !== mode) {
    const next = new Map(pairs.value);
    const nextProcess = { ...(pair.process || {}) };
    if (mode === "builtin") {
      nextProcess.algorithm = builtinAlgorithm;
      if (Object.prototype.hasOwnProperty.call(docProcess, "cutout")) {
        nextProcess.cutout = docProcess.cutout;
      } else {
        delete nextProcess.cutout;
      }
      if (Object.prototype.hasOwnProperty.call(docProcess, "operations")) {
        nextProcess.operations = docProcess.operations;
      } else if (Array.isArray(nextProcess.operations) && nextProcess.operations.length === 0) {
        delete nextProcess.operations;
      }
      if (Object.prototype.hasOwnProperty.call(docProcess, "inputs")) {
        nextProcess.inputs = docProcess.inputs;
      } else if (Array.isArray(nextProcess.inputs) && nextProcess.inputs.length === 0) {
        delete nextProcess.inputs;
      }
      if (Object.prototype.hasOwnProperty.call(docProcess, "mode")) {
        nextProcess.mode = docProcess.mode;
      } else if (nextProcess.mode === "replace") {
        delete nextProcess.mode;
      }
    } else {
      if (currentAlgorithm.startsWith("special.") || docHasBuiltin) {
        nextProcess.algorithm = "precomposed";
      }
      if (docHasBuiltin) {
        if (Array.isArray(docProcess.operations) && docProcess.operations.length > 0) {
          nextProcess.operations = [];
        }
        if (Array.isArray(docProcess.inputs) && docProcess.inputs.length > 0) {
          nextProcess.inputs = [];
        }
        if (String(docProcess.mode || "").toLowerCase() === "compose") {
          nextProcess.mode = "replace";
        }
      }
      nextProcess.cutout = mode.toUpperCase();
    }
    next.set(
      framePairKey(selectedLeftId.value, selectedLeftFrame.value),
      { ...pair, cutoutMode: mode, process: nextProcess }
    );
    pairs.value = next;
    changed = true;
    markDirty();
  }
  if (mode !== "manual") {
    return;
  }
  if (changed || saveTimer !== null) {
    const saved = await savePairs(true);
    if (!saved) {
      return;
    }
  }
  try {
    const embedded = Boolean(props.shellContext?.embedded);
    const result = await request("api/manual-cutout", {
      method: "POST",
      body: JSON.stringify({
        mapping: activeMappingName.value || mappingNameFromLocation(),
        frame: pair.rightFrameIndex,
        pair: framePairKey(
          pair.leftId,
          pair.leftFrameIndex
        ),
        openInBrowser: !embedded,
      }),
    });
    if (embedded && props.shellContext?.onOpenTab) {
      const fullMapping = result.mapping || activeMappingName.value || mappingNameFromLocation();
      const shortName = result.mappingShort || activeMappingName.value || fullMapping.split("/").pop() || "Contour";
      const targetPair = result.pair || framePairKey(pair.leftId, pair.leftFrameIndex);
      const targetFrame = Number.isInteger(Number(result.frame))
        ? Number(result.frame)
        : pair.leftFrameIndex;
      props.shellContext.onOpenTab({
        kind: "contour",
        key: `contour:${currentModId()}:${currentConfigName()}:${shortName}`,
        title: shortName,
        subtitle: `#${pair.leftFrameIndex}`,
        params: {
          mod: currentModId(),
          config: currentConfigName(),
          mapping: fullMapping,
          mappingShort: shortName,
          pair: targetPair,
          frame: targetFrame,
        },
      });
    }
  } catch (error) {
    showToast(error.message, true);
  }
}

function updatePairProcess(patch) {
  const pair = currentPair.value;
  if (!pair || selectedLeftId.value === null || !patch) {
    showToast("请先选择一个已映射的帧", true);
    return;
  }
  const applyProcessPatch = (existing) => {
    const nextProcess = { ...(existing.process || {}) };
    if (Object.prototype.hasOwnProperty.call(patch, "fit")) {
      const fitValue = typeof patch.fit === "string" ? patch.fit.trim() : "";
      if (fitValue) {
        nextProcess.fit = fitValue;
      } else {
        delete nextProcess.fit;
      }
    }
    if (Object.prototype.hasOwnProperty.call(patch, "trim")) {
      const numericTrim =
        typeof patch.trim === "number" && Number.isInteger(patch.trim)
          ? Math.max(0, Math.min(255, patch.trim))
          : null;
      if (numericTrim !== null) {
        nextProcess.trim = numericTrim;
      } else if (
        typeof documentProcess.value?.trim === "number"
        && Number.isInteger(documentProcess.value.trim)
      ) {
        nextProcess.trim = false;
      } else {
        delete nextProcess.trim;
      }
    }
    if (Object.prototype.hasOwnProperty.call(patch, "crop")) {
      if (patch.crop && typeof patch.crop === "object") {
        nextProcess.crop = {
          x: Math.round(Number(patch.crop.x) || 0),
          y: Math.round(Number(patch.crop.y) || 0),
          width: Math.max(1, Math.round(Number(patch.crop.width) || 1)),
          height: Math.max(1, Math.round(Number(patch.crop.height) || 1)),
        };
      } else {
        delete nextProcess.crop;
      }
    }
    if (Object.prototype.hasOwnProperty.call(patch, "flipX")) {
      if (patch.flipX) {
        nextProcess.flipX = true;
      } else {
        delete nextProcess.flipX;
      }
    }
    if (Object.prototype.hasOwnProperty.call(patch, "keepBlackBorder")) {
      if (patch.keepBlackBorder) {
        nextProcess.keepBlackBorder = true;
      } else if (documentProcess.value?.keepBlackBorder === true) {
        nextProcess.keepBlackBorder = false;
      } else {
        delete nextProcess.keepBlackBorder;
      }
    }
    return {
      ...existing,
      process: nextProcess,
    };
  };

  const next = new Map(pairs.value);
  let updatedCount = 0;
  if (patch.applyToAnimation) {
    for (const [key, candidate] of pairs.value) {
      if (candidate.leftId !== pair.leftId) {
        continue;
      }
      next.set(key, applyProcessPatch(candidate));
      updatedCount += 1;
    }
  } else {
    const key = framePairKey(pair.leftId, pair.leftFrameIndex);
    next.set(key, applyProcessPatch(pair));
    updatedCount = 1;
  }
  pairs.value = next;
  markDirty();
  if (patch.toastMessage) {
    showToast(patch.toastMessage.replace("{count}", String(updatedCount)));
  }
}

function cloneJson(value) {
  return JSON.parse(JSON.stringify(value));
}

function describePairConfig(process, cutoutMode) {
  const parts = [];
  const crop = process?.crop;
  if (
    crop
    && typeof crop === "object"
    && Number.isFinite(Number(crop.width))
    && Number.isFinite(Number(crop.height))
  ) {
    parts.push(
      `裁剪 ${Math.round(Number(crop.x) || 0)},${Math.round(Number(crop.y) || 0)} `
      + `${Math.round(Number(crop.width))}×${Math.round(Number(crop.height))}`
    );
  } else {
    const hasNumericTrim =
      typeof process?.trim === "number"
      && Number.isInteger(process.trim)
      && process.trim >= 0
      && process.trim <= 255;
    if (typeof process?.fit === "string" && process.fit.trim()) {
      const normalizedFit = process.fit
        .trim()
        .toUpperCase()
        .replaceAll("-", "_")
        .replaceAll(" ", "_");
      const fitLabels = {
        ASPECT_FIT: "填充适配",
        WIDTH_FIT: "宽满适配",
        FIT_WIDTH: "宽满适配",
        STRETCH: "拉伸",
        FILL: "拉伸",
        COVER: "裁剪适配",
        CROP: "裁剪适配",
        CROP_FIT: "裁剪适配",
      };
      if (hasNumericTrim && (normalizedFit === "ASPECT_FIT" || normalizedFit === "CONTAIN")) {
        parts.push("前景填满");
      } else {
        parts.push(fitLabels[normalizedFit] || process.fit.trim());
        if (hasNumericTrim) {
          parts.push(`trim=${process.trim}`);
        }
      }
    } else if (hasNumericTrim) {
      parts.push("前景填满");
    }
  }
  if (process?.flipX === true) {
    parts.push("水平翻转");
  }
  if (process?.keepBlackBorder === true) {
    parts.push("保留黑边");
  } else if (process?.keepBlackBorder === false) {
    parts.push("不保留黑边");
  }
  if (process?.metadata?.preserveAspectRatio === true) {
    parts.push("保持比例");
  }
  if (cutoutMode === "builtin") {
    parts.push("内置算法");
  } else if (cutoutMode === "auto") {
    parts.push("自动抠图");
  } else if (cutoutMode === "manual") {
    parts.push("手工抠图");
  } else if (cutoutMode === "none" && String(process?.algorithm || "") === "precomposed") {
    parts.push("不抠图");
  }
  return parts.length ? parts.join(" / ") : "默认配置";
}

function loadCopiedPairConfig() {
  try {
    const raw = localStorage.getItem(COPIED_CONFIG_STORAGE_KEY);
    if (!raw) {
      copiedPairConfig.value = null;
      return;
    }
    const parsed = JSON.parse(raw);
    if (
      parsed
      && typeof parsed === "object"
      && parsed.process
      && typeof parsed.process === "object"
    ) {
      copiedPairConfig.value = parsed;
      return;
    }
  } catch {
    // Ignore invalid clipboard payload in storage.
  }
  copiedPairConfig.value = null;
}

function handleStorageEvent(event) {
  if (event.key === COPIED_CONFIG_STORAGE_KEY) {
    loadCopiedPairConfig();
  }
}

function copyPairConfig() {
  const pair = currentPair.value;
  const left = selectedLeft.value;
  if (!pair || !left) {
    showToast("请先选择一个已映射的帧", true);
    return;
  }
  const process = cloneJson(pair.process || {});
  const cutoutMode = pair.cutoutMode || "none";
  const label = `${left.name} ${frameLabel(left, pair.leftFrameIndex)}`;
  const summary = describePairConfig(process, cutoutMode);
  const payload = {
    sourceLabel: label,
    summary,
    mappingScope: candidateStorageScope.value,
    cutoutMode,
    process,
  };
  copiedPairConfig.value = payload;
  try {
    localStorage.setItem(COPIED_CONFIG_STORAGE_KEY, JSON.stringify(payload));
  } catch {
    // Ignore storage failures.
  }
  showToast(`已复制 ${label} 的配置（${summary}）`);
}

function pastePairConfig() {
  const pair = currentPair.value;
  const left = selectedLeft.value;
  const copied = copiedPairConfig.value;
  if (!pair || !left) {
    showToast("请先选择一个已映射的帧", true);
    return;
  }
  if (!copied || !copied.process || typeof copied.process !== "object") {
    showToast("请先复制一个映射的配置", true);
    return;
  }
  let nextProcess;
  let nextCutoutMode = pair.cutoutMode || "none";
  const sameScope = copied.mappingScope === candidateStorageScope.value;
  if (sameScope) {
    nextProcess = cloneJson(copied.process);
    nextCutoutMode = copied.cutoutMode || "none";
  } else {
    nextProcess = cloneJson(documentProcess.value || {});
    const targetFixedSpecial = String(nextProcess.algorithm || "").startsWith("special.");
    const sourceProcess = copied.process;
    for (const key of ["fit", "crop", "trim", "flipX", "keepBlackBorder"]) {
      if (Object.prototype.hasOwnProperty.call(sourceProcess, key)) {
        nextProcess[key] = cloneJson(sourceProcess[key]);
      } else {
        delete nextProcess[key];
      }
    }
    if (!targetFixedSpecial && copied.cutoutMode !== "builtin") {
      if (Object.prototype.hasOwnProperty.call(sourceProcess, "cutout")) {
        nextProcess.cutout = sourceProcess.cutout;
      } else {
        delete nextProcess.cutout;
      }
      nextCutoutMode = copied.cutoutMode || "none";
    }
  }
  const next = new Map(pairs.value);
  next.set(framePairKey(pair.leftId, pair.leftFrameIndex), {
    ...pair,
    cutoutMode: nextCutoutMode,
    process: nextProcess,
  });
  pairs.value = next;
  markDirty();
  const targetLabel = `${left.name} ${frameLabel(left, pair.leftFrameIndex)}`;
  const summary = describePairConfig(nextProcess, nextCutoutMode);
  showToast(`已粘贴配置到 ${targetLabel}（${summary}）`);
}

function revealRowInScroller(row, scroller) {
  if (!row || !scroller) {
    return;
  }
  const scrollerRect = scroller.getBoundingClientRect();
  const rowRect = row.getBoundingClientRect();
  const headerBottom =
    scroller.querySelector("thead")?.getBoundingClientRect().bottom
    ?? scrollerRect.top;
  const topLimit = headerBottom + 3;
  const bottomLimit = scrollerRect.bottom - 3;

  if (rowRect.top < topLimit) {
    scroller.scrollTop -= topLimit - rowRect.top;
  } else if (rowRect.bottom > bottomLimit) {
    scroller.scrollTop += rowRect.bottom - bottomLimit;
  }
}

function scrollSelectedRowIntoView(side) {
  void nextTick(() => {
    if (side === "right") {
      candidatePanel.value?.revealSelectedFrame();
      return;
    }
    const mappingRoot = document.querySelector("mapping-panel")?.shadowRoot;
    const row =
      mappingRoot?.querySelector(".frame-row.is-active")
      || mappingRoot?.querySelector(".pair-row.is-active");
    if (!row) {
      return;
    }
    const scroller = row.closest(".sheet-wrap");
    if (scroller) {
      revealRowInScroller(row, scroller);
    } else {
      row.scrollIntoView({ block: "nearest", inline: "nearest" });
    }
  });
}

function alignSelectedRows() {
  void nextTick(() => {
    candidatePanel.value?.revealSelectedFrame();
    requestAnimationFrame(() => {
      const mappingRoot = document.querySelector("mapping-panel")?.shadowRoot;
      const leftRow =
        mappingRoot?.querySelector(".frame-row.is-active")
        || mappingRoot?.querySelector(".pair-row.is-active");
      const rightRow =
        document.querySelector(".candidate-pane .frame-row.is-active")
        || document.querySelector(
          ".candidate-pane .candidate-sheet tbody tr.is-active"
        );
      if (!leftRow) {
        return;
      }
      const leftScroller = leftRow.closest(".sheet-wrap");
      const rightScroller = rightRow?.closest(".candidate-table-wrap") || null;
      if (!leftScroller || !rightRow || !rightScroller) {
        if (leftScroller) {
          revealRowInScroller(leftRow, leftScroller);
        } else {
          leftRow.scrollIntoView({ block: "nearest", inline: "nearest" });
        }
        if (!rightRow) {
          return;
        }
        rightRow.scrollIntoView({ block: "nearest", inline: "nearest" });
        return;
      }

      revealRowInScroller(leftRow, leftScroller);
      revealRowInScroller(rightRow, rightScroller);
      const leftTop =
        leftRow.getBoundingClientRect().top
        - leftScroller.getBoundingClientRect().top;
      const rightTop =
        rightRow.getBoundingClientRect().top
        - rightScroller.getBoundingClientRect().top;
      const maximum = Math.max(
        0,
        rightScroller.scrollHeight - rightScroller.clientHeight
      );
      rightScroller.scrollTop = Math.min(
        maximum,
        Math.max(0, rightScroller.scrollTop + rightTop - leftTop)
      );
    });
  });
}

function selectCandidate(rightId) {
  const changed = selectedCandidateId.value !== rightId;
  selectedCandidateId.value = rightId;
  selectedSide.value = "right";
  const rightItem = rightById.value.get(rightId);
  const frameCount = frameCountFor(rightItem);
  if (changed || selectedRightFrame.value >= frameCount) {
    selectedRightFrame.value = 0;
  }
  scrollSelectedRowIntoView("right");
  persistSelectionState();
}

function selectFrame({ side, frame }) {
  selectedSide.value = side === "right" ? "right" : "left";
  if (selectedSide.value === "right") {
    selectedRightFrame.value = Number(frame);
    scrollSelectedRowIntoView("right");
    persistSelectionState();
  } else {
    selectedLeftFrame.value = Number(frame);
    const pair = pairForLeftFrame(
      selectedLeftId.value,
      selectedLeftFrame.value
    );
    if (pair) {
      selectedCandidateId.value = pair.rightId;
      selectedRightFrame.value = pair.rightFrameIndex;
      alignSelectedRows();
    } else {
      scrollSelectedRowIntoView("left");
    }
    persistSelectionState();
  }
}

function setLeftFilter(nextFilter) {
  filter.value = nextFilter;
  saveViewPreferences();
  if (selectedLeft.value) {
    selectLeft(selectedLeft.value.id);
  }
}

function setLeftSearch(nextSearch) {
  search.value = nextSearch;
  saveViewPreferences();
}

function setLeftDeduplicate(nextValue) {
  deduplicateFrames.value = Boolean(nextValue);
  saveViewPreferences();
}

function availablePaneWidth() {
  if (!workspace.value) {
    return 0;
  }
  const style = getComputedStyle(workspace.value);
  const padding = Number.parseFloat(style.paddingLeft)
    + Number.parseFloat(style.paddingRight);
  return Math.max(
    0,
    workspace.value.clientWidth - padding - PANE_RESIZER_WIDTH * 2
  );
}

function clamp(value, minimum, maximum) {
  return Math.round(Math.min(maximum, Math.max(minimum, value)));
}

function fitPaneWidths() {
  if (window.innerWidth <= 1120) {
    return;
  }
  const available = availablePaneWidth();
  if (!available) {
    return;
  }
  const maxCombined = available - MIN_PREVIEW_PANE;
  const middle = clamp(
    middlePaneWidth.value,
    MIN_MIDDLE_PANE,
    Math.max(MIN_MIDDLE_PANE, maxCombined - MIN_LEFT_PANE)
  );
  const left = clamp(
    leftPaneWidth.value,
    MIN_LEFT_PANE,
    Math.max(MIN_LEFT_PANE, maxCombined - middle)
  );
  leftPaneWidth.value = left;
  middlePaneWidth.value = middle;
}

function savePaneWidths() {
  try {
    localStorage.setItem(PANE_STORAGE_KEY, JSON.stringify({
      left: leftPaneWidth.value,
      middle: middlePaneWidth.value,
    }));
  } catch {
    // Resizing remains functional when browser storage is unavailable.
  }
}

function loadPaneWidths() {
  try {
    const saved = JSON.parse(localStorage.getItem(PANE_STORAGE_KEY));
    if (Number.isFinite(saved?.left)) {
      leftPaneWidth.value = saved.left;
    }
    if (Number.isFinite(saved?.middle)) {
      middlePaneWidth.value = saved.middle;
    }
  } catch {
    // Ignore invalid persisted layout values.
  }
  fitPaneWidths();
}

function resetPaneWidths() {
  leftPaneWidth.value = DEFAULT_LEFT_PANE;
  middlePaneWidth.value = DEFAULT_MIDDLE_PANE;
  fitPaneWidths();
  savePaneWidths();
}

function movePaneResize(event) {
  if (!paneResize) {
    return;
  }
  const delta = event.clientX - paneResize.startX;
  if (paneResize.side === "left") {
    const maximum = Math.max(
      MIN_LEFT_PANE,
      paneResize.available
        - middlePaneWidth.value
        - MIN_PREVIEW_PANE
    );
    leftPaneWidth.value = clamp(
      paneResize.left + delta,
      MIN_LEFT_PANE,
      maximum
    );
  } else {
    const maximum = Math.max(
      MIN_MIDDLE_PANE,
      paneResize.available
        - leftPaneWidth.value
        - MIN_PREVIEW_PANE
    );
    middlePaneWidth.value = clamp(
      paneResize.middle + delta,
      MIN_MIDDLE_PANE,
      maximum
    );
  }
}

function stopPaneResize() {
  if (!paneResize) {
    return;
  }
  paneResize = null;
  resizingPane.value = null;
  document.body.classList.remove("is-resizing-panes");
  window.removeEventListener("pointermove", movePaneResize);
  window.removeEventListener("pointerup", stopPaneResize);
  window.removeEventListener("pointercancel", stopPaneResize);
  savePaneWidths();
}

function startPaneResize(side, event) {
  event.preventDefault();
  stopPaneResize();
  paneResize = {
    side,
    startX: event.clientX,
    left: leftPaneWidth.value,
    middle: middlePaneWidth.value,
    available: availablePaneWidth(),
  };
  resizingPane.value = side;
  document.body.classList.add("is-resizing-panes");
  window.addEventListener("pointermove", movePaneResize);
  window.addEventListener("pointerup", stopPaneResize);
  window.addEventListener("pointercancel", stopPaneResize);
}

function addMapping() {
  openResourcePicker("left");
}

function addCandidate() {
  openResourcePicker("right");
}

function openResourcePicker(side) {
  resourcePicker.value = {
    open: true,
    side,
    busy: false,
    error: "",
  };
}

function closeResourcePicker() {
  if (!resourcePicker.value.busy) {
    resourcePicker.value.open = false;
  }
}

async function confirmResourcePicker({ side, ids }) {
  resourcePicker.value.busy = true;
  resourcePicker.value.error = "";
  try {
    const payload = await request("api/add-resources", {
      method: "POST",
      body: JSON.stringify({ side, ids }),
    });
    applyData(payload.data);
    const itemId = Number(payload.itemIds?.[0]);
    if (side === "left" && Number.isFinite(itemId)) {
      filter.value = "all";
      selectLeft(itemId);
    } else if (side === "right" && Number.isFinite(itemId)) {
      selectCandidate(itemId);
    }
    resourcePicker.value.open = false;
    const failures = payload.failures?.length || 0;
    showToast(
      failures
        ? `已添加 ${payload.itemIds.length} 个文件，${failures} 个失败`
        : `已添加 ${payload.itemIds.length} 个文件`
    );
  } catch (error) {
    resourcePicker.value.error = error.message;
  } finally {
    resourcePicker.value.busy = false;
  }
}

async function autoMap() {
  setSaveStatus("saving", "自动映射中");
  try {
    applyData(await request("api/auto-map", { method: "POST" }));
    await savePairs(true);
    showToast("自动映射已生成并保存");
  } catch (error) {
    setSaveStatus("error", "自动映射失败");
    showToast(error.message, true);
  }
}

function pairPayload() {
  const payload = [];
  for (const pair of pairs.value.values()) {
    const left = leftItems.value.find((item) => item.id === pair.leftId);
    const right = rightById.value.get(pair.rightId);
    if (left && right) {
      const leftReference = frameReference(left, pair.leftFrameIndex);
      const rightReference = frameReference(right, pair.rightFrameIndex);
      payload.push({
        left: left.name,
        leftFrameIndex: pair.leftFrameIndex,
        leftGroup: leftReference.group,
        leftFrame: leftReference.frame,
        right: right.name,
        rightFrameIndex: pair.rightFrameIndex,
        rightGroup: rightReference.group,
        rightFrame: rightReference.frame,
        score: pair.score,
        locked: false,
        cutoutMode: pair.cutoutMode || "none",
        process: pair.process || {},
      });
    }
  }
  return payload;
}

async function savePairs(silent = true) {
  clearTimeout(saveTimer);
  saveTimer = null;
  if (!leftItems.value.length) {
    return true;
  }
  setSaveStatus("saving", "保存中");
  try {
    const payload = await request("api/pairs", {
      method: "POST",
      body: JSON.stringify({
        mapping: mappingNameFromLocation(),
        pairs: pairPayload(),
      }),
    });
    pairingsPath.value = payload.path || pairingsPath.value;
    setSaveStatus("saved", "已自动保存");
    props.shellContext?.onMetaChange?.({ dirty: false });
    props.shellContext?.onDataChanged?.({
      scope: "mapping",
      mapping: activeMappingName.value || mappingNameFromLocation(),
    });
    if (!silent) {
      showToast(`已保存 ${payload.count} 组配对`);
    }
    return true;
  } catch (error) {
    setSaveStatus("error", "保存失败");
    showToast(error.message, true);
    return false;
  }
}

function markDirty() {
  setSaveStatus("saving", "待保存");
  props.shellContext?.onMetaChange?.({ dirty: true });
  clearTimeout(saveTimer);
  saveTimer = setTimeout(() => {
    void savePairs(true);
  }, SAVE_DELAY);
}

async function refreshScanStatus() {
  try {
    const status = await request("api/status");
    if (status.scanning) {
      scanning.value = true;
      setSaveStatus("", "正在扫描");
      void pollScan();
    } else if (status.error) {
      scanning.value = false;
      setSaveStatus("error", "扫描失败");
    }
  } catch {
    // Status polling is best-effort while the editor starts.
  }
}

async function pollScan() {
  clearTimeout(scanTimer);
  try {
    const status = await request("api/status");
    if (status.scanning) {
      scanTimer = setTimeout(() => void pollScan(), 320);
      return;
    }
    scanning.value = false;
    if (status.error) {
      setSaveStatus("error", "扫描失败");
      showToast(status.error, true);
      return;
    }
    await loadData();
    showToast("扫描和自动配对完成");
  } catch (error) {
    scanning.value = false;
    setSaveStatus("error", "扫描失败");
    showToast(error.message, true);
  }
}

function applyData(data) {
  dataRevision.value = Number(data.dataRevision || 0);
  contentRevision.value = Number(data.maskRevision || 0);
  leftItems.value = data.leftItems || [];
  rightItems.value = data.rightItems || [];
  if (data.mappingName) {
    activeMappingName.value = data.mappingName;
  }
  setMappingNameInLocation(data.mappingName);
  if (!viewStateHydrated) {
    loadViewPreferences(activeMappingName.value);
  }
  pairingsPath.value = data.pairingsPath || "";
  documentProcess.value =
    data.documentProcess && typeof data.documentProcess === "object"
      ? data.documentProcess
      : {};
  const next = new Map();
  for (const pair of data.pairs || []) {
    const leftId = Number(pair.leftId);
    const leftFrameIndex = Number(pair.leftFrameIndex || 0);
    const rightId = Number(pair.rightId);
    const rightFrameIndex = Number(pair.rightFrameIndex || 0);
    const process = pair.process || {};
    const algorithm = String(process.algorithm || "").trim();
    const fallbackCutoutMode = algorithm.startsWith("special.")
      ? "builtin"
      : "none";
    next.set(framePairKey(leftId, leftFrameIndex), {
      leftId,
      leftFrameIndex,
      rightId,
      rightFrameIndex,
      score: Number(pair.score || 0),
      locked: false,
      cutoutMode: pair.cutoutMode || fallbackCutoutMode,
      process,
      hasCutout: Boolean(pair.hasCutout),
    });
  }
  pairs.value = next;
  const nextExternal = new Map();
  for (const external of data.externalPairs || []) {
    const leftId = Number(external.leftId);
    const leftFrameIndex = Number(external.leftFrameIndex || 0);
    if (Number.isFinite(leftId) && Number.isFinite(leftFrameIndex)) {
      nextExternal.set(framePairKey(leftId, leftFrameIndex), {
        leftId,
        leftFrameIndex,
        target: String(external.target || ""),
        mappingName: String(external.mappingName || ""),
        mappingNames: Array.isArray(external.mappingNames)
          ? external.mappingNames.map((value) => String(value))
          : (external.mappingName ? [String(external.mappingName)] : []),
        source: String(external.source || ""),
        sourceName: String(external.sourceName || ""),
        entries: Array.isArray(external.entries) ? external.entries : [],
      });
    }
  }
  externalPairs.value = nextExternal;
  const animations = new Map();
  for (const animation of data.animations || []) {
    const leftId = Number(animation.leftId);
    const rightId = Number(animation.rightId);
    if (Number.isFinite(leftId) && Number.isFinite(rightId)) {
      animations.set(leftId, {
        leftId,
        rightId,
        score: Number(animation.score || 0),
        process: animation.process || {},
      });
    }
  }
  animationPairs.value = animations;
  if (leftItems.value.length) {
    restoreSelectionState();
    persistSelectionState();
  }
  if (data.scanning) {
    scanning.value = true;
    setSaveStatus("", "正在扫描");
    scanTimer = setTimeout(() => void pollScan(), 320);
  } else if (data.error) {
    setSaveStatus("error", "扫描失败");
  } else if (leftItems.value.length) {
    setSaveStatus("saved", "已载入");
  }
}

async function loadData() {
  try {
    const mappingName = mappingNameFromLocation();
    if (mappingName) {
      const selection = await request("api/select-mapping", {
        method: "POST",
        body: JSON.stringify({ name: mappingName }),
      });
      applyData(selection.data || await request("api/data"));
    } else {
      applyData(await request("api/data"));
    }
  } catch (error) {
    showToast(error.message, true);
    setSaveStatus("error", "载入失败");
  }
}

function openExternalMapping(externalPair) {
  const targetMapping = String(externalPair?.mappingName || "").trim();
  if (!targetMapping) {
    return;
  }
  const mod = currentModId();
  const config = currentConfigName();
  if (props.shellContext?.embedded && props.shellContext?.onOpenTab) {
    props.shellContext.onOpenTab({
      kind: "def-pairing",
      key: `def-pairing:${mod}:${config}:${targetMapping}`,
      title: targetMapping,
      subtitle: "",
      params: {
        mod,
        config,
        mapping: targetMapping,
      },
    });
    return;
  }
  const url = new URL("/mapping/def-pairing/", location.origin);
  url.searchParams.set("mod", mod);
  url.searchParams.set("config", config);
  url.searchParams.set("mapping", targetMapping);
  window.open(url.toString(), "_blank", "noopener");
}

function openAnimationMapping(animation) {
  if (!animation) {
    return;
  }
  const mod = currentModId();
  const config = currentConfigName();
  const mapping = activeMappingName.value || mappingNameFromLocation();
  const singleFrame = Boolean(animation.singleFrame)
    && Number.isInteger(Number(animation.leftFrameIndex));
  const leftFrameIndex = singleFrame ? Number(animation.leftFrameIndex) : null;
  const leftItem = leftItems.value.find((item) => item.id === Number(animation.leftId));
  const rightItem = rightItems.value.find((item) => item.id === Number(animation.rightId));
  if (props.shellContext?.embedded && props.shellContext?.onOpenTab) {
    const baseTitle = (leftItem?.name || mapping || "Animation").replace(/\.\w+$/, "");
    const frameRef = singleFrame ? leftItem?.frames?.[leftFrameIndex] : null;
    const frameLabelText = frameRef
      ? `${frameRef.group ?? 0}:${frameRef.frame ?? leftFrameIndex}`
      : String(leftFrameIndex);
    const title = singleFrame ? `${baseTitle} #${frameLabelText}` : baseTitle;
    const key = singleFrame
      ? `animation:${mod}:${config}:${mapping}:${animation.leftId}:${leftFrameIndex}`
      : `animation:${mod}:${config}:${mapping}:${animation.leftId}:${animation.rightId}`;
    const params = {
      mod,
      config,
      mapping,
      leftId: Number(animation.leftId),
      rightId: Number(animation.rightId),
      leftName: leftItem?.name || "",
      rightName: rightItem?.name || "",
    };
    if (singleFrame) {
      params.leftFrameIndex = leftFrameIndex;
    }
    props.shellContext.onOpenTab({
      kind: "animation-mapping",
      key,
      title,
      subtitle: singleFrame && rightItem?.name
        ? rightItem.name.replace(/\.\w+$/, "")
        : "",
      params,
    });
    return;
  }
  const url = new URL("/mapping/animation/", location.origin);
  url.searchParams.set("mod", mod);
  url.searchParams.set("config", config);
  if (mapping) {
    url.searchParams.set("mapping", mapping);
  }
  url.searchParams.set("leftId", String(animation.leftId));
  url.searchParams.set("rightId", String(animation.rightId));
  if (leftItem?.name) {
    url.searchParams.set("leftName", leftItem.name);
  }
  if (rightItem?.name) {
    url.searchParams.set("rightName", rightItem.name);
  }
  if (singleFrame) {
    url.searchParams.set("leftFrameIndex", String(leftFrameIndex));
  }
  window.open(url.toString(), "_blank", "noopener");
}

function getLiveMainWindow() {
  if (mainWindowRef && !mainWindowRef.closed) {
    return mainWindowRef;
  }
  mainWindowRef = null;
  if (window.opener && !window.opener.closed) {
    try {
      if (
        window.opener.location.origin === location.origin
        && (
          window.opener.name === MAIN_WINDOW_NAME
          || /^\/main(?:\/[^/]+)?\/?$/.test(window.opener.location.pathname)
        )
      ) {
        return window.opener;
      }
    } catch {
      // Ignore cross-origin opener checks.
    }
  }
  return null;
}

function openInMain(detail) {
  const leftId = Number(detail?.leftId);
  const item = leftItems.value.find((candidate) => candidate.id === leftId);
  if (!item) {
    return;
  }
  const mod = currentModId();
  const config = currentConfigName();
  const frameNumber = Number(detail?.frame);
  const frame =
    detail?.kind === "frame"
    && Number.isInteger(frameNumber)
    && frameNumber >= 0
      ? frameNumber
      : null;
  const nonce = `${Date.now()}-${++mainJumpSequence}`;
  const target = {
    resourcePath: item.resourcePath || "",
    localPath: item.localPath || "",
    sourcePath: item.sourcePath || "",
    name: item.name || "",
    ext: item.extension || "",
    frame,
    nonce,
  };

  if (props.shellContext?.embedded && props.shellContext?.onJumpResource) {
    props.shellContext.onJumpResource(target);
    return;
  }

  const url = new URL(`/main/${encodeURIComponent(mod)}/`, location.origin);
  url.searchParams.set("config", config);

  const jumpParams = new URLSearchParams();
  jumpParams.set("jump", "1");
  if (target.resourcePath) {
    jumpParams.set("resourcePath", target.resourcePath);
  }
  if (target.localPath) {
    jumpParams.set("localPath", target.localPath);
  }
  if (target.sourcePath) {
    jumpParams.set("sourcePath", target.sourcePath);
  }
  if (target.name) {
    jumpParams.set("name", target.name);
  }
  if (target.ext) {
    jumpParams.set("ext", target.ext);
  }
  if (target.frame !== null) {
    jumpParams.set("frame", String(target.frame));
  }
  jumpParams.set("t", nonce);
  url.hash = jumpParams.toString();

  const existing = getLiveMainWindow();
  if (existing) {
    let sameContext = false;
    try {
      const existingUrl = new URL(existing.location.href);
      const pathMatch = existingUrl.pathname.match(/^\/main(?:\/([^/]+))?\/?$/);
      if (existingUrl.origin === location.origin && pathMatch) {
        const existingMod = pathMatch[1]
          ? decodeURIComponent(pathMatch[1])
          : "data";
        const existingConfig =
          existingUrl.searchParams.get("config") || "Real-ESRGAN";
        if (existingMod === mod && existingConfig === config) {
          sameContext = true;
          url.pathname = existingUrl.pathname;
          url.search = existingUrl.search;
        }
      }
      if (existing.name !== MAIN_WINDOW_NAME) {
        existing.name = MAIN_WINDOW_NAME;
      }
    } catch {
      sameContext = false;
    }

    if (sameContext) {
      try {
        existing.postMessage(
          { type: "vcmi-highres-main-jump", target },
          location.origin
        );
      } catch {
        // Fall back to hash navigation below.
      }
      // Calling window.open("", MAIN_WINDOW_NAME) inside a user gesture
      // switches browser tab focus to the existing named tab without reloading.
      const focused = window.open("", MAIN_WINDOW_NAME);
      if (focused) {
        mainWindowRef = focused;
      }
      try {
        existing.location.hash = url.hash;
        existing.focus();
      } catch {
        // Ignore focus or hash restrictions.
      }
      return;
    }

    const navigated = window.open(url.toString(), MAIN_WINDOW_NAME);
    if (navigated) {
      mainWindowRef = navigated;
      try {
        navigated.focus();
      } catch {
        // Ignore focus restrictions.
      }
      return;
    }
    try {
      existing.location.href = url.toString();
      existing.focus();
    } catch {
      // Ignore transient navigation errors.
    }
    return;
  }

  const targetWindow = window.open(url.toString(), MAIN_WINDOW_NAME);
  if (!targetWindow) {
    showToast("浏览器拦截了 Main 页面跳转，请允许弹出窗口", true);
    return;
  }
  mainWindowRef = targetWindow;
  try {
    targetWindow.focus();
  } catch {
    // Ignore focus restrictions.
  }
}

async function openConfigEditor() {
  configEditorError.value = "";
  try {
    const payload = await request("api/config");
    configEditorText.value = payload.text || "";
    configEditorPath.value = payload.path || "";
    configEditorOpen.value = true;
  } catch (error) {
    showToast(error.message, true);
  }
}

async function saveConfigEditor() {
  configEditorSaving.value = true;
  configEditorError.value = "";
  try {
    const payload = await request("api/config", {
      method: "POST",
      body: JSON.stringify({ text: configEditorText.value }),
    });
    applyData(payload.data);
    configEditorOpen.value = false;
    props.shellContext?.onDataChanged?.({
      scope: "mapping",
      mapping: activeMappingName.value || mappingNameFromLocation(),
    });
    showToast("映射 JSON 已保存并应用");
  } catch (error) {
    configEditorError.value = error.message;
  } finally {
    configEditorSaving.value = false;
  }
}

onMounted(() => {
  if (!props.shellContext?.embedded && window.name === MAIN_WINDOW_NAME) {
    window.name = "";
  }
  if (activeMappingName.value) {
    loadViewPreferences(activeMappingName.value);
  }
  void loadData();
  loadPaneWidths();
  loadCopiedPairConfig();
  window.addEventListener("resize", fitPaneWidths);
  window.addEventListener("keydown", onKeyDown);
  window.addEventListener("storage", handleStorageEvent);
  window.addEventListener("pagehide", saveViewPreferences);
  window.addEventListener("beforeunload", saveViewPreferences);
});

onBeforeUnmount(() => {
  clearTimeout(saveTimer);
  clearTimeout(scanTimer);
  clearTimeout(toastTimer);
  stopPaneResize();
  window.removeEventListener("resize", fitPaneWidths);
  window.removeEventListener("keydown", onKeyDown);
  window.removeEventListener("storage", handleStorageEvent);
  window.removeEventListener("pagehide", saveViewPreferences);
  window.removeEventListener("beforeunload", saveViewPreferences);
});

function onKeyDown(event) {
  if (props.shellContext && !props.shellContext.isActive?.()) {
    return;
  }
  if (
    event.target instanceof HTMLInputElement
    || event.target instanceof HTMLTextAreaElement
    || event.composedPath().some(
      (element) => element?.tagName === "MAPPING-PANEL"
    )
  ) {
    return;
  }
  if (event.key !== "ArrowUp" && event.key !== "ArrowDown") {
    return;
  }
  event.preventDefault();
  const sourceItem =
    selectedSide.value === "right" ? previewRight.value : selectedLeft.value;
  const frameCount = frameCountFor(sourceItem);
  if (!sourceItem) {
    return;
  }
  const delta = event.key === "ArrowDown" ? 1 : -1;
  const currentFrame =
    selectedSide.value === "right"
      ? selectedRightFrame.value
      : selectedLeftFrame.value;
  selectFrame({
    side: selectedSide.value,
    frame: (currentFrame + delta + frameCount) % frameCount,
  });
}

function updateParams(nextParams = {}) {
  if (!nextParams || typeof nextParams !== "object") {
    return;
  }
  if (typeof nextParams.pair === "string" && nextParams.pair.includes(":")) {
    const [rawLeftId, rawLeftFrame] = nextParams.pair.split(":");
    const leftId = Number(rawLeftId);
    const leftFrame = Number(rawLeftFrame);
    if (
      Number.isInteger(leftId)
      && leftItems.value.some((item) => item.id === leftId)
    ) {
      selectLeft(leftId, Number.isInteger(leftFrame) ? leftFrame : 0);
    }
  }
}

function activate(info = {}) {
  void nextTick(() => {
    fitPaneWidths();
  });
  if (info?.stale) {
    contentRevision.value += 1;
    if (Array.isArray(info.scopes) && info.scopes.includes("mapping")) {
      void loadData();
    } else {
      dataRevision.value += 1;
    }
  }
}

function deactivate() {
  saveViewPreferences();
}

async function save() {
  return savePairs(true);
}

defineExpose({
  updateParams,
  activate,
  deactivate,
  save,
});

</script>

<template>
  <main ref="workspace" class="workspace" :style="workspaceStyle">
    <PairingTable
      :items="leftItems"
      :all-count="leftItems.length"
      :right-by-id="rightById"
      :pairs="pairs"
      :external-pairs="externalPairs"
      :animations="animationPairs"
      :selected-id="selectedLeftId"
      :filter="filter"
      :search="search"
      :deduplicate-frames="deduplicateFrames"
      :low-confidence="LOW_CONFIDENCE"
      :cache-key="dataRevision"
      :selected-frame="selectedLeftFrame"
      :save-status="saveStatus"
      :pairings-path="pairingsPath"
      @select="selectLeft"
      @update:filter="setLeftFilter"
      @update:search="setLeftSearch"
      @update:deduplicate-frames="setLeftDeduplicate"
      @add="addMapping"
      @edit-config="openConfigEditor"
      @open-animation="openAnimationMapping"
      @open-main="openInMain"
      @clear="clearPair($event.leftId, $event.leftFrame)"
      @select-frame="selectFrame"
    />

    <div
      class="pane-resizer"
      :class="{ 'is-active': resizingPane === 'left' }"
      role="separator"
      aria-orientation="vertical"
      aria-label="调整映射列和待选列宽度"
      title="拖动调整宽度，双击恢复默认"
      @pointerdown="startPaneResize('left', $event)"
      @dblclick="resetPaneWidths"
    />

    <CandidatePanel
      ref="candidatePanel"
      :left-item="selectedLeft"
      :right-by-id="rightById"
      :pairs="pairs"
      :external-pair="currentExternalPair"
      :selected-candidate-id="selectedCandidateId"
      :low-confidence="LOW_CONFIDENCE"
      :cache-key="dataRevision"
      :selected-frame="selectedRightFrame"
      :storage-scope="candidateStorageScope"
      @select-candidate="selectCandidate"
      @bind="assignPair(
        selectedLeftId,
        selectedLeftFrame,
        $event,
        selectedRightFrame
      )"
      @add="addCandidate"
      @auto-map="autoMap"
      @select-frame="selectFrame"
    />

    <div
      class="pane-resizer"
      :class="{ 'is-active': resizingPane === 'middle' }"
      role="separator"
      aria-orientation="vertical"
      aria-label="调整待选列和对比列宽度"
      title="拖动调整宽度，双击恢复默认"
      @pointerdown="startPaneResize('middle', $event)"
      @dblclick="resetPaneWidths"
    />

    <aside class="pane preview-pane" aria-label="固定对比预览">
      <ComparisonPreview
        ref="comparisonPreview"
        :left-item="selectedLeft"
        :right-item="previewRight"
        :pair="currentPair"
        :external-pair="currentExternalPair"
        :all-pairs="pairs"
        :document-process="documentProcess"
        :left-frame="selectedLeftFrame"
        :right-frame="selectedRightFrame"
        :cache-key="contentRevision"
        :copied-config="copiedPairConfig"
        @cutout-mode="setCutoutMode"
        @update-process="updatePairProcess"
        @copy-config="copyPairConfig"
        @paste-config="pastePairConfig"
        @open-external-mapping="openExternalMapping"
      />
    </aside>
  </main>

  <div
    class="toast"
    :class="{
      'is-visible': toast.visible,
      'is-error': toast.error,
    }"
    role="status"
    aria-live="polite"
  >
    {{ toast.message }}
  </div>

  <div
    v-if="configEditorOpen"
    class="config-editor-backdrop"
    @click.self="configEditorOpen = false"
  >
    <section
      class="config-editor"
      role="dialog"
      aria-modal="true"
      aria-label="映射配置 JSON"
    >
      <header class="config-editor-heading">
        <div>
          <strong>映射配置 JSON</strong>
          <span :title="configEditorPath">{{ configEditorPath }}</span>
        </div>
        <button
          class="icon-button"
          type="button"
          title="关闭"
          @click="configEditorOpen = false"
        >
          <X />
        </button>
      </header>
      <textarea
        v-model="configEditorText"
        class="config-editor-text"
        spellcheck="false"
      />
      <footer class="config-editor-footer">
        <span v-if="configEditorError" class="config-editor-error">
          {{ configEditorError }}
        </span>
        <button
          class="button button-secondary compact-button"
          type="button"
          @click="configEditorOpen = false"
        >
          取消
        </button>
        <button
          class="button button-primary compact-button"
          type="button"
          :disabled="configEditorSaving"
          @click="saveConfigEditor"
        >
          <Save />
          {{ configEditorSaving ? "保存中" : "保存并应用" }}
        </button>
      </footer>
    </section>
  </div>

  <ResourcePickerDialog
    v-if="resourcePicker.open"
    :side="resourcePicker.side"
    :busy="resourcePicker.busy"
    :error="resourcePicker.error"
    @close="closeResourcePicker"
    @confirm="confirmResourcePicker"
  />
</template>
