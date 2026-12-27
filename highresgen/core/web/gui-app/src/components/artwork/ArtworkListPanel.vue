<script setup>
import { computed, onBeforeUnmount, onMounted, reactive, ref, watch } from "vue";
import {
  Eraser,
  Film,
  Image as ImageIcon,
  Images,
  ListChecks,
  SlidersHorizontal,
} from "@lucide/vue";
import { t } from "../../lib/i18n.js";
import { formatGeneratedUpdatedAt } from "../../lib/format.js";
import { handleApiError, studioState } from "../../stores/studioStore.js";
import {
  artworkState,
  clearSelectedResources,
  duplicateNodeDisplayName,
  formatResourceSeedCell,
  isDuplicateNodeSelected,
  isFileStructureRoot,
  openMoveResourcesModal,
  openProcessingModalForResources,
  queueResourceMetadata,
  resourceMappingNames,
  resourceStateLabel,
  resourceTypeKind,
  runAutoDetectAnimations,
  runResourceCommand,
  selectAllVisibleRows,
  selectedRowResources,
  selectResourceRow,
  selectVisibleResources,
  setFileStatusFilter,
  setSearchQuery,
  showRowSelectionPreview,
  syncTreeToResource,
  toggleResource,
  visibleResources,
} from "../../stores/artworkStore.js";
import StudioPanel from "../common/StudioPanel.vue";
import SearchBox from "../common/SearchBox.vue";
import ContextMenu from "../common/ContextMenu.vue";

const emit = defineEmits(["layout-save", "view-state-save"]);

const tableRef = ref(null);
const listRef = ref(null);

const FILE_COLS = [
  "name",
  "path",
  "type",
  "resolution",
  "frames",
  "seed",
  "mapping",
  "state",
  "updated",
];
const FILE_MINS = {
  name: 70,
  path: 80,
  type: 76,
  resolution: 54,
  frames: 52,
  seed: 66,
  mapping: 65,
  state: 50,
  updated: 92,
};
const DUP_FILE_COLS = [
  "name",
  "path",
  "type",
  "resolution",
  "frames",
  "conflictPath",
];
const DUP_FILE_MINS = {
  name: 70,
  path: 100,
  type: 76,
  resolution: 54,
  frames: 52,
  conflictPath: 120,
};
let colResize = null;

const isDuplicateMode = computed(() => isDuplicateNodeSelected.value);

const menu = reactive({
  open: false,
  x: 0,
  y: 0,
  items: [],
});

const fileTableStyle = computed(() => {
  if (isDuplicateMode.value) {
    const w = artworkState.duplicateFileColumns.weights;
    return {
      "--dup-name-weight": `${w.name}fr`,
      "--dup-path-weight": `${w.path}fr`,
      "--dup-type-weight": `${w.type}fr`,
      "--dup-resolution-weight": `${w.resolution}fr`,
      "--dup-frames-weight": `${w.frames}fr`,
      "--dup-conflict-weight": `${w.conflictPath}fr`,
    };
  }
  const w = artworkState.fileColumns.weights;
  return {
    "--file-name-weight": `${w.name}fr`,
    "--file-path-weight": `${w.path}fr`,
    "--file-type-weight": `${w.type}fr`,
    "--file-resolution-weight": `${w.resolution}fr`,
    "--file-frames-weight": `${w.frames}fr`,
    "--file-seed-weight": `${w.seed}fr`,
    "--file-mapping-weight": `${w.mapping}fr`,
    "--file-state-weight": `${w.state}fr`,
    "--file-updated-weight": `${w.updated}fr`,
  };
});

const statusLabels = computed(() => ({
  all: t("files.statusAll"),
  generated: t("files.statusGenerated"),
  ungenerated: t("files.statusUngenerated"),
}));

const activeStatusLabel = computed(
  () => statusLabels.value[artworkState.fileStatusFilter] || ""
);

const fileCountText = computed(() => {
  if (isDuplicateMode.value) {
    return t("files.countLabel", { count: visibleResources.value.length });
  }
  return artworkState.fileStatusFilter === "all"
    ? t("files.countLabel", { count: visibleResources.value.length })
    : t("files.countFilteredLabel", {
      count: visibleResources.value.length,
      status: activeStatusLabel.value,
    });
});

