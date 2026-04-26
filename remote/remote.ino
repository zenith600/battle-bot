#include <WiFi.h>
#include <esp_now.h>

#include "battlebot_config.h"

uint32_t gSequence = 0;
uint32_t gLastTxMs = 0;
volatile bool gLastSendOk = true;
volatile uint32_t gSendOkCount = 0;
volatile uint32_t gSendFailCount = 0;
bool gHasLastSentControls = false;
int16_t gLastSentThrottle = 0;
int16_t gLastSentSteering = 0;
uint16_t gLastSentFlags = 0;
uint8_t gLastSentArmed = 0;
bool gPrevWeaponPressed = false;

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

int clampCommand(int value) {
  if (value < ControlConfig::COMMAND_MIN) {
    return ControlConfig::COMMAND_MIN;
  }
  if (value > ControlConfig::COMMAND_MAX) {
    return ControlConfig::COMMAND_MAX;
  }
  return value;
}

int adcToCommand(int raw, int deadzone) {
  int delta = raw - ControlConfig::ADC_MID;

  if (abs(delta) <= deadzone) {
    return 0;
  }

  if (delta > 0) {
    long mapped = map(delta,
                      deadzone,
                      ControlConfig::ADC_MAX - ControlConfig::ADC_MID,
                      0,
                      ControlConfig::COMMAND_MAX);
    return clampCommand((int)mapped);
  }

  long mapped = map(-delta,
                    deadzone,
                    ControlConfig::ADC_MID - ControlConfig::ADC_MIN,
                    0,
                    -ControlConfig::COMMAND_MIN);
  return clampCommand((int)-mapped);
}

void onDataSent(const uint8_t *mac_addr, esp_now_send_status_t status) {
  (void)mac_addr;
  gLastSendOk = (status == ESP_NOW_SEND_SUCCESS);
  if (gLastSendOk) {
    gSendOkCount++;
  } else {
    gSendFailCount++;
  }
}

void setupEspNow() {
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  WiFi.setTxPower(WIFI_POWER_19_5dBm);

  if (esp_now_init() != ESP_OK) {
    if (GlobalConfig::DEBUG_SERIAL) {
      Serial.println("ESP-NOW init failed");
    }
    while (true) {
      digitalWrite(RemotePins::STATUS_LED_PIN, HIGH);
      delay(100);
      digitalWrite(RemotePins::STATUS_LED_PIN, LOW);
      delay(100);
    }
  }

  esp_now_register_send_cb(onDataSent);

  esp_now_peer_info_t peerInfo = {};
  memcpy(peerInfo.peer_addr, RECEIVER_MAC, 6);
  peerInfo.channel = GlobalConfig::ESPNOW_CHANNEL;
  peerInfo.encrypt = false;

  if (esp_now_add_peer(&peerInfo) != ESP_OK) {
    if (GlobalConfig::DEBUG_SERIAL) {
      Serial.println("Failed to add receiver peer");
    }
    while (true) {
      digitalWrite(RemotePins::STATUS_LED_PIN, HIGH);
      delay(250);
      digitalWrite(RemotePins::STATUS_LED_PIN, LOW);
      delay(250);
    }
  }
}

void setup() {
  if (GlobalConfig::DEBUG_SERIAL) {
    Serial.begin(GlobalConfig::SERIAL_BAUD);
    delay(150);
    Serial.println();
    Serial.println("[REMOTE] Boot");
  }

  pinMode(RemotePins::WEAPON_BUTTON_PIN, INPUT_PULLUP);
  pinMode(RemotePins::STATUS_LED_PIN, OUTPUT);

  if (RemotePins::ARM_SWITCH_PIN >= 0) {
    pinMode(RemotePins::ARM_SWITCH_PIN, INPUT_PULLUP);
  }

  analogReadResolution(12);

  setupEspNow();

  if (GlobalConfig::DEBUG_SERIAL) {
    Serial.println("[REMOTE] Ready");
    uint8_t localMac[6] = {0};
    WiFi.macAddress(localMac);
    Serial.print("[REMOTE] Local MAC=");
    printMac(localMac);
    Serial.println();
    Serial.print("[REMOTE] Receiver MAC=");
    printMac(RECEIVER_MAC);
    Serial.println();
    Serial.print("[REMOTE] Channel=");
    Serial.println(GlobalConfig::ESPNOW_CHANNEL);
    Serial.print("[REMOTE] TX interval ms=");
    Serial.println(ControlConfig::TX_INTERVAL_MS);
    Serial.print("[REMOTE] Throttle deadzone=");
    Serial.println(ControlConfig::THROTTLE_DEADZONE);
    Serial.print("[REMOTE] Steering deadzone=");
    Serial.println(ControlConfig::STEERING_DEADZONE);
  }
}

