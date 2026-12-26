<script setup>
import { computed, onBeforeUnmount, onMounted, ref } from "vue";
import { t } from "../../lib/i18n.js";
import { sourceDisplayLabel } from "../../stores/studioStore.js";
import {
  activateDynamicTab,
  isFixedTabId,
  reloadDynamicTab,
  requestCloseTabs,
  shellTabsState,
  switchToTabId,
  tabKindLabel,
} from "../../stores/shellTabsStore.js";
import ContextMenu from "../common/ContextMenu.vue";

const stripRef = ref(null);
const overflowOpen = ref(false);
const tabMenu = ref({ open: false, x: 0, y: 0, tabId: null });
const brandIconUrl = `${import.meta.env.BASE_URL}favicon.png`;

const hasDynamicTabs = computed(() => shellTabsState.dynamicTabs.length > 0);
const activeFixed = computed(() => (
  isFixedTabId(shellTabsState.activeTabId) ? shellTabsState.activeTabId : null
));

function tabTooltip(tab, index) {
  const shortcut = index < 6 ? ` · Alt+${index + 4}` : "";
  return t("tabs.tabTooltip", {
    kind: tabKindLabel(tab.kind),
    title: tab.title,
    subtitle: tab.subtitle ? ` ${tab.subtitle}` : "",
    dirty: tab.dirty ? t("tabs.tabDirtySuffix") : "",
    shortcut,
  });
}

function dotColor(kind) {
  if (kind === "def-pairing") return "#1f6f68";
  if (kind === "contour") return "#b97318";
  if (kind === "animation-mapping") return "#5b5bd6";
  if (kind === "image-process") return "#2563eb";
  return "#c0483a";
}

function onStripWheel(event) {
  if (stripRef.value && Math.abs(event.deltaY) > Math.abs(event.deltaX)) {
    stripRef.value.scrollLeft += event.deltaY;
  }
}

function openContextMenu(tab, event) {
  event.preventDefault();
  overflowOpen.value = false;
  tabMenu.value = {
    open: true,
    x: event.clientX,
    y: event.clientY,
    tabId: tab.id,
  };
}

const contextMenuItems = computed(() => {
  const tabId = tabMenu.value.tabId;
  if (!tabId) return [];
  const index = shellTabsState.dynamicTabs.findIndex((tab) => tab.id === tabId);
  if (index < 0) return [];
  return [
    {
      key: "close",
      label: t("tabs.contextClose"),
      action: () => requestCloseTabs([tabId], t("tabs.contextClose")),
    },
    {
      key: "close-others",
      label: t("tabs.contextCloseOthers"),
      action: () => requestCloseTabs(
        shellTabsState.dynamicTabs.filter((tab) => tab.id !== tabId).map((tab) => tab.id),
        t("tabs.contextCloseOthers")
      ),
    },
    {
      key: "close-right",
      label: t("tabs.contextCloseRight"),
      action: () => requestCloseTabs(
        shellTabsState.dynamicTabs.slice(index + 1).map((tab) => tab.id),
        t("tabs.contextCloseRight")
      ),
    },
    {
      key: "close-all",
      label: t("tabs.contextCloseAll"),
      danger: true,
      action: () => requestCloseTabs(
        shellTabsState.dynamicTabs.map((tab) => tab.id),
        t("tabs.contextCloseAll")
      ),
    },
    { key: "sep", type: "separator" },
    {
      key: "reload",
      label: t("tabs.contextReload"),
      action: () => reloadDynamicTab(tabId),
    },
  ];
});

function closeCleanTabs() {
  overflowOpen.value = false;
  requestCloseTabs(
    shellTabsState.dynamicTabs.filter((tab) => !tab.dirty).map((tab) => tab.id),
    t("tabs.closeClean")
  );
}

function closeAllTabs() {
  overflowOpen.value = false;
  requestCloseTabs(
    shellTabsState.dynamicTabs.map((tab) => tab.id),
    t("tabs.closeAll")
  );
}

function onDocumentClick(event) {
  if (!event.target.closest("#dynamic-tab-controls")) {
    overflowOpen.value = false;
  }
}

onMounted(() => {
  document.addEventListener("click", onDocumentClick);
});

onBeforeUnmount(() => {
  document.removeEventListener("click", onDocumentClick);
});
</script>

