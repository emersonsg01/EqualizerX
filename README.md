# EqualizerX

**EqualizerX** é uma suíte profissional de equalização, efeitos e roteamento de áudio para
Windows, macOS e Linux, desenvolvida pela **Tesseract Studio**. O player multimídia embutido
se chama **Tesseract Player**.

> Status: **Fase 02 — Audio Core**. O serviço já toca uma fonte (tom, microfone ou loopback) em
> várias saídas reais ao mesmo tempo, com EQ de 16 bandas e efeitos independentes por
> dispositivo, via WASAPI no Windows. Os backends de macOS e Linux chegam na Fase 03.
> A especificação completa está em `Tesseract_Audio_Especificacao_Tecnica_Arquitetura.pdf` (v1.0).

## Arquitetura

A interface e o processamento de áudio são processos separados. Fechar a janela **não**
interrompe o áudio.

```
EqualizerX (Qt/QML) ──IPC──▶ EqualizerXService ──▶ Audio Core / DSP / Routing ──▶ Dispositivos
eqxctl (CLI)        ──IPC──▶
```

| Diretório | Conteúdo |
|---|---|
| `common/` | Versão, nomes do produto e logger |
| `ipc/` | Servidor/cliente local (named pipe no Windows, Unix socket no macOS/Linux) |
| `core/` | Base DSP (biquads, parâmetros, `Processor`) e Audio Engine (rotas, cadeia por dispositivo, medidores, ring buffer) |
| `effects/` | EQ de 16 bandas, Bass Boost, Intensificador de Graves e de Agudos, Loudness, Surround, Crossover ([detalhes](documentation/effects.md)) |
| `backends/` | WASAPI (Windows) e backend nulo para testes |
| `apps/service/` | `EqualizerXService`, processo em segundo plano |
| `apps/desktop/` | `EqualizerX`, interface Qt 6 / QML: telas, bandeja, janela flutuante e animação de abertura |
| `apps/cli/` | `eqxctl`, cliente de linha de comando |
| `tests/` | Testes GoogleTest (unitários e integração) |
| `documentation/` | Arquitetura e protocolo IPC |

Os demais diretórios previstos na especificação (`routing/`, `devices/`,
`drivers/`, `effects/`, `plugins/`, `media/`, `database/`, `packaging/`) serão criados nas fases
em que forem implementados.

## Requisitos

- CMake 3.24+ e Ninja
- Compilador C++20: MSVC 2022, GCC 13+ ou Clang/Xcode 16+
- Qt 6.5+ (Quick, QuickControls2, Network). Só é necessário para a interface; sem Qt, o serviço,
  o `eqxctl` e os testes são compilados normalmente
- GoogleTest: baixado automaticamente pelo CMake se não estiver instalado

## Compilando

Windows (no *x64 Native Tools Command Prompt for VS 2022*):

```bat
set CMAKE_PREFIX_PATH=C:\Qt\6.8.3\msvc2022_64
cmake --preset windows-debug
cmake --build --preset windows-debug
ctest --preset windows-debug
```

Linux / macOS: use os presets `linux-debug` / `macos-debug`.

Os executáveis ficam em `build/<preset>/bin/`.

## Instaladores

