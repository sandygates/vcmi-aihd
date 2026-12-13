const MAPPING_PANEL_STYLE = `
  :host {
    display: flex;
    min-width: 0;
    min-height: 0;
    height: 100%;
    flex-direction: column;
    overflow: hidden;
    color: var(--text, #1f272a);
    background: var(--panel, #f8f9f8);
    font-family: "Segoe UI", "Microsoft YaHei UI", system-ui, sans-serif;
  }

  * {
    box-sizing: border-box;
  }

  button,
  input {
    font: inherit;
  }

  button {
    cursor: pointer;
  }

  [hidden] {
    display: none !important;
  }

  .panel {
    display: flex;
    min-width: 0;
    min-height: 0;
    height: 100%;
    flex-direction: column;
    overflow: hidden;
  }

  .heading {
    display: flex;
    min-height: 34px;
    align-items: center;
    justify-content: space-between;
    gap: 8px;
    padding: 8px 10px 6px;
  }

  .title {
    font-size: 12px;
    font-weight: 750;
  }

  .heading-actions {
    display: flex;
    align-items: center;
    gap: 5px;
  }

  .count,
  .save-status {
    color: var(--text-faint, #677378);
    font-size: 10px;
    font-variant-numeric: tabular-nums;
    white-space: nowrap;
  }

  .save-status.is-error {
    color: #b42d20;
  }

  .save-status.is-saving {
    color: #a15a24;
  }

  .save-status.is-saved {
    color: #24735d;
  }

  .action-button {
    min-height: 27px;
    padding: 3px 7px;
    border: 1px solid var(--line-strong, #98a5a9);
    border-radius: 4px;
    color: var(--text, #1f272a);
    background: #fff;
    font-size: 10px;
  }

  .action-button:hover:not(:disabled) {
    border-color: var(--text, #1f272a);
  }

  .action-button:disabled {
    cursor: default;
    opacity: 0.45;
  }

  .toolbar {
    display: flex;
    align-items: center;
    gap: 6px;
    padding: 0 10px 7px;
  }

  .search-field {
    display: grid;
    min-width: 0;
    flex: 1 1 0;
    grid-template-columns: auto minmax(0, 1fr);
    align-items: center;
    gap: 6px;
    color: var(--text-faint, #677378);
    font-size: 10px;
  }

  .search-field input {
    min-width: 0;
    height: 28px;
    padding: 4px 7px;
    border: 1px solid var(--line-strong, #98a5a9);
    border-radius: 4px;
    color: var(--text, #1f272a);
    background: #fff;
  }

  .filters {
    display: grid;
    flex: 0 0 auto;
    grid-template-columns: repeat(3, auto);
    gap: 4px;
  }

  .filter-button {
    min-width: 44px;
    min-height: 28px;
    padding: 4px 7px;
    border: 1px solid var(--line, #c9d0d2);
    border-radius: 4px;
    color: var(--text-muted, #677378);
    background: #fff;
    font-size: 10px;
    white-space: nowrap;
  }

  .filter-button.is-active {
    color: #fff;
    border-color: var(--primary, #24735d);
    background: var(--primary, #24735d);
  }

  .table-wrap {
    min-height: 0;
    flex: 1;
    overflow: auto;
    border-top: 1px solid var(--line, #c9d0d2);
    scrollbar-color: var(--line-strong, #98a5a9) transparent;
    scrollbar-width: thin;
  }

  table {
    width: 100%;
    table-layout: fixed;
    border-spacing: 0;
    border-collapse: separate;
    background: #fff;
  }

  th,
  td {
    overflow: hidden;
    padding: 3px 5px;
    border-right: 1px solid var(--line, #c9d0d2);
    border-bottom: 1px solid var(--line, #c9d0d2);
    font-size: 10px;
    line-height: 1.25;
    text-align: left;
    text-overflow: ellipsis;
    white-space: nowrap;
  }

  th:last-child,
  td:last-child {
    border-right: 0;
  }

  thead th {
    position: sticky;
    top: 0;
    z-index: 3;
    height: 27px;
    color: var(--text-muted, #677378);
    background: #edf1f1;
    font-weight: 650;
  }

  .path-column {
    width: auto;
  }

  .frame-column {
    width: 46px;
  }

  .pic-column {
    width: 39px;
  }

  .source-column {
    width: 145px;
  }

  .ai-status-column {
    width: 48px;
  }

  .pair-row td {
    height: 29px;
    background: #dfe7e6;
    font-weight: 700;
  }

  .pair-row.is-active td {
    background: #d5e3e0;
  }

  .pair-row {
    cursor: pointer;
  }

  .pair-row .frame-pic-cell {
    text-align: right;
  }

  .frame-count-badge {
    color: var(--text-faint, #677378);
    font-size: 9px;
    font-variant-numeric: tabular-nums;
  }

  .frame-row {
    height: 31px;
    cursor: pointer;
  }

  .frame-row td {
    background: #fbfcfd;
  }

  .frame-row:hover td {
    background: var(--surface-muted, #edf3f1);
  }

  .frame-row.is-active td {
    background: var(--primary-soft, #dcefe8);
  }

  .frame-row.is-active td:first-child {
    box-shadow: inset 3px 0 0 var(--primary, #24735d);
  }

  .frame-row.is-low .frame-cell {
    color: #a15a24;
  }

  .frame-row:focus-visible {
    outline: 2px solid var(--focus, #2b6d9d);
    outline-offset: -2px;
  }

  .frame-cell {
    color: var(--primary, #24735d);
    font-weight: 650;
    font-variant-numeric: tabular-nums;
  }

  .sheet-thumb {
    display: inline-grid;
    width: 24px;
    height: 24px;
    place-items: center;
    overflow: hidden;
    vertical-align: middle;
    background-color: #d5d8d7;
    background-image:
      linear-gradient(45deg, #f3f4f2 25%, transparent 25%),
      linear-gradient(-45deg, #f3f4f2 25%, transparent 25%),
      linear-gradient(45deg, transparent 75%, #f3f4f2 75%),
      linear-gradient(-45deg, transparent 75%, #f3f4f2 75%);
    background-position: 0 0, 0 4px, 4px -4px, -4px 0;
    background-size: 8px 8px;
    border: 1px solid var(--line, #c9d0d2);
  }

  .sheet-thumb img,
  .sheet-thumb canvas {
    display: block;
    max-width: 100%;
    max-height: 100%;
    object-fit: contain;
    image-rendering: auto;
  }

  .source-summary {
    display: flex;
    min-width: 0;
    align-items: center;
    gap: 5px;
  }

  .source-copy {
    min-width: 0;
    overflow: hidden;
  }

  .source-copy strong {
    display: block;
    overflow: hidden;
    font-size: 9px;
    font-weight: 550;
    text-overflow: ellipsis;
    white-space: nowrap;
  }

  .ai-status-cell {
    text-align: center;
  }

  .ai-status-badge {
    display: inline-flex;
    min-width: 26px;
    min-height: 17px;
    align-items: center;
    justify-content: center;
    padding: 1px 4px;
    border-radius: 3px;
    color: var(--text-faint, #677378);
    background: #edf1f1;
    font-size: 9px;
    font-weight: 650;
    line-height: 1.15;
  }

  .ai-status-badge.is-ready {
    color: #1d654e;
    background: #dcefe8;
  }

  .ai-status-badge.is-queued,
  .ai-status-badge.is-running {
    color: #815500;
    background: #fff0c9;
  }

  .ai-status-badge.is-failed {
    color: #a52a1f;
    background: #fde2de;
  }

  .empty-row td {
    height: 46px;
    color: var(--text-faint, #677378);
    text-align: center;
  }

  @media (max-width: 520px) {
    .source-column {
      width: 118px;
    }
  }
`;

