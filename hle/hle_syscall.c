/* hle_syscall.c - EE kernel system calls, HLE.
 * Numbers per ps2sdk ee/kernel/include/syscallnr.h; negative numbers are the interrupt-context ("i") variants.
 * Semantics follow the EE kernel as reimplemented by Play! (Source/ee/PS2OS.cpp) where the details matter
 * (SetupThread stack placement, thread start registers, handler chaining). */
#include <stdlib.h>
#include <string.h>
#include "hle.h"
#include "hle_prof.h"                          /* build 22: PZ_SCOPE zones */

static uint32_t main_stack_base, main_stack_size, heap_end;
static uint32_t gs_imr = 0x7F00;
static uint32_t sif_reg[32];
static uint32_t custom_syscall[256];
static uint32_t vsync_flag1, vsync_flag2;

static const char *names[256] = {
    [2] = "SetGsCrt", [7] = "_ExecPS2", [13] = "SetVTLBRefillHandler", [14] = "SetVCommonHandler",
    [16] = "AddIntcHandler", [17] = "RemoveIntcHandler", [18] = "AddDmacHandler", [19] = "RemoveDmacHandler",
    [20] = "_EnableIntc", [21] = "_DisableIntc", [22] = "_EnableDmac", [23] = "_DisableDmac",
    [24] = "_SetAlarm", [25] = "_ReleaseAlarm", [26] = "_iEnableIntc", [27] = "_iDisableIntc",
    [28] = "_iEnableDmac", [29] = "_iDisableDmac", [32] = "CreateThread", [33] = "DeleteThread",
    [34] = "StartThread", [35] = "ExitThread", [36] = "ExitDeleteThread", [37] = "TerminateThread",
    [38] = "iTerminateThread", [41] = "ChangeThreadPriority", [42] = "iChangeThreadPriority",
    [43] = "RotateThreadReadyQueue", [44] = "_iRotateThreadReadyQueue", [45] = "ReleaseWaitThread",
    [46] = "iReleaseWaitThread", [47] = "GetThreadId", [48] = "ReferThreadStatus", [49] = "iReferThreadStatus",
    [50] = "SleepThread", [51] = "WakeupThread", [52] = "_iWakeupThread", [53] = "CancelWakeupThread",
    [54] = "iCancelWakeupThread", [55] = "SuspendThread", [56] = "_iSuspendThread", [57] = "ResumeThread",
    [58] = "iResumeThread", [60] = "SetupThread", [61] = "SetupHeap", [62] = "EndOfHeap", [64] = "CreateSema",
    [65] = "DeleteSema", [66] = "SignalSema", [67] = "iSignalSema", [68] = "WaitSema", [69] = "PollSema",
    [70] = "iPollSema", [71] = "ReferSemaStatus", [72] = "iReferSemaStatus", [73] = "iDeleteSema",
    [74] = "SetOsdConfigParam", [75] = "GetOsdConfigParam", [86] = "_SetTLBEntry", [90] = "Copy",
    [91] = "GetEntryAddress", [100] = "FlushCache", [104] = "iFlushCache", [107] = "sceSifStopDma",
    [111] = "GetOsdConfigParam2", [112] = "GsGetIMR", [113] = "GsPutIMR", [115] = "SetVSyncFlag",
    [116] = "SetSyscall", [117] = "_print", [118] = "sceSifDmaStat", [119] = "sceSifSetDma",
    [120] = "sceSifSetDChain", [121] = "sceSifSetReg", [122] = "sceSifGetReg", [124] = "Deci2Call",
    [127] = "GetMemorySize", [128] = "_GetGsDxDyOffset", [130] = "_InitTLB", [131] = "FindAddress",
};

const char *hle_syscall_name(int n)
{
    int a = n < 0 ? -n : n;
    return a < 256 && names[a] ? names[a] : "?";
}

static int thread_status_bits(HleThread *t)
{
    int s = 0;
    switch (t->status) {
    case TS_RUN: s = t == hle_cur ? 1 : 2; break;
    case TS_READY: s = 2; break;
    case TS_WAIT: s = 4; break;
    case TS_DORMANT: s = 16; break;
    default: s = 0;
    }
    if (t->suspended) s |= 8;
    return s;
}

