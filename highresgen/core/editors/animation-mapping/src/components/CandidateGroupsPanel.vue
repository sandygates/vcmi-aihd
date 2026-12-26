<script setup>
import { computed } from "vue";
import { ArrowRightToLine, GripVertical } from "@lucide/vue";
import { t } from "../lib/i18n.js";
import {
  computeCandidateGroupDisplayScale,
  spriteImageStyle,
} from "../lib/spriteCrop.js";

const props = defineProps({
  creature: { type: Object, default: null },
  groups: { type: Array, default: () => [] },
  pinnedGroupId: { type: Number, default: null },
  usedKeys: { type: Object, default: () => new Set() },
  highlightedKeys: { type: Object, default: null },
  pickedCandidate: { type: Object, default: null },
  draggingKey: { type: String, default: "" },
  groupTick: { type: Number, default: 0 },
  boxWidth: { type: Number, default: 112 },
  boxHeight: { type: Number, default: 86 },
});

const emit = defineEmits([
  "toggle-pin",
  "apply-group",
  "candidate-click",
  "candidate-pointerdown",
]);

const totalCandidates = computed(() =>
  props.groups.reduce((sum, g) => sum + (g.frames?.length || 0), 0)
);

const candidateCountText = computed(() =>
  props.creature ? t("candidateCount", { count: totalCandidates.value }) : ""
);

function formatRatio(value) {
  return value.toFixed(2).replace(/\.00$/, "").replace(/(\.\d)0$/, "$1");
}

const targetRatioBadge = computed(() => {
  const creature = props.creature;
  if (!creature || !props.groups.length) return null;
  let tgtW = 0;
  let tgtH = 0;
  for (const frame of creature.mapFrames || []) {
    tgtW = Math.max(tgtW, Number(frame.width) || 0);
    tgtH = Math.max(tgtH, Number(frame.height) || 0);
  }
  if (tgtW <= 0 || tgtH <= 0) return null;

  const groupMetrics = [];
  for (const group of props.groups) {
    let gw = 0;
    let gh = 0;
    for (const frame of group.frames || []) {
      gw = Math.max(gw, Number(frame.width) || 0);
      gh = Math.max(gh, Number(frame.height) || 0);
    }
    if (gw <= 0 || gh <= 0) continue;
    const ratio = Math.sqrt((gw * gh) / (tgtW * tgtH));
    groupMetrics.push({ gw, gh, ratio });
  }
  if (!groupMetrics.length) return null;

  groupMetrics.sort((a, b) => a.ratio - b.ratio);
  const median = groupMetrics[Math.floor(groupMetrics.length / 2)];
  const ratioText = formatRatio(median.ratio);
  const wRatio = formatRatio(median.gw / tgtW);
  const hRatio = formatRatio(median.gh / tgtH);
  return {
    label: t("targetScaleBadge", { ratio: ratioText }),
    cls: median.ratio < 1 ? "warn" : median.ratio >= 1.5 ? "good" : "",
    title: t("targetScaleTitle", {
      srcW: Math.round(median.gw),
      srcH: Math.round(median.gh),
      tgtW: Math.round(tgtW),
      tgtH: Math.round(tgtH),
      ratio: ratioText,
      wRatio,
      hRatio,
    }),
  };
});

function groupScale(group) {
  return computeCandidateGroupDisplayScale(group, props.boxWidth, props.boxHeight);
}

function groupAnimFrame(group) {
  if (!group.frames?.length) return null;
  return group.frames[props.groupTick % group.frames.length] || null;
}
</script>

