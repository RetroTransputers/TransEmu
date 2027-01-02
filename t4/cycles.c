/*
 * cycles.c : temps simule du T800, pour t4. Voir cycles.h (licence, sources).
 * Copyright (c) 2026 Damien Carlier. Licence MIT (voir cycles.h).
 */
#include <stdio.h>
#include <stdlib.h>
#include <sched.h>
#include <time.h>
#include <unistd.h>
#include "cycles.h"

extern uint32_t m2dLength;      /* p.c : lignes de move2dinit */

int      SimMHz    = 0;
int      SimExtPen = 3;
uint64_t SimCyc4   = 0;
uint64_t SimIdleUs = 0;
uint64_t SimInstr  = 0;
double   SimLinkUsPerByte[4];
double   SimC004UsPerByte;
uint64_t SimLinkWaitUs = 0;
const char* SimGoFile = NULL;
static int SimMHzGo = 0;         /* T4MHZ, en attendant T4SIMGO */

/* Le reseau demarre a l'horloge du PC (Helios et ses delais y sont surs, meme
   quand la machine est chargee), puis passe au temps simule quand le fichier
   T4SIMGO existe (cree par exemple par la GDS-II emulee, T4SIMGO_TOP). Le
   ClockReg du transputer reste continu : seul son rythme change. */
int sim_go_check (void)
{
        static unsigned n = 0;
        if (!SimGoFile || (++n & 4095))
                return 0;
        if (access (SimGoFile, F_OK) != 0)
                return 0;
        SimGoFile = NULL;
        SimCyc4 = 0;
        SimIdleUs = 0;
        SimInstr = 0;
        SimMHz = SimMHzGo;
        fprintf (stderr, "-I-EMU414: temps simule a partir de maintenant (T4SIMGO).\n");
        return 1;
}

uint64_t sim_now_us (void)
{
        return SimCyc4 / (4 * (uint64_t) SimMHz) + SimIdleUs;
}
uint64_t SimProfCyc[0x200];     /* cycles de base par code : 0-0xF direct, 0x100+ opr */
uint64_t SimProfN[0x200];

/* Bit le plus haut a 1 (0 pour 0 ou 1). */
static unsigned hibit (uint32_t x)
{
        unsigned n = 0;
        while (x >>= 1)
                n++;
        return n;
}

/* Fonctions directes, tableau 4.8 (j, ldlp, pfix, ldnl, ldc, ldnlp, nfix,
   ldl, adc, call, cj, ajw, eqc, stl, stnl, opr). cj est traite a part. */
static const unsigned char direct[16] =
        { 3, 1, 1, 2, 1, 1, 1, 2, 1, 7, 2, 1, 2, 1, 2, 0 };

/* Instructions par opr, tableaux 4.9 a 4.22 : 0 = variable (traitee a part)
   ou inconnue (compte 2). */
static unsigned char oper[0xB0];

static void init_oper (void)
{
        static const unsigned short t[][2] = {
        {0x00,1},{0x01,5},{0x02,1},{0x03,13},{0x04,1},{0x05,1},{0x06,4},
        {0x09,2},{0x0A,2},{0x0C,1},{0x0D,12},{0x0E,23},{0x0F,23},
        {0x10,1},{0x12,3},{0x13,2},{0x15,11},{0x16,2},{0x17,1},{0x18,1},
        {0x1A,35},{0x1B,2},{0x1C,1},{0x1D,2},{0x1E,1},{0x1F,37},
        {0x20,5},{0x21,10},{0x22,2},{0x29,2},{0x2A,2},{0x2C,39},{0x2E,23},{0x2F,8},
        {0x30,4},{0x31,33},{0x32,1},{0x33,1},{0x34,2},{0x37,3},{0x38,2},{0x39,10},
        {0x3A,4},{0x3B,4},{0x3C,2},{0x3D,4},{0x3E,4},{0x3F,5},
        {0x42,1},{0x43,2},{0x44,11},{0x45,4},{0x46,1},{0x47,8},{0x48,6},{0x49,3},
        {0x4B,1},{0x4C,3},{0x4D,3},{0x4E,4},{0x4F,3},
        {0x50,1},{0x51,30},{0x52,1},{0x53,38},{0x54,1},{0x55,2},{0x56,5},{0x57,1},
        {0x58,1},{0x59,2},{0x5A,1},{0x5B,8},
        {0x72,35},{0x73,3},{0x74,35},{0x75,11},{0x77,36},
        {0x81,3},{0x82,6},{0x83,1},{0x84,3},{0x86,4},{0x87,6},{0x88,2},{0x89,6},
        {0x8A,3},{0x8E,2},{0x8F,36},
        {0x90,32},{0x91,2},{0x92,3},{0x93,2},{0x94,4},{0x95,3},{0x96,8},{0x98,8},
        {0x9A,8},{0x9C,2},{0x9D,7},{0x9E,4},{0x9F,2},
        {0xA0,2},{0xA1,5},{0xA3,1},{0xA4,1},{0xA6,9},{0xA8,21},{0xAA,8},{0xAC,13} };
        unsigned i;
        for (i = 0; i < sizeof t / sizeof t[0]; i++)
                oper[t[i][0]] = (unsigned char) t[i][1];
}

