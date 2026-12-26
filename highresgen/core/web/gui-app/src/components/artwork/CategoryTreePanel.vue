<script setup>
import { computed, nextTick, onBeforeUnmount, onMounted, reactive, ref, watch } from "vue";
import {
  ChevronsDown,
  ChevronsUp,
  FolderPlus,
  Play,
  Save,
  SlidersHorizontal,
} from "@lucide/vue";
import { t } from "../../lib/i18n.js";
import { studioState } from "../../stores/studioStore.js";
import {
  artworkState,
  collapseAllTreeNodes,
  duplicateNodeDisplayName,
  expandAllTreeNodes,
  formatDuplicateDiffMeta,
  isBuiltInCategoryNode,
  isFileStructureRoot,
  moveResourcesToCategoryNode,
  openProcessingModalForNode,
  promptAddGroup,
  promptTreeName,
  schemeSummary,
  selectTreeNode,
  setNodeSelection,
  showTreeDeleteDialog,
  startGeneration,
  toggleTreeNodeExpanded,
  treeOperation,
  treeSearchActive,
  visibleTreeRows,
} from "../../stores/artworkStore.js";
import StudioPanel from "../common/StudioPanel.vue";
import SearchBox from "../common/SearchBox.vue";
import ContextMenu from "../common/ContextMenu.vue";

const emit = defineEmits(["layout-save", "view-state-save"]);

const tableRef = ref(null);
const scrollRef = ref(null);

const TREE_COLS = ["name", "scheme", "total"];
const TREE_MINS = { name: 120, scheme: 62, total: 72 };
let colResize = null;

const dragState = reactive({
  targetId: "",
  mode: "", // 'target' | 'before' | 'after'
});
let dragExpandTimer = null;
let dragExpandNodeId = "";

function clearDragExpandTimer() {
  clearTimeout(dragExpandTimer);
  dragExpandTimer = null;
  dragExpandNodeId = "";
}

function scheduleDragExpand(node) {
  if (
    !node?.children?.length
    || artworkState.expanded.has(node.id)
    || treeSearchActive()
  ) {
    clearDragExpandTimer();
    return;
  }
  if (dragExpandNodeId === node.id) {
    return;
  }
  clearDragExpandTimer();
  dragExpandNodeId = node.id;
  dragExpandTimer = setTimeout(() => {
    dragExpandTimer = null;
    dragExpandNodeId = "";
    if (dragState.targetId === node.id && !artworkState.expanded.has(node.id)) {
      artworkState.expanded.add(node.id);
      artworkState.treeVersion += 1;
    }
  }, 550);
}

const menu = reactive({
  open: false,
  x: 0,
  y: 0,
  items: [],
});

const treeTableStyle = computed(() => {
  const w = artworkState.treeColumns.weights;
  return {
    "--tree-name-weight": `${w.name}fr`,
    "--tree-scheme-weight": `${w.scheme}fr`,
    "--tree-total-weight": `${w.total}fr`,
  };
});

const searching = computed(() => treeSearchActive());

const treeCountText = computed(() =>
  artworkState.tree
    ? t("tree.resourceCount", { count: artworkState.resources.size })
    : ""
);

const generateDisabled = computed(() =>
  artworkState.savingSelection
  || artworkState.startingGeneration
  || studioState.generation.running
  || !studioState.generation.canGenerate
);

const generateLabel = computed(() => {
  if (artworkState.savingSelection) {
    return t("common.saving");
  }
  if (artworkState.startingGeneration) {
    return t("tree.starting");
  }
  if (studioState.generation.running) {
    return t("tree.generating");
  }
  return t("tree.generate");
});

const generateTitle = computed(() => {
  if (studioState.generation.running) {
    return studioState.generation.status || t("tree.generating");
  }
  if (studioState.generation.canGenerate) {
    return t("tree.generateCountTitle", {
      count: studioState.generation.selectedCount,
    });
  }
  return t("tree.generateNoneTitle");
});

