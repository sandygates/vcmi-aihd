import { reactive } from "vue";
import { mainApiPath, requestJson } from "../lib/api.js";
import { studioState } from "./studioStore.js";
import { openDynamicTab } from "./shellTabsStore.js";

export const imageProcessState = reactive({
  presets: [],
  directory: "",
  loading: false,
  loaded: false,
  loadedConfigKey: "",
});

export function normalizeImageProcessMatchKey(rawPath) {
  let text = String(rawPath || "").trim().replaceAll("\\", "/");
  if (!text) return "";
  const pipeIdx = text.indexOf("|");
  if (pipeIdx >= 0) {
    text = text.slice(pipeIdx + 1).trim();
  }
  text = text.replace(/:\d+:\d+$/, "");
  const fileName = text.split("/").pop() || text;
  return fileName.replace(/\.(pcx|def|png|bmp|tga)$/i, "").toLowerCase();
}

export function findMatchingImageProcessPreset(rawPath) {
  const key = normalizeImageProcessMatchKey(rawPath);
  if (!key) return null;
  // Pass 1: prefer presets where the resource is an output target.
  for (const preset of imageProcessState.presets) {
    const list = Array.isArray(preset.items) && preset.items.length
      ? preset.items
      : [{ source: preset.firstSource, target: preset.firstTarget }];
    for (let i = 0; i < list.length; i++) {
      const targetKey = normalizeImageProcessMatchKey(list[i]?.target || list[i]?.source);
      if (targetKey && targetKey === key) {
        return { preset, itemIndex: i, matchedRole: "target" };
      }
    }
  }
  // Pass 2: fall back to presets where the resource is a source input.
  for (const preset of imageProcessState.presets) {
    const list = Array.isArray(preset.items) && preset.items.length
      ? preset.items
      : [{ source: preset.firstSource, target: preset.firstTarget }];
    for (let i = 0; i < list.length; i++) {
      const sourceKey = normalizeImageProcessMatchKey(list[i]?.source);
      if (sourceKey && sourceKey === key) {
        return { preset, itemIndex: i, matchedRole: "source" };
      }
    }
  }
  return null;
}

export function imageProcessAssetUrl(path, variant = "original", frame = 0, scale = 4) {
  const cleanPath = String(path || "").trim();
  if (!cleanPath) return "";
  const params = new URLSearchParams();
  params.set("path", cleanPath);
  params.set("variant", variant || "original");
  if (Number.isFinite(Number(frame)) && Number(frame) > 0) {
    params.set("frame", String(Math.max(0, Math.trunc(Number(frame)))));
  }
  if (variant === "ai" && Number(scale) > 0) {
    params.set("scale", String(scale));
  }
  return mainApiPath(
    studioState.mod,
    studioState.config,
    `image-process-asset?${params.toString()}`
  );
}

export async function refreshImageProcesses(force = false) {
  const configKey = `${studioState.mod || "data"}:${studioState.config || ""}`;
  if (!force && imageProcessState.loaded && imageProcessState.loadedConfigKey === configKey) {
    return imageProcessState.presets;
  }
  imageProcessState.loading = true;
  try {
    const data = await requestJson(
      mainApiPath(studioState.mod, studioState.config, "image-processes")
    );
    imageProcessState.presets = Array.isArray(data.presets) ? data.presets : [];
    imageProcessState.directory = data.directory || "";
    imageProcessState.loaded = true;
    imageProcessState.loadedConfigKey = configKey;
    return imageProcessState.presets;
  } finally {
    imageProcessState.loading = false;
  }
}

export async function loadImageProcess(name) {
  const safe = encodeURIComponent(String(name || "").trim());
  return requestJson(
    mainApiPath(studioState.mod, studioState.config, `image-processes/${safe}`)
  );
}

export async function saveImageProcess(name, document, newName = "") {
  const safe = encodeURIComponent(String(name || newName || "").trim());
  const payload = {
    name: String(name || "").trim(),
    newName: String(newName || "").trim(),
    document,
  };
  const data = await requestJson(
    mainApiPath(studioState.mod, studioState.config, `image-processes/${safe}`),
    {
      method: "PUT",
      body: JSON.stringify(payload),
    }
  );
  if (Array.isArray(data.presets)) {
    imageProcessState.presets = data.presets;
    imageProcessState.loaded = true;
    imageProcessState.loadedConfigKey = `${studioState.mod || "data"}:${studioState.config || ""}`;
  }
  return data;
}

export async function deleteImageProcess(name) {
  const safe = encodeURIComponent(String(name || "").trim());
  const data = await requestJson(
    mainApiPath(studioState.mod, studioState.config, `image-processes/${safe}`),
    { method: "DELETE" }
  );
  if (Array.isArray(data.presets)) {
    imageProcessState.presets = data.presets;
    imageProcessState.loaded = true;
    imageProcessState.loadedConfigKey = `${studioState.mod || "data"}:${studioState.config || ""}`;
  }
  return data;
}

export function openImageProcessTab({
  name = "",
  sourcePath = "",
  targetPath = "",
  focusPath = "",
  title = "",
} = {}) {
  let cleanName = String(name || "").trim();
  const cleanSource = String(sourcePath || "").trim();
  const cleanTarget = String(targetPath || "").trim();
  let cleanFocus = String(focusPath || "").trim();

  if (!cleanName && cleanSource && imageProcessState.loaded) {
    const matched = findMatchingImageProcessPreset(cleanSource);
    if (matched?.preset?.name) {
      cleanName = matched.preset.name;
      if (!cleanFocus) {
        cleanFocus = cleanSource;
      }
    }
  }

  const key = cleanName
    ? `image-process:${cleanName.toLowerCase()}`
    : `image-process:new:${(cleanSource || Date.now()).toString().toLowerCase()}`;
  const displayTitle =
    cleanName
    || title
    || (cleanSource ? cleanSource.split(/[\\/|]/).pop() : "New Image Process");
  return openDynamicTab({
    kind: "image-process",
    key,
    title: displayTitle,
    subtitle: cleanName ? (cleanFocus ? cleanFocus.split(/[\\/|]/).pop() : "") : cleanSource,
    params: {
      name: cleanName,
      sourcePath: cleanSource,
      targetPath: cleanTarget,
      focusPath: cleanFocus || cleanSource,
    },
  });
}
