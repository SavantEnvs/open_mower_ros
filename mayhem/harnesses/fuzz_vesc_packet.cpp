// Fuzzes the VESC serial protocol decoder (src/lib/xesc_ros/vesc_driver): the bytes a VESC motor
// controller sends over the serial line are framed and decoded by VescPacketFactory::createPacket
// (start byte, length, CRC16, end byte, packet-type dispatch to VescPacketValues/FWVersion).
// The loop mirrors VescInterface's rx thread (vesc_interface.cpp): scan for a start-of-frame byte,
// try createPacket, on success hand the packet to the same getters handle_packet() reads and skip
// its frame, else move on one byte.
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

#include "vesc_driver/vesc_packet.h"
#include "vesc_driver/vesc_packet_factory.h"

using namespace vesc_driver;

static void use_packet(const VescPacketConstPtr& packet) {
  volatile double sink = 0;
  if (packet->getName() == "Values") {
    auto values = std::dynamic_pointer_cast<VescPacketValues const>(packet);
    if (values) {
      sink += values->getInputVoltage() + values->getMosTemp() + values->getMotorTemp() +
              values->getMotorCurrent() + values->getInputCurrent() + values->getVelocityERPM() +
              values->getDuty() + values->getConsumedCharge() + values->getInputCharge() +
              values->getConsumedPower() + values->getInputPower() + values->getPosition() +
              values->getDisplacement() + values->getFaultCode();
    }
  } else if (packet->getName() == "FWVersion") {
    auto fw = std::dynamic_pointer_cast<VescPacketFWVersion const>(packet);
    if (fw) sink += fw->fwMajor() + fw->fwMinor();
  }
  (void)sink;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  Buffer buffer(data, data + size);
  Buffer::iterator iter(buffer.begin());
  while (iter != buffer.end()) {
    if (VescFrame::VESC_SOF_VAL_SMALL_FRAME == *iter || VescFrame::VESC_SOF_VAL_LARGE_FRAME == *iter) {
      int bytes_needed = 0;
      std::string error;
      VescPacketConstPtr packet = VescPacketFactory::createPacket(iter, buffer.end(), &bytes_needed, &error);
      if (packet) {
        use_packet(packet);
        iter = iter + packet->getFrame().size();
        continue;
      } else if (bytes_needed > 0) {
        break;
      }
    }
    iter++;
  }
  return 0;
}
