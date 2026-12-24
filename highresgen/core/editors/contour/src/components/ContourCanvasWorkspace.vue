<script setup>
import { t } from "../lib/i18n.js";
</script>

<template>
  <section id="workspace" class="workspace loading">
    <div class="canvas-layout">
      <div id="viewport" class="viewport">
        <h2 class="preview-title">{{ t("canvasHeading") }}</h2>
        <div class="canvas-viewport">
          <div id="canvasStage" class="canvas-stage">
            <canvas id="imageCanvas" width="232" height="256" />
            <canvas id="overlayCanvas" width="234" height="258" />
          </div>
        </div>
      </div>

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
