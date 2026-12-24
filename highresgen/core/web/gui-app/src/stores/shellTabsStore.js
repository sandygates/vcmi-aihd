import { reactive } from "vue";
import { t, getLang } from "../lib/i18n.js";
import { mountNativeEditor } from "../lib/nativeEditors.js";
import { studioState, showTemporaryNotice } from "./studioStore.js";

const MAX_DYNAMIC_TABS = 8;
const SESSION_STORAGE_PREFIX = "vcmiHighres.shellTabs.v1:";

export function tabKindLabel(kind) {
  const key = `tabs.kind.${kind}`;
  const translated = t(key);
  return translated === key ? kind : translated;
}

export const shellTabsState = reactive({
  activeTabId: studioState.activeFixedTab || "resources",
  dynamicTabs: [],
  pendingClose: null,
  dirtyMessage: "",
  initialized: false,
});

let mruStack = [shellTabsState.activeTabId];
let callbacks = null;
let paneHostEl = null;

function sessionKey() {
  const mod = studioState.mod || "data";
  const config = studioState.config || "Real-ESRGAN";
  return `${SESSION_STORAGE_PREFIX}${mod}:${config}`;
}

function persistTabsToSession() {
  if (!shellTabsState.initialized) return;
  try {
    const payload = {
      activeTabId: shellTabsState.activeTabId,
      tabs: shellTabsState.dynamicTabs.map((tab) => ({
        id: tab.id,
        kind: tab.kind,
        key: tab.key,
        title: tab.title,
        subtitle: tab.subtitle,
        params: tab.params,
        openerTabId: tab.openerTabId,
      })),
    };
    sessionStorage.setItem(sessionKey(), JSON.stringify(payload));
  } catch {
    // Ignore storage failures.
  }
}

function pushMru(tabId) {
  mruStack = mruStack.filter((id) => id !== tabId);
  mruStack.push(tabId);
}

export function isFixedTabId(tabId) {
  return tabId === "resources" || tabId === "mapping";
}

export function isDynamicTabActive() {
  return !isFixedTabId(shellTabsState.activeTabId);
}

function findTab(tabId) {
  return shellTabsState.dynamicTabs.find((tab) => tab.id === tabId) || null;
}

export function setDynamicPaneHost(el) {
  paneHostEl = el;
  for (const tab of shellTabsState.dynamicTabs) {
    if (tab.paneEl && paneHostEl && tab.paneEl.parentElement !== paneHostEl) {
      paneHostEl.append(tab.paneEl);
    }
  }
}

async function mountTabIfNeeded(tab) {
  if (tab.mounted || tab.mounting || !paneHostEl) {
    return;
  }
  tab.mounting = true;
  if (!tab.paneEl) {
    const pane = document.createElement("div");
    pane.className = "dynamic-tab-pane";
    pane.dataset.tabId = tab.id;
    pane.hidden = tab.id !== shellTabsState.activeTabId;
    paneHostEl.append(pane);
    tab.paneEl = pane;
  }

  const loading = document.createElement("div");
  loading.className = "dynamic-tab-loading";
  loading.textContent = t("tabs.loadingTab", {
    kind: tabKindLabel(tab.kind),
    title: tab.title,
  });
  tab.paneEl.replaceChildren(loading);

  try {
    const controller = await mountNativeEditor(tab.kind, tab.paneEl, {
      tabId: tab.id,
      title: tab.title,
      params: { ...tab.params },
      isActive: () => shellTabsState.activeTabId === tab.id,
      openDynamicTab(options) {
        return openDynamicTab({ ...options, openerTabId: tab.id });
      },
      jumpToResource(target) {
        callbacks?.onJumpToResource?.(target);
      },
      setMeta(patch) {
        if (!patch || typeof patch !== "object") return;
        let changed = false;
        if (typeof patch.title === "string" && patch.title && patch.title !== tab.title) {
          tab.title = patch.title;
          changed = true;
        }
        if (typeof patch.subtitle === "string" && patch.subtitle !== tab.subtitle) {
          tab.subtitle = patch.subtitle;
          changed = true;
        }
        if (typeof patch.dirty === "boolean" && patch.dirty !== tab.dirty) {
          tab.dirty = patch.dirty;
          changed = true;
        }
        if (changed) {
          persistTabsToSession();
        }
      },
      notifyDataChanged(event) {
        markRelatedStale(event, tab.id);
      },
      closeSelf() {
        requestCloseTabs([tab.id], t("tabs.closeTabAction", { title: tab.title }));
      },
    });
    if (!findTab(tab.id)) {
      controller?.unmount?.();
      tab.paneEl?.remove();
      return;
    }
    tab.controller = controller;
    tab.mounted = true;
    tab.mounting = false;
    if (shellTabsState.activeTabId === tab.id) {
      controller?.activate?.({ stale: false });
    }
  } catch (error) {
    tab.mounting = false;
    if (!findTab(tab.id)) return;
    const errBox = document.createElement("div");
    errBox.className = "dynamic-tab-error";
    const msg = document.createElement("div");
    msg.textContent = t("tabs.loadFailed", { error: error?.message || String(error) });
    const retry = document.createElement("button");
    retry.type = "button";
    retry.className = "button secondary compact";
    retry.textContent = t("common.retry");
    retry.addEventListener("click", () => {
      tab.mounted = false;
      void mountTabIfNeeded(tab);
    });
    errBox.append(msg, retry);
    tab.paneEl.replaceChildren(errBox);
  }
}

