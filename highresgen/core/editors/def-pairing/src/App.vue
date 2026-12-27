<script setup>
import {
  computed,
  nextTick,
  onBeforeUnmount,
  onMounted,
  provide,
  ref,
} from "vue";
import CandidatePanel from "./components/CandidatePanel.vue";
import ComparisonPreview from "./components/ComparisonPreview.vue";
import ConfigJsonModal from "./components/ConfigJsonModal.vue";
import PairingTable from "./components/PairingTable.vue";
import ResourcePickerDialog from "./components/ResourcePickerDialog.vue";
import { t } from "./lib/i18n.js";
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
const pairingTable = ref(null);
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
  text: t("statusWaitingScan"),
});
const pairingsPath = ref("");
const copiedPairConfig = ref(null);
const multiSelectedTargets = ref([]);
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
const unsavedConfirm = ref({
  open: false,
  parts: "",
  onProceed: null,
  onCancel: null,
  flushSave: false,
});

function hasPendingPreviewChanges() {
  return Boolean(comparisonPreview.value?.hasUnsavedChanges?.());
}

function guardUnsaved(action, options = {}) {
  if (!hasPendingPreviewChanges()) {
    action?.();
    return;
  }
  unsavedConfirm.value = {
    open: true,
    parts: comparisonPreview.value?.getUnsavedPartsLabel?.() || t("unsavedPartComposite"),
    onProceed: action || null,
    onCancel: options.onCancel || null,
    flushSave: Boolean(options.flushSave),
  };
}

async function resolveUnsavedConfirm(choice) {
  const { onProceed, onCancel, flushSave } = unsavedConfirm.value;
  unsavedConfirm.value = {
    open: false,
    parts: "",
    onProceed: null,
    onCancel: null,
    flushSave: false,
  };
  if (choice === "cancel") {
    onCancel?.();
    return;
  }
  if (choice === "save") {
    comparisonPreview.value?.saveAllUnsaved?.();
    if (flushSave) {
      await savePairs(true);
    }
  } else if (choice === "discard") {
    comparisonPreview.value?.discardAllUnsaved?.();
  }
  await nextTick();
  onProceed?.();
}

function handleBeforeUnload(event) {
  saveViewPreferences();
  if (hasPendingPreviewChanges()) {
    event.preventDefault();
    event.returnValue = "";
  }
}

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

function targetMatchesLeftSearch(item, frameIndex) {
  const query = search.value.trim().toLocaleLowerCase();
  if (!query) {
    return true;
  }
  if ((item?.name || "").toLocaleLowerCase().includes(query)) {
    return true;
  }
  const pair = pairForLeftFrame(item.id, frameIndex);
  if (pair) {
    const right = rightById.value.get(Number(pair.rightId));
    if (
      right
      && `${right.name || ""}:${frameLabel(right, Number(pair.rightFrameIndex))}`
        .toLocaleLowerCase()
        .includes(query)
    ) {
      return true;
    }
  }
  const external = externalPairs.value.get(framePairKey(item.id, frameIndex));
  if (external) {
    const externalNames = Array.isArray(external.mappingNames) && external.mappingNames.length
      ? external.mappingNames.join(", ")
      : String(external.mappingName || "");
    const externalText = [
      externalNames,
      external.sourceName || "",
      external.source || "",
      "其他映射",
    ]
      .join(" ")
      .toLocaleLowerCase();
    if (externalText.includes(query)) {
      return true;
    }
  }
  return false;
}

function ensureTargetVisibleInLeftList(item, frameIndex) {
  if (!item) {
    return;
  }
  const pair = pairForLeftFrame(item.id, frameIndex);
  if (!pair && (filter.value === "mapped" || filter.value === "low")) {
    filter.value = "all";
  } else if (pair && filter.value === "unpaired") {
    filter.value = "all";
  } else if (pair && filter.value === "low" && Number(pair.score) >= LOW_CONFIDENCE) {
    filter.value = "all";
  }
  if (!targetMatchesLeftSearch(item, frameIndex)) {
    search.value = "";
  }
}

