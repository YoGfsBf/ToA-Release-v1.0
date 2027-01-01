/* hle_disc.c - the game disc as seen by the HLE runtime: the extracted disc files (host: the read-only extracted
 * directory; PSP: a copy on the memory stick) plus the ISO sector map (discmap.txt: "lsn size ISO_PATH rel/path").
 * Serves path-based opens (fileio "cdrom0:\X;1", sceCdSearchFile) and LSN-based sector reads (a streaming RPC
 * server of the pack, a game's own CD file system). Sectors 0..N-1 are the synthetic ISO9660 metadata (iso_meta.bin), read on demand.
 * Every file the run touches is recorded (hle_disc_usage_dump: the list of disc files a platform needs). */
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include "hle.h"
#include "hle_prof.h"                          /* build 22: PZ_SCOPE zones */
#include "toa_lang.h"

#ifndef TOA_PATCHED_ISO_SYNC
#define TOA_PATCHED_ISO_SYNC 1
#endif
#ifndef TOA_MULTI_LANG_DISC
#define TOA_MULTI_LANG_DISC 1
#endif
/* Issue #1 (zero-config startup): synthesize files[] from toa.iso or extracted
 * SLUS-21386 files in ux0:data/toa/ when discmap.txt is absent. Flip to 0 to
 * require an explicit discmap.txt. */
#ifndef TOA_AUTO_DISCMAP
#define TOA_AUTO_DISCMAP 1
#endif

typedef struct { uint32_t lsn, size; char iso[96], rel[96]; int h; uint8_t in_iso; uint32_t reads; uint64_t bytes; } DiscFile;
static int iso_h = -1;
static int s_iso_meta_from_iso = 0;
static DiscFile *files;
static int nfiles;
/* the disc lock (psp/hle_psp.c; a no-op until an asynchronous reader thread of the pack exists, absent on
   the host): the reader thread and the game thread never use the file table / the platform's open files at once */
void hle_plat_disc_lock(void) __attribute__((weak));
void hle_plat_disc_unlock(void) __attribute__((weak));
#define DLOCK() do { if (hle_plat_disc_lock) hle_plat_disc_lock(); } while (0)
#define DUNLOCK() do { if (hle_plat_disc_unlock) hle_plat_disc_unlock(); } while (0)
const char *hle_disc_dir;
static uint64_t bytes_read, sector_reads;

/* Max Performance Stack (I/O): 32 MB in-RAM LRU sector/block read-ahead cache (1024 x 32 KB).
 * Flip HLE_DISC_CACHE_32MB to 0 to dial back to 16 MB (512 slots / 1024 KB max read). */
#ifndef HLE_DISC_CACHE_32MB
#define HLE_DISC_CACHE_32MB 1
#endif
#define DISC_CACHE_BLK_SHIFT 15u
#define DISC_CACHE_BLK_SZ    (1u << DISC_CACHE_BLK_SHIFT)
#if HLE_DISC_CACHE_32MB
#define DISC_CACHE_SLOTS     1024u
#define DISC_CACHE_WAYS      4u
#define DISC_CACHE_SETS      (DISC_CACHE_SLOTS / DISC_CACHE_WAYS)
#define DISC_CACHE_HASH_SH   56u
#define DISC_CACHE_MAX_READ  (2048u * 1024u)
#else
#define DISC_CACHE_SLOTS     512u
#define DISC_CACHE_WAYS      4u
#define DISC_CACHE_SETS      (DISC_CACHE_SLOTS / DISC_CACHE_WAYS)
#define DISC_CACHE_HASH_SH   57u
#define DISC_CACHE_MAX_READ  (1024u * 1024u)
#endif
typedef struct {
    int      h;
    uint32_t valid_len;
    uint64_t blk_off;
    uint32_t lru;
} DiscCacheEnt;
static DiscCacheEnt s_dc_ent[DISC_CACHE_SLOTS];
static uint8_t     *s_dc_mem = NULL;
static uint32_t     s_dc_clock = 0;
static uint64_t     s_dc_hits = 0, s_dc_misses = 0, s_dc_hit_bytes = 0;
static uint32_t     s_dc_w_calls = 0, s_dc_w_hits = 0, s_dc_w_misses = 0, s_dc_w_bypass = 0, s_dc_w_max_kb = 0;
static uint64_t     s_dc_w_bytes = 0;
static double       s_dc_w_sec = 0.0;

