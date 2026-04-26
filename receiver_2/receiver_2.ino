#include <WiFi.h>
#include <WebServer.h>
#include <ESP32Servo.h>
#include <Preferences.h>

#include "battlebot_config.h"

WebServer gServer(WebConfig::HTTP_PORT);
Preferences gPrefs;

Servo gLeftEsc;
Servo gRightEsc;

bool gWPressed = false;
bool gAPressed = false;
bool gSPressed = false;
bool gDPressed = false;
bool gEPressed = false;
bool gWeaponRelayOn = false;

int gThrottleDeadzone = UserTuning::THROTTLE_DEADZONE;
int gSteeringDeadzone = UserTuning::STEERING_DEADZONE;
uint32_t gTxIntervalMs = UserTuning::TX_INTERVAL_MS;
uint32_t gFailsafeTimeoutMs = UserTuning::FAILSAFE_TIMEOUT_MS;
uint32_t gRampFullSweepTimeMs = UserTuning::RAMP_FULL_SWEEP_TIME_MS;

uint32_t gLastCmdMs = 0;
bool gHasCmd = false;

int gLeftMotionSign = 0;
int gRightMotionSign = 0;
uint32_t gLeftNeutralSinceMs = 0;
uint32_t gRightNeutralSinceMs = 0;
int gLeftCurrentPulseUs = EscConfig::NEUTRAL_US;
int gRightCurrentPulseUs = EscConfig::NEUTRAL_US;
uint32_t gLeftLastPulseUpdateMs = 0;
uint32_t gRightLastPulseUpdateMs = 0;

uint32_t clampU32(uint32_t value, uint32_t minVal, uint32_t maxVal);
int clampInt(int value, int minVal, int maxVal);

void loadSettingsFromFlash() {
  gThrottleDeadzone = clampInt((int)gPrefs.getUInt("throttleDz", (uint32_t)UserTuning::THROTTLE_DEADZONE), 0, 2000);
  gSteeringDeadzone = clampInt((int)gPrefs.getUInt("steeringDz", (uint32_t)UserTuning::STEERING_DEADZONE), 0, 2000);
  gTxIntervalMs = clampU32(gPrefs.getUInt("txInterval", UserTuning::TX_INTERVAL_MS), 1, 1000);
  gFailsafeTimeoutMs = clampU32(gPrefs.getUInt("failsafe", UserTuning::FAILSAFE_TIMEOUT_MS), 50, 10000);
  gRampFullSweepTimeMs = clampU32(gPrefs.getUInt("rampMs", UserTuning::RAMP_FULL_SWEEP_TIME_MS), 50, 10000);
}

void saveSettingsToFlash() {
  gPrefs.putUInt("throttleDz", (uint32_t)gThrottleDeadzone);
  gPrefs.putUInt("steeringDz", (uint32_t)gSteeringDeadzone);
  gPrefs.putUInt("txInterval", gTxIntervalMs);
  gPrefs.putUInt("failsafe", gFailsafeTimeoutMs);
  gPrefs.putUInt("rampMs", gRampFullSweepTimeMs);
}

