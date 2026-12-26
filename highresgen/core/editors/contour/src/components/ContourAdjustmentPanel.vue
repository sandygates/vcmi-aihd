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
    <div class="field contour-algo-field">
      <span class="field-label">{{ t("contourAlgoHeading") }}</span>
      <label class="ai-magnetic-toggle" :title="t('ctrlWheelAlgoTitle')">
        <input id="ctrlWheelAlgoToggle" type="checkbox" checked>
        <span>{{ t("ctrlWheelAlgo") }}</span>
      </label>
      <div id="contourAlgoList" class="contour-algo-list" role="group" :aria-label="t('contourAlgoHeading')">
        <div class="contour-algo-item" data-algo-row="ridge" draggable="true">
          <span class="contour-algo-handle" aria-hidden="true" :title="t('algoDragTitle')">⋮⋮</span>
          <input id="algoEnableRidge" type="checkbox" data-algo-enable="ridge" checked>
          <button type="button" class="contour-algo-select" data-algo-select="ridge">{{ t("algoRidge") }}</button>
          <span class="contour-algo-order-actions">
            <button type="button" class="contour-algo-move" data-algo-move="ridge:-1" :title="t('algoMoveUp')" :aria-label="t('algoMoveUp')">↑</button>
            <button type="button" class="contour-algo-move" data-algo-move="ridge:1" :title="t('algoMoveDown')" :aria-label="t('algoMoveDown')">↓</button>
          </span>
        </div>
        <div class="contour-algo-item" data-algo-row="livewire" draggable="true">
          <span class="contour-algo-handle" aria-hidden="true" :title="t('algoDragTitle')">⋮⋮</span>
          <input id="algoEnableLivewire" type="checkbox" data-algo-enable="livewire" checked>
          <button type="button" class="contour-algo-select" data-algo-select="livewire">{{ t("algoLivewire") }}</button>
          <span class="contour-algo-order-actions">
            <button type="button" class="contour-algo-move" data-algo-move="livewire:-1" :title="t('algoMoveUp')" :aria-label="t('algoMoveUp')">↑</button>
            <button type="button" class="contour-algo-move" data-algo-move="livewire:1" :title="t('algoMoveDown')" :aria-label="t('algoMoveDown')">↓</button>
          </span>
        </div>
        <div class="contour-algo-item" data-algo-row="magicwand" draggable="true">
          <span class="contour-algo-handle" aria-hidden="true" :title="t('algoDragTitle')">⋮⋮</span>
          <input id="algoEnableMagicwand" type="checkbox" data-algo-enable="magicwand" checked>
          <button type="button" class="contour-algo-select" data-algo-select="magicwand">{{ t("algoMagicwand") }}</button>
          <span class="contour-algo-order-actions">
            <button type="button" class="contour-algo-move" data-algo-move="magicwand:-1" :title="t('algoMoveUp')" :aria-label="t('algoMoveUp')">↑</button>
            <button type="button" class="contour-algo-move" data-algo-move="magicwand:1" :title="t('algoMoveDown')" :aria-label="t('algoMoveDown')">↓</button>
          </span>
        </div>
        <div class="contour-algo-item" data-algo-row="superpixel" draggable="true">
          <span class="contour-algo-handle" aria-hidden="true" :title="t('algoDragTitle')">⋮⋮</span>
          <input id="algoEnableSuperpixel" type="checkbox" data-algo-enable="superpixel" checked>
          <button type="button" class="contour-algo-select" data-algo-select="superpixel">{{ t("algoSuperpixel") }}</button>
          <span class="contour-algo-order-actions">
            <button type="button" class="contour-algo-move" data-algo-move="superpixel:-1" :title="t('algoMoveUp')" :aria-label="t('algoMoveUp')">↑</button>
            <button type="button" class="contour-algo-move" data-algo-move="superpixel:1" :title="t('algoMoveDown')" :aria-label="t('algoMoveDown')">↓</button>
          </span>
        </div>
        <div class="contour-algo-item" data-algo-row="grabcut" draggable="true">
          <span class="contour-algo-handle" aria-hidden="true" :title="t('algoDragTitle')">⋮⋮</span>
          <input id="algoEnableGrabcut" type="checkbox" data-algo-enable="grabcut" checked>
          <button type="button" class="contour-algo-select" data-algo-select="grabcut">{{ t("algoGrabcut") }}</button>
          <span class="contour-algo-order-actions">
            <button type="button" class="contour-algo-move" data-algo-move="grabcut:-1" :title="t('algoMoveUp')" :aria-label="t('algoMoveUp')">↑</button>
            <button type="button" class="contour-algo-move" data-algo-move="grabcut:1" :title="t('algoMoveDown')" :aria-label="t('algoMoveDown')">↓</button>
          </span>
        </div>
      </div>
      <div class="contour-algo-tolerance">
        <span class="field-label" :title="t('guideNearRadiusTitle')">{{ t("guideNearRadius") }}</span>
        <div class="range-row">
          <input id="guideNearRadius" type="range" min="2" max="36" step="1" value="8">
          <span id="guideNearRadiusValue" class="readout">8 px</span>
        </div>
      </div>
      <div class="contour-algo-tolerance">
        <span class="field-label" :title="t('guideLocalRadiusTitle')">{{ t("guideLocalRadius") }}</span>
        <div class="range-row">
          <input id="guideLocalRadius" type="range" min="16" max="260" step="4" value="48">
          <span id="guideLocalRadiusValue" class="readout">48 px</span>
        </div>
      </div>
      <div class="contour-algo-tolerance">
        <span class="field-label">{{ t("magicWandTolerance") }}</span>
        <div class="range-row">
          <input id="magicWandTolerance" type="range" min="6" max="60" step="1" value="22">
          <span id="magicWandToleranceValue" class="readout">ΔE 22</span>
        </div>
      </div>
    </div>
  </section>
</template>
