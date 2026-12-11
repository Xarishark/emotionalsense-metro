# Símbolos de botão e troca ○/✕ (CE-KR, ULKS-46190)

Duas opções independentes de controle e interface:

| Opção | Valores | Padrão | CLI do host | Variável de ambiente | Chave `launcher.json` |
|---|---|---|---|---|---|
| Estilo de botões | `auto`, `playstation`, `xbox`, `steamdeck`, `nintendo`, `keyboard` | `auto` | `--buttons` | `EMOTIONALSENSE_METRO_BUTTONS` | `buttons` |
| Confirmação nos menus | `original`, `cross` | `original` | `--confirm` | `EMOTIONALSENSE_METRO_CONFIRM` | `confirm` |

Precedência: CLI > variável de ambiente > `launcher.json` > padrão.

## Como funciona (`game/buttons.c` + `game/editions/ce_kr_glyphs.inc`)
- **Repintura no renderer Vulkan (`psp_render_set_glyph_rules` / `psp_render_set_glyph_map`):** apenas a cópia enviada ao Vulkan é repintada usando regras numéricas `(chave, w, h, x, y, gw, gh, símbolo, rot)` — nenhum pixel ou PNG do jogo é incluído no repositório. O renderer `software` mantém os símbolos PlayStation originais.
  - `auto` (padrão): segue o controle que apertou algo por último (`psp_window_pad_kind()`: Xbox, PlayStation, Switch, Steam Deck), troca o mapa de símbolos na hora, mantém o estilo atual quando só o teclado é usado e começa como PlayStation. Para teste sem controle: `EMOTIONALSENSE_METRO_TEST_PAD="1@0,2@650"` (tipo`@`vblank, em ordem) simula o tipo de controle.
  - `playstation`: ícones originais (ou trocados quando `--confirm cross`).
  - `xbox`: `A` (verde), `B` (vermelho), `X` (azul), `Y` (amarelo), `View` (`SELECT`) e `LB`/`RB`.
  - `steamdeck`: `A`, `B`, `X`, `Y` brancos (a disposição do Xbox), `View` (`SELECT`) e `L1`/`R1`.
  - `nintendo`: `B`, `A`, `Y`, `X` (brancos), `-` (`SELECT`) e `L`/`R`.
  - `keyboard`: `X` no círculo e `A` no quadrado (usando os traços `A/B/X/Y` disponíveis no `psprecomp` `3cd2487`; cruz e triângulo permanecem como ícones).
- **Troca ○/✕ fora da música (`--confirm cross`):** usa `psp_ctrl_set_face_swap(1, metro_buttons_swap_now)`, ativo apenas quando `METRO_SCENE_WORD != METRO_SCENE_MAINGAME` ou quando o `ScorePlayer` está pausado (`sp_state == 2`). Durante a música ativa (`sp_state == 1`), `○` e `✕` nunca são invertidos. Nos menus, o mapa de glifos acompanha o botão físico correspondente.

- **Pack de texturas e mips (R25):** o host liga `EMOTIONALSENSE_PACK_MIPS` com o pack (R21b). A repintura escreve só o nível 0; com a cadeia de mips a textura amostrada em escala menor mostrava o símbolo original e **nenhum símbolo aparecia** com o pack. Agora uma textura repintada fica só com o nível 0 (`render_vulkan.c`). O log traz `glyph repaint: n=... key=... map=...` nas primeiras repinturas; a rota `buttons_xbox`/`buttons_auto` do `check_scripts` (com `METRO_RENDERER=vulkan`) falha se não houver nenhuma.
- **Popup do modo Arcade:** a tela de escolha de modo (`✕ EXIT` / `○ OK`) usa a chave `0x4ad7e1154543ade9` (`256×128`, mesma disposição da `0xa758...`), que não tinha regra; agora tem (11 regras em 5 texturas).

## Atlas mapeados no CE-KR (11 regras em 5 texturas)
Mapeados via `EMOTIONALSENSE_TEX_DUMP` (título, seleção de modo/música, pausa e resultado, fora do repositório):
- `0x951db0d06ebe3de0` (`128×64`): rodapé da seleção de música (`□`, `✕`, `○` e pílula `SELECT`).
- `0x6bab35fd12e03e20` (`64×32`): ícone `△` (`EFFECTOR`).
- `0xa758bce6f1106c22` (`256×128`): seleção de modo / popups (`✕` cancelar, `○` confirmar).
- `0x4ad7e1154543ade9` (`256×128`): escolha de modo do Arcade (`✕` sair, `○` OK).
- `0xb68b249335656c16` (`128×16`): barra de velocidade (`L` e `R`).
