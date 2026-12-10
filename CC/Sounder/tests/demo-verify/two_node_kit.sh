#!/bin/bash
# usage: two_node_kit.sh pre|seat|demo <tx_advance> <host-plugin prefix> [<examples dir>] < /dev/null
# The two-node dual-band run in three phases, on the rig host, from this checkout:
#   pre   the links, the setup check, the pacer's cores, the packet gate's counts
#   seat  a 150 s run at <tx_advance>: run_summary prints the pilot seat
#         (pilot_grid_off) and the log carries the converter latencies
#   demo  a 600 s run at <tx_advance>, then the packet gate's counts again
# The cabling is the swap topology's (the BS on its config's first address, the
# client on the second); confirm it before `pre`. A <tx_advance> other than the
# config's own runs from a copy under $OUT, so the checkout stays clean.
PHASE=${1:?pre|seat|demo}
TXADV=${2:?tx_advance}
PREFIX=${3:?host-plugin prefix}
EXAMPLES=${4:-}
HERE=$(cd "$(dirname "$0")" && pwd)
cd "$HERE/../.." || exit 2                     # CC/Sounder
OUT=${OUT:-$HOME/app_archive/two_node}
BASE=files/houdini-dualband-xw-steer-slots.json
TOPO=files/topology-houdini-dualband-swap.json
CORES=${CORES:-16,18,19}
mkdir -p "$OUT"
source "${VENV:-$HOME/houdini_test}/bin/activate"
export LD_LIBRARY_PATH=$VIRTUAL_ENV/lib

CONF=$BASE
if [ "$(python3 -c "import json,sys; print(json.load(open('$BASE'))['tx_advance'][0])")" != "$TXADV" ]; then
  CONF=$OUT/conf-txadv$TXADV.json
  python3 - "$BASE" "$CONF" "$TXADV" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
d["tx_advance"] = [int(sys.argv[3])]
d["_tx_advance_note"] = "A COPY for the seat read: tx_advance %s, not the committed value. " % sys.argv[3] + d.get("_tx_advance_note", "")
json.dump(d, open(sys.argv[2], "w"), indent=1)
PY
fi
BS=$(python3 -c "import json; print(json.load(open('$TOPO'))['BaseStations']['BS0']['sdr'][0])")
EX=(); [ -n "$EXAMPLES" ] && EX=(--examples "$EXAMPLES")

case $PHASE in
  pre)
    ip -br link show | grep -E '^enp1s0f'
    ip neigh show | grep -E '^192\.168\.[56]\.'
    python3 csi_gui/check_setup.py --conf "$CONF" --topology "$TOPO" --soapy-root "$PREFIX" "${EX[@]}"
    python3 tests/demo-verify/pacer_core_check.py --cores "$CORES"
    python3 tests/demo-verify/reg_snap.py before $(python3 -c "import json;t=json.load(open('$TOPO'));print(t['BaseStations']['BS0']['sdr'][0], *t['Clients']['sdr'])") --soapy-root "$PREFIX"
    ;;
  seat|demo)
    SECS=150; [ "$PHASE" = demo ] && SECS=600
    pgrep -x sounder && { echo "a sounder already runs: refusing"; exit 3; }
    bash tests/demo-verify/demo_run.sh --topology "$TOPO" --core-map main=16 "two_node_${PHASE}_$TXADV" "$CONF" "$SECS" \
      "$PREFIX" "AP-140 $PHASE, tx_advance $TXADV, BS $BS"
    RC=$?
    LOG=$(ls -td ap79_runs/DEMO/two_node_${PHASE}_${TXADV}_*/ 2>/dev/null | head -1)
    echo "== run dir: $LOG (verdict rc=$RC)"
    [ -n "$LOG" ] && grep -h 'CONVERTER_LATENCY' "$LOG"/*.log 2>/dev/null | sort -u | head -8
    if [ "$PHASE" = demo ]; then
      python3 tests/demo-verify/reg_snap.py after $(python3 -c "import json;t=json.load(open('$TOPO'));print(t['BaseStations']['BS0']['sdr'][0], *t['Clients']['sdr'])") --soapy-root "$PREFIX"
    fi
    exit $RC
    ;;
  *) echo "phase: pre, seat or demo"; exit 2;;
esac
