#ifndef ALGORITMA_LOKANTA_SEARCH_SORT_H
#define ALGORITMA_LOKANTA_SEARCH_SORT_H

#include "models.h"

/* ================================================================
 * İstatistik Yapıları
 * ================================================================ */
typedef struct {
    int found_index;              /* Bulunan stok indeksi, yoksa -1 */
    long long comparisons;        /* Karşılaştırma / sonda sayısı */
    double elapsed_ms;            /* Çalışma süresi (ms) */
    size_t estimated_extra_bytes; /* Tahmini ek bellek (byte) */
} SearchResult;

typedef struct {
    long long comparisons;        /* Karşılaştırma sayısı */
    int max_recursion_depth;      /* Maksimum özyineleme derinliği */
    double elapsed_ms;            /* Çalışma süresi (ms) */
    size_t estimated_extra_bytes; /* Tahmini ek çalışma belleği (byte) */
} SortStats;

typedef enum {
    SORT_BY_DAYS_THEN_NAME = 0, /* Kalan gün artan, eşitlikte malzeme adı artan */
    SORT_BY_NAME_ONLY      = 1  /* Yalnızca malzeme adı artan (Binary Search indeksi için) */
} StockSortMode;

/* ================================================================
 * Karşılaştırma Fonksiyonları (Orijinal stok dizisi değiştirilmez)
 * ================================================================ */
static inline int compare_stock_indices(const Stock *stocks,
                                        int idx_a,
                                        int idx_b,
                                        StockSortMode mode,
                                        long long *comparisons) {
    if (comparisons) (*comparisons)++;

    if (mode == SORT_BY_DAYS_THEN_NAME) {
        if (stocks[idx_a].days_left < stocks[idx_b].days_left) return -1;
        if (stocks[idx_a].days_left > stocks[idx_b].days_left) return 1;
    }

    int cmp = strcmp(stocks[idx_a].name, stocks[idx_b].name);
    if (cmp != 0) return cmp;

    /* Kararlı ve deterministik tam sıralama için indeks eşitlik bozucu */
    if (idx_a < idx_b) return -1;
    if (idx_a > idx_b) return 1;
    return 0;
}

/* ================================================================
 * Algoritma #1: Linear Search (Doğrusal Arama)
 * Zaman: O(n), Ek Bellek: O(1)
 * ================================================================ */
static inline int linear_search_stock(const Stock *stocks,
                                      int stock_count,
                                      const char *target_name,
                                      long long *comparisons) {
    if (!stocks || stock_count <= 0 || !target_name) return -1;
    for (int i = 0; i < stock_count; i++) {
        if (comparisons) (*comparisons)++;
        if (strcmp(stocks[i].name, target_name) == 0) {
            return i;
        }
    }
    return -1;
}

/* ================================================================
 * Algoritma #2: Binary Search (İkili Arama - Böl ve Yönet)
 * Zaman: O(log n), Ek Bellek: O(1) (önceden sıralı O(n) isim indeksi gerekir)
 * ================================================================ */
static inline int binary_search_stock(const Stock *stocks,
                                      const int *name_sorted_indices,
                                      int stock_count,
                                      const char *target_name,
                                      long long *comparisons) {
    if (!stocks || !name_sorted_indices || stock_count <= 0 || !target_name) return -1;
    int left = 0;
    int right = stock_count - 1;
    while (left <= right) {
        int mid = left + (right - left) / 2;
        int stock_idx = name_sorted_indices[mid];
        if (comparisons) (*comparisons)++;
        int cmp = strcmp(stocks[stock_idx].name, target_name);
        if (cmp == 0) {
            return stock_idx;
        } else if (cmp < 0) {
            left = mid + 1;
        } else {
            right = mid - 1;
        }
    }
    return -1;
}

/* ================================================================
 * Algoritma #4: Merge Sort (Birleştirmeli Sıralama - Böl ve Yönet)
 * Zaman: Her durumda O(n log n), Kararlı (Stable), Ek Bellek: O(n)
 * ================================================================ */
