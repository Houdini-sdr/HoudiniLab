# Lab bench runbook: exactly what runs where

This file is the bench-specific companion to `CSI_DEMO_WALKTHROUGH.md`. The
walkthrough stays neutral (placeholders and discovery commands) so it travels
to any bench; this runbook fills in every placeholder for OUR lab setup so a
run can be reproduced or debugged without archaeology. If the bench changes,
change this file in the same commit.

Evidence for everything below lives in `DEMO_VERIFICATION.md`.

This is the dual-band demo (AP-79: sub-6 plus the X-band IF, HS-202 mode V)
on the rig host `.26`, the bench as it stands. The earlier single-band CSI
demo on rig B (`.64`) is a record of that bench, not a procedure to follow:
`../../docs/archive/RIG_B_SINGLE_BAND_RUNBOOK.md`.

## Part A: the dual-band demo (AP-79)

Part A in one table, so you can go straight to the piece you need:

| Section | What it holds |
|---|---|
| A1 | The machines: the rig host and the two nodes, their addresses and roles |
| A2, A2b | The RF chain, cabled (A2) and through the X-band front end (A2b) |
| A3 | What runs on the rig host: the venv, the plugin prefixes, the checkout |
| A4 | The launch, command by command, with the cores and the topology |
| A5, A6 | Viewing the page, and what good looks like on this bench |
| A7 | Known limits: what the bench will not do and the workarounds in use |
| A8, A8b, A8d | Stopping and recovery; the canned-data fallback; antennas and the room |
| A8c | Demo day: the bring-up at a venue, in order |
| A9 | The CPU isolation experiment, a checklist |

### A1. The machines

| Machine | Address | Role | What runs on it |
|---|---|---|---|
| Build VM | this repo at `/space/vmshare/repos/HoudiniLab` | Development only | Editing, compile checks, offline analysis. Code ships to the rig as a git bundle over ssh. |
| Rig host "burton" | `168.6.244.26`, user `houdini` | The whole host side | The sounder and the dashboard backend. A DGX Spark: 20 aarch64 cores, fast ones 5-9 and 15-19. Data NICs `enp1s0f0np0` 192.168.5.11 (to `.21`) and `enp1s0f1np1` 192.168.6.13 (to `.22`), MTU 9000. |
| Base station | `168.6.244.21`, user `houdini` | BS radio | `SoapySDRServer` (systemd) with the device plugin. |
| Client | `168.6.244.22`, user `houdini` | UE radio | The same stack as the BS. |
| Your workstation | anywhere | Viewer | A browser through an ssh tunnel (section A5). |

The boards answer directly on the lab network (`ssh houdini@168.6.244.22`),
and every SoapyRemote control call from the sounder rides it; the samples ride
the data NICs above. At the demo venue the boards sat on a separate control
network that only the rig host reached (192.168.10.x):
`files/topology-houdini-dualband-venue.json` keeps those addresses for a
re-demo wired the same way (pass it as `--topology`).

