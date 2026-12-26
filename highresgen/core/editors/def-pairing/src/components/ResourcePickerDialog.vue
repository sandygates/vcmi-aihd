<script setup>
import {
  computed,
  nextTick,
  onBeforeUnmount,
  onMounted,
  ref,
  watch,
} from "vue";
import {
  Check,
  ChevronDown,
  ChevronRight,
  Film,
  Folder,
  Image,
  Loader2,
  Search,
  X,
} from "@lucide/vue";
import { formatBytes, useDefPairingApi } from "../lib/api";
import { t } from "../lib/i18n.js";
import {
  previewRendering,
  setPreviewRendering,
} from "../lib/previewRendering.js";

const api = useDefPairingApi();

const props = defineProps({
  side: {
    type: String,
    default: "left",
  },
  busy: {
    type: Boolean,
    default: false,
  },
  error: {
    type: String,
    default: "",
  },
});

const emit = defineEmits(["close", "confirm"]);

const groups = ref([]);
const expandedIds = ref(new Set());
const selectedNodeId = ref("");
const files = ref([]);
const search = ref("");
const loadingTree = ref(false);
const loadingFiles = ref(false);
const loadError = ref("");
const currentFileId = ref("");
const previewDetail = ref(null);
const loadingPreview = ref(false);
const selectedIds = ref(new Set());
const sourceLabel = ref("");

let searchTimer = null;
let filesRequest = 0;
let previewRequest = 0;

const title = computed(() => {
  return props.side === "left"
    ? t("pickerAddTarget")
    : t("pickerAddSource");
});

const targetLabel = computed(() => {
  return props.side === "left" ? t("pickerSideTarget") : t("pickerSideSource");
});

const allNodes = computed(() => {
  const result = [];
  const parents = new Map();
  function append(nodes, depth, parentId) {
    for (const node of nodes) {
      result.push({ node, depth, parentId });
      parents.set(node.id, parentId);
      append(node.children || [], depth + 1, node.id);
    }
  }
  append(groups.value, 0, "");
  return { items: result, parents };
});

const nodeById = computed(() => {
  return new Map(allNodes.value.items.map((entry) => [entry.node.id, entry]));
});

const flatTree = computed(() => {
  const result = [];
  function append(nodes, depth) {
    for (const node of nodes) {
      result.push({ node, depth });
      if (expandedIds.value.has(node.id)) {
        append(node.children || [], depth + 1);
      }
    }
  }
  append(groups.value, 0);
  return result;
});

const selectedNode = computed(() => {
  return nodeById.value.get(selectedNodeId.value)?.node || null;
});

const selectedCount = computed(() => selectedIds.value.size);

function replaceSet(value) {
  return new Set(value);
}

function toggleExpanded(node) {
  const next = replaceSet(expandedIds.value);
  if (next.has(node.id)) {
    next.delete(node.id);
  } else {
    next.add(node.id);
  }
  expandedIds.value = next;
}

function expandParents(nodeId) {
  const next = replaceSet(expandedIds.value);
  let parentId = allNodes.value.parents.get(nodeId);
  while (parentId) {
    next.add(parentId);
    parentId = allNodes.value.parents.get(parentId);
  }
  expandedIds.value = next;
}

function firstFileNode(nodes) {
  for (const node of nodes) {
    if (Number(node.count) > 0) {
      return node;
    }
  }
  for (const node of nodes) {
    const child = firstFileNode(node.children || []);
    if (child) {
      return child;
    }
  }
  return null;
}

async function selectNode(node) {
  selectedNodeId.value = node.id;
  currentFileId.value = "";
  previewDetail.value = null;
  await loadFiles();
}

async function loadTree() {
  loadingTree.value = true;
  loadError.value = "";
  try {
    const payload = await api.request("api/resource-tree");
    groups.value = payload.groups || [];
    sourceLabel.value = payload.source || "";
    const expanded = new Set();
    for (const group of groups.value) {
      expanded.add(group.id);
    }
    expandedIds.value = expanded;
    const initialNode = firstFileNode(groups.value);
    if (initialNode) {
      expandParents(initialNode.id);
      await selectNode(initialNode);
    }
  } catch (error) {
    loadError.value = error.message;
  } finally {
    loadingTree.value = false;
  }
}

async function loadFiles() {
  const requestId = ++filesRequest;
  loadingFiles.value = true;
  loadError.value = "";
  try {
    const payload = await api.request("api/resource-files", {
      method: "POST",
      body: JSON.stringify({
        node: selectedNodeId.value,
        search: search.value.trim(),
      }),
    });
    if (requestId !== filesRequest) {
      return;
    }
    files.value = payload.items || [];
    if (!files.value.some((file) => file.id === currentFileId.value)) {
      currentFileId.value = files.value[0]?.id || "";
    }
  } catch (error) {
    if (requestId === filesRequest) {
      files.value = [];
      loadError.value = error.message;
    }
  } finally {
    if (requestId === filesRequest) {
      loadingFiles.value = false;
    }
  }
}

