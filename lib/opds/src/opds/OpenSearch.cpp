#include "opds/OpenSearch.h"

#include <cstring>

#include "net/Url.h"

namespace cyd::opds {
namespace {
char lower(char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; }
bool isWs(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
}  // namespace

void OpenSearchParser::reset() {
  xml_.reset();
  result_ = Status::Ok;
  rootOk_ = rootSeen_ = inUrl_ = tmplTooLong_ = false;
  attr_ = 0;
  tmplLen_ = 0;
  typeLen_ = 0;
  bestScore_ = 0;
  type_[0] = tmpl_[0] = best_[0] = '\0';
}

Status OpenSearchParser::feed(const uint8_t* data, size_t n) {
  if (result_ != Status::Ok) return result_;
  const Status st = xml_.feed(data, n, *this);
  if (st != Status::Ok) result_ = st;
  return st;
}

Status OpenSearchParser::finish() {
  if (bestScore_) return Status::Ok;
  if (result_ != Status::Ok && result_ != Status::End) return result_;
  return Status::NotFound;
}

void OpenSearchParser::startElement(const char* local) {
  inUrl_ = false;
  attr_ = 0;
  if (local[0] == '?') return;
  if (!rootSeen_) {
    rootSeen_ = true;
    rootOk_ = std::strcmp(local, "OpenSearchDescription") == 0;
    return;
  }
  if (rootOk_ && std::strcmp(local, "Url") == 0) {
    inUrl_ = true;
    tmplLen_ = typeLen_ = 0;
    tmplTooLong_ = false;
    type_[0] = tmpl_[0] = '\0';
  }
}

void OpenSearchParser::attrBegin(const char* local) {
  attr_ = 0;
  if (!inUrl_) return;
  if (std::strcmp(local, "type") == 0) attr_ = 1;
  else if (std::strcmp(local, "template") == 0) attr_ = 2;
}

void OpenSearchParser::attrData(const char* data, size_t n) {
  if (attr_ == 1) {
    for (size_t i = 0; i < n && typeLen_ + 1u < sizeof type_; ++i) type_[typeLen_++] = lower(data[i]);
    type_[typeLen_] = '\0';
  } else if (attr_ == 2 && !tmplTooLong_) {
    if (tmplLen_ + n >= sizeof tmpl_) {
      tmplTooLong_ = true;
      return;
    }
    std::memcpy(tmpl_ + tmplLen_, data, n);
    tmplLen_ = static_cast<uint16_t>(tmplLen_ + n);
    tmpl_[tmplLen_] = '\0';
  }
}

void OpenSearchParser::startElementEnd(bool selfClosing) {
  (void)selfClosing;
  if (!inUrl_) return;
  inUrl_ = false;
  if (tmplTooLong_ || !tmplLen_ || !std::strstr(tmpl_, "{searchTerms}")) return;
  char mt[48];
  size_t o = 0;
  for (const char* p = type_; *p && *p != ';' && o + 1 < sizeof mt; ++p)
    if (!isWs(*p)) mt[o++] = *p;
  mt[o] = '\0';
  if (std::strcmp(mt, "application/atom+xml") != 0) return;
  const uint8_t score = std::strstr(type_, "profile=opds-catalog") ? 2 : 1;
  if (score > bestScore_) {
    bestScore_ = score;
    std::memcpy(best_, tmpl_, tmplLen_ + 1u);
  }
}

Status expandSearchTemplate(const char* tmpl, const char* terms, char* out, size_t cap) {
  if (cap == 0) return Status::Truncated;
  out[0] = '\0';
  // Termos aparados.
  char trimmed[128];
  const char* t = terms ? terms : "";
  while (isWs(*t)) ++t;
  size_t tn = std::strlen(t);
  while (tn && isWs(t[tn - 1])) --tn;
  if (!tn) return Status::Empty;
  if (tn >= sizeof trimmed) return Status::Truncated;
  std::memcpy(trimmed, t, tn);
  trimmed[tn] = '\0';
  char enc[3 * sizeof trimmed];
  if (net::encodeQueryComponent(trimmed, enc, sizeof enc) != Status::Ok) return Status::Truncated;

  size_t o = 0;
  bool found = false;
  bool overflow = false;
  auto put = [&](const char* s, size_t n) {
    for (size_t i = 0; i < n; ++i) {
      if (o + 1 < cap) out[o++] = s[i];
      else overflow = true;
    }
  };
  for (const char* p = tmpl; *p;) {
    if (*p != '{') {
      put(p++, 1);
      continue;
    }
    const char* close = std::strchr(p, '}');
    if (!close) {
      out[0] = '\0';
      return Status::Corrupt;
    }
    const char* name = p + 1;
    size_t nn = static_cast<size_t>(close - name);
    if (nn && name[nn - 1] == '?') --nn;  // opcional
    const char* colon = static_cast<const char*>(std::memchr(name, ':', nn));
    if (colon) {  // {prefixo:nome}
      nn -= static_cast<size_t>(colon + 1 - name);
      name = colon + 1;
    }
    const bool optional = close[-1] == '?';
    auto is = [&](const char* lit) { return std::strlen(lit) == nn && std::memcmp(name, lit, nn) == 0; };
    if (is("searchTerms")) {
      put(enc, std::strlen(enc));
      found = true;
    } else if (!optional) {
      if (is("startPage") || is("startIndex")) put("1", 1);
      else if (is("count")) put("25", 2);
      else if (is("language")) put("*", 1);
      else if (is("inputEncoding") || is("outputEncoding")) put("UTF-8", 5);
    }
    p = close + 1;
  }
  if (!found) {
    out[0] = '\0';
    return Status::Corrupt;
  }
  if (overflow) {
    out[0] = '\0';
    return Status::Truncated;
  }
  out[o] = '\0';
  return Status::Ok;
}

}  // namespace cyd::opds
