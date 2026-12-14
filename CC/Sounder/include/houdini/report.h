/**
 * @file houdini/report.h
 * @brief One reader for the driver's readSetting reports (SoapyHoudiniSDR 0.9.0
 * and newer, its HOUDINI_PROTOCOL.md section 2.8).
 *
 * A report is `;`-joined groups of `,`-joined `name=value` fields: an optional
 * device-wide group first, then labelled groups `<scope><index>:` (`ch0:`,
 * `p1:`, `adc0.1:`, `i0:`). `none` is the one empty form. A multi-part report
 * (RFDC_PREFLIGHT, RFDC_SNAPSHOT) is lines of `<part>: <report>`; part() takes
 * one of them. Every site that reads a report goes through here, so a change of
 * the grammar is a change of this file.
 */
#pragma once

#include <map>
#include <string>
#include <utility>
#include <vector>

namespace houdini {
namespace report {

using Fields = std::map<std::string, std::string>;

struct Report {
  bool none = false;  ///< the report read `none`
  Fields device;      ///< the device-wide group, the one with no label
  std::vector<std::pair<std::string, Fields>> groups;  ///< the labelled groups in order: {"ch0", {..}}

  /// The fields of the group labelled `label` ("" is the device-wide group), or nullptr.
  const Fields* group(const std::string& label) const {
    if (label.empty()) return &device;
    for (const auto& g : groups)
      if (g.first == label) return &g.second;
    return nullptr;
  }
  /// One field of one group ("" is the device-wide group); "" when either is absent.
  std::string get(const std::string& label, const std::string& key) const {
    const Fields* f = group(label);
    if (f == nullptr) return "";
    const auto it = f->find(key);
    return it == f->end() ? std::string() : it->second;
  }
  /// One field of the device-wide group; "" when absent.
  std::string get(const std::string& key) const { return get("", key); }
};

namespace detail {
inline std::string trim(const std::string& s) {
  const size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
  return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}
/// A group label: lower-case letters, then digits and dots, ending in a digit
/// (`ch0`, `p3`, `adc0.1`, `i12`). `verdict` and `detail` are part names, not labels.
inline bool isLabel(const std::string& s) {
  size_t i = 0;
  while (i < s.size() && s[i] >= 'a' && s[i] <= 'z') ++i;
  if (i == 0 || i == s.size()) return false;
  for (size_t j = i; j < s.size(); ++j)
    if (!((s[j] >= '0' && s[j] <= '9') || s[j] == '.')) return false;
  return s.back() >= '0' && s.back() <= '9';
}
inline std::vector<std::string> split(const std::string& s, char d) {
  std::vector<std::string> out;
  size_t p = 0;
  for (;;) {
    const size_t e = s.find(d, p);
    out.push_back(s.substr(p, e == std::string::npos ? std::string::npos : e - p));
    if (e == std::string::npos) return out;
    p = e + 1;
  }
}
}  // namespace detail

/// One report line. Surrounding blanks and a trailing newline are ignored; an
/// item without `=` is skipped.
inline Report parse(const std::string& raw) {
  Report r;
  const std::string t = detail::trim(raw);
  if (t == "none") {
    r.none = true;
    return r;
  }
  if (t.empty()) return r;
  for (std::string g : detail::split(t, ';')) {
    std::string label;
    const size_t c = g.find(':'), q = g.find('=');
    if (c != std::string::npos && (q == std::string::npos || c < q) && detail::isLabel(g.substr(0, c))) {
      label = g.substr(0, c);
      g = g.substr(c + 1);
    }
    Fields f;
    for (const auto& kv : detail::split(g, ',')) {
      const size_t eq = kv.find('=');
      if (eq != std::string::npos) f[detail::trim(kv.substr(0, eq))] = detail::trim(kv.substr(eq + 1));
    }
    if (label.empty()) {
      r.device.insert(f.begin(), f.end());
    } else {
      r.groups.emplace_back(label, std::move(f));
    }
  }
  return r;
}

/// The report of one part of a multi-part render: the text after `<name>: ` on
/// the line that starts with it ("" when no line does). RFDC_PREFLIGHT's first
/// line is `verdict: result=..;i0:..`, its second `detail: ..`.
inline std::string part(const std::string& raw, const std::string& name) {
  const std::string head = name + ": ";
  for (const auto& line : detail::split(raw, '\n')) {
    const std::string l = detail::trim(line);
    if (l.rfind(head, 0) == 0) return l.substr(head.size());
  }
  return "";
}

}  // namespace report
}  // namespace houdini
