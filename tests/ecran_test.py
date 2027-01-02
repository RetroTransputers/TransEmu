#!/usr/bin/env python3
"""tests/ecran_test.py : calculs de la fenetre outils/ecran.py (agrandissement,
position de la souris), sans tkinter. Licence MIT (fichier LICENSE)."""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "outils"))
import ecran  # noqa: E402

E = 0


def egal(nom, vu, attendu):
    global E
    if vu != attendu:
        print("ECHEC %s : %r au lieu de %r" % (nom, vu, attendu))
        E += 1


egal("zoom 640x480 dans 640x480", ecran.zoom_pour(640, 480, 640, 480), 1)
egal("zoom 640x480 dans 1300x1000", ecran.zoom_pour(1300, 1000, 640, 480), 2)
egal("zoom 640x480 dans 2000x1000 (hauteur)", ecran.zoom_pour(2000, 1000, 640, 480), 2)
egal("zoom fenetre plus petite que l'image", ecran.zoom_pour(300, 200, 640, 480), 1)
egal("depart ecran 4K", ecran.zoom_depart(3840, 2160, 640, 480), 3)
egal("depart ecran 1920x1080", ecran.zoom_depart(1920, 1080, 640, 480), 1)
egal("depart ECRANZOOM=2", ecran.zoom_depart(3840, 2160, 640, 480, "2"), 2)
egal("depart ECRANZOOM invalide", ecran.zoom_depart(3840, 2160, 640, 480, "x"), 3)
egal("depart ECRANZOOM=0", ecran.zoom_depart(1920, 1080, 640, 480, "0"), 1)
egal("souris k=1 sans bord", ecran.vers_source(10, 20, 640, 480, 640, 480, 1), (10, 20))
egal("souris k=2 sans bord", ecran.vers_source(21, 41, 1280, 960, 640, 480, 2), (10, 20))
egal("souris k=2 centree", ecran.vers_source(60 + 21, 41, 1400, 960, 640, 480, 2), (10, 20))
egal("souris dans le bord gauche", ecran.vers_source(5, 5, 1400, 960, 640, 480, 2), (0, 2))
egal("souris au-dela a droite", ecran.vers_source(1399, 959, 1400, 960, 640, 480, 2), (639, 479))
sys.exit(1 if E else 0)
