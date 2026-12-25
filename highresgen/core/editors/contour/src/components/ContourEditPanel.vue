<script setup>
import { onBeforeUnmount, onMounted, ref } from "vue";
import {
  Crosshair,
  Eraser,
  Pencil,
  Redo2,
  Save,
  SlidersHorizontal,
  Undo2,
} from "@lucide/vue";
import { t } from "../lib/i18n.js";
import ContourAdjustmentPanel from "./ContourAdjustmentPanel.vue";

const paramsOpen = ref(false);
const paramsAnchorRef = ref(null);

function toggleParams() {
  paramsOpen.value = !paramsOpen.value;
}

function onGlobalPointerDown(event) {
  if (!paramsOpen.value || !paramsAnchorRef.value) return;
  const path = typeof event.composedPath === "function" ? event.composedPath() : [];
  if (path.includes(paramsAnchorRef.value) || paramsAnchorRef.value.contains(event.target)) {
    return;
  }
  paramsOpen.value = false;
}

function onGlobalKeyDown(event) {
  if (paramsOpen.value && event.key === "Escape") {
    paramsOpen.value = false;
  }
}

onMounted(() => {
  window.addEventListener("pointerdown", onGlobalPointerDown, true);
  window.addEventListener("keydown", onGlobalKeyDown);
});

onBeforeUnmount(() => {
  window.removeEventListener("pointerdown", onGlobalPointerDown, true);
  window.removeEventListener("keydown", onGlobalKeyDown);
});
</script>

