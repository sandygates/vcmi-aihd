<script setup>
import { t } from "../lib/i18n.js";
</script>

<template>
  <section class="panel adjustment-panel">
    <h2>{{ t("adjustHeading") }}</h2>
    <div class="field adjustment-eraser">
      <span class="field-label">{{ t("eraserSize") }}</span>
      <div class="range-row">
        <input id="eraserRadius" type="range" min="2" max="24" step="1" value="8">
        <span id="eraserRadiusValue" class="readout">8 px</span>
      </div>
    </div>
    <div class="field">
      <span class="field-label">{{ t("snapRadius") }}</span>
      <div class="range-row">
        <input id="snapRadius" type="range" min="2" max="24" step="1" value="7">
        <span id="snapRadiusValue" class="readout">7 px</span>
      </div>
    </div>
    <div class="field">
      <span class="field-label">{{ t("snapBias") }}</span>
      <div class="range-row">
        <input id="snapBias" type="range" min="0" max="20" step="1" value="4">
        <span id="snapBiasValue" class="readout">4</span>
      </div>
    </div>
    <div class="field ai-magnetic-field">
      <label class="ai-magnetic-toggle" :title="t('aiMagneticSnapTitle')">
        <input id="aiMagneticSnapToggle" type="checkbox">
        <span>{{ t("aiMagneticSnap") }}</span>
      </label>
      <div id="aiMagneticSnapStatus" class="ai-magnetic-status" role="status" />
    </div>
  </section>
</template>
