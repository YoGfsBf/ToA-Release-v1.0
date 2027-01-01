/* toa_fmv.c — Hardware-accelerated external MP4 + direct TO7MOV.CVM .SFD FMV playback
 *
 * Hooks SLUS_213.86 CRI Sofdec movie lifecycle via -Wl,--wrap=...:
 *   fn_002ae030 (MovieStart)  : extracts movie basename from CTO7APP+0x358 (e.g. "mov/AS_001.sfd").
 *                               Priority 1: ux0:data/toa/movies/<lang>/<STEM>.mp4 or movies/<STEM>.mp4
 *                                           via PS Vita hardware SceAvPlayer (H.264/AAC).
 *                               Priority 2: automatic fallback directly from TO7MOV.CVM inside toa.iso
 *                                           (MPEG-2 + CRI ADX via VitaSDK libavcodec/libavformat,
 *                                           ARM NEON YUV420P->NV12 pack + GXM hardware NV12 shader).
 *   fn_002addc0 (MovieUpdate) : immediately triggers MovieFinish state restore after playback/skip.
 *   fn_002adf50 (MovieRender) : no-op while wrapped.
 *   fn_002adf80 (MovieFinish) : restores CTO7APP mode (+0x3AC / +0x3AE) cleanly without calling ov4 Sofdec.
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "r5900_rt.h"
#include "hle.h"
#include "toa_lang.h"

#ifdef __vita__
#include <malloc.h>
#include <psp2/avplayer.h>
#include <psp2/audioout.h>
#include <psp2/ctrl.h>
#include <psp2/gxm.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/sysmodule.h>
#include "gxv.h"
#include "svc_audio_out.h"

#define FMV_DIR "ux0:data/toa/movies/"
#define FMV_MAX_TEX_BLOCKS 32

typedef struct {
    SceUID uid;
    void  *base;
    uint32_t size;
} FmvTexBlock;

static FmvTexBlock s_tex_blocks[FMV_MAX_TEX_BLOCKS];
static int s_avplayer_mod_loaded = 0;

static void *fmv_alloc(void *argp, uint32_t alignment, uint32_t size)
{
    (void)argp;
    if (alignment < 16u) alignment = 16u;
    return memalign(alignment, size);
}

static void fmv_free(void *argp, void *ptr)
{
    (void)argp;
    free(ptr);
}

static void *fmv_alloc_tex(void *argp, uint32_t alignment, uint32_t size)
{
    (void)argp;
    (void)alignment;
    int slot = -1;
    for (int i = 0; i < FMV_MAX_TEX_BLOCKS; i++) {
        if (s_tex_blocks[i].base == NULL) { slot = i; break; }
    }
    if (slot < 0) return NULL;

    /* Prefer physically contiguous uncached LPDDR (1MB aligned) so gxv CDRAM stays untouched */
    uint32_t sz_phy = (size + 0xFFFFFu) & ~0xFFFFFu;
    SceUID uid = sceKernelAllocMemBlock("fmv_tex", SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_PHYCONT_NC_RW, sz_phy, NULL);
    uint32_t mapped_sz = sz_phy;
    if (uid < 0) {
        uint32_t sz_cdram = (size + 0x3FFFFu) & ~0x3FFFFu;
        uid = sceKernelAllocMemBlock("fmv_tex_c", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, sz_cdram, NULL);
        mapped_sz = sz_cdram;
    }
    if (uid < 0) {
        LOG("FMV: alloc_tex(%u) failed uid=0x%08x\n", (unsigned)size, (unsigned)uid);
        return NULL;
    }
    void *base = NULL;
    int r = sceKernelGetMemBlockBase(uid, &base);
    if (r < 0 || !base) {
        sceKernelFreeMemBlock(uid);
        return NULL;
    }
    r = sceGxmMapMemory(base, mapped_sz, SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE);
    if (r < 0) {
        LOG("FMV: sceGxmMapMemory(%p, %u) failed rc=0x%08x\n", base, (unsigned)mapped_sz, (unsigned)r);
        sceKernelFreeMemBlock(uid);
        return NULL;
    }
    s_tex_blocks[slot].uid = uid;
    s_tex_blocks[slot].base = base;
    s_tex_blocks[slot].size = mapped_sz;
    return base;
}

static void fmv_free_tex(void *argp, void *ptr)
{
    (void)argp;
    if (!ptr) return;
    for (int i = 0; i < FMV_MAX_TEX_BLOCKS; i++) {
        if (s_tex_blocks[i].base == ptr) {
            sceGxmUnmapMemory(ptr);
            sceKernelFreeMemBlock(s_tex_blocks[i].uid);
            s_tex_blocks[i].uid = -1;
            s_tex_blocks[i].base = NULL;
            s_tex_blocks[i].size = 0;
            return;
        }
    }
}