<template>
  <section class="panel edit-panel toolbar-strip">
    <div class="edit-toolbar-row">
      <div class="panel-heading">
        <div class="panel-heading-title">
          <h2>{{ t("editHeading") }}</h2>
          <span
            id="saveStateBadge"
            class="save-state-badge"
            role="status"
            aria-live="polite"
          />
        </div>
        <button
          id="saveButton"
          class="button button-primary save-contour"
          type="button"
        >
          <Save :size="14" aria-hidden="true" style="vertical-align: -2px; margin-right: 4px" />
          <span class="save-button-label">{{ t("save") }}</span>
        </button>
      </div>

      <span class="toolbar-sep" aria-hidden="true" />

      <div
        class="segmented segmented-3"
        role="radiogroup"
        :aria-label="t('drawToolsAria')"
      >
        <button
          id="traceModeButton"
          class="is-active"
          type="button"
          role="radio"
          aria-checked="true"
          :title="t('traceModeTitle')"
        >
          <Pencil :size="14" aria-hidden="true" style="vertical-align: -2px; margin-right: 4px" />
          <span>{{ t("traceMode") }}</span>
        </button>
        <button
          id="eraserModeButton"
          type="button"
          role="radio"
          aria-checked="false"
        >
          <Eraser :size="14" aria-hidden="true" style="vertical-align: -2px; margin-right: 4px" />
          <span>{{ t("eraserMode") }}</span>
        </button>
        <button
          id="samPointModeButton"
          type="button"
          role="radio"
          aria-checked="false"
          :title="t('samPointModeTitle')"
        >
          <Crosshair :size="14" aria-hidden="true" style="vertical-align: -2px; margin-right: 4px" />
          <span>{{ t("samPointMode") }}</span>
        </button>
      </div>

      <div class="button-grid">
        <button
          id="undoTraceButton"
          class="button button-secondary"
          type="button"
          :title="t('undoTitle')"
        >
          <Undo2 :size="14" aria-hidden="true" style="vertical-align: -2px; margin-right: 4px" />
          <span>{{ t("undo") }}</span>
        </button>
        <button
          id="redoButton"
          class="button button-secondary"
          type="button"
          :title="t('redoTitle')"
        >
          <Redo2 :size="14" aria-hidden="true" style="vertical-align: -2px; margin-right: 4px" />
          <span>{{ t("redo") }}</span>
        </button>
      </div>

      <div ref="paramsAnchorRef" class="params-popover-anchor">
        <button
          id="toolParamsButton"
          class="button button-secondary params-toggle-button"
          :class="{ 'is-active': paramsOpen }"
          type="button"
          aria-haspopup="dialog"
          :aria-expanded="String(paramsOpen)"
          :title="t('paramsButtonTitle')"
          @click.stop="toggleParams"
        >
          <SlidersHorizontal :size="14" aria-hidden="true" style="vertical-align: -2px; margin-right: 4px" />
          <span>{{ t("paramsButton") }}</span>
        </button>
        <div
          v-show="paramsOpen"
          class="params-popover"
          role="dialog"
          :aria-label="t('adjustHeading')"
        >
          <ContourAdjustmentPanel />
        </div>
      </div>

      <span class="toolbar-sep" aria-hidden="true" />

      <div class="field auto-cutout-field">
        <span class="field-label">{{ t("autoCutoutLabel") }}</span>
        <div
          id="autoCutoutGroup"
          class="auto-cutout-grid"
          role="group"
          :aria-label="t('autoCutoutAria')"
        >
          <button
            class="button button-secondary auto-cutout-button"
            type="button"
            data-cutout-scheme="birefnet-portrait"
            :title="t('schemePortraitTitle')"
          >
            {{ t("schemePortrait") }}
          </button>
          <button
            class="button button-secondary auto-cutout-button"
            type="button"
            data-cutout-scheme="birefnet-general"
            :title="t('schemeGeneralTitle')"
          >
            {{ t("schemeGeneral") }}
          </button>
          <button
            class="button button-secondary auto-cutout-button"
            type="button"
            data-cutout-scheme="birefnet-union"
            :title="t('schemeUnionTitle')"
          >
            {{ t("schemeUnion") }}
          </button>
          <button
            class="button button-secondary auto-cutout-button"
            type="button"
            data-cutout-scheme="projection"
            :title="t('schemeProjectionTitle')"
          >
            {{ t("schemeProjection") }}
          </button>
          <button
            class="button button-secondary auto-cutout-button"
            type="button"
            data-cutout-scheme="grabcut"
            :title="t('schemeGrabcutTitle')"
          >
            {{ t("schemeGrabcut") }}
          </button>
          <button
            class="button button-secondary auto-cutout-button auto-cutout-ai"
            type="button"
            data-cutout-scheme="vlm-select"
            :title="t('schemeVlmSelectTitle')"
          >
            {{ t("schemeVlmSelect") }}
          </button>
          <button
            class="button button-secondary auto-cutout-button auto-cutout-ai auto-cutout-span"
            type="button"
            data-cutout-scheme="vlm-sam2"
            :title="t('schemeVlmSam2Title')"
          >
            {{ t("schemeVlmSam2") }}
          </button>
        </div>
        <div id="autoCutoutStatus" class="auto-cutout-status" role="status" />
      </div>
    </div>

    <div id="samPointPanel" class="sam-point-panel" hidden>
      <div class="sam-point-row">
        <div class="sam-submode-tabs" role="group" :aria-label="t('samSubModeAria')">
          <button
            id="samOpReplaceButton"
            class="button button-secondary is-active"
            type="button"
            data-sam-op="replace"
            :title="t('samOpReplaceTitle')"
          >
            {{ t("samOpReplace") }}
          </button>
          <button
            id="samOpPatchButton"
            class="button button-secondary"
            type="button"
            data-sam-op="patch"
            :title="t('samOpPatchTitle')"
          >
            {{ t("samOpPatch") }}
          </button>
        </div>
        <button
          id="samClearPointsButton"
          class="button button-secondary"
          type="button"
          :title="t('samClearPointsTitle')"
        >
          {{ t("samClearPoints") }}
        </button>
      </div>
      <div id="samPointHint" class="sam-point-hint">
        {{ t("samPointHintDefault") }}
      </div>
      <div id="samPointStatus" class="sam-point-status" role="status" />
    </div>

    <div class="contour-legend" aria-hidden="true">
      <span><i class="legend-guide" />{{ t("legendGuide") }}</span>
      <span><i class="legend-open" />{{ t("legendOpen") }}</span>
      <span><i class="legend-closed" />{{ t("legendClosed") }}</span>
      <span><i class="legend-node pending" />{{ t("legendPendingNode") }}</span>
      <span><i class="legend-node connected" />{{ t("legendConnectedNode") }}</span>
    </div>
  </section>
</template>
