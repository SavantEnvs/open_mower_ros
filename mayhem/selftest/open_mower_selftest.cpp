// Known-answer tests for the code the fuzz targets reach (mayhem/test.sh runs this). Prints one
// "PASS <name>" / "FAIL <name>" line per check; test.sh counts them.
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "LogBuffer.h"
#include "vesc_driver/vesc_packet.h"
#include "vesc_driver/vesc_packet_factory.h"

using namespace vesc_driver;

static int failures = 0;
static void check(bool ok, const char* name) {
  std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
  if (!ok) failures++;
}

// CRC-16/XMODEM, written independently of the project's boost::crc typedef
static uint16_t xmodem(const std::vector<uint8_t>& d) {
  uint16_t crc = 0;
  for (uint8_t b : d) {
    crc ^= static_cast<uint16_t>(b) << 8;
    for (int i = 0; i < 8; i++) crc = (crc & 0x8000) ? static_cast<uint16_t>((crc << 1) ^ 0x1021) : static_cast<uint16_t>(crc << 1);
  }
  return crc;
}

static std::string recent_msg(LogBuffer& b, size_t idx) {
  json r = b.get(0, rosgraph_msgs::Log::WARN, 200);
  if (!r.is_array() || r.size() <= idx) return "<missing>";
  return r[idx]["msg"].get<std::string>();
}

static void add(LogBuffer& b, uint8_t level, const std::string& msg, uint32_t t) {
  rosgraph_msgs::Log log;
  log.level = level;
  log.header.stamp = ros::Time(t, 0);
  log.name = "/test";
  log.msg = msg;
  b.add(log);
}

int main() {
  // --- VESC protocol ---
  {
    VescPacketRequestValues req;
    Buffer expected = {2, 1, 4, 0x40, 0x84, 3};
    check(req.getFrame() == expected, "vesc_request_values_frame");
  }
  {
    std::vector<uint8_t> payload = {0 /*COMM_FW_VERSION*/, 5, 2};
    uint16_t crc = xmodem(payload);
    Buffer frame = {2, 3, 0, 5, 2, static_cast<uint8_t>(crc >> 8), static_cast<uint8_t>(crc & 0xff), 3};
    int needed = -1;
    std::string err;
    VescPacketConstPtr p = VescPacketFactory::createPacket(frame.begin(), frame.end(), &needed, &err);
    auto fw = std::dynamic_pointer_cast<VescPacketFWVersion const>(p);
    check(fw && p->getName() == "FWVersion" && fw->fwMajor() == 5 && fw->fwMinor() == 2, "vesc_fw_version_decode");
    frame[5] ^= 0xff;
    p = VescPacketFactory::createPacket(frame.begin(), frame.end(), &needed, &err);
    check(!p && !err.empty(), "vesc_bad_crc_rejected");
    Buffer partial(frame.begin(), frame.begin() + 4);
    needed = 0;
    p = VescPacketFactory::createPacket(partial.begin(), partial.end(), &needed, &err);
    check(!p && needed > 0, "vesc_partial_needs_more");
  }
  // --- LogBuffer (logs.recent) ---
  {
    LogBuffer b(1000);
    add(b, rosgraph_msgs::Log::INFO, "dropped info line", 1);
    add(b, rosgraph_msgs::Log::WARN, "connecting to ntrip://user:secret@caster:2101/MOUNT", 2);
    add(b, rosgraph_msgs::Log::ERROR, "config password=hunter2 ok", 3);
    add(b, rosgraph_msgs::Log::WARN, "Authorization: Bearer abc.def", 4);
    json r = b.get(0, rosgraph_msgs::Log::WARN, 200);
    check(r.size() == 3, "log_info_dropped");
    check(recent_msg(b, 0) == "connecting to ntrip://***@caster:2101/MOUNT", "log_url_login_redacted");
    check(recent_msg(b, 1) == "config password=*** ok", "log_password_redacted");
    check(recent_msg(b, 2).find("abc.def") == std::string::npos, "log_bearer_redacted");
    check(r[1]["level"] == "ERROR" && r[1]["node"] == "/test", "log_level_and_node");
    json errors = b.get(0, rosgraph_msgs::Log::ERROR, 200);
    check(errors.size() == 1, "log_min_level_filter");
    add(b, rosgraph_msgs::Log::WARN, std::string(5000, 'a'), 5);
    std::string cut = recent_msg(b, 3);
    check(cut == std::string(2000, 'a') + "...", "log_long_line_cut");
  }
  return failures == 0 ? 0 : 1;
}
