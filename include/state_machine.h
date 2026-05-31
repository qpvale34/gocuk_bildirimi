#ifndef STATE_MACHINE_H
#define STATE_MACHINE_H

#include <Arduino.h>           // Arduino çerçevesi - temel fonksiyonlar
#include "config.h"            // Yapılandırma ayarları
#include "types.h"             // Veri türleri tanımı

// Sistem durumları numaralandırması - deprem algılama sürecinin aşamaları
enum class SystemState {
  IDLE,        // Normal çalışıyor, sensör okuyor, bekleme modu
  DETECTED,    // Deprem eşiği aşıldı, doğrulanıyor
  ALERT,       // Alert gönderiliyor/tekrar ediliyor
  WAIT_RETRY,  // Alert başarısız, tekrar deneme bekleniyor
  COOLDOWN,    // Alert gönderildi, bekleme süresi
  ERROR        // Hata durumu, kurtarma deneniyor
};

// Durum ismini metne çeviren yardımcı fonksiyon
inline const char* stateToString(SystemState s) {
  switch(s) {
    case SystemState::IDLE: return "IDLE";        // Bekleme durumu
    case SystemState::DETECTED: return "DETECTED";  // Deprem tespit edildi
    case SystemState::ALERT: return "ALERT";      // Alarm gönderiliyor
    case SystemState::WAIT_RETRY: return "WAIT_RETRY";  // Yeniden deneme bekleniyor
    case SystemState::COOLDOWN: return "COOLDOWN";  // Bekleme süresi
    case SystemState::ERROR: return "ERROR";      // Hata durumu
    default: return "UNKNOWN";                    // Bilinmeyen durum
  }
}

// Durum makinesi sınıfı - sistemin durum yönetimini yapar
class StateMachine {
private:
  SystemState currentState;     // Mevcut durum
  SystemState previousState;    // Önceki durum
  unsigned long stateEnterTime; // Duruma giriş zamanı
  unsigned long stateDuration;  // Durum süresi (hesaplama için)
  
  // Durum verileri - alarm gönderiminde kullanılacak bilgiler
  struct StateData {
    float weight;               // Ağırlık değeri
    double latitude;            // Enlem
    double longitude;           // Boylam
    uint8_t day, month;         // Gün ve ay
    uint16_t year;              // Yıl
    uint8_t hour, minute, second; // Saat, dakika, saniye
    uint8_t retryCount;         // Yeniden deneme sayısı
  } data;
  
public:
  // Yapıcı fonksiyon - başlangıç durumunu IDLE olarak ayarlar
  StateMachine() : currentState(SystemState::IDLE), 
                   previousState(SystemState::IDLE),
                   stateEnterTime(0), stateDuration(0) {
    memset(&data, 0, sizeof(data));  // Veri yapısını sıfırla
  }
  
  // Mevcut durumu döndürür
  SystemState getState() const { return currentState; }
  
  // Önceki durumu döndürür
  SystemState getPreviousState() const { return previousState; }
  
  // Mevcut durumun süresini döndürür (ms cinsinden)
  unsigned long getStateDuration() const { return millis() - stateEnterTime; }
  
  // Belirtilen duruma mı olduğunu kontrol eder
  bool isState(SystemState s) const { return currentState == s; }
  
  // IDLE durumunda mı kontrolü
  bool isIdle() const { return currentState == SystemState::IDLE; }
  
  // DETECTED durumunda mı kontrolü
  bool isDetected() const { return currentState == SystemState::DETECTED; }
  
  // Alarm veriliyorsa (ALERT veya WAIT_RETRY) kontrolü
  bool isAlerting() const { return currentState == SystemState::ALERT || currentState == SystemState::WAIT_RETRY; }
  
  // Bekleme (cooldown) durumunda mı kontrolü
  bool isCooldown() const { return currentState == SystemState::COOLDOWN; }
  
  // Yeni duruma geçiş yapar - durum değiştiğinde loglar
  void transitionTo(SystemState newState) {
    if (currentState == newState) return;  // Aynı duruma geçilmeyecek
    
    previousState = currentState;          // Önceki durumu kaydet
    currentState = newState;               // Yeni duruma geç
    stateEnterTime = millis();             // Giriş zamanını güncelle
    
    // Hata ayıklama etkinse durum değişimini seri porta yazdır
    if (DebugConfig::ENABLE_SERIAL_DEBUG) {
      Serial.print("[STATE] ");
      Serial.print(stateToString(previousState));
      Serial.print(" -> ");
      Serial.println(stateToString(newState));
    }
  }
  
  // Ağırlık değerini ayarlar - negatif değerleri 0'a clamp eder
  void setWeight(float w) { data.weight = (w < 0.0f) ? 0.0f : w; }
  
  // Konum bilgilerini ayarlar
  void setLocation(double lat, double lon) { 
    data.latitude = lat; 
    data.longitude = lon; 
  }
  
  // Tarih ve saat bilgilerini ayarlar
  void setDateTime(uint8_t d, uint8_t m, uint16_t y, uint8_t h, uint8_t min, uint8_t s) {
    data.day = d; data.month = m; data.year = y;
    data.hour = h; data.minute = min; data.second = s;
  }
  
  // Yeniden deneme sayısını ayarlar
  void setRetryCount(uint8_t c) { data.retryCount = c; }
  
  // Ağırlık değerini döndürür
  float getWeight() const { return data.weight; }
  
  // Enlem değerini döndürür
  double getLatitude() const { return data.latitude; }
  
  // Boylam değerini döndürür
  double getLongitude() const { return data.longitude; }
  
  // Yeniden deneme sayısını döndürür
  uint8_t getRetryCount() const { return data.retryCount; }
  
  // Alarm verilerinin anlık kopyasını oluşturur - SensorReading formatında
  void getAlertData(SensorReading& out) const {
    out.weight = data.weight;
    out.latitude = data.latitude;
    out.longitude = data.longitude;
    out.day = data.day;
    out.month = data.month;
    out.year = data.year;
    out.hour = data.hour;
    out.minute = data.minute;
    out.second = data.second;
    out.weightValid = true;  // Durum makinesinden gelen veri her zaman geçerli kabul edilir
    out.gpsValid = (data.latitude != 0.0 || data.longitude != 0.0);  // Koordinat varsa GPS geçerli
  }
  
  // Formatlanmış alarm mesajı oluşturur - WhatsApp için
  String formatAlertMessage() const {
    char buffer[256];  // Mesaj için tampon
    snprintf(buffer, sizeof(buffer),
      "🚨 DEPREM UYARISI 🚨\n"  // Başlık
      "Konum: %.6f, %.6f\n"       // GPS koordinatları
      "Tarih: %02d/%02d/%04d\n"   // Tarih formatı
      "Saat: %02d:%02d:%02d\n"    // Saat formatı
      "Sensöre binen yük: %.2f kg",          // Sensöre binen yük değeri
      data.latitude, data.longitude,
      data.day, data.month, data.year,
      data.hour, data.minute, data.second,
      data.weight
    );
    return String(buffer);  // String nesnesi olarak döndür
  }
};

#endif // STATE_MACHINE_H
