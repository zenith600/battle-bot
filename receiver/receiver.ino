#include <WiFi.h>
#include <esp_now.h>
#include <ESP32Servo.h>
#if __has_include(<esp_arduino_version.h>)
#include <esp_arduino_version.h>
#endif

#include "battlebot_config.h"

ControlPacket gLatestPacket = {};
uint32_t gLastRxMs = 0;
bool gHasPacket = false;
uint32_t gRxPacketCount = 0;
uint32_t gRxInvalidPacketCount = 0;

Servo gLeftEsc;
Servo gRightEsc;
bool gWeaponRelayOn = false;
uint32_t gLastWeaponToggleSeq = 0;

int gLeftMotionSign = 0;
int gRightMotionSign = 0;
uint32_t gLeftNeutralSinceMs = 0;
uint32_t gRightNeutralSinceMs = 0;
int gLeftCurrentPulseUs = EscConfig::NEUTRAL_US;
int gRightCurrentPulseUs = EscConfig::NEUTRAL_US;
uint32_t gLeftLastPulseUpdateMs = 0;
uint32_t gRightLastPulseUpdateMs = 0;

void printMac(const uint8_t *mac) {
  for (int i = 0; i < 6; ++i) {
    if (i > 0) {
      Serial.print(":");
    }
    if (mac[i] < 0x10) {
      Serial.print("0");
    }
    Serial.print(mac[i], HEX);
  }
}

portMUX_TYPE gPacketMux = portMUX_INITIALIZER_UNLOCKED;

int clampPulseUs(int pulseUs) {
  if (pulseUs < EscConfig::REVERSE_US) {
    return EscConfig::REVERSE_US;
  }
  if (pulseUs > EscConfig::FORWARD_US) {
    return EscConfig::FORWARD_US;
  }
  return pulseUs;
}

int signFromCommand(int command) {
  if (command > EscConfig::COMMAND_DEADBAND) {
    return 1;
  }
  if (command < -EscConfig::COMMAND_DEADBAND) {
    return -1;
  }
  return 0;
}

int applyReverseNeutralHold(int command, int &motionSign, uint32_t &neutralSinceMs, uint32_t nowMs) {
  int requestedSign = signFromCommand(command);

  if (requestedSign == 0) {
    motionSign = 0;
    neutralSinceMs = nowMs;
    return 0;
  }

  if (motionSign != 0 && requestedSign != motionSign) {
    motionSign = 0;
    neutralSinceMs = nowMs;
    return 0;
  }

  if (motionSign == 0) {
    if (nowMs - neutralSinceMs < EscConfig::REVERSE_NEUTRAL_MS) {
      return 0;
    }
    motionSign = requestedSign;
  }

  return command;
}

int commandToPulseUs(int command, bool invertDirection) {
  command = constrain(command, ControlConfig::COMMAND_MIN, ControlConfig::COMMAND_MAX);

  if (invertDirection) {
    command = -command;
  }

  int pulseUs = map(command,
                    ControlConfig::COMMAND_MIN,
                    ControlConfig::COMMAND_MAX,
                    EscConfig::REVERSE_US,
                    EscConfig::FORWARD_US);
  return clampPulseUs(pulseUs);
}

int rampPulseTowardsTarget(int currentPulseUs, int targetPulseUs, uint32_t elapsedMs) {
  if (elapsedMs == 0 || currentPulseUs == targetPulseUs) {
    return currentPulseUs;
  }

  const int fullRangeUs = EscConfig::FORWARD_US - EscConfig::REVERSE_US;
  uint32_t step = (uint32_t)((fullRangeUs * (uint64_t)elapsedMs) / EscConfig::FULL_SWEEP_TIME_MS);
  if (step == 0) {
    step = 1;
  }

  if (targetPulseUs > currentPulseUs) {
    int nextPulse = currentPulseUs + (int)step;
    return (nextPulse > targetPulseUs) ? targetPulseUs : nextPulse;
  }

  int nextPulse = currentPulseUs - (int)step;
  return (nextPulse < targetPulseUs) ? targetPulseUs : nextPulse;
}

