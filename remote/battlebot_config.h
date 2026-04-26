#pragma once

#include <Arduino.h>

// Global behavior toggles.
namespace GlobalConfig {
// Enable/disable serial debug prints on both boards.
constexpr bool DEBUG_SERIAL = true;
// Serial monitor baud rate.
constexpr uint32_t SERIAL_BAUD = 115200;
// Wi-Fi channel for ESP-NOW. Both boards must use the same channel.
constexpr uint8_t ESPNOW_CHANNEL = 1;
}

// Receiver ESP32 station MAC address. Update this to your receiver board MAC.
constexpr uint8_t RECEIVER_MAC[6] = {0x24, 0x6F, 0x28, 0x00, 0x00, 0x00};

// Remote controller pin map.
namespace RemotePins {
// Analog joystick X axis input pin.
constexpr int JOYSTICK_X_PIN = 34;
// Analog joystick Y axis input pin.
constexpr int JOYSTICK_Y_PIN = 35;
// Active-low weapon button input (use INPUT_PULLUP wiring).
constexpr int WEAPON_BUTTON_PIN = 32;
// Active-low arm switch pin. Set to -1 to keep system always armed.
constexpr int ARM_SWITCH_PIN = -1;
// Remote status LED output pin.
constexpr int STATUS_LED_PIN = 2;
}

// Receiver ESC and status LED pin map.
namespace ReceiverPins {
// Left ESC signal pin.
constexpr int LEFT_ESC_PIN = 25;
// Right ESC signal pin.
constexpr int RIGHT_ESC_PIN = 27;
// Weapon relay pin.
constexpr int WEAPON_RELAY_PIN = 26;
// Receiver status LED output pin.
constexpr int STATUS_LED_PIN = 2;
}

namespace RelayConfig {
constexpr bool ACTIVE_HIGH = true;
}

// Flip these if a motor spins opposite of expected direction.
namespace MotorConfig {
constexpr bool INVERT_LEFT_DIRECTION = false;
constexpr bool INVERT_RIGHT_DIRECTION = false;
}

// User tuning section: edit these values first.
namespace UserTuning {
constexpr int THROTTLE_DEADZONE = 80;
constexpr int STEERING_DEADZONE = 80;
constexpr uint32_t TX_INTERVAL_MS = 10;
constexpr uint32_t FAILSAFE_TIMEOUT_MS = 50;
constexpr uint32_t RAMP_FULL_SWEEP_TIME_MS = 1000;
}

// Input scaling, timing, and command range settings.
namespace ControlConfig {
// ADC range for ESP32 12-bit analog reads.
constexpr int ADC_MIN = 0;
constexpr int ADC_MID = 2048;
constexpr int ADC_MAX = 4095;
// Joystick center deadzone for throttle axis.
constexpr int THROTTLE_DEADZONE = UserTuning::THROTTLE_DEADZONE;
// Joystick center deadzone for steering axis.
constexpr int STEERING_DEADZONE = UserTuning::STEERING_DEADZONE;

// Remote transmit period in milliseconds.
constexpr uint32_t TX_INTERVAL_MS = UserTuning::TX_INTERVAL_MS;
// Receiver motor cutoff timeout in milliseconds.
constexpr uint32_t FAILSAFE_TIMEOUT_MS = UserTuning::FAILSAFE_TIMEOUT_MS;

// Normalized control command range.
constexpr int COMMAND_MIN = -1000;
constexpr int COMMAND_MAX = 1000;
}

// ESC signal settings.
namespace EscConfig {
// Standard ESC update frequency.
constexpr int REFRESH_HZ = 50;
// Pulse width for full reverse.
constexpr int REVERSE_US = 1000;
// Pulse width for neutral.
constexpr int NEUTRAL_US = 1500;
// Pulse width for full forward.
constexpr int FORWARD_US = 2000;
// Deadband around neutral command to stop small twitching.
constexpr int COMMAND_DEADBAND = 40;
// Hold neutral this long when changing direction.
constexpr uint32_t REVERSE_NEUTRAL_MS = 120;
// Neutral hold at boot so ESCs arm cleanly.
constexpr uint32_t ARM_DELAY_MS = 1500;
// Time to sweep full ESC range (1000us to 2000us).
constexpr uint32_t FULL_SWEEP_TIME_MS = UserTuning::RAMP_FULL_SWEEP_TIME_MS;
// Minimum time between ramp updates.
constexpr uint32_t RAMP_STEP_WINDOW_MS = 17;
}

// ESP-NOW control packet shared by remote and receiver.
#pragma pack(push, 1)
struct ControlPacket {
  // Packet sequence counter from remote.
  uint32_t sequence;
  // Forward/reverse command in COMMAND_MIN..COMMAND_MAX.
  int16_t throttle;
  // Left/right command in COMMAND_MIN..COMMAND_MAX.
  int16_t steering;
  // Bit flags for remote buttons.
  uint16_t flags;
  // 1 when armed, 0 when disarmed.
  uint8_t armed;
};
#pragma pack(pop)

namespace PacketFlags {
// Event flag: toggle weapon relay once.
constexpr uint16_t WEAPON_TOGGLE = 1 << 0;
}
