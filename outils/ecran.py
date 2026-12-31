#!/usr/bin/env python3
"""ecran.py DOSSIER TUBE : fenetre de la GDS-II emulee (python3-tk).

Affiche DOSSIER/gds.ppm, ecrit par t4, et envoie la souris et le clavier dans TUBE,
lu par hote -X (evenements bruts /mouse et /keyboard, pour le serveur X d'Helios).

Le serveur X croit avoir un clavier americain : on lui envoie les touches qui
donnent, sur ce clavier, le caractere tape ici. Un clavier francais marche donc
sans reglage (sauf les lettres accentuees, absentes de ce clavier).

Licence MIT (fichier LICENSE).
"""
import os
import signal
import sys
import tkinter as tk

LIGNES = (("1234567890-=", "!@#$%^&*()_+", 2), ("qwertyuiop[]", "QWERTYUIOP{}", 16),
          ("asdfghjkl;'`", 'ASDFGHJKL:"~', 30), ("\\zxcvbnm,./", "|ZXCVBNM<>?", 43), (" ", " ", 57))
CARS = {}                       # caractere -> (code PC, majuscule ?)
for bas, haut, code in LIGNES:
    for i, c in enumerate(haut):
        CARS[c] = (code + i, True)
    for i, c in enumerate(bas):
        CARS[c] = (code + i, False)
MAJ, CTRL, ALT = 42, 29, 56
MODIFS = {"Shift_L": MAJ, "Shift_R": MAJ, "Control_L": CTRL, "Control_R": CTRL, "Alt_L": ALT}
TOUCHES = {"Return": 28, "KP_Enter": 28, "BackSpace": 14, "Tab": 15, "ISO_Left_Tab": 15,
           "Escape": 1, "F11": 87, "F12": 88}
TOUCHES.update({"F%d" % n: 58 + n for n in range(1, 11)})
for noms, code in (("Home", 0x66), ("Up", 0x67), ("Prior", 0x68), ("Left", 0x69), ("Right", 0x6a),
                   ("End", 0x6b), ("Down", 0x6c), ("Next", 0x6d), ("Insert", 0x6e), ("Delete", 0x70)):
    TOUCHES[noms] = TOUCHES["KP_" + noms] = code
PAVE = {"KP_Add": "+", "KP_Subtract": "-", "KP_Multiply": "*", "KP_Divide": "/", "KP_Decimal": "."}
PAVE.update({"KP_%d" % n: str(n) for n in range(10)})
BOUTONS = {1: 0, 2: 2, 3: 1}


def frappe(nom, num, maj):
    """Evenements (code, etat) pour une touche ; maj : la touche Majuscule est tenue."""
    if nom in TOUCHES:
        return [(TOUCHES[nom], 1), (TOUCHES[nom], 0)]
    c = PAVE.get(nom) or (chr(num) if 32 <= num < 127 else "")
    if c not in CARS:
        return []
    code, veut = CARS[c]
    ev = [(code, 1), (code, 0)]
    if veut != maj:             # changer Majuscule le temps de la frappe
        ev = [(MAJ, int(veut))] + ev + [(MAJ, int(maj))]
    return ev


class Ecran:
    def __init__(self, dossier, tube):
        self.fichier = os.path.join(dossier, "gds.ppm")
        self.tube = os.open(tube, os.O_RDWR | os.O_NONBLOCK) if tube else None
        self.vu = None
        self.tenus = set()      # modificateurs tenus
        self.boutons = 0
        self.w = w = tk.Tk()
        w.title("GDS-II emulee")
        self.lab = tk.Label(w, text="en attente de la GDS-II...", width=80, height=30,
                            bg="black", fg="grey", bd=0, highlightthickness=0)
        self.lab.pack()
        if tube:
            self.lab.bind("<Enter>", self.entre)
            self.lab.bind("<Motion>", lambda e: self.envoie("m %d %d" % (e.x, e.y)))
            self.lab.bind("<ButtonPress>", lambda e: self.bouton(e, 1))
            self.lab.bind("<ButtonRelease>", lambda e: self.bouton(e, 0))
            w.bind("<KeyPress>", self.touche)
            w.bind("<KeyRelease>", self.lache)
            w.bind("<FocusOut>", lambda e: self.lache_tout())
        self.tic()

    def envoie(self, *lignes):
        try:
            os.write(self.tube, "".join(l + "\n" for l in lignes).encode())
        except BlockingIOError:
            pass

    def entre(self, e):         # recaler le pointeur de X sur celui du PC
        if not self.boutons:
            self.envoie("h", "m %d %d" % (e.x, e.y))

    def bouton(self, e, etat):
        if e.num in BOUTONS:
            self.boutons += 1 if etat else -1
            self.envoie("m %d %d" % (e.x, e.y), "b %d %d" % (BOUTONS[e.num], etat))

    def touche(self, e):
        if e.keysym in MODIFS:
            code = MODIFS[e.keysym]
            if code not in self.tenus:
                self.tenus.add(code)
                self.envoie("k %d 1" % code)
        else:
            self.envoie(*("k %d %d" % x for x in frappe(e.keysym, e.keysym_num, MAJ in self.tenus)))
        return "break"

    def lache(self, e):
        code = MODIFS.get(e.keysym)
        if code in self.tenus:
            self.tenus.discard(code)
            self.envoie("k %d 0" % code)

    def lache_tout(self):
        for code in self.tenus:
            self.envoie("k %d 0" % code)
        self.tenus.clear()

    def tic(self):
        try:
            m = os.stat(self.fichier).st_mtime_ns
            if m != self.vu:
                img = tk.PhotoImage(file=self.fichier)
                self.lab.configure(image=img, width=img.width(), height=img.height(), text="",
                                   cursor="none" if self.tube is not None else "")
                self.lab.image = img
                self.vu = m
        except (OSError, tk.TclError):
            pass
        self.w.after(40, self.tic)


if __name__ == "__main__":
    signal.signal(signal.SIGINT, signal.SIG_DFL)
    Ecran(sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else None).w.mainloop()
