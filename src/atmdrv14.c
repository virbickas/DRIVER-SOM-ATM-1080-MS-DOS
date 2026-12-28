/* ATMDRV.EXE v1.4 - Driver de som AC97 RETROTrecos para MS-DOS
   Hardware: Geode GX1 + CS5530A (ATM-1018), codec LM4548.

   v1.3 (2026-12-26): TSR em MODO PROTEGIDO (DJGPP/DPMI), compativel
   com V86 (JEMM/EMM386/QEMM). A v1.2 (ATMDRV.COM, modo real) recusava
   instalar sob V86 porque acessava o MMIO 40011000h via FS unreal-mode.
   Aqui quem mapeia o F3BAR e o DPMI host (HDPMI residente), a mesma
   receita da biblioteca atmac97.c provada no hardware em 2026-12-23.

   Como fica residente: vetor REAL-MODE da INT 2Fh aponta p/ um stub
   de 15 bytes em memoria convencional; se AX='RT' o stub salta p/ um
   callback DPMI (iret) que entra no nosso dispatch em modo protegido;
   senao encadeia pro handler antigo. (Vetor PM nao serve: o HDPMI
   virtualiza vetores PM por cliente.) Termina com INT 21h AH=31h.

   Uso: subir QPIEMU + HDPMI residente ANTES, depois ATMDRV.
   API identica a v1.2: INT 2Fh AX=5254h ('RT'), BL=funcao:
     0 check   -> AL=FFh BX=0103h CX='RT' DX='AC'
     1 init    -> AL=0 ok
     2 play    -> ESI=fisico do buffer, CX=bytes, DX bit0=loop
     3 stop
     4 volume  -> BH=0..31
     5 rate    -> CX=Hz (8000..48000)
     6 status  -> AL=BM0 status, AH=tocando, BX=taxa, CX=volume
     7 remove  -> restaura vetor INT 2Fh e para o som (memoria
                  residente so e liberada no reboot)
     8 codec   -> BH=reg, CX=valor (FFFFh = ler, retorna CX)
     9 posicao -> CX/DX = BM0_PNTR bruto
    10 oneshot -> ESI=fisico CX=bytes; toca 1x e para (EOT, sem loop)
    11 posoff  -> CX/DX = offset no ultimo play; AL=0 valido, 3 invalido
   Chamavel de modo protegido via __dpmi_int(0x2F) e de modo
   real/V86 direto: os dois caem no vetor real-mode.

   Licenca MIT. RETROTrecos software!
   Programador chefe Mordomo e Lord Virbickas. */
#include <stdio.h>
#include <string.h>
#include <dpmi.h>
#include <go32.h>
#include <crt0.h>
#include <sys/movedata.h>
#include "atmac97.h"

int _crt0_startup_flags = _CRT0_FLAG_LOCK_MEMORY;

/* ---- estado residente ---- */
static volatile int playing = 0;
static volatile int cur_rate = 48000;
static volatile int cur_volume = 31;
static unsigned short old_rm_seg = 0, old_rm_off = 0;
static unsigned short stub_seg = 0;
static _go32_dpmi_seginfo callback_info;
static _go32_dpmi_registers callback_regs;

struct regs {
    unsigned long eax, ebx, ecx, edx, esi;
};

