<script setup>
import { nextTick, ref } from "vue";
import {
  Check,
  Eraser,
  Minus,
  Plus,
  Trash2,
  Undo2,
  X,
} from "@lucide/vue";
import { t } from "../lib/i18n.js";

const props = defineProps({
  sources: { type: Array, default: () => [] },
  selectedSourceIndex: { type: Number, default: 0 },
  frames: { type: Array, default: () => [] },
  selectedFrameIndex: { type: Number, default: 0 },
  mode: { type: String, default: "include" },
  drawing: { type: Boolean, default: false },
  canFinish: { type: Boolean, default: false },
  canUndo: { type: Boolean, default: false },
  canDelete: { type: Boolean, default: false },
  canClear: { type: Boolean, default: false },
  paths: { type: Array, default: () => [] },
  selectedPathIndex: { type: Number, default: -1 },
  zoomPercent: { type: Number, default: 100 },
  zoomFitActive: { type: Boolean, default: true },
});

const emit = defineEmits([
  "select-source",
  "select-frame",
  "toggle-mode",
  "finish",
  "cancel",
  "undo",
  "delete",
  "clear",
  "select-path",
  "zoom-out",
  "zoom-fit",
  "zoom-in",
]);

const pathListRef = ref(null);
const PATH_NAV_KEYS = new Set(["ArrowUp", "ArrowDown", "Home", "End"]);

function onPathClick(index) {
  emit("select-path", index);
  pathListRef.value?.focus({ preventScroll: true });
}

function onPathListKeyDown(event) {
  if (event.altKey || event.ctrlKey || event.metaKey) return;
  const key = event.key;
  if (!PATH_NAV_KEYS.has(key)) return;
  const count = props.paths.length;
  if (!count) return;
  event.preventDefault();
  const current = props.selectedPathIndex;
  let nextIndex;
  if (current < 0 || current >= count) {
    nextIndex = key === "ArrowUp" || key === "End" ? count - 1 : 0;
  } else if (key === "ArrowUp") {
    nextIndex = Math.max(0, current - 1);
  } else if (key === "ArrowDown") {
    nextIndex = Math.min(count - 1, current + 1);
  } else if (key === "Home") {
    nextIndex = 0;
  } else {
    nextIndex = count - 1;
  }
  if (nextIndex !== current) {
    emit("select-path", nextIndex);
  }
  nextTick(() => {
    const active = pathListRef.value?.querySelector(".path-row.is-selected");
    active?.scrollIntoView({ block: "nearest" });
  });
}
</script>