<template>
  <section class="review-section candidate-section">
    <div class="section-heading">
      <div class="section-heading-main">
        <h2>{{ t("candidateSectionHeading") }}</h2>
        <span
          v-if="targetRatioBadge"
          class="badge"
          :class="targetRatioBadge.cls"
          :title="targetRatioBadge.title"
        >
          {{ targetRatioBadge.label }}
        </span>
      </div>
      <span id="candidate-count" class="section-meta">{{ candidateCountText }}</span>
    </div>

    <div id="candidate-groups">
      <section
        v-for="group in groups"
        :key="group.group"
        class="candidate-group"
        :class="[`group-${group.group}`, { 'is-pinned': pinnedGroupId === group.group }]"
      >
        <div class="candidate-group-header">
          <button
            type="button"
            class="candidate-group-title"
            :aria-label="
              pinnedGroupId === group.group
                ? t('unpinGroup', { group: group.group })
                : t('pinGroup', { group: group.group })
            "
            @click="emit('toggle-pin', group.group)"
          >
            <span class="group-swatch" />
            <h3>group {{ group.group }} · {{ group.name }}</h3>
          </button>

          <button
            v-if="creature && !creature.singleFrame"
            type="button"
            class="candidate-group-to-mapping"
            :title="t('applyGroupTitle', { group: group.group })"
            :aria-label="t('applyGroupTitle', { group: group.group })"
            @click="emit('apply-group', group)"
          >
            <ArrowRightToLine :size="14" aria-hidden="true" />
            <span>{{ t("applyGroupLabel") }}</span>
          </button>
        </div>

        <div class="candidate-group-body">
          <article class="candidate-card group-animation-column">
            <div class="candidate-image group-animation-frame">
              <template v-if="groupAnimFrame(group)">
                <img
                  v-if="groupAnimFrame(group).asset"
                  :src="groupAnimFrame(group).asset"
                  :alt="`group ${group.group} #${groupAnimFrame(group).frame}`"
                  :class="{ 'sprite-mirrored': creature?.horizontalFlip }"
                  :style="spriteImageStyle(groupAnimFrame(group), groupScale(group))"
                  draggable="false"
                >
                <span
                  v-else
                  class="sprite-placeholder"
                  :class="{ 'sprite-mirrored': creature?.horizontalFlip }"
                >
                  #{{ groupAnimFrame(group).frame }}
                </span>
              </template>
              <span v-else>{{ t("noAnimFrames") }}</span>
            </div>
            <span class="candidate-footer group-animation-spacer" aria-hidden="true" />
          </article>

          <div class="candidate-grid">
            <button
              v-for="frame in group.frames"
              :key="`${group.group}:${frame.frame}`"
              type="button"
              class="candidate-card"
              :class="{
                'is-used': usedKeys.has(`${group.group}:${frame.frame}`),
                'is-picked':
                  pickedCandidate
                  && pickedCandidate.group === group.group
                  && pickedCandidate.frame === frame.frame,
                'is-mapping-peer':
                  highlightedKeys
                  && highlightedKeys.has(`${group.group}:${frame.frame}`),
                'is-dragging': draggingKey === `${group.group}:${frame.frame}`,
              }"
              :data-candidate="`${group.group}:${frame.frame}`"
              @click="emit('candidate-click', { group: group.group, frame: frame.frame })"
              @pointerdown="
                emit('candidate-pointerdown', {
                  event: $event,
                  candidate: { group: group.group, frame: frame.frame },
                })
              "
            >
              <span class="candidate-image">
                <img
                  v-if="frame.asset"
                  :src="frame.asset"
                  :alt="`group ${group.group} #${frame.frame}`"
                  :class="{ 'sprite-mirrored': creature?.horizontalFlip }"
                  :style="spriteImageStyle(frame, groupScale(group))"
                  loading="lazy"
                  draggable="false"
                >
                <span
                  v-else
                  class="sprite-placeholder"
                  :class="{ 'sprite-mirrored': creature?.horizontalFlip }"
                >
                  #{{ frame.frame }}
                </span>
              </span>
              <span class="candidate-footer">
                <span class="candidate-footer-meta">
                  <strong>#{{ frame.frame }}</strong>
                </span>
                <GripVertical :size="15" aria-hidden="true" />
              </span>
            </button>
          </div>
        </div>
      </section>
    </div>
  </section>
</template>
