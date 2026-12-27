import { computed, reactive } from "vue";
import { t } from "../lib/i18n.js";
import {
  defPairingApiUrl as buildDefPairingApiUrl,
  imageApiUrl as buildImageApiUrl,
  mappingFrameReference,
  requestJson,
  resourceRefImageApiUrl as buildResourceRefImageApiUrl,
} from "../lib/api.js";
import { createMappingPreviewEngine } from "../lib/mappingPreviewEngine.js";
import {
  jumpBasename,
  normalizeJumpPath,
  stripJumpExtension,
} from "../lib/format.js";
import {
  handleApiError,
  hideNotice,
  showNotice,
  showTemporaryNotice,
  studioState,
} from "./studioStore.js";
import { dialogs } from "./dialogsStore.js";
import { closeRelatedTabs, openDynamicTab } from "./shellTabsStore.js";

export const MAPPING_PREVIEW_ZOOM_MIN = 25;
export const MAPPING_PREVIEW_ZOOM_MAX = 1000;
export const MAPPING_PREVIEW_ZOOM_STEP = 5;
export const MAPPING_PREVIEW_ZOOM_AUTO_MIN = 5;

export const artReplaceState = reactive({
  mappings: [],
  schemeSearch: "",
  selectedMappingName: "",
  mappingData: null,
  mappingLoading: false,
  mappingLoadedName: "",
  mappingLoadRevision: 0,
  mappingSearch: "",
  selectedPairKey: "",
  mappingPreviewMode: "cutout",
  mappingPreviewFlagPortComposed: true,
  mappingPreviewFlagPortMask: true,
  mappingPreviewFlagPortGuide: true,
  mappingPreviewH3ShadowComposed: true,
  mappingPreviewH3ShadowOverlay: false,
  mappingPreviewComposite: true,
  mappingPreviewHdMode: "split",
  mappingPreviewHasTargetHd: false,
  mappingPreviewShowCutoutToggle: false,
  mappingPreviewZoom: 100,
  mappingPreviewZoomManual: false,
  mappingPreviewPanX: 0.5,
  mappingPreviewPanY: 0.5,
  mappingPreviewPairKey: "",
  mappingPreviewFit: null,
  mappingPreviewBounds: { width: 0, height: 0 },
  mappingPreviewProcessUrl: "",
  mappingPreviewRenderToken: 0,
  mappingPreviewResizeObserver: null,
  mappingPreviewImageCache: new Map(),
  flagPortPreviewCache: new Map(),
  h3ShadowPreviewCache: new Map(),
  cleanBgPreviewCache: new Map(),
  mappingAtlasCache: new Map(),
  atlasVersion: 0,
  previewTitle: "",
  previewDetail: "",
  previewProcess: "",
  layout: {
    leftWidth: 0,
    rightWidth: 0,
  },
  columns: {
    weights: {
      targetPath: 1.2,
      targetFrame: 0.48,
      targetPic: 0.34,
      sourcePath: 1.2,
      sourceFrame: 0.48,
      sourcePic: 0.34,
      mode: 0.8,
    },
  },
});

export const artReplacePersisted = reactive({
  mappingsHydrated: false,
  mappingDataHydrated: false,
  preferredMappingPreviewMode: "cutout",
  preferredMappingPreviewHdMode: "split",
  mappingPreviewSplitPercent: 50,
  selectedPairByMapping: {},
  pendingMapping: null,
});

let previewEngine = null;
let onLayoutSave = null;
let onViewStateSave = null;
let onJumpToResourceCb = null;

export function configureArtReplaceCallbacks(cbs = {}) {
  onLayoutSave = cbs.scheduleLayoutSave || null;
  onViewStateSave = cbs.scheduleViewStateSave || null;
  onJumpToResourceCb = cbs.onJumpToResource || null;
}

export function defPairingApiUrl(path, params = {}) {
  return buildDefPairingApiUrl(studioState.mod, studioState.config, path, params);
}

export function imageApiUrl(item, frameIndex, params = {}) {
  return buildImageApiUrl(studioState.mod, studioState.config, item, frameIndex, params);
}

export function resourceRefImageApiUrl(ref, params = {}) {
  return buildResourceRefImageApiUrl(studioState.mod, studioState.config, ref, params);
}

export function isMappingPairUnmapped(pair) {
  return !pair
    || Boolean(pair.unmapped)
    || pair.rightId === null
    || pair.rightId === undefined
    || pair.rightFrameIndex === null
    || pair.rightFrameIndex === undefined;
}

