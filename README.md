# TransEmu

*Version française : [LISEZMOI.md](LISEZMOI.md)*

TransEmu runs **Helios 1.31** on **emulated T800 transputers**, under Linux: from a single T800 up to a
complete **Parsytec MultiCluster-2/32** of 37 transputers. It also emulates the MultiCluster-2's **GDS-II**
graphics board and its **NCUs**, the link switches. Use it to compile, link and run Helios programs with
the real Helios C 2.08 compiler, without the hardware.

| Part | Role |
|---|---|
| `t4/` | the T414/T800 transputer emulator, one process per transputer. It is Andras Pahi's t4, based on Julian Highfield's emulator, with fixes for Helios, simulated time, the GDS-II and the NCUs |
| `hote/` | the Helios I/O server: it plays the host PC (booting, files, console, clock, X mouse and keyboard) |
| `ncu/` | the two NCUs of a MultiCluster-2/32-2 and the software of their NCM 3.0, imitated |
| `HELIOS.SH` | starts a Helios session on an emulated network |
| `installe-helios.sh` | downloads Helios 1.31 and prepares it for the emulator |
| `reseau/`, `surcouche/` | emulated networks, and the configuration files added to Helios |
| `outils/` | GDS-II screen window, network generator, calibration programs |
| `exemples/ncu/` | NCU examples: a network configured by `ncmcfg`, measuring the speed of a link |

## Requirements

Linux, `gcc`, `make`, `patch`, `curl` or `wget`, `python3`. For the GDS-II window: `python3-tk`.

## Getting started

    make                      # bin/t4, bin/hote, bin/ncu
    ./installe-helios.sh      # downloads Helios 1.31 (12.6 MB) into helios/
    ./HELIOS.SH               # Helios on 6 T800s; at the login prompt, type root
    make check                # tests, including Helios C under Helios on 1 and 6 nodes

Under Helios, `set path=(. /helios/bin)` then `c -o hello hello.c` compiles for the T800.
The `helios/` folder is Helios's `/helios`. `./HELIOS.SH -H FOLDER` also shows a folder of the PC as
`/home`, read and write. To stop: Ctrl-C.

## Networks

| Command | Network |
|---|---|
| `./HELIOS.SH -un` | **a single T800**, without network server or GDS-II |
| `./HELIOS.SH` | 6 T800s: root `00`, ring `01`-`04` (the session runs on `01`), GDS-II `05` linked to the four |
| `./HELIOS.SH -logique` | 7 T800s for a central node: root `00`, `01` linked to the four relays `02`-`05` by its four links, each relay linked to the GDS-II `06` |
| `./HELIOS.SH -grille` | the same 7, and one node behind each relay: `07`-`10` (11 T800s) |
| `./HELIOS.SH -mc2` | complete MultiCluster-2/32: root `b004`, grid `00`-`31`, VPUs `1100`-`1300`, GDS-II `gds2` (37 T800s, fixed links) |
| `./HELIOS.SH -ncu` | the same nodes without fixed links: at boot, Helios asks the emulated NCM for its network (`pa_c.d`) |
| `./HELIOS.SH -b004` | a first trial on real hardware: root `00` (B004), its link 2 to link 0 of a TIP-VPU `01`, whose link 1 goes to link 0 of the GDS-II `gds2` (3 T800s) |
| `./HELIOS.SH -b004g` | the same (the VPU is called `vpu`), plus the 32 grid nodes `01`-`32` in 4 x 8 behind link 1 of the root, as an NCM would switch them: user input on link 0 of `01`, link 2 to link 0 eastwards, link 3 to link 1 southwards (36 T800s, fixed links) |

Other options: `-f FILE` plays Helios commands then stops (a line `@8` waits 8 s); `-m BITS` sets the
memory of each node (22 = 4 MB, default; 23 = 8 MB); `-n` no window; `-d SECONDS` maximum duration; `-dos`
PC files are seen as under Helios's DOS server (text files in CR LF, `hote -d`): Helios's C library then
behaves as on a real DOS host.