const FILTERS = [
  ["all", "全部"],
  ["unpaired", "未映射"],
  ["mapped", "已映射"],
];

function pairKey(leftId, leftFrame) {
  return `${leftId}:${leftFrame}`;
}

function frameReference(item, frameIndex) {
  const reference = item?.frames?.[frameIndex];
  return {
    group: Number(reference?.group ?? 0),
    frame: Number(reference?.frame ?? frameIndex),
  };
}

function frameLabel(item, frameIndex) {
  const reference = frameReference(item, frameIndex);
  return `${reference.group}:${reference.frame}`;
}

function sourceLabel(item, frameIndex) {
  return `${item?.name || ""}:${frameLabel(item, frameIndex)}`;
}

class MappingPanel extends HTMLElement {
  constructor() {
    super();
    this.state = {
      items: [],
      rightById: new Map(),
      pairs: new Map(),
      selectedId: null,
      selectedFrame: 0,
      filter: "mapped",
      search: "",
      lowConfidence: 58,
      cacheKey: 0,
      showFilters: true,
      showSearch: true,
      showActions: true,
      expandSelectedOnly: true,
      saveStatus: { kind: "", text: "" },
      pairingsPath: "",
      aiStatusByKey: new Map(),
      showAiStatus: false,
      frameImageResolver: null,
      emptyText: "没有符合条件的映射",
    };
    this.visibleRows = [];
    this.focusPairKey = "";
    this.pendingScrollKey = "";
    this.thumbnailCache = new Map();
    this.shadow = this.attachShadow({ mode: "open" });
    this.shadow.innerHTML = `
      <style>${MAPPING_PANEL_STYLE}</style>
      <section class="panel">
        <div class="heading">
          <strong class="title">映射</strong>
          <div class="heading-actions">
            <span class="count"></span>
            <span class="save-status" hidden></span>
            <button class="action-button edit-config" type="button" title="直接编辑映射配置 JSON">JSON</button>
            <button class="action-button add" type="button">添加</button>
            <button class="action-button clear" type="button">解绑</button>
          </div>
        </div>
        <div class="toolbar">
          <label class="search-field">
            <span>搜索</span>
            <input type="search" placeholder="path">
          </label>
          <div class="filters"></div>
        </div>
        <div class="table-wrap">
          <table>
            <thead>
              <tr>
                <th class="path-column">path</th>
                <th class="frame-column">frame</th>
                <th class="pic-column">pic</th>
                <th class="source-column">source</th>
                <th class="ai-status-column" hidden>状态</th>
              </tr>
            </thead>
            <tbody></tbody>
          </table>
        </div>
      </section>
    `;
    this.countElement = this.shadow.querySelector(".count");
    this.saveStatusElement = this.shadow.querySelector(".save-status");
    this.editConfigButton = this.shadow.querySelector(".edit-config");
    this.addButton = this.shadow.querySelector(".add");
    this.clearButton = this.shadow.querySelector(".clear");
    this.searchInput = this.shadow.querySelector("input");
    this.filtersElement = this.shadow.querySelector(".filters");
    this.tableWrap = this.shadow.querySelector(".table-wrap");
    this.tbody = this.shadow.querySelector("tbody");
    this.aiStatusHeader = this.shadow.querySelector(".ai-status-column");
    this.buildFilters();
    this.bindEvents();
  }

