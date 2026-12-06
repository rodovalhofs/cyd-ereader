#include "netmode/Errors.h"

namespace cyd::netmode {

using net::NetError;
using net::TransportError;

ErrorKind classify(const net::FetchResult& r, NetError sinkError, bool wifiUp) {
  if (r.cancelled || sinkError == NetError::Cancelled || r.net == NetError::Cancelled) return ErrorKind::Cancelled;
  if (r.status == Status::Ok && sinkError == NetError::None) return ErrorKind::None;
  if (r.transport != TransportError::None && !wifiUp) return ErrorKind::NoWifi;
  switch (r.transport) {
    case TransportError::None: break;
    case TransportError::NoNetwork: return ErrorKind::NoWifi;
    case TransportError::Dns: return ErrorKind::Dns;
    case TransportError::Connect: return ErrorKind::Connect;
    case TransportError::Tls: return ErrorKind::Tls;
    case TransportError::Timeout: return ErrorKind::Timeout;
    case TransportError::Io: return ErrorKind::Incomplete;
  }
  const NetError e = sinkError != NetError::None ? sinkError : r.net;
  switch (e) {
    case NetError::HttpStatus: {
      const uint16_t s = r.httpStatus;
      if (s == 404 || s == 410) return ErrorKind::NotFound;
      if (s == 401 || s == 403) return ErrorKind::Denied;
      if (s >= 500) return ErrorKind::ServerError;
      return ErrorKind::ClientError;
    }
    case NetError::BadUrl:
    case NetError::UnsupportedScheme: return ErrorKind::BadUrl;
    case NetError::InsecureRedirect:
    case NetError::TooManyRedirects:
    case NetError::MissingLocation: return ErrorKind::Redirect;
    case NetError::Protocol:
    case NetError::HeadersTooLarge:
    case NetError::UnsupportedEncoding:
    case NetError::UnexpectedContent: return ErrorKind::BadContent;
    case NetError::TooLarge: return ErrorKind::TooLarge;
    case NetError::NoSpace:
    case NetError::WriteFailed:
    case NetError::Exists: return ErrorKind::CardFull;
    case NetError::Incomplete: return ErrorKind::Incomplete;
    case NetError::Cancelled: return ErrorKind::Cancelled;
    case NetError::None: break;
  }
  // Sem NetError: o que o parser do conteúdo devolveu.
  switch (r.status) {
    case Status::Truncated: return ErrorKind::Incomplete;
    case Status::Corrupt:
    case Status::Unsupported:
    case Status::Empty: return ErrorKind::BadContent;
    case Status::NoMemory: return ErrorKind::TooLarge;
    case Status::IoError: return ErrorKind::CardFull;
    default: break;
  }
  if (r.httpStatus >= 500) return ErrorKind::ServerError;
  if (r.httpStatus >= 400) return ErrorKind::ClientError;
  return ErrorKind::BadContent;
}

const char* errorCode(ErrorKind k) {
  switch (k) {
    case ErrorKind::None: return "nenhum";
    case ErrorKind::NoWifi: return "sem_wifi";
    case ErrorKind::Dns: return "dns";
    case ErrorKind::Connect: return "conexao";
    case ErrorKind::Tls: return "tls";
    case ErrorKind::Timeout: return "tempo";
    case ErrorKind::NotFound: return "http_404";
    case ErrorKind::Denied: return "http_negado";
    case ErrorKind::ClientError: return "http_4xx";
    case ErrorKind::ServerError: return "http_5xx";
    case ErrorKind::BadUrl: return "endereco";
    case ErrorKind::Redirect: return "redirecionamento";
    case ErrorKind::BadContent: return "conteudo";
    case ErrorKind::TooLarge: return "grande_demais";
    case ErrorKind::CardFull: return "cartao_cheio";
    case ErrorKind::Incomplete: return "incompleto";
    case ErrorKind::Cancelled: return "cancelado";
  }
  return "?";
}

}  // namespace cyd::netmode
