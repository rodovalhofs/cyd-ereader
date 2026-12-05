# ADR-0010 — Energia e bateria de lítio: módulo externo de carga + boost no VIN, divisor no GPIO35 e despertar pelo toque

**Status:** Aceita (05/12/2026). **Toda a parte elétrica é uma decisão provisória, a validar no
hardware.** O esquemático consultado é do CYD de uma USB (V0.1, 2022). O do CYD2USB não foi verificado.

## Contexto

- Decisão do usuário de 05/12/2026 (P-08): uso portátil com **bateria de lítio**. Economia de energia é
  prioridade: sono profundo, backlight apagado na inatividade e indicador de bateria.
- **A placa não tem carregador nem entrada de bateria.** Pelo esquemático do CYD original [A1]:
  - o pino **VIN do conector P1** passa por um MOSFET P (AO3401, Q1) até o barramento de 5 V;
  - a USB chega ao mesmo barramento por um diodo Schottky (1N5819W, D1);
  - **dois AMS1117-3.3** geram 3,3 V, um para o ESP32 e outro para a TFT;
  - o CH340C (USB-serial) é alimentado pelos 3,3 V.
- O AMS1117 precisa de ~1,2 V de margem e por isso não funciona direto com uma célula de lítio
  [A11, secundária]. A corrente quiescente citada é da ordem de 5 mA [A10, secundária, não verificada no
  datasheet]. Logo, a placa deve consumir **na faixa de mA mesmo em sono profundo** **(interpretação;
  medir)**.
- GPIOs livres nos conectores: 22 e 27 (CN1) e **35** (P3, só entrada, sem pull interno) [F2]. Só o
  GPIO35 tem ADC1 (ADC1_CH7) [A4]. O ADC1 funciona com Wi-Fi e o ADC2 não [F16]. Com atenuação de 12 dB,
  a faixa mensurável é **150–2.450 mV** [A4].
- Despertar [A3]: o `ext0` e o `ext1` aceitam GPIOs RTC, entre eles 0 e 32–39. No ESP32 clássico, o
  `ext1` só tem `ALL_LOW` e `ANY_HIGH`. O `ext0` mantém os periféricos RTC ligados. A documentação não diz
  se `ext0` e `ext1` podem ser usados juntos.
- No esquemático [A2]:
  - o `/PENIRQ` do XPT2046 vai ao GPIO36, com **pull-up externo de 10 kΩ (R3)**;
  - o botão BOOT (GPIO0) tem pull-up de 10 kΩ (R2);
  - o gate do MOSFET do backlight (GPIO21) tem **pull-down de 10 kΩ (R10)**, então o backlight apaga
    quando o GPIO flutua no sono profundo.

## Decisão

### Hardware externo recomendado (sem modificar a placa)

```
 [Célula Li-ion/LiPo 1S] ──► [Módulo carregador USB 1S com proteção] ──OUT+──► [Chave liga/desliga]
                                                                                     │
                                       ┌──────────── divisor (R1/R2 + 100 nF) ───────┤
                                       ▼                                             ▼
                              P3 pino IO35 (ADC)                     [Boost 5 V, sem auto-desligamento]
                              P3 pino GND                                            │ 5 V
                                                                       (Schottky em série, recomendado)
                                                                                     ▼
                                                                    P1 pino VIN  +  P1 pino GND
```

1. **Célula 1S** (Li-ion/LiPo, 3,7 V nominal) com proteção: PCM na célula ou no módulo de carga.
2. **Módulo carregador USB 1S com proteção** contra sobrecarga, descarga profunda e curto. É a classe
   comum "TP4056 + DW01A" **(exemplo, não verificado neste projeto)**. Durante a carga, a chave fica
   desligada: carregar e usar ao mesmo tempo exigiria um módulo com *power-path*, que fica como melhoria.
3. **Chave liga/desliga** entre a saída protegida (OUT+) e o boost. Esse é o **desligamento real**, com
   consumo zero da placa.
4. **Conversor boost para 5 V que não desligue sozinho com carga baixa.** Evite módulos "power bank" com
   corte por corrente mínima, porque cortariam o aparelho em sono profundo **(comportamento comum;
   conferir no datasheet do módulo)**.
5. **Saída de 5 V → conector P1: VIN e GND** (Molex PicoBlade 1,25 mm, 4 vias [F2]). Coloque um
   **Schottky em série** na saída do boost. Motivo: com Q1 conduzindo, a USB ligada ao PC poderia
   realimentar o boost **(interpretação do esquemático [A1])**. Confira no multímetro se o barramento de
   5 V fica com folga para o AMS1117 [A11]. Sem o diodo, a regra é **desligar a chave antes de ligar a
   USB**.
