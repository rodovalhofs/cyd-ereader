# ADR-0012 — Armazenamento: livros em `/books`, dados do firmware em `/.cyd`, calibração e Wi-Fi na NVS, troca segura em FAT

**Status:** Aceita (05/12/2026).

## Contexto

- O progresso, as configurações e o índice precisam de gravação atômica (RNF-07). No FatFs, renomear
  para um nome que já existe falha. Por isso, "gravar temporário + renomear por cima" não funciona sem
  um passo extra **(comportamento do `f_rename` do FatFs; confirmar na implementação)**.
- O toque precisa funcionar sem cartão para a tela "Insira o cartão microSD" (RF-03). As senhas de Wi-Fi
  não podem ficar em texto puro no SD (RNF-16).
- Decisão do usuário de 05/12/2026 (P-06): as **subpastas de `/books` aparecem como coleções**.
- Mover um livro para outra coleção não deve fazer perder o progresso.

## Decisão

1. **Livros do usuário em `/books/`.** Cada subpasta é uma **coleção**, com aninhamento de até 4 níveis.
   A biblioteca navega por pastas: na raiz, primeiro "Continuar lendo" (Fase 5), depois as coleções e
   depois os livros soltos, tudo em ordem alfabética pt-BR, sem diferenciar acentos nem caixa. Pastas e
   arquivos que começam com `.` são ignorados.
2. **Dados do firmware em `/.cyd/`** (layout completo na arquitetura §7). O usuário não precisa mexer
   nessa pasta. Apagá-la só custa refazer caches e perder o progresso.
3. **Identidade do livro (`BookId`):** FNV-1a de 64 bits sobre (tamanho do arquivo + primeiros 4.096
   bytes), em 16 dígitos hexadecimais. Ela sobrevive a renomear e mover. Arquivos idênticos copiados em
   dois lugares compartilham o progresso, o que é aceitável.
4. **Troca segura** (`store::writeAtomically`):
   1. grava `X.tmp` e faz *flush*;
   2. se `X` existe, renomeia para `X.bak`;
   3. renomeia `X.tmp` para `X`;
   4. apaga `X.bak`.

   Na leitura: se `X` falta ou está inválido, usa `X.bak`; se ambos faltam, usa os padrões. Arquivos
   pequenos, em texto `chave=valor`, com `versao=` na primeira linha e linhas desconhecidas ignoradas.
5. **NVS** (partição `nvs` de 20 KB, ADR-0001) só para:
   - calibração do toque;
   - redes Wi-Fi (Fase 3);
   - **guarda de boot** (RNF-08): o `BookId` aberto, gravado ao abrir e apagado ao sair ou dormir;
   - perfil de painel forçado (opcional).

   Todo o resto fica no SD (RF-42).
6. **Memória RTC** para o estado do sono profundo e a intenção de saída do modo rede (ADR-0009/0010).
7. **Frequência de gravação do progresso:** no máximo uma gravação por virada, adiada até 3 s (RF-08),
   e imediata ao sair, dormir ou entrar no modo rede.

## Alternativas consideradas

- **Tudo na NVS.** Pequena demais para índice e progresso de centenas de livros, e com desgaste da
  flash.
- **Identificar o livro pelo caminho.** Perderia o progresso ao mover o livro para uma coleção.
- **Biblioteca plana, varrendo subpastas** (proposta anterior da P-06). Rejeitada pelo usuário.
- **SPIFFS/LittleFS interno para configurações.** Cria dois lugares de verdade. O SD já é obrigatório
  para ler.

## Consequências

- Na Fase 1, cada pasta é listada ao entrar nela, com nomes numa arena de tamanho fixo. O índice
  persistente (`library.idx`) chega na Fase 2, quando os metadados de EPUB passam a custar caro.
- O cálculo do `BookId` lê 4 KB por livro novo, uma vez só (guardado no índice na Fase 2).
- Um livro problemático (RNF-08) fica marcado no seu `progress.txt`, com `problema=1`.
