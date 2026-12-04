# Efeitos nativos

Todos os efeitos são C++ nativo, em tempo real e independentes por dispositivo e canal:

- Não alocam memória nem usam locks durante o processamento.
- Os parâmetros podem ser alterados de qualquer thread e mudam com rampa suave, sem estalos.
- Ligar e desligar o efeito (bypass) faz crossfade.
- Cada parâmetro tem um `id` estável, usado por presets e IPC.

| Efeito | `id` | Implementação |
|---|---|---|
| Equalizador de 16 bandas | `eq` | [equalizer.hpp](../effects/include/eqx/effects/equalizer.hpp) |
| Volume / mudo de saída | `output` | [gain_stage.hpp](../effects/include/eqx/effects/gain_stage.hpp) |
| Bass Boost | `bass_boost` | [bass_boost.hpp](../effects/include/eqx/effects/bass_boost.hpp) |
| Intensificador de Graves | `bass_enhancer` | [bass_enhancer.hpp](../effects/include/eqx/effects/bass_enhancer.hpp) |
| Intensificador de Agudos | `treble_enhancer` | [treble_enhancer.hpp](../effects/include/eqx/effects/treble_enhancer.hpp) |
| Loudness | `loudness` | [loudness.hpp](../effects/include/eqx/effects/loudness.hpp) |
| Surround | `surround` | [surround.hpp](../effects/include/eqx/effects/surround.hpp) |
| Espacial (HRTF / binaural) | `spatial` | [spatial.hpp](../effects/include/eqx/effects/spatial.hpp) |
| Compressor | `compressor` | [dynamics.hpp](../effects/include/eqx/effects/dynamics.hpp) |
| Limitador | `limiter` | [dynamics.hpp](../effects/include/eqx/effects/dynamics.hpp) |
| Crossover | `crossover` | [crossover.hpp](../effects/include/eqx/effects/crossover.hpp) |

## Cadeia por dispositivo
Cada dispositivo de saída tem sua própria cadeia, independente das outras:

`eq → bass_boost → bass_enhancer → treble_enhancer → loudness → surround → spatial → plugin1 → plugin2 → compressor → output → channels → limiter → sync → master → medidor`

Todos os efeitos começam desligados, exceto `eq` (plano) e `output`. Com essa configuração, a
cadeia padrão é transparente. O crossover tem várias saídas e será ligado pelo Routing Engine
(Fase 04).

## Equalizador de 16 bandas
Funciona como EQ gráfico (bandas *peaking* a cada ~2/3 de oitava, de 25 Hz a 18 kHz) ou como EQ
paramétrico. Cada banda tem frequência, Q, ganho e tipo de filtro próprios.

| Parâmetro | Faixa | Padrão |
|---|---|---|
| `preamp` | −24 a +24 dB | 0 dB |
| `band<N>.gain` (N = 1–16) | −24 a +24 dB | 0 dB |
| `band<N>.frequency` | 20 Hz–20 kHz | 25 Hz … 18 kHz (log) |
| `band<N>.q` | 0,1–10 | 1,41 |
| `band<N>.type` | 0 peaking, 1 low shelf, 2 high shelf, 3 passa-baixa, 4 passa-alta, 5 passa-faixa, 6 notch, 7 all-pass | 0 |
| `band<N>.enabled` | 0 ou 1 | 1 |

Bandas que não alteram o sinal (por exemplo, *peaking* em 0 dB) não gastam CPU.

## Volume de saída (`output`)
| Parâmetro | Faixa | Padrão |
|---|---|---|
| `gain` | −60 a +12 dB | 0 dB |
| `mute` | 0 ou 1 | 0 |

## Bass Boost
Realce dos graves com filtro *low-shelf*.

| Parâmetro | Faixa | Padrão |
|---|---|---|
| `frequency` | 20–250 Hz | 80 Hz |
| `gain` | 0 a +18 dB | +6 dB |
| `q` | 0,3–2,0 | 0,707 |

## Intensificador de Graves
Graves psicoacústicos. O efeito gera harmônicos das notas graves acima da frequência de corte.
O ouvido "reconstrói" a fundamental, então caixas pequenas parecem tocar graves que fisicamente
não reproduzem. Ao contrário do Bass Boost, quase não adiciona energia abaixo do corte, por isso
não sobrecarrega os alto-falantes.

| Parâmetro | Faixa | Padrão |
|---|---|---|
| `frequency` | 40–250 Hz (corte) | 100 Hz |
| `drive` | 0–1 (intensidade dos harmônicos) | 0,5 |
| `mix` | 0–1 | 0,4 |

## Intensificador de Agudos
Excitador harmônico. O efeito isola a banda aguda, gera harmônicos e os mistura de volta. Dá
presença e "ar" sem a aspereza de um simples aumento de agudos.

| Parâmetro | Faixa | Padrão |
|---|---|---|
| `frequency` | 1–12 kHz | 3,5 kHz |
| `drive` | 0–1 | 0,5 |
| `mix` | 0–1 | 0,3 |

## Loudness
Tem dois modos (`mode`):

- **0 — Compensação (curva de igual sonoridade).** Em volume baixo, o ouvido perde graves e
  agudos. O efeito realça os graves (shelf em 100 Hz, até +15 dB) e os agudos (shelf em 10 kHz,
  até +8 dB) conforme o volume fica abaixo da referência. No volume de referência (0 dB), o
  efeito é transparente.
