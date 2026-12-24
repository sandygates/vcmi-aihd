<script setup>
import { computed } from "vue";
import { t } from "../lib/i18n.js";

const props = defineProps({
  creature: { type: Object, default: null },
  statusMessage: { type: String, default: "" },
  isAlert: { type: Boolean, default: false },
});

const patternBadge = computed(() => {
  const ps = props.creature?.patternSummary;
  if (!ps) return null;
  const sim = Math.round(ps.meanSimilarity * 100);
  const delta = Math.round(ps.activeDelta * 100);
  const deltaLabel = delta > 0 ? `+${delta}%` : `${delta}%`;
  return {
    text: t("badgePattern", { sim, delta: deltaLabel }),
    cls: delta >= 2 ? "good" : delta <= -2 ? "warn" : "",
  };
});
</script>

<template>
  <section
    id="creature-summary"
    class="creature-summary"
    :role="isAlert ? 'alert' : undefined"
    aria-live="polite"
  >
    <template v-if="statusMessage">
      {{ statusMessage }}
    </template>
    <template v-else-if="!creature">
      {{ t("emptySummary") }}
    </template>
    <template v-else>
      <span class="summary-name">
        {{
          creature.singleFrame
            ? creature.name
            : `${String(creature.id).padStart(3, "0")} ${creature.name}`
        }}
      </span>
      <span class="badge">{{ creature.mapAnimation }}</span>
      <span class="badge">
        {{
          creature.singleFrame
            ? t("badgeGroups", {
              name: creature.combatAnimation,
              count: creature.candidateGroups.length,
            })
            : t("badgeCombatGroup", {
              name: creature.combatAnimation,
              group: creature.combatGroup,
            })
        }}
      </span>
      <span class="badge good">
        {{ creature.singleFrame ? t("badgeSingleHint") : t("badgeRuleHint") }}
      </span>
      <span class="badge">score {{ creature.score.toFixed(3) }}</span>
      <span v-if="patternBadge" class="badge" :class="patternBadge.cls">
        {{ patternBadge.text }}
      </span>
      <span v-if="creature.horizontalFlip" class="badge">{{ t("badgeFlip") }}</span>
      <span v-if="creature.configOnly" class="badge good">{{ t("badgeConfigOnly") }}</span>
      <span v-if="creature.status === 'ok'" class="badge good">{{ t("badgeCheckOk") }}</span>
      <span v-else-if="creature.status === 'caution'" class="badge warn">
        {{ t("badgeCheckCaution") }}
      </span>
    </template>
  </section>
</template>
