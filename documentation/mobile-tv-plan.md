# Tesseract Equalizer em Android, Android TV, Fire TV e webOS (LG)

> **Status:** o app Android (celular, tablet, Android TV e Fire TV) existe em `android/`: Tesseract
> Player com Media3 e o DSP C++ via NDK, e controle remoto do PC pela API de rede do serviço (R1).
> Em vez da interface web + WebView prevista abaixo, a interface foi feita em Kotlin/Compose.
> O app webOS existe em `webos/` (`.ipk` gerado com o `ares-package`): controle remoto do PC pela
> API HTTP do serviço e "Ouvir na TV", que toca a fila do Tesseract Player do PC por streaming com
> um EQ de 16 bandas em WebAudio (BiquadFilter nas mesmas frequências do desktop), Bass Boost,
> compressor noturno e estéreo amplo. O DSP em WebAssembly continua como evolução.

### Instalar numa TV LG (modo desenvolvedor)
1. Na TV, instale o app **Developer Mode** (LG Content Store), entre com uma conta LG Developer e
   ative o modo desenvolvedor (a TV reinicia; a sessão vale 50 h e pode ser renovada no app).
2. No PC: `ares-setup-device` → adicione a TV com o IP e a *passphrase* mostrados no app.
3. `ares-install -d <tv> dist\TesseractEqualizer-0.1.0-webos.ipk` e `ares-launch -d <tv> studio.tesseract.equalizerx`.
Para publicar na LG Content Store é preciso uma conta no LG Seller Lounge.

## Por que não é o mesmo app do PC
O Tesseract Equalizer de desktop é um **motor de áudio do sistema**: ele captura o que outros apps tocam,
processa e envia para várias saídas. Nas plataformas abaixo isso não é permitido a apps comuns:

| Plataforma | Limitação |
|---|---|
| Android / Android TV | Um app não captura nem reprocessa o áudio de outros apps sem root. `AudioPlaybackCapture` exige que o outro app permita a captura e não serve como processamento em tempo real com volta ao sistema. |
| Fire TV (Fire OS) | É um Android. Valem as mesmas limitações, e a distribuição é pela Amazon Appstore ou por sideload. |
| webOS (LG) | Apps de terceiros são aplicações web (HTML/JS), sem acesso ao áudio da TV. |

Por isso, decidimos fazer **dois apps** nessas plataformas: um **controle remoto** e um
**player com EQ**.

## 1. Controle remoto do Tesseract Equalizer do PC
Pelo celular ou pela TV, o usuário controla o Tesseract Equalizer do computador: rotas, EQ, efeitos, volume
e medidores.

**Arquitetura**
1. **API de rede no serviço (R1).**
   - Um servidor WebSocket/HTTP na rede local, **desligado por padrão**.
   - Pareamento por código exibido na interface do PC, seguido de um token por dispositivo.
   - Descoberta do PC via mDNS (`_equalizerx._tcp`).
   - Os comandos são os mesmos do protocolo IPC, já em JSON.
2. **Interface web do controle (R2):** escrita uma vez em HTML/TypeScript. O próprio serviço
   também a serve para qualquer navegador na rede.
3. **Empacotamento:**
   - **webOS:** `.ipk` gerado com o `ares-cli` do LG webOS TV SDK (R3).
   - **Android, Android TV e Fire TV:** um só `.apk`/`.aab`, com casca nativa (Kotlin + WebView) e
     suporte a controle remoto da TV (D-pad, leanback) (R4).

## 2. Tesseract Player independente
O player toca arquivos e streams do próprio aparelho, com o EQ e os efeitos do Tesseract Equalizer.

| Plataforma | Implementação |
|---|---|
| Android / Android TV / Fire TV | Kotlin com Media3/ExoPlayer. O DSP é o **mesmo C++** de `core/` e `effects/`, compilado com o NDK e ligado como `AudioProcessor` do Media3 via JNI. |
| webOS | Web app com HTML5 media e WebAudio. O DSP é o mesmo C++ compilado para **WebAssembly** (Emscripten) e executado num `AudioWorklet`. |

Depende da Fase 08 (Media Engine), que define a biblioteca, as playlists e os formatos.

## Ferramentas e contas necessárias
| Item | Para quê |
|---|---|
| Android Studio + SDK + NDK + JDK 17 (~8 GB) | Compilar os apps Android, Android TV e Fire TV |
| Conta Google Play Console (taxa única) | Publicar na Play Store |
| Conta Amazon Developer (gratuita) | Publicar na Amazon Appstore (Fire TV) |
| LG webOS TV SDK (CLI via npm) e conta LG Seller Lounge | Gerar e publicar o `.ipk` |
| Modo desenvolvedor na TV LG / ADB na Fire TV | Instalar versões de teste |
| Emscripten | DSP em WebAssembly para o player webOS |

## Ordem recomendada
1. **R1:** API de rede segura no serviço, com testes.
2. **R2:** controle remoto web, já testável no navegador do celular.
3. **R3 e R4:** pacotes webOS (`.ipk`) e Android/TV (`.apk`).
4. **Fase 08:** Media Engine no desktop.
5. **P2:** Tesseract Player Android/TV (Media3 + DSP via JNI).
6. **P3:** Tesseract Player webOS (WebAudio + DSP em WebAssembly).
