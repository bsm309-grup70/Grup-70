/*
 * sync.c
 *
 * Kilit alırken yaptığım şey:
 *   1. Önce pthread_mutex_trylock ile beklemeden almayı deniyorum.
 *   2. Alamazsam kilit başkasındadır, bunu çekişme (contention) olarak sayıyorum.
 *      Durumumu KILIT_BEKLIYOR yapıp pthread_mutex_timedlock ile 20 ms'lik
 *      parçalar halinde bekliyorum. Her parçadan sonra bakıyorum:
 *        - program kapanıyorsa SONUC_DURDUR,
 *        - izleyici beni kurban seçtiyse SONUC_IPTAL dönüyorum.
 *      Normal pthread_mutex_lock kullansaydım kilitlenince thread hiç uyanmazdı,
 *      timedlock'u bu yüzden seçtim.
 *   3. Kilidi alınca sahibini kaydedip bekleme süresini ekliyorum.
 *
 * Koşul değişkeninde beklerken pthread_cond_timedwait mutex'i bir süreliğine
 * bırakıyor. O yüzden beklemeden önce "kilit bende" bilgisini silip uyanınca
 * geri yazıyorum. Yoksa izleyici yanlış kişiyi kilidin sahibi sanıyordu.
 */
#include "sync.h"
#include "buffer.h"
#include "common/utils.h"

#include <errno.h>

/* İzleyicinin okuduğu durum bilgisini güncelliyorum. */
void durum_ayarla(IsParcacigi *ip, IpDurumu durum, int bekledigi)
{
    pthread_mutex_lock(&ip->sis->graf_kilidi);
    ip->durum = durum;
    ip->bekledigi = bekledigi;
    ip->bekleme_baslangic_ns = simdi_ns();
    ip->bloke_bildirildi = 0;
    pthread_mutex_unlock(&ip->sis->graf_kilidi);
}

/* Kilidin sahibini yazar (sahip = ip) ya da siler (sahip = NULL).
 * Çağırmadan önce graf_kilidi alınmış olmalı. */
static void sahiplik_ayarla(Tampon *t, const IsParcacigi *sahip)
{
    t->sahip = sahip ? sahip->indeks : -1;
}

int izlenen_kilit_al(IsParcacigi *ip, Tampon *t)
{
    Sistem *sis = ip->sis;
    long long t0 = simdi_ns();
    int sonuc = SONUC_TAMAM;

    log_yaz(LOG_KILIT, "%s, %c kilidini istiyor", ip->ayar.id, t->ad);

    int beklemeli = 0;
    if (pthread_mutex_trylock(&t->kilit) != 0) {
        /* trylock olmadı, kilit başka bir thread'de, yani çekişme var */
        beklemeli = 1;

        pthread_mutex_lock(&sis->graf_kilidi);
        int sahip = t->sahip;
        ip->durum = DURUM_KILIT_BEKLIYOR;
        ip->bekledigi = t->indeks;
        ip->bekleme_baslangic_ns = t0;
        ip->bloke_bildirildi = 0;
        pthread_mutex_unlock(&sis->graf_kilidi);

        log_yaz(LOG_KILIT, "%s, %c kilidini bekliyor (kilit %s'de)", ip->ayar.id, t->ad,
                sahip >= 0 ? sis->ip[sahip].ayar.id : "?");

        for (;;) {
            struct timespec son = mutlak_zaman_ekle(BEKLEME_DILIMI_MS);
            int r = pthread_mutex_timedlock(&t->kilit, &son);
            if (r == 0)
                break;                                  /* kilidi aldım */
            if (atomic_load(&sis->durdur)) {
                sonuc = SONUC_DURDUR;
                break;
            }
            if (atomic_load(&ip->iptal)) {
                sonuc = SONUC_IPTAL;
                break;
            }
            /* ETIMEDOUT: 20 ms doldu, tekrar bekliyorum */
        }
    }

    long long beklenen = simdi_ns() - t0;
    atomic_fetch_add(&ip->kilit_bekleme_ns, beklenen);

    pthread_mutex_lock(&sis->graf_kilidi);
    ip->durum = DURUM_CALISIYOR;
    ip->bekledigi = -1;
    if (sonuc == SONUC_TAMAM) {
        sahiplik_ayarla(t, ip);
        ip->tutulan |= 1u << t->indeks;
    }
    pthread_mutex_unlock(&sis->graf_kilidi);

    if (sonuc == SONUC_TAMAM) {
        atomic_fetch_add(&ip->kilit_alma, 1);
        atomic_fetch_add(&t->kilit_alma, 1);
        if (beklemeli) {                       /* çekişme oranı = beklemeli alma / toplam alma */
            /* not: bunu sadece kilit gerçekten alınınca sayıyorum, ilk halinde %100'ü geçiyordu */
            atomic_fetch_add(&ip->cekisme, 1);
            atomic_fetch_add(&t->cekisme, 1);
        }
        log_yaz(LOG_KILIT, "%s, %c kilidini aldı (%.2f ms bekledi)", ip->ayar.id, t->ad, beklenen / 1e6);
    } else if (sonuc == SONUC_IPTAL) {
        log_yaz(LOG_OLAY, "%s, %c kilidini beklemeyi bıraktı: kilitlenme çözümü için kurban seçildi",
                ip->ayar.id, t->ad);
    }
    return sonuc;
}

