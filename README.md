# ATMDRV — Driver de som AC97 para MS-DOS (ATM-1018)

Driver de som nativo para o **ATM-1018** (Geode GX1 + CS5530A, codec
AC97 LM4548) rodando **MS-DOS puro**. Versão atual: **1.4**.

Este repositório contém **somente o driver** (ATMDRV), em licença
**MIT**. Nenhum emulador, nenhum jogo, nenhuma ROM.

> Nota sobre o nome do repositório: ele foi criado como
> `DRIVER-SOM-ATM-1080-MS-DOS`; a máquina alvo é o **ATM-1018**.

## O que ele faz

O ATM-1018 não tem Sound Blaster nem IRQ de áudio atribuída pela BIOS.
O som nativo dele é o AC97 do CS5530A. Este driver inicializa esse
codec em MS-DOS puro e fica residente (TSR em modo protegido),
oferecendo uma API simples por `INT 2Fh` para qualquer programa tocar
PCM estéreo de 16 bits.

Provado no hardware real em 2026-12-23 (som nativo) e com a API
residente em uso desde então.

## Requisitos

- ATM-1018 (Geode GX1 + CS5530A, áudio PCI `1078:0103`)
- MS-DOS (testado no MS-DOS 7.10)
- **HDPMI residente antes do driver** (o driver é um TSR em modo
  protegido, DJGPP/DPMI). Sob V86 (JEMM/EMM386/QEMM) também funciona,
  desde que o HDPMI esteja residente — é assim que ele roda hoje,
  com JEMM + QPIEMU + HDPMI.

## Como usar (passo a passo)

1. Copie `ATMDRV.EXE` para a máquina (ex.: `C:\ATMDRV\` ou onde
   preferir; ele não depende da pasta). Apague qualquer `ATMDRV.COM`
   antigo da mesma pasta — o DOS prefere `.COM` sobre `.EXE` e você
   acabaria rodando a versão velha sem perceber.
2. Boot limpo.
3. Suba o HDPMI residente (e, se usar, JEMM/QPIEMU antes dele).
4. Rode:

   ```
   ATMDRV
   ```

   Na tela deve aparecer `ATMDRV 1.4` e, no fim,
   `Driver instalado. API: INT 2Fh AX=5254h. ATMDRV /U remove.`
5. Para remover: `ATMDRV /U` (restaura o vetor da INT 2Fh e para o
   som; a memória residente só é liberada no reboot).
6. `ATMDRV /?` mostra o uso.

Se o áudio `1078:0103` não for encontrado, nada fica residente e ele
avisa na tela.

## API (INT 2Fh, AX=5254h — "RT")

Chamável de modo protegido (via `__dpmi_int(0x2F)`) e de modo
real/V86 direto: os dois caem no vetor real-mode. `BL` = função:

| BL | Função | Entrada | Saída |
|----|--------|---------|-------|
| 0 | check | — | `AL=FFh`, `BX=0104h` (versão 1.4), `CX='RT'`, `DX='AC'` |
| 1 | init | — | `AL=0` ok |
| 2 | play | `ESI`=endereço físico do buffer, `CX`=bytes, `DX` bit0=loop | `AL=0` ok |
| 3 | stop | — | — |
| 4 | volume | `BH`=0..31 | `AL=0` ok |
| 5 | rate | `CX`=Hz (8000..48000) | `AL=0` ok |
| 6 | status | — | `AL`=status BM0, `AH`=tocando, `BX`=taxa, `CX`=volume |
| 7 | remove | — | restaura vetor INT 2Fh e para o som |
| 8 | codec | `BH`=registrador, `CX`=valor (`FFFFh`=ler) | leitura retorna em `CX` |
| 9 | posição bruta | — | `CX/DX` = `BM0_PNTR` bruto |
| 10 | one-shot (v1.4) | `ESI`=físico, `CX`=bytes | toca 1x e para sozinho (EOT, sem loop) |
| 11 | posição normalizada (v1.4) | — | `CX/DX` = offset no último play; `AL=0` válido, `3` inválido |

Formato do áudio: **PCM estéreo 16-bit**, tamanho em bytes, buffer em
endereço físico (memória convencional serve; a biblioteca em
`src/atmac97.h` tem `atm_alloc_buffer()` para alocar).

Códigos de erro: `0`=ok, `1`=áudio não encontrado, `2`=erro DPMI,
`3`=parâmetro inválido, `4`=função desconhecida, `5`=timeout,
`6`=vetor INT 2Fh não é nosso (na remoção).

### Loop vs. one-shot

- **Loop (`BL=2`, `DX` bit0=1)** é o padrão histórico: o buffer repete
  para sempre até alguém mandar parar (`BL=3`). Programas nativos
  antigos usam esse modo e continuam funcionando sem saber que o
  modo novo existe.
- **One-shot (`BL=10`, novo na v1.4)**: toca o buffer uma única vez e
  para sozinho no fim (PRD termina em EOT, sem entrada de salto de
  loop). Ninguém precisa mandar parar no meio — útil para quem chama
  de contexto onde não pode dar ordens (ex.: dentro de interrupção).

## Como compilar

Requer DJGPP (GCC para MS-DOS). Com o toolchain no PATH:

```sh
sh src/build.sh
```

Isso gera `ATMDRV.EXE` a partir de `src/atmdrv14.c` + `src/atmac97.c`
(`-march=i586`, sem SSE/MMX). O binário pronto é distribuído como
asset de Release neste repositório.

## Estrutura

```
README.md          este arquivo
LICENSE            MIT
src/atmdrv14.c     TSR residente + API INT 2Fh (v1.4)
src/atmac97.c      núcleo AC97/CS5530A (codec, DMA, PRD)
src/atmac97.h      cabeçalho da biblioteca
src/build.sh       script de compilação (DJGPP)
```

A biblioteca `atmac97` também pode ser usada sozinha, sem o TSR:
mapeia o F3BAR via DPMI e toca de buffer em memória convencional.

## Histórico resumido

- **v1.0–v1.2** (2026-12-23): driver em modo real (`ATMDRV.COM`),
  provado no hardware; recusava instalar sob V86.
- **v1.3** (2026-12-26): TSR em modo protegido (DJGPP/DPMI),
  compatível com V86 (JEMM/EMM386/QEMM); vetor real-mode da INT 2Fh
  com stub de 15 bytes + callback DPMI; posição bruta `BM0_PNTR`
  (`BL=9`).
- **v1.4** (2026-12-27): modo one-shot explícito (`BL=10`, toca uma
  vez e para) e posição normalizada (`BL=11`). Loop continua sendo
  o padrão — nada quebra para programas antigos.

## Créditos e licença

RETROTrecos software. Programador chefe: Mordomo e Lord Virbickas.
Desenvolvido com ajuda de IA (Muse), declarada abertamente.

Licença **MIT** — ver `LICENSE`. Use, copie, modifique e distribua
mantendo o aviso de copyright.