const selectionSummaryText = computed(() => {
  if (isDuplicateMode.value) {
    return t("files.duplicateCountSummary", {
      count: visibleResources.value.length,
    });
  }
  const rowCount = artworkState.selectedRowIds.size;
  return rowCount > 1
    ? t("files.selectedSummaryWithRows", {
      rows: rowCount,
      count: artworkState.selectedIds.size,
    })
    : t("files.selectedSummary", { count: artworkState.selectedIds.size });
});

function treeNodeLabel(node) {
  if (!node) return "";
  if (node.duplicateNode) return duplicateNodeDisplayName(node);
  if (isFileStructureRoot(node)) return t("tree.fileStructure");
  return node.name || "";
}

function treeNodePath(nodeId) {
  const parts = [];
  const visited = new Set();
  let cursor = nodeId;
  while (cursor && !visited.has(cursor)) {
    visited.add(cursor);
    const node = artworkState.nodes.get(cursor);
    if (!node || node.id === "root" || node.virtualRoot) {
      break;
    }
    const label = treeNodeLabel(node);
    if (label) {
      parts.unshift(label);
    }
    cursor = artworkState.parents.get(cursor);
  }
  return parts.join(" / ");
}

const subtleNodeLabel = computed(() => {
  void artworkState.treeVersion;
  const nodeLabel = treeNodePath(artworkState.selectedNodeId);
  if (artworkState.search) {
    return t("files.searchHeader", { query: artworkState.search });
  }
  if (isDuplicateMode.value) {
    return nodeLabel;
  }
  return artworkState.fileStatusFilter === "all"
    ? nodeLabel
    : t("files.nodeFilteredHeader", {
      node: nodeLabel,
      status: activeStatusLabel.value,
    });
});

const autoDetectDisabled = computed(() =>
  artworkState.autoDetectingAnimations
  || studioState.generation.running
  || artworkState.reloading
  || !artworkState.tree
);

const emptyMessage = computed(() => {
  if (artworkState.search) {
    return t("files.emptySearch");
  }
  if (isDuplicateMode.value) {
    return t("files.emptyDuplicates");
  }
  if (artworkState.fileStatusFilter === "all") {
    return t("files.emptyCategory");
  }
  return t("files.emptyFiltered", { status: activeStatusLabel.value });
});

function conflictPathTitle(resource) {
  if (!resource?.conflictPath) {
    return "";
  }
  return t("files.conflictPathTooltip", {
    path: resource.conflictPath,
    resourcePath: resource.resourcePath || "",
  });
}

function fileCheckMeta(resource) {
  const selected = artworkState.selectedIds.has(resource.id);
  const checked = Boolean(resource.generated || selected);
  const disabled = !resource.selectable;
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

  let title = t("files.checkSelectable");
  if (resource.generated) {
    title = t("files.checkGenerated");
  } else if (resource.hasGeneratedFiles && !resource.selectable) {
    title = t("files.checkPartialUnavailable");
  } else if (resource.unavailable) {
    title = t("files.checkDisabledDirect");
  } else if (resource.excluded) {
    title = t("files.checkDisabledSkip");
  } else if (resource.hasGeneratedFiles) {
    title = selected ? t("files.checkSelectedFill") : t("files.checkPartialFill");
  } else if (selected) {
    title = t("files.checkAllSelected");
  }

  return {
    checked,
    disabled,
    stateClass: `check-state-${checkState}`,
    title,
  };
}

function typeMeta(resource) {
  const kind = resourceTypeKind(resource);
  if (kind === "animation") {
    return {
      kind,
      label: t("files.typeAnimation"),
      title: t("files.typeAnimationTitle"),
    };
  }
  if (kind === "packed") {
    return {
      kind,
      label: t("files.typeAtlas"),
      title: t("files.typeAtlasTitle"),
    };
  }
  return {
    kind,
    label: t("files.typeImage"),
    title: t("files.typeImageTitle"),
  };
}

function formatResolution(resource) {
  if (!resource.metadataLoaded) return "…";
  if (!resource.metadataAvailable) return "-";
  return `${resource.width}×${resource.height}`;
}

