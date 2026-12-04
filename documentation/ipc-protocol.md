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
| `VERSION` | `Tesseract Equalizer 0.1.0 (Tesseract Studio)` |
| `STATUS` | `RUNNING uptime_s=<n> clients=<n> backend=<wasapi\|null> route=<active\|idle>` |
| `DEVICES` | `OK <n> \|\| <índice> \| render\|capture \| <nome> [(padrao)] \| <canais>ch \| <taxa> Hz \| <id> ...` |
| `ROUTE START <fonte> <disp[,disp...]>` | `OK route started: ...` |
| `ROUTE STOP` | `OK route stopped` |
| `ROUTE STATUS` | `IDLE` ou `ACTIVE source=<fonte> [\| frames=<capturados> peak=<dB>] [(desconectada: <erro>)] \|\| <saída> \| running\|desconectado \| <taxa> Hz <n>ch [(de <taxa> Hz <n>ch)] \| frames= underruns= overruns= [buffer=<ms> drift=<ppm> fill=<ms>] \| peak=<dB por canal> dB [\| erro: ...] ...` |
| `SET <disp\|all> <efeito.parametro> <valor>` | `OK` |
| `GET <disp> <efeito.parametro>` | `OK <valor>` |
| `PARAMS [disp]` | `OK <n> \|\| <caminho> = <valor> [<min> .. <max>] <unidade> ...` |
| `APPS [JSON]` | Programas com sessão de áudio (`(tocando)`) e janelas visíveis: `<pid> \| <exe> \| <título>` |
| `MEASURE <saída> <microfone>` | `OK latency_ms=<ms> confidence=<n>`: toca uma varredura curta só nessa saída e mede quando ela chega ao microfone (~3 s). Recusado com rota ativa. Os valores são relativos: compare saídas medidas com o mesmo microfone. |
| `SPECTRUM <disp>` | `OK {"rate","rms","freqs":[31],"bands":[31 dB],"wave":[256]}`: espectro em 1/3 de oitava e envelope do que a saída está tocando (para o visualizador) |
| `PLUGINS [SCAN] [JSON]` | Efeitos VST3 das pastas padrão (`SCAN` procura de novo). Cada módulo é aberto num processo isolado. |
| `PLUGIN LOAD <disp> <slot> <cid\|-> <caminho.vst3>` | Carrega um efeito no slot `plugin1` ou `plugin2` (num processo próprio) |
| `PLUGIN UNLOAD\|EDITOR <disp> <slot>` | Remove o plugin ou abre a janela do editor dele |
| `PLUGIN STATUS <disp> [JSON]` | Estado dos slots: nome, ativo, latência, blocos atrasados, falhas |
| `PRESET LIST [JSON]` · `PRESET SAVE\|APPLY <disp> <nome>` · `PRESET DELETE <nome>` | Perfis de som (EQ, efeitos, espacial, plugins; não volume nem sincronia) |
| `PRESET EXPORT <nome>` · `PRESET IMPORT <nome> <base64>` | Arquivo `.eqxpreset` (JSON) em base64 |
| `PLAYER STATUS [JSON]` · `ADD <arquivo\|pasta>` · `CLEAR` · `REMOVE <i>` | Fila do Tesseract Player |
| `PLAYER PLAY [i]` · `PAUSE` · `STOP` · `NEXT` · `PREV` · `SEEK <s>` · `VOLUME <dB>` | Transporte. `PLAY` torna o player a fonte da rota (mesmas saídas) |
| `PLAYER REPEAT off\|all\|one` · `SHUFFLE on\|off` · `RELEASE` · `FORMATS` | `RELEASE` volta à fonte anterior; `FORMATS` lista as extensões |
| `REMOTE STATUS` · `REMOTE ENABLE on\|off` · `REMOTE PAIR on\|off` · `REMOTE FORGET <aparelho\|all>` | Controle remoto pela rede (só pelo IPC local) |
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
| `click:<bpm>` | Cliques de metrônomo simultâneos em todas as saídas, para alinhar de ouvido |
| `system` | O som de **todos os programas, exceto o próprio Tesseract Equalizer**, em qualquer saída (WASAPI process loopback). Não gera realimentação nem tocando na mesma saída. |
| `app:<pid\|exe\|título>` | O som de um programa e dos processos filhos dele. Exemplos: `app:spotify.exe`, `app:22128` (PID da janela) ou `app:YouTube` (parte do título da janela). Se o programa for reaberto, ele é encontrado de novo pelo nome. |
| `capture:<disp>` | Entrada: microfone ou linha |
| `loopback:<disp>` | O que um dispositivo de saída está tocando |
| `player` | O Tesseract Player: arquivos decodificados no serviço (48 kHz estéreo) |

Uma rota toca **uma fonte em várias saídas ao mesmo tempo**. Cada saída tem sua própria cadeia de
processamento. Regras de validação:

- tocar o loopback de um dispositivo nele mesmo é bloqueado (realimentação);
- saídas repetidas são rejeitadas;
- fonte e saídas podem ter **taxas e layouts diferentes**. Cada saída converte o áudio por conta
  própria:
  - taxa de amostragem: ASRC com sinc de 64 taps e janela de Kaiser;
  - canais: mono, estéreo, 5.1 e 7.1, com downmix ITU e upmix;
  - deriva de clock: a taxa de conversão é ajustada em ppm, sem descartar amostras;
  - bits: o motor trabalha em float32, e o mixer do Windows converte para 16/24 bits.

### Latência e diagnóstico
- O `buffer` de cada saída é a margem entre captura e reprodução. Ela começa em ~5 ms além de
  um bloco de áudio (cerca de 25 ms no WASAPI) e cresce 5 ms por vez, até 50 ms, só se houver
  falhas enquanto a fonte continua entregando áudio. Pausas da fonte não aumentam a latência.
- `drift` é a correção de clock aplicada na conversão daquela saída. Exemplo: −1000 ppm significa
  que o aparelho consome 0,1 % mais rápido que a fonte. `fill` é o desvio do buffer em relação ao
  alvo. O controle (PI amortecido, ~10 s para estabilizar) mantém esse desvio perto de 0.
- Os valores `frames` e `peak` da fonte mostram o que está sendo capturado. `peak=-120` com
  `frames` crescendo indica que o dispositivo capturado está em silêncio. Por exemplo, no
  loopback de uma saída em que nada está tocando, o Windows deixa de entregar áudio.

### Sincronia entre aparelhos
Cada aparelho acrescenta o próprio atraso (Bluetooth de 150 a 500 ms, TVs de 30 a 300 ms), e o
Windows não informa esse valor. `sync.delay` (0 a 2.000 ms) atrasa uma saída para alinhá-la com a
mais lenta. A calibração automática (`MEASURE` em cada saída, com o mesmo microfone) mede o atraso
real e aplica `atraso = mais lenta − medida`. Uma fonte que toca direto pelo Windows (loopback de um
aparelho que você ouve) não pode ser atrasada. Para sincronizar tudo, use como fonte uma saída que
você não escuta.

### Mixer
- `SET master gain <dB>` e `SET master mute 0|1` controlam o volume geral, aplicado a todas as
  saídas depois dos efeitos.
- `output.gain` e `output.mute` controlam o volume de cada aparelho.
- `channels.ch<N>.gain` e `channels.ch<N>.mute` (N de 1 a 8) controlam cada canal do aparelho, na
  ordem L, R, C, LFE, BL, BR, SL, SR.

### Caminhos de parâmetros
O formato é `<efeito>.<parametro>`, e `<efeito>.enabled` liga ou desliga o efeito. Os efeitos são
`eq`, `bass_boost`, `bass_enhancer`, `treble_enhancer`, `loudness`, `surround`, `spatial`,
`plugin1`, `plugin2` (`.enabled` e `.mix`), `compressor`, `output`, `channels`, `limiter` e `sync`.
Exemplos:

```
SET default eq.band9.gain 4
SET Realtek bass_boost.enabled 1
SET all output.mute 1
```

Os valores, os plugins de cada slot (com o estado interno deles), os presets e a rota ficam salvos
em `%LOCALAPPDATA%\Tesseract Studio\Tesseract Equalizer\settings.json` (gravação atômica, ~1 s depois da
última mudança). Ao iniciar, o serviço restaura a rota com as saídas que estiverem conectadas.

## Controle remoto pela rede
Desligado por padrão (`REMOTE ENABLE on` ou Configurações > Controle remoto). TCP na porta 47800,
uma linha por comando, os mesmos comandos acima. O cliente se identifica com
`HELLO EqualizerX-Remote 1`, pareia uma vez com `PAIR <código de 6 dígitos> <nome>` (o código
aparece no PC por 5 minutos; 5 erros trocam o código) e recebe um token; nas próximas conexões usa
`AUTH <token>`. `SHUTDOWN`, `REMOTE`, carregar plugins ou arquivos por caminho, `PRESET IMPORT` e
`MEASURE` são recusados pela rede. Descoberta: UDP 47801, `EQX_DISCOVER` → `EQX_HERE <porta> <nome>`.
O tráfego não é criptografado: use só em redes confiáveis (casa).

A mesma porta aceita HTTP, para apps web (TV LG webOS, navegador), com CORS aberto:
`POST /api/hello`, `POST /api/pair` (`{"code","name"}` → `{"token"}`), `POST /api/cmd` (cabeçalho
`X-EQX-Token`, corpo = uma linha de comando → `{"reply"}`) e `GET /media/<i>?t=<token>`, que envia o
arquivo `<i>` da fila do Tesseract Player do PC (com `Range`, para avançar e voltar).

## Evolução
- As mensagens passarão a ser JSON (uma por linha), com eventos enviados pelo serviço.
