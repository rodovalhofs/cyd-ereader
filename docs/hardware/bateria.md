# Guia de montagem da bateria — CYD2USB

> **Status: decisão provisória, não verificada na placa.** Este guia segue o ADR-0010 e os requisitos
> RNF-19 e RF-47. O esquemático consultado pelo ADR é do CYD de uma USB (V0.1, 2022). **O esquemático do
> CYD2USB não foi verificado.** Os itens marcados como **(não verificado)** precisam de confirmação no
> multímetro ou no datasheet antes de você seguir em frente.
>
> Este guia é apoio técnico. Antes de montar, valide o desenho com quem tiver experiência em
> eletrônica de potência e baterias de lítio.

## 1. Visão geral

A placa **não tem carregador nem entrada de bateria**. A montagem usa só hardware externo, sem modificar a
CYD2USB:

```
célula 1S ─► módulo de carga com proteção ─► chave liga/desliga ─► boost 5 V ─► P1 (VIN + GND)
                                                    │
                                                    └─► divisor 100 kΩ/100 kΩ + 100 nF ─► P3 (GPIO35 + GND)
```

- **Carregar e usar ao mesmo tempo não é suportado.** Durante a carga, a chave fica desligada (ADR-0010,
  item 2). Carregar enquanto lê exige módulo com *power-path*, que fica como melhoria futura.
- **Uso normal:** a bateria alimenta a placa pela entrada VIN do conector P1, passando pelo boost de 5 V.
- **A USB continua servindo** para gravar o firmware e para depurar (ADR-0010).

## 2. Lista de materiais

| Item | Especificação | Observação |
|---|---|---|
| Célula | Li-ion ou LiPo, 1S, 3,7 V nominal, **com proteção** (PCM na célula ou no módulo) | Ver §8 (segurança) para células reaproveitadas |
| Módulo de carga | USB 1S com proteção contra sobrecarga, descarga profunda e curto | Exemplo de classe: TP4056 + DW01A. **(não verificado neste projeto)** |
| Chave | Liga/desliga, de corte real (SPST) | Dimensionar para a corrente do boost. Valor a definir |
| Boost 5 V | Saída de 5 V, **sem auto-desligamento por carga baixa** | Evitar módulos "power bank" com corte por corrente mínima. Conferir o datasheet **(não verificado)** |
| Diodo Schottky | Em série na saída do boost, para o VIN | Modelo e corrente a definir pela corrente do boost. O ADR não especifica |
| Resistores | 2 × 100 kΩ | Divisor de tensão. Tolerância e potência a definir |
| Capacitor | 100 nF cerâmico | Filtro no nó do divisor |
| Conector | PicoBlade 1,25 mm, 4 vias (P1 e P3 segundo o PINS.md) | Conferir o número de vias no seu lote. **(não verificado)** |
| Fios | Bitola compatível com a corrente do boost | Valor a definir |
| Ferramentas | Multímetro, ferro de solda, termoretrátil | — |

## 3. Esquema de ligação (ASCII)

Nós da ligação:

- **A** = saída da chave (depois da chave, antes do boost). É o ponto de medição da bateria.
- **G** = GND comum (negativo da célula, GND do boost, GND do P1 e GND do P3).

```
   CÉLULA 1S            MÓDULO DE CARGA 1S                 CHAVE            BOOST 5 V
   (3,7 V nominal)      com proteção                       liga/desliga     sem auto-desligamento

   (+) ──────────────►  B+ ─────────► OUT+ ──────────────► [ CHAVE ] ──► A ──► IN+   OUT+ ──►|── ──► P1 VIN
   (-) ──────────────►  B- ─────────► OUT- ───────────────────────────────────► IN-   OUT- ──────► P1 GND ─┐
                                                                                                          │
                                                                                                       G (comum)
                                                                                      P3 GND ───────────┘

   DIVISOR DE MEDIÇÃO (ligado ao nó A e a G)

        A ──── R1 100 kΩ ────┬──── P3 pino IO35 (GPIO35, ADC)
                             │
                           R2 100 kΩ
                             │
                          C 100 nF ──── G
                             │
                             G
```