export function mappingPairKey(pair) {
  if (isMappingPairUnmapped(pair)) {
    return `${pair.leftId}:${pair.leftFrameIndex}:unmapped`;
  }
  return [
    pair.leftId,
    pair.leftFrameIndex,
    pair.rightId,
    pair.rightFrameIndex,
  ].join(":");
}

export function mappingItem(side, id) {
  const data = artReplaceState.mappingData;
  if (!data) return undefined;
  const key = side === "left" ? "_leftById" : "_rightById";
  let map = data[key];
  if (!map) {
    map = new Map();
    const items = side === "left" ? data.leftItems : data.rightItems;
    for (const item of items || []) {
      map.set(Number(item.id), item);
    }
    data[key] = map;
  }
  return map.get(Number(id));
}

export function mappingFrameLabel(item, frameIndex) {
  if (!item) return `#${frameIndex}`;
  const reference = mappingFrameReference(item, frameIndex);
  return `#${frameIndex} (${reference.group}_${reference.frame})`;
}

export function externalMappingNames(external) {
  if (!external) return "";
  if (Array.isArray(external.mappingNames) && external.mappingNames.length) {
    return external.mappingNames.join(", ");
  }
  return String(external.mappingName || t("mapping.otherMapping"));
}

function externalMappingMap() {
  const data = artReplaceState.mappingData;
  if (!data) return null;
  if (!data._externalByFrame) {
    const map = new Map();
    for (const entry of data.externalPairs || []) {
      const key = `${Number(entry.leftId)}:${Number(entry.leftFrameIndex)}`;
      map.set(key, entry);
    }
    data._externalByFrame = map;
  }
  return data._externalByFrame;
}

export function externalMappingForFrame(leftId, frameIndex) {
  return externalMappingMap()?.get(`${Number(leftId)}:${Number(frameIndex)}`) || null;
}

export function allMappingPairs() {
  const data = artReplaceState.mappingData;
  if (!data) return [];
  if (Array.isArray(data._allPairs)) return data._allPairs;
  const leftItems = Array.isArray(data.leftItems) ? data.leftItems : [];
  const pairs = Array.isArray(data.pairs) ? data.pairs : [];
  const leftOrder = new Map(leftItems.map((item, idx) => [Number(item.id), idx]));
  const rightOrder = new Map((data.rightItems || []).map((item, idx) => [Number(item.id), idx]));
  const pairsByLeftFrame = new Map();
  for (const pair of pairs) {
    const key = `${Number(pair.leftId)}:${Number(pair.leftFrameIndex)}`;
    let bucket = pairsByLeftFrame.get(key);
    if (!bucket) {
      bucket = [];
      pairsByLeftFrame.set(key, bucket);
    }
    bucket.push(pair);
  }
  for (const bucket of pairsByLeftFrame.values()) {
    bucket.sort((left, right) => (
      (rightOrder.get(Number(left.rightId)) ?? Number.MAX_SAFE_INTEGER)
        - (rightOrder.get(Number(right.rightId)) ?? Number.MAX_SAFE_INTEGER)
      || Number(left.rightFrameIndex) - Number(right.rightFrameIndex)
    ));
  }

  const result = [];
  const emittedKeys = new Set();
  for (const item of leftItems) {
    const leftId = Number(item.id);
    const frameCount = Math.max(1, Number(item.sourceFrameCount || item.frames?.length || 1));
    for (let frameIndex = 0; frameIndex < frameCount; ++frameIndex) {
      const key = `${leftId}:${frameIndex}`;
      const mapped = pairsByLeftFrame.get(key);
      const externalMapping = externalMappingForFrame(leftId, frameIndex);
      if (mapped && mapped.length) {
        emittedKeys.add(key);
        for (const pair of mapped) {
          result.push(externalMapping ? { ...pair, externalMapping } : pair);
        }
      } else {
        result.push({
          leftId,
          leftFrameIndex: frameIndex,
          rightId: null,
          rightFrameIndex: null,
          unmapped: true,
          externalMapping,
        });
      }
    }
  }
  const extraPairs = pairs
    .filter((pair) => !emittedKeys.has(`${Number(pair.leftId)}:${Number(pair.leftFrameIndex)}`))
    .sort((left, right) => (
      (leftOrder.get(Number(left.leftId)) ?? Number.MAX_SAFE_INTEGER)
        - (leftOrder.get(Number(right.leftId)) ?? Number.MAX_SAFE_INTEGER)
      || Number(left.leftFrameIndex) - Number(right.leftFrameIndex)
      || (rightOrder.get(Number(left.rightId)) ?? Number.MAX_SAFE_INTEGER)
        - (rightOrder.get(Number(right.rightId)) ?? Number.MAX_SAFE_INTEGER)
      || Number(left.rightFrameIndex) - Number(right.rightFrameIndex)
    ));
  result.push(...extraPairs);
  data._allPairs = result;
  return result;
}

