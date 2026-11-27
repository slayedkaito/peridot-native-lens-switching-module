/*
 * peridot_patcher.c - Universal POCO F6 (peridot) SAT Logical Lens dynamic patcher
 * Author: amiaxf (slayedkaito)
 *
 * Subcommands:
 *   patch-camx       <src> <dst>  : Patch camxoverridesettings.txt
 *   patch-overlap    <src> <dst>  : Patch proj_overlap_config.json (add 2560x1920)
 *   patch-anchorsync <src> <dst>  : Patch libchifeature2.so / com.qti.chi.override.so
 *   patch-logtable   <src> <dst>  : Patch libchxlogicalcameratable.so (roleId 60 -> {63, 62})
 *   patch-camera-apk <src> <dst>  : Dynamically patch Lperidot; Photo SAT method in any Xiaomi Camera APK
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <zlib.h>

/* ===================== Utility I/O ===================== */

static uint8_t *read_entire_file(const char *path, size_t *out_len) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "ERR: cannot open %s for reading\n", path);
        return NULL;
    }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    if (sz < 0) {
        fclose(f);
        return NULL;
    }
    fseek(f, 0, SEEK_SET);
    uint8_t *buf = (uint8_t *)malloc((size_t)sz + 1);
    if (!buf) {
        fclose(f);
        return NULL;
    }
    if (sz > 0 && fread(buf, 1, (size_t)sz, f) != (size_t)sz) {
        free(buf);
        fclose(f);
        return NULL;
    }
    buf[sz] = 0;
    fclose(f);
    *out_len = (size_t)sz;
    return buf;
}

static int write_entire_file(const char *path, const uint8_t *buf, size_t len) {
    FILE *f = fopen(path, "wb");
    if (!f) {
        fprintf(stderr, "ERR: cannot open %s for writing\n", path);
        return -1;
    }
    if (len > 0 && fwrite(buf, 1, len, f) != len) {
        fclose(f);
        return -1;
    }
    fclose(f);
    return 0;
}

static inline uint16_t rd16(const uint8_t *p) {
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}
static inline uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static inline void wr16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xff);
    p[1] = (uint8_t)((v >> 8) & 0xff);
}
static inline void wr32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xff);
    p[1] = (uint8_t)((v >> 8) & 0xff);
    p[2] = (uint8_t)((v >> 16) & 0xff);
    p[3] = (uint8_t)((v >> 24) & 0xff);
}

/* ===================== Minimal SHA-1 (RFC 3174) ===================== */

typedef struct {
    uint32_t state[5];
    uint64_t count;
    uint8_t buffer[64];
} SHA1_CTX;

static inline uint32_t rol32(uint32_t v, int bits) {
    return (v << bits) | (v >> (32 - bits));
}

static void sha1_transform(uint32_t state[5], const uint8_t block[64]) {
    uint32_t w[80];
    for (int i = 0; i < 16; i++) {
        w[i] = ((uint32_t)block[i*4] << 24) | ((uint32_t)block[i*4+1] << 16) |
               ((uint32_t)block[i*4+2] << 8) | (uint32_t)block[i*4+3];
    }
    for (int i = 16; i < 80; i++) {
        w[i] = rol32(w[i-3] ^ w[i-8] ^ w[i-14] ^ w[i-16], 1);
    }
    uint32_t a = state[0], b = state[1], c = state[2], d = state[3], e = state[4];
    for (int i = 0; i < 80; i++) {
        uint32_t f, k;
        if (i < 20)      { f = (b & c) | ((~b) & d); k = 0x5A827999; }
        else if (i < 40) { f = b ^ c ^ d;            k = 0x6ED9EBA1; }
        else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDC; }
        else             { f = b ^ c ^ d;            k = 0xCA62C1D6; }
        uint32_t temp = rol32(a, 5) + f + e + k + w[i];
        e = d; d = c; c = rol32(b, 30); b = a; a = temp;
    }
    state[0] += a; state[1] += b; state[2] += c; state[3] += d; state[4] += e;
}

static void sha1_compute(const uint8_t *data, size_t len, uint8_t out[20]) {
    SHA1_CTX ctx;
    ctx.state[0] = 0x67452301;
    ctx.state[1] = 0xEFCDAB89;
    ctx.state[2] = 0x98BADCFE;
    ctx.state[3] = 0x10325476;
    ctx.state[4] = 0xC3D2E1F0;
    ctx.count = (uint64_t)len * 8;

    size_t i = 0;
    while (i + 64 <= len) {
        sha1_transform(ctx.state, data + i);
        i += 64;
    }
    uint8_t pad[128];
    memset(pad, 0, sizeof(pad));
    size_t rem = len - i;
    if (rem > 0) memcpy(pad, data + i, rem);
    pad[rem] = 0x80;
    size_t pad_len = (rem < 56) ? 64 : 128;
    for (int j = 0; j < 8; j++) {
        pad[pad_len - 1 - j] = (uint8_t)((ctx.count >> (j * 8)) & 0xff);
    }
    sha1_transform(ctx.state, pad);
    if (pad_len == 128) sha1_transform(ctx.state, pad + 64);

    for (int j = 0; j < 5; j++) {
        out[j*4]     = (uint8_t)((ctx.state[j] >> 24) & 0xff);
        out[j*4 + 1] = (uint8_t)((ctx.state[j] >> 16) & 0xff);
        out[j*4 + 2] = (uint8_t)((ctx.state[j] >> 8) & 0xff);
        out[j*4 + 3] = (uint8_t)(ctx.state[j] & 0xff);
    }
}

/* ===================== 1. patch-camx ===================== */

static int cmd_patch_camx_ex(const char *src, const char *dst, bool smooth_mode) {
    size_t len = 0;
    uint8_t *buf = read_entire_file(src, &len);
    if (!buf) return 1;

    FILE *out = fopen(dst, "wb");
    if (!out) { free(buf); return 1; }

    bool seen_mfl = false, seen_btn_en = false, seen_min_vid = false, seen_zoom_btn = false;

    char *p = (char *)buf;
    char *end = p + len;
    while (p < end) {
        char *nl = memchr(p, '\n', (size_t)(end - p));
        size_t llen = nl ? (size_t)(nl - p) : (size_t)(end - p);
        if (llen > 0 && p[llen - 1] == '\r') llen--;

        char line[1024];
        if (llen < sizeof(line) - 1) {
            memcpy(line, p, llen);
            line[llen] = '\0';
        } else {
            fwrite(p, 1, llen, out);
            fputc('\n', out);
            p = nl ? nl + 1 : end;
            continue;
        }

        if (strncmp(line, "enableMFLOEMCustomization=", 26) == 0) {
            fprintf(out, "enableMFLOEMCustomization=FALSE\n");
            seen_mfl = true;
        } else if (strncmp(line, "enableSatZoomingButton=", 23) == 0) {
            fprintf(out, "enableSatZoomingButton=TRUE\n");
            seen_btn_en = true;
        } else if (strncmp(line, "minDigitalZoomVideo=", 20) == 0) {
            fprintf(out, "minDigitalZoomVideo=0.6\n");
            seen_min_vid = true;
        } else if (strncmp(line, "satZoomButton=", 14) == 0) {
            const char *val = line + 14;
            const char *bar = strchr(val, '|');
            if (bar) {
                size_t left_len = (size_t)(bar - val);
                const char *right = bar + 1;
                fprintf(out, "satZoomButton=");
                if (strncmp(val, "0.6:", 4) != 0) fprintf(out, "0.6:");
                fwrite(val, 1, left_len, out);
                fputc('|', out);
                if (strncmp(right, "0.6:", 4) != 0) fprintf(out, "0.6:");
                fprintf(out, "%s\n", right);
            } else {
                fprintf(out, "satZoomButton=%s%s\n", strncmp(val, "0.6:", 4) == 0 ? "" : "0.6:", val);
            }
            seen_zoom_btn = true;
        } else {
            fwrite(line, 1, llen, out);
            fputc('\n', out);
        }
        p = nl ? nl + 1 : end;
    }

    if (!seen_mfl)      fprintf(out, "enableMFLOEMCustomization=FALSE\n");
    if (!seen_btn_en)   fprintf(out, "enableSatZoomingButton=TRUE\n");
    if (!seen_min_vid)  fprintf(out, "minDigitalZoomVideo=0.6\n");
    if (!seen_zoom_btn) fprintf(out, "satZoomButton=0.6:1:2:3.2:5:10:20|0.6:1:2:3.2:5:10:15\n");

    fclose(out);
    free(buf);
    printf("OK: patched camxoverridesettings%s -> %s\n", smooth_mode ? " (smooth cinema)" : "", dst);
    return 0;
}

static int cmd_patch_camx(const char *src, const char *dst) {
    return cmd_patch_camx_ex(src, dst, false);
}

/* ===================== 2. patch-overlap ===================== */

static int cmd_patch_overlap(const char *src, const char *dst) {
    size_t len = 0;
    uint8_t *buf = read_entire_file(src, &len);
    if (!buf) return 1;

    const char *text = (const char *)buf;
    const char *key = strstr(text, "\"CAMX__STANDARD_IMAGE_SIZES\"");
    if (!key) {
        fprintf(stderr, "ERR: CAMX__STANDARD_IMAGE_SIZES not found in %s\n", src);
        free(buf);
        return 1;
    }
    const char *bracket = strchr(key, '[');
    const char *end_bracket = bracket ? strchr(bracket, ']') : NULL;
    if (!bracket || !end_bracket) {
        fprintf(stderr, "ERR: malformed CAMX__STANDARD_IMAGE_SIZES array in %s\n", src);
        free(buf);
        return 1;
    }

    /* Check if 2560 and 1920 already present inside this array */
    bool has_2560 = false;
    for (const char *q = bracket; q < end_bracket - 20; q++) {
        if (strncmp(q, "2560", 4) == 0) {
            /* Check if 1920 appears within next 40 chars */
            for (const char *r = q; r < q + 45 && r < end_bracket; r++) {
                if (strncmp(r, "1920", 4) == 0) { has_2560 = true; break; }
            }
        }
    }

    FILE *out = fopen(dst, "wb");
    if (!out) { free(buf); return 1; }
    if (has_2560) {
        fwrite(buf, 1, len, out);
        printf("OK: proj_overlap_config already contains 2560x1920 -> %s\n", dst);
    } else {
        size_t prefix_len = (size_t)((bracket + 1) - text);
        const char *ins = "\n        { \"width\": 2560, \"height\": 1920, \"note\": \"4:3 SAT\" },";
        fwrite(text, 1, prefix_len, out);
        fwrite(ins, 1, strlen(ins), out);
        fwrite(text + prefix_len, 1, len - prefix_len, out);
        printf("OK: inserted 2560x1920 into proj_overlap_config -> %s\n", dst);
    }
    fclose(out);
    free(buf);
    return 0;
}

/* ===================== 3. patch-anchorsync ===================== */

