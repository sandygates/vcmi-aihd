<script setup>
import { computed, nextTick, onBeforeUnmount, onMounted, ref, watch } from "vue";
import {
  Check,
  ChevronDown,
  ChevronLeft,
  ChevronRight,
  Film,
  Folder,
  Images,
  X,
} from "@lucide/vue";
import { t } from "../../lib/i18n.js";
import {
  previewRendering,
  setPreviewRendering,
} from "../../lib/previewRendering.js";
import { formatBytes } from "../../lib/format.js";
import {
  ALL_NODE_ID,
  animationChangesCallbacks,
  animationChangesState as state,
  buildFilteredChangeTree,
  closeAnimationChangesPanel,
} from "../../stores/animationChangesStore.js";

const searchInputRef = ref(null);
const previewStageRef = ref(null);
const previewImgRef = ref(null);
const previewImgStyle = ref({});
let previewStageObserver = null;
let previewRequest = 0;
let playbackTimer = null;
const frameCache = new Map();

function updatePreviewImgFit() {
  const stage = previewStageRef.value;
  const img = previewImgRef.value;
  if (!stage || !img || !img.naturalWidth || !img.naturalHeight) {
    previewImgStyle.value = {};
    return;
  }
  const style = getComputedStyle(stage);
  const padX = (Number.parseFloat(style.paddingLeft) || 0) + (Number.parseFloat(style.paddingRight) || 0);
  const padY = (Number.parseFloat(style.paddingTop) || 0) + (Number.parseFloat(style.paddingBottom) || 0);
  const availW = Math.max(1, stage.clientWidth - padX - 2);
  const availH = Math.max(1, stage.clientHeight - padY - 2);
  const scale = Math.min(10, availW / img.naturalWidth, availH / img.naturalHeight);
  previewImgStyle.value = {
    width: `${Math.max(1, Math.floor(img.naturalWidth * scale))}px`,
    height: `${Math.max(1, Math.floor(img.naturalHeight * scale))}px`,
  };
}

function formatReason(reason) {
  if (!reason) return "";
  const key = `animationChanges.reasons.${reason}`;
  const translated = t(key);
  return translated === key ? reason : translated;
}

function stopPlayback() {
  state.previewPlaying = false;
  clearTimeout(playbackTimer);
  playbackTimer = null;
}

function clearPreviewState() {
  stopPlayback();
  previewRequest += 1;
  state.previewDetail = null;
  state.loadingPreview = false;
  state.previewFrame = 0;
  state.previewFrameSrc = "";
  frameCache.clear();
}

const changeById = computed(() => new Map(state.changes.map((item) => [item.id, item])));
const toAnimationCount = computed(() => state.changes.filter((item) => item.animation).length);
const toPackedCount = computed(() => state.changes.filter((item) => !item.animation).length);

const groups = computed(() => {
  const changeIdSet = new Set(state.changes.map((item) => item.id));
  return buildFilteredChangeTree(state.treeRoot, changeIdSet, t);
});

const nodeById = computed(() => {
  const map = new Map();
  const walk = (nodes) => {
    for (const node of nodes || []) {
      map.set(node.id, node);
      walk(node.children);
    }
  };
  walk(groups.value);
  return map;
});

const flatTree = computed(() => {
  const result = [];
  const walk = (nodes, depth) => {
    for (const node of nodes || []) {
      result.push({ node, depth });
      if (state.expandedIds.has(node.id)) {
        walk(node.children, depth + 1);
      }
    }
  };
  walk(groups.value, 0);
  return result;
});

const selectedNode = computed(() => (
  state.selectedNodeId === ALL_NODE_ID
    ? null
    : nodeById.value.get(state.selectedNodeId) || null
));

const visibleFiles = computed(() => {
  const query = state.search.trim().toLocaleLowerCase();
  const allowedIds = selectedNode.value ? selectedNode.value.subtreeIds : null;
  return state.changes.filter((item) => {
    if (allowedIds && !allowedIds.has(item.id)) return false;
    if (state.directionFilter === "to-animation" && !item.animation) return false;
    if (state.directionFilter === "to-packed" && item.animation) return false;
    if (!query) return true;
    const haystack = [
      item.fileName,
      item.path,
      item.name,
      item.reason,
      formatReason(item.reason),
    ]
      .filter(Boolean)
      .join(" ")
      .toLocaleLowerCase();
    return haystack.includes(query);
  });
});

const currentChange = computed(() => changeById.value.get(state.currentFileId) || null);
const selectedCount = computed(() => state.selectedIds.size);

