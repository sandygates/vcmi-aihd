<script setup>
import { computed, nextTick, ref, watch } from "vue";
import {
  ChevronLeft,
  ChevronRight,
  ListPlus,
  RotateCcw,
  Save,
  ScanSearch,
  Search,
} from "@lucide/vue";
import { t } from "../lib/i18n.js";

const props = defineProps({
  embedded: { type: Boolean, default: false },
  saveStatusText: { type: String, default: "" },
  saveError: { type: Boolean, default: false },
  saveDirty: { type: Boolean, default: false },
  savePathText: { type: String, default: "" },
  selectOptions: { type: Array, default: () => [] },
  selectedValue: { type: [String, Number], default: "" },
  selectDisabled: { type: Boolean, default: true },
  prevDisabled: { type: Boolean, default: true },
  nextDisabled: { type: Boolean, default: true },
  showScan: { type: Boolean, default: true },
  scanDisabled: { type: Boolean, default: false },
  resetDisabled: { type: Boolean, default: true },
  showPattern: { type: Boolean, default: true },
  patternDisabled: { type: Boolean, default: true },
  exportDisabled: { type: Boolean, default: true },
});

const emit = defineEmits([
  "select-change",
  "previous",
  "next",
  "scan",
  "reset",
  "pattern",
  "export",
]);

const searchQuery = ref("");
const listRef = ref(null);

const filteredOptions = computed(() => {
  const q = searchQuery.value.trim().toLocaleLowerCase();
  if (!q) return props.selectOptions;
  return props.selectOptions.filter((opt) =>
    String(opt.label || "").toLocaleLowerCase().includes(q)
  );
});

const countText = computed(() => {
  const total = props.selectOptions.length;
  if (!searchQuery.value.trim()) return String(total);
  return `${filteredOptions.value.length} / ${total}`;
});

const NAV_KEYS = new Set([
  "ArrowUp",
  "ArrowDown",
  "Home",
  "End",
  "PageUp",
  "PageDown",
]);

function onOptionClick(value) {
  emit("select-change", value);
  listRef.value?.focus({ preventScroll: true });
}

function onListKeyDown(event) {
  if (event.altKey || event.ctrlKey || event.metaKey) return;
  const key = event.key;
  if (!NAV_KEYS.has(key)) return;
  const list = filteredOptions.value;
  if (!list.length) return;
  event.preventDefault();
  const currentIndex = list.findIndex((opt) => opt.value === props.selectedValue);
  const pageSize = Math.max(
    1,
    Math.floor((listRef.value?.clientHeight || 320) / 30)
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
  if (target && target.value !== props.selectedValue) {
    emit("select-change", target.value);
  }
}

watch(
  () => props.selectedValue,
  async () => {
    await nextTick();
    const active = listRef.value?.querySelector(".sidebar-list-item.is-active");
    active?.scrollIntoView({ block: "nearest" });
  }
);
</script>

<template>
  <aside class="sidebar-panel" :aria-label="t('listHeading')">
    <header class="panel-header">
      <div class="panel-header-title">
        <h2>{{ t("listHeading") }}</h2>
        <span class="panel-count">{{ countText }}</span>
      </div>
      <span
        id="save-status"
        class="save-status"
        :class="{ 'is-error': saveError, 'is-dirty': saveDirty }"
        :title="savePathText"
        aria-live="polite"
      >
        {{ saveStatusText }}
      </span>
    </header>

    <div class="sidebar-controls">
      <label class="search-field">
        <Search :size="14" aria-hidden="true" />
        <input
          v-model="searchQuery"
          type="search"
          :placeholder="t('searchPlaceholder')"
          :disabled="selectDisabled"
        >
      </label>

      <div class="sidebar-actions">
        <button
          id="export-button"
          class="button button-primary compact"
          type="button"
          :disabled="exportDisabled"
          @click="emit('export')"
        >
          <Save :size="14" aria-hidden="true" />
          <span>{{ t("saveToConfig") }}</span>
        </button>

        <button
          v-show="showScan"
          id="scan-button"
          class="button button-secondary compact"
          type="button"
          :disabled="scanDisabled"
          @click="emit('scan')"
        >
          <ScanSearch :size="14" aria-hidden="true" />
          <span>{{ t("autoScan") }}</span>
        </button>

        <button
          id="reset-button"
          class="button button-secondary compact"
          type="button"
          :disabled="resetDisabled"
          @click="emit('reset')"
        >
          <RotateCcw :size="14" aria-hidden="true" />
          <span>{{ t("reset") }}</span>
        </button>

        <button
          v-show="showPattern"
          id="pattern-button"
          class="button button-secondary compact"
          type="button"
          :disabled="patternDisabled"
          @click="emit('pattern')"
        >
          <ListPlus :size="14" aria-hidden="true" />
          <span>{{ t("patternAll") }}</span>
        </button>

        <div class="navigation-buttons">
          <button
            id="previous-button"
            class="button button-secondary compact"
            type="button"
            :disabled="prevDisabled"
            :title="t('previous')"
            @click="emit('previous')"
          >
            <ChevronLeft :size="14" aria-hidden="true" />
            <span>{{ t("previous") }}</span>
          </button>
          <button
            id="next-button"
            class="button button-secondary compact"
            type="button"
            :disabled="nextDisabled"
            :title="t('next')"
            @click="emit('next')"
          >
            <span>{{ t("next") }}</span>
            <ChevronRight :size="14" aria-hidden="true" />
          </button>
        </div>
      </div>
    </div>

    <div
      ref="listRef"
      class="sidebar-list"
      role="listbox"
      tabindex="0"
      :aria-label="t('listHeading')"
      @keydown="onListKeyDown"
    >
      <div v-if="filteredOptions.length === 0" class="sidebar-list-empty">
        {{ t("emptyList") }}
      </div>
      <button
        v-for="opt in filteredOptions"
        :key="opt.value"
        type="button"
        tabindex="-1"
        role="option"
        class="sidebar-list-item"
        :class="{ 'is-active': opt.value === selectedValue }"
        :aria-selected="String(opt.value === selectedValue)"
        :title="opt.label"
        @click="onOptionClick(opt.value)"
      >
        <span class="sidebar-item-label">{{ opt.label }}</span>
      </button>
    </div>
  </aside>
</template>
