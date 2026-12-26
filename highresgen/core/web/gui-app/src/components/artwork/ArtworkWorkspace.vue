<script setup>
import { computed, ref } from "vue";
import { t } from "../../lib/i18n.js";
import {
  artworkState,
  refreshArtworkPreviewLayout,
} from "../../stores/artworkStore.js";
import PanelResizer from "../common/PanelResizer.vue";
import CategoryTreePanel from "./CategoryTreePanel.vue";
import ArtworkListPanel from "./ArtworkListPanel.vue";
import ArtworkPreviewPanel from "./ArtworkPreviewPanel.vue";
import PropertiesPanel from "./PropertiesPanel.vue";
import MoveToCategoryModal from "./MoveToCategoryModal.vue";

const emit = defineEmits(["layout-save", "view-state-save"]);

const workspaceRef = ref(null);
const previewColumnRef = ref(null);
const treePanelRef = ref(null);
const listPanelRef = ref(null);
let dragState = null;
let propDragState = null;

const workspaceStyle = computed(() => {
  const style = {};
  if (artworkState.layout.treeWidth > 0) {
    style["--tree-column"] = `${artworkState.layout.treeWidth}px`;
  }
  if (artworkState.layout.previewWidth > 0) {
    style["--preview-column"] = `${artworkState.layout.previewWidth}px`;
  }
  return style;
});

const previewColumnStyle = computed(() => (
  artworkState.layout.propertiesHeight > 0
    ? { "--properties-height": `${artworkState.layout.propertiesHeight}px` }
    : {}
));

function setPropertiesHeight(height) {
  const col = previewColumnRef.value;
  if (!col || col.clientHeight <= 240) return;
  const minProps = 112;
  const minPreview = 220;
  const maxProps = Math.max(minProps, col.clientHeight - minPreview - 8);
  artworkState.layout.propertiesHeight = Math.min(
    maxProps,
    Math.max(minProps, Math.round(height))
  );
  requestAnimationFrame(refreshArtworkPreviewLayout);
}

function beginPropertiesResize(event) {
  const col = previewColumnRef.value;
  if (!col) return;
  const propsEl = col.querySelector(".properties-panel");
  propDragState = {
    startY: event.clientY,
    startHeight: propsEl?.getBoundingClientRect().height || 180,
  };
  document.body.classList.add("row-resizing");
}

function movePropertiesResize(event) {
  if (!propDragState) return;
  setPropertiesHeight(propDragState.startHeight - (event.clientY - propDragState.startY));
}

function endPropertiesResize() {
  if (!propDragState) return;
  propDragState = null;
  document.body.classList.remove("row-resizing");
  emit("layout-save");
}

function stepPropertiesResize(delta) {
  const col = previewColumnRef.value;
  if (!col) return;
  const current = artworkState.layout.propertiesHeight > 0
    ? artworkState.layout.propertiesHeight
    : (col.querySelector(".properties-panel")?.getBoundingClientRect().height || 180);
  setPropertiesHeight(current + delta);
  emit("layout-save");
}

function resetPropertiesHeight() {
  artworkState.layout.propertiesHeight = 0;
  requestAnimationFrame(refreshArtworkPreviewLayout);
  emit("layout-save");
}

function setColumnWidths(treeWidth, previewWidth) {
  const el = workspaceRef.value;
  if (!el || el.clientWidth <= 32) return;
  const usable = el.clientWidth - 32;
  const minTree = 220;
  const minFiles = 320;
  const minPreview = 260;
  const maxTree = Math.max(minTree, usable - minFiles - minPreview);
  const clampedTree = Math.min(maxTree, Math.max(minTree, Math.round(treeWidth)));
  const maxPreview = Math.max(minPreview, usable - minFiles - clampedTree);
  const clampedPreview = Math.min(
    maxPreview,
    Math.max(minPreview, Math.round(previewWidth))
  );
  artworkState.layout.treeWidth = clampedTree;
  artworkState.layout.previewWidth = clampedPreview;
  treePanelRef.value?.syncScrollbar?.();
  listPanelRef.value?.syncScrollbar?.();
}

function beginResize(side, event) {
  const el = workspaceRef.value;
  if (!el) return;
  const treeEl = el.querySelector(".tree-panel");
  const previewEl = el.querySelector(".preview-column");
  dragState = {
    side,
    startX: event.clientX,
    startTree: treeEl?.getBoundingClientRect().width || 300,
    startPreview: previewEl?.getBoundingClientRect().width || 380,
  };
  document.body.classList.add("column-resizing");
}