- **1 — Equalização de sonoridade.** Nivelamento automático, semelhante à "equalização de
  sonoridade" do Windows. Trechos baixos sobem e trechos altos descem até o nível-alvo:
  - A redução é rápida (100 ms) e o aumento é lento (2 s).
  - Abaixo de −60 dBFS o ganho fica parado, para não amplificar ruído de fundo.
  - Um teto suave impede clipping.

| Parâmetro | Faixa | Padrão | Modo |
|---|---|---|---|
| `mode` | 0 ou 1 | 0 | — |
| `amount` | 0–1 | 1 | ambos |
| `volume` | −60 a 0 dB | −20 dB | compensação |
| `target` | −30 a −6 dBFS RMS | −18 | equalização |
| `max_gain` | 0 a +24 dB | +12 dB | equalização |

> Na integração com o Device Manager, `volume` passará a acompanhar o volume real do dispositivo.

## Surround
Surround virtual para saídas estéreo:

- Abre a imagem estéreo (mid/side).
- Adiciona uma cópia atrasada, filtrada (200 Hz–6 kHz) e descorrelacionada do sinal lateral,
  percebida como ambiência envolvente.
- Conteúdo mono (L = R) passa inalterado, então diálogos continuam no centro.
- Blocos que não são estéreo passam sem processamento. O upmix e a virtualização de 5.1/7.1
  ficam com o módulo espacial (HRTF).

| Parâmetro | Faixa | Padrão |
|---|---|---|
| `width` | 0–2 (0 = mono, 1 = original) | 1,3 |
| `depth` | 0–1 (ambiência) | 0,35 |
| `delay` | 5–30 ms | 12 ms |

## Crossover
Divide o sinal em 2 a 4 bandas com filtros Linkwitz-Riley de 24 dB/oitava (LR4). Exemplos de
uso: subwoofer de sistemas 2.1, caixas ativas de 2 ou 3 vias, bi-amplificação.

- As bandas mais graves recebem compensação de fase (all-pass), então **a soma das bandas tem
  resposta plana**, verificada nos testes com desvio menor que 0,05 dB.
- Na frequência de corte, cada banda fica em −6 dB, o que é característico do LR4.
- As frequências são ordenadas automaticamente.

Diferente dos outros efeitos, o crossover tem uma entrada e várias saídas, que o Routing Engine
envia para dispositivos ou canais diferentes.

| Parâmetro | Faixa | Padrão |
|---|---|---|
| `bands` | 2–4 | 2 |
| `frequency1` | 20 Hz–20 kHz | 120 Hz |
| `frequency2` | 20 Hz–20 kHz | 2 kHz |
| `frequency3` | 20 Hz–20 kHz | 8 kHz |

## Melhorias previstas
- Oversampling nos intensificadores, para reduzir aliasing dos harmônicos em taxas de 44,1 e 48 kHz.
- Inclinações LR2 e LR8 no crossover, além de ganho, atraso e polaridade por banda.

## Compressor
Compressor *feed-forward* com detector de pico ligado entre canais (a imagem estéreo não se desloca)
e joelho suave quadrático.

| Parâmetro | Faixa | Padrão |
|---|---|---|
| `threshold` | −60 a 0 dB | −18 dB |
| `ratio` | 1:1 a 20:1 | 4:1 |
| `attack` | 0,1–100 ms | 10 ms |
| `release` | 10–1000 ms | 150 ms |
| `knee` | 0–12 dB | 6 dB |
| `makeup` | 0–24 dB | 0 dB |

## Limitador
Limitador *brickwall* com antecipação (*look-ahead*) de 1,5 ms: o ganho já está reduzido quando o
pico sai, então a saída nunca passa do teto. Fica depois do volume da saída e dos canais, para pegar
qualquer ganho adicionado antes. Quando ligado, acrescenta 1,5 ms de atraso.

| Parâmetro | Faixa | Padrão |
|---|---|---|
| `ceiling` | −12 a 0 dBFS | −1 dBFS |
| `release` | 10–1000 ms | 100 ms |

## Espacial
Modelo de cabeça esférica (Brown & Duda): atraso interaural de Woodworth e filtro de sombra da
cabeça por ouvido, mais um entalhe de pina que sobe com a altura e um corte de agudos para fontes
atrás. O par estéreo vira dois alto-falantes virtuais em ±`width` ao redor de `azimuth`. Fontes
5.1/7.1 em fones estéreo são virtualizadas canal a canal (FL/FR ±width, C 0°, BL/BR ±110° ou
±150° no 7.1, SL/SR ±90°; LFE nos dois ouvidos). A sala é uma rede de 4 linhas de atraso
(Householder) com amortecimento.

| Parâmetro | Faixa | Padrão |
|---|---|---|
| `binaural` | 0/1 | 1 |
| `width` | 10–90° | 30° |
| `azimuth` | −180 a 180° | 0° |
| `elevation` | −40 a 60° | 0° |
| `distance` | 0,5–20 m | 1 m |
| `room` / `room_size` / `damping` | 0–1 | 0,2 / 0,4 / 0,5 |
| `balance` | −1 a 1 | 0 |

## Plugins VST3
`plugin1` e `plugin2` recebem efeitos VST3. Cada um roda num `TesseractEqualizerPluginHost` separado; o
áudio vai e volta por memória compartilhada dentro de um prazo de 75% do bloco. Se o plugin
atrasar, travar ou fechar, o bloco segue sem ele (o som não para) e o serviço reinicia o host com o
último estado (até 3 vezes por minuto). Parâmetros: `enabled` e `mix` (seco ↔ processado).