`-mc2` and `-ncu` give each node the memory of the real machine (unless `-m` is given): 2 MB on the grid
(MTM-2) and on the root `b004` (B004), 4 MB on the VPUs (TIP-VPU), 2 MB of DRAM on the GDS-II. With `-s`,
they also run in simulated time at the speeds of the real machine: grid and GDS-II T800s at 25 MHz with
5 cycles per memory access, VPU T805s at 30 MHz with 4 cycles, root T800 at 20 MHz with 4 cycles (to be
confirmed), links at 1.3 MB/s because they go through a C004 of the NCM (to be measured). Helios boots at
the PC's clock; simulated time starts when the console shows `network booted` (`T4SIMGO_TEXTE`). It is
much slower than the default.
`./HELIOS.SH -h` lists them all.

With `-s`, the root's link to the PC runs at 350 KB/s (`T4LIEN0_0`), the speed measured on a real B004
(3xx KB/s). `-b004` and `-b004g` also take `-s`: root T800 at 20 MHz with 4 cycles, TIP-VPU T805 at 30 MHz
with 4 cycles, GDS-II and grid T800s at 25 MHz with 5 cycles, direct links at 1.7 MB/s, grid links at
1.3 MB/s (through the C004s); `-b004g` boots at the PC's clock first, like `-mc2`.

With `-logique` and `-grille`, Helios boots the nodes one after the other through `02`: a program
placed on a node that is not up yet fails. Wait for `ls /Cluster/10/tasks` (or `/Cluster/06`) to answer.

### A single processor

`./HELIOS.SH -un` boots Helios on one T800, like a single board plugged into the PC (a B004, for
instance). There is no network server: `/helios/etc/initrc` starts `login` directly. This is also what
`installe-helios.sh` does to compile the resource maps and the `c` command.

By hand, without `HELIOS.SH`:

    printf 'console /window console\nrun -e /helios/bin/login login\n' > helios/etc/initrc
    bin/hote -t bin/t4 -n reseau/un.net -r helios -m 22 -R 00

### Making your own network

A network has two descriptions:

1. **The t4 wiring**, `reseau/NAME.net`. After the line `link SHM`, one line per node: its number, then
   what its links 0 to 3 reach (`n-l`: link `l` of node `n`; `-`: nothing). Node `1` is always the host
   (`hote`). Node `0` is the root, linked to the host by its link 0.
2. **The Helios resource map**, `NAME.rm`, compiled by `rmgen` into `NAME.map`. Processor names follow
   the order of the nodes in the `.net`. `rmgen` accepts `#` only in the first column, and only `:`
   between the options of a driver.

`outils/reseau.py FILE.dsc` writes the files of the complete MultiCluster-2 from a Parsytec NCM topology
file (`.dsc`).

## Simulated time

By default, each t4 runs as fast as the PC. In simulated time, each instruction counts its cycles from
the tables of the Transputer Databook (2nd ed., 1989, p. 203-208), and the Helios timers follow that time.

