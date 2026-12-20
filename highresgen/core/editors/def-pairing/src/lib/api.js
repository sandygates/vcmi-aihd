export function currentModId() {
  return new URLSearchParams(location.search).get("mod") || "data";
}

export function currentConfigName() {
  return new URLSearchParams(location.search).get("config")
    || "Real-ESRGAN";
}

function contextualApiUrl(path) {
  if (typeof path !== "string" || !path.startsWith("api/")) {
    return path;
  }
  const url = new URL(path, location.href);
  url.searchParams.set("mod", currentModId());
  url.searchParams.set("config", currentConfigName());
  const mapping = mappingNameFromLocation();
  if (mapping && !url.searchParams.has("mapping")) {
    url.searchParams.set("mapping", mapping);
  }
  return url;
}

export async function request(path, options = {}) {
  const response = await fetch(contextualApiUrl(path), {
    ...options,
    headers: {
      ...(options.body ? { "Content-Type": "application/json" } : {}),
      ...(options.headers || {}),
    },
  });
  const payload = await response.json().catch(() => ({}));
  if (!response.ok || payload.ok === false) {
    throw new Error(payload.error || `HTTP ${response.status}`);
  }
  return payload;
}

function imageResourcePath(item, frameIndex = null) {
  if (!item?.resourcePath) {
    return "";
  }
  if (frameIndex === null || frameIndex === undefined) {
    return item.resourcePath;
  }
  const reference = frameReference(item, frameIndex);
  return `${item.resourcePath}*${reference.group}_${reference.frame}`;
}

export function imageUrl(item, frameIndex = null, parameters = {}) {
  const resource = imageResourcePath(item, frameIndex);
  if (!resource) {
    return "";
  }
  const url = new URL(
    `/api/images/${encodeURIComponent(currentModId())}/${encodeURIComponent(resource)}`,
    location.origin,
  );
  url.searchParams.set("config", currentConfigName());
  for (const [key, value] of Object.entries(parameters)) {
    if (value !== undefined && value !== null && value !== "") {
      url.searchParams.set(key, String(value));
    }
  }
  return url.toString();
}

export function previewUrl(item, frameIndex) {
  return imageUrl(item, frameIndex, { variant: "preview" });
}

export function frameUrl(side, item, frameIndex) {
  return imageUrl(item, frameIndex);
}

export function frameThumbnailUrl(side, item, frameIndex) {
  return imageUrl(item, frameIndex, { variant: "thumbnail" });
}

export const thumbnailAtlasTileSize = 24;
export const thumbnailAtlasColumns = 16;
export function frameThumbnailAtlasUrl(item) {
  return imageUrl(item, null, {
    variant: "atlas",
    tile: thumbnailAtlasTileSize,
    columns: thumbnailAtlasColumns,
  });
}

export function frameThumbnailAtlasStyle(
  side,
  item,
  frame,
) {
  const atlasUrl = frameThumbnailAtlasUrl(item);
  return {
    backgroundImage: atlasUrl ? `url("${atlasUrl}")` : "none",
    backgroundPosition:
      `-${(frame % thumbnailAtlasColumns) * thumbnailAtlasTileSize}px `
      + `-${Math.floor(frame / thumbnailAtlasColumns) * thumbnailAtlasTileSize}px`,
  };
}

export function cutoutUrl(item, frameIndex) {
  return imageUrl(item, frameIndex, { variant: "cutout" });
}

export function cutoutEdgeUrl(item, frameIndex) {
  return imageUrl(item, frameIndex, { variant: "edge" });
}

export function hdImageUrl(item, frameIndex, parameters = {}) {
  return imageUrl(item, frameIndex, {
    variant: "hd",
    ...parameters,
  });
}

export async function fetchHdInfo(item, frameIndex) {
  const url = imageUrl(item, frameIndex, { variant: "hd-info" });
  if (!url) {
    return { available: false, scale: 0, scales: [], updatedAt: 0 };
  }
  try {
    const response = await fetch(url);
    if (!response.ok) {
      return { available: false, scale: 0, scales: [], updatedAt: 0 };
    }
    const payload = await response.json().catch(() => null);
    if (!payload || payload.ok === false || !payload.available) {
      return { available: false, scale: 0, scales: [], updatedAt: 0 };
    }
    return {
      available: true,
      scale: Number(payload.scale || 0),
      scales: Array.isArray(payload.scales) ? payload.scales : [],
      updatedAt: Number(payload.updatedAt || 0),
    };
  } catch {
    return { available: false, scale: 0, scales: [], updatedAt: 0 };
  }
}

