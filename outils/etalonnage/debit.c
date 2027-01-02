/* debit.c : debit d'ecriture vers l'hote (fichier de 1 Mo). Licence MIT (fichier LICENSE). */
#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>
static char buf[16384];
static double now (void)
{
    struct timeval tv;
    tv.tv_sec = 0; tv.tv_usec = 0;
    gettimeofday (&tv, NULL);
    return tv.tv_sec + tv.tv_usec / 1e6;
}
int main (void)
{
    clock_t c;
    double t0, t1;
    FILE *f;
    int i;
    c = clock ();
    while (clock () < c + 150)      /* gettimeofday est faux la premiere seconde */
        ;
    f = fopen ("debit.tmp", "wb");
    if (f == NULL) {
        fprintf (stderr, "debit : impossible d'ecrire debit.tmp\n");
        return 1;
    }
    t0 = now ();
    for (i = 0; i < 64; i++)
        fwrite (buf, 1, sizeof buf, f);
    fclose (f);
    t1 = now ();
    printf ("DEBIT 1 Mo en %.3f s : %.0f Ko/s\n", t1 - t0, 1024.0 / (t1 - t0));
    return 0;
}