void loop() {
  const uint32_t now = millis();

  const int rawX = analogRead(RemotePins::JOYSTICK_X_PIN);
  const int rawY = analogRead(RemotePins::JOYSTICK_Y_PIN);

  const int steering = adcToCommand(rawX, ControlConfig::STEERING_DEADZONE);
  const int throttle = -adcToCommand(rawY, ControlConfig::THROTTLE_DEADZONE);

  const bool weaponPressed = (digitalRead(RemotePins::WEAPON_BUTTON_PIN) == LOW);
  const bool weaponToggleEvent = weaponPressed && !gPrevWeaponPressed;
  gPrevWeaponPressed = weaponPressed;

  bool armed = true;
  if (RemotePins::ARM_SWITCH_PIN >= 0) {
    armed = (digitalRead(RemotePins::ARM_SWITCH_PIN) == LOW);
  }

  ControlPacket packet = {};
  packet.throttle = (int16_t)throttle;
  packet.steering = (int16_t)steering;
  packet.flags = 0;
  if (weaponToggleEvent) {
    packet.flags |= PacketFlags::WEAPON_TOGGLE;
  }
  packet.armed = armed ? 1 : 0;

  const bool packetChanged = (!gHasLastSentControls) ||
                             (packet.throttle != gLastSentThrottle) ||
                             (packet.steering != gLastSentSteering) ||
                             (packet.flags != gLastSentFlags) ||
                             (packet.armed != gLastSentArmed);

  const bool controlsActive = (packet.throttle != 0) ||
                              (packet.steering != 0) ||
                              (packet.flags != 0);

  const bool keepaliveDue = controlsActive && (now - gLastTxMs >= ControlConfig::TX_INTERVAL_MS);
  const bool shouldSend = packetChanged || keepaliveDue;

  if (shouldSend) {
    packet.sequence = ++gSequence;
    esp_now_send(RECEIVER_MAC, (uint8_t *)&packet, sizeof(packet));
    gLastTxMs = now;
    gLastSentThrottle = packet.throttle;
    gLastSentSteering = packet.steering;
    gLastSentFlags = packet.flags;
    gLastSentArmed = packet.armed;
    gHasLastSentControls = true;
  }

  digitalWrite(RemotePins::STATUS_LED_PIN, gLastSendOk ? HIGH : LOW);

  if (GlobalConfig::DEBUG_SERIAL) {
    static bool prevArmed = false;
    static bool prevWeapon = false;
    static bool prevSendOk = true;
    static uint32_t lastPrint = 0;

    if (armed != prevArmed) {
      prevArmed = armed;
      Serial.print("[REMOTE] Arm state: ");
      Serial.println(armed ? "ARMED" : "DISARMED");
    }

    if (weaponPressed != prevWeapon) {
      prevWeapon = weaponPressed;
      Serial.print("[REMOTE] Weapon button: ");
      Serial.println(weaponPressed ? "PRESSED" : "RELEASED");
    }

    if (gLastSendOk != prevSendOk) {
      prevSendOk = gLastSendOk;
      Serial.print("[REMOTE] Link status: ");
      Serial.println(gLastSendOk ? "OK" : "SEND_FAIL");
    }

    if (now - lastPrint >= 250) {
      lastPrint = now;
      Serial.print("[REMOTE] TX seq=");
      Serial.print(packet.sequence);
      Serial.print(" throttle=");
      Serial.print(packet.throttle);
      Serial.print(" steering=");
      Serial.print(packet.steering);
      Serial.print(" rawX=");
      Serial.print(rawX);
      Serial.print(" rawY=");
      Serial.print(rawY);
      Serial.print(" armed=");
      Serial.print(packet.armed);
      Serial.print(" weapon=");
      Serial.print(weaponPressed ? 1 : 0);
      Serial.print(" toggleEvt=");
      Serial.print(weaponToggleEvent ? 1 : 0);
      Serial.print(" sent=");
      Serial.print(shouldSend ? 1 : 0);
      Serial.print(" changed=");
      Serial.print(packetChanged ? 1 : 0);
      Serial.print(" ok=");
      Serial.print(gLastSendOk ? 1 : 0);
      Serial.print(" okCnt=");
      Serial.print(gSendOkCount);
      Serial.print(" failCnt=");
      Serial.println(gSendFailCount);
    }
  }

  delay(2);
}
