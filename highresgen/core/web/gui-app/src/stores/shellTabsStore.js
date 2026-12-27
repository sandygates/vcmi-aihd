import { reactive } from "vue";
import { t, getLang, i18nReady } from "../lib/i18n.js";
import { mountNativeEditor } from "../lib/nativeEditors.js";
import { studioState, showTemporaryNotice } from "./studioStore.js";

const MAX_DYNAMIC_TABS = 8;
const MAX_HISTORY_SKIP_HOPS = 32;
const SESSION_STORAGE_PREFIX = "vcmiHighres.shellTabs.v1:";
const DYNAMIC_TAB_HASH_PREFIX = "#tab=";

export function parseDynamicTabHash(rawHash) {
  const hash = String(rawHash || "");
  if (!hash.startsWith(DYNAMIC_TAB_HASH_PREFIX)) {
    return "";
  }
  const encoded = hash.slice(DYNAMIC_TAB_HASH_PREFIX.length);
  if (!encoded) {
    return "";
  }
  try {
    return decodeURIComponent(encoded);
  } catch {
    return encoded;
  }
}

export function normalizeHistoryMode(mode, fallback = "push") {
  if (mode === "push" || mode === "replace" || mode === "none") {
    return mode;
  }
  if (typeof mode === "boolean") {
    return mode ? "push" : "none";
  }
  return fallback;
}

export function hashForFixedTab(tabName) {
  if (tabName === "mapping") return "#mapping";
  if (tabName === "processing") return "#processing";
  return "";
}

function hashForDynamicTab(tab) {
  return `${DYNAMIC_TAB_HASH_PREFIX}${encodeURIComponent(tab.key)}`;
}

let currentHistoryIdx = 0;
let maxKnownHistoryIdx = 0;
let pendingSkipHops = 0;
let reboundingFromDeadEnd = false;

function readHistoryNavState(rawState) {
  if (
    rawState
    && typeof rawState === "object"
    && rawState.vcmiHighresNav === true
    && Number.isInteger(rawState.idx)
    && rawState.idx >= 0
  ) {
    return rawState;
  }
  return null;
}

function syncBrowserHistory(tabId, nextHash, mode = "push") {
  const resolvedMode = normalizeHistoryMode(mode, "push");
  if (resolvedMode === "none") {
    return;
  }
  pendingSkipHops = 0;
  reboundingFromDeadEnd = false;
  try {
    const normalizedHash = nextHash || "";
    const tabKey = isFixedTabId(tabId) ? "" : (findTab(tabId)?.key || "");
    const url = new URL(window.location.href);
    url.hash = normalizedHash;

    if (resolvedMode === "push") {
      const existing = readHistoryNavState(window.history.state);
      const sameTarget = Boolean(
        existing
        && existing.hash === normalizedHash
        && (isFixedTabId(tabId) ? existing.tabId === tabId : existing.tabKey === tabKey)
      );
      if (sameTarget) {
        return;
      }
      currentHistoryIdx += 1;
      maxKnownHistoryIdx = currentHistoryIdx;
      window.history.pushState(
        {
          vcmiHighresNav: true,
          idx: currentHistoryIdx,
          tabId,
          tabKey,
          hash: normalizedHash,
        },
        "",
        url
      );
      return;
    }

    window.history.replaceState(
      {
        vcmiHighresNav: true,
        idx: currentHistoryIdx,
        tabId,
        tabKey,
        hash: normalizedHash,
      },
      "",
      url
    );
  } catch {
    // Ignore history API failures.
  }
}

export function adoptExternalHistoryEntry() {
  pendingSkipHops = 0;
  reboundingFromDeadEnd = false;
  currentHistoryIdx += 1;
  maxKnownHistoryIdx = currentHistoryIdx;
}

export function canGoBackInApp() {
  return currentHistoryIdx > 0;
}

export function goBackInApp() {
  if (!canGoBackInApp()) {
    return false;
  }
  window.history.back();
  return true;
}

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
      activeFixedTab: studioState.activeFixedTab || "resources",
      mruStack: [...mruStack],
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
  return tabId === "resources" || tabId === "mapping" || tabId === "processing";
}

export function isDynamicTabActive() {
  return !isFixedTabId(shellTabsState.activeTabId);
}

function findTab(tabId) {
  return shellTabsState.dynamicTabs.find((tab) => tab.id === tabId) || null;
}

export function findDynamicTabByRef(ref) {
  if (!ref) return null;
  return (
    shellTabsState.dynamicTabs.find((tab) => tab.key === ref || tab.id === ref)
    || null
  );
}

