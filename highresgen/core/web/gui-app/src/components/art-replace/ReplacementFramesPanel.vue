<script setup>
import { computed, nextTick, onBeforeUnmount, onMounted, ref, watch } from "vue";
import { RefreshCw } from "@lucide/vue";
import { t } from "../../lib/i18n.js";
import {
  allMappingPairs,
  artReplaceState,
  ensureMappingAtlas,
  externalMappingForFrame,
  externalMappingNames,
  filteredMappingPairs,
  groupedMappingPairs,
  imageApiUrl,
  isMappingPairUnmapped,
  jumpToMappingItem,
  loadMappingData,
  mappingFrameLabel,
  mappingItem,
  mappingModeLabel,
  mappingPairKey,
  selectMappingPair,
} from "../../stores/artReplaceStore.js";
import { studioState } from "../../stores/studioStore.js";
import { isDynamicTabActive } from "../../stores/shellTabsStore.js";
import StudioPanel from "../common/StudioPanel.vue";
import SearchBox from "../common/SearchBox.vue";

const GROUP_ROW_HEIGHT = 29;
const FRAME_ROW_HEIGHT = 32;
const OVERSCAN_ROWS = 12;
const ATLAS_TILE = 24;
const ATLAS_COLUMNS = 16;

const emit = defineEmits(["layout-save"]);

const tableRef = ref(null);
const listRef = ref(null);
const scrollTop = ref(0);
const viewportHeight = ref(600);
let listResizeObserver = null;

const activeSchemeName = computed(() => (
  artReplaceState.mappingData?.mappingName
  || artReplaceState.mappingLoadedName
  || artReplaceState.selectedMappingName
  || ""
));

const activeSchemePath = computed(() => {
  const name = activeSchemeName.value;
  if (!name) return "";
  const matched = artReplaceState.mappings.find((m) => m.name === name);
  return matched?.path || name;
});

const allPairs = computed(() => allMappingPairs());
const visiblePairs = computed(() => filteredMappingPairs(allPairs.value));
const groups = computed(() => groupedMappingPairs(visiblePairs.value));

const pairCountText = computed(() => {
  if (artReplaceState.mappingLoading) return t("common.loading");
  if (!artReplaceState.mappingData) return "";
  const all = allPairs.value;
  const visible = visiblePairs.value;
  const mappedTotal = all.filter((p) => !isMappingPairUnmapped(p)).length;
  const externalTotal = all.filter(
    (p) => isMappingPairUnmapped(p) && Boolean(p.externalMapping)
  ).length;
  if (mappedTotal === all.length) {
    return t("mapping.framesCount", { visible: visible.length, total: all.length });
  }
  if (externalTotal > 0) {
    return t("mapping.framesCountMappedExternal", {
      visible: visible.length,
      total: all.length,
      mapped: mappedTotal,
      external: externalTotal,
    });
  }
  return t("mapping.framesCountMapped", {
    visible: visible.length,
    total: all.length,
    mapped: mappedTotal,
  });
});

const columnStyle = computed(() => {
  const w = artReplaceState.columns.weights;
  return {
    "--mapping-targetPath-weight": `${w.targetPath}fr`,
    "--mapping-targetFrame-weight": `${w.targetFrame}fr`,
    "--mapping-targetPic-weight": `${w.targetPic}fr`,
    "--mapping-sourcePath-weight": `${w.sourcePath}fr`,
    "--mapping-sourceFrame-weight": `${w.sourceFrame}fr`,
    "--mapping-sourcePic-weight": `${w.sourcePic}fr`,
    "--mapping-mode-weight": `${w.mode}fr`,
  };
});

