// Fuzzes mower_map_service's map.replace RPC (src/mower_map/src/mower_map_service.cpp): an MQTT client
// (the app) uploads a whole mowing map as JSON-RPC params; xbot_monitoring forwards them as an
// xbot_mqtt/RpcRequest to the node's RpcProvider. RpcProvider::handleRequest parses the params JSON,
// and the map.replace callback converts it with from_json into MapData (areas, outlines, docking
// stations), saves it (saveMapToFile, to map.json in the working directory) and runs buildMap(), which
// rasterises every area into a grid_map with PolygonIterator.
//
// The input is the "params" value of the app's JSON-RPC request. Like xbot_monitoring's
// rpc_request_callback (the only producer of RpcRequest.params), it is parsed with ordered_json and
// rejected on any json::exception, and the provider receives its dump(): handleRequest never sees
// text a real caller could not send (an overflowing number, say). The node's TU is compiled in with main renamed;
// handleRequest is private (it is a ROS subscription callback), so provider.h is declared with private
// members public, after every header it includes. Its reply goes to an unadvertised publisher too.
//
// No ROS master runs during fuzzing: the node's ros::Publishers are never advertised and publish()
// on them logs and returns, except that its ROS_ASSERT_MSG would trap first. ros/assert.h is
// included once with NDEBUG so ROS_ASSERT_* expand to nothing; NDEBUG is dropped again before
// anything else, so assert(), Eigen's eigen_assert and nlohmann's JSON_ASSERT stay active.
//
// State kept across inputs: map_data and the grid map are what map.replace replaces wholesale on every
// call; map.json is rewritten by each input and never read back (readMapFromFile runs only in main()).
#define NDEBUG
#include <ros/assert.h>
#undef NDEBUG
#include <cassert>

#include <ros/ros.h>
#include <xbot_mqtt/RpcError.h>
#include <xbot_mqtt/RpcRequest.h>
#include <xbot_mqtt/RpcResponse.h>
#include <xbot_mqtt/constants.h>
#include <nlohmann/json.hpp>
#define private public
#include "xbot_mqtt/provider.h"
#undef private

#define main mower_map_main
#include "mower_map_service.cpp"
#undef main
// RpcProvider's own TU joins this one (instead of linking provider.o), so its publish() instances are
// compiled under the same ROS_ASSERT setting as the node's
#include "provider.cpp"

#include <cstddef>
#include <cstdint>

extern "C" int LLVMFuzzerInitialize(int*, char***) {
  ros::Time::init();
  return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  boost::shared_ptr<xbot_mqtt::RpcRequest> req(new xbot_mqtt::RpcRequest);
  req->method = "map.replace";
  req->id = "1";
  nlohmann::ordered_json params;
  try {
    params = nlohmann::ordered_json::parse(data, data + size);
  } catch (const nlohmann::ordered_json::exception&) {
    return 0;  // xbot_monitoring answers ERROR_INVALID_JSON and forwards nothing
  }
  req->params = params.dump();
  rpc_provider.handleRequest(req);
  return 0;
}