| Variable | Role |
|---|---|
| `T4MHZ` | frequency of the simulated T800 (20, 25, 30...). Unset: PC speed |
| `T4MEMCYC` | cycles of an external memory access (default 4; T800 minimum: 3) |
| `T4MHZ_<n>`, `T4MEMCYC_<n>` | the same for t4 node `<n>` only (its `-sn` number), for nodes of different speeds in one network. Set `T4MHZ` too: a node without simulated time does not take part in the synchronisation |
| `T4MEM_<n>` | memory of t4 node `<n>`, in bits (`22`: 4 MB), instead of `hote -m`. Each Helios kernel measures its own memory when it starts. The GDS-II node always has 2 MB of DRAM, plus its VRAM |
| `T4LIEN` | speed of each link in MB/s (e.g. 1.7). Unset: instant links |
| `T4LIEN0` | speed of link 0 (to the host), overrides `T4LIEN` |
| `T4LIEN<l>`, `T4LIEN<l>_<n>`, `T4LIEN_<n>` | speed of link `<l>` of every node, of link `<l>` of t4 node `<n>` only, or of all links of node `<n>`; a value for one link overrides `T4LIEN` and `T4LIEN_<n>`. For a direct link through a C004 (no emulated NCU), set it at both ends, e.g. `T4LIEN2_4=1.3` and `T4LIEN0_9=1.3` |
| `T4C004` | speed of the connections made by the NCUs, through a C004 (default 1.3, to be confirmed) |
| `T4SIMGO` | a file name: with `T4MHZ`, the node runs at the PC's clock until this file exists, then switches to simulated time (the transputer's clock stays continuous). On a big network and a busy PC, Helios's delays can expire under simulated time while it boots (nodes taken for crashed): boot at the PC's clock, measure in simulated time |
| `T4SIMGO_TEXTE` | with `T4SIMGO`: `hote` creates the `T4SIMGO` file when the Helios console shows this text (`HELIOS.SH -s`: `network booted`) |
| `T4SIMGO_TOP` | with `T4SIMGO` and `T4GDS`: the emulated GDS-II creates the `T4SIMGO` file when it shows its image number `T4SIMGO_TOP` (writes of the G300's Top of Screen) |
| `T4SYNC` | maximum lead of a node over the slowest one, in µs (default 200; 0: no synchronisation) |
| `T4BOOTMAX` | longest wait of a node for its boot code, in seconds (default: no limit; in a large network a distant node may wait several minutes for the Helios network server) |
| `T4SIMPROF` | file for the profile of cycles per instruction |
| `T4PCPROF` | prefix of the per-address profiles (`.pc`, `.mem`); `T4PCPROFSNAP`: a snapshot every 10 simulated s |
| `T4SIMDBG` | one line per simulated second, with the state of the links |

`HELIOS.SH -t MHZ -c CYCLES -l MBS` sets the first three. On 37 nodes, booting in simulated time fails
(Helios's delays expire): `HELIOS.SH` refuses `-t` with `-mc2` and `-ncu`, and `-s` boots at the PC's clock
first.

Not modelled: the overlap of the FPU and the processor (floating point times add up), DRAM refresh, the
response time of the host PC. The model is not calibrated on real hardware: `outils/etalonnage/banc.c`,
run under Helios on a real T800 and in the emulator, is there to compare them, with `debit.c` (writing 1 MB
to the PC) and `lecture.c` (reading 2 KB blocks at random places, like DOOM reads its lumps).

## Emulated GDS-II

The node named by `T4GDSNODE` becomes a Parsytec GDS-II board: a T800 with 2 MB of DRAM, 2 MB of VRAM
from `0x80200000`, and an INMOS G300. The picture is written to `$T4GDS/gds.ppm` at most `T4GDSHZ` times
a second (5 by default), and `outils/ecran.py` shows it in a window. With `T4GDSSEQ=1`, a numbered picture
is written at each page flip.

- 8 bits per pixel only; neither the Event input (VBLANK) nor VRAM contention.
- Helios must see 2 MB on that node: `memory 2097152` in the resource map.
- **X Window**: `startx` at the Helios prompt starts the Helios X server on the GDS-II, `twm`, `xclock` and
  `xterm`. The mouse and keyboard of the window go through `hote -X`.
- **Window size**: the window can be resized. The picture is enlarged by the largest whole factor that
  fits (sharp pixels) and centred. At start, the factor is the largest that fits in three quarters of the
  screen (2 or 3 on a 4K screen); `ECRANZOOM=N ./HELIOS.SH` sets it.
- The Helios console takes the size of the terminal `HELIOS.SH` runs in (80 x 25 without a terminal):
  `network monitor` uses it.

## Emulated NCUs

`ncu` imitates the two NCUs of a MultiCluster-2/32-2 and their software, the NCM 3.0, from the NCM manual.
It is not Parsytec's program, and none of its binaries is used. The connections are made at boot, by
Helios (`pa_c.d`, option `-ncu`) or by `ncmcfg` (repository
[Parsytec-Transputers-Tools](https://github.com/RetroTransputers/Parsytec-Transputers-Tools), see
`exemples/ncu/n3.initrc`). `NCUJOURNAL=1` shows what the NCM does.

- The wiring is in `reseau/mc2ncu.ncu`: the root has its link 2 on user input 1 and its link 3 on ConfigIn.
- Imitated: ConfigIn in non-interactive mode (commands 11, 12, 14, 17, 18, 20-23, 35, 99) and the S, R and
  Q monitor screens; the user input (ringing through reset, requests 0, 1, 3 and 5).
- Not imitated: request 7, random allocation, the other monitor screens, loading the NCM. The real NCM
  picks processors at random; here, logical number p gives processor p - 1.
- `ncu` computes the channels with the code of `ncmcfg`: their agreement does not prove the channel table.

## The `hote` server

| Option | Role |
|---|---|
| `-r FOLDER` | Helios root, seen as `/helios` (required) |
| `-t T4` | path of t4 |
| `-n NETWORK` | `.net` file |
| `-m BITS` | memory of each node (2^BITS bytes) |
| `-R NAME` | name of the root processor, as in the resource map |
| `-H FOLDER` | PC folder seen as `/home` |
| `-X PIPE` | X mouse and keyboard (`/mouse`, `/keyboard`), read from a named pipe |
| `-N NCU -C WIRING` | starts the emulated NCUs with this wiring |
| `-T SECONDS` | maximum duration; `-i SECONDS`: delay before stopping |
| `-v` | log; `-d`: MS-DOS text files (CR LF) |

On standard input, a line `@8` waits 8 seconds. File names ignore case, and a long name finds a shortened
DOS name (`socket.conf` → `socket.con`).

## Limitations

- Links are in shared memory, on a single PC. No Ethernet or SCSI emulated.
- Ctrl-C is not passed to Helios; one console only.
- Without simulated time, times measured under Helios mean nothing for real hardware.
- A Helios boot on several nodes sometimes fails ("Exec format error", "bad Icode"): start it again.

## Helios

TransEmu does not contain Helios. `installe-helios.sh` downloads the full Helios 1.31 distribution from
Ram Meenakshisundaram's transputer archive
([transputer.classiccmp.org](http://transputer.classiccmp.org/helios.htm), where Helios is announced as
"now freely distributable"), checks its SHA-256 sum, then adds the configuration in `surcouche/`:

- the resource maps of the emulated networks, compiled by `rmgen` under Helios;
- `root` login instead of `single_user` mode;
- X Window on the GDS-II (`etc/newXrc`, `startx`);
- a `c` command that compiles for the T800 by default (the original one targets the T414), written in C
  and compiled under Helios; the original driver is kept as `bin/cdriver`.

The Helios sources, including the Parsytec drivers (`pa_c.d`, `pa_ra.d`), are published under GPL v3 by
the [Helios-NG](https://github.com/axelmuhr/Helios-NG) project.

## Licences

| Files | Licence |
|---|---|
| `t4/`, original files (`p.c`, `main.c`, `netcfg.c`, `processor.h`... our changes included) | Julian Highfield's 4-clause BSD (`t4/COPYRIGHT`) |
| `t4/cycles.*`, `t4/gds.*`, `t4/ncu_t4.*`, `ncu/`, scripts, `outils/`, `surcouche/`, `exemples/`, `tests/` | MIT (`LICENSE`) |
| `hote/` | GPL v3 (`hote/COPYING`): written from the Helios-NG server |
| maths files of `t4/` (`e_*.c`, `s_*.c`, `w_*.c`, `k_standard.c`) | Sun Microsystems notice in each file |

This product includes software developed by Julian Highfield.

t4 and `hote` are two separate programs, which only talk through shared memory. Highfield's licence is
not compatible with the GPL: do not link them together.

## Acknowledgements

- Julian Highfield, author of the original transputer emulator (1993-1996).
- Andras Pahi, for t4 V1.6a ([github.com/pahihu/t4](https://github.com/pahihu/t4)), base of `t4/`: the
  first commit of this repository takes his files unchanged.
- Perihelion Software, for Helios; Axel Muhr, for Helios-NG.
- Ram Meenakshisundaram, for his transputer archive.

Contributor: Damien Carlier.
