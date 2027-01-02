/* hote.c : serveur d'E/S Helios pour l'emulateur t4, sous Linux.
 *
 * Il joue le role du PC : il amorce le noeud 0 (nboot.i, noyau, configuration)
 * puis repond aux requetes d'Helios (fichiers, console, horloge).
 * Il parle a t4 par la memoire partagee des liens (t4 -sl), comme noeud 1.
 *
 * Protocole ecrit d'apres les sources du serveur Helios-NG (Perihelion
 * Software, GPL v3) : tload.c, server.c, files.c, terminal.c, protocol.h.
 * Ce fichier suit donc la GPL v3.
 *
 * Usage : hote [-v] [-d] [-m bits] [-n reseau] [-i secondes] [-T secondes]
 *              [-H dossier] [-X tube] [-R nom] -t t4 -r racine_helios
 * /helios est racine_helios ; -H dossier : /home est ce dossier du PC, en
 * lecture et ecriture. Sans -H, pas de /home.
 * -X tube : /mouse et /keyboard, pour le serveur X (evenements lus dans ce tube nomme).
 * -R nom : nom du noeud racine dans la carte du reseau (00 par defaut).
 * -m bits : memoire de chaque noeud (2^bits octets) ; T4MEM_<n> (variable d'environnement)
 * la change pour le noeud t4 n, par exemple T4MEM_3=22 : 4 Mo pour le noeud 3 (chaque
 * noyau Helios mesure lui-meme sa memoire au demarrage).
 * Une ligne "@8" au clavier fait attendre 8 secondes.
 * L'entree standard sert de clavier ; la sortie standard sert d'ecran.
 */
#define _GNU_SOURCE
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <utime.h>

typedef uint32_t u32;
typedef uint8_t u8;

/* ---- constantes du protocole (protocol.h) ---- */
#define FG_MASK 0x00FFFFF0u
#define EC_RECOVER 0x80000000u
#define EC_ERROR 0xC0000000u
#define EG(n) ((u32)(n) << 16)
#define EG_PROTECTED EG(4)
#define EG_TIMEOUT EG(5)
#define EG_UNKNOWN EG(6)
#define EG_FNCODE EG(7)
#define EG_NAME EG(8)
#define EG_INUSE EG(0xa)
#define EG_WRONGFN EG(0xc)
#define EG_BROKEN EG(0xd)
#define EG_EXCEPTION EG(0xe)
#define EG_DELETE EG(3)
#define EG_CREATE EG(2)
#define EO_MESSAGE 0x8001u
#define EO_PORT 0x8003u
#define EO_DIRECTORY 0x8005u
#define EO_STREAM 0x8007u
#define EO_FILE 0x800cu
#define EO_NAME 0x800eu
#define EO_SERVER 0x8010u
#define T_DIR 1u
#define T_FILE 0x12u
#define T_PRIVATE 4u
#define M_DIR 0x21134BC7u
#define M_FILE 0x010343C3u
#define F_CLOSEABLE 0x20000000u
#define F_INTERACTIVE 0x00010000u
#define F_SELECTABLE 0x00008000u
#define F_MSDOS 0x00020000u
#define F_PRESERVE 0x40
static u32 SS_IOPROC; /* fixe dans main */
#define ERR(eg, eo) (EC_ERROR + SS_IOPROC + (eg) + (eo))

#define MAXDATA 64000
#define MAX_DATA 1022
#define SCH_SIZE 1024

/* ---- lien partage avec t4 ---- */
static u8 *shm, *tx_buf, *rx_buf;
static int shmid = -1, verbeux;
static u8 *rq; /* octets recus, pas encore lus */
static size_t rq_n, rq_cap, rq_o;
static pid_t fils[64];
static int nfils;

static double maintenant(void)
{
	struct timeval t;
	gettimeofday(&t, 0);
	return t.tv_sec + t.tv_usec / 1e6;
}

static void fin(int code)
{
	int i, tours;
	fflush(stdout);
	for (i = 0; i < nfils; i++)
		if (fils[i] > 0) kill(fils[i], SIGTERM);
	/* La GDS-II emulee intercepte SIGTERM et peut rester a attendre les autres noeuds,
	 * deja arretes : 2 s pour finir (elle ecrit sa derniere image), puis SIGKILL. */
	for (tours = 0; tours < 200; tours++) {
		int reste = 0;
		for (i = 0; i < nfils; i++)
			if (fils[i] > 0) {
				if (waitpid(fils[i], 0, WNOHANG) == fils[i]) fils[i] = 0;
				else reste++;
			}
		if (!reste) break;
		usleep(10000);
	}
	for (i = 0; i < nfils; i++)
		if (fils[i] > 0) { kill(fils[i], SIGKILL); waitpid(fils[i], 0, 0); }
	if (shmid >= 0) shmctl(shmid, IPC_RMID, 0);
	_exit(code);
}

static void sur_signal(int s) { (void)s; fin(130); }

static void trace(const char *f, ...)
{
	va_list a;
	if (!verbeux) return;
	va_start(a, f);
	fprintf(stderr, "[hote] ");
	vfprintf(stderr, f, a);
	fputc('\n', stderr);
	va_end(a);
}

static void verifie_t4(void)
{
	int i, st;
	for (i = 0; i < nfils; i++)
		if (fils[i] > 0 && waitpid(fils[i], &st, WNOHANG) == fils[i]) {
			fprintf(stderr, "\n[hote] le noeud t4 n° %d s'est arrete (etat %x)\n", i, st);
			fils[i] = 0;
			fin(3);
		}
}

static int lien_recoit(void)
{
	volatile uint16_t *l = (volatile uint16_t *)rx_buf;
	int n = *l;
	if (!n) return 0;
	__sync_synchronize();
	if (rq_o == rq_n) rq_o = rq_n = 0;
	if (rq_n + n > rq_cap) {
		rq_cap = (rq_n + n) * 2 + 4096;
		rq = realloc(rq, rq_cap);
	}
	memcpy(rq + rq_n, rx_buf + 2, n);
	rq_n += n;
	__sync_synchronize();
	*l = 0;
	return n;
}

static void lien_envoie(const void *p, size_t n)
{
	volatile uint16_t *l = (volatile uint16_t *)tx_buf;
	const u8 *b = p;
	unsigned long tours = 0;
	while (n) {
		size_t k = n > MAX_DATA ? MAX_DATA : n;
		while (*l) {
			if (!lien_recoit()) {
				usleep(20);
				if (++tours % 20000 == 0) verifie_t4();
			}
		}
		memcpy(tx_buf + 2, b, k);
		__sync_synchronize();
		*l = k;
		b += k;
		n -= k;
	}
}

