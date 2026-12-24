<script setup>
import { t } from "../../lib/i18n.js";

defineProps({
  modelValue: { type: String, default: "" },
  placeholder: { type: String, default: "" },
  inputId: { type: String, default: "" },
  minWidth: { type: String, default: "160px" },
  boxClass: { type: String, default: "" },
});

const emit = defineEmits(["update:modelValue"]);
</script>

<template>
  <label
    class="search-box"
    :class="boxClass"
    :for="inputId || undefined"
    :style="{ minWidth, flexBasis: minWidth }"
  >
    <span>{{ t("common.search") }}</span>
    <input
      :id="inputId || undefined"
      type="search"
      :value="modelValue"
      :placeholder="placeholder"
      @input="emit('update:modelValue', $event.target.value)"
    >
  </label>
</template>