function atlasSpecForItem(item, frameIndex, urlCache) {
  if (!item) return null;
  const itemKey = `${item.resourcePath || ""}:${item.id}`;
  let atlasUrl = urlCache.get(itemKey);
  if (atlasUrl === undefined) {
    atlasUrl = imageApiUrl(item, null, {
      variant: "atlas",
      tile: ATLAS_TILE,
      columns: ATLAS_COLUMNS,
    });
    urlCache.set(itemKey, atlasUrl);
  }
  const idx = Number(frameIndex);
  return {
    atlasUrl,
    bgPos: `-${(idx % ATLAS_COLUMNS) * ATLAS_TILE}px -${Math.floor(idx / ATLAS_COLUMNS) * ATLAS_TILE}px`,
  };
}

function buildRowMeta(pair, urlCache) {
  const left = mappingItem("left", pair.leftId);
  const unmapped = isMappingPairUnmapped(pair);
  const right = unmapped ? null : mappingItem("right", pair.rightId);
  const external = pair.externalMapping
    || externalMappingForFrame(pair.leftId, pair.leftFrameIndex);
  const externalNames = externalMappingNames(external);
  const isExternalOnly = unmapped && Boolean(external);
  const isConflict = !unmapped && Boolean(external);
  const externalTitle = external?.sourceName
    ? t("mapping.mappedInOtherSourceTitle", { names: externalNames, source: external.sourceName })
    : t("mapping.mappedInOtherTitle", { names: externalNames });
  const modeText = isConflict
    ? t("mapping.duplicatePrefix", { names: externalNames })
    : isExternalOnly
      ? (external?.sourceName || t("mapping.otherMapping"))
      : unmapped
        ? "—"
        : mappingModeLabel(pair);
  return {
    key: mappingPairKey(pair),
    left,
    right,
    leftFrameLabel: mappingFrameLabel(left, pair.leftFrameIndex),
    rightFrameLabel: unmapped ? "" : mappingFrameLabel(right, pair.rightFrameIndex),
    leftAtlas: atlasSpecForItem(left, pair.leftFrameIndex, urlCache),
    rightAtlas: unmapped ? null : atlasSpecForItem(right, pair.rightFrameIndex, urlCache),
    unmapped,
    external,
    externalNames,
    externalTitle,
    isExternalOnly,
    isConflict,
    modeText,
  };
}

function groupSourceLabel(group) {
  if (group.sourceNames.length === 0) return t("mapping.unmapped");
  if (group.sourceNames.length === 1) return group.sourceNames[0];
  return t("mapping.groupSourceFiles", { count: group.sourceNames.length });
}

function groupCountLabel(group) {
  const mappedInGroup = group.pairs.filter((p) => !isMappingPairUnmapped(p)).length;
  const externalInGroup = group.pairs.filter(
    (p) => isMappingPairUnmapped(p) && Boolean(p.externalMapping)
  ).length;
  if (mappedInGroup === group.pairs.length) {
    return group.pairs.length === 1
      ? t("mapping.groupFramesSingle")
      : t("mapping.groupFramesMulti", { count: group.pairs.length });
  }
  if (externalInGroup > 0) {
    return `${mappedInGroup} (+${externalInGroup}) / ${group.pairs.length}`;
  }
  return t("mapping.groupMappedCount", {
    mapped: mappedInGroup,
    total: group.pairs.length,
  });
}

const flatList = computed(() => {
  const entries = [];
  const pairEntries = [];
  const pairIndexByKey = new Map();
  const urlCache = new Map();
  let top = 0;

  for (const group of groups.value) {
    if (group.kind === "def") {
      const groupEntry = {
        kind: "group",
        key: group.key,
        top,
        height: GROUP_ROW_HEIGHT,
        targetName: group.left?.name || "",
        sourceLabel: groupSourceLabel(group),
        sourceTitle: group.sourceNames.length
          ? group.sourceNames.join(", ")
          : t("mapping.unmapped"),
        countLabel: groupCountLabel(group),
      };
      entries.push(groupEntry);
      top += GROUP_ROW_HEIGHT;

      for (const pair of group.pairs) {
        const meta = buildRowMeta(pair, urlCache);
        const index = entries.length;
        pairIndexByKey.set(meta.key, index);
        const pairEntry = {
          kind: "pair",
          isImagePair: false,
          key: meta.key,
          top,
          height: FRAME_ROW_HEIGHT,
          pair,
          meta,
          groupEntry,
        };
        entries.push(pairEntry);
        pairEntries.push(pairEntry);
        top += FRAME_ROW_HEIGHT;
      }
    } else {
      const meta = buildRowMeta(group.pair, urlCache);
      const index = entries.length;
      pairIndexByKey.set(meta.key, index);
      const pairEntry = {
        kind: "pair",
        isImagePair: true,
        key: meta.key,
        top,
        height: FRAME_ROW_HEIGHT,
        pair: group.pair,
        meta,
        groupEntry: null,
      };
      entries.push(pairEntry);
      pairEntries.push(pairEntry);
      top += FRAME_ROW_HEIGHT;
    }
  }

  return { entries, pairEntries, totalHeight: top, pairIndexByKey };
});