static int vsync_hook_installed;
void hle_vsync_flag_update(void)
{
    if (vsync_flag1) sw_(vsync_flag1, 1);
    if (vsync_flag2) { sw_(vsync_flag2, hle_gs_csr); sw_(vsync_flag2 + 4, 0); }
}

static uint32_t s_sysc_hist[256];
static uint32_t s_sysc_prev[256];

void hle_sysc_top3_str(char *buf, size_t sz, uint32_t frames)
{
    uint32_t top_d[5] = {0, 0, 0, 0, 0};
    int top_i[5] = {-1, -1, -1, -1, -1};
    for (int i = 0; i < 256; i++) {
        uint32_t c = s_sysc_hist[i];
        uint32_t d = c - s_sysc_prev[i];
        s_sysc_prev[i] = c;
        for (int k = 0; k < 5; k++) {
            if (d > top_d[k]) {
                for (int j = 4; j > k; j--) { top_d[j] = top_d[j - 1]; top_i[j] = top_i[j - 1]; }
                top_d[k] = d; top_i[k] = i;
                break;
            }
        }
    }
    size_t o = 0;
    if (sz) buf[0] = '\0';
    for (int k = 0; k < 5; k++) {
        if (top_i[k] < 0 || !top_d[k]) break;
        const char *nm = hle_syscall_name(top_i[k]);
        uint32_t pf = frames ? (top_d[k] / frames) : top_d[k];
        if (o && o < sz) o += (size_t)snprintf(buf + o, sz - o, " ");
        if (nm[0] == '?') o += (size_t)snprintf(buf + o, sz - o, "#%d:%u", top_i[k], pf);
        else o += (size_t)snprintf(buf + o, sz - o, "%s:%u", nm, pf);
    }
}

