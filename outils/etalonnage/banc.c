/* banc.c : petit banc d'essai pour etalonner l'emulateur (temps en ms). Licence MIT (fichier LICENSE). */
#include <stdio.h>
#include <sys/time.h>
#include <string.h>

#include <time.h>
static long ms (void)
{
    return (long) clock () * 1000L / CLK_TCK;
}

static int tab[16384];
static int dst[16384];
static float fv[1024];

int main (void)
{
    long t0, t;
    int i, j, s;
    float f;

    t0 = ms ();
    s = 0;
    for (i = 0; i < 1000000; i++)
        s += i ^ (s >> 3);
    t = ms ();
    printf ("BANC entiers  %ld ms (s=%d)\n", t - t0, s);

    t0 = ms ();
    for (j = 0; j < 20; j++)
        for (i = 0; i < 16384; i++)
            dst[i] = tab[i] + j;
    t = ms ();
    printf ("BANC memoire  %ld ms\n", t - t0);

    t0 = ms ();
    for (j = 0; j < 100; j++)
        memcpy (dst, tab, sizeof tab);
    t = ms ();
    printf ("BANC memcpy   %ld ms (6.5 Mo)\n", t - t0);

    t0 = ms ();
    f = 0.0f;
    for (j = 0; j < 200; j++)
        for (i = 0; i < 1024; i++)
            f = f * 0.999f + fv[i] * 1.5f;
    t = ms ();
    printf ("BANC flottant %ld ms (f=%d)\n", t - t0, (int) f);
    return 0;
}
