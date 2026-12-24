import { createApp } from "vue";
import App from "./App.vue";
import "../styles.css";

export function mountAnimationMapping(mountTarget, shellContext = null) {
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
  window.VcmiAnimationMapping = { mount: mountAnimationMapping };
  if (
    window.location.pathname.startsWith("/mapping/animation")
    && document.getElementById("app")
  ) {
    mountAnimationMapping("#app", null);
  }
}
