<script setup>
import {
  ChevronLeft,
  ChevronRight,
  ListPlus,
  RotateCcw,
  Save,
  ScanSearch,
} from "@lucide/vue";
import { t } from "../lib/i18n.js";

defineProps({
  embedded: { type: Boolean, default: false },
  saveStatusText: { type: String, default: "" },
  saveError: { type: Boolean, default: false },
  saveDirty: { type: Boolean, default: false },
  savePathText: { type: String, default: "" },
  selectOptions: { type: Array, default: () => [] },
  selectedValue: { type: [String, Number], default: "" },
  selectDisabled: { type: Boolean, default: true },
  prevDisabled: { type: Boolean, default: true },
  nextDisabled: { type: Boolean, default: true },
  showScan: { type: Boolean, default: true },
  scanDisabled: { type: Boolean, default: false },
  resetDisabled: { type: Boolean, default: true },
  showPattern: { type: Boolean, default: true },
  patternDisabled: { type: Boolean, default: true },
  exportDisabled: { type: Boolean, default: true },
  previewRendering: { type: String, default: "pixelated" },
});

const emit = defineEmits([
  "select-change",
  "previous",
  "next",
  "scan",
  "reset",
  "pattern",
  "export",
  "update:previewRendering",
]);
</script>

<template>
  <header class="app-header" :class="{ 'is-embedded': embedded }">
    <div class="title-block">
      <template v-if="!embedded">
        <span class="eyebrow">{{ t("eyebrow") }}</span>
        <h1>{{ t("heading") }}</h1>
      </template>
      <span
        id="save-status"
        class="save-status"
        :class="{ 'is-error': saveError, 'is-dirty': saveDirty }"
        aria-live="polite"
      >
        {{ saveStatusText }}
      </span>
      <span id="save-path" class="save-path">{{ savePathText }}</span>
      <span v-if="!embedded" class="mapping-rule">{{ t("ruleHint") }}</span>
    </div>

    <div class="toolbar">
      <label class="field">
        <span>{{ t("creatureLabel") }}</span>
        <select
          id="creature-select"
          :value="selectedValue"
          :disabled="selectDisabled"
          @change="emit('select-change', Number($event.target.value))"
        >
          <option v-for="opt in selectOptions" :key="opt.value" :value="opt.value">
            {{ opt.label }}
          </option>
        </select>
      </label>

      <div class="navigation-buttons">
        <button
          id="previous-button"
          class="button button-secondary"
          type="button"
          :disabled="prevDisabled"
          @click="emit('previous')"
        >
          <ChevronLeft :size="16" aria-hidden="true" />
          <span>{{ t("previous") }}</span>
        </button>
        <button
          id="next-button"
          class="button button-secondary"
          type="button"
          :disabled="nextDisabled"
          @click="emit('next')"
        >
          <span>{{ t("next") }}</span>
          <ChevronRight :size="16" aria-hidden="true" />
        </button>
      </div>

      <button
        v-show="showScan"
        id="scan-button"
        class="button button-primary"
        type="button"
        :disabled="scanDisabled"
        @click="emit('scan')"
      >
        <ScanSearch :size="16" aria-hidden="true" />
        <span>{{ t("autoScan") }}</span>
      </button>

      <button
        id="reset-button"
        class="button button-secondary"
        type="button"
        :disabled="resetDisabled"
        @click="emit('reset')"
      >
        <RotateCcw :size="16" aria-hidden="true" />
        <span>{{ t("reset") }}</span>
      </button>

      <button
        v-show="showPattern"
        id="pattern-button"
        class="button button-secondary"
        type="button"
        :disabled="patternDisabled"
        @click="emit('pattern')"
      >
        <ListPlus :size="16" aria-hidden="true" />
        <span>{{ t("patternAll") }}</span>
      </button>

      <button
        id="export-button"
        class="button button-primary"
        type="button"
        :disabled="exportDisabled"
        @click="emit('export')"
      >
        <Save :size="16" aria-hidden="true" />
        <span>{{ t("saveToConfig") }}</span>
      </button>

      <div
        class="rendering-segmented"
        role="group"
        :aria-label="t('renderingAria')"
      >
        <button
          class="rendering-segment"
          :class="{ 'is-active': previewRendering === 'pixelated' }"
          type="button"
          :aria-pressed="String(previewRendering === 'pixelated')"
          :title="t('renderingPixelatedTitle')"
          @click="emit('update:previewRendering', 'pixelated')"
        >
          {{ t("renderingPixelated") }}
        </button>
        <button
          class="rendering-segment"
          :class="{ 'is-active': previewRendering === 'smooth' }"
          type="button"
          :aria-pressed="String(previewRendering === 'smooth')"
          :title="t('renderingSmoothTitle')"
          @click="emit('update:previewRendering', 'smooth')"
        >
          {{ t("renderingSmooth") }}
        </button>
      </div>
    </div>
  </header>
</template>
