/* inffast.c -- process literals and length/distance pairs fast
 * Copyright (C) 1995-2002 Mark Adler
 * For conditions of distribution and use, see copyright notice in zlib.h 
 */

#include "zutil.h"
#include "inftrees.h"
#include "infblock.h"
#include "infcodes.h"
#include "infutil.h"
#include "inffast.h"

struct inflate_codes_state {int dummy;}; /* for buggy compilers */

/* simplify the use of the inflate_huft type with some defines */
#define exop word.what.Exop
#define bits word.what.Bits

/* macros for bit input with no checking and for returning unused bytes */
#define GRABBITS(j) {while(k<(j)){b|=((uLong)NEXTBYTE)<<k;k+=8;}}
#define UNGRAB {c=z->avail_in-n;c=(k>>3)<c?k>>3:c;n+=c;p-=c;k-=c<<3;}

/* FlatOut SDL: the same with a bit buffer of 64 bits that is filled once for each
   symbol, and copies of 8 bytes at a time. Nothing behind the end of a copy is
   written: there lies the oldest part of the window, which may still be needed. */
#if defined(__GNUC__) && defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__ && __SIZEOF_POINTER__ == 8
#define WIDE_BUFFER
#define TAKE(j) {b>>=(j);k-=(j);}

static Bytef *copy_match(Bytef *q, const Bytef *r, uInt c)
{
  if ((uLong)(q - r) >= 8 || r > q)       /* what is read does not overlap what is written */
  {
    while (c >= 8)
    {
      unsigned long long eight;
      __builtin_memcpy(&eight, r, 8);
      __builtin_memcpy(q, &eight, 8);
      q += 8;
      r += 8;
      c -= 8;
    }
  }
  while (c--)
    *q++ = *r++;
  return q;
}

int inflate_fast(bl, bd, tl, td, s, z)
uInt bl, bd;
inflate_huft *tl;
inflate_huft *td;
inflate_blocks_statef *s;
z_streamp z;
{
  const inflate_huft *t;
  unsigned long long b, more;
  uInt e, k, n, m, c, d, ml, md;
  Bytef *p, *q, *r;
  int result = Z_OK;

  LOAD
  b &= k < 64 ? (1ull << k) - 1 : ~0ull;
  ml = inflate_mask[bl];
  md = inflate_mask[bd];
  do {                          /* m >= 258 && n >= 10 */
    /* at least 56 bits: 15 and 5 more for a length, 15 and 13 more for a distance */
    __builtin_memcpy(&more, p, 8);
    b |= more << k;
    e = (63 - k) >> 3;
    p += e;
    n -= e;
    k += e << 3;
    b &= ~0ull >> (64 - k);     /* k is 56 to 63 */
    t = tl + ((uInt)b & ml);
    e = t->exop;
    if (e == 0)
    {
      TAKE(t->bits)
      *q++ = (Byte)t->base;
      m--;
      t = tl + ((uInt)b & ml);  /* there are enough bits for one more */
      e = t->exop;
      if (e == 0)
      {
        TAKE(t->bits)
        *q++ = (Byte)t->base;
        m--;
        continue;
      }
      if (k < 48 || m < 258)
        continue;
    }
    while ((e & 112) == 0 && e) /* a further table */
    {
      TAKE(t->bits)
      t += t->base;
      t += (uInt)b & inflate_mask[e];
      e = t->exop;
    }
    TAKE(t->bits)
    if (e == 0)
    {
      *q++ = (Byte)t->base;
      m--;
      continue;
    }
    if (e & 16)
    {
      e &= 15;
      c = t->base + ((uInt)b & inflate_mask[e]);
      TAKE(e)
      t = td + ((uInt)b & md);
      e = t->exop;
      while ((e & 16) == 0 && (e & 64) == 0)
      {
        TAKE(t->bits)
        t += t->base;
        t += (uInt)b & inflate_mask[e];
        e = t->exop;
      }
      TAKE(t->bits)
      if ((e & 16) == 0)
      {
        z->msg = (char*)"invalid distance code";
        result = Z_DATA_ERROR;
        break;
      }
      e &= 15;
      d = t->base + ((uInt)b & inflate_mask[e]);
      TAKE(e)
      m -= c;
      r = q - d;
      if (r < s->window)        /* wrap if needed */
      {
        do {
          r += s->end - s->window;
        } while (r < s->window);        /* covers invalid distances */
        e = (uInt)(s->end - r);
        if (c > e)
        {
          q = copy_match(q, r, e);
          c -= e;
          r = s->window;
        }
      }
      q = copy_match(q, r, c);
    }
    else if (e & 32)
    {
      result = Z_STREAM_END;
      break;
    }
    else
    {
      z->msg = (char*)"invalid literal/length code";
      result = Z_DATA_ERROR;
      break;
    }
  } while (m >= 258 && n >= 10);

  UNGRAB
  b &= (1ull << k) - 1;
  UPDATE
  return result;
}
#else