const subtitle = computed(() => {
  const parts = [];
  if (state.sourceLabel) parts.push(state.sourceLabel);
  parts.push(t("animationChanges.subtitleChecked", { count: state.totalDefCount }));
  parts.push(
    t("animationChanges.subtitlePending", {
      total: state.changes.length,
      toAnim: toAnimationCount.value,
      toAtlas: toPackedCount.value,
    })
  );
  if (state.skippedCount > 0) {
    parts.push(t("animationChanges.subtitleSkipped", { count: state.skippedCount }));
  }
  parts.push(t("animationChanges.subtitleHint"));
  return parts.join(" · ");
});

const frameCount = computed(() => Math.max(
  1,
  Number(state.previewDetail?.frameCount || currentChange.value?.frameCount || 1)
));

function toggleExpanded(node) {
  const next = new Set(state.expandedIds);
  if (next.has(node.id)) next.delete(node.id);
  else next.add(node.id);
  state.expandedIds = next;
}

function toggleFile(file) {
  const next = new Set(state.selectedIds);
  if (next.has(file.id)) next.delete(file.id);
  else next.add(file.id);
  state.selectedIds = next;
  state.currentFileId = file.id;
}

function selectAllVisible() {
  const next = new Set(state.selectedIds);
  for (const file of visibleFiles.value) next.add(file.id);
  state.selectedIds = next;
}

function clearSelection() {
  state.selectedIds = new Set();
}

function frameSrcFor(frameIndex) {
  const detail = state.previewDetail;
  if (!detail) return "";
  const count = Math.max(1, Number(detail.frameCount || 1));
  const normalized = ((frameIndex % count) + count) % count;
  if (normalized === 0 && detail.preview) return detail.preview;
  if (typeof animationChangesCallbacks.frameImageUrl === "function") {
    return animationChangesCallbacks.frameImageUrl(
      detail.id,
      normalized,
      detail.previewVersion || ""
    );
  }
  return detail.preview || "";
}

function preloadFrame(frameIndex) {
  const src = frameSrcFor(frameIndex);
  if (!src || frameCache.has(src)) return Promise.resolve(src);
  return new Promise((resolve) => {
    const image = new Image();
    image.onload = () => {
      frameCache.set(src, image);
      resolve(src);
    };
    image.onerror = () => resolve(src);
    image.src = src;
  });
}

function showFrame(frameIndex) {
  const count = frameCount.value;
  const normalized = ((frameIndex % count) + count) % count;
  state.previewFrame = normalized;
  state.previewFrameSrc = frameSrcFor(normalized);
  if (count > 1) void preloadFrame((normalized + 1) % count);
}

function stepFrame(delta) {
  stopPlayback();
  showFrame(state.previewFrame + delta);
}

function scheduleNextFrame(requestToken) {
  clearTimeout(playbackTimer);
  playbackTimer = setTimeout(async () => {
    if (!state.previewPlaying || requestToken !== previewRequest) return;
    const nextFrame = (state.previewFrame + 1) % frameCount.value;
    const src = await preloadFrame(nextFrame);
    if (!state.previewPlaying || requestToken !== previewRequest) return;
    state.previewFrame = nextFrame;
    state.previewFrameSrc = src;
    scheduleNextFrame(requestToken);
  }, 120);
}

function togglePlayback() {
  if (frameCount.value <= 1 || !state.previewDetail) return;
  if (state.previewPlaying) {
    stopPlayback();
    return;
  }
  state.previewPlaying = true;
  scheduleNextFrame(previewRequest);
}

async function loadCurrentPreview(id) {
  clearPreviewState();
  state.loadError = "";
  if (!id || typeof animationChangesCallbacks.loadDetail !== "function") return;
  const requestToken = ++previewRequest;
  state.loadingPreview = true;
  try {
    const detail = await animationChangesCallbacks.loadDetail(id);
    if (requestToken !== previewRequest) return;
    state.previewDetail = detail;
    state.previewFrame = 0;
    state.previewFrameSrc = frameSrcFor(0);
    if (Number(detail?.frameCount || 1) > 1) void preloadFrame(1);
  } catch (error) {
    if (requestToken === previewRequest) {
      state.loadError = error?.message || String(error);
    }
  } finally {
    if (requestToken === previewRequest) {
      state.loadingPreview = false;
    }
  }
}

