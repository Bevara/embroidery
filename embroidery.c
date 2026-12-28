/*
 *  Embroidery files to a picture - see embroidery.h. C library only.
 */

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "embroidery.h"
#include "threads.h"

/* ------------------------------------------------------------------------- */
/* The design                                                                */
/* ------------------------------------------------------------------------- */

#define MAX_THREADS 1024
#define NO_THREAD 0xFF000000u /* the machine stops, and goes on with the same one */

typedef struct
{
	const unsigned char *d;
	size_t size, at;
	int cut;             /* something was read past the end */

	EmbStitch *s;
	size_t n, room;
	unsigned int threads[MAX_THREADS];
	int nb_threads, thread;
	int follow;          /* fewer jumps than this do not cut the thread */
	int jumps, lifted;
	double x, y;         /* 0.1 mm, y down */
	int failed;
} Reader;

static unsigned int u8(Reader *r)
{
	if (r->at < r->size)
		return r->d[r->at++];
	r->cut = 1;
	return 0;
}
static int s8(Reader *r) { int v = (int)u8(r); return v > 127 ? v - 256 : v; }
static unsigned int u16le(Reader *r) { unsigned int a = u8(r); return a | u8(r) << 8; }
static unsigned int u16be(Reader *r) { unsigned int a = u8(r); return a << 8 | u8(r); }
static unsigned int u24be(Reader *r) { unsigned int a = u16be(r); return a << 8 | u8(r); }
static unsigned int u32le(Reader *r) { unsigned int a = u16le(r); return a | u16le(r) << 16; }
static unsigned int u32be(Reader *r) { unsigned int a = u16be(r); return a << 16 | u16be(r); }
static int s16(unsigned int v) { v &= 0xFFFF; return v > 0x7FFF ? (int)v - 0x10000 : (int)v; }
static double s32be(Reader *r) { unsigned int v = u32be(r); return v > 0x7FFFFFFF ? (double)v - 4294967296.0 : (double)v; }
static void skip(Reader *r, size_t n)
{
	if (n > r->size - r->at)
	{
		r->at = r->size;
		r->cut = 1;
	}
	else
		r->at += n;
}
static void go(Reader *r, size_t at)
{
	if (at > r->size)
		r->cut = 1;
	r->at = at > r->size ? r->size : at;
}

static void add_thread(Reader *r, unsigned int rgb)
{
	if (r->nb_threads < MAX_THREADS)
		r->threads[r->nb_threads++] = rgb;
}

/* The needle goes down at the new place. */
static void stitch(Reader *r, double dx, double dy)
{
	EmbStitch *s;
	r->x += dx;
	r->y += dy;
	if (r->n == r->room)
	{
		size_t room = r->room ? r->room * 2 : 4096;
		s = realloc(r->s, room * sizeof(*s));
		if (!s)
		{
			r->failed = 1;
			return;
		}
		r->s = s;
		r->room = room;
	}
	s = &r->s[r->n++];
	s->x = (float)r->x;
	s->y = (float)r->y;
	s->thread = r->thread;
	s->first = r->lifted || r->jumps >= r->follow || r->n == 1;
	r->lifted = r->jumps = 0;
}
static void jump(Reader *r, double dx, double dy)
{
	r->x += dx;
	r->y += dy;
	r->jumps++;
}
static void trim(Reader *r) { r->lifted = 1; }
static void next_thread(Reader *r)
{
	r->lifted = 1;
	r->thread++;
	/* a stop is not another thread */
	if (r->thread < r->nb_threads && r->threads[r->thread] == NO_THREAD)
	{
		memmove(r->threads + r->thread, r->threads + r->thread + 1, (size_t)(r->nb_threads - r->thread - 1) * sizeof(r->threads[0]));
		r->nb_threads--;
		r->thread--;
	}
}

/* ------------------------------------------------------------------------- */
/* Brother: PES and PEC                                                      */
/* ------------------------------------------------------------------------- */

