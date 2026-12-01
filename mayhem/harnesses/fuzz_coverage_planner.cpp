// Fuzzes the slic3r_coverage_planner node's PlanPath service (src/lib/slic3r_coverage_planner/src/
// coverage_planner.cpp): the mowing-area outline and obstacle holes, which come from the map the app
// uploads (map.replace), are turned into Slic3r ExPolygons, clipped, offset into perimeters
// (PerimeterGenerator) and filled (FillRectilinear / FillConcentric), then ordered into paths.
// The node's TU is compiled in with main renamed; planPath() is the service callback roscpp calls.
//
// Input layout:
//   byte 0      fill_type (bit 0), skip_area_outline (bit 1), skip_obstacle_outlines (bit 2),
//               skip_fill (bit 3)
//   byte 1      outline_count (low nibble, 0..15), outline_overlap_count (high nibble)
//   byte 2      angle in steps of 1/256 turn
//   rest        geometry_msgs/Polygon outline + geometry_msgs/Polygon[] holes in ROS 1 wire
//               format, the bytes the service request carries for them (little-endian uint32
//               lengths, float32 x/y/z points).
// distance / outer_offset are the operator's tool settings, not map data; they stay at the values
// mower_utils/planner_test.cpp uses (0.13 m, 0.05 m).
// visualize_plan stays false (the node reads it from a ROS param), so no marker is published.
#define main slic3r_coverage_planner_main
#include <exception>
#include "coverage_planner.cpp"
#undef main

#include <cmath>
#include <cstring>
#include <cstddef>
#include <cstdint>

extern "C" int LLVMFuzzerInitialize(int*, char***) {
  ros::Time::init();
  return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  if (size < 3) return -1;
  slic3r_coverage_planner::PlanPathRequest req;
  req.fill_type = (data[0] & 1) ? slic3r_coverage_planner::PlanPathRequest::FILL_CONCENTRIC
                                : slic3r_coverage_planner::PlanPathRequest::FILL_LINEAR;
  req.skip_area_outline = (data[0] >> 1) & 1;
  req.skip_obstacle_outlines = (data[0] >> 2) & 1;
  req.skip_fill = (data[0] >> 3) & 1;
  req.outline_count = data[1] & 0x0f;
  req.outline_overlap_count = data[1] >> 4;
  req.angle = data[2] * (2.0 * M_PI / 256.0);
  req.distance = 0.13;
  req.outer_offset = 0.05;
  // Read like ros::serialization does (uint32 length, then the elements), but check each length
  // against the bytes left first: roscpp's own vector deserializer resizes to the declared length
  // before reading, so a bogus length is an allocation failure inside roscpp, not planner code.
  const uint8_t* p = data + 3;
  const uint8_t* end = data + size;
  auto read_u32 = [&](uint32_t& v) {
    if (end - p < 4) return false;
    std::memcpy(&v, p, 4);
    p += 4;
    return true;
  };
  auto read_polygon = [&](geometry_msgs::Polygon& poly) {
    uint32_t n;
    if (!read_u32(n) || static_cast<size_t>(end - p) / 12 < n) return false;
    poly.points.resize(n);
    for (auto& pt : poly.points) {
      std::memcpy(&pt.x, p, 4);
      std::memcpy(&pt.y, p + 4, 4);
      std::memcpy(&pt.z, p + 8, 4);
      p += 12;
    }
    return true;
  };
  uint32_t holes;
  if (!read_polygon(req.outline) || !read_u32(holes) || static_cast<size_t>(end - p) / 4 < holes) return -1;
  req.holes.resize(holes);
  for (auto& h : req.holes) {
    if (!read_polygon(h)) return -1;
  }
  slic3r_coverage_planner::PlanPathResponse res;
  // roscpp's ServiceCallback::call catches std::exception thrown by a service
  // callback (logs it, replies failure); the node keeps running. Do the same.
  try {
    planPath(req, res);
  } catch (const std::exception&) {
  }
  return 0;
}
