/* inactif.c : ecrit dans un fichier, attend N s sans rien faire, puis reecrit. Licence MIT (fichier LICENSE). */
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
int main (int argc, char **argv)
{
    FILE *f;
    clock_t c;
    int attente = argc > 1 ? atoi (argv[1]) : 60;
    f = fopen ("inactif.tmp", "w");
    fprintf (f, "un\n"); fflush (f);
    printf ("INACTIF ecrit, attente %d s\n", attente);
    c = clock ();
    while (clock () < c + attente * CLK_TCK)
        ;
    fprintf (f, "deux\n"); fflush (f);
    printf ("INACTIF reecrit apres %d s\n", attente);
    fclose (f);
    printf ("INACTIF fini\n");
    return 0;
}
