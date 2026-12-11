#!/usr/bin/env bash
# Starts two fake upstreams and the router, then drives some traffic.
# Usage: [TELEMETRY=auto|nvml|mock|mock-stress|none] [REQUESTS=60] scripts/demo.sh [build-dir]
set -euo pipefail

BUILD_DIR="${1:-build}"
BIN="$BUILD_DIR/apps"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
DASHBOARD="$ROOT/dashboard/dist"

pids=()
cleanup() { kill "${pids[@]}" 2>/dev/null || true; }
trap cleanup EXIT

"$BIN/fake-upstream" --port 9001 --model light-model --tps 120 --ttft-ms 40 & pids+=($!)
"$BIN/fake-upstream" --port 9002 --model heavy-model --tps 35 --ttft-ms 250 & pids+=($!)

ROUTER_ARGS=(--config "$ROOT/config/router.example.json" --telemetry "${TELEMETRY:-auto}")
[[ -d "$DASHBOARD" ]] && ROUTER_ARGS+=(--dashboard "$DASHBOARD")
"$BIN/inference-router" "${ROUTER_ARGS[@]}" & pids+=($!)

sleep 1
echo "Dashboard: http://127.0.0.1:8080/  ·  Prometheus: http://127.0.0.1:8080/metrics"
"$BIN/ir-loadgen" --requests "${REQUESTS:-60}" --concurrency 4
echo "Press Ctrl+C to stop."
wait
