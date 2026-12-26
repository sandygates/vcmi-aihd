<script setup>
import { computed, ref, watch } from "vue";
import {
  Check,
  Eraser,
  Layers,
  Pencil,
  RotateCcw,
  Save,
  Trash2,
  Undo2,
  Wand2,
  X,
} from "@lucide/vue";
import { t } from "../../lib/i18n.js";
import {
  computeRefinePreviewTiles,
  fixedFrameEdgeFeatherEntries,
  fixedFrameRefineEntries,
  fixedFrameSeedEntries,
  hasFixedSeedValue,
  normalizedResourceFrameEdgeFeathers,
  normalizedResourceFrameRefines,
  normalizedResourceFrameSeeds,
  normalizedSingleEdgeFeather,
  normalizedSingleRefine,
  parseSeedInputText,
} from "../../lib/refineContour.js";
import { handleApiError } from "../../stores/studioStore.js";
import {
  artworkState,
  autoDetectCurrentFeatherFromBackground,
  batchAutoDetectFeathersFromBackground,
  finishFeatherDraftContour,
  finishRefineDraftContour,
  loadArtworkPreviewFrame,
  refreshArtworkPreviewLayout,
  renderRefineContourOverlay,
  resolveEffectiveSeed,
  saveEdgeFeatherConfig,
  saveFrameSeed,
  saveRefineConfig,
  saveResourceSeed,
  stopArtworkPlayback,
  submitCurrentFeatherForm,
  submitCurrentRefineForm,
  switchArtworkPreviewMode,
} from "../../stores/artworkStore.js";

const expanded = ref(false);
const resourceSeedText = ref("");
const frameSeedText = ref("");

const currentResource = computed(() => {
  void artworkState.filesVersion;
  if (artworkState.preview.multiple || !artworkState.preview.id) {
    return null;
  }
  return artworkState.resources.get(artworkState.preview.id) || null;
});

const isMultiFrame = computed(() => artworkState.preview.count > 1);
const frameIndex = computed(() =>
  isMultiFrame.value ? artworkState.preview.frame : -1
);
const frameNumber = computed(() =>
  isMultiFrame.value ? artworkState.preview.frame + 1 : null
);

const effectiveSeed = computed(() => {
  if (!currentResource.value) {
    return { value: artworkState.defaultSeed, source: "default" };
  }
  return resolveEffectiveSeed(currentResource.value, frameIndex.value);
});

const seedEffectiveText = computed(() => {
  const eff = effectiveSeed.value;
  if (eff.source === "frame") {
    return t("aiConfig.seedEffectiveFrame", { value: eff.value });
  }
  if (eff.source === "resource") {
    return t("aiConfig.seedEffectiveResource", { value: eff.value });
  }
  return t("aiConfig.seedEffectiveDefault", { value: eff.value });
});

const seedSummaryText = computed(() => {
  const eff = effectiveSeed.value;
  if (eff.source === "frame") {
    return t("aiConfig.seedSummaryFrame", { value: eff.value });
  }
  if (eff.source === "resource") {
    return t("aiConfig.seedSummaryResource", { value: eff.value });
  }
  return t("aiConfig.seedSummaryDefault", { value: eff.value });
});

const frameSeedEntries = computed(() =>
  currentResource.value ? fixedFrameSeedEntries(currentResource.value) : []
);

const currentFrameSeedValue = computed(() => {
  if (!currentResource.value || !isMultiFrame.value) return null;
  const map = normalizedResourceFrameSeeds(currentResource.value);
  const val = map[String(frameNumber.value)];
  return hasFixedSeedValue(val) ? val : null;
});

const activeRefine = computed(() => {
  if (!currentResource.value) return null;
  if (isMultiFrame.value) {
    const map = normalizedResourceFrameRefines(
      currentResource.value,
      artworkState.defaultRefineSeed
    );
    return map[String(frameNumber.value)] || null;
  }
  return normalizedSingleRefine(
    currentResource.value.refine,
    artworkState.defaultRefineSeed
  );
});

const refinePartsText = computed(() => {
  const cfg = activeRefine.value;
  if (!cfg) return "";
  const modelTag =
    cfg.model === "qwen-image-edit-2511"
      ? "Qwen2511"
      : cfg.model === "qwen-image-2.1-turbo"
        ? "Qwen2.1"
        : "FLUX.2";
  const parts = [modelTag, `s${cfg.seed}`, `${cfg.resolution}px`];
  if (cfg.tiled) parts.push(t("aiConfig.refinePartTiled"));
  if (cfg.matting) parts.push("BiRefNet");
  if (cfg.preserveColor) parts.push(t("aiConfig.refinePartLockColor"));
  if (cfg.contours.length > 0) {
    parts.push(t("aiConfig.refinePartRegions", { count: cfg.contours.length }));
  }
  return parts.join(" · ");
});