export function selectedMappingPair() {
  return allMappingPairs().find(
    (pair) => mappingPairKey(pair) === artReplaceState.selectedPairKey
  ) || null;
}

export function mappingModeLabel(pair) {
  if (isMappingPairUnmapped(pair)) {
    const external = pair?.externalMapping
      || externalMappingForFrame(pair?.leftId, pair?.leftFrameIndex);
    if (external) {
      return t("mapping.mappedBy", { names: externalMappingNames(external) });
    }
    return t("mapping.unmapped");
  }
  const mode = String(pair?.cutoutMode || "none").toLowerCase();
  if (mode === "manual" || mode === "auto") return t("mapping.modeManual");
  if (mode === "builtin") {
    if (pair?.process?.algorithm === "special.upscale-crop-fit") return "CROP FIT";
    if (pair?.process?.algorithm === "special.flagport") return t("mapping.flagportModeLabel");
    if (pair?.process?.algorithm === "special.foreground") {
      return previewEngine?.mappingPreviewFit(pair)?.label || t("mapping.modeBuiltin");
    }
    return t("mapping.modeBuiltin");
  }
  const bgRef = String(pair?.process?.background || "").trim();
  const hasBg = Boolean(bgRef);
  if (
    pair?.process?.fit
    || (typeof pair?.process?.trim === "number" && Number.isInteger(pair.process.trim))
    || hasBg
  ) {
    const baseLabel = previewEngine?.mappingPreviewFit(pair)?.label || t("mapping.modeNone");
    return hasBg ? `${baseLabel} + BG` : baseLabel;
  }
  return t("mapping.modeNone");
}

export const filteredMappings = computed(() => {
  const query = artReplaceState.schemeSearch.trim().toLowerCase();
  if (!query) return artReplaceState.mappings;
  return artReplaceState.mappings.filter((item) => {
    const hay = `${item.name || ""} ${item.path || ""}`.toLowerCase();
    return hay.includes(query);
  });
});

export function filteredMappingPairs(allPairs = allMappingPairs()) {
  const query = artReplaceState.mappingSearch.trim().toLowerCase();
  if (!query) return allPairs;
  return allPairs.filter((pair) => {
    const left = mappingItem("left", pair.leftId);
    const unmapped = isMappingPairUnmapped(pair);
    const right = unmapped ? null : mappingItem("right", pair.rightId);
    const external = pair?.externalMapping
      || externalMappingForFrame(pair?.leftId, pair?.leftFrameIndex);
    const externalNames = externalMappingNames(external);
    const haystack = [
      left?.name || "",
      left?.resourcePath || "",
      mappingFrameLabel(left, pair.leftFrameIndex),
      right?.name || "",
      right?.resourcePath || "",
      unmapped ? "" : mappingFrameLabel(right, pair.rightFrameIndex),
      unmapped
        ? external
          ? `已被 ${externalNames} 映射 其他映射`
          : "未映射 unmapped"
        : "",
      externalNames,
      external?.sourceName || "",
      mappingModeLabel(pair),
    ]
      .join(" ")
      .toLowerCase();
    return haystack.includes(query);
  });
}

export function isSingleImageMappingItem(item) {
  return Boolean(item)
    && String(item.ext || "").toLowerCase() !== "def"
    && Number(item.sourceFrameCount || item.frames?.length || 1) <= 1;
}

export function groupedMappingPairs(pairs) {
  const groups = [];
  for (const pair of pairs) {
    const left = mappingItem("left", pair.leftId);
    const unmapped = isMappingPairUnmapped(pair);
    const right = unmapped ? null : mappingItem("right", pair.rightId);
    if (isSingleImageMappingItem(left)) {
      groups.push({ kind: "image", key: mappingPairKey(pair), left, right, pair });
      continue;
    }
    const previous = groups[groups.length - 1];
    if (previous?.kind === "def" && Number(previous.leftId) === Number(pair.leftId)) {
      previous.pairs.push(pair);
      if (right?.name && !previous.sourceNames.includes(right.name)) {
        previous.sourceNames.push(right.name);
      }
      continue;
    }
    groups.push({
      kind: "def",
      key: `def:${pair.leftId}:${groups.length}`,
      leftId: pair.leftId,
      left,
      sourceNames: right?.name ? [right.name] : [],
      pairs: [pair],
    });
  }
  return groups;
}