function nodeCheckMeta(node) {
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
  const disabled = Boolean(node.skipGeneration || node.selectableCount === 0);
  const checked = completed || fullySelected;

  let checkState = "ready";
  if (fullySelected) {
    checkState = "selected";
  } else if (partiallySelected) {
    checkState = "partial-selected";
  } else if (completed) {
    checkState = "generated";
  } else if (node.generatedCount > 0) {
    checkState = disabled ? "partial-generated-disabled" : "partial-generated";
  } else if (node.skipGeneration || disabled) {
    checkState = "disabled";
  }

  let title = t("tree.checkSelectable");
  if (fullySelected) {
    title = t("tree.checkAllSelected", {
      selected: node.selectedCount,
      selectable: node.selectableCount,
    });
  } else if (partiallySelected) {
    title = t("tree.checkPartialSelected", {
      selected: node.selectedCount,
      selectable: node.selectableCount,
    });
  } else if (completed) {
    title = t("tree.checkGenerated", {
      generated: node.generatedCount,
      total: node.totalCount,
    });
  } else if (node.skipGeneration) {
    title = t("tree.checkDisabledSkip");
  } else if (node.generatedCount > 0 && disabled) {
    title = t("tree.checkPartialUnavailable", {
      generated: node.generatedCount,
      total: node.totalCount,
    });
  } else if (node.generatedCount > 0) {
    title = t("tree.checkPartialSelectedWithGenerated", {
      generated: node.generatedCount,
      total: node.totalCount,
      selected: node.selectedCount,
      selectable: node.selectableCount,
    });
  } else if (disabled) {
    title = t("tree.checkDisabledNone");
  }

  return {
    checked,
    indeterminate: partiallySelected,
    disabled,
    stateClass: `check-state-${checkState}`,
    title,
  };
}

function nodeDisplayName(node) {
  if (node.duplicateNode) {
    return duplicateNodeDisplayName(node);
  }
  return isFileStructureRoot(node) ? t("tree.fileStructure") : node.name;
}

function nodeNameTooltip(node) {
  if (node.duplicateNode && node.duplicateDiffLevel) {
    return formatDuplicateDiffMeta(node.duplicateDiffLevel).title;
  }
  return node.virtualGroup ? t("tree.autoManagedTooltip") : node.name;
}

function onSearchInput(value) {
  artworkState.treeSearch = value;
  emit("view-state-save");
}

const TREE_NAV_KEYS = new Set([
  "ArrowUp",
  "ArrowDown",
  "ArrowLeft",
  "ArrowRight",
  "Home",
  "End",
  "PageUp",
  "PageDown",
]);

function focusTreeNodeRow(nodeId) {
  if (!nodeId || !scrollRef.value) return;
  scrollNodeIntoView(nodeId);
  const row = scrollRef.value.querySelector(
    `[data-node-id="${CSS.escape(nodeId)}"]`
  );
  row?.focus?.({ preventScroll: true });
}

function selectAndFocusTreeNode(nodeId) {
  selectTreeNode(nodeId);
  nextTick(() => focusTreeNodeRow(nodeId));
}

