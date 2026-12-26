<script setup>
import { computed } from "vue";
import { SlidersHorizontal } from "@lucide/vue";
import { t } from "../../lib/i18n.js";
import {
  artworkState,
  formatDuplicateDiffMeta,
  formatPreviewDetailLine,
  getAnyResource,
} from "../../stores/artworkStore.js";
import { openImageProcessTab } from "../../stores/imageProcessStore.js";
import StudioPanel from "../common/StudioPanel.vue";
import AiConfigSection from "./AiConfigSection.vue";

const currentResource = computed(() => {
  void artworkState.filesVersion;
  if (artworkState.preview.multiple || !artworkState.preview.id) {
    return null;
  }
  return getAnyResource(artworkState.preview.id);
});

const previewName = computed(() => {
  if (artworkState.preview.multiple) {
    const count =
      artworkState.preview.multiCount || artworkState.selectedRowIds.size;
    return t("preview.multiSelectedName", { count });
  }
  if (!artworkState.preview.id) {
    return t("preview.noneSelected");
  }
  return (
    artworkState.preview.detail?.name
    || currentResource.value?.fileName
    || artworkState.preview.id
  );
});

const propertiesSubtle = computed(() => {
  if (artworkState.preview.multiple) {
    const count =
      artworkState.preview.multiCount || artworkState.selectedRowIds.size;
    return t("preview.multiSelectedName", { count });
  }
  if (!artworkState.preview.id) {
    return "";
  }
  return previewName.value;
});

const previewPath = computed(() => {
  if (artworkState.preview.multiple) {
    const total =
      artworkState.preview.multiCount || artworkState.selectedRowIds.size;
    const subSelected = artworkState.preview.multiSelectedIds.size;
    if (subSelected > 0) {
      return t("preview.multiSubSelectedPath", {
        selected: subSelected,
        total,
      });
    }
    return t("preview.multiSelectedPath", { count: total });
  }
  if (!artworkState.preview.id) {
    return "";
  }
  return artworkState.preview.detail?.path || currentResource.value?.path || "";
});

const previewDetail = computed(() => {
  if (artworkState.preview.multiple) {
    return t("preview.multiSelectedDetail");
  }
  if (!artworkState.preview.id) {
    return "";
  }
  if (artworkState.preview.error) {
    return artworkState.preview.error;
  }
  if (artworkState.preview.detail) {
    return formatPreviewDetailLine(artworkState.preview.detail);
  }
  return t("preview.loadingInfo");
});

const previewSource = computed(() => {
  if (artworkState.preview.multiple || !artworkState.preview.id) {
    return "";
  }
  const detail = artworkState.preview.detail;
  const res = currentResource.value;
  if (detail?.duplicate || res?.duplicate) {
    const conflictPath = detail?.conflictPath || res?.conflictPath || "";
    const diffLevel = detail?.diffLevel || res?.diffLevel || "";
    const diffLabel = diffLevel ? formatDuplicateDiffMeta(diffLevel).label : "";
    const parts = [];
    if (diffLabel && diffLabel !== "-" && diffLabel !== "…") {
      parts.push(t("properties.diffLevelLabel", { level: diffLabel }));
    }
    if (conflictPath) {
      parts.push(t("properties.conflictPathLabel", { path: conflictPath }));
    }
    return parts.join(" | ");
  }
  if (detail) {
    return detail.sourcePath
      ? `${detail.sourcePath} | ${detail.sourceEntry || "-"}${
        detail.reference ? ` | ${detail.reference}` : ""
      }`
      : detail.reference || "";
  }
  return res?.sourcePath
    ? `${res.sourcePath} | ${res.sourceEntry || "-"}`
    : "";
});

function openDirectImageProcess() {
  const path = previewPath.value || currentResource.value?.sourceEntry || "";
  if (!path) return;
  openImageProcessTab({
    sourcePath: path,
    targetPath: path,
    title: previewName.value || path,
  });
}
</script>

<template>
  <StudioPanel
    panel-class="properties-panel"
    :title="t('properties.heading')"
    :subtle="propertiesSubtle"
    :aria-label="t('properties.heading')"
  >
    <div class="properties-body">
      <div class="preview-meta">
        <div class="preview-meta-head-row">
          <strong id="preview-name">{{ previewName }}</strong>
          <button
            v-if="currentResource && !currentResource.duplicate && previewPath"
            class="button secondary compact"
            type="button"
            :title="t('imageProcess.openForResourceTitle')"
            @click="openDirectImageProcess"
          >
            <SlidersHorizontal :size="12" />
            <span>{{ t("imageProcess.openForResourceBtn") }}</span>
          </button>
        </div>
        <span id="preview-path">{{ previewPath }}</span>
        <span id="preview-detail">{{ previewDetail }}</span>
        <span id="preview-source">{{ previewSource }}</span>
      </div>
      <AiConfigSection v-if="!currentResource?.duplicate" />
    </div>
  </StudioPanel>
</template>
