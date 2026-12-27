<script setup>
import { computed, onBeforeUnmount, onMounted, ref } from "vue";
import { i18nReady, onChange as onI18nChange, t } from "./lib/i18n.js";
import {
  clearJumpHashFromLocation,
  parseJumpTargetFromHash,
} from "./lib/format.js";
import {
  LAYOUT_STORAGE_KEY,
  mergeColumnWeights,
  nonNegativeFinite,
  positiveFinite,
  readStoredJson,
  VALID_FILE_STATUS_FILTERS,
  VALID_MAPPING_PREVIEW_HD_MODES,
  VALID_MAPPING_PREVIEW_MODES,
  VALID_PREVIEW_MODES,
  viewStateStorageKey,
  writeStoredJson,
} from "./lib/persistence.js";
import {
  refreshGenerationState,
  setGenerationFinishedHandler,
  showTemporaryNotice,
  studioState,
  syncGenerationPolling,
} from "./stores/studioStore.js";
import {
  activateDynamicTab,
  adoptExternalHistoryEntry,
  canGoBackInApp,
  goBackInApp,
  handleBrowserHashChange,
  handleBrowserPopState,
  handleShellKeydown,
  initShellTabs,
  isDynamicTabActive,
  normalizeHistoryMode,
  notifyFixedTabActivated,
  resolveInitialTab,
  shellTabsState,
} from "./stores/shellTabsStore.js";
import {
  artReplacePersisted,
  artReplaceState,
  configureArtReplaceCallbacks,
  jumpToMappingForResource,
  loadMappingData,
  loadMappings,
  renderMappingPreview,
} from "./stores/artReplaceStore.js";
import {
  artworkPersisted,
  artworkState,
  configureArtworkCallbacks,
  handleIncomingJumpTarget,
  loadArtwork,
  pauseArtworkPlayback,
  refreshArtworkPreviewLayout,
  setMultiPreviewZoom,
  setPreviewZoom,
} from "./stores/artworkStore.js";
import { animationChangesState } from "./stores/animationChangesStore.js";
import { dialogs } from "./stores/dialogsStore.js";

import AppHeader from "./components/shell/AppHeader.vue";
import DynamicEditorHost from "./components/shell/DynamicEditorHost.vue";
import DirtyCloseModal from "./components/shell/DirtyCloseModal.vue";
import ProcessingConfigModal from "./components/shell/ProcessingConfigModal.vue";
import ArtworkWorkspace from "./components/artwork/ArtworkWorkspace.vue";
import AnimationChangesModal from "./components/artwork/AnimationChangesModal.vue";
import ArtReplaceWorkspace from "./components/art-replace/ArtReplaceWorkspace.vue";
import PostProcessWorkspace from "./components/processing/PostProcessWorkspace.vue";
import NoticeBar from "./components/common/NoticeBar.vue";
import DialogHost from "./components/common/DialogHost.vue";

const artworkWorkspaceRef = ref(null);
const artReplaceWorkspaceRef = ref(null);
const postProcessWorkspaceRef = ref(null);

const isDynamic = computed(() => isDynamicTabActive());
const showResourcesTab = computed(
  () => !isDynamic.value && studioState.activeFixedTab === "resources"
);
const showMappingTab = computed(
  () => !isDynamic.value && studioState.activeFixedTab === "mapping"
);
const showProcessingTab = computed(
  () => !isDynamic.value && studioState.activeFixedTab === "processing"
);

let layoutSaveTimer = null;
let viewStateSaveTimer = null;
let unsubscribeI18n = null;

