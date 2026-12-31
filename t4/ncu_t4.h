/* ncu_t4.h : liens commutes et reset par lien, cote t4. Licence MIT (../ncu/LICENSE). */
#ifndef NCU_T4_H
#define NCU_T4_H
#include <stdint.h>
extern int NcuOn;
/* Registres de reset : port de sous-systeme (0, 4) et registre Parsytec (0xC0). */
#define NCU_IO(a) (NcuOn && (uint32_t)(a) < 0x100u)
void  ncu_args (char **av);
int   ncu_octets (void);                        /* place a ajouter a la memoire partagee */
void  ncu_init (void *zone, unsigned char *liens, int moi);
unsigned char *ncu_sortie (int lien);           /* tampon ou ecrire, plein si rien au bout */
int   ncu_c004 (int lien);
void  ncu_sonde (void);                         /* reset demande ? alors ne revient pas */
int   ncu_ecrit (uint32_t a, uint32_t v);       /* 1 : c'etait un registre de reset */
#endif
