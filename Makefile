# TransEmu : t4 (emulateur de transputer), hote (serveur d'E/S Helios),
# ncu (NCU du MultiCluster-2 emules). Executables dans bin/.
# Licences : voir README.md (t4 BSD a 4 clauses, hote GPL v3, le reste MIT).

CC      ?= gcc
CFLAGS  ?= -O2
# STATIC=-static : executables sans dependances (pour les copier sur un autre PC)
STATIC  ?=

T4SRC := k_standard.c s_scalbn.c s_scalbnf.c s_ldexp.c s_ldexpf.c e_fmod.c \
         e_remainder.c e_sqrt.c w_remainder.c w_sqrt.c curterm.c arithmetic.c \
         fparithmetic.c netcfg.c shlink.c server.c p.c cycles.c gds.c ncu_t4.c main.c
NCUSRC := ncu.c chan.c dsc.c plan.c route.c pont.c

all: bin/t4 bin/hote bin/ncu

bin/t4: $(addprefix t4/,$(T4SRC)) $(wildcard t4/*.h) ncu/zone.h
	@mkdir -p bin
	$(CC) $(CFLAGS) -ffloat-store -frounding-math -It4 -w -DCURTERM=1 -DT4SHLINKS=1 \
	  -DT4COMBINATIONS=1 -DT4RELEASE=1 $(addprefix t4/,$(T4SRC)) -lm -lpthread $(STATIC) -o $@

bin/hote: hote/hote.c ncu/zone.h
	@mkdir -p bin
	$(CC) $(CFLAGS) -w $(STATIC) -o $@ hote/hote.c

bin/ncu: $(addprefix ncu/,$(NCUSRC)) $(wildcard ncu/*.h)
	@mkdir -p bin
	$(CC) $(CFLAGS) $(STATIC) -o $@ $(addprefix ncu/,$(NCUSRC))

# Sans Helios : compilation, syntaxe des scripts, essais des executables.
# Avec helios/ (./installe-helios.sh) : demarrage d'Helios sur 6 noeuds emules.
check: all
	@sh tests/check.sh

clean:
	rm -rf bin

.PHONY: all check clean
