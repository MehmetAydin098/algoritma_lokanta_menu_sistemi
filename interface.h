#ifndef ALGORITMA_LOKANTA_INTERFACE_H
#define ALGORITMA_LOKANTA_INTERFACE_H

#include "models.h"
#include "search_sort.h"
#include "optimization.h"
#include "experiments.h"

/* ================================================================
 * Konsol Yardımcıları
 * ================================================================ */
static inline void read_line_stdin(char *buf, size_t size) {
    if (!fgets(buf, (int)size, stdin)) {
        buf[0] = '\0';
        return;
    }
    trim_whitespace(buf);
}

static inline void print_header_banner(const RestaurantData *data) {
    printf("\n====================================================================\n");
    printf("  BMT317 - AKILLI LOKANTA MENÜ OPTİMİZASYON SİSTEMİ (8 ALGORİTMA)\n");
    printf("  Stok: %d kayıt | Tarif: %d kayıt | Öncelik Eşiği: 0..%d gün\n",
           data->stock_count, data->recipe_count, data->priority_threshold);
    printf("====================================================================\n");
}

/* ================================================================
 * 1. Stokları Listele
 * ================================================================ */
static inline void ui_list_stocks(const RestaurantData *data, const int *order_indices) {
    printf("\n%-4s | %-22s | %10s | %9s | %11s | %-14s\n",
           "No", "Malzeme Adı", "Miktar (g)", "Kalan Gün", "Fiyat TL/kg", "Durum");
    printf("-----+------------------------+------------+-----------+-------------+----------------\n");

    int limit = data->stock_count;
    int show_count = (limit > 50) ? 50 : limit;
    for (int i = 0; i < show_count; i++) {
        int idx = order_indices ? order_indices[i] : i;
        const Stock *st = &data->stocks[idx];
        const char *status;
        if (st->days_left < 0) {
            status = "SÜRESİ GEÇMİŞ";
        } else if (st->days_left <= data->priority_threshold) {
            status = "ÖNCELİKLİ";
        } else {
            status = "Normal";
        }
        printf("%-4d | %-22s | %10d | %9d | %11.2f | %-14s\n",
               idx, st->name, st->quantity_g, st->days_left,
               (double)st->price_kurus_per_kg / 100.0, status);
    }
    if (limit > show_count) {
        printf("... (%d kayıt daha mevcut; ilk %d kayıt gösterildi)\n", limit - show_count, show_count);
    }
}

/* ================================================================
 * 2. Tarifleri Listele (Puanları ve Yapılabilirlik Durumlarıyla)
 * ================================================================ */
static inline void ui_list_recipes(const RestaurantData *data) {
    OptContext ctx;
    if (!opt_context_init(&ctx, data)) return;

    printf("\n%-3s | %-24s | %-10s | %10s | %-11s | Malzemeler\n",
           "No", "Tarif Adı", "Kategori", "Puan (TL)", "Tekli Durum");
    printf("----+--------------------------+------------+------------+-------------+----------------------------\n");

    for (int r = 0; r < data->recipe_count; r++) {
        const Recipe *rec = &data->recipes[r];
        printf("%-3d | %-24s | %-10s | %10.2f | %-11s | ",
               r, rec->name, category_name_tr(rec->category),
               score_to_tl(ctx.recipe_scores[r]),
               ctx.recipe_feasible[r] ? "Yapılabilir" : "Yetersiz");
        for (int k = 0; k < rec->ingredient_count; k++) {
            printf("%s=%dg%s", rec->ingredients[k].raw_name,
                   rec->ingredients[k].required_g,
                   (k + 1 < rec->ingredient_count) ? ", " : "");
        }
        printf("\n");
    }

    opt_context_free(&ctx);
}

/* ================================================================
 * 3. Malzeme Arama Karşılaştırması (Linear vs Binary vs Hashing)
 * ================================================================ */