| Plataforma | Pacote | Como gerar |
|---|---|---|
| Windows 10/11 x64 | `EqualizerX-<versão>-windows-x64-setup.exe` (Inno Setup) | `packaging\windows\build-installer.ps1 -QtDir F:\Qt\6.8.3\msvc2022_64` → `dist\` |
| Linux x86_64 | AppImage, `.deb` e `.tar.gz` | GitHub Actions → *Release packages* |
| macOS 13.3+ | `.dmg` | GitHub Actions → *Release packages* |
| Android, Android TV, Fire TV, webOS | Controle remoto e Tesseract Player | Planejado: [documentation/mobile-tv-plan.md](documentation/mobile-tv-plan.md) |

O instalador do Windows:

- instala para o usuário atual (sem administrador) ou para todos os usuários;
- cria atalhos e, opcionalmente, inicia o EqualizerX com o Windows na bandeja;
- leva o runtime do Qt e do MSVC junto, sem dependências externas;
- na desinstalação, encerra o serviço e remove tudo.

Ainda não é assinado digitalmente, então o Windows SmartScreen pode alertar. A assinatura exige um
certificado de código.

> No Linux e no macOS, os pacotes instalam a interface, mas o áudio real depende dos backends
> PipeWire e Core Audio (Fase 03). Até lá, eles usam o backend nulo.

## Usando

### Interface
Abra `build\windows-debug\bin\EqualizerX.exe`. Ela inicia o serviço de áudio sozinha se for
preciso e mostra uma animação de abertura com o tesseract. As telas são:

- **Painel:** estado do serviço, rota ativa e medidores de cada saída.
- **Dispositivos:** entradas e saídas, com a opção de escolher qual equalizar.
- **Roteamento:** escolhe uma fonte (loopback, microfone ou tom de teste) e várias saídas.
- **Equalizador:** curva de resposta, 16 bandas, presets e ajuste paramétrico por banda.
- **Efeitos:** Bass Boost, intensificadores de graves e agudos, Loudness, Surround e volume.
- **Diagnóstico:** console com os mesmos comandos do `eqxctl`.

Fechar a janela deixa o EqualizerX na **bandeja do sistema**, e o áudio continua tocando. Pelo
menu da bandeja dá para abrir a **janela flutuante** (volume, mudo, graves e surround) ou sair.

Para compilar a interface, informe o Qt na configuração:

```bat
cmake --preset windows-debug -DCMAKE_PREFIX_PATH=F:/Qt/6.8.3/msvc2022_64
```

### Linha de comando
Os executáveis ficam em `build\windows-debug\bin`. Para chamar o `eqxctl` de qualquer pasta no
PowerShell, coloque essa pasta no PATH da sessão:

```powershell
$env:Path = "F:\codigos\EqualizerX\build\windows-debug\bin;$env:Path"
```

O `eqxctl` inicia o `EqualizerXService` em segundo plano se ele ainda não estiver rodando. O log
fica em `%LOCALAPPDATA%\Tesseract Studio\EqualizerX\logs\service.log`.

```bat
eqxctl devices
eqxctl route start loopback:0 1,2,4
eqxctl set 1 eq.band3.gain 6
eqxctl set Realtek bass_boost.enabled 1
eqxctl route status
eqxctl shutdown
```

O comando `route start loopback:0 1,2,4` toca o que sai do dispositivo 0 nas saídas 1, 2 e 4 ao
mesmo tempo, cada uma com o próprio EQ e os próprios efeitos. Use `eqxctl params` para ver todos
os parâmetros e `--null-audio` no serviço para testar sem áudio real. O protocolo completo está em
[documentation/ipc-protocol.md](documentation/ipc-protocol.md).

Se um dispositivo da rota for desconectado (fone Bluetooth, caixa USB, monitor HDMI), só ele para.
As outras saídas continuam tocando e, quando ele volta, é reaberto automaticamente com o mesmo EQ
e os mesmos efeitos. O `route status` mostra quem está `desconectado`.

> Até existir o driver de dispositivo virtual (Fase 03), use `loopback:` de uma saída que você não
> esteja ouvindo, como uma saída sem caixas conectadas ou um cabo virtual, como fonte para as
> outras saídas.

A interface `EqualizerX` se conecta automaticamente ao serviço e oferece o botão para iniciá-lo.

## Convenções

- C++20, namespace `eqx::`, formatação com `.clang-format`
- Identificadores e comentários de código em inglês; textos de interface e logs em português
- A thread de áudio nunca aloca memória, nunca bloqueia e nunca chama o logger (especificação, §4.2)
- Cada módulo é uma biblioteca CMake com alias `eqx::<modulo>` e testes em `tests/`
