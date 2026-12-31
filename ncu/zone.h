/* zone.h : etat des NCU emules, partage entre ncu (qui l'ecrit) et les t4.
 * Licence MIT (voir LICENSE). */
#ifndef NCU_ZONE_H
#define NCU_ZONE_H
#include <stdint.h>

#define NCU_MAGIE   0x4E435531u
#define NCU_NOEUDS  128
#define NCU_OCTETS  4096        /* place reservee, apres la zone des horloges */

typedef struct {
	volatile uint32_t magie;                    /* ecrit en dernier : la zone est prete */
	volatile int16_t  dest[NCU_NOEUDS][4];      /* sortie (noeud, lien) -> 4*noeud+lien, -1 = rien */
	volatile uint8_t  c004[NCU_NOEUDS][4];      /* 1 : la liaison traverse un C004 */
	volatile uint8_t  ligne[NCU_NOEUDS][4];     /* 1 : le noeud tient le fil de reset de ce lien */
	volatile uint32_t demande[NCU_NOEUDS];      /* nombre de resets demandes a ce noeud */
	volatile uint32_t fait[NCU_NOEUDS];         /* ... et pris en compte par lui */
	volatile uint8_t  tenu[NCU_NOEUDS];         /* 1 : son reset est encore tenu */
	volatile int8_t   sys[NCU_NOEUDS];          /* lien dont le cable porte le reset du port de
	                                               sous-systeme INMOS (B004), -1 = pas de port */
} ncu_zone;

typedef char ncu_zone_tient[sizeof(ncu_zone) <= NCU_OCTETS ? 1 : -1];
#endif
