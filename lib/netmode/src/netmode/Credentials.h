#pragma once
// Redes Wi-Fi salvas (fase 3, ADR-0009 §9, RNF-16): até 3, a mais recente primeiro. O firmware grava o blob
// (encode) na NVS, num namespace próprio, e nunca no cartão nem no log. Puro e sem heap.
#include <cstddef>
#include <cstdint>

namespace cyd::netmode {

constexpr uint8_t kMaxSaved = 3;
constexpr size_t kMaxSsid = 32;   // bytes (802.11)
constexpr size_t kMaxPass = 64;   // WPA2: 8..63 caracteres ou 64 hex
constexpr size_t kBlobMax = 3 + kMaxSaved * (2 + kMaxSsid + kMaxPass);

struct SavedNetwork {
  char ssid[kMaxSsid + 1];
  char pass[kMaxPass + 1];
};

class Credentials {
 public:
  Credentials() { clear(); }
  ~Credentials() { clear(); }
  void clear();  // apaga a memória (senhas) também

  uint8_t count() const { return count_; }
  const SavedNetwork& at(uint8_t i) const { return items_[i]; }
  int find(const char* ssid) const;  // -1 se não salva
  // Salva (ou atualiza) e põe em 1º; com 3 salvas, a mais antiga sai. false se SSID vazio/longo ou senha longa.
  bool remember(const char* ssid, const char* pass);
  bool forget(const char* ssid);

  size_t encode(uint8_t* out, size_t cap) const;  // 0 se não couber
  bool decode(const uint8_t* in, size_t n);        // false (e vazio) se inválido

 private:
  SavedNetwork items_[kMaxSaved];
  uint8_t count_ = 0;
};

}  // namespace cyd::netmode
