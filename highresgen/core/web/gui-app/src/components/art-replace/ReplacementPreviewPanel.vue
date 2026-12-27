<script setup>
import { computed, onBeforeUnmount, onMounted, ref } from "vue";
import { Columns2, Image as ImageIcon, LayoutPanelLeft, Maximize2, Sparkles } from "@lucide/vue";
import { t } from "../../lib/i18n.js";
import {
  previewRendering,
  setPreviewRendering,
} from "../../lib/previewRendering.js";
import {
  MAPPING_PREVIEW_ZOOM_MAX,
  MAPPING_PREVIEW_ZOOM_MIN,
  MAPPING_PREVIEW_ZOOM_STEP,
  artReplaceState,
  attachMappingPreviewElements,
  detachMappingPreviewElements,
  isMappingPairUnmapped,
  mappingFrameLabel,
  mappingItem,
  resetMappingPreviewFit,
  selectedMappingPair,
  setMappingCutoutEnabled,
  setMappingCompositePreview,
  setMappingFlagPortComposed,
  setMappingFlagPortGuide,
  setMappingFlagPortMask,
  setMappingH3ShadowComposed,
  setMappingH3ShadowOverlay,
  setMappingHdMode,
  setMappingPreviewZoom,
  toggleMappingPreviewFit,
} from "../../stores/artReplaceStore.js";
import StudioPanel from "../common/StudioPanel.vue";

function itemDisplayPath(item, { fullPath = false } = {}) {
  if (!item) return "";
  const sourcePath = String(item.sourcePath || "").replaceAll("\\", "/").trim();
  const name = String(item.name || "").trim();
  if (!sourcePath) return name;
  if (!name) return sourcePath;
  const lowerSrc = sourcePath.toLowerCase();
  const lowerName = name.toLowerCase();
  if (lowerSrc === lowerName || lowerSrc.endsWith(`/${lowerName}`)) {
    return sourcePath;
  }
  return fullPath ? `${sourcePath}|${name}` : name;
}

function formatItemLabel(item, frameIndex, { fullPath = false } = {}) {
  if (!item) return "";
  const pathText = itemDisplayPath(item, { fullPath });
  const frameCount = Math.max(
    1,
    Number(item.sourceFrameCount || item.frames?.length || 1)
  );
  if (item.animation || frameCount > 1) {
    return `${pathText} ${mappingFrameLabel(item, frameIndex)}`;
  }
  return pathText;
}

function buildPreviewSubtle({ fullPath = false } = {}) {
  const pair = selectedMappingPair();
  if (!pair) return "";
  const left = mappingItem("left", pair.leftId);
  if (!left) return "";
  const leftLabel = formatItemLabel(left, pair.leftFrameIndex, { fullPath });
  if (isMappingPairUnmapped(pair)) {
    return leftLabel;
  }
  const right = mappingItem("right", pair.rightId);
  if (!right) return leftLabel;
  const rightLabel = formatItemLabel(right, pair.rightFrameIndex, { fullPath });
  return rightLabel ? `${leftLabel} → ${rightLabel}` : leftLabel;
}

const previewSubtle = computed(() => buildPreviewSubtle({ fullPath: false }));
const previewSubtleTitle = computed(() => buildPreviewSubtle({ fullPath: true }));

const hdModesRef = ref(null);
const cutoutToggleRef = ref(null);
const cutoutInputRef = ref(null);
const flagPortComposedToggleRef = ref(null);
const flagPortMaskToggleRef = ref(null);
const flagPortGuideToggleRef = ref(null);
const h3ShadowComposedToggleRef = ref(null);
const h3ShadowOverlayToggleRef = ref(null);
const compositeToggleRef = ref(null);
const zoomInputRef = ref(null);
const zoomValueRef = ref(null);
const stageRef = ref(null);
const titleRef = ref(null);
const detailRef = ref(null);
const processRef = ref(null);

const isFitToWindow = computed(() => !artReplaceState.mappingPreviewZoomManual);

function onZoomInput(event) {
  const value = Number(event.target.value);
  if (!Number.isFinite(value)) return;
  setMappingPreviewZoom(value, true);
}

