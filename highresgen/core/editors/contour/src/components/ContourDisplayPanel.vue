<script setup>
import { t } from "../lib/i18n.js";
</script>

<template>
  <section class="panel display-panel toolbar-strip">
    <h2>{{ t("displayHeading") }}</h2>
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

    <div class="field toolbar-field">
      <span class="field-label">{{ t("canvasZoom") }}</span>
      <div class="zoom-group" role="group" :aria-label="t('canvasZoom')">
        <button data-zoom="1" type="button" aria-pressed="false">1×</button>
        <button class="is-active" data-zoom="2" type="button" aria-pressed="true">2×</button>
        <button data-zoom="3" type="button" aria-pressed="false">3×</button>
        <button data-zoom="4" type="button" aria-pressed="false">4×</button>
      </div>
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
  </section>
</template>