function findEntryIndexAtOffset(entries, offset) {
  let lo = 0;
  let hi = entries.length - 1;
  while (lo <= hi) {
    const mid = (lo + hi) >> 1;
    const entry = entries[mid];
    if (entry.top + entry.height <= offset) {
      lo = mid + 1;
    } else if (entry.top > offset) {
      hi = mid - 1;
    } else {
      return mid;
    }
  }
  return Math.min(lo, entries.length);
}

const virtualWindow = computed(() => {
  const { entries, totalHeight } = flatList.value;
  if (!entries.length) {
    return { items: [], offsetY: 0, totalHeight: 0, stickyGroup: null };
  }
  const viewTop = Math.max(0, scrollTop.value);
  const viewBottom = viewTop + Math.max(200, viewportHeight.value);

  const firstVisible = findEntryIndexAtOffset(entries, viewTop);
  const lastVisible = findEntryIndexAtOffset(entries, viewBottom);

  const start = Math.max(0, firstVisible - OVERSCAN_ROWS);
  const end = Math.min(entries.length, lastVisible + 1 + OVERSCAN_ROWS);
  const items = entries.slice(start, end);
  const offsetY = items.length ? items[0].top : 0;

  let stickyGroup = null;
  if (firstVisible < entries.length) {
    const topEntry = entries[firstVisible];
    if (
      topEntry.kind === "pair"
      && topEntry.groupEntry
      && topEntry.groupEntry.top < viewTop
    ) {
      stickyGroup = topEntry.groupEntry;
    }
  }

  return { items, offsetY, totalHeight, stickyGroup };
});

function atlasThumbStyle(atlasSpec) {
  void artReplaceState.atlasVersion;
  if (!atlasSpec?.atlasUrl) return {};
  const cached = artReplaceState.mappingAtlasCache.get(atlasSpec.atlasUrl);
  return {
    backgroundImage: cached?.url ? `url("${cached.url}")` : "none",
    backgroundPosition: atlasSpec.bgPos,
  };
}

function loadVisibleAtlases(items) {
  for (const entry of items) {
    if (entry.kind !== "pair") continue;
    const leftUrl = entry.meta.leftAtlas?.atlasUrl;
    if (leftUrl) ensureMappingAtlas(leftUrl);
    const rightUrl = entry.meta.rightAtlas?.atlasUrl;
    if (rightUrl) ensureMappingAtlas(rightUrl);
  }
}

function updateViewportMetrics() {
  if (!listRef.value) return;
  const h = listRef.value.clientHeight;
  if (h > 0) viewportHeight.value = h;
  syncScrollbar();
}

function syncScrollbar() {
  if (!tableRef.value || !listRef.value) return;
  const width = Math.max(0, listRef.value.offsetWidth - listRef.value.clientWidth);
  tableRef.value.style.setProperty("--mapping-scrollbar-width", `${width}px`);
}

function onListScroll() {
  if (!listRef.value) return;
  scrollTop.value = listRef.value.scrollTop;
}

