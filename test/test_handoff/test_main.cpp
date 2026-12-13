// Testes de lib/handoff (issue #45): a intenção que atravessa a troca de app, em cada origem x destino, e o
// descarte da intenção velha, corrompida ou de outro formato.
#include <unity.h>

#include <cstring>
#include <initializer_list>

#include "handoff/Intent.h"
using namespace cyd::handoff;
void setUp() {}
void tearDown() {}

static RestartIntent make(IntentKind k, const char* path, NetTarget t = NetTarget::None) {
  RestartIntent in;
  in.kind = k;
  std::strncpy(in.path, path, sizeof in.path - 1);
  in.netTarget = t;
  return in;
}

// Grava como um app e lê como o outro, depois de um esp_restart.
static Verdict hop(const RestartIntent& in, RestartIntent& out) {
  uint8_t buf[kWireSize];
  encode(in, buf);
  return decode(buf, sizeof buf, true, out);
}

// ---- Leitor -> Rede ----

static void test_leitor_rede_catalogos_na_colecao() {
  RestartIntent out;
  TEST_ASSERT_EQUAL(Verdict::Ok, hop(make(IntentKind::Library, "/books/ficcao", NetTarget::Catalogs), out));
  TEST_ASSERT_EQUAL(NetTarget::Catalogs, out.netTarget);
  TEST_ASSERT_EQUAL(IntentKind::Library, out.kind);
  TEST_ASSERT_EQUAL_STRING("/books/ficcao", out.path);
}

// Receber com o livro aberto: a volta é o livro na mesma posição.
static void test_leitor_rede_receber_com_livro_na_posicao() {
  RestartIntent in = make(IntentKind::Book, "/books/a b/Livro.epub", NetTarget::Receive);
  in.useOffset = true;
  in.chapter = 7;
  in.offset = 123456;
  RestartIntent out;
  TEST_ASSERT_EQUAL(Verdict::Ok, hop(in, out));
  TEST_ASSERT_EQUAL(NetTarget::Receive, out.netTarget);
  TEST_ASSERT_EQUAL(IntentKind::Book, out.kind);
  TEST_ASSERT_TRUE(out.useOffset);
  TEST_ASSERT_EQUAL_UINT16(7, out.chapter);
  TEST_ASSERT_EQUAL_UINT32(123456, out.offset);
  TEST_ASSERT_EQUAL_STRING("/books/a b/Livro.epub", out.path);
}

// "APP rede" pela serial pede a lista de redes; None também chega como None (a Rede abre a lista).
static void test_leitor_rede_redes_e_nenhuma() {
  RestartIntent out;
  TEST_ASSERT_EQUAL(Verdict::Ok, hop(make(IntentKind::Library, "/books", NetTarget::Networks), out));
  TEST_ASSERT_EQUAL(NetTarget::Networks, out.netTarget);
  TEST_ASSERT_EQUAL(Verdict::Ok, hop(make(IntentKind::Library, "/books", NetTarget::None), out));
  TEST_ASSERT_EQUAL(NetTarget::None, out.netTarget);
  TEST_ASSERT_EQUAL_STRING("/books", out.path);
}

// ---- Rede -> Leitor ----

static void test_rede_leitor_biblioteca_na_colecao() {
  RestartIntent out;
  TEST_ASSERT_EQUAL(Verdict::Ok, hop(make(IntentKind::Library, "/books/Contos/Machado"), out));
  TEST_ASSERT_EQUAL(IntentKind::Library, out.kind);
  TEST_ASSERT_EQUAL_STRING("/books/Contos/Machado", out.path);
  TEST_ASSERT_EQUAL(NetTarget::None, out.netTarget);
}

// "Ler agora" do livro baixado: sem posição, o Leitor usa o progresso salvo do livro (nenhum, se é novo).
static void test_rede_leitor_ler_agora_sem_posicao() {
  RestartIntent out;
  out.useOffset = true;
  out.chapter = 9;
  TEST_ASSERT_EQUAL(Verdict::Ok, hop(make(IntentKind::Book, "/books/baixado.epub"), out));
  TEST_ASSERT_EQUAL(IntentKind::Book, out.kind);
  TEST_ASSERT_FALSE(out.useOffset);
  TEST_ASSERT_EQUAL_UINT16(0, out.chapter);
  TEST_ASSERT_EQUAL_UINT32(0, out.offset);
  TEST_ASSERT_EQUAL_STRING("/books/baixado.epub", out.path);
}

