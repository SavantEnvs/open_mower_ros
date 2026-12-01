// Fuzzes xbot_monitoring's LogBuffer (src/lib/xbot_monitoring/src/LogBuffer.h): every WARN+ line any
// ROS node logs reaches it through /rosout_agg -> rosout_callback -> LogBuffer::add (cut + three
// std::regex redactions), and MQTT clients read it back through the logs.recent RPC, whose answer
// xbot_mqtt's provider dumps with error_handler_t::replace.
//
// Input: NUL-separated log lines. The first byte of each line picks the rosgraph_msgs/Log level
// (DEBUG/INFO/WARN/ERROR/FATAL, so lines below WARN are dropped like upstream), the rest is the msg.
#include <cstddef>
#include <cstdint>
#include <string>

#include "LogBuffer.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  static const uint8_t levels[] = {rosgraph_msgs::Log::DEBUG, rosgraph_msgs::Log::INFO, rosgraph_msgs::Log::WARN,
                                   rosgraph_msgs::Log::ERROR, rosgraph_msgs::Log::FATAL};
  // Same capacity as xbot_monitoring's global log_buffer; fresh per input so inputs stay independent.
  LogBuffer buffer(1000);
  size_t pos = 0;
  uint32_t sec = 1;
  while (pos < size) {
    size_t end = pos;
    while (end < size && data[end] != 0) end++;
    if (end > pos) {
      rosgraph_msgs::Log log;
      log.level = levels[data[pos] % 5];
      log.header.stamp = ros::Time(sec++, 0);
      log.name = "/fuzz_node";
      log.msg.assign(reinterpret_cast<const char*>(data + pos + 1), end - pos - 1);
      buffer.add(log);
    }
    pos = end + 1;
  }
  // logs.recent defaults: since 0, level WARN, limit 200 (xbot_monitoring.cpp RPC_METHOD("logs.recent"))
  json result = buffer.get(0, rosgraph_msgs::Log::WARN, 200);
  std::string out = result.dump(-1, ' ', false, json::error_handler_t::replace);
  volatile size_t sink = out.size();
  (void)sink;
  return 0;
}
