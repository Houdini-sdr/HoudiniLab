"""One reader for the driver's readSetting reports (SoapyHoudiniSDR 0.9.0 and
newer, its HOUDINI_PROTOCOL.md section 2.8); the C++ twin is
include/houdini/report.h.

A report is `;`-joined groups of `,`-joined `name=value` fields: an optional
device-wide group first, then labelled groups `<scope><index>:` (`ch0:`, `p1:`,
`adc0.1:`, `i0:`). `none` is the one empty form. Every Python tool that reads a
report goes through here, so a change of the grammar is a change of this file.
"""
import re

_LABEL = re.compile(r"^[a-z]+[0-9][0-9.]*$")


def parse_report(raw):
    """(device, groups): the device-wide fields as a dict, and the labelled
    groups as an ordered dict {label: {name: value}}. `none` and an empty read
    give ({}, {}); an item without `=` is skipped."""
    device, groups = {}, {}
    text = (raw or "").strip()
    if text in ("", "none"):
        return device, groups
    for g in text.split(";"):
        label = None
        c, q = g.find(":"), g.find("=")
        if c >= 0 and (q < 0 or c < q) and _LABEL.match(g[:c]) and g[c - 1].isdigit():
            label, g = g[:c], g[c + 1:]
        fields = {}
        for kv in g.split(","):
            if "=" in kv:
                k, v = kv.split("=", 1)
                fields[k.strip()] = v.strip()
        if label is None:
            device.update(fields)
        else:
            groups[label] = fields
    return device, groups