// "Sair": a Rede devolve a origem que o Leitor deixou, sem a tela da Rede; o livro volta na mesma posição.
static void test_rede_leitor_sair_volta_ao_livro_na_posicao() {
  RestartIntent fromReader = make(IntentKind::Book, "/books/x.epub", NetTarget::Catalogs);
  fromReader.useOffset = true;
  fromReader.chapter = 3;
  fromReader.offset = 4321;
  RestartIntent atNet;
  const Verdict v = hop(fromReader, atNet);
  TEST_ASSERT_EQUAL(Verdict::Ok, v);
  RestartIntent atReader;
  TEST_ASSERT_EQUAL(Verdict::Ok, hop(exitIntent(v, atNet), atReader));
  TEST_ASSERT_EQUAL(IntentKind::Book, atReader.kind);
  TEST_ASSERT_TRUE(atReader.useOffset);
  TEST_ASSERT_EQUAL_UINT16(3, atReader.chapter);
  TEST_ASSERT_EQUAL_UINT32(4321, atReader.offset);
  TEST_ASSERT_EQUAL_STRING("/books/x.epub", atReader.path);
  TEST_ASSERT_EQUAL(NetTarget::None, atReader.netTarget);
}

// Sem intenção válida na entrada da Rede, o "Sair" volta à raiz da biblioteca (não ao lixo lido).
static void test_rede_leitor_sair_sem_intencao_vai_a_raiz() {
  RestartIntent garbage = make(IntentKind::Book, "/lixo", NetTarget::Receive);
  for (Verdict v : {Verdict::Empty, Verdict::NotSoftwareReset, Verdict::BadSum}) {
    const RestartIntent back = exitIntent(v, garbage);
    TEST_ASSERT_EQUAL(IntentKind::Library, back.kind);
    TEST_ASSERT_EQUAL_STRING("/books", back.path);
    TEST_ASSERT_EQUAL(NetTarget::None, back.netTarget);
  }
}

// ---- descarte ----

// Formato na NVS (o mesmo para os dois apps; mudar exige subir a versão): magic "CYDI" @0, versão @4, tipo @5,
// tela @6, usa posição @7, offset @8, capítulo @12, caminho[160] @14, soma FNV-1a dos bytes 0..175 @176.
constexpr size_t kKind = 5, kTarget = 6, kUseOffset = 7, kPath = 14, kSum = 176;

static uint32_t fnv1a(const uint8_t* p, size_t n) {
  uint32_t h = 2166136261u;
  for (size_t i = 0; i < n; ++i) h = (h ^ p[i]) * 16777619u;
  return h;
}

// Refaz a soma depois de mexer num campo: o descarte tem de vir da validação do campo, não da soma.
static void reseal(uint8_t (&b)[kWireSize]) {
  const uint32_t h = fnv1a(b, kSum);
  for (int i = 0; i < 4; ++i) b[kSum + i] = uint8_t(h >> (8 * i));
}

static void sealed(uint8_t (&b)[kWireSize]) {
  RestartIntent in = make(IntentKind::Book, "/books/x.epub", NetTarget::Catalogs);
  in.useOffset = true;
  in.chapter = 2;
  encode(in, b);
}

static void test_formato_e_soma_de_referencia() {
  TEST_ASSERT_EQUAL_HEX32(0xE40C292Cu, fnv1a(reinterpret_cast<const uint8_t*>("a"), 1));  // vetor do FNV-1a
  uint8_t b[kWireSize];
  sealed(b);
  TEST_ASSERT_EQUAL_MEMORY("CYDI", b, 4);
  TEST_ASSERT_EQUAL_UINT8(1, b[4]);
  TEST_ASSERT_EQUAL_UINT8(uint8_t(IntentKind::Book), b[kKind]);
  TEST_ASSERT_EQUAL_UINT8(uint8_t(NetTarget::Catalogs), b[kTarget]);
  TEST_ASSERT_EQUAL_UINT8(1, b[kUseOffset]);
  TEST_ASSERT_EQUAL_UINT8(2, b[12]);
  TEST_ASSERT_EQUAL_STRING("/books/x.epub", reinterpret_cast<const char*>(b + kPath));
  const uint8_t before[4] = {b[kSum], b[kSum + 1], b[kSum + 2], b[kSum + 3]};
  reseal(b);
  TEST_ASSERT_EQUAL_MEMORY(before, b + kSum, 4);
}

// Sentinela: um descarte não escreve na saída.
static RestartIntent sentinel() { return make(IntentKind::Library, "/intocado"); }
static void assertUntouched(const RestartIntent& out) { TEST_ASSERT_EQUAL_STRING("/intocado", out.path); }

static void test_vazia() {
  uint8_t b[kWireSize];
  sealed(b);
  RestartIntent out = sentinel();
  TEST_ASSERT_EQUAL(Verdict::Empty, decode(b, 0, true, out));
  assertUntouched(out);
}

// Energia, panic, WDT, brownout ou sono: a intenção ficou de uma troca que não aconteceu.
static void test_reset_que_nao_e_por_software() {
  uint8_t b[kWireSize];
  sealed(b);
  RestartIntent out = sentinel();
  TEST_ASSERT_EQUAL(Verdict::NotSoftwareReset, decode(b, sizeof b, false, out));
  assertUntouched(out);
}

