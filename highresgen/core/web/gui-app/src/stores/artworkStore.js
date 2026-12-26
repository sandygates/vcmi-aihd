import { computed, reactive } from "vue";
import { setLang, t } from "../lib/i18n.js";
import { previewImageUrl as buildPreviewImageUrl } from "../lib/api.js";
import {
  clamp01,
  formatBytes,
  formatGeneratedUpdatedAt,
  jumpBasename,
  normalizeJumpPath,
  stripJumpExtension,
} from "../lib/format.js";
import {
  cloneRefineContours,
  fixedFrameEdgeFeatherEntries,
  fixedFrameRefineEntries,
  fixedFrameSeedEntries,
  hasFixedSeedValue,
  normalizedResourceFrameEdgeFeathers,
  normalizedResourceFrameRefines,
  normalizedResourceFrameSeeds,
  normalizedSingleEdgeFeather,
  normalizedSingleRefine,
  parseFloatInRange,
  parseIntInRange,
  parseSeedInputText,
} from "../lib/refineContour.js";
import { VALID_PREVIEW_MODES } from "../lib/persistence.js";
import {
  apiGet,
  apiJson,
  applyGenerationState,
  handleApiError,
  hideNotice,
  refreshGenerationState,
  showNotice,
  showTemporaryNotice,
  studioState,
} from "./studioStore.js";
import { dialogs } from "./dialogsStore.js";
import { openAnimationChangesPanel } from "./animationChangesStore.js";
import { isDynamicTabActive } from "./shellTabsStore.js";

export const PREVIEW_ZOOM_MIN = 25;
export const PREVIEW_ZOOM_MAX = 1000;
export const PREVIEW_ZOOM_STEP = 5;
export const PREVIEW_ZOOM_AUTO_MIN = 5;
export const PREVIEW_ZOOM_WHEEL_LEVELS = [
  25, 50, 75, 100, 125, 150, 200, 250, 300, 400, 500, 600, 700, 800, 900, 1000,
];
export const MULTI_PREVIEW_ZOOM_MIN = 50;
export const MULTI_PREVIEW_ZOOM_MAX = 400;
export const MULTI_PREVIEW_ZOOM_STEP = 25;

export const artworkState = reactive({
  data: null,
  tree: null,
  nodes: new Map(),
  parents: new Map(),
  resourceNodeIds: new Map(),
  expanded: new Set(),
  selectedNodeId: "",
  treeSearch: "",
  resources: new Map(),
  duplicateResources: new Map(),
  schemes: [],
  defaultSeed: 42,
  defaultRefineSeed: 42,
  selectedIds: new Set(),
  selectedRowIds: new Set(),
  selectionAnchorId: "",
  currentId: "",
  search: "",
  fileStatusFilter: "all",
  reloading: false,
  savingSelection: false,
  startingGeneration: false,
  autoDetectingAnimations: false,
  treeVersion: 0,
  filesVersion: 0,
  preview: {
    id: "",
    mode: "ai",
    frame: 0,
    count: 1,
    playing: false,
    desiredPlaying: false,
    loading: false,
    multiple: false,
    multiCount: 0,
    multiResources: [],
    multiSelectedIds: new Set(),
    multiSelectionAnchorId: "",
    multiZoom: 100,
    zoom: 100,
    zoomManual: false,
    panX: 0.5,
    panY: 0.5,
    splitPercent: 50,
    frameInterval: 120,
    width: 0,
    height: 0,
    panelWidth: 0,
    panelHeight: 0,
    sourceWidth: 0,
    sourceHeight: 0,
    generatedAvailable: false,
    generatedFactor: 2,
    isDuplicate: false,
    conflictId: "",
    selfFrameCount: 1,
    conflictFrameCount: 1,
    previewVersion: "",
    detail: null,
    error: "",
  },
  refineEditor: {
    editing: false,
    mode: "include",
    visible: true,
    contours: [],
    draftPoints: [],
    selectedIndex: -1,
    dragging: null,
    contextKey: "",
    form: {
      prompt: "",
      model: "flux2-klein-4b",
      seed: "",
      resolution: "",
      steps: "",
      tiled: false,
      tileOverlap: "",
      feather: "",
      contextPadding: "",
      matting: false,
      preserveColor: false,
    },
  },
  featherEditor: {
    editing: false,
    mode: "include",
    visible: true,
    autoDetecting: false,
    batchDetecting: false,
    contours: [],
    draftPoints: [],
    selectedIndex: -1,
    dragging: null,
    contextKey: "",
    background: "",
    offsetX: null,
    offsetY: null,
    form: {
      width: "2",
      threshold: "24",
    },
  },
  layout: {
    treeWidth: 0,
    previewWidth: 0,
    propertiesHeight: 0,
  },
  treeColumns: {
    weights: {
      name: 2.35,
      scheme: 0.85,
      total: 0.8,
    },
  },
  fileColumns: {
    weights: {
      name: 1.5,
      path: 2.1,
      type: 0.85,
      resolution: 0.72,
      frames: 0.56,
      seed: 0.78,
      mapping: 0.9,
      state: 0.65,
      updated: 1.15,
    },
  },
  duplicateFileColumns: {
    weights: {
      name: 1.5,
      path: 2.3,
      type: 0.85,
      resolution: 0.72,
      frames: 0.56,
      conflictPath: 2.8,
    },
  },
  moveResourcesDialog: {
    open: false,
    ids: [],
  },
});

export const artworkPersisted = reactive({
  resourcesHydrated: false,
  preferredPreviewMode: "ai",
  preferredDuplicatePreviewMode: "side-by-side",
  pendingResources: null,
  pendingResourcesScroll: null,
  pendingPreview: null,
});

// Internal non-reactive runtime caches and counters
let selectionTimer = null;
let metadataRevision = 0;
let metadataQueue = [];
const metadataQueuedIds = new Set();
let metadataLoading = false;
let pendingJumpTarget = null;
let lastHandledJumpNonce = "";

let callbacks = {
  scheduleLayoutSave: null,
  scheduleViewStateSave: null,
  activateTab: null,
  jumpToMappingForResource: null,
  scrollTreeNodeIntoView: null,
  scrollResourceRowIntoView: null,
  restoreResourcesScroll: null,
};

let previewBridge = {
  loadPreview: null,
  loadPreviewFrame: null,
  clearPreview: null,
  renderMultiResourcePreview: null,
  pausePlaybackTimer: null,
  startPlayback: null,
  stopPlayback: null,
  switchPreviewMode: null,
  applyPreviewScale: null,
  updateAutoPreviewZoom: null,
  renderRefineContourOverlay: null,
  isSideBySideActive: null,
};

export function configureArtworkCallbacks(cbs = {}) {
  callbacks = { ...callbacks, ...cbs };
}

export function registerArtworkPreviewBridge(bridge = {}) {
  previewBridge = { ...previewBridge, ...bridge };
}

export function previewImageUrl(id, variant, frame = 0, scale = 0, version = "") {
  return buildPreviewImageUrl(
    studioState.mod,
    studioState.config,
    id,
    variant,
    frame,
    scale,
    version
  );
}

export function normalizePreviewZoom(zoom, { allowBelowMin = false } = {}) {
  const numeric = Number(zoom);
  if (!Number.isFinite(numeric)) {
    return 100;
  }
  const minZoom = allowBelowMin ? PREVIEW_ZOOM_AUTO_MIN : PREVIEW_ZOOM_MIN;
  return Math.min(PREVIEW_ZOOM_MAX, Math.max(minZoom, Math.round(numeric)));
}

export function setPreviewZoom(zoom, options = undefined) {
  const normalized = normalizePreviewZoom(zoom, options);
  artworkState.preview.zoom = normalized;
  return normalized;
}

export function normalizeMultiPreviewZoom(zoom) {
  const numeric = Number(zoom);
  if (!Number.isFinite(numeric)) {
    return 100;
  }
  const snapped = Math.round(numeric / MULTI_PREVIEW_ZOOM_STEP) * MULTI_PREVIEW_ZOOM_STEP;
  return Math.min(MULTI_PREVIEW_ZOOM_MAX, Math.max(MULTI_PREVIEW_ZOOM_MIN, snapped));
}

export function setMultiPreviewZoom(zoom) {
  const normalized = normalizeMultiPreviewZoom(zoom);
  artworkState.preview.multiZoom = normalized;
  return normalized;
}

export function setPreviewSplitPercent(value) {
  artworkState.preview.splitPercent = Math.min(100, Math.max(0, Number(value)));
  callbacks.scheduleLayoutSave?.();
}

export function pauseArtworkPlayback() {
  previewBridge.pausePlaybackTimer?.();
}

export function stopArtworkPlayback(resetFrame = false) {
  previewBridge.stopPlayback?.(resetFrame);
}

export function startArtworkPlayback() {
  return previewBridge.startPlayback?.() || false;
}

export function switchArtworkPreviewMode(mode) {
  return previewBridge.switchPreviewMode?.(mode);
}

export function loadArtworkPreviewFrame(frame, opts) {
  return previewBridge.loadPreviewFrame?.(frame, opts);
}

export function renderRefineContourOverlay() {
  previewBridge.renderRefineContourOverlay?.();
}

export function refreshArtworkPreviewLayout() {
  previewBridge.updateAutoPreviewZoom?.();
  previewBridge.applyPreviewScale?.();
}

export function getAnyResource(id) {
  if (!id) {
    return null;
  }
  return (
    artworkState.resources.get(id)
    || artworkState.duplicateResources.get(id)
    || null
  );
}

export const isDuplicateNodeSelected = computed(() => {
  void artworkState.treeVersion;
  return Boolean(
    artworkState.nodes.get(artworkState.selectedNodeId)?.duplicateNode
  );
});

export function isFileStructureRoot(node) {
  return Boolean(
    node?.virtualGroup
    && !node?.duplicateNode
    && (!Array.isArray(node.path) || node.path.length === 0)
  );
}

export function isBuiltInCategoryNode(node) {
  return Boolean(
    node?.configuredRoot
    || node?.virtualRoot
    || isFileStructureRoot(node)
    || node?.duplicateNode
  );
}

export function duplicateNodeDisplayName(node) {
  if (!node?.duplicateNode) {
    return node?.name || "";
  }
  if (node.duplicateDiffLevel === "visual-diff") {
    return t("tree.duplicateVisualDiff");
  }
  if (node.duplicateDiffLevel === "pixel-equal") {
    return t("tree.duplicatePixelEqual");
  }
  if (node.duplicateDiffLevel === "identical") {
    return t("tree.duplicateIdentical");
  }
  if (node.duplicateDiffLevel === "unknown") {
    return t("tree.duplicateUnknown");
  }
  return t("tree.duplicateResources");
}

export function formatDuplicateDiffMeta(diffLevel) {
  if (diffLevel === "visual-diff") {
    return {
      label: t("files.diffVisualDiff"),
      title: t("files.diffVisualDiffTitle"),
      stateClass: "is-visual-diff",
    };
  }
  if (diffLevel === "pixel-equal") {
    return {
      label: t("files.diffPixelEqual"),
      title: t("files.diffPixelEqualTitle"),
      stateClass: "is-pixel-equal",
    };
  }
  if (diffLevel === "identical") {
    return {
      label: t("files.diffIdentical"),
      title: t("files.diffIdenticalTitle"),
      stateClass: "is-identical",
    };
  }
  if (diffLevel === "unknown") {
    return {
      label: "-",
      title: t("files.diffUnknownTitle"),
      stateClass: "is-unknown",
    };
  }
  return {
    label: "…",
    title: t("files.diffLoadingTitle"),
    stateClass: "is-loading",
  };
}