void hle_disc_win_report(uint32_t frame_no)
{
    if (!s_dc_w_calls) return;
    LOG("DISC_WIN f=%u reads=%u kb=%u ms=%.1f max=%uKB | hit=%u miss=%u byp=%u\n",
        frame_no, s_dc_w_calls, (unsigned)(s_dc_w_bytes >> 10), s_dc_w_sec * 1e3,
        s_dc_w_max_kb, s_dc_w_hits, s_dc_w_misses, s_dc_w_bypass);
    s_dc_w_calls = s_dc_w_hits = s_dc_w_misses = s_dc_w_bypass = s_dc_w_max_kb = 0;
    s_dc_w_bytes = 0;
    s_dc_w_sec = 0.0;
}

static int64_t disc_cached_pread(int h, uint64_t off, void *dst, uint32_t n)
{
    if (n == 0u) return 0;
    double t0 = hle_host_seconds();
    s_dc_w_calls++;
    s_dc_w_bytes += n;
    uint32_t kb = (n + 1023u) >> 10;
    if (kb > s_dc_w_max_kb) s_dc_w_max_kb = kb;
    if (n > DISC_CACHE_MAX_READ) {
        s_dc_w_bypass++;
        int64_t r = hle_plat_pread(h, off, dst, n);
        s_dc_w_sec += hle_host_seconds() - t0;
        return r;
    }
    if (!s_dc_mem) {
        s_dc_mem = (uint8_t *)malloc((size_t)DISC_CACHE_SLOTS * DISC_CACHE_BLK_SZ);
        if (!s_dc_mem) {
            int64_t r = hle_plat_pread(h, off, dst, n);
            s_dc_w_sec += hle_host_seconds() - t0;
            return r;
        }
        for (uint32_t i = 0; i < DISC_CACHE_SLOTS; i++) s_dc_ent[i].h = -1;
    }
    uint8_t *out = (uint8_t *)dst;
    uint32_t done = 0;
    while (done < n) {
        uint64_t cur = off + done;
        uint64_t blk_off = cur & ~((uint64_t)DISC_CACHE_BLK_SZ - 1ULL);
        uint32_t in_blk = (uint32_t)(cur - blk_off);
        uint32_t want = n - done;
        if (want > DISC_CACHE_BLK_SZ - in_blk) want = DISC_CACHE_BLK_SZ - in_blk;
        uint64_t key = ((uint64_t)(uint32_t)h << 40) ^ (blk_off >> DISC_CACHE_BLK_SHIFT);
        uint32_t set = (uint32_t)((key * 11400714819323198485ULL) >> DISC_CACHE_HASH_SH) & (DISC_CACHE_SETS - 1u);
        uint32_t base = set * DISC_CACHE_WAYS;
        int hit = -1;
        uint32_t victim = base, best_lru = 0xFFFFFFFFu;
        for (uint32_t w = 0; w < DISC_CACHE_WAYS; w++) {
            DiscCacheEnt *e = &s_dc_ent[base + w];
            if (e->h == h && e->blk_off == blk_off) { hit = (int)(base + w); break; }
            if (e->h < 0) { victim = base + w; best_lru = 0; }
            else if (e->lru < best_lru) { best_lru = e->lru; victim = base + w; }
        }
        uint32_t slot;
        if (hit >= 0) {
            slot = (uint32_t)hit;
            s_dc_hits++;
            s_dc_w_hits++;
            s_dc_hit_bytes += want;
        } else {
            slot = victim;
            uint8_t *buf = s_dc_mem + (size_t)slot * DISC_CACHE_BLK_SZ;
            int64_t got = hle_plat_pread(h, blk_off, buf, DISC_CACHE_BLK_SZ);
            if (got <= 0) {
                s_dc_ent[slot].h = -1;
                s_dc_w_sec += hle_host_seconds() - t0;
                return done ? (int64_t)done : got;
            }
            s_dc_ent[slot].h = h;
            s_dc_ent[slot].blk_off = blk_off;
            s_dc_ent[slot].valid_len = (uint32_t)got;
            s_dc_misses++;
            s_dc_w_misses++;
        }
        s_dc_ent[slot].lru = ++s_dc_clock;
        uint32_t avail = s_dc_ent[slot].valid_len;
        if (in_blk >= avail) break;
        uint32_t take = avail - in_blk;
        if (take > want) take = want;
        memcpy(out + done, s_dc_mem + (size_t)slot * DISC_CACHE_BLK_SZ + in_blk, take);
        done += take;
        if (take < want) break;
    }
    s_dc_w_sec += hle_host_seconds() - t0;
    return (int64_t)done;
}