void writeEsc(Servo &esc,
              int command,
              bool invertDirection,
              int &motionSign,
              uint32_t &neutralSinceMs,
              int &currentPulseUs,
              uint32_t &lastPulseUpdateMs,
              uint32_t nowMs) {
  int safeCommand = applyReverseNeutralHold(command, motionSign, neutralSinceMs, nowMs);
  int targetPulseUs = commandToPulseUs(safeCommand, invertDirection);

  if (lastPulseUpdateMs == 0) {
    lastPulseUpdateMs = nowMs;
  }

  uint32_t elapsedMs = nowMs - lastPulseUpdateMs;
  if (elapsedMs < EscConfig::RAMP_STEP_WINDOW_MS) {
    esc.writeMicroseconds(currentPulseUs);
    return;
  }

  currentPulseUs = rampPulseTowardsTarget(currentPulseUs, targetPulseUs, elapsedMs);
  esc.writeMicroseconds(currentPulseUs);
  lastPulseUpdateMs = nowMs;
}

void stopMotors() {
  gLeftCurrentPulseUs = EscConfig::NEUTRAL_US;
  gRightCurrentPulseUs = EscConfig::NEUTRAL_US;
  gLeftEsc.writeMicroseconds(gLeftCurrentPulseUs);
  gRightEsc.writeMicroseconds(gRightCurrentPulseUs);
  gLeftMotionSign = 0;
  gRightMotionSign = 0;
  uint32_t nowMs = millis();
  gLeftNeutralSinceMs = nowMs;
  gRightNeutralSinceMs = nowMs;
  gLeftLastPulseUpdateMs = nowMs;
  gRightLastPulseUpdateMs = nowMs;
}

void setWeaponRelay(bool enabled) {
  gWeaponRelayOn = enabled;
  const bool relayLevel = RelayConfig::ACTIVE_HIGH ? enabled : !enabled;
  digitalWrite(ReceiverPins::WEAPON_RELAY_PIN, relayLevel ? HIGH : LOW);
}

void handleReceivedPacket(const uint8_t *incomingData, int len) {

  if (len != (int)sizeof(ControlPacket)) {
    gRxInvalidPacketCount++;
    return;
  }

  portENTER_CRITICAL(&gPacketMux);
  memcpy((void *)&gLatestPacket, incomingData, sizeof(ControlPacket));
  gLastRxMs = millis();
  gHasPacket = true;
  gRxPacketCount++;
  portEXIT_CRITICAL(&gPacketMux);
}

#if defined(ESP_ARDUINO_VERSION_MAJOR) && (ESP_ARDUINO_VERSION_MAJOR >= 3)
void onDataRecv(const esp_now_recv_info_t *recvInfo, const uint8_t *incomingData, int len) {
  (void)recvInfo;
  handleReceivedPacket(incomingData, len);
}
#else
void onDataRecv(const uint8_t *mac, const uint8_t *incomingData, int len) {
  (void)mac;
  handleReceivedPacket(incomingData, len);
}
#endif

void setupEspNow() {
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  WiFi.setTxPower(WIFI_POWER_19_5dBm);

  if (esp_now_init() != ESP_OK) {
    if (GlobalConfig::DEBUG_SERIAL) {
      Serial.println("ESP-NOW init failed");
    }
    while (true) {
      digitalWrite(ReceiverPins::STATUS_LED_PIN, HIGH);
      delay(100);
      digitalWrite(ReceiverPins::STATUS_LED_PIN, LOW);
      delay(100);
    }
  }

  esp_now_register_recv_cb(onDataRecv);
}

void setupMotorOutputs() {
  gLeftEsc.setPeriodHertz(EscConfig::REFRESH_HZ);
  gRightEsc.setPeriodHertz(EscConfig::REFRESH_HZ);
  gLeftEsc.attach(ReceiverPins::LEFT_ESC_PIN, EscConfig::REVERSE_US, EscConfig::FORWARD_US);
  gRightEsc.attach(ReceiverPins::RIGHT_ESC_PIN, EscConfig::REVERSE_US, EscConfig::FORWARD_US);

  stopMotors();
  gLeftNeutralSinceMs = millis();
  gRightNeutralSinceMs = millis();
  delay(EscConfig::ARM_DELAY_MS);
}

