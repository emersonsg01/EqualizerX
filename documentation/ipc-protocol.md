# Protocolo IPC de controle (v0, Fase 01)

O transporte é local e orientado a linhas UTF-8 terminadas em `\n`. Cada requisição recebe
exatamente uma linha de resposta, na mesma ordem em que foi enviada.

| Plataforma | Endpoint padrão |
|---|---|
| Windows | `\\.\pipe\EqualizerX.Service` |
| macOS / Linux | `$TMPDIR/EqualizerX.Service` (ou `/tmp/EqualizerX.Service`), permissão 0600 |

O mapeamento é o mesmo do `QLocalSocket::connectToServer("EqualizerX.Service")`.

## Comandos

Os comandos não diferenciam maiúsculas de minúsculas.

| Requisição | Resposta |
|---|---|
| `PING` | `PONG` |
| `VERSION` | `EqualizerX 0.1.0 (Tesseract Studio)` |
| `STATUS` | `RUNNING uptime_s=<n> clients=<n>` |
| `SHUTDOWN` | `OK shutting down` (o serviço encerra logo em seguida) |
| `HELP` | `COMMANDS PING VERSION STATUS SHUTDOWN HELP` |
| outro | `ERROR unknown command: <verbo>` |

Uma linha com mais de 64 KiB recebe `ERROR line too long` e a conexão é fechada.

## Evolução

A partir da Fase 02, as mensagens passarão a ser JSON (uma por linha), com comandos para
dispositivos, perfis e parâmetros de DSP, além de eventos enviados pelo serviço.
