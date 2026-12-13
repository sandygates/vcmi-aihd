(() => {
  "use strict";

  const state = {
    mod: new URLSearchParams(location.search).get("mod") || "",
    data: null,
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
    mappingPreviewMode: "side",
    mappingAtlasCache: new Map(),
    mappingAtlasLoading: new Map(),
    search: "",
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
    sourceLabel: document.querySelector("#source-label"),
    notice: document.querySelector("#notice"),
    tree: document.querySelector("#tree"),
    treeCount: document.querySelector("#tree-count"),
    addGroupButton: document.querySelector("#add-group-button"),
    saveTreeButton: document.querySelector("#save-tree-button"),
    mappingCount: document.querySelector("#mapping-count"),
    mappingList: document.querySelector("#mapping-list"),
    mappingAddButton: document.querySelector("#mapping-add-button"),
    mappingEditButton: document.querySelector("#mapping-edit-button"),
    mappingEditorButton: document.querySelector("#mapping-editor-button"),
    mappingDeleteButton: document.querySelector("#mapping-delete-button"),
    mappingDialogBackdrop: document.querySelector("#mapping-dialog-backdrop"),
    mappingDialog: document.querySelector("#mapping-dialog"),
    mappingDialogClose: document.querySelector("#mapping-dialog-close"),
    mappingDialogCancel: document.querySelector("#mapping-dialog-cancel"),
    mappingDialogCreate: document.querySelector("#mapping-dialog-create"),
    mappingDialogError: document.querySelector("#mapping-dialog-error"),
    mappingNameInput: document.querySelector("#mapping-name-input"),
    mappingPairCount: document.querySelector("#mapping-pair-count"),
    mappingFramesTitle: document.querySelector("#mapping-frames-title"),
    mappingSearch: document.querySelector("#mapping-search"),
    mappingRefreshButton: document.querySelector("#mapping-refresh-button"),
    mappingFrameList: document.querySelector("#mapping-frame-list"),
    mappingPreviewModes: document.querySelector("#mapping-preview-modes"),
    mappingPreviewModeButtons: [
      ...document.querySelectorAll("[data-mapping-preview-mode]"),
    ],
    mappingPreviewStage: document.querySelector("#mapping-preview-stage"),
    mappingPreviewTitle: document.querySelector("#mapping-preview-title"),
    mappingPreviewDetail: document.querySelector("#mapping-preview-detail"),
    mappingPreviewProcess: document.querySelector("#mapping-preview-process"),
    fileList: document.querySelector("#file-list"),
    fileCount: document.querySelector("#file-count"),
    resourceNodeLabel: document.querySelector("#resource-node-label"),
    search: document.querySelector("#search"),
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
      const result = await request("/mapping/def-pairing/api/mappings");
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

  function showMappingDialog() {
    elements.mappingDialogBackdrop.hidden = false;
    elements.mappingDialogError.hidden = true;
    elements.mappingDialogError.textContent = "";
    elements.mappingNameInput.value = "";
    elements.mappingDialogCreate.disabled = false;
    elements.mappingNameInput.focus();
  }

  function hideMappingDialog() {
    elements.mappingDialogBackdrop.hidden = true;
    elements.mappingDialogError.hidden = true;
    elements.mappingDialogError.textContent = "";
  }

  async function createMappingAndEdit(name) {
    const result = await request("/mapping/def-pairing/api/create-mapping", {
      method: "POST",
      body: JSON.stringify({ name }),
    });
    await loadMappings();
    state.selectedMappingName = result.mapping?.name || name;
    renderMappings();
    hideMappingDialog();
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
    if (!window.confirm(
      `Delete mapping "${mapping.name}"?\n\nThis removes MAPPING.JSON and any mask files in its mapping folder.`
    )) {
      return;
    }
    try {
      await request("/mapping/def-pairing/api/delete-mapping", {
        method: "POST",
        body: JSON.stringify({ name: mapping.name }),
      });
      state.selectedMappingName = "";
      state.mappingData = null;
      state.mappingLoadedName = "";
      state.selectedPairKey = "";
      clearMappingAtlasCache();
      renderMappingFrames();
      renderMappingPreview();
      await loadMappings({ loadCurrent: true });
      showTemporaryNotice(`Deleted mapping ${mapping.name}`);
    } catch (error) {
      showNotice(error.message);
    }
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

  function clearMappingAtlasCache() {
    for (const entry of state.mappingAtlasCache.values()) {
      if (entry.url) {
        URL.revokeObjectURL(entry.url);
      }
    }
    state.mappingAtlasCache.clear();
    state.mappingAtlasLoading.clear();
  }

  function mappingAtlasKey(side, item) {
    return [
      state.mappingData?.mappingName || state.mappingLoadedName,
      side,
      item.id,
      state.mappingData?.maskRevision || 0,
      state.mappingLoadRevision,
    ].join(":");
  }

  async function loadMappingAtlas(side, item, key) {
    try {
      const revision = [
        state.mappingData?.maskRevision || 0,
        state.mappingLoadRevision,
      ].join("-");
      const query = `?v=${encodeURIComponent(revision)}`;
      const response = await fetch(
        `/mapping/def-pairing/api/thumbnail-atlas/${side}/${item.id}${query}`
      );
      if (!response.ok) {
        throw new Error(`HTTP ${response.status}`);
      }
      const url = URL.createObjectURL(await response.blob());
      const existing = state.mappingAtlasCache.get(key);
      if (existing?.url) {
        URL.revokeObjectURL(url);
      } else {
        state.mappingAtlasCache.set(key, { url });
      }
    } catch {
      state.mappingAtlasCache.set(key, { url: "" });
    } finally {
      state.mappingAtlasLoading.delete(key);
      if (state.activeTab === "mapping") {
        renderMappingFrames();
      }
    }
  }

  function mappingAtlasStyle(side, item, frameIndex) {
    if (!item) {
      return {};
    }
    const key = mappingAtlasKey(side, item);
    let entry = state.mappingAtlasCache.get(key);
    if (!entry && !state.mappingAtlasLoading.has(key)) {
      state.mappingAtlasLoading.set(key, true);
      void loadMappingAtlas(side, item, key);
    }
    entry = state.mappingAtlasCache.get(key);
    const tile = 24;
    const columns = 16;
    return {
      backgroundImage: entry?.url ? `url("${entry.url}")` : "none",
      backgroundPosition:
        `-${(Number(frameIndex) % columns) * tile}px `
        + `-${Math.floor(Number(frameIndex) / columns) * tile}px`,
    };
  }

  function filteredMappingPairs() {
    const query = state.mappingSearch.trim().toLowerCase();
    const pairs = [...(state.mappingData?.pairs || [])].sort((left, right) => {
      return Number(left.leftFrameIndex) - Number(right.leftFrameIndex)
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

  function createMappingFrameCard(side, item, frameIndex) {
    const card = document.createElement("span");
    card.className = "mapping-frame-card";
    const thumb = document.createElement("span");
    thumb.className = "atlas-thumb";
    Object.assign(thumb.style, mappingAtlasStyle(side, item, frameIndex));
    const text = document.createElement("span");
    text.className = "mapping-frame-text";
    const name = document.createElement("strong");
    name.textContent = item?.name || "Missing resource";
    const frame = document.createElement("span");
    frame.textContent = mappingFrameLabel(item, frameIndex);
    text.append(name, frame);
    card.append(thumb, text);
    return card;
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
    for (const pair of pairs) {
      const left = mappingItem("left", pair.leftId);
      const right = mappingItem("right", pair.rightId);
      const row = document.createElement("button");
      row.type = "button";
      row.className = "mapping-frame-row";
      row.classList.toggle(
        "active",
        mappingPairKey(pair) === state.selectedPairKey
      );
      row.append(
        createMappingFrameCard("left", left, pair.leftFrameIndex)
      );
      const arrow = document.createElement("span");
      arrow.className = "mapping-frame-arrow";
      arrow.textContent = ">";
      row.append(arrow);
      row.append(
        createMappingFrameCard("right", right, pair.rightFrameIndex)
      );
      const mode = document.createElement("span");
      mode.className = "mapping-mode-badge";
      const cutoutMode = String(pair.cutoutMode || "none").toLowerCase();
      if (cutoutMode === "manual" || cutoutMode === "auto") {
        mode.classList.add(cutoutMode);
      }
      mode.textContent = mappingModeLabel(pair);
      row.append(mode);
      row.addEventListener("click", () => {
        state.selectedPairKey = mappingPairKey(pair);
        renderMappingFrames();
        renderMappingPreview();
      });
      elements.mappingFrameList.append(row);
    }
  }

  function mappingPreviewUrl(kind, side, item, frameIndex) {
    const revision = [
      state.mappingData?.maskRevision || 0,
      state.mappingLoadRevision,
      state.selectedPairKey || "none",
    ].join("-");
    const query = `?v=${encodeURIComponent(revision)}`;
    return `/mapping/def-pairing/api/${kind}/${side}/${item.id}/${frameIndex}${query}`;
  }

  function mappingPreviewFigure(source, caption) {
    const figure = document.createElement("figure");
    figure.className = "mapping-preview-item";
    const canvas = document.createElement("div");
    canvas.className = "mapping-preview-canvas";
    const image = document.createElement("img");
    image.src = source;
    image.alt = caption;
    canvas.append(image);
    const label = document.createElement("figcaption");
    label.textContent = caption;
    figure.append(canvas, label);
    return figure;
  }

  function renderMappingPreview() {
    const pair = selectedMappingPair();
    const left = pair ? mappingItem("left", pair.leftId) : null;
    const right = pair ? mappingItem("right", pair.rightId) : null;
    const hasCutout = Boolean(pair?.hasCutout);
    for (const button of elements.mappingPreviewModeButtons) {
      const mode = button.dataset.mappingPreviewMode;
      button.classList.toggle("active", mode === state.mappingPreviewMode);
      button.disabled = ["cutout", "edges"].includes(mode) && !hasCutout;
    }
    if (
      ["cutout", "edges"].includes(state.mappingPreviewMode)
      && !hasCutout
    ) {
      state.mappingPreviewMode = "side";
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
    let items;
    if (state.mappingPreviewMode === "target") {
      items = [mappingPreviewFigure(
        mappingPreviewUrl("frame", "left", left, pair.leftFrameIndex),
        leftLabel
      )];
    } else if (state.mappingPreviewMode === "source") {
      items = [mappingPreviewFigure(
        mappingPreviewUrl("frame", "right", right, pair.rightFrameIndex),
        rightLabel
      )];
    } else if (state.mappingPreviewMode === "cutout") {
      items = [mappingPreviewFigure(
        mappingPreviewUrl("cutout", "right", right, pair.rightFrameIndex),
        `${rightLabel} | cutout`
      )];
    } else if (state.mappingPreviewMode === "edges") {
      items = [mappingPreviewFigure(
        mappingPreviewUrl(
          "cutout-edge",
          "right",
          right,
          pair.rightFrameIndex
        ),
        `${rightLabel} | edges`
      )];
    } else {
      items = [
        mappingPreviewFigure(
          mappingPreviewUrl("frame", "left", left, pair.leftFrameIndex),
          leftLabel
        ),
        mappingPreviewFigure(
          mappingPreviewUrl("frame", "right", right, pair.rightFrameIndex),
          rightLabel
        ),
      ];
    }
    const comparison = document.createElement("div");
    comparison.className = "mapping-comparison";
    comparison.classList.toggle("single", items.length === 1);
    comparison.append(...items);
    elements.mappingPreviewStage.append(comparison);
    elements.mappingPreviewTitle.textContent =
      `${leftLabel} -> ${rightLabel}`;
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
    clearMappingAtlasCache();
    renderMappings();
    renderMappingFrames();
    renderMappingPreview();
    try {
      const result = await request(
        "/mapping/def-pairing/api/select-mapping",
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
    const append = (nodes, depth, parentId) => {
      for (const node of nodes || []) {
        state.nodes.set(node.id, { ...node, depth });
        state.parents.set(node.id, parentId);
        append(node.children, depth + 1, node.id);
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
    let total = 0;
    let generated = 0;
    let selectable = 0;
    let selected = 0;
    let excluded = 0;
    let unavailable = 0;
    for (const resource of directResources(node)) {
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

  function updateAllNodeCounts() {
    for (const node of state.data?.groups || []) {
      countNode(node);
    }
  }

  function renderTree() {
    elements.tree.replaceChildren();
    const append = (nodes) => {
      for (const node of nodes || []) {
        const row = document.createElement("div");
        row.className = "tree-row";
        row.classList.toggle("active", node.id === state.selectedNodeId);
        row.style.paddingLeft = `${7 + state.nodes.get(node.id).depth * 16}px`;
        row.setAttribute("role", "treeitem");
        row.tabIndex = 0;
        row.draggable = isDataSource();
        row.dataset.nodeId = node.id;

        const check = document.createElement("input");
        check.type = "checkbox";
        check.className = "tree-check";
        check.disabled = !node.selectableCount || !isDataSource();
        check.checked = node.selectableCount > 0
          && node.selectedCount === node.selectableCount;
        check.indeterminate = node.selectedCount > 0
          && node.selectedCount < node.selectableCount;
        check.title = `${node.selectedCount} selected of ${node.selectableCount} selectable`;
        check.addEventListener("click", (event) => {
          event.stopPropagation();
          setNodeSelection(node, check.indeterminate || !check.checked);
        });
        row.append(check);

        const toggle = document.createElement("span");
        toggle.className = "tree-toggle";
        toggle.textContent = node.children?.length
          ? (state.expanded.has(node.id) ? "v" : ">")
          : "";
        toggle.addEventListener("click", (event) => {
          event.stopPropagation();
          if (state.expanded.has(node.id)) {
            state.expanded.delete(node.id);
          } else {
            state.expanded.add(node.id);
          }
          renderTree();
        });
        row.append(toggle);

        const name = document.createElement("span");
        name.className = "tree-name";
        name.textContent = node.name;
        row.append(name);

        if (node.marked) {
          const mark = document.createElement("span");
          mark.className = "tree-mark";
          mark.textContent = "M";
          mark.title = "Marked";
          row.append(mark);
        }

        const count = document.createElement("span");
        count.className = "tree-count";
        count.textContent = `${node.generatedCount}/${node.totalCount}`;
        row.append(count);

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
          if (!isDataSource()) {
            return;
          }
          event.preventDefault();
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
          const position = row.classList.contains("drop-before")
            ? "before"
            : "after";
          row.classList.remove("drop-before", "drop-after", "drop-target");
          try {
            if (event.dataTransfer.types.includes("application/x-aihd-resources")) {
              if ((node.path || []).length < 2) {
                return;
              }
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
        if (state.expanded.has(node.id)) {
          append(node.children);
        }
      }
    };
    append(state.data?.groups || []);
    elements.treeCount.textContent = `${state.resources.size} resources`;
    elements.addGroupButton.disabled = !isDataSource();
    elements.saveTreeButton.disabled = !isDataSource();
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
    if (query) {
      return [...state.resources.values()]
        .filter((resource) => {
          return resource.path.toLowerCase().includes(query)
            || resource.fileName.toLowerCase().includes(query)
            || (resource.sourcePath || "").toLowerCase().includes(query);
        })
        .sort((left, right) => left.path.localeCompare(right.path));
    }
    const node = state.nodes.get(state.selectedNodeId);
    return directResources(node)
      .sort((left, right) => left.path.localeCompare(right.path));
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
    if (state.selectedIds.has(resource.id)) {
      return "Selected";
    }
    return "Ready";
  }

  function renderFiles() {
    const resources = filteredResources();
    const node = state.nodes.get(state.selectedNodeId);
    elements.fileList.replaceChildren();
    elements.fileCount.textContent = `${resources.length} files`;
    elements.resourceNodeLabel.textContent = state.search
      ? `Search: ${state.search}`
      : node?.name || "";
    if (!resources.length) {
      const empty = document.createElement("div");
      empty.className = "empty-state";
      empty.textContent = state.search
        ? "No matching resources."
        : "This category has no direct files.";
      elements.fileList.append(empty);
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
      check.checked = state.selectedIds.has(resource.id);
      check.disabled = !resource.selectable;
      check.title = !resource.selectable
        ? resource.unavailable
          ? "Unavailable for direct generation"
          : resource.excluded
            ? "Excluded by the resource tree"
            : "Already generated"
        : "Select for generation";
      check.addEventListener("click", (event) => {
        event.stopPropagation();
        toggleResource(resource);
      });
      row.append(check);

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

  function queueSelectionSave() {
    clearTimeout(state.selectionTimer);
    state.selectionTimer = setTimeout(async () => {
      try {
        const result = await send("select", {
          ids: [...state.selectedIds],
        });
        if (result.selectedIds) {
          applySelectionIds(result.selectedIds);
        }
      } catch (error) {
        handleError(error);
      }
    }, 180);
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
    }
    elements.splitPosition.value = String(percent);
    elements.splitValue.value = `${percent.toFixed(0)}%`;
    elements.splitValue.textContent = `${percent.toFixed(0)}%`;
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

  async function treeOperation(payload) {
    try {
      const result = await send("tree", payload);
      if (result.selectedIds) {
        applySelectionIds(result.selectedIds);
      }
      if (payload.operation !== "save") {
        await load(true);
      }
    } catch (error) {
      handleError(error);
    }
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
      if (command === "open-directory") {
        button.disabled = !resource?.generated;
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
    const path = node.path || [];
    addMenuButton(elements.treeMenu, "Add group", async () => {
      const name = window.prompt("Group name:", "New group")?.trim();
      if (name) {
        await treeOperation({ operation: "add-group", name });
      }
    });
    if (path.length < 2) {
      addMenuButton(elements.treeMenu, "Add child category", async () => {
        const name = window.prompt("Folder name:", "New folder")?.trim();
        if (name) {
          await treeOperation({
            operation: "add-folder",
            groupIndex: node.groupIndex,
            path,
            name,
          });
        }
      });
    }
    addMenuButton(elements.treeMenu, "Rename", async () => {
      const name = window.prompt("Name:", node.name)?.trim();
      if (name && name !== node.name) {
        await treeOperation({
          operation: "rename",
          groupIndex: node.groupIndex,
          path,
          name,
        });
      }
    });
    if (path.length >= 2) {
      addMenuButton(elements.treeMenu, "Use Real-ESRGAN", async () => {
        await treeOperation({
          operation: "algorithm",
          groupIndex: node.groupIndex,
          path,
          algorithm: "realesrgan",
        });
      });
      addMenuButton(elements.treeMenu, "Exclude from generation", async () => {
        await treeOperation({
          operation: "algorithm",
          groupIndex: node.groupIndex,
          path,
          algorithm: "none",
        });
      });
    }
    if (path.length === 2) {
      addMenuButton(
        elements.treeMenu,
        node.marked ? "Clear mark" : "Mark",
        async () => {
          await treeOperation({
            operation: "mark",
            groupIndex: node.groupIndex,
            path,
            marked: !node.marked,
          });
        }
      );
    }
    const separator = document.createElement("span");
    separator.className = "menu-separator";
    elements.treeMenu.append(separator);
    addMenuButton(elements.treeMenu, "Delete", async () => {
      const label = path.length ? "category" : "group";
      if (!window.confirm(`Delete ${label} "${node.name}" from the resource tree?`)) {
        return;
      }
      await treeOperation({
        operation: "delete",
        groupIndex: node.groupIndex,
        path,
      });
    });
    positionMenu(elements.treeMenu, event);
  }

  async function runResourceCommand(command) {
    const resource = state.resources.get(state.resourceMenuId);
    if (!resource) {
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
      indexTree(data.groups || []);
      state.expanded = new Set(
        [...state.nodes.values()]
          .filter((node) => node.depth === 0)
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
        const initial = firstResourceNode(data.groups || []);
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
  elements.mappingSearch.addEventListener("input", () => {
    state.mappingSearch = elements.mappingSearch.value;
    renderMappingFrames();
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

  document.querySelector("#clear-selection").addEventListener("click", () => {
    state.selectedIds.clear();
    for (const resource of state.resources.values()) {
      resource.selected = false;
    }
    updateAllNodeCounts();
    renderTree();
    renderFiles();
    updateSelectionSummary();
    queueSelectionSave();
  });

  elements.addGroupButton.addEventListener("click", async () => {
    const name = window.prompt("Group name:", "New group")?.trim();
    if (name) {
      await treeOperation({ operation: "add-group", name });
    }
  });
  elements.saveTreeButton.addEventListener("click", () => {
    void treeOperation({ operation: "save" });
  });
  elements.mappingAddButton.addEventListener("click", showMappingDialog);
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
  elements.mappingDialogClose.addEventListener("click", hideMappingDialog);
  elements.mappingDialogCancel.addEventListener("click", hideMappingDialog);
  elements.mappingDialogBackdrop.addEventListener("click", (event) => {
    if (event.target === elements.mappingDialogBackdrop) {
      hideMappingDialog();
    }
  });
  elements.mappingDialog.addEventListener("submit", async (event) => {
    event.preventDefault();
    const name = elements.mappingNameInput.value.trim();
    if (!name) {
      elements.mappingDialogError.hidden = false;
      elements.mappingDialogError.textContent = "Enter a mapping name.";
      elements.mappingNameInput.focus();
      return;
    }
    elements.mappingDialogCreate.disabled = true;
    elements.mappingDialogError.hidden = true;
    try {
      await createMappingAndEdit(name);
    } catch (error) {
      elements.mappingDialogError.hidden = false;
      elements.mappingDialogError.textContent = error.message;
      elements.mappingNameInput.focus();
    } finally {
      elements.mappingDialogCreate.disabled = false;
    }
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
      const name = window.prompt("Group name:", "New group")?.trim();
      if (name) {
        await treeOperation({ operation: "add-group", name });
      }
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
    state.preview.splitPercent = Number(elements.splitPosition.value || 50);
    updateSplitPosition();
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
  elements.previewStage.addEventListener("dblclick", () => {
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
      if (!elements.mappingDialogBackdrop.hidden) {
        hideMappingDialog();
        return;
      }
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
  window.addEventListener("resize", closeMenus);
  window.addEventListener("scroll", closeMenus, true);
  window.addEventListener("focus", () => {
    void loadMappings();
  });
  document.addEventListener("visibilitychange", () => {
    if (document.visibilityState === "visible") {
      void loadMappings();
    }
  });

  activateTab(state.activeTab, false);
  if (state.activeTab !== "mapping") {
    void loadMappings();
  }
  void load();
})();