export function indexTree(groups) {
  artworkState.nodes.clear();
  artworkState.parents.clear();
  artworkState.resourceNodeIds.clear();
  const append = (nodes, depth, parentId, inheritedVirtualGroup = false) => {
    for (const node of nodes || []) {
      node.virtualGroup = inheritedVirtualGroup || Boolean(node.virtualGroup);
      node.duplicateNode = Boolean(node.duplicateNode);
      node.duplicateGroup = Boolean(node.duplicateGroup);
      node.duplicateDiffLevel = String(node.duplicateDiffLevel || "");
      artworkState.nodes.set(node.id, { ...node, depth });
      artworkState.parents.set(node.id, parentId);
      for (const fileId of node.fileIds || []) {
        if (!artworkState.resourceNodeIds.has(fileId)) {
          artworkState.resourceNodeIds.set(fileId, node.id);
        }
      }
      append(node.children, depth + 1, node.id, node.virtualGroup);
    }
  };
  append(groups, 0, "");
}

export function expandParents(nodeId) {
  let changed = false;
  let parentId = artworkState.parents.get(nodeId);
  while (parentId) {
    if (!artworkState.expanded.has(parentId)) {
      artworkState.expanded.add(parentId);
      changed = true;
    }
    parentId = artworkState.parents.get(parentId);
  }
  if (changed) {
    artworkState.treeVersion += 1;
  }
  return changed;
}

export function treeContainsNode(node, nodeId) {
  if (!node || !nodeId) {
    return false;
  }
  if (node.id === nodeId) {
    return true;
  }
  for (const child of node.children || []) {
    if (treeContainsNode(child, nodeId)) {
      return true;
    }
  }
  return false;
}

export function isDescendantNode(nodeId, ancestorId) {
  if (!nodeId || !ancestorId) {
    return false;
  }
  let current = artworkState.parents.get(nodeId);
  while (current) {
    if (current === ancestorId) {
      return true;
    }
    current = artworkState.parents.get(current);
  }
  return false;
}

export function descendants(node) {
  const result = [];
  const append = (value) => {
    result.push(value);
    for (const child of value.children || []) {
      append(child);
    }
  };
  append(node);
  return result;
}

export function directResources(node) {
  return (node?.fileIds || [])
    .map((id) => getAnyResource(id))
    .filter(Boolean);
}

export function nodeResources(node, recursive = true) {
  const nodes = recursive ? descendants(node) : [node];
  const ids = new Set();
  for (const value of nodes) {
    if (value.duplicateNode && !node?.duplicateNode) {
      continue;
    }
    for (const id of value.fileIds || []) {
      ids.add(id);
    }
  }
  return [...ids].map((id) => getAnyResource(id)).filter(Boolean);
}

export function firstResourceNode(nodes) {
  for (const node of nodes || []) {
    if (!node.duplicateNode && node.fileIds?.length) {
      return node;
    }
  }
  for (const node of nodes || []) {
    if (node.duplicateNode) {
      continue;
    }
    const child = firstResourceNode(node.children);
    if (child) {
      return child;
    }
  }
  return null;
}

function countDuplicateSubtree(node) {
  let total = (node.fileIds || []).length;
  for (const child of node.children || []) {
    total += countDuplicateSubtree(child);
  }
  node.totalCount = total;
  node.generatedCount = 0;
  node.selectableCount = 0;
  node.selectedCount = 0;
  node.excludedCount = total;
  node.unavailableCount = 0;
  return total;
}

function countNode(node) {
  if (node.duplicateNode) {
    countDuplicateSubtree(node);
    return {
      total: 0,
      generated: 0,
      selectable: 0,
      selected: 0,
      excluded: 0,
      unavailable: 0,
    };
  }
  const directItems = directResources(node);
  let total = 0;
  let generated = 0;
  let selectable = 0;
  let selected = 0;
  let excluded = 0;
  let unavailable = 0;
  for (const resource of directItems) {
    total += 1;
    generated += resource.generated ? 1 : 0;
    excluded += resource.excluded ? 1 : 0;
    unavailable += resource.unavailable ? 1 : 0;
    if (resource.selectable) {
      selectable += 1;
      selected += artworkState.selectedIds.has(resource.id) ? 1 : 0;
    }
  }
  for (const child of node.children || []) {
    const counts = countNode(child);
    total += counts.total;
    generated += counts.generated;
    selectable += counts.selectable;
    selected += counts.selected;
    excluded += counts.excluded;
    unavailable += counts.unavailable;
  }
  node.totalCount = total;
  node.generatedCount = generated;
  node.selectableCount = selectable;
  node.selectedCount = selected;
  node.excludedCount = excluded;
  node.unavailableCount = unavailable;
  return {
    total,
    generated,
    selectable,
    selected,
    excluded,
    unavailable,
  };
}

export function updateAllNodeCounts() {
  if (artworkState.tree) {
    countNode(artworkState.tree);
    artworkState.treeVersion += 1;
  }
}

export function schemeSummary(node) {
  if (node.duplicateNode) {
    return "-";
  }
  const schemes = new Set();
  const schemeNames = new Map(
    (artworkState.schemes || []).map((scheme) => [scheme.algorithm, scheme.name])
  );
  const schemeLabel = (value) => {
    const key = value.algorithm || "realesrgan";
    return schemeNames.get(key) || key;
  };
  const collect = (value) => {
    if (value.duplicateNode) {
      return;
    }
    if (value.fileIds?.length) {
      schemes.add(value.skipGeneration ? t("tree.schemeSkip") : schemeLabel(value));
    }
    for (const child of value.children || []) {
      collect(child);
    }
  };
  collect(node);
  if (schemes.size === 0) {
    return node.virtualRoot
      ? "-"
      : node.skipGeneration
        ? t("tree.schemeSkip")
        : schemeLabel(node);
  }
  return schemes.size === 1 ? [...schemes][0] : t("tree.schemeMixed");
}

export function treeSearchActive() {
  return artworkState.treeSearch.trim().length > 0;
}

export function filteredTree() {
  if (!artworkState.tree) {
    return null;
  }
  const query = artworkState.treeSearch.trim().toLocaleLowerCase();
  if (!query) {
    return artworkState.tree;
  }
  const filterNode = (node, includeSubtree = false) => {
    const nodeDisplayName = node.duplicateNode
      ? duplicateNodeDisplayName(node)
      : isFileStructureRoot(node)
        ? t("tree.fileStructure")
        : String(node.name || "");
    const selfMatches = nodeDisplayName.toLocaleLowerCase().includes(query);
    const includeChildren = includeSubtree || selfMatches;
    const children = (node.children || [])
      .map((child) => filterNode(child, includeChildren))
      .filter(Boolean);
    if (!includeChildren && children.length === 0) {
      return null;
    }
    return {
      ...node,
      children: includeChildren ? (node.children || []) : children,
    };
  };
  return filterNode(artworkState.tree);
}

export const visibleTreeRows = computed(() => {
  void artworkState.treeVersion;
  const root = filteredTree();
  const searching = treeSearchActive();
  const rows = [];
  const append = (nodes) => {
    for (const node of nodes || []) {
      const depth = artworkState.nodes.get(node.id)?.depth ?? 1;
      rows.push({ node, depth });
      if (searching || artworkState.expanded.has(node.id)) {
        append(node.children);
      }
    }
  };
  append(root?.children || []);
  return rows;
});

export function toggleTreeNodeExpanded(nodeId) {
  if (treeSearchActive()) {
    return;
  }
  if (artworkState.expanded.has(nodeId)) {
    artworkState.expanded.delete(nodeId);
  } else {
    artworkState.expanded.add(nodeId);
  }
  artworkState.treeVersion += 1;
  callbacks.scheduleViewStateSave?.();
}

export function expandAllTreeNodes() {
  artworkState.expanded = new Set(
    [...artworkState.nodes.values()]
      .filter((node) => node.children?.length)
      .map((node) => node.id)
  );
  artworkState.treeVersion += 1;
  callbacks.scheduleViewStateSave?.();
}

export function collapseAllTreeNodes() {
  artworkState.expanded.clear();
  artworkState.treeVersion += 1;
  callbacks.scheduleViewStateSave?.();
}

export function selectTreeNode(nodeId) {
  const previousId = artworkState.currentId;
  artworkState.selectedNodeId = nodeId;
  resetRowSelectionForResources(filteredResources(), true);
  artworkState.treeVersion += 1;
  artworkState.filesVersion += 1;
  if (previousId !== artworkState.currentId || !artworkState.preview.id) {
    showRowSelectionPreview();
  }
  callbacks.scheduleViewStateSave?.();
}

export function syncTreeToResource(resourceId, { scroll = true } = {}) {
  if (!resourceId || !artworkState.tree) {
    return;
  }
  const currentNode = artworkState.nodes.get(artworkState.selectedNodeId);
  const nodeId = (currentNode?.fileIds || []).includes(resourceId)
    ? currentNode.id
    : artworkState.resourceNodeIds.get(resourceId);
  if (!nodeId || !artworkState.nodes.has(nodeId)) {
    return;
  }
  let changed = false;
  if (treeSearchActive() && !treeContainsNode(filteredTree(), nodeId)) {
    artworkState.treeSearch = "";
    changed = true;
  }
  if (expandParents(nodeId)) {
    changed = true;
  }
  if (artworkState.selectedNodeId !== nodeId) {
    artworkState.selectedNodeId = nodeId;
    changed = true;
  }
  if (changed) {
    artworkState.treeVersion += 1;
  }
  if (scroll) {
    callbacks.scrollTreeNodeIntoView?.(nodeId);
  }
}

export function filteredResources() {
  const query = artworkState.search.trim().toLowerCase();
  const selectedNode = artworkState.nodes.get(artworkState.selectedNodeId);
  if (selectedNode?.duplicateNode) {
    let resources = selectedNode.duplicateGroup
      ? nodeResources(selectedNode, true)
      : directResources(selectedNode);
    if (query) {
      resources = resources.filter((resource) => {
        return resource.path.toLowerCase().includes(query)
          || resource.fileName.toLowerCase().includes(query)
          || (resource.conflictPath || "").toLowerCase().includes(query)
          || (resource.resourcePath || "").toLowerCase().includes(query);
      });
    }
    return resources.sort((left, right) => left.path.localeCompare(right.path));
  }
  let resources;
  if (query) {
    resources = [...artworkState.resources.values()]
      .filter((resource) => {
        return resource.path.toLowerCase().includes(query)
          || resource.fileName.toLowerCase().includes(query)
          || (resource.sourcePath || "").toLowerCase().includes(query);
      })
      .sort((left, right) => left.path.localeCompare(right.path));
  } else {
    resources = directResources(selectedNode)
      .sort((left, right) => left.path.localeCompare(right.path));
  }
  if (artworkState.fileStatusFilter === "generated") {
    return resources.filter((resource) => resource.generated);
  }
  if (artworkState.fileStatusFilter === "ungenerated") {
    return resources.filter((resource) => !resource.generated);
  }
  return resources;
}

export const visibleResources = computed(() => {
  void artworkState.filesVersion;
  void artworkState.treeVersion;
  return filteredResources();
});

export function setSearchQuery(value) {
  const previousId = artworkState.currentId;
  artworkState.search = value;
  const resources = filteredResources();
  if (previousId && resources.some((resource) => resource.id === previousId)) {
    artworkState.selectedRowIds = new Set([previousId]);
    artworkState.selectionAnchorId = previousId;
    artworkState.currentId = previousId;
  } else {
    resetRowSelectionForResources(resources, true);
  }
  artworkState.filesVersion += 1;
  if (artworkState.currentId) {
    callbacks.scrollResourceRowIntoView?.(artworkState.currentId);
  }
  if (previousId !== artworkState.currentId || !artworkState.preview.id) {
    showRowSelectionPreview();
  }
  callbacks.scheduleViewStateSave?.();
}

