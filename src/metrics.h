/*
 * metrics.h
 *
 * Ölçümler ve program sonundaki rapor. Ödevde istenen metrikleri şöyle ölçtüm:
 *   - Verim (throughput): saniyede tüketilen / üretilen öğe sayısı
 *   - Ortalama bekleme: öğenin tamponda kaldığı süre ve kilit başına bekleme
 *   - Bloke olma süresi: kilit + dolu tampon + boş tampon beklemelerinin toplamı
 *   - Kilitlenme sıklığı: toplam sayı ve dakikada kaç tane
 *   - CPU kullanımı: getrusage'dan gelen user + sys süresinin gerçek süreye oranı
 *   - Kaynak çekişmesi: kilit almaların yüzde kaçında beklemek gerekti
 */
#ifndef METRICS_H
#define METRICS_H

#include "system.h"
#include <stdio.h>

/* Program çalışırken arada bir kısa durum satırı yazar. */
void durum_satiri_yaz(Sistem *sis);

/*
 * Program bitince raporu yazar.
 *   gercek_sn : ölçtüğüm gerçek çalışma süresi (saniye)
 *   csv_yolu  : NULL değilse özet metrikleri bu CSV'ye bir satır olarak ekliyorum
 *               (deneyleri karşılaştırmak için tabloyu buradan çıkardık)
 *   deney_adi : CSV satırındaki deney adı
 */
void rapor_yaz(Sistem *sis, double gercek_sn, const char *csv_yolu, const char *deney_adi);

#endif /* METRICS_H */
