#ifndef ALGORITMA_LOKANTA_OPTIMIZATION_H
#define ALGORITMA_LOKANTA_OPTIMIZATION_H

#include "models.h"

/* ================================================================
 * Ortak Optimizasyon Bağlamı
 * Her algoritma orijinal stoklara dokunmadan kendi geçici stok kopyasını
 * kullanır. Süresi geçmiş (days_left < 0) stoklar 0 kabul edilir.
 * ================================================================ */
typedef struct {
    int *initial_usable_stock;          /* n boyutlu: days_left >= 0 ise quantity_g, değilse 0 */
    int64_t *recipe_scores;             /* m boyutlu: öncelikli malzemelerin tamsayı puanı */
    unsigned char *recipe_feasible;     /* m boyutlu: tek başına başlangıç stokuyla yapılabilir mi */
    int *cat_recipes[NUM_CATEGORIES];   /* Her kategorideki tarif indeksleri */
    int cat_counts[NUM_CATEGORIES];     /* Her kategorideki tarif sayısı */
    int stock_count;
    int recipe_count;
} OptContext;

static inline void opt_context_free(OptContext *ctx) {
    if (!ctx) return;
    free(ctx->initial_usable_stock);
    free(ctx->recipe_scores);
    free(ctx->recipe_feasible);
    for (int c = 0; c < NUM_CATEGORIES; c++) {
        free(ctx->cat_recipes[c]);
    }
    memset(ctx, 0, sizeof(*ctx));
}

static inline int64_t calculate_recipe_score(const RestaurantData *data, const Recipe *rec) {
    if (!rec->valid_ingredients) return 0;
    int64_t score = 0;
    for (int i = 0; i < rec->ingredient_count; i++) {
        int sidx = rec->ingredients[i].stock_index;
        if (sidx < 0 || sidx >= data->stock_count) return 0;
        const Stock *st = &data->stocks[sidx];
        /* 0 <= days_left <= priority_threshold ise malzeme önceliklidir */
        if (st->days_left >= 0 && st->days_left <= data->priority_threshold) {
            score += (int64_t)rec->ingredients[i].required_g * (int64_t)st->price_kurus_per_kg;
        }
    }
    return score;
}

static inline int recipe_can_be_made(const Recipe *rec, const int *rem_stock) {
    if (!rec->valid_ingredients || rec->ingredient_count <= 0) return 0;
    for (int i = 0; i < rec->ingredient_count; i++) {
        int sidx = rec->ingredients[i].stock_index;
        if (sidx < 0 || rem_stock[sidx] < rec->ingredients[i].required_g) {
            return 0;
        }
    }
    return 1;
}

static inline void recipe_apply_stock(const Recipe *rec, int *rem_stock) {
    for (int i = 0; i < rec->ingredient_count; i++) {
        rem_stock[rec->ingredients[i].stock_index] -= rec->ingredients[i].required_g;
    }
}

static inline void recipe_undo_stock(const Recipe *rec, int *rem_stock) {
    for (int i = 0; i < rec->ingredient_count; i++) {
        rem_stock[rec->ingredients[i].stock_index] += rec->ingredients[i].required_g;
    }
}