static void pec_stitches(Reader *r)
{
	while (!r->cut && !r->failed)
	{
		int v[2], jumped = 0, cut = 0, i;
		unsigned int a = u8(r), b = u8(r);
		if (r->cut || (a == 0xFF && b == 0))
			break;
		if (a == 0xFE && b == 0xB0)
		{
			skip(r, 1);
			next_thread(r);
			continue;
		}
		r->at--;
		for (i = 0; i < 2; i++)
		{
			if (i)
				a = u8(r);
			if (a & 0x80)
			{
				cut |= (a & 0x20) != 0;
				jumped |= (a & 0x10) != 0;
				v[i] = (int)((a << 8 | u8(r)) & 0xFFF);
				if (v[i] > 0x7FF)
					v[i] -= 0x1000;
			}
			else
				v[i] = a > 63 ? (int)a - 128 : (int)a;
		}
		if (r->cut)
			break;
		if (jumped || cut)
		{
			if (!jumped)
				trim(r);
			jump(r, v[0], v[1]);
		}
		else
			stitch(r, v[0], v[1]);
	}
}

static int read_pec(Reader *r)
{
	const int own = r->nb_threads; /* the threads of a PES, which are not of the usual set */
	unsigned int chart[MAX_THREADS], seen[NB_PEC_THREADS], used = 0;
	unsigned char known[NB_PEC_THREADS] = {0};
	int n, i;

	memcpy(chart, r->threads, (size_t)own * sizeof(chart[0]));
	r->nb_threads = 0;
	skip(r, 3 + 16 + 15 + 2 + 12);
	n = (int)((u8(r) + 1) & 0xFF);
	if (r->cut)
		return EMB_ERR_BITSTREAM;
	for (i = 0; i < n; i++)
	{
		unsigned int k = u8(r) % NB_PEC_THREADS;
		if (own && own < n)
		{
			if (!known[k])
			{
				known[k] = 1;
				seen[k] = used < (unsigned int)own ? chart[used++] : pec_threads[k];
			}
			add_thread(r, seen[k]);
		}
		else
			add_thread(r, own ? chart[i] : pec_threads[k]);
	}
	/* a table of 463 bytes with those of the colours, 2 more, 3 for the length and 11 */
	skip(r, (n ? 0x1D0 - (n - 1) : 0x1D0 + 1) + 3 + 11);
	pec_stitches(r);
	return EMB_OK;
}

static void pes_string(Reader *r) { skip(r, u8(r)); }

static void pes_threads(Reader *r, int version)
{
	int i, n;
	skip(r, 4);
	for (i = 0; i < 5; i++)
		pes_string(r); /* name, category, author, keywords, comments */
	if (version >= 90)
	{
		skip(r, 14);
		pes_string(r);
		skip(r, version >= 100 ? 38 : 30);
	}
	else
		skip(r, version >= 80 ? 38 : version >= 60 ? 36 : 24);
	pes_string(r); /* a picture */
	skip(r, version >= 90 ? 34 : version >= 80 ? 26 : 24);
	if (u16le(r) || u16le(r) || u16le(r)) /* fills, motifs and feathers */
		return;
	n = (int)u16le(r);
	for (i = 0; i < n && !r->cut; i++)
	{
		unsigned int rgb;
		pes_string(r);
		rgb = u24be(r);
		skip(r, 5);
		pes_string(r);
		pes_string(r);
		pes_string(r);
		if (!r->cut)
			add_thread(r, rgb);
	}
}

static int read_pes(Reader *r)
{
	size_t pec;
	int version = 0, i;
	if (r->size < 12)
		return EMB_ERR_BITSTREAM;
	if (!memcmp(r->d, "#PEC0001", 8))
	{
		r->at = 8;
		return read_pec(r);
	}
	if (memcmp(r->d, "#PES", 4))
		return EMB_ERR_BITSTREAM;
	for (i = 4; i < 8; i++)
		version = version * 10 + (r->d[i] >= '0' && r->d[i] <= '9' ? r->d[i] - '0' : 0);
	r->at = 8;
	pec = u32le(r);
	if (version >= 50)
		pes_threads(r, version);
	r->cut = 0;
	go(r, pec);
	return read_pec(r);
}