static void test_magic_errado() {
  uint8_t b[kWireSize];
  sealed(b);
  b[0] = 'X';
  reseal(b);
  RestartIntent out = sentinel();
  TEST_ASSERT_EQUAL(Verdict::BadMagic, decode(b, sizeof b, true, out));
  assertUntouched(out);
}

// Outra versão do formato (o outro slot com outro firmware): pelo campo ou pelo tamanho.
static void test_versao_errada() {
  uint8_t b[kWireSize];
  sealed(b);
  RestartIntent out = sentinel();
  TEST_ASSERT_EQUAL(Verdict::BadVersion, decode(b, sizeof b - 1, true, out));
  b[4] = 2;
  reseal(b);
  TEST_ASSERT_EQUAL(Verdict::BadVersion, decode(b, sizeof b, true, out));
  assertUntouched(out);
}

static void test_soma_errada() {
  uint8_t b[kWireSize];
  sealed(b);
  b[kPath + 3] ^= 0x01;
  RestartIntent out = sentinel();
  TEST_ASSERT_EQUAL(Verdict::BadSum, decode(b, sizeof b, true, out));
  sealed(b);
  b[kSum] ^= 0x80;
  TEST_ASSERT_EQUAL(Verdict::BadSum, decode(b, sizeof b, true, out));
  assertUntouched(out);
}

static void test_campos_fora_da_faixa() {
  const size_t at[] = {kKind, kKind, kTarget, kUseOffset};
  const uint8_t bad[] = {uint8_t(IntentKind::None), 3, 4, 2};
  for (size_t i = 0; i < 4; ++i) {
    uint8_t b[kWireSize];
    sealed(b);
    b[at[i]] = bad[i];
    reseal(b);
    RestartIntent out = sentinel();
    TEST_ASSERT_EQUAL(Verdict::BadField, decode(b, sizeof b, true, out));
    assertUntouched(out);
  }
}

// 159 caracteres é o limite; um caminho com os 160 bytes preenchidos não tem terminador.
static void test_caminho_no_limite_de_160_bytes() {
  char longest[160];
  std::memset(longest, 'a', 159);
  longest[0] = '/';
  longest[159] = '\0';
  RestartIntent out;
  TEST_ASSERT_EQUAL(Verdict::Ok, hop(make(IntentKind::Book, longest), out));
  TEST_ASSERT_EQUAL_STRING(longest, out.path);

  RestartIntent full = make(IntentKind::Book, "");
  std::memset(full.path, 'b', sizeof full.path);  // sem terminador na memória: a gravação corta em 159
  TEST_ASSERT_EQUAL(Verdict::Ok, hop(full, out));
  TEST_ASSERT_EQUAL_size_t(159, std::strlen(out.path));

  uint8_t b[kWireSize];
  sealed(b);
  std::memset(b + kPath, 'c', 160);
  reseal(b);
  out = sentinel();
  TEST_ASSERT_EQUAL(Verdict::BadPath, decode(b, sizeof b, true, out));
  assertUntouched(out);
}

static void test_descricao_para_a_serial() {
  RestartIntent in = make(IntentKind::Book, "/books/a.epub");
  in.useOffset = true;
  in.chapter = 3;
  in.offset = 1234;
  char line[256];
  describe(in, line, sizeof line);
  TEST_ASSERT_EQUAL_STRING("tipo=livro pos=1 cap=3 off=1234 caminho=\"/books/a.epub\"", line);
  TEST_ASSERT_EQUAL_STRING("soma", name(Verdict::BadSum));
  TEST_ASSERT_EQUAL_STRING("receber", name(NetTarget::Receive));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_leitor_rede_catalogos_na_colecao);
  RUN_TEST(test_leitor_rede_receber_com_livro_na_posicao);
  RUN_TEST(test_leitor_rede_redes_e_nenhuma);
  RUN_TEST(test_rede_leitor_biblioteca_na_colecao);
  RUN_TEST(test_rede_leitor_ler_agora_sem_posicao);
  RUN_TEST(test_rede_leitor_sair_volta_ao_livro_na_posicao);
  RUN_TEST(test_rede_leitor_sair_sem_intencao_vai_a_raiz);
  RUN_TEST(test_formato_e_soma_de_referencia);
  RUN_TEST(test_vazia);
  RUN_TEST(test_reset_que_nao_e_por_software);
  RUN_TEST(test_magic_errado);
  RUN_TEST(test_versao_errada);
  RUN_TEST(test_soma_errada);
  RUN_TEST(test_campos_fora_da_faixa);
  RUN_TEST(test_caminho_no_limite_de_160_bytes);
  RUN_TEST(test_descricao_para_a_serial);
  return UNITY_END();
}
