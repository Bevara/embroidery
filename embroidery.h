/*
 *  Embroidery files to a picture: Brother PES and PEC, Tajima DST, Barudan DSB
 *  and U01, Melco EXP, Janome JEF and SEW, Singer XXX, Husqvarna Viking VP3 and
 *  HUS. Written after pyembroidery, by Tatarize (MIT licence). Neither file depends
 *  on GPAC or emscripten, so they can be compiled natively and checked against it.
 */

#ifndef _EMBROIDERY_H_
#define _EMBROIDERY_H_

#include <stddef.h>

#define EMB_OK              0
#define EMB_ERR_MEMORY     -1
#define EMB_ERR_BITSTREAM  -2

#define EMB_EXTENSIONS "pes|pec|dst|dsb|u01|exp|jef|sew|xxx|vp3|hus"

typedef struct
{
	float x, y;          /* where the needle goes down: 0.1 mm, y down */
	int thread;
	unsigned int rgb;
	int first;           /* no thread comes here from the one before */
} EmbStitch;

typedef struct
{
	EmbStitch *s;
	size_t n;
} EmbDesign;

/* ext is the extension of the file, without the dot: most have no signature. */
int emb_read(EmbDesign *e, const char *ext, const unsigned char *data, size_t size);
void emb_release(EmbDesign *e);

void emb_size(const EmbDesign *e, unsigned int *width, unsigned int *height);
/* rgb: width x height x 3 bytes, of the size above */
void emb_draw(const EmbDesign *e, unsigned int width, unsigned int height, unsigned char *rgb);

#endif