static void lien_lit(void *p, size_t n)
{
	u8 *b = p;
	unsigned long tours = 0;
	while (n) {
		size_t k = rq_n - rq_o;
		if (!k) {
			if (!lien_recoit()) {
				usleep(20);
				if (++tours % 20000 == 0) verifie_t4();
			}
			continue;
		}
		if (k > n) k = n;
		memcpy(b, rq + rq_o, k);
		rq_o += k;
		b += k;
		n -= k;
	}
}

static u32 lit32(void) { u32 v; lien_lit(&v, 4); return v; }
static void ecrit32(u32 v) { lien_envoie(&v, 4); }

/* ---- message en cours ---- */
static struct { u32 dest, reply, fnrc; int csize, dsize; u8 flags; } M;
static u32 C[256];
static u8 D[70000];

static void repond_a(u32 port, u32 reply, u32 code, int nc, int nd, int flags)
{
	static u8 b[17 + 1024 + 70000];
	u32 h[4];
	if (!port) return;
	h[0] = (u32)nd | (u32)nc << 16 | (u32)flags << 24;
	h[1] = port;
	h[2] = reply;
	h[3] = code;
	b[0] = 2;
	memcpy(b + 1, h, 16);
	memcpy(b + 17, C, nc * 4);
	memcpy(b + 17 + nc * 4, D, nd);
	lien_envoie(b, 17 + nc * 4 + nd);
	trace("  -> port %x code %x nc %d nd %d", port, code, nc, nd);
}
static void repond(u32 code, int nc, int nd) { repond_a(M.reply, 0, code, nc, nd, 0); }

/* ---- flux ouverts ---- */
enum { LIBRE, FICHIER, REP, CONSOLE, JOURNAL, SOURIS, CLAVIER };
typedef struct {
	int genre, fd;
	u8 *ent;
	int n_ent;
	u32 ecr_reste, ecr_fait, ecr_port; /* ecriture en plusieurs messages */
	int ecr_err;
	char nom[300];
} Flux;
#define BASE_FLUX 100
#define NFLUX 2000
static Flux F[NFLUX];

/* console */
static u32 attr[5] = { 0x600, 0, 0, 4, 0 }; /* pause, break ; echo */
static u8 clav[65536];
static int clav_n, clav_fin, clav_ligne = 1;
static struct { int actif, select; u32 port, taille; double limite; } L;
static double t_fin_clavier;
static double delai_fin = 3;
static u32 port_break;
static u32 port_souris, port_clavier;
static double x_attend; /* serveur X en cours de demarrage, jusqu'a cette heure au plus */
static void x_pret(void);

/* ---- noms ---- */
static char reseau[256] = "/IO", racine[1024], maison[1024];
static char nomio[1024];
static const char *serveurs[] = { "IO", "helios", "c", "d", "console", "window", "clock", "logger", "mouse", "keyboard", "home", 0 };
static const u32 types_serv[] = { T_DIR, T_DIR, T_DIR, T_DIR, T_FILE, T_DIR, T_PRIVATE, T_FILE, T_FILE, T_FILE, T_DIR };

static int aplatit(char *s)
{
	char res[1024] = "", *p, *q, tmp[1024];
	int abs = s[0] == '/', n = 0;
	snprintf(tmp, sizeof tmp, "%s", s);
	for (p = strtok_r(tmp, "/", &q); p; p = strtok_r(0, "/", &q)) {
		if (!strcmp(p, ".")) continue;
		if (!strcmp(p, "..")) {
			char *d = strrchr(res, '/');
			if (!d) return 0;
			*d = 0;
			n--;
			continue;
		}
		strcat(res, "/");
		strcat(res, p);
		n++;
	}
	strcpy(s, abs ? res : res + (res[0] == '/'));
	return 1;
}

static int convertit_nom(void)
{
	int ctx = (int)C[0], nom = (int)C[1], suiv = (int)C[2];
	char *d = nomio;
	char *data = (char *)D;
	D[M.dsize] = 0;
	if (ctx == -1 && nom == -1) return 0;
	if (suiv < 0 || suiv > M.dsize || nom > M.dsize) return 0;
	while (data[suiv] && d < nomio + 900) *d++ = data[suiv++];
	/* suiv pointe la fin de la chaine qui le contient */
	if (nom != -1) {
		int s0 = (int)C[2];
		if ((s0 < nom && ctx < nom) || (s0 > nom && ctx > nom)) {
			*d++ = '/';
			while (data[nom] && d < nomio + 1000) *d++ = data[nom++];
		}
	}
	*d = 0;
	return aplatit(nomio);
}

/* nom Helios -> nom Linux : casse ignoree. Un nom long peut aussi designer un fichier au
 * nom court (disque recopie depuis DOS), mais seulement pour lire : avec « exact », sinon
 * frame000001.ppm ecrirait dans frame000.ppm, ou un effacement viserait un autre fichier. */
static int exact;
static void tronque83(const char *s, char *d)
{
	const char *p = strchr(s, '.');
	int n = p ? (int)(p - s) : (int)strlen(s);
	if (n > 8) n = 8;
	memcpy(d, s, n);
	d += n;
	if (p && p[1]) {
		*d++ = '.';
		for (n = 0, p++; *p && *p != '.' && n < 3; n++) *d++ = *p++;
	}
	*d = 0;
}

static int cherche(char *dir, const char *c, char *trouve, int court)
{
	DIR *d;
	struct dirent *e;
	char c8[300], p[2048];
	struct stat st;
	int ok = 0;
	snprintf(p, sizeof p, "%s/%s", dir, c);
	if (!lstat(p, &st)) { strcpy(trouve, c); return 1; }
	tronque83(c, c8);
	if (!(d = opendir(dir))) return 0;
	while ((e = readdir(d))) {
		char e8[300];
		if (!strcasecmp(e->d_name, c)) { strcpy(trouve, e->d_name); ok = 1; break; }
		if (e->d_name[0] == '.') continue;
		tronque83(e->d_name, e8);
		if (court && !ok && !strcmp(e8, e->d_name) && !strcasecmp(e8, c8)) { strcpy(trouve, e->d_name); ok = 1; }
	}
	closedir(d);
	return ok;
}

/* rend 1 si l'objet existe ; loc recoit le chemin local dans tous les cas */
static int chemin_local(const char *io, char *loc)
{
	char tmp[1024], *p, *q, t[300];
	int existe = 1;
	snprintf(tmp, sizeof tmp, "%s", io);
	p = strtok_r(tmp, "/", &q); /* nom du serveur */
	strcpy(loc, p && !strcmp(p, "home") ? maison : racine);
	while ((p = strtok_r(0, "/", &q))) {
		if (existe && cherche(loc, p, t, !exact || (q && *q))) p = t;
		else if (existe) existe = 0;
		else existe = -1; /* le repertoire manque aussi */
		strcat(loc, "/");
		strcat(loc, p);
		if (existe < 0) return -1;
	}
	return existe;
}

