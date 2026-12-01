#!/usr/bin/env bash
# mayhem/build.sh — builds the open_mower_ros fuzz targets and the known-answer selftest.
#
# The targets need only the ROS 1 core message headers (Debian's libroscpp-dev /
# libros-rosgraph-msgs-dev, installed by mayhem/Dockerfile), boost, and nlohmann/json; the
# project code they fuzz (xesc_ros/vesc_driver, xbot_monitoring/LogBuffer.h) is compiled here
# from the checkout with $SANITIZER_FLAGS. Output: mayhem/build/ (gitignored by upstream's build/).
set -euo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH
: "${SANITIZER_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer}"
: "${DEBUG_FLAGS:=-g -gdwarf-3}"
: "${CC:=clang}" ; : "${CXX:=clang++}" ; : "${LIB_FUZZING_ENGINE:=-fsanitize=fuzzer}"
: "${MAYHEM_JOBS:=$(nproc)}"
: "${COVERAGE_FLAGS=}"
: "${SRC:=/mayhem}"
cd "$SRC"

OUT="$SRC/mayhem/build"
mkdir -p "$OUT/obj" "$OUT/test"

VESC="$SRC/src/lib/xesc_ros/vesc_driver"
# nlohmann/json 3.12.0 as upstream's FetchContent pins it, cached in the image (mayhem/Dockerfile)
JSON_INC=/opt/toolchains/deps/nlohmann_json-3.12.0/include
INCS=(-I"$JSON_INC" -I"$VESC/include" -I"$SRC/src/lib/xbot_monitoring/src")
ROSLIBS=(-lrostime -lcpp_common)
# Debian's rosgraph_msgs declares Log::level as int8 (ROS "byte"); upstream builds LogBuffer.h with gcc,
# which only warns about the narrowing into its uint8_t Entry field, clang errors by default.
CXXSTD=(-std=c++17 -Wno-c++11-narrowing)