function moveResize(event) {
  if (!dragState) return;
  const delta = event.clientX - dragState.startX;
  const nextTree =
    dragState.side === "tree" ? dragState.startTree + delta : dragState.startTree;
  const nextPreview =
    dragState.side === "preview"
      ? dragState.startPreview - delta
      : dragState.startPreview;
  setColumnWidths(nextTree, nextPreview);
}

function endResize() {
  if (!dragState) return;
  dragState = null;
  document.body.classList.remove("column-resizing");
  emit("layout-save");
}

function stepResize(side, delta) {
  const el = workspaceRef.value;
  if (!el) return;
  const treeW = el.querySelector(".tree-panel")?.getBoundingClientRect().width || 300;
  const previewW =
    el.querySelector(".preview-column")?.getBoundingClientRect().width || 380;
  setColumnWidths(
    treeW + (side === "tree" ? delta : 0),
    previewW - (side === "preview" ? delta : 0)
  );
  emit("layout-save");
}

defineExpose({
  scrollTreeNodeIntoView: (id) => treePanelRef.value?.scrollNodeIntoView?.(id),
  scrollResourceRowIntoView: (id, opts) =>
    listPanelRef.value?.scrollRowIntoView?.(id, opts),
  syncScrollbars: () => {
    treePanelRef.value?.syncScrollbar?.();
    listPanelRef.value?.syncScrollbar?.();
  },
  getScrollPositions: () => ({
    tree: treePanelRef.value?.getScrollTop?.() || 0,
    fileList: listPanelRef.value?.getScrollTop?.() || 0,
  }),
  restoreScrollPositions: ({ tree, fileList } = {}) => {
    if (tree !== null && tree !== undefined && tree > 0) {
      treePanelRef.value?.setScrollTop?.(tree);
    } else if (artworkState.selectedNodeId) {
      treePanelRef.value?.scrollNodeIntoView?.(artworkState.selectedNodeId);
    }
    if (fileList !== null && fileList !== undefined && fileList > 0) {
      listPanelRef.value?.setScrollTop?.(fileList);
    } else if (artworkState.currentId) {
      listPanelRef.value?.scrollRowIntoView?.(artworkState.currentId);
    }
  },
  applySavedWidths: () => {
    if (
      window.innerWidth > 1200
      && artworkState.layout.treeWidth > 0
      && artworkState.layout.previewWidth > 0
    ) {
      setColumnWidths(
        artworkState.layout.treeWidth,
        artworkState.layout.previewWidth
      );
    }
  },
});
</script>

<template>
  <main ref="workspaceRef" class="workspace" :style="workspaceStyle">
    <CategoryTreePanel
      ref="treePanelRef"
      @layout-save="emit('layout-save')"
      @view-state-save="emit('view-state-save')"
    />
    <PanelResizer
      :aria-label="t('tree.resizeCategoriesPanel')"
      @drag-start="beginResize('tree', $event)"
      @drag-move="moveResize"
      @drag-end="endResize"
      @keyboard-step="stepResize('tree', $event)"
    />
    <ArtworkListPanel
      ref="listPanelRef"
      @layout-save="emit('layout-save')"
      @view-state-save="emit('view-state-save')"
    />
    <PanelResizer
      :aria-label="t('files.resizePreviewPanel')"
      @drag-start="beginResize('preview', $event)"
      @drag-move="moveResize"
      @drag-end="endResize"
      @keyboard-step="stepResize('preview', $event)"
    />
    <div
      ref="previewColumnRef"
      class="preview-column"
      :class="{ 'has-custom-properties-height': artworkState.layout.propertiesHeight > 0 }"
      :style="previewColumnStyle"
    >
      <ArtworkPreviewPanel
        @layout-save="emit('layout-save')"
        @view-state-save="emit('view-state-save')"
      />
      <PanelResizer
        orientation="horizontal"
        :aria-label="t('properties.resizePanel')"
        :title="t('properties.resizeTitle')"
        @drag-start="beginPropertiesResize"
        @drag-move="movePropertiesResize"
        @drag-end="endPropertiesResize"
        @keyboard-step="stepPropertiesResize"
        @reset="resetPropertiesHeight"
      />
      <PropertiesPanel />
    </div>
    <MoveToCategoryModal />
  </main>
</template>
