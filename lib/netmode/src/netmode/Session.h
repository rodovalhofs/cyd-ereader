#pragma once
// Máquina de estados do modo rede (fase 3, ADR-0009). Pura: o App liga o Wi-Fi, faz a busca e a conexão e
// avisa aqui; aqui se decide o que vem depois e qual tela mostrar.
//
//   Off --enter--> Scanning --scanDone--> Connecting (rede salva visível, a de melhor sinal primeiro)
//                                     \-> Scanning   (há salvas mas nenhuma visível: até kAutoRescans buscas)
//                                     \-> Choosing   (nenhuma salva visível: lista de redes)
//   Choosing --choose--> Connecting (salva ou aberta) | Password (protegida, não salva ou com a senha salva
//            recusada na última tentativa) --password--> Connecting
//   Connecting --connected--> Online (alvo: Catálogos ou Receber) ; --failed--> próxima salva | Choosing
//   Online --changeNetwork--> Scanning ; Online --lost--> Connecting (a mesma rede de novo)
//   qualquer --leave--> Leaving (o App grava a intenção e reinicia)
// A senha em uso fica aqui só enquanto a conexão é tentada (apagada depois).
#include <cstddef>
#include <cstdint>
#include "netmode/Credentials.h"

namespace cyd::netmode {

enum class Target : uint8_t { Catalogs, Receive, Networks };
enum class Phase : uint8_t { Off, Scanning, Choosing, Password, Connecting, Online, Leaving };
enum class ConnectFail : uint8_t { None, NotFound, WrongPassword, Timeout, Other };

struct ScanItem {
  char ssid[kMaxSsid + 1];
  int8_t rssi;   // dBm
  bool secure;   // pede senha
};

constexpr uint8_t kMaxScan = 16;
constexpr uint8_t kAutoRescans = 2;  // buscas a mais quando nenhuma rede salva aparece (enter ou lost)

// 0..4 barras pelo RSSI (dBm): >= -55: 4, >= -65: 3, >= -75: 2, >= -85: 1, abaixo: 0.
uint8_t signalBars(int8_t rssi);

// Ordena os itens da busca por sinal (desc.), sem SSID vazio (rede oculta) e sem repetir SSID (o de melhor
// sinal fica). Devolve quantos sobraram (in place).
uint8_t tidyScan(ScanItem* items, uint8_t n);

class Session {
 public:
  void enter(Target t);
  // Resultado da busca já arrumado (tidyScan). Escolhe as salvas visíveis, pela ordem do sinal.
  void scanDone(const ScanItem* items, uint8_t n, const Credentials& saved);
  void choose(const ScanItem& item, const Credentials& saved);
  void password(const char* pass);
  void cancel();          // Password/Connecting -> Choosing; Choosing -> Leaving
  void connected();       // -> Online
  void failed(ConnectFail why);
  void lost();            // Online e caiu a conexão
  void rescan();          // Choosing -> Scanning
  void changeNetwork();   // Online -> Scanning (trocar de rede)
  void leave();
  // Troca o destino depois de conectar (console "recv on" no meio da conexão). Não muda a fase.
  void setTarget(Target t) { target_ = t; }

  Phase phase() const { return phase_; }
  Target target() const { return target_; }
  const char* ssid() const { return ssid_; }
  const char* pass() const { return pass_; }  // só em Connecting
  // Depois de connected(): a senha veio do usuário (teclado ou console) e deve ser salva.
  bool shouldSave() const { return fromUser_; }
  ConnectFail lastFail() const { return fail_; }
  const char* failedSsid() const { return failedSsid_; }
  void forgetSecret();  // apaga a senha da memória (o App chama depois de salvar ou falhar)
  // Console "wifi join": conecta direto, sem busca (salva se der certo).
  void join(const char* ssid, const char* pass);

 private:
  void startConnect(const char* ssid, const char* pass, bool fromUser);
  bool nextCandidate();

  Phase phase_ = Phase::Off;
  Target target_ = Target::Catalogs;
  char ssid_[kMaxSsid + 1] = {0};
  char pass_[kMaxPass + 1] = {0};
  bool fromUser_ = false;
  bool manual_ = false;  // a busca veio do usuário (Buscar/Trocar rede): mostra a lista, sem conectar sozinho
  uint8_t rescans_ = 0;  // buscas automáticas já repetidas desde enter/lost
  ConnectFail fail_ = ConnectFail::None;
  char failedSsid_[kMaxSsid + 1] = {0};
  // Salvas visíveis ainda não tentadas, em ordem de sinal (índices em `saved`), e cópia das senhas delas.
  uint8_t candCount_ = 0;
  uint8_t candNext_ = 0;
  SavedNetwork cand_[kMaxSaved] = {};
};

}  // namespace cyd::netmode