void setup() {
  if (GlobalConfig::DEBUG_SERIAL) {
    Serial.begin(GlobalConfig::SERIAL_BAUD);
    delay(150);
    Serial.println();
    Serial.println("[RECEIVER] Boot");
  }

  pinMode(ReceiverPins::STATUS_LED_PIN, OUTPUT);
  pinMode(ReceiverPins::WEAPON_RELAY_PIN, OUTPUT);
  setWeaponRelay(false);

  setupMotorOutputs();
  setupEspNow();

  if (GlobalConfig::DEBUG_SERIAL) {
    Serial.println("[RECEIVER] Ready");
    uint8_t localMac[6] = {0};
    WiFi.macAddress(localMac);
    Serial.print("[RECEIVER] Local MAC=");
    printMac(localMac);
    Serial.println();
    Serial.print("[RECEIVER] Channel=");
    Serial.println(GlobalConfig::ESPNOW_CHANNEL);
    Serial.print("[RECEIVER] Failsafe ms=");
    Serial.println(ControlConfig::FAILSAFE_TIMEOUT_MS);
    Serial.print("[RECEIVER] ESC neutral us=");
    Serial.println(EscConfig::NEUTRAL_US);
    Serial.print("[RECEIVER] Reverse hold ms=");
    Serial.println(EscConfig::REVERSE_NEUTRAL_MS);
  }
}

void loop() {
  ControlPacket packet = {};
  uint32_t lastRx = 0;
  bool hasPacket = false;

  portENTER_CRITICAL(&gPacketMux);
  packet = gLatestPacket;
  lastRx = gLastRxMs;
  hasPacket = gHasPacket;
  portEXIT_CRITICAL(&gPacketMux);

  const uint32_t now = millis();
  const bool timedOut = !hasPacket || (now - lastRx > ControlConfig::FAILSAFE_TIMEOUT_MS);

  if (GlobalConfig::DEBUG_SERIAL) {
    static bool prevTimedOut = false;
    static bool prevArmed = false;

    if (timedOut != prevTimedOut) {
      prevTimedOut = timedOut;
      Serial.print("[RECEIVER] Failsafe: ");
      Serial.println(timedOut ? "ACTIVE" : "CLEAR");
    }

    bool armed = (packet.armed != 0);
    if (armed != prevArmed) {
      prevArmed = armed;
      Serial.print("[RECEIVER] Arm state: ");
      Serial.println(armed ? "ARMED" : "DISARMED");
    }
  }

  if (timedOut || packet.armed == 0) {
    stopMotors();
    digitalWrite(ReceiverPins::STATUS_LED_PIN, LOW);
    return;
  }

  if ((packet.flags & PacketFlags::WEAPON_TOGGLE) && (packet.sequence != gLastWeaponToggleSeq)) {
    gLastWeaponToggleSeq = packet.sequence;
    setWeaponRelay(!gWeaponRelayOn);
    if (GlobalConfig::DEBUG_SERIAL) {
      Serial.print("[RECEIVER] Weapon relay: ");
      Serial.println(gWeaponRelayOn ? "ON" : "OFF");
    }
  }

  int leftCommand = packet.throttle + packet.steering;
  int rightCommand = packet.throttle - packet.steering;

  leftCommand = constrain(leftCommand, ControlConfig::COMMAND_MIN, ControlConfig::COMMAND_MAX);
  rightCommand = constrain(rightCommand, ControlConfig::COMMAND_MIN, ControlConfig::COMMAND_MAX);

  writeEsc(gLeftEsc,
           leftCommand,
           MotorConfig::INVERT_LEFT_DIRECTION,
           gLeftMotionSign,
           gLeftNeutralSinceMs,
           gLeftCurrentPulseUs,
           gLeftLastPulseUpdateMs,
           now);

  writeEsc(gRightEsc,
           rightCommand,
           MotorConfig::INVERT_RIGHT_DIRECTION,
           gRightMotionSign,
           gRightNeutralSinceMs,
           gRightCurrentPulseUs,
           gRightLastPulseUpdateMs,
           now);

  digitalWrite(ReceiverPins::STATUS_LED_PIN, HIGH);

  if (GlobalConfig::DEBUG_SERIAL) {
    static uint32_t lastPrint = 0;
    if (now - lastPrint >= 250) {
      lastPrint = now;
      Serial.print("[RECEIVER] RX seq=");
      Serial.print(packet.sequence);
      Serial.print(" throttle=");
      Serial.print(packet.throttle);
      Serial.print(" steering=");
      Serial.print(packet.steering);
      Serial.print(" flags=");
      Serial.print(packet.flags);
      Serial.print(" relay=");
      Serial.print(gWeaponRelayOn ? 1 : 0);
      Serial.print(" armed=");
      Serial.print(packet.armed);
      Serial.print(" ageMs=");
      Serial.print(now - lastRx);
      Serial.print(" pktCnt=");
      Serial.print(gRxPacketCount);
      Serial.print(" badPkt=");
      Serial.println(gRxInvalidPacketCount);
    }
  }
}