function resolutionTitle(resource) {
  if (!resource.metadataLoaded) return t("files.resolutionLoading");
  if (!resource.metadataAvailable) return t("files.resolutionUnavailable");
  return t("files.resolutionValue", {
    width: resource.width,
    height: resource.height,
  });
}

function formatFrames(resource) {
  if (!resource.metadataLoaded) return "…";
  if (!resource.metadataAvailable) return "-";
  return String(Math.max(1, Number(resource.frameCount || 1)));
}

function framesTitle(resource) {
  if (!resource.metadataLoaded) return t("files.framesLoading");
  if (!resource.metadataAvailable) return t("files.framesUnavailable");
  return t("files.framesValue", {
    count: Math.max(1, Number(resource.frameCount || 1)),
  });
}

function formatUpdated(resource) {
  return resource?.hasGeneratedFiles
    ? formatGeneratedUpdatedAt(resource.generatedUpdatedAt)
    : "";
}

function updatedTitle(resource) {
  const formatted = formatUpdated(resource);
  return formatted
    ? t("files.updatedTooltip", { time: formatted })
    : t("files.updatedNone");
}

function onRowClick(event, resource) {
  selectResourceRow(resource.id, {
    toggle: event.ctrlKey || event.metaKey,
    range: event.shiftKey,
  });
  listRef.value?.focus({ preventScroll: true });
}

function onRowDragStart(event, resource) {
  if (isDuplicateMode.value || resource.duplicate) {
    event.preventDefault();
    return;
  }
  const ids = artworkState.selectedRowIds.has(resource.id)
    ? selectedRowResources().map((candidate) => candidate.id)
    : [resource.id];
  event.dataTransfer.effectAllowed = "move";
  event.dataTransfer.setData("application/x-aihd-resources", JSON.stringify(ids));
  if (ids.length > 1) {
    const badge = document.createElement("div");
    badge.className = "drag-count-badge";
    badge.textContent = t("preview.multiDragBadgeMulti", { count: ids.length });
    document.body.append(badge);
    event.dataTransfer.setDragImage(badge, 18, 18);
    requestAnimationFrame(() => badge.remove());
  }
}