/* fpentry : operation choisie par AReg (tableaux 4.22 a 4.27, temps typiques). */
static unsigned fpu (uint32_t a)
{
        switch (a) {
        case 0x01: return 27;           /* fpusqrtfirst */
        case 0x02: return 42;           /* fpusqrtstep */
        case 0x03: return 8;            /* fpusqrtlast */
        case 0x04: case 0x05: case 0x06: case 0x22: return 1;  /* arrondis */
        case 0x07: return 3;            /* fpur32tor64 */
        case 0x08: return 6;            /* fpur64tor32 */
        case 0x09: case 0x0A: return 6; /* fpuexpdec32, fpuexpinc32 */
        case 0x0B: return 2;            /* fpuabs */
        case 0x0D: return 2;            /* fpunoround */
        case 0x0E: case 0x0F: return 3; /* fpuchki32/64 */
        case 0x23: case 0x9C: return 1; /* fpuseterr, fpuclrerr */
        default:   return 6;            /* fpumulby2, fpudivby2... : a confirmer */
        }
}

/* Variable propre a ce noeud (NOM_<numero -sn>, par exemple T4MHZ_6), sinon NOM :
   des noeuds de vitesses differentes dans un meme reseau (GDS-II a 30 MHz...). */
static const char *getenv_noeud (const char *nom)
{
        extern int nodeid;      /* main.c : -sn */
        char n[40];
        const char *e;
        if (nodeid >= 0) {
                sprintf (n, "%s_%d", nom, nodeid);
                if ((e = getenv (n)) != NULL)
                        return e;
        }
        return getenv (nom);
}

void cycles_init (void)
{
        const char *e = getenv_noeud ("T4MHZ");
        init_oper ();
        if (e)
                SimMHz = atoi (e);
        e = getenv_noeud ("T4MEMCYC");
        if (e && atoi (e) >= 1)
                SimExtPen = atoi (e) - 1;
        e = getenv_noeud ("T4LIEN");    /* Mo/s de chaque lien */
        if (e && atof (e) > 0)
                SimLinkUsPerByte[0] = SimLinkUsPerByte[1] = SimLinkUsPerByte[2] =
                        SimLinkUsPerByte[3] = 1.0 / atof (e);
        /* Mo/s du lien L, prioritaire : T4LIENL pour tous les noeuds (T4LIEN0 : le lien
           de l'hote), T4LIENL_N pour le noeud N seulement (un lien direct a travers un
           C004, par exemple : le regler aux deux bouts). */
        {
                int l;
                for (l = 0; l < 4; l++) {
                        char n[16];
                        sprintf (n, "T4LIEN%d", l);
                        e = getenv_noeud (n);
                        if (e && atof (e) > 0)
                                SimLinkUsPerByte[l] = 1.0 / atof (e);
                }
        }
        /* Mo/s a travers un C004 (liens commutes par les NCU emules). Le C004 retarde l'octet et
           son acquittement de 1,6 a 2 bits chacun (INMOS TN19) : si l'emetteur attend tout ce
           retard, 1,7 Mo/s deviennent 1,27 a 1,34. Valeur a confirmer par une mesure : l'acquittement
           anticipe du T800 peut en cacher une partie. */
        e = getenv ("T4C004");
        SimC004UsPerByte = 1.0 / (e && atof (e) > 0 ? atof (e) : 1.3);
        if (SimC004UsPerByte < SimLinkUsPerByte[1])
                SimC004UsPerByte = SimLinkUsPerByte[1];
        if (SimMHz && getenv ("T4SIMGO") && *getenv ("T4SIMGO"))
        {
                SimGoFile = getenv ("T4SIMGO");
                SimMHzGo = SimMHz;
                SimMHz = 0;
                fprintf (stderr, "-I-EMU414: horloge du PC jusqu'a %s.\n", SimGoFile);
        }
        if (SimMHz || SimMHzGo)
                fprintf (stderr, "-I-EMU414: temps simule %d MHz, acces externe %d cycles, "
                         "liens %.3f/%.3f/%.3f/%.3f us par octet (0 = instantane).\n",
                         SimMHz ? SimMHz : SimMHzGo, SimExtPen + 1, SimLinkUsPerByte[0], SimLinkUsPerByte[1],
                         SimLinkUsPerByte[2], SimLinkUsPerByte[3]);
}