static int rep_ouverture(u32 type, u32 flags)
{
	C[0] = type;
	C[1] = flags;
	if (type == T_FILE) { C[2] = 0xC7; C[3] = 0; }
	else C[2] = C[3] = 0xFFFFFFFF;
	C[4] = C[5] = 0;
	return sprintf((char *)D, "%s%s%s", reseau, nomio[0] ? "/" : "", nomio) + 1;
}

static int nouveau(int genre, u32 type, u32 flags)
{
	int i;
	for (i = 0; i < NFLUX; i++)
		if (F[i].genre == LIBRE) {
			int n = rep_ouverture(type, flags);
			memset(&F[i], 0, sizeof F[i]);
			F[i].genre = genre;
			F[i].fd = -1;
			snprintf(F[i].nom, sizeof F[i].nom, "%s", nomio);
			repond_a(M.reply, BASE_FLUX + i, 0, 6, n, 0);
			return i;
		}
	repond(EC_ERROR + SS_IOPROC + EG(1) + EO_SERVER, 0, 0);
	return -1;
}

static void entree_rep(u8 *e, u32 type, const char *nom)
{
	u32 w[3] = { type, 0, (type & 15) == T_DIR ? M_DIR : M_FILE };
	memset(e, 0, 44);
	memcpy(e, w, 12);
	strncpy((char *)e + 12, nom, 31);
}

static void ajoute_ent(Flux *f, u32 type, const char *nom)
{
	f->ent = realloc(f->ent, (f->n_ent + 1) * 44);
	entree_rep(f->ent + 44 * f->n_ent++, type, nom);
}

static void infos(u32 type, const char *nom, u32 taille, u32 cre, u32 acc, u32 mod)
{
	u32 w[5] = { 0, taille, cre, acc, mod };
	entree_rep(D, type, nom);
	memcpy(D + 44, w, 20);
	repond(0, 0, 64);
}

/* ---- requetes adressees a un nom ---- */
static u32 t_debut, msdos; /* -d : fichiers texte MS-DOS (CR LF), casse les .o */