function savePersistedLayout() {
  clearTimeout(layoutSaveTimer);
  layoutSaveTimer = null;
  const interval = Number(artworkState.preview.frameInterval);
  const processingLayout = postProcessWorkspaceRef.value?.getLayoutState?.();
  writeStoredJson(LAYOUT_STORAGE_KEY, {
    resourcesTreeWidth: positiveFinite(artworkState.layout.treeWidth),
    resourcesPreviewWidth: positiveFinite(artworkState.layout.previewWidth),
    resourcesPropertiesHeight: positiveFinite(artworkState.layout.propertiesHeight),
    mappingLeftWidth: positiveFinite(artReplaceState.layout.leftWidth),
    mappingRightWidth: positiveFinite(artReplaceState.layout.rightWidth),
    processingLeftWidth: positiveFinite(processingLayout?.leftWidth),
    processingRightWidth: positiveFinite(processingLayout?.rightWidth),
    treeColumns: { ...artworkState.treeColumns.weights },
    fileColumns: { ...artworkState.fileColumns.weights },
    duplicateFileColumns: { ...artworkState.duplicateFileColumns.weights },
    mappingColumns: { ...artReplaceState.columns.weights },
    previewMode: artworkPersisted.preferredPreviewMode,
    previewSplitPercent: artworkState.preview.splitPercent,
    multiPreviewZoom: artworkState.preview.multiZoom,
    frameInterval: Number.isFinite(interval)
      ? Math.min(2000, Math.max(20, Math.round(interval)))
      : 120,
    mappingPreviewMode: artReplacePersisted.preferredMappingPreviewMode,
    mappingPreviewHdMode: artReplacePersisted.preferredMappingPreviewHdMode,
    mappingPreviewSplitPercent: artReplacePersisted.mappingPreviewSplitPercent,
  });
}

function scheduleLayoutSave() {
  clearTimeout(layoutSaveTimer);
  layoutSaveTimer = setTimeout(savePersistedLayout, 150);
}

function loadPersistedLayout() {
  const saved = readStoredJson(LAYOUT_STORAGE_KEY);
  if (!saved) return;
  const treeWidth = positiveFinite(saved.resourcesTreeWidth);
  const previewWidth = positiveFinite(saved.resourcesPreviewWidth);
  if (treeWidth !== null && previewWidth !== null) {
    artworkState.layout.treeWidth = treeWidth;
    artworkState.layout.previewWidth = previewWidth;
  }
  const propertiesHeight = positiveFinite(saved.resourcesPropertiesHeight);
  if (propertiesHeight !== null) {
    artworkState.layout.propertiesHeight = propertiesHeight;
  }
  const leftWidth = positiveFinite(saved.mappingLeftWidth);
  const rightWidth = positiveFinite(saved.mappingRightWidth);
  if (leftWidth !== null && rightWidth !== null) {
    artReplaceState.layout.leftWidth = leftWidth;
    artReplaceState.layout.rightWidth = rightWidth;
  }
  postProcessWorkspaceRef.value?.applyLayoutState?.({
    leftWidth: positiveFinite(saved.processingLeftWidth),
    rightWidth: positiveFinite(saved.processingRightWidth),
  });
  mergeColumnWeights(artworkState.treeColumns.weights, saved.treeColumns);
  mergeColumnWeights(artworkState.fileColumns.weights, saved.fileColumns);
  mergeColumnWeights(
    artworkState.duplicateFileColumns.weights,
    saved.duplicateFileColumns
  );
  mergeColumnWeights(artReplaceState.columns.weights, saved.mappingColumns);
  if (VALID_PREVIEW_MODES.has(saved.previewMode)) {
    artworkPersisted.preferredPreviewMode = saved.previewMode;
    artworkState.preview.mode = saved.previewMode;
  }
  const split = nonNegativeFinite(saved.previewSplitPercent);
  if (split !== null) {
    artworkState.preview.splitPercent = Math.min(100, split);
  }
  const multiZoom = positiveFinite(saved.multiPreviewZoom);
  if (multiZoom !== null) {
    setMultiPreviewZoom(multiZoom);
  }
  const interval = positiveFinite(saved.frameInterval);
  if (interval !== null) {
    artworkState.preview.frameInterval = Math.min(
      2000,
      Math.max(20, Math.round(interval))
    );
  }
  if (VALID_MAPPING_PREVIEW_MODES.has(saved.mappingPreviewMode)) {
    artReplacePersisted.preferredMappingPreviewMode = saved.mappingPreviewMode;
    artReplaceState.mappingPreviewMode = saved.mappingPreviewMode;
  }
  if (VALID_MAPPING_PREVIEW_HD_MODES.has(saved.mappingPreviewHdMode)) {
    artReplacePersisted.preferredMappingPreviewHdMode =
      saved.mappingPreviewHdMode;
    artReplaceState.mappingPreviewHdMode = saved.mappingPreviewHdMode;
  }
  const savedMappingSplit = Number(saved.mappingPreviewSplitPercent);
  if (Number.isFinite(savedMappingSplit)) {
    artReplacePersisted.mappingPreviewSplitPercent = Math.min(
      100,
      Math.max(0, Math.round(savedMappingSplit))
    );
  }
}