<template>
  <header class="app-header">
    <nav
      class="main-tabs"
      role="tablist"
      :aria-label="t('app.mainPagesAria')"
      aria-orientation="horizontal"
    >
      <button
        class="main-tab"
        :class="{ active: activeFixed === 'resources' }"
        type="button"
        role="tab"
        :aria-selected="String(activeFixed === 'resources')"
        :title="t('app.tabResourcesTitle')"
        @click="switchToTabId('resources')"
      >
        {{ t("app.tabResources") }}
      </button>
      <button
        class="main-tab"
        :class="{ active: activeFixed === 'mapping' }"
        type="button"
        role="tab"
        :aria-selected="String(activeFixed === 'mapping')"
        :title="t('app.tabMappingTitle')"
        @click="switchToTabId('mapping')"
      >
        {{ t("app.tabMapping") }}
      </button>
      <button
        class="main-tab"
        :class="{ active: activeFixed === 'processing' }"
        type="button"
        role="tab"
        :aria-selected="String(activeFixed === 'processing')"
        :title="t('app.tabProcessingTitle')"
        @click="switchToTabId('processing')"
      >
        {{ t("app.tabProcessing") }}
      </button>
    </nav>

    <div v-if="hasDynamicTabs" class="shell-tab-divider" aria-hidden="true" />

    <div
      ref="stripRef"
      class="dynamic-tab-strip"
      role="tablist"
      :aria-label="t('app.openEditorsAria')"
      @wheel.passive="onStripWheel"
    >
      <div
        v-for="(tab, index) in shellTabsState.dynamicTabs"
        :key="tab.id"
        class="dynamic-tab"
        :class="{ active: tab.id === shellTabsState.activeTabId }"
        :data-kind="tab.kind"
        role="tab"
        tabindex="0"
        :aria-selected="String(tab.id === shellTabsState.activeTabId)"
        :title="tabTooltip(tab, index)"
        @click="activateDynamicTab(tab.id)"
        @keydown.enter.prevent="activateDynamicTab(tab.id)"
        @keydown.space.prevent="activateDynamicTab(tab.id)"
        @mousedown.middle.prevent="requestCloseTabs([tab.id], t('tabs.closeTabAction', { title: tab.title }))"
        @contextmenu="openContextMenu(tab, $event)"
      >
        <span class="dynamic-tab-dot" />
        <span class="dynamic-tab-badge">{{ tabKindLabel(tab.kind) }}</span>
        <span class="dynamic-tab-label">
          <span class="dynamic-tab-title">{{ tab.title }}</span>
          <span v-if="tab.subtitle" class="dynamic-tab-subtitle">{{ tab.subtitle }}</span>
        </span>
        <span
          v-if="tab.dirty"
          class="dynamic-tab-dirty"
          :title="t('tabs.dirtyIndicatorTitle')"
        />
        <button
          type="button"
          class="dynamic-tab-close"
          :title="t('tabs.closeTabTitle', { title: tab.title })"
          :aria-label="t('tabs.closeTabAria', { title: tab.title })"
          @click.stop="requestCloseTabs([tab.id], t('tabs.closeTabAction', { title: tab.title }))"
        >
          ×
        </button>
      </div>
    </div>

    <div v-if="hasDynamicTabs" id="dynamic-tab-controls" class="dynamic-tab-controls">
      <button
        class="dynamic-tab-overflow-btn"
        type="button"
        aria-haspopup="menu"
        :aria-expanded="String(overflowOpen)"
        :title="t('tabs.overflowTitle')"
        @click.stop="overflowOpen = !overflowOpen"
      >
        <span>{{ shellTabsState.dynamicTabs.length }}</span>
        <span class="dynamic-tab-caret" aria-hidden="true">▾</span>
      </button>
      <div v-if="overflowOpen" class="dynamic-tab-overflow-menu" role="menu">
        <div class="dynamic-tab-overflow-header">
          <strong>{{ t("tabs.overflowHeader") }}</strong>
          <span>{{ t("tabs.overflowHint") }}</span>
        </div>
        <div class="dynamic-tab-overflow-list">
          <div
            v-for="tab in shellTabsState.dynamicTabs"
            :key="tab.id"
            class="dynamic-tab-overflow-item"
            :class="{ active: tab.id === shellTabsState.activeTabId }"
            @click="overflowOpen = false; activateDynamicTab(tab.id)"
          >
            <span class="dynamic-tab-dot" :style="{ background: dotColor(tab.kind) }" />
            <span class="item-label">
              {{ tabKindLabel(tab.kind) }} · {{ tab.title }}{{ tab.subtitle ? ` ${tab.subtitle}` : "" }}
            </span>
            <span v-if="tab.dirty" class="dynamic-tab-dirty" />
            <button
              type="button"
              class="dynamic-tab-close"
              @click.stop="overflowOpen = false; requestCloseTabs([tab.id], t('tabs.closeTabAction', { title: tab.title }))"
            >
              ×
            </button>
          </div>
        </div>
        <div class="dynamic-tab-overflow-footer">
          <button type="button" @click="closeCleanTabs">{{ t("tabs.closeClean") }}</button>
          <button type="button" class="danger-text" @click="closeAllTabs">{{ t("tabs.closeAll") }}</button>
        </div>
      </div>
    </div>

    <div class="brand">
      <img class="brand-icon" :src="brandIconUrl" alt="" width="18" height="18" aria-hidden="true">
      <strong>AIHD</strong>
      <span>{{ sourceDisplayLabel() }}</span>
    </div>

    <ContextMenu
      :open="tabMenu.open"
      :x="tabMenu.x"
      :y="tabMenu.y"
      :items="contextMenuItems"
      @close="tabMenu.open = false"
    />
  </header>
</template>