static int cmd_patch_anchorsync(const char *src, const char *dst) {
    size_t len = 0;
    uint8_t *buf = read_entire_file(src, &len);
    if (!buf) return 1;

    /*
     * Target sequence in ChiFeature2Base::PopulateVirtualBufferNegotiationOptions:
     *   mul w25, w20, w21  (0x1b157e99)
     *   mul w24, w19, w26  (0x1b1a7e78)
     *   cmp w25, w24       (0x6b18033f)
     *   b.hi <bad_dims>    ((insn & 0xff00001f) == 0x54000008)
     * Patched: b.hi -> nop (0xd503201f)
     */
    size_t match_off = 0;
    int match_cnt = 0;
    bool already_patched = false;

    /* Pass 1: Exact register pattern (masked b.hi target) */
    for (size_t off = 0; off + 20 <= len; off += 4) {
        uint32_t i0 = rd32(buf + off);
        uint32_t i1 = rd32(buf + off + 4);
        uint32_t i2 = rd32(buf + off + 8);
        uint32_t i3 = rd32(buf + off + 12);
        if (i0 == 0x1b157e99 && i1 == 0x1b1a7e78 && i2 == 0x6b18033f) {
            if ((i3 & 0xff00001fU) == 0x54000008U) {
                match_off = off + 12;
                match_cnt++;
            } else if (i3 == 0xd503201fU) {
                already_patched = true;
                match_off = off + 12;
                match_cnt++;
            }
        }
    }

    /* Pass 2: Register-agnostic fallback for different compiler builds:
     *   cbz w?, <skip>  ((i_prev & 0xff000000) == 0x34000000)
     *   mul wA, wB, wC  ((i0 & 0xffe0fc00) == 0x1b007c00)
     *   mul wD, wE, wF  ((i1 & 0xffe0fc00) == 0x1b007c00)
     *   cmp wA, wD      ((i2 & 0xffe0fc1f) == 0x6b00001f)
     *   b.hi <target>   ((i3 & 0xff00001f) == 0x54000008)
     */
    if (match_cnt == 0) {
        for (size_t off = 4; off + 20 <= len; off += 4) {
            uint32_t ip = rd32(buf + off - 4);
            uint32_t i0 = rd32(buf + off);
            uint32_t i1 = rd32(buf + off + 4);
            uint32_t i2 = rd32(buf + off + 8);
            uint32_t i3 = rd32(buf + off + 12);
            if ((ip & 0xff000000U) != 0x34000000U) continue;
            if ((i0 & 0xffe0fc00U) != 0x1b007c00U) continue;
            if ((i1 & 0xffe0fc00U) != 0x1b007c00U) continue;
            if ((i2 & 0xffe0fc1fU) != 0x6b00001fU) continue;
            uint32_t rA = i0 & 0x1f;
            uint32_t rD = i1 & 0x1f;
            uint32_t rn = (i2 >> 5) & 0x1f;
            uint32_t rm = (i2 >> 16) & 0x1f;
            if (!((rn == rA && rm == rD) || (rn == rD && rm == rA))) continue;
            if ((i3 & 0xff00001fU) == 0x54000008U) {
                match_off = off + 12;
                match_cnt++;
            } else if (i3 == 0xd503201fU) {
                already_patched = true;
                match_off = off + 12;
                match_cnt++;
            }
        }
    }

    if (match_cnt != 1) {
        fprintf(stderr, "ERR: anchorsync pattern match_cnt=%d in %s (expected 1)\n", match_cnt, src);
        free(buf);
        return 1;
    }

    if (!already_patched) {
        wr32(buf + match_off, 0xd503201fU);
    }
    int rc = write_entire_file(dst, buf, len);
    free(buf);
    if (rc == 0) {
        printf("OK: patched anchorsync at 0x%zx (%s) -> %s\n",
               match_off, already_patched ? "already nop" : "b.hi -> nop", dst);
    }
    return rc;
}

/* ===================== 4. patch-logtable ===================== */

static int cmd_patch_logtable(const char *src, const char *dst) {
    size_t len = 0;
    uint8_t *buf = read_entire_file(src, &len);
    if (!buf) return 1;

    /*
     * Stock sequence for roleId 60 (0x3c) -> {63}:
     *  +0x00: 5280078e  mov w14, #0x3c
     *  +0x04: aa0003f5  mov x21, x0
     *  +0x08: b900200e  str w14, [x0, #0x20]
     *  +0x0c: 52800080  mov w0, #0x4          --> 52800100 (mov w0, #0x8)
     *  +0x10: 94xxxxxx  bl <operator new>     (preserved!)
     *  +0x14: 528007f7  mov w23, #0x3f
     *  +0x18: f90016a0  str x0, [x21, #0x28]
     *  +0x1c: aa1303f6  mov x22, x19
     *  +0x20: aa1303e6  mov x6, x19
     *  +0x24: aa1503e1  mov x1, x21
     *  +0x28: a9007ebf  stp xzr, xzr, [x21, #0x0]  (bf7e00a9)
     *  +0x2c: b8004417  str w23, [x0], #4
     *  +0x30: a90302a0  stp x0, x0, [x21, #0x30]
     *  +0x34: aa1503e0  mov x0, x21
     *  +0x38: f8030ed5  ...
     *  +0x3c: f8038cd5  ...
     *  +0x40: f9000aa6  str x6, [x21, #0x10]
     *  +0x44: 94xxxxxx  bl <push_back>        (preserved!)
     */
    const uint32_t stock_body[10] = {
        0xaa1303f6, 0xaa1303e6, 0xaa1503e1, 0xa9007ebf, 0xb8004417,
        0xa90302a0, 0xaa1503e0, 0xf8030ed5, 0xf8038cd5, 0xf9000aa6
    };
    const uint32_t patch_body[10] = {
        0x528007ce, 0x28813817, 0xa90302a0, 0xa9007ebf, 0x9100c276,
        0xa90056d5, 0x910022c6, 0xf9000aa6, 0xaa1503e0, 0xaa1503e1
    };

    size_t match_off = 0;
    int match_cnt = 0;
    bool already_patched = false;

    for (size_t off = 0; off + 0x48 <= len; off += 4) {
        if (rd32(buf + off + 0x00) != 0x5280078e) continue;
        if (rd32(buf + off + 0x04) != 0xaa0003f5) continue;
        if (rd32(buf + off + 0x08) != 0xb900200e) continue;
        uint32_t alloc_sz = rd32(buf + off + 0x0c);
        uint32_t bl1 = rd32(buf + off + 0x10);
        uint32_t bl2 = rd32(buf + off + 0x44);
        if ((bl1 & 0xfc000000U) != 0x94000000U) continue;
        if ((bl2 & 0xfc000000U) != 0x94000000U) continue;
        if (rd32(buf + off + 0x14) != 0x528007f7) continue;
        if (rd32(buf + off + 0x18) != 0xf90016a0) continue;

        bool is_stock = (alloc_sz == 0x52800080);
        bool is_patch = (alloc_sz == 0x52800100);
        for (int k = 0; k < 10; k++) {
            uint32_t w = rd32(buf + off + 0x1c + k * 4);
            if (w != stock_body[k]) is_stock = false;
            if (w != patch_body[k]) is_patch = false;
        }
        if (is_stock || is_patch) {
            match_off = off;
            match_cnt++;
            if (is_patch) already_patched = true;
        }
    }

    if (match_cnt != 1) {
        fprintf(stderr, "ERR: logicalcameratable roleId 60 pattern match_cnt=%d in %s\n", match_cnt, src);
        free(buf);
        return 1;
    }

    if (!already_patched) {
        wr32(buf + match_off + 0x0c, 0x52800100U);
        for (int k = 0; k < 10; k++) {
            wr32(buf + match_off + 0x1c + k * 4, patch_body[k]);
        }
    }
    int rc = write_entire_file(dst, buf, len);
    free(buf);
    if (rc == 0) {
        printf("OK: patched logicalcameratable at 0x%zx (%s) -> %s\n",
               match_off, already_patched ? "already patched" : "roleId 60 -> {63, 62}", dst);
    }
    return rc;
}

/* ===================== 5. patch-camera-apk (Universal DEX + ZIP) ===================== */

typedef struct {
    char *name;
    uint16_t name_len;
    uint16_t method;
    uint16_t mod_time;
    uint16_t mod_date;
    uint32_t crc32_val;
    uint32_t comp_size;
    uint32_t uncomp_size;
    uint32_t local_off;
    uint16_t flags;
    uint16_t version_made;
    uint16_t version_need;
    uint16_t int_attr;
    uint32_t ext_attr;
    uint8_t *extra_cd;
    uint16_t extra_cd_len;
    uint8_t *comment;
    uint16_t comment_len;
} ZipEntry;

static uint32_t read_uleb128(const uint8_t *buf, size_t len, size_t *pos) {
    uint32_t res = 0;
    int shift = 0;
    while (*pos < len) {
        uint8_t b = buf[(*pos)++];
        res |= (uint32_t)(b & 0x7f) << shift;
        if ((b & 0x80) == 0) break;
        shift += 7;
    }
    return res;
}

typedef struct {
    uint8_t *data;
    size_t len;
    uint32_t str_cnt, str_off;
    uint32_t typ_cnt, typ_off;
    uint32_t pro_cnt, pro_off;
    uint32_t fld_cnt, fld_off;
    uint32_t met_cnt, met_off;
    uint32_t cls_cnt, cls_off;
    const char **strings;
} DexFile;

static bool dex_load(DexFile *d, uint8_t *data, size_t len) {
    memset(d, 0, sizeof(*d));
    if (len < 112 || memcmp(data, "dex\n", 4) != 0) return false;
    d->data = data;
    d->len = len;
    d->str_cnt = rd32(data + 56); d->str_off = rd32(data + 60);
    d->typ_cnt = rd32(data + 64); d->typ_off = rd32(data + 68);
    d->pro_cnt = rd32(data + 72); d->pro_off = rd32(data + 76);
    d->fld_cnt = rd32(data + 80); d->fld_off = rd32(data + 84);
    d->met_cnt = rd32(data + 88); d->met_off = rd32(data + 92);
    d->cls_cnt = rd32(data + 96); d->cls_off = rd32(data + 100);
    d->strings = (const char **)calloc(d->str_cnt, sizeof(const char *));
    if (!d->strings) return false;
    for (uint32_t i = 0; i < d->str_cnt; i++) {
        size_t pos = rd32(data + d->str_off + i * 4);
        read_uleb128(data, len, &pos);
        d->strings[i] = (const char *)(data + pos);
    }
    return true;
}

static void dex_free(DexFile *d) {
    free(d->strings);
    free(d->data);
    memset(d, 0, sizeof(*d));
}

static const char *dex_type_name(const DexFile *d, uint32_t tidx) {
    if (tidx >= d->typ_cnt) return "";
    uint32_t sidx = rd32(d->data + d->typ_off + tidx * 4);
    return (sidx < d->str_cnt) ? d->strings[sidx] : "";
}

static const char *dex_proto_shorty(const DexFile *d, uint32_t pidx) {
    if (pidx >= d->pro_cnt) return "";
    uint32_t sidx = rd32(d->data + d->pro_off + pidx * 12);
    return (sidx < d->str_cnt) ? d->strings[sidx] : "";
}

static bool dex_method_has_sat_caller_string(const DexFile *d, const uint8_t *code, uint32_t insns_units) {
    size_t bytes = (size_t)insns_units * 2;
    for (size_t k = 0; k + 4 <= bytes; k += 2) {
        if (code[k] == 0x1a) { /* const-string */
            uint16_t si = rd16(code + k + 2);
            if (si < d->str_cnt) {
                const char *s = d->strings[si];
                if (strstr(s, "getSATCameraId") ||
                    strstr(s, "!isSupportedOpticalZoom") ||
                    strstr(s, "getSupportedBackZoomOuterValues")) {
                    return true;
                }
            }
        }
    }
    return false;
}