/* Cycles d'une instruction (sans les prefixes ni les attentes memoire).
   a, b : AReg, BReg avant l'instruction ; dbl : FAReg en double ;
   now : ClockReg de la priorite courante. */
static unsigned cycles_instr1 (unsigned icode, uint32_t oreg, uint32_t a, uint32_t b,
                       int dbl, uint32_t now);

unsigned cycles_instr (unsigned icode, uint32_t oreg, uint32_t a, uint32_t b,
                       int dbl, uint32_t now)
{
        unsigned c = cycles_instr1 (icode, oreg, a, b, dbl, now);
        unsigned k = icode != 0xF0 ? icode >> 4 : 0x100 + (oreg & 0xFF);
        SimProfCyc[k] += c;
        SimProfN[k]++;
        return c;
}

static unsigned cycles_instr1 (unsigned icode, uint32_t oreg, uint32_t a, uint32_t b,
                       int dbl, uint32_t now)
{
        unsigned n;

        if (icode != 0xF0) {
                if (icode == 0xA0)                      /* cj */
                        return a == 0 ? 4 : 2;
                return direct[icode >> 4];
        }
        switch (oreg) {
        case 0x07: case 0x0B:                           /* in, out */
                return 2 * ((a + 3) / 4) + 19;
        case 0x4A:                                      /* move */
                return 2 * ((a + 3) / 4) + 8;
        case 0x08:                                      /* prod */
                return (int32_t) a >= 0 ? hibit (a) + 4 : hibit (-a) + 5;
        case 0x40: case 0x41:                           /* shr, shl */
                return (a > 64 ? 64 : a) + 2;
        case 0x35: case 0x36:                           /* lshr, lshl */
                n = a > 64 ? 64 : a;
                return n < 32 ? n + 3 : n - 28;
        case 0x19:                                      /* norm : n inconnu */
                return 21;
        case 0x76:                                      /* bitcnt */
                return hibit (a) + 2;
        case 0x78:                                      /* bitrevnbits */
                return (a > 32 ? 32 : a) + 4;
        case 0x2B:                                      /* tin */
                return (int32_t) (now - a) < 0 ? 30 : 4;
        case 0x5C: case 0x5D: case 0x5E:                /* move2d : (2p+23).r */
                return (2 * ((a + 3) / 4) + 23) * (m2dLength < 65536 ? m2dLength : 1);
        case 0x8B:                                      /* fpmul */
                return dbl ? 18 : 11;
        case 0x8C:                                      /* fpdiv */
                return dbl ? 31 : 16;
        case 0xAB:                                      /* fpentry */
                return 1 + fpu (a);
        }
        if (oreg < sizeof oper && oper[oreg])
                return oper[oreg];
        return 2;
}

static const char *nom_direct[16] = { "j","ldlp","pfix","ldnl","ldc","ldnlp","nfix","ldl",
        "adc","call","cj","ajw","eqc","stl","stnl","opr" };

/* Ecrit le profil (cycles de base par instruction) dans le fichier T4SIMPROF. */
void cycles_profile (uint64_t mem4)
{
        const char *nom = getenv ("T4SIMPROF");
        FILE *f;
        int i, j, best;
        uint64_t tot = 0, vu[0x200];
        if (!nom || !(f = fopen (nom, "w")))
                return;
        for (i = 0; i < 0x200; i++) { tot += SimProfCyc[i]; vu[i] = SimProfCyc[i]; }
        fprintf (f, "instructions %llu, cycles totaux %.0f, dont base %llu, attentes et prefixes %.0f\n",
                 (unsigned long long) SimInstr, SimCyc4 / 4.0, (unsigned long long) tot,
                 SimCyc4 / 4.0 - tot);
        for (j = 0; j < 40; j++) {
                best = 0;
                for (i = 1; i < 0x200; i++) if (vu[i] > vu[best]) best = i;
                if (!vu[best]) break;
                if (best < 16) fprintf (f, "%-8s", nom_direct[best]);
                else fprintf (f, "opr %02X  ", best - 0x100);
                fprintf (f, " %5.1f %%  %12llu fois  %5.1f cycles\n", 100.0 * vu[best] / tot,
                         (unsigned long long) SimProfN[best], (double) vu[best] / SimProfN[best]);
                vu[best] = 0;
        }
        fclose (f);
}