function scrollPairIntoView(key, block = "nearest") {
  if (!key || !listRef.value) return;
  const { entries, pairIndexByKey } = flatList.value;
  const index = pairIndexByKey.get(key);
  if (index === undefined) return;
  const entry = entries[index];
  const el = listRef.value;
  const viewH = el.clientHeight || viewportHeight.value || 400;
  const stickyOffset = entry.groupEntry ? GROUP_ROW_HEIGHT : 0;

  let targetTop = el.scrollTop;
  if (block === "center") {
    targetTop = Math.max(0, entry.top - Math.max(stickyOffset, (viewH - entry.height) / 2));
  } else {
    if (entry.top < el.scrollTop + stickyOffset) {
      targetTop = Math.max(0, entry.top - stickyOffset);
    } else if (entry.top + entry.height > el.scrollTop + viewH) {
      targetTop = Math.max(0, entry.top + entry.height - viewH);
    }
  }
  if (Math.abs(targetTop - el.scrollTop) >= 1) {
    el.scrollTop = targetTop;
    scrollTop.value = el.scrollTop;
  }
}

defineExpose({ scrollPairIntoView });

watch(
  () => virtualWindow.value.items,
  (items) => {
    loadVisibleAtlases(items);
  },
  { immediate: true }
);

watch(
  () => [
    artReplaceState.mappingData,
    artReplaceState.mappingSearch,
    artReplaceState.mappingLoading,
  ],
  async () => {
    await nextTick();
    if (listRef.value) {
      const maxScroll = Math.max(0, flatList.value.totalHeight - listRef.value.clientHeight);
      if (listRef.value.scrollTop > maxScroll) {
        listRef.value.scrollTop = 0;
      }
      scrollTop.value = listRef.value.scrollTop;
    }
    requestAnimationFrame(updateViewportMetrics);
  }
);

watch(
  () => artReplaceState.selectedPairKey,
  async (key) => {
    if (!key) return;
    await nextTick();
    scrollPairIntoView(key, "nearest");
  }
);

function onRowClick(pair) {
  selectMappingPair(pair);
  listRef.value?.focus({ preventScroll: true });
}

function onRowDblClick(pair, meta, event) {
  const clickedSource = Boolean(
    event.target.closest(".source-path, .source-frame, .source-pic")
  );
  if (clickedSource && meta.right) {
    jumpToMappingItem(meta.right, pair.rightFrameIndex);
  } else if (meta.left) {
    jumpToMappingItem(meta.left, pair.leftFrameIndex);
  }
}

const NAVIGATION_KEYS = new Set([
  "ArrowUp",
  "ArrowDown",
  "Home",
  "End",
  "PageUp",
  "PageDown",
]);

function handlePairNavigationKey(event) {
  if (event.altKey || event.ctrlKey || event.metaKey) return false;
  const key = event.key;
  if (!NAVIGATION_KEYS.has(key)) return false;
  const pairEntries = flatList.value.pairEntries;
  if (!pairEntries.length) return false;

  event.preventDefault();
  const currentIndex = pairEntries.findIndex(
    (entry) => entry.key === artReplaceState.selectedPairKey
  );
  const pageSize = Math.max(
    1,
    Math.floor((listRef.value?.clientHeight || viewportHeight.value || 400) / FRAME_ROW_HEIGHT)
  );
  let nextIndex;
  if (currentIndex < 0) {
    nextIndex = key === "ArrowUp" || key === "End" ? pairEntries.length - 1 : 0;
  } else if (key === "ArrowUp") {
    nextIndex = Math.max(0, currentIndex - 1);
  } else if (key === "ArrowDown") {
    nextIndex = Math.min(pairEntries.length - 1, currentIndex + 1);
  } else if (key === "Home") {
    nextIndex = 0;
  } else if (key === "End") {
    nextIndex = pairEntries.length - 1;
  } else if (key === "PageUp") {
    nextIndex = Math.max(0, currentIndex - pageSize);
  } else {
    nextIndex = Math.min(pairEntries.length - 1, currentIndex + pageSize);
  }

  const target = pairEntries[nextIndex];
  if (!target) return true;
  if (target.key !== artReplaceState.selectedPairKey) {
    selectMappingPair(target.pair);
  }
  scrollPairIntoView(target.key, "nearest");
  listRef.value?.focus({ preventScroll: true });
  return true;
}