function savePersistedViewState() {
  clearTimeout(viewStateSaveTimer);
  viewStateSaveTimer = null;
  const key = viewStateStorageKey(studioState.mod, studioState.config);
  const existing = readStoredJson(key) || {};
  const scroll = {
    ...(existing.scroll && typeof existing.scroll === "object"
      ? existing.scroll
      : {}),
  };
  if (showResourcesTab.value && artworkWorkspaceRef.value) {
    const pos = artworkWorkspaceRef.value.getScrollPositions();
    scroll.tree = pos.tree;
    scroll.fileList = pos.fileList;
  }
  const next = { ...existing, scroll };
  if (artworkPersisted.resourcesHydrated) {
    next.selectedNodeId = artworkState.selectedNodeId || "";
    next.hasExpanded = true;
    next.expanded = [...artworkState.expanded];
    next.treeSearch = artworkState.treeSearch || "";
    next.search = artworkState.search || "";
    next.fileStatusFilter = artworkState.fileStatusFilter || "all";
    next.currentId = artworkState.currentId || "";
    next.selectedRowIds = [...artworkState.selectedRowIds];
    next.selectionAnchorId = artworkState.selectionAnchorId || "";
    next.preview = {
      id: artworkState.preview.id || "",
      frame: Math.max(0, Math.trunc(Number(artworkState.preview.frame) || 0)),
      zoom: artworkState.preview.zoom,
      zoomManual: Boolean(artworkState.preview.zoomManual),
      panX: Number.isFinite(artworkState.preview.panX)
        ? artworkState.preview.panX
        : 0.5,
      panY: Number.isFinite(artworkState.preview.panY)
        ? artworkState.preview.panY
        : 0.5,
    };
  }
  if (artReplacePersisted.mappingsHydrated) {
    next.selectedMappingName = artReplaceState.selectedMappingName || "";
    next.mappingSchemeSearch = artReplaceState.schemeSearch || "";
    next.mappingSearch = artReplaceState.mappingSearch || "";
    next.selectedPairByMapping = {
      ...artReplacePersisted.selectedPairByMapping,
    };
  }
  if (artReplacePersisted.mappingDataHydrated) {
    next.selectedPairKey = artReplaceState.selectedPairKey || "";
    if (artReplaceState.mappingLoadedName && artReplaceState.selectedPairKey) {
      artReplacePersisted.selectedPairByMapping[
        artReplaceState.mappingLoadedName
      ] = artReplaceState.selectedPairKey;
      next.selectedPairByMapping = {
        ...artReplacePersisted.selectedPairByMapping,
      };
    }
    next.mappingPreview = {
      mappingName: artReplaceState.mappingLoadedName || "",
      pairKey:
        artReplaceState.mappingPreviewPairKey
        || artReplaceState.selectedPairKey
        || "",
      zoom: artReplaceState.mappingPreviewZoom,
      zoomManual: Boolean(artReplaceState.mappingPreviewZoomManual),
      panVersion: 2,
      panX: Number.isFinite(artReplaceState.mappingPreviewPanX)
        ? artReplaceState.mappingPreviewPanX
        : 0.5,
      panY: Number.isFinite(artReplaceState.mappingPreviewPanY)
        ? artReplaceState.mappingPreviewPanY
        : 0.5,
    };
  }
  const processingState = postProcessWorkspaceRef.value?.getViewState?.();
  if (processingState) {
    next.processing = processingState;
  }
  writeStoredJson(key, next);
}

function scheduleViewStateSave() {
  clearTimeout(viewStateSaveTimer);
  viewStateSaveTimer = setTimeout(savePersistedViewState, 120);
}

