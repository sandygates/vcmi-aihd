<script setup>
import { ref } from "vue";
import { t } from "../lib/i18n.js";

defineProps({
  imageMeta: { type: String, default: "" },
  overlayVisible: { type: Boolean, default: true },
  previewRendering: { type: String, default: "pixelated" },
  emptyVisible: { type: Boolean, default: true },
  emptyText: { type: String, default: "" },
  cursorStyle: { type: String, default: "default" },
});

const emit = defineEmits([
  "update:overlayVisible",
  "update:previewRendering",
  "stage-scroll",
  "canvas-pointerdown",
  "canvas-pointermove",
  "canvas-pointerup",
  "canvas-click",
  "canvas-dblclick",
]);

const stageRef = ref(null);
const canvasRef = ref(null);

defineExpose({
  getStageEl: () => stageRef.value,
  getCanvasEl: () => canvasRef.value,
});
</script>

<template>
  <section class="canvas-panel">
    <div class="canvas-toolbar">
      <div id="image-meta" class="image-meta" :title="imageMeta">{{ imageMeta }}</div>
      <div class="canvas-toolbar-controls">
        <div
          class="segmented rendering-toggle"
          role="group"
          :aria-label="t('renderingAria')"
        >
          <button
            class="segment"
            :class="{ 'is-active': previewRendering === 'pixelated' }"
            type="button"
            :aria-pressed="String(previewRendering === 'pixelated')"
            :title="t('renderingPixelatedTitle')"
            @click="emit('update:previewRendering', 'pixelated')"
          >
            {{ t("renderingPixelated") }}
          </button>
          <button
            class="segment"
            :class="{ 'is-active': previewRendering === 'smooth' }"
            type="button"
            :aria-pressed="String(previewRendering === 'smooth')"
            :title="t('renderingSmoothTitle')"
            @click="emit('update:previewRendering', 'smooth')"
          >
            {{ t("renderingSmooth") }}
          </button>
        </div>
        <label class="overlay-toggle">
          <input
            id="overlay-toggle"
            type="checkbox"
            :checked="overlayVisible"
            @change="emit('update:overlayVisible', $event.target.checked)"
          >
          <span>{{ t("overlayToggle") }}</span>
        </label>
      </div>
    </div>

    <div
      id="canvas-stage"
      ref="stageRef"
      class="canvas-stage"
      :data-preview-rendering="previewRendering"
      @scroll.passive="emit('stage-scroll')"
    >
      <canvas
        id="editor-canvas"
        ref="canvasRef"
        :aria-label="t('canvasAria')"
        :style="{ cursor: cursorStyle }"
        @pointerdown="emit('canvas-pointerdown', $event)"
        @pointermove="emit('canvas-pointermove', $event)"
        @pointerup="emit('canvas-pointerup', $event)"
        @click="emit('canvas-click', $event)"
        @dblclick="emit('canvas-dblclick', $event)"
      />
      <div v-if="emptyVisible" id="canvas-empty" class="canvas-empty">
        {{ emptyText || t("loadingImage") }}
      </div>
    </div>
  </section>
</template>
