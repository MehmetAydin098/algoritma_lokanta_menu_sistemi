#ifndef ALGORITMA_LOKANTA_MODELS_H
#define ALGORITMA_LOKANTA_MODELS_H

#include <ctype.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <time.h>
#endif

/* ================================================================
 * Sabitler ve Temel Veri Yapıları
 * ================================================================ */
#define MAX_NAME_LEN               64
#define MAX_INGREDIENTS_PER_RECIPE 12
#define NUM_CATEGORIES             3
#define DEFAULT_PRIORITY_THRESHOLD 3
#define SCORE_PER_TL               100000LL /* 1000 g * 100 kuruş = 100.000 puan = 1 TL */
#define MAX_CSV_LINE_LEN           1024

typedef enum {
    CAT_SOUP = 0,
    CAT_MAIN = 1,
    CAT_SIDE = 2
} DishCategory;

typedef struct {
    char name[MAX_NAME_LEN];
    int quantity_g;         /* Mevcut stok miktarı (gram) */
    int days_left;          /* SKT'ye kalan gün (< 0 ise süresi geçmiş) */
    int price_kurus_per_kg; /* Alış fiyatı (kuruş/kg; ör. 10 TL/kg = 1000) */
} Stock;

typedef struct {
    int stock_index;               /* Stok dizisindeki indeks (-1: stokta yok) */
    int required_g;                /* Tarifin istediği miktar (gram) */
    char raw_name[MAX_NAME_LEN];   /* Orijinal malzeme adı */
} RecipeIngredient;

typedef struct {
    char name[MAX_NAME_LEN];
    int category;                  /* 0: Çorba, 1: Ana yemek, 2: Yan yemek */
    RecipeIngredient ingredients[MAX_INGREDIENTS_PER_RECIPE];
    int ingredient_count;
    int valid_ingredients;         /* 1: tüm malzemeler stokta tanımlı, 0: eksik var */
} Recipe;

/* Algoritma #3: Hashing (Açık Adresleme - Doğrusal Sondalama) */
typedef struct {
    int *slots;        /* Her yuva stok indeksini tutar; -1 boş yuva */
    int capacity;      /* 2'nin kuvveti (>= 2 * stock_count) */
    int count;         /* Eklenen eleman sayısı */
    long long build_collisions; /* Tablo oluşturulurken yaşanan çakışma sayısı */
} HashTable;

typedef struct {
    Stock *stocks;
    int stock_count;
    int stock_capacity;

    Recipe *recipes;
    int recipe_count;
    int recipe_capacity;

    HashTable hash_table;
    int *name_sorted_indices; /* Binary Search için isme göre sıralı stok indeksleri */
    int name_index_ready;
    int priority_threshold;   /* Varsayılan 3 gün */
} RestaurantData;

typedef struct {
    int found;                       /* 1: geçerli menü bulundu, 0: bulunamadı */
    int selected[NUM_CATEGORIES];    /* Her kategoriden seçilen tarif indeksi */
    int64_t total_score;             /* gram * kuruş/kg (100.000 = 1 TL) */
    double elapsed_ms;               /* Çalışma süresi (ms) */
    long long checked_recipes;       /* İncelenen tarif/düğüm kontrol sayısı */
    long long pruned_branches;       /* Budanan dal sayısı */
    size_t estimated_extra_bytes;    /* Tahmini ek çalışma belleği (byte) */
} MenuResult;

/* ================================================================
 * Yüksek Çözünürlüklü Zamanlayıcı (Windows & POSIX Uyumlu)
 * ================================================================ */
static inline double get_time_ms(void) {
#ifdef _WIN32
    static LARGE_INTEGER freq = {0};
    LARGE_INTEGER counter;
    if (freq.QuadPart == 0) {
        QueryPerformanceFrequency(&freq);
    }
    QueryPerformanceCounter(&counter);
    return (double)counter.QuadPart * 1000.0 / (double)freq.QuadPart;
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1000000.0;
#endif
}

static inline const char *category_name_tr(int category) {
    switch (category) {
        case CAT_SOUP: return "Çorba";
        case CAT_MAIN: return "Ana Yemek";
        case CAT_SIDE: return "Yan Yemek";
        default:       return "Bilinmeyen";
    }
}

static inline double score_to_tl(int64_t score) {
    return (double)score / (double)SCORE_PER_TL;
}

/* ================================================================
 * Metin ve Tamsayı Yardımcıları
 * ================================================================ */
