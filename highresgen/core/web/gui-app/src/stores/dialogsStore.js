import { reactive } from "vue";
import { t } from "../lib/i18n.js";

const state = reactive({
  open: false,
  kind: "confirm",
  options: {},
  value: "",
  error: "",
  busy: false,
  requestId: 0,
});

let resolveCurrent = null;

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

export function cancelDialog() {
  if (state.busy) {
    return;
  }
  settle(state.kind === "prompt" ? null : false);
}

export async function acceptDialog() {
  if (state.busy) {
    return { focusInput: false };
  }
  let value = null;
  if (state.kind === "prompt") {
    value = state.value.trim();
    if (state.options.required !== false && value.length === 0) {
      state.error = t("dialogs.requiredValue");
      return { focusInput: true };
    }
    if (typeof state.options.validate === "function") {
      const error = state.options.validate(value);
      if (error) {
        state.error = String(error);
        return { focusInput: true };
      }
    }
  }

  state.error = "";
  if (typeof state.options.onConfirm !== "function") {
    settle(state.kind === "prompt" ? value : true);
    return { focusInput: false };
  }

  state.busy = true;
  try {
    const result = await state.options.onConfirm(value);
    settle(state.kind === "prompt" ? value : result !== false);
    return { focusInput: false };
  } catch (error) {
    state.error = error?.message || String(error);
    return { focusInput: true };
  } finally {
    state.busy = false;
  }
}

function openDialog(kind, options = {}) {
  if (resolveCurrent) {
    settle(kind === "prompt" ? null : false);
  }
  state.requestId += 1;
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
  return new Promise((resolve) => {
    resolveCurrent = resolve;
  });
}

export const dialogs = {
  state,
  confirm: (options = {}) => openDialog("confirm", options),
  prompt: (options = {}) => openDialog("prompt", options),
  cancelActive: cancelDialog,
};
