<script setup>
import { t } from "../../lib/i18n.js";
import { studioState } from "../../stores/studioStore.js";

function reloadForMod() {
  const mod = studioState.notice.reloadMod;
  if (!mod) return;
  const url = new URL(`/main/${encodeURIComponent(mod)}/`, window.location.origin);
  url.searchParams.set("config", studioState.config || "Real-ESRGAN");
  url.hash = window.location.hash;
  window.location.href = url.toString();
}
</script>

<template>
  <div
    v-if="studioState.notice.visible"
    id="notice"
    class="notice"
    role="status"
    aria-live="polite"
  >
    <span>{{ studioState.notice.message }}</span>
    <button
      v-if="studioState.notice.reloadMod"
      type="button"
      class="button compact"
      @click="reloadForMod"
    >
      {{ t("app.reloadGui") }}
    </button>
  </div>
</template>