/* ------------------------------------------------------------------------- */
/* Tajima DST, Barudan DSB and U01                                           */
/* ------------------------------------------------------------------------- */

/* The threads that some programs name in the header: TC:#RRGGBB,name,number */
static void tajima_threads(Reader *r)
{
	size_t i = 0;
	while (i + 10 < 512 && i + 10 < r->size)
	{
		const unsigned char *p = r->d + i;
		if (p[0] == 'T' && p[1] == 'C' && p[2] == ':' && p[3] == '#' && (!i || p[-1] == '\r' || p[-1] == '\n'))
		{
			unsigned int rgb = 0;
			int k, good = 1;
			for (k = 4; k < 10; k++)
			{
				int c = p[k], v = c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
				good &= v >= 0;
				rgb = rgb << 4 | (unsigned int)(v & 15);
			}
			if (good)
				add_thread(r, rgb);
		}
		i++;
	}
}

static int read_dst(Reader *r)
{
	int sequins = 0;
	r->follow = 3;
	tajima_threads(r);
	go(r, 512);
	while (!r->cut && !r->failed)
	{
		const unsigned int a = u8(r), b = u8(r), c = u8(r);
#define BIT(v, n) ((int)((v) >> (n) & 1))
		int x = 81 * (BIT(c, 2) - BIT(c, 3)) + 27 * (BIT(b, 2) - BIT(b, 3)) + 9 * (BIT(a, 2) - BIT(a, 3)) + 3 * (BIT(b, 0) - BIT(b, 1)) + BIT(a, 0) - BIT(a, 1);
		int y = 81 * (BIT(c, 4) - BIT(c, 5)) + 27 * (BIT(b, 4) - BIT(b, 5)) + 9 * (BIT(a, 4) - BIT(a, 5)) + 3 * (BIT(b, 6) - BIT(b, 7)) + BIT(a, 6) - BIT(a, 7);
		if (r->cut || (c & 0xF3) == 0xF3)
			break;
		if ((c & 0xC3) == 0xC3)
		{
			next_thread(r);
			r->x += x;
			r->y += y;
		}
		else if ((c & 0xC3) == 0x43)
		{
			sequins = !sequins;
			jump(r, x, y);
		}
		else if ((c & 0x83) == 0x83)
		{
			jump(r, x, y);
			if (sequins)
				r->jumps = 0;
		}
		else
			stitch(r, x, y);
	}
	return EMB_OK;
}

static int read_barudan(Reader *r, int u01)
{
	r->follow = 3;
	if (!u01)
		tajima_threads(r);
	go(r, u01 ? 256 : 512);
	while (!r->cut && !r->failed)
	{
		const unsigned int ctrl = u8(r), what = ctrl & 0x1F;
		int y = -(int)u8(r), x = (int)u8(r), needle = -1;
		if (r->cut)
			break;
		if (ctrl & 0x40)
			y = -y;
		if (ctrl & 0x20)
			x = -x;
		if (what == 0 || (u01 && (what == 2 || what == 4)))
		{
			stitch(r, x, y);
			continue;
		}
		if (what == 1 || (u01 && (what == 3 || what == 5)))
		{
			jump(r, x, y);
			continue;
		}
		if (u01)
		{
			if (what == 0x18 || what > 0x18)
				break;
			if (what >= 9)
				needle = (int)what - 8;
		}
		else
		{
			if (ctrl == 0xF8 || ctrl < 0xE7 || ctrl > 0xF8)
				break;
			if (ctrl >= 0xE9)
				needle = (int)ctrl - 0xE8;
			x = y = 0;
		}
		trim(r);
		r->x += x;
		r->y += y;
		if (needle > 0)
			r->thread = needle - 1;
	}
	return EMB_OK;
}

/* ------------------------------------------------------------------------- */
/* Melco EXP, Janome JEF and SEW, Singer XXX                                 */
/* ------------------------------------------------------------------------- */