static inline int opt_context_init(OptContext *ctx, const RestaurantData *data) {
    memset(ctx, 0, sizeof(*ctx));
    ctx->stock_count = data->stock_count;
    ctx->recipe_count = data->recipe_count;

    if (data->stock_count > 0) {
        ctx->initial_usable_stock = (int *)malloc((size_t)data->stock_count * sizeof(int));
        if (!ctx->initial_usable_stock) goto fail;
        for (int i = 0; i < data->stock_count; i++) {
            ctx->initial_usable_stock[i] =
                (data->stocks[i].days_left >= 0) ? data->stocks[i].quantity_g : 0;
        }
    }

    if (data->recipe_count > 0) {
        ctx->recipe_scores = (int64_t *)calloc((size_t)data->recipe_count, sizeof(int64_t));
        ctx->recipe_feasible = (unsigned char *)calloc((size_t)data->recipe_count, sizeof(unsigned char));
        if (!ctx->recipe_scores || !ctx->recipe_feasible) goto fail;

        for (int r = 0; r < data->recipe_count; r++) {
            const Recipe *rec = &data->recipes[r];
            if (rec->category >= 0 && rec->category < NUM_CATEGORIES) {
                ctx->cat_counts[rec->category]++;
            }
            if (ctx->initial_usable_stock && recipe_can_be_made(rec, ctx->initial_usable_stock)) {
                ctx->recipe_feasible[r] = 1;
                ctx->recipe_scores[r] = calculate_recipe_score(data, rec);
            } else {
                ctx->recipe_feasible[r] = 0;
                ctx->recipe_scores[r] = 0;
            }
        }

        int pos[NUM_CATEGORIES] = {0, 0, 0};
        for (int c = 0; c < NUM_CATEGORIES; c++) {
            if (ctx->cat_counts[c] > 0) {
                ctx->cat_recipes[c] = (int *)malloc((size_t)ctx->cat_counts[c] * sizeof(int));
                if (!ctx->cat_recipes[c]) goto fail;
            }
        }
        for (int r = 0; r < data->recipe_count; r++) {
            int c = data->recipes[r].category;
            if (c >= 0 && c < NUM_CATEGORIES) {
                ctx->cat_recipes[c][pos[c]++] = r;
            }
        }
    }
    return 1;

fail:
    opt_context_free(ctx);
    return 0;
}

static inline MenuResult menu_result_empty(void) {
    MenuResult res;
    memset(&res, 0, sizeof(res));
    for (int c = 0; c < NUM_CATEGORIES; c++) {
        res.selected[c] = -1;
    }
    return res;
}

/* ================================================================
 * Algoritma #6: Greedy (Açgözlü Yaklaşım)
 * Çorba -> Ana Yemek -> Yan Yemek sırasıyla her kategoride kalan stokla
 * yapılabilen en yüksek puanlı tarifi seçer.
 * Zaman: O(n + m*k), Ek Bellek: O(n)
 * ================================================================ */
static inline MenuResult optimize_menu_greedy_ctx(const RestaurantData *data,
                                                  const OptContext *ctx) {
    MenuResult res = menu_result_empty();
    double t0 = get_time_ms();

    if (ctx->stock_count <= 0 || ctx->recipe_count <= 0) {
        res.elapsed_ms = get_time_ms() - t0;
        return res;
    }

    int *rem_stock = (int *)malloc((size_t)ctx->stock_count * sizeof(int));
    if (!rem_stock) {
        res.elapsed_ms = get_time_ms() - t0;
        return res;
    }
    memcpy(rem_stock, ctx->initial_usable_stock, (size_t)ctx->stock_count * sizeof(int));

    int64_t total_score = 0;
    int all_found = 1;

    for (int c = 0; c < NUM_CATEGORIES; c++) {
        int best_r = -1;
        int64_t best_score = -1;

        for (int i = 0; i < ctx->cat_counts[c]; i++) {
            int r = ctx->cat_recipes[c][i];
            res.checked_recipes++;
            if (!ctx->recipe_feasible[r]) continue;
            if (recipe_can_be_made(&data->recipes[r], rem_stock)) {
                int64_t sc = ctx->recipe_scores[r];
                if (best_r == -1 || sc > best_score) {
                    best_r = r;
                    best_score = sc;
                }
            }
        }

        if (best_r == -1) {
            all_found = 0;
            break;
        }
        res.selected[c] = best_r;
        total_score += best_score;
        recipe_apply_stock(&data->recipes[best_r], rem_stock);
    }

    free(rem_stock);

    if (all_found) {
        res.found = 1;
        res.total_score = total_score;
    } else {
        for (int c = 0; c < NUM_CATEGORIES; c++) res.selected[c] = -1;
        res.found = 0;
        res.total_score = 0;
    }

    res.elapsed_ms = get_time_ms() - t0;
    res.estimated_extra_bytes = (size_t)ctx->stock_count * sizeof(int);
    return res;
}