export function setFileStatusFilter(filter) {
  const previousId = artworkState.currentId;
  artworkState.fileStatusFilter = filter;
  resetRowSelectionForResources(filteredResources(), true);
  artworkState.filesVersion += 1;
  if (previousId !== artworkState.currentId || !artworkState.preview.id) {
    showRowSelectionPreview();
  }
  callbacks.scheduleViewStateSave?.();
}

export function selectedRowResources(resources = null) {
  const visible = resources || filteredResources();
  return visible.filter((resource) => artworkState.selectedRowIds.has(resource.id));
}

export function resetRowSelectionForResources(resources, selectFirst = true) {
  artworkState.selectedRowIds = new Set();
  artworkState.selectionAnchorId = "";
  artworkState.currentId = "";
  if (!selectFirst || !resources.length) {
    return;
  }
  const firstId = resources[0].id;
  artworkState.selectedRowIds.add(firstId);
  artworkState.selectionAnchorId = firstId;
  artworkState.currentId = firstId;
}

export function selectedMultiPreviewResources() {
  const resources = artworkState.preview.multiResources || [];
  const selected = artworkState.preview.multiSelectedIds;
  if (!selected || selected.size === 0) {
    return [];
  }
  return resources.filter((resource) => selected.has(resource.id));
}

export function clearMultiPreviewSelection() {
  artworkState.preview.multiSelectedIds = new Set();
  artworkState.preview.multiSelectionAnchorId = "";
}

export function selectAllMultiPreviewCards() {
  const resources = artworkState.preview.multiResources || [];
  artworkState.preview.multiSelectedIds = new Set(resources.map((r) => r.id));
  if (
    !resources.some((r) => r.id === artworkState.preview.multiSelectionAnchorId)
  ) {
    artworkState.preview.multiSelectionAnchorId = resources[0]?.id || "";
  }
}

export function setMultiPreviewSelection(ids, anchorId = "") {
  const next = new Set(ids || []);
  artworkState.preview.multiSelectedIds = next;
  if (anchorId) {
    artworkState.preview.multiSelectionAnchorId = anchorId;
  } else if (
    artworkState.preview.multiSelectionAnchorId
    && !next.has(artworkState.preview.multiSelectionAnchorId)
  ) {
    artworkState.preview.multiSelectionAnchorId = [...next][0] || "";
  }
}

export function openMoveResourcesModal(ids) {
  const movableIds = (Array.isArray(ids) ? ids : [])
    .filter((id) => {
      const res = getAnyResource(id);
      return Boolean(res && !res.duplicate);
    });
  if (!movableIds.length) {
    return;
  }
  artworkState.moveResourcesDialog.ids = movableIds;
  artworkState.moveResourcesDialog.open = true;
}

export function closeMoveResourcesModal() {
  artworkState.moveResourcesDialog.open = false;
  artworkState.moveResourcesDialog.ids = [];
}

export function getMovableCategoryNodes() {
  void artworkState.treeVersion;
  if (!artworkState.tree) {
    return [];
  }
  const result = [];
  const walk = (nodes, depth, ancestors) => {
    for (const node of nodes || []) {
      if (node.virtualGroup || node.duplicateNode) {
        continue;
      }
      const displayName = node.configuredRoot
        ? (node.name || t("tree.rootFallback"))
        : (node.name || "");
      const trail = node.configuredRoot
        ? [displayName]
        : [...ancestors, displayName];
      result.push({
        id: node.id,
        name: displayName,
        fullPath: trail.join(" / "),
        depth,
        totalCount: Number(node.totalCount || 0),
        configuredRoot: Boolean(node.configuredRoot),
        node,
      });
      walk(node.children, depth + 1, trail);
    }
  };
  walk(artworkState.tree.children, 0, []);
  return result;
}

export async function moveResourcesToCategoryNode(
  ids,
  targetNode,
  { rethrow = false } = {}
) {
  if (!targetNode || targetNode.virtualGroup || targetNode.duplicateNode) {
    return false;
  }
  const movableIds = [...new Set(Array.isArray(ids) ? ids : [])].filter((id) => {
    const res = getAnyResource(id);
    return Boolean(res && !res.duplicate);
  });
  if (!movableIds.length) {
    return false;
  }
  const isRoot = Boolean(targetNode.virtualRoot || targetNode.configuredRoot);
  try {
    await treeOperation(
      {
        operation: "move-resources",
        groupIndex: isRoot ? -1 : targetNode.groupIndex,
        path: isRoot ? [] : (targetNode.path || []),
        ids: movableIds,
      },
      { rethrow: true }
    );
  } catch (error) {
    if (rethrow) {
      throw error;
    }
    handleApiError(error);
    return false;
  }
  if (artworkState.preview.multiSelectedIds.size > 0) {
    const remaining = new Set(artworkState.preview.multiSelectedIds);
    for (const id of movableIds) {
      remaining.delete(id);
    }
    artworkState.preview.multiSelectedIds = remaining;
    if (!remaining.has(artworkState.preview.multiSelectionAnchorId)) {
      artworkState.preview.multiSelectionAnchorId = [...remaining][0] || "";
    }
  }
  const targetName = isRoot
    ? (targetNode.name || t("tree.rootFallback"))
    : (targetNode.name || t("tree.rootFallback"));
  showTemporaryNotice(
    t("files.noticeMovedResources", {
      count: movableIds.length,
      target: targetName,
    })
  );
  return true;
}

export function showRowSelectionPreview() {
  const selected = selectedRowResources();
  if (selected.length > 1) {
    artworkState.preview.multiResources = selected;
    previewBridge.renderMultiResourcePreview?.(selected);
    return;
  }
  artworkState.preview.multiResources = [];
  clearMultiPreviewSelection();
  const id = selected[0]?.id || artworkState.currentId;
  if (id) {
    void previewBridge.loadPreview?.(id);
  } else {
    previewBridge.clearPreview?.();
  }
}

export function selectResourceRow(id, { toggle = false, range = false } = {}) {
  const resources = filteredResources();
  const ids = resources.map((resource) => resource.id);
  const targetIndex = ids.indexOf(id);
  if (targetIndex < 0) {
    return;
  }

  if (range) {
    let anchorId = artworkState.selectionAnchorId || artworkState.currentId;
    let anchorIndex = ids.indexOf(anchorId);
    if (anchorIndex < 0) {
      anchorId = id;
      anchorIndex = targetIndex;
    }
    const start = Math.min(anchorIndex, targetIndex);
    const end = Math.max(anchorIndex, targetIndex);
    artworkState.selectedRowIds = new Set(ids.slice(start, end + 1));
    artworkState.selectionAnchorId = anchorId;
    artworkState.currentId = id;
  } else if (toggle) {
    if (artworkState.selectedRowIds.has(id)) {
      artworkState.selectedRowIds.delete(id);
    } else {
      artworkState.selectedRowIds.add(id);
    }
    artworkState.selectionAnchorId = id;
    artworkState.currentId = id;
  } else {
    artworkState.selectedRowIds = new Set([id]);
    artworkState.selectionAnchorId = id;
    artworkState.currentId = id;
  }

  syncTreeToResource(id);
  artworkState.filesVersion += 1;
  callbacks.scrollResourceRowIntoView?.(id);
  showRowSelectionPreview();
  callbacks.scheduleViewStateSave?.();
}

export function selectAllVisibleRows() {
  const resources = filteredResources();
  if (!resources.length) {
    return;
  }
  artworkState.selectedRowIds = new Set(resources.map((resource) => resource.id));
  if (!artworkState.selectedRowIds.has(artworkState.currentId)) {
    artworkState.currentId = resources[0].id;
  }
  if (!resources.some((resource) => resource.id === artworkState.selectionAnchorId)) {
    artworkState.selectionAnchorId = resources[0].id;
  }
  artworkState.filesVersion += 1;
  callbacks.scrollResourceRowIntoView?.(artworkState.currentId);
  showRowSelectionPreview();
  callbacks.scheduleViewStateSave?.();
}

export function toggleResource(resource) {
  if (!resource.selectable) {
    return;
  }
  if (artworkState.selectedIds.has(resource.id)) {
    artworkState.selectedIds.delete(resource.id);
    resource.selected = false;
  } else {
    artworkState.selectedIds.add(resource.id);
    resource.selected = true;
  }
  updateAllNodeCounts();
  artworkState.filesVersion += 1;
  queueSelectionSave();
}

export function setNodeSelection(node, selected) {
  const ids = nodeResources(node, true)
    .filter((resource) => resource.selectable)
    .map((resource) => resource.id);
  for (const id of ids) {
    const resource = artworkState.resources.get(id);
    if (!resource) {
      continue;
    }
    if (selected) {
      artworkState.selectedIds.add(id);
      resource.selected = true;
    } else {
      artworkState.selectedIds.delete(id);
      resource.selected = false;
    }
  }
  updateAllNodeCounts();
  artworkState.filesVersion += 1;
  queueSelectionSave();
}

export function selectVisibleResources() {
  for (const resource of filteredResources()) {
    if (!resource.selectable) {
      continue;
    }
    artworkState.selectedIds.add(resource.id);
    resource.selected = true;
  }
  updateAllNodeCounts();
  artworkState.filesVersion += 1;
  queueSelectionSave();
}

export function clearSelectedResources() {
  artworkState.selectedIds.clear();
  for (const resource of artworkState.resources.values()) {
    resource.selected = false;
  }
  updateAllNodeCounts();
  artworkState.filesVersion += 1;
  queueSelectionSave();
}

export function applySelectionIds(ids) {
  if (!Array.isArray(ids)) {
    return;
  }
  artworkState.selectedIds = new Set(ids);
  for (const resource of artworkState.resources.values()) {
    resource.selected = artworkState.selectedIds.has(resource.id);
  }
  updateAllNodeCounts();
  artworkState.filesVersion += 1;
}

export function queueSelectionSave() {
  clearTimeout(selectionTimer);
  artworkState.savingSelection = true;
  selectionTimer = setTimeout(async () => {
    try {
      await saveSelection();
    } catch (error) {
      handleApiError(error);
      await refreshGenerationState();
    }
  }, 180);
}

export async function saveSelection() {
  clearTimeout(selectionTimer);
  selectionTimer = null;
  try {
    const result = await apiJson("PUT", "generation/selections", {
      ids: [...artworkState.selectedIds],
    });
    if (result.selectedIds) {
      applySelectionIds(result.selectedIds);
    }
    applyGenerationState(result.generation);
    return result;
  } finally {
    artworkState.savingSelection = false;
  }
}

export async function startGeneration() {
  if (studioState.generation.running || artworkState.startingGeneration) {
    return;
  }
  artworkState.startingGeneration = true;
  try {
    await saveSelection();
    if (!studioState.generation.canGenerate) {
      throw new Error(t("tree.errorSelectToGenerate"));
    }
    const result = await apiJson("POST", "generation/jobs");
    applyGenerationState(result.generation);
    showNotice(
      t("tree.noticeGenerationStarted", { count: studioState.generation.selectedCount })
    );
  } catch (error) {
    handleApiError(error);
    await refreshGenerationState();
  } finally {
    artworkState.startingGeneration = false;
  }
}

export function resourceTypeKind(resource) {
  const isDef = typeof resource.isDef === "boolean"
    ? resource.isDef
    : Number(resource.type) === 2;
  if (!isDef) {
    return "image";
  }
  return resource.animation ? "animation" : "packed";
}

export function resourceMappingNames(resource) {
  if (!Array.isArray(resource?.mappingNames)) {
    return [];
  }
  const seen = new Set();
  const names = [];
  for (const raw of resource.mappingNames) {
    const name = String(raw || "").trim();
    if (!name) {
      continue;
    }
    const key = name.toLowerCase();
    if (seen.has(key)) {
      continue;
    }
    seen.add(key);
    names.push(name);
  }
  return names;
}

