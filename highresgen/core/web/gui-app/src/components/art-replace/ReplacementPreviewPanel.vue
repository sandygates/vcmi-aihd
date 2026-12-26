<script setup>
import { computed, onBeforeUnmount, onMounted, ref } from "vue";
import { Columns2, Image as ImageIcon, LayoutPanelLeft, Sparkles } from "@lucide/vue";
import { t } from "../../lib/i18n.js";
import {
  previewRendering,
  setPreviewRendering,
} from "../../lib/previewRendering.js";
import {
  MAPPING_PREVIEW_ZOOM_LEVELS,
  artReplaceState,
  attachMappingPreviewElements,
  detachMappingPreviewElements,
  isMappingPairUnmapped,
  mappingItem,
  selectedMappingPair,
  setMappingCutoutEnabled,
  setMappingHdMode,
  setMappingPreviewZoom,
} from "../../stores/artReplaceStore.js";
import StudioPanel from "../common/StudioPanel.vue";

function formatItemLabel(item, frameIndex) {
  if (!item) return "";
  const frameCount = Math.max(
    1,
    Number(item.sourceFrameCount || item.frames?.length || 1)
  );
  if (item.animation || frameCount > 1) {
    return `${item.name} #${frameIndex}`;
  }
  return item.name || "";
}

const previewSubtle = computed(() => {
  const pair = selectedMappingPair();
  if (!pair) return "";
  const left = mappingItem("left", pair.leftId);
  if (!left) return "";
  const leftLabel = formatItemLabel(left, pair.leftFrameIndex);
  if (isMappingPairUnmapped(pair)) {
    return leftLabel;
  }
  const right = mappingItem("right", pair.rightId);
  if (!right) return leftLabel;
  const rightLabel = formatItemLabel(right, pair.rightFrameIndex);
  return rightLabel ? `${leftLabel} → ${rightLabel}` : leftLabel;
});

const hdModesRef = ref(null);
const cutoutToggleRef = ref(null);
const cutoutInputRef = ref(null);
const zoomInputRef = ref(null);
const zoomValueRef = ref(null);
const stageRef = ref(null);
const titleRef = ref(null);
const detailRef = ref(null);
const processRef = ref(null);

function onZoomInput(event) {
  const index = Math.trunc(Number(event.target.value));
  const level = MAPPING_PREVIEW_ZOOM_LEVELS[index] ?? 100;
  setMappingPreviewZoom(level, true);
}

onMounted(() => {
  attachMappingPreviewElements({
    mappingPreviewHdModes: hdModesRef.value,
    mappingPreviewHdButtons: [
      ...(hdModesRef.value?.querySelectorAll("[data-mapping-hd-mode]") || []),
    ],
    mappingPreviewCutoutToggle: cutoutToggleRef.value,
    mappingPreviewCutout: cutoutInputRef.value,
    mappingPreviewZoom: zoomInputRef.value,
    mappingPreviewZoomValue: zoomValueRef.value,
    mappingPreviewStage: stageRef.value,
    mappingPreviewTitle: titleRef.value,
    mappingPreviewDetail: detailRef.value,
    mappingPreviewProcess: processRef.value,
  });
});

onBeforeUnmount(() => {
  detachMappingPreviewElements();
});
</script>

<template>
  <StudioPanel
    tag="aside"
    panel-class="mapping-preview-panel"
    :title="t('preview.heading')"
    :subtle="previewSubtle"
  >
    <template #controls>
      <div class="panel-toolbar mapping-preview-toolbar">
        <div class="mapping-preview-actions">
          <div
            ref="hdModesRef"
            class="segmented mapping-preview-hd-modes"
            role="group"
            :aria-label="t('mapping.hdModeAria')"
            hidden
          >
            <button
              class="segment"
              data-mapping-hd-mode="original"
              type="button"
              :title="t('mapping.hdModeOriginalTitle')"
              @click="setMappingHdMode('original')"
            >
              <ImageIcon class="button-icon" />
              <span>{{ t("mapping.hdModeOriginal") }}</span>
            </button>
            <button
              class="segment active"
              data-mapping-hd-mode="split"
              type="button"
              :title="t('mapping.hdModeSplitTitle')"
              @click="setMappingHdMode('split')"
            >
              <Columns2 class="button-icon" />
              <span>{{ t("mapping.hdModeSplit") }}</span>
            </button>
            <button
              class="segment"
              data-mapping-hd-mode="hd"
              type="button"
              :title="t('mapping.hdModeHdTitle')"
              @click="setMappingHdMode('hd')"
            >
              <Sparkles class="button-icon" />
              <span>{{ t("mapping.hdModeHd") }}</span>
            </button>
            <button
              class="segment"
              data-mapping-hd-mode="side-by-side"
              type="button"
              :title="t('mapping.hdModeSideBySideTitle')"
              @click="setMappingHdMode('side-by-side')"
            >
              <LayoutPanelLeft class="button-icon" />
              <span>{{ t("mapping.hdModeSideBySide") }}</span>
            </button>
          </div>
          <label
            ref="cutoutToggleRef"
            class="mapping-preview-cutout-toggle"
            :title="t('mapping.cutoutToggleTitle')"
            hidden
          >
            <input
              ref="cutoutInputRef"
              type="checkbox"
              :checked="artReplaceState.mappingPreviewMode === 'cutout'"
              @change="setMappingCutoutEnabled($event.target.checked)"
            >
            <span>{{ t("mapping.cutoutToggle") }}</span>
          </label>
          <label
            class="zoom-field mapping-preview-zoom"
            :title="t('mapping.previewZoomTitle')"
          >
            <span>{{ t("preview.zoomLabel") }}</span>
            <input
              ref="zoomInputRef"
              type="range"
              min="0"
              max="4"
              step="1"
              value="2"
              @input="onZoomInput"
            >
            <output ref="zoomValueRef">100%</output>
          </label>
          <div
            class="segmented preview-rendering-toggle"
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
        </div>
      </div>
    </template>

    <div
      ref="stageRef"
      class="mapping-preview-stage"
      :data-preview-rendering="previewRendering"
    >
      <div class="empty-state">{{ t("mapping.previewEmpty") }}</div>
    </div>
    <div class="mapping-preview-meta">
      <strong ref="titleRef">{{ t("mapping.previewNoneSelected") }}</strong>
      <span ref="detailRef" />
      <span ref="processRef" />
    </div>
  </StudioPanel>
</template>
