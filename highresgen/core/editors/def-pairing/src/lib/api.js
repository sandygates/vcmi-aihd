export async function request(path, options = {}) {
  const response = await fetch(path, {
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

export function previewUrl(side, id, frame, cacheKey = 0) {
  const query = cacheKey ? `?v=${encodeURIComponent(cacheKey)}` : "";
  return `api/preview/${side}/${id}/${frame}${query}`;
}

export function frameUrl(side, id, frame, cacheKey = 0) {
  const query = cacheKey ? `?v=${encodeURIComponent(cacheKey)}` : "";
  return `api/frame/${side}/${id}/${frame}${query}`;
}

export function frameThumbnailUrl(side, item, frame, cacheKey = 0) {
  const query = cacheKey ? `?v=${encodeURIComponent(cacheKey)}` : "";
  return `api/thumbnail/${side}/${item.id}/${frame}${query}`;
}

export const thumbnailAtlasTileSize = 24;
export const thumbnailAtlasColumns = 16;
const thumbnailAtlasCache = new Map();
const thumbnailAtlasListeners = new Set();
let thumbnailAtlasNotifyScheduled = false;

export function frameThumbnailAtlasUrl(side, item, cacheKey = 0) {
  const query = cacheKey ? `?v=${encodeURIComponent(cacheKey)}` : "";
  return `api/thumbnail-atlas/${side}/${item.id}${query}`;
}

function notifyThumbnailAtlasListeners() {
  if (thumbnailAtlasNotifyScheduled) {
    return;
  }
  thumbnailAtlasNotifyScheduled = true;
  queueMicrotask(() => {
    thumbnailAtlasNotifyScheduled = false;
    for (const listener of thumbnailAtlasListeners) {
      listener();
    }
  });
}

async function loadThumbnailAtlas(key, url) {
  try {
    const response = await fetch(url);
    if (!response.ok) {
      throw new Error(`HTTP ${response.status}`);
    }
    const objectUrl = URL.createObjectURL(await response.blob());
    const current = thumbnailAtlasCache.get(key);
    if (!current || current.url) {
      URL.revokeObjectURL(objectUrl);
      return;
    }
    thumbnailAtlasCache.set(key, {
      url: objectUrl,
      retryAt: 0,
      loading: false,
    });
  } catch {
    const current = thumbnailAtlasCache.get(key);
    if (current) {
      thumbnailAtlasCache.set(key, {
        url: "",
        retryAt: Date.now() + 5000,
        loading: false,
      });
    }
  }
  notifyThumbnailAtlasListeners();
}

export function getThumbnailAtlasObjectUrl(side, item, cacheKey = 0) {
  if (!item) {
    return "";
  }
  const key = `${side}:${item.id}:${cacheKey}`;
  const current = thumbnailAtlasCache.get(key);
  if (current?.url) {
    return current.url;
  }
  if (!current || (!current.loading && Date.now() >= current.retryAt)) {
    thumbnailAtlasCache.set(key, {
      url: "",
      retryAt: 0,
      loading: true,
    });
    void loadThumbnailAtlas(
      key,
      frameThumbnailAtlasUrl(side, item, cacheKey),
    );
  }
  return "";
}

export function subscribeThumbnailAtlases(listener) {
  thumbnailAtlasListeners.add(listener);
  return () => {
    thumbnailAtlasListeners.delete(listener);
  };
}

export function frameThumbnailAtlasStyle(
  side,
  item,
  frame,
  cacheKey = 0,
) {
  const atlasUrl = getThumbnailAtlasObjectUrl(side, item, cacheKey);
  return {
    backgroundImage: atlasUrl ? `url("${atlasUrl}")` : "none",
    backgroundPosition:
      `-${(frame % thumbnailAtlasColumns) * thumbnailAtlasTileSize}px `
      + `-${Math.floor(frame / thumbnailAtlasColumns) * thumbnailAtlasTileSize}px`,
  };
}

export function cutoutUrl(side, id, frame, cacheKey = 0) {
  const query = cacheKey ? `?v=${encodeURIComponent(cacheKey)}` : "";
  return `api/cutout/${side}/${id}/${frame}${query}`;
}

export function cutoutEdgeUrl(side, id, frame, cacheKey = 0) {
  const query = cacheKey ? `?v=${encodeURIComponent(cacheKey)}` : "";
  return `api/cutout-edge/${side}/${id}/${frame}${query}`;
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