The bench runs the X-band RF chain (A2b) with the frequency plan's roles:
`.22` is the BS and hosts the XUD1A, `.21` is the UE. That is the demo
configs' own topology (`files/topology-houdini-dualband.json`), so a launch
takes `--no-topology` (A4). The sub-6 cables are A2's two, which serve either
orientation; the X-band runs through the front end, over the air or through
a 20 dB pad. A2's cabled demo, with `.21` the BS through `--topology
files/topology-houdini-dualband-swap.json`, needs its X-band IF cable back.
Both boards run their
reference in **calibrated hold** (`clock_ref = calibrated`; `.21` DAC code
408, `.22` 404), with no shared 10 MHz: the UE-BS offset moves between
sessions and as the boards warm, and a bring-up can start 1 to 2 ppm apart
(2.2 to 4.6 kHz at 2425 MHz in `DEMO_VERIFICATION.md` 9.87, about 3.2 kHz in
9.91; about 8 kHz, 3.3 ppm, from both nodes cold in 9.92) until the clock
steering pulls it in (8.125, 8.137, 9.28). The X-band front end (the
ADTR1107 power boards on both nodes, the XUD1A on `.22`) is fitted: a demo
applies the roles (A2b step 1), and a hardware-in-the-loop suite wants them
back at `role = none`.

`enp1s0f1np1` is shared with the ZCU216 node (`.23`), moved by cable: plugged
into `.22` for the demo. The port is forced for the ZCU216 (autonegotiation
off, 100G, RS FEC); `.22` links at those settings too (`ethtool enp1s0f1np1`
reads `Link detected: yes`).

### A2. The wired RF chain (the cabled demo)

Every link is a ONE-WAY cable. Channel letters in the configs: A = ch0,
B = ch1, C = ch2. The bench mirrors the plan's wiring with `.21` and `.22`
exchanged, so `.21` is the BS:

| Link | From | Filter(s) | To |
|---|---|---|---|
| Sub-6 downlink (the beacon) | `.21` TX ch0 (DAC_B) | VBF-2450+ (9.69 to 9.87 also had a second at the ADC) | `.22` RX ch0 (ADC_D) |
| Sub-6 uplink | `.22` TX ch0 (DAC_B) | VBF-2450+ at the DAC (9.69 to 9.87 also had a second at the ADC) | `.21` RX ch0 (ADC_D) |
| X-band IF uplink | `.22` TX ch1 (DAC_A) | two VBFZ-4000-S+ at the DAC (9.69 to 9.87: one at each end) | `.21` RX ch2 (ADC_B) |
| HIL self-loop (unused by the demo) | `.21` TX ch1 (DAC_A) | none | `.21` RX ch1 (ADC_C) |

To check the self-loops after any re-cable or power cycle:
`python3 ~/repos/SoapyHoudiniSDR/host/examples/loopback_map.py --node <address>`
with `SOAPY_SDR_ROOT=<the A3 prefix> SOAPY_SDR_PLUGIN_PATH=` set (it plays a
tone on each TX in turn, so run it with no sounder up). On this bench `.21`
reads `looped pairs (rx:tx): 1:1` and `.22` reads `none`. Its tone sits near
235 MHz, outside the filters, so it sees only the bare loop; the two-node links
show in a run, as the UE's beacon lock and the BS's pilot. From SoapyHoudiniSDR
0.9.0 every stream opens under multi-tile sync, `loopback_map.py`'s included
(an omitted `mts` means true, and `mts=false` is refused). Before it, the map
opened its streams without it and drew the ADC's calibration state at each
start: on `.21` one sub-6 cable read 55 to 90 dB over the floor across such
starts with nothing moved (9.91). Judge a weak link from a run all the same.

There is no X-band IF downlink and no attenuator in the chain (a 10 dB pad at
each sub-6 receive end was tried and removed, 9.23 and 9.24). What each filter
did to the levels, and why the in-channel "tilt" is cable ripple rather than
the filters, is `DEMO_VERIFICATION.md` 9.15 to 9.24. A second sub-6 filter at
the ADC costs about 2 dB of level, so compare a new cabled run's levels with a
run on the same filters: 9.91 with them at the DACs, 9.69 to 9.71 with the
second sub-6 filter at each ADC.

### A2b. The X-band RF chain (F2b: through the XUD1A and both ADTR1107 boards)

The bench as it is (A1). The chain below is the plan's, with `.22` the BS,
so it runs with the configs' own topology
(`files/topology-houdini-dualband.json`): `demo_dashboard.sh --no-topology`,
and no `--topology` on the check or `demo_run.sh`. Over the air, the two
ADTR1107 antennas replace the 20 dB pad (9.92).

The X-band IF leaves `.21` DAC_A, goes up to RF 9.5 GHz in
the XUD1A's channel A and out through `.21`'s ADTR1107, crosses a 20 dB pad
into `.22`'s ADTR1107, comes back down to IF in the XUD1A's channel B and
reaches `.22` ADC_B:

- `.21` DAC_A -> VBFZ-4000-S+ -> XUD1A J1 (channel A TX in); J1A -> `.21`
  ADTR1107 TX_IN; its ANT -> 20 dB pad -> `.22` ADTR1107 ANT.
- `.22` ADTR1107 RX_OUT -> XUD1A J1B (channel B RF in); J6 -> VBFZ-4000-S+ ->
  VAT-10A+ -> `.22` ADC_B.
- Both ADTR1107 CPLR_OUT ports terminated (unless `.21`'s is on an analyzer).

The XUD1A is the reworked board (RF 9.5 GHz, LO 13.88 GHz). It needs:

1. The roles applied: `sudo houdini-role status` exits 0 on both nodes. `.21`
   applies its role at boot. `.22` applies it BY HAND after the XUD1A's 12 V
   is on: boot `.22` with the 12 V off, switch the 12 V on, wait for clean SPI
   (10 s to 2.5 min), then `sudo houdini-role apply bs`. On `.22` the role
   also tunes the LO to 13.88 GHz on rf16 and loads the doubler tracking
   filter from the XUD1A datasheet's Table 7; no manual LO tune is needed.
   From the rig host (its key is on both nodes; password login is the
   backup): `ssh houdini@168.6.244.22 'sudo houdini-role apply bs'`.
   Before that apply, with the 12 V on, `sudo houdini-xud1a status` must read
   `MISO=0` on its `spi-b pads` line; `MISO=1` means the XUD1A is unpowered or
   its ribbon is not making contact: its 12 V off, `.22` shut down, re-seat
   the flying leads first, then the ribbon (the software lane's XUD1A
   checkout), and boot again. A node's role is set once with `sudo
   houdini-provision --set-role ue` (`.21`, then `sudo houdini-role boot` to
   apply it at once) or `bs` (`.22`), and cleared with `--set-role none` and
   `sudo houdini-xbandpower personality highz --guard all`, no stream open.
2. The LO check: `ssh houdini@168.6.244.22 'sudo houdini-xud1a pll status'` shows
   `lock_detect=1`, `rf16 ON at 13880000000...` and `doubler tracking table7
   (REG0070 0x23, filter 1 bias 3, ...)`; `houdini-role status` fails on
   `.22` unless the doubler reads table7. After any `houdini-xud1a
   bist`, sweep or manual tune on `.22`, run `sudo houdini-role apply bs`
   again before a run (bist parks the lines and turns the LO off).

   Levels (the software lane's measurements): with Table 7 the XUD1A loop
   reads about 22 dB stronger at RF 9.5 GHz than at 10 GHz (-32 against
   -54.5 dBm; the earlier "about 9.5 dB weaker at 10 GHz" of
   `DEMO_VERIFICATION.md` 9.68 was the automatic doubler filter's low state,
   SH-451). Through the whole chain a -12 dBFS tone reads -28 dBm at ADC_B
   with about 40 dB SNR in 100 MHz at attenuation 0. The sounder's MER through
   this chain is not measured yet: the first `-fe` run is that measurement.
3. A config with `xband_frontend_static` (AP-86: the session holds the UE's
   board in static TX and the BS's in static RX; without it `.21`'s guarded
   channel plays silence): `files/houdini-dualband-xw-steer-slots-fe.json`
   (with slots mode) or `files/houdini-dualband-xw-steer-fe.json`. Within the
   first minute the log shows `TDD_EXTPIN_SRC src=static,state=tx -> STAT
   ...,applied=tx,...;ch1:drive_allow=1` for the UE and `state=rx` for the BS.
   With no role these configs are refused at start; the cabled chain (A2)
   uses the configs without `-fe`.

### A3. What runs on the rig host

- **Checkouts.** `~/repos/HoudiniLab` belongs to its owner: do not change it.
  The demo runs from `~/repos/HoudiniLab-rxwin` on develop, checked out
  there as the branch `rig/develop` (the owner's checkout holds `develop`).
  `--sounder-dir` and the checkout the dashboard lives in decide which binary
  runs. Superseded run
  directories are filed under `~/app_archive` (its `INDEX.md` maps them).
- **Shipping a build.** From the lane's checkout, `tools/ship_to_rig.sh
  [options] <user>@<rig-host> <rig worktree> [<branch>]` does all of it and fails
  closed (it refuses while a sounder or a hardware-in-the-loop suite runs, or
  the host is busy; `--check-string <text>` makes it require the new binary to
  carry a string only the new code logs; the options are at its head). By
  hand: bundle, copy, and fetch INSIDE the target worktree (`FETCH_HEAD` is per
  worktree), then relink muFFT, which a checkout restores as an empty directory:

  ```sh
  cd ~/repos/HoudiniLab-rxwin && git fetch /tmp/<bundle> <branch> && git reset --hard FETCH_HEAD
  cd CC/Sounder && rmdir mufft && ln -s ~/repos/HoudiniLab/CC/Sounder/mufft mufft
  source ~/houdini_test/bin/activate
  cmake -B build -DCMAKE_BUILD_TYPE=Release -DSoapySDR_DIR=$VIRTUAL_ENV/share/cmake/SoapySDR
  cmake --build build -j10 && (cd build && ctest)
  strings build/sounder | grep <a-string-only-the-new-code-logs>
  ```

  `ln -sfn` onto the directory nests the link inside it; remove the directory
  first. Without `SoapySDR_DIR` the configure fails ("SoapySDR development files
  not found").
- **Host plugin.** Activate the venv `~/houdini_test` before anything: it is
  the SoapySDR runtime and the Python bindings, and it carries NO Houdini
  module. The Houdini host plugin is a prefix built from the radios' release:
  on this rig `~/houdini_hil`, the software lane's hardware-in-the-loop prefix,
  which they keep on the release the nodes run (the rig host has no separate
  release prefix). `--soapy-root $HOME/houdini_hil`
  selects it for every config: on `check_setup.py`, `run_rung.sh`,
  `fstage_run.sh`, `teardown_framer.py` and `reg_snap.py`, AND on the dashboard,
  which hands it to its Check, Start and teardown; `demo_run.sh` takes the
  prefix as its fourth argument. Without it no radio opens. The setup check's
  stack line shows which one loaded: `host_version` must equal
  `device_version` and be 0.9.0 or later (else a FAIL on the `lockstep` or
  `release` line), and `host_build` should equal `device_build`
  (else a WARN; the build in that prefix differs from the nodes' only by
  documentation commits, so both nodes WARN on it). Read SoapyHoudiniSDR's
  `docs/RELEASE_NOTES.md` for the release before a deploy changes it.
- **Host examples.** The teardown before each Start imports the SoapyHoudiniSDR
  host examples (`--examples`, default `~/repos/SoapyHoudiniSDR/host/examples`),
  which must be 0.9.0 or newer, the release this code needs (the setup check's
  `teardown` line WARNs on an older one): the teardown opens each radio with
  the examples' `houdini_setup`, and an older one may not open a newer radio.
  Keep the checkout at the radios' release as they move past it.
- **Cores.** The sounder's `--core_map` places its threads by role and the
  main thread pins itself only after the radios start, so the plugin's BS
  receive workers run on the housekeeping cores 0-9 (AP-81, 9.44). The launch
  (A4) puts the main thread on isolated core 16 and the UE's two TX pacers on
  isolated 18 and 19 (on the boot of 9.84 and 9.85, `.21`'s BS receive flow
  lands on core 15; A4 says how to check yours).

### A4. The launch

On the rig:

```sh
source ~/houdini_test/bin/activate
cd ~/repos/HoudiniLab-rxwin/CC/Sounder
cat /sys/devices/system/cpu/isolated   # 15-19 when A9 stage 1 is in force
python3 csi_gui/check_setup.py --soapy-root $HOME/houdini_hil \
  --conf files/houdini-dualband-xw-steer-slots-fe.json   # must print Ready, no egress FAIL on either node
