<script setup>
import { computed, ref } from "vue";
import { t } from "../../lib/i18n.js";
import { artReplaceState } from "../../stores/artReplaceStore.js";
import PanelResizer from "../common/PanelResizer.vue";
import ReplacementSchemesPanel from "./ReplacementSchemesPanel.vue";
import ReplacementFramesPanel from "./ReplacementFramesPanel.vue";
import ReplacementPreviewPanel from "./ReplacementPreviewPanel.vue";

const emit = defineEmits(["layout-save"]);
const workspaceRef = ref(null);
const framesPanelRef = ref(null);
let dragState = null;

function scrollPairIntoView(pairKey, block = "nearest") {
  framesPanelRef.value?.scrollPairIntoView?.(pairKey, block);
}

defineExpose({ scrollPairIntoView });

const workspaceStyle = computed(() => {
  const style = {};
  if (artReplaceState.layout.leftWidth > 0) {
    style["--mapping-left-column"] = `${artReplaceState.layout.leftWidth}px`;
  }
  if (artReplaceState.layout.rightWidth > 0) {
    style["--mapping-right-column"] = `${artReplaceState.layout.rightWidth}px`;
  }
  return style;
});

function setWidths(leftWidth, rightWidth) {
  const el = workspaceRef.value;
  if (!el || el.clientWidth <= 32) return;
  const usable = el.clientWidth - 32;
  const minLeft = 220;
  const minCenter = 360;
  const minRight = 280;
  const maxLeft = Math.max(minLeft, usable - minCenter - minRight);
  const clampedLeft = Math.min(maxLeft, Math.max(minLeft, Math.round(leftWidth)));
  const maxRight = Math.max(minRight, usable - minCenter - clampedLeft);
  const clampedRight = Math.min(maxRight, Math.max(minRight, Math.round(rightWidth)));
  artReplaceState.layout.leftWidth = clampedLeft;
  artReplaceState.layout.rightWidth = clampedRight;
  artReplaceState.mappingPreviewFit?.();
}

function beginResize(side, event) {
  const el = workspaceRef.value;
  if (!el) return;
  const leftEl = el.querySelector(".mapping-config-panel");
  const rightEl = el.querySelector(".mapping-preview-panel");
  dragState = {
    side,
    startX: event.clientX,
    startLeft: leftEl?.getBoundingClientRect().width || 260,
    startRight: rightEl?.getBoundingClientRect().width || 360,
  };
}

function moveResize(event) {
  if (!dragState) return;
  const delta = event.clientX - dragState.startX;
  const nextLeft = dragState.side === "left" ? dragState.startLeft + delta : dragState.startLeft;
  const nextRight = dragState.side === "right" ? dragState.startRight - delta : dragState.startRight;
  setWidths(nextLeft, nextRight);
}

function endResize() {
  if (!dragState) return;
  dragState = null;
  emit("layout-save");
}

function stepResize(side, delta) {
  const el = workspaceRef.value;
  if (!el) return;
  const leftW = el.querySelector(".mapping-config-panel")?.getBoundingClientRect().width || 260;
  const rightW = el.querySelector(".mapping-preview-panel")?.getBoundingClientRect().width || 360;
  setWidths(
    leftW + (side === "left" ? delta : 0),
    rightW - (side === "right" ? delta : 0)
  );
  emit("layout-save");
}
</script>

<template>
  <main ref="workspaceRef" class="mapping-workspace" :style="workspaceStyle">
    <ReplacementSchemesPanel />
    <PanelResizer
      resizer-class="mapping-panel-resizer"
      :aria-label="t('mapping.resizeMappingsPanel')"
      @drag-start="beginResize('left', $event)"
      @drag-move="moveResize"
      @drag-end="endResize"
      @keyboard-step="stepResize('left', $event)"
    />
    <ReplacementFramesPanel ref="framesPanelRef" @layout-save="emit('layout-save')" />
    <PanelResizer
      resizer-class="mapping-panel-resizer"
      :aria-label="t('mapping.resizePreviewPanel')"
      @drag-start="beginResize('right', $event)"
      @drag-move="moveResize"
      @drag-end="endResize"
      @keyboard-step="stepResize('right', $event)"
    />
    <ReplacementPreviewPanel />
  </main>
</template>
