/* atmac97.c - Driver AC97 RETROTrecos p/ DJGPP (modo protegido)
   Protocolo provado no hardware (ATMAC97 v8, 2026-12-23):
   codec_send espera +0Ch bit16=0 antes de cada fase.
   Licenca MIT. RETROTrecos software!
   Programador chefe Mordomo e Lord Virbickas. */
#include <dpmi.h>
#include <go32.h>
#include <pc.h>
#include <string.h>
#include <sys/farptr.h>
#include <sys/nearptr.h>
#include "atmac97.h"

#define F3BAR 0x40011000UL

static int sel = -1;                 /* seletor LDT p/ F3BAR */
static unsigned long mapped = 0;     /* endereco linear mapeado */
static int inited = 0;
static int audio_dev = -1;
static int cur_volume = 31;
static unsigned cur_rate = 48000;
static unsigned long prd_phys = 0;
static unsigned short prd_seg = 0;
static int prd_sel = -1;
static unsigned long last_phys = 0; static unsigned last_len = 0;

static unsigned long reg_read(unsigned off)
{ return _farpeekl(sel, off); }
static void reg_write(unsigned off, unsigned long v)
{ _farpokel(sel, off, v); }
static unsigned char reg_readb(unsigned off)
{ return _farpeekb(sel, off); }
static void reg_writeb(unsigned off, unsigned char v)
{ _farpokeb(sel, off, v); }

static unsigned long pci_read(int dev, int func, int reg)
{
    outportl(0xCF8, 0x80000000UL | (dev << 11) | (func << 8) | (reg & 0xFC));
    return inportl(0xCFC);
}
static void pci_write(int dev, int func, int reg, unsigned long v)
{
    outportl(0xCF8, 0x80000000UL | (dev << 11) | (func << 8) | (reg & 0xFC));
    outportl(0xCFC, v);
}

static void delay_io(int n) { while (n--) inportb(0x80); }

static void codec_send(unsigned long cmd)
{
    int i;
    for (i = 0; i < 30000; i++)
        if (!(reg_read(0x0C) & 0x10000UL)) break;
    reg_write(0x0C, cmd & 0xFF00FFFFUL);
}

static void codec_write(int reg, unsigned val)
{
    int i;
    codec_send(((unsigned long)reg << 24) | val);
    for (i = 0; i < 30000; i++)
        if (reg_read(0x08) & 0x30000UL) break;
}

static const struct { unsigned char reg; unsigned short val; } mixer[] = {
    {0x00,0x0000},{0x26,0x0000},{0x2A,0x0001},{0x02,0x0000},
    {0x04,0x0000},{0x18,0x0000},{0x06,0x0000},{0x0A,0x0000},
    {0x14,0x8000},{0x16,0x8000},{0x2C,48000},{0x32,48000}
};

static void stop_both(void)
{
    int i;
    reg_writeb(0x20, 0);
    reg_writeb(0x28, 0);
    reg_writeb(0x21, 0x04);
    reg_writeb(0x29, 0x04);
    for (i = 0; i < 30000; i++)
        if (!(reg_readb(0x21) & 1)) break;
    delay_io(1000);
}

static void apply_volume(void)
{
    unsigned v = cur_volume ? ((31 - cur_volume) << 8) | (31 - cur_volume) : 0x8000;
    codec_write(0x02, v);
    codec_write(0x18, v);
    codec_write(0x04, v);
}

static void apply_rate(void)
{
    codec_write(0x2C, cur_rate);
    codec_write(0x32, cur_rate);
}

/* v1.1: reinit completo codec+BM (chamado a cada play).
   Para DMA e muta ANTES de reconfigurar: sem chiado. */
static void hw_reinit(void)
{
    int i;
    pci_write(audio_dev, 3, 0x10, F3BAR);
    pci_write(audio_dev, 3, 0x04, pci_read(audio_dev, 3, 0x04) | 6);
    outportw(0xAC1C, 0xFC53); delay_io(1000);
    outportw(0xAC1C, 0x0108); delay_io(1000);
    outportw(0xAC1E, 0x0003); delay_io(1000);
    outportl(0xCF8, 0x800000D0UL | (audio_dev << 11));
    outportw(0xCFC, 0xA00A);
    outportb(0x80, 0xE0); outportb(0x80, 0xFC); outportb(0x80, 0xE0);
    reg_write(0x0C, 0);
    delay_io(2000);
    stop_both();
    codec_write(0x02, 0x8000);
    codec_write(0x04, 0x8000);
    codec_write(0x18, 0x8000);
    for (i = 0; i < (int)(sizeof(mixer)/sizeof(mixer[0])); i++) {
        codec_write(mixer[i].reg, mixer[i].val);
        delay_io(20000);
    }
    stop_both();
    apply_volume();
    apply_rate();
}

int atm_init(void)
{
    int dev;
    __dpmi_meminfo info;

    if (inited) return ATM_OK;
    for (dev = 0; dev < 32; dev++)
        if (pci_read(dev, 3, 0) == 0x01031078UL) break;
    if (dev == 32) return ATM_ERR_NOTFOUND;

    audio_dev = dev;
    pci_write(dev, 3, 0x10, F3BAR);
    pci_write(dev, 3, 0x04, pci_read(dev, 3, 0x04) | 6);

    /* mapeia F3BAR no espaco linear via DPMI */
    info.address = F3BAR;
    info.size = 0x1000;
    if (__dpmi_physical_address_mapping(&info) != 0)
        return ATM_ERR_DPMI;
    mapped = info.address;
    sel = __dpmi_allocate_ldt_descriptors(1);
    if (sel < 0) return ATM_ERR_DPMI;
    __dpmi_set_segment_base_address(sel, mapped);
    __dpmi_set_segment_limit(sel, 0xFFF);

    /* PRD em memoria convencional */
    {
        int seg = __dpmi_allocate_dos_memory(32, &prd_sel); /* 512 bytes */
        if (seg < 0) return ATM_ERR_DPMI;
        prd_seg = seg;
        prd_phys = (unsigned long)seg << 4;
    }
    inited = 1;
    hw_reinit();
    return ATM_OK;
}