<template>
  <aside class="tool-panel">
    <div class="panel-section selection-section">
      <label class="field">
        <span>{{ t("sourceLabel") }}</span>
        <select
          id="source-select"
          :value="selectedSourceIndex"
          @change="emit('select-source', Number($event.target.value))"
        >
          <option v-for="source in sources" :key="source.id" :value="source.id">
            {{
              t("sourceOption", {
                resource: source.resource,
                count: source.frames?.length || 0,
              })
            }}
          </option>
        </select>
      </label>

      <label class="field">
        <span>{{ t("frameLabel") }}</span>
        <select
          id="frame-select"
          :value="selectedFrameIndex"
          @change="emit('select-frame', Number($event.target.value))"
        >
          <option
            v-for="frame in frames"
            :key="frame.index"
            :value="frame.index"
          >
            {{
              t("frameOption", {
                index: frame.index,
                width: frame.width,
                height: frame.height,
              })
            }}
          </option>
        </select>
      </label>
    </div>

    <div class="panel-section">
      <div class="segmented" role="group" :aria-label="t('drawModeAria')">
        <button
          id="include-mode"
          class="segment"
          :class="{ 'is-active': mode === 'include' }"
          type="button"
          :aria-pressed="String(mode === 'include')"
          @click="emit('toggle-mode', 'include')"
        >
          <Plus :size="16" aria-hidden="true" />
          <span>{{ t("includeMode") }}</span>
        </button>
        <button
          id="exclude-mode"
          class="segment"
          :class="{ 'is-active': mode === 'exclude' }"
          type="button"
          :aria-pressed="String(mode === 'exclude')"
          @click="emit('toggle-mode', 'exclude')"
        >
          <Minus :size="16" aria-hidden="true" />
          <span>{{ t("excludeMode") }}</span>
        </button>
      </div>

      <div class="action-row">
        <button
          id="finish-button"
          class="button button-primary"
          type="button"
          :disabled="!canFinish"
          @click="emit('finish')"
        >
          <Check :size="16" aria-hidden="true" />
          <span>{{ t("finish") }}</span>
        </button>
        <button
          id="cancel-button"
          class="button button-secondary"
          type="button"
          :disabled="!drawing"
          @click="emit('cancel')"
        >
          <X :size="16" aria-hidden="true" />
          <span>{{ t("cancel") }}</span>
        </button>
      </div>

      <div class="action-row">
        <button
          id="undo-button"
          class="button button-secondary"
          type="button"
          :disabled="!canUndo"
          @click="emit('undo')"
        >
          <Undo2 :size="16" aria-hidden="true" />
          <span>{{ t("undo") }}</span>
        </button>
        <button
          id="delete-button"
          class="button button-secondary"
          type="button"
          :disabled="!canDelete"
          @click="emit('delete')"
        >
          <Trash2 :size="16" aria-hidden="true" />
          <span>{{ t("delete") }}</span>
        </button>
        <button
          id="clear-button"
          class="button button-secondary"
          type="button"
          :disabled="!canClear"
          @click="emit('clear')"
        >
          <Eraser :size="16" aria-hidden="true" />
          <span>{{ t("clear") }}</span>
        </button>
      </div>
    </div>

    <div class="panel-section path-section">
      <div class="section-heading">
        <h2>{{ t("pathsHeading") }}</h2>
        <span id="path-count">{{ paths.length }}</span>
      </div>
      <div
        id="path-list"
        ref="pathListRef"
        class="path-list"
        tabindex="0"
        @keydown="onPathListKeyDown"
      >
        <div v-if="paths.length === 0" class="path-empty">
          {{ t("pathsEmpty") }}
        </div>
        <button
          v-for="(path, index) in paths"
          :key="index"
          type="button"
          tabindex="-1"
          class="path-row"
          :class="{ 'is-selected': index === selectedPathIndex }"
          :data-kind="path.include ? 'include' : 'exclude'"
          @click="onPathClick(index)"
        >
          <span class="path-swatch" />
          <span class="path-label">
            {{ path.include ? t("includeMode") : t("excludeMode") }} {{ index + 1 }}
          </span>
          <span class="path-points">{{ path.points.length }}</span>
        </button>
      </div>
    </div>

    <div class="zoom-row" role="group" :aria-label="t('zoomAria')">
      <button
        id="zoom-out"
        class="icon-button"
        type="button"
        :aria-label="t('zoomOut')"
        :title="t('zoomOut')"
        @click="emit('zoom-out')"
      >
        <Minus :size="16" aria-hidden="true" />
      </button>
      <button
        id="zoom-fit"
        class="button button-ghost"
        :class="{ 'is-active': zoomFitActive }"
        type="button"
        :aria-pressed="String(zoomFitActive)"
        @click="emit('zoom-fit')"
      >
        {{ t("zoomFit") }}
      </button>
      <span id="zoom-value" class="zoom-value">{{ zoomPercent }}%</span>
      <button
        id="zoom-in"
        class="icon-button"
        type="button"
        :aria-label="t('zoomIn')"
        :title="t('zoomIn')"
        @click="emit('zoom-in')"
      >
        <Plus :size="16" aria-hidden="true" />
      </button>
    </div>
  </aside>
</template>