function onListKeyDown(event) {
  handlePairNavigationKey(event);
}

function onDocumentKeyDown(event) {
  if (
    event.defaultPrevented
    || isDynamicTabActive()
    || studioState.activeFixedTab !== "mapping"
  ) {
    return;
  }
  if (event.key !== "ArrowUp" && event.key !== "ArrowDown") {
    return;
  }
  const target = event.target instanceof Element ? event.target : null;
  if (
    target?.isContentEditable
    || target?.closest(
      "input, textarea, select, [role='dialog'], [aria-modal='true'], [role='separator'], .mapping-config-panel"
    )
  ) {
    return;
  }
  if (document.querySelector('[aria-modal="true"]:not([hidden]), [role="dialog"]:not([hidden])')) {
    return;
  }
  handlePairNavigationKey(event);
}

// Column resizing
const COLUMN_ORDER = [
  "targetPath",
  "targetFrame",
  "targetPic",
  "sourcePath",
  "sourceFrame",
  "sourcePic",
  "mode",
];
const MIN_WIDTHS = {
  targetPath: 90,
  targetFrame: 48,
  targetPic: 38,
  sourcePath: 90,
  sourceFrame: 48,
  sourcePic: 38,
  mode: 68,
};
let activeColResize = null;

function beginColResize(colKey, event) {
  if (event.button !== 0 || !tableRef.value) return;
  event.preventDefault();
  const nextIndex = COLUMN_ORDER.indexOf(colKey) + 1;
  if (nextIndex <= 0 || nextIndex >= COLUMN_ORDER.length) return;
  const nextKey = COLUMN_ORDER[nextIndex];
  const widths = {};
  for (const key of COLUMN_ORDER) {
    const cell = tableRef.value.querySelector(`[data-mapping-column="${key}"]`);
    widths[key] = cell ? Math.max(MIN_WIDTHS[key], cell.getBoundingClientRect().width) : MIN_WIDTHS[key];
  }
  activeColResize = {
    colKey,
    nextKey,
    startX: event.clientX,
    startWidths: widths,
  };
  event.currentTarget.classList.add("dragging");
  event.currentTarget.setPointerCapture(event.pointerId);
}

function moveColResize(event) {
  if (!activeColResize) return;
  const { colKey, nextKey, startX, startWidths } = activeColResize;
  const total = startWidths[colKey] + startWidths[nextKey];
  const delta = event.clientX - startX;
  const leftW = Math.min(
    total - MIN_WIDTHS[nextKey],
    Math.max(MIN_WIDTHS[colKey], startWidths[colKey] + delta)
  );
  const rightW = total - leftW;
  const avg = Object.values(startWidths).reduce((s, v) => s + v, 0) / COLUMN_ORDER.length || 1;
  for (const key of COLUMN_ORDER) {
    const w = key === colKey ? leftW : key === nextKey ? rightW : startWidths[key];
    artReplaceState.columns.weights[key] = Number((w / avg).toFixed(4));
  }
}

function endColResize(event) {
  if (!activeColResize) return;
  activeColResize = null;
  event.currentTarget.classList.remove("dragging");
  if (event.currentTarget.hasPointerCapture?.(event.pointerId)) {
    event.currentTarget.releasePointerCapture(event.pointerId);
  }
  emit("layout-save");
}

onMounted(() => {
  if (listRef.value && typeof ResizeObserver === "function") {
    listResizeObserver = new ResizeObserver(updateViewportMetrics);
    listResizeObserver.observe(listRef.value);
  }
  document.addEventListener("keydown", onDocumentKeyDown);
  requestAnimationFrame(updateViewportMetrics);
});

