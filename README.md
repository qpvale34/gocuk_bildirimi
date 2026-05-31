# Göçük İzleme ve Acil Durum Bildirim Servisi

Deprem ve göçük algılama sistemi. HX711 yük sensörü ile ağırlık takibi yapar, eşik değer aşıldığında WhatsApp üzerinden acil durum bildirimi gönderir.

## Donanım

| Bileşen | Model |
|---|---|
| Mikrodenetleyici | Deneyap Kart 1A v2 (ESP32) |
| Yük Sensörü | HX711 yük hücresi modülü |
| Konum Modülü | Deneyap GPS ve GLONASS |

## Çalışma Prensibi

1. HX711 sensörü sürekli ağırlık okur
2. Ağırlık **10 kg** üzerine çıktığında şüpheli duruma geçer
3. Yük **3 saniye** boyunca kesintisiz devam ederse göçük onaylanır
4. Onaylanan göçük durumunda Callmebot WhatsApp API ile acil durum mesajı gönderilir
5. Mesajda konum (GPS), tarih, saat ve sensöre binen yük bilgisi yer alır

## Web Paneli

Cihaz WiFi üzerinden bir web paneli sunar. Tarayıcıdan aşağıdaki adreslerden erişilebilir:

- **mDNS:** `http://dudullu-amanetoglu-gocuk-acil-servis.local`
- **IP:** WiFi bağlantısı sağlandıktan sonra seri porttan yazan IP adresi

Panelde canlı sismograf animasyonu, anlık ağırlık değeri, GPS koordinatları ve sistem durumu görüntülenir.

WiFi bağlantısı başarısız olursa cihaz otomatik olarak bir erişim noktası (AP) açar:

- **AP Adı:** `DUDULLU-PANEL`
- **AP Şifresi:** `deprem1234`

Bağlandıktan sonra `http://192.168.4.1` adresinden panele erişilebilir.

## Kurulum

### 1. PlatformIO Kurulumu

[PlatformIO](https://platformio.org/) IDE veya VSCode eklentisi olarak yüklenir.

### 2. WiFi Ayarları

`include/config.h` dosyasındaki WiFi bilgilerini kendi ağ bilgilerinizle değiştirin:

```cpp
#define WIFI_SSID "wifi_adiniz"
#define WIFI_PASS "wifi_sifreniz"
```

### 3. Alarm Ayarları

WhatsApp bildirimi için Callmebot API anahtarı ve telefon numarası:

```cpp
#define ALERT_PHONE "+905XXXXXXXXX"
#define ALERT_API_KEY "callmebot_api_anahtariniz"
```

> Callmebot API anahtarı almak için: WhatsApp'tan `+34 644 71 95 97` numarasına `I allow callmebot to send me messages` yazın. Gelen yanıtta API anahtarınız yer alır.

### 4. Derleme ve Yükleme

```bash
# Derle
pio run

# Kart'a yükle
pio run --target upload

# Seri port izle
pio device monitor
```

## Bağlantı Şeması

```
HX711 Modülü          Deneyap Kart 1A v2
─────────────         ─────────────────
D4  (DOUT)      ←→    D4
SCK (CLK)       ←→    SCK
VCC             ←→    3.3V
GND             ←→    GND

GPS Modülü            Deneyap Kart 1A v2
─────────────         ─────────────────
SDA             ←→    SDA (GPIO 21)
SCL             ←→    SCL (GPIO 22)
VCC             ←→    3.3V
GND             ←→    GND
```

GPS modülü varsayılan I2C hattını kullanır (adres: `0x2F`).

## Durum Makinesi

```
IDLE ──→ DETECTED ──→ ALERT ──→ COOLDOWN ──→ IDLE
                        │
                        ├── (başarısız) ──→ WAIT_RETRY ──→ ALERT (max 3 deneme)
                        │                                     │
                        │                                     └──→ ERROR
                        └── (başarılı) ──→ COOLDOWN
```

| Durum | Açıklama |
|---|---|
| IDLE | Normal izleme |
| DETECTED | Yüksek yük algılandı |
| ALERT | WhatsApp mesajı gönderiliyor |
| WAIT_RETRY | Gönderim başarısız, yeniden deneme bekleniyor |
| COOLDOWN | Mesaj gönderildi, 60 saniye bekleme |
| ERROR | Sistem hatası, kurtarma deneniyor |

## Seri Port Telemetri

9600 baud hızında her 3 saniyede bir JSON formatında veri yayınlanır:

```json
{"ts":123456,"w":12.34,"lat":41.012345,"lon":28.987654,"gps":1,"wf":1,"st":"IDLE","eq":0,"amp":25.5,"freq":1.2,"crc":123}
```

| Alan | Açıklama |
|---|---|
| `ts` | millis() zaman damgası |
| `w` | Ağırlık (kg) |
| `lat`, `lon` | GPS koordinatları |
| `gps` | GPS geçerli mi (0/1) |
| `wf` | WiFi bağlı mı (0/1) |
| `st` | Sistem durumu |
| `eq` | Deprem durumu (0-3) |
| `amp`, `freq` | Sismograf parametreleri |
| `crc` | XOR checksum |

## Sensör Eşik Değerleri

| Parametre | Değer |
|---|---|
| Ağırlık eşiği | 10.0 kg |
| Onay süresi | 3 saniye |
| Kalibrasyon faktörü | -2280.0 |
| Geçerli ağırlık aralığı | -5.0 ~ 100.0 kg |
| Alarm bekleme süresi | 60 saniye |
| Maks alarm denemesi | 3 |

## Bağımlılıklar

- [bogde/HX711](https://github.com/bogde/HX711) ^0.7.5
- [Deneyap GPS ve GLONASS Konum Belirleyici](https://github.com/deneyapkart) ^1.0.4
- [Callmebot ESP32](https://github.com/hafidh/Callmebot-ESP32) ^2.0.0

## Lisans

Bu proje eğitim amaçlı geliştirilmiştir.