export function resourceStateLabel(resource) {
  if (resource.unavailable) {
    return t("files.stateUnavailable");
  }
  if (resource.excluded) {
    return t("files.stateExcluded");
  }
  if (resource.generated) {
    return t("files.stateGenerated");
  }
  if (resource.hasGeneratedFiles) {
    return artworkState.selectedIds.has(resource.id)
      ? t("files.stateSelected")
      : t("files.statePartial");
  }
  if (artworkState.selectedIds.has(resource.id)) {
    return t("files.stateSelected");
  }
  return t("files.stateReady");
}

export function resolveEffectiveSeed(resource, frameIndex = -1) {
  const frameSeeds = normalizedResourceFrameSeeds(resource);
  if (frameIndex >= 0) {
    const frameNumber = frameIndex + 1;
    const value = frameSeeds[String(frameNumber)];
    if (hasFixedSeedValue(value)) {
      return { value, source: "frame" };
    }
  }
  if (hasFixedSeedValue(resource?.seed)) {
    return { value: resource.seed, source: "resource" };
  }
  return { value: artworkState.defaultSeed, source: "default" };
}

export function formatResourceSeedCell(resource) {
  const hasResSeed = hasFixedSeedValue(resource?.seed);
  const frameEntries = fixedFrameSeedEntries(resource);
  const hasResRefine = Boolean(
    normalizedSingleRefine(resource?.refine, artworkState.defaultRefineSeed)
  );
  const refineEntries = fixedFrameRefineEntries(
    resource,
    artworkState.defaultRefineSeed
  );
  const refineCount = (hasResRefine ? 1 : 0) + refineEntries.length;
  const refineSuffix = refineCount > 0
    ? t("aiConfig.seedBadgeRefineSuffix", { count: refineCount })
    : "";
  const frameDetail = frameEntries.length
    ? t("aiConfig.seedTitleFramesLine", {
      items: frameEntries
        .slice(0, 8)
        .map(([frameNum, value]) => `#${frameNum}=${value}`)
        .join(", "),
      more: frameEntries.length > 8
        ? t("aiConfig.seedTitleFramesMore", { count: frameEntries.length })
        : "",
    })
    : "";
  const refineItems = [
    ...(hasResRefine ? [t("aiConfig.seedTitleRefineWhole")] : []),
    ...refineEntries.slice(0, 6).map(([frameNum, cfg]) => `#${frameNum}(s${cfg.seed})`),
  ].join(", ");
  const refineDetail = refineCount > 0
    ? t("aiConfig.seedTitleRefineLine", { items: refineItems })
    : "";
  if (hasResSeed && frameEntries.length > 0) {
    return {
      label: t("aiConfig.seedBadgeMultiFrame", {
        seed: resource.seed,
        count: frameEntries.length,
        refine: refineSuffix,
      }),
      title: t("aiConfig.seedTitleWhole", {
        seed: resource.seed,
        frames: frameDetail,
        refine: refineDetail,
      }),
      stateClass: "is-fixed",
    };
  }
  if (hasResSeed) {
    return {
      label: `${resource.seed}${refineSuffix}`,
      title: t("aiConfig.seedTitleFixed", {
        seed: resource.seed,
        refine: refineDetail,
      }),
      stateClass: "is-fixed",
    };
  }
  if (frameEntries.length > 0) {
    return {
      label: t("aiConfig.seedBadgeDefaultFrames", {
        count: frameEntries.length,
        refine: refineSuffix,
      }),
      title: t("aiConfig.seedTitleDefault", {
        seed: artworkState.defaultSeed,
        frames: frameDetail,
        refine: refineDetail,
      }),
      stateClass: "is-frame-only",
    };
  }
  if (refineCount > 0) {
    return {
      label: t("aiConfig.seedBadgeDefault", { refine: refineSuffix }),
      title: t("aiConfig.seedTitleSoftwareDefault", {
        seed: artworkState.defaultSeed,
        refine: refineDetail,
      }),
      stateClass: "is-frame-only",
    };
  }
  return {
    label: t("common.default"),
    title: t("aiConfig.seedTitleSoftwareDefault", {
      seed: artworkState.defaultSeed,
      refine: "",
    }),
    stateClass: "is-default",
  };
}

export function formatPreviewDetailLine(detail) {
  if (!detail) {
    return "";
  }
  const dimensions = detail.width && detail.height
    ? `${detail.width}x${detail.height}`
    : t("preview.unknownSize");
  if (detail.duplicate) {
    const conflictDims = detail.conflictWidth && detail.conflictHeight
      ? `${detail.conflictWidth}x${detail.conflictHeight}`
      : "";
    const conflictFrames = Number(detail.conflictFrameCount || 0);
    const hasConflictDiffMeta = Boolean(
      (conflictDims && conflictDims !== dimensions)
      || (conflictFrames > 0 && conflictFrames !== Number(detail.frameCount || 0))
    );
    const conflictSuffix = hasConflictDiffMeta
      ? t("preview.duplicateConflictMetaSuffix", {
        dimensions: conflictDims || t("preview.unknownSize"),
        frames: Math.max(1, conflictFrames || 1),
      })
      : "";
    return t("preview.duplicateDetailLine", {
      dimensions,
      frames: detail.frameCount,
      size: formatBytes(detail.size),
    }) + conflictSuffix;
  }
  const scales = (detail.generatedScales || []).join("/x");
  const generated = detail.generated
    ? t("preview.generatedScales", { scales })
    : (detail.generatedScales || []).length
      ? t("preview.partialScales", { scales })
      : t("preview.notGenerated");
  const updatedLabel = formatGeneratedUpdatedAt(detail.generatedUpdatedAt);
  const updated = updatedLabel
    ? t("preview.updatedSuffix", { time: updatedLabel })
    : "";
  return t("preview.detailLine", {
    dimensions,
    frames: detail.frameCount,
    size: formatBytes(detail.size),
    generated,
    updated,
  });
}

export function syncRefineEditorContext(force = false) {
  const resource = !artworkState.preview.multiple && artworkState.preview.id
    ? artworkState.resources.get(artworkState.preview.id)
    : null;
  if (!resource) {
    return;
  }
  const isMultiFrame = artworkState.preview.count > 1;
  const frameNumber = isMultiFrame ? artworkState.preview.frame + 1 : 0;
  const nextContextKey = `${resource.id}|${frameNumber}`;
  if (!force && artworkState.refineEditor.contextKey === nextContextKey) {
    return;
  }
  const frameRefines = normalizedResourceFrameRefines(
    resource,
    artworkState.defaultRefineSeed
  );
  const activeRefine = isMultiFrame
    ? frameRefines[String(frameNumber)] || null
    : normalizedSingleRefine(resource.refine, artworkState.defaultRefineSeed);
  artworkState.refineEditor.contextKey = nextContextKey;
  artworkState.refineEditor.contours = cloneRefineContours(
    activeRefine?.contours || []
  );
  artworkState.refineEditor.draftPoints = [];
  artworkState.refineEditor.selectedIndex = -1;
  artworkState.refineEditor.dragging = null;
  artworkState.refineEditor.form.prompt = activeRefine ? activeRefine.prompt : "";
  artworkState.refineEditor.form.model = activeRefine
    ? activeRefine.model
    : "flux2-klein-4b";
  artworkState.refineEditor.form.seed = activeRefine ? String(activeRefine.seed) : "";
  artworkState.refineEditor.form.resolution = activeRefine
    ? String(activeRefine.resolution)
    : "";
  artworkState.refineEditor.form.steps = activeRefine
    ? String(activeRefine.steps)
    : "";
  artworkState.refineEditor.form.tiled = Boolean(activeRefine?.tiled);
  artworkState.refineEditor.form.tileOverlap = activeRefine
    ? String(activeRefine.tileOverlap)
    : "";
  artworkState.refineEditor.form.feather = activeRefine
    ? String(activeRefine.feather)
    : "";
  artworkState.refineEditor.form.contextPadding = activeRefine
    ? String(activeRefine.contextPadding)
    : "";
  artworkState.refineEditor.form.matting = Boolean(activeRefine?.matting);
  artworkState.refineEditor.form.preserveColor = Boolean(
    activeRefine?.preserveColor
  );
  syncFeatherEditorContext(force);
  renderRefineContourOverlay();
}

export function syncFeatherEditorContext(force = false) {
  const resource = !artworkState.preview.multiple && artworkState.preview.id
    ? artworkState.resources.get(artworkState.preview.id)
    : null;
  if (!resource) {
    return;
  }
  const isMultiFrame = artworkState.preview.count > 1;
  const frameNumber = isMultiFrame ? artworkState.preview.frame + 1 : 0;
  const nextContextKey = `${resource.id}|${frameNumber}`;
  if (!force && artworkState.featherEditor.contextKey === nextContextKey) {
    return;
  }
  const frameFeathers = normalizedResourceFrameEdgeFeathers(resource);
  const activeFeather = isMultiFrame
    ? frameFeathers[String(frameNumber)] || normalizedSingleEdgeFeather(resource.edgeFeather)
    : normalizedSingleEdgeFeather(resource.edgeFeather);
  artworkState.featherEditor.contextKey = nextContextKey;
  artworkState.featherEditor.contours = cloneRefineContours(
    activeFeather?.contours || []
  );
  artworkState.featherEditor.draftPoints = [];
  artworkState.featherEditor.selectedIndex = -1;
  artworkState.featherEditor.dragging = null;
  artworkState.featherEditor.background = activeFeather?.background || "";
  artworkState.featherEditor.offsetX = activeFeather?.offsetX ?? null;
  artworkState.featherEditor.offsetY = activeFeather?.offsetY ?? null;
  artworkState.featherEditor.form.width = activeFeather
    ? String(activeFeather.width)
    : "2";
  renderRefineContourOverlay();
}

export function finishFeatherDraftContour() {
  const ed = artworkState.featherEditor;
  if (ed.draftPoints.length < 3) {
    return false;
  }
  ed.contours.push({
    include: ed.mode !== "exclude",
    points: ed.draftPoints.map(([x, y]) => [x, y]),
  });
  ed.selectedIndex = ed.contours.length - 1;
  ed.draftPoints = [];
  renderRefineContourOverlay();
  return true;
}

export function finishRefineDraftContour() {
  const ed = artworkState.refineEditor;
  if (ed.draftPoints.length < 3) {
    return false;
  }
  ed.contours.push({
    include: ed.mode !== "exclude",
    points: ed.draftPoints.map(([x, y]) => [x, y]),
  });
  ed.selectedIndex = ed.contours.length - 1;
  ed.draftPoints = [];
  renderRefineContourOverlay();
  return true;
}

function applySeedUpdateResponse(result) {
  if (typeof result?.defaultSeed === "number") {
    artworkState.defaultSeed = result.defaultSeed;
  }
  const updated = result?.updated;
  if (updated && typeof updated === "object") {
    for (const [id, entry] of Object.entries(updated)) {
      const resource = artworkState.resources.get(id);
      if (!resource || !entry || typeof entry !== "object") {
        continue;
      }
      resource.seed = hasFixedSeedValue(entry.seed) ? entry.seed : null;
      resource.frameSeeds = normalizedResourceFrameSeeds(entry);
    }
  }
  artworkState.filesVersion += 1;
}

