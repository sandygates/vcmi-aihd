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
  isMappingPairUnmapped,
  jumpToMappingItem,
  loadMappingData,
  mappingAtlasInfo,
  mappingFrameLabel,
  mappingItem,
  mappingModeLabel,
  mappingPairKey,
  selectMappingPair,
} from "../../stores/artReplaceStore.js";
import StudioPanel from "../common/StudioPanel.vue";
import SearchBox from "../common/SearchBox.vue";

const emit = defineEmits(["layout-save"]);

const tableRef = ref(null);
const listRef = ref(null);
let atlasObserver = null;

const activeTitle = computed(() => (
  artReplaceState.mappingData?.mappingName
  || artReplaceState.mappingLoadedName
  || artReplaceState.selectedMappingName
  || t("mapping.framesHeading")
));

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

function rowMeta(pair) {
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

function syncScrollbar() {
  if (!tableRef.value || !listRef.value) return;
  const width = Math.max(0, listRef.value.offsetWidth - listRef.value.clientWidth);
  tableRef.value.style.setProperty("--mapping-scrollbar-width", `${width}px`);
}

function observeAtlasThumbnails() {
  atlasObserver?.disconnect();
  atlasObserver = null;
  if (!listRef.value) return;
  const thumbs = [...listRef.value.querySelectorAll(".mapping-atlas-thumb[data-atlas-url]")].filter(
    (el) => {
      const entry = artReplaceState.mappingAtlasCache.get(el.dataset.atlasUrl);
      return !entry || (!entry.url && !entry.loading && !entry.failed);
    }
  );
  if (!thumbs.length) return;
  atlasObserver = new IntersectionObserver((entries) => {
    for (const entry of entries) {
      if (!entry.isIntersecting) continue;
      atlasObserver.unobserve(entry.target);
      const url = entry.target.dataset.atlasUrl;
      if (url) ensureMappingAtlas(url);
    }
  }, { root: listRef.value, rootMargin: "0px", threshold: 0 });
  for (const el of thumbs) atlasObserver.observe(el);
}

watch(
  () => [
    artReplaceState.mappingData,
    artReplaceState.mappingSearch,
    artReplaceState.mappingLoading,
  ],
  async () => {
    await nextTick();
    observeAtlasThumbnails();
    requestAnimationFrame(syncScrollbar);
  }
);

watch(
  () => artReplaceState.selectedPairKey,
  async (key) => {
    if (!key || !listRef.value) return;
    await nextTick();
    const row = listRef.value.querySelector(
      `.mapping-frame-row[data-pair-key="${CSS.escape(key)}"]`
    );
    row?.scrollIntoView({ block: "nearest" });
  }
);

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
  observeAtlasThumbnails();
  requestAnimationFrame(syncScrollbar);
});

onBeforeUnmount(() => {
  atlasObserver?.disconnect();
});
</script>

