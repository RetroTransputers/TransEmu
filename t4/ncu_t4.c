/*
 * ncu_t4.c : cote t4 des NCU emules (voir ../ncu/ncu.c). Licence MIT (../ncu/LICENSE).
 *
 * - La sortie d'un lien suit la table tenue par ncu, au lieu d'un cablage fixe.
 * - Reset par lien : registre Parsytec en 0xC0 (ecrire 0, 1, 2, 3, puis 1 << lien ; 0 pour
 *   relacher ; source : netagent.c d'Helios), ou port de sous-systeme INMOS en 0 sur la racine
 *   (1 = reset actif ; source : pa_c.c).
 * - Un t4 remis a zero se relance lui-meme (exec) et attend un amorcage par lien. Le noeud qui
 *   tire le reset attend qu'il en ait pris acte, pour que l'amorcage qui suit ne se perde pas.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "ncu_t4.h"
#include "processor.h"
#include "../ncu/zone.h"

int NcuOn = 0;
static ncu_zone *z;
static unsigned char *base;
static int moi;
static char **args;
static unsigned char plein[SCH_SIZE];           /* jamais lu : l'emetteur attend toujours */
static int cible[4] = { -1, -1, -1, -1 };       /* noeud tenu en reset par chacun de nos liens */

void ncu_args (char **av) { args = av; }
int ncu_octets (void) { return getenv ("T4NCU") ? NCU_OCTETS : 0; }

static unsigned char *entree (int noeud, int lien) { return base + (noeud * 8 + 4 + lien) * SCH_SIZE; }

void ncu_init (void *zone, unsigned char *liens, int n)
{
	if (!getenv ("T4NCU") || NcuOn || n < 0 || n >= NCU_NOEUDS)
		return;
	z = (ncu_zone *) zone;
	if (z->magie != NCU_MAGIE)
		return;
	base = liens;
	moi = n;
	*(unsigned short *) plein = 1;
	NcuOn = 1;
	while (z->tenu[moi])
		usleep (100);
}

unsigned char *ncu_sortie (int lien)
{
	int d = z->dest[moi][lien];
	return d < 0 ? plein : entree (d >> 2, d & 3);
}

int ncu_c004 (int lien) { return NcuOn && z->c004[moi][lien]; }

void ncu_sonde (void)
{
	uint32_t d;
	int l;
	if (!NcuOn || (d = z->demande[moi]) == z->fait[moi])
		return;
	for (l = 0; l < 4; l++) {
		int c = cible[l];
		*(unsigned short *) entree (moi, l) = 0;
		z->ligne[moi][l] = 0;           /* le registre de reset retombe aussi */
		if (c >= 0)
			z->tenu[c] = 0;
	}
	__sync_synchronize ();
	z->fait[moi] = d;
	execv ("/proc/self/exe", args);
	perror ("-E-EMU414: exec");
	exit (1);
}

static void tire (int lien)
{
	int d = z->dest[moi][lien], n, t;
	uint32_t v;
	z->ligne[moi][lien] = 1;
	if (d < 0 || (n = d >> 2) == 1 || n == moi)     /* rien, l'hote ou un NCU, ou nous-memes */
		return;
	cible[lien] = n;
	z->tenu[n] = 1;
	v = __sync_add_and_fetch (&z->demande[n], 1);
	for (t = 0; (int32_t) (z->fait[n] - v) < 0 && t < 30000; t++) {
		if (z->demande[moi] != z->fait[moi])    /* on nous remet a zero aussi */
			return;
		usleep (100);
	}
	if (t == 30000)
		fprintf (stderr, "-W-EMU414: le noeud %d ne prend pas le reset du noeud %d.\n", n, moi);
}

static void relache (int lien)
{
	if (cible[lien] >= 0)
		z->tenu[cible[lien]] = 0;
	cible[lien] = -1;
	__sync_synchronize ();
	z->ligne[moi][lien] = 0;
}

static void relache_tout (void)
{
	int l;
	for (l = 0; l < 4; l++)
		if (z->ligne[moi][l])
			relache (l);
}

int ncu_ecrit (uint32_t a, uint32_t v)
{
	static int cle = 0;
	int l;
	if (z->sys[moi] >= 0) {                 /* carte INMOS : port de sous-systeme, pas de 0xC0 */
		if (a == 0) {
			l = z->sys[moi];
			if ((v & 1) && !z->ligne[moi][l])
				tire (l);
			else if (!(v & 1) && z->ligne[moi][l])
				relache (l);
			return 1;
		}
		return a == 4;                  /* Analyse : l'UniLink ne la porte pas */
	}
	if (a != 0xC0)
		return 0;
	if (cle == 4) {
		cle = 0;
		for (l = 0; l < 4; l++)
			if (v >> l & 1)
				tire (l);
	} else if (v == (uint32_t) cle)
		cle++;
	else
		cle = v == 0;
	if (v == 0) {
		relache_tout ();
		cle = 1;
	}
	return 1;
}
