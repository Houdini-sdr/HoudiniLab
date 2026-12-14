#!/usr/bin/env python3
"""Drive a running control dashboard (demo_dashboard.sh) the way an operator does,
through its own HTTP API, and judge what the page would show.

usage: dashboard_rehearsal.py [--url http://127.0.0.1:8080] [--conf files/...json]
                              [--label "Demo, cabled"] [--run-s 180] [--again-s 60]

The steps, each one a button on the page:
  1. the page's control answers, and offers the config under its label;
  2. Check (the full check_setup.py, radios opened): no FAIL;
  3. Start: the quick check, the teardown, then the sounder running on its
     first attempt;
  4. for --run-s, the page's live feed (/stream): every antenna the run names
     keeps updating (no card stale past the warm-up) with an MER, and the
     client's sync record is on the page (its states and beacon SNR are
     printed, not judged); the sounder never restarts;
  5. Stop: the state reads stopped and no sounder process is left on the
     host this runs on (run it on the rig host: through a tunnel that check
     reads the wrong machine);
  6. Start again and --again-s of the same checks (the re-arm after a Stop),
     then Stop.
Exit 0 when every step passed, 1 otherwise; each verdict line says which.
A session that ends early (a failed step, an API error) still sends Stop.
It opens no radio itself: everything goes through the dashboard.
"""
import argparse
import json
import statistics
import subprocess
import sys
import threading
import time
import urllib.error
import urllib.request



def get(url, timeout=5):
    with urllib.request.urlopen(url, timeout=timeout) as r:
        return json.load(r)


def post(base, cmd, conf):
    body = json.dumps({"cmd": cmd, "conf": conf}).encode()
    req = urllib.request.Request(base + "/control", data=body, method="POST",
                                 headers={"Content-Type": "application/json"})
    try:
        with urllib.request.urlopen(req, timeout=5) as r:
            return r.status, json.load(r)
    except urllib.error.HTTPError as e:
        return e.code, json.load(e)


class Feed(threading.Thread):
    """Reads /stream and keeps, per antenna, its updates and MER points; per sync
    tid its states. Daemon: dropped when the run ends."""

    def __init__(self, base):
        super().__init__(daemon=True)
        self.base = base
        self.lock = threading.Lock()
        self.events = 0
        self.ant = {}   # id -> {"frames": set, "mer": [(t, db)], "last_t": t}
        self.sync = {}  # tid -> {"states": {state: n}, "snr": [..]}
        self.t0 = time.monotonic()
        self.error = None

    def run(self):
        try:
            with urllib.request.urlopen(self.base + "/stream", timeout=30) as r:
                buf = b""
                while True:
                    line = r.readline()
                    if not line:
                        return
                    if line.startswith(b"data: "):
                        buf = line[6:]
                    elif line.strip() == b"" and buf:
                        self._event(json.loads(buf))
                        buf = b""
        except Exception as e:  # the verdict names it
            self.error = repr(e)

    def _event(self, ev):
        now = time.monotonic() - self.t0
        with self.lock:
            self.events += 1
            # An antenna's record holds the latest datagram of each kind
            # (csi_server.py's _latest): "csi" carries the frame the card draws,
            # "cns" the constellation and its MER.
            for k, rec in (ev.get("ant") or {}).items():
                a = self.ant.setdefault(k, {"frames": set(), "mer_frames": set(), "mer": [], "last_t": None})
                fr = (rec.get("csi") or {}).get("frame")
                if fr is not None and fr not in a["frames"]:
                    a["frames"].add(fr)
                    a["last_t"] = now
                cns = rec.get("cns") or {}
                if cns.get("mer_db") is not None and cns.get("frame") not in a["mer_frames"]:
                    a["mer_frames"].add(cns.get("frame"))
                    a["mer"].append((now, cns["mer_db"]))
            # A sync tid's record is its recent history; count each frame once.
            for k, rec in (ev.get("sync") or {}).items():
                s = self.sync.setdefault(k, {"states": {}, "snr": [], "frames": set()})
                for h in rec.get("hist") or []:
                    if h.get("frame") in s["frames"]:
                        continue
                    s["frames"].add(h.get("frame"))
                    st = str(h.get("state"))
                    s["states"][st] = s["states"].get(st, 0) + 1
                    if h.get("snr") is not None:
                        s["snr"].append(h["snr"])

    def view(self):
        with self.lock:
            return (self.events,
                    {k: {"n": len(v["frames"]), "mer": list(v["mer"]), "last_t": v["last_t"]}
                     for k, v in self.ant.items()},
                    {k: {"states": dict(v["states"]), "snr": list(v["snr"])} for k, v in self.sync.items()},
                    time.monotonic() - self.t0)


