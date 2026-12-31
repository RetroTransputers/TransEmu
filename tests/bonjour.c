/* bonjour.c : essai de make check, compile sous Helios par Helios C 2.08.
   Licence MIT (fichier LICENSE). */
#include <stdio.h>

int main (void)
{
    double x = 1.0;
    int i;

    for (i = 0; i < 10; i++)
        x = x * 1.5;            /* calcul flottant : instructions FPU du T800 */
    printf ("BONJOUR %d\n", (int) (x * 1000.0));
    return 0;
}
