//
// DoomPSP built-in art. See psp_art.h.
//

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <png.h>

#include "psp_art.h"
#include "psp_platform.h"

#define MAX_ART     32

typedef struct
{
    char name[48];
    unsigned int offset;        // in the EBOOT file
    unsigned int size;
} art_entry_t;

static art_entry_t entries[MAX_ART];
static int num_entries;
static int index_read;

static unsigned int LE32(const unsigned char *p)
{
    return p[0] | (p[1] << 8) | (p[2] << 16) | ((unsigned int) p[3] << 24);
}

// Reads the header of the EBOOT's DATA.PSAR once.
static void ReadIndex(void)
{
    unsigned char pbp[40];
    char line[96];
    unsigned int offset;
    FILE *f;

    if (index_read)
    {
        return;
    }
    index_read = 1;

    f = fopen(PSP_EbootPath(), "rb");
    if (f == NULL)
    {
        printf("Art: can't open %s\n", PSP_EbootPath());
        return;
    }

    // PBP header: "\0PBP", version, then 8 section offsets; DATA.PSAR is
    // the last and runs to the end of the file.
    if (fread(pbp, 1, sizeof(pbp), f) != sizeof(pbp)
        || memcmp(pbp, "\0PBP", 4) != 0
        || fseek(f, LE32(pbp + 36), SEEK_SET) != 0
        || fgets(line, sizeof(line), f) == NULL
        || strcmp(line, "BUTTERART\n") != 0)
    {
        printf("Art: no pictures in %s\n", PSP_EbootPath());
        fclose(f);
        return;
    }

    while (fgets(line, sizeof(line), f) != NULL && strcmp(line, "END\n") != 0)
    {
        art_entry_t *e = &entries[num_entries];

        if (num_entries < MAX_ART
            && sscanf(line, "%47s %u", e->name, &e->size) == 2)
        {
            ++num_entries;
        }
    }

    // The data follows the header, in the same order.
    offset = ftell(f);
    for (int i = 0; i < num_entries; ++i)
    {
        entries[i].offset = offset;
        offset += entries[i].size;
    }
    fclose(f);
}

// The named PNG file, malloc'd, or NULL.
static unsigned char *ReadPng(const char *name, unsigned int *size)
{
    unsigned char *data = NULL;
    FILE *f;
    int i;

    ReadIndex();
    for (i = 0; i < num_entries; ++i)
    {
        if (strcmp(entries[i].name, name) == 0)
        {
            break;
        }
    }
    if (i == num_entries)
    {
        return NULL;
    }

    f = fopen(PSP_EbootPath(), "rb");
    if (f != NULL)
    {
        data = malloc(entries[i].size);
        if (data != NULL
            && (fseek(f, entries[i].offset, SEEK_SET) != 0
                || fread(data, 1, entries[i].size, f) != entries[i].size))
        {
            free(data);
            data = NULL;
        }
        fclose(f);
    }
    *size = entries[i].size;
    return data;
}

// The source span of destination pixel d along one axis (scale num/den):
// [d * den / num, (d + 1) * den / num), as whole pixels i0..i1-1 with the
// first and last weighted by how much of them is covered.
static void Span(int d, int num, int den, int limit, int *i0, int *i1,
                 float *w0, float *w1)
{
    float a = (float) d * den / num;
    float b = (float) (d + 1) * den / num;

    if (b > limit)
    {
        b = limit;
    }
    *i0 = (int) a;
    *i1 = (int) b;
    if ((float) *i1 < b)
    {
        ++*i1;
    }
    *w0 = (*i0 + 1) - a;            // part of the first pixel covered
    *w1 = b - (*i1 - 1);            // part of the last
    if (*i1 - *i0 == 1)
    {
        *w0 = *w1 = b - a;
    }
}

static void ScaleDown(const unsigned int *src, int sw, int sh,
                      unsigned int *dst, int dw, int dh,
                      int xnum, int xden, int ynum, int yden)
{
    int x, y, i, j;

    for (y = 0; y < dh; ++y)
    {
        int j0, j1;
        float wy0, wy1;

        Span(y, ynum, yden, sh, &j0, &j1, &wy0, &wy1);

        for (x = 0; x < dw; ++x)
        {
            int i0, i1;
            float wx0, wx1;
            float r = 0, g = 0, b = 0, a = 0, total = 0;

            Span(x, xnum, xden, sw, &i0, &i1, &wx0, &wx1);

            for (j = j0; j < j1; ++j)
            {
                float wy = j == j0 ? wy0 : j == j1 - 1 ? wy1 : 1.0f;

                for (i = i0; i < i1; ++i)
                {
                    float w = wy * (i == i0 ? wx0 : i == i1 - 1 ? wx1 : 1.0f);
                    unsigned int c = src[j * sw + i];
                    float ca = (c >> 24) * w;   // colour weighted by alpha

                    r += (c & 0xFF) * ca;
                    g += ((c >> 8) & 0xFF) * ca;
                    b += ((c >> 16) & 0xFF) * ca;
                    a += ca;
                    total += w;
                }
            }

            if (a > 0.0f)
            {
                unsigned int ia = (unsigned int) (a / total + 0.5f);

                dst[y * dw + x] = (ia << 24)
                    | ((unsigned int) (b / a + 0.5f) << 16)
                    | ((unsigned int) (g / a + 0.5f) << 8)
                    | (unsigned int) (r / a + 0.5f);
            }
            else
            {
                dst[y * dw + x] = 0;
            }
        }
    }
}

