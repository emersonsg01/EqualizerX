# Protocolo IPC de controle (v0)

O transporte é local e orientado a linhas UTF-8 terminadas em `\n`. Cada requisição recebe
exatamente uma linha de resposta, na mesma ordem em que foi enviada. Respostas com vários itens
separam os itens com ` || `, e o `eqxctl` mostra um item por linha.

| Plataforma | Endpoint padrão |
|---|---|
| Windows | `\\.\pipe\EqualizerX.Service` |
| macOS / Linux | `$TMPDIR/EqualizerX.Service` (ou `/tmp/EqualizerX.Service`), permissão 0600 |

O mapeamento é o mesmo do `QLocalSocket::connectToServer("EqualizerX.Service")`.

## Referência a dispositivos (`<disp>`)

Um dispositivo pode ser indicado de quatro formas:

- o índice mostrado por `DEVICES`;
- `default`, que é o padrão do sistema;
- o id nativo;
- uma parte única do nome, sem diferenciar maiúsculas (ex.: `Realtek`).

## Comandos

Os nomes de comandos não diferenciam maiúsculas de minúsculas.

| Requisição | Resposta |
|---|---|
| `PING` | `PONG` |
| `VERSION` | `EqualizerX 0.1.0 (Tesseract Studio)` |
| `STATUS` | `RUNNING uptime_s=<n> clients=<n> backend=<wasapi\|null> route=<active\|idle>` |
| `DEVICES` | `OK <n> \|\| <índice> \| render\|capture \| <nome> [(padrao)] \| <canais>ch \| <taxa> Hz \| <id> ...` |
| `ROUTE START <fonte> <disp[,disp...]>` | `OK route started: ...` |
| `ROUTE STOP` | `OK route stopped` |
| `ROUTE STATUS` | `IDLE` ou `ACTIVE source=<fonte> [\| frames=<capturados> peak=<dB>] [(desconectada: <erro>)] \|\| <saída> \| running\|desconectado \| <taxa> Hz <n>ch \| frames= underruns= overruns= [buffer=<ms>] \| peak=<dB por canal> dB [\| erro: ...] ...` |
| `SET <disp\|all> <efeito.parametro> <valor>` | `OK` |
| `GET <disp> <efeito.parametro>` | `OK <valor>` |
| `PARAMS [disp]` | `OK <n> \|\| <caminho> = <valor> [<min> .. <max>] <unidade> ...` |
| `SHUTDOWN` | `OK shutting down` (o serviço encerra logo em seguida) |
| `HELP` | lista de comandos |
| outro | `ERROR unknown command: <verbo>` |

A interface usa variantes em JSON, com uma linha por resposta: `DEVICES JSON`, `ROUTE STATUS JSON`
e `PARAMS <disp> JSON`. Elas respondem `OK {...}`.

Qualquer falha responde `ERROR <mensagem>`. Uma linha com mais de 64 KiB recebe
`ERROR line too long` e a conexão é fechada.

### Fontes de uma rota
| Fonte | Descrição |
|---|---|
| `tone:<hz>` | Tom de teste a −12 dBFS, gerado em cada saída |
| `capture:<disp>` | Entrada: microfone ou linha |
| `loopback:<disp>` | O que um dispositivo de saída está tocando |

Uma rota toca **uma fonte em várias saídas ao mesmo tempo**. Cada saída tem sua própria cadeia de
processamento. Regras de validação:

- tocar o loopback de um dispositivo nele mesmo é bloqueado (realimentação);
- saídas repetidas são rejeitadas;
- fonte e saídas precisam ter a mesma taxa de amostragem até a Fase 04 (ASRC).

### Latência e diagnóstico
- O `buffer` de cada saída é a margem entre captura e reprodução. Ela começa em ~5 ms além de
  um bloco de áudio (cerca de 25 ms no WASAPI) e cresce 5 ms por vez, até 50 ms, só se houver
  falhas enquanto a fonte continua entregando áudio. Pausas da fonte não aumentam a latência.
- Os valores `frames` e `peak` da fonte mostram o que está sendo capturado. `peak=-120` com
  `frames` crescendo indica que o dispositivo capturado está em silêncio. Por exemplo, no
  loopback de uma saída em que nada está tocando, o Windows deixa de entregar áudio.

### Caminhos de parâmetros
O formato é `<efeito>.<parametro>`, e `<efeito>.enabled` liga ou desliga o efeito. Os efeitos são
`eq`, `bass_boost`, `bass_enhancer`, `treble_enhancer`, `loudness`, `surround` e `output`.
Exemplos:

```
SET default eq.band9.gain 4
SET Realtek bass_boost.enabled 1
SET all output.mute 1
```

Os valores ficam guardados por dispositivo enquanto o serviço estiver rodando. A persistência em
SQLite chega numa fase posterior.

## Evolução
- As mensagens passarão a ser JSON (uma por linha), com eventos enviados pelo serviço.
