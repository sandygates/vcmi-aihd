import { ref } from "vue";

export const PREVIEW_RENDERING_STORAGE_KEY = "aihd.studio.previewRendering.v1";
export const PREVIEW_RENDERING_EVENT = "vcmi-preview-rendering-change";
export const VALID_PREVIEW_RENDERING_MODES = new Set(["pixelated", "smooth"]);

export function normalizePreviewRendering(value) {
  return value === "smooth" ? "smooth" : "pixelated";
}

function readInitialPreviewRendering() {
  if (typeof window === "undefined") {
    return "pixelated";
  }
  try {
    return normalizePreviewRendering(
      localStorage.getItem(PREVIEW_RENDERING_STORAGE_KEY)
    );
  } catch {
    return "pixelated";
  }
}

export const previewRendering = ref(readInitialPreviewRendering());

export function getPreviewRendering() {
  return previewRendering.value;
}

export function isSmoothPreviewRendering() {
  return previewRendering.value === "smooth";
}

export function previewCssImageRendering() {
  return isSmoothPreviewRendering() ? "auto" : "pixelated";
}

export function setPreviewRendering(mode) {
  const normalized = normalizePreviewRendering(mode);
  if (previewRendering.value === normalized) {
    return normalized;
  }
  previewRendering.value = normalized;
  if (typeof window !== "undefined") {
    try {
      localStorage.setItem(PREVIEW_RENDERING_STORAGE_KEY, normalized);
    } catch {
      // Ignore storage errors (private mode / quota).
    }
    try {
      window.dispatchEvent(
        new CustomEvent(PREVIEW_RENDERING_EVENT, {
          detail: { mode: normalized },
        })
      );
    } catch {
      // Ignore event dispatch errors.
    }
  }
  return normalized;
}

if (typeof window !== "undefined") {
  window.addEventListener(PREVIEW_RENDERING_EVENT, (event) => {
    const next = normalizePreviewRendering(event?.detail?.mode);
    if (previewRendering.value !== next) {
      previewRendering.value = next;
    }
  });
  window.addEventListener("storage", (event) => {
    if (event.key !== PREVIEW_RENDERING_STORAGE_KEY) {
      return;
    }
    const next = normalizePreviewRendering(event.newValue);
    if (previewRendering.value !== next) {
      previewRendering.value = next;
    }
  });
}
