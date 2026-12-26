/*
 * utils.h
 *
 * Her yerde kullandığım yardımcı fonksiyonlar:
 *   - zaman ölçme (program başından beri geçen ms)
 *   - milisaniye cinsinden uyuma
 *   - thread-safe log yazma
 *
 * Log seviyeleri:
 *   0 : sadece özet ve kilitlenme mesajları
 *   1 : + üretme / tüketme olayları, bloke olan thread'ler
 *   2 : + kilit aldı / bıraktı / bekliyor gibi senkronizasyon olayları
 */
#ifndef UTILS_H
#define UTILS_H

#include <stdio.h>
#include <time.h>

/* Log seviyeleri (sayı yerine isim kullanmak için) */
#define LOG_OZET   0   /* her zaman yazılan önemli mesajlar   */
#define LOG_OLAY   1   /* üretme / tüketme olayları              */
#define LOG_KILIT  2   /* kilit alma / bırakma gibi ayrıntılar   */

/* Başlangıç zamanını kaydeder, main()'de en başta çağırıyorum. */
void zaman_baslat(void);

/* Program başından beri geçen süre (ms, ondalıklı). */
double gecen_ms(void);

/* Monoton saatin şu anki değeri (ns). Süre ölçerken bunu kullanıyorum. */
long long simdi_ns(void);

/* Şu andan 'ms' sonrası için mutlak zaman (timedwait/timedlock bunu istiyor). */
struct timespec mutlak_zaman_ekle(int ms);

/* Verilen ms kadar uyutur (nanosleep ile). */
void ms_uyu(int ms);

/*
 * Log ayarları.
 *   hedef          : ayrıntılı log dosyası. NULL ise her şey terminale gidiyor.
 *                    Dosya verilirse özet mesajlar terminale de yazılıyor.
 *   seviye         : yazılacak en yüksek seviye
 *   ayrinti_suresi : seviye 1-2 olayları sadece ilk bu kadar saniye yazılıyor (0 = hep).
 *                    60 sn'lik deneylerde log dosyası çok büyüyordu, bunu o yüzden ekledim.
 */
void log_ayarla(FILE *hedef, int seviye, int ayrinti_suresi);

/* Bu seviyedeki mesaj şu an yazılacak mı? */
int log_acik_mi(int seviye);

/* printf gibi çalışıyor; başına zaman ekleyip thread-safe şekilde yazıyor. */
void log_yaz(int seviye, const char *bicim, ...)
    __attribute__((format(printf, 2, 3)));

/* Log dosyasını kapatır (stdout'a dokunmuyor). */
void log_kapat(void);

#endif /* UTILS_H */