static void merge_sort_rec(const Stock *stocks,
                           int *indices,
                           int *temp,
                           int left,
                           int right,
                           StockSortMode mode,
                           int depth,
                           SortStats *stats) {
    if (stats && depth > stats->max_recursion_depth) {
        stats->max_recursion_depth = depth;
    }
    if (left >= right) return;

    int mid = left + (right - left) / 2;
    merge_sort_rec(stocks, indices, temp, left, mid, mode, depth + 1, stats);
    merge_sort_rec(stocks, indices, temp, mid + 1, right, mode, depth + 1, stats);

    int i = left;
    int j = mid + 1;
    int k = left;

    while (i <= mid && j <= right) {
        if (compare_stock_indices(stocks, indices[i], indices[j], mode,
                                  stats ? &stats->comparisons : NULL) <= 0) {
            temp[k++] = indices[i++];
        } else {
            temp[k++] = indices[j++];
        }
    }
    while (i <= mid) {
        temp[k++] = indices[i++];
    }
    while (j <= right) {
        temp[k++] = indices[j++];
    }
    for (int p = left; p <= right; p++) {
        indices[p] = temp[p];
    }
}

static inline int merge_sort_stock_indices(const Stock *stocks,
                                           int *indices,
                                           int count,
                                           StockSortMode mode,
                                           SortStats *stats) {
    if (stats) {
        memset(stats, 0, sizeof(*stats));
    }
    if (!stocks || !indices || count <= 1) return 1;

    int *temp = (int *)malloc((size_t)count * sizeof(int));
    if (!temp) return 0;

    double t0 = get_time_ms();
    merge_sort_rec(stocks, indices, temp, 0, count - 1, mode, 1, stats);
    double t1 = get_time_ms();

    free(temp);

    if (stats) {
        stats->elapsed_ms = t1 - t0;
        stats->estimated_extra_bytes = (size_t)count * sizeof(int);
    }
    return 1;
}

/* ================================================================
 * Algoritma #5: Quick Sort (Hızlı Sıralama - Böl ve Yönet)
 * Orta eleman pivot + Hoare bölümleme + küçük parçada özyineleme
 * Zaman: Ort. O(n log n), En Kötü O(n^2)
 * Ek Bellek: En kötü durumda dahi O(log n) çağrı yığını garantili
 * ================================================================ */
static void quick_sort_rec(const Stock *stocks,
                           int *indices,
                           int left,
                           int right,
                           StockSortMode mode,
                           int depth,
                           SortStats *stats) {
    while (left < right) {
        if (stats && depth > stats->max_recursion_depth) {
            stats->max_recursion_depth = depth;
        }

        int pivot_idx = indices[left + (right - left) / 2];
        int i = left - 1;
        int j = right + 1;

        for (;;) {
            do {
                i++;
            } while (compare_stock_indices(stocks, indices[i], pivot_idx, mode,
                                           stats ? &stats->comparisons : NULL) < 0);

            do {
                j--;
            } while (compare_stock_indices(stocks, indices[j], pivot_idx, mode,
                                           stats ? &stats->comparisons : NULL) > 0);

            if (i >= j) break;

            int tmp = indices[i];
            indices[i] = indices[j];
            indices[j] = tmp;
        }

        /* Küçük alt dizide özyineleme yap, büyük alt dizide döngüyle devam et -> O(log n) yığın */
        int left_size = j - left + 1;
        int right_size = right - (j + 1) + 1;
        if (left_size < right_size) {
            if (left < j) {
                quick_sort_rec(stocks, indices, left, j, mode, depth + 1, stats);
            }
            left = j + 1;
        } else {
            if (j + 1 < right) {
                quick_sort_rec(stocks, indices, j + 1, right, mode, depth + 1, stats);
            }
            right = j;
        }
    }
}