static inline void trim_whitespace(char *s) {
    if (!s) return;
    /* UTF-8 BOM temizliği */
    if ((unsigned char)s[0] == 0xEF &&
        (unsigned char)s[1] == 0xBB &&
        (unsigned char)s[2] == 0xBF) {
        memmove(s, s + 3, strlen(s + 3) + 1);
    }
    char *start = s;
    while (*start && isspace((unsigned char)*start)) {
        start++;
    }
    if (start != s) {
        memmove(s, start, strlen(start) + 1);
    }
    size_t len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1])) {
        s[--len] = '\0';
    }
}

static inline int parse_strict_int(const char *str, int *out_val) {
    if (!str || *str == '\0') return 0;
    errno = 0;
    char *endptr = NULL;
    long val = strtol(str, &endptr, 10);
    if (errno != 0 || endptr == str) return 0;
    while (*endptr && isspace((unsigned char)*endptr)) endptr++;
    if (*endptr != '\0') return 0;
    if (val < -2147483647L || val > 2147483647L) return 0;
    *out_val = (int)val;
    return 1;
}

static inline void safe_copy_name(char *dst, size_t dst_size, const char *src) {
    if (!dst || dst_size == 0) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    size_t len = strlen(src);
    if (len >= dst_size) {
        len = dst_size - 1;
    }
    memcpy(dst, src, len);
    dst[len] = '\0';
}

/* ================================================================
 * Algoritma #3: Hashing (FNV-1a + Açık Adresleme / Doğrusal Sondalama)
 * Ortalama Arama: O(1), En Kötü: O(n), Ek Bellek: O(n)
 * ================================================================ */
static inline uint64_t hash_string_fnv1a(const char *str) {
    uint64_t h = 1469598103934665603ULL;
    const unsigned char *p = (const unsigned char *)str;
    while (*p) {
        h ^= (uint64_t)(*p++);
        h *= 1099511628211ULL;
    }
    return h;
}

static inline void hash_table_free(HashTable *ht) {
    if (!ht) return;
    free(ht->slots);
    ht->slots = NULL;
    ht->capacity = 0;
    ht->count = 0;
    ht->build_collisions = 0;
}

static inline int hash_table_build(HashTable *ht, const Stock *stocks, int stock_count) {
    hash_table_free(ht);
    int cap = 16;
    while (cap < stock_count * 2 + 1) {
        cap <<= 1;
    }
    ht->slots = (int *)malloc((size_t)cap * sizeof(int));
    if (!ht->slots) return 0;

    for (int i = 0; i < cap; i++) {
        ht->slots[i] = -1;
    }
    ht->capacity = cap;
    ht->count = 0;
    ht->build_collisions = 0;

    int mask = cap - 1;
    for (int i = 0; i < stock_count; i++) {
        uint64_t h = hash_string_fnv1a(stocks[i].name);
        int idx = (int)(h & (uint64_t)mask);
        while (ht->slots[idx] != -1) {
            /* Aynı isim zaten varsa üzerine yazmadan koru */
            if (strcmp(stocks[ht->slots[idx]].name, stocks[i].name) == 0) {
                break;
            }
            ht->build_collisions++;
            idx = (idx + 1) & mask;
        }
        if (ht->slots[idx] == -1) {
            ht->slots[idx] = i;
            ht->count++;
        }
    }
    return 1;
}

static inline int hash_table_search(const HashTable *ht,
                                    const Stock *stocks,
                                    const char *target_name,
                                    long long *comparisons) {
    if (!ht || !ht->slots || ht->capacity <= 0 || !target_name) return -1;
    int mask = ht->capacity - 1;
    uint64_t h = hash_string_fnv1a(target_name);
    int idx = (int)(h & (uint64_t)mask);

    for (int step = 0; step < ht->capacity; step++) {
        int slot_val = ht->slots[idx];
        if (slot_val == -1) {
            if (comparisons) (*comparisons)++;
            return -1;
        }
        if (comparisons) (*comparisons)++;
        if (strcmp(stocks[slot_val].name, target_name) == 0) {
            return slot_val;
        }
        idx = (idx + 1) & mask;
    }
    return -1;
}

/* ================================================================
 * RestaurantData Yaşam Döngüsü ve Dinamik Dizi Yardımcıları
 * ================================================================ */
static inline void restaurant_init(RestaurantData *data) {
    memset(data, 0, sizeof(*data));
    data->priority_threshold = DEFAULT_PRIORITY_THRESHOLD;
}

static inline void restaurant_free(RestaurantData *data) {
    if (!data) return;
    free(data->stocks);
    free(data->recipes);
    free(data->name_sorted_indices);
    hash_table_free(&data->hash_table);
    memset(data, 0, sizeof(*data));
    data->priority_threshold = DEFAULT_PRIORITY_THRESHOLD;
}

