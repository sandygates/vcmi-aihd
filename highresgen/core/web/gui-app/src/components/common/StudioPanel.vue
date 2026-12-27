<script setup>
defineProps({
  title: { type: String, required: true },
  count: { type: String, default: "" },
  summary: { type: String, default: "" },
  subtle: { type: String, default: "" },
  subtleTitle: { type: String, default: "" },
  tag: { type: String, default: "section" },
  panelClass: { type: String, default: "" },
  ariaLabel: { type: String, default: "" },
});
</script>

<template>
  <component
    :is="tag"
    class="panel"
    :class="panelClass"
    :aria-label="ariaLabel || title"
  >
    <div class="panel-heading">
      <div>
        <strong>{{ title }}</strong>
        <span v-if="count">{{ count }}</span>
        <span v-if="summary">{{ summary }}</span>
      </div>
      <span v-if="subtle" class="subtle" :title="subtleTitle || subtle">{{ subtle }}</span>
    </div>
    <slot name="controls" />
    <slot />
  </component>
</template>