function openResourceMenu(event, resource) {
  if (!artworkState.selectedRowIds.has(resource.id)) {
    artworkState.selectedRowIds = new Set([resource.id]);
    artworkState.selectionAnchorId = resource.id;
    artworkState.currentId = resource.id;
    syncTreeToResource(resource.id, { scroll: false });
    artworkState.filesVersion += 1;
    showRowSelectionPreview();
  } else if (artworkState.currentId !== resource.id) {
    artworkState.currentId = resource.id;
    syncTreeToResource(resource.id, { scroll: false });
    artworkState.filesVersion += 1;
  } else {
    syncTreeToResource(resource.id, { scroll: false });
  }

  if (resource.duplicate) {
    menu.x = event.clientX;
    menu.y = event.clientY;
    menu.items = [
      {
        key: "locate-conflict",
        label: t("files.menuLocateEffective"),
        disabled: !resource.conflictResourceId,
        action: () =>
          runResourceCommand(resource.id, "locate-conflict").catch(handleApiError),
      },
      { type: "separator", key: "sep-dup" },
      {
        key: "copy-path",
        label: t("files.menuCopyPath"),
        action: () =>
          runResourceCommand(resource.id, "copy-path").catch(handleApiError),
      },
      {
        key: "copy-conflict-path",
        label: t("files.menuCopyConflictPath"),
        disabled: !resource.conflictPath,
        action: () =>
          runResourceCommand(resource.id, "copy-conflict-path").catch(handleApiError),
      },
    ];
    menu.open = true;
    return;
  }

  const selectedRows = selectedRowResources();
  const mappingNames = resourceMappingNames(resource);
  const items = [];

  if (mappingNames.length === 0) {
    items.push({
      key: "jump-none",
      label: t("files.menuJumpMapping"),
      title: t("files.menuJumpMappingNoneTitle"),
      disabled: true,
    });
  } else if (mappingNames.length === 1) {
    const name = mappingNames[0];
    items.push({
      key: `jump-${name}`,
      label: t("files.menuJumpMappingOne", { name }),
      title: t("files.menuJumpMappingTitle", { name }),
      action: () =>
        runResourceCommand(resource.id, "jump-mapping", { mappingName: name })
          .catch(handleApiError),
    });
  } else {
    items.push({
      type: "label",
      key: "jump-lbl",
      label: t("files.menuJumpMapping"),
    });
    for (const name of mappingNames) {
      items.push({
        key: `jump-${name}`,
        label: name,
        title: t("files.menuJumpMappingTitle", { name }),
        action: () =>
          runResourceCommand(resource.id, "jump-mapping", { mappingName: name })
            .catch(handleApiError),
      });
    }
  }

  const allAnimation =
    selectedRows.length > 0
    && selectedRows.every((candidate) => Boolean(candidate.animation));
  const allImage =
    selectedRows.length > 0
    && selectedRows.every((candidate) => !candidate.animation);

  items.push(
    { type: "separator", key: "sep-move" },
    {
      key: "move-to-category",
      label: selectedRows.length > 1
        ? t("files.menuMoveToCategoryMulti", { count: selectedRows.length })
        : t("files.menuMoveToCategory"),
      disabled: selectedRows.length === 0,
      action: () =>
        openMoveResourcesModal(selectedRows.map((candidate) => candidate.id)),
    },
    { type: "separator", key: "sep-1" },
    { type: "label", key: "lbl-type", label: t("files.menuResourceType") },
    {
      key: "set-animation",
      label: t("files.menuSetAnimation"),
      disabled: selectedRows.length === 0,
      active: allAnimation,
      action: () =>
        runResourceCommand(resource.id, "set-animation").catch(handleApiError),
    },
    {
      key: "set-image",
      label: t("files.menuSetImage"),
      disabled: selectedRows.length === 0,
      active: allImage,
      action: () =>
        runResourceCommand(resource.id, "set-image").catch(handleApiError),
    },
    {
      key: "set-seed",
      label: t("files.menuSetSeed"),
      disabled: selectedRows.length === 0,
      action: () =>
        runResourceCommand(resource.id, "set-seed").catch(handleApiError),
    },
    {
      key: "set-processing",
      label: selectedRows.length > 1
        ? t("processing.menuResourcesBatch", { count: selectedRows.length })
        : (resource.processing
          ? t("processing.menuResourceActive")
          : t("processing.menuResource")),
      disabled: selectedRows.length === 0,
      action: () => openProcessingModalForResources(selectedRows),
    },
    { type: "separator", key: "sep-2" },
    {
      key: "clear-selection",
      label: t("files.menuClearSelection"),
      disabled: artworkState.selectedIds.size === 0,
      action: () =>
        runResourceCommand(resource.id, "clear-selection").catch(handleApiError),
    },
    {
      key: "open-directory",
      label: t("files.menuOpenDirectory"),
      disabled: !resource.hasGeneratedFiles,
      action: () =>
        runResourceCommand(resource.id, "open-directory").catch(handleApiError),
    },
    {
      key: "delete-generated",
      label: t("files.menuDeleteGenerated"),
      danger: true,
      disabled: !selectedRows.some((candidate) => candidate.hasGeneratedFiles),
      action: () =>
        runResourceCommand(resource.id, "delete-generated").catch(handleApiError),
    },
    {
      key: "copy-path",
      label: t("files.menuCopyPath"),
      action: () =>
        runResourceCommand(resource.id, "copy-path").catch(handleApiError),
    }
  );

  menu.x = event.clientX;
  menu.y = event.clientY;
  menu.items = items;
  menu.open = true;
}