static void dispatch(struct regs *r)
{
    unsigned fn = r->ebx & 0xFF;
    unsigned bh = (r->ebx >> 8) & 0xFF;
    unsigned cx = r->ecx & 0xFFFF;
    unsigned dx = r->edx & 0xFFFF;
    int al = 0;

    switch (fn) {
    case 0: /* check */
        r->eax = (r->eax & 0xFFFF0000UL) | 0x00FF;
        r->ebx = 0x0104;
        r->ecx = 0x5254;
        r->edx = 0x4143;
        return;
    case 1: /* init */
        al = atm_init();
        break;
    case 2: /* play: ESI=fisico CX=bytes DX bit0=loop */
        al = atm_play(r->esi, cx, dx & 1);
        if (al == 0) playing = 1;
        break;
    case 3: /* stop */
        atm_stop();
        playing = 0;
        break;
    case 4: /* volume BH */
        al = atm_set_volume((int)bh);
        if (al == 0) cur_volume = bh > 31 ? 31 : (int)bh;
        break;
    case 5: /* rate CX */
        al = atm_set_rate(cx);
        if (al == 0) cur_rate = (int)cx;
        break;
    case 6: { /* status */
        int st = atm_status();
        r->eax = (r->eax & 0xFFFF0000UL) |
                 ((unsigned)(playing ? 1 : 0) << 8) |
                 (unsigned)(st < 0 ? 0 : st & 0xFF);
        r->ebx = (unsigned)cur_rate;
        r->ecx = (unsigned)cur_volume;
        return;
    }
    case 7: { /* remove: restaura vetor RM se ainda for nosso stub */
        __dpmi_raddr cur;
        atm_stop();
        playing = 0;
        if (__dpmi_get_real_mode_interrupt_vector(0x2F, &cur) == 0 &&
            cur.segment == stub_seg && cur.offset16 == 0) {
            __dpmi_raddr old;
            old.segment = old_rm_seg;
            old.offset16 = old_rm_off;
            __dpmi_set_real_mode_interrupt_vector(0x2F, &old);
        } else {
            al = 6; /* vetor nao e nosso */
        }
        break;
    }
    case 8: /* codec direto: BH=reg CX=valor/FFFF=ler */
        if (cx == 0xFFFF) {
            unsigned v = 0;
            al = atm_codec_read((int)bh, &v);
            if (al == 0) r->ecx = v;
        } else {
            al = atm_codec_write((int)bh, cx);
        }
        break;
    case 9: { /* posicao bruta BM0_PNTR */
        unsigned long p = atm_position_raw();
        r->ecx = p & 0xFFFF;
        r->edx = (p >> 16) & 0xFFFF;
        break;
    }
    case 10: /* one-shot v1.4 */
        al = atm_play_oneshot(r->esi, cx);
        if (al == 0) playing = 1;
        break;
    case 11: { /* posicao normalizada v1.4 */
        unsigned long off = 0;
        al = atm_position_offset(&off);
        r->ecx = off & 0xFFFF;
        r->edx = (off >> 16) & 0xFFFF;
        break;
    }
    default:
        al = 4; /* funcao desconhecida */
        break;
    }
    r->eax = (r->eax & 0xFFFFFF00UL) | (unsigned)(al & 0xFF);
}

/* Callback DPMI (iret): entrada a partir do stub real-mode. */
static void atmdrv_callback(_go32_dpmi_registers *dp)
{
    struct regs r;
    r.eax = dp->d.eax;
    r.ebx = dp->d.ebx;
    r.ecx = dp->d.ecx;
    r.edx = dp->d.edx;
    r.esi = dp->d.esi;
    dispatch(&r);
    dp->d.eax = r.eax;
    dp->d.ebx = r.ebx;
    dp->d.ecx = r.ecx;
    dp->d.edx = r.edx;
    dp->d.esi = r.esi;
}

/* ---- instalador (transiente) ---- */

/* Chamada via INT 2Fh real-mode simulada (mesmo caminho dos clientes). */
static int call_rt(unsigned bx, unsigned cx, unsigned dx,
                   unsigned long esi, unsigned *out_bx,
                   unsigned *out_cx, unsigned *out_dx)
{
    __dpmi_regs r;
    memset(&r, 0, sizeof(r));
    r.x.ax = 0x5254;
    r.x.bx = bx;
    r.x.cx = cx;
    r.x.dx = dx;
    r.d.esi = esi;
    if (__dpmi_int(0x2F, &r) != 0)
        return -1;
    if (out_bx) *out_bx = r.x.bx;
    if (out_cx) *out_cx = r.x.cx;
    if (out_dx) *out_dx = r.x.dx;
    return r.x.ax & 0xFF;
}

static int already_resident(unsigned *ver)
{
    unsigned bx = 0, cx = 0, dx = 0;
    int al = call_rt(0, 0, 0, 0, &bx, &cx, &dx);
    if (ver) *ver = bx;
    return al == 0xFF && cx == 0x5254 && dx == 0x4143;
}

static void lock_image(void)
{
    unsigned long base = 0;
    __dpmi_meminfo info;
    __dpmi_get_segment_base_address(_my_ds(), &base);
    info.handle = 0;
    info.address = base;
    info.size = __dpmi_get_segment_limit(_my_ds()) + 1;
    if (info.size > 0x400000UL) info.size = 0x400000UL;
    __dpmi_lock_linear_region(&info);
}

/* Marca bloco convencional como dono de si mesmo no MCB, p/ o DOS
   nao libera-lo quando o instalador termina residente. */
static void protect_dos_block(unsigned seg)
{
    if (seg)
        dosmemput(&seg, 2, ((unsigned long)(seg - 1) << 4) + 1);
}

