/*
 * gds.c : carte graphique Parsytec GDS-II (T800 + VRAM + INMOS G300), pour t4.
 *
 * Copyright (c) 2026 Damien Carlier. Licence MIT (fichier LICENSE a la racine
 * de TransEmu).
 * Ajoute a t4 de Julian Highfield (1993-1996, licence BSD a 4 clauses, fichier
 * COPYRIGHT), dans la version maintenue par Andras Pahi (github.com/pahihu/t4).
 *
 * Active par T4GDS=<dossier> ; dans un reseau, T4GDSNODE=n choisit le noeud
 * (numero t4 -sn). Carte memoire (manuel GDS-II V1.1, ch. 3.3 et 9.7) :
 *   DRAM  0x80000000-0x801FFFFF   2 Mo (Helios ne doit connaitre que celle-ci)
 *   VRAM  0x80200000-0x803FFFFF   2 Mo, contigue
 *   Ident 0x00000000              lecture : bit 0 = 0, bit 8 = 1 pendant le VSYNC
 *   Reset 0x000000C0              ecriture : bits 0-3 reset des liens, bit 4 reset du G300
 *   G300  0x00400000 + 4 n        registre n (CLUT 0-255, balayage 0x121-0x12C,
 *                                 Mask 0x140, Control 0x160, TopOfScreen 0x180,
 *                                 BootLocation 0x1A0)
 * Image ecrite dans <dossier>/gds.ppm quand elle change (au plus 5 fois par
 * seconde reelle, ou T4GDSHZ fois) et a la fin ; avec T4GDSSEQ=1, une image numerotee
 * <dossier>/topNNNNNN.ppm a chaque ecriture de TopOfScreen (echange de pages).
 * Seul le mode 8 bits par pixel est rendu. Adressage lineaire si
 * MemInit + TransferDelay = 512 (ch. 3.2.2), sinon lignes de 2048 octets ;
 * debut d'image = (TopOfScreen >> 2) * 2048 (eq. 3.9). Memes hypotheses que
 * la simulation de tools/g300mire (depot doom-transputer).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <sys/time.h>
#include "cycles.h"
#include "gds.h"

#define R_CLUT           0x000
#define R_HALF_SYNC      0x121
#define R_V_SYNC         0x126
#define R_V_BLANK        0x127
#define R_V_DISPLAY      0x128
#define R_LINE_TIME      0x129
#define R_MEM_INIT       0x12b
#define R_TRANSFER_DELAY 0x12c
#define R_DISPLAY        0x123
#define R_MASK           0x140
#define R_CONTROL        0x160
#define R_TOP_OF_SCREEN  0x180
#define R_BOOT_LOCATION  0x1a0

#define VRAM_OFF   0x200000u    /* VRAM dans mem[] */
#define VRAM_SIZE  0x200000u

int           GdsOn = 0;
volatile int  GdsDirty = 0;
volatile int  SimQuit = 0;

extern unsigned char *mem;      /* p.c */

static const char *dossier;
static uint32_t reg[0x200];
static int changed = 0;
static int seq = 0;
static long ntop = 0;
static long nflip = 0, go_top = 0;  /* T4SIMGO_TOP : image qui cree T4SIMGO */
static double dernier = 0;
static double periode = 0.2;       /* T4GDSHZ : images par seconde reelle au plus (5) */

static double reel (void)
{
        struct timeval tv;
        gettimeofday (&tv, NULL);
        return tv.tv_sec + tv.tv_usec / 1e6;
}

static double maintenant_s (void)
{
        return SimMHz ? sim_now_us () / 1e6 : reel ();
}

static void sur_sigterm (int s)
{
        (void) s;
        SimQuit = 1;
}

void gds_init (void)
{
        extern int nodeid;      /* main.c : -sn */
        const char *n = getenv ("T4GDSNODE");
        dossier = getenv ("T4GDS");
        if (!dossier || !*dossier)
                return;
        if (n && atoi (n) != nodeid)    /* reseau : un seul noeud est la GDS-II */
                return;
        GdsOn = 1;
        seq = getenv ("T4GDSSEQ") != NULL;
        if (getenv ("T4SIMGO_TOP") && getenv ("T4SIMGO"))
                go_top = atol (getenv ("T4SIMGO_TOP"));
        if (getenv ("T4GDSHZ") && atof (getenv ("T4GDSHZ")) > 0)
                periode = 1.0 / atof (getenv ("T4GDSHZ"));
        signal (SIGTERM, sur_sigterm);
        atexit (gds_fin);
        fprintf (stderr, "-I-EMU414: GDS-II emulee, images dans %s.\n", dossier);
}

