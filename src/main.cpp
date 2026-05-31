#include <Arduino.h>           // Arduino çerçevesi - temel Arduino fonksiyonlarını sağlar
#include <HX711.h>              // HX711 kütüphanesi - yük sensörü okumaları için
#include <Deneyap_GPSveGLONASSkonumBelirleyici.h>  // Deneyap GPS modülü kütüphanesi
#include <Callmebot_ESP32.h>    // Callmebot kütüphanesi - WhatsApp mesaj gönderimi için
#include <WiFi.h>               // WiFi kütüphanesi - ESP32 WiFi bağlantısı için
#include <WebServer.h>          // Klasik HTTP sunucusu - web paneli için
#include <ESPmDNS.h>            // mDNS kütüphanesi - .local alan adı ile erişim için


#include "config.h"             // Yapılandırma ayarları - sabitler ve eşik değerler
#include "debug.h"              // Hata ayıklama araçları - seri port çıktıları
#include "types.h"              // Özel veri türleri - proje özelinde yapılar ve numaralandırmalar
#include "error_handler.h"      // Hata yönetimi - hata kodları ve işleme mantığı
#include "state_machine.h"      // Durum makinesi - sistemin durum yönetimi
#include "event_queue.h"        // Olay kuyruğu - asenkron olay yönetimi
#include "memory_optimizer.h"   // Bellek optimizasyonu - hafıza kullanımını optimize eder
#include "watchdog.h"           // Watchdog zamanlayıcısı - sistem donmasına karşı koruma
#include "sensor_analysis.h"    // Sensör analizi - deprem algılama algoritması
#include "telemetry.h"          // Telemetry - seri port üzerinden veri yayını
  
// =============================================================================
// Genel Nesneler - Program boyunca kullanılacak global nesne örnekleri
// =============================================================================

HX711 scale;                                    // HX711 yük sensörü nesnesi
GPS myGPS;                                      // GPS modülü nesnesi
StateMachine stateMachine;                      // Durum makinesi nesnesi
EventQueue eventQueue;                          // Olay kuyruğu nesnesi
WatchdogTimer watchdog;                         // Watchdog zamanlayıcısı nesnesi
SystemHealthMonitor healthMonitor;              // Sistem sağlığı izleyici nesnesi
WebServer webServer(80);                        // HTTP sunucusu - web paneli için
TelemetryManager telemetryManager;              // Telemetri yöneticisi - seri port veri yayını

// Zamanlayıcı nesneleri - bloke etmeyen zaman tabanlı işlemler için
NonBlockingTimer sensorTimer(Timing::SENSOR_READ_INTERVAL_MS);  // Sensör okuma zamanlayıcısı
NonBlockingTimer wifiReconnectTimer(SystemConfig::WIFI_RECONNECT_BASE_INTERVAL_MS);  // WiFi yeniden bağlanma zamanlayıcısı
NonBlockingTimer gpsReadTimer(1000);            // GPS okuma zamanlayıcısı (1 saniye)
NonBlockingTimer healthCheckTimer(10000);       // Sağlık kontrolü zamanlayıcısı (10 saniye)

EarthquakeAnalysis eqAnalysis;                  // Deprem analizi nesnesi - titreşim analizi
unsigned long lastSensorTime = 0;               // Son sensör okuma zaman damgası - ms cinsinden
unsigned long lastWeightSampleTime = 0;         // Web arayüzü için son geçerli ağırlık örneği zamanı

// =============================================================================
// Sistem Durumu - Programın çalışma durumunu takip eden değişkenler
// =============================================================================

SensorReading currentReading;                   // Mevcut sensör okuma verileri - güncel ölçümler

SystemStatus sysStatus;                          // Sistem durumu yapısının örneği

// =============================================================================
// Fonksiyon Prototipleri - Programda kullanılacak fonksiyonların bildirimleri
// =============================================================================

bool initializeSensor();                        // Sensörü başlatır - HX711 modülünü hazırlar
bool initializeGPS();                           // GPS modülünü başlatır - I2C bağlantısını kurar
void startWiFiConnection();                     // WiFi bağlantısını başlatır - ağa bağlanmaya başlar
void serviceWiFi();                             // WiFi hizmetini sağlar - bağlantı durumunu yönetir
bool readSensorData();                          // Sensör verilerini okur - ağırlık ölçümü yapar
bool readGPSData();                             // GPS verilerini okur - konum ve zaman bilgilerini alır
bool sendAlert(const SensorReading& data);      // Alarm gönderir - WhatsApp mesajı ile bildirim yapar
void feedWatchdog();                            // Watchdog'u besler - sistem donmasını önler
void processEvents();                           // Olayları işler - kuyruktaki olayları yürütür
void updateStateMachine();                      // Durum makinesini günceller - sistem durumunu yönetir
void enterSafeMode();                           // Güvenli mod girer - acil durumda sistemi durdurur
void printDebugData();                          // Hata ayıklama verilerini seri porta yazar - sistem durumu bilgilerini gösterir
void setupWebServer();                          // Web sunucusunu kurar - paneli yayınlar
void serviceWebServer();                        // Web sunucusunu servis eder - istekleri işler
String buildDashboardJson();                    // Canlı JSON durum çıktısı oluşturur
const char* uiStateToString();                  // Arayüz için okunabilir durum metni döndürür
bool isEmergencyActive();                       // Acil durum ışıklarının aktif olup olmadığını söyler

// =============================================================================
// Web Panel Yardımcıları - Canlı arayüz için durum dönüştürme ve sayfa üretimi
// =============================================================================

const char* uiStateToString() {              // Durum makinesi durumunu okunabilir metne çevirir
  switch (stateMachine.getState()) {
    case SystemState::IDLE: return "NORMAL IZLEME";
    case SystemState::DETECTED: return "YUKSEK YUK ALGILANDI";
    case SystemState::ALERT: return "ACIL DURUM";
    case SystemState::WAIT_RETRY: return "YENIDEN DENENIYOR";
    case SystemState::COOLDOWN: return "SOĞUMA MODU";
    case SystemState::ERROR: return "HATA";
    default: return "BILINMEYEN";
  }
}

bool isEmergencyActive() {                   // Acil durum ışıklarının aktif olup olmadığını kontrol eder
  return stateMachine.isDetected() || stateMachine.isAlerting() || stateMachine.isState(SystemState::ERROR);
}

String buildDashboardJson() {                    // Web paneli için canlı JSON formatında durum verisi oluşturur
  char coordBuffer[48];
  if (currentReading.gpsValid) {
    snprintf(coordBuffer, sizeof(coordBuffer), "%.6f, %.6f", currentReading.latitude, currentReading.longitude);
  } else {
    snprintf(coordBuffer, sizeof(coordBuffer), "--");
  }

  char timeBuffer[16];
  if (currentReading.gpsValid) {
    snprintf(timeBuffer, sizeof(timeBuffer), "%02u:%02u:%02u",
             currentReading.hour, currentReading.minute, currentReading.second);
  } else {
    snprintf(timeBuffer, sizeof(timeBuffer), "--:--:--");
  }

  char dateBuffer[16];
  if (currentReading.gpsValid && currentReading.day > 0 && currentReading.month > 0 && currentReading.year > 0) {
    snprintf(dateBuffer, sizeof(dateBuffer), "%02u.%02u.%04u",
             currentReading.day, currentReading.month, currentReading.year);
  } else {
    snprintf(dateBuffer, sizeof(dateBuffer), "--.--.----");
  }

  const unsigned long sampleAgeMs =
    (currentReading.weightValid && lastWeightSampleTime > 0) ? (millis() - lastWeightSampleTime) : 0;
  const bool alertMessageSent = sysStatus.lastAlertTime > 0 &&
    (millis() - sysStatus.lastAlertTime) <= 12000;
  const unsigned long alertMessageAgeMs =
    sysStatus.lastAlertTime > 0 ? (millis() - sysStatus.lastAlertTime) : 0;

  char payload[1400];
  char mdnsUrl[96];
  if (WebConfig::ENABLE_MDNS && sysStatus.isWiFiConnected) {
    snprintf(mdnsUrl, sizeof(mdnsUrl), "http://%s.local", WebConfig::MDNS_HOSTNAME);
  } else {
    mdnsUrl[0] = '\0';
  }

  snprintf(payload, sizeof(payload),
    "{"
      "\"title\":\"%s\","
      "\"state\":\"%s\","
      "\"state_label\":\"%s\","
      "\"state_hint\":\"%s\","
      "\"alarm_active\":%s,"
      "\"alert_message_sent\":%s,"
      "\"alert_message_age_ms\":%lu,"
      "\"wifi_connected\":%s,"
      "\"gps_valid\":%s,"
      "\"weight_valid\":%s,"
      "\"load_kg\":%.2f,"
      "\"threshold_kg\":%.2f,"
      "\"sample_age_ms\":%lu,"
      "\"sensor_interval_ms\":%lu,"
      "\"ui_refresh_ms\":%lu,"
      "\"location_text\":\"%s\","
      "\"city\":\"%s\","
      "\"country\":\"%s\","
      "\"latitude\":%.6f,"
      "\"longitude\":%.6f,"
      "\"time_text\":\"%s\","
      "\"date_text\":\"%s\","
      "\"coord_text\":\"%s\","
      "\"emergency_lights\":%s,"
      "\"mdns_url\":\"%s\","
      "\"wifi_ip\":\"%s\""
    "}",
    WebConfig::PANEL_TITLE,
    stateToString(stateMachine.getState()),
    uiStateToString(),
    isEmergencyActive() ? "Acil durum ışıkları tetiklendi." : "Canlı sensör verileri izleniyor.",
    isEmergencyActive() ? "true" : "false",
    alertMessageSent ? "true" : "false",
    alertMessageAgeMs,
    sysStatus.isWiFiConnected ? "true" : "false",
    currentReading.gpsValid ? "true" : "false",
    currentReading.weightValid ? "true" : "false",
    currentReading.weightValid ? currentReading.weight : 0.0f,
    SensorConfig::WEIGHT_THRESHOLD_KG,
    sampleAgeMs,
    Timing::SENSOR_READ_INTERVAL_MS,
    WebConfig::UI_REFRESH_MS,
    currentReading.gpsValid ? "GPS verisi aktif" : "GPS bekleniyor",
    WebConfig::SITE_CITY,
    WebConfig::SITE_COUNTRY,
    currentReading.gpsValid ? currentReading.latitude : 0.0,
    currentReading.gpsValid ? currentReading.longitude : 0.0,
    timeBuffer,
    dateBuffer,
    coordBuffer,
    isEmergencyActive() ? "true" : "false",
    mdnsUrl,
    sysStatus.isWiFiConnected ? WiFi.localIP().toString().c_str() : ""
  );

  return String(payload);
}