int main(int argc, char **argv)
{
    unsigned ver = 0;
    int i, remove = 0;

    printf("ATMDRV 1.4 - Driver AC97 RETROTrecos (ATM-1018/CS5530A)\n");
    printf("TSR modo protegido (V86/JEMM ok). Precisa de HDPMI residente.\n");

    for (i = 1; i < argc; i++) {
        if (argv[i][0] == '/' || argv[i][0] == '-') {
            char c = argv[i][1];
            if (c == 'U' || c == 'u') remove = 1;
            else if (c == '?') {
                printf("Uso: ATMDRV [/U]  - instala/remove o driver AC97\n");
                return 0;
            }
        }
    }

    if (already_resident(&ver)) {
        if (remove) {
            int al = call_rt(7, 0, 0, 0, 0, 0, 0);
            if (al == 0)
                printf("Driver removido (vetor restaurado, som parado;\n"
                       "memoria residente libera no reboot).\n");
            else
                printf("Nao removeu: vetor INT 2Fh nao e nosso (AL=%d).\n", al);
            return al ? 1 : 0;
        }
        printf("Driver ja instalado (versao %u.%u).\n", ver >> 8, ver & 0xFF);
        return 0;
    }
    if (remove) {
        printf("Driver nao estava instalado.\n");
        return 0;
    }

    /* hardware primeiro: se nao achar, nada fica residente */
    {
        int r = atm_init();
        if (r == ATM_ERR_NOTFOUND) {
            printf("Audio 1078:0103 NAO encontrado. Nada instalado.\n");
            return 1;
        }
        if (r != ATM_OK) {
            printf("ERRO DPMI ao mapear F3BAR (codigo %d). Nada instalado.\n", r);
            return 1;
        }
    }
    protect_dos_block((unsigned)atm_prd_segment());

    /* callback DPMI iret -> dispatch */
    memset(&callback_info, 0, sizeof(callback_info));
    memset(&callback_regs, 0, sizeof(callback_regs));
    callback_info.pm_offset = (unsigned long)atmdrv_callback;
    callback_info.pm_selector = _my_cs();
    if (_go32_dpmi_allocate_real_mode_callback_iret(&callback_info,
                                                   &callback_regs) != 0) {
        printf("ERRO DPMI ao alocar callback real-mode.\n");
        return 1;
    }

    /* stub real-mode em memoria convencional:
       cmp ax,5254h / je +5 / jmp far old / jmp far callback
       (je salta por cima do jmp old, caindo no jmp callback) */
    {
        __dpmi_raddr old;
        int stub_sel;
        unsigned char stub[15];
        if (__dpmi_get_real_mode_interrupt_vector(0x2F, &old) != 0) {
            printf("ERRO DPMI ao ler vetor INT 2Fh.\n");
            return 1;
        }
        old_rm_seg = old.segment;
        old_rm_off = old.offset16;
        stub_seg = (unsigned short)__dpmi_allocate_dos_memory(2, &stub_sel);
        if (!stub_seg) {
            printf("ERRO: sem memoria convencional p/ stub.\n");
            return 1;
        }
        stub[0] = 0x3D; stub[1] = 0x54; stub[2] = 0x52; /* cmp ax,5254h */
        stub[3] = 0x74; stub[4] = 0x05;                 /* je +5 */
        stub[5] = 0xEA;                                 /* jmp far old */
        stub[6] = old_rm_off & 0xFF; stub[7] = old_rm_off >> 8;
        stub[8] = old_rm_seg & 0xFF; stub[9] = old_rm_seg >> 8;
        stub[10] = 0xEA;                                /* jmp far callback */
        stub[11] = callback_info.rm_offset & 0xFF;
        stub[12] = (callback_info.rm_offset >> 8) & 0xFF;
        stub[13] = callback_info.rm_segment & 0xFF;
        stub[14] = (callback_info.rm_segment >> 8) & 0xFF;
        dosmemput(stub, sizeof(stub), (unsigned long)stub_seg << 4);
        protect_dos_block(stub_seg);
        {
            __dpmi_raddr mine;
            mine.segment = stub_seg;
            mine.offset16 = 0;
            if (__dpmi_set_real_mode_interrupt_vector(0x2F, &mine) != 0) {
                printf("ERRO DPMI ao instalar vetor INT 2Fh.\n");
                return 1;
            }
        }
    }
    lock_image();

    printf("Driver instalado. API: INT 2Fh AX=5254h. ATMDRV /U remove.\n");
    fflush(stdout);

    /* Fica residente: INT 21h AH=31h simulada. O HDPMI mantem o
       cliente PM (imagem, LDT, callback, mapeamento) vivo. */
    {
        __dpmi_regs r;
        memset(&r, 0, sizeof(r));
        r.x.ax = 0x3100;
        r.x.dx = 0;
        __dpmi_int(0x21, &r);
    }
    /* Se voltou, o host nao aceitou TSR: desfaz e sai limpo. */
    {
        __dpmi_raddr old;
        old.segment = old_rm_seg;
        old.offset16 = old_rm_off;
        __dpmi_set_real_mode_interrupt_vector(0x2F, &old);
        atm_shutdown();
        printf("ERRO: DPMI host nao aceitou TSR (INT21 3100 retornou).\n");
    }
    return 1;
}
