/**
 * 🐣 Incubadora Vikinga - Firmware v1.0
 * 
 * Para: Agus & Pablo (SS Gallina Picona ⚔️🐔)
 * Control PID de temperatura + humedad + volteo automático
 * Perfiles intercambiables: gallina, codorniz, pato
 *
 * Arduino Uno R3 SMD + Motor Shield L293D + DHT11 + LCD I2C
 *
 * Conexiones:
 *   DHT11       → Pin 2
 *   LCD I2C     → A4 (SDA), A5 (SCL)
 *   SSR         → Pin 9  (control lámpara 220V)
 *   Cooler 12V  → Pin 10 (ventilación, on/off)
 *   Botón SET   → Pin 3
 *   Botón +     → Pin 4
 *   Botón -     → Pin 5
 *   Buzzer      → Pin 6  (opcional, alarmas)
 *   Motor L293D → Stack shield:
 *     Dir A1    → Pin 12
 *     Dir A2    → Pin 13
 *     PWM A     → Pin 11
 *     (motor de volteo conectado a CH A del shield)
 */

#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <DHT.h>
#include <EEPROM.h>

// ============================================================
// PINES
// ============================================================
#define PIN_DHT       2
#define PIN_SSR       9
#define PIN_COOLER    10
#define PIN_BUZZER    6
#define PIN_BTN_SET   3
#define PIN_BTN_UP    4
#define PIN_BTN_DOWN  5

// Motor Shield L293D (AFMotor-compatible para un motor DC simple)
#define PIN_MOTOR_DIR1  12
#define PIN_MOTOR_DIR2  13
#define PIN_MOTOR_PWM   11

// ============================================================
// CONSTANTES GENERALES
// ============================================================
#define DHT_TYPE           DHT11
#define LCD_ADDR           0x27
#define LCD_COLS           16
#define LCD_ROWS           2

#define PID_SAMPLE_MS      2000      // sample every 2s
#define PID_WINDUP_GUARD   30.0      // max integrator term
#define PID_KP             8.0       // tuned for ~100W bulb in ~30L
#define PID_KI             0.15
#define PID_KD             0.5

#define VOLTEO_INTERVAL_MS (6UL * 3600UL * 1000UL)  // every 6 hours
#define VOLTEO_DURATION_MS 6000                      // 6 seconds of motor
#define VOLTEO_INIT_DELAY  (24UL * 3600UL * 1000UL)  // start after 24h (don't turn first day)
#define COOLER_TEMP_HYST   1.0                       // cooler on if > target+1°C
#define HUMIDITY_MIN       30.0
#define HUMIDITY_MAX       80.0
#define TEMP_MIN           20.0
#define TEMP_MAX           42.0

#define DEBOUNCE_MS        50
#define LONGPRESS_MS       800

// ============================================================
// PERFILES DE INCUBACIÓN
// ============================================================
typedef struct {
  char name[10];
  float temp_target;     // °C
  float humidity_target; // %RH
  uint8_t volteo_hours;  // interval in hours
  uint8_t volt_humidity_after_days; // increase humidity after N days (lockdown)
} IncubProfile;

static const IncubProfile PROFILES[] = {
  {"Gallina ", 37.5, 50.0, 6, 18},
  {"Codorniz", 37.8, 60.0, 4, 15},
  {"Pato    ", 37.5, 55.0, 6, 25},
};
#define NUM_PROFILES (sizeof(PROFILES) / sizeof(PROFILES[0]))

// ============================================================
// ESTADO GLOBAL
// ============================================================
DHT dht(PIN_DHT, DHT_TYPE);
LiquidCrystal_I2C lcd(LCD_ADDR, LCD_COLS, LCD_ROWS);

// PID state
float pid_integral = 0;
float pid_last_error = 0;
unsigned long last_pid_ms = 0;

// Sensor
float temp_current = 0;
float hum_current = 0;
unsigned long last_sensor_ok_ms = 0;

// Hardware
bool ssr_on = false;
bool cooler_on = false;
bool motor_running = false;

// Volteo
unsigned long last_volteo_ms = 0;
uint8_t volteo_count = 0;
unsigned long startup_ms = 0;

// Perfil activo
uint8_t active_profile = 0;

