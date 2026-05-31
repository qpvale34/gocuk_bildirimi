#ifndef TYPES_H
#define TYPES_H

#include <Arduino.h>           // Arduino çerçevesi - temel veri türleri

// Sensör veri yapısı - ayrı ayrı geçerlilik bayraklarıyla
struct SensorReading {
  float weight = 0.0f;         // Ölçülen ağırlık değeri (kg)
  double latitude = 0.0;       // Enlem (-90 ile +90 arasında)
  double longitude = 0.0;      // Boylam (-180 ile +180 arasında)
  uint8_t day = 0, month = 0;  // Gün ve ay bilgisi
  uint16_t year = 0;           // Yıl bilgisi
  uint8_t hour = 0, minute = 0, second = 0;  // Saat, dakika, saniye
  
  bool weightValid = false;    // Ağırlık ölçümünün geçerli olup olmadığı
  bool gpsValid = false;       // GPS verisinin geçerli olup olmadığı
  
  // Hem ağırlık hem GPS geçerliyse true döner
  bool isValid() const { return weightValid && gpsValid; }
};

// Olay kuyruğu için olay türleri numaralandırması
enum class EventType : uint8_t {
  WEIGHT_THRESHOLD_EXCEEDED,   // Ağırlık eşiği aşıldı
  WEIGHT_NORMAL,               // Ağırlık normale döndü
  ALERT_SENT,                  // Alarm başarıyla gönderildi
  ALERT_FAILED,                // Alarm gönderimi başarısız
  ALERT_RETRY,                 // Alarm yeniden deneme talebi
  WIFI_DISCONNECTED,           // WiFi bağlantısı kesildi
  WIFI_CONNECTED,              // WiFi bağlantısı kuruldu
  GPS_DATA_INVALID,            // GPS verisi geçersiz
  EARTHQUAKE_CONFIRMED,        // Deprem kesin olarak onaylandı
  EARTHQUAKE_ENDED             // Deprem etkinliği sona erdi
};

// Olay yapısı - kuyruktaki her olay bu yapıyı kullanır
struct Event {
  EventType type;              // Olayın türü
  unsigned long timestamp;     // Olayın oluşma zamanı
  
  // Varsayılan yapıcı - varsayılan olay türü ile zaman damgası
  Event() : type(EventType::WEIGHT_THRESHOLD_EXCEEDED), timestamp(0) {}
  
  // Parametreli yapıcı - belirtilen türde olay oluşturur
  Event(EventType t) : type(t), timestamp(millis()) {}
};

// SystemStatus - Programın çalışma durumunu takip eden değişkenler
struct SystemStatus {
  bool isWiFiConnected = false;                 // WiFi bağlantı durumu - bağlı mı değil mi
  bool isWiFiConnecting = false;                // WiFi bağlanma süreci - bağlanıyor mu
  bool isGPSInitialized = false;                // GPS başlatma durumu - hazır mı değil mi
  uint8_t alertRetryCount = 0;                  // Alarm yeniden deneme sayacı - kaç kez denendi
  unsigned long lastAlertTime = 0;              // Son alarm zamanı - ms cinsinden
  unsigned long wifiConnectStartTime = 0;       // WiFi bağlantı başlangıç zamanı - ms cinsinden
};

#endif // TYPES_H