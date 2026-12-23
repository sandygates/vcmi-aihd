(() => {
  "use strict";

  const MAIN_WINDOW_NAME = "vcmi-highres-main";
  window.name = MAIN_WINDOW_NAME;

  const t = (key, params) => (
    window.VcmiHighresI18n ? window.VcmiHighresI18n.t(key, params) : key
  );

  function setButtonLabel(button, text) {
    if (!button) {
      return;
    }
    const span = button.querySelector("span");
    if (span) {
      span.textContent = text;
    } else {
      button.textContent = text;
    }
  }

  const mainPathMatch = location.pathname.match(/^\/main\/([^/]+)\/?$/);
  const initialMod = mainPathMatch
    ? decodeURIComponent(mainPathMatch[1])
    : "data";
  const initialConfig =
    new URLSearchParams(location.search).get("config") || "Real-ESRGAN";

  function parseJumpTargetFromHash(rawHash) {
    const cleaned = String(rawHash || "").replace(/^#/, "");
    if (!cleaned || cleaned === "mapping") {
      return null;
    }
    const params = new URLSearchParams(cleaned);
    if (params.get("jump") !== "1") {
      return null;
    }
    const resourcePath = params.get("resourcePath") || "";
    const localPath = params.get("localPath") || "";
    const sourcePath = params.get("sourcePath") || "";
    const name = params.get("name") || "";
    const ext = params.get("ext") || "";
    if (!resourcePath && !localPath && !sourcePath && !name) {
      return null;
    }
    const rawFrame = params.get("frame");
    const parsedFrame =
      rawFrame !== null && rawFrame !== "" ? Number(rawFrame) : null;
    return {
      resourcePath,
      localPath,
      sourcePath,
      name,
      ext,
      frame:
        Number.isInteger(parsedFrame) && parsedFrame >= 0
          ? parsedFrame
          : null,
      nonce: params.get("t") || "",
    };
  }

  function clearJumpHashFromLocation() {
    const url = new URL(location.href);
    if (!url.hash || url.hash === "#mapping") {
      return;
    }
    url.hash = "";
    history.replaceState(null, "", url);
  }

  let pendingJumpTarget = parseJumpTargetFromHash(location.hash);
  let lastHandledJumpNonce = pendingJumpTarget?.nonce || "";
  if (pendingJumpTarget) {
    clearJumpHashFromLocation();
  }

  const state = {
    mod: initialMod,
    config: initialConfig,
    data: null,
    tree: null,
    treeSearch: "",
    schemes: [],
    resources: new Map(),
    nodes: new Map(),
    parents: new Map(),
    resourceNodeIds: new Map(),
    expanded: new Set(),
    selectedNodeId: "",
    selectedIds: new Set(),
    selectedRowIds: new Set(),
    selectionAnchorId: "",
    mappings: [],
    selectedMappingName: "",
    activeTab: location.hash === "#mapping" ? "mapping" : "resources",
    mappingData: null,
    mappingLoading: false,
    mappingLoadedName: "",
    mappingLoadRevision: 0,
    mappingSearch: "",
    selectedPairKey: "",
    mappingPreviewMode: "cutout",
    mappingPreviewZoom: 100,
    mappingPreviewZoomManual: false,
    mappingPreviewPanX: 0.5,
    mappingPreviewPanY: 0.5,
    mappingPreviewPairKey: "",
    mappingPreviewFit: null,
    mappingPreviewBounds: { width: 0, height: 0 },
    mappingPreviewProcessUrl: "",
    mappingPreviewRenderToken: 0,
    mappingLayout: {
      activeResizer: "",
      startX: 0,
      startLeftWidth: 0,
      startRightWidth: 0,
      leftWidth: 0,
      rightWidth: 0,
    },
    mappingColumns: {
      weights: {
        targetPath: 1.2,
        targetFrame: 0.48,
        targetPic: 0.34,
        sourcePath: 1.2,
        sourceFrame: 0.48,
        sourcePic: 0.34,
        mode: 0.8,
      },
      activeResizer: "",
      startX: 0,
      startWidths: {},
    },
    mappingPreviewResizeObserver: null,
    generation: {
      running: false,
      canGenerate: false,
      selectedCount: 0,
      progress: 0,
      status: "",
      error: "",
      polling: false,
      pollErrorShown: false,
      timer: null,
    },
    layout: {
      activeResizer: "",
      startX: 0,
      startTreeWidth: 0,
      startPreviewWidth: 0,
      treeWidth: 0,
      previewWidth: 0,
    },
    search: "",
    fileStatusFilter: "all",
    defaultSeed: 0,
    defaultRefineSeed: 42,
    fileColumns: {
      weights: {
        name: 1.2,
        path: 1.5,
        type: 0.8,
        resolution: 0.85,
        frames: 0.65,
        seed: 0.78,
        mapping: 1.25,
        state: 0.65,
        updated: 1.15,
      },
      activeResizer: "",
      startX: 0,
      startWidths: {},
    },
    treeColumns: {
      weights: {
        name: 3.2,
        scheme: 1.05,
        total: 1.05,
      },
      activeResizer: "",
      startX: 0,
      startWidths: {},
    },
    currentId: "",
    metadataQueue: [],
    metadataQueuedIds: new Set(),
    metadataLoading: false,
    metadataRevision: 0,
    selectionTimer: null,
    noticeTimer: null,
    previewRequest: 0,
    previewNavigation: 0,
    previewRenderToken: 0,
    previewPrefetchToken: 0,
    previewImageInflight: new Map(),
    previewImageCache: new Map(),
    multiPreviewRevision: 0,
    thumbnailCache: new Map(),
    thumbnailQueue: [],
    thumbnailActive: 0,
    thumbnailObserver: null,
    mappingAtlasCache: new Map(),
    mappingAtlasObserver: null,
    mappingPreviewImageCache: new Map(),
    adventureFrameTransformCache: new Map(),
    preview: {
      id: "",
      frame: 0,
      count: 1,
      mode: "original",
      multiple: false,
      generatedAvailable: false,
      generatedFactor: 2,
      previewVersion: "",
      playing: false,
      desiredPlaying: false,
      loading: false,
      playbackToken: 0,
      timer: null,
      zoom: 100,
      zoomManual: false,
      panX: 0.5,
      panY: 0.5,
      splitPercent: 50,
      width: 0,
      height: 0,
      sourceWidth: 0,
      sourceHeight: 0,
      panelWidth: 0,
      panelHeight: 0,
    },
    refineEditor: {
      editing: false,
      visible: true,
      mode: "include",
      contours: [],
      draftPoints: [],
      selectedIndex: -1,
      contextKey: "",
      dragging: null,
    },
    resourceMenuId: "",
    reloading: false,
    autoDetectingAnimations: false,
  };

  const elements = {
    tabButtons: [...document.querySelectorAll("[data-main-tab]")],
    tabViews: {
      resources: document.querySelector("#resources-tab"),
      mapping: document.querySelector("#mapping-tab"),
    },
    workspace: document.querySelector(".workspace"),
    columnResizers: [...document.querySelectorAll("[data-resizer]")],
    mappingWorkspace: document.querySelector(".mapping-workspace"),
    mappingPanelResizers: [
      ...document.querySelectorAll("[data-mapping-panel-resizer]"),
    ],
    sourceLabel: document.querySelector("#source-label"),
    notice: document.querySelector("#notice"),
    tree: document.querySelector("#tree"),
    treeTable: document.querySelector("#tree-table"),
    treeCount: document.querySelector("#tree-count"),
    treeSearch: document.querySelector("#tree-search"),
    expandTreeButton: document.querySelector("#expand-tree-button"),
    collapseTreeButton: document.querySelector("#collapse-tree-button"),
    addGroupButton: document.querySelector("#add-group-button"),
    saveTreeButton: document.querySelector("#save-tree-button"),
    mappingCount: document.querySelector("#mapping-count"),
    mappingList: document.querySelector("#mapping-list"),
    mappingAddButton: document.querySelector("#mapping-add-button"),
    mappingEditButton: document.querySelector("#mapping-edit-button"),
    mappingEditorButton: document.querySelector("#mapping-editor-button"),
    mappingContourButton: document.querySelector("#mapping-contour-button"),
    mappingDeleteButton: document.querySelector("#mapping-delete-button"),
    mappingPairCount: document.querySelector("#mapping-pair-count"),
    mappingFramesTitle: document.querySelector("#mapping-frames-title"),
    mappingSearch: document.querySelector("#mapping-search"),
    mappingRefreshButton: document.querySelector("#mapping-refresh-button"),
    mappingFrameTable: document.querySelector("#mapping-frame-table"),
    mappingFrameList: document.querySelector("#mapping-frame-list"),
    mappingColumnResizers: [
      ...document.querySelectorAll("[data-mapping-column-resizer]"),
    ],
    mappingPreviewCutoutToggle: document.querySelector(
      "#mapping-preview-cutout-toggle"
    ),
    mappingPreviewCutout: document.querySelector("#mapping-preview-cutout"),
    mappingPreviewHdModes: document.querySelector("#mapping-preview-hd-modes"),
    mappingPreviewHdButtons: [
      ...document.querySelectorAll("[data-mapping-hd-mode]"),
    ],
    mappingPreviewStage: document.querySelector("#mapping-preview-stage"),
    mappingPreviewZoom: document.querySelector("#mapping-preview-zoom"),
    mappingPreviewZoomValue: document.querySelector(
      "#mapping-preview-zoom-value"
    ),
    mappingPreviewTitle: document.querySelector("#mapping-preview-title"),
    mappingPreviewDetail: document.querySelector("#mapping-preview-detail"),
    mappingPreviewProcess: document.querySelector("#mapping-preview-process"),
    fileTable: document.querySelector("#file-table"),
    fileList: document.querySelector("#file-list"),
    fileCount: document.querySelector("#file-count"),
    resourceNodeLabel: document.querySelector("#resource-node-label"),
    autoDetectAnimationsButton: document.querySelector("#auto-detect-animations"),
    generateButton: document.querySelector("#generate-selected"),
    search: document.querySelector("#search"),
    fileStatusButtons: [
      ...document.querySelectorAll("[data-file-status]"),
    ],
    fileColumnResizers: [
      ...document.querySelectorAll("[data-file-resizer]"),
    ],
    treeColumnResizers: [
      ...document.querySelectorAll("[data-tree-resizer]"),
    ],
    previewModes: document.querySelector("#preview-modes"),
    previewModeButtons: [...document.querySelectorAll("[data-preview-mode]")],
    previewStage: document.querySelector("#preview-stage"),
    previewBusy: document.querySelector("#preview-busy"),
    previewName: document.querySelector("#preview-name"),
    previewPath: document.querySelector("#preview-path"),
    previewDetail: document.querySelector("#preview-detail"),
    previewSource: document.querySelector("#preview-source"),
    framePrevious: document.querySelector("#frame-previous"),
    playButton: document.querySelector("#play-button"),
    frameNext: document.querySelector("#frame-next"),
    stopButton: document.querySelector("#stop-button"),
    frameNumber: document.querySelector("#frame-number"),
    frameCount: document.querySelector("#frame-count"),
    frameInterval: document.querySelector("#frame-interval"),
    previewZoom: document.querySelector("#preview-zoom"),
    zoomValue: document.querySelector("#zoom-value"),
    previewAiConfig: document.querySelector("#preview-ai-config"),
    previewAiConfigToggle: document.querySelector("#preview-ai-config-toggle"),
    previewAiConfigBody: document.querySelector("#preview-ai-config-body"),
    previewAiSeedSummary: document.querySelector("#preview-ai-seed-summary"),
    previewAiRefineSummary: document.querySelector("#preview-ai-refine-summary"),
    previewSeedBar: document.querySelector("#preview-seed-bar"),
    previewSeedEffective: document.querySelector("#preview-seed-effective"),
    resourceSeedLabel: document.querySelector("#resource-seed-label"),
    resourceSeedInput: document.querySelector("#resource-seed-input"),
    resourceSeedSave: document.querySelector("#resource-seed-save"),
    resourceSeedClear: document.querySelector("#resource-seed-clear"),
    frameSeedGroup: document.querySelector("#frame-seed-group"),
    frameSeedLabel: document.querySelector("#frame-seed-label"),
    frameSeedInput: document.querySelector("#frame-seed-input"),
    frameSeedSave: document.querySelector("#frame-seed-save"),
    frameSeedClear: document.querySelector("#frame-seed-clear"),
    frameSeedChips: document.querySelector("#frame-seed-chips"),
    previewRefineBar: document.querySelector("#preview-refine-bar"),
    previewRefineTitle: document.querySelector("#preview-refine-title"),
    previewRefineStatus: document.querySelector("#preview-refine-status"),
    refinePromptInput: document.querySelector("#refine-prompt-input"),
    refineModelInput: document.querySelector("#refine-model-input"),
    refineSeedInput: document.querySelector("#refine-seed-input"),
    refineResolutionInput: document.querySelector("#refine-resolution-input"),
    refineStepsInput: document.querySelector("#refine-steps-input"),
    refineTiledInput: document.querySelector("#refine-tiled-input"),
    refineOverlapInput: document.querySelector("#refine-overlap-input"),
    refineFeatherInput: document.querySelector("#refine-feather-input"),
    refinePaddingInput: document.querySelector("#refine-padding-input"),
    refineMattingInput: document.querySelector("#refine-matting-input"),
    refinePreserveColorInput: document.querySelector("#refine-preserve-color-input"),
    refineContourEdit: document.querySelector("#refine-contour-edit"),
    refineContourModeInclude: document.querySelector("#refine-contour-mode-include"),
    refineContourModeExclude: document.querySelector("#refine-contour-mode-exclude"),
    refineContourVisible: document.querySelector("#refine-contour-visible"),
    refineContourFinish: document.querySelector("#refine-contour-finish"),
    refineContourUndo: document.querySelector("#refine-contour-undo"),
    refineContourDelete: document.querySelector("#refine-contour-delete"),
    refineContourClear: document.querySelector("#refine-contour-clear"),
    refineContourSummary: document.querySelector("#refine-contour-summary"),
    refineSave: document.querySelector("#refine-save"),
    refineClear: document.querySelector("#refine-clear"),
    frameRefineChips: document.querySelector("#frame-refine-chips"),
    selectionSummary: document.querySelector("#selection-summary"),
    splitControl: document.querySelector("#split-control"),
    splitPosition: document.querySelector("#split-position"),
    splitValue: document.querySelector("#split-value"),
    resourceMenu: document.querySelector("#resource-menu"),
    resourceMenuMappings: document.querySelector("#resource-menu-mappings"),
    treeMenu: document.querySelector("#tree-menu"),
  };

  const dialogs = window.AihdDialogs;
  const animationChangesPanel = window.AihdAnimationChangesPanel;

  const LAYOUT_STORAGE_KEY = "aihd.studio.layout.v1";
  const VIEW_STATE_STORAGE_PREFIX = "aihd.studio.state.v1:";
  const VALID_PREVIEW_MODES = new Set([
    "original",
    "scaled",
    "ai",
    "split",
    "side-by-side",
  ]);
  const VALID_MAPPING_PREVIEW_MODES = new Set(["original", "cutout"]);
  const VALID_MAPPING_PREVIEW_HD_MODES = new Set([
    "original",
    "split",
    "hd",
    "side-by-side",
  ]);
  const VALID_FILE_STATUS_FILTERS = new Set([
    "all",
    "generated",
    "ungenerated",
  ]);

  const persisted = {
    resourcesHydrated: false,
    mappingsHydrated: false,
    mappingDataHydrated: false,
    preferredPreviewMode: "original",
    preferredMappingPreviewMode: "cutout",
    preferredMappingPreviewHdMode: "split",
    mappingPreviewSplitPercent: 50,
    selectedPairByMapping: {},
    scroll: {
      tree: 0,
      fileList: 0,
      mappingList: 0,
      mappingFrameList: 0,
    },
    pendingResources: null,
    pendingPreview: null,
    pendingMapping: null,
    pendingResourcesScroll: null,
    pendingMappingListScroll: null,
    pendingMappingFrameScroll: null,
    saveTimer: null,
    layoutSaveTimer: null,
  };

  function readStoredJson(key) {
    try {
      const raw = localStorage.getItem(key);
      if (!raw) {
        return null;
      }
      const parsed = JSON.parse(raw);
      return parsed && typeof parsed === "object" ? parsed : null;
    } catch {
      return null;
    }
  }

  function writeStoredJson(key, value) {
    try {
      localStorage.setItem(key, JSON.stringify(value));
    } catch {
      // Ignore storage errors (private mode / quota).
    }
  }

  function viewStateStorageKey(mod = state.mod, config = state.config) {
    return `${VIEW_STATE_STORAGE_PREFIX}${mod || "data"}:${config || "Real-ESRGAN"}`;
  }

  function positiveFinite(value) {
    const num = Number(value);
    return Number.isFinite(num) && num > 0 ? num : null;
  }

  function nonNegativeFinite(value) {
    const num = Number(value);
    return Number.isFinite(num) && num >= 0 ? num : null;
  }

  function mergeColumnWeights(target, saved) {
    if (!saved || typeof saved !== "object") {
      return;
    }
    for (const key of Object.keys(target)) {
      const value = positiveFinite(saved[key]);
      if (value !== null) {
        target[key] = value;
      }
    }
  }

  function savePersistedLayout() {
    clearTimeout(persisted.layoutSaveTimer);
    persisted.layoutSaveTimer = null;
    const interval = Number(elements.frameInterval?.value);
    writeStoredJson(LAYOUT_STORAGE_KEY, {
      resourcesTreeWidth: positiveFinite(state.layout.treeWidth),
      resourcesPreviewWidth: positiveFinite(state.layout.previewWidth),
      mappingLeftWidth: positiveFinite(state.mappingLayout.leftWidth),
      mappingRightWidth: positiveFinite(state.mappingLayout.rightWidth),
      treeColumns: { ...state.treeColumns.weights },
      fileColumns: { ...state.fileColumns.weights },
      mappingColumns: { ...state.mappingColumns.weights },
      previewMode: persisted.preferredPreviewMode,
      previewSplitPercent: state.preview.splitPercent,
      frameInterval: Number.isFinite(interval)
        ? Math.min(2000, Math.max(20, Math.round(interval)))
        : 120,
      mappingPreviewMode: persisted.preferredMappingPreviewMode,
      mappingPreviewHdMode: persisted.preferredMappingPreviewHdMode,
      mappingPreviewSplitPercent: persisted.mappingPreviewSplitPercent,
    });
  }

  function scheduleLayoutSave() {
    clearTimeout(persisted.layoutSaveTimer);
    persisted.layoutSaveTimer = setTimeout(savePersistedLayout, 150);
  }

  function loadPersistedLayout() {
    const saved = readStoredJson(LAYOUT_STORAGE_KEY);
    if (!saved) {
      return;
    }
    const treeWidth = positiveFinite(saved.resourcesTreeWidth);
    const previewWidth = positiveFinite(saved.resourcesPreviewWidth);
    if (treeWidth !== null && previewWidth !== null) {
      state.layout.treeWidth = treeWidth;
      state.layout.previewWidth = previewWidth;
    }
    const leftWidth = positiveFinite(saved.mappingLeftWidth);
    const rightWidth = positiveFinite(saved.mappingRightWidth);
    if (leftWidth !== null && rightWidth !== null) {
      state.mappingLayout.leftWidth = leftWidth;
      state.mappingLayout.rightWidth = rightWidth;
    }
    mergeColumnWeights(state.treeColumns.weights, saved.treeColumns);
    mergeColumnWeights(state.fileColumns.weights, saved.fileColumns);
    mergeColumnWeights(state.mappingColumns.weights, saved.mappingColumns);
    if (VALID_PREVIEW_MODES.has(saved.previewMode)) {
      persisted.preferredPreviewMode = saved.previewMode;
      state.preview.mode = saved.previewMode;
    }
    const split = nonNegativeFinite(saved.previewSplitPercent);
    if (split !== null) {
      state.preview.splitPercent = Math.min(100, split);
    }
    const interval = positiveFinite(saved.frameInterval);
    if (interval !== null && elements.frameInterval) {
      elements.frameInterval.value = String(
        Math.min(2000, Math.max(20, Math.round(interval)))
      );
    }
    if (VALID_MAPPING_PREVIEW_MODES.has(saved.mappingPreviewMode)) {
      persisted.preferredMappingPreviewMode = saved.mappingPreviewMode;
      state.mappingPreviewMode = saved.mappingPreviewMode;
    }
    if (VALID_MAPPING_PREVIEW_HD_MODES.has(saved.mappingPreviewHdMode)) {
      persisted.preferredMappingPreviewHdMode = saved.mappingPreviewHdMode;
    }
    const savedMappingSplit = Number(saved.mappingPreviewSplitPercent);
    if (Number.isFinite(savedMappingSplit)) {
      persisted.mappingPreviewSplitPercent = Math.min(
        100,
        Math.max(0, Math.round(savedMappingSplit))
      );
    }
  }

  function captureVisibleScrollPositions() {
    if (!elements.tabViews.resources.hidden) {
      if (elements.tree) {
        persisted.scroll.tree = Math.max(0, Math.round(elements.tree.scrollTop));
      }
      if (elements.fileList) {
        persisted.scroll.fileList = Math.max(
          0,
          Math.round(elements.fileList.scrollTop)
        );
      }
    }
    if (!elements.tabViews.mapping.hidden) {
      if (elements.mappingList && persisted.mappingsHydrated) {
        persisted.scroll.mappingList = Math.max(
          0,
          Math.round(elements.mappingList.scrollTop)
        );
      }
      if (elements.mappingFrameList && persisted.mappingDataHydrated) {
        persisted.scroll.mappingFrameList = Math.max(
          0,
          Math.round(elements.mappingFrameList.scrollTop)
        );
      }
    }
  }

  function rememberSelectedPairForMapping(mappingName, pairKey) {
    if (!mappingName || !pairKey) {
      return;
    }
    persisted.selectedPairByMapping[mappingName] = pairKey;
    const keys = Object.keys(persisted.selectedPairByMapping);
    if (keys.length > 64) {
      delete persisted.selectedPairByMapping[keys[0]];
    }
  }

  function savePersistedViewState() {
    clearTimeout(persisted.saveTimer);
    persisted.saveTimer = null;
    captureVisibleScrollPositions();
    const existing = readStoredJson(viewStateStorageKey()) || {};
    const next = {
      ...existing,
      scroll: {
        ...(existing.scroll && typeof existing.scroll === "object"
          ? existing.scroll
          : {}),
        ...persisted.scroll,
      },
    };
    if (persisted.resourcesHydrated) {
      next.selectedNodeId = state.selectedNodeId || "";
      next.hasExpanded = true;
      next.expanded = [...state.expanded];
      next.treeSearch = state.treeSearch || "";
      next.search = state.search || "";
      next.fileStatusFilter = state.fileStatusFilter || "all";
      next.currentId = state.currentId || "";
      next.selectedRowIds = [...state.selectedRowIds];
      next.selectionAnchorId = state.selectionAnchorId || "";
      next.preview = {
        id: state.preview.id || "",
        frame: Math.max(0, Math.trunc(Number(state.preview.frame) || 0)),
        zoom: state.preview.zoom,
        zoomManual: Boolean(state.preview.zoomManual),
        panX: Number.isFinite(state.preview.panX) ? state.preview.panX : 0.5,
        panY: Number.isFinite(state.preview.panY) ? state.preview.panY : 0.5,
      };
    }
    if (persisted.mappingsHydrated) {
      next.selectedMappingName = state.selectedMappingName || "";
      next.mappingSearch = state.mappingSearch || "";
      next.selectedPairByMapping = { ...persisted.selectedPairByMapping };
    }
    if (persisted.mappingDataHydrated) {
      next.selectedPairKey = state.selectedPairKey || "";
      if (state.mappingLoadedName && state.selectedPairKey) {
        rememberSelectedPairForMapping(
          state.mappingLoadedName,
          state.selectedPairKey
        );
        next.selectedPairByMapping = { ...persisted.selectedPairByMapping };
      }
      next.mappingPreview = {
        mappingName: state.mappingLoadedName || "",
        pairKey: state.mappingPreviewPairKey || state.selectedPairKey || "",
        zoom: state.mappingPreviewZoom,
        zoomManual: Boolean(state.mappingPreviewZoomManual),
        panX: Number.isFinite(state.mappingPreviewPanX)
          ? state.mappingPreviewPanX
          : 0.5,
        panY: Number.isFinite(state.mappingPreviewPanY)
          ? state.mappingPreviewPanY
          : 0.5,
      };
    }
    writeStoredJson(viewStateStorageKey(), next);
  }

  function scheduleViewStateSave() {
    clearTimeout(persisted.saveTimer);
    persisted.saveTimer = setTimeout(savePersistedViewState, 120);
  }

  function loadPersistedViewState() {
    const saved = readStoredJson(viewStateStorageKey());
    if (!saved) {
      return;
    }
    if (saved.scroll && typeof saved.scroll === "object") {
      for (const key of ["tree", "fileList", "mappingList", "mappingFrameList"]) {
        const value = nonNegativeFinite(saved.scroll[key]);
        if (value !== null) {
          persisted.scroll[key] = value;
        }
      }
    }
    if (
      saved.selectedPairByMapping
      && typeof saved.selectedPairByMapping === "object"
    ) {
      persisted.selectedPairByMapping = { ...saved.selectedPairByMapping };
    }

    const treeSearch = typeof saved.treeSearch === "string"
      ? saved.treeSearch
      : "";
    const search = typeof saved.search === "string" ? saved.search : "";
    const fileStatusFilter = VALID_FILE_STATUS_FILTERS.has(saved.fileStatusFilter)
      ? saved.fileStatusFilter
      : "all";
    state.treeSearch = treeSearch;
    elements.treeSearch.value = treeSearch;
    state.search = search;
    elements.search.value = search;
    state.fileStatusFilter = fileStatusFilter;
    for (const button of elements.fileStatusButtons) {
      button.classList.toggle(
        "active",
        button.dataset.fileStatus === fileStatusFilter
      );
    }

    persisted.pendingResources = {
      selectedNodeId: typeof saved.selectedNodeId === "string"
        ? saved.selectedNodeId
        : "",
      hasExpanded: Boolean(saved.hasExpanded),
      expanded: Array.isArray(saved.expanded)
        ? saved.expanded.filter((id) => typeof id === "string")
        : [],
      currentId: typeof saved.currentId === "string" ? saved.currentId : "",
      selectedRowIds: Array.isArray(saved.selectedRowIds)
        ? saved.selectedRowIds.filter((id) => typeof id === "string")
        : [],
      selectionAnchorId: typeof saved.selectionAnchorId === "string"
        ? saved.selectionAnchorId
        : "",
      treeScrollTop: nonNegativeFinite(saved.scroll?.tree),
      fileListScrollTop: nonNegativeFinite(saved.scroll?.fileList),
    };

    if (saved.preview && typeof saved.preview === "object" && saved.preview.id) {
      persisted.pendingPreview = {
        id: String(saved.preview.id),
        frame: Math.max(0, Math.trunc(Number(saved.preview.frame) || 0)),
        zoom: positiveFinite(saved.preview.zoom),
        zoomManual: Boolean(saved.preview.zoomManual),
        panX: nonNegativeFinite(saved.preview.panX),
        panY: nonNegativeFinite(saved.preview.panY),
      };
    }

    const mappingSearch = typeof saved.mappingSearch === "string"
      ? saved.mappingSearch
      : "";
    state.mappingSearch = mappingSearch;
    elements.mappingSearch.value = mappingSearch;
    if (typeof saved.selectedMappingName === "string" && saved.selectedMappingName) {
      state.selectedMappingName = saved.selectedMappingName;
    }
    if (typeof saved.selectedPairKey === "string" && saved.selectedPairKey) {
      state.selectedPairKey = saved.selectedPairKey;
    }
    persisted.pendingMappingListScroll = nonNegativeFinite(
      saved.scroll?.mappingList
    );
    persisted.pendingMappingFrameScroll = nonNegativeFinite(
      saved.scroll?.mappingFrameList
    );
    if (saved.mappingPreview && typeof saved.mappingPreview === "object") {
      persisted.pendingMapping = {
        mappingName: String(saved.mappingPreview.mappingName || ""),
        pairKey: String(saved.mappingPreview.pairKey || ""),
        zoom: positiveFinite(saved.mappingPreview.zoom),
        zoomManual: Boolean(saved.mappingPreview.zoomManual),
        panX: nonNegativeFinite(saved.mappingPreview.panX),
        panY: nonNegativeFinite(saved.mappingPreview.panY),
      };
    }
  }

  function applySavedLayoutForTab(tab = state.activeTab) {
    if (window.innerWidth <= 1200) {
      return;
    }
    if (tab === "mapping") {
      if (
        !elements.tabViews.mapping.hidden
        && state.mappingLayout.leftWidth > 0
        && state.mappingLayout.rightWidth > 0
      ) {
        setMappingPanelWidths(
          state.mappingLayout.leftWidth,
          state.mappingLayout.rightWidth
        );
      }
      return;
    }
    if (
      !elements.tabViews.resources.hidden
      && state.layout.treeWidth > 0
      && state.layout.previewWidth > 0
    ) {
      setColumnWidths(state.layout.treeWidth, state.layout.previewWidth);
    }
  }

  function showNotice(message, reloadMod = "") {
    clearTimeout(state.noticeTimer);
    state.noticeTimer = null;
    elements.notice.hidden = false;
    elements.notice.replaceChildren();
    const text = document.createElement("span");
    text.textContent = message;
    elements.notice.append(text);
    if (reloadMod) {
      const button = document.createElement("button");
      button.type = "button";
      button.className = "button compact";
      button.textContent = t("app.reloadGui");
      button.addEventListener("click", () => {
        const url = new URL(
          `/main/${encodeURIComponent(reloadMod)}/`,
          location.origin
        );
        url.searchParams.set("config", state.config || "Real-ESRGAN");
        url.hash = location.hash;
        location.href = url;
      });
      elements.notice.append(button);
    }
  }

  function hideNotice() {
    clearTimeout(state.noticeTimer);
    state.noticeTimer = null;
    elements.notice.hidden = true;
  }

  function showTemporaryNotice(message) {
    showNotice(message);
    state.noticeTimer = setTimeout(hideNotice, 1500);
  }

  async function request(path, options = {}) {
    const response = await fetch(path, {
      ...options,
      headers: {
        ...(options.body ? { "Content-Type": "application/json" } : {}),
        ...(options.headers || {}),
      },
    });
    const payload = await response.json().catch(() => ({}));
    if (!response.ok || payload.ok === false) {
      const error = new Error(payload.error || `HTTP ${response.status}`);
      error.payload = payload;
      error.status = response.status;
      throw error;
    }
    return payload;
  }

  function mainApiPath(path) {
    const mod = encodeURIComponent(state.mod || "data");
    const config = encodeURIComponent(state.config || "Real-ESRGAN");
    const separator = path.includes("?") ? "&" : "?";
    return `/main/api/${mod}/${path}${separator}config=${config}`;
  }

  function apiGet(path) {
    return request(mainApiPath(path));
  }

  function apiJson(method, path, payload = {}) {
    return request(mainApiPath(path), {
      method,
      body: JSON.stringify(payload),
    });
  }

  function applyGenerationState(generation) {
    if (!generation) {
      return;
    }
    state.generation.running = Boolean(generation.running);
    state.generation.canGenerate = Boolean(generation.canGenerate);
    state.generation.selectedCount = Number(generation.selectedCount || 0);
    state.generation.progress = Number(generation.progress || 0);
    state.generation.status = String(generation.status || "");
    state.generation.error = String(generation.error || "");
    elements.generateButton.disabled =
      state.generation.running || !state.generation.canGenerate;
    setButtonLabel(
      elements.generateButton,
      state.generation.running ? t("tree.generating") : t("tree.generate")
    );
    elements.generateButton.title = state.generation.running
      ? `${state.generation.progress}% ${state.generation.status}`.trim()
      : state.generation.canGenerate
        ? t("tree.generateCountTitle", { count: state.generation.selectedCount })
        : t("tree.generateNoneTitle");
    updateAutoDetectButtonState();
    syncGenerationPolling();
  }

  async function refreshGenerationState() {
    if (state.generation.polling) {
      return;
    }
    state.generation.polling = true;
    const wasRunning = state.generation.running;
    const previousError = state.generation.error;
    try {
      const result = await apiGet("generation/status");
      const finished = wasRunning && !result.generation.running;
      const outcomeError = String(result.generation.error || "");
      const outcomeStatus = String(result.generation.status || "");
      applyGenerationState(result.generation);
      state.generation.pollErrorShown = false;
      if (finished) {
        await load(true);
        if (outcomeError) {
          showNotice(outcomeError);
        } else if (outcomeStatus) {
          showNotice(outcomeStatus);
        }
      } else if (outcomeError && outcomeError !== previousError) {
        showNotice(outcomeError);
      }
    } catch (error) {
      if (!state.generation.pollErrorShown) {
        state.generation.pollErrorShown = true;
        showNotice(error.message);
      }
    } finally {
      state.generation.polling = false;
    }
  }

  function stopGenerationPolling() {
    clearInterval(state.generation.timer);
    state.generation.timer = null;
  }

  function startGenerationPolling() {
    if (state.generation.timer) {
      return;
    }
    state.generation.timer = setInterval(() => {
      if (
        state.generation.running
        &&
        document.visibilityState === "visible"
        && state.activeTab === "resources"
      ) {
        void refreshGenerationState();
      }
    }, 2000);
  }

  function syncGenerationPolling() {
    if (state.generation.running) {
      startGenerationPolling();
    } else {
      stopGenerationPolling();
    }
  }

  function setColumnWidths(treeWidth, previewWidth) {
    if (elements.workspace.clientWidth <= 32) {
      return;
    }
    const contentWidth = elements.workspace.clientWidth - 16;
    const resizerWidth = 16;
    const usableWidth = contentWidth - resizerWidth;
    const minTree = 260;
    const minFiles = 360;
    const minPreview = 280;
    const maxTree = Math.max(minTree, usableWidth - minFiles - minPreview);
    state.layout.treeWidth = Math.min(Math.max(minTree, treeWidth), maxTree);
    const maxPreview = Math.max(
      minPreview,
      usableWidth - minFiles - state.layout.treeWidth
    );
    state.layout.previewWidth = Math.min(
      Math.max(minPreview, previewWidth),
      maxPreview
    );
    elements.workspace.style.setProperty(
      "--tree-column",
      `${state.layout.treeWidth}px`
    );
    elements.workspace.style.setProperty(
      "--preview-column",
      `${state.layout.previewWidth}px`
    );
  }

  function beginColumnResize(event) {
    if (window.innerWidth <= 1200) {
      return;
    }
    event.preventDefault();
    const resizer = event.currentTarget;
    const treePanel = elements.workspace.querySelector(".tree-panel");
    const previewPanel = elements.workspace.querySelector(".preview-panel");
    state.layout.activeResizer = resizer.dataset.resizer;
    state.layout.startX = event.clientX;
    state.layout.startTreeWidth = treePanel.getBoundingClientRect().width;
    state.layout.startPreviewWidth = previewPanel.getBoundingClientRect().width;
    setColumnWidths(
      state.layout.startTreeWidth,
      state.layout.startPreviewWidth
    );
    resizer.classList.add("dragging");
    resizer.setPointerCapture(event.pointerId);
    document.body.classList.add("column-resizing");
  }

  function moveColumnResize(event) {
    if (!state.layout.activeResizer) {
      return;
    }
    event.preventDefault();
    const delta = event.clientX - state.layout.startX;
    const treeWidth = state.layout.activeResizer === "tree"
      ? state.layout.startTreeWidth + delta
      : state.layout.treeWidth;
    const previewWidth = state.layout.activeResizer === "preview"
      ? state.layout.startPreviewWidth - delta
      : state.layout.previewWidth;
    setColumnWidths(treeWidth, previewWidth);
  }

  function finishColumnResize(event) {
    if (!state.layout.activeResizer) {
      return;
    }
    event.currentTarget.classList.remove("dragging");
    if (event.currentTarget.hasPointerCapture(event.pointerId)) {
      event.currentTarget.releasePointerCapture(event.pointerId);
    }
    state.layout.activeResizer = "";
    document.body.classList.remove("column-resizing");
    savePersistedLayout();
  }

  function setMappingPanelWidths(leftWidth, rightWidth) {
    if (elements.mappingWorkspace.clientWidth <= 32) {
      return;
    }
    const usableWidth = elements.mappingWorkspace.clientWidth - 32;
    const minLeft = 220;
    const minMiddle = 400;
    const minRight = 300;
    const maxLeft = Math.max(
      minLeft,
      usableWidth - minMiddle - minRight
    );
    state.mappingLayout.leftWidth = Math.min(
      Math.max(minLeft, leftWidth),
      maxLeft
    );
    const maxRight = Math.max(
      minRight,
      usableWidth - minMiddle - state.mappingLayout.leftWidth
    );
    state.mappingLayout.rightWidth = Math.min(
      Math.max(minRight, rightWidth),
      maxRight
    );
    elements.mappingWorkspace.style.setProperty(
      "--mapping-left-column",
      `${state.mappingLayout.leftWidth}px`
    );
    elements.mappingWorkspace.style.setProperty(
      "--mapping-right-column",
      `${state.mappingLayout.rightWidth}px`
    );
  }

  function beginMappingPanelResize(event) {
    if (window.innerWidth <= 1200) {
      return;
    }
    event.preventDefault();
    const leftPanel = elements.mappingWorkspace.querySelector(
      ".mapping-config-panel"
    );
    const rightPanel = elements.mappingWorkspace.querySelector(
      ".mapping-preview-panel"
    );
    state.mappingLayout.activeResizer =
      event.currentTarget.dataset.mappingPanelResizer;
    state.mappingLayout.startX = event.clientX;
    state.mappingLayout.startLeftWidth =
      leftPanel.getBoundingClientRect().width;
    state.mappingLayout.startRightWidth =
      rightPanel.getBoundingClientRect().width;
    setMappingPanelWidths(
      state.mappingLayout.startLeftWidth,
      state.mappingLayout.startRightWidth
    );
    event.currentTarget.classList.add("dragging");
    event.currentTarget.setPointerCapture(event.pointerId);
    document.body.classList.add("mapping-panel-resizing");
  }

  function moveMappingPanelResize(event) {
    if (!state.mappingLayout.activeResizer) {
      return;
    }
    event.preventDefault();
    const delta = event.clientX - state.mappingLayout.startX;
    const leftWidth = state.mappingLayout.activeResizer === "left"
      ? state.mappingLayout.startLeftWidth + delta
      : state.mappingLayout.leftWidth;
    const rightWidth = state.mappingLayout.activeResizer === "right"
      ? state.mappingLayout.startRightWidth - delta
      : state.mappingLayout.rightWidth;
    setMappingPanelWidths(leftWidth, rightWidth);
  }

  function finishMappingPanelResize(event) {
    if (!state.mappingLayout.activeResizer) {
      return;
    }
    event.currentTarget.classList.remove("dragging");
    if (event.currentTarget.hasPointerCapture(event.pointerId)) {
      event.currentTarget.releasePointerCapture(event.pointerId);
    }
    state.mappingLayout.activeResizer = "";
    document.body.classList.remove("mapping-panel-resizing");
    savePersistedLayout();
  }

  function defPairingApiUrl(path, params = {}) {
    const url = new URL(path, location.origin);
    url.searchParams.set("mod", state.mod || "data");
    url.searchParams.set("config", state.config || "Real-ESRGAN");
    for (const [key, value] of Object.entries(params)) {
      if (value !== undefined && value !== null && value !== "") {
        url.searchParams.set(key, String(value));
      }
    }
    return `${url.pathname}${url.search}`;
  }

  function imageResourcePath(item, frameIndex = null) {
    if (!item?.resourcePath) {
      return "";
    }
    if (frameIndex === null || frameIndex === undefined) {
      return item.resourcePath;
    }
    const reference = mappingFrameReference(item, frameIndex);
    return `${item.resourcePath}*${reference.group}_${reference.frame}`;
  }

  function imageApiUrl(item, frameIndex, params = {}) {
    const resource = imageResourcePath(item, frameIndex);
    if (!resource) {
      return "";
    }
    const url = new URL(
      `/api/images/${encodeURIComponent(state.mod || "data")}/`
        + `${encodeURIComponent(resource)}`,
      location.origin
    );
    url.searchParams.set("config", state.config || "Real-ESRGAN");
    for (const [key, value] of Object.entries(params)) {
      if (value !== undefined && value !== null && value !== "") {
        url.searchParams.set(key, String(value));
      }
    }
    return `${url.pathname}${url.search}`;
  }

  function handleError(error) {
    if (error.status === 409) {
      showNotice(error.message, error.payload?.sourceId || "");
    } else {
      showNotice(error.message);
    }
  }

  let mappingTabNeedsRefresh = false;

  function activateTab(name, updateLocation = true, loadMappingList = true) {
    const tab = name === "mapping" ? "mapping" : "resources";
    state.activeTab = tab;
    window.VcmiShellTabs?.notifyFixedTabActivated?.(tab);
    for (const button of elements.tabButtons) {
      const active = button.dataset.mainTab === tab;
      button.classList.toggle("active", active);
      button.setAttribute("aria-selected", String(active));
    }
    for (const [key, view] of Object.entries(elements.tabViews)) {
      view.hidden = key !== tab;
    }
    if (updateLocation) {
      const url = new URL(location.href);
      url.hash = tab === "mapping" ? "mapping" : "";
      history.replaceState(null, "", url);
    }
    if (tab === "mapping") {
      pausePlaybackTimer();
      requestAnimationFrame(() => {
        applySavedLayoutForTab("mapping");
        if (persisted.mappingsHydrated && persisted.pendingMappingListScroll !== null) {
          const targetScroll = persisted.pendingMappingListScroll;
          persisted.pendingMappingListScroll = null;
          elements.mappingList.scrollTop = targetScroll;
          const active = elements.mappingList.querySelector(".mapping-row.active");
          if (active && targetScroll === 0) {
            active.scrollIntoView({ block: "nearest" });
          }
        }
      });
      if (loadMappingList || mappingTabNeedsRefresh) {
        const forceRefresh = mappingTabNeedsRefresh;
        mappingTabNeedsRefresh = false;
        void loadMappings({ loadCurrent: true, force: forceRefresh });
      }
    } else {
      requestAnimationFrame(() => {
        applySavedLayoutForTab("resources");
        if (persisted.resourcesHydrated && persisted.pendingResourcesScroll) {
          const scroll = persisted.pendingResourcesScroll;
          persisted.pendingResourcesScroll = null;
          if (scroll.tree !== null && scroll.tree > 0) {
            elements.tree.scrollTop = scroll.tree;
          } else if (state.selectedNodeId) {
            scrollTreeNodeIntoView(state.selectedNodeId);
          }
          if (scroll.fileList !== null && scroll.fileList > 0) {
            elements.fileList.scrollTop = scroll.fileList;
          } else if (state.currentId) {
            scrollResourceRowIntoView(state.currentId);
          }
        }
      });
      if (state.preview.desiredPlaying && !state.preview.loading) {
        startPlayback();
      }
      if (state.generation.running) {
        void refreshGenerationState();
      }
    }
  }

  function renderMappings() {
    elements.mappingList.replaceChildren();
    elements.mappingCount.textContent = `${state.mappings.length}`;
    if (!state.mappings.length) {
      const empty = document.createElement("div");
      empty.className = "empty-state";
      empty.textContent = t("mapping.emptyList");
      elements.mappingList.append(empty);
    } else {
      for (const mapping of state.mappings) {
        const row = document.createElement("button");
        row.type = "button";
        row.className = "mapping-row";
        row.classList.toggle(
          "active",
          mapping.name === state.selectedMappingName
        );
        row.title = mapping.path || mapping.name;
        const name = document.createElement("span");
        name.className = "mapping-name";
        name.textContent = mapping.name;
        row.append(name);
        const meta = document.createElement("span");
        meta.className = "mapping-meta";
        meta.textContent = t("mapping.pairCount", { count: Number(mapping.pairCount || 0) });
        row.append(meta);
        row.addEventListener("click", () => {
          state.selectedMappingName = mapping.name;
          renderMappings();
          scheduleViewStateSave();
          void loadMappingData(mapping.name);
        });
        elements.mappingList.append(row);
      }
    }
    const hasSelection = state.mappings.some(
      (mapping) => mapping.name === state.selectedMappingName
    );
    elements.mappingEditButton.disabled = !hasSelection;
    elements.mappingEditorButton.disabled = !hasSelection;
    if (elements.mappingContourButton) {
      elements.mappingContourButton.disabled = !hasSelection;
    }
    elements.mappingDeleteButton.disabled = !hasSelection;
  }

  function openDefPairingEditor() {
    if (!state.selectedMappingName) {
      return;
    }
    const mod = state.mod || "data";
    const config = state.config || "Real-ESRGAN";
    const pair = selectedMappingPair();
    const pairKey = pair ? `${pair.leftId}:${pair.leftFrameIndex}` : "";
    if (window.VcmiShellTabs?.openDynamicTab) {
      window.VcmiShellTabs.openDynamicTab({
        kind: "def-pairing",
        key: `def-pairing:${mod}:${config}:${state.selectedMappingName}`,
        title: state.selectedMappingName,
        subtitle: pair ? `#${pair.leftFrameIndex}` : "",
        params: {
          mod,
          config,
          mapping: state.selectedMappingName,
          pair: pairKey,
        },
        openerTabId: "mapping",
      });
      return;
    }
    const url = new URL("/mapping/def-pairing/", location.origin);
    url.searchParams.set("mapping", state.selectedMappingName);
    url.searchParams.set("mod", mod);
    url.searchParams.set("config", config);
    if (pairKey) {
      url.hash = new URLSearchParams({ pair: pairKey }).toString();
    }
    openUrlInNewTab(url);
  }

  function openContourEditor() {
    if (!state.selectedMappingName) {
      return;
    }
    const mod = state.mod || "data";
    const config = state.config || "Real-ESRGAN";
    const pair = selectedMappingPair();
    const fullMapping = `${mod}/${config}/${state.selectedMappingName}`;
    const pairKey = pair ? `${pair.leftId}:${pair.leftFrameIndex}` : "";
    const frame = pair ? Number(pair.leftFrameIndex) : 0;
    if (window.VcmiShellTabs?.openDynamicTab) {
      window.VcmiShellTabs.openDynamicTab({
        kind: "contour",
        key: `contour:${mod}:${config}:${state.selectedMappingName}`,
        title: state.selectedMappingName,
        subtitle: `#${frame}`,
        params: {
          mod,
          config,
          mapping: fullMapping,
          mappingShort: state.selectedMappingName,
          pair: pairKey,
          frame,
        },
        openerTabId: "mapping",
      });
      return;
    }
    const url = new URL("/cutout/contour/", location.origin);
    url.searchParams.set("mapping", fullMapping);
    if (pairKey) {
      url.hash = new URLSearchParams({ pair: pairKey }).toString();
    }
    openUrlInNewTab(url);
  }

  function openUrlInNewTab(url) {
    const editor = window.open(url.href, "_blank");
    if (!editor) {
      location.assign(url.href);
      return;
    }
    if (url.origin !== location.origin) {
      editor.opener = null;
    }
  }

  async function loadMappings({ loadCurrent = false, force = false } = {}) {
    try {
      const result = await request(
        defPairingApiUrl("/mapping/def-pairing/api/mappings")
      );
      state.mappings = Array.isArray(result.mappings) ? result.mappings : [];
      if (!state.mappings.some(
        (mapping) => mapping.name === state.selectedMappingName
      )) {
        state.selectedMappingName = state.mappings[0]?.name || "";
      }
      persisted.mappingsHydrated = true;
      renderMappings();
      if (persisted.pendingMappingListScroll !== null && !elements.tabViews.mapping.hidden) {
        const targetScroll = persisted.pendingMappingListScroll;
        persisted.pendingMappingListScroll = null;
        requestAnimationFrame(() => {
          elements.mappingList.scrollTop = targetScroll;
          const active = elements.mappingList.querySelector(".mapping-row.active");
          if (active && targetScroll === 0) {
            active.scrollIntoView({ block: "nearest" });
          }
        });
      }
      scheduleViewStateSave();
      if (
        loadCurrent
        && state.selectedMappingName
        && (force || state.mappingLoadedName !== state.selectedMappingName)
      ) {
        await loadMappingData(state.selectedMappingName, force);
      } else if (!state.selectedMappingName) {
        state.mappingData = null;
        state.mappingLoadedName = "";
        state.selectedPairKey = "";
        renderMappingFrames();
        renderMappingPreview();
      }
    } catch (error) {
      state.mappings = [];
      state.selectedMappingName = "";
      state.mappingData = null;
      state.mappingLoadedName = "";
      state.selectedPairKey = "";
      renderMappings();
      renderMappingFrames();
      renderMappingPreview();
      showNotice(error.message);
    }
  }

  async function showMappingDialog() {
    await dialogs.prompt({
      title: t("mapping.dialogNewTitle"),
      label: t("common.name"),
      confirmText: t("mapping.dialogNewConfirm"),
      busyText: t("mapping.dialogNewBusy"),
      maxlength: 100,
      onConfirm: createMappingAndEdit,
    });
  }

  async function createMappingAndEdit(name) {
    const result = await request(
      defPairingApiUrl("/mapping/def-pairing/api/create-mapping"),
      {
        method: "POST",
        body: JSON.stringify({ name }),
      }
    );
    const mappingName = result.mapping?.name || name;
    await loadMappings();
    state.selectedMappingName = mappingName;
    renderMappings();
    activateTab("mapping", true, false);
    await loadMappingData(mappingName, true);
    showTemporaryNotice(t("mapping.noticeCreated", { name: mappingName }));
  }

  async function deleteSelectedMapping() {
    const mapping = state.mappings.find(
      (value) => value.name === state.selectedMappingName
    );
    if (!mapping) {
      return;
    }
    await dialogs.confirm({
      title: t("mapping.dialogDeleteTitle"),
      message: t("mapping.dialogDeleteMessage"),
      summaryLabel: t("mapping.dialogDeleteSummaryLabel"),
      summary: mapping.name,
      confirmText: t("common.delete"),
      busyText: t("common.deleting"),
      danger: true,
      onConfirm: async () => {
        await request(
          defPairingApiUrl("/mapping/def-pairing/api/delete-mapping"),
          {
            method: "POST",
            body: JSON.stringify({ name: mapping.name }),
          }
        );
        const deletedLower = String(mapping.name || "").toLowerCase();
        window.VcmiShellTabs?.closeRelatedTabs?.((tab) => {
          const tabMapping = String(tab.params?.mappingShort || tab.params?.mapping || "").toLowerCase();
          return tabMapping === deletedLower || tabMapping.endsWith(`/${deletedLower}`);
        });
        state.selectedMappingName = "";
        state.mappingData = null;
        state.mappingLoadedName = "";
        state.selectedPairKey = "";
        renderMappingFrames();
        renderMappingPreview();
        await loadMappings({ loadCurrent: true });
        showTemporaryNotice(t("mapping.noticeDeleted", { name: mapping.name }));
      },
    });
  }

  function mappingItem(side, id) {
    const items = side === "left"
      ? state.mappingData?.leftItems
      : state.mappingData?.rightItems;
    return (items || []).find((item) => Number(item.id) === Number(id));
  }

  function mappingFrameReference(item, frameIndex) {
    const reference = item?.frames?.[Number(frameIndex)];
    return {
      group: Number(reference?.group ?? 0),
      frame: Number(reference?.frame ?? frameIndex),
    };
  }

  function mappingFrameLabel(item, frameIndex) {
    const reference = mappingFrameReference(item, frameIndex);
    return `${reference.group}:${reference.frame}`;
  }

  function isMappingPairUnmapped(pair) {
    return !pair
      || Boolean(pair.unmapped)
      || pair.rightId === null
      || pair.rightId === undefined
      || pair.rightFrameIndex === null
      || pair.rightFrameIndex === undefined;
  }

  function mappingPairKey(pair) {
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

  function externalMappingNames(external) {
    if (!external) {
      return "";
    }
    if (Array.isArray(external.mappingNames) && external.mappingNames.length) {
      return external.mappingNames.join(", ");
    }
    return String(external.mappingName || t("mapping.otherMapping"));
  }

  function externalMappingMap() {
    const data = state.mappingData;
    if (!data) {
      return null;
    }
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

  function externalMappingForFrame(leftId, frameIndex) {
    return externalMappingMap()?.get(`${Number(leftId)}:${Number(frameIndex)}`) || null;
  }

  function allMappingPairs() {
    const data = state.mappingData;
    if (!data) {
      return [];
    }
    const leftItems = Array.isArray(data.leftItems) ? data.leftItems : [];
    const pairs = Array.isArray(data.pairs) ? data.pairs : [];
    const leftOrder = new Map(
      leftItems.map((item, index) => [Number(item.id), index])
    );
    const rightOrder = new Map(
      (data.rightItems || []).map((item, index) => [Number(item.id), index])
    );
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
      bucket.sort((left, right) => {
        return (rightOrder.get(Number(left.rightId)) ?? Number.MAX_SAFE_INTEGER)
          - (rightOrder.get(Number(right.rightId)) ?? Number.MAX_SAFE_INTEGER)
          || Number(left.rightFrameIndex) - Number(right.rightFrameIndex);
      });
    }

    const result = [];
    const emittedKeys = new Set();
    for (const item of leftItems) {
      const leftId = Number(item.id);
      const frameCount = Math.max(
        1,
        Number(item.sourceFrameCount || item.frames?.length || 1)
      );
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
      .filter(
        (pair) => !emittedKeys.has(
          `${Number(pair.leftId)}:${Number(pair.leftFrameIndex)}`
        )
      )
      .sort((left, right) => {
        return (leftOrder.get(Number(left.leftId)) ?? Number.MAX_SAFE_INTEGER)
          - (leftOrder.get(Number(right.leftId)) ?? Number.MAX_SAFE_INTEGER)
          || Number(left.leftFrameIndex) - Number(right.leftFrameIndex)
          || (rightOrder.get(Number(left.rightId)) ?? Number.MAX_SAFE_INTEGER)
          - (rightOrder.get(Number(right.rightId)) ?? Number.MAX_SAFE_INTEGER)
          || Number(left.rightFrameIndex) - Number(right.rightFrameIndex);
      });
    result.push(...extraPairs);
    return result;
  }

  function selectedMappingPair() {
    return allMappingPairs().find(
      (pair) => mappingPairKey(pair) === state.selectedPairKey
    ) || null;
  }

  function mappingModeLabel(pair) {
    if (isMappingPairUnmapped(pair)) {
      const external = pair?.externalMapping
        || externalMappingForFrame(pair?.leftId, pair?.leftFrameIndex);
      if (external) {
        return t("mapping.mappedBy", { names: externalMappingNames(external) });
      }
      return t("mapping.unmapped");
    }
    const mode = String(pair?.cutoutMode || "none").toLowerCase();
    if (mode === "manual") {
      return t("mapping.modeManual");
    }
    if (mode === "auto") {
      return t("mapping.modeAuto");
    }
    if (mode === "builtin") {
      if (pair?.process?.algorithm === "special.upscale-crop-fit") {
        return "CROP FIT";
      }
      if (pair?.process?.algorithm === "special.foreground") {
        return mappingPreviewFit(pair).label;
      }
      return t("mapping.modeBuiltin");
    }
    if (pair?.process?.fit || (typeof pair?.process?.trim === "number" && Number.isInteger(pair.process.trim))) {
      return mappingPreviewFit(pair).label;
    }
    return t("mapping.modeNone");
  }

  function ensureMappingAtlas(atlasUrl) {
    const cached = state.mappingAtlasCache.get(atlasUrl);
    if (cached) {
      return cached;
    }
    const entry = { url: "", failed: false, loading: true };
    state.mappingAtlasCache.set(atlasUrl, entry);
    fetch(atlasUrl)
      .then((response) => {
        if (!response.ok) {
          throw new Error(`HTTP ${response.status}`);
        }
        return response.blob();
      })
      .then((blob) => {
        entry.loading = false;
        if (!blob.size) {
          entry.failed = true;
          return;
        }
        entry.url = URL.createObjectURL(blob);
        for (const thumbnail of elements.mappingFrameList.querySelectorAll(
          ".mapping-atlas-thumb"
        )) {
          if (thumbnail.dataset.atlasUrl === atlasUrl) {
            thumbnail.style.backgroundImage = `url("${entry.url}")`;
          }
        }
      })
      .catch(() => {
        entry.loading = false;
        entry.failed = true;
      });
    return entry;
  }

  function mappingAtlasInfo(item, frameIndex) {
    if (!item) {
      return { atlasUrl: "", style: {} };
    }
    const tile = 24;
    const columns = 16;
    const atlasUrl = imageApiUrl(item, null, {
      variant: "atlas",
      tile,
      columns,
    });
    const atlas = state.mappingAtlasCache.get(atlasUrl);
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

  function disconnectMappingAtlasObserver() {
    state.mappingAtlasObserver?.disconnect();
    state.mappingAtlasObserver = null;
  }

  function observeMappingAtlasThumbnails() {
    disconnectMappingAtlasObserver();
    const thumbnails = [
      ...elements.mappingFrameList.querySelectorAll(
        ".mapping-atlas-thumb[data-atlas-url]"
      ),
    ].filter((thumbnail) => {
      const entry = state.mappingAtlasCache.get(thumbnail.dataset.atlasUrl);
      return !entry || (!entry.url && !entry.loading && !entry.failed);
    });
    if (!thumbnails.length) {
      return;
    }
    const observer = new IntersectionObserver((entries) => {
      for (const entry of entries) {
        if (!entry.isIntersecting) {
          continue;
        }
        observer.unobserve(entry.target);
        const atlasUrl = entry.target.dataset.atlasUrl;
        if (atlasUrl) {
          ensureMappingAtlas(atlasUrl);
        }
      }
    }, {
      root: elements.mappingFrameList,
      rootMargin: "0px",
      threshold: 0,
    });
    state.mappingAtlasObserver = observer;
    for (const thumbnail of thumbnails) {
      observer.observe(thumbnail);
    }
  }

  function filteredMappingPairs(allPairs = allMappingPairs()) {
    const query = state.mappingSearch.trim().toLowerCase();
    if (!query) {
      return allPairs;
    }
    return allPairs.filter((pair) => {
      const left = mappingItem("left", pair.leftId);
      const unmapped = isMappingPairUnmapped(pair);
      const right = unmapped ? null : mappingItem("right", pair.rightId);
      const external = pair.externalMapping
        || externalMappingForFrame(pair.leftId, pair.leftFrameIndex);
      const externalNames = externalMappingNames(external);
      return [
        left?.name,
        right?.name,
        mappingFrameLabel(left, pair.leftFrameIndex),
        right
          ? mappingFrameLabel(right, pair.rightFrameIndex)
          : external
            ? `已被 ${externalNames} 映射 其他映射`
            : "未映射 unmapped",
        externalNames,
        external?.sourceName,
        mappingModeLabel(pair),
      ].some((value) => String(value || "").toLowerCase().includes(query));
    });
  }

  function mappingPairGroup(pair) {
    const left = mappingItem("left", pair.leftId);
    const right = isMappingPairUnmapped(pair)
      ? null
      : mappingItem("right", pair.rightId);
    const isDef = Boolean(
      left?.animation
      || String(left?.extension || "").toLowerCase() === "def"
    );
    if (isDef) {
      return {
        key: `def:${left.id}`,
        kind: "def",
        targetPath: left.name,
        sourceNames: new Set(right?.name ? [right.name] : []),
      };
    }
    return {
      key: `image:${mappingPairKey(pair)}`,
      kind: "images",
    };
  }

  function groupedMappingPairs(pairs) {
    const groups = new Map();
    for (const pair of pairs) {
      const info = mappingPairGroup(pair);
      let group = groups.get(info.key);
      if (!group) {
        group = { ...info, pairs: [] };
        groups.set(info.key, group);
      }
      group.pairs.push(pair);
      const right = isMappingPairUnmapped(pair)
        ? null
        : mappingItem("right", pair.rightId);
      if (group.kind === "def" && right?.name) {
        group.sourceNames.add(right.name);
      }
    }
    return [...groups.values()].map((group) => {
      if (group.kind !== "def") {
        return group;
      }
      return {
        ...group,
        sourceNames: [...group.sourceNames].sort((left, right) =>
          left.localeCompare(right)
        ),
      };
    });
  }

  function mappingTableCell(text, className) {
    const cell = document.createElement("span");
    cell.className = `mapping-table-cell ${className}`.trim();
    cell.textContent = text;
    cell.title = text;
    return cell;
  }

  function jumpToMappingItem(item, frameIndex = null) {
    if (!item) {
      return;
    }
    const parsedFrame =
      frameIndex !== null && frameIndex !== undefined && frameIndex !== ""
        ? Number(frameIndex)
        : null;
    handleIncomingJumpTarget({
      resourcePath: item.resourcePath || "",
      localPath: item.localPath || "",
      sourcePath: item.sourcePath || "",
      name: item.name || "",
      ext: item.extension || "",
      frame:
        Number.isInteger(parsedFrame) && parsedFrame >= 0
          ? parsedFrame
          : null,
      nonce: "",
    });
  }

  function createMappingFrameRow(pair, { image = false } = {}) {
    const left = mappingItem("left", pair.leftId);
    const unmapped = isMappingPairUnmapped(pair);
    const right = unmapped ? null : mappingItem("right", pair.rightId);
    const external = pair.externalMapping
      || externalMappingForFrame(pair.leftId, pair.leftFrameIndex);
    const externalNames = externalMappingNames(external);
    const isExternalOnly = unmapped && Boolean(external);
    const isConflict = !unmapped && Boolean(external);
    const pairKey = mappingPairKey(pair);
    const row = document.createElement("button");
    row.type = "button";
    row.className = "mapping-frame-row";
    row.dataset.pairKey = pairKey;
    row.classList.toggle("image-pair", image);
    row.classList.toggle("unmapped", unmapped && !isExternalOnly);
    row.classList.toggle("external-mapped", isExternalOnly);
    row.classList.toggle("mapping-conflict", isConflict);
    row.classList.toggle("active", pairKey === state.selectedPairKey);
    const externalSourceCell = () => {
      const cell = mappingTableCell(
        t("mapping.mappedBy", { names: externalNames }),
        "path-span source-path mapping-external-cell"
      );
      cell.title = external?.sourceName
        ? t("mapping.mappedInOtherSourceTitle", {
          names: externalNames,
          source: external.sourceName,
        })
        : t("mapping.mappedInOtherTitle", { names: externalNames });
      return cell;
    };
    if (image) {
      row.append(
        mappingTableCell(left?.name || "", "path-frame-span target-path"),
        mappingThumbnailCell("left", left, pair.leftFrameIndex, "target-pic")
      );
      if (isExternalOnly) {
        row.append(externalSourceCell());
      } else if (unmapped) {
        row.append(
          mappingTableCell(t("mapping.unmapped"), "path-span source-path mapping-unmapped-cell")
        );
      } else {
        row.append(
          mappingTableCell(right?.name || "", "path-frame-span source-path"),
          mappingThumbnailCell("right", right, pair.rightFrameIndex, "source-pic")
        );
      }
    } else {
      row.append(
        mappingTableCell("", "target-path"),
        mappingTableCell(
          mappingFrameLabel(left, pair.leftFrameIndex),
          "target-frame"
        ),
        mappingThumbnailCell("left", left, pair.leftFrameIndex, "target-pic")
      );
      if (isExternalOnly) {
        row.append(externalSourceCell());
      } else if (unmapped) {
        row.append(
          mappingTableCell(t("mapping.unmapped"), "path-span source-path mapping-unmapped-cell")
        );
      } else {
        row.append(
          mappingTableCell("", "source-path"),
          mappingTableCell(
            mappingFrameLabel(right, pair.rightFrameIndex),
            "source-frame"
          ),
          mappingThumbnailCell("right", right, pair.rightFrameIndex, "source-pic")
        );
      }
    }
    row.append(
      mappingTableCell(
        isConflict
          ? t("mapping.duplicatePrefix", { names: externalNames })
          : isExternalOnly
            ? (external?.sourceName || t("mapping.otherMapping"))
            : unmapped
              ? "—"
              : mappingModeLabel(pair),
        `mode mapping-mode-cell${
          isConflict
            ? " mapping-conflict-cell"
            : isExternalOnly
              ? " mapping-external-cell"
              : unmapped
                ? " mapping-unmapped-cell"
                : ""
        }`
      )
    );
    row.addEventListener("click", () => {
      selectMappingPair(pair, { focus: true });
    });
    row.addEventListener("dblclick", (event) => {
      const clickedSource = Boolean(
        event.target instanceof Element
        && event.target.closest(".source-path, .source-frame, .source-pic")
      );
      if (clickedSource && isExternalOnly && external?.mappingName) {
        void loadMappingData(external.mappingName, true);
        return;
      }
      if (clickedSource && !unmapped && right) {
        jumpToMappingItem(right, pair.rightFrameIndex);
        return;
      }
      jumpToMappingItem(left, pair.leftFrameIndex);
    });
    return row;
  }

  function mappingThumbnailCell(side, item, frameIndex, className) {
    const cell = mappingTableCell("", `${className} mapping-pic-cell`);
    const thumbnail = document.createElement("span");
    thumbnail.className = "mapping-atlas-thumb";
    thumbnail.setAttribute("aria-hidden", "true");
    const atlas = mappingAtlasInfo(item, frameIndex);
    if (atlas.atlasUrl) {
      thumbnail.dataset.atlasUrl = atlas.atlasUrl;
    }
    Object.assign(thumbnail.style, atlas.style);
    cell.append(thumbnail);
    return cell;
  }

  function focusSelectedMappingFrame(scrollBlock = "nearest") {
    requestAnimationFrame(() => {
      const active = elements.mappingFrameList.querySelector(
        ".mapping-frame-row.active"
      );
      if (!active) {
        return;
      }
      active.focus({ preventScroll: true });
      active.scrollIntoView({ block: scrollBlock });
    });
  }

  function selectMappingPair(
    pair,
    { focus = false, scrollBlock = "nearest" } = {}
  ) {
    if (!pair) {
      return;
    }
    state.selectedPairKey = mappingPairKey(pair);
    if (state.mappingLoadedName) {
      rememberSelectedPairForMapping(
        state.mappingLoadedName,
        state.selectedPairKey
      );
    }
    for (const row of elements.mappingFrameList.querySelectorAll(
      ".mapping-frame-row"
    )) {
      row.classList.toggle(
        "active",
        row.dataset.pairKey === state.selectedPairKey
      );
    }
    renderMappingPreview();
    scheduleViewStateSave();
    if (focus) {
      focusSelectedMappingFrame(scrollBlock);
    }
  }

  function renderMappingFrames() {
    elements.mappingFrameList.replaceChildren();
    disconnectMappingAtlasObserver();
    const mappingName = state.mappingData?.mappingName
      || state.mappingLoadedName
      || state.selectedMappingName;
    elements.mappingFramesTitle.textContent = mappingName || t("mapping.framesHeading");
    if (state.mappingLoading) {
      elements.mappingPairCount.textContent = t("common.loading");
      const loading = document.createElement("div");
      loading.className = "empty-state";
      loading.textContent = t("mapping.loadingFrames");
      elements.mappingFrameList.append(loading);
      return;
    }
    if (!state.mappingData) {
      elements.mappingPairCount.textContent = "";
      const empty = document.createElement("div");
      empty.className = "empty-state";
      empty.textContent = state.selectedMappingName
        ? t("mapping.selectLoadHint")
        : t("mapping.noMappingSelected");
      elements.mappingFrameList.append(empty);
      return;
    }
    const allPairs = allMappingPairs();
    const pairs = filteredMappingPairs(allPairs);
    const mappedTotal = allPairs.filter(
      (pair) => !isMappingPairUnmapped(pair)
    ).length;
    const externalTotal = allPairs.filter(
      (pair) => isMappingPairUnmapped(pair) && Boolean(pair.externalMapping)
    ).length;
    elements.mappingPairCount.textContent =
      mappedTotal === allPairs.length
        ? t("mapping.framesCount", { visible: pairs.length, total: allPairs.length })
        : externalTotal > 0
          ? t("mapping.framesCountMappedExternal", {
            visible: pairs.length,
            total: allPairs.length,
            mapped: mappedTotal,
            external: externalTotal,
          })
          : t("mapping.framesCountMapped", {
            visible: pairs.length,
            total: allPairs.length,
            mapped: mappedTotal,
          });
    if (!pairs.length) {
      const empty = document.createElement("div");
      empty.className = "empty-state";
      empty.textContent = state.mappingSearch
        ? t("mapping.noSearchMatch")
        : t("mapping.noPairs");
      elements.mappingFrameList.append(empty);
      return;
    }
    for (const group of groupedMappingPairs(pairs)) {
      if (group.kind === "def") {
        const heading = document.createElement("div");
        heading.className = "mapping-frame-group def";
        const sourceLabel = group.sourceNames.length === 0
          ? t("mapping.unmapped")
          : group.sourceNames.length === 1
            ? group.sourceNames[0]
            : t("mapping.groupSourceFiles", { count: group.sourceNames.length });
        const sourceCell = mappingTableCell(
          sourceLabel,
          "path-span source-path mapping-group-path"
        );
        sourceCell.title = group.sourceNames.length
          ? group.sourceNames.join(", ")
          : t("mapping.unmapped");
        const mappedInGroup = group.pairs.filter(
          (pair) => !isMappingPairUnmapped(pair)
        ).length;
        const externalInGroup = group.pairs.filter(
          (pair) => isMappingPairUnmapped(pair) && Boolean(pair.externalMapping)
        ).length;
        const countLabel = mappedInGroup === group.pairs.length
          ? (group.pairs.length === 1
            ? t("mapping.groupFramesSingle")
            : t("mapping.groupFramesMulti", { count: group.pairs.length }))
          : externalInGroup > 0
            ? `${mappedInGroup} (+${externalInGroup}) / ${group.pairs.length}`
            : t("mapping.groupMappedCount", {
              mapped: mappedInGroup,
              total: group.pairs.length,
            });
        heading.append(
          mappingTableCell(
            group.targetPath,
            "path-span target-path mapping-group-path"
          ),
          sourceCell,
          mappingTableCell(countLabel, "mapping-group-count")
        );
        const groupLeft = mappingItem("left", group.pairs[0]?.leftId);
        const uniqueSourceIds = new Set();
        for (const pair of group.pairs) {
          if (!isMappingPairUnmapped(pair)) {
            uniqueSourceIds.add(Number(pair.rightId));
          }
        }
        const singleGroupRight = uniqueSourceIds.size === 1
          ? mappingItem("right", [...uniqueSourceIds][0])
          : null;
        heading.addEventListener("dblclick", (event) => {
          const clickedSource = Boolean(
            event.target instanceof Element
            && event.target.closest(".source-path")
          );
          if (clickedSource && singleGroupRight) {
            jumpToMappingItem(singleGroupRight, null);
            return;
          }
          jumpToMappingItem(groupLeft, null);
        });
        elements.mappingFrameList.append(heading);
      }

      for (const pair of group.pairs) {
        elements.mappingFrameList.append(
          createMappingFrameRow(pair, { image: group.kind === "images" })
        );
      }
    }
    observeMappingAtlasThumbnails();
    requestAnimationFrame(syncMappingTableScrollbar);
  }

  function mappingPreviewUrl(variant, item, frameIndex) {
    return imageApiUrl(item, frameIndex, { variant });
  }

  async function fetchMappingHdInfo(item, frameIndex) {
    const url = imageApiUrl(item, frameIndex, { variant: "hd-info" });
    if (!url) {
      return { available: false, scale: 0, scales: [], updatedAt: 0 };
    }
    try {
      const response = await fetch(url);
      if (!response.ok) {
        return { available: false, scale: 0, scales: [], updatedAt: 0 };
      }
      const payload = await response.json().catch(() => null);
      if (!payload || payload.ok === false || !payload.available) {
        return { available: false, scale: 0, scales: [], updatedAt: 0 };
      }
      return {
        available: true,
        scale: Number(payload.scale || 0),
        scales: Array.isArray(payload.scales) ? payload.scales : [],
        updatedAt: Number(payload.updatedAt || 0),
      };
    } catch {
      return { available: false, scale: 0, scales: [], updatedAt: 0 };
    }
  }

  function openStandaloneImagePopup(src, title) {
    if (!src) {
      return;
    }
    const previewWindow = window.open("", "_blank");
    if (!previewWindow) {
      return;
    }
    previewWindow.document.title = title || t("preview.hdPopoutTitle");
    const style = previewWindow.document.createElement("style");
    style.textContent =
      "html,body{margin:0;height:100%;background:#20262d}body{display:flex;overflow:auto}img{display:block;flex:none;margin:auto;max-width:none;image-rendering:auto;outline:1px solid rgba(255,255,255,0.35)}";
    previewWindow.document.head.append(style);
    const popupImage = previewWindow.document.createElement("img");
    popupImage.src = src;
    popupImage.alt = title || t("preview.hdPopoutTitle");
    previewWindow.document.body.append(popupImage);
  }

  function attachMappingTargetHdOverlay({
    leftFigure,
    leftLabel,
    targetHdInfo,
    targetHdSource,
    hdMode,
  }) {
    if (
      !targetHdInfo.available
      || !targetHdSource
      || hdMode === "original"
      || hdMode === "side-by-side"
    ) {
      return;
    }
    const surface = leftFigure.querySelector(".mapping-preview-surface");
    const baseImage = surface?.querySelector("img");
    if (!surface || !baseImage) {
      return;
    }

    const hdImage = document.createElement("img");
    hdImage.className = "mapping-preview-hd-image";
    hdImage.src = targetHdSource;
    hdImage.alt = `${leftLabel} HD`;
    hdImage.draggable = false;
    surface.append(hdImage);

    const updateCaptionWithHd = () => {
      if (!hdImage.naturalWidth || !hdImage.naturalHeight) {
        return;
      }
      leftFigure.dataset.hdResolutionLabel =
        `HD ${hdImage.naturalWidth} × ${hdImage.naturalHeight}`;
      const resEl = leftFigure._resolutionElement;
      if (resEl) {
        const w = Number(leftFigure.dataset.resolutionWidth || 0);
        const h = Number(leftFigure.dataset.resolutionHeight || 0);
        if (w && h) {
          setMappingPreviewResolution(leftFigure, w, h);
        } else {
          resEl.textContent = leftFigure.dataset.hdResolutionLabel;
        }
      }
    };
    if (hdImage.complete) {
      updateCaptionWithHd();
    } else {
      hdImage.addEventListener("load", updateCaptionWithHd, { once: true });
    }

    const canvas = leftFigure.querySelector(".mapping-preview-canvas");
    if (canvas) {
      canvas.addEventListener("dblclick", (event) => {
        if (event.target.closest(".mapping-target-split-divider")) {
          return;
        }
        openStandaloneImagePopup(targetHdSource, `${leftLabel} HD`);
      });
    }

    if (hdMode === "hd") {
      baseImage.style.opacity = "0";
      hdImage.style.clipPath = "none";
      return;
    }

    const divider = document.createElement("div");
    divider.className = "mapping-target-split-divider";
    divider.setAttribute("role", "slider");
    divider.setAttribute("aria-label", t("mapping.splitDividerAria"));
    divider.setAttribute("aria-valuemin", "0");
    divider.setAttribute("aria-valuemax", "100");
    divider.tabIndex = 0;
    divider.title = t("mapping.splitDividerTitle");

    const applyPercent = (rawPercent) => {
      const percent = Math.min(100, Math.max(0, Number(rawPercent)));
      persisted.mappingPreviewSplitPercent = percent;
      baseImage.style.clipPath = `inset(0 ${100 - percent}% 0 0)`;
      hdImage.style.clipPath = `inset(0 0 0 ${percent}%)`;
      divider.style.left = `${percent}%`;
      divider.setAttribute("aria-valuenow", percent.toFixed(0));
    };

    applyPercent(persisted.mappingPreviewSplitPercent ?? 50);

    let dragPointerId = null;
    const updateFromClientX = (clientX) => {
      const rect = surface.getBoundingClientRect();
      if (rect.width <= 0) {
        return;
      }
      const nextPercent = ((clientX - rect.left) / rect.width) * 100;
      applyPercent(nextPercent);
    };
    divider.addEventListener("pointerdown", (event) => {
      if (event.button !== 0) {
        return;
      }
      event.preventDefault();
      event.stopPropagation();
      dragPointerId = event.pointerId;
      divider.classList.add("dragging");
      divider.setPointerCapture?.(event.pointerId);
      updateFromClientX(event.clientX);
    });
    divider.addEventListener("pointermove", (event) => {
      if (dragPointerId !== event.pointerId) {
        return;
      }
      event.preventDefault();
      event.stopPropagation();
      updateFromClientX(event.clientX);
    });
    const finishSplitDrag = (event) => {
      if (dragPointerId !== event.pointerId) {
        return;
      }
      event.stopPropagation();
      dragPointerId = null;
      divider.classList.remove("dragging");
      if (divider.hasPointerCapture?.(event.pointerId)) {
        divider.releasePointerCapture(event.pointerId);
      }
      scheduleLayoutSave();
    };
    divider.addEventListener("pointerup", finishSplitDrag);
    divider.addEventListener("pointercancel", finishSplitDrag);
    divider.addEventListener("dblclick", (event) => {
      event.preventDefault();
      event.stopPropagation();
      applyPercent(50);
      scheduleLayoutSave();
    });
    divider.addEventListener("keydown", (event) => {
      if (event.key !== "ArrowLeft" && event.key !== "ArrowRight") {
        return;
      }
      event.preventDefault();
      const step = event.shiftKey ? 10 : 2;
      const current = Number(persisted.mappingPreviewSplitPercent ?? 50);
      applyPercent(current + (event.key === "ArrowRight" ? step : -step));
      scheduleLayoutSave();
    });

    surface.append(divider);
  }

  function syncMappingHdModeButtons(hasTargetHd, activeMode) {
    if (elements.mappingPreviewHdModes) {
      elements.mappingPreviewHdModes.hidden = !hasTargetHd;
    }
    for (const button of elements.mappingPreviewHdButtons || []) {
      const mode = button.dataset.mappingHdMode;
      button.disabled = !hasTargetHd;
      button.classList.toggle("active", hasTargetHd && mode === activeMode);
    }
  }

  function cachedMappingPreviewImage(source) {
    if (!source) {
      return Promise.resolve("");
    }
    let entry = state.mappingPreviewImageCache.get(source);
    if (entry) {
      return entry.promise;
    }
    entry = { url: "", promise: null };
    entry.promise = fetch(source)
      .then((response) => {
        if (!response.ok) {
          throw new Error(`HTTP ${response.status}`);
        }
        return response.blob();
      })
      .then((blob) => {
        if (!blob.size) {
          throw new Error("Empty image response.");
        }
        entry.url = URL.createObjectURL(blob);
        return entry.url;
      })
      .catch(() => source);
    state.mappingPreviewImageCache.set(source, entry);
    return entry.promise;
  }

  function mappingPreviewFit(pair) {
    const process = pair?.process;
    const algorithm = String(process?.algorithm || "").trim();
    const cutout = String(process?.cutout || "").trim().toUpperCase();
    const explicitFit = String(process?.fit || "").trim();
    if (algorithm === "special.adventure-frame") {
      return { mode: "fill", label: "ADVENTURE FIT" };
    }
    if (!explicitFit && algorithm === "special.upscale-crop-fit") {
      return { mode: "cover", label: "CROP FIT" };
    }
    if (
      !explicitFit
      && process?.crop
      && typeof process.crop === "object"
    ) {
      return { mode: "fill", label: "CROP" };
    }
    if (!explicitFit && algorithm === "special.foreground" && cutout !== "MANUAL") {
      const rule = String(process?.metadata?.rule || "").trim().toLowerCase();
      if (rule === "imrl" || rule === "ilck") {
        if (process?.metadata?.preserveAspectRatio === true) {
          return { mode: "contain", label: "ASPECT FIT" };
        }
        return { mode: "width-fit", label: "WIDTH FIT" };
      }
    }
    const configured = explicitFit || "ASPECT_FIT";
    const normalized = configured
      .toUpperCase()
      .replaceAll("-", "_")
      .replaceAll(" ", "_");
    if (normalized === "STRETCH" || normalized === "FILL") {
      return { mode: "fill", label: "STRETCH" };
    }
    if (normalized === "WIDTH_FIT" || normalized === "FIT_WIDTH") {
      return { mode: "width-fit", label: "WIDTH FIT" };
    }
    if (
      normalized === "COVER"
      || normalized === "CROP"
      || normalized === "CROP_FIT"
    ) {
      return { mode: "cover", label: "COVER" };
    }
    if (
      typeof process?.trim === "number"
      && Number.isInteger(process.trim)
      && process.trim >= 0
      && process.trim <= 255
    ) {
      return { mode: "contain", label: "TRIM FIT" };
    }
    return { mode: "contain", label: "ASPECT FIT" };
  }

  function mappingProcessHasGeometry(process) {
    return Boolean(
      process
      && (
        process.algorithm === "special.adventure-frame"
        || process.flipX === true
        || (
          process.trim !== undefined
          && process.trim !== null
          && process.trim !== false
        )
        || (process.crop && typeof process.crop === "object")
      )
    );
  }

  function mappingProcessCropRect(image, process) {
    const width = image.naturalWidth;
    const height = image.naturalHeight;
    const crop = process?.crop;
    if (crop && typeof crop === "object") {
      const x = Math.max(0, Math.trunc(Number(crop.x)));
      const y = Math.max(0, Math.trunc(Number(crop.y)));
      const cropWidth = Math.trunc(Number(crop.width));
      const cropHeight = Math.trunc(Number(crop.height));
      if (
        Number.isFinite(x)
        && Number.isFinite(y)
        && Number.isFinite(cropWidth)
        && Number.isFinite(cropHeight)
        && cropWidth > 0
        && cropHeight > 0
        && x < width
        && y < height
      ) {
        return {
          x,
          y,
          width: Math.min(cropWidth, width - x),
          height: Math.min(cropHeight, height - y),
        };
      }
    }
    if (
      process?.trim !== undefined
      && process.trim !== null
      && process.trim !== false
    ) {
      const threshold = Math.max(
        0,
        Math.min(255, Math.trunc(Number(process.trim)))
      );
      if (Number.isFinite(threshold)) {
        const probe = document.createElement("canvas");
        probe.width = width;
        probe.height = height;
        const context = probe.getContext("2d", {
          willReadFrequently: true,
        });
        context.drawImage(image, 0, 0);
        const pixels = context.getImageData(0, 0, width, height).data;
        let left = width;
        let top = height;
        let right = -1;
        let bottom = -1;
        for (let y = 0; y < height; ++y) {
          for (let x = 0; x < width; ++x) {
            if (pixels[(y * width + x) * 4 + 3] <= threshold) {
              continue;
            }
            left = Math.min(left, x);
            top = Math.min(top, y);
            right = Math.max(right, x);
            bottom = Math.max(bottom, y);
          }
        }
        if (right >= left && bottom >= top) {
          return {
            x: left,
            y: top,
            width: right - left + 1,
            height: bottom - top + 1,
          };
        }
      }
    }
    return { x: 0, y: 0, width, height };
  }

  function loadPreviewImageElement(source) {
    return new Promise((resolve) => {
      if (!source) {
        resolve(null);
        return;
      }
      const img = new Image();
      const finish = () => {
        resolve(img.naturalWidth && img.naturalHeight ? img : null);
      };
      img.addEventListener("load", finish, { once: true });
      img.addEventListener("error", () => resolve(null), { once: true });
      img.src = source;
    });
  }

  function extractPreviewPixels(image, flipX = false) {
    const width = image.naturalWidth;
    const height = image.naturalHeight;
    if (!width || !height) {
      return null;
    }
    const probe = document.createElement("canvas");
    probe.width = width;
    probe.height = height;
    const context = probe.getContext("2d", { willReadFrequently: true });
    if (flipX) {
      context.translate(width, 0);
      context.scale(-1, 1);
    }
    context.drawImage(image, 0, 0);
    return {
      width,
      height,
      data: context.getImageData(0, 0, width, height).data,
    };
  }

  function detectStraightBlackBorderFromImage(image) {
    const probe = extractPreviewPixels(image, false);
    if (!probe) {
      return null;
    }
    const { width, height, data } = probe;
    const alphaThreshold = 128;
    const colorThreshold = 24;
    let bx0 = width;
    let by0 = height;
    let bx1 = 0;
    let by1 = 0;
    for (let y = 0; y < height; ++y) {
      for (let x = 0; x < width; ++x) {
        if (data[(y * width + x) * 4 + 3] < alphaThreshold) {
          continue;
        }
        if (x < bx0) bx0 = x;
        if (y < by0) by0 = y;
        if (x + 1 > bx1) bx1 = x + 1;
        if (y + 1 > by1) by1 = y + 1;
      }
    }
    if (bx1 <= bx0 || by1 <= by0) {
      return null;
    }
    const boxWidth = bx1 - bx0;
    const boxHeight = by1 - by0;
    if (boxWidth < 3 || boxHeight < 3) {
      return null;
    }
    const isBlackPixel = (x, y) => {
      const offset = (y * width + x) * 4;
      return data[offset + 3] >= alphaThreshold
        && data[offset] <= colorThreshold
        && data[offset + 1] <= colorThreshold
        && data[offset + 2] <= colorThreshold;
    };
    const isBlackRow = (y) => {
      for (let x = bx0; x < bx1; ++x) {
        if (!isBlackPixel(x, y)) return false;
      }
      return true;
    };
    const isBlackColumn = (x) => {
      for (let y = by0; y < by1; ++y) {
        if (!isBlackPixel(x, y)) return false;
      }
      return true;
    };
    const maxHorizontal = Math.floor(boxWidth / 3);
    const maxVertical = Math.floor(boxHeight / 3);
    let top = 0;
    while (top < maxVertical && isBlackRow(by0 + top)) top += 1;
    let bottom = 0;
    while (bottom < maxVertical && top + bottom < boxHeight && isBlackRow(by1 - 1 - bottom)) bottom += 1;
    let left = 0;
    while (left < maxHorizontal && isBlackColumn(bx0 + left)) left += 1;
    let right = 0;
    while (right < maxHorizontal && left + right < boxWidth && isBlackColumn(bx1 - 1 - right)) right += 1;
    if (left + right >= boxWidth || top + bottom >= boxHeight) {
      return null;
    }
    const hasBorder = left > 0 || right > 0 || top > 0 || bottom > 0;
    return hasBorder
      ? {
        width,
        height,
        boundsLeft: bx0,
        boundsTop: by0,
        boundsRight: bx1,
        boundsBottom: by1,
        left,
        right,
        top,
        bottom,
      }
      : null;
  }

  function updateMappingBlackBorderOverlay(
    rightSurface,
    cropOverlay,
    showCropWindow,
    leftImage
  ) {
    if (!rightSurface) {
      return;
    }
    const existing = rightSurface.querySelectorAll(".mapping-black-border-overlay");
    for (const node of existing) {
      node.remove();
    }
    if (!cropOverlay?.pair?.process?.keepBlackBorder || !leftImage?.complete) {
      return;
    }
    if (cropOverlay.cachedBlackBorder === undefined) {
      cropOverlay.cachedBlackBorder = detectStraightBlackBorderFromImage(leftImage);
    }
    const border = cropOverlay.cachedBlackBorder;
    if (!border) {
      return;
    }
    const host = showCropWindow && cropOverlay.window
      ? cropOverlay.window
      : rightSurface;
    const overlay = document.createElement("div");
    overlay.className = "mapping-black-border-overlay";
    overlay.setAttribute("aria-hidden", "true");
    const bx0 = (border.boundsLeft / border.width) * 100;
    const by0 = (border.boundsTop / border.height) * 100;
    const bw = ((border.boundsRight - border.boundsLeft) / border.width) * 100;
    const bh = ((border.boundsBottom - border.boundsTop) / border.height) * 100;
    const addStrip = (left, top, width, height) => {
      const strip = document.createElement("span");
      strip.className = "mapping-black-border-strip";
      strip.style.left = `${left}%`;
      strip.style.top = `${top}%`;
      strip.style.width = `${width}%`;
      strip.style.height = `${height}%`;
      overlay.append(strip);
    };
    if (border.top > 0) {
      addStrip(bx0, by0, bw, (border.top / border.height) * 100);
    }
    if (border.bottom > 0) {
      addStrip(
        bx0,
        ((border.boundsBottom - border.bottom) / border.height) * 100,
        bw,
        (border.bottom / border.height) * 100
      );
    }
    if (border.left > 0) {
      addStrip(bx0, by0, (border.left / border.width) * 100, bh);
    }
    if (border.right > 0) {
      addStrip(
        ((border.boundsRight - border.right) / border.width) * 100,
        by0,
        (border.right / border.width) * 100,
        bh
      );
    }
    host.append(overlay);
  }

  function alphaBoundsFromPixels(data, width, height, threshold) {
    let left = width;
    let top = height;
    let right = -1;
    let bottom = -1;
    for (let y = 0; y < height; ++y) {
      for (let x = 0; x < width; ++x) {
        if (data[(y * width + x) * 4 + 3] <= threshold) {
          continue;
        }
        if (x < left) left = x;
        if (y < top) top = y;
        if (x > right) right = x;
        if (y > bottom) bottom = y;
      }
    }
    if (right < left || bottom < top) {
      return null;
    }
    return {
      x: left,
      y: top,
      width: right - left + 1,
      height: bottom - top + 1,
    };
  }

  function unitePreviewRects(lhs, rhs) {
    if (!lhs) return rhs;
    if (!rhs) return lhs;
    const left = Math.min(lhs.x, rhs.x);
    const top = Math.min(lhs.y, rhs.y);
    const right = Math.max(lhs.x + lhs.width, rhs.x + rhs.width);
    const bottom = Math.max(lhs.y + lhs.height, rhs.y + rhs.height);
    return { x: left, y: top, width: right - left, height: bottom - top };
  }

  function creatureBodyBoundsFromPixels(data, width, height) {
    let threshold = 200;
    let bounds = alphaBoundsFromPixels(data, width, height, threshold);
    if (!bounds) {
      threshold = 16;
      bounds = alphaBoundsFromPixels(data, width, height, threshold);
    }
    if (!bounds) {
      threshold = 0;
      bounds = alphaBoundsFromPixels(data, width, height, threshold);
    }
    if (!bounds) {
      return null;
    }
    const bw = bounds.width;
    const bh = bounds.height;
    const visited = new Uint8Array(bw * bh);
    const components = [];
    let largestArea = 0;
    let largestRect = null;
    const stack = [];
    for (let y = 0; y < bh; ++y) {
      for (let x = 0; x < bw; ++x) {
        const start = y * bw + x;
        if (visited[start]) continue;
        const ix = bounds.x + x;
        const iy = bounds.y + y;
        if (data[(iy * width + ix) * 4 + 3] <= threshold) continue;
        let area = 0;
        let minX = ix;
        let minY = iy;
        let maxX = ix;
        let maxY = iy;
        stack.length = 0;
        stack.push(start);
        visited[start] = 1;
        while (stack.length) {
          const pos = stack.pop();
          const px = pos % bw;
          const py = (pos - px) / bw;
          const cx = bounds.x + px;
          const cy = bounds.y + py;
          if (cx < minX) minX = cx;
          if (cy < minY) minY = cy;
          if (cx > maxX) maxX = cx;
          if (cy > maxY) maxY = cy;
          area += 1;
          for (let dy = -1; dy <= 1; ++dy) {
            for (let dx = -1; dx <= 1; ++dx) {
              if (dx === 0 && dy === 0) continue;
              const nx = px + dx;
              const ny = py + dy;
              if (nx < 0 || nx >= bw || ny < 0 || ny >= bh) continue;
              const next = ny * bw + nx;
              if (visited[next]) continue;
              const ncx = bounds.x + nx;
              const ncy = bounds.y + ny;
              if (data[(ncy * width + ncx) * 4 + 3] <= threshold) continue;
              visited[next] = 1;
              stack.push(next);
            }
          }
        }
        const rect = {
          x: minX,
          y: minY,
          width: maxX - minX + 1,
          height: maxY - minY + 1,
        };
        components.push({ area, rect });
        if (area > largestArea) {
          largestArea = area;
          largestRect = rect;
        }
      }
    }
    const minArea = Math.max(4, Math.floor(largestArea / 20));
    let combined = null;
    for (const component of components) {
      if (component.area >= minArea) {
        combined = unitePreviewRects(combined, component.rect);
      }
    }
    return combined || largestRect;
  }

  function adventureFrameTransformForPair(pair, leftImage, rightImage) {
    const flipX = pair.process?.flipX === true;
    const cacheKey =
      `${state.mappingLoadRevision}:${pair.leftId}:${pair.rightId}:${flipX ? 1 : 0}`;
    const cached = state.adventureFrameTransformCache.get(cacheKey);
    if (cached) {
      return cached;
    }
    const promise = (async () => {
      const leftItem = mappingItem("left", pair.leftId);
      const rightItem = mappingItem("right", pair.rightId);
      const groupPairs = (state.mappingData?.pairs || []).filter(
        (candidate) => (
          Number(candidate.leftId) === Number(pair.leftId)
          && Number(candidate.rightId) === Number(pair.rightId)
        )
      );
      const sourceStats = new Map();
      for (const candidate of groupPairs) {
        const rf = Number(candidate.rightFrameIndex);
        const lf = Number(candidate.leftFrameIndex);
        const entry = sourceStats.get(rf);
        if (!entry) {
          sourceStats.set(rf, { count: 1, firstLeft: lf });
        } else {
          entry.count += 1;
          if (lf < entry.firstLeft) {
            entry.firstLeft = lf;
          }
        }
      }
      let refRightFrame = Number(pair.rightFrameIndex);
      let refLeftFrame = Number(pair.leftFrameIndex);
      let bestCount = -1;
      for (const [rf, stats] of sourceStats.entries()) {
        if (
          stats.count > bestCount
          || (stats.count === bestCount && stats.firstLeft < refLeftFrame)
        ) {
          bestCount = stats.count;
          refRightFrame = rf;
          refLeftFrame = stats.firstLeft;
        }
      }
      const loadFrame = async (item, frameIndex, fallback) => {
        if (!item) return fallback;
        const url = await cachedMappingPreviewImage(
          mappingPreviewUrl("original", item, frameIndex)
        );
        return (await loadPreviewImageElement(url)) || fallback;
      };
      const refLeft = Number(pair.leftFrameIndex) === refLeftFrame
        ? leftImage
        : await loadFrame(leftItem, refLeftFrame, leftImage);
      const refRight = Number(pair.rightFrameIndex) === refRightFrame
        ? rightImage
        : await loadFrame(rightItem, refRightFrame, rightImage);
      const refGuidePixels = extractPreviewPixels(refLeft, false);
      const refSourcePixels = extractPreviewPixels(refRight, flipX);
      if (!refGuidePixels || !refSourcePixels) {
        return null;
      }
      const refGuideBody = creatureBodyBoundsFromPixels(
        refGuidePixels.data,
        refGuidePixels.width,
        refGuidePixels.height
      );
      const refSourceBody = creatureBodyBoundsFromPixels(
        refSourcePixels.data,
        refSourcePixels.width,
        refSourcePixels.height
      );
      if (!refGuideBody || !refSourceBody) {
        return null;
      }
      let baseScale = Math.min(
        refGuideBody.width / refSourceBody.width,
        refGuideBody.height / refSourceBody.height
      );
      let guideAnchorX = refGuideBody.x + refGuideBody.width / 2;
      let guideAnchorY = refGuideBody.y + refGuideBody.height;
      const sourceAnchorX = refSourceBody.x + refSourceBody.width / 2;
      const sourceAnchorY = refSourceBody.y + refSourceBody.height;

      let unionBody = refSourceBody;
      for (const rf of sourceStats.keys()) {
        if (rf === refRightFrame) continue;
        const frameImg = rf === Number(pair.rightFrameIndex)
          ? rightImage
          : await loadFrame(rightItem, rf, null);
        if (!frameImg) continue;
        if (
          frameImg.naturalWidth !== refSourcePixels.width
          || frameImg.naturalHeight !== refSourcePixels.height
        ) {
          continue;
        }
        const framePixels = extractPreviewPixels(frameImg, flipX);
        if (!framePixels) continue;
        const frameBody = creatureBodyBoundsFromPixels(
          framePixels.data,
          framePixels.width,
          framePixels.height
        );
        if (frameBody) {
          unionBody = unitePreviewRects(unionBody, frameBody);
        }
      }
      const guideWidth = refGuidePixels.width;
      const guideHeight = refGuidePixels.height;
      const maxFittingScale = Math.min(
        guideWidth / unionBody.width,
        guideHeight / unionBody.height
      );
      if (baseScale > maxFittingScale) {
        baseScale = maxFittingScale;
      }
      const mappedLeft =
        guideAnchorX + (unionBody.x - sourceAnchorX) * baseScale;
      const mappedRight =
        guideAnchorX + (unionBody.x + unionBody.width - sourceAnchorX) * baseScale;
      const mappedTop =
        guideAnchorY + (unionBody.y - sourceAnchorY) * baseScale;
      const mappedBottom =
        guideAnchorY + (unionBody.y + unionBody.height - sourceAnchorY) * baseScale;
      if (mappedLeft < 0) {
        guideAnchorX -= mappedLeft;
      } else if (mappedRight > guideWidth) {
        guideAnchorX -= mappedRight - guideWidth;
      }
      if (mappedTop < 0) {
        guideAnchorY -= mappedTop;
      } else if (mappedBottom > guideHeight) {
        guideAnchorY -= mappedBottom - guideHeight;
      }
      return {
        baseScale,
        guideAnchorX,
        guideAnchorY,
        sourceAnchorX,
        sourceAnchorY,
        refSourceWidth: refSourcePixels.width,
        refSourceHeight: refSourcePixels.height,
      };
    })();
    state.adventureFrameTransformCache.set(cacheKey, promise);
    return promise;
  }

  function mappingExplicitCrop(process, allowOutOfBounds = false) {
    const crop = process?.crop;
    if (!crop || typeof crop !== "object") {
      return null;
    }
    const x = Math.trunc(Number(crop.x));
    const y = Math.trunc(Number(crop.y));
    const width = Math.trunc(Number(crop.width));
    const height = Math.trunc(Number(crop.height));
    if (
      !Number.isFinite(x)
      || !Number.isFinite(y)
      || !Number.isFinite(width)
      || !Number.isFinite(height)
      || width <= 0
      || height <= 0
    ) {
      return null;
    }
    if (!allowOutOfBounds && (x < 0 || y < 0)) {
      return null;
    }
    return { x, y, width, height };
  }

  function resolveMappingSourceOverlay(
    pair,
    leftImage,
    rightImage,
    asyncAdventureTransform = null
  ) {
    const targetWidth = leftImage?.naturalWidth || 0;
    const targetHeight = leftImage?.naturalHeight || 0;
    const sourceWidth = rightImage?.naturalWidth || 0;
    const sourceHeight = rightImage?.naturalHeight || 0;
    if (!targetWidth || !targetHeight || !sourceWidth || !sourceHeight) {
      return null;
    }
    const process = pair?.process;
    const flipX = process?.flipX === true;
    const sourceFit = mappingPreviewFit(pair);

    if (process?.algorithm === "special.adventure-frame") {
      const explicitCrop = mappingExplicitCrop(process, true);
      if (explicitCrop) {
        const orientedX = flipX
          ? sourceWidth - (explicitCrop.x + explicitCrop.width)
          : explicitCrop.x;
        const baseScale = Math.min(
          targetWidth / explicitCrop.width,
          targetHeight / explicitCrop.height
        );
        return {
          showCropWindow: true,
          flipX,
          sourceScaleX: baseScale,
          sourceScaleY: baseScale,
          crop: {
            x: orientedX,
            y: explicitCrop.y,
            width: explicitCrop.width,
            height: explicitCrop.height,
          },
          cropResolution: {
            width: explicitCrop.width,
            height: explicitCrop.height,
          },
        };
      }
      if (asyncAdventureTransform && asyncAdventureTransform.baseScale > 0) {
        const baseScale = asyncAdventureTransform.baseScale;
        const frameSourceAnchorX =
          asyncAdventureTransform.sourceAnchorX
          + (sourceWidth - asyncAdventureTransform.refSourceWidth) / 2;
        const frameSourceAnchorY =
          asyncAdventureTransform.sourceAnchorY
          + (sourceHeight - asyncAdventureTransform.refSourceHeight);
        const cropW = targetWidth / baseScale;
        const cropH = targetHeight / baseScale;
        const orientedX =
          frameSourceAnchorX - asyncAdventureTransform.guideAnchorX / baseScale;
        const orientedY =
          frameSourceAnchorY - asyncAdventureTransform.guideAnchorY / baseScale;
        return {
          showCropWindow: true,
          flipX,
          sourceScaleX: baseScale,
          sourceScaleY: baseScale,
          crop: {
            x: orientedX,
            y: orientedY,
            width: cropW,
            height: cropH,
          },
          cropResolution: {
            width: Math.max(1, Math.round(cropW)),
            height: Math.max(1, Math.round(cropH)),
          },
        };
      }
      return flipX ? { showCropWindow: false, flipX: true } : null;
    }

    const allowOutOfBounds = process?.algorithm !== "special.crop-upscaled";
    const explicitCrop = mappingExplicitCrop(process, allowOutOfBounds);
    const hasExplicitCrop = Boolean(explicitCrop);
    const hasTrim =
      process?.trim !== undefined
      && process.trim !== null
      && process.trim !== false;
    if (hasExplicitCrop || hasTrim) {
      let rect = null;
      if (hasExplicitCrop) {
        const raw = allowOutOfBounds
          ? explicitCrop
          : mappingProcessCropRect(rightImage, process);
        rect = {
          x: flipX ? sourceWidth - (raw.x + raw.width) : raw.x,
          y: raw.y,
          width: raw.width,
          height: raw.height,
        };
      } else {
        const threshold = Math.max(
          0,
          Math.min(255, Math.trunc(Number(process.trim)))
        );
        const pixels = Number.isFinite(threshold)
          ? extractPreviewPixels(rightImage, flipX)
          : null;
        rect = pixels
          ? alphaBoundsFromPixels(
            pixels.data,
            pixels.width,
            pixels.height,
            threshold
          )
          : null;
      }
      if (rect && rect.width > 0 && rect.height > 0) {
        let scaleX;
        let scaleY;
        if (sourceFit.mode === "fill") {
          scaleX = targetWidth / rect.width;
          scaleY = targetHeight / rect.height;
        } else if (sourceFit.mode === "cover") {
          const uniform = Math.max(
            targetWidth / rect.width,
            targetHeight / rect.height
          );
          scaleX = uniform;
          scaleY = uniform;
        } else if (sourceFit.mode === "width-fit") {
          scaleX = targetWidth / rect.width;
          scaleY = Math.min(targetHeight / rect.height, scaleX);
        } else {
          const uniform = Math.min(
            targetWidth / rect.width,
            targetHeight / rect.height
          );
          scaleX = uniform;
          scaleY = uniform;
        }
        const isFullSource =
          rect.x === 0
          && rect.y === 0
          && rect.width === sourceWidth
          && rect.height === sourceHeight;
        if (!isFullSource) {
          return {
            showCropWindow: true,
            flipX,
            sourceScaleX: scaleX,
            sourceScaleY: scaleY,
            crop: rect,
            cropResolution: {
              width: rect.width,
              height: rect.height,
            },
          };
        }
      }
    }

    if (sourceFit.mode === "cover") {
      const targetAspect = targetWidth / targetHeight;
      const sourceAspect = sourceWidth / sourceHeight;
      if (Math.abs(sourceAspect / targetAspect - 1) >= 0.002) {
        const uniform = Math.max(
          targetWidth / sourceWidth,
          targetHeight / sourceHeight
        );
        const cropW = targetWidth / uniform;
        const cropH = targetHeight / uniform;
        return {
          showCropWindow: true,
          flipX,
          sourceScaleX: uniform,
          sourceScaleY: uniform,
          crop: {
            x: (sourceWidth - cropW) / 2,
            y: (sourceHeight - cropH) / 2,
            width: cropW,
            height: cropH,
          },
          cropResolution: null,
        };
      }
    }

    return flipX ? { showCropWindow: false, flipX: true } : null;
  }

  async function applyMappingProcessPreview(
    pair,
    leftFigure,
    rightFigure,
    renderToken,
    cropOverlay
  ) {
    if (
      pair?.process?.algorithm !== "special.adventure-frame"
      || mappingExplicitCrop(pair.process, true)
    ) {
      return;
    }
    const leftImage = leftFigure.querySelector("img");
    const rightImage = rightFigure.querySelector("img");
    if (!leftImage || !rightImage) {
      return;
    }
    await Promise.all([
      mappingImageDimensions(leftImage),
      mappingImageDimensions(rightImage),
    ]);
    if (renderToken !== state.mappingPreviewRenderToken) {
      return;
    }
    const transform = await adventureFrameTransformForPair(
      pair,
      leftImage,
      rightImage
    );
    if (renderToken !== state.mappingPreviewRenderToken) {
      return;
    }
    if (cropOverlay) {
      cropOverlay.asyncAdventureTransform = transform;
    }
    rightFigure.classList.remove("is-processing");
    state.mappingPreviewFit?.();
  }

  const MAPPING_PREVIEW_ZOOM_LEVELS = [50, 75, 100, 200, 400];

  function normalizeMappingPreviewZoom(zoom) {
    const numeric = Number(zoom);
    if (!Number.isFinite(numeric)) {
      return 100;
    }
    let closest = MAPPING_PREVIEW_ZOOM_LEVELS[0];
    let bestDistance = Math.abs(numeric - closest);
    for (const level of MAPPING_PREVIEW_ZOOM_LEVELS) {
      const distance = Math.abs(numeric - level);
      if (distance < bestDistance) {
        closest = level;
        bestDistance = distance;
      }
    }
    return closest;
  }

  function setMappingPreviewZoom(zoom) {
    const normalized = normalizeMappingPreviewZoom(zoom);
    const index = MAPPING_PREVIEW_ZOOM_LEVELS.indexOf(normalized);
    state.mappingPreviewZoom = normalized;
    elements.mappingPreviewZoom.value = String(index >= 0 ? index : 2);
    elements.mappingPreviewZoomValue.value = `${normalized}%`;
    elements.mappingPreviewZoomValue.textContent = `${normalized}%`;
    return normalized;
  }

  function autoMappingPreviewZoom(
    totalWidth,
    imageHeight,
    availableWidth,
    availableHeight
  ) {
    let chosen = MAPPING_PREVIEW_ZOOM_LEVELS[0];
    for (const zoom of MAPPING_PREVIEW_ZOOM_LEVELS) {
      const scale = zoom / 100;
      if (
        totalWidth * scale <= availableWidth
        && imageHeight * scale <= availableHeight
      ) {
        chosen = zoom;
      }
    }
    return chosen;
  }

  let cachedScrollbarSize = 0;

  function nativeScrollbarSize() {
    if (cachedScrollbarSize > 0) {
      return cachedScrollbarSize;
    }
    const probe = document.createElement("div");
    probe.style.cssText =
      "position:fixed;top:-9999px;left:-9999px;width:100px;height:100px;overflow:scroll;visibility:hidden";
    document.body.append(probe);
    const measured = probe.offsetWidth - probe.clientWidth;
    probe.remove();
    cachedScrollbarSize = measured > 0 ? measured : 14;
    return cachedScrollbarSize;
  }

  function clamp01(value) {
    const numeric = Number(value);
    if (!Number.isFinite(numeric)) {
      return 0.5;
    }
    return Math.min(1, Math.max(0, numeric));
  }

  function computeDualPaneLayout(
    availW,
    availH,
    leftPanelW,
    leftPanelH,
    dividerW = 2,
    rightPanelW = leftPanelW,
    rightPanelH = leftPanelH,
    hasExtraLeft = false
  ) {
    const sb = nativeScrollbarSize();
    const slot = sb + 2;
    const safeAvailW = Math.max(40, Math.floor(availW));
    const safeAvailH = Math.max(40, Math.floor(availH));
    const maxPanelH = Math.max(leftPanelH, rightPanelH);
    const totalDividerW = hasExtraLeft ? dividerW * 2 : dividerW;
    const totalPanelW = (hasExtraLeft ? leftPanelW * 2 : leftPanelW) + rightPanelW;
    let needX = totalPanelW + totalDividerW > safeAvailW;
    let needY = maxPanelH > safeAvailH;
    const computePanes = (contentW, contentH) => {
      const usableW = Math.max(hasExtraLeft ? 3 : 2, contentW - totalDividerW);
      let extraLeftPaneW = 0;
      let leftPaneW;
      let rightPaneW;
      if (hasExtraLeft) {
        const thirdW = Math.max(1, Math.floor(usableW / 3));
        if (leftPanelW * 2 + rightPanelW <= usableW) {
          extraLeftPaneW = leftPanelW;
          leftPaneW = leftPanelW;
          rightPaneW = rightPanelW;
        } else if (leftPanelW <= thirdW) {
          extraLeftPaneW = leftPanelW;
          leftPaneW = leftPanelW;
          rightPaneW = Math.min(
            rightPanelW,
            Math.max(1, usableW - extraLeftPaneW - leftPaneW)
          );
        } else if (rightPanelW <= thirdW) {
          rightPaneW = rightPanelW;
          const remain = Math.max(2, usableW - rightPaneW);
          extraLeftPaneW = Math.min(
            leftPanelW,
            Math.max(1, Math.floor(remain / 2))
          );
          leftPaneW = Math.min(
            leftPanelW,
            Math.max(1, remain - extraLeftPaneW)
          );
        } else {
          extraLeftPaneW = thirdW;
          leftPaneW = thirdW;
          rightPaneW = Math.max(1, usableW - extraLeftPaneW - leftPaneW);
        }
      } else {
        const halfW = Math.max(1, Math.floor(usableW / 2));
        if (leftPanelW + rightPanelW <= usableW) {
          leftPaneW = leftPanelW;
          rightPaneW = rightPanelW;
        } else if (leftPanelW <= halfW) {
          leftPaneW = leftPanelW;
          rightPaneW = Math.min(rightPanelW, Math.max(1, usableW - leftPaneW));
        } else if (rightPanelW <= halfW) {
          rightPaneW = rightPanelW;
          leftPaneW = Math.min(leftPanelW, Math.max(1, usableW - rightPaneW));
        } else {
          leftPaneW = halfW;
          rightPaneW = Math.max(1, usableW - halfW);
        }
      }
      const leftPaneH = Math.min(leftPanelH, Math.max(1, contentH));
      const rightPaneH = Math.min(rightPanelH, Math.max(1, contentH));
      return { extraLeftPaneW, leftPaneW, leftPaneH, rightPaneW, rightPaneH };
    };
    let panes;
    for (let pass = 0; pass < 3; pass += 1) {
      const contentW = Math.max(20, safeAvailW - (needY ? slot : 0));
      const contentH = Math.max(20, safeAvailH - (needX ? slot : 0));
      panes = computePanes(contentW, contentH);
      needX = (hasExtraLeft && leftPanelW > panes.extraLeftPaneW)
        || leftPanelW > panes.leftPaneW
        || rightPanelW > panes.rightPaneW;
      needY = leftPanelH > panes.leftPaneH || rightPanelH > panes.rightPaneH;
    }
    const extraLeftMaxOffsetX = hasExtraLeft
      ? Math.max(0, leftPanelW - panes.extraLeftPaneW)
      : 0;
    const leftMaxOffsetX = Math.max(0, leftPanelW - panes.leftPaneW);
    const rightMaxOffsetX = Math.max(0, rightPanelW - panes.rightPaneW);
    const leftMaxOffsetY = Math.max(0, leftPanelH - panes.leftPaneH);
    const rightMaxOffsetY = Math.max(0, rightPanelH - panes.rightPaneH);
    return {
      paneW: Math.max(panes.extraLeftPaneW, panes.leftPaneW, panes.rightPaneW),
      paneH: Math.max(panes.leftPaneH, panes.rightPaneH),
      extraLeftPaneW: panes.extraLeftPaneW,
      leftPaneW: panes.leftPaneW,
      leftPaneH: panes.leftPaneH,
      rightPaneW: panes.rightPaneW,
      rightPaneH: panes.rightPaneH,
      extraLeftMaxOffsetX,
      leftMaxOffsetX,
      rightMaxOffsetX,
      leftMaxOffsetY,
      rightMaxOffsetY,
      maxOffsetX: Math.max(extraLeftMaxOffsetX, leftMaxOffsetX, rightMaxOffsetX),
      maxOffsetY: Math.max(leftMaxOffsetY, rightMaxOffsetY),
      totalDividerW,
      needX,
      needY,
      scrollbarSize: sb,
    };
  }

  function createDualPaneScrollbars() {
    const scrollY = document.createElement("div");
    scrollY.className = "side-by-side-scrollbar-y";
    scrollY.hidden = true;
    const spacerY = document.createElement("div");
    spacerY.className = "side-by-side-scrollbar-y-spacer";
    scrollY.append(spacerY);

    const scrollX = document.createElement("div");
    scrollX.className = "side-by-side-scrollbar-x";
    scrollX.hidden = true;
    const spacerX = document.createElement("div");
    spacerX.className = "side-by-side-scrollbar-x-spacer";
    scrollX.append(spacerX);

    return { scrollX, spacerX, scrollY, spacerY };
  }

  function offsetFromFocusedPan(pan, maxOffset, focusOffset) {
    if (maxOffset <= 0) {
      return 0;
    }
    const p = clamp01(pan);
    const f = Math.min(maxOffset, Math.max(0, focusOffset));
    if (p <= 0.5) {
      return Math.round(f * (p * 2));
    }
    return Math.round(f + (maxOffset - f) * ((p - 0.5) * 2));
  }

  function focusedPanFromOffset(offset, maxOffset, focusOffset) {
    if (maxOffset <= 0) {
      return 0.5;
    }
    const clamped = Math.min(maxOffset, Math.max(0, offset));
    const f = Math.min(maxOffset, Math.max(0, focusOffset));
    if (clamped <= f) {
      return f > 0 ? 0.5 * (clamped / f) : 0.5;
    }
    const tail = maxOffset - f;
    return tail > 0 ? 0.5 + 0.5 * ((clamped - f) / tail) : 1;
  }

  function attachDualPaneSync({
    stage,
    extraLeftPane = null,
    extraLeftSurface = null,
    extraLeftDivider = null,
    leftPane,
    rightPane,
    leftSurface,
    rightSurface,
    divider,
    scrollX,
    spacerX,
    scrollY,
    spacerY,
    getPan,
    setPan,
    onCtrlWheel,
  }) {
    const hasExtraLeft = Boolean(extraLeftPane && extraLeftSurface);
    const syncState = {
      paneW: 1,
      paneH: 1,
      leftPaneH: 1,
      rightPaneH: 1,
      panelW: 1,
      panelH: 1,
      extraLeftMaxOffsetX: 0,
      leftMaxOffsetX: 0,
      rightMaxOffsetX: 0,
      leftMaxOffsetY: 0,
      rightMaxOffsetY: 0,
      extraLeftFocusOffsetX: 0,
      leftFocusOffsetX: 0,
      rightFocusOffsetX: 0,
      leftFocusOffsetY: 0,
      rightFocusOffsetY: 0,
      leftFocusY: 0,
      rightFocusY: 0,
      alignFocusY: false,
      focusOffsetX: 0,
      focusOffsetY: 0,
      maxOffsetX: 0,
      maxOffsetY: 0,
      panX: 0.5,
      panY: 0.5,
      offsetX: 0,
      offsetY: 0,
      lastBarScrollX: -1,
      lastBarScrollY: -1,
    };

    const applyTransform = () => {
      const leftX = offsetFromFocusedPan(
        syncState.panX,
        syncState.leftMaxOffsetX,
        syncState.leftFocusOffsetX
      );
      const leftY = offsetFromFocusedPan(
        syncState.panY,
        syncState.leftMaxOffsetY,
        syncState.leftFocusOffsetY
      );
      const rightX = offsetFromFocusedPan(
        syncState.panX,
        syncState.rightMaxOffsetX,
        syncState.rightFocusOffsetX
      );
      const rightY = offsetFromFocusedPan(
        syncState.panY,
        syncState.rightMaxOffsetY,
        syncState.rightFocusOffsetY
      );
      if (hasExtraLeft) {
        const extraLeftX = offsetFromFocusedPan(
          syncState.panX,
          syncState.extraLeftMaxOffsetX,
          syncState.extraLeftFocusOffsetX
        );
        extraLeftSurface.style.transform = `translate(${-extraLeftX}px, ${-leftY}px)`;
      }
      leftSurface.style.transform = `translate(${-leftX}px, ${-leftY}px)`;
      rightSurface.style.transform = `translate(${-rightX}px, ${-rightY}px)`;

      if (syncState.alignFocusY) {
        const visibleLeftY = syncState.leftFocusY - leftY;
        const visibleRightY = syncState.rightFocusY - rightY;
        let leftMarginTop = 0;
        let rightMarginTop = 0;
        if (syncState.leftMaxOffsetY === 0 && syncState.rightMaxOffsetY === 0) {
          const topReach = Math.max(visibleLeftY, visibleRightY);
          leftMarginTop = Math.max(0, Math.round(topReach - visibleLeftY));
          rightMarginTop = Math.max(0, Math.round(topReach - visibleRightY));
        } else if (syncState.leftPaneH < syncState.rightPaneH) {
          leftMarginTop = Math.min(
            syncState.rightPaneH - syncState.leftPaneH,
            Math.max(0, Math.round(visibleRightY - visibleLeftY))
          );
        } else if (syncState.rightPaneH < syncState.leftPaneH) {
          rightMarginTop = Math.min(
            syncState.leftPaneH - syncState.rightPaneH,
            Math.max(0, Math.round(visibleLeftY - visibleRightY))
          );
        }
        if (hasExtraLeft) {
          extraLeftPane.style.marginTop = leftMarginTop > 0 ? `${leftMarginTop}px` : "";
        }
        leftPane.style.marginTop = leftMarginTop > 0 ? `${leftMarginTop}px` : "";
        rightPane.style.marginTop = rightMarginTop > 0 ? `${rightMarginTop}px` : "";
      } else {
        if (hasExtraLeft) {
          extraLeftPane.style.marginTop = "";
        }
        leftPane.style.marginTop = "";
        rightPane.style.marginTop = "";
      }
    };

    const syncBarsFromOffset = () => {
      if (!scrollX.hidden) {
        const maxBarX = Math.max(0, scrollX.scrollWidth - scrollX.clientWidth);
        const targetX = syncState.maxOffsetX > 0
          ? Math.round((syncState.offsetX / syncState.maxOffsetX) * maxBarX)
          : 0;
        if (scrollX.scrollLeft !== targetX) {
          syncState.lastBarScrollX = targetX;
          scrollX.scrollLeft = targetX;
        }
      }
      if (!scrollY.hidden) {
        const maxBarY = Math.max(0, scrollY.scrollHeight - scrollY.clientHeight);
        const targetY = syncState.maxOffsetY > 0
          ? Math.round((syncState.offsetY / syncState.maxOffsetY) * maxBarY)
          : 0;
        if (scrollY.scrollTop !== targetY) {
          syncState.lastBarScrollY = targetY;
          scrollY.scrollTop = targetY;
        }
      }
    };

    const setOffset = (nextX, nextY, syncBars = true) => {
      syncState.offsetX = Math.min(
        syncState.maxOffsetX,
        Math.max(0, Math.round(nextX))
      );
      syncState.offsetY = Math.min(
        syncState.maxOffsetY,
        Math.max(0, Math.round(nextY))
      );
      const prevPan = getPan();
      syncState.panX = syncState.maxOffsetX > 0
        ? focusedPanFromOffset(
          syncState.offsetX,
          syncState.maxOffsetX,
          syncState.focusOffsetX
        )
        : clamp01(prevPan.x);
      syncState.panY = syncState.maxOffsetY > 0
        ? focusedPanFromOffset(
          syncState.offsetY,
          syncState.maxOffsetY,
          syncState.focusOffsetY
        )
        : clamp01(prevPan.y);
      setPan(syncState.panX, syncState.panY);
      applyTransform();
      if (syncBars) {
        syncBarsFromOffset();
      }
    };

    const layout = (availW, availH, panelW, panelH, options = {}) => {
      const rightPanelW = options.rightPanelW || panelW;
      const rightPanelH = options.rightPanelH || panelH;
      const dividerW = options.gapW ?? (divider ? 2 : 0);
      const metrics = computeDualPaneLayout(
        availW,
        availH,
        panelW,
        panelH,
        dividerW,
        rightPanelW,
        rightPanelH,
        hasExtraLeft
      );
      const leftFocusX = options.leftFocusX ?? panelW / 2;
      const leftFocusY = options.leftFocusY ?? panelH / 2;
      const rightFocusX = options.rightFocusX ?? rightPanelW / 2;
      const rightFocusY = options.rightFocusY ?? rightPanelH / 2;

      syncState.paneW = metrics.paneW;
      syncState.paneH = metrics.paneH;
      syncState.leftPaneH = metrics.leftPaneH;
      syncState.rightPaneH = metrics.rightPaneH;
      syncState.panelW = Math.max(panelW, rightPanelW);
      syncState.panelH = Math.max(panelH, rightPanelH);
      syncState.extraLeftMaxOffsetX = metrics.extraLeftMaxOffsetX;
      syncState.leftMaxOffsetX = metrics.leftMaxOffsetX;
      syncState.rightMaxOffsetX = metrics.rightMaxOffsetX;
      syncState.leftMaxOffsetY = metrics.leftMaxOffsetY;
      syncState.rightMaxOffsetY = metrics.rightMaxOffsetY;
      syncState.extraLeftFocusOffsetX = hasExtraLeft
        ? Math.min(
          metrics.extraLeftMaxOffsetX,
          Math.max(0, Math.round(leftFocusX - metrics.extraLeftPaneW / 2))
        )
        : 0;
      syncState.leftFocusOffsetX = Math.min(
        metrics.leftMaxOffsetX,
        Math.max(0, Math.round(leftFocusX - metrics.leftPaneW / 2))
      );
      syncState.rightFocusOffsetX = Math.min(
        metrics.rightMaxOffsetX,
        Math.max(0, Math.round(rightFocusX - metrics.rightPaneW / 2))
      );
      syncState.leftFocusOffsetY = Math.min(
        metrics.leftMaxOffsetY,
        Math.max(0, Math.round(leftFocusY - metrics.leftPaneH / 2))
      );
      syncState.rightFocusOffsetY = Math.min(
        metrics.rightMaxOffsetY,
        Math.max(0, Math.round(rightFocusY - metrics.rightPaneH / 2))
      );
      syncState.leftFocusY = leftFocusY;
      syncState.rightFocusY = rightFocusY;
      syncState.alignFocusY = Boolean(options.alignFocusY);
      syncState.maxOffsetX = metrics.maxOffsetX;
      syncState.maxOffsetY = metrics.maxOffsetY;
      if (
        metrics.rightMaxOffsetX >= metrics.leftMaxOffsetX
        && metrics.rightMaxOffsetX >= metrics.extraLeftMaxOffsetX
      ) {
        syncState.focusOffsetX = syncState.rightFocusOffsetX;
      } else if (metrics.extraLeftMaxOffsetX > metrics.leftMaxOffsetX) {
        syncState.focusOffsetX = syncState.extraLeftFocusOffsetX;
      } else {
        syncState.focusOffsetX = syncState.leftFocusOffsetX;
      }
      syncState.focusOffsetY =
        metrics.rightMaxOffsetY >= metrics.leftMaxOffsetY
          ? syncState.rightFocusOffsetY
          : syncState.leftFocusOffsetY;

      if (hasExtraLeft) {
        extraLeftPane.style.width = `${metrics.extraLeftPaneW}px`;
        extraLeftPane.style.height = `${metrics.leftPaneH}px`;
        extraLeftSurface.style.width = `${panelW}px`;
        extraLeftSurface.style.height = `${panelH}px`;
      }
      if (extraLeftDivider) {
        extraLeftDivider.style.height = `${metrics.paneH}px`;
      }
      leftPane.style.width = `${metrics.leftPaneW}px`;
      leftPane.style.height = `${metrics.leftPaneH}px`;
      rightPane.style.width = `${metrics.rightPaneW}px`;
      rightPane.style.height = `${metrics.rightPaneH}px`;
      leftSurface.style.width = `${panelW}px`;
      leftSurface.style.height = `${panelH}px`;
      rightSurface.style.width = `${rightPanelW}px`;
      rightSurface.style.height = `${rightPanelH}px`;
      if (divider) {
        divider.style.height = `${metrics.paneH}px`;
      }

      const pannable = metrics.needX || metrics.needY;
      stage.classList.toggle("is-pannable", pannable);

      const pan = getPan();
      syncState.panX = clamp01(pan.x);
      syncState.panY = clamp01(pan.y);
      syncState.offsetX = offsetFromFocusedPan(
        syncState.panX,
        syncState.maxOffsetX,
        syncState.focusOffsetX
      );
      syncState.offsetY = offsetFromFocusedPan(
        syncState.panY,
        syncState.maxOffsetY,
        syncState.focusOffsetY
      );
      applyTransform();

      const barW =
        metrics.extraLeftPaneW
        + metrics.leftPaneW
        + metrics.rightPaneW
        + metrics.totalDividerW;
      if (metrics.needX) {
        scrollX.hidden = false;
        scrollX.style.width = `${barW}px`;
        scrollX.style.height = `${metrics.scrollbarSize}px`;
        const widthRatio = Math.max(
          hasExtraLeft ? panelW / Math.max(1, metrics.extraLeftPaneW) : 0,
          panelW / Math.max(1, metrics.leftPaneW),
          rightPanelW / Math.max(1, metrics.rightPaneW)
        );
        spacerX.style.width = `${Math.max(
          barW + 1,
          Math.round(barW * widthRatio)
        )}px`;
      } else {
        scrollX.hidden = true;
      }

      if (metrics.needY) {
        scrollY.hidden = false;
        scrollY.style.width = `${metrics.scrollbarSize}px`;
        scrollY.style.height = `${metrics.paneH}px`;
        spacerY.style.height = `${Math.max(
          metrics.paneH + 1,
          panelH,
          rightPanelH
        )}px`;
      } else {
        scrollY.hidden = true;
      }

      syncBarsFromOffset();
      return metrics;
    };

    scrollX.addEventListener("scroll", () => {
      if (
        syncState.lastBarScrollX >= 0
        && scrollX.scrollLeft === syncState.lastBarScrollX
      ) {
        syncState.lastBarScrollX = -1;
        return;
      }
      syncState.lastBarScrollX = -1;
      const maxBarX = Math.max(0, scrollX.scrollWidth - scrollX.clientWidth);
      if (maxBarX <= 0 || syncState.maxOffsetX <= 0) {
        return;
      }
      const ratio = clamp01(scrollX.scrollLeft / maxBarX);
      syncState.offsetX = Math.round(ratio * syncState.maxOffsetX);
      syncState.panX = focusedPanFromOffset(
        syncState.offsetX,
        syncState.maxOffsetX,
        syncState.focusOffsetX
      );
      setPan(syncState.panX, getPan().y);
      applyTransform();
    });

    scrollY.addEventListener("scroll", () => {
      if (
        syncState.lastBarScrollY >= 0
        && scrollY.scrollTop === syncState.lastBarScrollY
      ) {
        syncState.lastBarScrollY = -1;
        return;
      }
      syncState.lastBarScrollY = -1;
      const maxBarY = Math.max(0, scrollY.scrollHeight - scrollY.clientHeight);
      if (maxBarY <= 0 || syncState.maxOffsetY <= 0) {
        return;
      }
      const ratio = clamp01(scrollY.scrollTop / maxBarY);
      syncState.offsetY = Math.round(ratio * syncState.maxOffsetY);
      syncState.panY = focusedPanFromOffset(
        syncState.offsetY,
        syncState.maxOffsetY,
        syncState.focusOffsetY
      );
      setPan(getPan().x, syncState.panY);
      applyTransform();
    });

    let drag = null;
    stage.addEventListener("pointerdown", (event) => {
      if (
        event.button !== 0
        || (syncState.maxOffsetX <= 0 && syncState.maxOffsetY <= 0)
      ) {
        return;
      }
      event.stopPropagation();
      drag = {
        x: event.clientX,
        y: event.clientY,
        offsetX: syncState.offsetX,
        offsetY: syncState.offsetY,
      };
      stage.classList.add("dragging");
      stage.setPointerCapture(event.pointerId);
    });
    stage.addEventListener("pointermove", (event) => {
      if (!drag) {
        return;
      }
      event.stopPropagation();
      setOffset(
        drag.offsetX - (event.clientX - drag.x),
        drag.offsetY - (event.clientY - drag.y)
      );
    });
    const finishDrag = (event) => {
      if (!drag) {
        return;
      }
      drag = null;
      stage.classList.remove("dragging");
      if (stage.hasPointerCapture(event.pointerId)) {
        stage.releasePointerCapture(event.pointerId);
      }
    };
    stage.addEventListener("pointerup", finishDrag);
    stage.addEventListener("pointercancel", finishDrag);

    stage.addEventListener("wheel", (event) => {
      if (event.ctrlKey) {
        if (typeof onCtrlWheel === "function") {
          onCtrlWheel(event);
        }
        return;
      }
      if (syncState.maxOffsetX <= 0 && syncState.maxOffsetY <= 0) {
        return;
      }
      event.preventDefault();
      event.stopPropagation();
      let dx = event.deltaX;
      let dy = event.deltaY;
      if (syncState.maxOffsetY <= 0 && syncState.maxOffsetX > 0 && dx === 0) {
        dx = dy;
        dy = 0;
      } else if (event.shiftKey && dx === 0) {
        dx = dy;
        dy = 0;
      }
      setOffset(syncState.offsetX + dx, syncState.offsetY + dy);
    }, { passive: false });

    return { layout, setOffset, state: syncState };
  }

  function mappingPreviewFigure(
    source,
    caption,
    className = "",
    fit = "fill",
    { unmapped = false, unmappedText = t("mapping.unmapped") } = {}
  ) {
    const figure = document.createElement("figure");
    figure.className = `mapping-preview-item ${className}`.trim();
    figure.classList.toggle("is-unmapped", unmapped);
    const canvas = document.createElement("div");
    canvas.className = "mapping-preview-canvas";
    const surface = document.createElement("div");
    surface.className = "mapping-preview-surface";
    if (unmapped) {
      const placeholder = document.createElement("div");
      placeholder.className = "mapping-preview-unmapped";
      placeholder.textContent = unmappedText;
      surface.append(placeholder);
    } else {
      const image = document.createElement("img");
      image.src = source;
      image.alt = caption;
      image.dataset.fit = fit;
      surface.append(image);
    }
    canvas.append(surface);
    figure.append(canvas);
    const captionItem = document.createElement("div");
    captionItem.className = `mapping-comparison-caption-item ${className}-caption`.trim();
    const captionText = document.createElement("span");
    captionText.className = "mapping-preview-caption";
    captionText.textContent = caption;
    captionText.title = caption;
    const resolution = document.createElement("span");
    resolution.className = "mapping-preview-resolution";
    captionItem.append(captionText, resolution);
    figure._captionElement = captionItem;
    figure._resolutionElement = resolution;
    return figure;
  }

  function disconnectMappingPreviewObserver() {
    if (state.mappingPreviewResizeObserver) {
      state.mappingPreviewResizeObserver.disconnect();
      state.mappingPreviewResizeObserver = null;
    }
    if (state.mappingPreviewProcessUrl) {
      URL.revokeObjectURL(state.mappingPreviewProcessUrl);
      state.mappingPreviewProcessUrl = "";
    }
    state.mappingPreviewFit = null;
    elements.mappingPreviewStage.classList.remove("is-zoomed");
  }

  function mappingImageDimensions(image) {
    if (image.complete) {
      return Promise.resolve(
        image.naturalWidth && image.naturalHeight
          ? { width: image.naturalWidth, height: image.naturalHeight }
          : null
      );
    }
    return new Promise((resolve) => {
      const finish = () => {
        image.removeEventListener("load", finish);
        image.removeEventListener("error", finish);
        resolve(
          image.naturalWidth && image.naturalHeight
            ? { width: image.naturalWidth, height: image.naturalHeight }
            : null
        );
      };
      image.addEventListener("load", finish);
      image.addEventListener("error", finish);
    });
  }

  function setMappingPreviewResolution(
    figure,
    width,
    height,
    original = null
  ) {
    const resolutionWidth = Math.max(0, Math.trunc(Number(width) || 0));
    const resolutionHeight = Math.max(0, Math.trunc(Number(height) || 0));
    if (!resolutionWidth || !resolutionHeight) {
      return;
    }
    figure.dataset.resolutionWidth = String(resolutionWidth);
    figure.dataset.resolutionHeight = String(resolutionHeight);
    const resolution = figure._resolutionElement
      || figure.querySelector(".mapping-preview-resolution");
    if (!resolution) {
      return;
    }
    const hdLabel = figure.dataset.hdResolutionLabel || "";
    resolution.textContent = hdLabel
      ? `${resolutionWidth} × ${resolutionHeight} px · ${hdLabel}`
      : `${resolutionWidth} × ${resolutionHeight} px`;
    const wasCropped = Boolean(
      original
      && (
        original.originalWidth !== resolutionWidth
        || original.originalHeight !== resolutionHeight
      )
    );
    const baseTitle = wasCropped
      ? `Cropped from ${original.originalWidth} × ${original.originalHeight} px`
      : `${resolutionWidth} × ${resolutionHeight} pixels`;
    resolution.title = hdLabel ? `${baseTitle} | ${hdLabel}` : baseTitle;
  }

  function fitMappingSideBySidePreview(
    viewport,
    comparison,
    dualSync,
    note,
    leftFigure,
    rightFigure,
    sourceFit,
    reuseCachedBounds = false,
    cropOverlay = null,
    hasHdPane = false
  ) {
    const leftImage = leftFigure.querySelector("img");
    const rightImage = rightFigure.querySelector("img");
    if (!leftImage || !note || !dualSync) {
      return;
    }
    const measureAvailable = () => {
      const viewportStyle = getComputedStyle(viewport);
      const horizontalPadding =
        (Number.parseFloat(viewportStyle.paddingLeft) || 0)
        + (Number.parseFloat(viewportStyle.paddingRight) || 0);
      const verticalPadding =
        (Number.parseFloat(viewportStyle.paddingTop) || 0)
        + (Number.parseFloat(viewportStyle.paddingBottom) || 0);
      return {
        availableWidth: Math.max(
          100,
          viewport.clientWidth - horizontalPadding - 2
        ),
        availableHeight: Math.max(
          80,
          viewport.clientHeight - verticalPadding - 2
        ),
      };
    };
    const resetRightImageRect = () => {
      if (!rightImage) {
        return;
      }
      rightImage.style.left = "";
      rightImage.style.top = "";
      rightImage.style.right = "";
      rightImage.style.bottom = "";
      rightImage.style.width = "";
      rightImage.style.height = "";
    };
    const cachedBounds = state.mappingPreviewBounds;
    if (reuseCachedBounds && cachedBounds.width > 0 && cachedBounds.height > 0) {
      const { availableWidth, availableHeight } = measureAvailable();
      const cachedCrop = Boolean(cropOverlay && cachedBounds.hasCoverCrop);
      if (cropOverlay) {
        cropOverlay.stage.classList.toggle("has-cover-crop", cachedCrop);
        cropOverlay.window.hidden = !cachedCrop;
        if (cachedCrop && cachedBounds.cropRect) {
          cropOverlay.window.style.left = `${cachedBounds.cropRect.left}px`;
          cropOverlay.window.style.top = `${cachedBounds.cropRect.top}px`;
          cropOverlay.window.style.width = `${cachedBounds.cropRect.width}px`;
          cropOverlay.window.style.height = `${cachedBounds.cropRect.height}px`;
        }
      }
      dualSync.layout(
        availableWidth,
        availableHeight,
        cachedBounds.width,
        cachedBounds.height,
        {
          rightPanelW: cachedBounds.rightWidth || cachedBounds.width,
          rightPanelH: cachedBounds.rightHeight || cachedBounds.height,
          leftFocusX: cachedBounds.width / 2,
          leftFocusY: cachedBounds.height / 2,
          rightFocusX: cachedBounds.rightFocusX,
          rightFocusY: cachedBounds.rightFocusY,
          alignFocusY: cachedCrop,
          gapW: cachedCrop ? 2 : undefined,
        }
      );
    }
    const update = () => {
      const leftWidth = leftImage.naturalWidth;
      const leftHeight = leftImage.naturalHeight;
      const rightWidth = rightImage?.naturalWidth || 0;
      const rightHeight = rightImage?.naturalHeight || 0;
      if (!leftWidth || !leftHeight) {
        return;
      }
      setMappingPreviewResolution(leftFigure, leftWidth, leftHeight);

      const overlay = cropOverlay && rightImage
        ? resolveMappingSourceOverlay(
          cropOverlay.pair,
          leftImage,
          rightImage,
          cropOverlay.asyncAdventureTransform
        )
        : null;
      const showCropWindow = Boolean(
        cropOverlay && rightImage && overlay?.showCropWindow && overlay.crop
      );
      if (rightImage) {
        rightImage.classList.toggle("is-flipped-x", Boolean(overlay?.flipX));
        rightImage.dataset.fit = showCropWindow ? "fill" : sourceFit.mode;
      }

      if (rightWidth > 0 && rightHeight > 0) {
        setMappingPreviewResolution(rightFigure, rightWidth, rightHeight);
        if (overlay?.cropResolution) {
          const resolution = rightFigure._resolutionElement
            || rightFigure.querySelector(".mapping-preview-resolution");
          if (resolution) {
            resolution.title =
              `Crop ${overlay.cropResolution.width} × ${overlay.cropResolution.height} px`
              + ` from ${rightWidth} × ${rightHeight} px`;
          }
        }
      }

      const leftAspect = leftWidth / leftHeight;
      let surfaceMinX = 0;
      let surfaceMinY = 0;
      let rightBaseWidth = leftWidth;
      let rightBaseHeight = leftHeight;
      let imgBaseWidth = leftWidth;
      let imgBaseHeight = leftHeight;
      let cropBaseLeft = 0;
      let cropBaseTop = 0;
      let cropBaseWidth = leftWidth;
      let cropBaseHeight = leftHeight;
      let alignedBaseHeight = leftHeight;

      if (showCropWindow) {
        imgBaseWidth = rightWidth * overlay.sourceScaleX;
        imgBaseHeight = rightHeight * overlay.sourceScaleY;
        const rawCropLeft = overlay.crop.x * overlay.sourceScaleX;
        const rawCropTop = overlay.crop.y * overlay.sourceScaleY;
        cropBaseWidth = overlay.crop.width * overlay.sourceScaleX;
        cropBaseHeight = overlay.crop.height * overlay.sourceScaleY;
        surfaceMinX = Math.min(0, rawCropLeft);
        surfaceMinY = Math.min(0, rawCropTop);
        const surfaceMaxX = Math.max(imgBaseWidth, rawCropLeft + cropBaseWidth);
        const surfaceMaxY = Math.max(imgBaseHeight, rawCropTop + cropBaseHeight);
        rightBaseWidth = Math.max(1, surfaceMaxX - surfaceMinX);
        rightBaseHeight = Math.max(1, surfaceMaxY - surfaceMinY);
        cropBaseLeft = rawCropLeft - surfaceMinX;
        cropBaseTop = rawCropTop - surfaceMinY;
        const rightFocusBaseY = cropBaseTop + cropBaseHeight / 2;
        alignedBaseHeight =
          Math.max(leftHeight / 2, rightFocusBaseY)
          + Math.max(leftHeight / 2, rightBaseHeight - rightFocusBaseY);
      }

      const { availableWidth, availableHeight } = measureAvailable();
      const totalBaseWidth = hasHdPane
        ? leftWidth * 2 + rightBaseWidth
        : leftWidth + rightBaseWidth;
      if (!state.mappingPreviewZoomManual) {
        setMappingPreviewZoom(
          autoMappingPreviewZoom(
            totalBaseWidth,
            Math.max(leftHeight, rightBaseHeight, alignedBaseHeight),
            availableWidth,
            availableHeight
          )
        );
      }

      const scale = state.mappingPreviewZoom / 100;
      const displayWidth = Math.max(1, Math.round(leftWidth * scale));
      const displayHeight = Math.max(1, Math.round(leftHeight * scale));
      let rightDisplayPanelWidth = displayWidth;
      let rightDisplayPanelHeight = displayHeight;
      let rightFocusX = displayWidth / 2;
      let rightFocusY = displayHeight / 2;
      let cropRect = null;

      if (showCropWindow) {
        rightDisplayPanelWidth = Math.max(
          1,
          Math.round(rightBaseWidth * scale)
        );
        rightDisplayPanelHeight = Math.max(
          1,
          Math.round(rightBaseHeight * scale)
        );
        const imgOffsetX = Math.round(-surfaceMinX * scale);
        const imgOffsetY = Math.round(-surfaceMinY * scale);
        const imgDisplayW = Math.max(1, Math.round(imgBaseWidth * scale));
        const imgDisplayH = Math.max(1, Math.round(imgBaseHeight * scale));
        if (
          imgOffsetX !== 0
          || imgOffsetY !== 0
          || imgDisplayW !== rightDisplayPanelWidth
          || imgDisplayH !== rightDisplayPanelHeight
        ) {
          rightImage.style.left = `${imgOffsetX}px`;
          rightImage.style.top = `${imgOffsetY}px`;
          rightImage.style.right = "auto";
          rightImage.style.bottom = "auto";
          rightImage.style.width = `${imgDisplayW}px`;
          rightImage.style.height = `${imgDisplayH}px`;
        } else {
          resetRightImageRect();
        }
        const cropLeft = Math.round(cropBaseLeft * scale);
        const cropTop = Math.round(cropBaseTop * scale);
        const cropW = Math.max(1, Math.round(cropBaseWidth * scale));
        const cropH = Math.max(1, Math.round(cropBaseHeight * scale));
        cropRect = {
          left: cropLeft,
          top: cropTop,
          width: cropW,
          height: cropH,
        };
        rightFocusX = cropLeft + cropW / 2;
        rightFocusY = cropTop + cropH / 2;
        cropOverlay.stage.classList.toggle("has-cover-crop", true);
        cropOverlay.window.hidden = false;
        cropOverlay.window.style.left = `${cropLeft}px`;
        cropOverlay.window.style.top = `${cropTop}px`;
        cropOverlay.window.style.width = `${cropW}px`;
        cropOverlay.window.style.height = `${cropH}px`;
      } else {
        resetRightImageRect();
        if (cropOverlay) {
          cropOverlay.stage.classList.toggle("has-cover-crop", false);
          cropOverlay.window.hidden = true;
        }
      }
      updateMappingBlackBorderOverlay(
        rightFigure.querySelector(".mapping-preview-surface"),
        cropOverlay,
        showCropWindow,
        leftImage
      );

      state.mappingPreviewBounds = {
        width: displayWidth,
        height: displayHeight,
        rightWidth: rightDisplayPanelWidth,
        rightHeight: rightDisplayPanelHeight,
        rightFocusX,
        rightFocusY,
        cropRect,
        hasCoverCrop: showCropWindow,
      };
      const metrics = dualSync.layout(
        availableWidth,
        availableHeight,
        displayWidth,
        displayHeight,
        {
          rightPanelW: rightDisplayPanelWidth,
          rightPanelH: rightDisplayPanelHeight,
          leftFocusX: displayWidth / 2,
          leftFocusY: displayHeight / 2,
          rightFocusX,
          rightFocusY,
          alignFocusY: showCropWindow,
          gapW: showCropWindow ? 2 : undefined,
        }
      );

      let appliedScaleX = 0;
      let appliedScaleY = 0;
      if (showCropWindow && overlay.sourceScaleX > 0 && overlay.sourceScaleY > 0) {
        appliedScaleX = overlay.sourceScaleX;
        appliedScaleY = overlay.sourceScaleY;
      } else if (rightWidth > 0 && rightHeight > 0) {
        if (sourceFit.mode === "fill") {
          appliedScaleX = leftWidth / rightWidth;
          appliedScaleY = leftHeight / rightHeight;
        } else if (sourceFit.mode === "width-fit") {
          appliedScaleX = leftWidth / rightWidth;
          appliedScaleY = Math.min(leftHeight / rightHeight, appliedScaleX);
        } else if (sourceFit.mode === "cover") {
          const uniform = Math.max(
            leftWidth / rightWidth,
            leftHeight / rightHeight
          );
          appliedScaleX = uniform;
          appliedScaleY = uniform;
        } else {
          const uniform = Math.min(
            leftWidth / rightWidth,
            leftHeight / rightHeight
          );
          appliedScaleX = uniform;
          appliedScaleY = uniform;
        }
      }
      if (!rightImage) {
        note.textContent = `Frame ${leftAspect.toFixed(2)}:1 | ${sourceFit.label || t("mapping.unmapped")}`;
        note.title = note.textContent;
        note.hidden = false;
      } else if (rightFigure.dataset.uniformScale) {
        note.textContent =
          `Frame ${leftAspect.toFixed(2)}:1 | `
          + `${sourceFit.label} | Scale ${rightFigure.dataset.uniformScale}x`;
        note.title = note.textContent;
        note.hidden = false;
      } else if (appliedScaleX > 0 && appliedScaleY > 0) {
        const xRatio = 1 / appliedScaleX;
        const yRatio = 1 / appliedScaleY;
        const isUniform =
          Math.abs(appliedScaleX - appliedScaleY)
          / Math.max(appliedScaleX, appliedScaleY) < 0.005;
        if (isUniform) {
          const uniformRatio = (xRatio + yRatio) / 2;
          const uniformScale = (appliedScaleX + appliedScaleY) / 2;
          note.textContent =
            `Frame ${leftAspect.toFixed(2)}:1 | `
            + `${sourceFit.label} | Scale ${uniformRatio.toFixed(2)}x`;
          note.title =
            `${note.textContent} (XY ${uniformScale.toFixed(2)}x)`;
        } else {
          note.textContent =
            `Frame ${leftAspect.toFixed(2)}:1 | `
            + `${sourceFit.label} | Scale X ${xRatio.toFixed(2)}x / Y ${yRatio.toFixed(2)}x`
            + t("mapping.scaleNoteXy", {
              x: appliedScaleX.toFixed(2),
              y: appliedScaleY.toFixed(2),
            });
          note.title =
            `${note.textContent}`
            + ` (X ${(appliedScaleX * 100).toFixed(1)}% / Y ${(appliedScaleY * 100).toFixed(1)}%)`;
        }
        note.hidden = false;
      } else {
        note.textContent = "";
        note.title = "";
        note.hidden = true;
      }
      elements.mappingPreviewStage.classList.toggle(
        "is-zoomed",
        metrics.needX || metrics.needY
      );
    };
    state.mappingPreviewFit = update;
    state.mappingPreviewResizeObserver = new ResizeObserver(update);
    state.mappingPreviewResizeObserver.observe(viewport);
    mappingImageDimensions(leftImage).then(update);
    if (rightImage) {
      mappingImageDimensions(rightImage).then(update);
    }
  }

  async function renderMappingPreview() {
    const renderToken = ++state.mappingPreviewRenderToken;
    const pair = selectedMappingPair();
    const unmapped = isMappingPairUnmapped(pair);
    const left = pair ? mappingItem("left", pair.leftId) : null;
    const right = pair && !unmapped ? mappingItem("right", pair.rightId) : null;
    const cutoutMode = String(pair?.cutoutMode || "none").toLowerCase();
    const hasCutout =
      !unmapped
      && Boolean(pair?.hasCutout)
      && cutoutMode !== "none"
      && cutoutMode !== "builtin";
    state.mappingPreviewMode = hasCutout
      ? persisted.preferredMappingPreviewMode
      : "original";
    if (elements.mappingPreviewCutoutToggle) {
      elements.mappingPreviewCutoutToggle.hidden = !hasCutout;
    }
    if (elements.mappingPreviewCutout) {
      elements.mappingPreviewCutout.checked =
        hasCutout && state.mappingPreviewMode === "cutout";
      elements.mappingPreviewCutout.disabled = !hasCutout;
    }
    if (!pair || !left || (!unmapped && !right)) {
      disconnectMappingPreviewObserver();
      state.mappingPreviewPairKey = "";
      state.mappingPreviewZoomManual = false;
      state.mappingPreviewBounds = { width: 0, height: 0 };
      if (elements.mappingPreviewHdModes) {
        elements.mappingPreviewHdModes.hidden = true;
      }
      elements.mappingPreviewStage.replaceChildren();
      elements.mappingPreviewTitle.textContent = t("mapping.previewNoneSelected");
      elements.mappingPreviewDetail.textContent = "";
      elements.mappingPreviewProcess.textContent = "";
      const empty = document.createElement("div");
      empty.className = "empty-state";
      empty.textContent = state.mappingData
        ? t("mapping.previewEmpty")
        : t("mapping.previewEmptyNoMapping");
      elements.mappingPreviewStage.append(empty);
      return;
    }

    const previewMode = state.mappingPreviewMode;
    const external = pair.externalMapping
      || externalMappingForFrame(pair.leftId, pair.leftFrameIndex);
    const externalNames = externalMappingNames(external);
    const isExternalOnly = unmapped && Boolean(external);
    const leftLabel = `${left.name} ${mappingFrameLabel(left, pair.leftFrameIndex)}`;
    const rightLabel = isExternalOnly
      ? t("mapping.mappedBySource", {
        names: externalNames,
        source: external.sourceName || external.source || "-",
      })
      : unmapped
        ? t("mapping.unmapped")
        : `${right.name} ${mappingFrameLabel(right, pair.rightFrameIndex)}`;
    const rightDisplayLabel = !unmapped && previewMode === "cutout"
      ? `${rightLabel} | cutout`
      : rightLabel;
    const sourceFit = isExternalOnly
      ? { mode: "fill", label: t("mapping.mappedBy", { names: externalNames }) }
      : unmapped
        ? { mode: "fill", label: t("mapping.unmapped") }
        : mappingPreviewFit(pair);
    const [leftSource, rightSource, targetHdInfo] = await Promise.all([
      cachedMappingPreviewImage(
        mappingPreviewUrl("original", left, pair.leftFrameIndex)
      ),
      unmapped
        ? Promise.resolve("")
        : cachedMappingPreviewImage(
          mappingPreviewUrl(
            previewMode === "cutout" ? "cutout" : "original",
            right,
            pair.rightFrameIndex
          )
        ),
      fetchMappingHdInfo(left, pair.leftFrameIndex),
    ]);
    if (renderToken !== state.mappingPreviewRenderToken) {
      return;
    }
    const hasTargetHd = Boolean(targetHdInfo.available);
    const activeHdMode = hasTargetHd
      ? (persisted.preferredMappingPreviewHdMode || "split")
      : "original";
    syncMappingHdModeButtons(hasTargetHd, activeHdMode);
    const targetHdSource = hasTargetHd && activeHdMode !== "original"
      ? await cachedMappingPreviewImage(
        imageApiUrl(left, pair.leftFrameIndex, {
          variant: "hd",
          scale: targetHdInfo.scale || undefined,
          v: targetHdInfo.updatedAt || undefined,
        })
      )
      : "";
    if (renderToken !== state.mappingPreviewRenderToken) {
      return;
    }
    disconnectMappingPreviewObserver();
    elements.mappingPreviewStage.replaceChildren();
    const hasHdSideBySide =
      hasTargetHd && activeHdMode === "side-by-side" && Boolean(targetHdSource);
    const scaleSuffix = targetHdInfo.scale ? ` ${targetHdInfo.scale}x` : "";
    const leftDisplayLabel = hasTargetHd && activeHdMode !== "original"
      ? hasHdSideBySide
        ? t("mapping.captionOrig", { label: leftLabel })
        : activeHdMode === "split"
          ? t("mapping.captionSplit", { label: leftLabel, scale: scaleSuffix })
          : t("mapping.captionHd", { label: leftLabel, scale: scaleSuffix })
      : leftLabel;
    const hdFigure = hasHdSideBySide
      ? mappingPreviewFigure(
        targetHdSource,
        t("mapping.captionHd", { label: leftLabel, scale: scaleSuffix }),
        "mapping-preview-hd",
        "fill"
      )
      : null;
    if (hdFigure) {
      const hdImage = hdFigure.querySelector("img");
      if (hdImage) {
        hdImage.classList.add("mapping-preview-hd-image");
        hdImage.draggable = false;
        const updateHdResolution = () => {
          if (hdImage.naturalWidth && hdImage.naturalHeight) {
            setMappingPreviewResolution(
              hdFigure,
              hdImage.naturalWidth,
              hdImage.naturalHeight
            );
          }
        };
        if (hdImage.complete) {
          updateHdResolution();
        } else {
          hdImage.addEventListener("load", updateHdResolution, { once: true });
        }
      }
      const hdCanvas = hdFigure.querySelector(".mapping-preview-canvas");
      if (hdCanvas) {
        hdCanvas.addEventListener("dblclick", () => {
          openStandaloneImagePopup(targetHdSource, `${leftLabel} HD`);
        });
      }
    }
    const leftFigure = mappingPreviewFigure(
      leftSource,
      leftDisplayLabel,
      "mapping-preview-low",
      "fill"
    );
    attachMappingTargetHdOverlay({
      leftFigure,
      leftLabel,
      targetHdInfo,
      targetHdSource,
      hdMode: activeHdMode,
    });
    const rightFigure = mappingPreviewFigure(
      rightSource,
      rightDisplayLabel,
      "mapping-preview-high",
      sourceFit.mode,
      {
        unmapped,
        unmappedText: isExternalOnly
          ? t("mapping.mappedBy", { names: externalNames })
          : t("mapping.unmapped"),
      }
    );
    const cropWindow = document.createElement("div");
    cropWindow.className = "mapping-cover-crop-window";
    cropWindow.hidden = true;
    cropWindow.setAttribute("aria-hidden", "true");
    rightFigure
      .querySelector(".mapping-preview-surface")
      .append(cropWindow);
    const needsAsyncAdventureFrame = !unmapped
      && pair?.process?.algorithm === "special.adventure-frame"
      && !mappingExplicitCrop(pair.process, true);
    rightFigure.classList.toggle("is-processing", needsAsyncAdventureFrame);
    const currentPairKey = mappingPairKey(pair);
    const pendingPreview = persisted.pendingMapping;
    let isSamePair = currentPairKey === state.mappingPreviewPairKey;
    if (
      pendingPreview
      && (!pendingPreview.mappingName
        || pendingPreview.mappingName === state.mappingLoadedName)
      && pendingPreview.pairKey === currentPairKey
    ) {
      persisted.pendingMapping = null;
      state.mappingPreviewPairKey = currentPairKey;
      state.mappingPreviewZoomManual = Boolean(pendingPreview.zoomManual);
      if (state.mappingPreviewZoomManual && pendingPreview.zoom !== null) {
        setMappingPreviewZoom(pendingPreview.zoom);
      }
      state.mappingPreviewPanX = pendingPreview.panX !== null
        ? clamp01(pendingPreview.panX)
        : 0.5;
      state.mappingPreviewPanY = pendingPreview.panY !== null
        ? clamp01(pendingPreview.panY)
        : 0.5;
      state.mappingPreviewBounds = { width: 0, height: 0 };
      isSamePair = true;
    } else if (!isSamePair) {
      state.mappingPreviewPairKey = currentPairKey;
      state.mappingPreviewZoomManual = false;
      state.mappingPreviewPanX = 0.5;
      state.mappingPreviewPanY = 0.5;
      state.mappingPreviewBounds = { width: 0, height: 0 };
    }
    const viewport = document.createElement("div");
    viewport.className = "mapping-comparison-viewport";
    const comparison = document.createElement("div");
    comparison.className = "mapping-comparison side-by-side";
    const stage = document.createElement("div");
    stage.className = "mapping-comparison-stage";
    const divider = document.createElement("span");
    divider.className = "mapping-comparison-divider";
    divider.setAttribute("aria-hidden", "true");
    let hdDivider = null;
    if (hdFigure) {
      hdDivider = document.createElement("span");
      hdDivider.className = "mapping-comparison-divider";
      hdDivider.setAttribute("aria-hidden", "true");
      stage.append(hdFigure, hdDivider, leftFigure, divider, rightFigure);
    } else {
      stage.append(leftFigure, divider, rightFigure);
    }
    const { scrollX, spacerX, scrollY, spacerY } = createDualPaneScrollbars();
    comparison.append(stage, scrollY, scrollX);
    viewport.append(comparison);

    const dualSync = attachDualPaneSync({
      stage,
      extraLeftPane: hdFigure?.querySelector(".mapping-preview-canvas") || null,
      extraLeftSurface: hdFigure?.querySelector(".mapping-preview-surface") || null,
      extraLeftDivider: hdDivider,
      leftPane: leftFigure.querySelector(".mapping-preview-canvas"),
      rightPane: rightFigure.querySelector(".mapping-preview-canvas"),
      leftSurface: leftFigure.querySelector(".mapping-preview-surface"),
      rightSurface: rightFigure.querySelector(".mapping-preview-surface"),
      divider,
      scrollX,
      spacerX,
      scrollY,
      spacerY,
      getPan: () => ({
        x: state.mappingPreviewPanX,
        y: state.mappingPreviewPanY,
      }),
      setPan: (x, y) => {
        state.mappingPreviewPanX = x;
        state.mappingPreviewPanY = y;
        scheduleViewStateSave();
      },
      onCtrlWheel: (event) => {
        event.preventDefault();
        const currentIndex = MAPPING_PREVIEW_ZOOM_LEVELS.indexOf(
          normalizeMappingPreviewZoom(state.mappingPreviewZoom)
        );
        const baseIndex = currentIndex >= 0 ? currentIndex : 2;
        const nextIndex = Math.min(
          MAPPING_PREVIEW_ZOOM_LEVELS.length - 1,
          Math.max(0, baseIndex + (event.deltaY < 0 ? 1 : -1))
        );
        state.mappingPreviewZoomManual = true;
        setMappingPreviewZoom(MAPPING_PREVIEW_ZOOM_LEVELS[nextIndex]);
        state.mappingPreviewFit?.();
        scheduleViewStateSave();
      },
    });

    const footer = document.createElement("div");
    footer.className = "mapping-comparison-footer";
    const captions = document.createElement("div");
    captions.className = "mapping-comparison-captions";
    if (hdFigure) {
      captions.classList.add("is-triple");
      captions.append(
        hdFigure._captionElement,
        leftFigure._captionElement,
        rightFigure._captionElement
      );
    } else {
      const footerDivider = document.createElement("span");
      footerDivider.className = "mapping-comparison-divider";
      footerDivider.setAttribute("aria-hidden", "true");
      captions.append(
        leftFigure._captionElement,
        rightFigure._captionElement,
        footerDivider
      );
    }
    const note = document.createElement("div");
    note.className = "mapping-scale-note";
    note.hidden = true;
    footer.append(captions, note);

    const cropOverlay = {
      pair,
      stage,
      window: cropWindow,
      asyncAdventureTransform: null,
    };
    elements.mappingPreviewStage.append(viewport, footer);
    fitMappingSideBySidePreview(
      viewport,
      comparison,
      dualSync,
      note,
      leftFigure,
      rightFigure,
      sourceFit,
      isSamePair,
      unmapped ? null : cropOverlay,
      Boolean(hdFigure)
    );
    if (!unmapped) {
      void applyMappingProcessPreview(
        pair,
        leftFigure,
        rightFigure,
        renderToken,
        cropOverlay
      );
    }
    elements.mappingPreviewTitle.textContent =
      `${leftLabel} -> ${rightDisplayLabel}`;
    elements.mappingPreviewDetail.textContent = isExternalOnly
      ? t("mapping.detailExternal", {
        names: externalNames,
        mapping: state.mappingData.mappingName || "",
      })
      : unmapped
        ? t("mapping.detailUnmapped", {
          mapping: state.mappingData.mappingName || "",
        })
        : external
          ? t("mapping.detailConflict", {
            names: externalNames,
            mode: mappingModeLabel(pair),
            mapping: state.mappingData.mappingName || "",
          })
          : t("mapping.detailNormal", {
            mode: mappingModeLabel(pair),
            mapping: state.mappingData.mappingName || "",
            revision: state.mappingData.maskRevision || 0,
          });
    const process = isExternalOnly
      ? t("mapping.processExternal", {
        source: external.source || external.sourceName || "-",
        names: externalNames,
      })
      : unmapped
        ? t("mapping.unmapped")
        : pair.process && Object.keys(pair.process).length
          ? Object.entries(pair.process)
            .map(([key, value]) => (
              `${key}=`
              + (value && typeof value === "object"
                ? JSON.stringify(value)
                : value)
            ))
            .join(", ")
          : t("mapping.processNone");
    elements.mappingPreviewProcess.textContent = process;
  }

  async function loadMappingData(name = state.selectedMappingName, force = true) {
    if (!name) {
      state.mappingData = null;
      state.mappingLoadedName = "";
      state.selectedPairKey = "";
      renderMappingFrames();
      renderMappingPreview();
      return;
    }
    if (!force && state.mappingLoadedName === name && state.mappingData) {
      renderMappingFrames();
      renderMappingPreview();
      return;
    }
    const desiredPairKey =
      (state.mappingLoadedName === name && state.selectedPairKey)
        ? state.selectedPairKey
        : persisted.selectedPairByMapping[name]
          || (state.selectedMappingName === name ? state.selectedPairKey : "");
    state.mappingLoading = true;
    state.selectedMappingName = name;
    state.mappingLoadedName = "";
    state.mappingData = null;
    state.selectedPairKey = "";
    renderMappings();
    renderMappingFrames();
    renderMappingPreview();
    try {
      const result = await request(
        defPairingApiUrl("/mapping/def-pairing/api/select-mapping"),
        {
          method: "POST",
          body: JSON.stringify({ name }),
        }
      );
      const data = result.data || {};
      data.mappingName = data.mappingName || result.mapping || name;
      state.mappingData = data;
      state.mappingLoadedName = name;
      state.mappingLoadRevision += 1;
      const pairs = allMappingPairs();
      const restoredPair = desiredPairKey
        ? pairs.find((pair) => mappingPairKey(pair) === desiredPairKey)
        : null;
      state.selectedPairKey = restoredPair
        ? mappingPairKey(restoredPair)
        : pairs.length ? mappingPairKey(pairs[0]) : "";
      if (state.selectedPairKey) {
        rememberSelectedPairForMapping(name, state.selectedPairKey);
      }
      persisted.mappingDataHydrated = true;
    } catch (error) {
      state.mappingData = null;
      state.mappingLoadedName = "";
      state.selectedPairKey = "";
      handleError(error);
    } finally {
      state.mappingLoading = false;
      renderMappingFrames();
      renderMappingPreview();
      if (state.mappingData) {
        const savedScroll = persisted.pendingMappingFrameScroll;
        persisted.pendingMappingFrameScroll = null;
        requestAnimationFrame(() => {
          if (savedScroll !== null && savedScroll > 0) {
            elements.mappingFrameList.scrollTop = savedScroll;
          } else {
            const active = elements.mappingFrameList.querySelector(
              ".mapping-frame-row.active"
            );
            active?.scrollIntoView({ block: "nearest" });
          }
        });
        scheduleViewStateSave();
      }
    }
  }

  function indexTree(groups) {
    state.nodes.clear();
    state.parents.clear();
    state.resourceNodeIds.clear();
    const append = (nodes, depth, parentId, inheritedVirtualGroup = false) => {
      for (const node of nodes || []) {
        node.virtualGroup = inheritedVirtualGroup || Boolean(node.virtualGroup);
        state.nodes.set(node.id, { ...node, depth });
        state.parents.set(node.id, parentId);
        for (const fileId of node.fileIds || []) {
          if (!state.resourceNodeIds.has(fileId)) {
            state.resourceNodeIds.set(fileId, node.id);
          }
        }
        append(node.children, depth + 1, node.id, node.virtualGroup);
      }
    };
    append(groups, 0, "");
  }

  function expandParents(nodeId) {
    let changed = false;
    let parentId = state.parents.get(nodeId);
    while (parentId) {
      if (!state.expanded.has(parentId)) {
        state.expanded.add(parentId);
        changed = true;
      }
      parentId = state.parents.get(parentId);
    }
    return changed;
  }

  function treeContainsNode(node, nodeId) {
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

  function scrollTreeNodeIntoView(nodeId) {
    if (!nodeId) {
      return;
    }
    const row = elements.tree.querySelector(
      `[data-node-id="${CSS.escape(nodeId)}"]`
    );
    if (!row) {
      return;
    }
    const containerRect = elements.tree.getBoundingClientRect();
    const rowRect = row.getBoundingClientRect();
    if (containerRect.height <= 0) {
      row.scrollIntoView({ block: "nearest" });
      return;
    }
    if (rowRect.top < containerRect.top) {
      elements.tree.scrollTop -= containerRect.top - rowRect.top;
    } else if (rowRect.bottom > containerRect.bottom) {
      elements.tree.scrollTop += rowRect.bottom - containerRect.bottom;
    }
  }

  function syncTreeToResource(resourceId, { scroll = true } = {}) {
    if (!resourceId || !state.tree) {
      return;
    }
    const currentNode = state.nodes.get(state.selectedNodeId);
    const nodeId = (currentNode?.fileIds || []).includes(resourceId)
      ? currentNode.id
      : state.resourceNodeIds.get(resourceId);
    if (!nodeId || !state.nodes.has(nodeId)) {
      return;
    }
    let needsRender = false;
    if (treeSearchActive() && !treeContainsNode(filteredTree(), nodeId)) {
      state.treeSearch = "";
      elements.treeSearch.value = "";
      needsRender = true;
    }
    if (expandParents(nodeId)) {
      needsRender = true;
    }
    if (state.selectedNodeId !== nodeId) {
      state.selectedNodeId = nodeId;
      needsRender = true;
    }
    if (needsRender) {
      renderTree();
    }
    if (scroll) {
      scrollTreeNodeIntoView(nodeId);
    }
  }

  function descendants(node) {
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

  function directResources(node) {
    return (node?.fileIds || [])
      .map((id) => state.resources.get(id))
      .filter(Boolean);
  }

  function nodeResources(node, recursive = true) {
    const nodes = recursive ? descendants(node) : [node];
    const ids = new Set();
    for (const value of nodes) {
      for (const id of value.fileIds || []) {
        ids.add(id);
      }
    }
    return [...ids].map((id) => state.resources.get(id)).filter(Boolean);
  }

  function firstResourceNode(nodes) {
    for (const node of nodes || []) {
      if (node.fileIds?.length) {
        return node;
      }
    }
    for (const node of nodes || []) {
      const child = firstResourceNode(node.children);
      if (child) {
        return child;
      }
    }
    return null;
  }

  function countNode(node) {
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
        selected += state.selectedIds.has(resource.id) ? 1 : 0;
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

  function schemeSummary(node) {
    const schemes = new Set();
    const schemeNames = new Map(
      (state.schemes || []).map((scheme) => [scheme.algorithm, scheme.name])
    );
    const schemeLabel = (value) => {
      const key = value.algorithm || "realesrgan";
      return schemeNames.get(key) || key;
    };
    const collect = (value) => {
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

  function treeSearchActive() {
    return state.treeSearch.trim().length > 0;
  }

  function filteredTree() {
    if (!state.tree) {
      return null;
    }
    const query = state.treeSearch.trim().toLocaleLowerCase();
    if (!query) {
      return state.tree;
    }

    const filterNode = (node, includeSubtree = false) => {
      const nodeDisplayName = node.virtualGroup
        ? t("tree.fileStructure")
        : String(node.name || "");
      const selfMatches = nodeDisplayName
        .toLocaleLowerCase()
        .includes(query);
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

    return filterNode(state.tree);
  }

  function updateAllNodeCounts() {
    if (state.tree) {
      countNode(state.tree);
    }
  }

  function setCheckboxState(check, stateName) {
    check.classList.remove(
      "check-state-ready",
      "check-state-selected",
      "check-state-partial-selected",
      "check-state-generated",
      "check-state-partial-generated",
      "check-state-partial-generated-disabled",
      "check-state-disabled"
    );
    check.classList.add(`check-state-${stateName}`);
  }

  function expandAllTreeNodes() {
    state.expanded = new Set(
      [...state.nodes.values()]
        .filter((node) => node.children?.length)
        .map((node) => node.id)
    );
    renderTree();
    scheduleViewStateSave();
  }

  function collapseAllTreeNodes() {
    state.expanded.clear();
    renderTree();
    scheduleViewStateSave();
  }

  function renderTree() {
    elements.tree.replaceChildren();
    const visibleTree = filteredTree();
    const searching = treeSearchActive();
    const append = (nodes) => {
      for (const node of nodes || []) {
        const row = document.createElement("div");
        row.className = "tree-row";
        row.classList.toggle("active", node.id === state.selectedNodeId);
        row.setAttribute("role", "treeitem");
        row.tabIndex = 0;
        row.draggable = !node.virtualRoot
          && !node.configuredRoot
          && !node.virtualGroup;
        row.dataset.nodeId = node.id;

        const check = document.createElement("input");
        check.type = "checkbox";
        check.className = "tree-check";
        const completed =
          node.totalCount > 0 && node.generatedCount === node.totalCount;
        const fullySelected =
          !node.skipGeneration
          && node.selectableCount > 0
          && node.selectedCount === node.selectableCount;
        const partiallySelected =
          !node.skipGeneration
          && !completed
          && node.selectedCount > 0
          && node.selectedCount < node.selectableCount;
        check.disabled = node.skipGeneration
          || node.selectableCount === 0;
        check.checked = completed || fullySelected;
        check.indeterminate = partiallySelected;
        let checkState = "ready";
        if (fullySelected) {
          checkState = "selected";
        } else if (partiallySelected) {
          checkState = "partial-selected";
        } else if (completed) {
          checkState = "generated";
        } else if (node.generatedCount > 0) {
          checkState = check.disabled
            ? "partial-generated-disabled"
            : "partial-generated";
        } else if (node.skipGeneration) {
          checkState = "disabled";
        } else if (check.disabled) {
          checkState = "disabled";
        }
        setCheckboxState(check, checkState);
        if (fullySelected) {
          check.title = t("tree.checkAllSelected", {
            selected: node.selectedCount,
            selectable: node.selectableCount,
          });
        } else if (partiallySelected) {
          check.title = t("tree.checkPartialSelected", {
            selected: node.selectedCount,
            selectable: node.selectableCount,
          });
        } else if (completed) {
          check.title = t("tree.checkGenerated", {
            generated: node.generatedCount,
            total: node.totalCount,
          });
        } else if (node.skipGeneration) {
          check.title = t("tree.checkDisabledSkip");
        } else if (node.generatedCount > 0 && check.disabled) {
          check.title = t("tree.checkPartialUnavailable", {
            generated: node.generatedCount,
            total: node.totalCount,
          });
        } else if (node.generatedCount > 0) {
          check.title = t("tree.checkPartialSelectedWithGenerated", {
            generated: node.generatedCount,
            total: node.totalCount,
            selected: node.selectedCount,
            selectable: node.selectableCount,
          });
        } else if (check.disabled) {
          check.title = t("tree.checkDisabledNone");
        } else {
          check.title = t("tree.checkSelectable");
        }
        check.addEventListener("click", (event) => {
          event.stopPropagation();
          setNodeSelection(node, check.checked);
        });
        const toggle = document.createElement("span");
        toggle.className = "tree-toggle";
        toggle.textContent = node.children?.length
          ? (searching || state.expanded.has(node.id) ? "v" : ">")
          : "";
        toggle.addEventListener("click", (event) => {
          event.stopPropagation();
          if (searching) {
            return;
          }
          if (state.expanded.has(node.id)) {
            state.expanded.delete(node.id);
          } else {
            state.expanded.add(node.id);
          }
          renderTree();
          scheduleViewStateSave();
        });
        const displayName = node.virtualGroup
          ? t("tree.fileStructure")
          : node.name;
        const name = document.createElement("span");
        name.className = "tree-name";
        name.textContent = displayName;
        name.title = node.virtualGroup
          ? t("tree.autoManagedTooltip")
          : displayName;
        const main = document.createElement("span");
        main.className = "tree-main tree-cell";
        main.style.paddingLeft =
          `${5 + Math.max(0, state.nodes.get(node.id).depth - 1) * 10}px`;
        main.append(check, toggle, name);

        const scheme = document.createElement("span");
        scheme.className = "tree-scheme tree-cell";
        scheme.textContent = schemeSummary(node);
        scheme.title = scheme.textContent;

        const totalCount = document.createElement("span");
        totalCount.className = "tree-attribute tree-number tree-cell";
        totalCount.textContent =
          `${node.generatedCount || 0}/${node.totalCount || 0}`;
        totalCount.title = t("tree.totalTooltip", {
          generated: node.generatedCount || 0,
          total: node.totalCount || 0,
        });

        row.append(main, scheme, totalCount);

        row.addEventListener("click", () => {
          const previousId = state.currentId;
          state.selectedNodeId = node.id;
          resetRowSelectionForResources(filteredResources(), true);
          renderTree();
          renderFiles();
          updateSelectionSummary();
          if (previousId !== state.currentId || !state.preview.id) {
            showRowSelectionPreview();
          }
          scheduleViewStateSave();
        });
        row.addEventListener("keydown", (event) => {
          if (event.key === "Enter" || event.key === " ") {
            event.preventDefault();
            row.click();
          }
        });
        row.addEventListener("contextmenu", (event) => {
          event.preventDefault();
          event.stopPropagation();
          openTreeMenu(event, node);
        });
        row.addEventListener("dragstart", (event) => {
          event.dataTransfer.effectAllowed = "move";
          event.dataTransfer.setData("application/x-aihd-tree", JSON.stringify({
            groupIndex: node.groupIndex,
            path: node.path || [],
          }));
        });
        row.addEventListener("dragover", (event) => {
          if (node.virtualGroup) {
            return;
          }
          event.preventDefault();
          if (node.virtualRoot || node.configuredRoot) {
            if (event.dataTransfer.types.includes("application/x-aihd-resources")) {
              row.classList.add("drop-target");
              event.dataTransfer.dropEffect = "move";
            }
            return;
          }
          row.classList.remove("drop-before", "drop-after", "drop-target");
          if (event.dataTransfer.types.includes("application/x-aihd-resources")) {
            row.classList.add("drop-target");
          } else if (event.dataTransfer.types.includes("application/x-aihd-tree")) {
            const rect = row.getBoundingClientRect();
            row.classList.add(event.clientY < rect.top + rect.height / 2
              ? "drop-before"
              : "drop-after");
          }
          event.dataTransfer.dropEffect = "move";
        });
        row.addEventListener("dragleave", () => {
          row.classList.remove("drop-before", "drop-after", "drop-target");
        });
        row.addEventListener("drop", async (event) => {
          event.preventDefault();
          if (node.virtualGroup) {
            return;
          }
          if (node.virtualRoot || node.configuredRoot) {
            if (event.dataTransfer.types.includes("application/x-aihd-resources")) {
              try {
                const ids = JSON.parse(
                  event.dataTransfer.getData("application/x-aihd-resources")
                );
                await treeOperation({
                  operation: "move-resources",
                  groupIndex: -1,
                  path: [],
                  ids,
                });
              } catch (error) {
                handleError(error);
              }
            }
            return;
          }
          const position = row.classList.contains("drop-before")
            ? "before"
            : "after";
          row.classList.remove("drop-before", "drop-after", "drop-target");
          try {
            if (event.dataTransfer.types.includes("application/x-aihd-resources")) {
              const ids = JSON.parse(
                event.dataTransfer.getData("application/x-aihd-resources")
              );
              await treeOperation({
                operation: "move-resources",
                groupIndex: node.groupIndex,
                path: node.path,
                ids,
              });
            } else if (event.dataTransfer.types.includes("application/x-aihd-tree")) {
              const source = JSON.parse(
                event.dataTransfer.getData("application/x-aihd-tree")
              );
              await treeOperation({
                operation: "move-node",
                groupIndex: source.groupIndex,
                path: source.path || [],
                targetGroupIndex: node.groupIndex,
                targetPath: node.path || [],
                after: position === "after",
              });
            }
          } catch (error) {
            handleError(error);
          }
        });

        elements.tree.append(row);
        if (searching || state.expanded.has(node.id)) {
          append(node.children);
        }
      }
    };
    append(visibleTree?.children || []);
    if (searching && !visibleTree) {
      const empty = document.createElement("div");
      empty.className = "tree-empty";
      empty.textContent = t("tree.emptySearch");
      elements.tree.append(empty);
    }
    elements.treeCount.textContent = t("tree.resourceCount", {
      count: state.resources.size,
    });
    elements.addGroupButton.disabled = false;
    elements.saveTreeButton.disabled = false;
    elements.expandTreeButton.disabled = searching;
    elements.collapseTreeButton.disabled = searching;
    requestAnimationFrame(syncTreeTableScrollbar);
  }

  function setNodeSelection(node, selected) {
    const ids = nodeResources(node, true)
      .filter((resource) => resource.selectable)
      .map((resource) => resource.id);
    for (const id of ids) {
      const resource = state.resources.get(id);
      if (!resource) {
        continue;
      }
      if (selected) {
        state.selectedIds.add(id);
        resource.selected = true;
      } else {
        state.selectedIds.delete(id);
        resource.selected = false;
      }
    }
    updateAllNodeCounts();
    renderTree();
    renderFiles();
    updateSelectionSummary();
    queueSelectionSave();
  }

  function filteredResources() {
    const query = state.search.trim().toLowerCase();
    let resources;
    if (query) {
      resources = [...state.resources.values()]
        .filter((resource) => {
          return resource.path.toLowerCase().includes(query)
            || resource.fileName.toLowerCase().includes(query)
            || (resource.sourcePath || "").toLowerCase().includes(query);
        })
        .sort((left, right) => left.path.localeCompare(right.path));
    }
    else {
      const node = state.nodes.get(state.selectedNodeId);
      resources = directResources(node)
        .sort((left, right) => left.path.localeCompare(right.path));
    }
    if (state.fileStatusFilter === "generated") {
      return resources.filter((resource) => resource.generated);
    }
    if (state.fileStatusFilter === "ungenerated") {
      return resources.filter((resource) => !resource.generated);
    }
    return resources;
  }

  function setFileStatusFilter(filter) {
    const previousId = state.currentId;
    state.fileStatusFilter = filter;
    for (const button of elements.fileStatusButtons) {
      button.classList.toggle(
        "active",
        button.dataset.fileStatus === filter
      );
    }
    resetRowSelectionForResources(filteredResources(), true);
    renderFiles();
    updateSelectionSummary();
    if (previousId !== state.currentId || !state.preview.id) {
      showRowSelectionPreview();
    }
    scheduleViewStateSave();
  }

  function fileColumnConfig() {
    return {
      table: elements.fileTable,
      columns: state.fileColumns,
      resizerKey: "fileResizer",
      columnDataKey: "fileColumn",
      selector: ".file-header-cell[data-file-column]",
      order: [
        "name",
        "path",
        "type",
        "resolution",
        "frames",
        "seed",
        "mapping",
        "state",
        "updated",
      ],
      minimums: {
        name: 70,
        path: 80,
        type: 76,
        resolution: 54,
        frames: 52,
        seed: 66,
        mapping: 65,
        state: 50,
        updated: 92,
      },
      cssPrefix: "file",
      bodyClass: "file-column-resizing",
      resizers: elements.fileColumnResizers,
    };
  }

  function treeColumnConfig() {
    return {
      table: elements.treeTable,
      columns: state.treeColumns,
      resizerKey: "treeResizer",
      columnDataKey: "treeColumn",
      selector: ".tree-header-cell[data-tree-column]",
      order: ["name", "scheme", "total"],
      minimums: {
        name: 120,
        scheme: 62,
        total: 72,
      },
      cssPrefix: "tree",
      bodyClass: "tree-column-resizing",
      resizers: elements.treeColumnResizers,
    };
  }

  function mappingColumnConfig() {
    return {
      table: elements.mappingFrameTable,
      columns: state.mappingColumns,
      resizerKey: "mappingColumnResizer",
      columnDataKey: "mappingColumn",
      selector: ".mapping-frame-header [data-mapping-column]",
      order: [
        "targetPath",
        "targetFrame",
        "targetPic",
        "sourcePath",
        "sourceFrame",
        "sourcePic",
        "mode",
      ],
      minimums: {
        targetPath: 80,
        targetFrame: 50,
        targetPic: 36,
        sourcePath: 80,
        sourceFrame: 50,
        sourcePic: 36,
        mode: 64,
      },
      cssPrefix: "mapping",
      bodyClass: "mapping-table-column-resizing",
      resizers: elements.mappingColumnResizers,
    };
  }

  function setTableColumnWeights(config, weights = config.columns.weights) {
    for (const key of config.order) {
      config.table.style.setProperty(
        `--${config.cssPrefix}-${key}-weight`,
        `${weights[key]}fr`
      );
    }
  }

  function setFileColumnWeights(weights = state.fileColumns.weights) {
    setTableColumnWeights(fileColumnConfig(), weights);
  }

  function setTreeColumnWeights(weights = state.treeColumns.weights) {
    setTableColumnWeights(treeColumnConfig(), weights);
  }

  function setMappingColumnWeights(weights = state.mappingColumns.weights) {
    setTableColumnWeights(mappingColumnConfig(), weights);
  }

  function tableColumnWidths(config) {
    const values = {};
    for (const cell of config.table.querySelectorAll(config.selector)) {
      values[cell.dataset[config.columnDataKey]] =
        cell.getBoundingClientRect().width;
    }
    return values;
  }

  function beginTableColumnResize(event, config) {
    if (event.button !== 0) {
      return;
    }
    event.preventDefault();
    const column = event.currentTarget.dataset[config.resizerKey];
    const index = config.order.indexOf(column);
    if (index < 0 || index + 1 >= config.order.length) {
      return;
    }
    config.columns.activeResizer = column;
    config.columns.startX = event.clientX;
    config.columns.startWidths = tableColumnWidths(config);
    config.columns.weights = { ...config.columns.startWidths };
    setTableColumnWeights(config);
    event.currentTarget.setPointerCapture(event.pointerId);
    document.body.classList.add(config.bodyClass);
  }

  function moveTableColumnResize(event, config) {
    const column = config.columns.activeResizer;
    if (!column) {
      return;
    }
    event.preventDefault();
    const index = config.order.indexOf(column);
    if (index < 0 || index + 1 >= config.order.length) {
      return;
    }
    const previous = config.order[index];
    const next = config.order[index + 1];
    const combined =
      config.columns.startWidths[previous]
      + config.columns.startWidths[next];
    if (combined < config.minimums[previous] + config.minimums[next]) {
      return;
    }
    const previousWidth = Math.min(
      combined - config.minimums[next],
      Math.max(
        config.minimums[previous],
        config.columns.startWidths[previous]
          + event.clientX
          - config.columns.startX
      )
    );
    config.columns.weights[previous] = previousWidth;
    config.columns.weights[next] = combined - previousWidth;
    setTableColumnWeights(config);
  }

  function finishTableColumnResize(event, config) {
    if (!config.columns.activeResizer) {
      return;
    }
    if (event.currentTarget.hasPointerCapture(event.pointerId)) {
      event.currentTarget.releasePointerCapture(event.pointerId);
    }
    config.columns.activeResizer = "";
    document.body.classList.remove(config.bodyClass);
    savePersistedLayout();
  }

  function resizeTableColumnWithKeyboard(event, config) {
    if (event.key !== "ArrowLeft" && event.key !== "ArrowRight") {
      return;
    }
    event.preventDefault();
    const column = event.currentTarget.dataset[config.resizerKey];
    const index = config.order.indexOf(column);
    if (index < 0 || index + 1 >= config.order.length) {
      return;
    }
    const previous = config.order[index];
    const next = config.order[index + 1];
    const widths = tableColumnWidths(config);
    const delta = event.key === "ArrowRight" ? 16 : -16;
    const combined = widths[previous] + widths[next];
    if (combined < config.minimums[previous] + config.minimums[next]) {
      return;
    }
    const previousWidth = Math.min(
      combined - config.minimums[next],
      Math.max(config.minimums[previous], widths[previous] + delta)
    );
    config.columns.weights = { ...widths };
    config.columns.weights[previous] = previousWidth;
    config.columns.weights[next] = combined - previousWidth;
    setTableColumnWeights(config);
    scheduleLayoutSave();
  }

  function bindTableColumnResizers(config) {
    for (const resizer of config.resizers) {
      resizer.addEventListener(
        "pointerdown",
        (event) => beginTableColumnResize(event, config)
      );
      resizer.addEventListener(
        "pointermove",
        (event) => moveTableColumnResize(event, config)
      );
      resizer.addEventListener(
        "pointerup",
        (event) => finishTableColumnResize(event, config)
      );
      resizer.addEventListener(
        "pointercancel",
        (event) => finishTableColumnResize(event, config)
      );
      resizer.addEventListener(
        "keydown",
        (event) => resizeTableColumnWithKeyboard(event, config)
      );
    }
  }

  function formatGeneratedUpdatedAt(timestampMs) {
    const value = Number(timestampMs);
    if (!Number.isFinite(value) || value <= 0) {
      return "";
    }
    const date = new Date(value);
    if (Number.isNaN(date.getTime())) {
      return "";
    }
    const pad = (number) => String(number).padStart(2, "0");
    return `${date.getFullYear()}-${pad(date.getMonth() + 1)}-${pad(date.getDate())} `
      + `${pad(date.getHours())}:${pad(date.getMinutes())}:${pad(date.getSeconds())}`;
  }

  function updateResourceUpdatedCell(cell, resource) {
    const formatted = resource?.hasGeneratedFiles
      ? formatGeneratedUpdatedAt(resource.generatedUpdatedAt)
      : "";
    cell.classList.toggle("has-updated", Boolean(formatted));
    cell.textContent = formatted || "-";
    cell.title = formatted
      ? t("files.updatedTooltip", { time: formatted })
      : t("files.updatedNone");
  }

  function resourceStateLabel(resource) {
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
      return state.selectedIds.has(resource.id)
        ? t("files.stateSelected")
        : t("files.statePartial");
    }
    if (state.selectedIds.has(resource.id)) {
      return t("files.stateSelected");
    }
    return t("files.stateReady");
  }

  function syncTableScrollbar(table, scroller, variable) {
    const scrollbarWidth = Math.max(
      0,
      scroller.offsetWidth - scroller.clientWidth
    );
    table.style.setProperty(variable, `${scrollbarWidth}px`);
  }

  function syncFileTableScrollbar() {
    syncTableScrollbar(
      elements.fileTable,
      elements.fileList,
      "--file-scrollbar-width"
    );
  }

  function syncTreeTableScrollbar() {
    syncTableScrollbar(
      elements.treeTable,
      elements.tree,
      "--tree-scrollbar-width"
    );
  }

  function syncMappingTableScrollbar() {
    syncTableScrollbar(
      elements.mappingFrameTable,
      elements.mappingFrameList,
      "--mapping-scrollbar-width"
    );
  }

  const resourceTypeDefinitions = {
    image: {
      labelKey: "files.typeImage",
      titleKey: "files.typeImageTitle",
      icon: '<svg viewBox="0 0 24 24" aria-hidden="true"><rect x="3" y="3" width="18" height="18" rx="2"/><circle cx="9" cy="9" r="2"/><path d="m21 15-3.086-3.086a2 2 0 0 0-2.828 0L6 21"/></svg>',
    },
    animation: {
      labelKey: "files.typeAnimation",
      titleKey: "files.typeAnimationTitle",
      icon: '<svg viewBox="0 0 24 24" aria-hidden="true"><rect x="3" y="4" width="18" height="16" rx="2"/><path d="M7 4v16M17 4v16M3 9h4M3 15h4M17 9h4M17 15h4"/><path d="m10 9 5 3-5 3z"/></svg>',
    },
    packed: {
      labelKey: "files.typeAtlas",
      titleKey: "files.typeAtlasTitle",
      icon: '<svg viewBox="0 0 24 24" aria-hidden="true"><path d="M18 22H4a2 2 0 0 1-2-2V6"/><path d="m22 13-1.296-1.296a2.41 2.41 0 0 0-3.408 0L11 18"/><circle cx="12" cy="8" r="2"/><rect x="6" y="2" width="16" height="16" rx="2"/></svg>',
    },
  };

  function resourceTypeKind(resource) {
    const isDef = typeof resource.isDef === "boolean"
      ? resource.isDef
      : Number(resource.type) === 2;
    if (!isDef) {
      return "image";
    }
    return resource.animation ? "animation" : "packed";
  }

  function createResourceTypeBadge(resource) {
    const kind = resourceTypeKind(resource);
    const definition = resourceTypeDefinitions[kind];
    const badge = document.createElement("span");
    badge.className = `resource-type-badge resource-type-${kind}`;
    badge.title = t(definition.titleKey);

    const icon = document.createElement("span");
    icon.className = "resource-type-icon";
    icon.setAttribute("aria-hidden", "true");
    icon.innerHTML = definition.icon;

    const label = document.createElement("span");
    label.className = "resource-type-label";
    label.textContent = t(definition.labelKey);
    badge.append(icon, label);
    return badge;
  }

  function formatResourceResolution(resource) {
    if (!resource.metadataLoaded) {
      return "…";
    }
    if (!resource.metadataAvailable) {
      return "-";
    }
    return `${resource.width}×${resource.height}`;
  }

  function formatResourceFrames(resource) {
    if (!resource.metadataLoaded) {
      return "…";
    }
    if (!resource.metadataAvailable) {
      return "-";
    }
    return String(Math.max(1, Number(resource.frameCount || 1)));
  }

  function updateResourceMetadataCells(resolutionCell, framesCell, resource) {
    if (resolutionCell) {
      resolutionCell.textContent = formatResourceResolution(resource);
      resolutionCell.title = !resource.metadataLoaded
        ? t("files.resolutionLoading")
        : resource.metadataAvailable
          ? t("files.resolutionValue", { width: resource.width, height: resource.height })
          : t("files.resolutionUnavailable");
    }
    if (framesCell) {
      framesCell.textContent = formatResourceFrames(resource);
      framesCell.title = !resource.metadataLoaded
        ? t("files.framesLoading")
        : resource.metadataAvailable
          ? t("files.framesValue", { count: Math.max(1, Number(resource.frameCount || 1)) })
          : t("files.framesUnavailable");
    }
  }

  function updateResourceMetadataRow(row, resource) {
    updateResourceMetadataCells(
      row.querySelector(".file-resolution"),
      row.querySelector(".file-frames"),
      resource
    );
  }

  function applyResourceMetadata(resources) {
    if (!Array.isArray(resources)) {
      return;
    }
    const rows = new Map();
    for (const row of elements.fileList.children) {
      if (row.dataset?.resourceId) {
        rows.set(row.dataset.resourceId, row);
      }
    }
    for (const item of resources) {
      const resource = state.resources.get(item.id);
      if (!resource) {
        continue;
      }
      resource.metadataLoaded = true;
      resource.metadataAvailable = Boolean(item.available);
      resource.width = Math.max(0, Number(item.width || 0));
      resource.height = Math.max(0, Number(item.height || 0));
      resource.frameCount = Math.max(0, Number(item.frameCount || 0));
      const row = rows.get(item.id);
      if (row) {
        updateResourceMetadataRow(row, resource);
      }
    }
  }

  function markResourceMetadataUnavailable(ids) {
    const rows = new Map();
    for (const row of elements.fileList.children) {
      if (row.dataset?.resourceId) {
        rows.set(row.dataset.resourceId, row);
      }
    }
    for (const id of ids) {
      const resource = state.resources.get(id);
      if (!resource) {
        continue;
      }
      resource.metadataLoaded = true;
      resource.metadataAvailable = false;
      resource.width = 0;
      resource.height = 0;
      resource.frameCount = 0;
      const row = rows.get(id);
      if (row) {
        updateResourceMetadataRow(row, resource);
      }
    }
  }

  async function pumpResourceMetadata() {
    if (state.metadataLoading || !state.metadataQueue.length) {
      return;
    }
    state.metadataLoading = true;
    const revision = state.metadataRevision;
    const ids = state.metadataQueue.splice(0, 64);
    try {
      const payload = await apiJson("POST", "resource-metadata", { ids });
      if (revision === state.metadataRevision) {
        applyResourceMetadata(payload.resources);
      }
    } catch {
      if (revision === state.metadataRevision) {
        markResourceMetadataUnavailable(ids);
      }
    } finally {
      if (revision === state.metadataRevision) {
        for (const id of ids) {
          state.metadataQueuedIds.delete(id);
        }
        state.metadataLoading = false;
        if (state.metadataQueue.length) {
          void pumpResourceMetadata();
        }
      }
    }
  }

  function queueResourceMetadata(resources) {
    let queued = false;
    for (const resource of resources) {
      if (
        resource.metadataLoaded
        || state.metadataQueuedIds.has(resource.id)
      ) {
        continue;
      }
      state.metadataQueuedIds.add(resource.id);
      state.metadataQueue.push(resource.id);
      queued = true;
    }
    if (queued) {
      void pumpResourceMetadata();
    }
  }

  function renderFiles() {
    const resources = filteredResources();
    const node = state.nodes.get(state.selectedNodeId);
    const statusLabels = {
      all: t("files.statusAll"),
      generated: t("files.statusGenerated"),
      ungenerated: t("files.statusUngenerated"),
    };
    const activeStatusLabel = statusLabels[state.fileStatusFilter] || "";
    elements.fileList.replaceChildren();
    elements.fileCount.textContent = state.fileStatusFilter === "all"
      ? t("files.countLabel", { count: resources.length })
      : t("files.countFilteredLabel", {
        count: resources.length,
        status: activeStatusLabel,
      });
    const nodeLabel = node
      ? (node.virtualGroup ? t("tree.fileStructure") : node.name || "")
      : "";
    elements.resourceNodeLabel.textContent = state.search
      ? t("files.searchHeader", { query: state.search })
      : state.fileStatusFilter === "all"
        ? nodeLabel
        : t("files.nodeFilteredHeader", {
          node: nodeLabel,
          status: activeStatusLabel,
        });
    if (!resources.length) {
      const empty = document.createElement("div");
      empty.className = "empty-state";
      empty.textContent = state.search
        ? t("files.emptySearch")
        : state.fileStatusFilter === "all"
          ? t("files.emptyCategory")
          : t("files.emptyFiltered", { status: activeStatusLabel });
      elements.fileList.append(empty);
      requestAnimationFrame(syncFileTableScrollbar);
      return;
    }

    for (const resource of resources) {
      const row = document.createElement("div");
      row.className = "file-row";
      row.classList.toggle("active", resource.id === state.currentId);
      row.classList.toggle("row-selected", state.selectedRowIds.has(resource.id));
      row.classList.toggle("selected", state.selectedIds.has(resource.id));
      row.setAttribute(
        "aria-selected",
        String(state.selectedRowIds.has(resource.id))
      );
      row.tabIndex = -1;
      row.draggable = true;
      row.dataset.resourceId = resource.id;
      row.addEventListener("dragstart", (event) => {
        const ids = state.selectedRowIds.has(resource.id)
          ? selectedRowResources().map((candidate) => candidate.id)
          : [resource.id];
        event.dataTransfer.effectAllowed = "move";
        event.dataTransfer.setData(
          "application/x-aihd-resources",
          JSON.stringify(ids)
        );
      });

      const check = document.createElement("input");
      check.type = "checkbox";
      check.className = "file-check";
      const selected = state.selectedIds.has(resource.id);
      check.checked = resource.generated || selected;
      check.disabled = !resource.selectable;
      let checkState = "ready";
      if (resource.generated) {
        checkState = "generated";
      } else if (resource.hasGeneratedFiles && !resource.selectable) {
        checkState = "partial-generated-disabled";
      } else if (!resource.selectable) {
        checkState = "disabled";
      } else if (selected) {
        checkState = "selected";
      } else if (resource.hasGeneratedFiles) {
        checkState = "partial-generated";
      }
      setCheckboxState(check, checkState);
      check.title = resource.generated
        ? t("files.checkGenerated")
        : resource.hasGeneratedFiles && !resource.selectable
          ? t("files.checkPartialUnavailable")
          : resource.unavailable
          ? t("files.checkDisabledDirect")
          : resource.excluded
            ? t("files.checkDisabledSkip")
            : resource.hasGeneratedFiles
              ? selected
                ? t("files.checkSelectedFill")
                : t("files.checkPartialFill")
              : selected
                ? t("files.checkAllSelected")
                : t("files.checkSelectable");
      check.addEventListener("click", (event) => {
        event.stopPropagation();
        toggleResource(resource);
      });
      const selectCell = document.createElement("span");
      selectCell.className = "file-select-cell";
      selectCell.append(check);
      row.append(selectCell);

      const name = document.createElement("span");
      name.className = "file-name";
      name.textContent = resource.fileName;
      name.title = resource.fileName;
      row.append(name);

      const path = document.createElement("span");
      path.className = "file-path";
      path.textContent = resource.path;
      path.title = resource.path;
      row.append(path);

      const type = document.createElement("span");
      type.className = "file-type";
      type.append(createResourceTypeBadge(resource));
      row.append(type);

      const resolution = document.createElement("span");
      resolution.className = "file-resolution";
      row.append(resolution);

      const frames = document.createElement("span");
      frames.className = "file-frames";
      row.append(frames);
      updateResourceMetadataCells(resolution, frames, resource);

      const seedCell = document.createElement("span");
      seedCell.className = "file-seed";
      const seedDisplay = formatResourceSeedCell(resource);
      const seedBadge = document.createElement("span");
      seedBadge.className = `file-seed-badge ${seedDisplay.stateClass}`;
      seedBadge.textContent = seedDisplay.label;
      seedBadge.title = seedDisplay.title;
      seedCell.append(seedBadge);
      row.append(seedCell);

      const mapping = document.createElement("span");
      mapping.className = "file-mapping";
      const mappingNames = resourceMappingNames(resource);
      mapping.classList.toggle("has-mapping", mappingNames.length > 0);
      const mappingText = document.createElement("span");
      mappingText.className = "file-mapping-text";
      mappingText.textContent = mappingNames.length
        ? mappingNames.join(", ")
        : "-";
      mapping.append(mappingText);
      mapping.title = mappingNames.length
        ? t("files.mappingConfigsTitle", { names: mappingNames.join(", ") })
        : t("files.mappingConfigsNoneTitle");
      row.append(mapping);

      const status = document.createElement("span");
      status.className = "file-state";
      status.classList.toggle("generated", resource.generated);
      status.classList.toggle("unavailable", resource.unavailable);
      status.classList.toggle("excluded", resource.excluded);
      status.textContent = resourceStateLabel(resource);
      row.append(status);

      const updated = document.createElement("span");
      updated.className = "file-updated";
      updateResourceUpdatedCell(updated, resource);
      row.append(updated);

      row.addEventListener("click", (event) => {
        selectResourceRow(resource.id, {
          toggle: event.ctrlKey || event.metaKey,
          range: event.shiftKey,
        });
      });
      row.addEventListener("contextmenu", (event) => {
        event.preventDefault();
        event.stopPropagation();
        if (!state.selectedRowIds.has(resource.id)) {
          state.selectedRowIds = new Set([resource.id]);
          state.selectionAnchorId = resource.id;
          state.currentId = resource.id;
          syncTreeToResource(resource.id, { scroll: false });
          renderFiles();
          updateSelectionSummary();
          showRowSelectionPreview();
        } else if (state.currentId !== resource.id) {
          state.currentId = resource.id;
          syncTreeToResource(resource.id, { scroll: false });
          renderFiles();
        } else {
          syncTreeToResource(resource.id, { scroll: false });
        }
        openResourceMenu(event, resource.id);
      });
      elements.fileList.append(row);
    }
    queueResourceMetadata(resources);
    requestAnimationFrame(syncFileTableScrollbar);
  }

  function selectedRowResources(resources = null) {
    const visible = resources || filteredResources();
    return visible.filter((resource) => state.selectedRowIds.has(resource.id));
  }

  function resetRowSelectionForResources(resources, selectFirst = true) {
    state.selectedRowIds = new Set();
    state.selectionAnchorId = "";
    state.currentId = "";
    if (!selectFirst || !resources.length) {
      return;
    }
    const firstId = resources[0].id;
    state.selectedRowIds.add(firstId);
    state.selectionAnchorId = firstId;
    state.currentId = firstId;
  }

  function scrollResourceRowIntoView(id, { block = "nearest" } = {}) {
    const row = elements.fileList.querySelector(
      `[data-resource-id="${CSS.escape(id)}"]`
    );
    row?.scrollIntoView({ block });
  }

  function resourceMappingNames(resource) {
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

  function scoreMappingItemForResource(item, resource) {
    if (!item || !resource) {
      return 0;
    }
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
    if (!resSourceEntry && sourceMatches) {
      score = 100;
    } else if (sourceMatches && resSourceEntry && itemEntry && resSourceEntry === itemEntry) {
      score = 100;
    } else if (sourceMatches && resSourceEntry && itemName && jumpBasename(resSourceEntry) === itemName) {
      score = 95;
    } else if (resSourceEntry && itemEntry && resSourceEntry === itemEntry) {
      score = 80;
    } else if (resSourceEntry && itemName && jumpBasename(resSourceEntry) === itemName) {
      score = 70;
    } else if (
      itemEntry
      && (resPath === itemEntry || resPath === stripJumpExtension(itemEntry))
    ) {
      score = 65;
    } else if (
      itemName
      && (
        resFileName === itemName
        || resFileName === stripJumpExtension(itemName)
        || stripJumpExtension(resFileName) === itemName
      )
    ) {
      score = 60;
    } else if (itemStem && resFileStem && itemStem === resFileStem) {
      score = 45;
    }

    if (score <= 0) {
      return 0;
    }
    if (typeof resource.isDef === "boolean") {
      score += itemIsDef === resource.isDef ? 5 : -10;
    }
    return score;
  }

  function findBestMappingItemForResource(items, resource) {
    if (!Array.isArray(items) || !items.length || !resource) {
      return null;
    }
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

  function findMappingPairForResource(resource, preferredFrame = null) {
    const data = state.mappingData;
    if (!data || !resource) {
      return null;
    }
    const pairs = allMappingPairs();
    if (!pairs.length) {
      return null;
    }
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
          if (exactMapped) {
            return exactMapped;
          }
        }
        const firstMapped = itemPairs.find(
          (pair) => !isMappingPairUnmapped(pair)
        );
        if (firstMapped) {
          return firstMapped;
        }
        if (Number.isInteger(preferredFrame) && preferredFrame >= 0) {
          const exactAny = itemPairs.find(
            (pair) => Number(pair.leftFrameIndex) === preferredFrame
          );
          if (exactAny) {
            return exactAny;
          }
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
          if (exact) {
            return exact;
          }
        }
        return itemPairs[0];
      }
    }

    return null;
  }

  async function jumpToMappingForResource(mappingName, resource) {
    const targetMappingName = String(mappingName || "").trim();
    if (!targetMappingName || !resource) {
      return false;
    }

    const preferredFrame =
      !state.preview.multiple
      && state.preview.id === resource.id
      && Number.isInteger(state.preview.frame)
      && state.preview.frame >= 0
        ? state.preview.frame
        : null;

    persisted.pendingMapping = null;
    persisted.pendingMappingListScroll = null;
    persisted.pendingMappingFrameScroll = null;

    const shouldRefreshMappings =
      mappingTabNeedsRefresh
      || !state.mappings.length
      || !state.mappings.some(
        (item) => item.name.toLowerCase() === targetMappingName.toLowerCase()
      );
    mappingTabNeedsRefresh = false;

    activateTab("mapping", true, false);

    if (shouldRefreshMappings) {
      await loadMappings({ loadCurrent: false, force: false });
    }

    const matchedMapping =
      state.mappings.find((item) => item.name === targetMappingName)
      || state.mappings.find(
        (item) => item.name.toLowerCase() === targetMappingName.toLowerCase()
      );
    const resolvedMappingName = matchedMapping?.name || targetMappingName;

    state.selectedMappingName = resolvedMappingName;
    renderMappings();
    requestAnimationFrame(() => {
      const activeMappingRow = elements.mappingList.querySelector(
        ".mapping-row.active"
      );
      activeMappingRow?.scrollIntoView({ block: "nearest" });
    });

    if (
      state.mappingLoadedName !== resolvedMappingName
      || !state.mappingData
      || shouldRefreshMappings
    ) {
      await loadMappingData(resolvedMappingName, true);
    }

    if (!state.mappingData || state.mappingLoadedName !== resolvedMappingName) {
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

    if (state.mappingSearch.trim()) {
      state.mappingSearch = "";
      elements.mappingSearch.value = "";
      renderMappingFrames();
    }

    selectMappingPair(targetPair, { focus: true, scrollBlock: "center" });
    hideNotice();
    return true;
  }

  function normalizeJumpPath(value) {
    return String(value || "")
      .trim()
      .replaceAll("\\", "/")
      .replace(/^\/+|\/+$/g, "")
      .toLowerCase();
  }

  function jumpBasename(value) {
    const normalized = normalizeJumpPath(value);
    const index = normalized.lastIndexOf("/");
    return index >= 0 ? normalized.slice(index + 1) : normalized;
  }

  function stripJumpExtension(value) {
    const normalized = normalizeJumpPath(value);
    const slash = normalized.lastIndexOf("/");
    const dot = normalized.lastIndexOf(".");
    return dot > slash ? normalized.slice(0, dot) : normalized;
  }

  function findResourceForJump(target) {
    if (!target || !state.resources.size) {
      return null;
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
    const targetIsDef = targetExt === "def"
      ? true
      : targetExt
        ? false
        : null;

    let bestResource = null;
    let bestScore = 0;

    for (const resource of state.resources.values()) {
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
      } else if (sourceMatches && resSourceEntry && targetEntry && resSourceEntry === targetEntry) {
        score = 100;
      } else if (sourceMatches && resSourceEntry && targetName && jumpBasename(resSourceEntry) === targetName) {
        score = 95;
      } else if (resSourceEntry && targetEntry && resSourceEntry === targetEntry) {
        score = 80;
      } else if (resSourceEntry && targetName && jumpBasename(resSourceEntry) === targetName) {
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

  function jumpToResourceTarget(target) {
    const resource = findResourceForJump(target);
    if (!resource) {
      showNotice(
        t("files.noticeJumpTargetNotFound", {
          name: target?.name || target?.resourcePath || "",
        })
      );
      return false;
    }

    if (
      state.activeTab !== "resources"
      || window.VcmiShellTabs?.isDynamicActive?.()
    ) {
      activateTab("resources", true, false);
    }
    persisted.pendingPreview = null;
    persisted.pendingResourcesScroll = null;

    if (state.search.trim()) {
      state.search = "";
      elements.search.value = "";
    }
    if (
      (state.fileStatusFilter === "generated" && !resource.generated)
      || (state.fileStatusFilter === "ungenerated" && resource.generated)
    ) {
      state.fileStatusFilter = "all";
      for (const button of elements.fileStatusButtons) {
        button.classList.toggle(
          "active",
          button.dataset.fileStatus === "all"
        );
      }
    }

    syncTreeToResource(resource.id, { scroll: true });
    state.selectedRowIds = new Set([resource.id]);
    state.selectionAnchorId = resource.id;
    state.currentId = resource.id;
    renderFiles();
    updateSelectionSummary();

    const scrollIntoPlace = () => {
      if (state.selectedNodeId) {
        scrollTreeNodeIntoView(state.selectedNodeId);
      }
      scrollResourceRowIntoView(resource.id, { block: "center" });
    };
    scrollIntoPlace();
    requestAnimationFrame(scrollIntoPlace);

    const targetFrame =
      Number.isInteger(target.frame) && target.frame >= 0
        ? target.frame
        : null;
    if (targetFrame !== null) {
      pausePlaybackTimer();
      state.preview.desiredPlaying = false;
    }
    if (
      state.preview.id === resource.id
      && !state.preview.multiple
      && !state.preview.loading
    ) {
      if (targetFrame !== null) {
        const clamped = Math.min(
          Math.max(0, targetFrame),
          Math.max(0, state.preview.count - 1)
        );
        void loadPreviewFrame(clamped);
      }
    } else {
      void loadPreview(resource.id, { frame: targetFrame });
    }

    scheduleViewStateSave();
    hideNotice();
    return true;
  }

  function selectResourceRow(id, { toggle = false, range = false } = {}) {
    const resources = filteredResources();
    const ids = resources.map((resource) => resource.id);
    const targetIndex = ids.indexOf(id);
    if (targetIndex < 0) {
      return;
    }

    if (range) {
      let anchorId = state.selectionAnchorId || state.currentId;
      let anchorIndex = ids.indexOf(anchorId);
      if (anchorIndex < 0) {
        anchorId = id;
        anchorIndex = targetIndex;
      }
      const start = Math.min(anchorIndex, targetIndex);
      const end = Math.max(anchorIndex, targetIndex);
      state.selectedRowIds = new Set(ids.slice(start, end + 1));
      state.selectionAnchorId = anchorId;
      state.currentId = id;
    } else if (toggle) {
      if (state.selectedRowIds.has(id)) {
        state.selectedRowIds.delete(id);
      } else {
        state.selectedRowIds.add(id);
      }
      state.selectionAnchorId = id;
      state.currentId = id;
    } else {
      state.selectedRowIds = new Set([id]);
      state.selectionAnchorId = id;
      state.currentId = id;
    }

    syncTreeToResource(id);
    renderFiles();
    updateSelectionSummary();
    scrollResourceRowIntoView(id);
    elements.fileList.focus({ preventScroll: true });
    showRowSelectionPreview();
    scheduleViewStateSave();
  }

  function selectAllVisibleRows() {
    const resources = filteredResources();
    if (!resources.length) {
      return;
    }
    state.selectedRowIds = new Set(
      resources.map((resource) => resource.id)
    );
    if (!state.selectedRowIds.has(state.currentId)) {
      state.currentId = resources[0].id;
    }
    if (!resources.some((resource) => resource.id === state.selectionAnchorId)) {
      state.selectionAnchorId = resources[0].id;
    }
    renderFiles();
    updateSelectionSummary();
    scrollResourceRowIntoView(state.currentId);
    showRowSelectionPreview();
    scheduleViewStateSave();
  }

  function showRowSelectionPreview() {
    const selected = selectedRowResources();
    if (selected.length > 1) {
      renderMultiResourcePreview(selected);
      return;
    }
    const id = selected[0]?.id || state.currentId;
    if (id) {
      void loadPreview(id);
    } else {
      clearPreview();
    }
  }

  function toggleResource(resource) {
    if (!resource.selectable) {
      return;
    }
    if (state.selectedIds.has(resource.id)) {
      state.selectedIds.delete(resource.id);
      resource.selected = false;
    } else {
      state.selectedIds.add(resource.id);
      resource.selected = true;
    }
    updateAllNodeCounts();
    renderTree();
    renderFiles();
    updateSelectionSummary();
    queueSelectionSave();
  }

  function updateSelectionSummary() {
    const rowCount = state.selectedRowIds.size;
    elements.selectionSummary.textContent = rowCount > 1
      ? t("files.selectedSummaryWithRows", {
        rows: rowCount,
        count: state.selectedIds.size,
      })
      : t("files.selectedSummary", { count: state.selectedIds.size });
  }

  function clearSelectedResources() {
    state.selectedIds.clear();
    for (const resource of state.resources.values()) {
      resource.selected = false;
    }
    updateAllNodeCounts();
    renderTree();
    renderFiles();
    updateSelectionSummary();
    queueSelectionSave();
  }

  function queueSelectionSave() {
    clearTimeout(state.selectionTimer);
    elements.generateButton.disabled = true;
    setButtonLabel(elements.generateButton, t("common.saving"));
    state.selectionTimer = setTimeout(async () => {
      try {
        await saveSelection();
      } catch (error) {
        handleError(error);
        await refreshGenerationState();
      }
    }, 180);
  }

  async function saveSelection() {
    clearTimeout(state.selectionTimer);
    state.selectionTimer = null;
    const result = await apiJson("PUT", "generation/selections", {
      ids: [...state.selectedIds],
    });
    if (result.selectedIds) {
      applySelectionIds(result.selectedIds);
    }
    applyGenerationState(result.generation);
    return result;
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

  function setPreviewModeButtons() {
    for (const button of elements.previewModeButtons) {
      const mode = button.dataset.previewMode;
      const generatedMode = ["ai", "split", "side-by-side"].includes(mode);
      button.classList.toggle("active", mode === state.preview.mode);
      button.disabled = state.preview.multiple
        || (generatedMode && !state.preview.generatedAvailable);
    }
    const scaledButton = elements.previewModeButtons.find(
      (button) => button.dataset.previewMode === "scaled"
    );
    if (scaledButton) {
      setButtonLabel(scaledButton, `x${state.preview.generatedFactor}`);
    }
    if (state.preview.mode !== "split") {
      elements.splitControl.hidden = true;
    }
  }

  function setPreviewLoading(loading) {
    elements.previewBusy.hidden = !loading;
  }

  function playbackIntervalMs() {
    return Math.max(20, Number(elements.frameInterval.value || 120));
  }

  function isPlaybackPending() {
    return (
      state.preview.desiredPlaying
      && state.preview.loading
      && !state.preview.multiple
      && state.preview.count > 1
    );
  }

  function updatePlayButton() {
    const active = state.preview.playing || isPlaybackPending();
    const label = active ? t("preview.pause") : t("preview.play");
    elements.playButton.innerHTML = active
      ? '<svg class="button-icon" viewBox="0 0 24 24" aria-hidden="true"><rect x="6" y="4" width="4" height="16" rx="1"/><rect x="14" y="4" width="4" height="16" rx="1"/></svg>'
      : '<svg class="button-icon" viewBox="0 0 24 24" aria-hidden="true"><path d="m7 5 11 7-11 7Z"/></svg>';
    elements.playButton.title = label;
    elements.playButton.setAttribute("aria-label", label);
  }

  function pausePlaybackTimer() {
    state.preview.playbackToken += 1;
    state.preview.playing = false;
    clearTimeout(state.preview.timer);
    state.preview.timer = null;
    updatePlayButton();
  }

  function startPlayback() {
    if (
      state.preview.multiple
      || !state.preview.id
      || state.preview.count <= 1
      || state.activeTab !== "resources"
    ) {
      updatePlayButton();
      return false;
    }
    state.preview.desiredPlaying = true;
    state.preview.playing = true;
    const token = ++state.preview.playbackToken;
    updatePlayButton();
    clearTimeout(state.preview.timer);
    state.preview.timer = setTimeout(
      () => void playbackStep(token),
      playbackIntervalMs()
    );
    scheduleAnimationPrefetch(
      state.preview.id,
      state.preview.mode,
      state.preview.frame,
      state.preview.count
    );
    return true;
  }

  function stopPlayback(resetFrame = false) {
    state.preview.desiredPlaying = false;
    pausePlaybackTimer();
    if (resetFrame) {
      state.preview.frame = 0;
      elements.frameNumber.value = "1";
      if (state.preview.id) {
        void loadPreviewFrame(0);
      }
    }
  }

  function updatePlaybackControls() {
    const count = Math.max(1, state.preview.count);
    elements.frameNumber.max = String(count);
    elements.frameNumber.value = String(state.preview.frame + 1);
    elements.frameCount.textContent = `/ ${count}`;
    const multiple = count > 1;
    for (const control of [
      elements.framePrevious,
      elements.playButton,
      elements.frameNext,
      elements.stopButton,
      elements.frameNumber,
      elements.frameInterval,
    ]) {
      control.disabled = state.preview.multiple
        || (!multiple && control !== elements.frameInterval);
    }
    updatePlayButton();
    updatePreviewSeedBar();
  }

  function normalizedResourceFrameSeeds(resource) {
    const raw = resource?.frameSeeds;
    if (!raw || typeof raw !== "object" || Array.isArray(raw)) {
      return {};
    }
    const result = {};
    for (const [key, value] of Object.entries(raw)) {
      const frameNumber = Number(key);
      if (Number.isInteger(frameNumber) && frameNumber >= 1 && hasFixedSeedValue(value)) {
        result[String(frameNumber)] = value;
      }
    }
    return result;
  }

  function hasFixedSeedValue(value) {
    return typeof value === "number" && Number.isInteger(value) && value >= 0;
  }

  function fixedFrameSeedEntries(resource) {
    const map = normalizedResourceFrameSeeds(resource);
    return Object.entries(map)
      .map(([key, value]) => [Number(key), value])
      .filter(([frameNumber, value]) => Number.isInteger(frameNumber) && frameNumber >= 1 && hasFixedSeedValue(value))
      .sort((a, b) => a[0] - b[0]);
  }

  function normalizeRefineContours(rawContours) {
    if (!Array.isArray(rawContours)) {
      return [];
    }
    const result = [];
    for (const entry of rawContours) {
      if (!entry || typeof entry !== "object" || !Array.isArray(entry.points)) {
        continue;
      }
      const points = [];
      for (const pair of entry.points) {
        if (!Array.isArray(pair) || pair.length !== 2) {
          continue;
        }
        const x = Number(pair[0]);
        const y = Number(pair[1]);
        if (Number.isFinite(x) && Number.isFinite(y)) {
          points.push([Math.round(x * 100) / 100, Math.round(y * 100) / 100]);
        }
      }
      if (points.length >= 3) {
        result.push({
          include: entry.include !== false,
          points,
        });
      }
    }
    return result;
  }

  function cloneRefineContours(contours) {
    return (contours || []).map((contour) => ({
      include: contour.include !== false,
      points: (contour.points || []).map(([x, y]) => [x, y]),
    }));
  }

  function normalizedSingleRefine(raw) {
    if (!raw || typeof raw !== "object") {
      return null;
    }
    const prompt = String(raw.prompt ?? "").trim();
    if (!prompt) {
      return null;
    }
    const seed = hasFixedSeedValue(raw.seed) ? raw.seed : state.defaultRefineSeed;
    const model = String(raw.model || "flux2-klein-4b");
    const defaultSteps = model === "qwen-image-2.1-turbo" ? 8 : 4;
    return {
      prompt,
      seed,
      model,
      steps: Number.isInteger(raw.steps) ? raw.steps : defaultSteps,
      cfg: typeof raw.cfg === "number" ? raw.cfg : 1.0,
      resolution: Number.isInteger(raw.resolution) ? raw.resolution : 640,
      tiled: Boolean(raw.tiled),
      tileOverlap: Number.isInteger(raw.tileOverlap) ? raw.tileOverlap : 256,
      contextPadding: Number.isInteger(raw.contextPadding) ? raw.contextPadding : 160,
      feather: Number.isInteger(raw.feather) ? raw.feather : 16,
      matting: Boolean(raw.matting),
      preserveColor: Boolean(raw.preserveColor),
      referenceImage: String(raw.referenceImage || ""),
      contours: normalizeRefineContours(raw.contours),
    };
  }

  function normalizedResourceFrameRefines(resource) {
    const raw = resource?.frameRefines;
    if (!raw || typeof raw !== "object" || Array.isArray(raw)) {
      return {};
    }
    const result = {};
    for (const [key, value] of Object.entries(raw)) {
      const frameNumber = Number(key);
      const parsed = normalizedSingleRefine(value);
      if (Number.isInteger(frameNumber) && frameNumber >= 1 && parsed) {
        result[String(frameNumber)] = parsed;
      }
    }
    return result;
  }

  function fixedFrameRefineEntries(resource) {
    const map = normalizedResourceFrameRefines(resource);
    return Object.entries(map)
      .map(([key, value]) => [Number(key), value])
      .sort((a, b) => a[0] - b[0]);
  }

  function parseSeedInputText(raw) {
    const text = String(raw ?? "").trim();
    if (!text) {
      return null;
    }
    if (!/^\d+$/.test(text)) {
      throw new Error(t("aiConfig.errorSeedInvalid"));
    }
    const parsed = Number(text);
    if (!Number.isSafeInteger(parsed) || parsed < 0 || parsed > 2147483647) {
      throw new Error(t("aiConfig.errorSeedRange"));
    }
    return parsed;
  }

  function resolveEffectiveSeed(resource, frameIndex = -1) {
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
    return { value: state.defaultSeed, source: "default" };
  }

  function formatResourceSeedCell(resource) {
    const hasResSeed = hasFixedSeedValue(resource?.seed);
    const frameEntries = fixedFrameSeedEntries(resource);
    const hasResRefine = Boolean(normalizedSingleRefine(resource?.refine));
    const refineEntries = fixedFrameRefineEntries(resource);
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
          seed: state.defaultSeed,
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
          seed: state.defaultSeed,
          refine: refineDetail,
        }),
        stateClass: "is-frame-only",
      };
    }
    return {
      label: t("common.default"),
      title: t("aiConfig.seedTitleSoftwareDefault", {
        seed: state.defaultSeed,
        refine: "",
      }),
      stateClass: "is-default",
    };
  }

  function applySeedUpdateResponse(result) {
    if (typeof result?.defaultSeed === "number") {
      state.defaultSeed = result.defaultSeed;
    }
    const updated = result?.updated;
    if (updated && typeof updated === "object") {
      for (const [id, entry] of Object.entries(updated)) {
        const resource = state.resources.get(id);
        if (!resource || !entry || typeof entry !== "object") {
          continue;
        }
        resource.seed = hasFixedSeedValue(entry.seed) ? entry.seed : null;
        resource.frameSeeds = normalizedResourceFrameSeeds(entry);
      }
    }
    renderFiles();
    updatePreviewSeedBar();
  }

  function applyRefineUpdateResponse(result) {
    if (typeof result?.defaultRefineSeed === "number") {
      state.defaultRefineSeed = result.defaultRefineSeed;
    }
    const updated = result?.updated;
    if (updated && typeof updated === "object") {
      for (const [id, entry] of Object.entries(updated)) {
        const resource = state.resources.get(id);
        if (!resource || !entry || typeof entry !== "object") {
          continue;
        }
        resource.refine = normalizedSingleRefine(entry.refine);
        resource.frameRefines = normalizedResourceFrameRefines(entry);
        if (id === state.preview.id) {
          state.refineEditor.contextKey = "";
        }
      }
    }
    renderFiles();
    updatePreviewSeedBar();
  }

  async function saveResourceSeed(ids, seed) {
    const result = await apiJson("PUT", "resource-tree/seeds", {
      ids,
      seed,
    });
    applySeedUpdateResponse(result);
    showTemporaryNotice(
      seed === null
        ? t("aiConfig.noticeSeedRestored", { count: ids.length, seed: state.defaultSeed })
        : t("aiConfig.noticeSeedFixed", { count: ids.length, seed })
    );
  }

  async function saveFrameSeed(id, frameNumber, seed) {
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

  async function saveRefineConfig(id, frameNumber, refine) {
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

  async function promptResourceSeed(targets) {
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
      message: t("aiConfig.dialogSeedMessage", { seed: state.defaultSeed }),
      label: "Seed",
      value: currentValue,
      placeholder: t("aiConfig.seedPlaceholderWithDefault", { seed: state.defaultSeed }),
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

  let previewAiConfigExpanded = false;

  function syncPreviewAiConfigCollapse() {
    if (!elements.previewAiConfig) {
      return;
    }
    const expanded = Boolean(previewAiConfigExpanded);
    elements.previewAiConfig.classList.toggle("is-collapsed", !expanded);
    if (elements.previewAiConfigBody) {
      elements.previewAiConfigBody.hidden = !expanded;
    }
    if (elements.previewAiConfigToggle) {
      elements.previewAiConfigToggle.setAttribute(
        "aria-expanded",
        String(expanded)
      );
      const caret = elements.previewAiConfigToggle.querySelector(
        ".preview-ai-config-caret"
      );
      if (caret) {
        caret.textContent = expanded ? "▾" : "▸";
      }
    }
  }

  function updatePreviewSeedBar() {
    if (!elements.previewSeedBar) {
      return;
    }
    const resource = !state.preview.multiple && state.preview.id
      ? state.resources.get(state.preview.id)
      : null;
    if (!resource) {
      if (elements.previewAiConfig) {
        elements.previewAiConfig.hidden = true;
      }
      elements.previewSeedBar.hidden = true;
      if (elements.previewRefineBar) {
        elements.previewRefineBar.hidden = true;
      }
      return;
    }
    if (elements.previewAiConfig) {
      elements.previewAiConfig.hidden = false;
      syncPreviewAiConfigCollapse();
    }
    elements.previewSeedBar.hidden = false;
    const isMultiFrame = state.preview.count > 1;
    const frameIndex = isMultiFrame ? state.preview.frame : -1;
    const frameNumber = isMultiFrame ? frameIndex + 1 : null;
    const effective = resolveEffectiveSeed(resource, frameIndex);

    elements.previewSeedEffective.className = `seed-effective-badge is-${effective.source}`;
    elements.previewSeedEffective.textContent = effective.source === "frame"
      ? t("aiConfig.seedEffectiveFrame", { value: effective.value })
      : effective.source === "resource"
        ? t("aiConfig.seedEffectiveResource", { value: effective.value })
        : t("aiConfig.seedEffectiveDefault", { value: effective.value });
    if (elements.previewAiSeedSummary) {
      elements.previewAiSeedSummary.className = `seed-effective-badge is-${effective.source}`;
      elements.previewAiSeedSummary.textContent = effective.source === "frame"
        ? t("aiConfig.seedSummaryFrame", { value: effective.value })
        : effective.source === "resource"
          ? t("aiConfig.seedSummaryResource", { value: effective.value })
          : t("aiConfig.seedSummaryDefault", { value: effective.value });
    }

    elements.resourceSeedLabel.textContent = isMultiFrame
      ? t("aiConfig.wholeSeed")
      : t("aiConfig.imageSeed");
    elements.resourceSeedInput.placeholder = t("aiConfig.seedPlaceholderWithDefault", {
      seed: state.defaultSeed,
    });
    if (document.activeElement !== elements.resourceSeedInput) {
      elements.resourceSeedInput.value = hasFixedSeedValue(resource.seed)
        ? String(resource.seed)
        : "";
    }
    elements.resourceSeedClear.disabled = !hasFixedSeedValue(resource.seed);

    elements.frameSeedGroup.hidden = !isMultiFrame;
    const frameSeeds = normalizedResourceFrameSeeds(resource);
    if (isMultiFrame) {
      elements.frameSeedLabel.textContent = t("aiConfig.frameSeedLabel", { frame: frameNumber });
      const inheritedLabel = hasFixedSeedValue(resource.seed)
        ? t("aiConfig.seedPlaceholderFollowWhole", { seed: resource.seed })
        : t("aiConfig.seedPlaceholderWithDefault", { seed: state.defaultSeed });
      elements.frameSeedInput.placeholder = inheritedLabel;
      const currentFrameSeed = frameSeeds[String(frameNumber)];
      if (document.activeElement !== elements.frameSeedInput) {
        elements.frameSeedInput.value = hasFixedSeedValue(currentFrameSeed)
          ? String(currentFrameSeed)
          : "";
      }
      elements.frameSeedClear.disabled = !hasFixedSeedValue(currentFrameSeed);
    }

    const fixedFrames = fixedFrameSeedEntries(resource);
    elements.frameSeedChips.replaceChildren();
    elements.frameSeedChips.hidden = !isMultiFrame || fixedFrames.length === 0;
    if (isMultiFrame && fixedFrames.length > 0) {
      for (const [fNum, seedValue] of fixedFrames) {
        const chip = document.createElement("span");
        chip.className = "frame-seed-chip";
        chip.classList.toggle("active", fNum === frameNumber);
        chip.title = t("aiConfig.frameSeedChipTitle", { frame: fNum, seed: seedValue });
        const label = document.createElement("span");
        label.textContent = `#${fNum}: ${seedValue}`;
        chip.append(label);
        chip.addEventListener("click", () => {
          stopPlayback();
          void loadPreviewFrame(fNum - 1);
        });
        const remove = document.createElement("button");
        remove.type = "button";
        remove.className = "frame-seed-chip-remove";
        remove.textContent = "×";
        remove.title = t("aiConfig.frameSeedChipRemoveTitle", { frame: fNum });
        remove.addEventListener("click", (event) => {
          event.stopPropagation();
          void saveFrameSeed(resource.id, fNum, null).catch(handleError);
        });
        chip.append(remove);
        elements.frameSeedChips.append(chip);
      }
    }

    if (elements.previewRefineBar) {
      elements.previewRefineBar.hidden = false;
      const frameRefines = normalizedResourceFrameRefines(resource);
      const activeRefine = isMultiFrame
        ? frameRefines[String(frameNumber)] || null
        : normalizedSingleRefine(resource.refine);
      const nextContextKey = `${resource.id}|${isMultiFrame ? frameNumber : 0}`;
      if (state.refineEditor.contextKey !== nextContextKey) {
        state.refineEditor.contextKey = nextContextKey;
        state.refineEditor.contours = cloneRefineContours(activeRefine?.contours || []);
        state.refineEditor.draftPoints = [];
        state.refineEditor.selectedIndex = -1;
        state.refineEditor.dragging = null;
      }
      elements.previewRefineTitle.textContent = isMultiFrame
        ? t("aiConfig.refineHeadingFrame", { frame: frameNumber })
        : t("aiConfig.refineHeading");
      elements.previewRefineStatus.className = activeRefine
        ? "seed-effective-badge is-refine"
        : "seed-effective-badge is-default";
      if (activeRefine) {
        const modelTag = activeRefine.model === "qwen-image-2.1-turbo" ? "Qwen2.1" : "FLUX.2";
        const parts = [modelTag, `s${activeRefine.seed}`, `${activeRefine.resolution}px`];
        if (activeRefine.tiled) {
          parts.push(t("aiConfig.refinePartTiled"));
        }
        if (activeRefine.matting) {
          parts.push("BiRefNet");
        }
        if (activeRefine.preserveColor) {
          parts.push(t("aiConfig.refinePartLockColor"));
        }
        if (activeRefine.contours.length > 0) {
          parts.push(t("aiConfig.refinePartRegions", { count: activeRefine.contours.length }));
        }
        const joinedParts = parts.join(" · ");
        elements.previewRefineStatus.textContent = t("aiConfig.refineStatusEnabled", {
          parts: joinedParts,
        });
        if (elements.previewAiRefineSummary) {
          elements.previewAiRefineSummary.className = "seed-effective-badge is-refine";
          elements.previewAiRefineSummary.textContent = t("aiConfig.refineSummaryEnabled", {
            parts: joinedParts,
          });
        }
      } else {
        elements.previewRefineStatus.textContent = t("aiConfig.refineStatusDisabled");
        if (elements.previewAiRefineSummary) {
          elements.previewAiRefineSummary.className = "seed-effective-badge is-default";
          elements.previewAiRefineSummary.textContent = t("aiConfig.refineSummaryDisabled");
        }
      }
      if (document.activeElement !== elements.refinePromptInput) {
        elements.refinePromptInput.value = activeRefine ? activeRefine.prompt : "";
      }
      if (elements.refineModelInput && document.activeElement !== elements.refineModelInput) {
        elements.refineModelInput.value = activeRefine ? activeRefine.model : "flux2-klein-4b";
      }
      if (document.activeElement !== elements.refineSeedInput) {
        elements.refineSeedInput.value = activeRefine ? String(activeRefine.seed) : "";
      }
      if (elements.refineResolutionInput && document.activeElement !== elements.refineResolutionInput) {
        elements.refineResolutionInput.value = activeRefine ? String(activeRefine.resolution) : "";
      }
      if (elements.refineStepsInput && document.activeElement !== elements.refineStepsInput) {
        const selectedModel = elements.refineModelInput ? elements.refineModelInput.value : "flux2-klein-4b";
        elements.refineStepsInput.placeholder = selectedModel === "qwen-image-2.1-turbo" ? "8" : "4";
        elements.refineStepsInput.value = activeRefine ? String(activeRefine.steps) : "";
      }
      if (elements.refineTiledInput && document.activeElement !== elements.refineTiledInput) {
        elements.refineTiledInput.checked = Boolean(activeRefine?.tiled);
      }
      if (elements.refineOverlapInput && document.activeElement !== elements.refineOverlapInput) {
        elements.refineOverlapInput.value = activeRefine ? String(activeRefine.tileOverlap) : "";
      }
      if (elements.refineFeatherInput && document.activeElement !== elements.refineFeatherInput) {
        elements.refineFeatherInput.value = activeRefine ? String(activeRefine.feather) : "";
      }
      if (elements.refinePaddingInput && document.activeElement !== elements.refinePaddingInput) {
        elements.refinePaddingInput.value = activeRefine ? String(activeRefine.contextPadding) : "";
      }
      if (elements.refineMattingInput && document.activeElement !== elements.refineMattingInput) {
        elements.refineMattingInput.checked = Boolean(activeRefine?.matting);
      }
      if (elements.refinePreserveColorInput && document.activeElement !== elements.refinePreserveColorInput) {
        elements.refinePreserveColorInput.checked = Boolean(activeRefine?.preserveColor);
      }
      elements.refineSeedInput.placeholder = String(state.defaultRefineSeed);
      elements.refineClear.disabled = !activeRefine;
      updateRefineContourToolbar();
      renderRefineContourOverlay();

      const refineEntries = fixedFrameRefineEntries(resource);
      elements.frameRefineChips.replaceChildren();
      elements.frameRefineChips.hidden = !isMultiFrame || refineEntries.length === 0;
      if (isMultiFrame && refineEntries.length > 0) {
        for (const [fNum, cfg] of refineEntries) {
          const chip = document.createElement("span");
          chip.className = "frame-seed-chip is-refine";
          chip.classList.toggle("active", fNum === frameNumber);
          chip.title = t("aiConfig.frameRefineChipTitle", {
            frame: fNum,
            seed: cfg.seed,
            prompt: cfg.prompt,
          });
          const label = document.createElement("span");
          label.textContent = t("aiConfig.frameRefineChipLabel", {
            frame: fNum,
            seed: cfg.seed,
          });
          chip.append(label);
          chip.addEventListener("click", () => {
            stopPlayback();
            void loadPreviewFrame(fNum - 1);
          });
          const remove = document.createElement("button");
          remove.type = "button";
          remove.className = "frame-seed-chip-remove";
          remove.textContent = "×";
          remove.title = t("aiConfig.frameRefineChipRemoveTitle", { frame: fNum });
          remove.addEventListener("click", (event) => {
            event.stopPropagation();
            void saveRefineConfig(resource.id, fNum, null).catch(handleError);
          });
          chip.append(remove);
          elements.frameRefineChips.append(chip);
        }
      }
    }
  }

  const PREVIEW_ZOOM_LEVELS = [50, 100, 200, 400];

  function normalizePreviewZoom(zoom) {
    const numeric = Number(zoom);
    if (!Number.isFinite(numeric)) {
      return 100;
    }
    let closest = PREVIEW_ZOOM_LEVELS[0];
    let bestDistance = Math.abs(numeric - closest);
    for (const level of PREVIEW_ZOOM_LEVELS) {
      const distance = Math.abs(numeric - level);
      if (distance < bestDistance) {
        closest = level;
        bestDistance = distance;
      }
    }
    return closest;
  }

  function setPreviewZoom(zoom) {
    const normalized = normalizePreviewZoom(zoom);
    const index = PREVIEW_ZOOM_LEVELS.indexOf(normalized);
    state.preview.zoom = normalized;
    elements.previewZoom.value = String(index >= 0 ? index : 1);
    elements.zoomValue.value = `${normalized}%`;
    elements.zoomValue.textContent = `${normalized}%`;
    return normalized;
  }

  function autoPreviewZoom(contentWidth, contentHeight, extraWidth = 0) {
    if (!(contentWidth > 0) || !(contentHeight > 0)) {
      return state.preview.zoom || 100;
    }
    if (
      elements.previewStage.clientWidth <= 0
      || elements.previewStage.clientHeight <= 0
    ) {
      return state.preview.zoom || 100;
    }
    const stageStyle = getComputedStyle(elements.previewStage);
    const horizontalPadding =
      (Number.parseFloat(stageStyle.paddingLeft) || 0)
      + (Number.parseFloat(stageStyle.paddingRight) || 0);
    const verticalPadding =
      (Number.parseFloat(stageStyle.paddingTop) || 0)
      + (Number.parseFloat(stageStyle.paddingBottom) || 0);
    const availableWidth = Math.max(
      100,
      elements.previewStage.clientWidth - horizontalPadding - 2
    );
    const availableHeight = Math.max(
      80,
      elements.previewStage.clientHeight - verticalPadding - 2
    );
    let chosen = PREVIEW_ZOOM_LEVELS[0];
    for (const zoom of PREVIEW_ZOOM_LEVELS) {
      const scale = zoom / 100;
      if (
        contentWidth * scale + extraWidth <= availableWidth
        && contentHeight * scale <= availableHeight
      ) {
        chosen = zoom;
      }
    }
    return chosen;
  }

  function updateAutoPreviewZoom() {
    if (
      state.preview.multiple
      || state.preview.zoomManual
      || !(state.preview.width > 0)
      || !(state.preview.height > 0)
    ) {
      return;
    }
    if (directSideBySideView() && state.preview.panelWidth > 0 && state.preview.panelHeight > 0) {
      setPreviewZoom(
        autoPreviewZoom(
          state.preview.panelWidth * 2,
          state.preview.panelHeight,
          2
        )
      );
      return;
    }
    setPreviewZoom(autoPreviewZoom(state.preview.width, state.preview.height));
  }

  let lastProgrammaticPreviewScrollLeft = -1;
  let lastProgrammaticPreviewScrollTop = -1;

  function previewStageAvailableSize() {
    const stageStyle = getComputedStyle(elements.previewStage);
    const horizontalPadding =
      (Number.parseFloat(stageStyle.paddingLeft) || 0)
      + (Number.parseFloat(stageStyle.paddingRight) || 0);
    const verticalPadding =
      (Number.parseFloat(stageStyle.paddingTop) || 0)
      + (Number.parseFloat(stageStyle.paddingBottom) || 0);
    return {
      width: Math.max(
        100,
        elements.previewStage.clientWidth - horizontalPadding - 2
      ),
      height: Math.max(
        80,
        elements.previewStage.clientHeight - verticalPadding - 2
      ),
    };
  }

  function syncPreviewStageScroll() {
    const stage = elements.previewStage;
    const maxLeft = Math.max(0, stage.scrollWidth - stage.clientWidth);
    const maxTop = Math.max(0, stage.scrollHeight - stage.clientHeight);
    const targetLeft = Math.round(maxLeft * clamp01(state.preview.panX));
    const targetTop = Math.round(maxTop * clamp01(state.preview.panY));
    if (stage.scrollLeft !== targetLeft) {
      lastProgrammaticPreviewScrollLeft = targetLeft;
      stage.scrollLeft = targetLeft;
    }
    if (stage.scrollTop !== targetTop) {
      lastProgrammaticPreviewScrollTop = targetTop;
      stage.scrollTop = targetTop;
    }
  }

  function applyPreviewScale() {
    const scale = state.preview.zoom / 100;
    const scaledWidth = Math.max(1, Math.round(state.preview.width * scale));
    const scaledHeight = Math.max(1, Math.round(state.preview.height * scale));
    const sideBySideView = directSideBySideView();
    if (sideBySideView) {
      const panelWidth = Math.max(
        1,
        Math.round((state.preview.panelWidth || state.preview.width) * scale)
      );
      const panelHeight = Math.max(
        1,
        Math.round((state.preview.panelHeight || state.preview.height) * scale)
      );
      for (const surface of sideBySideView.querySelectorAll("canvas")) {
        surface.style.imageRendering =
          state.preview.zoom >= 200 ? "pixelated" : "auto";
      }
      const available = previewStageAvailableSize();
      sideBySideView._dualSync?.layout(
        available.width,
        available.height,
        panelWidth,
        panelHeight
      );
      return;
    }
    const splitView = elements.previewStage.querySelector(".split-view");
    if (splitView) {
      splitView.style.width = `${scaledWidth}px`;
      splitView.style.height = `${scaledHeight}px`;
      for (const surface of splitView.querySelectorAll("canvas, img")) {
        surface.style.width = `${scaledWidth}px`;
        surface.style.height = `${scaledHeight}px`;
        surface.style.imageRendering =
          state.preview.zoom >= 200 ? "pixelated" : "auto";
      }
      updateSplitPosition();
      syncPreviewStageScroll();
      renderRefineContourOverlay();
      return;
    }
    const canvas = directPreviewCanvas();
    if (canvas) {
      canvas.style.width = `${scaledWidth}px`;
      canvas.style.height = `${scaledHeight}px`;
      canvas.style.imageRendering =
        state.preview.zoom >= 200 ? "pixelated" : "auto";
      syncPreviewStageScroll();
      renderRefineContourOverlay();
      return;
    }
    const image = elements.previewStage.querySelector("img");
    if (!image) {
      renderRefineContourOverlay();
      return;
    }
    image.style.width = `${scaledWidth}px`;
    image.style.height = `${scaledHeight}px`;
    image.style.imageRendering = state.preview.zoom >= 200 ? "pixelated" : "auto";
    syncPreviewStageScroll();
    renderRefineContourOverlay();
  }

  function updateSplitPosition() {
    const percent = Math.min(100, Math.max(0, state.preview.splitPercent));
    const base = elements.previewStage.querySelector(".split-base");
    const overlay = elements.previewStage.querySelector(".split-overlay");
    const divider = elements.previewStage.querySelector(".split-divider");
    if (base) {
      base.style.clipPath = `inset(0 ${100 - percent}% 0 0)`;
    }
    if (overlay) {
      overlay.style.clipPath = `inset(0 0 0 ${percent}%)`;
    }
    if (divider) {
      divider.style.left = `${percent}%`;
      divider.setAttribute("aria-valuenow", percent.toFixed(0));
    }
    elements.splitPosition.value = String(percent);
    elements.splitValue.value = `${percent.toFixed(0)}%`;
    elements.splitValue.textContent = `${percent.toFixed(0)}%`;
  }

  function setPreviewSplitPercent(value) {
    state.preview.splitPercent = Math.min(100, Math.max(0, Number(value)));
    updateSplitPosition();
    scheduleLayoutSave();
  }

  function directPreviewImage() {
    return [...elements.previewStage.children].find(
      (child) => child instanceof HTMLImageElement
    ) || null;
  }

  function directPreviewCanvas() {
    return [...elements.previewStage.children].find(
      (child) => child instanceof HTMLCanvasElement
    ) || null;
  }

  function directSplitView() {
    return [...elements.previewStage.children].find(
      (child) => child.classList.contains("split-view")
    ) || null;
  }

  function directSideBySideView() {
    return [...elements.previewStage.children].find(
      (child) => child.classList.contains("side-by-side-view")
    ) || null;
  }

  function replacePreviewContent(node) {
    if (elements.previewBusy.parentElement !== elements.previewStage) {
      elements.previewStage.append(elements.previewBusy);
    }
    elements.previewStage.querySelector(".empty-state")?.remove();
    elements.previewStage.querySelector(".multi-preview-grid")?.remove();
    const oldImage = directPreviewImage();
    if (oldImage) {
      oldImage.replaceWith(node);
      return;
    }
    const oldCanvas = directPreviewCanvas();
    if (oldCanvas) {
      oldCanvas.replaceWith(node);
      return;
    }
    const oldSplit = directSplitView();
    if (oldSplit) {
      oldSplit.replaceWith(node);
      return;
    }
    const oldSideBySide = directSideBySideView();
    if (oldSideBySide) {
      oldSideBySide.replaceWith(node);
      return;
    }
    elements.previewStage.insertBefore(node, elements.previewBusy);
  }

  function decodePreviewImage(source, alt) {
    return new Promise((resolve, reject) => {
      const image = new Image();
      image.alt = alt;
      image.onload = () => {
        if (typeof image.decode === "function") {
          image.decode().then(() => resolve(image), () => resolve(image));
        } else {
          resolve(image);
        }
      };
      image.onerror = () => reject(new Error("Preview image failed to load."));
      image.src = source;
    });
  }

  function drawCanvasFrame(canvas, image, width, height) {
    if (canvas.width !== width) {
      canvas.width = width;
    }
    if (canvas.height !== height) {
      canvas.height = height;
    }
    const context = canvas.getContext("2d");
    if (!context) {
      return;
    }
    context.clearRect(0, 0, width, height);
    context.imageSmoothingEnabled = false;
    context.drawImage(image, 0, 0, width, height);
  }

  function ensureSplitView() {
    let view = directSplitView();
    if (view) {
      return view;
    }
    view = document.createElement("div");
    view.className = "split-view";
    const base = document.createElement("canvas");
    base.className = "split-base";
    const overlay = document.createElement("canvas");
    overlay.className = "split-overlay";
    const divider = document.createElement("span");
    divider.className = "split-divider";
    divider.tabIndex = 0;
    divider.setAttribute("role", "separator");
    divider.setAttribute("aria-label", t("preview.splitDividerAria"));
    divider.setAttribute("aria-orientation", "vertical");
    divider.setAttribute("aria-valuemin", "0");
    divider.setAttribute("aria-valuemax", "100");
    divider.title = t("preview.splitDividerTitle");
    let splitDragging = false;
    const updateFromPointer = (event) => {
      const rect = view.getBoundingClientRect();
      if (!rect.width) {
        return;
      }
      setPreviewSplitPercent(
        ((event.clientX - rect.left) / rect.width) * 100
      );
    };
    const finishSplitDrag = (event) => {
      if (!splitDragging) {
        return;
      }
      splitDragging = false;
      divider.classList.remove("dragging");
      document.body.classList.remove("split-resizing");
      if (divider.hasPointerCapture(event.pointerId)) {
        divider.releasePointerCapture(event.pointerId);
      }
    };
    divider.addEventListener("pointerdown", (event) => {
      if (event.button !== 0) {
        return;
      }
      event.preventDefault();
      event.stopPropagation();
      splitDragging = true;
      divider.classList.add("dragging");
      document.body.classList.add("split-resizing");
      divider.setPointerCapture(event.pointerId);
      updateFromPointer(event);
    });
    divider.addEventListener("pointermove", (event) => {
      if (!splitDragging) {
        return;
      }
      event.preventDefault();
      updateFromPointer(event);
    });
    divider.addEventListener("pointerup", finishSplitDrag);
    divider.addEventListener("pointercancel", finishSplitDrag);
    divider.addEventListener("keydown", (event) => {
      const step = event.shiftKey ? 10 : 2;
      let next = state.preview.splitPercent;
      if (event.key === "ArrowLeft") {
        next -= step;
      } else if (event.key === "ArrowRight") {
        next += step;
      } else if (event.key === "Home") {
        next = 0;
      } else if (event.key === "End") {
        next = 100;
      } else {
        return;
      }
      event.preventDefault();
      setPreviewSplitPercent(next);
    });
    view.append(base, overlay, divider);
    replacePreviewContent(view);
    return view;
  }

  function ensureSideBySideView() {
    let view = directSideBySideView();
    if (view) {
      return view;
    }
    view = document.createElement("div");
    view.className = "side-by-side-view";
    const stage = document.createElement("div");
    stage.className = "side-by-side-stage";
    const leftPane = document.createElement("div");
    leftPane.className = "side-by-side-pane side-by-side-pane-left";
    const left = document.createElement("canvas");
    left.className = "side-by-side-left";
    leftPane.append(left);
    const divider = document.createElement("span");
    divider.className = "side-by-side-divider";
    divider.setAttribute("aria-hidden", "true");
    const rightPane = document.createElement("div");
    rightPane.className = "side-by-side-pane side-by-side-pane-right";
    const right = document.createElement("canvas");
    right.className = "side-by-side-right";
    rightPane.append(right);
    stage.append(leftPane, divider, rightPane);
    const { scrollX, spacerX, scrollY, spacerY } = createDualPaneScrollbars();
    view.append(stage, scrollY, scrollX);
    view._dualSync = attachDualPaneSync({
      stage,
      leftPane,
      rightPane,
      leftSurface: left,
      rightSurface: right,
      divider,
      scrollX,
      spacerX,
      scrollY,
      spacerY,
      getPan: () => ({
        x: state.preview.panX,
        y: state.preview.panY,
      }),
      setPan: (x, y) => {
        state.preview.panX = x;
        state.preview.panY = y;
      },
    });
    replacePreviewContent(view);
    return view;
  }

  function drawCanvasContainedFrame(canvas, image, width, height) {
    if (canvas.width !== width) {
      canvas.width = width;
    }
    if (canvas.height !== height) {
      canvas.height = height;
    }
    const context = canvas.getContext("2d");
    if (!context) {
      return;
    }
    context.clearRect(0, 0, width, height);
    const srcWidth = Math.max(1, Number(image.naturalWidth || width));
    const srcHeight = Math.max(1, Number(image.naturalHeight || height));
    if (srcWidth === width && srcHeight === height) {
      context.imageSmoothingEnabled = false;
      context.drawImage(image, 0, 0, width, height);
      return;
    }
    const scale = Math.min(width / srcWidth, height / srcHeight);
    const drawWidth = Math.max(1, Math.round(srcWidth * scale));
    const drawHeight = Math.max(1, Math.round(srcHeight * scale));
    const drawX = Math.floor((width - drawWidth) / 2);
    const drawY = Math.floor((height - drawHeight) / 2);
    context.imageSmoothingEnabled = true;
    context.drawImage(image, drawX, drawY, drawWidth, drawHeight);
  }

  function applyPreparedPreview(frame, renderToken) {
    if (renderToken !== state.previewRenderToken) {
      return;
    }
    const width = Math.max(1, Math.round(Number(frame.width || 1)));
    const height = Math.max(1, Math.round(Number(frame.height || 1)));
    state.preview.width = width;
    state.preview.height = height;
    const isSideBySide = frame.kind === "side-by-side" && Boolean(frame.left && frame.right);
    elements.previewStage.classList.remove("multi-selection");
    elements.previewStage.classList.toggle("is-side-by-side", isSideBySide);
    if (isSideBySide) {
      const panelWidth = Math.max(1, Math.round(Number(frame.panelWidth || 1)));
      const panelHeight = Math.max(1, Math.round(Number(frame.panelHeight || 1)));
      state.preview.panelWidth = panelWidth;
      state.preview.panelHeight = panelHeight;
      const view = ensureSideBySideView();
      const canvases = view.querySelectorAll("canvas");
      drawCanvasContainedFrame(canvases[0], frame.left, panelWidth, panelHeight);
      drawCanvasFrame(canvases[1], frame.right, panelWidth, panelHeight);
      elements.splitControl.hidden = true;
      updateAutoPreviewZoom();
      applyPreviewScale();
      return;
    }
    state.preview.panelWidth = 0;
    state.preview.panelHeight = 0;
    if (frame.kind === "split" && frame.left && frame.right) {
      const view = ensureSplitView();
      const canvases = view.querySelectorAll("canvas");
      drawCanvasFrame(canvases[0], frame.left, width, height);
      drawCanvasFrame(canvases[1], frame.right, width, height);
      elements.splitControl.hidden = false;
      updateAutoPreviewZoom();
      applyPreviewScale();
      updateSplitPosition();
      return;
    }
    elements.splitControl.hidden = true;
    let canvas = directPreviewCanvas();
    if (!canvas) {
      canvas = document.createElement("canvas");
      canvas.className = "preview-canvas";
      replacePreviewContent(canvas);
    }
    drawCanvasFrame(canvas, frame.image, width, height);
    updateAutoPreviewZoom();
    applyPreviewScale();
  }

  function previewImageCacheKey(id, variant, frame, scale = 0, version = "") {
    const effectiveScale = variant === "scaled" ? Math.max(2, scale || 2) : 0;
    return [
      state.mod || "data",
      state.config || "Real-ESRGAN",
      id,
      version || "",
      variant,
      effectiveScale,
      frame,
    ].join("|");
  }

  function previewImageUrl(id, variant, frame, scale = 0, version = "") {
    const params = new URLSearchParams();
    if (variant === "scaled" && scale > 0) {
      params.set("scale", String(scale));
    }
    if (version) {
      params.set("v", version);
    }
    const suffix = params.toString();
    return mainApiPath(
      `resource-preview-images/${encodeURIComponent(variant)}/${frame}`
      + `/${encodeURIComponent(id)}${suffix ? `?${suffix}` : ""}`
    );
  }

  function cachePreviewImage(key, image) {
    if (state.previewImageCache.has(key)) {
      state.previewImageCache.delete(key);
    }
    state.previewImageCache.set(key, image);
    while (state.previewImageCache.size > 360) {
      state.previewImageCache.delete(state.previewImageCache.keys().next().value);
    }
  }

  function fetchPreviewVariantImage(id, variant, frame, { scale = 0, version = "" } = {}) {
    const key = previewImageCacheKey(id, variant, frame, scale, version);
    if (state.previewImageCache.has(key)) {
      const cached = state.previewImageCache.get(key);
      state.previewImageCache.delete(key);
      state.previewImageCache.set(key, cached);
      return Promise.resolve(cached);
    }
    if (state.previewImageInflight.has(key)) {
      return state.previewImageInflight.get(key);
    }
    const alt = variant === "ai"
      ? "AI preview"
      : variant === "scaled"
        ? "Scaled preview"
        : "Original preview";
    const url = previewImageUrl(id, variant, frame, scale, version);
    const promise = decodePreviewImage(url, alt)
      .then((image) => {
        cachePreviewImage(key, image);
        return image;
      })
      .finally(() => {
        state.previewImageInflight.delete(key);
      });
    state.previewImageInflight.set(key, promise);
    return promise;
  }

  async function fetchPreparedPreviewFrame(id, mode, frame) {
    const scale = Math.max(2, Number(state.preview.generatedFactor || 2));
    const version = state.preview.previewVersion || "";
    const hasGenerated = Boolean(state.preview.generatedAvailable);
    const effectiveMode =
      !hasGenerated && ["ai", "split", "side-by-side"].includes(mode)
        ? "original"
        : mode;

    if (effectiveMode === "split" || effectiveMode === "side-by-side") {
      const [left, right] = await Promise.all([
        fetchPreviewVariantImage(id, "scaled", frame, { scale, version }),
        fetchPreviewVariantImage(id, "ai", frame, { version }),
      ]);
      const panelWidth = Math.max(1, right.naturalWidth || left.naturalWidth || 1);
      const panelHeight = Math.max(1, right.naturalHeight || left.naturalHeight || 1);
      if (effectiveMode === "side-by-side") {
        return {
          kind: "side-by-side",
          left,
          right,
          panelWidth,
          panelHeight,
          width: panelWidth * 2 + 2,
          height: panelHeight,
        };
      }
      return {
        kind: "split",
        left,
        right,
        width: panelWidth,
        height: panelHeight,
      };
    }

    const variant =
      effectiveMode === "ai"
        ? "ai"
        : effectiveMode === "scaled"
          ? "scaled"
          : "original";
    const image = await fetchPreviewVariantImage(id, variant, frame, {
      scale,
      version,
    });
    return {
      kind: "single",
      image,
      width: Math.max(1, image.naturalWidth || 1),
      height: Math.max(1, image.naturalHeight || 1),
    };
  }

  function scheduleAnimationPrefetch(id, mode, startFrame, count) {
    if (count <= 1) {
      return;
    }
    const token = ++state.previewPrefetchToken;
    const scale = Math.max(2, Number(state.preview.generatedFactor || 2));
    const version = state.preview.previewVersion || "";
    const hasGenerated = Boolean(state.preview.generatedAvailable);
    const effectiveMode =
      !hasGenerated && ["ai", "split", "side-by-side"].includes(mode)
        ? "original"
        : mode;
    const variants =
      effectiveMode === "split" || effectiveMode === "side-by-side"
        ? ["ai", "scaled"]
        : effectiveMode === "ai"
          ? ["ai"]
          : effectiveMode === "scaled"
            ? ["scaled"]
            : ["original"];

    const maxAhead = Math.min(count - 1, state.preview.playing ? count - 1 : 24);
    const queue = [];
    for (let offset = 1; offset <= maxAhead; offset += 1) {
      const targetFrame = (startFrame + offset) % count;
      for (const variant of variants) {
        const key = previewImageCacheKey(id, variant, targetFrame, scale, version);
        if (
          !state.previewImageCache.has(key)
          && !state.previewImageInflight.has(key)
        ) {
          queue.push({ frame: targetFrame, variant });
        }
      }
    }
    if (!queue.length) {
      return;
    }

    const concurrency = 4;
    let index = 0;
    const pump = async () => {
      while (index < queue.length) {
        if (
          token !== state.previewPrefetchToken
          || id !== state.preview.id
          || mode !== state.preview.mode
          || state.preview.multiple
          || state.activeTab !== "resources"
        ) {
          return;
        }
        const task = queue[index++];
        try {
          await fetchPreviewVariantImage(id, task.variant, task.frame, {
            scale,
            version,
          });
        } catch {
          return;
        }
      }
    };
    const workerCount = Math.min(concurrency, queue.length);
    for (let worker = 0; worker < workerCount; worker += 1) {
      void pump();
    }
  }

  async function loadPreviewFrame(frame, { playback = false } = {}) {
    const id = state.preview.id;
    if (!id) {
      return false;
    }
    const count = Math.max(1, state.preview.count);
    const normalized = ((frame % count) + count) % count;
    const mode = state.preview.mode;
    const navigation = ++state.previewNavigation;
    state.preview.frame = normalized;
    updatePlaybackControls();
    if (!playback) {
      scheduleViewStateSave();
    }
    const hasVisiblePreview = Boolean(
      directPreviewCanvas()
      || directPreviewImage()
      || directSplitView()
      || directSideBySideView()
    );
    if (!playback && !hasVisiblePreview) {
      setPreviewLoading(true);
    }
    try {
      const prepared = await fetchPreparedPreviewFrame(id, mode, normalized);
      if (
        navigation !== state.previewNavigation
        || id !== state.preview.id
        || mode !== state.preview.mode
      ) {
        return false;
      }
      const renderToken = ++state.previewRenderToken;
      applyPreparedPreview(prepared, renderToken);
      setPreviewModeButtons();
      updatePlaybackControls();
      if (count > 1 && (!playback || normalized % 8 === 0)) {
        scheduleAnimationPrefetch(id, mode, normalized, count);
      }
      return true;
    } catch (error) {
      if (
        navigation !== state.previewNavigation
        || id !== state.preview.id
      ) {
        return false;
      }
      if (
        !directPreviewCanvas()
        && !directPreviewImage()
        && !directSplitView()
        && !directSideBySideView()
      ) {
        elements.previewStage.replaceChildren();
        const failure = document.createElement("div");
        failure.className = "empty-state";
        failure.textContent = error.message;
        elements.previewStage.append(failure, elements.previewBusy);
      }
      return false;
    } finally {
      if (navigation === state.previewNavigation) {
        setPreviewLoading(false);
      }
    }
  }

  async function playbackStep(token) {
    if (!state.preview.playing || token !== state.preview.playbackToken) {
      return;
    }
    const count = Math.max(1, state.preview.count);
    if (count <= 1) {
      pausePlaybackTimer();
      return;
    }
    const next = (state.preview.frame + 1) % count;
    const loaded = await loadPreviewFrame(next, { playback: true });
    if (!state.preview.playing || token !== state.preview.playbackToken) {
      return;
    }
    if (!loaded || state.preview.count <= 1) {
      pausePlaybackTimer();
      return;
    }
    state.preview.timer = setTimeout(
      () => void playbackStep(token),
      playbackIntervalMs()
    );
  }

  async function switchPreviewMode(mode) {
    state.preview.mode = mode;
    persisted.preferredPreviewMode = mode;
    state.preview.zoomManual = false;
    state.preview.panX = 0.5;
    state.preview.panY = 0.5;
    savePersistedLayout();
    scheduleViewStateSave();
    const request = state.previewRequest;
    const id = state.preview.id;
    ++state.previewNavigation;
    ++state.previewRenderToken;
    ++state.previewPrefetchToken;
    const shouldKeepPlaying =
      state.preview.playing || state.preview.desiredPlaying;
    const token = ++state.preview.playbackToken;
    if (state.preview.playing) {
      clearTimeout(state.preview.timer);
      state.preview.timer = null;
    }
    setPreviewModeButtons();
    const loaded = await loadPreviewFrame(state.preview.frame);
    if (
      request !== state.previewRequest
      || state.preview.id !== id
      || token !== state.preview.playbackToken
    ) {
      return;
    }
    if (
      loaded
      && !state.preview.multiple
      && state.activeTab === "resources"
      && shouldKeepPlaying
      && state.preview.desiredPlaying
      && state.preview.count > 1
    ) {
      startPlayback();
    } else if (state.preview.playing && (!loaded || state.preview.count <= 1)) {
      pausePlaybackTimer();
    }
  }

  function cancelMultiPreviewLoading() {
    state.multiPreviewRevision += 1;
    state.thumbnailObserver?.disconnect();
    state.thumbnailObserver = null;
    state.thumbnailQueue.length = 0;
  }

  function createThumbnailDataUrl(imageData) {
    if (!imageData) {
      return Promise.resolve("");
    }
    return new Promise((resolve) => {
      const image = new Image();
      image.onload = () => {
        const maxSide = Math.max(image.naturalWidth, image.naturalHeight);
        if (maxSide <= 128) {
          resolve(imageData);
          return;
        }
        const scale = 128 / maxSide;
        const canvas = document.createElement("canvas");
        canvas.width = Math.max(1, Math.round(image.naturalWidth * scale));
        canvas.height = Math.max(1, Math.round(image.naturalHeight * scale));
        const context = canvas.getContext("2d");
        if (!context) {
          resolve(imageData);
          return;
        }
        context.imageSmoothingEnabled = true;
        context.drawImage(image, 0, 0, canvas.width, canvas.height);
        resolve(canvas.toDataURL("image/png"));
      };
      image.onerror = () => resolve("");
      image.src = imageData;
    });
  }

  function pumpThumbnailQueue() {
    while (state.thumbnailActive < 1 && state.thumbnailQueue.length) {
      const task = state.thumbnailQueue.shift();
      if (task.revision !== state.multiPreviewRevision) {
        continue;
      }
      state.thumbnailActive += 1;
      void (async () => {
        try {
          let preview = state.thumbnailCache.get(task.resource.id);
          if (!state.thumbnailCache.has(task.resource.id)) {
            const detail = await apiGet(
              `resources/${encodeURIComponent(task.resource.id)}`
            );
            preview = await createThumbnailDataUrl(detail.preview || "");
            state.thumbnailCache.set(task.resource.id, preview);
            if (state.thumbnailCache.size > 200) {
              state.thumbnailCache.delete(
                state.thumbnailCache.keys().next().value
              );
            }
          }
          if (
            task.revision !== state.multiPreviewRevision
            || !task.image.isConnected
          ) {
            return;
          }
          if (preview) {
            task.image.src = preview;
            task.image.classList.remove("loading");
            task.card.classList.remove("unavailable");
          } else {
            task.image.remove();
            task.card.classList.add("unavailable");
          }
        } catch {
          if (task.revision === state.multiPreviewRevision && task.image.isConnected) {
            task.image.remove();
            task.card.classList.add("unavailable");
          }
        } finally {
          state.thumbnailActive = Math.max(0, state.thumbnailActive - 1);
          pumpThumbnailQueue();
        }
      })();
    }
  }

  function queueThumbnailLoad(card, image, resource, revision) {
    state.thumbnailQueue.push({ card, image, resource, revision });
    pumpThumbnailQueue();
  }

  function renderMultiResourcePreview(resources) {
    cancelMultiPreviewLoading();
    state.preview.loading = false;
    pausePlaybackTimer();
    ++state.previewRequest;
    ++state.previewNavigation;
    ++state.previewRenderToken;
    ++state.previewPrefetchToken;
    state.previewImageInflight.clear();
    state.preview.multiple = true;
    state.preview.id = "";
    state.preview.frame = 0;
    state.preview.count = 1;
    elements.previewZoom.disabled = true;
    elements.splitControl.hidden = true;
    elements.previewStage.classList.remove("is-side-by-side");
    elements.previewStage.classList.add("multi-selection");
    elements.previewStage.replaceChildren();
    setPreviewLoading(false);

    const revision = state.multiPreviewRevision;
    const grid = document.createElement("div");
    grid.className = "multi-preview-grid";
    const pending = [];
    const pendingByCard = new Map();
    for (const resource of resources) {
      const card = document.createElement("button");
      card.type = "button";
      card.className = "multi-preview-card";
      card.title = resource.path;

      const thumb = document.createElement("span");
      thumb.className = "multi-preview-thumb";
      const fallback = document.createElement("span");
      fallback.className = "multi-preview-placeholder";
      fallback.textContent = resource.animation ? "DEF" : "IMG";
      const image = document.createElement("img");
      image.className = "multi-preview-image";
      image.alt = "";
      thumb.append(fallback, image);

      const name = document.createElement("span");
      name.className = "multi-preview-name";
      name.textContent = resource.fileName;
      name.title = resource.path;
      card.append(thumb, name);

      const cached = state.thumbnailCache.get(resource.id);
      if (state.thumbnailCache.has(resource.id)) {
        if (cached) {
          image.src = cached;
        } else {
          image.remove();
          card.classList.add("unavailable");
        }
      } else {
        image.classList.add("loading");
        const task = { card, image, resource };
        pending.push(task);
        pendingByCard.set(card, task);
      }
      card.addEventListener("dblclick", () => {
        selectResourceRow(resource.id);
      });
      grid.append(card);
    }
    elements.previewStage.append(grid);
    elements.previewStage.append(elements.previewBusy);

    if (
      pending.length
      && "IntersectionObserver" in window
    ) {
      const observer = new IntersectionObserver(
        (entries) => {
          for (const entry of entries) {
            if (!entry.isIntersecting) {
              continue;
            }
            observer.unobserve(entry.target);
            const task = pendingByCard.get(entry.target);
            if (task) {
              queueThumbnailLoad(
                task.card,
                task.image,
                task.resource,
                revision
              );
            }
          }
        },
        {
          root: elements.previewStage,
          rootMargin: "120px",
        }
      );
      state.thumbnailObserver = observer;
      for (const task of pending) {
        observer.observe(task.card);
      }
    } else {
      for (const task of pending) {
        queueThumbnailLoad(
          task.card,
          task.image,
          task.resource,
          revision
        );
      }
    }

    state.preview.detail = null;
    state.preview.multiCount = resources.length;
    elements.previewName.textContent = t("preview.multiSelectedName", {
      count: resources.length,
    });
    elements.previewPath.textContent = t("preview.multiSelectedPath", {
      count: resources.length,
    });
    elements.previewDetail.textContent = t("preview.multiSelectedDetail");
    elements.previewSource.textContent = "";
    setPreviewModeButtons();
    updatePlaybackControls();
  }

  function clearPreview() {
    cancelMultiPreviewLoading();
    state.preview.loading = false;
    state.preview.detail = null;
    state.preview.multiCount = 0;
    pausePlaybackTimer();
    ++state.previewRequest;
    ++state.previewNavigation;
    ++state.previewRenderToken;
    ++state.previewPrefetchToken;
    state.previewImageInflight.clear();
    state.previewImageCache.clear();
    state.preview.multiple = false;
    state.preview.id = "";
    state.preview.frame = 0;
    state.preview.count = 1;
    state.preview.generatedAvailable = false;
    state.preview.previewVersion = "";
    state.preview.zoomManual = false;
    state.preview.panX = 0.5;
    state.preview.panY = 0.5;
    state.preview.width = 0;
    state.preview.height = 0;
    state.preview.panelWidth = 0;
    state.preview.panelHeight = 0;
    elements.previewZoom.disabled = false;
    elements.splitControl.hidden = true;
    elements.previewStage.classList.remove("multi-selection", "is-side-by-side");
    elements.previewStage.replaceChildren();
    const empty = document.createElement("div");
    empty.className = "empty-state";
    empty.textContent = t("preview.empty");
    elements.previewStage.append(empty, elements.previewBusy);
    elements.previewName.textContent = t("preview.noneSelected");
    elements.previewPath.textContent = "";
    elements.previewDetail.textContent = "";
    elements.previewSource.textContent = "";
    setPreviewLoading(false);
    setPreviewModeButtons();
    updatePlaybackControls();
  }

  async function loadPreview(id, { frame = null } = {}) {
    if (!id) {
      return;
    }
    cancelMultiPreviewLoading();
    const request = ++state.previewRequest;
    ++state.previewNavigation;
    ++state.previewRenderToken;
    ++state.previewPrefetchToken;
    const explicitFrame =
      Number.isInteger(frame) && frame >= 0 ? frame : null;
    const restoredPreview = explicitFrame === null
      && persisted.pendingPreview
      && persisted.pendingPreview.id === id
        ? persisted.pendingPreview
        : null;
    if (explicitFrame !== null || restoredPreview) {
      persisted.pendingPreview = null;
    }
    const resource = state.resources.get(id);
    state.preview.multiple = false;
    state.preview.id = id;
    state.preview.frame = explicitFrame !== null
      ? explicitFrame
      : restoredPreview
        ? restoredPreview.frame
        : 0;
    state.preview.count = Math.max(1, Number(resource?.frameCount || 1));
    state.preview.loading = true;
    state.preview.zoomManual = Boolean(restoredPreview?.zoomManual);
    if (state.preview.zoomManual && restoredPreview?.zoom !== null) {
      setPreviewZoom(restoredPreview.zoom);
    }
    state.preview.panX = restoredPreview?.panX !== null
      && restoredPreview?.panX !== undefined
      ? clamp01(restoredPreview.panX)
      : 0.5;
    state.preview.panY = restoredPreview?.panY !== null
      && restoredPreview?.panY !== undefined
      ? clamp01(restoredPreview.panY)
      : 0.5;
    pausePlaybackTimer();
    elements.previewZoom.disabled = false;
    setPreviewModeButtons();
    updatePlaybackControls();
    elements.previewStage.classList.remove("multi-selection", "is-side-by-side");
    const loading = document.createElement("div");
    loading.className = "empty-state";
    loading.textContent = t("preview.loading");
    replacePreviewContent(loading);
    if (resource) {
      elements.previewName.textContent = resource.fileName;
      elements.previewPath.textContent = resource.path;
      elements.previewDetail.textContent = t("preview.loadingInfo");
      elements.previewSource.textContent = resource.sourcePath
        ? `${resource.sourcePath} | ${resource.sourceEntry || "-"}`
        : "";
    }
    setPreviewLoading(true);
    try {
      const detail = await apiGet(`resources/${encodeURIComponent(id)}`);
      if (request !== state.previewRequest || state.preview.id !== id) {
        return;
      }
      state.preview.count = Math.max(1, Number(detail.frameCount || 1));
      if (typeof detail.defaultSeed === "number") {
        state.defaultSeed = detail.defaultSeed;
      }
      if (typeof detail.defaultRefineSeed === "number") {
        state.defaultRefineSeed = detail.defaultRefineSeed;
      }
      if (resource) {
        resource.seed = hasFixedSeedValue(detail.seed) ? detail.seed : null;
        resource.frameSeeds = normalizedResourceFrameSeeds(detail);
        resource.refine = normalizedSingleRefine(detail.refine);
        resource.frameRefines = normalizedResourceFrameRefines(detail);
      }
      state.preview.generatedAvailable = Boolean(detail.generated);
      state.preview.generatedFactor = Number(detail.generatedFactor || 2);
      state.preview.sourceWidth = Math.max(0, Number(detail.width || 0));
      state.preview.sourceHeight = Math.max(0, Number(detail.height || 0));
      state.preview.previewVersion = String(detail.previewVersion || "");
      if (
        state.preview.generatedAvailable
        && VALID_PREVIEW_MODES.has(persisted.preferredPreviewMode)
      ) {
        state.preview.mode = persisted.preferredPreviewMode;
      }
      if (!state.preview.generatedAvailable
        && ["ai", "split", "side-by-side"].includes(state.preview.mode)) {
        state.preview.mode = "original";
      }
      state.preview.detail = detail;
      elements.previewName.textContent = detail.name || resource?.fileName || id;
      elements.previewPath.textContent = detail.path || resource?.path || "";
      elements.previewDetail.textContent = formatPreviewDetailLine(detail);
      if (resource) {
        resource.sourcePath = detail.sourcePath || resource.sourcePath || "";
        resource.sourceEntry = detail.sourceEntry || resource.sourceEntry || "";
        resource.reference = detail.reference || resource.reference || "";
        resource.generatedUpdatedAt =
          typeof detail.generatedUpdatedAt === "number" && detail.generatedUpdatedAt > 0
            ? detail.generatedUpdatedAt
            : null;
        const activeRow = [...elements.fileList.children].find(
          (row) => row.dataset?.resourceId === resource.id
        );
        const updatedCell = activeRow?.querySelector(".file-updated");
        if (updatedCell) {
          updateResourceUpdatedCell(updatedCell, resource);
        }
      }
      elements.previewSource.textContent = detail.sourcePath
        ? `${detail.sourcePath} | ${detail.sourceEntry || "-"}${detail.reference ? ` | ${detail.reference}` : ""}`
        : detail.reference || "";
      setPreviewModeButtons();
      updatePlaybackControls();
      if (detail.preview) {
        const originalKey = previewImageCacheKey(
          id,
          "original",
          0,
          0,
          state.preview.previewVersion
        );
        if (!state.previewImageCache.has(originalKey)) {
          try {
            const firstImage = await decodePreviewImage(
              detail.preview,
              "Original preview"
            );
            cachePreviewImage(originalKey, firstImage);
          } catch {
            // Fall back to fetching frame 0 from the binary endpoint.
          }
        }
      }
      const requestedFrame = explicitFrame !== null
        ? explicitFrame
        : restoredPreview
          ? restoredPreview.frame
          : 0;
      const initialFrame = Math.min(
        Math.max(0, requestedFrame),
        Math.max(0, state.preview.count - 1)
      );
      const loaded = await loadPreviewFrame(initialFrame);
      if (request !== state.previewRequest || state.preview.id !== id) {
        return;
      }
      state.preview.loading = false;
      if (
        loaded
        && !state.preview.multiple
        && state.activeTab === "resources"
        && state.preview.desiredPlaying
        && state.preview.count > 1
      ) {
        startPlayback();
      } else {
        updatePlaybackControls();
      }
    } catch (error) {
      if (request === state.previewRequest && state.preview.id === id) {
        state.preview.loading = false;
        elements.previewDetail.textContent = error.message;
        elements.previewStage.replaceChildren();
        const failure = document.createElement("div");
        failure.className = "empty-state";
        failure.textContent = error.message;
        elements.previewStage.append(failure, elements.previewBusy);
        updatePlaybackControls();
      }
    } finally {
      if (request === state.previewRequest && state.preview.id === id) {
        state.preview.loading = false;
        setPreviewLoading(false);
        updatePlayButton();
      }
    }
  }

  function applySelectionIds(ids) {
    if (!Array.isArray(ids)) {
      return;
    }
    state.selectedIds = new Set(ids);
    for (const resource of state.resources.values()) {
      resource.selected = state.selectedIds.has(resource.id);
    }
    updateAllNodeCounts();
    renderTree();
    renderFiles();
    updateSelectionSummary();
  }

  function isDescendantNode(nodeId, ancestorId) {
    if (!nodeId || !ancestorId) {
      return false;
    }
    let current = state.parents.get(nodeId);
    while (current) {
      if (current === ancestorId) {
        return true;
      }
      current = state.parents.get(current);
    }
    return false;
  }

  async function treeOperation(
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
          state.selectedNodeId = nextSelectedNodeId;
        }
        await load(true);
      }
    } catch (error) {
      if (rethrow) {
        throw error;
      }
      handleError(error);
    }
  }

  async function promptTreeName({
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

  function formatPreviewDetailLine(detail) {
    if (!detail) {
      return "";
    }
    const dimensions = detail.width && detail.height
      ? `${detail.width}x${detail.height}`
      : t("preview.unknownSize");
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

  async function promptAddGroup() {
    await promptTreeName({
      title: t("tree.dialogAddDirTitle"),
      label: t("tree.dialogAddDirLabel"),
      value: t("tree.dialogAddDirDefault"),
      confirmText: t("common.add"),
      busyText: t("common.adding"),
      payload: (name) => ({ operation: "add-group", name }),
    });
  }

  async function showDeleteResourcesDialog(resources) {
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

  async function showTreeDeleteDialog(node) {
    const parentId = state.parents.get(node.id);
    const parentNode = parentId ? state.nodes.get(parentId) : null;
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
          state.selectedNodeId === node.id
          || isDescendantNode(state.selectedNodeId, node.id);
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

  function closeMenus() {
    elements.resourceMenu.hidden = true;
    elements.treeMenu.hidden = true;
  }

  function positionMenu(menu, event) {
    menu.hidden = false;
    const rect = menu.getBoundingClientRect();
    const left = Math.min(event.clientX, window.innerWidth - rect.width - 8);
    const top = Math.min(event.clientY, window.innerHeight - rect.height - 8);
    menu.style.left = `${Math.max(6, left)}px`;
    menu.style.top = `${Math.max(6, top)}px`;
  }

  function openResourceMenu(event, id) {
    closeMenus();
    state.resourceMenuId = id;
    const resource = state.resources.get(id);
    const selectedRows = selectedRowResources();
    if (elements.resourceMenuMappings) {
      elements.resourceMenuMappings.replaceChildren();
      const mappingNames = resourceMappingNames(resource);
      if (mappingNames.length === 0) {
        const emptyButton = document.createElement("button");
        emptyButton.type = "button";
        emptyButton.disabled = true;
        emptyButton.textContent = t("files.menuJumpMapping");
        emptyButton.title = t("files.menuJumpMappingNoneTitle");
        elements.resourceMenuMappings.append(emptyButton);
      } else if (mappingNames.length === 1) {
        const mappingName = mappingNames[0];
        const button = document.createElement("button");
        button.type = "button";
        button.dataset.resourceCommand = "jump-mapping";
        button.dataset.mappingName = mappingName;
        button.textContent = t("files.menuJumpMappingOne", { name: mappingName });
        button.title = t("files.menuJumpMappingTitle", { name: mappingName });
        elements.resourceMenuMappings.append(button);
      } else {
        addMenuGroupLabel(elements.resourceMenuMappings, t("files.menuJumpMapping"));
        for (const mappingName of mappingNames) {
          const button = document.createElement("button");
          button.type = "button";
          button.dataset.resourceCommand = "jump-mapping";
          button.dataset.mappingName = mappingName;
          button.textContent = mappingName;
          button.title = t("files.menuJumpMappingTitle", { name: mappingName });
          elements.resourceMenuMappings.append(button);
        }
      }
    }
    for (const button of elements.resourceMenu.querySelectorAll("button")) {
      const command = button.dataset.resourceCommand;
      if (command === "clear-selection") {
        button.disabled = state.selectedIds.size === 0;
      } else if (command === "set-animation" || command === "set-image") {
        const animation = command === "set-animation";
        const active = selectedRows.length > 0
          && selectedRows.every((candidate) => Boolean(candidate.animation) === animation);
        button.disabled = selectedRows.length === 0;
        button.classList.toggle("is-active", active);
        button.setAttribute("aria-pressed", String(active));
      } else if (command === "set-seed") {
        button.disabled = selectedRows.length === 0;
      } else if (command === "open-directory") {
        button.disabled = !resource?.hasGeneratedFiles;
      } else if (command === "delete-generated") {
        button.disabled = !selectedRows.some(
          (candidate) => candidate.hasGeneratedFiles
        );
      }
    }
    positionMenu(elements.resourceMenu, event);
  }

  function addMenuButton(menu, label, handler, disabled = false) {
    const button = document.createElement("button");
    button.type = "button";
    button.textContent = label;
    button.disabled = disabled;
    button.addEventListener("click", async () => {
      closeMenus();
      try {
        await handler();
      } catch (error) {
        handleError(error);
      }
    });
    menu.append(button);
    return button;
  }

  function addMenuGroupLabel(menu, label) {
    const element = document.createElement("span");
    element.className = "menu-group-label";
    element.textContent = label;
    menu.append(element);
  }

  function openTreeMenu(event, node) {
    closeMenus();
    elements.treeMenu.replaceChildren();
    if (node.virtualGroup) {
      addMenuButton(
        elements.treeMenu,
        t("tree.autoManagedMenu"),
        async () => {},
        true
      );
      positionMenu(elements.treeMenu, event);
      return;
    }
    if (node.virtualRoot || node.configuredRoot) {
      addMenuButton(elements.treeMenu, t("tree.menuAddDir"), async () => {
        await promptAddGroup();
      });
      addMenuButton(elements.treeMenu, t("tree.menuRename"), async () => {
        await promptTreeName({
          title: t("tree.dialogRenameRootTitle"),
          label: t("tree.dialogRenameRootLabel"),
          value: node.name,
          confirmText: t("common.rename"),
          busyText: t("common.renaming"),
          payload: (name) => ({ operation: "rename-root", name }),
        });
      });
      positionMenu(elements.treeMenu, event);
      return;
    }
    const path = node.path || [];
    addMenuButton(elements.treeMenu, t("tree.menuAddDir"), async () => {
      await promptTreeName({
        title: t("tree.dialogAddDirTitle"),
        label: t("tree.dialogAddDirLabel"),
        value: t("tree.dialogAddDirDefault"),
        confirmText: t("common.add"),
        busyText: t("common.adding"),
        payload: (name) => ({
          operation: "add-folder",
          groupIndex: node.groupIndex,
          path,
          name,
        }),
      });
    });
    addMenuButton(elements.treeMenu, t("tree.menuRename"), async () => {
      await promptTreeName({
        title: t("tree.dialogRenameDirTitle"),
        label: t("tree.dialogRenameDirLabel"),
        value: node.name,
        confirmText: t("common.rename"),
        busyText: t("common.renaming"),
        payload: (name) => ({
          operation: "rename",
          groupIndex: node.groupIndex,
          path,
          name,
        }),
      });
    });
    const separator = document.createElement("span");
    separator.className = "menu-separator";
    elements.treeMenu.append(separator);
    addMenuGroupLabel(elements.treeMenu, t("tree.menuSchemeHeading"));
    const activeAlgorithm = node.skipGeneration
      ? "none"
      : node.algorithm || "realesrgan";
    const options = [
      { value: "none", label: t("tree.schemeSkip"), installed: true },
      ...(state.schemes || []).map((scheme) => ({
        value: scheme.algorithm,
        label: scheme.name,
        installed: Boolean(scheme.installed),
        description: scheme.summary,
        status: scheme.status,
      })),
    ];
    for (const option of options) {
      const label = option.installed
        ? option.label
        : t("tree.schemeNotInstalledSuffix", { label: option.label });
      const button = addMenuButton(elements.treeMenu, label, async () => {
        await treeOperation({
          operation: "algorithm",
          groupIndex: node.groupIndex,
          path,
          algorithm: option.value,
        });
      });
      button.disabled = !option.installed;
      button.title = option.installed
        ? option.description || option.label
        : option.status || t("tree.installInQtHint");
      button.classList.toggle("is-active", activeAlgorithm === option.value);
      button.setAttribute(
        "aria-pressed",
        String(activeAlgorithm === option.value)
      );
    }
    if ((state.schemes || []).some((scheme) => !scheme.installed)) {
      const installHint = addMenuButton(
        elements.treeMenu,
        t("tree.installInQtHint"),
        async () => {}
      );
      installHint.disabled = true;
    }
    const deleteSeparator = document.createElement("span");
    deleteSeparator.className = "menu-separator";
    elements.treeMenu.append(deleteSeparator);
    const deleteButton = addMenuButton(
      elements.treeMenu,
      t("tree.menuDelete"),
      async () => {
        await showTreeDeleteDialog(node);
      }
    );
    deleteButton.classList.add("danger-text");
    positionMenu(elements.treeMenu, event);
  }

  async function runResourceCommand(command, button = null) {
    const resource = state.resources.get(state.resourceMenuId);
    if (!resource) {
      return;
    }
    if (command === "jump-mapping") {
      const mappingName = button?.dataset?.mappingName || "";
      if (mappingName) {
        await jumpToMappingForResource(mappingName, resource);
      }
      return;
    }
    if (command === "clear-selection") {
      clearSelectedResources();
      return;
    }
    if (command === "delete-generated") {
      await showDeleteResourcesDialog(selectedRowResources());
      return;
    }
    if (command === "copy-path") {
      try {
        await navigator.clipboard.writeText(resource.path);
      } catch {
        const textarea = document.createElement("textarea");
        textarea.value = resource.path;
        textarea.style.position = "fixed";
        textarea.style.opacity = "0";
        document.body.append(textarea);
        textarea.select();
        document.execCommand("copy");
        textarea.remove();
      }
      showTemporaryNotice(t("files.noticeCopied", { path: resource.path }));
      return;
    }
    if (command === "set-animation" || command === "set-image") {
      const targets = selectedRowResources();
      if (!targets.length) {
        targets.push(resource);
      }
      const animation = command === "set-animation";
      const ids = targets.map((candidate) => candidate.id);
      await apiJson("PUT", "resource-tree/animations", {
        ids,
        animation,
      });
      for (const id of ids) {
        const target = state.resources.get(id);
        if (target) {
          target.animation = animation;
        }
      }
      renderFiles();
      const kind = animation ? t("files.kindAnimation") : t("files.kindImage");
      showTemporaryNotice(
        targets.length === 1
          ? t("files.noticeMarkedSingle", { kind })
          : t("files.noticeMarkedMulti", { count: targets.length, kind })
      );
      return;
    }
    if (command === "set-seed") {
      const targets = selectedRowResources();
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

  async function deleteGeneratedResources(resources) {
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
        await load(true);
        if (result.error) {
          throw new Error(result.error);
        }
        if (targets.every(
          (resource) => !state.resources.get(resource.id)?.hasGeneratedFiles
        )) {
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

  async function load(preserveUi = false) {
    if (state.reloading) {
      return;
    }
    state.reloading = true;
    updateAutoDetectButtonState();
    const previousNodeId = state.selectedNodeId;
    const previousCurrentId = state.currentId;
    const previousSelectedRowIds = new Set(state.selectedRowIds);
    const previousAnchorId = state.selectionAnchorId;
    const previousSearch = state.search;
    const previousExpanded = new Set(state.expanded);
    try {
      const data = await apiGet("bootstrap");
      if (data.language && window.VcmiHighresI18n?.setLang) {
        await window.VcmiHighresI18n.setLang(data.language);
      }
      state.data = data;
      if (typeof data.defaultSeed === "number") {
        state.defaultSeed = data.defaultSeed;
      }
      state.schemes = Array.isArray(data.schemes) ? data.schemes : [];
      applyGenerationState(data.generation);
      state.mod = data.mod || state.mod;
      state.config = data.config || state.config;
      ++state.metadataRevision;
      state.metadataQueue = [];
      state.metadataQueuedIds.clear();
      state.metadataLoading = false;
      state.resources = new Map(
        (data.resources || []).map((resource) => {
          const path = String(resource.path || resource.name || "");
          return [resource.id, {
            ...resource,
            path,
            fileName: String(resource.fileName || path.split("/").pop() || path),
            metadataLoaded:
              typeof resource.width === "number"
              && typeof resource.height === "number"
              && typeof resource.frameCount === "number",
            metadataAvailable: Boolean(resource.metadataAvailable),
          }];
        })
      );
      state.selectedIds = new Set(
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
      state.tree = {
        id: "true-root",
        name: "",
        virtualRoot: true,
        children: [
          ...configuredRootChildren,
          ...unclassifiedGroups,
        ],
      };
      indexTree([state.tree]);
      state.expanded = new Set(
        [...state.nodes.values()]
          .filter((node) => node.depth <= 1)
          .map((node) => node.id)
      );
      const restored = !preserveUi ? persisted.pendingResources : null;
      if (restored) {
        persisted.pendingResources = null;
      }
      if (preserveUi) {
        if (state.nodes.has(previousNodeId)) {
          state.selectedNodeId = previousNodeId;
        }
        for (const id of previousExpanded) {
          if (state.nodes.has(id)) {
            state.expanded.add(id);
          }
        }
        state.search = previousSearch;
        elements.search.value = previousSearch;
        state.currentId = state.resources.has(previousCurrentId)
          ? previousCurrentId
          : "";
      } else if (restored) {
        if (restored.hasExpanded) {
          state.expanded = new Set(
            restored.expanded.filter((id) => state.nodes.has(id))
          );
        }
        if (restored.selectedNodeId && state.nodes.has(restored.selectedNodeId)) {
          state.selectedNodeId = restored.selectedNodeId;
        }
        if (restored.currentId && state.resources.has(restored.currentId)) {
          state.currentId = restored.currentId;
        }
      }
      if (!state.selectedNodeId || !state.nodes.has(state.selectedNodeId)) {
        const initial = firstResourceNode([state.tree]);
        if (initial) {
          state.selectedNodeId = initial.id;
          expandParents(initial.id);
          state.currentId = state.currentId || initial.fileIds?.[0] || "";
        }
      }
      updateSourceLabel();
      const visibleResources = filteredResources();
      const visibleIds = new Set(
        visibleResources.map((resource) => resource.id)
      );
      const sourceRowIds = preserveUi
        ? [...previousSelectedRowIds]
        : restored
          ? restored.selectedRowIds
          : [];
      const sourceCurrentId = preserveUi
        ? previousCurrentId
        : restored
          ? restored.currentId
          : state.currentId;
      const sourceAnchorId = preserveUi
        ? previousAnchorId
        : restored
          ? restored.selectionAnchorId
          : "";
      const retainedRows = sourceRowIds.filter((id) => visibleIds.has(id));
      const previousCurrentVisible =
        Boolean(sourceCurrentId) && visibleIds.has(sourceCurrentId);
      if (
        !retainedRows.length
        && previousCurrentVisible
      ) {
        retainedRows.push(sourceCurrentId);
      }
      if (!retainedRows.length && visibleResources.length) {
        retainedRows.push(visibleResources[0].id);
      }
      state.selectedRowIds = new Set(retainedRows);
      state.currentId = previousCurrentVisible
        ? sourceCurrentId
        : retainedRows[0] || visibleResources[0]?.id || "";
      state.selectionAnchorId = visibleIds.has(sourceAnchorId)
        ? sourceAnchorId
        : state.currentId;
      persisted.resourcesHydrated = true;
      updateAllNodeCounts();
      renderTree();
      renderFiles();
      updateSelectionSummary();
      const initialJumpTarget = pendingJumpTarget;
      pendingJumpTarget = null;
      const jumped = initialJumpTarget
        ? jumpToResourceTarget(initialJumpTarget)
        : false;
      if (!jumped) {
        if (restored) {
          if (!elements.tabViews.resources.hidden) {
            requestAnimationFrame(() => {
              if (restored.treeScrollTop !== null && restored.treeScrollTop > 0) {
                elements.tree.scrollTop = restored.treeScrollTop;
              } else if (state.selectedNodeId) {
                scrollTreeNodeIntoView(state.selectedNodeId);
              }
              if (restored.fileListScrollTop !== null && restored.fileListScrollTop > 0) {
                elements.fileList.scrollTop = restored.fileListScrollTop;
              } else if (state.currentId) {
                scrollResourceRowIntoView(state.currentId);
              }
            });
          } else {
            persisted.pendingResourcesScroll = {
              tree: restored.treeScrollTop,
              fileList: restored.fileListScrollTop,
            };
          }
        }
        if (state.currentId) {
          showRowSelectionPreview();
        } else {
          clearPreview();
        }
        scheduleViewStateSave();
        if (!initialJumpTarget) {
          hideNotice();
        }
      }
    } catch (error) {
      if (error.status === 409) {
        showNotice(error.message, error.payload?.sourceId || "");
      } else {
        showNotice(error.message);
      }
    } finally {
      state.reloading = false;
      updateAutoDetectButtonState();
      if (pendingJumpTarget && state.resources.size > 0) {
        const queuedTarget = pendingJumpTarget;
        pendingJumpTarget = null;
        jumpToResourceTarget(queuedTarget);
      }
    }
  }

  elements.search.addEventListener("input", () => {
    const previousId = state.currentId;
    state.search = elements.search.value;
    const resources = filteredResources();
    if (previousId && resources.some((resource) => resource.id === previousId)) {
      state.selectedRowIds = new Set([previousId]);
      state.selectionAnchorId = previousId;
      state.currentId = previousId;
    } else {
      resetRowSelectionForResources(resources, true);
    }
    renderFiles();
    updateSelectionSummary();
    if (state.currentId) {
      scrollResourceRowIntoView(state.currentId);
    }
    if (previousId !== state.currentId || !state.preview.id) {
      showRowSelectionPreview();
    }
    scheduleViewStateSave();
  });
  for (const button of elements.fileStatusButtons) {
    button.addEventListener("click", () => {
      setFileStatusFilter(button.dataset.fileStatus);
    });
  }
  bindTableColumnResizers(fileColumnConfig());
  bindTableColumnResizers(treeColumnConfig());
  bindTableColumnResizers(mappingColumnConfig());
  elements.treeSearch.addEventListener("input", () => {
    state.treeSearch = elements.treeSearch.value;
    renderTree();
    scheduleViewStateSave();
  });
  elements.mappingSearch.addEventListener("input", () => {
    state.mappingSearch = elements.mappingSearch.value;
    renderMappingFrames();
    scheduleViewStateSave();
  });
  elements.mappingFrameList.addEventListener("keydown", (event) => {
    if (event.key !== "ArrowUp" && event.key !== "ArrowDown") {
      return;
    }
    if (!event.target.closest(".mapping-frame-row")) {
      return;
    }
    const pairs = filteredMappingPairs();
    if (!pairs.length) {
      return;
    }
    event.preventDefault();
    let index = pairs.findIndex(
      (pair) => mappingPairKey(pair) === state.selectedPairKey
    );
    if (index < 0) {
      index = 0;
    } else {
      index = event.key === "ArrowDown"
        ? Math.min(pairs.length - 1, index + 1)
        : Math.max(0, index - 1);
    }
    selectMappingPair(pairs[index], { focus: true });
  });
  for (const button of elements.tabButtons) {
    button.addEventListener("click", () => {
      activateTab(button.dataset.mainTab);
    });
  }
  if (elements.mappingPreviewCutout) {
    elements.mappingPreviewCutout.addEventListener("change", () => {
      if (elements.mappingPreviewCutout.disabled) {
        return;
      }
      state.mappingPreviewMode = elements.mappingPreviewCutout.checked
        ? "cutout"
        : "original";
      persisted.preferredMappingPreviewMode = state.mappingPreviewMode;
      savePersistedLayout();
      renderMappingPreview();
    });
  }
  for (const button of elements.mappingPreviewHdButtons || []) {
    button.addEventListener("click", () => {
      if (button.disabled) {
        return;
      }
      const mode = button.dataset.mappingHdMode;
      if (!VALID_MAPPING_PREVIEW_HD_MODES.has(mode)) {
        return;
      }
      persisted.preferredMappingPreviewHdMode = mode;
      savePersistedLayout();
      renderMappingPreview();
    });
  }
  elements.mappingPreviewZoom.addEventListener("input", () => {
    const index = Math.trunc(Number(elements.mappingPreviewZoom.value));
    const level = MAPPING_PREVIEW_ZOOM_LEVELS[index] ?? 100;
    state.mappingPreviewZoomManual = true;
    setMappingPreviewZoom(level);
    state.mappingPreviewFit?.();
    scheduleViewStateSave();
  });

  document.querySelector("#select-visible").addEventListener("click", () => {
    for (const resource of filteredResources()) {
      if (!resource.selectable) {
        continue;
      }
      state.selectedIds.add(resource.id);
      resource.selected = true;
    }
    updateAllNodeCounts();
    renderTree();
    renderFiles();
    updateSelectionSummary();
    queueSelectionSave();
  });

  document.querySelector("#clear-selection").addEventListener(
    "click",
    clearSelectedResources
  );

  elements.generateButton.addEventListener("click", async () => {
    if (state.generation.running) {
      return;
    }
    elements.generateButton.disabled = true;
    setButtonLabel(elements.generateButton, t("tree.starting"));
    try {
      await saveSelection();
      if (!state.generation.canGenerate) {
        throw new Error(t("tree.errorSelectToGenerate"));
      }
      const result = await apiJson("POST", "generation/jobs");
      applyGenerationState(result.generation);
      showNotice(
        t("tree.noticeGenerationStarted", { count: state.generation.selectedCount })
      );
    } catch (error) {
      handleError(error);
      await refreshGenerationState();
    }
  });

  function updateAutoDetectButtonState() {
    if (!elements.autoDetectAnimationsButton) {
      return;
    }
    const disabled =
      state.autoDetectingAnimations
      || state.generation.running
      || state.reloading
      || !state.tree;
    elements.autoDetectAnimationsButton.disabled = disabled;
    const label = elements.autoDetectAnimationsButton.querySelector("span");
    if (label) {
      label.textContent = state.autoDetectingAnimations
        ? t("files.autoDetectBusy")
        : t("files.autoDetect");
    }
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

  function locateResourceInMainList(resourceId) {
    if (!resourceId || !state.tree) {
      return;
    }
    activateTab("resources");
    const node = findTreeNodeForResource(state.tree, resourceId);
    if (node) {
      if (state.treeSearch) {
        state.treeSearch = "";
        elements.treeSearch.value = "";
      }
      expandParents(node.id);
      state.selectedNodeId = node.id;
    }
    if (state.search) {
      state.search = "";
      elements.search.value = "";
    }
    if (state.fileStatusFilter !== "all") {
      state.fileStatusFilter = "all";
      for (const button of elements.fileStatusButtons) {
        button.classList.toggle(
          "active",
          button.dataset.fileStatus === "all"
        );
      }
    }
    renderTree();
    renderFiles();
    updateSelectionSummary();
    selectResourceRow(resourceId);
    scrollResourceRowIntoView(resourceId);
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
        const target = state.resources.get(id);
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
        const target = state.resources.get(id);
        if (target) {
          target.animation = false;
        }
      }
    }
    renderFiles();
    const updatedTotal = toTrueIds.length + toFalseIds.length;
    if (updatedTotal > 0) {
      showNotice(
        t("files.noticeAutoDetectUpdated", {
          total: updatedTotal,
          toAnim: toTrueIds.length,
          toAtlas: toFalseIds.length,
        })
      );
      state.noticeTimer = setTimeout(hideNotice, 3500);
    }
  }

  async function runAutoDetectAnimations() {
    if (state.autoDetectingAnimations || state.generation.running || !state.tree) {
      return;
    }
    state.autoDetectingAnimations = true;
    updateAutoDetectButtonState();
    showNotice(t("files.noticeAutoDetectChecking"));
    try {
      const result = await apiJson(
        "POST",
        "resource-tree/animations/auto-detect",
        {}
      );
      const changes = Array.isArray(result.changes) ? result.changes : [];
      if (changes.length) {
        hideNotice();
        animationChangesPanel?.open({
          sourceLabel: state.data?.source || state.mod || "",
          totalDefCount: Number(result.totalDefCount || 0),
          classifiedCount: Number(result.classifiedCount || 0),
          skippedCount: Number(result.skippedCount || 0),
          changes,
          treeRoot: state.tree,
          loadDetail: (id) => apiGet(`resources/${encodeURIComponent(id)}`),
          frameImageUrl: (id, frame, version) => previewImageUrl(
            id,
            "original",
            frame,
            0,
            version
          ),
          onConfirm: applyAutoDetectedAnimationChanges,
          onLocate: locateResourceInMainList,
        });
      } else {
        showNotice(
          t("files.noticeAutoDetectNoChanges", {
            total: Number(result.totalDefCount || 0),
          })
        );
        state.noticeTimer = setTimeout(hideNotice, 3500);
      }
    } catch (error) {
      handleError(error);
    } finally {
      state.autoDetectingAnimations = false;
      updateAutoDetectButtonState();
    }
  }

  elements.addGroupButton.addEventListener("click", async () => {
    await promptAddGroup();
  });
  elements.expandTreeButton.addEventListener("click", expandAllTreeNodes);
  elements.collapseTreeButton.addEventListener("click", collapseAllTreeNodes);
  elements.saveTreeButton.addEventListener("click", () => {
    void treeOperation({ operation: "save" });
  });
  elements.autoDetectAnimationsButton?.addEventListener("click", () => {
    void runAutoDetectAnimations();
  });
  elements.mappingAddButton.addEventListener("click", () => {
    void showMappingDialog();
  });
  elements.mappingEditButton.addEventListener("click", () => {
    if (state.selectedMappingName) {
      void loadMappingData(state.selectedMappingName, true);
    }
  });
  elements.mappingEditorButton.addEventListener("click", openDefPairingEditor);
  elements.mappingContourButton?.addEventListener("click", openContourEditor);
  elements.mappingRefreshButton.addEventListener("click", () => {
    void loadMappings({ loadCurrent: true, force: true });
  });
  elements.mappingDeleteButton.addEventListener("click", () => {
    void deleteSelectedMapping();
  });
  elements.tree.addEventListener("contextmenu", (event) => {
    if (event.target.closest(".tree-row")) {
      return;
    }
    event.preventDefault();
    elements.treeMenu.replaceChildren();
    addMenuButton(elements.treeMenu, t("tree.menuAddGroup"), async () => {
      await promptAddGroup();
    });
    positionMenu(elements.treeMenu, event);
  });

  elements.resourceMenu.addEventListener("click", async (event) => {
    const button = event.target.closest("[data-resource-command]");
    if (!button || button.disabled) {
      return;
    }
    closeMenus();
    try {
      await runResourceCommand(button.dataset.resourceCommand, button);
    } catch (error) {
      handleError(error);
    }
  });

  for (const button of elements.previewModeButtons) {
    button.addEventListener("click", () => {
      if (button.disabled) {
        return;
      }
      void switchPreviewMode(button.dataset.previewMode);
    });
  }

  elements.framePrevious.addEventListener("click", () => {
    stopPlayback();
    void loadPreviewFrame(state.preview.frame - 1);
  });
  elements.frameNext.addEventListener("click", () => {
    stopPlayback();
    void loadPreviewFrame(state.preview.frame + 1);
  });
  elements.stopButton.addEventListener("click", () => stopPlayback(true));
  elements.playButton.addEventListener("click", () => {
    if (state.preview.playing || isPlaybackPending()) {
      stopPlayback();
      return;
    }
    startPlayback();
  });
  elements.frameNumber.addEventListener("change", () => {
    stopPlayback();
    void loadPreviewFrame(Number(elements.frameNumber.value || 1) - 1);
  });
  elements.frameInterval.addEventListener("change", () => {
    savePersistedLayout();
    if (state.preview.playing) {
      startPlayback();
    }
  });
  elements.previewZoom.addEventListener("input", () => {
    const index = Math.trunc(Number(elements.previewZoom.value));
    const zoom = PREVIEW_ZOOM_LEVELS[index] ?? 100;
    state.preview.zoomManual = true;
    setPreviewZoom(zoom);
    applyPreviewScale();
    scheduleViewStateSave();
  });
  elements.splitPosition.addEventListener("input", () => {
    setPreviewSplitPercent(elements.splitPosition.value || 50);
  });
  const submitResourceSeed = async () => {
    const id = state.preview.id;
    if (!id || state.preview.multiple) {
      return;
    }
    try {
      const parsed = parseSeedInputText(elements.resourceSeedInput.value);
      await saveResourceSeed([id], parsed);
      elements.resourceSeedInput.blur();
    } catch (error) {
      handleError(error);
    }
  };
  const submitFrameSeed = async () => {
    const id = state.preview.id;
    if (!id || state.preview.multiple || state.preview.count <= 1) {
      return;
    }
    try {
      const parsed = parseSeedInputText(elements.frameSeedInput.value);
      await saveFrameSeed(id, state.preview.frame + 1, parsed);
      elements.frameSeedInput.blur();
    } catch (error) {
      handleError(error);
    }
  };
  function parseIntInRange(rawValue, fallback, minVal, maxVal) {
    const text = String(rawValue ?? "").trim();
    if (!text) {
      return fallback;
    }
    const numeric = Number(text);
    if (!Number.isFinite(numeric)) {
      return fallback;
    }
    return Math.max(minVal, Math.min(maxVal, Math.round(numeric)));
  }

  function computeRefineAxisSpans(start, length, resolution, overlap) {
    const maxTile = Math.max(64, Math.round(resolution * 1.15));
    if (length <= maxTile) {
      return [[start, start + length]];
    }
    const effOverlap = Math.min(Math.max(0, overlap), Math.floor(maxTile / 2));
    const stride = Math.max(1, maxTile - effOverlap);
    const count = Math.max(2, Math.ceil((length - effOverlap) / stride));
    const tileLen = Math.min(
      length,
      Math.max(64, Math.ceil((length + (count - 1) * effOverlap) / count))
    );
    const step = (length - tileLen) / (count - 1);
    const spans = [];
    for (let idx = 0; idx < count; idx += 1) {
      let a = start + Math.round(idx * step);
      const b = Math.min(start + length, a + tileLen);
      a = Math.max(start, b - tileLen);
      spans.push([a, b]);
    }
    return spans;
  }

  function computeRefinePreviewTiles() {
    const srcW = state.preview.sourceWidth;
    const srcH = state.preview.sourceHeight;
    if (!srcW || !srcH) {
      return { tiles: [], cols: 0, rows: 0 };
    }
    const outScale = Math.max(2, Number(state.preview.generatedFactor || 4));
    const origW = srcW * outScale;
    const origH = srcH * outScale;
    const resolution = parseIntInRange(elements.refineResolutionInput?.value, 640, 256, 1536);
    const tiled = Boolean(elements.refineTiledInput?.checked);
    const tileOverlap = parseIntInRange(elements.refineOverlapInput?.value, 256, 0, 1024);
    const contextPadding = parseIntInRange(elements.refinePaddingInput?.value, 160, 0, 2048);

    const includePts = [];
    for (const c of state.refineEditor.contours) {
      if (c.include) {
        for (const [x, y] of c.points) {
          includePts.push([x * outScale, y * outScale]);
        }
      }
    }
    let rx0 = 0;
    let ry0 = 0;
    let rx1 = origW;
    let ry1 = origH;
    if (includePts.length > 0) {
      const minX = Math.min(...includePts.map((p) => p[0]));
      const maxX = Math.max(...includePts.map((p) => p[0]));
      const minY = Math.min(...includePts.map((p) => p[1]));
      const maxY = Math.max(...includePts.map((p) => p[1]));
      rx0 = Math.max(0, Math.floor(minX) - contextPadding);
      ry0 = Math.max(0, Math.floor(minY) - contextPadding);
      rx1 = Math.min(origW, Math.ceil(maxX) + contextPadding);
      ry1 = Math.min(origH, Math.ceil(maxY) + contextPadding);
    }
    if (!tiled) {
      return {
        tiles: [[rx0 / outScale, ry0 / outScale, rx1 / outScale, ry1 / outScale]],
        cols: 1,
        rows: 1,
      };
    }
    const xs = computeRefineAxisSpans(rx0, Math.max(1, rx1 - rx0), resolution, tileOverlap);
    const ys = computeRefineAxisSpans(ry0, Math.max(1, ry1 - ry0), resolution, tileOverlap);
    const tiles = [];
    for (const [y0, y1] of ys) {
      for (const [x0, x1] of xs) {
        tiles.push([x0 / outScale, y0 / outScale, x1 / outScale, y1 / outScale]);
      }
    }
    return { tiles, cols: xs.length, rows: ys.length };
  }

  function updateRefineContourToolbar() {
    const ed = state.refineEditor;
    if (elements.refineContourEdit) {
      elements.refineContourEdit.classList.toggle("is-editing", ed.editing);
      setButtonLabel(
        elements.refineContourEdit,
        ed.editing
          ? t("aiConfig.contourEditDone")
          : t("aiConfig.contourEdit")
      );
    }
    if (elements.refineContourModeInclude) {
      elements.refineContourModeInclude.classList.toggle("active", ed.mode === "include");
      elements.refineContourModeInclude.classList.toggle("secondary", ed.mode !== "include");
    }
    if (elements.refineContourModeExclude) {
      elements.refineContourModeExclude.classList.toggle("active", ed.mode === "exclude");
      elements.refineContourModeExclude.classList.toggle("secondary", ed.mode !== "exclude");
    }
    if (elements.refineContourVisible) {
      elements.refineContourVisible.checked = ed.visible;
    }
    if (elements.refineContourFinish) {
      elements.refineContourFinish.disabled = ed.draftPoints.length < 3;
    }
    if (elements.refineContourUndo) {
      elements.refineContourUndo.disabled = ed.draftPoints.length === 0;
    }
    if (elements.refineContourDelete) {
      elements.refineContourDelete.disabled =
        ed.selectedIndex < 0 || ed.selectedIndex >= ed.contours.length;
    }
    if (elements.refineContourClear) {
      elements.refineContourClear.disabled =
        ed.contours.length === 0 && ed.draftPoints.length === 0;
    }
    if (elements.refineContourSummary) {
      const parts = [];
      if (ed.contours.length > 0) {
        parts.push(t("aiConfig.contourSummaryRegions", { count: ed.contours.length }));
      }
      if (ed.draftPoints.length > 0) {
        parts.push(t("aiConfig.contourSummaryDraft", { count: ed.draftPoints.length }));
      }
      if (elements.refineTiledInput?.checked) {
        const preview = computeRefinePreviewTiles();
        if (preview.tiles.length > 0) {
          parts.push(t("aiConfig.contourSummaryTiles", {
            cols: preview.cols,
            rows: preview.rows,
          }));
        }
      }
      elements.refineContourSummary.textContent = parts.join(" · ");
    }
  }

  function finishRefineDraftContour() {
    const ed = state.refineEditor;
    if (ed.draftPoints.length < 3) {
      return false;
    }
    ed.contours.push({
      include: ed.mode !== "exclude",
      points: ed.draftPoints.map(([x, y]) => [x, y]),
    });
    ed.selectedIndex = ed.contours.length - 1;
    ed.draftPoints = [];
    updateRefineContourToolbar();
    renderRefineContourOverlay();
    return true;
  }

  function refinePreviewSurfaceTarget() {
    if (state.preview.multiple || directSideBySideView()) {
      return null;
    }
    const splitView = elements.previewStage.querySelector(".split-view");
    if (splitView) {
      return { host: splitView, surface: splitView, relativeToHost: true };
    }
    const canvas = directPreviewCanvas();
    if (canvas) {
      return { host: elements.previewStage, surface: canvas, relativeToHost: false };
    }
    const img = directPreviewImage();
    if (img) {
      return { host: elements.previewStage, surface: img, relativeToHost: false };
    }
    return null;
  }

  function clientPointToSource1x(svg, clientX, clientY) {
    const rect = svg.getBoundingClientRect();
    const srcW = state.preview.sourceWidth;
    const srcH = state.preview.sourceHeight;
    if (!rect.width || !rect.height || !srcW || !srcH) {
      return null;
    }
    const x = Math.max(0, Math.min(srcW, ((clientX - rect.left) / rect.width) * srcW));
    const y = Math.max(0, Math.min(srcH, ((clientY - rect.top) / rect.height) * srcH));
    return [Math.round(x * 4) / 4, Math.round(y * 4) / 4];
  }

  function renderRefineContourOverlay() {
    const existing = elements.previewStage.querySelector(".refine-contour-overlay");
    const ed = state.refineEditor;
    const srcW = state.preview.sourceWidth;
    const srcH = state.preview.sourceHeight;
    const showTiles = Boolean(elements.refineTiledInput?.checked);
    const shouldShow =
      !state.preview.multiple
      && srcW > 0
      && srcH > 0
      && (ed.editing || (ed.visible && (ed.contours.length > 0 || showTiles)));
    const target = shouldShow ? refinePreviewSurfaceTarget() : null;
    if (!target) {
      if (existing) {
        existing.remove();
      }
      return;
    }

    const SVG_NS = "http://www.w3.org/2000/svg";
    let svg = existing;
    if (!svg || svg.parentElement !== target.host) {
      if (svg) {
        svg.remove();
      }
      svg = document.createElementNS(SVG_NS, "svg");
      svg.classList.add("refine-contour-overlay");
      target.host.append(svg);

      svg.addEventListener("contextmenu", (event) => {
        if (!state.refineEditor.editing) {
          return;
        }
        event.preventDefault();
        event.stopPropagation();
        if (state.refineEditor.draftPoints.length > 0) {
          state.refineEditor.draftPoints.pop();
          updateRefineContourToolbar();
          renderRefineContourOverlay();
        }
      });

      svg.addEventListener("dblclick", (event) => {
        if (!state.refineEditor.editing) {
          return;
        }
        event.preventDefault();
        event.stopPropagation();
        finishRefineDraftContour();
      });

      svg.addEventListener("pointerdown", (event) => {
        if (!state.refineEditor.editing || event.button !== 0) {
          return;
        }
        event.stopPropagation();
        const targetEl = event.target;
        if (targetEl?.dataset?.vertexContour !== undefined) {
          const ci = Number(targetEl.dataset.vertexContour);
          const pi = Number(targetEl.dataset.vertexPoint);
          state.refineEditor.selectedIndex = ci;
          state.refineEditor.dragging = {
            contourIndex: ci,
            pointIndex: pi,
            pointerId: event.pointerId,
          };
          svg.setPointerCapture(event.pointerId);
          updateRefineContourToolbar();
          renderRefineContourOverlay();
          return;
        }
        if (targetEl?.dataset?.draftStart === "1" && state.refineEditor.draftPoints.length >= 3) {
          finishRefineDraftContour();
          return;
        }
        if (
          targetEl?.dataset?.contourIndex !== undefined
          && state.refineEditor.draftPoints.length === 0
        ) {
          const ci = Number(targetEl.dataset.contourIndex);
          if (state.refineEditor.selectedIndex !== ci) {
            state.refineEditor.selectedIndex = ci;
            updateRefineContourToolbar();
            renderRefineContourOverlay();
            return;
          }
        }
        const pt = clientPointToSource1x(svg, event.clientX, event.clientY);
        if (!pt) {
          return;
        }
        state.refineEditor.draftPoints.push(pt);
        updateRefineContourToolbar();
        renderRefineContourOverlay();
      });

      svg.addEventListener("pointermove", (event) => {
        const drag = state.refineEditor.dragging;
        if (!drag || drag.pointerId !== event.pointerId) {
          return;
        }
        event.stopPropagation();
        const pt = clientPointToSource1x(svg, event.clientX, event.clientY);
        const contour = state.refineEditor.contours[drag.contourIndex];
        if (pt && contour && contour.points[drag.pointIndex]) {
          contour.points[drag.pointIndex] = pt;
          renderRefineContourOverlay();
          updateRefineContourToolbar();
        }
      });

      const endDrag = (event) => {
        if (state.refineEditor.dragging?.pointerId === event.pointerId) {
          state.refineEditor.dragging = null;
        }
      };
      svg.addEventListener("pointerup", endDrag);
      svg.addEventListener("pointercancel", endDrag);
    }

    svg.classList.toggle("is-editing", ed.editing);
    svg.setAttribute("viewBox", `0 0 ${srcW} ${srcH}`);
    svg.setAttribute("preserveAspectRatio", "none");
    if (target.relativeToHost) {
      svg.style.left = "0px";
      svg.style.top = "0px";
      svg.style.width = "100%";
      svg.style.height = "100%";
    } else {
      svg.style.left = `${target.surface.offsetLeft}px`;
      svg.style.top = `${target.surface.offsetTop}px`;
      svg.style.width = `${target.surface.offsetWidth}px`;
      svg.style.height = `${target.surface.offsetHeight}px`;
    }

    svg.replaceChildren();
    const displayScaleX = (target.surface.offsetWidth || srcW) / srcW;
    const vertexR = Math.max(1.5, 4.5 / Math.max(0.15, displayScaleX));

    if (showTiles) {
      const { tiles } = computeRefinePreviewTiles();
      for (const [x0, y0, x1, y1] of tiles) {
        const rect = document.createElementNS(SVG_NS, "rect");
        rect.setAttribute("x", String(x0));
        rect.setAttribute("y", String(y0));
        rect.setAttribute("width", String(Math.max(0, x1 - x0)));
        rect.setAttribute("height", String(Math.max(0, y1 - y0)));
        rect.setAttribute("class", "refine-tile-preview");
        svg.append(rect);
      }
    }

    ed.contours.forEach((contour, ci) => {
      const poly = document.createElementNS(SVG_NS, "polygon");
      poly.setAttribute(
        "points",
        contour.points.map(([x, y]) => `${x},${y}`).join(" ")
      );
      poly.setAttribute(
        "class",
        `${contour.include ? "refine-contour-poly-include" : "refine-contour-poly-exclude"}${
          ci === ed.selectedIndex ? " is-selected" : ""
        }`
      );
      poly.dataset.contourIndex = String(ci);
      svg.append(poly);

      if (ed.editing) {
        contour.points.forEach(([x, y], pi) => {
          const handle = document.createElementNS(SVG_NS, "circle");
          handle.setAttribute("cx", String(x));
          handle.setAttribute("cy", String(y));
          handle.setAttribute("r", String(vertexR));
          handle.setAttribute("class", "refine-contour-vertex");
          handle.dataset.vertexContour = String(ci);
          handle.dataset.vertexPoint = String(pi);
          svg.append(handle);
        });
      }
    });

    if (ed.draftPoints.length > 0) {
      const draft = document.createElementNS(
        SVG_NS,
        ed.draftPoints.length >= 3 ? "polygon" : "polyline"
      );
      draft.setAttribute(
        "points",
        ed.draftPoints.map(([x, y]) => `${x},${y}`).join(" ")
      );
      draft.setAttribute("class", "refine-contour-draft");
      svg.append(draft);

      ed.draftPoints.forEach(([x, y], idx) => {
        const dot = document.createElementNS(SVG_NS, "circle");
        dot.setAttribute("cx", String(x));
        dot.setAttribute("cy", String(y));
        dot.setAttribute("r", String(idx === 0 ? vertexR * 1.25 : vertexR));
        dot.setAttribute(
          "class",
          `refine-contour-vertex${idx === 0 ? " is-start" : ""}`
        );
        if (idx === 0) {
          dot.dataset.draftStart = "1";
        }
        svg.append(dot);
      });
    }
  }

  const submitRefine = async () => {
    const id = state.preview.id;
    if (!id || state.preview.multiple) {
      return;
    }
    try {
      if (state.refineEditor.draftPoints.length >= 3) {
        finishRefineDraftContour();
      }
      const prompt = String(elements.refinePromptInput.value ?? "").trim();
      const frameNumber = state.preview.count > 1 ? state.preview.frame + 1 : null;
      if (!prompt) {
        await saveRefineConfig(id, frameNumber, null);
      } else {
        const parsedSeed = parseSeedInputText(elements.refineSeedInput.value);
        const model = String(elements.refineModelInput?.value || "flux2-klein-4b");
        const defaultSteps = model === "qwen-image-2.1-turbo" ? 8 : 4;
        const refinePayload = {
          prompt,
          model,
          seed: parsedSeed === null ? state.defaultRefineSeed : parsedSeed,
          resolution: parseIntInRange(elements.refineResolutionInput?.value, 640, 256, 1536),
          steps: parseIntInRange(elements.refineStepsInput?.value, defaultSteps, 1, 30),
          tiled: Boolean(elements.refineTiledInput?.checked),
          tileOverlap: parseIntInRange(elements.refineOverlapInput?.value, 256, 0, 1024),
          feather: parseIntInRange(elements.refineFeatherInput?.value, 16, 0, 256),
          contextPadding: parseIntInRange(elements.refinePaddingInput?.value, 160, 0, 2048),
          matting: Boolean(elements.refineMattingInput?.checked),
          preserveColor: Boolean(elements.refinePreserveColorInput?.checked),
          contours: cloneRefineContours(state.refineEditor.contours),
        };
        await saveRefineConfig(id, frameNumber, refinePayload);
      }
      elements.refinePromptInput.blur();
      elements.refineSeedInput.blur();
    } catch (error) {
      handleError(error);
    }
  };
  if (elements.previewAiConfigToggle) {
    elements.previewAiConfigToggle.addEventListener("click", () => {
      previewAiConfigExpanded = !previewAiConfigExpanded;
      syncPreviewAiConfigCollapse();
      requestAnimationFrame(() => {
        updateAutoPreviewZoom();
        applyPreviewScale();
      });
    });
  }
  elements.resourceSeedSave.addEventListener("click", () => {
    void submitResourceSeed();
  });
  elements.resourceSeedClear.addEventListener("click", () => {
    const id = state.preview.id;
    if (!id || state.preview.multiple) {
      return;
    }
    void saveResourceSeed([id], null).catch(handleError);
  });
  elements.resourceSeedInput.addEventListener("keydown", (event) => {
    if (event.key === "Enter") {
      event.preventDefault();
      void submitResourceSeed();
    }
  });
  elements.frameSeedSave.addEventListener("click", () => {
    void submitFrameSeed();
  });
  elements.frameSeedClear.addEventListener("click", () => {
    const id = state.preview.id;
    if (!id || state.preview.multiple || state.preview.count <= 1) {
      return;
    }
    void saveFrameSeed(id, state.preview.frame + 1, null).catch(handleError);
  });
  elements.frameSeedInput.addEventListener("keydown", (event) => {
    if (event.key === "Enter") {
      event.preventDefault();
      void submitFrameSeed();
    }
  });
  if (elements.refineSave) {
    elements.refineSave.addEventListener("click", () => {
      void submitRefine();
    });
  }
  if (elements.refineClear) {
    elements.refineClear.addEventListener("click", () => {
      const id = state.preview.id;
      if (!id || state.preview.multiple) {
        return;
      }
      const frameNumber = state.preview.count > 1 ? state.preview.frame + 1 : null;
      state.refineEditor.contours = [];
      state.refineEditor.draftPoints = [];
      state.refineEditor.selectedIndex = -1;
      state.refineEditor.editing = false;
      updateRefineContourToolbar();
      renderRefineContourOverlay();
      void saveRefineConfig(id, frameNumber, null).catch(handleError);
    });
  }
  for (const input of [
    elements.refineResolutionInput,
    elements.refineTiledInput,
    elements.refineOverlapInput,
    elements.refineFeatherInput,
    elements.refinePaddingInput,
  ]) {
    if (input) {
      input.addEventListener("input", () => {
        updateRefineContourToolbar();
        renderRefineContourOverlay();
      });
      input.addEventListener("change", () => {
        updateRefineContourToolbar();
        renderRefineContourOverlay();
      });
    }
  }
  if (elements.refineContourEdit) {
    elements.refineContourEdit.addEventListener("click", () => {
      const next = !state.refineEditor.editing;
      if (!next && state.refineEditor.draftPoints.length >= 3) {
        finishRefineDraftContour();
      }
      state.refineEditor.editing = next;
      if (next) {
        state.refineEditor.visible = true;
        if (directSideBySideView()) {
          void switchPreviewMode(state.preview.generatedAvailable ? "ai" : "original");
        }
      }
      updateRefineContourToolbar();
      renderRefineContourOverlay();
    });
  }
  if (elements.refineContourModeInclude) {
    elements.refineContourModeInclude.addEventListener("click", () => {
      state.refineEditor.mode = "include";
      updateRefineContourToolbar();
    });
  }
  if (elements.refineContourModeExclude) {
    elements.refineContourModeExclude.addEventListener("click", () => {
      state.refineEditor.mode = "exclude";
      updateRefineContourToolbar();
    });
  }
  if (elements.refineContourVisible) {
    elements.refineContourVisible.addEventListener("change", () => {
      state.refineEditor.visible = elements.refineContourVisible.checked;
      renderRefineContourOverlay();
    });
  }
  if (elements.refineContourFinish) {
    elements.refineContourFinish.addEventListener("click", () => {
      finishRefineDraftContour();
    });
  }
  if (elements.refineContourUndo) {
    elements.refineContourUndo.addEventListener("click", () => {
      if (state.refineEditor.draftPoints.length > 0) {
        state.refineEditor.draftPoints.pop();
        updateRefineContourToolbar();
        renderRefineContourOverlay();
      }
    });
  }
  if (elements.refineContourDelete) {
    elements.refineContourDelete.addEventListener("click", () => {
      const idx = state.refineEditor.selectedIndex;
      if (idx >= 0 && idx < state.refineEditor.contours.length) {
        state.refineEditor.contours.splice(idx, 1);
        state.refineEditor.selectedIndex = -1;
        updateRefineContourToolbar();
        renderRefineContourOverlay();
      }
    });
  }
  if (elements.refineContourClear) {
    elements.refineContourClear.addEventListener("click", () => {
      state.refineEditor.contours = [];
      state.refineEditor.draftPoints = [];
      state.refineEditor.selectedIndex = -1;
      updateRefineContourToolbar();
      renderRefineContourOverlay();
    });
  }
  document.addEventListener("keydown", (event) => {
    if (window.VcmiShellTabs?.isDynamicActive?.()) {
      return;
    }
    if (!state.refineEditor.editing) {
      return;
    }
    const tag = event.target?.tagName;
    if (tag === "INPUT" || tag === "TEXTAREA" || tag === "SELECT") {
      return;
    }
    if (event.key === "Enter" && state.refineEditor.draftPoints.length >= 3) {
      event.preventDefault();
      finishRefineDraftContour();
    } else if (event.key === "Backspace" && state.refineEditor.draftPoints.length > 0) {
      event.preventDefault();
      state.refineEditor.draftPoints.pop();
      updateRefineContourToolbar();
      renderRefineContourOverlay();
    } else if (event.key === "Escape") {
      event.preventDefault();
      if (state.refineEditor.draftPoints.length > 0) {
        state.refineEditor.draftPoints = [];
      } else {
        state.refineEditor.editing = false;
      }
      updateRefineContourToolbar();
      renderRefineContourOverlay();
    } else if (
      event.key === "Delete"
      && state.refineEditor.selectedIndex >= 0
      && state.refineEditor.selectedIndex < state.refineEditor.contours.length
    ) {
      event.preventDefault();
      state.refineEditor.contours.splice(state.refineEditor.selectedIndex, 1);
      state.refineEditor.selectedIndex = -1;
      updateRefineContourToolbar();
      renderRefineContourOverlay();
    }
  });
  if (elements.refineModelInput) {
    elements.refineModelInput.addEventListener("change", () => {
      if (elements.refineStepsInput) {
        elements.refineStepsInput.placeholder =
          elements.refineModelInput.value === "qwen-image-2.1-turbo" ? "8" : "4";
      }
    });
  }
  if (elements.refinePromptInput) {
    elements.refinePromptInput.addEventListener("keydown", (event) => {
      if (event.key === "Enter") {
        event.preventDefault();
        void submitRefine();
      }
    });
  }
  if (elements.refineSeedInput) {
    elements.refineSeedInput.addEventListener("keydown", (event) => {
      if (event.key === "Enter") {
        event.preventDefault();
        void submitRefine();
      }
    });
  }
  elements.previewStage.addEventListener("wheel", (event) => {
    if (
      state.preview.multiple
      || !event.ctrlKey
      || !elements.previewStage.querySelector("canvas, img")
    ) {
      return;
    }
    event.preventDefault();
    const currentIndex = PREVIEW_ZOOM_LEVELS.indexOf(
      normalizePreviewZoom(state.preview.zoom)
    );
    const baseIndex = currentIndex >= 0 ? currentIndex : 1;
    const nextIndex = Math.min(
      PREVIEW_ZOOM_LEVELS.length - 1,
      Math.max(0, baseIndex + (event.deltaY < 0 ? 1 : -1))
    );
    state.preview.zoomManual = true;
    setPreviewZoom(PREVIEW_ZOOM_LEVELS[nextIndex]);
    applyPreviewScale();
    scheduleViewStateSave();
  }, { passive: false });
  elements.previewStage.addEventListener("dblclick", (event) => {
    if (
      event.target.closest(".split-divider")
      || event.target.closest(".multi-preview-card")
    ) {
      return;
    }
    const sideBySide = directSideBySideView();
    let popupDataUrl = "";
    let popupAlt = "Resource preview";
    if (sideBySide) {
      const canvases = sideBySide.querySelectorAll("canvas");
      if (canvases.length >= 2) {
        const leftCanvas = canvases[0];
        const rightCanvas = canvases[1];
        const composite = document.createElement("canvas");
        composite.width = leftCanvas.width + 2 + rightCanvas.width;
        composite.height = Math.max(leftCanvas.height, rightCanvas.height);
        const context = composite.getContext("2d");
        if (context) {
          context.drawImage(leftCanvas, 0, 0);
          context.fillStyle = "rgb(110, 120, 130)";
          context.fillRect(leftCanvas.width, 0, 2, composite.height);
          context.drawImage(rightCanvas, leftCanvas.width + 2, 0);
          popupDataUrl = composite.toDataURL("image/png");
        }
      }
    } else {
      const surface = directPreviewCanvas()
        || directPreviewImage()
        || elements.previewStage.querySelector(".split-view canvas, .split-view img");
      if (!surface) {
        return;
      }
      popupDataUrl = surface instanceof HTMLCanvasElement
        ? surface.toDataURL("image/png")
        : surface.src;
      popupAlt = surface instanceof HTMLCanvasElement
        ? "Resource preview"
        : surface.alt;
    }
    if (!popupDataUrl) {
      return;
    }
    const previewWindow = window.open("", "_blank");
    if (!previewWindow) {
      return;
    }
    previewWindow.document.title =
      elements.previewName.textContent || t("preview.popoutTitle");
    const style = previewWindow.document.createElement("style");
    style.textContent =
      "html,body{margin:0;height:100%;background:#20262d}body{display:flex;overflow:auto}img{display:block;flex:none;margin:auto;max-width:none;image-rendering:auto;outline:1px solid rgba(255,255,255,0.35)}";
    previewWindow.document.head.append(style);
    const popupImage = previewWindow.document.createElement("img");
    popupImage.src = popupDataUrl;
    popupImage.alt = popupAlt;
    previewWindow.document.body.append(popupImage);
  });
  elements.previewStage.addEventListener("scroll", () => {
    if (state.preview.multiple || directSideBySideView()) {
      return;
    }
    const stage = elements.previewStage;
    const maxLeft = Math.max(0, stage.scrollWidth - stage.clientWidth);
    const maxTop = Math.max(0, stage.scrollHeight - stage.clientHeight);
    if (
      lastProgrammaticPreviewScrollLeft >= 0
      && stage.scrollLeft === lastProgrammaticPreviewScrollLeft
    ) {
      lastProgrammaticPreviewScrollLeft = -1;
    } else {
      lastProgrammaticPreviewScrollLeft = -1;
      if (maxLeft > 0) {
        state.preview.panX = clamp01(stage.scrollLeft / maxLeft);
      }
    }
    if (
      lastProgrammaticPreviewScrollTop >= 0
      && stage.scrollTop === lastProgrammaticPreviewScrollTop
    ) {
      lastProgrammaticPreviewScrollTop = -1;
    } else {
      lastProgrammaticPreviewScrollTop = -1;
      if (maxTop > 0) {
        state.preview.panY = clamp01(stage.scrollTop / maxTop);
      }
    }
    scheduleViewStateSave();
  });
  let previewDrag = null;
  elements.previewStage.addEventListener("pointerdown", (event) => {
    if (
      state.preview.multiple
      || event.button !== 0
      || event.target.closest(".side-by-side-view")
      || !event.target.closest("canvas, img, .split-view")
      || event.target.closest(".multi-preview-card")
    ) {
      return;
    }
    previewDrag = {
      x: event.clientX,
      y: event.clientY,
      left: elements.previewStage.scrollLeft,
      top: elements.previewStage.scrollTop,
    };
    elements.previewStage.classList.add("dragging");
    elements.previewStage.setPointerCapture(event.pointerId);
  });
  elements.previewStage.addEventListener("pointermove", (event) => {
    if (!previewDrag) {
      return;
    }
    elements.previewStage.scrollLeft = previewDrag.left - (event.clientX - previewDrag.x);
    elements.previewStage.scrollTop = previewDrag.top - (event.clientY - previewDrag.y);
  });
  const finishPreviewDrag = (event) => {
    if (!previewDrag) {
      return;
    }
    previewDrag = null;
    elements.previewStage.classList.remove("dragging");
    if (elements.previewStage.hasPointerCapture(event.pointerId)) {
      elements.previewStage.releasePointerCapture(event.pointerId);
    }
  };
  elements.previewStage.addEventListener("pointerup", finishPreviewDrag);
  elements.previewStage.addEventListener("pointercancel", finishPreviewDrag);

  for (const resizer of elements.columnResizers) {
    resizer.addEventListener("pointerdown", beginColumnResize);
    resizer.addEventListener("pointermove", moveColumnResize);
    resizer.addEventListener("pointerup", finishColumnResize);
    resizer.addEventListener("pointercancel", finishColumnResize);
    resizer.addEventListener("keydown", (event) => {
      if (event.key !== "ArrowLeft" && event.key !== "ArrowRight") {
        return;
      }
      event.preventDefault();
      const treePanel = elements.workspace.querySelector(".tree-panel");
      const previewPanel = elements.workspace.querySelector(".preview-panel");
      const delta = event.key === "ArrowRight" ? 20 : -20;
      const treeWidth = treePanel.getBoundingClientRect().width
        + (resizer.dataset.resizer === "tree" ? delta : 0);
      const previewWidth = previewPanel.getBoundingClientRect().width
        - (resizer.dataset.resizer === "preview" ? delta : 0);
      setColumnWidths(treeWidth, previewWidth);
      scheduleLayoutSave();
    });
  }

  for (const resizer of elements.mappingPanelResizers) {
    resizer.addEventListener("pointerdown", beginMappingPanelResize);
    resizer.addEventListener("pointermove", moveMappingPanelResize);
    resizer.addEventListener("pointerup", finishMappingPanelResize);
    resizer.addEventListener("pointercancel", finishMappingPanelResize);
    resizer.addEventListener("keydown", (event) => {
      if (event.key !== "ArrowLeft" && event.key !== "ArrowRight") {
        return;
      }
      event.preventDefault();
      const leftPanel = elements.mappingWorkspace.querySelector(
        ".mapping-config-panel"
      );
      const rightPanel = elements.mappingWorkspace.querySelector(
        ".mapping-preview-panel"
      );
      const delta = event.key === "ArrowRight" ? 20 : -20;
      const leftWidth = leftPanel.getBoundingClientRect().width
        + (resizer.dataset.mappingPanelResizer === "left" ? delta : 0);
      const rightWidth = rightPanel.getBoundingClientRect().width
        - (resizer.dataset.mappingPanelResizer === "right" ? delta : 0);
      setMappingPanelWidths(leftWidth, rightWidth);
      scheduleLayoutSave();
    });
  }

  elements.fileList.addEventListener("keydown", (event) => {
    const key = event.key;
    const ctrl = event.ctrlKey || event.metaKey;
    if (ctrl && key.toLowerCase() === "a") {
      event.preventDefault();
      selectAllVisibleRows();
      return;
    }
    if (
      key === " "
      && !(event.target instanceof Element && event.target.closest("input"))
    ) {
      if (!state.currentId) {
        return;
      }
      event.preventDefault();
      selectResourceRow(state.currentId, { toggle: true });
      return;
    }
    const navigationKeys = new Set([
      "ArrowUp",
      "ArrowDown",
      "Home",
      "End",
      "PageUp",
      "PageDown",
    ]);
    if (!navigationKeys.has(key)) {
      return;
    }
    event.preventDefault();
    const resources = filteredResources();
    if (!resources.length) {
      return;
    }
    let index = resources.findIndex(
      (resource) => resource.id === state.currentId
    );
    if (index < 0) {
      index = 0;
    }
    const pageSize = Math.max(
      1,
      Math.floor(elements.fileList.clientHeight / 34)
    );
    let nextIndex = index;
    if (key === "ArrowUp") {
      nextIndex = Math.max(0, index - 1);
    } else if (key === "ArrowDown") {
      nextIndex = Math.min(resources.length - 1, index + 1);
    } else if (key === "Home") {
      nextIndex = 0;
    } else if (key === "End") {
      nextIndex = resources.length - 1;
    } else if (key === "PageUp") {
      nextIndex = Math.max(0, index - pageSize);
    } else if (key === "PageDown") {
      nextIndex = Math.min(resources.length - 1, index + pageSize);
    }
    const targetId = resources[nextIndex].id;
    if (targetId === state.currentId) {
      return;
    }
    if (event.shiftKey) {
      selectResourceRow(targetId, { range: true });
    } else if (ctrl) {
      state.currentId = targetId;
      syncTreeToResource(targetId);
      renderFiles();
      scrollResourceRowIntoView(targetId);
      showRowSelectionPreview();
      scheduleViewStateSave();
    } else {
      selectResourceRow(targetId);
    }
  });

  document.addEventListener("click", (event) => {
    if (!event.target.closest(".context-menu")) {
      closeMenus();
    }
  });
  document.addEventListener("keydown", (event) => {
    if (event.key === "Escape") {
      closeMenus();
    }
    if (window.VcmiShellTabs?.isDynamicActive?.()) {
      return;
    }
    if ((event.ctrlKey || event.metaKey) && event.key.toLowerCase() === "f") {
      if (animationChangesPanel?.isOpen()) {
        return;
      }
      event.preventDefault();
      const input = state.activeTab === "mapping"
        ? elements.mappingSearch
        : elements.search;
      input.focus();
      input.select();
    }
  });
  function handleIncomingJumpTarget(target) {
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
    if (state.resources.size > 0 && !state.reloading) {
      pendingJumpTarget = null;
      jumpToResourceTarget(target);
    }
  }

  window.addEventListener("message", (event) => {
    if (event.origin !== location.origin) {
      return;
    }
    const message = event.data;
    if (
      message
      && typeof message === "object"
      && message.type === "vcmi-highres-main-jump"
      && message.target
    ) {
      handleIncomingJumpTarget(message.target);
    }
  });

  window.addEventListener("hashchange", () => {
    const jumpTarget = parseJumpTargetFromHash(location.hash);
    if (jumpTarget) {
      clearJumpHashFromLocation();
      handleIncomingJumpTarget(jumpTarget);
      return;
    }
    if (location.hash === "#mapping" && state.activeTab !== "mapping") {
      activateTab("mapping", false);
    }
  });
  window.addEventListener("blur", closeMenus);
  window.addEventListener("resize", () => {
    closeMenus();
    syncFileTableScrollbar();
    syncTreeTableScrollbar();
    syncMappingTableScrollbar();
    applySavedLayoutForTab(state.activeTab);
  });
  for (const scroller of [
    elements.tree,
    elements.fileList,
    elements.mappingList,
    elements.mappingFrameList,
  ]) {
    scroller?.addEventListener("scroll", scheduleViewStateSave, { passive: true });
  }
  const flushPersistedState = () => {
    savePersistedLayout();
    savePersistedViewState();
  };
  window.addEventListener("pagehide", flushPersistedState);
  window.addEventListener("beforeunload", flushPersistedState);
  window.addEventListener("scroll", closeMenus, true);
  window.addEventListener("focus", () => {
    void loadMappings();
    if (state.generation.running) {
      void refreshGenerationState();
    }
  });
  document.addEventListener("visibilitychange", () => {
    if (document.visibilityState === "visible") {
      void loadMappings();
      if (state.generation.running) {
        void refreshGenerationState();
      }
    }
  });

  loadPersistedLayout();
  loadPersistedViewState();
  setPreviewZoom(state.preview.zoom || 100);
  updateSplitPosition();
  if (typeof ResizeObserver === "function") {
    const previewStageObserver = new ResizeObserver(() => {
      if (
        !state.preview.multiple
        && state.preview.width > 0
        && state.preview.height > 0
      ) {
        if (!state.preview.zoomManual) {
          updateAutoPreviewZoom();
        }
        applyPreviewScale();
      }
    });
    previewStageObserver.observe(elements.previewStage);
  }
  setFileColumnWeights();
  setTreeColumnWeights();
  setMappingColumnWeights();
  window.VcmiShellTabs?.init({
    getMod: () => state.mod || "data",
    getConfig: () => state.config || "Real-ESRGAN",
    onActivateFixed: (tabName) => {
      activateTab(tabName, true);
    },
    onDeactivateFixed: (tabName) => {
      if (tabName === "resources") {
        pausePlaybackTimer();
      }
    },
    onJumpToResource: (target) => {
      handleIncomingJumpTarget(target);
    },
    onMappingDataChanged: () => {
      mappingTabNeedsRefresh = true;
      if (!window.VcmiShellTabs?.isDynamicActive?.() && state.activeTab === "mapping") {
        mappingTabNeedsRefresh = false;
        void loadMappings({ loadCurrent: true, force: true });
      }
    },
    onNotify: (message) => {
      showTemporaryNotice(message);
    },
  });
  function updateSourceLabel() {
    if (!elements.sourceLabel) {
      return;
    }
    if (!state.data) {
      elements.sourceLabel.textContent = t("app.loadingSource");
      return;
    }
    elements.sourceLabel.textContent = t("app.sourceLabel", {
      source: state.data.source || t("app.defaultSource"),
      config: state.config,
      mod: state.mod,
    });
  }

  function refreshLocalizedUi() {
    updateSourceLabel();
    if (state.tree) {
      renderTree();
      renderFiles();
    }
    updateSelectionSummary();
    applyGenerationState(state.generation);
    updateAutoDetectButtonState();
    updatePlayButton();
    updatePreviewSeedBar();
    updateRefineContourToolbar();
    if (state.preview.multiple) {
      const count = state.preview.multiCount || state.selectedRowIds.size;
      elements.previewName.textContent = t("preview.multiSelectedName", { count });
      elements.previewPath.textContent = t("preview.multiSelectedPath", { count });
      elements.previewDetail.textContent = t("preview.multiSelectedDetail");
    } else if (state.preview.detail) {
      elements.previewDetail.textContent = formatPreviewDetailLine(state.preview.detail);
    } else if (!state.preview.id) {
      elements.previewName.textContent = t("preview.noneSelected");
      const empty = elements.previewStage?.querySelector(".empty-state");
      if (empty) {
        empty.textContent = t("preview.empty");
      }
    }
    const splitDivider = elements.previewStage?.querySelector(".split-divider");
    if (splitDivider) {
      splitDivider.setAttribute("aria-label", t("preview.splitDividerAria"));
      splitDivider.title = t("preview.splitDividerTitle");
    }
    renderMappings();
    renderMappingFrames();
    void renderMappingPreview();
  }

  window.VcmiHighresI18n?.onChange?.(() => {
    refreshLocalizedUi();
  });

  activateTab(state.activeTab, false);
  (async () => {
    try {
      await window.VcmiHighresI18n?.ready;
    } catch {
      // Fall back to default keys if locale preload fails.
    }
    if (state.activeTab !== "mapping") {
      void loadMappings();
    }
    void load();
    syncGenerationPolling();
  })();
})();