tests/demo-verify/demo_dashboard.sh --no-topology        # Ctrl+C stops the dashboard and its sounder
```

That is the X-band chain as the bench stands (A1, A2b): pick "Demo, X-band
chain". On A2's cabled bench, with `.21` the BS, the check takes `--topology
files/topology-houdini-dualband-swap.json` and `--conf
files/houdini-dualband-xw-steer-slots.json`, and the dashboard runs with its
default topology, the swapped one; pick "Demo, cabled".

`demo_dashboard.sh` refuses while a dashboard or a sounder is up, then runs
`csi_server.py --control` with this bench's arguments (its head lists the
options that change them):

- `--http-host 0.0.0.0`: served on every address (A5);
- `--configs labelled` and four `--replay` entries: the demo configs and the
  replays in the page's list (A8b). The cabled demo comes in three uplink
  modulations, "Demo, cabled" (QPSK), "Demo, cabled, 16-QAM" and "Demo,
  cabled, 64-QAM": the same config but `ue_modulation`, which sets the UE's
  uplink data slot; the constellation and its MER follow it;
- `--soapy-root $HOME/houdini_hil`: the host plugin of the radios' release, for
  every config (A3);
- `--topology files/topology-houdini-dualband-swap.json`: A2's cabled bench,
  the default; `--no-topology` runs the X-band chain (A1, A2b);
- `--sounder-arg=--core_map=main=16 --sounder-arg=--tx_cpu_affinity=18,19`:
  isolated cores (A9), clear of the BS receive flow as pacer_core_check last
  found it (A8c step 5; `--core-map` and `--tx-cpu-affinity` change them);
- `--sounder-arg=--tx_host_status`: logs the host pacer's state every health
  period (free);
- `--log-dir ~/demo_logs`: one log per Start (A8c step 4).

**Why the pinning.** Left to the kernel, the host plugin's two UE TX pacer
workers land on the cores that take the 100G data NIC's interrupts (about 61k
completion IRQs a second on one core, 1-3k on several others), where receive
softirq work preempts them for milliseconds and whole bursts go out late
(`DEMO_VERIFICATION.md` 9.36). The dashboard hands its `--sounder-arg` flags
to the sounder it launches. **The values in force:** the main thread on isolated core
16 and the pacers on isolated 18 and 19, all performance cores. The NIC's
receive hashing is re-drawn at every rig-host boot and can put a BS receive
flow on a pinned core (it once landed on 16, which is why the pacers left 16
and 17; on the boot of 9.84 and 9.85 `.21`'s landed on 15, which is why main
left 15), so check it every power-up with
`tests/demo-verify/pacer_core_check.py --cores 16,18,19` (A8c step 5). On
isolated performance cores the pacer's worst wake over a 35 min run is about
0.28 ms, against 10.5 ms on the efficiency cores 10 and 11 (9.41, 9.44).

The check's full form reads both radios' stacks and FAILs if they differ.
Read the stack there, not from this file: it changes with every deploy. The
last validated stack is in the newest `DEMO_VERIFICATION.md` section 9 row.

The demo configs (A8c): `houdini-dualband-xw-steer-slots.json` (cabled) and
`-xw-steer-slots-fe.json` (through the XUD1A, A2b), both on the release's plugin.
The slots variants also turn on the pre-FFT carrier correction and the 0.12 ppm
steering deadband, so dropping back to `-xw-steer(-fe).json` changes all three
at once. `houdini-dualband-steer.json` is the same build with the X-band at 48
MHz. The older ladder (walkthrough section 3): `houdini-r0.json` (control),
`houdini-dualband-r1.json`, `-r2.json`, `-r3a.json`, `houdini-dualband.json`
(R3, the 48 MHz unsteered baseline of 9.1-9.54) and `houdini-dualband-40.json`;
on a freshly deployed stack a short run of the demo config (9.70) replaces the
climb. R0 (NCO 500 MHz) cannot run while the A2 chain is fitted: the VBF-2450+
bandpasses on the sub-6 DAC paths block its beacon, so the UE never acquires
(`DEMO_VERIFICATION.md` 9.40). It is the control only with the filters out.

For evidence runs without the dashboard, `tests/demo-verify/demo_run.sh` runs
the demo head for a set time with the samplers the records cite (the freeze
watch, the MER every 15 s, three spectra), files them into the run directory
and ends with `run_summary.py`'s verdict against A6 (its exit status):

```sh
bash tests/demo-verify/demo_run.sh --topology files/topology-houdini-dualband-swap.json --core-map main=16 \
  --ue-ssh houdini@168.6.244.22 <TAG> files/houdini-dualband-xw-steer-slots.json 2100 ~/houdini_hil
