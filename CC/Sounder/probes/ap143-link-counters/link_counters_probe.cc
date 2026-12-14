// AP-139 on silicon: does the link monitor's collector read the 100G link and
// ingress counts from a real node? Its periodic line reads "clean" either way
// (no counter read is also no rise), so a clean run does not show it. Read-only:
// on the probe's own device handle it sets up no stream and writes nothing; it
// prints LINK_STATUS, LINK_FALL and INGRESS_STATUS as the node writes them,
// then the collector's link.* and ingress.* counters, and passes when the four
// it alarms on are all there (events, rsfec_uncorrected, full, bad) and the
// two it must not collect are not (rsfec_corrected, other).
//
//   link_counters_probe <node address> [<port, default 55132>]
//   link_counters_probe <node address> watch <seconds>
//
// The watch form is the positive control for a link loss: after the reads it
// takes the monitor's baseline and checks every 2 s for <seconds>, printing
// each check, while someone pulls the node's 100G cable and plugs it back. It
// passes when exactly one check carries "link.events +1" with a "link fall:"
// record, no check carries another counter (the RS-FEC counts are not judged
// in a loss window), and the link reads up=1 at the end. Run it with no stream
// on the node: a stall while the link is down can wedge the egress.
//
// Build on the rig host from CC/Sounder (the venv carries SoapySDR):
//   g++ -std=c++17 -Iinclude -I$VIRTUAL_ENV/include -L$VIRTUAL_ENV/lib
//     probes/ap143-link-counters/link_counters_probe.cc -lSoapySDR -o <out>
#include <SoapySDR/Device.hpp>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <string>
#include <thread>

#include "houdini/link_health.h"

int main(int argc, char** argv) {
  const bool watch = argc > 2 && std::string(argv[2]) == "watch";
  int watch_s = 0;
  if (watch) {
    char* end = nullptr;
    const long v = argc == 4 ? std::strtol(argv[3], &end, 10) : 0;
    watch_s = end != nullptr && end != argv[3] && *end == '\0' && v > 0 && v <= 86400 ? static_cast<int>(v) : 0;
  }
  if (argc < 2 || argc > 4 || (watch && watch_s == 0) || (!watch && argc > 3)) {
    std::fprintf(stderr,
                 "usage: link_counters_probe <node address> [<port, default 55132>]\n"
                 "       link_counters_probe <node address> watch <seconds, 1 to 86400>\n");
    return 2;
  }
  const std::string ip = argv[1];
  const std::string port = !watch && argc > 2 ? argv[2] : "55132";
  SoapySDR::Kwargs args = {{"driver", "houdinisdr"},
                           {"remote", "tcp://" + ip + ":" + port},
                           {"remote:driver", "houdinisdr-device"},
                           {"remote:type", "houdinisdr"},
                           {"timeout", "3000000"}};
  SoapySDR::Device* dev = nullptr;
  int rc = 1;
  try {
    dev = SoapySDR::Device::make(args);
    for (const char* k : {"LINK_STATUS", "LINK_FALL", "INGRESS_STATUS", "EGRESS_STATUS"})
      std::printf("%-15s = %s\n", k, dev->readSetting(k).c_str());
    const auto c = houdini::health::collectCounters([dev](const std::string& k) { return dev->readSetting(k); });
    bool have = true;
    for (const char* k : {"link.events", "link.rsfec_uncorrected", "ingress.full", "ingress.bad"}) {
      const auto it = c.find(k);
      std::printf("collected %-24s %s\n", k, it == c.end() ? "MISSING" : std::to_string(it->second).c_str());
      have = have && it != c.end();
    }
    const bool none_extra = c.count("link.rsfec_corrected") == 0 && c.count("ingress.other") == 0;
    std::printf("%s  the collector reads the four link and ingress counts the monitor alarms on\n",
                have ? "PASS" : "FAIL");
    std::printf("%s  and not rsfec_corrected or ingress other\n", none_extra ? "PASS" : "FAIL");
    rc = have && none_extra ? 0 : 1;
    if (watch && rc == 0) {
      houdini::health::LinkHealth h([dev](const std::string& k) { return dev->readSetting(k); }, "probe " + ip);
      int falls = 0, others = 0;
      for (int t = 0; t < watch_s; t += 2) {
        std::this_thread::sleep_for(std::chrono::seconds(2));
        const auto r = h.check();
        const std::time_t now = std::time(nullptr);
        char hms[16];
        std::strftime(hms, sizeof hms, "%H:%M:%S", std::gmtime(&now));
        const std::string st = houdini::report::parse(dev->readSetting("LINK_STATUS")).get("state");
        std::printf("%s link %-7s %s\n", hms, st.c_str(), r.line().c_str());
        std::fflush(stdout);
        // the monitor writes "unreadable (...)" when the LINK_FALL read fails: no record
        const bool fell = r.increases.count("link.events") == 1 && r.increases.at("link.events") == 1 &&
                          !r.link_fall.empty() && r.link_fall.rfind("unreadable (", 0) != 0;
        falls += fell ? 1 : 0;
        others += static_cast<int>(r.increases.size()) - (fell ? 1 : 0) + (r.pl_reload.empty() ? 0 : 1);
      }
      const bool up = houdini::report::parse(dev->readSetting("LINK_STATUS")).get("up") == "1";
      std::printf("%s  exactly one check reports link.events +1 with its LINK_FALL record (%d)\n",
                  falls == 1 ? "PASS" : "FAIL", falls);
      std::printf("%s  no other counter rose and no PL reload was read (%d)\n", others == 0 ? "PASS" : "FAIL",
                  others);
      std::printf("%s  the link reads up=1 at the end\n", up ? "PASS" : "FAIL");
      rc = falls == 1 && others == 0 && up ? 0 : 1;
    }
  } catch (const std::exception& e) {
    std::printf("FAIL  the probe threw: %s\n", e.what());
    rc = 1;
  }
  if (dev != nullptr) SoapySDR::Device::unmake(dev);
  return rc;
}
