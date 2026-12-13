#include "opds/XmlScanner.h"

#include <cstring>

namespace cyd::opds::detail {
namespace {

bool isWs(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
bool isNameStart(char c) {
  const auto u = static_cast<unsigned char>(c);
  return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_' || c == ':' || u >= 0x80;
}
bool isNameChar(char c) { return isNameStart(c) || (c >= '0' && c <= '9') || c == '-' || c == '.'; }
bool isAlnum(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); }

const char* localName(const char* name) {
  const char* colon = std::strrchr(name, ':');
  return colon && colon[1] ? colon + 1 : name;
}

uint16_t nameHash(const char* s) {  // FNV-1a dobrado em 16 bits
  uint32_t h = 2166136261u;
  for (; *s; ++s) h = (h ^ static_cast<uint8_t>(*s)) * 16777619u;
  return static_cast<uint16_t>(h ^ (h >> 16));
}

bool eq(const char* s, size_t n, const char* lit) { return std::strlen(lit) == n && std::memcmp(s, lit, n) == 0; }

}  // namespace

size_t encodeUtf8(uint32_t cp, char out[4]) {
  if (cp < 0x80) {
    out[0] = static_cast<char>(cp);
    return 1;
  }
  if (cp < 0x800) {
    out[0] = static_cast<char>(0xC0 | (cp >> 6));
    out[1] = static_cast<char>(0x80 | (cp & 0x3F));
    return 2;
  }
  if (cp < 0x10000) {
    out[0] = static_cast<char>(0xE0 | (cp >> 12));
    out[1] = static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
    out[2] = static_cast<char>(0x80 | (cp & 0x3F));
    return 3;
  }
  out[0] = static_cast<char>(0xF0 | (cp >> 18));
  out[1] = static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
  out[2] = static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
  out[3] = static_cast<char>(0x80 | (cp & 0x3F));
  return 4;
}

size_t decodeEntity(const char* name, size_t n, char out[4]) {
  if (eq(name, n, "amp")) return encodeUtf8('&', out);
  if (eq(name, n, "lt")) return encodeUtf8('<', out);
  if (eq(name, n, "gt")) return encodeUtf8('>', out);
  if (eq(name, n, "quot")) return encodeUtf8('"', out);
  if (eq(name, n, "apos")) return encodeUtf8('\'', out);
  if (eq(name, n, "nbsp")) return encodeUtf8(0xA0, out);
  if (n < 2 || name[0] != '#') return 0;
  const bool hex = name[1] == 'x' || name[1] == 'X';
  size_t i = hex ? 2 : 1;
  if (i >= n) return 0;
  uint32_t cp = 0;
  bool overflow = false;
  for (; i < n; ++i) {
    const char c = name[i];
    uint32_t d;
    if (c >= '0' && c <= '9') d = static_cast<uint32_t>(c - '0');
    else if (hex && c >= 'a' && c <= 'f') d = static_cast<uint32_t>(c - 'a' + 10);
    else if (hex && c >= 'A' && c <= 'F') d = static_cast<uint32_t>(c - 'A' + 10);
    else return 0;
    if (cp > 0x10FFFF) overflow = true;
    else cp = cp * (hex ? 16 : 10) + d;
  }
  const bool bad = overflow || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF) ||
                   (cp < 0x20 && cp != '\t' && cp != '\n' && cp != '\r');
  return encodeUtf8(bad ? 0xFFFD : cp, out);
}

void XmlScanner::reset() {
  st_ = St::Bom;
  entityReturn_ = St::Text;
  result_ = Status::Ok;
  depth_ = 0;
  rootSeen_ = false;
  rootClosed_ = false;
  isXmlDecl_ = false;
  quote_ = 0;
  nameLen_ = attrLen_ = entLen_ = bomLen_ = bangLen_ = dashes_ = 0;
  declDepth_ = 0;
  declQuote_ = 0;
}

void XmlScanner::emitEntity(XmlHandler& h) {
  char buf[4];
  const size_t n = decodeEntity(ent_, entLen_, buf);
  auto emit = [&](const char* p, size_t len) {
    if (entityReturn_ == St::AttrValue) h.attrData(p, len);
    else h.text(p, len);
  };
  if (n && entityReturn_ != St::AttrValue) {
    h.entityText(buf, n);
  } else if (n) {
    emit(buf, n);
  } else {  // desconhecida: passa como veio
    emit("&", 1);
    emit(ent_, entLen_);
    emit(";", 1);
  }
}