static void requete_nom(void)
{
	u32 fn = M.fnrc & FG_MASK;
	char srv[64], *p, loc[2048];
	int k, ex;
	struct stat st;
	if (!convertit_nom()) {
		trace("nom invalide");
		repond(ERR(EG_NAME, EO_MESSAGE), 0, 0);
		return;
	}
	/* /IO/helios/x adresse au port 1 : retirer le nom du processeur */
	{
		const char *io = strrchr(reseau, '/') + 1;
		size_t n = strlen(io);
		if (M.dest == 1 && !strncmp(nomio, io, n) && (nomio[n] == '/' || !nomio[n]))
			memmove(nomio, nomio + n + (nomio[n] == '/'), strlen(nomio + n + (nomio[n] == '/')) + 1);
	}
	trace("fn %x nom '%s' port %x mode %x", fn, nomio, M.dest, C[5]);
	snprintf(srv, sizeof srv, "%.60s", nomio);
	if ((p = strchr(srv, '/'))) *p = 0;
	if (!nomio[0]) k = 0;
	else for (k = 1; serveurs[k] && strcmp(serveurs[k], srv); k++) ;
	if (!serveurs[k]) { repond(ERR(EG_NAME, EO_MESSAGE), 0, 0); return; }

	if (fn == 0x90) { repond(0, 0, 0); return; }               /* Protect */
	if (fn == 0xb0) {                                          /* Refine */
		u32 a = C[5];
		memset(D, 0, 8);
		D[0] = a;
		repond(0, 0, 8);
		return;
	}
	if (k == 0) { /* le processeur hote lui-meme */
		if (fn == 0x10) {
			int i = nouveau(REP, T_DIR, F_CLOSEABLE);
			if (i >= 0) for (k = 1; serveurs[k]; k++) if (serveurs[k][0] != '-') ajoute_ent(&F[i], types_serv[k], serveurs[k]);
		} else if (fn == 0x20 || fn == 0x30) repond(0, 6, rep_ouverture(T_DIR, 0));
		else if (fn == 0x40) infos(T_DIR, "IO", 0, t_debut, t_debut, t_debut);
		else if (fn == 0x70) {
			char *d = (char *)D;
			int ctx = (int)C[0], dst = (int)C[5];
			char n[1024];
			if (ctx != -1 && d[dst] != '/') snprintf(n, sizeof n, "%s/%s", d + ctx, d + dst);
			else snprintf(n, sizeof n, "%s", d + dst);
			aplatit(n);
			snprintf(reseau, sizeof reseau, "%s", n);
			trace("l'hote s'appelle maintenant %s", reseau);
			repond(0, 0, 0);
		} else repond(ERR(EG_WRONGFN, EO_SERVER), 0, 0);
		return;
	}
	if (!strcmp(srv, "clock")) {
		u32 t = time(0);
		if (fn == 0x40) infos(T_PRIVATE, "clock", 0, t_debut, t, t);
		else if (fn == 0x30 || fn == 0x20) repond(0, 6, rep_ouverture(T_FILE, 0));
		else repond(ERR(EG_WRONGFN, EO_SERVER), 0, 0);
		return;
	}
	if (!strcmp(srv, "window") && !strcmp(nomio, "window")) {
		if (fn == 0x10) {
			int i = nouveau(REP, T_DIR, F_CLOSEABLE);
			if (i >= 0) ajoute_ent(&F[i], T_FILE, "console");
		} else if (fn == 0x20 || fn == 0x30) repond(0, 6, rep_ouverture(T_DIR, 0));
		else if (fn == 0x40) infos(T_DIR, "window", 0, t_debut, t_debut, t_debut);
		else repond(ERR(EG_WRONGFN, EO_SERVER), 0, 0);
		return;
	}
	if (!strcmp(srv, "window") || !strcmp(srv, "console") || !strcmp(srv, "logger")) {
		int j = !strcmp(srv, "logger");
		if (fn == 0x10) nouveau(j ? JOURNAL : CONSOLE, T_FILE, F_CLOSEABLE | F_INTERACTIVE | (j ? 0 : F_SELECTABLE));
		else if (fn == 0x20 || fn == 0x30) repond(0, 6, rep_ouverture(T_FILE, 0));
		else if (fn == 0x40) infos(T_FILE, "console", 0, t_debut, t_debut, t_debut);
		else if (fn == 0x60) repond(0, 0, 0);
		else repond(ERR(EG_WRONGFN, EO_SERVER), 0, 0);
		return;
	}
	if (!strcmp(srv, "mouse") || !strcmp(srv, "keyboard")) {
		x_pret(); /* souris deja ouverte et on en reparle : startx dit que X est pret */
		if (fn == 0x10) nouveau(srv[0] == 'm' ? SOURIS : CLAVIER, T_FILE, F_CLOSEABLE | F_INTERACTIVE);
		else if (fn == 0x20 || fn == 0x30) repond(0, 6, rep_ouverture(T_FILE, 0));
		else if (fn == 0x40) infos(T_FILE, srv, 0, t_debut, t_debut, t_debut);
		else repond(ERR(EG_WRONGFN, EO_SERVER), 0, 0);
		return;
	}
	/* fichiers */
	exact = fn == 0x20 || fn == 0x60 || fn == 0x70 || fn == 0xa0 || (fn == 0x10 && (C[5] & 0x702));
	ex = chemin_local(nomio, loc);
	exact = 0;
	if (ex > 0 && stat(loc, &st)) ex = 0;
	switch (fn) {
	case 0x30: /* Locate */
		if (ex <= 0) repond(ERR(EG_UNKNOWN, EO_FILE), 0, 0);
		else repond(0, 6, rep_ouverture(S_ISDIR(st.st_mode) ? T_DIR : T_FILE, 0));
		return;
	case 0x10: { /* Open */
		u32 mode = C[5];
		int i, fd, m;
		if (ex <= 0 && !(mode & 0x100)) { repond(ERR(EG_UNKNOWN, EO_FILE), 0, 0); return; }
		if (ex > 0 && (mode & 0x100) && (mode & 0x200)) { repond(ERR(EG_INUSE, EO_NAME), 0, 0); return; }
		if (ex > 0 && S_ISDIR(st.st_mode)) {
			DIR *d;
			struct dirent *e;
			if ((mode & 15) == 2) { repond(ERR(EG_PROTECTED, EO_DIRECTORY), 0, 0); return; }
			if (!(d = opendir(loc))) { repond(ERR(EG_BROKEN, EO_DIRECTORY), 0, 0); return; }
			if ((i = nouveau(REP, T_DIR, F_CLOSEABLE)) >= 0)
				while ((e = readdir(d))) {
					char q[4096];
					struct stat s2;
					snprintf(q, sizeof q, "%s/%s", loc, e->d_name);
					if (stat(q, &s2)) continue;
					ajoute_ent(&F[i], S_ISDIR(s2.st_mode) ? T_DIR : T_FILE, e->d_name);
				}
			closedir(d);
			return;
		}
		m = (mode & 3) == 3 ? O_RDWR : (mode & 3) == 2 ? O_WRONLY : O_RDONLY;
		if (mode & 0x100) m |= O_CREAT;
		if (mode & 0x400) m |= O_TRUNC;
		if ((fd = open(loc, m, 0666)) < 0) {
			trace("open %s : %s", loc, strerror(errno));
			repond(ERR(errno == ENOENT ? EG_UNKNOWN : EG_PROTECTED, EO_FILE), 0, 0);
			return;
		}
		if ((i = nouveau(FICHIER, T_FILE, F_CLOSEABLE | msdos)) >= 0) F[i].fd = fd;
		else close(fd);
		return;
	}
	case 0x20: { /* Create */
		u32 type = C[5];
		int fd;
		if ((type & 15) == T_DIR) {
			if (mkdir(loc, 0777)) repond(ERR(EG_CREATE, EO_DIRECTORY), 0, 0);
			else repond(0, 6, rep_ouverture(T_DIR, 0));
		} else if ((fd = open(loc, O_CREAT | O_TRUNC | O_WRONLY, 0666)) < 0)
			repond(ERR(EG_CREATE, EO_FILE), 0, 0);
		else { close(fd); repond(0, 6, rep_ouverture(T_FILE, 0)); }
		return;
	}
	case 0x40: { /* ObjectInfo */
		const char *b = strrchr(loc, '/') + 1;
		if (ex <= 0) { repond(ERR(EG_UNKNOWN, EO_FILE), 0, 0); return; }
		if (!strchr(nomio, '/')) b = srv;
		infos(S_ISDIR(st.st_mode) ? T_DIR : T_FILE, b, S_ISDIR(st.st_mode) ? 0 : st.st_size,
		      st.st_ctime, st.st_atime, st.st_mtime);
		return;
	}
	case 0x50: { /* ServerInfo : type, taille, utilise, unite */
		u32 w[4] = { T_DIR, 1000000000, 100000000, 512 };
		memcpy(D, w, 16);
		repond(0, 0, 16);
		return;
	}
	case 0x60: /* Delete */
		if (ex <= 0) repond(ERR(EG_UNKNOWN, EO_FILE), 0, 0);
		else if (!strchr(nomio, '/')) repond(ERR(EG_WRONGFN, EO_SERVER), 0, 0);
		else if (S_ISDIR(st.st_mode) ? rmdir(loc) : unlink(loc)) repond(ERR(EG_DELETE, EO_FILE), 0, 0);
		else repond(0, 0, 0);
		return;
	case 0x70: { /* Rename : meme prefixe reseau pour la source et la destination */
		char *d = (char *)D, src[1024], dst[1024], loc2[2048];
		int ctx = (int)C[0], nom = (int)C[1], to = (int)C[5], off;
		if (ex <= 0) { repond(ERR(EG_UNKNOWN, EO_FILE), 0, 0); return; }
		if (nom == -1) snprintf(src, sizeof src, "%s", d + ctx);
		else if (ctx != -1 && d[nom] != '/') snprintf(src, sizeof src, "%s/%s", d + ctx, d + nom);
		else snprintf(src, sizeof src, "%s", d + nom);
		if (ctx != -1 && d[to] != '/') snprintf(dst, sizeof dst, "%s/%s", d + ctx, d + to);
		else snprintf(dst, sizeof dst, "%s", d + to);
		aplatit(src);
		aplatit(dst);
		off = (int)strlen(src) - (int)strlen(nomio);
		if (off < 0 || off > (int)strlen(dst)) { repond(ERR(EG_NAME, EO_MESSAGE), 0, 0); return; }
		exact = 1;
		chemin_local(dst + off, loc2);
		exact = 0;
		trace("rename %s -> %s", loc, loc2);
		if (rename(loc, loc2)) repond(ERR(EG_WRONGFN, EO_DIRECTORY), 0, 0);
		else repond(0, 0, 0);
		return;
	}
	case 0xa0: { /* SetDate */
		struct utimbuf u;
		if (ex <= 0) { repond(ERR(EG_UNKNOWN, EO_FILE), 0, 0); return; }
		u.actime = u.modtime = C[7];
		utime(loc, &u);
		repond(0, 0, 0);
		return;
	}
	default:
		repond(ERR(EG_WRONGFN, EO_SERVER), 0, 0);
	}
}

