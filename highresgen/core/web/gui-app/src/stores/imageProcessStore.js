import { reactive } from "vue";
import { mainApiPath, requestJson } from "../lib/api.js";
import { studioState } from "./studioStore.js";
import { openDynamicTab } from "./shellTabsStore.js";

export const imageProcessState = reactive({
  presets: [],
  directory: "",
  loading: false,
  loaded: false,
});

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

export async function refreshImageProcesses() {
  imageProcessState.loading = true;
  try {
    const data = await requestJson(
      mainApiPath(studioState.mod, studioState.config, "image-processes")
    );
    imageProcessState.presets = Array.isArray(data.presets) ? data.presets : [];
    imageProcessState.directory = data.directory || "";
    imageProcessState.loaded = true;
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
  }
  return data;
}

export function openImageProcessTab({
  name = "",
  sourcePath = "",
  targetPath = "",
  title = "",
} = {}) {
  const cleanName = String(name || "").trim();
  const cleanSource = String(sourcePath || "").trim();
  const cleanTarget = String(targetPath || "").trim();
  const key = cleanName
    ? `image-process:${cleanName.toLowerCase()}`
    : `image-process:new:${(cleanSource || Date.now()).toString().toLowerCase()}`;
  const displayTitle =
    title
    || cleanName
    || (cleanSource ? cleanSource.split(/[\\/|]/).pop() : "New Image Process");
  return openDynamicTab({
    kind: "image-process",
    key,
    title: displayTitle,
    subtitle: cleanName ? "" : (cleanSource || ""),
    params: {
      name: cleanName,
      sourcePath: cleanSource,
      targetPath: cleanTarget,
    },
  });
}