# 0) C++ headers for the project's own ROS messages (xbot_msgs, xbot_mqtt), generated with gencpp
#    the way catkin's generate_messages() does, from the .msg/.srv files in the checkout.
GEN="$OUT/gen"
gen_pkg() {  # <package> <package dir>
  local pkg="$1" dir="$2" f
  mkdir -p "$GEN/$pkg"
  for f in "$dir"/msg/*.msg "$dir"/srv/*.srv; do
    [ -e "$f" ] || continue
    python3 /usr/lib/gencpp/gen_cpp.py "$f" -p "$pkg" -o "$GEN/$pkg" -e /usr/share/gencpp \
      -I "$pkg:$dir/msg" -I std_msgs:/usr/share/std_msgs/msg -I geometry_msgs:/usr/share/geometry_msgs/msg \
      -I nav_msgs:/usr/share/nav_msgs/msg
  done
}
gen_pkg xbot_msgs "$SRC/src/lib/xbot_msgs"
gen_pkg xbot_mqtt "$SRC/src/lib/xbot_mqtt"
gen_pkg slic3r_coverage_planner "$SRC/src/lib/slic3r_coverage_planner"
MON_INCS=(-I"$JSON_INC" -I"$GEN" -I"$SRC/src/lib/xbot_mqtt/include" -I"$SRC/src/lib/xbot_monitoring/src")
MON_LIBS=(-lroscpp -lrosconsole -lroscpp_serialization -lxmlrpcpp -lrostime -lcpp_common
          -lpaho-mqttpp3 -lpaho-mqtt3as -lboost_regex -lpthread)

# 1) project code + harnesses, sanitized
FUZZ_FLAGS=($SANITIZER_FLAGS $DEBUG_FLAGS -O1)
for f in vesc_packet vesc_packet_factory; do
  $CXX "${CXXSTD[@]}" "${FUZZ_FLAGS[@]}" -fsanitize=fuzzer-no-link "${INCS[@]}" -c "$VESC/src/$f.cpp" -o "$OUT/obj/$f.o"
done
$CXX "${CXXSTD[@]}" "${FUZZ_FLAGS[@]}" -c "$SRC/mayhem/lsan_off.cc" -o "$OUT/obj/lsan_off.o"
$CC $SANITIZER_FLAGS $DEBUG_FLAGS -c "$STANDALONE_FUZZ_MAIN" -o "$OUT/obj/standalone_main.o"

for h in fuzz_vesc_packet fuzz_log_buffer; do
  $CXX "${CXXSTD[@]}" "${FUZZ_FLAGS[@]}" -fsanitize=fuzzer-no-link "${INCS[@]}" \
    -c "$SRC/mayhem/harnesses/$h.cpp" -o "$OUT/obj/$h.o"
  extra=()
  [ "$h" = fuzz_vesc_packet ] && extra=("$OUT/obj/vesc_packet.o" "$OUT/obj/vesc_packet_factory.o")
  $CXX "${FUZZ_FLAGS[@]}" $LIB_FUZZING_ENGINE "$OUT/obj/$h.o" "${extra[@]}" "$OUT/obj/lsan_off.o" \
    "${ROSLIBS[@]}" -o "$OUT/$h"
  $CXX "${FUZZ_FLAGS[@]}" "$OUT/obj/standalone_main.o" "$OUT/obj/$h.o" "${extra[@]}" "$OUT/obj/lsan_off.o" \
    "${ROSLIBS[@]}" -o "$OUT/$h-standalone"
done

# xbot_monitoring's MQTT callback, one target per topic (harness comment explains the TU include)
$CXX "${CXXSTD[@]}" "${FUZZ_FLAGS[@]}" -fsanitize=fuzzer-no-link "${MON_INCS[@]}" \
  -c "$SRC/src/lib/xbot_mqtt/src/provider.cpp" -o "$OUT/obj/xbot_mqtt_provider.o"
for t in rpc_request:rpc/request teleop:teleop; do
  h="fuzz_xbot_${t%%:*}"
  $CXX "${CXXSTD[@]}" "${FUZZ_FLAGS[@]}" -fsanitize=fuzzer-no-link "${MON_INCS[@]}" -DFUZZ_TOPIC="\"${t#*:}\"" \
    -c "$SRC/mayhem/harnesses/fuzz_xbot_mqtt.cpp" -o "$OUT/obj/$h.o"
  $CXX "${FUZZ_FLAGS[@]}" $LIB_FUZZING_ENGINE "$OUT/obj/$h.o" "$OUT/obj/xbot_mqtt_provider.o" "$OUT/obj/lsan_off.o" \
    "${MON_LIBS[@]}" -o "$OUT/$h"
  $CXX "${FUZZ_FLAGS[@]}" "$OUT/obj/standalone_main.o" "$OUT/obj/$h.o" "$OUT/obj/xbot_mqtt_provider.o" \
    "$OUT/obj/lsan_off.o" "${MON_LIBS[@]}" -o "$OUT/$h-standalone"
done

# slic3r_coverage_planner's PlanPath service (Slic3r itself is the uninstrumented dependency)
SLIC3R=/opt/toolchains/deps/slic3r-026c1380
PLAN_INCS=(-I"$GEN" -I"$SRC/src/lib/slic3r_coverage_planner/src" -I"$SLIC3R/src/xs/src/libslic3r" -I"$SLIC3R/src/xs/src")
PLAN_LIBS=("$SLIC3R/lib/liblibslic3r.a" "$SLIC3R/lib/libclipper.a" "$SLIC3R/lib/libpolypartition.a"
           "$SLIC3R/lib/libpoly2tri.a" "$SLIC3R/lib/libBSpline.a" "$SLIC3R/lib/libadmesh.a"
           -lroscpp -lrosconsole -lroscpp_serialization -lxmlrpcpp -lrostime -lcpp_common
           -lboost_system -lboost_thread -lboost_filesystem -lpthread)
h=fuzz_coverage_planner
$CXX "${CXXSTD[@]}" "${FUZZ_FLAGS[@]}" -fsanitize=fuzzer-no-link "${PLAN_INCS[@]}" \
  -c "$SRC/mayhem/harnesses/$h.cpp" -o "$OUT/obj/$h.o"
$CXX "${CXXSTD[@]}" "${FUZZ_FLAGS[@]}" -fsanitize=fuzzer-no-link "${PLAN_INCS[@]}" \
  -c "$SRC/src/lib/slic3r_coverage_planner/src/OutlinePoly.cpp" -o "$OUT/obj/OutlinePoly.o"
$CXX "${FUZZ_FLAGS[@]}" $LIB_FUZZING_ENGINE "$OUT/obj/$h.o" "$OUT/obj/OutlinePoly.o" "$OUT/obj/lsan_off.o" \
  "${PLAN_LIBS[@]}" -o "$OUT/$h"
$CXX "${FUZZ_FLAGS[@]}" "$OUT/obj/standalone_main.o" "$OUT/obj/$h.o" "$OUT/obj/OutlinePoly.o" "$OUT/obj/lsan_off.o" \
  "${PLAN_LIBS[@]}" -o "$OUT/$h-standalone"

# xesc_2040 motor controller's serial receiver (COBS frames + CRC); the serial port is mocked in the
# harness against wjwwood/serial's header (the ROS "serial" package the driver links), cached in the image
X2040="$SRC/src/lib/xesc_ros/xesc_2040_driver"
X2040_INCS=(-I/opt/toolchains/deps/serial-1.2.1/src/include -I"$X2040/include" -I"$X2040/src")
h=fuzz_xesc2040_serial
$CXX "${CXXSTD[@]}" "${FUZZ_FLAGS[@]}" -fsanitize=fuzzer-no-link "${X2040_INCS[@]}" \
  -c "$SRC/mayhem/harnesses/$h.cpp" -o "$OUT/obj/$h.o"
$CXX "${FUZZ_FLAGS[@]}" $LIB_FUZZING_ENGINE "$OUT/obj/$h.o" "$OUT/obj/lsan_off.o" -lpthread -o "$OUT/$h"
$CXX "${FUZZ_FLAGS[@]}" "$OUT/obj/standalone_main.o" "$OUT/obj/$h.o" "$OUT/obj/lsan_off.o" -lpthread -o "$OUT/$h-standalone"

# mower_map_service's map.replace RPC (map JSON -> MapData -> grid_map); grid_map is the uninstrumented dep
gen_pkg mower_map "$SRC/src/mower_map"
GM=/opt/toolchains/deps/grid_map-1.6.4
MAP_INCS=(-I"$JSON_INC" -I"$GEN" -I"$SRC/src/lib/xbot_mqtt/include" -I"$SRC/src/lib/xbot_mqtt/src" -I"$SRC/src/mower_map/src"
          -I"$GM/include" -I"$GM/src/grid_map_core/include" -I"$GM/src/grid_map_ros/include" -I"$GM/src/grid_map_cv/include"
          -I/usr/include/eigen3 -I/usr/include/opencv4 -I/usr/include/pluginlib -I/usr/include/class_loader
          -I/usr/include/rcpputils -I/usr/include/rcutils -I/usr/include/ament_index_cpp
          -DEIGEN_FUNCTORS_PLUGIN='"grid_map_core/eigen_plugins/FunctorsPlugin.hpp"'
          -DEIGEN_DENSEBASE_PLUGIN='"grid_map_core/eigen_plugins/DenseBasePlugin.hpp"')
MAP_LIBS=("$GM/lib/libgrid_map.a" -lcv_bridge -lopencv_core -lopencv_imgproc -lrosbag -lrosbag_storage
          -lroscpp -lrosconsole -lroscpp_serialization -lxmlrpcpp -lrostime -lcpp_common -lconsole_bridge
          -lboost_system -lpthread)
h=fuzz_map_replace
$CXX "${CXXSTD[@]}" "${FUZZ_FLAGS[@]}" -fsanitize=fuzzer-no-link "${MAP_INCS[@]}" \
  -c "$SRC/mayhem/harnesses/$h.cpp" -o "$OUT/obj/$h.o"
$CXX "${FUZZ_FLAGS[@]}" $LIB_FUZZING_ENGINE "$OUT/obj/$h.o" "$OUT/obj/lsan_off.o" "${MAP_LIBS[@]}" -o "$OUT/$h"
$CXX "${FUZZ_FLAGS[@]}" "$OUT/obj/standalone_main.o" "$OUT/obj/$h.o" "$OUT/obj/lsan_off.o" "${MAP_LIBS[@]}" -o "$OUT/$h-standalone"

# 2) known-answer selftest, project's normal flags (no sanitizers)
$CXX "${CXXSTD[@]}" -O2 $COVERAGE_FLAGS "${INCS[@]}" \
  "$SRC/mayhem/selftest/open_mower_selftest.cpp" "$VESC/src/vesc_packet.cpp" "$VESC/src/vesc_packet_factory.cpp" \
  "${ROSLIBS[@]}" $COVERAGE_FLAGS -o "$OUT/test/open_mower_selftest"
echo "build.sh: done"