typedef struct {
    SceAvPlayerHandle player;
    volatile int run;
} FmvAudioCtx;

static int fmv_audio_thread(SceSize args, void *argp)
{
    (void)args;
    FmvAudioCtx *ctx = *(FmvAudioCtx **)argp;
    int cur_rate = 48000;
    int cur_ch = 2;
    int port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_BGM, 1024, cur_rate, SCE_AUDIO_OUT_MODE_STEREO);
    if (port < 0) {
        port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN, 1024, cur_rate, SCE_AUDIO_OUT_MODE_STEREO);
    }
    if (port < 0) {
        LOG("FMV: sceAudioOutOpenPort failed 0x%08x\n", (unsigned)port);
        return 0;
    }
    int vol[2] = { SCE_AUDIO_VOLUME_0DB, SCE_AUDIO_VOLUME_0DB };
    sceAudioOutSetVolume(port, SCE_AUDIO_VOLUME_FLAG_L_CH | SCE_AUDIO_VOLUME_FLAG_R_CH, vol);

    SceAvPlayerFrameInfo aframe;
    memset(&aframe, 0, sizeof(aframe));

    while (ctx->run) {
        if (sceAvPlayerIsActive(ctx->player) && sceAvPlayerGetAudioData(ctx->player, &aframe)) {
            int sr = (int)aframe.details.audio.sampleRate;
            int ch = (int)aframe.details.audio.channelCount;
            if (sr >= 8000 && sr <= 48000 && (ch == 1 || ch == 2)) {
                if (sr != cur_rate || ch != cur_ch) {
                    sceAudioOutSetConfig(port, 1024, sr, ch == 1 ? SCE_AUDIO_OUT_MODE_MONO : SCE_AUDIO_OUT_MODE_STEREO);
                    cur_rate = sr;
                    cur_ch = ch;
                }
            }
            if (aframe.pData) {
                sceAudioOutOutput(port, aframe.pData);
            }
        } else {
            sceKernelDelayThread(2000);
        }
    }

    sceAudioOutReleasePort(port);
    return 0;
}

static int fmv_file_exists(const char *path)
{
    SceIoStat st;
    return sceIoGetstat(path, &st) >= 0 && st.st_size > 0;
}