let atlasBumpFrame = 0;
function scheduleAtlasVersionBump() {
  if (atlasBumpFrame) return;
  atlasBumpFrame = requestAnimationFrame(() => {
    atlasBumpFrame = 0;
    artReplaceState.atlasVersion += 1;
  });
}

export function ensureMappingAtlas(atlasUrl) {
  if (!atlasUrl) return null;
  const cached = artReplaceState.mappingAtlasCache.get(atlasUrl);
  if (cached) return cached;
  const entry = { url: "", failed: false, loading: true };
  artReplaceState.mappingAtlasCache.set(atlasUrl, entry);
  fetch(atlasUrl)
    .then((response) => {
      if (!response.ok) throw new Error(`HTTP ${response.status}`);
      return response.blob();
    })
    .then((blob) => {
      entry.loading = false;
      if (!blob.size) {
        entry.failed = true;
        return;
      }
      entry.url = URL.createObjectURL(blob);
      scheduleAtlasVersionBump();
    })
    .catch(() => {
      entry.loading = false;
      entry.failed = true;
    });
  return entry;
}

export function mappingAtlasInfo(item, frameIndex) {
  void artReplaceState.atlasVersion;
  if (!item) return { atlasUrl: "", style: {} };
  const tile = 24;
  const columns = 16;
  const atlasUrl = imageApiUrl(item, null, { variant: "atlas", tile, columns });
  const atlas = artReplaceState.mappingAtlasCache.get(atlasUrl);
  return {
    atlasUrl,
    style: {
      backgroundImage: atlas?.url ? `url("${atlas.url}")` : "none",
      backgroundPosition:
        `-${(Number(frameIndex) % columns) * tile}px `
        + `-${Math.floor(Number(frameIndex) / columns) * tile}px`,
    },
  };
}

export function clearMappingAtlasCache() {
  for (const entry of artReplaceState.mappingAtlasCache.values()) {
    if (entry.url && entry.url.startsWith("blob:")) {
      URL.revokeObjectURL(entry.url);
    }
  }
  artReplaceState.mappingAtlasCache.clear();
  artReplaceState.atlasVersion += 1;
}

export function attachMappingPreviewElements(elRefs) {
  previewEngine?.disconnectMappingPreviewObserver?.();
  previewEngine = createMappingPreviewEngine({
    state: artReplaceState,
    persisted: artReplacePersisted,
    elements: elRefs,
    imageApiUrl,
    resourceRefImageApiUrl,
    defPairingApiUrl,
    selectedMappingPair,
    mappingItem,
    isMappingPairUnmapped,
    externalMappingForFrame,
    externalMappingNames,
    mappingFrameLabel,
    mappingModeLabel,
    mappingPairKey,
    scheduleLayoutSave: () => onLayoutSave?.(),
    scheduleViewStateSave: () => onViewStateSave?.(),
    onControlsUpdated() {
      artReplaceState.mappingPreviewHdMode =
        artReplacePersisted.preferredMappingPreviewHdMode || "split";
    },
    onMetaUpdated() {},
  });
  void renderMappingPreview();
}

export function detachMappingPreviewElements() {
  previewEngine?.disconnectMappingPreviewObserver?.();
  previewEngine = null;
}

export function renderMappingPreview() {
  if (!previewEngine) return Promise.resolve();
  return previewEngine.renderMappingPreview();
}

export function setMappingPreviewZoom(zoom, manual = false) {
  if (manual) artReplaceState.mappingPreviewZoomManual = true;
  if (previewEngine) {
    previewEngine.setMappingPreviewZoom(zoom, { allowBelowMin: !manual });
  } else {
    const numeric = Number(zoom);
    const minZoom = manual ? MAPPING_PREVIEW_ZOOM_MIN : MAPPING_PREVIEW_ZOOM_AUTO_MIN;
    artReplaceState.mappingPreviewZoom = Number.isFinite(numeric)
      ? Math.min(MAPPING_PREVIEW_ZOOM_MAX, Math.max(minZoom, Math.round(numeric)))
      : 100;
  }
  artReplaceState.mappingPreviewFit?.();
  onViewStateSave?.();
}

export function toggleMappingPreviewFit() {
  if (!artReplaceState.mappingPreviewZoomManual) {
    artReplaceState.mappingPreviewZoomManual = true;
    setMappingPreviewZoom(artReplaceState.mappingPreviewZoom, true);
    return;
  }
  resetMappingPreviewFit();
}