async function confirmApply() {
  if (
    state.busy
    || !state.selectedIds.size
    || typeof animationChangesCallbacks.onConfirm !== "function"
  ) {
    return;
  }
  const items = state.changes.filter((item) => state.selectedIds.has(item.id));
  if (!items.length) return;
  state.busy = true;
  state.error = "";
  try {
    await animationChangesCallbacks.onConfirm(items);
    clearPreviewState();
    state.open = false;
  } catch (error) {
    state.error = error?.message || String(error);
  } finally {
    state.busy = false;
  }
}

function closePanel() {
  if (state.busy) return;
  clearPreviewState();
  closeAnimationChangesPanel();
}

function locateCurrent() {
  if (
    !currentChange.value
    || typeof animationChangesCallbacks.onLocate !== "function"
    || state.busy
  ) {
    return;
  }
  const targetId = currentChange.value.id;
  closePanel();
  animationChangesCallbacks.onLocate(targetId);
}

function onKeyDown(event) {
  if (!state.open) return;
  if (event.key === "Escape") {
    event.preventDefault();
    event.stopImmediatePropagation();
    closePanel();
    return;
  }
  if (
    (event.key === "ArrowUp" || event.key === "ArrowDown")
    && !(event.target instanceof HTMLInputElement)
    && !(event.target instanceof HTMLTextAreaElement)
  ) {
    const list = visibleFiles.value;
    if (!list.length) return;
    event.preventDefault();
    const currentIndex = list.findIndex((item) => item.id === state.currentFileId);
    const nextIndex = currentIndex < 0
      ? 0
      : event.key === "ArrowDown"
        ? Math.min(list.length - 1, currentIndex + 1)
        : Math.max(0, currentIndex - 1);
    state.currentFileId = list[nextIndex].id;
  }
}

watch(visibleFiles, (list) => {
  if (!state.open) return;
  if (!list.some((item) => item.id === state.currentFileId)) {
    state.currentFileId = list[0]?.id || "";
  }
});

watch(() => [state.open, state.currentFileId], ([open, id]) => {
  if (!open) {
    clearPreviewState();
    return;
  }
  void loadCurrentPreview(id);
});

watch(() => state.open, (open) => {
  if (open) {
    nextTick(() => {
      searchInputRef.value?.focus();
      if (typeof ResizeObserver === "function" && previewStageRef.value) {
        previewStageObserver?.disconnect();
        previewStageObserver = new ResizeObserver(() => updatePreviewImgFit());
        previewStageObserver.observe(previewStageRef.value);
      }
      updatePreviewImgFit();
    });
  } else {
    previewStageObserver?.disconnect();
    previewStageObserver = null;
  }
});

onMounted(() => document.addEventListener("keydown", onKeyDown, true));
onBeforeUnmount(() => {
  clearPreviewState();
  previewStageObserver?.disconnect();
  document.removeEventListener("keydown", onKeyDown, true);
});
</script>