export function openDynamicTab({
  kind,
  key,
  title,
  subtitle = "",
  params = {},
  openerTabId = shellTabsState.activeTabId,
}) {
  const existing = shellTabsState.dynamicTabs.find((tab) => tab.key === key);
  if (existing) {
    existing.params = { ...existing.params, ...params };
    if (subtitle) existing.subtitle = subtitle;
    activateDynamicTab(existing.id);
    if (existing.mounted) {
      existing.controller?.updateParams?.(existing.params);
    }
    persistTabsToSession();
    return existing;
  }

  if (shellTabsState.dynamicTabs.length >= MAX_DYNAMIC_TABS) {
    const oldestClean = shellTabsState.dynamicTabs.find((tab) => !tab.dirty);
    if (oldestClean) {
      forceCloseTab(oldestClean.id, true);
      showTemporaryNotice(
        t("tabs.limitClosedOldest", { max: MAX_DYNAMIC_TABS, title: oldestClean.title })
      );
    } else {
      showTemporaryNotice(t("tabs.limitAllDirty", { max: MAX_DYNAMIC_TABS }));
      return null;
    }
  }

  const tab = reactive({
    id: `dyn_${Date.now()}_${Math.random().toString(36).slice(2, 6)}`,
    kind,
    key,
    title: title || tabKindLabel(kind),
    subtitle,
    params: { ...params },
    dirty: false,
    stale: false,
    staleScopes: new Set(),
    openerTabId,
    mounted: false,
    mounting: false,
    paneEl: null,
    controller: null,
  });
  shellTabsState.dynamicTabs.push(tab);
  activateDynamicTab(tab.id);
  persistTabsToSession();
  return tab;
}

function deactivateCurrentDynamicTab() {
  if (!isFixedTabId(shellTabsState.activeTabId)) {
    const current = findTab(shellTabsState.activeTabId);
    if (current?.mounted) {
      current.controller?.deactivate?.();
    }
  }
}

export function notifyFixedTabActivated(fixedName) {
  deactivateCurrentDynamicTab();
  shellTabsState.activeTabId = fixedName;
  studioState.activeFixedTab = fixedName;
  pushMru(fixedName);
  for (const tab of shellTabsState.dynamicTabs) {
    if (tab.paneEl) tab.paneEl.hidden = true;
  }
  persistTabsToSession();
}