export function resetMappingPreviewFit() {
  artReplaceState.mappingPreviewZoomManual = false;
  artReplaceState.mappingPreviewPanX = 0.5;
  artReplaceState.mappingPreviewPanY = 0.5;
  artReplaceState.mappingPreviewFit?.();
  onViewStateSave?.();
}

export function setMappingHdMode(mode) {
  artReplacePersisted.preferredMappingPreviewHdMode = mode;
  artReplaceState.mappingPreviewHdMode = mode;
  artReplaceState.mappingPreviewZoomManual = false;
  artReplaceState.mappingPreviewPanX = 0.5;
  artReplaceState.mappingPreviewPanY = 0.5;
  onLayoutSave?.();
  void renderMappingPreview();
}

export function setMappingCutoutEnabled(enabled) {
  const mode = enabled ? "cutout" : "original";
  artReplaceState.mappingPreviewMode = mode;
  artReplacePersisted.preferredMappingPreviewMode = mode;
  onLayoutSave?.();
  void renderMappingPreview();
}

export function setMappingFlagPortComposed(enabled) {
  artReplaceState.mappingPreviewFlagPortComposed = Boolean(enabled);
  void renderMappingPreview();
}

export function setMappingFlagPortMask(enabled) {
  artReplaceState.mappingPreviewFlagPortMask = Boolean(enabled);
  void renderMappingPreview();
}

export function setMappingFlagPortGuide(enabled) {
  artReplaceState.mappingPreviewFlagPortGuide = Boolean(enabled);
  void renderMappingPreview();
}

export function setMappingH3ShadowComposed(enabled) {
  artReplaceState.mappingPreviewH3ShadowComposed = Boolean(enabled);
  void renderMappingPreview();
}

export function setMappingH3ShadowOverlay(enabled) {
  artReplaceState.mappingPreviewH3ShadowOverlay = Boolean(enabled);
  void renderMappingPreview();
}

export function setMappingCompositePreview(enabled) {
  artReplaceState.mappingPreviewComposite = Boolean(enabled);
  void renderMappingPreview();
}

export function selectMappingPair(pair) {
  if (!pair) return;
  const key = mappingPairKey(pair);
  artReplaceState.selectedPairKey = key;
  const currentMapping = artReplaceState.mappingLoadedName || artReplaceState.selectedMappingName;
  if (currentMapping) {
    artReplacePersisted.selectedPairByMapping[currentMapping] = key;
  }
  void renderMappingPreview();
  onViewStateSave?.();
}

export function jumpToMappingItem(item, frameIndex = null) {
  if (!item) return;
  onJumpToResourceCb?.({
    resourcePath: item.resourcePath || "",
    localPath: item.localPath || "",
    sourcePath: item.sourcePath || "",
    name: item.name || "",
    ext: item.ext || "",
    frame: Number.isInteger(Number(frameIndex)) ? Number(frameIndex) : null,
  });
}

export async function loadMappings({ loadCurrent = false, force = false } = {}) {
  try {
    const result = await requestJson(defPairingApiUrl("/mapping/def-pairing/api/mappings"));
    artReplaceState.mappings = Array.isArray(result.mappings) ? result.mappings : [];
    const pendingName = artReplacePersisted.pendingMapping?.selectedMappingName || "";
    if (
      !artReplacePersisted.mappingsHydrated
      && pendingName
      && artReplaceState.mappings.some((item) => item.name === pendingName)
    ) {
      artReplaceState.selectedMappingName = pendingName;
    } else if (
      !artReplaceState.mappings.some(
        (item) => item.name === artReplaceState.selectedMappingName
      )
    ) {
      artReplaceState.selectedMappingName = artReplaceState.mappings[0]?.name || "";
    }
    artReplacePersisted.mappingsHydrated = true;
    if (loadCurrent) {
      await loadMappingData(artReplaceState.selectedMappingName, force);
    }
  } catch (error) {
    showNotice(error.message);
  }
}

