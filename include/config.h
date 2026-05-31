#ifndef CONFIG_H
#define CONFIG_H

// =============================================================================
// Derleme Yapılandırması - Projenin genel ayarları ve makro tanımları
// =============================================================================

#ifndef WIFI_SSID
  // WiFi ağının SSID (adı). Güvenlik için varsayılan boş bırakılır.
  #define WIFI_SSID "andromeda"
#endif

#ifndef WIFI_PASS
  // WiFi ağının şifresi. Güvenlik için varsayılan boş bırakılır.
  #define WIFI_PASS "f28b7ccfa."
#endif

#ifndef ALERT_PHONE
  // Acil durum telefon numarası (WhatsApp formatında). Varsayılan boş bırakılır.
  #define ALERT_PHONE "+905065508830"
#endif

#ifndef ALERT_API_KEY
  // Callmebot API anahtarı. Varsayılan boş bırakılır.
  #define ALERT_API_KEY "2966605"
#endif

// =============================================================================
// Telemetry Yapılandırması - Seri port üzerinden veri yayını
// =============================================================================

#ifndef TELEMETRY_BAUD_RATE
  // Telemetry sistemi için seri port baud hızı - 9600 yeterli, 115200 daha hızlı
  #define TELEMETRY_BAUD_RATE 9600
#endif

#ifndef TELEMETRY_INTERVAL_MS
  // Telemetry yayın aralığı - 3000 milisaniye (3 saniye)
  #define TELEMETRY_INTERVAL_MS 3000
#endif

// =============================================================================
// Donanım Pin Yapılandırması - Sensörlerin hangi pine bağlı olduğunu belirtir
// ==============================================================================

namespace PinConfig {
  // HX711 yük sensörünün veri (DOUT) pini - D4 pinine bağlı
  constexpr int HX711_DOUT = D4;
  // HX711 yük sensörünün saat (SCK) pini - SCK pinine bağlı
  constexpr int HX711_SCK  = SCK;
  // Not: GPS modülü varsayılan I2C hattını kullanır (ESP32'de SDA=21, SCL=22)
}

// =============================================================================
// Zamanlama Yapılandırması - Sistemdeki zaman aralıklarını milisaniye cinsinden tanımlar
// =============================================================================

namespace Timing {
  // Sensör okuma aralığı - web panelinde yükün daha hızlı yansıması için 500 ms
  constexpr unsigned long SENSOR_READ_INTERVAL_MS    = 500;
  // Alarm bekleme süresi - aynı alarmdan sonra 60000 milisaniye (1 dakika) beklenir
  constexpr unsigned long ALERT_COOLDOWN_MS          = 60000;
  // WiFi bağlantı zaman aşımı - bağlantı denemesi 45000 milisaniye (45 saniye) sürer
  constexpr unsigned long WIFI_CONNECTION_TIMEOUT_MS = 45000;
  // GPS başlatma zaman aşımı - GPS'in başlatılması için 5000 milisaniye (5 saniye) süre verilir
  constexpr unsigned long GPS_INIT_TIMEOUT_MS        = 5000;
  // Seri haberleşme baud hızı - seri port ile iletişim için 9600 baud hızında
  constexpr unsigned long SERIAL_BAUD_RATE           = 9600;
}

// =============================================================================
// Sensör Yapılandırması - HX711 yük sensörünün eşik değerleri ve ayarları
// =============================================================================

namespace SensorConfig {
  // HX711 sensörünün kalibrasyon faktörü - sensörün ölçekleme katsayısı
  constexpr float HX711_CALIBRATION_FACTOR = -2280.0f;
  // Ağırlık eşiği - bu değerin üzerine çıkıldığında alarm tetiklenir (10.0 kg)
  constexpr float WEIGHT_THRESHOLD_KG     = 10.0f;
  // HX711 okuma sayısı - hızlı tepki ile makul filtreleme arasında denge sağlar
  constexpr int   HX711_READ_COUNT        = 5;
  // Geçerli minimum ağırlık - sensörün algılayabileceği minimum değer (-5.0 kg)
  constexpr float MIN_VALID_WEIGHT_KG     = -5.0f;
  // Geçerli maksimum ağırlık - sensörün algılayabileceği maksimum değer (100.0 kg)
  constexpr float MAX_VALID_WEIGHT_KG     = 100.0f;
  // Değişim hızı eşiği - saniyedeki ağırlık değişim hızı eşiği (2.0 kg/s)
  constexpr float RATE_OF_CHANGE_THRESHOLD = 2.0f;
  // Minimum stabil okumalar - alarmı onaylamak için gereken stabil okuma sayısı
  constexpr uint8_t MIN_STABLE_READINGS    = 3;
  // Deprem penceresi süresi - deprem algılama penceresi (5000 milisaniye = 5 saniye)
  constexpr unsigned long EARTHQUAKE_WINDOW_MS = 5000;
  // Minimum titreşim frekansı - algılanacak minimum titreşim frekansı (0.5 Hz)
  constexpr float VIBRATION_FREQ_MIN       = 0.5f;
  // Maksimum titreşim frekansı - algılanacak maksimum titreşim frekansı (20.0 Hz)
  constexpr float VIBRATION_FREQ_MAX       = 20.0f;
}

