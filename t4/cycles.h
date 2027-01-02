/*
 * cycles.h : temps simule du T800, pour t4.
 *
 * Copyright (c) 2026 Damien Carlier. Licence MIT (fichier LICENSE a la racine
 * de TransEmu).
 * Ajoute a t4 de Julian Highfield (1993-1996, licence BSD a 4 clauses, fichier
 * COPYRIGHT), dans la version maintenue par Andras Pahi (github.com/pahihu/t4).
 *
 * Mode active par la variable d'environnement T4MHZ (ex. T4MHZ=25).
 *   - chaque instruction ajoute ses cycles, d'apres les tableaux 4.8 a 4.27
 *     de l'IMS T800 engineering data (Transputer Databook, 2e ed., 1989,
 *     p. 203-208), temps donnes pour du code et des donnees en memoire interne ;
 *   - chaque acces a la memoire externe ajoute (T4MEMCYC - 1) cycles
 *     (T4MEMCYC = cycles d'un acces externe, defaut 4 : DRAM de la TIP-VPU,
 *     4 cycles = 133 ns a 30 MHz, manuel Parsytec TIP-VPU p. 3 ; le minimum
 *     du T800 est 3 cycles = 6 Tstates de Tm, Databook p. 219 ; MTM-2 : a
 *     mesurer, ses cavaliers 7-8 reglent le temps d'acces) ; le code en memoire externe coute
 *     (T4MEMCYC - 1) / 4 cycle par octet (le T800 lit un mot de 4 octets) ;
 *   - les timers avancent sur ce temps simule (1 us en haute priorite,
 *     64 us en basse priorite) ;
 *   - processeur inactif : le temps suit l'horloge du PC (le serveur hote
 *     repond en temps reel), sans depasser le prochain reveil d'un timer.
 * Non modelise : recouvrement FPU/processeur (les temps FPU s'additionnent),
 * duree des transferts sur les liens, refresh DRAM.
 */
#ifndef CYCLES_H
#define CYCLES_H
#include <stdint.h>

extern int      SimMHz;         /* 0 = mode d'origine (horloge du PC) */
extern int      SimExtPen;      /* cycles ajoutes par acces externe */
extern uint64_t SimCyc4;        /* cycles simules, en quarts de cycle */
extern uint64_t SimIdleUs;      /* microsecondes sautees au repos */
extern uint64_t SimInstr;       /* instructions executees */

extern double   SimLinkUsPerByte[4]; /* 0 = lien instantane */
extern double   SimC004UsPerByte;    /* lien qui traverse un C004 */
extern uint64_t SimLinkWaitUs;  /* prochaine fin de transfert attendue, 0 = aucune */

uint64_t sim_now_us (void);

/* Synchronisation des horloges simulees des noeuds d'un reseau (retard borne).
   Chaque noeud publie son temps dans la zone partagee des liens ; aucun noeud
   ne prend plus de SimSyncUs (T4SYNC, defaut 200 us, 0 = pas de synchro)
   d'avance sur le plus en retard. */
extern uint64_t SimSyncUs;
void     sim_sync_init (void* zone, int moi, int maxnode);
int      sim_sync_on (void);
uint64_t sim_sync_min (int* tous_au_repos);   /* temps du plus en retard des autres */
uint64_t sim_sync_occupes (void);           /* temps du plus en retard des noeuds occupes */
void     sim_sync_publie (uint64_t t, int repos, uint64_t reveil);
void     sim_sync_attend (uint64_t t);        /* bloque tant que t > min + SimSyncUs */
void     cycles_init (void);
/* T4SIMGO=fichier : temps simule seulement une fois ce fichier cree (avant :
   horloge du PC). Appele par update_time ; 1 au moment de la bascule. */
int      sim_go_check (void);
extern const char* SimGoFile;   /* T4SIMGO tant que la bascule n'a pas eu lieu */
unsigned cycles_instr (unsigned icode, uint32_t oreg, uint32_t a, uint32_t b,
                       int dbl, uint32_t now);
void     cycles_report (void);
void     cycles_profile (uint64_t mem4);

#define SIM_EXT(n)   do { if (SimMHz) SimCyc4 += 4 * (uint64_t) SimExtPen * (n); } while (0)

#endif