static int toa_fmv_play_mp4(const char *mp4_path)
{
    if (!fmv_file_exists(mp4_path)) {
        return 0;
    }
    if (!s_avplayer_mod_loaded) {
        if (sceSysmoduleIsLoaded(SCE_SYSMODULE_AVPLAYER) != SCE_SYSMODULE_LOADED) {
            int rc = sceSysmoduleLoadModule(SCE_SYSMODULE_AVPLAYER);
            LOG("FMV: sceSysmoduleLoadModule(AVPLAYER) rc=0x%08x\n", (unsigned)rc);
            if (rc < 0) return 0;
        }
        s_avplayer_mod_loaded = 1;
    }

    /* Wait for Core 1 gfx_worker_thread to finish all queued DMA so it cannot race on GXM */
    extern void toa_gfx_drain_ring(void);
    toa_gfx_drain_ring();

    /* End any active game GXM scene before taking over display frames */
    int was_in_frame = gxv_is_in_frame();
    if (was_in_frame) gxv_frame_end();
    gxv_finish_gpu();

    /* Silence game audio ring while FMV audio plays */
    svc_audio_out_set_mute(1);
    svc_audio_out_flush();

    SceAvPlayerInitData init;
    memset(&init, 0, sizeof(init));
    init.memoryReplacement.allocate = fmv_alloc;
    init.memoryReplacement.deallocate = fmv_free;
    init.memoryReplacement.allocateTexture = fmv_alloc_tex;
    init.memoryReplacement.deallocateTexture = fmv_free_tex;
    init.basePriority = 0xA0;
    init.numOutputVideoFrameBuffers = 2;
    init.autoStart = SCE_TRUE;

    SceAvPlayerHandle player = sceAvPlayerInit(&init);
    if (!player) {
        LOG("FMV: sceAvPlayerInit failed\n");
        svc_audio_out_set_mute(0);
        if (was_in_frame) gxv_frame_begin();
        return 0;
    }

    int add_rc = sceAvPlayerAddSource(player, mp4_path);
    LOG("FMV: playing %s (add_rc=0x%08x)\n", mp4_path, (unsigned)add_rc);
    if (add_rc < 0) {
        sceAvPlayerClose(player);
        svc_audio_out_set_mute(0);
        if (was_in_frame) gxv_frame_begin();
        return 0;
    }

    FmvAudioCtx actx;
    actx.player = player;
    actx.run = 1;
    FmvAudioCtx *actx_ptr = &actx;
    SceUID ath = sceKernelCreateThread("toa_fmv_aud", fmv_audio_thread, 0x10000100 - 12, 0x10000, 0, 0, NULL);
    if (ath >= 0) sceKernelStartThread(ath, sizeof(actx_ptr), &actx_ptr);

    SceAvPlayerFrameInfo vframe;
    memset(&vframe, 0, sizeof(vframe));
    const void *last_data = NULL;
    unsigned last_w = 0, last_h = 0;

    SceUInt64 t_start = sceKernelGetProcessTimeWide();
    int seen_active = 0;
    uint32_t prev_btn = 0xFFFFFFFFu;
    unsigned frames_drawn = 0;

    for (;;) {
        hle_progress++;
        SceUInt64 now = sceKernelGetProcessTimeWide();
        SceCtrlData pad;
        memset(&pad, 0, sizeof(pad));
        sceCtrlPeekBufferPositive(0, &pad, 1);
        uint32_t pressed = pad.buttons & ~prev_btn;
        prev_btn = pad.buttons;

        /* Allow START to skip after a 0.6s grace period */
        if ((now - t_start) > 600000ULL && (pressed & SCE_CTRL_START)) {
            LOG("FMV: skipped by user after %u frames\n", frames_drawn);
            break;
        }

        int active = sceAvPlayerIsActive(player);
        if (active) {
            seen_active = 1;
            if (sceAvPlayerGetVideoData(player, &vframe) && vframe.pData) {
                last_data = vframe.pData;
                last_w = vframe.details.video.width;
                last_h = vframe.details.video.height;
            }
        } else {
            if (seen_active || (now - t_start) > 3000000ULL) {
                LOG("FMV: finished (%u frames, seen_active=%d)\n", frames_drawn, seen_active);
                break;
            }
        }

        int fb_rc = gxv_frame_begin();
        if (fb_rc == 0) {
            gxv_clear(0xff000000u, 1, 0, 0.f);
            if (last_data && last_w >= 16 && last_h >= 16) {
                int dr = gxv_draw_ext_nv12(last_data, last_w, last_h, 1.0f, 1.0f);
                if (frames_drawn == 0) LOG("FMV: first video frame %ux%u draw_rc=%d\n", last_w, last_h, dr);
                frames_drawn++;
            }
            gxv_frame_end();
        } else {
            if (frames_drawn == 0) LOG("FMV: gxv_frame_begin failed rc=%d\n", fb_rc);
            sceKernelDelayThread(8000);
        }
    }

    /* Stop audio thread cleanly before closing SceAvPlayer */
    actx.run = 0;
    if (ath >= 0) {
        sceKernelWaitThreadEnd(ath, NULL, NULL);
        sceKernelDeleteThread(ath);
    }

    /* Push one black frame & wait for GPU to finish reading any NV12 texture before freeing */
    if (gxv_frame_begin() == 0) {
        gxv_clear(0xff000000u, 1, 0, 0.f);
        gxv_frame_end();
    }
    gxv_finish_gpu();

    sceAvPlayerStop(player);
    sceAvPlayerClose(player);

    svc_audio_out_flush();
    svc_audio_out_set_mute(0);

    if (was_in_frame) gxv_frame_begin();
    return 1;
}



#endif /* __vita__ */

static int s_fmv_active = 0;

static void toa_fmv_finish_state(R5900Ctx *c)
{
    if (!s_fmv_active) return;
    s_fmv_active = 0;
    uint32_t gp = (uint32_t)c->r[28].d[0];
    /* Exact MovieFinish (0x2ADF80..0x2AE024) state restoration */
    sw_(gp + (uint32_t)(int16_t)0x9200, 0xFFFFFFFFu);
    sb_(gp + (uint32_t)(int16_t)0xA748, 0u);
    sb_(gp + (uint32_t)(int16_t)0x91FC, 0u);
    uint32_t sys = gw(gp + (uint32_t)(int16_t)0xAB3C);
    if (sys >= 0x00100000u && sys < 0x02000000u) {
        sw_(sys + 0xC8u, 3u);
    }
    sw_(gp + (uint32_t)(int16_t)0xA744, 0u);
    sw_(0x005F64A8u, 0u);

    uint32_t app = gw(gp + (uint32_t)(int16_t)0xA318);
    if (app >= 0x00100000u && app < 0x02000000u) {
        uint16_t prev = gh(app + 0x3AEu);
        uint16_t cur  = gh(app + 0x3ACu);
        sh_(app + 0x3AEu, cur);
        sh_(app + 0x3ACu, (uint16_t)(prev & 0x0FFFu));
    }
}

