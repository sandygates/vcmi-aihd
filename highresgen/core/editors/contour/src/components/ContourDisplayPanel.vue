<script setup>
import { t } from "../lib/i18n.js";
</script>

<template>
  <section class="panel display-panel toolbar-strip" :aria-label="t('displayHeading')">
    <div class="view-tabs" role="group" :aria-label="t('previewModeAria')">
      <button
        id="viewOriginalButton"
        class="is-active"
        type="button"
        aria-pressed="true"
      >
        {{ t("viewComposite") }}
      </button>
      <button id="viewCutoutButton" type="button" aria-pressed="false">
        {{ t("viewCutout") }}
      </button>
      <button id="viewMaskButton" type="button" aria-pressed="false">
        {{ t("viewMask") }}
      </button>
    </div>

    <div class="field toolbar-field zoom-field">
      <label
        class="zoom-slider-label"
        :title="t('canvasZoomTitle')"
      >
        <span class="field-label">{{ t("canvasZoom") }}</span>
        <input
          id="canvasZoomSlider"
          type="range"
          min="25"
          max="1000"
          step="5"
          value="100"
          :aria-label="t('canvasZoom')"
        >
        <output
          id="zoomValueReadout"
          class="zoom-readout"
          :title="t('zoomResetTitle')"
        >
          100%
        </output>
      </label>
      <button
        id="zoomFitButton"
        class="zoom-fit-button is-active"
        type="button"
        aria-pressed="true"
        :title="t('zoomFitTitle')"
      >
        {{ t("zoomFit") }}
      </button>
    </div>

    <div class="field toolbar-field">
      <span class="field-label">{{ t("renderingLabel") }}</span>
      <div
        class="rendering-group"
        role="group"
        :aria-label="t('renderingAria')"
      >
        <button
          id="renderPixelatedButton"
          class="is-active"
          data-rendering="pixelated"
          type="button"
          aria-pressed="true"
          :title="t('renderingPixelatedTitle')"
        >
          {{ t("renderingPixelated") }}
        </button>
        <button
          id="renderSmoothButton"
          data-rendering="smooth"
          type="button"
          aria-pressed="false"
          :title="t('renderingSmoothTitle')"
        >
          {{ t("renderingSmooth") }}
        </button>
      </div>
    </div>

    <div class="field toolbar-field">
      <span class="field-label">{{ t("endpointsLabel") }}</span>
      <div
        class="endpoints-group"
        role="group"
        :aria-label="t('endpointsAria')"
      >
        <button
          id="showEndpointsButton"
          class="is-active"
          data-show-endpoints="true"
          type="button"
          aria-pressed="true"
          :title="t('showEndpointsTitle')"
        >
          {{ t("endpointsShow") }}
        </button>
        <button
          id="hideEndpointsButton"
          data-show-endpoints="false"
          type="button"
          aria-pressed="false"
          :title="t('hideEndpointsTitle')"
        >
          {{ t("endpointsHide") }}
        </button>
      </div>
    </div>
  </section>
</template>
