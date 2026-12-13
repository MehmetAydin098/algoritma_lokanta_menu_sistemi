#ifndef ALGORITMA_LOKANTA_EXPERIMENTS_H
#define ALGORITMA_LOKANTA_EXPERIMENTS_H

#include "models.h"
#include "search_sort.h"
#include "optimization.h"

/* ================================================================
 * Deterministik Sözde Rastgele Sayı Üreteci (xorshift64*)
 * Tüm test ve performans deneylerinin tekrarlanabilir olmasını sağlar.
 * ================================================================ */
typedef struct {
    uint64_t state;
} RngState;

static inline void rng_seed(RngState *rng, uint64_t seed) {
    rng->state = (seed == 0) ? 0x9E3779B97F4A7C15ULL : seed;
}

static inline uint64_t rng_next(RngState *rng) {
    uint64_t x = rng->state;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    rng->state = x;
    return x * 2685821657736338717ULL;
}

static inline int rng_range(RngState *rng, int lo, int hi) {
    if (hi <= lo) return lo;
    return lo + (int)(rng_next(rng) % (uint64_t)(hi - lo + 1));
}

/* ================================================================
 * Sentetik Veri Üreteci (Arama, Sıralama ve Menü Benchmarkları İçin)
 * ================================================================ */
static inline int generate_synthetic_stocks(RestaurantData *data,
                                            int stock_count,
                                            uint64_t seed) {
    restaurant_free(data);
    restaurant_init(data);

    RngState rng;
    rng_seed(&rng, seed);

    /* Rastgele isim sırası oluşturmak için permütasyon */
    int *perm = (int *)malloc((size_t)stock_count * sizeof(int));
    if (!perm) return 0;
    for (int i = 0; i < stock_count; i++) perm[i] = i + 1;
    for (int i = stock_count - 1; i > 0; i--) {
        int j = rng_range(&rng, 0, i);
        int tmp = perm[i];
        perm[i] = perm[j];
        perm[j] = tmp;
    }

    for (int i = 0; i < stock_count; i++) {
        Stock st;
        memset(&st, 0, sizeof(st));
        snprintf(st.name, sizeof(st.name), "Malzeme_%05d", perm[i]);
        st.quantity_g = rng_range(&rng, 400, 1800);
        /* Yaklaşık %10 süresi geçmiş, %40 öncelikli (0..3), %50 normal (4..10) */
        int roll = rng_range(&rng, 0, 99);
        if (roll < 10) {
            st.days_left = rng_range(&rng, -3, -1);
        } else if (roll < 50) {
            st.days_left = rng_range(&rng, 0, 3);
        } else {
            st.days_left = rng_range(&rng, 4, 12);
        }
        st.price_kurus_per_kg = rng_range(&rng, 10, 200) * 100; /* 10..200 TL/kg */

        if (!restaurant_add_stock(data, &st)) {
            free(perm);
            restaurant_free(data);
            return 0;
        }
    }

    free(perm);
    if (!hash_table_build(&data->hash_table, data->stocks, data->stock_count)) {
        restaurant_free(data);
        return 0;
    }
    return 1;
}

static inline int generate_synthetic_restaurant(RestaurantData *data,
                                                int stock_count,
                                                int recipe_count,
                                                uint64_t seed) {
    if (!generate_synthetic_stocks(data, stock_count, seed)) return 0;

    RngState rng;
    rng_seed(&rng, seed ^ 0xA5A5A5A55A5A5A5AULL);

    /* Geçerli stok havuzu oluştur; sıcak (ortak) malzemeler stok çakışması üretir */
    int *usable_ids = (int *)malloc((size_t)stock_count * sizeof(int));
    if (!usable_ids) return 0;
    int usable_count = 0;
    for (int i = 0; i < stock_count; i++) {
        if (data->stocks[i].days_left >= 0) {
            usable_ids[usable_count++] = i;
        }
    }
    if (usable_count == 0) {
        data->stocks[0].days_left = 1;
        usable_ids[usable_count++] = 0;
    }

    int hot_pool = usable_count < 18 ? usable_count : 18;

    for (int r = 0; r < recipe_count; r++) {
        Recipe rec;
        memset(&rec, 0, sizeof(rec));
        rec.category = r % NUM_CATEGORIES;
        snprintf(rec.name, sizeof(rec.name), "Tarif_%s_%03d",
                 (rec.category == 0) ? "Corba" : (rec.category == 1 ? "Ana" : "Yan"),
                 r + 1);

        int ing_target = rng_range(&rng, 2, 5);
        if (ing_target > usable_count) ing_target = usable_count;

        for (int k = 0; k < ing_target; k++) {
            int sidx;
            /* %70 olasılıkla ortak sıcak havuzdan seç -> gerçekçi stok rekabeti */
            if (rng_range(&rng, 0, 99) < 70) {
                sidx = usable_ids[rng_range(&rng, 0, hot_pool - 1)];
            } else {
                sidx = usable_ids[rng_range(&rng, 0, usable_count - 1)];
            }

            /* Aynı tarifte tekrar etmesin */
            int exists = 0;
            for (int j = 0; j < rec.ingredient_count; j++) {
                if (rec.ingredients[j].stock_index == sidx) {
                    exists = 1;
                    break;
                }
            }
            if (exists) continue;

            RecipeIngredient *ri = &rec.ingredients[rec.ingredient_count++];
            ri->stock_index = sidx;
            safe_copy_name(ri->raw_name, sizeof(ri->raw_name), data->stocks[sidx].name);
            int max_req = data->stocks[sidx].quantity_g;
            int hi_req = (max_req * 65) / 100;
            if (hi_req < 100) hi_req = (max_req > 50 ? max_req : 50);
            int lo_req = (hi_req / 3 > 50) ? (hi_req / 3) : 50;
            if (lo_req > hi_req) lo_req = hi_req;
            ri->required_g = rng_range(&rng, lo_req, hi_req);
        }

        if (rec.ingredient_count == 0) {
            RecipeIngredient *ri = &rec.ingredients[rec.ingredient_count++];
            ri->stock_index = usable_ids[0];
            safe_copy_name(ri->raw_name, sizeof(ri->raw_name), data->stocks[usable_ids[0]].name);
            ri->required_g = 100;
        }
        rec.valid_ingredients = 1;

        if (!restaurant_add_recipe(data, &rec)) {
            free(usable_ids);
            restaurant_free(data);
            return 0;
        }
    }

    free(usable_ids);
    restaurant_resolve_recipes(data);
    return 1;
}