const char INDEX_HTML[] PROGMEM = R"HTML(
<!doctype html>
<html>
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Battle Bot Control</title>
<style>
body { font-family: Arial, sans-serif; background: #111; color: #eee; margin: 0; padding: 16px; }
.card { max-width: 560px; margin: 0 auto; background: #1e1e1e; border-radius: 12px; padding: 16px; }
h1 { margin-top: 0; font-size: 22px; }
.keys { display: grid; grid-template-columns: repeat(3, 1fr); gap: 8px; margin-top: 12px; }
.key { border: 1px solid #444; border-radius: 8px; padding: 14px; text-align: center; font-weight: 700; }
.on { background: #1f6feb; }
.small { font-size: 13px; color: #aaa; }
.settings { margin-top: 16px; padding-top: 12px; border-top: 1px solid #333; }
.grid { display: grid; grid-template-columns: 1fr 1fr; gap: 8px; }
label { font-size: 12px; color: #bbb; }
input { width: 100%; box-sizing: border-box; background: #111; color: #eee; border: 1px solid #444; border-radius: 6px; padding: 8px; }
button { margin-top: 10px; background: #238636; color: #fff; border: 0; border-radius: 6px; padding: 10px 12px; font-weight: 700; cursor: pointer; }
</style>
</head>
<body>
  <div class="card">
    <h1>Battle Bot Web Control</h1>
    <p class="small">Use keyboard: W A S D for drive, E for weapon toggle.</p>
    <div class="keys">
      <div></div><div id="W" class="key">W</div><div></div>
      <div id="A" class="key">A</div><div id="S" class="key">S</div><div id="D" class="key">D</div>
      <div></div><div id="E" class="key">E (Weapon Toggle)</div><div></div>
    </div>
    <div class="settings">
      <h3>Settings</h3>
      <div class="grid">
        <div>
          <label for="throttleDz">Throttle Deadzone</label>
          <input id="throttleDz" type="number" min="0" max="2000">
        </div>
        <div>
          <label for="steeringDz">Steering Deadzone</label>
          <input id="steeringDz" type="number" min="0" max="2000">
        </div>
        <div>
          <label for="txInterval">TX Interval (ms)</label>
          <input id="txInterval" type="number" min="1" max="1000">
        </div>
        <div>
          <label for="failsafe">Failsafe Timeout (ms)</label>
          <input id="failsafe" type="number" min="50" max="10000">
        </div>
        <div>
          <label for="rampMs">Ramp Full Sweep (ms)</label>
          <input id="rampMs" type="number" min="50" max="10000">
        </div>
      </div>
      <button id="saveBtn" type="button">Save Settings</button>
    </div>
    <p class="small" id="status">Connecting...</p>
  </div>
<script>
const keys = {w:0,a:0,s:0,d:0,e:0};
const statusEl = document.getElementById('status');
const throttleDzEl = document.getElementById('throttleDz');
const steeringDzEl = document.getElementById('steeringDz');
const txIntervalEl = document.getElementById('txInterval');
const failsafeEl = document.getElementById('failsafe');
const rampMsEl = document.getElementById('rampMs');
const saveBtn = document.getElementById('saveBtn');
const keyEls = {
  w: document.getElementById('W'),
  a: document.getElementById('A'),
  s: document.getElementById('S'),
  d: document.getElementById('D'),
  e: document.getElementById('E')
};

let settings = {
  throttleDeadzone: 80,
  steeringDeadzone: 80,
  txIntervalMs: 10,
  failsafeTimeoutMs: 300,
  rampFullSweepTimeMs: 1000,
  weaponRelayOn: false
};

let lastSent = {w:-1,a:-1,s:-1,d:-1,e:-1};
let lastSentAt = 0;
let txCount = 0;
let sendInFlight = false;
let isEditingSettings = false;
let settingsDirty = false;
let eToggleLatched = false;

function refreshUi() {
  for (const k in keyEls) {
    if (keys[k]) keyEls[k].classList.add('on');
    else keyEls[k].classList.remove('on');
  }
}

function setKey(code, value) {
  if (code === 'KeyW') keys.w = value;
  if (code === 'KeyA') keys.a = value;
  if (code === 'KeyS') keys.s = value;
  if (code === 'KeyD') keys.d = value;
  if (code === 'KeyE') keys.e = value;
  refreshUi();
  sendCmd(true);
}

window.addEventListener('keydown', (ev) => {
  if (['KeyW','KeyA','KeyS','KeyD','KeyE'].includes(ev.code)) {
    ev.preventDefault();
    if (ev.code === 'KeyE' && !eToggleLatched) {
      eToggleLatched = true;
      toggleWeapon();
    }
    setKey(ev.code, 1);
  }
});

window.addEventListener('keyup', (ev) => {
  if (['KeyW','KeyA','KeyS','KeyD','KeyE'].includes(ev.code)) {
    ev.preventDefault();
    if (ev.code === 'KeyE') {
      eToggleLatched = false;
    }
    setKey(ev.code, 0);
  }
});

window.addEventListener('blur', () => {
  keys.w = keys.a = keys.s = keys.d = keys.e = 0;
  eToggleLatched = false;
  refreshUi();
  sendCmd(true);
});

function anyActive() {
  return keys.w || keys.a || keys.s || keys.d || keys.e;
}

function wireSettingsInput(el) {
  el.addEventListener('focus', () => { isEditingSettings = true; });
  el.addEventListener('blur', () => {
    const activeTag = document.activeElement ? document.activeElement.tagName : '';
    if (activeTag !== 'INPUT') {
      isEditingSettings = false;
    }
  });
  el.addEventListener('input', () => {
    settingsDirty = true;
    isEditingSettings = true;
  });
}

wireSettingsInput(throttleDzEl);
wireSettingsInput(steeringDzEl);
wireSettingsInput(txIntervalEl);
wireSettingsInput(failsafeEl);
wireSettingsInput(rampMsEl);

async function loadSettings() {
  if (isEditingSettings || settingsDirty || anyActive()) {
    return;
  }

  try {
    const rsp = await fetch('/state', { cache: 'no-store' });
    if (!rsp.ok) throw new Error('state failed');
    settings = await rsp.json();

    throttleDzEl.value = settings.throttleDeadzone;
    steeringDzEl.value = settings.steeringDeadzone;
    txIntervalEl.value = settings.txIntervalMs;
    failsafeEl.value = settings.failsafeTimeoutMs;
    rampMsEl.value = settings.rampFullSweepTimeMs;

    statusEl.textContent = `Connected | weapon relay: ${settings.weaponRelayOn ? 'ON' : 'OFF'} | updates: ${txCount}`;
  } catch (err) {
    statusEl.textContent = 'Disconnected - retrying...';
  }
}

saveBtn.addEventListener('click', async () => {
  const q = new URLSearchParams({
    throttleDz: throttleDzEl.value,
    steeringDz: steeringDzEl.value,
    txInterval: txIntervalEl.value,
    failsafe: failsafeEl.value,
    rampMs: rampMsEl.value
  });
  try {
    const rsp = await fetch('/settings?' + q.toString(), { cache: 'no-store' });
    if (!rsp.ok) throw new Error('save failed');
    settingsDirty = false;
    isEditingSettings = false;
    await loadSettings();
    statusEl.textContent = 'Settings saved to flash';
  } catch (err) {
    statusEl.textContent = 'Settings save failed';
  }
});

async function toggleWeapon() {
  try {
    const rsp = await fetch('/toggleWeapon', { cache: 'no-store' });
    if (!rsp.ok) throw new Error('toggle failed');
    await loadSettings();
  } catch (err) {
    statusEl.textContent = 'Weapon toggle failed';
  }
}

async function sendCmd(force) {
  if (sendInFlight) {
    return;
  }

  const changed = keys.w !== lastSent.w || keys.a !== lastSent.a || keys.s !== lastSent.s || keys.d !== lastSent.d || keys.e !== lastSent.e;
  const now = Date.now();
  const keepaliveDue = anyActive() && (now - lastSentAt >= settings.txIntervalMs);
  if (!force && !changed && !keepaliveDue) {
    return;
  }

  const url = `/cmd?w=${keys.w}&a=${keys.a}&s=${keys.s}&d=${keys.d}&e=${keys.e}`;
  try {
    sendInFlight = true;
    const rsp = await fetch(url, { cache: 'no-store' });
    if (!rsp.ok) throw new Error('bad status');
    txCount++;
    lastSent = { ...keys };
    lastSentAt = now;
    statusEl.textContent = `Connected | weapon relay: ${settings.weaponRelayOn ? 'ON' : 'OFF'} | updates: ${txCount}`;
  } catch (err) {
    statusEl.textContent = 'Disconnected - retrying...';
  } finally {
    sendInFlight = false;
  }
}

setInterval(() => sendCmd(false), 2);
setInterval(loadSettings, 1000);
loadSettings();
</script>
</body>
</html>
)HTML";

uint32_t clampU32(uint32_t value, uint32_t minVal, uint32_t maxVal) {
  if (value < minVal) {
    return minVal;
  }
  if (value > maxVal) {
    return maxVal;
  }
  return value;
}

int clampInt(int value, int minVal, int maxVal) {
  if (value < minVal) {
    return minVal;
  }
  if (value > maxVal) {
    return maxVal;
  }
  return value;
}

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
  uint32_t step = (uint32_t)((fullRangeUs * (uint64_t)elapsedMs) / gRampFullSweepTimeMs);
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

void stopDriveMotors() {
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

void setupMotorOutputs() {
  gLeftEsc.setPeriodHertz(EscConfig::REFRESH_HZ);
  gRightEsc.setPeriodHertz(EscConfig::REFRESH_HZ);

  gLeftEsc.attach(ReceiverPins::LEFT_ESC_PIN, EscConfig::REVERSE_US, EscConfig::FORWARD_US);
  gRightEsc.attach(ReceiverPins::RIGHT_ESC_PIN, EscConfig::REVERSE_US, EscConfig::FORWARD_US);

  stopDriveMotors();
  delay(EscConfig::ARM_DELAY_MS);
}

bool readBoolArg(const char *name) {
  if (!gServer.hasArg(name)) {
    return false;
  }
  const String value = gServer.arg(name);
  return (value == "1" || value == "true" || value == "on");
}

uint32_t readU32ArgOr(const char *name, uint32_t fallback) {
  if (!gServer.hasArg(name)) {
    return fallback;
  }
  return (uint32_t)gServer.arg(name).toInt();
}

int readIntArgOr(const char *name, int fallback) {
  if (!gServer.hasArg(name)) {
    return fallback;
  }
  return gServer.arg(name).toInt();
}

void handleRoot() {
  if (!gServer.authenticate(WebConfig::PANEL_USER, WebConfig::PANEL_PASSWORD)) {
    return gServer.requestAuthentication();
  }
  gServer.send(200, "text/html", INDEX_HTML);
}

void handleState() {
  if (!gServer.authenticate(WebConfig::PANEL_USER, WebConfig::PANEL_PASSWORD)) {
    return gServer.requestAuthentication();
  }

  String json = "{";
  json += "\"throttleDeadzone\":" + String(gThrottleDeadzone) + ",";
  json += "\"steeringDeadzone\":" + String(gSteeringDeadzone) + ",";
  json += "\"txIntervalMs\":" + String(gTxIntervalMs) + ",";
  json += "\"failsafeTimeoutMs\":" + String(gFailsafeTimeoutMs) + ",";
  json += "\"rampFullSweepTimeMs\":" + String(gRampFullSweepTimeMs) + ",";
  json += "\"weaponRelayOn\":" + String(gWeaponRelayOn ? "true" : "false");
  json += "}";

  gServer.send(200, "application/json", json);
}

void handleSettings() {
  if (!gServer.authenticate(WebConfig::PANEL_USER, WebConfig::PANEL_PASSWORD)) {
    return gServer.requestAuthentication();
  }

  gThrottleDeadzone = clampInt(readIntArgOr("throttleDz", gThrottleDeadzone), 0, 2000);
  gSteeringDeadzone = clampInt(readIntArgOr("steeringDz", gSteeringDeadzone), 0, 2000);
  gTxIntervalMs = clampU32(readU32ArgOr("txInterval", gTxIntervalMs), 1, 1000);
  gFailsafeTimeoutMs = clampU32(readU32ArgOr("failsafe", gFailsafeTimeoutMs), 50, 10000);
  gRampFullSweepTimeMs = clampU32(readU32ArgOr("rampMs", gRampFullSweepTimeMs), 50, 10000);
  saveSettingsToFlash();

  if (GlobalConfig::DEBUG_SERIAL) {
    Serial.print("[RECEIVER2] Settings updated: throttleDz=");
    Serial.print(gThrottleDeadzone);
    Serial.print(" steeringDz=");
    Serial.print(gSteeringDeadzone);
    Serial.print(" txInterval=");
    Serial.print(gTxIntervalMs);
    Serial.print(" failsafe=");
    Serial.print(gFailsafeTimeoutMs);
    Serial.print(" rampMs=");
    Serial.print(gRampFullSweepTimeMs);
    Serial.println(" [saved to flash]");
  }

  gServer.send(200, "text/plain", "ok");
}

void handleCmd() {
  if (!gServer.authenticate(WebConfig::PANEL_USER, WebConfig::PANEL_PASSWORD)) {
    return gServer.requestAuthentication();
  }

  gWPressed = readBoolArg("w");
  gAPressed = readBoolArg("a");
  gSPressed = readBoolArg("s");
  gDPressed = readBoolArg("d");
  gEPressed = readBoolArg("e");

  gLastCmdMs = millis();
  gHasCmd = true;

  gServer.send(200, "text/plain", "ok");
}

void handleToggleWeapon() {
  if (!gServer.authenticate(WebConfig::PANEL_USER, WebConfig::PANEL_PASSWORD)) {
    return gServer.requestAuthentication();
  }

  setWeaponRelay(!gWeaponRelayOn);
  if (GlobalConfig::DEBUG_SERIAL) {
    Serial.print("[RECEIVER2] Weapon relay: ");
    Serial.println(gWeaponRelayOn ? "ON" : "OFF");
  }
  gServer.send(200, "text/plain", "ok");
}

void setupWeb() {
  WiFi.mode(WIFI_AP);
  WiFi.setTxPower(WIFI_POWER_19_5dBm);

  if (!WiFi.softAP(WebConfig::AP_SSID, WebConfig::AP_PASSWORD)) {
    if (GlobalConfig::DEBUG_SERIAL) {
      Serial.println("[WEB] Failed to start AP");
    }
    while (true) {
      digitalWrite(ReceiverPins::STATUS_LED_PIN, HIGH);
      delay(150);
      digitalWrite(ReceiverPins::STATUS_LED_PIN, LOW);
      delay(150);
    }
  }

  gServer.on("/", HTTP_GET, handleRoot);
  gServer.on("/cmd", HTTP_GET, handleCmd);
  gServer.on("/toggleWeapon", HTTP_GET, handleToggleWeapon);
  gServer.on("/state", HTTP_GET, handleState);
  gServer.on("/settings", HTTP_GET, handleSettings);
  gServer.begin();

  if (GlobalConfig::DEBUG_SERIAL) {
    Serial.println("[WEB] AP started");
    Serial.print("[WEB] SSID=");
    Serial.println(WebConfig::AP_SSID);
    Serial.print("[WEB] AP password=");
    Serial.println(WebConfig::AP_PASSWORD);
    Serial.print("[WEB] Panel user=");
    Serial.println(WebConfig::PANEL_USER);
    Serial.print("[WEB] Panel password=");
    Serial.println(WebConfig::PANEL_PASSWORD);
    Serial.print("[WEB] IP=");
    Serial.println(WiFi.softAPIP());
    uint8_t apMac[6] = {0};
    WiFi.softAPmacAddress(apMac);
    Serial.print("[WEB] AP MAC=");
    printMac(apMac);
    Serial.println();
  }
}

void setup() {
  if (GlobalConfig::DEBUG_SERIAL) {
    Serial.begin(GlobalConfig::SERIAL_BAUD);
    delay(150);
    Serial.println();
    Serial.println("[RECEIVER2] Boot");
  }

  pinMode(ReceiverPins::STATUS_LED_PIN, OUTPUT);
  pinMode(ReceiverPins::WEAPON_RELAY_PIN, OUTPUT);
  setWeaponRelay(false);

  gPrefs.begin("botsettings", false);
  loadSettingsFromFlash();

  setupMotorOutputs();
  setupWeb();

  if (GlobalConfig::DEBUG_SERIAL) {
    Serial.print("[RECEIVER2] Loaded from flash: throttleDz=");
    Serial.print(gThrottleDeadzone);
    Serial.print(" steeringDz=");
    Serial.print(gSteeringDeadzone);
    Serial.print(" txInterval=");
    Serial.print(gTxIntervalMs);
    Serial.print(" failsafe=");
    Serial.print(gFailsafeTimeoutMs);
    Serial.print(" rampMs=");
    Serial.println(gRampFullSweepTimeMs);
  }
}

void loop() {
  gServer.handleClient();

  const uint32_t now = millis();
  const bool timedOut = !gHasCmd || (now - gLastCmdMs > gFailsafeTimeoutMs);

  if (timedOut) {
    stopDriveMotors();
    digitalWrite(ReceiverPins::STATUS_LED_PIN, LOW);

    if (GlobalConfig::DEBUG_SERIAL) {
      static bool reportedTimeout = false;
      if (!reportedTimeout) {
        reportedTimeout = true;
        Serial.println("[RECEIVER2] Failsafe active - no web command");
      }
    }
    return;
  }

  if (GlobalConfig::DEBUG_SERIAL) {
    static bool reportedTimeout = true;
    if (reportedTimeout) {
      reportedTimeout = false;
      Serial.println("[RECEIVER2] Command stream restored");
    }
  }

  int throttle = 0;
  int steering = 0;

  if (gWPressed && !gSPressed) {
    throttle = ControlConfig::COMMAND_MAX;
  } else if (gSPressed && !gWPressed) {
    throttle = ControlConfig::COMMAND_MIN;
  }

  if (gDPressed && !gAPressed) {
    steering = ControlConfig::COMMAND_MAX;
  } else if (gAPressed && !gDPressed) {
    steering = ControlConfig::COMMAND_MIN;
  }

  int leftCommand = throttle + steering;
  int rightCommand = throttle - steering;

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
      Serial.print("[RECEIVER2] w=");
      Serial.print(gWPressed ? 1 : 0);
      Serial.print(" a=");
      Serial.print(gAPressed ? 1 : 0);
      Serial.print(" s=");
      Serial.print(gSPressed ? 1 : 0);
      Serial.print(" d=");
      Serial.print(gDPressed ? 1 : 0);
      Serial.print(" e=");
      Serial.print(gEPressed ? 1 : 0);
      Serial.print(" relay=");
      Serial.print(gWeaponRelayOn ? 1 : 0);
      Serial.print(" left=");
      Serial.print(leftCommand);
      Serial.print(" right=");
      Serial.print(rightCommand);
      Serial.print(" ageMs=");
      Serial.println(now - gLastCmdMs);
    }
  }
}
