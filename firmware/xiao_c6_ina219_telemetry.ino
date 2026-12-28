/*
 * ============================================================================
 *  TLALPAN — Telemetría de Energía
 *  XIAO ESP32-C6 + INA219  ->  Firebase Realtime Database
 * ============================================================================
 *  Lee voltaje / corriente / potencia del INA219 y las publica en Firebase
 *  cada INTERVALO_MS milisegundos, vía HTTPS REST (sin librerías de Firebase,
 *  para máxima compatibilidad con el core arduino-esp32 del C6).
 *
 *  El dashboard (GitHub Pages) escucha ese mismo nodo con el SDK web de
 *  Firebase y se actualiza en tiempo real en todos los navegadores conectados.
 *
 *  LIBRERÍAS NECESARIAS (Arduino IDE > Administrador de bibliotecas):
 *   - Adafruit INA219        (por Adafruit)
 *   - Adafruit BusIO         (dependencia de la anterior)
 *
 *  BOARD MANAGER:
 *   - "esp32" by Espressif Systems  (Tools > Board > XIAO_ESP32C6)
 *
 *  CONEXIONES I2C (pines por defecto del XIAO ESP32-C6, según Seeed Wiki):
 *   - INA219 SDA -> D4 (GPIO22)
 *   - INA219 SCL -> D5 (GPIO23)
 *   - INA219 VCC -> 3V3
 *   - INA219 GND -> GND
 *   - VIN+/VIN- del INA219 en serie con la línea que quieres medir
 *     (p. ej. el positivo entre el generador/panel y la batería)
 * ============================================================================
 */

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <Wire.h>
#include <Adafruit_INA219.h>

// ---------------------------------------------------------------------------
// 1) CONFIGURACIÓN — EDITA ESTOS VALORES
// ---------------------------------------------------------------------------

// --- WiFi ---
const char* WIFI_SSID     = "TU_RED_WIFI";
const char* WIFI_PASSWORD = "TU_PASSWORD_WIFI";

// --- Firebase Realtime Database ---
// Host tal cual aparece en la consola, SIN "https://" y SIN barra final.
// Ej: "tlalpan-telemetry-default-rtdb.firebaseio.com"
const char* FIREBASE_HOST = "TU_PROYECTO-default-rtdb.firebaseio.com";

// Database Secret (Firebase Console > Configuración del proyecto >
// Cuentas de servicio > Secretos de la base de datos). Este secreto tiene
// permiso total de escritura y NO debe usarse en el frontend, solo aquí,
// en el firmware del dispositivo.
const char* FIREBASE_SECRET = "TU_DATABASE_SECRET";

// Nodo dentro de la base de datos donde se publica el estado en vivo.
const char* DB_PATH = "/tlalpan_telemetry/live.json";

// Identificador de este dispositivo (útil si algún día hay más de uno).
const char* DEVICE_ID = "xiao-c6-ina219-01";

// --- Estimación de "Carga Actual" (%) a partir del voltaje de batería ---
// Ajusta estos dos valores al rango real de TU batería (ej. SLA 12V: 11.0–14.4V,
// LiPo 3S: 9.9–12.6V, etc). Es una estimación lineal, no un fuel-gauge real.
const float BATTERY_MIN_V = 11.0;
const float BATTERY_MAX_V = 14.4;

// --- Intervalo de envío y Modo de Ahorro de Cuota ---
const unsigned long INTERVAL_MS = 1000; // Muestreo a 1 Hz
const float DELTA_V_THRESHOLD   = 0.03; // Cambio mínimo en Voltios para enviar
const float DELTA_A_THRESHOLD   = 0.015;// Cambio mínimo en Amperios para enviar
const unsigned long HEARTBEAT_MS = 3500;// Latido máximo para mantener "EN VIVO"

// ---------------------------------------------------------------------------
// 2) GLOBALES
// ---------------------------------------------------------------------------

Adafruit_INA219 ina219;
unsigned long lastSend = 0;
unsigned long lastHeartbeat = 0;
float lastSentV = -999.0;
float lastSentI = -999.0;
bool ina219Ok = false;

// ---------------------------------------------------------------------------
// 3) SETUP
// ---------------------------------------------------------------------------

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println("\n[TLALPAN] Iniciando telemetría...");

  // I2C en los pines por defecto del XIAO ESP32-C6 (D4=SDA, D5=SCL)
  Wire.begin(D4, D5);

  if (!ina219.begin(&Wire)) {
    Serial.println("[TLALPAN] ERROR: no se detecta el INA219. Revisa el cableado I2C.");
    ina219Ok = false;
  } else {
    ina219Ok = true;
    // Rango completo (32V, hasta ~3.2A) para no saturar con corrientes altas.
    ina219.setCalibration_32V_2A();
    Serial.println("[TLALPAN] INA219 detectado correctamente.");
  }

  connectWiFi();
}