export async function loadMappingData(
  name = artReplaceState.selectedMappingName,
  force = true
) {
  if (!name) {
    artReplaceState.mappingData = null;
    artReplaceState.mappingLoadedName = "";
    artReplaceState.selectedPairKey = "";
    void renderMappingPreview();
    return;
  }
  if (
    !force
    && artReplaceState.mappingLoadedName === name
    && artReplaceState.mappingData
  ) {
    void renderMappingPreview();
    return;
  }
  const desiredPairKey =
    (artReplaceState.mappingLoadedName === name && artReplaceState.selectedPairKey)
      ? artReplaceState.selectedPairKey
      : artReplacePersisted.selectedPairByMapping[name]
        || (!artReplaceState.mappingLoadedName && artReplaceState.selectedMappingName === name
          ? artReplaceState.selectedPairKey
          : "");
  const revision = ++artReplaceState.mappingLoadRevision;
  artReplaceState.mappingLoading = true;
  artReplaceState.selectedMappingName = name;
  artReplaceState.mappingLoadedName = "";
  artReplaceState.mappingData = null;
  artReplaceState.selectedPairKey = "";
  clearMappingAtlasCache();
  previewEngine?.clearImageCache?.();
  void renderMappingPreview();
  try {
    const result = await requestJson(
      defPairingApiUrl("/mapping/def-pairing/api/select-mapping"),
      {
        method: "POST",
        body: JSON.stringify({ name, includeFrameHashes: false }),
      }
    );
    if (revision !== artReplaceState.mappingLoadRevision) return;
    const data = result.data || {};
    data.mappingName = data.mappingName || result.mapping || name;
    artReplaceState.mappingData = data;
    artReplaceState.mappingLoadedName = data.mappingName || name;
    artReplaceState.selectedMappingName = artReplaceState.mappingLoadedName;
    const allPairs = allMappingPairs();
    const pairs = filteredMappingPairs(allPairs);
    const savedKey =
      artReplacePersisted.selectedPairByMapping[artReplaceState.mappingLoadedName] || "";
    const preferredKey = desiredPairKey || savedKey;
    if (pairs.some((pair) => mappingPairKey(pair) === preferredKey)) {
      artReplaceState.selectedPairKey = preferredKey;
    } else if (allPairs.some((pair) => mappingPairKey(pair) === preferredKey)) {
      artReplaceState.selectedPairKey = preferredKey;
    } else {
      artReplaceState.selectedPairKey = pairs[0]
        ? mappingPairKey(pairs[0])
        : allPairs[0]
          ? mappingPairKey(allPairs[0])
          : "";
    }
    if (artReplaceState.selectedPairKey) {
      artReplacePersisted.selectedPairByMapping[artReplaceState.mappingLoadedName] =
        artReplaceState.selectedPairKey;
    }
    artReplacePersisted.mappingDataHydrated = true;
    onViewStateSave?.();
  } catch (error) {
    if (revision !== artReplaceState.mappingLoadRevision) return;
    artReplaceState.mappingData = null;
    artReplaceState.mappingLoadedName = "";
    artReplaceState.selectedPairKey = "";
    handleApiError(error);
  } finally {
    if (revision === artReplaceState.mappingLoadRevision) {
      artReplaceState.mappingLoading = false;
      void renderMappingPreview();
    }
  }
}

export async function showCreateMappingDialog() {
  await dialogs.prompt({
    title: t("mapping.dialogNewTitle"),
    label: t("common.name"),
    confirmText: t("mapping.dialogNewConfirm"),
    busyText: t("mapping.dialogNewBusy"),
    maxlength: 100,
    onConfirm: async (name) => {
      const result = await requestJson(
        defPairingApiUrl("/mapping/def-pairing/api/create-mapping"),
        {
          method: "POST",
          body: JSON.stringify({ name }),
        }
      );
      const mappingName = result.mapping?.name || name;
      await loadMappings();
      artReplaceState.selectedMappingName = mappingName;
      await loadMappingData(mappingName, true);
      showTemporaryNotice(t("mapping.noticeCreated", { name: mappingName }));
    },
  });
}

export async function deleteSelectedMapping() {
  const mapping = artReplaceState.mappings.find(
    (value) => value.name === artReplaceState.selectedMappingName
  );
  if (!mapping) return;
  await dialogs.confirm({
    title: t("mapping.dialogDeleteTitle"),
    message: t("mapping.dialogDeleteMessage"),
    summaryLabel: t("mapping.dialogDeleteSummaryLabel"),
    summary: mapping.name,
    confirmText: t("common.delete"),
    busyText: t("common.deleting"),
    danger: true,
    onConfirm: async () => {
      await requestJson(
        defPairingApiUrl("/mapping/def-pairing/api/delete-mapping"),
        {
          method: "POST",
          body: JSON.stringify({ name: mapping.name }),
        }
      );
      const deletedLower = String(mapping.name || "").toLowerCase();
      closeRelatedTabs((tab) => {
        const tabMapping = String(
          tab.params?.mappingShort || tab.params?.mapping || ""
        ).toLowerCase();
        return tabMapping === deletedLower || tabMapping.endsWith(`/${deletedLower}`);
      });
      artReplaceState.selectedMappingName = "";
      artReplaceState.mappingData = null;
      artReplaceState.mappingLoadedName = "";
      artReplaceState.selectedPairKey = "";
      void renderMappingPreview();
      await loadMappings({ loadCurrent: true });
      showTemporaryNotice(t("mapping.noticeDeleted", { name: mapping.name }));
    },
  });
}