static inline int restaurant_add_stock(RestaurantData *data, const Stock *st) {
    if (data->stock_count >= data->stock_capacity) {
        int new_cap = (data->stock_capacity == 0) ? 32 : data->stock_capacity * 2;
        Stock *tmp = (Stock *)realloc(data->stocks, (size_t)new_cap * sizeof(Stock));
        if (!tmp) return 0;
        data->stocks = tmp;
        data->stock_capacity = new_cap;
    }
    data->stocks[data->stock_count++] = *st;
    data->name_index_ready = 0;
    return 1;
}

static inline int restaurant_add_recipe(RestaurantData *data, const Recipe *rec) {
    if (data->recipe_count >= data->recipe_capacity) {
        int new_cap = (data->recipe_capacity == 0) ? 32 : data->recipe_capacity * 2;
        Recipe *tmp = (Recipe *)realloc(data->recipes, (size_t)new_cap * sizeof(Recipe));
        if (!tmp) return 0;
        data->recipes = tmp;
        data->recipe_capacity = new_cap;
    }
    data->recipes[data->recipe_count++] = *rec;
    return 1;
}

/* Tariflerdeki malzeme isimlerini Hash Tablosu kullanarak stok indekslerine eşler */
static inline void restaurant_resolve_recipes(RestaurantData *data) {
    for (int r = 0; r < data->recipe_count; r++) {
        Recipe *rec = &data->recipes[r];
        rec->valid_ingredients = (rec->ingredient_count > 0) ? 1 : 0;
        for (int i = 0; i < rec->ingredient_count; i++) {
            int sidx = hash_table_search(&data->hash_table, data->stocks,
                                         rec->ingredients[i].raw_name, NULL);
            rec->ingredients[i].stock_index = sidx;
            if (sidx < 0 || rec->ingredients[i].required_g <= 0) {
                rec->valid_ingredients = 0;
            }
        }
    }
}

/* ================================================================
 * CSV Okuma ve Veri Doğrulama
 *   stock.csv   : MalzemeAdi;MiktarGram;KalanGun;FiyatKurusKg
 *   recipes.csv : TarifAdi;Kategori;Malzeme1=Gram1;Malzeme2=Gram2;...
 * ================================================================ */
static inline int load_stocks_csv(RestaurantData *data, const char *filepath, int verbose) {
    FILE *fp = fopen(filepath, "r");
    if (!fp) {
        if (verbose) {
            fprintf(stderr, "[HATA] Stok dosyası açılamadı: %s\n", filepath);
        }
        return 0;
    }

    char line[MAX_CSV_LINE_LEN];
    int line_no = 0;
    int loaded = 0;
    int skipped = 0;

    while (fgets(line, sizeof(line), fp)) {
        line_no++;
        trim_whitespace(line);
        if (line[0] == '\0' || line[0] == '#') continue;

        /* 4 alan beklenir: ad;miktar;gun;fiyat */
        char *p1 = strchr(line, ';');
        if (!p1) { skipped++; continue; }
        *p1 = '\0';
        char *p2 = strchr(p1 + 1, ';');
        if (!p2) { skipped++; continue; }
        *p2 = '\0';
        char *p3 = strchr(p2 + 1, ';');
        if (!p3) { skipped++; continue; }
        *p3 = '\0';

        char *name_str = line;
        char *qty_str  = p1 + 1;
        char *days_str = p2 + 1;
        char *prc_str  = p3 + 1;

        trim_whitespace(name_str);
        trim_whitespace(qty_str);
        trim_whitespace(days_str);
        trim_whitespace(prc_str);

        int qty = 0, days = 0, price = 0;
        if (name_str[0] == '\0' ||
            !parse_strict_int(qty_str, &qty) ||
            !parse_strict_int(days_str, &days) ||
            !parse_strict_int(prc_str, &price)) {
            /* Başlık satırı olabilir (ör. "Malzeme;Miktar;Gun;Fiyat") */
            if (line_no == 1) continue;
            skipped++;
            if (verbose) {
                fprintf(stderr, "[UYARI] stock.csv satır %d geçersiz format, atlandı.\n", line_no);
            }
            continue;
        }

        if (qty < 0 || price < 0) {
            skipped++;
            if (verbose) {
                fprintf(stderr, "[UYARI] stock.csv satır %d negatif miktar/fiyat, atlandı.\n", line_no);
            }
            continue;
        }

        /* Mükerrer malzeme adı kontrolü */
        int duplicate = 0;
        for (int i = 0; i < data->stock_count; i++) {
            if (strcmp(data->stocks[i].name, name_str) == 0) {
                duplicate = 1;
                break;
            }
        }
        if (duplicate) {
            skipped++;
            if (verbose) {
                fprintf(stderr, "[UYARI] stock.csv satır %d mükerrer malzeme (%s), atlandı.\n",
                        line_no, name_str);
            }
            continue;
        }

        Stock st;
        memset(&st, 0, sizeof(st));
        safe_copy_name(st.name, sizeof(st.name), name_str);
        st.quantity_g = qty;
        st.days_left = days;
        st.price_kurus_per_kg = price;

        if (!restaurant_add_stock(data, &st)) {
            fclose(fp);
            return 0;
        }
        loaded++;
    }

    fclose(fp);
    if (verbose && skipped > 0) {
        printf("[BİLGİ] Stok yüklemesinde %d geçersiz/mükerrer satır atlandı.\n", skipped);
    }
    return loaded > 0;
}

