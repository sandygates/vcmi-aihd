<script setup>
import {
  computed,
  nextTick,
  onBeforeUnmount,
  onMounted,
  ref,
  watch,
} from "vue";
import { Link2, Plus, WandSparkles } from "@lucide/vue";
import { t } from "../lib/i18n.js";
import {
  formatHeadingItemLabel,
  frameLabel,
  framePairKey,
  isSameResource,
  useDefPairingApi,
} from "../lib/api";

const api = useDefPairingApi();

const ROW_HEIGHT = 32;
const HEADER_HEIGHT = 27;
const OVERSCAN_ROWS = 8;

const props = defineProps({
  leftItem: {
    type: Object,
    default: null,
  },
  leftFrame: {
    type: Number,
    default: 0,
  },
  rightById: {
    type: Map,
    required: true,
  },
  pairs: {
    type: Map,
    required: true,
  },
  externalPair: {
    type: Object,
    default: null,
  },
  selectedCandidateId: {
    type: Number,
    default: null,
  },
  lowConfidence: {
    type: Number,
    required: true,
  },
  cacheKey: {
    type: Number,
    default: 0,
  },
  selectedFrame: {
    type: Number,
    default: 0,
  },
  storageScope: {
    type: String,
    default: "",
  },
  multiSelectCount: {
    type: Number,
    default: 0,
  },
});

const isMultiSelect = computed(() => props.multiSelectCount > 1);

const emit = defineEmits([
  "select-candidate",
  "bind",
  "add",
  "auto-map",
  "select-frame",
]);

const CANDIDATE_STORAGE_PREFIX = "defPairing.candidateState.v1:";
const VALID_CANDIDATE_FILTERS = new Set(["all", "unmapped", "mapped"]);

const search = ref("");
const mappedFilter = ref("all");
const deduplicateFrames = ref(false);
const tableWrap = ref(null);
const scrollTop = ref(0);
const viewportHeight = ref(600);
let resizeObserver = null;
let scrollFrame = 0;
let candidateStateHydrated = false;

function candidateStorageKey(scope = props.storageScope) {
  return `${CANDIDATE_STORAGE_PREFIX}${scope || "default"}`;
}

function loadCandidateState(scope = props.storageScope) {
  candidateStateHydrated = false;
  try {
    const raw = localStorage.getItem(candidateStorageKey(scope));
    if (raw) {
      const saved = JSON.parse(raw);
      search.value = typeof saved?.search === "string" ? saved.search : "";
      mappedFilter.value = VALID_CANDIDATE_FILTERS.has(saved?.mappedFilter)
        ? saved.mappedFilter
        : "all";
      deduplicateFrames.value = Boolean(saved?.deduplicateFrames);
    }
  } catch {
    // Ignore invalid persisted candidate panel state.
  }
  candidateStateHydrated = true;
}

function saveCandidateState() {
  if (!candidateStateHydrated) {
    return;
  }
  try {
    localStorage.setItem(candidateStorageKey(), JSON.stringify({
      search: search.value,
      mappedFilter: mappedFilter.value,
      deduplicateFrames: Boolean(deduplicateFrames.value),
    }));
  } catch {
    // Ignore storage failures.
  }
}

watch(
  () => props.storageScope,
  (scope) => {
    if (scope) {
      loadCandidateState(scope);
    }
  },
  { immediate: true }
);

watch([search, mappedFilter, deduplicateFrames], () => {
  saveCandidateState();
});

const rightFrameBindingCounts = computed(() => {
  const counts = new Map();
  for (const pair of props.pairs.values()) {
    const key = framePairKey(pair.rightId, pair.rightFrameIndex);
    counts.set(key, (counts.get(key) || 0) + 1);
  }
  return counts;
});

const mappedRightIds = computed(() => {
  return new Set([...props.pairs.values()].map((pair) => pair.rightId));
});

function hasUnmappedFrames(item) {
  const frameCount = Math.max(1, Number(item?.sourceFrameCount || 1));
  for (let frame = 0; frame < frameCount; ++frame) {
    if (!rightFrameBindingCounts.value.has(framePairKey(item.id, frame))) {
      return true;
    }
  }
  return false;
}

function frameCountFor(item) {
  return Math.max(1, Number(item?.sourceFrameCount || 1));
}

function frameBindingCount(item, frame) {
  return rightFrameBindingCounts.value.get(framePairKey(item.id, frame)) || 0;
}