/* ================================================================
 * Küçük Test Senaryosu Kurma Yardımcıları
 * ================================================================ */
static inline void test_add_stock(RestaurantData *d, const char *name,
                                  int qty_g, int days_left, int price_k_kg) {
    Stock st;
    memset(&st, 0, sizeof(st));
    safe_copy_name(st.name, sizeof(st.name), name);
    st.quantity_g = qty_g;
    st.days_left = days_left;
    st.price_kurus_per_kg = price_k_kg;
    restaurant_add_stock(d, &st);
}

static inline void test_add_recipe2(RestaurantData *d, const char *name, int cat,
                                    const char *ing1, int g1,
                                    const char *ing2, int g2) {
    Recipe rec;
    memset(&rec, 0, sizeof(rec));
    safe_copy_name(rec.name, sizeof(rec.name), name);
    rec.category = cat;
    if (ing1 && g1 > 0) {
        safe_copy_name(rec.ingredients[rec.ingredient_count].raw_name, MAX_NAME_LEN, ing1);
        rec.ingredients[rec.ingredient_count].required_g = g1;
        rec.ingredients[rec.ingredient_count].stock_index = -1;
        rec.ingredient_count++;
    }
    if (ing2 && g2 > 0) {
        safe_copy_name(rec.ingredients[rec.ingredient_count].raw_name, MAX_NAME_LEN, ing2);
        rec.ingredients[rec.ingredient_count].required_g = g2;
        rec.ingredients[rec.ingredient_count].stock_index = -1;
        rec.ingredient_count++;
    }
    restaurant_add_recipe(d, &rec);
}

static inline void test_finalize_data(RestaurantData *d) {
    hash_table_build(&d->hash_table, d->stocks, d->stock_count);
    restaurant_resolve_recipes(d);
    restaurant_build_name_index(d, NULL);
}

/* ================================================================
 * Otomatik Doğruluk Test Paketi (20 Test Grubu)
 * Sonuçları hem ekrana hem de test_sonuclari.txt dosyasına yazar.
 * ================================================================ */
static inline void report_test_line(FILE *fp, int test_no, const char *title,
                                    int passed, const char *detail,
                                    int *passed_count, int *total_count) {
    (*total_count)++;
    if (passed) (*passed_count)++;
    const char *tag = passed ? "BAŞARILI" : "BAŞARISIZ";
    printf("  [T%02d] %-9s | %-44s | %s\n", test_no, tag, title, detail);
    if (fp) {
        fprintf(fp, "[T%02d] %-9s | %-44s | %s\n", test_no, tag, title, detail);
    }
}

