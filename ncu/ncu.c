/*
 * ncu.c : les deux NCU d'un MultiCluster-2/32-2 et leur logiciel, le NCM 3.0, imites.
 * Licence MIT (voir LICENSE). Le calcul des canaux et la renumerotation des liens sont ceux
 * de ncmcfg (chan.c, route.c, plan.c, depot Parsytec-Transputers-Tools).
 *
 *   ncu [-v] reseau.net cablage.ncu       (lance par hote -N)
 *
 * Ce n'est pas le programme de Parsytec : c'est son comportement, d'apres le manuel NCM 3.0
 * (p. 71-73 ConfigIn, p. 126-141 entrees utilisateur) et des journaux d'un vrai NCM. Imite :
 *   - ConfigIn, mode non interactif : 11, 12, 14, 17, 18, 20, 21, 22, 23, 35, 99 ;
 *   - ConfigIn, moniteur : ecran S (etat des NCU), R (tout debrancher), Q ;
 *   - entree utilisateur : sonnerie par le reset, puis demandes 0, 1, 3 et 5.
 * Pas imite : le chargement du NCM (il est deja la), la demande 7, les autres ecrans, et le
 * partage au hasard des processeurs (le numero logique p donne le processeur p - 1).
 *
 * Le noeud t4 numero 1 est le PC ; son lien 0 sert a hote. Le NCM se sert des deux suivants :
 *   lien 1 = ConfigIn, lien 2 = l'entree utilisateur qui a sonne.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#include <sys/prctl.h>
#include "zone.h"
#include "chan.h"
#include "plan.h"

#define SCH_SIZE 1024
#define NCUS 2
#define CANAUX 96
#define SONNERIE_MS 30          /* reset tenu plus longtemps = sonnerie (choix) */
#define SYSTEME 9               /* proprietaire "syst." ; 1-8 = utilisateurs, 0 = libre */

static ncu_zone *z;
static unsigned char *shm;
static int verbeux;
static int fixe[NCU_NOEUDS][4];                 /* cablage direct (fichier .net), -1 = rien */
static int bout[NCUS][CANAUX];                  /* 4 * noeud + lien au bout du canal, -1 */
static int pair[NCUS][CANAUX], a_qui[NCUS][CANAUX];
static int proc_noeud[40];                      /* 0-31, puis 1100, 1200... 1800 ; -1 = absent */
static int proc_qui[40];
static int user_bout[9], user_sys[9];
static int configin = -1;

static void dit(const char *f, ...)
{
	va_list a;
	if (!verbeux) return;
	va_start(a, f); fprintf(stderr, "[ncu] "); vfprintf(stderr, f, a); fputc('\n', stderr); va_end(a);
}