void atm_stop(void)
{
    if (!inited) return;
    stop_both();
}

void atm_shutdown(void)
{
    if (!inited) return;
    atm_stop();
    if (prd_sel >= 0) __dpmi_free_dos_memory(prd_sel);
    if (sel >= 0) __dpmi_free_ldt_descriptor(sel);
    if (mapped) {
        __dpmi_meminfo info;
        info.address = mapped;
        __dpmi_free_physical_address_mapping(&info);
    }
    sel = prd_sel = -1; mapped = 0; inited = 0;
}

int atm_play(unsigned long phys, unsigned len, int loop)
{
    unsigned long prd[80];
    int n = 0;
    unsigned long cur = phys;
    unsigned rest = len;

    if (!inited) { int r = atm_init(); if (r) return r; }
    if (len < 4 || (len & 1)) return ATM_ERR_PARAM;
    hw_reinit();   /* v1.1: codec+BM frescos a cada play */
    while (rest) {
        unsigned chunk = 0x1000 - (cur & 0xFFF);
        if (chunk > rest) chunk = rest;
        if (n >= 38) return ATM_ERR_PARAM;
        prd[n*2] = cur;
        prd[n*2+1] = chunk;  /* v1.2: sem EOP (IRQ pausa canal sem ISR) */
        cur += chunk; rest -= chunk; n++;
    }
    if (loop) {
        prd[n*2] = prd_phys;
        prd[n*2+1] = 0x20000000UL;           /* JMP */
        n++;
    } else {
        prd[(n-1)*2+1] |= 0x80000000UL;      /* EOT */
    }
    last_phys = phys; last_len = len;
    dosmemput(prd, n * 8, prd_phys);
    reg_write(0x24, prd_phys);
    reg_writeb(0x20, 0x01);                  /* START playback */
    return ATM_OK;
}

int atm_set_volume(int vol)
{
    unsigned v;
    if (!inited) { int r = atm_init(); if (r) return r; }
    if (vol < 0) vol = 0;
    if (vol > 31) vol = 31;
    cur_volume = vol;
    (void)v;
    apply_volume();
    return ATM_OK;
}

int atm_set_rate(unsigned hz)
{
    if (!inited) { int r = atm_init(); if (r) return r; }
    if (hz < 8000 || hz > 48000) return ATM_ERR_PARAM;
    cur_rate = hz;
    apply_rate();
    return ATM_OK;
}

int atm_status(void)
{
    if (!inited) return -1;
    return reg_readb(0x21);
}

void *atm_alloc_buffer(unsigned bytes, unsigned long *phys)
{
    int sel2, seg;
    if (!__djgpp_nearptr_enable()) return 0;
    seg = __dpmi_allocate_dos_memory((bytes + 15) / 16, &sel2);
    if (seg < 0) return 0;
    if (phys) *phys = (unsigned long)seg << 4;
    /* guarda seletor no primeiro paragrafo? nao: chamador libera
       via atm_free_buffer(ptr) que recalcula - ver nota no README.
       Simplificacao v1: vazamento de 1 seletor por buffer ate sair. */
    (void)sel2;
    return (void *)(__djgpp_conventional_base + ((unsigned long)seg << 4));
}

void atm_free_buffer(void *ptr)
{
    /* v1: memoria convencional e liberada na saida do programa
       pelo DPMI host. Funcao mantida p/ compatibilidade futura. */
    (void)ptr;
}

/* v1.3: acesso direto ao codec + posicao bruta BM0 (p/ API INT 2Fh) */
int atm_codec_write(int reg, unsigned val)
{
    if (!inited) { int r = atm_init(); if (r) return r; }
    codec_write(reg, val);
    return ATM_OK;
}
int atm_codec_read(int reg, unsigned *val)
{
    int i;
    if (!inited) { int r = atm_init(); if (r) return r; }
    codec_send(((unsigned long)reg << 24) | 0x80000000UL);
    for (i = 0; i < 30000; i++) {
        unsigned long s = reg_read(0x08);
        if ((s >> 24) == (unsigned)reg && (s & 0x10000UL)) {
            if (val) *val = s & 0xFFFF;
            return ATM_OK;
        }
    }
    return ATM_ERR_TIMEOUT;
}
unsigned long atm_position_raw(void)
{
    if (!inited) return 0;
    return reg_read(0x60);   /* BM0_PNTR (mapa CS5535; a confirmar) */
}
int atm_prd_segment(void) { return prd_seg; }

/* v1.4 one-shot: PRD termina em EOT (0x80000000), sem entrada JMP.
   O DMA toca o buffer uma vez e para sozinho; ninguem precisa
   mandar parar no meio (nem de ISR). Loop continua padrao via
   atm_play(...,1) / BL=2 DX bit0=1: programas nativos intactos. */
int atm_play_oneshot(unsigned long phys, unsigned len)
{ return atm_play(phys, len, 0); }
int atm_position_offset(unsigned long *off)
{
    unsigned long p;
    if (!inited || !last_len) return ATM_ERR_PARAM;
    p = atm_position_raw(); /* BM0_PNTR +60h */
    if (p < last_phys || p >= last_phys + last_len) return ATM_ERR_PARAM;
    if (off) *off = p - last_phys;
    return ATM_OK;
}
