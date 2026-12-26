<script setup>
import { computed, nextTick, onBeforeUnmount, onMounted, ref, watch } from "vue";
import { Folder, FolderRoot, X } from "@lucide/vue";
import { t } from "../../lib/i18n.js";
import {
  artworkState,
  closeMoveResourcesModal,
  getMovableCategoryNodes,
  moveResourcesToCategoryNode,
} from "../../stores/artworkStore.js";

const searchInputRef = ref(null);
const search = ref("");
const selectedNodeId = ref("");
const busy = ref(false);
const errorText = ref("");

const open = computed(() => artworkState.moveResourcesDialog.open);
const targetIds = computed(() => artworkState.moveResourcesDialog.ids || []);

const allCategories = computed(() => {
  if (!open.value) return [];
  return getMovableCategoryNodes();
});

const filteredCategories = computed(() => {
  const query = search.value.trim().toLocaleLowerCase();
  if (!query) {
    return allCategories.value;
  }
  return allCategories.value.filter(
    (entry) =>
      entry.name.toLocaleLowerCase().includes(query)
      || entry.fullPath.toLocaleLowerCase().includes(query)
  );
});

const selectedCategory = computed(
  () =>
    filteredCategories.value.find((entry) => entry.id === selectedNodeId.value)
    || allCategories.value.find((entry) => entry.id === selectedNodeId.value)
    || null
);

watch(open, (isOpen) => {
  if (!isOpen) return;
  search.value = "";
  errorText.value = "";
  busy.value = false;
  const categories = getMovableCategoryNodes();
  const initial =
    categories.find((entry) => entry.id !== artworkState.selectedNodeId)
    || categories[0]
    || null;
  selectedNodeId.value = initial ? initial.id : "";
  nextTick(() => {
    searchInputRef.value?.focus();
    searchInputRef.value?.select();
  });
});

watch(filteredCategories, (list) => {
  if (!open.value) return;
  if (list.length && !list.some((entry) => entry.id === selectedNodeId.value)) {
    selectedNodeId.value = list[0].id;
  }
});

function close() {
  if (busy.value) return;
  closeMoveResourcesModal();
}

async function confirmMove(entry = null) {
  const chosen = entry || selectedCategory.value;
  if (!chosen || busy.value || !targetIds.value.length) return;
  busy.value = true;
  errorText.value = "";
  try {
    await moveResourcesToCategoryNode(targetIds.value, chosen.node, {
      rethrow: true,
    });
    closeMoveResourcesModal();
  } catch (error) {
    errorText.value = error?.message || String(error);
  } finally {
    busy.value = false;
  }
}

function onKeyDown(event) {
  if (!open.value) return;
  if (event.key === "Escape") {
    event.preventDefault();
    event.stopImmediatePropagation();
    close();
    return;
  }
  if (event.key === "ArrowDown" || event.key === "ArrowUp") {
    const list = filteredCategories.value;
    if (!list.length) return;
    event.preventDefault();
    const idx = list.findIndex((entry) => entry.id === selectedNodeId.value);
    const nextIdx =
      event.key === "ArrowDown"
        ? Math.min(list.length - 1, idx < 0 ? 0 : idx + 1)
        : Math.max(0, idx < 0 ? 0 : idx - 1);
    selectedNodeId.value = list[nextIdx].id;
  }
}

onMounted(() => {
  document.addEventListener("keydown", onKeyDown, true);
});

onBeforeUnmount(() => {
  document.removeEventListener("keydown", onKeyDown, true);
});
</script>

<template>
  <div
    v-if="open"
    class="modal-backdrop"
    @mousedown.self="close"
  >
    <form
      class="modal-dialog move-category-modal"
      role="dialog"
      aria-modal="true"
      :aria-label="t('files.moveDialogTitle')"
      @submit.prevent="confirmMove()"
    >
      <header>
        <strong>{{ t("files.moveDialogTitle") }}</strong>
        <button
          class="icon-button"
          type="button"
          :title="t('common.close')"
          :aria-label="t('common.close')"
          :disabled="busy"
          @click="close"
        >
          <X class="button-icon" :size="14" aria-hidden="true" />
        </button>
      </header>

      <p class="modal-copy">
        {{ t("files.moveDialogMessage", { count: targetIds.length }) }}
      </p>

      <label class="modal-field">
        <span>{{ t("files.moveDialogSearchLabel") }}</span>
        <input
          ref="searchInputRef"
          v-model="search"
          type="text"
          :placeholder="t('files.moveDialogSearchPlaceholder')"
          autocomplete="off"
          :disabled="busy"
        >
      </label>

      <div
        class="move-category-list"
        role="listbox"
        :aria-label="t('tree.heading')"
      >
        <div v-if="!filteredCategories.length" class="empty-state">
          {{ t("tree.emptySearch") }}
        </div>
        <button
          v-for="entry in filteredCategories"
          :key="entry.id"
          type="button"
          class="move-category-item"
          :class="{
            active: entry.id === selectedNodeId,
            'is-current': entry.id === artworkState.selectedNodeId,
            'is-builtin': entry.configuredRoot,
          }"
          role="option"
          :aria-selected="String(entry.id === selectedNodeId)"
          :style="{ paddingLeft: `${8 + (search.trim() ? 0 : entry.depth * 14)}px` }"
          :title="entry.fullPath"
          :disabled="busy"
          @click="selectedNodeId = entry.id"
          @dblclick="confirmMove(entry)"
        >
          <FolderRoot
            v-if="entry.configuredRoot"
            class="button-icon"
            :size="14"
            aria-hidden="true"
          />
          <Folder
            v-else
            class="button-icon"
            :size="14"
            aria-hidden="true"
          />
          <span class="move-category-name">
            {{ search.trim() ? entry.fullPath : entry.name }}
          </span>
          <span class="move-category-count">{{ entry.totalCount }}</span>
        </button>
      </div>

      <span v-if="errorText" class="modal-error">{{ errorText }}</span>

      <footer>
        <button
          class="button"
          type="button"
          :disabled="busy"
          @click="close"
        >
          {{ t("common.cancel") }}
        </button>
        <button
          class="button primary"
          type="submit"
          :disabled="busy || !selectedCategory"
        >
          {{ busy ? t("files.moveDialogBusy") : t("files.moveDialogConfirm") }}
        </button>
      </footer>
    </form>
  </div>
</template>
