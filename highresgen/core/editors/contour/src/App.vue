<script setup>
import { t } from "./lib/i18n.js";
import ContourEditPanel from "./components/ContourEditPanel.vue";
import ContourDisplayPanel from "./components/ContourDisplayPanel.vue";
import ContourAdjustmentPanel from "./components/ContourAdjustmentPanel.vue";
import ContourCanvasWorkspace from "./components/ContourCanvasWorkspace.vue";
</script>

<template>
  <main>
    <section class="workbench">
      <aside class="sidebar">
        <mapping-panel
          class="mapping-browser"
          show-filters="false"
          show-actions="false"
        />
        <ContourEditPanel />
        <ContourDisplayPanel />
        <ContourAdjustmentPanel />
      </aside>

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
