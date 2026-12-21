import { createApp } from "vue";
import App from "./App.vue";

export function mount(target) {
  const app = createApp(App);
  app.mount(target);
  return app;
}

if (typeof window !== "undefined") {
  window.VcmiContourEditor = { mount };
  if (
    window.location.pathname.startsWith("/cutout/contour")
    && document.getElementById("app")
  ) {
    mount("#app");
  }
}