static bool dex_any_caller_has_sat_string(const DexFile *dexes, int ndex, const char *wrap_cls, const char *wrap_name) {
    for (int di = 0; di < ndex; di++) {
        const DexFile *d = &dexes[di];
        /* Find method_id for wrap_cls->wrap_name()Z in this dex */
        int target_mid = -1;
        for (uint32_t m = 0; m < d->met_cnt; m++) {
            uint16_t ci = rd16(d->data + d->met_off + m * 8);
            uint16_t pi = rd16(d->data + d->met_off + m * 8 + 2);
            uint32_t ni = rd32(d->data + d->met_off + m * 8 + 4);
            if (strcmp(dex_type_name(d, ci), wrap_cls) == 0 &&
                strcmp(d->strings[ni], wrap_name) == 0 &&
                strcmp(dex_proto_shorty(d, pi), "Z") == 0) {
                target_mid = (int)m;
                break;
            }
        }
        if (target_mid < 0) continue;

        /* Scan all methods in this dex calling target_mid */
        for (uint32_t ci = 0; ci < d->cls_cnt; ci++) {
            uint32_t cdata = rd32(d->data + d->cls_off + ci * 32 + 24);
            if (cdata == 0 || cdata >= d->len) continue;
            size_t pos = cdata;
            uint32_t sf = read_uleb128(d->data, d->len, &pos);
            uint32_t if_ = read_uleb128(d->data, d->len, &pos);
            uint32_t dm = read_uleb128(d->data, d->len, &pos);
            uint32_t vm = read_uleb128(d->data, d->len, &pos);
            for (uint32_t x = 0; x < sf + if_; x++) {
                read_uleb128(d->data, d->len, &pos);
                read_uleb128(d->data, d->len, &pos);
            }
            for (int pass = 0; pass < 2; pass++) {
                uint32_t cnt = (pass == 0) ? dm : vm;
                for (uint32_t x = 0; x < cnt; x++) {
                    (void)read_uleb128(d->data, d->len, &pos);
                    read_uleb128(d->data, d->len, &pos);
                    uint32_t coff = read_uleb128(d->data, d->len, &pos);
                    if (coff == 0 || coff + 16 >= d->len) continue;
                    uint32_t isz = rd32(d->data + coff + 12);
                    const uint8_t *code = d->data + coff + 16;
                    if (coff + 16 + (size_t)isz * 2 > d->len) continue;
                    bool calls_wrap = false;
                    for (size_t k = 0; k + 4 <= (size_t)isz * 2; k += 2) {
                        uint8_t op = code[k];
                        if (op == 0x6e || op == 0x6f || op == 0x74 || op == 0x75) {
                            if (rd16(code + k + 2) == (uint16_t)target_mid) {
                                calls_wrap = true;
                                break;
                            }
                        }
                    }
                    if (calls_wrap && dex_method_has_sat_caller_string(d, code, isz)) {
                        return true;
                    }
                }
            }
        }
    }
    return false;
}

static bool extract_zip_entry(const uint8_t *apk, size_t apk_len, const ZipEntry *e, uint8_t **out_buf, size_t *out_len) {
    if ((size_t)e->local_off + 30 > apk_len) return false;
    const uint8_t *lh = apk + e->local_off;
    if (rd32(lh) != 0x04034b50U) return false;
    uint16_t lnlen = rd16(lh + 26);
    uint16_t lxlen = rd16(lh + 28);
    size_t data_off = (size_t)e->local_off + 30 + lnlen + lxlen;
    if (data_off + e->comp_size > apk_len) return false;

    uint8_t *buf = (uint8_t *)malloc(e->uncomp_size);
    if (!buf) return false;
    if (e->method == 0) {
        memcpy(buf, apk + data_off, e->uncomp_size);
    } else if (e->method == 8) {
        z_stream zs;
        memset(&zs, 0, sizeof(zs));
        zs.next_in = (Bytef *)(apk + data_off);
        zs.avail_in = e->comp_size;
        zs.next_out = buf;
        zs.avail_out = e->uncomp_size;
        if (inflateInit2(&zs, -MAX_WBITS) != Z_OK) { free(buf); return false; }
        int ret = inflate(&zs, Z_FINISH);
        inflateEnd(&zs);
        if (ret != Z_STREAM_END || zs.total_out != e->uncomp_size) { free(buf); return false; }
    } else {
        free(buf);
        return false;
    }
    *out_buf = buf;
    *out_len = e->uncomp_size;
    return true;
}

static uint8_t *deflate_raw(const uint8_t *src, size_t src_len, size_t *out_len) {
    uLong bound = compressBound((uLong)src_len) + 64;
    uint8_t *dst = (uint8_t *)malloc(bound);
    if (!dst) return NULL;
    z_stream zs;
    memset(&zs, 0, sizeof(zs));
    if (deflateInit2(&zs, Z_DEFAULT_COMPRESSION, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY) != Z_OK) {
        free(dst);
        return NULL;
    }
    zs.next_in = (Bytef *)src;
    zs.avail_in = (uInt)src_len;
    zs.next_out = dst;
    zs.avail_out = (uInt)bound;
    int ret = deflate(&zs, Z_FINISH);
    deflateEnd(&zs);
    if (ret != Z_STREAM_END) {
        free(dst);
        return NULL;
    }
    *out_len = zs.total_out;
    return dst;
}

static int dex_find_string_id(const DexFile *d, const char *s) {
    for (uint32_t i = 0; i < d->str_cnt; i++) {
        if (strcmp(d->strings[i], s) == 0) return (int)i;
    }
    return -1;
}

static int dex_find_method_id(const DexFile *d, const char *cls, const char *name, const char *shorty) {
    for (uint32_t m = 0; m < d->met_cnt; m++) {
        uint16_t ci = rd16(d->data + d->met_off + m * 8);
        uint16_t pi = rd16(d->data + d->met_off + m * 8 + 2);
        uint32_t ni = rd32(d->data + d->met_off + m * 8 + 4);
        if (strcmp(dex_type_name(d, ci), cls) == 0 &&
            strcmp(d->strings[ni], name) == 0 &&
            (!shorty || strcmp(dex_proto_shorty(d, pi), shorty) == 0)) {
            return (int)m;
        }
    }
    return -1;
}

static int dex_hook_pref_onresume(DexFile *d, const char *dex_name) {
    /* 100% in-place hook inside BasePreferenceFragment's Log.v("BasePreferenceFragment", "no need update preference for " + key)
     * (46 bytes available -> replaced with 26-byte Class.forName("onResume").newInstance().toString() + NOPs).
     * Zero code_off / map_list changes -> guaranteed ART DexFileVerifier pass! */
    int sid_cls    = dex_find_string_id(d, "onResume");
    int sid_needle = dex_find_string_id(d, "no need update preference for ");
    int m_forname  = dex_find_method_id(d, "Ljava/lang/Class;", "forName", "LL");
    int m_newinst  = dex_find_method_id(d, "Ljava/lang/Class;", "newInstance", "L");
    int m_tostr    = dex_find_method_id(d, "Ljava/lang/Object;", "toString", "L");
    int m_logv     = dex_find_method_id(d, "Lcom/android/camera/log/Log;", "v", "VLL");
    if (sid_cls < 0 || sid_needle < 0 || m_forname < 0 || m_newinst < 0 || m_tostr < 0 || m_logv < 0) {
        return 0;
    }

    int hooked = 0;
    for (uint32_t ci = 0; ci < d->cls_cnt; ci++) {
        uint32_t ctid = rd32(d->data + d->cls_off + ci * 32);
        const char *cname = dex_type_name(d, ctid);
        if (strstr(cname, "BasePreferenceFragment;") == NULL &&
            strstr(cname, "CameraPreferenceFragment;") == NULL) continue;

        uint32_t cdata = rd32(d->data + d->cls_off + ci * 32 + 24);
        if (cdata == 0 || cdata >= d->len) continue;
        size_t pos = cdata;
        uint32_t sf = read_uleb128(d->data, d->len, &pos);
        uint32_t if_ = read_uleb128(d->data, d->len, &pos);
        uint32_t dm = read_uleb128(d->data, d->len, &pos);
        uint32_t vm = read_uleb128(d->data, d->len, &pos);
        for (uint32_t x = 0; x < sf + if_; x++) {
            read_uleb128(d->data, d->len, &pos);
            read_uleb128(d->data, d->len, &pos);
        }
        for (int pass = 0; pass < 2; pass++) {
            uint32_t cnt = (pass == 0) ? dm : vm;
            for (uint32_t x = 0; x < cnt; x++) {
                (void)read_uleb128(d->data, d->len, &pos);
                read_uleb128(d->data, d->len, &pos);
                uint32_t coff = read_uleb128(d->data, d->len, &pos);
                if (coff == 0 || coff + 16 >= d->len) continue;
                uint32_t isz = rd32(d->data + coff + 12);
                size_t clen = (size_t)isz * 2;
                if (coff + 16 + clen > d->len) continue;
                uint8_t *code = d->data + coff + 16;

                for (size_t k = 4; k + 30 <= clen; k += 2) {
                    if (code[k] == 0x1a && rd16(code + k + 2) == (uint16_t)sid_needle && code[k - 4] == 0x22) {
                        uint8_t vreg = code[k - 3];
                        if (vreg >= 16) continue;
                        size_t start = k - 4;
                        size_t end_off = 0;
                        for (size_t j = k + 4; j + 6 <= clen && j <= k + 56; j += 2) {
                            if (code[j] == 0x71 && rd16(code + j + 2) == (uint16_t)m_logv) {
                                end_off = j + 6;
                                break;
                            }
                        }
                        if (end_off >= start + 26) {
                            uint8_t *p = code + start;
                            /* const-string vreg, "onResume" */
                            p[0]=0x1a; p[1]=vreg; wr16(p+2, (uint16_t)sid_cls); p+=4;
                            /* invoke-static {vreg}, Class.forName(String) */
                            p[0]=0x71; p[1]=0x10; wr16(p+2, (uint16_t)m_forname); p[4]=vreg; p[5]=0x00; p+=6;
                            /* move-result-object vreg */
                            p[0]=0x0c; p[1]=vreg; p+=2;
                            /* invoke-virtual {vreg}, Class.newInstance() */
                            p[0]=0x6e; p[1]=0x10; wr16(p+2, (uint16_t)m_newinst); p[4]=vreg; p[5]=0x00; p+=6;
                            /* move-result-object vreg */
                            p[0]=0x0c; p[1]=vreg; p+=2;
                            /* invoke-virtual {vreg}, Object.toString() */
                            p[0]=0x6e; p[1]=0x10; wr16(p+2, (uint16_t)m_tostr); p[4]=vreg; p[5]=0x00; p+=6;
                            /* NOP pad remaining bytes */
                            memset(p, 0, (code + end_off) - p);
                            printf("OK: in-place General zoom slider hook in %s (%s, %zuB)\n", cname, dex_name, end_off - start);
                            hooked++;
                            break;
                        }
                    }
                }
            }
        }
    }
    return hooked;
}