static int read_exp(Reader *r)
{
	while (!r->cut && !r->failed)
	{
		int x = s8(r), y = -s8(r), control;
		if (r->cut)
			break;
		if (x != -128)
		{
			stitch(r, x, y);
			continue;
		}
		control = -y & 0xFF;
		x = s8(r);
		y = -s8(r);
		if (r->cut)
			break;
		if (control == 0x80)
			trim(r);
		else if (control == 0x02)
			stitch(r, x, y);
		else if (control == 0x04)
			jump(r, x, y);
		else if (control == 0x01)
		{
			next_thread(r);
			r->x += x;
			r->y += y;
		}
		else
			break;
	}
	return EMB_OK;
}

static int read_jef(Reader *r)
{
	const size_t start = u32le(r);
	unsigned int i, n;
	skip(r, 20);
	n = u32le(r);
	skip(r, 88);
	if (r->cut || start < 116 || start >= r->size || n > (start - 116) / 4 + 1)
		return EMB_ERR_BITSTREAM;
	for (i = 0; i < n; i++)
	{
		unsigned int k = u32le(r);
		if (k > 0x7FFFFFFF)
			k = 0u - k;
		add_thread(r, k ? jef_threads[k % NB_JEF_THREADS] : NO_THREAD);
	}
	go(r, start);
	while (!r->cut && !r->failed)
	{
		int x = s8(r), y = -s8(r), control;
		if (r->cut)
			break;
		if (x != -128)
		{
			stitch(r, x, y);
			continue;
		}
		control = -y & 0xFF;
		x = s8(r);
		y = -s8(r);
		if (r->cut)
			break;
		if (control == 0x02)
			jump(r, x, y);
		else if (control == 0x01)
			next_thread(r);
		else
			break;
	}
	return EMB_OK;
}

static int read_sew(Reader *r)
{
	unsigned int i, n = u16le(r);
	if (n > 256 || r->size < 0x1D78)
		return EMB_ERR_BITSTREAM;
	for (i = 0; i < n; i++)
		add_thread(r, sew_threads[u16le(r) % NB_SEW_THREADS]);
	go(r, 0x1D78);
	while (!r->cut && !r->failed)
	{
		int x = s8(r), y = -s8(r), control;
		if (r->cut)
			break;
		if (x != -128)
		{
			stitch(r, x, y);
			continue;
		}
		control = -y & 0xFF;
		x = s8(r);
		y = -s8(r);
		if (r->cut)
			break;
		if (control & 1)
			next_thread(r);
		else if (control == 0x04 || control == 0x02)
			jump(r, x, y);
		else if (control == 0x10)
			stitch(r, x, y);
		else
			break;
	}
	return EMB_OK;
}

static int read_xxx(Reader *r)
{
	unsigned int n, i;
	skip(r, 0x27);
	n = u16le(r);
	go(r, 0x100);
	if (r->cut)
		return EMB_ERR_BITSTREAM;
	while (!r->cut && !r->failed)
	{
		unsigned int a = u8(r), b;
		int x, y;
		if (a == 0x7D || a == 0x7E)
		{
			x = s16(u16le(r));
			y = -s16(u16le(r));
			if (!r->cut)
				jump(r, x, y);
			continue;
		}
		b = u8(r);
		if (r->cut)
			break;
		if (a != 0x7F)
		{
			stitch(r, a > 127 ? (int)a - 256 : (int)a, -(b > 127 ? (int)b - 256 : (int)b));
			continue;
		}
		x = s8(r);
		y = -s8(r);
		if (b == 0x01)
			jump(r, x, y);
		else if (b == 0x03)
		{
			trim(r);
			r->x += x;
			r->y += y;
		}
		else if (b == 0x08 || (b >= 0x0A && b <= 0x17))
			next_thread(r);
		else if (b == 0x7F || b == 0x18)
			break;
	}
	skip(r, 2);
	for (i = 0; i < n && !r->cut; i++)
	{
		unsigned int rgb = u32be(r) & 0xFFFFFF;
		if (!r->cut)
			add_thread(r, rgb);
	}
	return EMB_OK;
}

/* ------------------------------------------------------------------------- */
/* Husqvarna Viking: VP3 and HUS                                             */
/* ------------------------------------------------------------------------- */

