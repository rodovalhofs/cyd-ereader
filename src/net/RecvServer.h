// Servidor de envio de livros pelo Wi-Fi (fase 3, "Receber livros por Wi-Fi"): HTTP/1.1 na porta 80, sem
// bloqueio, uma conexão por vez (as outras esperam na fila do listen), "Connection: close" em toda resposta.
// Rotas e regras em lib/recv (Routes, HttpRequest, Upload, FatName); aqui só o socket e o cartão. As rotas
// /api/* exigem o código de acesso (k) passado ao begin.
//
// Uma conexão por vez: o navegador abre sockets de reserva (pré-conexão) que nunca mandam nada; sem prazo
// próprio para o 1º byte e para o cabeçalho, um deles segurava o servidor pelos 15 s do kIdleMs.
// Recusa com o corpo ainda chegando (409/413/415/507...): responde, fecha só a escrita e descarta o resto
// por um tempo (Drain); fechar direto com dados não lidos manda RST e o navegador perde a resposta.
//
// O corpo do PUT vai direto do socket para o .part no cartão em blocos de 4 KB (Upload); nada do arquivo
// fica na RAM. Conexão que cai no meio, cartão cheio ou tamanho errado apagam o .part.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "recv/HttpRequest.h"
#include "recv/Routes.h"
#include "recv/Upload.h"

namespace cyd::hal {
class SdFileSystem;
}

namespace cyd::net {

class RecvServer {
 public:
  static constexpr uint16_t kPort = 80;
  static constexpr size_t kBuf = 4096;
  static constexpr uint32_t kIdleMs = 15000;       // corpo sem tráfego: a conexão é fechada
  static constexpr uint32_t kFirstByteMs = 2000;   // da conexão aceita ao 1º byte do pedido
  static constexpr uint32_t kHeadMs = 5000;        // da conexão aceita ao fim do cabeçalho
  static constexpr uint32_t kDrainMs = 2000;       // descarte do corpo depois de uma recusa
  static constexpr uint32_t kDrainBytes = 64u * 1024u;
  static constexpr uint8_t kRecent = 4;

  struct Recent {
    char name[64];
    uint32_t bytes;
    bool ok;
    recv::UploadError error;  // se falhou
  };

  explicit RecvServer(hal::SdFileSystem& sd) : sd_(sd) {}
  ~RecvServer() { end(); }

  // Aloca os buffers e abre o socket de escuta. key: código de acesso exigido nas rotas /api/* (k=...).
  bool begin(const char* ip, const char* version, const char* key);
  void end();
  bool running() const { return listen_ >= 0; }
  const char* key() const { return key_; }

  // Atende o que houver por até budgetMs. true = houve tráfego (conta como atividade para a energia).
  bool poll(uint32_t budgetMs);

  // Estado para a tela.
  bool receiving() const { return up_ && up_->active(); }
  const char* currentName() const { return curName_; }
  uint32_t currentBytes() const { return up_ ? up_->received() : 0; }
  uint32_t currentLength() const { return up_ ? up_->length() : 0; }
  uint16_t okCount() const { return okCount_; }
  uint16_t failCount() const { return failCount_; }
  uint8_t recentCount() const { return recentN_; }
  const Recent& recent(uint8_t i) const { return recent_[(recentHead_ + kRecent - 1 - i) % kRecent]; }  // 0 = último
  bool takeChanged() {
    const bool c = changed_;
    changed_ = false;
    return c;
  }
  uint32_t lastKBps() const { return lastKBps_; }

 private:
  enum class St : uint8_t { Idle, Head, Body, Drain };

  void acceptOne();
  void closeConn();
  void refuse(uint16_t status, const char* code);
  bool readHead();
  bool readBody();
  bool drain();
  void dispatch(const uint8_t* rest, size_t restLen);
  void startUpload(const char* query, const uint8_t* rest, size_t restLen);
  void finishUpload();
  void failUpload(recv::UploadError e, bool respond);
  void addRecent(const char* name, uint32_t bytes, bool ok, recv::UploadError err);
  bool sendAll(const void* data, size_t n);
  bool sendHead(uint16_t status, const char* type, size_t len, bool gzip = false, const char* extra = nullptr);
  void sendJson(uint16_t status, const char* json, size_t len);
  void sendError(uint16_t status, const char* code);
  void serveInfo();
  void serveList(const char* query);
  uint64_t freeBytes();

  hal::SdFileSystem& sd_;
  int listen_ = -1;
  int conn_ = -1;
  St st_ = St::Idle;
  uint32_t lastIo_ = 0;
  uint32_t acceptMs_ = 0;   // prazos do pedido (kFirstByteMs, kHeadMs) e do descarte (kDrainMs)
  bool gotBytes_ = false;
  uint32_t drained_ = 0;
  uint8_t* in_ = nullptr;     // leituras do socket
  uint8_t* stage_ = nullptr;  // blocos de 4 KB para o cartão (Upload)
  char* out_ = nullptr;       // respostas JSON
  recv::RequestParser* parser_ = nullptr;
  recv::Upload* up_ = nullptr;
  bool headOnly_ = false;
  char ip_[16] = {0};
  char key_[recv::kKeyLen + 1] = {0};
  const char* version_ = "";
  char curName_[64] = {0};
  uint32_t upStartMs_ = 0;
  uint32_t lastKBps_ = 0;
  uint16_t okCount_ = 0, failCount_ = 0;
  Recent recent_[kRecent] = {};
  uint8_t recentHead_ = 0, recentN_ = 0;
  bool changed_ = false;
};

}  // namespace cyd::net