export function openDefPairingEditor() {
  if (!artReplaceState.selectedMappingName) return;
  const pair = selectedMappingPair();
  const params = {
    mod: studioState.mod || "data",
    config: studioState.config || "Real-ESRGAN",
    mapping: artReplaceState.selectedMappingName,
  };
  if (pair) {
    params.pair = `${pair.leftId}:${pair.leftFrameIndex}`;
    params.leftId = pair.leftId;
    params.leftFrame = pair.leftFrameIndex;
  }
  openDynamicTab({
    kind: "def-pairing",
    key: `def-pairing:${studioState.mod}:${studioState.config}:${artReplaceState.selectedMappingName}`,
    title: artReplaceState.selectedMappingName,
    subtitle: pair ? `#${pair.leftFrameIndex}` : "",
    params,
  });
}

export function openContourEditor() {
  if (!artReplaceState.selectedMappingName) return;
  const pair = selectedMappingPair();
  const leftItem = pair ? mappingItem("left", pair.leftId) : null;
  const frame = pair ? Number(pair.leftFrameIndex || 0) : 0;
  const target = leftItem?.resourcePath || "";
  const pairKey = pair ? `${pair.leftId}:${pair.leftFrameIndex}` : "";
  openDynamicTab({
    kind: "contour",
    key: `contour:${studioState.mod}:${studioState.config}:${artReplaceState.selectedMappingName}`,
    title: artReplaceState.selectedMappingName,
    subtitle: `#${frame}`,
    params: {
      mod: studioState.mod || "data",
      config: studioState.config || "Real-ESRGAN",
      mapping: artReplaceState.selectedMappingName,
      mappingShort: artReplaceState.selectedMappingName,
      pair: pairKey,
      frame,
      target,
    },
  });
}

function scoreMappingItemForResource(item, resource) {
  if (!item || !resource) return 0;
  const resSourcePath = normalizeJumpPath(resource.sourcePath);
  const resSourceEntry = normalizeJumpPath(resource.sourceEntry);
  const resPath = normalizeJumpPath(resource.path);
  const resFileName = jumpBasename(resource.fileName || resource.path);
  const resFileStem = stripJumpExtension(resFileName);

  const itemResourcePathParts = String(item.resourcePath || "")
    .split("*")
    .filter(Boolean);
  const itemEntry = normalizeJumpPath(
    itemResourcePathParts.length
      ? itemResourcePathParts[itemResourcePathParts.length - 1]
      : item.name
  );
  const itemLocalPath = normalizeJumpPath(item.localPath);
  const itemSourcePath = normalizeJumpPath(item.sourcePath);
  const itemName = jumpBasename(item.name || itemEntry);
  const itemStem = stripJumpExtension(itemName);
  const itemExt = String(item.extension || "").trim().toLowerCase()
    || (itemName.includes(".") ? itemName.split(".").pop() : "");
  const itemIsDef = itemExt === "def"
    ? true
    : itemExt
      ? false
      : Boolean(item.animation);

  const sourceMatches = Boolean(
    (itemLocalPath && resSourcePath && resSourcePath === itemLocalPath)
    || (
      itemSourcePath
      && resSourcePath
      && (
        resSourcePath === itemSourcePath
        || resSourcePath.endsWith(`/${itemSourcePath}`)
        || itemSourcePath.endsWith(`/${resSourcePath}`)
      )
    )
  );

  let score = 0;
  if (!resSourceEntry && sourceMatches) score = 100;
  else if (sourceMatches && resSourceEntry && itemEntry && resSourceEntry === itemEntry) score = 100;
  else if (sourceMatches && resSourceEntry && itemName && jumpBasename(resSourceEntry) === itemName) score = 95;
  else if (resSourceEntry && itemEntry && resSourceEntry === itemEntry) score = 80;
  else if (resSourceEntry && itemName && jumpBasename(resSourceEntry) === itemName) score = 70;
  else if (itemEntry && (resPath === itemEntry || resPath === stripJumpExtension(itemEntry))) score = 65;
  else if (
    itemName
    && (
      resFileName === itemName
      || resFileName === stripJumpExtension(itemName)
      || stripJumpExtension(resFileName) === itemName
    )
  ) score = 60;
  else if (itemStem && resFileStem && itemStem === resFileStem) score = 45;

  if (score <= 0) return 0;
  if (typeof resource.isDef === "boolean") {
    score += itemIsDef === resource.isDef ? 5 : -10;
  }
  return score;
}

