//
// DoomPSP built-in art: the user's PNGs (menu titles, picker titles and
// backgrounds) from ../assets/images, packed by psp/gen_art.sh into the
// EBOOT's DATA.PSAR section (see the Makefile). They are read from the EBOOT
// file when needed, so they take no memory while unused. A picture missing
// at build time is simply absent: callers fall back to text.
//
// The menu and title PNGs are at Doom's own pixel size; num/den scales them
// (2/1 = two screen pixels per Doom pixel, an exact doubling; below 1 they
// are area-averaged).
//
// DATA.PSAR layout: a text header, then the PNG files back to back:
//   BUTTERART
//   <name> <size in bytes>     (one line per picture, name without ".png")
//   END
//

#ifndef PSP_ART_H
#define PSP_ART_H

// An RGBA picture, 0xAABBGGRR per pixel (PNG RGBA bytes), straight alpha.
typedef struct
{
    int w, h;
    unsigned int *pix;
} psp_art_image_t;

// Decodes the named picture scaled by num/den (area-averaged; whole-number
// enlargements repeat each pixel). Returns 0 if
// it isn't built in or can't be decoded. Free with PSP_ArtFree.
int PSP_ArtLoad(const char *name, int num, int den, psp_art_image_t *img);
void PSP_ArtFree(psp_art_image_t *img);

// As PSP_ArtLoad, with separate horizontal and vertical scales.
int PSP_ArtLoadXY(const char *name, int xnum, int xden, int ynum, int yden,
                  psp_art_image_t *img);

// The named picture scaled by num/den as a Doom patch (patch_t, malloc'd,
// never freed): each pixel at least half opaque becomes the nearest colour
// of playpal (768 bytes), never index avoid_index; the rest is transparent.
// NULL if the picture isn't built in.
void *PSP_ArtPatch(const char *name, int num, int den,
                   const unsigned char *playpal, int avoid_index);

// As PSP_ArtPatch, with separate horizontal and vertical scales.
void *PSP_ArtPatchXY(const char *name, int xnum, int xden, int ynum, int yden,
                     const unsigned char *playpal, int avoid_index);

#endif