function onListKeyDown(event) {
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
    if (!artworkState.currentId) return;
    event.preventDefault();
    selectResourceRow(artworkState.currentId, { toggle: true });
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
  if (!navigationKeys.has(key)) return;
  event.preventDefault();
  const resources = visibleResources.value;
  if (!resources.length) return;
  let index = resources.findIndex(
    (resource) => resource.id === artworkState.currentId
  );
  if (index < 0) index = 0;
  const pageSize = Math.max(
    1,
    Math.floor((listRef.value?.clientHeight || 340) / 34)
  );
  let nextIndex = index;
  if (key === "ArrowUp") nextIndex = Math.max(0, index - 1);
  else if (key === "ArrowDown") nextIndex = Math.min(resources.length - 1, index + 1);
  else if (key === "Home") nextIndex = 0;
  else if (key === "End") nextIndex = resources.length - 1;
  else if (key === "PageUp") nextIndex = Math.max(0, index - pageSize);
  else if (key === "PageDown") nextIndex = Math.min(resources.length - 1, index + pageSize);

  const targetId = resources[nextIndex].id;
  if (targetId === artworkState.currentId) return;

  if (event.shiftKey) {
    selectResourceRow(targetId, { range: true });
  } else if (ctrl) {
    artworkState.currentId = targetId;
    syncTreeToResource(targetId);
    artworkState.filesVersion += 1;
    scrollRowIntoView(targetId);
    showRowSelectionPreview();
    emit("view-state-save");
  } else {
    selectResourceRow(targetId);
  }
}

function measureColWidths() {
  const result = {};
  if (!tableRef.value) return result;
  for (const cell of tableRef.value.querySelectorAll("[data-file-column]")) {
    result[cell.dataset.fileColumn] = cell.getBoundingClientRect().width;
  }
  return result;
}

function activeColumnConfig() {
  if (isDuplicateMode.value) {
    return {
      cols: DUP_FILE_COLS,
      mins: DUP_FILE_MINS,
      bucket: artworkState.duplicateFileColumns,
    };
  }
  return {
    cols: FILE_COLS,
    mins: FILE_MINS,
    bucket: artworkState.fileColumns,
  };
}

function beginColResize(col, event) {
  if (event.button !== 0) return;
  event.preventDefault();
  const { cols, bucket } = activeColumnConfig();
  const idx = cols.indexOf(col);
  if (idx < 0 || idx + 1 >= cols.length) return;
  const startWidths = measureColWidths();
  colResize = { col, idx, startX: event.clientX, startWidths, cols, bucket };
  bucket.weights = { ...startWidths };
  event.currentTarget.setPointerCapture(event.pointerId);
  document.body.classList.add("file-column-resizing");
}

function moveColResize(event) {
  if (!colResize) return;
  const { mins } = activeColumnConfig();
  const prev = colResize.cols[colResize.idx];
  const next = colResize.cols[colResize.idx + 1];
  const combined = colResize.startWidths[prev] + colResize.startWidths[next];
  if (combined < mins[prev] + mins[next]) return;
  const nextPrev = Math.min(
    combined - mins[next],
    Math.max(
      mins[prev],
      colResize.startWidths[prev] + event.clientX - colResize.startX
    )
  );
  colResize.bucket.weights[prev] = nextPrev;
  colResize.bucket.weights[next] = combined - nextPrev;
}

function endColResize(event) {
  if (!colResize) return;
  if (event.currentTarget.hasPointerCapture?.(event.pointerId)) {
    event.currentTarget.releasePointerCapture(event.pointerId);
  }
  colResize = null;
  document.body.classList.remove("file-column-resizing");
  emit("layout-save");
}

function keyResizeCol(col, event) {
  if (event.key !== "ArrowLeft" && event.key !== "ArrowRight") return;
  event.preventDefault();
  const { cols, mins, bucket } = activeColumnConfig();
  const idx = cols.indexOf(col);
  if (idx < 0 || idx + 1 >= cols.length) return;
  const prev = cols[idx];
  const next = cols[idx + 1];
  const widths = measureColWidths();
  const delta = event.key === "ArrowRight" ? 16 : -16;
  const combined = widths[prev] + widths[next];
  if (combined < mins[prev] + mins[next]) return;
  const nextPrev = Math.min(
    combined - mins[next],
    Math.max(mins[prev], widths[prev] + delta)
  );
  bucket.weights = { ...widths };
  bucket.weights[prev] = nextPrev;
  bucket.weights[next] = combined - nextPrev;
  emit("layout-save");
}

function syncScrollbar() {
  if (!tableRef.value || !listRef.value) return;
  const width = Math.max(
    0,
    listRef.value.offsetWidth - listRef.value.clientWidth
  );
  tableRef.value.style.setProperty("--file-scrollbar-width", `${width}px`);
}

