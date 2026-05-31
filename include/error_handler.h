#ifndef ERROR_HANDLER_H
#define ERROR_HANDLER_H

#include <Arduino.h>           // Arduino çerçevesi - temel Arduino fonksiyonları
#include <WiFi.h>              // WiFi kütüphanesi - WiFi hata kodları için
#include "config.h"            // Yapılandırma ayarları - derin uyku gibi ayarlar
#include "debug.h"             // Hata ayıklama araçları - seri port çıktısı

// Hata kodları numaralandırması - sistemde karşılaşılabilecek hatalar
enum class ErrorCode : uint8_t {
  OK = 0,                      // Hata yok - her şey normal
  WIFI_CONNECTION_FAILED,      // WiFi bağlantısı kurulamadı
  WIFI_DISCONNECTED,           // WiFi bağlantısı kesildi
  GPS_INIT_FAILED,             // GPS modülü başlatılamadı
  GPS_DATA_INVALID,            // GPS verisi geçersiz veya alınamadı
  SENSOR_INIT_FAILED,          // Sensör başlatılamadı
  SENSOR_DATA_INVALID,         // Sensör verisi geçersiz veya okunamadı
  ALERT_SEND_FAILED,           // Alarm mesajı gönderilemedi
  HEAP_MEMORY_LOW,             // Yığın (heap) belleği yetersiz
  UNKNOWN_ERROR                // Bilinmeyen veya sınıflandırılamayan hata
};

// Hata bilgisi yapısı - tek bir hatanın tüm detaylarını tutar
struct ErrorInfo {
  ErrorCode code;              // Hata kodu - ne tür bir hata olduğu
  const char* module;          // Hata veren modülün adı - hangi bileşende
  const char* message;         // Kullanıcı dostu hata açıklaması - detaylı bilgi
  unsigned long timestamp;     // Hata zaman damgası - milisaniye cinsinden
  uint8_t retryCount;          // Yeniden deneme sayısı - bu hatadan kaç kez denendi
};

// Hata işleyici sınıfı - sistemdeki hataları merkezi olarak yönetir
class ErrorHandler {
private:
  static ErrorInfo lastError;  // En son oluşan hata bilgisi - statik, tüm örneklerde paylaşılır
  static uint32_t errorCount;  // Toplam hata sayacı - sistem ömrü boyunca oluşan toplam hata
  
public:
  // Hata kaydı oluşturur - yeni bir hata oluştuğunda çağrılır
  static void setError(ErrorCode code, const char* module, const char* message = "") {
    // Eğer hata kodu değiştiyse yeniden deneme sayısını sıfırla (yeni bir hata türü)
    if (lastError.code != code) {
      lastError.retryCount = 0;
    }
    lastError.code = code;                    // Hata kodunu kaydet
    lastError.module = module;                // Hata veren modülü kaydet
    lastError.message = message;              // Hata mesajını kaydet
    lastError.timestamp = millis();           // Hata anının zamanını kaydet
    lastError.retryCount++;                   // Bu hatanın tekrar deneme sayısını artır
    errorCount++;                             // Toplam hata sayacını artır
    
    logError();                               // Hata bilgisini seri porta yazdır
  }
  
  // Son hatayı temizler - sistem kurtulduğunda veya sıfırlama yapıldığında
  static void clearError() {
    lastError.code = ErrorCode::OK;           // Hata kodunu OK olarak ayarla
    lastError.retryCount = 0;                 // Yeniden deneme sayısını sıfırla
  }
  
  // En son hatanın bilgisini döndürür - dışarıdan hata durumunu sorgulamak için
  static ErrorInfo getLastError() {
    return lastError;                         // Son hatanın kopyasını döndür
  }
  
  // Toplam hata sayısını döndürür - sistem sağlığı izleme için
  static uint32_t getErrorCount() {
    return errorCount;                        // Başlangıçtan itibaren toplam hata sayısını döndür
  }
  
  // Şu anda aktif bir hata olup olmadığını kontrol eder
  static bool hasError() {
    return lastError.code != ErrorCode::OK;   // OK değilse hata var demektir
  }
  
  // Hata bilgisini seri porta loglar - hata ayıklama için okunabilir format
  static void logError() {
    if (!DebugConfig::ENABLE_SERIAL_DEBUG) return;  // Hata ayıklama kapalıysa işlem yapma
    
    Serial.print("[ERROR] Code: ");            // Hata kodu etiketi
    Serial.print(static_cast<uint8_t>(lastError.code));  // Enum'u sayıya çevirip yazdır
    Serial.print(" | Module: ");               // Modül etiketi
    Serial.print(lastError.module);            // Modül adını yazdır
    Serial.print(" | Message: ");              // Mesaj etiketi
    Serial.print(lastError.message);           // Mesajı yazdır
    Serial.print(" | Time: ");                 // Zaman etiketi
    Serial.print(lastError.timestamp);         // Zaman damgasını yazdır (ms)
    Serial.print("ms | Retries: ");            // Yeniden deneme etiketi
    Serial.println(lastError.retryCount);      // Deneme sayısını yazdır
  }
  