/* recherche distribuee d'un serveur : /helios, /IO/helios, /Cluster/IO/helios */
static void recherche(void)
{
	char *d = (char *)D, *b;
	int k, n, lr;
	D[M.dsize] = 0;
	n = strlen(d);
	b = strrchr(d, '/');
	b = b ? b + 1 : d;
	lr = strlen(reseau);
	for (k = 1; serveurs[k] && strcmp(serveurs[k], b); k++) ;
	if (serveurs[k]) {
		/* ce qui precede le nom doit etre une fin du nom de reseau */
		int lp = (int)(b - d) - 1; /* sans la barre */
		if (lp > 0 && (lp > lr || strncmp(reseau + lr - lp, d, lp))) k = -1;
	} else if (n <= lr && !strcmp(reseau + lr - n, d)) k = 0;
	else k = -1;
	trace("recherche %s : %s", d, k < 0 ? "inconnu" : serveurs[k]);
	if (k < 0) { repond(ERR(EG_UNKNOWN, EO_SERVER), 0, 0); return; }
	n = k ? sprintf(d, "%s/%s", reseau, serveurs[k]) : sprintf(d, "%s", reseau);
	repond_a(M.reply, k + 1, 0, 0, n + 1, 0);
}

/* ---- console ---- */
/* T4SIMGO et T4SIMGO_TEXTE : le fichier T4SIMGO est cree quand la console
   affiche ce texte (HELIOS.SH -s : « network booted », le reseau a demarre a
   l'horloge du PC, les t4 passent alors au temps simule). */
static void simgo_guette(u8 c)
{
	static const char *texte, *fichier;
	static int pret, vu;
	FILE *f;
	if (!pret) {
		pret = 1;
		texte = getenv("T4SIMGO_TEXTE");
		fichier = getenv("T4SIMGO");
		if (!texte || !*texte || !fichier || !*fichier) texte = NULL;
	}
	if (!texte) return;
	if (c == (u8)texte[vu]) vu++;
	else vu = c == (u8)texte[0];
	if (texte[vu]) return;
	if ((f = fopen(fichier, "w")) != NULL) fclose(f);
	texte = NULL;		/* une seule fois */
}

static void ecran(const u8 *b, int n)
{
	int i;
	for (i = 0; i < n; i++) {
		if (b[i] != '\r') putchar(b[i]);
		simgo_guette(b[i]);
	}
	fflush(stdout);
}

static void console_avance(void)
{
	int n = 0, brut = attr[3] & 8;
	u32 rc = 1; /* EOD */
	static double pause;
	if (!L.actif) return;
	if (maintenant() < pause) return;
	if (clav_n && clav[0] == '@' && clav_ligne) { /* "@8" : attendre 8 s */
		u8 *p = memchr(clav, '\n', clav_n);
		if (p) {
			pause = maintenant() + atof((char *)clav + 1);
			n = p - clav + 1;
			memmove(clav, clav + n, clav_n -= n);
			return;
		}
	}
	if (clav_n) {
		if (brut) n = clav_n;
		else {
			u8 *p = memchr(clav, '\n', clav_n);
			if (p) n = p - clav + 1;
			else if (clav_fin) n = clav_n;
		}
	}
	if (n) {
		if (L.select) { L.actif = 0; repond_a(L.port, 0, 1, 0, 0, 0); return; }
		if ((u32)n > L.taille) n = L.taille;
		memcpy(D, clav, n);
		clav_ligne = clav[n - 1] == '\n';
		memmove(clav, clav + n, clav_n -= n);
		if (attr[3] & 4) ecran(D, n);
		L.actif = 0;
		repond_a(L.port, 0, rc, 0, n, 0);
	} else if (maintenant() > L.limite) {
		L.actif = 0;
		repond_a(L.port, 0, EC_RECOVER + SS_IOPROC + EG_TIMEOUT + EO_STREAM, 0, 0, 0);
	} else if (clav_fin) {
		if (!t_fin_clavier) t_fin_clavier = maintenant();
		else if (maintenant() - t_fin_clavier > delai_fin) {
			trace("clavier epuise, fin");
			fin(0);
		}
	}
}

/* ---- souris et clavier bruts, pour le serveur X (option -X TUBE) ----
 * La fenetre de l'ecran ecrit une ligne par evenement dans le tube :
 *   m X Y    pointeur en X,Y (pixels de l'ecran)
 *   b N E    bouton N (0 gauche, 1 droit, 2 milieu), E = 1 enfonce, 0 relache
 *   k C E    touche de code C (clavier PC, jeu 1), E = 1 enfoncee, 0 relachee
 *   h        recaler : le pointeur de X va en 0,0
 * Messages : ioevents.h (Helios-NG), 20 octets par evenement.
 * Le pilote mouse.d ne connait que des deplacements, et ramene a 8 tout deplacement
 * de 18 ou plus vers la droite : on avance donc par pas de 16 au plus. Ce meme defaut
 * sert a recaler : un grand saut du compteur a droite, puis un grand retour a gauche. */
static int xfd = -1;
#define XPAS 16
#define XPERIODE 0.012
#define XFILE 1024
static struct { char t; int a, b; } xq[XFILE];
static int xq_o, xq_n;
static int sx = 20000, sy = 20000, px, py; /* compteurs envoyes ; position supposee dans X */

static void x_evenement(u32 port, u32 type, u32 a, u32 b)
{
	static u32 n[3];
	struct timeval t;
	u32 w[5];
	gettimeofday(&t, 0);
	w[0] = type;
	w[1] = n[type]++;
	w[2] = (u32)((t.tv_sec - (long)t_debut) * 100 + t.tv_usec / 10000);
	w[3] = a;
	w[4] = b;
	memcpy(D, w, 20);
	repond_a(port, 0, 0, 0, 20, F_PRESERVE);
}

static void x_souris(u32 bouton) { x_evenement(port_souris, 1, (sx & 0xffff) | (u32)sy << 16, bouton); }

/* Le serveur X ouvre la souris avant d'avoir fini de s'initialiser, et un evenement recu
 * alors peut bloquer ses entrees pour de bon. On ne lui envoie donc rien avant que startx
 * dise que X est pret (il fait « ls /IO/mouse »), ou 60 s. Ensuite : recaler, puis
 * aller ou est le pointeur du PC. */
static int vx, vy;
static void x_pret(void)
{
	if (!x_attend) return;
	x_attend = 0;
	xq_o = 0;
	xq[0].t = 'h';
	xq[1].t = 'm'; xq[1].a = vx; xq[1].b = vy;
	xq_n = 2;
}

/* Le serveur X double la part d'un deplacement au-dela de 4 (acceleration 2, seuil 4 ;
 * « xset m » n'y change rien) : rend le pas n a envoyer pour avancer de d ou un peu moins,
 * et dans *fait l'avance obtenue. */
static int x_pas(int d, int max, int *fait)
{
	int a = abs(d), n = a <= 4 ? a : (a + 4) / 2;
	if (n > max) n = max;
	a = n <= 4 ? n : 2 * n - 4;
	*fait = d < 0 ? -a : a;
	return d < 0 ? -n : n;
}