static void sys_entry_impl(R5900Ctx *c)
{
    int32_t n = (int32_t)c->r[3].d[0];
    hle_stat_syscalls++;
    s_sysc_hist[(uint32_t)(n < 0 ? -n : n) & 255u]++;
    /* Pass 4D: Fast-path GetThreadId (47/-47) & ReferThreadStatus (48/-49) — read-only
     * queries that account for >50% of all syscalls inside critical-section wrappers. */
    if (n == 47 || n == -47) {
        if (!hle_in_intr) hle_vtime += 32;
        RET(hle_cur ? hle_cur->id : 1);
        return;
    }
#ifndef TOA_WAVE35_SYSC_FAST
#define TOA_WAVE35_SYSC_FAST 1 /* Wave 35: Direct-RAM ReferThreadStatus + self-thread fast-path */
#endif
    if (n == 48 || n == -49) {
        if (!hle_in_intr) hle_vtime += 64;
        uint32_t a0 = ARG(0), a1 = ARG(1);
#if TOA_WAVE35_SYSC_FAST
        HleThread *t = (a0 == 0 || (hle_cur && (int)a0 == hle_cur->id)) ? hle_cur : hle_thread((int)a0);
#else
        HleThread *t = a0 == 0 ? hle_cur : hle_thread((int)a0);
#endif
        if (!t) { RET(-1); return; }
        int32_t r = thread_status_bits(t);
        if (a1) {
#if TOA_WAVE35_SYSC_FAST
            uint32_t pa = a1 & 0x1FFFFFFFu;
            if ((pa & 3u) == 0u && pa <= hle_ram_end - 48u) {
                uint32_t *out = (uint32_t *)(hle_ram + pa);
                out[0]  = (uint32_t)r;
                out[1]  = t->entry;
                out[2]  = t->stack;
                out[3]  = t->stack_size;
                out[4]  = t->gp;
                out[5]  = (uint32_t)t->init_prio;
                out[6]  = (uint32_t)t->prio;
                out[7]  = t->attr;
                out[8]  = t->option;
                out[9]  = t->status == TS_WAIT ? (t->wait_kind == WK_SEMA ? 2u : 1u) : 0u;
                out[10] = t->status == TS_WAIT ? (uint32_t)t->wait_id : 0u;
                out[11] = (uint32_t)t->wakeup_count;
            } else
#endif
            {
                uint32_t p = a1;
                sw_(p + 0, (uint32_t)r);
                sw_(p + 4, t->entry);
                sw_(p + 8, t->stack);
                sw_(p + 12, t->stack_size);
                sw_(p + 16, t->gp);
                sw_(p + 20, (uint32_t)t->init_prio);
                sw_(p + 24, (uint32_t)t->prio);
                sw_(p + 28, t->attr);
                sw_(p + 32, t->option);
                sw_(p + 36, t->status == TS_WAIT ? (t->wait_kind == WK_SEMA ? 2 : 1) : 0);
                sw_(p + 40, t->status == TS_WAIT ? (uint32_t)t->wait_id : 0);
                sw_(p + 44, (uint32_t)t->wakeup_count);
            }
        }
        RET(r);
        return;
    }
#ifndef TOA_WAVE15_SYSC_PRIO_FAST
#define TOA_WAVE15_SYSC_PRIO_FAST 1
#endif
#if TOA_WAVE15_SYSC_PRIO_FAST
    /* Wave 15: Fast-path ChangeThreadPriority (41/-42), called ~100x/frame in battle */
    if (n == 41 || n == -42) {
        if (!hle_in_intr) hle_vtime += 48;
        uint32_t a0 = ARG(0), a1 = ARG(1);
        if (hle_cur && (a0 == 0 || (int)a0 == hle_cur->id)) {
            int old = hle_cur->prio;
            int np = (int)a1 & 127;
            hle_cur->prio = np;
            RET(old);
            if (n > 0 && np > old) hle_reschedule();
            return;
        }
        int r = hle_change_priority((int)a0, (int)a1);
        RET(r);
        if (n > 0) hle_reschedule();
        return;
    }
#endif
#ifndef TOA_WAVE24_SYSC_FAST
#define TOA_WAVE24_SYSC_FAST 1 /* Wave 24: Fast-path trivial zero-side-effect syscalls before PZ_SCOPE + hle_safe_point */
#endif
#if TOA_WAVE24_SYSC_FAST
    if (n == 100 || n == -104) { /* FlushCache */ if (!hle_in_intr) hle_vtime += 32; RET(0); return; }
    if (n == 118 || n == -118) { /* sceSifDmaStat */ if (!hle_in_intr) hle_vtime += 32; RET(-1); return; }
    if (n == 112 || n == -112) { /* GsGetIMR */ if (!hle_in_intr) hle_vtime += 32; RET((int32_t)gs_imr); return; }
    if (n == 113 || n == -113) { /* GsPutIMR */ if (!hle_in_intr) hle_vtime += 32; int32_t old = (int32_t)gs_imr; gs_imr = ARG(0); RET(old); return; }
    if (n == 21 || n == -27) { /* _DisableIntc */ if (!hle_in_intr) hle_vtime += 32; uint32_t b = 1u << (ARG(0) & 31); int32_t r = !!(hle_intc_mask & b); hle_intc_mask &= ~b; RET(r); return; }
    if (n == 23 || n == -29) { /* _DisableDmac */ if (!hle_in_intr) hle_vtime += 32; uint32_t b = 1u << (16 + (ARG(0) & 15)); int32_t r = !!(hle_dmac_stat & b); hle_dmac_stat &= ~b; RET(r); return; }
    if (n == 69 || n == -70) { /* PollSema */ if (!hle_in_intr) hle_vtime += 48; RET(hle_sema_poll((int)ARG(0))); return; }
#endif
#ifndef TOA_WAVE25_SYSC_SUSP_SEMA
#define TOA_WAVE25_SYSC_SUSP_SEMA 1 /* Wave 25: Fast-path SuspendThread, ResumeThread, uncontended SignalSema/WaitSema (~190 calls/f) */
#endif
#if TOA_WAVE25_SYSC_SUSP_SEMA
    if (n == 55 || n == -56) { /* SuspendThread / iSuspendThread */
        if (!hle_in_intr) hle_vtime += 48;
        uint32_t a0 = ARG(0);
        HleThread *t = hle_thread((int)a0);
        if (!t || t == hle_cur) { RET(-1); return; }
        t->suspended++;
        RET((int32_t)a0);
        return;
    }
    if (n == 57 || n == -58) { /* ResumeThread / iResumeThread */
        if (!hle_in_intr) hle_vtime += 48;
        uint32_t a0 = ARG(0);
        HleThread *t = hle_thread((int)a0);
        if (!t || !t->suspended) { RET(-1); return; }
        t->suspended--;
        RET((int32_t)a0);
        if (n > 0 && t->suspended == 0 && t->status == TS_READY && (!hle_cur || t->prio < hle_cur->prio)) hle_reschedule();
        return;
    }
    if (n == 66 || n == -67) { /* Uncontended SignalSema / iSignalSema */
        uint32_t sid = ARG(0);
        if (sid > 0 && sid < HLE_MAX_SEMAS && hle_semas[sid].used && !hle_semas[sid].waiters && hle_semas[sid].count < hle_semas[sid].max_count) {
            if (!hle_in_intr) hle_vtime += 48;
            hle_semas[sid].count++;
            RET((int32_t)sid);
            return;
        }
    }
    if (n == 68) { /* Uncontended WaitSema */
        uint32_t sid = ARG(0);
        if (sid > 0 && sid < HLE_MAX_SEMAS && hle_semas[sid].used && hle_semas[sid].count > 0) {
            if (!hle_in_intr) hle_vtime += 48;
            hle_semas[sid].count--;
            RET((int32_t)sid);
            return;
        }
    }
#endif
    PZ_SCOPE(syscall);
    uint32_t a0 = ARG(0), a1 = ARG(1), a2 = ARG(2), a3 = ARG(3);
    if (!hle_in_intr) hle_safe_point(c, 500);
    if (hle_verbose >= 1 && n != 100 && n != -104)
        LOG("[%d] syscall %d %s(%08x, %08x, %08x, %08x)\n", hle_cur ? hle_cur->id : 0, n, hle_syscall_name(n), a0,
            a1, a2, a3);
    int32_t r = 0;
    switch (n) {
    case 2: {                                                /* SetGsCrt(interlace, mode, field) */
        LOG("SetGsCrt(interlace %u, mode %u, field %u) ra=%08x\n", a0, a1, a2, (uint32_t)c->r[31].d[0]);
        break; }
    case 299999:
        break;
    case 7:
        hle_die(c, "_ExecPS2(%08x) - the game tried to reboot/execute another program", a0);
    case 13: case 14:
        r = 0;
        break;
    case 16:                                                 /* AddIntcHandler(cause, handler, next, arg) */
        r = hle_add_intc_handler((int)a0, a1, (int)a2, a3, (uint32_t)c->r[28].d[0]);
        LOG("AddIntcHandler(cause %u, %08x, next %d, arg %08x) = %d\n", a0, a1, (int)a2, a3, r);
        break;
    case 17:
        r = hle_remove_intc_handler((int)a0, (int)a1);
        break;
    case 18:
        r = hle_add_dmac_handler((int)a0, a1, (int)a2, a3, (uint32_t)c->r[28].d[0]);
        LOG("AddDmacHandler(ch %u, %08x, next %d, arg %08x) = %d\n", a0, a1, (int)a2, a3, r);
        break;
    case 19:
        r = hle_remove_dmac_handler((int)a0, (int)a1);
        break;
    case 20: case -26: {                                     /* _EnableIntc / _iEnableIntc */
        uint32_t b = 1u << (a0 & 31);
        r = !(hle_intc_mask & b);
        hle_intc_mask |= b;
        break;
    }
    case 21: case -27: {
        uint32_t b = 1u << (a0 & 31);
        r = !!(hle_intc_mask & b);
        hle_intc_mask &= ~b;
        break;
    }
    case 22: case -28: {                                     /* _EnableDmac: D_STAT.CIM bit */
        uint32_t b = 1u << (16 + (a0 & 15));
        r = !(hle_dmac_stat & b);
        hle_dmac_stat |= b;
        break;
    }
    case 23: case -29: {
        uint32_t b = 1u << (16 + (a0 & 15));
        r = !!(hle_dmac_stat & b);
        hle_dmac_stat &= ~b;
        break;
    }
    case 32: {                                               /* CreateThread(ee_thread_t *) */
        uint32_t p = a0;
        r = hle_create_thread(gw(p + 4), gw(p + 8), gw(p + 12), gw(p + 16), (int)gw(p + 20), gw(p + 28),
                              gw(p + 32));
        LOG("CreateThread(entry %08x, stack %08x+%x, gp %08x, prio %d) = %d\n", gw(p + 4), gw(p + 8), gw(p + 12),
            gw(p + 16), (int)gw(p + 20), r);
        break;
    }
    case 33: {
        HleThread *t = hle_thread((int)a0);
        if (!t || t == hle_cur || t->status != TS_DORMANT) { r = -1; break; }
        t->status = TS_FREE;
        r = (int)a0;
        break;
    }
    case 34:                                                 /* StartThread(tid, arg) */
        r = hle_start_thread((int)a0, a1);
        LOG("StartThread(%d, arg %08x) = %d\n", (int)a0, a1, r);
        hle_reschedule();
        break;
    case 35:
        hle_exit_thread();
    case 36:
        hle_cur->status = TS_FREE;
        hle_exit_thread();
    case 37: case -38: {                                     /* TerminateThread(tid) */
        HleThread *t = hle_thread((int)a0);
        if (!t || t == hle_cur) { r = -1; break; }
        LOG("TerminateThread(%d) - only allowed on waiting/ready threads\n", (int)a0);
        r = -1;
        break;
    }
    case 41: case -42:                                       /* ChangeThreadPriority(tid, prio) */
        r = hle_change_priority((int)a0, (int)a1);
        if (n > 0 && !(r >= 0 && (a0 == 0 || (hle_cur && (int)a0 == hle_cur->id)) && ((int)a1 & 127) <= r))
            hle_reschedule();
        break;
    case 43: case -44:
        r = hle_rotate_ready_queue((int)a0);
        break;
    case 45: case -46: {                                     /* ReleaseWaitThread */
        HleThread *t = hle_thread((int)a0);
        if (!t || t->status != TS_WAIT) { r = -1; break; }
        if (t->wait_kind == WK_SEMA) {                       /* unlink from the semaphore queue */
            HleSema *s = &hle_semas[t->wait_id];
            HleThread **pp = &s->waiters;
            while (*pp && *pp != t) pp = &(*pp)->next;
            if (*pp) { *pp = t->next; s->nwait--; }
            t->sema_result = -1;
        }
        hle_make_ready(t);
        r = (int)a0;
        if (n > 0) hle_reschedule();
        break;
    }
    case 47: case -47:
        r = hle_cur ? hle_cur->id : 1;
        break;
    case 48: case -49: {                                     /* ReferThreadStatus(tid, ee_thread_status_t *) */
        HleThread *t = a0 == 0 ? hle_cur : hle_thread((int)a0);
        if (!t) { r = -1; break; }
        r = thread_status_bits(t);
        if (a1) {
            uint32_t p = a1;
            sw_(p + 0, (uint32_t)r);
            sw_(p + 4, t->entry);
            sw_(p + 8, t->stack);
            sw_(p + 12, t->stack_size);
            sw_(p + 16, t->gp);
            sw_(p + 20, (uint32_t)t->init_prio);
            sw_(p + 24, (uint32_t)t->prio);
            sw_(p + 28, t->attr);
            sw_(p + 32, t->option);
            sw_(p + 36, t->status == TS_WAIT ? (t->wait_kind == WK_SEMA ? 2 : 1) : 0);
            sw_(p + 40, t->status == TS_WAIT ? (uint32_t)t->wait_id : 0);
            sw_(p + 44, (uint32_t)t->wakeup_count);
        }
        break;
    }
    case 50:                                                 /* SleepThread */
        if (hle_cur->wakeup_count > 0) { hle_cur->wakeup_count--; r = hle_cur->id; break; }
        hle_block(WK_SLEEP, 0);
        r = hle_cur->id;
        break;
    case 51: case -52: {                                     /* WakeupThread / iWakeupThread */
        HleThread *t = hle_thread((int)a0);
        if (!t) { r = -1; break; }
        if (t->status == TS_WAIT && t->wait_kind == WK_SLEEP) hle_make_ready(t);
        else t->wakeup_count++;
        r = (int)a0;
        if (n > 0) hle_reschedule();
        break;
    }
    case 53: case -54: {
        HleThread *t = a0 ? hle_thread((int)a0) : hle_cur;
        if (!t) { r = -1; break; }
        r = t->wakeup_count;
        t->wakeup_count = 0;
        break;
    }
    case 55: case -56: {                                     /* SuspendThread */
        HleThread *t = hle_thread((int)a0);
        if (!t || t == hle_cur) { r = -1; break; }
        t->suspended++;
        r = (int)a0;
        break;
    }
    case 57: case -58: {
        HleThread *t = hle_thread((int)a0);
        if (!t || !t->suspended) { r = -1; break; }
        t->suspended--;
        r = (int)a0;
        if (n > 0) hle_reschedule();
        break;
    }
    case 60: {                                               /* SetupThread(gp, stack, size, args, root) */
        static int s_setup_thread_cnt = 0;
        if (++s_setup_thread_cnt > 1) {
            hle_die(c, "TRAP: 2nd SetupThread! ra=%08x sp=%08x", (uint32_t)c->r[31].d[0], (uint32_t)c->r[29].d[0]);
        }
        uint32_t top = a1 == 0xFFFFFFFFu ? hle_ram_end - 0x1000 : a1 + a2;   /* top of the RAM present */
        main_stack_size = a2;
        main_stack_base = top - a2;
        HleThread *t = hle_cur;
        t->stack = main_stack_base;
        t->stack_size = main_stack_size;
        t->gp = a0;
        if (a3) {                                            /* argc / argv for main() */
            const char *arg0 = HLE_PACK_BOOT_ARG0;
            sw_(a3, 1);
            sw_(a3 + 4, a3 + 12);
            sw_(a3 + 8, 0);
            gcopy_out(a3 + 12, arg0, (uint32_t)strlen(arg0) + 1);
        }
        r = (int32_t)(top - 0x2A0);
        LOG("SetupThread(gp %08x, stack %08x, size %x, args %08x, root %08x) -> sp %08x\n", a0, a1, a2, a3,
            ARG(4), (uint32_t)r);
        hle_milestone("crt0: SetupThread");
        break;
    }
    case 61:                                                 /* SetupHeap(start, size) */
        heap_end = a1 == 0xFFFFFFFFu ? main_stack_base : a0 + a1;
        r = (int32_t)heap_end;
        LOG("SetupHeap(%08x, %08x) -> heap end %08x\n", a0, a1, heap_end);
        break;
    case 62:
        r = (int32_t)heap_end;
        break;
    case 64: {                                               /* CreateSema(ee_sema_t *) */
        uint32_t p = a0;
        r = hle_sema_create((int)gw(p + 8), (int)gw(p + 4), (int)gw(p + 16), gw(p + 20));
        VLOG("CreateSema(init %d, max %d) = %d\n", (int)gw(p + 8), (int)gw(p + 4), r);
        break;
    }
    case 65: case -73:
        r = hle_sema_delete((int)a0);
        if (n > 0) hle_reschedule();
        break;
    case 66:
        r = hle_sema_signal((int)a0);
        hle_reschedule();
        break;
    case -67:
        r = hle_sema_signal((int)a0);
        break;
    case 68:
        r = hle_sema_wait((int)a0);
        break;
    case 69: case -70:
        r = hle_sema_poll((int)a0);
        break;
    case 71: case -72: {                                     /* ReferSemaStatus(sid, ee_sema_t *) */
        if (a0 == 0 || a0 >= HLE_MAX_SEMAS || !hle_semas[a0].used) { r = -1; break; }
        HleSema *s = &hle_semas[a0];
        sw_(a1 + 0, (uint32_t)s->count);
        sw_(a1 + 4, (uint32_t)s->max_count);
        sw_(a1 + 8, (uint32_t)s->init_count);
        sw_(a1 + 12, (uint32_t)s->nwait);
        sw_(a1 + 16, (uint32_t)s->attr);
        sw_(a1 + 20, s->option);
        r = (int)a0;
        break;
    }
    case 74:
        r = 0;
        break;
    case 75:                                                 /* GetOsdConfigParam: English, 4:3, RGB, version 1 */
        sw_(a0, (1u << 16) | (1u << 13));
        r = 0;
        break;
    case 86: case 130:
        r = 0;
        break;
    case 90:                                                 /* Copy(dst, src, n) (kernel memcpy) */
        if (a0 < hle_ram_end && a1 < hle_ram_end && a2 <= hle_ram_end - a0 && a2 <= hle_ram_end - a1)
            memmove(hle_ram + a0, hle_ram + a1, a2);
        else LOG("Copy(%08x, %08x, %x) outside RAM ignored\n", a0, a1, a2);
        r = 0;
        break;
    case 91: case 131:
        r = 0;
        break;
    case 100: case -104:
        r = 0;
        break;
    case 107:
        r = 0;
        break;
    case 111:
        if (a0 && a1 < 0x100) memset(gptr(a0, a1), 0, a1);
        r = 0;
        break;
    case 112: case -112:
        r = (int32_t)gs_imr;
        break;
    case 113: case -113:
        r = (int32_t)gs_imr;
        gs_imr = a0;
        break;
    case 115:
        vsync_flag1 = a0;
        vsync_flag2 = a1;
        vsync_hook_installed = 1;
        r = 0;
        break;
    case 116:
        LOG("SetSyscall(%u, %08x)\n", a0, a1);
        custom_syscall[a0 & 255] = a1;
        r = 0;
        break;
    case 117:
        LOG("kernel print: %s", gstr(a0));
        break;
    case 118: case -118:
        r = -1;                                              /* sceSifDmaStat: transfer already complete */
        break;
    case 119: case -119: {                                   /* sceSifSetDma(SifDmaTransfer_t *, n) */
        extern int hle_dtx_on_sifdma(R5900Ctx *c, uint32_t src, uint32_t dst, uint32_t sz);
        static int dma_id;
        static uint32_t dma_log_cnt = 0;
        for (uint32_t i = 0; i < a1; i++) {
            uint32_t src = gw(a0 + 16 * i), dst = gw(a0 + 16 * i + 4);
            uint32_t sz = gw(a0 + 16 * i + 8), attr = gw(a0 + 16 * i + 12);
            if (!hle_dtx_on_sifdma(c, src, dst, sz)) {
                if (dma_log_cnt < 60u || (dma_log_cnt % 500u) == 0u) {
                    LOG("SIFDMA #%u src=%08x dst=%08x sz=%x attr=%x w=[%08x %08x %08x %08x %08x %08x]\n",
                        dma_log_cnt, src, dst, sz, attr,
                        gw(src), gw(src+4), gw(src+8), gw(src+12), gw(src+16), gw(src+20));
                }
                dma_log_cnt++;
            }
        }
        r = ++dma_id;
        break;
    }
    case 120: case -120:
        r = 0;
        break;
    case 121:
        sif_reg[a0 & 31] = a1;
        r = 0;
        break;
    case 122:
        r = (int32_t)sif_reg[a0 & 31];
        if ((a0 & 31) == 4) r |= 0x70000;                    /* SMFLG: IOP-side SIF/RPC initialised */
        break;
    case 124:
        r = -1;
        break;
    case 127:
        r = (int32_t)hle_ram_end;
        break;
    case 128:
        r = 0;
        break;
    default: {
        uint32_t idx = (uint32_t)(n < 0 ? -n : n) & 255;
        if (custom_syscall[idx]) {
            /* the EE kernel saves the caller's registers around a SetSyscall handler and returns its v0/v1. The
               context copies matter: an exact (non-ABI) caller keeps its registers there, and an ABI-mode handler
               of back-end v5 does not restore the context copies of s0-s7/fp/ra */
            LOG("custom syscall %d -> guest handler %08x\n", n, custom_syscall[idx]);
            R5900Reg128 gpr[32];
            memcpy(gpr, c->r, sizeof gpr);
            rc_dispatch(c, custom_syscall[idx]);
            gpr[2] = c->r[2];
            gpr[3] = c->r[3];
            memcpy(c->r, gpr, sizeof gpr);
            return;
        }
        hle_die(c, "unimplemented syscall %d (%s) a0=%08x a1=%08x", n, hle_syscall_name(n), a0, a1);
    }
    }
    c->r[2].d[0] = (uint64_t)(int64_t)r;
}