export function setDynamicPaneHost(el) {
  paneHostEl = el;
  for (const tab of shellTabsState.dynamicTabs) {
    if (tab.paneEl && paneHostEl && tab.paneEl.parentElement !== paneHostEl) {
      paneHostEl.append(tab.paneEl);
    }
  }
  if (paneHostEl && shellTabsState.initialized && isDynamicTabActive()) {
    const activeTab = findTab(shellTabsState.activeTabId);
    if (activeTab && !activeTab.mounted && !activeTab.mounting) {
      void mountTabIfNeeded(activeTab);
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

  try {
    await i18nReady;
  } catch {
    // Fall back to default keys if locale preload fails.
  }
  if (!findTab(tab.id)) {
    tab.mounting = false;
    tab.paneEl?.remove();
    return;
  }

  const loading = document.createElement("div");
  loading.className = "dynamic-tab-loading";
  loading.textContent = t("tabs.loadingTab", {
    kind: tabKindLabel(tab.kind),
    title: tab.title,
  });
  tab.paneEl.replaceChildren(loading);

  const mountParamsRevision = tab.paramsRevision || 0;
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
        if (patch.params && typeof patch.params === "object") {
          for (const [k, v] of Object.entries(patch.params)) {
            if (v === undefined) continue;
            if (tab.params[k] !== v) {
              tab.params[k] = v;
              changed = true;
            }
          }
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
    if ((tab.paramsRevision || 0) !== mountParamsRevision) {
      controller?.updateParams?.({ ...tab.params });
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
    existing.paramsRevision = (existing.paramsRevision || 0) + 1;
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

export function notifyFixedTabActivated(fixedName, { historyMode = "push" } = {}) {
  deactivateCurrentDynamicTab();
  shellTabsState.activeTabId = fixedName;
  studioState.activeFixedTab = fixedName;
  pushMru(fixedName);
  for (const tab of shellTabsState.dynamicTabs) {
    if (tab.paneEl) tab.paneEl.hidden = true;
  }
  syncBrowserHistory(fixedName, hashForFixedTab(fixedName), historyMode);
  persistTabsToSession();
}

export function activateDynamicTab(tabId, { updateHash = true, historyMode } = {}) {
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

  const resolvedHistoryMode = normalizeHistoryMode(
    historyMode !== undefined ? historyMode : updateHash,
    "push"
  );
  syncBrowserHistory(tabId, hashForDynamicTab(tab), resolvedHistoryMode);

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
    "processing",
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

export function switchToTabId(tabId, { historyMode = "push" } = {}) {
  if (isFixedTabId(tabId)) {
    callbacks?.onActivateFixed?.(tabId, { historyMode });
  } else {
    activateDynamicTab(tabId, { historyMode });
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
    switchToTabId(pickFallbackTab(removed), { historyMode: "replace" });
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
      switchToTabId(pickFallbackTab(activeTarget), { historyMode: "replace" });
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
    switchToTabId(pickFallbackTab(activeTarget), { historyMode: "replace" });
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
    switchToTabId(pickFallbackTab(activeTarget), { historyMode: "replace" });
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
  const restored = { activeTabId: "", activeFixedTab: "" };
  try {
    const raw = sessionStorage.getItem(sessionKey());
    if (!raw) return restored;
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
    const validIds = new Set([
      "resources",
      "mapping",
      "processing",
      ...shellTabsState.dynamicTabs.map((tab) => tab.id),
    ]);
    if (Array.isArray(parsed?.mruStack)) {
      const filteredMru = parsed.mruStack.filter((id) => validIds.has(id));
      if (filteredMru.length) {
        mruStack = filteredMru;
      }
    }
    if (typeof parsed?.activeTabId === "string" && validIds.has(parsed.activeTabId)) {
      restored.activeTabId = parsed.activeTabId;
    }
    if (isFixedTabId(parsed?.activeFixedTab)) {
      restored.activeFixedTab = parsed.activeFixedTab;
    }
  } catch {
    // Ignore corrupted session data.
  }
  return restored;
}

export function resolveInitialTab(restored = {}) {
  const hash = String(window.location.hash || "");
  const dynamicRef = parseDynamicTabHash(hash);
  if (dynamicRef) {
    const matched = findDynamicTabByRef(dynamicRef);
    if (matched) {
      return { kind: "dynamic", tabId: matched.id, updateHash: false };
    }
    return { kind: "fixed", tabId: "resources", updateHash: true };
  }
  if (hash === "#mapping") {
    return { kind: "fixed", tabId: "mapping", updateHash: false };
  }
  if (hash === "#processing") {
    return { kind: "fixed", tabId: "processing", updateHash: false };
  }
  if (
    !hash
    && restored?.activeTabId
    && !isFixedTabId(restored.activeTabId)
    && findTab(restored.activeTabId)
  ) {
    return { kind: "dynamic", tabId: restored.activeTabId, updateHash: true };
  }
  return { kind: "fixed", tabId: "resources", updateHash: false };
}

export function initShellTabs(cbs) {
  if (shellTabsState.initialized) return { activeTabId: "", activeFixedTab: "" };
  callbacks = cbs;
  shellTabsState.initialized = true;
  const existingNav = readHistoryNavState(window.history.state);
  currentHistoryIdx = existingNav ? existingNav.idx : 0;
  maxKnownHistoryIdx = currentHistoryIdx;
  pendingSkipHops = 0;
  reboundingFromDeadEnd = false;
  return restoreSessionTabs();
}

function resolveTabFromHash(rawHash) {
  const hash = String(rawHash || "");
  const dynamicRef = parseDynamicTabHash(hash);
  if (dynamicRef) {
    const matched = findDynamicTabByRef(dynamicRef);
    return matched
      ? { tabId: matched.id, missingDynamic: false, hash }
      : { tabId: "", missingDynamic: true, hash };
  }
  if (hash === "#mapping") {
    return { tabId: "mapping", missingDynamic: false, hash };
  }
  if (hash === "#processing") {
    return { tabId: "processing", missingDynamic: false, hash };
  }
  return { tabId: "resources", missingDynamic: false, hash: "" };
}

export function handleBrowserPopState(event) {
  const navState = readHistoryNavState(event?.state);
  const prevIdx = currentHistoryIdx;
  let direction = 0;

  if (navState) {
    direction = navState.idx < prevIdx ? -1 : navState.idx > prevIdx ? 1 : 0;
    currentHistoryIdx = navState.idx;
    maxKnownHistoryIdx = Math.max(maxKnownHistoryIdx, currentHistoryIdx);
  } else {
    currentHistoryIdx += 1;
    maxKnownHistoryIdx = currentHistoryIdx;
  }

  const wasRebounding = reboundingFromDeadEnd;
  reboundingFromDeadEnd = false;

  const { tabId, missingDynamic, hash } = resolveTabFromHash(window.location.hash);
  const isDuplicateCurrent = Boolean(
    navState && !missingDynamic && tabId && tabId === shellTabsState.activeTabId
  );

  if (
    navState
    && !wasRebounding
    && (missingDynamic || isDuplicateCurrent)
    && pendingSkipHops < MAX_HISTORY_SKIP_HOPS
  ) {
    if (direction < 0 && currentHistoryIdx > 0) {
      pendingSkipHops += 1;
      window.history.back();
      return;
    }
    if (direction > 0 && currentHistoryIdx < maxKnownHistoryIdx) {
      pendingSkipHops += 1;
      window.history.forward();
      return;
    }
    if (missingDynamic && direction > 0 && currentHistoryIdx > 0) {
      pendingSkipHops += 1;
      reboundingFromDeadEnd = true;
      window.history.back();
      return;
    }
  }

  pendingSkipHops = 0;

  if (missingDynamic) {
    callbacks?.onActivateFixed?.("resources", { historyMode: "replace" });
    return;
  }

  const historyMode = navState ? "none" : "replace";
  if (isFixedTabId(tabId)) {
    if (shellTabsState.activeTabId !== tabId) {
      callbacks?.onActivateFixed?.(tabId, { historyMode });
    } else if (!navState) {
      syncBrowserHistory(tabId, hash, "replace");
    }
  } else {
    if (shellTabsState.activeTabId !== tabId) {
      activateDynamicTab(tabId, { historyMode });
    } else if (!navState) {
      syncBrowserHistory(tabId, hash, "replace");
    }
  }
}

export function handleBrowserHashChange() {
  if (pendingSkipHops > 0) {
    return;
  }
  const { tabId, missingDynamic } = resolveTabFromHash(window.location.hash);
  if (missingDynamic) {
    callbacks?.onActivateFixed?.("resources", { historyMode: "replace" });
    return;
  }
  if (shellTabsState.activeTabId === tabId) {
    return;
  }
  if (isFixedTabId(tabId)) {
    callbacks?.onActivateFixed?.(tabId, { historyMode: "none" });
  } else {
    activateDynamicTab(tabId, { historyMode: "none" });
  }
}

export function handleShellKeydown(event) {
  if (!event.altKey || event.ctrlKey || event.metaKey) return;
  if (event.key === "1") {
    event.preventDefault();
    switchToTabId("resources");
  } else if (event.key === "2") {
    event.preventDefault();
    switchToTabId("mapping");
  } else if (event.key === "3") {
    event.preventDefault();
    switchToTabId("processing");
  } else if (event.key >= "4" && event.key <= "9") {
    const target = shellTabsState.dynamicTabs[Number(event.key) - 4];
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
    const order = ["resources", "mapping", "processing", ...shellTabsState.dynamicTabs.map((tab) => tab.id)];
    const currentIndex = order.indexOf(shellTabsState.activeTabId);
    const step = event.key === "]" ? 1 : -1;
    const nextIndex = (currentIndex + step + order.length) % order.length;
    switchToTabId(order[nextIndex]);
  }
}