static void x_lit(void)
{
	static char b[4096];
	static int nb;
	char *fin_l;
	int n = read(xfd, b + nb, sizeof b - 1 - nb);
	if (n <= 0) return;
	b[nb += n] = 0;
	while ((fin_l = strchr(b, '\n'))) {
		char t = b[0];
		int u = 0, v = 0;
		*fin_l = 0;
		sscanf(b + 1, "%d %d", &u, &v);
		if (t == 'm') { vx = u; vy = v; }
		if (strchr("mbkh", t) && t) {
			int d = (xq_n + XFILE - 1) % XFILE;
			/* deux positions de suite : garder la derniere */
			if (t == 'm' && xq_n != xq_o && xq[d].t == 'm') { xq[d].a = u; xq[d].b = v; }
			else if ((xq_n + 1) % XFILE != xq_o) {
				xq[xq_n].t = t; xq[xq_n].a = u; xq[xq_n].b = v;
				xq_n = (xq_n + 1) % XFILE;
			}
		}
		nb -= fin_l + 1 - b;
		memmove(b, fin_l + 1, nb + 1);
	}
	if (nb >= (int)sizeof b - 1) nb = 0;
}

static void x_avance(void)
{
	static double suivant;
	static int recale;
	double t;
	int a, b;
	if (xfd < 0) return;
	x_lit();
	t = maintenant();
	if (x_attend) {
		if (t < x_attend) { xq_o = xq_n = 0; return; }
		x_pret();
	}
	if (xq_o == xq_n || t < suivant) return;
	a = xq[xq_o].a;
	b = xq[xq_o].b;
	switch (xq[xq_o].t) {
	case 'k':
		if (port_clavier && a > 0 && a < 0x80) x_evenement(port_clavier, 2, a, b ? 2 : 1);
		break;
	case 'b':
		if (port_souris && a >= 0 && a < 3) x_souris(1u << a | (b ? 0 : 0x8000));
		break;
	case 'h':
		if (!port_souris) break;
		if (!recale) { sx = 20000; sy = 20000; }
		else { sx = 16000; sy = 16000; px = py = 0; }
		x_souris(0);
		suivant = t + 5 * XPERIODE;
		recale = !recale;
		if (recale) return;
		break;
	case 'm':
		if (!port_souris) break;
		a = a < 0 ? 0 : a > 4095 ? 4095 : a;
		b = b < 0 ? 0 : b > 4095 ? 4095 : b;
		if (a != px || b != py) {
			int fx, fy;
			sx += x_pas(a - px, a > px ? XPAS : 4096, &fx);
			sy += x_pas(b - py, 4096, &fy);
			px += fx;
			py += fy;
			x_souris(0);
			suivant = t + XPERIODE;
		}
		if (a != px || b != py) return; /* pas encore arrive */
		break;
	}
	xq_o = (xq_o + 1) % XFILE;
}

/* ---- requetes adressees a un flux ouvert ---- */
static void ecrit_flux(Flux *f, const u8 *b, int n)
{
	if (f->genre == FICHIER) {
		if (write(f->fd, b, n) != n) f->ecr_err = 1;
	} else if (f->genre == JOURNAL) {
		fprintf(stderr, "%.*s", n, b);
	} else ecran(b, n);
}

static void ferme(Flux *f)
{
	if (f->fd >= 0) close(f->fd);
	free(f->ent);
	memset(f, 0, sizeof *f);
}

static void requete_flux(Flux *f)
{
	u32 fn = M.fnrc & FG_MASK;
	if (f->ecr_reste && fn != 0x1020 && fn != 0x1050) { /* suite d'une ecriture */
		ecrit_flux(f, D, M.dsize);
		f->ecr_fait += M.dsize;
		f->ecr_reste = (u32)M.dsize >= f->ecr_reste ? 0 : f->ecr_reste - M.dsize;
		if (!f->ecr_reste) {
			if (f->ecr_err) repond_a(f->ecr_port, 0, ERR(EG(1), EO_FILE), 0, 0, 0);
			else { C[0] = f->ecr_fait; repond_a(f->ecr_port, 0, 0, 1, 0, 0); }
		}
		return;
	}
	trace("fn %x flux '%s' %x %x %x nd %d", fn, f->nom, C[0], C[1], C[2], M.dsize);
	switch (fn) {
	case 0x1010: { /* Read : position, taille, delai */
		u32 pos = C[0], n = C[1], fait = 0, seq = 0;
		if (f->genre == CONSOLE) {
			if (!n) { repond(1, 0, 0); return; }
			if (L.actif) trace("deux lectures de console en meme temps !");
			L.actif = 1;
			L.select = 0;
			L.port = M.reply;
			L.taille = n > 255 ? 255 : n;
			L.limite = C[2] == 0xFFFFFFFF ? 1e18 : maintenant() + C[2] / 1e6;
			console_avance();
			return;
		}
		if (f->genre == JOURNAL) { repond(2, 0, 0); return; }
		if (f->genre == REP) {
			u32 tot = f->n_ent * 44, k;
			if (pos >= tot) { repond(2, 0, 0); return; }
			k = tot - pos;
			if (n > MAXDATA) n = MAXDATA;
			if (k > n) k = n;
			memcpy(D, f->ent + pos, k);
			repond(k < n ? 2 : 1, 0, k);
			return;
		}
		for (;;) {
			u32 k = n - fait > MAXDATA ? MAXDATA : n - fait;
			ssize_t r = pread(f->fd, D, k, pos);
			int eof;
			if (r < 0) { repond(ERR(EG_BROKEN, EO_FILE), 0, 0); return; }
			fait += r;
			pos += r;
			eof = (u32)r < k;
			repond_a(M.reply, 0, seq + (eof ? 2 : fait == n ? 1 : 0), 0, r,
			         eof || fait == n ? 0 : F_PRESERVE);
			seq += 16;
			if (eof || fait == n) return;
		}
	}
	case 0x1020: { /* Write : position, taille, delai */
		u32 pos = C[0], n = C[1];
		if (f->genre == REP) { repond(ERR(EG_WRONGFN, EO_SERVER), 0, 0); return; }
		if (f->genre == FICHIER && lseek(f->fd, pos, SEEK_SET) < 0) { repond(ERR(EG_BROKEN, EO_FILE), 0, 0); return; }
		f->ecr_err = 0;
		if (M.dsize || !n) {
			ecrit_flux(f, D, M.dsize);
			C[0] = M.dsize;
			if (f->ecr_err) repond(ERR(EG(1), EO_FILE), 0, 0);
			else repond(0, 1, 0);
			return;
		}
		f->ecr_reste = n;
		f->ecr_fait = 0;
		f->ecr_port = M.reply;
		C[0] = f->genre == CONSOLE && n < MAXDATA ? n : MAXDATA;
		C[1] = MAXDATA;
		repond_a(M.reply, 0, 1, 2, 0, F_PRESERVE);
		return;
	}
	case 0x1030: { /* GetSize */
		struct stat st;
		if (f->genre == REP) C[0] = f->n_ent * 44;
		else if (f->genre == FICHIER && !fstat(f->fd, &st)) C[0] = st.st_size;
		else C[0] = 0x7FFFFFFF;
		repond(0, 1, 0);
		return;
	}
	case 0x1050: /* Close */
		if (f->genre == SOURIS) port_souris = 0;
		if (f->genre == CLAVIER) port_clavier = 0;
		repond(0, 0, 0);
		ferme(f);
		return;
	case 0x1060: { /* Seek : position, mode, nouvelle position */
		struct stat st;
		int v = (int)C[2];
		if (f->genre != FICHIER || C[1] > 2) { repond(ERR(EG_WRONGFN, EO_SERVER), 0, 0); return; }
		if (C[1] == 1) v += C[0];
		if (C[1] == 2) { fstat(f->fd, &st); v += st.st_size; }
		if (v < 0) { repond(ERR(EG_BROKEN, EO_FILE), 0, 0); return; }
		C[0] = v;
		repond(0, 1, 0);
		return;
	}
	case 0x1070: { /* GetAttr : Min = lignes, Time = colonnes (attrib.h) */
		struct winsize ws;
		u32 lignes = 25, colonnes = 80;	/* sans terminal : 80 x 25 */
		if (f->genre != CONSOLE) { memset(D, 0, 20); repond(0, 0, 20); return; }
		if (ioctl(1, TIOCGWINSZ, &ws) == 0 && ws.ws_row > 0 && ws.ws_col > 0) {
			lignes = ws.ws_row < 0x7fff ? ws.ws_row : 0x7fff;
			colonnes = ws.ws_col < 0x7fff ? ws.ws_col : 0x7fff;
		}
		attr[4] = lignes | colonnes << 16;
		memcpy(D, attr, 20);
		repond(0, 0, 20);
		return;
	}
	case 0x1080: /* SetAttr */
		if (f->genre == CONSOLE && M.dsize >= 16) memcpy(attr, D, 16);
		repond(0, 0, 0);
		return;
	case 0x1090: { /* EnableEvents : souris, clavier brut, ou Ctrl-C */
		if (f->genre == SOURIS || f->genre == CLAVIER) {
			C[0] &= f->genre == SOURIS ? 1 : 2;
			*(f->genre == SOURIS ? &port_souris : &port_clavier) = C[0] ? M.reply : 0;
			if (f->genre == SOURIS && C[0]) x_attend = maintenant() + 60;
			repond_a(M.reply, 0, 0, 1, 0, C[0] ? F_PRESERVE : 0);
			return;
		}
		u32 vieux = port_break;
		C[0] &= 4;
		port_break = C[0] ? M.reply : 0;
		repond_a(M.reply, 0, 0, 1, 0, C[0] ? F_PRESERVE : 0);
		if (vieux && vieux != port_break) repond_a(vieux, 0, EC_ERROR + 0x01000000 + EG_EXCEPTION + 5, 0, 0, 0);
		return;
	}
	case 0x10a0: case 0x10b0:
		return;
	case 0x10c0: /* Select */
		if (f->genre != CONSOLE || (M.fnrc & 3) == 2) { repond(M.fnrc & 3, 0, 0); return; }
		L.actif = L.select = 1;
		L.port = M.reply;
		L.limite = 1e18;
		console_avance();
		return;
	default:
		repond(ERR(EG_FNCODE, EO_MESSAGE), 0, 0);
	}
}

