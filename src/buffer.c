/*
 * buffer.c
 *
 * Sınırlı tamponu dairesel dizi (circular array) ile yaptım:
 *   bas  : en eski öğenin yeri
 *   adet : tamponda kaç öğe olduğu
 *   son  : (bas + adet) % kapasite, yani yeni öğenin yazılacağı yer
 * Diziyi kaydırmak yerine indeksleri mod alarak döndürüyorum.
 */
#include "buffer.h"
#include "common/utils.h"

#include <stdlib.h>

int tampon_olustur(Tampon *t, int indeks, int kapasite)
{
    t->indeks = indeks;
    t->ad = (char)('A' + indeks);
    t->kapasite = kapasite;
    t->dizi = calloc((size_t)kapasite, sizeof(Oge));
    if (!t->dizi)
        return -1;
    t->bas = 0;
    atomic_init(&t->adet, 0);
    t->sahip = -1;

    pthread_mutex_init(&t->kilit, NULL);
    pthread_cond_init(&t->dolu_degil, NULL);
    pthread_cond_init(&t->bos_degil, NULL);

    atomic_init(&t->eklenen, 0);
    atomic_init(&t->cikarilan, 0);
    atomic_init(&t->kilit_alma, 0);
    atomic_init(&t->cekisme, 0);
    atomic_init(&t->oge_bekleme_ns, 0);
    atomic_init(&t->en_yuksek_doluluk, 0);
    return 0;
}

void tampon_yok_et(Tampon *t)
{
    if (!t->dizi)
        return;
    pthread_mutex_destroy(&t->kilit);
    pthread_cond_destroy(&t->dolu_degil);
    pthread_cond_destroy(&t->bos_degil);
    free(t->dizi);
    t->dizi = NULL;
}

int tampon_dolu_mu(const Tampon *t)
{
    return atomic_load(&t->adet) >= t->kapasite;
}

int tampon_bos_mu(const Tampon *t)
{
    return atomic_load(&t->adet) == 0;
}

void tampon_ekle_kilitli(Tampon *t, Oge oge)
{
    int adet = atomic_load(&t->adet);
    int son = (t->bas + adet) % t->kapasite;

    oge.eklenme_ns = simdi_ns();             /* öğenin tamponda bekleme süresini buradan başlatıyorum */
    t->dizi[son] = oge;
    atomic_store(&t->adet, adet + 1);
    atomic_fetch_add(&t->eklenen, 1);
    if (adet + 1 > atomic_load(&t->en_yuksek_doluluk))
        atomic_store(&t->en_yuksek_doluluk, adet + 1);

    pthread_cond_signal(&t->bos_degil);      /* öğe bekleyen tüketici varsa uyansın */
}

Oge tampon_cikar_kilitli(Tampon *t)
{
    Oge oge = t->dizi[t->bas];
    t->bas = (t->bas + 1) % t->kapasite;
    atomic_fetch_sub(&t->adet, 1);
    atomic_fetch_add(&t->cikarilan, 1);
    oge.cikarma_ns = simdi_ns();
    atomic_fetch_add(&t->oge_bekleme_ns, oge.cikarma_ns - oge.eklenme_ns);

    pthread_cond_signal(&t->dolu_degil);     /* yer bekleyen üretici varsa uyansın */
    return oge;
}

void tampon_basa_geri_koy_kilitli(Tampon *t, Oge oge)
{
    /* bas'ı bir geri alıp öğeyi oraya yazıyorum, çıkarma sayacını da geri alıyorum */
    t->bas = (t->bas - 1 + t->kapasite) % t->kapasite;
    t->dizi[t->bas] = oge;
    atomic_fetch_add(&t->adet, 1);
    atomic_fetch_sub(&t->cikarilan, 1);
    /* Çıkarırken eklediğim bekleme süresini de geri çıkarıyorum. Öğe tekrar
     * çıkarıldığında süre yine ilk eklenme anından hesaplanacak. (Önce bunu
     * unutmuştum, ortalama bekleme süresi eksiye düşüyordu.) */
    atomic_fetch_sub(&t->oge_bekleme_ns, oge.cikarma_ns - oge.eklenme_ns);
    pthread_cond_signal(&t->bos_degil);
}
