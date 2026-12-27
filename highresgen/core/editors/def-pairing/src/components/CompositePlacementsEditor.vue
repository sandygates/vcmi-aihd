<script setup>
import { ref } from "vue";
import {
  ArrowDown,
  ArrowUp,
  Copy,
  FlipHorizontal2,
  FlipVertical2,
  Layers,
  Plus,
  Trash2,
} from "@lucide/vue";
import { t } from "../lib/i18n.js";

const props = defineProps({
  background: {
    type: String,
    default: "",
  },
  placements: {
    type: Array,
    default: () => [],
  },
  selectedIndex: {
    type: Number,
    default: 0,
  },
  dirty: {
    type: Boolean,
    default: false,
  },
  showOverlay: {
    type: Boolean,
    default: true,
  },
  showBoxes: {
    type: Boolean,
    default: true,
  },
  overlayOpacity: {
    type: Number,
    default: 85,
  },
});

const emit = defineEmits([
  "update:background",
  "update:selectedIndex",
  "update:showOverlay",
  "update:showBoxes",
  "update:overlayOpacity",
  "add",
  "distribute",
  "duplicate",
  "remove",
  "move",
  "update-field",
  "save",
  "clear",
  "cancel",
]);

const distributeCount = ref(3);

function onDistribute() {
  const count = Math.max(1, Math.min(8, Math.round(Number(distributeCount.value) || 3)));
  distributeCount.value = count;
  emit("distribute", count);
}

function formatNum(value) {
  const n = Number(value);
  if (!Number.isFinite(n)) {
    return 0;
  }
  return Math.round(n * 100) / 100;
}

function opacityPercent(placement) {
  const raw = Number(placement?.opacity);
  if (!Number.isFinite(raw)) {
    return 100;
  }
  return Math.round(Math.max(0, Math.min(1, raw)) * 100);
}
</script>