static void sys_entry(R5900Ctx *c)
{
    uint32_t _wk = hle_where;
    hle_where = 0xF0000025u;
    sys_entry_impl(c);
    hle_where = _wk;
}

void hle_syscalls_install(void)
{
    for (int i = 0; i < RT_NSYSCALLS; i++) rt_syscall_table[i] = sys_entry;
}

/* Wave 36: Native CRI critical-section / thread helpers (called from toa_stubs.c wraps) */
int32_t hle_w36_resume_if_suspended(uint32_t tid)
{
    if (tid == 0u) return 0;
    if (!hle_in_intr) hle_vtime += 64; /* ReferThreadStatus */
    HleThread *t = hle_thread((int)tid);
    if (!t) return 0;
    int st = thread_status_bits(t);
    if (st != 8 && st != 12) return 0;
    if (!hle_in_intr) hle_vtime += 48; /* ResumeThread */
    if (!t->suspended) return -1;
    t->suspended--;
    if (t->suspended == 0 && t->status == TS_READY && (!hle_cur || t->prio < hle_cur->prio))
        hle_reschedule();
    return (int32_t)tid;
}

int32_t hle_w36_suspend_if_not_suspended(uint32_t tid)
{
    if (tid == 0u) return 0;
    if (!hle_in_intr) hle_vtime += 64; /* ReferThreadStatus */
    HleThread *t = hle_thread((int)tid);
    if (!t) return -1;
    int st = thread_status_bits(t);
    if (st == 8 || st == 12) return 0;
    if (!hle_in_intr) hle_vtime += 48; /* SuspendThread */
    if (t == hle_cur) return -1;
    t->suspended++;
    return (int32_t)tid;
}