  // Hataya göre kurtarma girişiminde bulunur - kendiliğinden düzeltme işlemleri
  static void attemptRecovery() {
    switch (lastError.code) {
      case ErrorCode::WIFI_CONNECTION_FAILED:
      case ErrorCode::WIFI_DISCONNECTED:
        DEBUG_PRINTLN("[RECOVERY] Attempting WiFi reconnection...");  // Kurtarma mesajı
        WiFi.disconnect();                     // Mevcut bağlantıyı kes
        WiFi.reconnect();                      // Yeniden bağlanmayı dene
        break;
        
      case ErrorCode::GPS_DATA_INVALID:
        DEBUG_PRINTLN("[RECOVERY] Resetting GPS module...");  // GPS sıfırlama mesajı
        // GPS sıfırlama mantığı burada uygulanabilir
        break;
        
      case ErrorCode::ALERT_SEND_FAILED:
        DEBUG_PRINTLN("[RECOVERY] Alert will be retried...");  // Alarm yeniden denenecek
        break;
        
      default:
        DEBUG_PRINTLN("[RECOVERY] Generic recovery attempt...");  // Genel kurtarma girişimi
        break;
    }
  }
  
  // Ölümcül hata - sistemin çalışmasını durdurması gereken durumlar
  static void fatalError(ErrorCode code, const char* module) {
    setError(code, module, "FATAL ERROR - System halt");  // Ölümcül hata kaydı
    
    if (DebugConfig::ENABLE_SERIAL_DEBUG) {
      Serial.println("\n========================================");  // Ayırıcı çizgi
      Serial.println("  FATAL ERROR - SYSTEM HALT");        // Kritik hata mesajı
      Serial.println("========================================");  // Ayırıcı çizgi
      logError();                               // Detaylı hata bilgisini yazdır
      Serial.println("========================================\n");  // Ayırıcı çizgi
    }
    
    // Derin uyku veya sonsuz döngü seçeneği - sistem konfigürasyonuna göre
    if (SystemConfig::ENABLE_DEEP_SLEEP) {
      DEBUG_PRINTLN("[FATAL] Entering deep sleep...");  // Derin uyku mesajı
      #if defined(ESP32)
        // ESP32 için derin uyku zamanlayıcısını ayarla
        esp_sleep_enable_timer_wakeup(SystemConfig::DEEP_SLEEP_DURATION_S * 1000000ULL);
        esp_deep_sleep_start();                 // Derin uykuya geç
      #endif
    } else {
      while (true) {                            // Sonsuz döngü - sistem tamamen donar
        delay(1000);                            // Her saniye bekle
        // Burada hata LED'i için yanıp sönme deseni uygulanabilir
      }
    }
  }
};

// Engellemesiz (non-blocking) gecikme yardımcı sınıfı - zamanlayıcı işlemler için
class NonBlockingTimer {
private:
  unsigned long previousMillis;                 // Önceki tetikleme zamanı
  unsigned long interval;                       // Aralık süresi (ms)
  
public:
  // Yapıcı fonksiyon - varsayılan aralık 0
  NonBlockingTimer(unsigned long intervalMs = 0) 
    : interval(intervalMs), previousMillis(0) {}
  
  // Aralığı değiştirir - çalışma zamanında ayar için
  void setInterval(unsigned long intervalMs) { interval = intervalMs; }
      
  // Zamanın gelip gelmediğini kontrol eder - true dönerse zamanı sıfırlar
  bool shouldRun() {
    unsigned long currentMillis = millis();     // Mevcut zamanı al
    if (currentMillis - previousMillis >= interval) {  // Aralık dolmuş mu?
      previousMillis = currentMillis;           // Zamanı güncelle
      return true;                              // Çalışma zamanı geldi
    }
    return false;                               // Henüz zamanı gelmedi
  }
  
  // Zamanlayıcıyı sıfırlar - hemen çalışması için
  void reset() { previousMillis = millis(); }
  
  // Geçen süreyi döndürür - son tetiklemeden beri geçen süre
  unsigned long getElapsed() const { return millis() - previousMillis; }
};

// Bellek yardımcı sınıfı - heap bellek izleme ve optimizasyon
class MemoryUtils {
public:
  static size_t getFreeHeap() { return ESP.getFreeHeap(); }  // Boş heap belleği
  static size_t getMinFreeHeap() { return ESP.getMinFreeHeap(); }  // En düşük boş heap
  static size_t getHeapSize() { return ESP.getHeapSize(); }  // Toplam heap boyutu
  
  // Heap belleğin düşük olup olmadığını kontrol eder (varsayılan eşik: 4096 byte)
  static bool isHeapLow(size_t threshold = 4096) { 
    return ESP.getFreeHeap() < threshold; 
  }
  
  // Bellek bilgilerini seri porta yazdırır - hata ayıklama için
  static void printMemoryInfo() {
    if (!DebugConfig::ENABLE_SERIAL_DEBUG) return;  // Hata ayıklama kapalıysa işlem yapma
    
    Serial.println("\n--- Memory Info ---");  // Başlık
    Serial.print("Free Heap: ");              // Boş heap etiketi
    Serial.println(getFreeHeap());            // Boş heap miktarı
    Serial.print("Min Free Heap: ");          // Minimum boş heap etiketi
    Serial.println(getMinFreeHeap());         // Minimum boş heap miktarı
    Serial.print("Heap Size: ");              // Toplam heap etiketi
    Serial.println(getHeapSize());            // Toplam heap boyutu
    Serial.println("-------------------\n");  // Alt çizgi
  }
};

#endif // ERROR_HANDLER_H