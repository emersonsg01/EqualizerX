# EqualizerX

**EqualizerX** é uma suíte profissional de equalização, efeitos e roteamento de áudio para
Windows, macOS e Linux, desenvolvida pela **Tesseract Studio**. O player multimídia embutido
se chama **Tesseract Player**.

> Status: **Fase 01 — Fundação** (estrutura, build, logs, IPC e testes).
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
| `core/` | Base DSP: biquads, parâmetros, suavização, `Processor` com bypass sem estalos |
| `effects/` | Bass Boost, Intensificador de Graves e de Agudos, Loudness, Surround, Crossover ([detalhes](documentation/effects.md)) |
| `apps/service/` | `EqualizerXService`, processo em segundo plano |
| `apps/desktop/` | `EqualizerX`, interface Qt 6 / QML |
| `apps/cli/` | `eqxctl`, cliente de linha de comando |
| `tests/` | Testes GoogleTest (unitários e integração) |
| `documentation/` | Arquitetura e protocolo IPC |

Os demais diretórios previstos na especificação (`routing/`, `devices/`, `backends/`,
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

## Usando

```bat
EqualizerXService --log-file service.log
eqxctl status
eqxctl shutdown
```

A interface `EqualizerX` se conecta automaticamente ao serviço e oferece o botão para iniciá-lo.

## Convenções

- C++20, namespace `eqx::`, formatação com `.clang-format`
- Identificadores e comentários de código em inglês; textos de interface e logs em português
- A thread de áudio nunca aloca memória, nunca bloqueia e nunca chama o logger (especificação, §4.2)
- Cada módulo é uma biblioteca CMake com alias `eqx::<modulo>` e testes em `tests/`