static inline int run_all_tests(const char *data_dir, const char *output_path) {
    FILE *fp = fopen(output_path, "w");
    int passed = 0;
    int total = 0;

    printf("\n====================================================================\n");
    printf("  OTOMATİK DOĞRULUK TEST PAKETİ (20 TEST GRUBU)\n");
    printf("====================================================================\n");
    if (fp) {
        fprintf(fp, "BMT317 - AKILLI LOKANTA MENÜ OPTİMİZASYON SİSTEMİ\n");
        fprintf(fp, "OTOMATİK DOĞRULUK TEST SONUÇLARI (8 ALGORİTMALI YAPI)\n");
        fprintf(fp, "====================================================================\n");
    }

    /* T01: Örnek lokanta CSV verisinde Greedy vs Kesin Yöntemler */
    {
        char stock_path[512], recipe_path[512];
        snprintf(stock_path, sizeof(stock_path), "%s/stock.csv", data_dir);
        snprintf(recipe_path, sizeof(recipe_path), "%s/recipes.csv", data_dir);
        RestaurantData d;
        restaurant_init(&d);
        int ok_load = load_stocks_csv(&d, stock_path, 0) && load_recipes_csv(&d, recipe_path, 0);
        int ok = 0;
        char msg[160] = "CSV yüklenemedi";
        if (ok_load) {
            test_finalize_data(&d);
            MenuResult g  = optimize_menu_greedy(&d);
            MenuResult bt = optimize_menu_backtracking(&d);
            MenuResult bb = optimize_menu_branch_and_bound(&d);
            MenuResult bf = optimize_menu_bruteforce_verify(&d);
            ok = g.found && bt.found && bb.found && bf.found &&
                 (bt.total_score == bf.total_score) &&
                 (bb.total_score == bf.total_score) &&
                 (g.total_score <= bf.total_score);
            snprintf(msg, sizeof(msg), "Greedy=%.2f TL, Optimal(BT=BB=BF)=%.2f TL",
                     score_to_tl(g.total_score), score_to_tl(bf.total_score));
        }
        report_test_line(fp, 1, "Örnek lokanta CSV (Greedy vs Kesin)", ok, msg, &passed, &total);
        restaurant_free(&d);
    }

    /* T02: Ortak malzeme stok çakışması */
    {
        RestaurantData d;
        restaurant_init(&d);
        test_add_stock(&d, "Domates", 900, 1, 1000);
        test_add_stock(&d, "Tavuk", 500, 2, 2000);
        test_add_stock(&d, "Patates", 500, 1, 1000);
        /* Her ikisi tek başına 600+500<=900 değil -> birlikte yapılamaz */
        test_add_recipe2(&d, "Domates Corbasi", 0, "Domates", 600, NULL, 0);
        test_add_recipe2(&d, "Domatesli Tavuk", 1, "Domates", 500, "Tavuk", 500);
        test_add_recipe2(&d, "Patates Garnitur", 2, "Patates", 400, NULL, 0);
        test_finalize_data(&d);

        MenuResult g  = optimize_menu_greedy(&d);
        MenuResult bt = optimize_menu_backtracking(&d);
        MenuResult bb = optimize_menu_branch_and_bound(&d);
        int ok = (!g.found && !bt.found && !bb.found);
        report_test_line(fp, 2, "Ortak malzeme stok çakışması engeli", ok,
                         "600g+500g > 900g ortak stok ihlali engellendi", &passed, &total);
        restaurant_free(&d);
    }

    /* T03: Süresi geçmiş malzeme (days_left < 0) elenmesi */
    {
        RestaurantData d;
        restaurant_init(&d);
        test_add_stock(&d, "BozukSut", 2000, -1, 5000);
        test_add_stock(&d, "Mercimek", 1000, 1, 1000);
        test_add_stock(&d, "Tavuk", 1000, 2, 2000);
        test_add_stock(&d, "Pirinc", 1000, 2, 1000);
        test_add_recipe2(&d, "Sutlu Corba", 0, "BozukSut", 500, NULL, 0);
        test_add_recipe2(&d, "Mercimek Corbasi", 0, "Mercimek", 400, NULL, 0);
        test_add_recipe2(&d, "Izgara Tavuk", 1, "Tavuk", 500, NULL, 0);
        test_add_recipe2(&d, "Pilav", 2, "Pirinc", 300, NULL, 0);
        test_finalize_data(&d);

        MenuResult bt = optimize_menu_backtracking(&d);
        MenuResult bb = optimize_menu_branch_and_bound(&d);
        int ok = bt.found && bb.found && bt.selected[0] == 1 && bb.selected[0] == 1;
        report_test_line(fp, 3, "Süresi geçmiş malzeme elemesi", ok,
                         "days_left=-1 olan Sutlu Corba elendi", &passed, &total);
        restaurant_free(&d);
    }

    /* T04: Stokta bulunmayan malzeme gerektiren tarifin elenmesi */
    {
        RestaurantData d;
        restaurant_init(&d);
        test_add_stock(&d, "Tavuk", 1000, 1, 2000);
        test_add_stock(&d, "Pirinc", 1000, 1, 1000);
        test_add_recipe2(&d, "Truf Corbasi", 0, "TrufMantari", 100, NULL, 0);
        test_add_recipe2(&d, "Tavuk Sote", 1, "Tavuk", 400, NULL, 0);
        test_add_recipe2(&d, "Pilav", 2, "Pirinc", 300, NULL, 0);
        test_finalize_data(&d);

        MenuResult bt = optimize_menu_backtracking(&d);
        MenuResult bb = optimize_menu_branch_and_bound(&d);
        int ok = (!bt.found && !bb.found && d.recipes[0].valid_ingredients == 0);
        report_test_line(fp, 4, "Olmayan malzeme gerektiren tarif elemesi", ok,
                         "Hash eşleşmeyen tarif geçersiz sayıldı", &passed, &total);
        restaurant_free(&d);
    }

    /* T05: Greedy'nin optimalden düşük puan bulması (14 TL vs 17 TL) */
    {
        RestaurantData d;
        restaurant_init(&d);
        test_add_stock(&d, "Domates", 1000, 1, 1000); /* 10 TL/kg */
        test_add_stock(&d, "Yogurt",  1000, 1, 500);  /* 5 TL/kg */
        test_add_stock(&d, "Tavuk",   1000, 2, 2000); /* 20 TL/kg */
        test_add_stock(&d, "Patates", 1000, 1, 1000); /* 10 TL/kg */
        /* Çorbalar: Domates(6 TL) > Yoğurt(2 TL) -> Greedy Domates seçer */
        test_add_recipe2(&d, "Domates Corbasi", 0, "Domates", 600, NULL, 0);
        test_add_recipe2(&d, "Yogurt Corbasi",  0, "Yogurt",  400, NULL, 0);
        /* Ana yemek: Domatesli Tavuk(5+10=15 TL) > Izgara Tavuk(8 TL) ama 500g Domates ister */
        test_add_recipe2(&d, "Domatesli Tavuk", 1, "Domates", 500, "Tavuk", 500);
        test_add_recipe2(&d, "Izgara Tavuk",    1, "Tavuk",   400, NULL, 0);
        /* Yan yemek: Patates(0 TL? yok 1000*0.00? 0 değil, öncelikli: 200g -> 2 TL, toplam 16 vs 19; veya 0g/non-priority) */
        /* Örnekteki tam 14 TL vs 17 TL için: Izgara Tavuk 300g Tavuk (6 TL), Patates 200g (2 TL) -> 6+6+2=14, 2+15+0?
         * Hesap: Domates(6) + Izgara(6) + Patates(2) = 14 TL; Yogurt(2) + Domatesli(13? 500*10+400*20=13) + Patates(2) = 17 TL! */
        d.recipes[2].ingredients[1].required_g = 400; /* 500g Domates(5 TL) + 400g Tavuk(8 TL) = 13 TL */
        d.recipes[3].ingredients[0].required_g = 300; /* 300g Tavuk(6 TL) */
        test_add_recipe2(&d, "Patates Garnitur", 2, "Patates", 200, NULL, 0); /* 2 TL */
        test_finalize_data(&d);

        MenuResult g  = optimize_menu_greedy(&d);
        MenuResult bt = optimize_menu_backtracking(&d);
        MenuResult bb = optimize_menu_branch_and_bound(&d);
        double dev = 0.0;
        calculate_optimal_deviation(&bb, &g, &dev);
        int ok = g.found && bt.found && bb.found &&
                 g.total_score == 1400000LL &&
                 bt.total_score == 1700000LL &&
                 bb.total_score == 1700000LL;
        char msg[128];
        snprintf(msg, sizeof(msg), "Greedy=14.00 TL, Optimal=17.00 TL (sapma=%.2f%%)", dev);
        report_test_line(fp, 5, "Greedy alt-optimal tuzağı (14 vs 17 TL)", ok, msg, &passed, &total);
        restaurant_free(&d);
    }

    /* T06: Greedy'nin menü bulamayıp kesin yöntemlerin bulması */
    {
        RestaurantData d;
        restaurant_init(&d);
        test_add_stock(&d, "Kiyma",   500, 1, 4000);
        test_add_stock(&d, "Mercimek", 500, 1, 1000);
        test_add_stock(&d, "Pirinc",  500, 1, 1000);
        /* Greedy en yüksek puanlı Kıymalı Çorba'yı (500g kıyma) seçerse tek ana yemek olan Köfte yapılamaz! */
        test_add_recipe2(&d, "Kiymali Corba",    0, "Kiyma",    500, NULL, 0);
        test_add_recipe2(&d, "Mercimek Corbasi", 0, "Mercimek", 300, NULL, 0);
        test_add_recipe2(&d, "Kofte",            1, "Kiyma",    400, NULL, 0);
        test_add_recipe2(&d, "Pilav",            2, "Pirinc",   300, NULL, 0);
        test_finalize_data(&d);

        MenuResult g  = optimize_menu_greedy(&d);
        MenuResult bt = optimize_menu_backtracking(&d);
        MenuResult bb = optimize_menu_branch_and_bound(&d);
        int ok = (!g.found && bt.found && bb.found && bt.total_score == bb.total_score);
        report_test_line(fp, 6, "Greedy başarısız iken kesin yöntem bulur", ok,
                         "Greedy menü bulamadı; BT ve B&B geçerli optimal buldu", &passed, &total);
        restaurant_free(&d);
    }

    /* T07: Hiçbir geçerli menü bulunmaması */
    {
        RestaurantData d;
        restaurant_init(&d);
        test_add_stock(&d, "Domates", 500, 1, 1000);
        test_add_recipe2(&d, "Domates Corbasi", 0, "Domates", 300, NULL, 0);
        test_add_recipe2(&d, "Domates Soslu",   1, "Domates", 300, NULL, 0);
        /* Kategori 2 (Yan yemek) hiç yok */
        test_finalize_data(&d);

        MenuResult g  = optimize_menu_greedy(&d);
        MenuResult bt = optimize_menu_backtracking(&d);
        MenuResult bb = optimize_menu_branch_and_bound(&d);
        int ok = (!g.found && !bt.found && !bb.found);
        report_test_line(fp, 7, "Hiç geçerli menü olmaması (found=0)", ok,
                         "Eksik kategori durumunda tüm yöntemler found=0 döndü", &passed, &total);
        restaurant_free(&d);
    }

    /* T08: Geçerli 0 puanlı menü ile menü yok ayrımı */
    {
        RestaurantData d;
        restaurant_init(&d);
        /* Tüm malzemeler öncelik eşiği dışında (days_left=10 > 3) -> puan 0 ama geçerli! */
        test_add_stock(&d, "Mercimek", 1000, 10, 1000);
        test_add_stock(&d, "Tavuk",    1000, 10, 2000);
        test_add_stock(&d, "Pirinc",   1000, 10, 1000);
        test_add_recipe2(&d, "Mercimek Corbasi", 0, "Mercimek", 300, NULL, 0);
        test_add_recipe2(&d, "Tavuk Izgara",     1, "Tavuk",    400, NULL, 0);
        test_add_recipe2(&d, "Pilav",            2, "Pirinc",   300, NULL, 0);
        test_finalize_data(&d);

        MenuResult g  = optimize_menu_greedy(&d);
        MenuResult bt = optimize_menu_backtracking(&d);
        MenuResult bb = optimize_menu_branch_and_bound(&d);
        double dev = -1.0;
        int dev_ok = calculate_optimal_deviation(&bb, &g, &dev);
        int ok = g.found && bt.found && bb.found &&
                 g.total_score == 0 && bt.total_score == 0 && bb.total_score == 0 &&
                 dev_ok && dev == 0.0;
        report_test_line(fp, 8, "Geçerli 0 TL menü vs menü yok ayrımı", ok,
                         "found=1, score=0 TL ve sıfıra bölme koruması doğrulandı", &passed, &total);
        restaurant_free(&d);
    }

    /* T09: Öncelik eşiği değiştirme testi */
    {
        RestaurantData d;
        restaurant_init(&d);
        test_add_stock(&d, "MalzA", 1000, 0, 1000);
        test_add_stock(&d, "MalzB", 1000, 2, 1000);
        test_add_stock(&d, "MalzC", 1000, 5, 1000);
        test_add_recipe2(&d, "C", 0, "MalzA", 1000, NULL, 0); /* 10 TL if thr>=0 */
        test_add_recipe2(&d, "A", 1, "MalzB", 1000, NULL, 0); /* 10 TL if thr>=2 */
        test_add_recipe2(&d, "Y", 2, "MalzC", 1000, NULL, 0); /* 10 TL if thr>=5 */
        test_finalize_data(&d);

        d.priority_threshold = 0;
        MenuResult r0 = optimize_menu_branch_and_bound(&d);
        d.priority_threshold = 2;
        MenuResult r2 = optimize_menu_branch_and_bound(&d);
        d.priority_threshold = 5;
        MenuResult r5 = optimize_menu_branch_and_bound(&d);
        int ok = (r0.total_score == 1000000LL) &&
                 (r2.total_score == 2000000LL) &&
                 (r5.total_score == 3000000LL);
        report_test_line(fp, 9, "Öncelik eşiği değişimi (0, 2, 5 gün)", ok,
                         "Eşik 0->10 TL, Eşik 2->20 TL, Eşik 5->30 TL", &passed, &total);
        restaurant_free(&d);
    }

    /* T10: Aynı tarifte aynı malzemenin iki kez yazılması (birleştirme) */
    {
        const char *tmp_s = "tmp_test_stock.csv";
        const char *tmp_r = "tmp_test_recipes.csv";
        FILE *fs = fopen(tmp_s, "w");
        FILE *fr = fopen(tmp_r, "w");
        int ok = 0;
        if (fs && fr) {
            fprintf(fs, "Domates;500;1;1000\nTavuk;500;1;1000\nPirinc;500;1;1000\n");
            fprintf(fr, "CiftDomates;0;Domates=300;Domates=300\nTavukA;1;Tavuk=200\nPilav;2;Pirinc=200\n");
            fclose(fs); fclose(fr);

            RestaurantData d;
            restaurant_init(&d);
            load_stocks_csv(&d, tmp_s, 0);
            load_recipes_csv(&d, tmp_r, 0);
            test_finalize_data(&d);
            MenuResult bb = optimize_menu_branch_and_bound(&d);
            /* 300+300=600 > 500 olduğundan geçersiz olmalı */
            ok = (d.recipes[0].ingredient_count == 1 &&
                  d.recipes[0].ingredients[0].required_g == 600 &&
                  !bb.found);
            restaurant_free(&d);
        } else {
            if (fs) fclose(fs);
            if (fr) fclose(fr);
        }
        remove(tmp_s);
        remove(tmp_r);
        report_test_line(fp, 10, "Aynı tarifte tekrarlı malzeme birleştirme", ok,
                         "300g+300g=600g birleştirilip 500g stokla elendi", &passed, &total);
    }

    /* T11: Orijinal stok dizisinin algoritmalar sonrası bozulmaması */
    {
        RestaurantData d;
        restaurant_init(&d);
        test_add_stock(&d, "Zeytin", 800, 5, 3000);
        test_add_stock(&d, "Domates", 1000, 1, 1000);
        test_add_stock(&d, "Tavuk", 700, 2, 2000);
        test_add_recipe2(&d, "C", 0, "Domates", 400, NULL, 0);
        test_add_recipe2(&d, "A", 1, "Tavuk", 300, NULL, 0);
        test_add_recipe2(&d, "Y", 2, "Zeytin", 200, NULL, 0);
        test_finalize_data(&d);

        int idx[3] = {0, 1, 2};
        merge_sort_stock_indices(d.stocks, idx, 3, SORT_BY_DAYS_THEN_NAME, NULL);
        quick_sort_stock_indices(d.stocks, idx, 3, SORT_BY_DAYS_THEN_NAME, NULL);
        (void)optimize_menu_greedy(&d);
        (void)optimize_menu_backtracking(&d);
        (void)optimize_menu_branch_and_bound(&d);

        int ok = (strcmp(d.stocks[0].name, "Zeytin") == 0 && d.stocks[0].quantity_g == 800 &&
                  strcmp(d.stocks[1].name, "Domates") == 0 && d.stocks[1].quantity_g == 1000 &&
                  strcmp(d.stocks[2].name, "Tavuk") == 0 && d.stocks[2].quantity_g == 700);
        report_test_line(fp, 11, "Orijinal stok dizisinin korunması", ok,
                         "Sıralama ve optimizasyon sonrası stoklar değişmedi", &passed, &total);
        restaurant_free(&d);
    }

    /* T12: Tamsayı puanlama (kuruş/kg * gram) hassasiyeti */
    {
        RestaurantData d;
        restaurant_init(&d);
        test_add_stock(&d, "Domates", 1000, 1, 1000); /* 10 TL/kg */
        test_add_stock(&d, "Tavuk",   1000, 1, 12345); /* 123.45 TL/kg */
        test_add_stock(&d, "Pirinc",  1000, 1, 3333); /* 33.33 TL/kg */
        test_add_recipe2(&d, "C", 0, "Domates", 600, NULL, 0); /* 600.000 = 6.00 TL */
        test_add_recipe2(&d, "A", 1, "Tavuk",   333, NULL, 0); /* 4.110.885 */
        test_add_recipe2(&d, "Y", 2, "Pirinc",  250, NULL, 0); /* 833.250 */
        test_finalize_data(&d);
        MenuResult bb = optimize_menu_branch_and_bound(&d);
        int64_t expected = 600LL * 1000LL + 333LL * 12345LL + 250LL * 3333LL;
        int ok = bb.found && bb.total_score == expected;
        report_test_line(fp, 12, "Tamsayı puanlama (int64) hassasiyeti", ok,
                         "Kayan nokta yuvarlama hatası olmadan tam eşleşme", &passed, &total);
        restaurant_free(&d);
    }

    /* T13: Tam sınır stok tüketimi (toplam == S_i geçerli, +1 geçersiz) */
    {
        RestaurantData d;
        restaurant_init(&d);
        test_add_stock(&d, "Un", 1000, 1, 1000);
        test_add_recipe2(&d, "C", 0, "Un", 300, NULL, 0);
        test_add_recipe2(&d, "A", 1, "Un", 400, NULL, 0);
        test_add_recipe2(&d, "Y", 2, "Un", 300, NULL, 0); /* 300+400+300 == 1000 */
        test_finalize_data(&d);
        MenuResult exact_ok = optimize_menu_branch_and_bound(&d);
        d.stocks[0].quantity_g = 999;
        MenuResult over_fail = optimize_menu_branch_and_bound(&d);
        int ok = exact_ok.found && !over_fail.found;
        report_test_line(fp, 13, "Tam sınır stok tüketimi (== vs >)", ok,
                         "1000g==1000g geçerli, 1000g>999g reddedildi", &passed, &total);
        restaurant_free(&d);
    }

    /* T14-T16: Arama algoritmaları (Linear, Binary, Hashing) */
    {
        RestaurantData d;
        restaurant_init(&d);
        generate_synthetic_stocks(&d, 500, 12345ULL);
        restaurant_build_name_index(&d, NULL);

        int ok_lin = 1, ok_bin = 1, ok_hash = 1;
        for (int i = 0; i < d.stock_count; i++) {
            int r_lin  = linear_search_stock(d.stocks, d.stock_count, d.stocks[i].name, NULL);
            int r_bin  = binary_search_stock(d.stocks, d.name_sorted_indices, d.stock_count, d.stocks[i].name, NULL);
            int r_hash = hash_table_search(&d.hash_table, d.stocks, d.stocks[i].name, NULL);
            if (r_lin != i) ok_lin = 0;
            if (r_bin != i) ok_bin = 0;
            if (r_hash != i) ok_hash = 0;
        }
        /* Bulunmayan sorgular */
        const char *missing[3] = {"Malzeme_00000", "OlmayanUrun", "ZZZ_99999"};
        for (int m = 0; m < 3; m++) {
            if (linear_search_stock(d.stocks, d.stock_count, missing[m], NULL) != -1) ok_lin = 0;
            if (binary_search_stock(d.stocks, d.name_sorted_indices, d.stock_count, missing[m], NULL) != -1) ok_bin = 0;
            if (hash_table_search(&d.hash_table, d.stocks, missing[m], NULL) != -1) ok_hash = 0;
        }
        report_test_line(fp, 14, "Linear Search doğruluğu (500+3 sorgu)", ok_lin,
                         "Tüm mevcut ve bulunmayan sorgular doğru", &passed, &total);
        report_test_line(fp, 15, "Binary Search doğruluğu (500+3 sorgu)", ok_bin,
                         "Linear Search ile %100 aynı indeksler", &passed, &total);
        report_test_line(fp, 16, "Hashing doğruluğu ve sondalama testi", ok_hash,
                         "Tüm 500 anahtar ve çakışmalar doğru çözüldü", &passed, &total);
        restaurant_free(&d);
    }

    /* T17-T18: Sıralama algoritmaları (Merge Sort & Quick Sort) */
    {
        RestaurantData d;
        restaurant_init(&d);
        generate_synthetic_stocks(&d, 1000, 99999ULL);

        int *idx_m = (int *)malloc((size_t)d.stock_count * sizeof(int));
        int *idx_q = (int *)malloc((size_t)d.stock_count * sizeof(int));
        fill_sequential_indices(idx_m, d.stock_count);
        fill_sequential_indices(idx_q, d.stock_count);

        SortStats sm, sq;
        merge_sort_stock_indices(d.stocks, idx_m, d.stock_count, SORT_BY_DAYS_THEN_NAME, &sm);
        quick_sort_stock_indices(d.stocks, idx_q, d.stock_count, SORT_BY_DAYS_THEN_NAME, &sq);

        int ok_m = verify_sorted_indices(d.stocks, idx_m, d.stock_count, SORT_BY_DAYS_THEN_NAME);
        int ok_q = verify_sorted_indices(d.stocks, idx_q, d.stock_count, SORT_BY_DAYS_THEN_NAME);
        int identical = 1;
        for (int i = 0; i < d.stock_count; i++) {
            if (idx_m[i] != idx_q[i]) { identical = 0; break; }
        }
        free(idx_m);
        free(idx_q);

        report_test_line(fp, 17, "Merge Sort doğruluğu (1000 kayıt)", ok_m,
                         "days_left artan + isim artan tam doğrulandı", &passed, &total);
        report_test_line(fp, 18, "Quick Sort doğruluğu ve Merge eşitliği", ok_q && identical,
                         "Quick Sort sıralı ve Merge Sort ile birebir aynı", &passed, &total);
        restaurant_free(&d);
    }

    /* T19: 5 farklı sentetik veri kümesinde BT == B&B == Brute Force çapraz doğrulaması */
    {
        int all_match = 1;
        int cases_checked = 0;
        uint64_t seeds[5] = {101ULL, 202ULL, 303ULL, 404ULL, 505ULL};
        for (int s = 0; s < 5; s++) {
            RestaurantData d;
            restaurant_init(&d);
            int rcnt = (s < 3) ? 30 : 60;
            generate_synthetic_restaurant(&d, 40, rcnt, seeds[s]);
            MenuResult bt = optimize_menu_backtracking(&d);
            MenuResult bb = optimize_menu_branch_and_bound(&d);
            MenuResult bf = optimize_menu_bruteforce_verify(&d);
            if (bt.found != bf.found || bb.found != bf.found ||
                bt.total_score != bf.total_score || bb.total_score != bf.total_score) {
                all_match = 0;
            }
            cases_checked++;
            restaurant_free(&d);
        }
        char msg[128];
        snprintf(msg, sizeof(msg), "%d sentetik senaryoda BT == B&B == Kaba Kuvvet", cases_checked);
        report_test_line(fp, 19, "Kesin yöntemler çapraz doğrulaması", all_match, msg, &passed, &total);
    }

    /* T20: CSV hatalı satır/yorum/boşluk dayanıklılık testi */
    {
        const char *tmp_s = "tmp_dirty_stock.csv";
        const char *tmp_r = "tmp_dirty_recipes.csv";
        FILE *fs = fopen(tmp_s, "w");
        FILE *fr = fopen(tmp_r, "w");
        int ok = 0;
        if (fs && fr) {
            fprintf(fs, "# Yorum satiri\n\nMalzeme;Miktar;Gun;Fiyat\n");
            fprintf(fs, "  Domates ; 1000 ; 1 ; 1000 \n");
            fprintf(fs, "HataliSatirEksikAlan;500\n");
            fprintf(fs, "NegatifFiyat;500;1;-100\n");
            fprintf(fs, "Domates;999;2;500\n"); /* mükerrer -> atlanmalı */
            fprintf(fs, "Tavuk;800;2;2000\nPirinc;600;1;1500\n");

            fprintf(fr, "# Tarifler\nTarif;Kat;Malzemeler\n");
            fprintf(fr, "Domates Corbasi;0;Domates=400\n");
            fprintf(fr, "HataliKat;9;Domates=100\n");
            fprintf(fr, "Izgara Tavuk;1;Tavuk=400\n");
            fprintf(fr, "Pilav;2;Pirinc=300\n");
            fclose(fs); fclose(fr);

            RestaurantData d;
            restaurant_init(&d);
            int ls = load_stocks_csv(&d, tmp_s, 0);
            int lr = load_recipes_csv(&d, tmp_r, 0);
            test_finalize_data(&d);
            MenuResult bb = optimize_menu_branch_and_bound(&d);
            ok = ls && lr && d.stock_count == 3 && d.recipe_count == 3 && bb.found;
            restaurant_free(&d);
        } else {
            if (fs) fclose(fs);
            if (fr) fclose(fr);
        }
        remove(tmp_s);
        remove(tmp_r);
        report_test_line(fp, 20, "CSV doğrulama ve hatalı satır güvenliği", ok,
                         "Yorum/mükerrer/bozuk satırlar güvenle atlandı", &passed, &total);
    }

    printf("--------------------------------------------------------------------\n");
    printf("  ÖZET: %d / %d test BAŞARILI.\n", passed, total);
    printf("  Test raporu kaydedildi: %s\n", output_path);
    printf("====================================================================\n");

    if (fp) {
        fprintf(fp, "====================================================================\n");
        fprintf(fp, "ÖZET: %d / %d test BAŞARILI.\n", passed, total);
        fclose(fp);
    }
    return (passed == total);
}

