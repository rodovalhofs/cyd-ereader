#include "opds/JsonScanner.h"

#include <cstring>

#include "opds/XmlScanner.h"  // encodeUtf8

namespace cyd::opds::detail {
namespace {

bool isWs(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
bool isDigit(char c) { return c >= '0' && c <= '9'; }
bool isExp(char c) { return c == 'e' || c == 'E'; }

// Subestados do número (RFC 8259 §6).
enum : uint8_t { kNStart = 1, kNMinus, kNZero, kNInt, kNDot, kNFrac, kNExp, kNExpSign, kNExpDigits };

// Próximo subestado com o caractere c; 0 = c não continua o número.
uint8_t numStep(uint8_t s, char c) {
  const bool d = isDigit(c);
  switch (s) {
    case kNStart: return c == '-' ? kNMinus : c == '0' ? kNZero : d ? kNInt : 0;
    case kNMinus: return c == '0' ? kNZero : d ? kNInt : 0;
    case kNZero: return c == '.' ? kNDot : isExp(c) ? kNExp : 0;
    case kNInt: return d ? kNInt : c == '.' ? kNDot : isExp(c) ? kNExp : 0;
    case kNDot: return d ? kNFrac : 0;
    case kNFrac: return d ? kNFrac : isExp(c) ? kNExp : 0;
    case kNExp: return (c == '+' || c == '-') ? kNExpSign : d ? kNExpDigits : 0;
    case kNExpSign:
    case kNExpDigits: return d ? kNExpDigits : 0;
  }
  return 0;
}
bool numComplete(uint8_t s) { return s == kNZero || s == kNInt || s == kNFrac || s == kNExpDigits; }

const char* const kLiterals[] = {"true", "false", "null"};

int hexVal(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

// Tamanho sem a última sequência UTF-8, se o corte a deixou incompleta.
size_t utf8Cut(const char* s, size_t n) {
  size_t i = n, cont = 0;
  while (i > 0 && cont < 3 && (static_cast<uint8_t>(s[i - 1]) & 0xC0) == 0x80) {
    --i;
    ++cont;
  }
  if (i == 0) return n;
  const auto lead = static_cast<uint8_t>(s[i - 1]);
  const size_t need = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;
  return need > 1 && cont + 1 < need ? i - 1 : n;
}

}  // namespace

void JsonScanner::reset() {
  st_ = St::Value;
  result_ = Status::Ok;
  started_ = inKey_ = hasKey_ = keyCut_ = false;
  depth_ = keyLen_ = hex_ = num_ = litPos_ = 0;
  lit_ = 0;
  cp_ = high_ = 0;
  arrays_ = 0;
  key_[0] = '\0';
}

void JsonScanner::out(JsonHandler& h, const char* d, size_t n) {
  if (!inKey_) {
    h.data(d, n);
    return;
  }
  const size_t room = kMaxKey - keyLen_;
  const size_t m = n < room ? n : room;
  std::memcpy(key_ + keyLen_, d, m);
  keyLen_ = static_cast<uint8_t>(keyLen_ + m);
  if (m < n) keyCut_ = true;
}

void JsonScanner::flushHigh(JsonHandler& h) {
  if (!high_) return;
  high_ = 0;
  char b[4];
  out(h, b, encodeUtf8(0xFFFD, b));
}

void JsonScanner::unicode(JsonHandler& h, uint16_t u) {
  if (u >= 0xD800 && u <= 0xDBFF) {
    flushHigh(h);
    high_ = u;
    return;
  }
  uint32_t cp = u;
  if (u >= 0xDC00 && u <= 0xDFFF) {
    cp = high_ ? 0x10000u + ((static_cast<uint32_t>(high_) - 0xD800u) << 10) + (u - 0xDC00u) : 0xFFFDu;
    high_ = 0;
  } else {
    flushHigh(h);
  }
  char b[4];
  out(h, b, encodeUtf8(cp, b));
}

void JsonScanner::close(JsonHandler& h) {
  h.end();
  st_ = depth_ ? St::Next : St::Done;
}

Status JsonScanner::feed(const uint8_t* data, size_t n, JsonHandler& h) {
  if (result_ != Status::Ok) return result_;
  if (st_ == St::Done) return Status::End;
  const char* p = reinterpret_cast<const char*>(data);
  size_t i = 0;
  while (i < n) {
    const char c = p[i];
    // Estados estruturais (os seis primeiros do enum) pulam brancos; o BOM só antes do valor raiz.
    if (st_ <= St::Next && (isWs(c) || (!started_ && (c == '\xEF' || c == '\xBB' || c == '\xBF')))) {
      ++i;
      continue;
    }
    switch (st_) {
      case St::FirstValue:
        if (c == ']') {
          ++i;
          --depth_;
          close(h);
          break;
        }
        st_ = St::Value;
        [[fallthrough]];
      case St::Value: {
        const char* key = hasKey_ ? key_ : nullptr;
        hasKey_ = false;
        started_ = true;
        if (c == '{' || c == '[') {
          if (depth_ >= kMaxDepth) return fail();
          ++i;
          const bool arr = c == '[';
          h.begin(key, arr ? JsonValue::Array : JsonValue::Object);
          if (arr) arrays_ |= 1u << depth_;
          else arrays_ &= ~(1u << depth_);
          ++depth_;
          st_ = arr ? St::FirstValue : St::FirstKey;
        } else if (c == '"') {
          ++i;
          h.begin(key, JsonValue::String);
          st_ = St::Str;
        } else if (c == '-' || isDigit(c)) {
          h.begin(key, JsonValue::Number);
          num_ = kNStart;
          st_ = St::Num;
        } else if (c == 't' || c == 'f' || c == 'n') {
          h.begin(key, JsonValue::Literal);
          lit_ = c == 't' ? 0 : c == 'f' ? 1 : 2;
          litPos_ = 0;
          st_ = St::Lit;
        } else {
          return fail();
        }
        break;
      }
      case St::FirstKey:
        if (c == '}') {
          ++i;
          --depth_;
          close(h);
          break;
        }
        [[fallthrough]];
      case St::Key:
        if (c != '"') return fail();
        ++i;
        inKey_ = true;
        keyLen_ = 0;
        keyCut_ = false;
        st_ = St::Str;
        break;
      case St::Colon:
        if (c != ':') return fail();
        ++i;
        hasKey_ = true;
        st_ = St::Value;
        break;
      case St::Next: {
        const bool arr = (arrays_ >> (depth_ - 1)) & 1u;
        ++i;
        if (c == ',') {
          st_ = arr ? St::Value : St::Key;
        } else if (c == (arr ? ']' : '}')) {
          --depth_;
          close(h);
        } else {
          return fail();
        }
        break;
      }
      case St::Str: {
        size_t j = i;
        while (j < n && p[j] != '"' && p[j] != '\\' && static_cast<uint8_t>(p[j]) >= 0x20) ++j;
        if (j > i) {
          flushHigh(h);
          out(h, p + i, j - i);
          i = j;
          break;
        }
        ++i;
        if (c == '\\') {
          st_ = St::Esc;
        } else if (c != '"') {
          return fail();  // controle cru dentro da string
        } else {
          flushHigh(h);
          if (inKey_) {
            inKey_ = false;
            if (keyCut_) keyLen_ = static_cast<uint8_t>(utf8Cut(key_, keyLen_));
            key_[keyLen_] = '\0';
            st_ = St::Colon;
          } else {
            close(h);
          }
        }
        break;
      }
      case St::Esc: {
        ++i;
        char d;
        switch (c) {
          case '"':
          case '\\':
          case '/': d = c; break;
          case 'b': d = '\b'; break;
          case 'f': d = '\f'; break;
          case 'n': d = '\n'; break;
          case 'r': d = '\r'; break;
          case 't': d = '\t'; break;
          case 'u':
            st_ = St::Hex;
            hex_ = 0;
            cp_ = 0;
            continue;
          default: return fail();
        }
        flushHigh(h);
        out(h, &d, 1);
        st_ = St::Str;
        break;
      }
      case St::Hex: {
        const int v = hexVal(c);
        if (v < 0) return fail();
        ++i;
        cp_ = static_cast<uint16_t>((cp_ << 4) | v);
        if (++hex_ == 4) {
          st_ = St::Str;
          unicode(h, cp_);
        }
        break;
      }
      case St::Num: {
        size_t j = i;
        uint8_t s = num_;
        for (uint8_t nx; j < n && (nx = numStep(s, p[j])) != 0; ++j) s = nx;
        if (j > i) {
          h.data(p + i, j - i);
          num_ = s;
          i = j;
          break;  // o número pode continuar no próximo pedaço
        }
        if (!numComplete(num_)) return fail();
        close(h);  // c é relido no estado seguinte
        break;
      }
      case St::Lit:
        if (c != kLiterals[lit_][litPos_]) return fail();
        ++i;
        if (!kLiterals[lit_][++litPos_]) close(h);
        break;
      case St::Done: break;
    }
    if (st_ == St::Done) return Status::End;
  }
  return Status::Ok;
}

Status JsonScanner::finish(JsonHandler& h) {
  if (result_ != Status::Ok) return result_;
  if (st_ == St::Num && depth_ == 0 && numComplete(num_)) close(h);  // número solto na raiz: só o fim o termina
  if (st_ == St::Done) return Status::Ok;
  return started_ ? Status::Truncated : Status::Empty;
}

}  // namespace cyd::opds::detail
