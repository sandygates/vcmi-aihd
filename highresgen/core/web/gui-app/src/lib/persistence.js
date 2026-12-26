export const LAYOUT_STORAGE_KEY = "aihd.studio.layout.v1";
export const VIEW_STATE_STORAGE_PREFIX = "aihd.studio.state.v1:";

export const VALID_PREVIEW_MODES = new Set([
  "original",
  "scaled",
  "ai",
  "split",
  "side-by-side",
]);
export const VALID_DUPLICATE_PREVIEW_MODES = new Set([
  "original",
  "conflict",
  "split",
  "side-by-side",
]);
export const VALID_MAPPING_PREVIEW_MODES = new Set(["original", "cutout"]);
export const VALID_MAPPING_PREVIEW_HD_MODES = new Set([
  "original",
  "split",
  "hd",
  "side-by-side",
]);
export const VALID_FILE_STATUS_FILTERS = new Set([
  "all",
  "generated",
  "ungenerated",
]);
export const VALID_PROCESSING_ASSET_FILTERS = new Set([
  "scoped",
  "direct",
  "all",
]);

export function readStoredJson(key) {
  try {
    const raw = localStorage.getItem(key);
    if (!raw) {
      return null;
    }
    const parsed = JSON.parse(raw);
    return parsed && typeof parsed === "object" ? parsed : null;
  } catch {
    return null;
  }
}

export function writeStoredJson(key, value) {
  try {
    localStorage.setItem(key, JSON.stringify(value));
  } catch {
    // Ignore storage errors (private mode / quota).
  }
}

export function positiveFinite(value) {
  const num = Number(value);
  return Number.isFinite(num) && num > 0 ? num : null;
}

export function nonNegativeFinite(value) {
  const num = Number(value);
  return Number.isFinite(num) && num >= 0 ? num : null;
}

export function mergeColumnWeights(target, saved) {
  if (!saved || typeof saved !== "object") {
    return;
  }
  for (const key of Object.keys(target)) {
    const value = positiveFinite(saved[key]);
    if (value !== null) {
      target[key] = value;
    }
  }
}

export function viewStateStorageKey(mod, config) {
  return `${VIEW_STATE_STORAGE_PREFIX}${mod || "data"}:${config || "Real-ESRGAN"}`;
}