/* replacement files (host --disc-override ISO=PATH; the PSP stage simply holds the replacement in disc/): e.g. a
   settings file with a smaller heap size for the PSP's memory; same size, so the ISO metadata stays */
static struct { char iso[96]; char path[400]; } overrides[8];
static int noverrides;

void hle_disc_add_override(const char *iso, const char *path)
{
    if (noverrides < 8) {
        snprintf(overrides[noverrides].iso, sizeof overrides[0].iso, "%s", iso);
        snprintf(overrides[noverrides].path, sizeof overrides[0].path, "%s", path);
        noverrides++;
    }
}

static int try_open_lang_override(DiscFile *f, int quiet)
{
#if TOA_MULTI_LANG_DISC
    char path[512];
    const char *lc = toa_lang_code();
    if (lc && lc[0]) {
        snprintf(path, sizeof path, "ux0:data/toa/lang/%s/%s", lc, f->rel);
        int h = hle_plat_open(path);
        if (h >= 0) {
            int64_t sz = hle_plat_size(h);
            if (sz > 0) f->size = (uint32_t)sz;
            f->h = h;
            f->in_iso = 0;
            if (!quiet) LOG("disc: %s lang(%s) override -> %s (%u B)\n", f->iso, lc, path, f->size);
            return h;
        }
    }
    snprintf(path, sizeof path, "ux0:data/toa/patch/%s", f->rel);
    int h = hle_plat_open(path);
    if (h >= 0) {
        int64_t sz = hle_plat_size(h);
        if (sz > 0) f->size = (uint32_t)sz;
        f->h = h;
        f->in_iso = 0;
        if (!quiet) LOG("disc: %s patch override -> %s (%u B)\n", f->iso, path, f->size);
        return h;
    }
#else
    (void)f; (void)quiet;
#endif
    return -1;
}

static int open_entry(DiscFile *f)
{
    if (f->h >= 0) return f->h;
    if (try_open_lang_override(f, 0) >= 0) return f->h;
    char path[512];
    snprintf(path, sizeof path, "%s/%s", hle_disc_dir, f->rel);
    for (int i = 0; i < noverrides; i++)
        if (strcmp(overrides[i].iso, f->iso) == 0) {
            snprintf(path, sizeof path, "%s", overrides[i].path);
            LOG("disc: %s served from %s\n", f->iso, path);
        }
    f->h = hle_plat_open(path);
    if (f->h >= 0) {
        int64_t sz = hle_plat_size(f->h);
        if (sz > 0 && (uint32_t)sz != f->size) f->size = (uint32_t)sz;
        return f->h;
    }
    if (f->h < 0 && iso_h >= 0) { f->h = iso_h; f->in_iso = 1; return f->h; }
    if (f->h < 0) LOG("disc: cannot open %s\n", path);
    return f->h;
}

/* sectors 0..meta_sectors-1: synthetic ISO9660 volume descriptors / path tables / directories (iso_meta.bin) - for
   a game that parses the file system itself through sector reads */
static int meta_h = -1;
static uint32_t meta_sectors;

/* whole small text file into a malloc'ed, NUL-terminated buffer */
static char *slurp(const char *path, size_t *len)
{
    int h = hle_plat_open(path);
    if (h < 0) return NULL;
    int64_t n = hle_plat_size(h);
    if (n < 0 || n > (1 << 22)) return NULL;
    char *b = malloc((size_t)n + 1);
    if (!b || hle_plat_pread(h, 0, b, (uint32_t)n) != n) { free(b); return NULL; }
    b[n] = 0;
    if (len) *len = (size_t)n;
    return b;
}

static int cmp_disc_lsn(const void *a, const void *b)
{
    uint32_t la = ((const DiscFile *)a)->lsn, lb = ((const DiscFile *)b)->lsn;
    return (la > lb) - (la < lb);
}

