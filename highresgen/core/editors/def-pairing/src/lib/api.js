export async function request(path, options = {}) {
  const response = await fetch(path, {
    cache: "no-store",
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
