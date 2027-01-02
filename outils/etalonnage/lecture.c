/* lecture.c : temps de lecture de blocs d'un fichier (comme DOOM lit ses
   lumps dans le WAD) : lecture FICHIER [NOMBRE [TAILLE]], par defaut 100
   blocs de 2048 octets a des positions variees, par fopen, fseek et fread
   comme W_ReadLump. Licence MIT (fichier LICENSE). */
#include <stdio.h>
#include <stdlib.h>
#include <sys/time.h>
#include <time.h>

static char buf[65536];

static double now (void)
{
    struct timeval tv;
    tv.tv_sec = 0; tv.tv_usec = 0;
    gettimeofday (&tv, NULL);
    return tv.tv_sec + tv.tv_usec / 1e6;
}

int main (int argc, char **argv)
{
    clock_t c;
    double t0, t1;
    long taille, fin, pos, graine = 12345;
    FILE *f;
    int i, n;

    if (argc < 2) {
        fprintf (stderr, "lecture FICHIER [NOMBRE [TAILLE]]\n");
        return 2;
    }
    n = argc > 2 ? atoi (argv[2]) : 100;
    taille = argc > 3 ? atol (argv[3]) : 2048;
    if (n < 1 || taille < 1 || taille > (long) sizeof buf) {
        fprintf (stderr, "lecture : NOMBRE >= 1, TAILLE de 1 a %ld\n", (long) sizeof buf);
        return 2;
    }
    f = fopen (argv[1], "rb");
    if (f == NULL) {
        fprintf (stderr, "lecture : impossible d'ouvrir %s\n", argv[1]);
        return 1;
    }
    fseek (f, 0L, SEEK_END);
    fin = ftell (f);
    if (fin < taille) {
        fprintf (stderr, "lecture : %s fait moins de %ld octets\n", argv[1], taille);
        return 1;
    }
    c = clock ();
    while (clock () < c + 150)          /* gettimeofday est faux la premiere seconde */
        ;
    t0 = now ();
    for (i = 0; i < n; i++) {
        graine = (graine * 1103515245L + 12345L) & 0x7fffffffL;
        pos = (graine >> 4) % (fin - taille + 1);
        if (fseek (f, pos, SEEK_SET) != 0
            || fread (buf, 1, (size_t) taille, f) != (size_t) taille) {
            fprintf (stderr, "lecture : erreur au bloc %d\n", i);
            return 1;
        }
    }
    t1 = now ();
    fclose (f);
    printf ("LECTURE %s : %d blocs de %ld octets en %.3f s, %.1f ms par bloc, %.0f Ko/s\n",
            argv[1], n, taille, t1 - t0, 1000.0 * (t1 - t0) / n,
            n * taille / 1024.0 / (t1 - t0));
    return 0;
}
