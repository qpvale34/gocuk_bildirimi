#ifndef EVENT_QUEUE_H
#define EVENT_QUEUE_H

#include <Arduino.h>           // Arduino çerçevesi - temel veri türleri
#include "types.h"             // Event ve EventType tanımları

// Dairesel tampon (ring buffer) uygulaması - olay kuyruğu
// Asenkron olay yönetimi için sabit boyutlu, hızlı veri yapısı
class EventQueue {
private:
  static const size_t MAX_EVENTS = 32;  // Maksimum olay sayısı
  Event events[MAX_EVENTS];             // Olay dizisi
  size_t head;                          // Okuma pozisyonu (baş)
  size_t tail;                          // Yazma pozisyonu (son)
  size_t count;                         // Mevcut olay sayısı
  size_t overflowCount;                 // Taşma nedeniyle düşürülen olay sayısı
  
public:
  // Yapıcı - kuyruğu boş olarak ilklendirir
  EventQueue() : head(0), tail(0), count(0), overflowCount(0) {}
  
  // Yeni olay ekler - kuyruğa olayı yazar
  bool push(EventType type) {
    if (count >= MAX_EVENTS) {          // Kuyruk dolmuşsa
      overflowCount++;                  // Düşürülen olay sayısını kaydet
      pop();                            // En eski olayı çıkar (taşma önleme)
    }
    
    events[tail].type = type;           // Olay türünü ayarla
    events[tail].timestamp = millis();  // Olay zamanını kaydet
    
    tail = (tail + 1) % MAX_EVENTS;     // Kuyruk sonunu ilerlet (dairesel)
    count++;                            // Sayacı artır
    
    return true;                        // Başarılı
  }
  
  // En eski olayı çıkarır - okuma işlemi
  bool pop() {
    if (count == 0) return false;       // Kuyruk boşsa hata
    
    head = (head + 1) % MAX_EVENTS;     // Kuyruk başını ilerlet
    count--;                            // Sayacı azalt
    return true;                        // Başarılı
  }
  
  // En eski olaya bakar (okur) ama çıkarmaz
  Event* peek() {
    if (count == 0) return nullptr;     // Kuyruk boşsa nullptr
    return &events[head];               // Baştaki olayın adresini döndür
  }
  
  size_t size() const { return count; }      // Mevcut olay sayısı
  bool isEmpty() const { return count == 0; }  // Kuyruk boş mu
  bool isFull() const { return count >= MAX_EVENTS; }  // Kuyruk dolu mu
  size_t getOverflowCount() const { return overflowCount; }  // Taşma sayısını döndür
  void clear() { head = tail = count = overflowCount = 0; }  // Kuyruğu tamamen temizle
};

#endif // EVENT_QUEUE_H