function onRowKeyDown(event, node) {
  if (event.altKey || event.ctrlKey || event.metaKey) return;
  const key = event.key;
  if (key === "Enter" || key === " ") {
    event.preventDefault();
    selectTreeNode(node.id);
    return;
  }
  if (!TREE_NAV_KEYS.has(key)) return;
  const rows = visibleTreeRows.value;
  if (!rows.length) return;
  const currentIndex = rows.findIndex((entry) => entry.node.id === node.id);
  if (currentIndex < 0) return;

  if (key === "ArrowRight") {
    event.preventDefault();
    const hasChildren = Boolean(node.children?.length);
    if (hasChildren && !searching.value && !artworkState.expanded.has(node.id)) {
      toggleTreeNodeExpanded(node.id);
      return;
    }
    if (hasChildren && currentIndex + 1 < rows.length && rows[currentIndex + 1].depth > rows[currentIndex].depth) {
      selectAndFocusTreeNode(rows[currentIndex + 1].node.id);
    }
    return;
  }

  if (key === "ArrowLeft") {
    event.preventDefault();
    const hasChildren = Boolean(node.children?.length);
    if (hasChildren && !searching.value && artworkState.expanded.has(node.id)) {
      toggleTreeNodeExpanded(node.id);
      return;
    }
    const currentDepth = rows[currentIndex].depth;
    for (let i = currentIndex - 1; i >= 0; i -= 1) {
      if (rows[i].depth < currentDepth) {
        selectAndFocusTreeNode(rows[i].node.id);
        return;
      }
    }
    return;
  }

  event.preventDefault();
  const pageSize = Math.max(
    1,
    Math.floor((scrollRef.value?.clientHeight || 340) / 28)
  );
  let nextIndex = currentIndex;
  if (key === "ArrowUp") nextIndex = Math.max(0, currentIndex - 1);
  else if (key === "ArrowDown") nextIndex = Math.min(rows.length - 1, currentIndex + 1);
  else if (key === "Home") nextIndex = 0;
  else if (key === "End") nextIndex = rows.length - 1;
  else if (key === "PageUp") nextIndex = Math.max(0, currentIndex - pageSize);
  else if (key === "PageDown") nextIndex = Math.min(rows.length - 1, currentIndex + pageSize);

  const target = rows[nextIndex];
  if (target) {
    selectAndFocusTreeNode(target.node.id);
  }
}

function onDragStart(event, node) {
  if (node.virtualRoot || node.configuredRoot || node.virtualGroup) {
    event.preventDefault();
    return;
  }
  event.dataTransfer.effectAllowed = "move";
  event.dataTransfer.setData(
    "application/x-aihd-tree",
    JSON.stringify({
      groupIndex: node.groupIndex,
      path: node.path || [],
    })
  );
}

function onDragOver(event, node) {
  if (node.virtualGroup || node.duplicateNode) {
    return;
  }
  const types = event.dataTransfer.types;
  if (node.virtualRoot || node.configuredRoot) {
    if (types.includes("application/x-aihd-resources")) {
      event.preventDefault();
      dragState.targetId = node.id;
      dragState.mode = "target";
      event.dataTransfer.dropEffect = "move";
      scheduleDragExpand(node);
    }
    return;
  }
  if (types.includes("application/x-aihd-resources")) {
    event.preventDefault();
    dragState.targetId = node.id;
    dragState.mode = "target";
    event.dataTransfer.dropEffect = "move";
    scheduleDragExpand(node);
  } else if (types.includes("application/x-aihd-tree")) {
    event.preventDefault();
    const rect = event.currentTarget.getBoundingClientRect();
    dragState.targetId = node.id;
    dragState.mode =
      event.clientY < rect.top + rect.height / 2 ? "before" : "after";
    event.dataTransfer.dropEffect = "move";
    clearDragExpandTimer();
  }
}

function onDragLeave(node) {
  if (dragState.targetId === node.id) {
    dragState.targetId = "";
    dragState.mode = "";
    clearDragExpandTimer();
  }
}

async function onDrop(event, node) {
  event.preventDefault();
  const mode = dragState.targetId === node.id ? dragState.mode : "after";
  dragState.targetId = "";
  dragState.mode = "";
  clearDragExpandTimer();
  if (node.virtualGroup || node.duplicateNode) {
    return;
  }
  const types = event.dataTransfer.types;
  if (node.virtualRoot || node.configuredRoot) {
    if (types.includes("application/x-aihd-resources")) {
      const ids = JSON.parse(
        event.dataTransfer.getData("application/x-aihd-resources")
      );
      await moveResourcesToCategoryNode(ids, node);
    }
    return;
  }
  if (types.includes("application/x-aihd-resources")) {
    const ids = JSON.parse(
      event.dataTransfer.getData("application/x-aihd-resources")
    );
    await moveResourcesToCategoryNode(ids, node);
  } else if (types.includes("application/x-aihd-tree")) {
    const source = JSON.parse(
      event.dataTransfer.getData("application/x-aihd-tree")
    );
    await treeOperation({
      operation: "move-node",
      groupIndex: source.groupIndex,
      path: source.path || [],
      targetGroupIndex: node.groupIndex,
      targetPath: node.path || [],
      after: mode === "after",
    });
  }
}

