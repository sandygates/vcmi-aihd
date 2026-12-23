(() => {
  "use strict";

  const {
    computed,
    createApp,
    nextTick,
    onBeforeUnmount,
    onMounted,
    reactive,
    ref,
    watch,
  } = Vue;

  const ALL_NODE_ID = "__all__";

  const t = (key, params) => (
    window.VcmiHighresI18n ? window.VcmiHighresI18n.t(key, params) : key
  );

  function formatBytes(value) {
    const bytes = Number(value || 0);
    if (!Number.isFinite(bytes) || bytes <= 0) {
      return "-";
    }
    if (bytes < 1024) {
      return `${bytes} B`;
    }
    if (bytes < 1024 * 1024) {
      return `${(bytes / 1024).toFixed(1)} KB`;
    }
    return `${(bytes / (1024 * 1024)).toFixed(2)} MB`;
  }

  function formatReason(reason) {
    if (!reason) {
      return "";
    }
    const key = `animationChanges.reasons.${reason}`;
    const translated = t(key);
    return translated === key ? reason : translated;
  }

  function buildFilteredTree(treeRoot, changeIdSet) {
    const matchedIds = new Set();
    const visit = (node, parentPath) => {
      if (!node) {
        return null;
      }
      const name = node.virtualGroup
        ? t("tree.fileStructure")
        : String(node.name || "");
      const path = parentPath ? `${parentPath} / ${name}` : name;
      const directIds = [];
      for (const id of node.fileIds || []) {
        if (changeIdSet.has(id)) {
          directIds.push(id);
          matchedIds.add(id);
        }
      }
      const children = [];
      const subtreeIds = new Set(directIds);
      for (const child of node.children || []) {
        const filteredChild = visit(child, path);
        if (filteredChild) {
          children.push(filteredChild);
          for (const id of filteredChild.subtreeIds) {
            subtreeIds.add(id);
          }
        }
      }
      if (!subtreeIds.size) {
        return null;
      }
      return {
        id: String(node.id || path),
        name,
        path,
        count: directIds.length,
        totalCount: subtreeIds.size,
        subtreeIds,
        children,
      };
    };

    const roots = [];
    if (treeRoot) {
      if (treeRoot.virtualRoot || treeRoot.configuredRoot) {
        const directRootIds = (treeRoot.fileIds || []).filter((id) => {
          if (changeIdSet.has(id)) {
            matchedIds.add(id);
            return true;
          }
          return false;
        });
        if (directRootIds.length) {
          roots.push({
            id: String(treeRoot.id || "root"),
            name: String(treeRoot.name || t("tree.rootFallback")),
            path: String(treeRoot.name || t("tree.rootFallback")),
            count: directRootIds.length,
            totalCount: directRootIds.length,
            subtreeIds: new Set(directRootIds),
            children: [],
          });
        }
        for (const child of treeRoot.children || []) {
          const filtered = visit(child, "");
          if (filtered) {
            roots.push(filtered);
          }
        }
      } else {
        const filtered = visit(treeRoot, "");
        if (filtered) {
          roots.push(filtered);
        }
      }
    }

    const unmatchedIds = [...changeIdSet].filter((id) => !matchedIds.has(id));
    if (unmatchedIds.length) {
      const otherLabel = t("animationChanges.otherResources");
      roots.push({
        id: "__other__",
        name: otherLabel,
        path: otherLabel,
        count: unmatchedIds.length,
        totalCount: unmatchedIds.length,
        subtreeIds: new Set(unmatchedIds),
        children: [],
      });
    }
    return roots;
  }

  const state = reactive({
    open: false,
    sourceLabel: "",
    totalDefCount: 0,
    classifiedCount: 0,
    skippedCount: 0,
    changes: [],
    treeRoot: null,
    selectedNodeId: ALL_NODE_ID,
    expandedIds: new Set(),
    search: "",
    directionFilter: "all",
    currentFileId: "",
    selectedIds: new Set(),
    busy: false,
    error: "",
    loadError: "",
    previewDetail: null,
    loadingPreview: false,
    previewFrame: 0,
    previewPlaying: false,
    previewFrameSrc: "",
  });

  let callbacks = {
    loadDetail: null,
    frameImageUrl: null,
    onConfirm: null,
    onLocate: null,
  };
  let previewRequest = 0;
  let playbackTimer = null;
  let frameCache = new Map();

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

  function expandAllNodes(nodes, targetSet) {
    for (const node of nodes || []) {
      if (node.children?.length) {
        targetSet.add(node.id);
        expandAllNodes(node.children, targetSet);
      }
    }
  }

  function openPanel(options = {}) {
    clearPreviewState();
    callbacks = {
      loadDetail: options.loadDetail || null,
      frameImageUrl: options.frameImageUrl || null,
      onConfirm: options.onConfirm || null,
      onLocate: options.onLocate || null,
    };
    state.sourceLabel = String(options.sourceLabel || "");
    state.totalDefCount = Number(options.totalDefCount || 0);
    state.classifiedCount = Number(options.classifiedCount || 0);
    state.skippedCount = Number(options.skippedCount || 0);
    state.changes = Array.isArray(options.changes)
      ? options.changes.map((item) => ({ ...item }))
      : [];
    state.treeRoot = options.treeRoot || null;
    state.selectedNodeId = ALL_NODE_ID;
    state.search = "";
    state.directionFilter = "all";
    state.selectedIds = new Set(state.changes.map((item) => item.id));
    state.busy = false;
    state.error = "";
    state.loadError = "";

    const changeIdSet = new Set(state.changes.map((item) => item.id));
    const filteredGroups = buildFilteredTree(state.treeRoot, changeIdSet);
    const expanded = new Set();
    expandAllNodes(filteredGroups, expanded);
    state.expandedIds = expanded;
    state.currentFileId = state.changes[0]?.id || "";
    state.open = true;
  }

  function closePanel() {
    if (state.busy) {
      return;
    }
    clearPreviewState();
    state.open = false;
  }

  window.AihdAnimationChangesPanel = {
    open: openPanel,
    close: closePanel,
    isOpen: () => state.open,
  };

  const AnimationChangesPanel = {
    setup() {
      const dialogRef = ref(null);
      const searchInputRef = ref(null);

      const changeById = computed(() => {
        return new Map(state.changes.map((item) => [item.id, item]));
      });

      const toAnimationCount = computed(() => {
        return state.changes.filter((item) => item.animation).length;
      });

      const toPackedCount = computed(() => {
        return state.changes.filter((item) => !item.animation).length;
      });

      const groups = computed(() => {
        const changeIdSet = new Set(state.changes.map((item) => item.id));
        return buildFilteredTree(state.treeRoot, changeIdSet);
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

      const selectedNode = computed(() => {
        if (state.selectedNodeId === ALL_NODE_ID) {
          return null;
        }
        return nodeById.value.get(state.selectedNodeId) || null;
      });

      const visibleFiles = computed(() => {
        const query = state.search.trim().toLocaleLowerCase();
        const node = selectedNode.value;
        const allowedIds = node ? node.subtreeIds : null;
        return state.changes.filter((item) => {
          if (allowedIds && !allowedIds.has(item.id)) {
            return false;
          }
          if (state.directionFilter === "to-animation" && !item.animation) {
            return false;
          }
          if (state.directionFilter === "to-packed" && item.animation) {
            return false;
          }
          if (!query) {
            return true;
          }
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

      const currentChange = computed(() => {
        return changeById.value.get(state.currentFileId) || null;
      });

      const selectedCount = computed(() => state.selectedIds.size);

      const subtitle = computed(() => {
        const parts = [];
        if (state.sourceLabel) {
          parts.push(state.sourceLabel);
        }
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

      const frameCount = computed(() => {
        return Math.max(
          1,
          Number(
            state.previewDetail?.frameCount
              || currentChange.value?.frameCount
              || 1
          )
        );
      });

      function toggleExpanded(node) {
        const next = new Set(state.expandedIds);
        if (next.has(node.id)) {
          next.delete(node.id);
        } else {
          next.add(node.id);
        }
        state.expandedIds = next;
      }

      function selectNode(nodeId) {
        state.selectedNodeId = nodeId;
      }

      function previewFile(file) {
        state.currentFileId = file.id;
      }

      function toggleFile(file) {
        const next = new Set(state.selectedIds);
        if (next.has(file.id)) {
          next.delete(file.id);
        } else {
          next.add(file.id);
        }
        state.selectedIds = next;
        state.currentFileId = file.id;
      }

      function selectAllVisible() {
        const next = new Set(state.selectedIds);
        for (const file of visibleFiles.value) {
          next.add(file.id);
        }
        state.selectedIds = next;
      }

      function clearSelection() {
        state.selectedIds = new Set();
      }

      function frameSrcFor(frameIndex) {
        const detail = state.previewDetail;
        if (!detail) {
          return "";
        }
        const count = Math.max(1, Number(detail.frameCount || 1));
        const normalized = ((frameIndex % count) + count) % count;
        if (normalized === 0 && detail.preview) {
          return detail.preview;
        }
        if (typeof callbacks.frameImageUrl === "function") {
          return callbacks.frameImageUrl(
            detail.id,
            normalized,
            detail.previewVersion || ""
          );
        }
        return detail.preview || "";
      }

      function preloadFrame(frameIndex) {
        const src = frameSrcFor(frameIndex);
        if (!src || frameCache.has(src)) {
          return Promise.resolve(src);
        }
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
        const src = frameSrcFor(normalized);
        state.previewFrameSrc = src;
        if (count > 1) {
          void preloadFrame((normalized + 1) % count);
        }
      }

      function stepFrame(delta) {
        stopPlayback();
        showFrame(state.previewFrame + delta);
      }

      function scheduleNextFrame(requestToken) {
        clearTimeout(playbackTimer);
        playbackTimer = setTimeout(async () => {
          if (!state.previewPlaying || requestToken !== previewRequest) {
            return;
          }
          const nextFrame = (state.previewFrame + 1) % frameCount.value;
          const src = await preloadFrame(nextFrame);
          if (!state.previewPlaying || requestToken !== previewRequest) {
            return;
          }
          state.previewFrame = nextFrame;
          state.previewFrameSrc = src;
          scheduleNextFrame(requestToken);
        }, 120);
      }

      function togglePlayback() {
        if (frameCount.value <= 1 || !state.previewDetail) {
          return;
        }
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
        if (!id || typeof callbacks.loadDetail !== "function") {
          return;
        }
        const requestToken = ++previewRequest;
        state.loadingPreview = true;
        try {
          const detail = await callbacks.loadDetail(id);
          if (requestToken !== previewRequest) {
            return;
          }
          state.previewDetail = detail;
          state.previewFrame = 0;
          state.previewFrameSrc = frameSrcFor(0);
          if (Number(detail?.frameCount || 1) > 1) {
            void preloadFrame(1);
          }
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
          || typeof callbacks.onConfirm !== "function"
        ) {
          return;
        }
        const items = state.changes.filter((item) => state.selectedIds.has(item.id));
        if (!items.length) {
          return;
        }
        state.busy = true;
        state.error = "";
        try {
          await callbacks.onConfirm(items);
          clearPreviewState();
          state.open = false;
        } catch (error) {
          state.error = error?.message || String(error);
        } finally {
          state.busy = false;
        }
      }

      function locateCurrent() {
        if (
          !currentChange.value
          || typeof callbacks.onLocate !== "function"
          || state.busy
        ) {
          return;
        }
        const targetId = currentChange.value.id;
        closePanel();
        callbacks.onLocate(targetId);
      }

      function onKeyDown(event) {
        if (!state.open) {
          return;
        }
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
          if (!list.length) {
            return;
          }
          event.preventDefault();
          const currentIndex = list.findIndex(
            (item) => item.id === state.currentFileId
          );
          const nextIndex = currentIndex < 0
            ? 0
            : event.key === "ArrowDown"
              ? Math.min(list.length - 1, currentIndex + 1)
              : Math.max(0, currentIndex - 1);
          state.currentFileId = list[nextIndex].id;
        }
      }

      watch(visibleFiles, (list) => {
        if (!state.open) {
          return;
        }
        if (!list.some((item) => item.id === state.currentFileId)) {
          state.currentFileId = list[0]?.id || "";
        }
      });

      watch(
        () => [state.open, state.currentFileId],
        ([open, id]) => {
          if (!open) {
            clearPreviewState();
            return;
          }
          void loadCurrentPreview(id);
        }
      );

      watch(
        () => state.open,
        (open) => {
          if (open) {
            nextTick(() => {
              searchInputRef.value?.focus();
            });
          }
        }
      );

      onMounted(() => {
        document.addEventListener("keydown", onKeyDown, true);
      });

      onBeforeUnmount(() => {
        clearPreviewState();
        document.removeEventListener("keydown", onKeyDown, true);
      });

      return {
        ALL_NODE_ID,
        t,
        state,
        dialogRef,
        searchInputRef,
        flatTree,
        selectedNode,
        visibleFiles,
        currentChange,
        selectedCount,
        subtitle,
        frameCount,
        toAnimationCount,
        toPackedCount,
        formatBytes,
        formatReason,
        toggleExpanded,
        selectNode,
        previewFile,
        toggleFile,
        selectAllVisible,
        clearSelection,
        stepFrame,
        togglePlayback,
        confirmApply,
        locateCurrent,
        closePanel,
      };
    },
    template: `
      <div
        v-if="state.open"
        class="resource-picker-backdrop"
        @mousedown.self="closePanel"
      >
        <section
          ref="dialogRef"
          class="resource-picker-dialog"
          role="dialog"
          aria-modal="true"
          :aria-label="t('animationChanges.dialogAria')"
        >
          <header class="resource-picker-heading">
            <div>
              <strong>{{ t('animationChanges.title') }}</strong>
              <span>{{ subtitle }}</span>
            </div>
            <button
              class="icon-button"
              type="button"
              :title="t('common.close')"
              :aria-label="t('common.close')"
              :disabled="state.busy"
              @click="closePanel"
            >X</button>
          </header>

          <div class="resource-picker-body">
            <aside class="resource-picker-tree-pane">
              <div class="resource-picker-pane-heading">
                <strong>{{ t('animationChanges.categoriesHeading') }}</strong>
                <span>{{ t('animationChanges.changesCount', { count: state.changes.length }) }}</span>
              </div>
              <div class="resource-picker-tree">
                <button
                  class="resource-tree-row"
                  :class="{ 'is-active': state.selectedNodeId === ALL_NODE_ID }"
                  type="button"
                  style="padding-left: 7px"
                  @click="selectNode(ALL_NODE_ID)"
                >
                  <span class="resource-tree-toggle"></span>
                  <svg viewBox="0 0 24 24" aria-hidden="true"><path d="M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z"/></svg>
                  <span class="resource-tree-name">{{ t('animationChanges.allChanges') }}</span>
                  <span class="resource-tree-count">{{ state.changes.length }}</span>
                </button>
                <button
                  v-for="{ node, depth } in flatTree"
                  :key="node.id"
                  class="resource-tree-row"
                  :class="{ 'is-active': state.selectedNodeId === node.id }"
                  type="button"
                  :style="{ paddingLeft: (7 + depth * 16) + 'px' }"
                  @click="selectNode(node.id)"
                >
                  <span
                    v-if="node.children && node.children.length"
                    class="resource-tree-toggle"
                    @click.stop="toggleExpanded(node)"
                  >
                    <svg v-if="state.expandedIds.has(node.id)" viewBox="0 0 24 24" aria-hidden="true"><path d="m6 9 6 6 6-6"/></svg>
                    <svg v-else viewBox="0 0 24 24" aria-hidden="true"><path d="m9 6 6 6-6 6"/></svg>
                  </span>
                  <span v-else class="resource-tree-toggle"></span>
                  <svg viewBox="0 0 24 24" aria-hidden="true"><path d="M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z"/></svg>
                  <span class="resource-tree-name" :title="node.path">{{ node.name }}</span>
                  <span class="resource-tree-count">{{ node.totalCount }}</span>
                </button>
                <div v-if="!state.changes.length" class="picker-empty">
                  {{ t('animationChanges.noRemaining') }}
                </div>
              </div>
            </aside>

            <section class="resource-picker-files-pane">
              <div class="resource-picker-pane-heading">
                <strong>{{ t('animationChanges.filesHeading') }}</strong>
                <span>{{ selectedNode ? selectedNode.path : t('animationChanges.allChanges') }}</span>
              </div>
              <div class="resource-file-toolbar">
                <label class="search-box">
                  <span>{{ t('common.search') }}</span>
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
                  >{{ t('animationChanges.filterAll', { count: state.changes.length }) }}</button>
                  <button
                    class="segment"
                    :class="{ active: state.directionFilter === 'to-animation' }"
                    type="button"
                    @click="state.directionFilter = 'to-animation'"
                  >{{ t('animationChanges.filterToAnim', { count: toAnimationCount }) }}</button>
                  <button
                    class="segment"
                    :class="{ active: state.directionFilter === 'to-packed' }"
                    type="button"
                    @click="state.directionFilter = 'to-packed'"
                  >{{ t('animationChanges.filterToAtlas', { count: toPackedCount }) }}</button>
                </div>
                <button
                  class="button secondary compact"
                  type="button"
                  :disabled="!visibleFiles.length || state.busy"
                  @click="selectAllVisible"
                >{{ t('animationChanges.selectAll') }}</button>
                <button
                  class="button secondary compact"
                  type="button"
                  :disabled="!selectedCount || state.busy"
                  @click="clearSelection"
                >{{ t('common.clear') }}</button>
              </div>
              <div class="resource-file-list">
                <div class="resource-file-list-heading">
                  <span></span>
                  <span>{{ t('animationChanges.colFile') }}</span>
                  <span>{{ t('animationChanges.colPath') }}</span>
                  <span>{{ t('animationChanges.colChange') }}</span>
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
                  @click="previewFile(file)"
                  @dblclick="toggleFile(file)"
                >
                  <span
                    class="resource-file-check"
                    :class="{ 'is-checked': state.selectedIds.has(file.id) }"
                    @click.stop="toggleFile(file)"
                  >
                    <svg v-if="state.selectedIds.has(file.id)" viewBox="0 0 24 24" aria-hidden="true"><path d="M20 6 9 17l-5-5"/></svg>
                  </span>
                  <span class="resource-file-name" :title="file.fileName">
                    <svg v-if="file.animation" viewBox="0 0 24 24" aria-hidden="true"><rect x="3" y="4" width="18" height="16" rx="2"/><path d="M7 4v16M17 4v16M3 9h4M3 15h4M17 9h4M17 15h4"/><path d="m10 9 5 3-5 3z"/></svg>
                    <svg v-else viewBox="0 0 24 24" aria-hidden="true"><path d="M18 22H4a2 2 0 0 1-2-2V6"/><path d="m22 13-1.296-1.296a2.41 2.41 0 0 0-3.408 0L11 18"/><circle cx="12" cy="8" r="2"/><rect x="6" y="2" width="16" height="16" rx="2"/></svg>
                    <span>{{ file.fileName }}</span>
                  </span>
                  <span class="resource-file-path" :title="file.path">{{ file.path }}</span>
                  <span
                    class="resource-file-change"
                    :class="file.animation ? 'to-animation' : 'to-packed'"
                    :title="formatReason(file.reason)"
                  >
                    {{ file.animation ? t('animationChanges.atlasToAnim') : t('animationChanges.animToAtlas') }}
                  </span>
                </button>
                <div v-if="!visibleFiles.length" class="picker-empty">
                  {{ state.search ? t('animationChanges.emptySearch') : t('animationChanges.emptyCategory') }}
                </div>
              </div>
            </section>

            <aside class="resource-picker-preview-pane">
              <div class="resource-picker-pane-heading">
                <strong>{{ t('animationChanges.previewHeading') }}</strong>
                <div class="resource-preview-heading-right">
                  <span v-if="currentChange">{{ currentChange.fileName }}</span>
                  <button
                    v-if="currentChange"
                    class="button secondary compact resource-locate-button"
                    type="button"
                    :title="t('animationChanges.locateTitle')"
                    :disabled="state.busy"
                    @click="locateCurrent"
                  >{{ t('animationChanges.locate') }}</button>
                </div>
              </div>
              <div class="resource-preview-stage">
                <div v-if="state.loadingPreview" class="picker-loading">
                  {{ t('animationChanges.loadingPreview') }}
                </div>
                <img
                  v-else-if="state.previewFrameSrc"
                  :src="state.previewFrameSrc"
                  :alt="currentChange?.fileName || t('animationChanges.previewHeading')"
                >
                <div v-else class="picker-empty">
                  {{ t('animationChanges.selectToPreview') }}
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
                >&lt;</button>
                <button
                  class="button secondary compact"
                  type="button"
                  @click="togglePlayback"
                >{{ state.previewPlaying ? t('preview.pause') : t('preview.play') }}</button>
                <button
                  class="icon-button"
                  type="button"
                  :title="t('preview.nextFrame')"
                  :aria-label="t('preview.nextFrame')"
                  @click="stepFrame(1)"
                >&gt;</button>
                <span class="resource-preview-frame-counter">
                  {{ t('animationChanges.frameCounter', { current: state.previewFrame + 1, total: frameCount }) }}
                </span>
              </div>
              <div v-if="currentChange" class="resource-preview-meta">
                <strong :title="currentChange.path">{{ currentChange.path }}</strong>
                <span v-if="state.previewDetail">
                  {{ state.previewDetail.width }}×{{ state.previewDetail.height }}
                  · {{ t('animationChanges.framesSuffix', { count: frameCount }) }}
                  · {{ formatBytes(state.previewDetail.size) }}
                </span>
                <span>
                  {{ currentChange.animation ? t('animationChanges.atlasToAnim') : t('animationChanges.animToAtlas') }}
                  <template v-if="currentChange.reason">
                    · {{ t('animationChanges.reasonPrefix', { reason: formatReason(currentChange.reason) }) }}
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
              {{ t('animationChanges.footerSelected', { selected: selectedCount, total: state.changes.length }) }}
            </span>
            <span v-else class="resource-picker-selection">
              {{ t('animationChanges.footerNone') }}
            </span>
            <button
              class="button secondary compact"
              type="button"
              :disabled="state.busy"
              @click="closePanel"
            >{{ t('common.cancel') }}</button>
            <button
              class="button primary compact"
              type="button"
              :disabled="state.busy || !selectedCount"
              @click="confirmApply"
            >
              {{ state.busy ? t('animationChanges.updating') : t('animationChanges.applyButton', { count: selectedCount }) }}
            </button>
          </footer>
        </section>
      </div>
    `,
  };

  createApp(AnimationChangesPanel).mount("#animation-changes-host");
})();