/* Extract uppercase stem from e.g. "mov/AS_001.sfd" or "mov/fe_000.sfd" -> "AS_001" / "FE_000" */
static void extract_movie_stem(const char *src, char *out, size_t out_sz)
{
    const char *base = src;
    for (const char *p = src; *p; p++) {
        if (*p == '/' || *p == '\\') base = p + 1;
    }
    size_t i = 0;
    while (base[i] && base[i] != '.' && i + 1 < out_sz) {
        out[i] = (char)toupper((unsigned char)base[i]);
        i++;
    }
    out[i] = '\0';
}

/* Wrapped fn_002ae030: MovieStart */
void __wrap_fn_002ae030(R5900Ctx *c)
{
    uint32_t gp = (uint32_t)c->r[28].d[0];
    uint32_t app = gw(gp + (uint32_t)(int16_t)0xA318);
    char guest_path[64];
    guest_path[0] = '\0';
    if (app >= 0x00100000u && app < 0x02000000u) {
        const char *p = (const char *)gptr(app + 0x358u, 64);
        if (p) {
            memcpy(guest_path, p, 63);
            guest_path[63] = '\0';
        }
    }
    char stem[32];
    extract_movie_stem(guest_path, stem, sizeof(stem));
    LOG("FMV: MovieStart guest='%s' stem='%s'\n", guest_path, stem);

#ifdef __vita__
    static char s_last_stem[32] = "";
    static uint64_t s_last_end_us = 0;
    if (stem[0]) {
        uint64_t now_us = sceKernelGetProcessTimeWide();
        if (s_last_end_us && strcmp(s_last_stem, stem) == 0 && (now_us - s_last_end_us) < 10000000ULL) {
            LOG("FMV: skipping duplicate MovieStart for '%s' (dt=%ums)\n",
                stem, (unsigned)((now_us - s_last_end_us) / 1000ULL));
        } else {
            int played = 0;
            char mp4_path[160];
            /* Priority 1a: localized MP4 (e.g. ux0:data/toa/movies/es/AS_001.mp4) */
            const char *lc = toa_lang_code();
            if (lc && lc[0] && strcmp(lc, "en") != 0) {
                snprintf(mp4_path, sizeof(mp4_path), FMV_DIR "%s/%s.mp4", lc, stem);
                played = toa_fmv_play_mp4(mp4_path);
            }
            /* Priority 1b: standard hardware-decoded MP4 (ux0:data/toa/movies/AS_001.mp4) */
            if (!played) {
                snprintf(mp4_path, sizeof(mp4_path), FMV_DIR "%s.mp4", stem);
                played = toa_fmv_play_mp4(mp4_path);
            }
            if (!played) {
                LOG("FMV: missing %s (skipping FMV)\n", mp4_path);
            }
            snprintf(s_last_stem, sizeof(s_last_stem), "%s", stem);
            s_last_end_us = sceKernelGetProcessTimeWide();
        }
    }
#endif

    uint32_t sys = gw(gp + (uint32_t)(int16_t)0xAB3C);
    if (sys >= 0x00100000u && sys < 0x02000000u) {
        sb_(sys + 0x68u, 0xFFu);
        sw_(sys + 0xC8u, 2u);
    }
    sw_(gp + (uint32_t)(int16_t)0xA744, 0u);
    s_fmv_active = 1;
    c->r[2].d[0] = 1;
}

/* Wrapped fn_002addc0: MovieUpdate — finishes movie mode on first tick after playback */
void __wrap_fn_002addc0(R5900Ctx *c)
{
    if (s_fmv_active) {
        toa_fmv_finish_state(c);
    }
    c->r[2].d[0] = 1;
}

/* Wrapped fn_002adf50: MovieRender — no-op while playback is handled synchronously */
void __wrap_fn_002adf50(R5900Ctx *c)
{
    (void)c;
}

/* Wrapped fn_002adf80: MovieFinish — safe state restore */
void __wrap_fn_002adf80(R5900Ctx *c)
{
    toa_fmv_finish_state(c);
    c->r[2].d[0] = 1;
}
