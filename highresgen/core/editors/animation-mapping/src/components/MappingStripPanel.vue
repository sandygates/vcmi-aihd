<script setup>
import { computed, ref } from "vue";
import { ArrowDown, Pause, Play } from "@lucide/vue";
import { t } from "../lib/i18n.js";
import { spriteImageStyle } from "../lib/spriteCrop.js";

const props = defineProps({
  creature: { type: Object, default: null },
  overrides: { type: Object, default: () => ({}) },
  lookup: { type: Object, default: () => new Map() },
  mapScale: { type: Number, default: 1 },
  combatScale: { type: Number, default: 1 },
  animFrames: { type: Array, default: () => [] },
  animFrameIndex: { type: Number, default: 0 },
  animPlaying: { type: Boolean, default: false },
  pointerHoverSlotKey: { type: String, default: "" },
});

const emit = defineEmits([
  "toggle-animation",
  "apply-mapping",
  "slot-click",
  "slot-hover",
  "strip-scroll",
]);

const stripRef = ref(null);
const dragOverKey = ref("");

function mapFrameKey(mapFrame) {
  return String(mapFrame.key ?? mapFrame.mapFrame);
}

function effectiveMapping(mapFrame) {
  const key = mapFrameKey(mapFrame);
  if (Object.prototype.hasOwnProperty.call(props.overrides, key)) {
    return props.overrides[key];
  }
  return mapFrame.current;
}

function isModified(mapFrame) {
  return Object.prototype.hasOwnProperty.call(
    props.overrides,
    mapFrameKey(mapFrame)
  );
}

function mappedSource(mapFrame) {
  const m = effectiveMapping(mapFrame);
  if (!m) return null;
  return props.lookup.get(`${m.group}:${m.frame}`) || null;
}

const currentAnimMapFrame = computed(() => {
  if (!props.animFrames.length) return null;
  const idx = Math.min(props.animFrameIndex, props.animFrames.length - 1);
  return props.animFrames[idx] || null;
});

const currentAnimSource = computed(() => {
  if (!currentAnimMapFrame.value) return null;
  return mappedSource(currentAnimMapFrame.value);
});

const mappingCountText = computed(() => {
  if (!props.creature) return "";
  return props.creature.singleFrame
    ? t("singleFrameCount")
    : t("dedupFrameCount", { count: props.creature.mapFrames.length });
});

function parseCandidateData(value) {
  try {
    const parsed = JSON.parse(value);
    return Number.isInteger(parsed.group) && Number.isInteger(parsed.frame)
      ? parsed
      : null;
  } catch {
    return null;
  }
}

function onDragLeave(mapFrame) {
  if (dragOverKey.value === mapFrameKey(mapFrame)) {
    dragOverKey.value = "";
  }
}

function onDrop(event, mapFrame) {
  dragOverKey.value = "";
  const candidate = parseCandidateData(event.dataTransfer.getData("text/plain"));
  if (candidate) {
    emit("apply-mapping", { mapFrame, candidate });
  }
}

function onSlotHover(mapFrame, enter) {
  if (!enter) {
    emit("slot-hover", null);
    return;
  }
  const m = effectiveMapping(mapFrame);
  if (!m) {
    emit("slot-hover", null);
    return;
  }
  const candidateKey = `${m.group}:${m.frame}`;
  const relatedKeys = new Set([candidateKey]);
  const src = props.lookup.get(candidateKey);
  for (const dup of src?.duplicates || []) {
    relatedKeys.add(`${dup.group}:${dup.frame}`);
  }
  emit("slot-hover", relatedKeys);
}

function patternSimilarityBadge(mapFrame) {
  const m = effectiveMapping(mapFrame);
  if (
    !mapFrame.pattern
    || !m
    || m.group !== mapFrame.pattern.group
    || m.frame !== mapFrame.pattern.frame
  ) {
    return null;
  }
  const sim = Math.round(mapFrame.pattern.similarity * 100);
  return {
    text: `${sim}%`,
    cls: sim >= 75 ? "good" : sim < 45 ? "warn" : "",
  };
}

defineExpose({
  getStripEl: () => stripRef.value,
});
</script>

