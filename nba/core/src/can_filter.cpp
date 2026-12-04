#include "nba/filter/can_filter.h"

#include <utility>

namespace nba::filter {

void CanFilter::setRules(std::vector<CanFilterRule> rules) {
  rules_ = std::move(rules);
}

void CanFilter::clear() { rules_.clear(); }

bool CanFilter::accepts(const bus::CanFrame& frame) const {
  if (rules_.empty()) {
    return true;
  }

  bool has_enabled = false;
  bool matched = false;
  for (const auto& rule : rules_) {
    if (!rule.enabled) {
      continue;
    }
    has_enabled = true;
    if (rule.extended != frame.isExtended()) {
      continue;
    }
    if ((frame.id & rule.mask) == (rule.id & rule.mask)) {
      matched = true;
      break;
    }
  }

  if (!has_enabled) {
    return true;
  }
  return mode_ == Mode::Include ? matched : !matched;
}

}  // namespace nba::filter