  connectedCallback() {
    if (!this.state.filter) {
      this.state.filter = "mapped";
    }
    this.render();
  }

  setData(data) {
    const previousSelection = pairKey(
      this.state.selectedId,
      this.state.selectedFrame
    );
    if (
      Object.prototype.hasOwnProperty.call(data, "cacheKey")
      && Number(data.cacheKey) !== Number(this.state.cacheKey)
    ) {
      this.thumbnailCache.clear();
    }
    Object.assign(this.state, data);
    const nextSelection = pairKey(
      this.state.selectedId,
      this.state.selectedFrame
    );
    if (
      this.state.selectedId !== null
      && this.state.selectedId !== undefined
      && nextSelection !== previousSelection
    ) {
      this.pendingScrollKey = nextSelection;
    }
    this.render();
  }

  setFrameImageResolver(resolver) {
    if (this.state.frameImageResolver === resolver) {
      return;
    }
    this.state.frameImageResolver = resolver;
    this.thumbnailCache.clear();
    this.render();
  }

  refresh() {
    this.render();
  }

  emit(type, detail = {}) {
    this.dispatchEvent(new CustomEvent(type, {
      detail,
      bubbles: true,
      composed: true,
    }));
  }

  buildFilters() {
    this.filterButtons = new Map();
    for (const [value, label] of FILTERS) {
      const button = document.createElement("button");
      button.type = "button";
      button.className = "filter-button";
      button.dataset.filter = value;
      button.textContent = label;
      button.addEventListener("click", () => {
        this.state.filter = value;
        this.render();
        this.emit("filter-change", { filter: value });
      });
      this.filterButtons.set(value, button);
      this.filtersElement.append(button);
    }
  }

