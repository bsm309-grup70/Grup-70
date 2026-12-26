# Üretici-Tüketici Sistemi ve Kilitlenme Tespiti

BSM309 İşletim Sistemleri, 2026-2027 Güz dönem projesi.

Grup üyeleri: Hasan Önal, Kaltouma Moussa Mahamat, Koray Akdere

Bu projede paylaşılan sınırlı tamponlar üzerinde çalışan, çok thread'li bir üretici-tüketici sistemi yazdık. Dil olarak C, thread'ler için POSIX pthread kullandık. Projede şunlar var:

- config dosyasını okuyan bir parser,
- mutex ve koşul değişkenleriyle senkronizasyon,
- bekleme grafiğiyle kilitlenme tespiti ve çözümü,
- performans ölçümleri.

## Derleme

Linux (ya da Windows'ta WSL Ubuntu) üzerinde `gcc` ve `make` gerekiyor.

```bash
sudo apt install build-essential   # gcc ve make yüklü değilse
make                               # bin/uretici_tuketici oluşuyor
```

## Çalıştırma

```bash
./bin/uretici_tuketici config/ornek.conf            # ödevdeki örnek, 20 sn
make calistir                                       # yukarıdakinin kısayolu
make deneyler                                       # 5 deneyin hepsi (5 x 60 sn)
make deney3                                         # tek bir deney
```

Seçenekler:

| Seçenek | Ne işe yarıyor |
|---|---|
| `-v 0\|1\|2` | log seviyesi: 0 sadece özet, 1 + üretme/tüketme, 2 + kilit aldı/bıraktı (varsayılan 2) |
| `-l dosya` | ayrıntılı logu dosyaya yazar; özet ve kilitlenmeler terminalde de çıkar |
| `-d sn` | ayrıntılı olayları sadece ilk `sn` saniye loglar (uzun deneylerde dosya şişmesin diye) |
| `-c dosya.csv` | sondaki metrikleri CSV dosyasına ekler |
| `-e ad` | CSV satırındaki deney adı |
| `-i ms` | izleyicinin kontrol aralığı (varsayılan 50 ms) |
| `-s sn` | durum satırı aralığı (varsayılan 5 sn) |

## Config dosyası

Ödevdeki biçimi aynen okuyor:

```
A[22]        // A tamponunun kapasitesi
B[12]
t:20         // çalışma süresi (sn)
P1>A         // P1, A'ya üretiyor
A>C1         // C1, A'dan tüketiyor
B>C3>A       // C3, B'den alıp işliyor ve A'ya ekliyor
P1:2         // P1 her 2 ms'de bir üretiyor
C1:2         // C1 her öğe için 2 ms işlem yapıyor
```

Biz bir de `ic_ice_kilit:1` satırını ekledik. Bu satır varsa aktarıcı tüketiciler girdi tamponunun kilidini bırakmadan çıktı tamponunun kilidini de istiyor. Deney 3'teki kilitlenmeyi bununla oluşturduk.

## Klasörler

```
Makefile, README.md
src/
  main.c         akış: config -> tamponlar -> thread'ler -> rapor
  config.c/.h    config parser ve kontroller
  buffer.c/.h    dairesel diziyle sınırlı tampon
  sync.c/.h      kilit alma/bırakma ve koşul değişkeni beklemeleri (izlenen)
  producer.c     üretici thread
  consumer.c     tüketici / aktarıcı thread
  deadlock.c/.h  statik analiz + izleyici thread (bekleme grafiği)
  metrics.c/.h   verim, bekleme, bloke, kilitlenme, CPU ölçümleri
  worker.h, system.h
  common/utils.c/.h  zaman, uyuma, thread-safe log
config/          örnek config, 5 deney ve ek deney (deney5b: çıkışı olmayan döngü)
ciktilar/        *_terminal.txt: terminal çıktıları, *_log.txt: ilk 2-3 sn'nin ayrıntılı logu,
                 ozet.csv: 5 deneyin özet metrikleri
docs/REPORT.pdf  rapor
```
