/* gds.h : carte GDS-II emulee (gds.c).
 * Copyright (c) 2026 Damien Carlier. Licence MIT (voir gds.c). */
#ifndef GDS_H
#define GDS_H
#include <stdint.h>
extern int          GdsOn;
extern volatile int GdsDirty;
extern volatile int SimQuit;
void     gds_init (void);
uint32_t gds_rd (uint32_t a);
void     gds_wr (uint32_t a, uint32_t v);
void     gds_tick (void);
void     gds_fin (void);
#define GDS_IO(a)    (GdsOn && (int32_t) (a) >= 0)
#define GDS_VRAM(a)  do { if (GdsOn && (uint32_t) (a) >= 0x80200000u) GdsDirty = 1; } while (0)
#endif