function scrollRowIntoView(id, { block = "nearest" } = {}) {
  if (!id || !listRef.value) return;
  const row = listRef.value.querySelector(
    `[data-resource-id="${CSS.escape(id)}"]`
  );
  row?.scrollIntoView({ block });
}

function getScrollTop() {
  return Math.max(0, Math.round(listRef.value?.scrollTop || 0));
}

function setScrollTop(value) {
  if (listRef.value && value !== null && value !== undefined && value > 0) {
    listRef.value.scrollTop = value;
  }
}

watch(
  visibleResources,
  (list) => {
    queueResourceMetadata(list);
    requestAnimationFrame(syncScrollbar);
  },
  { immediate: true }
);

onMounted(() => {
  window.addEventListener("resize", syncScrollbar);
  requestAnimationFrame(syncScrollbar);
});

onBeforeUnmount(() => {
  window.removeEventListener("resize", syncScrollbar);
});

defineExpose({
  scrollRowIntoView,
  syncScrollbar,
  getScrollTop,
  setScrollTop,
});
</script>

<template>
  <StudioPanel
    panel-class="files-panel"
    :title="t('files.heading')"
    :count="fileCountText"
    :summary="selectionSummaryText"
    :subtle="subtleNodeLabel"
  >
    <template #controls>
      <div class="panel-controls file-toolbar">
        <SearchBox
          :model-value="artworkState.search"
          input-id="search"
          min-width="180px"
          :placeholder="t('files.searchPlaceholder')"
          @update:model-value="setSearchQuery"
        />
        <div v-if="!isDuplicateMode" class="panel-toolbar file-toolbar-actions">
          <div
            id="file-status-filter"
            class="segmented file-status-filter"
            role="group"
            :aria-label="t('files.statusFilterAria')"
          >
            <button
              class="segment"
              :class="{ active: artworkState.fileStatusFilter === 'all' }"
              type="button"
              @click="setFileStatusFilter('all')"
            >
              {{ t("files.statusAll") }}
            </button>
            <button
              class="segment"
              :class="{ active: artworkState.fileStatusFilter === 'generated' }"
              type="button"
              @click="setFileStatusFilter('generated')"
            >
              {{ t("files.statusGenerated") }}
            </button>
            <button
              class="segment"
              :class="{ active: artworkState.fileStatusFilter === 'ungenerated' }"
              type="button"
              @click="setFileStatusFilter('ungenerated')"
            >
              {{ t("files.statusUngenerated") }}
            </button>
          </div>

          <button
            id="select-visible"
            class="button secondary compact"
            type="button"
            @click="selectVisibleResources"
          >
            <ListChecks class="button-icon" :size="14" aria-hidden="true" />
            <span>{{ t("files.selectVisible") }}</span>
          </button>
          <button
            id="clear-selection"
            class="button secondary compact"
            type="button"
            @click="clearSelectedResources"
          >
            <Eraser class="button-icon" :size="14" aria-hidden="true" />
            <span>{{ t("files.clearSelection") }}</span>
          </button>
          <button
            id="auto-detect-animations"
            class="button secondary compact"
            type="button"
            :disabled="autoDetectDisabled"
            :title="t('files.autoDetectTitle')"
            @click="runAutoDetectAnimations"
          >
            <Film class="button-icon" :size="14" aria-hidden="true" />
            <span>
              {{
                artworkState.autoDetectingAnimations
                  ? t("files.autoDetectBusy")
                  : t("files.autoDetect")
              }}
            </span>
          </button>
          <button
            id="list-processing-button"
            class="button secondary compact"
            type="button"
            :title="t('processing.toolbarListTitle')"
            @click="openProcessingModalForResources(selectedRowResources())"
          >
            <SlidersHorizontal class="button-icon" :size="14" aria-hidden="true" />
            <span>{{ t("processing.openButton") }}</span>
          </button>
        </div>
      </div>
    </template>

    <div
      id="file-table"
      ref="tableRef"
      class="file-table"
      :class="{ 'is-duplicate-mode': isDuplicateMode }"
      :style="fileTableStyle"
    >
      <div class="file-header">
        <span v-if="!isDuplicateMode" class="file-select-cell" aria-hidden="true" />
        <span class="file-header-cell" data-file-column="name">
          <span>{{ t("files.colFile") }}</span>
          <span
            class="file-column-resizer"
            role="separator"
            aria-orientation="vertical"
            tabindex="0"
            @pointerdown="beginColResize('name', $event)"
            @pointermove="moveColResize"
            @pointerup="endColResize"
            @pointercancel="endColResize"
            @keydown="keyResizeCol('name', $event)"
          />
        </span>
        <span class="file-header-cell" data-file-column="path">
          <span>{{ t("files.colPath") }}</span>
          <span
            class="file-column-resizer"
            role="separator"
            aria-orientation="vertical"
            tabindex="0"
            @pointerdown="beginColResize('path', $event)"
            @pointermove="moveColResize"
            @pointerup="endColResize"
            @pointercancel="endColResize"
            @keydown="keyResizeCol('path', $event)"
          />
        </span>
        <span class="file-header-cell" data-file-column="type">
          <span :title="t('files.colTypeTitle')">{{ t("files.colType") }}</span>
          <span
            class="file-column-resizer"
            role="separator"
            aria-orientation="vertical"
            tabindex="0"
            @pointerdown="beginColResize('type', $event)"
            @pointermove="moveColResize"
            @pointerup="endColResize"
            @pointercancel="endColResize"
            @keydown="keyResizeCol('type', $event)"
          />
        </span>
        <span class="file-header-cell" data-file-column="resolution">
          <span :title="t('files.colResolutionTitle')">{{ t("files.colResolution") }}</span>
          <span
            class="file-column-resizer"
            role="separator"
            aria-orientation="vertical"
            tabindex="0"
            @pointerdown="beginColResize('resolution', $event)"
            @pointermove="moveColResize"
            @pointerup="endColResize"
            @pointercancel="endColResize"
            @keydown="keyResizeCol('resolution', $event)"
          />
        </span>
        <span class="file-header-cell" data-file-column="frames">
          <span :title="t('files.colFramesTitle')">{{ t("files.colFrames") }}</span>
          <span
            class="file-column-resizer"
            role="separator"
            aria-orientation="vertical"
            tabindex="0"
            @pointerdown="beginColResize('frames', $event)"
            @pointermove="moveColResize"
            @pointerup="endColResize"
            @pointercancel="endColResize"
            @keydown="keyResizeCol('frames', $event)"
          />
        </span>
        <span v-if="!isDuplicateMode" class="file-header-cell" data-file-column="seed">
          <span :title="t('files.colSeedTitle')">{{ t("files.colSeed") }}</span>
          <span
            class="file-column-resizer"
            role="separator"
            aria-orientation="vertical"
            tabindex="0"
            @pointerdown="beginColResize('seed', $event)"
            @pointermove="moveColResize"
            @pointerup="endColResize"
            @pointercancel="endColResize"
            @keydown="keyResizeCol('seed', $event)"
          />
        </span>
        <span v-if="!isDuplicateMode" class="file-header-cell" data-file-column="mapping">
          <span>{{ t("files.colMapping") }}</span>
          <span
            class="file-column-resizer"
            role="separator"
            aria-orientation="vertical"
            tabindex="0"
            @pointerdown="beginColResize('mapping', $event)"
            @pointermove="moveColResize"
            @pointerup="endColResize"
            @pointercancel="endColResize"
            @keydown="keyResizeCol('mapping', $event)"
          />
        </span>
        <span v-if="!isDuplicateMode" class="file-header-cell" data-file-column="state">
          <span>{{ t("files.colState") }}</span>
          <span
            class="file-column-resizer"
            role="separator"
            aria-orientation="vertical"
            tabindex="0"
            @pointerdown="beginColResize('state', $event)"
            @pointermove="moveColResize"
            @pointerup="endColResize"
            @pointercancel="endColResize"
            @keydown="keyResizeCol('state', $event)"
          />
        </span>
        <span v-if="!isDuplicateMode" class="file-header-cell" data-file-column="updated">
          <span :title="t('files.colUpdatedTitle')">{{ t("files.colUpdated") }}</span>
        </span>
        <span v-if="isDuplicateMode" class="file-header-cell" data-file-column="conflictPath">
          <span :title="t('files.colConflictPathTitle')">{{ t("files.colConflictPath") }}</span>
        </span>
      </div>

      <div
        id="file-list"
        ref="listRef"
        class="file-list"
        tabindex="0"
        @keydown="onListKeyDown"
        @scroll.passive="emit('view-state-save')"
      >
        <div v-if="!visibleResources.length" class="empty-state">
          {{ emptyMessage }}
        </div>

        <div
          v-for="resource in visibleResources"
          :key="resource.id"
          class="file-row"
          :class="{
            active: resource.id === artworkState.currentId,
            'row-selected': artworkState.selectedRowIds.has(resource.id),
            selected: artworkState.selectedIds.has(resource.id),
          }"
          :aria-selected="String(artworkState.selectedRowIds.has(resource.id))"
          tabindex="-1"
          :draggable="!isDuplicateMode"
          :data-resource-id="resource.id"
          @dragstart="onRowDragStart($event, resource)"
          @click="onRowClick($event, resource)"
          @contextmenu.prevent.stop="openResourceMenu($event, resource)"
        >
          <span v-if="!isDuplicateMode" class="file-select-cell">
            <input
              type="checkbox"
              class="file-check"
              :class="fileCheckMeta(resource).stateClass"
              :checked="fileCheckMeta(resource).checked"
              :disabled="fileCheckMeta(resource).disabled"
              :title="fileCheckMeta(resource).title"
              @click.stop="toggleResource(resource)"
            >
          </span>
          <span class="file-name" :title="resource.fileName">{{ resource.fileName }}</span>
          <span class="file-path" :title="resource.path">{{ resource.path }}</span>
          <span class="file-type">
            <span
              class="resource-type-badge"
              :class="`resource-type-${typeMeta(resource).kind}`"
              :title="typeMeta(resource).title"
            >
              <span class="resource-type-icon" aria-hidden="true">
                <Film v-if="typeMeta(resource).kind === 'animation'" :size="13" />
                <Images v-else-if="typeMeta(resource).kind === 'packed'" :size="13" />
                <ImageIcon v-else :size="13" />
              </span>
              <span class="resource-type-label">{{ typeMeta(resource).label }}</span>
            </span>
          </span>
          <span class="file-resolution" :title="resolutionTitle(resource)">
            {{ formatResolution(resource) }}
          </span>
          <span class="file-frames" :title="framesTitle(resource)">
            {{ formatFrames(resource) }}
          </span>
          <span v-if="!isDuplicateMode" class="file-seed">
            <span
              class="file-seed-badge"
              :class="formatResourceSeedCell(resource).stateClass"
              :title="formatResourceSeedCell(resource).title"
            >
              {{ formatResourceSeedCell(resource).label }}
            </span>
          </span>
          <span
            v-if="!isDuplicateMode"
            class="file-mapping"
            :class="{ 'has-mapping': resourceMappingNames(resource).length > 0 }"
            :title="
              resourceMappingNames(resource).length
                ? t('files.mappingConfigsTitle', {
                  names: resourceMappingNames(resource).join(', '),
                })
                : t('files.mappingConfigsNoneTitle')
            "
          >
            <span class="file-mapping-text">
              {{
                resourceMappingNames(resource).length
                  ? resourceMappingNames(resource).join(", ")
                  : "-"
              }}
            </span>
          </span>
          <span
            v-if="!isDuplicateMode"
            class="file-state"
            :class="{
              generated: resource.generated,
              unavailable: resource.unavailable,
              excluded: resource.excluded,
            }"
          >
            {{ resourceStateLabel(resource) }}
          </span>
          <span
            v-if="!isDuplicateMode"
            class="file-updated"
            :class="{ 'has-updated': Boolean(formatUpdated(resource)) }"
            :title="updatedTitle(resource)"
          >
            {{ formatUpdated(resource) || "-" }}
          </span>
          <span
            v-if="isDuplicateMode"
            class="file-conflict-path"
            :title="conflictPathTitle(resource)"
          >
            {{ resource.conflictPath || "-" }}
          </span>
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
