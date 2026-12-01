// Fuzzes xbot_monitoring's MQTT entry point (src/lib/xbot_monitoring/src/xbot_monitoring.cpp):
// every message an MQTT client (the app, or anyone on the broker) publishes to the robot arrives in
// MqttCallback::message_arrived. The node's TU is compiled into this harness with main renamed
// (build.sh: -Dmain=xbot_monitoring_main) and the message is handed to the node's own callback object.
//
// Build-time choice (build.sh -DFUZZ_TOPIC=...): which MQTT topic the payload arrives on.
//   "rpc/request": JSON-RPC requests -> rpc_request_callback (nesting guard, nlohmann parse,
//                  JSON-RPC validation, registered-method lookup, error answers)
//   "teleop":      BSON teleop documents -> json::from_bson, vx/vz extraction
//
// No ROS master runs during fuzzing. The node's ros::Publishers are therefore never advertised;
// roscpp's publish() on such a Publisher logs and returns, except that its ROS_ASSERT_MSG would trap
// first. ros/assert.h is included once with NDEBUG so ROS_ASSERT_* expand to nothing; NDEBUG is then
// dropped again before anything else, so assert() (and nlohmann's JSON_ASSERT) stay active.
// MQTT answers go to an unconnected paho client, whose publish() throws mqtt::exception, which
// try_publish catches - as it does when the broker is down.
#define NDEBUG
#include <ros/assert.h>
#undef NDEBUG
#include <cassert>

#define main xbot_monitoring_main
#include "xbot_monitoring.cpp"
#undef main

#include <cstddef>
#include <cstdint>

#ifndef FUZZ_TOPIC
#error "FUZZ_TOPIC must be set"
#endif

extern "C" int LLVMFuzzerInitialize(int*, char***) {
  ros::Time::init();
  client_ = std::make_shared<mqtt::async_client>("tcp://127.0.0.1:1", "fuzz");
  // What the providers register at startup through the register_methods service: the node's own
  // RPC methods (rpc_provider) plus some another node provides, so lookups can succeed.
  xbot_mqtt::RegisterMethodsSrvRequest req;
  xbot_mqtt::RegisterMethodsSrvResponse res;
  req.node_id = "xbot_monitoring";
  req.methods = {"rpc.ping", "rpc.methods", "events.history", "events.history.list", "events.history.delete",
                 "logs.recent", "position.history", "position.history.list", "position.history.delete"};
  register_methods(req, res);
  req.node_id = "mower_logic";
  req.methods = {"mower_logic.start", "map.replace", "mowing.plan"};
  register_methods(req, res);
  return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  // topic prefix is "" as long as setMqttClient was not called, like the node's app client by default
  auto msg = mqtt::make_message(FUZZ_TOPIC, reinterpret_cast<const void*>(data), size);
  mqtt_callback.message_arrived(msg);
  return 0;
}