<template>
  <div class="composite-editor-toolbar">
    <div class="composite-editor-header">
      <div class="composite-header-left">
        <span
          class="editor-section-title"
          :title="t('compositeEditorTitleTooltip')"
        >
          <Layers class="inline-btn-icon" />
          {{ t("compositeEditorTitle") }}
        </span>
        <label class="composite-select-field">
          <span>{{ t("compositeBgLabel") }}</span>
          <select
            :value="background"
            @change="emit('update:background', $event.target.value)"
          >
            <option value="">{{ t("compositeBgTransparent") }}</option>
            <option value="clean-target">{{ t("compositeBgCleanTarget") }}</option>
            <option
              v-if="background && background !== 'clean-target'"
              :value="background"
            >
              {{ background.includes('|') ? background.slice(background.lastIndexOf('|') + 1) : background }}
            </option>
          </select>
        </label>
        <button
          class="preview-image-toggle"
          type="button"
          @click="emit('add')"
        >
          <Plus class="inline-btn-icon" />
          {{ t("compositeAdd") }}
        </button>
        <span class="composite-distribute-group" :title="t('compositeDistributeTitle')">
          <input
            v-model.number="distributeCount"
            type="number"
            min="1"
            max="8"
            step="1"
            class="composite-count-input"
          >
          <button
            class="preview-image-toggle"
            type="button"
            @click="onDistribute"
          >
            {{ t("compositeDistribute") }}
          </button>
        </span>
        <span v-if="dirty" class="crop-dirty-badge">
          {{ t("unsaved") }}
        </span>
      </div>

      <div class="composite-header-right">
        <label class="crop-check-field" :title="t('compositePreviewOverlayTitle')">
          <input
            type="checkbox"
            :checked="showOverlay"
            @change="emit('update:showOverlay', $event.target.checked)"
          >
          <span>{{ t("compositePreviewOverlay") }}</span>
        </label>
        <input
          v-if="showOverlay"
          class="composite-opacity-slider"
          type="range"
          min="20"
          max="100"
          step="5"
          :value="overlayOpacity"
          :title="t('compositeOverlayOpacityTitle')"
          @input="emit('update:overlayOpacity', Number($event.target.value))"
        >
        <label class="crop-check-field" :title="t('compositeShowBoxesTitle')">
          <input
            type="checkbox"
            :checked="showBoxes"
            @change="emit('update:showBoxes', $event.target.checked)"
          >
          <span>{{ t("compositeShowBoxes") }}</span>
        </label>
        <button
          v-if="placements.length > 0"
          class="preview-image-toggle"
          type="button"
          :title="t('compositeClearTitle')"
          @click="emit('clear')"
        >
          {{ t("compositeClear") }}
        </button>
        <button
          class="preview-image-toggle is-active"
          type="button"
          :disabled="!dirty"
          :title="t('compositeSaveTitle')"
          @click="emit('save')"
        >
          {{ t("save") }}
        </button>
        <button
          class="preview-image-toggle"
          type="button"
          :title="t('compositeCancelTitle')"
          @click="emit('cancel')"
        >
          {{ t("cancel") }}
        </button>
      </div>
    </div>

    <div v-if="placements.length === 0" class="composite-empty-hint">
      {{ t("compositeEmptyHint") }}
    </div>

    <div v-else class="composite-layers-list">
      <div
        v-for="(item, index) in placements"
        :key="index"
        class="composite-layer-row"
        :class="{ 'is-selected': index === selectedIndex }"
        @click="emit('update:selectedIndex', index)"
      >
        <span class="composite-layer-badge">{{ t("compositeLayerIndex", { index: index + 1 }) }}</span>
        <span v-if="item.part" class="composite-part-tag" :title="`part: ${item.part}`">
          {{ item.part }}
        </span>
        <label class="crop-number-field composite-num">
          <span>X</span>
          <input
            type="number"
            step="0.5"
            :value="formatNum(item.x)"
            @change="emit('update-field', { index, field: 'x', value: $event.target.value })"
          >
        </label>
        <label class="crop-number-field composite-num">
          <span>Y</span>
          <input
            type="number"
            step="0.5"
            :value="formatNum(item.y)"
            @change="emit('update-field', { index, field: 'y', value: $event.target.value })"
          >
        </label>
        <label class="crop-number-field composite-num">
          <span>W</span>
          <input
            type="number"
            min="0.5"
            step="0.5"
            :value="formatNum(item.width)"
            @change="emit('update-field', { index, field: 'width', value: $event.target.value })"
          >
        </label>
        <label class="crop-number-field composite-num">
          <span>H</span>
          <input
            type="number"
            min="0.5"
            step="0.5"
            :value="formatNum(item.height)"
            @change="emit('update-field', { index, field: 'height', value: $event.target.value })"
          >
        </label>
        <select
          class="composite-fit-select"
          :value="item.fit || ''"
          @change="emit('update-field', { index, field: 'fit', value: $event.target.value })"
        >
          <option value="">{{ t("compositeFitInherit") }}</option>
          <option value="ASPECT_FIT">{{ t("fitAspect") }}</option>
          <option value="COVER">{{ t("fitCover") }}</option>
          <option value="STRETCH">{{ t("fitStretch") }}</option>
        </select>
        <button
          type="button"
          class="composite-icon-btn"
          :class="{ 'is-active': Boolean(item.flipX) }"
          :title="t('compositeFlipXTitle')"
          @click.stop="emit('update-field', { index, field: 'flipX', value: !item.flipX })"
        >
          <FlipHorizontal2 />
        </button>
        <button
          type="button"
          class="composite-icon-btn"
          :class="{ 'is-active': Boolean(item.flipY) }"
          :title="t('compositeFlipYTitle')"
          @click.stop="emit('update-field', { index, field: 'flipY', value: !item.flipY })"
        >
          <FlipVertical2 />
        </button>
        <label class="crop-number-field composite-num-sm" :title="t('compositeRotateTitle')">
          <span>°</span>
          <input
            type="number"
            min="-360"
            max="360"
            step="1"
            :value="formatNum(item.rotate || 0)"
            @change="emit('update-field', { index, field: 'rotate', value: $event.target.value })"
          >
        </label>
        <label class="crop-number-field composite-num-sm" :title="t('compositeOpacityTitle')">
          <span>%</span>
          <input
            type="number"
            min="0"
            max="100"
            step="5"
            :value="opacityPercent(item)"
            @change="emit('update-field', { index, field: 'opacity', value: Number($event.target.value) / 100 })"
          >
        </label>
        <div class="composite-row-actions">
          <button
            type="button"
            class="composite-icon-btn"
            :disabled="index === 0"
            :title="t('compositeMoveUpTitle')"
            @click.stop="emit('move', { index, delta: -1 })"
          >
            <ArrowUp />
          </button>
          <button
            type="button"
            class="composite-icon-btn"
            :disabled="index === placements.length - 1"
            :title="t('compositeMoveDownTitle')"
            @click.stop="emit('move', { index, delta: 1 })"
          >
            <ArrowDown />
          </button>
          <button
            type="button"
            class="composite-icon-btn"
            :title="t('compositeDuplicateTitle')"
            @click.stop="emit('duplicate', index)"
          >
            <Copy />
          </button>
          <button
            type="button"
            class="composite-icon-btn is-danger"
            :title="t('compositeDeleteTitle')"
            @click.stop="emit('remove', index)"
          >
            <Trash2 />
          </button>
        </div>
      </div>
      <div class="composite-order-hint">
        {{ t("compositeOrderHint") }}
      </div>
    </div>
  </div>
</template>