function applyRefineUpdateResponse(result) {
  if (typeof result?.defaultRefineSeed === "number") {
    artworkState.defaultRefineSeed = result.defaultRefineSeed;
  }
  const updated = result?.updated;
  if (updated && typeof updated === "object") {
    for (const [id, entry] of Object.entries(updated)) {
      const resource = artworkState.resources.get(id);
      if (!resource || !entry || typeof entry !== "object") {
        continue;
      }
      resource.refine = normalizedSingleRefine(
        entry.refine,
        artworkState.defaultRefineSeed
      );
      resource.frameRefines = normalizedResourceFrameRefines(
        entry,
        artworkState.defaultRefineSeed
      );
      if (id === artworkState.preview.id) {
        syncRefineEditorContext(true);
      }
    }
  }
  artworkState.filesVersion += 1;
}

export async function saveResourceSeed(ids, seed) {
  const result = await apiJson("PUT", "resource-tree/seeds", { ids, seed });
  applySeedUpdateResponse(result);
  showTemporaryNotice(
    seed === null
      ? t("aiConfig.noticeSeedRestored", {
        count: ids.length,
        seed: artworkState.defaultSeed,
      })
      : t("aiConfig.noticeSeedFixed", { count: ids.length, seed })
  );
}

export async function saveFrameSeed(id, frameNumber, seed) {
  const result = await apiJson("PUT", "resource-tree/seeds", {
    id,
    frameNumber,
    seed,
  });
  applySeedUpdateResponse(result);
  showTemporaryNotice(
    seed === null
      ? t("aiConfig.noticeFrameSeedCleared", { frame: frameNumber })
      : t("aiConfig.noticeFrameSeedFixed", { frame: frameNumber, seed })
  );
}

export async function saveRefineConfig(id, frameNumber, refine) {
  const payload = { id, refine };
  if (frameNumber !== null && frameNumber >= 1) {
    payload.frameNumber = frameNumber;
  }
  const result = await apiJson("PUT", "resource-tree/refines", payload);
  applyRefineUpdateResponse(result);
  const scope = frameNumber !== null
    ? t("aiConfig.refineScopeFrame", { frame: frameNumber })
    : t("aiConfig.refineScopeImage");
  showTemporaryNotice(
    refine === null
      ? t("aiConfig.noticeRefineCleared", { scope })
      : t("aiConfig.noticeRefineSaved", { scope, seed: refine.seed })
  );
}

export async function submitCurrentRefineForm() {
  const id = artworkState.preview.id;
  if (!id || artworkState.preview.multiple) {
    return;
  }
  if (artworkState.refineEditor.draftPoints.length >= 3) {
    finishRefineDraftContour();
  }
  const form = artworkState.refineEditor.form;
  const prompt = String(form.prompt ?? "").trim();
  const frameNumber = artworkState.preview.count > 1
    ? artworkState.preview.frame + 1
    : null;
  if (!prompt) {
    await saveRefineConfig(id, frameNumber, null);
    return;
  }
  const parsedSeed = parseSeedInputText(form.seed);
  const model = String(form.model || "flux2-klein-4b");
  const defaultSteps =
    model === "qwen-image-2.1-turbo" || model === "qwen-image-edit-2511" ? 8 : 4;
  const refinePayload = {
    prompt,
    model,
    seed: parsedSeed === null ? artworkState.defaultRefineSeed : parsedSeed,
    resolution: parseIntInRange(form.resolution, 640, 256, 1536),
    steps: parseIntInRange(form.steps, defaultSteps, 1, 30),
    tiled: Boolean(form.tiled),
    tileOverlap: parseIntInRange(form.tileOverlap, 256, 0, 1024),
    feather: parseIntInRange(form.feather, 16, 0, 256),
    contextPadding: parseIntInRange(form.contextPadding, 160, 0, 2048),
    matting: Boolean(form.matting),
    preserveColor: Boolean(form.preserveColor),
    contours: cloneRefineContours(artworkState.refineEditor.contours),
  };
  await saveRefineConfig(id, frameNumber, refinePayload);
}

function applyEdgeFeatherUpdateResponse(result) {
  const updated = result?.updated;
  if (updated && typeof updated === "object") {
    for (const [id, entry] of Object.entries(updated)) {
      const resource = artworkState.resources.get(id);
      if (!resource || !entry || typeof entry !== "object") {
        continue;
      }
      resource.edgeFeather = normalizedSingleEdgeFeather(entry.edgeFeather);
      resource.frameEdgeFeathers = normalizedResourceFrameEdgeFeathers(entry);
      if (id === artworkState.preview.id) {
        syncFeatherEditorContext(true);
      }
    }
  }
  artworkState.filesVersion += 1;
}

export async function saveEdgeFeatherConfig(id, frameNumber, edgeFeather) {
  const payload = { id, edgeFeather };
  if (frameNumber !== null && frameNumber >= 1) {
    payload.frameNumber = frameNumber;
  }
  const result = await apiJson("PUT", "resource-tree/feathers", payload);
  applyEdgeFeatherUpdateResponse(result);
  const scope = frameNumber !== null
    ? t("aiConfig.refineScopeFrame", { frame: frameNumber })
    : t("aiConfig.refineScopeImage");
  showTemporaryNotice(
    edgeFeather === null
      ? t("aiConfig.noticeFeatherCleared", { scope })
      : t("aiConfig.noticeFeatherSaved", {
        scope,
        width: edgeFeather.width,
        count: edgeFeather.contours.length,
      })
  );
}

export async function submitCurrentFeatherForm() {
  const id = artworkState.preview.id;
  if (!id || artworkState.preview.multiple) {
    return;
  }
  if (artworkState.featherEditor.draftPoints.length >= 3) {
    finishFeatherDraftContour();
  }
  const ed = artworkState.featherEditor;
  const frameNumber = artworkState.preview.count > 1
    ? artworkState.preview.frame + 1
    : null;
  const contours = cloneRefineContours(ed.contours);
  if (!contours.some((c) => c.include)) {
    await saveEdgeFeatherConfig(id, frameNumber, null);
    return;
  }
  const width = parseFloatInRange(ed.form.width, 2.0, 0.5, 32.0);
  const featherPayload = {
    width,
    contours,
  };
  if (ed.background) {
    featherPayload.background = ed.background;
  }
  if (Number.isInteger(ed.offsetX)) {
    featherPayload.offsetX = ed.offsetX;
  }
  if (Number.isInteger(ed.offsetY)) {
    featherPayload.offsetY = ed.offsetY;
  }
  await saveEdgeFeatherConfig(id, frameNumber, featherPayload);
}

export async function autoDetectCurrentFeatherFromBackground() {
  const id = artworkState.preview.id;
  if (!id || artworkState.preview.multiple || artworkState.featherEditor.autoDetecting) {
    return;
  }
  const ed = artworkState.featherEditor;
  ed.autoDetecting = true;
  try {
    const width = parseFloatInRange(ed.form.width, 2.0, 0.5, 32.0);
    const threshold = parseFloatInRange(ed.form.threshold, 24.0, 4.0, 96.0);
    const payload = {
      id,
      frameIndex: artworkState.preview.count > 1 ? artworkState.preview.frame : 0,
      width,
      threshold,
      save: false,
    };
    const result = await apiJson("POST", "resource-tree/feathers/auto-detect", payload);
    const detected = normalizedSingleEdgeFeather(result?.edgeFeather);
    ed.background = String(result?.background || "");
    ed.offsetX = Number.isInteger(result?.offsetX) ? result.offsetX : null;
    ed.offsetY = Number.isInteger(result?.offsetY) ? result.offsetY : null;
    ed.draftPoints = [];
    ed.selectedIndex = -1;
    if (detected && detected.contours.length > 0) {
      ed.contours = cloneRefineContours(detected.contours);
      ed.visible = true;
      artworkState.refineEditor.editing = false;
      if (artworkState.preview.mode === "side-by-side") {
        void switchArtworkPreviewMode(
          artworkState.preview.generatedAvailable ? "ai" : "original"
        );
      }
      renderRefineContourOverlay();
      showTemporaryNotice(
        t("aiConfig.noticeFeatherAutoDetected", {
          background: ed.background || "-",
          count: ed.contours.length,
        })
      );
    } else {
      ed.contours = [];
      renderRefineContourOverlay();
      showTemporaryNotice(
        t("aiConfig.noticeFeatherAutoEmpty", {
          background: ed.background || "-",
        })
      );
    }
  } finally {
    ed.autoDetecting = false;
  }
}

export async function batchAutoDetectFeathersFromBackground() {
  const ed = artworkState.featherEditor;
  if (ed.batchDetecting) {
    return;
  }
  const width = parseFloatInRange(ed.form.width, 2.0, 0.5, 32.0);
  const threshold = parseFloatInRange(ed.form.threshold, 24.0, 4.0, 96.0);
  const confirmed = await dialogs.confirm({
    title: t("aiConfig.dialogBatchFeatherTitle"),
    message: t("aiConfig.dialogBatchFeatherMessage", { width, threshold }),
    confirmText: t("aiConfig.featherBatchRun"),
    busyText: t("aiConfig.featherBatchRunning"),
  });
  if (!confirmed) {
    return;
  }
  ed.batchDetecting = true;
  try {
    const result = await apiJson("POST", "resource-tree/feathers/auto-detect", {
      batch: true,
      overwrite: false,
      width,
      threshold,
    });
    applyEdgeFeatherUpdateResponse(result);
    showTemporaryNotice(
      t("aiConfig.noticeFeatherBatchDone", {
        updated: Number(result?.updatedCount || 0),
        processed: Number(result?.processedCount || 0),
        skipped: Number(result?.skippedCount || 0),
      })
    );
  } finally {
    ed.batchDetecting = false;
  }
}

export async function promptResourceSeed(targets) {
  const list = (targets || []).filter(Boolean);
  if (!list.length) {
    return;
  }
  const single = list.length === 1 ? list[0] : null;
  const currentValue = single && hasFixedSeedValue(single.seed)
    ? String(single.seed)
    : "";
  await dialogs.prompt({
    title: single
      ? t("aiConfig.dialogSeedTitleSingle", { name: single.fileName })
      : t("aiConfig.dialogSeedTitleMulti", { count: list.length }),
    message: t("aiConfig.dialogSeedMessage", { seed: artworkState.defaultSeed }),
    label: "Seed",
    value: currentValue,
    placeholder: t("aiConfig.seedPlaceholderWithDefault", {
      seed: artworkState.defaultSeed,
    }),
    required: false,
    confirmText: t("common.save"),
    busyText: t("common.saving"),
    validate: (value) => {
      try {
        parseSeedInputText(value);
        return "";
      } catch (error) {
        return error.message;
      }
    },
    onConfirm: async (value) => {
      const parsed = parseSeedInputText(value);
      await saveResourceSeed(list.map((item) => item.id), parsed);
    },
  });
}

async function pumpResourceMetadata() {
  if (metadataLoading || !metadataQueue.length) {
    return;
  }
  metadataLoading = true;
  const revision = metadataRevision;
  const ids = metadataQueue.splice(0, 64);
  try {
    const payload = await apiJson("POST", "resource-metadata", { ids });
    if (revision === metadataRevision && Array.isArray(payload.resources)) {
      for (const item of payload.resources) {
        const resource = getAnyResource(item.id);
        if (!resource) {
          continue;
        }
        resource.metadataLoaded = true;
        resource.metadataAvailable = Boolean(item.available);
        resource.width = Math.max(0, Number(item.width || 0));
        resource.height = Math.max(0, Number(item.height || 0));
        resource.frameCount = Math.max(0, Number(item.frameCount || 0));
      }
      artworkState.filesVersion += 1;
    }
  } catch {
    if (revision === metadataRevision) {
      for (const id of ids) {
        const resource = getAnyResource(id);
        if (!resource) {
          continue;
        }
        resource.metadataLoaded = true;
        resource.metadataAvailable = false;
        resource.width = 0;
        resource.height = 0;
        resource.frameCount = 0;
      }
      artworkState.filesVersion += 1;
    }
  } finally {
    if (revision === metadataRevision) {
      for (const id of ids) {
        metadataQueuedIds.delete(id);
      }
      metadataLoading = false;
      if (metadataQueue.length) {
        void pumpResourceMetadata();
      }
    }
  }
}