/* ================================================================
 * Performans Deneyi 1: Arama ve Sıralama (100 .. 50.000 stok)
 * Çıktı: performans_arama_siralama.csv
 * ================================================================ */
static inline int run_search_sort_benchmarks(const char *csv_path) {
    FILE *fp = fopen(csv_path, "w");
    if (!fp) {
        fprintf(stderr, "[HATA] Benchmark CSV açılamadı: %s\n", csv_path);
        return 0;
    }

    fprintf(fp, "AltProblem;StokSayisi;Algoritma;SorguSayisi;Tekrar;OrtalamaSure_ms;OrtalamaKarsilastirma;TahminiEkBellek_Byte\n");

    const int sizes[5] = {100, 1000, 5000, 10000, 50000};
    const int QUERY_COUNT = 1000;

    printf("\n====================================================================\n");
    printf("  PERFORMANS DENEYİ 1: ARAMA VE SIRALAMA (100 - 50.000 STOK)\n");
    printf("====================================================================\n");

    for (int si = 0; si < 5; si++) {
        int n = sizes[si];
        RestaurantData d;
        restaurant_init(&d);
        if (!generate_synthetic_stocks(&d, n, 202600ULL + (uint64_t)n)) {
            fclose(fp);
            return 0;
        }

        /* Ön hazırlık süreleri: İsim indeksi (Merge Sort) ve Hash Tablosu */
        SortStats idx_stats;
        double t_hash0 = get_time_ms();
        hash_table_build(&d.hash_table, d.stocks, d.stock_count);
        double t_hash_ms = get_time_ms() - t_hash0;

        restaurant_build_name_index(&d, &idx_stats);

        fprintf(fp, "Hazirlik;%d;IsimIndeksi_MergeSort;0;1;%.6f;%lld;%zu\n",
                n, idx_stats.elapsed_ms, idx_stats.comparisons, idx_stats.estimated_extra_bytes);
        fprintf(fp, "Hazirlik;%d;HashTablosu_Olusturma;0;1;%.6f;%lld;%zu\n",
                n, t_hash_ms, d.hash_table.build_collisions,
                (size_t)d.hash_table.capacity * sizeof(int));

        /* 1000 sabit sorgu (%80 mevcut, %20 bulunamayan) */
        char (*queries)[MAX_NAME_LEN] = (char (*)[MAX_NAME_LEN])malloc((size_t)QUERY_COUNT * MAX_NAME_LEN);
        if (!queries) { restaurant_free(&d); fclose(fp); return 0; }

        RngState qrng;
        rng_seed(&qrng, 77777ULL + (uint64_t)n);
        for (int q = 0; q < QUERY_COUNT; q++) {
            if (q % 5 == 0) {
                snprintf(queries[q], MAX_NAME_LEN, "YokMalzeme_%05d", q);
            } else {
                int pick = rng_range(&qrng, 0, n - 1);
                safe_copy_name(queries[q], MAX_NAME_LEN, d.stocks[pick].name);
            }
        }

        /* Linear Search (1000 sorgu) */
        int lin_rep = (n <= 1000) ? 20 : (n <= 10000 ? 5 : 2);
        long long lin_cmp = 0;
        volatile int sink = 0;
        double t0 = get_time_ms();
        for (int rep = 0; rep < lin_rep; rep++) {
            long long c = 0;
            for (int q = 0; q < QUERY_COUNT; q++) {
                sink += linear_search_stock(d.stocks, d.stock_count, queries[q], &c);
            }
            if (rep == 0) lin_cmp = c;
        }
        double lin_ms = (get_time_ms() - t0) / (double)lin_rep;

        /* Binary Search (1000 sorgu) */
        int bin_rep = 200;
        long long bin_cmp = 0;
        t0 = get_time_ms();
        for (int rep = 0; rep < bin_rep; rep++) {
            long long c = 0;
            for (int q = 0; q < QUERY_COUNT; q++) {
                sink += binary_search_stock(d.stocks, d.name_sorted_indices, d.stock_count, queries[q], &c);
            }
            if (rep == 0) bin_cmp = c;
        }
        double bin_ms = (get_time_ms() - t0) / (double)bin_rep;

        /* Hashing (1000 sorgu) */
        int hash_rep = 200;
        long long hash_cmp = 0;
        t0 = get_time_ms();
        for (int rep = 0; rep < hash_rep; rep++) {
            long long c = 0;
            for (int q = 0; q < QUERY_COUNT; q++) {
                sink += hash_table_search(&d.hash_table, d.stocks, queries[q], &c);
            }
            if (rep == 0) hash_cmp = c;
        }
        double hash_ms = (get_time_ms() - t0) / (double)hash_rep;
        (void)sink;

        fprintf(fp, "Arama;%d;Linear Search;%d;%d;%.6f;%lld;0\n",
                n, QUERY_COUNT, lin_rep, lin_ms, lin_cmp);
        fprintf(fp, "Arama;%d;Binary Search;%d;%d;%.6f;%lld;%zu\n",
                n, QUERY_COUNT, bin_rep, bin_ms, bin_cmp, (size_t)n * sizeof(int));
        fprintf(fp, "Arama;%d;Hashing;%d;%d;%.6f;%lld;%zu\n",
                n, QUERY_COUNT, hash_rep, hash_ms, hash_cmp, (size_t)d.hash_table.capacity * sizeof(int));

        free(queries);

        /* Sıralama Deneyi: Merge Sort vs Quick Sort (aynı başlangıç sırası) */
        int sort_rep = (n <= 1000) ? 50 : (n <= 10000 ? 10 : 5);
        int *idx_buf = (int *)malloc((size_t)n * sizeof(int));
        if (!idx_buf) { restaurant_free(&d); fclose(fp); return 0; }

        double merge_total_ms = 0.0;
        SortStats last_merge;
        memset(&last_merge, 0, sizeof(last_merge));
        for (int rep = 0; rep < sort_rep; rep++) {
            fill_sequential_indices(idx_buf, n);
            merge_sort_stock_indices(d.stocks, idx_buf, n, SORT_BY_DAYS_THEN_NAME, &last_merge);
            merge_total_ms += last_merge.elapsed_ms;
        }
        double merge_avg_ms = merge_total_ms / (double)sort_rep;

        double quick_total_ms = 0.0;
        SortStats last_quick;
        memset(&last_quick, 0, sizeof(last_quick));
        for (int rep = 0; rep < sort_rep; rep++) {
            fill_sequential_indices(idx_buf, n);
            quick_sort_stock_indices(d.stocks, idx_buf, n, SORT_BY_DAYS_THEN_NAME, &last_quick);
            quick_total_ms += last_quick.elapsed_ms;
        }
        double quick_avg_ms = quick_total_ms / (double)sort_rep;

        free(idx_buf);

        fprintf(fp, "Siralama;%d;Merge Sort;0;%d;%.6f;%lld;%zu\n",
                n, sort_rep, merge_avg_ms, last_merge.comparisons, last_merge.estimated_extra_bytes);
        fprintf(fp, "Siralama;%d;Quick Sort;0;%d;%.6f;%lld;%zu\n",
                n, sort_rep, quick_avg_ms, last_quick.comparisons, last_quick.estimated_extra_bytes);

        printf("  n=%-5d | Arama(1000): Linear=%7.3f ms, Binary=%6.4f ms, Hash=%6.4f ms\n",
               n, lin_ms, bin_ms, hash_ms);
        printf("          | Sıralama   : Merge=%7.4f ms (%zu B), Quick=%7.4f ms (%zu B)\n",
               merge_avg_ms, last_merge.estimated_extra_bytes,
               quick_avg_ms, last_quick.estimated_extra_bytes);

        restaurant_free(&d);
    }

    fclose(fp);
    printf("  CSV kaydedildi: %s\n", csv_path);
    return 1;
}

