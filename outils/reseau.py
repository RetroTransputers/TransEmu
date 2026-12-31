# reseau.py FICHIER.dsc : reseaux du MC2 complet pour TransEmu, ecrits dans le dossier courant :
#   mc2.net et mc2.rm       cablage fixe (liens directs entre t4)
#   mc2ncu.net, mc2ncu.ncu et mc2ncu.rm   les memes noeuds, relies par les NCU emules
#   mc2cfg.rm               la meme carte sans pa_c.d, quand ncmcfg configure le NCM avant
# Fait pour un MC2/32-2 (32 noeuds de grille, VPU 1100-1300, GDS-II 1400), ex. doom3x10.dsc.
# Licence MIT (fichier LICENSE).
import re,sys,os
proc=[];liens=[]
for l in open(sys.argv[1],encoding='latin1'):
    m=re.match(r'PROCESSOR (\d+) (\d+)',l)
    if m: proc.append(int(m[2]))
    m=re.match(r'LINK (\d+) (\d), (\d+) (\d)',l)
    if m: liens.append(tuple(map(int,m.groups())))
# 10000 = racine (B004), noeud t4 0 ; 10002 = USER2, laisse de cote ; noeud t4 1 = le PC
# la racine garde son lien 0 pour le PC : elle rejoint 1100 par son lien 1
ordre=[10000]+[p for p in proc if p<10000]
num={p:(0 if i==0 else i+1) for i,p in enumerate(ordre)}
nom={p:('b004' if p==10000 else 'gds2' if p==1400 else '%02d'%p) for p in ordre}
L={p:[None]*4 for p in ordre}
for a,la,b,lb in liens:
    if 10002 in(a,b): continue
    if a==10000: la=1
    assert L[a][la] is None and L[b][lb] is None
    L[a][la]=(b,lb);L[b][lb]=(a,la)
with open('mc2.net','w') as f:
    f.write('link SHM\n0 1-0 '+' '.join('%d-%d'%(num[x[0]],x[1]) if x else '-' for x in L[10000][1:])+'\n1 0-0 - - -\n')
    for p in ordre[1:]: f.write('%d '%num[p]+' '.join('%d-%d'%(num[x[0]],x[1]) if x else '-' for x in L[p])+'\n')
with open('mc2.rm','w') as f:
    f.write('network /Cluster {\n\treset { driver; ; null_ra.d }\n\n')
    for p in ordre:
        c=['~'+nom[x[0]] if x else '' for x in L[p]]
        if p==10000: c[0]='~IO'
        f.write('\tprocessor %s\t{ %s;%s }\n'%(nom[p],', '.join(c),' memory 2097152;' if p==1400 else ''))
    f.write('\tprocessor IO\t{ ~b004; IO; }\n}\n')
print(len(ordre),'transputers ; GDS-II = noeud t4',num[1400],'nom',nom[1400],'; 1100',nom[1100])

# ---- avec les NCU emules : plus de cablage fixe, sauf racine - PC ----
# B004 : lien 0 = PC, lien 2 = USER 1 (reset par le port de sous-systeme), lien 3 = ConfigIn
with open('mc2ncu.net','w') as f:
    f.write('link SHM\n0 1-0 - - -\n1 0-0 - - -\n'+''.join('%d - - - -\n'%num[p] for p in ordre[1:]))
with open('mc2ncu.ncu','w') as f:
    f.write('# cablage des NCU : noeuds t4 (voir mc2ncu.net) aux canaux du NCM\nconfigin 0 3\nuser 1 0 2 sys\n'+''.join('proc %d %d\n'%(p,num[p]) for p in ordre[1:]))
def carte(nomf,tete,config):
    L2={p:list(L[p]) for p in ordre}
    pr=next(l for l in L[10000][1:] if l)            # premier processeur : lien 2 de la racine
    L2[10000]=[None,None,pr,None]
    with open(nomf,'w') as f:
        f.write('network /Cluster {\n\treset { driver; ; %s }\n\n'%tete)
        f.write('\tprocessor b004\t{ ~IO, , ~%s,; System; }\n\tprocessor IO\t{ ~b004; IO; }\n'%nom[pr[0]])
        if config: f.write('\t{\n\tconfigure { driver; %s; pa_c.d }\n'%config)
        for p in ordre[1:]:
            c=['~'+nom[x[0]] if x else '' for x in L2[p]]
            a=(' memory 2097152;' if p==1400 else '')+(' attrib pin=1400;' if config and p==1400 else '')
            f.write('\tprocessor %s\t{ %s;%s }\n'%(nom[p],', '.join(c),a))
        if config: f.write('\t}\n')
        f.write('}\n')
carte('mc2ncu.rm','pa_ra.d','inmos:MC2/32-2')   # HELIOS.SH -ncu : Helios demande son reseau au NCM (pa_c.d)
carte('mc2cfg.rm','pa_ra.d','')                 # apres ncmcfg (exemples/ncu/n3.initrc)