export function activateDynamicTab(tabId) {
  const tab = findTab(tabId);
  if (!tab) return;
  if (shellTabsState.activeTabId !== tabId) {
    if (isFixedTabId(shellTabsState.activeTabId)) {
      callbacks?.onDeactivateFixed?.(shellTabsState.activeTabId);
    } else {
      deactivateCurrentDynamicTab();
    }
  }

  shellTabsState.activeTabId = tabId;
  pushMru(tabId);

  for (const item of shellTabsState.dynamicTabs) {
    if (item.paneEl) item.paneEl.hidden = item.id !== tabId;
  }
  persistTabsToSession();

  if (!tab.mounted) {
    void mountTabIfNeeded(tab);
  } else {
    const wasStale = tab.stale;
    const scopes = Array.from(tab.staleScopes);
    tab.stale = false;
    tab.staleScopes.clear();
    tab.controller?.activate?.({ stale: wasStale, scopes });
  }
}

function pickFallbackTab(closedTab) {
  const alive = new Set([
    "resources",
    "mapping",
    ...shellTabsState.dynamicTabs.map((tab) => tab.id),
  ]);
  if (closedTab?.openerTabId && alive.has(closedTab.openerTabId)) {
    return closedTab.openerTabId;
  }
  for (let index = mruStack.length - 1; index >= 0; index -= 1) {
    const candidate = mruStack[index];
    if (alive.has(candidate)) {
      return candidate;
    }
  }
  return "resources";
}

export function switchToTabId(tabId) {
  if (isFixedTabId(tabId)) {
    callbacks?.onActivateFixed?.(tabId);
  } else {
    activateDynamicTab(tabId);
  }
}

function forceCloseTab(tabId, silent = false) {
  const index = shellTabsState.dynamicTabs.findIndex((tab) => tab.id === tabId);
  if (index < 0) return;
  const [removed] = shellTabsState.dynamicTabs.splice(index, 1);
  mruStack = mruStack.filter((id) => id !== tabId);

  try {
    removed.controller?.unmount?.();
  } catch {
    // Ignore cleanup errors.
  }
  removed.paneEl?.remove();
  removed.paneEl = null;
  removed.controller = null;

  if (!silent && shellTabsState.activeTabId === tabId) {
    switchToTabId(pickFallbackTab(removed));
  } else if (!silent) {
    persistTabsToSession();
  }
}

export function requestCloseTabs(tabIds, label = "") {
  const targets = shellTabsState.dynamicTabs.filter((tab) => tabIds.includes(tab.id));
  if (!targets.length) return;
  const dirtyTargets = targets.filter((tab) => tab.dirty);
  if (!dirtyTargets.length) {
    const activeTarget = targets.find((tab) => tab.id === shellTabsState.activeTabId) || null;
    for (const tab of targets) {
      forceCloseTab(tab.id, true);
    }
    if (activeTarget) {
      switchToTabId(pickFallbackTab(activeTarget));
    } else {
      persistTabsToSession();
    }
    return;
  }

  shellTabsState.pendingClose = { tabIds: targets.map((tab) => tab.id), label };
  const sep = getLang() === "zh-CN" ? "、" : ", ";
  shellTabsState.dirtyMessage = dirtyTargets.length === 1
    ? t("tabs.dirtySingleMessage", {
      kind: tabKindLabel(dirtyTargets[0].kind),
      title: dirtyTargets[0].title,
    })
    : t("tabs.dirtyMultiMessage", {
      count: dirtyTargets.length,
      names: dirtyTargets.map((tab) => tab.title).join(sep),
    });
}

export async function resolveDirtyClose(mode) {
  const pending = shellTabsState.pendingClose;
  shellTabsState.pendingClose = null;
  shellTabsState.dirtyMessage = "";
  if (!pending || mode === "cancel") {
    return;
  }
  const targets = shellTabsState.dynamicTabs.filter((tab) => pending.tabIds.includes(tab.id));
  if (mode === "save") {
    for (const tab of targets) {
      if (tab.dirty && tab.controller?.save) {
        const ok = await tab.controller.save();
        if (ok === false) {
          showTemporaryNotice(t("tabs.saveFailedCancelClose", { title: tab.title }));
          return;
        }
      }
    }
  }
  const activeTarget = targets.find((tab) => tab.id === shellTabsState.activeTabId) || null;
  for (const tab of targets) {
    forceCloseTab(tab.id, true);
  }
  if (activeTarget) {
    switchToTabId(pickFallbackTab(activeTarget));
  } else {
    persistTabsToSession();
  }
}

