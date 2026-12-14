(() => {
  "use strict";

  const state = {
    mod: new URLSearchParams(location.search).get("mod") || "",
    data: null,
    tree: null,
    treeSearch: "",
    resources: new Map(),
    nodes: new Map(),
    parents: new Map(),
    expanded: new Set(),
    selectedNodeId: "",
    selectedIds: new Set(),
    mappings: [],
    selectedMappingName: "",
    activeTab: location.hash === "#mapping" ? "mapping" : "resources",
    mappingData: null,
    mappingLoading: false,
    mappingLoadedName: "",
    mappingLoadRevision: 0,
    mappingSearch: "",
    selectedPairKey: "",
    mappingPreviewMode: "original",
    mappingPreviewZoom: 100,
    mappingPreviewFit: null,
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
    fileColumns: {
      weights: {
        name: 1.3,
        path: 1.8,
        type: 0.65,
        mapping: 1.7,
        state: 0.75,
      },
      activeResizer: "",
      startX: 0,
      startWidths: {},
    },
    treeColumns: {
      weights: {
        name: 3.2,
        scheme: 1.05,
        files: 0.75,
        total: 1.05,
      },
      activeResizer: "",
      startX: 0,
      startWidths: {},
    },
    currentId: "",
    selectionTimer: null,
    noticeTimer: null,
    previewRequest: 0,
    previewCache: new Map(),
    preview: {
      id: "",
      frame: 0,
      count: 1,
      mode: "original",
      generatedAvailable: false,
      generatedFactor: 2,
      playing: false,
      timer: null,
      zoom: 100,
      splitPercent: 50,
      width: 0,
      height: 0,
    },
    resourceMenuId: "",
    reloading: false,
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
    mappingPreviewModes: document.querySelector("#mapping-preview-modes"),
    mappingPreviewModeButtons: [
      ...document.querySelectorAll("[data-mapping-preview-mode]"),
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
    selectionSummary: document.querySelector("#selection-summary"),
    splitControl: document.querySelector("#split-control"),
    splitPosition: document.querySelector("#split-position"),
    splitValue: document.querySelector("#split-value"),
    resourceMenu: document.querySelector("#resource-menu"),
    treeMenu: document.querySelector("#tree-menu"),
  };

  const dialogs = window.AihdDialogs;

  function isDataSource() {
    return state.mod === "data";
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
      button.textContent = "Reload GUI";
      button.addEventListener("click", () => {
        const url = new URL(location.href);
        url.searchParams.set("mod", reloadMod);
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

  async function send(action, payload = {}) {
    return request("api/request", {
      method: "POST",
      body: JSON.stringify({
        action,
        mod: state.mod,
        payload,
      }),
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
    elements.generateButton.disabled =
      state.generation.running || !state.generation.canGenerate;
    elements.generateButton.textContent = state.generation.running
      ? "Generating..."
      : "Generate";
    elements.generateButton.title = state.generation.running
      ? `${state.generation.progress}% ${state.generation.status}`.trim()
      : state.generation.canGenerate
        ? `Generate ${state.generation.selectedCount} selected resources`
        : "Select categories with ungenerated resources";
  }

  async function refreshGenerationState() {
    if (state.generation.polling) {
      return;
    }
    state.generation.polling = true;
    const wasRunning = state.generation.running;
    try {
      const result = await send("generation-status");
      applyGenerationState(result.generation);
      state.generation.pollErrorShown = false;
      if (wasRunning && !state.generation.running) {
        await load(true);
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

  function startGenerationPolling() {
    clearInterval(state.generation.timer);
    state.generation.timer = setInterval(() => {
      if (
        document.visibilityState === "visible"
        && state.activeTab === "resources"
      ) {
        void refreshGenerationState();
      }
    }, 2000);
    void refreshGenerationState();
  }

  function setColumnWidths(treeWidth, previewWidth) {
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
  }

  function setMappingPanelWidths(leftWidth, rightWidth) {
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
  }

  function defPairingApiUrl(path, params = {}) {
    const url = new URL(path, location.origin);
    url.searchParams.set("mod", state.mod || "data");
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

  function activateTab(name, updateLocation = true) {
    const tab = name === "mapping" ? "mapping" : "resources";
    state.activeTab = tab;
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
      void loadMappings({ loadCurrent: true });
    }
  }

  function renderMappings() {
    elements.mappingList.replaceChildren();
    elements.mappingCount.textContent = `${state.mappings.length}`;
    if (!state.mappings.length) {
      const empty = document.createElement("div");
      empty.className = "empty-state";
      empty.textContent = "No mappings.";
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
        meta.textContent = `${Number(mapping.pairCount || 0)} pairs`;
        row.append(meta);
        row.addEventListener("click", () => {
          state.selectedMappingName = mapping.name;
          renderMappings();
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
    elements.mappingDeleteButton.disabled = !hasSelection;
  }

  function openDefPairingEditor() {
    if (!state.selectedMappingName) {
      return;
    }
    const url = new URL("/mapping/def-pairing/", location.origin);
    url.searchParams.set("mapping", state.selectedMappingName);
    url.searchParams.set("mod", state.mod || "data");
    const pair = selectedMappingPair();
    if (pair) {
      url.hash = new URLSearchParams({
        pair: `${pair.leftId}:${pair.leftFrameIndex}`,
      }).toString();
    }
    const editor = window.open(url.href, "_blank");
    if (!editor) {
      location.assign(url.href);
      return;
    }
    editor.opener = null;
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
      renderMappings();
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
      title: "New mapping",
      label: "Name",
      confirmText: "Create and edit",
      busyText: "Creating...",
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
    await loadMappings();
    state.selectedMappingName = result.mapping?.name || name;
    renderMappings();
    activateTab("mapping");
    await loadMappingData(state.selectedMappingName, true);
    showTemporaryNotice(`Created mapping ${state.selectedMappingName}`);
  }

  async function deleteSelectedMapping() {
    const mapping = state.mappings.find(
      (value) => value.name === state.selectedMappingName
    );
    if (!mapping) {
      return;
    }
    await dialogs.confirm({
      title: "Delete mapping",
      message:
        "This removes MAPPING.JSON and any mask files in its mapping folder.",
      summaryLabel: "Mapping",
      summary: mapping.name,
      confirmText: "Delete",
      busyText: "Deleting...",
      danger: true,
      onConfirm: async () => {
        await request(
          defPairingApiUrl("/mapping/def-pairing/api/delete-mapping"),
          {
            method: "POST",
            body: JSON.stringify({ name: mapping.name }),
          }
        );
        state.selectedMappingName = "";
        state.mappingData = null;
        state.mappingLoadedName = "";
        state.selectedPairKey = "";
        renderMappingFrames();
        renderMappingPreview();
        await loadMappings({ loadCurrent: true });
        showTemporaryNotice(`Deleted mapping ${mapping.name}`);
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

  function mappingPairKey(pair) {
    return [
      pair.leftId,
      pair.leftFrameIndex,
      pair.rightId,
      pair.rightFrameIndex,
    ].join(":");
  }

  function selectedMappingPair() {
    return (state.mappingData?.pairs || []).find(
      (pair) => mappingPairKey(pair) === state.selectedPairKey
    ) || null;
  }

  function mappingModeLabel(pair) {
    const mode = String(pair?.cutoutMode || "none").toLowerCase();
    if (mode === "manual") {
      return "Manual mask";
    }
    if (mode === "auto") {
      return "Auto cutout";
    }
    if (pair?.process?.fit) {
      return String(pair.process.fit).replaceAll("_", " ");
    }
    return "No cutout";
  }

  function mappingAtlasStyle(side, item, frameIndex) {
    if (!item) {
      return {};
    }
    const tile = 24;
    const columns = 16;
    const atlasUrl = imageApiUrl(item, null, {
      variant: "atlas",
      tile,
      columns,
    });
    return {
      backgroundImage: atlasUrl ? `url("${atlasUrl}")` : "none",
      backgroundPosition:
        `-${(Number(frameIndex) % columns) * tile}px `
        + `-${Math.floor(Number(frameIndex) / columns) * tile}px`,
    };
  }

  function filteredMappingPairs() {
    const query = state.mappingSearch.trim().toLowerCase();
    const leftOrder = new Map(
      (state.mappingData?.leftItems || []).map((item, index) => [
        Number(item.id),
        index,
      ])
    );
    const rightOrder = new Map(
      (state.mappingData?.rightItems || []).map((item, index) => [
        Number(item.id),
        index,
      ])
    );
    const pairs = [...(state.mappingData?.pairs || [])].sort((left, right) => {
      return (leftOrder.get(Number(left.leftId)) ?? Number.MAX_SAFE_INTEGER)
        - (leftOrder.get(Number(right.leftId)) ?? Number.MAX_SAFE_INTEGER)
        || Number(left.leftFrameIndex) - Number(right.leftFrameIndex)
        || (rightOrder.get(Number(left.rightId)) ?? Number.MAX_SAFE_INTEGER)
        - (rightOrder.get(Number(right.rightId)) ?? Number.MAX_SAFE_INTEGER)
        || Number(left.rightFrameIndex) - Number(right.rightFrameIndex);
    });
    if (!query) {
      return pairs;
    }
    return pairs.filter((pair) => {
      const left = mappingItem("left", pair.leftId);
      const right = mappingItem("right", pair.rightId);
      return [
        left?.name,
        right?.name,
        mappingFrameLabel(left, pair.leftFrameIndex),
        mappingFrameLabel(right, pair.rightFrameIndex),
        mappingModeLabel(pair),
      ].some((value) => String(value || "").toLowerCase().includes(query));
    });
  }

  function mappingPairGroup(pair) {
    const left = mappingItem("left", pair.leftId);
    const right = mappingItem("right", pair.rightId);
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
      const right = mappingItem("right", pair.rightId);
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

  function createMappingFrameRow(pair, { image = false } = {}) {
    const left = mappingItem("left", pair.leftId);
    const right = mappingItem("right", pair.rightId);
    const row = document.createElement("button");
    row.type = "button";
    row.className = "mapping-frame-row";
    row.classList.toggle("image-pair", image);
    row.classList.toggle(
      "active",
      mappingPairKey(pair) === state.selectedPairKey
    );
    if (image) {
      row.append(
        mappingTableCell(left?.name || "", "path-frame-span target-path"),
        mappingThumbnailCell("left", left, pair.leftFrameIndex, "target-pic"),
        mappingTableCell(right?.name || "", "path-frame-span source-path"),
        mappingThumbnailCell("right", right, pair.rightFrameIndex, "source-pic")
      );
    } else {
      row.append(
        mappingTableCell("", "target-path"),
        mappingTableCell(
          mappingFrameLabel(left, pair.leftFrameIndex),
          "target-frame"
        ),
        mappingThumbnailCell("left", left, pair.leftFrameIndex, "target-pic"),
        mappingTableCell("", "source-path"),
        mappingTableCell(
          mappingFrameLabel(right, pair.rightFrameIndex),
          "source-frame"
        ),
        mappingThumbnailCell("right", right, pair.rightFrameIndex, "source-pic")
      );
    }
    row.append(
      mappingTableCell(mappingModeLabel(pair), "mode mapping-mode-cell")
    );
    row.addEventListener("click", () => {
      selectMappingPair(pair, { focus: true });
    });
    return row;
  }

  function mappingThumbnailCell(side, item, frameIndex, className) {
    const cell = mappingTableCell("", `${className} mapping-pic-cell`);
    const thumbnail = document.createElement("span");
    thumbnail.className = "mapping-atlas-thumb";
    thumbnail.setAttribute("aria-hidden", "true");
    Object.assign(thumbnail.style, mappingAtlasStyle(side, item, frameIndex));
    cell.append(thumbnail);
    return cell;
  }

  function focusSelectedMappingFrame() {
    requestAnimationFrame(() => {
      const active = elements.mappingFrameList.querySelector(
        ".mapping-frame-row.active"
      );
      if (!active) {
        return;
      }
      active.focus({ preventScroll: true });
      active.scrollIntoView({ block: "nearest" });
    });
  }

  function selectMappingPair(pair, { focus = false } = {}) {
    if (!pair) {
      return;
    }
    state.selectedPairKey = mappingPairKey(pair);
    renderMappingFrames();
    renderMappingPreview();
    if (focus) {
      focusSelectedMappingFrame();
    }
  }

  function renderMappingFrames() {
    elements.mappingFrameList.replaceChildren();
    const mappingName = state.mappingData?.mappingName
      || state.mappingLoadedName
      || state.selectedMappingName;
    elements.mappingFramesTitle.textContent = mappingName || "Mapping images";
    if (state.mappingLoading) {
      elements.mappingPairCount.textContent = "Loading";
      const loading = document.createElement("div");
      loading.className = "empty-state";
      loading.textContent = "Loading mapped frames...";
      elements.mappingFrameList.append(loading);
      return;
    }
    if (!state.mappingData) {
      elements.mappingPairCount.textContent = "";
      const empty = document.createElement("div");
      empty.className = "empty-state";
      empty.textContent = state.selectedMappingName
        ? "Select Load to open this mapping."
        : "No mapping selected.";
      elements.mappingFrameList.append(empty);
      return;
    }
    const pairs = filteredMappingPairs();
    elements.mappingPairCount.textContent =
      `${pairs.length} / ${state.mappingData.pairs?.length || 0} frames`;
    if (!pairs.length) {
      const empty = document.createElement("div");
      empty.className = "empty-state";
      empty.textContent = state.mappingSearch
        ? "No mapped frame matches the search."
        : "This mapping has no frame pairs.";
      elements.mappingFrameList.append(empty);
      return;
    }
    for (const group of groupedMappingPairs(pairs)) {
      if (group.kind === "def") {
        const heading = document.createElement("div");
        heading.className = "mapping-frame-group def";
        const sourceLabel = group.sourceNames.length === 1
          ? group.sourceNames[0]
          : `${group.sourceNames.length} source files`;
        const sourceCell = mappingTableCell(
          sourceLabel,
          "path-span source-path mapping-group-path"
        );
        sourceCell.title = group.sourceNames.join(", ");
        heading.append(
          mappingTableCell(
            group.targetPath,
            "path-span target-path mapping-group-path"
          ),
          sourceCell,
          mappingTableCell(
            `${group.pairs.length} `
            + `${group.pairs.length === 1 ? "frame" : "frames"}`,
            "mapping-group-count"
          )
        );
        elements.mappingFrameList.append(heading);
      }

      for (const pair of group.pairs) {
        elements.mappingFrameList.append(
          createMappingFrameRow(pair, { image: group.kind === "images" })
        );
      }
    }
    requestAnimationFrame(syncMappingTableScrollbar);
  }

  function mappingPreviewUrl(variant, item, frameIndex) {
    return imageApiUrl(item, frameIndex, { variant });
  }

  function mappingPreviewFit(pair) {
    const configured = String(
      pair?.process?.fit || "ASPECT_FIT"
    ).trim();
    const normalized = configured
      .toUpperCase()
      .replaceAll("-", "_")
      .replaceAll(" ", "_");
    if (normalized === "STRETCH" || normalized === "FILL") {
      return { mode: "fill", label: "STRETCH" };
    }
    if (normalized === "COVER" || normalized === "CROP") {
      return { mode: "cover", label: "COVER" };
    }
    return { mode: "contain", label: "ASPECT FIT" };
  }

  function mappingPreviewFigure(
    source,
    caption,
    className = "",
    fit = "fill"
  ) {
    const figure = document.createElement("figure");
    figure.className = `mapping-preview-item ${className}`.trim();
    const canvas = document.createElement("div");
    canvas.className = "mapping-preview-canvas";
    const image = document.createElement("img");
    image.src = source;
    image.alt = caption;
    image.dataset.fit = fit;
    canvas.append(image);
    const label = document.createElement("figcaption");
    label.textContent = caption;
    figure.append(canvas, label);
    return figure;
  }

  function disconnectMappingPreviewObserver() {
    if (state.mappingPreviewResizeObserver) {
      state.mappingPreviewResizeObserver.disconnect();
      state.mappingPreviewResizeObserver = null;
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

  function fitMappingSideBySidePreview(
    comparison,
    leftFigure,
    rightFigure,
    sourceFitLabel
  ) {
    const leftImage = leftFigure.querySelector("img");
    const rightImage = rightFigure.querySelector("img");
    const note = comparison.querySelector(".mapping-scale-note");
    const divider = comparison.querySelector(
      ".mapping-comparison-divider"
    );
    if (!leftImage || !rightImage || !note || !divider) {
      return;
    }
    const update = () => {
      const leftWidth = leftImage.naturalWidth;
      const leftHeight = leftImage.naturalHeight;
      const rightWidth = rightImage.naturalWidth;
      const rightHeight = rightImage.naturalHeight;
      if (!leftWidth || !leftHeight || !rightWidth || !rightHeight) {
        return;
      }
      const stageStyle = getComputedStyle(elements.mappingPreviewStage);
      const horizontalPadding =
        Number.parseFloat(stageStyle.paddingLeft)
        + Number.parseFloat(stageStyle.paddingRight);
      const verticalPadding =
        Number.parseFloat(stageStyle.paddingTop)
        + Number.parseFloat(stageStyle.paddingBottom);
      const availableWidth = Math.max(
        160,
        elements.mappingPreviewStage.clientWidth - horizontalPadding - 2
      );
      const availableHeight = Math.max(
        100,
        elements.mappingPreviewStage.clientHeight - verticalPadding - 48
      );
      const leftAspect = leftWidth / leftHeight;
      const fitHeight = Math.min(
        rightHeight,
        availableWidth / (leftAspect * 2),
        availableHeight
      );
      const displayHeight = Math.max(
        1,
        fitHeight * (state.mappingPreviewZoom / 100)
      );
      const displayWidth = Math.max(1, displayHeight * leftAspect);
      comparison.style.width = `${displayWidth * 2}px`;
      comparison.style.gridTemplateColumns =
        `${displayWidth}px ${displayWidth}px`;
      for (const figure of [leftFigure, rightFigure]) {
        const canvas = figure.querySelector(".mapping-preview-canvas");
        canvas.style.width = `${displayWidth}px`;
        canvas.style.height = `${displayHeight}px`;
      }
      divider.style.left = `${displayWidth}px`;
      const xRatio = rightWidth / leftWidth;
      const yRatio = rightHeight / leftHeight;
      const ratio = Math.abs(xRatio - yRatio) < 0.005
        ? `${((xRatio + yRatio) / 2).toFixed(2)}x`
        : `X ${xRatio.toFixed(2)}x / Y ${yRatio.toFixed(2)}x`;
      note.textContent =
        `Target ${leftWidth}x${leftHeight} | `
        + `Source ${rightWidth}x${rightHeight} | `
        + `Frame ${leftAspect.toFixed(2)}:1 | `
        + `${sourceFitLabel} | Scale ${ratio}`;
      note.hidden = false;
      elements.mappingPreviewStage.classList.toggle(
        "is-zoomed",
        displayWidth * 2 > availableWidth + 1
          || displayHeight > availableHeight + 1
      );
    };
    state.mappingPreviewFit = update;
    state.mappingPreviewResizeObserver = new ResizeObserver(update);
    state.mappingPreviewResizeObserver.observe(
      elements.mappingPreviewStage
    );
    Promise.all([
      mappingImageDimensions(leftImage),
      mappingImageDimensions(rightImage),
    ]).then(update);
  }

  function renderMappingPreview() {
    disconnectMappingPreviewObserver();
    const pair = selectedMappingPair();
    const left = pair ? mappingItem("left", pair.leftId) : null;
    const right = pair ? mappingItem("right", pair.rightId) : null;
    const hasCutout = Boolean(pair?.hasCutout);
    if (state.mappingPreviewMode === "cutout" && !hasCutout) {
      state.mappingPreviewMode = "original";
    }
    for (const button of elements.mappingPreviewModeButtons) {
      const mode = button.dataset.mappingPreviewMode;
      button.classList.toggle("active", mode === state.mappingPreviewMode);
      button.disabled = mode === "cutout" && !hasCutout;
    }
    elements.mappingPreviewStage.replaceChildren();
    if (!pair || !left || !right) {
      elements.mappingPreviewTitle.textContent = "No mapped frame selected";
      elements.mappingPreviewDetail.textContent = "";
      elements.mappingPreviewProcess.textContent = "";
      const empty = document.createElement("div");
      empty.className = "empty-state";
      empty.textContent = state.mappingData
        ? "Select a mapped frame to preview it."
        : "Select a mapping on the left.";
      elements.mappingPreviewStage.append(empty);
      return;
    }

    const leftLabel = `${left.name} ${mappingFrameLabel(left, pair.leftFrameIndex)}`;
    const rightLabel = `${right.name} ${mappingFrameLabel(right, pair.rightFrameIndex)}`;
    const rightDisplayLabel = state.mappingPreviewMode === "cutout"
      ? `${rightLabel} | cutout`
      : rightLabel;
    const sourceFit = mappingPreviewFit(pair);
    const leftFigure = mappingPreviewFigure(
      mappingPreviewUrl("original", left, pair.leftFrameIndex),
      leftLabel,
      "mapping-preview-low",
      "fill"
    );
    const rightFigure = mappingPreviewFigure(
      mappingPreviewUrl(
        state.mappingPreviewMode === "cutout" ? "cutout" : "original",
        right,
        pair.rightFrameIndex
      ),
      rightDisplayLabel,
      "mapping-preview-high",
      sourceFit.mode
    );
    const items = [leftFigure, rightFigure];
    const comparison = document.createElement("div");
    comparison.className = "mapping-comparison side-by-side";
    comparison.append(...items);
    const note = document.createElement("div");
    note.className = "mapping-scale-note";
    note.hidden = true;
    comparison.append(note);
    const divider = document.createElement("span");
    divider.className = "mapping-comparison-divider";
    divider.setAttribute("aria-hidden", "true");
    comparison.append(divider);
    elements.mappingPreviewStage.append(comparison);
    fitMappingSideBySidePreview(
      comparison,
      leftFigure,
      rightFigure,
      sourceFit.label
    );
    elements.mappingPreviewTitle.textContent =
      `${leftLabel} -> ${rightDisplayLabel}`;
    elements.mappingPreviewDetail.textContent =
      `${mappingModeLabel(pair)} | ${state.mappingData.mappingName || ""}`
      + ` | mask revision ${state.mappingData.maskRevision || 0}`;
    const process = pair.process && Object.keys(pair.process).length
      ? Object.entries(pair.process)
        .map(([key, value]) => `${key}=${value}`)
        .join(", ")
      : "No fixed process override";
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
      const pairs = [...(data.pairs || [])].sort((left, right) => {
        return Number(left.leftFrameIndex) - Number(right.leftFrameIndex);
      });
      state.selectedPairKey = pairs.length ? mappingPairKey(pairs[0]) : "";
    } catch (error) {
      state.mappingData = null;
      state.mappingLoadedName = "";
      state.selectedPairKey = "";
      handleError(error);
    } finally {
      state.mappingLoading = false;
      renderMappingFrames();
      renderMappingPreview();
    }
  }

  function indexTree(groups) {
    state.nodes.clear();
    state.parents.clear();
    const append = (nodes, depth, parentId, inheritedVirtualGroup = false) => {
      for (const node of nodes || []) {
        node.virtualGroup = inheritedVirtualGroup || Boolean(node.virtualGroup);
        state.nodes.set(node.id, { ...node, depth });
        state.parents.set(node.id, parentId);
        append(node.children, depth + 1, node.id, node.virtualGroup);
      }
    };
    append(groups, 0, "");
  }

  function expandParents(nodeId) {
    let parentId = state.parents.get(nodeId);
    while (parentId) {
      state.expanded.add(parentId);
      parentId = state.parents.get(parentId);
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
    const directTotal = directItems.length;
    const directGenerated = directItems.reduce(
      (count, resource) => count + (resource.generated ? 1 : 0),
      0
    );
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
    node.directTotalCount = directTotal;
    node.directGeneratedCount = directGenerated;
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
    const collect = (value) => {
      if (value.fileIds?.length) {
        schemes.add(value.skipGeneration ? "不处理" : "RealESRGAN");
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
          ? "不处理"
          : "RealESRGAN";
    }
    return schemes.size === 1 ? [...schemes][0] : "混合";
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
      const selfMatches = String(node.name || "")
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
  }

  function collapseAllTreeNodes() {
    state.expanded.clear();
    renderTree();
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
        row.draggable = isDataSource()
          && !node.virtualRoot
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
        check.disabled = !isDataSource()
          || node.skipGeneration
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
        } else if (!isDataSource() || node.skipGeneration) {
          checkState = "disabled";
        } else if (check.disabled) {
          checkState = "disabled";
        }
        setCheckboxState(check, checkState);
        if (fullySelected) {
          check.title = `完全选中 ${node.selectedCount} / ${node.selectableCount}`;
        } else if (partiallySelected) {
          check.title =
            `部分选中 ${node.selectedCount} / ${node.selectableCount}`;
        } else if (completed) {
          check.title = `已生成 ${node.generatedCount} / ${node.totalCount}`;
        } else if (node.skipGeneration) {
          check.title = "已禁用：此类别设置为不处理高清";
        } else if (node.generatedCount > 0 && check.disabled) {
          check.title =
            `部分已生成 ${node.generatedCount} / ${node.totalCount}；` +
            "当前不可选择";
        } else if (node.generatedCount > 0) {
          check.title =
            `部分已生成 ${node.generatedCount} / ${node.totalCount}；` +
            `已选中 ${node.selectedCount} / ${node.selectableCount}`;
        } else if (check.disabled) {
          check.title = "已禁用：没有可生成的文件";
        } else {
          check.title = "可选择生成";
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
        });
        const name = document.createElement("span");
        name.className = "tree-name";
        name.textContent = node.name;
        name.title = node.virtualGroup
          ? "自动管理：不写入 category.json"
          : node.name;
        const main = document.createElement("span");
        main.className = "tree-main tree-cell";
        main.style.paddingLeft =
          `${5 + Math.max(0, state.nodes.get(node.id).depth - 1) * 10}px`;
        main.append(check, toggle, name);

        const scheme = document.createElement("span");
        scheme.className = "tree-scheme tree-cell";
        scheme.textContent = schemeSummary(node);
        scheme.title = scheme.textContent;

        const directCount = document.createElement("span");
        directCount.className = "tree-attribute tree-number tree-cell";
        directCount.textContent =
          `${node.directGeneratedCount || 0}/${node.directTotalCount || 0}`;
        directCount.title =
          `当前目录已完成 ${node.directGeneratedCount || 0} / ` +
          `直接文件 ${node.directTotalCount || 0}`;

        const totalCount = document.createElement("span");
        totalCount.className = "tree-attribute tree-number tree-cell";
        totalCount.textContent =
          `${node.generatedCount || 0}/${node.totalCount || 0}`;
        totalCount.title =
          `已完成 ${node.generatedCount || 0} / ` +
          `总文件 ${node.totalCount || 0}`;

        row.append(main, scheme, directCount, totalCount);

        row.addEventListener("click", () => {
          state.selectedNodeId = node.id;
          renderTree();
          renderFiles();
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
          if (!isDataSource() || node.virtualGroup) {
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
      empty.textContent = "没有匹配的目录。";
      elements.tree.append(empty);
    }
    elements.treeCount.textContent = `${state.resources.size} resources`;
    elements.addGroupButton.disabled = !isDataSource();
    elements.saveTreeButton.disabled = !isDataSource();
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
    state.fileStatusFilter = filter;
    for (const button of elements.fileStatusButtons) {
      button.classList.toggle(
        "active",
        button.dataset.fileStatus === filter
      );
    }
    renderFiles();
  }

  function fileColumnConfig() {
    return {
      table: elements.fileTable,
      columns: state.fileColumns,
      resizerKey: "fileResizer",
      columnDataKey: "fileColumn",
      selector: ".file-header-cell[data-file-column]",
      order: ["name", "path", "type", "mapping", "state"],
      minimums: {
        name: 90,
        path: 120,
        type: 48,
        mapping: 90,
        state: 62,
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
      order: ["name", "scheme", "files", "total"],
      minimums: {
        name: 120,
        scheme: 62,
        files: 48,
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

  function resourceStateLabel(resource) {
    if (resource.unavailable) {
      return "Unavailable";
    }
    if (resource.excluded) {
      return "Excluded";
    }
    if (resource.generated) {
      return "Generated";
    }
    if (resource.hasGeneratedFiles) {
      return state.selectedIds.has(resource.id) ? "Selected" : "Partial";
    }
    if (state.selectedIds.has(resource.id)) {
      return "Selected";
    }
    return "Ready";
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

  function renderFiles() {
    const resources = filteredResources();
    const node = state.nodes.get(state.selectedNodeId);
    const statusLabels = {
      all: "全部",
      generated: "已生成",
      ungenerated: "未生成",
    };
    elements.fileList.replaceChildren();
    elements.fileCount.textContent = state.fileStatusFilter === "all"
      ? `${resources.length} files`
      : `${resources.length} files · ${statusLabels[state.fileStatusFilter]}`;
    elements.resourceNodeLabel.textContent = state.search
      ? `Search: ${state.search}`
      : state.fileStatusFilter === "all"
        ? node?.name || ""
        : `${node?.name || ""} · ${statusLabels[state.fileStatusFilter]}`;
    if (!resources.length) {
      const empty = document.createElement("div");
      empty.className = "empty-state";
      empty.textContent = state.search
        ? "No matching resources."
        : state.fileStatusFilter === "all"
          ? "This category has no direct files."
          : `此分类没有${statusLabels[state.fileStatusFilter]}的文件。`;
      elements.fileList.append(empty);
      requestAnimationFrame(syncFileTableScrollbar);
      return;
    }

    for (const resource of resources) {
      const row = document.createElement("div");
      row.className = "file-row";
      row.classList.toggle("active", resource.id === state.currentId);
      row.classList.toggle("selected", state.selectedIds.has(resource.id));
      row.tabIndex = -1;
      row.draggable = isDataSource();
      row.dataset.resourceId = resource.id;
      row.addEventListener("dragstart", (event) => {
        const ids = state.selectedIds.has(resource.id)
          ? [...state.selectedIds]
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
        ? "已生成"
        : resource.hasGeneratedFiles && !resource.selectable
          ? "部分已生成：当前不可选择"
          : resource.unavailable
          ? "已禁用：不可直接生成"
          : resource.excluded
            ? "已禁用：类别设置为不处理高清"
            : resource.hasGeneratedFiles
              ? selected
                ? "已选中：将补齐尚未生成的倍率"
                : "部分已生成：将补齐尚未生成的倍率"
              : selected
                ? "完全选中"
                : "可选择生成";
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
      type.textContent = resource.animation ? "DEF" : "IMG";
      row.append(type);

      const mapping = document.createElement("span");
      mapping.className = "file-mapping";
      const mappingNames = Array.isArray(resource.mappingNames)
        ? resource.mappingNames.filter(Boolean)
        : [];
      mapping.classList.toggle("has-mapping", mappingNames.length > 0);
      mapping.textContent = mappingNames.length
        ? mappingNames.join(", ")
        : "-";
      mapping.title = mappingNames.length
        ? `Mapping configurations: ${mappingNames.join(", ")}`
        : "No mapping configuration";
      row.append(mapping);

      const status = document.createElement("span");
      status.className = "file-state";
      status.classList.toggle("generated", resource.generated);
      status.classList.toggle("unavailable", resource.unavailable);
      status.classList.toggle("excluded", resource.excluded);
      status.textContent = resourceStateLabel(resource);
      row.append(status);

      row.addEventListener("click", () => selectPreview(resource.id));
      row.addEventListener("contextmenu", (event) => {
        event.preventDefault();
        event.stopPropagation();
        if (state.currentId !== resource.id) {
          selectPreview(resource.id);
        }
        openResourceMenu(event, resource.id);
      });
      elements.fileList.append(row);
    }
    requestAnimationFrame(syncFileTableScrollbar);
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
    void loadPreview(resource.id);
  }

  function selectPreview(id) {
    state.currentId = id;
    renderFiles();
    const row = elements.fileList.querySelector(
      `[data-resource-id="${CSS.escape(id)}"]`
    );
    row?.scrollIntoView({ block: "nearest" });
    void loadPreview(id);
  }

  function updateSelectionSummary() {
    elements.selectionSummary.textContent = `${state.selectedIds.size} selected`;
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
    elements.generateButton.textContent = "Saving...";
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
    const result = await send("select", {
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
      button.disabled = generatedMode && !state.preview.generatedAvailable;
    }
    const scaledButton = elements.previewModeButtons.find(
      (button) => button.dataset.previewMode === "scaled"
    );
    if (scaledButton) {
      scaledButton.textContent = `x${state.preview.generatedFactor}`;
    }
    if (state.preview.mode !== "split") {
      elements.splitControl.hidden = true;
    }
  }

  function setPreviewLoading(loading) {
    elements.previewBusy.hidden = !loading;
  }

  function stopPlayback(resetFrame = false) {
    state.preview.playing = false;
    clearInterval(state.preview.timer);
    state.preview.timer = null;
    elements.playButton.textContent = "P";
    elements.playButton.title = "Play";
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
      control.disabled = !multiple && control !== elements.frameInterval;
    }
  }

  function applyPreviewScale() {
    const scale = state.preview.zoom / 100;
    const scaledWidth = Math.max(1, Math.round(state.preview.width * scale));
    const scaledHeight = Math.max(1, Math.round(state.preview.height * scale));
    const splitView = elements.previewStage.querySelector(".split-view");
    if (splitView) {
      splitView.style.width = `${scaledWidth}px`;
      splitView.style.height = `${scaledHeight}px`;
      for (const image of splitView.querySelectorAll("img")) {
        image.style.width = `${scaledWidth}px`;
        image.style.height = `${scaledHeight}px`;
      }
      updateSplitPosition();
      return;
    }
    const image = elements.previewStage.querySelector("img");
    if (!image) {
      return;
    }
    image.style.width = `${scaledWidth}px`;
    image.style.height = `${scaledHeight}px`;
    image.style.imageRendering = state.preview.zoom >= 200 ? "pixelated" : "auto";
  }

  function updateSplitPosition() {
    const percent = Math.min(100, Math.max(0, state.preview.splitPercent));
    const overlay = elements.previewStage.querySelector(".split-overlay");
    const divider = elements.previewStage.querySelector(".split-divider");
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
  }

  function applyPreviewImage(imageData, width, height) {
    elements.splitControl.hidden = true;
    elements.previewStage.querySelector(".empty-state")?.remove();
    elements.previewStage.querySelector(".split-view")?.remove();
    let image = elements.previewStage.querySelector("img");
    if (!image) {
      image = document.createElement("img");
      image.alt = "Resource preview";
      elements.previewStage.prepend(image);
    }
    image.src = imageData;
    state.preview.width = width || 0;
    state.preview.height = height || 0;
    image.onload = applyPreviewScale;
    applyPreviewScale();
  }

  function applySplitPreview(left, right, width, height) {
    elements.previewStage.querySelector(".empty-state")?.remove();
    elements.previewStage.querySelector("img")?.remove();
    elements.previewStage.querySelector(".split-view")?.remove();
    state.preview.width = width || 0;
    state.preview.height = height || 0;
    const view = document.createElement("div");
    view.className = "split-view";
    const base = document.createElement("img");
    base.src = left;
    base.alt = "Original preview";
    const overlay = document.createElement("img");
    overlay.className = "split-overlay";
    overlay.src = right;
    overlay.alt = "AI preview";
    const divider = document.createElement("span");
    divider.className = "split-divider";
    divider.tabIndex = 0;
    divider.setAttribute("role", "separator");
    divider.setAttribute("aria-label", "Comparison split position");
    divider.setAttribute("aria-orientation", "vertical");
    divider.setAttribute("aria-valuemin", "0");
    divider.setAttribute("aria-valuemax", "100");
    divider.title = "Drag to adjust the comparison split";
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
    elements.previewStage.prepend(view);
    elements.splitControl.hidden = false;
    applyPreviewScale();
  }

  function applyPreviewPayload(payload) {
    if (
      state.preview.mode === "split"
      && payload.left
      && payload.right
    ) {
      applySplitPreview(
        payload.left,
        payload.right,
        payload.width,
        payload.height
      );
    } else {
      applyPreviewImage(payload.image, payload.width, payload.height);
    }
  }

  async function loadPreviewFrame(frame) {
    const id = state.preview.id;
    if (!id) {
      return;
    }
    const count = Math.max(1, state.preview.count);
    const normalized = ((frame % count) + count) % count;
    const mode = state.preview.mode;
    const cacheKey = `${id}|${mode}|${normalized}`;
    state.preview.frame = normalized;
    updatePlaybackControls();
    if (state.previewCache.has(cacheKey)) {
      const cached = state.previewCache.get(cacheKey);
      applyPreviewPayload(cached);
      return;
    }

    const requestId = ++state.previewRequest;
    setPreviewLoading(true);
    try {
      const payload = await send("preview", {
        id,
        frame: normalized,
        mode,
      });
      if (requestId !== state.previewRequest) {
        return;
      }
      state.preview.cacheKey = cacheKey;
      state.preview.count = Number(payload.frameCount || 1);
      state.preview.generatedAvailable = Boolean(payload.generatedAvailable);
      state.preview.generatedFactor = Number(payload.generatedFactor || 2);
      const cached = payload;
      state.previewCache.set(cacheKey, cached);
      if (state.previewCache.size > 80) {
        state.previewCache.delete(state.previewCache.keys().next().value);
      }
      applyPreviewPayload(payload);
      setPreviewModeButtons();
      updatePlaybackControls();
    } catch (error) {
      if (requestId !== state.previewRequest) {
        return;
      }
      elements.previewStage.replaceChildren();
      const failure = document.createElement("div");
      failure.className = "empty-state";
      failure.textContent = error.message;
      elements.previewStage.append(failure);
    } finally {
      if (requestId === state.previewRequest) {
        setPreviewLoading(false);
      }
    }
  }

  async function loadPreview(id) {
    if (!id) {
      return;
    }
    stopPlayback();
    state.preview.id = id;
    state.preview.frame = 0;
    state.preview.zoom = Number(elements.previewZoom.value || 100);
    const resource = state.resources.get(id);
    if (resource) {
      elements.previewName.textContent = resource.fileName;
      elements.previewPath.textContent = resource.path;
      elements.previewDetail.textContent = "Loading resource information...";
      elements.previewSource.textContent = resource.sourcePath
        ? `${resource.sourcePath} | ${resource.sourceEntry || "-"}`
        : "";
    }
    setPreviewLoading(true);
    try {
      const detail = await send("detail", { id });
      if (state.preview.id !== id) {
        return;
      }
      state.preview.count = Math.max(1, Number(detail.frameCount || 1));
      state.preview.generatedAvailable = Boolean(detail.generated);
      state.preview.generatedFactor = Number(detail.generatedFactor || 2);
      if (!state.preview.generatedAvailable
        && ["ai", "split", "side-by-side"].includes(state.preview.mode)) {
        state.preview.mode = "original";
      }
      elements.previewName.textContent = detail.name || resource?.fileName || id;
      elements.previewPath.textContent = detail.path || resource?.path || "";
      const dimensions = detail.width && detail.height
        ? `${detail.width}x${detail.height}`
        : "Unknown size";
      const generated = detail.generated
        ? `Generated x${(detail.generatedScales || []).join("/x")}`
        : "Not generated";
      elements.previewDetail.textContent =
        `${dimensions} | ${detail.frameCount} frames | ${formatBytes(detail.size)} | ${generated}`;
      if (resource) {
        resource.sourcePath = detail.sourcePath || resource.sourcePath || "";
        resource.sourceEntry = detail.sourceEntry || resource.sourceEntry || "";
        resource.reference = detail.reference || resource.reference || "";
      }
      elements.previewSource.textContent = detail.sourcePath
        ? `${detail.sourcePath} | ${detail.sourceEntry || "-"}${detail.reference ? ` | ${detail.reference}` : ""}`
        : detail.reference || "";
      setPreviewModeButtons();
      updatePlaybackControls();
      if (detail.preview && state.preview.mode === "original") {
        applyPreviewImage(detail.preview, detail.width, detail.height);
      }
      await loadPreviewFrame(0);
    } catch (error) {
      if (state.preview.id === id) {
        elements.previewDetail.textContent = error.message;
        elements.previewStage.replaceChildren();
        const failure = document.createElement("div");
        failure.className = "empty-state";
        failure.textContent = error.message;
        elements.previewStage.append(failure);
      }
    } finally {
      setPreviewLoading(false);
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

  async function treeOperation(payload, { rethrow = false } = {}) {
    try {
      const result = await send("tree", payload);
      if (result.selectedIds) {
        applySelectionIds(result.selectedIds);
      }
      if (payload.operation !== "save") {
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

  async function promptAddGroup() {
    await promptTreeName({
      title: "Add directory",
      label: "Directory name",
      value: "New directory",
      confirmText: "Add",
      busyText: "Adding...",
      payload: (name) => ({ operation: "add-group", name }),
    });
  }

  async function showDeleteResourceDialog(resource) {
    if (!resource.hasGeneratedFiles) {
      return;
    }
    await dialogs.confirm({
      title: "Delete generated HD files",
      message:
        "This removes generated x2/x3/x4 files for the selected resource. " +
        "Empty archives and an empty mod.json will also be removed.",
      summaryLabel: "Resource",
      summary: resource.path,
      confirmText: "Delete",
      busyText: "Deleting...",
      danger: true,
      onConfirm: async () => {
        await deleteGeneratedResource(resource);
      },
    });
  }

  async function showTreeDeleteDialog(node) {
    await dialogs.confirm({
      title: "Delete directory",
      message:
        "Only the category-tree entry is removed. Resource files are not " +
        "deleted; resources without a category will appear under 物理目录结构.",
      summaryLabel: "Directory",
      summary: node.name,
      confirmText: "Delete",
      busyText: "Deleting...",
      danger: true,
      onConfirm: async () => {
        await treeOperation(
          {
            operation: "delete",
            groupIndex: node.groupIndex,
            path: node.path || [],
          },
          { rethrow: true }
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
    for(const button of elements.resourceMenu.querySelectorAll("button")) {
      const command = button.dataset.resourceCommand;
      if (command === "clear-selection") {
        button.disabled = state.selectedIds.size === 0;
      } else if (command === "open-directory") {
        button.disabled = !resource?.hasGeneratedFiles;
      } else if (command === "delete-generated") {
        button.disabled = !resource?.hasGeneratedFiles;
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
    if (!isDataSource()) {
      addMenuButton(
        elements.treeMenu,
        "Resource tree editing is available for Data only.",
        async () => {},
        true
      );
      positionMenu(elements.treeMenu, event);
      return;
    }
    if (node.virtualGroup) {
      addMenuButton(
        elements.treeMenu,
        "This directory is managed automatically.",
        async () => {},
        true
      );
      positionMenu(elements.treeMenu, event);
      return;
    }
    if (node.virtualRoot || node.configuredRoot) {
      addMenuButton(elements.treeMenu, "Add dir", async () => {
        await promptAddGroup();
      });
      addMenuButton(elements.treeMenu, "Rename", async () => {
        await promptTreeName({
          title: "Rename root directory",
          label: "Root name",
          value: node.name,
          confirmText: "Rename",
          busyText: "Renaming...",
          payload: (name) => ({ operation: "rename-root", name }),
        });
      });
      positionMenu(elements.treeMenu, event);
      return;
    }
    const path = node.path || [];
    addMenuButton(elements.treeMenu, "Add dir", async () => {
      await promptTreeName({
        title: "Add directory",
        label: "Directory name",
        value: "New directory",
        confirmText: "Add",
        busyText: "Adding...",
        payload: (name) => ({
          operation: "add-folder",
          groupIndex: node.groupIndex,
          path,
          name,
        }),
      });
    });
    addMenuButton(elements.treeMenu, "Rename", async () => {
      await promptTreeName({
        title: "Rename directory",
        label: "Name",
        value: node.name,
        confirmText: "Rename",
        busyText: "Renaming...",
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
    addMenuGroupLabel(elements.treeMenu, "高清方案");
    const activeAlgorithm = node.skipGeneration ? "none" : "realesrgan";
    for (const option of [
      { value: "none", label: "不处理" },
      { value: "realesrgan", label: "RealESRGAN" },
    ]) {
      const button = addMenuButton(elements.treeMenu, option.label, async () => {
        await treeOperation({
          operation: "algorithm",
          groupIndex: node.groupIndex,
          path,
          algorithm: option.value,
        });
      });
      button.classList.toggle("is-active", activeAlgorithm === option.value);
      button.setAttribute(
        "aria-pressed",
        String(activeAlgorithm === option.value)
      );
    }
    const deleteSeparator = document.createElement("span");
    deleteSeparator.className = "menu-separator";
    elements.treeMenu.append(deleteSeparator);
    const deleteButton = addMenuButton(
      elements.treeMenu,
      "Delete",
      async () => {
        await showTreeDeleteDialog(node);
      }
    );
    deleteButton.classList.add("danger-text");
    positionMenu(elements.treeMenu, event);
  }

  async function runResourceCommand(command) {
    const resource = state.resources.get(state.resourceMenuId);
    if (!resource) {
      return;
    }
    if (command === "clear-selection") {
      clearSelectedResources();
      return;
    }
    if (command === "delete-generated") {
      await showDeleteResourceDialog(resource);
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
      showTemporaryNotice(`Copied ${resource.path}`);
      return;
    }
    const result = await send("resource-action", {
      command,
      currentId: resource.id,
    });
    if (result.selectedIds) {
      applySelectionIds(result.selectedIds);
    }
  }

  async function deleteGeneratedResource(resource) {
    if (!resource.hasGeneratedFiles) {
      return;
    }

    showNotice(`Deleting generated HD files for ${resource.path}...`);
    await send("resource-action", {
      command: "delete-generated",
      currentId: resource.id,
    });

    const deadline = Date.now() + 120000;
    while (Date.now() < deadline) {
      const result = await send("deletion-status");
      if (!result.running) {
        await load(true);
        if (!state.resources.get(resource.id)?.hasGeneratedFiles) {
          showTemporaryNotice(`Deleted generated HD files for ${resource.path}`);
          return;
        }
        throw new Error("Generated HD files could not be deleted.");
      }
      await new Promise((resolve) => setTimeout(resolve, 250));
    }
    throw new Error("Timed out while deleting generated HD files.");
  }

  async function load(preserveUi = false) {
    if (state.reloading) {
      return;
    }
    state.reloading = true;
    const previousNodeId = state.selectedNodeId;
    const previousCurrentId = state.currentId;
    const previousSearch = state.search;
    const previousExpanded = new Set(state.expanded);
    try {
      const data = await request(
        `api/bootstrap?mod=${encodeURIComponent(state.mod)}`
      );
      state.data = data;
      applyGenerationState(data.generation);
      state.mod = data.mod || state.mod;
      state.resources = new Map(
        (data.resources || []).map((resource) => {
          const path = String(resource.path || resource.name || "");
          return [resource.id, {
            ...resource,
            path,
            fileName: String(resource.fileName || path.split("/").pop() || path),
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
          name: data.treeRoot?.name || "根目录",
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
      }
      if (!state.selectedNodeId || !state.nodes.has(state.selectedNodeId)) {
        const initial = firstResourceNode([state.tree]);
        if (initial) {
          state.selectedNodeId = initial.id;
          expandParents(initial.id);
          state.currentId = state.currentId || initial.fileIds?.[0] || "";
        }
      }
      elements.sourceLabel.textContent =
        `${data.source || "Data"} | mod=${state.mod}`;
      updateAllNodeCounts();
      renderTree();
      renderFiles();
      updateSelectionSummary();
      if (!state.currentId) {
        state.currentId = filteredResources()[0]?.id || "";
      }
      if (state.currentId) {
        await loadPreview(state.currentId);
      }
      hideNotice();
    } catch (error) {
      if (error.status === 409) {
        showNotice(error.message, error.payload?.sourceId || "");
      } else {
        showNotice(error.message);
      }
    } finally {
      state.reloading = false;
    }
  }

  elements.search.addEventListener("input", () => {
    state.search = elements.search.value;
    renderFiles();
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
  });
  elements.mappingSearch.addEventListener("input", () => {
    state.mappingSearch = elements.mappingSearch.value;
    renderMappingFrames();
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
  for (const button of elements.mappingPreviewModeButtons) {
    button.addEventListener("click", () => {
      if (button.disabled) {
        return;
      }
      state.mappingPreviewMode = button.dataset.mappingPreviewMode;
      renderMappingPreview();
    });
  }
  elements.mappingPreviewZoom.addEventListener("input", () => {
    state.mappingPreviewZoom = Number(elements.mappingPreviewZoom.value || 100);
    elements.mappingPreviewZoomValue.value = `${state.mappingPreviewZoom}%`;
    elements.mappingPreviewZoomValue.textContent =
      `${state.mappingPreviewZoom}%`;
    state.mappingPreviewFit?.();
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
    elements.generateButton.textContent = "Starting...";
    try {
      await saveSelection();
      if (!state.generation.canGenerate) {
        throw new Error("Select categories with ungenerated resources.");
      }
      const result = await send("generate");
      applyGenerationState(result.generation);
      showNotice(
        `Generation started for ${state.generation.selectedCount} resources.`
      );
    } catch (error) {
      handleError(error);
      await refreshGenerationState();
    }
  });

  elements.addGroupButton.addEventListener("click", async () => {
    await promptAddGroup();
  });
  elements.expandTreeButton.addEventListener("click", expandAllTreeNodes);
  elements.collapseTreeButton.addEventListener("click", collapseAllTreeNodes);
  elements.saveTreeButton.addEventListener("click", () => {
    void treeOperation({ operation: "save" });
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
    if (!isDataSource()) {
      return;
    }
    elements.treeMenu.replaceChildren();
    addMenuButton(elements.treeMenu, "Add group", async () => {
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
      await runResourceCommand(button.dataset.resourceCommand);
    } catch (error) {
      handleError(error);
    }
  });

  for (const button of elements.previewModeButtons) {
    button.addEventListener("click", () => {
      if (button.disabled) {
        return;
      }
      state.preview.mode = button.dataset.previewMode;
      setPreviewModeButtons();
      void loadPreviewFrame(state.preview.frame);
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
    if (state.preview.playing) {
      stopPlayback();
      return;
    }
    if (state.preview.count <= 1) {
      return;
    }
    state.preview.playing = true;
    elements.playButton.textContent = "||";
    elements.playButton.title = "Pause";
    clearInterval(state.preview.timer);
    state.preview.timer = setInterval(() => {
      void loadPreviewFrame(state.preview.frame + 1);
    }, Math.max(20, Number(elements.frameInterval.value || 120)));
  });
  elements.frameNumber.addEventListener("change", () => {
    stopPlayback();
    void loadPreviewFrame(Number(elements.frameNumber.value || 1) - 1);
  });
  elements.frameInterval.addEventListener("change", () => {
    if (state.preview.playing) {
      elements.playButton.click();
      elements.playButton.click();
    }
  });
  elements.previewZoom.addEventListener("input", () => {
    state.preview.zoom = Number(elements.previewZoom.value || 100);
    elements.zoomValue.value = `${state.preview.zoom}%`;
    elements.zoomValue.textContent = `${state.preview.zoom}%`;
    applyPreviewScale();
  });
  elements.splitPosition.addEventListener("input", () => {
    setPreviewSplitPercent(elements.splitPosition.value || 50);
  });
  elements.previewStage.addEventListener("wheel", (event) => {
    if (!event.ctrlKey || !elements.previewStage.querySelector("img")) {
      return;
    }
    event.preventDefault();
    const current = Number(elements.previewZoom.value || 100);
    const next = Math.min(400, Math.max(20, current + (event.deltaY < 0 ? 10 : -10)));
    elements.previewZoom.value = String(next);
    elements.previewZoom.dispatchEvent(new Event("input"));
  }, { passive: false });
  elements.previewStage.addEventListener("dblclick", (event) => {
    if (event.target.closest(".split-divider")) {
      return;
    }
    const image = elements.previewStage.querySelector("img");
    if (!image) {
      return;
    }
    const previewWindow = window.open("", "_blank");
    if (!previewWindow) {
      return;
    }
    previewWindow.document.title = elements.previewName.textContent || "Preview";
    const style = previewWindow.document.createElement("style");
    style.textContent =
      "html,body{margin:0;min-height:100%;background:#20262d}body{display:grid;place-items:center;overflow:auto}img{max-width:none;image-rendering:auto}";
    previewWindow.document.head.append(style);
    const popupImage = previewWindow.document.createElement("img");
    popupImage.src = image.src;
    popupImage.alt = image.alt;
    previewWindow.document.body.append(popupImage);
  });
  let previewDrag = null;
  elements.previewStage.addEventListener("pointerdown", (event) => {
    if (event.button !== 0 || !event.target.closest("img")) {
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
    });
  }

  elements.fileList.addEventListener("keydown", (event) => {
    if (event.key !== "ArrowUp" && event.key !== "ArrowDown") {
      return;
    }
    event.preventDefault();
    const resources = filteredResources();
    if (!resources.length) {
      return;
    }
    let index = resources.findIndex((resource) => resource.id === state.currentId);
    index = event.key === "ArrowDown"
      ? Math.min(resources.length - 1, index + 1)
      : Math.max(0, index - 1);
    selectPreview(resources[index].id);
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
    if ((event.ctrlKey || event.metaKey) && event.key.toLowerCase() === "f") {
      event.preventDefault();
      const input = state.activeTab === "mapping"
        ? elements.mappingSearch
        : elements.search;
      input.focus();
      input.select();
    }
  });
  window.addEventListener("blur", closeMenus);
  window.addEventListener("resize", () => {
    closeMenus();
    syncFileTableScrollbar();
    syncTreeTableScrollbar();
    syncMappingTableScrollbar();
    if (
      window.innerWidth > 1200
      && state.mappingLayout.leftWidth
      && state.mappingLayout.rightWidth
    ) {
      setMappingPanelWidths(
        state.mappingLayout.leftWidth,
        state.mappingLayout.rightWidth
      );
    }
  });
  window.addEventListener("scroll", closeMenus, true);
  window.addEventListener("focus", () => {
    void loadMappings();
    void refreshGenerationState();
  });
  document.addEventListener("visibilitychange", () => {
    if (document.visibilityState === "visible") {
      void loadMappings();
      void refreshGenerationState();
    }
  });

  setFileColumnWeights();
  setTreeColumnWeights();
  setMappingColumnWeights();
  activateTab(state.activeTab, false);
  if (state.activeTab !== "mapping") {
    void loadMappings();
  }
  void load();
  startGenerationPolling();
})();