namespace WebConfig {
  // Panel başlığı - üst ekranda gösterilir
  constexpr const char* PANEL_TITLE = "DUDULLU AMANETOĞLU AİHL";
  // mDNS yayını aktif mi - cihazın .local alan adı ile bulunmasını sağlar
  constexpr bool ENABLE_MDNS = true;
  // mDNS host adı - http://<MDNS_HOSTNAME>.local şeklinde erişim sağlar
  constexpr const char* MDNS_HOSTNAME = "dudullu-amanetoglu-gocuk-acil-servis";
  // Kurulumun bulunduğu şehir - GPS dışındaki konum etiketi
  constexpr const char* SITE_CITY = "İstanbul";
  // Kurulumun bulunduğu ülke - GPS dışındaki konum etiketi
  constexpr const char* SITE_COUNTRY = "Türkiye";
  // Web arayüzünün canlı yenileme aralığı - milisaniye
  constexpr unsigned long UI_REFRESH_MS = 500;
}

// =============================================================================
// Sistem Yapılandırması - Sistem genelinde kullanılan ayarlar
// =============================================================================

namespace SystemConfig {
  // Maksimum WiFi yeniden bağlanma denemesi - bağlantı hatasında denenecek maksimum tekrar sayısı
  constexpr unsigned long MAX_WIFI_RETRIES      = 6;
  // WiFi yeniden deneme temel aralığı - ilk deneme aralığı (30 saniye)
  constexpr unsigned long WIFI_RECONNECT_BASE_INTERVAL_MS = 30000;
  // WiFi yeniden deneme üst sınırı - exponential backoff tavanı (3 dakika)
  constexpr unsigned long WIFI_RECONNECT_MAX_INTERVAL_MS  = 180000;
  // STA bağlantısı başarısız olursa yerel panel için AP fallback aç.
  constexpr bool ENABLE_WIFI_AP_FALLBACK = true;
  // Fallback AP adı ve şifresi.
  constexpr const char* WIFI_AP_FALLBACK_SSID = "DUDULLU-PANEL";
  constexpr const char* WIFI_AP_FALLBACK_PASS = "deprem1234";
  // Maksimum alarm yeniden deneme sayısı - alarm gönderim hatasında denenecek maksimum tekrar sayısı
  constexpr unsigned long ALERT_MAX_RETRIES     = 3;
  // Alarm yeniden deneme gecikmesi - alarm denemeleri arasındaki bekleme süresi (5000 milisaniye = 5 saniye)
  constexpr unsigned long ALERT_RETRY_DELAY_MS  = 5000;
  // Derin uyku süresi - derin uyku modunda sistem uyuyacak süre (300 saniye = 5 dakika)
  constexpr unsigned long DEEP_SLEEP_DURATION_S = 300;
  // Derin uyku etkinliği - true ise pil modunda çalışmak için derin uyku kullanılır
  constexpr bool ENABLE_DEEP_SLEEP             = false;
}

// =============================================================================
// Hata Ayıklama Yapılandırması - Seri port üzerinden hata ayıklama çıktısı ayarları
// =============================================================================

namespace DebugConfig {
  // Seri hata ayıklama etkinliği - true ise seri port üzerinden hata ayıklama mesajları gönderilir
  constexpr bool ENABLE_SERIAL_DEBUG = true;
  // Detaylı kayıt etkinliği - true ise detaylı çalışma kayıtları seri porta yazılır
  constexpr bool ENABLE_VERBOSE_LOG  = false;
}

#endif // CONFIG_H
