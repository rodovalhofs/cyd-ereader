#include "xml/Tokenizer.h"

#include <cstring>
#include "text/Utf8.h"

namespace cyd::xml {
namespace {
struct NamedEntity {
  char name[9];
  uint16_t cp;
};
constexpr NamedEntity kEntities[] = {
#include "xml/EntityTable.inc"
};

bool isSpace(uint8_t c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }
bool isAlpha(uint8_t c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
bool isDigit(uint8_t c) { return c >= '0' && c <= '9'; }
bool isNameStart(uint8_t c) { return isAlpha(c) || c == '_' || c == ':' || c >= 0x80; }
bool isEntChar(uint8_t c) { return isAlpha(c) || isDigit(c) || c == '#'; }
constexpr char kCdata[] = "[CDATA[";

// Valor de uma referência numérica ("#65", "#x41"); kReplacement se inválida; 0 se não for numérica.
char32_t numericRef(const char* s, size_t n) {
  if (n < 2 || s[0] != '#') return 0;
  size_t i = 1;
  uint32_t base = 10;
  if (s[1] == 'x' || s[1] == 'X') {
    base = 16;
    i = 2;
  }
  if (i >= n) return 0;
  uint32_t v = 0;
  for (; i < n; ++i) {
    const char c = s[i];
    uint32_t d;
    if (c >= '0' && c <= '9') d = static_cast<uint32_t>(c - '0');
    else if (base == 16 && c >= 'a' && c <= 'f') d = static_cast<uint32_t>(c - 'a' + 10);
    else if (base == 16 && c >= 'A' && c <= 'F') d = static_cast<uint32_t>(c - 'A' + 10);
    else return 0;
    v = v * base + d;
    if (v > 0x10FFFF) v = 0x110000;  // satura: inválido de qualquer jeito
  }
  if (v == 0 || v > 0x10FFFF || (v >= 0xD800 && v <= 0xDFFF)) return text::kReplacement;
  return static_cast<char32_t>(v);
}
}  // namespace

const char* localName(const char* name) {
  const char* c = std::strrchr(name, ':');
  return c ? c + 1 : name;
}

char32_t namedEntity(const char* name, size_t len) {
  size_t lo = 0, hi = sizeof(kEntities) / sizeof(kEntities[0]);
  while (lo < hi) {
    const size_t mid = (lo + hi) / 2;
    const char* k = kEntities[mid].name;
    int cmp = std::strncmp(k, name, len);
    if (cmp == 0 && k[len] != '\0') cmp = 1;  // k é mais longo que name
    if (cmp == 0) return kEntities[mid].cp;
    if (cmp < 0) lo = mid + 1;
    else hi = mid;
  }
  return 0;
}

void Tokenizer::reset(Handler& h) {
  h_ = &h;
  st_ = St::Text;
  bom_ = 0;
  outLen_ = 0;
  recoveries_ = 0;
}

void Tokenizer::outFlush() {
  if (outLen_) h_->text(outBuf_, outLen_);
  outLen_ = 0;
}

void Tokenizer::out(const char* s, size_t n) {
  if (n == 0) return;
  if (outLen_ + n > sizeof(outBuf_)) {
    outFlush();
    if (n >= sizeof(outBuf_)) {
      h_->text(s, n);
      return;
    }
  }
  std::memcpy(outBuf_ + outLen_, s, n);
  outLen_ = static_cast<uint8_t>(outLen_ + n);
}

void Tokenizer::emitEntityLiteral() {
  ++recoveries_;
  if (entRet_ == St::Text) {
    out("&", 1);
    out(ent_, entLen_);
  } else {
    attrChar('&');
    for (uint8_t i = 0; i < entLen_; ++i) attrChar(static_cast<uint8_t>(ent_[i]));
  }
}

void Tokenizer::entityDone(bool terminated) {
  char32_t cp = 0;
  if (terminated && entLen_ > 0) {
    cp = ent_[0] == '#' ? numericRef(ent_, entLen_) : namedEntity(ent_, entLen_);
  }
  if (cp == 0) {
    emitEntityLiteral();
    if (terminated) {
      if (entRet_ == St::Text) out(";", 1);
      else attrChar(';');
    }
  } else {
    char u[4];
    const size_t n = text::encodeUtf8(cp, u);
    if (entRet_ == St::Text) out(u, n);
    else
      for (size_t i = 0; i < n; ++i) attrChar(static_cast<uint8_t>(u[i]));
  }
  st_ = entRet_;
}

void Tokenizer::nameChar(uint8_t c) {
  if (nameLen_ < kMaxName) name_[nameLen_++] = static_cast<char>(c);
}

void Tokenizer::attrBegin() {
  inValue_ = false;
  curTrunc_ = false;
  curLen_ = 0;
  attrValid_ = attrCount_ < kMaxAttrs && static_cast<size_t>(attrUsed_) + 2 < kAttrBuffer;
  if (!attrValid_) ++recoveries_;
  curName_ = attrUsed_;
}

void Tokenizer::attrChar(uint8_t c) {
  if (!attrValid_) return;
  // Reserva: 1 NUL para o valor (+1 para o nome enquanto ainda no nome).
  const size_t reserve = inValue_ ? 1 : 2;
  const size_t cap = inValue_ ? kMaxValue : kMaxName;
  if (curLen_ < cap && attrUsed_ + reserve < kAttrBuffer) {
    attrBuf_[attrUsed_++] = static_cast<char>(c);
    ++curLen_;
  } else if (!curTrunc_) {
    curTrunc_ = true;
    ++recoveries_;
  }
}

void Tokenizer::attrNameEnd() {
  if (!attrValid_ || inValue_) return;
  attrBuf_[attrUsed_++] = '\0';
  if (curLen_ == 0) attrValid_ = false;  // atributo sem nome: descartado
  inValue_ = true;
  curValue_ = attrUsed_;
  curLen_ = 0;
  curTrunc_ = false;
}

void Tokenizer::attrCommit() {
  attrNameEnd();
  if (!attrValid_) {
    attrUsed_ = curName_;  // devolve o espaço
    return;
  }
  attrBuf_[attrUsed_++] = '\0';
  slots_[attrCount_++] = AttrSlot{curName_, curValue_, curLen_, curTrunc_};
  attrValid_ = false;
}

void Tokenizer::emitStart(bool selfClosing) {
  outFlush();
  name_[nameLen_] = '\0';
  Attr attrs[kMaxAttrs];
  for (uint8_t i = 0; i < attrCount_; ++i)
    attrs[i] = Attr{attrBuf_ + slots_[i].nameOff, attrBuf_ + slots_[i].valueOff, slots_[i].valueLen, slots_[i].truncated};
  h_->startElement(name_, attrs, attrCount_);
  if (selfClosing) h_->endElement(name_);
  st_ = St::Text;
}

void Tokenizer::emitEnd() {
  outFlush();
  name_[nameLen_] = '\0';
  h_->endElement(name_);
  st_ = St::Text;
}

void Tokenizer::feed(const uint8_t* d, size_t n) {
  size_t i = 0;
  size_t runStart = SIZE_MAX;  // início de um trecho de texto no pedaço atual (sem cópia)
  auto flushRun = [&](size_t end) {
    if (runStart != SIZE_MAX && end > runStart) out(reinterpret_cast<const char*>(d + runStart), end - runStart);
    runStart = SIZE_MAX;
  };
  while (i < n) {
    const uint8_t c = d[i];
    if (bom_ < 3) {  // BOM UTF-8 só no início do fluxo
      static constexpr uint8_t kBom[3] = {0xEF, 0xBB, 0xBF};
      if (c == kBom[bom_]) {
        ++bom_;
        ++i;
        continue;
      }
      bom_ = 3;
    }
    switch (st_) {
      case St::Text:
        if (c == '<') {
          flushRun(i);
          st_ = St::TagOpen;
        } else if (c == '&') {
          flushRun(i);
          entLen_ = 0;
          entRet_ = St::Text;
          st_ = St::Entity;
        } else if (runStart == SIZE_MAX) {
          runStart = i;
        }
        ++i;
        break;
      case St::Entity:
        if (c == ';') {
          entityDone(true);
          ++i;
        } else if (isEntChar(c) && entLen_ < kMaxEntity) {
          ent_[entLen_++] = static_cast<char>(c);
          ++i;
        } else {
          entityDone(false);  // reprocessa c no estado de volta
        }
        break;
      case St::TagOpen:
        if (c == '/') {
          nameLen_ = 0;
          st_ = St::EndName;
          ++i;
        } else if (c == '!') {
          aux_ = 0;
          st_ = St::DeclStart;
          ++i;
        } else if (c == '?') {
          aux_ = 0;
          st_ = St::Pi;
          ++i;
        } else if (isNameStart(c)) {
          nameLen_ = 0;
          attrCount_ = 0;
          attrUsed_ = 0;
          attrValid_ = false;
          st_ = St::StartName;
        } else {
          ++recoveries_;
          out("<", 1);
          st_ = St::Text;
        }
        break;
      case St::StartName:
        if (isSpace(c)) st_ = St::BeforeAttr;
        else if (c == '>') emitStart(false);
        else if (c == '/') st_ = St::SelfClose;
        else if (c == '<') {
          ++recoveries_;
          emitStart(false);
          st_ = St::TagOpen;
        } else nameChar(c);
        ++i;
        break;
      case St::BeforeAttr:
        if (isSpace(c)) {
          ++i;
        } else if (c == '>') {
          emitStart(false);
          ++i;
        } else if (c == '/') {
          st_ = St::SelfClose;
          ++i;
        } else if (c == '<') {
          ++recoveries_;
          emitStart(false);
          st_ = St::TagOpen;
          ++i;
        } else {
          attrBegin();
          st_ = St::AttrName;
        }
        break;
      case St::AttrName:
        if (c == '=') {
          attrNameEnd();
          st_ = St::BeforeValue;
          ++i;
        } else if (isSpace(c)) {
          attrNameEnd();
          st_ = St::AfterAttrName;
          ++i;
        } else if (c == '>' || c == '/' || c == '<') {
          attrCommit();
          st_ = St::BeforeAttr;
        } else {
          attrChar(c);
          ++i;
        }
        break;
      case St::AfterAttrName:
        if (isSpace(c)) {
          ++i;
        } else if (c == '=') {
          st_ = St::BeforeValue;
          ++i;
        } else {
          attrCommit();
          st_ = St::BeforeAttr;
        }
        break;
      case St::BeforeValue:
        if (isSpace(c)) {
          ++i;
        } else if (c == '"' || c == '\'') {
          quote_ = c;
          st_ = St::ValueQuoted;
          ++i;
        } else if (c == '>') {
          attrCommit();
          st_ = St::BeforeAttr;
        } else {
          st_ = St::ValueUnquoted;
        }
        break;
      case St::ValueQuoted:
        if (c == quote_) {
          attrCommit();
          st_ = St::BeforeAttr;
        } else if (c == '&') {
          entLen_ = 0;
          entRet_ = St::ValueQuoted;
          st_ = St::Entity;
        } else {
          attrChar(c);
        }
        ++i;
        break;
      case St::ValueUnquoted:
        if (isSpace(c) || c == '>' || c == '<') {
          attrCommit();
          st_ = St::BeforeAttr;  // reprocessa
        } else if (c == '&') {
          entLen_ = 0;
          entRet_ = St::ValueUnquoted;
          st_ = St::Entity;
          ++i;
        } else {
          attrChar(c);
          ++i;
        }
        break;
      case St::SelfClose:
        if (c == '>') {
          emitStart(true);
          ++i;
        } else if (isSpace(c)) {
          ++i;
        } else {
          ++recoveries_;
          st_ = St::BeforeAttr;
        }
        break;
      case St::EndName:
        if (c == '>') emitEnd();
        else if (isSpace(c)) st_ = St::EndRest;
        else if (c == '<') {
          ++recoveries_;
          emitEnd();
          st_ = St::TagOpen;
        } else nameChar(c);
        ++i;
        break;
      case St::EndRest:
        if (c == '>') emitEnd();
        else if (c == '<') {
          emitEnd();
          st_ = St::TagOpen;
        }
        ++i;
        break;
      case St::DeclStart:  // depois de "<!": "--" comentário, "[CDATA[" ou declaração
        if (aux_ == 0 && c == '-') {
          aux_ = 1;
          ++i;
        } else if (aux_ == 1) {
          if (c == '-') {
            aux_ = 0;
            st_ = St::Comment;
            ++i;
          } else {
            aux_ = 0;
            st_ = St::Decl;
          }
        } else if (c == '[') {
          aux_ = 1;
          st_ = St::DeclCdata;
          ++i;
        } else {
          aux_ = 0;
          st_ = St::Decl;
        }
        break;
      case St::DeclCdata:
        if (c == static_cast<uint8_t>(kCdata[aux_])) {
          ++i;
          if (++aux_ == sizeof(kCdata) - 1) {
            aux_ = 0;
            st_ = St::CData;
          }
        } else {
          aux_ = 1;  // já passou um '[': profundidade 1 dentro da declaração
          st_ = St::Decl;
        }
        break;
      case St::Comment:
        if (c == '>' && aux_ >= 2) {
          st_ = St::Text;
        } else if (c == '-') {
          if (aux_ < 2) ++aux_;
        } else {
          aux_ = 0;
        }
        ++i;
        break;
      case St::CData:
        if (c == ']') {
          if (aux_ < 2) ++aux_;
          else out("]", 1);  // "]]]": o mais antigo é texto
        } else if (c == '>' && aux_ >= 2) {
          st_ = St::Text;
        } else {
          if (aux_) out("]]", aux_);
          aux_ = 0;
          out(reinterpret_cast<const char*>(&c), 1);
        }
        ++i;
        break;
      case St::Decl:  // <!DOCTYPE ...[ subconjunto interno ]> e afins: pula
        if (c == '[') {
          if (aux_ < 255) ++aux_;
        } else if (c == ']') {
          if (aux_) --aux_;
        } else if (c == '>' && aux_ == 0) {
          st_ = St::Text;
        }
        ++i;
        break;
      case St::Pi:
        if (c == '>' && aux_) st_ = St::Text;
        aux_ = c == '?';
        ++i;
        break;
    }
  }
  if (st_ == St::Text) flushRun(n);
  outFlush();
}

void Tokenizer::finish() {
  if (st_ == St::Entity && entRet_ == St::Text) {
    emitEntityLiteral();
  } else if (st_ == St::CData && aux_) {
    out("]]", aux_);
  } else if (st_ != St::Text && st_ != St::Comment && st_ != St::CData) {
    ++recoveries_;  // tag/declaração inacabada: descartada
  }
  outFlush();
  st_ = St::Text;
}
}  // namespace cyd::xml