function queueSearch() {
  clearTimeout(searchTimer);
  searchTimer = setTimeout(() => {
    void loadFiles();
  }, 240);
}

function previewFile(file) {
  currentFileId.value = file.id;
}

function toggleFile(file) {
  const next = replaceSet(selectedIds.value);
  if (next.has(file.id)) {
    next.delete(file.id);
  } else {
    next.add(file.id);
  }
  selectedIds.value = next;
  currentFileId.value = file.id;
}

function selectAllVisible() {
  const next = replaceSet(selectedIds.value);
  for (const file of files.value) {
    next.add(file.id);
  }
  selectedIds.value = next;
}

function clearSelection() {
  selectedIds.value = new Set();
}

function close() {
  if (!props.busy) {
    emit("close");
  }
}

function confirm() {
  if (!props.busy && selectedIds.value.size) {
    emit("confirm", {
      side: props.side,
      ids: [...selectedIds.value],
    });
  }
}

const treeRef = ref(null);
const fileListRef = ref(null);

const PICKER_NAV_KEYS = new Set([
  "ArrowUp",
  "ArrowDown",
  "Home",
  "End",
  "PageUp",
  "PageDown",
]);

function onTreeNodeClick(node) {
  void selectNode(node);
  treeRef.value?.focus({ preventScroll: true });
}

function onFileRowClick(file) {
  previewFile(file);
  fileListRef.value?.focus({ preventScroll: true });
}

function scrollActiveTreeRowIntoView() {
  const row = treeRef.value?.querySelector(".resource-tree-row.is-active");
  row?.scrollIntoView({ block: "nearest" });
}

function scrollActiveFileRowIntoView() {
  const row = fileListRef.value?.querySelector(".resource-file-row.is-active");
  row?.scrollIntoView({ block: "nearest" });
}

function onTreeKeyDown(event) {
  if (event.altKey || event.ctrlKey || event.metaKey) return;
  const key = event.key;
  const list = flatTree.value;
  if (!list.length) return;
  const currentIndex = list.findIndex((entry) => entry.node.id === selectedNodeId.value);

  if (key === "ArrowRight") {
    if (currentIndex < 0) return;
    event.preventDefault();
    event.stopPropagation();
    const { node, depth } = list[currentIndex];
    if (node.children?.length && !expandedIds.value.has(node.id)) {
      toggleExpanded(node);
      return;
    }
    if (currentIndex + 1 < list.length && list[currentIndex + 1].depth > depth) {
      void selectNode(list[currentIndex + 1].node);
      void nextTick(scrollActiveTreeRowIntoView);
    }
    return;
  }

  if (key === "ArrowLeft") {
    if (currentIndex < 0) return;
    event.preventDefault();
    event.stopPropagation();
    const { node, depth } = list[currentIndex];
    if (node.children?.length && expandedIds.value.has(node.id)) {
      toggleExpanded(node);
      return;
    }
    for (let i = currentIndex - 1; i >= 0; i -= 1) {
      if (list[i].depth < depth) {
        void selectNode(list[i].node);
        void nextTick(scrollActiveTreeRowIntoView);
        return;
      }
    }
    return;
  }

  if (!PICKER_NAV_KEYS.has(key)) return;
  event.preventDefault();
  event.stopPropagation();
  const pageSize = Math.max(
    1,
    Math.floor((treeRef.value?.clientHeight || 300) / 28)
  );
  let nextIndex;
  if (currentIndex < 0) {
    nextIndex = key === "ArrowUp" || key === "End" ? list.length - 1 : 0;
  } else if (key === "ArrowUp") {
    nextIndex = Math.max(0, currentIndex - 1);
  } else if (key === "ArrowDown") {
    nextIndex = Math.min(list.length - 1, currentIndex + 1);
  } else if (key === "Home") {
    nextIndex = 0;
  } else if (key === "End") {
    nextIndex = list.length - 1;
  } else if (key === "PageUp") {
    nextIndex = Math.max(0, currentIndex - pageSize);
  } else {
    nextIndex = Math.min(list.length - 1, currentIndex + pageSize);
  }
  const target = list[nextIndex];
  if (target && target.node.id !== selectedNodeId.value) {
    void selectNode(target.node);
  }
  void nextTick(scrollActiveTreeRowIntoView);
}