```

It hands the sounder the A4 placement itself (`--core-map` and
`--tx-cpu-affinity` change it, default `main=15` and `18,19`, so this bench
names main 16) and `--tx_host_status`; `--topology` names the bench as cabled
(A1), `--record <file>` records the dashboard stream (A8b) and `--ue-ssh
houdini@<the UE's address in A1>` counts the UE's RFDC interrupts over the run
(the options are at the head of the script).

The run lands in `ap79_runs/DEMO/<TAG>_<HHMMSS>/`. `run_summary.py <run dir>`
judges a finished run again, and `run_summary.py ~/demo_logs/sounder_<UTC>.log`
a dashboard session (A8c step 4). In a run directory the verdict also judges
each antenna's MER samples (`mer.txt`) against its band's floor, 33 dB on
sub-6 and 28 dB on the X-IF, by the median, and fails an antenna with no
sample or with stale samples for most of the run; a dashboard session log has
no samples, so there a tenth or more of the constellation records low is what
fails a dead antenna. The low score reads QPSK only: a 16-QAM or 64-QAM
session's log counts its records as not scored, so its verdict confirms that
the uplink arrived and the page's MER is the read of each antenna. Underneath, `run_rung.sh` and `fstage_run.sh` (each taking `--soapy-root`, and `--sounder-arg=<flag>` for any further sounder
flag) launch one sounder run with the logs and dumps that `rung_report.py` and
`fstage_report.py` read; `reg_snap.py` reads the packet gate's fault
counts before and after a run, and `gate_runs.py` the BS landing dumps
(9.70).

`demo_run.sh` starts the freeze watcher itself. HS-227 is fixed from fpga 1.32
(A7) and the watcher stays as a cheap guard: it reads only the local log (no
network traffic) and prints one line when any TX channel's `played` stops, or
when the device reports `PLAYOUT FROZEN`. For a run started another way:

```sh
python3 tests/demo-verify/freeze_watch.py --run-dir $PWD/ap79_runs --tag <TAG> > /tmp/<TAG>_freeze.txt 2>&1 &
echo $! > /tmp/<TAG>_freeze.pid
```