function isFrameMapped(item, frame) {
  return frameBindingCount(item, frame) > 0;
}

function mappedFrameCount(item) {
  let count = 0;
  const frameCount = frameCountFor(item);
  for (let frame = 0; frame < frameCount; ++frame) {
    if (isFrameMapped(item, frame)) {
      count += 1;
    }
  }
  return count;
}

function visibleFrameIndices(item) {
  const frames = [];
  const frameCount = frameCountFor(item);
  for (let frame = 0; frame < frameCount; ++frame) {
    const mapped = isFrameMapped(item, frame);
    if (
      mappedFilter.value === "all"
      || (mappedFilter.value === "mapped" && mapped)
      || (mappedFilter.value === "unmapped" && !mapped)
    ) {
      frames.push(frame);
    }
  }
  return deduplicatedFrameIndices(item, frames);
}

function deduplicatedFrameIndices(item, frames) {
  if (!deduplicateFrames.value || frames.length < 2) {
    return frames;
  }
  const hashes = Array.isArray(item?.frameHashes) ? item.frameHashes : [];
  const groups = new Map();
  for (const frameIndex of frames) {
    const hash = hashes[frameIndex];
    if (!hash) {
      continue;
    }
    if (!groups.has(hash)) {
      groups.set(hash, []);
    }
    groups.get(hash).push(frameIndex);
  }
  const keep = new Set();
  const selected = Number(item.id) === Number(props.selectedCandidateId)
    ? Number(props.selectedFrame)
    : -1;
  for (const group of groups.values()) {
    keep.add(group.includes(selected) ? selected : group[0]);
  }
  return frames.filter((frameIndex) => {
    const hash = hashes[frameIndex];
    return !hash || keep.has(frameIndex);
  });
}

function thumbnailStyle(item, frameIndex) {
  return api.frameThumbnailAtlasStyle(
    "right",
    item,
    frameIndex,
  );
}

function selectMappedFilter(nextFilter) {
  mappedFilter.value = nextFilter;
  const item = props.rightById.get(props.selectedCandidateId);
  if (item) {
    const frames = visibleFrameIndices(item);
    if (frames.length) {
      emit("select-frame", { side: "right", frame: frames[0] });
    }
  }
}

const candidates = computed(() => {
  const result = new Map();
  for (const candidate of props.leftItem?.candidates || []) {
    const item = props.rightById.get(candidate.id);
    if (item) {
      result.set(candidate.id, {
        ...candidate,
        item,
      });
    }
  }
  for (const pair of props.pairs.values()) {
    const item = props.rightById.get(pair.rightId);
    if (
      item
      && !result.has(pair.rightId)
      && (
        !isSameResource(props.leftItem, item)
        || Number(pair.leftId) === Number(props.leftItem?.id)
      )
    ) {
      result.set(pair.rightId, {
        id: pair.rightId,
        score: pair.score,
        item,
        leftId: pair.leftId,
      });
    }
  }
  return [...result.values()];
});

const filteredCandidates = computed(() => {
  const query = search.value.trim().toLocaleLowerCase();
  return candidates.value.filter((candidate) => {
    if (
      query
      && !candidate.item.name.toLocaleLowerCase().includes(query)
    ) {
      return false;
    }
    const mapped = mappedRightIds.value.has(candidate.id);
    if (mappedFilter.value === "mapped") {
      return mapped;
    }
    if (mappedFilter.value === "unmapped") {
      return hasUnmappedFrames(candidate.item);
    }
    return true;
  });
});

const flatRows = computed(() => {
  const rows = [];
  for (const candidate of filteredCandidates.value) {
    const frames = visibleFrameIndices(candidate.item);
    rows.push({
      kind: "candidate",
      key: `candidate:${candidate.id}`,
      candidate,
      frameCount: frameCountFor(candidate.item),
      mappedCount: mappedFrameCount(candidate.item),
    });
    for (const frameIndex of frames) {
      const boundCount = frameBindingCount(candidate.item, frameIndex);
      rows.push({
        kind: "frame",
        key: `frame:${candidate.id}:${frameIndex}`,
        candidate,
        frameIndex,
        boundCount,
        mapped: boundCount > 0,
      });
    }
  }
  return rows;
});

