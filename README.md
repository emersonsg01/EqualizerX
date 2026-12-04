# Tesseract Equalizer

**Tesseract Equalizer** é uma suíte profissional de equalização, efeitos e roteamento de áudio para
Windows, macOS e Linux, desenvolvida pela **Tesseract Studio**. O player multimídia embutido
se chama **Tesseract Player**.

> Status: **Core Edition completa no Windows (Fases 01–10)**. Uma fonte (sistema, um programa,
> loopback, microfone ou o Tesseract Player) toca em várias saídas ao mesmo tempo, cada uma com
> EQ de 16 bandas, efeitos, áudio espacial, plugins VST3 isolados, volume por canal e sincronia
> própria. As configurações ficam salvas e a rota volta sozinha. No Linux e no macOS o núcleo
> compila e os pacotes são gerados, mas o áudio real depende dos backends PipeWire e Core Audio.
> A especificação completa está em `Tesseract_Audio_Especificacao_Tecnica_Arquitetura.pdf` (v1.0).

## Arquitetura

A interface e o processamento de áudio são processos separados. Fechar a janela **não**
interrompe o áudio. Cada plugin VST3 roda num terceiro processo, isolado.

```
Tesseract Equalizer (Qt/QML) ──IPC──▶ TesseractEqualizerService ──▶ Audio Core / DSP / Routing ──▶ Dispositivos
eqxctl (CLI)        ──IPC──▶        │
                                    └─memória compartilhada─▶ TesseractEqualizerPluginHost (1 por plugin)
```

| Diretório | Conteúdo |
|---|---|
| `common/` | Versão, nomes do produto e logger |
| `ipc/` | Servidor/cliente local (named pipe no Windows, Unix socket no macOS/Linux) |
| `core/` | DSP base (biquads, resampler ASRC, mapeamento de canais, espectro), Audio Engine (rotas, cadeia por dispositivo, sincronia, persistência, presets) e Media Engine (decodificador e Tesseract Player) |
| `effects/` | EQ de 16 bandas, Bass Boost, Intensificadores, Loudness, Surround, Espacial (HRTF/binaural), Compressor, Limitador, Crossover, volumes e atraso de sincronia ([detalhes](documentation/effects.md)) |
| `plugins/` | Slots de plugin do serviço e protocolo com o host |
| `backends/` | WASAPI (Windows) e backend nulo para testes |
| `drivers/` | Driver de dispositivo virtual "Tesseract Equalizer" (Windows, WDK) |
| `apps/service/` | `TesseractEqualizerService`, processo em segundo plano |
| `apps/plugin_host/` | `TesseractEqualizerPluginHost`, um processo por plugin VST3 (com o editor do plugin) |
| `apps/desktop/` | `Tesseract Equalizer`, interface Qt 6 / QML |
| `apps/cli/` | `eqxctl`, cliente de linha de comando |
| `webos/` | App para TVs LG webOS (HTML/JS, WebAudio) |
| `android/` | App Android (Kotlin/Compose + Media3), mesmo DSP compilado com o NDK |
| `apps/bench/` | `eqx_bench`, medição de desempenho e teste prolongado |
| `tests/` | Testes GoogleTest (unitários e integração), incluindo plugins VST3 de teste |
| `packaging/` | Instalador do Windows (Inno Setup), pacotes Linux e macOS |
| `documentation/` | Protocolo IPC, efeitos, desempenho e plano mobile/TV |

## Requisitos

- CMake 3.25+ e Ninja
- Compilador C++20: MSVC 2022, GCC 13+ ou Clang/Xcode 16+
- Qt 6.5+ (Quick, QuickControls2, Network, Widgets). Só é necessário para a interface
- Baixados automaticamente pelo CMake: GoogleTest, nlohmann/json e, no Windows, o VST 3 SDK
  3.8 (licença MIT) para o host de plugins (`-DEQX_BUILD_PLUGIN_HOST=OFF` desliga)

## Compilando

Windows (no *x64 Native Tools Command Prompt for VS 2022*):

```bat
cmake --preset windows-debug -DCMAKE_PREFIX_PATH=F:/Qt/6.8.3/msvc2022_64
cmake --build --preset windows-debug
ctest --preset windows-debug
```

Linux / macOS: use os presets `linux-debug` / `macos-debug`. Os executáveis ficam em
`build/<preset>/bin/`.

## Instaladores

