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
  handleShellKeydown,
  initShellTabs,
  isDynamicTabActive,
  notifyFixedTabActivated,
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
  setPreviewZoom,
} from "./stores/artworkStore.js";
import { animationChangesState } from "./stores/animationChangesStore.js";

import AppHeader from "./components/shell/AppHeader.vue";
import DynamicEditorHost from "./components/shell/DynamicEditorHost.vue";
import DirtyCloseModal from "./components/shell/DirtyCloseModal.vue";
import ArtworkWorkspace from "./components/artwork/ArtworkWorkspace.vue";
import AnimationChangesModal from "./components/artwork/AnimationChangesModal.vue";
import ArtReplaceWorkspace from "./components/art-replace/ArtReplaceWorkspace.vue";
import NoticeBar from "./components/common/NoticeBar.vue";
import DialogHost from "./components/common/DialogHost.vue";

const artworkWorkspaceRef = ref(null);
const artReplaceWorkspaceRef = ref(null);

const isDynamic = computed(() => isDynamicTabActive());
const showResourcesTab = computed(
  () => !isDynamic.value && studioState.activeFixedTab === "resources"
);
const showMappingTab = computed(
  () => !isDynamic.value && studioState.activeFixedTab === "mapping"
);

let layoutSaveTimer = null;
let viewStateSaveTimer = null;
let unsubscribeI18n = null;

function savePersistedLayout() {
  clearTimeout(layoutSaveTimer);
  layoutSaveTimer = null;
  const interval = Number(artworkState.preview.frameInterval);
  writeStoredJson(LAYOUT_STORAGE_KEY, {
    resourcesTreeWidth: positiveFinite(artworkState.layout.treeWidth),
    resourcesPreviewWidth: positiveFinite(artworkState.layout.previewWidth),
    resourcesPropertiesHeight: positiveFinite(artworkState.layout.propertiesHeight),
    mappingLeftWidth: positiveFinite(artReplaceState.layout.leftWidth),
    mappingRightWidth: positiveFinite(artReplaceState.layout.rightWidth),
    treeColumns: { ...artworkState.treeColumns.weights },
    fileColumns: { ...artworkState.fileColumns.weights },
    duplicateFileColumns: { ...artworkState.duplicateFileColumns.weights },
    mappingColumns: { ...artReplaceState.columns.weights },
    previewMode: artworkPersisted.preferredPreviewMode,
    previewSplitPercent: artworkState.preview.splitPercent,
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
      panX: Number.isFinite(artReplaceState.mappingPreviewPanX)
        ? artReplaceState.mappingPreviewPanX
        : 0.5,
      panY: Number.isFinite(artReplaceState.mappingPreviewPanY)
        ? artReplaceState.mappingPreviewPanY
        : 0.5,
    };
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
      panX: nonNegativeFinite(saved.mappingPreview.panX),
      panY: nonNegativeFinite(saved.mappingPreview.panY),
    };
  }
}

function activateTab(tab, updateHash = true, autoLoadMapping = true) {
  const nextTab = tab === "mapping" ? "mapping" : "resources";
  studioState.activeFixedTab = nextTab;
  notifyFixedTabActivated(nextTab);

  if (updateHash) {
    const url = new URL(window.location.href);
    url.hash = nextTab === "mapping" ? "#mapping" : "";
    window.history.replaceState(null, "", url);
  }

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

function onGlobalKeyDown(event) {
  handleShellKeydown(event);
  if (isDynamicTabActive()) return;
  if ((event.ctrlKey || event.metaKey) && event.key.toLowerCase() === "f") {
    if (animationChangesState.open) return;
    event.preventDefault();
    const selector =
      studioState.activeFixedTab === "mapping" ? "#mapping-search" : "#search";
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

function onHashChange() {
  const jumpTarget = parseJumpTargetFromHash(window.location.hash);
  if (jumpTarget) {
    clearJumpHashFromLocation();
    handleIncomingJumpTarget(jumpTarget);
    return;
  }
  if (
    window.location.hash === "#mapping"
    && studioState.activeFixedTab !== "mapping"
  ) {
    activateTab("mapping", false);
  }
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

  initShellTabs({
    getMod: () => studioState.mod || "data",
    getConfig: () => studioState.config || "Real-ESRGAN",
    onActivateFixed: (tabName) => activateTab(tabName, true),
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
  if (initialJump) {
    clearJumpHashFromLocation();
    handleIncomingJumpTarget(initialJump);
  }

  unsubscribeI18n = onI18nChange(() => {
    void renderMappingPreview();
  });

  document.addEventListener("keydown", onGlobalKeyDown);
  window.addEventListener("message", onWindowMessage);
  window.addEventListener("hashchange", onHashChange);
  window.addEventListener("resize", onWindowResize);
  window.addEventListener("focus", onWindowFocusOrVisible);
  document.addEventListener("visibilitychange", onWindowFocusOrVisible);
  window.addEventListener("pagehide", flushPersistedState);
  window.addEventListener("beforeunload", flushPersistedState);

  activateTab(studioState.activeFixedTab, false);

  try {
    await i18nReady;
  } catch {
    // Fall back to default keys if locale preload fails.
  }
  if (studioState.activeFixedTab !== "mapping") {
    void loadMappings();
  }
  void loadArtwork();
  syncGenerationPolling();
});

onBeforeUnmount(() => {
  unsubscribeI18n?.();
  document.removeEventListener("keydown", onGlobalKeyDown);
  window.removeEventListener("message", onWindowMessage);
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

  <DynamicEditorHost />
  <NoticeBar />
  <DirtyCloseModal />
  <AnimationChangesModal />
  <DialogHost />
</template>
