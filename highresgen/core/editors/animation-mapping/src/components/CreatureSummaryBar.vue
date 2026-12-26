<script setup>
import { t } from "../lib/i18n.js";

defineProps({
  creature: { type: Object, default: null },
  statusMessage: { type: String, default: "" },
  isAlert: { type: Boolean, default: false },
});
</script>

<template>
  <div
    id="creature-summary"
    class="creature-summary"
    :class="{ 'is-alert': isAlert }"
    :role="isAlert ? 'alert' : undefined"
    aria-live="polite"
  >
    <template v-if="statusMessage">
      <span class="summary-status">{{ statusMessage }}</span>
    </template>
    <template v-else-if="!creature">
      <span class="summary-muted">{{ t("emptySummary") }}</span>
    </template>
    <template v-else>
      <span class="summary-name" :title="creature.name">
        {{
          creature.singleFrame
            ? creature.name
            : `${String(creature.id).padStart(3, "0")} ${creature.name}`
        }}
      </span>
      <span class="badge">{{ creature.mapAnimation }} → {{ creature.combatAnimation }}</span>
      <span v-if="creature.horizontalFlip" class="badge">{{ t("badgeFlip") }}</span>
      <span v-if="creature.status === 'caution'" class="badge warn">
        {{ t("badgeCheckCaution") }}
      </span>
    </template>
  </div>
</template>