  bindEvents() {
    this.searchInput.addEventListener("input", () => {
      this.state.search = this.searchInput.value;
      this.render();
      this.emit("search-change", { search: this.state.search });
    });
    this.editConfigButton.addEventListener(
      "click",
      () => this.emit("edit-config")
    );
    this.addButton.addEventListener("click", () => this.emit("add"));
    this.clearButton.addEventListener("click", () => {
      const pair = this.selectedPair();
      if (pair) {
        this.emit("clear", {
          leftId: Number(pair.leftId),
          leftFrame: Number(pair.leftFrameIndex),
        });
      }
    });
  }

  pairFor(leftId, leftFrame) {
    return this.state.pairs.get(pairKey(leftId, leftFrame)) || null;
  }

  aiStatusFor(leftId, leftFrame, pair) {
    if (!pair) {
      return "missing";
    }
    const statuses = this.state.aiStatusByKey;
    const key = pairKey(leftId, leftFrame);
    if (statuses instanceof Map) {
      return statuses.get(key) || "missing";
    }
    return statuses?.[key] || "missing";
  }

  aiStatusLabel(status) {
    switch (status) {
      case "ready":
        return "有";
      case "queued":
      case "running":
        return "生成中";
      case "failed":
        return "失败";
      default:
        return "无";
    }
  }

  createAiStatusBadge(status) {
    const badge = document.createElement("span");
    badge.className = `ai-status-badge is-${status}`;
    badge.textContent = this.aiStatusLabel(status);
    return badge;
  }

  aiStatusSummary(item, frames) {
    let ready = 0;
    let pending = 0;
    for (const { frameIndex, pair } of frames) {
      const status = this.aiStatusFor(item.id, frameIndex, pair);
      if (status === "ready") {
        ++ready;
      } else if (status === "queued" || status === "running") {
        ++pending;
      }
    }
    return {
      ready,
      pending,
      total: frames.length,
      status: pending > 0
        ? "running"
        : ready === frames.length
          ? "ready"
          : "missing",
    };
  }

  selectedPair() {
    if (this.state.selectedId === null || this.state.selectedId === undefined) {
      return null;
    }
    return this.pairFor(this.state.selectedId, this.state.selectedFrame);
  }

  pairsForItem(itemId) {
    const result = [];
    for (const pair of this.state.pairs.values()) {
      if (Number(pair.leftId) === Number(itemId)) {
        result.push(pair);
      }
    }
    return result;
  }

  frameCountFor(item) {
    return Math.max(1, Number(item?.sourceFrameCount || 1));
  }

  frameMatchesFilter(pair) {
    if (this.state.filter === "mapped") {
      return Boolean(pair);
    }
    if (this.state.filter === "unpaired") {
      return !pair;
    }
    if (this.state.filter === "low") {
      return Boolean(
        pair && Number(pair.score) < Number(this.state.lowConfidence)
      );
    }
    return true;
  }

