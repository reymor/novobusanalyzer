#include "socketcan_driver.h"

#include <dirent.h>
#include <linux/can.h>
#include <linux/can/raw.h>
#include <net/if.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fstream>
#include <vector>

namespace nba::drivers {
namespace {

constexpr const char* kSysClassNet = "/sys/class/net";

std::uint64_t monotonicNanoseconds() {
  struct timespec ts {};
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return static_cast<std::uint64_t>(ts.tv_sec) * 1000000000ULL +
         static_cast<std::uint64_t>(ts.tv_nsec);
}

bool readInterfaceType(const std::string& name, int* type) {
  std::ifstream file(std::string(kSysClassNet) + "/" + name + "/type");
  if (!file.is_open()) {
    return false;
  }
  int value = -1;
  if (!(file >> value)) {
    return false;
  }
  *type = value;
  return true;
}

}  // namespace

SocketCanDriver::~SocketCanDriver() { close(); }

bool SocketCanDriver::open(const bus::CanChannelConfig& config) {
  close();

  if (config.interface_name.empty()) {
    setError("no CAN interface name was given");
    return false;
  }

  const unsigned int index = if_nametoindex(config.interface_name.c_str());
  if (index == 0) {
    setError("interface not found: " + config.interface_name);
    return false;
  }

  int fd = socket(PF_CAN, SOCK_RAW, CAN_RAW);
  if (fd < 0) {
    setError(std::string("socket(PF_CAN) failed: ") + std::strerror(errno));
    return false;
  }

  const int loopback = config.loopback ? 1 : 0;
  setsockopt(fd, SOL_CAN_RAW, CAN_RAW_LOOPBACK, &loopback, sizeof(loopback));

  const int receive_own = config.receive_own_messages ? 1 : 0;
  setsockopt(fd, SOL_CAN_RAW, CAN_RAW_RECV_OWN_MSGS, &receive_own,
             sizeof(receive_own));

  // Accept CAN FD frames as well. On kernels without FD support this simply
  // fails and classic CAN continues to work.
  const int enable_fd = 1;
  setsockopt(fd, SOL_CAN_RAW, CAN_RAW_FD_FRAMES, &enable_fd, sizeof(enable_fd));

  struct sockaddr_can address {};
  address.can_family = AF_CAN;
  address.can_ifindex = static_cast<int>(index);

  if (bind(fd, reinterpret_cast<struct sockaddr*>(&address),
           sizeof(address)) < 0) {
    setError(std::string("bind failed: ") + std::strerror(errno));
    ::close(fd);
    return false;
  }

  socket_ = fd;
  running_.store(true);
  thread_ = std::thread(&SocketCanDriver::receiveLoop, this);
  return true;
}

void SocketCanDriver::close() {
  running_.store(false);
  if (thread_.joinable()) {
    thread_.join();
  }
  if (socket_ >= 0) {
    ::close(socket_);
    socket_ = -1;
  }
}

bool SocketCanDriver::send(const bus::CanFrame& frame) {
  if (socket_ < 0) {
    setError("channel is not open");
    return false;
  }
  if (!frame.fd && frame.length() > CAN_MAX_DLEN) {
    setError("classic CAN payload exceeds 8 bytes");
    return false;
  }
  if (frame.fd && frame.length() > CANFD_MAX_DLEN) {
    setError("CAN FD payload exceeds 64 bytes");
    return false;
  }

  if (frame.fd) {
    struct canfd_frame raw {};
    if (frame.error) {
      raw.can_id = CAN_ERR_FLAG;
    } else {
      raw.can_id =
          frame.id & (frame.isExtended() ? CAN_EFF_MASK : CAN_SFF_MASK);
      if (frame.isExtended()) {
        raw.can_id |= CAN_EFF_FLAG;
      }
    }
    raw.len = frame.length();
    raw.flags = 0;
    if (frame.bitrate_switch) {
      raw.flags |= CANFD_BRS;
    }
    if (frame.error_state_indicator) {
      raw.flags |= CANFD_ESI;
    }
    if (raw.len > 0) {
      std::memcpy(raw.data, frame.data.data(), raw.len);
    }
    const ssize_t written = ::write(socket_, &raw, sizeof(raw));
    if (written != static_cast<ssize_t>(sizeof(raw))) {
      setError(std::string("write failed: ") + std::strerror(errno));
      return false;
    }
    return true;
  }

  struct can_frame raw {};
  if (frame.error) {
    raw.can_id = CAN_ERR_FLAG;
  } else {
    raw.can_id = frame.id & (frame.isExtended() ? CAN_EFF_MASK : CAN_SFF_MASK);
    if (frame.isExtended()) {
      raw.can_id |= CAN_EFF_FLAG;
    }
    if (frame.remote) {
      raw.can_id |= CAN_RTR_FLAG;
    }
  }
  raw.can_dlc = frame.length();
  if (raw.can_dlc > 0) {
    std::memcpy(raw.data, frame.data.data(), raw.can_dlc);
  }

  const ssize_t written = ::write(socket_, &raw, sizeof(raw));
  if (written != static_cast<ssize_t>(sizeof(raw))) {
    setError(std::string("write failed: ") + std::strerror(errno));
    return false;
  }
  return true;
}

void SocketCanDriver::setFrameHandler(bus::ICanDriver::FrameHandler handler) {
  std::lock_guard<std::mutex> lock(mutex_);
  handler_ = std::move(handler);
}

std::string SocketCanDriver::lastError() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return error_;
}