function onFileListKeyDown(event) {
  if (event.altKey || event.ctrlKey || event.metaKey) return;
  const key = event.key;
  const list = files.value;
  if (!list.length) return;
  const currentIndex = list.findIndex((file) => file.id === currentFileId.value);

  if (key === " " || key === "Enter") {
    const current = list[currentIndex >= 0 ? currentIndex : 0];
    if (!current) return;
    event.preventDefault();
    event.stopPropagation();
    toggleFile(current);
    return;
  }

  if (!PICKER_NAV_KEYS.has(key)) return;
  event.preventDefault();
  event.stopPropagation();
  const pageSize = Math.max(
    1,
    Math.floor((fileListRef.value?.clientHeight || 300) / 30)
  );
  let nextIndex;
  if (currentIndex < 0) {
    nextIndex = key === "ArrowUp" || key === "End" ? list.length - 1 : 0;
  } else if (key === "ArrowUp") {
    nextIndex = Math.max(0, currentIndex - 1);
  } else if (key === "ArrowDown") {
    nextIndex = Math.min(list.length - 1, currentIndex + 1);
  } else if (key === "Home") {
    nextIndex = 0;
  } else if (key === "End") {
    nextIndex = list.length - 1;
  } else if (key === "PageUp") {
    nextIndex = Math.max(0, currentIndex - pageSize);
  } else {
    nextIndex = Math.min(list.length - 1, currentIndex + pageSize);
  }
  const target = list[nextIndex];
  if (target) {
    previewFile(target);
    void nextTick(scrollActiveFileRowIntoView);
  }
}

function onKeyDown(event) {
  if (event.key === "Escape") {
    close();
  }
}

watch(currentFileId, async (id) => {
  previewDetail.value = null;
  if (!id) {
    loadingPreview.value = false;
    return;
  }
  const requestId = ++previewRequest;
  loadingPreview.value = true;
  loadError.value = "";
  try {
    const detail = await api.request(
      `api/resource-detail/${encodeURIComponent(id)}`
    );
    if (requestId === previewRequest) {
      previewDetail.value = detail;
    }
  } catch (error) {
    if (requestId === previewRequest) {
      loadError.value = error.message;
    }
  } finally {
    if (requestId === previewRequest) {
      loadingPreview.value = false;
    }
  }
});

watch(search, queueSearch);

onMounted(() => {
  window.addEventListener("keydown", onKeyDown);
  void loadTree();
});

onBeforeUnmount(() => {
  clearTimeout(searchTimer);
  window.removeEventListener("keydown", onKeyDown);
});
</script>