/* ================================================================
 * Performans Deneyi 2: Menü Optimizasyonu (30 .. 600 tarif & değişen stok)
 * Çıktı: performans_menu.csv
 * ================================================================ */
static inline void write_menu_bench_row(FILE *fp,
                                        const char *scenario,
                                        int stock_count,
                                        int recipe_count,
                                        const char *algo_name,
                                        const MenuResult *optimal,
                                        const MenuResult *res,
                                        double avg_ms,
                                        int repeats) {
    double dev = 0.0;
    int dev_ok = calculate_optimal_deviation(optimal, res, &dev);
    char dev_buf[32];
    if (dev_ok) {
        snprintf(dev_buf, sizeof(dev_buf), "%.4f", dev);
    } else if (!optimal->found && !res->found) {
        snprintf(dev_buf, sizeof(dev_buf), "0.0000");
    } else {
        snprintf(dev_buf, sizeof(dev_buf), "NA");
    }

    fprintf(fp, "%s;%d;%d;%s;%d;%d;%.2f;%s;%.6f;%lld;%lld;%zu\n",
            scenario, stock_count, recipe_count, algo_name, repeats,
            res->found, score_to_tl(res->total_score), dev_buf,
            avg_ms, res->checked_recipes, res->pruned_branches,
            res->estimated_extra_bytes);
}