static inline MenuResult optimize_menu_greedy(const RestaurantData *data) {
    OptContext ctx;
    if (!opt_context_init(&ctx, data)) return menu_result_empty();
    MenuResult res = optimize_menu_greedy_ctx(data, &ctx);
    opt_context_free(&ctx);
    return res;
}

/* ================================================================
 * Algoritma #7: Backtracking (Geri İzleme - Kesin Optimal)
 * Tüm geçerli (Çorba, Ana Yemek, Yan Yemek) kombinasyonlarını stok
 * yetersizliği durumunda dalı keserek ve dönüşte stoku geri yükleyerek arar.
 * Zaman: O(n + k*(a + a*b + a*b*c)), Ek Bellek: O(n) + 3 seviye yığın
 * ================================================================ */
static void bt_search_rec(const RestaurantData *data,
                          const OptContext *ctx,
                          int cat,
                          int *rem_stock,
                          int current_sel[NUM_CATEGORIES],
                          int64_t current_score,
                          MenuResult *best) {
    if (cat == NUM_CATEGORIES) {
        if (!best->found || current_score > best->total_score) {
            best->found = 1;
            best->total_score = current_score;
            for (int c = 0; c < NUM_CATEGORIES; c++) {
                best->selected[c] = current_sel[c];
            }
        }
        return;
    }

    int count = ctx->cat_counts[cat];
    const int *list = ctx->cat_recipes[cat];
    for (int i = 0; i < count; i++) {
        int r = list[i];
        best->checked_recipes++;
        if (!ctx->recipe_feasible[r]) continue;

        const Recipe *rec = &data->recipes[r];
        if (recipe_can_be_made(rec, rem_stock)) {
            recipe_apply_stock(rec, rem_stock);
            current_sel[cat] = r;
            bt_search_rec(data, ctx, cat + 1, rem_stock, current_sel,
                          current_score + ctx->recipe_scores[r], best);
            recipe_undo_stock(rec, rem_stock);
        }
    }
}

static inline MenuResult optimize_menu_backtracking_ctx(const RestaurantData *data,
                                                        const OptContext *ctx) {
    MenuResult res = menu_result_empty();
    double t0 = get_time_ms();

    if (ctx->stock_count <= 0 || ctx->recipe_count <= 0) {
        res.elapsed_ms = get_time_ms() - t0;
        return res;
    }

    int *rem_stock = (int *)malloc((size_t)ctx->stock_count * sizeof(int));
    if (!rem_stock) {
        res.elapsed_ms = get_time_ms() - t0;
        return res;
    }
    memcpy(rem_stock, ctx->initial_usable_stock, (size_t)ctx->stock_count * sizeof(int));

    int current_sel[NUM_CATEGORIES] = {-1, -1, -1};
    bt_search_rec(data, ctx, 0, rem_stock, current_sel, 0, &res);

    free(rem_stock);
    res.elapsed_ms = get_time_ms() - t0;
    res.estimated_extra_bytes = (size_t)ctx->stock_count * sizeof(int) +
                                (size_t)NUM_CATEGORIES * sizeof(int);
    return res;
}

static inline MenuResult optimize_menu_backtracking(const RestaurantData *data) {
    OptContext ctx;
    if (!opt_context_init(&ctx, data)) return menu_result_empty();
    MenuResult res = optimize_menu_backtracking_ctx(data, &ctx);
    opt_context_free(&ctx);
    return res;
}

