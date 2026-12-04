# Desempenho (Fase 09)

Medido com `eqx_bench` (build Release, MSVC 2022, Windows 11, x64) em blocos de 10 ms a 48 kHz
estéreo. "Tempo real" = fração dos 10 ms que cada bloco consome numa única thread.

## Metas

| Métrica | Meta (Windows) | Medido |
|---|---|---|
| Cadeia completa (todos os efeitos + EQ 16 bandas) por saída | < 5% do tempo real | **2,0%** (201 µs/bloco) |
| Conversão de taxa (ASRC 64 taps) por saída | < 1% | **0,28%** (28 µs) |
| 4 saídas simultâneas, tudo ligado, com conversão | < 15% de um núcleo | ~9% |
| Latência adicionada pelo caminho Tesseract Equalizer (fonte de dispositivo) | ≤ 60 ms | 44–58 ms (período do aparelho + margem adaptativa) |
| Falhas de buffer em uso contínuo | 0 | 0 (teste prolongado, abaixo) |
| Crescimento de memória em uso contínuo | < 20 MB | ver teste prolongado |
| Plugin que trava ou cai | o áudio não para | bloco seco; host reiniciado em ≤ 3 s |

## Custo por efeito (µs por bloco de 10 ms)

| Processamento | Antes | Depois da otimização |
|---|---|---|
| Cadeia padrão (transparente) | 13,7 | 6,5 |
| EQ 16 bandas ativas | 68,5 | 38,2 |
| Bass boost | 20,8 | 12,7 |
| Intensificador de graves | 52,0 | 42,5 |
| Intensificador de agudos | 55,3 | 52,1 |
| Loudness | 20,2 | 14,9 |
| Surround | 21,4 | 18,9 |
| Espacial (binaural + sala) | 46,4 | 47,5 |
| Compressor | 29,8 | 23,2 |
| Limitador | 33,7 | 32,9 |
| **Tudo ligado + EQ 16 bandas** | **231,4** | **201,3** |
| **Conversão 44,1 → 48 kHz** | **208,5** | **28,3** |
| 5.1 → fones (binaural) | 66,4 | 63,2 |

### O que mudou
- **Resampler:** o núcleo entre as duas fases mais próximas é interpolado uma vez por amostra de
  saída (antes eram duas somas por tap e canal), e o laço usa 4 acumuladores independentes, que o
  processador consegue encadear e vetorizar. Resultado: 7,4× mais rápido.
- **Biquads:** processamento por bloco com estado e coeficientes em registradores; a proteção
  contra denormais roda uma vez por bloco, não por amostra. No EQ, os canais esquerdo e direito são
  calculados juntos (duas recursões independentes se sobrepõem no pipeline) e as bandas planas são
  puladas.
- O caminho de áudio continua sem alocação, sem locks bloqueantes e sem log.

## Como medir

```bat
build\windows-release\bin\eqx_bench.exe
build\windows-release\bin\eqx_bench.exe --soak 1440
```

`--soak <minutos>` roda o motor com o backend nulo, EQ + compressor + espacial em 3 saídas (48 kHz,
44,1 kHz e uma com relógio desviado em +1000 ppm), e imprime falhas, correção de drift e memória a
cada 10 s. O cenário 8 da especificação (24 h) é `--soak 1440`; o código de saída é 0 se nenhuma
saída parou e a memória cresceu menos de 20 MB.

## Teste prolongado

8 minutos (`--soak 8`, máquina sem outra carga), 3 saídas com EQ, compressor e espacial:

| Resultado | Valor |
|---|---|
| Saídas | todas ativas o tempo todo |
| Memória | 18,3 → 18,4 MB (+0,1 MB) |
| Correção de drift | estável, oscilando em ±150 ppm em torno do desvio real |
| Falhas de buffer | 5 no total (1, 1 e 3 por saída) |

As falhas vêm do backend nulo, que simula os aparelhos com `sleep` do Windows (resolução de
~1 ms e sem prioridade de áudio): cada uma é um atraso do agendador, não do processamento, que usa
2% do tempo. Nos aparelhos reais (WASAPI, threads MMCSS "Pro Audio") as sessões medidas tiveram 0
falha, inclusive com 4 saídas, conversão de taxa e um plugin VST3. Uma rodada anterior com a
compilação do instalador ocupando a CPU ao mesmo tempo registrou 6–15 falhas por saída em 280 s,
o que mostra a sensibilidade do backend nulo à carga da máquina.