export function frameReference(item, frameIndex) {
  const reference = item?.frames?.[frameIndex];
  return {
    group: Number(reference?.group ?? 0),
    frame: Number(reference?.frame ?? frameIndex),
  };
}

export function frameLabel(item, frameIndex) {
  const reference = frameReference(item, frameIndex);
  return `${reference.group}:${reference.frame}`;
}

export function sourceLabel(item, frameIndex) {
  return `${item?.name || ""}:${frameLabel(item, frameIndex)}`;
}

export function framePairKey(leftId, leftFrame) {
  return `${leftId}:${leftFrame}`;
}

export function isSameResource(leftItem, rightItem) {
  if (!leftItem || !rightItem) {
    return false;
  }
  const leftResource = String(leftItem.resourcePath || "").trim().toLowerCase();
  const rightResource = String(rightItem.resourcePath || "").trim().toLowerCase();
  if (leftResource && rightResource) {
    return leftResource === rightResource;
  }
  const leftLocal = String(leftItem.localPath || "").trim().toLowerCase();
  const rightLocal = String(rightItem.localPath || "").trim().toLowerCase();
  if (leftLocal && rightLocal) {
    return leftLocal === rightLocal;
  }
  const leftName = String(leftItem.name || "").trim().toLowerCase();
  const rightName = String(rightItem.name || "").trim().toLowerCase();
  return Boolean(leftName) && leftName === rightName;
}

function numberOrNull(value) {
  if (value === null || value === undefined || value === "") {
    return null;
  }
  const number = Number(value);
  return Number.isFinite(number) && number >= 0 ? number : null;
}

export function mappingNameFromLocation() {
  return new URLSearchParams(location.search).get("mapping") || "";
}

export function setMappingNameInLocation(name) {
  if (!name) {
    return;
  }
  const url = new URL(location.href);
  if (url.searchParams.get("mapping") === name) {
    return;
  }
  url.searchParams.set("mapping", name);
  history.replaceState(null, "", url);
}

export function viewStateFromLocation() {
  const hash = new URLSearchParams(location.hash.replace(/^#/, ""));
  const query = new URLSearchParams(location.search);
  const pair = hash.get("pair") || query.get("pair") || "";
  const pairParts = pair.split(":");
  return {
    pair,
    leftId: numberOrNull(
      hash.get("left") ?? query.get("left") ?? pairParts[0]
    ),
    leftFrame: numberOrNull(
      hash.get("leftFrame")
      ?? query.get("leftFrame")
      ?? query.get("frame")
      ?? pairParts[1]
    ),
    rightId: numberOrNull(
      hash.get("right") ?? query.get("right")
    ),
    rightFrame: numberOrNull(
      hash.get("rightFrame") ?? query.get("rightFrame")
    ),
    side: hash.get("side") || query.get("side") || "",
  };
}

export function updateViewState(next = {}) {
  const url = new URL(location.href);
  const hash = new URLSearchParams(url.hash.replace(/^#/, ""));
  for (const key of [
    "pair",
    "left",
    "leftFrame",
    "right",
    "rightFrame",
    "side",
  ]) {
    const keyName = key === "left"
      ? "left"
      : key === "right"
        ? "right"
        : key;
    const value = next[keyName] ?? next[key];
    if (
      value === null
      || value === undefined
      || value === ""
      || (key === "side" && value === "left")
    ) {
      hash.delete(key);
    } else {
      hash.set(key, String(value));
    }
  }
  for (const key of [
    "pair",
    "left",
    "leftFrame",
    "frame",
    "right",
    "rightFrame",
    "side",
  ]) {
    url.searchParams.delete(key);
  }
  url.hash = hash.toString() ? `#${hash.toString()}` : "";
  history.replaceState(null, "", url);
}

export function formatBytes(bytes) {
  const value = Number(bytes || 0);
  if (value < 1024) {
    return `${value} B`;
  }
  if (value < 1024 * 1024) {
    return `${(value / 1024).toFixed(1)} KB`;
  }
  return `${(value / (1024 * 1024)).toFixed(1)} MB`;
}

export function itemMeta(item) {
  const dimensions = item?.width && item?.height
    ? `${item.width}×${item.height}`
    : "未知尺寸";
  const frames = item?.animation
    ? `${item.sourceFrameCount} 帧`
    : "图片";
  return `${frames} · ${dimensions} · ${formatBytes(item?.size)}`;
}
