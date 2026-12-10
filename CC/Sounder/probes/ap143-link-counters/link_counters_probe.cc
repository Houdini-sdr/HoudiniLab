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
//
// Build on the rig host from CC/Sounder (the venv carries SoapySDR):
//   g++ -std=c++17 -Iinclude -I$VIRTUAL_ENV/include -L$VIRTUAL_ENV/lib
//     probes/ap143-link-counters/link_counters_probe.cc -lSoapySDR -o <out>
#include <SoapySDR/Device.hpp>

#include <cstdio>
#include <string>

#include "houdini/link_health.h"

int main(int argc, char** argv) {
  if (argc < 2) {
    std::fprintf(stderr, "usage: link_counters_probe <node address> [<port>]\n");
    return 2;
  }
  const std::string ip = argv[1];
  const std::string port = argc > 2 ? argv[2] : "55132";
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
  } catch (const std::exception& e) {
    std::printf("FAIL  the probe threw: %s\n", e.what());
  }
  if (dev != nullptr) SoapySDR::Device::unmake(dev);
  return rc;
}