static inline void ui_search_ingredient(RestaurantData *data) {
    if (data->stock_count <= 0) {
        printf("\n[UYARI] Yüklü stok kaydı yok.\n");
        return;
    }
    if (!data->name_index_ready) {
        restaurant_build_name_index(data, NULL);
    }

    char query[MAX_NAME_LEN];
    printf("\nAranacak malzeme adını girin (ör. Domates): ");
    read_line_stdin(query, sizeof(query));
    if (query[0] == '\0') return;

    SearchResult r_lin  = run_linear_search(data, query);
    SearchResult r_bin  = run_binary_search(data, query);
    SearchResult r_hash = run_hash_search(data, query);

    printf("\nAranan Malzeme: \"%s\"\n", query);
    if (r_hash.found_index >= 0) {
        const Stock *st = &data->stocks[r_hash.found_index];
        printf("  BULUNDU -> İndeks: %d | Miktar: %d g | Kalan Gün: %d | Fiyat: %.2f TL/kg\n",
               r_hash.found_index, st->quantity_g, st->days_left,
               (double)st->price_kurus_per_kg / 100.0);
    } else {
        printf("  BULUNAMADI -> \"%s\" stok kayıtlarında yer almıyor.\n", query);
    }

    printf("\n%-16s | %-8s | %14s | %12s | %14s\n",
           "Algoritma", "Sonuç", "Karşılaştırma", "Süre (ms)", "Ek Bellek (B)");
    printf("-----------------+----------+----------------+--------------+----------------\n");
    printf("%-16s | %-8d | %14lld | %12.6f | %14zu\n",
           "Linear Search", r_lin.found_index, r_lin.comparisons, r_lin.elapsed_ms, r_lin.estimated_extra_bytes);
    printf("%-16s | %-8d | %14lld | %12.6f | %14zu\n",
           "Binary Search", r_bin.found_index, r_bin.comparisons, r_bin.elapsed_ms, r_bin.estimated_extra_bytes);
    printf("%-16s | %-8d | %14lld | %12.6f | %14zu\n",
           "Hashing", r_hash.found_index, r_hash.comparisons, r_hash.elapsed_ms, r_hash.estimated_extra_bytes);
}

/* ================================================================
 * 4. Stok Sıralama Karşılaştırması (Merge Sort vs Quick Sort)
 * ================================================================ */
static inline void ui_sort_stocks(const RestaurantData *data) {
    if (data->stock_count <= 0) {
        printf("\n[UYARI] Yüklü stok kaydı yok.\n");
        return;
    }

    int n = data->stock_count;
    int *idx_merge = (int *)malloc((size_t)n * sizeof(int));
    int *idx_quick = (int *)malloc((size_t)n * sizeof(int));
    if (!idx_merge || !idx_quick) {
        free(idx_merge);
        free(idx_quick);
        return;
    }

    fill_sequential_indices(idx_merge, n);
    fill_sequential_indices(idx_quick, n);

    SortStats sm, sq;
    merge_sort_stock_indices(data->stocks, idx_merge, n, SORT_BY_DAYS_THEN_NAME, &sm);
    quick_sort_stock_indices(data->stocks, idx_quick, n, SORT_BY_DAYS_THEN_NAME, &sq);

    int ok_m = verify_sorted_indices(data->stocks, idx_merge, n, SORT_BY_DAYS_THEN_NAME);
    int ok_q = verify_sorted_indices(data->stocks, idx_quick, n, SORT_BY_DAYS_THEN_NAME);

    printf("\nStok Sıralama (Kalan gün artan, eşitlikte ad artan — orijinal dizi korunur):\n");
    printf("%-14s | %-8s | %14s | %10s | %12s | %14s\n",
           "Algoritma", "Doğru mu", "Karşılaştırma", "Max Yığın", "Süre (ms)", "Ek Bellek (B)");
    printf("---------------+----------+----------------+------------+--------------+----------------\n");
    printf("%-14s | %-8s | %14lld | %10d | %12.6f | %14zu\n",
           "Merge Sort", ok_m ? "EVET" : "HAYIR", sm.comparisons, sm.max_recursion_depth,
           sm.elapsed_ms, sm.estimated_extra_bytes);
    printf("%-14s | %-8s | %14lld | %10d | %12.6f | %14zu\n",
           "Quick Sort", ok_q ? "EVET" : "HAYIR", sq.comparisons, sq.max_recursion_depth,
           sq.elapsed_ms, sq.estimated_extra_bytes);

    ui_list_stocks(data, idx_merge);

    free(idx_merge);
    free(idx_quick);
}

/* ================================================================
 * 5. Menü Optimizasyonu Karşılaştırması (Greedy vs BT vs B&B)
 * ================================================================ */