function parsePairParams(params = {}) {
  if (!params || typeof params !== "object") {
    return { leftId: null, leftFrame: null };
  }
  if (typeof params.pair === "string" && params.pair.includes(":")) {
    const [rawLeftId, rawLeftFrame] = params.pair.split(":");
    const leftId = Number(rawLeftId);
    const leftFrame = Number(rawLeftFrame);
    if (Number.isInteger(leftId) && leftId >= 0) {
      return {
        leftId,
        leftFrame: Number.isInteger(leftFrame) && leftFrame >= 0 ? leftFrame : 0,
      };
    }
  }
  const rawLeftId = params.leftId;
  if (rawLeftId !== null && rawLeftId !== undefined && rawLeftId !== "") {
    const leftId = Number(rawLeftId);
    if (Number.isInteger(leftId) && leftId >= 0) {
      const rawLeftFrame = params.leftFrame;
      const leftFrame =
        rawLeftFrame !== null && rawLeftFrame !== undefined && rawLeftFrame !== ""
          ? Number(rawLeftFrame)
          : 0;
      return {
        leftId,
        leftFrame: Number.isInteger(leftFrame) && leftFrame >= 0 ? leftFrame : 0,
      };
    }
  }
  return { leftId: null, leftFrame: null };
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
  if (hasExplicitLocationSelection) {
    ensureTargetVisibleInLeftList(item, selectedLeftFrame.value);
  } else if (hasLocationSelection && !pair && filter.value === "mapped") {
    filter.value = "all";
  }
  const firstCandidate = (item.candidates || []).find(
    (candidate) => !isSameResource(item, rightById.value.get(candidate.id))
  ) || (item.candidates || [])[0];
  if (pair) {
    selectedCandidateId.value = pair.rightId;
    selectedRightFrame.value = pair.rightFrameIndex;
  } else if (
    state.rightId !== null
    && rightById.value.has(state.rightId)
    && (
      !isSameResource(item, rightById.value.get(state.rightId))
      || frameCountFor(rightById.value.get(state.rightId)) > 1
    )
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

function performSelectLeft(leftId, explicitFrame = null) {
  selectedLeftId.value = leftId;
  const item = leftItems.value.find((candidate) => candidate.id === leftId);
  const frameCount = frameCountFor(item);
  selectedLeftFrame.value =
    Number.isInteger(explicitFrame) && explicitFrame >= 0 && explicitFrame < frameCount
      ? explicitFrame
      : firstFrameForFilter(item);
  selectedSide.value = "left";
  const pair = pairForLeftFrame(leftId, selectedLeftFrame.value);
  if (pair) {
    selectedCandidateId.value = pair.rightId;
    selectedRightFrame.value = pair.rightFrameIndex;
  } else {
    const firstCandidate = (item?.candidates || []).find(
      (candidate) => !isSameResource(item, rightById.value.get(candidate.id))
    ) || (item?.candidates || [])[0];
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

function selectLeft(leftId, explicitFrame = null) {
  const item = leftItems.value.find((candidate) => candidate.id === leftId);
  const frameCount = frameCountFor(item);
  const nextFrame =
    Number.isInteger(explicitFrame) && explicitFrame >= 0 && explicitFrame < frameCount
      ? explicitFrame
      : firstFrameForFilter(item);
  const willChange =
    Number(leftId) !== Number(selectedLeftId.value)
    || Number(nextFrame) !== Number(selectedLeftFrame.value);
  if (!willChange) {
    performSelectLeft(leftId, explicitFrame);
    return;
  }
  guardUnsaved(() => performSelectLeft(leftId, explicitFrame));
}

function performAssignPair(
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
  leftFrame = Number(leftFrame);
  rightFrame = Number(rightFrame);
  if (isSameResource(left, right) && leftFrame === rightFrame) {
    showToast(t("errMapToSelf"), true);
    return;
  }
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
      : (external.mappingName || t("otherMapping"));
    showToast(
      t("errExternalConflict", { names }),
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
  const effectiveCutoutMode = current?.cutoutMode === "auto"
    ? "manual"
    : (
      current?.cutoutMode
      || (
        effectiveAlgorithm.startsWith("special.")
        && !(effectiveAlgorithm === "special.foreground" && defaultCutout === "manual")
          ? "builtin"
          : (defaultCutout === "auto" || defaultCutout === "manual" ? "manual" : "none")
      )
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

function assignPair(
  leftId,
  leftFrame,
  rightId,
  rightFrame,
  suppliedScore = null
) {
  const sameLeft =
    Number(leftId) === Number(selectedLeftId.value)
    && Number(leftFrame) === Number(selectedLeftFrame.value);
  const current = pairForLeftFrame(leftId, Number(leftFrame));
  const sameBinding =
    sameLeft
    && current
    && Number(current.rightId) === Number(rightId)
    && Number(current.rightFrameIndex) === Number(rightFrame);
  if (sameBinding) {
    performAssignPair(leftId, leftFrame, rightId, rightFrame, suppliedScore);
    return;
  }
  guardUnsaved(() => performAssignPair(leftId, leftFrame, rightId, rightFrame, suppliedScore));
}

function performClearPair(leftId, leftFrame) {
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
    showToast(t("toastUnbound", { name: left.name, frame: Number(leftFrame) + 1 }));
  }
  markDirty();
}

function clearPair(leftId, leftFrame) {
  if (leftId === null) {
    return;
  }
  const affectsCurrent =
    Number(leftId) === Number(selectedLeftId.value)
    && Number(leftFrame) === Number(selectedLeftFrame.value);
  if (!affectsCurrent) {
    performClearPair(leftId, leftFrame);
    return;
  }
  guardUnsaved(() => performClearPair(leftId, leftFrame));
}

async function setCutoutMode(rawMode) {
  const mode = rawMode === "auto" ? "manual" : rawMode;
  if (multiSelectedTargets.value.length > 1) {
    if (mode === "manual") {
      return;
    }
    const docProcess = documentProcess.value || {};
    const docAlgorithm = String(docProcess.algorithm || "").trim();
    const docHasBuiltin = docAlgorithm.startsWith("special.");
    const next = new Map(pairs.value);
    let updatedCount = 0;
    for (const target of multiSelectedTargets.value) {
      const key = framePairKey(target.leftId, target.leftFrame);
      const candidate = next.get(key);
      if (!candidate) continue;
      const currentAlgorithm = String(candidate.process?.algorithm || "").trim();
      const builtinAlgorithm = docHasBuiltin
        ? docAlgorithm
        : (currentAlgorithm.startsWith("special.") ? currentAlgorithm : "");
      if (mode === "builtin" && !builtinAlgorithm) {
        continue;
      }
      if (candidate.cutoutMode === mode) {
        continue;
      }
      const nextProcess = { ...(candidate.process || {}) };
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
      next.set(key, { ...candidate, cutoutMode: mode, process: nextProcess });
      updatedCount += 1;
    }
    if (updatedCount > 0) {
      pairs.value = next;
      markDirty();
      showToast(t("toastBatchUpdatedCount", { count: updatedCount }));
    }
    return;
  }

  const pair = currentPair.value;
  if (!pair || selectedLeftId.value === null) {
    showToast(t("errSelectMappedFrame"), true);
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
    showToast(t("errSelectMappedFrame"), true);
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
        delete nextProcess.blackBorderMode;
        delete nextProcess.blackBorderColor;
      } else {
        delete nextProcess.keepBlackBorder;
        delete nextProcess.blackBorderMode;
        delete nextProcess.blackBorderColor;
      }
    }
    if (Object.prototype.hasOwnProperty.call(patch, "blackBorderMode")) {
      const mode = typeof patch.blackBorderMode === "string"
        ? patch.blackBorderMode.trim().toLowerCase()
        : "";
      const docMode = String(documentProcess.value?.blackBorderMode || "color").trim().toLowerCase() || "color";
      if (mode === "original" || mode === "color") {
        if (mode === docMode) {
          delete nextProcess.blackBorderMode;
        } else {
          nextProcess.blackBorderMode = mode;
        }
        if (mode === "original") {
          delete nextProcess.blackBorderColor;
        }
      } else {
        delete nextProcess.blackBorderMode;
      }
    }
    if (Object.prototype.hasOwnProperty.call(patch, "blackBorderColor")) {
      const color = typeof patch.blackBorderColor === "string"
        ? patch.blackBorderColor.trim().toLowerCase()
        : "";
      const docColor = String(documentProcess.value?.blackBorderColor || "#000000").trim().toLowerCase() || "#000000";
      if (/^#[0-9a-f]{6}$/.test(color)) {
        if (color === docColor) {
          delete nextProcess.blackBorderColor;
        } else {
          nextProcess.blackBorderColor = color;
        }
      } else {
        delete nextProcess.blackBorderColor;
      }
    }
    if (Object.prototype.hasOwnProperty.call(patch, "shadowMode")) {
      const normalized = String(patch.shadowMode || "").trim().toLowerCase();
      const docMode =
        String(documentProcess.value?.shadowMode || "off").trim().toLowerCase()
        || "off";
      if (!normalized || normalized === docMode) {
        delete nextProcess.shadowMode;
      } else if (["auto", "guide", "source", "none", "off"].includes(normalized)) {
        nextProcess.shadowMode = normalized;
      }
    }
    let nextCutoutMode = existing.cutoutMode || "none";
    if (Object.prototype.hasOwnProperty.call(patch, "flagportEnabled")) {
      const docAlgo = String(documentProcess.value?.algorithm || "").trim();
      if (patch.flagportEnabled) {
        nextProcess.algorithm = "special.flagport";
        nextCutoutMode = "builtin";
        delete nextProcess.cutout;
      } else {
        delete nextProcess.flagport;
        if (docAlgo === "special.flagport") {
          nextProcess.algorithm = "precomposed";
          nextCutoutMode = "none";
        } else if (docAlgo.startsWith("special.")) {
          nextProcess.algorithm = docAlgo;
          nextCutoutMode = "builtin";
        } else {
          delete nextProcess.algorithm;
          nextCutoutMode = "none";
        }
      }
    }
    if (Object.prototype.hasOwnProperty.call(patch, "flagport")) {
      const defaults = {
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
      const normalizeFlagport = (raw, base) => {
        const merged = { ...base };
        if (!raw || typeof raw !== "object") return merged;
        for (const key of ["removeFlag", "removeShadow", "fillHoles", "colorCorrectFill", "restoreAlpha"]) {
          if (typeof raw[key] === "boolean") merged[key] = raw[key];
        }
        if (typeof raw.placementMode === "string") {
          const mode = raw.placementMode.trim().toLowerCase();
          if (["auto", "iou", "bounds"].includes(mode)) merged.placementMode = mode;
        }
        if (Number.isFinite(Number(raw.shrinkThreshold))) {
          merged.shrinkThreshold = Math.round(Math.min(2, Math.max(0.1, Number(raw.shrinkThreshold))) * 100) / 100;
        }
        if (Number.isFinite(Number(raw.offsetX))) {
          merged.offsetX = Math.min(256, Math.max(-256, Math.round(Number(raw.offsetX))));
        }
        if (Number.isFinite(Number(raw.offsetY))) {
          merged.offsetY = Math.min(256, Math.max(-256, Math.round(Number(raw.offsetY))));
        }
        return merged;
      };
      const docOpts = normalizeFlagport(documentProcess.value?.flagport, defaults);
      if (patch.flagport === null) {
        const diff = {};
        for (const key of Object.keys(defaults)) {
          if (defaults[key] !== docOpts[key]) diff[key] = defaults[key];
        }
        if (Object.keys(diff).length) {
          nextProcess.flagport = diff;
        } else {
          delete nextProcess.flagport;
        }
      } else if (patch.flagport && typeof patch.flagport === "object") {
        const currentOpts = normalizeFlagport(nextProcess.flagport, docOpts);
        const mergedOpts = normalizeFlagport(patch.flagport, currentOpts);
        const diff = {};
        for (const key of Object.keys(defaults)) {
          if (mergedOpts[key] !== docOpts[key]) diff[key] = mergedOpts[key];
        }
        if (Object.keys(diff).length) {
          nextProcess.flagport = diff;
        } else {
          delete nextProcess.flagport;
        }
      }
    }
    if (Object.prototype.hasOwnProperty.call(patch, "background")) {
      const bg = typeof patch.background === "string" ? patch.background.trim() : "";
      const docBg = String(documentProcess.value?.background || "").trim();
      if (bg) {
        nextProcess.background = bg;
      } else if (docBg) {
        nextProcess.background = "";
      } else {
        delete nextProcess.background;
      }
    }
    if (Object.prototype.hasOwnProperty.call(patch, "placements")) {
      if (Array.isArray(patch.placements) && patch.placements.length > 0) {
        nextProcess.placements = cloneJson(patch.placements);
        // Drop redundant legacy foregroundN inputs that only duplicate this entry's own source.
        if (Array.isArray(nextProcess.inputs) && nextProcess.inputs.length > 0) {
          const rightItem = rightItems.value.find((item) => item.id === existing.rightId);
          const rightFrame = rightItem?.frames?.[existing.rightFrameIndex];
          const sourceRef = rightItem
            ? (rightItem.sourcePath
              ? `${rightItem.sourcePath}|${rightItem.name}:${rightFrame?.group ?? 0}:${rightFrame?.frame ?? existing.rightFrameIndex}`
              : `${rightItem.name}:${rightFrame?.group ?? 0}:${rightFrame?.frame ?? existing.rightFrameIndex}`)
            : "";
          const normalizedSourceRef = sourceRef.replaceAll("\\", "/").toLowerCase();
          const allRedundant = nextProcess.inputs.every((entry) => {
            const role = String(entry?.role || "").trim();
            const ref = String(entry?.source || "").replaceAll("\\", "/").trim().toLowerCase();
            return /^foreground\d+$/.test(role) && normalizedSourceRef && ref === normalizedSourceRef;
          });
          if (allRedundant) {
            delete nextProcess.inputs;
          }
        }
      } else {
        delete nextProcess.placements;
        if (!patch.background && !String(documentProcess.value?.background || "").trim()) {
          delete nextProcess.background;
        }
      }
    }
    return {
      ...existing,
      cutoutMode: nextCutoutMode,
      process: nextProcess,
    };
  };

  const next = new Map(pairs.value);
  let updatedCount = 0;
  const isBatchMulti = multiSelectedTargets.value.length > 1;
  if (isBatchMulti) {
    for (const target of multiSelectedTargets.value) {
      const key = framePairKey(target.leftId, target.leftFrame);
      const candidate = next.get(key);
      if (!candidate) continue;
      next.set(key, applyProcessPatch(candidate));
      updatedCount += 1;
    }
  } else if (patch.applyToAnimation) {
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
  if (updatedCount === 0) {
    return;
  }
  pairs.value = next;
  markDirty();
  if (isBatchMulti) {
    if (patch.toastMessage) {
      const msg = patch.toastMessage.includes("{count}")
        ? patch.toastMessage.replace("{count}", String(updatedCount))
        : t("toastBatchWithMessage", { message: patch.toastMessage, count: updatedCount });
      showToast(msg);
    } else {
      showToast(t("toastBatchUpdatedCount", { count: updatedCount }));
    }
  } else if (patch.toastMessage) {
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
      t("cropPart", {
        x: Math.round(Number(crop.x) || 0),
        y: Math.round(Number(crop.y) || 0),
        w: Math.round(Number(crop.width)),
        h: Math.round(Number(crop.height)),
      })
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
        ASPECT_FIT: t("fitAspect"),
        WIDTH_FIT: t("fitWidth"),
        FIT_WIDTH: t("fitWidth"),
        STRETCH: t("fitStretch"),
        FILL: t("fitStretch"),
        COVER: t("fitCover"),
        CROP: t("fitCover"),
        CROP_FIT: t("fitCover"),
      };
      if (hasNumericTrim && (normalizedFit === "ASPECT_FIT" || normalizedFit === "CONTAIN")) {
        parts.push(t("fitTrim"));
      } else {
        parts.push(fitLabels[normalizedFit] || process.fit.trim());
        if (hasNumericTrim) {
          parts.push(`trim=${process.trim}`);
        }
      }
    } else if (hasNumericTrim) {
      parts.push(t("fitTrim"));
    }
  }
  if (Array.isArray(process?.placements) && process.placements.length > 0) {
    parts.push(t("compositePart", { count: process.placements.length }));
  }
  const rawBg = String(process?.background || "").trim();
  if (rawBg) {
    const bgLower = rawBg.toLowerCase();
    if (bgLower === "clean-target" || bgLower === "target") {
      parts.push(t("compositeBgPart"));
    } else {
      const shortBg = rawBg.includes("|") ? rawBg.slice(rawBg.lastIndexOf("|") + 1) : rawBg;
      parts.push(t("compositeBgResourcePart", { label: shortBg }));
    }
  }
  if (process?.flipX === true) {
    parts.push(t("partFlipX"));
  }
  if (process?.keepBlackBorder === true) {
    const bMode = String(process?.blackBorderMode || "").trim().toLowerCase();
    const bColor = String(process?.blackBorderColor || "").trim().toLowerCase();
    if (bMode === "original") {
      parts.push(t("partBlackBorderOriginal"));
    } else if (/^#[0-9a-f]{6}$/.test(bColor) && bColor !== "#000000") {
      parts.push(`${t("partKeepBlackBorder")}(${bColor})`);
    } else {
      parts.push(t("partKeepBlackBorder"));
    }
  } else if (process?.keepBlackBorder === false) {
    parts.push(t("partNoBlackBorder"));
  }
  const shadowMode = String(process?.shadowMode || "").trim().toLowerCase();
  if (shadowMode === "guide") {
    parts.push(t("partShadowGuide"));
  } else if (shadowMode === "source") {
    parts.push(t("partShadowSource"));
  } else if (shadowMode === "none") {
    parts.push(t("partShadowNone"));
  } else if (shadowMode === "auto") {
    parts.push(t("partShadowAuto"));
  } else if (shadowMode === "off") {
    parts.push(t("partShadowOff"));
  }
  if (String(process?.algorithm || "").trim() === "special.flagport") {
    parts.push(t("partFlagport"));
    const fp = process?.flagport;
    if (fp && typeof fp === "object") {
      if (fp.removeFlag === false) parts.push(t("partFlagportNoFlag"));
      if (fp.removeShadow === false) parts.push(t("partFlagportNoShadow"));
      if (fp.fillHoles === false) parts.push(t("partFlagportNoFill"));
      if (fp.restoreAlpha === false) parts.push(t("partFlagportNoAlpha"));
      if (fp.placementMode === "iou") parts.push(t("flagportPlacementIou"));
      else if (fp.placementMode === "bounds") parts.push(t("flagportPlacementBounds"));
      if (fp.offsetX || fp.offsetY) parts.push(`Δ(${fp.offsetX || 0},${fp.offsetY || 0})`);
    }
  }
  if (process?.metadata?.preserveAspectRatio === true) {
    parts.push(t("partPreserveAspect"));
  }
  if (cutoutMode === "builtin") {
    parts.push(t("cutoutBuiltin"));
  } else if (cutoutMode === "auto" || cutoutMode === "manual") {
    parts.push(t("cutoutManual"));
  } else if (cutoutMode === "none" && String(process?.algorithm || "") === "precomposed") {
    parts.push(t("cutoutNone"));
  }
  return parts.length ? parts.join(" / ") : t("defaultConfig");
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
    showToast(t("errSelectMappedFrame"), true);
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
  showToast(t("toastCopiedConfig", { label, summary }));
}

function buildPastedPair(pair, copied) {
  let nextProcess;
  let nextCutoutMode = pair.cutoutMode || "none";
  const sameScope = copied.mappingScope === candidateStorageScope.value;
  if (sameScope) {
    nextProcess = cloneJson(copied.process);
    if (String(nextProcess?.cutout || "").trim().toUpperCase() === "AUTO") {
      nextProcess.cutout = "MANUAL";
    }
    nextCutoutMode = copied.cutoutMode === "auto" ? "manual" : (copied.cutoutMode || "none");
  } else {
    nextProcess = cloneJson(documentProcess.value || {});
    const targetFixedSpecial = String(nextProcess.algorithm || "").startsWith("special.");
    const sourceProcess = copied.process;
    for (const key of [
      "fit",
      "crop",
      "trim",
      "flipX",
      "keepBlackBorder",
      "blackBorderMode",
      "blackBorderColor",
      "shadowMode",
      "flagport",
      "background",
      "placements",
      "sources",
      "parts",
    ]) {
      if (Object.prototype.hasOwnProperty.call(sourceProcess, key)) {
        nextProcess[key] = cloneJson(sourceProcess[key]);
      } else {
        delete nextProcess[key];
      }
    }
    if (String(sourceProcess?.algorithm || "").trim() === "special.flagport") {
      nextProcess.algorithm = "special.flagport";
      delete nextProcess.cutout;
      nextCutoutMode = "builtin";
    } else if (!targetFixedSpecial && copied.cutoutMode !== "builtin") {
      if (Object.prototype.hasOwnProperty.call(sourceProcess, "cutout")) {
        const normalized = String(sourceProcess.cutout || "").trim().toUpperCase();
        nextProcess.cutout = normalized === "AUTO" ? "MANUAL" : sourceProcess.cutout;
      } else {
        delete nextProcess.cutout;
      }
      nextCutoutMode = copied.cutoutMode === "auto" ? "manual" : (copied.cutoutMode || "none");
    }
  }
  return {
    ...pair,
    cutoutMode: nextCutoutMode,
    process: nextProcess,
  };
}

function onMultiSelectChange(detail) {
  const targets = Array.isArray(detail?.targets) ? detail.targets : [];
  multiSelectedTargets.value = targets.length > 1 ? targets : [];
}

function pastePairConfig(targets = null) {
  const copied = copiedPairConfig.value;
  if (!copied || !copied.process || typeof copied.process !== "object") {
    showToast(t("errCopyConfigFirst"), true);
    return;
  }

  const targetList = Array.isArray(targets) && targets.length > 0
    ? targets
    : (currentPair.value
      ? [{ leftId: currentPair.value.leftId, leftFrame: currentPair.value.leftFrameIndex }]
      : []);

  if (targetList.length === 0) {
    showToast(t("errSelectMappedFrame"), true);
    return;
  }

  const applyPaste = () => {
    const next = new Map(pairs.value);
    let pastedCount = 0;
    let lastPasted = null;
    for (const target of targetList) {
      const key = framePairKey(target.leftId, target.leftFrame);
      const existing = next.get(key);
      if (!existing) continue;
      const updated = buildPastedPair(existing, copied);
      next.set(key, updated);
      pastedCount += 1;
      lastPasted = updated;
    }
    if (pastedCount === 0 || !lastPasted) {
      showToast(t("errSelectMappedFrame"), true);
      return;
    }
    pairs.value = next;
    markDirty();
    const summary = describePairConfig(lastPasted.process, lastPasted.cutoutMode);
    if (pastedCount === 1) {
      const leftItem = leftItems.value.find((item) => item.id === lastPasted.leftId);
      const targetLabel = leftItem
        ? `${leftItem.name} ${frameLabel(leftItem, lastPasted.leftFrameIndex)}`
        : `${lastPasted.leftId}:${lastPasted.leftFrameIndex}`;
      showToast(t("toastPastedConfig", { target: targetLabel, summary }));
    } else {
      showToast(t("toastPastedConfigBatch", { count: pastedCount, summary }));
    }
  };

  if (Array.isArray(targets) && targets.length > 0) {
    guardUnsaved(applyPaste);
  } else {
    applyPaste();
  }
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
    if (pairingTable.value?.revealSelectedFrame?.()) {
      return;
    }
    const root = workspace.value || document;
    const mappingRoot = root.querySelector("mapping-panel")?.shadowRoot;
    const row =
      mappingRoot?.querySelector(".frame-row.is-active")
      || mappingRoot?.querySelector(".pair-row.is-active");
    if (!row) {
      return;
    }
    const scroller = row.closest(".table-wrap") || row.closest(".sheet-wrap");
    if (scroller) {
      revealRowInScroller(row, scroller);
    } else {
      row.scrollIntoView({ block: "nearest", inline: "nearest" });
    }
  });
}

function alignSelectedRows() {
  void nextTick(() => {
    pairingTable.value?.revealSelectedFrame?.();
    candidatePanel.value?.revealSelectedFrame();
    requestAnimationFrame(() => {
      pairingTable.value?.revealSelectedFrame?.();
      candidatePanel.value?.revealSelectedFrame();
      const root = workspace.value || document;
      const mappingRoot = root.querySelector("mapping-panel")?.shadowRoot;
      const leftRow =
        mappingRoot?.querySelector(".frame-row.is-active")
        || mappingRoot?.querySelector(".pair-row.is-active");
      const rightRow =
        root.querySelector(".candidate-pane .frame-row.is-active")
        || root.querySelector(
          ".candidate-pane .candidate-sheet tbody tr.is-active"
        );
      if (!leftRow) {
        return;
      }
      const leftScroller =
        leftRow.closest(".table-wrap") || leftRow.closest(".sheet-wrap");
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

function selectFrame({ side, frame, leftId = null }) {
  const targetSide = side === "right" ? "right" : "left";
  if (targetSide === "right") {
    selectedSide.value = "right";
    selectedRightFrame.value = Number(frame);
    scrollSelectedRowIntoView("right");
    persistSelectionState();
    return;
  }
  const nextLeftId =
    leftId !== null && leftId !== undefined && Number.isFinite(Number(leftId))
      ? Number(leftId)
      : selectedLeftId.value;
  const nextFrame = Number(frame);
  const willChange =
    Number(nextLeftId) !== Number(selectedLeftId.value)
    || nextFrame !== Number(selectedLeftFrame.value);
  const applyLeftFrame = () => {
    selectedSide.value = "left";
    selectedLeftId.value = nextLeftId;
    selectedLeftFrame.value = nextFrame;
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
  };
  if (!willChange) {
    applyLeftFrame();
    return;
  }
  guardUnsaved(applyLeftFrame);
}

function setLeftFilter(nextFilter) {
  const applyFilter = () => {
    filter.value = nextFilter;
    saveViewPreferences();
    if (selectedLeft.value) {
      const nextFrame = firstFrameForFilter(selectedLeft.value);
      if (Number(nextFrame) !== Number(selectedLeftFrame.value)) {
        performSelectLeft(selectedLeft.value.id, nextFrame);
      }
    }
  };
  if (selectedLeft.value && hasPendingPreviewChanges()) {
    const prevFilter = filter.value;
    filter.value = nextFilter;
    const nextFrame = firstFrameForFilter(selectedLeft.value);
    filter.value = prevFilter;
    if (Number(nextFrame) !== Number(selectedLeftFrame.value)) {
      guardUnsaved(applyFilter, {
        onCancel: () => pairingTable.value?.syncPanel?.(),
      });
      return;
    }
  }
  applyFilter();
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
        ? t("toastAddedFilesWithFailures", { count: payload.itemIds.length, failures })
        : t("toastAddedFiles", { count: payload.itemIds.length })
    );
  } catch (error) {
    resourcePicker.value.error = error.message;
  } finally {
    resourcePicker.value.busy = false;
  }
}

async function performAutoMap() {
  setSaveStatus("saving", t("statusAutoMapping"));
  try {
    applyData(await request("api/auto-map", { method: "POST" }));
    await savePairs(true);
    showToast(t("toastAutoMapped"));
  } catch (error) {
    setSaveStatus("error", t("statusAutoMapFailed"));
    showToast(error.message, true);
  }
}

function autoMap() {
  guardUnsaved(() => {
    void performAutoMap();
  });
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
  setSaveStatus("saving", t("statusSaving"));
  try {
    const payload = await request("api/pairs", {
      method: "POST",
      body: JSON.stringify({
        mapping: mappingNameFromLocation(),
        pairs: pairPayload(),
      }),
    });
    pairingsPath.value = payload.path || pairingsPath.value;
    setSaveStatus("saved", t("statusAutoSaved"));
    props.shellContext?.onMetaChange?.({ dirty: false });
    props.shellContext?.onDataChanged?.({
      scope: "mapping",
      mapping: activeMappingName.value || mappingNameFromLocation(),
    });
    if (!silent) {
      showToast(t("toastSavedPairs", { count: payload.count }));
    }
    return true;
  } catch (error) {
    setSaveStatus("error", t("statusSaveFailed"));
    showToast(error.message, true);
    return false;
  }
}

function markDirty() {
  setSaveStatus("saving", t("statusPendingSave"));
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
      setSaveStatus("", t("statusScanning"));
      void pollScan();
    } else if (status.error) {
      scanning.value = false;
      setSaveStatus("error", t("statusScanFailed"));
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
      setSaveStatus("error", t("statusScanFailed"));
      showToast(status.error, true);
      return;
    }
    await loadData();
    showToast(t("toastScanDone"));
  } catch (error) {
    scanning.value = false;
    setSaveStatus("error", t("statusScanFailed"));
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
    setSaveStatus("", t("statusScanning"));
    scanTimer = setTimeout(() => void pollScan(), 320);
  } else if (data.error) {
    setSaveStatus("error", t("statusScanFailed"));
  } else if (leftItems.value.length) {
    setSaveStatus("saved", t("statusLoaded"));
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
    setSaveStatus("error", t("statusLoadFailed"));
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
    const baseItemName = (leftItem?.name || "").replace(/\.\w+$/, "");
    const frameRef = singleFrame ? leftItem?.frames?.[leftFrameIndex] : null;
    const frameLabelText = frameRef
      ? `${frameRef.group ?? 0}:${frameRef.frame ?? leftFrameIndex}`
      : String(leftFrameIndex);
    const schemeTitle = mapping || baseItemName || "Frame Match";
    const subtitle = singleFrame
      ? `${baseItemName} #${frameLabelText}`
      : baseItemName;
    const key = `animation:${mod}:${config}:${mapping || "default"}`;
    const params = {
      mod,
      config,
      mapping,
      leftId: Number(animation.leftId),
      rightId: Number(animation.rightId),
      leftName: leftItem?.name || "",
      rightName: rightItem?.name || "",
      singleFrame,
      leftFrameIndex: singleFrame ? leftFrameIndex : null,
    };
    props.shellContext.onOpenTab({
      kind: "animation-mapping",
      key,
      title: schemeTitle,
      subtitle,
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
    showToast(t("errPopupBlocked"), true);
    return;
  }
  mainWindowRef = targetWindow;
  try {
    targetWindow.focus();
  } catch {
    // Ignore focus restrictions.
  }
}

async function performOpenConfigEditor() {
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

function openConfigEditor() {
  guardUnsaved(() => {
    void performOpenConfigEditor();
  }, { flushSave: true });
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
    showToast(t("toastJsonSaved"));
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
  window.addEventListener("beforeunload", handleBeforeUnload);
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
  window.removeEventListener("beforeunload", handleBeforeUnload);
});

function onKeyDown(event) {
  if (props.shellContext && !props.shellContext.isActive?.()) {
    return;
  }
  if (unsavedConfirm.value.open) {
    if (event.key === "Escape") {
      event.preventDefault();
      void resolveUnsavedConfirm("cancel");
    }
    return;
  }
  if (event.defaultPrevented || resourcePicker.value.open || configEditorOpen.value) {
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
  const { leftId, leftFrame } = parsePairParams(nextParams);
  if (leftId === null) {
    return;
  }
  const targetFrame = leftFrame ?? 0;
  const item = leftItems.value.find((candidate) => candidate.id === leftId);
  if (!item) {
    updateViewState({
      pair: framePairKey(leftId, targetFrame),
      left: null,
      leftFrame: null,
      right: null,
      rightFrame: null,
      side: "left",
    });
    return;
  }
  const clampedFrame = Math.min(
    Math.max(0, targetFrame),
    frameCountFor(item) - 1
  );
  const applySelection = () => {
    ensureTargetVisibleInLeftList(item, clampedFrame);
    performSelectLeft(leftId, clampedFrame);
  };
  const willChange =
    Number(leftId) !== Number(selectedLeftId.value)
    || Number(clampedFrame) !== Number(selectedLeftFrame.value);
  if (!willChange) {
    applySelection();
    return;
  }
  guardUnsaved(applySelection);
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
      ref="pairingTable"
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
      :copied-config="copiedPairConfig"
      @select="selectLeft"
      @update:filter="setLeftFilter"
      @update:search="setLeftSearch"
      @update:deduplicate-frames="setLeftDeduplicate"
      @add="addMapping"
      @paste-config="pastePairConfig($event.targets)"
      @multi-select-change="onMultiSelectChange"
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
      :aria-label="t('resizeLeftMiddleAria')"
      :title="t('resizeTitle')"
      @pointerdown="startPaneResize('left', $event)"
      @dblclick="resetPaneWidths"
    />

    <CandidatePanel
      ref="candidatePanel"
      :left-item="selectedLeft"
      :left-frame="selectedLeftFrame"
      :right-by-id="rightById"
      :pairs="pairs"
      :external-pair="currentExternalPair"
      :selected-candidate-id="selectedCandidateId"
      :low-confidence="LOW_CONFIDENCE"
      :cache-key="dataRevision"
      :selected-frame="selectedRightFrame"
      :storage-scope="candidateStorageScope"
      :multi-select-count="multiSelectedTargets.length"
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
      :aria-label="t('resizeMiddlePreviewAria')"
      :title="t('resizeTitle')"
      @pointerdown="startPaneResize('middle', $event)"
      @dblclick="resetPaneWidths"
    />

    <aside class="pane preview-pane" :aria-label="t('previewPaneAria')">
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
        :guard-unsaved="guardUnsaved"
        :multi-select-count="multiSelectedTargets.length"
        @cutout-mode="setCutoutMode"
        @update-process="updatePairProcess"
        @copy-config="copyPairConfig"
        @paste-config="pastePairConfig(multiSelectedTargets.length > 1 ? multiSelectedTargets : null)"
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

  <ConfigJsonModal
    :open="configEditorOpen"
    v-model="configEditorText"
    :path="configEditorPath"
    :error="configEditorError"
    :saving="configEditorSaving"
    @close="configEditorOpen = false"
    @save="saveConfigEditor"
  />

  <ResourcePickerDialog
    v-if="resourcePicker.open"
    :side="resourcePicker.side"
    :busy="resourcePicker.busy"
    :error="resourcePicker.error"
    @close="closeResourcePicker"
    @confirm="confirmResourcePicker"
  />

  <div
    v-if="unsavedConfirm.open"
    class="config-editor-backdrop"
    @click.self="resolveUnsavedConfirm('cancel')"
  >
    <section
      class="config-editor unsaved-confirm-dialog"
      role="dialog"
      aria-modal="true"
      :aria-label="t('unsavedSwitchTitle')"
    >
      <header class="config-editor-heading">
        <div>
          <strong>{{ t("unsavedSwitchTitle") }}</strong>
        </div>
      </header>
      <div class="unsaved-confirm-body">
        {{ t("unsavedSwitchMessage", { parts: unsavedConfirm.parts }) }}
      </div>
      <footer class="config-editor-footer">
        <button
          class="button button-secondary compact-button"
          type="button"
          @click="resolveUnsavedConfirm('cancel')"
        >
          {{ t("cancel") }}
        </button>
        <button
          class="button button-secondary compact-button unsaved-discard-button"
          type="button"
          @click="resolveUnsavedConfirm('discard')"
        >
          {{ t("unsavedDiscard") }}
        </button>
        <button
          class="button button-primary compact-button"
          type="button"
          @click="resolveUnsavedConfirm('save')"
        >
          {{ t("unsavedSaveAndContinue") }}
        </button>
      </footer>
    </section>
  </div>
</template>