function openSelectedNodeProcessing() {
  const node = artworkState.nodes.get(artworkState.selectedNodeId) || artworkState.tree;
  openProcessingModalForNode(node);
}

const selectedNodeHasProcessing = computed(() => {
  const node = artworkState.nodes.get(artworkState.selectedNodeId) || artworkState.tree;
  if (!node || node.virtualRoot || node.configuredRoot || node.id === "root") {
    return studioState.hasProcessingConfig;
  }
  return Boolean(node.processing);
});

function openNodeMenu(event, node) {
  menu.x = event.clientX;
  menu.y = event.clientY;
  if (node.virtualGroup) {
    menu.items = [
      { key: "auto", label: t("tree.autoManagedMenu"), disabled: true },
    ];
    menu.open = true;
    return;
  }
  if (node.virtualRoot || node.configuredRoot) {
    menu.items = [
      {
        key: "add-dir",
        label: t("tree.menuAddDir"),
        action: () => promptAddGroup(),
      },
      {
        key: "rename-root",
        label: t("tree.menuRename"),
        action: () =>
          promptTreeName({
            title: t("tree.dialogRenameRootTitle"),
            label: t("tree.dialogRenameRootLabel"),
            value: node.name,
            confirmText: t("common.rename"),
            busyText: t("common.renaming"),
            payload: (name) => ({ operation: "rename-root", name }),
          }),
      },
      { type: "separator", key: "sep-root-proc" },
      {
        key: "root-processing",
        label: studioState.hasProcessingConfig
          ? t("processing.menuPlanActive")
          : t("processing.menuPlan"),
        action: () => openProcessingModalForNode(node),
      },
    ];
    menu.open = true;
    return;
  }

  const path = node.path || [];
  const activeAlgorithm = node.skipGeneration
    ? "none"
    : node.algorithm || "realesrgan";
  const options = [
    { value: "none", label: t("tree.schemeSkip"), installed: true },
    ...(artworkState.schemes || []).map((scheme) => ({
      value: scheme.algorithm,
      label: scheme.name,
      installed: Boolean(scheme.installed),
      description: scheme.summary,
      status: scheme.status,
    })),
  ];

  const items = [
    {
      key: "add-folder",
      label: t("tree.menuAddDir"),
      action: () =>
        promptTreeName({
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
        }),
    },
    {
      key: "rename",
      label: t("tree.menuRename"),
      action: () =>
        promptTreeName({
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
        }),
    },
    { type: "separator", key: "sep-1" },
    { type: "label", key: "lbl-scheme", label: t("tree.menuSchemeHeading") },
  ];

  for (const opt of options) {
    items.push({
      key: `alg-${opt.value}`,
      label: opt.installed
        ? opt.label
        : t("tree.schemeNotInstalledSuffix", { label: opt.label }),
      disabled: !opt.installed,
      active: activeAlgorithm === opt.value,
      title: opt.installed
        ? opt.description || opt.label
        : opt.status || t("tree.installInQtHint"),
      action: () =>
        treeOperation({
          operation: "algorithm",
          groupIndex: node.groupIndex,
          path,
          algorithm: opt.value,
        }),
    });
  }

  if ((artworkState.schemes || []).some((scheme) => !scheme.installed)) {
    items.push({
      key: "install-hint",
      label: t("tree.installInQtHint"),
      disabled: true,
    });
  }

  items.push(
    { type: "separator", key: "sep-proc" },
    {
      key: "node-processing",
      label: node.processing
        ? t("processing.menuNodeActive")
        : t("processing.menuNode"),
      action: () => openProcessingModalForNode(node),
    },
    { type: "separator", key: "sep-2" },
    {
      key: "delete",
      label: t("tree.menuDelete"),
      danger: true,
      action: () => showTreeDeleteDialog(node),
    }
  );
  menu.items = items;
  menu.open = true;
}