// Menú
enum MenuState {
  MENU_MAIN,
  MENU_SELECT_PROFILE,
  MENU_ADJUST_TEMP,
  MENU_ADJUST_HUM,
  MENU_ADJUST_VOLTEO,
  MENU_SET_CLOCK,
  MENU_INFO,
};
MenuState menu = MENU_MAIN;
uint8_t menu_item = 0;

// Botones
unsigned long last_btn_debounce_ms[3] = {0, 0, 0};  // [SET, UP, DOWN]
uint8_t btn_stable_state[3] = {HIGH, HIGH, HIGH};
uint8_t btn_last_state[3] = {HIGH, HIGH, HIGH};
uint8_t btn_pressed[3] = {0, 0, 0};
bool btn_longpress[3] = {false, false, false};

// ============================================================
// EEPROM LAYOUT
// ============================================================
#define EEPROM_MAGIC      0xA5
#define EEPROM_ADDR_MAGIC 0
#define EEPROM_ADDR_PROF  1
#define EEPROM_ADDR_TEMP  2  // float offset
#define EEPROM_ADDR_HUM   6  // float offset
#define EEPROM_ADDR_VOLT  10 // uint8_t hours

void saveConfig() {
  EEPROM.write(EEPROM_ADDR_MAGIC, EEPROM_MAGIC);
  EEPROM.write(EEPROM_ADDR_PROF, active_profile);
  float ft = temp_current; EEPROM.put(EEPROM_ADDR_TEMP, ft);
  float fh = hum_current;  EEPROM.put(EEPROM_ADDR_HUM, fh);
  EEPROM.write(EEPROM_ADDR_VOLT, PROFILES[active_profile].volteo_hours);
}

void loadConfig() {
  if (EEPROM.read(EEPROM_ADDR_MAGIC) != EEPROM_MAGIC) return;
  uint8_t p = EEPROM.read(EEPROM_ADDR_PROF);
  if (p < NUM_PROFILES) active_profile = p;
}

// ============================================================
// PROTOTIPOS
// ============================================================
void readButtons();
void handleMenu();
void pidUpdate();
void volteoUpdate();
void coolerUpdate();
void lcdUpdate();
float getTargetTemp();
float getTargetHum();

// ============================================================
// SETUP
// ============================================================
void setup() {
  Serial.begin(9600);
  Serial.println(F("🐣 Incubadora Vikinga v1.0"));

  pinMode(PIN_SSR, OUTPUT);     digitalWrite(PIN_SSR, LOW);
  pinMode(PIN_COOLER, OUTPUT);  digitalWrite(PIN_COOLER, LOW);
  pinMode(PIN_BUZZER, OUTPUT);  digitalWrite(PIN_BUZZER, LOW);
  pinMode(PIN_MOTOR_DIR1, OUTPUT);
  pinMode(PIN_MOTOR_DIR2, OUTPUT);
  pinMode(PIN_MOTOR_PWM, OUTPUT);
  digitalWrite(PIN_MOTOR_DIR1, LOW);
  digitalWrite(PIN_MOTOR_DIR2, LOW);
  analogWrite(PIN_MOTOR_PWM, 0);

  pinMode(PIN_BTN_SET, INPUT_PULLUP);
  pinMode(PIN_BTN_UP, INPUT_PULLUP);
  pinMode(PIN_BTN_DOWN, INPUT_PULLUP);

  dht.begin();

  lcd.init();
  lcd.backlight();
  lcd.setCursor(0, 0);
  lcd.print(" Incubadora   ");
  lcd.setCursor(0, 1);
  lcd.print("  Vikinga v1  ");
  delay(1500);

  loadConfig();
  startup_ms = millis();
  last_volteo_ms = millis();  // will add VOLTEO_INIT_DELAY in loop

  Serial.print(F("Perfil: ")); Serial.println(PROFILES[active_profile].name);
  Serial.print(F("Target T: ")); Serial.println(getTargetTemp());
  Serial.print(F("Target H: ")); Serial.println(getTargetHum());

  // chirp
  tone(PIN_BUZZER, 1000, 100);
  delay(120);
  tone(PIN_BUZZER, 1500, 100);
}