static inline void run_single_menu_scenario(FILE *fp,
                                            const char *label,
                                            const RestaurantData *d,
                                            int fast_rep,
                                            int bt_rep) {
    OptContext ctx;
    if (!opt_context_init(&ctx, d)) return;

    MenuResult g_res = menu_result_empty();
    double t0 = get_time_ms();
    for (int i = 0; i < fast_rep; i++) g_res = optimize_menu_greedy_ctx(d, &ctx);
    double g_ms = (get_time_ms() - t0) / (double)fast_rep;

    MenuResult bt_res = menu_result_empty();
    t0 = get_time_ms();
    for (int i = 0; i < bt_rep; i++) bt_res = optimize_menu_backtracking_ctx(d, &ctx);
    double bt_ms = (get_time_ms() - t0) / (double)bt_rep;

    MenuResult bb_res = menu_result_empty();
    t0 = get_time_ms();
    for (int i = 0; i < fast_rep; i++) bb_res = optimize_menu_branch_and_bound_ctx(d, &ctx);
    double bb_ms = (get_time_ms() - t0) / (double)fast_rep;

    write_menu_bench_row(fp, label, d->stock_count, d->recipe_count, "Greedy",
                         &bb_res, &g_res, g_ms, fast_rep);
    write_menu_bench_row(fp, label, d->stock_count, d->recipe_count, "Backtracking",
                         &bb_res, &bt_res, bt_ms, bt_rep);
    write_menu_bench_row(fp, label, d->stock_count, d->recipe_count, "Branch and Bound",
                         &bb_res, &bb_res, bb_ms, fast_rep);

    double dev = 0.0;
    int dev_ok = calculate_optimal_deviation(&bb_res, &g_res, &dev);
    printf("  %-18s | n=%-4d m=%-3d | Greedy=%7.4f ms (%.2f TL, sapma=%s) | BT=%8.4f ms | B&B=%7.4f ms (budama=%lld)\n",
           label, d->stock_count, d->recipe_count,
           g_ms, score_to_tl(g_res.total_score),
           dev_ok ? (dev > 0.0001 ? "VAR" : "0%") : "YOK",
           bt_ms, bb_ms, bb_res.pruned_branches);

    opt_context_free(&ctx);
}