function loadPersistedViewState() {
  const saved = readStoredJson(
    viewStateStorageKey(studioState.mod, studioState.config)
  );
  if (!saved) return;

  if (
    saved.selectedPairByMapping
    && typeof saved.selectedPairByMapping === "object"
  ) {
    artReplacePersisted.selectedPairByMapping = {
      ...saved.selectedPairByMapping,
    };
  }

  artworkState.treeSearch =
    typeof saved.treeSearch === "string" ? saved.treeSearch : "";
  artworkState.search = typeof saved.search === "string" ? saved.search : "";
  artworkState.fileStatusFilter = VALID_FILE_STATUS_FILTERS.has(
    saved.fileStatusFilter
  )
    ? saved.fileStatusFilter
    : "all";

  artworkPersisted.pendingResources = {
    selectedNodeId:
      typeof saved.selectedNodeId === "string" ? saved.selectedNodeId : "",
    hasExpanded: Boolean(saved.hasExpanded),
    expanded: Array.isArray(saved.expanded)
      ? saved.expanded.filter((id) => typeof id === "string")
      : [],
    currentId: typeof saved.currentId === "string" ? saved.currentId : "",
    selectedRowIds: Array.isArray(saved.selectedRowIds)
      ? saved.selectedRowIds.filter((id) => typeof id === "string")
      : [],
    selectionAnchorId:
      typeof saved.selectionAnchorId === "string" ? saved.selectionAnchorId : "",
    treeScrollTop: nonNegativeFinite(saved.scroll?.tree),
    fileListScrollTop: nonNegativeFinite(saved.scroll?.fileList),
  };

  if (saved.preview && typeof saved.preview === "object" && saved.preview.id) {
    artworkPersisted.pendingPreview = {
      id: String(saved.preview.id),
      frame: Math.max(0, Math.trunc(Number(saved.preview.frame) || 0)),
      zoom: positiveFinite(saved.preview.zoom),
      zoomManual: Boolean(saved.preview.zoomManual),
      panX: nonNegativeFinite(saved.preview.panX),
      panY: nonNegativeFinite(saved.preview.panY),
    };
  }

  artReplaceState.schemeSearch =
    typeof saved.mappingSchemeSearch === "string"
      ? saved.mappingSchemeSearch
      : "";
  artReplaceState.mappingSearch =
    typeof saved.mappingSearch === "string" ? saved.mappingSearch : "";
  if (
    typeof saved.selectedMappingName === "string"
    && saved.selectedMappingName
  ) {
    artReplaceState.selectedMappingName = saved.selectedMappingName;
  }
  if (typeof saved.selectedPairKey === "string" && saved.selectedPairKey) {
    artReplaceState.selectedPairKey = saved.selectedPairKey;
  }
  if (saved.mappingPreview && typeof saved.mappingPreview === "object") {
    artReplacePersisted.pendingMapping = {
      selectedMappingName: saved.selectedMappingName || "",
      mappingName: String(saved.mappingPreview.mappingName || ""),
      pairKey: String(saved.mappingPreview.pairKey || ""),
      zoom: positiveFinite(saved.mappingPreview.zoom),
      zoomManual: Boolean(saved.mappingPreview.zoomManual),
      panVersion: Number(saved.mappingPreview.panVersion || 0),
      panX: nonNegativeFinite(saved.mappingPreview.panX),
      panY: nonNegativeFinite(saved.mappingPreview.panY),
    };
  }
  if (saved.processing && typeof saved.processing === "object") {
    postProcessWorkspaceRef.value?.applyViewState?.(saved.processing);
  }
}