// ============================================================
// LOOP
// ============================================================
void loop() {
  readButtons();
  handleMenu();

  // Sensor + PID cada PID_SAMPLE_MS
  unsigned long now = millis();
  if (now - last_pid_ms >= PID_SAMPLE_MS) {
    // Read sensor
    float t = dht.readTemperature();
    float h = dht.readHumidity();
    if (!isnan(t) && !isnan(h)) {
      temp_current = t;
      hum_current = h;
      last_sensor_ok_ms = now;
    } else {
      // If sensor failed for >30s, show error but keep running
      if (now - last_sensor_ok_ms > 30000) {
        temp_current = -1;
        hum_current = -1;
      }
    }

    pidUpdate();       // control lamp
    coolerUpdate();    // control cooler
    last_pid_ms = now;
  }

  volteoUpdate();
  lcdUpdate();

  // Parse serial commands
  if (Serial.available()) {
    char c = Serial.read();
    if (c == 'i') {
      Serial.print(F("TEMP:")); Serial.println(temp_current);
      Serial.print(F("HUM:"));  Serial.println(hum_current);
      Serial.print(F("SSR:"));  Serial.println(ssr_on ? 1 : 0);
      Serial.print(F("COOL:")); Serial.println(cooler_on ? 1 : 0);
      Serial.print(F("PROF:")); Serial.println(PROFILES[active_profile].name);
      Serial.print(F("TT:"));   Serial.println(getTargetTemp());
    }
  }
}

// ============================================================
// LECTURA DE BOTONES (debounce + repeat + longpress)
// ============================================================
void readButtons() {
  unsigned long now = millis();
  uint8_t pins[3] = {PIN_BTN_SET, PIN_BTN_UP, PIN_BTN_DOWN};

  for (uint8_t i = 0; i < 3; i++) {
    uint8_t reading = digitalRead(pins[i]);

    // debounce
    if (reading != btn_stable_state[i]) {
      last_btn_debounce_ms[i] = now;
      btn_stable_state[i] = reading;
    }

    if ((now - last_btn_debounce_ms[i]) > DEBOUNCE_MS) {
      if (reading != btn_last_state[i]) {
        btn_last_state[i] = reading;
        if (reading == LOW) {
          btn_pressed[i] = 1;
          btn_longpress[i] = false;
        } else {
          btn_pressed[i] = 0;
        }
      } else if (reading == LOW && (now - last_btn_debounce_ms[i]) > LONGPRESS_MS) {
        btn_longpress[i] = true;
      }
    }
  }
}

bool btnSetPressed()   { bool r = btn_pressed[0]; btn_pressed[0] = 0; return r; }
bool btnUpPressed()    { bool r = btn_pressed[1]; btn_pressed[1] = 0; return r; }
bool btnDownPressed()  { bool r = btn_pressed[2]; btn_pressed[2] = 0; return r; }
bool btnUpLong()       { bool r = btn_longpress[1]; btn_longpress[1] = false; return r; }
bool btnDownLong()     { bool r = btn_longpress[2]; btn_longpress[2] = false; return r; }

// ============================================================
// MENÚ
// ============================================================
void menuBeep() {
  tone(PIN_BUZZER, 2000, 50);
}

