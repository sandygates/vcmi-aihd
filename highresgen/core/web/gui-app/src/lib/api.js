export async function requestJson(path, options = {}) {
  const response = await fetch(path, {
    ...options,
    headers: {
      ...(options.body ? { "Content-Type": "application/json" } : {}),
      ...(options.headers || {}),
    },
  });
  const payload = await response.json().catch(() => ({}));
  if (!response.ok || payload.ok === false) {
    const error = new Error(payload.error || `HTTP ${response.status}`);
    error.payload = payload;
    error.status = response.status;
    throw error;
  }
  return payload;
}

export function mainApiPath(mod, config, path) {
  const encodedMod = encodeURIComponent(mod || "data");
  const encodedConfig = encodeURIComponent(config || "Real-ESRGAN");
  const separator = path.includes("?") ? "&" : "?";
  return `/main/api/${encodedMod}/${path}${separator}config=${encodedConfig}`;
}

export function defPairingApiUrl(mod, config, path, params = {}) {
  const url = new URL(path, window.location.origin);
  url.searchParams.set("mod", mod || "data");
  url.searchParams.set("config", config || "Real-ESRGAN");
  for (const [key, value] of Object.entries(params)) {
    if (value !== undefined && value !== null && value !== "") {
      url.searchParams.set(key, String(value));
    }
  }
  return `${url.pathname}${url.search}`;
}

export function mappingFrameReference(item, frameIndex) {
  const reference = item?.frames?.[Number(frameIndex)];
  return {
    group: Number(reference?.group ?? 0),
    frame: Number(reference?.frame ?? frameIndex ?? 0),
  };
}

export function imageResourcePath(item, frameIndex = null) {
  if (!item?.resourcePath) {
    return "";
  }
  if (frameIndex === null || frameIndex === undefined) {
    return item.resourcePath;
  }
  const reference = mappingFrameReference(item, frameIndex);
  return `${item.resourcePath}*${reference.group}_${reference.frame}`;
}

export function imageApiUrl(mod, config, item, frameIndex, params = {}) {
  const resource = imageResourcePath(item, frameIndex);
  if (!resource) {
    return "";
  }
  const url = new URL(
    `/api/images/${encodeURIComponent(mod || "data")}/${encodeURIComponent(resource)}`,
    window.location.origin
  );
  url.searchParams.set("config", config || "Real-ESRGAN");
  for (const [key, value] of Object.entries(params)) {
    if (value !== undefined && value !== null && value !== "") {
      url.searchParams.set(key, String(value));
    }
  }
  return `${url.pathname}${url.search}`;
}

export function resourceRefToImagePath(ref) {
  const text = String(ref || "").trim();
  if (!text) {
    return "";
  }
  const normalized = text.replaceAll("\\", "/");
  const frameMatch = normalized.match(/^(.*):(\d+):(\d+)$/);
  if (frameMatch) {
    return `${frameMatch[1].replace(/[/:|]/g, "*")}*${frameMatch[2]}_${frameMatch[3]}`;
  }
  return normalized.replace(/[/:|]/g, "*");
}

export function resourceRefImageApiUrl(mod, config, ref, params = {}) {
  const resource = resourceRefToImagePath(ref);
  if (!resource) {
    return "";
  }
  const url = new URL(
    `/api/images/${encodeURIComponent(mod || "data")}/${encodeURIComponent(resource)}`,
    window.location.origin
  );
  url.searchParams.set("config", config || "Real-ESRGAN");
  for (const [key, value] of Object.entries(params)) {
    if (value !== undefined && value !== null && value !== "") {
      url.searchParams.set(key, String(value));
    }
  }
  return `${url.pathname}${url.search}`;
}

export function previewImageUrl(mod, config, id, variant, frame = 0, scale = 0, version = "") {
  const params = new URLSearchParams();
  if (scale > 0) {
    params.set("scale", String(scale));
  }
  if (version) {
    params.set("v", String(version));
  }
  const suffix = params.toString();
  const path = `resource-preview-images/${encodeURIComponent(variant)}/${Math.max(0, Number(frame || 0))}/${encodeURIComponent(id)}${suffix ? `?${suffix}` : ""}`;
  return mainApiPath(mod, config, path);
}
