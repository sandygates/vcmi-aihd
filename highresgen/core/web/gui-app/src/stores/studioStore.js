import { reactive } from "vue";
import { mainApiPath, requestJson } from "../lib/api.js";
import { t } from "../lib/i18n.js";

const mainPathMatch = window.location.pathname.match(/^\/main\/([^/]+)\/?$/);
const initialMod = mainPathMatch ? decodeURIComponent(mainPathMatch[1]) : "data";
const initialConfig =
  new URLSearchParams(window.location.search).get("config") || "Real-ESRGAN";

export const studioState = reactive({
  mod: initialMod,
  config: initialConfig,
  source: "",
  loaded: false,
  activeFixedTab:
    window.location.hash === "#mapping"
      ? "mapping"
      : window.location.hash === "#processing"
        ? "processing"
        : "resources",
  notice: {
    visible: false,
    message: "",
    reloadMod: "",
  },
  generation: {
    running: false,
    canGenerate: false,
    selectedCount: 0,
    progress: 0,
    status: "",
    error: "",
    polling: false,
    pollErrorShown: false,
  },
  mappingTabNeedsRefresh: false,
  hasProcessingConfig: false,
  planProcessingConfig: null,
  processingDirectory: "",
  defaultProcessingName: "",
  processingProfiles: [],
  processingTarget: null,
});

let noticeTimer = null;
let generationTimer = null;
let onGenerationFinishedCallback = null;

export function setGenerationFinishedHandler(cb) {
  onGenerationFinishedCallback = cb;
}

export function hideNotice() {
  clearTimeout(noticeTimer);
  noticeTimer = null;
  studioState.notice.visible = false;
  studioState.notice.message = "";
  studioState.notice.reloadMod = "";
}

export function showNotice(message, reloadMod = "") {
  clearTimeout(noticeTimer);
  noticeTimer = null;
  studioState.notice.message = String(message || "");
  studioState.notice.reloadMod = String(reloadMod || "");
  studioState.notice.visible = true;
}

export function showTemporaryNotice(message, durationMs = 1500) {
  showNotice(message);
  noticeTimer = setTimeout(hideNotice, durationMs);
}

export function handleApiError(error) {
  if (error?.status === 409) {
    showNotice(error.message, error.payload?.sourceId || "");
  } else {
    showNotice(error?.message || String(error));
  }
}

export function apiGet(path) {
  return requestJson(mainApiPath(studioState.mod, studioState.config, path));
}

export function apiJson(method, path, payload = {}) {
  return requestJson(mainApiPath(studioState.mod, studioState.config, path), {
    method,
    body: JSON.stringify(payload),
  });
}

export function stopGenerationPolling() {
  clearInterval(generationTimer);
  generationTimer = null;
}

export function syncGenerationPolling() {
  if (studioState.generation.running) {
    if (!generationTimer) {
      generationTimer = setInterval(() => {
        if (
          studioState.generation.running
          && document.visibilityState === "visible"
          && studioState.activeFixedTab === "resources"
        ) {
          void refreshGenerationState();
        }
      }, 2000);
    }
  } else {
    stopGenerationPolling();
  }
}

export function applyGenerationState(generation) {
  if (!generation) {
    return;
  }
  studioState.generation.running = Boolean(generation.running);
  studioState.generation.canGenerate = Boolean(generation.canGenerate);
  studioState.generation.selectedCount = Number(generation.selectedCount || 0);
  studioState.generation.progress = Number(generation.progress || 0);
  studioState.generation.status = String(generation.status || "");
  studioState.generation.error = String(generation.error || "");
  syncGenerationPolling();
}

export async function refreshGenerationState() {
  if (studioState.generation.polling) {
    return;
  }
  studioState.generation.polling = true;
  const wasRunning = studioState.generation.running;
  const previousError = studioState.generation.error;
  try {
    const result = await apiGet("generation/status");
    const finished = wasRunning && !result.generation.running;
    const outcomeError = String(result.generation.error || "");
    const outcomeStatus = String(result.generation.status || "");
    applyGenerationState(result.generation);
    studioState.generation.pollErrorShown = false;
    if (finished) {
      if (typeof onGenerationFinishedCallback === "function") {
        await onGenerationFinishedCallback();
      }
      if (outcomeError) {
        showNotice(outcomeError);
      } else if (outcomeStatus) {
        showNotice(outcomeStatus);
      }
    } else if (outcomeError && outcomeError !== previousError) {
      showNotice(outcomeError);
    }
  } catch (error) {
    if (!studioState.generation.pollErrorShown) {
      studioState.generation.pollErrorShown = true;
      showNotice(error.message);
    }
  } finally {
    studioState.generation.polling = false;
  }
}

export function sourceDisplayLabel() {
  if (!studioState.loaded) {
    return t("app.loadingSource");
  }
  return t("app.sourceLabel", {
    source: studioState.source || t("app.defaultSource"),
    config: studioState.config,
    mod: studioState.mod,
  });
}
