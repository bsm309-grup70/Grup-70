/*
 * buffer.h
 *
 * Paylaşılan sınırlı tampon (bounded buffer) fonksiyonları.
 *
 * Adı "_kilitli" ile biten fonksiyonları çağırmadan önce tamponun kilidini
 * almış olmak gerekiyor, bu fonksiyonlar kilide dokunmuyor. Kilit alma/bırakma
 * ve dolu/boş bekleme kısmını sync.c'ye koydum. Böylece tampon kodu ile
 * senkronizasyon kodu birbirine karışmadı.
 */
#ifndef BUFFER_H
#define BUFFER_H

#include "system.h"

/* Tamponu oluşturur (dizi, mutex, koşul değişkenleri). Başarılıysa 0 döner. */
int tampon_olustur(Tampon *t, int indeks, int kapasite);

/* Tamponun aldığı kaynakları geri verir. */
void tampon_yok_et(Tampon *t);

/* Dolu mu / boş mu (kilit elimdeyken çağırıyorum) */
int tampon_dolu_mu(const Tampon *t);
int tampon_bos_mu(const Tampon *t);

/* Sona öğe ekler, bekleyen bir tüketiciyi uyandırır. Tampon dolu olmamalı. */
void tampon_ekle_kilitli(Tampon *t, Oge oge);

/* Baştaki öğeyi çıkarır, bekleyen bir üreticiyi uyandırır. Tampon boş olmamalı. */
Oge tampon_cikar_kilitli(Tampon *t);

/*
 * Az önce çıkardığım öğeyi tamponun BAŞINA geri koyar (rollback).
 * İç içe kilit modunda kurban seçilen thread yaptığı işi geri alırken bunu
 * kullanıyor. Öğeyi çıkardıktan sonra kilidi hiç bırakmadığım için yer garanti var.
 */
void tampon_basa_geri_koy_kilitli(Tampon *t, Oge oge);

#endif /* BUFFER_H */