int PSP_ArtLoad(const char *name, int num, int den, psp_art_image_t *img)
{
    return PSP_ArtLoadXY(name, num, den, num, den, img);
}

int PSP_ArtLoadXY(const char *name, int xnum, int xden, int ynum, int yden,
                  psp_art_image_t *img)
{
    unsigned char *data;
    unsigned int size;
    png_image png;
    unsigned int *full;

    memset(img, 0, sizeof(*img));
    if (xnum <= 0 || xden <= 0 || ynum <= 0 || yden <= 0
        || (data = ReadPng(name, &size)) == NULL)
    {
        return 0;
    }

    memset(&png, 0, sizeof(png));
    png.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_memory(&png, data, size))
    {
        free(data);
        return 0;
    }

    png.format = PNG_FORMAT_RGBA;
    full = malloc(PNG_IMAGE_SIZE(png));
    if (full == NULL || !png_image_finish_read(&png, NULL, full, 0, NULL))
    {
        free(full);
        free(data);
        png_image_free(&png);
        return 0;
    }
    free(data);

    if (xnum == xden && ynum == yden)
    {
        img->w = png.width;
        img->h = png.height;
        img->pix = full;
        return 1;
    }

    img->w = (png.width * xnum + xden - 1) / xden;
    img->h = (png.height * ynum + yden - 1) / yden;
    img->pix = malloc(img->w * img->h * sizeof(unsigned int));
    if (img->pix != NULL)
    {
        ScaleDown(full, png.width, png.height, img->pix, img->w, img->h,
                  xnum, xden, ynum, yden);
    }
    free(full);
    return img->pix != NULL;
}

void PSP_ArtFree(psp_art_image_t *img)
{
    free(img->pix);
    memset(img, 0, sizeof(*img));
}

static int NearestColour(unsigned int c, const unsigned char *pal, int avoid)
{
    int r = c & 0xFF, g = (c >> 8) & 0xFF, b = (c >> 16) & 0xFF;
    int best = 0, best_d = 0x7FFFFFFF, i;

    for (i = 0; i < 256; ++i)
    {
        int dr = r - pal[i * 3], dg = g - pal[i * 3 + 1], db = b - pal[i * 3 + 2];
        int d = dr * dr + dg * dg + db * db;

        if (i != avoid && d < best_d)
        {
            best = i;
            best_d = d;
        }
    }
    return best;
}

void *PSP_ArtPatch(const char *name, int num, int den,
                   const unsigned char *playpal, int avoid_index)
{
    return PSP_ArtPatchXY(name, num, den, num, den, playpal, avoid_index);
}

void *PSP_ArtPatchXY(const char *name, int xnum, int xden, int ynum, int yden,
                     const unsigned char *playpal, int avoid_index)
{
    psp_art_image_t img;
    unsigned char *patch, *p;
    int x, y, size;

    if (!PSP_ArtLoadXY(name, xnum, xden, ynum, yden, &img))
    {
        return NULL;
    }
    if (img.h > 254)
    {
        PSP_ArtFree(&img);
        return NULL;
    }

    // Header (4 shorts), column offsets, then per column at most one post
    // per two pixels (4 bytes of overhead each) and the end marker.
    size = 8 + 4 * img.w + img.w * (img.h / 2 + 1) * 4 + img.w * img.h + img.w;
    patch = calloc(1, size);
    if (patch == NULL)
    {
        PSP_ArtFree(&img);
        return NULL;
    }

    // patch_t: width, height, leftoffset, topoffset (little-endian shorts).
    patch[0] = img.w & 0xFF;
    patch[1] = img.w >> 8;
    patch[2] = img.h & 0xFF;
    patch[3] = img.h >> 8;

    p = patch + 8 + 4 * img.w;
    for (x = 0; x < img.w; ++x)
    {
        int ofs = p - patch;

        memcpy(patch + 8 + 4 * x, &ofs, 4);

        y = 0;
        while (y < img.h)
        {
            int start, len;

            while (y < img.h && (img.pix[y * img.w + x] >> 24) < 128)
            {
                ++y;
            }
            if (y >= img.h)
            {
                break;
            }
            start = y;
            while (y < img.h && (img.pix[y * img.w + x] >> 24) >= 128)
            {
                ++y;
            }
            len = y - start;

            // A post: top row, length, a pad byte, the pixels, a pad byte.
            *p++ = start;
            *p++ = len;
            *p++ = 0;
            for (; start < y; ++start)
            {
                *p++ = NearestColour(img.pix[start * img.w + x], playpal,
                                     avoid_index);
            }
            *p++ = 0;
        }
        *p++ = 0xFF;
    }

    PSP_ArtFree(&img);
    return patch;
}
