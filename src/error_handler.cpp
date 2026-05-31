#include "error_handler.h"  // Hata işleyici sınıfının kendi başlık dosyasını dahil eder

// Statik üye değişkenlerin tanımlanması - sınıf dışı hafızada yer ayırma
ErrorInfo ErrorHandler::lastError = {ErrorCode::OK, "", "", 0, 0};  // Son hata bilgisi - başlangıçta temiz
uint32_t ErrorHandler::errorCount = 0;  // Toplam hata sayacı - başlangıçta sıfır
