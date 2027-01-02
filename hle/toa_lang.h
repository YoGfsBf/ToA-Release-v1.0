/* toa_lang.h — Multi-language state & Vita system language detection for Tales of the Abyss */
#ifndef TOA_LANG_H
#define TOA_LANG_H

#ifndef TOA_MULTI_LANG
#define TOA_MULTI_LANG 1
#endif

enum {
    TOA_LANG_EN = 0,
    TOA_LANG_ES = 1,
    TOA_LANG_FR = 2,
    TOA_LANG_DE = 3,
    TOA_LANG_IT = 4,
    TOA_LANG_PT = 5,
    TOA_LANG_COUNT = 6
};

void        toa_lang_init(void);
int         toa_lang_get(void);
void        toa_lang_set(int lang);
int         toa_lang_cycle(int dir);
const char *toa_lang_code(void);        /* "en", "es", "fr", "de", "it", "pt" */
const char *toa_lang_tag(void);         /* "EN", "ES", "FR", "DE", "IT", "PT" */
const char *toa_lang_name(int lang);    /* "English", "Español", ... */
int         toa_lang_es_elf_loaded(void);
void        toa_lang_set_es_elf_loaded(int v);
int         toa_lang_is_es_font(void);
int         toa_lang_it_elf_loaded(void);
void        toa_lang_set_it_elf_loaded(int v);
int         toa_lang_is_it_font(void);

#endif /* TOA_LANG_H */
