// Fuzzes the xESC 2040 motor-controller serial receiver (src/lib/xesc_ros/xesc_2040_driver/src/
// xesc_2040_interface.cpp): Xesc2040Interface::rx_thread() reads the bytes the controller firmware
// sends over the serial line, splits them on 0x00 delimiters, COBS-decodes each frame (COBS.h),
// checks its CRC-CCITT and dispatches it by message type into handle_packet().
//
// The input is the byte stream the serial port delivers. The driver's own rx_thread() runs on it
// unchanged; only the serial port (wjwwood/serial's serial::Serial, the ROS "serial" package the
// driver links against; its header is the pinned dependency in /opt/toolchains/deps) is replaced by
// a mock below that hands out the input and, once it is used up, stops the loop the way stop() does
// (rx_thread_run_ = false). rx_thread() and rx_thread_run_ are private, so the class is declared with
// private members public; every dependency header is included first so only the driver class is
// affected.
//
// State kept across inputs: one Xesc2040Interface, configured once via update_settings() as
// xesc_2040_driver.cpp does before start(). rx_thread() itself resets status_ on entry, and the mock
// port starts closed for every input, so each input runs connect -> receive from the same state.
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <exception>
#include <functional>
#include <iomanip>
#include <iostream>
#include <memory>
#include <mutex>
#include <pthread.h>
#include <sstream>
#include <stdexcept>
#include <string>
#include <boost/crc.hpp>
#include <boost/noncopyable.hpp>
#include <serial/serial.h>
#define private public
#include "xesc_2040_driver/xesc_2040_interface.h"
#undef private
#include "xesc_2040_interface.cpp"

namespace {
const uint8_t *g_data = nullptr;
size_t g_size = 0, g_pos = 0;
bool g_open = false;
xesc_2040_driver::Xesc2040Interface *g_iface = nullptr;
}  // namespace

// rx_thread() waits sleep(1) "for the controller to boot" after opening the port; with no controller
// on the other end there is nothing to wait for.
extern "C" unsigned int sleep(unsigned int) { return 0; }

// ---- mock serial port (environment, not project code) ----
namespace serial {
Serial::Serial(const std::string &, uint32_t, Timeout, bytesize_t, parity_t, stopbits_t, flowcontrol_t)
    : pimpl_(nullptr) {}
Serial::~Serial() {}
void Serial::open() { g_open = true; }
bool Serial::isOpen() const { return g_open; }
void Serial::close() { g_open = false; }
void Serial::setPort(const std::string &) {}
std::string Serial::getPort() const { return "/dev/xesc"; }
void Serial::setTimeout(Timeout &) {}
void Serial::setBaudrate(uint32_t) {}
size_t Serial::read(uint8_t *buffer, size_t size) {
  if (g_pos >= g_size) {
    g_iface->rx_thread_run_ = false;  // input used up: end the receive loop
    return 0;
  }
  size_t n = std::min(size, g_size - g_pos);
  std::memcpy(buffer, g_data + g_pos, n);
  g_pos += n;
  return n;
}
size_t Serial::write(const uint8_t *, size_t size) { return size; }
}  // namespace serial

extern "C" int LLVMFuzzerInitialize(int *, char ***) {
  g_iface = new xesc_2040_driver::Xesc2040Interface([](const std::string &) {});
  // left_xesc in src/open_mower/params/hardware_specific/YardForce500/comms_xesc_2040_params.yaml
  uint8_t hall_table[8] = {255, 5, 3, 4, 1, 6, 2, 255};
  g_iface->update_settings(hall_table, 0.5f, 20.0f, false, 0.0f, 0.0f, 0.0f, 60.0f);
  return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  g_data = data;
  g_size = size;
  g_pos = 0;
  g_open = false;
  g_iface->rx_thread_run_ = true;
  g_iface->rx_thread();
  return 0;
}