/* ================================================================
 * Algoritma #8: Branch and Bound (Dal ve Sınır - Kesin Optimal)
 * 1) Her kategorideki yapılabilir tarifleri puana göre azalan sıralar
 *    (kendi Merge Sort uygulamamız ile; qsort kullanılmaz).
 * 2) Greedy ile geçerli başlangıç alt sınırı (incumbent) arar.
 * 3) Kalan kategorilerin bireysel en yüksek puanlarının toplamı ile
 *    kabul edilebilir (admissible) üst sınır hesaplar.
 * 4) current_score + score(r) + suffix_ub[cat+1] <= best_score ise
 *    ilgili dalı ve (azalan sıralı olduğu için) kategorideki kalan tüm
 *    daha düşük puanlı tarifleri budar.
 * ================================================================ */
static void merge_sort_recipes_desc_rec(const int64_t *scores,
                                        int *arr,
                                        int *temp,
                                        int left,
                                        int right) {
    if (left >= right) return;
    int mid = left + (right - left) / 2;
    merge_sort_recipes_desc_rec(scores, arr, temp, left, mid);
    merge_sort_recipes_desc_rec(scores, arr, temp, mid + 1, right);

    int i = left, j = mid + 1, k = left;
    while (i <= mid && j <= right) {
        if (scores[arr[i]] >= scores[arr[j]]) {
            temp[k++] = arr[i++];
        } else {
            temp[k++] = arr[j++];
        }
    }
    while (i <= mid) temp[k++] = arr[i++];
    while (j <= right) temp[k++] = arr[j++];
    for (int p = left; p <= right; p++) arr[p] = temp[p];
}

static void bb_search_rec(const RestaurantData *data,
                          const OptContext *ctx,
                          int * const sorted_cats[NUM_CATEGORIES],
                          const int sorted_counts[NUM_CATEGORIES],
                          const int64_t suffix_ub[NUM_CATEGORIES + 1],
                          int cat,
                          int *rem_stock,
                          int current_sel[NUM_CATEGORIES],
                          int64_t current_score,
                          MenuResult *best) {
    if (cat == NUM_CATEGORIES) {
        if (!best->found || current_score > best->total_score) {
            best->found = 1;
            best->total_score = current_score;
            for (int c = 0; c < NUM_CATEGORIES; c++) {
                best->selected[c] = current_sel[c];
            }
        }
        return;
    }

    int count = sorted_counts[cat];
    const int *list = sorted_cats[cat];
    int64_t rem_ub = suffix_ub[cat + 1];

    for (int i = 0; i < count; i++) {
        int r = list[i];
        int64_t optimistic = current_score + ctx->recipe_scores[r] + rem_ub;

        /* Liste azalan sıralı olduğundan sonraki tüm tarifler de best->total_score'u aşamaz */
        if (best->found && optimistic <= best->total_score) {
            best->pruned_branches += (long long)(count - i);
            break;
        }

        best->checked_recipes++;
        const Recipe *rec = &data->recipes[r];
        if (recipe_can_be_made(rec, rem_stock)) {
            recipe_apply_stock(rec, rem_stock);
            current_sel[cat] = r;
            bb_search_rec(data, ctx, sorted_cats, sorted_counts, suffix_ub,
                          cat + 1, rem_stock, current_sel,
                          current_score + ctx->recipe_scores[r], best);
            recipe_undo_stock(rec, rem_stock);
        }
    }
}

