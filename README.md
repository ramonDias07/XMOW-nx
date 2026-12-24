# XMOW-nx — X-Men Origins: Wolverine para Nintendo Switch

Port homebrew não oficial de **X-Men Origins: Wolverine – Uncaged Edition** para Nintendo Switch, a partir da edição de
Xbox 360. O ReXGlue recompila o código PowerPC do jogo para ARM64. A camada do app vem do
[gears2-nx](https://github.com/VasilkovND/gears2-nx): ela processa os comandos gráficos Xenos e desenha com Deko3D a
partir dos shaders traduzidos do próprio jogo.

> [!NOTE]
> **Versão 1.1 (build 1.1.0): NRO pronto + instalador novo para Windows.** Não precisa compilar nem instalar Python. O instalador
> gera os arquivos do jogo e os shaders a partir do seu próprio disco. Veja [Instalar](#instalar) e
> [Reportar bugs](#reportar-bugs). Correções pequenas só atualizam o repositório e os links; build nova só se surgir algo
> que melhore muito.
>
> **Atualizado em 22/12/2026:** novo perfil de jogo (PGO), nevoeiro do laboratório corrigido, 229 variantes de shader a mais
> no instalador e os boosts de CPU/GPU reagem à carga do processador em vez do fps. O download chinês não inclui mais o NRO:
> copie o `chinese.dat` ao lado do `XMOW.nro` e escolha CHINESE em SETTINGS. Nada mais mudou: quem já tem a 1.0 troca o `XMOW.nro`
> e o `xmow.toml` (o mesmo NRO vai nos dois zips, o normal e o chinês).

[Instalar](#instalar) · [Reportar bugs](#reportar-bugs) · [Estado atual](docs/estado.md) · [Como compilar](docs/build.md) · [Capturas](#capturas-no-switch) · [Referências](docs/referencias.md) · [English overview](#english-overview)

## Créditos e referências

**Como eu trabalho:** na verdade sou mais um Dr. Frankenstein. Pego técnicas e partes de vários ports, encaixo e crio o que ainda falta para cada jogo rodar. Os maiores ganhos vêm de quem cria do zero: **ChanseyIsTheBest** (a base renut_nx, por trás de quase todos os ports novos de 360) e **StevensND** (NFSMW-NX, LM-NX, Gears-NX e anos de mods e patches de 60 fps para Switch). Sem eles, quase nada aqui rodaria tão bem, nem chegaria aqui tão rápido. Obrigado! Este port começou do gears2-nx do VasilkovND, com partes do singularity-nx, do masseffect-nx e do LoS1-nx.

> **How I work:** honestly, I'm more of a Dr. Frankenstein. I take techniques and pieces from many ports, fit them together, and create whatever is still missing for each game to run. The biggest gains come from people who build things from scratch: **ChanseyIsTheBest** (the renut_nx base behind almost all the new 360 ports) and **StevensND** (NFSMW-NX, LM-NX, Gears-NX, and years of Switch mods and 60 fps patches). Without them, almost nothing here would run as well as it does, or get here so fast. Thank you! This port started from VasilkovND's gears2-nx, with pieces from singularity-nx, masseffect-nx and LoS1-nx.

### Jogo original

- **X-Men Origins: Wolverine** foi desenvolvido pela **Raven Software** e publicado pela **Activision** (2009). A
  *Uncaged Edition* é a versão de Xbox 360 e PlayStation 3. O jogo usa a **Unreal Engine 3** da **Epic Games**.
- **Wolverine** e os **X-Men** são personagens da **Marvel**.

O jogo, os personagens, a arte, a música, as vozes e o design pertencem a essas empresas e às equipes que os criaram. Se
você gosta deste port, apoie as versões oficiais.

### Port e ferramentas

- **VasilkovND** pelo gears2-nx, a base deste port: camada do app, renderizador Deko3D sobre o SDK NX, patches do SDK,
  pipeline de shaders e passes do codegen. [gears2-nx](https://github.com/VasilkovND/gears2-nx)
- **Santiago Quiroz Upegui e colaboradores** pelo port de Gears of War 2 para PC, de onde vêm os passes de traps,
  barreiras de memória e *spin hints*, e **OverkillLabs3** pelo gears-judgement-recomp.
  [gears-of-war-2-pc-port](https://github.com/santiquiroz/gears-of-war-2-pc-port) · [gears-judgement-recomp](https://github.com/OverkillLabs3/gears-judgement-recomp)
- **Tom Clay, colaboradores do Xenia e nx-mod** pelo recompilador, runtime e suporte ao Switch.
  [ReXGlue](https://github.com/rexglue/rexglue-sdk) · [ReXGlue SDK NX](https://github.com/nx-mod/rexglue-sdk-nx)
- **panalexeu** pelo singularity-nx: o patch que desliga o *predicated tiling* no próprio jogo e 7 patches do SDK.
  [singularity-nx](https://github.com/panalexeu/singularity-nx)
- **nebadasSwifty** pelo masseffect-nx, base da busca de lacunas do codegen. [masseffect-nx](https://github.com/nebadasSwifty/masseffect-nx)
- **FurryLilManChild** e colaboradores pelo LoS1-nx, de onde vem o extrator XDVDFS. [LoS1-nx](https://github.com/FurryLilManChild/LoS1-nx)
- **hedge-dev**, **devkitPro**, **SwitchWakerHD** e **Khronos** pelas ferramentas usadas na tradução de shaders.
  [XenosRecomp](https://github.com/hedge-dev/XenosRecomp) · [uam](https://github.com/devkitPro/uam) · [SPIRV-Cross](https://github.com/KhronosGroup/SPIRV-Cross)

Veja de onde veio cada parte e o que é deste port em [Referências](docs/referencias.md).

## Vídeos no Switch físico (0.1.34s)

- [Gameplay 1](docs/videos/xmow-gameplay-1.mp4)
- [Gameplay 2](docs/videos/xmow-gameplay-2.mp4)

## Instalar

Baixe da [release v1.1](https://github.com/ramonDias07/XMOW-nx/releases/tag/v1.1) o `XMOW-nx-v1.1.zip`
(NRO, `xmow.toml` e LEIA-ME) e o instalador `XMOW-nx-installer-v1.1.zip` (instalador novo, também anexado na
release). O jogo não vem incluído.

1. Extraia o instalador e rode `xmow_setup.exe` (Windows). Informe o seu `.iso` do disco de Xbox 360 (**Uncaged
   Edition**, sem title update) ou a pasta do disco já extraído, e uma pasta de saída. Ele extrai o jogo para
   `switch\XMOW\game_root` e gera os arquivos de shader a partir do seu disco, conferindo cada um. Leva de 30 a 45
   minutos e precisa de uns 10 GB livres no PC. Nada é enviado para fora.
2. Copie para a raiz do cartão SD a pasta `switch` do `XMOW-nx-v1.1.zip` e a pasta `switch` que o instalador criou.
   As duas vão para `/switch/XMOW/`.
3. Abra por um forwarder NSP (ou pelo Homebrew Menu em modo aplicativo): o port precisa da memória inteira de
   aplicativo.

**Vindo da 0.1.34s ou da 0.1.35 boost:** os arquivos do jogo e os shaders são os mesmos; troque só o `XMOW.nro` e o
`xmow.toml`.

**Atualizando da v1.0:** substitua o `XMOW.nro` e o `xmow.toml` (o novo `xmow.toml` já traz as novas configurações padrão; para manter as suas, substitua só o `XMOW.nro`).

**Chinês simplificado:** download extra `XMOW-nx-v1.1-chinese.zip` na mesma release (tradução da 3DM; passos no LEIA-ME dele).

O idioma segue o do console, como no Xbox 360 (o disco tem inglês, francês, espanhol e italiano; os outros ficam em
inglês). SETTINGS > LANGUAGE escolhe outro, depois de reiniciar o jogo.

### ⚡ Quer mais desempenho? Use o boost automático

Aperte `+` ou `−` para abrir o menu do port. Os boosts só ligam quando o jogo pesa e desligam sozinhos.

| Opção | Padrão | Até |
| --- | --- | --- |
| CPU BOOST | 1428 MHz | 1785 MHz |
| GPU BOOST | desligado | 768 MHz |

Valores maiores gastam mais bateria e esquentam mais o console.

### Novidades da 1.1 (build 1.1.0)

- **Nevoeiro do laboratório corrigido:** caixas pretas que podiam aparecer na tela vinham do nevoeiro sendo desenhado com dois tamanhos diferentes. O nevoeiro continua como estava.
- **Novo perfil de jogo (PGO):** de seis sessões de jogo mais longas.
- **229 variantes de shader a mais no instalador.**
- **RUMBLE é uma linha só:** OFF ou 25-100 % (padrão 25 %). A aba CONTROLS saiu.
- **CPU BOOST e GPU BOOST seguem a carga de cada processador, não o fps.** CPU BOOST vai até 1428 MHz por padrão. GPU BOOST fica OFF por padrão.
- **VIEW DISTANCE fica em 100 % por padrão:** abaixo disso, partes distantes de algumas cenas do laboratório sumiam.
- **Resolução interna fixa em 960x540 por padrão,** portátil e dock. AUTO (portátil) continua no menu.

### Novidades da 1.0 (build 0.1.39)

- **CPU mais rápida:** opções melhores do recompilador e uma build otimizada com um perfil de jogo real (PGO + LTO). Nos
  testes (mesma cena, mesmas configurações): fps médio 28,9 -> 29,8; o 1 % pior 18,5 -> cerca de 21 fps; quadros acima
  de 40 ms 7,9 % -> 1,5 %. O boost de CPU quase não precisou entrar.
- **Menu novo:** `+` ou `−` abre o menu em SETTINGS; `L` / `R` trocam de aba (SETTINGS, ACHIEVEMENTS, CONTROLS,
  GRAPHICS, FRAME PACING, GPU AND CACHE, DEKO RENDERING, AUDIO, PORT FIXES, LOGS AND DIAGNOSTICS); `+` fecha e salva
  sozinho. Itens com `*` valem depois de reiniciar. Os atalhos antigos `L + R + →` / `L + R + ←` saíram.
- **SETTINGS** reúne o que a maioria precisa: idioma, limite de fps (30, ou 60 EXPERIMENTAL), resoluções (portátil e
  dock, interna e de saída, resolução dinâmica), vibração, layout de botões do Xbox, mudo, upscaler, nitidez, sombras,
  detalhe, distância de visão, iluminação, névoa, contador de FPS, os boosts e RESTORE DEFAULTS (volta às configurações
  desta release; aperte A duas vezes).
- **CPU BOOST e GPU BOOST vêm na própria build** (antes eram um download à parte), em SETTINGS: quando o processador chega ao limite, o clock
  dele sobe até o teto escolhido e volta depois.

> **Aviso de overclock:** com CPU BOOST / GPU BOOST ligados, o port sobe os clocks de CPU e GPU enquanto o processador está no limite e os
> devolve depois e quando o jogo fecha. Todos os tetos estão dentro das tabelas de clock do próprio console. Clocks mais
> altos significam mais calor e gasto de bateria. Use por sua conta e risco: o autor não se responsabiliza por nenhum
> dano. Desligue os dois em SETTINGS se preferir os clocks de fábrica.

**Shaders:** o instalador monta a partir do seu disco a biblioteca de 16.457 shaders e o cache já compilado, então
quase tudo vem pronto. Alguns poucos ainda são compilados no console na primeira vez que uma área os mostra; eles ficam
salvos no SD (`/switch/XMOW/cache`), então uma travadinha curta na primeira visita some nas seguintes. Enquanto compila,
aparece `NEW SHADERS: COMPILING n - PRESS START TO WAIT` no canto superior esquerdo: aperte START para pausar até
terminar, se incomodar. SETTINGS > SHADER COMPILE NOTICE desliga o aviso.

**Problemas conhecidos:** nos tanques do laboratório, às vezes o vidro brilha branco em vez de transparente (reiniciar o
jogo resolve); na parte do barco, alguns traçantes de tiro somem perto da arma.

## Reportar bugs

Bugs podem aparecer. Se achar um, abra uma [issue](https://github.com/ramonDias07/XMOW-nx/issues/new/choose) com o
seguinte, que é o que precisamos para corrigir:

1. Anote o que aconteceu, onde (fase / área), o que você fez logo antes e se acontece de novo.
2. Ligue o log: menu (`+` ou `−`) > aba **LOGS AND DIAGNOSTICS** > **PLAY MODE: NO**, **LOG LEVEL: INFO**. Feche com `+`.
3. Reinicie o jogo e repita o erro. Foto ou vídeo ajudam (`L3 + R3` captura a tela).
4. Anexe num `.zip` a pasta `/switch/XMOW/logs/` inteira (com `logs/rex`), o seu `/switch/XMOW/xmow.toml`, os arquivos
   da hora do erro em `/atmosphere/crash_reports/`, `/atmosphere/fatal_reports/` e `/atmosphere/erpt_reports/`, a
   foto/vídeo, e diga se estava no portátil ou no dock e qual perfil de clock usava.
5. Depois, volte para **PLAY MODE: YES** e **LOG LEVEL: OFF**.

## Estado do port

Versão atual: **1.1** (build 1.1.0) ([release](https://github.com/ramonDias07/XMOW-nx/releases/tag/v1.1), testada no Switch
físico). Mudanças desde a 0.1.16 em [release-v0.1.34f.md](docs/release-v0.1.34f.md); depois disso, nas notas das
releases [v0.1.34s](https://github.com/ramonDias07/XMOW-nx/releases/tag/v0.1.34s) e
[v1.0](https://github.com/ramonDias07/XMOW-nx/releases/tag/v1.0) e [v1.1](https://github.com/ramonDias07/XMOW-nx/releases/tag/v1.1). A atualização de 04/12 da 1.0 só acrescentou o
`achievements/names.toml` (em `/switch/XMOW/xmow/achievements/`).

| Área | Estado |
| --- | --- |
| Switch físico | A primeira fase é jogável do começo ao fim, com HUD, cutscenes, áudio e menus. |
| Desempenho | Portátil com 3D em 960x540: média de 29,8 fps nos testes (limite de 30), quadros lentos raros; boost de CPU/GPU embutido. |
| Dock | Perfil próprio automático: resolução interna 1280x720, saída 1920x1080 (2560x1440 experimental), upscaler OFF/LINEAR/CAS/FSR1. |
| Idioma | Segue o do console (inglês, francês, espanhol ou italiano); SETTINGS > LANGUAGE escolhe outro. |

## Compilar do código-fonte (opcional)

- Um dump `.iso` próprio do disco **X-Men Origins: Wolverine – Uncaged Edition (USA, Europe)** de Xbox 360, sem title
  update. O arquivo de entrada é `default.xex` com SHA-256
  `2f987f7ba3415bf9d1bc63bac3e671fd534eb33bb53878e816500c01bcd15378` (Title ID `41560816`).
- Nintendo Switch com acesso ao Homebrew Menu em modo aplicativo (ou um forwarder NSP) e um cartão SD com espaço para
  o disco extraído (cerca de 6,9 GB) e os shaders (cerca de 650 MB).
- Windows com Python, CMake, Ninja, LLVM-MinGW, DXC, devkitPro e o `rexglue` de host, como explica o
  [guia de build](docs/build.md).

O extrator copia o disco para `assets/game_root`. A recompilação e os shaders são gerados localmente a partir do seu
dump. A entrega fica em `out/sd/switch/XMOW/`, e o disco extraído vai em `game_root/` dentro dela.

## O que há no código

| Pasta | Conteúdo |
| --- | --- |
| `app/` | Camada do app (do gears2-nx, adaptada ao Wolverine), CMake do Switch, configuração `xmow.toml` e o manifesto do codegen com as funções extras do jogo. |
| `patches/` | Alterações do ReXGlue SDK NX (camada do gears2-nx e mudanças do XMOW), aplicadas sobre um commit fixo. |
| `tools/` | Preparação do SDK, extração do disco, codegen e passes sobre o código gerado, pipeline de shaders e build. |
| `docs/` | Guia de compilação, estado e histórico dos testes, referências. |

## No Switch

| Comando | Função |
| --- | --- |
| `+` ou `−` | Menu do port (abre em SETTINGS; `L` / `R` trocam de aba; `+` fecha e salva). |
| `L3 + R3` | Captura de tela. |
| `START` | Com o aviso de shaders na tela, pausa até a compilação terminar. |

O port grava logs em `/switch/XMOW/logs/`. Shaders que faltarem na biblioteca vão para `shaders_dump/`.

## Capturas no Switch

Captura feita no Switch físico, numa build recente: as cutscenes já aparecem com imagem correta. O estado do gameplay está em [Estado atual](docs/estado.md).

![Cutscene de abertura com o título do jogo](docs/screenshots/cutscene.jpg)

## Contribuições

Testes no console, sugestões e pull requests são bem-vindos. Se você testar, conte a build, a cena e o que aparece na
tela, e anexe `logs/` e, se tiver, uma captura `L3 + R3`. Para propor uma correção de renderização, descreva o desenho
ou a passada afetada e, se possível, compare capturas antes e depois na mesma cena.
[Issues](https://github.com/ramonDias07/XMOW-nx/issues) · [Contribuidores](CONTRIBUTORS.md)

Se o projeto for útil, deixe uma estrela no GitHub para acompanhar o repositório.

## English overview

**XMOW-nx** is an unofficial Nintendo Switch homebrew port of **X-Men Origins: Wolverine – Uncaged Edition** from
Xbox 360. It uses ReXGlue for static recompilation and the app layer and Deko3D renderer of
[gears2-nx](https://github.com/VasilkovND/gears2-nx).

**Videos on a physical Switch (0.1.34s):** [gameplay 1](docs/videos/xmow-gameplay-1.mp4), [gameplay 2](docs/videos/xmow-gameplay-2.mp4).

**Install (release v1.1, build 1.1.0: ready NRO + new Windows installer, no building, no Python):** the
[release](https://github.com/ramonDias07/XMOW-nx/releases/tag/v1.1) has `XMOW-nx-v1.1.zip` (NRO, `xmow.toml`, readme)
and `XMOW-nx-installer-v1.1.zip` (new installer, not the same as 0.1.34s). The game is not included.
**Updated 22 Dec 2026:** new play profile (PGO), lab fog fix, 229 more shader variants in installer, CPU/GPU boosts react to processor load instead of fps. Chinese download no longer includes NRO: copy `chinese.dat` next to `XMOW.nro` and pick CHINESE in SETTINGS. Nothing else changed: if you have 1.0, just replace `XMOW.nro` and `xmow.toml` (the same NRO is in both zips, the main one and the Chinese one).

1. Extract the installer and run `xmow_setup.exe`. Give it your own Xbox 360 `.iso` (**Uncaged Edition**, no title
   update) or the extracted disc folder, and an output folder. It extracts the game to `switch\XMOW\game_root` and builds
   the shader files from your disc, checking each one. It takes 30–45 minutes and about 10 GB free; nothing is uploaded.
2. Copy the `switch` folder from `XMOW-nx-v1.1.zip` and the `switch` folder the installer made to the root of your SD
   card. Both go to `/switch/XMOW/`.
3. Open it through an NSP forwarder (or the Homebrew Menu in application mode): it needs the full application memory.

Coming from 0.1.34s or the 0.1.35 boost build: game files and shaders are the same, just replace `XMOW.nro` and
`xmow.toml`. The game follows the console language (English, French, Spanish or Italian; anything else plays in
English); SETTINGS > LANGUAGE picks another one after a restart.

**Simplified Chinese (简体中文):** extra download `XMOW-nx-v1.1-chinese.zip` in the same release (3DM translation; steps in its LEIA-ME).

**Updating from 1.0:** replace `XMOW.nro` and `xmow.toml` (the new `xmow.toml` has the new defaults; to keep yours, replace only `XMOW.nro`).

**About "1.0":** from now on updates are mainly fixes for bugs that turn up, or a new build if a big performance gain
appears. It is not an "official game release" label.

### ⚡ Want more performance? Use the auto boost

Press `+` or `−` to open the port menu. The boosts only turn on when the game is heavy, then turn off by themselves.

| Option | Default | Up to |
| --- | --- | --- |
| CPU BOOST | 1428 MHz | 1785 MHz |
| GPU BOOST | OFF | 768 MHz |

Higher values use more battery and make the console warmer.

**New in 1.1 (build 1.1.0):**
- **Lab fog fixed:** black boxes that could appear on screen came from fog being drawn with two different sizes. Fog remains as it was.
- **New play profile (PGO):** from six longer play sessions.
- **229 more shader variants in installer.**
- **RUMBLE is a single row:** OFF or 25–100 % (default 25 %). CONTROLS tab removed.
- **CPU BOOST and GPU BOOST follow processor load, not fps.** CPU BOOST goes up to 1428 MHz by default. GPU BOOST is OFF by default.
- **VIEW DISTANCE defaults to 100 %:** below that, distant parts of some lab scenes disappeared.
- **Internal resolution fixed at 960x540 by default,** handheld and docked. AUTO (handheld) stays in menu.

**New in 1.0 (build 0.1.39):**
- Faster CPU code: better recompiler settings plus a build optimized with a real play profile (PGO + LTO). In the tests
  (same scene, same settings): average 28.9 -> 29.8 fps, worst 1 % of frames 18.5 -> about 21 fps, slow frames (over
  40 ms) 7.9 % -> 1.5 %; the CPU boost was almost never needed.
- New menu: `+` or `−` opens it on SETTINGS; `L` / `R` switch tabs (SETTINGS, ACHIEVEMENTS, CONTROLS, GRAPHICS, FRAME
  PACING, GPU AND CACHE, DEKO RENDERING, AUDIO, PORT FIXES, LOGS AND DIAGNOSTICS); `+` closes and saves automatically.
  Rows marked `*` apply after a restart. The old `L + R + →` / `L + R + ←` shortcuts are gone.
- SETTINGS holds what most players need: language, frame rate cap (30, or 60 EXPERIMENTAL), resolutions (handheld and
  docked, internal and output, dynamic resolution), rumble, Xbox button layout, mute, upscaler, sharpness, shadows,
  detail, view distance, lighting, fog, FPS counter, the boosts and RESTORE DEFAULTS (press A twice).
- CPU BOOST and GPU BOOST are now part of the build (they were a separate download), in SETTINGS.

> **Overclock notice:** with CPU BOOST / GPU BOOST on, the port raises the CPU and GPU clocks while that processor is at its limit
> and gives them back afterwards and when the game closes. All ceilings are within the console's own clock tables. Higher
> clocks mean more heat and battery use. Use at your own risk: the author is not responsible for any damage. Turn both OFF
> in SETTINGS if you prefer stock clocks.

**Shaders:** the installer builds the 16,457-shader library and the precompiled cache from your disc, so almost
everything is ready. A few shaders are still compiled on the console the first time an area shows them; they are saved
to the SD (`/switch/XMOW/cache`), so a short stutter on a first visit goes away on later visits. While it compiles, the
top left shows `NEW SHADERS: COMPILING n - PRESS START TO WAIT`; press START to pause until it finishes if it bothers
you. SETTINGS > SHADER COMPILE NOTICE turns the notice off.

**Known issues:** lab tanks: sometimes the glass glows bright white instead of clear (restarting the game fixes it);
boat section: some bullet tracers fade out close to the gun.

**Reporting bugs:** bugs can show up. Please open an [issue](https://github.com/ramonDias07/XMOW-nx/issues/new/choose):
note what happened, where and what you did; turn the log on (menu > LOGS AND DIAGNOSTICS tab > PLAY MODE: NO, LOG
LEVEL: INFO, close with `+`); restart and repeat the problem (`L3 + R3` captures the screen); then attach a `.zip` with
the whole `/switch/XMOW/logs/` folder (including `logs/rex`), your `xmow.toml`, the files from that time in
`/atmosphere/crash_reports/`, `/atmosphere/fatal_reports/` and `/atmosphere/erpt_reports/`, the picture/video, and say
handheld or docked and your clock profile. Set PLAY MODE: YES and LOG LEVEL: OFF afterwards.

Building from source is still possible: [build guide in Portuguese](docs/build.md) · [Test history](docs/estado.md)

**Original game and legal notice.** *X-Men Origins: Wolverine* was developed by **Raven Software** and published by
**Activision**. Wolverine and the X-Men are **Marvel** characters. Unreal Engine is a trademark of **Epic Games**. This is
a non-commercial fan project. It is **not affiliated with or endorsed by** Activision, Raven Software, Marvel, Disney,
Epic Games, Microsoft or Nintendo. No game files, shaders or keys are distributed: the installer makes them from your
own disc. You must own the original disc and make your own dump. Rights holders with a concern can open an issue, and the material will be reviewed or removed
promptly.

## Apoio / Support

Se você curte o projeto e quiser apoiar / If you enjoy my work and want to support me:

[![ko-fi](https://ko-fi.com/img/githubbutton_sm.svg)](https://ko-fi.com/houndbrramon)

## Aviso legal

Este é um projeto de fãs, não oficial e sem fins lucrativos. **Não tem afiliação, patrocínio nem aprovação** da
Activision, Raven Software, Marvel, Disney, Epic Games, Microsoft ou Nintendo.

- *X-Men*, *Wolverine* e os personagens relacionados são marcas e obras protegidas da Marvel. O jogo é © Activision.
  *Unreal Engine* é marca da Epic Games.
- *Xbox 360* é marca da Microsoft Corporation e *Nintendo Switch* é marca da Nintendo. Os nomes aparecem aqui só para
  indicar compatibilidade.
- Este projeto **não distribui** o jogo, seus arquivos de dados, áudio, vídeo, texturas, shaders nem chaves. O
  instalador gera os arquivos do jogo e os shaders a partir de um disco original adquirido legalmente e de um dump feito
  pela própria pessoa. Não peça nem compartilhe ISOs nem arquivos do jogo.
- Titulares de direitos com alguma objeção podem abrir uma [issue](https://github.com/ramonDias07/XMOW-nx/issues). O
  material será revisto ou removido prontamente.

## Licenças

O código deste port segue a GPL-3.0, a mesma do gears2-nx. Os componentes de terceiros mantêm suas licenças em
[`licenses/`](licenses/) e nas próprias árvores. A GPL-3.0 vale apenas para o código deste repositório e não cobre o
jogo original nem os dados extraídos dele. O dump, os arquivos do jogo, os shaders e caches derivados e os saves ficam
no computador e no cartão de quem instala. O instalador (`tools/installer/`) também é GPL-3.0, e as licenças das
ferramentas que ele embute estão no próprio pacote.