static inline int run_menu_benchmarks(const char *data_dir, const char *csv_path) {
    FILE *fp = fopen(csv_path, "w");
    if (!fp) {
        fprintf(stderr, "[HATA] Menü benchmark CSV açılamadı: %s\n", csv_path);
        return 0;
    }

    fprintf(fp, "Senaryo;StokSayisi;TarifSayisi;Algoritma;Tekrar;GecerliMenu;Puan_TL;OptimalSapma_Yuzde;OrtalamaSure_ms;IncelenenTarif;BudananDal;TahminiEkBellek_Byte\n");

    printf("\n====================================================================\n");
    printf("  PERFORMANS DENEYİ 2: MENÜ OPTİMİZASYONU (GREEDY vs BT vs B&B)\n");
    printf("====================================================================\n");

    /* 0) Örnek lokanta CSV verisi */
    {
        char sp[512], rp[512];
        snprintf(sp, sizeof(sp), "%s/stock.csv", data_dir);
        snprintf(rp, sizeof(rp), "%s/recipes.csv", data_dir);
        RestaurantData d;
        restaurant_init(&d);
        if (load_stocks_csv(&d, sp, 0) && load_recipes_csv(&d, rp, 0)) {
            test_finalize_data(&d);
            run_single_menu_scenario(fp, "OrnekLokanta", &d, 500, 200);
        }
        restaurant_free(&d);
    }

    /* 1) Değişen tarif sayıları (100 sabit stok): 30, 99, 300, 600 */
    const int recipe_sizes[4] = {30, 99, 300, 600};
    for (int i = 0; i < 4; i++) {
        int m = recipe_sizes[i];
        RestaurantData d;
        restaurant_init(&d);
        if (generate_synthetic_restaurant(&d, 100, m, 31700ULL + (uint64_t)m)) {
            char label[32];
            snprintf(label, sizeof(label), "TarifOlcek_%d", m);
            int fast_rep = (m <= 99) ? 200 : 50;
            int bt_rep   = (m <= 99) ? 50 : (m <= 300 ? 5 : 2);
            run_single_menu_scenario(fp, label, &d, fast_rep, bt_rep);
        }
        restaurant_free(&d);
    }

    /* 2) Sabit 99 tarif, değişen stok sayıları: 50, 200, 1000, 5000 */
    const int stock_sizes[4] = {50, 200, 1000, 5000};
    for (int i = 0; i < 4; i++) {
        int n = stock_sizes[i];
        RestaurantData d;
        restaurant_init(&d);
        if (generate_synthetic_restaurant(&d, n, 99, 41700ULL + (uint64_t)n)) {
            char label[32];
            snprintf(label, sizeof(label), "StokOlcek_%d", n);
            run_single_menu_scenario(fp, label, &d, 100, 20);
        }
        restaurant_free(&d);
    }

    fclose(fp);
    printf("  CSV kaydedildi: %s\n", csv_path);
    return 1;
}

#endif /* ALGORITMA_LOKANTA_EXPERIMENTS_H */
