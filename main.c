#include "models.h"
#include "search_sort.h"
#include "optimization.h"
#include "experiments.h"
#include "interface.h"

static int file_exists(const char *path) {
    FILE *fp = fopen(path, "r");
    if (!fp) return 0;
    fclose(fp);
    return 1;
}

static void resolve_project_dirs(char *data_dir, size_t data_sz,
                                 char *out_dir, size_t out_sz) {
    if (file_exists("data/stock.csv")) {
        safe_copy_name(data_dir, data_sz, "data");
        safe_copy_name(out_dir, out_sz, ".");
    } else if (file_exists("../data/stock.csv")) {
        /* CLion varsayılan çalışma dizini (cmake-build-debug) desteği */
        safe_copy_name(data_dir, data_sz, "../data");
        safe_copy_name(out_dir, out_sz, "..");
    } else {
        safe_copy_name(data_dir, data_sz, "data");
        safe_copy_name(out_dir, out_sz, ".");
    }
}

static void print_usage(const char *prog) {
    printf("Kullanım: %s [seçenek]\n", prog);
    printf("  (argümansız)  : Etkileşimli konsol uygulamasını başlatır\n");
    printf("  --test        : 20 otomatik doğruluk testini çalıştırır (test_sonuclari.txt)\n");
    printf("  --benchmark   : Arama/sıralama ve menü performans deneylerini çalıştırır\n");
    printf("  --all         : Hem doğruluk testlerini hem performans deneylerini çalıştırır\n");
    printf("  --help        : Bu yardım mesajını gösterir\n");
}

int main(int argc, char **argv) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
#endif

    char data_dir[256];
    char out_dir[256];
    resolve_project_dirs(data_dir, sizeof(data_dir), out_dir, sizeof(out_dir));

    int mode_test = 0;
    int mode_bench = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--test") == 0) {
            mode_test = 1;
        } else if (strcmp(argv[i], "--benchmark") == 0) {
            mode_bench = 1;
        } else if (strcmp(argv[i], "--all") == 0) {
            mode_test = 1;
            mode_bench = 1;
        } else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            print_usage(argv[0]);
            return 0;
        } else {
            fprintf(stderr, "Bilinmeyen argüman: %s\n", argv[i]);
            print_usage(argv[0]);
            return 1;
        }
    }

    if (mode_test || mode_bench) {
        int all_ok = 1;
        if (mode_test) {
            char test_out[512];
            snprintf(test_out, sizeof(test_out), "%s/test_sonuclari.txt", out_dir);
            if (!run_all_tests(data_dir, test_out)) {
                all_ok = 0;
            }
        }
        if (mode_bench) {
            char ss_csv[512], menu_csv[512];
            snprintf(ss_csv, sizeof(ss_csv), "%s/performans_arama_siralama.csv", out_dir);
            snprintf(menu_csv, sizeof(menu_csv), "%s/performans_menu.csv", out_dir);
            if (!run_search_sort_benchmarks(ss_csv)) all_ok = 0;
            if (!run_menu_benchmarks(data_dir, menu_csv)) all_ok = 0;
        }
        return all_ok ? 0 : 1;
    }

    RestaurantData data;
    restaurant_init(&data);

    char stock_path[512];
    char recipe_path[512];
    snprintf(stock_path, sizeof(stock_path), "%s/stock.csv", data_dir);
    snprintf(recipe_path, sizeof(recipe_path), "%s/recipes.csv", data_dir);

    if (load_stocks_csv(&data, stock_path, 1) && load_recipes_csv(&data, recipe_path, 1)) {
        hash_table_build(&data.hash_table, data.stocks, data.stock_count);
        restaurant_resolve_recipes(&data);
        restaurant_build_name_index(&data, NULL);
        printf("[BİLGİ] Varsayılan veri yüklendi: %s (%d stok), %s (%d tarif)\n",
               stock_path, data.stock_count, recipe_path, data.recipe_count);
    } else {
        printf("[UYARI] Varsayılan CSV dosyaları bulunamadı (%s). Menüden yükleyebilir veya testleri çalıştırabilirsiniz.\n",
               data_dir);
    }

    run_interactive_console(&data, data_dir, out_dir);
    restaurant_free(&data);
    return 0;
}
