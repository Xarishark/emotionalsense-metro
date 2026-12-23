# Símbolos de botão e troca ○/✕ (CE-KR, ULKS-46190; BS-KR, ULKS-46189 desde a Rodada 34)

Duas opções independentes de controle e interface:

| Opção | Valores | Padrão | CLI do host | Variável de ambiente | Chave `launcher.json` |
|---|---|---|---|---|---|
| Estilo de botões | `auto`, `playstation`, `xbox`, `steamdeck`, `nintendo`, `keyboard` | `auto` (Xbox até aparecer outro controle) | `--buttons` | `EMOTIONALSENSE_METRO_BUTTONS` | `buttons` |
| Confirmação nos menus | `auto`, `cross` (✕), `circle` (○) | `auto`: ✕; ○ (o A) no controle Nintendo | `--confirm` | `EMOTIONALSENSE_METRO_CONFIRM` | `confirm` |

Precedência: CLI > variável de ambiente > `launcher.json` > padrão.

## Como funciona (`game/buttons.c` + `game/editions/ce_kr_glyphs.inc`)
- **Repintura no renderer Vulkan (`psp_render_set_glyph_rules` / `psp_render_set_glyph_map`):** apenas a cópia enviada ao Vulkan é repintada usando regras numéricas `(chave, w, h, x, y, gw, gh, símbolo, rot)` — nenhum pixel ou PNG do jogo é incluído no repositório. O renderer `software` mantém os símbolos PlayStation originais.
  - `auto` (padrão): segue o controle que apertou algo por último (`psp_window_pad_kind()`: Xbox, PlayStation, Switch, Steam Deck), troca o mapa de símbolos na hora, mantém o estilo atual quando só o teclado é usado e começa como Xbox (no Android, como PlayStation: os botões de toque são os do PSP). Controles de PS3, PS4 e PS5 mostram os símbolos PlayStation. Para teste sem controle: `EMOTIONALSENSE_METRO_TEST_PAD="1@0,2@650"` (tipo`@`vblank, em ordem) simula o tipo de controle.
  - `playstation`: ícones originais (ou trocados quando o ✕ confirma).
  - `xbox`: `A` (verde), `B` (vermelho), `X` (azul), `Y` (amarelo), `View` (`SELECT`) e `LB`/`RB`.
  - `steamdeck`: `A`, `B`, `X`, `Y` brancos (a disposição do Xbox), `View` (`SELECT`) e `L1`/`R1`.
  - `nintendo`: `B`, `A`, `Y`, `X` (brancos), `-` (`SELECT`) e `L`/`R`.
  - `keyboard`: `X` no círculo e `A` no quadrado (usando os traços `A/B/X/Y` disponíveis no `psprecomp` `3cd2487`; cruz e triângulo permanecem como ícones).
- **Confirmar (`--confirm auto|cross|circle`):** `auto` (padrão) faz o ✕/A confirmar e o ○/B cancelar; num controle Nintendo (ou com `--buttons nintendo`) o A, na posição do ○, confirma. Um `original` salvo por versões antigas era o padrão de então e é lido como `auto`. O host liga `SDL_GAMECONTROLLER_USE_BUTTON_LABELS=0` por cima do ambiente (o Steam liga `1`), para os botões valerem pela posição. No Steam Deck com Steam Input, um controle Nintendo aparece como Xbox e a exceção não se aplica.
- **Troca ○/✕ fora da música (quando o ✕ confirma):** usa `psp_ctrl_set_face_swap(1, metro_buttons_swap_now)`, ativo apenas quando `METRO_SCENE_WORD != METRO_SCENE_MAINGAME` ou quando o `ScorePlayer` está pausado (`sp_state == 2`). Durante a música ativa (`sp_state == 1`), `○` e `✕` nunca são invertidos. Nos menus, o mapa de glifos acompanha o botão físico correspondente.

- **Pack de texturas e mips (R25):** o host liga `EMOTIONALSENSE_PACK_MIPS` com o pack (R21b). A repintura escreve só o nível 0; com a cadeia de mips a textura amostrada em escala menor mostrava o símbolo original e **nenhum símbolo aparecia** com o pack. Agora uma textura repintada fica só com o nível 0 (`render_vulkan.c`). O log traz `glyph repaint: n=... key=... map=...` nas primeiras repinturas; a rota `buttons_xbox`/`buttons_auto` do `check_scripts` (com `METRO_RENDERER=vulkan`) falha se não houver nenhuma.
- **Popup do modo Arcade:** a tela de escolha de modo (`✕ EXIT` / `○ OK`) usa a chave `0x4ad7e1154543ade9` (`256×128`, mesma disposição da `0xa758...`), que não tinha regra; agora tem (11 regras em 5 texturas).