<template>
  <div class="resource-picker-backdrop" @click.self="close">
    <section
      class="resource-picker-dialog"
      role="dialog"
      aria-modal="true"
      :aria-label="title"
    >
      <header class="resource-picker-heading">
        <div>
          <strong>{{ title }}</strong>
          <span>
            {{ sourceLabel ? `${sourceLabel} · ` : "" }}{{ targetLabel }}
            {{ t("pickerHint") }}
          </span>
        </div>
        <button
          class="icon-button"
          type="button"
          :title="t('close')"
          :disabled="busy"
          @click="close"
        >
          <X />
        </button>
      </header>

      <div class="resource-picker-body">
        <aside class="resource-picker-tree-pane">
          <div class="resource-picker-pane-heading">
            <strong>{{ t("pickerCategories") }}</strong>
            <span v-if="loadingTree">
              <Loader2 class="spin" />
            </span>
          </div>
          <div
            ref="treeRef"
            class="resource-picker-tree"
            tabindex="0"
            @keydown="onTreeKeyDown"
          >
            <button
              v-for="{ node, depth } in flatTree"
              :key="node.id"
              class="resource-tree-row"
              :class="{ 'is-active': selectedNodeId === node.id }"
              type="button"
              tabindex="-1"
              :style="{ paddingLeft: `${7 + depth * 16}px` }"
              @click="onTreeNodeClick(node)"
            >
              <span
                v-if="node.children?.length"
                class="resource-tree-toggle"
                @click.stop="toggleExpanded(node)"
              >
                <ChevronDown v-if="expandedIds.has(node.id)" />
                <ChevronRight v-else />
              </span>
              <span v-else class="resource-tree-toggle" />
              <Folder />
              <span class="resource-tree-name">{{ node.name }}</span>
              <span class="resource-tree-count">
                {{ node.count || node.totalCount }}
              </span>
            </button>
            <div v-if="!loadingTree && !flatTree.length" class="picker-empty">
              {{ t("pickerNoCategories") }}
            </div>
          </div>
        </aside>

        <section class="resource-picker-files-pane">
          <div class="resource-picker-pane-heading">
            <strong>{{ t("pickerFiles") }}</strong>
            <span v-if="selectedNode?.path">{{ selectedNode.path }}</span>
          </div>
          <div class="resource-file-toolbar">
            <label class="search-field">
              <Search />
              <input
                v-model="search"
                type="search"
                :placeholder="t('pickerSearchPlaceholder')"
              >
            </label>
            <button
              class="button button-secondary compact-button"
              type="button"
              :disabled="!files.length"
              @click="selectAllVisible"
            >
              {{ t("pickerSelectAll") }}
            </button>
            <button
              class="button button-secondary compact-button"
              type="button"
              :disabled="!selectedCount"
              @click="clearSelection"
            >
              {{ t("pickerClear") }}
            </button>
          </div>
          <div
            ref="fileListRef"
            class="resource-file-list"
            tabindex="0"
            @keydown="onFileListKeyDown"
          >
            <div class="resource-file-list-heading">
              <span />
              <span>{{ t("pickerColFile") }}</span>
              <span>{{ t("pickerColPath") }}</span>
              <span>{{ t("pickerColType") }}</span>
            </div>
            <button
              v-for="file in files"
              :key="file.id"
              class="resource-file-row"
              :class="{
                'is-active': currentFileId === file.id,
                'is-selected': selectedIds.has(file.id),
              }"
              type="button"
              tabindex="-1"
              @click="onFileRowClick(file)"
              @dblclick="toggleFile(file)"
            >
              <span
                class="resource-file-check"
                :class="{ 'is-checked': selectedIds.has(file.id) }"
                @click.stop="toggleFile(file)"
              >
                <Check v-if="selectedIds.has(file.id)" />
              </span>
              <span class="resource-file-name">
                <Film v-if="file.animation" />
                <Image v-else />
                {{ file.name }}
              </span>
              <span class="resource-file-path" :title="file.path">
                {{ file.path }}
              </span>
              <span class="resource-file-type">
                {{ file.animation ? "DEF" : (file.extension || "IMG").toUpperCase() }}
              </span>
            </button>
            <div
              v-if="loadingFiles"
              class="picker-loading"
            >
              <Loader2 class="spin" />
              {{ t("pickerLoadingFiles") }}
            </div>
            <div
              v-else-if="!files.length"
              class="picker-empty"
            >
              {{ search ? t("noMatchingFiles") : t("pickerNoDirectFiles") }}
            </div>
          </div>
        </section>

        <aside class="resource-picker-preview-pane">
          <div class="resource-picker-pane-heading">
            <strong>{{ t("pickerPreview") }}</strong>
            <div class="resource-preview-heading-right">
              <span v-if="previewDetail?.name">{{ previewDetail.name }}</span>
              <div
                class="segmented preview-rendering-toggle is-compact"
                role="group"
                :aria-label="t('renderingAria')"
              >
                <button
                  type="button"
                  :class="{ 'is-active': previewRendering === 'pixelated' }"
                  :aria-pressed="String(previewRendering === 'pixelated')"
                  :title="t('renderingPixelatedTitle')"
                  @click="setPreviewRendering('pixelated')"
                >
                  {{ t("renderingPixelated") }}
                </button>
                <button
                  type="button"
                  :class="{ 'is-active': previewRendering === 'smooth' }"
                  :aria-pressed="String(previewRendering === 'smooth')"
                  :title="t('renderingSmoothTitle')"
                  @click="setPreviewRendering('smooth')"
                >
                  {{ t("renderingSmooth") }}
                </button>
              </div>
            </div>
          </div>
          <div
            class="resource-preview-stage"
            :data-preview-rendering="previewRendering"
          >
            <div v-if="loadingPreview" class="picker-loading">
              <Loader2 class="spin" />
              {{ t("pickerLoadingPreview") }}
            </div>
            <img
              v-else-if="previewDetail?.preview"
              :src="previewDetail.preview"
              :alt="previewDetail.name"
            >
            <div v-else class="picker-empty">
              {{ t("pickerSelectToPreview") }}
            </div>
          </div>
          <div v-if="previewDetail" class="resource-preview-meta">
            <strong :title="previewDetail.path">
              {{ previewDetail.path }}
            </strong>
            <span>
              {{ previewDetail.width }}×{{ previewDetail.height }}
              {{ t("pickerFramesSuffix", { count: previewDetail.frameCount }) }}
              · {{ formatBytes(previewDetail.size) }}
            </span>
          </div>
        </aside>
      </div>

      <footer class="resource-picker-footer">
        <span v-if="error || loadError" class="resource-picker-error">
          {{ error || loadError }}
        </span>
        <span v-else class="resource-picker-selection">
          {{ t("pickerSelectedCount", { count: selectedCount }) }}
        </span>
        <button
          class="button button-secondary compact-button"
          type="button"
          :disabled="busy"
          @click="close"
        >
          {{ t("cancel") }}
        </button>
        <button
          class="button button-primary compact-button"
          type="button"
          :disabled="busy || !selectedCount"
          @click="confirm"
        >
          <Loader2 v-if="busy" class="spin" />
          <Check v-else />
          {{ busy ? t("pickerAdding") : t("pickerConfirmAdd") }}
        </button>
      </footer>
    </section>
  </div>
</template>