static void vp3_string(Reader *r) { skip(r, u16be(r)); }

static int read_vp3(Reader *r)
{
	unsigned int i, k, n;
	double cx, cy;
	if (r->size < 6 || memcmp(r->d, "%vsm%", 5))
		return EMB_ERR_BITSTREAM;
	r->at = 6;
	vp3_string(r);
	skip(r, 7);
	vp3_string(r);
	skip(r, 32);
	cx = s32be(r) / 100;
	cy = -s32be(r) / 100;
	skip(r, 27);
	vp3_string(r);
	skip(r, 24);
	vp3_string(r);
	n = u16be(r);
	if (r->cut)
		return EMB_ERR_BITSTREAM;
	for (i = 0; i < n && !r->cut && !r->failed; i++)
	{
		size_t end;
		unsigned int rgb = 0, parts;
		double x, y;
		skip(r, 3);
		end = u32be(r);
		end = end > r->size - r->at ? r->size : r->at + end;
		x = s32be(r) / 100 + cx;
		y = -s32be(r) / 100 + cy;
		if (i)
			next_thread(r);
		if (x != 0 && y != 0)
		{
			r->x = x;
			r->y = y;
			trim(r);
		}
		parts = u8(r);
		skip(r, 1);
		for (k = 0; k < parts; k++)
		{
			rgb = u24be(r);
			skip(r, 3);
		}
		skip(r, 2);
		vp3_string(r);
		vp3_string(r);
		vp3_string(r);
		skip(r, 18);
		if (r->cut)
			break;
		add_thread(r, rgb);
		while (r->at + 1 < end && !r->failed)
		{
			int a = s8(r), b = s8(r);
			if (a != -128)
				stitch(r, a, b);
			else if (b == 1)
			{
				a = s16(u16be(r));
				b = s16(u16be(r));
				if (r->cut)
					break;
				stitch(r, a, b);
				skip(r, 2);
			}
			else if (b == 3)
				trim(r);
		}
		go(r, end);
	}
	return EMB_OK;
}

/* The compression of HUS, one of the LZH family. */
#define MOST_CODES 512
typedef struct
{
	unsigned short table[1 << 16]; /* by the next bits */
	unsigned char length[MOST_CODES];
	int width;                     /* 0: always the same value, and no bits */
	unsigned int value;
} Codes;

typedef struct
{
	const unsigned char *d;
	size_t bits, at;
	Codes chars, lengths, places;
} Unpack;

static unsigned int peek(const Unpack *u, int n)
{
	unsigned int v = 0;
	int i;
	const size_t first = u->at >> 3;
	for (i = 0; i < 3; i++)
		v = v << 8 | (first + i < u->bits >> 3 ? u->d[first + i] : 0u);
	return v >> (24 - (u->at & 7) - n) & ((1u << n) - 1);
}
static unsigned int take(Unpack *u, int n)
{
	unsigned int v = n ? peek(u, n) : 0;
	u->at += n;
	return v;
}

