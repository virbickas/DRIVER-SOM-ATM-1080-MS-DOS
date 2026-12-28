/* atmac97.h - Driver AC97 RETROTrecos p/ DJGPP (modo protegido)
   Hardware: Geode GX1 + CS5530A (ATM-1018), codec LM4548.
   Nao precisa do TSR ATMDRV: mapeia o F3BAR via DPMI e usa
   buffer em memoria convencional (endereco fisico p/ DMA).
   Licenca MIT. RETROTrecos software! */
#ifndef ATMAC97_H
#define ATMAC97_H

/* Codigos de retorno: 0 = ok */
#define ATM_OK            0
#define ATM_ERR_NOTFOUND  1
#define ATM_ERR_DPMI      2
#define ATM_ERR_PARAM     3
#define ATM_ERR_TIMEOUT   5

int  atm_init(void);                 /* detecta e inicializa codec */
void atm_shutdown(void);             /* para som, libera mapeamento */
int  atm_play(unsigned long phys, unsigned len, int loop);
                                     /* PCM estereo 16-bit, len em bytes;
                                        phys = endereco FISICO do buffer */
void atm_stop(void);
int  atm_set_volume(int vol);        /* 0..31, 31 = maximo */
int  atm_set_rate(unsigned hz);      /* 8000..48000 */
int  atm_status(void);               /* status BM0 (bit0/1), -1 se nao init */

/* Buffer DMA em memoria convencional:
   retorna ponteiro p/ preencher (nearptr) ou NULL;
   *phys recebe o endereco fisico p/ atm_play(). */
void *atm_alloc_buffer(unsigned bytes, unsigned long *phys);
void  atm_free_buffer(void *ptr);

#endif

/* v1.3 */
int atm_codec_write(int reg, unsigned val);
int atm_codec_read(int reg, unsigned *val);
unsigned long atm_position_raw(void);
int atm_prd_segment(void);

/* v1.4: one-shot explicito + posicao normalizada */
int atm_play_oneshot(unsigned long phys, unsigned len); /* toca 1x, EOT, sem JMP */
int atm_position_offset(unsigned long *off); /* 0=valido, off dentro do ultimo play */
