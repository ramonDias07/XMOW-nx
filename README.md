# XMOW-nx — X-Men Origins: Wolverine para Nintendo Switch

Port homebrew não oficial de **X-Men Origins: Wolverine – Uncaged Edition** para Nintendo Switch, a partir da edição de
Xbox 360. O ReXGlue recompila o código PowerPC do jogo para ARM64. A camada do app vem do
[gears2-nx](https://github.com/VasilkovND/gears2-nx): ela processa os comandos gráficos Xenos e desenha com Deko3D a
partir dos shaders traduzidos do próprio jogo.

> [!NOTE]
> **Versão final 0.1.34s: NRO pronto + instalador para Windows.** Não precisa compilar nem instalar Python. O instalador
> gera os arquivos do jogo e os shaders a partir do seu próprio disco. Veja [Instalar](#instalar) e
> [Reportar bugs](#reportar-bugs). Correções pequenas só atualizam o repositório e os links; build nova só se surgir algo
> que melhore muito.

[Instalar](#instalar) · [Reportar bugs](#reportar-bugs) · [Estado atual](docs/estado.md) · [Como compilar](docs/build.md) · [Capturas](#capturas-no-switch) · [Referências](docs/referencias.md) · [English overview](#english-overview)

## Vídeos no Switch físico (0.1.34s)

- [Gameplay 1](docs/videos/xmow-gameplay-1.mp4)
- [Gameplay 2](docs/videos/xmow-gameplay-2.mp4)

## Instalar

Na [release v0.1.34s](https://github.com/ramonDias07/XMOW-nx/releases/tag/v0.1.34s) há dois arquivos:
`XMOW-nx-v0.1.34s.zip` (NRO, `xmow.toml` e LEIA-ME) e `XMOW-nx-installer-v0.1.34s.zip` (instalador). O jogo não vem
incluído.

**Build BOOST (0.1.35, opcional):** a mesma release tem também `XMOW-nx-v0.1.35-boost.zip`. É o mesmo jogo, com o mesmo
instalador e os mesmos shaders; muda só o NRO (e o `xmow.toml`), que ganha um boost dinâmico de CPU e GPU no menu rápido.
Quando o fps cai abaixo de ~27, a CPU sobe até o teto escolhido (1224/1428/1581/1785 MHz) e volta sozinha após 3 s sem
quedas. Quando o limite é a GPU, ela sobe até o teto (614 por padrão; 768 = clock do dock; 921) e volta. Funciona por cima
do clock que estiver valendo (o do console ou um perfil sys-clk/HorizonOC). Com os dois em OFF, fica igual à 0.1.34s.

O que melhora em relação ao build sem boost (mesmas configurações; medido no teste 62, em cenas diferentes, então é uma
estimativa):

| Perfil | Métrica | Sem boost | Com boost |
|---|---|---|---|
| HorizonOC 1428 | fps médio | 28,58 | 29,40 (+3 %) |
| HorizonOC 1428 | 1 % low | 17,2 | 19,9 (+16 %) |
| HorizonOC 1428 | quadros acima de 40 ms | 9,7 % | 3,9 % (-60 %) |
| Clock padrão 1020 | fps médio | 27,64 | 28,82 (+4 %) |
| Clock padrão 1020 | 1 % low | 16,5 | 18,3 (+11 %) |
| Clock padrão 1020 | quadros acima de 40 ms | 17,6 % | 8,3 % (-53 %) |

Há mais calor e gasto de bateria só enquanto um boost está ativo (nas lutas, sobre um perfil de 1428, a CPU ficou em boost
25-33 % do tempo). O build sem boost continua disponível para quem prefere os clocks intocados.

Observação: as configurações do BOOST ficam no `xmow.toml` do zip do boost. Se você copiar só o novo `XMOW.nro` por cima de uma instalação antiga e mantiver o seu `xmow.toml` antigo, o CPU BOOST fica em OFF (o GPU BOOST já vem ligado por padrão). Para ter os dois, use o `xmow.toml` do zip do boost, ou ligue o CPU BOOST no menu rápido (UP TO 1785) e salve. Uma instalação completa a partir do zip do boost não precisa de nada a mais.

> **Aviso de overclock:** o build BOOST sobe os clocks de CPU e GPU enquanto é preciso. Todos os tetos estão dentro das
> tabelas de clock do próprio console (1785 MHz de CPU é o clock de boost do sistema; 768 MHz de GPU é o clock do dock), e
> o port devolve o clock quando o boost termina e quando o jogo fecha. Mesmo assim, clocks mais altos significam mais calor
> e gasto de bateria. Use por sua conta e risco: o autor não se responsabiliza por nenhum dano. Dá para desligar nos menus
> ou usar o build sem boost.

1. Extraia o instalador e rode `xmow_setup.exe` (Windows). Informe o seu `.iso` do disco de Xbox 360 (**Uncaged
   Edition**, sem title update) ou a pasta do disco já extraído, e uma pasta de saída. Ele extrai o jogo para
   `switch\XMOW\game_root` e gera os 4 arquivos de shader a partir do seu disco, conferindo cada um. Leva de 30 a 45
   minutos e precisa de uns 10 GB livres no PC. Nada é enviado para fora.
2. Copie para a raiz do cartão SD a pasta `switch` do `XMOW-nx-v0.1.34s.zip` e a pasta `switch` que o instalador criou.
   As duas vão para `/switch/XMOW/`.
3. Abra por um forwarder NSP (ou pelo Homebrew Menu em modo aplicativo): o port precisa da memória inteira de
   aplicativo.
O idioma segue o do console, como no Xbox 360 (o disco tem inglês, francês, espanhol e italiano; os outros ficam em
inglês). Menu rápido > LANGUAGE escolhe outro, depois de reiniciar o jogo.

**Vindo da 0.1.34f:** só o `shadercache_dksh_vs.bin` mudou. Rode o instalador novo com `--no-game-root` (não copia o
jogo de novo), copie o `shadercache_dksh_vs.bin` novo por cima do antigo e troque o `XMOW.nro` e o `xmow.toml`.

**Jogo mais fluido (recomendado):** as lutas pesadas são limitadas pela CPU. Com sys-clk ou HorizonOC, crie um perfil
para este jogo com a **CPU em 1428 MHz, portátil e no dock** (foi o usado nos testes). No clock de fábrica, baixar a
resolução interna (menu rápido > INTERNAL RESOLUTION) ajuda nas cenas pesadas. O port não muda o clock da CPU por
enquanto.

**Aviso de shaders:** quando o jogo compila um shader novo (causa das travadinhas curtas), aparece
`NEW SHADERS: COMPILING` no canto superior esquerdo. Se incomodar, aperte START para pausar, espere
`NEW SHADERS: DONE` e continue (compila mais rápido pausado). Menu rápido > SHADER NOTICE desliga o aviso.

## Reportar bugs

Bugs podem aparecer. Se achar um, abra uma [issue](https://github.com/ramonDias07/XMOW-nx/issues/new/choose) com o
seguinte, que é o que precisamos para corrigir:

1. Anote o que aconteceu, onde (fase / área), o que você fez logo antes e se acontece de novo.
2. Ligue o log: `L + R + →` > **LOGS AND DIAGNOSTICS** > **PLAY MODE: NO**, **LOG LEVEL: INFO**, **SAVE TO CONFIG**.
3. Reinicie o jogo e repita o erro. Foto ou vídeo ajudam (`L3 + R3` captura a tela).
4. Anexe num `.zip` a pasta `/switch/XMOW/logs/` inteira (com `logs/rex`), o seu `/switch/XMOW/xmow.toml`, os arquivos
   da hora do erro em `/atmosphere/crash_reports/`, `/atmosphere/fatal_reports/` e `/atmosphere/erpt_reports/`, a
   foto/vídeo, e diga se estava no portátil ou no dock e qual perfil de clock usava.
5. Depois, volte para **PLAY MODE: YES** e **LOG LEVEL: OFF**.

## Estado do port

Versão final: **0.1.34s** ([release](https://github.com/ramonDias07/XMOW-nx/releases/tag/v0.1.34s), testada no Switch
físico). Mudanças desde a 0.1.16 em [release-v0.1.34f.md](docs/release-v0.1.34f.md); da 0.1.34f para a 0.1.34s, nas
notas da [release](https://github.com/ramonDias07/XMOW-nx/releases/tag/v0.1.34s).

| Área | Estado |
| --- | --- |
| Switch físico | A primeira fase é jogável do começo ao fim, com HUD, cutscenes, áudio e menus. |
| Desempenho | Cerca de 25 a 30 % mais FPS que a 0.1.34f nas cenas mais pesadas de GPU; lutas limitadas pela CPU (perfil de 1428 MHz recomendado). |
| Dock | Perfil próprio automático: resolução interna 1280x720, saída 1920x1080 (2560x1440 experimental), upscaler OFF/LINEAR/CAS/FSR1. |
| Idioma | Segue o do console (inglês, francês, espanhol ou italiano); menu rápido > LANGUAGE escolhe outro. |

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
| `+` e `−` juntos | Menu rápido do port (resolução de saída, GPU boost oficial, névoa de altura e outras opções). |
| `L + R + →` | Ajustes avançados (renderização, desempenho e diagnóstico). |
| `L3 + R3` | Captura de diagnóstico do próximo quadro (texturas resolvidas em `volcado_NN/` e trace no log). |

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

## Créditos e referências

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

## English overview

**XMOW-nx** is an unofficial Nintendo Switch homebrew port of **X-Men Origins: Wolverine – Uncaged Edition** from
Xbox 360. It uses ReXGlue for static recompilation and the app layer and Deko3D renderer of
[gears2-nx](https://github.com/VasilkovND/gears2-nx).

**Videos on a physical Switch (0.1.34s):** [gameplay 1](docs/videos/xmow-gameplay-1.mp4), [gameplay 2](docs/videos/xmow-gameplay-2.mp4).

**Install (release v0.1.34s: ready NRO + Windows installer, no building, no Python):** the
[release](https://github.com/ramonDias07/XMOW-nx/releases/tag/v0.1.34s) has `XMOW-nx-v0.1.34s.zip` (NRO, `xmow.toml`,
readme) and `XMOW-nx-installer-v0.1.34s.zip`. The game is not included.

**Optional BOOST build (0.1.35):** the same release also has `XMOW-nx-v0.1.35-boost.zip`: same game, same installer and
shaders, only the NRO (and `xmow.toml`) change. It adds a dynamic CPU / GPU boost in the quick menu: below ~27 fps the CPU
goes up to the chosen ceiling (1224/1428/1581/1785 MHz) and comes back after 3 s without drops; when the GPU is the limit
it goes up to its ceiling (614 default; 768 = docked clock; 921) and comes back. It works on top of the clock in use
(stock or a sys-clk/HorizonOC profile). With both OFF it behaves like 0.1.34s.

What it improves over the build without boost (same settings; test 62, different scenes, so an estimate): about half of
the slow frames (over 40 ms) gone (1428 profile: 9.7 % -> 3.9 %; stock: 17.6 % -> 8.3 %); 1 % low up 11-16 % (1428:
17.2 -> 19.9 fps; stock: 16.5 -> 18.3 fps), so heavy fights and big effects recover faster; average fps +3-4 % (it was
already close to 30). Extra heat and battery use only while a boost is active (the CPU boost was on 25-33 % of the time in
fights on top of a 1428 profile). The build without boost stays available for anyone who prefers the clocks untouched.

Note: the BOOST settings live in the xmow.toml of the boost zip. If you copy only the new XMOW.nro over an older install and keep your old xmow.toml, the CPU BOOST stays OFF (the GPU BOOST is on by default). To get both, use the xmow.toml from the boost zip, or turn CPU BOOST on in the quick menu (UP TO 1785) and save. A full install from the boost zip needs nothing extra.

> **Overclock notice:** the BOOST build raises the CPU and GPU clocks while needed. All ceilings are within the console's
> own clock tables (1785 MHz CPU = the system's boost clock, 768 MHz GPU = the docked clock), and the clocks are given back
> when the boost ends and when the game closes. Higher clocks mean more heat and battery use. Use at your own risk: the
> author is not responsible for any damage. It can be turned off in the menus, or use the build without boost.

1. Extract the installer and run `xmow_setup.exe`. Give it your own Xbox 360 `.iso` (**Uncaged Edition**, no title
   update) or the extracted disc folder, and an output folder. It extracts the game to `switch\XMOW\game_root` and builds
   the 4 shader files from your disc, checking each one. It takes 30–45 minutes and about 10 GB free; nothing is uploaded.
2. Copy the `switch` folder from `XMOW-nx-v0.1.34s.zip` and the `switch` folder the installer made to the root of your SD
   card. Both go to `/switch/XMOW/`.
3. Open it through an NSP forwarder (or the Homebrew Menu in application mode): it needs the full application memory.

The game follows the console language (English, French, Spanish or Italian; anything else plays in English). Quick menu
(`+` and `−` together) > LANGUAGE picks another one after a restart.

**This is the final version.** Small fixes only update the repository and the download links; a new build comes only if
something that improves the game a lot turns up. Coming from 0.1.34f: only `shadercache_dksh_vs.bin` changed (run the new
installer with `--no-game-root`), plus the new `XMOW.nro` and `xmow.toml`.

**Smoother gameplay (recommended):** heavy fights are CPU-limited. With sys-clk or HorizonOC, make a profile for this
game with the **CPU at 1428 MHz, handheld and docked**. At stock clocks, a lower internal resolution (quick menu >
INTERNAL RESOLUTION) helps. When a new shader compiles, the top left shows `NEW SHADERS: COMPILING`; press START to
pause until it says DONE if the stutters bother you (quick menu > SHADER NOTICE turns it off).

**Reporting bugs:** bugs can show up. Please open an [issue](https://github.com/ramonDias07/XMOW-nx/issues/new/choose):
note what happened, where and what you did; turn the log on (`L + R + →` > LOGS AND DIAGNOSTICS > PLAY MODE: NO, LOG
LEVEL: INFO, SAVE TO CONFIG); restart and repeat the problem (`L3 + R3` captures the screen); then attach a `.zip` with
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
