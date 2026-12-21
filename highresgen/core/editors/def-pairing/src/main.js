import { createApp } from "vue";
import App from "./App.vue";
import "../styles.css";
import "./vue.css";

export function mountDefPairing(mountTarget, shellContext = null) {
  const app = createApp(App, { shellContext });
  const vm = app.mount(mountTarget);
  return {
    updateParams(nextParams) {
      vm?.updateParams?.(nextParams);
    },
    activate(info) {
      vm?.activate?.(info);
    },
    deactivate() {
      vm?.deactivate?.();
    },
    save() {
      return vm?.save?.() ?? Promise.resolve(true);
    },
    unmount() {
      app.unmount();
    },
  };
}

if (typeof window !== "undefined") {
  window.VcmiDefPairing = { mount: mountDefPairing };
  if (
    window.location.pathname.startsWith("/mapping/def-pairing")
    && document.getElementById("app")
  ) {
    mountDefPairing("#app", null);
  }
}
