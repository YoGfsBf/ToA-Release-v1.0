/* toa_lang.c — Multi-language state, persistence (ux0:data/toa/lang.cfg),
 * and automatic PS Vita system language detection.
 */
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include "toa_lang.h"
#include "hle.h"

#ifdef __vita__
#include <psp2/apputil.h>
#include <psp2/system_param.h>
#endif

#define TOA_LANG_CFG_PATH "ux0:data/toa/lang.cfg"

static const char *s_lang_codes[TOA_LANG_COUNT] = {
    "en", "es", "fr", "de", "it", "pt"
};
static const char *s_lang_tags[TOA_LANG_COUNT] = {
    "EN", "ES", "FR", "DE", "IT", "PT"
};
static const char *s_lang_names[TOA_LANG_COUNT] = {
    "English", "Español", "Français", "Deutsch",
    "Italiano", "Português"
};

static int s_lang = TOA_LANG_EN;
static int s_lang_inited = 0;
static int s_es_elf_loaded = 0;
static int s_it_elf_loaded = 0;

static int parse_lang_code(const char *buf)
{
    char c0 = (char)tolower((unsigned char)buf[0]);
    char c1 = (char)tolower((unsigned char)buf[1]);
    for (int i = 0; i < TOA_LANG_COUNT; i++) {
        if (s_lang_codes[i][0] == c0 && s_lang_codes[i][1] == c1) return i;
    }
    return -1;
}

static int detect_vita_sys_lang(void)
{
#ifdef __vita__
    static int s_apputil_ready = 0;
    if (!s_apputil_ready) {
        SceAppUtilInitParam ip;
        SceAppUtilBootParam bp;
        memset(&ip, 0, sizeof(ip));
        memset(&bp, 0, sizeof(bp));
        sceAppUtilInit(&ip, &bp);
        s_apputil_ready = 1;
    }
    int sys_lang = SCE_SYSTEM_PARAM_LANG_ENGLISH_US;
    if (sceAppUtilSystemParamGetInt(SCE_SYSTEM_PARAM_ID_LANG, &sys_lang) >= 0) {
        switch (sys_lang) {
            case SCE_SYSTEM_PARAM_LANG_SPANISH:       return TOA_LANG_ES;
            case SCE_SYSTEM_PARAM_LANG_FRENCH:        return TOA_LANG_FR;
            case SCE_SYSTEM_PARAM_LANG_GERMAN:        return TOA_LANG_DE;
            case SCE_SYSTEM_PARAM_LANG_ITALIAN:       return TOA_LANG_IT;
            case SCE_SYSTEM_PARAM_LANG_PORTUGUESE_PT:
            case SCE_SYSTEM_PARAM_LANG_PORTUGUESE_BR: return TOA_LANG_PT;
            default:                                  return TOA_LANG_EN;
        }
    }
#endif
    return TOA_LANG_EN;
}

void toa_lang_init(void)
{
    if (s_lang_inited) return;
    s_lang_inited = 1;
#if !TOA_MULTI_LANG
    s_lang = TOA_LANG_EN;
    return;
#endif
    FILE *f = fopen(TOA_LANG_CFG_PATH, "rb");
    if (f) {
        char buf[16];
        memset(buf, 0, sizeof(buf));
        size_t n = fread(buf, 1, sizeof(buf) - 1, f);
        fclose(f);
        if (n >= 2) {
            int parsed = parse_lang_code(buf);
            if (parsed >= 0) {
                s_lang = parsed;
                LOG("LANG: loaded '%s' from %s\n", s_lang_codes[s_lang], TOA_LANG_CFG_PATH);
                return;
            }
        }
    }
    s_lang = detect_vita_sys_lang();
    LOG("LANG: auto-detected Vita system language '%s'\n", s_lang_codes[s_lang]);
}

int toa_lang_get(void)
{
    if (!s_lang_inited) toa_lang_init();
    return s_lang;
}

void toa_lang_set(int lang)
{
    if (!s_lang_inited) toa_lang_init();
    if (lang < 0 || lang >= TOA_LANG_COUNT) lang = TOA_LANG_EN;
    s_lang = lang;
    FILE *f = fopen(TOA_LANG_CFG_PATH, "wb");
    if (f) {
        fprintf(f, "%s\n", s_lang_codes[s_lang]);
        fclose(f);
    }
    LOG("LANG: switched to '%s'\n", s_lang_codes[s_lang]);
}

int toa_lang_cycle(int dir)
{
    int cur = toa_lang_get();
    int nxt = (cur + (dir < 0 ? TOA_LANG_COUNT - 1 : 1)) % TOA_LANG_COUNT;
    toa_lang_set(nxt);
    return nxt;
}

const char *toa_lang_code(void)
{
    return s_lang_codes[toa_lang_get()];
}

const char *toa_lang_tag(void)
{
    return s_lang_tags[toa_lang_get()];
}

const char *toa_lang_name(int lang)
{
    if (lang < 0 || lang >= TOA_LANG_COUNT) lang = TOA_LANG_EN;
    return s_lang_names[lang];
}

int toa_lang_es_elf_loaded(void)
{
    return s_es_elf_loaded;
}

void toa_lang_set_es_elf_loaded(int v)
{
    s_es_elf_loaded = v ? 1 : 0;
}

int toa_lang_is_es_font(void)
{
    return (toa_lang_get() == TOA_LANG_ES) || s_es_elf_loaded;
}

int toa_lang_it_elf_loaded(void)
{
    return s_it_elf_loaded;
}

void toa_lang_set_it_elf_loaded(int v)
{
    s_it_elf_loaded = v ? 1 : 0;
}

int toa_lang_is_it_font(void)
{
    return (toa_lang_get() == TOA_LANG_IT) || s_it_elf_loaded;
}