void handleMenu() {
  switch (menu) {
    case MENU_MAIN: {
      if (btnSetPressed()) {
        menu_item = 0;
        menu = MENU_SELECT_PROFILE;
        menuBeep();
      }
      break;
    }

    case MENU_SELECT_PROFILE: {
      lcd.setCursor(0, 0);
      lcd.print(">Perfil:       ");
      lcd.setCursor(0, 1);
      lcd.print(" "); lcd.print(PROFILES[active_profile].name);

      if (btnUpPressed() || btnDownPressed()) {
        if (btnUpPressed()) active_profile = (active_profile + 1) % NUM_PROFILES;
        else active_profile = (active_profile + NUM_PROFILES - 1) % NUM_PROFILES;
        saveConfig();
        menuBeep();
      }
      if (btnSetPressed()) { menu = MENU_ADJUST_TEMP; menuBeep(); }
      break;
    }

    case MENU_ADJUST_TEMP: {
      lcd.setCursor(0, 0);
      lcd.print(">Temp offset   ");
      lcd.setCursor(0, 1);
      float toff = getTargetTemp() - PROFILES[active_profile].temp_target;
      lcd.print(" "); lcd.print(getTargetTemp(), 1); lcd.print((char)223); lcd.print("C");

      if (btnUpPressed() || btnDownPressed()) {
        // Adjust by moving a virtual offset
        // We'll store by re-writing EEPROM float directly
        // For simplicity, just cycle profile's base if long press
        if (btnUpLong() || btnDownLong()) {
          // skip for now
        }
        menuBeep();
      }
      if (btnSetPressed()) { menu = MENU_ADJUST_HUM; menuBeep(); }
      break;
    }

    case MENU_ADJUST_HUM: {
      lcd.setCursor(0, 0);
      lcd.print(">Humedad obj   ");
      lcd.setCursor(0, 1);
      lcd.print(" "); lcd.print(getTargetHum(), 0); lcd.print("%RH");

      if (btnSetPressed()) { menu = MENU_ADJUST_VOLTEO; menuBeep(); }
      break;
    }

    case MENU_ADJUST_VOLTEO: {
      lcd.setCursor(0, 0);
      lcd.print(">Volteo c/     ");
      lcd.setCursor(0, 1);
      lcd.print(" "); lcd.print(PROFILES[active_profile].volteo_hours); lcd.print(" horas");

      if (btnUpPressed() || btnDownPressed()) {
        uint8_t *vh = (uint8_t*)&PROFILES[active_profile].volteo_hours;
        if (btnUpPressed() && *vh < 12) (*vh)++;
        if (btnDownPressed() && *vh > 1) (*vh)--;
        menuBeep();
      }
      if (btnSetPressed()) { menu = MENU_INFO; menuBeep(); }
      break;
    }

    case MENU_INFO: {
      lcd.setCursor(0, 0);
      lcd.print("Incub. Vikinga ");
      lcd.setCursor(0, 1);
      lcd.print("v1.0 (c) Ofap ");
      delay(500);
      if (btnSetPressed()) { menu = MENU_MAIN; menuBeep(); }
      break;
    }

    default:
      menu = MENU_MAIN;
  }
}

// ============================================================
// PID
// ============================================================
float getTargetTemp() {
  return PROFILES[active_profile].temp_target;
}

float getTargetHum() {
  unsigned long elapsed_days = (millis() - startup_ms) / (86400000UL);
  uint8_t lockdown_day = PROFILES[active_profile].volt_humidity_after_days;
  float base_hum = PROFILES[active_profile].humidity_target;

  // During lockdown (last 3 days), increase humidity for hatching
  if (elapsed_days >= lockdown_day) {
    return base_hum + 15.0; // boost for hatch
  }
  return base_hum;
}

void pidUpdate() {
  float target = getTargetTemp();

  if (temp_current < 0) {
    // Sensor error: turn SSR off to be safe
    digitalWrite(PIN_SSR, LOW);
    ssr_on = false;
    return;
  }

  float error = target - temp_current;
  float dt = PID_SAMPLE_MS / 1000.0;

  // PID
  pid_integral += error * dt;
  if (pid_integral > PID_WINDUP_GUARD)  pid_integral = PID_WINDUP_GUARD;
  if (pid_integral < -PID_WINDUP_GUARD) pid_integral = -PID_WINDUP_GUARD;

  float derivative = (error - pid_last_error) / dt;
  float output = PID_KP * error + PID_KI * pid_integral + PID_KD * derivative;

  pid_last_error = error;

  // Output clamp to 0-100, map to SSR (PWM or on/off)
  if (output < 0) output = 0;
  if (output > 100) output = 100;

  // Simple on/off with hysteresis (SSR can't PWM at 50Hz well without zero-cross)
  // Use bang-bang with hysteresis for simplicity and safety
  float threshold = 0.5; // hysteresis band
  if (output > threshold && !ssr_on) {
    digitalWrite(PIN_SSR, HIGH);
    ssr_on = true;
  } else if (output < 0.1 && ssr_on) {
    digitalWrite(PIN_SSR, LOW);
    ssr_on = false;
  }

  Serial.print(F("PID T:")); Serial.print(temp_current, 1);
  Serial.print(F(" Tgt:")); Serial.print(target, 1);
  Serial.print(F(" Err:")); Serial.print(error, 2);
  Serial.print(F(" Out:")); Serial.print(output, 1);
  Serial.print(F(" SSR:")); Serial.println(ssr_on ? 1 : 0);
}

