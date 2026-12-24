<script setup>
import { nextTick, onBeforeUnmount, onMounted, ref, watch } from "vue";
import { X } from "@lucide/vue";
import { t } from "../../lib/i18n.js";
import { acceptDialog, cancelDialog, dialogs } from "../../stores/dialogsStore.js";

const state = dialogs.state;
const primaryInput = ref(null);
const cancelButton = ref(null);

watch(() => [state.open, state.requestId], ([open]) => {
  if (!open) return;
  const reqId = state.requestId;
  nextTick(() => {
    if (state.requestId !== reqId) return;
    if (state.kind === "prompt") {
      primaryInput.value?.focus();
      primaryInput.value?.select();
    } else {
      cancelButton.value?.focus();
    }
  });
});

async function onSubmit() {
  const res = await acceptDialog();
  if (res?.focusInput) {
    nextTick(() => primaryInput.value?.focus());
  }
}

function onKeyDown(event) {
  if (!state.open) return;
  if (event.key === "Escape") {
    event.preventDefault();
    event.stopImmediatePropagation();
    cancelDialog();
  }
}

onMounted(() => {
  document.addEventListener("keydown", onKeyDown, true);
});

onBeforeUnmount(() => {
  document.removeEventListener("keydown", onKeyDown, true);
});
</script>

<template>
  <div
    v-if="state.open"
    class="modal-backdrop vue-dialog-backdrop"
    @mousedown.self="cancelDialog"
  >
    <form
      class="modal-dialog vue-dialog"
      :class="{ 'delete-dialog': state.options.danger }"
      role="dialog"
      aria-modal="true"
      :aria-label="state.options.title"
      @submit.prevent="onSubmit"
    >
      <header>
        <strong>{{ state.options.title }}</strong>
        <button
          class="icon-button"
          type="button"
          :title="t('common.close')"
          :aria-label="t('common.close')"
          :disabled="state.busy"
          @click="cancelDialog"
        >
          <X class="button-icon" />
        </button>
      </header>
      <p v-if="state.options.message" class="modal-copy">{{ state.options.message }}</p>
      <div
        v-if="state.options.summary != null && state.options.summary !== ''"
        class="modal-summary"
      >
        <span>{{ state.options.summaryLabel || t("common.item") }}</span>
        <strong>{{ state.options.summary }}</strong>
      </div>
      <label v-if="state.kind === 'prompt'" class="modal-field">
        <span>{{ state.options.label }}</span>
        <input
          ref="primaryInput"
          v-model="state.value"
          type="text"
          :placeholder="state.options.placeholder"
          :maxlength="state.options.maxlength"
          autocomplete="off"
          :disabled="state.busy"
          @input="state.error = ''"
        >
      </label>
      <span v-if="state.error" class="modal-error">{{ state.error }}</span>
      <footer>
        <button
          ref="cancelButton"
          class="button"
          type="button"
          :disabled="state.busy"
          @click="cancelDialog"
        >
          {{ state.options.cancelText }}
        </button>
        <button
          class="button"
          :class="{ danger: state.options.danger, primary: !state.options.danger }"
          type="submit"
          :disabled="state.busy"
        >
          {{ state.busy ? state.options.busyText : state.options.confirmText }}
        </button>
      </footer>
    </form>
  </div>
</template>