export function queueResourceMetadata(resources) {
  let queued = false;
  for (const resource of resources || []) {
    if (resource.metadataLoaded || metadataQueuedIds.has(resource.id)) {
      continue;
    }
    metadataQueuedIds.add(resource.id);
    metadataQueue.push(resource.id);
    queued = true;
  }
  if (queued) {
    void pumpResourceMetadata();
  }
}

export async function treeOperation(
  payload,
  { rethrow = false, nextSelectedNodeId = "" } = {}
) {
  try {
    const routes = {
      save: ["PUT", "resource-tree"],
      "add-group": ["POST", "resource-tree/groups"],
      "add-folder": ["POST", "resource-tree/folders"],
      "rename-root": ["PUT", "resource-tree/root"],
      rename: ["PUT", "resource-tree/folders/name"],
      delete: ["DELETE", "resource-tree/nodes"],
      algorithm: ["PUT", "resource-tree/algorithms"],
      mark: ["PUT", "resource-tree/marks"],
      "move-node": ["POST", "resource-tree/node-moves"],
      "move-resources": ["POST", "resource-tree/resource-moves"],
    };
    const route = routes[payload.operation];
    if (!route) {
      throw new Error(`Unknown resource tree operation: ${payload.operation}`);
    }
    const { operation, ...body } = payload;
    const result = await apiJson(route[0], route[1], body);
    if (result.selectedIds) {
      applySelectionIds(result.selectedIds);
    }
    if (operation !== "save") {
      if (nextSelectedNodeId) {
        artworkState.selectedNodeId = nextSelectedNodeId;
      }
      await loadArtwork(true);
    }
  } catch (error) {
    if (rethrow) {
      throw error;
    }
    handleApiError(error);
  }
}

export async function promptTreeName({
  title,
  label,
  value = "",
  placeholder = "",
  confirmText = "OK",
  busyText = "Saving...",
  payload,
}) {
  await dialogs.prompt({
    title,
    label,
    value,
    placeholder,
    confirmText,
    busyText,
    maxlength: 100,
    onConfirm: async (name) => {
      if (name === String(value).trim()) {
        return;
      }
      await treeOperation(payload(name), { rethrow: true });
    },
  });
}

export async function promptAddGroup() {
  await promptTreeName({
    title: t("tree.dialogAddDirTitle"),
    label: t("tree.dialogAddDirLabel"),
    value: t("tree.dialogAddDirDefault"),
    confirmText: t("common.add"),
    busyText: t("common.adding"),
    payload: (name) => ({ operation: "add-group", name }),
  });
}

export async function showTreeDeleteDialog(node) {
  const parentId = artworkState.parents.get(node.id);
  const parentNode = parentId ? artworkState.nodes.get(parentId) : null;
  const parentName = parentNode?.name || t("tree.parentFallback");
  await dialogs.confirm({
    title: t("tree.dialogDeleteDirTitle"),
    message: t("tree.dialogDeleteDirMessage", { parent: parentName }),
    summaryLabel: t("tree.dialogDeleteDirSummaryLabel"),
    summary: node.name,
    confirmText: t("common.delete"),
    busyText: t("common.deleting"),
    danger: true,
    onConfirm: async () => {
      const selectedInsideDeleted =
        artworkState.selectedNodeId === node.id
        || isDescendantNode(artworkState.selectedNodeId, node.id);
      await treeOperation(
        {
          operation: "delete",
          groupIndex: node.groupIndex,
          path: node.path || [],
        },
        {
          rethrow: true,
          nextSelectedNodeId: selectedInsideDeleted ? parentId || "" : "",
        }
      );
    },
  });
}

export async function deleteGeneratedResources(resources) {
  const targets = resources.filter((resource) => resource.hasGeneratedFiles);
  if (!targets.length) {
    return;
  }
  showNotice(
    targets.length === 1
      ? t("files.noticeDeletingSingle")
      : t("files.noticeDeletingMulti", { count: targets.length })
  );
  const started = await apiJson("POST", "generated-file-deletions", {
    currentId: targets[0].id,
    ids: targets.map((resource) => resource.id),
  });
  const count = Number(started.count || targets.length);
  const deadline = Date.now() + Math.max(120000, count * 15000);
  while (Date.now() < deadline) {
    const result = await apiGet("generated-file-deletions/status");
    if (!result.running) {
      await loadArtwork(true);
      if (result.error) {
        throw new Error(result.error);
      }
      if (
        targets.every(
          (resource) => !artworkState.resources.get(resource.id)?.hasGeneratedFiles
        )
      ) {
        showTemporaryNotice(
          targets.length === 1
            ? t("files.noticeDeletedSingle")
            : t("files.noticeDeletedMulti", { count: targets.length })
        );
        return;
      }
      throw new Error(t("files.errorDeletePartial"));
    }
    await new Promise((resolve) => setTimeout(resolve, 250));
  }
  throw new Error(t("files.errorDeleteTimeout"));
}

export async function showDeleteResourcesDialog(resources) {
  const targets = resources.filter((resource) => resource.hasGeneratedFiles);
  if (!targets.length) {
    return;
  }
  const single = targets.length === 1;
  const preview = targets.slice(0, 3).map((resource) => resource.path).join("; ");
  const summary = single
    ? targets[0].path
    : `${preview}${targets.length > 3 ? t("files.dialogDeleteSummaryMore", { count: targets.length - 3 }) : ""}`;
  await dialogs.confirm({
    title: t("files.dialogDeleteTitle"),
    message: single
      ? t("files.dialogDeleteMessageSingle")
      : t("files.dialogDeleteMessageMulti", { count: targets.length }),
    summaryLabel: single
      ? t("files.dialogDeleteSummarySingle")
      : t("files.dialogDeleteSummaryMulti"),
    summary,
    confirmText: t("common.delete"),
    busyText: t("common.deleting"),
    danger: true,
    onConfirm: async () => {
      await deleteGeneratedResources(targets);
    },
  });
}

async function copyTextToClipboard(text) {
  try {
    await navigator.clipboard.writeText(text);
  } catch {
    const textarea = document.createElement("textarea");
    textarea.value = text;
    textarea.style.position = "fixed";
    textarea.style.opacity = "0";
    document.body.append(textarea);
    textarea.select();
    document.execCommand("copy");
    textarea.remove();
  }
}

export async function runResourceCommand(resourceId, command, extra = {}) {
  const resource = getAnyResource(resourceId);
  if (!resource) {
    return;
  }
  if (command === "locate-conflict") {
    if (resource.conflictResourceId) {
      locateResourceInMainList(resource.conflictResourceId);
    }
    return;
  }
  if (command === "copy-conflict-path") {
    const targetPath = String(resource.conflictPath || "");
    if (!targetPath) {
      return;
    }
    await copyTextToClipboard(targetPath);
    showTemporaryNotice(t("files.noticeCopied", { path: targetPath }));
    return;
  }
  if (command === "jump-mapping") {
    const mappingName = extra.mappingName || "";
    if (mappingName) {
      await callbacks.jumpToMappingForResource?.(mappingName, resource);
    }
    return;
  }
  if (command === "clear-selection") {
    clearSelectedResources();
    return;
  }
  if (command === "delete-generated") {
    const targets = Array.isArray(extra.targets) && extra.targets.length
      ? extra.targets
      : selectedRowResources();
    await showDeleteResourcesDialog(targets);
    return;
  }
  if (command === "copy-path") {
    await copyTextToClipboard(resource.path);
    showTemporaryNotice(t("files.noticeCopied", { path: resource.path }));
    return;
  }
  if (command === "set-animation" || command === "set-image") {
    const targets = Array.isArray(extra.targets) && extra.targets.length
      ? [...extra.targets]
      : selectedRowResources();
    if (!targets.length) {
      targets.push(resource);
    }
    const animation = command === "set-animation";
    const ids = targets.map((candidate) => candidate.id);
    await apiJson("PUT", "resource-tree/animations", { ids, animation });
    for (const id of ids) {
      const target = artworkState.resources.get(id);
      if (target) {
        target.animation = animation;
      }
    }
    artworkState.filesVersion += 1;
    const kind = animation ? t("files.kindAnimation") : t("files.kindImage");
    showTemporaryNotice(
      targets.length === 1
        ? t("files.noticeMarkedSingle", { kind })
        : t("files.noticeMarkedMulti", { count: targets.length, kind })
    );
    return;
  }
  if (command === "set-seed") {
    const targets = Array.isArray(extra.targets) && extra.targets.length
      ? [...extra.targets]
      : selectedRowResources();
    if (!targets.length) {
      targets.push(resource);
    }
    await promptResourceSeed(targets);
    return;
  }
  if (command === "open-directory") {
    const result = await apiJson("POST", "generated-directory-opens", {
      currentId: resource.id,
    });
    if (result.selectedIds) {
      applySelectionIds(result.selectedIds);
    }
    return;
  }
  throw new Error(`Unknown resource command: ${command}`);
}

function findTreeNodeForResource(node, resourceId) {
  if (!node) {
    return null;
  }
  if ((node.fileIds || []).includes(resourceId)) {
    return node;
  }
  for (const child of node.children || []) {
    const found = findTreeNodeForResource(child, resourceId);
    if (found) {
      return found;
    }
  }
  return null;
}

export function locateResourceInMainList(resourceId) {
  if (!resourceId || !artworkState.tree) {
    return;
  }
  callbacks.activateTab?.("resources");
  const node = findTreeNodeForResource(artworkState.tree, resourceId);
  if (node) {
    if (artworkState.treeSearch) {
      artworkState.treeSearch = "";
    }
    expandParents(node.id);
    artworkState.selectedNodeId = node.id;
  }
  if (artworkState.search) {
    artworkState.search = "";
  }
  if (artworkState.fileStatusFilter !== "all") {
    artworkState.fileStatusFilter = "all";
  }
  artworkState.treeVersion += 1;
  artworkState.filesVersion += 1;
  selectResourceRow(resourceId);
  callbacks.scrollResourceRowIntoView?.(resourceId);
}

async function applyAutoDetectedAnimationChanges(items) {
  const toTrueIds = [];
  const toFalseIds = [];
  for (const item of items || []) {
    if (item.animation) {
      toTrueIds.push(item.id);
    } else {
      toFalseIds.push(item.id);
    }
  }
  if (toTrueIds.length) {
    await apiJson("PUT", "resource-tree/animations", {
      ids: toTrueIds,
      animation: true,
    });
    for (const id of toTrueIds) {
      const target = artworkState.resources.get(id);
      if (target) {
        target.animation = true;
      }
    }
  }
  if (toFalseIds.length) {
    await apiJson("PUT", "resource-tree/animations", {
      ids: toFalseIds,
      animation: false,
    });
    for (const id of toFalseIds) {
      const target = artworkState.resources.get(id);
      if (target) {
        target.animation = false;
      }
    }
  }
  artworkState.filesVersion += 1;
  const updatedTotal = toTrueIds.length + toFalseIds.length;
  if (updatedTotal > 0) {
    showTemporaryNotice(
      t("files.noticeAutoDetectUpdated", {
        total: updatedTotal,
        toAnim: toTrueIds.length,
        toAtlas: toFalseIds.length,
      }),
      3500
    );
  }
}