function openEmptyMenu(event) {
  if (event.target.closest(".tree-row")) {
    return;
  }
  event.preventDefault();
  menu.x = event.clientX;
  menu.y = event.clientY;
  menu.items = [
    {
      key: "add-group",
      label: t("tree.menuAddGroup"),
      action: () => promptAddGroup(),
    },
  ];
  menu.open = true;
}

function measureColWidths() {
  const result = {};
  if (!tableRef.value) return result;
  for (const cell of tableRef.value.querySelectorAll("[data-tree-column]")) {
    result[cell.dataset.treeColumn] = cell.getBoundingClientRect().width;
  }
  return result;
}

function beginColResize(col, event) {
  if (event.button !== 0) return;
  event.preventDefault();
  const idx = TREE_COLS.indexOf(col);
  if (idx < 0 || idx + 1 >= TREE_COLS.length) return;
  const startWidths = measureColWidths();
  colResize = { col, idx, startX: event.clientX, startWidths };
  artworkState.treeColumns.weights = { ...startWidths };
  event.currentTarget.setPointerCapture(event.pointerId);
  document.body.classList.add("tree-column-resizing");
}

function moveColResize(event) {
  if (!colResize) return;
  const prev = TREE_COLS[colResize.idx];
  const next = TREE_COLS[colResize.idx + 1];
  const combined = colResize.startWidths[prev] + colResize.startWidths[next];
  if (combined < TREE_MINS[prev] + TREE_MINS[next]) return;
  const nextPrev = Math.min(
    combined - TREE_MINS[next],
    Math.max(
      TREE_MINS[prev],
      colResize.startWidths[prev] + event.clientX - colResize.startX
    )
  );
  artworkState.treeColumns.weights[prev] = nextPrev;
  artworkState.treeColumns.weights[next] = combined - nextPrev;
}

function endColResize(event) {
  if (!colResize) return;
  if (event.currentTarget.hasPointerCapture?.(event.pointerId)) {
    event.currentTarget.releasePointerCapture(event.pointerId);
  }
  colResize = null;
  document.body.classList.remove("tree-column-resizing");
  emit("layout-save");
}

function keyResizeCol(col, event) {
  if (event.key !== "ArrowLeft" && event.key !== "ArrowRight") return;
  event.preventDefault();
  const idx = TREE_COLS.indexOf(col);
  if (idx < 0 || idx + 1 >= TREE_COLS.length) return;
  const prev = TREE_COLS[idx];
  const next = TREE_COLS[idx + 1];
  const widths = measureColWidths();
  const delta = event.key === "ArrowRight" ? 16 : -16;
  const combined = widths[prev] + widths[next];
  if (combined < TREE_MINS[prev] + TREE_MINS[next]) return;
  const nextPrev = Math.min(
    combined - TREE_MINS[next],
    Math.max(TREE_MINS[prev], widths[prev] + delta)
  );
  artworkState.treeColumns.weights = { ...widths };
  artworkState.treeColumns.weights[prev] = nextPrev;
  artworkState.treeColumns.weights[next] = combined - nextPrev;
  emit("layout-save");
}

function syncScrollbar() {
  if (!tableRef.value || !scrollRef.value) return;
  const width = Math.max(
    0,
    scrollRef.value.offsetWidth - scrollRef.value.clientWidth
  );
  tableRef.value.style.setProperty("--tree-scrollbar-width", `${width}px`);
}

function scrollNodeIntoView(nodeId) {
  if (!nodeId || !scrollRef.value) return;
  const row = scrollRef.value.querySelector(
    `[data-node-id="${CSS.escape(nodeId)}"]`
  );
  if (!row) return;
  const containerRect = scrollRef.value.getBoundingClientRect();
  const rowRect = row.getBoundingClientRect();
  if (containerRect.height <= 0) {
    row.scrollIntoView({ block: "nearest" });
    return;
  }
  if (rowRect.top < containerRect.top) {
    scrollRef.value.scrollTop -= containerRect.top - rowRect.top;
  } else if (rowRect.bottom > containerRect.bottom) {
    scrollRef.value.scrollTop += rowRect.bottom - containerRect.bottom;
  }
}

function getScrollTop() {
  return Math.max(0, Math.round(scrollRef.value?.scrollTop || 0));
}

