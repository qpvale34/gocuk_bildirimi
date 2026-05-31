#ifndef MEMORY_OPTIMIZER_H
#define MEMORY_OPTIMIZER_H

#include <Arduino.h>           // Arduino çerçevesi - ESP.getFreeHeap() için

// Bellek havuzu (Memory Pool) - heap bellek parçalanmasını önlemek için
// Sabit boyutlu dizi üzerinde çalışan nesne yönetimi
template<typename T, size_t SIZE>
class MemoryPool {
private:
  T pool[SIZE];                // Nesnelerin tutulduğu dizi
  bool used[SIZE];             // Her hücrenin kullanım durumu
  
public:
  // Yapıcı - kullanım durumlarını false olarak ilklendirir
  MemoryPool() {
    memset(used, 0, sizeof(used));  // Tüm baytları 0 yapar (false)
  }
  
  // Boş bir hücreden nesne tahsis eder
  T* allocate() {
    for (size_t i = 0; i < SIZE; i++) {  // Tüm hücreleri tarar
      if (!used[i]) {                    // Boş hücre bulunursa
        used[i] = true;                  // Kullanıldı olarak işaretler
        return &pool[i];                 // O hücrenin adresini döndürür
      }
    }
    return nullptr;  // Havuz dolmuş - nullptr döndürür
  }
  
  // Nesneyi havuza geri iade eder
  void deallocate(T* ptr) {
    // Ptr'nin havuz aralığında olup olmadığını kontrol eder
    if (ptr >= pool && ptr < pool + SIZE) {
      size_t index = ptr - pool;  // İndeksi hesaplar
      used[index] = false;        // Kullanım durumunu false yapar
    }
  }
  
  // Boş hücre sayısını döndürür
  size_t getFreeCount() const {
    size_t count = 0;
    for (size_t i = 0; i < SIZE; i++) {
      if (!used[i]) count++;      // Boş olanları sayar
    }
    return count;
  }
};

// Yığın tabanlı (stack-based) string formatlayıcı - heap tahsisini önler
// Dinlen bellek kullanır, geri dönüşte temizlenir
class StackString {
private:
  char* buffer;                  // Formatlanacak karakter dizisi
  size_t capacity;               // Tampon kapasitesi
  
public:
  // Yapıcı - alloca ile yığında bellek ayırır
  StackString(size_t size) : capacity(size) {
    buffer = (char*)alloca(size);  // Yığın üzerinde bellek ayır
    buffer[0] = '\0';              // Boş string olarak ilklendir
  }
  
  // printf formatında string oluşturur
  void format(const char* fmt, ...) {
    va_list args;                 // Değişken sayıda argüman için
    va_start(args, fmt);          // Argüman listesini başlat
    vsnprintf(buffer, capacity, fmt, args);  // Formatla ve yaz
    va_end(args);                 // Argüman listesini kapat
  }
  
  const char* c_str() const { return buffer; }  // C-string olarak döndür
  size_t length() const { return strlen(buffer); }  // Uzunluğu döndür
};

// Dairesel (çevrimsel) tampon - sensör okumalarını yumuşatmak için
// Ortalama alma ve geçici değerler için kullanılır
template<typename T, size_t SIZE>
class CircularBuffer {
private:
  T data[SIZE];                  // Veri dizisi
  size_t head;                   // Son yazılan pozisyon
  size_t count;                  // Mevcut eleman sayısı
  
public:
  // Yapıcı - başlangıçta boş olarak ilklendirir
  CircularBuffer() : head(0), count(0) {}
  
  // Yeni değer ekler - doluysa en eski değeri üzerine yazar
  void push(const T& value) {
    data[head] = value;          // Değeri yaz
    head = (head + 1) % SIZE;    // Başı ilerlet (dairesel)
    if (count < SIZE) count++;   // Sayacı artır (boyut sınırına kadar)
  }
  
  // Tüm elemanların ortalamasını döndürür
  T average() const {
    if (count == 0) return T();  // Boşsa varsayılan değeri döndür
    
    T sum = 0;                   // Toplamı hesapla
    for (size_t i = 0; i < count; i++) {
      sum += data[i];            // Tüm elemanları topla
    }
    return sum / count;          // Ortalama döndür
  }
  
  // Belirtilen indeksteki elemanı döndürür (FIFO sırası)
  T get(size_t index) const {
    if (index >= count) return T();  // Geçersiz indeks
    // Dairesel mantıkla gerçek indeksi hesapla
    size_t actualIndex = (head + SIZE - count + index) % SIZE;
    return data[actualIndex];
  }
  
  size_t size() const { return count; }      // Mevcut eleman sayısı
  bool isEmpty() const { return count == 0; }  // Boş mu kontrolü
  bool isFull() const { return count == SIZE; }  // Dolu mu kontrolü
  
  // Tamponu temizler
  void clear() {
    head = 0;
    count = 0;
  }
};

#endif // MEMORY_OPTIMIZER_H