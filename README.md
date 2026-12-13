# BMT317 – Akıllı Lokanta Menü Optimizasyon Sistemi

Gazi Üniversitesi Teknoloji Fakültesi Bilgisayar Mühendisliği Bölümü **BMT317 – Algoritmalar** dersi dönem projesi kapsamında C11 standardı ile geliştirilmiş, konsol tabanlı karar destek ve algoritma performans analiz uygulamasıdır.

## Amaç

Mevcut lokanta stoklarını aşmadan, son kullanım tarihine kalan günü öncelik eşiği içinde (`0 <= kalan_gün <= eşik`, varsayılan `3` gün) olan malzemelerin kullanılan alış değerini maksimize eden 3 yemekli günlük menüyü (`Çorba`, `Ana Yemek`, `Yan Yemek`) belirlemek ve 8 klasik algoritmayı doğruluk, süre, bellek ve çözüm kalitesi bakımından karşılaştırmaktır.

## Kullanılan 8 Algoritma

| Alt Problem | Algoritma | Yaklaşım | Zaman Karmaşıklığı | Ek Bellek |
| --- | --- | --- | --- | --- |
| Malzeme Arama | Linear Search | Doğrusal | $O(n)$ | $O(1)$ |
| Malzeme Arama | Binary Search | Böl ve Yönet | $O(\log n)$ | $O(1)^*$ |
| Malzeme Arama | Hashing (FNV-1a, doğrusal sondalama) | Hash Tablosu | Ort. $O(1)$, En kötü $O(n)$ | $O(n)$ |
| Stok Sıralama | Merge Sort | Böl ve Yönet | $O(n \log n)$ | $O(n)$ |
| Stok Sıralama | Quick Sort (orta pivot, küçük parçada özyineleme) | Böl ve Yönet | Ort. $O(n \log n)$, Kötü $O(n^2)$ | $O(\log n)$ yığın |
| Menü Optimizasyonu | Greedy | Açgözlü | $O(n + mk)$ | $O(n)$ |
| Menü Optimizasyonu | Backtracking | Geri İzleme | $O(n + k(a + ab + abc))$ | $O(n)$ |
| Menü Optimizasyonu | Branch and Bound | Dal ve Sınır | En kötü $O(n + m \log m + m^3)$ | $O(n + m)$ |

*\* Binary Search için $O(n)$ boyutlu sıralı isim indeksi Merge Sort ile $O(n \log n)$ sürede hazırlanır.*

### Kapsam Dışı Bırakılan 4 Algoritmanın Gerekçesi
- **Jump Search:** Binary Search ile aynı sıralı diziyi gerektirip $O(\sqrt{n})$ ile bellek içi dizilerde ondan sürekli yavaş kalır.
- **Insertion Sort:** $O(n^2)$ karmaşıklıkla `50.000` kayıt ölçeğinde pratik olarak ölçeklenemez.
- **Heap Sort:** Kararsız (unstable) ve önbellek yerelliği zayıf olduğu için Merge Sort ve Quick Sort yanında fazladan tekrar oluşturur.
- **Dynamic Programming (Memoization):** 3 kategorili ağaçta tam gramaj eşleşmesine dayalı alt problem çakışması nadirdir; anahtar kurma ve önbellek maliyeti nedeniyle Backtracking'den bile yavaş ve Branch and Bound'dan yüzlerce kat yavaştır.

## Dosya Yapısı

- `main.c` – Program giriş noktası, CLI seçenekleri ve ana akış
- `models.h` – Veri yapıları (`Stock`, `Recipe`, `HashTable`, `RestaurantData`), Hashing ve CSV okuyucu
- `search_sort.h` – Linear Search, Binary Search, Merge Sort, Quick Sort
- `optimization.h` – Greedy, Backtracking, Branch and Bound ve test doğrulayıcısı
- `experiments.h` – 20 otomatik doğruluk testi, sentetik veri üretici ve performans benchmarkları
- `interface.h` – Türkçe etkileşimli konsol arayüzü
- `data/stock.csv`, `data/recipes.csv` – Varsayılan lokanta veri dosyaları
- `data/senaryo_greedy_basarisiz_*.csv` – Greedy'nin menü bulamadığı ek test senaryosu

## Derleme ve Çalıştırma

### CLion Üzerinden
Projeyi CLion ile açıp **Build & Run** yapmanız yeterlidir. Uygulama `cmake-build-debug` içinden çalıştırıldığında `../data/` dizinini otomatik algılar.

### Komut Satırından (GCC / CMake)
```powershell
cmake -B cmake-build-release -DCMAKE_BUILD_TYPE=Release
cmake --build cmake-build-release
.\cmake-build-release\Algoritma_Lokanta.exe           # Etkileşimli konsol menüsü
.\cmake-build-release\Algoritma_Lokanta.exe --test    # 20 doğruluk testi -> test_sonuclari.txt
.\cmake-build-release\Algoritma_Lokanta.exe --benchmark # Performans deneyleri -> performans_*.csv
.\cmake-build-release\Algoritma_Lokanta.exe --all     # Testler + Performans deneyleri
```

## CSV Veri Biçimi

- `stock.csv`: `MalzemeAdi;MiktarGram;KalanGun;FiyatKurusKg`
- `recipes.csv`: `TarifAdi;Kategori;Malzeme1=Gram1;Malzeme2=Gram2;...` (`0=Çorba`, `1=Ana Yemek`, `2=Yan Yemek`)
