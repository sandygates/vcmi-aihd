import { createApp } from "vue";
import { t } from "./i18n.js";
import ImageProcessEditor from "../components/image-process/ImageProcessEditor.vue";


  const assetCache = new Map();
  const scriptLoadedCache = new Map();
  let defPairingModulePromise = null;
  let animationMappingModulePromise = null;
  let cutoutBoundaryModulePromise = null;



  function fetchTextCached(url) {
    if (!assetCache.has(url)) {
      assetCache.set(
        url,
        fetch(url, { cache: "no-store" }).then(async (response) => {
          if (!response.ok) {
            throw new Error(t("editors.loadAssetFailed", { status: response.status, url }));
          }
          return response.text();
        })
      );
    }
    return assetCache.get(url);
  }

  function fetchJsonCached(url) {
    if (!assetCache.has(url)) {
      assetCache.set(
        url,
        fetch(url, { cache: "no-store" }).then(async (response) => {
          const payload = await response.json().catch(() => ({}));
          if (!response.ok || payload.ok === false) {
            throw new Error(
              payload.error || t("editors.loadFailed", { status: response.status, url })
            );
          }
          return payload;
        })
      );
    }
    return assetCache.get(url);
  }

  function loadClassicScriptOnce(url) {
    if (!scriptLoadedCache.has(url)) {
      scriptLoadedCache.set(
        url,
        new Promise((resolve, reject) => {
          const script = document.createElement("script");
          script.src = url;
          script.onload = () => resolve();
          script.onerror = () => reject(new Error(t("editors.loadScriptFailed", { url })));
          document.head.appendChild(script);
        })
      );
    }
    return scriptLoadedCache.get(url);
  }

  function loadDefPairingModule() {
    if (!defPairingModulePromise) {
      const defPairingUrl = "/mapping/def-pairing/app.js";
      defPairingModulePromise = import(/* @vite-ignore */ defPairingUrl).then(
        (mod) => {
          if (typeof window.VcmiDefPairing?.mount === "function") {
            return window.VcmiDefPairing;
          }
          if (typeof mod?.mountDefPairing === "function") {
            return { mount: mod.mountDefPairing };
          }
          throw new Error(t("editors.defPairingNoMount"));
        }
      );
    }
    return defPairingModulePromise;
  }

  function loadAnimationMappingModule() {
    if (!animationMappingModulePromise) {
      const url = "/mapping/animation/app.js";
      animationMappingModulePromise = import(/* @vite-ignore */ url).then(
        (mod) => {
          if (typeof window.VcmiAnimationMapping?.mount === "function") {
            return window.VcmiAnimationMapping;
          }
          if (typeof mod?.mountAnimationMapping === "function") {
            return { mount: mod.mountAnimationMapping };
          }
          throw new Error(t("editors.defPairingNoMount"));
        }
      );
    }
    return animationMappingModulePromise;
  }

  function loadCutoutBoundaryModule() {
    if (!cutoutBoundaryModulePromise) {
      const url = "/cutout/boundary/app.js";
      cutoutBoundaryModulePromise = import(/* @vite-ignore */ url).then(
        (mod) => {
          if (typeof window.VcmiCutoutBoundary?.mount === "function") {
            return window.VcmiCutoutBoundary;
          }
          if (typeof mod?.mountCutoutBoundary === "function") {
            return { mount: mod.mountCutoutBoundary };
          }
          throw new Error(t("editors.defPairingNoMount"));
        }
      );
    }
    return cutoutBoundaryModulePromise;
  }

  function rewriteCssForShadow(cssText) {
    if (!cssText) {
      return "";
    }
    return cssText
      .replace(/:root\b/g, ":host")
      .replace(/(^|[},\s])html\s*,\s*body\b/gm, "$1:host, .shadow-body")
      .replace(/(^|[},\s])body\b/gm, "$1.shadow-body")
      .replace(/(^|[},\s])html\b/gm, "$1:host");
  }

  function extractBodyHtml(htmlText) {
    const parser = new DOMParser();
    const doc = parser.parseFromString(htmlText, "text/html");
    for (const script of Array.from(doc.body.querySelectorAll("script"))) {
      script.remove();
    }
    return doc.body.innerHTML;
  }

  function resolveRelativeUrl(input, baseUrl) {
    if (typeof input !== "string") {
      return input;
    }
    if (
      input.startsWith("http://")
      || input.startsWith("https://")
      || input.startsWith("data:")
      || input.startsWith("blob:")
      || input.startsWith("/")
    ) {
      return input;
    }
    return new URL(input, new URL(baseUrl, location.origin)).toString();
  }

  /**
   * 为原生 Shadow DOM 动态视图构建隔离的虚拟 document/window/location/fetch 运行时（零 iframe）。
   * 卸载时自动释放全部事件监听与定时器，隐藏时自动屏蔽全局键盘快捷键。
   */
  function createScopedRuntime({
    shadowRoot,
    bodyEl,
    baseUrl,
    initialUrl,
    isActive,
    windowOverrides = {},
    onUrlChange = null,
    onFetchComplete = null,
  }) {
    let destroyed = false;
    const activeTimers = new Set();
    const activeIntervals = new Set();
    const activeRafs = new Set();
    const boundWindowListeners = [];
    const boundDocumentListeners = [];
    const virtualUrl = new URL(initialUrl, location.origin);

    const virtualLocation = {
      get href() {
        return virtualUrl.href;
      },
      set href(next) {
        const parsed = new URL(String(next), virtualUrl.href);
        virtualUrl.href = parsed.href;
        onUrlChange?.(virtualUrl);
      },
      get origin() {
        return virtualUrl.origin;
      },
      get protocol() {
        return virtualUrl.protocol;
      },
      get host() {
        return virtualUrl.host;
      },
      get hostname() {
        return virtualUrl.hostname;
      },
      get port() {
        return virtualUrl.port;
      },
      get pathname() {
        return virtualUrl.pathname;
      },
      set pathname(value) {
        virtualUrl.pathname = value;
      },
      get search() {
        return virtualUrl.search;
      },
      set search(value) {
        virtualUrl.search = value;
      },
      get hash() {
        return virtualUrl.hash;
      },
      set hash(value) {
        virtualUrl.hash = value;
        onUrlChange?.(virtualUrl);
      },
      toString() {
        return virtualUrl.href;
      },
    };

    const virtualHistory = {
      replaceState(_state, _title, nextUrl) {
        if (nextUrl) {
          const parsed = new URL(String(nextUrl), virtualUrl.href);
          virtualUrl.href = parsed.href;
          onUrlChange?.(virtualUrl);
        }
      },
      pushState(_state, _title, nextUrl) {
        if (nextUrl) {
          const parsed = new URL(String(nextUrl), virtualUrl.href);
          virtualUrl.href = parsed.href;
          onUrlChange?.(virtualUrl);
        }
      },
    };

    function scopedFetch(input, init) {
      const resolved = typeof input === "string"
        ? resolveRelativeUrl(input, baseUrl)
        : input instanceof URL
          ? input.toString()
          : input;
      const method = String(init?.method || "GET").toUpperCase();
      return window.fetch(resolved, init).then((response) => {
        if (!destroyed && onFetchComplete) {
          try {
            onFetchComplete({ url: String(resolved), method, ok: response.ok, status: response.status });
          } catch {
            // Ignore hook errors.
          }
        }
        return response;
      });
    }

    const nativeImgSrcDesc = Object.getOwnPropertyDescriptor(HTMLImageElement.prototype, "src");
    function ScopedImage(width, height) {
      const img = width !== undefined
        ? new window.Image(width, height)
        : new window.Image();
      if (nativeImgSrcDesc?.get && nativeImgSrcDesc?.set) {
        Object.defineProperty(img, "src", {
          configurable: true,
          enumerable: true,
          get() {
            return nativeImgSrcDesc.get.call(this);
          },
          set(value) {
            nativeImgSrcDesc.set.call(
              this,
              typeof value === "string" ? resolveRelativeUrl(value, baseUrl) : value
            );
          },
        });
      }
      return img;
    }

    function wrapListener(type, listener) {
      return function wrapped(event) {
        if (destroyed) {
          return;
        }
        if (
          (type === "keydown" || type === "keyup" || type === "keypress")
          && !isActive()
        ) {
          return;
        }
        if (type === "beforeunload") {
          return;
        }
        if (typeof listener === "function") {
          return listener.call(this, event);
        }
        return listener?.handleEvent?.(event);
      };
    }

    const scopedDocument = new Proxy(document, {
      get(target, prop) {
        if (prop === "getElementById") {
          return (id) => shadowRoot.getElementById(id);
        }
        if (prop === "querySelector") {
          return (selector) => shadowRoot.querySelector(selector);
        }
        if (prop === "querySelectorAll") {
          return (selector) => shadowRoot.querySelectorAll(selector);
        }
        if (prop === "elementFromPoint") {
          return (x, y) => {
            if (typeof shadowRoot.elementFromPoint === "function") {
              return shadowRoot.elementFromPoint(x, y);
            }
            return target.elementFromPoint(x, y);
          };
        }
        if (prop === "elementsFromPoint") {
          return (x, y) => {
            if (typeof shadowRoot.elementsFromPoint === "function") {
              return shadowRoot.elementsFromPoint(x, y);
            }
            return target.elementsFromPoint(x, y);
          };
        }
        if (prop === "body" || prop === "documentElement") {
          return bodyEl;
        }
        if (prop === "activeElement") {
          return shadowRoot.activeElement || target.activeElement;
        }
        if (prop === "title") {
          return "";
        }
        if (prop === "addEventListener") {
          return (type, listener, options) => {
            const wrapped = wrapListener(type, listener);
            boundDocumentListeners.push({ type, listener, wrapped, options });
            target.addEventListener(type, wrapped, options);
          };
        }
        if (prop === "removeEventListener") {
          return (type, listener, options) => {
            const idx = boundDocumentListeners.findIndex(
              (entry) => entry.type === type && entry.listener === listener
            );
            if (idx >= 0) {
              const [removed] = boundDocumentListeners.splice(idx, 1);
              target.removeEventListener(type, removed.wrapped, removed.options);
            } else {
              target.removeEventListener(type, listener, options);
            }
          };
        }
        const value = Reflect.get(target, prop, target);
        return typeof value === "function" ? value.bind(target) : value;
      },
      set(target, prop, value) {
        if (prop === "title") {
          return true;
        }
        target[prop] = value;
        return true;
      },
    });

    const localProps = { ...windowOverrides };

    const scopedWindow = new Proxy(window, {
      get(target, prop) {
        if (prop in localProps) {
          return localProps[prop];
        }
        if (prop === "window" || prop === "self" || prop === "globalThis") {
          return scopedWindow;
        }
        if (prop === "document") {
          return scopedDocument;
        }
        if (prop === "location") {
          return virtualLocation;
        }
        if (prop === "history") {
          return virtualHistory;
        }
        if (prop === "fetch") {
          return scopedFetch;
        }
        if (prop === "Image") {
          return ScopedImage;
        }
        if (prop === "setTimeout") {
          return (fn, delay, ...args) => {
            if (destroyed) return 0;
            const id = target.setTimeout(() => {
              activeTimers.delete(id);
              if (!destroyed) fn(...args);
            }, delay);
            activeTimers.add(id);
            return id;
          };
        }
        if (prop === "clearTimeout") {
          return (id) => {
            activeTimers.delete(id);
            target.clearTimeout(id);
          };
        }
        if (prop === "setInterval") {
          return (fn, delay, ...args) => {
            if (destroyed) return 0;
            const id = target.setInterval(() => {
              if (!destroyed) fn(...args);
            }, delay);
            activeIntervals.add(id);
            return id;
          };
        }
        if (prop === "clearInterval") {
          return (id) => {
            activeIntervals.delete(id);
            target.clearInterval(id);
          };
        }
        if (prop === "requestAnimationFrame") {
          return (fn) => {
            if (destroyed) return 0;
            const id = target.requestAnimationFrame((ts) => {
              activeRafs.delete(id);
              if (!destroyed) fn(ts);
            });
            activeRafs.add(id);
            return id;
          };
        }
        if (prop === "cancelAnimationFrame") {
          return (id) => {
            activeRafs.delete(id);
            target.cancelAnimationFrame(id);
          };
        }
        if (prop === "addEventListener") {
          return (type, listener, options) => {
            const wrapped = wrapListener(type, listener);
            boundWindowListeners.push({ type, listener, wrapped, options });
            target.addEventListener(type, wrapped, options);
          };
        }
        if (prop === "removeEventListener") {
          return (type, listener, options) => {
            const idx = boundWindowListeners.findIndex(
              (entry) => entry.type === type && entry.listener === listener
            );
            if (idx >= 0) {
              const [removed] = boundWindowListeners.splice(idx, 1);
              target.removeEventListener(type, removed.wrapped, removed.options);
            } else {
              target.removeEventListener(type, listener, options);
            }
          };
        }
        const value = Reflect.get(target, prop, target);
        return typeof value === "function" ? value.bind(target) : value;
      },
      set(target, prop, value) {
        localProps[prop] = value;
        return true;
      },
      has(target, prop) {
        return prop in localProps || prop in target;
      },
    });

    function dispatchVirtualResize() {
      if (destroyed) return;
      for (const entry of [...boundWindowListeners]) {
        if (entry.type === "resize") {
          try {
            entry.wrapped(new Event("resize"));
          } catch {
            // Ignore resize handler errors.
          }
        }
      }
    }

    function dispatchVirtualHashChange(nextHash) {
      if (destroyed) return;
      virtualUrl.hash = nextHash;
      for (const entry of [...boundWindowListeners]) {
        if (entry.type === "hashchange") {
          try {
            entry.wrapped(new Event("hashchange"));
          } catch {
            // Ignore hashchange errors.
          }
        }
      }
    }

    function destroy() {
      destroyed = true;
      for (const id of activeTimers) window.clearTimeout(id);
      for (const id of activeIntervals) window.clearInterval(id);
      for (const id of activeRafs) window.cancelAnimationFrame(id);
      activeTimers.clear();
      activeIntervals.clear();
      activeRafs.clear();
      for (const entry of boundWindowListeners) {
        window.removeEventListener(entry.type, entry.wrapped, entry.options);
      }
      boundWindowListeners.length = 0;
      for (const entry of boundDocumentListeners) {
        document.removeEventListener(entry.type, entry.wrapped, entry.options);
      }
      boundDocumentListeners.length = 0;
    }

    return {
      window: scopedWindow,
      document: scopedDocument,
      location: virtualLocation,
      history: virtualHistory,
      fetch: scopedFetch,
      Image: ScopedImage,
      dispatchVirtualResize,
      dispatchVirtualHashChange,
      destroy,
    };
  }

  function createShadowContainer(hostEl, cssTexts = [], extraCss = "") {
    hostEl.replaceChildren();
    const shadowRoot = hostEl.attachShadow({ mode: "open" });
    const style = document.createElement("style");
    style.textContent = [
      ":host { display: block; width: 100%; height: 100%; overflow: hidden; }",
      ":host([hidden]) { display: none !important; }",
      ".shadow-body { width: 100%; height: 100%; overflow: hidden; display: flex; flex-direction: column; }",
      ...cssTexts.map(rewriteCssForShadow),
      extraCss,
    ].join("\n\n");
    const bodyEl = document.createElement("div");
    bodyEl.className = "shadow-body";
    shadowRoot.append(style, bodyEl);
    return { shadowRoot, bodyEl };
  }

  // ==================== 1. DEF Pairing 原生挂载 ====================
  async function mountDefPairing(hostEl, context) {
    const [mod, stylesCss] = await Promise.all([
      loadDefPairingModule(),
      fetchTextCached("/mapping/def-pairing/styles.css"),
    ]);

    const extraCss = `
      .shadow-body {
        background: var(--bg, #f3f4f6);
        color: var(--text, #1f2933);
        font: 13px/1.45 "Segoe UI", "Microsoft YaHei UI", sans-serif;
      }
      #app {
        width: 100%;
        height: 100%;
        min-height: 0;
        display: flex;
        flex-direction: column;
        overflow: hidden;
      }
      #app > .workspace,
      .workspace {
        height: 100% !important;
        min-height: 0 !important;
      }
    `;
    const { bodyEl } = createShadowContainer(hostEl, [stylesCss], extraCss);
    const appMount = document.createElement("div");
    appMount.id = "app";
    bodyEl.appendChild(appMount);

    const resolvedPair = context.params.pair
      || (
        context.params.leftId !== undefined
        && context.params.leftId !== null
        && context.params.leftId !== ""
          ? `${context.params.leftId}:${context.params.leftFrame ?? 0}`
          : ""
      );

    const handle = mod.mount(appMount, {
      embedded: true,
      mod: context.params.mod || "data",
      config: context.params.config || "Real-ESRGAN",
      mapping: context.params.mapping || "",
      pair: resolvedPair,
      isActive: context.isActive,
      onOpenTab: context.openDynamicTab,
      onJumpResource: context.jumpToResource,
      onMetaChange: context.setMeta,
      onDataChanged: context.notifyDataChanged,
      onCloseSelf: context.closeSelf,
    });

    return {
      updateParams(nextParams) {
        handle?.updateParams?.(nextParams);
      },
      activate(info) {
        handle?.activate?.(info);
      },
      deactivate() {
        handle?.deactivate?.();
      },
      async save() {
        if (typeof handle?.save === "function") {
          return handle.save();
        }
        return true;
      },
      unmount() {
        handle?.unmount?.();
      },
    };
  }

  async function loadContourBundle() {
    if (assetCache.has("contour:native-bundle")) {
      return assetCache.get("contour:native-bundle");
    }
    const promise = (async () => {
      try {
        const res = await fetch("/cutout/contour/api/native-bundle", { cache: "no-store" });
        if (res.ok) {
          const payload = await res.json();
          if (payload && payload.ok !== false) {
            return payload;
          }
        }
      } catch {
        // Fall back to parsing /cutout/contour/ HTML for older running server instances.
      }
      const htmlRes = await fetch("/cutout/contour/", { cache: "no-store" });
      if (!htmlRes.ok) {
        const err = await htmlRes.json().catch(() => ({}));
        throw new Error(err.error || t("editors.contourHtmlFailed", { status: htmlRes.status }));
      }
      const html = await htmlRes.text();
      const dataMarker = "window.CPRSMALL_CONTOUR_DATA = ";
      const markerPos = html.indexOf(dataMarker);
      const dataStart = markerPos >= 0 ? markerPos + dataMarker.length : -1;
      const dataEnd = dataStart >= 0 ? html.indexOf(";</script>", dataStart) : -1;
      if (dataStart < 0 || dataEnd < 0) {
        throw new Error(t("editors.contourMissingData"));
      }
      const data = JSON.parse(html.slice(dataStart, dataEnd));
      const styleStart = html.indexOf("<style>");
      const styleEnd = styleStart >= 0 ? html.indexOf("</style>", styleStart) : -1;
      const baseCss = styleStart >= 0 && styleEnd > styleStart
        ? html.slice(styleStart + 7, styleEnd)
        : "";
      const appTag = html.indexOf('<script src="app.js"></script>');
      const engStart = appTag >= 0 ? html.indexOf("<script>", appTag) : -1;
      const engEnd = engStart >= 0 ? html.indexOf("</script>", engStart) : -1;
      if (engStart < 0 || engEnd <= engStart) {
        throw new Error(t("editors.contourMissingEngine"));
      }
      const engineScript = html.slice(engStart + 8, engEnd);
      const extractById = (tagName, id) => {
        const open = `<${tagName} id="${id}">`;
        const s = html.indexOf(open);
        const e = s >= 0 ? html.indexOf(`</${tagName}>`, s) : -1;
        return s >= 0 && e > s ? html.slice(s + open.length, e) : "";
      };
      return {
        ok: true,
        data,
        baseCss,
        workbenchCss: extractById("style", "contour-workbench-style"),
        mappingPanelScript: extractById("script", "mapping-panel-script"),
        workbenchScript: extractById("script", "contour-workbench-script"),
        engineScript,
      };
    })().catch((error) => {
      assetCache.delete("contour:native-bundle");
      throw error;
    });
    assetCache.set("contour:native-bundle", promise);
    return promise;
  }

  // ==================== 2. Manual Contour 原生挂载 ====================
  async function mountContour(hostEl, context) {
    const bundle = await loadContourBundle();
    if (!customElements.get("mapping-panel") && bundle.mappingPanelScript) {
      new Function(bundle.mappingPanelScript)();
    }
    await loadClassicScriptOnce("/cutout/contour/app.js");

    const extraCss = `
      .shadow-body {
        height: 100%;
        overflow: hidden;
        background: var(--page, #f3f4f6);
        color: var(--text, #1f2933);
        font: 13px/1.45 "Segoe UI", "Microsoft YaHei UI", system-ui, sans-serif;
      }
      #app {
        width: 100%;
        height: 100%;
        min-height: 0;
        overflow: hidden;
      }
      main {
        height: 100% !important;
      }
    `;
    const { shadowRoot, bodyEl } = createShadowContainer(
      hostEl,
      [bundle.baseCss || "", bundle.workbenchCss || ""],
      extraCss
    );
    const appMount = document.createElement("div");
    appMount.id = "app";
    bodyEl.appendChild(appMount);

    let vueApp = null;
    if (typeof window.VcmiContourEditor?.mount === "function") {
      vueApp = window.VcmiContourEditor.mount(appMount);
    } else {
      throw new Error(t("editors.contourNoMount"));
    }

    const dataCopy = structuredClone(bundle.data || {});
    dataCopy.source = "/cutout/contour/api/source-atlas";

    const url = new URL("/cutout/contour/", location.origin);
    if (context.params.mapping) {
      url.searchParams.set("mapping", context.params.mapping);
    }
    if (context.params.mod) {
      url.searchParams.set("mod", context.params.mod);
    }
    if (context.params.config) {
      url.searchParams.set("config", context.params.config);
    }
    if (context.params.pair) {
      url.hash = `#pair=${encodeURIComponent(context.params.pair)}`;
    } else if (
      context.params.frame !== ""
      && context.params.frame !== null
      && context.params.frame !== undefined
      && Number.isInteger(Number(context.params.frame))
    ) {
      url.hash = `#frame=${Number(context.params.frame)}`;
    }

    let contourSaveButton = null;
    const runtime = createScopedRuntime({
      shadowRoot,
      bodyEl,
      baseUrl: "/cutout/contour/",
      initialUrl: url.href,
      isActive: context.isActive,
      windowOverrides: {
        CPRSMALL_CONTOUR_DATA: dataCopy,
        __vcmiContourShellBridge: {
          onDirtyChange(dirty) {
            context.setMeta({ dirty: Boolean(dirty) });
          },
        },
      },
      onUrlChange(nextUrl) {
        const hashParams = new URLSearchParams(nextUrl.hash.replace(/^#/, ""));
        const pair = hashParams.get("pair") || "";
        const frame = hashParams.get("frame") || (pair.includes(":") ? pair.split(":").pop() : "");
        const nextMeta = {};
        if (frame !== "") {
          nextMeta.subtitle = `#${frame}`;
        }
        const nextParams = {};
        if (pair) {
          nextParams.pair = pair;
          const parsedFrame = Number(frame);
          if (Number.isInteger(parsedFrame) && parsedFrame >= 0) {
            nextParams.frame = parsedFrame;
          }
        } else if (frame !== "" && Number.isInteger(Number(frame))) {
          nextParams.pair = "";
          nextParams.frame = Number(frame);
        }
        if (Object.keys(nextParams).length) {
          nextMeta.params = nextParams;
        }
        if (Object.keys(nextMeta).length) {
          context.setMeta(nextMeta);
        }
      },
      onFetchComplete({ url: reqUrl, method, ok }) {
        if (
          ok
          && method === "POST"
          && (
            reqUrl.includes("/api/mapping-pair/save/")
            || reqUrl.includes("/api/manual-masks/")
            || reqUrl.includes("/api/manual-contours/")
          )
        ) {
          context.setMeta({ dirty: false });
          context.notifyDataChanged({
            scope: "mask",
            mapping: context.params.mappingShort || context.params.mapping || "",
          });
        }
      },
    });

    const combinedScript = `${bundle.engineScript}\n;\n${bundle.workbenchScript}`;
    const runner = new Function(
      "window",
      "self",
      "document",
      "location",
      "history",
      "fetch",
      "Image",
      "setTimeout",
      "clearTimeout",
      "setInterval",
      "clearInterval",
      "requestAnimationFrame",
      "cancelAnimationFrame",
      combinedScript
    );
    runner(
      runtime.window,
      runtime.window,
      runtime.document,
      runtime.location,
      runtime.history,
      runtime.fetch,
      runtime.Image,
      runtime.window.setTimeout,
      runtime.window.clearTimeout,
      runtime.window.setInterval,
      runtime.window.clearInterval,
      runtime.window.requestAnimationFrame,
      runtime.window.cancelAnimationFrame
    );

    contourSaveButton = shadowRoot.getElementById("saveButton");
    const syncDirtyFromButton = () => {
      if (!contourSaveButton) return;
      const flag = contourSaveButton.dataset?.dirty;
      if (flag === "true" || flag === "false") {
        context.setMeta({ dirty: flag === "true" });
      }
    };
    const observer = contourSaveButton
      ? new MutationObserver(syncDirtyFromButton)
      : null;
    if (observer && contourSaveButton) {
      observer.observe(contourSaveButton, {
        attributes: true,
        attributeFilter: ["data-dirty"],
      });
      syncDirtyFromButton();
    }

    const mappingPanelEl = shadowRoot.querySelector("mapping-panel");
    return {
      updateParams(nextParams) {
        if (nextParams?.pair && typeof nextParams.pair === "string" && nextParams.pair.includes(":")) {
          const [rawLeftId, rawFrame] = nextParams.pair.split(":");
          const leftId = Number(rawLeftId);
          const frameIndex = Number(rawFrame);
          if (mappingPanelEl && Number.isInteger(leftId) && Number.isInteger(frameIndex)) {
            mappingPanelEl.dispatchEvent(
              new CustomEvent("select-frame", { detail: { leftId, frameIndex } })
            );
            return;
          }
          runtime.dispatchVirtualHashChange(`#pair=${encodeURIComponent(nextParams.pair)}`);
        } else if (Number.isInteger(Number(nextParams?.frame))) {
          runtime.dispatchVirtualHashChange(`#frame=${Number(nextParams.frame)}`);
        }
      },
      activate() {
        runtime.dispatchVirtualResize();
      },
      deactivate() {},
      async save() {
        if (typeof runtime.window.__vcmiContourApi?.save === "function") {
          const ok = await runtime.window.__vcmiContourApi.save();
          if (ok) {
            context.setMeta({ dirty: false });
          }
          return Boolean(ok);
        }
        if (contourSaveButton && !contourSaveButton.disabled) {
          contourSaveButton.click();
          await new Promise((resolve) => setTimeout(resolve, 250));
        }
        syncDirtyFromButton();
        return contourSaveButton?.dataset?.dirty !== "true";
      },
      unmount() {
        observer?.disconnect();
        runtime.destroy();
        vueApp?.unmount?.();
      },
    };
  }

  // ==================== 3. Animation Mapping 原生挂载 ====================
  async function mountAnimationMapping(hostEl, context) {
    const [mod, stylesCss] = await Promise.all([
      loadAnimationMappingModule(),
      fetchTextCached("/mapping/animation/styles.css"),
    ]);

    const extraCss = `
      .shadow-body {
        height: 100%;
        overflow: hidden;
        background: var(--bg, #f3f4f6);
        color: var(--text, #26313d);
      }
      #app {
        width: 100%;
        height: 100%;
        min-height: 0;
        display: flex;
        flex-direction: column;
        overflow: hidden;
      }
    `;
    const { bodyEl } = createShadowContainer(hostEl, [stylesCss], extraCss);
    const appMount = document.createElement("div");
    appMount.id = "app";
    bodyEl.appendChild(appMount);

    const handle = mod.mount(appMount, {
      embedded: true,
      title: context.title || "",
      params: { ...context.params },
      isActive: context.isActive,
      onMetaChange: context.setMeta,
      onDataChanged: context.notifyDataChanged,
      onCloseSelf: context.closeSelf,
    });

    return {
      updateParams(nextParams) {
        return handle?.updateParams?.(nextParams || {});
      },
      activate(info) {
        handle?.activate?.(info);
      },
      deactivate() {
        handle?.deactivate?.();
      },
      async save() {
        if (typeof handle?.save === "function") {
          return handle.save();
        }
        return true;
      },
      unmount() {
        handle?.unmount?.();
      },
    };
  }

  // ==================== 4. Cutout Boundary 原生挂载 ====================
  async function mountCutoutBoundary(hostEl, context) {
    const [mod, stylesCss] = await Promise.all([
      loadCutoutBoundaryModule(),
      fetchTextCached("/cutout/boundary/styles.css"),
    ]);

    const extraCss = `
      .shadow-body {
        height: 100%;
        overflow: hidden;
        background: var(--background, #191c20);
        color: var(--foreground, #f0eee8);
      }
      #app {
        width: 100%;
        height: 100%;
        min-height: 0;
        display: flex;
        flex-direction: column;
        overflow: hidden;
      }
      .workspace {
        flex: 1 1 auto;
        min-height: 0 !important;
        height: auto !important;
      }
    `;
    const { bodyEl } = createShadowContainer(hostEl, [stylesCss], extraCss);
    const appMount = document.createElement("div");
    appMount.id = "app";
    bodyEl.appendChild(appMount);

    const handle = mod.mount(appMount, {
      embedded: true,
      title: context.title || "",
      params: { ...context.params },
      isActive: context.isActive,
      onMetaChange: context.setMeta,
      onDataChanged: context.notifyDataChanged,
      onCloseSelf: context.closeSelf,
    });

    return {
      updateParams(nextParams) {
        return handle?.updateParams?.(nextParams || {});
      },
      activate(info) {
        handle?.activate?.(info);
      },
      deactivate() {
        handle?.deactivate?.();
      },
      async save() {
        if (typeof handle?.save === "function") {
          return handle.save();
        }
        return true;
      },
      unmount() {
        handle?.unmount?.();
      },
    };
  }

  // ==================== 5. Image Process 原生 Vue 挂载 ====================
  async function mountImageProcess(hostEl, context) {
    hostEl.replaceChildren();
    const mountEl = document.createElement("div");
    mountEl.className = "image-process-host";
    hostEl.appendChild(mountEl);

    let vm = null;
    const app = createApp(ImageProcessEditor, {
      params: { ...(context.params || {}) },
      isActive: context.isActive,
      onMetaChange: context.setMeta,
      onDataChanged: context.notifyDataChanged,
      onCloseSelf: context.closeSelf,
    });
    vm = app.mount(mountEl);

    return {
      updateParams(nextParams) {
        return vm?.updateParams?.(nextParams || {});
      },
      activate() {},
      deactivate() {},
      async save() {
        if (typeof vm?.save === "function") {
          return vm.save();
        }
        return true;
      },
      unmount() {
        app.unmount();
        hostEl.replaceChildren();
      },
    };
  }

  const ADAPTERS = {
    "def-pairing": mountDefPairing,
    "contour": mountContour,
    "animation-mapping": mountAnimationMapping,
    "cutout-boundary": mountCutoutBoundary,
    "image-process": mountImageProcess,
  };

export async function mountNativeEditor(kind, hostEl, context) {
  const adapter = ADAPTERS[kind];
  if (!adapter) {
    throw new Error(t("editors.unsupportedKind", { kind }));
  }
  return adapter(hostEl, context);
}

if (typeof window !== "undefined") {
  window.VcmiNativeEditors = { mount: mountNativeEditor };
}
