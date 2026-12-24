import { createApp } from "vue";
import App from "./App.vue";
import "../styles.css";

export function mountCutoutBoundary(mountTarget, shellContext = null) {
  const app = createApp(App, { shellContext });
  const vm = app.mount(mountTarget);
  return {
    updateParams(nextParams) {
      return vm?.updateParams?.(nextParams);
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
  window.VcmiCutoutBoundary = { mount: mountCutoutBoundary };
  if (
    window.location.pathname.startsWith("/cutout/boundary")
    && document.getElementById("app")
  ) {
    mountCutoutBoundary("#app", null);
  }
}