function setScrollTop(value) {
  if (scrollRef.value && value !== null && value !== undefined && value > 0) {
    scrollRef.value.scrollTop = value;
  }
}

watch(visibleTreeRows, () => {
  requestAnimationFrame(syncScrollbar);
});

onMounted(() => {
  window.addEventListener("resize", syncScrollbar);
  requestAnimationFrame(syncScrollbar);
});

onBeforeUnmount(() => {
  clearDragExpandTimer();
  window.removeEventListener("resize", syncScrollbar);
});

defineExpose({
  scrollNodeIntoView,
  syncScrollbar,
  getScrollTop,
  setScrollTop,
});
</script>

<template>
  <StudioPanel
    tag="aside"
    panel-class="tree-panel"
    :title="t('tree.heading')"
    :count="treeCountText"
  >
    <template #controls>
      <div class="panel-controls tree-controls">
        <SearchBox
          :model-value="artworkState.treeSearch"
          input-id="tree-search"
          box-class="tree-search-field"
          min-width="140px"
          :placeholder="t('tree.searchPlaceholder')"
          @update:model-value="onSearchInput"
        />
        <div class="panel-toolbar tree-toolbar">
          <button
            id="generate-selected"
            class="button primary compact generate-category-button"
            type="button"
            :disabled="generateDisabled"
            :title="generateTitle"
            @click="startGeneration"
          >
            <Play class="button-icon" :size="14" aria-hidden="true" />
            <span>{{ generateLabel }}</span>
          </button>
          <button
            id="expand-tree-button"
            class="button secondary compact tree-expand-button"
            type="button"
            :disabled="searching"
            :title="t('tree.expandAllTitle')"
            :aria-label="t('tree.expandAllTitle')"
            @click="expandAllTreeNodes"
          >
            <ChevronsDown class="button-icon" :size="14" aria-hidden="true" />
            <span>{{ t("tree.expandAll") }}</span>
          </button>
          <button
            id="collapse-tree-button"
            class="button secondary compact tree-expand-button"
            type="button"
            :disabled="searching"
            :title="t('tree.collapseAllTitle')"
            :aria-label="t('tree.collapseAllTitle')"
            @click="collapseAllTreeNodes"
          >
            <ChevronsUp class="button-icon" :size="14" aria-hidden="true" />
            <span>{{ t("tree.collapseAll") }}</span>
          </button>
          <button
            id="add-group-button"
            class="icon-button"
            type="button"
            :title="t('tree.addGroupTitle')"
            :aria-label="t('tree.addGroupTitle')"
            @click="promptAddGroup"
          >
            <FolderPlus class="button-icon" :size="14" aria-hidden="true" />
          </button>
          <button
            id="save-tree-button"
            class="icon-button"
            type="button"
            :title="t('tree.saveTreeTitle')"
            :aria-label="t('tree.saveTreeTitle')"
            @click="treeOperation({ operation: 'save' })"
          >
            <Save class="button-icon" :size="14" aria-hidden="true" />
          </button>
          <button
            id="tree-processing-button"
            class="icon-button"
            :class="{ 'is-active': selectedNodeHasProcessing }"
            type="button"
            :title="t('processing.toolbarTreeTitle')"
            :aria-label="t('processing.toolbarTreeTitle')"
            @click="openSelectedNodeProcessing"
          >
            <SlidersHorizontal class="button-icon" :size="14" aria-hidden="true" />
          </button>
        </div>
      </div>
    </template>

    <div
      id="tree-table"
      ref="tableRef"
      class="tree-table"
      :style="treeTableStyle"
    >
      <div class="tree-table-header" role="row">
        <span class="tree-header-cell" data-tree-column="name" role="columnheader">
          <span>{{ t("tree.colName") }}</span>
          <span
            class="tree-column-resizer"
            role="separator"
            :aria-label="t('tree.resizeCategoryCol')"
            aria-orientation="vertical"
            tabindex="0"
            @pointerdown="beginColResize('name', $event)"
            @pointermove="moveColResize"
            @pointerup="endColResize"
            @pointercancel="endColResize"
            @keydown="keyResizeCol('name', $event)"
          />
        </span>
        <span class="tree-header-cell" data-tree-column="scheme" role="columnheader">
          <span>{{ t("tree.colScheme") }}</span>
          <span
            class="tree-column-resizer"
            role="separator"
            :aria-label="t('tree.resizeSchemeCol')"
            aria-orientation="vertical"
            tabindex="0"
            @pointerdown="beginColResize('scheme', $event)"
            @pointermove="moveColResize"
            @pointerup="endColResize"
            @pointercancel="endColResize"
            @keydown="keyResizeCol('scheme', $event)"
          />
        </span>
        <span class="tree-header-cell tree-number" data-tree-column="total" role="columnheader">
          <span>{{ t("tree.colTotal") }}</span>
        </span>
      </div>

      <div
        id="tree"
        ref="scrollRef"
        class="tree-scroll"
        role="tree"
        @scroll.passive="emit('view-state-save')"
        @contextmenu="openEmptyMenu"
      >
        <div
          v-for="{ node, depth } in visibleTreeRows"
          :key="node.id"
          class="tree-row"
          :class="{
            active: node.id === artworkState.selectedNodeId,
            'is-builtin': isBuiltInCategoryNode(node),
            'drop-target': dragState.targetId === node.id && dragState.mode === 'target',
            'drop-before': dragState.targetId === node.id && dragState.mode === 'before',
            'drop-after': dragState.targetId === node.id && dragState.mode === 'after',
          }"
          role="treeitem"
          tabindex="0"
          :draggable="!node.virtualRoot && !node.configuredRoot && !node.virtualGroup"
          :data-node-id="node.id"
          @click="selectTreeNode(node.id)"
          @keydown="onRowKeyDown($event, node)"
          @contextmenu.prevent.stop="openNodeMenu($event, node)"
          @dragstart="onDragStart($event, node)"
          @dragover="onDragOver($event, node)"
          @dragleave="onDragLeave(node)"
          @drop="onDrop($event, node)"
        >
          <span
            class="tree-main tree-cell"
            :style="{ paddingLeft: `${5 + Math.max(0, depth - 1) * 10}px` }"
          >
            <input
              type="checkbox"
              class="tree-check"
              :class="nodeCheckMeta(node).stateClass"
              :checked="nodeCheckMeta(node).checked"
              :indeterminate="nodeCheckMeta(node).indeterminate"
              :disabled="nodeCheckMeta(node).disabled"
              :title="nodeCheckMeta(node).title"
              @click.stop="setNodeSelection(node, $event.target.checked)"
            >
            <span
              class="tree-toggle"
              @click.stop="toggleTreeNodeExpanded(node.id)"
            >
              {{
                node.children?.length
                  ? (searching || artworkState.expanded.has(node.id) ? "v" : ">")
                  : ""
              }}
            </span>
            <span
              class="tree-name"
              :title="nodeNameTooltip(node)"
            >
              {{ nodeDisplayName(node) }}
            </span>
          </span>
          <span class="tree-scheme tree-cell" :title="schemeSummary(node)">
            {{ schemeSummary(node) }}
          </span>
          <span
            class="tree-attribute tree-number tree-cell"
            :title="
              node.duplicateNode
                ? t('tree.duplicateTotalTooltip', {
                  total: node.totalCount || 0,
                })
                : t('tree.totalTooltip', {
                  generated: node.generatedCount || 0,
                  total: node.totalCount || 0,
                })
            "
          >
            {{
              node.duplicateNode
                ? (node.totalCount || 0)
                : `${node.generatedCount || 0}/${node.totalCount || 0}`
            }}
          </span>
        </div>

        <div v-if="searching && visibleTreeRows.length === 0" class="tree-empty">
          {{ t("tree.emptySearch") }}
        </div>
      </div>
    </div>

    <ContextMenu
      :open="menu.open"
      :x="menu.x"
      :y="menu.y"
      :items="menu.items"
      @close="menu.open = false"
    />
  </StudioPanel>
</template>
