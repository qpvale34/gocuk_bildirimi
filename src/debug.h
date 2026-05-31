#ifndef DEBUG_H
#define DEBUG_H

#include "config.h"  // Yapılandırma ayarlarını dahil eder - DEBUG_CONFIG erişimi için

// Hata ayıklama makroları - çalışma zamanı kontrolü için do-while bloğu içinde tanımlanır
// Önişleyici (preprocessor), C++ constexpr değerlerine (DebugConfig::ENABLE_SERIAL_DEBUG) erişemez
// bu yüzden çalışma zamanı kontrolü yapılır

#if defined(DEBUG_FORCE)
  // DEBUG_FORCE tanımlanmışsa her zaman debug mesajları yazdırılır
  #define DEBUG_PRINT(msg)    Serial.print(msg)    // Seri porta metin yazdırır (yeni satırsız)
  #define DEBUG_PRINTLN(msg)  Serial.println(msg)  // Seri porta metin yazdırır (yeni satırlı)
#else
  // Normal çalışma - DebugConfig::ENABLE_SERIAL_DEBUG değeri çalışma zamanında değerlendirilir
  // do-while(0) kullanımı makro güvenliğini sağlar (if/else sorunları önlenir)
  #define DEBUG_PRINT(msg)    do { if (DebugConfig::ENABLE_SERIAL_DEBUG) Serial.print(msg); } while(0)
  #define DEBUG_PRINTLN(msg)  do { if (DebugConfig::ENABLE_SERIAL_DEBUG) Serial.println(msg); } while(0)
#endif

#endif // DEBUG_H