#pragma once
#include <Arduino.h>
#include <ChaChaPoly.h>  // from Crypto

inline void aead_encrypt(const uint8_t key[32],
                         const uint8_t nonce[12],
                         const uint8_t* header, size_t header_len,
                         uint8_t* ct /*in:pt*/, size_t len,
                         uint8_t tag[16]) {
  ChaChaPoly aead;
  aead.clear();
  aead.setKey(key, 32);
  aead.setIV(nonce, 12);
  aead.addAuthData(header, header_len);
  aead.encrypt(ct, ct, len);
  aead.computeTag(tag, 16);
}

inline bool aead_decrypt_and_verify(const uint8_t key[32],
                                    const uint8_t nonce[12],
                                    const uint8_t* header, size_t header_len,
                                    uint8_t* pt /*in:ct*/, size_t len,
                                    const uint8_t tag[16]) {
  ChaChaPoly aead;
  aead.clear();
  aead.setKey(key, 32);
  aead.setIV(nonce, 12);
  aead.addAuthData(header, header_len);
  aead.decrypt(pt, pt, len);
  return aead.checkTag(tag, 16);
}