static int codes_build(Codes *c, unsigned int n)
{
	unsigned int at = 0, i, k;
	int l;
	c->width = 0;
	for (i = 0; i < n; i++)
		if (c->length[i] > c->width)
			c->width = c->length[i];
	if (!c->width || c->width > 16)
		return 0;
	for (l = 1; l <= c->width; l++)
		for (i = 0; i < n; i++)
			if (c->length[i] == l)
				for (k = 0; k < 1u << (c->width - l); k++)
				{
					if (at >= 1u << c->width)
						return 0;
					c->table[at++] = (unsigned short)i;
				}
	if (!at)
		return 0;
	while (at < 1u << c->width)
	{
		c->table[at] = c->table[at - 1];
		at++;
	}
	return 1;
}
static unsigned int code(Unpack *u, const Codes *c)
{
	unsigned int v;
	if (!c->width)
		return c->value;
	v = c->table[peek(u, 16) >> (16 - c->width)];
	u->at += c->length[v];
	return v;
}
static unsigned char code_length(Unpack *u)
{
	unsigned int m = take(u, 3), i;
	if (m == 7)
		for (i = 0; i < 13 && take(u, 1); i++)
			m++;
	return (unsigned char)m;
}
/* one of the two short tables: 5 bits for the number of codes */
static int short_codes(Unpack *u, Codes *c, int skips)
{
	unsigned int i, n = take(u, 5);
	memset(c->length, 0, sizeof(c->length));
	if (!n)
	{
		c->width = 0;
		c->value = take(u, 5);
		return 1;
	}
	for (i = 0; i < n; i++)
	{
		if (skips && i == 3)
			i += take(u, 2);
		if (i < n)
			c->length[i] = code_length(u);
	}
	return codes_build(c, n);
}
static int block(Unpack *u, unsigned int *left)
{
	unsigned int i, n;
	*left = take(u, 16);
	if (!short_codes(u, &u->lengths, 1))
		return 0;
	n = take(u, 9);
	memset(u->chars.length, 0, sizeof(u->chars.length));
	if (!n)
	{
		u->chars.width = 0;
		u->chars.value = take(u, 9);
	}
	else
	{
		for (i = 0; i < n;)
		{
			unsigned int c = code(u, &u->lengths);
			if (u->at > u->bits + 64)
				return 0;
			if (c == 0)
				i++;
			else if (c == 1)
				i += 3 + take(u, 4);
			else if (c == 2)
				i += 20 + take(u, 9);
			else
				u->chars.length[i++] = (unsigned char)(c - 2);
		}
		if (!codes_build(&u->chars, n))
			return 0;
	}
	return short_codes(u, &u->places, 0);
}
/* Returns how many bytes came out. */
static size_t unpack(Unpack *u, const unsigned char *d, size_t size, unsigned char *out, size_t most)
{
	size_t n = 0;
	unsigned int left = 0;
	u->d = d;
	u->bits = size * 8;
	u->at = 0;
	while (n < most && u->at < u->bits)
	{
		unsigned int c;
		if (!left && !block(u, &left))
			break;
		if (!left)
			left = 1;
		left--;
		c = code(u, &u->chars);
		if (c < 256)
			out[n++] = (unsigned char)c;
		else if (c == 510)
			break;
		else
		{
			size_t back = code(u, &u->places), k;
			if (back > 16)
				break;
			if (back)
				back = (1u << (back - 1)) + take(u, (int)back - 1);
			back++;
			if (back > n)
				break;
			for (k = c - 253; k && n < most; k--, n++)
				out[n] = out[n - back];
		}
	}
	return n;
}

static int read_hus(Reader *r)
{
	size_t at[4], n[3], stitches, i, most;
	unsigned int threads;
	unsigned char *out;
	Unpack *u;
	skip(r, 4);
	stitches = u32le(r);
	threads = u32le(r);
	skip(r, 8);
	for (i = 0; i < 3; i++)
		at[i] = u32le(r);
	at[3] = r->size;
	skip(r, 10);
	if (r->cut || threads > 256 || at[0] < 42 || at[0] > at[1] || at[1] > at[2] || at[2] > at[3])
		return EMB_ERR_BITSTREAM;
	for (i = 0; i < threads; i++)
		add_thread(r, hus_threads[u16le(r) % NB_HUS_THREADS]);
	/* a code of one bit is 256 bytes at the most */
	most = r->size * 2048;
	if (stitches > most || stitches > 20000000)
		return EMB_ERR_BITSTREAM;
	out = malloc(stitches * 3 + 1);
	u = malloc(sizeof(*u));
	if (!out || !u)
	{
		free(out);
		free(u);
		return EMB_ERR_MEMORY;
	}
	for (i = 0; i < 3; i++)
		n[i] = unpack(u, r->d + at[i], at[i + 1] - at[i], out + i * stitches, stitches);
	free(u);
	for (i = 0; i < n[0] && i < n[1] && i < n[2] && !r->failed; i++)
	{
		const int what = out[i], x = (signed char)out[stitches + i], y = -(signed char)out[2 * stitches + i];
		if (what == 0x80)
			stitch(r, x, y);
		else if (what == 0x81)
			jump(r, x, y);
		else if (what == 0x84 || what == 0x88)
		{
			if (what == 0x84)
				next_thread(r);
			trim(r);
			r->x += x;
			r->y += y;
		}
		else
			break;
	}
	free(out);
	return EMB_OK;
}