int hle_disc_init(const char *dir, const char *mapfile, const char *metafile)
{
    hle_disc_dir = dir;
    {
        char iso_path[512];
        snprintf(iso_path, sizeof iso_path, "%s/../toa.iso", dir);
        iso_h = hle_plat_open(iso_path);
        if (iso_h < 0) iso_h = hle_plat_open("ux0:data/toa/toa.iso");
        if (iso_h >= 0) LOG("disc: 64-bit ISO fallback active (%lld B)\n", (long long)hle_plat_size(iso_h));
    }
    meta_h = hle_plat_open(metafile);
    int64_t msz = meta_h >= 0 ? hle_plat_size(meta_h) : -1;
    if (msz > 0) {
        meta_sectors = (uint32_t)(msz / 2048);
        LOG("disc: ISO9660 metadata sectors 0-%u from %s\n", meta_sectors - 1, metafile);
    } else {
        meta_h = -1;
        LOG("disc: no %s - file-system sectors will read as zeros\n", metafile);
    }
    int cap = 512;
    files = calloc(cap, sizeof *files);
    char *text = slurp(mapfile, NULL);
    if (text) {
        for (char *line = text; line && *line;) {
            char *nl = strchr(line, '\n');
            if (nl) *nl = 0;
            DiscFile f;
            memset(&f, 0, sizeof f);
            f.h = -1;
            if (sscanf(line, "%u %u %95s %95s", &f.lsn, &f.size, f.iso, f.rel) == 4) {
                if (nfiles == cap) files = realloc(files, (cap *= 2) * sizeof *files);
                files[nfiles++] = f;
            }
            line = nl ? nl + 1 : NULL;
        }
        free(text);
    }
#if TOA_AUTO_DISCMAP
    else {
        LOG("disc: no %s - synthesizing disc map automatically\n", mapfile);
        if (iso_h >= 0) {
            uint8_t pvd[2048];
            if (hle_plat_pread(iso_h, 16ULL * 2048ULL, pvd, 2048) == 2048 &&
                pvd[0] == 1 && memcmp(pvd + 1, "CD001", 5) == 0) {
                uint32_t root_lsn = (uint32_t)pvd[158] | ((uint32_t)pvd[159] << 8) |
                                    ((uint32_t)pvd[160] << 16) | ((uint32_t)pvd[161] << 24);
                uint32_t root_sz  = (uint32_t)pvd[166] | ((uint32_t)pvd[167] << 8) |
                                    ((uint32_t)pvd[168] << 16) | ((uint32_t)pvd[169] << 24);
                if (root_sz > 0 && root_sz <= 65536u) {
                    uint8_t *dirbuf = (uint8_t *)malloc(root_sz);
                    if (dirbuf && hle_plat_pread(iso_h, (uint64_t)root_lsn * 2048ULL, dirbuf, root_sz) == (int64_t)root_sz) {
                        uint32_t min_lsn = 0xFFFFFFFFu;
                        for (uint32_t off = 0; off < root_sz;) {
                            uint8_t rlen = dirbuf[off];
                            if (rlen == 0) { off = (off + 2048u) & ~2047u; continue; }
                            if (off + rlen > root_sz) break;
                            uint8_t flags = dirbuf[off + 25], nlen = dirbuf[off + 32];
                            if (!(flags & 2u) && nlen > 0 && off + 33u + nlen <= root_sz) {
                                DiscFile f;
                                memset(&f, 0, sizeof f);
                                f.h = -1;
                                size_t k = 0;
                                for (uint8_t j = 0; j < nlen && k + 1 < sizeof f.iso; j++) {
                                    char ch = (char)dirbuf[off + 33u + j];
                                    if (ch == ';') break;
                                    f.iso[k++] = (char)toupper((unsigned char)ch);
                                }
                                if (k > 0 && f.iso[k - 1] == '.') k--;
                                f.iso[k] = 0;
                                snprintf(f.rel, sizeof f.rel, "%s", f.iso);
                                f.lsn  = (uint32_t)dirbuf[off + 2]  | ((uint32_t)dirbuf[off + 3] << 8) |
                                         ((uint32_t)dirbuf[off + 4] << 16) | ((uint32_t)dirbuf[off + 5] << 24);
                                f.size = (uint32_t)dirbuf[off + 10] | ((uint32_t)dirbuf[off + 11] << 8) |
                                         ((uint32_t)dirbuf[off + 12] << 16) | ((uint32_t)dirbuf[off + 13] << 24);
                                if (f.lsn > 0 && f.lsn < min_lsn) min_lsn = f.lsn;
                                if (nfiles == cap) files = realloc(files, (cap *= 2) * sizeof *files);
                                files[nfiles++] = f;
                            }
                            off += rlen;
                        }
                        if (nfiles > 0) {
                            s_iso_meta_from_iso = 1;
                            if (meta_h < 0 && min_lsn != 0xFFFFFFFFu) meta_sectors = min_lsn;
                            LOG("disc: auto-mapped %d files from toa.iso ISO9660 root\n", nfiles);
                        }
                    }
                    free(dirbuf);
                }
            }
        }
        if (nfiles == 0) {
            static const char *const k_toa_files[] = {
                "TO7BGM.CVM", "TO7BTL.CVM", "TO7EV.CVM", "TO7FIELD.CVM", "TO7MAP.CVM",
                "TO7MOV.CVM", "TO7NPC.CVM", "TO7ROOT.CVM", "TO7SE.CVM", "SLUS_213.86",
                "SYSTEM.CNF", "IOPRP300.IMG", "IRXARC.BIN", "CEI.IRX", "PFM.IRX", "SDM.IRX"
            };
            uint32_t next_lsn = 282u;
            int cvm_count = 0;
            for (unsigned i = 0; i < sizeof k_toa_files / sizeof k_toa_files[0]; i++) {
                DiscFile f;
                memset(&f, 0, sizeof f);
                f.h = -1;
                snprintf(f.iso, sizeof f.iso, "%s", k_toa_files[i]);
                snprintf(f.rel, sizeof f.rel, "%s", k_toa_files[i]);
                int h = try_open_lang_override(&f, 1);
                if (h < 0) {
                    char path[512];
                    snprintf(path, sizeof path, "%s/%s", dir, f.rel);
                    h = hle_plat_open(path);
                    if (h >= 0) {
                        int64_t sz = hle_plat_size(h);
                        if (sz > 0) f.size = (uint32_t)sz;
                    }
                }
                f.h = -1;
                if (h >= 0 && f.size > 0) {
                    f.lsn = next_lsn;
                    next_lsn += (f.size + 2047u) / 2048u;
                    if (strstr(f.iso, ".CVM")) cvm_count++;
                    if (nfiles == cap) files = realloc(files, (cap *= 2) * sizeof *files);
                    files[nfiles++] = f;
                }
            }
            if (cvm_count == 0) {
                LOG("disc: auto-map found no TO7*.CVM files in %s\n", dir);
                nfiles = 0;
                return 0;
            }
            LOG("disc: auto-mapped %d extracted files (%d CVMs) from %s\n", nfiles, cvm_count, dir);
        }
    }
#else
    else { LOG("disc: cannot read the disc map %s\n", mapfile); return 0; }
#endif
#if TOA_PATCHED_ISO_SYNC
    if (iso_h >= 0 && nfiles > 0) {
        uint8_t pvd[2048];
        if (hle_plat_pread(iso_h, 16ULL * 2048ULL, pvd, 2048) == 2048 &&
            pvd[0] == 1 && memcmp(pvd + 1, "CD001", 5) == 0) {
            uint32_t root_lsn = (uint32_t)pvd[158] | ((uint32_t)pvd[159] << 8) |
                                ((uint32_t)pvd[160] << 16) | ((uint32_t)pvd[161] << 24);
            uint32_t root_sz  = (uint32_t)pvd[166] | ((uint32_t)pvd[167] << 8) |
                                ((uint32_t)pvd[168] << 16) | ((uint32_t)pvd[169] << 24);
            if (root_sz > 0 && root_sz <= 65536u) {
                uint8_t *dirbuf = (uint8_t *)malloc(root_sz);
                if (dirbuf && hle_plat_pread(iso_h, (uint64_t)root_lsn * 2048ULL, dirbuf, root_sz) == (int64_t)root_sz) {
                    uint32_t off = 0;
                    int updated = 0;
                    while (off < root_sz) {
                        uint8_t rlen = dirbuf[off];
                        if (rlen == 0) { off = (off + 2048u) & ~2047u; continue; }
                        if (off + rlen > root_sz) break;
                        uint8_t flags = dirbuf[off + 25];
                        uint8_t nlen  = dirbuf[off + 32];
                        if (!(flags & 2u) && nlen > 0 && off + 33u + nlen <= root_sz) {
                            char nm[96];
                            size_t k = 0;
                            for (uint8_t j = 0; j < nlen && k + 1 < sizeof(nm); j++) {
                                char ch = (char)dirbuf[off + 33u + j];
                                if (ch == ';') break;
                                nm[k++] = (char)toupper((unsigned char)ch);
                            }
                            if (k > 0 && nm[k - 1] == '.') k--;
                            nm[k] = '\0';
                            uint32_t flsn = (uint32_t)dirbuf[off + 2] | ((uint32_t)dirbuf[off + 3] << 8) |
                                            ((uint32_t)dirbuf[off + 4] << 16) | ((uint32_t)dirbuf[off + 5] << 24);
                            uint32_t fsz  = (uint32_t)dirbuf[off + 10] | ((uint32_t)dirbuf[off + 11] << 8) |
                                            ((uint32_t)dirbuf[off + 12] << 16) | ((uint32_t)dirbuf[off + 13] << 24);
                            for (int i = 0; i < nfiles; i++) {
                                char key[96];
                                snprintf(key, sizeof(key), "%s", files[i].iso);
                                size_t kl = strlen(key);
                                if (kl > 0 && key[kl - 1] == '.') key[kl - 1] = '\0';
                                if (strcmp(key, nm) == 0) {
                                    if (files[i].lsn != flsn || files[i].size != fsz) {
                                        LOG("disc: ISO sync %s LSN %u->%u size %u->%u\n",
                                            nm, files[i].lsn, flsn, files[i].size, fsz);
                                        files[i].lsn = flsn;
                                        files[i].size = fsz;
                                        updated++;
                                    }
                                    break;
                                }
                            }
                        }
                        off += rlen;
                    }
                    if (updated > 0) {
                        s_iso_meta_from_iso = 1;
                        LOG("disc: synced %d modified ISO9660 entries from toa.iso (using live ISO metadata)\n", updated);
                    }
                }
                free(dirbuf);
            }
        }
    }
#endif
    if (nfiles > 1) qsort(files, (size_t)nfiles, sizeof *files, cmp_disc_lsn);
    LOG("disc: %d files mapped from %s, files in %s\n", nfiles, mapfile, dir);
    return nfiles > 0;
}