static int dex_patch_livephoto(DexFile *d, const char *dex_name) {
    /* Universal HyperOS / Leica / AOSP MiCam Live Photo (LiveShot) enabler:
     * Locates the boolean gate referencing "ro.product.camera.livephoto.support" or
     * "isDeviceSupportLivePhoto isSupportByMeminfo " and patches entry to return true (12 10 0f 00). */
    int sid_prop = dex_find_string_id(d, "ro.product.camera.livephoto.support");
    int sid_mem  = dex_find_string_id(d, "isDeviceSupportLivePhoto isSupportByMeminfo ");
    if (sid_prop < 0 && sid_mem < 0) return 0;

    /* Find Ljava/lang/Boolean;->TRUE field_id for Kotlin Function0<Boolean>.invoke()L (HyperOS 4 Camera 6.6) */
    int fid_true = -1;
    for (uint32_t f = 0; f < d->fld_cnt; f++) {
        uint16_t ci = rd16(d->data + d->fld_off + f * 8);
        uint32_t ni = rd32(d->data + d->fld_off + f * 8 + 4);
        if (strcmp(dex_type_name(d, ci), "Ljava/lang/Boolean;") == 0 &&
            strcmp(d->strings[ni], "TRUE") == 0) {
            fid_true = (int)f;
            break;
        }
    }

    int patched = 0;
    for (uint32_t ci = 0; ci < d->cls_cnt; ci++) {
        uint32_t ctid = rd32(d->data + d->cls_off + ci * 32);
        uint32_t cdata = rd32(d->data + d->cls_off + ci * 32 + 24);
        if (cdata == 0 || cdata >= d->len) continue;
        size_t pos = cdata;
        uint32_t sf = read_uleb128(d->data, d->len, &pos);
        uint32_t if_ = read_uleb128(d->data, d->len, &pos);
        uint32_t dm = read_uleb128(d->data, d->len, &pos);
        uint32_t vm = read_uleb128(d->data, d->len, &pos);
        for (uint32_t x = 0; x < sf + if_; x++) {
            read_uleb128(d->data, d->len, &pos);
            read_uleb128(d->data, d->len, &pos);
        }
        for (int pass = 0; pass < 2; pass++) {
            uint32_t cnt = (pass == 0) ? dm : vm;
            uint32_t mid = 0;
            for (uint32_t x = 0; x < cnt; x++) {
                mid += read_uleb128(d->data, d->len, &pos);
                read_uleb128(d->data, d->len, &pos);
                uint32_t coff = read_uleb128(d->data, d->len, &pos);
                if (coff == 0 || coff + 16 >= d->len) continue;
                uint16_t pi = rd16(d->data + d->met_off + mid * 8 + 2);
                const char *sh = dex_proto_shorty(d, pi);
                bool is_bool = (strcmp(sh, "Z") == 0);
                bool is_obj  = (strcmp(sh, "L") == 0 && fid_true >= 0);
                if (!is_bool && !is_obj) continue;

                uint16_t tries = rd16(d->data + coff + 6);
                uint32_t isz   = rd32(d->data + coff + 12);
                size_t clen    = (size_t)isz * 2;
                uint32_t need_cu = is_bool ? 2 : 3;
                if (isz < need_cu || coff + 16 + clen > d->len) continue;
                uint8_t *code = d->data + coff + 16;

                bool hit = false;
                for (size_t k = 0; k + 4 <= clen; k += 2) {
                    if (code[k] == 0x1a) {
                        uint16_t si = rd16(code + k + 2);
                        if ((sid_prop >= 0 && si == (uint16_t)sid_prop) ||
                            (sid_mem >= 0 && si == (uint16_t)sid_mem)) {
                            hit = true;
                            break;
                        }
                    }
                }
                if (!hit) continue;

                /* Ensure entry bytes are outside any try_item */
                if (tries > 0) {
                    size_t pad = (isz & 1U) ? 2 : 0;
                    size_t tpos = coff + 16 + clen + pad;
                    if (tpos + 4 > d->len || rd32(d->data + tpos) < need_cu) continue;
                }

                uint32_t ni = rd32(d->data + d->met_off + mid * 8 + 4);
                if (is_bool) {
                    code[0] = 0x12; code[1] = 0x10; /* const/4 v0, 1 */
                    code[2] = 0x0f; code[3] = 0x00; /* return v0 */
                    printf("OK: unlocked Live Photo in %s->%s()Z (%s)\n",
                           dex_type_name(d, ctid), d->strings[ni], dex_name);
                } else {
                    code[0] = 0x62; code[1] = 0x00; wr16(code + 2, (uint16_t)fid_true); /* sget-object v0, Boolean.TRUE */
                    code[4] = 0x11; code[5] = 0x00;                                     /* return-object v0 */
                    printf("OK: unlocked Live Photo (Kotlin) in %s->%s()L (%s)\n",
                           dex_type_name(d, ctid), d->strings[ni], dex_name);
                }
                patched++;
            }
        }
    }
    return patched;
}

static int dex_patch_smooth_zoom(DexFile *d, const char *dex_name, bool dynamic_slider) {
    /* Find type/method IDs for LinearInterpolator, FastOutSlowInInterpolator (or AccelerateDecelerate),
     * and ValueAnimator.{setFloatValues, setDuration}. */
    int lin_tid = -1, lin_init = -1;
    int smooth_tid = -1, smooth_init = -1;
    int accd_tid = -1, accd_init = -1;
    int va_set_dur = -1, va_set_flt = -1, va_rem_upd = -1, va_set_int = -1;

    for (uint32_t ti = 0; ti < d->typ_cnt; ti++) {
        const char *tn = dex_type_name(d, ti);
        if (strcmp(tn, "Landroid/view/animation/LinearInterpolator;") == 0) lin_tid = (int)ti;
        else if (strcmp(tn, "Landroidx/interpolator/view/animation/FastOutSlowInInterpolator;") == 0) smooth_tid = (int)ti;
        else if (strcmp(tn, "Landroid/view/animation/AccelerateDecelerateInterpolator;") == 0) accd_tid = (int)ti;
    }
    for (uint32_t m = 0; m < d->met_cnt; m++) {
        uint16_t ci = rd16(d->data + d->met_off + m * 8);
        uint16_t pi = rd16(d->data + d->met_off + m * 8 + 2);
        uint32_t ni = rd32(d->data + d->met_off + m * 8 + 4);
        const char *cn = dex_type_name(d, ci);
        const char *mn = d->strings[ni];
        const char *sh = dex_proto_shorty(d, pi);
        if ((int)ci == lin_tid && strcmp(mn, "<init>") == 0 && strcmp(sh, "V") == 0) lin_init = (int)m;
        else if ((int)ci == smooth_tid && strcmp(mn, "<init>") == 0 && strcmp(sh, "V") == 0) smooth_init = (int)m;
        else if ((int)ci == accd_tid && strcmp(mn, "<init>") == 0 && strcmp(sh, "V") == 0) accd_init = (int)m;
        else if (strcmp(cn, "Landroid/animation/ValueAnimator;") == 0) {
            if (strcmp(mn, "setDuration") == 0) va_set_dur = (int)m;
            else if (strcmp(mn, "setFloatValues") == 0) va_set_flt = (int)m;
            else if (strcmp(mn, "removeAllUpdateListeners") == 0) va_rem_upd = (int)m;
            else if (strcmp(mn, "setInterpolator") == 0) va_set_int = (int)m;
        }
    }
    if (smooth_tid < 0 || smooth_init < 0) {
        smooth_tid = accd_tid;
        smooth_init = accd_init;
    }
    if (va_set_dur < 0) return 0;

    int total_patches = 0;
    for (uint32_t ci = 0; ci < d->cls_cnt; ci++) {
        uint32_t ctid = rd32(d->data + d->cls_off + ci * 32);
        const char *cname = dex_type_name(d, ctid);
        bool is_zoom_ui = (strstr(cname, "HorizontalZoomView;") != NULL ||
                           strstr(cname, "HorizontalScopeZoomView;") != NULL ||
                           strstr(cname, "ZoomRatioToggleView;") != NULL ||
                           strstr(cname, "ZoomViewMM;") != NULL);
        bool is_dolly = (strstr(cname, "Dolly") != NULL);
        if (is_dolly) continue;

        uint32_t cdata = rd32(d->data + d->cls_off + ci * 32 + 24);
        if (cdata == 0 || cdata >= d->len) continue;
        size_t pos = cdata;
        uint32_t sf = read_uleb128(d->data, d->len, &pos);
        uint32_t if_ = read_uleb128(d->data, d->len, &pos);
        uint32_t dm = read_uleb128(d->data, d->len, &pos);
        uint32_t vm = read_uleb128(d->data, d->len, &pos);
        for (uint32_t x = 0; x < sf + if_; x++) {
            read_uleb128(d->data, d->len, &pos);
            read_uleb128(d->data, d->len, &pos);
        }
        for (int pass = 0; pass < 2; pass++) {
            uint32_t cnt = (pass == 0) ? dm : vm;
            for (uint32_t x = 0; x < cnt; x++) {
                (void)read_uleb128(d->data, d->len, &pos);
                read_uleb128(d->data, d->len, &pos);
                uint32_t coff = read_uleb128(d->data, d->len, &pos);
                if (coff == 0 || coff + 16 >= d->len) continue;
                uint32_t isz = rd32(d->data + coff + 12);
                size_t clen = (size_t)isz * 2;
                if (coff + 16 + clen > d->len) continue;
                uint8_t *code = d->data + coff + 16;

                bool has_dur = false, has_flt = false, has_lin = false, has_rem = false, has_sint = false;
                for (size_t k = 0; k + 6 <= clen; k += 2) {
                    uint8_t op = code[k];
                    if (op >= 0x6e && op <= 0x78) {
                        uint16_t m = rd16(code + k + 2);
                        if ((int)m == va_set_dur) has_dur = true;
                        if ((int)m == va_set_flt) has_flt = true;
                        if ((int)m == lin_init)   has_lin = true;
                        if ((int)m == va_rem_upd) has_rem = true;
                        if ((int)m == va_set_int) has_sint = true;
                    }
                }

                /* Rule A2: Tiny R8-outlined LinearInterpolator helper on ValueAnimator (HyperOS 4 Camera 6.6) */
                if (!has_dur && !has_flt && has_lin && has_sint && isz <= 16 &&
                    lin_tid >= 0 && smooth_tid >= 0 && smooth_init >= 0) {
                    int mp = 0;
                    for (size_t k = 0; k + 4 <= clen; k += 2) {
                        if (code[k] == 0x22 && rd16(code + k + 2) == (uint16_t)lin_tid) {
                            wr16(code + k + 2, (uint16_t)smooth_tid);
                            mp++;
                        } else if (code[k] == 0x70 && k + 6 <= clen && rd16(code + k + 2) == (uint16_t)lin_init) {
                            wr16(code + k + 2, (uint16_t)smooth_init);
                            mp++;
                        }
                    }
                    if (mp > 0) {
                        printf("OK: smooth-zoom helper patched %s in %s (%d edits)\n", cname, dex_name, mp);
                        total_patches += mp;
                    }
                }

                /* Rule A: Lens transition zoom animator (ValueAnimator.setFloatValues + (LinearInterpolator or removeAllUpdateListeners) + setDuration) */
                if (has_dur && has_flt && (has_lin || has_rem)) {
                    int mp = 0;
                    for (size_t k = 0; k + 4 <= clen; k += 2) {
                        uint8_t op = code[k];
                        if (lin_tid >= 0 && smooth_tid >= 0 && smooth_init >= 0 &&
                            op == 0x22 && rd16(code + k + 2) == (uint16_t)lin_tid) {
                            wr16(code + k + 2, (uint16_t)smooth_tid);
                            mp++;
                        } else if (lin_tid >= 0 && smooth_tid >= 0 && smooth_init >= 0 &&
                                   op == 0x70 && k + 6 <= clen && rd16(code + k + 2) == (uint16_t)lin_init) {
                            wr16(code + k + 2, (uint16_t)smooth_init);
                            mp++;
                        } else if (op == 0x0a && k + 10 <= clen &&
                                   code[k + 2] == 0x81 &&
                                   code[k + 4] == 0x6e && rd16(code + k + 6) == (uint16_t)va_set_dur) {
                            uint8_t reg = code[k + 1];
                            if (code[k + 3] == (uint8_t)((reg << 4) | reg)) {
                                bool did_dyn = false;
                                if (dynamic_slider && rd16(d->data + coff + 6) == 0 &&
                                    rd16(d->data + coff + 0) >= 5 && k >= 16 && k + 10 <= clen) {
                                    int sid_cls  = dex_find_string_id(d, "onResume");
                                    int m_fn     = dex_find_method_id(d, "Ljava/lang/Class;", "forName", "LL");
                                    int m_ni     = dex_find_method_id(d, "Ljava/lang/Class;", "newInstance", "L");
                                    int m_eq     = dex_find_method_id(d, "Ljava/lang/Object;", "equals", "ZL");
                                    if (sid_cls >= 0 && m_fn >= 0 && m_ni >= 0 && m_eq >= 0) {
                                        /* Exact 26-byte in-place replacement of [k-16 .. k+10) (sub-float..int-to-long + setDuration):
                                         * Calls Class.forName("onResume").newInstance().equals(va) which applies BOTH
                                         * SmoothCam's PathInterpolator(0.42f, 0f, 0.2f, 1f) AND live HyperOS slider duration! */
                                        uint8_t va_reg = code[k + 8] & 0x0f;
                                        uint8_t tmp = (va_reg == 1) ? 2 : 1;
                                        uint8_t *q = code + k - 16;
                                        /* const-string tmp, "onResume" (4B) */
                                        q[0]=0x1a; q[1]=tmp; wr16(q+2, (uint16_t)sid_cls); q+=4;
                                        /* invoke-static {tmp}, Class.forName(String) (6B) */
                                        q[0]=0x71; q[1]=0x10; wr16(q+2, (uint16_t)m_fn); q[4]=tmp; q[5]=0x00; q+=6;
                                        /* move-result-object tmp (2B) */
                                        q[0]=0x0c; q[1]=tmp; q+=2;
                                        /* invoke-virtual {tmp}, Class.newInstance() (6B) */
                                        q[0]=0x6e; q[1]=0x10; wr16(q+2, (uint16_t)m_ni); q[4]=tmp; q[5]=0x00; q+=6;
                                        /* move-result-object tmp (2B) */
                                        q[0]=0x0c; q[1]=tmp; q+=2;
                                        /* invoke-virtual {tmp, va_reg}, Object.equals(Object) (6B) */
                                        q[0]=0x6e; q[1]=0x20; wr16(q+2, (uint16_t)m_eq); q[4]=(uint8_t)((va_reg << 4) | tmp); q[5]=0x00;
                                        printf("OK: in-place SmoothCam curve (0.42,0,0.2,1) + slider hooked in %s (%s)\n", cname, dex_name);
                                        did_dyn = true;
                                        mp++;
                                    }
                                }
                                if (!did_dyn) {
                                    code[k]     = 0x16; /* const-wide/16 */
                                    code[k + 1] = reg;
                                    wr16(code + k + 2, 420);
                                    mp++;
                                }
                            }
                        } else if ((op == 0x16 || op == 0x13) && k + 10 <= clen) {
                            int16_t v = (int16_t)rd16(code + k + 2);
                            /* Check if setDuration follows within next 16 bytes */
                            bool near_dur = false;
                            for (size_t j = k + 4; j + 6 <= clen && j <= k + 16; j += 2) {
                                if (code[j] == 0x6e && rd16(code + j + 2) == (uint16_t)va_set_dur) {
                                    near_dur = true;
                                    break;
                                }
                            }
                            if (near_dur) {
                                int16_t nv = v;
                                if (v == 100) nv = 420;
                                else if (v == 150) nv = 450;
                                else if (v == 200) nv = 450;
                                if (nv != v) {
                                    wr16(code + k + 2, (uint16_t)nv);
                                    mp++;
                                }
                                /* If v==150 block is preceded by a caller-duration setDuration block:
                                 *   +k-16: iget-object (0x54)
                                 *   +k-12: invoke-virtual ValueAnimator.setDuration (0x6e)
                                 *   +k-6:  goto (0x28)
                                 *   +k-4:  iget-object (0x54)  <-- target of our redirect
                                 *   +k:    const-wide/16 150 -> 450
                                 * redirect that caller-duration block straight to +k-4 so 450ms applies! */
                                if (v == 150 && k >= 16 &&
                                    code[k - 16] == 0x54 &&
                                    code[k - 12] == 0x6e && rd16(code + k - 10) == (uint16_t)va_set_dur &&
                                    code[k - 6] == 0x28 &&
                                    code[k - 4] == 0x54) {
                                    code[k - 16] = 0x28; /* goto +6 code units (+12 bytes -> k-4) */
                                    code[k - 15] = 0x06;
                                    code[k - 14] = 0x00; /* nop */
                                    code[k - 13] = 0x00;
                                    mp++;
                                }
                            }
                        }
                    }
                    if (mp > 0) {
                        printf("OK: smooth-zoom patched %s in %s (%d edits)\n", cname, dex_name, mp);
                        total_patches += mp;
                    }
                } else if (is_zoom_ui && has_dur) {
                    /* Rule B: Zoom dial / toggle UI views */
                    int mp = 0;
                    for (size_t k = 0; k + 4 <= clen; k += 2) {
                        uint8_t op = code[k];
                        if ((op == 0x16 || op == 0x13) && k + 10 <= clen) {
                            int16_t v = (int16_t)rd16(code + k + 2);
                            bool near_dur = false;
                            for (size_t j = k + 4; j + 6 <= clen && j <= k + 20; j += 2) {
                                if (code[j] == 0x6e && rd16(code + j + 2) == (uint16_t)va_set_dur) {
                                    near_dur = true;
                                    break;
                                }
                            }
                            if (near_dur) {
                                int16_t nv = v;
                                if (v == 150) nv = 360;
                                else if (v == 200) nv = 420;
                                else if (v == 300) nv = 480;
                                else if (v == 400) nv = 520;
                                if (nv != v) {
                                    wr16(code + k + 2, (uint16_t)nv);
                                    mp++;
                                }
                            }
                        }
                    }
                    if (mp > 0) {
                        printf("OK: smooth-zoom UI patched %s in %s (%d edits)\n", cname, dex_name, mp);
                        total_patches += mp;
                    }
                }
            }
        }
    }
    return total_patches;
}