export async function runAutoDetectAnimations() {
  if (
    artworkState.autoDetectingAnimations
    || studioState.generation.running
    || !artworkState.tree
  ) {
    return;
  }
  artworkState.autoDetectingAnimations = true;
  showNotice(t("files.noticeAutoDetectChecking"));
  try {
    const result = await apiJson("POST", "resource-tree/animations/auto-detect", {});
    const changes = Array.isArray(result.changes) ? result.changes : [];
    if (changes.length) {
      hideNotice();
      openAnimationChangesPanel(
        {
          sourceLabel: artworkState.data?.source || studioState.mod || "",
          totalDefCount: Number(result.totalDefCount || 0),
          classifiedCount: Number(result.classifiedCount || 0),
          skippedCount: Number(result.skippedCount || 0),
          changes,
          treeRoot: artworkState.tree,
          loadDetail: (id) => apiGet(`resources/${encodeURIComponent(id)}`),
          frameImageUrl: (id, frame, version) =>
            previewImageUrl(id, "original", frame, 0, version),
          onConfirm: applyAutoDetectedAnimationChanges,
          onLocate: locateResourceInMainList,
        },
        t
      );
    } else {
      showTemporaryNotice(
        t("files.noticeAutoDetectNoChanges", {
          total: Number(result.totalDefCount || 0),
        }),
        3500
      );
    }
  } catch (error) {
    handleApiError(error);
  } finally {
    artworkState.autoDetectingAnimations = false;
  }
}

export function findResourceForJump(target) {
  if (!target || !artworkState.resources.size) {
    return null;
  }
  if (target.resourceId && artworkState.resources.has(target.resourceId)) {
    return artworkState.resources.get(target.resourceId);
  }
  const resourcePathParts = String(target.resourcePath || "")
    .split("*")
    .filter(Boolean);
  const targetEntry = normalizeJumpPath(
    resourcePathParts.length
      ? resourcePathParts[resourcePathParts.length - 1]
      : target.name
  );
  const targetLocalPath = normalizeJumpPath(target.localPath);
  const targetSourcePath = normalizeJumpPath(target.sourcePath);
  const targetName = jumpBasename(target.name || targetEntry);
  const targetStem = stripJumpExtension(targetName);
  const targetExt = String(target.ext || "").trim().toLowerCase()
    || (targetName.includes(".") ? targetName.split(".").pop() : "");
  const targetIsDef = targetExt === "def" ? true : targetExt ? false : null;

  let bestResource = null;
  let bestScore = 0;

  for (const resource of artworkState.resources.values()) {
    const resSourcePath = normalizeJumpPath(resource.sourcePath);
    const resSourceEntry = normalizeJumpPath(resource.sourceEntry);
    const resPath = normalizeJumpPath(resource.path);
    const resFileName = jumpBasename(resource.fileName || resource.path);
    const resFileStem = stripJumpExtension(resFileName);

    const sourceMatches = Boolean(
      (targetLocalPath && resSourcePath === targetLocalPath)
      || (
        targetSourcePath
        && resSourcePath
        && (
          resSourcePath === targetSourcePath
          || resSourcePath.endsWith(`/${targetSourcePath}`)
        )
      )
    );

    let score = 0;
    if (!resSourceEntry && sourceMatches) {
      score = 100;
    } else if (
      sourceMatches
      && resSourceEntry
      && targetEntry
      && resSourceEntry === targetEntry
    ) {
      score = 100;
    } else if (
      sourceMatches
      && resSourceEntry
      && targetName
      && jumpBasename(resSourceEntry) === targetName
    ) {
      score = 95;
    } else if (resSourceEntry && targetEntry && resSourceEntry === targetEntry) {
      score = 80;
    } else if (
      resSourceEntry
      && targetName
      && jumpBasename(resSourceEntry) === targetName
    ) {
      score = 70;
    } else if (
      targetEntry
      && (resPath === targetEntry || resPath === stripJumpExtension(targetEntry))
    ) {
      score = 65;
    } else if (targetName && resFileName === targetName) {
      score = 60;
    } else if (targetStem && resFileStem === targetStem) {
      score = 45;
    }

    if (score <= 0) {
      continue;
    }
    if (targetIsDef !== null) {
      score += Boolean(resource.isDef) === targetIsDef ? 5 : -10;
    }
    if (score > bestScore) {
      bestScore = score;
      bestResource = resource;
    }
  }
  return bestResource;
}

export function jumpToResourceTarget(target) {
  const resource = findResourceForJump(target);
  if (!resource) {
    showNotice(
      t("files.noticeJumpTargetNotFound", {
        name: target?.name || target?.resourcePath || "",
      })
    );
    return false;
  }

  if (studioState.activeFixedTab !== "resources" || isDynamicTabActive()) {
    callbacks.activateTab?.("resources", true, false);
  }
  artworkPersisted.pendingPreview = null;
  artworkPersisted.pendingResourcesScroll = null;

  if (artworkState.search.trim()) {
    artworkState.search = "";
  }
  if (
    (artworkState.fileStatusFilter === "generated" && !resource.generated)
    || (artworkState.fileStatusFilter === "ungenerated" && resource.generated)
  ) {
    artworkState.fileStatusFilter = "all";
  }

  syncTreeToResource(resource.id, { scroll: true });
  artworkState.selectedRowIds = new Set([resource.id]);
  artworkState.selectionAnchorId = resource.id;
  artworkState.currentId = resource.id;
  artworkState.filesVersion += 1;

  const scrollIntoPlace = () => {
    if (artworkState.selectedNodeId) {
      callbacks.scrollTreeNodeIntoView?.(artworkState.selectedNodeId);
    }
    callbacks.scrollResourceRowIntoView?.(resource.id, { block: "center" });
  };
  scrollIntoPlace();
  requestAnimationFrame(scrollIntoPlace);

  const targetFrame =
    Number.isInteger(target.frame) && target.frame >= 0 ? target.frame : null;
  if (targetFrame !== null) {
    pauseArtworkPlayback();
    artworkState.preview.desiredPlaying = false;
  }
  if (
    artworkState.preview.id === resource.id
    && !artworkState.preview.multiple
    && !artworkState.preview.loading
  ) {
    if (targetFrame !== null) {
      const clamped = Math.min(
        Math.max(0, targetFrame),
        Math.max(0, artworkState.preview.count - 1)
      );
      void loadArtworkPreviewFrame(clamped);
    }
  } else {
    void previewBridge.loadPreview?.(resource.id, { frame: targetFrame });
  }

  callbacks.scheduleViewStateSave?.();
  hideNotice();
  return true;
}

export function handleIncomingJumpTarget(target) {
  if (!target || typeof target !== "object") {
    return;
  }
  const nonce = typeof target.nonce === "string" ? target.nonce : "";
  if (nonce && nonce === lastHandledJumpNonce) {
    return;
  }
  if (nonce) {
    lastHandledJumpNonce = nonce;
  }
  pendingJumpTarget = target;
  if (artworkState.resources.size > 0 && !artworkState.reloading) {
    pendingJumpTarget = null;
    jumpToResourceTarget(target);
  }
}

export async function loadArtwork(preserveUi = false) {
  if (artworkState.reloading) {
    return;
  }
  artworkState.reloading = true;
  const previousNodeId = artworkState.selectedNodeId;
  const previousCurrentId = artworkState.currentId;
  const previousSelectedRowIds = new Set(artworkState.selectedRowIds);
  const previousAnchorId = artworkState.selectionAnchorId;
  const previousSearch = artworkState.search;
  const previousExpanded = new Set(artworkState.expanded);
  try {
    const data = await apiGet("bootstrap");
    if (data.language) {
      await setLang(data.language);
    }
    artworkState.data = data;
    studioState.source = data.source || "";
    if (typeof data.processingDirectory === "string") {
      studioState.processingDirectory = data.processingDirectory;
    }
    if (Array.isArray(data.processingProfiles)) {
      studioState.processingProfiles = data.processingProfiles;
      studioState.defaultProcessingName = String(data.defaultProcessingName || "");
      studioState.hasProcessingConfig = Boolean(data.hasProcessingConfig);
      studioState.planProcessingConfig = data.processingConfig || null;
    }
    studioState.loaded = true;
    if (typeof data.defaultSeed === "number") {
      artworkState.defaultSeed = data.defaultSeed;
    }
    if (typeof data.defaultRefineSeed === "number") {
      artworkState.defaultRefineSeed = data.defaultRefineSeed;
    }
    artworkState.schemes = Array.isArray(data.schemes) ? data.schemes : [];
    applyGenerationState(data.generation);
    studioState.mod = data.mod || studioState.mod;
    studioState.config = data.config || studioState.config;

    metadataRevision += 1;
    metadataQueue = [];
    metadataQueuedIds.clear();
    metadataLoading = false;

    artworkState.resources = new Map(
      (data.resources || []).map((resource) => {
        const path = String(resource.path || resource.name || "");
        return [
          resource.id,
          {
            ...resource,
            path,
            fileName: String(resource.fileName || path.split("/").pop() || path),
            metadataLoaded:
              typeof resource.width === "number"
              && typeof resource.height === "number"
              && typeof resource.frameCount === "number",
            metadataAvailable: Boolean(resource.metadataAvailable),
          },
        ];
      })
    );
    artworkState.duplicateResources = new Map(
      (data.duplicateResources || []).map((resource) => {
        const path = String(resource.path || resource.name || "");
        return [
          resource.id,
          {
            ...resource,
            duplicate: true,
            path,
            fileName: String(resource.fileName || path.split("/").pop() || path),
            conflictPath: String(resource.conflictPath || ""),
            conflictResourceId: String(resource.conflictResourceId || ""),
            diffLevel: String(resource.diffLevel || ""),
            metadataLoaded:
              typeof resource.width === "number"
              && typeof resource.height === "number"
              && typeof resource.frameCount === "number",
            metadataAvailable: Boolean(resource.metadataAvailable),
          },
        ];
      })
    );
    artworkState.selectedIds = new Set(
      (data.resources || [])
        .filter((resource) => resource.selected)
        .map((resource) => resource.id)
    );

    const groups = data.groups || [];
    const unclassifiedGroups = groups.filter((group) => group.virtualGroup);
    const configuredGroups = groups.filter((group) => !group.virtualGroup);
    const configuredRootFileIds = data.treeRoot?.fileIds || [];
    const configuredRootChildren = [];
    if (configuredGroups.length || configuredRootFileIds.length) {
      configuredRootChildren.push({
        id: "configured-root",
        name: data.treeRoot?.name || t("tree.rootFallback"),
        configuredRoot: true,
        groupIndex: -1,
        path: [],
        fileIds: configuredRootFileIds,
        children: configuredGroups,
      });
    }
    artworkState.tree = {
      id: "true-root",
      name: "",
      virtualRoot: true,
      children: [...configuredRootChildren, ...unclassifiedGroups],
    };
    indexTree([artworkState.tree]);
    artworkState.expanded = new Set(
      [...artworkState.nodes.values()]
        .filter((node) => node.depth <= 1)
        .map((node) => node.id)
    );

    const restored = !preserveUi ? artworkPersisted.pendingResources : null;
    if (restored) {
      artworkPersisted.pendingResources = null;
    }
    if (preserveUi) {
      if (artworkState.nodes.has(previousNodeId)) {
        artworkState.selectedNodeId = previousNodeId;
      }
      for (const id of previousExpanded) {
        if (artworkState.nodes.has(id)) {
          artworkState.expanded.add(id);
        }
      }
      artworkState.search = previousSearch;
      artworkState.currentId = getAnyResource(previousCurrentId)
        ? previousCurrentId
        : "";
    } else if (restored) {
      if (restored.hasExpanded) {
        artworkState.expanded = new Set(
          restored.expanded.filter((id) => artworkState.nodes.has(id))
        );
      }
      if (
        restored.selectedNodeId
        && artworkState.nodes.has(restored.selectedNodeId)
      ) {
        artworkState.selectedNodeId = restored.selectedNodeId;
      }
      if (
        restored.currentId
        && getAnyResource(restored.currentId)
      ) {
        artworkState.currentId = restored.currentId;
      }
    }

    if (
      !artworkState.selectedNodeId
      || !artworkState.nodes.has(artworkState.selectedNodeId)
    ) {
      const initial = firstResourceNode([artworkState.tree]);
      if (initial) {
        artworkState.selectedNodeId = initial.id;
        expandParents(initial.id);
        artworkState.currentId =
          artworkState.currentId || initial.fileIds?.[0] || "";
      }
    }

    const visible = filteredResources();
    const visibleIds = new Set(visible.map((resource) => resource.id));
    const sourceRowIds = preserveUi
      ? [...previousSelectedRowIds]
      : restored
        ? restored.selectedRowIds
        : [];
    const sourceCurrentId = preserveUi
      ? previousCurrentId
      : restored
        ? restored.currentId
        : artworkState.currentId;
    const sourceAnchorId = preserveUi
      ? previousAnchorId
      : restored
        ? restored.selectionAnchorId
        : "";
    const retainedRows = sourceRowIds.filter((id) => visibleIds.has(id));
    const previousCurrentVisible =
      Boolean(sourceCurrentId) && visibleIds.has(sourceCurrentId);
    if (!retainedRows.length && previousCurrentVisible) {
      retainedRows.push(sourceCurrentId);
    }
    if (!retainedRows.length && visible.length) {
      retainedRows.push(visible[0].id);
    }
    artworkState.selectedRowIds = new Set(retainedRows);
    artworkState.currentId = previousCurrentVisible
      ? sourceCurrentId
      : retainedRows[0] || visible[0]?.id || "";
    artworkState.selectionAnchorId = visibleIds.has(sourceAnchorId)
      ? sourceAnchorId
      : artworkState.currentId;

    artworkPersisted.resourcesHydrated = true;
    updateAllNodeCounts();
    artworkState.filesVersion += 1;

    const initialJumpTarget = pendingJumpTarget;
    pendingJumpTarget = null;
    const jumped = initialJumpTarget
      ? jumpToResourceTarget(initialJumpTarget)
      : false;
    if (!jumped) {
      if (restored) {
        if (studioState.activeFixedTab === "resources" && !isDynamicTabActive()) {
          requestAnimationFrame(() => {
            callbacks.restoreResourcesScroll?.({
              tree: restored.treeScrollTop,
              fileList: restored.fileListScrollTop,
            });
          });
        } else {
          artworkPersisted.pendingResourcesScroll = {
            tree: restored.treeScrollTop,
            fileList: restored.fileListScrollTop,
          };
        }
      }
      if (artworkState.currentId) {
        showRowSelectionPreview();
      } else {
        previewBridge.clearPreview?.();
      }
      callbacks.scheduleViewStateSave?.();
      if (!initialJumpTarget) {
        hideNotice();
      }
    }
  } catch (error) {
    handleApiError(error);
  } finally {
    artworkState.reloading = false;
    if (pendingJumpTarget && artworkState.resources.size > 0) {
      const queuedTarget = pendingJumpTarget;
      pendingJumpTarget = null;
      jumpToResourceTarget(queuedTarget);
    }
  }
}