/* "cdrom0:\DATA\FILE.DAT;1" -> "DATA/FILE.DAT" */
static void normalise(const char *in, char *out, size_t n)
{
    const char *p = in;
    const char *colon = strchr(p, ':');
    if (colon && colon - p < 8) p = colon + 1;
    while (*p == '\\' || *p == '/') p++;
    size_t k = 0;
    for (; *p && k + 1 < n; p++) {
        if (*p == ';') break;
        out[k++] = *p == '\\' ? '/' : (char)toupper((unsigned char)*p);
    }
    out[k] = 0;
}

static DiscFile *find_path(const char *guest_path)
{
    char key[256];
    normalise(guest_path, key, sizeof key);
    for (int i = 0; i < nfiles; i++) {
        char iso[96];
        snprintf(iso, sizeof iso, "%s", files[i].iso);
        size_t l = strlen(iso);
        if (l && iso[l - 1] == '.') iso[l - 1] = 0;
        if (strcmp(iso, key) == 0) return &files[i];
    }
    return NULL;
}

int hle_disc_lookup(const char *guest_path, uint32_t *lsn, uint32_t *size)
{
    DiscFile *f = find_path(guest_path);
    if (!f) return 0;
    *lsn = f->lsn;
    *size = f->size;
    return 1;
}

