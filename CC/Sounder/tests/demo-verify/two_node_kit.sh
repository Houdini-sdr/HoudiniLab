#!/bin/bash
# usage: two_node_kit.sh pre|seat|demo <tx_advance> <host-plugin prefix> [<examples dir>] < /dev/null
# The two-node dual-band run in three phases, on the rig host, from this checkout:
#   pre   the links, the setup check, the packet gate's counts; exits nonzero
#         when any of them fails, so `pre && seat` stops on a failed check
#   seat  a 150 s run at <tx_advance>: run_summary prints the pilot seat
#         (pilot_grid_off) and the log carries the converter latencies
#   demo  a 600 s run at <tx_advance>, then the packet gate's counts again
# seat and demo also run pacer_core_check.py 45 s into the run, while the run
# streams (a check with nothing streaming finds no flow and always passes).
# The exit status of seat and demo is the run's verdict, or 3 when the verdict
# passed and the pacer check did not.
# The cabling is the swap topology's (the BS on its config's first address, the
# client on the second); confirm it before `pre`. A <tx_advance> other than the
# config's own runs from a copy under $OUT, so the checkout stays clean.
# Environment: OUT (default ~/app_archive/two_node), VENV (default
# ~/houdini_test, also handed to demo_run.sh), CORES (default 16,18,19),
# CONF_FILE (default files/houdini-dualband-xw-steer-slots.json, the demo; a relative
# path is read from CC/Sounder, else from the calling directory; another config's
# runs and copies carry its name, so the demo's are not overwritten).
PHASE=${1:?pre|seat|demo}
TXADV=${2:?tx_advance}
PREFIX=${3:?host-plugin prefix}
EXAMPLES=${4:-}
HERE=$(cd "$(dirname "$0")" && pwd)
CALLER=$PWD
cd "$HERE/../.." || exit 2                     # CC/Sounder
OUT=${OUT:-$HOME/app_archive/two_node}
VENV=${VENV:-$HOME/houdini_test}
DEMO_CONF=files/houdini-dualband-xw-steer-slots.json
BASE=${CONF_FILE:-$DEMO_CONF}
case $BASE in /*) ;; *) [ -f "$BASE" ] || BASE=$CALLER/$BASE ;; esac
[ -f "$BASE" ] || { echo "no config ${CONF_FILE:-$DEMO_CONF} (in CC/Sounder or $CALLER)"; exit 2; }
NAME=; [ "$(realpath "$BASE")" = "$(realpath "$DEMO_CONF")" ] || NAME=$(basename "$BASE" .json | sed 's/^houdini-//')_
TOPO=files/topology-houdini-dualband-swap.json
CORES=${CORES:-16,18,19}
mkdir -p "$OUT"
source "$VENV/bin/activate" || exit 2
export LD_LIBRARY_PATH=$VIRTUAL_ENV/lib

CONF=$BASE
if [ "$(python3 -c "import json,sys; print(json.load(open(sys.argv[1]))['tx_advance'][0])" "$BASE")" != "$TXADV" ]; then
  CONF=$OUT/conf-${NAME}txadv$TXADV.json
  python3 - "$BASE" "$CONF" "$TXADV" <<'PY' || exit 2
import json, sys
d = json.load(open(sys.argv[1]))
d["tx_advance"] = [int(sys.argv[3])]
d["_tx_advance_note"] = "A COPY for the seat read: tx_advance %s, not the committed value. " % sys.argv[3] + d.get("_tx_advance_note", "")
json.dump(d, open(sys.argv[2], "w"), indent=1)
PY
fi
NODES=$(python3 -c "import json;t=json.load(open('$TOPO'));print(t['BaseStations']['BS0']['sdr'][0], *t['Clients']['sdr'])")
BS=${NODES%% *}
EX=(); [ -n "$EXAMPLES" ] && EX=(--examples "$EXAMPLES")

case $PHASE in
  pre)
    FAILED=
    ip -br link show | grep -E '^enp1s0f'
    ip neigh show | grep -E '^192\.168\.[56]\.'
    python3 csi_gui/check_setup.py --conf "$CONF" --topology "$TOPO" --soapy-root "$PREFIX" "${EX[@]}" ||
      FAILED="$FAILED check_setup"
    # shellcheck disable=SC2086  # NODES is a list of addresses
    python3 tests/demo-verify/reg_snap.py before $NODES --soapy-root "$PREFIX" || FAILED="$FAILED reg_snap"
    [ -z "$FAILED" ] || { echo "== pre FAILED:$FAILED"; exit 1; }
    echo "== pre ok"
    ;;
  seat|demo)
    SECS=150; [ "$PHASE" = demo ] && SECS=600
    pgrep -x sounder && { echo "a sounder already runs: refusing"; exit 3; }
    TAG=two_node_${PHASE}_$NAME$TXADV
    # run_rung.sh writes this run's name here before it launches anything; a
    # stale one from an earlier run of the same tag would name that run's
    # directory if this launch fails first.
    rm -f "ap79_runs/$TAG.current"
    PACER=$OUT/pacer_${PHASE}_$NAME$TXADV.txt
    rm -f "$PACER"
    ( sleep 45; python3 tests/demo-verify/pacer_core_check.py --cores "$CORES" > "$PACER" 2>&1; echo "rc=$?" >> "$PACER" ) &
    PACER_PID=$!
    bash tests/demo-verify/demo_run.sh --venv "$VENV" --topology "$TOPO" --core-map main=16 "$TAG" "$CONF" "$SECS" \
      "$PREFIX" "AP-140 $PHASE, tx_advance $TXADV, BS $BS"
    RC=$?
    wait "$PACER_PID"
    echo "== pacer check (45 s in): $(tr '\n' ' ' < "$PACER" 2>/dev/null)"
    R=$(cat "ap79_runs/$TAG.current" 2>/dev/null)
    if [ -z "$R" ] || [ ! -d "ap79_runs/DEMO/$R" ]; then
      echo "== no run directory filed for this launch (verdict rc=$RC)"
      [ "$RC" -ne 0 ] || RC=1
    else
      echo "== run dir: ap79_runs/DEMO/$R (verdict rc=$RC)"
      grep -h 'CONVERTER_LATENCY' "ap79_runs/DEMO/$R"/*.log 2>/dev/null | sort -u | head -8
    fi
    if [ "$PHASE" = demo ]; then
      # shellcheck disable=SC2086
      python3 tests/demo-verify/reg_snap.py after $NODES --soapy-root "$PREFIX"
    fi
    if [ "$RC" -eq 0 ] && ! grep -q '^rc=0$' "$PACER" 2>/dev/null; then
      echo "== the verdict passed but the pacer check did not (see $PACER)"
      RC=3
    fi
    exit $RC
    ;;
  *) echo "phase: pre, seat or demo"; exit 2;;
esac