Start it in the same breath as `fstage_run.sh` (it waits up to 90 s for the
run's pid and record). `--replay <log>` applies the same rule to a finished log.

### A5. Viewing

From your workstation:

The demo serves the dashboard on all addresses (`--http-host 0.0.0.0` in A4
and A8c, the user's choice for demo day): open `http://168.6.244.26:8080/`
(at the venue also `http://192.168.10.26:8080/` on its rig network). Anyone who
reaches those addresses can Start and Stop the radios. Without `--http-host`,
`--control` listens on 127.0.0.1 only, and an ssh tunnel is the way in:

```sh
ssh -L 8080:localhost:8080 houdini@168.6.244.26
```

then open `http://localhost:8080/`. Pick the config in the header list and
press Start. With `--configs labelled` the list offers only the six demo
configs, by their short `_label`: "Demo, cabled", "Demo, cabled, 16-QAM",
"Demo, cabled, 64-QAM", "Demo, X-band chain", "Fallback 48 MHz, cabled" and
"Fallback 48 MHz, X-band chain" (hover for the full description).

### A6. What good looks like

From the validation runs of the demo head (`DEMO_VERIFICATION.md` 9.69 on
fpga 1.33, 9.70 to 9.73 on fpga 1.34, 9.85 on fpga 1.44 and SoapyHoudiniSDR
0.6.0, 9.91 on fpga 1.47 and 0.7.0: `houdini-dualband-xw-steer-slots.json`,
steered, cabled):

| Where | Healthy | Note |
|---|---|---|
| MER (15 s samples) | sub-6 33.8-38.8 dB, X-IF 28.3-33.2 dB | 9.85's 53 min run on 0.6.0: means 37.2 and 31.8 dB; 9.91's 10 min run on fpga 1.47 and 0.7.0: medians 35.2 and 29.8 dB, about 2 dB lower on both bands, not yet traced. The verdict's floors are 33 and 28 dB by the median (A4). A cold start (just after a node power cycle) swings for the first few minutes while the steering converges |
| Constellation low | 0.0 % in every 300 s window | from the run report's CNS lines |
| Beacon SNR at the UE | about 37-47 dB wired, fixed per bring-up | the sync card's `beacon SNR`; over the air the detector floor is 25 dB |
| Pilot seat at the BS (`pilot_grid_off`) | -3 to +3, means near 0 (the 48 MHz fallback: 0 to +4, mean +1.4, 9.96) | `tx_advance` 3 on fpga 1.57 and SoapyHoudiniSDR 0.9.0: -2 to +3, mean +0.28 over a 150 s run (9.95). Before 0.9.0, `tx_advance` 198 on fpga 1.44 and 0.6.0: means -0.1 to -0.4 in three bring-ups and -0.9 over an hour (9.86); -2 to +2 once settled, mean about -0.4, on fpga 1.47 and 0.7.0 (9.91). The margin is the burst's 32-sample zero pad on each side (`ofdm_tx_zero_prefix`, `ofdm_tx_zero_postfix`); A7 says what happens past it |
| BS frames per second | about 50 (slots config), about 57 (all-rx config) | from the HOUDINI_BS_RX lines |
| End-of-run lines | `RX read check`: 0 lost in rx slots, 0 out of order, 0 time jumps; `AP-87 slot check`: 0 outside the rx slots; `RX_HOST_STATUS`: tdd_straddle 0, and on fpga 1.34 tdd_drop 0 (a TDD map the packets do not tile ends the stream, and the run with it) | anything nonzero is a finding, not noise |

### A7. Known limits

- **Do not open a node from a second program while a run is live** (a manual
  `check_setup.py`, `SoapySDRUtil --probe`, a Python session). The sounder opens
  each node with its own packet size, so a second open gets a separate driver
  instance on the node, and its setup and its close reset state the run depends
  on (gains, and the X-band front end's static state). The dashboard's Check
  already refuses while a run is live. Run the setup check before Start.
- **UE transmit timing on the host (SH-427) is solved** with the isolated layout
  above: the pacer's worst wake over a 35 min run is about 0.3 ms (9.43-9.46).
  Read the installed host plugin's build id in the setup check before judging a
  run.
- **A UE TX playout freeze (HS-227)** is fixed from bitstream 1.32: no freeze
  in any demo-length run on 1.32 or later (9.57 to 9.71). On an older
  bitstream the UE's FPGA can stop playing its TX bank at a random time and
  judge every later packet late (9.44, 9.45); the BS then loses the UE's
  pilots and the dashboard's cards go stale. It does not recover within the
  run; a Stop and Start clears it (no node reboot needed). The freeze watcher
  (A4) reports it.
- **The rig host's management NIC (r8127, `enP7s7`)** carries ssh to the host.
  Its driver once hung in its ESD checker during a long run: new ssh sessions
  timed out until the sounder exited and host timing suffered (9.39). The
  driver is unchanged; check
  `journalctl -k | grep -E "rtl8127|blocked for more than"` after a long run.
  The control calls to the radios run on their own network (A1: a USB
  RTL8153B, `enx00e04c242668`, driver r8152, linked at 100 Mb/s). Never copy
  large files off the host during a run.
- **Radio opens that time out (SH-442).** A launch sometimes cannot open the BS
  within the device timeout (`SoapyRPCUnpacker::recv() TIMEOUT` in the log).
  The sounder retries the open itself ("Radio open failed (attempt 1 of 2):
  ...; retrying", the cause after the colon); if every try fails ("no retry
  left"), read that cause before pressing Start again: a timeout is worth a
  retry, a refused setup or a named TDD stop is not.
- **Clock steering** is in the demo build and ON through the config
  (`sync.steer.enable` in its `sync` block, the only place it is set).
  Without it MER depends on the day: the two boards' offset reached 0.6-0.9 ppm
  in four of seven long runs and MER fell from about 30 to 12-18 dB (sub-6) and
  9-12 dB (X-IF) (9.33, 9.34, 9.44, 9.45). The slots configs also remove each
  lane's residual offset before the FFT (`bs_cfo_pre_fft`) and widen the
  steering deadband to 0.12 ppm (one DAC count moves about 0.19 ppm, SH-462).
- **Host timing.** One run in several shows a single UE TX late-release event of
  a frame or two mid-run with no visible effect (9.71). After a rig-host reboot
  with the pinning unchecked, the demo run had 25 such events, 63 frames in
  71 min (9.82): run `pacer_core_check.py` after every boot (A8c step 5). The
  durable guard is keeping every NIC receive queue off the pacer cores (AP-106).
- **Egress counters.** Each radio's per-port egress drop counts, its one
  marked-frame count (a single count after the ports merge) and its count of
  frames drained while the data link was down are 64 bits, so nothing fills or
  wraps them. Judge a run by each count's change
  over the run, not its value: a marked frame at a stream's teardown is the
  designed cleanup. They count from the PL load (a node boot loads the
  bitstream again) and nothing else clears them: not a `GT_RESET`, not a
  data-link loss. The stall count beside them (`stalls`) runs from the PL load
  too, and no healthy radio counts one. check_setup names nonzero counts on
  its egress line, passes the drop counts at any value and WARNs on a stall
  count above 0: that is a stall at some time since the load, not proof the
  egress is stalled now, and it stays until the next PL load. With
  an XUD1A attached, a boot follows A2b step 1: its 12 V off through the boot,
  on only after the PL has loaded, then the role.
- **The pilot seat and `tx_advance`.** From SoapyHoudiniSDR 0.9.0 the stamps
  name the converter instant, so the converters' latencies left the loop and
  `tx_advance` fell from 198 to 3: at 3 the seat reads -2 to +3, mean +0.28, on
  fpga 1.57 (9.95). What it holds now is the part outside the converters
  (cables, filters, the detector's conventions): it does not move with
  converter settings, rates or fpga builds while every stream's
  `*_CONVERTER_LATENCY` line (logged at each mode V bring-up) reads
  `latency_src=table`, so re-derive it after a change of cables or filters,
  for the X-band chain's first run, or when a stream reads another source.
  Before 0.9.0, 198 seated the UE's
  burst at -0.1 to -0.9 samples (9.86) and about -0.4 on fpga 1.47 and 0.7.0
  (9.91), and the BS frame dumps show its pilot and uplink slots centred, the
  32-sample zero pad intact on each side (9.86). The value moves the seat one
  sample per sample (a sweep from 158 to 218 read +39.4 to -20.0), and before
  0.9.0 a converter or release change could move the seat by tens of samples
  (9.85). Past the pad the two sides differ: at -30 and earlier
  the BS warns "the UE burst starts at the pilot slot's edge" and its seat pins
  at about -31, the device's cut taking the head; at +30 and later it warns
  "the UE burst runs to the pilot slot's far edge" and the seat reads true,
  while the pilot's tail runs into the uplink slot and the cut takes the uplink
  slot's last samples (MER was unchanged at +39). Either warning means
  re-derive `tx_advance`; `run_summary.py` lists both. In a bring-up's first minute or two the seat also
  follows the carrier offset between the nodes, about +2.2 samples per kHz
  of the BS's pre-FFT reading, until the clock steering pulls it in: a
  bring-up from 4.6 kHz read +8 to +10 for its first 10 s and settled near
  -1 (9.87).
  That is not a `tx_advance` error; read the seat once the offset has
  settled. Re-derive after any cabling, converter or stack change: the
  configs' `_tx_advance_note` gives the procedure.
- **Late UE TX in the minutes after the hourly update check.** The rig host's
  DGX Dashboard (`dgx-dashboard-admin`) checks for updates every hour, at the
  minute and second of the rig host's boot (hh:26:39 on the boot of 9.84 to
  9.91, hh:00:30 on the boot of 9.95 and 9.96; `systemctl show -p
  ActiveEnterTimestamp dgx-dashboard-admin` gives it): `apt
  update`, `apt list --upgradable`, `apt dist-upgrade -s`, then about fifteen
  `mstflint` queries of the ConnectX data NIC and `nvidia-smi` over the next
  minute. Every late-TX burst of 9.85 and 9.86 fell inside that minute, while
  the queries ran, and none outside it (in 9.86's hour run each late window
  held an `mstflint` start); so did two of 9.84's three. On fpga 1.57 and
  0.9.0 both of 9.96's fell later, 1.5 to 2 min after the firing, and none in
  about 45 min of the demo config away from it. A link-health WARN on the
  UE's TX in the first two minutes after the firing is this, not the radios.
  Stopping the service for a demo (`sudo systemctl stop dgx-dashboard-admin`,
  the owner's call) should remove it; that is not measured yet.

### A8. Stopping and recovery

- Stop from the dashboard, or Ctrl+C on the backend (it stops the sounder's
  whole process group).
- A TX playout freeze (A7): Stop, then Start. The new run's stream setup clears it.
- A run that does not start because the RX setup was refused, the refusal naming
  an ADC block still latched (`SUBADC_DCDR`) after its eighth start-up attempt:
  the ADC's bring-up retry ran out. From SoapyHoudiniSDR 0.9.0 the device
  restarts the tile up to eight times and then refuses the setup by name, where
  older releases ran the channel latched and degraded. Start again once no other
  stream holds that tile: a fresh setup reruns the tile bring-up.
- A bring-up that stops with `the TDD ladder's TX clear failed`, or a teardown
  that prints `TDD_CMD tx_clear: ...` and FAILs: the radio did not clear its
  TX channels, and its text says why. The radio judges the clear itself and
  that verdict is the whole check. A refusal
  (the framer still engaged, a clear held elsewhere, the RF clock tree held
  or unlocked) names its cause: clear that cause (a setup check, then the
  teardown) and Start again. A text that says the clear was written but a
  channel did not finish clearing: stop and report it, since no
  run is valid over uncleared channels.
- After a rig-host reboot, run the setup check before anything else. An
  `egress` WARN that names a stall count is a stall at some time since that
  node's PL was loaded, and the count stays until the next load, so it does
  not say the node is stalled now: report it, and if a run then shows no
  samples from that node although its link is up, reload its PL or reboot it.
  An `egress` FAIL that says the status lacks a field names the cause in its
  advice: a status in the form before SoapyHoudiniSDR 0.9.0 is a radio on an
  older gateware and device software than this code reads; any other missing
  field may be one bad read, so run the check again, and if it persists the
  radio runs a pair this code does not read (newer or older). A FAIL on the
  status read itself: run the check again.
- A radio still held by an old sounder: the setup check names its pid; stop that
  run or `kill -INT <pid>`, the sounder's own stop (a plain `kill` skips its
  end-of-run checks and leaves the clock steered). Only if it has not exited
  after 10 s, `kill -9 <pid>`, then run the setup check again (it names a
  steered clock and how to release it). `tools/rig_release_holders.py` also works but stops EVERY
  sounder and dashboard on the host, including a running `--control` backend.

### A8b. The canned-data fallback

From the dashboard: the demo launch (A4, A8c) offers four replays in the config list, recorded through
the X-band chain on 0.3.1 and kept under `~/demo_rec/replays/`:

| In the list | File | What it shows |
|---|---|---|
| Replay, X-band bench | `xband_chain_bench_60s.rec` | 60 s through the chain with a 20 dB pad: sub-6 about 37 dB, X-band about 31 dB |
| Replay, X-band over the air | `xband_ota_60s.rec` | 60 s over the air (antennas about 1 m apart, aligned): sub-6 about 37 dB, X-band about 27 dB |
| Replay, over the air with blockage | `xband_ota_blockage_30s.rec` | 30 s over the air with the path blocked from +6 to +15 s: X-band 27, then about 10, then 28 dB |
| Replay, over the air, noisy sub-6 | `xband_ota_noisy_sub6_60s.rec` | 60 s over the air with a degraded sub-6 cable path: sub-6 about 16 dB, X-band about 27 dB |

Stop, pick one, Start: it plays in a loop with no radio, no setup check and no teardown
(a `--record` recording pauses while it plays); Stop ends it, and a demo config's Start goes live
again. Add more with `--replay <file>=<label>`. Without the dashboard's control, or on a laptop with
Python only, replay by hand as below.

The procedure (record during a run, replay by hand, the laptop copy, the
ports a replay shares with a live run) is the walkthrough's section 4.5. What
is particular to this bench:

- The recordings live under `~/demo_rec` on the rig host: the four replays in
  `replays/`, and the older full-length ones beside them (`VL1_134.rec` and
  `FINAL_XW.rec` replay with `--conf files/houdini-dualband-xw.json`,
  `FINAL.rec` with `files/houdini-dualband.json`; spares in `archive/`).
- A scripted run takes the same `--record <file>` on `demo_run.sh`,
  `fstage_run.sh` or `run_rung.sh`.
- A recording starts when the dashboard starts, not at Start, and on freshly
  booted nodes the data begins about 30 s after the page says running (the
  first radio opens are retried): time a staged event from the first
  datagram, watching the file grow.

### A8d. Over the air: antennas and the room (before the first run)

The first sub-6 over-the-air runs lost about 20 dB to antenna placement and a
quarter of the beacons to nearby emitters (`DEMO_VERIFICATION.md` 9.62 to
9.65); both are fixed at the bench, not in software.

1. Stand every stick vertical (same polarisation), each node's TX stick
   broadside to the other node's RX stick (sides facing, never end to end),
   in line of sight, off the bench surface and away from metal. A stick
   rotated about its own axis changes nothing; a few centimetres of position
   can move a reflection null by 10 dB, so try small moves.
2. Clear the UE's antennas of 2.4 GHz emitters: phones, smartwatches, BLE tags,
   wireless keyboard and mouse dongles, and Wi-Fi access points close by. The
   bench survey found a bursty emitter at 2426 MHz (BLE advertising channel
   38, on the sub-6 centre) near the UE, and 27% of the UE's beacon detections
   fell below 10 dB until it was dealt with.
3. Aim against the live dashboard: the beacon-sync card's `beacon SNR` (the
   demo's detector floor is 25 dB; wired reads about 42), the Sub-6 card's MER
   over time and |H|, and the X-band card's MER holding steady (a dipping
   X-band on a cabled IF means the UE's beacon is weak or hit).
4. Hold still for a minute and read the numbers again before starting the
   demo run.

### A8c. Demo day: bring-up at the venue (in order)

**The day before: an automated rehearsal.** With the dashboard up (step 4),
`python3 tests/demo-verify/dashboard_rehearsal.py --run-s 180 --again-s 60`
presses the page's buttons through its own API, as an operator would: Check,
Start, Stop, then Start again after the Stop. Each step prints a PASS or FAIL
line: the sounder running on its first attempt, every antenna card updating,
an MER after the warm-up, the client's sync on the page, nothing left running
after Stop. Then stop the dashboard and run `two_node_kit.sh pre` and `demo`
(`tests/demo-verify/two_node_kit.sh`, its head gives the arguments; `CONF_FILE`
runs it on the 48 MHz fallback) for the 600 s run and the packet gate's counts.
`run_summary.py` reads each Start's log in the dashboard's log directory.

**The demo build:** develop in
`~/repos/HoudiniLab-rxwin` (the X-band at 270 RB beside the sub-6 at 133 RB,
steered, the BS receiving only its rx slots): cabled, config
`files/houdini-dualband-xw-steer-slots.json`; through the XUD1A (A2b),
`files/houdini-dualband-xw-steer-slots-fe.json`. Both run on the release's host
plugin (`--soapy-root`, A3). Canned fallback: `~/demo_rec/VL1_134.rec` (fpga
1.34, the demo head). **The fallbacks:** the same build and plugin at 48 MHz
X-band, `files/houdini-dualband-steer.json`, recording `~/demo_rec/FINAL.rec`;
and the canned recordings replayed with no radio (A8).

Moving the rig means rebooting the rig host, which re-draws the NIC's receive
hashing (a node's RX flow can land on a pinned core). Do every step, every
power-up.

On the demo rig, steps 1 to 4 are one command after the power-up: `~/start_demo.sh`
(the software lane's demo-day card, `docs/DEMO_DAY_CARD.md` section 4 in SoapyHoudiniSDR).
It refuses while a demo is up, runs `~/demo_check.sh` (a go/no-go over the rig host and both
nodes: isolation, the 100G ports, roles, the XUD1A LO and its Table 7 filter, the power
boards, the builds, the FPGA and the egress, each radio opened with retries), then `check_setup.py --quick`
(its radios just proven by the go/no-go), then the dashboard with
the line of step 4 on the X-band chain's config, in the foreground of its terminal: Stop on
the page, then Ctrl-C there. The steps below are what it does, by hand. It hands the
check and the dashboard the `--soapy-root` and `--sounder-arg` arguments of steps 3 and 4,
its prefix defaulting to `~/houdini_<version>`; `~/start_demo.sh` and its siblings are
symlinks into the rig host's SoapyHoudiniSDR checkout. It is the X-band chain's
card: its go/no-go checks the XUD1A and the power boards, which this bench
lacks (A1), so here steps 3 and 4 run by hand.

1. On the rig host: `cat /sys/devices/system/cpu/isolated` reads `15-19`.
2. For the X-band RF chain only: the roles and the LO check (A2b steps 1 and 2:
   `houdini-role status` exits 0 on both nodes, and `.22`'s `houdini-xud1a pll
   status` reads `doubler tracking table7`).
3. The setup check, on the release's host plugin (A3):

   ```sh
   source ~/houdini_test/bin/activate
   cd ~/repos/HoudiniLab-rxwin/CC/Sounder
   python3 csi_gui/check_setup.py --soapy-root $HOME/houdini_hil \
     --topology files/topology-houdini-dualband-swap.json --conf files/houdini-dualband-xw-steer-slots.json
   ```

   Ready, no egress FAIL on either node (an egress WARN on a stall count is
   history, see the caveats), the stacks match (A3 says which
   `plugin build` WARNs to expect). A `teardown` WARN naming the host
   examples' release means the rig host's SoapyHoudiniSDR checkout is older
   than the radios' release: pass `--examples <a checkout of that
   release>/host/examples` to this check and to `demo_dashboard.sh` (step 4). A stack FAIL reading
   `SoapyRPCUnpacker::recv() TIMEOUT` is a slow first open after a server
   restart: run it again (twice in a row has happened, 9.70). An egress FAIL
   needs that node's PL reload or reboot.
4. The dashboard, from the same shell, with the A4 arguments:

   ```sh
   # optional: add --record ~/demo_rec/<name>.rec to record a fallback; a new name each start
   tests/demo-verify/demo_dashboard.sh
   ```

   `--log-dir` keeps each Start's sounder output in
   `~/demo_logs/sounder_<UTC>.log` (the dashboard prints the name), with the
   teardown before it: the A6 end-of-run lines (`RX read check`,
   `AP-87 slot check`, `RX_HOST_STATUS`) land there at Stop.

5. Within the first minute of a Start:
   - the log's sync configuration block lists `steer.enable = true` marked
     `[json]`, and a `Clock steering [0]: ON` line follows;
   - the BS logs `receives only its rx slots (AP-87): TDD_RX_SLOTS active=1`;
   - with a `-fe` config, the `TDD_EXTPIN_SRC` lines of A2b step 3;
   - `python3 tests/demo-verify/pacer_core_check.py --cores 16,18,19` prints
     `ok`. If it names a core, Stop, pick isolated cores it did not name
     (`--cores` again to confirm), restart the dashboard with
     `demo_dashboard.sh --core-map main=<core> --tx-cpu-affinity <core>,<core>`,
     Start.
6. During the demo: a stalled stream, or the BS sub-6 degraded from the start
   with the DCDR line (A8): Stop, then Start. Each card's |H| axis moves in
   10 dB steps when its trace leaves the axis (at most every 3 s); a card that
   keeps its old values while its age grows is stale (the badge shows).
7. Anything that cannot be fixed in a minute: the canned-data fallback (A8b).
8. After the demo: Stop on the page, Ctrl-C in `start_demo.sh`'s terminal, then
   `~/power_down.sh` (the card's section 6). It refuses while a sounder or dashboard is
   up, turns the XUD1A's LO off and the X-band power boards down, powers the nodes
   off, and pauses for each switch you flip (the XUD1A, the nodes, the boards' 12 V);
   last it offers the rig host's own poweroff.

### A9. The CPU isolation experiment (checklist)

Goal: put the timing-critical threads on isolated performance cores and find
which setting buys the most. Cores 0-4 and 10-14 of this host are efficiency
cores (Cortex-A725, down to 338 MHz); 5-9 and 15-19 are performance cores
(Cortex-X925). The plan isolates 15-19: the sounder's dispatch thread on 15,
the UE's two TX pacer workers on 16 and 17, and 18 and 19 kept free for moving
threads around. Steps marked (sudo) are the owner's.

Status: stage 1 is in force on this host (9.43) and the isolated layout runs
the demo (A4). The pacers have since moved to 18 and 19 (A4), so where this
checklist says 16,17, use the cores `pacer_core_check.py` confirms. No stage 2
arm has a record row yet; the steps stay here for when one is run.

**Stage 1: the kernel command line (sudo, then one reboot).**

1. Find where the command line is set (a file in `/etc/default/grub.d/` wins
   over `/etc/default/grub`):
   `grep -rn "GRUB_CMDLINE_LINUX" /etc/default/grub /etc/default/grub.d/ 2>/dev/null; cat /proc/cmdline`
2. Append to `GRUB_CMDLINE_LINUX_DEFAULT` in that file, keeping what is there:
   ```
   isolcpus=domain,managed_irq,15-19 irqaffinity=0-14 rcu_nocbs=15-19 rcu_nocb_poll nowatchdog skew_tick=1
   ```
3. `sudo update-grub`, then `grep -c "isolcpus=domain,managed_irq,15-19" /boot/grub/grub.cfg` (1 or more).
4. Reboot only when no comparison run still needs the old kernel.
5. Verify after the reboot: `cat /sys/devices/system/cpu/isolated` prints
   `15-19`; `cat /proc/cmdline` shows the arguments. Then run `check_setup.py`
   (A4) before anything else: a host reboot bounces the data ports. A node
   whose `egress` line WARNs on a stall count stalled at some time since its
   PL was loaded: report it, and if its run gets no samples at all, reload
   that node's PL or reboot it.
6. Before the first run: `grep CONFIG_NO_HZ_FULL /boot/config-$(uname -r)`
   (stage 2 needs it), and `sudo apt install rt-tests` for cyclictest.
7. Undo: remove the arguments, `sudo update-grub`, reboot.

**The measurement, the same for every arm.**

- Instrument check first: `sudo cyclictest -q -m --laptop -a 16,17 -t 2 --policy=other -i 200 -D 60`,
  the wake-up latency on the TX cores at the TX workers' own priority, before
  any sounder run; the same on 10,11 for comparison. Each thread's line must
  read `P: 0`: a `-p` in any form switches cyclictest to SCHED_FIFO (it then
  says "defaulting realtime priority"). `--laptop` stops it holding
  `/dev/cpu_dma_latency` at 0, which keeps the cores out of deep idle and would
  measure arm 2 instead of the baseline. Repeat it after each runtime setting
  that should change it (for arm 5, `-p 40` in place of `--policy=other`).
- One run per arm, all the same length (600 s is enough to show the late rate),
  R3 `files/houdini-dualband.json`, with the sounder's threads placed by these
  flags (on `run_rung.sh` or the dashboard):
  ```sh
  --sounder-arg=--core_map=main=15 --sounder-arg=--tx_cpu_affinity=16,17
  ```
  plus `tests/demo-verify/irq_sampler.py <out> 10 <secs> 15,16,17` and
  `mer_sampler.py` in the background (pids recorded; nothing copied off the host
  during a run). Compare the UE late / underflow totals, the late-release lines,
  and the pacer's wake-jitter close lines (`demo_report.py`).

**Stage 2: the runtime settings, one arm at a time (sudo; no reboot; each undoable).**

- Arm 0, the baseline: stage 1 only.
- Arm 1, frequency: `for c in 15 16 17 18 19; do echo performance | sudo tee /sys/devices/system/cpu/cpu$c/cpufreq/scaling_governor; done`
  (check `scaling_available_governors` first; if `performance` is missing, set
  `scaling_min_freq` to `cpuinfo_max_freq` on those cores). Undo: the old governor.
- Arm 2, idle states: `ls /sys/devices/system/cpu/cpu16/cpuidle/`, then
  `echo 1 | sudo tee /sys/devices/system/cpu/cpu1[5-9]/cpuidle/state[1-9]/disable`
  (state0, the shallow wait, stays enabled). Undo: `echo 0` to the same files.
- Arm 3, kernel housekeeping: `echo 7fff | sudo tee /sys/devices/virtual/workqueue/cpumask`
  (unbound kernel workers on 0-14), and
  `cat /sys/kernel/mm/transparent_hugepage/enabled` (set `madvise` if it reads
  `always`). Undo: the old values.
- Arm 4, NIC queues: keep the data NICs' receive flows and the pinned threads'
  transmit completions off 15-19, either by `sudo ethtool -X <data-iface> equal 15`
  plus `xps_cpus` maps that send CPUs 15-19 to queues 0-14, or by
  `sudo ethtool -L <data-iface> combined 15`. Change them ONLY with no stream open.
  The host plugin assumes no queue numbers except its zero-copy RX path (AF_XDP,
  `rx_xsk=auto`): check a run's log for `xsk` lines first. If it engaged, it binds
  the highest free queue at setup and steers its flow there with an ntuple rule;
  after `combined 15` that is queue 14, on housekeeping cpu 14. `rx_xsk=off`
  rules it out. Undo: the old channel count and `ethtool -X <data-iface> default`.
- Arm 5, real-time priority: `sudo sysctl kernel.sched_rt_runtime_us=-1` (without
  it a spinning FIFO thread is forced off its core about 50 ms a second), grant
  CAP_SYS_NICE to `build/sounder` (`sudo setcap cap_sys_nice+ep build/sounder`, lost
  on every rebuild), and the sounder's `--tx_stream_args=rt_priority=40` (SCHED_FIFO;
  40 stays under the kernel's threaded-IRQ and RCU priorities, which default to 50),
  always with the workers pinned. Without the capability (or an `RLIMIT_RTPRIO` of
  at least 40) the plugin refuses the TX stream's setup, so the UE radio does not
  open: its log line reads `rt_priority=40: the kernel refused SCHED_FIFO 40`.
- The plugin's receive workers take the same `cpu_affinity=<cpu>` argument per RX
  stream (the sounder has no RX pass-through knob yet; add one if an arm needs them
  on 18 and 19).
- Stage 2b, if the arms leave oversleeps: add `nohz_full=15-19` to the command line
  (one more reboot) and compare against the best arm: it removes the tick from a
  core running one thread, but makes every syscall dearer, and the TX workers make
  many.

Record each arm as a `DEMO_VERIFICATION.md` section 9 row with its settings.
