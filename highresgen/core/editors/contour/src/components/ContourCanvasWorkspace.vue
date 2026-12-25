<script setup>
import { t } from "../lib/i18n.js";
import ContourEditPanel from "./ContourEditPanel.vue";
import ContourDisplayPanel from "./ContourDisplayPanel.vue";
</script>

<template>
  <section id="workspace" class="workspace loading">
    <header class="workspace-header">
      <div class="workspace-header-title">
        <h2>{{ t("workspaceHeading") }}</h2>
        <span
          id="saveStateBadge"
          class="save-state-badge"
          role="status"
          aria-live="polite"
        />
      </div>
    </header>

    <div class="workspace-toolbar">
      <ContourEditPanel />
      <ContourDisplayPanel />
    </div>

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
      <div class="footer-meta-row">
        <span id="frameSummary">{{ t("frameSummaryDefault") }}</span>
        <span id="contourSummary">{{ t("contourSummaryDefault") }}</span>
        <span id="status" class="status" role="status" aria-live="polite" />
        <span id="autoCutoutStatus" class="auto-cutout-status" role="status" />
        <span id="aiImageStatus" class="ai-source-status" role="status" />
        <span id="samPointHint" class="sam-point-hint">
          {{ t("samPointHintDefault") }}
        </span>
        <span id="samPointStatus" class="sam-point-status" role="status" />
      </div>
      <div class="contour-legend" aria-hidden="true">
        <span><i class="legend-guide" />{{ t("legendGuide") }}</span>
        <span><i class="legend-open" />{{ t("legendOpen") }}</span>
        <span><i class="legend-closed" />{{ t("legendClosed") }}</span>
        <span><i class="legend-node pending" />{{ t("legendPendingNode") }}</span>
        <span><i class="legend-node connected" />{{ t("legendConnectedNode") }}</span>
      </div>
    </div>
  </section>
</template>
