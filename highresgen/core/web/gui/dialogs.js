(() => {
  "use strict";

  const {
    createApp,
    nextTick,
    onBeforeUnmount,
    onMounted,
    reactive,
    ref,
  } = Vue;

  const t = (key, params) => (
    window.VcmiHighresI18n ? window.VcmiHighresI18n.t(key, params) : key
  );

  const state = reactive({
    open: false,
    kind: "confirm",
    options: {},
    value: "",
    error: "",
    busy: false,
  });
  const primaryInput = ref(null);
  const cancelButton = ref(null);

  let resolveCurrent = null;
  let requestId = 0;

  function settle(value) {
    if (!resolveCurrent) {
      return;
    }
    const resolve = resolveCurrent;
    resolveCurrent = null;
    state.busy = false;
    state.open = false;
    resolve(value);
  }

  function cancel() {
    if (state.busy) {
      return;
    }
    settle(state.kind === "prompt" ? null : false);
  }

  async function accept() {
    if (state.busy) {
      return;
    }
    let value = null;
    if (state.kind === "prompt") {
      value = state.value.trim();
      if (state.options.required !== false && value.length === 0) {
        state.error = t("dialogs.requiredValue");
        nextTick(() => primaryInput.value?.focus());
        return;
      }
      if (typeof state.options.validate === "function") {
        const error = state.options.validate(value);
        if (error) {
          state.error = String(error);
          nextTick(() => primaryInput.value?.focus());
          return;
        }
      }
    }

    state.error = "";
    if (typeof state.options.onConfirm !== "function") {
      settle(state.kind === "prompt" ? value : true);
      return;
    }

    state.busy = true;
    try {
      const result = await state.options.onConfirm(value);
      settle(state.kind === "prompt" ? value : result !== false);
    } catch (error) {
      state.error = error?.message || String(error);
      nextTick(() => primaryInput.value?.focus());
    } finally {
      state.busy = false;
    }
  }

  function openDialog(kind, options) {
    if (resolveCurrent) {
      settle(kind === "prompt" ? null : false);
    }
    requestId += 1;
    state.kind = kind;
    state.options = {
      title: "",
      message: "",
      label: t("common.name"),
      value: "",
      placeholder: "",
      confirmText: kind === "prompt" ? t("common.ok") : t("common.confirm"),
      cancelText: t("common.cancel"),
      required: true,
      maxlength: 100,
      danger: false,
      busyText: t("common.working"),
      onConfirm: null,
      ...options,
    };
    state.value = String(state.options.value || "");
    state.error = "";
    state.busy = false;
    state.open = true;
    const currentRequest = requestId;
    return new Promise((resolve) => {
      resolveCurrent = resolve;
      nextTick(() => {
        if (requestId !== currentRequest) {
          return;
        }
        if (kind === "prompt") {
          primaryInput.value?.focus();
          primaryInput.value?.select();
        } else {
          cancelButton.value?.focus();
        }
      });
    });
  }

  window.AihdDialogs = {
    confirm: (options = {}) => openDialog("confirm", options),
    prompt: (options = {}) => openDialog("prompt", options),
    cancelActive: cancel,
  };

  const DialogHost = {
    setup() {
      const keyHandler = (event) => {
        if (!state.open) {
          return;
        }
        if (event.key === "Escape") {
          event.preventDefault();
          event.stopImmediatePropagation();
          cancel();
        }
      };
      onMounted(() => {
        document.addEventListener("keydown", keyHandler, true);
      });
      onBeforeUnmount(() => {
        document.removeEventListener("keydown", keyHandler, true);
      });
      return {
        state,
        primaryInput,
        cancelButton,
        accept,
        cancel,
        t,
      };
    },
    template: `
      <div
        v-if="state.open"
        class="modal-backdrop vue-dialog-backdrop"
        @mousedown.self="cancel"
      >
        <form
          class="modal-dialog vue-dialog"
          :class="{ 'delete-dialog': state.options.danger }"
          role="dialog"
          aria-modal="true"
          :aria-label="state.options.title"
          @submit.prevent="accept"
        >
          <header>
            <strong>{{ state.options.title }}</strong>
            <button
              class="icon-button"
              type="button"
              :title="t('common.close')"
              :aria-label="t('common.close')"
              :disabled="state.busy"
              @click="cancel"
            >X</button>
          </header>
          <p v-if="state.options.message" class="modal-copy">{{ state.options.message }}</p>
          <div
            v-if="state.options.summary != null && state.options.summary !== ''"
            class="modal-summary"
          >
            <span>{{ state.options.summaryLabel || t('common.item') }}</span>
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
              @click="cancel"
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
    `,
  };

  createApp(DialogHost).mount("#dialog-host");
})();
