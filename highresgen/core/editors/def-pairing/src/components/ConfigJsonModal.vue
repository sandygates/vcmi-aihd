<script setup>
import { Save, X } from "@lucide/vue";
import { t } from "../lib/i18n.js";

defineProps({
  open: { type: Boolean, default: false },
  modelValue: { type: String, default: "" },
  path: { type: String, default: "" },
  error: { type: String, default: "" },
  saving: { type: Boolean, default: false },
});

const emit = defineEmits(["update:modelValue", "close", "save"]);
</script>

<template>
  <div
    v-if="open"
    class="config-editor-backdrop"
    @click.self="emit('close')"
  >
    <section
      class="config-editor"
      role="dialog"
      aria-modal="true"
      :aria-label="t('configJsonTitle')"
    >
      <header class="config-editor-heading">
        <div>
          <strong>{{ t("configJsonTitle") }}</strong>
          <span :title="path">{{ path }}</span>
        </div>
        <button
          class="icon-button"
          type="button"
          :title="t('close')"
          @click="emit('close')"
        >
          <X />
        </button>
      </header>
      <textarea
        class="config-editor-text"
        spellcheck="false"
        :value="modelValue"
        @input="emit('update:modelValue', $event.target.value)"
      />
      <footer class="config-editor-footer">
        <span v-if="error" class="config-editor-error">
          {{ error }}
        </span>
        <button
          class="button button-secondary compact-button"
          type="button"
          @click="emit('close')"
        >
          {{ t("cancel") }}
        </button>
        <button
          class="button button-primary compact-button"
          type="button"
          :disabled="saving"
          @click="emit('save')"
        >
          <Save />
          {{ saving ? t("saving") : t("saveAndApply") }}
        </button>
      </footer>
    </section>
  </div>
</template>