static inline MenuResult optimize_menu_branch_and_bound_ctx(const RestaurantData *data,
                                                            const OptContext *ctx) {
    MenuResult res = menu_result_empty();
    double t0 = get_time_ms();

    if (ctx->stock_count <= 0 || ctx->recipe_count <= 0) {
        res.elapsed_ms = get_time_ms() - t0;
        return res;
    }

    int *sorted_cats[NUM_CATEGORIES] = {NULL, NULL, NULL};
    int sorted_counts[NUM_CATEGORIES] = {0, 0, 0};
    int max_cat_len = 0;
    size_t extra_bytes = (size_t)ctx->stock_count * sizeof(int);

    /* 1) Her kategoride yalnızca bireysel olarak yapılabilir tarifleri topla ve azalan sırala */
    for (int c = 0; c < NUM_CATEGORIES; c++) {
        int n = ctx->cat_counts[c];
        if (n > 0) {
            sorted_cats[c] = (int *)malloc((size_t)n * sizeof(int));
            if (!sorted_cats[c]) goto cleanup;
            extra_bytes += (size_t)n * sizeof(int);
            for (int i = 0; i < n; i++) {
                int r = ctx->cat_recipes[c][i];
                if (ctx->recipe_feasible[r]) {
                    sorted_cats[c][sorted_counts[c]++] = r;
                }
            }
        }
        if (sorted_counts[c] == 0) {
            /* Bir kategoride hiç yapılabilir tarif yoksa geçerli menü mümkün değil */
            goto cleanup;
        }
        if (sorted_counts[c] > max_cat_len) {
            max_cat_len = sorted_counts[c];
        }
    }

    int *merge_tmp = (int *)malloc((size_t)max_cat_len * sizeof(int));
    if (!merge_tmp) goto cleanup;
    extra_bytes += (size_t)max_cat_len * sizeof(int);

    for (int c = 0; c < NUM_CATEGORIES; c++) {
        if (sorted_counts[c] > 1) {
            merge_sort_recipes_desc_rec(ctx->recipe_scores, sorted_cats[c], merge_tmp,
                                        0, sorted_counts[c] - 1);
        }
    }
    free(merge_tmp);

    /* 2) Kabul edilebilir üst sınır (suffix_ub[c] = c..2 kategorilerinin max puan toplamı) */
    int64_t suffix_ub[NUM_CATEGORIES + 1] = {0, 0, 0, 0};
    for (int c = NUM_CATEGORIES - 1; c >= 0; c--) {
        suffix_ub[c] = suffix_ub[c + 1] + ctx->recipe_scores[sorted_cats[c][0]];
    }

    int *rem_stock = (int *)malloc((size_t)ctx->stock_count * sizeof(int));
    if (!rem_stock) goto cleanup;

    /* 3) Greedy başlangıç çözümü (alt sınır / incumbent) */
    memcpy(rem_stock, ctx->initial_usable_stock, (size_t)ctx->stock_count * sizeof(int));
    int greedy_sel[NUM_CATEGORIES] = {-1, -1, -1};
    int64_t greedy_score = 0;
    int greedy_ok = 1;
    for (int c = 0; c < NUM_CATEGORIES; c++) {
        int picked = -1;
        /* sorted_cats[c] zaten puana göre azalan sıralı: ilk yapılabilir tarif en yüksek puanlıdır */
        for (int i = 0; i < sorted_counts[c]; i++) {
            int r = sorted_cats[c][i];
            res.checked_recipes++;
            if (recipe_can_be_made(&data->recipes[r], rem_stock)) {
                picked = r;
                break;
            }
        }
        if (picked == -1) {
            greedy_ok = 0;
            break;
        }
        greedy_sel[c] = picked;
        greedy_score += ctx->recipe_scores[picked];
        recipe_apply_stock(&data->recipes[picked], rem_stock);
    }

    if (greedy_ok) {
        res.found = 1;
        res.total_score = greedy_score;
        for (int c = 0; c < NUM_CATEGORIES; c++) {
            res.selected[c] = greedy_sel[c];
        }
    }

    /* 4) Dal ve Sınır araması */
    memcpy(rem_stock, ctx->initial_usable_stock, (size_t)ctx->stock_count * sizeof(int));
    int current_sel[NUM_CATEGORIES] = {-1, -1, -1};
    bb_search_rec(data, ctx, sorted_cats, sorted_counts, suffix_ub,
                  0, rem_stock, current_sel, 0, &res);

    free(rem_stock);

cleanup:
    for (int c = 0; c < NUM_CATEGORIES; c++) {
        free(sorted_cats[c]);
    }
    res.elapsed_ms = get_time_ms() - t0;
    res.estimated_extra_bytes = extra_bytes;
    return res;
}