export function reloadDynamicTab(tabId) {
  const tab = findTab(tabId);
  if (!tab) return;
  try {
    tab.controller?.unmount?.();
  } catch {
    // Ignore unmount error.
  }
  tab.controller = null;
  tab.mounted = false;
  tab.mounting = false;
  tab.dirty = false;
  void mountTabIfNeeded(tab);
}

export function closeRelatedTabs(predicate) {
  const ids = shellTabsState.dynamicTabs.filter(predicate).map((tab) => tab.id);
  if (!ids.length) return;
  const activeTarget = shellTabsState.dynamicTabs.find(
    (tab) => ids.includes(tab.id) && tab.id === shellTabsState.activeTabId
  ) || null;
  for (const id of ids) {
    forceCloseTab(id, true);
  }
  if (activeTarget) {
    switchToTabId(pickFallbackTab(activeTarget));
  } else {
    persistTabsToSession();
  }
}

export function markRelatedStale(event, sourceTabId = null) {
  const scope = event?.scope || "mapping";
  const mapping = String(event?.mapping || "").toLowerCase();
  for (const tab of shellTabsState.dynamicTabs) {
    if (tab.id === sourceTabId) continue;
    const tabMapping = String(tab.params?.mappingShort || tab.params?.mapping || "").toLowerCase();
    if (!mapping || !tabMapping || tabMapping === mapping || tabMapping.endsWith(`/${mapping}`)) {
      tab.stale = true;
      tab.staleScopes.add(scope);
    }
  }
  callbacks?.onMappingDataChanged?.(event);
}

function restoreSessionTabs() {
  try {
    const raw = sessionStorage.getItem(sessionKey());
    if (!raw) return;
    const parsed = JSON.parse(raw);
    const savedTabs = Array.isArray(parsed?.tabs) ? parsed.tabs : [];
    for (const item of savedTabs.slice(0, MAX_DYNAMIC_TABS)) {
      if (!item?.kind || !item?.key) continue;
      if (shellTabsState.dynamicTabs.some((tab) => tab.key === item.key)) continue;
      shellTabsState.dynamicTabs.push(reactive({
        id: item.id || `dyn_${Date.now()}_${Math.random().toString(36).slice(2, 6)}`,
        kind: item.kind,
        key: item.key,
        title: item.title || tabKindLabel(item.kind),
        subtitle: item.subtitle || "",
        params: item.params && typeof item.params === "object" ? item.params : {},
        dirty: false,
        stale: false,
        staleScopes: new Set(),
        openerTabId: item.openerTabId || "mapping",
        mounted: false,
        mounting: false,
        paneEl: null,
        controller: null,
      }));
    }
  } catch {
    // Ignore corrupted session data.
  }
}

export function initShellTabs(cbs) {
  if (shellTabsState.initialized) return;
  callbacks = cbs;
  shellTabsState.initialized = true;
  restoreSessionTabs();
}

export function handleShellKeydown(event) {
  if (!event.altKey || event.ctrlKey || event.metaKey) return;
  if (event.key === "1") {
    event.preventDefault();
    switchToTabId("resources");
  } else if (event.key === "2") {
    event.preventDefault();
    switchToTabId("mapping");
  } else if (event.key >= "3" && event.key <= "9") {
    const target = shellTabsState.dynamicTabs[Number(event.key) - 3];
    if (target) {
      event.preventDefault();
      activateDynamicTab(target.id);
    }
  } else if (event.key.toLowerCase() === "w") {
    if (!isFixedTabId(shellTabsState.activeTabId)) {
      event.preventDefault();
      requestCloseTabs([shellTabsState.activeTabId], t("tabs.contextClose"));
    }
  } else if (event.key === "[" || event.key === "]") {
    event.preventDefault();
    const order = ["resources", "mapping", ...shellTabsState.dynamicTabs.map((tab) => tab.id)];
    const currentIndex = order.indexOf(shellTabsState.activeTabId);
    const step = event.key === "]" ? 1 : -1;
    const nextIndex = (currentIndex + step + order.length) % order.length;
    switchToTabId(order[nextIndex]);
  }
}
