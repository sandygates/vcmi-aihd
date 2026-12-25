<script setup>
import { computed, onMounted, ref } from "vue";
import { t } from "../lib/i18n.js";
import ContourEditPanel from "./ContourEditPanel.vue";
import ContourDisplayPanel from "./ContourDisplayPanel.vue";

const LAYOUT_STORAGE_KEY = "contour.paneLayout.v1";
const MIN_PANE_WIDTH = 160;

const layoutRef = ref(null);
const weights = ref([1, 1, 1]);
const draggingIndex = ref(-1);

let dragState = null;

const layoutStyle = computed(() => ({
  "--canvas-w1": `${weights.value[0]}fr`,
  "--canvas-w2": `${weights.value[1]}fr`,
  "--canvas-w3": `${weights.value[2]}fr`,
}));

function readSavedWeights() {
  try {
    const raw = localStorage.getItem(LAYOUT_STORAGE_KEY);
    if (!raw) return null;
    const parsed = JSON.parse(raw);
    const list = parsed?.canvasWeights;
    if (
      Array.isArray(list)
      && list.length === 3
      && list.every((n) => Number.isFinite(Number(n)) && Number(n) > 0)
    ) {
      return list.map((n) => Number(n));
    }
  } catch {
    // Ignore invalid storage.
  }
  return null;
}

function saveWeights() {
  try {
    const raw = localStorage.getItem(LAYOUT_STORAGE_KEY);
    const existing = raw ? JSON.parse(raw) : {};
    localStorage.setItem(
      LAYOUT_STORAGE_KEY,
      JSON.stringify({
        ...(existing && typeof existing === "object" ? existing : {}),
        canvasWeights: weights.value.map((n) => Number(n.toFixed(4))),
      })
    );
  } catch {
    // Ignore storage errors.
  }
}

function measurePanes() {
  const el = layoutRef.value;
  if (!el) return null;
  const panes = [
    el.querySelector("#viewport"),
    ...el.querySelectorAll(".reference-panel"),
  ].filter(Boolean);
  if (panes.length !== 3) return null;
  return panes.map((pane) => Math.max(MIN_PANE_WIDTH, pane.getBoundingClientRect().width));
}

function startResize(index, event) {
  if (event.button !== 0) return;
  const widths = measurePanes();
  if (!widths) return;
  event.preventDefault();
  dragState = { index, startX: event.clientX, startWidths: widths };
  draggingIndex.value = index;
  event.currentTarget.setPointerCapture(event.pointerId);
}

function moveResize(event) {
  if (!dragState) return;
  const { index, startX, startWidths } = dragState;
  const nextIndex = index + 1;
  const combined = startWidths[index] + startWidths[nextIndex];
  if (combined < MIN_PANE_WIDTH * 2) return;
  const delta = event.clientX - startX;
  const nextLeft = Math.min(
    combined - MIN_PANE_WIDTH,
    Math.max(MIN_PANE_WIDTH, startWidths[index] + delta)
  );
  const nextRight = combined - nextLeft;
  const updated = [...startWidths];
  updated[index] = nextLeft;
  updated[nextIndex] = nextRight;
  const avg = (updated[0] + updated[1] + updated[2]) / 3 || 1;
  weights.value = updated.map((w) => w / avg);
}

function endResize(event) {
  if (!dragState) return;
  if (event.currentTarget.hasPointerCapture?.(event.pointerId)) {
    event.currentTarget.releasePointerCapture(event.pointerId);
  }
  dragState = null;
  draggingIndex.value = -1;
  saveWeights();
}

function resetWeights() {
  weights.value = [1, 1, 1];
  saveWeights();
}

function keyResize(index, event) {
  if (event.key !== "ArrowLeft" && event.key !== "ArrowRight") return;
  const widths = measurePanes();
  if (!widths) return;
  event.preventDefault();
  const nextIndex = index + 1;
  const combined = widths[index] + widths[nextIndex];
  if (combined < MIN_PANE_WIDTH * 2) return;
  const delta = event.key === "ArrowRight" ? 24 : -24;
  const nextLeft = Math.min(
    combined - MIN_PANE_WIDTH,
    Math.max(MIN_PANE_WIDTH, widths[index] + delta)
  );
  const updated = [...widths];
  updated[index] = nextLeft;
  updated[nextIndex] = combined - nextLeft;
  const avg = (updated[0] + updated[1] + updated[2]) / 3 || 1;
  weights.value = updated.map((w) => w / avg);
  saveWeights();
}

onMounted(() => {
  const saved = readSavedWeights();
  if (saved) {
    weights.value = saved;
  }
});
</script>

<template>
  <section id="workspace" class="workspace loading">
    <div class="workspace-toolbar">
      <ContourEditPanel />
      <ContourDisplayPanel />
    </div>

    <div ref="layoutRef" class="canvas-layout" :style="layoutStyle">
      <div id="viewport" class="viewport">
        <h2 class="preview-title">{{ t("canvasHeading") }}</h2>
        <div class="canvas-viewport">
          <div id="canvasStage" class="canvas-stage">
            <canvas id="imageCanvas" width="232" height="256" />
            <canvas id="overlayCanvas" width="234" height="258" />
          </div>
        </div>
      </div>

      <div
        class="contour-resizer is-vertical canvas-resizer"
        :class="{ dragging: draggingIndex === 0 }"
        role="separator"
        aria-orientation="vertical"
        tabindex="0"
        :aria-label="t('resizeCanvasLeftAria')"
        :title="t('resizeTitle')"
        @pointerdown="startResize(0, $event)"
        @pointermove="moveResize"
        @pointerup="endResize"
        @pointercancel="endResize"
        @dblclick="resetWeights"
        @keydown="keyResize(0, $event)"
      />

      <aside class="reference-stack" :aria-label="t('referenceAria')">
        <section class="reference-panel" aria-labelledby="lowReferenceTitle">
          <h2 id="lowReferenceTitle">{{ t("lowRefTitle") }}</h2>
          <div class="reference-preview">
            <canvas id="lowCanvas" width="232" height="256" />
          </div>
          <label class="check-row">
            <input id="showLowOverlay" type="checkbox">
            {{ t("overlayOnMain") }}
          </label>
        </section>

        <div
          class="contour-resizer is-vertical canvas-resizer"
          :class="{ dragging: draggingIndex === 1 }"
          role="separator"
          aria-orientation="vertical"
          tabindex="0"
          :aria-label="t('resizeCanvasRightAria')"
          :title="t('resizeTitle')"
          @pointerdown="startResize(1, $event)"
          @pointermove="moveResize"
          @pointerup="endResize"
          @pointercancel="endResize"
          @dblclick="resetWeights"
          @keydown="keyResize(1, $event)"
        />

        <section class="reference-panel" aria-labelledby="factionBackgroundTitle">
          <h2 id="factionBackgroundTitle">{{ t("factionBgTitle") }}</h2>
          <div class="reference-preview">
            <canvas id="factionBackgroundCanvas" width="232" height="256" />
          </div>
          <label class="check-row">
            <input id="showFactionOverlay" type="checkbox">
            {{ t("overlayOnMain") }}
          </label>
        </section>
      </aside>
    </div>

    <div class="workspace-footer">
      <span id="frameSummary">{{ t("frameSummaryDefault") }}</span>
      <span id="contourSummary">{{ t("contourSummaryDefault") }}</span>
      <span id="status" class="status" role="status" aria-live="polite" />
    </div>
  </section>
</template>