void izlenen_kilit_birak(IsParcacigi *ip, Tampon *t)
{
    pthread_mutex_lock(&ip->sis->graf_kilidi);
    sahiplik_ayarla(t, NULL);
    ip->tutulan &= ~(1u << t->indeks);
    pthread_mutex_unlock(&ip->sis->graf_kilidi);

    pthread_mutex_unlock(&t->kilit);
    log_yaz(LOG_KILIT, "%s, %c kilidini bıraktı", ip->ayar.id, t->ad);
}

/*
 * Yer bekleme ve öğe bekleme neredeyse aynı kod olduğu için tek fonksiyon yaptım.
 *   dolu_icin = 1 : tamponda yer açılmasını bekle (üretici tarafı)
 *   dolu_icin = 0 : tampona öğe gelmesini bekle (tüketici tarafı)
 */
static int kosul_bekle(IsParcacigi *ip, Tampon *t, int dolu_icin)
{
    Sistem *sis = ip->sis;
    pthread_cond_t *kosul = dolu_icin ? &t->dolu_degil : &t->bos_degil;
    int sonuc = SONUC_TAMAM;

    /* Zaten yer/öğe varsa hiç beklemiyorum */
    if (dolu_icin ? !tampon_dolu_mu(t) : !tampon_bos_mu(t))
        return SONUC_TAMAM;

    long long t0 = simdi_ns();
    log_yaz(LOG_KILIT, "%s, %c tamponu %s; %c kilidini bırakıp bekliyor", ip->ayar.id, t->ad,
            dolu_icin ? "dolu" : "boş", t->ad);

    pthread_mutex_lock(&sis->graf_kilidi);
    ip->durum = dolu_icin ? DURUM_DOLU_BEKLIYOR : DURUM_BOS_BEKLIYOR;
    ip->bekledigi = t->indeks;
    ip->bekleme_baslangic_ns = t0;
    ip->bloke_bildirildi = 0;
    sahiplik_ayarla(t, NULL);                    /* cond_wait mutex'i bırakacağı için sahipliği siliyorum */
    ip->tutulan &= ~(1u << t->indeks);
    pthread_mutex_unlock(&sis->graf_kilidi);

    while (dolu_icin ? tampon_dolu_mu(t) : tampon_bos_mu(t)) {
        struct timespec son = mutlak_zaman_ekle(BEKLEME_DILIMI_MS);
        pthread_cond_timedwait(kosul, &t->kilit, &son); /* dönünce mutex yine bende */
        /* koşulu while ile tekrar kontrol ediyorum, sahte uyanma (spurious wakeup) olabilir */
        if (atomic_load(&sis->durdur)) {
            sonuc = SONUC_DURDUR;
            break;
        }
        if (atomic_load(&ip->iptal)) {
            sonuc = SONUC_IPTAL;
            break;
        }
    }

    long long beklenen = simdi_ns() - t0;
    if (dolu_icin)
        atomic_fetch_add(&ip->dolu_bekleme_ns, beklenen);
    else
        atomic_fetch_add(&ip->bos_bekleme_ns, beklenen);

    pthread_mutex_lock(&sis->graf_kilidi);
    ip->durum = DURUM_CALISIYOR;
    ip->bekledigi = -1;
    sahiplik_ayarla(t, ip);                      /* mutex tekrar bende */
    ip->tutulan |= 1u << t->indeks;
    pthread_mutex_unlock(&sis->graf_kilidi);

    if (sonuc == SONUC_TAMAM)
        log_yaz(LOG_KILIT, "%s uyandı: %c tamponunda %s (%.2f ms bekledi), %c kilidi yine onda",
                ip->ayar.id, t->ad, dolu_icin ? "yer açıldı" : "öğe var", beklenen / 1e6, t->ad);
    else if (sonuc == SONUC_IPTAL)
        log_yaz(LOG_OLAY, "%s, %c tamponunu beklemeyi bıraktı: kilitlenme çözümü için kurban seçildi",
                ip->ayar.id, t->ad);
    return sonuc;
}

int tampon_yer_bekle(IsParcacigi *ip, Tampon *t)
{
    return kosul_bekle(ip, t, 1);
}

int tampon_oge_bekle(IsParcacigi *ip, Tampon *t)
{
    return kosul_bekle(ip, t, 0);
}

void kesilebilir_uyu(IsParcacigi *ip, int ms)
{
    durum_ayarla(ip, DURUM_UYUYOR, -1);
    /* Uzun uyumaları 100 ms'lik parçalara bölüyorum, süre dolunca hemen kapanabilsin */
    while (ms > 0 && !atomic_load(&ip->sis->durdur)) {
        int dilim = ms > 100 ? 100 : ms;
        ms_uyu(dilim);
        ms -= dilim;
    }
    durum_ayarla(ip, DURUM_CALISIYOR, -1);
}