<template>
  <StudioPanel
    panel-class="mapping-frames-panel"
    :title="activeTitle"
    :count="pairCountText"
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

      <div ref="listRef" class="mapping-frame-list">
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
          <template v-for="group in groups" :key="group.key">
            <template v-if="group.kind === 'def'">
              <div class="mapping-frame-group def">
                <span
                  class="mapping-table-cell path-span target-path mapping-group-path"
                  :title="group.left?.name || ''"
                >
                  {{ group.left?.name || "" }}
                </span>
                <span
                  class="mapping-table-cell path-span source-path mapping-group-path"
                  :title="group.sourceNames.length ? group.sourceNames.join(', ') : t('mapping.unmapped')"
                >
                  {{ groupSourceLabel(group) }}
                </span>
                <span class="mapping-table-cell mode mapping-group-count">
                  {{ groupCountLabel(group) }}
                </span>
              </div>
              <template v-for="pair in group.pairs" :key="mappingPairKey(pair)">
                <button
                  v-for="meta in [rowMeta(pair)]"
                  :key="meta.key"
                  type="button"
                  class="mapping-frame-row"
                  :class="{
                    unmapped: meta.unmapped && !meta.isExternalOnly,
                    'external-mapped': meta.isExternalOnly,
                    'mapping-conflict': meta.isConflict,
                    active: meta.key === artReplaceState.selectedPairKey,
                  }"
                  :data-pair-key="meta.key"
                  @click="selectMappingPair(pair)"
                  @dblclick="onRowDblClick(pair, meta, $event)"
                >
                  <span class="mapping-table-cell target-path" />
                  <span
                    class="mapping-table-cell target-frame"
                    :title="mappingFrameLabel(meta.left, pair.leftFrameIndex)"
                  >
                    {{ mappingFrameLabel(meta.left, pair.leftFrameIndex) }}
                  </span>
                  <span class="mapping-table-cell mapping-pic-cell target-pic">
                    <span
                      v-if="meta.left"
                      class="mapping-atlas-thumb"
                      :data-atlas-url="mappingAtlasInfo(meta.left, pair.leftFrameIndex).atlasUrl"
                      :style="mappingAtlasInfo(meta.left, pair.leftFrameIndex).style"
                    />
                  </span>
                  <span
                    v-if="meta.isExternalOnly"
                    class="mapping-table-cell path-span source-path mapping-external-cell"
                    :title="meta.externalTitle"
                  >
                    {{ t("mapping.mappedBy", { names: meta.externalNames }) }}
                  </span>
                  <span
                    v-else-if="meta.unmapped"
                    class="mapping-table-cell path-span source-path mapping-unmapped-cell"
                  >
                    {{ t("mapping.unmapped") }}
                  </span>
                  <template v-else>
                    <span class="mapping-table-cell source-path" />
                    <span
                      class="mapping-table-cell source-frame"
                      :title="mappingFrameLabel(meta.right, pair.rightFrameIndex)"
                    >
                      {{ mappingFrameLabel(meta.right, pair.rightFrameIndex) }}
                    </span>
                    <span class="mapping-table-cell mapping-pic-cell source-pic">
                      <span
                        v-if="meta.right"
                        class="mapping-atlas-thumb"
                        :data-atlas-url="mappingAtlasInfo(meta.right, pair.rightFrameIndex).atlasUrl"
                        :style="mappingAtlasInfo(meta.right, pair.rightFrameIndex).style"
                      />
                    </span>
                  </template>
                  <span
                    class="mapping-table-cell mode mapping-mode-cell"
                    :class="{
                      'mapping-conflict-cell': meta.isConflict,
                      'mapping-external-cell': meta.isExternalOnly,
                      'mapping-unmapped-cell': meta.unmapped && !meta.isExternalOnly,
                    }"
                    :title="meta.modeText"
                  >
                    {{ meta.modeText }}
                  </span>
                </button>
              </template>
            </template>

            <template v-else>
              <button
                v-for="meta in [rowMeta(group.pair)]"
                :key="meta.key"
                type="button"
                class="mapping-frame-row image-pair"
                :class="{
                  unmapped: meta.unmapped && !meta.isExternalOnly,
                  'external-mapped': meta.isExternalOnly,
                  'mapping-conflict': meta.isConflict,
                  active: meta.key === artReplaceState.selectedPairKey,
                }"
                :data-pair-key="meta.key"
                @click="selectMappingPair(group.pair)"
                @dblclick="onRowDblClick(group.pair, meta, $event)"
              >
                <span
                  class="mapping-table-cell path-frame-span target-path"
                  :title="meta.left?.name || ''"
                >
                  {{ meta.left?.name || "" }}
                </span>
                <span class="mapping-table-cell mapping-pic-cell target-pic">
                  <span
                    v-if="meta.left"
                    class="mapping-atlas-thumb"
                    :data-atlas-url="mappingAtlasInfo(meta.left, group.pair.leftFrameIndex).atlasUrl"
                    :style="mappingAtlasInfo(meta.left, group.pair.leftFrameIndex).style"
                  />
                </span>
                <span
                  v-if="meta.isExternalOnly"
                  class="mapping-table-cell path-span source-path mapping-external-cell"
                  :title="meta.externalTitle"
                >
                  {{ t("mapping.mappedBy", { names: meta.externalNames }) }}
                </span>
                <span
                  v-else-if="meta.unmapped"
                  class="mapping-table-cell path-span source-path mapping-unmapped-cell"
                >
                  {{ t("mapping.unmapped") }}
                </span>
                <template v-else>
                  <span
                    class="mapping-table-cell path-frame-span source-path"
                    :title="meta.right?.name || ''"
                  >
                    {{ meta.right?.name || "" }}
                  </span>
                  <span class="mapping-table-cell mapping-pic-cell source-pic">
                    <span
                      v-if="meta.right"
                      class="mapping-atlas-thumb"
                      :data-atlas-url="mappingAtlasInfo(meta.right, group.pair.rightFrameIndex).atlasUrl"
                      :style="mappingAtlasInfo(meta.right, group.pair.rightFrameIndex).style"
                    />
                  </span>
                </template>
                <span
                  class="mapping-table-cell mode mapping-mode-cell"
                  :class="{
                    'mapping-conflict-cell': meta.isConflict,
                    'mapping-external-cell': meta.isExternalOnly,
                    'mapping-unmapped-cell': meta.unmapped && !meta.isExternalOnly,
                  }"
                  :title="meta.modeText"
                >
                  {{ meta.modeText }}
                </span>
              </button>
            </template>
          </template>
        </template>
      </div>
    </div>
  </StudioPanel>
</template>
