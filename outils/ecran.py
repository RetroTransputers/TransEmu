#!/usr/bin/env python3
"""ecran.py DOSSIER TUBE : fenetre de la GDS-II emulee (python3-tk).

Affiche DOSSIER/gds.ppm, ecrit par t4, et envoie la souris et le clavier dans TUBE,
lu par hote -X (evenements bruts /mouse et /keyboard, pour le serveur X d'Helios).

La fenetre se redimensionne a la souris. L'image est agrandie d'un facteur
entier (pixels nets), le plus grand qui tienne, et centree. Au depart, le
facteur est le plus grand qui tienne dans les trois quarts de l'ecran (2 ou 3
sur un ecran 4K) ; ECRANZOOM=N le fixe.

Le serveur X croit avoir un clavier americain : on lui envoie les touches qui
donnent, sur ce clavier, le caractere tape ici. Un clavier francais marche donc
sans reglage (sauf les lettres accentuees, absentes de ce clavier).

Licence MIT (fichier LICENSE).
"""
import os
import signal
import sys

tk = None                       # tkinter, charge par Ecran (les calculs s'en passent)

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


def zoom_pour(lw, lh, iw, ih):
    """Plus grand facteur entier (au moins 1) pour une image iw x ih dans lw x lh."""
    return max(1, min(lw // iw, lh // ih))


def zoom_depart(ew, eh, iw, ih, env=None):
    """Facteur du depart : ECRANZOOM (env) s'il est valable, sinon le plus grand
    qui tienne dans les trois quarts d'un ecran ew x eh."""
    try:
        k = int(env)
        if 1 <= k <= 16:
            return k
    except (TypeError, ValueError):
        pass
    return zoom_pour(ew * 3 // 4, eh * 3 // 4, iw, ih)


def vers_source(x, y, lw, lh, iw, ih, k):
    """Point (x, y) de la zone lw x lh, ou l'image iw x ih agrandie k fois est
    centree -> pixel de l'image, ramene au bord s'il tombe a cote."""
    ox, oy = (lw - iw * k) // 2, (lh - ih * k) // 2
    return (min(max((x - ox) // k, 0), iw - 1), min(max((y - oy) // k, 0), ih - 1))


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
        global tk
        import tkinter
        tk = tkinter
        self.fichier = os.path.join(dossier, "gds.ppm")
        self.tube = os.open(tube, os.O_RDWR | os.O_NONBLOCK) if tube else None
        self.vu = None
        self.tenus = set()      # modificateurs tenus
        self.boutons = 0
        self.src = None         # derniere image de la GDS-II, taille reelle
        self.k = 1              # facteur d'agrandissement affiche
        self.w = w = tk.Tk()
        w.title("GDS-II emulee")
        self.lab = tk.Label(w, text="en attente de la GDS-II...", width=80, height=30,
                            bg="black", fg="grey", bd=0, highlightthickness=0)
        self.lab.pack(expand=True, fill="both")
        self.lab.bind("<Configure>", self.taille)
        if tube:
            self.lab.bind("<Enter>", self.entre)
            self.lab.bind("<Motion>", lambda e: self.envoie("m %d %d" % self.pos(e)))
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
            self.envoie("h", "m %d %d" % self.pos(e))

    def bouton(self, e, etat):
        if e.num in BOUTONS:
            self.boutons += 1 if etat else -1
            self.envoie("m %d %d" % self.pos(e), "b %d %d" % (BOUTONS[e.num], etat))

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

    def pos(self, e):
        """Position de la souris en pixels de l'image de la GDS-II."""
        if self.src is None:
            return e.x, e.y
        return vers_source(e.x, e.y, self.lab.winfo_width(), self.lab.winfo_height(),
                           self.src.width(), self.src.height(), self.k)

    def affiche(self):
        img = self.src.zoom(self.k) if self.k > 1 else self.src
        self.lab.configure(image=img, width=0, height=0, text="",
                           cursor="none" if self.tube is not None else "")
        self.lab.image = img

    def taille(self, e):        # fenetre redimensionnee : nouveau facteur
        if self.src is not None:
            k = zoom_pour(e.width, e.height, self.src.width(), self.src.height())
            if k != self.k:
                self.k = k
                self.affiche()

    def tic(self):
        try:
            m = os.stat(self.fichier).st_mtime_ns
            if m != self.vu:
                img = tk.PhotoImage(file=self.fichier)
                iw, ih = img.width(), img.height()
                if self.src is None:        # premiere image : taille de depart
                    self.k = zoom_depart(self.w.winfo_screenwidth(), self.w.winfo_screenheight(),
                                         iw, ih, os.environ.get("ECRANZOOM"))
                    self.w.geometry("%dx%d" % (iw * self.k, ih * self.k))
                    self.w.minsize(min(iw, 320), min(ih, 200))
                elif (iw, ih) != (self.src.width(), self.src.height()):
                    self.k = zoom_pour(self.lab.winfo_width(), self.lab.winfo_height(), iw, ih)
                self.src = img
                self.affiche()
                self.vu = m
        except (OSError, tk.TclError):
            pass
        self.w.after(40, self.tic)


if __name__ == "__main__":
    signal.signal(signal.SIGINT, signal.SIG_DFL)
    Ecran(sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else None).w.mainloop()
