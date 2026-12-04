#ifndef NBA_CORE_INCLUDE_NBA_BUS_CAN_DRIVER_H_
#define NBA_CORE_INCLUDE_NBA_BUS_CAN_DRIVER_H_

#include <functional>
#include <string>
#include <vector>

#include "nba/bus/can_frame.h"
#include "nba/bus/frame_source.h"

namespace nba::bus {

struct CanChannelConfig {
  std::string interface_name;  // e.g. "can0" or "vcan0"
  std::uint32_t bitrate = 500000;
  bool listen_only = false;
  bool loopback = false;
  bool receive_own_messages = false;
};

// Driver interface layer for CAN hardware.
//
// This is the portable counterpart of the legacy CBaseDIL_CAN contract. A
// driver owns the hardware connection and delivers received frames through a
// callback. Implementations are expected to run their own receive thread.
class ICanDriver : public IFrameSource {
 public:
  using FrameHandler = IFrameSource::FrameHandler;

  virtual ~ICanDriver() = default;

  // Short driver name, for example "socketcan" or "simulation".
  virtual std::string name() const = 0;

  // Open the channel. Returns false and sets lastError() on failure.
  virtual bool open(const CanChannelConfig& config) = 0;

  // Stop receiving and release the channel. Safe to call more than once.
  virtual void close() = 0;

  virtual bool isOpen() const = 0;

  // Transmit one frame. Returns false and sets lastError() on failure.
  virtual bool send(const CanFrame& frame) = 0;

  // Set the callback invoked for every received frame. May be called before
  // or after open(); the handler must be safe to call from the driver thread.
  virtual void setFrameHandler(FrameHandler handler) = 0;

  // Description of the most recent error, or an empty string.
  virtual std::string lastError() const = 0;

  // IFrameSource: a driver is running while the channel is open.
  bool isRunning() const override { return isOpen(); }
  void stop() override { close(); }
};

// Names of CAN-capable network interfaces present on this machine.
std::vector<std::string> listCanInterfaces();

// True if `name` is a present, CAN-capable network interface.
bool isCanInterface(const std::string& name);

}  // namespace nba::bus

#endif  // NBA_CORE_INCLUDE_NBA_BUS_CAN_DRIVER_H_