function activateTab(tab, historyModeOrUpdateHash = "push", autoLoadMapping = true) {
  const nextTab =
    tab === "mapping"
      ? "mapping"
      : tab === "processing"
        ? "processing"
        : "resources";
  const historyMode = normalizeHistoryMode(historyModeOrUpdateHash, "push");
  studioState.activeFixedTab = nextTab;
  notifyFixedTabActivated(nextTab, { historyMode });

  if (nextTab === "mapping") {
    pauseArtworkPlayback();
    requestAnimationFrame(() => {
      if (autoLoadMapping) {
        if (studioState.mappingTabNeedsRefresh) {
          studioState.mappingTabNeedsRefresh = false;
          void loadMappings({ loadCurrent: true, force: true });
        } else if (!artReplaceState.mappings.length) {
          void loadMappings({ loadCurrent: true });
        } else if (
          artReplaceState.selectedMappingName
          && artReplaceState.mappingLoadedName !== artReplaceState.selectedMappingName
        ) {
          void loadMappingData(artReplaceState.selectedMappingName, true);
        } else {
          void renderMappingPreview();
        }
      }
    });
  } else if (nextTab === "processing") {
    pauseArtworkPlayback();
    requestAnimationFrame(() => {
      void postProcessWorkspaceRef.value?.refreshPlanProcessing?.();
    });
  } else {
    requestAnimationFrame(() => {
      artworkWorkspaceRef.value?.syncScrollbars?.();
      artworkWorkspaceRef.value?.applySavedWidths?.();
      if (artworkPersisted.pendingResourcesScroll) {
        const pending = artworkPersisted.pendingResourcesScroll;
        artworkPersisted.pendingResourcesScroll = null;
        artworkWorkspaceRef.value?.restoreScrollPositions?.(pending);
      }
      refreshArtworkPreviewLayout();
    });
  }
}

const NON_TEXT_INPUT_TYPES = new Set([
  "button",
  "checkbox",
  "color",
  "file",
  "hidden",
  "image",
  "radio",
  "range",
  "reset",
  "submit",
]);

const OPEN_MODAL_SELECTOR =
  '[aria-modal="true"]:not([hidden]), [role="dialog"]:not([hidden]), dialog[open], .modal-backdrop:not([hidden])';

function isEditableElement(el) {
  if (!el || typeof el !== "object") return false;
  const tag = String(el.tagName || "").toUpperCase();
  if (tag === "TEXTAREA" || tag === "SELECT") {
    return true;
  }
  if (tag === "INPUT") {
    const type = String(el.type || "text").toLowerCase();
    return !NON_TEXT_INPUT_TYPES.has(type);
  }
  return Boolean(el.isContentEditable);
}

function hasVisibleModal(root) {
  if (!root || typeof root.querySelectorAll !== "function") return false;
  for (const el of root.querySelectorAll(OPEN_MODAL_SELECTOR)) {
    const style = window.getComputedStyle(el);
    if (style.display !== "none" && style.visibility !== "hidden") {
      return true;
    }
  }
  return false;
}

function isAnyModalOpen() {
  if (
    shellTabsState.pendingClose
    || animationChangesState.open
    || dialogs.state.open
    || Boolean(studioState.processingTarget)
    || Boolean(artworkState.moveResourcesDialog?.open)
  ) {
    return true;
  }
  if (hasVisibleModal(document)) {
    return true;
  }
  if (isDynamicTabActive()) {
    const activeTab = shellTabsState.dynamicTabs.find(
      (tab) => tab.id === shellTabsState.activeTabId
    );
    const shadow = activeTab?.paneEl?.shadowRoot;
    if (hasVisibleModal(shadow)) {
      return true;
    }
  }
  return false;
}

function onWindowKeyDown(event) {
  if (
    event.key !== "Backspace"
    || event.defaultPrevented
    || event.repeat
    || event.ctrlKey
    || event.altKey
    || event.metaKey
    || event.shiftKey
  ) {
    return;
  }
  if (!canGoBackInApp()) {
    return;
  }
  const path = typeof event.composedPath === "function"
    ? event.composedPath()
    : [event.target];
  for (const node of path) {
    if (isEditableElement(node)) {
      return;
    }
  }
  if (isEditableElement(document.activeElement) || isAnyModalOpen()) {
    return;
  }
  if (
    !isDynamicTabActive()
    && studioState.activeFixedTab === "resources"
    && (artworkState.featherEditor?.editing || artworkState.refineEditor?.editing)
  ) {
    return;
  }
  if (isDynamicTabActive()) {
    const activeTab = shellTabsState.dynamicTabs.find(
      (tab) => tab.id === shellTabsState.activeTabId
    );
    if (activeTab?.kind === "cutout-boundary") {
      return;
    }
  }
  event.preventDefault();
  goBackInApp();
}