class Verdict:
    def __init__(self):
        self.fails = 0

    def line(self, ok, what):
        print("%s  %s" % ("PASS" if ok else "FAIL", what), flush=True)
        if not ok:
            self.fails += 1
        return ok


def wait_state(base, want, timeout, bad=()):
    """Poll /control until its state is in `want`; returns the last snapshot."""
    deadline = time.time() + timeout
    st = {}
    while time.time() < deadline:
        st = get(base + "/control")
        if st.get("state") in want or st.get("state") in bad:
            return st
        time.sleep(0.5)
    return st


def no_sounder():
    return subprocess.run(["pgrep", "-x", "sounder"], stdout=subprocess.DEVNULL).returncode != 0


def session(base, conf, secs, v, tag, warmup):
    code, ans = post(base, "start", conf)
    if not v.line(code == 202, "%s: Start accepted (%s %s)" % (tag, code, ans)):
        return
    stopped = False
    try:
        watch_run(base, secs, v, tag, warmup)
        code, ans = post(base, "stop", None)
        stopped = True
        st = wait_state(base, ("stopped",), 60)
        time.sleep(2)
        clear = no_sounder()
        v.line(code == 202 and st.get("state") == "stopped" and clear,
               "%s: Stop: state %s, %s" % (tag, st.get("state"), "no sounder process on this host" if clear
                                           else "A SOUNDER PROCESS IS LEFT ON THIS HOST"))
    except (OSError, ValueError) as e:  # an HTTP error, a timeout, a body that is not JSON
        v.line(False, "%s: the dashboard's API failed: %r" % (tag, e))
    finally:
        if not stopped:
            try:
                code, ans = post(base, "stop", None)
                print("      %s: Stop sent on the way out (%s %s)" % (tag, code, ans), flush=True)
            except (OSError, ValueError) as e:
                print("      %s: Stop on the way out failed (%r): STOP THE SOUNDER ON THE PAGE" % (tag, e), flush=True)