const refineStatusText = computed(() =>
  activeRefine.value
    ? t("aiConfig.refineStatusEnabled", { parts: refinePartsText.value })
    : t("aiConfig.refineStatusDisabled")
);

const refineSummaryText = computed(() =>
  activeRefine.value
    ? t("aiConfig.refineSummaryEnabled", { parts: refinePartsText.value })
    : t("aiConfig.refineSummaryDisabled")
);

const frameRefineEntries = computed(() =>
  currentResource.value
    ? fixedFrameRefineEntries(currentResource.value, artworkState.defaultRefineSeed)
    : []
);

const activeFeather = computed(() => {
  if (!currentResource.value) return null;
  if (isMultiFrame.value) {
    const map = normalizedResourceFrameEdgeFeathers(currentResource.value);
    return map[String(frameNumber.value)] || normalizedSingleEdgeFeather(currentResource.value.edgeFeather);
  }
  return normalizedSingleEdgeFeather(currentResource.value.edgeFeather);
});

const featherPartsText = computed(() => {
  const cfg = activeFeather.value;
  if (!cfg) return "";
  return `${cfg.width}px · ${t("aiConfig.refinePartRegions", { count: cfg.contours.length })}`;
});

const featherStatusText = computed(() =>
  activeFeather.value
    ? t("aiConfig.featherStatusEnabled", { parts: featherPartsText.value })
    : t("aiConfig.featherStatusDisabled")
);

const featherSummaryText = computed(() =>
  activeFeather.value
    ? t("aiConfig.featherSummaryEnabled", { parts: featherPartsText.value })
    : t("aiConfig.featherSummaryDisabled")
);

const frameFeatherEntries = computed(() =>
  currentResource.value
    ? fixedFrameEdgeFeatherEntries(currentResource.value)
    : []
);

const featherContourSummaryText = computed(() => {
  const ed = artworkState.featherEditor;
  const parts = [];
  if (ed.background) {
    const offsetText = Number.isInteger(ed.offsetX) && Number.isInteger(ed.offsetY)
      ? ` (${ed.offsetX}, ${ed.offsetY})`
      : "";
    parts.push(`${ed.background}${offsetText}`);
  }
  if (ed.contours.length > 0) {
    parts.push(t("aiConfig.contourSummaryRegions", { count: ed.contours.length }));
  }
  if (ed.draftPoints.length > 0) {
    parts.push(t("aiConfig.contourSummaryDraft", { count: ed.draftPoints.length }));
  }
  return parts.join(" · ");
});

const contourSummaryText = computed(() => {
  const ed = artworkState.refineEditor;
  const parts = [];
  if (ed.contours.length > 0) {
    parts.push(t("aiConfig.contourSummaryRegions", { count: ed.contours.length }));
  }
  if (ed.draftPoints.length > 0) {
    parts.push(t("aiConfig.contourSummaryDraft", { count: ed.draftPoints.length }));
  }
  if (ed.form.tiled) {
    const preview = computeRefinePreviewTiles({
      sourceWidth: artworkState.preview.sourceWidth,
      sourceHeight: artworkState.preview.sourceHeight,
      generatedFactor: artworkState.preview.generatedFactor,
      resolution: ed.form.resolution,
      tiled: ed.form.tiled,
      tileOverlap: ed.form.tileOverlap,
      contextPadding: ed.form.contextPadding,
      contours: ed.contours,
    });
    if (preview.tiles.length > 0) {
      parts.push(
        t("aiConfig.contourSummaryTiles", {
          cols: preview.cols,
          rows: preview.rows,
        })
      );
    }
  }
  return parts.join(" · ");
});

watch(
  () => [
    currentResource.value?.id,
    currentResource.value?.seed,
    frameNumber.value,
    currentFrameSeedValue.value,
  ],
  () => {
    const res = currentResource.value;
    resourceSeedText.value =
      res && hasFixedSeedValue(res.seed) ? String(res.seed) : "";
    frameSeedText.value = hasFixedSeedValue(currentFrameSeedValue.value)
      ? String(currentFrameSeedValue.value)
      : "";
  },
  { immediate: true }
);

function toggleExpand() {
  expanded.value = !expanded.value;
  requestAnimationFrame(() => {
    refreshArtworkPreviewLayout();
  });
}

