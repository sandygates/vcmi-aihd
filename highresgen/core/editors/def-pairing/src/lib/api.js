import { inject } from "vue";
import { t } from "./i18n.js";

export const DEF_PAIRING_API_KEY = Symbol("vcmiDefPairingApi");

export const thumbnailAtlasTileSize = 24;
export const thumbnailAtlasColumns = 16;

function numberOrNull(value) {
  if (value === null || value === undefined || value === "") {
    return null;
  }
  const number = Number(value);
  return Number.isFinite(number) && number >= 0 ? number : null;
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

export function itemDisplayPath(item, { fullPath = false } = {}) {
  if (!item) {
    return "";
  }
  const sourcePath = String(item.sourcePath || "").replaceAll("\\", "/").trim();
  const name = String(item.name || "").trim();
  if (!sourcePath) {
    return name;
  }
  if (!name) {
    return sourcePath;
  }
  const lowerSrc = sourcePath.toLowerCase();
  const lowerName = name.toLowerCase();
  if (lowerSrc === lowerName || lowerSrc.endsWith(`/${lowerName}`)) {
    return sourcePath;
  }
  return fullPath ? `${sourcePath}|${name}` : name;
}

export function formatHeadingItemLabel(item, frameIndex, { fullPath = false } = {}) {
  if (!item) {
    return "";
  }
  const pathText = itemDisplayPath(item, { fullPath });
  const frameCount = Math.max(1, Number(item.sourceFrameCount || 1));
  if (item.animation || frameCount > 1) {
    return `${pathText} #${frameIndex} (${frameLabel(item, frameIndex)})`;
  }
  return pathText;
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
    : t("unknownSize");
  const frames = item?.animation
    ? t("frameCountLabel", { count: item.sourceFrameCount })
    : t("imageTypeLabel");
  return `${frames} · ${dimensions} · ${formatBytes(item?.size)}`;
}

export function createDefPairingApi(shellContext = null) {
  const embedded = Boolean(shellContext?.embedded);
  const state = {
    mod: shellContext?.mod || "data",
    config: shellContext?.config || "Real-ESRGAN",
    mapping: shellContext?.mapping || "",
    viewState: {
      pair: shellContext?.pair || "",
      left: null,
      leftFrame: null,
      right: null,
      rightFrame: null,
      side: "",
    },
  };

  function currentModId() {
    if (embedded) {
      return state.mod || "data";
    }
    return new URLSearchParams(location.search).get("mod") || "data";
  }

  function currentConfigName() {
    if (embedded) {
      return state.config || "Real-ESRGAN";
    }
    return new URLSearchParams(location.search).get("config")
      || "Real-ESRGAN";
  }

  function mappingNameFromLocation() {
    if (embedded) {
      return state.mapping || "";
    }
    return new URLSearchParams(location.search).get("mapping") || "";
  }

  function setMappingNameInLocation(name) {
    if (!name) {
      return;
    }
    if (embedded) {
      state.mapping = name;
      shellContext?.onMetaChange?.({ title: name });
      return;
    }
    const url = new URL(location.href);
    if (url.searchParams.get("mapping") === name) {
      return;
    }
    url.searchParams.set("mapping", name);
    history.replaceState(null, "", url);
  }

  function contextualApiUrl(path) {
    if (typeof path !== "string" || !path.startsWith("api/")) {
      return path;
    }
    const base = embedded
      ? new URL("/mapping/def-pairing/", location.origin)
      : location.href;
    const url = new URL(path, base);
    url.searchParams.set("mod", currentModId());
    url.searchParams.set("config", currentConfigName());
    const mapping = mappingNameFromLocation();
    if (mapping && !url.searchParams.has("mapping")) {
      url.searchParams.set("mapping", mapping);
    }
    return url;
  }

  async function request(path, options = {}) {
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

  function imageUrl(item, frameIndex = null, parameters = {}) {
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

  function resourceRefImageUrl(ref, parameters = {}) {
    const resource = resourceRefToImagePath(ref);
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

  function previewUrl(item, frameIndex) {
    return imageUrl(item, frameIndex, { variant: "preview" });
  }

  function frameUrl(side, item, frameIndex) {
    return imageUrl(item, frameIndex);
  }

  function frameThumbnailUrl(side, item, frameIndex) {
    return imageUrl(item, frameIndex, { variant: "thumbnail" });
  }

  function frameThumbnailAtlasUrl(item) {
    return imageUrl(item, null, {
      variant: "atlas",
      tile: thumbnailAtlasTileSize,
      columns: thumbnailAtlasColumns,
    });
  }

  function frameThumbnailAtlasStyle(side, item, frame) {
    const atlasUrl = frameThumbnailAtlasUrl(item);
    return {
      backgroundImage: atlasUrl ? `url("${atlasUrl}")` : "none",
      backgroundPosition:
        `-${(frame % thumbnailAtlasColumns) * thumbnailAtlasTileSize}px `
        + `-${Math.floor(frame / thumbnailAtlasColumns) * thumbnailAtlasTileSize}px`,
    };
  }

  function cutoutUrl(item, frameIndex) {
    return imageUrl(item, frameIndex, { variant: "cutout" });
  }

  function cutoutMaskUrl(item, frameIndex) {
    return imageUrl(item, frameIndex, { variant: "mask" });
  }

  function cutoutEdgeUrl(item, frameIndex) {
    return imageUrl(item, frameIndex, { variant: "edge" });
  }

  function hdImageUrl(item, frameIndex, parameters = {}) {
    return imageUrl(item, frameIndex, {
      variant: "hd",
      ...parameters,
    });
  }

  async function fetchHdInfo(item, frameIndex) {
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

  function viewStateFromLocation() {
    if (embedded) {
      const pair = state.viewState.pair || "";
      const pairParts = pair.split(":");
      return {
        pair,
        leftId: numberOrNull(state.viewState.left ?? pairParts[0]),
        leftFrame: numberOrNull(state.viewState.leftFrame ?? pairParts[1]),
        rightId: numberOrNull(state.viewState.right),
        rightFrame: numberOrNull(state.viewState.rightFrame),
        side: state.viewState.side || "",
      };
    }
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

  function updateViewState(next = {}) {
    if (embedded) {
      for (const key of ["pair", "left", "leftFrame", "right", "rightFrame", "side"]) {
        const value = next[key];
        state.viewState[key] =
          value === null || value === undefined || value === ""
            ? null
            : value;
      }
      const pairStr = typeof state.viewState.pair === "string"
        ? state.viewState.pair
        : "";
      const pairParts = pairStr.includes(":") ? pairStr.split(":") : [];
      const resolvedLeft = numberOrNull(state.viewState.left ?? pairParts[0]);
      const resolvedLeftFrame = numberOrNull(state.viewState.leftFrame ?? pairParts[1]);
      const nextMeta = {};
      if (resolvedLeftFrame !== null) {
        nextMeta.subtitle = `#${resolvedLeftFrame}`;
      }
      if (resolvedLeft !== null && resolvedLeftFrame !== null) {
        nextMeta.params = {
          pair: `${resolvedLeft}:${resolvedLeftFrame}`,
          leftId: resolvedLeft,
          leftFrame: resolvedLeftFrame,
        };
      }
      if (Object.keys(nextMeta).length) {
        shellContext?.onMetaChange?.(nextMeta);
      }
      return;
    }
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
      const value = next[key];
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

  return {
    embedded,
    currentModId,
    currentConfigName,
    mappingNameFromLocation,
    setMappingNameInLocation,
    request,
    imageUrl,
    resourceRefImageUrl,
    previewUrl,
    frameUrl,
    frameThumbnailUrl,
    frameThumbnailAtlasUrl,
    frameThumbnailAtlasStyle,
    cutoutUrl,
    cutoutMaskUrl,
    cutoutEdgeUrl,
    hdImageUrl,
    fetchHdInfo,
    viewStateFromLocation,
    updateViewState,
  };
}

const standaloneApi = createDefPairingApi(null);

export function useDefPairingApi() {
  return inject(DEF_PAIRING_API_KEY, standaloneApi);
}

export const currentModId = standaloneApi.currentModId;
export const currentConfigName = standaloneApi.currentConfigName;
export const mappingNameFromLocation = standaloneApi.mappingNameFromLocation;
export const setMappingNameInLocation = standaloneApi.setMappingNameInLocation;
export const request = standaloneApi.request;
export const imageUrl = standaloneApi.imageUrl;
export const resourceRefImageUrl = standaloneApi.resourceRefImageUrl;
export const previewUrl = standaloneApi.previewUrl;
export const frameUrl = standaloneApi.frameUrl;
export const frameThumbnailUrl = standaloneApi.frameThumbnailUrl;
export const frameThumbnailAtlasUrl = standaloneApi.frameThumbnailAtlasUrl;
export const frameThumbnailAtlasStyle = standaloneApi.frameThumbnailAtlasStyle;
export const cutoutUrl = standaloneApi.cutoutUrl;
export const cutoutMaskUrl = standaloneApi.cutoutMaskUrl;
export const cutoutEdgeUrl = standaloneApi.cutoutEdgeUrl;
export const hdImageUrl = standaloneApi.hdImageUrl;
export const fetchHdInfo = standaloneApi.fetchHdInfo;
export const viewStateFromLocation = standaloneApi.viewStateFromLocation;
export const updateViewState = standaloneApi.updateViewState;