def watch_run(base, secs, v, tag, warmup):
    """Steps 3 and 4 of one session: the start, then the run on the page."""
    st = wait_state(base, ("running",), 240, bad=("check failed", "gave up", "exited"))
    chk = st.get("check") or {}
    if not v.line(st.get("state") == "running",
                  "%s: the sounder running after the quick check and teardown (state %s)" % (tag, st.get("state"))):
        for r in chk.get("results", []):
            if r.get("level") in ("FAIL", "WARN"):
                print("      %s %s: %s" % (r["level"], r["what"], r["detail"]))
        return
    feed = Feed(base)
    feed.start()
    attempts, states = set(), set()
    t_end = time.monotonic() + secs
    while time.monotonic() < t_end:
        st = get(base + "/control")
        attempts.add(st.get("attempt"))
        states.add(st.get("state"))
        time.sleep(2)
    events, ants, sync, age = feed.view()
    # attempt counts the supervisor's teardown-and-start rounds (a replay has none: 0)
    v.line(states == {"running"} and len(attempts) == 1 and max(attempts) <= 1,
           "%s: the sounder ran %d s on its first attempt, no restart (states %s, attempts %s)"
           % (tag, secs, sorted(map(str, states)), sorted(map(str, attempts))))
    v.line(feed.error is None and events > 0, "%s: the page's feed delivered %d events%s"
           % (tag, events, "" if feed.error is None else " then failed: " + feed.error))
    v.line(len(ants) >= 2, "%s: antennas on the page: %s" % (tag, ", ".join(sorted(ants)) or "none"))
    for k in sorted(ants):
        a = ants[k]
        late = [db for t, db in a["mer"] if t >= warmup]
        quiet = age - (a["last_t"] if a["last_t"] is not None else 0.0)
        med = statistics.median(late) if late else None
        v.line(a["n"] > 0 and quiet < 3.0,
               "%s: antenna %s updated %d frames, the last %.1f s before the end" % (tag, k, a["n"], quiet))
        v.line(bool(late), "%s: antenna %s MER after the %d s warm-up: %s" % (
            tag, k, warmup, "median %.1f dB (%.1f..%.1f, %d points)" % (med, min(late), max(late), len(late))
            if late else "none"))
    for k in sorted(sync):
        s = sync[k]
        snr = sorted(s["snr"])
        print("INFO  %s: sync tid %s states %s, SNR median %s" % (
            tag, k, s["states"], "%.1f dB" % snr[len(snr) // 2] if snr else "none"))
    v.line(bool(sync), "%s: the client's sync record on the page" % tag)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--url", default="http://127.0.0.1:8080")
    ap.add_argument("--conf", default="files/houdini-dualband-xw-steer-slots.json")
    ap.add_argument("--label", default="Demo, cabled")
    ap.add_argument("--run-s", type=float, default=180.0)
    ap.add_argument("--again-s", type=float, default=60.0)
    ap.add_argument("--warmup-s", type=float, default=45.0,
                    help="MER is judged after this (sync, the steering loop's first pushes; default 45)")
    ap.add_argument("--no-check", action="store_true",
                    help="skip step 2 (a replay entry, which opens no radio, has no Check)")
    a = ap.parse_args()
    base = a.url.rstrip("/")
    v = Verdict()

    st, why = {}, None
    for _ in range(60):
        try:
            st, why = get(base + "/control"), None
            break
        except urllib.error.HTTPError as e:  # an answer: a refusal (403 for a host name) is not retried
            try:
                why = "HTTP %d: %s" % (e.code, json.load(e).get("error"))
            except ValueError:
                why = "HTTP %d" % e.code
            break
        except OSError as e:  # not up yet
            why = "no answer from %s: %r" % (base, e)
            time.sleep(1)
    if st.get("enabled") is True:
        reason = "enabled"
    elif why or st.get("error"):
        reason = why or st["error"]
    else:  # csi_server's answer when started without --control
        reason = "the page answers with its controls off: the dashboard was started without --control"
    if not v.line(st.get("enabled") is True, "the page's controls answer (%s)" % reason):
        return 1
    labels = st.get("labels", {})
    v.line(a.conf in st.get("configs", []) and labels.get(a.conf) == a.label,
           "the page offers %s as \"%s\" (offered: %s)" % (
               a.conf, a.label, "; ".join("%s=%s" % (c, labels.get(c, "")) for c in st.get("configs", []))))

    if not a.no_check:
        code, ans = post(base, "check", a.conf)
        v.line(code == 202, "Check accepted (%s %s)" % (code, ans))
        time.sleep(1)
        st = wait_state(base, ("stopped",), 240)
        chk = st.get("check") or {}
        for r in chk.get("results", []):
            print("      %s %s: %s" % (r.get("level"), r.get("what"), r.get("detail")))
        v.line(chk.get("quick") is False and chk.get("ok") is True,
               "Check (full): ok=%s, %d lines, FAIL %d, WARN %d" % (
                   chk.get("ok"), len(chk.get("results", [])),
                   sum(r.get("level") == "FAIL" for r in chk.get("results", [])),
                   sum(r.get("level") == "WARN" for r in chk.get("results", []))))

    session(base, a.conf, a.run_s, v, "start 1", a.warmup_s)
    session(base, a.conf, a.again_s, v, "start 2 (after a Stop)", min(a.warmup_s, a.again_s / 2))
    print("VERDICT: %s (%d failed)" % ("PASS" if v.fails == 0 else "FAIL", v.fails), flush=True)
    return 0 if v.fails == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