static double ms(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static int rang(int proc)
{
	if (proc >= 0 && proc < 32) return proc;
	if (proc >= 1100 && proc <= 1800 && proc % 100 == 0) return 32 + (proc - 1100) / 100;
	return -1;
}
static int numero(int r) { return r < 32 ? r : 1100 + 100 * (r - 32); }

/* ---- liens du NCM ---- */

typedef struct { int entree, sortie, lu; } port;        /* 4 * noeud + lien */
static port conf = { 4 * 1 + 1, -1, 0 }, usager = { 4 * 1 + 2, -1, 0 };

static unsigned char *tampon(int bt) { return shm + ((bt >> 2) * 8 + 4 + (bt & 3)) * SCH_SIZE; }
#define LONGUEUR(p) (*(volatile unsigned short *)(p))

static void vide(int bt) { LONGUEUR(tampon(bt)) = 0; }

static int envoie(port *p, const void *v, int n, double delai)
{
	const unsigned char *b = v;
	unsigned char *t = tampon(p->sortie);
	double fin = ms() + delai;
	while (n > 0) {
		int k = n > SCH_SIZE - 2 ? SCH_SIZE - 2 : n;
		while (LONGUEUR(t)) { if (ms() > fin) return -1; usleep(50); }
		memcpy(t + 2, b, k);
		__sync_synchronize();
		LONGUEUR(t) = k;
		b += k; n -= k;
	}
	return 0;
}

static int lit(port *p, void *v, int n, double delai)
{
	unsigned char *b = v, *t = tampon(p->entree);
	double fin = ms() + delai;
	while (n > 0) {
		while (!LONGUEUR(t)) { if (ms() > fin) return -1; usleep(50); }
		__sync_synchronize();
		*b++ = t[2 + p->lu++]; n--;
		if (p->lu >= LONGUEUR(t)) { p->lu = 0; __sync_synchronize(); LONGUEUR(t) = 0; }
	}
	return 0;
}

static int envoie32(port *p, int32_t v) { return envoie(p, &v, 4, 90e3); }

/* ---- commutateurs ---- */

static void branche_bout(int bt, int vers)
{
	int n = bt >> 2, l = bt & 3;
	if (bt < 0) return;
	if (fixe[n][l] >= 0) {
		if (vers >= 0) dit("noeud %d lien %d : cable en direct, le NCU n'y change rien", n, l);
		return;
	}
	z->c004[n][l] = vers >= 0;
	z->dest[n][l] = vers;
}

static void debranche(int ncu, int c)
{
	int d = pair[ncu][c];
	if (d < 0) return;
	pair[ncu][c] = pair[ncu][d] = -1;
	a_qui[ncu][c] = a_qui[ncu][d] = 0;
	branche_bout(bout[ncu][c], -1);
	branche_bout(bout[ncu][d], -1);
}

static int branche(int ncu, int a, int b, int qui)
{
	if (ncu < 0 || ncu >= NCUS || a < 0 || b < 0 || a >= CANAUX || b >= CANAUX) return -1;
	if (pair[ncu][a] >= 0 || pair[ncu][b] >= 0) {
		dit("NCU %d : %d <> %d ignore, canal deja pris", ncu, a, b);
		return -1;
	}
	pair[ncu][a] = b; pair[ncu][b] = a;
	a_qui[ncu][a] = a_qui[ncu][b] = qui;
	/* un C004 relie deux canaux ; sans cable au bout de l'un, l'autre n'a personne */
	if (bout[ncu][a] >= 0 && bout[ncu][b] >= 0 && fixe[bout[ncu][a] >> 2][bout[ncu][a] & 3] < 0
	    && fixe[bout[ncu][b] >> 2][bout[ncu][b] & 3] < 0) {
		branche_bout(bout[ncu][a], bout[ncu][b]);
		branche_bout(bout[ncu][b], bout[ncu][a]);
	} else dit("NCU %d : %d <> %d, mais un des deux canaux n'est pas cable", ncu, a, b);
	return 0;
}

static void rend(int qui)                       /* 0 = tout le monde (reset de tous les NCU) */
{
	int n, c, i;
	for (n = 0; n < NCUS; n++)
		for (c = 0; c < CANAUX; c++)
			if (pair[n][c] >= 0 && (!qui || a_qui[n][c] == qui)) debranche(n, c);
	if (qui) for (i = 0; i < 40; i++) if (proc_qui[i] == qui) proc_qui[i] = 0;
}

/* ---- moniteur (flux d'ecran INMOS), textes et enchainement du vrai NCM d'apres
 *      des journaux de ConfigIn ---- */

static unsigned char ecr[8192];
static int necr;
static void o8(int c) { if (necr < (int)sizeof ecr) ecr[necr++] = c; }
static void o32(int32_t v) { int i; for (i = 0; i < 4; i++) o8(v >> 8 * i & 255); }
static void va(int x, int y) { o8(5); o32(x); o32(y); }
static void texte(int x, int y, const char *s)
{
	va(x, y); o8(8); o32((int)strlen(s));
	while (*s) o8(*s++);
}
static void affiche(void) { envoie(&conf, ecr, necr, 90e3); necr = 0; }

static void menu(void)
{
	o8(0);
	texte(0, 0, "Parsytec Network Configuration Manager  (NCM 3.0, emulation)");
	texte(0, 2, "S: Show NCU status");
	texte(0, 3, "R: Reset all NCUs");
	texte(0, 4, "Q: Quit");
	texte(0, 6, "Enter command:");
	va(15, 6); o8(10);
	affiche();
}

static void page(int p)
{
	int ncu = p / 2, c, k = 0;
	char b[80];
	o8(0);
	texte(0, 2, "Physical connections of NCU channels");
	sprintf(b, "N C U  %d   %s board.", ncu, p & 1 ? "reset" : "link");
	texte(0, 3, b);
	for (c = 0; c < CANAUX; c++)
		if (pair[ncu][c] > c) {
			sprintf(b, "%d <> %d", c, pair[ncu][c]);
			texte(k % 5 * 16, 5 + k / 5, b);
			k++;
		}
	if (!k) texte(0, 5, "No connections.");
	texte(0, 24, "Hit any key");
	affiche();
}

static void moniteur(void)
{
	int32_t t;
	int p;
	menu();
	for (;;) {
		if (lit(&conf, &t, 4, 1e12)) return;
suite:
		if (t == 'S' || t == 's') {
			for (p = 0; p < 4; p++) {
				page(p);
				if (lit(&conf, &t, 4, 1e12)) return;
			}
			goto suite;     /* la touche de la derniere page est prise comme commande */
		}
		if (t == 'Q' || t == 'q') { o8(15); affiche(); return; }
		if (t == 'R' || t == 'r') rend(0);
		menu();
	}
}

/* ---- ConfigIn, mode non interactif ---- */

static void commande(int32_t c)
{
	int32_t n, a, b;
	int i;
	static const int connues[] = { 11, 12, 14, 17, 18, 20, 21, 22, 23, 35, 99 };
	for (i = 0; i < 11 && connues[i] != c; i++) ;
	dit("ConfigIn : commande %d%s", c, i == 11 ? " inconnue" : "");
	envoie32(&conf, i == 11 ? -1 : 0);
	switch (c) {
	case 11: case 12:
		while (!lit(&conf, &n, 4, 90e3) && n >= 0 && n < NCUS) {
			if (lit(&conf, &a, 4, 90e3) || lit(&conf, &b, 4, 90e3)) return;
			if (c == 11) branche(n, a, b, SYSTEME);
			else if (a >= 0 && a < CANAUX && pair[n][a] == b) debranche(n, a);
		}
		break;
	case 14: rend(0); break;
	case 17: case 18: case 22: case 23:
		while (!lit(&conf, &n, 4, 90e3) && n != -1) {
			i = c < 20 ? n : 32 + n;        /* 22 et 23 : 0-7 */
			if (n < 0 || i >= (c < 20 ? 32 : 40)) continue;
			if (c == 17 || c == 22) { if (!proc_qui[i]) proc_qui[i] = SYSTEME; }
			else if (proc_qui[i] == SYSTEME) proc_qui[i] = 0;
		}
		break;
	case 20: case 21:
		for (i = 0; i < 32; i++)
			if (c == 20 ? !proc_qui[i] : proc_qui[i] == SYSTEME) {
				proc_qui[i] = c == 20 ? SYSTEME : 0;
				envoie32(&conf, i);
			}
		envoie32(&conf, -1);
		break;
	case 35:
		if (lit(&conf, &n, 4, 90e3)) return;
		if (n >= 1 && n <= 8) rend(n);
		else if (n == -1) for (i = 0; i < 40; i++) if (proc_qui[i] == SYSTEME) proc_qui[i] = 0;
		break;
	}
}

static void config_in(void)
{
	int32_t v;
	if (lit(&conf, &v, 4, 5e3)) { conf.lu = 0; vide(conf.entree); return; }
	if (v == 13) { dit("ConfigIn : moniteur"); moniteur(); return; }
	if (v != 0x54494E49) { dit("ConfigIn : %#x ignore", v); return; }
	dit("ConfigIn : ouverture");
	envoie32(&conf, 3); envoie32(&conf, 0);
	while (!lit(&conf, &v, 4, 90e3)) {
		commande(v);
		if (v == 99) return;
	}
	dit("ConfigIn : plus rien depuis 90 s, protocole abandonne");
}

/* ---- entrees utilisateur ---- */

typedef struct { int a, b, phys; } demande_proc;        /* PROC a b ; hote : phys = DSC_HOST + u */

static int canaux_de(int u)     /* les 96 canaux de chaque NCU ; -1 = pas a cet utilisateur */
{
	int n, c;
	envoie32(&usager, NCUS);
	for (n = 0; n < NCUS; n++) {
		envoie32(&usager, n);
		for (c = 0; c < CANAUX; c++) envoie32(&usager, a_qui[n][c] == u ? pair[n][c] : -1);
	}
	return 0;
}

static void configure(int u, int exact)
{
	static dsc_net d;
	static ncm_plan p;
	demande_proc q[DSC_MAXPROC];
	char l[256], err[200] = "";
	int nq = 0, i, j, k, ec = 0, hote_lie = 0, manque = 0;
	int32_t n;
	memset(&d, 0, sizeof d);
	for (;;) {
		int v[4];
		if (lit(&usager, &n, 4, 90e3) || n < 0 || n > 255) { dit("descripteur interrompu"); return; }
		if (!n) break;
		if (lit(&usager, l, n, 90e3)) return;
		l[n] = 0;
		if (sscanf(l, " PROC%*[^0-9 \t] %d %d", v, v + 1) == 2 || sscanf(l, " PROC %d %d", v, v + 1) == 2) {
			if (nq == DSC_MAXPROC) continue;
			q[nq].a = v[0]; q[nq].b = v[1];
			/* l'hote : 10000 et plus dans un .dsc, "PROC 0 0" en tete pour pa_c.d */
			q[nq].phys = v[1] >= DSC_HOST || (!nq && !v[0] && !v[1]) ? DSC_HOST + u : -1;
			nq++;
		} else if (sscanf(l, " LINK %d %d , %d %d", v, v + 1, v + 2, v + 3) == 4) {
			if (d.nlink < DSC_MAXLINK) {
				dsc_link *x = &d.link[d.nlink++];
				x->pa = v[0]; x->la = v[1]; x->pb = v[2]; x->lb = v[3];
			}
		}
	}
	/* processeurs : les speciaux ont leur place, les autres sont pris parmi les libres */
	for (i = 0; i < nq; i++) {
		int r = rang(q[i].b);
		if (q[i].phys >= 0) continue;
		if (r >= 32) {
			if (proc_noeud[r] < 0) ec = -805; else if (proc_qui[r]) ec = -804;
			q[i].phys = q[i].b;
			continue;
		}
		r = q[i].b - 1;
		if (r < 0 || r > 31 || proc_qui[r]) for (r = 0; r < 32 && proc_qui[r]; r++) ;
		if (r == 32) { manque++; continue; }
		q[i].phys = r;
		proc_qui[r] = -1;               /* retenu */
	}
	for (i = 0; i < 32; i++) if (proc_qui[i] == -1) proc_qui[i] = 0;
	if (manque) {
		for (i = k = 0; i < 32; i++) k += !proc_qui[i];
		dit("utilisateur %d : %d processeurs manquent", u, manque);
		envoie32(&usager, k + 1); envoie32(&usager, nq);
		return;
	}
	for (i = 0; i < nq; i++) {
		d.proc[d.nproc].internal = q[i].a;
		d.proc[d.nproc++].logical = q[i].phys;
	}
	for (j = k = 0; j < d.nlink; j++) {     /* numeros logiques -> processeurs choisis */
		dsc_link x = d.link[j];
		int pa = -1, pb = -1;
		for (i = 0; i < nq; i++) {
			if (q[i].b == x.pa) pa = q[i].phys;
			if (q[i].b == x.pb) pb = q[i].phys;
		}
		if (pa < 0 || pb < 0) continue; /* non declare : liaison sautee (p. 141) */
		if (DSC_IS_HOST(pa) || DSC_IS_HOST(pb)) hote_lie = 1;
		x.pa = pa; x.pb = pb;
		d.link[k++] = x;
	}
	d.nlink = k;
	if (!hote_lie && d.nlink < DSC_MAXLINK)  /* 1er processeur, 1er lien libre (p. 131) */
		for (i = 0; i < nq && !hote_lie; i++) {
			int pris = 0;
			if (DSC_IS_HOST(q[i].phys)) continue;
			for (j = 0; j < d.nlink; j++) {
				if (d.link[j].pa == q[i].phys) pris |= 1 << d.link[j].la;
				if (d.link[j].pb == q[i].phys) pris |= 1 << d.link[j].lb;
			}
			for (k = 0; k < 4 && pris >> k & 1; k++) ;
			if (k == 4) break;
			d.link[d.nlink].pa = DSC_HOST + u; d.link[d.nlink].la = 0;
			d.link[d.nlink].pb = q[i].phys; d.link[d.nlink++].lb = k;
			for (j = 0; j < d.nproc && d.proc[j].logical != DSC_HOST + u; j++) ;
			if (j == d.nproc) { d.proc[j].internal = 0; d.proc[d.nproc++].logical = DSC_HOST + u; }
			hote_lie = 1;
		}
	if (!ec && plan_build(&d, u, exact, NULL, &p, err, sizeof err)) ec = -1;       /* code invente */
	envoie32(&usager, 0);
	envoie32(&usager, ec);
	if (ec) { dit("utilisateur %d : refus %d %s", u, ec, err); return; }
	for (i = 0; i < nq; i++) if (rang(q[i].phys) >= 0) proc_qui[rang(q[i].phys)] = u;
	/* tout brancher, sauf l'entree utilisateur : elle parle encore au NCM */
	for (j = 0; j < p.nconn; j++)
		if (p.conn[j].ncu || (p.conn[j].a != 63 + u && p.conn[j].b != 63 + u))
			branche(p.conn[j].ncu, p.conn[j].a, p.conn[j].b, u);
	dit("utilisateur %d : %d processeurs, %d liaisons", u, nq, p.nconn);
	if (exact) canaux_de(u);
	else {
		for (i = k = 0; i < nq; i++) k += !DSC_IS_HOST(q[i].phys);
		envoie32(&usager, k);
		for (i = 0; i < nq; i++) {
			int m[4] = { -1, -1, -1, -1 }, pris = 0, x;
			if (DSC_IS_HOST(q[i].phys)) continue;
			for (j = 0; j < p.nedge; j++) {
				if (d.link[j].pa == q[i].phys) m[d.link[j].la] = p.edge[j].pha;
				if (d.link[j].pb == q[i].phys) m[d.link[j].lb] = p.edge[j].phb;
			}
			for (x = 0; x < 4; x++) if (m[x] >= 0) pris |= 1 << m[x];
			for (x = 0; x < 4; x++) if (m[x] < 0) {
				for (j = 0; pris >> j & 1; j++) ;
				m[x] = j; pris |= 1 << j;
			}
			envoie32(&usager, q[i].a); envoie32(&usager, q[i].b);
			for (x = 0; x < 4; x++) envoie32(&usager, m[x]);
		}
	}
	/* la reponse doit etre lue avant de passer le lien au reseau */
	{ double fin = ms() + 90e3; while (LONGUEUR(tampon(usager.sortie)) && ms() < fin) usleep(50); }
	branche_bout(user_bout[u], -1);
	for (j = 0; j < p.nconn; j++)
		if (!p.conn[j].ncu && (p.conn[j].a == 63 + u || p.conn[j].b == 63 + u))
			branche(0, p.conn[j].a, p.conn[j].b, u);
}

static void etat(void)          /* demande 3 (p. 137) */
{
	int i, u, k;
	for (i = k = 0; i < 32; i++) k += proc_noeud[i] >= 0 && !proc_qui[i];
	envoie32(&usager, 1); envoie32(&usager, k);
	for (i = 32; i < 40; i++) if (proc_noeud[i] >= 0 && !proc_qui[i]) envoie32(&usager, numero(i));
	envoie32(&usager, 0);
	envoie32(&usager, 8);
	for (u = 1; u <= 8; u++) {
		for (i = k = 0; i < 40; i++) k += proc_qui[i] == u;
		envoie32(&usager, k);
	}
}

static void sonnerie(int u)
{
	int n = user_bout[u] >> 2, l = user_bout[u] & 3, i;
	double t0 = ms();
	unsigned char mot[15], retour[15];
	int32_t c;
	while (ms() - t0 < SONNERIE_MS) {
		if (!z->ligne[n][l]) { dit("utilisateur %d : reset court, simple remise a zero", u); return; }
		usleep(100);
	}
	dit("utilisateur %d : sonnerie", u);
	rend(u);
	if (pair[0][63 + u] >= 0) debranche(0, 63 + u);
	usager.sortie = user_bout[u]; usager.lu = 0;
	vide(usager.entree); vide(usager.sortie);
	z->dest[n][l] = usager.entree;
	for (i = 0; i < 15; i++) mot[i] = 'A' + i;
	if (envoie(&usager, mot, 15, 5e3) || lit(&usager, retour, 15, 90e3) || memcmp(mot, retour, 15)) {
		dit("utilisateur %d : pas d'echo", u);
		goto fin;
	}
	envoie32(&usager, 63 + u);
	for (t0 = ms(); z->ligne[n][l] && ms() - t0 < 90e3; ) usleep(100);
	if (lit(&usager, &c, 4, 90e3)) { dit("utilisateur %d : pas de demande", u); goto fin; }
	dit("utilisateur %d : demande %d", u, c);
	if (c == 1 || c == 5) configure(u, c == 1);
	else if (c == 3) { etat(); canaux_de(u); envoie32(&usager, 0); }
fin:
	if (z->dest[n][l] == usager.entree) {
		z->dest[n][l] = -1;
		vide(usager.entree);
	}
}

/* ---- mise en route ---- */

static int lit_net(const char *nom)
{
	FILE *f = fopen(nom, "r");
	char b[256], c[4][32];
	int n, i, x, y, max = 0;
	if (!f) { perror(nom); exit(2); }
	while (fgets(b, sizeof b, f))
		if (sscanf(b, "%d %31s %31s %31s %31s", &n, c[0], c[1], c[2], c[3]) == 5) {
			if (n >= NCU_NOEUDS) { fprintf(stderr, "ncu : noeud %d de trop\n", n); exit(2); }
			if (n > max) max = n;
			for (i = 0; i < 4; i++)
				if (sscanf(c[i], "%d-%d", &x, &y) == 2) fixe[n][i] = 4 * x + y;
		}
	fclose(f);
	return max;
}

static void lit_cablage(const char *nom, int max)
{
	FILE *f = fopen(nom, "r");
	char b[256], m[16];
	int a, n, l, r, i, ncu, c, no = 0;
	if (!f) { perror(nom); exit(2); }
	while (fgets(b, sizeof b, f)) {
		no++;
		if (sscanf(b, "%15s", m) != 1 || m[0] == '#') continue;
		if (sscanf(b, "configin %d %d", &n, &l) == 2 && n <= max && l < 4) configin = 4 * n + l;
		else if (sscanf(b, "user %d %d %d", &a, &n, &l) == 3 && a > 0 && a < 9 && n <= max && l < 4) {
			chan_user(a, &ncu, &c);
			bout[ncu][c] = user_bout[a] = 4 * n + l;
			user_sys[a] = strstr(b, "sys") != NULL;
		} else if (sscanf(b, "proc %d %d", &a, &n) == 2 && (r = rang(a)) >= 0 && n <= max) {
			proc_noeud[r] = n;
			for (i = 0; i < 4; i++) if (!chan_of(a, i, &ncu, &c)) bout[ncu][c] = 4 * n + i;
		} else { fprintf(stderr, "ncu : %s, ligne %d illisible\n", nom, no); exit(2); }
	}
	fclose(f);
}

int main(int ac, char **av)
{
	int i, j, max, id, u;
	pid_t pere = getppid();
	setvbuf(stderr, NULL, _IOLBF, 0);
	if (ac > 1 && !strcmp(av[1], "-v")) { verbeux = 1; av++; ac--; }
	if (ac != 3) { fprintf(stderr, "usage : ncu [-v] reseau.net cablage.ncu\n"); return 2; }
	memset(fixe, -1, sizeof fixe); memset(bout, -1, sizeof bout);
	memset(pair, -1, sizeof pair); memset(proc_noeud, -1, sizeof proc_noeud);
	memset(user_bout, -1, sizeof user_bout);
	max = lit_net(av[1]);
	lit_cablage(av[2], max);
	if ((id = shmget(ftok(av[1], 1984), 0, 0)) < 0 || (shm = shmat(id, 0, 0)) == (void *)-1) { perror("ncu : memoire partagee"); return 2; }
	z = (ncu_zone *)(shm + 8 * SCH_SIZE * (1 + max) + 4096);
	for (i = 0; i < NCU_NOEUDS; i++) {
		z->sys[i] = -1;
		for (j = 0; j < 4; j++) z->dest[i][j] = fixe[i][j];
	}
	if (configin >= 0) { conf.sortie = configin; z->dest[configin >> 2][configin & 3] = conf.entree; }
	for (u = 1; u < 9; u++) if (user_bout[u] >= 0 && user_sys[u]) z->sys[user_bout[u] >> 2] = user_bout[u] & 3;
	__sync_synchronize();
	z->magie = NCU_MAGIE;
	prctl(PR_SET_PDEATHSIG, SIGTERM);
	signal(SIGINT, SIG_IGN);                /* hote s'en occupe */
	dit("pret");
	while (getppid() == pere) {
		int fait = 0;
		if (configin >= 0 && LONGUEUR(tampon(conf.entree))) { config_in(); fait = 1; }
		for (u = 1; u < 9; u++)
			if (user_bout[u] >= 0 && z->ligne[user_bout[u] >> 2][user_bout[u] & 3]) { sonnerie(u); fait = 1; }
		if (!fait) usleep(500);
	}
	return 0;
}
