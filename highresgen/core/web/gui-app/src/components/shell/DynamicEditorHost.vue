<script setup>
import { computed, onMounted, ref } from "vue";
import { t } from "../../lib/i18n.js";
import { isDynamicTabActive, setDynamicPaneHost } from "../../stores/shellTabsStore.js";

const hostRef = ref(null);
const visible = computed(() => isDynamicTabActive());

onMounted(() => {
  setDynamicPaneHost(hostRef.value);
});
</script>

<template>
  <section
    v-show="visible"
    id="dynamic-views-host"
    ref="hostRef"
    class="tab-view dynamic-views-host"
    role="tabpanel"
    :aria-label="t('app.dynamicEditorAria')"
  />
</template>
