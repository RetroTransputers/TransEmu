/* vitlien : debit d'un lien nu sous Helios. vitlien e|r lien [Ko]. Licence MIT (fichier LICENSE). */
#include <stdio.h>
#include <stdlib.h>
#include <helios.h>
#include <link.h>
#include <time.h>
#include "ncmlink.h"
#include "link_hel.h"
#define BLOC 16384
int main(int ac, char **av)
{
    ncm_link l;
    static char b[BLOC];
    int ko = ac > 3 ? atoi(av[3]) : 1024, n = ko * 1024 / BLOC, i, k = 0;
    long t;
    if (ac < 3 || link_hel_init(&l, atoi(av[2]))) return 1;
    if (av[1][0] == 'r') {
        for (i = 0; i <= n; i++) k |= LinkIn(BLOC, (word)atoi(av[2]), b, 60000000L);
        return k != 0;
    }
    k = LinkOut(BLOC, (word)atoi(av[2]), b, 60000000L);     /* rendez-vous */
    t = (long)clock();
    for (i = 0; i < n; i++) k |= LinkOut(BLOC, (word)atoi(av[2]), b, 60000000L);
    t = (long)clock() - t;
    printf("lien %s : %d Ko en %ld/%d s, %ld Ko/s%s\n", av[2], ko, t, (int)CLK_TCK,
           t ? (long)ko * CLK_TCK / t : 0L, k ? " ERREUR" : "");
    return 0;
}