Legenda:

- `►|──` é o diodo Schottky, com o ânodo no lado do boost e o cátodo no lado do VIN.
- A célula, o módulo de carga, a chave e o boost ficam no **lado positivo** da cadeia. O negativo é comum a
  todos os blocos, com o GND da placa.

## 4. Conexões passo a passo

Faça as conexões **nesta ordem**, com a chave **desligada** e a USB **desconectada**.

1. Monte o módulo de carga com a célula, sem nenhuma carga ligada à saída OUT.
2. Ligue **OUT+ do módulo → um terminal da chave**. Ligue o **outro terminal da chave ao nó A**.
3. Ligue **OUT− do módulo → IN− do boost** e **nó A → IN+ do boost** (o terminal positivo de entrada).
4. Monte o **divisor** entre o nó A e o GND comum: R1 (100 kΩ) do nó A ao ponto de medição; R2 (100 kΩ)
   do ponto de medição ao GND; C (100 nF) do ponto de medição ao GND.
5. Ligue o **ponto de medição do divisor → pino IO35 do P3** (**confirmar a posição do pino antes**, §5).
6. Ligue **GND do P3 → GND comum**.
7. Monte o **Schottky** na saída do boost: ânodo no OUT+ do boost, cátodo no pino **VIN do P1**.
   Confirme a polaridade com o multímetro (§5, etapa B4).
8. Ligue **OUT− do boost → GND do P1**, e **GND do P1 → GND comum**.
9. Antes de energizar, faça a conferência final da Etapa C do §5.

## 5. Conferências com multímetro — **antes** de conectar

Faça estas conferências **antes de soldar ou encaixar** no conector da placa. As etapas B são feitas com a
placa **desconectada** da bateria.

### Etapa A — placa só com USB

1. Conecte a USB ao PC. **Não** conecte nada aos conectores P1 e P3.
2. **Identifique o GND do P1 e do P3.** Use o modo de continuidade (bipe) entre cada pino e um ponto de
   GND conhecido (a carcaça da USB ou o GND de um pino de cabeçalho confirmado).
   - **Esperado:** o pino de GND dá bipe com o GND conhecido.
   - **Registre:** pino do P1 que é GND ______ | pino do P3 que é GND ______
3. **Confirme a ordem dos pinos do P3 (P-12).** O ADR-0010 registra duas fontes que **divergem**:
   - esquemático do CYD original [A1]: 1 = IO21, 2 = IO22, 3 = IO35, 4 = GND;
   - PINS.md [F2]: GND, IO35, IO22, IO21.
   Com a placa só alimentada pela USB, o multímetro sozinho **não diferencia IO35 de IO22**. Antes de
   ligar qualquer fio no P3, confirme a pinagem no esquemático do **CYD2USB** ou por teste no firmware
   (ver etapa A4).
   - **Registre:** ordem do P3 confirmada por ______ (esquemático / teste) | resultado ______
4. **Teste com firmware (procedimento proposto, não verificado).** Com o firmware de diagnóstico rodando,
   aplique uma tensão **baixa e conhecida** (por exemplo, 1,0 V de uma fonte de bancada) em série com
   100 kΩ, em cada pino candidato. Observe qual pino o diagnóstico lê como mV próximos do aplicado.
   - Não aplique mais de 3,3 V. Não aplique tensão em pinos que o firmware usa como saída (GPIO21 é o
     backlight). Este teste **não foi validado** neste projeto: confirme o método com quem conhece o
     firmware antes.
5. **Verifique o VIN do P1.** Com só a USB ligada, meça a tensão VIN × GND.
   - **Registre:** ______ V. **Não presuma** um valor: a relação entre o VIN e o barramento de 5 V
     depende do MOSFET Q1 (ADR-0010, item 1), e a leitura não foi verificada.