const viewportStart = computed(() => {
  const bodyTop = Math.max(0, scrollTop.value - HEADER_HEIGHT);
  return Math.max(
    0,
    Math.floor(bodyTop / ROW_HEIGHT) - OVERSCAN_ROWS
  );
});

const viewportEnd = computed(() => {
  const bodyTop = Math.max(0, scrollTop.value - HEADER_HEIGHT);
  return Math.min(
    flatRows.value.length,
    Math.ceil((bodyTop + viewportHeight.value) / ROW_HEIGHT)
      + OVERSCAN_ROWS
  );
});

const visibleRows = computed(() => {
  return flatRows.value.slice(viewportStart.value, viewportEnd.value);
});

const visibleFrameCount = computed(() => {
  let count = 0;
  for (const row of flatRows.value) {
    if (row.kind === "frame") {
      count += 1;
    }
  }
  return count;
});

const selectedTargetLabel = computed(() => {
  return formatHeadingItemLabel(props.leftItem, props.leftFrame, {
    fullPath: false,
  });
});

const selectedTargetTitle = computed(() => {
  return formatHeadingItemLabel(props.leftItem, props.leftFrame, {
    fullPath: true,
  });
});

const topSpacerHeight = computed(() => viewportStart.value * ROW_HEIGHT);
const bottomSpacerHeight = computed(() => {
  return Math.max(
    0,
    (flatRows.value.length - viewportEnd.value) * ROW_HEIGHT
  );
});

function syncViewport() {
  const element = tableWrap.value;
  if (!element) {
    return;
  }
  viewportHeight.value = Math.max(1, element.clientHeight);
  scrollTop.value = element.scrollTop;
}

function handleScroll() {
  if (scrollFrame) {
    return;
  }
  const element = tableWrap.value;
  scrollFrame = requestAnimationFrame(() => {
    scrollFrame = 0;
    if (element) {
      scrollTop.value = element.scrollTop;
    }
  });
}

function revealFrame(candidateId, frameIndex) {
  const element = tableWrap.value;
  if (!element) {
    return false;
  }
  const index = flatRows.value.findIndex((row) => {
    return row.kind === "frame"
      && row.candidate.id === candidateId
      && row.frameIndex === frameIndex;
  });
  if (index < 0) {
    return false;
  }
  const rowTop = HEADER_HEIGHT + index * ROW_HEIGHT;
  const rowBottom = rowTop + ROW_HEIGHT;
  const visibleTop = element.scrollTop + HEADER_HEIGHT;
  const visibleBottom = element.scrollTop + element.clientHeight;
  if (rowTop < visibleTop) {
    element.scrollTop = Math.max(0, rowTop - HEADER_HEIGHT);
  } else if (rowBottom > visibleBottom) {
    element.scrollTop = Math.max(0, rowBottom - element.clientHeight);
  }
  scrollTop.value = element.scrollTop;
  return true;
}

function revealSelectedFrame() {
  if (props.selectedCandidateId === null) {
    return;
  }
  revealFrame(props.selectedCandidateId, props.selectedFrame);
}

function syncViewportAndReveal() {
  syncViewport();
  revealSelectedFrame();
}

watch(
  [
    () => props.selectedCandidateId,
    () => props.selectedFrame,
    () => flatRows.value,
  ],
  () => {
    void nextTick(syncViewportAndReveal);
  }
);

onMounted(() => {
  if (typeof ResizeObserver !== "undefined" && tableWrap.value) {
    resizeObserver = new ResizeObserver(syncViewport);
    resizeObserver.observe(tableWrap.value);
  }
  void nextTick(syncViewportAndReveal);
});

onBeforeUnmount(() => {
  resizeObserver?.disconnect();
  if (scrollFrame) {
    cancelAnimationFrame(scrollFrame);
  }
});

defineExpose({
  revealSelectedFrame,
});

function selectFrame(candidate, frame) {
  if (isMultiSelect.value) {
    return;
  }
  emit("select-candidate", candidate.id);
  emit("select-frame", { side: "right", frame });
  tableWrap.value?.focus({ preventScroll: true });
}

function selectCandidate(candidate) {
  if (isMultiSelect.value) {
    return;
  }
  emit("select-candidate", candidate.id);
  const frames = visibleFrameIndices(candidate.item);
  const frame = frames.find((frameIndex) => {
    return isFrameMapped(candidate.item, frameIndex);
  }) ?? frames[0];
  if (frame !== undefined) {
    emit("select-frame", { side: "right", frame });
  }
  tableWrap.value?.focus({ preventScroll: true });
}