void SocketCanDriver::setError(std::string message) {
  std::lock_guard<std::mutex> lock(mutex_);
  error_ = std::move(message);
}

void SocketCanDriver::receiveLoop() {
  struct pollfd descriptor {};
  descriptor.fd = socket_;
  descriptor.events = POLLIN;

  while (running_.load()) {
    const int ready = poll(&descriptor, 1, 100);
    if (ready < 0) {
      if (errno == EINTR) {
        continue;
      }
      setError(std::string("poll failed: ") + std::strerror(errno));
      break;
    }
    if (ready == 0) {
      continue;
    }
    if ((descriptor.revents & POLLIN) == 0) {
      continue;
    }

    struct canfd_frame raw {};
    const ssize_t received = ::read(socket_, &raw, sizeof(raw));
    if (received < 0) {
      if (errno == EINTR) {
        continue;
      }
      setError(std::string("read failed: ") + std::strerror(errno));
      break;
    }
    if (received != static_cast<ssize_t>(sizeof(struct can_frame)) &&
        received != static_cast<ssize_t>(sizeof(struct canfd_frame))) {
      setError("unexpected SocketCAN frame size");
      break;
    }

    bus::CanFrame frame;
    frame.timestamp_ns = monotonicNanoseconds();
    frame.channel = 0;
    frame.dlc = raw.len;
    frame.error = (raw.can_id & CAN_ERR_FLAG) != 0;
    frame.format = (raw.can_id & CAN_EFF_FLAG) != 0 ? bus::CanFormat::Extended
                                                    : bus::CanFormat::Standard;
    frame.id = raw.can_id & (frame.isExtended() ? CAN_EFF_MASK : CAN_SFF_MASK);

    if (received == static_cast<ssize_t>(sizeof(struct canfd_frame))) {
      frame.fd = (raw.flags & CANFD_FDF) != 0;
      frame.bitrate_switch = (raw.flags & CANFD_BRS) != 0;
      frame.error_state_indicator = (raw.flags & CANFD_ESI) != 0;
      frame.remote = false;
    } else {
      frame.remote = (raw.can_id & CAN_RTR_FLAG) != 0;
    }

    const std::uint8_t length = frame.length();
    if (length > 0) {
      std::memcpy(frame.data.data(), raw.data, length);
    }

    bus::ICanDriver::FrameHandler handler;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      handler = handler_;
    }
    if (handler) {
      handler(frame);
    }
  }
}

}  // namespace nba::drivers

namespace nba::bus {

std::vector<std::string> listCanInterfaces() {
  std::vector<std::string> interfaces;

  DIR* directory = opendir(drivers::kSysClassNet);
  if (directory == nullptr) {
    return interfaces;
  }

  while (struct dirent* entry = readdir(directory)) {
    const std::string name(entry->d_name);
    if (name == "." || name == "..") {
      continue;
    }
    int type = -1;
    if (drivers::readInterfaceType(name, &type) && type == 280 /* ARPHRD_CAN */) {
      interfaces.push_back(name);
    }
  }
  closedir(directory);

  std::sort(interfaces.begin(), interfaces.end());
  return interfaces;
}

bool isCanInterface(const std::string& name) {
  int type = -1;
  return drivers::readInterfaceType(name, &type) && type == 280 /* ARPHRD_CAN */;
}

}  // namespace nba::bus