function findBestMappingItemForResource(items, resource) {
  if (!Array.isArray(items) || !items.length || !resource) return null;
  let bestItem = null;
  let bestScore = 0;
  for (const item of items) {
    const score = scoreMappingItemForResource(item, resource);
    if (score > bestScore) {
      bestScore = score;
      bestItem = item;
    }
  }
  return bestItem;
}

export function findMappingPairForResource(resource, preferredFrame = null) {
  const data = artReplaceState.mappingData;
  if (!data || !resource) return null;
  const pairs = allMappingPairs();
  if (!pairs.length) return null;

  const leftMatch = findBestMappingItemForResource(data.leftItems, resource);
  if (leftMatch) {
    const leftId = Number(leftMatch.id);
    const itemPairs = pairs.filter((pair) => Number(pair.leftId) === leftId);
    if (itemPairs.length) {
      if (Number.isInteger(preferredFrame) && preferredFrame >= 0) {
        const exactMapped = itemPairs.find(
          (pair) =>
            Number(pair.leftFrameIndex) === preferredFrame
            && !isMappingPairUnmapped(pair)
        );
        if (exactMapped) return exactMapped;
      }
      const firstMapped = itemPairs.find((pair) => !isMappingPairUnmapped(pair));
      if (firstMapped) return firstMapped;
      if (Number.isInteger(preferredFrame) && preferredFrame >= 0) {
        const exactAny = itemPairs.find(
          (pair) => Number(pair.leftFrameIndex) === preferredFrame
        );
        if (exactAny) return exactAny;
      }
      return itemPairs[0];
    }
  }

  const rightMatch = findBestMappingItemForResource(data.rightItems, resource);
  if (rightMatch) {
    const rightId = Number(rightMatch.id);
    const itemPairs = pairs.filter(
      (pair) => !isMappingPairUnmapped(pair) && Number(pair.rightId) === rightId
    );
    if (itemPairs.length) {
      if (Number.isInteger(preferredFrame) && preferredFrame >= 0) {
        const exact = itemPairs.find(
          (pair) => Number(pair.rightFrameIndex) === preferredFrame
        );
        if (exact) return exact;
      }
      return itemPairs[0];
    }
  }
  return null;
}

export async function jumpToMappingForResource(
  mappingName,
  resource,
  { preferredFrame = null, activateMappingTab = null, scrollPair = null } = {}
) {
  const targetMappingName = String(mappingName || "").trim();
  if (!targetMappingName || !resource) return false;

  artReplacePersisted.pendingMapping = null;
  const shouldRefreshMappings =
    studioState.mappingTabNeedsRefresh
    || !artReplaceState.mappings.length
    || !artReplaceState.mappings.some(
      (item) => item.name.toLowerCase() === targetMappingName.toLowerCase()
    );
  studioState.mappingTabNeedsRefresh = false;

  activateMappingTab?.();

  if (shouldRefreshMappings) {
    await loadMappings({ loadCurrent: false, force: false });
  }

  const matchedMapping =
    artReplaceState.mappings.find((item) => item.name === targetMappingName)
    || artReplaceState.mappings.find(
      (item) => item.name.toLowerCase() === targetMappingName.toLowerCase()
    );
  const resolvedMappingName = matchedMapping?.name || targetMappingName;

  if (artReplaceState.schemeSearch.trim()) {
    artReplaceState.schemeSearch = "";
  }
  artReplaceState.selectedMappingName = resolvedMappingName;

  if (
    artReplaceState.mappingLoadedName !== resolvedMappingName
    || !artReplaceState.mappingData
    || shouldRefreshMappings
  ) {
    await loadMappingData(resolvedMappingName, true);
  }

  if (
    !artReplaceState.mappingData
    || artReplaceState.mappingLoadedName !== resolvedMappingName
  ) {
    return false;
  }

  const targetPair = findMappingPairForResource(resource, preferredFrame);
  if (!targetPair) {
    showNotice(
      t("files.noticeMappingResourceNotFound", {
        mapping: resolvedMappingName,
        name: resource.fileName || resource.path,
      })
    );
    return false;
  }

  if (artReplaceState.mappingSearch.trim()) {
    artReplaceState.mappingSearch = "";
  }

  selectMappingPair(targetPair);
  requestAnimationFrame(() => {
    scrollPair?.(mappingPairKey(targetPair));
  });
  hideNotice();
  return true;
}