function onGlobalKeyDown(event) {
  handleShellKeydown(event);
  if (isDynamicTabActive()) return;
  if ((event.ctrlKey || event.metaKey) && event.key.toLowerCase() === "f") {
    if (animationChangesState.open) return;
    event.preventDefault();
    const selector =
      studioState.activeFixedTab === "mapping"
        ? "#mapping-search"
        : studioState.activeFixedTab === "processing"
          ? "#processing-asset-search"
          : "#search";
    const input = document.querySelector(selector);
    input?.focus();
    input?.select?.();
  }
}

function onWindowMessage(event) {
  if (event.origin !== window.location.origin) return;
  const message = event.data;
  if (
    message
    && typeof message === "object"
    && message.type === "vcmi-highres-main-jump"
    && message.target
  ) {
    handleIncomingJumpTarget(message.target);
  }
}

function handleJumpHashNavigation() {
  const jumpTarget = parseJumpTargetFromHash(window.location.hash);
  if (!jumpTarget) {
    return false;
  }
  adoptExternalHistoryEntry();
  clearJumpHashFromLocation();
  activateTab("resources", "replace", false);
  handleIncomingJumpTarget(jumpTarget);
  return true;
}

function onPopState(event) {
  if (handleJumpHashNavigation()) {
    return;
  }
  handleBrowserPopState(event);
}

function onHashChange() {
  if (handleJumpHashNavigation()) {
    return;
  }
  handleBrowserHashChange();
}

function onWindowResize() {
  artworkWorkspaceRef.value?.syncScrollbars?.();
  if (studioState.activeFixedTab === "resources") {
    artworkWorkspaceRef.value?.applySavedWidths?.();
  }
}

function onWindowFocusOrVisible() {
  if (document.visibilityState && document.visibilityState !== "visible") {
    return;
  }
  void loadMappings();
  if (studioState.generation.running) {
    void refreshGenerationState();
  }
}

function flushPersistedState() {
  savePersistedLayout();
  savePersistedViewState();
}

