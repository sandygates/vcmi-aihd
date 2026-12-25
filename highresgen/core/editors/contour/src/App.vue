<script setup>
import { computed, onMounted, ref } from "vue";
import { t } from "./lib/i18n.js";
import ContourCanvasWorkspace from "./components/ContourCanvasWorkspace.vue";

const LAYOUT_STORAGE_KEY = "contour.paneLayout.v1";
const DEFAULT_SIDEBAR_WIDTH = 350;
const MIN_SIDEBAR_WIDTH = 220;
const MIN_MAIN_WIDTH = 420;

const workbenchRef = ref(null);
const sidebarRef = ref(null);
const sidebarWidth = ref(DEFAULT_SIDEBAR_WIDTH);
const draggingHandle = ref("");

let dragState = null;

function readSavedLayout() {
  try {
    const raw = localStorage.getItem(LAYOUT_STORAGE_KEY);
    if (!raw) return null;
    const parsed = JSON.parse(raw);
    return parsed && typeof parsed === "object" ? parsed : null;
  } catch {
    return null;
  }
}

function saveLayoutPatch(patch) {
  try {
    const existing = readSavedLayout() || {};
    localStorage.setItem(LAYOUT_STORAGE_KEY, JSON.stringify({ ...existing, ...patch }));
  } catch {
    // Ignore storage errors.
  }
}

const workbenchStyle = computed(() => ({
  "--sidebar-width": `${sidebarWidth.value}px`,
}));

function clampSidebarWidth(nextWidth) {
  const total = workbenchRef.value?.clientWidth || 1200;
  const maxSidebar = Math.max(MIN_SIDEBAR_WIDTH, total - MIN_MAIN_WIDTH - 8);
  return Math.min(maxSidebar, Math.max(MIN_SIDEBAR_WIDTH, Math.round(nextWidth)));
}

function startSidebarResize(event) {
  if (event.button !== 0) return;
  event.preventDefault();
  const startWidth = sidebarRef.value?.getBoundingClientRect().width || sidebarWidth.value;
  dragState = { kind: "sidebar", startX: event.clientX, startWidth };
  draggingHandle.value = "sidebar";
  event.currentTarget.setPointerCapture(event.pointerId);
}

function moveSidebarResize(event) {
  if (!dragState || dragState.kind !== "sidebar") return;
  sidebarWidth.value = clampSidebarWidth(dragState.startWidth + (event.clientX - dragState.startX));
}

function endSidebarResize(event) {
  if (!dragState || dragState.kind !== "sidebar") return;
  if (event.currentTarget.hasPointerCapture?.(event.pointerId)) {
    event.currentTarget.releasePointerCapture(event.pointerId);
  }
  dragState = null;
  draggingHandle.value = "";
  saveLayoutPatch({ sidebarWidth: sidebarWidth.value });
}

function resetSidebarWidth() {
  sidebarWidth.value = clampSidebarWidth(DEFAULT_SIDEBAR_WIDTH);
  saveLayoutPatch({ sidebarWidth: sidebarWidth.value });
}

function keySidebarResize(event) {
  if (event.key !== "ArrowLeft" && event.key !== "ArrowRight") return;
  event.preventDefault();
  sidebarWidth.value = clampSidebarWidth(
    sidebarWidth.value + (event.key === "ArrowRight" ? 24 : -24)
  );
  saveLayoutPatch({ sidebarWidth: sidebarWidth.value });
}

onMounted(() => {
  const saved = readSavedLayout();
  if (!saved) return;
  if (Number.isFinite(Number(saved.sidebarWidth)) && Number(saved.sidebarWidth) >= MIN_SIDEBAR_WIDTH) {
    sidebarWidth.value = Math.round(Number(saved.sidebarWidth));
  }
});
</script>

<template>
  <main>
    <section ref="workbenchRef" class="workbench" :style="workbenchStyle">
      <aside ref="sidebarRef" class="sidebar">
        <mapping-panel
          class="mapping-browser"
          :panel-title="t('listHeading')"
          show-filters="false"
          show-actions="false"
        />
      </aside>

      <div
        class="contour-resizer is-vertical workbench-resizer"
        :class="{ dragging: draggingHandle === 'sidebar' }"
        role="separator"
        aria-orientation="vertical"
        tabindex="0"
        :aria-label="t('resizeSidebarAria')"
        :title="t('resizeTitle')"
        @pointerdown="startSidebarResize"
        @pointermove="moveSidebarResize"
        @pointerup="endSidebarResize"
        @pointercancel="endSidebarResize"
        @dblclick="resetSidebarWidth"
        @keydown="keySidebarResize"
      />

      <ContourCanvasWorkspace />
    </section>

    <div hidden aria-hidden="true">
      <button id="previousButton" type="button">{{ t("prevFrame") }}</button>
      <input id="frameInput" type="number" min="0" max="150" step="1" value="8">
      <button id="nextButton" type="button">{{ t("nextFrame") }}</button>
      <div id="issueGrid" />
      <button id="drawModeButton" type="button" />
      <button id="dragModeButton" type="button" />
      <button id="deleteNodeButton" type="button" />
    </div>
  </main>
</template>