const CANDIDATE_NAV_KEYS = new Set([
  "ArrowUp",
  "ArrowDown",
  "Home",
  "End",
  "PageUp",
  "PageDown",
]);

function onTableKeyDown(event) {
  if (isMultiSelect.value) {
    return;
  }
  if (event.altKey || event.ctrlKey || event.metaKey) {
    return;
  }
  const key = event.key;
  if (!CANDIDATE_NAV_KEYS.has(key)) {
    return;
  }
  const frameRows = flatRows.value.filter((row) => row.kind === "frame");
  if (!frameRows.length) {
    return;
  }
  event.preventDefault();
  event.stopPropagation();

  let currentIndex = frameRows.findIndex((row) => {
    return row.candidate.id === props.selectedCandidateId
      && row.frameIndex === props.selectedFrame;
  });
  if (currentIndex < 0 && props.selectedCandidateId !== null) {
    currentIndex = frameRows.findIndex(
      (row) => row.candidate.id === props.selectedCandidateId
    );
  }
  const pageSize = Math.max(
    1,
    Math.floor((viewportHeight.value || 400) / ROW_HEIGHT)
  );
  let nextIndex;
  if (currentIndex < 0) {
    nextIndex = key === "ArrowUp" || key === "End" ? frameRows.length - 1 : 0;
  } else if (key === "ArrowUp") {
    nextIndex = Math.max(0, currentIndex - 1);
  } else if (key === "ArrowDown") {
    nextIndex = Math.min(frameRows.length - 1, currentIndex + 1);
  } else if (key === "Home") {
    nextIndex = 0;
  } else if (key === "End") {
    nextIndex = frameRows.length - 1;
  } else if (key === "PageUp") {
    nextIndex = Math.max(0, currentIndex - pageSize);
  } else {
    nextIndex = Math.min(frameRows.length - 1, currentIndex + pageSize);
  }
  const target = frameRows[nextIndex];
  if (!target) {
    return;
  }
  emit("select-candidate", target.candidate.id);
  emit("select-frame", { side: "right", frame: target.frameIndex });
  revealFrame(target.candidate.id, target.frameIndex);
  tableWrap.value?.focus({ preventScroll: true });
}

</script>