/* path-based handles: index into files[] */
static int hle_disc_open_unlocked(const char *guest_path, uint32_t *size_out)
{
    DiscFile *f = find_path(guest_path);
    if (!f || open_entry(f) < 0) return -1;
    if (size_out) *size_out = f->size;
    return (int)(f - files);
}

int hle_disc_open(const char *guest_path, uint32_t *size_out)
{
    DLOCK();
    int r = hle_disc_open_unlocked(guest_path, size_out);
    DUNLOCK();
    return r;
}

static int64_t hle_disc_read_fd_unlocked(int idx, uint64_t off, void *dst, uint32_t n)
{
    PZ_SCOPE(disc);
    if (idx < 0 || idx >= nfiles) return -1;
    DiscFile *f = &files[idx];
    if (open_entry(f) < 0) return -1;
    if (off >= f->size) return 0;
    if (off + n > f->size) n = (uint32_t)(f->size - off);
    uint64_t real_off = off + (f->in_iso ? (uint64_t)f->lsn * 2048ULL : 0ULL);
    int64_t r = disc_cached_pread(f->h, real_off, dst, n);
    if (r > 0) {
        bytes_read += (uint64_t)r;
        f->bytes += (uint64_t)r;
    }
    f->reads++;
    return r;
}

int64_t hle_disc_read_fd(int idx, uint64_t off, void *dst, uint32_t n)
{
    DLOCK();
    int64_t r = hle_disc_read_fd_unlocked(idx, off, dst, n);
    DUNLOCK();
    return r;
}