## Atlas mapeados no CE-KR (16 regras em 7 texturas)
Mapeados via `EMOTIONALSENSE_TEX_DUMP` (título, seleção de modo/música, pausa e resultado, fora do repositório):
- `0x951db0d06ebe3de0` (`128×64`): rodapé da seleção de música (`□`, `✕`, `○` e pílula `SELECT`).
- `0x6bab35fd12e03e20` (`64×32`): ícone `△` (`EFFECTOR`).
- `0xa758bce6f1106c22` (`256×128`): seleção de modo / popups (`✕` cancelar, `○` confirmar).
- `0x4ad7e1154543ade9` (`256×128`): escolha de modo do Arcade (`✕` sair, `○` OK).
- `0xb68b249335656c16` (`128×16`): barra de velocidade (`L` e `R`).
- `0x715f0a6a82cf075c` (`128×64`): rodapé do mapa do Club Tour (`□`, `✕`, `○`).
- `0xd53a62765d6ac16f` (`128×64`): `✕` e `○` dos popups do Club Tour.

## Black Square (BS-KR, Rodada 34)
Mesmo mecanismo (`game/buttons.c`), regras próprias em `game/editions/bs_kr_glyphs.inc` (`METRO_GLYPH_RULES_INC`, flag `METRO_HAS_BUTTONS`): 13 regras em 6 texturas, só números. As chaves vieram de `EMOTIONALSENSE_TEX_DUMP` e `EMOTIONALSENSE_DRAW_TRACE` nas telas do próprio disco (rotas `scripts/dump/bs_kr/`), e os retângulos de uma análise de componentes conexos do alfa dos PNGs do dump (fora do repositório). O rodapé do BS é em coreano ("□ 장비 ✕ 취소 ○ 결정"); o texto não é tocado, só os ícones.
- `0x8e107574e5134fa2` (`128×64`): rodapé da seleção de música, □ ✕ ○ em `1,1` / `21,1` / `41,1` (18×18); a mesma disposição da `0x951d...` do CE, mas **sem** pílula SELECT.
- `0x7c7bf6a9c73e5e82` (`128×64`, R51): rodapé da seleção do Freestyle/Arcade (cena 12), com o texto em inglês: □ ✕ ○ em `1,1` / `21,1` / `41,1` (18×18) e a pílula SELECT (palavra em `4,25`, 27×8). Antes não tinha regra: só o rodapé da seleção do Club (`0x8e10...`) era repintado, e no Steam Deck/Xbox o rodapé do Freestyle ficava com os símbolos PlayStation. Rota `bs_buttons_footer`.
- `0xdd87d43233da706c` (`64×64`): rodapé do mapa do Club Tour, □ em `25,45`, ✕ em `45,24`, ○ em `45,44`.
- `0x24e83d0fff4c2e67` (`64×32`): △ do EFFECTOR em `1,15` (12×12; o do CE é 15×15).
- `0x6a471c3d7d146922` (`128×64`): ✕ e ○ de popups em `1,45` / `21,45`. Só aparece desenhada fora da tela nas rotas (o repaint dispara na carga); não vista na tela.
- `0x7d375dc78d256903` (`128×16`, a barra de velocidade da seleção): pílulas L em `10,1` e R em `109,1` (10×7). No modo Respect o host esconde a barra e desenha a dele (`speed.c`), que já usa o rótulo do estilo.
- `0xed7ef856d02e2adf` (`256×64`, o painel **SPEED SLIDER** do menu de pausa): pílulas L em `32,36` e R em `131,36`.
- A dica "Press SELECT for options" do título é do host (diálogo da R33), não uma textura do jogo; o BS não tem outros símbolos no título, no resultado nem no HUD.
- **Medido (Vulkan, janela real, rota Club Tour + seleção + pausa):** `playstation`, `xbox` (X azul = □, A verde = ✕, B vermelho = ○, Y = △), `nintendo` (Y B A), `keyboard` e `steamdeck` com os símbolos certos nas três telas; as pílulas L/R trocam para LB/RB, L/R e L1/R1. `--confirm cross --buttons xbox`: o rodapé troca (cancelar = B, confirmar = A) e a rota navega confirmando com ✕; o log traz `confirm=cross` nos menus, `circle` durante a música, `cross` na pausa e `circle` ao continuar. As rotas confirmam com ○ (`check_scripts.sh` exporta `EMOTIONALSENSE_METRO_CONFIRM=circle`). Com o pack de texturas ligado os seis atlas continuam com os símbolos (as chaves de glifo ficam PNG, sem mips, como na R25). Rotas `bs_buttons_xbox` e `bs_buttons_cross` no `check_scripts.sh`.