onMounted(async () => {
  loadPersistedLayout();
  loadPersistedViewState();
  setPreviewZoom(artworkState.preview.zoom || 100);

  setGenerationFinishedHandler(() => loadArtwork(true));

  configureArtworkCallbacks({
    scheduleLayoutSave,
    scheduleViewStateSave,
    activateTab,
    scrollTreeNodeIntoView: (id) =>
      artworkWorkspaceRef.value?.scrollTreeNodeIntoView?.(id),
    scrollResourceRowIntoView: (id, opts) =>
      artworkWorkspaceRef.value?.scrollResourceRowIntoView?.(id, opts),
    restoreResourcesScroll: (pos) =>
      artworkWorkspaceRef.value?.restoreScrollPositions?.(pos),
    jumpToMappingForResource: (mappingName, resource) => {
      const preferredFrame =
        !artworkState.preview.multiple
        && artworkState.preview.id === resource.id
        && Number.isInteger(artworkState.preview.frame)
        && artworkState.preview.frame >= 0
          ? artworkState.preview.frame
          : null;
      return jumpToMappingForResource(mappingName, resource, {
        preferredFrame,
        activateMappingTab: () => activateTab("mapping", true, false),
        scrollPair: (pairKey) => {
          artReplaceWorkspaceRef.value?.scrollPairIntoView?.(pairKey, "center");
        },
      });
    },
  });

  configureArtReplaceCallbacks({
    scheduleLayoutSave,
    scheduleViewStateSave,
    onJumpToResource: (target) => handleIncomingJumpTarget(target),
  });

  const restoredSession = initShellTabs({
    getMod: () => studioState.mod || "data",
    getConfig: () => studioState.config || "Real-ESRGAN",
    onActivateFixed: (tabName, opts = {}) =>
      activateTab(tabName, opts.historyMode ?? "push"),
    onDeactivateFixed: (tabName) => {
      if (tabName === "resources") {
        pauseArtworkPlayback();
      }
    },
    onJumpToResource: (target) => handleIncomingJumpTarget(target),
    onMappingDataChanged: () => {
      studioState.mappingTabNeedsRefresh = true;
      if (!isDynamicTabActive() && studioState.activeFixedTab === "mapping") {
        studioState.mappingTabNeedsRefresh = false;
        void loadMappings({ loadCurrent: true, force: true });
      }
    },
    onNotify: (message) => showTemporaryNotice(message),
  });

  const initialJump = parseJumpTargetFromHash(window.location.hash);

  unsubscribeI18n = onI18nChange(() => {
    void renderMappingPreview();
  });

  document.addEventListener("keydown", onGlobalKeyDown);
  window.addEventListener("keydown", onWindowKeyDown);
  window.addEventListener("message", onWindowMessage);
  window.addEventListener("popstate", onPopState);
  window.addEventListener("hashchange", onHashChange);
  window.addEventListener("resize", onWindowResize);
  window.addEventListener("focus", onWindowFocusOrVisible);
  document.addEventListener("visibilitychange", onWindowFocusOrVisible);
  window.addEventListener("pagehide", flushPersistedState);
  window.addEventListener("beforeunload", flushPersistedState);

  if (initialJump) {
    clearJumpHashFromLocation();
    activateTab("resources", "replace");
    handleIncomingJumpTarget(initialJump);
  } else {
    const initialTab = resolveInitialTab(restoredSession);
    if (initialTab.kind === "dynamic") {
      if (restoredSession?.activeFixedTab) {
        studioState.activeFixedTab = restoredSession.activeFixedTab;
      }
      activateDynamicTab(initialTab.tabId, { historyMode: "replace" });
    } else {
      activateTab(initialTab.tabId, "replace");
    }
  }

  try {
    await i18nReady;
  } catch {
    // Fall back to default keys if locale preload fails.
  }
  if (isDynamicTabActive() || studioState.activeFixedTab !== "mapping") {
    void loadMappings();
  }
  void loadArtwork();
  syncGenerationPolling();
});

onBeforeUnmount(() => {
  unsubscribeI18n?.();
  document.removeEventListener("keydown", onGlobalKeyDown);
  window.removeEventListener("keydown", onWindowKeyDown);
  window.removeEventListener("message", onWindowMessage);
  window.removeEventListener("popstate", onPopState);
  window.removeEventListener("hashchange", onHashChange);
  window.removeEventListener("resize", onWindowResize);
  window.removeEventListener("focus", onWindowFocusOrVisible);
  document.removeEventListener("visibilitychange", onWindowFocusOrVisible);
  window.removeEventListener("pagehide", flushPersistedState);
  window.removeEventListener("beforeunload", flushPersistedState);
});
</script>

<template>
  <AppHeader />

  <section
    v-show="showResourcesTab"
    id="resources-tab"
    class="tab-view"
    role="tabpanel"
    :aria-label="t('app.tabResources')"
  >
    <ArtworkWorkspace
      ref="artworkWorkspaceRef"
      @layout-save="scheduleLayoutSave"
      @view-state-save="scheduleViewStateSave"
    />
  </section>

  <section
    v-show="showMappingTab"
    id="mapping-tab"
    class="tab-view"
    role="tabpanel"
    :aria-label="t('app.tabMapping')"
  >
    <ArtReplaceWorkspace
      ref="artReplaceWorkspaceRef"
      @layout-save="scheduleLayoutSave"
    />
  </section>

  <section
    v-show="showProcessingTab"
    id="processing-tab"
    class="tab-view"
    role="tabpanel"
    :aria-label="t('app.tabProcessing')"
  >
    <PostProcessWorkspace
      ref="postProcessWorkspaceRef"
      @layout-save="scheduleLayoutSave"
      @view-state-save="scheduleViewStateSave"
      @jump-to-resource="handleIncomingJumpTarget"
    />
  </section>

  <DynamicEditorHost />
  <NoticeBar />
  <DirtyCloseModal />
  <ProcessingConfigModal />
  <AnimationChangesModal />
  <DialogHost />
</template>