export function normalizeStoredPreviewMode(mode) {
  return VALID_PREVIEW_MODES.has(mode) ? mode : "ai";
}

export function clampPan(value) {
  return clamp01(value);
}

function nodeFolderPathSegments(nodeId) {
  const parts = [];
  let cursor = nodeId;
  while (cursor) {
    const node = artworkState.nodes.get(cursor);
    if (!node || node.virtualRoot || node.configuredRoot || node.virtualGroup || node.id === "root") {
      break;
    }
    parts.unshift(node.name || "");
    cursor = artworkState.parents.get(cursor);
  }
  return parts;
}

export function applyProcessingProfilesPayload(data) {
  if (!data || typeof data !== "object") return;
  if (typeof data.directory === "string") {
    studioState.processingDirectory = data.directory;
  }
  const profiles = Array.isArray(data.profiles) ? data.profiles : [];
  studioState.processingProfiles = profiles;
  const defaultProfile =
    profiles.find((p) => p && p.isDefault)
    || (data.defaultName ? profiles.find((p) => p && p.name === data.defaultName) : null)
    || null;
  studioState.defaultProcessingName = defaultProfile ? defaultProfile.name : "";
  studioState.hasProcessingConfig = Boolean(defaultProfile);
  studioState.planProcessingConfig = defaultProfile
    ? {
        quantization: JSON.parse(JSON.stringify(defaultProfile.quantization || {})),
        denoise: JSON.parse(JSON.stringify(defaultProfile.denoise || {})),
      }
    : null;

  const folderMap = new Map();
  const resourceMap = new Map();
  for (const profile of profiles) {
    const cfg = {
      quantization: profile.quantization || { mode: "none", bits: 8 },
      denoise: profile.denoise || { enabled: false, radius: 2, spatialSigma: 1.8, colorSigma: 18.0 },
    };
    for (const segs of profile.folders || []) {
      if (Array.isArray(segs) && segs.length > 0) {
        folderMap.set(JSON.stringify(segs), { name: profile.name, config: cfg });
      }
    }
    for (const resId of profile.resourceIds || []) {
      if (resId) {
        resourceMap.set(resId, { name: profile.name, config: cfg });
      }
    }
  }

  for (const node of artworkState.nodes.values()) {
    if (node.virtualRoot || node.configuredRoot || node.virtualGroup || node.id === "root") {
      continue;
    }
    const key = JSON.stringify(nodeFolderPathSegments(node.id));
    const hit = folderMap.get(key);
    if (hit) {
      node.processingProfile = hit.name;
      node.processing = JSON.parse(JSON.stringify(hit.config));
    } else {
      delete node.processingProfile;
      delete node.processing;
    }
  }

  for (const res of artworkState.resources.values()) {
    const hit = resourceMap.get(res.id);
    if (hit) {
      res.processingProfile = hit.name;
      res.processing = JSON.parse(JSON.stringify(hit.config));
    } else {
      delete res.processingProfile;
      delete res.processing;
    }
  }

  artworkState.treeVersion += 1;
  artworkState.filesVersion += 1;
}

export async function refreshProcessingProfiles() {
  const data = await apiGet("processing");
  applyProcessingProfilesPayload(data);
  return data;
}

export async function createProcessingProfile(payload) {
  const data = await apiJson("POST", "processing", payload);
  applyProcessingProfilesPayload(data);
  return data;
}

export async function saveProcessingProfile(payload) {
  const data = await apiJson("PUT", "processing", payload);
  applyProcessingProfilesPayload(data);
  return data;
}

export async function deleteProcessingProfile(name) {
  const data = await apiJson("DELETE", "processing", { name });
  applyProcessingProfilesPayload(data);
  return data;
}

export function resolveInheritedProcessingForNode(nodeId, includeSelf = false) {
  let cursor = includeSelf ? nodeId : artworkState.parents.get(nodeId);
  while (cursor) {
    const node = artworkState.nodes.get(cursor);
    if (node && !node.virtualRoot && !node.configuredRoot && node.processing) {
      return {
        processing: node.processing,
        profileName: node.processingProfile || "",
        sourceKind: "folder",
        sourceName: node.name || "",
      };
    }
    cursor = artworkState.parents.get(cursor);
  }
  if (studioState.hasProcessingConfig && studioState.planProcessingConfig) {
    return {
      processing: studioState.planProcessingConfig,
      profileName: studioState.defaultProcessingName || "processing",
      sourceKind: "plan",
      sourceName: studioState.defaultProcessingName || "processing",
    };
  }
  return {
    processing: null,
    profileName: "",
    sourceKind: "default",
    sourceName: "",
  };
}

export function resolveInheritedProcessingForResource(resourceId) {
  const folderId = artworkState.resourceNodeIds.get(resourceId) || "";
  if (folderId) {
    return resolveInheritedProcessingForNode(folderId, true);
  }
  if (studioState.hasProcessingConfig && studioState.planProcessingConfig) {
    return {
      processing: studioState.planProcessingConfig,
      profileName: studioState.defaultProcessingName || "processing",
      sourceKind: "plan",
      sourceName: studioState.defaultProcessingName || "processing",
    };
  }
  return {
    processing: null,
    profileName: "",
    sourceKind: "default",
    sourceName: "",
  };
}

export function openProcessingModalForNode(node) {
  if (!node || node.virtualRoot || node.configuredRoot || node.id === "root") {
    studioState.processingTarget = {
      kind: "plan",
      label: studioState.defaultProcessingName || "processing",
    };
    return;
  }
  if (node.virtualGroup) {
    return;
  }
  const inherited = resolveInheritedProcessingForNode(node.id, false);
  studioState.processingTarget = {
    kind: "folder",
    nodeId: node.id,
    name: node.name || "",
    groupIndex: Number(node.groupIndex),
    path: Array.isArray(node.path) ? [...node.path] : [],
    currentProfileName: node.processingProfile || "",
    currentProcessing: node.processing ? JSON.parse(JSON.stringify(node.processing)) : null,
    inheritedProcessing: inherited.processing ? JSON.parse(JSON.stringify(inherited.processing)) : null,
    inheritedProfileName: inherited.profileName || "",
    inheritedSourceKind: inherited.sourceKind,
    inheritedSourceName: inherited.sourceName,
  };
}

export function openProcessingModalForResources(resources) {
  const list = (Array.isArray(resources) ? resources : [resources])
    .filter((item) => item && !item.duplicate && item.id);
  if (list.length === 0) {
    const selectedNode = artworkState.nodes.get(artworkState.selectedNodeId) || artworkState.tree;
    openProcessingModalForNode(selectedNode);
    return;
  }
  const first = list[0];
  const firstProfile = first.processingProfile || "";
  const mixed = list.some((item) => (item.processingProfile || "") !== firstProfile);
  const inherited = resolveInheritedProcessingForResource(first.id);
  studioState.processingTarget = {
    kind: "resources",
    ids: list.map((item) => item.id),
    label: list.length === 1 ? (first.fileName || first.name || first.path) : "",
    count: list.length,
    mixed,
    currentProfileName: mixed ? "" : firstProfile,
    currentProcessing: !mixed && first.processing ? JSON.parse(JSON.stringify(first.processing)) : null,
    inheritedProcessing: inherited.processing ? JSON.parse(JSON.stringify(inherited.processing)) : null,
    inheritedProfileName: inherited.profileName || "",
    inheritedSourceKind: inherited.sourceKind,
    inheritedSourceName: inherited.sourceName,
  };
}

export async function assignProcessingProfileForTarget(
  target,
  { profileName = "", clear = false, processing = null, updateProfile = false }
) {
  if (!target) return null;
  if (target.kind === "folder") {
    const body = {
      groupIndex: target.groupIndex,
      path: target.path,
      profileName: clear ? "" : profileName,
      clear: Boolean(clear || !profileName),
    };
    if (!clear && processing) {
      body.processing = processing;
      body.updateProfile = Boolean(updateProfile);
    }
    const data = await apiJson("PUT", "resource-tree/processings", body);
    applyProcessingProfilesPayload(data);
    return data;
  }
  if (target.kind === "resources") {
    const body = {
      ids: target.ids,
      profileName: clear ? "" : profileName,
      clear: Boolean(clear || !profileName),
    };
    if (!clear && processing) {
      body.processing = processing;
      body.updateProfile = Boolean(updateProfile);
    }
    const data = await apiJson("PUT", "resource-tree/processings", body);
    applyProcessingProfilesPayload(data);
    return data;
  }
  return null;
}
