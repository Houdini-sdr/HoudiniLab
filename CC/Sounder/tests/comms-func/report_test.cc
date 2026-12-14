// houdini/report.h, the one reader for the driver's readSetting reports
// (SoapyHoudiniSDR 0.9.0's grammar). The texts are rows of the driver's golden
// corpus (shared/testdata/report_golden.txt at 18ad8e1c), named beside each.
// Each assertion names the mutation that breaks it.
#include <cstdio>
#include <string>

#include "houdini/bs_slots.h"
#include "houdini/report.h"

static int failures = 0;
static void check(bool ok, const char* what) {
  std::printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) ++failures;
}

int main() {
  namespace rp = houdini::report;
  {  // tdd_arm_accepted, tdd_arm_none
    const auto r = rp::parse("epoch=123456789,stop=123500000,state=armed,accepted=1\n");
    check(r.get("epoch") == "123456789" && r.get("accepted") == "1" && r.get("state") == "armed" && r.groups.empty(),
          "a device-wide group: each field by its name, a trailing newline ignored (mutation: blanks as the "
          "separator, the 0.8.0 form, which reads one token)");
    const auto n = rp::parse("none");
    check(n.none && n.device.empty() && n.groups.empty() && n.get("accepted").empty(),
          "'none' is the empty form: no field (mutation: 'none' read as a field or a label)");
  }
  {  // extpin_stat_tx
    const auto r = rp::parse(
        "pa_ready=1,tx_sel=1,ctrl_sw=0,src_applied=tdd,applied=tx,seq_busy=0,src_pending=0,drive_allow=1;"
        "ch0:drive_allow=1;ch1:drive_allow=0");
    check(r.get("drive_allow") == "1" && r.get("ch0", "drive_allow") == "1" && r.get("ch1", "drive_allow") == "0" &&
              r.groups.size() == 2,
          "the device-wide field and each channel's own field of one name are apart (mutation: groups merged into "
          "the device-wide one, ch1's 0 overwriting its 1)");
    check(r.get("ch2", "drive_allow").empty() && r.group("ch2") == nullptr,
          "an absent group reads empty (mutation: a missing label answered from the device-wide group)");
  }
  {  // rfdc_adc_cal_two_blocks
    const auto r = rp::parse("adc0.0:dither=on,cal=mode2,cal_intent=mode2,dither_intent=policy;"
                             "adc2.1:dither=off,cal=auto,cal_intent=auto,dither_intent=policy");
    check(r.get("adc0.0", "cal") == "mode2" && r.get("adc2.1", "cal") == "auto" && r.device.empty(),
          "a dotted label is one group (mutation: a label must be letters then digits only)");
  }
  {  // preflight_ok, preflight_fail's shape
    const std::string raw = "verdict: result=fail;i0:class=fail,at=adc0.0,what=ovr_voltage\ndetail: irq_fires=0";
    check(rp::part(raw, "verdict") == "result=fail;i0:class=fail,at=adc0.0,what=ovr_voltage" &&
              rp::part(raw, "detail") == "irq_fires=0" && rp::part(raw, "build").empty(),
          "part() takes one line's report after '<part>: ' (mutation: the whole read, the detail line read as items)");
    const auto v = rp::parse(rp::part(raw, "verdict"));
    check(v.get("result") == "fail" && v.get("i0", "at") == "adc0.0",
          "a value holding a dot is a value, not a label (mutation: 'at=adc0.0' split at its dot)");
    const auto left_on = rp::parse("verdict: result=ok");
    check(left_on.groups.empty() && left_on.get("result").empty() && left_on.get("verdict", "result").empty(),
          "'verdict' is no label (a label ends in a digit): a part prefix left on forms no group and no 'result' "
          "(mutation: any word before ':' a label, which files result=ok under 'verdict')");
  }
  {  // rx_bank_two's stop=late+link, tdd_rx_slots_active
    check(rp::parse("ch1:gated=7,stop=late+link").get("ch1", "stop") == "late+link" &&
              rp::parse("active=1,rx_symbols=s1+s2").get("rx_symbols") == "s1+s2",
          "a '+' inside a value is kept (mutation: '+' taken as a separator)");
  }
  {  // the framer's RX slot check: rxBits -> rx_symbols, as tdd_rx_slots_active names them
    namespace bs = houdini::bsslots;
    check(bs::rxSymbols("0110") == "s1+s2" && bs::rxSymbols("0000") == "none" && bs::rxSymbols("1") == "s0",
          "rxSymbols names each rx slot s<k> from 0, '+'-joined, 'none' with none (mutations: counted from 1; '' for "
          "none)");
    check(bs::rxSymbols(bs::rxBits(bs::tddPattern("BGPUGGGGGGGGGGGGGGGG", true))) == "s2+s3",
          "the demo's slots-only schedule receives in P and U alone (mutation: the beacon slot's rx bit left on)");
  }
  std::printf("%s: %d failure(s)\n", failures == 0 ? "ALL PASS" : "FAILED", failures);
  return failures == 0 ? 0 : 1;
}