/* ---- amorcage ---- */
static u8 *charge(const char *nom, size_t *n)
{
	char p[2048];
	FILE *f;
	struct stat st;
	u8 *b;
	snprintf(p, sizeof p, "%s/%s", racine, nom);
	if (!(f = fopen(p, "rb")) || fstat(fileno(f), &st)) { perror(p); fin(2); }
	b = malloc(st.st_size);
	*n = fread(b, 1, st.st_size, f);
	fclose(f);
	return b;
}

static const char *nom_racine = "00"; /* -R : comme root_processor dans host.con */

static void amorce(u32 memoire)
{
	size_t n;
	u8 *b = charge("lib/nboot.i", &n), o;
	u32 h[3], conf[80];
	char *q;
	memcpy(h, b, 12);
	if (h[0] != 0x12345678 || h[2] > 255 || h[2] + 12 > n) { fprintf(stderr, "nboot.i inattendu\n"); fin(2); }
	b[11] = h[2]; /* l'octet de longueur, juste avant le code : un seul paquet */
	lien_envoie(b + 11, 1 + h[2]);
	o = 4;
	lien_envoie(&o, 1);
	b = charge("lib/nucleus", &n);
	lien_envoie(b, n);
	trace("noyau envoye, %zu octets", n);
	memset(conf, 0, sizeof conf);
	conf[0] = 1024;
	conf[1] = 1;
	conf[2] = 0x80001000;
	conf[3] = n;
	conf[4] = time(0);
	conf[6] = memoire;
	conf[7] = 1; /* noeud racine */
	conf[11] = 4;
	conf[12] = 0x00030270; /* lien 0 : parent, hote, debug, intelligent, actif */
	conf[13] = 0x01060000;
	conf[14] = 0x02060000;
	conf[15] = 0x03060000;
	q = (char *)&conf[16];
	conf[9] = (16 - 9) * 4;                /* deplacements relatifs */
	n = (strlen(nom_racine) + 1 + 4) & ~3u; /* "/nom", complete a un mot */
	memset(q, 0, n);
	sprintf(q, "/%s", nom_racine);
	conf[10] = (16 - 10) * 4 + n;
	strcpy(q + n, reseau);
	n += 64 + strlen(reseau) + 1;
	ecrit32(n);
	lien_envoie(conf, n);
	trace("configuration envoyee, %zu octets", n);
}

/* Memoire du noeud t4 n en bits : T4MEM_<n> si elle est donnee, sinon -m. */
static const char *bits_noeud(int n, const char *bits)
{
	char v[24];
	const char *e;
	sprintf(v, "T4MEM_%d", n);
	e = getenv(v);
	return e && atoi(e) >= 16 && atoi(e) <= 30 ? e : bits;
}

static void lance_t4(const char *t4, int nx, const char *bits)
{
	int i;
	for (i = 0; i <= nx; i++) {
		char id[8];
		const char *b = bits_noeud(i, bits);
		if (i == 1) continue; /* le noeud 1, c'est nous */
		sprintf(id, "%d", i);
		if (!(fils[nfils] = fork())) {
			int z = open("/dev/null", O_RDONLY);
			dup2(z, 0);
			dup2(2, 1);
			execl(t4, "t4", "-s8", "-sl", "-sm", b, "-sn", id, (char *)0);
			perror(t4);
			_exit(1);
		}
		nfils++;
	}
}

/* Les NCU emules (src/ncu) : ils remplissent la fin de la memoire partagee, puis ecrivent
 * leur nombre magique ; les t4 ne demarrent qu'ensuite. */
