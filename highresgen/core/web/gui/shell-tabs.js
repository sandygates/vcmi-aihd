(() => {
  "use strict";

  const MAX_DYNAMIC_TABS = 8;
  const SESSION_STORAGE_PREFIX = "vcmiHighres.shellTabs.v1:";

  const t = (key, params) => (
    window.VcmiHighresI18n ? window.VcmiHighresI18n.t(key, params) : key
  );

  function kindLabel(kind) {
    const key = `tabs.kind.${kind}`;
    const translated = t(key);
    return translated === key ? kind : translated;
  }

  const elements = {
    divider: document.getElementById("shell-tab-divider"),
    strip: document.getElementById("dynamic-tab-strip"),
    controls: document.getElementById("dynamic-tab-controls"),
    overflowBtn: document.getElementById("dynamic-tab-overflow-btn"),
    overflowCount: document.getElementById("dynamic-tab-count"),
    overflowMenu: document.getElementById("dynamic-tab-overflow-menu"),
    overflowList: document.getElementById("dynamic-tab-overflow-list"),
    closeCleanBtn: document.getElementById("dynamic-tab-close-clean"),
    closeAllBtn: document.getElementById("dynamic-tab-close-all"),
    host: document.getElementById("dynamic-views-host"),
    contextMenu: document.getElementById("tab-context-menu"),
    dirtyModal: document.getElementById("dirty-close-modal"),
    dirtyMessage: document.getElementById("dirty-close-message"),
    dirtyCancel: document.getElementById("dirty-close-cancel"),
    dirtyDiscard: document.getElementById("dirty-close-discard"),
    dirtySave: document.getElementById("dirty-close-save"),
  };

  const shellState = {
    activeTabId: "resources",
    mruStack: ["resources"],
    dynamicTabs: [],
    contextMenuTabId: null,
    pendingClose: null,
    callbacks: null,
    initialized: false,
  };

  function sessionKey() {
    const mod = shellState.callbacks?.getMod?.() || "data";
    const config = shellState.callbacks?.getConfig?.() || "Real-ESRGAN";
    return `${SESSION_STORAGE_PREFIX}${mod}:${config}`;
  }

  function persistTabsToSession() {
    if (!shellState.initialized) return;
    try {
      const payload = {
        activeTabId: shellState.activeTabId,
        tabs: shellState.dynamicTabs.map((tab) => ({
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
    shellState.mruStack = shellState.mruStack.filter((id) => id !== tabId);
    shellState.mruStack.push(tabId);
  }

  function isFixedTabId(tabId) {
    return tabId === "resources" || tabId === "mapping";
  }

  function findTab(tabId) {
    return shellState.dynamicTabs.find((tab) => tab.id === tabId) || null;
  }

  function hideMenus() {
    if (elements.contextMenu) {
      elements.contextMenu.hidden = true;
    }
    if (elements.overflowMenu) {
      elements.overflowMenu.hidden = true;
      elements.overflowBtn?.setAttribute("aria-expanded", "false");
    }
  }

  function updateFixedButtonStates(activeFixedName) {
    const buttons = document.querySelectorAll("[data-main-tab]");
    for (const button of buttons) {
      const active = activeFixedName !== null && button.dataset.mainTab === activeFixedName;
      button.classList.toggle("active", active);
      button.setAttribute("aria-selected", String(active));
    }
  }

  function renderTabStrip() {
    const hasTabs = shellState.dynamicTabs.length > 0;
    if (elements.divider) elements.divider.hidden = !hasTabs;
    if (elements.controls) elements.controls.hidden = !hasTabs;
    if (elements.overflowCount) {
      elements.overflowCount.textContent = String(shellState.dynamicTabs.length);
    }
    if (!elements.strip) return;

    elements.strip.replaceChildren();
    shellState.dynamicTabs.forEach((tab, index) => {
      const label = kindLabel(tab.kind);
      const active = tab.id === shellState.activeTabId;
      const el = document.createElement("div");
      el.className = "dynamic-tab";
      if (active) el.classList.add("active");
      el.dataset.tabId = tab.id;
      el.dataset.kind = tab.kind;
      el.setAttribute("role", "tab");
      el.setAttribute("tabindex", "0");
      el.setAttribute("aria-selected", String(active));
      const shortcutHint = index < 7 ? ` · Alt+${index + 3}` : "";
      el.title = t("tabs.tabTooltip", {
        kind: label,
        title: tab.title,
        subtitle: tab.subtitle ? ` ${tab.subtitle}` : "",
        dirty: tab.dirty ? t("tabs.tabDirtySuffix") : "",
        shortcut: shortcutHint,
      });

      const dot = document.createElement("span");
      dot.className = "dynamic-tab-dot";
      el.append(dot);

      const badge = document.createElement("span");
      badge.className = "dynamic-tab-badge";
      badge.textContent = label;
      el.append(badge);

      const titleEl = document.createElement("span");
      titleEl.className = "dynamic-tab-title";
      titleEl.textContent = tab.title;
      el.append(titleEl);

      if (tab.subtitle) {
        const subEl = document.createElement("span");
        subEl.className = "dynamic-tab-subtitle";
        subEl.textContent = tab.subtitle;
        el.append(subEl);
      }

      if (tab.dirty) {
        const dirtyDot = document.createElement("span");
        dirtyDot.className = "dynamic-tab-dirty";
        dirtyDot.title = t("tabs.dirtyIndicatorTitle");
        el.append(dirtyDot);
      }

      const closeBtn = document.createElement("button");
      closeBtn.type = "button";
      closeBtn.className = "dynamic-tab-close";
      closeBtn.textContent = "×";
      closeBtn.title = t("tabs.closeTabTitle", { title: tab.title });
      closeBtn.setAttribute("aria-label", t("tabs.closeTabAria", { title: tab.title }));
      closeBtn.addEventListener("click", (event) => {
        event.stopPropagation();
        requestCloseTabs([tab.id], t("tabs.closeTabAction", { title: tab.title }));
      });
      el.append(closeBtn);

      el.addEventListener("click", () => {
        activateDynamicTab(tab.id);
      });
      el.addEventListener("keydown", (event) => {
        if (event.key === "Enter" || event.key === " ") {
          event.preventDefault();
          activateDynamicTab(tab.id);
        }
      });
      el.addEventListener("mousedown", (event) => {
        if (event.button === 1) {
          event.preventDefault();
          requestCloseTabs([tab.id], t("tabs.closeTabAction", { title: tab.title }));
        }
      });
      el.addEventListener("contextmenu", (event) => {
        event.preventDefault();
        openTabContextMenu(tab.id, event.clientX, event.clientY);
      });

      elements.strip.append(el);
    });

    renderOverflowList();
  }

  function renderOverflowList() {
    if (!elements.overflowList) return;
    elements.overflowList.replaceChildren();
    shellState.dynamicTabs.forEach((tab) => {
      const label = kindLabel(tab.kind);
      const item = document.createElement("div");
      item.className = "dynamic-tab-overflow-item";
      if (tab.id === shellState.activeTabId) item.classList.add("active");

      const dot = document.createElement("span");
      dot.className = "dynamic-tab-dot";
      dot.style.background = tab.kind === "def-pairing"
        ? "#1f6f68"
        : tab.kind === "contour"
          ? "#b97318"
          : tab.kind === "animation-mapping"
            ? "#5b5bd6"
            : "#c0483a";
      item.append(dot);

      const text = document.createElement("span");
      text.className = "item-label";
      text.textContent = `${label} · ${tab.title}${tab.subtitle ? ` ${tab.subtitle}` : ""}`;
      item.append(text);

      if (tab.dirty) {
        const dirtyDot = document.createElement("span");
        dirtyDot.className = "dynamic-tab-dirty";
        item.append(dirtyDot);
      }

      const closeBtn = document.createElement("button");
      closeBtn.type = "button";
      closeBtn.className = "dynamic-tab-close";
      closeBtn.textContent = "×";
      closeBtn.addEventListener("click", (event) => {
        event.stopPropagation();
        hideMenus();
        requestCloseTabs([tab.id], t("tabs.closeTabAction", { title: tab.title }));
      });
      item.append(closeBtn);

      item.addEventListener("click", () => {
        hideMenus();
        activateDynamicTab(tab.id);
      });
      elements.overflowList.append(item);
    });
  }

  async function mountTabIfNeeded(tab) {
    if (tab.mounted || tab.mounting) {
      return;
    }
    tab.mounting = true;
    if (!tab.paneEl) {
      const pane = document.createElement("div");
      pane.className = "dynamic-tab-pane";
      pane.dataset.tabId = tab.id;
      pane.hidden = tab.id !== shellState.activeTabId;
      elements.host.append(pane);
      tab.paneEl = pane;
    }

    const loading = document.createElement("div");
    loading.className = "dynamic-tab-loading";
    loading.textContent = t("tabs.loadingTab", {
      kind: kindLabel(tab.kind),
      title: tab.title,
    });
    tab.paneEl.replaceChildren(loading);

    try {
      const controller = await window.VcmiNativeEditors.mount(tab.kind, tab.paneEl, {
        tabId: tab.id,
        title: tab.title,
        params: { ...tab.params },
        isActive: () => shellState.activeTabId === tab.id,
        openDynamicTab(options) {
          return openDynamicTab({ ...options, openerTabId: tab.id });
        },
        jumpToResource(target) {
          shellState.callbacks?.onJumpToResource?.(target);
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
            renderTabStrip();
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
        // Closed while mounting.
        controller?.unmount?.();
        tab.paneEl?.remove();
        return;
      }
      tab.controller = controller;
      tab.mounted = true;
      tab.mounting = false;
      if (shellState.activeTabId === tab.id) {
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

  function openDynamicTab({
    kind,
    key,
    title,
    subtitle = "",
    params = {},
    openerTabId = shellState.activeTabId,
  }) {
    const existing = shellState.dynamicTabs.find((tab) => tab.key === key);
    if (existing) {
      existing.params = { ...existing.params, ...params };
      if (subtitle) existing.subtitle = subtitle;
      activateDynamicTab(existing.id);
      if (existing.mounted) {
        existing.controller?.updateParams?.(existing.params);
      }
      persistTabsToSession();
      renderTabStrip();
      return existing;
    }

    if (shellState.dynamicTabs.length >= MAX_DYNAMIC_TABS) {
      const oldestClean = shellState.dynamicTabs.find((tab) => !tab.dirty);
      if (oldestClean) {
        forceCloseTab(oldestClean.id, true);
        shellState.callbacks?.onNotify?.(
          t("tabs.limitClosedOldest", { max: MAX_DYNAMIC_TABS, title: oldestClean.title })
        );
      } else {
        shellState.callbacks?.onNotify?.(
          t("tabs.limitAllDirty", { max: MAX_DYNAMIC_TABS })
        );
        return null;
      }
    }

    const tab = {
      id: `dyn_${Date.now()}_${Math.random().toString(36).slice(2, 6)}`,
      kind,
      key,
      title: title || kindLabel(kind),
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
    };
    shellState.dynamicTabs.push(tab);
    activateDynamicTab(tab.id);
    persistTabsToSession();
    return tab;
  }

  function deactivateCurrentDynamicTab() {
    if (!isFixedTabId(shellState.activeTabId)) {
      const current = findTab(shellState.activeTabId);
      if (current?.mounted) {
        current.controller?.deactivate?.();
      }
    }
  }

  function notifyFixedTabActivated(fixedName) {
    deactivateCurrentDynamicTab();
    shellState.activeTabId = fixedName;
    pushMru(fixedName);
    if (elements.host) elements.host.hidden = true;
    for (const tab of shellState.dynamicTabs) {
      if (tab.paneEl) tab.paneEl.hidden = true;
    }
    updateFixedButtonStates(fixedName);
    renderTabStrip();
    persistTabsToSession();
  }

  function activateDynamicTab(tabId) {
    const tab = findTab(tabId);
    if (!tab) return;
    if (shellState.activeTabId !== tabId) {
      if (isFixedTabId(shellState.activeTabId)) {
        shellState.callbacks?.onDeactivateFixed?.(shellState.activeTabId);
      } else {
        deactivateCurrentDynamicTab();
      }
    }

    shellState.activeTabId = tabId;
    pushMru(tabId);

    const resourcesView = document.getElementById("resources-tab");
    const mappingView = document.getElementById("mapping-tab");
    if (resourcesView) resourcesView.hidden = true;
    if (mappingView) mappingView.hidden = true;
    if (elements.host) elements.host.hidden = false;

    for (const item of shellState.dynamicTabs) {
      if (item.paneEl) item.paneEl.hidden = item.id !== tabId;
    }

    updateFixedButtonStates(null);
    renderTabStrip();
    persistTabsToSession();

    const activeChip = elements.strip?.querySelector(`.dynamic-tab[data-tab-id="${tabId}"]`);
    activeChip?.scrollIntoView({ block: "nearest", inline: "nearest" });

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
    const alive = new Set(["resources", "mapping", ...shellState.dynamicTabs.map((t) => t.id)]);
    if (closedTab?.openerTabId && alive.has(closedTab.openerTabId)) {
      return closedTab.openerTabId;
    }
    for (let index = shellState.mruStack.length - 1; index >= 0; index -= 1) {
      const candidate = shellState.mruStack[index];
      if (alive.has(candidate)) {
        return candidate;
      }
    }
    return "resources";
  }

  function switchToTabId(tabId) {
    if (isFixedTabId(tabId)) {
      shellState.callbacks?.onActivateFixed?.(tabId);
    } else {
      activateDynamicTab(tabId);
    }
  }

  function forceCloseTab(tabId, silent = false) {
    const index = shellState.dynamicTabs.findIndex((t) => t.id === tabId);
    if (index < 0) return;
    const [removed] = shellState.dynamicTabs.splice(index, 1);
    shellState.mruStack = shellState.mruStack.filter((id) => id !== tabId);

    try {
      removed.controller?.unmount?.();
    } catch {
      // Ignore cleanup errors.
    }
    removed.paneEl?.remove();
    removed.paneEl = null;
    removed.controller = null;

    if (!silent && shellState.activeTabId === tabId) {
      const fallback = pickFallbackTab(removed);
      switchToTabId(fallback);
    } else if (!silent) {
      renderTabStrip();
      persistTabsToSession();
    }
  }

  function requestCloseTabs(tabIds, label = "") {
    const targets = shellState.dynamicTabs.filter((tab) => tabIds.includes(tab.id));
    if (!targets.length) return;
    const dirtyTargets = targets.filter((tab) => tab.dirty);
    if (!dirtyTargets.length) {
      const activeTarget = targets.find((t) => t.id === shellState.activeTabId) || null;
      for (const tab of targets) {
        forceCloseTab(tab.id, true);
      }
      if (activeTarget) {
        switchToTabId(pickFallbackTab(activeTarget));
      } else {
        renderTabStrip();
        persistTabsToSession();
      }
      return;
    }

    shellState.pendingClose = { tabIds: targets.map((t) => t.id), label };
    if (elements.dirtyMessage) {
      const sep = window.VcmiHighresI18n?.getLang?.() === "zh-CN" ? "、" : ", ";
      elements.dirtyMessage.textContent = dirtyTargets.length === 1
        ? t("tabs.dirtySingleMessage", {
          kind: kindLabel(dirtyTargets[0].kind),
          title: dirtyTargets[0].title,
        })
        : t("tabs.dirtyMultiMessage", {
          count: dirtyTargets.length,
          names: dirtyTargets.map((tab) => tab.title).join(sep),
        });
    }
    if (elements.dirtyModal) {
      elements.dirtyModal.hidden = false;
    }
  }

  async function resolveDirtyClose(mode) {
    const pending = shellState.pendingClose;
    shellState.pendingClose = null;
    if (elements.dirtyModal) {
      elements.dirtyModal.hidden = true;
    }
    if (!pending || mode === "cancel") {
      return;
    }
    const targets = shellState.dynamicTabs.filter((t) => pending.tabIds.includes(t.id));
    if (mode === "save") {
      for (const tab of targets) {
        if (tab.dirty && tab.controller?.save) {
          const ok = await tab.controller.save();
          if (ok === false) {
            shellState.callbacks?.onNotify?.(
              t("tabs.saveFailedCancelClose", { title: tab.title })
            );
            return;
          }
        }
      }
    }
    const activeTarget = targets.find((t) => t.id === shellState.activeTabId) || null;
    for (const tab of targets) {
      forceCloseTab(tab.id, true);
    }
    if (activeTarget) {
      switchToTabId(pickFallbackTab(activeTarget));
    } else {
      renderTabStrip();
      persistTabsToSession();
    }
  }

  function reloadTab(tabId) {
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
    renderTabStrip();
    void mountTabIfNeeded(tab);
  }

  function closeRelatedTabs(predicate) {
    const ids = shellState.dynamicTabs.filter(predicate).map((t) => t.id);
    if (!ids.length) return;
    const activeTarget = shellState.dynamicTabs.find(
      (t) => ids.includes(t.id) && t.id === shellState.activeTabId
    ) || null;
    for (const id of ids) {
      forceCloseTab(id, true);
    }
    if (activeTarget) {
      switchToTabId(pickFallbackTab(activeTarget));
    } else {
      renderTabStrip();
      persistTabsToSession();
    }
  }

  function markRelatedStale(event, sourceTabId = null) {
    const scope = event?.scope || "mapping";
    const mapping = String(event?.mapping || "").toLowerCase();
    for (const tab of shellState.dynamicTabs) {
      if (tab.id === sourceTabId) continue;
      const tabMapping = String(tab.params?.mappingShort || tab.params?.mapping || "").toLowerCase();
      if (!mapping || !tabMapping || tabMapping === mapping || tabMapping.endsWith(`/${mapping}`)) {
        tab.stale = true;
        tab.staleScopes.add(scope);
      }
    }
    shellState.callbacks?.onMappingDataChanged?.(event);
  }

  function openTabContextMenu(tabId, clientX, clientY) {
    shellState.contextMenuTabId = tabId;
    if (!elements.contextMenu) return;
    elements.contextMenu.hidden = false;
    const rect = elements.contextMenu.getBoundingClientRect();
    const x = Math.min(clientX, window.innerWidth - rect.width - 8);
    const y = Math.min(clientY, window.innerHeight - rect.height - 8);
    elements.contextMenu.style.left = `${Math.max(8, x)}px`;
    elements.contextMenu.style.top = `${Math.max(8, y)}px`;
  }

  function restoreSessionTabs() {
    try {
      const raw = sessionStorage.getItem(sessionKey());
      if (!raw) return;
      const parsed = JSON.parse(raw);
      const savedTabs = Array.isArray(parsed?.tabs) ? parsed.tabs : [];
      if (!savedTabs.length) return;
      for (const item of savedTabs.slice(0, MAX_DYNAMIC_TABS)) {
        if (!item?.kind || !item?.key) continue;
        if (shellState.dynamicTabs.some((t) => t.key === item.key)) continue;
        shellState.dynamicTabs.push({
          id: item.id || `dyn_${Date.now()}_${Math.random().toString(36).slice(2, 6)}`,
          kind: item.kind,
          key: item.key,
          title: item.title || kindLabel(item.kind),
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
        });
      }
      renderTabStrip();
    } catch {
      // Ignore corrupted session data.
    }
  }

  function bindGlobalUi() {
    elements.strip?.addEventListener(
      "wheel",
      (event) => {
        if (Math.abs(event.deltaY) > Math.abs(event.deltaX)) {
          elements.strip.scrollLeft += event.deltaY;
        }
      },
      { passive: true }
    );

    elements.overflowBtn?.addEventListener("click", (event) => {
      event.stopPropagation();
      const willShow = elements.overflowMenu.hidden;
      hideMenus();
      elements.overflowMenu.hidden = !willShow;
      elements.overflowBtn.setAttribute("aria-expanded", String(willShow));
    });

    elements.closeCleanBtn?.addEventListener("click", () => {
      hideMenus();
      requestCloseTabs(
        shellState.dynamicTabs.filter((t) => !t.dirty).map((t) => t.id),
        t("tabs.closeClean")
      );
    });

    elements.closeAllBtn?.addEventListener("click", () => {
      hideMenus();
      requestCloseTabs(
        shellState.dynamicTabs.map((t) => t.id),
        t("tabs.closeAll")
      );
    });

    elements.contextMenu?.addEventListener("click", (event) => {
      const button = event.target.closest("[data-tab-command]");
      if (!button) return;
      const command = button.dataset.tabCommand;
      const tabId = shellState.contextMenuTabId;
      hideMenus();
      const index = shellState.dynamicTabs.findIndex((t) => t.id === tabId);
      if (index < 0) return;

      if (command === "close") {
        requestCloseTabs([tabId], t("tabs.contextClose"));
      } else if (command === "close-others") {
        requestCloseTabs(
          shellState.dynamicTabs.filter((t) => t.id !== tabId).map((t) => t.id),
          t("tabs.contextCloseOthers")
        );
      } else if (command === "close-right") {
        requestCloseTabs(
          shellState.dynamicTabs.slice(index + 1).map((t) => t.id),
          t("tabs.contextCloseRight")
        );
      } else if (command === "close-all") {
        requestCloseTabs(
          shellState.dynamicTabs.map((t) => t.id),
          t("tabs.contextCloseAll")
        );
      } else if (command === "reload") {
        reloadTab(tabId);
      }
    });

    elements.dirtyCancel?.addEventListener("click", () => void resolveDirtyClose("cancel"));
    elements.dirtyDiscard?.addEventListener("click", () => void resolveDirtyClose("discard"));
    elements.dirtySave?.addEventListener("click", () => void resolveDirtyClose("save"));

    document.addEventListener("click", (event) => {
      if (
        !event.target.closest("#dynamic-tab-controls")
        && !event.target.closest("#tab-context-menu")
      ) {
        hideMenus();
      }
    });

    window.addEventListener("keydown", (event) => {
      if (!event.altKey || event.ctrlKey || event.metaKey) return;
      if (event.key === "1") {
        event.preventDefault();
        switchToTabId("resources");
      } else if (event.key === "2") {
        event.preventDefault();
        switchToTabId("mapping");
      } else if (event.key >= "3" && event.key <= "9") {
        const target = shellState.dynamicTabs[Number(event.key) - 3];
        if (target) {
          event.preventDefault();
          activateDynamicTab(target.id);
        }
      } else if (event.key.toLowerCase() === "w") {
        if (!isFixedTabId(shellState.activeTabId)) {
          event.preventDefault();
          requestCloseTabs([shellState.activeTabId], t("tabs.contextClose"));
        }
      } else if (event.key === "[" || event.key === "]") {
        event.preventDefault();
        const order = ["resources", "mapping", ...shellState.dynamicTabs.map((t) => t.id)];
        const currentIndex = order.indexOf(shellState.activeTabId);
        const step = event.key === "]" ? 1 : -1;
        const nextIndex = (currentIndex + step + order.length) % order.length;
        switchToTabId(order[nextIndex]);
      }
    });
  }

  window.VcmiShellTabs = {
    init(callbacks) {
      if (shellState.initialized) return;
      shellState.callbacks = callbacks;
      shellState.initialized = true;
      bindGlobalUi();
      restoreSessionTabs();
      renderTabStrip();
      window.VcmiHighresI18n?.onChange?.(() => {
        renderTabStrip();
      });
    },
    openDynamicTab,
    activateDynamicTab,
    notifyFixedTabActivated,
    requestCloseTabs,
    closeRelatedTabs,
    markRelatedStale,
    isDynamicActive() {
      return !isFixedTabId(shellState.activeTabId);
    },
    activeTabId() {
      return shellState.activeTabId;
    },
    hasOpenMapping(mappingName) {
      return shellState.dynamicTabs.some(
        (tab) => tab.kind === "def-pairing" && tab.params?.mapping === mappingName
      );
    },
  };
})();