static inline int quick_sort_stock_indices(const Stock *stocks,
                                           int *indices,
                                           int count,
                                           StockSortMode mode,
                                           SortStats *stats) {
    if (stats) {
        memset(stats, 0, sizeof(*stats));
    }
    if (!stocks || !indices || count <= 1) return 1;

    double t0 = get_time_ms();
    quick_sort_rec(stocks, indices, 0, count - 1, mode, 1, stats);
    double t1 = get_time_ms();

    if (stats) {
        stats->elapsed_ms = t1 - t0;
        /* Her özyineleme çerçevesi için yaklaşık yerel değişken boyutu (tahmini) */
        stats->estimated_extra_bytes = (size_t)stats->max_recursion_depth * 64u;
    }
    return 1;
}

/* ================================================================
 * Yardımcılar: İndeks Dizisi Hazırlama ve Doğrulama
 * ================================================================ */
static inline void fill_sequential_indices(int *indices, int count) {
    for (int i = 0; i < count; i++) {
        indices[i] = i;
    }
}

static inline int verify_sorted_indices(const Stock *stocks,
                                        const int *indices,
                                        int count,
                                        StockSortMode mode) {
    for (int i = 1; i < count; i++) {
        if (compare_stock_indices(stocks, indices[i - 1], indices[i], mode, NULL) > 0) {
            return 0;
        }
    }
    return 1;
}

/* Binary Search için isim indeksini Merge Sort ile hazırlar */
static inline int restaurant_build_name_index(RestaurantData *data, SortStats *stats) {
    free(data->name_sorted_indices);
    data->name_sorted_indices = NULL;
    data->name_index_ready = 0;

    if (data->stock_count <= 0) return 1;

    data->name_sorted_indices = (int *)malloc((size_t)data->stock_count * sizeof(int));
    if (!data->name_sorted_indices) return 0;

    fill_sequential_indices(data->name_sorted_indices, data->stock_count);
    if (!merge_sort_stock_indices(data->stocks, data->name_sorted_indices,
                                  data->stock_count, SORT_BY_NAME_ONLY, stats)) {
        free(data->name_sorted_indices);
        data->name_sorted_indices = NULL;
        return 0;
    }

    data->name_index_ready = 1;
    return 1;
}

/* Etkileşimli arama karşılaştırması için sarmalayıcılar */
static inline SearchResult run_linear_search(const RestaurantData *data, const char *target_name) {
    SearchResult res;
    memset(&res, 0, sizeof(res));
    double t0 = get_time_ms();
    res.found_index = linear_search_stock(data->stocks, data->stock_count, target_name, &res.comparisons);
    double t1 = get_time_ms();
    res.elapsed_ms = t1 - t0;
    res.estimated_extra_bytes = 0;
    return res;
}

static inline SearchResult run_binary_search(const RestaurantData *data, const char *target_name) {
    SearchResult res;
    memset(&res, 0, sizeof(res));
    double t0 = get_time_ms();
    res.found_index = binary_search_stock(data->stocks, data->name_sorted_indices,
                                          data->stock_count, target_name, &res.comparisons);
    double t1 = get_time_ms();
    res.elapsed_ms = t1 - t0;
    res.estimated_extra_bytes = (size_t)data->stock_count * sizeof(int); /* İsim indeksi boyutu */
    return res;
}

static inline SearchResult run_hash_search(const RestaurantData *data, const char *target_name) {
    SearchResult res;
    memset(&res, 0, sizeof(res));
    double t0 = get_time_ms();
    res.found_index = hash_table_search(&data->hash_table, data->stocks, target_name, &res.comparisons);
    double t1 = get_time_ms();
    res.elapsed_ms = t1 - t0;
    res.estimated_extra_bytes = (size_t)data->hash_table.capacity * sizeof(int);
    return res;
}

#endif /* ALGORITMA_LOKANTA_SEARCH_SORT_H */