Status XmlScanner::feed(const uint8_t* data, size_t n, XmlHandler& h) {
  if (result_ != Status::Ok) return result_;
  if (rootClosed_) return Status::End;
  const char* p = reinterpret_cast<const char*>(data);
  size_t i = 0;
  while (i < n) {
    const char c = p[i];
    switch (st_) {
      case St::Bom: {
        const auto u = static_cast<unsigned char>(c);
        if (bomLen_ == 0) {
          if (u == 0xEF) { bomLen_ = 1; ++i; break; }
          if (u == 0xFF || u == 0xFE) return fail(Status::Unsupported);
          st_ = St::Text;
          break;
        }
        if ((bomLen_ == 1 && u == 0xBB) || (bomLen_ == 2 && u == 0xBF)) {
          ++i;
          if (++bomLen_ == 3) st_ = St::Text;
          break;
        }
        return fail(Status::Corrupt);
      }
      case St::Text: {
        size_t j = i;
        while (j < n && p[j] != '<' && p[j] != '&') ++j;
        if (j > i) {
          if (depth_ > 0) {
            h.text(p + i, j - i);
          } else {
            for (size_t k = i; k < j; ++k)
              if (!isWs(p[k])) return fail(Status::Corrupt);  // texto fora da raiz (JSON, binário...)
          }
          i = j;
          break;
        }
        ++i;
        if (c == '<') {
          st_ = St::TagOpen;
        } else {
          if (depth_ == 0) return fail(Status::Corrupt);
          entityReturn_ = St::Text;
          entLen_ = 0;
          st_ = St::Entity;
        }
        break;
      }
      case St::TagOpen:
        ++i;
        nameLen_ = 0;
        if (c == '/') {
          st_ = St::EndName;
        } else if (c == '!') {
          bangLen_ = 0;
          st_ = St::Bang;
        } else if (c == '?') {
          name_[nameLen_++] = '?';
          st_ = St::StartName;
        } else if (isNameStart(c)) {
          name_[nameLen_++] = c;
          st_ = St::StartName;
        } else {
          return fail(Status::Corrupt);
        }
        break;
      case St::StartName: {
        if (isNameChar(c)) {
          if (nameLen_ < kMaxName) name_[nameLen_++] = c;
          ++i;
          break;
        }
        name_[nameLen_] = '\0';
        if (name_[0] == '?') {
          if (std::strcmp(name_, "?xml") != 0 || rootSeen_) {  // outra PI: pula até "?>"
            dashes_ = 0;
            st_ = St::Pi;
            break;
          }
          isXmlDecl_ = true;
          h.startElement(name_);
        } else {
          isXmlDecl_ = false;
          if (depth_ == 0) rootSeen_ = true;
          h.startElement(localName(name_));
        }
        st_ = St::AttrsWait;
        break;
      }
      case St::AttrsWait:
        if (isWs(c)) { ++i; break; }
        ++i;
        if (c == '>' && !isXmlDecl_) {
          if (depth_ >= kMaxDepth) return fail(Status::Corrupt);
          h.startElementEnd(false);
          hashes_[depth_++] = nameHash(name_);
          st_ = St::Text;
        } else if (c == '/' && !isXmlDecl_) {
          st_ = St::SelfClose;
        } else if (c == '?' && isXmlDecl_) {
          st_ = St::PiClose;
        } else if (isNameStart(c)) {
          attrLen_ = 0;
          attr_[attrLen_++] = c;
          st_ = St::AttrName;
        } else {
          return fail(Status::Corrupt);
        }
        break;
      case St::AttrName:
        if (isNameChar(c)) {
          if (attrLen_ < kMaxName) attr_[attrLen_++] = c;
          ++i;
          break;
        }
        attr_[attrLen_] = '\0';
        st_ = St::AttrEq;
        break;
      case St::AttrEq:
        ++i;
        if (isWs(c)) break;
        if (c != '=') return fail(Status::Corrupt);
        st_ = St::AttrQuote;
        break;
      case St::AttrQuote:
        ++i;
        if (isWs(c)) break;
        if (c != '"' && c != '\'') return fail(Status::Corrupt);
        quote_ = c;
        h.attrBegin(localName(attr_));
        st_ = St::AttrValue;
        break;
      case St::AttrValue: {
        size_t j = i;
        while (j < n && p[j] != quote_ && p[j] != '&' && p[j] != '<') ++j;
        if (j > i) {
          h.attrData(p + i, j - i);
          i = j;
          break;
        }
        ++i;
        if (c == quote_) {
          h.attrEnd();
          st_ = St::AttrsWait;
        } else if (c == '&') {
          entityReturn_ = St::AttrValue;
          entLen_ = 0;
          st_ = St::Entity;
        } else {
          return fail(Status::Corrupt);  // '<' dentro de atributo
        }
        break;
      }
      case St::SelfClose:
        ++i;
        if (c != '>') return fail(Status::Corrupt);
        h.startElementEnd(true);
        h.endElement(localName(name_));
        st_ = St::Text;
        if (depth_ == 0) {
          rootClosed_ = true;
          return Status::End;
        }
        break;
      case St::PiClose:
        ++i;
        if (c != '>') return fail(Status::Corrupt);
        h.startElementEnd(true);
        h.endElement(name_);
        st_ = St::Text;
        break;
      case St::EndName:
      case St::EndWait:
        ++i;
        if (st_ == St::EndName && isNameChar(c)) {
          if (nameLen_ < kMaxName) name_[nameLen_++] = c;
          break;
        }
        if (isWs(c)) {
          st_ = St::EndWait;
          break;
        }
        if (c != '>' || nameLen_ == 0 || depth_ == 0) return fail(Status::Corrupt);
        name_[nameLen_] = '\0';
        if (hashes_[--depth_] != nameHash(name_)) return fail(Status::Corrupt);
        h.endElement(localName(name_));
        st_ = St::Text;
        if (depth_ == 0) {
          rootClosed_ = true;
          return Status::End;
        }
        break;
      case St::Bang:
        ++i;
        if (bangLen_ == 0 && c == '>') {  // "<!>"
          st_ = St::Text;
          break;
        }
        bang_[bangLen_++] = c;
        if (bang_[0] == '-') {
          if (bangLen_ == 1) break;
          if (bang_[1] != '-') return fail(Status::Corrupt);
          dashes_ = 0;
          st_ = St::Comment;
        } else if (bang_[0] == '[') {
          if (std::memcmp(bang_, "[CDATA[", bangLen_) != 0 || depth_ == 0) return fail(Status::Corrupt);
          if (bangLen_ == 7) {
            dashes_ = 0;
            st_ = St::CData;
          }
        } else {
          declDepth_ = 0;
          declQuote_ = 0;
          st_ = St::Decl;
        }
        break;
      case St::Comment:
        ++i;
        if (c == '-') {
          if (dashes_ < 2) ++dashes_;
        } else {
          if (c == '>' && dashes_ >= 2) st_ = St::Text;
          dashes_ = 0;
        }
        break;
      case St::CData: {
        if (dashes_ == 0) {
          size_t j = i;
          while (j < n && p[j] != ']') ++j;
          if (j > i) {
            h.text(p + i, j - i);
            i = j;
            break;
          }
        }
        ++i;
        if (c == ']') {
          if (dashes_ == 2) h.text("]", 1);  // guarda só os dois últimos
          else ++dashes_;
        } else if (c == '>' && dashes_ == 2) {
          dashes_ = 0;
          st_ = St::Text;
        } else {
          for (uint8_t k = 0; k < dashes_; ++k) h.text("]", 1);
          dashes_ = 0;
          h.text(&c, 1);
        }
        break;
      }
      case St::Decl:
        ++i;
        if (declQuote_) {
          if (c == declQuote_) declQuote_ = 0;
        } else if (c == '"' || c == '\'') {
          declQuote_ = c;
        } else if (c == '[') {
          if (++declDepth_ > 64) return fail(Status::Corrupt);
        } else if (c == ']') {
          if (declDepth_) --declDepth_;
        } else if (c == '>' && declDepth_ == 0) {
          st_ = St::Text;
        }
        break;
      case St::Pi:
        ++i;
        if (c == '>' && dashes_) st_ = St::Text;
        dashes_ = c == '?' ? 1 : 0;
        break;
      case St::Entity:
        ++i;
        if (c == ';') {
          emitEntity(h);
          st_ = entityReturn_;
        } else if (entLen_ < sizeof ent_ - 1 && (isAlnum(c) || c == '#')) {
          ent_[entLen_++] = c;
        } else {  // '&' solto: passa literal e reprocessa o caractere
          if (entityReturn_ == St::AttrValue) {
            h.attrData("&", 1);
            h.attrData(ent_, entLen_);
          } else {
            h.text("&", 1);
            h.text(ent_, entLen_);
          }
          st_ = entityReturn_;
          --i;
        }
        break;
    }
  }
  return Status::Ok;
}

Status XmlScanner::finish() const {
  if (result_ != Status::Ok) return result_;
  if (rootClosed_) return Status::Ok;
  if (!rootSeen_ && (st_ == St::Text || st_ == St::Bom)) return Status::Empty;
  return Status::Truncated;
}

}  // namespace cyd::opds::detail