static inline int load_recipes_csv(RestaurantData *data, const char *filepath, int verbose) {
    FILE *fp = fopen(filepath, "r");
    if (!fp) {
        if (verbose) {
            fprintf(stderr, "[HATA] Tarif dosyası açılamadı: %s\n", filepath);
        }
        return 0;
    }

    char line[MAX_CSV_LINE_LEN];
    int line_no = 0;
    int loaded = 0;
    int skipped = 0;

    while (fgets(line, sizeof(line), fp)) {
        line_no++;
        trim_whitespace(line);
        if (line[0] == '\0' || line[0] == '#') continue;

        char *p1 = strchr(line, ';');
        if (!p1) { skipped++; continue; }
        *p1 = '\0';
        char *p2 = strchr(p1 + 1, ';');
        if (!p2) { skipped++; continue; }
        *p2 = '\0';

        char *rname = line;
        char *cat_str = p1 + 1;
        char *rest = p2 + 1;

        trim_whitespace(rname);
        trim_whitespace(cat_str);

        int cat = -1;
        if (rname[0] == '\0' || !parse_strict_int(cat_str, &cat) ||
            cat < 0 || cat >= NUM_CATEGORIES) {
            if (line_no == 1) continue;
            skipped++;
            if (verbose) {
                fprintf(stderr, "[UYARI] recipes.csv satır %d geçersiz tarif/kategori, atlandı.\n", line_no);
            }
            continue;
        }

        Recipe rec;
        memset(&rec, 0, sizeof(rec));
        safe_copy_name(rec.name, sizeof(rec.name), rname);
        rec.category = cat;
        rec.valid_ingredients = 1;

        int parse_ok = 1;
        char *cursor = rest;
        while (cursor && *cursor) {
            char *sep = strchr(cursor, ';');
            if (sep) *sep = '\0';

            trim_whitespace(cursor);
            if (*cursor != '\0') {
                char *eq = strchr(cursor, '=');
                if (!eq) {
                    parse_ok = 0;
                    break;
                }
                *eq = '\0';
                char *ing_name = cursor;
                char *ing_qty_str = eq + 1;
                trim_whitespace(ing_name);
                trim_whitespace(ing_qty_str);

                int req_g = 0;
                if (ing_name[0] == '\0' || !parse_strict_int(ing_qty_str, &req_g) || req_g <= 0) {
                    parse_ok = 0;
                    break;
                }

                /* Aynı tarifte aynı malzeme tekrar yazılmışsa miktarını birleştir */
                int merged = 0;
                for (int j = 0; j < rec.ingredient_count; j++) {
                    if (strcmp(rec.ingredients[j].raw_name, ing_name) == 0) {
                        rec.ingredients[j].required_g += req_g;
                        merged = 1;
                        break;
                    }
                }
                if (!merged) {
                    if (rec.ingredient_count >= MAX_INGREDIENTS_PER_RECIPE) {
                        parse_ok = 0;
                        break;
                    }
                    RecipeIngredient *ri = &rec.ingredients[rec.ingredient_count++];
                    safe_copy_name(ri->raw_name, sizeof(ri->raw_name), ing_name);
                    ri->required_g = req_g;
                    ri->stock_index = -1;
                }
            }

            cursor = sep ? (sep + 1) : NULL;
        }

        if (!parse_ok || rec.ingredient_count == 0) {
            skipped++;
            if (verbose) {
                fprintf(stderr, "[UYARI] recipes.csv satır %d malzeme formatı hatalı, atlandı.\n", line_no);
            }
            continue;
        }

        if (!restaurant_add_recipe(data, &rec)) {
            fclose(fp);
            return 0;
        }
        loaded++;
    }

    fclose(fp);
    if (verbose && skipped > 0) {
        printf("[BİLGİ] Tarif yüklemesinde %d geçersiz satır atlandı.\n", skipped);
    }
    return loaded > 0;
}

#endif /* ALGORITMA_LOKANTA_MODELS_H */
