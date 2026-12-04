// Verify include, exclude and mask behaviour of the CAN filter.

#include <cstdint>
#include <iostream>
#include <vector>

#include "nba/filter/can_filter.h"

namespace {

nba::bus::CanFrame makeFrame(std::uint32_t id, bool extended) {
  nba::bus::CanFrame frame;
  frame.id = id;
  frame.format = extended ? nba::bus::CanFormat::Extended
                          : nba::bus::CanFormat::Standard;
  frame.dlc = 1;
  return frame;
}

}  // namespace

int main() {
  const auto standard_100 = makeFrame(0x100, false);
  const auto standard_101 = makeFrame(0x101, false);
  const auto standard_200 = makeFrame(0x200, false);
  const auto extended = makeFrame(0x18FF50E5, true);

  nba::filter::CanFilter filter;

  // No rules: everything passes.
  if (!filter.accepts(standard_100) || !filter.accepts(extended)) {
    std::cerr << "empty filter rejected a frame\n";
    return 1;
  }

  nba::filter::CanFilterRule rule_100;
  rule_100.id = 0x100;
  rule_100.mask = 0x7FF;
  rule_100.extended = false;

  nba::filter::CanFilterRule rule_extended;
  rule_extended.id = 0x18FF50E5;
  rule_extended.mask = 0x1FFFFFFF;
  rule_extended.extended = true;

  filter.setMode(nba::filter::CanFilter::Mode::Include);
  filter.setRules({rule_100, rule_extended});
  if (!filter.accepts(standard_100) || !filter.accepts(extended) ||
      filter.accepts(standard_101) || filter.accepts(standard_200)) {
    std::cerr << "include filter mismatch\n";
    return 2;
  }

  filter.setMode(nba::filter::CanFilter::Mode::Exclude);
  if (filter.accepts(standard_100) || filter.accepts(extended) ||
      !filter.accepts(standard_101) || !filter.accepts(standard_200)) {
    std::cerr << "exclude filter mismatch\n";
    return 3;
  }

  // Masked rule: 0x100 with mask 0x700 matches 0x100..0x1FF.
  nba::filter::CanFilter masked;
  nba::filter::CanFilterRule masked_rule;
  masked_rule.id = 0x100;
  masked_rule.mask = 0x700;
  masked_rule.extended = false;
  masked.setRules({masked_rule});
  if (!masked.accepts(makeFrame(0x1A0, false)) ||
      masked.accepts(makeFrame(0x200, false))) {
    std::cerr << "masked filter mismatch\n";
    return 4;
  }

  // Disabled rules do not filter.
  auto disabled = masked_rule;
  disabled.enabled = false;
  masked.setRules({disabled});
  if (!masked.accepts(standard_200)) {
    std::cerr << "disabled rule filtered a frame\n";
    return 5;
  }

  return 0;
}