/* ------------------------------------------------------------------------- */

static int is(const char *ext, const char *what)
{
	for (; *ext && *what; ext++, what++)
		if ((*ext | 32) != *what && *ext != *what)
			return 0;
	return !*ext && !*what;
}

int emb_read(EmbDesign *e, const char *ext, const unsigned char *data, size_t size)
{
	Reader *r = calloc(1, sizeof(*r));
	size_t i;
	int err;
	memset(e, 0, sizeof(*e));
	if (!r)
		return EMB_ERR_MEMORY;
	r->d = data;
	r->size = size;
	r->follow = 1;
	if (size >= 4 && !memcmp(data, "#PE", 3))
		err = read_pes(r);
	else if (size >= 5 && !memcmp(data, "%vsm%", 5))
		err = read_vp3(r);
	else if (is(ext, "dst"))
		err = read_dst(r);
	else if (is(ext, "dsb") || is(ext, "u01"))
		err = read_barudan(r, is(ext, "u01"));
	else if (is(ext, "exp"))
		err = read_exp(r);
	else if (is(ext, "jef"))
		err = read_jef(r);
	else if (is(ext, "sew"))
		err = read_sew(r);
	else if (is(ext, "xxx"))
		err = read_xxx(r);
	else if (is(ext, "hus"))
		err = read_hus(r);
	else
		err = EMB_ERR_BITSTREAM;
	if (r->failed)
		err = EMB_ERR_MEMORY;
	else if (err == EMB_OK && r->n < 2)
		err = EMB_ERR_BITSTREAM;
	if (err != EMB_OK)
	{
		free(r->s);
		free(r);
		return err;
	}
	for (i = 0; i < r->n; i++)
	{
		const int t = r->s[i].thread;
		r->s[i].rgb = t < r->nb_threads && r->threads[t] != NO_THREAD ? r->threads[t] & 0xFFFFFF : other_threads[t % NB_OTHER_THREADS];
	}
	e->s = r->s;
	e->n = r->n;
	free(r);
	return EMB_OK;
}

void emb_release(EmbDesign *e)
{
	free(e->s);
	memset(e, 0, sizeof(*e));
}

/* ------------------------------------------------------------------------- */
/* The picture                                                               */
/* ------------------------------------------------------------------------- */

#define THREAD 4.0       /* 0.1 mm */
#define MARGIN 20.0
#define LONGEST 1024.0   /* pixels */
#define FINEST 2.0       /* pixels for 0.1 mm */
#define MOST_WORK 1.5e9

static void view(const EmbDesign *e, double *x0, double *y0, double *scale, double *w, double *h)
{
	double lo[2] = {1e18, 1e18}, hi[2] = {-1e18, -1e18};
	size_t i;
	for (i = 0; i < e->n; i++)
	{
		const double x = e->s[i].x, y = e->s[i].y;
		lo[0] = x < lo[0] ? x : lo[0];
		hi[0] = x > hi[0] ? x : hi[0];
		lo[1] = y < lo[1] ? y : lo[1];
		hi[1] = y > hi[1] ? y : hi[1];
	}
	*w = hi[0] - lo[0] + 2 * MARGIN;
	*h = hi[1] - lo[1] + 2 * MARGIN;
	*scale = LONGEST / (*w > *h ? *w : *h);
	if (*scale > FINEST)
		*scale = FINEST;
	*x0 = lo[0] - MARGIN;
	*y0 = lo[1] - MARGIN;
}

void emb_size(const EmbDesign *e, unsigned int *width, unsigned int *height)
{
	double x, y, scale, w, h;
	view(e, &x, &y, &scale, &w, &h);
	/* even, and never empty */
	*width = ((unsigned int)(w * scale + 0.5) + 1) & ~1u;
	*height = ((unsigned int)(h * scale + 0.5) + 1) & ~1u;
	if (*width < 16)
		*width = 16;
	if (*height < 16)
		*height = 16;
}