static int cmd_patch_camera_apk_ex(const char *src, const char *dst, bool smooth_mode, const char *extra_dex_path) {
    size_t apk_len = 0;
    uint8_t *apk = read_entire_file(src, &apk_len);
    if (!apk) return 1;

    /* Find EOCD */
    if (apk_len < 22) { free(apk); return 1; }
    size_t eocd_off = 0;
    bool found_eocd = false;
    size_t min_search = (apk_len > 65557) ? apk_len - 65557 : 0;
    for (size_t i = apk_len - 22; ; i--) {
        if (rd32(apk + i) == 0x06054b50U) {
            eocd_off = i;
            found_eocd = true;
            break;
        }
        if (i == min_search) break;
    }
    if (!found_eocd) {
        fprintf(stderr, "ERR: ZIP EOCD not found in %s\n", src);
        free(apk);
        return 1;
    }

    uint16_t num_entries = rd16(apk + eocd_off + 10);
    uint32_t cd_size = rd32(apk + eocd_off + 12);
    uint32_t cd_off = rd32(apk + eocd_off + 16);
    if ((size_t)cd_off + cd_size > apk_len) { free(apk); return 1; }

    ZipEntry *entries = (ZipEntry *)calloc(num_entries, sizeof(ZipEntry));
    size_t pos = cd_off;
    for (uint16_t i = 0; i < num_entries; i++) {
        if (pos + 46 > apk_len || rd32(apk + pos) != 0x02014b50U) {
            fprintf(stderr, "ERR: corrupt ZIP central directory\n");
            free(entries); free(apk); return 1;
        }
        ZipEntry *e = &entries[i];
        e->version_made = rd16(apk + pos + 4);
        e->version_need = rd16(apk + pos + 6);
        e->flags        = rd16(apk + pos + 8);
        e->method       = rd16(apk + pos + 10);
        e->mod_time     = rd16(apk + pos + 12);
        e->mod_date     = rd16(apk + pos + 14);
        e->crc32_val    = rd32(apk + pos + 16);
        e->comp_size    = rd32(apk + pos + 20);
        e->uncomp_size  = rd32(apk + pos + 24);
        e->name_len     = rd16(apk + pos + 28);
        e->extra_cd_len = rd16(apk + pos + 30);
        e->comment_len  = rd16(apk + pos + 32);
        e->int_attr     = rd16(apk + pos + 36);
        e->ext_attr     = rd32(apk + pos + 38);
        e->local_off    = rd32(apk + pos + 42);
        e->name = (char *)malloc(e->name_len + 1);
        memcpy(e->name, apk + pos + 46, e->name_len);
        e->name[e->name_len] = '\0';
        if (e->extra_cd_len) {
            e->extra_cd = (uint8_t *)malloc(e->extra_cd_len);
            memcpy(e->extra_cd, apk + pos + 46 + e->name_len, e->extra_cd_len);
        }
        if (e->comment_len) {
            e->comment = (uint8_t *)malloc(e->comment_len);
            memcpy(e->comment, apk + pos + 46 + e->name_len + e->extra_cd_len, e->comment_len);
        }
        pos += 46 + e->name_len + e->extra_cd_len + e->comment_len;
    }

    /* Load all classes*.dex */
    int dex_indices[32];
    DexFile dexes[32];
    int ndex = 0;
    for (uint16_t i = 0; i < num_entries && ndex < 32; i++) {
        size_t nl = entries[i].name_len;
        if (nl >= 11 && strncmp(entries[i].name, "classes", 7) == 0 &&
            strcmp(entries[i].name + nl - 4, ".dex") == 0) {
            uint8_t *dbuf = NULL;
            size_t dlen = 0;
            if (extract_zip_entry(apk, apk_len, &entries[i], &dbuf, &dlen) &&
                dex_load(&dexes[ndex], dbuf, dlen)) {
                dex_indices[ndex] = i;
                ndex++;
            } else {
                free(dbuf);
            }
        }
    }

    if (ndex == 0) {
        fprintf(stderr, "ERR: no classes*.dex found in %s\n", src);
        free(apk);
        return 1;
    }

    /*
     * Universal Step A: Find DataItemFeature.isSupportedOpticalZoom()Z in ANY Xiaomi/Leica/HyperOS/AOSP Camera APK!
     * Method: locate the method containing "Warning: getSATCameraId(): #init() failed." that calls
     *   - <self>->isInitialized()Z
     *   - <DataItemFeature>-><isSupportedOpticalZoom>()Z  (non-synchronized, tries==0, first non-isInitialized ()Z call!)
     *   - <Camera2DataContainer>-><hasSatCamera>()Z       (synchronized, tries>0)
     * Then locate the definition of <DataItemFeature>-><isSupportedOpticalZoom>()Z across all classes*.dex
     * and patch it directly to return true! Works even if Lperidot; is Unicode-obfuscated or absent (Port/AOSP ROMs).
     */
    typedef struct {
        char cls[256];
        char name[128];
    } MethodRef;
    MethodRef sat_cands[16];
    int nsat_cands = 0;

    for (int di = 0; di < ndex; di++) {
        DexFile *d = &dexes[di];
        for (uint32_t ci = 0; ci < d->cls_cnt; ci++) {
            uint32_t cdata = rd32(d->data + d->cls_off + ci * 32 + 24);
            if (cdata == 0 || cdata >= d->len) continue;
            size_t cpos = cdata;
            uint32_t sf = read_uleb128(d->data, d->len, &cpos);
            uint32_t if_ = read_uleb128(d->data, d->len, &cpos);
            uint32_t dm = read_uleb128(d->data, d->len, &cpos);
            uint32_t vm = read_uleb128(d->data, d->len, &cpos);
            for (uint32_t x = 0; x < sf + if_; x++) {
                read_uleb128(d->data, d->len, &cpos);
                read_uleb128(d->data, d->len, &cpos);
            }
            for (int pass = 0; pass < 2; pass++) {
                uint32_t cnt = (pass == 0) ? dm : vm;
                for (uint32_t x = 0; x < cnt; x++) {
                    read_uleb128(d->data, d->len, &cpos);
                    read_uleb128(d->data, d->len, &cpos);
                    uint32_t coff = read_uleb128(d->data, d->len, &cpos);
                    if (coff == 0 || coff + 16 >= d->len) continue;
                    uint32_t isz = rd32(d->data + coff + 12);
                    const uint8_t *code = d->data + coff + 16;
                    if (coff + 16 + (size_t)isz * 2 > d->len) continue;

                    bool has_getsat = false;
                    for (size_t k = 0; k + 4 <= (size_t)isz * 2; k += 2) {
                        if (code[k] == 0x1a) {
                            uint16_t si = rd16(code + k + 2);
                            if (si < d->str_cnt && strstr(d->strings[si], "getSATCameraId(): #init() failed")) {
                                has_getsat = true;
                                break;
                            }
                        }
                    }
                    if (!has_getsat) continue;

                    /* Collect all non-isInitialized ()Z methods called inside getSATCameraId() */
                    for (size_t k = 0; k + 4 <= (size_t)isz * 2; k += 2) {
                        uint8_t op = code[k];
                        if (op == 0x6e || op == 0x6f || op == 0x74 || op == 0x75) {
                            uint16_t cm = rd16(code + k + 2);
                            if (cm < d->met_cnt) {
                                uint16_t mci = rd16(d->data + d->met_off + cm * 8);
                                uint16_t mpi = rd16(d->data + d->met_off + cm * 8 + 2);
                                uint32_t mni = rd32(d->data + d->met_off + cm * 8 + 4);
                                const char *mn = d->strings[mni];
                                const char *mc = dex_type_name(d, mci);
                                if (strcmp(dex_proto_shorty(d, mpi), "Z") == 0 &&
                                    strcmp(mn, "isInitialized") != 0) {
                                    bool dup = false;
                                    for (int u = 0; u < nsat_cands; u++) {
                                        if (strcmp(sat_cands[u].cls, mc) == 0 && strcmp(sat_cands[u].name, mn) == 0) {
                                            dup = true; break;
                                        }
                                    }
                                    if (!dup && nsat_cands < 16) {
                                        snprintf(sat_cands[nsat_cands].cls, sizeof(sat_cands[0].cls), "%s", mc);
                                        snprintf(sat_cands[nsat_cands].name, sizeof(sat_cands[0].name), "%s", mn);
                                        nsat_cands++;
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    int target_dex = -1;
    uint32_t target_code_off = 0;
    const char *target_cls_name = NULL;
    const char *target_met_name = NULL;

    /* Find the DataItemFeature.isSupportedOpticalZoom()Z candidate (tries == 0, non-synchronized, iget-object/invoke-virtual) */
    for (int sc = 0; sc < nsat_cands && target_dex < 0; sc++) {
        for (int di = 0; di < ndex && target_dex < 0; di++) {
            DexFile *d = &dexes[di];
            for (uint32_t ci = 0; ci < d->cls_cnt && target_dex < 0; ci++) {
                uint32_t c_idx = rd32(d->data + d->cls_off + ci * 32);
                if (strcmp(dex_type_name(d, c_idx), sat_cands[sc].cls) != 0) continue;
                uint32_t cdata = rd32(d->data + d->cls_off + ci * 32 + 24);
                if (cdata == 0 || cdata >= d->len) continue;
                size_t cpos = cdata;
                uint32_t sf = read_uleb128(d->data, d->len, &cpos);
                uint32_t if_ = read_uleb128(d->data, d->len, &cpos);
                uint32_t dm = read_uleb128(d->data, d->len, &cpos);
                uint32_t vm = read_uleb128(d->data, d->len, &cpos);
                for (uint32_t x = 0; x < sf + if_; x++) {
                    read_uleb128(d->data, d->len, &cpos);
                    read_uleb128(d->data, d->len, &cpos);
                }
                for (int pass = 0; pass < 2 && target_dex < 0; pass++) {
                    uint32_t cnt = (pass == 0) ? dm : vm;
                    uint32_t mid = 0;
                    for (uint32_t x = 0; x < cnt && target_dex < 0; x++) {
                        mid += read_uleb128(d->data, d->len, &cpos);
                        read_uleb128(d->data, d->len, &cpos);
                        uint32_t coff = read_uleb128(d->data, d->len, &cpos);
                        uint16_t mpi = rd16(d->data + d->met_off + mid * 8 + 2);
                        uint32_t mni = rd32(d->data + d->met_off + mid * 8 + 4);
                        if (coff && strcmp(d->strings[mni], sat_cands[sc].name) == 0 &&
                            strcmp(dex_proto_shorty(d, mpi), "Z") == 0) {
                            uint16_t tries = rd16(d->data + coff + 6);
                            uint32_t isz = rd32(d->data + coff + 12);
                            const uint8_t *ins = d->data + coff + 16;
                            /* DataItemFeature.isSupportedOpticalZoom() is non-synchronized (tries==0, not monitor-enter 0x1d) */
                            if (tries == 0 && isz >= 2 && ins[0] != 0x1d) {
                                target_dex = di;
                                target_code_off = coff;
                                target_cls_name = sat_cands[sc].cls;
                                target_met_name = sat_cands[sc].name;
                                break;
                            }
                        }
                    }
                }
            }
        }
    }

    if (target_dex < 0) {
        fprintf(stderr, "ERR: DataItemFeature.isSupportedOpticalZoom() not found via getSATCameraId (%d cands) in %s\n",
                nsat_cands, src);
        for (int i = 0; i < ndex; i++) dex_free(&dexes[i]);
        free(apk);
        return 1;
    }

    /* Step C: Patch DataItemFeature.isSupportedOpticalZoom()Z to always return true, then update DEX SHA-1 & Adler-32 */
    DexFile *pd = &dexes[target_dex];
    int target_entry_idx = dex_indices[target_dex];
    uint32_t isz = rd32(pd->data + target_code_off + 12);
    uint8_t *ins = pd->data + target_code_off + 16;

    bool dex_modified[32];
    memset(dex_modified, 0, sizeof(dex_modified));
    bool any_real_dex_change = false;
    if (isz >= 17 && ins[30] == 0x12 && (ins[31] == 0x01 || ins[31] == 0x11) &&
        ins[32] == 0x0f && ins[33] == 0x01) {
        /* Surgical 1-byte patch: const/4 v1, 0 -> const/4 v1, 1 at return-false target */
        printf("OK: found %s->%s()Z in %s at 0x%x (surgical 1-byte 0x%02x -> 0x11)\n",
               target_cls_name, target_met_name, entries[target_entry_idx].name, target_code_off + 16 + 31, ins[31]);
        if (ins[31] != 0x11) {
            ins[31] = 0x11;
            dex_modified[target_dex] = true;
            any_real_dex_change = true;
        }
    } else {
        /* Universal fallback: const/4 v0, 1; return v0; nop... */
        printf("OK: found %s->%s()Z in %s at 0x%x (universal return-true, isz=%u)\n",
               target_cls_name, target_met_name, entries[target_entry_idx].name, target_code_off + 16, isz);
        ins[0] = 0x12; ins[1] = 0x10; ins[2] = 0x0f; ins[3] = 0x00;
        if (isz > 2) memset(ins + 4, 0x00, ((size_t)isz - 2) * 2);
        dex_modified[target_dex] = true;
        any_real_dex_change = true;
    }

    bool has_extra_dex = (extra_dex_path != NULL && extra_dex_path[0] != '\0');
    uint8_t *extra_dex_raw = NULL;
    size_t extra_dex_len = 0;
    if (has_extra_dex) {
        extra_dex_raw = read_entire_file(extra_dex_path, &extra_dex_len);
        if (!extra_dex_raw || extra_dex_len < 112 || memcmp(extra_dex_raw, "dex\n", 4) != 0) {
            fprintf(stderr, "WARN: invalid extra dex %s, continuing without slider UI\n", extra_dex_path);
            free(extra_dex_raw);
            extra_dex_raw = NULL;
            has_extra_dex = false;
        }
    }

    /* Universal Live Photo (LiveShot) enabler across all HyperOS / Leica / AOSP MiCam ROMs */
    for (int di = 0; di < ndex; di++) {
        if (dex_patch_livephoto(&dexes[di], entries[dex_indices[di]].name) > 0) {
            dex_modified[di] = true;
            any_real_dex_change = true;
        }
    }

    int slider_hooked = 0;
    if (smooth_mode) {
        int total_smooth = 0;
        for (int di = 0; di < ndex; di++) {
            int n = dex_patch_smooth_zoom(&dexes[di], entries[dex_indices[di]].name, has_extra_dex);
            if (n > 0) {
                dex_modified[di] = true;
                any_real_dex_change = true;
                total_smooth += n;
            }
            if (has_extra_dex) {
                int h = dex_hook_pref_onresume(&dexes[di], entries[dex_indices[di]].name);
                if (h > 0) {
                    dex_modified[di] = true;
                    any_real_dex_change = true;
                    total_smooth += h;
                    slider_hooked += h;
                }
            }
        }
        printf("OK: total smooth-zoom DEX edits applied: %d\n", total_smooth);
    }

    /* Never append an orphan zoom_ui.dex when no slider hook was installed! */
    if (has_extra_dex && slider_hooked == 0) {
        printf("INFO: skipping zoom_ui.dex (no slider hook matched on this camera version)\n");
        free(extra_dex_raw);
        extra_dex_raw = NULL;
        has_extra_dex = false;
    }

    /* If ZERO DEX bytes actually changed, leave the ROM's original APK untouched (prevents unnecessary rewrite on HyperOS 4)! */
    if (!any_real_dex_change && !has_extra_dex) {
        printf("OK: camera APK already patched / no DEX edits needed, keeping original APK untouched\n");
        for (int i = 0; i < ndex; i++) dex_free(&dexes[i]);
        for (uint16_t i = 0; i < num_entries; i++) {
            free(entries[i].name);
            free(entries[i].extra_cd);
            free(entries[i].comment);
        }
        free(entries);
        free(apk);
        return 0;
    }

    uint8_t *new_dex_payloads[32];
    size_t new_dex_comp_sizes[32];
    uLong new_dex_crcs[32];
    memset(new_dex_payloads, 0, sizeof(new_dex_payloads));

    for (int di = 0; di < ndex; di++) {
        if (!dex_modified[di]) continue;
        DexFile *d = &dexes[di];
        int eidx = dex_indices[di];
        /* Update SHA-1 over [32 .. len) stored at [12 .. 31] */
        sha1_compute(d->data + 32, d->len - 32, d->data + 12);
        /* Update Adler-32 over [12 .. len) stored at [8 .. 11] */
        uLong adl = adler32(0L, Z_NULL, 0);
        adl = adler32(adl, d->data + 12, (uInt)(d->len - 12));
        wr32(d->data + 8, (uint32_t)adl);

        new_dex_crcs[di] = crc32(0L, Z_NULL, 0);
        new_dex_crcs[di] = crc32(new_dex_crcs[di], d->data, (uInt)d->len);
        new_dex_comp_sizes[di] = d->len;
        if (entries[eidx].method == 8) {
            new_dex_payloads[di] = deflate_raw(d->data, d->len, &new_dex_comp_sizes[di]);
            if (!new_dex_payloads[di]) {
                fprintf(stderr, "ERR: deflate failed\n");
                for (int k = 0; k < ndex; k++) { free(new_dex_payloads[k]); dex_free(&dexes[k]); }
                free(apk);
                return 1;
            }
        } else {
            new_dex_payloads[di] = (uint8_t *)malloc(d->len);
            memcpy(new_dex_payloads[di], d->data, d->len);
        }
    }

    /* Step D: Write output APK preserving 4-byte alignment (zipalign -p 4) for all STORED entries */
    FILE *out = fopen(dst, "wb");
    if (!out) {
        fprintf(stderr, "ERR: cannot open %s for writing\n", dst);
        for (int k = 0; k < ndex; k++) { free(new_dex_payloads[k]); dex_free(&dexes[k]); }
        free(apk);
        return 1;
    }

    uint32_t *new_local_offs = (uint32_t *)calloc(num_entries, sizeof(uint32_t));
    size_t cur_off = 0;

    for (uint16_t i = 0; i < num_entries; i++) {
        ZipEntry *e = &entries[i];
        const uint8_t *lh = apk + e->local_off;
        uint16_t lnlen = rd16(lh + 26);
        uint16_t lxlen = rd16(lh + 28);
        size_t orig_data_off = (size_t)e->local_off + 30 + lnlen + lxlen;

        new_local_offs[i] = (uint32_t)cur_off;

        int mod_di = -1;
        for (int di = 0; di < ndex; di++) {
            if (dex_modified[di] && dex_indices[di] == (int)i) { mod_di = di; break; }
        }

        /* Compute alignment padding for STORED entries (16384 for .so for Android 15/16 16KB page compatibility, 4 for others) */
        uint16_t pad = 0;
        if (e->method == 0) {
            size_t align = 4;
            if (e->name_len >= 3 && strcmp(e->name + e->name_len - 3, ".so") == 0) {
                align = 16384;
            }
            size_t data_pos = cur_off + 30 + e->name_len + lxlen;
            size_t rem = data_pos % align;
            if (rem != 0) pad = (uint16_t)(align - rem);
        }

        uint8_t hdr[30];
        memcpy(hdr, lh, 30);
        wr16(hdr + 26, e->name_len);
        wr16(hdr + 28, (uint16_t)(lxlen + pad));

        if (mod_di >= 0) {
            uint16_t fl = rd16(hdr + 6) & (uint16_t)(~0x0008);
            wr16(hdr + 6, fl);
            e->flags &= (uint16_t)(~0x0008);
            e->crc32_val = (uint32_t)new_dex_crcs[mod_di];
            e->comp_size = (uint32_t)new_dex_comp_sizes[mod_di];
            e->uncomp_size = (uint32_t)dexes[mod_di].len;
            wr32(hdr + 14, e->crc32_val);
            wr32(hdr + 18, e->comp_size);
            wr32(hdr + 22, e->uncomp_size);
        } else {
            uint16_t fl = rd16(hdr + 6) & (uint16_t)(~0x0008);
            wr16(hdr + 6, fl);
            e->flags &= (uint16_t)(~0x0008);
            wr32(hdr + 14, e->crc32_val);
            wr32(hdr + 18, e->comp_size);
            wr32(hdr + 22, e->uncomp_size);
        }

        fwrite(hdr, 1, 30, out);
        fwrite(e->name, 1, e->name_len, out);
        if (lxlen) fwrite(lh + 30 + lnlen, 1, lxlen, out);
        if (pad) {
            static const uint8_t zeros[16384] = {0};
            fwrite(zeros, 1, pad, out);
        }
        cur_off += 30 + e->name_len + lxlen + pad;

        if (mod_di >= 0) {
            fwrite(new_dex_payloads[mod_di], 1, new_dex_comp_sizes[mod_di], out);
            cur_off += new_dex_comp_sizes[mod_di];
        } else {
            fwrite(apk + orig_data_off, 1, e->comp_size, out);
            cur_off += e->comp_size;
        }
    }

    /* Optionally append zoom_ui.dex as classes<N>.dex (STORED, 4-byte aligned) */
    char extra_name[32];
    extra_name[0] = '\0';
    uint32_t extra_local_off = 0;
    uLong extra_crc = 0;
    if (has_extra_dex && extra_dex_raw) {
        int max_num = 1;
        for (int di = 0; di < ndex; di++) {
            const char *en = entries[dex_indices[di]].name;
            if (strncmp(en, "classes", 7) == 0 && en[7] >= '1' && en[7] <= '9') {
                int v = atoi(en + 7);
                if (v > max_num) max_num = v;
            }
        }
        snprintf(extra_name, sizeof(extra_name), "classes%d.dex", max_num + 1);
        uint16_t ename_len = (uint16_t)strlen(extra_name);
        extra_local_off = (uint32_t)cur_off;
        size_t data_pos = cur_off + 30 + ename_len;
        uint16_t epad = (uint16_t)((4 - (data_pos % 4)) % 4);
        extra_crc = crc32(0L, Z_NULL, 0);
        extra_crc = crc32(extra_crc, extra_dex_raw, (uInt)extra_dex_len);

        uint8_t ehdr[30];
        memset(ehdr, 0, sizeof(ehdr));
        wr32(ehdr + 0,  0x04034b50U);
        wr16(ehdr + 4,  20);
        wr16(ehdr + 8,  0); /* STORED */
        wr32(ehdr + 14, (uint32_t)extra_crc);
        wr32(ehdr + 18, (uint32_t)extra_dex_len);
        wr32(ehdr + 22, (uint32_t)extra_dex_len);
        wr16(ehdr + 26, ename_len);
        wr16(ehdr + 28, epad);
        fwrite(ehdr, 1, 30, out);
        fwrite(extra_name, 1, ename_len, out);
        if (epad) { static const uint8_t z[4] = {0}; fwrite(z, 1, epad, out); }
        fwrite(extra_dex_raw, 1, extra_dex_len, out);
        cur_off += 30 + ename_len + epad + extra_dex_len;
        printf("OK: appended %s (%zu bytes) to APK\n", extra_name, extra_dex_len);
    }

    /* Write Central Directory */
    size_t new_cd_off = cur_off;
    for (uint16_t i = 0; i < num_entries; i++) {
        ZipEntry *e = &entries[i];
        uint8_t cd[46];
        memset(cd, 0, sizeof(cd));
        wr32(cd + 0,  0x02014b50U);
        wr16(cd + 4,  e->version_made);
        wr16(cd + 6,  e->version_need);
        wr16(cd + 8,  e->flags);
        wr16(cd + 10, e->method);
        wr16(cd + 12, e->mod_time);
        wr16(cd + 14, e->mod_date);
        wr32(cd + 16, e->crc32_val);
        wr32(cd + 20, e->comp_size);
        wr32(cd + 24, e->uncomp_size);
        wr16(cd + 28, e->name_len);
        wr16(cd + 30, e->extra_cd_len);
        wr16(cd + 32, e->comment_len);
        wr16(cd + 36, e->int_attr);
        wr32(cd + 38, e->ext_attr);
        wr32(cd + 42, new_local_offs[i]);
        fwrite(cd, 1, 46, out);
        fwrite(e->name, 1, e->name_len, out);
        if (e->extra_cd_len) fwrite(e->extra_cd, 1, e->extra_cd_len, out);
        if (e->comment_len)  fwrite(e->comment, 1, e->comment_len, out);
        cur_off += 46 + e->name_len + e->extra_cd_len + e->comment_len;
    }

    uint16_t total_entries = num_entries;
    if (has_extra_dex && extra_dex_raw && extra_name[0]) {
        uint16_t ename_len = (uint16_t)strlen(extra_name);
        uint8_t cd[46];
        memset(cd, 0, sizeof(cd));
        wr32(cd + 0,  0x02014b50U);
        wr16(cd + 4,  20);
        wr16(cd + 6,  20);
        wr16(cd + 10, 0); /* STORED */
        wr32(cd + 16, (uint32_t)extra_crc);
        wr32(cd + 20, (uint32_t)extra_dex_len);
        wr32(cd + 24, (uint32_t)extra_dex_len);
        wr16(cd + 28, ename_len);
        wr32(cd + 42, extra_local_off);
        fwrite(cd, 1, 46, out);
        fwrite(extra_name, 1, ename_len, out);
        cur_off += 46 + ename_len;
        total_entries++;
    }

    size_t new_cd_size = cur_off - new_cd_off;
    uint8_t eocd[22];
    memset(eocd, 0, sizeof(eocd));
    wr32(eocd + 0,  0x06054b50U);
    wr16(eocd + 8,  total_entries);
    wr16(eocd + 10, total_entries);
    wr32(eocd + 12, (uint32_t)new_cd_size);
    wr32(eocd + 16, (uint32_t)new_cd_off);
    fwrite(eocd, 1, 22, out);
    fclose(out);

    free(extra_dex_raw);
    free(new_local_offs);
    for (int i = 0; i < ndex; i++) { free(new_dex_payloads[i]); dex_free(&dexes[i]); }
    for (uint16_t i = 0; i < num_entries; i++) {
        free(entries[i].name);
        free(entries[i].extra_cd);
        free(entries[i].comment);
    }
    free(entries);
    free(apk);
    printf("OK: wrote universal patched camera APK%s -> %s\n", smooth_mode ? " (smooth cinema)" : "", dst);
    return 0;
}

static int cmd_patch_camera_apk(const char *src, const char *dst) {
    return cmd_patch_camera_apk_ex(src, dst, false, NULL);
}

/* =========================================================================
 * 6. com.qualcomm.mcx.policy.mfl.so: prime cam2 (UW) on frames 0..3 when
 *    opening 1x wide-only (activeCameraMask == 0x2) so MultiCameraSATNoGPU
 *    never produces a solid 1-color flat preview glitch on 3rd-party apps
 *    (e.g. com.elliowz.smoothcam) or Photo mode on Port/AOSP ROMs.
 * ========================================================================= */
static uint64_t rd64(const uint8_t *p) {
    return (uint64_t)rd32(p) | ((uint64_t)rd32(p + 4) << 32);
}

static void wr64(uint8_t *p, uint64_t v) {
    wr32(p, (uint32_t)(v & 0xffffffffULL));
    wr32(p + 4, (uint32_t)(v >> 32));
}

static uint32_t enc_b(uint64_t pc, uint64_t target) {
    uint32_t imm26 = (uint32_t)(((int64_t)(target - pc) >> 2) & 0x03ffffff);
    return 0x14000000U | imm26;
}

static uint32_t enc_bcond(uint64_t pc, uint64_t target, uint32_t cond) {
    uint32_t imm19 = (uint32_t)(((int64_t)(target - pc) >> 2) & 0x7ffff);
    return 0x54000000U | (imm19 << 5) | (cond & 0xfU);
}

static uint32_t enc_cbz_x(uint64_t pc, uint64_t target, uint32_t rt) {
    uint32_t imm19 = (uint32_t)(((int64_t)(target - pc) >> 2) & 0x7ffff);
    return 0xb4000000U | (imm19 << 5) | (rt & 0x1fU);
}

static uint32_t enc_cbnz_w(uint64_t pc, uint64_t target, uint32_t rt) {
    uint32_t imm19 = (uint32_t)(((int64_t)(target - pc) >> 2) & 0x7ffff);
    return 0x35000000U | (imm19 << 5) | (rt & 0x1fU);
}

static int cmd_patch_mfl_prime(const char *src, const char *dst) {
    size_t len = 0;
    uint8_t *buf = read_entire_file(src, &len);
    if (!buf) return 1;
    if (len < 64 || memcmp(buf, "\x7f""ELF", 4) != 0 || buf[4] != 2) {
        fprintf(stderr, "ERR: %s is not a valid ELF64 binary\n", src);
        free(buf);
        return 1;
    }

    uint64_t e_phoff = rd64(buf + 32);
    uint16_t e_phentsize = rd16(buf + 54);
    uint16_t e_phnum = rd16(buf + 56);

    int rx_ph_idx = -1;
    uint64_t rx_off = 0, rx_va = 0, rx_filesz = 0, rx_memsz = 0;
    for (uint16_t i = 0; i < e_phnum; i++) {
        size_t ph = (size_t)e_phoff + (size_t)i * e_phentsize;
        if (ph + 56 > len) break;
        uint32_t p_type = rd32(buf + ph);
        uint32_t p_flags = rd32(buf + ph + 4);
        if (p_type == 1 && (p_flags & 1)) {
            rx_ph_idx = i;
            rx_off    = rd64(buf + ph + 8);
            rx_va     = rd64(buf + ph + 16);
            rx_filesz = rd64(buf + ph + 32);
            rx_memsz  = rd64(buf + ph + 40);
            break;
        }
    }
    if (rx_ph_idx < 0 || rx_off + rx_filesz > len) {
        fprintf(stderr, "ERR: RX PT_LOAD segment not found in %s\n", src);
        free(buf);
        return 1;
    }

    /* Locate unique 4-store sequence in OnGetRecommendedStateDefault():
     *   str w?, [xB, #0x170]
     *   str w?, [xB, #0x16c]
     *   str w?, [xB, #0x174]
     *   str wV, [xB, #0x168]  <-- hook site
     */
    size_t hook_off = 0;
    uint32_t base_reg = 0, val_reg = 0, tmp_reg = 0;
    uint32_t orig_str = 0;
    uint64_t existing_cave_off = 0;

    for (size_t off = (size_t)rx_off + 48; off + 4 <= (size_t)(rx_off + rx_filesz); off += 4) {
        uint32_t insn = rd32(buf + off);
        bool is_str168 = ((insn & 0xffc00000U) == 0xb9000000U) && ((((insn >> 10) & 0xfffU) * 4) == 0x168U);
        bool is_branch = ((insn & 0xfc000000U) == 0x14000000U);
        if (!is_str168 && !is_branch) continue;

        /* Check preceding 12 instructions for stores to #0x16c, #0x170, #0x174 on same base_reg */
        uint32_t cand_base = is_str168 ? ((insn >> 5) & 0x1fU) : 32;
        int seen16c = -1, seen170 = -1, seen174 = -1;
        uint32_t rt16c = 0, rt174 = 0;
        for (int k = 1; k <= 12; k++) {
            uint32_t p = rd32(buf + off - (size_t)k * 4);
            if ((p & 0xffc00000U) == 0xb9000000U) {
                uint32_t pimm = ((p >> 10) & 0xfffU) * 4;
                uint32_t prn  = (p >> 5) & 0x1fU;
                uint32_t prt  = p & 0x1fU;
                if (cand_base == 32 && (pimm == 0x16cU || pimm == 0x170U || pimm == 0x174U))
                    cand_base = prn;
                if (prn == cand_base) {
                    if (pimm == 0x16cU) { seen16c = k; rt16c = prt; }
                    else if (pimm == 0x170U) seen170 = k;
                    else if (pimm == 0x174U) { seen174 = k; rt174 = prt; }
                }
            }
        }
        if (seen16c > 0 && seen170 > 0 && seen174 > 0) {
            hook_off = off;
            if (is_branch) {
                /* Upgrading an already-patched mfl.so in-place: recover orig_str from cave[0] */
                int32_t simm26 = (int32_t)((insn & 0x03ffffffU) << 6) >> 6;
                int64_t target_off = (int64_t)off + (int64_t)simm26 * 4;
                if (target_off > 0 && (size_t)target_off + 96 <= len) {
                    existing_cave_off = (uint64_t)target_off;
                    orig_str = rd32(buf + existing_cave_off);
                }
            } else {
                orig_str = insn;
            }
            if ((orig_str & 0xffc00000U) == 0xb9000000U && ((((orig_str >> 10) & 0xfffU) * 4) == 0x168U)) {
                base_reg = (orig_str >> 5) & 0x1fU;
                val_reg  = orig_str & 0x1fU;
                tmp_reg  = (rt16c != base_reg && rt16c != val_reg && rt16c < 31) ? rt16c : rt174;
            }
            break;
        }
    }

    if (hook_off == 0 || orig_str == 0 || tmp_reg == base_reg || tmp_reg == val_reg || tmp_reg >= 31) {
        fprintf(stderr, "ERR: OnGetRecommendedStateDefault 4-store site not found in %s\n", src);
        free(buf);
        return 1;
    }

    /* Dynamically locate stack offset of pFrameNumber pointer:
     * Within next 48 instructions, find:
     *   ldr xP, [sp, #sp_off]
     *   ...
     *   ldr xQ, [xP]
     *   ...
     *   ldr w7, [xQ]
     */
    uint32_t frame_sp_off = 0;
    bool found_sp = false;
    for (int i = 1; i <= 48 && hook_off + (size_t)(i + 2) * 4 < (size_t)(rx_off + rx_filesz); i++) {
        uint32_t in1 = rd32(buf + hook_off + (size_t)i * 4);
        if ((in1 & 0xffc003e0U) == 0xf94003e0U) { /* ldr xP, [sp, #imm] */
            uint32_t regP = in1 & 0x1fU;
            uint32_t sp_off = ((in1 >> 10) & 0xfffU) * 8;
            for (int j = i + 1; j <= i + 20 && hook_off + (size_t)(j + 1) * 4 < (size_t)(rx_off + rx_filesz); j++) {
                uint32_t in2 = rd32(buf + hook_off + (size_t)j * 4);
                if ((in2 & 0xfffffc00U) == 0xf9400000U && ((in2 >> 5) & 0x1fU) == regP) {
                    uint32_t regQ = in2 & 0x1fU;
                    for (int k = j + 1; k <= j + 12 && hook_off + (size_t)k * 4 < (size_t)(rx_off + rx_filesz); k++) {
                        uint32_t in3 = rd32(buf + hook_off + (size_t)k * 4);
                        if ((in3 & 0xfffffc1fU) == 0xb9400007U && ((in3 >> 5) & 0x1fU) == regQ) {
                            frame_sp_off = sp_off;
                            found_sp = true;
                            break;
                        }
                    }
                }
                if (found_sp) break;
            }
        }
        if (found_sp) break;
    }
    if (!found_sp) {
        fprintf(stderr, "ERR: pFrameNumber stack slot not found near 0x%zx in %s\n", hook_off, src);
        free(buf);
        return 1;
    }

    /* Reuse existing cave if upgrading in-place, otherwise use RX slack at end of PT_LOAD */
    uint64_t cave_off = existing_cave_off ? existing_cave_off : ((rx_off + rx_filesz + 3ULL) & ~3ULL);
    uint64_t cave_va  = rx_va + (cave_off - rx_off);
    uint64_t page_end = (cave_off + 0xfffULL) & ~0xfffULL;
    if (cave_off + 96 > page_end || cave_off + 96 > len) {
        fprintf(stderr, "ERR: insufficient RX slack in %s\n", src);
        free(buf);
        return 1;
    }
    if (!existing_cave_off) {
        for (size_t z = 0; z < 96; z++) {
            if (buf[cave_off + z] != 0) {
                fprintf(stderr, "ERR: RX slack at 0x%llx is non-zero in %s\n", (unsigned long long)cave_off, src);
                free(buf);
                return 1;
            }
        }
    }

    uint64_t hook_va        = rx_va + (hook_off - rx_off);
    uint64_t check_prime_va = cave_va + 8ULL * 4ULL;
    uint64_t done_va        = cave_va + 21ULL * 4ULL;

    uint32_t cave[22];
    /* 1) Handle zoom > 10x where MFL returns activeCameraMask == 0 / master == -1:
     *    fallback to cam0 Wide (activeCameraMask = 0x2, masterCameraIndex = 1) */
    cave[0]  = orig_str;                                                                 /* str  wV, [xB, #0x168] */
    cave[1]  = enc_cbnz_w(cave_va + 4, check_prime_va, val_reg);                         /* cbnz wV, check_prime  */
    cave[2]  = 0x52800040U | val_reg;                                                    /* mov  wV, #2           */
    cave[3]  = 0xb9016800U | (base_reg << 5) | val_reg;                                  /* str  wV, [xB, #0x168] */
    cave[4]  = 0xb9016c00U | (base_reg << 5) | val_reg;                                  /* str  wV, [xB, #0x16c] */
    cave[5]  = 0x52800020U | tmp_reg;                                                    /* mov  wT, #1           */
    cave[6]  = 0xb9017400U | (base_reg << 5) | tmp_reg;                                  /* str  wT, [xB, #0x174] */
    cave[7]  = enc_b(cave_va + 28, done_va);                                             /* b    done             */
    /* 2) check_prime: on frames 0..3 of 1x wide-only start, prime cam2 (UW) */
    cave[8]  = 0x7100081fU | (val_reg << 5);                                             /* cmp  wV, #2           */
    cave[9]  = enc_bcond(cave_va + 36, done_va, 1);                                      /* b.ne done             */
    cave[10] = 0xf94003e0U | (((frame_sp_off / 8U) & 0xfffU) << 10) | tmp_reg;           /* ldr  xT, [sp, #off]   */
    cave[11] = enc_cbz_x(cave_va + 44, done_va, tmp_reg);                                /* cbz  xT, done         */
    cave[12] = 0xf9400000U | (tmp_reg << 5) | tmp_reg;                                   /* ldr  xT, [xT]         */
    cave[13] = enc_cbz_x(cave_va + 52, done_va, tmp_reg);                                /* cbz  xT, done         */
    cave[14] = 0xb9400000U | (tmp_reg << 5) | tmp_reg;                                   /* ldr  wT, [xT]         */
    cave[15] = 0x7100101fU | (tmp_reg << 5);                                             /* cmp  wT, #4           */
    cave[16] = enc_bcond(cave_va + 64, done_va, 2);                                      /* b.hs done             */
    cave[17] = 0x52800060U | val_reg;                                                    /* mov  wV, #3           */
    cave[18] = 0xb9016800U | (base_reg << 5) | val_reg;                                  /* str  wV, [xB, #0x168] */
    cave[19] = 0xb9016c00U | (base_reg << 5) | val_reg;                                  /* str  wV, [xB, #0x16c] */
    cave[20] = 0xb901741fU | (base_reg << 5);                                            /* str  wzr,[xB, #0x174] */
    /* done: resume */
    cave[21] = enc_b(done_va, hook_va + 4);                                              /* b    hook_va + 4      */

    for (int i = 0; i < 22; i++) {
        wr32(buf + cave_off + (size_t)i * 4, cave[i]);
    }
    wr32(buf + hook_off, enc_b(hook_va, cave_va));

    /* Extend RX PT_LOAD p_filesz and p_memsz to cover the cave */
    size_t ph = (size_t)e_phoff + (size_t)rx_ph_idx * e_phentsize;
    uint64_t new_end = cave_off + 96ULL - rx_off;
    wr64(buf + ph + 32, new_end);
    if (rx_memsz < new_end) wr64(buf + ph + 40, new_end);

    int rc = write_entire_file(dst, buf, len);
    free(buf);
    if (rc == 0) {
        printf("OK: patched mfl (1x prime + >10x zoom fix) at 0x%zx (cave 0x%llx, base=x%u, val=w%u, tmp=x%u, sp+0x%x) -> %s\n",
               hook_off, (unsigned long long)cave_off, base_reg, val_reg, tmp_reg, frame_sp_off, dst);
    }
    return rc;
}

int main(int argc, char **argv) {
    if (argc < 4 || argc > 5) {
        fprintf(stderr, "Usage: %s <patch-camx|patch-camx-smooth|patch-overlap|patch-anchorsync|patch-logtable|patch-camera-apk|patch-camera-apk-smooth|patch-mfl-prime> <src> <dst> [zoom_ui.dex]\n", argv[0]);
        return 2;
    }
    if (strcmp(argv[1], "patch-camx") == 0)              return cmd_patch_camx(argv[2], argv[3]);
    if (strcmp(argv[1], "patch-camx-smooth") == 0)       return cmd_patch_camx_ex(argv[2], argv[3], true);
    if (strcmp(argv[1], "patch-overlap") == 0)           return cmd_patch_overlap(argv[2], argv[3]);
    if (strcmp(argv[1], "patch-anchorsync") == 0)        return cmd_patch_anchorsync(argv[2], argv[3]);
    if (strcmp(argv[1], "patch-logtable") == 0)          return cmd_patch_logtable(argv[2], argv[3]);
    if (strcmp(argv[1], "patch-camera-apk") == 0)        return cmd_patch_camera_apk(argv[2], argv[3]);
    if (strcmp(argv[1], "patch-camera-apk-smooth") == 0) return cmd_patch_camera_apk_ex(argv[2], argv[3], true, argc == 5 ? argv[4] : NULL);
    if (strcmp(argv[1], "patch-mfl-prime") == 0)         return cmd_patch_mfl_prime(argv[2], argv[3]);
    fprintf(stderr, "ERR: unknown command %s\n", argv[1]);
    return 2;
}