void hle_w36_cri_enter(void)
{
    uint32_t cnt = gw(0x0050d7c0u);
    if (cnt == 0u) {
        int tid = hle_cur ? hle_cur->id : 1;
        if (!hle_in_intr) hle_vtime += 80; /* GetThreadId (32) + ChangeThreadPriority (48) */
        uint32_t new_prio = gw(0x0050d790u);
        int old_prio;
        if (hle_cur) {
            old_prio = hle_cur->prio;
            int np = (int)new_prio & 127;
            hle_cur->prio = np;
            if (np > old_prio) hle_reschedule();
        } else {
            old_prio = hle_change_priority(tid, (int)new_prio);
            hle_reschedule();
        }
        sw_(0x005150b0u, (uint32_t)old_prio);
        sw_(0x005150b4u, (uint32_t)tid);
        (void)hle_w36_resume_if_suspended(gw(0x0050d818u));
        cnt = gw(0x0050d7c0u);
    }
    sw_(0x0050d7c0u, cnt + 1u);
}

void hle_w36_cri_leave(void)
{
    int32_t cnt = (int32_t)gw(0x0050d7c0u) - 1;
    sw_(0x0050d7c0u, (uint32_t)cnt);
    if (cnt == 0) {
        (void)hle_w36_suspend_if_not_suspended(gw(0x0050d818u));
        int tid = hle_cur ? hle_cur->id : 1;
        if (!hle_in_intr) hle_vtime += 80; /* GetThreadId (32) + ChangeThreadPriority (48) */
        uint32_t saved_prio = gw(0x005150b0u);
        if (hle_cur) {
            int cur_p = hle_cur->prio;
            int np = (int)saved_prio & 127;
            hle_cur->prio = np;
            if (np > cur_p) hle_reschedule();
        } else {
            (void)hle_change_priority(tid, (int)saved_prio);
            hle_reschedule();
        }
    }
    if ((int32_t)gw(0x0050d7c0u) < 0) {
        sw_(0x0050d7c0u, 0u);
    }
}