<template>
  <section class="pane candidate-pane" :aria-label="t('candidateHeading')">
    <div class="panel-heading">
      <div>
        <strong>{{ t("candidateHeading") }}</strong>
        <span class="panel-count">{{ t("frameCountLabel", { count: visibleFrameCount }) }}</span>
      </div>
      <span
        v-if="isMultiSelect || selectedTargetLabel"
        class="panel-subtle"
        :title="isMultiSelect ? t('multiSelectHeadingLabel', { count: multiSelectCount }) : selectedTargetTitle"
      >
        {{ isMultiSelect ? t("multiSelectHeadingLabel", { count: multiSelectCount }) : selectedTargetLabel }}
      </span>
    </div>

    <div v-if="isMultiSelect" class="multi-select-banner" role="status">
      {{ t("multiSelectCandidateNotice", { count: multiSelectCount }) }}
    </div>

    <div class="panel-controls candidate-toolbar">
      <label class="search-box">
        <span>{{ t("search") }}</span>
        <input
          v-model="search"
          type="search"
          :disabled="isMultiSelect"
          :placeholder="t('searchPlaceholder')"
        >
      </label>
      <div class="panel-toolbar">
        <button
          class="button button-secondary compact-button"
          type="button"
          :disabled="!leftItem || isMultiSelect"
          :title="isMultiSelect ? t('multiSelectDisabledHint') : t('autoMapTitle')"
          @click="emit('auto-map')"
        >
          <WandSparkles />
          <span>{{ t("autoMap") }}</span>
        </button>
        <button
          class="button button-secondary compact-button"
          type="button"
          :disabled="isMultiSelect"
          :title="isMultiSelect ? t('multiSelectDisabledHint') : undefined"
          @click="emit('add')"
        >
          <Plus />
          <span>{{ t("add") }}</span>
        </button>
        <button
          class="button button-primary compact-button"
          type="button"
          :disabled="!leftItem || selectedCandidateId === null || Boolean(externalPair) || isMultiSelect"
          :title="isMultiSelect
            ? t('multiSelectDisabledHint')
            : (externalPair
              ? t('bindDisabledExternal', {
                names: (externalPair.mappingNames || [externalPair.mappingName]).filter(Boolean).join(', '),
              })
              : t('bindTitle'))"
          @click="emit('bind', selectedCandidateId)"
        >
          <Link2 />
          <span>{{ t("bind") }}</span>
        </button>
        <div class="segmented">
          <button
            v-for="option in [
              ['all', t('filterAll')],
              ['unmapped', t('filterUnmapped')],
              ['mapped', t('filterMapped')],
            ]"
            :key="option[0]"
            type="button"
            :disabled="isMultiSelect"
            :class="{ 'is-active': mappedFilter === option[0] }"
            @click="selectMappedFilter(option[0])"
          >
            {{ option[1] }}
          </button>
        </div>
        <label
          class="dedupe-toggle"
          :title="t('dedupeTitle')"
        >
          <input
            v-model="deduplicateFrames"
            type="checkbox"
            :disabled="isMultiSelect"
          >
          <span>{{ t("dedupe") }}</span>
        </label>
      </div>
    </div>

    <div
      ref="tableWrap"
      class="candidate-table-wrap"
      :class="{ 'is-multi-disabled': isMultiSelect }"
      :tabindex="isMultiSelect ? -1 : 0"
      @keydown="onTableKeyDown"
      @scroll.passive="handleScroll"
    >
      <table class="candidate-sheet">
        <thead>
          <tr>
            <th class="path-column">{{ t("colPath") }}</th>
            <th class="frame-column">{{ t("colFrame") }}</th>
            <th class="pic-column">{{ t("colPic") }}</th>
          </tr>
        </thead>
        <tbody>
          <tr
            v-if="topSpacerHeight > 0"
            class="virtual-spacer"
            aria-hidden="true"
          >
            <td
              colspan="3"
              :style="{ height: `${topSpacerHeight}px` }"
            />
          </tr>
          <template v-for="row in visibleRows" :key="row.key">
            <tr
              v-if="row.kind === 'candidate'"
              class="candidate-row"
              :class="{
                'is-active': row.candidate.id === selectedCandidateId,
                'is-low': row.candidate.score < lowConfidence,
              }"
              @click="selectCandidate(row.candidate)"
            >
              <td
                v-if="row.candidate.item.animation"
                class="path-cell"
              >
                <strong>{{ row.candidate.item.name }}</strong>
              </td>
              <td
                v-else
                class="path-cell"
                colspan="2"
              >
                <strong>{{ row.candidate.item.name }}</strong>
              </td>
              <td
                v-if="row.candidate.item.animation"
                class="frame-pic-cell"
                colspan="2"
              >
                <span class="frame-count-badge">
                  {{ row.mappedCount }} / {{ row.frameCount }}
                </span>
              </td>
              <td
                v-else
                class="pic-cell"
              />
            </tr>
            <tr
              v-else
              :data-right-id="row.candidate.id"
              :data-frame-index="row.frameIndex"
              class="frame-row"
              :class="{
                'is-active': (
                  row.candidate.id === selectedCandidateId
                  && row.frameIndex === selectedFrame
                ),
                'is-mapped': row.mapped,
              }"
              @click.stop="selectFrame(row.candidate, row.frameIndex)"
            >
              <td class="path-cell">
                <span
                  v-if="row.boundCount > 1"
                  class="frame-bind-count"
                  :title="t('boundCountTitle', { count: row.boundCount })"
                >
                  ×{{ row.boundCount }}
                </span>
              </td>
              <td class="frame-cell">
                {{ frameLabel(row.candidate.item, row.frameIndex) }}
              </td>
              <td class="pic-cell">
                <span class="sheet-thumb tiny">
                  <span
                    class="atlas-thumb"
                    :style="thumbnailStyle(
                      row.candidate.item,
                      row.frameIndex
                    )"
                  />
                </span>
              </td>
            </tr>
          </template>
          <tr
            v-if="bottomSpacerHeight > 0"
            class="virtual-spacer"
            aria-hidden="true"
          >
            <td
              colspan="3"
              :style="{ height: `${bottomSpacerHeight}px` }"
            />
          </tr>
          <tr v-if="flatRows.length === 0">
            <td colspan="3" class="table-empty">{{ t("noMatchingFiles") }}</td>
          </tr>
        </tbody>
      </table>
    </div>
  </section>
</template>