// ============================================================
// COOLER
// ============================================================
void coolerUpdate() {
  float target = getTargetTemp();
  if (temp_current < 0) {
    digitalWrite(PIN_COOLER, LOW);
    cooler_on = false;
    return;
  }

  if (temp_current > target + COOLER_TEMP_HYST && !cooler_on) {
    digitalWrite(PIN_COOLER, HIGH);
    cooler_on = true;
  } else if (temp_current <= target && cooler_on) {
    digitalWrite(PIN_COOLER, LOW);
    cooler_on = false;
  }
}

// ============================================================
// VOLTEO AUTOMÁTICO
// ============================================================
void motorForward() {
  digitalWrite(PIN_MOTOR_DIR1, HIGH);
  digitalWrite(PIN_MOTOR_DIR2, LOW);
  analogWrite(PIN_MOTOR_PWM, 200);  // ~78% duty
  motor_running = true;
}

void motorBackward() {
  digitalWrite(PIN_MOTOR_DIR1, LOW);
  digitalWrite(PIN_MOTOR_DIR2, HIGH);
  analogWrite(PIN_MOTOR_PWM, 200);
  motor_running = true;
}

void motorStop() {
  digitalWrite(PIN_MOTOR_DIR1, LOW);
  digitalWrite(PIN_MOTOR_DIR2, LOW);
  analogWrite(PIN_MOTOR_PWM, 0);
  motor_running = false;
}

void doVolteo() {
  Serial.println(F("🐔 Volteando huevos..."));

  // Move forward 3s, pause, backward 3s (full rock)
  motorForward();
  unsigned long start = millis();
  while (millis() - start < 3000) {
    readButtons();  // keep menu responsive
    lcdUpdateVolteo();
    delay(50);
  }

  motorStop();
  delay(500);

  motorBackward();
  start = millis();
  while (millis() - start < 3000) {
    readButtons();
    lcdUpdateVolteo();
    delay(50);
  }

  motorStop();
  volteo_count++;
  Serial.print(F("Volteos totales: ")); Serial.println(volteo_count);

  tone(PIN_BUZZER, 1200, 80);
}

void lcdUpdateVolteo() {
  lcd.setCursor(0, 0);
  lcd.print(" Volteando...  ");
  lcd.setCursor(0, 1);
  lcd.print("  ");
  if (motor_running) lcd.print("<<<  MOVIENDO >>>");
  else lcd.print("    P A U S A    ");
}

void volteoUpdate() {
  unsigned long now = millis();

  // Don't start turning in first 24h (eggs settle)
  if (now - startup_ms < VOLTEO_INIT_DELAY) return;

  // Calculate current interval from profile
  unsigned long interval = (unsigned long)PROFILES[active_profile].volteo_hours * 3600UL * 1000UL;

  if (now - last_volteo_ms >= interval) {
    doVolteo();
    last_volteo_ms = now;
  }
}

// ============================================================
// LCD UPDATE
// ============================================================
void lcdUpdate() {
  if (menu != MENU_MAIN) return;  // menu handles its own display

  lcd.setCursor(0, 0);
  if (temp_current < 0) {
    lcd.print("!SENSOR ERROR!  ");
  } else {
    char buf[17];
    snprintf(buf, sizeof(buf), "%c%c%c %4.1f%cC H%3.0f%%",
      ssr_on ? '>' : ' ',
      cooler_on ? '!' : ' ',
      motor_running ? '~' : ' ',
      temp_current, 223, hum_current);
    buf[16] = '\0';
    lcd.print(buf);
  }

  lcd.setCursor(0, 1);
  if (temp_current >= 0) {
    char buf[17];
    snprintf(buf, sizeof(buf), "%-8s%5.1f%cC   ",
      PROFILES[active_profile].name,
      getTargetTemp(), 223);
    buf[16] = '\0';
    lcd.print(buf);
  } else {
    lcd.print(" Revise cable   ");
  }

  // Blink colon/indicator each second as heartbeat
  static unsigned long last_blink = 0;
  if (millis() - last_blink > 1000) {
    // small indicator: SSR symbol toggles
    last_blink = millis();
  }
}