async function onSubmitResourceSeed() {
  const res = currentResource.value;
  if (!res) return;
  try {
    const parsed = parseSeedInputText(resourceSeedText.value);
    await saveResourceSeed([res.id], parsed);
  } catch (error) {
    handleApiError(error);
  }
}

function onClearResourceSeed() {
  const res = currentResource.value;
  if (!res) return;
  void saveResourceSeed([res.id], null).catch(handleApiError);
}

async function onSubmitFrameSeed() {
  const res = currentResource.value;
  if (!res || !isMultiFrame.value) return;
  try {
    const parsed = parseSeedInputText(frameSeedText.value);
    await saveFrameSeed(res.id, frameNumber.value, parsed);
  } catch (error) {
    handleApiError(error);
  }
}

function onClearFrameSeed() {
  const res = currentResource.value;
  if (!res || !isMultiFrame.value) return;
  void saveFrameSeed(res.id, frameNumber.value, null).catch(handleApiError);
}

function jumpToFrame(fNum) {
  stopArtworkPlayback();
  void loadArtworkPreviewFrame(fNum - 1);
}

function removeFrameSeed(fNum) {
  const res = currentResource.value;
  if (!res) return;
  void saveFrameSeed(res.id, fNum, null).catch(handleApiError);
}

function removeFrameRefine(fNum) {
  const res = currentResource.value;
  if (!res) return;
  void saveRefineConfig(res.id, fNum, null).catch(handleApiError);
}

async function onSubmitRefine() {
  try {
    await submitCurrentRefineForm();
  } catch (error) {
    handleApiError(error);
  }
}

function onClearRefine() {
  const res = currentResource.value;
  if (!res) return;
  const fNum = isMultiFrame.value ? frameNumber.value : null;
  artworkState.refineEditor.contours = [];
  artworkState.refineEditor.draftPoints = [];
  artworkState.refineEditor.selectedIndex = -1;
  artworkState.refineEditor.editing = false;
  renderRefineContourOverlay();
  void saveRefineConfig(res.id, fNum, null).catch(handleApiError);
}

function onToggleContourEdit() {
  const ed = artworkState.refineEditor;
  const next = !ed.editing;
  if (!next && ed.draftPoints.length >= 3) {
    finishRefineDraftContour();
  }
  ed.editing = next;
  if (next) {
    artworkState.featherEditor.editing = false;
    ed.visible = true;
    if (artworkState.preview.mode === "side-by-side") {
      void switchArtworkPreviewMode(
        artworkState.preview.generatedAvailable ? "ai" : "original"
      );
    }
  }
  renderRefineContourOverlay();
}

function onUndoContourPoint() {
  if (artworkState.refineEditor.draftPoints.length > 0) {
    artworkState.refineEditor.draftPoints.pop();
    renderRefineContourOverlay();
  }
}

function onDeleteSelectedContour() {
  const ed = artworkState.refineEditor;
  if (ed.selectedIndex >= 0 && ed.selectedIndex < ed.contours.length) {
    ed.contours.splice(ed.selectedIndex, 1);
    ed.selectedIndex = -1;
    renderRefineContourOverlay();
  }
}

function onClearContours() {
  const ed = artworkState.refineEditor;
  ed.contours = [];
  ed.draftPoints = [];
  ed.selectedIndex = -1;
  renderRefineContourOverlay();
}

function onParamChanged() {
  renderRefineContourOverlay();
}

async function onSubmitFeather() {
  try {
    await submitCurrentFeatherForm();
  } catch (error) {
    handleApiError(error);
  }
}

function onClearFeather() {
  const res = currentResource.value;
  if (!res) return;
  const fNum = isMultiFrame.value ? frameNumber.value : null;
  artworkState.featherEditor.contours = [];
  artworkState.featherEditor.draftPoints = [];
  artworkState.featherEditor.selectedIndex = -1;
  artworkState.featherEditor.editing = false;
  renderRefineContourOverlay();
  void saveEdgeFeatherConfig(res.id, fNum, null).catch(handleApiError);
}

function removeFrameFeather(fNum) {
  const res = currentResource.value;
  if (!res) return;
  void saveEdgeFeatherConfig(res.id, fNum, null).catch(handleApiError);
}

function onToggleFeatherEdit() {
  const ed = artworkState.featherEditor;
  const next = !ed.editing;
  if (!next && ed.draftPoints.length >= 3) {
    finishFeatherDraftContour();
  }
  ed.editing = next;
  if (next) {
    artworkState.refineEditor.editing = false;
    ed.visible = true;
    if (artworkState.preview.mode === "side-by-side") {
      void switchArtworkPreviewMode(
        artworkState.preview.generatedAvailable ? "ai" : "original"
      );
    }
  }
  renderRefineContourOverlay();
}

