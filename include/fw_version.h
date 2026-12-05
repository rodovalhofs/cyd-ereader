// Versão do firmware (docs/versionamento.md). Fonte única: [cyd] version no platformio.ini.
//   CYD_FW_VERSION  SemVer puro, "0.2.0" (build_flags)
//   CYD_FW_BUILD    SemVer + metadados de build, "0.2.0+g1a2b3c4" ou "0.2.0+g1a2b3c4.dirty"
//                   (tools/version.py gera cyd_build_info.h no diretório de build)
#pragma once

#ifndef CYD_FW_VERSION
#error "CYD_FW_VERSION ausente: defina [cyd] version no platformio.ini"
#endif

#if __has_include("cyd_build_info.h")
#include "cyd_build_info.h"
#endif

#ifndef CYD_FW_BUILD
#define CYD_FW_BUILD CYD_FW_VERSION  // sem git no build: só a versão
#endif
