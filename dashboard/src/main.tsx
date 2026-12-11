import { StrictMode } from "react";
import { createRoot } from "react-dom/client";
import { App } from "./App";
import { ServerSentEventsSource } from "./api/metricsSource";
import "./styles.css";

// Composition root of the dashboard: pick the concrete metrics transport.
const source = new ServerSentEventsSource({ baseUrl: import.meta.env.VITE_ROUTER_URL ?? "" });

createRoot(document.getElementById("root")!).render(
  <StrictMode>
    <App source={source} />
  </StrictMode>,
);
