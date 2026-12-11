/// <reference types="vitest" />
import { defineConfig } from "vite";
import react from "@vitejs/plugin-react";

// During development the router runs on :8080; proxy its API so the dashboard
// can use relative URLs both in dev and when served by the router itself.
const router = process.env.ROUTER_URL ?? "http://127.0.0.1:8080";

export default defineConfig({
  plugins: [react()],
  server: {
    proxy: {
      "/api": { target: router, changeOrigin: true },
      "/metrics": { target: router, changeOrigin: true },
    },
  },
  test: {
    environment: "jsdom",
    globals: true,
  },
});