static const char DASHBOARD_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="tr">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width, initial-scale=1, viewport-fit=cover">
  <meta name="theme-color" content="#0a0e1a">
  <title>DUDULLU AMANETOĞLU AİHL - Göçük İzleme ve Acil Durum Bildirim Servisi</title>
  <style>
    :root {
      --bg: #0a0e1a;
      --bg2: #111827;
      --panel: #1a2236;
      --panel-2: #1e293b;
      --text: #f1f5f9;
      --muted: #94a3b8;
      --accent: #f97316;
      --accent-glow: rgba(249, 115, 22, 0.4);
      --green: #10b981;
      --blue: #3b82f6;
      --red: #ef4444;
      --purple: #a855f7;
      --cyan: #06b6d4;
      --line: rgba(255,255,255,0.06);
      --shadow: 0 25px 50px -12px rgba(0,0,0,0.5);
    }
    
    * { margin: 0; padding: 0; box-sizing: border-box; }
    
    html, body {
      height: 100%;
      font-family: 'Inter', -apple-system, BlinkMacSystemFont, sans-serif;
      background: var(--bg);
      color: var(--text);
      overflow-x: hidden;
    }
    
    body {
      background-image: 
        radial-gradient(ellipse at 20% 0%, rgba(249,115,22,0.12) 0%, transparent 50%),
        radial-gradient(ellipse at 80% 100%, rgba(168,85,247,0.1) 0%, transparent 50%),
        linear-gradient(180deg, var(--bg) 0%, var(--bg2) 100%);
      min-height: 100vh;
    }
    
    /* Animated background orbs */
    .orb {
      position: fixed;
      border-radius: 50%;
      filter: blur(80px);
      opacity: 0.4;
      animation: float 20s infinite ease-in-out;
      pointer-events: none;
      z-index: 0;
    }
    
    .orb-1 {
      width: 400px; height: 400px;
      background: var(--accent);
      top: -100px; left: -100px;
      animation-delay: 0s;
    }
    
    .orb-2 {
      width: 300px; height: 300px;
      background: var(--purple);
      bottom: -50px; right: -50px;
      animation-delay: -7s;
    }
    
    .orb-3 {
      width: 200px; height: 200px;
      background: var(--cyan);
      top: 50%; left: 50%;
      animation-delay: -14s;
    }
    
    @keyframes float {
      0%, 100% { transform: translate(0, 0) scale(1); }
      25% { transform: translate(30px, -30px) scale(1.05); }
      50% { transform: translate(-20px, 20px) scale(0.95); }
      75% { transform: translate(20px, 30px) scale(1.02); }
    }
    
    .app {
      position: relative;
      z-index: 1;
      display: flex;
      flex-direction: column;
      min-height: 100vh;
      padding: 20px;
    }
    
    /* Main Content */
    .main-content {
      flex: 1;
      display: grid;
      grid-template-columns: 1fr;
      gap: 24px;
    }
    
    /* Seismograph Section */
    .seismo-section {
      position: relative;
      background: rgba(26,34,54,0.5);
      backdrop-filter: blur(20px);
      border: 1px solid var(--line);
      border-radius: 24px;
      padding: 24px;
      overflow: hidden;
    }
    
    .seismo-section::before {
      content: '';
      position: absolute;
      top: 0; left: 0; right: 0;
      height: 1px;
      background: linear-gradient(90deg, transparent, var(--accent), transparent);
      opacity: 0.5;
    }
    
    .seismo-header {
      display: flex;
      justify-content: space-between;
      align-items: flex-start;
      margin-bottom: 20px;
      gap: 18px;
    }

    .seismo-heading {
      display: grid;
      gap: 6px;
      min-width: 0;
    }

    .seismo-brand {
      font-size: clamp(24px, 3.2vw, 40px);
      font-weight: 900;
      line-height: 1;
      background: linear-gradient(135deg, var(--text), var(--accent));
      -webkit-background-clip: text;
      -webkit-text-fill-color: transparent;
      background-clip: text;
      letter-spacing: -0.02em;
    }
    
    .seismo-title {
      font-size: clamp(20px, 2.5vw, 34px);
      font-weight: 900;
      line-height: 1.05;
      text-transform: uppercase;
      letter-spacing: 0;
      background: linear-gradient(135deg, var(--text), var(--accent));
      -webkit-background-clip: text;
      -webkit-text-fill-color: transparent;
      background-clip: text;
    }
    
    .seismo-status {
      display: flex;
      align-items: center;
      gap: 8px;
      font-size: 12px;
      font-weight: 600;
      padding: 6px 12px;
      border-radius: 20px;
      background: rgba(16,185,129,0.1);
      color: var(--green);
    }
    
    .seismo-status.alarm {
      background: rgba(239,68,68,0.15);
      color: var(--red);
      animation: pulse 1s infinite;
    }
    
    @keyframes pulse {
      0%, 100% { opacity: 1; }
      50% { opacity: 0.6; }
    }
    
    /* Seismograph Container */
    .seismo-container {
      position: relative;
      width: 100%;
      height: 320px;
      background: rgba(10,14,26,0.6);
      border-radius: 16px;
      border: 1px solid rgba(255,255,255,0.04);
      overflow: hidden;
    }
    
    .seismo-container canvas {
      display: block;
      width: 100%;
      height: 100%;
    }
    
    /* Grid overlay */
    .grid-overlay {
      position: absolute;
      top: 0; left: 0; right: 0; bottom: 0;
      pointer-events: none;
      background-image: 
        linear-gradient(rgba(255,255,255,0.02) 1px, transparent 1px),
        linear-gradient(90deg, rgba(255,255,255,0.02) 1px, transparent 1px);
      background-size: 40px 40px;
    }
    
    .center-line {
      position: absolute;
      left: 0; right: 0;
      top: 50%;
      height: 1px;
      background: linear-gradient(90deg, transparent, rgba(255,255,255,0.1), transparent);
    }
    
    /* Info Cards Grid */
    .info-grid {
      display: grid;
      grid-template-columns: repeat(2, 1fr);
      gap: 24px;
    }
    
    .info-card {
      background: rgba(26,34,54,0.5);
      backdrop-filter: blur(20px);
      border: 1px solid var(--line);
      border-radius: 20px;
      padding: 24px;
      transition: all 0.3s ease;
    }
    
    .info-card:hover {
      border-color: rgba(255,255,255,0.1);
      transform: translateY(-4px);
      box-shadow: var(--shadow);
    }
    
    .info-card-header {
      display: flex;
      align-items: center;
      gap: 12px;
      margin-bottom: 16px;
    }
    
    .info-icon {
      width: 44px;
      height: 44px;
      border-radius: 12px;
      display: flex;
      align-items: center;
      justify-content: center;
      font-size: 20px;
    }
    
    .info-icon.load { background: rgba(249,115,22,0.15); color: var(--accent); }
    .info-icon.location { background: rgba(59,130,246,0.15); color: var(--blue); }
    .info-icon.time { background: rgba(16,185,129,0.15); color: var(--green); }
    
    .info-card-title {
      font-size: 12px;
      font-weight: 700;
      text-transform: uppercase;
      letter-spacing: 0.1em;
      color: var(--muted);
    }
    
    .info-card-value {
      font-size: 32px;
      font-weight: 800;
      line-height: 1.1;
      margin-bottom: 4px;
    }
    
    .info-card-desc {
      font-size: 13px;
      color: var(--muted);
      line-height: 1.5;
    }
    
    /* Progress Bar */
    .progress-section {
      margin-top: 16px;
      padding-top: 16px;
      border-top: 1px solid var(--line);
    }
    
    .progress-label {
      display: flex;
      justify-content: space-between;
      font-size: 12px;
      color: var(--muted);
      margin-bottom: 8px;
    }
    
    .progress-bar {
      height: 6px;
      background: rgba(255,255,255,0.05);
      border-radius: 3px;
      overflow: hidden;
    }
    
    .progress-fill {
      height: 100%;
      border-radius: 3px;
      transition: width 0.5s ease, background 0.3s ease;
    }
    
    /* Footer */
    .footer {
      text-align: center;
      padding: 20px;
      color: var(--muted);
      font-size: 12px;
      opacity: 0.6;
    }
    
    /* Responsive */
    @media (max-width: 1024px) {
      .info-grid { grid-template-columns: 1fr; }
    }
    
    @media (max-width: 640px) {
      .seismo-heading { gap: 8px; }
      .seismo-brand { font-size: clamp(20px, 8vw, 30px); }
      .seismo-title { font-size: clamp(18px, 6vw, 26px); }
      .seismo-container { height: 240px; }
      .paper-wrap {
        width: min(1200px, 92vw);
        transform: rotateZ(-9deg) rotateX(13deg) rotateY(-4deg);
      }
    }
    
    /* Reduced motion */
    @media (prefers-reduced-motion: reduce) {
      .orb, .info-card {
        animation: none;
        transition: none;
      }
    }
    /* Yeni Ağırlık Animasyonu Stilleri */
    .stage {
      width: 100%;
      height: 100%;
      display: grid;
      place-items: center;
      perspective: 1400px;
    }
    
    .paper-wrap {
      position: relative;
      width: min(1100px, 92vw);
      aspect-ratio: 16 / 9;
      transform: rotateZ(-3deg);
      transform-origin: center center;
      filter: drop-shadow(0 28px 42px rgba(0, 0, 0, 0.34));
    }
    
    canvas {
      width: 100%;
      height: 100%;
      display: block;
      border-radius: 8px;
      background: var(--paper, #f6f4ef);
      box-shadow: inset 0 0 0 1px rgba(255,255,255,0.35),
                  inset 0 0 120px rgba(0,0,0,0.05);
    }

    .sensor-overlay {
      position: absolute;
      inset: 0;
      pointer-events: none;
      z-index: 2;
    }

    .tip-popup {
      position: absolute;
      left: 0;
      top: 0;
      min-width: 76px;
      padding: 8px 12px 9px;
      border-radius: 8px;
      border: 1px solid rgba(249, 115, 22, 0.62);
      background:
        linear-gradient(135deg, rgba(127, 29, 29, 0.94), rgba(10, 14, 26, 0.94) 58%),
        repeating-linear-gradient(135deg, rgba(249,115,22,0.16) 0 6px, transparent 6px 12px);
      color: #fff7ed;
      font-size: 13px;
      font-weight: 800;
      line-height: 1;
      text-align: center;
      box-shadow: 0 14px 34px rgba(127,29,29,0.38), 0 0 0 1px rgba(255,255,255,0.06);
      backdrop-filter: blur(8px);
      transform: translate(-9999px, -9999px);
      will-change: transform;
      white-space: nowrap;
    }

    .tip-popup::after {
      content: "";
      position: absolute;
      left: 50%;
      bottom: -6px;
      width: 10px;
      height: 10px;
      background: inherit;
      border-right: 1px solid rgba(255,255,255,0.16);
      border-bottom: 1px solid rgba(255,255,255,0.16);
      transform: translateX(-50%) rotate(45deg);
    }

    .tip-popup.is-alarm {
      border-color: rgba(248, 113, 113, 0.95);
      background: linear-gradient(135deg, rgba(185, 28, 28, 0.97), rgba(24, 24, 27, 0.96));
      color: #fff7ed;
      animation: quakePulse 0.65s infinite;
    }

    .tip-popup.is-stale {
      border-color: rgba(148, 163, 184, 0.28);
      background: rgba(15, 23, 42, 0.72);
      color: var(--muted);
      font-weight: 700;
    }

    @keyframes quakePulse {
      0%, 100% { box-shadow: 0 14px 34px rgba(127,29,29,0.38), 0 0 0 1px rgba(255,255,255,0.06); }
      50% { box-shadow: 0 18px 42px rgba(239,68,68,0.62), 0 0 0 2px rgba(249,115,22,0.36); }
    }

    .alert-sent-modal {
      position: fixed;
      inset: 0;
      display: grid;
      place-items: center;
      padding: 24px;
      background: rgba(2, 6, 23, 0.72);
      backdrop-filter: blur(5px);
      z-index: 50;
      opacity: 0;
      pointer-events: none;
      transition: opacity 0.22s ease;
    }

    .alert-sent-modal.is-visible {
      opacity: 1;
      pointer-events: auto;
    }

    .alert-sent-panel {
      width: min(560px, 92vw);
      border: 2px solid rgba(248, 113, 113, 0.92);
      border-radius: 8px;
      padding: 28px 22px;
      background:
        linear-gradient(135deg, rgba(127, 29, 29, 0.98), rgba(15, 23, 42, 0.98)),
        repeating-linear-gradient(45deg, rgba(249,115,22,0.22) 0 10px, transparent 10px 20px);
      box-shadow: 0 26px 70px rgba(127, 29, 29, 0.54), inset 0 0 0 1px rgba(255,255,255,0.12);
      text-align: center;
      position: relative;
      overflow: hidden;
    }

    .alert-sent-modal.is-visible .alert-sent-panel {
      animation: emergencyShake 0.72s infinite;
    }

    .alert-sent-panel::before {
      content: "";
      position: absolute;
      left: -10%;
      right: -10%;
      top: 48%;
      height: 44px;
      background:
        linear-gradient(90deg, transparent 0 7%, #fff7ed 7% 9%, transparent 9% 15%, #fff7ed 15% 18%, transparent 18% 28%, #fff7ed 28% 31%, transparent 31% 100%);
      opacity: 0.13;
      transform: skewY(-5deg);
    }

    .alert-sent-title {
      position: relative;
      font-size: clamp(28px, 6vw, 48px);
      font-weight: 900;
      line-height: 1.02;
      letter-spacing: 0;
      color: #fff7ed;
      text-transform: uppercase;
    }

    .alert-sent-subtitle {
      position: relative;
      margin-top: 12px;
      color: #fed7aa;
      font-size: 15px;
      font-weight: 800;
      text-transform: uppercase;
    }

    @keyframes emergencyShake {
      0%, 100% { transform: translate3d(0, 0, 0); }
      18% { transform: translate3d(-3px, 2px, 0); }
      36% { transform: translate3d(4px, -2px, 0); }
      54% { transform: translate3d(-2px, -1px, 0); }
      72% { transform: translate3d(3px, 1px, 0); }
    }
    
  </style>
</head>
<body>
  <!-- Animated Background Orbs -->
  <div class="orb orb-1"></div>
  <div class="orb orb-2"></div>
  <div class="orb orb-3"></div>
  <div class="alert-sent-modal" id="alertSentModal" aria-live="assertive" aria-hidden="true">
    <div class="alert-sent-panel">
      <div class="alert-sent-title">ACİL DURUM BİLDİRİM MESAJI GÖNDERİLDİ</div>
      <div class="alert-sent-subtitle">Göçük alarmı kayıt altına alındı</div>
    </div>
  </div>
  
  <div class="app">
    <!-- Main Content -->
    <main class="main-content">
      
      <!-- Seismograph Section -->
      <section class="seismo-section">
        <div class="seismo-header">
          <div class="seismo-heading">
            <div class="seismo-brand">DUDULLU AMANETOĞLU AİHL</div>
            <div class="seismo-title">Göçük İzleme ve Acil Durum Bildirim Servisi</div>
          </div>
          <div class="seismo-status" id="seismoStatus">
            <span>●</span>
            <span id="statusText">Bekleniyor</span>
          </div>
        </div>
        
        <div class="seismo-container" style="position: relative; overflow: hidden;">
          <div class="stage">
            <div class="paper-wrap">
              <canvas id="seismoCanvas"></canvas>
              <div class="sensor-overlay" aria-hidden="true">
                <div id="tipPopup" class="tip-popup">Veri bekleniyor</div>
              </div>
            </div>
          </div>
        </div>
        
      </section>
      
      <!-- Info Cards -->
      <div class="info-grid">
        <!-- Location Card -->
        <div class="info-card">
          <div class="info-card-header">
            <div class="info-icon location">
              <svg width="24" height="24" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2">
                <path d="M21 10c0 7-9 13-9 13s-9-6-9-13a9 9 0 0 1 18 0z"></path>
                <circle cx="12" cy="10" r="3"></circle>
              </svg>
            </div>
            <div>
              <div class="info-card-title">Konum Bilgisi</div>
              <div class="info-card-value" id="coordValue">--</div>
              <div class="info-card-desc" id="cityValue">İstanbul / Türkiye</div>
            </div>
          </div>
          <div class="progress-section">
            <div class="progress-label">
              <span>GPS Verisi</span>
              <span id="gpsValid">Bekleniyor</span>
            </div>
            <div class="progress-bar">
              <div class="progress-fill" id="gpsProgress" style="width: 0%; background: var(--muted);"></div>
            </div>
          </div>
        </div>
        
        <!-- Time Card -->
        <div class="info-card">
          <div class="info-card-header">
            <div class="info-icon time">
              <svg width="24" height="24" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2">
                <circle cx="12" cy="12" r="10"></circle>
                <polyline points="12 6 12 12 16 14"></polyline>
              </svg>
            </div>
            <div>
              <div class="info-card-title">Sistem Saati</div>
              <div class="info-card-value" id="timeValue">--:--:--</div>
              <div class="info-card-desc" id="dateValue">--.--.----</div>
            </div>
          </div>
          <div class="progress-section">
            <div class="progress-label">
              <span>Son Güncelleme</span>
              <span id="lastUpdate">--</span>
            </div>
            <div class="progress-bar">
              <div class="progress-fill" id="updateProgress" style="width: 100%; background: var(--green);"></div>
            </div>
          </div>
        </div>
        
      </div>
    </main>
    
    <!-- Footer -->
    <footer class="footer">
      DUDULLU AMANETOĞLU AİHL - Göçük İzleme ve Acil Durum Bildirim Servisi
    </footer>
  </div>
  
  <script>
    // ========== YENİ AĞIRLIK ANIMASYONU ==========
    const canvas = document.getElementById("seismoCanvas");
    const ctx = canvas.getContext("2d");
    const tipPopup = document.getElementById("tipPopup");
    const alertSentModal = document.getElementById("alertSentModal");

    // Canvas boyutlandırma
    let W = 0, H = 0;
    const DPR = Math.min(window.devicePixelRatio || 1, 2);
    function resize() {
      const rect = canvas.getBoundingClientRect();
      W = Math.max(320, Math.floor(rect.width));
      H = Math.max(180, Math.floor(rect.height));
      canvas.width = Math.floor(W * DPR);
      canvas.height = Math.floor(H * DPR);
      ctx.setTransform(DPR, 0, 0, DPR, 0, 0);
    }
    window.addEventListener("resize", resize);
    resize();

    // Yardımcı fonksiyonlar
    function clamp(v, min, max) { return Math.max(min, Math.min(max, v)); }
    function lerp(a, b, t) { return a + (b - a) * t; }
    function desktopLiftPx() { return window.innerWidth > 640 ? 132 : 0; } // 2 küçük kare

    // Animasyon durumu
    const state = {
      time: 0, gridOffset: 0, paperSpeed: 140, sampleSpacing: 3,
      points: [], sampleCarry: 0,
      tipX: () => W * 0.79,
      rawWeight: 0, filteredWeight: 0, previousFilteredWeight: 0,
      weightVelocity: 0, lastSensorAt: 0,
      weightValid: false, sampleAgeMs: Infinity, sensorIntervalMs: 500, uiRefreshMs: 500,
      popupX: 0, popupY: 0, popupDisplayWeight: 0, popupReady: false,
      minWeight: 0, maxWeight: 15, thresholdKg: 10,
      smoothing: 0.16, velocitySmoothing: 0.20,
      baselineY: () => (H * 0.62) - desktopLiftPx(), traceRange: () => H * 0.34,
      connected: false
    };

    // Dışarıdan çağrılacak fonksiyon
    window.updateSensorValue = function(value) {
      const numeric = Number(value);
      if (!Number.isFinite(numeric)) return;
      state.rawWeight = numeric;
      state.lastSensorAt = performance.now();
      state.weightValid = true;
      state.connected = true;

      // Deprem durumu UI güncelle (mevcut seismoStatus)
      const thresholdKg = state.thresholdKg;
      const seismoStatus = document.getElementById('seismoStatus');
      const statusText = document.getElementById('statusText');
      if (seismoStatus && statusText) {
        if (numeric >= thresholdKg) {
          seismoStatus.classList.add('alarm');
          statusText.textContent = numeric >= thresholdKg * 1.5 ? 'ACİL DURUM!' : 'EŞİK ÜSTÜ';
        } else {
          seismoStatus.classList.remove('alarm');
          statusText.textContent = 'İzleme Aktif';
        }
      }
    };

    // Konfigürasyon
    window.configureSensorRange = function(minWeight, maxWeight) {
      if (Number.isFinite(minWeight)) state.minWeight = minWeight;
      if (Number.isFinite(maxWeight)) state.maxWeight = maxWeight;
    };

    function normalizedWeight(weight) {
      const span = Math.max(1, state.maxWeight - state.minWeight);
      return clamp((weight - state.minWeight) / span, 0, 1);
    }

    function getTargetYFromWeight(weight) {
      const n = normalizedWeight(weight);
      const top = state.baselineY() - state.traceRange();
      const bottom = state.baselineY();
      return lerp(bottom, top, n);
    }

    function updateSensorModel(dt) {
      const target = state.rawWeight;
      const prevFiltered = state.filteredWeight;
      state.filteredWeight = lerp(state.filteredWeight, target,
        1 - Math.exp(-dt / Math.max(0.001, state.smoothing)));
      const instantVelocity = (state.filteredWeight - prevFiltered) / Math.max(dt, 0.0001);
      state.weightVelocity = lerp(state.weightVelocity, instantVelocity,
        1 - Math.exp(-dt / Math.max(0.001, state.velocitySmoothing)));
      state.previousFilteredWeight = prevFiltered;
    }

    function generateTraceY(dt) {
      const baseY = getTargetYFromWeight(state.filteredWeight);
      const loadFactor = normalizedWeight(state.filteredWeight);
      const changeMagnitude = Math.abs(state.weightVelocity);
      const impulse = Math.sin(state.time * 38) * clamp(changeMagnitude * 0.0032, 0, 28) +
        Math.sin(state.time * 71 + 0.8) * clamp(changeMagnitude * 0.0018, 0, 12) +
        Math.sin(state.time * 11 + 0.4) * (1.2 + loadFactor * 7.0);
      const microNoise = Math.sin(state.time * 17.7) * 0.8 +
        Math.sin(state.time * 33.3 + 1.1) * 0.5 +
        Math.sin(state.time * 61.2 + 0.4) * 0.25;
      const idleNoise = state.connected ? 0.7 : 2.0;
      return clamp(baseY + impulse + microNoise * idleNoise, H * 0.14, H * 0.88);
    }

    function update(dt) {
      state.time += dt;
      updateSensorModel(dt);
      const dx = state.paperSpeed * dt;
      state.gridOffset += dx;
      for (const p of state.points) { p.x -= dx; }
      while (state.points.length && state.points[0].x < -30) { state.points.shift(); }
      state.sampleCarry += dx;
      while (state.sampleCarry >= state.sampleSpacing) {
        state.sampleCarry -= state.sampleSpacing;
        state.points.push({ x: state.tipX(), y: generateTraceY(dt) });
      }
    }

    function drawPaper() {
      ctx.fillStyle = "#f7f5ef";
      ctx.fillRect(0, 0, W, H);
      const paperShade = ctx.createLinearGradient(0, 0, 0, H);
      paperShade.addColorStop(0, "rgba(255,255,255,0.30)");
      paperShade.addColorStop(1, "rgba(0,0,0,0.03)");
      ctx.fillStyle = paperShade;
      ctx.fillRect(0, 0, W, H);
      // İnce doku
      for (let i = 0; i < 1200; i++) {
        const x = (i * 47.13) % W;
        const y = (i * 91.77) % H;
        const a = ((i % 7) / 7) * 0.025 + 0.01;
        ctx.fillStyle = `rgba(80, 70, 50, ${a})`;
        ctx.fillRect(x, y, 1, 1);
      }
      // Grid
      const small = 22, large = small * 4;
      const offsetSmall = -(state.gridOffset % small);
      const offsetLarge = -(state.gridOffset % large);
      ctx.lineWidth = 1;
      ctx.strokeStyle = "rgba(95, 170, 220, 0.16)";
      ctx.beginPath();
      for (let x = offsetSmall; x < W + small; x += small) {
        ctx.moveTo(x, 0); ctx.lineTo(x, H);
      }
      for (let y = 0; y < H + small; y += small) {
        ctx.moveTo(0, y); ctx.lineTo(W, y);
      }
      ctx.stroke();
      ctx.strokeStyle = "rgba(60, 145, 205, 0.32)";
      ctx.beginPath();
      for (let x = offsetLarge; x < W + large; x += large) {
        ctx.moveTo(x, 0); ctx.lineTo(x, H);
      }
      for (let y = 0; y < H + large; y += large) {
        ctx.moveTo(0, y); ctx.lineTo(W, y);
      }
      ctx.stroke();
      // Vignette
      const vignette = ctx.createRadialGradient(W*0.5, H*0.5, H*0.2, W*0.5, H*0.5, H*0.9);
      vignette.addColorStop(0, "rgba(0,0,0,0)");
      vignette.addColorStop(1, "rgba(0,0,0,0.12)");
      ctx.fillStyle = vignette;
      ctx.fillRect(0, 0, W, H);
    }

    function drawTrace() {
      if (state.points.length < 2) return;
      // Glow
      ctx.save();
      ctx.beginPath();
      ctx.moveTo(state.points[0].x, state.points[0].y);
      for (let i = 1; i < state.points.length; i++) ctx.lineTo(state.points[i].x, state.points[i].y);
      ctx.strokeStyle = "rgba(130, 0, 0, 0.10)";
      ctx.lineWidth = 8;
      ctx.lineCap = "round"; ctx.lineJoin = "round";
      ctx.filter = "blur(2px)";
      ctx.stroke();
      ctx.restore();
      // Main line
      ctx.save();
      ctx.beginPath();
      ctx.moveTo(state.points[0].x, state.points[0].y);
      for (let i = 1; i < state.points.length; i++) ctx.lineTo(state.points[i].x, state.points[i].y);
      const red = ctx.createLinearGradient(0, 0, 0, H);
      red.addColorStop(0, "rgba(175, 15, 15, 0.80)");
      red.addColorStop(0.55, "rgba(160, 8, 8, 0.96)");
      red.addColorStop(1, "rgba(120, 0, 0, 0.82)");
      ctx.strokeStyle = red;
      ctx.lineWidth = 2.8 + normalizedWeight(state.filteredWeight) * 1.8;
      ctx.lineCap = "round"; ctx.lineJoin = "round";
      ctx.shadowColor = "rgba(120,0,0,0.18)"; ctx.shadowBlur = 4;
      ctx.stroke();
      ctx.restore();
      // Last point ink
      const last = state.points[state.points.length - 1];
      const ink = ctx.createRadialGradient(last.x, last.y, 0, last.x, last.y, 15);
      ink.addColorStop(0, "rgba(200, 20, 20, 0.20)");
      ink.addColorStop(1, "rgba(200, 20, 20, 0)");
      ctx.fillStyle = ink;
      ctx.beginPath(); ctx.arc(last.x, last.y, 15, 0, Math.PI * 2); ctx.fill();
    }

    function drawNeedle() {
      const tip = state.points.length ? state.points[state.points.length - 1] : 
        { x: state.tipX(), y: state.baselineY() };
      ctx.save();
      ctx.fillStyle = "rgba(0,0,0,0.12)";
      ctx.beginPath(); ctx.ellipse(tip.x + 8, tip.y + 7, 22, 8, -0.5, 0, Math.PI * 2); ctx.fill();
      const armGradient = ctx.createLinearGradient(W*0.93, H*0.02, tip.x - 10, tip.y);
      armGradient.addColorStop(0, "#1d2228"); armGradient.addColorStop(0.2, "#a1a8af");
      armGradient.addColorStop(0.35, "#eef2f5"); armGradient.addColorStop(0.55, "#6c747d");
      armGradient.addColorStop(0.8, "#d7dce1"); armGradient.addColorStop(1, "#454d56");
      ctx.strokeStyle = armGradient; ctx.lineWidth = 17; ctx.lineCap = "round";
      ctx.beginPath(); ctx.moveTo(W*0.93, H*0.02);
      ctx.quadraticCurveTo(W*0.885, H*0.12, W*0.86, H*0.27);
      ctx.quadraticCurveTo(W*0.84, H*0.42, tip.x + 18, tip.y - 35);
      ctx.stroke();
      ctx.strokeStyle = "rgba(255,255,255,0.50)"; ctx.lineWidth = 3;
      ctx.beginPath(); ctx.moveTo(W*0.925, H*0.03);
      ctx.quadraticCurveTo(W*0.878, H*0.12, W*0.855, H*0.27);
      ctx.quadraticCurveTo(W*0.835, H*0.42, tip.x + 12, tip.y - 35);
      ctx.stroke();
      const nibGradient = ctx.createLinearGradient(tip.x + 10, tip.y - 30, tip.x, tip.y + 5);
      nibGradient.addColorStop(0, "#d9dfe4"); nibGradient.addColorStop(0.5, "#8f98a0"); nibGradient.addColorStop(1, "#2e3640");
      ctx.fillStyle = nibGradient;
      ctx.beginPath(); ctx.moveTo(tip.x + 16, tip.y - 38); ctx.lineTo(tip.x + 3, tip.y - 2);
      ctx.lineTo(tip.x - 1, tip.y + 4); ctx.lineTo(tip.x + 9, tip.y - 40); ctx.closePath(); ctx.fill();
      ctx.fillStyle = "rgba(90,0,0,0.35)";
      ctx.beginPath(); ctx.arc(tip.x, tip.y, 1.5, 0, Math.PI * 2); ctx.fill();
      ctx.restore();
    }

    function popupLeftOffset() {
      return window.innerWidth > 640 ? 92 : 74;
    }

    function syncTipPopup() {
      if (!tipPopup || W <= 0 || H <= 0) return;

      const localAgeMs = performance.now() - state.lastSensorAt;
      const sampleAgeMs = Number.isFinite(state.sampleAgeMs)
        ? state.sampleAgeMs + Math.max(0, localAgeMs)
        : localAgeMs;
      const staleLimitMs = Math.max(3500, state.sensorIntervalMs * 1.8);
      const stale = !state.connected || !state.weightValid || sampleAgeMs > staleLimitMs;
      const alarm = !stale && state.rawWeight >= state.thresholdKg;

      state.popupDisplayWeight = lerp(state.popupDisplayWeight, state.rawWeight, 0.14);
      const displayWeight = state.popupReady ? state.popupDisplayWeight : state.rawWeight;
      tipPopup.textContent = stale ? "Veri bekleniyor" : `${displayWeight.toFixed(2)} kg`;
      tipPopup.classList.toggle("is-stale", stale);
      tipPopup.classList.toggle("is-alarm", alarm);

      const halfWidth = Math.max(52, (tipPopup.offsetWidth / 2) + 8);
      const popupHeight = Math.max(30, tipPopup.offsetHeight + 10);
      const stableY = getTargetYFromWeight(state.filteredWeight);
      const targetX = clamp(state.tipX() - popupLeftOffset(), halfWidth, W - halfWidth);
      const targetY = clamp(stableY - 56, popupHeight, H - 10);

      if (!state.popupReady) {
        state.popupX = targetX;
        state.popupY = targetY;
        state.popupDisplayWeight = state.rawWeight;
        state.popupReady = true;
      } else {
        state.popupX = lerp(state.popupX, targetX, 0.10);
        state.popupY = lerp(state.popupY, targetY, 0.10);
      }

      const x = Math.round(state.popupX);
      const y = Math.round(state.popupY);
      tipPopup.style.transform = `translate(${x}px, ${y}px) translate(-50%, -100%)`;
    }

    function render() { drawPaper(); drawTrace(); drawNeedle(); syncTipPopup(); }

    let lastTime = performance.now();
    function loop(now) {
      const dt = Math.min((now - lastTime) / 1000, 0.033);
      lastTime = now;
      update(dt);
      render();
      lastRafTick = now;
      requestAnimationFrame(loop);
    }

    // Başlangıç çizgisi
    state.rawWeight = 0; state.filteredWeight = 0;
    for (let i = 0; i < 260; i++) {
      state.time += 0.01;
      state.points.push({ x: state.tipX() - (260 - i) * state.sampleSpacing, y: getTargetYFromWeight(0) });
    }
    render();
    let lastRafTick = performance.now();
    requestAnimationFrame(loop);

    // requestAnimationFrame bazı ortamlarda durursa yedek çizim döngüsü.
    setInterval(() => {
      const now = performance.now();
      if (now - lastRafTick > 300) {
        const dt = Math.min((now - lastTime) / 1000, 0.05);
        lastTime = now;
        update(dt);
        render();
      }
    }, 120);

    // ========== CANLI API POLLING ==========
    const ui = {
      coordValue: document.getElementById("coordValue"),
      cityValue: document.getElementById("cityValue"),
      gpsValid: document.getElementById("gpsValid"),
      gpsProgress: document.getElementById("gpsProgress"),
      timeValue: document.getElementById("timeValue"),
      dateValue: document.getElementById("dateValue"),
      lastUpdate: document.getElementById("lastUpdate"),
      updateProgress: document.getElementById("updateProgress"),
      statusText: document.getElementById("statusText"),
      seismoStatus: document.getElementById("seismoStatus")
    };

    function updateAlertSentModal(isVisible) {
      if (!alertSentModal) return;
      alertSentModal.classList.toggle("is-visible", isVisible);
      alertSentModal.setAttribute("aria-hidden", isVisible ? "false" : "true");
    }

    function applyApiState(data) {
      if (Number.isFinite(Number(data.threshold_kg)) && Number(data.threshold_kg) > 0) {
        state.thresholdKg = Number(data.threshold_kg);
        state.maxWeight = Math.max(5, state.thresholdKg);
      }
      if (Number.isFinite(Number(data.sample_age_ms))) {
        state.sampleAgeMs = Math.max(0, Number(data.sample_age_ms));
      }
      if (Number.isFinite(Number(data.sensor_interval_ms)) && Number(data.sensor_interval_ms) > 0) {
        state.sensorIntervalMs = Number(data.sensor_interval_ms);
      }
      if (Number.isFinite(Number(data.ui_refresh_ms)) && Number(data.ui_refresh_ms) > 0) {
        state.uiRefreshMs = Number(data.ui_refresh_ms);
      }
      const browserNow = new Date();
      const timeText = (data.time_text && data.time_text !== "--:--:--")
        ? data.time_text
        : browserNow.toLocaleTimeString("tr-TR", { hour12: false });
      const dateText = (data.date_text && data.date_text !== "--.--.----")
        ? data.date_text
        : browserNow.toLocaleDateString("tr-TR");

      if (ui.coordValue) {
        ui.coordValue.textContent = (data.coord_text && data.coord_text !== "--")
          ? data.coord_text
          : "GPS bekleniyor";
      }
      if (ui.cityValue) ui.cityValue.textContent = `${data.city || "--"} / ${data.country || "--"}`;
      if (ui.timeValue) ui.timeValue.textContent = timeText;
      if (ui.dateValue) ui.dateValue.textContent = dateText;
      if (ui.lastUpdate) ui.lastUpdate.textContent = new Date().toLocaleTimeString("tr-TR");
      if (ui.updateProgress) ui.updateProgress.style.width = "100%";

      if (ui.gpsValid && ui.gpsProgress) {
        const gpsOk = Boolean(data.gps_valid);
        ui.gpsValid.textContent = gpsOk ? "Aktif" : "Bekleniyor";
        ui.gpsProgress.style.width = gpsOk ? "100%" : "15%";
        ui.gpsProgress.style.background = gpsOk ? "var(--green)" : "var(--muted)";
      }

      if (ui.seismoStatus && ui.statusText) {
        const alarm = Boolean(data.alarm_active);
        ui.seismoStatus.classList.toggle("alarm", alarm);
        ui.statusText.textContent = alarm ? "ACİL DURUM!" : (data.state_label || "İzleme Aktif");
      }

      updateAlertSentModal(Boolean(data.alert_message_sent));

      if (data.weight_valid && Number.isFinite(Number(data.load_kg))) {
        window.updateSensorValue(Number(data.load_kg));
      } else {
        state.connected = false;
        state.weightValid = false;
      }
    }

    async function pollState() {
      try {
        const res = await fetch("/api/state", { cache: "no-store" });
        if (!res.ok) throw new Error(`HTTP ${res.status}`);
        const data = await res.json();
        applyApiState(data);
      } catch (err) {
        console.error("Durum verisi alınamadı:", err);
        state.connected = false;
        state.weightValid = false;
        updateAlertSentModal(false);
      }
    }

    function schedulePoll() {
      const delay = clamp(Number(state.uiRefreshMs) || 500, 250, 3000);
      setTimeout(async () => {
        await pollState();
        schedulePoll();
      }, delay);
    }

    pollState().finally(schedulePoll);
  
  </script>
</body>
</html>
)rawliteral";

void setupWebServer() {
  webServer.on("/", HTTP_GET, []() {
    webServer.send_P(200, "text/html; charset=utf-8", DASHBOARD_HTML);
  });

  webServer.on("/api/state", HTTP_GET, []() {
    webServer.send(200, "application/json; charset=utf-8", buildDashboardJson());
  });

  webServer.on("/api/ping", HTTP_GET, []() {
    webServer.send(200, "text/plain; charset=utf-8", "ok");
  });

  // Tarayıcıların otomatik istediği dosyalar için fallback.
  webServer.onNotFound([]() {
    const String path = webServer.uri();

    // favicon isteğini sessizce karşıla.
    if (path == "/favicon.ico") {
      webServer.send(204);
      return;
    }

    // Diğer bilinmeyen yollar için sade 404 dön.
    webServer.send(404, "application/json; charset=utf-8", "{\"error\":\"not_found\"}");
  });

  webServer.begin();
  DEBUG_PRINTLN("Web paneli aktif.");
}

void serviceWebServer() {                        // Web sunucusundan gelen istemci isteklerini işler
  webServer.handleClient();
}

// =============================================================================
// Kurulum Fonksiyonu - Sistem başlangıç ayarlarını yapar (sadece bir kez çalışır)
// =============================================================================

void setup() {                                  // Sistem başlangıcı - donanımı ve alt sistemleri hazırlar
  Serial.begin(Timing::SERIAL_BAUD_RATE);       // Seri haberleşmeyi başlatır - 9600 baud hızında
  delay(100);                                   // 100 milisaniye bekler - donanımın açılması için
  
  // Telemetry sistemini başlat
  telemetryManager.begin(TELEMETRY_BAUD_RATE);  // 3 saniyelik telemetri yayını
  
  // Başlık bilgisini seri porta yazdırır - sistem başlatılıyor mesajı
  DEBUG_PRINTLN("\n========================================");
  DEBUG_PRINTLN("  Göçük Algılama Sistemi - Başlatılıyor");
  DEBUG_PRINTLN("========================================");
  
  MemoryUtils::printMemoryInfo();               // Bellek kullanım bilgilerini seri porta yazdırır
  
  // Watchdog zamanlayıcısını başlatır - sistem donmasına karşı koruma
  if (!watchdog.begin()) {
    DEBUG_PRINTLN("[WARNING] Watchdog başlatılamadı!");  // Watchdog başarısız olursa uyarı verir
  } else {
    DEBUG_PRINTLN("Watchdog aktif.");            // Watchdog başarılı olursa bilgi mesajı verir
  }
  
  healthMonitor.begin();                        // Sağlık izleyiciyi başlatır - sistem sağlığını takip etmeye başlar
  
  // Alt sistemleri başlatır - her biri başarısız olursa hata verir
  if (!initializeSensor()) {
    ErrorHandler::fatalError(ErrorCode::SENSOR_INIT_FAILED, "HX711");  // Sensör başarısızsa ölümcül hata
  }
  
  if (!initializeGPS()) {
    ErrorHandler::setError(ErrorCode::GPS_INIT_FAILED, "GPS", "GPS init failed - continuing");  // GPS başarısız olursa hata verir ama devam eder
    sysStatus.isGPSInitialized = false;        // GPS başlatılamamış olarak işaretler
  } else {
    sysStatus.isGPSInitialized = true;         // GPS başarılı olursa başlatılmış olarak işaretler
  }
  
  startWiFiConnection();                        // WiFi bağlantısını başlatır - ağa bağlanmaya çalışır
  setupWebServer();                              // Web panelini hazırlar - canlı arayüzü açar
  
  eqAnalysis.reset();                           // Deprem analizini sıfırlar - temiz başlangıç için
  lastSensorTime = millis();                    // Son sensör zamanını şu an olarak ayarlar
  
  stateMachine.transitionTo(SystemState::IDLE); // Durum makinesini IDLE durumuna geçirir - bekleme moduna geçer

  DEBUG_PRINTLN("Sistem başlatıldı. Durum: IDLE");  // Sistem başlatıldı mesajı verir
}

// =============================================================================
// Başlatma Fonksiyonları - Donanım ve alt sistemleri hazırlar
// =============================================================================

bool initializeSensor() {                         // HX711 yük sensörünü başlatır ve test eder
  // HX711 sensörünü başlatır - veri ve saat pinlerini ayarlar
  scale.begin(PinConfig::HX711_DOUT, PinConfig::HX711_SCK);
  // Sensörün ölçekleme faktörünü ayarlar - kalibrasyon için
  scale.set_scale(SensorConfig::HX711_CALIBRATION_FACTOR);
  scale.tare();                                // Sensörü sıfırlar - boş tartıyı 0 yapar
  
  // Sensörün yanıt verip vermediğini test eder - 5 örnek okuma alır
  float testReading = scale.get_units(5);
  if (isnan(testReading)) {                    // Eğer okuma NaN ise sensör yanıt vermemiş demektir
    DEBUG_PRINTLN("[ERROR] HX711 sensörü yanıt vermiyor!");  // Hata mesajı verir
    return false;                              // Başarısız olduğunu bildirir
  }
  
  DEBUG_PRINTLN("HX711 modülü başlatıldı.");   // Sensör başarılı olursa bilgi mesajı verir
  return true;                                 // Başarılı olduğunu bildirir
}

bool initializeGPS() {                            // GPS modülünü I2C üzerinden başlatır
  // GPS modülünü I2C adresi 0x2F ile başlatır
  if (!myGPS.begin(0x2F)) {
    DEBUG_PRINTLN("[ERROR] GPS I2C bağlantısı başarısız!");  // Bağlantı başarısız olursa hata verir
    return false;                              // Başarısız olduğunu bildirir
  }
  DEBUG_PRINTLN("GPS modülü başlatıldı.");     // GPS başarılı olursa bilgi mesajı verir
  return true;                                 // Başarılı olduğunu bildirir
}

static uint8_t wifiRetryCount = 0;             // WiFi yeniden bağlanma sayacı
static bool wifiFallbackApActive = false;      // Fallback AP açık mı
static bool mdnsActive = false;                // mDNS servisi aktif mi

static void stopMdnsService() {                // mDNS servisini durdurur
  if (!mdnsActive) return;

  MDNS.end();
  mdnsActive = false;
  DEBUG_PRINTLN("[mDNS] Servis durduruldu.");
}

static void startMdnsService() {               // mDNS servisini başlatır
  if (!WebConfig::ENABLE_MDNS || mdnsActive) return;
  if (WiFi.status() != WL_CONNECTED) return;

  if (MDNS.begin(WebConfig::MDNS_HOSTNAME)) {
    MDNS.addService("http", "tcp", 80);
    mdnsActive = true;

    DEBUG_PRINT("[mDNS] Adres: http://");
    DEBUG_PRINT(WebConfig::MDNS_HOSTNAME);
    DEBUG_PRINTLN(".local");
  } else {
    DEBUG_PRINTLN("[mDNS] Baslatma basarisiz.");
  }
}

static unsigned long calculateReconnectIntervalMs(uint8_t retryCount) {  // Exponential backoff ile yeniden deneme aralığı hesaplar
  unsigned long interval = SystemConfig::WIFI_RECONNECT_BASE_INTERVAL_MS;

  for (uint8_t i = 1; i < retryCount; ++i) {
    if (interval >= (SystemConfig::WIFI_RECONNECT_MAX_INTERVAL_MS / 2)) {
      interval = SystemConfig::WIFI_RECONNECT_MAX_INTERVAL_MS;
      break;
    }
    interval *= 2;
  }

  if (interval > SystemConfig::WIFI_RECONNECT_MAX_INTERVAL_MS) {
    interval = SystemConfig::WIFI_RECONNECT_MAX_INTERVAL_MS;
  }

  return interval;
}

static void ensureFallbackAP() {                // STA bağlantısı yokken panele erişim için AP fallback açar
  if (!SystemConfig::ENABLE_WIFI_AP_FALLBACK || wifiFallbackApActive) return;

  WiFi.mode(WIFI_AP_STA);
  if (WiFi.softAP(SystemConfig::WIFI_AP_FALLBACK_SSID, SystemConfig::WIFI_AP_FALLBACK_PASS)) {
    wifiFallbackApActive = true;
    DEBUG_PRINTLN("[WiFi] Fallback AP aktif edildi.");
    DEBUG_PRINT("[WiFi] AP SSID: ");
    DEBUG_PRINTLN(SystemConfig::WIFI_AP_FALLBACK_SSID);
    DEBUG_PRINT("[WiFi] AP IP: ");
    DEBUG_PRINTLN(WiFi.softAPIP().toString().c_str());
  } else {
    DEBUG_PRINTLN("[WiFi] Fallback AP acilamadi.");
  }
}

void startWiFiConnection() {                     // WiFi bağlantısını başlatır - arka planda bağlanır
  // Zaten bağlıysa veya bağlanıyorsa işlemi sonlandırır
  if (sysStatus.isWiFiConnected || sysStatus.isWiFiConnecting) return;
  
  // WiFi bilgileri ayarlanmamışsa bağlantıyı atlar
  if (strlen(WIFI_SSID) == 0 || strlen(WIFI_PASS) == 0) {
    DEBUG_PRINTLN("[WARNING] WiFi bilgileri ayarlanmamış; bağlantı atlandı.");  // Uyarı mesajı verir
    return;                                   // Fonksiyondan çıkar
  }
  
  DEBUG_PRINTLN("WiFi bağlantısı arka planda başlatılıyor...");  // Bağlantı başlatılıyor mesajı
  WiFi.persistent(false);                       // Kimlik bilgilerinin flaşa sık yazılmasını önler
  WiFi.setAutoReconnect(true);                  // Kopma sonrası otomatik yeniden bağlanmayı açar
  WiFi.setHostname(WebConfig::MDNS_HOSTNAME);   // DHCP tarafında da aynı cihaz adıyla görünmesini sağlar
  WiFi.mode(wifiFallbackApActive ? WIFI_AP_STA : WIFI_STA);  // Fallback açıksa AP+STA, değilse STA
  WiFi.disconnect(false, true);                 // Eski/yarım kalmış bağlantı durumunu temizler
  delay(50);                                    // Sürücüye kısa toparlanma süresi ver
  WiFi.begin(WIFI_SSID, WIFI_PASS);             // WiFi bağlantısını başlatır - SSID ve şifre ile
  sysStatus.isWiFiConnecting = true;            // Bağlanıyor olarak işaretler
  sysStatus.wifiConnectStartTime = millis();    // Başlangıç zamanını kaydeder
}

// =============================================================================
// WiFi Hizmeti - Bağlantı durumunu izler ve yönetir
// =============================================================================

void serviceWiFi() {                               // WiFi durumunu izler ve bağlantıyı yönetir
  wl_status_t status = WiFi.status();           // Mevcut WiFi durumunu alır
  
  if (status == WL_CONNECTED) {                 // Eğer WiFi bağlıysa
    if (!sysStatus.isWiFiConnected) {           // Henüz bağlı olarak işaretlenmemişse
      sysStatus.isWiFiConnected = true;         // Bağlı olarak işaretler
      sysStatus.isWiFiConnecting = false;       // Bağlanıyor olarak işareti kaldırır
      wifiRetryCount = 0;                      // Başarılı bağlantıda sayacı sıfırla
      wifiReconnectTimer.setInterval(SystemConfig::WIFI_RECONNECT_BASE_INTERVAL_MS);
      wifiReconnectTimer.reset();
      sysStatus.wifiConnectStartTime = 0;
      eventQueue.push(EventType::WIFI_CONNECTED); // Bağlantı olayını kuyruğa ekler
      DEBUG_PRINTLN("WiFi bağlantısı kuruldu."); // Bağlantı kuruldu mesajı verir
      DEBUG_PRINT("IP: ");                      // IP adresi etiketi
      DEBUG_PRINTLN(WiFi.localIP().toString().c_str());  // Yerel IP adresini seri porta yazdırır
      startMdnsService();                        // mDNS servisini başlatır
    }
    return;                                     // İşlemi sonlandırır
  }
  
  // Eğer daha önce bağlıysa ama artık bağlı değilse
  if (sysStatus.isWiFiConnected) {
    sysStatus.isWiFiConnected = false;          // Bağlı olarak işareti kaldırır
    sysStatus.isWiFiConnecting = false;          // Bağlanıyor işaretini de kaldır
    stopMdnsService();                           // Bağlantı kopunca mDNS servisini kapatır
    eventQueue.push(EventType::WIFI_DISCONNECTED); // Bağlantı kesildi olayını kuyruğa ekler
    DEBUG_PRINTLN("[WARNING] WiFi bağlantısı koptu!");
  }
  
  // Eğer bağlanıyor ama zaman aşımına uğradıysa
  if (sysStatus.isWiFiConnecting) {
    if (millis() - sysStatus.wifiConnectStartTime >= Timing::WIFI_CONNECTION_TIMEOUT_MS) {
      WiFi.disconnect(true);                    // WiFi bağlantısını keser ve yapılandırmayı temizler
      sysStatus.isWiFiConnecting = false;       // Bağlanıyor olarak işareti kaldırır
      sysStatus.wifiConnectStartTime = 0;      // Zamanlayıcıyı sıfırla
      unsigned long reconnectInterval = calculateReconnectIntervalMs(wifiRetryCount == 0 ? 1 : wifiRetryCount);
      wifiReconnectTimer.setInterval(reconnectInterval);
      wifiReconnectTimer.reset();
      ErrorHandler::setError(ErrorCode::WIFI_CONNECTION_FAILED, "WiFi", "Connection timeout");  // Zaman aşımı hatası
      DEBUG_PRINTLN("[ERROR] WiFi bağlantısı zaman aşımına uğradı! Yeniden denenecek...");  // Hata mesajı verir
    }
    return;                                     // İşlemi sonlandırır
  }
  
  if (!wifiReconnectTimer.shouldRun()) {       // Yeniden deneme aralığı dolmadıysa bekle
    return;
  }

  if (wifiRetryCount < SystemConfig::MAX_WIFI_RETRIES) {
    wifiRetryCount++;
    unsigned long reconnectInterval = calculateReconnectIntervalMs(wifiRetryCount);
    wifiReconnectTimer.setInterval(reconnectInterval);

    DEBUG_PRINT("[WiFi] Yeniden bağlanma denemesi: ");
    DEBUG_PRINT(wifiRetryCount);
    DEBUG_PRINT(" | Sonraki aralık: ");
    DEBUG_PRINT(reconnectInterval);
    DEBUG_PRINTLN(" ms");
  } else {
    ensureFallbackAP();
    wifiReconnectTimer.setInterval(SystemConfig::WIFI_RECONNECT_MAX_INTERVAL_MS);
    DEBUG_PRINTLN("[WARNING] Maksimum denemeye ulaşıldı. Cihaz yeniden başlatılmadan yeniden denemeye devam edilecek.");
  }

  startWiFiConnection();
}

// =============================================================================
// Sensör ve GPS Okuma - Veri toplama işlemleri
// =============================================================================

bool readSensorData() {                          // Sensörden ağırlık verilerini okur ve doğrular
  // Zamanlayıcı çalışmadıysa işlemi sonlandırır - 2 saniyelik aralık kontrolü
  if (!sensorTimer.shouldRun()) return false;
  
  float weightSum = 0;                          // Ağırlık toplamı - örnekler için
  int validSamples = 0;                         // Geçerli örnek sayısı - geçerli okumalar
  
  // HX711_READ_COUNT kadar örnek alır
  for (int i = 0; i < SensorConfig::HX711_READ_COUNT; i++) {
    float reading = scale.get_units(1);         // Sensörden bir okuma alır
    // Okuma geçerli mi kontrol eder - NaN değil ve min/max sınırları içinde mi
    // Negatif değerleri 0'a clamp et
    if (!isnan(reading)) {
      if (reading < 0.0f) reading = 0.0f;  // Negatif değerleri 0'a clamp et
      if (reading >= SensorConfig::MIN_VALID_WEIGHT_KG && 
          reading <= SensorConfig::MAX_VALID_WEIGHT_KG) {
        weightSum += reading;                     // Geçerli okumayı toplama ekler
        validSamples++;                           // Geçerli örnek sayısını artırır
      }
    }
    delay(10);                                  // 10 milisaniye bekler - sensörün stabil olması için
  }
  
  // Hiç geçerli örnek yoksa hata verir
  if (validSamples == 0) {
    ErrorHandler::setError(ErrorCode::SENSOR_DATA_INVALID, "HX711", "No valid samples");  // Geçersiz veri hatası
    currentReading.weightValid = false;         // Ağırlık verisinin geçersiz olduğunu işaretler
    return false;                               // Başarısız olduğunu bildirir
  }
  
  float avgWeight = weightSum / validSamples;   // Ortalama ağırlığı hesaplar
  currentReading.weight = avgWeight;            // Web panelinde gecikmeyi azaltmak için son geçerli ortalamayı kullan
  currentReading.weightValid = true;            // Ağırlık verisinin geçerli olduğunu işaretler
  lastWeightSampleTime = millis();              // Web arayüzünde veri tazeliğini göstermek için örnek zamanını kaydet
  stateMachine.setWeight(currentReading.weight); // Mevcut yükü web paneli ve alarm için senkronize eder
  
  // === ÇOK SEVIYELI DEPREM ALGILAMA (0 ve 1 sorununu çözümü) ===
  unsigned long now = millis();                 // Mevcut zamanı alır
  float deltaTime = (now - lastSensorTime) / 1000.0f;  // Geçen süreyi saniyeye çevirir
  if (deltaTime > 0) {                          // Süre pozitifse hesaplama yapar
    eqAnalysis.weightDelta = currentReading.weight - eqAnalysis.currentWeight;  // Ağırlık değişimini hesaplar
    eqAnalysis.rateOfChange = abs(eqAnalysis.weightDelta) / deltaTime;  // Değişim hızını kg/s olarak hesaplar
    
    // Durum makinesi mantığı - deprem algılama aşamaları
    switch (eqAnalysis.state) {
      case EarthquakeState::NONE:                // Henüz deprem algılanmamışsa
        if (currentReading.weight >= SensorConfig::WEIGHT_THRESHOLD_KG) {  // Eşik değerin üzerinde ise
          eqAnalysis.state = EarthquakeState::SUSPICIOUS;  // Şüpheli duruma geçer
          eqAnalysis.firstDetectTime = now;      // İlk tespit zamanını kaydeder
          eqAnalysis.stableCount = 0;            // Stabil sayacı sıfırlar
          DEBUG_PRINTLN("[SENSOR] Supheli göçük algilandi");  // Şüpheli deprem mesajı
        }
        break;
        
      case EarthquakeState::SUSPICIOUS:         // Şüpheli durumdaysa
        if (currentReading.weight < SensorConfig::WEIGHT_THRESHOLD_KG) {  // Eşik değerin altına düşerse
          eqAnalysis.state = EarthquakeState::NONE;  // Hiçbiri durumuna geri döner - yanlış alarm
          DEBUG_PRINTLN("[SENSOR] False alarm - normale donuldu");  // Yanlış alarm mesajı
        } else if ((now - eqAnalysis.firstDetectTime) >= 3000) {
          // Eşik üstü yük kesintisiz 3 sn sürdüyse alarma geç.
          eqAnalysis.state = EarthquakeState::CONFIRMED;
          eqAnalysis.confirmedWeight = currentReading.weight;
          DEBUG_PRINTLN("[SENSOR] Göçük onaylandi (3 sn esik ustu yuk)");
          eventQueue.push(EventType::EARTHQUAKE_CONFIRMED);
        }
        break;
        
      case EarthquakeState::DETECTED:           // Deprem tespit edilmişse
        // Ağırlık hala eşik üzerinde mi kontrol et
        if (currentReading.weight < SensorConfig::WEIGHT_THRESHOLD_KG) {
          eqAnalysis.state = EarthquakeState::NONE;  // Ağırlık düştüyse iptal et
          DEBUG_PRINTLN("[SENSOR] Agirlik esik altina dustu, onay iptal");
          break;
        }
        eqAnalysis.stableCount++;                // Stabil sayacı artırır
        if (eqAnalysis.stableCount >= SensorConfig::MIN_STABLE_READINGS) {  // Minimum stabil okumaya ulaşırsa
          eqAnalysis.state = EarthquakeState::CONFIRMED;  // Onaylanmış deprem olarak işaretler
          eqAnalysis.confirmedWeight = currentReading.weight; // Onay anı ağırlığını kaydet
          DEBUG_PRINTLN("[SENSOR] Göçük onaylandi!");  // Deprem onay mesajı
          eventQueue.push(EventType::EARTHQUAKE_CONFIRMED);  // Deprem onay olayını kuyruğa ekler
        }
        break;
        
      case EarthquakeState::CONFIRMED:          // Deprem onaylanmışsa
        // Zaten onaylanmış, alarm gönderildi
        if (currentReading.weight < SensorConfig::WEIGHT_THRESHOLD_KG * 0.5f) {  // Eşik değerin yarısının altına düşerse
          eqAnalysis.reset();  // Sıfırlar - normale dönülür
          DEBUG_PRINTLN("[SENSOR] Ağırlık yükü sifirlandi");  // Deprem sonu mesajı
        }
        break;
    }
    
    eqAnalysis.currentWeight = currentReading.weight;  // Mevcut ağırlığı analiz için kaydeder
    lastSensorTime = now;                             // Son sensör zamanını günceller
  }
  
  return true;                                       // Başarılı olduğunu bildirir
}

bool readGPSData() {                               // GPS modülünden konum ve zaman verilerini okur
  if (!sysStatus.isGPSInitialized) return false;     // GPS başlatılmamışsa işlemi sonlandırır
  
  myGPS.readGPS(RMC);                                // GPS'ten RMC formatında veri okur
  currentReading.latitude = myGPS.readLocationLat(); // Enlem bilgisini okur
  currentReading.longitude = myGPS.readLocationLng(); // Boylam bilgisini okur
  currentReading.day = myGPS.readDay();              // Gün bilgisini okur
  currentReading.month = myGPS.readMonth();          // Ay bilgisini okur
  currentReading.year = myGPS.readYear();            // Yıl bilgisini okur
  currentReading.hour = myGPS.readHour();            // Saat bilgisini okur
  currentReading.minute = myGPS.readMinute();        // Dakika bilgisini okur
  currentReading.second = myGPS.readSecond();        // Saniye bilgisini okur
  
   // GPS verilerini doğrular - koordinatların geçerli olup olmadığını kontrol eder
   if (isnan(currentReading.latitude) || isnan(currentReading.longitude)) {
     ErrorHandler::setError(ErrorCode::GPS_DATA_INVALID, "GPS", "Invalid coordinates (NaN)");  // Geçersiz koordinat hatası
     currentReading.gpsValid = false;                 // GPS verisinin geçersiz olduğunu işaretler
     return false;                                    // Başarısız olduğunu bildirir
   }
   
   // Koordinatların makul aralıkta olup olmadığını kontrol eder
   if (currentReading.latitude < -90.0 || currentReading.latitude > 90.0 ||
       currentReading.longitude < -180.0 || currentReading.longitude > 180.0) {
     ErrorHandler::setError(ErrorCode::GPS_DATA_INVALID, "GPS", "Coordinates out of range");  // Koordinat aralığı hatası
     currentReading.gpsValid = false;                 // GPS verisinin geçersiz olduğunu işaretler
     return false;                                    // Başarısız olduğunu bildirir
   }

   // 0,0 ve boş tarih/saat kombinasyonu tipik olarak fix yok anlamına gelir.
   if (currentReading.latitude == 0.0 && currentReading.longitude == 0.0 &&
       currentReading.day == 0 && currentReading.month == 0 && currentReading.year == 0) {
     ErrorHandler::setError(ErrorCode::GPS_DATA_INVALID, "GPS", "No valid GPS fix");
     currentReading.gpsValid = false;
     return false;
   }
   
   currentReading.gpsValid = true;                    // GPS verisinin geçerli olduğunu işaretler
  stateMachine.setLocation(currentReading.latitude, currentReading.longitude);  // Konumu senkronize eder
  stateMachine.setDateTime(currentReading.day, currentReading.month, currentReading.year,
                           currentReading.hour, currentReading.minute, currentReading.second);  // Zamanı senkronize eder
  return true;                                       // Başarılı olduğunu bildirir
}

// =============================================================================
// Alarm Sistemi - Acil durum bildirimleri gönderir
// =============================================================================

bool sendAlert(const SensorReading& data) {              // Acil durum WhatsApp mesajı gönderir
  if (!sysStatus.isWiFiConnected) {                  // WiFi bağlı değilse
    DEBUG_PRINTLN("[ERROR] WiFi bağlı değil - alert gönderilemiyor");  // Hata mesajı verir
    sysStatus.alertRetryCount++;                     // Yeniden deneme sayısını artırır
    return false;                                    // Başarısız olduğunu bildirir
  }

  if (strlen(ALERT_PHONE) == 0 || strlen(ALERT_API_KEY) == 0) {
    DEBUG_PRINTLN("[ERROR] Alert bilgileri ayarlanmamış - mesaj gönderilemiyor");
    sysStatus.alertRetryCount++;
    return false;
  }
  
  // Yığın tabanlı karakter dizisi - bellek tahsisini önlemek için
  char message[256];                                 // Mesaj için 256 baytlık tampon
      // Use confirmed weight if available, otherwise data.weight
    float alertWeight = (eqAnalysis.confirmedWeight > 0) ? eqAnalysis.confirmedWeight : data.weight;
    int msgLen = snprintf(message, sizeof(message),
    "🚨 DUDULLU AMANETOĞLU AAİHL GÖÇÜK İZLEME ACİL DURUM SERVİSİ 🚨\n"
    "🚨 GÖÇÜK UYARISI 🚨\n"                        // Mesaj başlığı
    "Konum: %.6f, %.6f\n"                           // Enlem ve boylam
    "Tarih: %02d/%02d/%04d\n"                       // Gün/Ay/Yıl formatında tarih
    "Saat: %02d:%02d:%02d\n"                        // Saat:Dakika:Saniye formatında saat
    "Sensöre binen yük: %.2f kg",                    // Sensöre binen yük bilgisi
    data.latitude, data.longitude,                   // GPS koordinatları
    data.day, data.month, data.year,                 // Tarih bilgileri
    data.hour, data.minute, data.second,             // Saat bilgileri
    alertWeight                                      // Ağırlık değeri
  );
  
  // Mesaj uzunluğu kontrolü - taşma ve negatif değerleri önler
  if (msgLen < 0 || msgLen >= (int)sizeof(message)) {
    ErrorHandler::setError(ErrorCode::ALERT_SEND_FAILED, "Alert", "Buffer overflow");  // Tampon taşması hatası
    sysStatus.alertRetryCount++;                     // Yeniden deneme sayısını artırır
    return false;                                    // Başarısız olduğunu bildirir
  }
  
  DEBUG_PRINTLN("WhatsApp mesajı gönderiliyor...");  // Mesaj gönderiliyor mesajı
  Callmebot.whatsappMessage(ALERT_PHONE, ALERT_API_KEY, message);  // WhatsApp mesajı gönderir
  
  // Callmebot.whatsappMessage void döndürür, başarılı varsayılır
  DEBUG_PRINTLN("Mesaj gönderildi (Callmebot void return).");  // Mesaj gönderildi mesajı
  sysStatus.alertRetryCount = 0;                     // Yeniden deneme sayısını sıfırlar
  return true;                                       // Başarılı olduğunu bildirir
}

// =============================================================================
// Watchdog ve Sağlık - Sistem donmasını önler ve sağlığı izler
// =============================================================================

void feedWatchdog() {                               // Watchdog'u besler - sistem donmasını önler
  watchdog.feed();                                   // Watchdog'u besler - zaman aşımını sıfırlar
  healthMonitor.update();                            // Sağlık izleyiciyi günceller
}

// =============================================================================
// Olay İşleme - Kuyruktaki olayları yürütür
// =============================================================================

void processEvents() {
  while (!eventQueue.isEmpty()) {                    // Kuyruk boş değilse döngüye devam eder
    Event* evt = eventQueue.peek();                  // Kuyruğun başındaki olayı alır (silerek değil)
    if (!evt) break;                                 // Olay yoksa döngüden çıkar
    
    switch (evt->type) {                             // Olay türüne göre işlem yapar
      case EventType::WEIGHT_THRESHOLD_EXCEEDED:     // Ağırlık eşiği aşıldığında
      case EventType::EARTHQUAKE_CONFIRMED:          // Deprem onaylandığında
        if (stateMachine.isIdle()) {                 // Sistem IDLE durumdaysa
          if (sysStatus.isGPSInitialized) {          // GPS başlatılmışsa
            readGPSData();                           // GPS verilerini okur
          }
          stateMachine.setWeight(currentReading.weight);  // Durum makinesine ağırlığı ayarlar
          if (currentReading.gpsValid) {             // GPS verisi geçerliyse
            stateMachine.setLocation(currentReading.latitude, currentReading.longitude);  // Konumu ayarlar
            stateMachine.setDateTime(currentReading.day, currentReading.month, currentReading.year,
                                     currentReading.hour, currentReading.minute, currentReading.second);  // Tarihi ve saati ayarlar
          }
          stateMachine.transitionTo(SystemState::DETECTED);  // DETECTED durumuna geçer
        }
        break;
        
      case EventType::WEIGHT_NORMAL:                 // Ağırlık normale döndüğünde
        // Ağırlık normale döndü - işlem yapılmaz
        break;
        
      case EventType::ALERT_SENT:                    // Alarm gönderildiğinde
        stateMachine.transitionTo(SystemState::COOLDOWN);  // Bekleme durumuna geçer
        sysStatus.lastAlertTime = millis();          // Son alarm zamanını kaydeder
        break;
        
      case EventType::WIFI_DISCONNECTED:             // WiFi bağlantısı kesildiğinde
        sysStatus.isWiFiConnected = false;           // Bağlı olarak işareti kaldırır
        if (stateMachine.isAlerting()) {             // Alarm veriliyorsa
          stateMachine.transitionTo(SystemState::ERROR);  // HATA durumuna geçer
        }
        break;
        
      case EventType::WIFI_CONNECTED:                // WiFi bağlantısı kurulduğunda
        sysStatus.isWiFiConnected = true;            // Bağlı olarak işaretler
        if (stateMachine.isState(SystemState::ERROR)) {  // HATA durumdaysa
          stateMachine.transitionTo(SystemState::IDLE);  // IDLE durumuna geçer
        }
        break;
        
      case EventType::GPS_DATA_INVALID:              // GPS verisi geçersiz olduğunda
        // GPS verisi geçersiz, konumsuz devam et
        break;
        
      default:                                       // Diğer olay türleri
        break;
    }
    
    eventQueue.pop();                                // Olayı kuyruktan çıkarır
  }
}

// =============================================================================
// Durum Makinesi Güncelleme - Sistem durumunu yönetir
// =============================================================================

void updateStateMachine() {
  SystemState currentState = stateMachine.getState();  // Mevcut durumu alır
  unsigned long stateTime = stateMachine.getStateDuration();  // Durum süresini alır
  
  switch (currentState) {                           // Mevcut duruma göre işlem yapar
    case SystemState::IDLE: {                       // IDLE durumdaysa
      break;                                        // Hiçbir işlem yapmaz - bekler
    }
    
    case SystemState::DETECTED: {                   // Deprem tespit edildiyse
      stateMachine.transitionTo(SystemState::ALERT);  // ALARM durumuna geçer
      sysStatus.alertRetryCount = 0;                // Yeniden deneme sayısını sıfırlar
      eventQueue.push(EventType::ALERT_RETRY);      // Alarm yeniden deneme olayını kuyruğa ekler
      break;
    }
    
    case SystemState::ALERT: {                      // ALARM durumdaysa
      // Alarm gönderme denemesi - yeniden deneme sayısına göre zamanlama
      if (stateTime >= 5000 * sysStatus.alertRetryCount) {
        SensorReading snapshot;                     // Anlık okuma verileri için
        stateMachine.getAlertData(snapshot);        // Durum makinesinden alarm verilerini alır
        bool success = sendAlert(snapshot);         // Alarm göndermeyi dener
        if (success) {                              // Başarılı olursa
          eventQueue.push(EventType::ALERT_SENT);   // Alarm gönderildi olayını kuyruğa ekler
        } else {                                    // Başarısız olursa
          // Yeniden denemek için BEKLEME_RETRY durumuna geçer
          stateMachine.transitionTo(SystemState::WAIT_RETRY);
        }
      }
      break;
    }
    
    case SystemState::WAIT_RETRY: {                 // Yeniden deneme bekliyorsa
      // Yeniden deneme için bekleme - ALERT_RETRY_DELAY_MS kadar bekler
      if (stateTime >= SystemConfig::ALERT_RETRY_DELAY_MS) {
        if (sysStatus.alertRetryCount < SystemConfig::ALERT_MAX_RETRIES) {  // Maksimum denemeye ulaşmadıysa
          stateMachine.transitionTo(SystemState::ALERT);  // ALARM durumuna geri döner
        } else {                                    // Maksimum denemeye ulaştıysa
          stateMachine.transitionTo(SystemState::ERROR);  // HATA durumuna geçer
        }
      }
      break;
    }
    
    case SystemState::COOLDOWN: {                   // Bekleme (cooldown) durumdaysa
      // Bekleme süresi dolduğunda IDLE durumuna geçer
      // Ağırlık hala eşik üzerinde olsa bile bir sonraki okumada yeniden tetikler
      if (stateTime >= Timing::ALERT_COOLDOWN_MS) {
        stateMachine.transitionTo(SystemState::IDLE);  // IDLE durumuna geçer
        DEBUG_PRINTLN("\n<<< SİSTEM NORMALLEŞTİ - IDLE >>>\n");  // Normalleşme mesajı
      }
      break;
    }
    
    case SystemState::ERROR: {                      // HATA durumdaysa
      ErrorHandler::attemptRecovery();              // Kurtarma girişiminde bulunur
      serviceWiFi();                                // WiFi hizmetini sağlar
      
      if (stateTime >= 300000) {                    // 5 dakika (300000 ms) boyunca hata devam ederse
        enterSafeMode();                            // Güvenli mod girer
      }
      break;
    }
  }
}

// =============================================================================
// Güvenli Mod ve Hata Ayıklama - Acil durum işlemleri
// =============================================================================

void enterSafeMode() {
  DEBUG_PRINTLN("[SAFE MODE] Sistem güvenli modda...");  // Güvenli mod mesajı
  if (SystemConfig::ENABLE_DEEP_SLEEP) {            // Derin uyku etkinleştirilmişse
    #if defined(ESP32)
      // ESP32 için derin uyku zamanlayıcısını ayarlar
      esp_sleep_enable_timer_wakeup(SystemConfig::DEEP_SLEEP_DURATION_S * 1000000ULL);
      esp_deep_sleep_start();                       // Derin uykuya geçer
    #endif
  }
}

void printDebugData() {
  if (!DebugConfig::ENABLE_VERBOSE_LOG) return;     // Detaylı kayıt etkin değilse işlemi sonlandırır
  
  Serial.print("Sensöre binen yük: ");              // Sensöre binen yük etiketi
  Serial.print(currentReading.weight);              // Mevcut ağırlığı seri porta yazdırır
  Serial.print(" kg | Durum: ");                    // Durum etiketi
  Serial.print(stateToString(stateMachine.getState()));  // Durum makinesi durumunu metne çevirip yazdırır
  Serial.print(" | Avg Loop: ");                    // Ortalama döngü süresi etiketi
  Serial.print(healthMonitor.getAvgLoopTime());     // Ortalama döngü süresini seri porta yazdırır
  Serial.print("ms");                               // Milisaniye birimi
  
  if (sysStatus.isGPSInitialized && currentReading.gpsValid) {  // GPS başlatılmış ve geçerliyse
    Serial.print(" | GPS: ");                       // GPS etiketi
    Serial.print(currentReading.latitude, 6);       // Enlem (6 ondalık basamak)
    Serial.print(", ");                             // Virgül
    Serial.print(currentReading.longitude, 6);      // Boylam (6 ondalık basamak)
  }
  Serial.println();                                 // Yeni satır
}

// =============================================================================
// Ana Döngü - Sürekli çalışan ana program döngüsü
// =============================================================================

void loop() {
  feedWatchdog();                                   // Watchdog'u besle - donmayı önle
  serviceWiFi();                                    // WiFi durumunu kontrol et
  serviceWebServer();                               // Web paneli isteklerini işle
  
  if (sysStatus.isGPSInitialized && gpsReadTimer.shouldRun()) {
    readGPSData();                                  // Konum/saat bilgisini canlı güncel tut
  }

  readSensorData();                                 // Sensör verilerini oku
  updateStateMachine();                             // Durum makinesini güncelle
  processEvents();                                  // Olayları işle

  if (telemetryManager.shouldBroadcast()) {          // Telemetri sistemi başlatıldıysa düzenli yayın yap
    telemetryManager.broadcast();
  }
  
  // Sağlık kontrolü - 10 saniyelik zamanlayıcı çalıştıysa
  if (healthCheckTimer.shouldRun()) {
    if (!healthMonitor.isHealthy()) {               // Sistem sağlıksızsa
      ErrorHandler::setError(ErrorCode::HEAP_MEMORY_LOW, "Health", "System unhealthy");  // Bellek hatası
    }
  }
  
  // Bellek kontrolü - 60 saniyelik zamanlayıcı çalıştıysa
  static unsigned long lastMemCheck = 0;            // Son bellek kontrolü zamanı
  if (millis() - lastMemCheck >= 60000) {
    lastMemCheck = millis();                        // Son kontrol zamanını güncelle
    if (MemoryUtils::isHeapLow()) {                 // Yığın belleği düşükse
      ErrorHandler::setError(ErrorCode::HEAP_MEMORY_LOW, "Memory", "Low heap");  // Bellek hatası
      MemoryUtils::printMemoryInfo();               // Bellek bilgilerini seri porta yazdır
    }
  }
  
  printDebugData();                                 // Hata ayıklama verilerini yazdır
  
  delay(10);                                        // 10 milisaniye bekle - işlemci yükünü azalt
}