static void lance_ncu(const char *ncu, const char *net, const char *cablage, volatile u32 *magie)
{
	int i;
	if (!cablage) { fprintf(stderr, "-N demande -C fichier_de_cablage\n"); fin(2); }
	setenv("T4NCU", "1", 1);
	if (!(fils[nfils] = fork())) {
		if (verbeux || getenv("NCUJOURNAL")) execl(ncu, "ncu", "-v", net, cablage, (char *)0);
		else execl(ncu, "ncu", net, cablage, (char *)0);
		perror(ncu);
		_exit(1);
	}
	nfils++;
	for (i = 0; *magie != 0x4E435531u; i++) {
		if (i > 5000 || waitpid(fils[nfils - 1], 0, WNOHANG)) { fprintf(stderr, "[hote] les NCU emules ne demarrent pas\n"); fin(2); }
		usleep(1000);
	}
}

static u32 sonde;

int main(int ac, char **av)
{
	const char *t4 = "t4/t4", *net = "un.net", *bits = "22", *ncu = 0, *cablage = 0;
	int o, nx = 0;
	double t_max = 1e18, debut;
	size_t taille;
	FILE *f;
	char lig[256];
	SS_IOPROC = 0x0A000000;
	while ((o = getopt(ac, av, "dvm:n:i:T:t:r:H:X:R:N:C:")) != -1) switch (o) {
	case 'v': verbeux = 1; break;
	case 'd': msdos = F_MSDOS; break;
	case 'm': bits = optarg; break;
	case 'n': net = optarg; break;
	case 'i': delai_fin = atof(optarg); break;
	case 'T': t_max = atof(optarg); break;
	case 't': t4 = optarg; break;
	case 'r': if (!realpath(optarg, racine)) { perror(optarg); return 2; } break;
	case 'N': ncu = optarg; break;
	case 'C': cablage = optarg; break;
	case 'R': if (strlen(optarg) > 30) return 2; nom_racine = optarg; break;
	case 'X': if ((xfd = open(optarg, O_RDWR | O_NONBLOCK)) < 0) { perror(optarg); return 2; } break;
	case 'H': if (!*optarg) maison[0] = 0; else if (!realpath(optarg, maison)) { perror(optarg); return 2; } break;
	default: return 2;
	}
	if (!racine[0]) { fprintf(stderr, "il manque -r racine_helios\n"); return 2; }
	if (!maison[0]) serveurs[10] = 0; /* pas de /home */
	if (xfd < 0) { serveurs[8] = serveurs[9] = "-"; } /* sans -X : ni souris ni clavier bruts */
	if (!(f = fopen(net, "r"))) { perror(net); return 2; }
	while (fgets(lig, sizeof lig, f)) if (isdigit((u8)lig[0]) && atoi(lig) > nx) nx = atoi(lig);
	fclose(f);
	setenv("SPYNET", net, 1);
	sprintf(lig, "%d", nx);
	setenv("T4NOEUDS", lig, 1);
	taille = 8 * SCH_SIZE * (1 + nx) + 4096 + (ncu ? 4096 : 0);
	shmid = shmget(ftok(net, 1984), taille, 0600 | IPC_CREAT | IPC_EXCL);
	if (shmid < 0) { perror("shmget (une autre emulation utilise-t-elle ce reseau ?)"); return 2; }
	shm = shmat(shmid, 0, 0);
	memset(shm, 0, taille);
	rx_buf = shm + 1 * 8 * SCH_SIZE + 4 * SCH_SIZE; /* entree du lien 0 du noeud 1 */
	tx_buf = shm + 0 * 8 * SCH_SIZE + 4 * SCH_SIZE; /* entree du lien 0 du noeud 0 */
	signal(SIGINT, sur_signal);
	signal(SIGTERM, sur_signal);
	signal(SIGPIPE, sur_signal);
	signal(SIGHUP, sur_signal);
	t_debut = time(0);
	debut = maintenant();
	if (ncu) lance_ncu(ncu, net, cablage, (volatile u32 *)(shm + taille - 4096));
	lance_t4(t4, nx, bits);
	amorce(1u << atoi(bits_noeud(0, bits)));

	for (;;) {
		u8 p;
		if (maintenant() - debut > t_max) { fprintf(stderr, "\n[hote] temps limite atteint\n"); fin(4); }
		if (rq_o == rq_n && !lien_recoit()) {
			struct pollfd pf = { 0, POLLIN, 0 };
			static int tours;
			if (!clav_fin && clav_n < (int)sizeof clav / 2 && poll(&pf, 1, 0) > 0) {
				int n = read(0, clav + clav_n, sizeof clav - clav_n);
				if (n <= 0) clav_fin = 1;
				else clav_n += n;
			}
			console_avance();
			x_avance();
			usleep(50);
			if (++tours % 10000 == 0) verifie_t4();
			continue;
		}
		lien_lit(&p, 1);
		if (p == 0xF0) { /* synchronisation */
			u8 r[11];
			u32 w[3] = { 0xf0f0f0f0, 0x100, 1 };
			lien_lit(r, 11);
			trace("synchronisation recue");
			if (r[5]) lien_envoie(w, 12); /* octet 2 du 2e mot : reponse demandee */
			continue;
		}
		/* Sonde d'Helios apres 30 s de silence : il ecrit un mot, puis le relit et attend
		 * son inverse (9E9E9E9E, « Alive ») ; sinon, 30 s plus tard, le lien est declare mort. */
		if (p == 0) { lit32(); sonde = lit32(); continue; }
		if (p == 1) { lit32(); ecrit32(~sonde); trace("sonde du lien : vivant"); continue; }
		if (p != 2) { if (p > 7 && p != 0x7f) trace("octet inattendu %x", p); continue; }
		{
			u32 h[4], fg;
			lien_lit(h, 16);
			M.dsize = h[0] & 0xffff;
			M.csize = h[0] >> 16 & 255;
			M.flags = h[0] >> 24;
			M.dest = h[1];
			M.reply = h[2];
			M.fnrc = h[3];
			lien_lit(C, M.csize * 4);
			lien_lit(D, M.dsize);
			if (M.fnrc == 0x22222222) { fprintf(stderr, "%.*s", M.dsize, D); continue; }
			fg = M.fnrc & FG_MASK;
			if (fg == 0x1FF0 || fg == 0x2FF0) { trace("arret demande par Helios"); fin(0); }
			if (M.fnrc & 0x80000000) { trace("erreur recue %x pour %x", M.fnrc, M.dest); continue; }
			if (M.dest >= BASE_FLUX && M.dest < BASE_FLUX + NFLUX && F[M.dest - BASE_FLUX].genre)
				requete_flux(&F[M.dest - BASE_FLUX]);
			else if (fg == 0x2010) recherche();
			else if (M.dest >= 1 && M.dest <= 11 && fg >= 0x10 && fg <= 0xc0) requete_nom();
			else { trace("port %x fn %x inconnu", M.dest, M.fnrc); repond(ERR(EG_UNKNOWN, EO_PORT), 0, 0); }
		}
	}
}
