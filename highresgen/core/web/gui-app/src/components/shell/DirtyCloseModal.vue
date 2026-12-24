<script setup>
import { t } from "../../lib/i18n.js";
import { resolveDirtyClose, shellTabsState } from "../../stores/shellTabsStore.js";
</script>

<template>
  <div v-if="shellTabsState.pendingClose" class="shell-modal-backdrop">
    <div
      class="shell-modal-card"
      role="dialog"
      aria-modal="true"
      aria-labelledby="dirty-close-title"
    >
      <h3 id="dirty-close-title">{{ t("tabs.dirtyTitle") }}</h3>
      <p>{{ shellTabsState.dirtyMessage }}</p>
      <div class="shell-modal-actions">
        <button
          class="button secondary compact"
          type="button"
          @click="resolveDirtyClose('cancel')"
        >
          {{ t("tabs.dirtyCancel") }}
        </button>
        <button
          class="button danger compact"
          type="button"
          @click="resolveDirtyClose('discard')"
        >
          {{ t("tabs.dirtyDiscard") }}
        </button>
        <button
          class="button primary compact"
          type="button"
          @click="resolveDirtyClose('save')"
        >
          {{ t("tabs.dirtySave") }}
        </button>
      </div>
    </div>
  </div>
</template>
