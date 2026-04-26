#pragma once

#include <Arduino.h>

namespace GlobalConfig {
constexpr bool DEBUG_SERIAL = true;
constexpr uint32_t SERIAL_BAUD = 115200;
}

namespace WebConfig {
constexpr char AP_SSID[] = "bottta";
constexpr char AP_PASSWORD[] = "admin123";
constexpr char PANEL_USER[] = "admin";
constexpr char PANEL_PASSWORD[] = "admin123";
constexpr uint16_t HTTP_PORT = 80;
}

namespace ReceiverPins {
constexpr int LEFT_ESC_PIN = 25;
constexpr int RIGHT_ESC_PIN = 27;
constexpr int WEAPON_RELAY_PIN = 26;
constexpr int STATUS_LED_PIN = 2;
}

namespace RelayConfig {
constexpr bool ACTIVE_HIGH = true;
}

namespace MotorConfig {
constexpr bool INVERT_LEFT_DIRECTION = false;
constexpr bool INVERT_RIGHT_DIRECTION = false;
}

namespace UserTuning {
constexpr int THROTTLE_DEADZONE = 80;
constexpr int STEERING_DEADZONE = 80;
constexpr uint32_t TX_INTERVAL_MS = 10;
constexpr uint32_t FAILSAFE_TIMEOUT_MS = 300;
constexpr uint32_t RAMP_FULL_SWEEP_TIME_MS = 1000;
}

namespace ControlConfig {
constexpr uint32_t FAILSAFE_TIMEOUT_MS = UserTuning::FAILSAFE_TIMEOUT_MS;
constexpr int COMMAND_MIN = -1000;
constexpr int COMMAND_MAX = 1000;
}

namespace EscConfig {
constexpr int REFRESH_HZ = 50;
constexpr int REVERSE_US = 1000;
constexpr int NEUTRAL_US = 1500;
constexpr int FORWARD_US = 2000;
constexpr int COMMAND_DEADBAND = 40;
constexpr uint32_t REVERSE_NEUTRAL_MS = 120;
constexpr uint32_t ARM_DELAY_MS = 1500;
constexpr uint32_t FULL_SWEEP_TIME_MS = UserTuning::RAMP_FULL_SWEEP_TIME_MS;
// Minimum time between ramp updates.
constexpr uint32_t RAMP_STEP_WINDOW_MS = 17;
}