/* Each stitch is a piece of thread: round, with the light at the top left, and
 * going into the fabric at both ends. */
void emb_draw(const EmbDesign *e, unsigned int width, unsigned int height, unsigned char *rgb)
{
	static const unsigned char cloth[3] = {236, 233, 226};
	double x0, y0, scale, w, h, half, work = 0;
	size_t i;

	for (i = 0; i < (size_t)width * height; i++)
	{
		/* a plain weave, just visible */
		const int d = ((i % width) / 2 + (i / width) / 2) % 2 ? 3 : -3;
		rgb[i * 3] = (unsigned char)(cloth[0] + d);
		rgb[i * 3 + 1] = (unsigned char)(cloth[1] + d);
		rgb[i * 3 + 2] = (unsigned char)(cloth[2] + d);
	}
	view(e, &x0, &y0, &scale, &w, &h);
	half = THREAD * scale / 2;
	if (half < 0.6)
		half = 0.6;
	for (i = 1; i < e->n && work < MOST_WORK; i++)
	{
		const EmbStitch *a = &e->s[i - 1], *b = &e->s[i];
		const double ax = (a->x - x0) * scale, ay = (a->y - y0) * scale, dx = (b->x - a->x) * scale, dy = (b->y - a->y) * scale;
		const double length = sqrt(dx * dx + dy * dy), reach = half + 0.5;
		double ux, uy, side, sheen, y;
		int top, bottom;
		if (b->first || !(length > 0.01))
			continue;
		ux = dx / length;
		uy = dy / length;
		side = uy > ux ? -1 : 1; /* which side of the thread is lit */
		sheen = 0.92 + 0.16 * fabs(ux * 0.7071 + uy * -0.7071);
		top = (int)floor((dy < 0 ? ay + dy : ay) - reach);
		bottom = (int)ceil((dy > 0 ? ay + dy : ay) + reach);
		top = top < 0 ? 0 : top;
		bottom = bottom >= (int)height ? (int)height - 1 : bottom;
		for (y = top; y <= bottom; y++)
		{
			/* the part of this row that is near the segment */
			double l = (dx < 0 ? ax + dx : ax) - reach, r = (dx > 0 ? ax + dx : ax) + reach;
			int x, from, to;
			if (fabs(uy) > 1e-6)
			{
				const double middle = ax + (y + 0.5 - ay) * ux / uy, spread = reach / fabs(uy);
				l = middle - spread > l ? middle - spread : l;
				r = middle + spread < r ? middle + spread : r;
			}
			from = l < 0 ? 0 : (int)l;
			to = r >= width ? (int)width - 1 : (int)r;
			work += to >= from ? to - from + 4 : 4;
			for (x = from; x <= to; x++)
			{
				const double px = x + 0.5 - ax, py = y + 0.5 - ay;
				double along = px * ux + py * uy, off = px * uy - py * ux, out, cover, light, near;
				unsigned char *p = rgb + ((size_t)y * width + (size_t)x) * 3;
				int k;
				out = along < 0 ? -along : along > length ? along - length : 0;
				cover = half + 0.5 - sqrt(off * off + out * out);
				if (!(cover > 0))
					continue;
				cover = cover > 1 ? 1 : cover;
				off = off / half * side;
				off = off < -1 ? -1 : off > 1 ? 1 : off;
				near = along < length - along ? along : length - along;
				near = near < 0 ? 0 : near > half * 2 ? 1 : near / (half * 2);
				light = sheen * (0.62 + 0.38 * sqrt(1 - off * off) + 0.14 * off) * (0.8 + 0.2 * near);
				for (k = 0; k < 3; k++)
				{
					const double c = (double)(b->rgb >> (16 - 8 * k) & 255);
					double v = c * light + (light > 0.95 ? (light - 0.95) * 160 : 0);
					v = v > 255 ? 255 : v;
					p[k] = (unsigned char)(p[k] + (v - p[k]) * cover + 0.5);
				}
			}
		}
	}
}