  visibleFramesFor(item) {
    const frames = [];
    if (this.state.filter === "mapped") {
      for (const pair of this.pairsForItem(item.id)) {
        frames.push({
          frameIndex: Number(pair.leftFrameIndex),
          pair,
        });
      }
      frames.sort((a, b) => a.frameIndex - b.frameIndex);
      return frames;
    }
    const frameCount = this.frameCountFor(item);
    for (let frameIndex = 0; frameIndex < frameCount; ++frameIndex) {
      const pair = this.pairFor(item.id, frameIndex);
      if (this.frameMatchesFilter(pair)) {
        frames.push({ frameIndex, pair });
      }
    }
    return frames;
  }

  itemMatchesSearch(item, frames) {
    const query = this.state.search.trim().toLocaleLowerCase();
    if (!query) {
      return true;
    }
    if (item.name.toLocaleLowerCase().includes(query)) {
      return true;
    }
    return frames.some(({ pair }) => {
      const right = pair
        ? this.state.rightById.get(Number(pair.rightId))
        : null;
      return right
        ? sourceLabel(right, Number(pair.rightFrameIndex))
          .toLocaleLowerCase()
          .includes(query)
        : false;
    });
  }

  appendThumb(parent, kind, item, frameIndex) {
    const wrapper = document.createElement("span");
    wrapper.className = "sheet-thumb";
    const resolved = this.state.frameImageResolver?.(
      kind,
      item,
      frameIndex
    );
    if (typeof resolved === "string") {
      let image;
      if (resolved.startsWith("data:")) {
        image = document.createElement("img");
        image.src = resolved;
        image.alt = "";
        image.decoding = "async";
        image.draggable = false;
      } else {
        image = this.thumbnailCache.get(resolved);
        if (!image) {
          image = document.createElement("img");
          image.src = resolved;
          image.alt = "";
          image.loading = "lazy";
          image.decoding = "async";
          image.draggable = false;
          this.thumbnailCache.set(resolved, image);
        }
      }
      wrapper.append(image);
    } else if (resolved instanceof Node) {
      wrapper.append(resolved);
    }
    parent.append(wrapper);
  }

  emitFrameSelection(item, frameIndex, pair) {
    this.focusPairKey = pairKey(item.id, frameIndex);
    this.pendingScrollKey = this.focusPairKey;
    this.emit("select", { id: Number(item.id) });
    this.emit("select-frame", {
      side: "left",
      leftId: Number(item.id),
      frame: Number(frameIndex),
      frameIndex: Number(frameIndex),
      pairKey: pairKey(item.id, frameIndex),
    });
  }

  scrollRowIntoView(row) {
    if (!row || !this.tableWrap) {
      return;
    }
    const scrollerRect = this.tableWrap.getBoundingClientRect();
    const rowRect = row.getBoundingClientRect();
    const header = this.shadow.querySelector("thead");
    const top = header
      ? header.getBoundingClientRect().bottom + 2
      : scrollerRect.top + 2;
    const bottom = scrollerRect.bottom - 2;
    if (rowRect.top < top) {
      this.tableWrap.scrollTop -= top - rowRect.top;
    } else if (rowRect.bottom > bottom) {
      this.tableWrap.scrollTop += rowRect.bottom - bottom;
    }
  }

  moveSelection(delta) {
    if (this.visibleRows.length === 0) {
      return;
    }
    const currentIndex = this.visibleRows.findIndex(
      (row) => row.key === pairKey(this.state.selectedId, this.state.selectedFrame)
    );
    const baseIndex = currentIndex >= 0 ? currentIndex : 0;
    const nextIndex = Math.max(
      0,
      Math.min(this.visibleRows.length - 1, baseIndex + delta)
    );
    const row = this.visibleRows[nextIndex];
    this.focusPairKey = row.key;
    this.emitFrameSelection(row.item, row.frameIndex, row.pair);
  }

