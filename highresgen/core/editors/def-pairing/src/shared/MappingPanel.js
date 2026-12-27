const THUMBNAIL_ATLAS_COLUMNS = 16;
const THUMBNAIL_ATLAS_TILE_SIZE = 24;

const ROW_HEIGHT = 30;
const HEADER_HEIGHT = 27;
const OVERSCAN_ROWS = 8;

const MAPPING_PANEL_STYLE = `
  :host {
    display: flex;
    min-width: 0;
    min-height: 0;
    height: 100%;
    flex-direction: column;
    overflow: hidden;
    color: var(--text, #26313d);
    background: var(--surface, #ffffff);
    font-family: "Segoe UI", "Microsoft YaHei UI", system-ui, sans-serif;
    font-size: 12px;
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
    min-height: 36px;
    align-items: center;
    justify-content: space-between;
    gap: 8px;
    padding: 5px 8px;
    border-bottom: 1px solid var(--line, #d5dbe2);
    background: var(--surface-muted, #f5f7f9);
  }

  .heading-title {
    min-width: 0;
    display: flex;
    align-items: baseline;
    gap: 7px;
  }

  .title {
    font-size: 12px;
    font-weight: 700;
    white-space: nowrap;
  }

  .count {
    min-width: 0;
    overflow: hidden;
    color: var(--text-muted, #617080);
    font-size: 11px;
    font-variant-numeric: tabular-nums;
    text-overflow: ellipsis;
    white-space: nowrap;
  }

  .save-status {
    flex: none;
    max-width: 90px;
    overflow: hidden;
    padding: 2px 7px;
    border-radius: 999px;
    background: var(--surface-strong, #edf1f5);
    color: var(--text-muted, #617080);
    font-size: 10px;
    font-weight: 600;
    text-overflow: ellipsis;
    white-space: nowrap;
  }

  .save-status.is-error {
    background: #fbe9e7;
    color: var(--danger, #a93d38);
  }

  .save-status.is-saving {
    background: #fff2df;
    color: var(--accent, #a56b16);
  }

  .save-status.is-saved {
    background: #e7f4ec;
    color: var(--success, #28794f);
  }

  .toolbar {
    flex: none;
    display: flex;
    flex-wrap: wrap;
    align-items: center;
    gap: 6px;
    padding: 7px 8px;
    border-bottom: 1px solid var(--line, #d5dbe2);
    background: var(--surface-muted, #f5f7f9);
  }

  .panel-actions {
    flex: 0 1 auto;
    max-width: 100%;
    display: flex;
    align-items: center;
    flex-wrap: wrap;
    gap: 6px;
  }

  .action-button {
    min-height: 27px;
    display: inline-flex;
    align-items: center;
    justify-content: center;
    gap: 5px;
    padding: 0 8px;
    border: 1px solid var(--line-strong, #b7c1cc);
    border-radius: 5px;
    color: var(--text, #26313d);
    background: var(--surface, #ffffff);
    font-size: 12px;
    white-space: nowrap;
  }

  .action-button svg {
    width: 14px;
    height: 14px;
    flex: none;
    fill: none;
    stroke: currentColor;
    stroke-width: 2;
    stroke-linecap: round;
    stroke-linejoin: round;
  }

  .action-button:hover:not(:disabled) {
    background: var(--surface-muted, #f5f7f9);
  }

  .action-button.clear:not(:disabled) {
    border-color: #d5aaa7;
    color: var(--danger, #a93d38);
  }

  .action-button.paste-config.has-targets:not(:disabled) {
    border-color: var(--primary, #1f6f68);
    background: var(--primary, #1f6f68);
    color: #fff;
  }

  .action-button.paste-config.has-targets:not(:disabled):hover {
    filter: brightness(0.95);
  }

  .action-button:disabled {
    cursor: default;
    opacity: 0.42;
  }

  .search-field {
    min-width: 140px;
    flex: 1 1 140px;
    display: flex;
    align-items: center;
    gap: 6px;
    padding: 0 7px;
    border: 1px solid var(--line, #d5dbe2);
    border-radius: 4px;
    background: var(--surface, #ffffff);
    color: var(--text-faint, #84909d);
    font-size: 10px;
  }

  .search-field:focus-within {
    border-color: var(--primary, #1f6f68);
  }

  .search-field input {
    min-width: 0;
    height: 27px;
    flex: 1;
    padding: 0;
    border: 0;
    outline: 0;
    color: var(--text, #26313d);
    background: transparent;
    font-size: 12px;
  }

  .filters {
    display: inline-flex;
    flex: 0 0 auto;
    align-items: stretch;
  }

  .filter-button {
    min-height: 27px;
    padding: 0 7px;
    border: 1px solid var(--line-strong, #b7c1cc);
    border-right-width: 0;
    border-radius: 0;
    color: var(--text, #26313d);
    background: var(--surface, #ffffff);
    font-size: 11px;
    white-space: nowrap;
  }

  .filter-button:first-child {
    border-radius: 5px 0 0 5px;
  }

  .filter-button:last-child {
    border-right-width: 1px;
    border-radius: 0 5px 5px 0;
  }

  .filter-button:hover:not(.is-active) {
    background: var(--surface-muted, #f5f7f9);
  }

  .filter-button.is-active {
    color: #fff;
    border-color: var(--primary, #1f6f68);
    background: var(--primary, #1f6f68);
  }

  .filter-button.is-active + .filter-button {
    border-left-color: var(--primary, #1f6f68);
  }

  .dedupe-toggle {
    display: inline-flex;
    min-height: 27px;
    flex: 0 0 auto;
    align-items: center;
    gap: 4px;
    padding: 0 7px;
    border: 1px solid var(--line-strong, #b7c1cc);
    border-radius: 5px;
    color: var(--text-muted, #617080);
    background: var(--surface, #ffffff);
    font-size: 11px;
    white-space: nowrap;
    cursor: pointer;
  }

  .dedupe-toggle input {
    width: 13px;
    height: 13px;
    margin: 0;
    accent-color: var(--primary, #1f6f68);
  }

  .table-wrap {
    min-height: 0;
    flex: 1;
    overflow: auto;
    scrollbar-color: var(--line-strong, #b7c1cc) transparent;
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
    border-bottom-color: var(--line-strong, #b7c1cc);
    color: var(--text-muted, #617080);
    background: var(--surface-muted, #f5f7f9);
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

  .pair-row,
  .frame-row {
    height: ${ROW_HEIGHT}px;
    user-select: none;
  }

  .pair-row td,
  .frame-row td {
    height: ${ROW_HEIGHT}px;
    padding-top: 2px;
    padding-bottom: 2px;
  }

  .pair-row td {
    background: #efede7;
    border-bottom-color: #cbc7bc;
    color: #363e47;
    font-weight: 700;
  }

  .pair-row:hover td {
    background: #e9e6de;
  }

  .pair-row.is-active td {
    background: #e5e1d6;
    color: #26313d;
  }

  .pair-row.is-active td:first-child {
    box-shadow: inset 3px 0 0 #948b78;
  }

  .pair-row {
    cursor: pointer;
  }

  .pair-row .frame-pic-cell {
    text-align: right;
  }

  .frame-count-badge {
    color: #6d747d;
    font-size: 9px;
    font-variant-numeric: tabular-nums;
  }

  .frame-row {
    cursor: pointer;
  }

  .frame-row td {
    background: #ffffff;
  }

  .frame-row:hover td {
    background: var(--surface-muted, #f5f7f9);
  }

  .frame-row.is-multi-selected td {
    background: #cde6fb;
  }

  .frame-row.is-multi-selected td:first-child {
    box-shadow: inset 3px 0 0 #2563eb;
  }

  .frame-row.is-multi-selected:hover td {
    background: #bddcf8;
  }

  .frame-row.is-active td {
    background: #c5e8e1;
  }

  .frame-row.is-active:hover td {
    background: #b6e2d9;
  }

  .frame-row.is-multi-selected.is-active td {
    background: #a8d9ee;
  }

  .frame-row.is-multi-selected.is-active:hover td {
    background: #96cfe8;
  }

  .frame-row.is-multi-selected.is-active td:first-child {
    box-shadow: inset 4px 0 0 var(--primary, #1f6f68);
  }

  .frame-row.is-active td:first-child {
    box-shadow: inset 3px 0 0 var(--primary, #1f6f68);
  }

  .frame-row.is-low .frame-cell {
    color: #a15a24;
  }

  .frame-row.is-external-mapped td {
    background: #f5f7fa;
    color: #5b6870;
  }

  .frame-row.is-external-mapped:hover td {
    background: #eaf0f7;
  }

  .frame-row.is-external-mapped.is-active td {
    background: #c6def7;
    color: #1b436e;
  }

  .frame-row.is-external-mapped.is-active:hover td {
    background: #b6d4f4;
  }

  .frame-row.is-external-mapped.is-active td:first-child {
    box-shadow: inset 3px 0 0 #24578a;
  }

  .frame-row.is-conflict td {
    background: #fdf2f0;
  }

  .frame-row.is-conflict:hover td {
    background: #fbe6e2;
  }

  .frame-row.is-conflict.is-active td {
    background: #f8d5d0;
  }

  .frame-row.is-conflict.is-active:hover td {
    background: #f4c6bf;
  }

  .frame-row.is-conflict.is-active td:first-child {
    box-shadow: inset 3px 0 0 #b42d20;
  }

  .external-mapping-badge {
    display: inline-block;
    max-width: 100%;
    overflow: hidden;
    padding: 1px 5px;
    border: 1px solid #c3d6ec;
    border-radius: 3px;
    color: #24578a;
    background: #e9f2fc;
    font-size: 9px;
    font-weight: 600;
    text-overflow: ellipsis;
    vertical-align: middle;
    white-space: nowrap;
  }

  .conflict-mapping-badge {
    display: inline-block;
    flex: 0 0 auto;
    padding: 1px 4px;
    border: 1px solid #e4a9a2;
    border-radius: 3px;
    color: #a52a1f;
    background: #fde2de;
    font-size: 9px;
    font-weight: 650;
    white-space: nowrap;
  }

  .frame-row:focus-visible {
    outline: 2px solid var(--focus, #2b6d9d);
    outline-offset: -2px;
  }

  .virtual-spacer td {
    padding: 0;
    border: 0;
    background: transparent;
    pointer-events: none;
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

  .atlas-frame {
    width: 24px;
    height: 24px;
    display: block;
    background-repeat: no-repeat;
    image-rendering: auto;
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
    flex: 1 1 auto;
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

  .shared-count-badge {
    display: inline-flex;
    flex: 0 0 auto;
    align-items: center;
    justify-content: center;
    padding: 1px 5px;
    border: 1px solid #b6d8cd;
    border-radius: 999px;
    color: var(--primary, #1f6f68);
    background: #e6f4ef;
    font-size: 9px;
    font-weight: 700;
    font-variant-numeric: tabular-nums;
    line-height: 1.2;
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

const MP_MESSAGES = {
  "zh-CN": {
    all: "全部",
    unpaired: "未配对",
    mapped: "已配对",
    title: "目标列表",
    colPath: "路径",
    colFrame: "帧",
    colPic: "图",
    colSource: "源图",
    searchPlaceholder: "路径",
    editJsonTitle: "直接编辑替换配置 JSON",
    animation: "选帧匹配",
    animationTitle: "进入选帧匹配",
    animationSingleTitle: "进入单帧选帧匹配（在对应源 DEF 中选帧）",
    add: "添加",
    paste: "粘贴",
    pasteCount: "粘贴 ({count})",
    pasteEmptyTitle: "请先在右侧预览栏复制一个映射的处理配置",
    pasteBatchTitle: "将 {source} 的配置（{summary}）批量粘贴到已选中的 {count} 条配对",
    pasteCurrentTitle: "将 {source} 的配置（{summary}）粘贴到当前选中的配对（按住 Ctrl/Shift 可多选）",
    pasteNeedMappedTitle: "请先选中至少一条已配对的条目",
    multiDisabledTitle: "多选模式下不可用，单击单条退出多选",
    selectedCountSuffix: " · 已选 {count}",
    clear: "解绑",
    clearTarget: "解绑 {id}:{frame}",
    clearSelected: "解绑选中的配对",
    search: "搜索",
    dedupe: "去重",
    dedupeTitle: "删除重复图片，每个文件只保留相同图片中的一帧",
    statusCol: "状态",
    emptyText: "没有符合条件的配对",
    otherMapping: "其他方案",
    aiReady: "有",
    aiGenerating: "生成中",
    aiFailed: "失败",
    aiNone: "无",
    groupCountTitle: "当前方案 {mapped} 帧，其他方案 {external} 帧，共 {total} 帧",
    aiSummaryPending: "{ready} / {total} 生成中",
    conflictBadge: "重复: {names}",
    conflictTitle: "重复配对冲突：该目标帧同时在 {names} 中存在配对",
    externalBadge: "已被 {names} 配对",
    externalSourceTitle: "已在其他方案 {names} 中配对到 {source}",
    externalTitle: "已在其他方案 {names} 中配对",
    savePathTitle: "保存至 {path}",
    saveCurrentTitle: "保存当前配对",
    framesCount: "{count} 帧",
    sharedTargetsTitle: "共用同一抠图，关联 {count} 处配对",
  },
  en: {
    all: "All",
    unpaired: "Unpaired",
    mapped: "Paired",
    title: "Target List",
    colPath: "Path",
    colFrame: "Frame",
    colPic: "Pic",
    colSource: "Source",
    searchPlaceholder: "Path",
    editJsonTitle: "Edit replace config JSON",
    animation: "Frames",
    animationTitle: "Open Frame Match",
    animationSingleTitle: "Open single-frame Frame Match",
    add: "Add",
    paste: "Paste",
    pasteCount: "Paste ({count})",
    pasteEmptyTitle: "Copy a mapping config from the right preview toolbar first",
    pasteBatchTitle: "Paste config from {source} ({summary}) to {count} selected pairings",
    pasteCurrentTitle: "Paste config from {source} ({summary}) to the selected pairing (Ctrl/Shift-click to multi-select)",
    pasteNeedMappedTitle: "Select at least one paired entry",
    multiDisabledTitle: "Unavailable in multi-select mode; click a single row to exit",
    selectedCountSuffix: " · {count} selected",
    clear: "Unbind",
    clearTarget: "Unbind {id}:{frame}",
    clearSelected: "Unbind selected pairing",
    search: "Search",
    dedupe: "Dedupe",
    dedupeTitle: "Keep only one frame per identical image within each file",
    statusCol: "Status",
    emptyText: "No matching pairings",
    otherMapping: "other scheme",
    aiReady: "HD",
    aiGenerating: "Gen...",
    aiFailed: "Failed",
    aiNone: "None",
    groupCountTitle: "{mapped} paired here, {external} in other schemes, {total} total",
    aiSummaryPending: "{ready} / {total} gen...",
    conflictBadge: "Dup: {names}",
    conflictTitle: "Duplicate conflict: target frame is also paired in {names}",
    externalBadge: "Paired by {names}",
    externalSourceTitle: "Paired in {names} to {source}",
    externalTitle: "Paired in {names}",
    savePathTitle: "Save to {path}",
    saveCurrentTitle: "Save current pairings",
    framesCount: "{count} frames",
    sharedTargetsTitle: "Shared cutout across {count} pairings",
  },
};

function mpLang() {
  const norm = (raw) => {
    const s = String(raw || "").trim().toLowerCase();
    if (s === "en" || s.startsWith("en-") || s === "english") return "en";
    if (s === "zh" || s.startsWith("zh-") || s === "chinese") return "zh-CN";
    return "";
  };
  if (typeof window !== "undefined") {
    const fromShell = norm(window.VcmiHighresI18n?.getLang?.());
    if (fromShell) return fromShell;
    const fromUrl = norm(new URLSearchParams(window.location.search).get("lang"));
    if (fromUrl) return fromUrl;
    try {
      const fromStore = norm(localStorage.getItem("aihd.studio.lang.v1"));
      if (fromStore) return fromStore;
    } catch {
      // ignore
    }
    const nav = norm(navigator.language);
    if (nav) return nav;
  }
  return "zh-CN";
}

function mpT(key, vars = null) {
  const lang = mpLang();
  let str = MP_MESSAGES[lang]?.[key] ?? MP_MESSAGES["zh-CN"]?.[key] ?? key;
  if (vars) {
    for (const [k, v] of Object.entries(vars)) {
      str = str.replaceAll(`{${k}}`, String(v ?? ""));
    }
  }
  return str;
}

const FILTERS = [
  ["all", "all"],
  ["unpaired", "unpaired"],
  ["mapped", "mapped"],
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
  static get observedAttributes() {
    return ["panel-title"];
  }

  constructor() {
    super();
    this.state = {
      items: [],
      rightById: new Map(),
      pairs: new Map(),
      externalPairs: new Map(),
      selectedId: null,
      selectedFrame: 0,
      filter: "mapped",
      search: "",
      lowConfidence: 58,
      cacheKey: 0,
      showFilters: true,
      showSearch: true,
      showActions: true,
      enableMultiSelect: false,
      copiedConfig: null,
      deduplicateFrames: false,
      animations: new Map(),
      saveStatus: { kind: "", text: "" },
      pairingsPath: "",
      aiStatusByKey: new Map(),
      showAiStatus: false,
      columnLabels: null,
      groupCountMode: "mapped",
      frameImageResolver: null,
      emptyText: "",
    };
    this.visibleRows = [];
    this.modelRows = [];
    this.rowIndexByKey = new Map();
    this.pairsByLeftId = new Map();
    this.externalPairsByLeftId = new Map();
    this.renderedStart = -1;
    this.renderedEnd = -1;
    this.renderScheduled = false;
    this.hasRenderedModel = false;
    this.focusPairKey = "";
    this.pendingScrollKey = "";
    this.lastRowClick = null;
    this.lastRowDoubleClick = { key: "", time: 0 };
    this.checkedKeys = new Set();
    this.selectionAnchorKey = "";
    this.shadow = this.attachShadow({ mode: "open" });
    this.shadow.innerHTML = `
      <style>${MAPPING_PANEL_STYLE}</style>
      <section class="panel">
        <div class="heading">
          <div class="heading-title">
            <strong class="title">${mpT("title")}</strong>
            <span class="count"></span>
          </div>
          <span class="save-status" hidden></span>
        </div>
        <div class="toolbar">
          <label class="search-field">
            <span class="search-label">${mpT("search")}</span>
            <input type="search" placeholder="${mpT("searchPlaceholder")}">
          </label>
          <div class="panel-actions">
            <button class="action-button edit-config" type="button" title="${mpT("editJsonTitle")}">
              <svg viewBox="0 0 24 24" aria-hidden="true"><path d="m18 16 4-4-4-4"/><path d="m6 8-4 4 4 4"/><path d="m14.5 4-5 16"/></svg>
              <span class="btn-label">JSON</span>
            </button>
            <button class="action-button animation" type="button" title="${mpT("animationTitle")}" hidden>
              <svg viewBox="0 0 24 24" aria-hidden="true"><rect width="18" height="18" x="3" y="3" rx="2"/><path d="M7 3v18"/><path d="M3 7.5h4"/><path d="M3 12h18"/><path d="M3 16.5h4"/><path d="M17 3v18"/><path d="M17 7.5h4"/><path d="M17 16.5h4"/></svg>
              <span class="btn-label">${mpT("animation")}</span>
            </button>
            <button class="action-button add" type="button">
              <svg viewBox="0 0 24 24" aria-hidden="true"><path d="M5 12h14"/><path d="M12 5v14"/></svg>
              <span class="btn-label">${mpT("add")}</span>
            </button>
            <button class="action-button paste-config" type="button" hidden>
              <svg viewBox="0 0 24 24" aria-hidden="true"><rect width="8" height="4" x="8" y="2" rx="1" ry="1"/><path d="M16 4h2a2 2 0 0 1 2 2v14a2 2 0 0 1-2 2H6a2 2 0 0 1-2-2V6a2 2 0 0 1 2-2h2"/><path d="M12 11v6"/><path d="m9 14 3 3 3-3"/></svg>
              <span class="btn-label">${mpT("paste")}</span>
            </button>
            <button class="action-button clear" type="button">
              <svg viewBox="0 0 24 24" aria-hidden="true"><path d="m18.84 12.25 1.72-1.71h-.02a5.004 5.004 0 0 0-.12-7.07 5.006 5.006 0 0 0-6.95 0l-1.72 1.71"/><path d="m5.17 11.75-1.71 1.71a5.004 5.004 0 0 0 .12 7.07 5.006 5.006 0 0 0 6.95 0l1.71-1.71"/><line x1="8" x2="8" y1="2" y2="5"/><line x1="2" x2="5" y1="8" y2="8"/><line x1="16" x2="16" y1="19" y2="22"/><line x1="19" x2="22" y1="16" y2="16"/></svg>
              <span class="btn-label">${mpT("clear")}</span>
            </button>
          </div>
          <div class="filters"></div>
          <label class="dedupe-toggle" title="${mpT("dedupeTitle")}">
            <input class="dedupe-toggle-input" type="checkbox">
            <span class="dedupe-label">${mpT("dedupe")}</span>
          </label>
        </div>
        <div class="table-wrap">
          <table>
            <thead>
              <tr>
                <th class="path-column">${mpT("colPath")}</th>
                <th class="frame-column">${mpT("colFrame")}</th>
                <th class="pic-column">${mpT("colPic")}</th>
                <th class="source-column">${mpT("colSource")}</th>
                <th class="ai-status-column" hidden>${mpT("statusCol")}</th>
              </tr>
            </thead>
            <tbody></tbody>
          </table>
        </div>
      </section>
    `;
    this.titleElement = this.shadow.querySelector(".title");
    this.searchLabelElement = this.shadow.querySelector(".search-label");
    this.dedupeLabelElement = this.shadow.querySelector(".dedupe-label");
    this.dedupeToggleElement = this.shadow.querySelector(".dedupe-toggle");
    this.countElement = this.shadow.querySelector(".count");
    this.saveStatusElement = this.shadow.querySelector(".save-status");
    this.panelActionsElement = this.shadow.querySelector(".panel-actions");
    this.editConfigButton = this.shadow.querySelector(".edit-config");
    this.animationButton = this.shadow.querySelector(".animation");
    this.addButton = this.shadow.querySelector(".add");
    this.pasteButton = this.shadow.querySelector(".paste-config");
    this.clearButton = this.shadow.querySelector(".clear");
    this.animationLabelElement = this.animationButton.querySelector(".btn-label");
    this.addLabelElement = this.addButton.querySelector(".btn-label");
    this.pasteLabelElement = this.pasteButton.querySelector(".btn-label");
    this.clearLabelElement = this.clearButton.querySelector(".btn-label");
    this.searchInput = this.shadow.querySelector("input");
    this.dedupeInput = this.shadow.querySelector(".dedupe-toggle-input");
    this.filtersElement = this.shadow.querySelector(".filters");
    this.tableWrap = this.shadow.querySelector(".table-wrap");
    this.tbody = this.shadow.querySelector("tbody");
    this.pathHeader = this.shadow.querySelector(".path-column");
    this.frameHeader = this.shadow.querySelector(".frame-column");
    this.picHeader = this.shadow.querySelector(".pic-column");
    this.sourceHeader = this.shadow.querySelector(".source-column");
    this.aiStatusHeader = this.shadow.querySelector(".ai-status-column");
    this.buildFilters();
    this.bindEvents();
    this.tableWrap.addEventListener(
      "scroll",
      () => this.scheduleWindowRender(),
      { passive: true }
    );
  }

  connectedCallback() {
    if (!this.state.filter) {
      this.state.filter = "mapped";
    }
    if (!this.hasRenderedModel) {
      this.rebuildModel();
    }
    if (!this.resizeObserver && typeof ResizeObserver !== "undefined") {
      this.resizeObserver = new ResizeObserver(() => {
        if (this.pendingScrollKey && this.tableWrap.clientHeight > 0) {
          const key = this.pendingScrollKey;
          this.pendingScrollKey = "";
          this.revealIndex(this.rowIndexByKey.get(key));
          this.renderWindow(true);
          return;
        }
        this.scheduleWindowRender();
      });
      this.resizeObserver.observe(this.tableWrap);
    }
    if (!this._unsubLang && window.VcmiHighresI18n?.onChange) {
      this._unsubLang = window.VcmiHighresI18n.onChange(() => {
        this.applyLocalizedChrome();
        this.render({ force: true });
      });
    }
    this.applyLocalizedChrome();
    this.render({ force: true });
  }

  disconnectedCallback() {
    this.resizeObserver?.disconnect();
    this.resizeObserver = null;
    this._unsubLang?.();
    this._unsubLang = null;
  }

  attributeChangedCallback(name) {
    if (name === "panel-title") {
      this.applyLocalizedChrome();
    }
  }

  applyLocalizedChrome() {
    const customTitle = this.getAttribute("panel-title") || this.state.panelTitle;
    if (this.titleElement) this.titleElement.textContent = customTitle || mpT("title");
    if (this.editConfigButton) this.editConfigButton.title = mpT("editJsonTitle");
    if (this.animationLabelElement) this.animationLabelElement.textContent = mpT("animation");
    if (this.addLabelElement) this.addLabelElement.textContent = mpT("add");
    if (this.clearLabelElement) this.clearLabelElement.textContent = mpT("clear");
    if (this.searchLabelElement) this.searchLabelElement.textContent = mpT("search");
    if (this.searchInput) this.searchInput.placeholder = mpT("searchPlaceholder");
    if (this.dedupeLabelElement) this.dedupeLabelElement.textContent = mpT("dedupe");
    if (this.dedupeToggleElement) this.dedupeToggleElement.title = mpT("dedupeTitle");
    const labels = this.state.columnLabels || {};
    if (this.pathHeader) this.pathHeader.textContent = labels.path || mpT("colPath");
    if (this.frameHeader) this.frameHeader.textContent = labels.frame || mpT("colFrame");
    if (this.picHeader) this.picHeader.textContent = labels.pic || mpT("colPic");
    if (this.sourceHeader) this.sourceHeader.textContent = labels.source || mpT("colSource");
    if (this.aiStatusHeader) this.aiStatusHeader.textContent = labels.status || mpT("statusCol");
    if (this.filterButtons) {
      for (const [value, button] of this.filterButtons) {
        button.textContent = mpT(value);
      }
    }
  }

  setData(data) {
    const previousSelection = pairKey(
      this.state.selectedId,
      this.state.selectedFrame
    );
    let modelChanged = !this.hasRenderedModel;
    for (const key of [
      "items",
      "rightById",
      "pairs",
      "externalPairs",
      "animations",
      "filter",
      "search",
      "lowConfidence",
      "deduplicateFrames",
      "cacheKey",
      "showAiStatus",
      "aiStatusByKey",
      "groupCountMode",
    ]) {
      if (
        Object.prototype.hasOwnProperty.call(data, key)
        && data[key] !== this.state[key]
      ) {
        modelChanged = true;
      }
    }
    const previousPath = this.state.pairingsPath;
    const labelsChanged = Object.prototype.hasOwnProperty.call(data, "columnLabels");
    Object.assign(this.state, data);
    if (previousPath && this.state.pairingsPath && previousPath !== this.state.pairingsPath) {
      this.checkedKeys.clear();
      this.selectionAnchorKey = "";
    }
    const hadMulti = this.checkedKeys.size;
    this.pruneCheckedKeys();
    if (hadMulti !== this.checkedKeys.size) {
      this.emitMultiSelectChange();
    }
    if (labelsChanged) {
      this.applyLocalizedChrome();
    }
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
    if (modelChanged) {
      this.rebuildModel();
    }
    this.render({ force: true });
  }

  setFrameImageResolver(resolver) {
    if (this.state.frameImageResolver === resolver) {
      return;
    }
    this.state.frameImageResolver = resolver;
    this.render({ force: true });
  }

  refresh() {
    this.rebuildModel();
    this.render({ force: true });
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
        this.rebuildModel();
        this.render({ force: true });
        this.emit("filter-change", { filter: value });
      });
      this.filterButtons.set(value, button);
      this.filtersElement.append(button);
    }
  }

  bindEvents() {
    this.searchInput.addEventListener("input", () => {
      this.state.search = this.searchInput.value;
      this.rebuildModel();
      this.render({ force: true });
      this.emit("search-change", { search: this.state.search });
    });
    this.dedupeInput.addEventListener("change", () => {
      this.state.deduplicateFrames = this.dedupeInput.checked;
      const selected = pairKey(
        this.state.selectedId,
        this.state.selectedFrame
      );
      if (this.state.selectedId !== null && this.state.selectedId !== undefined)
        this.pendingScrollKey = selected;
      this.rebuildModel();
      this.render({ force: true });
      this.emit("dedupe-change", {
        deduplicateFrames: this.state.deduplicateFrames,
      });
    });
    this.editConfigButton.addEventListener(
      "click",
      () => this.emit("edit-config")
    );
    this.animationButton.addEventListener("click", () => {
      const animation = this.selectedAnimationPair();
      if (animation) {
        this.emit("open-animation", animation);
      }
    });
    this.addButton.addEventListener("click", () => this.emit("add"));
    this.pasteButton.addEventListener("click", () => {
      if (!this.state.copiedConfig) {
        return;
      }
      const targets = this.checkedMappedPairs();
      if (targets.length > 0) {
        this.emit("paste-config", {
          targets: targets.map((pair) => ({
            leftId: Number(pair.leftId),
            leftFrame: Number(pair.leftFrameIndex),
          })),
        });
        return;
      }
      const current = this.selectedPair();
      if (current) {
        this.emit("paste-config", {
          targets: [{
            leftId: Number(current.leftId),
            leftFrame: Number(current.leftFrameIndex),
          }],
        });
      }
    });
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

  pruneCheckedKeys() {
    if (this.checkedKeys.size === 0) {
      return;
    }
    const pairs = this.state.pairs;
    if (!(pairs instanceof Map) || pairs.size === 0) {
      this.checkedKeys.clear();
      return;
    }
    for (const key of [...this.checkedKeys]) {
      if (!pairs.has(key)) {
        this.checkedKeys.delete(key);
      }
    }
  }

  checkedMappedPairs() {
    this.pruneCheckedKeys();
    const result = [];
    for (const key of this.checkedKeys) {
      const pair = this.state.pairs.get(key);
      if (pair) {
        result.push(pair);
      }
    }
    return result;
  }

  emitMultiSelectChange() {
    const pairs = this.checkedMappedPairs();
    this.emit("multi-select-change", {
      count: pairs.length,
      targets: pairs.map((pair) => ({
        leftId: Number(pair.leftId),
        leftFrame: Number(pair.leftFrameIndex),
      })),
    });
  }

  clearMultiSelection() {
    if (this.checkedKeys.size === 0) {
      return;
    }
    this.checkedKeys.clear();
    this.emitMultiSelectChange();
  }

  toggleCheckedRange(fromKey, toKey, checkState = true, replace = false) {
    if (replace) {
      this.checkedKeys.clear();
    }
    const startIndex = this.visibleRows.findIndex((row) => row.key === fromKey);
    const endIndex = this.visibleRows.findIndex((row) => row.key === toKey);
    if (startIndex < 0 || endIndex < 0) {
      const target = this.visibleRows.find((row) => row.key === toKey);
      if (target?.pair) {
        if (checkState) this.checkedKeys.add(toKey);
        else this.checkedKeys.delete(toKey);
      }
      return;
    }
    const low = Math.min(startIndex, endIndex);
    const high = Math.max(startIndex, endIndex);
    for (let i = low; i <= high; ++i) {
      const row = this.visibleRows[i];
      if (!row?.pair) continue;
      if (checkState) this.checkedKeys.add(row.key);
      else this.checkedKeys.delete(row.key);
    }
  }

  externalPairFor(leftId, leftFrame) {
    const map = this.state.externalPairs;
    const key = pairKey(leftId, leftFrame);
    if (map instanceof Map) {
      return map.get(key) || null;
    }
    return map?.[key] || null;
  }

  externalMappingNames(externalPair) {
    if (!externalPair) {
      return "";
    }
    if (Array.isArray(externalPair.mappingNames) && externalPair.mappingNames.length) {
      return externalPair.mappingNames.join(", ");
    }
    return String(externalPair.mappingName || mpT("otherMapping"));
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
        return mpT("aiReady");
      case "queued":
      case "running":
        return mpT("aiGenerating");
      case "failed":
        return mpT("aiFailed");
      default:
        return mpT("aiNone");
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

  selectedAnimationPair() {
    if (
      this.state.selectedId === null
      || this.state.selectedId === undefined
    ) {
      return null;
    }
    const id = Number(this.state.selectedId);
    const animation = this.state.animations instanceof Map
      ? this.state.animations.get(id) || null
      : this.state.animations?.[id] || null;
    if (animation) {
      return animation;
    }
    const pair = this.selectedPair();
    if (!pair) {
      return null;
    }
    const rightItem = this.state.rightById instanceof Map
      ? this.state.rightById.get(Number(pair.rightId))
      : this.state.rightById?.[Number(pair.rightId)];
    if (!rightItem || Number(rightItem.sourceFrameCount || 0) <= 1) {
      return null;
    }
    return {
      leftId: Number(pair.leftId),
      rightId: Number(pair.rightId),
      leftFrameIndex: Number(pair.leftFrameIndex),
      singleFrame: true,
      score: Number(pair.score ?? 1),
      process: pair.process || {},
    };
  }

  pairsForItem(itemId) {
    return this.pairsByLeftId.get(Number(itemId)) || [];
  }

  externalPairsForItem(itemId) {
    return this.externalPairsByLeftId.get(Number(itemId)) || [];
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
        const frameIndex = Number(pair.leftFrameIndex);
        frames.push({
          frameIndex,
          pair,
          externalPair: this.externalPairFor(item.id, frameIndex),
        });
      }
      frames.sort((a, b) => a.frameIndex - b.frameIndex);
      return this.deduplicatedFrames(item, frames);
    }
    const frameCount = this.frameCountFor(item);
    for (let frameIndex = 0; frameIndex < frameCount; ++frameIndex) {
      const pair = this.pairFor(item.id, frameIndex);
      if (this.frameMatchesFilter(pair)) {
        frames.push({
          frameIndex,
          pair,
          externalPair: this.externalPairFor(item.id, frameIndex),
        });
      }
    }
    return this.deduplicatedFrames(item, frames);
  }

  deduplicatedFrames(item, frames) {
    if(!this.state.deduplicateFrames || frames.length < 2)
      return frames;
    const hashes = Array.isArray(item?.frameHashes)
      ? item.frameHashes
      : [];
    const groups = new Map();
    for(const entry of frames)
    {
      const hash = hashes[entry.frameIndex];
      if(!hash)
        continue;
      let group = groups.get(hash);
      if(!group)
      {
        group = [];
        groups.set(hash, group);
      }
      group.push(entry);
    }
    const keep = new Set();
    const selectedFrame = Number(item.id) === Number(this.state.selectedId)
      ? Number(this.state.selectedFrame)
      : -1;
    for(const group of groups.values())
    {
      const selected = group.find((entry) => entry.frameIndex === selectedFrame);
      keep.add((selected || group[0]).frameIndex);
    }
    return frames.filter((entry) => {
      const hash = hashes[entry.frameIndex];
      return !hash || keep.has(entry.frameIndex);
    });
  }

  itemMatchesSearch(item, frames) {
    const query = this.state.search.trim().toLocaleLowerCase();
    if (!query) {
      return true;
    }
    if (item.name.toLocaleLowerCase().includes(query)) {
      return true;
    }
    return frames.some(({ pair, externalPair }) => {
      const right = pair
        ? this.state.rightById.get(Number(pair.rightId))
        : null;
      if (
        right
        && sourceLabel(right, Number(pair.rightFrameIndex))
          .toLocaleLowerCase()
          .includes(query)
      ) {
        return true;
      }
      if (
        pair?.searchText
        && String(pair.searchText).toLocaleLowerCase().includes(query)
      ) {
        return true;
      }
      if (externalPair) {
        const externalText = [
          this.externalMappingNames(externalPair),
          externalPair.sourceName || "",
          externalPair.source || "",
          "其他映射",
        ]
          .join(" ")
          .toLocaleLowerCase();
        if (externalText.includes(query)) {
          return true;
        }
      }
      return false;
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
      const image = document.createElement("span");
      image.className = "atlas-frame";
      image.style.backgroundImage = `url("${resolved}")`;
      image.style.backgroundPosition = (
        `-${(frameIndex % THUMBNAIL_ATLAS_COLUMNS) * THUMBNAIL_ATLAS_TILE_SIZE}px `
        + `-${Math.floor(frameIndex / THUMBNAIL_ATLAS_COLUMNS) * THUMBNAIL_ATLAS_TILE_SIZE}px`
      );
      wrapper.append(image);
    } else if (resolved instanceof Node) {
      wrapper.append(resolved);
    }
    parent.append(wrapper);
  }

  emitFrameSelection(item, frameIndex, pair) {
    this.focusPairKey = pairKey(item.id, frameIndex);
    this.pendingScrollKey = this.focusPairKey;
    this.emit("select", { id: Number(item.id), fromFrame: true });
    this.emit("select-frame", {
      side: "left",
      leftId: Number(item.id),
      frame: Number(frameIndex),
      frameIndex: Number(frameIndex),
      pairKey: pairKey(item.id, frameIndex),
    });
  }

  emitRowDoubleClick(key, detail) {
    const now = Date.now();
    if (
      this.lastRowDoubleClick.key === key
      && now - this.lastRowDoubleClick.time < 250
    ) {
      return;
    }
    this.lastRowDoubleClick = { key, time: now };
    this.emit("row-dblclick", detail);
  }

  // Row selection re-renders tbody via replaceChildren, which detaches the
  // first-click <tr> before the browser can synthesize a native dblclick on it.
  recordRowClick(key, detail) {
    const now = Date.now();
    const previous = this.lastRowClick;
    if (previous && previous.key === key && now - previous.time <= 450) {
      this.lastRowClick = null;
      this.emitRowDoubleClick(key, detail);
      return;
    }
    this.lastRowClick = { key, time: now };
  }

  rebuildModel() {
    const pairsByLeftId = new Map();
    for (const pair of this.state.pairs.values()) {
      const itemId = Number(pair.leftId);
      let list = pairsByLeftId.get(itemId);
      if (!list) {
        list = [];
        pairsByLeftId.set(itemId, list);
      }
      list.push(pair);
    }
    this.pairsByLeftId = pairsByLeftId;

    const externalPairsByLeftId = new Map();
    const externalValues = this.state.externalPairs instanceof Map
      ? this.state.externalPairs.values()
      : Object.values(this.state.externalPairs || {});
    for (const externalPair of externalValues) {
      const itemId = Number(externalPair.leftId);
      let list = externalPairsByLeftId.get(itemId);
      if (!list) {
        list = [];
        externalPairsByLeftId.set(itemId, list);
      }
      list.push(externalPair);
    }
    this.externalPairsByLeftId = externalPairsByLeftId;

    const modelRows = [];
    const visibleRows = [];
    const rowIndexByKey = new Map();
    for (const item of this.state.items) {
      const frames = this.visibleFramesFor(item);
      if (
        frames.length === 0
        || !this.itemMatchesSearch(item, frames)
      ) {
        continue;
      }
      modelRows.push({
        kind: "group",
        key: `group:${item.id}`,
        item,
        frames,
        mappedCount: this.pairsForItem(item.id).length,
        externalCount: this.externalPairsForItem(item.id).length,
      });
      for (const { frameIndex, pair, externalPair } of frames) {
        const key = pairKey(item.id, frameIndex);
        const descriptor = {
          kind: "frame",
          key,
          item,
          frameIndex,
          pair,
          externalPair,
        };
        rowIndexByKey.set(key, modelRows.length);
        modelRows.push(descriptor);
        visibleRows.push(descriptor);
      }
    }
    this.modelRows = modelRows;
    this.visibleRows = visibleRows;
    this.rowIndexByKey = rowIndexByKey;
    this.hasRenderedModel = true;
    this.renderedStart = -1;
    this.renderedEnd = -1;
  }

  scheduleWindowRender() {
    if (this.renderScheduled || !this.isConnected) {
      return;
    }
    this.renderScheduled = true;
    requestAnimationFrame(() => {
      this.renderScheduled = false;
      if (this.isConnected) {
        this.renderWindow();
      }
    });
  }

  revealSelected() {
    if (
      this.state.selectedId === null
      || this.state.selectedId === undefined
    ) {
      return false;
    }
    const key = pairKey(this.state.selectedId, this.state.selectedFrame);
    const index = this.rowIndexByKey.get(key);
    if (index === undefined || !this.tableWrap) {
      return false;
    }
    if (this.tableWrap.clientHeight <= 0) {
      this.pendingScrollKey = key;
      return false;
    }
    this.pendingScrollKey = "";
    this.revealIndex(index);
    this.renderWindow(true);
    return true;
  }

  revealIndex(index) {
    if (index === undefined || !this.tableWrap) {
      return;
    }
    const scroller = this.tableWrap;
    const rowTop = HEADER_HEIGHT + index * ROW_HEIGHT;
    const rowBottom = rowTop + ROW_HEIGHT;
    const visibleTop = scroller.scrollTop + HEADER_HEIGHT;
    const visibleBottom = scroller.scrollTop + scroller.clientHeight;
    if (rowTop < visibleTop) {
      scroller.scrollTop = Math.max(0, rowTop - HEADER_HEIGHT);
    } else if (rowBottom > visibleBottom) {
      scroller.scrollTop = Math.max(0, rowBottom - scroller.clientHeight);
    }
  }

  moveSelection(delta) {
    if (this.visibleRows.length === 0) {
      return false;
    }
    const currentIndex = this.visibleRows.findIndex(
      (row) => row.key === pairKey(this.state.selectedId, this.state.selectedFrame)
    );
    const baseIndex = currentIndex >= 0 ? currentIndex : 0;
    const nextIndex = Math.max(
      0,
      Math.min(this.visibleRows.length - 1, baseIndex + delta)
    );
    if (currentIndex >= 0 && nextIndex === currentIndex) {
      return false;
    }
    const row = this.visibleRows[nextIndex];
    this.focusPairKey = row.key;
    this.emitFrameSelection(row.item, row.frameIndex, row.pair);
    return true;
  }

  rowKeydown(event, item, frameIndex, pair) {
    if (event.key === "ArrowUp" || event.key === "ArrowDown") {
      event.preventDefault();
      event.stopPropagation();
      const delta = event.key === "ArrowDown" ? 1 : -1;
      if (this.state.enableMultiSelect && event.shiftKey) {
        const currentKey = pairKey(this.state.selectedId, this.state.selectedFrame);
        const currentIndex = this.visibleRows.findIndex((row) => row.key === currentKey);
        const baseIndex = currentIndex >= 0 ? currentIndex : 0;
        const nextIndex = Math.max(0, Math.min(this.visibleRows.length - 1, baseIndex + delta));
        const nextRow = this.visibleRows[nextIndex];
        if (nextRow) {
          if (!this.selectionAnchorKey) {
            this.selectionAnchorKey = currentKey;
          }
          this.toggleCheckedRange(this.selectionAnchorKey, nextRow.key, true, true);
          this.emitMultiSelectChange();
          this.focusPairKey = nextRow.key;
          this.emitFrameSelection(nextRow.item, nextRow.frameIndex, nextRow.pair);
          this.render({ force: true });
        }
        return;
      }
      this.clearMultiSelection();
      this.selectionAnchorKey = "";
      this.moveSelection(delta);
    } else if (event.key === "Home" || event.key === "End") {
      event.preventDefault();
      event.stopPropagation();
      this.clearMultiSelection();
      this.selectionAnchorKey = "";
      const row = event.key === "Home"
        ? this.visibleRows[0]
        : this.visibleRows[this.visibleRows.length - 1];
      if (row) {
        this.focusPairKey = row.key;
        this.emitFrameSelection(row.item, row.frameIndex, row.pair);
      }
    } else if (
      this.state.enableMultiSelect
      && (event.ctrlKey || event.metaKey)
      && event.key.toLowerCase() === "a"
    ) {
      event.preventDefault();
      event.stopPropagation();
      this.checkedKeys.clear();
      for (const row of this.visibleRows) {
        if (row.pair) {
          this.checkedKeys.add(row.key);
        }
      }
      this.emitMultiSelectChange();
      this.render({ force: true });
    } else if (this.state.enableMultiSelect && event.key === "Escape") {
      if (this.checkedKeys.size > 0) {
        event.preventDefault();
        event.stopPropagation();
        this.clearMultiSelection();
        this.render({ force: true });
      }
    } else if (event.key === "Enter" || event.key === " ") {
      event.preventDefault();
      event.stopPropagation();
      this.clearMultiSelection();
      this.emitFrameSelection(item, frameIndex, pair);
    }
  }

  createSpacerRow(height, columns) {
    const row = document.createElement("tr");
    row.className = "virtual-spacer";
    row.setAttribute("aria-hidden", "true");
    const cell = document.createElement("td");
    cell.colSpan = columns;
    cell.style.height = `${Math.max(0, height)}px`;
    row.append(cell);
    return row;
  }

  createGroupRow(descriptor, index) {
    const { item, frames, mappedCount, externalCount = 0 } = descriptor;
    const group = document.createElement("tr");
    group.className = "pair-row";
    group.dataset.rowIndex = String(index);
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
    const totalFrames = this.frameCountFor(item);
    if (this.state.groupCountMode === "visible") {
      badge.textContent = mpT("framesCount", { count: frames.length });
    } else {
      badge.textContent = externalCount > 0
        ? `${mappedCount} (+${externalCount}) / ${totalFrames}`
        : `${mappedCount} / ${totalFrames}`;
      if (externalCount > 0) {
        badge.title = mpT("groupCountTitle", {
          mapped: mappedCount,
          external: externalCount,
          total: totalFrames,
        });
      }
    }
    count.append(badge);
    group.append(path, count);
    if (this.state.showAiStatus) {
      const statusCell = document.createElement("td");
      statusCell.className = "ai-status-cell";
      const summary = this.aiStatusSummary(item, frames);
      const statusBadge = this.createAiStatusBadge(summary.status);
      statusBadge.textContent = summary.pending > 0
        ? mpT("aiSummaryPending", { ready: summary.ready, total: summary.total })
        : `${summary.ready} / ${summary.total}`;
      statusCell.append(statusBadge);
      group.append(statusCell);
    }
    group.addEventListener("click", (event) => {
      if (this.state.enableMultiSelect && (event.ctrlKey || event.metaKey || event.shiftKey)) {
        const mappedFrames = frames.filter((entry) => Boolean(entry.pair));
        if (mappedFrames.length > 0) {
          if (!event.ctrlKey && !event.metaKey) {
            this.checkedKeys.clear();
          }
          const allSelected = mappedFrames.every((entry) =>
            this.checkedKeys.has(pairKey(item.id, entry.frameIndex))
          );
          for (const entry of mappedFrames) {
            const entryKey = pairKey(item.id, entry.frameIndex);
            if (allSelected && (event.ctrlKey || event.metaKey)) {
              this.checkedKeys.delete(entryKey);
            } else {
              this.checkedKeys.add(entryKey);
            }
          }
          this.emitMultiSelectChange();
          this.render({ force: true });
          return;
        }
      }
      this.clearMultiSelection();
      this.emit("select", { id: Number(item.id) });
      this.recordRowClick(`group:${item.id}`, {
        kind: "group",
        leftId: Number(item.id),
        frame: null,
      });
    });
    group.addEventListener("dblclick", (event) => {
      event.stopPropagation();
      this.lastRowClick = null;
      this.emitRowDoubleClick(`group:${item.id}`, {
        kind: "group",
        leftId: Number(item.id),
        frame: null,
      });
    });
    return group;
  }

  createFrameRow(descriptor, index) {
    const {
      key,
      item,
      frameIndex,
      pair,
      externalPair = null,
    } = descriptor;
    const row = document.createElement("tr");
    row.className = "frame-row";
    row.dataset.rowIndex = String(index);
    row.dataset.pairKey = key;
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
    row.classList.toggle("is-external-mapped", !pair && Boolean(externalPair));
    row.classList.toggle("is-conflict", Boolean(pair && externalPair));
    row.classList.toggle(
      "is-multi-selected",
      Boolean(this.state.enableMultiSelect && this.checkedKeys.size > 1 && this.checkedKeys.has(key))
    );
    row.tabIndex = 0;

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
      const sharedCount = Number(pair?.sharedCount || 0);
      if (sharedCount > 1) {
        const sharedTitle = pair.sharedTooltip
          || mpT("sharedTargetsTitle", { count: sharedCount });
        summary.title = sharedTitle;
        const sharedBadge = document.createElement("span");
        sharedBadge.className = "shared-count-badge";
        sharedBadge.textContent = `×${sharedCount}`;
        sharedBadge.title = sharedTitle;
        summary.append(sharedBadge);
      }
      if (externalPair) {
        const externalNames = this.externalMappingNames(externalPair);
        const conflictBadge = document.createElement("span");
        conflictBadge.className = "conflict-mapping-badge";
        conflictBadge.textContent = mpT("conflictBadge", { names: externalNames });
        conflictBadge.title = mpT("conflictTitle", { names: externalNames });
        summary.append(conflictBadge);
      }
      sourceCell.append(summary);
    } else if (externalPair) {
      const externalNames = this.externalMappingNames(externalPair);
      const badge = document.createElement("span");
      badge.className = "external-mapping-badge";
      badge.textContent = mpT("externalBadge", { names: externalNames });
      badge.title = externalPair.sourceName
        ? mpT("externalSourceTitle", { names: externalNames, source: externalPair.sourceName })
        : mpT("externalTitle", { names: externalNames });
      sourceCell.append(badge);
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
      if (this.state.enableMultiSelect) {
        const activeKey = pairKey(this.state.selectedId, this.state.selectedFrame);
        if (event.shiftKey && pair) {
          const anchor = this.selectionAnchorKey || activeKey || key;
          this.selectionAnchorKey = anchor;
          this.toggleCheckedRange(anchor, key, true, !(event.ctrlKey || event.metaKey));
          this.emitMultiSelectChange();
          this.emitFrameSelection(item, frameIndex, pair);
          this.render({ force: true });
          return;
        }
        if ((event.ctrlKey || event.metaKey) && pair) {
          if (this.checkedKeys.size === 0 && this.state.pairs.has(activeKey)) {
            this.checkedKeys.add(activeKey);
          }
          const wasSelected = this.checkedKeys.has(key);
          if (wasSelected) {
            this.checkedKeys.delete(key);
          } else {
            this.checkedKeys.add(key);
          }
          let focusItem = item;
          let focusFrame = frameIndex;
          let focusPair = pair;
          if (this.checkedKeys.size === 1) {
            const [remainingKey] = [...this.checkedKeys];
            const remainingRow = this.visibleRows.find((r) => r.key === remainingKey);
            this.checkedKeys.clear();
            if (remainingRow) {
              focusItem = remainingRow.item;
              focusFrame = remainingRow.frameIndex;
              focusPair = remainingRow.pair;
              this.selectionAnchorKey = remainingRow.key;
            }
          } else if (this.checkedKeys.size === 0) {
            this.selectionAnchorKey = key;
          } else {
            this.selectionAnchorKey = key;
          }
          this.emitMultiSelectChange();
          if (!wasSelected || focusItem !== item || focusFrame !== frameIndex) {
            this.emitFrameSelection(focusItem, focusFrame, focusPair);
          }
          this.render({ force: true });
          return;
        }
        this.clearMultiSelection();
        this.selectionAnchorKey = key;
      }
      this.emitFrameSelection(item, frameIndex, pair);
      this.recordRowClick(key, {
        kind: "frame",
        leftId: Number(item.id),
        frame: Number(frameIndex),
      });
    });
    row.addEventListener("dblclick", (event) => {
      event.stopPropagation();
      this.lastRowClick = null;
      this.emitRowDoubleClick(key, {
        kind: "frame",
        leftId: Number(item.id),
        frame: Number(frameIndex),
      });
    });
    row.addEventListener(
      "keydown",
      (event) => this.rowKeydown(event, item, frameIndex, pair)
    );
    return row;
  }

  renderWindow(force = false) {
    const total = this.modelRows.length;
    const columns = this.state.showAiStatus ? 5 : 4;
    if (total === 0) {
      if (!force && this.renderedStart === 0 && this.renderedEnd === 0) {
        return;
      }
      const emptyRow = document.createElement("tr");
      emptyRow.className = "empty-row";
      const emptyCell = document.createElement("td");
      emptyCell.colSpan = columns;
      emptyCell.textContent = this.state.emptyText || mpT("emptyText");
      emptyRow.append(emptyCell);
      this.tbody.replaceChildren(emptyRow);
      this.renderedStart = 0;
      this.renderedEnd = 0;
      return;
    }

    const viewportHeight = Math.max(1, this.tableWrap.clientHeight);
    const bodyScrollTop = Math.max(
      0,
      this.tableWrap.scrollTop - HEADER_HEIGHT
    );
    const start = Math.min(
      total - 1,
      Math.max(
        0,
        Math.floor(bodyScrollTop / ROW_HEIGHT) - OVERSCAN_ROWS
      )
    );
    const end = Math.min(
      total,
      Math.ceil((bodyScrollTop + viewportHeight) / ROW_HEIGHT)
        + OVERSCAN_ROWS
    );
    if (
      !force
      && start === this.renderedStart
      && end === this.renderedEnd
    ) {
      return;
    }
    this.renderedStart = start;
    this.renderedEnd = end;

    const fragment = document.createDocumentFragment();
    if (start > 0) {
      fragment.append(this.createSpacerRow(start * ROW_HEIGHT, columns));
    }
    for (let index = start; index < end; ++index) {
      const descriptor = this.modelRows[index];
      fragment.append(
        descriptor.kind === "group"
          ? this.createGroupRow(descriptor, index)
          : this.createFrameRow(descriptor, index)
      );
    }
    if (end < total) {
      fragment.append(
        this.createSpacerRow((total - end) * ROW_HEIGHT, columns)
      );
    }
    this.tbody.replaceChildren(fragment);
  }

  render({ force = true } = {}) {
    this.searchInput.value = this.state.search;
    this.dedupeInput.checked = Boolean(this.state.deduplicateFrames);
    this.searchInput.closest(".search-field").hidden =
      !this.state.showSearch;
    this.filtersElement.hidden = !this.state.showFilters;
    for (const [value, button] of this.filterButtons) {
      const active = value === this.state.filter;
      button.classList.toggle("is-active", active);
      button.setAttribute("aria-pressed", String(active));
    }

    const showActions = this.state.showActions;
    if (this.panelActionsElement) this.panelActionsElement.hidden = !showActions;
    this.editConfigButton.hidden = !showActions;
    const animation = this.selectedAnimationPair();
    this.animationButton.hidden = !showActions || !animation;
    this.animationButton.disabled = !animation;
    this.animationButton.title = animation?.singleFrame
      ? mpT("animationSingleTitle")
      : mpT("animationTitle");
    this.addButton.hidden = !showActions;
    const showMultiSelect = Boolean(this.state.enableMultiSelect);
    const checkedPairs = showMultiSelect ? this.checkedMappedPairs() : [];
    const checkedCount = checkedPairs.length;
    const multiActive = checkedCount > 1;
    this.animationButton.disabled = !animation || multiActive;
    if (multiActive) {
      this.animationButton.title = mpT("multiDisabledTitle");
    }
    this.clearButton.hidden = !showActions;
    this.aiStatusHeader.hidden = !this.state.showAiStatus;
    this.addButton.disabled = false;
    const selectedPair = this.selectedPair();
    if (this.pasteButton) {
      const showPaste = showActions && showMultiSelect;
      this.pasteButton.hidden = !showPaste;
      const copied = this.state.copiedConfig;
      this.pasteButton.classList.toggle("has-targets", multiActive);
      if (this.pasteLabelElement) {
        this.pasteLabelElement.textContent = multiActive
          ? mpT("pasteCount", { count: checkedCount })
          : mpT("paste");
      }
      this.pasteButton.disabled = !copied || (!multiActive && !selectedPair);
      if (!copied) {
        this.pasteButton.title = mpT("pasteEmptyTitle");
      } else if (multiActive) {
        this.pasteButton.title = mpT("pasteBatchTitle", {
          source: copied.sourceLabel || "",
          summary: copied.summary || "",
          count: checkedCount,
        });
      } else if (selectedPair) {
        this.pasteButton.title = mpT("pasteCurrentTitle", {
          source: copied.sourceLabel || "",
          summary: copied.summary || "",
        });
      } else {
        this.pasteButton.title = mpT("pasteNeedMappedTitle");
      }
    }
    this.clearButton.disabled = !selectedPair || multiActive;
    this.clearButton.title = multiActive
      ? mpT("multiDisabledTitle")
      : (selectedPair
        ? mpT("clearTarget", { id: this.state.selectedId, frame: this.state.selectedFrame })
        : mpT("clearSelected"));

    const status = this.state.saveStatus || {};
    this.saveStatusElement.hidden =
      !showActions || (!status.kind && !status.text);
    this.saveStatusElement.textContent = status.text || "";
    this.saveStatusElement.className = `save-status ${
      status.kind ? `is-${status.kind}` : ""
    }`.trim();
    this.saveStatusElement.title = this.state.pairingsPath
      ? mpT("savePathTitle", { path: this.state.pairingsPath })
      : mpT("saveCurrentTitle");

    this.countElement.textContent = multiActive
      ? `${mpT("framesCount", { count: this.visibleRows.length })}${mpT("selectedCountSuffix", { count: checkedCount })}`
      : mpT("framesCount", { count: this.visibleRows.length });
    const hasHeight = this.tableWrap.clientHeight > 0;
    if (hasHeight) {
      const maximumScroll = Math.max(
        0,
        HEADER_HEIGHT + this.modelRows.length * ROW_HEIGHT
          - this.tableWrap.clientHeight
      );
      this.tableWrap.scrollTop = Math.min(
        this.tableWrap.scrollTop,
        maximumScroll
      );
    }
    const activeFocusedRow = this.shadowRoot?.activeElement?.closest?.(".frame-row");
    const preservedFocusKey = activeFocusedRow?.dataset?.pairKey || "";
    const scrollKey = this.pendingScrollKey || this.focusPairKey;
    const focusKey = this.focusPairKey || preservedFocusKey;
    if (scrollKey && hasHeight) {
      this.revealIndex(this.rowIndexByKey.get(scrollKey));
    }
    this.renderWindow(force);
    if (focusKey) {
      const selectedKey = pairKey(this.state.selectedId, this.state.selectedFrame);
      const rows = [...this.tbody.querySelectorAll(".frame-row")];
      const row = rows.find((candidate) => candidate.dataset.pairKey === focusKey)
        || (preservedFocusKey ? rows.find((candidate) => candidate.dataset.pairKey === selectedKey) : null);
      row?.focus({ preventScroll: true });
    }
    this.focusPairKey = "";
    if (hasHeight) {
      this.pendingScrollKey = "";
    }
    this.lastRowClick = null;
    this.lastRowDoubleClick = { key: "", time: 0 };
  }
}

if (!customElements.get("mapping-panel")) {
  customElements.define("mapping-panel", MappingPanel);
}