<template>
  <div
    v-if="state.open"
    class="resource-picker-backdrop"
    @mousedown.self="closePanel"
  >
    <section
      class="resource-picker-dialog"
      role="dialog"
      aria-modal="true"
      :aria-label="t('animationChanges.dialogAria')"
    >
      <header class="resource-picker-heading">
        <div>
          <strong>{{ t("animationChanges.title") }}</strong>
          <span>{{ subtitle }}</span>
        </div>
        <button
          class="icon-button"
          type="button"
          :title="t('common.close')"
          :aria-label="t('common.close')"
          :disabled="state.busy"
          @click="closePanel"
        >
          <X class="button-icon" />
        </button>
      </header>

      <div class="resource-picker-body">
        <aside class="resource-picker-tree-pane">
          <div class="resource-picker-pane-heading">
            <strong>{{ t("animationChanges.categoriesHeading") }}</strong>
            <span>{{ t("animationChanges.changesCount", { count: state.changes.length }) }}</span>
          </div>
          <div class="resource-picker-tree">
            <button
              class="resource-tree-row is-builtin"
              :class="{ 'is-active': state.selectedNodeId === ALL_NODE_ID }"
              type="button"
              style="padding-left: 7px"
              @click="state.selectedNodeId = ALL_NODE_ID"
            >
              <span class="resource-tree-toggle" />
              <Folder class="button-icon" />
              <span class="resource-tree-name">{{ t("animationChanges.allChanges") }}</span>
              <span class="resource-tree-count">{{ state.changes.length }}</span>
            </button>
            <button
              v-for="{ node, depth } in flatTree"
              :key="node.id"
              class="resource-tree-row"
              :class="{
                'is-active': state.selectedNodeId === node.id,
                'is-builtin': Boolean(node.builtIn),
              }"
              type="button"
              :style="{ paddingLeft: (7 + depth * 16) + 'px' }"
              @click="state.selectedNodeId = node.id"
            >
              <span
                v-if="node.children && node.children.length"
                class="resource-tree-toggle"
                @click.stop="toggleExpanded(node)"
              >
                <ChevronDown v-if="state.expandedIds.has(node.id)" class="button-icon" />
                <ChevronRight v-else class="button-icon" />
              </span>
              <span v-else class="resource-tree-toggle" />
              <Folder class="button-icon" />
              <span class="resource-tree-name" :title="node.path">{{ node.name }}</span>
              <span class="resource-tree-count">{{ node.totalCount }}</span>
            </button>
            <div v-if="!state.changes.length" class="picker-empty">
              {{ t("animationChanges.noRemaining") }}
            </div>
          </div>
        </aside>

        <section class="resource-picker-files-pane">
          <div class="resource-picker-pane-heading">
            <strong>{{ t("animationChanges.filesHeading") }}</strong>
            <span>{{ selectedNode ? selectedNode.path : t("animationChanges.allChanges") }}</span>
          </div>
          <div class="resource-file-toolbar">
            <label class="search-box">
              <span>{{ t("common.search") }}</span>
              <input
                ref="searchInputRef"
                v-model="state.search"
                type="search"
                :placeholder="t('animationChanges.searchPlaceholder')"
              >
            </label>
            <div class="segmented resource-change-filter" role="group" :aria-label="t('animationChanges.filterAria')">
              <button
                class="segment"
                :class="{ active: state.directionFilter === 'all' }"
                type="button"
                @click="state.directionFilter = 'all'"
              >
                {{ t("animationChanges.filterAll", { count: state.changes.length }) }}
              </button>
              <button
                class="segment"
                :class="{ active: state.directionFilter === 'to-animation' }"
                type="button"
                @click="state.directionFilter = 'to-animation'"
              >
                {{ t("animationChanges.filterToAnim", { count: toAnimationCount }) }}
              </button>
              <button
                class="segment"
                :class="{ active: state.directionFilter === 'to-packed' }"
                type="button"
                @click="state.directionFilter = 'to-packed'"
              >
                {{ t("animationChanges.filterToAtlas", { count: toPackedCount }) }}
              </button>
            </div>
            <button
              class="button secondary compact"
              type="button"
              :disabled="!visibleFiles.length || state.busy"
              @click="selectAllVisible"
            >
              {{ t("animationChanges.selectAll") }}
            </button>
            <button
              class="button secondary compact"
              type="button"
              :disabled="!selectedCount || state.busy"
              @click="clearSelection"
            >
              {{ t("common.clear") }}
            </button>
          </div>
          <div class="resource-file-list">
            <div class="resource-file-list-heading">
              <span />
              <span>{{ t("animationChanges.colFile") }}</span>
              <span>{{ t("animationChanges.colPath") }}</span>
              <span>{{ t("animationChanges.colChange") }}</span>
            </div>
            <button
              v-for="file in visibleFiles"
              :key="file.id"
              class="resource-file-row"
              :class="{
                'is-active': state.currentFileId === file.id,
                'is-selected': state.selectedIds.has(file.id),
              }"
              type="button"
              @click="state.currentFileId = file.id"
              @dblclick="toggleFile(file)"
            >
              <span
                class="resource-file-check"
                :class="{ 'is-checked': state.selectedIds.has(file.id) }"
                @click.stop="toggleFile(file)"
              >
                <Check v-if="state.selectedIds.has(file.id)" class="button-icon" />
              </span>
              <span class="resource-file-name" :title="file.fileName">
                <Film v-if="file.animation" class="button-icon" />
                <Images v-else class="button-icon" />
                <span>{{ file.fileName }}</span>
              </span>
              <span class="resource-file-path" :title="file.path">{{ file.path }}</span>
              <span
                class="resource-file-change"
                :class="file.animation ? 'to-animation' : 'to-packed'"
                :title="formatReason(file.reason)"
              >
                {{ file.animation ? t("animationChanges.atlasToAnim") : t("animationChanges.animToAtlas") }}
              </span>
            </button>
            <div v-if="!visibleFiles.length" class="picker-empty">
              {{ state.search ? t("animationChanges.emptySearch") : t("animationChanges.emptyCategory") }}
            </div>
          </div>
        </section>

        <aside class="resource-picker-preview-pane">
          <div class="resource-picker-pane-heading">
            <strong>{{ t("animationChanges.previewHeading") }}</strong>
            <div class="resource-preview-heading-right">
              <span v-if="currentChange">{{ currentChange.fileName }}</span>
              <div
                class="segmented preview-rendering-toggle is-compact"
                role="group"
                :aria-label="t('preview.renderingAria')"
              >
                <button
                  class="segment"
                  :class="{ active: previewRendering === 'pixelated' }"
                  type="button"
                  :aria-pressed="String(previewRendering === 'pixelated')"
                  :title="t('preview.renderingPixelatedTitle')"
                  @click="setPreviewRendering('pixelated')"
                >
                  <span>{{ t("preview.renderingPixelated") }}</span>
                </button>
                <button
                  class="segment"
                  :class="{ active: previewRendering === 'smooth' }"
                  type="button"
                  :aria-pressed="String(previewRendering === 'smooth')"
                  :title="t('preview.renderingSmoothTitle')"
                  @click="setPreviewRendering('smooth')"
                >
                  <span>{{ t("preview.renderingSmooth") }}</span>
                </button>
              </div>
              <button
                v-if="currentChange"
                class="button secondary compact resource-locate-button"
                type="button"
                :title="t('animationChanges.locateTitle')"
                :disabled="state.busy"
                @click="locateCurrent"
              >
                {{ t("animationChanges.locate") }}
              </button>
            </div>
          </div>
          <div
            ref="previewStageRef"
            class="resource-preview-stage"
            :data-preview-rendering="previewRendering"
          >
            <div v-if="state.loadingPreview" class="picker-loading">
              {{ t("animationChanges.loadingPreview") }}
            </div>
            <img
              v-else-if="state.previewFrameSrc"
              ref="previewImgRef"
              :src="state.previewFrameSrc"
              :alt="currentChange?.fileName || t('animationChanges.previewHeading')"
              :style="previewImgStyle"
              @load="updatePreviewImgFit"
            >
            <div v-else class="picker-empty">
              {{ t("animationChanges.selectToPreview") }}
            </div>
          </div>
          <div
            v-if="state.previewDetail && frameCount > 1"
            class="resource-preview-controls"
          >
            <button
              class="icon-button"
              type="button"
              :title="t('preview.prevFrame')"
              :aria-label="t('preview.prevFrame')"
              @click="stepFrame(-1)"
            >
              <ChevronLeft class="button-icon" />
            </button>
            <button
              class="button secondary compact"
              type="button"
              @click="togglePlayback"
            >
              {{ state.previewPlaying ? t("preview.pause") : t("preview.play") }}
            </button>
            <button
              class="icon-button"
              type="button"
              :title="t('preview.nextFrame')"
              :aria-label="t('preview.nextFrame')"
              @click="stepFrame(1)"
            >
              <ChevronRight class="button-icon" />
            </button>
            <span class="resource-preview-frame-counter">
              {{ t("animationChanges.frameCounter", { current: state.previewFrame + 1, total: frameCount }) }}
            </span>
          </div>
          <div v-if="currentChange" class="resource-preview-meta">
            <strong :title="currentChange.path">{{ currentChange.path }}</strong>
            <span v-if="state.previewDetail">
              {{ state.previewDetail.width }}×{{ state.previewDetail.height }}
              · {{ t("animationChanges.framesSuffix", { count: frameCount }) }}
              · {{ formatBytes(state.previewDetail.size) }}
            </span>
            <span>
              {{ currentChange.animation ? t("animationChanges.atlasToAnim") : t("animationChanges.animToAtlas") }}
              <template v-if="currentChange.reason">
                · {{ t("animationChanges.reasonPrefix", { reason: formatReason(currentChange.reason) }) }}
              </template>
            </span>
          </div>
        </aside>
      </div>

      <footer class="resource-picker-footer">
        <span v-if="state.error || state.loadError" class="resource-picker-error">
          {{ state.error || state.loadError }}
        </span>
        <span v-else-if="selectedCount > 0" class="resource-picker-selection">
          {{ t("animationChanges.footerSelected", { selected: selectedCount, total: state.changes.length }) }}
        </span>
        <span v-else class="resource-picker-selection">
          {{ t("animationChanges.footerNone") }}
        </span>
        <button
          class="button secondary compact"
          type="button"
          :disabled="state.busy"
          @click="closePanel"
        >
          {{ t("common.cancel") }}
        </button>
        <button
          class="button primary compact"
          type="button"
          :disabled="state.busy || !selectedCount"
          @click="confirmApply"
        >
          {{ state.busy ? t("animationChanges.updating") : t("animationChanges.applyButton", { count: selectedCount }) }}
        </button>
      </footer>
    </section>
  </div>
</template>