void cycles_report (void)
{
        double cyc, us;
        if (!SimMHz)
                return;
        cyc = SimCyc4 / 4.0;
        us = cyc / SimMHz;
        fprintf (stderr, "-I-EMU414: %.0f instructions, %.0f cycles (%.2f par instruction), "
                 "%.3f s d'execution + %.3f s de repos simules.\n",
                 (double) SimInstr, cyc, SimInstr ? cyc / SimInstr : 0.0,
                 us / 1e6, SimIdleUs / 1e6);
}

/* ---- synchronisation des noeuds ---- */

typedef struct
{
        volatile uint64_t t;            /* temps simule publie, us */
        volatile uint64_t reveil;       /* au repos : prochain timer, ~0 = aucun */
        volatile int32_t  repos;        /* 1 : aucun processus pret */
        volatile int32_t  actif;        /* 1 : un t4 en temps simule tourne */
} SimNoeud;

#define SYNC_MAX 100                     /* (1024 - 128) / 24 octets */

uint64_t SimSyncUs = 200;
static SimNoeud* tab = NULL;
static int sync_moi = -1, sync_max = 0;

static void sim_sync_fin (void)
{
        if (tab)
                tab[sync_moi].actif = 0;
}

void sim_sync_init (void* zone, int moi, int maxnode)
{
        char* s = getenv ("T4SYNC");
        if (s)
                SimSyncUs = strtoull (s, NULL, 10);
        if (!SimMHz || !SimSyncUs || !zone || moi < 0 || moi >= SYNC_MAX)
                return;
        tab = (SimNoeud*) zone;
        sync_moi = moi;
        sync_max = maxnode < SYNC_MAX - 1 ? maxnode : SYNC_MAX - 1;
        tab[moi].t = sim_now_us ();
        tab[moi].reveil = ~(uint64_t) 0;
        tab[moi].repos = 0;
        tab[moi].actif = 1;
        atexit (sim_sync_fin);
}

int sim_sync_on (void)
{
        return tab != NULL;
}

/* Un noeud au repos ne retient les autres que jusqu'a son prochain timer :
   avant, il ne peut rien faire, sauf recevoir un message d'un autre noeud
   (il rattrape alors le temps des noeuds occupes, voir sim_sync_occupes). */
uint64_t sim_sync_min (int* tous_au_repos)
{
        uint64_t m = ~(uint64_t) 0, t;
        int j, r = 1;
        for (j = 0; j <= sync_max; j++)
        {
                if (j == sync_moi || !tab[j].actif)
                        continue;
                t = tab[j].t;
                if (tab[j].repos)
                {
                        uint64_t v = tab[j].reveil;
                        t = v > t ? v : t;
                }
                else
                        r = 0;
                if (t < m)
                        m = t;
        }
        if (tous_au_repos)
                *tous_au_repos = r;
        return m;
}

/* temps du plus en retard des noeuds occupes, ~0 s'il n'y en a pas */
uint64_t sim_sync_occupes (void)
{
        uint64_t m = ~(uint64_t) 0;
        int j;
        for (j = 0; j <= sync_max; j++)
                if (j != sync_moi && tab[j].actif && !tab[j].repos && tab[j].t < m)
                        m = tab[j].t;
        return m;
}

void sim_sync_publie (uint64_t t, int repos, uint64_t reveil)
{
        tab[sync_moi].t = t;
        tab[sync_moi].reveil = reveil;
        tab[sync_moi].repos = repos;
}

extern volatile int SimQuit;   /* gds.c : SIGTERM recu */

void sim_sync_attend (uint64_t t)
{
        uint64_t m;
        unsigned n = 0;
        sim_sync_publie (t, 0, ~(uint64_t) 0);
        while ((m = sim_sync_min (NULL)) != ~(uint64_t) 0 && t > m + SimSyncUs)
                /* SIGTERM pendant l'attente : les autres noeuds sont peut-etre
                   deja arretes, l'attente ne finirait jamais */
                if (SimQuit)
                        exit (0);
                else if (++n & 63)
                        sched_yield ();
                else
                {
                        struct timespec ts = { 0, 20000 };
                        nanosleep (&ts, NULL);
                }
}