static inline void print_menu_choice(const RestaurantData *data,
                                     const char *algo_name,
                                     const MenuResult *res,
                                     const MenuResult *optimal) {
    printf("\n[%s]\n", algo_name);
    if (!res->found) {
        printf("  Sonuç      : Geçerli 3 yemekli menü BULUNAMADI.\n");
    } else {
        printf("  Çorba      : %s\n", data->recipes[res->selected[CAT_SOUP]].name);
        printf("  Ana Yemek  : %s\n", data->recipes[res->selected[CAT_MAIN]].name);
        printf("  Yan Yemek  : %s\n", data->recipes[res->selected[CAT_SIDE]].name);
        printf("  Değer (TL) : %.2f TL (%lld tamsayı puan)\n",
               score_to_tl(res->total_score), (long long)res->total_score);
        double dev = 0.0;
        if (calculate_optimal_deviation(optimal, res, &dev)) {
            printf("  Sapma      : %%%.2f (optimal çözüme göre)\n", dev);
        }
    }
    printf("  İstatistik : Süre=%.6f ms | İncelenen=%lld | Budanan=%lld | Ek Bellek=%zu B\n",
           res->elapsed_ms, res->checked_recipes, res->pruned_branches, res->estimated_extra_bytes);
}

static inline void ui_optimize_menu(const RestaurantData *data) {
    if (data->stock_count <= 0 || data->recipe_count <= 0) {
        printf("\n[UYARI] Önce stok ve tarif verileri yüklenmelidir.\n");
        return;
    }

    MenuResult r_greedy = optimize_menu_greedy(data);
    MenuResult r_bt     = optimize_menu_backtracking(data);
    MenuResult r_bb     = optimize_menu_branch_and_bound(data);

    printf("\n====================================================================\n");
    printf("  GÜNLÜK MENÜ OPTİMİZASYONU KARŞILAŞTIRMASI (Öncelik Eşiği: 0..%d gün)\n",
           data->priority_threshold);
    printf("====================================================================\n");

    print_menu_choice(data, "Greedy (Açgözlü - Yaklaşık)", &r_greedy, &r_bb);
    print_menu_choice(data, "Backtracking (Geri İzleme - Kesin)", &r_bt, &r_bb);
    print_menu_choice(data, "Branch and Bound (Dal ve Sınır - Kesin)", &r_bb, &r_bb);

    if (r_bb.found && r_greedy.found && r_greedy.total_score < r_bb.total_score) {
        double dev = 0.0;
        calculate_optimal_deviation(&r_bb, &r_greedy, &dev);
        printf("\n  [ANALİZ] Ortak stok çakışması nedeniyle Greedy optimalden %%%.2f (%.2f TL) daha düşük kaldı.\n",
               dev, score_to_tl(r_bb.total_score - r_greedy.total_score));
    } else if (r_bb.found && !r_greedy.found) {
        printf("\n  [ANALİZ] Greedy yerel seçimi nedeniyle stok tüketti ve tam menü bulamadı; kesin yöntemler buldu.\n");
    }
}

/* ================================================================
 * 10. Algoritma Karmaşıklık ve Tasarım Özeti
 * ================================================================ */
static inline void ui_print_algorithm_summary(void) {
    printf("\n================================================================================\n");
    printf("  KULLANILAN 8 ALGORİTMA VE BIG-O KARMAŞIKLIK ÖZETİ\n");
    printf("================================================================================\n");
    printf("  %-18s | %-14s | %-26s | %-14s\n", "Algoritma", "Yaklaşım", "Zaman Karmaşıklığı", "Ek Bellek");
    printf("  -------------------+----------------+----------------------------+---------------\n");
    printf("  %-18s | %-14s | %-26s | %-14s\n", "Linear Search",    "Doğrusal",       "O(n)",                     "O(1)");
    printf("  %-18s | %-14s | %-26s | %-14s\n", "Binary Search",    "Böl ve Yönet",   "O(log n)",                 "O(1)*");
    printf("  %-18s | %-14s | %-26s | %-14s\n", "Hashing",          "Hash Tablosu",   "Ort. O(1), Kötü O(n)",     "O(n)");
    printf("  %-18s | %-14s | %-26s | %-14s\n", "Merge Sort",       "Böl ve Yönet",   "Her durumda O(n log n)",   "O(n)");
    printf("  %-18s | %-14s | %-26s | %-14s\n", "Quick Sort",       "Böl ve Yönet",   "Ort. O(n log n), O(n^2)",  "O(log n) yığın");
    printf("  %-18s | %-14s | %-26s | %-14s\n", "Greedy",           "Açgözlü",        "O(n + m*k)",               "O(n)");
    printf("  %-18s | %-14s | %-26s | %-14s\n", "Backtracking",     "Geri İzleme",    "O(n + k(a+ab+abc))",       "O(n) + 3 sv.");
    printf("  %-18s | %-14s | %-26s | %-14s\n", "Branch and Bound", "Dal ve Sınır",   "En kötü O(n+m log m+m^3)", "O(n + m)");
    printf("--------------------------------------------------------------------------------\n");
    printf("  * Binary Search için O(n) isim indeksi Merge Sort ile O(n log n) sürede hazırlanır.\n");
    printf("================================================================================\n");
}