  rowKeydown(event, item, frameIndex, pair) {
    if (event.key === "ArrowUp" || event.key === "ArrowDown") {
      event.preventDefault();
      this.moveSelection(event.key === "ArrowDown" ? 1 : -1);
    } else if (event.key === "Home" || event.key === "End") {
      event.preventDefault();
      const row = event.key === "Home"
        ? this.visibleRows[0]
        : this.visibleRows[this.visibleRows.length - 1];
      if (row) {
        this.focusPairKey = row.key;
        this.emitFrameSelection(row.item, row.frameIndex, row.pair);
      }
    } else if (event.key === "Enter" || event.key === " ") {
      event.preventDefault();
      this.emitFrameSelection(item, frameIndex, pair);
    }
  }

  render() {
    this.searchInput.value = this.state.search;
    this.searchInput.closest(".search-field").hidden =
      !this.state.showSearch;
    this.filtersElement.hidden = !this.state.showFilters;
    for (const [value, button] of this.filterButtons) {
      const active = value === this.state.filter;
      button.classList.toggle("is-active", active);
      button.setAttribute("aria-pressed", String(active));
    }

    const showActions = this.state.showActions;
    this.editConfigButton.hidden = !showActions;
    this.addButton.hidden = !showActions;
    this.clearButton.hidden = !showActions;
    this.aiStatusHeader.hidden = !this.state.showAiStatus;
    this.addButton.disabled = false;
    const selectedPair = this.selectedPair();
    this.clearButton.disabled = !selectedPair;
    this.clearButton.title = selectedPair
      ? `解绑 ${this.state.selectedId}:${this.state.selectedFrame}`
      : "解绑选中的映射";

    const status = this.state.saveStatus || {};
    this.saveStatusElement.hidden =
      !showActions || (!status.kind && !status.text);
    this.saveStatusElement.textContent = status.text || "";
    this.saveStatusElement.className = `save-status ${
      status.kind ? `is-${status.kind}` : ""
    }`.trim();
    this.saveStatusElement.title = this.state.pairingsPath
      ? `保存至 ${this.state.pairingsPath}`
      : "保存当前配对";

    const visibleItems = [];
    for (const item of this.state.items) {
      const frames = this.visibleFramesFor(item);
      if (
        frames.length === 0
        || !this.itemMatchesSearch(item, frames)
      ) {
        continue;
      }
      visibleItems.push({ item, frames });
    }

    const visibleCount = visibleItems.reduce(
      (sum, entry) => sum + entry.frames.length,
      0
    );
    this.countElement.textContent = `${visibleCount} 帧`;
    const previousScrollTop = this.tableWrap.scrollTop;
    this.visibleRows = [];
    this.tbody.replaceChildren();

    for (const { item, frames } of visibleItems) {
      const itemPairs = this.pairsForItem(item.id);
      const group = document.createElement("tr");
      group.className = "pair-row";
      group.classList.toggle(
        "is-active",
        Number(item.id) === Number(this.state.selectedId)
      );
      const path = document.createElement("td");
      path.className = "path-cell";
      path.colSpan = 2;
      const name = document.createElement("strong");
      name.textContent = item.name;
      path.append(name);
      const count = document.createElement("td");
      count.className = "frame-pic-cell";
      count.colSpan = 2;
      const badge = document.createElement("span");
      badge.className = "frame-count-badge";
      badge.textContent =
        `${itemPairs.length} / ${this.frameCountFor(item)}`;
      count.append(badge);
      group.append(path, count);
      if (this.state.showAiStatus) {
        const statusCell = document.createElement("td");
        statusCell.className = "ai-status-cell";
        const summary = this.aiStatusSummary(item, frames);
        const badge = this.createAiStatusBadge(summary.status);
        badge.textContent = summary.pending > 0
          ? `${summary.ready} / ${summary.total} 生成中`
          : `${summary.ready} / ${summary.total}`;
        statusCell.append(badge);
        group.append(statusCell);
      }
      group.addEventListener("click", () => {
        this.emit("select", { id: Number(item.id) });
      });
      this.tbody.append(group);

      if (
        this.state.expandSelectedOnly
        && Number(item.id) !== Number(this.state.selectedId)
      ) {
        continue;
      }

      for (const { frameIndex, pair } of frames) {
        const key = pairKey(item.id, frameIndex);
        const row = document.createElement("tr");
        row.className = "frame-row";
        row.classList.toggle(
          "is-active",
          Number(item.id) === Number(this.state.selectedId)
            && Number(frameIndex) === Number(this.state.selectedFrame)
        );
        row.classList.toggle(
          "is-low",
          Boolean(
            pair && Number(pair.score) < Number(this.state.lowConfidence)
          )
        );
        row.tabIndex = 0;
        row.dataset.pairKey = key;

        const pathCell = document.createElement("td");
        pathCell.className = "path-cell";
        const frameCell = document.createElement("td");
        frameCell.className = "frame-cell";
        frameCell.textContent = frameLabel(item, frameIndex);
        const picCell = document.createElement("td");
        picCell.className = "pic-cell";
        this.appendThumb(picCell, "target", item, frameIndex);
        const sourceCell = document.createElement("td");
        sourceCell.className = "source-cell";
        const right = pair
          ? this.state.rightById.get(Number(pair.rightId))
          : null;
        if (right) {
          const sourceFrame = Number(pair.rightFrameIndex);
          const summary = document.createElement("div");
          summary.className = "source-summary";
          this.appendThumb(summary, "source", right, sourceFrame);
          const copy = document.createElement("span");
          copy.className = "source-copy";
          const label = document.createElement("strong");
          label.textContent = sourceLabel(right, sourceFrame);
          copy.append(label);
          summary.append(copy);
          sourceCell.append(summary);
        } else {
          sourceCell.textContent = "-";
        }
        row.append(pathCell, frameCell, picCell, sourceCell);
        if (this.state.showAiStatus) {
          const statusCell = document.createElement("td");
          statusCell.className = "ai-status-cell";
          statusCell.append(
            this.createAiStatusBadge(
              this.aiStatusFor(item.id, frameIndex, pair)
            )
          );
          row.append(statusCell);
        }
        row.addEventListener("click", (event) => {
          event.stopPropagation();
          this.emitFrameSelection(item, frameIndex, pair);
        });
        row.addEventListener(
          "keydown",
          (event) => this.rowKeydown(event, item, frameIndex, pair)
        );
        this.tbody.append(row);
        this.visibleRows.push({
          key,
          item,
          frameIndex,
          pair,
          row,
        });
      }
    }

    if (visibleItems.length === 0) {
      const emptyRow = document.createElement("tr");
      emptyRow.className = "empty-row";
      const emptyCell = document.createElement("td");
      emptyCell.colSpan = this.state.showAiStatus ? 5 : 4;
      emptyCell.textContent = this.state.emptyText;
      emptyRow.append(emptyCell);
      this.tbody.append(emptyRow);
    }

    const scrollKey = this.pendingScrollKey || this.focusPairKey;
    const scrollTarget = scrollKey
      ? this.visibleRows.find((entry) => entry.key === scrollKey)
      : null;
    if (scrollTarget) {
      if (this.focusPairKey) {
        scrollTarget.row.focus({ preventScroll: true });
      }
      this.scrollRowIntoView(scrollTarget.row);
    } else {
      this.tableWrap.scrollTop = previousScrollTop;
    }
    this.focusPairKey = "";
    this.pendingScrollKey = "";
  }
}

if (!customElements.get("mapping-panel")) {
  customElements.define("mapping-panel", MappingPanel);
}
