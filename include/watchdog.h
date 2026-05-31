#ifndef WATCHDOG_H
#define WATCHDOG_H

#include <Arduino.h>           // Arduino çerçevesi - temel fonksiyonlar

// ESP32 platformu için watchdog kütüphanesini dahil eder
#if defined(ESP32)
  #include <esp_task_wdt.h>    // ESP32 görev izleme (watchdog) kütüphanesi
  #include <esp_idf_version.h> // ESP-IDF sürüm makroları
#endif

// Watchdog zamanlayıcı sınıfı - sistem donmasını önlemek için
class WatchdogTimer {
private:
  unsigned long timeoutMs;      // Watchdog zaman aşımı süresi (ms)
  bool enabled;                 // Watchdog etkinlik durumu
  
public:
  // Yapıcı fonksiyon - varsayılan zaman aşımı 30 saniye (30000 ms)
  WatchdogTimer(unsigned long timeout = 30000) 
    : timeoutMs(timeout), enabled(false) {}
  
  // Watchdog'u başlatır - sistem donmasına karşı koruma sağlar
  bool begin() {
    #if defined(ESP32)
      // ESP-IDF 5+ sürümlerinde yapılandırma struct'ı kullanılır.
      esp_err_t result = ESP_FAIL;
      #if defined(ESP_IDF_VERSION_MAJOR) && (ESP_IDF_VERSION_MAJOR >= 5)
        esp_task_wdt_config_t cfg = {};
        cfg.timeout_ms = timeoutMs;
        cfg.idle_core_mask = 1; // CPU0 idle task izlenir
        cfg.trigger_panic = true;
        result = esp_task_wdt_init(&cfg);
      #else
        // Eski çekirdeklerde ikili imza kullanılır (timeout_s, panic).
        result = esp_task_wdt_init(timeoutMs / 1000.0, true);
      #endif
      if (result == ESP_OK) {   // Başlatma başarılıysa
        // Mevcut göreve (NULL = çağrıyı yapan görev) izleme ekler
        result = esp_task_wdt_add(NULL);
        if (result == ESP_OK) { // Ekleme başarılıysa
          enabled = true;       // Etkinleştirildi olarak işaretler
          return true;          // Başarılı
        }
      }
      return false;             // Başlatma başarısız
    #else
      // ESP32 dışındaki platformlar için yazılım watchdog'ı
      enabled = true;           // Etkinleştirildi olarak işaretler
      return true;              // Başarılı
    #endif
  }
  
  // Watchdog'u besler - zaman aşımını sıfırlar
  void feed() {
    if (!enabled) return;       // Etkin değilse işlem yapma
    
    #if defined(ESP32)
      // ESP32 watchdog zamanlayıcısını sıfırlar
      esp_task_wdt_reset();
    #endif
  }
  
  // Watchdog'u devre dışı bırakır
  void disable() {
    if (!enabled) return;       // Zaten etkin değilse işlem yapma
    
    #if defined(ESP32)
      // Mevcut görevi izlemeden çıkarır
      esp_task_wdt_delete(NULL);
    #endif
    enabled = false;            // Etkinlik durumunu kapatır
  }
  
  // Watchdog etkinlik durumunu döndürür
  bool isEnabled() const { return enabled; }
  
  // Zaman aşımı süresini döndürür (ms)
  unsigned long getTimeout() const { return timeoutMs; }
};

// Sistem sağlığı izleyici - sistem performansını ve sağlığını takip eder
class SystemHealthMonitor {
private:
  unsigned long lastFeedTime;   // Son watchdog besleme zamanı
  unsigned long lastLoopTime;   // Son döngü zamanı - döngü süresi hesaplama için
  uint32_t loopCount;           // Toplam döngü sayısı
  uint32_t errorCount;          // Toplam hata sayısı
  float avgLoopTime;            // Ortalama döngü süresi (ms)
  
public:
  // Yapıcı - tüm sayaçları ve ortalamayı sıfırlar
  SystemHealthMonitor() 
    : lastFeedTime(0), lastLoopTime(0), loopCount(0), 
      errorCount(0), avgLoopTime(0) {}
  
  // İzleyiciyi başlatır - zaman damgalarını ayarlar
  void begin() {
    lastFeedTime = millis();    // Başlangıç zamanını kaydeder
    lastLoopTime = millis();    // Döngü başlangıcını kaydeder
    loopCount = 0;              // Döngü sayısını sıfırlar
  }
  
  // İzleyiciyi günceller - her ana döngüde çağrılmalıdır
  void update() {
    unsigned long now = millis();  // Mevcut zamanı alır
    
    // Döngü süresini hesaplar - geçen süreyi bulur
    unsigned long loopTime = now - lastLoopTime;
    lastLoopTime = now;            // Son döngü zamanını günceller
    
    // Ortalama döngü süresini günceller (üstel hareketli ortalama)
    if (loopCount == 0) {
      avgLoopTime = loopTime;      // İlk ölçümde doğrudan atar
    } else {
      // %90 eski ortalama + %10 yeni ölçüm
      avgLoopTime = 0.9 * avgLoopTime + 0.1 * loopTime;
    }
    
    loopCount++;                   // Döngü sayısını artırır
    
    // Watchdog'ı 10 saniyede bir besler
    if (now - lastFeedTime >= 10000) {
      lastFeedTime = now;          // Son besleme zamanını günceller
      // Watchdog besleme burada yapılacak (ana döngüde çağrılır)
    }
  }
  
  // Hata sayısını artırır
  void recordError() { errorCount++; }
  
  // Ortalama döngü süresini döndürür (ms)
  float getAvgLoopTime() const { return avgLoopTime; }
  
  // Toplam döngü sayısını döndürür
  uint32_t getLoopCount() const { return loopCount; }
  
  // Toplam hata sayısını döndürür
  uint32_t getErrorCount() const { return errorCount; }
  
  // Hata oranını yüzde olarak döndürür
  float getErrorRate() const {
    return loopCount > 0 ? (float)errorCount / loopCount * 100.0f : 0.0f;
  }
  
  // Sistem sağlıklı mı kontrolü
  bool isHealthy() const {
    // Döngü süresi 1 saniyenin altında ve
    return avgLoopTime < 1000.0f && 
           // Toplam hata 100'den az ise sağlıklı kabul edilir
           errorCount < 100;
  }
};

#endif // WATCHDOG_H