void hle_disc_close(int idx) { (void)idx; }

static DiscFile *file_of_lsn(uint32_t lsn)
{
    int lo = 0, hi = nfiles - 1, best = -1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (files[mid].lsn <= lsn) { best = mid; lo = mid + 1; } else hi = mid - 1;
    }
    if (best < 0) return NULL;
    DiscFile *f = &files[best];
    uint32_t nsect = (f->size + 2047) / 2048;
    if (lsn >= f->lsn + (nsect ? nsect : 1)) return NULL;
    return f;
}

const char *hle_disc_name_of_lsn(uint32_t lsn)
{
    if (lsn < meta_sectors) return "<ISO9660 metadata>";
    DiscFile *f = file_of_lsn(lsn);
    return f ? f->iso : "<no file>";
}

volatile uint64_t g_last_disc_read_frame = 0ull;

int hle_disc_read_lsn(uint32_t lsn, uint32_t nsect, void *dst)
{
    g_last_disc_read_frame = hle_frame;
    DLOCK();
    uint8_t *out = dst;
    int ok = 0;
    sector_reads++;
    for (uint32_t s = 0; s < nsect;) {
        if (lsn + s < meta_sectors) {
            uint32_t cnt = meta_sectors - (lsn + s);
            if (cnt > nsect - s) cnt = nsect - s;
            int mh = (s_iso_meta_from_iso && iso_h >= 0) ? iso_h : meta_h;
            if (hle_plat_pread(mh, (uint64_t)(lsn + s) * 2048, out + (size_t)s * 2048, cnt * 2048) != (int64_t)cnt * 2048) {
                memset(out + (size_t)s * 2048, 0, (size_t)cnt * 2048);
                ok = -1;
            }
            s += cnt;
            continue;
        }
        DiscFile *f = file_of_lsn(lsn + s);
        if (!f) {
            if (iso_h >= 0) {
                int64_t r = disc_cached_pread(iso_h, (uint64_t)(lsn + s) * 2048ULL, out + (size_t)s * 2048, 2048);
                if (r < 2048) { memset(out + (size_t)s * 2048 + (r > 0 ? r : 0), 0, 2048 - (r > 0 ? (size_t)r : 0)); ok = -1; }
                else bytes_read += 2048;
            } else {
                memset(out + (size_t)s * 2048, 0, 2048);
                ok = -1;
            }
            s++;
            continue;
        }
        uint32_t fsect = (f->size + 2047) / 2048;
        uint32_t first = lsn + s - f->lsn, cnt = fsect - first;
        if (cnt > nsect - s) cnt = nsect - s;
        /* bytes past the file end (the last sector's tail) or past a short read are zero-filled */
        uint64_t foff = (uint64_t)first * 2048, want = (uint64_t)cnt * 2048;
        int64_t r = hle_disc_read_fd_unlocked((int)(f - files), foff, out + (size_t)s * 2048, cnt * 2048);
        if (r < 0) { ok = -1; r = 0; }
        if ((uint64_t)r < want) memset(out + (size_t)s * 2048 + r, 0, (size_t)(want - (uint64_t)r));
        s += cnt;
    }
    DUNLOCK();
    return ok;
}

/* hle_disc_read_lsn for an asynchronous reader thread of the pack - no profiler zone and
   no log line (the profiler and the log buffer belong to the game thread), the same files, zero fill and result */
