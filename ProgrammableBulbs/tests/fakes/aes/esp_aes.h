#pragma once
// Delegate the hardware AES calls to the Python test's cryptography library.
#include <stdint.h>
#define ESP_AES_ENCRYPT 1
#define ESP_AES_DECRYPT 0
struct esp_aes_context { const uint8_t *key; int size; };
using Transform = int (*)(const uint8_t *,int,int,const uint8_t *,uint8_t *);
inline Transform transformBlock;
inline void esp_aes_init(esp_aes_context *) {}
inline void esp_aes_free(esp_aes_context *) {}
inline int esp_aes_setkey(esp_aes_context *ctx,const uint8_t *key,int bits) {
  *ctx = {key,bits/8};
  return 0;
}
inline int esp_aes_crypt_ecb(esp_aes_context *ctx,int mode,const uint8_t *in,uint8_t *out) {
  return transformBlock(ctx->key,ctx->size,mode,in,out);
}