onMounted(() => {
  attachMappingPreviewElements({
    mappingPreviewHdModes: hdModesRef.value,
    mappingPreviewHdButtons: [
      ...(hdModesRef.value?.querySelectorAll("[data-mapping-hd-mode]") || []),
    ],
    mappingPreviewCutoutToggle: cutoutToggleRef.value,
    mappingPreviewCutout: cutoutInputRef.value,
    mappingPreviewFlagPortComposedToggle: flagPortComposedToggleRef.value,
    mappingPreviewFlagPortMaskToggle: flagPortMaskToggleRef.value,
    mappingPreviewFlagPortGuideToggle: flagPortGuideToggleRef.value,
    mappingPreviewH3ShadowComposedToggle: h3ShadowComposedToggleRef.value,
    mappingPreviewH3ShadowOverlayToggle: h3ShadowOverlayToggleRef.value,
    mappingPreviewCompositeToggle: compositeToggleRef.value,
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
    :subtle-title="previewSubtleTitle"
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
            ref="flagPortComposedToggleRef"
            class="mapping-preview-cutout-toggle"
            :title="t('mapping.flagportComposedToggleTitle')"
            hidden
          >
            <input
              type="checkbox"
              :checked="artReplaceState.mappingPreviewFlagPortComposed"
              @change="setMappingFlagPortComposed($event.target.checked)"
            >
            <span>{{ t("mapping.flagportComposedToggle") }}</span>
          </label>
          <label
            ref="flagPortMaskToggleRef"
            class="mapping-preview-cutout-toggle"
            :title="t('mapping.flagportMaskToggleTitle')"
            hidden
          >
            <input
              type="checkbox"
              :checked="artReplaceState.mappingPreviewFlagPortMask"
              @change="setMappingFlagPortMask($event.target.checked)"
            >
            <span>{{ t("mapping.flagportMaskToggle") }}</span>
          </label>
          <label
            ref="flagPortGuideToggleRef"
            class="mapping-preview-cutout-toggle"
            :title="t('mapping.flagportGuideToggleTitle')"
            hidden
          >
            <input
              type="checkbox"
              :checked="artReplaceState.mappingPreviewFlagPortGuide"
              @change="setMappingFlagPortGuide($event.target.checked)"
            >
            <span>{{ t("mapping.flagportGuideToggle") }}</span>
          </label>
          <label
            ref="h3ShadowComposedToggleRef"
            class="mapping-preview-cutout-toggle"
            :title="t('mapping.h3ShadowComposedToggleTitle')"
            hidden
          >
            <input
              type="checkbox"
              :checked="artReplaceState.mappingPreviewH3ShadowComposed"
              @change="setMappingH3ShadowComposed($event.target.checked)"
            >
            <span>{{ t("mapping.h3ShadowComposedToggle") }}</span>
          </label>
          <label
            ref="h3ShadowOverlayToggleRef"
            class="mapping-preview-cutout-toggle"
            :title="t('mapping.h3ShadowOverlayToggleTitle')"
            hidden
          >
            <input
              type="checkbox"
              :checked="artReplaceState.mappingPreviewH3ShadowOverlay"
              @change="setMappingH3ShadowOverlay($event.target.checked)"
            >
            <span>{{ t("mapping.h3ShadowOverlayToggle") }}</span>
          </label>
          <label
            ref="compositeToggleRef"
            class="mapping-preview-cutout-toggle"
            :title="t('mapping.compositePreviewToggleTitle')"
            hidden
          >
            <input
              type="checkbox"
              :checked="artReplaceState.mappingPreviewComposite"
              @change="setMappingCompositePreview($event.target.checked)"
            >
            <span>{{ t("mapping.compositePreviewToggle") }}</span>
          </label>
          <div class="preview-zoom-group mapping-preview-zoom-group">
            <label
              class="zoom-field mapping-preview-zoom"
              :title="t('mapping.previewZoomTitle')"
            >
              <span>{{ t("preview.zoomLabel") }}</span>
              <input
                ref="zoomInputRef"
                type="range"
                :min="MAPPING_PREVIEW_ZOOM_MIN"
                :max="MAPPING_PREVIEW_ZOOM_MAX"
                :step="MAPPING_PREVIEW_ZOOM_STEP"
                value="100"
                @input="onZoomInput"
              >
              <output
                ref="zoomValueRef"
                class="zoom-output-reset"
                :title="t('preview.fitToWindowTitle')"
                @dblclick.prevent="resetMappingPreviewFit"
              >
                100%
              </output>
            </label>
            <button
              class="button secondary compact preview-fit-button"
              :class="{ active: isFitToWindow }"
              type="button"
              :aria-pressed="String(isFitToWindow)"
              :title="t('preview.fitToWindowTitle')"
              @click="toggleMappingPreviewFit"
            >
              <Maximize2 class="button-icon" :size="12" aria-hidden="true" />
              <span>{{ t("preview.fitToWindow") }}</span>
            </button>
          </div>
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