6. **Desconecte a USB** e confirme que a placa desligou.

### Etapa B — módulo e divisor na bancada (placa desconectada)

1. **Tensão da célula.** Meça a célula com o multímetro antes de ligá-la ao módulo.
   - **Registre:** ______ V.
   - Se a célula estiver abaixo de **~2,5 V**, não a use (ver §8).
2. **Módulo de carga.** Carregue a célula pelo módulo, com a chave desligada. Confira que a saída OUT está
   desligada (sem carga) e que a tensão de OUT é igual à da célula.
   - **Registre:** OUT+ ______ V | OUT− ______ V (referência)
3. **Divisor.** Monte R1 e R2 e o capacitor **fora da placa**. Ligue R1 ao OUT+ com a chave ligada. Meça o
   ponto central com o GND de referência.
   - **Esperado:** cerca de **metade** da tensão de OUT+ (divisor 1:2, com R1 = R2).
   - **Registre:** ponto central ______ V | tensão da célula ______ V | razão ______
4. **Boost.** Ligue OUT+ e OUT− da célula (via chave) ao IN do boost, sem carga na saída.
   - **Esperado:** saída de **5 V** (ajuste de fábrica do módulo) **(conferir no módulo)**.
   - **Registre:** saída em vazio ______ V
   - Teste com uma **carga leve** (valor a definir) e confirme que a saída continua em 5 V e que o módulo
     não corta. Esse teste confirma o item "sem auto-desligamento" do §2 **(não verificado)**.
5. **Schottky.** Com o boost ligado e carga leve, meça a tensão antes e depois do diodo.
   - **Registre:** antes ______ V | depois ______ V | queda ______ mV
   - Confirme que a folga sobre a alimentação dos reguladores da placa é suficiente. O ADR-0010 cita a
     necessidade de folga para o AMS1117 (regulador de 3,3 V), mas **o valor mínimo não está documentado**.
     **(não verificado)**
6. **Chave.** Com a chave desligada, confirme que a saída do boost cai a zero.
   - **Registre:** ______ V (esperado: próximo de zero)

### Etapa C — antes de energizar a placa com a bateria

- [ ] Todas as conexões do §4 estão feitas e revisadas.
- [ ] Não há curto entre OUT+ e GND (confira com o multímetro no modo de resistência, com a célula
      desconectada).
- [ ] Os valores das etapas B estão anotados.
- [ ] A USB está **desconectada**.
- [ ] A chave está **desligada**.

## 6. Primeira energização

1. Com a USB desconectada e a chave **desligada**, encaixe o conector do boost no P1 (VIN e GND) e o fio do
   divisor no P3 (IO35 e GND), conforme confirmado em §5.
2. Ligue a **chave**. Meça VIN × GND no P1: deve estar próximo de 5 V.
   - **Registre:** ______ V
3. Se a tensão estiver fora da faixa esperada, **desligue a chave** e revise a ligação antes de continuar.
4. Ligue o firmware de diagnóstico e confira a tensão do GPIO35 (mV) e a tensão estimada (RF-47). Compare
   com o multímetro (ver `docs/teste-hardware.md`, §11).
5. **Desligue a chave** antes de conectar a USB de novo. O ADR-0010 registra que, sem o Schottky, a regra é
   desligar a chave antes de ligar a USB. **Mesmo com o Schottky, mantenha essa regra até a validação
   (não verificado).**

## 7. Chave liga/desliga — por que existe

- Os reguladores da placa (dois AMS1117-3.3 e o CH340C, alimentados pelo barramento de 5 V) **continuam
  ligados no sono profundo** pelo esquemático do CYD original (ADR-0010, [A1]). Logo, o sono profundo
  **não desliga a placa**. Ele reduz o consumo, mas não o zera **(interpretação; medir, M-16)**.