6. **Medição da bateria:** um divisor de dois resistores iguais, de **100 kΩ + 100 kΩ**, ligado entre o
   OUT+ (depois da chave) e o GND, com o ponto central no **GPIO35** (P3), mais **100 nF** do nó ao GND.
   - Faixa: 4,2 V → 2,1 V, dentro de 150–2.450 mV a 12 dB [A4] (cálculo).
   - Consumo: ~21 µA a 4,2 V, só com a chave ligada (cálculo).
   - A ordem dos pinos do P3 diverge entre as fontes: o esquemático [A1] mostra 1 = IO21, 2 = IO22,
     3 = IO35, 4 = GND, e o PINS.md [F2] lista GND, IO35, IO22, IO21. **Confirme com o multímetro antes
     de soldar.**
7. **Opção avançada (pós-1.0, só documentada):** retrabalhar a placa trocando os AMS1117 por um LDO de
   baixa corrente quiescente, alimentado direto pela célula, sem boost. Há relatos de redução para frações
   de mA [A10, secundária]. Exige solda SMD e não é a solução padrão.

### Firmware

8. **Estados de energia** (`power::PowerPolicy`, módulo puro):
   - **Ativo → Escurecido** (backlight baixo) após `dimAfter`;
   - **→ Tela apagada** (backlight 0 por PWM e painel em *sleep*) após `offAfter`;
   - **→ Sono profundo** após `sleepAfter`.
   Qualquer toque em Escurecido ou Tela apagada volta a Ativo, sem virar a página. Os tempos ficam em
   `settings.txt`. Valores iniciais: 60 s, 120 s e 10 min (parâmetros, ajustáveis).
9. **Sem espera ativa:** o laço principal dorme entre as consultas de toque e verifica o nível do GPIO36
   antes de ler o SPI do toque. Na Fase 5, avaliar *light sleep* com despertar por GPIO na tela apagada
   (qualquer GPIO pode acordar do *light sleep* [A3]).
10. **Despertar do sono profundo:**
    - **`ext0` no GPIO36 em nível baixo** (toque), aproveitando o pull-up externo R3 [A2]. Antes de
      dormir, o firmware deixa o XPT2046 em *power-down* com o PENIRQ habilitado **(conferir no datasheet
      do XPT2046)**.
    - **`ext1` (`ALL_LOW`) só no GPIO0** (BOOT), como segunda fonte.
    - **Validar no hardware:** (a) se `ext0` + `ext1` funcionam juntos; (b) se o toque acorda de fato;
      (c) a corrente em sono profundo.
    - Contra despertar acidental (aparelho na bolsa): se, depois de acordar por toque, o toque continuar
      pressionado por alguns segundos, o firmware volta a dormir só com o `ext1` (BOOT).
11. **Antes de dormir:** grava o progresso, põe o painel em *sleep*, coloca o backlight em 0 (o R10
    garante o desligamento [A2]), grava na memória RTC o livro e a posição, e retém em nível alto os
    pinos do LED RGB (ativo em nível baixo [A1]) para ele não acender fraco **(validar)**.
12. **Ao acordar:** se o motivo for `ext0`/`ext1` e houver livro na memória RTC, reabre direto na página
    (cenário 1 dos requisitos).
13. **Bateria** (`power::BatteryGauge`, puro):
    - lê o GPIO35 com atenuação de 12 dB, mV calibrados (`analogReadMilliVolts`), média de N amostras;
    - multiplica pela razão do divisor, guardada em `settings.txt` e calibrada contra um multímetro;
    - converte em % por uma tabela de descarga típica de Li-ion. É uma estimativa, e a tabela é ajustada
      com uma descarga medida na Fase 5;
    - abaixo do limiar "fraca", mostra aviso; abaixo de "crítica", salva e dorme só com o despertar pelo
      BOOT;
    - se `battery.installed = 0` (padrão), o indicador fica oculto.

## Alternativas consideradas

- **Célula direto no VIN, sem boost.** O AMS1117 fica sem margem e entrega menos de 3,3 V [A11].
  Rejeitada.
- **Célula + LDO injetando 3,3 V no conector CN1.** Realimenta a saída dos AMS1117 e o barramento da
  placa. É arriscado sem retrabalho. Rejeitada como padrão.
- **Medir a bateria no GPIO27 (CN1).** É ADC2 e falha com Wi-Fi [F16]. O GPIO22 não tem ADC. Rejeitadas.
- **Despertar só pelo BOOT.** Mais simples, mas pior para o uso: o botão fica na placa, possivelmente
  dentro do case. Fica como plano B se o `ext0` no GPIO36 falhar.

## Consequências

- Novos requisitos: RF-47 (indicador de bateria), RF-48 (dormir/acordar), RNF-19 (hardware de bateria)
  e M-15/M-16 (ver `docs/requisitos.md`).
- O sono profundo serve para pausas. Para guardar o aparelho por dias, use a **chave**. A autonomia real
  só será conhecida depois de medir (checklist de hardware).
- A Fase 1 já entrega backlight por PWM, apagar por inatividade, "Dormir" manual com despertar e a
  leitura de tensão no diagnóstico. A política completa e o indicador na barra ficam na Fase 5.
