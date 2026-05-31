#ifndef SENSOR_ANALYSIS_H
#define SENSOR_ANALYSIS_H

#include <Arduino.h>           // Arduino çerçevesi - temel veri türleri
#include "config.h"            // Yapılandırma ayarları - eşik değerler için

// Deprem algılama durumu - binary (0/1) yerine daha okunaklı enum kullanımı
enum class EarthquakeState : uint8_t {
  NONE = 0,        // Deprem yok - normal durum
  SUSPICIOUS = 1,  // Supheli değişim - eşik değere ulaşıldı
  DETECTED = 2,    // Deprem algılandı - hızlı değişim tespit edildi
  CONFIRMED = 3    // Deprem kesinleşti - birden fazla stabil okuma
};

// Deprem algılama veri yapısı - titreşim analizi için gerekli tüm verileri tutar
struct EarthquakeAnalysis {
  float currentWeight;        // Mevcut ağırlık değeri
  float weightDelta;          // Ağırlık değişim miktarı (kg)
  float rateOfChange;         // Ağırlık değişim hızı (kg/s)
  uint8_t stableCount;        // Kararlı okuma sayacı - alarm onayı için
  EarthquakeState state;      // Mevcut deprem durumu
  unsigned long firstDetectTime;  // İlk tespit zamanı - milisaniye
  float confirmedWeight;      // Deprem onaylandığı andaki ağırlık
  
  // Yapıcı fonksiyon - tüm değerleri sıfırlar
  void reset() {
    currentWeight = 0;        // Ağırlığı sıfırla
    weightDelta = 0;          // Değişimi sıfırla
    rateOfChange = 0;         // Değişim hızını sıfırla
    stableCount = 0;          // Sayacı sıfırla
    state = EarthquakeState::NONE;  // Durumu NONE yap
    firstDetectTime = 0;      // Zaman damgasını sıfırla
    confirmedWeight = 0;        // Onay ağırlığını sıfırla
  }
};

#endif // SENSOR_ANALYSIS_H