int hle_disc_read_lsn_quiet(uint32_t lsn, uint32_t nsect, void *dst)
{
    g_last_disc_read_frame = hle_frame;
    DLOCK();
    uint8_t *out = dst;
    int ok = 0;
    sector_reads++;
    for (uint32_t s = 0; s < nsect;) {
        if (lsn + s < meta_sectors) {
            uint32_t cnt = meta_sectors - (lsn + s);
            if (cnt > nsect - s) cnt = nsect - s;
            int mh = (s_iso_meta_from_iso && iso_h >= 0) ? iso_h : meta_h;
            if (hle_plat_pread(mh, (uint64_t)(lsn + s) * 2048, out + (size_t)s * 2048, cnt * 2048) != (int64_t)cnt * 2048) {
                memset(out + (size_t)s * 2048, 0, (size_t)cnt * 2048);
                ok = -1;
            }
            s += cnt;
            continue;
        }
        DiscFile *f = file_of_lsn(lsn + s);
        if (!f) {
            if (iso_h >= 0) {
                int64_t r = disc_cached_pread(iso_h, (uint64_t)(lsn + s) * 2048ULL, out + (size_t)s * 2048, 2048);
                if (r < 2048) { memset(out + (size_t)s * 2048 + (r > 0 ? r : 0), 0, 2048 - (r > 0 ? (size_t)r : 0)); ok = -1; }
                else bytes_read += 2048;
            } else {
                memset(out + (size_t)s * 2048, 0, 2048);
                ok = -1;
            }
            s++;
            continue;
        }
        uint32_t fsect = (f->size + 2047) / 2048;
        uint32_t first = lsn + s - f->lsn, cnt = fsect - first;
        if (cnt > nsect - s) cnt = nsect - s;
        uint64_t foff = (uint64_t)first * 2048, want = (uint64_t)cnt * 2048;
        int64_t r = -1;
        if (f->h < 0) {                                    /* open_entry without its log lines */
            if (try_open_lang_override(f, 1) < 0) {
                char path[512];
                snprintf(path, sizeof path, "%s/%s", hle_disc_dir, f->rel);
                for (int i = 0; i < noverrides; i++)
                    if (strcmp(overrides[i].iso, f->iso) == 0) snprintf(path, sizeof path, "%s", overrides[i].path);
                f->h = hle_plat_open(path);
                if (f->h >= 0) {
                    int64_t sz = hle_plat_size(f->h);
                    if (sz > 0 && (uint32_t)sz != f->size) f->size = (uint32_t)sz;
                }
                if (f->h < 0 && iso_h >= 0) { f->h = iso_h; f->in_iso = 1; }
            }
        }
        if (f->h >= 0 && foff < f->size) {
            uint32_t n = cnt * 2048;
            if (foff + n > f->size) n = (uint32_t)(f->size - foff);
            r = disc_cached_pread(f->h, foff + (f->in_iso ? (uint64_t)f->lsn * 2048ULL : 0ULL), out + (size_t)s * 2048, n);
            if (r > 0) { f->bytes += (uint64_t)r; bytes_read += (uint64_t)r; }
            f->reads++;
        } else if (f->h >= 0) r = 0;
        if (r < 0) { ok = -1; r = 0; }
        if ((uint64_t)r < want) memset(out + (size_t)s * 2048 + r, 0, (size_t)(want - (uint64_t)r));
        s += cnt;
    }
    DUNLOCK();
    return ok;
}

void hle_disc_report(void)
{
    int used = 0;
    uint64_t used_size = 0;
    for (int i = 0; i < nfiles; i++)
        if (files[i].reads) { used++; used_size += files[i].size; }
    LOG("disc: %llu bytes read, %llu sector-read requests, %d files touched (%llu bytes of files) | cache hits=%llu misses=%llu hit_kb=%llu\n",
        (unsigned long long)bytes_read, (unsigned long long)sector_reads, used, (unsigned long long)used_size,
        (unsigned long long)s_dc_hits, (unsigned long long)s_dc_misses, (unsigned long long)(s_dc_hit_bytes >> 10));
}

/* "ISO_PATH size bytes_read reads" for every file the run read: the disc files a platform must have */
void hle_disc_usage_dump(const char *path)
{
    if (!path) return;
    FILE *f = fopen(path, "w");
    if (!f) return;
    for (int i = 0; i < nfiles; i++)
        if (files[i].reads)
            fprintf(f, "%s %u %llu %u\n", files[i].iso, files[i].size, (unsigned long long)files[i].bytes,
                    files[i].reads);
    fclose(f);
}