function onUndoFeatherPoint() {
  if (artworkState.featherEditor.draftPoints.length > 0) {
    artworkState.featherEditor.draftPoints.pop();
    renderRefineContourOverlay();
  }
}

function onDeleteSelectedFeatherContour() {
  const ed = artworkState.featherEditor;
  if (ed.selectedIndex >= 0 && ed.selectedIndex < ed.contours.length) {
    ed.contours.splice(ed.selectedIndex, 1);
    ed.selectedIndex = -1;
    renderRefineContourOverlay();
  }
}

function onClearFeatherContours() {
  const ed = artworkState.featherEditor;
  ed.contours = [];
  ed.draftPoints = [];
  ed.selectedIndex = -1;
  renderRefineContourOverlay();
}

async function onAutoDetectFeather() {
  try {
    await autoDetectCurrentFeatherFromBackground();
  } catch (error) {
    handleApiError(error);
  }
}

async function onBatchAutoDetectFeathers() {
  try {
    await batchAutoDetectFeathersFromBackground();
  } catch (error) {
    handleApiError(error);
  }
}
</script>

<template>
  <div
    v-if="currentResource"
    id="preview-ai-config"
    class="preview-ai-config"
    :class="{ 'is-collapsed': !expanded }"
  >
    <button
      id="preview-ai-config-toggle"
      class="preview-ai-config-toggle"
      type="button"
      :aria-expanded="String(expanded)"
      aria-controls="preview-ai-config-body"
      @click="toggleExpand"
    >
      <span class="preview-ai-config-heading">
        <span class="preview-ai-config-caret" aria-hidden="true">
          {{ expanded ? "▾" : "▸" }}
        </span>
        <strong>{{ t("aiConfig.heading") }}</strong>
      </span>
      <span class="preview-ai-config-badges">
        <span
          class="seed-effective-badge"
          :class="`is-${effectiveSeed.source}`"
        >
          {{ seedSummaryText }}
        </span>
        <span
          class="seed-effective-badge"
          :class="activeRefine ? 'is-refine' : 'is-default'"
        >
          {{ refineSummaryText }}
        </span>
        <span
          class="seed-effective-badge"
          :class="activeFeather ? 'is-feather' : 'is-default'"
        >
          {{ featherSummaryText }}
        </span>
      </span>
    </button>

    <div
      v-show="expanded"
      id="preview-ai-config-body"
      class="preview-ai-config-body"
    >
      <div id="preview-seed-bar" class="preview-seed-bar">
        <div class="seed-bar-header">
          <strong>{{ t("aiConfig.seedHeading") }}</strong>
          <span
            class="seed-effective-badge"
            :class="`is-${effectiveSeed.source}`"
          >
            {{ seedEffectiveText }}
          </span>
        </div>

        <div class="seed-bar-controls">
          <div class="seed-field">
            <span class="seed-field-label">
              {{ isMultiFrame ? t("aiConfig.wholeSeed") : t("aiConfig.imageSeed") }}
            </span>
            <input
              v-model="resourceSeedText"
              type="text"
              inputmode="numeric"
              :placeholder="
                t('aiConfig.seedPlaceholderWithDefault', {
                  seed: artworkState.defaultSeed,
                })
              "
              @keydown.enter.prevent="onSubmitResourceSeed"
            >
            <button
              class="button compact"
              type="button"
              @click="onSubmitResourceSeed"
            >
              <Check class="button-icon" :size="14" aria-hidden="true" />
              <span>{{ t("common.apply") }}</span>
            </button>
            <button
              class="button secondary compact"
              type="button"
              :disabled="!hasFixedSeedValue(currentResource.seed)"
              :title="t('aiConfig.seedRestoreDefaultTitle')"
              @click="onClearResourceSeed"
            >
              <RotateCcw class="button-icon" :size="14" aria-hidden="true" />
              <span>{{ t("common.default") }}</span>
            </button>
          </div>

          <div v-if="isMultiFrame" class="seed-field">
            <span class="seed-field-label">
              {{ t("aiConfig.frameSeedLabel", { frame: frameNumber }) }}
            </span>
            <input
              v-model="frameSeedText"
              type="text"
              inputmode="numeric"
              :placeholder="
                hasFixedSeedValue(currentResource.seed)
                  ? t('aiConfig.seedPlaceholderFollowWhole', {
                    seed: currentResource.seed,
                  })
                  : t('aiConfig.seedPlaceholderWithDefault', {
                    seed: artworkState.defaultSeed,
                  })
              "
              @keydown.enter.prevent="onSubmitFrameSeed"
            >
            <button
              class="button compact"
              type="button"
              @click="onSubmitFrameSeed"
            >
              <Check class="button-icon" :size="14" aria-hidden="true" />
              <span>{{ t("common.apply") }}</span>
            </button>
            <button
              class="button secondary compact"
              type="button"
              :disabled="!hasFixedSeedValue(currentFrameSeedValue)"
              :title="t('aiConfig.frameSeedClearTitle')"
              @click="onClearFrameSeed"
            >
              <X class="button-icon" :size="14" aria-hidden="true" />
              <span>{{ t("common.clear") }}</span>
            </button>
          </div>
        </div>

        <div
          v-if="isMultiFrame && frameSeedEntries.length > 0"
          class="frame-seed-chips"
        >
          <span
            v-for="[fNum, seedValue] in frameSeedEntries"
            :key="fNum"
            class="frame-seed-chip"
            :class="{ active: fNum === frameNumber }"
            :title="
              t('aiConfig.frameSeedChipTitle', { frame: fNum, seed: seedValue })
            "
            @click="jumpToFrame(fNum)"
          >
            <span>#{{ fNum }}: {{ seedValue }}</span>
            <button
              type="button"
              class="frame-seed-chip-remove"
              :title="t('aiConfig.frameSeedChipRemoveTitle', { frame: fNum })"
              @click.stop="removeFrameSeed(fNum)"
            >
              ×
            </button>
          </span>
        </div>
      </div>

      <div id="preview-refine-bar" class="preview-seed-bar preview-refine-bar">
        <div class="seed-bar-header">
          <strong>
            {{
              isMultiFrame
                ? t("aiConfig.refineHeadingFrame", { frame: frameNumber })
                : t("aiConfig.refineHeading")
            }}
          </strong>
          <span
            class="seed-effective-badge"
            :class="activeRefine ? 'is-refine' : 'is-default'"
          >
            {{ refineStatusText }}
          </span>
        </div>

        <div class="refine-bar-controls">
          <input
            v-model="artworkState.refineEditor.form.prompt"
            class="refine-prompt-input"
            type="text"
            :placeholder="t('aiConfig.refinePromptPlaceholder')"
            @keydown.enter.prevent="onSubmitRefine"
          >
          <div class="seed-field">
            <span class="seed-field-label">Seed</span>
            <input
              v-model="artworkState.refineEditor.form.seed"
              type="text"
              inputmode="numeric"
              :placeholder="String(artworkState.defaultRefineSeed)"
              @keydown.enter.prevent="onSubmitRefine"
            >
            <button class="button compact" type="button" @click="onSubmitRefine">
              <Save class="button-icon" :size="14" aria-hidden="true" />
              <span>{{ t("common.save") }}</span>
            </button>
            <button
              class="button secondary compact"
              type="button"
              :disabled="!activeRefine"
              :title="t('aiConfig.refineClearTitle')"
              @click="onClearRefine"
            >
              <X class="button-icon" :size="14" aria-hidden="true" />
              <span>{{ t("common.clear") }}</span>
            </button>
          </div>
        </div>

        <div class="refine-params-row">
          <label class="refine-mini-field" :title="t('aiConfig.refineModelTitle')">
            <span>{{ t("aiConfig.refineModel") }}</span>
            <select v-model="artworkState.refineEditor.form.model">
              <option value="flux2-klein-4b">FLUX.2-Klein 4B</option>
              <option value="qwen-image-edit-2511">Qwen-Image-Edit-2511</option>
              <option value="qwen-image-2.1-turbo">Qwen-Image-2.1 Turbo</option>
            </select>
          </label>
          <label class="refine-mini-field" :title="t('aiConfig.refineResolutionTitle')">
            <span>{{ t("aiConfig.refineResolution") }}</span>
            <input
              v-model="artworkState.refineEditor.form.resolution"
              type="number"
              min="256"
              max="1536"
              step="64"
              placeholder="640"
              @input="onParamChanged"
              @change="onParamChanged"
            >
          </label>
          <label class="refine-mini-field" :title="t('aiConfig.refineStepsTitle')">
            <span>{{ t("aiConfig.refineSteps") }}</span>
            <input
              v-model="artworkState.refineEditor.form.steps"
              type="number"
              min="1"
              max="30"
              step="1"
              :placeholder="
                artworkState.refineEditor.form.model === 'qwen-image-2.1-turbo' ||
                artworkState.refineEditor.form.model === 'qwen-image-edit-2511'
                  ? '8'
                  : '4'
              "
            >
          </label>
          <label class="refine-check-field" :title="t('aiConfig.refineTiledTitle')">
            <input
              v-model="artworkState.refineEditor.form.tiled"
              type="checkbox"
              @change="onParamChanged"
            >
            <span>{{ t("aiConfig.refineTiled") }}</span>
          </label>
          <label class="refine-mini-field" :title="t('aiConfig.refineOverlapTitle')">
            <span>{{ t("aiConfig.refineOverlap") }}</span>
            <input
              v-model="artworkState.refineEditor.form.tileOverlap"
              type="number"
              min="0"
              max="1024"
              step="32"
              placeholder="256"
              @input="onParamChanged"
              @change="onParamChanged"
            >
          </label>
          <label class="refine-mini-field" :title="t('aiConfig.refineFeatherTitle')">
            <span>{{ t("aiConfig.refineFeather") }}</span>
            <input
              v-model="artworkState.refineEditor.form.feather"
              type="number"
              min="0"
              max="256"
              step="2"
              placeholder="16"
              @input="onParamChanged"
              @change="onParamChanged"
            >
          </label>
          <label class="refine-mini-field" :title="t('aiConfig.refinePaddingTitle')">
            <span>{{ t("aiConfig.refinePadding") }}</span>
            <input
              v-model="artworkState.refineEditor.form.contextPadding"
              type="number"
              min="0"
              max="2048"
              step="16"
              placeholder="160"
              @input="onParamChanged"
              @change="onParamChanged"
            >
          </label>
          <label class="refine-check-field" :title="t('aiConfig.refineMattingTitle')">
            <input
              v-model="artworkState.refineEditor.form.matting"
              type="checkbox"
            >
            <span>{{ t("aiConfig.refineMatting") }}</span>
          </label>
          <label
            class="refine-check-field"
            :title="t('aiConfig.refinePreserveColorTitle')"
          >
            <input
              v-model="artworkState.refineEditor.form.preserveColor"
              type="checkbox"
            >
            <span>{{ t("aiConfig.refinePreserveColor") }}</span>
          </label>
        </div>

        <div class="refine-contour-row">
          <button
            class="button secondary compact"
            :class="{ 'is-editing': artworkState.refineEditor.editing }"
            type="button"
            :title="t('aiConfig.contourEditTitle')"
            @click="onToggleContourEdit"
          >
            <Pencil class="button-icon" :size="14" aria-hidden="true" />
            <span>
              {{
                artworkState.refineEditor.editing
                  ? t("aiConfig.contourEditDone")
                  : t("aiConfig.contourEdit")
              }}
            </span>
          </button>
          <div
            class="refine-contour-mode-group"
            role="group"
            :aria-label="t('aiConfig.contourModeAria')"
          >
            <button
              class="button compact"
              :class="{
                active: artworkState.refineEditor.mode === 'include',
                secondary: artworkState.refineEditor.mode !== 'include',
              }"
              type="button"
              :title="t('aiConfig.contourIncludeTitle')"
              @click="artworkState.refineEditor.mode = 'include'"
            >
              {{ t("aiConfig.contourInclude") }}
            </button>
            <button
              class="button compact"
              :class="{
                active: artworkState.refineEditor.mode === 'exclude',
                secondary: artworkState.refineEditor.mode !== 'exclude',
              }"
              type="button"
              :title="t('aiConfig.contourExcludeTitle')"
              @click="artworkState.refineEditor.mode = 'exclude'"
            >
              {{ t("aiConfig.contourExclude") }}
            </button>
          </div>
          <label
            class="refine-check-field"
            :title="t('aiConfig.contourVisibleTitle')"
          >
            <input
              v-model="artworkState.refineEditor.visible"
              type="checkbox"
              @change="renderRefineContourOverlay"
            >
            <span>{{ t("common.show") }}</span>
          </label>
          <button
            class="button secondary compact"
            type="button"
            :disabled="artworkState.refineEditor.draftPoints.length < 3"
            :title="t('aiConfig.contourFinishTitle')"
            @click="finishRefineDraftContour"
          >
            <Check class="button-icon" :size="14" aria-hidden="true" />
            <span>{{ t("aiConfig.contourFinish") }}</span>
          </button>
          <button
            class="button secondary compact"
            type="button"
            :disabled="artworkState.refineEditor.draftPoints.length === 0"
            :title="t('aiConfig.contourUndoTitle')"
            @click="onUndoContourPoint"
          >
            <Undo2 class="button-icon" :size="14" aria-hidden="true" />
            <span>{{ t("aiConfig.contourUndo") }}</span>
          </button>
          <button
            class="button secondary compact"
            type="button"
            :disabled="
              artworkState.refineEditor.selectedIndex < 0
              || artworkState.refineEditor.selectedIndex >= artworkState.refineEditor.contours.length
            "
            :title="t('aiConfig.contourDeleteTitle')"
            @click="onDeleteSelectedContour"
          >
            <Trash2 class="button-icon" :size="14" aria-hidden="true" />
            <span>{{ t("aiConfig.contourDelete") }}</span>
          </button>
          <button
            class="button secondary compact"
            type="button"
            :disabled="
              artworkState.refineEditor.contours.length === 0
              && artworkState.refineEditor.draftPoints.length === 0
            "
            :title="t('aiConfig.contourClearTitle')"
            @click="onClearContours"
          >
            <Eraser class="button-icon" :size="14" aria-hidden="true" />
            <span>{{ t("common.clear") }}</span>
          </button>
          <span class="refine-contour-summary">{{ contourSummaryText }}</span>
        </div>

        <div
          v-if="isMultiFrame && frameRefineEntries.length > 0"
          class="frame-seed-chips"
        >
          <span
            v-for="[fNum, cfg] in frameRefineEntries"
            :key="fNum"
            class="frame-seed-chip is-refine"
            :class="{ active: fNum === frameNumber }"
            :title="
              t('aiConfig.frameRefineChipTitle', {
                frame: fNum,
                seed: cfg.seed,
                prompt: cfg.prompt,
              })
            "
            @click="jumpToFrame(fNum)"
          >
            <span>
              {{ t("aiConfig.frameRefineChipLabel", { frame: fNum, seed: cfg.seed }) }}
            </span>
            <button
              type="button"
              class="frame-seed-chip-remove"
              :title="t('aiConfig.frameRefineChipRemoveTitle', { frame: fNum })"
              @click.stop="removeFrameRefine(fNum)"
            >
              ×
            </button>
          </span>
        </div>
      </div>

      <div id="preview-feather-bar" class="preview-seed-bar preview-feather-bar">
        <div class="seed-bar-header">
          <strong>
            {{
              isMultiFrame
                ? t("aiConfig.featherHeadingFrame", { frame: frameNumber })
                : t("aiConfig.featherHeading")
            }}
          </strong>
          <span
            class="seed-effective-badge"
            :class="activeFeather ? 'is-feather' : 'is-default'"
          >
            {{ featherStatusText }}
          </span>
        </div>

        <div class="refine-params-row">
          <label class="refine-mini-field" :title="t('aiConfig.featherWidthTitle')">
            <span>{{ t("aiConfig.featherWidth") }}</span>
            <input
              v-model="artworkState.featherEditor.form.width"
              type="number"
              min="0.5"
              max="32"
              step="0.5"
              placeholder="2"
            >
          </label>
          <label class="refine-mini-field" :title="t('aiConfig.featherThresholdTitle')">
            <span>{{ t("aiConfig.featherThreshold") }}</span>
            <input
              v-model="artworkState.featherEditor.form.threshold"
              type="number"
              min="4"
              max="96"
              step="2"
              placeholder="24"
            >
          </label>
          <button
            class="button secondary compact"
            type="button"
            :disabled="artworkState.featherEditor.autoDetecting"
            :title="t('aiConfig.featherAutoDetectTitle')"
            @click="onAutoDetectFeather"
          >
            <Wand2 class="button-icon" :size="14" aria-hidden="true" />
            <span>
              {{
                artworkState.featherEditor.autoDetecting
                  ? t("aiConfig.featherAutoDetecting")
                  : t("aiConfig.featherAutoDetect")
              }}
            </span>
          </button>
          <button
            class="button secondary compact"
            type="button"
            :disabled="artworkState.featherEditor.batchDetecting"
            :title="t('aiConfig.featherBatchTitle')"
            @click="onBatchAutoDetectFeathers"
          >
            <Layers class="button-icon" :size="14" aria-hidden="true" />
            <span>
              {{
                artworkState.featherEditor.batchDetecting
                  ? t("aiConfig.featherBatchRunning")
                  : t("aiConfig.featherBatch")
              }}
            </span>
          </button>
          <button class="button compact" type="button" @click="onSubmitFeather">
            <Save class="button-icon" :size="14" aria-hidden="true" />
            <span>{{ t("common.save") }}</span>
          </button>
          <button
            class="button secondary compact"
            type="button"
            :disabled="!activeFeather"
            :title="t('aiConfig.featherClearTitle')"
            @click="onClearFeather"
          >
            <X class="button-icon" :size="14" aria-hidden="true" />
            <span>{{ t("common.clear") }}</span>
          </button>
        </div>

        <div class="refine-contour-row">
          <button
            class="button secondary compact"
            :class="{ 'is-editing-feather': artworkState.featherEditor.editing }"
            type="button"
            :title="t('aiConfig.featherEditTitle')"
            @click="onToggleFeatherEdit"
          >
            <Pencil class="button-icon" :size="14" aria-hidden="true" />
            <span>
              {{
                artworkState.featherEditor.editing
                  ? t("aiConfig.featherEditDone")
                  : t("aiConfig.featherEdit")
              }}
            </span>
          </button>
          <div
            class="refine-contour-mode-group"
            role="group"
            :aria-label="t('aiConfig.featherModeAria')"
          >
            <button
              class="button compact"
              :class="{
                active: artworkState.featherEditor.mode === 'include',
                secondary: artworkState.featherEditor.mode !== 'include',
              }"
              type="button"
              :title="t('aiConfig.featherIncludeTitle')"
              @click="artworkState.featherEditor.mode = 'include'"
            >
              {{ t("aiConfig.featherInclude") }}
            </button>
            <button
              class="button compact"
              :class="{
                active: artworkState.featherEditor.mode === 'exclude',
                secondary: artworkState.featherEditor.mode !== 'exclude',
              }"
              type="button"
              :title="t('aiConfig.featherExcludeTitle')"
              @click="artworkState.featherEditor.mode = 'exclude'"
            >
              {{ t("aiConfig.featherExclude") }}
            </button>
          </div>
          <label
            class="refine-check-field"
            :title="t('aiConfig.featherVisibleTitle')"
          >
            <input
              v-model="artworkState.featherEditor.visible"
              type="checkbox"
              @change="renderRefineContourOverlay"
            >
            <span>{{ t("common.show") }}</span>
          </label>
          <button
            class="button secondary compact"
            type="button"
            :disabled="artworkState.featherEditor.draftPoints.length < 3"
            :title="t('aiConfig.contourFinishTitle')"
            @click="finishFeatherDraftContour"
          >
            <Check class="button-icon" :size="14" aria-hidden="true" />
            <span>{{ t("aiConfig.contourFinish") }}</span>
          </button>
          <button
            class="button secondary compact"
            type="button"
            :disabled="artworkState.featherEditor.draftPoints.length === 0"
            :title="t('aiConfig.contourUndoTitle')"
            @click="onUndoFeatherPoint"
          >
            <Undo2 class="button-icon" :size="14" aria-hidden="true" />
            <span>{{ t("aiConfig.contourUndo") }}</span>
          </button>
          <button
            class="button secondary compact"
            type="button"
            :disabled="
              artworkState.featherEditor.selectedIndex < 0
              || artworkState.featherEditor.selectedIndex >= artworkState.featherEditor.contours.length
            "
            :title="t('aiConfig.contourDeleteTitle')"
            @click="onDeleteSelectedFeatherContour"
          >
            <Trash2 class="button-icon" :size="14" aria-hidden="true" />
            <span>{{ t("aiConfig.contourDelete") }}</span>
          </button>
          <button
            class="button secondary compact"
            type="button"
            :disabled="
              artworkState.featherEditor.contours.length === 0
              && artworkState.featherEditor.draftPoints.length === 0
            "
            :title="t('aiConfig.contourClearTitle')"
            @click="onClearFeatherContours"
          >
            <Eraser class="button-icon" :size="14" aria-hidden="true" />
            <span>{{ t("common.clear") }}</span>
          </button>
          <span class="refine-contour-summary">{{ featherContourSummaryText }}</span>
        </div>

        <div
          v-if="isMultiFrame && frameFeatherEntries.length > 0"
          class="frame-seed-chips"
        >
          <span
            v-for="[fNum, cfg] in frameFeatherEntries"
            :key="fNum"
            class="frame-seed-chip is-feather"
            :class="{ active: fNum === frameNumber }"
            :title="
              t('aiConfig.frameFeatherChipTitle', {
                frame: fNum,
                width: cfg.width,
                count: cfg.contours.length,
              })
            "
            @click="jumpToFrame(fNum)"
          >
            <span>
              {{ t("aiConfig.frameFeatherChipLabel", { frame: fNum, width: cfg.width }) }}
            </span>
            <button
              type="button"
              class="frame-seed-chip-remove"
              :title="t('aiConfig.frameFeatherChipRemoveTitle', { frame: fNum })"
              @click.stop="removeFrameFeather(fNum)"
            >
              ×
            </button>
          </span>
        </div>
      </div>
    </div>
  </div>
</template>