onBeforeUnmount(() => {
  document.removeEventListener("keydown", onDocumentKeyDown);
  listResizeObserver?.disconnect();
  listResizeObserver = null;
});
</script>

<template>
  <StudioPanel
    panel-class="mapping-frames-panel"
    :title="t('mapping.framesHeading')"
    :count="pairCountText"
    :subtle="activeSchemeName"
    :subtle-title="activeSchemePath"
  >
    <template #controls>
      <div class="panel-controls mapping-frames-controls">
        <SearchBox
          v-model="artReplaceState.mappingSearch"
          input-id="mapping-search"
          min-width="180px"
          box-class="mapping-search"
          :placeholder="t('mapping.searchPlaceholder')"
        />
        <div class="panel-toolbar mapping-frames-toolbar">
          <button
            class="button secondary compact"
            type="button"
            @click="loadMappingData(artReplaceState.selectedMappingName, true)"
          >
            <RefreshCw class="button-icon" />
            <span>{{ t("common.refresh") }}</span>
          </button>
        </div>
      </div>
    </template>

    <div ref="tableRef" class="mapping-frame-table" :style="columnStyle">
      <div class="mapping-frame-header" role="row">
        <span class="mapping-header-group target" role="columnheader">{{ t("mapping.colTarget") }}</span>
        <span class="mapping-header-group source" role="columnheader">{{ t("mapping.colSource") }}</span>
        <span class="mapping-header-mode" data-mapping-column="mode" role="columnheader">{{ t("mapping.colMode") }}</span>
        <span class="mapping-column-header" data-mapping-column="targetPath" role="columnheader">
          <span>{{ t("mapping.colPath") }}</span>
          <span
            class="mapping-column-resizer"
            role="separator"
            aria-orientation="vertical"
            tabindex="0"
            @pointerdown="beginColResize('targetPath', $event)"
            @pointermove="moveColResize"
            @pointerup="endColResize"
            @pointercancel="endColResize"
          />
        </span>
        <span class="mapping-column-header" data-mapping-column="targetFrame" role="columnheader">
          <span>{{ t("mapping.colFrame") }}</span>
          <span
            class="mapping-column-resizer"
            role="separator"
            aria-orientation="vertical"
            tabindex="0"
            @pointerdown="beginColResize('targetFrame', $event)"
            @pointermove="moveColResize"
            @pointerup="endColResize"
            @pointercancel="endColResize"
          />
        </span>
        <span class="mapping-column-header" data-mapping-column="targetPic" role="columnheader">
          <span>{{ t("mapping.colPic") }}</span>
          <span
            class="mapping-column-resizer"
            role="separator"
            aria-orientation="vertical"
            tabindex="0"
            @pointerdown="beginColResize('targetPic', $event)"
            @pointermove="moveColResize"
            @pointerup="endColResize"
            @pointercancel="endColResize"
          />
        </span>
        <span class="mapping-column-header" data-mapping-column="sourcePath" role="columnheader">
          <span>{{ t("mapping.colPath") }}</span>
          <span
            class="mapping-column-resizer"
            role="separator"
            aria-orientation="vertical"
            tabindex="0"
            @pointerdown="beginColResize('sourcePath', $event)"
            @pointermove="moveColResize"
            @pointerup="endColResize"
            @pointercancel="endColResize"
          />
        </span>
        <span class="mapping-column-header" data-mapping-column="sourceFrame" role="columnheader">
          <span>{{ t("mapping.colFrame") }}</span>
          <span
            class="mapping-column-resizer"
            role="separator"
            aria-orientation="vertical"
            tabindex="0"
            @pointerdown="beginColResize('sourceFrame', $event)"
            @pointermove="moveColResize"
            @pointerup="endColResize"
            @pointercancel="endColResize"
          />
        </span>
        <span class="mapping-column-header" data-mapping-column="sourcePic" role="columnheader">
          <span>{{ t("mapping.colPic") }}</span>
          <span
            class="mapping-column-resizer"
            role="separator"
            aria-orientation="vertical"
            tabindex="0"
            @pointerdown="beginColResize('sourcePic', $event)"
            @pointermove="moveColResize"
            @pointerup="endColResize"
            @pointercancel="endColResize"
          />
        </span>
      </div>

      <div
        ref="listRef"
        class="mapping-frame-list"
        tabindex="0"
        @keydown="onListKeyDown"
        @scroll.passive="onListScroll"
      >
        <div v-if="artReplaceState.mappingLoading" class="empty-state">
          {{ t("mapping.loadingFrames") }}
        </div>
        <div v-else-if="!artReplaceState.mappingData" class="empty-state">
          {{ artReplaceState.selectedMappingName ? t("mapping.selectLoadHint") : t("mapping.noMappingSelected") }}
        </div>
        <div v-else-if="!visiblePairs.length" class="empty-state">
          {{ artReplaceState.mappingSearch ? t("mapping.noSearchMatch") : t("mapping.noPairs") }}
        </div>
        <template v-else>
          <div v-if="virtualWindow.stickyGroup" class="mapping-sticky-overlay">
            <div class="mapping-frame-group def">
              <span
                class="mapping-table-cell path-span target-path mapping-group-path"
                :title="virtualWindow.stickyGroup.targetName"
              >
                {{ virtualWindow.stickyGroup.targetName }}
              </span>
              <span
                class="mapping-table-cell path-span source-path mapping-group-path"
                :title="virtualWindow.stickyGroup.sourceTitle"
              >
                {{ virtualWindow.stickyGroup.sourceLabel }}
              </span>
              <span class="mapping-table-cell mode mapping-group-count">
                {{ virtualWindow.stickyGroup.countLabel }}
              </span>
            </div>
          </div>

          <div
            class="mapping-virtual-spacer"
            :style="{ height: `${virtualWindow.totalHeight}px` }"
          >
            <div
              class="mapping-virtual-slice"
              :style="{ transform: `translateY(${virtualWindow.offsetY}px)` }"
            >
              <template v-for="entry in virtualWindow.items" :key="entry.key">
                <div v-if="entry.kind === 'group'" class="mapping-frame-group def">
                  <span
                    class="mapping-table-cell path-span target-path mapping-group-path"
                    :title="entry.targetName"
                  >
                    {{ entry.targetName }}
                  </span>
                  <span
                    class="mapping-table-cell path-span source-path mapping-group-path"
                    :title="entry.sourceTitle"
                  >
                    {{ entry.sourceLabel }}
                  </span>
                  <span class="mapping-table-cell mode mapping-group-count">
                    {{ entry.countLabel }}
                  </span>
                </div>

                <button
                  v-else-if="!entry.isImagePair"
                  type="button"
                  tabindex="-1"
                  class="mapping-frame-row"
                  :class="{
                    unmapped: entry.meta.unmapped && !entry.meta.isExternalOnly,
                    'external-mapped': entry.meta.isExternalOnly,
                    'mapping-conflict': entry.meta.isConflict,
                    active: entry.meta.key === artReplaceState.selectedPairKey,
                  }"
                  :data-pair-key="entry.meta.key"
                  @click="onRowClick(entry.pair)"
                  @dblclick="onRowDblClick(entry.pair, entry.meta, $event)"
                >
                  <span class="mapping-table-cell target-path" />
                  <span
                    class="mapping-table-cell target-frame"
                    :title="entry.meta.leftFrameLabel"
                  >
                    {{ entry.meta.leftFrameLabel }}
                  </span>
                  <span class="mapping-table-cell mapping-pic-cell target-pic">
                    <span
                      v-if="entry.meta.leftAtlas"
                      class="mapping-atlas-thumb"
                      :style="atlasThumbStyle(entry.meta.leftAtlas)"
                    />
                  </span>
                  <span
                    v-if="entry.meta.isExternalOnly"
                    class="mapping-table-cell path-span source-path mapping-external-cell"
                    :title="entry.meta.externalTitle"
                  >
                    {{ t("mapping.mappedBy", { names: entry.meta.externalNames }) }}
                  </span>
                  <span
                    v-else-if="entry.meta.unmapped"
                    class="mapping-table-cell path-span source-path mapping-unmapped-cell"
                  >
                    {{ t("mapping.unmapped") }}
                  </span>
                  <template v-else>
                    <span class="mapping-table-cell source-path" />
                    <span
                      class="mapping-table-cell source-frame"
                      :title="entry.meta.rightFrameLabel"
                    >
                      {{ entry.meta.rightFrameLabel }}
                    </span>
                    <span class="mapping-table-cell mapping-pic-cell source-pic">
                      <span
                        v-if="entry.meta.rightAtlas"
                        class="mapping-atlas-thumb"
                        :style="atlasThumbStyle(entry.meta.rightAtlas)"
                      />
                    </span>
                  </template>
                  <span
                    class="mapping-table-cell mode mapping-mode-cell"
                    :class="{
                      'mapping-conflict-cell': entry.meta.isConflict,
                      'mapping-external-cell': entry.meta.isExternalOnly,
                      'mapping-unmapped-cell': entry.meta.unmapped && !entry.meta.isExternalOnly,
                    }"
                    :title="entry.meta.modeText"
                  >
                    {{ entry.meta.modeText }}
                  </span>
                </button>

                <button
                  v-else
                  type="button"
                  tabindex="-1"
                  class="mapping-frame-row image-pair"
                  :class="{
                    unmapped: entry.meta.unmapped && !entry.meta.isExternalOnly,
                    'external-mapped': entry.meta.isExternalOnly,
                    'mapping-conflict': entry.meta.isConflict,
                    active: entry.meta.key === artReplaceState.selectedPairKey,
                  }"
                  :data-pair-key="entry.meta.key"
                  @click="onRowClick(entry.pair)"
                  @dblclick="onRowDblClick(entry.pair, entry.meta, $event)"
                >
                  <span
                    class="mapping-table-cell path-frame-span target-path"
                    :title="entry.meta.left?.name || ''"
                  >
                    {{ entry.meta.left?.name || "" }}
                  </span>
                  <span class="mapping-table-cell mapping-pic-cell target-pic">
                    <span
                      v-if="entry.meta.leftAtlas"
                      class="mapping-atlas-thumb"
                      :style="atlasThumbStyle(entry.meta.leftAtlas)"
                    />
                  </span>
                  <span
                    v-if="entry.meta.isExternalOnly"
                    class="mapping-table-cell path-span source-path mapping-external-cell"
                    :title="entry.meta.externalTitle"
                  >
                    {{ t("mapping.mappedBy", { names: entry.meta.externalNames }) }}
                  </span>
                  <span
                    v-else-if="entry.meta.unmapped"
                    class="mapping-table-cell path-span source-path mapping-unmapped-cell"
                  >
                    {{ t("mapping.unmapped") }}
                  </span>
                  <template v-else>
                    <span
                      class="mapping-table-cell path-frame-span source-path"
                      :title="entry.meta.right?.name || ''"
                    >
                      {{ entry.meta.right?.name || "" }}
                    </span>
                    <span class="mapping-table-cell mapping-pic-cell source-pic">
                      <span
                        v-if="entry.meta.rightAtlas"
                        class="mapping-atlas-thumb"
                        :style="atlasThumbStyle(entry.meta.rightAtlas)"
                      />
                    </span>
                  </template>
                  <span
                    class="mapping-table-cell mode mapping-mode-cell"
                    :class="{
                      'mapping-conflict-cell': entry.meta.isConflict,
                      'mapping-external-cell': entry.meta.isExternalOnly,
                      'mapping-unmapped-cell': entry.meta.unmapped && !entry.meta.isExternalOnly,
                    }"
                    :title="entry.meta.modeText"
                  >
                    {{ entry.meta.modeText }}
                  </span>
                </button>
              </template>
            </div>
          </div>
        </template>
      </div>
    </div>
  </StudioPanel>
</template>
