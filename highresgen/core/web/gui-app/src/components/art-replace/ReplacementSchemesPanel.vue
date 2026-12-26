<script setup>
import { computed, nextTick, ref } from "vue";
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

const listRef = ref(null);
const hasSelection = computed(() => Boolean(artReplaceState.selectedMappingName));
const countText = computed(() => {
  if (!artReplaceState.schemeSearch.trim()) {
    return String(artReplaceState.mappings.length);
  }
  return `${filteredMappings.value.length} / ${artReplaceState.mappings.length}`;
});

function scrollActiveSchemeIntoView() {
  const el = listRef.value?.querySelector(".mapping-row.active");
  el?.scrollIntoView({ block: "nearest" });
}

function selectMapping(name) {
  artReplaceState.selectedMappingName = name;
  void loadMappingData(name, true);
  nextTick(scrollActiveSchemeIntoView);
}

function onRowClick(name) {
  selectMapping(name);
  listRef.value?.focus({ preventScroll: true });
}

const NAV_KEYS = new Set([
  "ArrowUp",
  "ArrowDown",
  "Home",
  "End",
  "PageUp",
  "PageDown",
]);

function onListKeyDown(event) {
  if (event.altKey || event.ctrlKey || event.metaKey) return;
  const key = event.key;
  if (!NAV_KEYS.has(key)) return;
  const list = filteredMappings.value;
  if (!list.length) return;
  event.preventDefault();
  const currentIndex = list.findIndex(
    (item) => item.name === artReplaceState.selectedMappingName
  );
  const pageSize = Math.max(
    1,
    Math.floor((listRef.value?.clientHeight || 320) / 34)
  );
  let nextIndex;
  if (currentIndex < 0) {
    nextIndex = key === "ArrowUp" || key === "End" ? list.length - 1 : 0;
  } else if (key === "ArrowUp") {
    nextIndex = Math.max(0, currentIndex - 1);
  } else if (key === "ArrowDown") {
    nextIndex = Math.min(list.length - 1, currentIndex + 1);
  } else if (key === "Home") {
    nextIndex = 0;
  } else if (key === "End") {
    nextIndex = list.length - 1;
  } else if (key === "PageUp") {
    nextIndex = Math.max(0, currentIndex - pageSize);
  } else {
    nextIndex = Math.min(list.length - 1, currentIndex + pageSize);
  }
  const target = list[nextIndex];
  if (target && target.name !== artReplaceState.selectedMappingName) {
    selectMapping(target.name);
  } else {
    scrollActiveSchemeIntoView();
  }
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

    <div
      ref="listRef"
      class="mapping-list"
      tabindex="0"
      @keydown="onListKeyDown"
    >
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
        tabindex="-1"
        class="mapping-row"
        :class="{ active: mapping.name === artReplaceState.selectedMappingName }"
        :title="mapping.path || mapping.name"
        @click="onRowClick(mapping.name)"
      >
        <span class="mapping-name">{{ mapping.name }}</span>
        <span class="mapping-meta">{{ t("mapping.pairCount", { count: Number(mapping.pairCount || 0) }) }}</span>
      </button>
    </div>
  </StudioPanel>
</template>