/* Called with number of bytes left to write in window at least 258
   (the maximum string length) and number of input bytes available
   at least ten.  The ten bytes are six bytes for the longest length/
   distance pair plus four bytes for overloading the bit buffer. */

int inflate_fast(bl, bd, tl, td, s, z)
uInt bl, bd;
inflate_huft *tl;
inflate_huft *td; /* need separate declaration for Borland C++ */
inflate_blocks_statef *s;
z_streamp z;
{
  inflate_huft *t;      /* temporary pointer */
  uInt e;               /* extra bits or operation */
  uLong b;              /* bit buffer */
  uInt k;               /* bits in bit buffer */
  Bytef *p;             /* input data pointer */
  uInt n;               /* bytes available there */
  Bytef *q;             /* output window write pointer */
  uInt m;               /* bytes to end of window or read pointer */
  uInt ml;              /* mask for literal/length tree */
  uInt md;              /* mask for distance tree */
  uInt c;               /* bytes to copy */
  uInt d;               /* distance back to copy from */
  Bytef *r;             /* copy source pointer */

  /* load input, output, bit values */
  LOAD

  /* initialize masks */
  ml = inflate_mask[bl];
  md = inflate_mask[bd];

  /* do until not enough input or output space for fast loop */
  do {                          /* assume called with m >= 258 && n >= 10 */
    /* get literal/length code */
    GRABBITS(20)                /* max bits for literal/length code */
    if ((e = (t = tl + ((uInt)b & ml))->exop) == 0)
    {
      DUMPBITS(t->bits)
      Tracevv((stderr, t->base >= 0x20 && t->base < 0x7f ?
                "inflate:         * literal '%c'\n" :
                "inflate:         * literal 0x%02x\n", t->base));
      *q++ = (Byte)t->base;
      m--;
      continue;
    }
    do {
      DUMPBITS(t->bits)
      if (e & 16)
      {
        /* get extra bits for length */
        e &= 15;
        c = t->base + ((uInt)b & inflate_mask[e]);
        DUMPBITS(e)
        Tracevv((stderr, "inflate:         * length %u\n", c));

        /* decode distance base of block to copy */
        GRABBITS(15);           /* max bits for distance code */
        e = (t = td + ((uInt)b & md))->exop;
        do {
          DUMPBITS(t->bits)
          if (e & 16)
          {
            /* get extra bits to add to distance base */
            e &= 15;
            GRABBITS(e)         /* get extra bits (up to 13) */
            d = t->base + ((uInt)b & inflate_mask[e]);
            DUMPBITS(e)
            Tracevv((stderr, "inflate:         * distance %u\n", d));

            /* do the copy */
            m -= c;
            r = q - d;
            if (r < s->window)                  /* wrap if needed */
            {
              do {
                r += s->end - s->window;        /* force pointer in window */
              } while (r < s->window);          /* covers invalid distances */
              e = s->end - r;
              if (c > e)
              {
                c -= e;                         /* wrapped copy */
                do {
                    *q++ = *r++;
                } while (--e);
                r = s->window;
                do {
                    *q++ = *r++;
                } while (--c);
              }
              else                              /* normal copy */
              {
                *q++ = *r++;  c--;
                *q++ = *r++;  c--;
                do {
                    *q++ = *r++;
                } while (--c);
              }
            }
            else                                /* normal copy */
            {
              *q++ = *r++;  c--;
              *q++ = *r++;  c--;
              do {
                *q++ = *r++;
              } while (--c);
            }
            break;
          }
          else if ((e & 64) == 0)
          {
            t += t->base;
            e = (t += ((uInt)b & inflate_mask[e]))->exop;
          }
          else
          {
            z->msg = (char*)"invalid distance code";
            UNGRAB
            UPDATE
            return Z_DATA_ERROR;
          }
        } while (1);
        break;
      }
      if ((e & 64) == 0)
      {
        t += t->base;
        if ((e = (t += ((uInt)b & inflate_mask[e]))->exop) == 0)
        {
          DUMPBITS(t->bits)
          Tracevv((stderr, t->base >= 0x20 && t->base < 0x7f ?
                    "inflate:         * literal '%c'\n" :
                    "inflate:         * literal 0x%02x\n", t->base));
          *q++ = (Byte)t->base;
          m--;
          break;
        }
      }
      else if (e & 32)
      {
        Tracevv((stderr, "inflate:         * end of block\n"));
        UNGRAB
        UPDATE
        return Z_STREAM_END;
      }
      else
      {
        z->msg = (char*)"invalid literal/length code";
        UNGRAB
        UPDATE
        return Z_DATA_ERROR;
      }
    } while (1);
  } while (m >= 258 && n >= 10);

  /* not enough input or output--restore pointers and return */
  UNGRAB
  UPDATE
  return Z_OK;
}
#endif
