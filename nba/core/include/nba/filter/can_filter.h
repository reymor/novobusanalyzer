#ifndef NBA_CORE_INCLUDE_NBA_FILTER_CAN_FILTER_H_
#define NBA_CORE_INCLUDE_NBA_FILTER_CAN_FILTER_H_

#include <cstdint>
#include <vector>

#include "nba/bus/can_frame.h"

namespace nba::filter {

struct CanFilterRule {
  std::uint32_t id = 0;
  // Bits compared. 0x7FF for standard, 0x1FFFFFFF for extended.
  std::uint32_t mask = 0x7FF;
  bool extended = false;
  bool enabled = true;
};

// Message filter for classic and extended CAN identifiers.
//
// Include mode keeps only matching identifiers, Exclude mode drops matching
// identifiers. With no active rules every frame is accepted.
class CanFilter {
 public:
  enum class Mode {
    Include = 0,
    Exclude = 1,
  };

  void setMode(Mode mode) { mode_ = mode; }
  Mode mode() const { return mode_; }

  void setRules(std::vector<CanFilterRule> rules);
  const std::vector<CanFilterRule>& rules() const { return rules_; }

  void clear();
  bool isActive() const { return !rules_.empty(); }

  bool accepts(const bus::CanFrame& frame) const;

 private:
  Mode mode_ = Mode::Include;
  std::vector<CanFilterRule> rules_;
};

}  // namespace nba::filter

#endif  // NBA_CORE_INCLUDE_NBA_FILTER_CAN_FILTER_H_
