#ifndef NBA_CORE_INCLUDE_NBA_BUS_FRAME_SOURCE_H_
#define NBA_CORE_INCLUDE_NBA_BUS_FRAME_SOURCE_H_

#include <functional>
#include <string>

#include "nba/bus/can_frame.h"

namespace nba::bus {

// Common lifecycle for anything that produces frames: hardware drivers,
// the simulation bus and trace replay. Consumers only need this interface.
class IFrameSource {
 public:
  using FrameHandler = std::function<void(const CanFrame&)>;

  virtual ~IFrameSource() = default;

  virtual std::string name() const = 0;
  virtual void setFrameHandler(FrameHandler handler) = 0;
  virtual bool isRunning() const = 0;
  virtual void stop() = 0;
};

}  // namespace nba::bus

#endif  // NBA_CORE_INCLUDE_NBA_BUS_FRAME_SOURCE_H_
