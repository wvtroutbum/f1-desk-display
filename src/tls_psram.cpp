// Put mbedTLS (HTTPS) working memory in PSRAM instead of internal RAM.
//
// The prebuilt arduino-esp32 libraries are built with CONFIG_MBEDTLS_INTERNAL_MEM_ALLOC, so every
// TLS connection takes ~40 KB of internal RAM. On the 7" (ESP32-S3 with an RGB panel) internal RAM
// is scarce: back-to-back downloads fragmented it until connections failed, touch reads failed and,
// once, the Wi-Fi radio couldn't wake up (abort). The linker flags
//   -Wl,--wrap=esp_mbedtls_mem_calloc -Wl,--wrap=esp_mbedtls_mem_free
// send mbedTLS's allocations here instead. This is what IDF's own CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC
// option does; internal RAM is only a fallback if PSRAM is full.
#include <esp_heap_caps.h>
#include <stddef.h>

extern "C" void *__wrap_esp_mbedtls_mem_calloc(size_t n, size_t size) {
    void *p = heap_caps_calloc(n, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return p ? p : heap_caps_calloc(n, size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}

extern "C" void __wrap_esp_mbedtls_mem_free(void *p) { heap_caps_free(p); }