| Plataforma | Pacote | Como gerar |
|---|---|---|
| Windows 10/11 x64 | `TesseractEqualizer-<versão>-windows-x64-setup.exe` (Inno Setup) | `packaging\windows\build-installer.ps1 -QtDir F:\Qt\6.8.3\msvc2022_64` → `dist\` |
| Linux x86_64 | AppImage, `.deb` e `.tar.gz` | GitHub Actions → *Release packages* |
| macOS 13.3+ | `.dmg` | GitHub Actions → *Release packages* |
| Android 8+, Android TV, Fire TV | `TesseractEqualizer-<versão>-android.apk`: Tesseract Player com o EQ e os efeitos (C++ via NDK) + controle remoto do PC | `packaging\android\build-apk.ps1 -Sdk F:\Android\Sdk` → `dist\` |
| TVs LG webOS | `TesseractEqualizer-<versão>-webos.ipk`: controle remoto do PC + "Ouvir na TV" (fila do Tesseract Player do PC com EQ de 16 bandas na TV) | `packaging\webos\build-ipk.ps1 -AresDir F:\Tools\webos-cli\node_modules\.bin` → `dist\` |

O instalador do Windows instala para o usuário atual (sem administrador) ou para todos, cria
atalhos, inicia opcionalmente com o Windows na bandeja, leva os runtimes do Qt e do MSVC e, na
desinstalação, encerra o serviço e os hosts de plugin. Ainda não é assinado digitalmente (exige um
certificado de código), então o SmartScreen pode alertar. O driver virtual é instalado à parte
(`drivers/windows/install-driver.ps1`), como pede a especificação (§19).

## Usando

### Interface
Abra `TesseractEqualizer.exe`. Ela inicia o serviço sozinha se for preciso. As telas:

- **Painel:** estado do serviço, rota ativa e medidores de cada saída.
- **Dispositivos:** entradas e saídas; escolha qual equalizar.
- **Roteamento:** fonte (sistema, um programa ou janela, loopback, microfone, Tesseract Player ou
  tom de teste) e várias saídas; sincronia por saída com animação e calibração pelo microfone.
- **Mixer:** volume master, por saída e por canal.
- **Equalizador:** curva de resposta, 16 bandas, ajuste paramétrico.
- **Efeitos:** graves, agudos, loudness, surround, compressor, limitador e volume da saída.
- **Espacial:** cena vista de cima (arraste o som), binaural para fones, distância e sala.
- **Plugins:** dois slots VST3 por dispositivo, com o editor de cada plugin.
- **Visualizador:** espectro em 1/3 de oitava e forma de onda do que cada saída está tocando.
- **Presets:** salvar, aplicar, exportar e importar perfis de som (`.eqxpreset`).
- **Tesseract Player:** fila de músicas e vídeos (o áudio passa pelo EQ e por todas as saídas).
- **Diagnóstico** e **Configurações**.

Fechar a janela deixa o Tesseract Equalizer na **bandeja**, e o áudio (inclusive o player) continua. Pelo
menu da bandeja dá para abrir a **janela flutuante** ou sair.

### Linha de comando
O `eqxctl` inicia o `TesseractEqualizerService` se ele não estiver rodando. O log fica em
`%LOCALAPPDATA%\Tesseract Studio\Tesseract Equalizer\logs\service.log` e as configurações em
`%LOCALAPPDATA%\Tesseract Studio\Tesseract Equalizer\settings.json`.

```bat
eqxctl devices
eqxctl route start system 1,2,4
eqxctl set 1 eq.band3.gain 6
eqxctl preset apply 1 Fones 3D
eqxctl plugins
eqxctl player add "C:\Users\voce\Music"
eqxctl player play
eqxctl route status
```

Cada saída converte taxa, canais e clock automaticamente e tem o próprio EQ e efeitos. Se uma saída
for desconectada, só ela para; ao voltar, é reaberta com as mesmas configurações. O protocolo
completo está em [documentation/ipc-protocol.md](documentation/ipc-protocol.md) e o desempenho
medido em [documentation/performance.md](documentation/performance.md).

## Convenções

- C++20, namespace `eqx::`, formatação com `.clang-format`
- Identificadores e comentários de código em inglês; textos de interface e logs em português
- A thread de áudio nunca aloca memória, nunca bloqueia e nunca chama o logger (especificação, §4.2)
- Cada módulo é uma biblioteca CMake com alias `eqx::<modulo>` e testes em `tests/`

## Nome e ícone

O produto se chamava **EqualizerX** e passou a se chamar **Tesseract Equalizer**. Na primeira
execução, as configurações de `%LOCALAPPDATA%\Tesseract Studio\EqualizerX` são copiadas para a
pasta nova, e o instalador atualiza a instalação antiga no lugar (mesmo AppId). Identificadores
internos continuam iguais: código `eqx::`, `eqxctl`, o endpoint IPC `EqualizerX.Service` e os
IDs dos apps Android e webOS (`studio.tesseract.equalizerx`), para que as atualizações funcionem.

O ícone (tesseract com um equalizador dentro, na paleta Dusty Blue Suede) é gerado por
`resources/icons/make_icon.py`, que cria o PNG e o `.ico`; os ícones do Android e da webOS saem
do mesmo desenho.

## Autoria

Desenvolvido por [Tesseract Studio / Emerson de Souza Gonçalves](https://portifolio-henna-omega.vercel.app/).