<template>
  <section class="review-section">
    <div class="section-heading">
      <h2>{{ t("mappingSectionHeading") }}</h2>
      <span id="mapping-count" class="section-meta">{{ mappingCountText }}</span>
    </div>

    <div
      id="mapping-strip"
      ref="stripRef"
      class="mapping-strip"
      @scroll.passive="emit('strip-scroll')"
    >
      <article
        v-if="creature && !creature.singleFrame"
        class="mapping-column animation-column"
      >
        <div class="frame-heading">
          <strong>{{ t("animationHeading") }}</strong>
          <span class="badge">{{ t("framesCount", { count: animFrames.length }) }}</span>
        </div>

        <div class="frame-card" :aria-label="t('lowResAnimAria')">
          <template v-if="currentAnimMapFrame">
            <img
              v-if="currentAnimMapFrame.mapAsset"
              :src="currentAnimMapFrame.mapAsset"
              :alt="t('lowResAnimAria')"
              :style="spriteImageStyle(currentAnimMapFrame, mapScale)"
              draggable="false"
            >
            <span v-else class="sprite-placeholder">
              #{{ currentAnimMapFrame.mapFrame }}
            </span>
          </template>
          <span v-else class="unmapped">{{ t("noAnimFrames") }}</span>
        </div>

        <div class="mapping-arrow">
          <ArrowDown :size="15" aria-hidden="true" />
        </div>

        <div class="drop-slot" :aria-label="t('highResAnimAria')">
          <template v-if="currentAnimSource">
            <img
              v-if="currentAnimSource.asset"
              :src="currentAnimSource.asset"
              :alt="t('highResAnimAria')"
              :class="{ 'sprite-mirrored': creature.horizontalFlip }"
              :style="spriteImageStyle(currentAnimSource, combatScale)"
              draggable="false"
            >
            <span
              v-else
              class="sprite-placeholder"
              :class="{ 'sprite-mirrored': creature.horizontalFlip }"
            >
              #{{ currentAnimSource.frame }}
            </span>
          </template>
          <span v-else class="unmapped">{{ t("unmapped") }}</span>
        </div>

        <div class="mapping-label">
          <span class="source-id">{{ t("syncPreview") }}</span>
          <span class="animation-position">
            {{ animFrames.length ? `${animFrameIndex + 1} / ${animFrames.length}` : "0 / 0" }}
          </span>
        </div>

        <div class="animation-play-controls">
          <button
            type="button"
            class="button button-primary animation-play-button"
            :disabled="animFrames.length < 2"
            :aria-label="animPlaying ? t('pauseAria') : t('playAria')"
            @click="emit('toggle-animation')"
          >
            <Pause v-if="animPlaying" :size="16" aria-hidden="true" />
            <Play v-else :size="16" aria-hidden="true" />
            <span>{{ animPlaying ? t("pause") : t("play") }}</span>
          </button>
        </div>
      </article>

      <article
        v-for="mapFrame in creature?.mapFrames || []"
        :key="mapFrameKey(mapFrame)"
        class="mapping-column"
      >
        <div class="frame-heading">
          <strong>{{ t("mapFrameTitle", { frame: mapFrame.mapFrame }) }}</strong>
          <span class="badge">
            {{ mapFrame.isIdle ? "idle" : `×${mapFrame.mapFrames.length}` }}
          </span>
        </div>

        <div class="frame-card">
          <img
            v-if="mapFrame.mapAsset"
            :src="mapFrame.mapAsset"
            :alt="t('mapFrameTitle', { frame: mapFrame.mapFrame })"
            :style="spriteImageStyle(mapFrame, mapScale)"
            loading="lazy"
            draggable="false"
          >
          <span v-else class="sprite-placeholder">#{{ mapFrame.mapFrame }}</span>
        </div>

        <div class="mapping-arrow">
          <ArrowDown :size="15" aria-hidden="true" />
        </div>

        <button
          type="button"
          class="drop-slot"
          :class="{
            'is-modified': isModified(mapFrame),
            'is-empty': !effectiveMapping(mapFrame),
            'is-over':
              dragOverKey === mapFrameKey(mapFrame)
              || pointerHoverSlotKey === mapFrameKey(mapFrame),
          }"
          :data-map-frame="mapFrameKey(mapFrame)"
          @dragover.prevent="dragOverKey = mapFrameKey(mapFrame)"
          @dragleave="onDragLeave(mapFrame)"
          @drop.prevent="onDrop($event, mapFrame)"
          @click="emit('slot-click', mapFrame)"
          @mouseenter="onSlotHover(mapFrame, true)"
          @mouseleave="onSlotHover(mapFrame, false)"
          @focus="onSlotHover(mapFrame, true)"
          @blur="onSlotHover(mapFrame, false)"
        >
          <template v-if="effectiveMapping(mapFrame)">
            <template v-if="mappedSource(mapFrame)">
              <img
                v-if="mappedSource(mapFrame).asset"
                :src="mappedSource(mapFrame).asset"
                :alt="`g${effectiveMapping(mapFrame).group} #${effectiveMapping(mapFrame).frame}`"
                :class="{ 'sprite-mirrored': creature.horizontalFlip }"
                :style="spriteImageStyle(mappedSource(mapFrame), combatScale)"
                loading="lazy"
                draggable="false"
              >
              <span
                v-else
                class="sprite-placeholder"
                :class="{ 'sprite-mirrored': creature.horizontalFlip }"
              >
                #{{ mappedSource(mapFrame).frame }}
              </span>
            </template>
          </template>
          <template v-else>{{ t("unmappedSlot") }}</template>
        </button>

        <div class="mapping-label">
          <span class="source-id">
            {{
              effectiveMapping(mapFrame)
                ? `g${effectiveMapping(mapFrame).group} · #${effectiveMapping(mapFrame).frame}`
                : t("unmapped")
            }}
          </span>
          <span
            v-if="patternSimilarityBadge(mapFrame)"
            class="badge"
            :class="patternSimilarityBadge(mapFrame).cls"
          >
            {{ patternSimilarityBadge(mapFrame).text }}
          </span>
          <span v-if="isModified(mapFrame)" class="badge warn">
            {{ t("modifiedBadge") }}
          </span>
        </div>
      </article>
    </div>
  </section>
</template>
