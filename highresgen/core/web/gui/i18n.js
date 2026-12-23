(() => {
  "use strict";

  const STORAGE_KEY = "vcmiHighres.lang";
  const SUPPORTED_LANGS = ["zh-CN", "en"];
  const FALLBACK_LANG = "en";
  const LOCALES_BASE_URL = "/main/locales";

  const dictionaries = new Map();
  const pendingLoads = new Map();
  const listeners = new Set();

  function normalizeLang(raw) {
    const value = String(raw || "").trim().toLowerCase().replace(/_/g, "-");
    if (!value) {
      return null;
    }
    if (
      value === "zh"
      || value.startsWith("zh-")
      || value === "chinese"
      || value === "cn"
    ) {
      return "zh-CN";
    }
    if (
      value === "en"
      || value.startsWith("en-")
      || value === "english"
    ) {
      return "en";
    }
    return null;
  }

  function detectInitialLang() {
    try {
      const fromUrl = normalizeLang(
        new URLSearchParams(window.location.search).get("lang")
      );
      if (fromUrl) {
        return fromUrl;
      }
    } catch {
      // Ignore invalid location search.
    }

    try {
      const fromStorage = normalizeLang(localStorage.getItem(STORAGE_KEY));
      if (fromStorage) {
        return fromStorage;
      }
    } catch {
      // Ignore storage access errors.
    }

    const browserCandidates = Array.isArray(navigator.languages) && navigator.languages.length
      ? navigator.languages
      : [navigator.language];
    for (const candidate of browserCandidates) {
      const matched = normalizeLang(candidate);
      if (matched) {
        return matched;
      }
    }
    return FALLBACK_LANG;
  }

  let currentLang = detectInitialLang();
  const vueRef = window.Vue && typeof window.Vue.ref === "function"
    ? window.Vue.ref
    : (initial) => ({ value: initial });
  const langRef = vueRef(currentLang);
  const versionRef = vueRef(0);

  function loadLocale(lang) {
    const normalized = normalizeLang(lang) || FALLBACK_LANG;
    if (dictionaries.has(normalized)) {
      return Promise.resolve(dictionaries.get(normalized));
    }
    if (pendingLoads.has(normalized)) {
      return pendingLoads.get(normalized);
    }
    const url = `${LOCALES_BASE_URL}/${encodeURIComponent(normalized)}.json`;
    const task = fetch(url, { cache: "no-store" })
      .then(async (response) => {
        if (!response.ok) {
          throw new Error(`Failed to load locale ${normalized} (${response.status})`);
        }
        const payload = await response.json();
        const dict = payload && typeof payload === "object" ? payload : {};
        dictionaries.set(normalized, dict);
        return dict;
      })
      .catch((error) => {
        console.warn("[VcmiHighresI18n]", error);
        if (!dictionaries.has(normalized)) {
          dictionaries.set(normalized, {});
        }
        return dictionaries.get(normalized);
      })
      .finally(() => {
        pendingLoads.delete(normalized);
      });
    pendingLoads.set(normalized, task);
    return task;
  }

  function lookup(dict, key) {
    if (!dict || typeof dict !== "object") {
      return undefined;
    }
    if (Object.prototype.hasOwnProperty.call(dict, key)) {
      return dict[key];
    }
    const parts = String(key).split(".");
    let cursor = dict;
    for (const part of parts) {
      if (cursor && typeof cursor === "object" && Object.prototype.hasOwnProperty.call(cursor, part)) {
        cursor = cursor[part];
      } else {
        return undefined;
      }
    }
    return typeof cursor === "string" ? cursor : undefined;
  }

  function interpolate(template, params) {
    if (!params || typeof params !== "object") {
      return template;
    }
    return String(template).replace(/\{(\w+)\}/g, (match, name) => {
      if (Object.prototype.hasOwnProperty.call(params, name) && params[name] !== undefined && params[name] !== null) {
        return String(params[name]);
      }
      return match;
    });
  }

  function t(key, params) {
    // Touch reactive refs so Vue templates/computed re-run on language or dictionary updates.
    void langRef.value;
    void versionRef.value;
    const activeDict = dictionaries.get(currentLang);
    let value = lookup(activeDict, key);
    if (value === undefined && currentLang !== FALLBACK_LANG) {
      value = lookup(dictionaries.get(FALLBACK_LANG), key);
    }
    if (value === undefined) {
      return key;
    }
    return interpolate(value, params);
  }

  function syncLangSwitcher(root) {
    const scope = root && typeof root.querySelectorAll === "function" ? root : document;
    scope.querySelectorAll("[data-lang-option]").forEach((button) => {
      const active = button.dataset.langOption === currentLang;
      button.classList.toggle("active", active);
      button.setAttribute("aria-pressed", String(active));
    });
  }

  function applyDom(root = document) {
    const scope = root && typeof root.querySelectorAll === "function" ? root : document;
    scope.querySelectorAll("[data-i18n]").forEach((el) => {
      const key = el.dataset.i18n;
      if (key) {
        const text = t(key);
        if (text !== key || dictionaries.has(currentLang)) {
          el.textContent = text;
        }
      }
    });
    scope.querySelectorAll("[data-i18n-title]").forEach((el) => {
      const key = el.dataset.i18nTitle;
      if (key) {
        el.title = t(key);
      }
    });
    scope.querySelectorAll("[data-i18n-placeholder]").forEach((el) => {
      const key = el.dataset.i18nPlaceholder;
      if (key) {
        el.placeholder = t(key);
      }
    });
    scope.querySelectorAll("[data-i18n-aria-label]").forEach((el) => {
      const key = el.dataset.i18nAriaLabel;
      if (key) {
        el.setAttribute("aria-label", t(key));
      }
    });

    if (scope === document) {
      document.documentElement.lang = currentLang;
      const titleText = t("app.title");
      if (titleText && titleText !== "app.title") {
        document.title = titleText;
      }
    }
    syncLangSwitcher(scope);
  }

  function emitChange() {
    for (const listener of listeners) {
      try {
        listener(currentLang);
      } catch (error) {
        console.warn("[VcmiHighresI18n] listener error:", error);
      }
    }
    try {
      window.dispatchEvent(
        new CustomEvent("vcmi-lang-change", {
          detail: { lang: currentLang },
        })
      );
    } catch {
      // Ignore event dispatch errors.
    }
  }

  async function setLang(lang, { persist = true } = {}) {
    const normalized = normalizeLang(lang) || FALLBACK_LANG;
    await Promise.all([
      loadLocale(FALLBACK_LANG),
      loadLocale(normalized),
    ]);
    const changed = normalized !== currentLang;
    currentLang = normalized;
    langRef.value = normalized;
    versionRef.value += 1;
    if (persist) {
      try {
        localStorage.setItem(STORAGE_KEY, normalized);
      } catch {
        // Ignore storage write errors.
      }
    }
    applyDom(document);
    if (changed) {
      emitChange();
    }
    return currentLang;
  }

  function onChange(listener) {
    if (typeof listener !== "function") {
      return () => {};
    }
    listeners.add(listener);
    return () => {
      listeners.delete(listener);
    };
  }

  function bindLangSwitcher() {
    document.addEventListener("click", (event) => {
      const button = event.target.closest("[data-lang-option]");
      if (!button) {
        return;
      }
      const nextLang = button.dataset.langOption;
      if (nextLang && nextLang !== currentLang) {
        void setLang(nextLang);
      }
    });
  }

  const ready = Promise.all([
    loadLocale(FALLBACK_LANG),
    loadLocale(currentLang),
  ]).then(() => {
    langRef.value = currentLang;
    versionRef.value += 1;
    applyDom(document);
    emitChange();
    return currentLang;
  });

  if (document.readyState === "loading") {
    document.addEventListener("DOMContentLoaded", () => {
      bindLangSwitcher();
      applyDom(document);
    });
  } else {
    bindLangSwitcher();
    applyDom(document);
  }

  window.VcmiHighresI18n = {
    t,
    getLang: () => currentLang,
    setLang,
    applyDom,
    onChange,
    normalizeLang,
    ready,
    supportedLangs: SUPPORTED_LANGS.slice(),
    storageKey: STORAGE_KEY,
    langRef,
    versionRef,
  };
})();