/* ================================================================
 * Ana Etkileşimli Konsol Döngüsü
 * ================================================================ */
static inline void run_interactive_console(RestaurantData *data,
                                           const char *data_dir,
                                           const char *out_dir) {
    char input[64];
    for (;;) {
        print_header_banner(data);
        printf("  1. Stok listesini görüntüle\n");
        printf("  2. Tarif listesini ve puanlarını görüntüle\n");
        printf("  3. Malzeme ara (Linear / Binary / Hashing karşılaştır)\n");
        printf("  4. Stokları sırala (Merge Sort / Quick Sort karşılaştır)\n");
        printf("  5. Günlük menü optimizasyonu çalıştır (Greedy / Backtracking / B&B)\n");
        printf("  6. Öncelik eşiğini değiştir (gün)\n");
        printf("  7. Farklı CSV veri dosyaları yükle\n");
        printf("  8. Tüm doğruluk testlerini çalıştır (test_sonuclari.txt)\n");
        printf("  9. Tüm performans deneylerini çalıştır (performans_*.csv)\n");
        printf(" 10. Algoritma karmaşıklık ve tasarım özeti\n");
        printf("  0. Çıkış\n");
        printf("--------------------------------------------------------------------\n");
        printf("Seçiminiz: ");

        read_line_stdin(input, sizeof(input));
        int choice = -1;
        if (!parse_strict_int(input, &choice)) {
            printf("[UYARI] Geçerli bir sayı girin.\n");
            continue;
        }

        if (choice == 0) {
            printf("Programdan çıkılıyor. İyi çalışmalar!\n");
            break;
        } else if (choice == 1) {
            ui_list_stocks(data, NULL);
        } else if (choice == 2) {
            ui_list_recipes(data);
        } else if (choice == 3) {
            ui_search_ingredient(data);
        } else if (choice == 4) {
            ui_sort_stocks(data);
        } else if (choice == 5) {
            ui_optimize_menu(data);
        } else if (choice == 6) {
            printf("Yeni öncelik eşiği (0 veya pozitif gün sayısı): ");
            read_line_stdin(input, sizeof(input));
            int thr = 0;
            if (parse_strict_int(input, &thr) && thr >= 0) {
                data->priority_threshold = thr;
                printf("[BİLGİ] Öncelik eşiği 0..%d gün olarak güncellendi.\n", thr);
            } else {
                printf("[UYARI] Geçersiz değer. 0 veya pozitif tamsayı girin.\n");
            }
        } else if (choice == 7) {
            char sp[256], rp[256];
            printf("Stok CSV yolu (ör. %s/stock.csv): ", data_dir);
            read_line_stdin(sp, sizeof(sp));
            printf("Tarif CSV yolu (ör. %s/recipes.csv): ", data_dir);
            read_line_stdin(rp, sizeof(rp));
            RestaurantData next;
            restaurant_init(&next);
            next.priority_threshold = data->priority_threshold;
            if (load_stocks_csv(&next, sp, 1) && load_recipes_csv(&next, rp, 1)) {
                hash_table_build(&next.hash_table, next.stocks, next.stock_count);
                restaurant_resolve_recipes(&next);
                restaurant_build_name_index(&next, NULL);
                restaurant_free(data);
                *data = next;
                printf("[BİLGİ] Yeni veri başarıyla yüklendi (%d stok, %d tarif).\n",
                       data->stock_count, data->recipe_count);
            } else {
                restaurant_free(&next);
                printf("[HATA] Yeni dosyalar yüklenemedi, mevcut veri korundu.\n");
            }
        } else if (choice == 8) {
            char out_path[512];
            snprintf(out_path, sizeof(out_path), "%s/test_sonuclari.txt", out_dir);
            run_all_tests(data_dir, out_path);
        } else if (choice == 9) {
            char ss_path[512], menu_path[512];
            snprintf(ss_path, sizeof(ss_path), "%s/performans_arama_siralama.csv", out_dir);
            snprintf(menu_path, sizeof(menu_path), "%s/performans_menu.csv", out_dir);
            run_search_sort_benchmarks(ss_path);
            run_menu_benchmarks(data_dir, menu_path);
        } else if (choice == 10) {
            ui_print_algorithm_summary();
        } else {
            printf("[UYARI] 0 ile 10 arasında bir seçim yapın.\n");
        }
    }
}

#endif /* ALGORITMA_LOKANTA_INTERFACE_H */
