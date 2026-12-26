export function clamp01(value) {
  const num = Number(value);
  if (!Number.isFinite(num)) {
    return 0.5;
  }
  return Math.min(1, Math.max(0, num));
}

export function formatBytes(bytes) {
  const value = Number(bytes || 0);
  if (!Number.isFinite(value) || value <= 0) {
    return "-";
  }
  if (value < 1024) {
    return `${value} B`;
  }
  if (value < 1024 * 1024) {
    return `${(value / 1024).toFixed(1)} KB`;
  }
  return `${(value / (1024 * 1024)).toFixed(2)} MB`;
}

export function formatGeneratedUpdatedAt(timestampMs) {
  const value = Number(timestampMs || 0);
  if (!Number.isFinite(value) || value <= 0) {
    return "";
  }
  const date = new Date(value);
  if (Number.isNaN(date.getTime())) {
    return "";
  }
  const pad = (n) => String(n).padStart(2, "0");
  return `${date.getFullYear()}-${pad(date.getMonth() + 1)}-${pad(date.getDate())} `
    + `${pad(date.getHours())}:${pad(date.getMinutes())}:${pad(date.getSeconds())}`;
}

export function parseJumpTargetFromHash(rawHash) {
  const cleaned = String(rawHash || "").replace(/^#/, "");
  if (
    !cleaned
    || cleaned === "mapping"
    || cleaned === "processing"
    || cleaned.startsWith("tab=")
  ) {
    return null;
  }
  const params = new URLSearchParams(cleaned);
  if (params.get("jump") !== "1") {
    return null;
  }
  const resourcePath = params.get("resourcePath") || "";
  const localPath = params.get("localPath") || "";
  const sourcePath = params.get("sourcePath") || "";
  const name = params.get("name") || "";
  const ext = params.get("ext") || "";
  if (!resourcePath && !localPath && !sourcePath && !name) {
    return null;
  }
  const rawFrame = params.get("frame");
  const parsedFrame = rawFrame !== null && rawFrame !== "" ? Number(rawFrame) : null;
  return {
    resourcePath,
    localPath,
    sourcePath,
    name,
    ext,
    frame: Number.isInteger(parsedFrame) && parsedFrame >= 0 ? parsedFrame : null,
    nonce: params.get("t") || "",
  };
}

export function clearJumpHashFromLocation() {
  const url = new URL(window.location.href);
  if (
    !url.hash
    || url.hash === "#mapping"
    || url.hash === "#processing"
    || url.hash.startsWith("#tab=")
  ) {
    return;
  }
  url.hash = "";
  window.history.replaceState(null, "", url);
}

export function normalizeJumpPath(value) {
  return String(value || "")
    .trim()
    .replaceAll("\\", "/")
    .replace(/^\/+|\/+$/g, "")
    .toLowerCase();
}

export function jumpBasename(value) {
  const normalized = normalizeJumpPath(value);
  const index = normalized.lastIndexOf("/");
  return index >= 0 ? normalized.slice(index + 1) : normalized;
}

export function stripJumpExtension(value) {
  const normalized = normalizeJumpPath(value);
  const slash = normalized.lastIndexOf("/");
  const dot = normalized.lastIndexOf(".");
  return dot > slash ? normalized.slice(0, dot) : normalized;
}