// ---------------------------------------------------------------------------
// 4) LOOP
// ---------------------------------------------------------------------------

void loop() {
  if (WiFi.status() != WL_CONNECTED) {
    connectWiFi();
  }

  unsigned long now = millis();
  if (now - lastSend >= INTERVAL_MS) {
    lastSend = now;
    sendTelemetry();
  }
}

// ---------------------------------------------------------------------------
// 5) WIFI
// ---------------------------------------------------------------------------

void connectWiFi() {
  if (WiFi.status() == WL_CONNECTED) return;

  Serial.printf("[TLALPAN] Conectando a WiFi \"%s\"", WIFI_SSID);
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 15000) {
    delay(400);
    Serial.print(".");
  }

  if (WiFi.status() == WL_CONNECTED) {
    Serial.printf("\n[TLALPAN] WiFi conectado. IP: %s\n", WiFi.localIP().toString().c_str());
  } else {
    Serial.println("\n[TLALPAN] No se pudo conectar a WiFi, reintentando en el próximo ciclo.");
  }
}

// ---------------------------------------------------------------------------
// 6) LECTURA DEL SENSOR + ENVÍO A FIREBASE
// ---------------------------------------------------------------------------

void sendTelemetry() {
  if (WiFi.status() != WL_CONNECTED) return;

  float busVoltage_V   = 0.0;
  float current_mA     = 0.0;
  float power_mW       = 0.0;

  if (ina219Ok) {
    busVoltage_V = ina219.getBusVoltage_V();
    current_mA   = ina219.getCurrent_mA();
    power_mW     = ina219.getPower_mW();
  }

  float current_A = current_mA / 1000.0;
  float power_W   = power_mW / 1000.0;

  // Estimación lineal de carga % a partir del voltaje (clamp 0-100)
  float chargePct = (busVoltage_V - BATTERY_MIN_V) / (BATTERY_MAX_V - BATTERY_MIN_V) * 100.0;
  if (chargePct < 0) chargePct = 0;
  if (chargePct > 100) chargePct = 100;

  // Filtro de delta para ahorro de datos:
  // Si los valores no cambiaron más del umbral y no ha vencido el latido,
  // omitimos el PUT a Firebase para no agotar la cuota de descargas de los clientes.
  bool significantChange = (fabs(busVoltage_V - lastSentV) >= DELTA_V_THRESHOLD) ||
                           (fabs(current_A - lastSentI) >= DELTA_A_THRESHOLD);
  bool heartbeatDue = (millis() - lastHeartbeat >= HEARTBEAT_MS);

  if (!significantChange && !heartbeatDue) {
    return; // Ahorro de cuota: valores idénticos en reposo
  }

  lastSentV = busVoltage_V;
  lastSentI = current_A;
  lastHeartbeat = millis();

  // Payload ultra-compacto (v: Voltaje, i: Corriente, c: Carga, p: Potencia)
  // Reduce el tamaño del JSON de ~135 bytes a solo ~32 bytes (ahorro del 76%)
  String payload = "{";
  payload += "\"v\":" + String(busVoltage_V, 2) + ",";
  payload += "\"i\":" + String(current_A, 3) + ",";
  payload += "\"c\":" + String(chargePct, 0) + ",";
  payload += "\"p\":" + String(power_W, 1);
  payload += "}";

  WiFiClientSecure client;
  // NOTA: setInsecure() omite la validación del certificado TLS de Firebase.
  // Es una simplificación habitual en proyectos de hobby/educativos. Para un
  // despliegue más riguroso, se puede fijar (pin) el certificado raíz de
  // Google Trust Services en su lugar.
  client.setInsecure();

  HTTPClient https;
  String url = "https://" + String(FIREBASE_HOST) + String(DB_PATH) +
               "?auth=" + String(FIREBASE_SECRET);

  if (https.begin(client, url)) {
    https.addHeader("Content-Type", "application/json");
    int httpCode = https.PUT(payload); // PUT reemplaza el nodo completo (estado "live")

    if (httpCode > 0) {
      Serial.printf("[TLALPAN] V=%.2fV I=%.2fA P=%.1fW carga=%.0f%% -> HTTP %d\n",
                    busVoltage_V, current_A, power_W, chargePct, httpCode);
    } else {
      Serial.printf("[TLALPAN] Error HTTP al enviar: %s\n", https.errorToString(httpCode).c_str());
    }
    https.end();
  } else {
    Serial.println("[TLALPAN] No se pudo iniciar la conexión HTTPS a Firebase.");
  }
}
