<script setup>
import { computed } from "vue";
import { FolderOpen, Pencil, Plus, Trash2, Waypoints } from "@lucide/vue";
import { t } from "../../lib/i18n.js";
import {
  artReplaceState,
  deleteSelectedMapping,
  filteredMappings,
  loadMappingData,
  openContourEditor,
  openDefPairingEditor,
  showCreateMappingDialog,
} from "../../stores/artReplaceStore.js";
import StudioPanel from "../common/StudioPanel.vue";
import SearchBox from "../common/SearchBox.vue";

const hasSelection = computed(() => Boolean(artReplaceState.selectedMappingName));
const countText = computed(() => {
  if (!artReplaceState.schemeSearch.trim()) {
    return String(artReplaceState.mappings.length);
  }
  return `${filteredMappings.value.length} / ${artReplaceState.mappings.length}`;
});

function selectMapping(name) {
  artReplaceState.selectedMappingName = name;
  void loadMappingData(name, true);
}
</script>

<template>
  <StudioPanel
    tag="aside"
    panel-class="mapping-config-panel"
    :title="t('mapping.heading')"
    :count="countText"
  >
    <template #controls>
      <div class="panel-controls mapping-config-controls">
        <SearchBox
          v-model="artReplaceState.schemeSearch"
          input-id="mapping-scheme-search"
          min-width="140px"
          box-class="mapping-scheme-search"
          :placeholder="t('mapping.schemeSearchPlaceholder')"
        />
        <div class="panel-toolbar mapping-config-toolbar">
          <button
            class="button compact"
            type="button"
            @click="showCreateMappingDialog"
          >
            <Plus class="button-icon" />
            <span>{{ t("mapping.add") }}</span>
          </button>
          <button
            class="button compact"
            type="button"
            :disabled="!hasSelection"
            @click="loadMappingData(artReplaceState.selectedMappingName, true)"
          >
            <FolderOpen class="button-icon" />
            <span>{{ t("mapping.load") }}</span>
          </button>
          <button
            class="button compact"
            type="button"
            :disabled="!hasSelection"
            :title="t('mapping.editTitle')"
            @click="openDefPairingEditor"
          >
            <Pencil class="button-icon" />
            <span>{{ t("mapping.edit") }}</span>
          </button>
          <button
            class="button compact"
            type="button"
            :disabled="!hasSelection"
            :title="t('mapping.contourTitle')"
            @click="openContourEditor"
          >
            <Waypoints class="button-icon" />
            <span>{{ t("mapping.contour") }}</span>
          </button>
          <button
            class="button compact danger"
            type="button"
            :disabled="!hasSelection"
            @click="deleteSelectedMapping"
          >
            <Trash2 class="button-icon" />
            <span>{{ t("mapping.delete") }}</span>
          </button>
        </div>
      </div>
    </template>

    <div class="mapping-list">
      <div v-if="!artReplaceState.mappings.length" class="empty-state">
        {{ t("mapping.emptyList") }}
      </div>
      <div v-else-if="!filteredMappings.length" class="empty-state">
        {{ t("mapping.emptySearchList") }}
      </div>
      <button
        v-for="mapping in filteredMappings"
        :key="mapping.name"
        type="button"
        class="mapping-row"
        :class="{ active: mapping.name === artReplaceState.selectedMappingName }"
        :title="mapping.path || mapping.name"
        @click="selectMapping(mapping.name)"
      >
        <span class="mapping-name">{{ mapping.name }}</span>
        <span class="mapping-meta">{{ t("mapping.pairCount", { count: Number(mapping.pairCount || 0) }) }}</span>
      </button>
    </div>
  </StudioPanel>
</template>