- A **chave** é o único desligamento real: com ela aberta, a placa não recebe energia e o consumo é zero.
- Para guardar o aparelho por dias, use a chave. O sono profundo serve para pausas.

## 8. Segurança

> **Leia antes de montar.** Baterias de lítio podem pegar fogo ou explodir se forem danificadas,
> sobrecarregadas, descarregadas em excesso ou curto-circuitadas.

- **Use sempre célula com proteção** (PCM na célula ou no módulo de carga). Não ligue célula sem proteção
  diretamente à placa.
- **Nunca faça curto** entre os terminais da célula, nem entre OUT+ e GND. Não deixe ferramentas metálicas
  sobre a bateria.
- **Carregue sem supervisão** apenas em local seguro, sobre superfície não inflamável, e com o módulo de
  carga previsto. Não carregue dentro do estojo nem perto de material inflamável.
- **Célula inchada, quente, com cheiro, vazamento ou danos:** pare de usar. Não carregue. Descarte em
  ponto de coleta de pilhas e baterias.
- **Descarga profunda:** se a célula estiver abaixo de **~2,5 V**, descarte. Não tente recuperar.
- **Reaproveitar bateria de celular:**
  - Mantenha a **placa de proteção (PCB)** soldada à célula. Ela é o que impede sobrecarga e descarga
    profunda.
  - Solde os fios **nas abas da placa de proteção**, nunca diretamente na célula.
  - Descarte a célula se estiver **inchada**, com **tensão abaixo de ~2,5 V** ou com danos físicos.
  - Não confie em célula reaproveitada sem medir a capacidade e a tensão.
- **Solda:** use ferro com temperatura controlada e tempo curto, para não aquecer a célula.
- **Chave e fios:** isole todas as conexões com termoretrátil. Evite fios soltos perto dos pinos da placa.

## 9. Pontos não verificados

Resumo do que **ainda não foi confirmado** e precisa de teste na placa ou de consulta ao datasheet:

| Item | Situação | Como confirmar |
|---|---|---|
| Pinagem do P1 (VIN, GND) e do P3 (IO35, GND) no **CYD2USB** | Fontes divergem (ADR-0010) | Esquemático do CYD2USB ou teste (§5, etapas A2 a A4). Pergunta **P-12** |
| Relação entre VIN e o barramento de 5 V | Não verificada | Medição (§5, etapa A5) |
| Módulo de carga (ex.: TP4056 + DW01A) | Exemplo de classe, não verificado | Datasheet do módulo escolhido |
| Boost sem auto-desligamento com carga baixa | Comportamento comum, não verificado | Teste com carga leve (§5, etapa B4) |
| Folga de tensão para os AMS1117 | Não documentada no ADR | Medição com a placa (§5, etapa B5) |
| Valor e modelo do Schottky | A definir | Pela corrente do boost |
| Ligação do VIN com a USB ligada | Sem limite de risco verificado | Não ligar USB e bateria juntas até validação (§6) |
| Corrente em sono profundo | Não medida (P-07, M-16) | `docs/teste-hardware.md`, §10 |
| Despertar pelo toque e pelo BOOT | Não validado (P-07) | `docs/teste-hardware.md`, §10 |
| Leitura do GPIO35 pelo ADC | Faixa de 150 a 2.450 mV com atenuação de 12 dB (ADR-0010) | Calibração no multímetro (RF-47) |

## 10. Referências

- `docs/adr/0010-energia-e-bateria.md`, decisão de energia e bateria (base deste guia).
- `docs/requisitos.md`, RF-47, RF-48, RNF-09, RNF-19, M-15, M-16 e P-07, P-08, P-12.
- `docs/arquitetura.md`, §13 (energia e bateria) e §15 (`bateria.instalada`, `bateria.divisor_x1000`).
- `docs/teste-hardware.md`, §10 (energia) e §11 (bateria).
- PINS.md e esquemático do CYD original: citados como [F2] e [A1] no ADR-0010. Não estão neste repositório.