/* Frequence de trame d'apres les registres (Hz), 0 si le VTG est arrete. */
static double trame_hz (void)
{
        double pix, lignes;
        if (!(reg[R_CONTROL] & 1) || !reg[R_LINE_TIME])
                return 0.0;
        pix = (reg[R_BOOT_LOCATION] & 31) ? (reg[R_BOOT_LOCATION] & 31) * 5e6 : 32e6;
        lignes = (reg[R_V_DISPLAY] + reg[R_V_BLANK] + 3.0 * reg[R_V_SYNC]) / 2.0;
        if (lignes <= 0)
                return 0.0;
        return pix / (4.0 * reg[R_LINE_TIME]) / lignes;
}

static uint32_t ident (void)
{
        double f = trame_hz (), ph, vs;
        if (f <= 0.0)
                return 0;
        ph = maintenant_s () * f;
        ph -= (double) (long) ph;
        /* VSYNC : v_sync demi-lignes sur la trame */
        vs = reg[R_V_SYNC] / (reg[R_V_DISPLAY] + reg[R_V_BLANK] + 3.0 * reg[R_V_SYNC]);
        if (vs < 0.002)
                vs = 0.002;
        return ph < vs ? 0x100u : 0;
}

static int ecrit_ppm (const char *nom)
{
        char tmp[4096], fin[4096];
        FILE *f;
        uint32_t w = 4 * reg[R_DISPLAY], h = reg[R_V_DISPLAY] / 2;
        uint32_t debut = (reg[R_TOP_OF_SCREEN] >> 2) * 2048u, pas, x, y, c;
        uint32_t mask = reg[R_MASK] & 0xff;
        int lineaire = reg[R_MEM_INIT] + reg[R_TRANSFER_DELAY] == 512;

        if (w == 0 || h == 0 || w > 4096 || h > 4096)
                return 0;
        pas = lineaire ? w : 2048u;
        snprintf (fin, sizeof fin, "%s/%s", dossier, nom);
        snprintf (tmp, sizeof tmp, "%s.tmp", fin);
        if (!(f = fopen (tmp, "wb")))
                return 0;
        fprintf (f, "P6\n%u %u\n255\n", w, h);
        for (y = 0; y < h; y++)
                for (x = 0; x < w; x++) {
                        uint32_t off = (debut + y * pas + x) % VRAM_SIZE;
                        c = reg[R_CLUT + (mem[VRAM_OFF + off] & mask)];
                        putc (c & 0xff, f);
                        putc ((c >> 8) & 0xff, f);
                        putc ((c >> 16) & 0xff, f);
                }
        fclose (f);
        rename (tmp, fin);
        return 1;
}

uint32_t gds_rd (uint32_t a)
{
        if (a < 4)
                return ident ();
        if (a >= 0x00400000u && a < 0x00400800u)
                return reg[(a - 0x00400000u) >> 2];
        return 0;
}

void gds_wr (uint32_t a, uint32_t v)
{
        if (a >= 0xC0 && a < 0xC4) {
                if (v & 0x10)           /* reset du G300 */
                        memset (reg, 0, sizeof reg);
                changed = 1;
                return;
        }
        if (a >= 0x00400000u && a < 0x00400800u) {
                uint32_t n = (a - 0x00400000u) >> 2;
                if (n < R_CLUT + 256)
                        v &= 0xffffff;
                reg[n] = v;
                changed = 1;
                if (n == R_TOP_OF_SCREEN && go_top && ++nflip == go_top) {
                        FILE *g = fopen (getenv ("T4SIMGO"), "w");
                        if (g)
                                fclose (g);
                        fprintf (stderr, "-I-EMU414: GDS-II : image %ld montree, %s cree.\n",
                                 nflip, getenv ("T4SIMGO"));
                }
                if (n == R_TOP_OF_SCREEN && seq) {
                        char nom[64];
                        snprintf (nom, sizeof nom, "top%06ld.ppm", ntop++);
                        ecrit_ppm (nom);
                }
        }
}

/* Appele souvent (update_time) : ecrit gds.ppm si l'image a pu changer. */
void gds_tick (void)
{
        static unsigned n = 0;
        double t;
        if (SimQuit)
                exit (0);
        if (!GdsOn || (++n & 255))
                return;
        if (!GdsDirty && !changed)
                return;
        t = reel ();
        if (t - dernier < periode)
                return;
        dernier = t;
        GdsDirty = 0;
        changed = 0;
        ecrit_ppm ("gds.ppm");
}

void gds_fin (void)
{
        if (GdsOn)
                ecrit_ppm ("gds.ppm");
}
