# Link Disc dentro do Clazziquai Edition (estudo, Rodada 40)

Medido com `scripts/study/s6_link.py` (leitor de contêineres), `s7_swap.py` e `s8_csv.py` (protótipos que escrevem **fora do repo**, a partir dos
arquivos do próprio jogador). Nada derivado do jogo é guardado aqui.

## Formato dos contêineres `.tpa`/`.tpk` (leitor do EBOOT em `0x000E0734`)
- Cabeçalho de 12 bytes: `u16 0xC0DA` (`.tpa`) ou `0xC0DE` (`.tpk`), `u16 4`, byte `[4]` = registros LZO1X, byte `[5]` = AES-128-ECB, `u16 [6]` = nº de entradas, `u32 [8]` = tamanho do corpo.
- `.tpa`: tabela de `count` x 16 B (`hash, size, offset, 0`), cifrada quando `[5]==1`, seguida dos dados.
- `.tpk`: registros intercalados `[hash, size, offset acumulado, 0]` + dados (corpo todo cifrado quando `[5]==1`; só blocos de 16 B inteiros, o resto fica em claro).
- `hash` = djb2 (`h*33 + c`, `h0 = 5381`) do caminho em minúsculas (casa com as strings do EBOOT). A chave AES (16 B) está na `.rodata` do EBOOT (`0x12D3CC`, lida em `0x000E0804..0x000E0820`); o script a lê do EBOOT do jogador, nunca a grava.
- Cada `.pt` (chart) tem `PTFF` + cabeçalho e corpo opaco (outra camada); o layout das listas e dos pacotes de música é o mesmo no CE e no BS.

## Resultado em uma linha
O Link Disc é a pasta `linkdata/` do **disco do BS** (copiada para o Memory Stick como `ULKS46189LINK`); para as músicas do CE ela traz 97 charts novos (x2 arquivos `_e`), a lista de músicas com os níveis novos (`DATA06`) e a UI. Ver `DEVOLUTIVA.md` (Rodada 40).