static inline MenuResult optimize_menu_branch_and_bound(const RestaurantData *data) {
    OptContext ctx;
    if (!opt_context_init(&ctx, data)) return menu_result_empty();
    MenuResult res = optimize_menu_branch_and_bound_ctx(data, &ctx);
    opt_context_free(&ctx);
    return res;
}

/* ================================================================
 * Bağımsız 3 Döngülü Kaba Kuvvet Doğrulayıcısı (Yalnızca Testler İçin)
 * ================================================================ */
static inline MenuResult optimize_menu_bruteforce_verify(const RestaurantData *data) {
    MenuResult res = menu_result_empty();
    OptContext ctx;
    if (!opt_context_init(&ctx, data)) return res;

    int *used = (int *)calloc((size_t)(ctx.stock_count > 0 ? ctx.stock_count : 1), sizeof(int));
    if (!used) {
        opt_context_free(&ctx);
        return res;
    }

    for (int i0 = 0; i0 < ctx.cat_counts[0]; i0++) {
        int r0 = ctx.cat_recipes[0][i0];
        if (!ctx.recipe_feasible[r0]) continue;

        for (int i1 = 0; i1 < ctx.cat_counts[1]; i1++) {
            int r1 = ctx.cat_recipes[1][i1];
            if (!ctx.recipe_feasible[r1]) continue;

            for (int i2 = 0; i2 < ctx.cat_counts[2]; i2++) {
                int r2 = ctx.cat_recipes[2][i2];
                if (!ctx.recipe_feasible[r2]) continue;

                int trio[3] = {r0, r1, r2};
                int ok = 1;
                /* 3 yemeğin toplam malzeme kullanımını sıfırdan hesaplayıp stokla karşılaştır */
                for (int t = 0; t < 3; t++) {
                    const Recipe *rec = &data->recipes[trio[t]];
                    for (int k = 0; k < rec->ingredient_count; k++) {
                        int sidx = rec->ingredients[k].stock_index;
                        used[sidx] += rec->ingredients[k].required_g;
                        if (used[sidx] > ctx.initial_usable_stock[sidx]) {
                            ok = 0;
                        }
                    }
                }
                if (ok) {
                    int64_t total = ctx.recipe_scores[r0] + ctx.recipe_scores[r1] + ctx.recipe_scores[r2];
                    if (!res.found || total > res.total_score) {
                        res.found = 1;
                        res.total_score = total;
                        res.selected[0] = r0;
                        res.selected[1] = r1;
                        res.selected[2] = r2;
                    }
                }
                /* used dizisini temizle */
                for (int t = 0; t < 3; t++) {
                    const Recipe *rec = &data->recipes[trio[t]];
                    for (int k = 0; k < rec->ingredient_count; k++) {
                        used[rec->ingredients[k].stock_index] = 0;
                    }
                }
            }
        }
    }

    free(used);
    opt_context_free(&ctx);
    return res;
}

/* ================================================================
 * Optimalden Sapma Yüzdesi Hesabı
 * Optimal puan 0 veya menü bulunamamışsa sıfıra bölme yapılmaz.
 * Dönüş: 1 = hesaplandı (*out_pct dolu), 0 = hesaplanamaz / özel durum
 * ================================================================ */
static inline int calculate_optimal_deviation(const MenuResult *optimal,
                                              const MenuResult *candidate,
                                              double *out_pct) {
    if (!optimal || !candidate || !out_pct) return 0;
    *out_pct = 0.0;
    if (!optimal->found || !candidate->found) return 0;
    if (optimal->total_score == 0) {
        /* Optimal geçerli çözüm 0 TL ise ve aday da 0 TL bulduysa sapma %0'dır */
        *out_pct = 0.0;
        return 1;
    }
    *out_pct = (double)(optimal->total_score - candidate->total_score) * 100.0 /
               (double)optimal->total_score;
    return 1;
}

#endif /* ALGORITMA_LOKANTA_OPTIMIZATION_H */
